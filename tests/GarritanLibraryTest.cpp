// SPDX-License-Identifier: GPL-3.0-or-later
#include "../InstrumentLibrary.h"
#include "../GarritanRecovery.h"
#include "../NativeLibraryAssembly.h"
#include "../StudioSfzModulation.h"
#include "../NativeLibraryComparison.h"
#include "../StudioLibrary.h"
#include "../InstrumentBrowser.h"
#include <cstdio>
#include <filesystem>

namespace studio::instrumentimport
{
using namespace juce;

int runLibraryTest()
{
    const auto fail = [] (const char* reason)
    {
        std::fprintf (stderr, "Garritan library test: %s\n", reason);
        return 1;
    };

    TemporaryFile work ("-library-test");
    const auto sandbox = work.getFile();
    const ScopeGuard cleanup { [&] { sandbox.deleteRecursively(); } };
    const auto library = sandbox.getChildFile ("Synthetic Garritan");
    const auto samples = library.getChildFile ("Samples");
    const auto patches = library.getChildFile ("Programs");
    const auto catalog = sandbox.getChildFile ("Imported Instruments");
    if (samples.createDirectory().failed() || patches.createDirectory().failed())
        return fail ("fixture directories");
    const auto sample = samples.getChildFile ("Violin tone.wav");
    {
        std::unique_ptr<OutputStream> stream = sample.createOutputStream();
        WavAudioFormat format;
        auto writer = format.createWriterFor (stream, AudioFormatWriterOptions().withSampleRate (48000)
            .withNumChannels (1).withBitsPerSample (16));
        AudioBuffer<float> audio (1, 4800);
        for (int i = 0; i != audio.getNumSamples(); ++i)
            audio.setSample (0, i, 0.25f);
        if (! writer || ! writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples()))
            return fail ("write synthetic PCM");
    }
    // WORLD2.2: retain all region mappings, enforce effective voice caps
    // and defer only completely unsupported ARIA virtual pitch envelopes.
    {
        sfz::Document d;
        d.regions={
            {{{"sample","a.wav"},{"group","0"},{"polyphony","16"},
               {"eg08_pitch_oncc202","100"},{"eg08_time1_oncc211",".25"},{"eg08_level0","-1"},
               {"eg09_pitch_oncc167","50"},{"eg09_time1_oncc168","1.5"},
               {"eg07_pitch_oncc140","100"},{"set_cc10","63.5"},{"eg06_amplitude","100.0"},{"eg06_level0_oncc131","100"},{"eg06_level1_oncc131","100"}},1},
            {{{"sample","b.wav"},{"group","0"},{"eg08_pitch","100"},{"eg08_pitch_oncc202","100"}},2},
            {{{"sample","c.wav"},{"group","1"},{"polyphony","22"}},3},
            {{{"sample","d.wav"},{"group","2"},{"polyphony","8"}},4}
        };
        sfz::Document dummy;
        dummy.regions={
            {{{"lokey","128"},{"hikey","128"},{"sw_lolast","24"},{"sw_hilast","24"},
                {"sw_lokey","24"},{"sw_hikey","36"},{"sw_default","24"}},1},
            {{{"sample","real.wav"},{"sw_lolast","26"},{"sw_hilast","26"},
                {"sw_lokey","24"},{"sw_hikey","36"},{"sw_default","24"}},2},
            {{{"lokey","60"},{"hikey","60"},{"sw_lolast","24"},{"sw_hilast","24"},
                {"sw_lokey","24"},{"sw_hikey","36"},{"sw_default","24"}},3},
            {{{"sample","never.wav"},{"lokey","128"},{"hikey","128"},{"sw_lolast","24"},{"sw_hilast","24"},
                {"sw_lokey","24"},{"sw_hikey","36"},{"sw_default","24"}},4}
        };
        sfz::prepareWorldReview(dummy,128);
        if(dummy.regions.size()!=3||dummy.regions[0].ops.at("sample")!="real.wav"
            ||dummy.regions[1].ops.at("lokey")!="60"||dummy.regions[2].ops.at("sample")!="never.wav")
            return fail("WORLD2.2 placeholder scope or playable region preservation");
        auto conflict=d;conflict.regions.push_back({{{"group","1"},{"polyphony","30"}},5});
        sfz::prepareWorldReview(d,128);
        if(d.regions.size()!=4||d.regions[0].ops.at("sample")!="a.wav"
            ||d.regions[0].ops.count("eg08_pitch_oncc202")||d.regions[0].ops.count("eg09_pitch_oncc167")
            ||d.regions[0].ops.at("eg07_pitch_oncc140")!="100"||d.regions[0].ops.at("set_cc10")!="64"
            ||d.regions[0].ops.at("eg06_level0_oncc131")!="1"||d.regions[0].ops.at("eg06_level1_oncc131")!="1"
            ||d.regions[1].ops.at("eg08_pitch")!="100"||d.regions[1].ops.at("polyphony")!="16"
            ||d.regions[2].ops.at("polyphony")!="16"||d.regions[3].ops.at("polyphony")!="8"
            ||d.warnings.size()<3)return fail("WORLD2.2 reviewed limits, deferred virtual envelopes or mapping preservation");
        sfz::prepareWorldReview(conflict,128);
        if(conflict.regions[1].ops.count("polyphony")||conflict.regions[2].ops.at("polyphony")!="22")
            return fail("WORLD2.2 conflicting group quotas silently repaired");
    }
    // WORLD2: Standard programs have no numeric ID; the audited name and
    // ordered bank macro scope are the source identity.
    {
        const auto bank=sandbox.getChildFile("World Instruments.Standard.bank.xml");
        if(!bank.replaceWithText(R"xml(<AriaBank vendor="Garritan" product="World Instruments">
<Define name="$Air" value="$Banks/Standard/sample_dir"/>
<Define name="$layout" value="first"/>
<Define name="$rollOff" value="24"/>
<Define name="$rollOn" value="26"/>
<AriaProgram name="Standard/Winds/Africa/Example"><AriaElement path="first.sfz"><Define name="Standard/$rollOff" value="36"/><Define name="Standard/$rollOn" value="38"/></AriaElement></AriaProgram>
<Define name="$layout" value="second"/>
<AriaProgram name="Standard/Percussion/Example"><AriaElement path="second.sfz"/></AriaProgram>
</AriaBank>)xml"))return fail("WORLD2 bank fixture");
        const auto programs=recovery::readBank(bank,true,recovery::BankProfile::worldStandard);
        if(programs.size()!=2||programs[0].id!="Standard/Winds/Africa/Example"
            ||programs[1].macros.at("$layout")!="second"||programs[0].macros.at("$Air")!="$Banks/Standard/sample_dir"
            ||programs[0].macros.at("$rollOff")!="36"||programs[0].macros.at("$rollOn")!="38"
            ||programs[1].macros.at("$rollOff")!="24"||programs[1].macros.at("$rollOn")!="26"
            ||programs[0].macros.count("Standard/$rollOff")!=0)
            return fail("WORLD2 ordered bank macros/identity");
        bool rejected=false;
        try{(void)recovery::readBank(bank,true,recovery::BankProfile::combStandard);}
        catch(const std::runtime_error&){rejected=true;}
        if(!rejected)return fail("WORLD2 wrong bank profile accepted");
        const auto invalid=bank.loadFileAsString().replace("Standard/$rollOff","Standard/$unknown");
        if(!bank.replaceWithText(invalid))return fail("WORLD2.1 invalid namespace fixture");
        rejected=false;
        try{(void)recovery::readBank(bank,true,recovery::BankProfile::worldStandard);}
        catch(const std::runtime_error&){rejected=true;}
        if(!rejected)return fail("WORLD2.1 unknown namespaced macro accepted");
    }
    // COMB2: ordered Standard identities are names, not duplicate numeric IDs.
    {
        const auto dir=sandbox.getChildFile("COMB2 receipts");
        if(dir.createDirectory().failed())return fail("COMB2 fixture directory");
        const auto bank=dir.getChildFile("CMB_STD.bank.xml");
        if(!bank.replaceWithText(R"xml(<AriaBank vendor="Garritan" product="Concert and Marching Band 2">
<Define name="$layout" value="first"/>
<AriaProgram id="001" name="Standard/Piccolo"><AriaElement path="piccolo.sfz"/></AriaProgram>
<Define name="$layout" value="second"/>
<AriaProgram id="001" name="Standard/Flute"><AriaElement path="flute.sfz"/></AriaProgram>
</AriaBank>)xml"))return fail("COMB2 bank fixture");
        const auto programs=recovery::readBank(bank,true,recovery::BankProfile::combStandard);
        if(programs.size()!=2||programs[0].id!="Standard/Piccolo"||programs[1].macros.at("$layout")!="second")
            return fail("COMB2 ordered names despite duplicate numeric ID");
        std::atomic<bool> stop{false};StringArray hashes;
        const auto hash=recovery::checksum(sample,stop);
        const auto mono=dir.getChildFile("Studio Sample Conversion mono.json");
        const auto stereo=dir.getChildFile("Studio Sample Conversion stereo.json");
        const auto monoCheck=dir.getChildFile("Studio Sample Verification mono.json");
        const auto stereoCheck=dir.getChildFile("Studio Sample Verification stereo.json");
        const auto build=[&](bool isStereo,bool verification,const String& fingerprint){
            auto doc=var(new DynamicObject());auto* obj=doc.getDynamicObject();
            obj->setProperty("operation",verification?"verify":"convert");obj->setProperty("library_profile","COMB");
            obj->setProperty("cancelled",false);obj->setProperty("source_root","/original");obj->setProperty("destination_root","/converted");
            if(verification){obj->setProperty("conversion_report_sha256",fingerprint);obj->setProperty("verified",1);obj->setProperty("unverified",0);}
            Array<var> rows;
            for(int channels:{1,2}){
                const auto name=String(channels==1?"Tone_0001102C":"Tone_0002102C");
                const bool active=(channels==2)==isStereo;
                auto row=var(new DynamicObject());auto* r=row.getDynamicObject();
                r->setProperty("source",name+".audio");r->setProperty("output",name+".wav");
                r->setProperty("status",active?(verification?"verified":"converted"):"outside_batch");
                if(active){
                    r->setProperty("bits",16);r->setProperty("channels",channels);r->setProperty("rate",44100);
                    r->setProperty("frames",4800);r->setProperty("byte_order","little");r->setProperty("approval_evidence","fixture");
                    r->setProperty("source_sha256",hash);r->setProperty("wav_sha256",hash);
                }
                rows.add(row);
            }
            obj->setProperty("recordings",var(rows));return JSON::toString(doc,true);
        };
        if(!mono.replaceWithText(build(false,false,{}))||!stereo.replaceWithText(build(true,false,{}))
            ||!monoCheck.replaceWithText(build(false,true,recovery::checksum(mono,stop))))
            return fail("COMB2 conversion/verification fixture");
        bool rejected=false;
        try{(void)nativegpo::readCombReport(mono,nativegpo::conversionDocument(mono),stop,hashes,2);}
        catch(const std::runtime_error&){rejected=true;}
        if(!rejected)return fail("COMB2 missing stereo verification accepted");
        if(!stereoCheck.replaceWithText(build(true,true,recovery::checksum(stereo,stop))))return fail("COMB2 second check fixture");
        hashes.clear();
        const auto records=nativegpo::readCombReport(mono,nativegpo::conversionDocument(mono),stop,hashes,2);
        if(records.size()!=2||hashes.size()!=4||records.at("tone_0001102c.audio").pcm.channels!=1
            ||records.at("tone_0002102c.audio").pcm.channels!=2)return fail("COMB2 matched batch merge");
        const auto altered=stereoCheck.loadFileAsString().replace(hash,String::repeatedString("a",64));
        if(!stereoCheck.replaceWithText(altered))return fail("COMB2 altered fixture");
        rejected=false;
        try{(void)nativegpo::readCombReport(mono,nativegpo::conversionDocument(mono),stop,hashes,2);}
        catch(const std::runtime_error&){rejected=true;}
        if(!rejected)return fail("COMB2 conflicting verification hash accepted");
        sfz::Document d;sfz::Opcodes eq{{"eq2_freq","500"},{"eq2_bw","1"},{"eq2_gain","26.0344"}};
        rejected=false;
        try{(void)sfz::translateModulation(d,eq);}catch(const std::runtime_error&){rejected=true;}
        if(!rejected)return fail("COMB2 strict EQ bounds changed");
        const auto decoded=sfz::translateModulation(d,eq,false,false,false,true);
        if(std::abs(decoded.program.base[sampler::eqParam(1,2)]-26.0344f)>1.e-4f)
            return fail("COMB2 authored EQ2 value lost");
    }
    // JABB2: explicitly scoped primary bank, two batches and the short-click
    // receipts that were originally relative to Basses rather than JABB_Samples.
    {
        const auto dir=sandbox.getChildFile("JABB2 receipts");
        if(dir.createDirectory().failed())return fail("JABB2 receipt directory");
        const auto bank=dir.getChildFile("JABB_STD.bank.xml");
        if(!bank.replaceWithText(R"xml(<AriaBank vendor="Garritan" product="Jazz and Big Band 3">
<Define name="$layout" value="first"/>
<AriaProgram name="Standard/Bass"><AriaElement path="bass.sfz"/></AriaProgram>
<Define name="$layout" value="second"/>
<AriaProgram name="Standard/Drums"><AriaElement path="drums.sfz"/></AriaProgram>
</AriaBank>)xml"))return fail("JABB2 bank fixture");
        const auto programs=recovery::readBank(bank,true,recovery::BankProfile::jabbStandard);
        if(programs.size()!=2||programs[0].id!="Standard/Bass"||programs[1].macros.at("$layout")!="second")
            return fail("JABB2 ordered bank");
        const auto main=dir.getChildFile("Studio Sample Conversion mono.json");
        const auto stereo=dir.getChildFile("Studio Sample Conversion stereo.json");
        const auto individual=dir.getChildFile("Studio Sample Individual Conversion click.json");
        std::atomic<bool> stop{false};StringArray hashes;
        const auto hash=recovery::checksum(sample,stop);
        const auto header=String(R"json({"operation":"convert","library_profile":"JABB","cancelled":false,"source_root":"/original","destination_root":"/converted","recordings":[)json");
        const auto full=[&](String source,int channels){
            auto output=source.upToLastOccurrenceOf(".audio",false,false)+".wav";
            auto row=var(new DynamicObject());auto* o=row.getDynamicObject();
            o->setProperty("source",source);o->setProperty("output",output);o->setProperty("status","converted");
            o->setProperty("bits",16);o->setProperty("channels",channels);o->setProperty("rate",44100);o->setProperty("frames",184);
            o->setProperty("byte_order","little");o->setProperty("source_sha256",hash);o->setProperty("wav_sha256",hash);
            o->setProperty("approval_scope","individual recording");o->setProperty("approval_evidence","fixture");
            return JSON::toString(row,true);
        };
        const auto skip=String(R"json({"source":"Basses/BsClick 4_0001102C.audio","output":"Basses/BsClick 4_0001102C.wav","status":"skipped"})json");
        const auto outside=String(R"json({"source":"Tone_0002102C.audio","output":"Tone_0002102C.wav","status":"outside_batch"})json");
        if(!main.replaceWithText(header+skip+","+outside+"]}"))return fail("JABB2 mono fixture");
        if(!stereo.replaceWithText(header+skip+","+full("Tone_0002102C.audio",2)+"]}"))return fail("JABB2 stereo fixture");
        bool rejected=false;
        try{(void)nativegpo::readJabbReport(main,nativegpo::conversionDocument(main),stop,hashes,2);}
        catch(const std::runtime_error&){rejected=true;}
        if(!rejected)return fail("JABB2 missing receipt must fail");
        if(!individual.replaceWithText(header+full("BsClick 4_0001102C.audio",1)+"]}"))return fail("JABB2 click fixture");
        hashes.clear();
        const auto records=nativegpo::readJabbReport(main,nativegpo::conversionDocument(main),stop,hashes,2);
        if(records.size()!=2)return fail("JABB2 reconciled inventory size");
        if(records.at("basses/bsclick 4_0001102c.audio").pcm.frames!=184)return fail("JABB2 short click frames");
        if(records.at("tone_0002102c.audio").pcm.channels!=2)return fail("JABB2 stereo channels");
        if(hashes.size()!=2){std::fprintf(stderr,"JABB2 receipt fingerprints: %d (expected 2)\n",hashes.size());return fail("JABB2 receipt fingerprints");}
        std::puts("JABB2: scoped bank and mixed-batch receipt reconciliation passed.");
    }
    // IO3 uses an explicit product profile and a scoped parser repair.
    {
        const auto dir=sandbox.getChildFile("IO3 receipts");
        if(dir.createDirectory().failed())return fail("IO3 receipt directory");
        const auto bank=dir.getChildFile("Instant Orchestra.bank.xml");
        if(!bank.replaceWithText(R"xml(<AriaBank vendor="Garritan" product="Instant Orchestra">
<Define name="$layout" value="first"/>
<AriaProgram name="Textures/First"><AriaElement path="first.sfz"/></AriaProgram>
<Define name="$layout" value="second"/>
<AriaProgram name="Textures/Second"><AriaElement path="second.sfz"/></AriaProgram>
</AriaBank>)xml"))return fail("IO3 bank fixture");
        const auto programs=recovery::readBank(bank,true,recovery::BankProfile::ioStandard);
        if(programs.size()!=2||programs[0].id!="Textures/First"||programs[1].macros.at("$layout")!="second")
            return fail("IO3 ordered Standard bank");
        const auto source=sfz::path("synthetic.sfz");
        const sfz::Loader load=[](const sfz::Path&)->std::optional<std::string>{
            return "--------\nVery cool effects!\n<region> sample=Tone.audio key=C4\n";
        };
        const auto strict=sfz::Parser{}.parse(source,load);
        sfz::SourceSyntax syntax;syntax.ioReviewedHeaderComments=true;
        const auto reviewed=sfz::Parser{}.parse(source,load,128,true,{}, {},syntax);
        if(strict.error.empty()||!reviewed.error.empty()||reviewed.regions.size()!=1||reviewed.warnings.empty())
            return fail("IO3 scoped comment normalization");
        const auto main=dir.getChildFile("Conversion.json");
        const auto individual=dir.getChildFile("Studio Sample Individual Conversion synthetic.json");
        if(!main.replaceWithText(R"json({"operation":"convert","library_profile":"IO","cancelled":false,"recordings":[{"source":"Tone.audio","output":"Tone.wav","status":"skipped"}]})json"))
            return fail("IO3 main receipt");
        std::atomic<bool> stop{false};
        StringArray fingerprints;
        bool rejected=false;
        try{(void)nativegpo::readIoReport(main,nativegpo::conversionDocument(main),stop,fingerprints,1);}
        catch(const std::runtime_error&){rejected=true;}
        if(!rejected)return fail("IO3 missing individual receipt must fail");
        const auto hash=recovery::checksum(sample,stop);
        const auto row=String(R"json({"operation":"convert","library_profile":"IO","cancelled":false,"recordings":[{"source":"Tone.audio","output":"Tone.wav","status":"converted","bits":16,"channels":1,"rate":48000,"frames":4800,"approval_scope":"individual recording","approval_evidence":"synthetic test","source_sha256":")json")
            +hash+"\",\"wav_sha256\":\""+hash+"\"}]}";
        if(!individual.replaceWithText(row))return fail("IO3 individual receipt fixture");
        const auto records=nativegpo::readIoReport(main,nativegpo::conversionDocument(main),stop,fingerprints,1);
        if(records.size()!=1||!records.count("tone.audio")||records.at("tone.audio").wavSha!=hash||fingerprints.size()!=1)
            return fail("IO3 individual receipt reconciliation");
        // IO4 accepts only the complete IO3.3 production review. Preserve
        // authored categories and separate paths for byte-identical WAVs.
        XmlElement complete("STUDIO_IO3_REPORT");
        for(const auto& [k,v]:std::initializer_list<std::pair<const char*,const char*>>{
            {"version","1"},{"translatorRevision","IO3.3"},{"scope","IO3 full Standard bank review"},
            {"state","review-complete"},{"bankCount","1"},{"programCount","259"},{"candidates","259"},
            {"blocked","0"},{"unprocessed","0"},{"verifiedRecordings","2156"},{"reviewCandidatesApproved","1"}})
            complete.setAttribute(k,v);
        if(&nativeLibrary::reviewProfile(complete)!=&nativeLibrary::io)return fail("IO4 review profile");
        nativeLibrary::validateReviewHeader(complete,nativeLibrary::io,main);
        auto* receipts=complete.createNewChildElement("INDIVIDUAL_CONVERSION_RECEIPTS");
        for(int i=0;i<6;++i)receipts->createNewChildElement("RECEIPT")->setAttribute("sha256",recovery::digest(String(i)));
        if(nativeLibrary::ioReceiptHashes(complete).size()!=6)return fail("IO4 receipt fingerprints");
        complete.setAttribute("translatorRevision","IO4.1");
        nativeLibrary::validateReviewHeader(complete,nativeLibrary::io,main);
        // Exercise live filter endpoints and capacity fallback without replacing
        // unrelated modulation. Ordinary SFZ imports keep their old behavior.
        for(const auto base:{"77","150","400"}){
            const sfz::Opcodes ops{{"fil_type","lpf_1p"},{"cutoff",base},{"cutoff_cc25","22000"},
                {"cutoff_curvecc25","1"},{"set_cc25","127"}};
            auto original=sfz::translateModulation({},ops);
            auto corrected=sfz::translateModulation({},ops,false,true);
            const auto& p=corrected.program;
            if(original.legacyLowpassHz!=std::stof(base)||corrected.legacyLowpassHz!=0
                ||corrected.timbre.lowpass!=1||p.count!=1||p.routes[0].initial!=127
                ||p.routes[0].source!=25||p.routes[0].target!=sampler::modCutoffCents)
                return fail("IO4.1 scoped CC25 default");
            const auto freq=[&](int cc){return p.base[sampler::modCutoff]*std::exp2(p.routes[0].depth*sampler::modCurve(p.routes[0],cc)/1200);};
            if(freq(127)<22000||freq(0)>10.1f||!sampler::validMod(p))
                return fail("IO4.1 bright default and closed filter endpoints");
        }
        sampler::ModProgram dense;sampler::TimbreSpec denseTimbre;
        dense.count=sampler::modRoutes;bool live=true;
        if(!sfz::appendIoCutoff(dense,denseTimbre,77,&live)||live
            ||dense.count!=sampler::modRoutes||dense.base[sampler::modCutoff]!=22077.f||denseTimbre.lowpass!=1)
            return fail("IO4.1 dense modulation preserves original routes");
        // A byte-verified old IO3.3 factory preset is corrected on load;
        // an unregistered copy / changed preset is not silently modified.
        const auto legacyDef=dir.getChildFile("Legacy.sfz");
        if(!sample.copyFileTo(dir.getChildFile("Tone.wav"))
            ||!legacyDef.replaceWithText("<region> sample=Tone.wav key=60 fil_type=lpf_1p cutoff=77\n"))
            return fail("IO4.1 legacy fixture");
        sampler::Instrument legacy;String legacyReport;
        if(sampler::Plugin::prepareSfz(legacyDef,{},legacy,legacyReport).failed()||legacy.zones.size()!=1
            ||legacy.zones[0].mapping.sfz.lowpassHz!=77.f)return fail("IO4.1 legacy fixture translation");
        legacy.sourceLibrary=nativeLibrary::io.id;
        legacy.sourceInstrument=String(nativeLibrary::ioBank)+":String Patches/Fixture";
        const auto legacyPreset=dir.getChildFile("Legacy.studiosampler");
        if(sampler::writeImportedPreset(legacy,legacyPreset,stop).failed())return fail("IO4.1 old preset write");
        sampler::Instrument loaded;
        if(sampler::Plugin::preparePreset(legacyPreset,{},loaded).failed()||loaded.zones[0].mapping.sfz.lowpassHz!=77.f)
            return fail("IO4.1 unregistered copy unchanged");
        XmlElement manifest("STUDIO_NATIVE_LIBRARY");
        manifest.setAttribute("version",1);manifest.setAttribute("id",nativeLibrary::io.id);
        manifest.setAttribute("translatorRevision","IO3.3");manifest.setAttribute("sampleStorage","per-source-converted");
        manifest.setAttribute("programs",259);manifest.setAttribute("regions",14441);
        auto* legacyRow=manifest.createNewChildElement("INSTRUMENTS")->createNewChildElement("INSTRUMENT");
        legacyRow->setAttribute("sourceId",legacy.sourceInstrument);legacyRow->setAttribute("path",legacyPreset.getFileName());
        legacyRow->setAttribute("bankSha256",nativeLibrary::ioBankHash);legacyRow->setAttribute("regions",1);
        legacyRow->setAttribute("sha256",recovery::checksum(legacyPreset,stop));
        if(!manifest.writeTo(dir.getChildFile("Library.xml")))return fail("IO4.1 legacy manifest write");
        // preparePreset decodes into a fresh output Instrument, as in all
        // production callers. The first comparison model remains unchanged.
        sampler::Instrument correctedLegacy;
        const auto correctedResult=sampler::Plugin::preparePreset(legacyPreset,{},correctedLegacy);
        if(correctedResult.failed()){
            std::fprintf(stderr,"%s\n",correctedResult.getErrorMessage().toRawUTF8());
            return fail("IO4.1 legacy factory load");
        }
        if(correctedLegacy.zones.size()!=1||correctedLegacy.zones[0].mapping.sfz.lowpassHz!=0.f
            ||correctedLegacy.zones[0].mapping.sfz.timbre.lowpass!=1
            ||correctedLegacy.zones[0].mapping.sfz.mod.routes[0].source!=25
            ||recovery::checksum(legacyPreset,stop)!=legacyRow->getStringAttribute("sha256"))
            return fail("IO4.1 legacy factory recovery in memory");
        legacyRow->setAttribute("sha256",recovery::digest("different preset bytes"));
        sampler::Instrument unmatchedLegacy;
        if(!manifest.writeTo(dir.getChildFile("Library.xml"))
            ||sampler::Plugin::preparePreset(legacyPreset,{},unmatchedLegacy).failed()
            ||unmatchedLegacy.zones.size()!=1||unmatchedLegacy.zones[0].mapping.sfz.lowpassHz!=77.f)
            return fail("IO4.1 unmatched factory checksum remains unchanged");
        complete.setAttribute("translatorRevision","IO3.2");
        bool olderRejected=false;
        try{nativeLibrary::validateReviewHeader(complete,nativeLibrary::io,main);}
        catch(const std::exception&){olderRejected=true;}
        if(!olderRejected||nativeLibrary::ioFamily("String Patches/Example")!="Strings"
            ||nativeLibrary::ioFamily("Mixtures/Example")!="Mixtures"
            ||library::normalizedFamily(nativeLibrary::ioFamily("Blending Textures/Example"))!="Blending Textures"
            ||library::packageLabel(nativeLibrary::io.id)!="Instant Orchestra"
            ||nativeLibrary::recordingKey(true,"one.audio",fingerprints[0])==nativeLibrary::recordingKey(true,"two.audio",fingerprints[0]))
            return fail("IO4 header, catalog or per-source policy");
        std::puts("IO3/IO4: scoped bank, source normalization, receipts, assembly header and per-source policy.");
    }
    // COMB3 exact production review, receipt integrity and per-source media.
    {
        XmlElement complete("STUDIO_COMB2_REPORT");
        for(const auto& [k,v]:std::initializer_list<std::pair<const char*,const char*>>{
            {"version","1"},{"translatorRevision","COMB2"},{"scope","COMB2 full Standard bank review"},
            {"state","review-complete"},{"bankCount","1"},{"programCount","284"},{"candidates","284"},
            {"blocked","0"},{"unprocessed","0"},{"verifiedRecordings","2573"},{"reviewCandidatesApproved","1"}})
            complete.setAttribute(k,v);
        if(&nativeLibrary::reviewProfile(complete)!=&nativeLibrary::comb)return fail("COMB3 review profile");
        nativeLibrary::validateReviewHeader(complete,nativeLibrary::comb,File());
        auto* receipts=complete.createNewChildElement("INDIVIDUAL_CONVERSION_RECEIPTS");
        for(int i=0;i<4;++i)receipts->createNewChildElement("RECEIPT")->setAttribute("sha256",recovery::digest(String(i)));
        complete.setAttribute("conversionReportSha256",recovery::digest(String(0)));
        const auto hashes=nativeLibrary::combReceiptHashes(complete);
        if(hashes.size()!=4||nativeLibrary::combFamily("Standard/04 Lite/02 Brass/Fixture")!="Brass"
            ||nativeLibrary::combFamily("04 Lite/03 Cymbals and Mallets/Fixture")!="Percussion"
            ||library::normalizedFamily(nativeLibrary::combFamily("01 Woodwinds and Saxes/Fixture"))!="Woodwinds"
            ||library::packageLabel(nativeLibrary::comb.id)!="Concert and Marching Band 2"
            ||nativeLibrary::recordingKey(true,"one.audio",*hashes.begin())==nativeLibrary::recordingKey(true,"two.audio",*hashes.begin()))
            return fail("COMB3 receipt, catalog or storage policy");
        complete.setAttribute("blocked","1");
        bool blockedRejected=false;
        try{nativeLibrary::validateReviewHeader(complete,nativeLibrary::comb,File());}
        catch(const std::exception&){blockedRejected=true;}
        complete.setAttribute("conversionReportSha256",recovery::digest(String(4)));
        bool missingRejected=false;
        try{(void)nativeLibrary::combReceiptHashes(complete);}
        catch(const std::exception&){missingRejected=true;}
        complete.setAttribute("conversionReportSha256",recovery::digest(String(0)));
        receipts->getChildElement(3)->setAttribute("sha256",recovery::digest(String(0)));
        bool duplicateRejected=false;
        try{(void)nativeLibrary::combReceiptHashes(complete);}
        catch(const std::exception&){duplicateRejected=true;}
        if(!blockedRejected||!missingRejected||!duplicateRejected)return fail("COMB3 integrity gates");
        std::puts("COMB3: complete review header, receipt fingerprints, hierarchy and per-source storage policy.");
    }
    // WORLD3 accepts precisely the reviewed 299-program inventory and excludes
    // only the known damaged Tibetan Singing Bowls program. No source audio
    // is needed for this full-size synthetic report-shape regression.
    {
        XmlElement complete("STUDIO_WORLD2_REPORT");
        for(const auto& [k,v]:std::initializer_list<std::pair<const char*,const char*>>{
            {"version","1"},{"translatorRevision","WORLD2.5"},{"scope","WORLD2.5 full Standard bank review"},
            {"state","review-complete"},{"bankCount","1"},{"programCount","300"},{"candidates","299"},
            {"blocked","1"},{"unprocessed","0"},{"verifiedRecordings","5840"},{"reviewCandidatesApproved","1"},
            {"sourceRecordings","5947"},{"availableRecordings","5946"},
            {"knownMissingRecording",nativeLibrary::worldMissingSource},
            {"knownMissingReason","Owner observed a four-byte source file; no replacement generated."}})
            complete.setAttribute(k,v);
        if(&nativeLibrary::reviewProfile(complete)!=&nativeLibrary::world)return fail("WORLD3 review profile");
        nativeLibrary::validateReviewHeader(complete,nativeLibrary::world,File());
        auto* receipts=complete.createNewChildElement("INDIVIDUAL_CONVERSION_RECEIPTS");
        for(int i=0;i<9;++i)receipts->createNewChildElement("RECEIPT")->setAttribute("sha256",recovery::digest(String(i)));
        complete.setAttribute("conversionReportSha256",recovery::digest(String(0)));
        if(nativeLibrary::worldReceiptHashes(complete).size()!=9)return fail("WORLD3 receipt fingerprints");
        auto* rows=complete.createNewChildElement("PROGRAMS");
        auto* verified=complete.createNewChildElement("VERIFIED_RECORDINGS");
        const auto source=[](int i){return "winds/fixture "+String(i)+"_0001102c.audio";};
        for(int i=0;i<nativeLibrary::worldReviewRecordings;++i)
            verified->createNewChildElement("WAV")->setAttribute("source",source(i));
        int assigned=0;
        for(int i=0;i<nativeLibrary::world.programs;++i){
            const auto name="Standard/Winds/Fixture "+String(i);
            auto* row=rows->createNewChildElement("PROGRAM");
            row->setAttribute("name",name);
            row->setAttribute("id",String(nativeLibrary::worldBank)+":"+name);
            row->setAttribute("bankSha256",nativeLibrary::worldBankHash);
            row->setAttribute("status","review-candidate");
            row->setAttribute("regions",nativeLibrary::world.regions/nativeLibrary::world.programs
                +(i<nativeLibrary::world.regions%nativeLibrary::world.programs?1:0));
            const auto count=nativeLibrary::world.recordings/nativeLibrary::world.programs
                +(i<nativeLibrary::world.recordings%nativeLibrary::world.programs?1:0);
            row->setAttribute("recordings",count);
            auto* refs=row->createNewChildElement("RECORDINGS");
            for(int j=0;j<count;++j)refs->createNewChildElement("REF")->setAttribute("source",source(assigned++));
        }
        auto* blocked=rows->createNewChildElement("PROGRAM");
        blocked->setAttribute("name",nativeLibrary::worldBlockedName);
        blocked->setAttribute("id",String(nativeLibrary::worldBank)+":"+nativeLibrary::worldBlockedName);
        blocked->setAttribute("bankSha256",nativeLibrary::worldBankHash);
        blocked->setAttribute("definitionSha256",nativeLibrary::worldBlockedDefinitionHash);
        blocked->setAttribute("status","blocked");
        blocked->createNewChildElement("ERROR")->addTextElement("Region 83: Known missing WORLD source: original contains only four bytes.");
        const auto used=nativeLibrary::worldReviewInventory(complete);
        if(used.size()!=5796||used.count(source(5796))!=0
            ||nativeLibrary::worldFamily("Standard/Winds/Africa/Fixture")!="Woodwinds"
            ||nativeLibrary::worldFamily("Standard/Strings/Asia/Fixture")!="Strings"
            ||nativeLibrary::worldFamily("Standard/Percussion/China/Fixture")!="Percussion"
            ||library::packageLabel(nativeLibrary::world.id)!="World Instruments"
            ||nativeLibrary::recordingKey(true,"one.audio",recovery::digest("same"))==nativeLibrary::recordingKey(true,"two.audio",recovery::digest("same")))
            return fail("WORLD3 inventory, catalog or per-source media");
        blocked->setAttribute("definitionSha256",recovery::digest("different"));
        bool rejected=false;
        try{(void)nativeLibrary::worldReviewInventory(complete);}catch(const std::exception&){rejected=true;}
        if(!rejected)return fail("WORLD3 unexpected blocked program");
        blocked->setAttribute("definitionSha256",nativeLibrary::worldBlockedDefinitionHash);
        rows->getChildElement(0)->getChildByName("RECORDINGS")->getChildElement(0)->setAttribute("source",nativeLibrary::worldMissingSource);
        rejected=false;try{(void)nativeLibrary::worldReviewInventory(complete);}catch(const std::exception&){rejected=true;}
        if(!rejected)return fail("WORLD3 damaged recording reference");
        complete.setAttribute("translatorRevision","WORLD2.4");
        rejected=false;try{nativeLibrary::validateReviewHeader(complete,nativeLibrary::world,File());}catch(const std::exception&){rejected=true;}
        if(!rejected)return fail("WORLD3 stale review");
        receipts->getChildElement(8)->setAttribute("sha256",recovery::digest(String(0)));
        rejected=false;try{(void)nativeLibrary::worldReceiptHashes(complete);}catch(const std::exception&){rejected=true;}
        if(!rejected)return fail("WORLD3 duplicate receipt");
        std::puts("WORLD3: exact reviewed inventory, single exclusion, 44 unused recordings and per-source storage.");
    }
    // HARPS3: exact report shape and per-source stereo storage.
    {
        XmlElement complete("STUDIO_HARPS2_REPORT");
        for(const auto& [k,v]:std::initializer_list<std::pair<const char*,const char*>>{
            {"version","1"},{"translatorRevision","HARPS2.1"},{"scope","HARPS2.1 full Standard bank review"},
            {"state","review-complete"},{"bankCount","1"},{"programCount","37"},{"candidates","37"},
            {"blocked","0"},{"unprocessed","0"},{"verifiedRecordings","1037"},{"reviewCandidatesApproved","1"}})
            complete.setAttribute(k,v);
        if(&nativeLibrary::reviewProfile(complete)!=&nativeLibrary::harps)return fail("HARPS3 review profile");
        nativeLibrary::validateReviewHeader(complete,nativeLibrary::harps,File());
        auto* receipts=complete.createNewChildElement("INDIVIDUAL_CONVERSION_RECEIPTS");
        for(int i=0;i<2;++i)receipts->createNewChildElement("RECEIPT")->setAttribute("sha256",recovery::digest(String(i)));
        complete.setAttribute("conversionReportSha256",recovery::digest(String(0)));
        auto* rows=complete.createNewChildElement("PROGRAMS");
        auto* verified=complete.createNewChildElement("VERIFIED_RECORDINGS");
        const auto source=[](int i){return "harps/fixture "+String(i)+(i<nativeLibrary::harps24bitCount?"_0002182c.audio":"_0002102c.audio");};
        for(int i=0;i<nativeLibrary::harps.recordings;++i)
            verified->createNewChildElement("WAV")->setAttribute("source",source(i));
        int assigned=0,index=0;
        for(const auto& name:nativeLibrary::harpsProgramNames()){
            auto* row=rows->createNewChildElement("PROGRAM");
            row->setAttribute("name",name);
            row->setAttribute("id",String(nativeLibrary::harpsBank)+":"+name);
            row->setAttribute("bankSha256",nativeLibrary::harpsBankHash);
            row->setAttribute("status","review-candidate");
            row->setAttribute("regions",nativeLibrary::harps.regions/nativeLibrary::harps.programs
                +(index<nativeLibrary::harps.regions%nativeLibrary::harps.programs?1:0));
            const auto count=nativeLibrary::harps.recordings/nativeLibrary::harps.programs
                +(index<nativeLibrary::harps.recordings%nativeLibrary::harps.programs?1:0);
            row->setAttribute("recordings",count);
            auto* refs=row->createNewChildElement("RECORDINGS");
            for(int j=0;j<count;++j)refs->createNewChildElement("REF")->setAttribute("source",source(assigned++));
            ++index;
        }
        nativeLibrary::validateHarpsInventory(complete);
        if(assigned!=1037||index!=37||nativeLibrary::harpsReceiptHashes(complete).size()!=2
            ||library::packageLabel(nativeLibrary::harps.id)!="Garritan Harps"
            ||library::normalizedFamily("Harps")!="Harps"
            ||!nativeLibrary::harpsRecordingLayout(source(0),24,2,44100,false)
            ||!nativeLibrary::harpsRecordingLayout(source(1036),16,2,44100,false)
            ||nativeLibrary::harpsRecordingLayout(source(0),16,2,44100,false)
            ||nativeLibrary::harpsRecordingLayout(source(0),24,1,44100,false)
            ||nativeLibrary::recordingKey(true,"one.audio",recovery::digest("same"))==nativeLibrary::recordingKey(true,"two.audio",recovery::digest("same")))
            return fail("HARPS3 inventory, catalog or per-source stereo media");
        auto* first=rows->getChildElement(0);
        first->setAttribute("status","blocked");
        bool rejected=false;
        try{nativeLibrary::validateHarpsInventory(complete);}catch(const std::exception&){rejected=true;}
        if(!rejected)return fail("HARPS3 blocked program accepted");
        first->setAttribute("status","review-candidate");
        first->getChildByName("RECORDINGS")->getChildElement(0)->setAttribute("source","missing_0002182c.audio");
        rejected=false;
        try{nativeLibrary::validateHarpsInventory(complete);}catch(const std::exception&){rejected=true;}
        if(!rejected)return fail("HARPS3 unverified recording accepted");
        complete.setAttribute("translatorRevision","HARPS2");
        rejected=false;
        try{nativeLibrary::validateReviewHeader(complete,nativeLibrary::harps,File());}catch(const std::exception&){rejected=true;}
        if(!rejected)return fail("HARPS3 stale translation accepted");
        receipts->getChildElement(1)->setAttribute("sha256",recovery::digest(String(0)));
        rejected=false;
        try{(void)nativeLibrary::harpsReceiptHashes(complete);}catch(const std::exception&){rejected=true;}
        if(!rejected)return fail("HARPS3 duplicate receipt accepted");
        std::puts("HARPS3: 37-program inventory, stereo depth families, receipt fingerprints and catalog identity.");
    }
    // JABB6 accepts only the complete JABB5.1 bank and retains separate recordings.
    {
        XmlElement complete("STUDIO_JABB2_REPORT");
        for(const auto& [k,v]:std::initializer_list<std::pair<const char*,const char*>>{
            {"version","1"},{"translatorRevision","JABB5.1"},{"scope","JABB5.1 full Standard bank review"},
            {"state","review-complete"},{"bankCount","1"},{"programCount","343"},{"candidates","343"},
            {"blocked","0"},{"unprocessed","0"},{"verifiedRecordings","5545"},{"reviewCandidatesApproved","1"}})
            complete.setAttribute(k,v);
        if(&nativeLibrary::reviewProfile(complete)!=&nativeLibrary::jabb)return fail("JABB6 review profile");
        nativeLibrary::validateReviewHeader(complete,nativeLibrary::jabb,File());
        auto* receipts=complete.createNewChildElement("INDIVIDUAL_CONVERSION_RECEIPTS");
        for(int i=0;i<24;++i)receipts->createNewChildElement("RECEIPT")->setAttribute("sha256",recovery::digest(String(i)));
        const auto hashes=nativeLibrary::jabbReceiptHashes(complete);
        if(hashes.size()!=24||nativeLibrary::jabbFamily("Standard/10 Lite/02 Trumpets/Fixture")!="Brass"
            ||nativeLibrary::jabbFamily("09 Combinations/Fixture")!="Combinations"
            ||library::normalizedFamily(nativeLibrary::jabbFamily("07 Basses/Fixture"))!="Basses"
            ||library::packageLabel(nativeLibrary::jabb.id)!="Jazz and Big Band 3"
            ||nativeLibrary::recordingKey(true,"one.audio",*hashes.begin())==nativeLibrary::recordingKey(true,"two.audio",*hashes.begin()))
            return fail("JABB6 receipt, catalog or storage policy");
        complete.setAttribute("blocked","1");
        bool blockedRejected=false;
        try{nativeLibrary::validateReviewHeader(complete,nativeLibrary::jabb,File());}
        catch(const std::exception&){blockedRejected=true;}
        receipts->createNewChildElement("RECEIPT")->setAttribute("sha256",*hashes.begin());
        bool duplicateRejected=false;
        try{(void)nativeLibrary::jabbReceiptHashes(complete);}
        catch(const std::exception&){duplicateRejected=true;}
        if(!blockedRejected||!duplicateRejected)return fail("JABB6 integrity gates");
        std::puts("JABB6: complete review header, receipt fingerprints, hierarchy and per-source storage policy.");
    }
    // NL4 end-to-end fixture uses only synthetic recordings and bank metadata.
    {
        const auto install=sandbox.getChildFile("NL4 Source");
        const auto defs=install.getChildFile("Instruments");
        const auto banks=install.getChildFile("Banks").getChildFile("Standard");
        const auto notation=install.getChildFile("Banks").getChildFile("Notation");
        const auto wavs=sandbox.getChildFile("NL4 WAVs");
        const auto output=sandbox.getChildFile("NL4 Output");
        for(const auto& f:{defs,banks,notation,wavs,output})if(f.createDirectory().failed())return fail("NL4 fixture roots");
        const auto wav=wavs.getChildFile("Tone.wav");
        if(!sample.copyFileTo(wav))return fail("NL4 fixture WAV");
        if(!defs.getChildFile("Tone.sfz").replaceWithText("<control> default_path=$sample_dir\n<global> polyphony=$polyphony\n<region> sample=Tone.audio key=C4 loop_mode=loop_continuous loop_start=12 loop_end=300\n")||
            !defs.getChildFile("Unresolved.sfz").replaceWithText("<control> default_path=$sample_dir\n<region> sample=Tone.audio locc$missing_cc=0\n")||
            !defs.getChildFile("Partial.sfz").replaceWithText("<control> default_path=$sample_dir\n<region> sample=Tone.audio key=C4 ampeg_attack_shape=1\n"))
            return fail("NL4 synthetic definitions");
        const auto bank=banks.getChildFile("Synthetic.bank.xml");
        if(!bank.replaceWithText(R"xml(<AriaBank vendor="Garritan" product="Personal Orchestra 4">
<Define name="$sample_dir" value="$Banks/synthetic"/>
<Define name="$polyphony" value="16"/>
<AriaProgram id="001" name="Standard/Strings/Native Tone" category="Strings">
<AriaElement id="0" path="../../Instruments/tone.sfz"><Define name="$polyphony" value="32"/></AriaElement>
</AriaProgram>
<AriaProgram id="002" name="Standard/Strings/Unresolved"><AriaElement id="0" path="../../Instruments/Unresolved.sfz"/></AriaProgram>
<AriaProgram id="003" name="Standard/Strings/Partial"><AriaElement id="0" path="../../Instruments/Partial.sfz"/></AriaProgram>
</AriaBank>)xml")||!notation.getChildFile("Ignored.bank.xml").replaceWithText("Must never be parsed"))
            return fail("NL4 bank fixture and Notation exclusion");
        std::atomic<bool> cancelled{false};std::atomic<int> done{0},percent{0};
        const auto hash=recovery::checksum(wav,cancelled);
        const auto json=wav.getSiblingFile("Conversion.json");
        const auto reportText=String(R"json({"operation":"convert","cancelled":false,"recordings":[{"status":"converted","source":"Tone.audio","output":"Tone.wav","bits":16,"channels":1,"rate":48000,"frames":4800,"source_sha256":")json")+hash+"\",\"wav_sha256\":\""+hash+"\"}]}";
        if(!json.replaceWithText(reportText))return fail("NL4 report fixture");
        nativegpo::Summary strict;
        auto result=nativegpo::run({install,wavs,json,output},false,cancelled,done,percent,strict);
        if(result.failed()){std::fprintf(stderr,"%s\n",result.getErrorMessage().toRawUTF8());return fail("NL4 strict run");}
        if(strict.banks!=1||strict.programs!=3||strict.candidates!=1||strict.blocked!=2||strict.verified!=1||done!=3){
            std::fprintf(stderr,"NL4 strict report:\n%s\n",strict.report.loadFileAsString().toRawUTF8());
            return fail("NL4 strict enumeration and quarantined definitions");
        }
        const auto presets=strict.directory.findChildFiles(File::findFiles,false,"*.studiosampler");
        sampler::Instrument loaded;
        if(presets.size()!=1)return fail("NL4 strict candidate file count");
        const auto reopened=sampler::Plugin::preparePreset(presets[0],{},loaded);
        if(reopened.failed()){
            std::fprintf(stderr,"NL4 reopen: %s\n",reopened.getErrorMessage().toRawUTF8());
            return fail("NL4 native preset reopen");
        }
        if(loaded.settings.polyphony!=32||loaded.name!="Native Tone"||loaded.zones.size()!=1){
            std::fprintf(stderr,"NL4 metadata: voices=%d name=%s zones=%zu\n",loaded.settings.polyphony,loaded.name.toRawUTF8(),loaded.zones.size());
            return fail("NL4 native preset bank macro override");
        }
        // macOS may spell the temporary directory /var or /private/var.
        // The translator canonicalizes the selected roots; compare actual
        // filesystem identity rather than the spelling of the pathname.
        std::error_code sameError;
        if(!std::filesystem::equivalent(recovery::localPath(loaded.zones[0].file),recovery::localPath(wav),sameError)||sameError
            ||recovery::checksum(loaded.zones[0].file,cancelled)!=hash||loaded.zones[0].mapping.loopEnd!=301){
            std::fprintf(stderr,"NL4 mapping: expected=%s actual=%s loopEnd=%d filesystem error=%s\n",
                wav.getFullPathName().toRawUTF8(),loaded.zones[0].file.getFullPathName().toRawUTF8(),
                loaded.zones[0].mapping.loopEnd,sameError.message().c_str());
            return fail("NL4 native preset loop and original WAV identity");
        }
        const auto xml=XmlDocument::parse(strict.report);
        if(!xml||xml->getStringAttribute("state")!="review-complete"||xml->getIntAttribute("unprocessed")!=0)return fail("NL4 structured review report");
        nativegpo::Summary review;done=0;
        result=nativegpo::run({install,wavs,json,output},true,cancelled,done,percent,review);
        if(result.failed()||review.candidates!=2||review.blocked!=1||review.directory==strict.directory){
            std::fprintf(stderr,"NL4 review error: %s\n%s\n",result.getErrorMessage().toRawUTF8(),review.report.loadFileAsString().toRawUTF8());
            return fail("NL4 explicit partial review and unique output");
        }
        auto tampered=reportText.replace(hash,String::repeatedString("0",64));
        if(!json.replaceWithText(tampered))return fail("NL4 tampered report fixture");
        nativegpo::Summary rejected;done=0;
        result=nativegpo::run({install,wavs,json,output},true,cancelled,done,percent,rejected);
        if(result.failed()||rejected.candidates!=0||rejected.blocked!=3||rejected.verified!=0)return fail("NL4 reject SHA mismatch");
        if(recovery::checksum(wav,cancelled)!=hash)return fail("NL4 source WAV unchanged");
        // Repeat the local conversion with a single synthetic bank whose
        // region values cover the owner's NL4 first-failure patterns.
        if(!json.replaceWithText(reportText)||!defs.getChildFile("Extended.sfz").replaceWithText(R"sfz(
<control> default_path=$sample_dir
<global> polyphony=32 loop_mode=loop_continuous loop_start=20 loop_end=300 offset=80 key=C4 seq_length=2
<region> sample=Tone.audio seq_position=1 bend_up=1200 bend_down=-200 group_amplitude=1500 tune=-101
<region> sample=Tone.audio seq_position=1 bend_up=0 bend_down=0 group_amplitude=100
<region> sample=Tone.audio seq_position=2 bend_up=200 bend_down=-1200 group_amplitude=350
<region> sample=Tone.audio seq_position=2 group_amplitude=100
)sfz")||!bank.replaceWithText(R"xml(<AriaBank vendor="Garritan" product="Personal Orchestra 4">
<AriaProgram id="004" name="Standard/Brass/Extended"><AriaElement id="0" path="../../Instruments/Extended.sfz"/></AriaProgram>
</AriaBank>)xml"))return fail("NL4.1 extended source fixture");
        nativegpo::Summary extended;done=0;
        result=nativegpo::run({install,wavs,json,output},true,cancelled,done,percent,extended);
        if(result.failed()||extended.candidates!=1||extended.blocked!=0){
            std::fprintf(stderr,"NL4.1 extended report: %s\n%s\n",result.getErrorMessage().toRawUTF8(),extended.report.loadFileAsString().toRawUTF8());
            return fail("NL4.1 extended translation");
        }
        const auto extendedPresets=extended.directory.findChildFiles(File::findFiles,false,"*.studiosampler");
        sampler::Instrument restored;
        if(extendedPresets.size()!=1||sampler::Plugin::preparePreset(extendedPresets[0],{},restored).failed()||restored.zones.size()!=4)
            return fail("NL4.1 reload four native layers");
        const auto extendedXml=XmlDocument::parse(extendedPresets[0]);
        if(!extendedXml||extendedXml->getIntAttribute("version")!=12)return fail("NL4.1 preset schema");
        const auto& first=restored.zones[0].mapping;
        const auto& second=restored.zones[1].mapping;
        const auto& third=restored.zones[2].mapping;
        const auto& fourth=restored.zones[3].mapping;
        if(!first.sfz.sourceBend||first.sfz.bendUpCents!=1200||first.sfz.bendDownCents!=-200||
           !second.sfz.sourceBend||second.sfz.bendUpCents!=0||second.sfz.bendDownCents!=0||
           !third.sfz.sourceBend||third.sfz.bendUpCents!=200||third.sfz.bendDownCents!=-1200||fourth.sfz.sourceBend||
           first.start!=80||first.loopStart!=20||first.loopEnd!=301||first.sfz.transpose!=-1||std::abs(first.cents+1)>.001||
           std::abs(first.gainDb+first.sfz.sourceGainDb-20*std::log10(15.0))>.001||
           std::abs(second.gainDb+second.sfz.sourceGainDb)>.001||std::abs(restored.settings.gainDb+first.sfz.sourceGainDb)>.001)
            return fail("NL4.1 source bend, tune, loop, relative gain and common headroom roundtrip");
        for(int i=0;i<4;++i){const auto& z=restored.zones[size_t(i)].mapping;
            if(z.sequenceLength!=2||z.sequencePosition!=i/2+1||z.group!=first.group)return fail("NL4.1 layered sequence roundtrip");}
        std::puts("NL4.1: complete local translation and schema 12 preset reload passed.");
        // NL4.2: original group 0 has a bank-wide six-voice limit,
        // source group 1 shares a one-voice quota across articulation folders.
        if(!defs.getChildFile("Scoped.sfz").replaceWithText(R"sfz(
<control> default_path=$sample_dir
<global> polyphony=6 group=0 sw_lokey=24 sw_hikey=25 sw_default=24
<group> sw_last=24
<region> sample=Tone.audio key=C4
<group> sw_last=25 group=1 polyphony=1 note_polyphony=1
<region> sample=Tone.audio key=C4
<group> sw_last=25 group=1 polyphony=1 note_polyphony=1 trigger=release
<region> sample=Tone.audio key=C4
)sfz")||!bank.replaceWithText(R"xml(<AriaBank vendor="Garritan" product="Personal Orchestra 4">
<AriaProgram id="005" name="Standard/Strings/Scoped"><AriaElement id="0" path="../../Instruments/Scoped.sfz"/></AriaProgram>
</AriaBank>)xml"))return fail("NL4.2 scoped fixture");
        nativegpo::Summary scoped;done=0;
        result=nativegpo::run({install,wavs,json,output},true,cancelled,done,percent,scoped);
        if(result.failed()||scoped.candidates!=1||scoped.blocked){
            std::fprintf(stderr,"NL4.2 scoped report: %s\n%s\n",result.getErrorMessage().toRawUTF8(),scoped.report.loadFileAsString().toRawUTF8());
            return fail("NL4.2 scoped translation");
        }
        const auto scopedPresets=scoped.directory.findChildFiles(File::findFiles,false,"*.studiosampler");
        sampler::Instrument scopedLoaded;
        if(scopedPresets.size()!=1||sampler::Plugin::preparePreset(scopedPresets[0],{},scopedLoaded).failed()||scopedLoaded.zones.size()!=3||scopedLoaded.settings.polyphony!=6)return fail("NL4.2 global polyphony reload");
        const auto scopedXml=XmlDocument::parse(scopedPresets[0]);
        if(!scopedXml||scopedXml->getIntAttribute("version")!=13)return fail("NL4.2 schema 13");
        for(int i=0;i<3;++i){const auto& f=scopedLoaded.zones[size_t(i)].mapping.sfz;
            if(f.sourcePolyGroup!=(i?1:0)||f.sourcePolyphony!=(i?1:0)||f.sourceNotePolyphony!=(i?1:0))return fail("NL4.2 source quotas reload");}
        std::puts("NL4.2: mixed source-group polyphony and release group native preset reload passed.");
        const String split = R"sfz(
<control> default_path=$sample_dir
<global> sw_lokey=24 sw_hikey=25 sw_default=24
<master> seq_length=2
<group> sw_last=25 locc64=0 hicc64=63 seq_position=1
<region> sample=Tone.audio lokey=60 hikey=62 lovel=1 hivel=100 offset=10
<group> sw_last=25 locc64=0 hicc64=63 seq_position=2
<region> sample=Tone.audio key=60 lovel=1 hivel=100 offset=20
<region> sample=Tone.audio lokey=61 hikey=62 lovel=1 hivel=100 offset=30
)sfz";
        if (!defs.getChildFile("Split.sfz").replaceWithText(split)
            || !defs.getChildFile("Gap.sfz").replaceWithText(split.replace("hivel=100 offset=30", "hivel=99 offset=30"))
            || !defs.getChildFile("Gate.sfz").replaceWithText(split.replace("hicc64=63 seq_position=2", "hicc64=62 seq_position=2"))
            || !bank.replaceWithText(R"xml(<AriaBank vendor="Garritan" product="Personal Orchestra 4">
<AriaProgram id="006" name="Standard/Strings/Split"><AriaElement path="../../Instruments/Split.sfz"/></AriaProgram>
<AriaProgram id="007" name="Standard/Strings/Gap"><AriaElement path="../../Instruments/Gap.sfz"/></AriaProgram>
<AriaProgram id="008" name="Standard/Strings/Gate"><AriaElement path="../../Instruments/Gate.sfz"/></AriaProgram>
</AriaBank>)xml"))
            return fail("NL4.3 sequence coverage fixtures");

        nativegpo::Summary splitSummary;
        result = nativegpo::run({install,wavs,json,output},true,cancelled,done,percent,splitSummary);
        if (result.failed() || splitSummary.candidates != 1 || splitSummary.blocked != 2 || splitSummary.verified != 1)
        {
            std::fprintf(stderr, "%s\n", splitSummary.report.loadFileAsString().toRawUTF8());
            return fail("NL4.3 equal coverage accepted, velocity gap and different CC gate rejected");
        }
        const auto splitPresets = splitSummary.directory.findChildFiles(File::findFiles,false,"*.studiosampler");
        sampler::Instrument splitLoaded;
        if (splitPresets.size() != 1 || sampler::Plugin::preparePreset(splitPresets[0],{},splitLoaded).failed()
            || splitLoaded.zones.size() != 3 || splitLoaded.groups.size() != 1)
            return fail("NL4.3 split sequence preset reload");
        const auto& splitGroup = splitLoaded.groups.front().playback;
        if (splitGroup.key != 25 || splitGroup.extraCcCount != 1 || splitGroup.extraCc[0].controller != 64
            || splitGroup.extraCc[0].high != 63)
            return fail("NL4.3 keyswitch and controller gate retained");
        const std::array<int,3> low{60,60,61}, high{62,60,62};
        const int sequence = splitLoaded.zones.front().mapping.group;
        for (std::size_t i=0; i<splitLoaded.zones.size(); ++i)
        {
            const auto& zone = splitLoaded.zones[i].mapping;
            if (sequence < 1 || zone.group != sequence || zone.sequenceLength != 2 || zone.sequencePosition != (i==0 ? 1 : 2)
                || zone.low != low[i] || zone.high != high[i] || zone.soft != 1 || zone.hard != 100
                || zone.start != static_cast<int>(10*(i+1)) || !zone.sample)
                return fail("NL4.3 original split mappings and explicit positions retained");
        }
        // Comparison classification must not hide different programming.
        {
            library::NativeComparison a,b;
            a.signature=b.signature="same";
            a.recordings=b.recordings={"Samples/a.wav"};
            if(library::comparisonStatus(a,b)!="identical_native_definition_and_wav_dependencies")return fail("Native comparison exact");
            b.signature="different";
            if(library::comparisonStatus(a,b)!="same_wav_set_definition_differs")return fail("Native comparison programming");
            b.recordings={"Samples/b.wav"};
            if(library::comparisonStatus(a,b)!="wav_dependencies_differ")return fail("Native comparison WAV sets");
            if(library::packageLabel(nativeLibrary::gpo4.id)!="GPO4"||library::packageLabel(nativeLibrary::gpo5.id)!="GPO5")return fail("Native comparison labels");
            const auto sig=recovery::digest("verified definition");
            const auto key=library::nativeDuplicateKey(sig,"Violin","Solo Strings");
            if(key.isEmpty()||key!=library::nativeDuplicateKey(sig,"violin","Solo Strings")
                ||key==library::nativeDuplicateKey(sig,"Viola","Solo Strings")
                ||key==library::nativeDuplicateKey(sig,"Violin","Section Strings")
                ||key==library::nativeDuplicateKey(recovery::digest("changed definition"),"Violin","Solo Strings")
                ||library::nativeDuplicateKey("","Violin","Solo Strings").isNotEmpty())
                return fail("Native comparison exact same-name/family proof key");
        }
        // Two independently named source paths with identical recovered bytes.
        const auto alias = wavs.getChildFile("Alias.wav");
        const auto destination = sandbox.getChildFile("NL5 Destination");
        if (!wav.copyFileTo(alias) || destination.createDirectory().failed()) return fail("NL5 fixture paths");
        const auto firstRow = reportText.fromFirstOccurrenceOf("[",false,false).upToLastOccurrenceOf("]",false,false);
        if (!json.replaceWithText("{\"operation\":\"convert\",\"cancelled\":false,\"recordings\":["
            + firstRow + "," + firstRow.replace("Tone","Alias") + "]}")
            || !defs.getChildFile("Portable.sfz").replaceWithText(
                "<control> default_path=$sample_dir\n<region> sample=Tone.audio key=60 offset=12\n"
                "<region> sample=Alias.audio key=61 offset=27\n")
            || !bank.replaceWithText(R"xml(<AriaBank vendor="Garritan" product="Personal Orchestra 4">
<AriaProgram id="009" category="Woodwinds" name="Standard/Woodwinds/Portable Flute"><AriaElement path="../../Instruments/Portable.sfz"/></AriaProgram>
</AriaBank>)xml"))
            return fail("NL5 fixture definitions");
        nativegpo::Summary portable;
        result=nativegpo::run({install,wavs,json,output},true,cancelled,done,percent,portable);
        if(result.failed()||portable.candidates!=1||portable.verified!=2)return fail("NL5 complete review fixture");
        const nativeLibrary::Profile fixture{"studio.synthetic.portable", "Portable test", 1, 1, 2, 2};
        const nativeLibrary::AssemblyInputs inputs{portable.directory,portable.report,wavs,json,destination};
        nativeLibrary::AssemblyResult assembled;
        const auto assembly=nativeLibrary::assemble(inputs,fixture,cancelled,done,assembled);
        if(assembly.failed())
        {
            std::fprintf(stderr,"%s\n",assembly.getErrorMessage().toRawUTF8());
            return fail("NL5 assemble portable library");
        }
        if(assembled.recordings!=1||assembled.before!=2*assembled.after||assembled.after!=wav.getSize())
            return fail("NL5 deduplication and storage accounting");
        nativeLibrary::AssemblyResult retry;
        if(nativeLibrary::assemble(inputs,fixture,cancelled,done,retry).wasOk())
            return fail("NL5 refuse overwrite");
        // Verify precise checksum diagnostics without altering the real review.
        {
            const auto auditRoot=sandbox.getChildFile("NL75 checksum diagnostics");
            if(auditRoot.createDirectory().failed())return fail("NL7.5.3 audit fixture directory");
            const auto candidate=auditRoot.getChildFile("Candidate.studiosampler");
            if(!candidate.replaceWithText("original review"))return fail("NL7.5.3 checksum fixture");
            const auto expected=recovery::checksum(candidate,cancelled);
            nativeLibrary::verifyCandidate(auditRoot,candidate,"Test instrument",expected,cancelled);
            if(!candidate.replaceWithText("changed review"))return fail("NL7.5.3 changed fixture");
            const auto actual=recovery::checksum(candidate,cancelled);
            bool diagnosed=false;
            try{nativeLibrary::verifyCandidate(auditRoot,candidate,"Test instrument",expected,cancelled);}
            catch(const std::exception& e){
                const auto message=String::fromUTF8(e.what());
                diagnosed=message.contains("Test instrument")&&message.contains(candidate.getFullPathName())
                    &&message.contains("Expected SHA-256: "+expected)&&message.contains("Actual SHA-256: "+actual);
            }
            if(!diagnosed)return fail("NL7.5.3 identify changed preset and both hashes");
            diagnosed=false;
            try{nativeLibrary::verifyCandidate(auditRoot,auditRoot.getChildFile("Missing.studiosampler"),"Missing",expected,cancelled);}
            catch(const std::exception& e){diagnosed=String::fromUTF8(e.what()).contains("Preset missing, inaccessible or unsafe.");}
            if(!diagnosed)return fail("NL7.5.3 distinguish missing file");
            // Exercise the actual observed 45,276,445-byte size with
            // synthetic XML, no proprietary instrument data in CI.
            const auto large=auditRoot.getChildFile("Large.studiosampler");
            constexpr int64 organBytes=45276445;
            const auto writeLarge=[&](int schema){
                if(large.existsAsFile()&&!large.deleteFile())return false;
                FileOutputStream stream(large);
                if(!stream.openedOk())return false;
                const auto prefix=String("<STUDIO_SAMPLER version=\"")+String(schema)+"\">\n";
                const String suffix="</STUDIO_SAMPLER>";
                // Model the organ's many moderate-sized XML elements rather
                // than a single 45 MB comment (not representative of presets).
                // Distribute padding across exactly 6,916 synthetic regions.
                const std::string open="<ZONE testPadding=\"", close="\"/>\n";
                const std::string padding(8192,'x');
                if(!stream.write(prefix.toRawUTF8(),prefix.getNumBytesAsUTF8()))return false;
                constexpr int regions=6916;
                const auto payload=organBytes-int64(prefix.getNumBytesAsUTF8()+suffix.getNumBytesAsUTF8())
                    -int64(regions)*int64(open.size()+close.size());
                for(int i=0;i<regions;++i){
                    const auto n=payload/regions+(i<payload%regions?1:0);
                    if(n<0||n>int64(padding.size())||!stream.write(open.data(),open.size())
                        ||!stream.write(padding.data(),size_t(n))||!stream.write(close.data(),close.size()))return false;
                }
                if(!stream.write(suffix.toRawUTF8(),suffix.getNumBytesAsUTF8()))return false;
                stream.flush();
                return stream.getStatus().wasOk();
            };
            if(!writeLarge(14)||large.getSize()!=organBytes)return fail("NL7.5.4 large preset fixture");
            std::fprintf(stderr,"NL7.5.4 large preset fixture written; checking SHA-256.\n");
            const auto largeHash=recovery::checksum(large,cancelled);
            nativeLibrary::verifyCandidate(auditRoot,large,"Large native schema",largeHash,cancelled);
            std::fprintf(stderr,"NL7.5.4 large preset checksum passed; parsing expanded XML.\n");
            {
                const auto expanded=nativeLibrary::readPresetXml(large);
                if(expanded->getIntAttribute("version")!=14||expanded->getNumChildElements()!=6916)
                    return fail("NL7.5.4 expanded schema accepts actual organ size");
            }
            std::fprintf(stderr,"NL7.5.4 expanded XML passed; checking legacy rejection.\n");
            if(!writeLarge(13))return fail("NL7.5.4 legacy fixture");
            diagnosed=false;
            try{nativeLibrary::readPresetXml(large);}
            catch(const std::exception& e){diagnosed=String::fromUTF8(e.what()).contains("schema-specific size limit");}
            if(!diagnosed)return fail("NL7.5.4 legacy schema limit retained");
            if(!large.deleteFile())return fail("NL7.5.4 fixture cleanup");
        }
        // GPO5 assembly uses the identical portable preset path, but a
        // separately validated aggregate receipt and report schema.
        {
            const auto g5root=sandbox.getChildFile("NL75 fixture review");
            const auto g5dest=sandbox.getChildFile("NL75 destination");
            const auto g5json=sandbox.getChildFile("NL75 aggregate.json");
            if(!portable.directory.copyDirectoryTo(g5root)||g5dest.createDirectory().failed()
                ||!g5json.replaceWithText("{\"operation\":\"convert\",\"cancelled\":false,\"library_profile\":\"GPO5\","
                    "\"receipt_schema\":\"studio.gpo5.nl72.aggregate.v1\",\"verified_recordings\":2,\"recordings\":["
                    +firstRow+","+firstRow.replace("Tone","Alias")+"]}"))
                return fail("NL7.5 synthetic aggregate fixture");
            const auto g5report=g5root.getChildFile("Translation Report.xml");
            auto report=XmlDocument::parse(g5report);
            if(!report)return fail("NL7.5 review fixture");
            report->setTagName("STUDIO_NL74_REPORT");
            report->setAttribute("translatorRevision","NL7.4.8.1");
            report->setAttribute("reviewCandidatesApproved",1);
            report->setAttribute("conversionReportSha256",recovery::checksum(g5json,cancelled));
            if(!report->writeTo(g5report))return fail("NL7.5 review write");
            const nativeLibrary::Profile g5fixture{"studio.synthetic.gpo5","Portable GPO5 test",1,1,2,2,true};
            const nativeLibrary::AssemblyInputs g5inputs{g5root,g5report,wavs,g5json,g5dest};
            // Explicit ancestor-alias regression, independent of whether
            // the host's temporary directory is itself under /var.
            const auto aliasParent=sandbox.getChildFile("NL75 parent alias");
            std::error_code aliasError;
            std::filesystem::create_directory_symlink(recovery::localPath(nativegpo::canonicalDirectory(sandbox)),
                recovery::localPath(aliasParent),aliasError);
            if(aliasError)return fail("NL7.5 ancestor alias fixture");
            const auto viaAlias=aliasParent.getChildFile(g5root.getFileName());
            auto aliasedInputs=g5inputs;
            aliasedInputs.review=viaAlias;aliasedInputs.report=viaAlias.getChildFile(g5report.getFileName());
            nativeLibrary::canonicalReview(aliasedInputs);
            if(aliasedInputs.review!=nativegpo::canonicalDirectory(g5root)
                ||aliasedInputs.report!=aliasedInputs.review.getChildFile(g5report.getFileName()))
                return fail("NL7.5 canonical report path");
            auto escapedInputs=g5inputs;escapedInputs.report=g5json;
            bool rejectedOutside=false;
            try{nativeLibrary::canonicalReview(escapedInputs);}catch(const std::exception&){rejectedOutside=true;}
            if(!rejectedOutside)return fail("NL7.5 rejects report outside review");
            std::filesystem::remove(recovery::localPath(aliasParent),aliasError);
            if(aliasError)return fail("NL7.5 alias cleanup");
            nativeLibrary::AssemblyResult g5summary;
            String preflightDescription;
            const auto preflight=nativeLibrary::preflightReport(g5report,preflightDescription);
            if(preflight.wasOk()||!preflight.getErrorMessage().contains("candidates: expected 507, found 1")
                ||!preflight.getErrorMessage().contains("verifiedRecordings: expected 14342, found 2")
                ||!preflight.getErrorMessage().contains(g5report.getFullPathName()))
                return fail("NL7.5.2 preflight reports exact selected inventory mismatches");
            auto oldReport=std::make_unique<XmlElement>(*report);
            oldReport->setAttribute("translatorRevision","NL7.4.8");
            oldReport->setAttribute("candidates",506);
            bool rejectedOld=false;
            try{nativeLibrary::validateReviewHeader(*oldReport,nativeLibrary::gpo5,g5report);}
            catch(const std::exception& e){
                const auto message=String::fromUTF8(e.what());
                rejectedOld=message.contains("translatorRevision: expected NL7.4.8.1, found NL7.4.8")
                    &&message.contains("candidates: expected 507, found 506");
            }
            if(!rejectedOld)return fail("NL7.5.2 older report diagnostic");
            if(nativeLibrary::assembleSelected(g5inputs,cancelled,done,g5summary).wasOk())
                return fail("NL7.5 production gate rejects incomplete Standard inventory");
            if(nativeLibrary::assemble(g5inputs,fixture,cancelled,done,g5summary).wasOk())
                return fail("NL7.5 GPO4 profile cannot accept GPO5 report");
            report->setAttribute("reviewCandidatesApproved",0);
            if(!report->writeTo(g5report)||nativeLibrary::assemble(g5inputs,g5fixture,cancelled,done,g5summary).wasOk())
                return fail("NL7.5 rejects unapproved review");
            report->setAttribute("reviewCandidatesApproved",1);
            if(!report->writeTo(g5report))return fail("NL7.5 restore review");
            auto g5result=nativeLibrary::assemble(g5inputs,g5fixture,cancelled,done,g5summary);
            if(g5result.failed()){
                std::fprintf(stderr,"%s\n",g5result.getErrorMessage().toRawUTF8());
                return fail("NL7.5 GPO5 portable assembly");
            }
            if(g5summary.recordings!=1||g5summary.programs!=1||g5summary.regions!=2||g5summary.sourceRecordings!=2
                ||g5summary.before!=2*g5summary.after
                ||!nativeLibrary::verify(g5summary.root,cancelled,done))
                return fail("NL7.5 portable GPO5 integrity and deduplication");
            if(nativeLibrary::gpo5Family("Standard/05 Keyboards/Concert Pianos/Concert D Grand Piano","")!="Keyboards"
                ||nativeLibrary::gpo5Family("Standard/10 Garritan Orchestral Strings/Violins","")!="Garritan Orchestral Strings"
                ||nativeLibrary::gpo5Family("Standard/09 Choir/Tenors","")!="Choir"
                ||nativeLibrary::gpo5Family("Standard/06 Pipe Organ/Full Organ","")!="Pipe Organs"
                ||!library::families().contains("Garritan Orchestral Strings"))
                return fail("NL7.5 authored family hierarchy");
            std::puts("NL7.5 GPO5 review gate, aggregate receipt, portable pool and hierarchy passed.");
        }
        const auto closedInputs = sandbox.getChildFile("NL5 archived inputs");
        if(closedInputs.createDirectory().failed()
            || !wavs.moveFileTo(closedInputs.getChildFile("wav"))
            || !portable.directory.moveFileTo(closedInputs.getChildFile("review"))
            || !install.moveFileTo(closedInputs.getChildFile("installation")))
            return fail("NL5 disconnect source folders");
        library::Catalog registrations;
        registrations.roots.add(assembled.root.getFullPathName());
        String message;
        if(library::scan(registrations,cancelled,done,message).failed()||registrations.entries.size()!=1
           ||!registrations.entries[0].available||registrations.entries[0].family!="Woodwinds")
            return fail("NL5 verified registration");
        const auto old=registrations.entries[0].source;
        const auto stableId=registrations.entries[0].key();
        registrations.entries[0].favorite=true;
        const auto relocated=sandbox.getChildFile("Relocated portable library");
        if(!assembled.root.moveFileTo(relocated))return fail("NL5 move library");
        if(library::scan(registrations,cancelled,done,message).failed()||registrations.entries[0].available)
            return fail("NL5 offline status");
        registrations.roots.add(relocated.getFullPathName());
        if(library::scan(registrations,cancelled,done,message).failed()||registrations.roots.size()!=1
            ||registrations.entries.size()!=1||registrations.entries[0].key()!=stableId||!registrations.entries[0].favorite)
            return fail("NL5 relink stable identity and favorites");
        const auto registrationFile=sandbox.getChildFile("NL5 Catalog.xml");
        registrations.entries[0].comparisonSignature=recovery::digest("test verified definition");
        registrations.entries[0].comparisonPresetHash=recovery::checksum(registrations.entries[0].source,cancelled);
        library::Catalog persisted;
        if(library::save(registrations,registrationFile).failed()
            ||library::read(registrationFile,persisted).failed()||persisted.entries.size()!=1
            ||persisted.entries[0].key()!=stableId
            ||persisted.entries[0].comparisonSignature!=registrations.entries[0].comparisonSignature
            ||persisted.entries[0].comparisonPresetHash!=registrations.entries[0].comparisonPresetHash)
            return fail("NL5 registration persistence including comparison evidence");
        sampler::Instrument reopenedPortable;
        if(sampler::Plugin::preparePreset(persisted.entries[0].source,{},reopenedPortable).failed()
            ||reopenedPortable.zones.size()!=2 || reopenedPortable.zones[0].file!=reopenedPortable.zones[1].file
            ||reopenedPortable.zones[0].mapping.sample!=reopenedPortable.zones[1].mapping.sample
            ||!reopenedPortable.zones[0].mapping.sample
            ||reopenedPortable.zones[0].mapping.start!=12||reopenedPortable.zones[1].mapping.start!=27)
            return fail("NL5 relative references, shared sample memory and original offsets");
        if(library::registeredInstrumentRoot(fixture.id,reopenedPortable.sourceInstrument,registrationFile)!=relocated
            ||library::relocatedRecording(relocated,old.getSiblingFile("Samples").getChildFile(hash+".wav"))
                !=reopenedPortable.zones[0].file)
            return fail("NL5 saved project recording relocation");
        auto editedProjectInstrument = reopenedPortable;
        for(auto& zone:editedProjectInstrument.zones)
            zone.file=old.getSiblingFile("Samples").getChildFile(hash+".wav");
        editedProjectInstrument.zones[0].mapping.start=16;
        sampler::Instrument restoredProjectInstrument;
        if(sampler::readProjectInstrumentDocument(sampler::instrumentDocument(editedProjectInstrument,{}),{},
            restoredProjectInstrument,registrationFile).failed() || restoredProjectInstrument.zones.size()!=2
            || restoredProjectInstrument.zones[0].file!=reopenedPortable.zones[0].file
            || restoredProjectInstrument.zones[0].mapping.start!=16)
            return fail("NL5 retain project edits when resolving relocated recordings");
        auto removed=persisted;
        library::unregisterFolder(removed,relocated);
        if(!removed.roots.isEmpty()||!removed.entries.empty()||!persisted.entries[0].source.existsAsFile())
            return fail("NL5 removal leaves recordings and presets in place");
        const auto duplicate=sandbox.getChildFile("Duplicate portable library");
        if(!relocated.copyDirectoryTo(duplicate))return fail("NL5 duplicate fixture");
        persisted.roots.add(duplicate.getFullPathName());
        if(library::scan(persisted,cancelled,done,message).wasOk())return fail("NL5 duplicate live registration");
        persisted.roots.removeString(duplicate.getFullPathName());
        const auto poolFile=reopenedPortable.zones[0].file;
        if(!poolFile.deleteFile()||library::scan(persisted,cancelled,done,message).wasOk())
            return fail("NL5 missing recording rejected");
        if(!duplicate.getChildFile("Samples").getChildFile(hash+".wav").copyFileTo(poolFile)
            || !poolFile.appendText("changed")||library::scan(persisted,cancelled,done,message).wasOk())
            return fail("NL5 altered recording rejected");
        library::Catalog invalidPreset;
        invalidPreset.roots.add(duplicate.getFullPathName());
        if(!duplicate.getChildFile(persisted.entries[0].source.getFileName()).appendText("altered")
            || library::scan(invalidPreset,cancelled,done,message).wasOk())
            return fail("NL5 altered portable preset rejected");
        const auto cancelledDestination=sandbox.getChildFile("Cancelled assembly");
        if(cancelledDestination.createDirectory().failed())return fail("NL5 cancel fixture");
        cancelled=true;
        if(nativeLibrary::assemble({portable.directory,portable.report,wavs,json,cancelledDestination},
                                   fixture,cancelled,done,retry).wasOk()
            ||cancelledDestination.getNumberOfChildFiles(File::findFilesAndDirectories)!=0)
            return fail("NL5 cancelled staging");
        std::puts("NL5 synthetic assembly, deduplication, registration, relocation and integrity checks passed.");
        // The relocation test deliberately moved these source directories.
        // Restore them before checking pre-cancellation and the next fixture.
        if(!closedInputs.getChildFile("wav").moveFileTo(wavs)
            ||!closedInputs.getChildFile("installation").moveFileTo(install))
            return fail("Restore source roots after NL5 relocation fixture");
        nativegpo::Summary stopped;cancelled=true;
        if(nativegpo::run({install,wavs,json,output},true,cancelled,done,percent,stopped).wasOk()||stopped.directory!=File())return fail("NL4 pre-cancellation");
        std::puts("NL4: Standard-only enumeration, case resolution, bank macros, SHA checks, strict/review separation, native preset reopen and cancellation passed.");
        // NL7.4 runs the real translator against synthetic GPO5 source and
        // an aggregate-shaped receipt. No privately owned definitions or audio.
        cancelled=false;done=0;
        const auto nested=defs.getChildFile("Nested");
        if(nested.createDirectory().failed()
            ||!nested.getChildFile("Part.sfz").replaceWithText("#include \"Leaf.sfz\"\n")
            ||!defs.getChildFile("Leaf.sfz").replaceWithText("<region> sample=$B_one.audio key=C4 offset_oncc64=128 offset_cc135=16 offset_oncc260=256 volume=22.1\n")
            ||!defs.getChildFile("Gpo5.sfz").replaceWithText("#define $B Tone\n<control> default_path=$sample_dir set_cc64=32 set_cc260=48\n#include \"Nested/Part.sfz\"\n")
            ||!wav.copyFileTo(wavs.getChildFile("Tone_one.wav"))
            ||!bank.replaceWithText(R"xml(<AriaBank vendor="Garritan" product="Personal Orchestra 5">
<Define name="$sample_dir" value="$Banks/Standard/sample_dir"/>
<AriaProgram name="Standard/Test/Native GPO5"><AriaElement path="../../Instruments/Gpo5.sfz"/></AriaProgram>
<AriaProgram name="Standard/Test/Blocked"><AriaElement path="../../Instruments/Unresolved.sfz"/></AriaProgram>
</AriaBank>)xml")
            ||!json.replaceWithText(reportText.replace("\"recordings\":[","\"library_profile\":\"GPO5\",\"receipt_schema\":\"studio.gpo5.nl72.aggregate.v1\",\"verified_recordings\":1,\"recordings\":[")
                .replace("Tone.audio","Tone_one.audio").replace("Tone.wav","Tone_one.wav")))
            return fail("NL7.4 synthetic translation fixture");
        nativegpo::Summary gpo5;
        const auto gpo5Result=nativegpo::run({install,wavs,json,output},true,cancelled,done,percent,gpo5);
        if(gpo5Result.failed()||gpo5.programs!=2||gpo5.candidates!=1||gpo5.blocked!=1||gpo5.verified!=1){
            std::fprintf(stderr,"NL7.4: %s\n%s\n",gpo5Result.getErrorMessage().toRawUTF8(),gpo5.report.loadFileAsString().toRawUTF8());
            return fail("NL7.4 scoped review");
        }
        const auto gpo5Presets=gpo5.directory.findChildFiles(File::findFiles,false,"*.studiosampler");
        sampler::Instrument gpo5Loaded;
        const auto gpo5Report=XmlDocument::parse(gpo5.report);
        if(gpo5Presets.size()!=1||!gpo5Report||!gpo5Report->hasTagName("STUDIO_NL74_REPORT")
            ||sampler::Plugin::preparePreset(gpo5Presets[0],{},gpo5Loaded).failed()
            ||gpo5Loaded.sourceLibrary!="GPO5 Standard - NL7.4 review"
            ||!gpo5Loaded.sourceInstrument.endsWith(":Standard/Test/Native GPO5")
            ||gpo5Loaded.zones.size()!=1||gpo5Loaded.zones[0].mapping.offsetController!=64
            ||gpo5Loaded.zones[0].mapping.offsetDepth!=128||gpo5Loaded.zones[0].mapping.offsetDefault!=32
            ||gpo5Loaded.zones[0].mapping.randomOffsetDepth!=16||gpo5Loaded.zones[0].mapping.sourceOffsetDepth!=256
            ||gpo5Loaded.zones[0].mapping.sourceOffsetDefault!=48||gpo5Loaded.settings.sourceOffsetOverride!=-1
            ||std::abs(gpo5Loaded.zones[0].mapping.gainDb-12.f)>.001f
            ||std::abs(gpo5Loaded.zones[0].mapping.sfz.sourceGainDb-10.1f)>.001f
            ||std::abs(gpo5Loaded.settings.gainDb+10.1f)>.001f)
            return fail("NL7.4 preset identity and offset round trip");
        gpo5Loaded.settings.sourceOffsetOverride=100;
        sampler::Instrument offsetReopened;
        if(sampler::readInstrumentDocument(sampler::instrumentDocument(gpo5Loaded,{}),{},offsetReopened).failed()
            ||offsetReopened.settings.sourceOffsetOverride!=100||offsetReopened.zones[0].mapping.sourceOffsetDefault!=48)
            return fail("NL7.4.3 instrument Offset override roundtrip");
        std::puts("NL7.4.3: scoped GPO5 review, nested includes, triple offset routes and preset roundtrip.");
    }
    {
        const auto bank=sandbox.getChildFile("Synthetic ordered bank.xml");
        if(!bank.replaceWithText(R"xml(<AriaBank vendor="Garritan" product="Personal Orchestra 5">
<Define name="$layout" value="first"/>
<AriaProgram name="Standard/First"><AriaElement path="first.sfz"/></AriaProgram>
<Define name="$layout" value="second"/>
<AriaProgram name="Standard/Second"><AriaElement path="second.sfz"><Define name="$layout" value="override"/></AriaElement></AriaProgram>
</AriaBank>)xml"))return fail("NL7.3 ordered bank fixture");
        const auto programs=recovery::readBank(bank,true,recovery::BankProfile::gpo5Standard);
        if(programs.size()!=2||programs[0].id!="Standard/First"||programs[1].id!="Standard/Second"
            ||programs[0].macros.at("$layout")!="first"||programs[1].macros.at("$layout")!="override")
            return fail("NL7.3 ordered bank and override");
    }
    {
        const auto bank=sandbox.getChildFile("Synthetic GOS bank.xml");
        const auto xml=String(R"xml(<AriaBank vendor="Garritan" product="Orchestral Strings">
<Define name="$layout" value="first"/>
<Define name="$midi_legato" value="<midi> type=synthetic"/>
<AriaProgram name="Strings/Long & Soft" gui="panel.xml"><AriaElement path="first.sfz"/></AriaProgram>
<AriaProgram name="Strings/Long &amp; Soft" gui="panel.xml"><AriaElement path="first.sfz"/></AriaProgram>
<Define name="$layout" value="second"/>
<AriaProgram name="Strings/Short"><AriaElement path="short.sfz"><Define name="$layout" value="override"/></AriaElement></AriaProgram>
</AriaBank>)xml");
        if(!bank.replaceWithText(xml))return fail("GOS4 bank fixture");
        const auto programs=recovery::readBank(bank,true,recovery::BankProfile::gosStandard);
        if(programs.size()!=2||programs[0].id!="Strings/Long & Soft"||programs[0].registrations!=2
            ||programs[0].macros.at("$layout")!="first"||programs[0].macros.at("$midi_legato")!="<midi> type=synthetic"
            ||programs[1].macros.at("$layout")!="override"||programs[1].registrations!=1)
            return fail("GOS4 bank normalization and duplicate provenance");
        bool rejected=false;
        if(!bank.replaceWithText(xml.replace("path=\"first.sfz\"/></AriaProgram>\n<Define","path=\"different.sfz\"/></AriaProgram>\n<Define")))
            return fail("GOS4 conflicting bank fixture");
        try{(void)recovery::readBank(bank,true,recovery::BankProfile::gosStandard);}
        catch(const std::runtime_error&){rejected=true;}
        if(!rejected)return fail("GOS4 conflicting duplicate must fail");
        rejected=false;
        if(!bank.replaceWithText(xml.replace("Orchestral Strings","Personal Orchestra 5")))return fail("GOS4 wrong product fixture");
        try{(void)recovery::readBank(bank,true,recovery::BankProfile::gosStandard);}
        catch(const std::runtime_error&){rejected=true;}
        if(!rejected)return fail("GOS4 wrong product must fail");
        std::puts("GOS4: scoped bank normalization, ordered definitions and duplicate provenance.");
    }
    {
        // GOS4.5 pilot selection is tested independently of privately owned WAVs.
        const std::array<std::pair<const char*,const char*>,7> expected{{
            {"Violins 1/Violins 1 Long Bows/Violins 1 SusV","../../Instruments/Violins 1/1st Vln SusV.sfz"},
            {"Violins 1/Violins 1 Additional Techniques/Violins 1 Trills Half","../../Instruments/Violins 1/1st Vln Trills_Half.sfz"},
            {"Violins 1/Violins 1 Additional Techniques/Violins 1 Trills Whole","../../Instruments/Violins 1/1st Vln Trills_Whole.sfz"},
            {"Basses/Basses Lite/Basses Sus Lite Looped","../../Instruments/Basses/Basses Lite Sus.sfz"},
            {"Violins 1/Violins 1 Short Bows/Violins 1 Sul Tasto Alt 9","../../Instruments/Violins 1/Violins 1 Round Robin alt bow emulation 9 robins.sfz"},
            {"Full Strings/Full Strings Long/Full Strings Gentle 2","../../Instruments/Ashif Hollywood Strings/Full Strings Gentle 2.sfz"},
            {"Combos/Violins and Cellos Rich","../../Instruments/Combos/Violins and Cellos.sfz"}
        }};
        std::vector<nativegpo::Program> entries;
        for(const auto& [name,path]:expected){
            nativegpo::Program p;p.entry.name=name;p.entry.path=path;entries.push_back(p);
        }
        nativegpo::Program other;other.entry.name="Unselected";entries.push_back(other);
        std::reverse(entries.begin(),entries.end());
        const auto pilot=nativegpo::selectGosPilot(entries);
        if(pilot.size()!=expected.size())return fail("GOS4.5 exact pilot count");
        for(std::size_t i=0;i<pilot.size();++i)
            if(pilot[i].entry.name!=expected[i].first)return fail("GOS4.5 deterministic pilot order");
        auto rejects=[](const auto& rows){
            try{(void)nativegpo::selectGosPilot(rows);return false;}
            catch(const std::exception&){return true;}
        };
        auto missing=entries;missing.pop_back();
        auto duplicate=entries;duplicate.push_back(entries.back());
        auto wrong=entries;wrong.back().entry.path="../../Instruments/Wrong.sfz";
        if(!rejects(missing)||!rejects(duplicate)||!rejects(wrong))
            return fail("GOS4.5 missing, duplicate or changed pilot identity rejection");
        std::puts("GOS4.5: seven exact pilot identities, deterministic ordering and fail-closed selection.");
    }
    {
        const auto install=sandbox.getChildFile("Synthetic standalone GOS");
        const auto defs=install.getChildFile("Instruments");
        const auto banks=install.getChildFile("Banks").getChildFile("Standard");
        const auto wavs=sandbox.getChildFile("Synthetic GOS WAVs");
        const auto output=sandbox.getChildFile("Synthetic GOS Review");
        if(defs.createDirectory().failed()||banks.createDirectory().failed()||wavs.createDirectory().failed()
            ||output.createDirectory().failed()||!sample.copyFileTo(wavs.getChildFile("Tone.wav"))
            ||!defs.getChildFile("Good.sfz").replaceWithText("<control> default_path=$sample_dir set_cc104=127 set_cc17=64 set_cc20=10\n<region> key=60 sample=tone.WAV sw_lokey=24 sw_hikey=24 sw_default=24 sw_lolast=24 sw_hilast=24 sw_last=24 locc104=64 hicc104=127 pan_law=balance ampeg_attack_oncc20=1 lfo06_wave=1 lfo06_freq=5 lfo06_freq_oncc17=6.3 lfo06_pitch_oncc129=3\n")
            ||!defs.getChildFile("Missing.sfz").replaceWithText("<control> default_path=$sample_dir\n<region> key=60 sample=absent.wav\n")
            ||!banks.getChildFile("GOS.bank.xml").replaceWithText(R"xml(<AriaBank vendor="Garritan" product="Orchestral Strings">
<AriaProgram name="Strings/Good"><AriaElement path="../../Instruments/Good.sfz"/></AriaProgram>
<AriaProgram name="Strings/Good"><AriaElement path="../../Instruments/Good.sfz"/></AriaProgram>
<AriaProgram name="Strings/Missing"><AriaElement path="../../Instruments/Missing.sfz"/></AriaProgram>
</AriaBank>)xml"))return fail("GOS4.3 review fixture");
        std::atomic<bool> abort{false};std::atomic<int> processed{0},pct{0};
        nativegpo::Summary result;
        const auto converted=nativegpo::run({install,wavs,File(),output,true},true,abort,processed,pct,result);
        if(converted.failed()||result.programs!=2||result.candidates!=1||result.blocked!=1||result.verified!=1){
            std::fprintf(stderr,"GOS4.3: %s\n%s\n",converted.getErrorMessage().toRawUTF8(),result.report.loadFileAsString().toRawUTF8());
            return fail("GOS4.3 review conversion");
        }
        const auto report=XmlDocument::parse(result.report);
        const auto presets=result.directory.findChildFiles(File::findFiles,false,"*.studiosampler");
        sampler::Instrument reopened;
        if(!report||!report->hasTagName("STUDIO_GOS4_REPORT")||presets.size()!=1)
            return fail("GOS4.3 review report schema or preset count");
        const auto loaded=sampler::Plugin::preparePreset(presets[0],{},reopened);
        if(loaded.failed()){
            std::fprintf(stderr,"GOS4.3 preset reload: %s\n",loaded.getErrorMessage().toRawUTF8());
            return fail("GOS4.3 native preset reload");
        }
        if(reopened.zones.size()!=1||reopened.sourceLibrary!="GOS - GOS4 review"
            ||!reopened.sourceInstrument.endsWith(":Strings/Good"))
            return fail("GOS4.3 reopened zone count or source identity");
        const auto& zone=reopened.zones[0];
        const auto xml=XmlDocument::parse(presets[0]);
        if(!xml||xml->getIntAttribute("version")!=21||reopened.groups.size()!=1)
            return fail("GOS4.4 authored gate schema");
        const auto& g=reopened.groups[0].playback;
        if(g.trigger!=sampler::GroupTrigger::keyswitch||g.key!=24||g.keyHigh!=24
            ||g.extraCcCount!=1||g.extraCc[0].controller!=104||g.extraCc[0].initial!=127)
            return fail("GOS4.4 redundant switch and CC104 default roundtrip");
        const auto& mod=zone.mapping.sfz.mod;
        const auto route=[&](int source,int target,float depth,int initial){
            return std::any_of(mod.routes.begin(),mod.routes.begin()+mod.count,[&](const auto& r){
                return r.source==source&&r.target==target&&std::abs(r.depth-depth)<.0001f&&r.initial==initial;
            });
        };
        if(!mod.active||!mod.lfos[0].enabled||!route(20,sampler::modAttack,1,10)
            ||!route(17,sampler::lfoParam(0,0),6.3f,64)||!route(129,sampler::lfoParam(0,1),3,0))
            return fail("GOS4.4 envelope and pressure vibrato routes roundtrip");
        // The translator canonicalizes roots. macOS temporary paths may have
        // /var versus /private/var spellings for the same original recording.
        std::error_code pathError;
        if(!std::filesystem::equivalent(recovery::localPath(zone.file),
                recovery::localPath(wavs.getChildFile("Tone.wav")),pathError)||pathError){
            std::fprintf(stderr,"GOS4.3 reopened path: %s; expected: %s\n",
                zone.file.getFullPathName().toRawUTF8(),wavs.getChildFile("Tone.wav").getFullPathName().toRawUTF8());
            return fail("GOS4.3 reopened original recording identity");
        }
        if(!zone.mapping.sample||zone.problem.isNotEmpty()||zone.mapping.sample->frameCount()!=4800
            ||zone.mapping.sample->rate!=48000||zone.mapping.sample->left.empty()
            ||std::abs(zone.mapping.sample->left.front()-0.25f)>0.0001f)
            return fail("GOS4.3 reopened decoded sample, length, rate or signal");
        std::puts("GOS4.3: standalone bank, local verified WAV, case resolution, blocked missing sample and native preset roundtrip.");
        // U2.8: original GOS gate defaults must survive new sampler authoring.
        {
            auto combined = reopened;
            combined.settings.modWheelDepthDb = 18.f;
            const auto combinedFile = sandbox.getChildFile("GOS gate and sampler dynamics.studiosampler");
            sampler::Instrument combinedReopened;
            if (sampler::Plugin::writeConvertedPreset(combined, combinedFile).failed()
                || sampler::Plugin::preparePreset(combinedFile, {}, combinedReopened).failed()
                || combinedReopened.groups.size()!=1
                || combinedReopened.groups[0].playback.extraCc[0].initial!=127
                || combinedReopened.settings.modWheelDepthDb!=18.f)
                return fail("U2.8 native gate defaults and sampler dynamics coexist");
        }
        // GOS7/8 use the existing sampler and preserve two authored source
        // paths even when both WAVs are byte-identical.
        const auto dest=sandbox.getChildFile("GOS portable destination");
        if(dest.createDirectory().failed()||!sample.copyFileTo(wavs.getChildFile("Alias.wav"))
            ||!defs.getChildFile("Good.sfz").replaceWithText("<control> default_path=$sample_dir\n<region> key=60 sample=tone.WAV\n<region> key=61 sample=Alias.wav\n")
            ||!banks.getChildFile("GOS.bank.xml").replaceWithText(R"xml(<AriaBank vendor="Garritan" product="Orchestral Strings">
<AriaProgram name="Violins 1/Sustains/Good"><AriaElement path="../../Instruments/Good.sfz"/></AriaProgram>
</AriaBank>)xml"))return fail("GOS7 assembly fixture");
        nativegpo::Summary full;
        const auto rerun=nativegpo::run({install,wavs,File(),output,true},true,abort,processed,pct,full);
        if(rerun.failed()||full.candidates!=1||full.blocked!=0||full.verified!=2)return fail("GOS7 complete review fixture");
        const nativeLibrary::Profile fixture{"studio.synthetic.gos","Portable GOS test",1,1,2,2,false,true};
        const nativeLibrary::AssemblyInputs inputs{full.directory,full.report,wavs,File(),dest};
        nativeLibrary::AssemblyResult assembled;
        if(nativeLibrary::assembleSelected(inputs,abort,processed,assembled).wasOk())
            return fail("GOS7 rejects partial production inventory");
        const auto assembledResult=nativeLibrary::assemble(inputs,fixture,abort,processed,assembled);
        if(assembledResult.failed()){
            std::fprintf(stderr,"%s\n",assembledResult.getErrorMessage().toRawUTF8());
            return fail("GOS7 portable assembly");
        }
        if(assembled.recordings!=2||assembled.before!=assembled.after||assembled.after!=2*sample.getSize()
            ||assembled.root.getChildFile("Samples").getNumberOfChildFiles(File::findFiles)!=2)
            return fail("GOS7 preserves distinct source WAVs");
        library::Catalog registrations;
        registrations.roots.add(assembled.root.getFullPathName());
        String message;
        if(library::scan(registrations,abort,processed,message).failed()||registrations.entries.size()!=1
            ||registrations.entries[0].hierarchy!="Violins 1/Sustains/Good"
            ||registrations.entries[0].family!="Garritan Orchestral Strings"
            ||library::packageLabel(nativeLibrary::gos.id)!="GOS")
            return fail("GOS8 verified registration and bank hierarchy");
        sampler::Instrument portable;
        if(sampler::Plugin::preparePreset(registrations.entries[0].source,{},portable).failed()
            ||portable.zones.size()!=2||portable.zones[0].file==portable.zones[1].file
            ||!portable.zones[0].mapping.sample||!portable.zones[1].mapping.sample
            ||!library::isPoolRecording(portable.zones[0].file))
            return fail("GOS8 separate portable sampler paths");
        const auto moved=sandbox.getChildFile("Relocated GOS fixture");
        const auto original=portable.zones[0].file;
        if(!assembled.root.moveFileTo(moved)||library::relocatedRecording(moved,original)==File())
            return fail("GOS8 relocation");
        registrations.roots.add(moved.getFullPathName());
        if(library::scan(registrations,abort,processed,message).failed()||registrations.entries.size()!=1
            ||!registrations.entries[0].available)
            return fail("GOS8 relocated registration");
        if(!library::relocatedRecording(moved,original).appendText("changed")
            ||library::scan(registrations,abort,processed,message).wasOk())
            return fail("GOS8 altered recording rejected");
        std::puts("GOS7/8: distinct source paths, portable assembly, registration and relocation.");
    }
    {
        const auto offsetSource=sandbox.getChildFile("Offset.sfz");
        const auto region=String("<region> key=60 offset=16 offset_oncc64=128 sample=")
            +sample.getRelativePathFrom(sandbox)+"\n";
        sampler::Instrument offsetInstrument;
        String report;
        if(!offsetSource.replaceWithText("<control> set_cc64=32\n"+region)
            ||sampler::Plugin::prepareSfz(offsetSource,{},offsetInstrument,report).failed()
            ||offsetInstrument.zones.size()!=1
            ||offsetInstrument.zones[0].mapping.offsetController!=64
            ||offsetInstrument.zones[0].mapping.offsetDepth!=128
            ||offsetInstrument.zones[0].mapping.offsetDefault!=32)
            return fail("NL7.3 authored SFZ offset");
        // Synthetic long recording: combined physical CC and random source,
        // including a trigger start beyond the legacy 32,768-frame prefix.
        const auto longWav=sandbox.getChildFile("LongOffset.wav");
        {
            std::unique_ptr<OutputStream> stream=longWav.createOutputStream();
            WavAudioFormat format;
            auto writer=format.createWriterFor(stream,AudioFormatWriterOptions().withSampleRate(48000).withNumChannels(1).withBitsPerSample(16));
            AudioBuffer<float> audio(1,200000);audio.clear();
            if(!writer||!writer->writeFromAudioSampleBuffer(audio,0,audio.getNumSamples()))return fail("NL7.4.2 long fixture");
        }
        const auto combined=String("<region> key=60 offset=16 offset_oncc119=20000 offset_cc135=50000 sample=")+longWav.getFileName()+"\n";
        sampler::Instrument expanded;
        if(!offsetSource.replaceWithText(combined)||sampler::Plugin::prepareSfz(offsetSource,{},expanded,report).failed()
            ||expanded.zones.size()!=1)return fail("NL7.4.2 combined offset import");
        const auto& mapping=expanded.zones[0].mapping;
        if(mapping.offsetController!=119||mapping.offsetDepth!=20000||mapping.randomOffsetDepth!=50000
            ||!mapping.sample||!mapping.sample->stream||mapping.sample->left.size()<70017
            ||mapping.sample->left.size()>=200000||!sampler::validStartRange(mapping))
            return fail("NL7.4.2 immutable offset prefix");
        // Same sample, different maximum offsets: the planned import uses
        // a single immutable prefix, not two charged sample objects.
        sampler::Plugin::SfzRecovery planned;
        planned.allowPartial=true;planned.controllerOffsets=true;
        planned.planOffsetPreloads=true;planned.compactStreaming=true;
        planned.permits=[](const File&){return true;};
        planned.installSample=[](const File& f,File& installed){installed=f;return Result::ok();};
        sampler::Instrument dense;
        const auto small=String("<region> key=61 offset_oncc119=128 sample=")+longWav.getFileName()+"\n";
        if(!offsetSource.replaceWithText(small+combined)
            ||sampler::Plugin::prepareSfz(offsetSource,{},dense,report,nullptr,nullptr,&planned).failed()
            ||dense.zones.size()!=2||!dense.zones[0].mapping.sample||!dense.zones[1].mapping.sample
            ||dense.zones[0].mapping.sample!=dense.zones[1].mapping.sample
            ||dense.zones[0].mapping.sample->left.size()<70017||!dense.compactStreaming)
            return fail("NL7.4.5 shared maximum prefix");
        // JABB5.1: both authored zero-amplitude choke modes survive import.
        // Reuse compact layout with a long sample and a static offset.
        {
            sampler::Plugin::SfzRecovery jabb;
            jabb.allowPartial=true;jabb.jabbReviewed=true;jabb.compactStreaming=true;
            jabb.permits=[](const File&){return true;};
            jabb.installSample=[](const File& f,File& installed){installed=f;return Result::ok();};
            const auto cymbalSource=String("<region> key=60 group=2 off_by=3 off_mode=fast sample=")+longWav.getFileName()+"\n"
                +"<region> key=61 group=3 off_by=2 off_mode=fast group_amplitude=0 offset=16 sample="+longWav.getFileName()+"\n"
                +"<region> key=62 group=3 off_by=2 off_mode=normal ampeg_release=0.2 group_amplitude=0 sample="+longWav.getFileName()+"\n";
            sampler::Instrument cymbals;
            if(!offsetSource.replaceWithText(cymbalSource)
                ||sampler::Plugin::prepareSfz(offsetSource,{},cymbals,report,nullptr,nullptr,&jabb).failed()
                ||cymbals.zones.size()!=3||!cymbals.compactStreaming)
                return fail("JABB5.1 fast/normal choke import");
            const auto& a=cymbals.zones[0].mapping;
            const auto& b=cymbals.zones[1].mapping;
            const auto& c=cymbals.zones[2].mapping;
            if(a.silentTrigger||!b.silentTrigger||!c.silentTrigger
                ||std::abs(b.chokeSeconds-.01f)>1.e-6f||std::abs(c.chokeSeconds-.2f)>1.e-6f
                ||!a.sample||!a.sample->stream||a.sample->stream->framesPerPage()!=4096
                ||a.sample!=b.sample||b.sample!=c.sample)
                return fail("JABB5.1 silent choke and compact sample mapping");
            sampler::Instrument reopened;
            const auto doc=sampler::instrumentDocument(cymbals,{});
            if(sampler::readInstrumentDocument(doc,{},reopened).failed()
                ||!reopened.compactStreaming||reopened.zones.size()!=3
                ||!reopened.zones[1].mapping.silentTrigger
                ||!reopened.zones[2].mapping.silentTrigger)
                return fail("JABB5.1 compact silent trigger preset roundtrip");
        }
        // Exact common range plus different overlapping splits: the entire
        // scope covers the same keys in both positions. Nothing is deleted.
        const auto rrLine=[&](int position,int low,int high){
            return String("<region> seq_length=2 seq_position=")+String(position)
                +" lokey="+String(low)+" hikey="+String(high)+" sample="+longWav.getFileName()+"\n";
        };
        const auto rr=rrLine(1,60,60)+rrLine(2,60,60)+rrLine(1,60,62)+rrLine(2,61,62);
        if(!offsetSource.replaceWithText(rr)
            ||sampler::Plugin::prepareSfz(offsetSource,{},dense,report,nullptr,nullptr,&planned).wasOk())
            return fail("NL7.4.5 legacy coverage policy remains strict");
        planned.mergeCompleteSequenceScopes=true;
        if(sampler::Plugin::prepareSfz(offsetSource,{},dense,report,nullptr,nullptr,&planned).failed()
            ||dense.zones.size()!=4||!report.contains("overlapping complete and fragmented"))
            return fail("NL7.4.5 whole sequence scope coverage");
        for(const auto& entry:dense.zones)
            if(entry.mapping.group!=dense.zones.front().mapping.group||entry.mapping.sequenceLength!=2)
                return fail("NL7.4.5 preserve sequence position mapping");
        if(!offsetSource.replaceWithText(rrLine(1,60,60)+rrLine(2,60,60)+rrLine(1,60,63)+rrLine(2,61,62))
            ||sampler::Plugin::prepareSfz(offsetSource,{},dense,report,nullptr,nullptr,&planned).wasOk())
            return fail("NL7.4.5 genuine coverage gap remains blocked");
        // Synthetic equivalent of the choir comment defect. The authored
        // polyphony is uniform; omitted sampleless regions previously made
        // the count look mixed. Restore precisely two complementary regions.
        {
            sampler::Plugin::SfzRecovery choir;
            choir.allowPartial=true;choir.controllerOffsets=true;
            choir.permits=[](const File&){return true;};
            choir.installSample=[](const File& f,File& installed){installed=f;return Result::ok();};
            const auto incomplete=String("<global> polyphony=128\n")
                +"<group> locc64=0 hicc64=64\n"
                +"<region> key=58 loop_mode=loop_continuous loop_start=10000 // hidden synthetic fields\n"
                +"<region> key=59 sample="+longWav.getFileName()+"\n"
                +"<group> locc64=65 hicc64=127\n"
                +"<region> key=58 loop_mode=loop_continuous loop_start=10000 // hidden synthetic fields\n"
                +"<region> key=59 sample="+longWav.getFileName()+"\n";
            sampler::Instrument repaired;
            if(!offsetSource.replaceWithText(incomplete)
                ||sampler::Plugin::prepareSfz(offsetSource,{},repaired,report,nullptr,nullptr,&choir).wasOk())
                return fail("NL7.4.6 unverified sampleless regions remain blocked");
            choir.reviewSourceRepair=[&](sfz::Document& d){
                return nativegpo::restoreReviewedChoirRegion(d,recovery::localPath(offsetSource),
                    recovery::localPath(longWav),longWav.getFileName().toStdString(),58,10000,100000,128);
            };
            const auto choirResult=sampler::Plugin::prepareSfz(offsetSource,{},repaired,report,nullptr,nullptr,&choir);
            if(choirResult.failed()||repaired.zones.size()!=4||repaired.settings.polyphony!=128
                ||!report.contains("0 unavailable | 0 omitted")){
                std::fprintf(stderr,"NL7.4.6 choir result: %s\n%s\n",choirResult.getErrorMessage().toRawUTF8(),report.toRawUTF8());
                return fail("NL7.4.6 repaired choir and uniform polyphony");
            }
            int restored=0;
            for(const auto& entry:repaired.zones){
                const auto& z=entry.mapping;
                if(z.root!=58)continue;
                if(!z.sample||!z.loop||z.loopStart!=10000||z.loopEnd!=100001)
                    return fail("NL7.4.6 exact loop bounds");
                ++restored;
            }
            if(restored!=2)return fail("NL7.4.6 restore both regions");
            sampler::Instrument choirReopened;
            const auto choirPreset=sandbox.getChildFile("ChoirReview.studiosampler");
            if(sampler::Plugin::writeConvertedPreset(repaired,choirPreset).failed()
                ||sampler::Plugin::preparePreset(choirPreset,{},choirReopened).failed()
                ||choirReopened.zones.size()!=4||choirReopened.settings.polyphony!=128)
                return fail("NL7.4.6 choir preset reload");
            if(!offsetSource.replaceWithText(incomplete.replace("hicc64=127","hicc64=126"))
                ||sampler::Plugin::prepareSfz(offsetSource,{},repaired,report,nullptr,nullptr,&choir).wasOk())
                return fail("NL7.4.6 reject altered gate");
        }
        // One synthetic velocity layer across all 88 keys exercises the
        // same normalized envelope/velocity route as the nine-layer pianos.
        {
            sampler::Plugin::SfzRecovery piano;
            piano.allowPartial=true;piano.compactStreaming=true;piano.reviewedPiano=true;
            piano.permits=[](const File&){return true;};
            piano.installSample=[](const File& f,File& installed){installed=f;return Result::ok();};
            piano.reviewSourceRepair=[](sfz::Document& d){return nativegpo::prepareReviewedPiano(d,88);};
            String source="<curve> curve_index=8 v0=-36 v127=0\n<curve> curve_index=9 v000=0.67 v127=1.33\n"
                "<control> hint_max_speed=1.5 set_cc258=63.5 set_cc259=63.5\n"
                "<global> group=0 off_mode=fast note_polyphony=3 note_selfmask=on sustain_lo=64 amp_veltrack=0 global_volume=0.0 "
                "var01_mod=mult var01_volume=1 var01_curvecc131=8 var01_oncc131=1 var01_curvecc259=9 var01_oncc259=1 "
                "eg01_ampeg=100 eg01_sustain=3 eg01_level0=0 eg01_time0=0 eg01_shape0=0 "
                "eg01_level1=1 eg01_time1=0.002 eg01_shape1=0 eg01_level2=1 eg01_time2=0.015 eg01_shape2=0 "
                "eg01_level3=0.0 eg01_time3=120 eg01_shape3=-11 eg01_level4=0 eg01_time4_curvecc258=1 "
                "eg01_time4=1.5 eg01_time4_oncc258=1 eg01_shape4=-4 "
                "trigger=attack lovel=2 hivel=127 loop_mode=loop_continuous loop_start=10000 loop_end=100000\n";
            for(int note=21;note<=108;++note){
                source+="<region> key="+String(note)+" sample="+longWav.getFileName();
                if(note==107)source+=" loop_mode=no_loop eg01_shape4=-25";
                source+="\n";
            }
            sampler::Instrument convertedPiano;
            if(!offsetSource.replaceWithText(source))return fail("NL7.4.7 piano fixture");
            const auto result=sampler::Plugin::prepareSfz(offsetSource,{},convertedPiano,report,nullptr,nullptr,&piano);
            if(result.failed()||convertedPiano.zones.size()!=88||convertedPiano.settings.pedalMode!=sampler::PedalMode::piano
                ||convertedPiano.settings.polyphony!=128||!report.contains("0 unavailable | 0 omitted")){
                std::fprintf(stderr,"NL7.4.7: %s\n%s\n",result.getErrorMessage().toRawUTF8(),report.toRawUTF8());
                return fail("NL7.4.7 native piano import");
            }
            const auto& z=convertedPiano.zones.front().mapping;
            if(!z.sample||!z.loop||z.loopEnd!=100001||z.sfz.sourceNotePolyphony!=3
                ||z.sfz.release!=1.5f||z.sfz.decay!=120.f||z.sfz.shape.decay!=-11.f||z.sfz.shape.release!=-4.f||z.sfz.mod.count!=1
                ||!z.sfz.pianoControls||z.sfz.pianoReleaseSample||z.sfz.pianoCrossfadeDepth!=1.f
                ||z.sfz.mod.routes[0].source!=131||z.sfz.mod.routes[0].target!=sampler::modVolume
                ||std::abs(sampler::modCurve(z.sfz.mod.routes[0],0)+36.f)>.01f
                ||std::abs(sampler::modCurve(z.sfz.mod.routes[0],127))>.01f)
                return fail("NL7.4.7 piano velocity and envelope mapping");
            const auto pianoPreset=sandbox.getChildFile("PianoReview.studiosampler");
            sampler::Instrument reopenedPiano;
            convertedPiano.settings.pianoDynamicRange = 83;
            if(sampler::Plugin::writeConvertedPreset(convertedPiano,pianoPreset).failed()
                ||sampler::Plugin::preparePreset(pianoPreset,{},reopenedPiano).failed()
                ||reopenedPiano.zones.size()!=88||reopenedPiano.settings.pedalMode!=sampler::PedalMode::piano
                ||!reopenedPiano.compactStreaming||reopenedPiano.zones.front().mapping.sfz.mod.count!=1
                ||reopenedPiano.settings.pianoDynamicRange != 83.f
                ||reopenedPiano.zones.front().mapping.sfz.shape != z.sfz.shape
                ||reopenedPiano.zones.front().mapping.sfz.pianoCrossfadeDepth != 1.f
                ||reopenedPiano.zones[86].mapping.sfz.shape.release != -25.f)
                return fail("NL7.4.7 piano preset reopen");
            if(!offsetSource.replaceWithText(source.replace("note_selfmask=on","note_selfmask=off"))
                ||sampler::Plugin::prepareSfz(offsetSource,{},convertedPiano,report,nullptr,nullptr,&piano).wasOk())
                return fail("NL7.4.7 reject unexpected source policy");
        }
        // Synthetic release decay mapping persists the five segment values
        // and rejects an incomplete or downgraded mapping.
        {
            sampler::Plugin::SfzRecovery piano;
            piano.allowPartial=true;piano.reviewedPiano=true;piano.compactStreaming=true;
            piano.permits=[](const File&){return true;};
            piano.installSample=[](const File& f,File& installed){installed=f;return Result::ok();};
            const auto source=String("<global> amp_veltrack=0\n<group> trigger=attack polyphony=128\n<region> key=60 sample=")
                +longWav.getFileName()+"\n<group> trigger=release group=1 note_polyphony=1 hint_load_method=1 rt_decay1=1 rt_decay2=6 rt_decay3=3 rt_decay1_time=0.1 rt_decay2_time=2\n<region> key=60 sample="+longWav.getFileName()+"\n";
            sampler::Instrument released;
            if(!offsetSource.replaceWithText(source)||sampler::Plugin::prepareSfz(offsetSource,{},released,report,nullptr,nullptr,&piano).failed()
                ||released.zones.size()!=2||released.zones[1].mapping.sfz.releaseDecay!=std::array<float,5>{1,6,3,.1f,2})
                return fail("NL7.4.8 release decay import");
            const auto preset=sandbox.getChildFile("ReleaseDecay.studiosampler");
            sampler::Instrument reopened;
            if(sampler::Plugin::writeConvertedPreset(released,preset).failed()
                ||sampler::Plugin::preparePreset(preset,{},reopened).failed()
                ||reopened.zones.size()!=2||reopened.zones[1].mapping.sfz.releaseDecay!=released.zones[1].mapping.sfz.releaseDecay)
                return fail("NL7.4.8 release decay preset roundtrip");
            if(!offsetSource.replaceWithText(source.replace("rt_decay3=3",""))
                ||sampler::Plugin::prepareSfz(offsetSource,{},released,report,nullptr,nullptr,&piano).wasOk())
                return fail("NL7.4.8 incomplete release decay rejected");
            if(!offsetSource.replaceWithText(source.replace("hint_load_method=1","hint_load_method=2"))
                ||sampler::Plugin::prepareSfz(offsetSource,{},released,report,nullptr,nullptr,&piano).wasOk())
                return fail("NL7.4.8.1 unreviewed release loading hint rejected");
            if(!offsetSource.replaceWithText(source.replace("hint_load_method=1","hifakegate=1")))
                return fail("NL7.4.8.1 unknown trigger fixture");
            const auto rejected=sampler::Plugin::prepareSfz(offsetSource,{},released,report,nullptr,nullptr,&piano);
            if(rejected.wasOk()||!rejected.getErrorMessage().contains("Incomplete instrument; no preset installed.")
                ||!report.contains("1 playable regions")||!report.contains("1 omitted")
                ||!report.contains("omitted: unsupported or combined trigger/condition")
                ||released.zones.size()!=2||released.zones[1].mapping.sfz.releaseDecay!=std::array<float,5>{1,6,3,.1f,2}){
                std::fprintf(stderr,"NL7.4.8.1 negative gate: %s\n%s\n",rejected.getErrorMessage().toRawUTF8(),report.toRawUTF8());
                return fail("NL7.4.8.1 unknown trigger conditions remain blocked and previous instrument intact");
            }
        }
        const auto native=sandbox.getChildFile("OffsetReview.studiosampler");
        sampler::Instrument roundtrip;
        if(sampler::Plugin::writeConvertedPreset(expanded,native).failed()
            ||sampler::Plugin::preparePreset(native,{},roundtrip).failed()||roundtrip.zones.size()!=1
            ||roundtrip.zones[0].mapping.randomOffsetDepth!=50000
            ||!roundtrip.zones[0].mapping.sample||roundtrip.zones[0].mapping.sample->left.size()<70017)
            return fail("NL7.4.2 random offset and preload roundtrip");
        if(!offsetSource.replaceWithText(combined.replace("50000","200000"))
            ||sampler::Plugin::prepareSfz(offsetSource,{},expanded,report).wasOk())
            return fail("NL7.4.2 reject out of recording range");
        if(!offsetSource.replaceWithText(region.replace("offset_oncc64","offset_oncc260"))
            ||sampler::Plugin::prepareSfz(offsetSource,{},offsetInstrument,report).wasOk())
            return fail("NL7.3 reject virtual offset mapping");
    }
    // NL7.3.7: background preparation matches exact serialized states,
    // preserves region media and does not consume unrelated documents.
    {
        sampler::Instrument instrument; instrument.name="Prepared Tone";
        sampler::SampleZone zone;zone.file=sample;instrument.zones.push_back(zone);
        const auto raw=sampler::instrumentDocument(instrument,sandbox);
        const auto project=sandbox.getChildFile("Prepared.tracktionedit");
        XmlElement edit("EDIT");
        auto* track=edit.createNewChildElement("TRACK");
        for(int i=0;i<2;++i){
            auto* plugin=track->createNewChildElement("PLUGIN");
            plugin->setAttribute("type",i==0?String(sampler::Plugin::xmlTypeName):String(sampler::Plugin::xmlTypeName).toLowerCase());
            plugin->setAttribute("studioSamplerState",raw);
        }
        if(!project.replaceWithText(edit.toString()))return fail("NL7.3.7 write project");
        sampler::ProjectSamplePreparation prepared;
        std::atomic<bool> cancelled{false};
        if(prepared.prepare(project,sandbox.getChildFile("missing-catalog.xml"),cancelled).failed())
            return fail("NL7.3.7 prepare project");
        const auto progress=prepared.progress();
        if(progress.total!=2||progress.completed!=2||!prepared.matchesProject(project)||!prepared.projectDocument())
            return fail("NL7.3.7 completed progress");
        sampler::Instrument a,b;String error;
        if(prepared.consume(raw,sandbox.getChildFile("wrong"),a,error)
            ||prepared.consume("wrong",sandbox,a,error)
            ||!prepared.consume(raw,sandbox,a,error)||error.isNotEmpty()
            ||!prepared.consume(raw,sandbox,b,error)||error.isNotEmpty()
            ||prepared.consume(raw,sandbox,b,error)
            ||a.zones.size()!=1||b.zones.size()!=1||!a.zones[0].mapping.sample
            ||a.zones[0].mapping.sample!=b.zones[0].mapping.sample||prepared.reusedCount()!=2)
            return fail("NL7.3.7 exact state reuse and shared PCM");
        if(!project.appendText(" "))return fail("NL7.3.7 modify project");
        if(prepared.matchesProject(project))return fail("NL7.3.7 reject changed project");
        sampler::ProjectSamplePreparation stopped;cancelled=true;
        if(stopped.prepare(project,{},cancelled).wasOk())return fail("NL7.3.7 cancellation");
    }
    // NL7.3.2: a persisted opt-in piano policy requires schema 15; old
    // schema readers must not silently treat it as standard sustain.
    {
        sampler::Instrument piano;
        sampler::SampleZone zone; zone.file=sample; piano.zones.push_back(zone);
        piano.settings.pedalMode=sampler::PedalMode::piano;
        const auto doc=sampler::instrumentDocument(piano,{});
        auto xml=XmlDocument::parse(doc);
        sampler::Instrument reopened;
        if(!xml||xml->getIntAttribute("version")!=15
            ||sampler::readInstrumentDocument(doc,{},reopened).failed()
            ||reopened.settings.pedalMode!=sampler::PedalMode::piano)
            return fail("NL7.3.2 piano pedal policy persistence");
        xml->setAttribute("version",14);
        sampler::Instrument invalid;
        if(sampler::readInstrumentDocument(xml->toString(),{},invalid).wasOk())
            return fail("NL7.3.2 reject piano policy in legacy schema");
    }
    // NL7.3.3: native live controller layers have their own persisted
    // schema. Earlier preset versions must not silently reinterpret mode 4.
    {
        sampler::Instrument instrument;
        sampler::SampleZone zone; zone.file=sample; instrument.zones.push_back(zone);
        instrument.settings.pedalMode=sampler::PedalMode::liveLayers;
        const auto doc=sampler::instrumentDocument(instrument,{});
        auto xml=XmlDocument::parse(doc);
        sampler::Instrument reopened;
        if(!xml||xml->getIntAttribute("version")!=16
            ||sampler::readInstrumentDocument(doc,{},reopened).failed()
            ||reopened.settings.pedalMode!=sampler::PedalMode::liveLayers)
            return fail("NL7.3.3 live layer policy persistence");
        xml->setAttribute("version",15);
        sampler::Instrument invalid;
        if(sampler::readInstrumentDocument(xml->toString(),{},invalid).wasOk())
            return fail("NL7.3.3 reject live layer policy in legacy schema");
    }
    // Schema 19 preserves larger RR IDs and explicit compact streaming.
    {
        sampler::Instrument model;
        model.compactStreaming=true;
        sampler::SampleZone zone;zone.file=sample;
        zone.mapping.group=513;zone.mapping.sequenceLength=2;zone.mapping.sequencePosition=1;
        model.zones.push_back(zone);zone.mapping.sequencePosition=2;model.zones.push_back(zone);
        auto xml=XmlDocument::parse(sampler::instrumentDocument(model,{}));
        sampler::Instrument reopened;
        if(!xml||xml->getIntAttribute("version")!=19
            ||sampler::readInstrumentDocument(xml->toString(),{},reopened).failed()
            ||!reopened.compactStreaming||reopened.zones.size()!=2||reopened.zones[1].mapping.group!=513
            ||reopened.zones[1].mapping.sequencePosition!=2)return fail("NL7.4.4 expanded sequence and layout roundtrip");
        xml->setAttribute("version",18);
        if(sampler::readInstrumentDocument(xml->toString(),{},reopened).wasOk())return fail("NL7.4.4 reject schema downgrade");
    }
    // JABB3 expanded LFO/envelope preset requires schema 22, without
    // altering schemas for existing modulation programs.
    {
        sampler::Instrument model;
        sampler::SampleZone zone;zone.file=sample;zone.mapping.sfz.enabled=true;
        auto& mod=zone.mapping.sfz.mod;mod.active=true;
        mod.lfos[4].enabled=true;mod.base[sampler::lfoParam(4,0)]=5;
        mod.base[sampler::lfoParam(4,1)]=20;
        mod.egs[2].count=2;mod.base[sampler::egParam(2,1)]=.05f;
        mod.base[sampler::egParam(2,5)]=1;mod.base[sampler::egParam(2,9)]=25;
        model.zones.push_back(zone);
        auto xml=XmlDocument::parse(sampler::instrumentDocument(model,{}));
        sampler::Instrument reopened;
        if(!xml||xml->getIntAttribute("version")!=35
            ||sampler::readInstrumentDocument(xml->toString(),{},reopened).failed()
            ||reopened.zones.size()!=1||!reopened.zones[0].mapping.sfz.mod.lfos[4].enabled
            ||reopened.zones[0].mapping.sfz.mod.egs[2].count!=2)
            return fail("JABB3 expanded modulation preset roundtrip");
        xml->setAttribute("version",22);
        if(sampler::readInstrumentDocument(xml->toString(),{},reopened).failed())return fail("GU1 legacy departmental schema 22");
        xml->setAttribute("version",21);
        if(sampler::readInstrumentDocument(xml->toString(),{},reopened).wasOk())
            return fail("JABB3 reject expanded modulation schema downgrade");
    }
    // JABB4 event random gates survive save/load and cannot be downgraded.
    {
        sampler::Instrument model;
        sampler::SampleZone zone;zone.file=sample;zone.mapping.sfz.enabled=true;
        zone.mapping.randomLow=.333333;zone.mapping.randomHigh=.666667;
        model.zones.push_back(zone);
        auto xml=XmlDocument::parse(sampler::instrumentDocument(model,{}));
        sampler::Instrument reopened;
        if(!xml||xml->getIntAttribute("version")!=35
            ||sampler::readInstrumentDocument(xml->toString(),{},reopened).failed()
            ||reopened.zones.size()!=1
            ||std::abs(reopened.zones[0].mapping.randomLow-.333333)>1e-8
            ||std::abs(reopened.zones[0].mapping.randomHigh-.666667)>1e-8)
            return fail("JABB4 random gate preset roundtrip");
        xml->setAttribute("version",23);
        if(sampler::readInstrumentDocument(xml->toString(),{},reopened).failed())return fail("GU1 legacy departmental schema 23");
        xml->setAttribute("version",22);
        if(sampler::readInstrumentDocument(xml->toString(),{},reopened).wasOk())
            return fail("JABB4 reject random gate schema downgrade");
    }
    // JABB5 silent choke must retain the source mapping but not downgrade.
    {
        sampler::Instrument model;
        sampler::SampleZone zone;zone.file=sample;zone.mapping.sfz.enabled=true;
        zone.mapping.silentTrigger=true;zone.mapping.chokeGroup=3;zone.mapping.offBy=2;
        model.zones.push_back(zone);
        auto xml=XmlDocument::parse(sampler::instrumentDocument(model,{}));
        sampler::Instrument reopened;
        if(!xml||xml->getIntAttribute("version")!=35
            ||sampler::readInstrumentDocument(xml->toString(),{},reopened).failed()
            ||reopened.zones.size()!=1||!reopened.zones[0].mapping.silentTrigger
            ||reopened.zones[0].mapping.chokeGroup!=3)
            return fail("JABB5 silent trigger preset roundtrip");
        xml->setAttribute("version",24);
        if(sampler::readInstrumentDocument(xml->toString(),{},reopened).failed())return fail("GU1 legacy departmental schema 24");
        xml->setAttribute("version",23);
        if(sampler::readInstrumentDocument(xml->toString(),{},reopened).wasOk())
            return fail("JABB5 reject silent trigger schema downgrade");
    }
    // GU1 schema 35 preserves the new library dialect alongside U2.8 controls.
    {
        sampler::Instrument model;
        sampler::SampleZone zone;zone.file=sample;zone.mapping.offsetController=131;
        zone.mapping.offsetDepth=12;zone.mapping.offsetDefault=0;
        zone.mapping.controllerFades[0]={1,20,100,false};
        model.settings.modWheelDepthDb=18;
        model.fxRack[2].push_back(sampler::makeFxSlot(sampler::FxKind::reverb));
        sampler::assignFxIdentities(model.fxRack);
        model.design.setWallpaper(sampler::DesignSurface::dock,{});
        model.zones.push_back(zone);
        auto xml=XmlDocument::parse(sampler::instrumentDocument(model,{}));
        sampler::Instrument reopened;
        if(!xml||xml->getIntAttribute("version")!=35
            ||sampler::readInstrumentDocument(xml->toString(),{},reopened).failed()
            ||reopened.zones[0].mapping.offsetController!=131
            ||reopened.zones[0].mapping.controllerFades[0].number!=1
            ||reopened.settings.modWheelDepthDb!=18
            ||reopened.fxRack!=model.fxRack||reopened.design!=model.design)
            return fail("GU1 native velocity offset plus user CC controls, effects and surfaces");
        model.settings.modWheelDepthDb=0;
        model.fxRack={}; model.design={};
        model.zones[0].mapping.controllerFades={};
        xml=XmlDocument::parse(sampler::instrumentDocument(model,{}));
        xml->setAttribute("version",26);
        if(sampler::readInstrumentDocument(xml->toString(),{},reopened).failed()
            ||reopened.zones[0].mapping.offsetController!=131)
            return fail("GU1 legacy WORLD schema 26");
    }
    // Exercise expanded presets at both representative source region counts.
    for(const int count : {2223,6916})
    {
        sampler::Instrument large;
        sampler::SampleZone zone;
        zone.file=sample;
        zone.mapping.offsetController=64;
        zone.mapping.offsetDepth=120;
        for(int id=1;id<432;++id){
            sampler::InstrumentGroup group;group.id=group.playback.id=id;
            large.groups.push_back(group);
        }
        zone.folder=zone.mapping.folder=431;
        if(count==6916)
        {
            auto& program=zone.mapping.sfz.mod;
            zone.mapping.sfz.enabled=true;
            program.active=true;
            program.count=sampler::modRoutes;
            for(int route=0;route<program.count;++route)
            {
                program.routes[route].target=sampler::modVolume;
                program.routes[route].source=route;
                program.routes[route].depth=0.25f;
            }
        }
        large.zones.assign(static_cast<std::size_t>(count),zone);
        sampler::Instrument reopenedLarge;
        const auto doc=sampler::instrumentDocument(large,{});
        if((count==6916 && doc.getNumBytesAsUTF8()<=40u*1024*1024)
            || sampler::readInstrumentDocument(doc,{},reopenedLarge).failed()
            || reopenedLarge.zones.size()!=static_cast<std::size_t>(count)
            || reopenedLarge.groups.back().id!=431 || reopenedLarge.zones.back().folder!=431
            || reopenedLarge.zones.back().mapping.offsetController!=64
            || reopenedLarge.zones.back().mapping.offsetDepth!=120
            || reopenedLarge.zones.back().mapping.sfz.mod.count!=zone.mapping.sfz.mod.count)
            return fail("NL7.3 expanded preset and CC offset roundtrip");
    }
    MemoryBlock originalAudio;
    if (! sample.loadFileAsData (originalAudio)) return fail ("read synthetic PCM before discovery");
    const auto originalAudioTime = sample.getLastModificationTime();
    const auto source = patches.getChildFile ("Synthetic Violin.sfz");
    const auto text = R"SFZ(
// Synthetic SFZ fixture
<control> default_path=../Samples/
<global> ampeg_attack=0.01 ampeg_decay=0.2 ampeg_sustain=80 ampeg_release=0.3
<group> sw_last=C2 sw_default=C2 sw_label=Sustain
<region> sample="Violin tone.wav" key=C4 lovel=1 hivel=99 loop_mode=loop_continuous loop_start=12 loop_end=300
<region> sample=Violin tone.wav key=C4 lovel=100 hivel=127 seq_length=2 seq_position=2 tune=20
<region> sample=Violin tone.wav key=C4 lovel=100 hivel=127 seq_length=2 seq_position=1 tune=10
<group> sw_last=D2 sw_default=C2 sw_label=Release trigger=release
<region> sample=Violin tone.wav key=D4 loop_mode=one_shot
<group> locc21=64 hicc21=127
<region> sample=Violin tone.wav key=E4
)SFZ";
    if (! source.replaceWithText (text)
        || ! patches.getChildFile ("Partial.sfz").replaceWithText ("<region> sample=../Samples/Violin tone.wav cutoff=4000")
        || ! patches.getChildFile ("Broken.sfz").replaceWithText ("<region> sample=missing.wav")
        || ! patches.getChildFile ("Included.sfz").replaceWithText ("#include \"other.sfz\"")
        || ! patches.getChildFile ("Opaque.aria").replaceWithText ("opaque fixture")
        || ! samples.getChildFile ("Locked.audio").replaceWithText ("opaque fixture")
        || ! samples.getChildFile ("Fake.wav").replaceWithText ("invalid PCM")
        || ! patches.getChildFile ("BadAudio.sfz").replaceWithText ("<region> sample=../Samples/Fake.wav"))
        return fail ("write synthetic definition files");
    const auto outside = sandbox.getChildFile ("outside.wav");
    if (! sample.copyFileTo (outside)
        || ! patches.getChildFile ("Escape.sfz").replaceWithText ("<region> sample=../../outside.wav"))
        return fail ("out-of-library fixture");
    std::error_code ec;
    std::filesystem::create_symlink (std::filesystem::u8path (outside.getFullPathName().toRawUTF8()),
        std::filesystem::u8path (samples.getChildFile ("Link.wav").getFullPathName().toRawUTF8()), ec);
    if (ec || ! patches.getChildFile ("Symlink.sfz").replaceWithText ("<region> sample=../Samples/Link.wav"))
        return fail ("symlink fixture");

    MemoryBlock originalDefinition;
    if (! source.loadFileAsData (originalDefinition)) return fail ("read SFZ before discovery");
    const auto originalDefinitionTime = source.getLastModificationTime();

    Progress discovery;
    const auto inventory = scan (library, discovery);
    if (inventory.samples.size() != 3 || inventory.definitions.size() != 8 || discovery.completed.load() < 10)
        return fail ("recursive inventory excludes symlinks");
    const auto find = [&] (const char* name) -> const Definition&
    {
        return *std::find_if (inventory.definitions.begin(), inventory.definitions.end(), [name] (const auto& entry)
            { return entry.instrument.name == name; });
    };
    const auto& playable = find ("Synthetic Violin");
    const auto& partial = find ("Partial");
    for (const auto& item : inventory.definitions)
        if (&item != &playable && &item != &partial
            && (item.compatibility != (item.source.hasFileExtension ("aria") ? Compatibility::originalPlayer
                                                                              : Compatibility::unsupported)
                || item.issues.isEmpty()))
            return fail ("missing, protected, out-of-root and malformed inputs were not rejected");
    if (playable.compatibility != Compatibility::supported || partial.compatibility != Compatibility::partial
        || playable.regions.size() != 5 || playable.decodedBytes != 4800 * sizeof (float))
        return fail ("compatibility and unique sample memory estimate");

    File report, preset, unused;
    if (saveInventory (inventory, library.getChildFile ("disallowed"), unused).wasOk()
        || saveInventory (inventory, sandbox.getChildFile ("Reports"), report).failed()
        || JSON::parse (report.loadFileAsString()).getProperty ("schemaVersion", 0) != var (2))
        return fail ("JSON manifest and source protection");
    if (convert (inventory, partial, catalog, false, discovery, unused).wasOk()
        || convert (inventory, playable, library.getChildFile ("disallowed"), false, discovery, unused).wasOk()
        || library.getChildFile ("disallowed").exists())
        return fail ("partial opt-in and source write protection");
    Progress stopped;
    stopped.cancelled.store (true);
    if (! scan (library, stopped).definitions.empty()
        || convert (inventory, playable, catalog, false, stopped, unused).wasOk())
        return fail ("cooperative cancellation");

    if (const auto result = convert (inventory, playable, catalog, false, discovery, preset); result.failed())
    {
        std::fprintf (stderr, "%s\n", result.getErrorMessage().toRawUTF8());
        return fail ("convert to native sampler");
    }
    {
        PropertiesFile::Options options;
        options.applicationName = "Studio Garritan Test";
        PropertiesFile preferences (sandbox.getChildFile ("Settings.xml"), options);
        KnownPluginList known;
        const auto browserCatalog = sandbox.getChildFile ("Browser Catalog.xml");
        aria::Catalog emptyAria(sandbox.getChildFile("ARIA browser fixtures"));
        InstrumentBrowser browser (known, &preferences, browserCatalog);
        browser.setLoadContext (true, "Test Track", {});
        File selected;
        browser.loadImportedSampler = [&] (const File& file, bool addNew) { if (addNew) selected = file; };
        ComboBox* sourceView = nullptr;
        ComboBox* libraryFilter = nullptr;
        TextButton* manager = nullptr;
        ListBox* resultList = nullptr;
        for (auto* component : browser.getChildren())
        {
            if (auto* box = dynamic_cast<ComboBox*> (component); box != nullptr
                && box->getTitle() == "Instrument library source") sourceView = box;
            if (auto* box = dynamic_cast<ComboBox*> (component); box != nullptr
                && box->getTitle() == "Source library") libraryFilter = box;
            if (auto* button = dynamic_cast<TextButton*> (component); button != nullptr
                && button->getButtonText() == "Manage...") manager = button;
            if (auto* list = dynamic_cast<ListBox*> (component); list != nullptr
                && list->getName() == "Instrument results") resultList = list;
        }
        if (sourceView == nullptr || libraryFilter == nullptr || manager == nullptr
            || resultList == nullptr || sourceView->getSelectedId() != 1
            || libraryFilter->getText() != "All Libraries")
            return fail ("Native Studio is the default browser source");
        // Playback modes are stable, while library options use dynamic IDs.
        const auto hasSource=[&](int id,const String& label){
            for(int i=0;i<sourceView->getNumItems();++i)
                if(sourceView->getItemId(i)==id&&sourceView->getItemText(i)==label)return true;
            return false;
        };
        const auto libraryIndex = [&](const String& label)
        {
            for (int i = 0; i < libraryFilter->getNumItems(); ++i)
                if (libraryFilter->getItemText(i) == label) return i;
            return -1;
        };
        const auto selectLibrary = [&](const String& label)
        {
            const auto i = libraryIndex(label);
            if (i < 0) return false;
            libraryFilter->setSelectedItemIndex(i, sendNotificationSync);
            return libraryFilter->getText() == label;
        };
        const auto cleanModes = [&]
        {
            return hasSource(1,"Native Studio") && hasSource(2,"Apple Sounds")
                && hasSource(3,"Apple Effects") && hasSource(5,"All Sources")
                && hasSource(9,"All Native Versions") && sourceView->getNumItems()==5;
        };
        if(!cleanModes())
            return fail("Clean browser shows only playback modes and a separate manager");
        const auto contains = [&] (const String& name)
        {
            for (int row = 0; row < resultList->getModel()->getNumRows(); ++row)
                if (resultList->getModel()->getNameForRow(row).startsWith(name + ", ")) return true;
            return false;
        };
        if (contains("Synthetic Violin") || !contains("Studio Sampler"))
            return fail ("default native browser hides legacy presets but retains Studio Sampler");
        sourceView->setSelectedId(5, sendNotificationSync);
        if (!contains("Synthetic Violin"))
            return fail ("legacy source view restores imported native presets");
        for (auto* component : browser.getChildren())
            if (auto* results = dynamic_cast<ListBox*> (component); results != nullptr && results->getName() == "Instrument results")
                for (int row = 0; row < results->getModel()->getNumRows(); ++row)
                    if (results->getModel()->getNameForRow (row).contains ("Synthetic Violin")) results->selectRow (row);
        for (auto* component : browser.getChildren())
            if (auto* add = dynamic_cast<TextButton*> (component); add != nullptr
                && add->getButtonText() == "Add as New Track" && add->isEnabled()) add->onClick();
        if (selected != preset) return fail ("native preset is registered and selectable in the Instrument Browser");
        sourceView->setSelectedId(1, sendNotificationSync);
        if (contains("Synthetic Violin") || !contains("Studio Sampler"))
            return fail ("switching back restores clean native browser");
        // Two installations can both have a directory named Sampler Instruments.
        // The generated import report, not that ambiguous stem, identifies their sources.
        const auto exs = catalog.getChildFile("EXS Libraries");
        const auto logic = exs.getChildFile("Sampler Instruments-0123456789abcdef");
        const auto garage = exs.getChildFile("Sampler Instruments-abcdef0123456789");
        if (logic.createDirectory().failed() || garage.createDirectory().failed()
            || !preset.copyFileTo(logic.getChildFile("Logic fixture.studiosampler"))
            || !preset.copyFileTo(garage.getChildFile("GarageBand fixture.studiosampler"))
            || !logic.getChildFile("EXS Import Report.txt").replaceWithText(
                "EXS6 batch import\nDefinitions: /Library/Application Support/Logic/Sampler Instruments\n")
            || !garage.getChildFile("EXS Import Report.txt").replaceWithText(
                "EXS6 batch import\nDefinitions: /Library/Application Support/GarageBand/Instrument Library/Sampler/Sampler Instruments\n"))
            return fail("Create two same-named EXS source fixtures");
        browser.setAriaCatalog(emptyAria);
        if (!selectLibrary("EXS: Logic Pro") || !contains("Logic fixture") || contains("GarageBand fixture")
            || !selectLibrary("EXS: GarageBand") || !contains("GarageBand fixture") || contains("Logic fixture"))
            return fail("EXS report provenance distinguishes Logic and GarageBand");
        if (!selectLibrary("All Libraries") || !exs.deleteRecursively())
            return fail("Reset EXS browser fixture");
        browser.setAriaCatalog(emptyAria);

        library::Catalog registrations;
        const auto addPackage = [&](const String& id, const String& name, const String& suffix = "test")
        {
            library::Entry e;
            e.packageId=id; e.instrumentId=id+":"+suffix; e.name=name; e.family="Strings";
            // Offline entries are still registered and must remain discoverable.
            e.source=sandbox.getChildFile(id+"-"+suffix+".studiosampler");
            e.available=false;
            registrations.entries.push_back(std::move(e));
        };
        addPackage(nativeLibrary::gpo5.id,"GPO5 browser fixture");
        addPackage("studio.synthetic.browser","Other browser fixture");
        if(library::save(registrations,browserCatalog).failed())return fail("Write browser fixture registrations");
        browser.setAriaCatalog(emptyAria); // Same catalog rebuild path as library manager changes.
        if(!cleanModes() || libraryIndex("Garritan Personal Orchestra 5")<0
            ||libraryIndex(library::packageLabel("studio.synthetic.browser"))<0
            ||libraryIndex("Garritan Personal Orchestra 4")>=0||libraryIndex("Garritan Orchestral Strings")>=0
            ||libraryIndex("Garritan Instant Orchestra")>=0||sourceView->getSelectedId()!=1)
            return fail("Only registered libraries appear in the second filter without restart");
        if(!selectLibrary("Garritan Personal Orchestra 5"))
            return fail("Select registered GPO5 library");
        if(!contains("GPO5 browser fixture")||contains("Other browser fixture")
            ||contains("Studio Sampler")||contains("Synthetic Violin"))
            return fail("Registered package filter excludes unrelated native and legacy entries");
        addPackage(nativeLibrary::gpo4.id,"GPO4 browser fixture");
        addPackage(nativeLibrary::gos.id,"GOS browser fixture");
        addPackage(nativeLibrary::io.id,"IO browser fixture");
        addPackage(nativeLibrary::jabb.id,"JABB browser fixture");
        addPackage(nativeLibrary::comb.id,"COMB browser fixture");
        addPackage(nativeLibrary::world.id,"World browser fixture");
        addPackage(nativeLibrary::harps.id,"Harps browser fixture");
        addPackage(nativeLibrary::jabb.id,"01 3 Violins Grp 1 KS","ordinal");
        addPackage(nativeLibrary::jabb.id,"01 Brush Drum Kit","brush1");
        addPackage(nativeLibrary::jabb.id,"02 Brush Drum Kit","brush2");
        addPackage(nativeLibrary::jabb.id,"808 Bass","number");
        if(library::save(registrations,browserCatalog).failed())return fail("Write all browser fixture registrations");
        browser.setAriaCatalog(emptyAria);
        if(!cleanModes() || libraryIndex("Garritan Personal Orchestra 4")<0
            || libraryIndex("Garritan Personal Orchestra 5")<0
            || libraryIndex(library::packageLabel("studio.synthetic.browser"))<0
            || libraryIndex("Garritan Orchestral Strings")<0||libraryIndex("Garritan Instant Orchestra")<0
            || libraryIndex("Garritan Jazz & Big Band 3")<0
            || libraryIndex("Garritan Concert & Marching Band 2")<0
            || libraryIndex("Garritan World Instruments")<0
            || libraryIndex("Garritan Harps")<0
            || sourceView->getSelectedId()!=1 || libraryFilter->getText()!="Garritan Personal Orchestra 5"
            || !contains("GPO5 browser fixture"))
            return fail("New library filters appear and preserve an existing selection");
        for(const auto& [label,name]:std::initializer_list<std::pair<const char*,const char*>>{
            {"Garritan Jazz & Big Band 3","JABB browser fixture"},
            {"Garritan Concert & Marching Band 2","COMB browser fixture"},
            {"Garritan World Instruments","World browser fixture"},{"Garritan Harps","Harps browser fixture"}})
        {
            if(!selectLibrary(label)||!contains(name)||contains("GPO5 browser fixture")||contains("Other browser fixture"))
                return fail("GU1 distinct native library source selection");
        }
        if(!selectLibrary("Garritan Jazz & Big Band 3") || !contains("3 Violins Grp 1 KS")
            || contains("01 3 Violins Grp 1 KS") || !contains("Brush Drum Kit (01)")
            || !contains("Brush Drum Kit (02)") || !contains("808 Bass"))
            return fail("Display bank ordinals are removed only when unambiguous");
        if(!selectLibrary("Garritan Personal Orchestra 5"))
            return fail("Reselect GPO5 before removal");
        registrations.entries.erase(registrations.entries.begin()); // Remove selected GPO5.
        if(library::save(registrations,browserCatalog).failed())return fail("Remove browser registration");
        browser.setAriaCatalog(emptyAria);
        if(sourceView->getSelectedId()!=1||libraryIndex("Garritan Personal Orchestra 5")>=0
            ||libraryFilter->getText()!="All Libraries"
            ||!contains("Studio Sampler")||!contains("GOS browser fixture")||contains("GPO5 browser fixture"))
            return fail("Removed library selection falls back to All Libraries");
        sourceView->setSelectedId(9,sendNotificationSync);
        if(!contains("Studio Sampler")||contains("Synthetic Violin"))
            return fail("All Native Versions retains native sources without legacy imports");
        browser.browseAllSounds();
        if(sourceView->getSelectedId()!=1||!contains("Studio Sampler")||contains("Synthetic Violin"))
            return fail("Browse all restores default after package filter");
        sourceView->setSelectedId(9,sendNotificationSync);
        registrations.entries.clear();
        if(library::save(registrations,browserCatalog).failed())return fail("Clear browser registrations");
        browser.setAriaCatalog(emptyAria);
        if(sourceView->getSelectedId()!=9||!cleanModes()||libraryFilter->getText()!="All Libraries"
            || libraryIndex("Garritan Harps")>=0 || !contains("Studio Sampler"))
            return fail("Removing all registrations preserves the selected native playback mode");
        browser.browseAllSounds();
        if(sourceView->getSelectedId()!=1 || !contains("Studio Sampler"))
            return fail("Browse all after removing registrations");

    }

    sampler::Instrument instrument;
    if (sampler::Plugin::preparePreset (preset, {}, instrument).failed() || instrument.zones.size() != 5
        || ! instrument.zones[0].mapping.sample || instrument.groups.size() != 3
        || instrument.zones[0].mapping.root != 60
        || instrument.zones[0].mapping.loopStart != 12 || instrument.zones[0].mapping.loopEnd != 301
        || instrument.zones[0].mapping.hard != 99 || instrument.settings.sustain != 0.8f
        || instrument.zones[3].mapping.cents != 10 || instrument.zones[4].mapping.cents != 20)
        return fail ("native mapping round trip");
    sampler::Bank bank;
    bank.settings = instrument.settings;
    for (const auto& group : instrument.groups) bank.groups.push_back (group.playback);
    for (const auto& zone : instrument.zones)
    {
        if (! std::filesystem::equivalent (std::filesystem::u8path (zone.file.getFullPathName().toRawUTF8()),
                std::filesystem::u8path (sample.getFullPathName().toRawUTF8()), ec)
            || zone.mapping.sample != instrument.zones[0].mapping.sample)
            return fail ("sample reference and in-memory sharing");
        auto mapping = zone.mapping;
        mapping.folder = zone.folder;
        bank.zones.push_back (std::move (mapping));
    }
    sampler::Engine engine;
    engine.prepare (48000);
    engine.use (bank);
    std::array<float, 512> left {}, right {};
    const auto amplitude = [&]
    {
        left.fill (0);
        right.fill (0);
        engine.render (left.data(), right.data(), static_cast<int> (left.size()));
        return *std::max_element (left.begin(), left.end());
    };
    engine.midi (0x90, 60, 90);
    if (amplitude() < 0.01f) return fail ("default articulation playback");
    engine.midi (0xb0, 11, 0);
    if (amplitude() > 0.0001f) return fail ("MIDI expression");
    engine.panic();
    engine.midi (0xb0, 11, 127);
    engine.midi (0x90, 64, 90);
    if (amplitude() > 0.0001f) return fail ("controller gate is closed");
    engine.midi (0xb0, 21, 100);
    engine.midi (0x90, 64, 90);
    if (amplitude() < 0.01f) return fail ("controller gate is open");
    engine.panic();
    engine.midi (0x90, 38, 100);
    engine.midi (0x90, 62, 90);
    if (amplitude() > 0.0001f) return fail ("release zone remains silent on note-on");
    engine.midi (0x80, 62, 0);
    if (amplitude() < 0.01f) return fail ("keyswitch and release zone playback");

    MemoryBlock currentAudio, currentDefinition;
    if (! sample.loadFileAsData (currentAudio) || ! source.loadFileAsData (currentDefinition)
        || currentAudio != originalAudio || currentDefinition != originalDefinition
        || sample.getLastModificationTime() != originalAudioTime || source.getLastModificationTime() != originalDefinitionTime)
        return fail ("source files changed during discovery or import");
    if (! sample.deleteFile()
        || convert (inventory, playable, catalog, false, discovery, unused).wasOk()
        || catalog.findChildFiles (File::findFiles, false, "*.studiosampler").size() != 1)
        return fail ("missing source fails without publishing a preset");

    const auto recoveryRoot = sandbox.getChildFile ("Verified PCM");
    const auto recoveryCatalog = sandbox.getChildFile ("Recovered Catalog");
    const auto recoverySfz = recoveryRoot.getChildFile ("Synthetic Piano.sfz");
    const auto conditions = recoveryRoot.getChildFile ("Conditions.sfz");
    const auto raw = recoveryRoot.getChildFile ("Tone.audio");
    const auto duplicate = recoveryRoot.getChildFile ("Duplicate.audio");
    const std::vector<char> payload (4000, 0x20);
    if (recoveryRoot.createDirectory().failed() || ! raw.replaceWithData (payload.data(), payload.size())
        || ! raw.copyFileTo (duplicate)
        || ! conditions.replaceWithText ("#define $tone Tone.audio\n<global> polyphony=64\n")
        || ! recoverySfz.replaceWithText ("#include \"Conditions.sfz\"\n"
            "<region> sample=$tone lokey=A0 hikey=C8 pitch_keycenter=C4 hivel=94 loop_mode=loop_sustain loop_start=8 loop_end=999\n"
            "<region> sample=Duplicate.audio lokey=A0 hikey=C8 pitch_keycenter=C4 lovel=95\n"))
        return fail ("write raw PCM and SFZ fixtures");
    for (const auto& recording : { raw, duplicate })
    {
        const auto recipe = recovery::recipePath (recoveryCatalog, recoveryRoot, recording);
        XmlElement specification ("VERIFIED_PCM");
        specification.setAttribute ("bits", 16);
        specification.setAttribute ("channels", 2);
        specification.setAttribute ("rate", 44100);
        specification.setAttribute ("offset", 0);
        specification.setAttribute ("frames", 1000);
        specification.setAttribute ("order", "little");
        specification.setAttribute ("sha256", SHA256 (recording).toHexString());
        if (recipe.getParentDirectory().createDirectory().failed() || ! specification.writeTo (recipe))
            return fail ("write verified PCM recipe");
    }
    Progress recovered;
    const auto verified = scan (recoveryRoot, recovered, {}, {}, recoveryCatalog);
    const auto patch = std::find_if (verified.definitions.begin(), verified.definitions.end(),
        [&] (const auto& item)
        {
            std::error_code pathError;
            return std::filesystem::equivalent (recovery::localPath (item.source),
                recovery::localPath (recoverySfz), pathError);
        });
    if (patch == verified.definitions.end()) return fail ("preflight did not find the fixture SFZ");
    if (patch->compatibility != Compatibility::supported
        || patch->supportedRecordings != 2 || patch->recoveryRegions != 2)
    {
        std::fprintf (stderr, "%s\n", patch->issues.joinIntoString ("\n").toRawUTF8());
        return fail ("preflight verified PCM dependencies");
    }
    File native, repeated;
    if (auto result = convert (verified, *patch, recoveryCatalog, false, recovered, native); result.failed())
    {
        std::fprintf (stderr, "%s\n", result.getErrorMessage().toRawUTF8());
        return fail ("recover a native raw PCM instrument");
    }
    if (convert (verified, *patch, recoveryCatalog, false, recovered, repeated).failed() || native != repeated)
        return fail ("idempotent revision");
    const auto layered = recoveryRoot.getChildFile ("Synthetic five-range piano.sfz");
    String mappings = "<global> polyphony=64\n";
    constexpr int edges[] { 1, 50, 95, 107, 117, 128 };
    for (int range = 0; range < 5; ++range)
    {
        mappings << "<group> lovel=" << edges[range] << " hivel=" << edges[range + 1] - 1 << "\n";
        for (int pitch = 0; pitch < 67; ++pitch)
        {
            const int low = 21 + pitch * 88 / 67;
            const int high = 20 + (pitch + 1) * 88 / 67;
            mappings << "<region> sample=" << (range < 2 ? "Tone.audio" : "Duplicate.audio")
                     << " lokey=" << low << " hikey=" << high << " pitch_keycenter=" << low << "\n";
        }
    }
    recovery::Installation full;
    sampler::Instrument fiveRanges;
    if (! layered.replaceWithText (mappings)
        || recovery::install (recoveryRoot, layered, recoveryCatalog, full, false, recovered.cancelled, nullptr).failed()
        || sampler::Plugin::preparePreset (full.preset, {}, fiveRanges).failed() || fiveRanges.zones.size() != 335)
        return fail ("install and reload a 335-region, five-velocity-range piano");
    for (int key = 21; key <= 108; ++key)
        for (int velocity = 1; velocity <= 127; ++velocity)
        {
            const auto matches = std::count_if (fiveRanges.zones.begin(), fiveRanges.zones.end(), [=] (const auto& entry)
            {
                const auto& zone = entry.mapping;
                return zone.sample && zone.low <= key && key <= zone.high && zone.soft <= velocity && velocity <= zone.hard;
            });
            if (matches != 1) return fail ("88-key by 127-velocity coverage");
        }
    const auto moved = sandbox.getChildFile ("Relocated Package");
    if (! native.getParentDirectory().copyDirectoryTo (moved))
        return fail ("relocate recovered package");
    const auto originalHash = SHA256 (payload.data(), payload.size());
    if (SHA256 (raw) != originalHash || SHA256 (duplicate) != originalHash
        || ! recoveryRoot.moveFileTo (sandbox.getChildFile ("Offline Library")))
        return fail ("preserve originals and take source offline");
    sampler::Instrument restored;
    if (sampler::Plugin::preparePreset (moved.getChildFile (native.getFileName()), {}, restored).failed()
        || restored.zones.size() != 2 || restored.settings.polyphony != 64
        || restored.zones[0].mapping.loopEnd != 1000 || ! restored.zones[0].mapping.sfz.sustainLoop
        || restored.zones[0].mapping.low != 21 || restored.zones[1].mapping.high != 108
        || restored.zones[0].file != restored.zones[1].file || ! restored.zones[0].mapping.sample)
        return fail ("offline relocated preset preserves deduplication, key range, loop and voice limit");

    // G1.6: disjoint source trees, nested/case-folded includes, legacy
    // paths, duplicate names, strict reference-based format family and
    // library-wide physical sharing without changing G1 package layout.
    const auto defs=sandbox.getChildFile("G16 Programs");
    const auto recs=sandbox.getChildFile("G16 Recordings");
    const auto dest=sandbox.getChildFile("G16 Content");
    const auto nested=recs.getChildFile("Nested"),other=recs.getChildFile("Other");
    const auto shared=defs.getChildFile("Common");
    if(nested.createDirectory().failed()||other.createDirectory().failed()||shared.createDirectory().failed())
        return fail("split fixture directories");
    const auto a=nested.getChildFile("Tone_family.audio"),b=nested.getChildFile("Other_family.audio");
    const auto unknown=nested.getChildFile("Unknown.audio"),duplicateName=other.getChildFile("Tone_family.audio");
    std::vector<char> bytes(4000);
    for(size_t i=0;i<bytes.size();i+=2){bytes[i]=char(0x19);bytes[i+1]=char(0x35);}
    if(!a.replaceWithData(bytes.data(),bytes.size())||!a.copyFileTo(b)||!a.copyFileTo(unknown)||!a.copyFileTo(duplicateName))
        return fail("split fixture raw files");
    const auto reference=sandbox.getChildFile("Independent reference.wav");
    {std::ifstream input(recovery::localPath(a),std::ios::binary);std::ofstream output(recovery::localPath(reference),std::ios::binary);
        recovery::convert(input,output,bytes.size(),recovery::Pcm{16,2,44100,0,1000,false},recovered.cancelled);}
    // Synthetic bank, deliberately using the legacy literal '<' attribute
    // syntax. Per-element settings override bank defaults.
    const auto fixtureBankFile=defs.getChildFile("Fixture.bank.xml");
    if(!fixtureBankFile.replaceWithText("<AriaBank vendor=\"Garritan\"><Define name=\"$midi_legato\" value=\"<midi> type=fixture\"/>"
        "<Define name=\"$sustain_sw\" value=\"off\"/><Define name=\"$bend_up\" value=\"0\"/><Define name=\"$bend_down\" value=\"0\"/>"
        "<AriaProgram name=\"Standard/Alternate\"><AriaElement path=\"Alternate.sfz\">"
        "<Define name=\"$midi_legato\" value=\" \"/><Define name=\"$sustain_sw\" value=\"on\"/></AriaElement></AriaProgram></AriaBank>"))
        return fail("bank fixture");
    const auto parsedBanks=recovery::readBank(fixtureBankFile);
    if(parsedBanks.size()!=1||parsedBanks[0].macros.at("$sustain_sw")!="on"||studio::sfz::trim(parsedBanks[0].macros.at("$midi_legato"))!="")
        return fail("legacy bank macro overrides");
    std::atomic<bool> signalCancelled{false};
    std::ostringstream tone(std::ios::binary);
    std::ostringstream noise(std::ios::binary);
    uint32_t seed=19;
    for(int i=0;i<30000;++i){
        const int value=int(11000*std::sin(2*3.141592653589793*440*i/44100));
        for(int c=0;c<2;++c){
            recovery::writeLittle(tone,uint32_t(value)&65535u,2);
            seed=seed*1664525u+1013904223u;recovery::writeLittle(noise,seed>>16,2);
        }
    }
    std::istringstream pitched(tone.str(),std::ios::binary),random(noise.str(),std::ios::binary);
    if(!recovery::pianoPcmSignal(pitched,30000,69,signalCancelled)||recovery::pianoPcmSignal(random,30000,69,signalCancelled)||
       recovery::pianoPcmSignal(pitched,30000,81,signalCancelled))
        return fail("bounded piano signal validation");
    using AF=recovery::AuditionFamily;
    if(recovery::auditionPitch(AF::celesta,"ClstaA4_0002102C")!=69||
       recovery::auditionPitch(AF::celesta,"ClstaF#4_0002102C")!=66||
       recovery::auditionPitch(AF::celesta,"ClstaC7_0002102C")!=96||
       recovery::auditionPitch(AF::celesta,"ClstaC#7_0002102C")!=97||
       recovery::auditionPitch(AF::celesta,"ClstaC8_0002102C")||
       recovery::auditionPitch(AF::celesta,"Piano_f_A4_0002102C")||
       recovery::auditionPitch(AF::celesta,"ClstaA4_0002182C")||
       recovery::auditionPitch(AF::none,"ClstaA4_0002102C")||
       recovery::auditionPitch(AF::steinway,"Piano_f_A4_0002102C")!=69)
        return fail("scope-specific recording pitch validation");
    recovery::Sources noAnchors;noAnchors.profileID="GPO4";
    if(noAnchors.checkAuditionAnchors(AF::celesta,signalCancelled)||
       noAnchors.checkAuditionAnchors(AF::steinway,signalCancelled))
        return fail("missing audition evidence must not enable decoding");
    const auto patchA=defs.getChildFile("Steinway Piano.sfz"),patchB=defs.getChildFile("Alternate.sfz");
    if(!shared.getChildFile("First.sfz").replaceWithText("#include \"base.sfz\"\n")||
       !shared.getChildFile("Base.sfz").replaceWithText("#define $tone Tone_family.audio\n<global> polyphony=64\n")||
       !patchA.replaceWithText("#include \"common/first.sfz\"\n<control> default_path=$sample_dir/Original Layout/Nested/\n<region> sample=$tone key=C4 loop_mode=loop_continuous loop_start=8 loop_end=999\n")||
       !patchB.replaceWithText("<global> group=0 off_mode=time sustain_sw=$sustain_sw bend_up=$bend_up bend_down=$bend_down\n<group> group_amplitude=50 ampeg_hold=0.2 ampeg_attack=6e-9 fil_type=lpf_1p cutoff=1200 resonance=0\n$midi_legato\n<region> sample=C:/OldInstall/Samples/Nested/Other_family.audio key=C4\n")||
       !defs.getChildFile("Ambiguous.sfz").replaceWithText("<region> sample=Tone_family.audio\n")||
       !defs.getChildFile("Unknown.sfz").replaceWithText("<region> sample=Unknown.audio\n")||
       !defs.getChildFile("Missing.sfz").replaceWithText("<region> sample=missing.wav\n"))
        return fail("split definitions");
    Progress splitBefore;auto before=scan(defs,splitBefore,{},recs,dest,"GPO4");
    if(!before.complete||!before.recoverySources||before.uniqueVerified!=0||before.samples.size()!=4||
       before.discoveredDefinitions!=7||before.sharedFragments!=2)
        return fail("independent roots and unverified format rejection");
    const auto locations=sandbox.getChildFile("Profile settings.xml");
    if(!recovery::saveLocations(locations,"GPO4",{defs,recs,dest})||
       recovery::readLocations(locations,"GPO4").recordings!=recs||
       recovery::readLocations(locations,"GPO5").recordings!=File())
        return fail("profile location persistence");
    auto& roots=*before.recoverySources;
    std::atomic<bool> verificationCancelled{true};
    if(recovery::verifyFamily(dest,roots,a,reference,"_family","Synthetic fixture independently verified family scope.",verificationCancelled).wasOk())return fail("cancelled verification");
    if(recovery::verifyFamily(dest,roots,a,reference,"_family","Synthetic fixture: independently generated 16-bit stereo family.",recovered.cancelled).failed())
        return fail("verify reference PCM family");
    Progress splitAfter;auto after=scan(defs,splitAfter,{},recs,dest,"GPO4");
    auto findSplit=[&](const File& file)->const Definition*{for(const auto& item:after.definitions)if(item.source.getFileName()==file.getFileName())return &item;return nullptr;};
    const auto* aa=findSplit(patchA);const auto* bb=findSplit(patchB);
    const auto* amb=findSplit(defs.getChildFile("Ambiguous.sfz"));
    const auto* unverified=findSplit(defs.getChildFile("Unknown.sfz"));
    if(!after.complete||!aa||!bb||!amb||!unverified||aa->compatibility!=Compatibility::supported||bb->compatibility!=Compatibility::supported||
       amb->compatibility!=Compatibility::unsupported||unverified->compatibility!=Compatibility::unsupported||after.uniqueVerified!=2)
        return fail("deterministic path and verified family resolution");
    Progress stopSplit;stopSplit.cancelled.store(true);File cancelledPreset;
    if(convert(after,*aa,dest,false,stopSplit,cancelledPreset).wasOk())return fail("cancelled split conversion");
    File first,second,again;
    if(auto result=convert(after,*aa,dest,false,splitAfter,first);result.failed()){
        std::fprintf(stderr,"%s\n",result.getErrorMessage().toRawUTF8());return fail("split raw conversion");}
    if(convert(after,*bb,dest,false,splitAfter,second).failed()||
       convert(after,*aa,dest,false,splitAfter,again).failed()||again!=first||
       convert(after,*aa,recs.getChildFile("Forbidden"),false,splitAfter,unused).wasOk())
        return fail("library-wide retry and destination protection");
    sampler::Instrument one,two;
    if(sampler::Plugin::preparePreset(first,{},one).failed()||sampler::Plugin::preparePreset(second,{},two).failed()||
       one.zones.empty()||two.zones.empty()||!std::filesystem::equivalent(recovery::localPath(one.zones[0].file),recovery::localPath(two.zones[0].file),ec))
        return fail("cross-instrument content deduplication");
    if(two.settings.bendRange!=0||std::abs(two.zones[0].mapping.sfz.hold-.2f)>.001f||two.zones[0].mapping.sfz.lowpassHz!=1200||std::abs(two.zones[0].mapping.gainDb+6.0206f)>.01f)
        return fail("native bank bend, hold, filter and group amplitude round trip");
    if(first.getSiblingFile("Recipes").findChildFiles(File::findFiles,false,"*.pcm.xml").size()!=1)
        return fail("generated checksum-bound local recipe");
    const auto portable=sandbox.getChildFile("G16 portable package");
    if(!first.getParentDirectory().copyDirectoryTo(portable)||
       !defs.moveFileTo(sandbox.getChildFile("Offline G16 definitions"))||
       !recs.moveFileTo(sandbox.getChildFile("Offline G16 samples")))
        return fail("G1.6 portable copy");
    sampler::Instrument offline;
    if(sampler::Plugin::preparePreset(portable.getChildFile(first.getFileName()),{},offline).failed()||offline.zones.size()!=1)
        return fail("G1.6 offline source reload");

    // G1.8: original headerless PCM only, no identical reference WAV.
    {
    const auto reviewDefs=sandbox.getChildFile("G18 definitions");
    const auto reviewSamples=sandbox.getChildFile("G18 samples");
    const auto reviewDest=sandbox.getChildFile("G18 destination");
    if(reviewDefs.createDirectory().failed()||reviewSamples.createDirectory().failed())
        return fail("audition fixture folders");
    const auto reviewPatch=reviewDefs.getChildFile("Celesta synthetic.sfz");
    const auto unrelatedPatch=reviewDefs.getChildFile("Other synthetic.sfz");
    const auto rawOne=reviewSamples.getChildFile("Note A.audio");
    const auto rawTwo=reviewSamples.getChildFile("Note B.audio");
    auto makeTone=[&](const File& file,double hz){
        std::ofstream out(recovery::localPath(file),std::ios::binary);
        if(!out)return false;
        for(int i=0;i<16000;++i){
            const auto v=std::int32_t(12000.0*std::sin(6.283185307179586*hz*i/44100.0));
            recovery::writeLittle(out,std::uint32_t(v),2);
            recovery::writeLittle(out,std::uint32_t(v/2),2);
        }
        return bool(out.flush());
    };
    if(!makeTone(rawOne,440)||!makeTone(rawTwo,660)||
       !reviewPatch.replaceWithText("<region> sample=Note A.audio key=A4 ampeg_attack=6.02385e-009 loop_mode=loop_continuous loop_start=100 loop_end=15000\n<region> sample=Note B.audio key=E5 ampeg_attack=6.02385e-009\n")||
       !unrelatedPatch.replaceWithText("<region> sample=Note A.audio key=A4\n"))
        return fail("audition fixture data");
    Progress reviewBeforeProgress;auto reviewBefore=scan(reviewDefs,reviewBeforeProgress,{},reviewSamples,reviewDest,"GPO4");
    const auto findReview=[&](const Inventory& list,const File& file)->const Definition*{
        const auto canonical=recovery::localFile(std::filesystem::canonical(recovery::localPath(file)));
        for(const auto& d:list.definitions)if(d.source==canonical)return &d;return nullptr;
    };
    auto* reviewItem=findReview(reviewBefore,reviewPatch);
    if(!reviewBefore.complete||!reviewBefore.recoverySources||!reviewItem||
       reviewItem->pendingRaw.size()!=2||reviewItem->compatibility!=Compatibility::unsupported||
       reviewBefore.auditionSupported!=0||reviewBefore.uniqueVerified!=0)
    {
        std::fprintf(stderr,"G1.8 discovery: complete=%d, roots=%d, item=%d, pending=%zu, verified=%d, audition=%d\n",int(reviewBefore.complete),int(bool(reviewBefore.recoverySources)),int(reviewItem!=nullptr),reviewItem?reviewItem->pendingRaw.size():std::size_t(0),reviewBefore.uniqueVerified,reviewBefore.auditionSupported);
        if(reviewItem)std::fprintf(stderr,"%s\n",reviewItem->issues.joinIntoString("\n").toRawUTF8());
        return fail("unapproved raw discovery");
    }
    recovery::AuditionReview review;
    review.roots=reviewBefore.recoverySources;review.definition=reviewItem->source;
    review.destination=reviewDest;review.recordings=reviewItem->pendingRaw;
    std::atomic<bool> reviewCancelled{true},reviewRunning{false};
    if(recovery::prepareAudition(review,reviewCancelled).wasOk()||
       recovery::saveAudition(review,reviewRunning).wasOk())
        return fail("audition cancellation and approval gate");
    if(auto result=recovery::prepareAudition(review,reviewRunning);result.failed()){
        std::fprintf(stderr,"%s\n",result.getErrorMessage().toRawUTF8());return fail("candidate screening");
    }
    int choice=-1;
    for(std::size_t i=0;i<review.choices.size();++i){
        const auto& p=review.choices[i].format;
        if(p.bits==16&&p.channels==2&&!p.bigEndian)choice=int(i);
    }
    if(choice<0||recovery::previewAudition(review,choice,44100,reviewRunning).failed()||
       !review.preview.existsAsFile()||recovery::saveAudition(review,reviewCancelled).wasOk()||
       recovery::saveAudition(review,reviewRunning).failed())
        return fail("preview and explicit checksum-scoped approval");
    {
        std::ifstream audition(recovery::localPath(review.preview),std::ios::binary);
        const auto p=recovery::inspect(audition,std::uint64_t(review.preview.getSize()));
        if(p.bits!=16||p.channels!=2||p.rate!=44100)return fail("preview WAV layout");
    }
    Progress reviewAfterProgress;auto reviewAfter=scan(reviewDefs,reviewAfterProgress,{},reviewSamples,reviewDest,"GPO4");
    const auto* accepted=findReview(reviewAfter,reviewPatch);
    const auto* unrelated=findReview(reviewAfter,unrelatedPatch);
    if(!accepted||!unrelated||accepted->compatibility!=Compatibility::partial||
       unrelated->compatibility!=Compatibility::unsupported||reviewAfter.uniqueVerified!=0||
       reviewAfter.auditionSupported!=2||!accepted->pendingRaw.empty())
        return fail("audition scope and independent verification separation");
    File auditionPreset;
    if(convert(reviewAfter,*accepted,reviewDest,false,reviewAfterProgress,auditionPreset).wasOk()||
       convert(reviewAfter,*accepted,reviewDest,true,reviewAfterProgress,auditionPreset).failed()||
       !auditionPreset.existsAsFile())
        return fail("explicit partial approval and native audition conversion");
    if(!makeTone(rawOne,442))return fail("changed source fixture");
    Progress reviewChangedProgress;auto reviewChanged=scan(reviewDefs,reviewChangedProgress,{},reviewSamples,reviewDest,"GPO4");
    const auto* changed=findReview(reviewChanged,reviewPatch);
    if(!changed||changed->compatibility!=Compatibility::unsupported||changed->pendingRaw.size()!=1||
       reviewChanged.auditionSupported!=1)
        return fail("changed original invalidates only its own approval");
    const auto noise=reviewSamples.getChildFile("Noise.audio");
    std::vector<char> noiseBytes(16384);std::uint32_t rng=0x13572468;
    for(auto& x:noiseBytes){rng=rng*1664525u+1013904223u;x=char(rng>>24);}
    if(!noise.replaceWithData(noiseBytes.data(),noiseBytes.size()))return fail("noise fixture");
    recovery::AuditionReview rejected;rejected.roots=reviewBefore.recoverySources;
    rejected.definition=reviewItem->source;rejected.destination=reviewDest;
    rejected.recordings.emplace(recovery::localFile(std::filesystem::canonical(recovery::localPath(noise))),1);
    if(recovery::prepareAudition(rejected,reviewRunning).wasOk())
        return fail("noise-like unknown data must not be approved");

    }

    {
        // G1.9: source-defined curves survive a recovered preset round-trip;
        // a named bank fallback is scoped to one exact flute program.
        const auto dd=sandbox.getChildFile("G19 definitions");
        const auto ss=sandbox.getChildFile("G19 recordings");
        const auto dest19=sandbox.getChildFile("G19 installed");
        if(dd.createDirectory().failed()||ss.createDirectory().failed())return fail("CC1 fixture folders");
        const auto explicitPatch=dd.getChildFile("Explicit dynamics.sfz");
        const auto flutePatch=dd.getChildFile("Flute Solo V.sfz");
        const auto pianoPatch=dd.getChildFile("Celesta.sfz");
        const auto bank19=dd.getChildFile("GPO.FLT.bank.xml");
        if(!reference.copyFileTo(ss.getChildFile("Tone.wav"))
           ||!explicitPatch.replaceWithText("<control> set_cc1=64 set_cc21=62\n<region> sample=Tone.wav key=C4 amplitude=0 amplitude_cc1=100 amplitude_curvecc1=17 amplitude_smoothcc1=50 amp_veltrack=0 ampeg_release=0 ampeg_release_oncc21=0.157026 ampeg_release_curvecc21=18\n<curve> curve_index=17 v000=0.1 v064=0.6 v127=1\n<curve> curve_index=18 v000=.197826 v062=.490482 v127=1\n")
           ||!flutePatch.replaceWithText("<region> sample=Tone.wav key=C4 amp_veltrack=0\n")
           ||!pianoPatch.replaceWithText("<region> sample=Tone.wav key=C4\n")
           ||!bank19.replaceWithText("<AriaBank vendor=\"Garritan\"><AriaProgram name=\"Standard/1. Woodwinds/1. Flutes/Flute Solo Vib\"><AriaElement path=\"Flute Solo V.sfz\"/></AriaProgram></AriaBank>"))
            return fail("CC1 fixture data");
        Progress p19;auto inv19=scan(dd,p19,{},ss,dest19,"GPO4");
        auto lookup=[&](const File& file)->const Definition*{
            for(const auto& entry:inv19.definitions)if(entry.source.getFileName()==file.getFileName())return &entry;
            return nullptr;
        };
        auto* exp=lookup(explicitPatch);auto* fl=lookup(flutePatch);auto* pc=lookup(pianoPatch);
        if(!inv19.complete||!exp||!fl||!pc||exp->compatibility!=Compatibility::partial
           ||fl->compatibility!=Compatibility::partial||pc->compatibility!=Compatibility::supported)
            return fail("CC1 compatibility and bank scope");
        File explicitPreset,flutePreset,pianoPreset;
        if(convert(inv19,*fl,dest19,false,p19,flutePreset).wasOk()
           ||convert(inv19,*exp,dest19,true,p19,explicitPreset).failed()
           ||convert(inv19,*fl,dest19,true,p19,flutePreset).failed()
           ||convert(inv19,*pc,dest19,false,p19,pianoPreset).failed())
            return fail("CC1 native conversion and fallback approval");
        sampler::Instrument em,fm,pm;
        if(sampler::Plugin::preparePreset(explicitPreset,{},em).failed()
           ||sampler::Plugin::preparePreset(flutePreset,{},fm).failed()
           ||sampler::Plugin::preparePreset(pianoPreset,{},pm).failed()
           ||em.zones.size()!=1||fm.zones.size()!=1||pm.zones.size()!=1)
            return fail("CC1 native preset reload");
        const auto& e=em.zones[0].mapping.sfz;const auto& f=fm.zones[0].mapping.sfz;
        if(!e.cc1GainEnabled||e.cc1Default!=64||std::abs(e.cc1Gain[0]-2.f/128)>1e-5f||std::abs(e.cc1Gain[1]-2.f/128)>1e-5f||std::abs(e.cc1Gain[127]-1.f)>1e-5f
           ||!f.cc1GainEnabled||f.cc1Default!=96||std::abs(f.cc1Gain[0]-2.f/128)>1e-5f||std::abs(f.cc1Gain[1]-2.f/128)>1e-5f||std::abs(f.cc1Gain[127]-1.f)>1e-5f
           ||!e.cc21ReleaseEnabled||e.cc21Default!=62||std::abs(e.cc21ReleaseSeconds[62]-.157026f*.490482f)>1e-6f||e.cc1SmoothMs!=50.f
           ||pm.zones[0].mapping.sfz.cc21ReleaseEnabled||pm.zones[0].mapping.sfz.cc1GainEnabled
           ||fm.settings.pedalMode!=sampler::PedalMode::legato
           ||pm.settings.pedalMode!=sampler::PedalMode::sustain
           ||em.settings.pedalMode!=sampler::PedalMode::sustain)
            return fail("CC1 gain and CC64 pedal-mode serialization; unaffected Celesta");
    }
    {
        // HARPS2 names lack a Standard/ hierarchy; only the Harps profile accepts them.
        const auto bank=sandbox.getChildFile("Synthetic Harps.bank.xml");
        if(!bank.replaceWithText(R"xml(<AriaBank vendor="Garritan" product="Harps">
          <Define name="$sample_dir" value="$Banks/Standard/sample_dir"/>
          <Define name="$DIR" value="$Banks/Standard/sample_dir"/>
          <AriaProgram name="01 Harp/01 Sustain"><AriaElement path="../../Instruments/Sustain.sfz"/></AriaProgram>
        </AriaBank>)xml"))return fail("HARPS bank fixture");
        const auto entries=recovery::readBank(bank,true,recovery::BankProfile::harpsStandard);
        if(entries.size()!=1||entries.front().name!="01 Harp/01 Sustain"
          ||entries.front().macros.at("$DIR")!="$Banks/Standard/sample_dir")
            return fail("HARPS bank profile and macro scope");
        bool rejected=false;
        try{(void)recovery::readBank(bank,true,recovery::BankProfile::legacy);}catch(const std::exception&){rejected=true;}
        if(!rejected)return fail("HARPS must not change legacy bank profile rules");
        std::atomic<bool> cancelled{false};StringArray hashes;rejected=false;
        try{(void)nativegpo::readHarpsReport(File(),JSON::parse(R"json({"operation":"convert","cancelled":false,"library_profile":"HARPS","recordings":[]})json"),cancelled,hashes);}
        catch(const std::exception&){rejected=true;}
        if(!rejected||!hashes.isEmpty())return fail("Incomplete HARPS receipt must be rejected");
    }
    {
        // HARPS2.1: exact scoped separators, CC7 fallback and default-mode gates.
        sfz::Document d;
        sfz::Region region;
        region.ops={{"sample","Synthetic.audio"},{"amplitude_curvecc7","7"},{"amplitude_oncc7","100"},{"amplitude_smoothcc7","50"}};
        d.regions.push_back(region);
        sfz::prepareHarpsReview(d,true,false);
        bool approx=false;const auto curve=sfz::cc1Curve(d,7,approx);
        if(curve[0]!=0||curve[127]!=1||d.regions.size()!=1||d.warnings.empty())
            return fail("HARPS missing CC7 curve fallback");
        sfz::Document gated;
        region.ops={{"sample","Synthetic.audio"},{"locc126","0"},{"hicc126","0"},
            {"locc29","0"},{"hicc29","0"},{"locc99","1"},{"hicc99","127"},
            {"sw_lolast","12"},{"sw_hilast","12"},{"sw_label","Sustain Plucks"},{"polyphony","128"}};
        gated.regions.assign(185,region);
        sfz::prepareHarpsReview(gated,false,true);
        if(gated.regions.size()!=185||gated.regions[0].ops.count("locc126")
            ||gated.regions[0].ops.at("locc99")!="1"||gated.regions[0].ops.at("polyphony")!="128")
            return fail("HARPS default channel mode preserves sample and remaining gates");
        const sfz::Path path("Garritan Salvi 1 Sustain Pedal Mode Mappings/Garritan Harp Ab Mappings 100.sfz");
        const sfz::Loader load=[](const sfz::Path&)->std::optional<std::string>{return "<region> sample=Tone.wav key=60\n-\n";};
        sfz::SourceSyntax syntax;syntax.harpsReviewedDash=true;
        if(!sfz::Parser{}.parse(path,load,8,true,{}, {},syntax).error.empty()
            ||sfz::Parser{}.parse(path,load,8,true).error.empty()
            ||sfz::Parser{}.parse(sfz::Path("Other.sfz"),load,8,true,{}, {},syntax).error.empty())
            return fail("HARPS scoped separator repair");
    }
    std::puts ("Garritan read-only inventory, sampler conversion, MIDI and memory sharing passed.");
    return 0;
}
}

