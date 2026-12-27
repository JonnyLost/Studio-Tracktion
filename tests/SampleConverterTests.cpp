// SPDX-License-Identifier: GPL-3.0-or-later
#include "../tools/sample-converter/RecoveryInventory.h"
#include <cassert>
#include <iostream>
#include <sstream>
using namespace studio::sampleconverter;
namespace recovery=studio::recovery;
static bool fails(const auto& fn){try{fn();return false;}catch(const std::exception&){return true;}}
static std::string readAll(const fs::path& f){std::ifstream in(f,std::ios::binary);return {std::istreambuf_iterator<char>(in),{}};}
static void put(const fs::path& f,const std::string& content){std::ofstream out(f,std::ios::binary);out.write(content.data(),content.size());assert(out);}
int main(){
    TempDirectory tmp(fs::canonical(fs::temp_directory_path()));
    auto source=tmp.path/"Source",dest=tmp.path/"Destination";
    fs::create_directories(source/"Woodwinds");fs::create_directories(dest);
    std::atomic<bool> cancel{false};
    Pcm pcm{16,2,44100,0,44100,false};
    std::string samples;
    for(unsigned i=0;i<pcm.frames;++i){
        auto v=int(12000*std::sin(i*2*3.141592653589793*440/44100));
        for(int ch=0;ch<2;++ch){samples.push_back(char(v&255));samples.push_back(char((v>>8)&255));}
    }
    auto raw=source/"Woodwinds"/"Flute.audio";put(raw,samples);
    std::istringstream in(samples);std::ostringstream out;
    recovery::convert(in,out,samples.size(),pcm,cancel);
    auto wave=source/"Container.audio";put(wave,out.str());
    auto items=inventory(source,dest,cancel);assert(items.size()==2);
    assert(fails([&]{analyze(raw,std::nullopt,cancel);}));
    assert(analyze(raw,pcm,cancel).raw);assert(!analyze(wave,std::nullopt,cancel).raw);
    auto hash=[](const fs::path& p){return std::to_string(std::hash<std::string>{}(readAll(p)));};
    auto a=convertOne(items[0],std::nullopt,hash,cancel);
    auto b=convertOne(items[1],pcm,hash,cancel);
    assert(!a.reused&&!b.reused&&a.outputHash==b.outputHash);
    assert(readAll(dest/"Woodwinds"/"Flute.wav")==out.str());
    assert(readAll(raw)==samples&&readAll(wave)==out.str());
    assert(convertOne(items[1],pcm,hash,cancel).reused);
    const auto body=source/"Body.pwav";
    put(body,"unidentified body encoding");
    assert(inventory(source,dest,cancel).size()==2);
    assert(inventory(source,dest,cancel,profiles[1]).size()==3);
    assert(fails([&]{analyze(body,pcm,cancel);}));
    put(body,out.str());
    assert(!analyze(body,std::nullopt,cancel).raw);
    fs::remove(body);
    assert(proposedLayout("Tone_0001102c.audio",profiles[1])->channels==1);
    assert(familyKey("  _0001102C 	")=="0001102c");
    assert(!proposedLayout("Tone_0001102c.audio",profiles[2]));
    // IO suffixes are separately scoped proposals, not verified raw layouts.
    const auto& io=profiles[3];
    assert(std::string_view(io.id)=="IO"&&requiresRawFamily(io));
    assert(!requiresRawFamily(profiles[2]));
    assert(proposedLayout("Tone_0001102C.audio",io)->channels==1);
    assert(proposedLayout("Tone_0002102C.audio",io)->channels==2);
    assert(proposedLayout("Tone_0002182C.audio",io)->bits==24);
    assert(!proposedLayout("Tone_0001182C.audio",io));
    assert(!proposedLayout("Tone_unknown.audio",io));
    assert(inventory(source,dest,cancel,io).size()==2);
    // JABB1: independent audited mono/stereo proposals; unknown formats
    // and non-observed 24-bit suffixes require independent evidence.
    const auto& jabb=profiles[4];
    assert(std::string_view(jabb.id)=="JABB"&&requiresRawFamily(jabb));
    const auto jabbMono=proposedLayout("Tone_0001102C.audio",jabb);
    const auto jabbStereo=proposedLayout("Tone_0002102C.audio",jabb);
    assert(jabbMono&&jabbMono->bits==16&&jabbMono->channels==1&&jabbMono->rate==44100&&!jabbMono->bigEndian);
    assert(jabbStereo&&jabbStereo->bits==16&&jabbStereo->channels==2&&jabbStereo->rate==44100&&!jabbStereo->bigEndian);
    assert(!proposedLayout("Tone_0001182C.audio",jabb)&&!proposedLayout("Tone_0002182C.audio",jabb));
    assert(!proposedLayout("Tone_abc123ff.audio",jabb));
    assert(inventory(source,dest,cancel,jabb).size()==2);

    // COMB1: explicit two-family profile; both proposed formats still
    // require operator audition and fresh approval in this profile.
    const auto& comb=profiles[5];
    assert(std::string_view(comb.id)=="COMB"&&requiresRawFamily(comb));
    const auto combMono=proposedLayout("Tone_0001102C.audio",comb);
    const auto combStereo=proposedLayout("Tone_0002102C.audio",comb);
    assert(combMono&&combMono->bits==16&&combMono->channels==1&&combMono->rate==44100&&!combMono->bigEndian);
    assert(combStereo&&combStereo->bits==16&&combStereo->channels==2&&combStereo->rate==44100&&!combStereo->bigEndian);
    assert(!proposedLayout("Tone_0001182C.audio",comb)&&!proposedLayout("Tone_0002182C.audio",comb));
    assert(!proposedLayout("Tone_unknown.audio",comb));
    assert(inventory(source,dest,cancel,comb).size()==2);

    // WORLD1: source-definition audit found only these two PCM proposals.
    const auto& world=profiles[6];
    assert(std::string_view(world.id)=="WORLD"&&requiresRawFamily(world));
    const auto worldMono=proposedLayout("Tone_0001102C.audio",world);
    const auto worldStereo=proposedLayout("Tone_0002102C.audio",world);
    assert(worldMono&&worldMono->bits==16&&worldMono->channels==1&&worldMono->rate==44100&&!worldMono->bigEndian);
    assert(worldStereo&&worldStereo->bits==16&&worldStereo->channels==2&&worldStereo->rate==44100&&!worldStereo->bigEndian);
    assert(!proposedLayout("Tone_0001182C.audio",world)&&!proposedLayout("Tone_0002182C.audio",world));
    assert(!proposedLayout("Tone_unknown.audio",world));
    assert(inventory(source,dest,cancel,world).size()==2);

    // HARPS1: both audited families remain stereo, with separate depth proposals.
    const auto& harps=profiles[7];
    assert(std::string_view(harps.id)=="HARPS"&&requiresRawFamily(harps));
    const auto harp16=proposedLayout("Tone_0002102C.audio",harps);
    const auto harp24=proposedLayout("Tone_0002182C.audio",harps);
    assert(harp16&&harp16->bits==16&&harp16->channels==2&&harp16->rate==44100&&!harp16->bigEndian);
    assert(harp24&&harp24->bits==24&&harp24->channels==2&&harp24->rate==44100&&!harp24->bigEndian);
    assert(!proposedLayout("Tone_0001102C.audio",harps)&&!proposedLayout("Tone_0001182C.audio",harps));
    assert(!proposedLayout("Tone_unknown.audio",harps));
    assert(garritanSuffix("Tone_abc123ff.audio")=="abc123ff");
    assert(!proposedLayout("Tone_abc123ff.audio",profiles[0]));
    verifyHashes(source,dest,"Woodwinds/Flute.audio","Woodwinds/Flute.wav",b.sourceHash,b.outputHash,hash);
    assert(fails([&]{verifyHashes(source,dest,"../Source/Container.audio","../Source/Container.wav",a.sourceHash,a.outputHash,hash);}));
    assert(fails([&]{verifyHashes(source,dest,"Woodwinds/Flute.audio","Woodwinds/Flute.wav",b.sourceHash,"wrong",hash);}));
    put(dest/"Woodwinds"/"Flute.wav","existing user file");
    assert(fails([&]{convertOne(items[1],pcm,hash,cancel);}));
    assert(readAll(dest/"Woodwinds"/"Flute.wav")=="existing user file");
    put(source/"Woodwinds"/"flute.wav",out.str());
    assert(fails([&]{inventory(source,dest,cancel);}));
    fs::remove(source/"Woodwinds"/"flute.wav");
    assert(fails([&]{inventory(source,source,cancel);}));
    fs::create_directory(source/"nested");
    assert(fails([&]{inventory(source,source/"nested",cancel);}));
    auto bad=source/"noise.audio";put(bad,std::string(4096,0));
    assert(fails([&]{analyze(bad,pcm,cancel);}));
    std::string noise;
    uint32_t seed=401;
    for(int j=0;j<16384;++j){
        seed=1664525u*seed+1013904223u;
        const auto v=(seed>>18);
        noise.push_back(char(v&255));noise.push_back(char((v>>8)&255));
    }
    const auto perc=source/"Perc.audio";
    put(perc,noise);
    assert(fails([&]{analyze(perc,pcm,cancel);}));
    const auto inspection=analyze(perc,pcm,cancel,true);
    assert(inspection.score<.15&&inspection.pcm.frames==8192);
    const Item hit{perc,"Perc.audio",dest/"Perc.wav"};
    IndividualApproval approval{hit.relative,hash(perc),"Independent synthetic fixture layout and audition",inspection.pcm};
    assert(fails([&]{convertOne(hit,pcm,hash,cancel,8193,&approval);}));
    auto rejected=approval;
    rejected.sourceHash="changed";
    assert(fails([&]{convertOne(hit,pcm,hash,cancel,0,&rejected);}));
    const auto approvedHit=convertOne(hit,pcm,hash,cancel,0,&approval);
    assert(approvedHit.format.pcm.frames==8192&&readAll(perc)==noise);
    // JABB1.1: a 368-byte raw click is 184 mono frames. Only an
    // individually approved recording may bypass the bulk size floor.
    std::string click(368, '\0');
    click[0]=char(0x24); click[1]=char(0x10); click[2]=char(0x90);
    const auto clickFile=source/"BsClick_0001102C.audio";
    put(clickFile,click);
    const auto mono=*jabbMono;
    assert(fails([&]{analyze(clickFile,mono,cancel);}));
    const auto shortPreview=analyze(clickFile,mono,cancel,true);
    assert(shortPreview.raw&&shortPreview.pcm.frames==184);
    const Item shortHit{clickFile,"BsClick_0001102C.audio",dest/"BsClick_0001102C.wav"};
    IndividualApproval shortApproval{shortHit.relative,hash(clickFile),"Review fixture",shortPreview.pcm};
    assert(fails([&]{convertOne(shortHit,mono,hash,cancel);}));
    assert(fails([&]{convertOne(shortHit,mono,hash,cancel,185,&shortApproval);}));
    const auto shortResult=convertOne(shortHit,mono,hash,cancel,0,&shortApproval);
    assert(shortResult.format.pcm.frames==184&&readAll(clickFile)==click);
    assert(readAll(shortHit.output).substr(44)==click);
    const auto misaligned=source/"OddClick.audio";put(misaligned,click+"x");
    assert(fails([&]{analyze(misaligned,mono,cancel,true);}));
    const auto empty=source/"EmptyClick.audio";put(empty,"");
    assert(fails([&]{analyze(empty,mono,cancel,true);}));
    fs::remove(misaligned);fs::remove(empty);fs::remove(clickFile);
    auto fakeSha=[](const fs::path& p){return std::string(64,p.extension()==".wav"?'b':'a');};
    Receipt hitReceipt{"Perc.audio","Perc.wav",fakeSha(perc),fakeSha(hit.output),approval.evidence,inspection.pcm};
    RecoveryInventory libraryRecovery;
    libraryRecovery.accept(hitReceipt,hitReceipt);
    libraryRecovery.accept(hitReceipt,hitReceipt);
    assert(libraryRecovery.verified.size()==1&&libraryRecovery.duplicateReceipts==1);
    assert(reuseVerified(hit,hitReceipt,fakeSha,cancel).reused);
    auto conflict=hitReceipt;conflict.wavHash=std::string(64,'c');
    assert(fails([&]{libraryRecovery.accept(hitReceipt,conflict);}));
    libraryRecovery.accept(conflict,conflict);
    assert(libraryRecovery.conflicts.count("perc.audio")==1);
    assert(fails([&]{recordingKey("../Perc.audio");}));
    cancel=true;
    assert(fails([&]{reuseVerified(hit,hitReceipt,fakeSha,cancel);}));
    cancel=false;
    auto linked=dest/"linked.wav";fs::create_symlink(raw,linked);
    assert(fails([&]{convertOne({raw,"linked.audio",linked},pcm,hash,cancel);}));
    // NL1.2: all four suffix proposals, mixed channel/bit-depth data,
    // and source SFZ loop bounds. A recognized suffix is not approval.
    auto library=tmp.path/"GPO4",source2=library/"Samples",dest2=tmp.path/"Mixed";
    fs::create_directories(source2);fs::create_directories(dest2);
    fs::create_directories(library/"Instruments");
    for(unsigned ch:{1u,2u})for(unsigned depth:{16u,24u}){
        const std::string suffix=std::string("000")+std::to_string(ch)+(depth==16?"10":"18")+"2C";
        auto file=source2/("Tone_"+suffix+".audio");
        const auto proposed=proposedLayout(file);
        assert(proposed&&proposed->channels==ch&&proposed->bits==depth&&proposed->rate==44100&&!proposed->bigEndian);
        std::string bytes;
        for(unsigned i=0;i<12000;++i){
            auto v=int((depth==16?12000:3072000)*std::sin(i*2*3.141592653589793*440/44100));
            for(unsigned j=0;j<ch;++j)for(unsigned k=0;k<depth/8;++k)bytes.push_back(char((unsigned(v)>>(8*k))&255));
        }
        put(file,bytes);
    }
    assert(!proposedLayout("Tone_0003102C.audio"));
    assert(!proposedLayout("Tone_0001102C.wav"));
    assert(!proposedLayout("Tone0001102C.audio"));
    assert(proposedLayout("tone_0001182c.AUDIO")->bits==24);
    put(library/"Instruments"/"Test.sfz","<group> loop_mode=loop_continuous loop_start=1000 loop_end=11000\n<region> sample=Tone_0001102C.audio\n");
    put(library/"Instruments"/"Unresolved.sfz","<region> sample=$unknown\n");
    auto mixed=inventory(source2,dest2,cancel);
    assert(mixed.size()==4);
    const auto bounds=loopEvidence(source2,mixed,cancel);
    assert(bounds.parsed==1&&bounds.unparsed==1&&bounds.required(source2/"Tone_0001102C.audio")==11001);
    for(const auto& item:mixed){
        assert(fails([&]{convertOne(item,std::nullopt,hash,cancel);}));
        auto p=proposedLayout(item.source);
        auto f=analyze(item.source,p,cancel);
        assert(f.pcm.frames==12000);
        assert(fails([&]{convertOne(item,p,hash,cancel,12001);}));
        assert(!fs::exists(item.output));
        auto converted=convertOne(item,p,hash,cancel,bounds.required(item.source));
        assert(converted.format.pcm.channels==p->channels&&converted.format.pcm.bits==p->bits);
        assert(convertOne(item,p,hash,cancel,bounds.required(item.source)).reused);
    }
    std::cout<<"NL1.2: mixed suffix layout, no unapproved raw conversion, loop bounds and preservation checks passed.\n";
    // Independently varying L/R fixture: preserve stereo interleaving and
    // source bytes; no normalization or mono fold-down.
    auto combSource=tmp.path/"COMB"/"Samples",combDest=tmp.path/"COMB-WAV";
    fs::create_directories(combSource);fs::create_directories(combDest);
    const auto combFile=combSource/"Stereo_0002102C.audio";
    std::string stereoBytes;
    for(unsigned i=0;i<12000;++i){
        const int v[2]={int(9000*std::sin(i*.06)),int(5000*std::sin(i*.04))};
        for(int ch:v){stereoBytes.push_back(char(ch&255));stereoBytes.push_back(char((ch>>8)&255));}
    }
    put(combFile,stereoBytes);
    const auto combItems=inventory(combSource,combDest,cancel,comb);
    assert(combItems.size()==1);
    assert(fails([&]{convertOne(combItems.front(),std::nullopt,hash,cancel);}));
    const auto combResult=convertOne(combItems.front(),combStereo,hash,cancel);
    assert(combResult.format.pcm.frames==12000&&combResult.format.pcm.channels==2);
    assert(readAll(combItems.front().output).substr(44)==stereoBytes&&readAll(combFile)==stereoBytes);
    std::cout<<"COMB1: scoped mono/stereo proposals and lossless stereo preservation passed.\n";
    // Same stereo payload through the World profile, without downmix or gain changes.
    const auto worldDest=tmp.path/"WORLD-WAV";fs::create_directories(worldDest);
    const auto worldItems=inventory(combSource,worldDest,cancel,world);
    assert(worldItems.size()==1);
    assert(fails([&]{convertOne(worldItems.front(),std::nullopt,hash,cancel);}));
    const auto worldResult=convertOne(worldItems.front(),worldStereo,hash,cancel);
    assert(worldResult.format.pcm.frames==12000&&worldResult.format.pcm.channels==2);
    assert(readAll(worldItems.front().output).substr(44)==stereoBytes&&readAll(combFile)==stereoBytes);
    std::cout<<"WORLD1: scoped mono/stereo proposals and lossless stereo preservation passed.\n";
    // HARPS1: independently varying L/R, including the low 8 bits of 24-bit
    // samples, must survive the WAV conversion byte for byte.
    {
        const auto src=tmp.path/"HARPS"/"Samples",wavDest=tmp.path/"HARPS-WAV";
        fs::create_directories(src);fs::create_directories(wavDest);
        const auto raw16=src/"Stereo16_0002102C.audio",raw24=src/"Stereo24_0002182C.audio";
        put(raw16,stereoBytes);
        std::string payload24;
        for(unsigned i=0;i<12000;++i){
            const int lr[2]={int(3072000*std::sin(i*.06)),int(1536279*std::sin(i*.04))};
            for(int v:lr)for(unsigned k=0;k<3;++k)payload24.push_back(char((unsigned(v)>>(8*k))&255));
        }
        put(raw24,payload24);
        const auto items=inventory(src,wavDest,cancel,harps);
        assert(items.size()==2);
        for(const auto& item:items){
            const auto proposal=proposedLayout(item.source,harps);
            assert(proposal&&fails([&]{convertOne(item,std::nullopt,hash,cancel);}));
            const auto expected=proposal->bits==24?payload24:stereoBytes;
            const auto result=convertOne(item,proposal,hash,cancel);
            assert(result.format.pcm.frames==12000&&result.format.pcm.channels==2&&result.format.pcm.bits==proposal->bits);
            assert(readAll(item.output).substr(44)==expected&&readAll(item.source)==expected);
            assert(convertOne(item,proposal,hash,cancel).reused);
        }
        std::cout<<"HARPS1: original 16/24-bit stereo sample payloads preserved.\n";
    }
    // WORLD1.1: low-scoring stereo fixture is permitted only by the exact
    // approved batch, with identical payload and no short/misaligned bypass.
    {
    auto exceptionSource=tmp.path/"WorldExceptions",exceptionDest=tmp.path/"WorldExceptions-WAV";
    fs::create_directories(exceptionSource/"Percussion");fs::create_directories(exceptionDest);
    auto rel=worldExceptionPath(worldPercussionExceptions.front());auto relOut=rel;relOut.replace_extension(".wav");
    Item exception{exceptionSource/rel,rel,exceptionDest/relOut};
    std::string noise(5120,'\0');for(size_t i=0;i<noise.size();i+=4){const int v=(i/4)%2?12000:-12000;for(int k=0;k<2;++k){noise[i+2*k]=char(v&255);noise[i+2*k+1]=char((v>>8)&255);}}
    put(exception.source,noise);
    assert(fails([&]{convertOne(exception,worldStereo,hash,cancel);}));
    auto converted=convertWorldException(exception,hash,cancel);
    assert(converted.format.pcm.channels==2&&readAll(exception.output).substr(44)==noise);
    assert(convertWorldException(exception,hash,cancel).reused);
    assert(!isWorldException("Percussion/207 TbtnBowl_0002102C.audio"));
    assert(!isWorldException("Percussion/201 DM-SIS 01_0001102C.audio"));
    assert(!isWorldException("Other/201 DM-SIS 01_0002102C.audio"));
    put(exception.source,noise.substr(0,511));
    assert(fails([&]{convertWorldException(exception,hash,cancel);}));
    put(exception.source,noise.substr(0,128));
    assert(fails([&]{convertWorldException(exception,hash,cancel);}));
    put(exception.source,std::string("RIFF")+noise.substr(4));
    assert(fails([&]{convertWorldException(exception,hash,cancel);}));
    std::cout<<"WORLD1.1: scoped batch exceptions and structural guards passed.\n";
    }
    cancel.store(true);assert(fails([&]{convertOne(items[0],pcm,hash,cancel);}));
    std::cout<<"NL1: verified WAV copy, raw PCM, byte equality, non-overwrite, collision, symlink and cancellation checks passed.\n";
}

