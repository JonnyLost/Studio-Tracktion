// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "GarritanAudio.h"
#include "GarritanProfiles.h"
#include "StudioSampler.h"
#include "StudioSfz.h"
#include <juce_cryptography/juce_cryptography.h>
#include <fstream>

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
struct Sources
{
    File definitions, samples;
    String profileID;
    std::map<String,std::vector<File>> recordings, dependencies;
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
struct Analysis
{
    int regions = 0, supported = 0, unsupported = 0;
    int64 estimatedBytes = 0;
    bool complete = false, limited = false;
    StringArray issues;
    std::map<File,int64> verifiedFiles;
    std::set<String> unresolved, unsupportedOpcodes;
    std::set<File> dependencies;
    bool fragment=false;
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
    }) : sfz::Resolver{});
    if (! document.error.empty())
    {
        analysis.issues.add (String (document.error));
        analysis.fragment=document.error=="No SFZ regions found.";
        return analysis;
    }

    for (const auto& warning : document.warnings)
    {
        analysis.issues.add (String (warning));
        if (warning.starts_with ("Unsupported header") || warning.starts_with ("Unsupported opcode in ignored header"))
            analysis.limited = true;
    }
    analysis.regions = static_cast<int> (document.regions.size());
    std::map<File,Pcm> verifiedSamples;
    std::set<String> failedSamples;
    for (const auto& region : document.regions)
    {
        if (cancelled.load()) return analysis;
        for (const auto& [key, value] : region.ops)
        {
            const auto cc = key.starts_with ("locc") || key.starts_with ("hicc")
                ? sfz::integer (std::string_view (key).substr (4)) : std::nullopt;
            if (! sfz::translatedOpcodes().count (key) && key != "polyphony" && (! cc || *cc < 0 || *cc >= 120))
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
                const auto recipeFile=recipePath(library,sources?sources->samples:root,sample);
                const auto verified=sample.hasFileExtension("audio")&&recipeFile.existsAsFile()?recipe(recipeFile,checksum(sample,cancelled)):std::nullopt;
                std::ifstream input(localPath(sample),std::ios::binary);
                if(!input)throw std::runtime_error("Could not open recording.");
                const auto format=inspect(input,uint64_t(size),verified);
                const auto bytes=std::max<int64>(size,int64(format.frames*format.channels*(format.bits/8))+45);
                analysis.estimatedBytes+=bytes;analysis.verifiedFiles.emplace(sample,bytes);++analysis.supported;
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
    analysis.complete = ! cancelled.load() && analysis.supported > 0 && analysis.unsupported == 0;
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
        const auto relativeDefinition = definition.getRelativePathFrom (sourceRoot);
        const auto sourceIdentity=sources?String(profile(sources->profileID).id):sourceRoot.getFileName();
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
        std::map<File, File> mapped;
        std::map<String, File> recordings;
        int64 sourceBytes = 0, installedBytes = 0;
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
                    const auto recipeFile = recipePath (library, sources?sources->samples:sourceRoot, source);
                    const auto verified = source.hasFileExtension ("audio") ? recipe (recipeFile, sourceHash) : std::nullopt;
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
                    if (unique) installedBytes += output.getSize();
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
                    return Result::ok();
                }
                catch (const std::exception& error)
                {
                    return Result::fail (source.getFileName() + ": " + String (error.what()));
                }

            },
            sources ? std::function<File(const File&)>([&](const File& path){
                try{return sources->resolve(path,false);}catch(...){return File();}
            }) : std::function<File(const File&)>{}
        };
        sampler::Instrument instrument;
        String report;
        if (auto result = sampler::Plugin::prepareSfz (definition, {}, instrument, report, &cancelled, progress, &recovery);
            result.failed()) return result;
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
        const auto summary = "Library: " + sourceIdentity + " | "
            + String (static_cast<int> (mapped.size())) + " recordings | "
            + String (static_cast<int> (mapped.size() - recordings.size())) + " duplicate recordings | "
            + File::descriptionOfSizeInBytes (sourceBytes) + " source | "
            + File::descriptionOfSizeInBytes (installedBytes) + " installed\n"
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
                if (! previous.existsAsFile() || checksum (previous, cancelled) != hash)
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
