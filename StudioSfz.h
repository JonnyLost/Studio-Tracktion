// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <array>
#include <iterator>
#include <initializer_list>
#include <stdexcept>
#include <charconv>
#include <cmath>
#include <cctype>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace studio::sfz
{
using Path = std::filesystem::path;
using Opcodes = std::map<std::string, std::string>;
struct Region { Opcodes ops; int line = 0; };
struct Document
{
    std::vector<Region> regions;
    std::map<int,Opcodes> curves;
    std::vector<Opcodes> effects; // Audit metadata, never execute vendor DSP.
    std::set<int> ambiguousCurves;
    bool legacyLegato=false;
    std::set<std::string> warnings;
    std::string error;
};
using Loader = std::function<std::optional<std::string>(const Path&)>;
using Resolver = std::function<Path(const Path&)>;
using MacroBindings = std::map<std::string, std::string>;
inline bool space (char c) { return std::isspace (static_cast<unsigned char> (c)) != 0; }
inline bool ident (char c) { return std::isalnum (static_cast<unsigned char> (c)) != 0 || c == '_'; }
inline std::string trim (std::string_view s)
{
    while (! s.empty() && space (s.front())) s.remove_prefix (1);
    while (! s.empty() && space (s.back())) s.remove_suffix (1);
    return std::string (s);
}
inline std::string lower (std::string s)
{
    for (auto& c : s) c = static_cast<char> (std::tolower (static_cast<unsigned char> (c)));
    return s;
}
inline Path path (std::string s)
{
    std::replace (s.begin(), s.end(), '\\', '/');
    return std::filesystem::u8path (s);
}
inline std::optional<int> integer (std::string_view s)
{
    if (! s.empty() && s.front() == '+') s.remove_prefix (1);
    int v = 0;
    auto r = std::from_chars (s.data(), s.data() + s.size(), v);
    if (r.ec != std::errc() || r.ptr != s.data() + s.size()) return {};
    return v;
}
inline std::optional<double> number (std::string_view s)
{
    // Locale-independent decimal/scientific grammar. Reject malformed
    // exponents, non-finite values, trailing text and numeric overflow.
    if (s.empty() || s.size() > 128) return {};
    bool negative = false;
    if (s.front() == '+' || s.front() == '-') { negative = s.front() == '-'; s.remove_prefix (1); }
    const auto exponentAt = s.find_first_of ("eE");
    const auto mantissa = s.substr (0, exponentAt);
    int exponent = 0;
    if (exponentAt != std::string_view::npos)
    {
        auto e = s.substr (exponentAt + 1);
        bool exponentNegative = false;
        if (! e.empty() && (e.front() == '+' || e.front() == '-'))
        {
            exponentNegative = e.front() == '-';
            e.remove_prefix (1);
        }
        if (e.empty()) return {};
        for (const char ch : e)
        {
            if (ch < '0' || ch > '9') return {};
            exponent = exponent * 10 + (ch - '0');
            if (exponent > 308) return {};
        }
        if (exponentNegative) exponent = -exponent;
    }
    double v = 0, scale = 1;
    bool dot = false, digit = false;
    for (char ch : mantissa)
    {
        if (ch == '.' && ! dot) { dot = true; continue; }
        if (ch < '0' || ch > '9') return {};
        digit = true;
        if (dot) { scale *= 0.1; v += (ch - '0') * scale; }
        else v = v * 10 + ch - '0';
        if (! std::isfinite (v)) return {};
    }
    if (! digit) return {};
    const double value = exponent == 0 ? v : v * std::pow (10.0, exponent);
    if (! std::isfinite (value) || (v != 0 && value == 0)) return {};
    return negative ? -value : value;
}
inline std::optional<int> note (std::string_view s)
{
    if (auto n = integer (s); n && *n >= 0 && *n <= 127) return n;
    if (s.size() < 2) return {};
    const auto c = static_cast<char> (std::tolower (static_cast<unsigned char> (s.front())));
    constexpr int pitch[] { 9, 11, 0, 2, 4, 5, 7 };
    if (c < 'a' || c > 'g') return {};
    int p = pitch[c - 'a'];
    s.remove_prefix (1);
    if (! s.empty() && (s.front() == '#' || s.front() == 'b' || s.front() == 'B'))
    { p += s.front() == '#' ? 1 : -1; s.remove_prefix (1); }
    const auto octave = integer (s);
    if (! octave || *octave < -2 || *octave > 10) return {};
    p += 12 * (*octave + 1);
    if (p < 0 || p > 127) return {};
    return p;
}
inline std::string get (const Opcodes& o, std::string_view key, std::string fallback = {})
{
    const auto found = o.find (std::string (key));
    return found == o.end() ? fallback : found->second;
}

inline const std::set<std::string>& translatedOpcodes()
{
    static const std::set<std::string> supported {
        "sample", "default_path", "lokey", "hikey", "pitch_keycenter", "lovel", "hivel",
        "offset", "end", "loop_mode", "loop_start", "loop_end", "loop_crossfade", "loop_type",
        "volume", "tune", "transpose", "pitch_keytrack", "pan", "amp_veltrack",
        "ampeg_attack", "ampeg_decay", "ampeg_sustain", "ampeg_release",
        "xfin_lovel", "xfin_hivel", "xfout_lovel", "xfout_hivel", "xf_velcurve",
        "trigger", "seq_length", "seq_position", "sw_last", "sw_lolast", "sw_hilast", "sw_default", "sw_lokey", "sw_hikey",
        "sw_label", "group_label", "region_label", "lochan", "hichan"
    };    return supported;
}

// In the absence of any choke group or off_by/count relationship, group
// zero and associated off-envelope settings cannot gate a region.
inline bool neutralChoke(const Document& d)
{
    for(const auto& region:d.regions){
        const auto& o=region.ops;
        // A positive group ID alone establishes a source voice scope, not
        // a choke relationship. Keep explicit off_by/count conservative,
        // and never classify malformed group IDs as harmless.
        const auto group=integer(get(o,"group","0"));
        if(!group||*group<0||o.count("off_by")||o.count("count"))return false;
    }
    return true;
}

 // G1.9: bounded translation of source-defined CC1 gain. A lookup table
 // contains linear amplitude factors; it is prepared off the audio thread.
 inline bool cc1GainOpcode(const std::string& key)
 {
     static const std::set<std::string> keys{
         "amplitude_oncc1","amplitude_cc1","amplitude_curvecc1","amplitude_smoothcc1",
         "volume_oncc1","volume_cc1","gain_oncc1","gain_cc1","volume_curvecc1",
         "xfin_locc1","xfin_hicc1","xfout_locc1","xfout_hicc1","xf_cccurve",
         "set_cc1","set_hdcc1"
     };
     return keys.count(key)!=0;
 }
 inline bool hasCc1Gain(const Opcodes& o)
 {
     for(const auto* k:{"amplitude_oncc1","amplitude_cc1","volume_oncc1","volume_cc1",
                      "gain_oncc1","gain_cc1","xfin_locc1","xfin_hicc1","xfout_locc1","xfout_hicc1"})
         if(o.count(k))return true;
     return false;
 }
 inline bool hasCc1Gain(const Document& d)
 {
     return std::any_of(d.regions.begin(),d.regions.end(),[](const auto& r){return hasCc1Gain(r.ops);});
 }
 struct Cc1Gain
 {
     bool active=false, amplitudeMapped=false, approximate=false, musicalRange=false;
     int initial=0;
     float smoothMs=5;
     std::array<float,128> gain{};
 };
 inline std::array<double,128> cc1Curve(const Document& d,int id,bool& approximate)
 {
     std::array<double,128> values{};
     if(id>=0&&id<=6){
         for(int i=0;i<128;++i){
             const double t=double(i)/127;
             switch(id){
                 case 0: values[i]=t;break;
                 case 1: values[i]=2*t-1;break;
                 case 2: values[i]=1-t;break;
                 case 3: values[i]=1-2*t;break;
                 case 4: values[i]=t*t;approximate=true;break;
                 case 5: values[i]=std::sqrt(t);approximate=true;break;
                 case 6: values[i]=std::sqrt(1-t);approximate=true;break;
             }
         }
         return values;
     }
     const auto it=d.curves.find(id);
     if(it==d.curves.end()||d.ambiguousCurves.count(id))
         throw std::runtime_error("Missing or ambiguous CC1 curve "+std::to_string(id));
     std::map<int,double> points{{0,0},{127,1}};
     std::set<int> seen;
     for(const auto& [key,value]:it->second){
         if(key=="curve_index")continue;
         const auto index=key.starts_with("v")?integer(std::string_view(key).substr(1)):std::nullopt;
         const auto v=number(value);
         if(!index||*index<0||*index>127||!v||*v < -1||*v > 1||!seen.insert(*index).second)
             throw std::runtime_error("Unsupported CC1 curve point: "+key);
         points[*index]=*v;
     }
     for(auto lo=points.begin(),hi=std::next(lo);hi!=points.end();++lo,++hi)
         for(int i=lo->first;i<=hi->first;++i)
             values[i]=lo->second+(hi->second-lo->second)*double(i-lo->first)/double(hi->first-lo->first);
     return values;
 }
 // Curve 10 on the audited Concert D has values in seconds. Only
 // expose its control when the local source defines the full range.
 inline std::optional<std::array<float, 128>> pianoReleaseDecayCurve (const Document& document)
 {
     const auto found = document.curves.find (10);
     if (found == document.curves.end() || document.ambiguousCurves.count (10)) return {};
     std::map<int, double> points;
     for (const auto& [key, raw] : found->second)
     {
         if (key == "curve_index") continue;
         const auto index = key.starts_with ("v") ? integer (std::string_view (key).substr (1)) : std::nullopt;
         const auto seconds = number (raw);
         if (! index || *index < 0 || *index > 127 || ! seconds || *seconds < 0 || *seconds > 99.99
             || ! points.emplace (*index, *seconds).second) return {};
     }
     if (! points.count (0) || ! points.count (127)) return {};
     std::array<float, 128> result {};
     for (auto lower = points.begin(), upper = std::next (lower); upper != points.end(); ++lower, ++upper)
         for (int i = lower->first; i <= upper->first; ++i)
             result[static_cast<std::size_t> (i)] = static_cast<float> (.01
                 + std::lerp (lower->second, upper->second, double (i - lower->first) / (upper->first - lower->first)));
     return result;
 }

 inline Cc1Gain cc1Gain(const Document& d,const Opcodes& o,bool fallback,bool musicalDynamics=false,bool garritanFluteExpression=false,bool jabbReviewed=false)
 {
     Cc1Gain result;
     result.active=hasCc1Gain(o)||fallback;
     if(!result.active)return result;
     auto val=[&](const char* key,double def,double low,double high){
         if(!o.count(key))return def;
         auto v=number(get(o,key));
         if(!v||*v<low||*v>high)throw std::runtime_error(std::string("Invalid CC1 mapping: ")+key);
         return *v;
     };
     auto whole=[&](const char* key,int def,int low,int high){
         if(!o.count(key))return def;
         auto v=integer(get(o,key));
         if(!v||*v<low||*v>high)throw std::runtime_error(std::string("Invalid CC1 mapping: ")+key);
         return *v;
     };
     auto depth=[&](std::initializer_list<const char*> aliases,double low,double high){
         std::optional<double> result;
         for(auto key:aliases)if(o.count(key)){
             auto v=val(key,0,low,high);
             if(result&&*result!=v)throw std::runtime_error("Conflicting CC1 modulation aliases.");
             result=v;
         }
         return result;
     };
     result.initial=whole("set_cc1",fallback?96:0,0,127);
     result.smoothMs=float(val("amplitude_smoothcc1",5,0,10000));
     if(o.count("set_hdcc1")){
         const auto hd=int(std::lround(127*val("set_hdcc1",0,0,1)));
         if(o.count("set_cc1")&&hd!=result.initial)throw std::runtime_error("Conflicting CC1 defaults.");
         result.initial=hd;
     }
     if(fallback){
         result.approximate=true;
         result.musicalRange=true;
         // MIDI carries 0..127; the requested musical scale is 2..128.
         // The two lowest positions share ppp, and maximum is original fff.
         for(int i=0;i<128;++i)result.gain[i]=float(std::max(1,i)+1)/128.f;
         return result;
     }
     const auto amp=depth({"amplitude_oncc1","amplitude_cc1"},-100,jabbReviewed?127:100);
     const auto db=depth({"volume_oncc1","volume_cc1","gain_oncc1","gain_cc1"},-144,48);
     result.amplitudeMapped=amp.has_value();
     const auto ac=cc1Curve(d,amp?whole("amplitude_curvecc1",0,0,254):0,result.approximate);
     const auto vc=cc1Curve(d,db?whole("volume_curvecc1",0,0,254):0,result.approximate);
     const double base=amp?val("amplitude",100,0,2000)/100:1;
     const bool fadeIn=o.count("xfin_locc1")||o.count("xfin_hicc1");
     const bool fadeOut=o.count("xfout_locc1")||o.count("xfout_hicc1");
     const int il=whole("xfin_locc1",0,0,127),ih=whole("xfin_hicc1",127,0,127);
     const int ol=whole("xfout_locc1",0,0,127),oh=whole("xfout_hicc1",127,0,127);
     if(il>ih||ol>oh)throw std::runtime_error("Reversed CC1 crossfade endpoints.");
     const auto fadeCurve=lower(get(o,"xf_cccurve","power"));
     if((fadeIn||fadeOut)&&fadeCurve!="gain"&&fadeCurve!="power")
         throw std::runtime_error("Unsupported CC1 crossfade curve.");
     auto ramp=[](int i,int low,int high){return high==low?(i>=high?1.0:0.0):std::clamp(double(i-low)/double(high-low),0.0,1.0);};
     std::array<double,128> level{};
     for(int i=0;i<128;++i){
         // The inspected GPO4 flute uses Legacy.MIDI.Expression and a
         // full-depth 100% authored curve. Treat that curve as a relative
         // expression scale, not an additive +100% boost. This is a
         // scoped native approximation, not a generic SFZ semantic change.
         const bool fluteExpression=garritanFluteExpression&&amp&&*amp==100&&get(o,"amplitude_curvecc1")=="7";
         const double a=std::max(0.0,fluteExpression?base*ac[i]:base+(amp?*amp*.01*ac[i]:0));
         if(fluteExpression)result.approximate=true;
         const double boost=db?std::pow(10.0,*db*vc[i]/20.0):1;
         level[i]=a*boost;
     }
     // Expand ordinary rising dynamics only. Do not normalize inverted,
     // nonmonotonic or crossfade-only maps. Apply the musical range BEFORE
     // the explicit sample-layer crossfade so silent layers stay silent.
     if(musicalDynamics&&(amp||db)&&level[127]>0&&
        level[127]-level[1]>1e-8*std::max(1.0,level[127])&&
        std::is_sorted(level.begin(),level.end())){
         const double peak=std::min(level[127],16.0),low=level[1],range=level[127]-low;
         const double ppp=peak*(2.0/128.0);
         for(int i=0;i<128;++i){
             const double t=std::clamp((level[std::max(1,i)]-low)/range,0.0,1.0);
             level[i]=ppp+(peak-ppp)*t;
         }
         result.musicalRange=true;
         result.approximate=true; // intentional owner-requested response change
     }
     for(int i=0;i<128;++i){
         double fade=(fadeIn?ramp(i,il,ih):1)*(fadeOut?1-ramp(i,ol,oh):1);
         if(fadeCurve=="power")fade=std::sqrt(fade);
         const double gain=level[i]*fade;
         if(gain>16)result.approximate=true;
         result.gain[i]=float(std::clamp(gain,0.0,16.0));
     }
     return result;
 }

// 0 = ordinary sustain, 1 = disabled, 2 = CC64 manual legato.
// Explicit source sustain switches win. Mixed switches are reported separately.
struct PedalMapping { int mode=0; bool mixed=false, approximate=false; };
inline PedalMapping pedalMapping(const Document& d,const MacroBindings& macros,bool knownFlute)
{
    auto macro=[&](const char* key){
        auto it=macros.find(key);return it==macros.end()?std::string{}:trim(it->second);
    };
    const auto bankSwitch=lower(macro("$sustain_sw"));
    const auto bankLegato=macro("$midi_legato");
    const auto cc=macro("$legato_cc");
    const bool marked=d.legacyLegato||bankLegato.find("com.Garritan.Legacy.MIDI.Legato")!=std::string::npos;
    bool on=false,off=false,unspecified=false;
    for(const auto& region:d.regions){
        auto value=lower(get(region.ops,"sustain_sw",bankSwitch));
        if(value=="on")on=true;
        else if(value=="off")off=true;
        else unspecified=true;
    }
    if(on&&(off||unspecified))return {0,true,false};
    if(off&&unspecified)return {0,true,false};
    if(on)return {};
    // Do not map notation banks that explicitly use another controller.
    if(!cc.empty()&&cc!="64")return {off?1:0,false,false};
    if((off&&marked)||knownFlute||(d.legacyLegato&&!on))
        return {2,false,true};
    return {off?1:0,false,false};
}
// Source-authored release-time controller: seconds = base + depth * curve(CC21).
struct Cc21Release {
    bool active=false, approximate=false;
    int initial=0;
    std::array<float,128> seconds{};
};
inline bool cc21ReleaseOpcode(const std::string& key)
{
    return key=="ampeg_release_oncc21"||key=="ampeg_release_curvecc21"||key=="set_cc21";
}
inline Cc21Release cc21Release(const Document& d,const Opcodes& o)
{
    Cc21Release result;
    result.active=o.count("ampeg_release_oncc21")!=0;
    if(!result.active){
        if(o.count("ampeg_release_curvecc21"))throw std::runtime_error("CC21 release curve without depth.");
        return result;
    }
    const auto base=number(get(o,"ampeg_release","0.001"));
    const auto depth=number(get(o,"ampeg_release_oncc21"));
    const auto id=integer(get(o,"ampeg_release_curvecc21","0"));
    const auto initial=integer(get(o,"set_cc21","0"));
    if(!base||!depth||!id||!initial||*base<0||*base>100||*depth < -100||*depth>100
       ||*id<0||*id>254||*initial<0||*initial>127)
        throw std::runtime_error("Invalid CC21 release mapping.");
    result.initial=*initial;
    const auto curve=cc1Curve(d,*id,result.approximate);
    for(int i=0;i<128;++i){
        const double seconds=*base+*depth*curve[i];
        if(seconds<0||seconds>100)result.approximate=true;
        result.seconds[i]=float(std::clamp(seconds,0.,100.));
    }
    return result;
}
// NL3.1: known GPO4 timed choke family. Do not silently accept other
// proprietary shapes, modes or controller-driven group relationships.
inline bool timedChokeOpcode(const std::string& key,const std::string& value)
{
    if(key=="group"||key=="off_by"){const auto v=integer(value);return v&&*v>=0;}
    if(key=="off_mode")return lower(value)=="time";
    if(key=="off_time"){const auto v=number(value);return v&&*v>=0&&*v<=100;}
    if(key=="off_shape")return number(value)==std::optional<double>(0.0);
    if(key=="off_curve")return integer(value)==std::optional<int>(10);
    return false;
}
// Source random gates use one common draw per event. Audited JABB upper
// endpoints are rounded down to six decimals; close only that tiny gap.
inline std::pair<double,double> jabbRandomGate(const Opcodes& o)
{
    const auto lo=number(get(o,"lorand","0")),hi=number(get(o,"hirand","1"));
    if(!lo||!hi||*lo<0||*hi>1||*lo>*hi)throw std::runtime_error("Invalid source random gate.");
    return {*lo,std::min(1.,*hi+(*hi<1?0.000001:0.))};
}
inline void repairJabbAccordionCurves(Document& combo,const Document& donor)
{
    for(int id:{9,10}){
        if(combo.curves.count(id)||combo.ambiguousCurves.count(id)||donor.ambiguousCurves.count(id)
           ||!donor.curves.count(id)||donor.curves.at(id).size()!=129)
            throw std::runtime_error("JABB Accordion companion curve differs from audited missing-curve case.");
        bool approx=false;(void)cc1Curve(donor,id,approx);
        if(approx)throw std::runtime_error("JABB Accordion companion curve is approximate.");
    }
    int matches=0;
    for(const auto& region:combo.regions){
        const auto& o=region.ops;
        if(get(o,"ampeg_attack_curvecc131")!="10"&&get(o,"eg06_level1_curvecc131")!="9")continue;
        if(get(o,"ampeg_attack_curvecc131")!="10"||get(o,"eg06_level1_curvecc131")!="9")
            throw std::runtime_error("JABB Accordion unexpected route combination.");
        const auto found=std::any_of(donor.regions.begin(),donor.regions.end(),[&](const auto& r){
            const auto& c=r.ops;
            for(auto k:{"sample","offset","lokey","hikey","pitch_keycenter","loop_start","loop_end",
                       "ampeg_attack_oncc131","ampeg_attack_curvecc131","eg06_level1_oncc131","eg06_level1_curvecc131"})
                if(get(o,k)!=get(c,k))return false;
            return true;
        });
        if(!found)throw std::runtime_error("JABB Accordion companion recording or route does not match.");
        ++matches;
    }
    if(matches!=28)throw std::runtime_error("JABB Accordion companion region count differs from audit.");
    for(int id:{9,10})combo.curves.emplace(id,donor.curves.at(id));
    combo.warnings.insert("JABB5 review: missing keyboard-combination curves 9 and 10 recovered from matching local standalone Accordion recordings and modulation routes. Verify articulation response.");
}
inline bool jabbChokeOpcode(const std::string& key,const std::string& value)
{
    return timedChokeOpcode(key,value)||(key=="off_mode"&&(value=="fast"||value=="normal"));
}
inline bool recoveryOpcode(const std::string& key,const std::string& value,bool neutral)
{
    if(cc1GainOpcode(key)||cc21ReleaseOpcode(key))return true;
    if(neutral&&(key=="group"||key=="off_mode"||key=="off_time"||key=="off_shape"||key=="off_curve"))return true;
    if(key=="sustain_sw")return lower(value)=="on"||lower(value)=="off";
    if(key=="amplitude"||key=="group_amplitude"||key=="ampeg_hold"||key=="bend_up"||key=="bend_down")return true;
    if(key=="fil_type")return lower(value)=="lpf_1p";
    if(key=="cutoff")return true;
    if(key=="resonance")return number(value)==std::optional<double>(0.0);
    return false;
}

inline Path samplePath (const Path& definition, const Opcodes& ops)
{
    return (definition.parent_path() / path (get (ops, "default_path")) / path (get (ops, "sample"))).lexically_normal();
}

struct SourceSyntax
{
    int includeFiles = 64;
    bool allowEntryRelativeFallback = false;
    std::set<std::string> filenamePrefixes;
    bool ioReviewedHeaderComments = false;
    int worldSyntaxRepair = 0; // Checksum-scoped entry-source repair.
    bool harpsReviewedDash = false; // Scoped Harps source separator repair.
    bool worldDense = false;   // Exact inspected Chu-daiko source only.

};

inline bool repairWorldEntrySyntax(std::string& data,int repair)
{
    if(!repair)return true;
    auto bounds=[&](int target)->std::optional<std::pair<std::size_t,std::size_t>>{
        std::size_t start=0;
        for(int line=1;line<target;++line){const auto next=data.find('\n',start);if(next==std::string::npos)return {};start=next+1;}
        const auto end=data.find('\n',start);
        return std::pair{start,(end==std::string::npos?data.size():end)-start};
    };
    if(repair==2){
        for(int target:{292,425,596}){
            const auto span=bounds(target);if(!span)return false;
            const auto [start,len]=*span;const auto line=data.substr(start,len);
            const auto i=line.find_first_not_of(" \t\r");
            if(i==std::string::npos||line[i]!='a'||line.find_first_not_of(" \t\r",i+1)!=std::string::npos)return false;
            data[start+i]=' ';
        }
        return true;
    }
    if(repair==4){
        const auto source=bounds(157),global=bounds(46);if(!source||!global)return false;
        const auto [start,len]=*source;const auto [gstart,glen]=*global;
        const std::string domain="sw_lokey=24  sw_hikey=36  sw_default=24";
        const auto line=data.substr(start,len),gline=data.substr(gstart,glen);
        if((line!=domain&&line!=domain+"\r")||(gline!="<global>"&&gline!="<global>\r"))return false;
        data.replace(start,domain.size(),domain.size(),' ');
        data.insert(gstart+8," "+domain);
        return true;
    }
    const int target=repair==1?17:repair==3?59:0;
    if(!target)return false;
    const auto span=bounds(target);if(!span)return false;
    const auto [start,len]=*span;const auto line=data.substr(start,len);
    if(repair==1){
        if(line.find("set_cc01=99")==std::string::npos||line.find_first_not_of(" \t")!=line.find("set_cc01=99"))return false;
        data.insert(start,"<control> ");
    }else{
        const std::string bad="<effect>\xcb\x99";
        const auto i=line.find(bad);
        if(i==std::string::npos)return false;
        data.erase(start+i+8,2);
    }
    return true;
}

class Parser
{
public:
    Document parse (const Path& source, const Loader& load, int limit = 128, bool nestedRelative = false, Resolver resolver = {}, MacroBindings initialMacros = {}, SourceSyntax sourceSyntax = {})
    {
        doc = {}; defines = std::move(initialMacros); active.clear(); bytes = files = 0;
        global.clear(); master.clear(); group.clear(); region.clear(); control.clear(); curve.clear(); ignoredHeader.clear();
        section = Section::none; line = regionLine = 1; root = source.parent_path();
        relativeIncludes = nestedRelative; resolve = std::move(resolver); syntax = std::move(sourceSyntax);
        regionLimit = std::clamp (limit, 1, syntax.worldDense?9216:8192);
        std::string flat;
        if (! expand (source.lexically_normal(), load, flat, 0)) return std::move (doc);
        lex (flat);
        finish();
        if (doc.error.empty() && doc.regions.empty()) doc.error = "No SFZ regions found.";
        return std::move (doc);
    }
private:
    enum class Section { none, control, global, master, group, region, curve, ignored };
    Section section = Section::none;
    Document doc;
    Path root;
    bool relativeIncludes = false;
    Resolver resolve;
    SourceSyntax syntax;
    std::map<std::string, std::string> defines;
    std::set<Path> active;
    Opcodes control, global, master, group, region, curve;
    std::string ignoredHeader;
    int line = 1, regionLine = 1, regionLimit = 128, files = 0;
    std::size_t bytes = 0;
    static constexpr std::size_t maxBytes = 8 * 1024 * 1024;

    bool fail (std::string message)
    {
        if (doc.error.empty()) doc.error = std::move (message);
        return false;
    }
    bool substitute (std::string& s)
    {
        // Expand whole variable names only, including macros used in paths.
        for (int pass = 0; pass < 16; ++pass)
        {
            std::string next;
            bool changed = false;
            for (std::size_t p = 0; p < s.size();)
            {
                if (s[p] != '$') { next += s[p++]; continue; }
                auto end = p + 1;
                while (end < s.size() && ident (s[end])) ++end;
                if (end == p + 1) { next += s[p++]; continue; }
                const auto name = s.substr (p, end - p);
                const auto it = defines.find (name);
                if (it != defines.end()) next += it->second;
                else
                {
                    // Explicitly opted-in filename stems may concatenate at an
                    // underscore boundary. Whole-name definitions take precedence.
                    auto separator = name.rfind('_');
                    auto prefix = defines.end();
                    while (separator != std::string::npos && separator > 0)
                    {
                        const auto candidate = name.substr(0, separator);
                        if (syntax.filenamePrefixes.count(candidate))
                        {
                            prefix = defines.find(candidate);
                            if (prefix != defines.end()) break;
                        }
                        separator = name.rfind('_', separator - 1);
                    }
                    if (prefix == defines.end()) return fail ("Undefined SFZ macro: " + name);
                    next += prefix->second + name.substr(separator);
                }
                p = end; changed = true;
                if (next.size() > maxBytes) return fail ("Expanded SFZ exceeds size limit.");
            }
            s = std::move (next);
            if (! changed) return true;
        }
        return fail ("Recursive SFZ macro.");
    }
    bool expand (const Path& requested, const Loader& load, std::string& out, int depth)
    {
        const auto source = resolve ? resolve(requested) : requested;
        if(source.empty())return fail("Missing or ambiguous SFZ dependency: " + requested.string());
        if (depth >= 16 || ++files > std::clamp(syntax.includeFiles, 1, 512) || active.count (source))
            return fail ("SFZ include cycle or include limit: " + source.string());
        auto data = load (source);
        if (! data) return fail ("Cannot read SFZ definition: " + source.string());
        if(depth==0&&syntax.worldSyntaxRepair){
            if(!repairWorldEntrySyntax(*data,syntax.worldSyntaxRepair))return fail("Reviewed World syntax repair no longer matches local source.");
            doc.warnings.insert("WORLD2.5 review: exact entry-source syntax defect corrected in memory; original source unchanged.");
        }
        if (data->size() > maxBytes - bytes) return fail ("SFZ definition exceeds size limit.");
        bytes += data->size(); active.insert (source);
        std::string clean;
        clean.reserve (data->size());
        bool quote = false;
        for (std::size_t p = 0; p < data->size();)
        {
            const char c = (*data)[p];
            if (p == 0 && data->compare (0, 3, "\xef\xbb\xbf") == 0) { p += 3; continue; }
            if (! quote && c == '/' && p + 1 < data->size() && (*data)[p + 1] == '/')
            { while (p < data->size() && (*data)[p] != '\n') ++p; continue; }
            if (! quote && c == '/' && p + 1 < data->size() && (*data)[p + 1] == '*')
            {
                auto end = data->find ("*/", p + 2);
                if (end == std::string::npos) return fail ("Unclosed SFZ comment.");
                clean += ' ';
                for (; p < end + 2; ++p) if ((*data)[p] == '\n') clean += '\n';
                continue;
            }
            if (c == '"') quote = ! quote;
            clean += c; ++p;
        }
        if (quote) return fail ("Unclosed SFZ quote.");
        for (std::size_t pos = 0; pos < clean.size();)
        {
            auto end = clean.find ('\n', pos);
            if (end == std::string::npos) end = clean.size();
            auto row = trim (std::string_view (clean).substr (pos, end - pos));
            pos = end == clean.size() ? end : end + 1;
            if(syntax.harpsReviewedDash && row=="-" &&
                source.parent_path().filename()=="Garritan Salvi 1 Sustain Pedal Mode Mappings" &&
                (source.filename()=="Garritan Harp Ab Mappings 100.sfz" ||
                 source.filename()=="Garritan Harp Abb Mappings 100.sfz")){
                doc.warnings.insert("HARPS2.1 review: stray standalone dash in audited Salvi include ignored; no opcode or region removed.");
                continue;
            }
            if (syntax.ioReviewedHeaderComments &&
                ((row.size() >= 3 && row.find_first_not_of('-') == std::string::npos)
                    || row == "Very cool effects!"))
            {
                doc.warnings.insert("IO3: ignored audited non-opcode source separator or comment.");
                continue;
            }
            if (row.rfind ("#define", 0) == 0 && row.size() > 7 && space (row[7]))
            {
                auto body = trim (std::string_view (row).substr (7));
                auto split = body.find_first_of (" \t");
                if (split == std::string::npos || body.empty() || body[0] != '$' || split < 2
                    || ! std::all_of (body.begin() + 1, body.begin() + static_cast<std::ptrdiff_t> (split), ident))
                    return fail ("Invalid SFZ #define.");
                if (defines.size() >= 1024 && ! defines.count (body.substr (0, split)))
                    return fail ("SFZ macro limit.");
                defines[body.substr (0, split)] = trim (std::string_view (body).substr (split));
                continue;
            }
            if (! substitute (row)) return false;
            if (row.rfind ("#include", 0) == 0 && row.size() > 8 && space (row[8]))
            {
                const auto file = trim (std::string_view (row).substr (8));
                if (file.size() < 3 || file.front() != '"' || file.back() != '"')
                    return fail ("SFZ #include requires a quoted path.");
                const auto target = path (file.substr (1, file.size() - 2));
                const auto base = relativeIncludes ? source.parent_path() : root;
                auto request = (base / target).lexically_normal();
                if (syntax.allowEntryRelativeFallback && base != root)
                {
                    if (!resolve) return fail("Mixed SFZ include roots require a scoped resolver.");
                    const auto nested = resolve(request);
                    const auto entry = resolve((root / target).lexically_normal());
                    if (!nested.empty() && !entry.empty() && nested != entry)
                        return fail("Ambiguous SFZ include roots: " + target.string());
                    if (nested.empty() && !entry.empty()) request = entry;
                }
                if (! expand (request, load, out, depth + 1)) return false;
                continue;
            }
            if (! row.empty() && row.front() == '#') return fail ("Unsupported SFZ preprocessor directive: " + row);
            if (row.size() + 1 > maxBytes - out.size()) return fail ("Expanded SFZ exceeds size limit.");
            out += row; out += '\n';
        }
        active.erase (source);
        return true;
    }

    static void overlay (Opcodes& target, const Opcodes& source)
    {
        for (const auto& [k,v] : source) target[k] = v;
    }
    void finish()
    {
        if (section == Section::curve && doc.error.empty())
        {
            const auto id = integer (get (curve, "curve_index"));
            if (id && *id >= 7 && *id <= 254)
            {
                if (! doc.curves.emplace (*id, curve).second) doc.ambiguousCurves.insert (*id);
            }
            else doc.warnings.insert ("Unsupported or invalid custom curve index.");
            curve.clear(); section = Section::none;
            return;
        }
        if (section != Section::region || ! doc.error.empty()) return;
        if (static_cast<int> (doc.regions.size()) >= regionLimit)
        { fail ("SFZ exceeds Studio's region limit (" + std::to_string (regionLimit) + "). No partial instrument imported."); return; }
        Opcodes all = control; overlay (all, global); overlay (all, master); overlay (all, group); overlay (all, region);
        doc.regions.push_back ({ std::move (all), regionLine });
        region.clear();
        section = Section::none;
    }
    void header (std::string name)
    {
        finish();
        name = lower (trim (name));
        if (name == "control") { section = Section::control; }
        else if (name == "global") { section = Section::global; global.clear(); master.clear(); group.clear(); }
        else if (name == "master") { section = Section::master; master.clear(); group.clear(); }
        else if (name == "group") { section = Section::group; group.clear(); }
        else if (name == "region") { section = Section::region; region.clear(); regionLine = line; }
        else if (name == "curve") { section = Section::curve; curve.clear(); doc.warnings.insert ("Unsupported header <curve>"); }
        else { section = Section::ignored; ignoredHeader=name; doc.warnings.insert ("Unsupported header <" + name + ">");
            if(name=="effect"&&doc.effects.size()<64)doc.effects.emplace_back();
        }
    }
    void assign (std::string key, std::string value)
    {
        key = lower (key);
        if (key == "loopmode") key = "loop_mode";
        if (key == "loopstart") key = "loop_start";
        if (key == "loopend") key = "loop_end";
        Opcodes* target = nullptr;
        switch (section)
        {
            case Section::control: target = &control; break;
            case Section::global: target = &global; break;
            case Section::master: target = &master; break;
            case Section::group: target = &group; break;
            case Section::region: target = &region; break;
            case Section::curve: target = &curve; break;
            case Section::ignored:
                if(ignoredHeader=="effect"&&!doc.effects.empty()&&doc.effects.size()<64)
                    doc.effects.back()[key]=value;
                if(ignoredHeader=="midi"&&key=="type"&&trim(value)=="com.Garritan.Legacy.MIDI.Legato")
                    doc.legacyLegato=true;
                if (relativeIncludes) doc.warnings.insert ("Unsupported opcode in ignored header: " + key);
                return;
            default: fail ("Opcode before SFZ header at line " + std::to_string (line)); return;
        }
        // 'key' is shorthand for three distinct inherited opcodes. Expand
        // at assignment time, so later lower-level values override correctly.
        if (key == "key")
        { (*target)["lokey"] = value; (*target)["hikey"] = value; (*target)["pitch_keycenter"] = value; }
        else (*target)[key] = value;
    }
    void lex (const std::string& s)
    {
        const auto isAssignment = [&] (std::size_t p)
        {
            const auto start = p;
            while (p < s.size() && ident (s[p])) ++p;
            if (p == start) return false;
            while (p < s.size() && (s[p] == ' ' || s[p] == '\t')) ++p;
            return p < s.size() && s[p] == '=';
        };
        for (std::size_t p = 0; p < s.size() && doc.error.empty();)
        {
            if (space (s[p])) { if (s[p++] == '\n') ++line; continue; }
            if (s[p] == '<')
            {
                const auto end = s.find ('>', p + 1);
                if (end == std::string::npos) { fail ("Unclosed SFZ header."); return; }
                header (s.substr (p + 1, end - p - 1)); p = end + 1; continue;
            }
            if (! isAssignment (p)) { fail ("Malformed SFZ opcode at line " + std::to_string (line)); return; }
            const auto start = p;
            while (p < s.size() && ident (s[p])) ++p;
            auto key = s.substr (start, p - start);
            while (p < s.size() && s[p] != '=') ++p;
            ++p;
            while (p < s.size() && (s[p] == ' ' || s[p] == '\t')) ++p;
            std::string value;
            if (p < s.size() && s[p] == '"')
            {
                const auto end = s.find ('"', ++p);
                if (end == std::string::npos) { fail ("Unclosed SFZ value."); return; }
                value = s.substr (p, end - p); p = end + 1;
            }
            else
            {
                const auto begin = p;
                while (p < s.size() && s[p] != '<' && s[p] != '\n')
                {
                    if (space (s[p]))
                    {
                        auto look = p;
                        while (look < s.size() && (s[look] == ' ' || s[look] == '\t')) ++look;
                        if (isAssignment (look)) break;
                    }
                    ++p;
                }
                value = trim (std::string_view (s).substr (begin, p - begin));
            }
            assign (std::move (key), std::move (value));
        }
    }
};
}
