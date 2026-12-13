// SPDX-License-Identifier: GPL-3.0-or-later
#include "../tools/library-comparator/Comparator.h"
#include <iostream>
#include <cassert>
#include <chrono>
using namespace studio::compare;
static void wav(const fs::path& file,int bits,int scale,bool metadata=false,int length=1024,int format=1){
    std::ofstream o(file,std::ios::binary);
    const unsigned bytes=unsigned(length)*unsigned(bits/8),extra=metadata?12:0;
    using studio::recovery::writeLittle;
    o.write("RIFF",4);writeLittle(o,36+bytes+extra,4);o.write("WAVEfmt ",8);
    writeLittle(o,16,4);writeLittle(o,format,2);writeLittle(o,1,2);writeLittle(o,44100,4);
    writeLittle(o,44100*(bits/8),4);writeLittle(o,bits/8,2);writeLittle(o,bits,2);
    if(metadata){o.write("JUNK",4);writeLittle(o,4,4);o.write("test",4);}
    o.write("data",4);writeLittle(o,bytes,4);
    for(int i=0;i<length;++i){const auto v=((i*73)%4000-2000)*scale*(bits==24?256:1);writeLittle(o,std::uint32_t(v),bits/8);}
}
int main(){
    const auto root=fs::temp_directory_path()/("studio-compare-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(root/"A");fs::create_directories(root/"B");
    try{
        const auto a=root/"A",b=root/"B";
        wav(a/"original.wav",16,1);wav(b/"renamed.wav",16,1);
        wav(a/"header.wav",16,2);wav(b/"header_0002102C.wav",24,2,true);
        wav(a/"gain.wav",16,3);wav(b/"gain_0001102C.wav",16,6);
        wav(a/"reverse.wav",16,4);wav(b/"reverse.wav",16,-4);
        wav(a/"trim.wav",16,5,false,1024);wav(b/"trim.wav",16,5,false,512);
        wav(a/"unique.wav",16,7,false,1234);std::ofstream(a/"bad.wav")<<"not wav";
        wav(a/"newname.wav",16,2,false,2048);wav(b/"othername.wav",16,4,false,2048);
        wav(a/"unsupported.wav",16,1,false,1024,3);
        Cancel c=false;auto result=run(a,b,c);
        std::map<std::string,const Row*> rows;
        for(std::size_t i=0;i<result.a.size();++i)rows[result.a[i].relative.string()]=&result.ab[i];
        assert(rows.at("original.wav")->matches[0].type=="identical_wav");
        assert(rows.at("header.wav")->matches[0].type=="identical_pcm");
        assert(rows.at("gain.wav")->matches[0].type=="possible_gain_or_quantization_change");
        assert(std::abs(rows.at("gain.wav")->matches[0].metrics.gain-2)<1e-9);
        assert(rows.at("reverse.wav")->matches[0].type=="possible_polarity_gain_change");
        assert(rows.at("trim.wav")->matches[0].type=="different_length_aligned_comparison");
        assert(rows.at("unique.wav")->status=="no_exact_or_name_match");
        assert(rows.at("bad.wav")->status=="unreadable");
        assert(rows.at("newname.wav")->status=="renamed_waveform_candidates");
        assert(rows.at("newname.wav")->matches[0].basis=="same_format_and_frame_count");
        assert(std::abs(rows.at("newname.wav")->matches[0].metrics.gain-2)<1e-9);
        const auto& m=rows.at("gain.wav")->matches[0].metrics;
        assert(m.highFrequencyValid&&std::abs(m.highFrequencyRatio-1)<1e-9&&std::abs(m.crestRatio-1)<1e-9);
        for(int k=0;k<3;++k)assert(m.sectionValid[k]&&std::abs(m.sectionGain[k]-2)<1e-9);
        const auto& bad=*std::find_if(result.a.begin(),result.a.end(),[](const auto& e){return e.relative=="unsupported.wav";});
        assert(!bad.error.empty()&&bad.header.complete&&bad.header.tag==3&&bad.header.bits==16&&bad.header.rate==44100);
        assert(bad.header.dataBytes==2048&&bad.pcm.frames==0);
        // A forged index collision must not establish a false exact match.
        auto x=analyze(a,a/"gain.wav",c),y=analyze(b,b/"gain_0001102C.wav",c);
        y.fingerprint=x.fingerprint;assert(!samePCM(x,y,c));
        c=true;bool stopped=false;try{run(a,b,c);}catch(const std::exception&){stopped=true;}assert(stopped);
        c=false;bool nested=false;try{run(root,a,c);}catch(const std::exception&){nested=true;}assert(nested);
        fs::remove_all(root);std::cout<<"Library comparator exact PCM, header, gain, polarity, length, invalid WAV and cancellation passed.\n";
    }catch(...){fs::remove_all(root);throw;}
}
