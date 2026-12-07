// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "Converter.h"

namespace studio::sampleconverter {
struct Receipt {
    std::string source, output, sourceHash, wavHash, provenance;
    Pcm pcm;
};
inline bool validSha(const std::string& s){
    return s.size()==64&&s.find_first_not_of("0123456789abcdef")==std::string::npos;
}
inline std::string recordingKey(const std::string& relative){
    const auto p=sfz::path(relative);
    if(p.empty()||p.is_absolute()||relative.find(':')!=std::string::npos
       ||relative.find('\0')!=std::string::npos)
        throw std::runtime_error("Invalid recording path.");
    for(const auto& part:p)
        if(part=="."||part==".."||part.empty())throw std::runtime_error("Unsafe recording path.");
    return lower(p.generic_string());
}
inline void checkReceipt(const Receipt& r){
    recordingKey(r.source);
    recordingKey(r.output);
    auto expected=sfz::path(r.source);
    expected.replace_extension(".wav");
    if(expected!=sfz::path(r.output)||!validSha(r.sourceHash)||!validSha(r.wavHash)
        ||(r.pcm.bits!=16&&r.pcm.bits!=24)||r.pcm.channels<1||r.pcm.channels>2
        ||r.pcm.rate<8000||r.pcm.rate>384000||r.pcm.frames==0||r.pcm.frames>UINT32_MAX)
        throw std::runtime_error("Invalid recording receipt.");
}
struct RecoveryInventory {
    std::map<std::string,Receipt> verified;
    std::map<std::string,std::string> discovered;
    std::map<std::string,std::string> failures;
    std::set<std::string> conflicts;
    std::map<std::string,std::string> outputOwners;
    unsigned duplicateReceipts=0;

    void discover(const std::string& source){
        auto key=recordingKey(source);
        auto [i,inserted]=discovered.emplace(key,source);
        if(!inserted&&i->second!=source)conflicts.insert(key);
    }
    void accept(const Receipt& receipt,const Receipt& check){
        checkReceipt(receipt);
        if(receipt.source!=check.source||receipt.output!=check.output
            ||receipt.sourceHash!=check.sourceHash||receipt.wavHash!=check.wavHash)
            throw std::runtime_error("Verification row differs from conversion receipt.");
        discover(receipt.source);
        const auto key=recordingKey(receipt.source);
        const auto [owner,first]=outputOwners.emplace(recordingKey(receipt.output),key);
        if(!first&&owner->second!=key){conflicts.insert(key);conflicts.insert(owner->second);}
        const auto [i,added]=verified.emplace(key,receipt);
        if(!added){
            ++duplicateReceipts;
            const auto& prior=i->second;
            if(prior.sourceHash!=receipt.sourceHash||prior.wavHash!=receipt.wavHash
                ||prior.output!=receipt.output||!samePcm(prior.pcm,receipt.pcm))conflicts.insert(key);
        }
    }
};
inline Result reuseVerified(const Item& item,const Receipt& r,const Digest& digest,
                            const std::atomic<bool>& cancel){
    checkReceipt(r);
    checkNoLinks(item.source);checkNoLinks(item.output);
    if(cancel.load()||digest(item.source)!=r.sourceHash||digest(item.output)!=r.wavHash)
        throw std::runtime_error("Verified input or destination changed.");
    std::ifstream wav(item.output,std::ios::binary);
    const auto pcm=recovery::inspect(wav,fs::file_size(item.output));
    if(pcm.bits!=r.pcm.bits||pcm.channels!=r.pcm.channels||pcm.rate!=r.pcm.rate||pcm.frames!=r.pcm.frames)
        throw std::runtime_error("Verified WAV dimensions changed.");
    return {{r.pcm,false,-1},r.sourceHash,r.wavHash,true};
}
}
