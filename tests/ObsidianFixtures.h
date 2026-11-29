// Generated from ObsidianFactory.json by tools/obsidian-fixtures.py; do not hand edit.
studio::obsidian::Definition fixture(int preset) {
using namespace studio::obsidian;
Definition d;
if(preset==0) {
{ Node n;n.id=1; n.kind=Kind::source; n.inputs={};n.gain=0.35f; n.pan=-0.18f; n.cutoff=1800.0f;
n.motionGain=-0.15f;n.motionOctaves=0.0f;
n.source.count=1; n.source.gain=0.55f; auto& l=n.source.layers[0];l.family=studio::synth::Family::analog;l.voices=4;l.gain=1;
l.values[0]=1.0f;l.values[1]=0.0f;l.values[2]=0.35f;l.values[3]=0.2f;l.values[4]=0.0f;l.values[5]=0.0f;l.values[6]=550.0f;l.values[7]=0.18f;l.values[8]=0.4f;l.values[9]=2.8f;l.values[10]=2.0f;l.values[11]=0.6f;l.values[12]=3.0f;l.values[13]=0.005f;l.values[14]=0.18f;l.values[15]=0.75f;l.values[16]=0.25f;l.values[17]=0.07f;l.values[18]=0.08f;l.values[19]=0.4f;l.values[20]=0.5f;l.values[21]=2.0f;l.values[22]=0.5f;l.values[23]=0.0f;l.values[24]=0.0f;n.source.routes[n.source.routeCount++]={studio::synth::Source::macro,{0,6,20.0f,20000.0f,true},0.34f};n.source.routes[n.source.routeCount++]={studio::synth::Source::macro,{0,18,0.0f,1.0f,false},0.3f};d.nodes.push_back(std::move(n));}
{ Node n;n.id=2; n.kind=Kind::source; n.inputs={};n.gain=0.24f; n.pan=0.18f; n.cutoff=1800.0f;
n.motionGain=0.65f;n.motionOctaves=0.0f;
n.source.count=1; n.source.gain=0.55f; auto& l=n.source.layers[0];l.family=studio::synth::Family::wavetable;l.voices=4;l.gain=1;
l.values[0]=1.0f;l.values[1]=3.0f;l.values[2]=0.3f;l.values[3]=0.2f;l.values[4]=0.0f;l.values[5]=3.5f;l.values[6]=2.0f;l.values[7]=0.65f;l.values[8]=4.0f;l.values[9]=0.35f;l.values[10]=2.0f;l.values[11]=0.05f;l.values[12]=0.08f;l.values[13]=0.0f;l.values[14]=0.0f;l.values[15]=1.0f;l.values[16]=0.0f;l.values[17]=0.0f;l.values[18]=0.0f;l.values[19]=0.0f;l.values[20]=0.0f;l.values[21]=0.0f;l.values[22]=0.0f;l.values[23]=0.0f;l.values[24]=0.0f;l.values[25]=0.0f;l.values[26]=0.0f;l.values[27]=0.0f;l.values[28]=0.0f;l.values[29]=0.0f;l.values[30]=0.0f;n.source.routes[n.source.routeCount++]={studio::synth::Source::macro,{0,12,0.0f,1.0f,false},0.65f};n.source.routes[n.source.routeCount++]={studio::synth::Source::macro,{0,11,0.05f,20.0f,true},0.12f};d.nodes.push_back(std::move(n));}
{ Node n;n.id=3; n.kind=Kind::mixer; n.inputs={1,2};n.gain=1.0f; n.pan=0.0f; n.cutoff=1800.0f;
n.motionGain=0.0f;n.motionOctaves=0.0f;
d.nodes.push_back(std::move(n));}
{ Node n;n.id=4; n.kind=Kind::filter; n.inputs={3};n.gain=1.0f; n.pan=0.0f; n.cutoff=950.0f;
n.motionGain=0.0f;n.motionOctaves=2.2f;
d.nodes.push_back(std::move(n));}
{ Node n;n.id=5; n.kind=Kind::output; n.inputs={4};n.gain=0.65f; n.pan=0.0f; n.cutoff=1800.0f;
n.motionGain=0.0f;n.motionOctaves=0.0f;
d.nodes.push_back(std::move(n));}
}
if(preset==1) {
{ Node n;n.id=1; n.kind=Kind::source; n.inputs={};n.gain=0.35f; n.pan=-0.18f; n.cutoff=1800.0f;
n.motionGain=-0.15f;n.motionOctaves=0.0f;
n.source.count=1; n.source.gain=0.55f; auto& l=n.source.layers[0];l.family=studio::synth::Family::physical;l.voices=4;l.gain=1;
l.values[0]=2.0f;l.values[1]=0.18f;l.values[2]=0.7f;l.values[3]=0.25f;l.values[4]=0.5f;l.values[5]=0.2f;l.values[6]=0.35f;l.values[7]=0.45f;l.values[8]=0.15f;l.values[9]=0.5f;l.values[10]=0.35f;l.values[11]=0.4f;l.values[12]=0.12f;l.values[13]=0.65f;l.values[14]=0.55f;l.values[15]=0.12f;l.values[16]=0.5f;l.values[17]=0.5f;l.values[18]=0.55f;l.values[19]=0.8f;l.values[20]=0.18f;n.source.routes[n.source.routeCount++]={studio::synth::Source::macro,{0,1,0.0f,1.0f,false},0.65f};n.source.routes[n.source.routeCount++]={studio::synth::Source::macro,{0,10,0.0f,1.0f,false},0.3f};d.nodes.push_back(std::move(n));}
{ Node n;n.id=2; n.kind=Kind::source; n.inputs={};n.gain=0.16f; n.pan=0.18f; n.cutoff=1800.0f;
n.motionGain=0.9f;n.motionOctaves=0.0f;
n.source.count=1; n.source.gain=0.55f; auto& l=n.source.layers[0];l.family=studio::synth::Family::fm;l.voices=4;l.gain=1;
l.values[0]=0.0f;l.values[1]=0.03f;l.values[2]=0.65f;l.values[3]=2.0f;l.values[4]=1.0f;l.values[5]=0.8f;l.values[6]=0.45f;l.values[7]=0.25f;l.values[8]=0.75f;l.values[9]=2.0f;l.values[10]=2.0f;l.values[11]=0.1f;l.values[12]=0.005f;l.values[13]=0.28f;l.values[14]=0.64f;l.values[15]=0.18f;l.values[16]=3.0f;l.values[17]=0.14f;l.values[18]=0.005f;l.values[19]=0.2f;l.values[20]=0.4f;l.values[21]=0.17f;l.values[22]=4.0f;l.values[23]=0.07f;l.values[24]=0.005f;l.values[25]=0.18f;l.values[26]=0.55f;l.values[27]=0.13f;l.values[28]=0.0f;l.values[29]=0.0f;l.values[30]=0.5f;l.values[31]=5.0f;n.source.routes[n.source.routeCount++]={studio::synth::Source::macro,{0,11,0.0f,1.0f,false},0.5f};n.source.routes[n.source.routeCount++]={studio::synth::Source::macro,{0,1,0.0f,1.0f,false},0.38f};d.nodes.push_back(std::move(n));}
{ Node n;n.id=3; n.kind=Kind::mixer; n.inputs={1,2};n.gain=1.0f; n.pan=0.0f; n.cutoff=1800.0f;
n.motionGain=0.0f;n.motionOctaves=0.0f;
d.nodes.push_back(std::move(n));}
{ Node n;n.id=4; n.kind=Kind::filter; n.inputs={3};n.gain=1.0f; n.pan=0.0f; n.cutoff=1600.0f;
n.motionGain=0.0f;n.motionOctaves=1.8f;
d.nodes.push_back(std::move(n));}
{ Node n;n.id=5; n.kind=Kind::output; n.inputs={4};n.gain=0.65f; n.pan=0.0f; n.cutoff=1800.0f;
n.motionGain=0.0f;n.motionOctaves=0.0f;
d.nodes.push_back(std::move(n));}
}
return d;}
