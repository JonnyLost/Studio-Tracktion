// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "../../GarritanAudio.h"
#include <filesystem>
#include <fstream>
#include <map>
#include <functional>
#include <iomanip>
#include <sstream>
#include <cctype>
#include <limits>
namespace studio::compare {
namespace fs=std::filesystem;
using recovery::Pcm;
using Cancel=std::atomic<bool>;
inline void check(const Cancel& c){if(c.load())throw std::runtime_error("Comparison cancelled.");}
inline std::string lower(std::string s){for(auto& c:s)c=char(std::tolower(static_cast<unsigned char>(c)));return s;}
inline std::string nameKey(const fs::path& p){
    auto s=lower(p.stem().string());
    for(const auto* suffix:{"_0001102c","_0002102c","_0001182c","_0002182c"}){
        const std::string tail(suffix);if(s.ends_with(tail)){s.resize(s.size()-tail.size());break;}
    }
    return s;
}
inline bool within(const fs::path& a,const fs::path& b){
    auto i=a.begin(),j=b.begin();for(;i!=a.end();++i,++j)if(j==b.end()||*i!=*j)return false;return true;
}
// Fingerprint is an index, not a proof. Every exact match is confirmed
// by comparing all canonical PCM samples (and bytes for identical WAV).
struct Fingerprint {
    std::uint64_t v=14695981039346656037ull;
    void add(unsigned char b){v=(v^b)*1099511628211ull;}
    void word(std::uint32_t w){for(int i=0;i<4;++i)add(static_cast<unsigned char>(w>>(i*8)));}
    std::string str()const{std::ostringstream o;o<<std::hex<<std::setfill('0')<<std::setw(16)<<v;return o.str();}
};
// Header evidence is kept independently of the strict PCM decoder.
struct HeaderEvidence {
    std::string container,format,subformat;
    unsigned tag=0,bits=0,channels=0,rate=0,blockAlign=0,validBits=0;
    std::uint64_t dataBytes=0;
    bool complete=false;
};
inline HeaderEvidence probeHeader(std::istream& input,std::uint64_t size){
    HeaderEvidence h;
    if(size<12)return h;
    char head[12]{};input.clear();input.seekg(0);recovery::read(input,head,12);
    h.container=std::string(head,4);
    if(h.container!="RIFF"||std::string_view(head+8,4)!="WAVE")return h;
    bool fmtSeen=false,dataSeen=false;
    for(std::uint64_t pos=12;pos+8<=size;){
        input.seekg(std::streamoff(pos));char chunk[8];recovery::read(input,chunk,8);
        const auto n=std::uint64_t(recovery::little(chunk+4,4));pos+=8;
        if(n+(n&1)>size-pos)return h;
        const std::string_view tag(chunk,4);
        if(tag=="fmt "){
            if(fmtSeen||n<16)return h;
            fmtSeen=true;char b[40]{};
            recovery::read(input,b,std::streamsize(std::min<std::uint64_t>(n,40)));
            h.tag=recovery::little(b,2);h.channels=recovery::little(b+2,2);h.rate=recovery::little(b+4,4);
            h.blockAlign=recovery::little(b+12,2);h.bits=recovery::little(b+14,2);
            h.format=h.tag==1?"integer_pcm":h.tag==3?"ieee_float":h.tag==65534?"extensible":"other";
            if(h.tag==65534&&n>=40&&recovery::little(b+16,2)>=22){
                h.validBits=recovery::little(b+18,2);
                std::ostringstream guid;
                for(int i=24;i<40;++i)guid<<std::hex<<std::setfill('0')<<std::setw(2)<<unsigned(static_cast<unsigned char>(b[i]));
                h.subformat=guid.str();
            }
        }else if(tag=="data"){
            if(dataSeen)return h;
            dataSeen=true;h.dataBytes=n;
        }
        pos+=n+(n&1);
        if(pos==size)h.complete=fmtSeen&&dataSeen&&std::uint64_t(recovery::little(head+4,4))+8==size;
    }
    return h;
}
struct Entry {
    fs::path path,relative;
    Pcm pcm{};
    HeaderEvidence header{};
    std::uint64_t bytes=0;
    fs::file_time_type modified{};
    std::uint64_t fingerprint=0;
    double peak=0,rms=0,dc=0;
    std::string error;
    std::string shape()const{return std::to_string(pcm.rate)+":"+std::to_string(pcm.channels)+":"+std::to_string(pcm.frames);}
    std::string key()const{return shape()+":"+std::to_string(fingerprint);}
};
inline void unchanged(const Entry& e){
    if(fs::is_symlink(fs::symlink_status(e.path))||fs::file_size(e.path)!=e.bytes||fs::last_write_time(e.path)!=e.modified)
        throw std::runtime_error("Recording changed during comparison.");
}
struct Reader {
    std::ifstream in;Pcm pcm;
    std::uint64_t remaining=0;
    std::array<char,65520> data{};
    std::size_t at=0,size=0;
    explicit Reader(const Entry& e):in(e.path,std::ios::binary),pcm(e.pcm),remaining(pcm.frames*pcm.channels){
        unchanged(e);if(!in)throw std::runtime_error("Cannot open recording.");
        in.seekg(std::streamoff(pcm.offset));
    }
    bool next(std::int32_t& sample){
        if(!remaining)return false;
        const auto width=pcm.bits/8;
        if(at==size){
            size=std::size_t(std::min<std::uint64_t>(remaining,data.size()/width))*width;
            recovery::read(in,data.data(),std::streamsize(size));at=0;
        }
        const auto u=recovery::little(data.data()+at,width);
        const auto sign=std::uint32_t(1)<<(pcm.bits-1);
        const auto signedValue=(u&sign)?std::int64_t(u)-(std::int64_t(1)<<pcm.bits):std::int64_t(u);
        sample=std::int32_t(signedValue*(pcm.bits==16?256:1));at+=width;--remaining;return true;
    }
};
inline Entry analyze(const fs::path& root,const fs::path& path,const Cancel& cancel){
    Entry e;e.path=path;e.relative=path.lexically_relative(root);
    try{
        check(cancel);e.bytes=fs::file_size(path);e.modified=fs::last_write_time(path);
        std::ifstream in(path,std::ios::binary);if(!in)throw std::runtime_error("Cannot open WAV.");
        e.header=probeHeader(in,e.bytes);
        in.clear();
        e.pcm=recovery::inspect(in,e.bytes);
        Reader reader(e);Fingerprint hash;double sum=0,energy=0;std::int32_t v=0;std::uint64_t n=0;
        while(reader.next(v)){
            if((n++&16383)==0)check(cancel);
            hash.word(std::uint32_t(v));const double x=double(v)/8388608.;
            e.peak=std::max(e.peak,std::abs(x));sum+=x;energy+=x*x;
        }
        unchanged(e);e.fingerprint=hash.v;e.rms=std::sqrt(energy/double(n));e.dc=sum/double(n);
    }catch(const std::exception& ex){check(cancel);e.error=ex.what();}
    return e;
}
using Progress=std::function<void(const std::string&,std::size_t,std::size_t)>;
inline std::vector<Entry> scan(const fs::path& root,const Cancel& cancel,const Progress& progress={}){
    if(!fs::is_directory(root))throw std::runtime_error("Choose an existing sample folder.");
    std::vector<fs::path> paths;
    for(fs::recursive_directory_iterator i(root),end;i!=end;++i){
        check(cancel);
        if(i->is_symlink())throw std::runtime_error("Symbolic link encountered: "+i->path().string());
        if(i->is_regular_file()&&lower(i->path().extension().string())==".wav")paths.push_back(i->path());
    }
    std::sort(paths.begin(),paths.end());std::vector<Entry> result;result.reserve(paths.size());
    if(paths.empty())throw std::runtime_error("No WAV files found in "+root.string());
    for(const auto& p:paths){
        check(cancel);result.push_back(analyze(root,p,cancel));
        if(progress)progress(p.lexically_relative(root).generic_string(),result.size(),paths.size());
    }
    return result;
}
inline bool samePCM(const Entry& a,const Entry& b,const Cancel& c){
    if(a.key()!=b.key())return false;
    Reader x(a),y(b);std::int32_t v=0,w=0;std::uint64_t n=0;
    while(x.next(v)){if((n++&16383)==0)check(c);if(!y.next(w)||v!=w)return false;}
    unchanged(a);unchanged(b);return !y.next(w);
}
inline bool sameFile(const Entry& a,const Entry& b,const Cancel& c){
    if(a.bytes!=b.bytes)return false;
    unchanged(a);unchanged(b);std::ifstream x(a.path,std::ios::binary),y(b.path,std::ios::binary);
    if(!x||!y)throw std::runtime_error("Cannot compare WAV bytes.");
    std::array<char,65536> p{},q{};
    for(auto left=a.bytes;left;){
        check(c);auto n=std::min<std::uint64_t>(left,p.size());
        recovery::read(x,p.data(),std::streamsize(n));recovery::read(y,q.data(),std::streamsize(n));
        if(!std::equal(p.begin(),p.begin()+std::ptrdiff_t(n),q.begin()))return false;
        left-=n;
    }
    unchanged(a);unchanged(b);return true;
}
struct Metrics{
    bool comparable=false;double correlation=0,gain=0,residual=0,peakRatio=0,rmsRatio=0;
    std::uint64_t comparedFrames=0;
    std::array<double,3> sectionGain{};
    std::array<bool,3> sectionValid{};
    double highFrequencyRatio=0,crestRatio=0;
    bool highFrequencyValid=false;
};
inline Metrics compareAligned(const Entry& a,const Entry& b,const Cancel& c){
    Metrics m;if(a.pcm.rate!=b.pcm.rate||a.pcm.channels!=b.pcm.channels)return m;
    Reader x(a),y(b);std::int32_t v=0,w=0;
    m.comparedFrames=std::min(a.pcm.frames,b.pcm.frames);
    const auto count=m.comparedFrames*a.pcm.channels;
    double aa=0,bb=0,ab=0,sa=0,sb=0,da=0,db=0;
    std::array<double,3> sectionA{},sectionB{};
    std::array<double,2> previousA{},previousB{};
    for(std::uint64_t i=0;i<count;++i){
        if((i&16383)==0)check(c);
        if(!x.next(v)||!y.next(w))throw std::runtime_error("Incomplete aligned comparison.");
        const double p=double(v)/8388608.,q=double(w)/8388608.;
        aa+=p*p;bb+=q*q;ab+=p*q;sa+=p;sb+=q;
        const auto section=std::min<std::size_t>(2,std::size_t((i/a.pcm.channels)*3/m.comparedFrames));
        sectionA[section]+=p*p;sectionB[section]+=q*q;
        const auto ch=i%a.pcm.channels;
        if(i>=a.pcm.channels){const auto dp=p-previousA[ch],dq=q-previousB[ch];da+=dp*dp;db+=dq*dq;}
        previousA[ch]=p;previousB[ch]=q;
    }
    unchanged(a);unchanged(b);
    const double va=aa-sa*sa/double(count),vb=bb-sb*sb/double(count);
    if(count<2||va<1e-15||vb<1e-15||aa<1e-15||bb<1e-15)return m;
    m.comparable=true;m.correlation=std::clamp((ab-sa*sb/double(count))/std::sqrt(va*vb),-1.,1.);
    m.gain=ab/aa;m.residual=std::sqrt(std::max(0.,bb-2*m.gain*ab+m.gain*m.gain*aa)/bb);
    m.peakRatio=b.peak/std::max(a.peak,1e-15);m.rmsRatio=b.rms/std::max(a.rms,1e-15);
    m.crestRatio=m.rmsRatio>0?m.peakRatio/m.rmsRatio:0;
    for(std::size_t i=0;i<3;++i)if(sectionA[i]>1e-15&&sectionB[i]>1e-15){
        m.sectionValid[i]=true;m.sectionGain[i]=std::sqrt(sectionB[i]/sectionA[i]);
    }
    // First-difference energy relative to signal energy: a brightness proxy,
    // not a frequency response or a diagnosis of EQ/compression.
    if(da>1e-15&&db>1e-15){m.highFrequencyValid=true;m.highFrequencyRatio=std::sqrt((db/bb)/(da/aa));}
    return m;
}
struct Match {std::size_t target=0;std::string type;Metrics metrics;std::string basis;};
struct Row {std::string status;std::vector<Match> matches;std::size_t namedCandidates=0,shapeCandidates=0,shapeCompared=0;bool shapeLimit=false;};
inline std::vector<Row> match(const std::vector<Entry>& a,const std::vector<Entry>& b,const Cancel& c,const Progress& progress={}){
    std::map<std::string,std::vector<std::size_t>> pcm,names,shapes;
    for(std::size_t i=0;i<b.size();++i)if(b[i].error.empty()){
        pcm[b[i].key()].push_back(i);names[nameKey(b[i].relative)].push_back(i);shapes[b[i].shape()].push_back(i);
    }
    std::vector<Row> rows;rows.reserve(a.size());
    for(const auto& e:a){
        check(c);Row row;
        if(!e.error.empty())row.status="unreadable";
        else{
            if(auto it=pcm.find(e.key());it!=pcm.end()){
                for(auto i:it->second){
                    if(samePCM(e,b[i],c)){
                        row.status="exact_audio";
                        row.matches.push_back({i,sameFile(e,b[i],c)?"identical_wav":"identical_pcm",{},"exact_pcm"});
                        // Prefer a byte-identical representative, if available;
                        // one proven counterpart suffices for the coverage audit.
                        if(row.matches.back().type=="identical_wav")break;
                    }
                }
            }
            if(row.matches.empty()){
                const auto it=names.find(nameKey(e.relative));
                if(it==names.end())row.status="no_exact_or_name_match";
                else{
                    row.namedCandidates=it->second.size();
                    if(row.namedCandidates>8)row.status="ambiguous_name_not_compared";
                    else{
                        row.status="named_candidates";
                        for(auto i:it->second){
                            const auto m=compareAligned(e,b[i],c);
                            std::string type="different_format_or_unmeasurable";
                            if(m.comparable){
                                const bool full=e.pcm.frames==b[i].pcm.frames;
                                type=full&&std::abs(m.correlation)>.9999&&m.residual<.003
                                    ?(m.gain<0?"possible_polarity_gain_change":"possible_gain_or_quantization_change")
                                    :full?"different_waveform_or_processing":"different_length_aligned_comparison";
                            }
                            row.matches.push_back({i,type,m,"normalized_basename"});
                        }
                    }
                }
                // Search renamed same-format/length recordings too. Cap each
                // bucket to bound work; never infer exclusivity from a skip.
                if(auto shape=shapes.find(e.shape());shape!=shapes.end()){
                    row.shapeCandidates=shape->second.size();
                    if(row.shapeCandidates>12)row.shapeLimit=true;
                    else for(auto i:shape->second){
                        if(std::any_of(row.matches.begin(),row.matches.end(),[i](const auto& m){return m.target==i;}))continue;
                        ++row.shapeCompared;
                        const auto m=compareAligned(e,b[i],c);
                        // Correlation is only candidate evidence. Do not label
                        // same-duration unrelated recordings as matched.
                        if(!m.comparable||std::abs(m.correlation)<.98||m.residual>.20)continue;
                        const auto type=std::abs(m.correlation)>.9999&&m.residual<.003
                            ?(m.gain<0?"possible_polarity_gain_change":"possible_gain_or_quantization_change")
                            :"strong_aligned_waveform_candidate";
                        row.matches.push_back({i,type,m,"same_format_and_frame_count"});
                        if(row.status=="no_exact_or_name_match")row.status="renamed_waveform_candidates";
                    }
                }
            }
        }
        rows.push_back(std::move(row));if(progress)progress(e.relative.generic_string(),rows.size(),a.size());
    }
    return rows;
}
struct Report {std::vector<Entry> a,b;std::vector<Row> ab,ba;};
inline Report run(const fs::path& a,const fs::path& b,const Cancel& c,const Progress& progress={}){
    const auto x=fs::canonical(a),y=fs::canonical(b);
    if(within(x,y)||within(y,x))throw std::runtime_error("Choose separate, non-nested sample folders.");
    auto phase=[&](const std::string& p){return [&,p](const std::string& file,std::size_t n,std::size_t total){if(progress)progress(p+": "+file,n,total);};};
    Report r;r.a=scan(x,c,phase("Scan A"));r.b=scan(y,c,phase("Scan B"));
    r.ab=match(r.a,r.b,c,phase("Compare A to B"));r.ba=match(r.b,r.a,c,phase("Compare B to A"));check(c);return r;
}
}
