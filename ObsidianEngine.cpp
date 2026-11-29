// SPDX-License-Identifier: GPL-3.0-or-later
#include "ObsidianEngine.h"
#include <algorithm>
#include <cmath>
#include <numbers>
namespace studio::obsidian {
bool compile (const Definition& d, Plan& result, std::string& error) {
    const auto fail = [&] (const char* s) { error = s; return false; };
    if (d.version != 1 || d.nodes.empty() || d.nodes.size() > maxNodes) return fail ("Unsupported graph version or size");
    Plan p; p.definition = d;
    int sourceCount = 0, outputCount = 0;
    std::array<int, maxNodes> degree {};
    for(int i=0;i<(int)d.nodes.size();++i){
        const auto& n=d.nodes[i];
        if(!std::isfinite(n.gain)||n.gain<0||n.gain>1||!std::isfinite(n.pan)||std::abs(n.pan)>1||!std::isfinite(n.cutoff)||n.cutoff<20||n.cutoff>20000)return fail("Invalid module parameter");
        if(n.id<1 || std::count_if(d.nodes.begin(),d.nodes.end(),[&](const auto& x){return x.id==n.id;})!=1)return fail("Duplicate or invalid ID");
        if(n.kind==Kind::source){
            if(!n.inputs.empty()||++sourceCount>maxSources||n.source.count!=1)return fail("Invalid source");
            const auto& patch=n.source;
            if(patch.routeCount<0||patch.routeCount>synth::maxRoutes||patch.mappingCount<0||patch.mappingCount>synth::maxMappings||patch.receive<0||patch.receive>16||!std::isfinite(patch.gain)||patch.gain<0||patch.gain>1)return fail("Invalid source patch");
            const auto& l=n.source.layers[0];
            if(static_cast<unsigned>(l.family)>=6||l.voices<1||l.voices>8)return fail("Invalid source engine");
            for(float v:l.values)if(!std::isfinite(v))return fail("Invalid synthesis parameter");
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
    result=std::move(p); error.clear(); return true;
}
Runtime::Runtime (const Plan& p, double sr) : plan(p), rate(sr) {
    Plan checked;std::string error;
    if(!compile(p.definition,checked,error)||checked.order!=p.order||checked.output!=p.output){good=false;return;}
    if (!std::isfinite(sr) || sr<8000 || sr>192000) { good=false; return; }
    smoothing=float(1-std::exp(-1/(rate*.01)));
    for(int i:plan.order){gains[i]=plan.definition.nodes[i].enabled?plan.definition.nodes[i].gain:0;pans[i]=plan.definition.nodes[i].pan;cutoffs[i]=plan.definition.nodes[i].cutoff;}
    for (int i:plan.order) if (plan.definition.nodes[i].kind==Kind::source) {
        sources[i]=std::make_unique<synth::Engine>(plan.definition.nodes[i].source, sr);
        good = good && sources[i]->valid();
    }
}
void Runtime::clear() noexcept {
    for(auto& s:sources) if(s) s->clear();
    filterState={}; fade=0; smoothedTrim=0;
}
void Runtime::midi(int s,int a,int b) noexcept {
    if(s<0x80 || s>=0xf0 || a<0 || a>127 || b<0 || b>127) return;
    for(auto& source:sources) if(source) source->midi(s,a,b);
}
void Runtime::render(float* l,float* r,int frames,float trim,float macro,const Plan* controls) noexcept {
    if(!good || !l || frames<=0) return;
    trim=std::isfinite(trim)?std::clamp(trim,0.0f,4.0f):0;
    while(frames>0) {
        // A fixed one-sample control quantum makes modulation independent of host block partition.
        // Z1 favors reproducibility; profile before increasing this quantum in future milestones.
        const int n=1;
        for(int i:plan.order) {
            auto& buf=scratch[i]; const auto& node=(controls?controls->definition:plan.definition).nodes[i];
            gains[i]+=(node.enabled?node.gain-gains[i]:-gains[i])*smoothing;
            pans[i]+=(node.pan-pans[i])*smoothing;cutoffs[i]+=(node.cutoff-cutoffs[i])*smoothing;
            for(auto& channel:buf) std::fill_n(channel.data(),n,0.0f);
            if(sources[i]) sources[i]->render(buf[0].data(),buf[1].data(),n,1,macro);
            for(int id:node.inputs) for(int j:plan.order) if(plan.definition.nodes[j].id==id)
                for(int c=0;c<2;++c) for(int k=0;k<n;++k) buf[c][k]+=scratch[j][c][k];
            const auto pole=std::exp(-2.0f*std::numbers::pi_v<float>*std::min(cutoffs[i],float(rate*.45))/float(rate));
            for(int c=0;c<2;++c) for(int k=0;k<n;++k) {
                auto v=buf[c][k];
                if(node.kind==Kind::filter) { filterState[i][c]=(1-pole)*v+pole*filterState[i][c]; v=filterState[i][c]; }
                buf[c][k]=v*gains[i]*(c==0?1-std::max(0.0f,pans[i]):1+std::min(0.0f,pans[i]));
            }
        }
        smoothedTrim += (trim-smoothedTrim)*smoothing;
        fade=std::min(1.0f,fade+float(1/(rate*.005)));
        const auto& out=scratch[plan.output];
        const float a=out[0][0]*smoothedTrim*fade,b=out[1][0]*smoothedTrim*fade;
        *l++ += r ? a : .5f*(a+b); if(r) *r++ += b;
        frames-=n;
    }
}
}
