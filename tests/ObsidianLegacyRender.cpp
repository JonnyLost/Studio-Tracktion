// SPDX-License-Identifier: GPL-3.0-or-later
// Reproducible legacy render used for byte comparison with the pre-Z1.1 source snapshot.
#include "SynthEngine.h"
#include "ObsidianEngine.h"
#include "tests/ObsidianBenchFixtures.h"
#include <cstdio>
int main(int argc,char** argv){if(argc!=2)return 2;FILE* out=fopen(argv[1],"wb");if(!out)return 1;for(int preset=0;preset<2;++preset){auto d=fixture(preset);for(const auto& node:d.nodes)if(node.kind==studio::obsidian::Kind::source){auto patch=node.source;studio::synth::Engine e(patch,48000);for(int b=0;b<800;++b){if(b==0){e.midi(0x92,48,100);e.midi(0x92,55,85);}if(b==93)e.midi(0xb2,1,64);if(b==131)e.midi(0xe2,32,70);if(b==200)e.midi(0xb2,11,80);if(b==300)e.midi(0xb2,64,127);if(b==400)e.midi(0x82,48,0);if(b==500)e.midi(0xb2,64,0);if(b==650)e.midi(0x82,55,0);float l[256]{},r[256]{};e.render(l,r,256,1,.25f);fwrite(l,4,256,out);fwrite(r,4,256,out);}}}fclose(out);}
