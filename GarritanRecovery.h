// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "GarritanAudio.h"
#include "GarritanProfiles.h"
#include "GarritanBank.h"
#include "StudioSampler.h"
#include "StudioSfz.h"
#include "StudioSfzModulation.h"
#include <juce_cryptography/juce_cryptography.h>
#include <fstream>
#include <memory>

namespace studio::recovery
{
using namespace juce;

inline sfz::Path localPath (const File& file)
{
    return sfz::path (file.getFullPathName().toStdString());
}

inline bool contains (const sfz::Path& root, const sfz::Path& path)
{
    const auto relative = path.lexically_relative (root);
    return ! relative.empty() && *relative.begin() != "..";
}

inline String digest (const String& text)
{
    return SHA256 (text.toRawUTF8(), text.getNumBytesAsUTF8()).toHexString();
}

inline String checksum (const File& file, const std::atomic<bool>& cancelled)
{
    struct CancellableInput final : FileInputStream
    {
        CancellableInput (const File& input, const std::atomic<bool>& flag)
            : FileInputStream (input), stop (flag) {}
        int read (void* buffer, int size) override
        {
            return stop.load() ? 0 : FileInputStream::read (buffer, size);
        }
        const std::atomic<bool>& stop;
    };
    CancellableInput stream (file, cancelled);
    if (stream.failedToOpen()) throw std::runtime_error ("Could not read recording checksum.");
    const auto size = stream.getTotalLength();
    const SHA256 hash (stream, size);
    if (cancelled.load()) throw std::runtime_error ("Import cancelled.");
    if (stream.getPosition() != size || stream.getStatus().failed())
        throw std::runtime_error ("Recording changed or became unavailable during checksum calculation.");
    return hash.toHexString();
}

inline std::optional<Pcm> recipe (const File& file, const String& sourceHash)
{
    if (! file.existsAsFile()) return {};
    const auto xml = file.getSize() < 4096 ? XmlDocument::parse (file) : nullptr;
    if (! xml || ! xml->hasTagName ("VERIFIED_PCM") || xml->getStringAttribute ("sha256") != sourceHash)
        throw std::runtime_error ("Invalid PCM recipe or recording checksum differs from verified source.");
    const auto order = xml->getStringAttribute ("order");
    const auto integer = [&] (const char* key) -> std::uint64_t
    {
        const auto value = xml->getStringAttribute (key).toStdString();
        std::uint64_t n = 0;
        const auto parsed = std::from_chars (value.data(), value.data() + value.size(), n);
        if (parsed.ec != std::errc() || parsed.ptr != value.data() + value.size())
            throw std::runtime_error (std::string ("Invalid PCM recipe field: ") + key);
        return n;
    };
    const auto bits = integer ("bits"), channels = integer ("channels"), rate = integer ("rate");
    if ((order != "little" && order != "big") || bits > 24 || channels > 2 || rate > 384000)
        throw std::runtime_error ("Invalid PCM recipe format.");
    return Pcm { static_cast<unsigned> (bits), static_cast<unsigned> (channels), static_cast<unsigned> (rate),
                 integer ("offset"), integer ("frames"), order == "big" };
}

inline File localFile (const sfz::Path& path)
{
    const auto utf8 = path.u8string();
    return File (String::fromUTF8 (reinterpret_cast<const char*> (utf8.data()), static_cast<int> (utf8.size())));
}

inline File recipePath (const File& library, const File& root, const File& source)
{
    return library.getSiblingFile ("Recovery Recipes").getChildFile (root.getFileName())
        .getChildFile (source.getRelativePathFrom (root) + ".pcm.xml");
}

// Frozen index of the explicitly selected roots. Do not probe arbitrary paths.
inline bool inside(const File& root,const File& file)
{
    if(root==File()||file==File())return false;
    const auto rp=localPath(root).lexically_normal(), fp=localPath(file).lexically_normal();
    if(!contains(rp,fp))return false;
    std::error_code ec;const auto rc=std::filesystem::weakly_canonical(rp,ec);if(ec)return false;
    const auto fc=std::filesystem::weakly_canonical(fp,ec);return !ec&&contains(rc,fc);
}
inline bool separateDestination(const File& source,const File& destination)
{
    if(source==File()||destination==File())return false;
    std::error_code ec;auto a=std::filesystem::weakly_canonical(localPath(source),ec);if(ec)return false;
    auto b=std::filesystem::weakly_canonical(localPath(destination),ec);if(ec)return false;
    return !contains(a,b)&&!contains(b,a);
}
// Audition evidence is scoped to inspected source definitions and recordings,
// never a blanket assertion about all .audio files or a shared suffix.
enum class AuditionFamily { none, steinway, celesta };
struct AuditionRule
{
    AuditionFamily family;
    const char* definition;
    const char* definitionHash;
    const char* rule;
    std::array<std::pair<const char*,const char*>,3> anchors;
    int minNote, maxNote;
};
inline constexpr std::array<AuditionRule,2> auditionRules{{
    {AuditionFamily::steinway,"Steinway Piano.sfz","98d174597196f8bf173ef9b0a090db14c86ce500e75c7a330684d069d47d96b3",
     "GPO4-Steinway-audition-v1", {{
        {"piano_f_a0_0002102c.audio","11aed61730f24c416a1d36a1a224c12fbf8428646ec3e9da56c2d8d0bb77a8b1"},
        {"piano_f_a4_0002102c.audio","350277880cc8f8b2e9c559d0401fc444136b66c9db7b2b24852ad0167c60b587"},
        {"piano_f_a7_0002102c.audio","b5eb511480d2c5f025c0a4aa74de14008f6d1211fbaf43a6b219d7cec472c95c"}
     }},21,108},
    {AuditionFamily::celesta,"Celesta.sfz","92a6e32ce4964f1c24f00f7cba29a4f1ba26f59fbc9873db3714344785c0b725",
     "GPO4-Celesta-audition-v1", {{
        {"clstaa4_0002102c.audio","aa862ba3bb1aa4126c7e0cf6b92deeb9ec255ba3538ee02ec7ba02fc2c61e02a"},
        {"clstag5_0002102c.audio","365e6eb0be145207907968a028f648b0ec6b69a5380f35f7ab7782dba3d6418b"},
        {"clstac7_0002102c.audio","d71d34ac6af804a8e4b958db8825c9697b76a625a0592a5e54f44c2ab1f53e89"}
     }},62,97}
}};
inline const AuditionRule* auditionRule(AuditionFamily family)
{
    for(const auto& rule:auditionRules)if(rule.family==family)return &rule;
    return nullptr;
}
inline std::optional<int> auditionPitch(AuditionFamily family,const String& stem)
{
    const auto* rule=auditionRule(family);
    if(!rule||!stem.endsWithIgnoreCase("_0002102C"))return {};
    int prefix=0;
    if(family==AuditionFamily::steinway&&(stem.startsWithIgnoreCase("Piano_f_")||stem.startsWithIgnoreCase("Piano_m_")))prefix=8;
    else if(family==AuditionFamily::celesta&&stem.startsWithIgnoreCase("Clsta"))prefix=5;
    if(prefix==0||stem.length()<=prefix+9)return {};
    const auto note=sfz::note(stem.substring(prefix,stem.length()-9).toStdString());
    if(!note||*note<rule->minNote||*note>rule->maxNote)return {};
    return note;
}

struct Sources
{
    File definitions, samples;
    String profileID;
    std::map<String,std::vector<File>> recordings, dependencies;
    // Garritan may supply $sample_dir through its original player. Bind only
    // this known installation variable to the explicitly authorized root.
    // Use a trailing separator for definitions that concatenate filenames.
    struct BankBinding { BankProgram program; File source; String hash; bool ambiguous=false; };
    std::map<File,BankBinding> banks;
    std::set<AuditionFamily> auditionAnchors;
    // Exact fingerprint of the owner-inspected original SFZ; no original
    // definition or audio is embedded. Standard settings are factual bank
    // metadata from the inspected release, not a universal Garritan default.
    bool inspectedSteinway(const File& definition)const
    {
        return inspectedFamily(definition)==AuditionFamily::steinway;
    }
    AuditionFamily inspectedFamily(const File& definition)const
    {
        if(profileID!="GPO4"||!inside(definitions,definition)||definition.isSymbolicLink()
            ||definition.getSize()<=0||definition.getSize()>=8*1024*1024)return AuditionFamily::none;
        for(const auto& rule:auditionRules)
            if(definition.getFileName().equalsIgnoreCase(rule.definition)
                &&SHA256(definition).toHexString()==rule.definitionHash)return rule.family;
        return AuditionFamily::none;
    }
    sfz::MacroBindings installationMacros(const File& definition)const
    {
        sfz::MacroBindings macros;
        const auto found=banks.find(definition);
        if(found!=banks.end()){
            if(found->second.ambiguous)throw std::runtime_error("Conflicting Garritan banks reference this definition.");
            macros=found->second.program.macros;
        }else if(inspectedSteinway(definition)){
            macros={{"$bend_up","0"},{"$bend_down","0"},{"$sustain_sw","on"},
                    {"$midi_legato"," "},{"$custom_effect"," "},{"$lo_sw","sw_lolast"},
                    {"$hi_sw","sw_hilast"},{"$legato_cc","64"},{"$set_sw_octave_offset"," "}};
        }
        // Always remap the installation sample directory, never resolve the
        // original $Banks alias to an unapproved directory.
        macros["$sample_dir"]=samples.getFullPathName().replaceCharacter('\\','/').toStdString()+"/";
        return macros;
    }
    bool fluteDynamicsFallback(const File& definition)const
    {
        const auto found=banks.find(definition);
        return profileID=="GPO4"&&found!=banks.end()&&!found->second.ambiguous
            &&definition.getFileName().equalsIgnoreCase("Flute Solo V.sfz")
            &&found->second.source.getFileName().equalsIgnoreCase("GPO.FLT.bank.xml")
            &&found->second.program.name=="Standard/1. Woodwinds/1. Flutes/Flute Solo Vib";
    }
    String bankDescription(const File& definition)const
    {
        const auto found=banks.find(definition);
        if(found!=banks.end())return found->second.program.name+" | "+found->second.source.getFileName();
        if(inspectedSteinway(definition))return "GPO4 inspected Steinway release — Standard bank settings (exact SFZ fingerprint).";
        return {};
    }
    bool checkAuditionAnchors(AuditionFamily family,const std::atomic<bool>& cancelled)const
    {
        const auto* rule=auditionRule(family);
        if(profileID!="GPO4"||!rule)return false;
        for(const auto& [name,hash]:rule->anchors){
            const auto it=recordings.find(String(name));
            if(it==recordings.end()||it->second.size()!=1)return false;
            const auto& f=it->second.front();
            if(!inside(samples,f)||f.isSymbolicLink()||!f.existsAsFile()||checksum(f,cancelled)!=hash)return false;
        }
        return true;
    }
    File resolve(const File& requested,bool sample)const
    {
        const auto& root=sample?samples:definitions;
        const auto& index=sample?recordings:dependencies;
        if(inside(root,requested)&&requested.existsAsFile()&&!requested.isSymbolicLink())return requested;
        const auto found=index.find(requested.getFileName().toLowerCase());
        if(found==index.end())throw std::runtime_error(sample?"Missing recording in selected sample folder.":"Missing SFZ dependency.");
        auto parts=[](const File& f){return StringArray::fromTokens(f.getFullPathName().replaceCharacter('\\','/').toLowerCase(),"/","");};
        const auto wanted=parts(requested);
        int best=0;File chosen;bool tied=false;
        for(const auto& file:found->second)
        {
            if(!inside(root,file)||!file.existsAsFile()||file.isSymbolicLink())continue;
            const auto candidate=parts(file);int n=0;
            while(n<wanted.size()&&n<candidate.size()&&wanted[wanted.size()-1-n]==candidate[candidate.size()-1-n])++n;
            if(n>best){best=n;chosen=file;tied=false;}
            else if(n==best)tied=true;
        }
        if(chosen==File())throw std::runtime_error(sample?"Missing recording in selected sample folder.":"Missing SFZ dependency.");
        if(tied)throw std::runtime_error(sample?"Ambiguous recording filename/path; choose a narrower sample folder.":"Ambiguous SFZ dependency.");
        return chosen;
    }
};
inline File familyDirectory(const File& destination,const Sources& roots)
{
    return destination.getChildFile("Recovery Verification").getChildFile(profile(roots.profileID).id)
        .getChildFile(digest(roots.samples.getFullPathName()));
}
struct FamilyEvidence { Pcm format; String rule, evidence, rawHash, wavHash; bool auditionBased=false; };
// Local assertion scoped to a profile and the exact sample tree. No built-in
// rule or filename suffix alone is evidence of a format.
inline std::optional<FamilyEvidence> familyFormat(const File& destination,const Sources& roots,const File& recording)
{
    const auto folder=familyDirectory(destination,roots);
    if(!inside(destination,folder)||!folder.isDirectory()||folder.isSymbolicLink())return {};
    std::optional<FamilyEvidence> match;
    int count=0;
    for(const auto& entry:RangedDirectoryIterator(folder,false,"*.xml",File::findFiles,File::FollowSymlinks::no))
    {
        if(++count>128)throw std::runtime_error("Too many verified format rules; review local verification store.");
        const auto file=entry.getFile();
        if(!inside(destination,file)||file.getSize()>16384)continue;
        auto xml=XmlDocument::parse(file);
        if(!xml||!xml->hasTagName("VERIFIED_PCM_FAMILY")||xml->getStringAttribute("profile")!=roots.profileID||
           xml->getStringAttribute("sampleRoot")!=roots.samples.getFullPathName())continue;
        const auto suffix=xml->getStringAttribute("suffix"),evidence=xml->getStringAttribute("evidence");
        const auto rawHash=xml->getStringAttribute("referenceRawSha256"),wavHash=xml->getStringAttribute("referenceWavSha256");
        if(suffix.length()<3||!recording.getFileNameWithoutExtension().endsWithIgnoreCase(suffix))continue;
        if(match)throw std::runtime_error("Multiple verified format families match this recording.");
        if(evidence.trim().length()<12||rawHash.length()!=64||wavHash.length()!=64||
           !rawHash.containsOnly("0123456789abcdef")||!wavHash.containsOnly("0123456789abcdef"))
            throw std::runtime_error("Format family lacks reference-comparison evidence.");
        const auto bits=xml->getIntAttribute("bits"),channels=xml->getIntAttribute("channels"),rate=xml->getIntAttribute("rate");
        const auto text=xml->getStringAttribute("offset").toStdString();uint64_t start=0;
        const auto parsed=std::from_chars(text.data(),text.data()+text.size(),start);
        const auto order=xml->getStringAttribute("order");
        if((bits!=16&&bits!=24)||(channels!=1&&channels!=2)||rate<8000||rate>384000||
           parsed.ec!=std::errc()||parsed.ptr!=text.data()+text.size()||(order!="little"&&order!="big")||
           recording.getSize()<=0||start>=uint64_t(recording.getSize()))throw std::runtime_error("Invalid verified family layout.");
        const auto width=unsigned(channels*bits/8);const auto bytes=uint64_t(recording.getSize())-start;
        if(bytes%width)throw std::runtime_error("Recording does not match verified family frame layout.");
        match=FamilyEvidence{Pcm{unsigned(bits),unsigned(channels),unsigned(rate),start,bytes/width,order=="big"},file.getFileName(),evidence,rawHash,wavHash};
    }
    return match;
}
// Compare every sample byte against an independently known identical WAV.
// The owner must independently establish the scope of the suffix; matching
// one example does not prove that other recordings share the encoding.
inline Result verifyFamily(const File& destination,const Sources& roots,const File& selectedRaw,const File& reference,
                           String suffix,String evidence,const std::atomic<bool>& cancelled)
{
    try{
        suffix=suffix.trim();evidence=evidence.trim();
        if(selectedRaw.isSymbolicLink())return Result::fail("Select an actual original recording, not a symlink.");
        const auto raw=localFile(std::filesystem::canonical(localPath(selectedRaw)));
        if(!separateDestination(roots.definitions,destination)||!separateDestination(roots.samples,destination))
            return Result::fail("Destination overlaps original source folders.");
        if(!inside(roots.samples,raw)||!raw.existsAsFile()||raw.isSymbolicLink()||!raw.hasFileExtension("audio")||
           !reference.existsAsFile()||!reference.hasFileExtension("wav;wave")||suffix.length()<3||suffix.length()>64||
           !suffix.containsOnly("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")||
           !raw.getFileNameWithoutExtension().endsWithIgnoreCase(suffix)||evidence.length()<12||evidence.length()>2048)
            return Result::fail("Choose a raw recording, identical reference WAV, exact family suffix and independent scope evidence.");
        std::ifstream w(localPath(reference),std::ios::binary),r(localPath(raw),std::ios::binary);
        if(!w||!r||raw.getSize()<=0||reference.getSize()<=0)return Result::fail("Cannot read reference recordings.");
        const auto f=inspect(w,uint64_t(reference.getSize()));const auto width=f.bits/8;
        const auto payload=f.frames*f.channels*width;
        if(payload>uint64_t(raw.getSize()))return Result::fail("Raw recording is shorter than reference PCM.");
        const auto offset=uint64_t(raw.getSize())-payload;
        const auto rawHash=checksum(raw,cancelled),wavHash=checksum(reference,cancelled);
        r.seekg(0);char magic[4]{};read(r,magic,4);
        if(std::string_view(magic,4)=="RIFF")return Result::fail("This recording already contains a WAV header; no raw family rule needed.");
        const auto candidate=Pcm{f.bits,f.channels,f.rate,offset,f.frames,false};
        inspect(r,uint64_t(raw.getSize()),candidate);
        r.seekg(std::streamoff(offset));w.seekg(std::streamoff(f.offset));
        std::array<char,65520> a{},b{};bool le=true,be=true;
        for(uint64_t left=payload;left;){
            if(cancelled.load())return Result::fail("Verification cancelled.");
            auto n=size_t(std::min<uint64_t>(left,a.size()));read(r,a.data(),std::streamsize(n));read(w,b.data(),std::streamsize(n));
            for(size_t i=0;i<n;i+=width)for(unsigned j=0;j<width;++j){
                le=le&&a[i+j]==b[i+j];be=be&&a[i+j]==b[i+width-1-j];}
            if(!le&&!be)return Result::fail("Reference PCM differs. No family verification was created.");
            left-=n;
        }
        if(le==be)return Result::fail("Byte order is ambiguous. Use a representative reference with distinct sample bytes.");
        if(checksum(raw,cancelled)!=rawHash||checksum(reference,cancelled)!=wavHash)return Result::fail("A reference changed during verification.");
        const auto folder=familyDirectory(destination,roots);
        if(!inside(destination,folder)||folder.createDirectory().failed())return Result::fail("Cannot create local verification store.");
        auto target=folder.getChildFile(digest(suffix.toLowerCase())+".xml");
        if(!inside(destination,target)||target.isSymbolicLink())return Result::fail("Unsafe verification target.");
        XmlElement xml("VERIFIED_PCM_FAMILY");
        xml.setAttribute("profile",roots.profileID);xml.setAttribute("sampleRoot",roots.samples.getFullPathName());
        xml.setAttribute("suffix",suffix);xml.setAttribute("evidence",evidence);
        xml.setAttribute("referenceRawSha256",rawHash);xml.setAttribute("referenceWavSha256",wavHash);
        xml.setAttribute("bits",int(f.bits));xml.setAttribute("channels",int(f.channels));xml.setAttribute("rate",int(f.rate));
        xml.setAttribute("offset",String(int64(offset)));xml.setAttribute("order",le?"little":"big");
        TemporaryFile tmp(target);
        if(cancelled.load()||!xml.writeTo(tmp.getFile())||!tmp.overwriteTargetFileWithTemporary())return Result::fail("Cannot save local verification rule.");
        return Result::ok();
    }catch(const std::exception& e){return Result::fail(String(e.what()));}
}
inline bool wavContainer(const File& file)
{
    std::ifstream input(localPath(file),std::ios::binary);char magic[4]{};
    return bool(input.read(magic,4))&&std::string_view(magic,4)=="RIFF";
}

// An audition approval is an explicit local assertion about the exact
// definition and exact recordings heard/reviewed, never a verified family.
inline File auditionApprovalPath(const File& library,const Sources& roots,const File& definition)
{
    return library.getChildFile("Recovery Auditions").getChildFile(profile(roots.profileID).id)
        .getChildFile(digest(roots.samples.getFullPathName()+"\n"+roots.definitions.getFullPathName()))
        .getChildFile(digest(definition.getRelativePathFrom(roots.definitions))+".xml");
}
struct AuditionChoice { Pcm format; double score=0; };
struct AuditionReview
{
    File definition, preview, destination;
    String definitionHash, previewNames;
    std::shared_ptr<const Sources> roots;
    std::map<File,std::uint64_t> recordings;
    std::vector<AuditionChoice> choices;
    std::map<File,String> hashes;
    Pcm selected;
    ~AuditionReview(){if(preview!=File())preview.deleteFile();}
};
inline bool auditionPathsSafe(const AuditionReview& review)
{
    return review.roots&&inside(review.roots->definitions,review.definition)&&!review.definition.isSymbolicLink()
        &&separateDestination(review.roots->definitions,review.destination)
        &&separateDestination(review.roots->samples,review.destination);
}
inline std::optional<Pcm> checkAuditionRecording(const Sources& roots,const File& file,
    std::uint64_t minimumFrames,Pcm layout,const std::atomic<bool>& cancelled,double* score=nullptr)
{
    if(cancelled.load())throw std::runtime_error("Audition cancelled.");
    if(!inside(roots.samples,file)||file.isSymbolicLink()||!file.existsAsFile()||!file.hasFileExtension("audio")||file.getSize()<=0)return {};
    std::ifstream stream(localPath(file),std::ios::binary);
    if(!stream)return {};
    auto p=auditionLayout(stream,std::uint64_t(file.getSize()),layout);
    if(!p||p->frames<minimumFrames)return {};
    const auto quality=auditionSignalScore(stream,*p,cancelled);
    if(quality<0.15)return {};
    if(score)*score=quality;
    return p;
}
inline Result prepareAudition(AuditionReview& review,const std::atomic<bool>& cancelled)
{
    try{
        if(!auditionPathsSafe(review)||review.recordings.empty()||review.recordings.size()>512)
            return Result::fail("Select one analyzed instrument with 1–512 unresolved original .audio recordings and a separate destination.");
        review.definitionHash=checksum(review.definition,cancelled);review.choices.clear();
        for(unsigned bits:{16u,24u})for(unsigned channels:{1u,2u})for(bool big:{false,true}){
            const Pcm layout{bits,channels,44100,0,0,big};double total=0;bool ok=true;
            for(const auto& [file,minimum]:review.recordings){
                double score=0;
                if(!checkAuditionRecording(*review.roots,file,minimum,layout,cancelled,&score)){ok=false;break;}
                total+=score;
            }
            if(ok)review.choices.push_back({layout,total/double(review.recordings.size())});
        }
        std::stable_sort(review.choices.begin(),review.choices.end(),[](const auto& a,const auto& b){return a.score>b.score;});
        if(review.choices.empty())return Result::fail("No common plausible headerless PCM layout passed signal, frame and SFZ endpoint checks. Nothing has been approved. This format may need additional evidence.");
        return Result::ok();
    }catch(const std::exception& e){return Result::fail(String(e.what()));}
}
inline Result previewAudition(AuditionReview& review,int choice,unsigned rate,const std::atomic<bool>& cancelled)
{
    try{
        if(!auditionPathsSafe(review)||choice<0||std::size_t(choice)>=review.choices.size()
           ||rate<8000||rate>96000||checksum(review.definition,cancelled)!=review.definitionHash)
            return Result::fail("Review changed or invalid format; analyze again.");
        auto layout=review.choices[std::size_t(choice)].format;layout.rate=rate;
        review.hashes.clear();review.selected={};review.previewNames.clear();
        if(review.preview!=File())review.preview.deleteFile();
        review.preview=File();
        std::vector<std::pair<File,Pcm>> all;
        for(const auto& [file,minimum]:review.recordings){
            const auto p=checkAuditionRecording(*review.roots,file,minimum,layout,cancelled);
            if(!p)return Result::fail("Recording no longer passes candidate checks: "+file.getFileName());
            review.hashes.emplace(file,checksum(file,cancelled));all.emplace_back(file,*p);
        }
        if(all.empty())return Result::fail("No recordings to audition.");
        // Three excerpts are selected automatically across the resolved file
        // list. Preview is attenuated and temporary; installed PCM is unchanged.
        std::set<std::size_t> indices{0,all.size()/2,all.size()-1};
        const auto pause=rate/4;std::uint64_t total=0;
        for(auto i:indices)total+=std::min<std::uint64_t>(all[i].second.frames,2u*rate)+pause;
        const auto bytes=std::uint32_t(total*layout.channels*2);
        review.preview=File::getSpecialLocation(File::tempDirectory).getNonexistentChildFile("Studio-Recovery-Audition",".wav");
        std::ofstream output(localPath(review.preview),std::ios::binary);
        if(!output)return Result::fail("Cannot create temporary audition WAV.");
        output.write("RIFF",4);writeLittle(output,bytes+36,4);output.write("WAVEfmt ",8);
        writeLittle(output,16,4);writeLittle(output,1,2);writeLittle(output,layout.channels,2);
        writeLittle(output,rate,4);writeLittle(output,rate*layout.channels*2,4);
        writeLittle(output,layout.channels*2,2);writeLittle(output,16,2);
        output.write("data",4);writeLittle(output,bytes,4);
        for(auto i:indices){
            if(cancelled.load())return Result::fail("Audition cancelled.");
            const auto& [file,p]=all[i];const auto n=std::size_t(std::min<std::uint64_t>(p.frames,2u*rate));
            const auto width=p.bits/8,frameWidth=width*p.channels;
            std::ifstream input(localPath(file),std::ios::binary);if(!input)return Result::fail("Cannot read preview source.");
            std::vector<char> data(n*frameWidth);read(input,data.data(),std::streamsize(data.size()));
            review.previewNames<<file.getFileName()<<"\n";
            for(std::size_t frame=0;frame<n;++frame){
                const double fade=std::min({1.0,double(frame)/128.0,double(n-1-frame)/128.0});
                for(unsigned ch=0;ch<p.channels;++ch){
                    const auto v=auditionSample(data.data()+frame*frameWidth+ch*width,p.bits,p.bigEndian);
                    const auto sample=std::int32_t(v*8191.0*fade);
                    writeLittle(output,std::uint32_t(sample),2);
                }
            }
            for(unsigned frame=0;frame<pause;++frame)for(unsigned ch=0;ch<p.channels;++ch)writeLittle(output,0,2);
        }
        output.flush();if(!output)return Result::fail("Cannot finish preview.");
        for(const auto& [file,hash]:review.hashes)if(checksum(file,cancelled)!=hash)return Result::fail("Recording changed during preview.");
        review.selected=layout;
        return Result::ok();
    }catch(const std::exception& e){return Result::fail(String(e.what()));}
}
inline Result saveAudition(const AuditionReview& review,const std::atomic<bool>& cancelled)
{
    try{
        if(!auditionPathsSafe(review)||review.selected.bits==0||!review.preview.existsAsFile()
           ||review.hashes.size()!=review.recordings.size()||checksum(review.definition,cancelled)!=review.definitionHash)
            return Result::fail("No current audition to approve; analyze and preview again.");
        const auto& roots=*review.roots;
        const auto target=auditionApprovalPath(review.destination,roots,review.definition);
        if(!inside(review.destination,target)||target.isSymbolicLink()||target.getParentDirectory().createDirectory().failed())
            return Result::fail("Cannot create safe local audition approval store.");
        XmlElement xml("OWNER_AUDITION_PCM");
        xml.setAttribute("profile",roots.profileID);xml.setAttribute("sampleRoot",roots.samples.getFullPathName());
        xml.setAttribute("definitionRoot",roots.definitions.getFullPathName());xml.setAttribute("definition",review.definition.getRelativePathFrom(roots.definitions));
        xml.setAttribute("definitionSha256",review.definitionHash);
        const auto& layout=review.selected;
        // Preserve earlier approvals for other exact files in this definition.
        // A changed recording can be reviewed again without revoking unaffected
        // recordings, including a different individually approved layout.
        if(target.existsAsFile()&&target.getSize()<2*1024*1024){
            auto previous=XmlDocument::parse(target);
            if(previous&&previous->hasTagName("OWNER_AUDITION_PCM")
               &&previous->getStringAttribute("profile")==roots.profileID
               &&previous->getStringAttribute("sampleRoot")==roots.samples.getFullPathName()
               &&previous->getStringAttribute("definitionRoot")==roots.definitions.getFullPathName()
               &&previous->getStringAttribute("definition")==review.definition.getRelativePathFrom(roots.definitions)
               &&previous->getStringAttribute("definitionSha256")==review.definitionHash){
                std::set<String> replaced;
                for(const auto& [file,minimum]:review.recordings){ignoreUnused(minimum);replaced.insert(file.getRelativePathFrom(roots.samples));}
                std::set<String> retained;
                for(auto* entry:previous->getChildIterator()){
                    const auto path=entry->getStringAttribute("path");
                    if(entry->hasTagName("RECORDING")&&!replaced.count(path)&&retained.insert(path).second)
                        xml.addChildElement(new XmlElement(*entry));
                }
            }
        }
        for(const auto& [file,minimum]:review.recordings){
            const auto it=review.hashes.find(file);
            if(it==review.hashes.end()||checksum(file,cancelled)!=it->second)return Result::fail("Recording changed after preview: "+file.getFileName());
            const auto p=checkAuditionRecording(roots,file,minimum,layout,cancelled);
            if(!p)return Result::fail("Recording no longer passes candidate checks.");
            auto* entry=xml.createNewChildElement("RECORDING");
            entry->setAttribute("path",file.getRelativePathFrom(roots.samples));entry->setAttribute("sha256",it->second);
            entry->setAttribute("frames",String(int64(p->frames)));
            entry->setAttribute("bits",int(layout.bits));entry->setAttribute("channels",int(layout.channels));
            entry->setAttribute("rate",int(layout.rate));entry->setAttribute("order",layout.bigEndian?"big":"little");
        }
        TemporaryFile temp(target);
        if(cancelled.load()||!xml.writeTo(temp.getFile())||cancelled.load()||!temp.overwriteTargetFileWithTemporary())
            return Result::fail("Could not publish local audition approval.");
        return Result::ok();
    }catch(const std::exception& e){return Result::fail(String(e.what()));}
}
inline std::optional<FamilyEvidence> approvedAudition(const File& library,const Sources& roots,
    const File& definition,const File& recording,const String& hash,const std::atomic<bool>& cancelled)
{
    if(!inside(roots.samples,recording)||recording.isSymbolicLink()||!inside(roots.definitions,definition))return {};
    const auto target=auditionApprovalPath(library,roots,definition);
    if(!inside(library,target)||!target.existsAsFile()||target.isSymbolicLink()||target.getSize()>2*1024*1024)return {};
    auto xml=XmlDocument::parse(target);
    if(!xml||!xml->hasTagName("OWNER_AUDITION_PCM")||xml->getStringAttribute("profile")!=roots.profileID
       ||xml->getStringAttribute("sampleRoot")!=roots.samples.getFullPathName()
       ||xml->getStringAttribute("definitionRoot")!=roots.definitions.getFullPathName()
       ||xml->getStringAttribute("definition")!=definition.getRelativePathFrom(roots.definitions)
       ||xml->getStringAttribute("definitionSha256")!=checksum(definition,cancelled))return {};
    for(auto* entry:xml->getChildIterator())if(entry->hasTagName("RECORDING")&&entry->getStringAttribute("path")==recording.getRelativePathFrom(roots.samples)){
        if(entry->getStringAttribute("sha256")!=hash)return {};
        const auto order=entry->getStringAttribute("order");
        if(order!="little"&&order!="big")return {};
        const Pcm layout{unsigned(entry->getIntAttribute("bits")),unsigned(entry->getIntAttribute("channels")),unsigned(entry->getIntAttribute("rate")),0,0,order=="big"};
        const auto p=checkAuditionRecording(roots,recording,1,layout,cancelled);
        if(!p||entry->getStringAttribute("frames")!=String(int64(p->frames)))return {};
        return FamilyEvidence{*p,"Owner-approved raw audition",
            "Exact local definition and recording hashes, per-file signal and frame checks, owner approval of representative playback. Not independently verified PCM.",hash,"",true};
    }
    return {};
}

inline std::optional<Pcm> verifiedFormat(const File& library,const File& root,const File& recording,
                                        const String& hash,const Sources* sources,std::optional<FamilyEvidence>& family,
                                        const File& definition,AuditionFamily auditionScope,const std::atomic<bool>& cancelled)
{
    if(!recording.hasFileExtension("audio")||wavContainer(recording))return {};
    const auto manual=recipePath(library,root,recording);
    if(manual.existsAsFile())return recipe(manual,hash);
    if(sources){family=familyFormat(library,*sources,recording);if(family)return family->format;
        family=approvedAudition(library,*sources,definition,recording,hash,cancelled);if(family)return family->format;}
    if(auditionScope!=AuditionFamily::none&&sources&&inside(sources->samples,recording)){
        const auto* rule=auditionRule(auditionScope);
        const auto midi=auditionPitch(auditionScope,recording.getFileNameWithoutExtension());
        if(rule&&midi){
            const auto size=recording.getSize();
            if(size<=0||size>64*1024*1024||size%4!=0)
                throw std::runtime_error("Pitched candidate has invalid PCM frame layout.");
            const Pcm candidate{16,2,44100,0,uint64_t(size/4),false};
            std::ifstream input(localPath(recording),std::ios::binary);
            if(!input)throw std::runtime_error("Cannot read pitched candidate.");
            inspect(input,uint64_t(size),candidate);
            if(!pianoPcmSignal(input,candidate.frames,*midi,cancelled))
                throw std::runtime_error("Pitched candidate failed pitch/byte-order signal check; independent verification required.");
            family=FamilyEvidence{candidate,rule->rule,
                "Exact inspected SFZ and three owner-auditioned source hashes; per-file frame/pitch/byte-order checks. Not independent reference verification.",
                rule->anchors[1].second,"",true};
            return candidate;
        }
    }
    return {};
}
struct Analysis
{
    int regions = 0, supported = 0, unsupported = 0;
    int64 estimatedBytes = 0;
    bool complete = false, limited = false;
    StringArray issues;
    std::map<File,int64> verifiedFiles;
    std::set<File> auditionFiles;
    std::map<File,std::uint64_t> pendingRaw;
    std::set<String> unresolved, unsupportedOpcodes;
    std::set<File> dependencies;
    bool fragment=false, missingDependency=false;
};

inline Analysis analyze (const File& root, const File& definition, const File& library, std::atomic<bool>& cancelled, const Sources* sources=nullptr)
{
    Analysis analysis;
    const auto selectedRoot = localPath (root).lexically_normal();
    const auto base = std::filesystem::canonical (selectedRoot);
    const auto permitted = [&] (const sfz::Path& path)
    {
        return contains (selectedRoot, path) && contains (base, std::filesystem::weakly_canonical (path));
    };
    const auto path = localPath (definition);
    auto auditionScope=sources?sources->inspectedFamily(definition):AuditionFamily::none;
    if(sources&&!sources->auditionAnchors.count(auditionScope))auditionScope=AuditionFamily::none;
    if(sources){
        const auto bank=sources->bankDescription(definition);
        if(bank.isNotEmpty())analysis.issues.add("Bank: "+bank);
    }
    const auto document = sfz::Parser().parse (path, [&] (const sfz::Path& dependency) -> std::optional<std::string>
    {
        if (cancelled.load() || ! permitted (dependency)) return {};
        if(dependency!=path)analysis.dependencies.insert(localFile(dependency));
        const auto file = localFile (dependency);
        MemoryBlock bytes;
        if (! file.existsAsFile() || file.getSize() > 8 * 1024 * 1024 || ! file.loadFileAsData (bytes)) return {};
        if (bytes.isEmpty()) return std::string();
        return std::string (static_cast<const char*> (bytes.getData()), bytes.getSize());
    }, sampler::maxZones, true, sources ? sfz::Resolver([&](const sfz::Path& p){
        try{return localPath(sources->resolve(localFile(p),false));}catch(...){return sfz::Path{};}
    }) : sfz::Resolver{}, sources ? sources->installationMacros(definition) : sfz::MacroBindings{});
    if (! document.error.empty())
    {
        analysis.issues.add (String (document.error));
        analysis.fragment=document.error=="No SFZ regions found.";
        if(document.error.starts_with("Undefined SFZ macro:"))
            analysis.issues.add("The original player may supply additional installation variables. Unknown variables remain unsupported; no sample mapping was guessed.");
        analysis.missingDependency=document.error.starts_with("Cannot read SFZ definition:")||document.error.starts_with("Missing or ambiguous SFZ dependency:");
        return analysis;
    }

    for (const auto& warning : document.warnings)
    {
        analysis.issues.add (String (warning));
        if (warning.starts_with ("Unsupported header") || warning.starts_with ("Unsupported opcode in ignored header"))
            analysis.limited = true;
    }
    analysis.regions = static_cast<int> (document.regions.size());
    const bool neutralChoke=sfz::neutralChoke(document);
    const bool fluteFallback=sources&&sources->fluteDynamicsFallback(definition)&&!sfz::hasCc1Gain(document);
    const auto pedal=sfz::pedalMapping(document,sources?sources->installationMacros(definition):sfz::MacroBindings{},sources&&sources->fluteDynamicsFallback(definition));
    if(pedal.mixed){
        analysis.limited=true;
        analysis.issues.add("Mixed or unspecified sustain switches: instrument-level pedal mode not applied.");
    }
    if(pedal.mode==1)analysis.issues.add("Source sustain switch off: CC64 does not sustain released notes.");
    if(pedal.mode==2){
        analysis.limited=true;
        analysis.issues.add("CC64 manual legato: softens attacks without sustaining released notes; native approximation requires partial approval.");
    }
    if(fluteFallback){
        analysis.limited=true;
        analysis.issues.add("GPO4 Flute Solo Vib: CC1 dynamics fallback (approximate, requires partial approval).");
    }
    std::map<File,Pcm> verifiedSamples;
    std::set<String> failedSamples;
    bool invalidCc1=false;
    for (const auto& region : document.regions)
    {
        if (cancelled.load()) return analysis;
        try{
            const auto mapping=sfz::cc1Gain(document,region.ops,fluteFallback,true,sources&&sources->fluteDynamicsFallback(definition));
            if(mapping.active){
                analysis.issues.addIfNotAlreadyThere(fluteFallback?"CC1 gain fallback: ppp–fff (2/128–128/128), 5 ms smoothing.":"CC1 source gain mapping: continuous native modulation.");
                if(mapping.musicalRange)analysis.issues.addIfNotAlreadyThere("Musical CC1 range: 0/1 = ppp, 127 = fff; explicit crossfade zeros preserved.");
                if(mapping.approximate)analysis.limited=true;
            }
            const auto release=sfz::cc21Release(document,region.ops);
            if(release.active){
                analysis.issues.addIfNotAlreadyThere("CC21: authored release duration and default mapped; native envelope shape approximate.");
                if(release.approximate)analysis.limited=true;
            }
        }catch(const std::exception& e){
            analysis.limited=true;
            invalidCc1=true;
            analysis.issues.addIfNotAlreadyThere("CC1/CC21 mapping requires investigation: "+String(e.what()));
        }
        std::set<std::string> modulationKeys;
        try{
            const auto modulation=sfz::translateModulation(document,region.ops);
            modulationKeys=modulation.consumed;
            if(modulation.timbre.active())analysis.issues.addIfNotAlreadyThere("Per-region native timbre: EQ, filter and supported controller/LFO destinations mapped; bounded approximation requires playback comparison.");
            const auto effects=sfz::sourceEffects(document);
            if(effects.stageHint)analysis.issues.addIfNotAlreadyThere("Source Stage pan/depth can be applied as an optional native seat. Proprietary mic/room settings not emulated.");
            if(effects.userEq){analysis.limited=true;analysis.issues.addIfNotAlreadyThere("Instrument-level ARIA EQ controls 1200-1204 remain unsupported, separate from mapped region EQ.");}

            for(const auto& warning:modulation.warnings){analysis.issues.addIfNotAlreadyThere(String(warning));analysis.limited=true;}
        }catch(const std::exception& e){
            invalidCc1=true;analysis.limited=true;
            analysis.issues.addIfNotAlreadyThere("Modulation requires investigation: "+String(e.what()));
        }
        for (const auto& [key, value] : region.ops)
        {
            if(modulationKeys.count(key))continue;
            const auto cc = key.starts_with ("locc") || key.starts_with ("hicc")
                ? sfz::integer (std::string_view (key).substr (4)) : std::nullopt;
            if(!neutralChoke&&sfz::timedChokeOpcode(key,value)){
                analysis.limited=true;
                analysis.issues.addIfNotAlreadyThere("Timed choke: native linear fade approximation; validate original curve by listening.");
                continue;
            }
            if (! sfz::translatedOpcodes().count (key) && !sfz::recoveryOpcode(key,value,neutralChoke) && key != "polyphony" && (! cc || *cc < 0 || *cc >= 120))
            {
                analysis.issues.addIfNotAlreadyThere ("Unsupported or unverified opcode: " + String (key));
                analysis.unsupportedOpcodes.insert(String(key));
                analysis.limited = true;
            }
        }
        const auto samplePath = sfz::samplePath (path, region.ops);

        try
        {
            if(sfz::get(region.ops,"sample").empty())throw std::runtime_error("Missing sample opcode.");
            const auto sample = sources ? sources->resolve(localFile(samplePath),true) : localFile(samplePath);
            if ((!sources&&!permitted(samplePath)) || ! sample.existsAsFile())
                throw std::runtime_error ("Missing recording or path outside the original library.");
            if (! sample.hasFileExtension ("audio;wav;wave")) throw std::runtime_error ("Unsupported recovery recording extension.");
            const auto size = sample.getSize();
            if (size <= 0 || static_cast<std::uint64_t> (size) > UINT32_MAX)
                throw std::runtime_error ("Empty recording or RIFF size limit exceeded.");

            auto it=verifiedSamples.find(sample);
            if(it==verifiedSamples.end()){

                std::optional<FamilyEvidence> family;
                const auto verified=sample.hasFileExtension("audio")&&!wavContainer(sample)
                    ? verifiedFormat(library,sources?sources->samples:root,sample,checksum(sample,cancelled),sources,family,definition,auditionScope,cancelled):std::nullopt;
                if(sources&&sample.hasFileExtension("audio")&&!wavContainer(sample)&&!verified){
                    std::uint64_t needed=1;
                    for(const auto* key:{"offset","end","loop_start","loop_end"}){
                        const auto value=sfz::get(region.ops,key);if(value.empty())continue;
                        const auto n=sfz::integer(value);
                        if(!n||*n<0){needed=UINT64_MAX;break;}
                        needed=std::max(needed,std::uint64_t(*n)+1);
                    }
                    auto& pending=analysis.pendingRaw[sample];pending=std::max(pending,needed);
                }
                std::ifstream input(localPath(sample),std::ios::binary);
                if(!input)throw std::runtime_error("Could not open recording.");
                const auto format=inspect(input,uint64_t(size),verified);
                const auto bytes=std::max<int64>(size,int64(format.frames*format.channels*(format.bits/8))+45);
                analysis.estimatedBytes+=bytes;analysis.verifiedFiles.emplace(sample,bytes);++analysis.supported;
                if(family){
                    analysis.issues.addIfNotAlreadyThere(String(family->auditionBased?"Audition-supported candidate: ":"Verified family: ")+family->rule+" | "+family->evidence);
                    if(family->auditionBased){analysis.auditionFiles.insert(sample);analysis.limited=true;}
                }
                it=verifiedSamples.emplace(sample,format).first;
            }
            if(sources)for(const auto* key:{"offset","end","loop_start","loop_end"}){
                const auto text=sfz::get(region.ops,key);
                if(text.empty())continue;
                const auto n=sfz::integer(text);
                if(!n||*n<0||uint64_t(*n)>=it->second.frames)throw std::runtime_error("SFZ offset/loop endpoint is outside verified recording.");
            }
        }
        catch (const std::exception& error)
        {
            const auto key=localFile(samplePath).getFullPathName();
            if(failedSamples.insert(key).second)++analysis.unsupported;
            analysis.unresolved.insert(key);
            analysis.issues.addIfNotAlreadyThere (localFile (samplePath).getFileName() + ": " + String (error.what()));
        }
    }
    analysis.complete = ! cancelled.load() && !invalidCc1 && analysis.supported > 0 && analysis.unsupported == 0;
    return analysis;
}

struct Installation
{
    File preset;
    String report, id;
};

inline Result install (const File& sourceRoot, const File& definition, const File& library,
                       Installation& installed, bool allowPartial, std::atomic<bool>& cancelled, std::atomic<int>* progress,
                       const Sources* sources=nullptr)
{
    try
    {
        if(sources&&(!separateDestination(sources->definitions,library)||!separateDestination(sources->samples,library)))
            return Result::fail("Destination overlaps original definition or recording folder.");
        const auto canonicalRoot = std::filesystem::canonical (localPath (sourceRoot));
        const auto destination = std::filesystem::weakly_canonical (localPath (library));
        if (contains (canonicalRoot, destination))
            return Result::fail ("The Studio content destination must be outside the original library folder.");
        const auto permitted = [&] (const File& file)
        {
            return file.isAChildOf (sourceRoot)
                && contains (canonicalRoot, std::filesystem::weakly_canonical (localPath (file)));
        };
        if (! permitted (definition)) return Result::fail ("The definition is outside the selected library.");
        auto auditionScope=sources?sources->inspectedFamily(definition):AuditionFamily::none;
        if(sources&&!sources->checkAuditionAnchors(auditionScope,cancelled))auditionScope=AuditionFamily::none;
        const auto relativeDefinition = definition.getRelativePathFrom (sourceRoot);
        const auto sourceIdentity=sources?(sources->profileID=="CUSTOM"?String("CUSTOM/")+sourceRoot.getFileName():String(profile(sources->profileID).id)):sourceRoot.getFileName();
        const auto id = digest (sourceIdentity + "/" + relativeDefinition);
        const auto store = library.getChildFile ("Recovered");
        const auto parent = store.getChildFile (id);
        const auto stage = parent.getChildFile (".import-" + Uuid().toString());
        if (!inside(library,stage)||contains (canonicalRoot, std::filesystem::weakly_canonical (localPath (stage)))
            ||(sources&&inside(sources->samples,stage)))
            return Result::fail ("The managed content folder resolves inside the original library.");
        sampler::BankImportMedia transaction;
        const auto media = stage.getChildFile ("Samples");
        transaction.directory = stage;
        if (auto result = media.createDirectory(); result.failed()) return result;

        XmlElement manifest ("STUDIO_RECOVERED_INSTRUMENT");
        manifest.setAttribute ("version", 1);
        manifest.setAttribute ("id", id);
        manifest.setAttribute ("library", sourceIdentity);
        if(sources){manifest.setAttribute("profile",sources->profileID);manifest.setAttribute("profileVersion",profile(sources->profileID).version);}
        manifest.setAttribute ("definition", relativeDefinition);
        manifest.setAttribute ("permissions", "Local recovery only; redistribution permission unverified.");
        std::map<File, String> definitions;
        StringArray audioEvidence;
        if(sources){
            const auto found=sources->banks.find(definition);
            if(found!=sources->banks.end()){
                if(found->second.ambiguous||!inside(sourceRoot,found->second.source)||checksum(found->second.source,cancelled)!=found->second.hash)
                    return Result::fail("Bank changed or is ambiguous. Analyze again.");
                definitions.emplace(found->second.source,found->second.hash);
            }
            manifest.setAttribute("bank",sources->bankDescription(definition));
        }
        std::map<File, File> mapped;
        std::map<String, File> recordings;
        int64 sourceBytes = 0, installedBytes = 0, sharedBytes=0;
        int sharedCount=0;
        const auto pool=store.getChildFile("Shared Recordings");
        sampler::Plugin::SfzRecovery recovery {
            allowPartial,
            [&] (const File& file)
            {
                if (! permitted (file) || ! file.existsAsFile() || file.getSize() > 8 * 1024 * 1024)
                    return false;
                definitions.try_emplace (file, SHA256 (file).toHexString());
                return true;
            },
            [&] (const File& requested, File& output) -> Result
            {
                try
                {
                    const auto source=sources?sources->resolve(requested,true):requested;
                    if (const auto found = mapped.find (source); found != mapped.end())
                    {
                        output = found->second;
                        return Result::ok();
                    }
                    if ((!sources&&!permitted(source)) || (sources&&!inside(sources->samples,source)) || ! source.existsAsFile())
                        throw std::runtime_error ("Missing recording or path outside the selected library.");
                    if (! source.hasFileExtension ("audio;wav;wave"))
                        throw std::runtime_error ("Unsupported recovery recording extension.");
                    const auto size = source.getSize();
                    if (size <= 0 || static_cast<std::uint64_t> (size) > UINT32_MAX)
                        throw std::runtime_error ("Empty recording or RIFF size limit exceeded.");
                    const auto sourceHash = checksum (source, cancelled);
                    const auto relative = source.getRelativePathFrom (sources?sources->samples:sourceRoot);
                    std::ifstream input (localPath (source), std::ios::binary);
                    if (! input) throw std::runtime_error ("Could not read source recording.");
                    std::optional<FamilyEvidence> family;
                    const auto verified=verifiedFormat(library,sources?sources->samples:sourceRoot,source,sourceHash,sources,family,definition,auditionScope,cancelled);
                    if(family&&family->auditionBased&&!allowPartial)throw std::runtime_error("Audition-supported PCM requires explicit partial mapping approval.");
                    const auto format = inspect (input, static_cast<std::uint64_t> (size), verified);
                    const auto candidate = media.getChildFile (String (static_cast<int> (mapped.size())) + ".wav");
                    {
                        std::ofstream target (localPath (candidate), std::ios::binary);
                        if (! target) throw std::runtime_error ("Could not open destination recording.");
                        convert (input, target, static_cast<std::uint64_t> (size), verified, cancelled);
                    }
                    if (cancelled.load()) throw std::runtime_error ("Import cancelled.");
                    if (checksum (source, cancelled) != sourceHash)
                        throw std::runtime_error ("Source recording changed during conversion.");
                    const auto outputHash = checksum (candidate, cancelled);
                    const auto [found, unique] = recordings.try_emplace (outputHash, candidate);
                    output = found->second;
                    if (! unique && ! candidate.deleteFile())
                        throw std::runtime_error ("Could not discard the staged duplicate.");
                    sourceBytes += size;

                    if (unique) {
                        installedBytes += output.getSize();
                        // Preserve G1 portable package paths. Hard links share
                        // the physical recording on supported filesystems.
                        // Never remove from the append-only pool on cancellation.
                        if(sources&&inside(library,pool)&&pool.createDirectory().wasOk()){
                            const auto pooled=pool.getChildFile(outputHash+".wav");
                            if(!inside(library,pooled)||pooled.isSymbolicLink())throw std::runtime_error("Unsafe shared recording path.");
                            std::error_code ec;
                            if(!pooled.exists())std::filesystem::create_hard_link(localPath(candidate),localPath(pooled),ec);
                            else {
                                if(!pooled.existsAsFile()||checksum(pooled,cancelled)!=outputHash)throw std::runtime_error("Shared recording is damaged; repair or choose another destination.");
                                const auto linked=media.getChildFile(Uuid().toString()+".link");
                                std::filesystem::create_hard_link(localPath(pooled),localPath(linked),ec);
                                if(!ec){std::filesystem::rename(localPath(linked),localPath(candidate),ec);
                                    if(!ec){++sharedCount;sharedBytes+=candidate.getSize();}else linked.deleteFile();}
                            }
                        }
                    }
                    if(family){
                        const auto dir=stage.getChildFile("Recipes");
                        if(dir.createDirectory().failed())throw std::runtime_error("Cannot create generated recipe folder.");
                        XmlElement generated(family->auditionBased?"AUDITION_SUPPORTED_PCM":"VERIFIED_PCM");generated.setAttribute("sha256",sourceHash);
                        if(family->auditionBased)audioEvidence.addIfNotAlreadyThere(family->evidence);
                        generated.setAttribute("bits",int(format.bits));generated.setAttribute("channels",int(format.channels));
                        generated.setAttribute("rate",int(format.rate));generated.setAttribute("order",format.bigEndian?"big":"little");
                        generated.setAttribute("offset",String(int64(format.offset)));generated.setAttribute("frames",String(int64(format.frames)));
                        generated.setAttribute("family",family->rule);generated.setAttribute("evidence",family->evidence);
                        generated.setAttribute("referenceRawSha256",family->rawHash);generated.setAttribute("referenceWavSha256",family->wavHash);
                        if(!generated.writeTo(dir.getChildFile(sourceHash+".pcm.xml")))throw std::runtime_error("Cannot save generated local recipe.");
                    }
                    mapped.emplace (source, output);
                    auto* row = manifest.createNewChildElement ("RECORDING");
                    row->setAttribute ("source", relative);
                    row->setAttribute ("sourceSha256", sourceHash);
                    row->setAttribute ("file", output.getRelativePathFrom (stage));
                    row->setAttribute ("sha256", outputHash);
                    row->setAttribute ("bits", static_cast<int> (format.bits));
                    row->setAttribute ("channels", static_cast<int> (format.channels));
                    row->setAttribute ("rate", static_cast<int> (format.rate));
                    row->setAttribute ("frames", String (static_cast<int64> (format.frames)));
                    row->setAttribute ("offset", String (static_cast<int64> (format.offset)));
                    row->setAttribute ("byteOrder", format.bigEndian ? "big" : "little");
                    if(family){row->setAttribute("familyRule",family->rule);row->setAttribute("verificationEvidence",family->evidence);
                        row->setAttribute("referenceRawSha256",family->rawHash);row->setAttribute("referenceWavSha256",family->wavHash);}
                    return Result::ok();
                }
                catch (const std::exception& error)
                {
                    return Result::fail (requested.getFileName() + ": " + String (error.what()));
                }

            },
            sources ? std::function<File(const File&)>([&](const File& path){
                try{return sources->resolve(path,false);}catch(...){return File();}
            }) : std::function<File(const File&)>{},
            sources ? sources->installationMacros(definition) : sfz::MacroBindings{},
            sources && sources->fluteDynamicsFallback(definition)
        };
        sampler::Instrument instrument;
        String report;
        if (auto result = sampler::Plugin::prepareSfz (definition, {}, instrument, report, &cancelled, progress, &recovery);
            result.failed()) return result;
        if(!audioEvidence.isEmpty())report="Audio evidence (not independently verified):\n"+audioEvidence.joinIntoString("\n")+"\n"+report;
        for (const auto& [file, hash] : definitions)
        {
            if (cancelled.load()) return Result::fail ("Import cancelled.");
            if (! permitted (file) || ! file.existsAsFile() || SHA256 (file).toHexString() != hash)
                return Result::fail ("An SFZ dependency changed during import. Analyze and retry.");
            auto* row = manifest.createNewChildElement ("DEFINITION");
            row->setAttribute ("path", file.getRelativePathFrom (sourceRoot));
            row->setAttribute ("sha256", hash);
        }
        instrument.sourceInstrument = relativeDefinition;
        instrument.sourceLibrary = sourceIdentity;
        const auto pickedName = File::createLegalFileName (definition.getFileNameWithoutExtension()).substring (0, 100);
        const auto target = stage.getChildFile (pickedName + ".studiosampler");
        if (auto result = sampler::Plugin::writeConvertedPreset (instrument, target); result.failed()) return result;
        manifest.setAttribute ("preset", target.getFileName());
        manifest.setAttribute ("presetSha256", SHA256 (target).toHexString());
        const auto finalFolder = parent.getChildFile (digest (manifest.toString (XmlElement::TextFormat().singleLine())));
        const auto finalPreset = finalFolder.getChildFile (target.getFileName());
        if(!inside(library,finalFolder)||finalFolder.isSymbolicLink())return Result::fail("Unsafe recovery revision destination.");
        const auto summary = "Library: " + sourceIdentity + " | "
            + String (static_cast<int> (mapped.size())) + " recordings | "
            + String (static_cast<int> (mapped.size() - recordings.size())) + " duplicate recordings | "
            + File::descriptionOfSizeInBytes (sourceBytes) + " source | "
            + File::descriptionOfSizeInBytes (installedBytes) + " package media | "
            + String(sharedCount)+" shared pool links reused ("+File::descriptionOfSizeInBytes(sharedBytes)+")\n"
            + finalFolder.getFullPathName() + "\n";
        if (! manifest.writeTo (stage.getChildFile ("Manifest.xml"))
            || ! stage.getChildFile ("Compatibility.txt").replaceWithText (summary + report))
            return Result::fail ("Could not write the recovery manifest and report.");
        if (cancelled.load()) return Result::fail ("Import cancelled.");
        if (finalFolder.exists())
        {
            if (! finalPreset.existsAsFile() || ! finalFolder.getChildFile ("Manifest.xml").existsAsFile()
                || SHA256 (finalPreset) != SHA256 (target))
                return Result::fail ("Existing recovery revision is incomplete or changed.");
            for (const auto& [hash, file] : recordings)
            {
                if (cancelled.load()) return Result::fail ("Import cancelled.");
                const auto previous = finalFolder.getChildFile (file.getRelativePathFrom (stage));
                if (! inside(library,previous)||previous.isSymbolicLink()||! previous.existsAsFile() || checksum (previous, cancelled) != hash)
                    return Result::fail ("Existing recovery revision has missing or changed recordings.");
            }
        }
        else
        {
            // A same-filesystem rename publishes only the complete package.
            std::filesystem::rename (localPath (stage), localPath (finalFolder));
            transaction.keep = true;
        }
        if (progress) progress->store (100);
        installed = { finalPreset, summary + report, id };
        return Result::ok();
    }
    catch (const std::exception& error)
    {
        return Result::fail (String (error.what()));
    }
}
}
