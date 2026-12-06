// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "../../GarritanAudio.h"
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
inline std::vector<Item> inventory(const fs::path& source,const fs::path& dest,const std::atomic<bool>& cancelled) {
    checkRoots(source,dest);
    auto root=fs::canonical(source),output=fs::canonical(dest);
    std::vector<Item> items; std::map<std::string,fs::path> seen;
    for(fs::recursive_directory_iterator it(root),end;it!=end;++it){
        if(cancelled.load())throw std::runtime_error("Cancelled.");
        if(it->is_symlink()){it.disable_recursion_pending();continue;}
        if(!it->is_regular_file())continue;
        const auto ext=lower(it->path().extension().string());
        if(ext!=".audio"&&ext!=".wav")continue;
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
struct Format { Pcm pcm; bool raw=false; double score=-1; };
inline Format analyze(const fs::path& file,std::optional<Pcm> approved,const std::atomic<bool>& cancel) {
    if(cancel.load())throw std::runtime_error("Cancelled.");
    if(fs::is_symlink(file)||!fs::is_regular_file(file))throw std::runtime_error("Not an ordinary recording file.");
    const auto size=fs::file_size(file);
    std::ifstream in(file,std::ios::binary);
    if(!in)throw std::runtime_error("Cannot open source recording.");
    char magic[4]{};
    recovery::read(in,magic,4);in.clear();in.seekg(0);
    if(std::string_view(magic,4)=="RIFF")return {recovery::inspect(in,size),false,-1};
    if(lower(file.extension().string())!=".audio")throw std::runtime_error("Non-WAV recording with WAV extension.");
    if(!approved)throw std::runtime_error("Raw recording needs an explicitly auditioned format.");
    auto candidate=recovery::auditionLayout(in,size,*approved);
    if(!candidate)throw std::runtime_error("Unsupported or incompatible raw PCM candidate.");
    const auto score=recovery::auditionSignalScore(in,*candidate,cancel);
    if(score<.15)throw std::runtime_error("Raw signal screening inconclusive; review separately.");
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
struct Result { Format format; std::string sourceHash,outputHash; bool reused=false; };
inline Result convertOne(const Item& item,std::optional<Pcm> approved,const Digest& digest,const std::atomic<bool>& cancel) {
    checkNoLinks(item.source);
    checkNoLinks(item.output);
    if(cancel.load())throw std::runtime_error("Cancelled.");
    const auto sourceHash=digest(item.source);
    const auto size=fs::file_size(item.source);
    const auto format=analyze(item.source,approved,cancel);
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
}
