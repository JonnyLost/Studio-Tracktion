// SPDX-License-Identifier: GPL-3.0-or-later
// Render the original reference chord at 48 kHz, key-up at 0.5 seconds.
#include "SoundFontEngine.h"
#include <array>
#include <fstream>
#include <vector>
int main(int argc,char** argv)
{
    if(argc!=3)return 2;
    studio::soundfont::Options options;options.rate=48000;
    studio::soundfont::Engine engine(argv[1],options);if(!engine.select(0,0))return 1;
    std::vector<float> left(24000),right(24000);std::array<float,48000> interleaved{};
    std::ofstream output(argv[2],std::ios::binary);
    for(unsigned key:{48,60,72})engine.midi(0x90,key,100);
    for(int part=0;part<2;++part)
    {
        engine.render(left.data(),right.data(),24000);
        for(size_t i=0;i<left.size();++i){interleaved[2*i]=left[i];interleaved[2*i+1]=right[i];}
        output.write(reinterpret_cast<const char*>(interleaved.data()),sizeof(interleaved));
        for(unsigned key:{48,60,72})engine.midi(0x80,key,0);
    }
    return output?0:1;
}
