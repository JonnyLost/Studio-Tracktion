// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "StudioSampler.h"
#include "StudioLibraryPresentation.h"
#include "StudioLibraryLocation.h"
#include "NativeLibraryAssembly.h"
#include <map>
#include <set>
#include <algorithm>

namespace studio::library
{
using namespace juce;
struct Entry
{
    File source, converted, artwork;
    String name, format, report, family {"Unclassified"}, portrait;
    String packageId, instrumentId, hierarchy;
    String comparisonSignature, comparisonPresetHash; // last verified immutable native package
    bool favorite=false;
    int program=-1;
    int64 size=0,time=0;
    bool available=false;
    String key() const { return instrumentId.isNotEmpty() ? instrumentId : source.getFullPathName()+"|"+String(program); }
};
inline String packageLabel(const String& id)
{
    if(id==nativeLibrary::gpo4.id)return "GPO4";
    if(id==nativeLibrary::gpo5.id)return "GPO5";
    if(id==nativeLibrary::gos.id)return "GOS";
    if(id==nativeLibrary::io.id)return "Instant Orchestra";
    if(id==nativeLibrary::comb.id)return "Concert and Marching Band 2";
    if(id==nativeLibrary::world.id)return "World Instruments";
    if(id==nativeLibrary::harps.id)return "Garritan Harps";
    if(id==nativeLibrary::jabb.id)return "Jazz and Big Band 3";
    return id;
}
// Equality key is deliberately scoped to the same name and family.
inline String nativeDuplicateKey(const String& signature,const String& name,const String& family)
{
    if(!nativeLibrary::sha(signature)||name.isEmpty()||family.isEmpty())return {};
    return signature+"\n"+family+"\n"+name.toLowerCase();
}
inline StringArray families()
{
    return {"Strings","Woodwinds","Brass","Percussion","Keyboards","Guitars & plucked","Voices","Electronic","Other","Unclassified","Solo Strings","Section Strings","Harps","Pitched Percussion","Unpitched Percussion","Pipe Organs","Choir","Garritan Orchestral Strings","Blending Textures","Mixtures","Effects Patches","Basses","Combinations"};
}
inline String normalizedFamily(const String& name)
{
    return families().contains(name) ? name : String("Unclassified");
}
inline String suggestedFamily(const String& name)
{
    // Only whole, recognizable instrument words; ambiguous combinations stay unclassified.
    auto words=StringArray::fromTokens(name.toLowerCase()," _-.,()[]/0123456789","");
    const std::array<std::pair<const char*,const char*>,8> rules{{
        {"Strings","violin viola cello contrabass strings violins cellos"},
        {"Woodwinds","flute piccolo oboe bassoon clarinet saxophone recorder"},
        {"Brass","trumpet trombone tuba horn euphonium cornet flugelhorn"},
        {"Percussion","drum drums timpani snare cymbal cymbals gong marimba xylophone glockenspiel"},
        {"Keyboards","piano harpsichord organ celesta clavinet"},
        {"Guitars & plucked","guitar guitars harp lute mandolin ukulele banjo"},
        {"Voices","choir choirboy vocals soprano tenor"},
        {"Electronic","synth synthesizer"}
    }};
    String result;
    for(const auto& [family,terms]:rules)
        for(const auto& term:StringArray::fromTokens(terms," ",""))
            if(words.contains(term))
            {
                if(result.isNotEmpty()&&result!=family)return "Unclassified";
                result=family;break;
            }
    return result.isEmpty()?String("Unclassified"):result;
}
inline bool matches(const Entry& e,const String& query,const String& family,bool favorites,const String& format)
{
    if(favorites&&!e.favorite)return false;
    if(family.isNotEmpty()&&e.family!=family)return false;
    if(format.isNotEmpty()&&e.format!=format)return false;
    return query.isEmpty()||(e.name+" "+e.family+" "+e.format+" "+packageLabel(e.packageId)+" "+e.hierarchy+" "+e.source.getFullPathName()).containsIgnoreCase(query);
}
struct Catalog
{
    StringArray roots;
    std::vector<Entry> entries;
};
inline bool bank(const File& f){return f.hasFileExtension("sf2;sf3;dls;gig;p1;p3;s1;s3");}
inline bool instrument(const File& f){return bank(f)||f.hasFileExtension("studiosampler;sfz;exs;dspreset;dslibrary;nki");}
inline Result save(const Catalog& catalog,const File& target)
{
    if(auto r=target.getParentDirectory().createDirectory();r.failed())return r;
    XmlElement xml("STUDIO_LIBRARY");xml.setAttribute("version",1);
    for(const auto& root:catalog.roots)xml.createNewChildElement("ROOT")->setAttribute("path",root);
    for(const auto& e:catalog.entries)
    {
        auto* x=xml.createNewChildElement("ENTRY");
        if(e.packageId.isNotEmpty())
        {
            x->setAttribute("packageId",e.packageId);
            x->setAttribute("instrumentId",e.instrumentId);
            x->setAttribute("hierarchy",e.hierarchy);
            if(nativeLibrary::sha(e.comparisonSignature)&&nativeLibrary::sha(e.comparisonPresetHash)){
                x->setAttribute("comparisonSignature",e.comparisonSignature);
                x->setAttribute("comparisonPresetHash",e.comparisonPresetHash);
            }
        }
        x->setAttribute("source",e.source.getFullPathName());x->setAttribute("name",e.name);
        x->setAttribute("format",e.format);x->setAttribute("program",e.program);
        x->setAttribute("size",String(e.size));x->setAttribute("time",String(e.time));x->setAttribute("available",e.available);
        x->setAttribute("converted",e.converted==File()?String():e.converted.getFullPathName());
        x->setAttribute("artwork",e.artwork==File()?String():e.artwork.getFullPathName());
        x->setAttribute("report",e.report.substring(0,4000));
        x->setAttribute("family",e.family);x->setAttribute("favorite",e.favorite);x->setAttribute("portrait",e.portrait);
    }
    TemporaryFile temp(target);
    if(!xml.writeTo(temp.getFile())||temp.getFile().getSize()>64ll*1024*1024||!temp.overwriteTargetFileWithTemporary())return Result::fail("Could not save library catalog (write failure or size limit).");
    return Result::ok();
}
inline Result read(const File& file,Catalog& result)
{
    if(!file.existsAsFile())return Result::ok();
    if(file.getSize()>64ll*1024*1024)return Result::fail("Library catalog is oversized.");
    auto xml=XmlDocument::parse(file);
    if(!xml||!xml->hasTagName("STUDIO_LIBRARY")||xml->getIntAttribute("version")!=1)return Result::fail("Invalid library catalog.");
    Catalog next;std::set<String> keys;
    for(auto* x=xml->getFirstChildElement();x;x=x->getNextElement())
    {
        if(x->hasTagName("ROOT"))
        {
            auto path=x->getStringAttribute("path");
            if(File::isAbsolutePath(path)&&next.roots.size()<64)next.roots.addIfNotAlreadyThere(path);
        }
        else if(x->hasTagName("ENTRY"))
        {
            if(next.entries.size()>=50000)return Result::fail("Library catalog entry limit exceeded.");
            const auto path=x->getStringAttribute("source");if(!File::isAbsolutePath(path))continue;
            Entry e;e.source=File(path);e.name=x->getStringAttribute("name");e.format=x->getStringAttribute("format");
            e.program=x->getIntAttribute("program",-1);e.size=x->getStringAttribute("size").getLargeIntValue();
            e.time=x->getStringAttribute("time").getLargeIntValue();e.available=x->getBoolAttribute("available");
            for(auto [key,dest]:std::array<std::pair<const char*,File*>,2>{{{"converted",&e.converted},{"artwork",&e.artwork}}})
            {auto p=x->getStringAttribute(key);if(File::isAbsolutePath(p))*dest=File(p);}
            e.packageId=x->getStringAttribute("packageId");
            e.instrumentId=x->getStringAttribute("instrumentId");
            e.hierarchy=x->getStringAttribute("hierarchy");
            if(nativeLibrary::sha(x->getStringAttribute("comparisonSignature"))&&nativeLibrary::sha(x->getStringAttribute("comparisonPresetHash"))){
                e.comparisonSignature=x->getStringAttribute("comparisonSignature");
                e.comparisonPresetHash=x->getStringAttribute("comparisonPresetHash");
            }
            if(e.packageId.isNotEmpty())
                e.available=e.available && next.roots.contains(e.source.getParentDirectory().getFullPathName())
                    && e.source.getSiblingFile("Library.xml").existsAsFile() && e.source.existsAsFile()
                    && e.source.getSize()==e.size && e.source.getLastModificationTime().toMilliseconds()==e.time;
            e.report=x->getStringAttribute("report");
            e.family=normalizedFamily(x->getStringAttribute("family",suggestedFamily(e.name)));
            e.favorite=x->getBoolAttribute("favorite");
            const auto portrait=x->getStringAttribute("portrait");if(portraitFile(portrait)!=File())e.portrait=portrait;
            if(keys.insert(e.key()).second)next.entries.push_back(std::move(e));
        }
    }
    result=std::move(next);return Result::ok();
}
inline Result scan(Catalog& catalog,std::atomic<bool>& cancelled,std::atomic<int>& progress,String& message)
{
    std::map<String,Entry> found;
    // Preserve metadata and previously converted presets, including offline drives.
    for(auto e:catalog.entries){e.available=false;found.emplace(e.key(),std::move(e));}
    int visited=0,errors=0;std::set<String> files;
    std::set<String> packageIds;
    StringArray obsoleteRoots;
    for(const auto& path:catalog.roots)
    {
        File root(path);
        if(!root.isDirectory())continue;
        if(root==File::getSpecialLocation(File::userHomeDirectory)||root.getParentDirectory()==root)
            return Result::fail("Choose a specific library folder, not your home or disk root.");
        const auto manifestFile=root.getChildFile("Library.xml");
        if(manifestFile.exists()||manifestFile.isSymbolicLink())
        {
            try
            {
                auto package=nativeLibrary::verify(root,cancelled,progress);
                const auto packageId=package->getStringAttribute("id");
                if(!packageIds.insert(packageId).second)
                    return Result::fail("This library is already registered at another available location.");
                for(auto* program:package->getChildByName("INSTRUMENTS")->getChildIterator())
                {
                    Entry entry;
                    entry.packageId=packageId;
                    entry.instrumentId=program->getStringAttribute("id");
                    entry.hierarchy=program->getStringAttribute("hierarchy");
                    entry.name=program->getStringAttribute("name");
                    entry.family=normalizedFamily(program->getStringAttribute("family"));
                    entry.format="studiosampler";
                    entry.source=root.getChildFile(program->getStringAttribute("path"));
                    entry.size=entry.source.getSize();
                    entry.time=entry.source.getLastModificationTime().toMilliseconds();
                    entry.available=true;
                    entry.report=package->getStringAttribute("name")+" | Musical review pending\n"+entry.hierarchy;
                    if(const auto* compatibility=program->getChildByName("COMPATIBILITY"))
                        entry.report+="\n"+compatibility->getAllSubText().substring(0,3500);
                    if(auto old=found.find(entry.key());old!=found.end())
                    {
                        entry.favorite=old->second.favorite;
                        // verify() has checked the whole package again. Carry
                        // the comparison proof only for unchanged preset bytes.
                        if(nativeLibrary::sha(old->second.comparisonSignature)
                            &&nativeLibrary::sha(old->second.comparisonPresetHash)
                            &&old->second.comparisonPresetHash==program->getStringAttribute("sha256")){
                            entry.comparisonSignature=old->second.comparisonSignature;
                            entry.comparisonPresetHash=old->second.comparisonPresetHash;
                        }
                        entry.artwork=old->second.artwork;
                        entry.portrait=old->second.portrait;
                        const auto prior=old->second.source.getParentDirectory();
                        if(prior!=root&&!prior.getChildFile("Library.xml").existsAsFile())obsoleteRoots.addIfNotAlreadyThere(prior.getFullPathName());
                    }
                    found[entry.key()]=std::move(entry);
                }
            }
            catch(const std::exception& e){return Result::fail(String::fromUTF8(e.what()));}
            continue;
        }
        if(root.getChildFile("Translation Report.xml").existsAsFile())
            return Result::fail("Assemble this translation review folder before registering it.");
        for(const auto& item:RangedDirectoryIterator(root,true,"*",File::findFiles,File::FollowSymlinks::no))
        {
            if(cancelled.load())return Result::fail("Scan cancelled; catalog unchanged.");
            if(++visited>100000)return Result::fail("Scan exceeds 100,000 file entries. Choose smaller library folders.");
            progress.store(visited);
            const auto f=item.getFile();
            if(!instrument(f)||!files.insert(f.getFullPathName()).second)continue;
            if(f.getSiblingFile("Translation Report.xml").existsAsFile() || f.getSiblingFile("Library.xml").existsAsFile())continue;
            if(f.getParentDirectory().getFileName().startsWith(".studio-assembly-"))continue;
            const auto size=f.getSize(),time=f.getLastModificationTime().toMilliseconds();
            auto add=[&](int program,String name,String report)
            {
                Entry e;e.source=f;e.name=name;e.format=f.getFileExtension().toLowerCase().substring(1);
                e.program=program;e.size=size;e.time=time;e.available=true;e.report=report;e.family=suggestedFamily(name);
                const auto key=e.key();
                if(auto old=found.find(key);old!=found.end())
                {
                    e.artwork=old->second.artwork;e.portrait=old->second.portrait;e.favorite=old->second.favorite;e.family=old->second.family;
                    if(old->second.size==size&&old->second.time==time)
                    {e.converted=old->second.converted;if(report.isEmpty())e.report=old->second.report;}
                    else e.report="Source changed; reconvert before loading. "+report;
                }
                found[key]=std::move(e);
            };
            if(bank(f))
            {
                std::vector<sampler::BankProgram> programs;
                if(auto r=sampler::Plugin::catalogSoundBank(f,programs,&cancelled);r.failed())
                {++errors;add(-1,f.getFileNameWithoutExtension(),r.getErrorMessage());}
                else for(std::size_t i=0;i<programs.size();++i)
                {
                    const auto& p=programs[i];
                    add(static_cast<int>(i),p.name+" [Bank "+String(p.bank)+" / "+String(p.number)+"]",{});
                }
            }
            else add(-1,f.getFileNameWithoutExtension(),{});
            if(found.size()>50000)return Result::fail("Catalog exceeds 50,000 entries; choose fewer libraries.");
        }
    }
    if(cancelled.load())return Result::fail("Scan cancelled; catalog unchanged.");
    for(const auto& path:obsoleteRoots)catalog.roots.removeString(path);
    catalog.entries.clear();for(auto& [key,e]:found)catalog.entries.push_back(std::move(e));
    std::sort(catalog.entries.begin(),catalog.entries.end(),[](const auto& a,const auto& b){return a.name.compareNatural(b.name)<0;});
    message=String(static_cast<int>(catalog.entries.size()))+" catalog entries; "+String(errors)+" bank catalog errors. Offline and removed sources retained.";
    return Result::ok();
}
inline void unregisterFolder(Catalog& catalog, const File& root)
{
    catalog.roots.removeString(root.getFullPathName());
    std::erase_if(catalog.entries,[&](const auto& e){return e.packageId.isNotEmpty()&&e.source.getParentDirectory()==root;});
    for(auto& e:catalog.entries)
    {
        const auto retained=std::any_of(catalog.roots.begin(),catalog.roots.end(),
            [&](const auto& path){return e.source.isAChildOf(File(path));});
        if(!retained)e.available=false;
    }
}
inline Result prepare(const Entry& e,sampler::Instrument& out,sampler::BankImportMedia& media,String& report,std::atomic<bool>& cancel)
{
    using P=sampler::Plugin;
    if(cancel.load())return Result::fail("Cancelled.");
    if(!e.source.existsAsFile()||e.source.getSize()!=e.size||e.source.getLastModificationTime().toMilliseconds()!=e.time)
        return Result::fail("Source missing or changed; rescan first.");
    Result r=Result::fail("Unsupported format.");
    if(e.source.hasFileExtension("studiosampler"))r=P::preparePreset(e.source,{},out,&cancel);
    else if(e.source.hasFileExtension("sfz"))r=P::prepareSfz(e.source,{},out,report,&cancel);
    else if(e.source.hasFileExtension("exs"))r=P::prepareExs(e.source,{}, {},out,report,&cancel);
    else if(e.source.hasFileExtension("dspreset;dslibrary;nki"))r=P::prepareXmlInstrument(e.source,{},out,report,media,&cancel);
    else if(bank(e.source)&&e.program>=0)r=P::prepareSoundBank(e.source,e.program,out,report,media,&cancel);
    if(r.failed())return r;
    if(cancel.load())return Result::fail("Cancelled.");
    for(const auto& z:out.zones)
        if(!z.mapping.sample||z.problem.isNotEmpty()||!z.file.existsAsFile())
            return Result::fail("Missing/unreadable sample: "+z.file.getFileName()+". Repair in sampler or relocate the source library.");
    if(out.zones.empty())return Result::fail("No playable regions.");
    return Result::ok();
}
inline Result convert(Entry& e,const File& root,std::atomic<bool>& cancel)
{
    if(cancel.load())return Result::fail("Cancelled.");
    if(e.source.existsAsFile()&&(e.source.getSize()!=e.size||e.source.getLastModificationTime().toMilliseconds()!=e.time))
        return Result::fail("Source definition changed; rescan before converting.");
    if(e.converted.existsAsFile())
    {
        sampler::Instrument existing;
        if(auto r=sampler::Plugin::preparePreset(e.converted,{},existing,&cancel);r.failed())return r;
        if(existing.zones.empty())return Result::fail("Existing native preset is empty.");
        for(const auto& z:existing.zones)
            if(!z.mapping.sample||z.problem.isNotEmpty())
                return Result::fail("Existing native preset has unavailable samples; repair sample paths.");
        return Result::ok();
    }
    if(e.source.hasFileExtension("studiosampler"))
    {
        sampler::Instrument out;sampler::BankImportMedia media;String report;
        if(auto r=prepare(e,out,media,report,cancel);r.failed())return r;
        e.converted=e.source;e.report="Native preset verified.";return Result::ok();
    }
    sampler::BankImportMedia media;media.parent=root.getChildFile("Media");
    sampler::Instrument out;String report;
    if(auto r=prepare(e,out,media,report,cancel);r.failed())return r;
    if(cancel.load())return Result::fail("Cancelled.");
    // Unique destination never overwrites a previous conversion or original.
    const auto folder=root.getChildFile("Presets").getChildFile(Uuid().toString());
    if(auto r=folder.createDirectory();r.failed())return r;
    const auto target=folder.getChildFile(File::createLegalFileName(e.name).substring(0,100)+".studiosampler");
    if(auto r=sampler::Plugin::writeConvertedPreset(out,target);r.failed()){folder.deleteRecursively();return r;}
    media.keep=true;e.converted=target;e.report=report.isEmpty()?"Converted to native preset.":report;
    return Result::ok();
}
inline Result repair(Entry& e,const File& root,const File& sampleRoot,std::atomic<bool>& cancel)
{
    const auto preset=e.converted==File()&&e.source.hasFileExtension("studiosampler")?e.source:e.converted;
    if(!preset.existsAsFile()||!sampleRoot.isDirectory()||
       sampleRoot==File::getSpecialLocation(File::userHomeDirectory)||sampleRoot.getParentDirectory()==sampleRoot)
        return Result::fail("Choose an existing native preset and a specific recording folder.");
    sampler::Instrument model;
    if(auto r=sampler::Plugin::preparePreset(preset,{},model,&cancel);r.failed())return r;
    std::set<String> wanted;
    std::map<String,File> originals;
    for(const auto& z:model.zones)if(!z.mapping.sample||z.problem.isNotEmpty())
    {
        const auto name=z.file.getFileName().toLowerCase();
        if(auto old=originals.find(name);old!=originals.end()&&old->second!=z.file)
            return Result::fail("Multiple missing recordings share a filename. Locate them individually in Studio Sampler.");
        originals[name]=z.file;wanted.insert(name);
    }
    if(wanted.empty())return Result::fail("No unavailable samples in this native preset.");
    std::map<String,std::vector<File>> matches;
    int visited=0;
    for(const auto& item:RangedDirectoryIterator(sampleRoot,true,"*",File::findFiles,File::FollowSymlinks::no))
    {
        if(cancel.load())return Result::fail("Repair cancelled.");
        if(++visited>20000)return Result::fail("Repair search exceeds 20,000 files. Choose a narrower folder.");
        const auto f=item.getFile();const auto name=f.getFileName().toLowerCase();
        if(wanted.count(name))matches[name].push_back(f);
    }
    String report="Relocated sample candidates, matched by unique filename and native boundary checks. Compare with original before using.\n";
    for(int i=0;i<static_cast<int>(model.zones.size());++i)
    {
        if(cancel.load())return Result::fail("Repair cancelled.");
        const auto& z=model.zones[static_cast<std::size_t>(i)];
        if(z.mapping.sample&&z.problem.isEmpty())continue;
        const auto old=z.file;const auto name=old.getFileName().toLowerCase();
        const auto it=matches.find(name);
        if(it==matches.end()||it->second.size()!=1)
            return Result::fail("Missing or ambiguous replacement: "+old.getFileName()+". Use Locate Sample manually.");
        sampler::Instrument proposal;
        if(auto r=sampler::Plugin::prepareSample(model,it->second.front(),i,proposal,&cancel);r.failed())return r;
        report+=old.getFullPathName()+" -> "+it->second.front().getFullPathName()+"\n";
        model=std::move(proposal);
    }
    if(cancel.load())return Result::fail("Repair cancelled.");
    const auto folder=root.getChildFile("Presets").getChildFile(Uuid().toString());
    if(auto r=folder.createDirectory();r.failed())return r;
    const auto target=folder.getChildFile(File::createLegalFileName(e.name).substring(0,100)+" - repaired.studiosampler");
    if(auto r=sampler::Plugin::writeConvertedPreset(model,target);r.failed()){folder.deleteRecursively();return r;}
    e.converted=target;e.report=report+"Original preset retained. Review the replacement paths before loading.";
    return Result::ok();
}

}

