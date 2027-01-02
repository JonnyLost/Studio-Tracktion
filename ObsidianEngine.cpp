// SPDX-License-Identifier: GPL-3.0-or-later
#include "ObsidianEngine.h"
#include <algorithm>
#include <cmath>
#include <numbers>
namespace studio::obsidian {
float evaluateField(FieldShape shape,double cycles) noexcept {
    if(!std::isfinite(cycles))return 0;
    const double p=2*std::numbers::pi;
    const double u=cycles-std::floor(cycles),a=p*u;
    switch(shape){
        // One-way transformation, holds at its destination until transport reset.
        case FieldShape::morph:{const double x=std::clamp(cycles,0.0,1.0);return float(2*x*x*(3-2*x)-1);}
        // Continuous deterministic non-short-loop drift; no random state or reseeding.
        case FieldShape::drift:return float(.50*std::sin(a)+.32*std::sin(p*std::remainder(cycles*1.61803398875,1.0)+.7)+.18*std::sin(p*std::remainder(cycles*2.41421356237,1.0)+1.9));
        case FieldShape::breath:return float(-std::cos(a));
        case FieldShape::pulse:{const double v=.5+.5*std::cos(a);return float(2*v*v*v*v-1);}
        case FieldShape::arc:{const double x=std::clamp(cycles,0.0,1.0);return float(2*std::sin(std::numbers::pi*x)*std::sin(std::numbers::pi*x)-1);}
        case FieldShape::orbit:return float(.7*std::sin(a)+.3*std::sin(2*a+1.1));
        case FieldShape::legacy:return float(.72*std::sin(a)+.28*std::sin(3*a+.8));
    }
    return 0;
}
bool compile (const Definition& d, Plan& result, std::string& error) {
    const auto fail = [&] (const char* s) { error = s; return false; };
    if ((d.version < 1 || d.version > 3) || d.nodes.empty() || d.nodes.size() > maxNodes) return fail ("Unsupported graph version or size");
    const auto& e=d.evolution;
    if ((d.version==1&&e.enabled)||!std::isfinite(e.seconds)||e.seconds<8||e.seconds>120||
        !std::isfinite(e.beats)||e.beats<4||e.beats>256||!std::isfinite(e.depth)||e.depth<0||e.depth>1||
        !std::isfinite(e.phase)||e.phase<0||e.phase>1) return fail("Invalid Evolution settings");
    Plan p; p.definition = d;
    int sourceCount = 0, outputCount = 0;
    uint64_t audioFrames=0;
    std::array<int, maxNodes> degree {};
    for(int i=0;i<(int)d.nodes.size();++i){
        const auto& n=d.nodes[i];
        if(!std::isfinite(n.gain)||n.gain<0||n.gain>1||!std::isfinite(n.pan)||std::abs(n.pan)>1||!std::isfinite(n.cutoff)||n.cutoff<20||n.cutoff>20000)return fail("Invalid module parameter");
        const auto validStage=[](const FilterStage& f){return unsigned(f.model)<=unsigned(FilterModel::mech)
            &&std::isfinite(f.cutoff)&&f.cutoff>=20&&f.cutoff<=20000
            &&std::isfinite(f.resonance)&&f.resonance>=0&&f.resonance<=1
            &&std::isfinite(f.drive)&&f.drive>=0&&f.drive<=1&&std::isfinite(f.wet)&&f.wet>=0&&f.wet<=1
            &&f.stages>=1&&f.stages<=5&&f.character>=0&&f.character<=5
            &&(f.model<=FilterModel::notch||(f.stages==1&&f.character==0&&!f.onePole))
            &&(!f.onePole||(f.stages==1&&(f.model==FilterModel::highpass||f.model==FilterModel::lowpass)))
            &&(f.model!=FilterModel::legacy||(f.stages==1&&f.character==0&&!f.onePole));};
        if(!validStage(n.thirdFilter)||n.tripleFilter!=(n.thirdFilter.model!=FilterModel::legacy)
            ||(n.tripleFilter&&!n.dualFilter)||!validStage(n.filter)||!validStage(n.secondFilter)||!std::isfinite(n.serialMix)||n.serialMix<0||n.serialMix>1
            ||(n.kind!=Kind::filter&&(n.filter.model!=FilterModel::legacy||n.dualFilter))
            ||(n.dualFilter&&(n.filter.model==FilterModel::legacy||n.secondFilter.model==FilterModel::legacy)))return fail("Invalid filter stage");
        if(!std::isfinite(n.motionGain)||std::abs(n.motionGain)>1||!std::isfinite(n.motionOctaves)||std::abs(n.motionOctaves)>4)return fail("Invalid Motion mapping");
        const auto& f=n.field;
        if(unsigned(f.shape)>unsigned(FieldShape::orbit)||(d.version==1&&f.shape!=FieldShape::legacy)||
            !std::isfinite(f.speed)||f.speed<.125f||f.speed>16||!std::isfinite(f.phase)||std::abs(f.phase)>1||
            !std::isfinite(f.tone)||std::abs(f.tone)>4)return fail("Invalid Evolution field");
        for(float v:{f.gain,f.pan,f.texture,f.tension,f.intensity})if(!std::isfinite(v)||std::abs(v)>1)return fail("Invalid Evolution field depth");
        if(n.id<1 || std::count_if(d.nodes.begin(),d.nodes.end(),[&](const auto& x){return x.id==n.id;})!=1)return fail("Duplicate or invalid ID");
        if(n.kind==Kind::source){
            if(!n.inputs.empty()||++sourceCount>maxSources||n.source.count!=1)return fail("Invalid source");
            const auto& patch=n.source;
            if(patch.routeCount<0||patch.routeCount>synth::maxRoutes||patch.mappingCount<0||patch.mappingCount>synth::maxMappings||patch.receive<0||patch.receive>16||!std::isfinite(patch.gain)||patch.gain<0||patch.gain>1)return fail("Invalid source patch");
            const auto& l=n.source.layers[0];
            if(static_cast<unsigned>(l.family)>=6||l.voices<1||l.voices>8)return fail("Invalid source engine");
            if(l.character.tempoSync)p.followsTempo=true;
            if(l.pcm){
                const auto frames=sspcm_frames(l.pcm.get());const auto sr=sspcm_sample_rate(l.pcm.get());
                audioFrames+=frames;
                if(d.version!=3||l.family!=synth::Family::granular||frames<128||audioFrames>524288||
                   !std::isfinite(sr)||sr<8000||sr>384000)return fail("Invalid embedded source audio");
            }
            for(float v:l.values)if(!std::isfinite(v))return fail("Invalid synthesis parameter");
            if(!std::isfinite(l.analogTune)||std::abs(l.analogTune)>98||
               !std::isfinite(l.analogNoiseHP)||l.analogNoiseHP<0||l.analogNoiseHP>1||
               !std::isfinite(l.analogNoiseLP)||l.analogNoiseLP<0||l.analogNoiseLP>1||l.analogNoiseColor<0||l.analogNoiseColor>12||
               (l.family!=synth::Family::analog&&(l.analogTune!=0||l.analogNoiseHP!=0||l.analogNoiseLP!=1||l.analogNoiseColor!=0)))
                return fail("Invalid analog source configuration");
            for(int j=0;j<patch.routeCount;++j){const auto& r=patch.routes[j];if(r.target.layer!=0||r.target.parameter<0||r.target.parameter>=synth::parameterCounts[int(l.family)]||unsigned(r.source)>unsigned(synth::Source::macro)||!std::isfinite(r.depth)||std::abs(r.depth)>1||!std::isfinite(r.target.minimum)||!std::isfinite(r.target.maximum)||r.target.minimum>=r.target.maximum)return fail("Invalid modulation route");}
        }else if(n.kind==Kind::filter||n.kind==Kind::output){if(n.inputs.size()!=1)return fail("Expected one stereo input");}
        else if(n.kind!=Kind::mixer||n.inputs.empty())return fail("Invalid mixer");
        if(n.kind==Kind::output){++outputCount;p.output=i;}
        if(n.inputs.size()>maxNodes)return fail("Too many connections");
        for(int id:n.inputs){
            auto found=std::find_if(d.nodes.begin(),d.nodes.end(),[&](const auto& x){return x.id==id;});
            if(found==d.nodes.end()||found->kind==Kind::output||std::count(n.inputs.begin(),n.inputs.end(),id)!=1)return fail("Invalid connection");
            ++degree[i];
        }
    }
    if(outputCount!=1||sourceCount<1)return fail("Graph requires sources and one output");
    std::array<bool,maxNodes> emitted{};
    for(size_t pass=0;pass<d.nodes.size();++pass){
        int ready=-1;
        for(int j=0;j<(int)d.nodes.size();++j)if(!emitted[j]&&degree[j]==0){ready=j;break;}
        if(ready<0)return fail("Instantaneous cycle");
        emitted[ready]=true;p.order.push_back(ready);
        for(int j=0;j<(int)d.nodes.size();++j)for(int id:d.nodes[j].inputs)if(id==d.nodes[ready].id)--degree[j];
    }
    // Reject disconnected modules: every node must contribute to the output.
    std::array<bool,maxNodes> reachable {}; reachable[p.output]=true;
    for (auto it=p.order.rbegin(); it!=p.order.rend(); ++it) if(reachable[*it])
        for(int id:d.nodes[*it].inputs)
            for(int j=0;j<(int)d.nodes.size();++j) if(d.nodes[j].id==id) reachable[j]=true;
    for(int i=0;i<(int)d.nodes.size();++i) if(!reachable[i]) return fail("Disconnected module");
    for(int i:p.order)for(int id:d.nodes[i].inputs)
        for(int j:p.order)if(d.nodes[j].id==id)p.inputs[i][p.inputCounts[i]++]=j;
    result=std::move(p); error.clear(); return true;
}
Runtime::Runtime (const Plan& p, double sr) : plan(p), rate(sr) {
    Plan checked;std::string error;
    if(!compile(p.definition,checked,error)||checked.order!=p.order||checked.output!=p.output||checked.inputs!=p.inputs||checked.inputCounts!=p.inputCounts){good=false;return;}
    if (!std::isfinite(sr) || sr<8000 || sr>192000) { good=false; return; }
    smoothing=float(1-std::exp(-1/(rate*.01)));
    evolutionGains.fill(1.0f);
    for(int i:plan.order){gains[i]=plan.definition.nodes[i].enabled?plan.definition.nodes[i].gain:0;pans[i]=plan.definition.nodes[i].pan;cutoffs[i]=plan.definition.nodes[i].cutoff;evolutionPans[i]=pans[i];}
    for(int i:plan.order)poles[i]=targetPoles[i]=std::exp(-2.0f*std::numbers::pi_v<float>*std::min(cutoffs[i],float(rate*.45))/float(rate));
    for(int i:plan.order) {
        const auto& n=plan.definition.nodes[i];
        if(n.kind!=Kind::filter)continue;
        for(int stage=0;stage<(n.tripleFilter?3:n.dualFilter?2:1);++stage) {
            auto model=stage==2?n.thirdFilter.model:stage?n.secondFilter.model:n.filter.model;
            if(model==FilterModel::combPM||model==FilterModel::combNegative||model==FilterModel::combPositive)
                for(auto& mem:stageMemory[i][stage])mem.delay.resize(size_t(rate/20)+3);
        }
    }
    for (int i:plan.order) if (plan.definition.nodes[i].kind==Kind::source) {
        sources[i]=std::make_unique<synth::Engine>(plan.definition.nodes[i].source, sr);
        good = good && sources[i]->valid();
    }
}
float Runtime::processStage(float x,float g,const FilterStage& f,CascadeMemory& memories) noexcept {
    // Independent, bounded native voicings. These are not measured replicas of the source models.
    constexpr float damping[]{2.f,1.55f,1.35f,1.1f,1.41421356f,1.7f};
    constexpr float driveScale[]{1.f,1.2f,1.1f,1.f,.65f,1.5f};
    const float drive=std::min(1.f,f.drive*driveScale[f.character]);
    const float driven=x*(1+5*drive);
    float y=drive>0?driven/(1+drive*std::abs(driven)):x;
    // Native special effects: deliberately approximate controls, bounded feedback,
    // fixed-size state allocated at preparation. No allocation during processing.
    if(f.model>FilterModel::notch) {
        const float u=std::clamp(float(std::atan(g)*rate/std::numbers::pi)/20000.f,0.f,1.f);
        const float hz=std::clamp(float(std::atan(g)*rate/std::numbers::pi),20.f,float(rate*.45));
        switch(f.model) {
            case FilterModel::bitcrusher: {
                const float bits=2+14*std::sqrt(u);
                const float steps=std::exp2(bits-1);
                y=std::round(std::clamp(y,-1.f,1.f)*steps)/steps;break;
            }
            case FilterModel::combPM: case FilterModel::combNegative: case FilterModel::combPositive: {
                if(memories.delay.empty())break;
                const int size=int(memories.delay.size());
                // Input-dependent phase displacement of the fractional delay tap.
                const float shift=f.model==FilterModel::combPM?.2f*y/(1+std::abs(y)):0.f;
                const float samples=std::clamp(float(rate)/hz*(1+shift),1.f,float(size-2));
                const int whole=int(samples);
                const float frac=samples-whole;
                const float a=memories.delay[(memories.index+size-whole)%size];
                const float b=memories.delay[(memories.index+size-whole-1)%size];
                const float delayed=a+(b-a)*frac;
                const float sign=f.model==FilterModel::combNegative?-1.f:1.f;
                memories.delay[memories.index]=std::clamp(y+sign*.85f*f.resonance*delayed,-8.f,8.f);
                memories.index=(memories.index+1)%size;
                y=.5f*(y+sign*delayed);break;
            }
            case FilterModel::fm: {
                // Audio-rate frequency deviation. The input envelope gates the carrier.
                const float mod=y/(1+std::abs(y));
                const double step=(hz+(100.f+6000.f*f.resonance)*mod)/rate;
                memories.phase+=std::clamp(step,-.45,.45);
                memories.phase-=std::floor(memories.phase);
                memories.envelope+=float(1/(1+.003*rate))*(std::abs(y)-memories.envelope);
                y=memories.envelope*float(std::sin(2*std::numbers::pi*memories.phase));
                break;
            }
            case FilterModel::compressor: {
                const float target=std::abs(y);
                const float alpha=target>memories.envelope?float(1/(1+rate*.005)):float(1/(1+rate*.08));
                memories.envelope+=alpha*(target-memories.envelope);
                const float threshold=.04f+.76f*u;
                if(memories.envelope>threshold)y*=std::pow(threshold/memories.envelope, .5f+.42f*f.resonance);
                break;
            }
            case FilterModel::mech: case FilterModel::formant: case FilterModel::peaking: {
                auto bp=[&](FilterMemory& m,float gg,float k) {
                    const float a=1.f/(1+gg*(gg+k));
                    const float v1=a*(m.z1+gg*(y-m.z2)),v2=m.z2+gg*v1;
                    m.z1=2*v1-m.z1;m.z2=2*v2-m.z2;
                    if(std::abs(m.z1)<1e-20f)m.z1=0;
                    if(std::abs(m.z2)<1e-20f)m.z2=0;
                    return k*v1;
                };
                if(f.model==FilterModel::mech) {
                    // Inharmonic mechanical modes, driven by one excitation.
                    const float loss=.035f+.55f*(1-f.resonance);
                    const float a=bp(memories.cells[0],g,loss);
                    const float b=bp(memories.cells[1],std::min(6.31f,g*1.593f),loss*1.2f);
                    const float c=bp(memories.cells[2],std::min(6.31f,g*2.722f),loss*1.6f);
                    y=.52f*a+.31f*b+.17f*c;
                    break;
                }
                const float k=std::max(.18f,1.4f-1.2f*f.resonance);
                const float a=bp(memories.cells[0],g,k);
                if(f.model==FilterModel::peaking)y+=a*(.25f+2*f.resonance);
                else {
                    const float g2=std::min(6.31375f,g*2.2f);
                    const float b=bp(memories.cells[1],g2,k);
                    y=.65f*a+.35f*b;
                }break;
            }
            case FilterModel::ringMod:
                y*=float(std::sin(2*std::numbers::pi*memories.phase));
                memories.phase+=hz/rate;memories.phase-=std::floor(memories.phase);break;
            case FilterModel::tube: {
                const float gain=1+8*f.resonance+4*(1-u);
                y=std::tanh(y*gain)/std::tanh(gain);break;
            }
            case FilterModel::downsample: {
                const int period=std::clamp(int(rate/std::max(20.f,hz*2)),1,9600);
                if(memories.counter<=0){memories.held=y;memories.counter=period;}
                --memories.counter;y=memories.held;break;
            }
            default:break;
        }
        return x+(y-x)*f.wet;
    }
    if(f.onePole){
        auto& m=memories.cells[0];
        const float v=(y-m.z2)*g/(1+g);
        const float lp=v+m.z2;m.z2=lp+v;
        if(std::abs(m.z2)<1e-20f)m.z2=0;
        y=f.model==FilterModel::highpass?y-lp:lp;
    }else for(int i=0;i<f.stages;++i){
        auto& m=memories.cells[i];
        const float k=i==0?std::max(.15f,damping[f.character]*(1-.925f*f.resonance)):1.41421356f;
        const float a=1.f/(1+g*(g+k));
        const float v1=a*(m.z1+g*(y-m.z2));
        const float v2=m.z2+g*v1;
        m.z1=2*v1-m.z1; m.z2=2*v2-m.z2;
        if(std::abs(m.z1)<1e-20f)m.z1=0;
        if(std::abs(m.z2)<1e-20f)m.z2=0;
        const float hp=y-k*v1-v2;
        switch(f.model){case FilterModel::highpass:y=hp;break;case FilterModel::bandpass:y=v1;break;
            case FilterModel::notch:y=hp+v2;break;default:y=v2;break;}
    }
    return x+(y-x)*f.wet;
}
void Runtime::clear() noexcept {
    for(auto& s:sources) if(s) s->clearFixed();
    filterState={}; for(auto& node:stageMemory)for(auto& stage:node)for(auto& channel:stage)channel.reset(); fade=0; smoothedTrim=0; smoothedMacro=0;clock=0;resetControls=true;elapsedSamples=0;
}
void Runtime::midi(int s,int a,int b) noexcept {
    if(s<0x80 || s>=0xf0 || a<0 || a>127 || b<0 || b>127) return;
    for(auto& source:sources) if(source) source->midi(s,a,b);
}
unsigned Runtime::activeVoices() const noexcept {
    unsigned count=0;for(const auto& source:sources)if(source)count+=source->activeVoices();return count;
}
unsigned Runtime::activeSources() const noexcept {unsigned n=0;for(const auto& s:sources)if(s&&s->activeVoices()>0)++n;return n;}
std::size_t Runtime::memoryLowerBound() const noexcept {
    std::size_t bytes=sizeof(*this)+plan.definition.nodes.capacity()*sizeof(Node)+plan.order.capacity()*sizeof(int);
    std::array<const SSSharedPCM*,maxSources*33> counted{};int count=0;
    for(const auto& node:plan.definition.nodes){
        bytes+=node.inputs.capacity()*sizeof(int);
        if(node.kind==Kind::source){
            const auto& layer=node.source.layers[0];
            const auto addRecording=[&](const SSSharedPCM* pcm){
                if(pcm&&count<int(counted.size())&&std::find(counted.begin(),counted.begin()+count,pcm)==counted.begin()+count){
                    counted[count++]=pcm;bytes+=sspcm_resident_bytes(pcm);
                }
            };
            addRecording(layer.pcm.get());
            if(layer.bank)for(const auto& pcm:layer.bank->recordings)addRecording(pcm.get());
        }
    }
    for(const auto& node:stageMemory)for(const auto& stage:node)for(const auto& channel:stage)bytes+=channel.delay.capacity()*sizeof(float);
    for(const auto& source:sources)if(source)bytes+=source->fixedMemoryBytes();
    return bytes;
}
void Runtime::render(float* l,float* r,int frames,float trim,float macro,const Plan* controls,const EvolutionControls& evolution) noexcept {
    if(!good||!l||frames<=0)return;
    trim=std::isfinite(trim)?std::clamp(trim,0.0f,4.0f):0;
    macro=std::isfinite(macro)?std::clamp(macro,-1.0f,1.0f):0;
    const auto& settings=controls?*controls:plan;
    const auto& e=settings.definition.evolution;
    const auto unit=[](float v){return std::isfinite(v)?std::clamp(v,0.0f,1.0f):0.0f;};
    const float amount=unit(evolution.evolution)*e.depth,tension=unit(evolution.tension),
        texture=2*unit(evolution.texture)-1,space=unit(evolution.space),intensity=unit(evolution.intensity);
    // Coordinates correspond to the defined source order, never the topological order.
    std::array<float,maxNodes> blend{};blend.fill(1.f);
    std::array<int,maxSources> slots{};int count=0;
    for(int i=0;i<int(settings.definition.nodes.size());++i)if(settings.definition.nodes[i].kind==Kind::source&&count<maxSources)slots[count++]=i;
    const float x=unit(evolution.blendX),y=unit(evolution.blendY),mix=unit(evolution.blendAmount);
    std::array<float,4> w{(1-x)*(1-y),x*(1-y),(1-x)*y,x*y};
    if(count==1)w={1,0,0,0};else if(count==2)w={1-x,x,0,0};else if(count==3)w={(1-x)*(1-y),x*(1-y),y,0};
    for(int j=0;j<count;++j)blend[slots[j]]=1-mix+mix*std::sqrt(w[j]);
    const auto coefficient=[this](float hz){return std::tan(std::numbers::pi_v<float>*std::clamp(hz,20.0f,float(rate*.45))/float(rate));};
    const double bpm=plan.followsTempo&&std::isfinite(evolution.beatStep)&&evolution.beatStep>0
        ?std::clamp(evolution.beatStep*rate*60.,20.,400.):120.;
    int spanOffset=0;
    if(resetControls){
        for(int i:plan.order){const auto& node=settings.definition.nodes[i];gains[i]=node.enabled?node.gain:0;pans[i]=node.pan;
            poles[i]=targetPoles[i]=std::exp(-2.0f*std::numbers::pi_v<float>*std::min(node.cutoff,float(rate*.45))/float(rate));
            firstG[i]=targetG[i]=coefficient(node.cutoff);secondG[i]=targetSecondG[i]=coefficient(node.secondFilter.cutoff);
            thirdG[i]=targetThirdG[i]=coefficient(node.thirdFilter.cutoff);}
        resetControls=false;
    }
    while(frames>0){
        const int n=std::min(frames,quantum-clock);
        if(clock==0){
            // Absolute sample time gives callback-partition-independent free evolution.
            // Sync uses the host beat position; stopped audition uses a 120 BPM clock.
            double cycles=0;
            if(e.enabled){
                const double beat=std::isfinite(evolution.beatStart)&&std::isfinite(evolution.beatStep)
                    ?evolution.beatStart+spanOffset*evolution.beatStep:double(elapsedSamples)*2/rate;
                cycles=(e.sync?beat/e.beats:double(elapsedSamples)/(rate*e.seconds))+e.phase;
                cycles=std::isfinite(cycles)?cycles:0;
            }
            for(int i:plan.order){
                const auto& node=settings.definition.nodes[i];
                float field=0;
                if(e.enabled){
                    const double phase=2*std::numbers::pi*((cycles-std::floor(cycles))+.173*(node.id%7));
                    field=float(.72*std::sin(phase)+.28*std::sin(3*phase+.8));
                    const float side=node.id%2? -1.0f:1.0f;
                    const bool source=node.kind==Kind::source;
                    evolutionGains[i]=source?std::clamp(1+side*texture*.65f+amount*field*.65f,.12f,1.85f):
                        node.kind==Kind::output?.35f+.85f*intensity:1;
                    evolutionPans[i]=source?std::clamp(node.pan+space*(side*.2f+amount*field*.65f),-1.0f,1.0f):node.pan;
                    // Native routes are prepared with each source: no patch rebuild or voice retrigger.
                    evolutionMacros[i]=std::clamp(smoothedMacro+tension*.65f+amount*field*.35f,-1.0f,1.0f);
                    const auto& f=node.field;
                    if(f.shape!=FieldShape::legacy){
                        field=evaluateField(f.shape,cycles*f.speed+f.phase);
                        // Independent source/branch roles: signed, bounded depth per destination.
                        evolutionGains[i]=std::clamp(1+amount*field*f.gain+texture*f.texture+(intensity-.5f)*f.intensity,.06f,1.85f);
                        evolutionPans[i]=std::clamp(node.pan+space*amount*field*f.pan,-1.0f,1.0f);
                        evolutionMacros[i]=std::clamp(smoothedMacro+tension*f.tension+amount*field*f.tone,-1.0f,1.0f);
                    }
                }
                if(node.kind==Kind::filter){
                    const auto& f=node.field;
                    const float extra=!e.enabled?0:f.shape==FieldShape::legacy?
                        amount*field*1.6f+tension*1.25f+(intensity-.5f)*.8f:
                        amount*field*f.tone+tension*f.tension+(intensity-.5f)*f.intensity;
                    const float cutoff=std::clamp(node.cutoff*std::exp2(node.motionOctaves*std::max(0.0f,smoothedMacro)+extra),20.0f,float(rate*.45));
                    targetPoles[i]=std::exp(-2.0f*std::numbers::pi_v<float>*cutoff/float(rate));
                    if(node.filter.model!=FilterModel::legacy){targetG[i]=coefficient(cutoff);
                        const float motion=std::exp2(node.motionOctaves*std::max(0.f,smoothedMacro));
                        if(node.dualFilter)targetSecondG[i]=coefficient(node.secondFilter.cutoff*motion);
                        if(node.tripleFilter)targetThirdG[i]=coefficient(node.thirdFilter.cutoff*motion);}
                }
            }
        }
        for(int i:plan.order){
            auto& buf=scratch[i];const auto& node=settings.definition.nodes[i];
            std::fill_n(buf[0].data(),n,0.0f);std::fill_n(buf[1].data(),n,0.0f);
            if(sources[i])sources[i]->renderFixed(buf[0].data(),buf[1].data(),n,1,e.enabled?evolutionMacros[i]:smoothedMacro,bpm);
            for(int edge=0;edge<plan.inputCounts[i];++edge){const auto& input=scratch[plan.inputs[i][edge]];
                for(int k=0;k<n;++k){buf[0][k]+=input[0][k];buf[1][k]+=input[1][k];}}
            // Per-sample smoothing is inexpensive and independent of callback partitioning.
            // The native control clock and coefficient targets run at 64 samples, not per sample.
            float motion=smoothedMacro;
            for(int k=0;k<n;++k){
                motion+=(macro-motion)*smoothing;
                const float target=node.enabled?std::clamp(node.gain*blend[i]*(1+node.motionGain*std::max(0.0f,motion))*(e.enabled?evolutionGains[i]:1),0.0f,1.0f):0;
                gains[i]+=(target-gains[i])*smoothing;pans[i]+=((e.enabled?evolutionPans[i]:node.pan)-pans[i])*smoothing;
                if(node.kind==Kind::filter){
                    if(node.filter.model==FilterModel::legacy)poles[i]+=(targetPoles[i]-poles[i])*smoothing;
                    else {firstG[i]+=(targetG[i]-firstG[i])*smoothing;secondG[i]+=(targetSecondG[i]-secondG[i])*smoothing;
                        if(node.tripleFilter)thirdG[i]+=(targetThirdG[i]-thirdG[i])*smoothing;}
                }
                const float gl=gains[i]*(1-std::max(0.0f,pans[i])),gr=gains[i]*(1+std::min(0.0f,pans[i]));
                for(int c=0;c<2;++c){float v=buf[c][k];
                    if(node.kind==Kind::filter){
                        if(node.filter.model==FilterModel::legacy){filterState[i][c]=(1-poles[i])*v+poles[i]*filterState[i][c];
                            if(std::abs(filterState[i][c])<1e-20f)filterState[i][c]=0;v=filterState[i][c];}
                        else {const float a=processStage(v,firstG[i],node.filter,stageMemory[i][0][c]);
                            if(node.dualFilter){const float mix=node.serialMix;
                                const float b=processStage(v+(a-v)*mix,secondG[i],node.secondFilter,stageMemory[i][1][c]);
                                if(node.tripleFilter){
                                    const float d=processStage(v+(b-v)*mix,thirdG[i],node.thirdFilter,stageMemory[i][2][c]);
                                    v=d*mix+(a+b+d)*((1-mix)/3.f);
                                }else v=b*mix+(a+b)*(.5f*(1-mix));}
                            else v=a;
                        }
                    }
                    buf[c][k]=v*(c==0?gl:gr);
                }
            }
        }
        const auto& output=scratch[plan.output];
        for(int k=0;k<n;++k){smoothedMacro+=(macro-smoothedMacro)*smoothing;smoothedTrim+=(trim-smoothedTrim)*smoothing;
            fade=std::min(1.0f,fade+float(1/(rate*.005)));
            float a=output[0][k]*smoothedTrim*fade,b=output[1][k]*smoothedTrim*fade;
            if(settings.definition.protectOutput){
                // Stereo-linked, continuous slope at the knee. Only bound the
                // contribution of this graph, never the destination mix.
                if(!std::isfinite(a)||!std::isfinite(b))a=b=0;
                const float peak=std::max(std::abs(a),std::abs(b));
                if(peak>.9f){
                    const float excess=peak-.9f;
                    const float scale=(.9f+.09f*(excess/(excess+.09f)))/peak;
                    a*=scale;b*=scale;
                }
            }
            l[k]+=r?a:.5f*(a+b);if(r)r[k]+=b;
        }
        clock=(clock+n)%quantum;elapsedSamples+=std::uint64_t(n);spanOffset+=n;frames-=n;l+=n;if(r)r+=n;
    }
}
}
