// SPDX-License-Identifier: GPL-3.0-or-later
#include "../StudioSfz.h"
#include "../StudioSfzModulation.h"
#include <cassert>
#include <cstdio>

using namespace studio::sfz;
int main()
{
    {
        studio::sfz::Document program;
        program.curves[10] = { { "v000", ".5" }, { "v040", "2.7" }, { "v060", "4.4" }, { "v127", "8" } };
        const auto decay = studio::sfz::pianoReleaseDecayCurve (program);
        assert (decay && std::abs ((*decay)[44] - 3.05f) < 1.e-5f && std::abs ((*decay)[127] - 8.01f) < 1.e-5f);
        program.curves[10].erase ("v127");
        assert (! studio::sfz::pianoReleaseDecayCurve (program));
    }

    const Path main = "/library/main.sfz";
    std::map<Path, std::string> fixtures {
        { main, R"sfz(
#define $base Samples
<control> default_path=$base/Orchestra
<global> ampeg_attack=0.025 volume=-3
<master> hivel=100
<group> key=C4 lovel=20
#include "parts/notes.inc"
<group> lokey=F#4 hikey=Gb4
<region> sample=Violin Long G4.wav
<global> key=36
<region> sample=kick.wav
<curve> curve_index=9 v0=0 v127=1
)sfz" },
        { Path ("/library/parts/notes.inc"), R"sfz(
/* comment <region> sample=bad */
<region> sample=First Chair.wav pitch_keycenter=61 // comment
<region> sample="Second Chair.wav" key=D4 hivel=127
)sfz" }
    };
    const Loader load = [&] (const Path& p) -> std::optional<std::string>
    {
        const auto it = fixtures.find (p);
        return it == fixtures.end() ? std::nullopt : std::optional<std::string> (it->second);
    };
    Parser parser;
    auto d = parser.parse (main, load);
    assert (d.error.empty() && d.regions.size() == 4);
    const auto& first = d.regions[0].ops;
    assert (get (first, "sample") == "First Chair.wav");
    assert (get (first, "default_path") == "Samples/Orchestra");
    assert (get (first, "lokey") == "C4" && get (first, "pitch_keycenter") == "61");
    assert (get (first, "lovel") == "20" && get (first, "hivel") == "100");
    assert (get (first, "ampeg_attack") == "0.025");
    assert (get (d.regions[1].ops, "sample") == "Second Chair.wav");
    assert (get (d.regions[1].ops, "hikey") == "D4" && get (d.regions[1].ops, "hivel") == "127");
    assert (get (d.regions[2].ops, "lovel").empty()); // new group clears inherited previous group
    assert (get (d.regions[2].ops, "hivel") == "100"); // master remains
    assert (get (d.regions[3].ops, "hivel").empty()); // new global clears lower scopes
    assert (d.warnings.count ("Unsupported header <curve>"));
    assert (note ("C4") == 60 && note ("c#4") == 61 && note ("Db4") == 61 && note ("C-1") == 0);
    assert (note ("G9") == 127 && ! note ("G#9") && ! note ("60garbage"));
    assert (integer ("+12") == 12 && ! integer ("10.2") && ! integer ("9999999999999"));
    assert (number ("-.5") == -0.5 && ! number ("nan") && ! number ("1.2.3"));
    // Garritan bank/SFZ envelope values may use signed exponent notation.
    if (number ("1.5E+2") != 150 || number ("-2e1") != -20 || number ("1e+-2") || number ("1e2junk")) return 1;
    const auto celestaAttack = number ("6.02385e-009");
    if (! celestaAttack || std::abs (*celestaAttack - 6.02385e-9) > 1e-20
        || number ("+2.5E+2") != 250.0 || number ("-1.25e-2") != -0.0125
        || number ("0e-009") != 0.0 || ! number (".5e1")
        || number ("1e") || number ("1e+") || number ("1e--2")
        || number ("e-9") || number ("1e2e3") || number ("1e2Hz")
        || number ("1e309") || number ("9e308") || number ("1e-999999")
        || integer ("1e2"))
    {
        std::fputs ("Scientific notation regression failed.\n", stderr);
        return 1;
    }
    assert (path ("foo\\bar.wav").generic_string() == "foo/bar.wav");
    assert (! parser.parse (main, load, 2).error.empty());
    fixtures[main] = "#include \"main.sfz\"\n";
    assert (! parser.parse (main, load).error.empty());
    fixtures[main] = "<region> sample=$missing/test.wav";
    assert (! parser.parse (main, load).error.empty());
    fixtures[main] = "#define $a $a\n<region> sample=$a";
    assert (! parser.parse (main, load).error.empty());
    fixtures[main] = "<region> sample=\"unclosed.wav";
    assert (! parser.parse (main, load).error.empty());
    fixtures[main] = "<region> sample=one.wav /* unclosed";
    assert (! parser.parse (main, load).error.empty());
    fixtures[main] = "<group> key=60";
    assert (! parser.parse (main, load).error.empty());
    fixtures[main] = "\xef\xbb\xbf<region> sample=hello world.wav offset=123 loopmode=one_shot";
    d = parser.parse (main, load);
    assert (d.error.empty() && d.regions.size() == 1 && get (d.regions[0].ops, "sample") == "hello world.wav");
    assert (get (d.regions[0].ops, "loop_mode") == "one_shot");
    fixtures[main] = "#include \"parts/notes.inc\"\n";
    fixtures["/library/parts/notes.inc"] = "#include \"nested/mapping.inc\"\n";
    fixtures["/library/parts/nested/mapping.inc"] = "<region> sample=fixture.wav key=C4";
    assert (parser.parse (main, load, 128, true).regions.size() == 1);
    fixtures["/library/parts/nested/mapping.inc"] = "#include \"../notes.inc\"\n";
    assert (! parser.parse (main, load, 128, true).error.empty());
    // Installation macros are opt-in and scoped to a single parse.
    const MacroBindings installed {{"$sample_dir", "/External Disk/Recorded Samples/"}};
    fixtures[main] = "<control> default_path=$sample_dir\n<region> sample=Steinway/Long A4.audio key=A4\n";
    d = parser.parse(main,load,128,true,{},installed);
    assert(d.error.empty() && d.regions.size()==1);
    assert(samplePath(main,d.regions[0].ops)==path("/External Disk/Recorded Samples/Steinway/Long A4.audio"));
    fixtures[main] = "<region> sample=\"$sample_dir/Long A4.audio\"\n";
    d = parser.parse(main,load,128,true,{},installed);
    assert(d.error.empty() && samplePath(main,d.regions[0].ops)==path("/External Disk/Recorded Samples/Long A4.audio"));
    assert(!parser.parse(main,load).error.empty());
    fixtures[main] = "<region> sample=$unrecognized/fixture.wav\n";
    assert(!parser.parse(main,load,128,true,{},installed).error.empty());
    fixtures[main] = "#define $sample_dir /Library/Explicit\n<region> sample=$sample_dir/fixture.wav\n";
    d = parser.parse(main,load,128,true,{},installed);
    assert(d.error.empty() && samplePath(main,d.regions[0].ops)==path("/Library/Explicit/fixture.wav"));

    // Source-defined CC1 dynamics: curve points, defaults, aliases and fades.
    fixtures[main] = "<control> set_cc1=64\n<global> amp_veltrack=0\n<group> amplitude=0 amplitude_oncc1=100 amplitude_curvecc1=17\n<region> sample=soft.wav key=C4\n<group> volume_cc1=-12 xfin_locc1=20 xfin_hicc1=80 xf_cccurve=gain\n<region> sample=loud.wav key=C4\n<curve> curve_index=17 v000=0.1 v064=0.6 v127=1\n";
    d=parser.parse(main,load);
    const auto close=[](double a,double b){return std::abs(a-b)<1e-5;};
    if(!d.error.empty()||d.regions.size()!=2||!hasCc1Gain(d)||d.curves.size()!=1)return 1;
    const auto soft=cc1Gain(d,d.regions[0].ops,false),loud=cc1Gain(d,d.regions[1].ops,false);
    if(!soft.active||!soft.amplitudeMapped||soft.initial!=64||!close(soft.gain[0],.1)
       ||!close(soft.gain[64],.6)||!close(soft.gain[127],1)
       ||!loud.active||loud.amplitudeMapped||loud.gain[20]!=0
       ||!close(loud.gain[127],std::pow(10.,-12./20.)))return 1;
    const auto normal=cc1Gain(d,Opcodes{},false);
    const auto fallback=cc1Gain(d,Opcodes{},true);
    if(normal.active||!fallback.active||!fallback.approximate||fallback.initial!=96
       ||!close(fallback.gain[0],2./128)||!close(fallback.gain[1],2./128)||!close(fallback.gain[127],1))return 1;
    const auto musical=cc1Gain(d,d.regions[0].ops,false,true);
    if(!musical.musicalRange||!close(musical.gain[0],2./128)
       ||!close(musical.gain[1],2./128)||!close(musical.gain[127],1)
       ||!std::is_sorted(musical.gain.begin(),musical.gain.end()))return 1;
    const auto inverted=cc1Gain(d,Opcodes{{"amplitude","100"},{"amplitude_cc1","-100"}},false,true);
    if(inverted.musicalRange||inverted.gain[0]!=1||inverted.gain[127]!=0)return 1;
    const auto fade=cc1Gain(d,Opcodes{{"amplitude","0"},{"amplitude_cc1","100"},{"xfin_locc1","0"},{"xfin_hicc1","127"},{"xf_cccurve","gain"}},false,true);
    if(!fade.musicalRange||fade.gain[0]!=0||!close(fade.gain[127],1))return 1;
    const auto onlyFade=cc1Gain(d,Opcodes{{"xfout_locc1","0"},{"xfout_hicc1","127"},{"xf_cccurve","gain"}},false,true);
    if(onlyFade.musicalRange||onlyFade.gain[0]!=1||onlyFade.gain[127]!=0)return 1;
    // Source group identity alone does not imply a timed choke.
    Document scopedGroups;
    scopedGroups.regions.push_back({Opcodes{{"group","1"},{"polyphony","1"}},1});
    if(!neutralChoke(scopedGroups))return 1;
    scopedGroups.regions[0].ops["off_by"]="1";
    if(neutralChoke(scopedGroups))return 1;
    scopedGroups.regions[0].ops.erase("off_by");
    scopedGroups.regions[0].ops["count"]="2";
    if(neutralChoke(scopedGroups))return 1;
    scopedGroups.regions[0].ops.erase("count");
    scopedGroups.regions[0].ops["group"]="-1";
    if(neutralChoke(scopedGroups))return 1;
    const auto high=cc1Gain(d,Opcodes{{"amplitude","319.32"},{"amplitude_oncc1","100"}},false);
    if(!high.amplitudeMapped||!close(high.gain[0],3.1932)||!close(high.gain[127],4.1932))return 1;
    const auto highMusical=cc1Gain(d,Opcodes{{"amplitude","319.32"},{"amplitude_oncc1","100"}},false,true);
    if(!highMusical.musicalRange||!close(highMusical.gain[0],4.1932*2/128)||!close(highMusical.gain[127],4.1932))return 1;
    bool rejectedCurve=false;
    try{cc1Gain(d,Opcodes{{"amplitude_cc1","100"},{"amplitude_curvecc1","42"}},false);}
    catch(const std::runtime_error&){rejectedCurve=true;}
    if(!rejectedCurve)return 1;
    // Source-bank sustain/legato selection: explicit source overrides,
    // CC64 vs notation CC68, and no broad instrument-name heuristic.
    MacroBindings legatoBank{{"$sustain_sw","off"},{"$midi_legato","<midi> type=com.Garritan.Legacy.MIDI.Legato"},{"$legato_cc","64"}};
    fixtures[main]="<global> sustain_sw=$sustain_sw\n<region> sample=flute.wav key=C4\n$midi_legato\n";
    d=parser.parse(main,load,128,true,{},legatoBank);
    if(!d.error.empty()||!d.legacyLegato||pedalMapping(d,legatoBank,false).mode!=2)return 1;
    legatoBank["$legato_cc"]="68";
    if(pedalMapping(d,legatoBank,false).mode!=1)return 1;
    fixtures[main]="<global> sustain_sw=on\n<region> sample=piano.wav key=C4\n";
    d=parser.parse(main,load);
    if(pedalMapping(d,legatoBank,true).mode!=0)return 1;
    fixtures[main]="<region> sample=one.wav sustain_sw=off\n<region> sample=two.wav sustain_sw=on\n";
    d=parser.parse(main,load);
    if(!pedalMapping(d,{},false).mixed)return 1;
    fixtures[main]="<region> sample=flute.wav sustain_sw=off\n";
    d=parser.parse(main,load);
    if(pedalMapping(d,{},false).mode!=1||pedalMapping(d,{},true).mode!=2)return 1;
    std::puts ("G1.10: source pedal mode, CC64 legato, keyboard sustain and mixed mapping tests passed.");
    // Synthetic source-like CC21 mapping, including the original flute default
    // and observed curve anchors without copying its full definition.
    fixtures[main]="<control> set_cc21=62 set_cc1=80\n<region> sample=flute.wav amplitude=100 amplitude_oncc1=100 amplitude_curvecc1=7 amplitude_smoothcc1=50 ampeg_release=0 ampeg_release_oncc21=0.157026 ampeg_release_curvecc21=11\n<curve> curve_index=7 v000=0.0844604 v127=1\n<curve> curve_index=11 v000=.197826 v062=.490482 v127=1\n";
    d=parser.parse(main,load);
    if(!d.error.empty()||d.regions.size()!=1)return 1;
    const auto released=cc21Release(d,d.regions[0].ops);
    const auto expression=cc1Gain(d,d.regions[0].ops,false,true,true);
    if(!released.active||released.initial!=62||!close(released.seconds[62],.157026*.490482)
       ||!close(released.seconds[127],.157026)||!close(released.seconds[0],.157026*.197826)
       ||!close(expression.gain[127],1)||!close(expression.gain[0],2./128)
       ||expression.initial!=80||expression.smoothMs!=50)return 1;
    std::puts ("G1.12: source CC21 timing, CC1 gain and smoothing passed.");
    fixtures[main]=R"sfz(
<control> set_cc22=64 set_cc20=127
<region> sample=tone.wav ampeg_attack_oncc131=.02 ampeg_release_oncc102=.1
lfo06_wave=1 lfo06_freq=5 lfo06_pitch_oncc22=40 lfo06_pitch_smoothcc22=100
eg07_level0=-1 eg07_time0=0 eg07_level1=0 eg07_time1=.05 eg07_sustain=1
eg07_pitch_oncc140=100 eg07_time1_oncc20=.2
eg07_time1_curvecc20=8 lfo06_eq1freq_oncc23=100
<curve> curve_index=8 v0=0 v127=.5
)sfz";
    d=parser.parse(main,load);
    if(!d.error.empty()||d.regions.size()!=1)return 1;
    const auto translated=translateModulation(d,d.regions[0].ops);
    const auto& p=translated.program;
    using namespace studio::sampler;
    if(!p.active||p.count!=6||!p.lfos[0].enabled||p.egs[0].count!=2||p.egs[0].sustain!=1
        ||!translated.consumed.count("eg07_pitch_oncc140")||!translated.consumed.count("lfo06_eq1freq_oncc23")
        ||!translated.consumed.count("set_cc22"))return 1;
    const auto encoded=encodeMod(p);ModProgram decoded;
    if(encoded.empty()||!decodeMod(encoded,decoded)||encodeMod(decoded)!=encoded||decodeMod(encoded+" trailing",decoded))return 1;
    auto invalid=d.regions[0].ops;invalid["lfo06_freq"]="9999";
    bool rejected=false;try{(void)translateModulation(d,invalid);}catch(const std::exception&){rejected=true;}
    if(!rejected)return 1;
    std::puts("NL3.2/3.3: modulation translation, EQ LFO destinations and bounded codec passed.");
    fixtures[main]=R"sfz(
<effect> type=com.Garritan.Stage.Effect.First vendor_specific=1|2|3|4|5|6|7|8|9|10|.25|.8
<effect> type=com.Plogue.Saturation.Basic param_offset=16
<control> set_cc1=64 set_cc16=0
<region> sample=tone.wav eq1_freq=3000 eq1_bw=4 eq1_gain=-12 eq1_gain_oncc1=18 eq1_gain_smoothcc1=75
fil_type=lpf_4p cutoff=1000 cutoff_oncc131=1200 resonance=.5 pan_law=no_law
lfo07_wave=-1 lfo07_freq=.02 lfo07_eq1freq_oncc23=195000
)sfz";
    d=parser.parse(main,load);
    if(!d.error.empty()||d.regions.size()!=1)return 1;
    const auto timbre=translateModulation(d,d.regions[0].ops);
    const auto effect=sourceEffects(d);
    if(!effect.stageHint||std::abs((*effect.stageHint)[0]+.5f)>1e-6f||std::abs((*effect.stageHint)[1]-.8f)>1e-6f
       ||!timbre.timbre.saturation||timbre.timbre.lowpass!=4||!timbre.timbre.eqEnabled[0]||!timbre.consumed.count("pan_law")||!hasTimbreMod(timbre.program))return 1;
    const auto newCodec=encodeMod(timbre.program);
    if(!decodeMod(newCodec,decoded)||encodeMod(decoded)!=newCodec||!hasTimbreMod(decoded))return 1;
    ModProgram old;old.active=true;old.base[modPitch]=12;
    const auto oldCodec=encodeMod(old);
    if(!oldCodec.starts_with("1 ")||!decodeMod(oldCodec,decoded)||encodeMod(decoded)!=oldCodec||hasTimbreMod(decoded))return 1;
    // JABB3: five concurrent LFOs and three flexible envelopes, including
    // CC feedback into the added slots, must survive codec round trip.
    Opcodes dense;
    for(int i=6;i<=10;++i){
        const auto pre="lfo"+(i<10?std::string("0"):std::string())+std::to_string(i)+"_";
        dense[pre+"wave"]="1";dense[pre+"freq"]="5";dense[pre+"pitch"]="10";
    }
    dense["lfo10_volume_oncc18"]="3";
    for(int i=7;i<=9;++i){
        const auto pre="eg0"+std::to_string(i)+"_";
        dense[pre+"level0"]="0";dense[pre+"level1"]="1";dense[pre+"time1"]=".02";
        dense[pre+"amplitude"]="25";
    }
    dense["eg09_pitch_oncc140"]="100";
    const auto expanded=translateModulation(Document{},dense);
    const auto expandedCodec=encodeMod(expanded.program);
    if(!expanded.program.lfos[4].enabled||expanded.program.egs[2].count!=2
       ||!expandedCodec.starts_with("3 ")||!decodeMod(expandedCodec,decoded)
       ||encodeMod(decoded)!=expandedCodec||decoded.routes[0].target!=lfoParam(4,2))return 1;
    if(decoded.routes[1].target!=egParam(2,8)||decoded.routes[1].source!=140)return 1;
    // The old on-disk EQ and envelope indices remain unchanged for v1/v2.
    static_assert(legacyEgBase==19&&legacyTimbreBase==39&&legacyTimbreLfoBase==54&&legacyParamCount==69);
    static_assert(legacyToCurrent(37)==egParam(1,8)&&legacyToCurrent(65)==eqLfoParam(3,2));
    if(!decodeMod(newCodec,decoded)||decoded.base[eqParam(0,0)]!=3000||decoded.base[eqLfoParam(0,0)]!=0)return 1;
    dense["lfo11_freq"]="5";dense["lfo11_pitch"]="10";
    rejected=false;try{(void)translateModulation(Document{},dense);}catch(const std::exception&){rejected=true;}
    if(!rejected)return 1;
    std::puts("JABB3: expanded independent modulation slots, strict cap and legacy codec passed.");
    Opcodes staticFilter{{"fil_type","lpf_1p"},{"cutoff","1200"},{"resonance","0"}};
    const auto legacyFilter=translateModulation(d,staticFilter);
    if(legacyFilter.legacyLowpassHz!=1200||legacyFilter.timbre.lowpass!=0)return 1;
    staticFilter["cutoff_oncc1"]="1200";
    const auto dynamicFilter=translateModulation(d,staticFilter);
    if(dynamicFilter.legacyLowpassHz!=0||dynamicFilter.timbre.lowpass!=1||!dynamicFilter.consumed.count("cutoff_oncc1"))return 1;
    std::puts("NL3.3: timbre import, stage hint and v1/v2 codec passed.");
    {
        const Path entry="/safe/program.sfz";
        const std::map<Path,std::string> files{
            {entry,"#define $B Prefix\n#include \"nested/part.sfz\"\n"},
            {"/safe/nested/part.sfz","#include \"nested/mapping.sfz\"\n"},
            {"/safe/nested/mapping.sfz","<region> sample=$B_file.audio\n"}};
        const Loader loader=[&](const Path& f)->std::optional<std::string>{
            const auto found=files.find(f);
            return found==files.end()?std::nullopt:std::optional<std::string>(found->second);
        };
        const Resolver resolver=[&](const Path& f){return files.count(f)?f:Path{};};
        SourceSyntax syntax;
        syntax.allowEntryRelativeFallback=true;
        syntax.filenamePrefixes={"$B"};
        const auto advanced=parser.parse(entry,loader,8192,true,resolver,{},syntax);
        if(!advanced.error.empty()||advanced.regions.size()!=1
            ||get(advanced.regions[0].ops,"sample")!="Prefix_file.audio")return 1;
        if(parser.parse(entry,loader,8192,true,resolver).error.empty())return 1;
    }
    {
        Opcodes o{{"lorand","0.333333"},{"hirand","0.666666"}};
        const auto bounds=jabbRandomGate(o);
        assert(std::abs(bounds.first-.333333)<1e-9&&std::abs(bounds.second-.666667)<1e-9);
        assert(jabbChokeOpcode("off_mode","fast")&&jabbChokeOpcode("off_mode","normal")&&!jabbChokeOpcode("off_mode","bad"));
        assert(!timedChokeOpcode("off_mode","fast"));
        Opcodes amp{{"amplitude_oncc1","127"}};
        assert(cc1Gain(d,amp,false,false,false,true).gain[127]>2);
        bool rejected=false;try{cc1Gain(d,amp,false);}catch(...){rejected=true;}assert(rejected);
        Opcodes wide{{"eq3_gain","25.142"},{"eq2_freq_oncc27","52340.2"},{"amplitude_oncc129","500"}};
        auto mod=translateModulation(d,wide,false,false,true);
        assert(mod.program.active&&mod.consumed.count("eq3_gain")&&mod.consumed.count("eq2_freq_oncc27")&&mod.consumed.count("amplitude_oncc129"));
        rejected=false;try{translateModulation(d,wide);}catch(...){rejected=true;}assert(rejected);
        rejected=false;try{jabbRandomGate({{"lorand","0.9"},{"hirand","0.1"}});}catch(...){rejected=true;}assert(rejected);
    }
    {
        Document combo,donor;
        for(int id:{9,10}){
            auto& c=donor.curves[id];c["curve_index"]=std::to_string(id);
            for(int i=0;i<128;++i)c["v"+std::to_string(i)]=std::to_string(double(i)/127);
        }
        Opcodes region{{"sample","fixture.wav"},{"ampeg_attack_curvecc131","10"},{"eg06_level1_curvecc131","9"}};
        for(int i=0;i<28;++i){combo.regions.push_back({region,0});donor.regions.push_back({region,0});}
        auto bad=combo;bad.regions[0].ops["sample"]="unmatched.wav";
        bool rejected=false;try{repairJabbAccordionCurves(bad,donor);}catch(...){rejected=true;}assert(rejected);
        repairJabbAccordionCurves(combo,donor);
        assert(combo.curves.at(9)==donor.curves.at(9)&&combo.curves.at(10)==donor.curves.at(10));
    }
    std::puts ("SFZ parser: inheritance, includes, macros, spaces, MIDI notes, aliases and malformed input passed.");
}
