// SPDX-License-Identifier: GPL-3.0-or-later
#include "ObsidianAudio.h"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <mutex>
#include <vector>
namespace studio::obsidian {
using namespace juce;
namespace {
var obj(){return var(new DynamicObject());}
void put(const var& o,const Identifier& key,var value){o.getDynamicObject()->setProperty(key,std::move(value));}
bool numeric(const var& v,double lo,double hi){return (v.isInt()||v.isInt64()||v.isDouble())&&std::isfinite(double(v))&&double(v)>=lo&&double(v)<=hi;}
bool integral(const var& v,int lo,int hi){return numeric(v,lo,hi)&&double(v)==int(v);}
std::unique_ptr<AudioFormatReader> readerFor(const File& f){
    if(!f.existsAsFile())return {};
    AudioFormatManager formats;formats.registerBasicFormats();
    std::unique_ptr<AudioFormatReader> r(formats.createReaderFor(f));
    if(!r||r->numChannels<1||r->numChannels>2||r->lengthInSamples<128||
       !std::isfinite(r->sampleRate)||r->sampleRate<8000||r->sampleRate>384000)return {};
    return r;
}
const char* methodName(AudioMethod m){
    switch(m){case AudioMethod::granular:return "Granular";case AudioMethod::wavetable:return "Wavetable";
        case AudioMethod::additive:return "Additive";case AudioMethod::hybrid:return "Hybrid";}return "Unknown";
}
var field(const char* shape,double speed,double gain,double pan,double tone,double texture,double tension,double intensity){
    auto o=obj();put(o,"shape",shape);put(o,"speed",speed);put(o,"phase",0.0);
    put(o,"gain",gain);put(o,"pan",pan);put(o,"tone",tone);put(o,"texture",texture);put(o,"tension",tension);put(o,"intensity",intensity);return o;
}
var params(std::initializer_list<std::pair<int,double>> values){auto o=obj();for(const auto& [id,v]:values)put(o,Identifier(String(id)),v);return o;}
// Bounded harmonic analysis of the prepared waveform. Wavetable uses a
// single reference-frequency cycle; additive averages up to 3 Hann windows.
// Only magnitudes are represented by the existing native 16-partial table.
// The reference is chosen by the musician, not asserted as a measured pitch.
std::array<double,16> harmonics(const std::vector<float>& x,double rate,double root,bool cycle){
    std::array<double,16> result{};
    const int count=int(x.size());
    const int n=cycle?std::clamp(int(std::llround(rate/root)),16,count):
        std::min(count,std::clamp(int(std::llround(rate/root*12)),512,32768));
    const int windows=cycle?1:3;
    for(int w=0;w<windows;++w){
        const int start=cycle?(count-n)/2:(count-n)*w/2;
        for(int h=1;h<=16;++h){
            const double hz=h*root;
            if(hz>=rate*.49)continue;
            const double angle=2*std::numbers::pi*hz/rate, cs=std::cos(angle), sn=std::sin(angle);
            double a=1,b=0,re=0,im=0;
            for(int i=0;i<n;++i){
                const double win=cycle?1.0:.5-.5*std::cos(2*std::numbers::pi*i/std::max(1,n-1));
                const double v=x[start+i]*win;re+=v*a;im+=v*b;
                const double next=a*cs-b*sn;b=b*cs+a*sn;a=next;
            }
            result[h-1]+=std::hypot(re,im)/n/windows;
        }
    }
    const auto peak=*std::max_element(result.begin(),result.end());
    if(peak>1e-7)for(auto& v:result)v=std::clamp(v/peak,0.0,1.0);
    else result.fill(0);
    return result;
}
bool useful(const std::array<double,16>& h){return *std::max_element(h.begin(),h.end())>.01;}
var audioAsset(const std::vector<float>& x,double rate){
    MemoryBlock bytes(x.size()*2);auto* dst=static_cast<uint8_t*>(bytes.getData());
    for(size_t i=0;i<x.size();++i){
        const int q=int(std::lround(std::clamp(x[i],-1.f,1.f)*32767.f));const auto u=uint16_t(q);
        dst[i*2]=uint8_t(u&255);dst[i*2+1]=uint8_t(u>>8);
    }
    auto a=obj();put(a,"encoding","pcm16le-base64");put(a,"frames",int(x.size()));put(a,"sampleRate",rate);
    put(a,"data",Base64::toBase64(bytes.getData(),bytes.getSize()));return a;
}
}
Result inspectAudio(const File& f,AudioInfo& info){
    auto r=readerFor(f);if(!r)return Result::fail("Unsupported, unreadable or empty audio (mono/stereo, 8–384 kHz required).");
    info={r->sampleRate,double(r->lengthInSamples)/r->sampleRate,
        double(std::min<int64>(r->lengthInSamples,maxEmbeddedFrames))/r->sampleRate,r->numChannels};
    return Result::ok();
}
Result decodeEmbeddedAudio(const var& a,int& remaining,std::shared_ptr<SSSharedPCM>& result){
    if(!a.isObject()||a["encoding"].toString()!="pcm16le-base64"||
       !integral(a["frames"],128,maxEmbeddedFrames)||!numeric(a["sampleRate"],8000,384000)||!a["data"].isString())
        return Result::fail("Invalid embedded Obsidian audio metadata.");
    const int frames=int(a["frames"]);const double sr=double(a["sampleRate"]);
    if(frames>remaining)return Result::fail("Obsidian embedded audio exceeds the 524,288-frame instrument budget.");
    const auto encoded=a["data"].toString();const size_t expected=size_t(frames)*2;
    if(size_t(encoded.length())!=4*((expected+2)/3))return Result::fail("Invalid embedded Obsidian audio length.");
    // Share prepared PCM between identical snapshots, instruments and fades.
    // Exact encoded bytes and rate are compared, not an unverified hash.
    struct Cached{String encoded;double rate;std::weak_ptr<SSSharedPCM> pcm;};
    static std::mutex lock;static std::vector<Cached> cache;
    const std::lock_guard guard(lock);
    std::erase_if(cache,[](const auto& e){return e.pcm.expired();});
    for(const auto& e:cache)if(e.rate==sr&&e.encoded==encoded)
        if(auto pcm=e.pcm.lock()){result=std::move(pcm);remaining-=frames;return Result::ok();}
    MemoryOutputStream decoded;
    if(!Base64::convertFromBase64(decoded,encoded)||decoded.getDataSize()!=expected)
        return Result::fail("Corrupt embedded Obsidian audio.");
    const auto* p=static_cast<const uint8_t*>(decoded.getData());
    std::vector<float> mono(size_t(frames),0);
    for(int i=0;i<frames;++i){const int u=int(p[i*2])|(int(p[i*2+1])<<8);mono[size_t(i)]=float(u>=32768?u-65536:u)/32768.f;}
    result=std::shared_ptr<SSSharedPCM>(sspcm_create_copy(mono.data(),nullptr,uint32_t(frames),sr),sspcm_release);
    if(!result)return Result::fail("Could not prepare embedded audio.");
    cache.push_back({encoded,sr,result});remaining-=frames;return Result::ok();
}
Result makeAudioPreset(const File& file,const AudioImportOptions& o,var& root){
    if(unsigned(o.method)>unsigned(AudioMethod::hybrid)||unsigned(o.channel)>unsigned(AudioChannel::right)||
       !std::isfinite(o.startSeconds)||o.startSeconds<0||!std::isfinite(o.durationSeconds)||o.durationSeconds<0||
       !std::isfinite(o.referenceHz)||o.referenceHz<20||o.referenceHz>2000)
        return Result::fail("Invalid preparation settings.");
    auto r=readerFor(file);if(!r)return Result::fail("Cannot read source audio.");
    const double sr=r->sampleRate,total=double(r->lengthInSamples)/sr;
    if(o.startSeconds>=total)return Result::fail("Start is outside the recording.");
    const int64 first=int64(std::floor(o.startSeconds*sr));
    const auto available=r->lengthInSamples-first;
    if(o.durationSeconds>double(maxEmbeddedFrames)/sr+1.0/sr||
       (o.durationSeconds>0&&o.durationSeconds>double(available)/sr+1.0/sr))
        return Result::fail("Choose a shorter region: maximum 524,288 source frames, within the recording.");
    const int64 requested=o.durationSeconds==0?std::min<int64>(available,maxEmbeddedFrames):int64(std::llround(o.durationSeconds*sr));
    const int n=int(std::min<int64>(requested,std::min<int64>(available,maxEmbeddedFrames)));
    if(n<128)return Result::fail("Select at least 128 source frames.");
    AudioBuffer<float> source(int(r->numChannels),n);
    if(!r->read(&source,0,n,first,true,r->numChannels>1))return Result::fail("Could not read selected audio region.");
    std::vector<float> x(size_t(n),0);float peak=0;
    for(int i=0;i<n;++i){const float l=source.getSample(0,i),rr=r->numChannels>1?source.getSample(1,i):l;
        if(!std::isfinite(l)||!std::isfinite(rr))return Result::fail("Non-finite source audio.");
        x[size_t(i)]=o.channel==AudioChannel::left?l:o.channel==AudioChannel::right?rr:.5f*l+.5f*rr;peak=std::max(peak,std::abs(x[size_t(i)]));}
    if(peak<1e-7f)return Result::fail("Selected audio is silent; try an individual channel or different region.");
    if(!o.normalise&&peak>1)return Result::fail("Source exceeds full scale; enable normalisation.");
    if(o.normalise)for(auto& v:x)v*=.85f/peak;
    if(o.reverse)std::reverse(x.begin(),x.end());
    // Overlap the tail and head, then remove the duplicated head so the
    // granular engine's wrap point remains continuous. 5 ms, bounded by region.
    if(o.seam){const int k=std::min(int(sr*.005),n/8);if(k>1){
        for(int i=0;i<k;++i){const float t=float(i)/float(k-1);x[size_t(n-k+i)]=x[size_t(n-k+i)]*(1-t)+x[size_t(i)]*t;}
        x.erase(x.begin(),x.begin()+k);}}
    const auto wave=harmonics(x,sr,o.referenceHz,true),spectrum=harmonics(x,sr,o.referenceHz,false);
    if((o.method==AudioMethod::wavetable||o.method==AudioMethod::hybrid)&&!useful(wave))
        return Result::fail("No usable reference-cycle harmonics. Change reference frequency or use granular.");
    if((o.method==AudioMethod::additive||o.method==AudioMethod::hybrid)&&!useful(spectrum))
        return Result::fail("No usable harmonic spectrum. Change reference frequency or use granular.");
    auto patch=obj();put(patch,"version",3);
    auto evolution=obj();put(evolution,"enabled",true);put(evolution,"sync",false);put(evolution,"seconds",60.0);
    put(evolution,"beats",64.0);put(evolution,"depth",.7);put(evolution,"phase",0.0);put(patch,"evolution",evolution);
    auto origin=obj();put(origin,"file",file.getFileName());put(origin,"credit",o.credit.substring(0,2048));
    put(origin,"method",methodName(o.method));put(origin,"sampleRate",sr);put(origin,"startSeconds",double(first)/sr);
    put(origin,"durationSeconds",double(n)/sr);put(origin,"preparedFrames",int(x.size()));put(origin,"referenceHz",o.referenceHz);
    put(origin,"channel",o.channel==AudioChannel::left?"Left":o.channel==AudioChannel::right?"Right":"Mix");
    put(origin,"normalised",o.normalise);put(origin,"reversed",o.reverse);put(origin,"loopCrossfade",o.seam);
    // Small waveform thumbnail for the actual prepared samples, retained even
    // when only harmonic parameters (not PCM) are saved.
    juce::Array<var> peaks;for(int i=0;i<96;++i){float p=0;
        for(size_t j=x.size()*size_t(i)/96;j<x.size()*size_t(i+1)/96;++j)p=std::max(p,std::abs(x[j]));
        peaks.add(var(double(p)));}
    put(origin,"peaks",var(peaks));put(patch,"audioOrigin",origin);
    juce::Array<var> nodes;int id=0;juce::Array<var> sourceIDs;
    const bool hybrid=o.method==AudioMethod::hybrid;
    auto addSource=[&](const char* family,const char* label,var values,var movement,double gain,double pan,
                       std::initializer_list<std::pair<int,double>> routes){
        auto node=obj();put(node,"id",++id);put(node,"type","source");put(node,"name",label);put(node,"inputs",var(juce::Array<var>{}));
        put(node,"gain",gain);put(node,"pan",pan);put(node,"cutoff",1800.0);put(node,"enabled",true);put(node,"field",movement);
        auto sourcePatch=obj(),layer=obj(),enginePatch=obj(),mod=obj();const auto layerID="recording-"+String(id);
        put(layer,"id",layerID);put(layer,"name",label);put(layer,"engine",family);put(layer,"enabled",true);
        put(layer,"gain",1.0);put(layer,"pan",0.0);put(layer,"voices",hybrid?3:6);
        put(enginePatch,"version",1);put(enginePatch,"values",values);
        if(String(family)=="granular"){put(enginePatch,"source",0);put(node,"embeddedAudio",audioAsset(x,sr));}
        put(layer,Identifier(String(family)+"Patch"),enginePatch);put(sourcePatch,"version",1);put(sourcePatch,"output",.65);
        juce::Array<var> layers;layers.add(layer);put(sourcePatch,"layers",var(layers));
        juce::Array<var> rs;for(const auto& [p,d]:routes){auto rr=obj(),dest=obj(),target=obj();put(target,"_0",p);put(dest,Identifier(family),target);
            put(rr,"source","macro1");put(rr,"enabled",true);put(rr,"destination",dest);put(rr,"layerID",layerID);put(rr,"depth",d);rs.add(rr);}
        put(mod,"version",1);put(mod,"macro1",.1);put(mod,"routes",var(rs));put(sourcePatch,"modulation",mod);put(node,"source",sourcePatch);
        nodes.add(node);sourceIDs.add(id);
    };
    if(o.method==AudioMethod::granular||hybrid)
        addSource("granular","Original recording",params({{0,.18},{1,14},{2,.35},{3,.025},{4,0},{5,.12},{6,.2},{7,.7},{8,.6},{9,2.4},{10,.5},{11,.1},{12,.85}}),
            field("drift",1.3,.28,.5,.55,.3,.35,.3),hybrid?.42:.68,hybrid?-.18:0,{{0,.18},{2,.5},{3,.15},{11,.25}});
    if(o.method==AudioMethod::wavetable||hybrid){auto v=params({{0,5},{1,5},{2,.75},{3,.13},{4,0},{5,.4},{6,1.2},{7,.85},{8,2.6},{9,.55},{11,.11},{12,0}});
        for(int h=0;h<16;++h)put(v,Identifier(String(15+h)),wave[h]);
        addSource("wavetable","Reference-cycle harmonics",v,field("orbit",.8,.2,.35,.6,.35,.4,.25),hybrid?.28:.65,hybrid?.22:0,{{11,.12},{12,.2},{16,.18},{17,.15}});}
    if(o.method==AudioMethod::additive||hybrid){auto v=params({{0,.9},{1,2},{2,.8},{3,3.2},{4,.5},{5,0},{6,.2},{7,8},{25,.08},{26,.15},{27,.55},{29,0}});
        for(int h=0;h<16;++h)put(v,Identifier(String(9+h)),spectrum[h]);
        addSource("additive","Measured harmonic spectrum",v,field("morph",1,.35,.25,.65,.4,.5,.2),hybrid?.24:.65,hybrid?.08:0,{{5,.3},{6,.32},{26,.25}});}
    auto addNode=[&](const char* kind,const char* name,juce::Array<var> ins,double gain,double cutoff,var f){
        auto node=obj();put(node,"id",++id);put(node,"type",kind);put(node,"name",name);put(node,"inputs",var(ins));
        put(node,"gain",gain);put(node,"pan",0.0);put(node,"cutoff",cutoff);put(node,"enabled",true);
        if(f.isObject())put(node,"field",f);nodes.add(node);
    };
    int tail=int(sourceIDs[0]);
    if(sourceIDs.size()>1){addNode("mixer","Audio-derived mix",sourceIDs,1,1800,{});tail=id;}
    addNode("filter","Tone",juce::Array<var>{tail},.9,8500,field("breath",.7,.04,.04,1.2,.1,.3,.2));tail=id;
    addNode("output","Output",juce::Array<var>{tail},.8,1800,field("orbit",.5,0,0,0,0,0,.8));put(patch,"nodes",var(nodes));
    auto preset=obj();put(preset,"id",Uuid().toDashedString());put(preset,"name",(file.getFileNameWithoutExtension()+" — "+methodName(o.method)).substring(0,80));
    put(preset,"category","Audio-derived");put(preset,"version",1);put(preset,"patch",patch);
    put(preset,"provenance","Prepared from selected source recording; credits and region retained in audioOrigin.");
    auto doc=obj();put(doc,"format","studio.obsidian.preset");put(doc,"version",1);put(doc,"preset",preset);
    put(doc,"factoryID","");put(doc,"userPreset",true);put(doc,"dirty",true);
    if(JSON::toString(doc,true).getNumBytesAsUTF8()>maxAudioDocumentBytes)return Result::fail("Prepared instrument exceeds the portable document limit.");
    root=doc;return Result::ok();
}
}
