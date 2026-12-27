// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "../../GarritanAudio.h"
#include "../../StudioSfz.h"
#include <filesystem>
#include <fstream>
#include <map>
#include <functional>
#include <cctype>
#include <system_error>
#include <cstdlib>
#include <unistd.h>

namespace studio::sampleconverter {
namespace fs=std::filesystem;
using recovery::Pcm;
struct Item { fs::path source, relative, output; };
inline std::string lower(std::string s) {
    for(auto& c:s)c=static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
inline bool within(const fs::path& root,const fs::path& p) {
    auto a=root.begin(),b=p.begin();
    for(;a!=root.end();++a,++b)if(b==p.end()||*a!=*b)return false;
    return true;
}
inline void checkNoLinks(const fs::path& p) {
    fs::path current;
    for(const auto& part:p){
        current/=part;
        if(fs::is_symlink(fs::symlink_status(current)))
            throw std::runtime_error("Symbolic links are not supported in conversion paths.");
    }
}
inline fs::path normalized(const fs::path& p) {
    auto a=fs::absolute(p).lexically_normal();
    // macOS standard /var and /tmp can be aliases; callers use canonical
    // selected roots, but nested links are rejected.
    return a;
}
inline void checkRoots(const fs::path& source,const fs::path& destination) {
    if(!fs::is_directory(source)||!fs::is_directory(destination))
        throw std::runtime_error("Choose existing source and destination folders.");
    auto a=fs::canonical(source),b=fs::canonical(destination);
    if(within(a,b)||within(b,a))throw std::runtime_error("Source and destination must be separate, non-nested folders.");
}
// Filename families are inventory labels. Only profiles with independently
// established proposals may supply a candidate layout for audition.
struct LibraryProfile { const char* id; const char* name; bool gpo4Proposals, bodyAssets; };
inline constexpr std::array<LibraryProfile, 8> profiles{{
    {"GPO4", "Personal Orchestra 4", true, false},
    {"GPO5", "Personal Orchestra 5", true, true},
    {"CUSTOM", "Custom PCM library", false, false},
    {"IO", "Garritan Instant Orchestra", true, false},
    {"JABB", "Garritan Jazz & Big Band 3", true, false},
    {"COMB", "Garritan Concert & Marching Band 2", true, false},
    {"WORLD", "Garritan World Instruments", true, false},
    {"HARPS", "Garritan Harps", true, false}
}};
inline std::vector<Item> inventory(const fs::path& source,const fs::path& dest,const std::atomic<bool>& cancelled,
                                   const LibraryProfile& profile=profiles.front()) {
    checkRoots(source,dest);
    auto root=fs::canonical(source),output=fs::canonical(dest);
    std::vector<Item> items; std::map<std::string,fs::path> seen;
    for(fs::recursive_directory_iterator it(root),end;it!=end;++it){
        if(cancelled.load())throw std::runtime_error("Cancelled.");
        if(it->is_symlink())throw std::runtime_error("Source contains a symbolic link: "+it->path().string());
        if(!it->is_regular_file())continue;
        const auto ext=lower(it->path().extension().string());
        if(ext!=".audio"&&ext!=".wav"&&!(profile.bodyAssets&&ext==".pwav"))continue;
        const auto rel=it->path().lexically_relative(root);
        auto target=rel;target.replace_extension(".wav");
        // Refuse collision even on a case-insensitive Mac filesystem.
        const auto key=lower(target.generic_string());
        if(auto f=seen.find(key);f!=seen.end())throw std::runtime_error("Destination filename collision: "+f->second.string()+" and "+rel.string());
        seen.emplace(key,rel);
        items.push_back({it->path(),rel,output/target});
    }
    std::sort(items.begin(),items.end(),[](const auto& a,const auto& b){return a.relative<b.relative;});
    return items;
}
inline std::string garritanSuffix(const fs::path& file){
    if(lower(file.extension().string())!=".audio")return {};
    const auto stem=lower(file.stem().string());
    if(stem.size()<9||stem[stem.size()-9]!='_')return {};
    const auto suffix=stem.substr(stem.size()-8);
    return suffix.find_first_not_of("0123456789abcdef")==std::string::npos?suffix:std::string{};
}
inline bool requiresRawFamily(const LibraryProfile& profile){
    return std::string_view(profile.id)=="GPO5"||std::string_view(profile.id)=="IO"||std::string_view(profile.id)=="JABB"||std::string_view(profile.id)=="COMB"||std::string_view(profile.id)=="WORLD"||std::string_view(profile.id)=="HARPS";
}
inline std::optional<Pcm> proposedLayout(const fs::path& file,const LibraryProfile& profile=profiles.front()){
    if(!profile.gpo4Proposals)return {};
    const auto s=garritanSuffix(file);
    // IO definition audit observed only these three families. The layout
    // remains a proposal until the owner auditions the actual recording.
    if(std::string_view(profile.id)=="IO"&&s=="0001182c")return {};
    // JABB1: all 5,545 distinct referenced recordings in the audited Standard
    // bank use these two filename families. Do not propose other layouts;
    // even these require separate user audition and format approval.
    // COMB1 and WORLD1 source definitions also reference only these two suffixes.
    if((std::string_view(profile.id)=="JABB"||std::string_view(profile.id)=="COMB"||std::string_view(profile.id)=="WORLD")&&s!="0001102c"&&s!="0002102c")return {};
    // HARPS1: the inspected definitions contain only stereo 16-bit and
    // stereo 24-bit filename families. Keep both original sample depths.
    if(std::string_view(profile.id)=="HARPS"&&s!="0002102c"&&s!="0002182c")return {};
    if(s!="0001102c"&&s!="0002102c"&&s!="0001182c"&&s!="0002182c")return {};
    return Pcm{s.substr(4,2)=="10"?16u:24u,s[3]=='1'?1u:2u,44100,0,0,false};
}
inline std::string layoutName(const Pcm& p){
    return std::to_string(p.bits)+"-bit "+(p.channels==1?"mono":"stereo")+
        ", "+std::to_string(p.rate)+" Hz "+(p.bigEndian?"BE":"LE");
}
struct LoopEvidence{
    std::map<std::string,std::uint64_t> minimumFrames;
    unsigned parsed=0,unparsed=0;
    std::uint64_t required(const fs::path& file)const{
        const auto it=minimumFrames.find(lower(file.filename().string()));
        return it==minimumFrames.end()?0:it->second;
    }
};
// Optional read-only loop evidence from adjacent original Instruments folder.
// Use only exact unique recording basenames and fully parsed definitions.
// This is not bank-aware translation; unresolved definitions are reported.
inline LoopEvidence loopEvidence(const fs::path& source,const std::vector<Item>& items,const std::atomic<bool>& cancel){
    LoopEvidence result;
    const auto root=fs::canonical(source).parent_path()/"Instruments";
    if(!fs::is_directory(root)||fs::is_symlink(root))return result;
    std::map<std::string,unsigned> names;
    for(const auto& item:items)++names[lower(item.source.filename().string())];
    const auto loader=[&](const sfz::Path& f)->std::optional<std::string>{
        if(!within(root,f.lexically_normal())||!fs::is_regular_file(f)||fs::is_symlink(f)||fs::file_size(f)>8*1024*1024)return {};
        try{checkNoLinks(f);}catch(const std::exception&){return {};}
        std::ifstream in(f,std::ios::binary);if(!in)return {};
        return std::string(std::istreambuf_iterator<char>(in),{});
    };
    for(fs::recursive_directory_iterator it(root),end;it!=end;++it){
        if(cancel.load())throw std::runtime_error("Cancelled.");
        if(it->is_symlink()){it.disable_recursion_pending();continue;}
        if(!it->is_regular_file()||lower(it->path().extension().string())!=".sfz")continue;
        sfz::Parser parser;auto doc=parser.parse(it->path(),loader,4096,true);
        if(!doc.error.empty()){++result.unparsed;continue;}
        ++result.parsed;
        for(const auto& region:doc.regions){
            const auto name=lower(sfz::path(sfz::get(region.ops,"sample")).filename().string());
            if(name.empty()||names[name]!=1)continue;
            for(const auto* op:{"loop_start","loop_end","offset","end"}){
                const auto v=sfz::integer(sfz::get(region.ops,op));
                if(v&&*v>=0)result.minimumFrames[name]=std::max(result.minimumFrames[name],std::uint64_t(*v)+1);
            }
        }
    }
    return result;
}
inline std::string familyKey(std::string text){
    text=sfz::trim(text);
    if(!text.empty()&&text.front()=='_')text.erase(0,1);
    return lower(text);
}
struct Format { Pcm pcm; bool raw=false; double score=-1; };
inline void validateBounds(const Format& format,std::uint64_t minimumFrames){
    if(minimumFrames&&format.pcm.frames<minimumFrames)
        throw std::runtime_error("Recording is shorter than matched SFZ loop/offset bounds.");
}
inline Format analyze(const fs::path& file,std::optional<Pcm> approved,const std::atomic<bool>& cancel,bool individualPreview=false) {
    if(cancel.load())throw std::runtime_error("Cancelled.");
    if(fs::is_symlink(file)||!fs::is_regular_file(file))throw std::runtime_error("Not an ordinary recording file.");
    const auto size=fs::file_size(file);
    std::ifstream in(file,std::ios::binary);
    if(!in)throw std::runtime_error("Cannot open source recording.");
    char magic[4]{};
    recovery::read(in,magic,4);in.clear();in.seekg(0);
    if(std::string_view(magic,4)=="RIFF")return {recovery::inspect(in,size),false,-1};
    if(lower(file.extension().string())==".pwav")
        throw std::runtime_error("Unidentified body impulse response container; original format evidence required.");
    if(lower(file.extension().string())!=".audio")throw std::runtime_error("Non-WAV recording with WAV extension.");
    if(!approved)throw std::runtime_error("Raw recording needs an explicitly auditioned format.");
    auto candidate=recovery::auditionLayout(in,size,*approved,individualPreview);
    if(!candidate)throw std::runtime_error("Unsupported or incompatible raw PCM candidate.");
    const auto score=recovery::auditionSignalScore(in,*candidate,cancel);
    if(score<.15&&!individualPreview)throw std::runtime_error("Raw signal screening inconclusive; review separately.");
    return {*candidate,true,score};
}
struct TempDirectory {
    fs::path path;
    explicit TempDirectory(const fs::path& parent){
        auto name=(parent/".studio-sample-XXXXXX").string();
        std::vector<char> s(name.begin(),name.end());s.push_back(0);
        auto* p=::mkdtemp(s.data());if(!p)throw std::runtime_error("Cannot create private staging directory.");
        path=p;
    }
    ~TempDirectory(){std::error_code ec;fs::remove_all(path,ec);}
    TempDirectory(const TempDirectory&)=delete;TempDirectory& operator=(const TempDirectory&)=delete;
};
inline bool equalFiles(const fs::path& a,const fs::path& b,const std::atomic<bool>& cancel) {
    if(fs::file_size(a)!=fs::file_size(b))return false;
    std::ifstream x(a,std::ios::binary),y(b,std::ios::binary);
    if(!x||!y)throw std::runtime_error("Cannot read comparison file.");
    std::array<char,65536> p{},q{};
    while(x){
        if(cancel.load())throw std::runtime_error("Cancelled.");
        x.read(p.data(),p.size());y.read(q.data(),q.size());
        if(x.gcount()!=y.gcount()||!std::equal(p.begin(),p.begin()+x.gcount(),q.begin()))return false;
    }
    if(x.bad()||y.bad())throw std::runtime_error("Comparison read failure.");
    return true;
}
// The hash is supplied by the host (CommonCrypto SHA-256 in the Mac app).
using Digest=std::function<std::string(const fs::path&)>;
inline fs::path reportPath(const fs::path& root,const std::string& relative){
    const auto rel=sfz::path(relative);
    if(rel.empty()||rel.is_absolute()||relative.find(':')!=std::string::npos)
        throw std::runtime_error("Invalid report-relative path.");
    for(const auto& part:rel)
        if(part=="."||part==".."||part.empty())throw std::runtime_error("Unsafe report-relative path.");
    const auto file=fs::canonical(root)/rel;
    checkNoLinks(file);
    if(!fs::is_regular_file(file))throw std::runtime_error("Missing recording.");
    return file;
}
inline void verifyHashes(const fs::path& source,const fs::path& destination,
                         const std::string& sourceRelative,const std::string& wavRelative,
                         const std::string& sourceHash,const std::string& wavHash,const Digest& digest){
    auto expected=sfz::path(sourceRelative);
    expected.replace_extension(".wav");
    if(expected!=sfz::path(wavRelative))throw std::runtime_error("Unexpected WAV path in report.");
    const auto input=reportPath(source,sourceRelative);
    const auto output=reportPath(destination,wavRelative);
    if(digest(input)!=sourceHash||digest(output)!=wavHash)throw std::runtime_error("Recording checksum differs from conversion report.");
}
struct IndividualApproval {
    fs::path relative;
    std::string sourceHash, evidence;
    Pcm pcm;
};
inline bool samePcm(const Pcm& a,const Pcm& b){
    return a.bits==b.bits&&a.channels==b.channels&&a.rate==b.rate&&a.frames==b.frames
        && a.offset==b.offset&&a.bigEndian==b.bigEndian;
}
struct Result { Format format; std::string sourceHash,outputHash; bool reused=false; };
inline Result convertOne(const Item& item,std::optional<Pcm> approved,const Digest& digest,const std::atomic<bool>& cancel,std::uint64_t minimumFrames=0,const IndividualApproval* review=nullptr) {
    checkNoLinks(item.source);
    checkNoLinks(item.output);
    if(cancel.load())throw std::runtime_error("Cancelled.");
    const auto sourceHash=digest(item.source);
    const auto size=fs::file_size(item.source);
    if(review&&(review->relative!=item.relative||review->sourceHash!=sourceHash||sfz::trim(review->evidence).empty()))
        throw std::runtime_error("Individual approval does not match this recording and checksum.");
    const auto format=analyze(item.source,approved,cancel,review!=nullptr);
    if(review&&(!format.raw||!samePcm(review->pcm,format.pcm)))
        throw std::runtime_error("Individual approval does not match the current PCM layout.");
    validateBounds(format,minimumFrames);
    fs::create_directories(item.output.parent_path());
    checkNoLinks(item.output.parent_path());
    TempDirectory temp(item.output.parent_path());auto staged=temp.path/"recording.wav";
    {
        std::ifstream in(item.source,std::ios::binary);
        std::ofstream out(staged,std::ios::binary|std::ios::trunc);
        if(!in||!out)throw std::runtime_error("Cannot open staging streams.");
        recovery::convert(in,out,size,format.raw?std::optional<Pcm>(format.pcm):std::nullopt,cancel);
        out.close();if(!out)throw std::runtime_error("Cannot finish staging recording.");
    }
    std::ifstream test(staged,std::ios::binary);
    const auto p=recovery::inspect(test,fs::file_size(staged));
    if(p.bits!=format.pcm.bits||p.channels!=format.pcm.channels||p.rate!=format.pcm.rate||p.frames!=format.pcm.frames)
        throw std::runtime_error("Output format verification failed.");
    if(digest(item.source)!=sourceHash)throw std::runtime_error("Source changed during conversion.");
    const auto outputHash=digest(staged);
    if(cancel.load())throw std::runtime_error("Cancelled.");
    checkNoLinks(item.output);
    if(fs::exists(item.output)){
        if(!fs::is_regular_file(item.output)||!equalFiles(staged,item.output,cancel))
            throw std::runtime_error("Destination already exists with different content; not overwritten.");
        return {format,sourceHash,outputHash,true};
    }
    // Atomic exclusive publication in same directory, never overwrite.
    fs::create_hard_link(staged,item.output);
    return {format,sourceHash,outputHash,false};
}
// Owner-approved low-continuity exception batch for the audited World inventory.
// Exact recording paths only; the structurally incompatible bowl is excluded.
inline const std::array<const char*,27> worldPercussionExceptions{{
    "201 DM-SIS 01","202 Chippli","203 Chippli","205 Chippli","206 Chippli","206 Khartal",
    "207 Chippli","207 DM-SIS 07","209 DM-SIS 09","210 DM-HAT 10","211 DM-SIS 11",
    "211 DM-TEL 11","212 DM-HAT 12","213 DM-HAT 13","214 DM-SIS 14","215 DM-SIS 15",
    "217 DM-SIS 17","218 DM-SIS 18","219 DM-DOI 19","221 DM-SIS 21","221 DM-TEL 21",
    "223 DM-SIS 23","224 DM-SIS 24","227 DM-SIS 27","228 DM-SIS 28","229 DM-SIS 29","244 DM-SIS 44"
}};
inline fs::path worldExceptionPath(const char* stem){
    return fs::path("Percussion")/(std::string(stem)+"_0002102C.audio");
}
inline bool isWorldException(const fs::path& rel){
    return std::any_of(worldPercussionExceptions.begin(),worldPercussionExceptions.end(),
        [&](const char* stem){return lower(rel.generic_string())==lower(worldExceptionPath(stem).generic_string());});
}
inline constexpr const char* worldBatchEvidence="Operator approved the predefined World percussion batch; individual audition deferred.";
inline Result convertWorldException(const Item& item,const Digest& digest,const std::atomic<bool>& cancel,
                                    std::uint64_t minimumFrames=0){
    if(!isWorldException(item.relative))throw std::runtime_error("Recording is not in the reviewed World exception batch.");
    checkNoLinks(item.source);
    if(cancel.load()||!fs::is_regular_file(item.source))throw std::runtime_error("Cancelled or missing recording.");
    const auto hash=digest(item.source);
    // Keep the ordinary container, minimum size and frame-alignment checks.
    // Only the signal-continuity score is waived, not structural validation.
    const Pcm layout{16,2,44100,0,0,false};
    std::ifstream in(item.source,std::ios::binary);
    const auto candidate=recovery::auditionLayout(in,fs::file_size(item.source),layout,false);
    if(!candidate)throw std::runtime_error("Unsupported or incompatible stereo PCM candidate.");
    const auto format=analyze(item.source,layout,cancel,true);
    if(!format.raw||!samePcm(*candidate,format.pcm))throw std::runtime_error("Unexpected PCM layout.");
    const IndividualApproval approval{item.relative,hash,worldBatchEvidence,format.pcm};
    return convertOne(item,layout,digest,cancel,minimumFrames,&approval);
}

}

