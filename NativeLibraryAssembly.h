// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "NativeGpoTranslator.h"
#include <algorithm>

namespace studio::nativeLibrary
{
using namespace nativegpo;
using sfz::path;

struct Profile
{
    const char* id;
    const char* name;
    int banks, programs, regions, recordings;
    bool isGpo5=false;
    bool isGos=false;
    bool isIo=false;
    bool isComb=false;
    bool isWorld=false;
    bool isHarps=false;
    bool isJabb=false;
};
inline constexpr Profile gpo4{"studio.garritan.gpo4.standard", "GPO4 Standard", 27, 295, 25568, 3282};
inline constexpr Profile gpo5{"studio.garritan.gpo5.standard", "GPO5 Standard", 1, 507, 60777, 14342, true};
inline constexpr Profile gos{"studio.garritan.gos.standard", "Garritan Orchestral Strings", 1, 261, 13765, 7262, false, true};
inline constexpr Profile io{"studio.garritan.io.standard", "Garritan Instant Orchestra", 1, 259, 14441, 2156, false, false, true};
inline constexpr Profile comb{"studio.garritan.comb.standard", "Garritan Concert and Marching Band 2", 1, 284, 16933, 2573, false, false, false, true};
inline constexpr Profile world{"studio.garritan.world.standard", "Garritan World Instruments", 1, 299, 243589, 5796, false, false, false, false, true};
inline constexpr Profile harps{"studio.garritan.harps.standard", "Garritan Harps", 1, 37, 27984, 1037, false, false, false, false, false, true};
inline constexpr const char* harpsBank="Banks/Standard/Harps.bank.xml";
inline constexpr const char* harpsBankHash="e94a725c2b32d41d472031288f81b506871a326d864538247aeb32889f28b38d";
inline constexpr int harps24bitCount=831,harps16bitCount=206;
inline constexpr int worldReviewPrograms=300, worldReviewRecordings=5840;
inline constexpr const char* worldBank="Banks/01 Standard/World Instruments.Standard.bank.xml";
inline constexpr const char* worldBankHash="4ce7deb468184a3983c591a9b2300bd2fe0f4f6e59e1f5931e5c169a8e81b27f";
inline constexpr const char* worldMissingSource="Percussion/207 TbtnBowl_0002102C.audio";
inline constexpr const char* worldBlockedName="Standard/Percussion/Other Asian Regions/Tibetan Singing Bowls";
inline constexpr const char* worldBlockedDefinitionHash="9bc3870d71406d89064721326ce88d38afbc2f5c134ecbcb620e332d36dda25e";
inline constexpr const char* combBank="Banks/1Standard/CMB_STD.bank.xml";
inline constexpr const char* combBankHash="527aa57cc0a30b2dbcc53342f64f8ac7f2c326881df85277d4b7b7b2a7d31ed3";
inline constexpr Profile jabb{"studio.garritan.jabb.standard", "Garritan Jazz and Big Band 3", 1, 343, 57615, 5545, false, false, false, false, false, false, true};
inline constexpr const char* jabbBank="Banks/1Standard/JABB_STD.bank.xml";
inline constexpr const char* jabbBankHash="b6b442893f17222ff94ac36b18a34e68607c2b5b400a706d12b1432feb7a6be6";
inline constexpr const char* ioBank="Banks/Standard/Instant Orchestra.bank.xml";
inline constexpr const char* ioBankHash="3d092ef4ac8d825387f53f712b2400f29d28d95a4aa3905005744d9b6f735107";
inline constexpr const char* gosBankHash="a5b94783c7459c9925f9d95ef2017773a2f6320920f31a932ba55d8c2012d1d0";
inline constexpr int gpo5UniqueRecordings=14193;
inline constexpr const char* gpo5BankHash="5d2220afc7aa1ded9a1052edddf799ed85d42a53d4b37d0eb467abe3025e65f5";
struct AssemblyInputs { File review, report, wavs, conversion, destination; };
struct AssemblyResult { File root; int recordings = 0; int64 before = 0, after = 0, packageBytes = 0; int programs=0, regions=0, sourceRecordings=0; };

inline std::unique_ptr<XmlElement> readXml(const File& file, int64 maxBytes)
{
    require(file.existsAsFile() && !file.isSymbolicLink() && file.getSize() > 0
            && file.getSize() <= maxBytes, "Missing, unsafe or oversized XML document.");
    const auto text = file.loadFileAsString();
    require(!text.containsIgnoreCase("<!DOCTYPE"), "XML document types are unsupported.");
    auto xml = XmlDocument::parse(text);
    require(bool(xml), "Invalid XML document.");
    return xml;
}

// Reuse the native sampler's version-aware limits at every XML read.
inline std::unique_ptr<XmlElement> readPresetXml(const File& file)
{
    auto xml=readXml(file,sampler::maxPresetBytes);
    require(xml->hasTagName("STUDIO_SAMPLER"),"Invalid native sampler preset document.");
    if(file.getSize()>sampler::presetByteLimit(*xml))
        throw std::runtime_error((String("Preset exceeds schema-specific size limit: ")+file.getFullPathName()
            +" | "+String(file.getSize())+" bytes | maximum "+String(sampler::presetByteLimit(*xml))).toStdString());
    return xml;
}
inline String familyFor(const String& name, const String& category)
{
    if (category == "Pipe Organ") return "Pipe Organs";
    if (category != "Percussion") return category;
    for (const auto* word : {"timpani", "marimba", "xylophone", "glockenspiel", "vibraphone",
                             "celesta", "tubular bells", "crotales", "bell lyra"})
        if (name.containsIgnoreCase(word)) return "Pitched Percussion";
    return "Unpitched Percussion";
}

// GPO5 Standard bank category fields can be blank or inconsistent.
// The ordered authored hierarchy is the authoritative top-level family.
inline String gpo5Family(const String& name,const String& category)
{
    const auto folder=name.fromFirstOccurrenceOf("/",false,false).upToFirstOccurrenceOf("/",false,false);
    if(folder=="01 Woodwinds")return "Woodwinds";
    if(folder=="02 Brass")return "Brass";
    if(folder=="03 Percussion"){
        if(category=="Pitched Percussion"||category=="Unpitched Percussion")return category;
        return familyFor(name,"Percussion");
    }
    if(folder=="04 Harps")return "Harps";
    if(folder=="05 Keyboards")return "Keyboards";
    if(folder=="06 Pipe Organ")return "Pipe Organs";
    if(folder=="07 Solo Strings")return "Solo Strings";
    if(folder=="08 Section Strings")return "Section Strings";
    if(folder=="09 Choir")return "Choir";
    if(folder=="10 Garritan Orchestral Strings")return "Garritan Orchestral Strings";
    return familyFor(name,category);
}

// Keep the authored Instant Orchestra hierarchy while exposing familiar families.
inline String ioFamily(const String& name)
{
    const auto folder=name.upToFirstOccurrenceOf("/",false,false);
    if(folder=="Wind Patches")return "Woodwinds";
    if(folder=="Brass Patches")return "Brass";
    if(folder=="String Patches")return "Strings";
    if(folder=="Choir Patches")return "Choir";
    if(folder=="Harps and FX")return "Harps";
    if(folder=="Percussion Patches")return "Unpitched Percussion";
    if(folder=="Pitched Percussion Patches")return "Pitched Percussion";
    if(folder=="Keyboards"||folder=="Blending Textures"||folder=="Mixtures"||folder=="Effects Patches")return folder;
    return "Unclassified";
}
inline std::set<String> ioReceiptHashes(const XmlElement& report)
{
    const auto* receipts=report.getChildByName("INDIVIDUAL_CONVERSION_RECEIPTS");
    require(receipts&&receipts->getNumChildElements()==6,"IO4 requires the six reviewed individual conversion receipts.");
    std::set<String> hashes;
    for(auto* row:receipts->getChildIterator()){
        const auto hash=row->getStringAttribute("sha256");
        require(row->hasTagName("RECEIPT")&&sha(hash)&&hashes.insert(hash).second,"Invalid or duplicate IO receipt fingerprint.");
    }
    return hashes;
}

// Retain the complete authored hierarchy, including Lite patches.
inline String combFamily(const String& hierarchy)
{
    auto name=hierarchy;
    if(name.startsWith("Standard/"))name=name.fromFirstOccurrenceOf("/",false,false);
    if(name.startsWith("04 Lite/"))name=name.fromFirstOccurrenceOf("/",false,false);
    const auto folder=name.upToFirstOccurrenceOf("/",false,false);
    if(folder=="01 Woodwinds and Saxes")return "Woodwinds";
    if(folder=="02 Brass")return "Brass";
    if(folder=="03 Drums and Percussion"||folder=="03 Cymbals and Mallets")return "Percussion";
    return "Unclassified";
}
inline std::set<String> combReceiptHashes(const XmlElement& report)
{
    const auto* receipts=report.getChildByName("INDIVIDUAL_CONVERSION_RECEIPTS");
    require(receipts&&receipts->getNumChildElements()==4,
            "COMB3 requires the two reviewed conversion receipts and two matching verification receipts.");
    std::set<String> hashes;
    for(auto* row:receipts->getChildIterator()){
        const auto hash=row->getStringAttribute("sha256");
        require(row->hasTagName("RECEIPT")&&sha(hash)&&hashes.insert(hash).second,"Invalid or duplicate COMB receipt fingerprint.");
    }
    require(hashes.count(report.getStringAttribute("conversionReportSha256"))==1,
            "COMB main conversion receipt is missing from the reviewed fingerprints.");
    return hashes;
}

inline const std::set<String>& harpsProgramNames()
{
    static const std::set<String> names{
        "01 Salvi Pedal Harp 1/01 Salvi Harp 1 KS",
        "01 Salvi Pedal Harp 1/02 Salvi Harp 1 Sustain",
        "01 Salvi Pedal Harp 1/03 Salvi Harp 1 Picked",
        "01 Salvi Pedal Harp 1/04 Salvi Harp 1 Harmonics",
        "01 Salvi Pedal Harp 1/05 Salvi Harp 1 Pres de la Table",
        "01 Salvi Pedal Harp 1/06 Salvi Harp 1 Damped",
        "02 Salvi Pedal Harp 2/01 Salvi Harp 2 KS",
        "02 Salvi Pedal Harp 2/02 Salvi Harp 2 Sustain",
        "02 Salvi Pedal Harp 2/03 Salvi Harp 2 Picked",
        "02 Salvi Pedal Harp 2/04 Salvi Harp 2 Harmonics",
        "02 Salvi Pedal Harp 2/05 Salvi Harp 2 Pres de la Table",
        "02 Salvi Pedal Harp 2/06 Salvi Harp 2 Damped",
        "03 Venus Concert Grand 1/01 Venus Harp 1 KS",
        "03 Venus Concert Grand 1/02 Venus Harp 1 Sustain",
        "03 Venus Concert Grand 1/03 Venus Harp 1 Picked",
        "03 Venus Concert Grand 1/04 Venus Harp 1 Harmonics",
        "03 Venus Concert Grand 1/05 Venus Harp 1 Pres de la Table",
        "03 Venus Concert Grand 1/06 Venus Harp 1 Damped",
        "04 Venus Concert Grand 2/01 Venus Harp 2 KS",
        "04 Venus Concert Grand 2/02 Venus Harp 2 Sustain",
        "04 Venus Concert Grand 2/03 Venus Harp 2 Picked",
        "04 Venus Concert Grand 2/04 Venus Harp 2 Harmonics",
        "04 Venus Concert Grand 2/05 Venus Harp 2 Pres de la Table",
        "04 Venus Concert Grand 2/06 Venus Harp 2 Damped",
        "05 Lyon & Healy Harp 1/01 Lyon & Healy Harp 1 KS",
        "05 Lyon & Healy Harp 1/02 Lyon & Healy Harp 1 Sustain",
        "05 Lyon & Healy Harp 1/03 Lyon & Healy Harp 1 Picked",
        "05 Lyon & Healy Harp 1/04 Lyon & Healy Harp 1 Harmonics",
        "05 Lyon & Healy Harp 1/06 Lyon & Healy Harp 1 Damped",
        "06 Gliss Harps/01 Salvi Gliss Harp 1 Sustain",
        "06 Gliss Harps/02 Salvi Gliss Harp 1 Picked",
        "06 Gliss Harps/03 Salvi Gliss Harp 1 Pres de la Table",
        "06 Gliss Harps/04 Salvi Gliss Harp 2 Sustain",
        "06 Gliss Harps/05 Salvi Gliss Harp 2 Pres de la Table",
        "06 Gliss Harps/06 Venus Gliss Harp 1 Sustain",
        "06 Gliss Harps/07 Venus Gliss Harp 2 Sustain",
        "06 Gliss Harps/08 Lyon & Healy Gliss Harp 1 Sustain",
    };
    return names;
}
inline bool harpsIdentity(const String& id,const String& hierarchy,const String& bankHash)
{
    return id==String(harpsBank)+":"+hierarchy&&bankHash==harpsBankHash
        &&safeRelative(path(hierarchy.toStdString()))&&harpsProgramNames().count(hierarchy)==1;
}
inline bool harpsRecordingLayout(const String& source,int bits,int channels,int rate,bool floating)
{
    return channels==2&&rate==44100&&!floating
        &&((source.endsWith("0002182c.audio")&&bits==24)||(source.endsWith("0002102c.audio")&&bits==16));
}
inline std::set<String> harpsReceiptHashes(const XmlElement& report)
{
    const auto* receipts=report.getChildByName("INDIVIDUAL_CONVERSION_RECEIPTS");
    require(receipts&&receipts->getNumChildElements()==2,
        "HARPS3 requires the full conversion and matching verification receipts.");
    std::set<String> hashes;
    for(auto* row:receipts->getChildIterator()){
        const auto hash=row->getStringAttribute("sha256");
        require(row->hasTagName("RECEIPT")&&sha(hash)&&hashes.insert(hash).second,"Invalid or duplicate Harps receipt fingerprint.");
    }
    require(hashes.count(report.getStringAttribute("conversionReportSha256"))==1,"Harps main conversion receipt is missing from reviewed fingerprints.");
    return hashes;
}
inline void validateHarpsInventory(const XmlElement& report)
{
    const auto* rows=report.getChildByName("PROGRAMS");
    const auto* verified=report.getChildByName("VERIFIED_RECORDINGS");
    require(rows&&verified&&rows->getNumChildElements()==harps.programs&&verified->getNumChildElements()==harps.recordings,
        "Incomplete HARPS2.1 report inventory.");
    std::set<String> ids,referenced,available;
    int regions=0,depth24=0,depth16=0;
    for(auto* row:rows->getChildIterator()){
        const auto id=row->getStringAttribute("id"),name=row->getStringAttribute("name");
        require(row->hasTagName("PROGRAM")&&harpsIdentity(id,name,row->getStringAttribute("bankSha256"))
            &&ids.insert(id).second&&row->getStringAttribute("status")=="review-candidate",
            "Unknown, duplicate or blocked Harps program.");
        const auto* refs=row->getChildByName("RECORDINGS");
        const int count=row->getIntAttribute("regions");
        require(count>0&&count<=sampler::maxZones&&refs&&refs->getNumChildElements()>0
            &&refs->getNumChildElements()==row->getIntAttribute("recordings"),
            "Incomplete Harps region or recording inventory.");
        regions+=count;
        std::set<String> distinct;
        for(auto* ref:refs->getChildIterator()){
            const auto source=ref->getStringAttribute("source");
            require(ref->hasTagName("REF")&&safeRelative(path(source.toStdString()))&&distinct.insert(source).second,
                "Invalid or duplicate Harps recording reference.");
            referenced.insert(source);
        }
    }
    for(auto* row:verified->getChildIterator()){
        const auto source=row->getStringAttribute("source");
        require(row->hasTagName("WAV")&&safeRelative(path(source.toStdString()))&&available.insert(source).second,
            "Invalid Harps verified recording.");
        if(source.endsWith("0002182c.audio"))++depth24;
        else if(source.endsWith("0002102c.audio"))++depth16;
        else throw std::runtime_error("Unknown Harps recording family.");
    }
    require(regions==harps.regions&&referenced==available&&depth24==harps24bitCount&&depth16==harps16bitCount,
        "Harps region or referenced stereo recording inventory differs from HARPS2.1.");
}
inline String worldFamily(const String& hierarchy)
{
    if(!hierarchy.startsWith("Standard/"))return "Unclassified";
    const auto folder=hierarchy.fromFirstOccurrenceOf("/",false,false).upToFirstOccurrenceOf("/",false,false);
    if(folder=="Winds")return "Woodwinds";
    if(folder=="Strings"||folder=="Percussion"||folder=="Other")return folder;
    return "Unclassified";
}
inline bool worldIdentity(const String& id,const String& hierarchy,const String& bankHash)
{
    return id==String(worldBank)+":"+hierarchy&&bankHash==worldBankHash
        &&safeRelative(path(hierarchy.toStdString()))&&worldFamily(hierarchy)!="Unclassified";
}
inline bool worldBlockedRow(const XmlElement& row)
{
    const auto* error=row.getChildByName("ERROR");
    return row.hasTagName("PROGRAM")&&row.getStringAttribute("status")=="blocked"
        &&row.getStringAttribute("name")==worldBlockedName
        &&worldIdentity(row.getStringAttribute("id"),worldBlockedName,row.getStringAttribute("bankSha256"))
        &&row.getStringAttribute("definitionSha256")==worldBlockedDefinitionHash
        &&row.getStringAttribute("preset").isEmpty()&&row.getStringAttribute("presetSha256").isEmpty()
        &&error&&error->getAllSubText()=="Region 83: Known missing WORLD source: original contains only four bytes.";
}
inline std::set<String> worldReceiptHashes(const XmlElement& report)
{
    const auto* receipts=report.getChildByName("INDIVIDUAL_CONVERSION_RECEIPTS");
    require(receipts&&receipts->getNumChildElements()==9,"WORLD3 requires the nine reviewed conversion and verification receipts.");
    std::set<String> hashes;
    for(auto* row:receipts->getChildIterator()){
        const auto hash=row->getStringAttribute("sha256");
        require(row->hasTagName("RECEIPT")&&sha(hash)&&hashes.insert(hash).second,"Invalid or duplicate World receipt fingerprint.");
    }
    require(hashes.count(report.getStringAttribute("conversionReportSha256"))==1,
            "World main conversion receipt is missing from the reviewed fingerprints.");
    return hashes;
}
inline std::set<String> worldReviewInventory(const XmlElement& report)
{
    const auto* rows=report.getChildByName("PROGRAMS");
    const auto* verified=report.getChildByName("VERIFIED_RECORDINGS");
    require(rows&&verified&&rows->getNumChildElements()==worldReviewPrograms
        &&verified->getNumChildElements()==worldReviewRecordings,"Incomplete WORLD2.5 report inventory.");
    std::set<String> ids,referenced,available;
    int candidates=0,blocked=0,regions=0;
    for(auto* row:rows->getChildIterator()){
        const auto id=row->getStringAttribute("id"),name=row->getStringAttribute("name");
        require(row->hasTagName("PROGRAM")&&worldIdentity(id,name,row->getStringAttribute("bankSha256"))
            &&ids.insert(id).second,"Invalid or duplicate World program identity.");
        if(row->getStringAttribute("status")=="blocked"){
            require(worldBlockedRow(*row),"Unexpected blocked World program.");++blocked;continue;
        }
        require(row->getStringAttribute("status")=="review-candidate"&&name!=worldBlockedName,
            "Unexpected World program status.");
        ++candidates;
        const auto* refs=row->getChildByName("RECORDINGS");
        const int count=row->getIntAttribute("regions");
        require(refs&&count>0&&count<=sampler::maxZones&&refs->getNumChildElements()==row->getIntAttribute("recordings"),
            "Incomplete World program region or recording inventory.");
        regions+=count;
        for(auto* ref:refs->getChildIterator()){
            const auto source=ref->getStringAttribute("source");
            require(ref->hasTagName("REF")&&safeRelative(path(source.toStdString()))&&!source.equalsIgnoreCase(worldMissingSource),
                "Invalid or missing World recording reference.");
            referenced.insert(source);
        }
    }
    for(auto* row:verified->getChildIterator()){
        const auto source=row->getStringAttribute("source");
        require(row->hasTagName("WAV")&&safeRelative(path(source.toStdString()))&&!source.equalsIgnoreCase(worldMissingSource)
            &&available.insert(source).second,"Invalid or duplicate World verified recording.");
    }
    require(candidates==world.programs&&blocked==1&&regions==world.regions
        &&int(referenced.size())==world.recordings&&std::includes(available.begin(),available.end(),referenced.begin(),referenced.end()),
        "World candidate or recording inventory differs from the accepted WORLD2.5 report.");
    return referenced;
}

// JABB Lite programs retain their hierarchy and use the corresponding
// full instrument family. Bank categories are not reliable for combinations.
inline String jabbFamily(const String& hierarchy)
{
    auto name=hierarchy;
    if(name.startsWith("Standard/"))name=name.fromFirstOccurrenceOf("/",false,false);
    if(name.startsWith("10 Lite/"))name=name.fromFirstOccurrenceOf("/",false,false);
    const auto folder=name.upToFirstOccurrenceOf("/",false,false);
    if(folder=="01 Saxes and Woodwinds")return "Woodwinds";
    if(folder=="02 Trumpets"||folder=="03 Trombones"||folder=="04 Tuba")return "Brass";
    if(folder=="05 Guitars")return "Guitars & plucked";
    if(folder=="06 Keyboards and Vibes")return "Keyboards";
    if(folder=="07 Basses")return "Basses";
    if(folder=="08 Drums and Percussion")return "Percussion";
    if(folder=="09 Combinations")return "Combinations";
    return "Unclassified";
}
inline std::set<String> jabbReceiptHashes(const XmlElement& report)
{
    const auto* receipts=report.getChildByName("INDIVIDUAL_CONVERSION_RECEIPTS");
    require(receipts&&receipts->getNumChildElements()>0&&receipts->getNumChildElements()<=2500,
            "JABB6 requires the reviewed sibling conversion receipts.");
    std::set<String> hashes;
    for(auto* row:receipts->getChildIterator()){
        const auto hash=row->getStringAttribute("sha256");
        require(row->hasTagName("RECEIPT")&&sha(hash)&&hashes.insert(hash).second,"Invalid or duplicate JABB receipt fingerprint.");
    }
    return hashes;
}

// macOS may expose a real selected directory via an ancestor alias
// (e.g. /var versus /private/var). Rebase the approved relative report
// path onto its canonical directory; never follow a symlink inside it.
inline void canonicalReview(AssemblyInputs& in)
{
    const auto selected=in.review;
    const auto root=canonicalDirectory(selected);
    if(safeFile(selected,in.report)){
        const auto relative=recovery::localPath(in.report).lexically_relative(recovery::localPath(selected));
        in.report=child(root,relative);
    }
    require(safeFile(root,in.report),"Choose the report inside the review directory.");
    in.review=root;
}

// Use the same strict gate in preflight and assembly. Report each
// discrepancy so selecting an older review never produces a generic error.
inline void validateReviewHeader(const XmlElement& report,const Profile& profile,const File& file)
{
    StringArray differences;
    const auto expect=[&](const String& field,const String& expected,const String& actual){
        if(actual!=expected)differences.add(field+": expected "+expected+", found "+(actual.isEmpty()?String("(missing)"):actual));
    };
    expect("report type",profile.isHarps?"STUDIO_HARPS2_REPORT":profile.isWorld?"STUDIO_WORLD2_REPORT":profile.isComb?"STUDIO_COMB2_REPORT":profile.isJabb?"STUDIO_JABB2_REPORT":profile.isIo?"STUDIO_IO3_REPORT":profile.isGos?"STUDIO_GOS4_REPORT":profile.isGpo5?"STUDIO_NL74_REPORT":"STUDIO_NL4_REPORT",report.getTagName());
    for(const auto& [field,value]:std::initializer_list<std::pair<const char*,String>>{
        {"version","1"},{"translatorRevision",profile.isHarps?"HARPS2.1":profile.isWorld?"WORLD2.5":profile.isComb?"COMB2":profile.isJabb?"JABB5.1":profile.isIo?(report.getStringAttribute("translatorRevision")=="IO3.3"?"IO3.3":"IO4.1"):profile.isGos?"GOS4.6.4":profile.isGpo5?"NL7.4.8.1":"NL4.3"},
        {"scope",profile.isHarps?"HARPS2.1 full Standard bank review":profile.isWorld?"WORLD2.5 full Standard bank review":profile.isComb?"COMB2 full Standard bank review":profile.isJabb?"JABB5.1 full Standard bank review":profile.isIo?"IO3 full Standard bank review":profile.isGos?"GOS4.6 full Standard bank review":"Standard only"},{"state","review-complete"},{"bankCount",String(profile.banks)},
        {"programCount",String(profile.isWorld?worldReviewPrograms:profile.programs)},{"candidates",String(profile.programs)},
        {"blocked",profile.isWorld?"1":"0"},{"unprocessed","0"},{"verifiedRecordings",String(profile.isWorld?worldReviewRecordings:profile.recordings)}})
        expect(field,value,report.getStringAttribute(field));
    if(profile.isGpo5||profile.isGos||profile.isIo||profile.isComb||profile.isWorld||profile.isHarps||profile.isJabb)expect("reviewCandidatesApproved","1",report.getStringAttribute("reviewCandidatesApproved"));
    if(profile.isWorld){
        expect("sourceRecordings","5947",report.getStringAttribute("sourceRecordings"));
        expect("availableRecordings","5946",report.getStringAttribute("availableRecordings"));
        expect("knownMissingRecording",worldMissingSource,report.getStringAttribute("knownMissingRecording"));
        expect("knownMissingReason","Owner observed a four-byte source file; no replacement generated.",report.getStringAttribute("knownMissingReason"));
    }
    if(profile.isGos){
        expect("pilot","0",report.getStringAttribute("pilot"));
        expect("bankProgramCount",String(profile.programs),report.getStringAttribute("bankProgramCount"));
    }
    if(!differences.isEmpty()){
        const auto message=String("Selected report: ")+file.getFullPathName()
            +"\n\nA complete "+(profile.isHarps?String("HARPS2.1 Garritan Harps"):profile.isWorld?String("WORLD2.5 World Instruments (one documented blocked instrument)"):profile.isComb?String("COMB2 Concert and Marching Band 2"):profile.isJabb?String("JABB5.1 Jazz and Big Band 3"):profile.isIo?String("IO4.1 or IO3.3 Instant Orchestra"):profile.isGos?String("GOS4.6.4 GOS"):profile.isGpo5?String("NL7.4.8.1 GPO5"):String("NL4.3 GPO4"))
            +" Standard review report is required.\n"+differences.joinIntoString("\n")
            +"\n\nSelect the successful review's original Translation Report.xml, alongside its native presets.";
        throw std::runtime_error(message.toStdString());
    }
}
inline const Profile& reviewProfile(const XmlElement& report)
{
    if(report.hasTagName("STUDIO_HARPS2_REPORT"))return harps;
    if(report.hasTagName("STUDIO_WORLD2_REPORT"))return world;
    if(report.hasTagName("STUDIO_COMB2_REPORT"))return comb;
    if(report.hasTagName("STUDIO_JABB2_REPORT"))return jabb;
    if(report.hasTagName("STUDIO_IO3_REPORT"))return io;
    if(report.hasTagName("STUDIO_GOS4_REPORT"))return gos;
    if(report.hasTagName("STUDIO_NL74_REPORT"))return gpo5;
    if(report.hasTagName("STUDIO_NL4_REPORT"))return gpo4;
    throw std::runtime_error("Select the original GPO4, GPO5, GOS, Instant Orchestra, JABB, COMB, World or Harps Translation Report.xml, not a conversion receipt or library manifest.");
}
// Cheap, read-only preflight before asking for any other folders.
// Full checksums, media and preset validation remain in assemble().
inline Result preflightReport(const File& file,String& description,bool* isGos=nullptr)
{
    description={};
    try{
        AssemblyInputs in{file.getParentDirectory(),file,{},{},{}};
        canonicalReview(in);
        const auto report=readXml(in.report,32ll*1024*1024);
        const auto& profile=reviewProfile(*report);
        validateReviewHeader(*report,profile,in.report);
        const auto* rows=report->getChildByName("PROGRAMS");
        const auto* verified=report->getChildByName("VERIFIED_RECORDINGS");
        require(rows&&verified&&rows->getNumChildElements()==(profile.isWorld?worldReviewPrograms:profile.programs)
            &&verified->getNumChildElements()==(profile.isWorld?worldReviewRecordings:profile.recordings),"Report inventory is incomplete.");
        if(profile.isWorld){(void)worldReviewInventory(*report);(void)worldReceiptHashes(*report);}
        if(profile.isHarps){validateHarpsInventory(*report);(void)harpsReceiptHashes(*report);}
        for(auto* row:rows->getChildIterator()){
            if(profile.isWorld&&worldBlockedRow(*row))continue;
            const auto preset=row->getStringAttribute("preset");
            if(!(preset.isNotEmpty()&&File::createLegalFileName(preset)==preset
                &&preset.endsWith(".studiosampler")&&safeFile(in.review,in.review.getChildFile(preset))))
                throw std::runtime_error((String("Candidate preset missing or unsafe beside the report: ")+preset).toStdString());
        }
        if(profile.isIo)(void)ioReceiptHashes(*report);
        if(profile.isComb)(void)combReceiptHashes(*report);
        if(profile.isJabb)(void)jabbReceiptHashes(*report);
        if(isGos)*isGos=profile.isGos;
        description=String(profile.name)+" | "+report->getStringAttribute("translatorRevision")
            +" | "+String(profile.programs)+" / "+String(profile.isWorld?worldReviewPrograms:profile.programs)+" instruments | "
            +String(profile.recordings)+" recording paths"+(profile.isWorld?String(" | Tibetan Singing Bowls omitted (damaged original); 44 unreferenced verified recordings left in place."):String())+"\n"+in.report.getFullPathName();
        return Result::ok();
    }catch(const std::exception& e){return Result::fail(String::fromUTF8(e.what())+"\n\nSelected: "+file.getFullPathName());}
}

// Identify failures separately; do not confuse missing/oversized files
// with mismatched bytes. Verify all candidates before scanning WAVs.
inline void verifyCandidate(const File& root,const File& input,const String& name,
                            const String& hash,const std::atomic<bool>& cancel)
{
    const auto prefix=String("Candidate: ")+name+"\nFile: "+input.getFullPathName()+"\n";
    const auto reject=[&](const String& reason){throw std::runtime_error((prefix+reason).toStdString());};
    if(!safeFile(root,input))reject("Preset missing, inaccessible or unsafe.");
    const auto bytes=input.getSize();
    if(bytes<=0||bytes>sampler::maxPresetBytes)
        reject("Preset size outside supported range: "+String(bytes)+" bytes (maximum "+String(sampler::maxPresetBytes)+").");
    if(!sha(hash))reject("Invalid expected SHA-256 in translation report.");
    String actual;
    try{actual=recovery::checksum(input,cancel);}
    catch(const std::exception& e){reject(String("Could not read preset checksum: ")+String::fromUTF8(e.what()));}
    if(actual!=hash)reject("Preset checksum mismatch.\nExpected SHA-256: "+hash+"\nActual SHA-256: "+actual
        +"\nSize: "+String(bytes)+" bytes.\nOriginal review files must remain unchanged.");
}
// GOS references original WAV files. Its completed review is the receipt.
inline Recordings readGosRecordings(const XmlElement& verified)
{
    Recordings result;
    for(auto* row:verified.getChildIterator()){
        const auto source=row->getStringAttribute("source");
        Recording rec;
        rec.output=path(row->getStringAttribute("output").toStdString());
        rec.wavSha=row->getStringAttribute("sha256");
        rec.sourceSha=row->getStringAttribute("sourceSha256");
        const auto bits=row->getIntAttribute("bits"),channels=row->getIntAttribute("channels"),rate=row->getIntAttribute("rate");
        const auto frames=row->getStringAttribute("frames").getLargeIntValue();
        const auto floating=row->getStringAttribute("floatingPoint");
        require(row->hasTagName("WAV")&&safeRelative(rec.output)&&key(rec.output.extension())==".wav"
            &&source==key(rec.output)&&sha(rec.wavSha)&&rec.sourceSha==rec.wavSha
            &&(floating=="0"||floating=="1")&&(floating=="1"?bits==32:(bits==16||bits==24))
            &&channels>=1&&channels<=2&&rate>=8000&&rate<=384000
            &&frames>0&&frames<=std::numeric_limits<int>::max()-2,"Invalid original GOS recording receipt.");
        rec.pcm.bits=unsigned(bits);rec.pcm.channels=unsigned(channels);rec.pcm.rate=unsigned(rate);
        rec.pcm.frames=std::uint64_t(frames);rec.pcm.floatingPoint=floating=="1";
        require(result.emplace(source,std::move(rec)).second,"Duplicate GOS recording path.");
    }
    return result;
}
inline String recordingKey(bool separate,const String& source,const String& hash)
{
    // Include the source path AND content hash: distinct authored recordings
    // stay separate, while a changed recording cannot silently relink an old project.
    return separate?recovery::digest(source+"\n"+hash):hash;
}
inline Verified verifyGosRecording(const File& root,const Recording& rec,const std::atomic<bool>& cancel)
{
    const auto file=child(root,rec.output);
    require(safeFile(root,file),"Missing or unsafe original GOS WAV path.");
    const auto bytes=file.getSize();const auto time=file.getLastModificationTime();
    std::ifstream stream(recovery::localPath(file),std::ios::binary);
    const auto pcm=recovery::inspect(stream,std::uint64_t(bytes),{},recovery::WavePolicy::gosNative);
    require(pcm.bits==rec.pcm.bits&&pcm.channels==rec.pcm.channels&&pcm.rate==rec.pcm.rate
        &&pcm.frames==rec.pcm.frames&&pcm.floatingPoint==rec.pcm.floatingPoint,"GOS WAV format differs from review.");
    require(recovery::checksum(file,cancel)==rec.wavSha,"Original GOS WAV SHA-256 mismatch.");
    require(file.getSize()==bytes&&file.getLastModificationTime()==time,"GOS WAV changed during verification.");
    return {file,bytes,time};
}

inline Result assemble(AssemblyInputs in, const Profile& profile, std::atomic<bool>& cancel,
                       std::atomic<int>& progress, AssemblyResult& summary)
{
    File staging;
    const auto started = Time::getMillisecondCounterHiRes();
    try
    {
        summary={};
        const auto checkCancel = [&] { require(!cancel.load(), "Library assembly cancelled."); };
        checkCancel();
        canonicalReview(in);
        in.wavs = canonicalDirectory(in.wavs);
        in.destination = canonicalDirectory(in.destination);
        require(recovery::separateDestination(in.review, in.destination)
                && recovery::separateDestination(in.wavs, in.destination), "Choose a separate library destination.");
        const auto target = in.destination.getChildFile(profile.name);
        require(!target.exists() && !target.isSymbolicLink(), "A library already exists at this destination.");
        require(safeFile(in.review, in.report), "Choose the report inside the review directory.");
        const auto report = readXml(in.report, 32ll * 1024 * 1024);
        validateReviewHeader(*report,profile,in.report);
        const auto conversionHash = report->getStringAttribute("conversionReportSha256");
        const auto* rows = report->getChildByName("PROGRAMS");
        const auto* verified = report->getChildByName("VERIFIED_RECORDINGS");
        require(rows && verified && rows->getNumChildElements() == (profile.isWorld?worldReviewPrograms:profile.programs)
                && verified->getNumChildElements() == (profile.isWorld?worldReviewRecordings:profile.recordings), "Incomplete program or recording inventory.");
        Recordings conversion;
        const bool separate=profile.isGos||profile.isIo||profile.isComb||profile.isWorld||profile.isHarps||profile.isJabb;
        const auto worldReferenced=profile.isWorld?worldReviewInventory(*report):std::set<String>{};
        if(profile.isHarps){
            validateHarpsInventory(*report);
            require(sha(conversionHash)&&recovery::checksum(in.conversion,cancel)==conversionHash,
                "Harps main conversion JSON differs from HARPS2.1 review.");
            StringArray actual;
            conversion=readHarpsReport(in.conversion,conversionDocument(in.conversion),cancel,actual);
            std::set<String> actualHashes;
            for(const auto& hash:actual)actualHashes.insert(hash);
            require(actualHashes==harpsReceiptHashes(*report),"Harps conversion and verification receipts differ from HARPS2.1 review.");
            require(recovery::checksum(in.conversion,cancel)==conversionHash,"Harps main conversion JSON changed during read.");
        }
        else if(profile.isWorld){
            require(sha(conversionHash)&&recovery::checksum(in.conversion,cancel)==conversionHash,
                "World main conversion JSON differs from WORLD2.5 review.");
            StringArray actual;
            conversion=readWorldReport(in.conversion,conversionDocument(in.conversion),cancel,actual);
            std::set<String> actualHashes;
            for(const auto& hash:actual)actualHashes.insert(hash);
            require(actualHashes==worldReceiptHashes(*report),"World conversion and verification receipts differ from WORLD2.5 review.");
            require(recovery::checksum(in.conversion,cancel)==conversionHash,"World main conversion JSON changed during read.");
        }
        else if(profile.isComb){
            require(sha(conversionHash)&&recovery::checksum(in.conversion,cancel)==conversionHash,
                "COMB main conversion JSON differs from COMB2 review.");
            StringArray actual;
            conversion=readCombReport(in.conversion,conversionDocument(in.conversion),cancel,actual);
            std::set<String> actualHashes;
            for(const auto& hash:actual)actualHashes.insert(hash);
            require(actualHashes==combReceiptHashes(*report),"COMB conversion and verification receipts differ from COMB2 review.");
            require(recovery::checksum(in.conversion,cancel)==conversionHash,"COMB main conversion JSON changed during read.");
        }
        else if(profile.isJabb){
            require(sha(conversionHash)&&recovery::checksum(in.conversion,cancel)==conversionHash,
                "JABB main conversion JSON differs from JABB5.1 review.");
            StringArray actual;
            conversion=readJabbReport(in.conversion,conversionDocument(in.conversion),cancel,actual);
            std::set<String> actualHashes;
            for(const auto& hash:actual)actualHashes.insert(hash);
            require(actualHashes==jabbReceiptHashes(*report),"JABB sibling conversion receipts differ from JABB5.1 review.");
            require(recovery::checksum(in.conversion,cancel)==conversionHash,"JABB main conversion JSON changed during read.");
        }
        else if(profile.isIo){
            require(sha(conversionHash)&&recovery::checksum(in.conversion,cancel)==conversionHash,
                "IO main conversion JSON differs from IO3.3 review.");
            StringArray actual;
            conversion=readIoReport(in.conversion,conversionDocument(in.conversion),cancel,actual);
            std::set<String> actualHashes;
            for(const auto& hash:actual)actualHashes.insert(hash);
            require(actualHashes==ioReceiptHashes(*report),"IO individual conversion receipts differ from IO3.3 review.");
            require(recovery::checksum(in.conversion,cancel)==conversionHash,"IO main conversion JSON changed during read.");
        }
        else if(profile.isGos)conversion=readGosRecordings(*verified);
        else {
            bool conversionIsGpo5=false;
            conversion=readReport(in.conversion,&conversionIsGpo5);
            require(conversionIsGpo5==profile.isGpo5,"Conversion receipt belongs to a different library profile.");
            require(sha(conversionHash)&&recovery::checksum(in.conversion,cancel)==conversionHash,
                "Conversion JSON checksum differs from the review report.");
        }
        // Do not spend time hashing thousands of WAVs when a review
        // preset already fails integrity. Keep the later recheck too.
        for(auto* row:rows->getChildIterator()){
            checkCancel();
            if(profile.isWorld&&worldBlockedRow(*row))continue;
            const auto preset=row->getStringAttribute("preset");
            require(preset==recovery::digest(row->getStringAttribute("id")).substring(0,16)+".studiosampler",
                    "Invalid candidate preset filename in report.");
            verifyCandidate(in.review,in.review.getChildFile(preset),row->getStringAttribute("name"),
                row->getStringAttribute("presetSha256"),cancel);
        }
        const auto originalWavs = path(report->getStringAttribute("wavRoot").toStdString());
        require(originalWavs.is_absolute(), "Missing original WAV root in report.");

        XmlElement manifest("STUDIO_NATIVE_LIBRARY");
        manifest.setAttribute("version", 1);
        manifest.setAttribute("id", profile.id);
        manifest.setAttribute("name", profile.name);
        manifest.setAttribute("musicalReview", "pending");
        manifest.setAttribute("translatorRevision",report->getStringAttribute("translatorRevision"));
        if(profile.isGos)manifest.setAttribute("sampleStorage","per-source");
        else manifest.setAttribute("conversionReportSha256", conversionHash);
        if(profile.isIo||profile.isComb||profile.isWorld||profile.isHarps||profile.isJabb){
            manifest.setAttribute("sampleStorage","per-source-converted");
            manifest.addChildElement(new XmlElement(*report->getChildByName("INDIVIDUAL_CONVERSION_RECEIPTS")));
        }
        if(profile.isWorld){
            manifest.setAttribute("reviewProgramCount",worldReviewPrograms);
            manifest.setAttribute("reviewVerifiedRecordings",worldReviewRecordings);
            manifest.setAttribute("excludedProgram",worldBlockedName);
            manifest.setAttribute("knownMissingRecording",worldMissingSource);
            manifest.setAttribute("unreferencedVerifiedRecordings",worldReviewRecordings-world.recordings);
        }
        manifest.setAttribute("translationReportSha256", recovery::checksum(in.report, cancel));
        auto* media = manifest.createNewChildElement("RECORDINGS");
        auto* instruments = manifest.createNewChildElement("INSTRUMENTS");

        std::map<String, File> unique;
        std::map<String, String> contentHashes;
        std::map<String, String> outputs;
        std::set<String> sourcePaths, reviewedPaths;
        for (auto* row : verified->getChildIterator())
        {
            checkCancel();
            const auto source = row->getStringAttribute("source");
            const auto found = conversion.find(source);
            require(row->hasTagName("WAV") && found != conversion.end()
                    && reviewedPaths.insert(source).second, "Invalid or duplicate verified recording.");
            const auto& rec = found->second;
            require((profile.isGos?key(path(row->getStringAttribute("output").toStdString())):row->getStringAttribute("output")) == key(rec.output)
                    && row->getStringAttribute("sha256") == rec.wavSha
                    && row->getStringAttribute("sourceSha256") == rec.sourceSha,
                    "Recording provenance differs from the conversion JSON.");
            const auto wav = profile.isGos?verifyGosRecording(in.wavs,rec,cancel):verifyRecording(in.wavs, rec, cancel);
            // Keep the 44 verified-but-unreferenced files untouched in the converted source folder.
            // They do not belong to any of the 299 accepted instruments.
            if(profile.isWorld&&!worldReferenced.count(source)){++progress;continue;}
            sourcePaths.insert(source);
            require(outputs.emplace(key(rec.output), source).second,"Duplicate recording output path.");
            summary.before += wav.bytes;
            const auto storageKey=recordingKey(separate,source,rec.wavSha);
            if (unique.emplace(storageKey, wav.file).second) summary.after += wav.bytes;
            contentHashes.emplace(storageKey,rec.wavSha);
            auto* entry = media->createNewChildElement("RECORDING");
            entry->setAttribute("source", source);
            entry->setAttribute("output", key(rec.output));
            entry->setAttribute("sourceSha256", rec.sourceSha);
            entry->setAttribute("sha256", rec.wavSha);
            if(separate){
                entry->setAttribute("storageKey",storageKey);
                entry->setAttribute("floatingPoint",rec.pcm.floatingPoint);
            }
            entry->setAttribute("bits", int(rec.pcm.bits));
            entry->setAttribute("channels", int(rec.pcm.channels));
            entry->setAttribute("rate", int(rec.pcm.rate));
            entry->setAttribute("frames", String(int64(rec.pcm.frames)));
            ++progress;
        }
        summary.recordings = static_cast<int>(unique.size());
        if(separate)require(summary.recordings==profile.recordings&&summary.before==summary.after,"Per-source recording separation failed.");
        if(String(profile.id)==gpo5.id)
            require(summary.recordings==gpo5UniqueRecordings,"GPO5 unique WAV inventory differs from accepted review.");

        struct Preset { File input; String hash, path; };
        std::vector<Preset> presets;
        std::set<String> ids, banks, names, usedRecordings;
        int regions = 0;
        int64 presetBytes = 0;
        for (auto* row : rows->getChildIterator())
        {
            checkCancel();
            if(profile.isWorld&&worldBlockedRow(*row))continue;
            const auto id = row->getStringAttribute("id");
            const auto name = row->getStringAttribute("name");
            const auto hash = row->getStringAttribute("presetSha256");
            const auto preset = row->getStringAttribute("preset");
            const auto bank = id.upToLastOccurrenceOf(":", false, false);
            const auto sourceDefinition = row->getStringAttribute("resolvedDefinition");
            require(row->hasTagName("PROGRAM") && id.startsWith(profile.isWorld?"Banks/01 Standard/":(profile.isComb||profile.isJabb)?"Banks/1Standard/":"Banks/Standard/")
                    && bank.endsWith(".bank.xml") && safeRelative(path(bank.toStdString()))
                    && ((profile.isGos||profile.isIo||profile.isComb||profile.isWorld||profile.isHarps||profile.isJabb)?(id==bank+":"+name&&safeRelative(path(name.toStdString()))):name.startsWith("Standard/")) && ids.insert(id).second
                    && safeRelative(path(sourceDefinition.toStdString()))
                    && sha(row->getStringAttribute("bankSha256")) && sha(row->getStringAttribute("definitionSha256"))
                    && row->getStringAttribute("status") == "review-candidate"
                    && preset == recovery::digest(id).substring(0, 16) + ".studiosampler" && sha(hash),
                    "Invalid or duplicate Standard program identity.");
            if(String(profile.id)==gpo5.id)
                require(bank=="Banks/Standard/Personal Orchestra 5.bank.xml"&&row->getStringAttribute("bankSha256")==gpo5BankHash,
                        "GPO5 Standard bank identity differs from accepted review.");
            if(String(profile.id)==gos.id)
                require(bank=="Banks/Standard/GOS.bank.xml"&&row->getStringAttribute("bankSha256")==gosBankHash,
                        "GOS Standard bank identity differs from accepted review.");
            if(profile.isIo)
                require(bank==ioBank&&row->getStringAttribute("bankSha256")==ioBankHash&&ioFamily(name)!="Unclassified",
                        "Instant Orchestra Standard bank identity or hierarchy differs from accepted review.");
            if(profile.isComb)
                require(bank==combBank&&row->getStringAttribute("bankSha256")==combBankHash
                    &&name.startsWith("Standard/")&&combFamily(name)!="Unclassified",
                    "COMB Standard bank identity or hierarchy differs from accepted review.");
            if(profile.isHarps)
                require(harpsIdentity(id,name,row->getStringAttribute("bankSha256")),
                        "Harps bank identity differs from accepted review.");
            if(profile.isWorld)
                require(worldIdentity(id,name,row->getStringAttribute("bankSha256"))&&name!=worldBlockedName,
                    "World Standard bank identity or hierarchy differs from accepted review.");
            if(profile.isJabb)
                require(bank==jabbBank&&row->getStringAttribute("bankSha256")==jabbBankHash
                    &&name.startsWith("Standard/")&&jabbFamily(name)!="Unclassified",
                    "JABB Standard bank identity or hierarchy differs from accepted review.");
            const auto input = in.review.getChildFile(preset);
            verifyCandidate(in.review,input,name,hash,cancel);
            auto xml = readPresetXml(input);
            require(xml->hasTagName("STUDIO_SAMPLER") && xml->getStringAttribute("sourceInstrument") == id,
                    "Candidate preset identity differs from report.");
            const auto detail = row->getChildByName("COMPATIBILITY");
            const auto deps = row->getChildByName("DEPENDENCIES");
            const auto refs = row->getChildByName("RECORDINGS");
            require(detail && detail->getAllSubText().contains("0 unavailable | 0 omitted") && deps && refs,
                    "Program has incomplete validation or provenance.");
            std::set<String> dependencies, expected, actual;
            for (auto* dep : deps->getChildIterator())
            {
                const auto pathText = dep->getStringAttribute("path");
                const auto digest = dep->getStringAttribute("sha256");
                require(dep->hasTagName("FILE") && safeRelative(path(pathText.toStdString()))
                        && sha(digest) && dependencies.insert(pathText).second
                        && (pathText != sourceDefinition || digest == row->getStringAttribute("definitionSha256")),
                        "Invalid definition dependency.");
            }
            require(dependencies.count(sourceDefinition) != 0, "Missing source definition dependency.");
            for (auto* ref : refs->getChildIterator())
                require(ref->hasTagName("REF") && expected.insert(ref->getStringAttribute("source")).second,
                        "Invalid or duplicate program recording reference.");

            int count = 0;
            for (auto* zone : xml->getChildIterator())
            {
                if (!zone->hasTagName("ZONE")) continue;
                ++count;
                const auto file = path(zone->getStringAttribute("file").toStdString());
                const auto rel = file.lexically_relative(originalWavs);
                require(file.is_absolute() && safeRelative(rel) && !zone->hasAttribute("relative")
                        && !zone->hasAttribute("sfOffset"), "Candidate refers outside the original WAV inventory.");
                const auto found = outputs.find(key(rel));
                require(found != outputs.end(), "Unresolved preset recording.");
                actual.insert(found->second);
            }
            require(count > 0 && count == row->getIntAttribute("regions")
                    && int(expected.size()) == row->getIntAttribute("recordings") && actual == expected,
                    "Candidate region or recording inventory differs from report.");
            regions += count;
            usedRecordings.insert(actual.begin(), actual.end());
            banks.insert(bank);
            const auto stem = File::createLegalFileName(name.fromLastOccurrenceOf("/", false, false)).trim().substring(0, 110);
            require(stem.isNotEmpty(), "Program has no usable display name.");
            auto relative = stem + ".studiosampler";
            for (int suffix = 2; !names.insert(relative.toLowerCase()).second; ++suffix)
                relative = stem + " (" + String(suffix) + ").studiosampler";
            presets.push_back({input, hash, relative});
            presetBytes += input.getSize();
            auto* entry = instruments->createNewChildElement("INSTRUMENT");
            entry->setAttribute("id", String(profile.id) + ":" + id);
            entry->setAttribute("sourceId", id);
            entry->setAttribute("name", name.fromLastOccurrenceOf("/", false, false));
            entry->setAttribute("hierarchy", (profile.isGos||profile.isIo||profile.isWorld||profile.isHarps)?name:name.fromFirstOccurrenceOf("/", false, false));
            entry->setAttribute("family", profile.isHarps?String("Harps"):profile.isWorld?worldFamily(name):profile.isComb?combFamily(name):profile.isJabb?jabbFamily(name):profile.isIo?ioFamily(name):profile.isGos?String("Garritan Orchestral Strings"):profile.isGpo5?gpo5Family(name,row->getStringAttribute("category")):familyFor(name,row->getStringAttribute("category")));
            entry->setAttribute("path", relative);
            entry->setAttribute("regions", count);
            entry->setAttribute("reviewPresetSha256", hash);
            entry->setAttribute("bankSha256", row->getStringAttribute("bankSha256"));
            if (row->hasAttribute("sourceRepair")) entry->setAttribute("sourceRepair", row->getStringAttribute("sourceRepair"));
            entry->addChildElement(new XmlElement(*deps));
            entry->addChildElement(new XmlElement(*refs));
            entry->addChildElement(new XmlElement(*detail));
            ++progress;
        }
        require(int(presets.size())==profile.programs&&regions == profile.regions && int(banks.size()) == profile.banks && usedRecordings == sourcePaths,
                "Library totals differ from the accepted Standard inventory.");
        require(in.destination.getBytesFreeOnVolume() >= summary.after + 2 * presetBytes + 16ll * 1024 * 1024,
                "Insufficient free space for the staged library.");
        checkCancel();
        const auto scratch = in.destination.getChildFile(".studio-assembly-" + Uuid().toString());
        require(fs::create_directory(recovery::localPath(scratch)), "Could not create staging directory.");
        staging = scratch;
        const auto samples = staging.getChildFile("Samples");
        require(samples.createDirectory().wasOk(), "Could not create recording pool.");
        for (const auto& [hash, source] : unique)
        {
            checkCancel();
            const auto copy = samples.getChildFile(hash + ".wav");
            require(source.copyFileTo(copy) && recovery::checksum(copy, cancel) == contentHashes.at(hash),
                    "Recording copy failed or changed during assembly.");
            ++progress;
        }
        int index = 0;
        for (auto* entry : instruments->getChildIterator())
        {
            checkCancel();
            const auto& preset = presets[static_cast<std::size_t>(index++)];
            verifyCandidate(in.review,preset.input,entry->getStringAttribute("name"),preset.hash,cancel);
            auto xml = readPresetXml(preset.input);
            xml->setAttribute("sourceLibrary", profile.id);
            xml->setAttribute("preset", staging.getChildFile(preset.path).getFileNameWithoutExtension());
            std::vector<File> sampleFiles;
            for (auto* zone : xml->getChildIterator())
            {
                if (!zone->hasTagName("ZONE")) continue;
                const auto absolute = path(zone->getStringAttribute("file").toStdString());
                const auto source=outputs.at(key(absolute.lexically_relative(originalWavs)));
                const auto hash=recordingKey(separate,source,conversion.at(source).wavSha);
                const auto relative = "Samples/" + hash + ".wav";
                zone->removeAttribute("file");
                zone->setAttribute("relative", relative);
                sampleFiles.push_back(staging.getChildFile(relative));
            }
            const auto out = staging.getChildFile(preset.path);
            require(xml->writeTo(out), "Could not write portable preset.");
            const auto reopened = readPresetXml(out);
            require(xml->isEquivalentTo(reopened.get(), false), "Preset programming changed on write.");
            sampler::Instrument instrument;
            require(sampler::Plugin::preparePreset(out, {}, instrument, &cancel).wasOk()
                    && instrument.zones.size() == sampleFiles.size(), "Could not reopen assembled preset.");
            for (std::size_t i = 0; i < sampleFiles.size(); ++i)
                require(instrument.zones[i].file == sampleFiles[i] && instrument.zones[i].problem.isEmpty()
                        && bool(instrument.zones[i].mapping.sample), "Assembled preset has an unavailable recording.");
            entry->setAttribute("sha256", recovery::checksum(out, cancel));
            summary.packageBytes += out.getSize();
            ++progress;
        }
        manifest.setAttribute("programs", profile.programs);
        manifest.setAttribute("regions", regions);
        manifest.setAttribute("sourceRecordings", profile.recordings);
        manifest.setAttribute("uniqueRecordings", summary.recordings);
        manifest.setAttribute("originalBytes", String(summary.before));
        manifest.setAttribute("poolBytes", String(summary.after));
        manifest.setAttribute("assemblySeconds", (Time::getMillisecondCounterHiRes()-started)*.001);
        manifest.setAttribute("presetBytes", String(summary.packageBytes));
        const auto manifestFile = staging.getChildFile("Library.xml");
        require(manifest.writeTo(manifestFile), "Could not write library manifest.");
        summary.packageBytes += summary.after + manifestFile.getSize();
        checkCancel();
        require(!target.exists() && !target.isSymbolicLink(), "Destination is already occupied.");
        fs::rename(recovery::localPath(staging), recovery::localPath(target));
        summary.root = target;
        summary.programs=profile.programs;summary.regions=regions;summary.sourceRecordings=profile.recordings;
        return Result::ok();
    }
    catch (const std::exception& e)
    {
        auto message = String::fromUTF8(e.what());
        if (staging != File() && !staging.deleteRecursively()) message += "\nRemove abandoned staging folder: " + staging.getFullPathName();
        return Result::fail(message);
    }
}

// Determine the profile from the actual selected report, never its folder name.
inline Result assembleSelected(AssemblyInputs in,std::atomic<bool>& cancel,std::atomic<int>& progress,AssemblyResult& summary)
{
    try{
        canonicalReview(in);
        auto report=readXml(in.report,32ll*1024*1024);
        return assemble(in,reviewProfile(*report),cancel,progress,summary);
    }catch(const std::exception& e){return Result::fail(String::fromUTF8(e.what()));}
}

// Registration and rescan verify the complete package before publishing catalog entries.
inline std::unique_ptr<XmlElement> verify(const File& root, const std::atomic<bool>& cancel,
                                         std::atomic<int>& progress)
{
    const auto canonical = canonicalDirectory(root);
    const auto file = canonical.getChildFile("Library.xml");
    require(safeFile(canonical, file), "Missing or unsafe native library manifest.");
    auto manifest = readXml(file, 64ll * 1024 * 1024);
    const auto id = manifest->getStringAttribute("id");
    require(manifest->hasTagName("STUDIO_NATIVE_LIBRARY") && manifest->getIntAttribute("version") == 1
            && id.isNotEmpty() && id.length() < 128 && manifest->getStringAttribute("musicalReview") == "pending",
            "Invalid native library manifest.");
    const auto* media = manifest->getChildByName("RECORDINGS");
    const auto* programs = manifest->getChildByName("INSTRUMENTS");
    require(media && programs && media->getNumChildElements() > 0 && media->getNumChildElements() <= 20000
            && programs->getNumChildElements() > 0 && programs->getNumChildElements() <= 4096
            && media->getNumChildElements() == manifest->getIntAttribute("sourceRecordings")
            && programs->getNumChildElements() == manifest->getIntAttribute("programs"),
            "Incomplete native library manifest.");
    if (id == gpo4.id)
        require(media->getNumChildElements() == gpo4.recordings && programs->getNumChildElements() == gpo4.programs
                && manifest->getIntAttribute("regions") == gpo4.regions,
                "GPO4 package is missing part of its accepted Standard inventory.");
    if(id==gpo5.id)
        require(media->getNumChildElements()==gpo5.recordings&&programs->getNumChildElements()==gpo5.programs
            &&manifest->getIntAttribute("regions")==gpo5.regions
            &&manifest->getIntAttribute("uniqueRecordings")==gpo5UniqueRecordings
            &&manifest->getStringAttribute("translatorRevision")=="NL7.4.8.1",
            "GPO5 package is missing part of its accepted Standard inventory.");
    const auto storage=manifest->getStringAttribute("sampleStorage");
    const bool originalMedia=storage=="per-source";
    const bool convertedSeparate=storage=="per-source-converted";
    const bool separate=originalMedia||convertedSeparate;
    require(storage.isEmpty()||separate,"Unknown library recording storage policy.");
    if(id==harps.id){
        require(convertedSeparate&&media->getNumChildElements()==harps.recordings&&programs->getNumChildElements()==harps.programs
            &&manifest->getIntAttribute("regions")==harps.regions&&manifest->getIntAttribute("uniqueRecordings")==harps.recordings
            &&manifest->getStringAttribute("translatorRevision")=="HARPS2.1"
            &&sha(manifest->getStringAttribute("conversionReportSha256"))&&sha(manifest->getStringAttribute("translationReportSha256")),
            "Harps package is missing part of its accepted Standard inventory.");
        (void)harpsReceiptHashes(*manifest);
    }
    if(id==world.id){
        require(convertedSeparate&&media->getNumChildElements()==world.recordings&&programs->getNumChildElements()==world.programs
            &&manifest->getIntAttribute("regions")==world.regions&&manifest->getIntAttribute("uniqueRecordings")==world.recordings
            &&manifest->getStringAttribute("translatorRevision")=="WORLD2.5"
            &&manifest->getIntAttribute("reviewProgramCount")==worldReviewPrograms
            &&manifest->getIntAttribute("reviewVerifiedRecordings")==worldReviewRecordings
            &&manifest->getStringAttribute("excludedProgram")==worldBlockedName
            &&manifest->getStringAttribute("knownMissingRecording")==worldMissingSource
            &&manifest->getIntAttribute("unreferencedVerifiedRecordings")==worldReviewRecordings-world.recordings
            &&sha(manifest->getStringAttribute("conversionReportSha256"))&&sha(manifest->getStringAttribute("translationReportSha256")),
            "World package is missing part of its accepted Standard inventory.");
        (void)worldReceiptHashes(*manifest);
    }
    if(id==comb.id){
        require(convertedSeparate&&media->getNumChildElements()==comb.recordings&&programs->getNumChildElements()==comb.programs
            &&manifest->getIntAttribute("regions")==comb.regions
            &&manifest->getIntAttribute("uniqueRecordings")==comb.recordings
            &&manifest->getStringAttribute("translatorRevision")=="COMB2"
            &&sha(manifest->getStringAttribute("conversionReportSha256"))
            &&sha(manifest->getStringAttribute("translationReportSha256")),
            "COMB package is missing part of its accepted Standard inventory.");
        (void)combReceiptHashes(*manifest);
    }
    if(id==jabb.id){
        require(convertedSeparate&&media->getNumChildElements()==jabb.recordings&&programs->getNumChildElements()==jabb.programs
            &&manifest->getIntAttribute("regions")==jabb.regions
            &&manifest->getIntAttribute("uniqueRecordings")==jabb.recordings
            &&manifest->getStringAttribute("translatorRevision")=="JABB5.1"
            &&sha(manifest->getStringAttribute("conversionReportSha256"))
            &&sha(manifest->getStringAttribute("translationReportSha256")),
            "JABB package is missing part of its accepted Standard inventory.");
        (void)jabbReceiptHashes(*manifest);
    }
    if(id==io.id){
        require(convertedSeparate&&media->getNumChildElements()==io.recordings&&programs->getNumChildElements()==io.programs
            &&manifest->getIntAttribute("regions")==io.regions
            &&manifest->getIntAttribute("uniqueRecordings")==io.recordings
            &&(manifest->getStringAttribute("translatorRevision")=="IO3.3"||manifest->getStringAttribute("translatorRevision")=="IO4.1")
            &&sha(manifest->getStringAttribute("conversionReportSha256"))
            &&sha(manifest->getStringAttribute("translationReportSha256")),
            "Instant Orchestra package is missing part of its accepted Standard inventory.");
        (void)ioReceiptHashes(*manifest);
    }
    if(id==gos.id)
        require(originalMedia&&media->getNumChildElements()==gos.recordings&&programs->getNumChildElements()==gos.programs
            &&manifest->getIntAttribute("regions")==gos.regions
            &&manifest->getIntAttribute("uniqueRecordings")==gos.recordings
            &&manifest->getStringAttribute("translatorRevision")=="GOS4.6.4",
            "GOS package is missing part of its accepted Standard inventory.");
    if(id==gpo4.id||id==gpo5.id)require(!separate,"Invalid GPO sample storage policy.");
    std::map<String, String> recordings;
    std::set<String> hashes, paths, ids, used;
    int64 bytes = 0;
    int harp24=0,harp16=0;
    for (auto* row : media->getChildIterator())
    {
        require(!cancel.load(), "Library verification cancelled.");
        const auto hash = row->getStringAttribute("sha256");
        const auto source = row->getStringAttribute("source");
        const auto storageKey=recordingKey(separate,source,hash);
        if(separate)require(row->getStringAttribute("storageKey")==storageKey&&(!originalMedia||row->getStringAttribute("sourceSha256")==hash),
            "Invalid per-source recording identity.");
        require(row->hasTagName("RECORDING") && sha(hash) && sha(row->getStringAttribute("sourceSha256"))
                && safeRelative(path(source.toStdString())) && (id!=world.id||!source.equalsIgnoreCase(worldMissingSource)) && recordings.emplace(source, storageKey).second,
                "Invalid library recording identity.");
        const auto sample = canonical.getChildFile("Samples/" + storageKey + ".wav");
        require(safeFile(canonical, sample), "A shared library recording is missing.");
        const auto size = sample.getSize();
        std::ifstream stream(recovery::localPath(sample), std::ios::binary);
        const auto pcm = recovery::inspect(stream, std::uint64_t(size),{},originalMedia?recovery::WavePolicy::gosNative:recovery::WavePolicy::legacyInteger);
        require(int(pcm.bits) == row->getIntAttribute("bits") && int(pcm.channels) == row->getIntAttribute("channels")
                && int(pcm.rate) == row->getIntAttribute("rate")
                && int64(pcm.frames) == row->getStringAttribute("frames").getLargeIntValue(), "Shared recording format changed.");
        if(id==harps.id){
            require(harpsRecordingLayout(source,int(pcm.bits),int(pcm.channels),int(pcm.rate),pcm.floatingPoint),
                "Harps recording stereo layout differs from reviewed family.");
            if(pcm.bits==24)++harp24;else ++harp16;
        }
        if(id==comb.id||id==world.id)require(pcm.bits==16&&pcm.rate==44100&&!pcm.floatingPoint
            &&((source.endsWith("0001102c.audio")&&pcm.channels==1)||(source.endsWith("0002102c.audio")&&pcm.channels==2)),
            "Converted recording layout differs from the reviewed family.");
        if(id==jabb.id)require(pcm.bits==16&&pcm.rate==44100&&!pcm.floatingPoint
            &&((source.endsWith("0001102c.audio")&&pcm.channels==1)||(source.endsWith("0002102c.audio")&&pcm.channels==2)),
            "JABB recording layout differs from the reviewed family.");
        if(separate)require(row->getStringAttribute("floatingPoint")==String(int(pcm.floatingPoint)),"Per-source WAV encoding changed.");
        if (hashes.insert(storageKey).second)
        {
            require(recovery::checksum(sample, cancel) == hash, "A shared library recording has changed.");
            bytes += size;
        }
        ++progress;
    }
    if(id==harps.id)require(harp24==harps24bitCount&&harp16==harps16bitCount,"Harps recording depth inventory differs.");
    int regions = 0;
    for (auto* row : programs->getChildIterator())
    {
        require(!cancel.load(), "Library verification cancelled.");
        const auto rel = row->getStringAttribute("path");
        const auto sourceId = row->getStringAttribute("sourceId");
        const auto identity = row->getStringAttribute("id");
        require(row->hasTagName("INSTRUMENT") && sourceId.isNotEmpty() && identity == id + ":" + sourceId
                && ids.insert(identity).second && safeRelative(path(rel.toStdString()))
                && !rel.containsAnyOf("/\\") && paths.insert(rel.toLowerCase()).second,
                "Invalid library instrument identity or path.");
        if(id==gos.id)require(sourceId=="Banks/Standard/GOS.bank.xml:"+row->getStringAttribute("hierarchy")
            &&row->getStringAttribute("bankSha256")==gosBankHash,"GOS bank identity mismatch.");
        if(id==io.id)require(sourceId==String(ioBank)+":"+row->getStringAttribute("hierarchy")
            &&row->getStringAttribute("bankSha256")==ioBankHash
            &&ioFamily(row->getStringAttribute("hierarchy"))==row->getStringAttribute("family")
            &&row->getStringAttribute("family")!="Unclassified","Instant Orchestra bank identity or hierarchy mismatch.");
        if(id==harps.id)require(harpsIdentity(sourceId,row->getStringAttribute("hierarchy"),row->getStringAttribute("bankSha256"))
            &&row->getStringAttribute("family")=="Harps"
            &&row->getStringAttribute("name")==row->getStringAttribute("hierarchy").fromLastOccurrenceOf("/",false,false),
            "Harps bank identity or hierarchy mismatch.");
        if(id==world.id)require(worldIdentity(sourceId,row->getStringAttribute("hierarchy"),row->getStringAttribute("bankSha256"))
            &&row->getStringAttribute("hierarchy")!=worldBlockedName
            &&worldFamily(row->getStringAttribute("hierarchy"))==row->getStringAttribute("family"),"World bank identity or hierarchy mismatch.");
        if(id==comb.id)require(sourceId==String(combBank)+":Standard/"+row->getStringAttribute("hierarchy")
            &&safeRelative(path(row->getStringAttribute("hierarchy").toStdString()))
            &&row->getStringAttribute("bankSha256")==combBankHash
            &&combFamily(row->getStringAttribute("hierarchy"))==row->getStringAttribute("family")
            &&row->getStringAttribute("family")!="Unclassified","COMB bank identity or hierarchy mismatch.");
        if(id==jabb.id)require(sourceId==String(jabbBank)+":Standard/"+row->getStringAttribute("hierarchy")
            &&safeRelative(path(row->getStringAttribute("hierarchy").toStdString()))
            &&row->getStringAttribute("bankSha256")==jabbBankHash
            &&jabbFamily(row->getStringAttribute("hierarchy"))==row->getStringAttribute("family")
            &&row->getStringAttribute("family")!="Unclassified","JABB bank identity or hierarchy mismatch.");
        const auto preset = canonical.getChildFile(rel);
        require(preset.hasFileExtension("studiosampler"),"Invalid native library preset extension.");
        verifyCandidate(canonical,preset,row->getStringAttribute("name"),row->getStringAttribute("sha256"),cancel);
        const auto presetXml = readPresetXml(preset);
        require(presetXml->hasTagName("STUDIO_SAMPLER") && presetXml->getStringAttribute("sourceLibrary") == id
                && presetXml->getStringAttribute("sourceInstrument") == sourceId, "Library preset identity mismatch.");
        std::set<String> expected, actual;
        const auto* refs = row->getChildByName("RECORDINGS");
        require(refs != nullptr, "Missing instrument recording dependencies.");
        for (auto* ref : refs->getChildIterator())
        {
            const auto source = ref->getStringAttribute("source");
            const auto rec = recordings.find(source);
            require(ref->hasTagName("REF") && rec != recordings.end(), "Unknown recording dependency.");
            used.insert(source);
            expected.insert("Samples/" + rec->second + ".wav");
        }
        int count = 0;
        for (auto* zone : presetXml->getChildIterator())
        {
            if (!zone->hasTagName("ZONE")) continue;
            const auto relative = zone->getStringAttribute("relative");
            require(!zone->hasAttribute("file") && !zone->hasAttribute("sfOffset") && expected.count(relative),
                    "Non-portable or unknown sample path in library preset.");
            actual.insert(relative);
            ++count;
        }
        require(count > 0 && count == row->getIntAttribute("regions") && actual == expected,
                "Library preset region or dependency count mismatch.");
        sampler::Instrument decoded;
        require(sampler::readInstrumentDocument(presetXml->toString(), canonical, decoded).wasOk()
                && int(decoded.zones.size()) == count, "Invalid native instrument programming.");
        regions += count;
        ++progress;
    }
    require(regions == manifest->getIntAttribute("regions") && used.size() == recordings.size()
            && int(hashes.size()) == manifest->getIntAttribute("uniqueRecordings")
            && bytes == manifest->getStringAttribute("poolBytes").getLargeIntValue()
            && (!separate|| (hashes.size()==recordings.size()&&bytes==manifest->getStringAttribute("originalBytes").getLargeIntValue())),
            "Native library manifest totals do not match the package.");
    return manifest;
}
}

