// SPDX-License-Identifier: GPL-3.0-or-later
#include "../SamplerEngine.h"
#include "../SamplerBodyExperiment.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <memory>
#include <numbers>
#include <string_view>

using namespace studio::sampler;

namespace
{
void require (bool passed, std::string_view description)
{
    if (! passed)
    {
        std::cerr << description << '\n';
        std::exit (1);
    }
}

std::shared_ptr<Sample> tone (float gain = 1, double rate = 48000, bool sine = false)
{
    auto sample = std::make_shared<Sample>();
    sample->rate = rate;
    sample->left.resize (24000);
    for (std::size_t i = 0; i < sample->left.size(); ++i)
        sample->left[i] = sine ? gain * std::sin (2.0 * std::numbers::pi * 440 * i / rate) : gain;
    return sample;
}

struct Harness
{
    std::unique_ptr<Engine> renderer = std::make_unique<Engine>();
    Engine& engine = *renderer;
    Bank bank;
    Harness()
    {
        engine.prepare (48000);
        bank.settings = { .attack = 0, .decay = 0, .sustain = 1, .release = .01f, .gainDb = 0 };
        bank.zones = { { .sample = tone() } };
    }

    void on (int note = 60, int velocity = 127, int channel = 0) { engine.midi (0x90 | channel, note, velocity); }
    void off (int note = 60, int channel = 0) { engine.midi (0x80 | channel, note, 0); }
    void cc (int control, int value, int channel = 0) { engine.midi (0xB0 | channel, control, value); }
    void use() { bank.buildIndex(); engine.use (bank); }
    std::vector<float> render (int frames)
    {
        std::vector<float> out (static_cast<std::size_t> (frames));
        engine.render (out.data(), nullptr, frames);
        engine.publishMeters();
        require (std::ranges::all_of (out, [] (float n) { return std::isfinite (n); }), "finite audio");
        use();
        return out;
    }
};

void authoredPianoEnvelope()
{
    const auto timeTo = [] (const std::vector<float>& output, float relative)
    {
        return 1000.0 * (std::find_if (output.begin(), output.end(), [relative] (float x) { return x <= relative; })
            - output.begin()) / 48000.0;
    };
    const auto release = [] (float shape)
    {
        Harness h;
        auto sample = tone();
        sample->left.resize (48000 * 4, 1.f);
        auto& voice = h.bank.zones[0];
        voice.sample = sample;
        voice.sfz.enabled = true;
        voice.sfz.release = 1.75f;
        voice.sfz.shape.release = shape;
        h.bank.settings.pedalMode = PedalMode::piano;
        h.use();
        h.on();
        require (h.render (4800).back() == 1.f, "piano staccato note reaches its natural hold");
        h.off();
        return h.render (84000);
    };
    const auto linear = release (0);
    const auto shaped = release (-25);
    const auto linear20 = timeTo (linear, .1f), linear40 = timeTo (linear, .01f);
    const auto shaped20 = timeTo (shaped, .1f), shaped40 = timeTo (shaped, .01f);
    require (std::abs (linear20 - 1575.) < 2 && std::abs (linear40 - 1732.5) < 2,
        "legacy linear release retains its duration");
    require (std::abs (shaped20 - 1750. * (1. - std::pow (.1, 1. / 26))) < .05
        && std::abs (shaped40 - 1750. * (1. - std::pow (.01, 1. / 26))) < .05
        && shaped.front() > .999f && shaped.back() == 0,
        "signed release shape retains start, end and faster acoustic damping");
    std::cout << "Piano 1.75 s release t20/t40 ms: linear " << linear20 << '/' << linear40
              << ", shaped " << shaped20 << '/' << shaped40 << '\n';

    Harness h;
    h.bank.settings.pedalMode = PedalMode::piano;
    auto sample = tone();
    sample->left.resize (48000 * 4, 1.f);
    auto& source = h.bank.zones.front();
    source.sample = sample;
    source.sfz.enabled = true;
    source.sfz.attack = .010f;
    source.sfz.hold = .010f;
    source.sfz.decay = .250f;
    source.sfz.sustain = .5f;
    source.sfz.release = 1.75f;
    source.sfz.shape = { 1, -11, -25 };
    source.low = source.high = 60;
    ModRoute route;
    route.source = 5;
    route.target = modRelease;
    route.depth = -.75f;
    route.curve[127] = 32767;
    source.sfz.mod.active = true;
    source.sfz.mod.count = 1;
    source.sfz.mod.routes[0] = route;
    auto held = source;
    held.low = held.high = 64;
    h.bank.zones.push_back (held);
    h.use(); h.cc (64, 127); h.on (60);
    require (std::abs (h.render (240).back() - .25f) < .0001f, "positive attack curve");
    require (std::abs (h.render (360).back() - 1.f) < .0001f, "hold starts at the authored attack endpoint");
    h.off (60); h.render (24000);
    require (h.engine.activeVoices() == 1, "pedal holds the released shaped voice");
    h.on (64); h.render (24000);
    h.cc (5, 127); h.cc (64, 0);
    const auto lifted = h.render (4800);
    require (lifted.front() > .999f && lifted.back() > .5f && lifted.back() < .54f,
        "pedal lift starts at current gain and uses the release controller while the held key sounds");
    h.cc (64, 0);
    require (std::abs (h.render (48000).back() - .5f) < .0001f
        && h.engine.activeVoices() == 1 && h.engine.noteActive (64),
        "repeated pedal-up leaves only the physically held key");
}

void authoredPianoControls()
{
    Harness h;
    auto tail = tone();
    tail->left.resize (48000 * 4, 1.f);
    auto& strike = h.bank.zones.front();
    strike.sfz.enabled = true;
    strike.sfz.release = 0;
    strike.sfz.pianoControls = true;
    strike.sfz.mod.active = true;
    strike.sfz.mod.count = 1;
    auto& velocity = strike.sfz.mod.routes[0];
    velocity.source = 131;
    velocity.target = modVolume;
    velocity.depth = -12;
    velocity.curve.fill (32767);
    Group release;
    release.id = 1;
    release.releaseTrigger = true;
    h.bank.groups.push_back (release);
    Zone layer;
    layer.folder = 1;
    layer.sample = tail;
    layer.sfz.enabled = true;
    layer.sfz.pianoControls = true;
    layer.sfz.pianoReleaseSample = true;
    layer.sfz.pianoCrossfadeDepth = .05f;
    layer.sfz.decay = 1;
    layer.sfz.shape.decay = -1;
    layer.sfz.sustain = 0;
    h.bank.zones.push_back (layer);
    h.bank.settings.pedalMode = PedalMode::piano;
    h.bank.settings.pianoDynamicRange = 0;
    h.bank.settings.pianoReleaseVolume = 0;
    h.use(); h.on();
    require (std::abs (h.render (512).back() - std::pow (10.f, -12.f * .67f / 20.f)) < .0001f,
        "reviewed dynamic range scales the authored velocity dB route");
    h.off();
    require (h.render (128).back() == 0 && h.engine.activeVoices() == 0,
        "release volume zero gates only the dedicated tail");

    h.bank.settings.pianoReleaseVolume = 127;
    h.bank.settings.pianoCrossfade = 127;
    h.bank.settings.pianoDecayAvailable = true;
    h.bank.settings.pianoDecayTimes.fill (1);
    h.bank.settings.pianoDecayTimes[127] = 2;
    h.bank.settings.pianoReleaseDecay = 127;
    h.use(); h.on(); h.render (512); h.off();
    const auto tailAttack = h.render (1200);
    require (std::abs (tailAttack.back() - .5f) < .001f, "crossfade control applies the source tail attack depth");
    h.render (1200);
    const auto tailDecay = h.render (48000);
    require (std::abs (tailDecay.back() - .25f) < .001f, "release decay uses the source seconds curve at tail onset");
}

double frequency (const std::vector<float>& samples)
{
    int positiveCrossings = 0;
    for (std::size_t i = 1; i < samples.size(); ++i)
        if (samples[i - 1] < 0 && samples[i] >= 0) ++positiveCrossings;
    return 48000.0 * positiveCrossings / samples.size();
}

void notesAndExpression()
{
    Harness h;
    h.use();
    h.on();
    require (h.render (32).back() == 1 && h.engine.noteActive (60), "single note and key meter");
    h.on (64, 64, 4);
    require (std::abs (h.render (32).back() - (1 + 64.0 / 127)) < .0001 && h.engine.activeVoices() == 2,
             "polyphony and velocity");
    h.cc (7, 64, 4);
    h.cc (11, 64, 4);
    require (std::abs (h.render (32).back() - (1 + std::pow (64.0 / 127, 3))) < .0001,
             "channel volume and expression");
    h.off (60, 4);
    require (h.engine.noteActive (60), "other MIDI channel cannot release note");
    h.cc (64, 127);
    h.off();
    require (h.render (600).back() > 1, "sustain holds released note");
    h.cc (64, 0);
    auto release = h.render (640);
    require (release.front() > 1 && release.back() < .2 && h.engine.activeVoices() == 1, "pedal up releases");
    h.cc (123, 0, 4);
    require (h.render (640).back() == 0, "channel all notes off");
    h.on();
    h.engine.panic();
    require (h.render (32).back() == 0 && h.engine.activeVoices() == 0, "transport panic");
}

void envelopeAndPitch()
{
    Harness h;
    h.bank.settings.attack = .01f;
    h.bank.settings.decay = .01f;
    h.bank.settings.sustain = .5f;
    h.use();
    h.on();
    auto env = h.render (1100);
    require (env[0] < .01 && env[230] > .4 && env[230] < .6 && env[480] > .98
             && std::abs (env.back() - .5f) < .0001f, "ADSR attack, decay, sustain");
    h.off();
    auto release = h.render (640);
    require (release[0] > .49 && release[230] > .2 && release[230] < .3 && release.back() == 0,
             "ADSR release");

    ++h.bank.sampleRevision;
    h.bank.settings.attack = h.bank.settings.decay = 0;
    h.bank.zones[0].sample = tone (1, 24000, true);
    h.use();
    const auto measure = [&] (int note, bool bend)
    {
        h.engine.panic();
        if (bend) h.engine.midi (0xe0, 127, 127);
        h.on (note);
        return frequency (h.render (4800));
    };
    require (std::abs (measure (60, false) - 440) <= 10, "native root and 24 to 48 kHz conversion");
    require (std::abs (measure (72, false) - 880) <= 10, "octave transposition");
    require (std::abs (measure (60, true) - 493.88) <= 10, "two semitone pitch bend");

    auto stereo = tone (.3f);
    stereo->right.assign (stereo->left.size(), -.4f);
    h.bank.zones[0].sample = std::move (stereo);
    ++h.bank.sampleRevision;
    h.use();
    h.on();
    float left = 0, right = 0;
    h.engine.render (&left, &right, 1);
    require (left > .14f && right < -.19f, "stereo channel separation");
}

void mappingAndStealing()
{
    Harness h;
    h.bank.zones = { { .low = 40, .high = 60, .soft = 10, .hard = 80, .sample = tone (.25f) },
                     { .low = 60, .high = 76, .soft = 80, .hard = 100, .sample = tone (.5f) } };
    h.use();
    const auto level = [&] (int note, int velocity)
    {
        h.engine.panic();
        h.on (note, velocity);
        return h.render (32).back();
    };
    require (level (39, 80) == 0 && level (40, 9) == 0 && level (40, 10) > 0, "lower key and velocity boundaries");
    require (level (76, 100) > 0 && level (77, 100) == 0 && level (76, 101) == 0, "upper key and velocity boundaries");
    require (std::abs (level (60, 80) - .75 * 80 / 127) < .0001, "overlapping zones layer");
    for (auto& z : h.bank.zones) z.group = 1;
    const auto first = level (60, 80);
    h.off();
    h.render (600);
    h.on (60, 80);
    require (std::abs (h.render (32).back() - 2 * first) < .0001, "round robin cycles matching zones");
    auto invalid = h.bank.zones.front();
    invalid.low = 100;
    require (! validMapping (invalid), "reject reversed key range");
    invalid.low = 40;
    invalid.soft = 0;
    require (! validMapping (invalid), "reject velocity zero");
    invalid.loopEnd = std::numeric_limits<int>::min();
    require (! validLoop (invalid, 32), "reject overflowing loop range");

    h.bank.zones = { { .sample = tone() } };
    ++h.bank.sampleRevision;
    h.bank.settings.polyphony = 2;
    h.use();
    h.on (60);
    h.on (61);
    h.off (61);
    h.on (62);
    h.render (8);
    require (h.engine.noteActive (60) && h.engine.noteActive (62), "steal releasing voice first");
    h.on (63);
    h.render (8);
    require (! h.engine.noteActive (60) && h.engine.noteActive (62) && h.engine.noteActive (63)
             && h.engine.activeVoices() == 2, "then steal oldest active voice");

    h.engine.panic();
    h.bank.settings.polyphony = 4;
    h.use();
    for (int note = 60; note < 64; ++note) h.on(note);
    h.render(8);
    require(h.engine.activeVoices()==4, "four occupied voice slots");
    h.bank.settings.polyphony = 2;
    h.use();
    h.render(8);
    require(h.engine.activeVoices()==2 && h.engine.noteActive(60) && h.engine.noteActive(61)
            && !h.engine.noteActive(62) && !h.engine.noteActive(63),
            "lowered polyphony removes occupied slots outside the limit");
    h.bank.settings.polyphony = 4;
    h.use();
    h.render(8);
    require(h.engine.activeVoices()==2 && !h.engine.noteActive(62) && !h.engine.noteActive(63),
            "raising polyphony cannot resurrect cleared slots");
    h.on(64);
    h.render(8);
    require(h.engine.activeVoices()==3 && h.engine.noteActive(64), "cleared slots can be reused");
}

void modulation()
{
    auto h=std::make_unique<Harness>(); // Expanded fixed voice state is heap-owned here.
    Zone z;z.sample=tone();z.sfz.enabled=true;z.sfz.velocityTrack=0;z.sfz.attack=z.sfz.decay=z.sfz.release=0;
    auto& p=z.sfz.mod;p.active=true;
    const auto route=[&](int target,int source,float depth,int initial=0,float smooth=0){
        auto& r=p.routes[p.count++];r.target=target;r.source=source;r.depth=depth;r.initial=initial;r.smoothMs=smooth;
        for(int i=0;i<128;++i)r.curve[i]=static_cast<std::int16_t>(std::lround(i*32767./127));
    };
    route(modAttack,131,.02f);
    route(modRelease,102,.04f);
    route(modVolume,22,6,0,20);
    h->bank.zones={z};h->use();h->on();
    require(std::abs(h->render(240).back()-.25f)<.002f,"velocity-latched attack duration");
    require(h->render(800).back()>.99f,"attack reaches sustain");
    h->cc(22,127);
    const float early=h->render(64).back();
    require(early>1&&early<1.2,"live gain smoothing prevents jump");
    require(h->render(4800).back()>1.95f,"controller gain approaches target");
    h->cc(102,127);h->off();
    require(h->render(480).back()>1.4f,"note-off reads current release route");
    require(h->render(1600).back()==0,"modulated release terminates");
    // Voice-local channel pressure drives pitch while a note sounds.
    h->engine.panic();z.sample=tone(1,48000,true);p={};p.active=true;
    route(modPitch,129,1200);
    h->bank.zones={z};++h->bank.sampleRevision;h->use();h->on();
    require(std::abs(frequency(h->render(4800))-440)<15,"unmodulated pitch");
    h->engine.midi(0xd0,127,0);
    require(std::abs(frequency(h->render(4800))-880)<15,"live channel pressure pitch");
    // Flexible amplitude envelope and pitch LFO on a constant tone.
    h->engine.panic();z.sample=tone(.5f);p={};p.active=true;
    p.egs[modEnvelopes-1].count=3;p.egs[modEnvelopes-1].sustain=1;p.base[egParam(modEnvelopes-1,0)]=0;
    p.base[egParam(modEnvelopes-1,1)]=.01f;p.base[egParam(modEnvelopes-1,2)]=.02f;
    p.base[egParam(modEnvelopes-1,4)]=0;p.base[egParam(modEnvelopes-1,5)]=1;p.base[egParam(modEnvelopes-1,6)]=0;p.base[egParam(modEnvelopes-1,9)]=100;
    z.sfz.release=.1f;h->bank.zones={z};++h->bank.sampleRevision;h->use();h->on();
    require(std::abs(h->render(240).back()-.75f)<.005f,"multi-point amplitude envelope ramps");
    require(h->render(500).back()>.99f,"flex envelope holds at sustain point");
    h->off();require(h->render(960).back()<.5f,"flex release moves to final point while ADSR releases");
    // Sine LFO tremolo at a programmable rate; independent of the mod wheel.
    h->engine.panic();p={};p.active=true;p.lfos[modLfos-1].enabled=true;p.lfos[modLfos-1].wave=1;
    p.base[lfoParam(modLfos-1,0)]=5;p.base[lfoParam(modLfos-1,2)]=6;z.sfz.release=0;
    h->bank.zones={z};++h->bank.sampleRevision;h->use();h->on();
    const auto trem=h->render(9600);
    require(*std::max_element(trem.begin(),trem.end())>.98f&&*std::min_element(trem.begin(),trem.end())<.26f,"programmable tremolo");
    // Signed note interval, not a 0-127 MIDI CC: a new note glides from the previous pitch.
    h->engine.panic();auto ramp=tone();for(std::size_t i=0;i<ramp->left.size();++i)ramp->left[i]=float(i)/24000;
    z.sample=ramp;z.sfz.keyTrack=0;p={};p.active=true;p.egs[0].count=2;p.egs[0].sustain=1;
    p.base[egParam(0,4)]=-1;p.base[egParam(0,5)]=0;p.base[egParam(0,1)]=.02f;
    route(egParam(0,8),140,100);
    h->bank.zones={z};++h->bank.sampleRevision;h->use();h->on(60);
    const auto normal=h->render(256).back();h->off(60);h->render(32);h->on(72);
    const auto glide=h->render(256).back();
    require(glide>normal*.45f&&glide<normal*.8f,"upward portamento begins below target pitch");
    h->off(72);h->render(32);h->on(60);
    require(h->render(256).back()>normal*1.5f,"downward portamento begins above target pitch");
    // Deterministic native random waveform stays bounded and reproduces seed.
    ModLfo l;l.enabled=true;l.wave=-1;ModLfoState a,b;a.reset(l,123);b.reset(l,123);
    for(int i=0;i<1000;++i){auto x=a.tick(l,20,48000),y=b.tick(l,20,48000);require(x==y&&x>=-1&&x<=1,"bounded deterministic random LFO");}
    std::cout<<"NL3.2 modulation: event envelopes, smoothing, aftertouch, tremolo, interval glides and deterministic LFO passed.\\n";
}

void timbre()
{
    constexpr double rate=48000;
    std::array<float,modParamCount> p{};std::array<float,3> lfo{};
    TimbreSpec t;t.eqEnabled[0]=true;p[eqParam(0,0)]=2000;p[eqParam(0,1)]=1;
    const auto rms=[&](float gain,float frequency,int lowpass){
        TimbreState s;auto spec=t;spec.lowpass=lowpass;p[eqParam(0,2)]=gain;p[modCutoff]=1000;
        double power=0;
        for(int i=0;i<16000;++i){
            float l=.1f*std::sin(2*std::numbers::pi*frequency*i/rate),r=0;
            s.process(spec,p,lfo,rate,l,r);
            require(std::isfinite(l)&&r==0,"stable stereo-independent timbre filter");
            if(i>=8000)power+=l*l;
        }
        return std::sqrt(power/8000);
    };
    const auto neutral=rms(0,2000,0),boost=rms(12,2000,0),cut=rms(-12,2000,0);
    require(boost>neutral*3.5&&cut<neutral*.30,"parametric EQ gain at center frequency");
    require(rms(0,8000,4)<rms(0,8000,1)*.1,"four-pole lowpass rolloff");
    TimbreSpec width;width.panWidth=true;TimbreState w;p[modWidth]=0;p[modPan]=0;
    float l=.5f,r=-.25f;w.process(width,p,lfo,rate,l,r);
    require(std::abs(l-.125f)<1e-6f&&l==r,"mono width preserves mid signal");
    TimbreSpec sat;sat.saturation=true;TimbreState s;p[modDrive]=0;
    l=.5f;r=-.5f;s.process(sat,p,lfo,rate,l,r);require(l==.5f&&r==-.5f,"zero drive dry");
    p[modDrive]=1;
    for(int i=0;i<10000;++i){l=.5f;r=-.5f;s.process(sat,p,lfo,rate,l,r);}
    require(l>0&&l<.5f&&std::abs(l+r)<1e-6f,"native saturation symmetric and bounded");
    auto h=std::make_unique<Harness>();Zone z;z.sample=tone(1,48000,true);z.sfz.enabled=true;z.sfz.velocityTrack=0;
    z.sfz.timbre.eqEnabled[0]=true;auto& mod=z.sfz.mod;mod.active=true;
    mod.base[eqParam(0,0)]=440;mod.base[eqParam(0,1)]=1;mod.base[eqParam(0,2)]=-12;
    mod.count=1;auto& route=mod.routes[0];route.target=eqParam(0,2);route.source=1;route.depth=24;route.smoothMs=20;
    for(int i=0;i<128;++i)route.curve[i]=static_cast<std::int16_t>(i*32767/127);
    h->bank.zones={z};h->use();h->on();
    const auto before=h->render(4800);h->cc(1,127);h->render(4800);const auto after=h->render(4800);
    auto peak=[](const auto& x){return *std::max_element(x.begin()+x.size()/2,x.end());};
    require(peak(after)>peak(before)*8,"CC1 drives timbre independent of amplitude curve");
    std::cout<<"NL3.3: EQ response, lowpass slopes, stereo independence, width, saturation and live CC timbre passed.\n";
}

void nl41()
{
    auto h=std::make_unique<Harness>();
    Zone z;z.sample=tone(1,48000,true);z.sfz.enabled=true;z.sfz.velocityTrack=0;
    z.sfz.sourceBend=true;z.sfz.bendUpCents=1200;z.sfz.bendDownCents=-200;
    h->bank.zones={z};h->use();h->on();
    require(std::abs(frequency(h->render(4800))-440)<15,"NL4.1 center pitch");
    h->engine.midi(0xe0,127,127);
    require(std::abs(frequency(h->render(4800))-880)<15,"NL4.1 upward octave bend");
    h->engine.midi(0xe0,0,0);
    require(std::abs(frequency(h->render(4800))-392)<15,"NL4.1 downward two semitone bend");
    // Release and reload a deliberately asymmetric sample waveform. The
    // first pass begins at frame 80; on wrap we must hear earlier frames.
    h->engine.panic();
    auto loop=tone(0);loop->left.resize(200);
    std::fill(loop->left.begin()+20,loop->left.begin()+80,.25f);
    std::fill(loop->left.begin()+80,loop->left.begin()+120,.75f);
    z={};z.sample=loop;z.start=80;z.loop=true;z.loopStart=20;z.loopEnd=120;z.loopCrossfade=0;
    require(validLoop(z,200),"NL4.1 offset inside loop is valid");
    auto bad=z;bad.start=120;require(!validLoop(bad,200),"NL4.1 reject offset after loop");
    bad=z;bad.loopStart=-1;require(!validLoop(bad,200),"NL4.1 reject negative loop start");
    h->bank.zones={z};++h->bank.sampleRevision;h->use();h->on();
    const auto audio=h->render(100);
    require(std::abs(audio[10]-.75f)<1e-6f&&std::abs(audio[45]-.25f)<1e-6f,"NL4.1 wrap to earlier recorded loop frames");
    h->engine.panic();
    // A source gain adjustment above the editable +12 dB zone gain must
    // affect actual playback, not just preset metadata.
    z={};z.sample=tone(.1f);z.sfz.enabled=true;z.sfz.velocityTrack=0;
    z.gainDb=12;z.sfz.sourceGainDb=8;h->bank.zones={z};++h->bank.sampleRevision;h->use();h->on();
    require(std::abs(h->render(64).back()-1.f)<.0001f,"NL4.1 extended source gain reaches render");
    h->engine.panic();
    // Two source layers share each explicit position. Both must sound;
    // advance the sequence once per strike, not once per matched layer.
    std::vector<Zone> layers;
    for(int i=0;i<4;++i){Zone e;e.sample=tone(.1f*float(i+1));e.group=1;e.sequenceLength=2;e.sequencePosition=i/2+1;layers.push_back(e);}
    h->bank.zones=layers;++h->bank.sampleRevision;h->use();h->on();
    require(std::abs(h->render(32).back()-.3f)<.0001f&&h->engine.activeVoices()==2,"NL4.1 both first-slot layers");
    h->off();h->render(600);h->on();
    require(std::abs(h->render(32).back()-.7f)<.0001f&&h->engine.activeVoices()==2,"NL4.1 both second-slot layers");
    h->off();h->render(600);h->on();
    require(std::abs(h->render(32).back()-.3f)<.0001f,"NL4.1 layered sequence wraps");
    std::cout<<"NL4.1: asymmetric pitch bend, offset-loop playback, extended gain and layered round robin passed.\n";
}

void loopsAndOneShots()
{
    Harness h;
    auto shortSample = tone();
    shortSample->left.resize (200);
    h.bank.zones = { { .loop = true, .loopStart = 30, .loopEnd = 99, .sample = shortSample } };
    h.use();
    h.on (120);
    require (h.render (1800).back() == 1, "loop wraps even when playback crosses more than one frame per output");
    h.off (120);
    require (h.render (640).back() == 0, "loop uses release envelope");
    ++h.bank.sampleRevision;
    h.bank.zones[0].oneShot = true;
    h.use();
    h.on();
    h.off();
    const auto shot = h.render (240);
    require (shot[100] == 1 && shot[190] > 0 && shot.back() == 0, "one shot ignores note off and loop, reaches sample end");
    h.on();
    h.cc (120, 0);
    require (h.render (32).back() == 0, "all sound off silences a one shot");
}
}

// Distinct constant levels expose gain and a rising attack fixture exposes
// any accidental retrigger of a layer that started at zero gain.
void controllerCrossfade()
{
    for (int cc = 0; cc < 128; ++cc)
    {
        Harness h;
        h.bank.zones[0].sample = tone(.2f);
        auto high = tone(.8f);
        std::fill_n(high->left.begin(), 1000, .05f);
        h.bank.zones[0].controllerFades[0] = { cc, 20, 100, true };
        auto rising = h.bank.zones[0];
        rising.sample = high;
        rising.controllerFades[0].falling = false;
        h.bank.zones.push_back(rising);
        h.use();
        h.cc(cc, 20);
        h.on();
        auto audio = h.render(2400);
        require(std::abs(audio.back() - .2f) < 1e-5f && h.engine.activeVoices() == 2,
            "CC fade starts both layers on one strike, one initially inaudible");
        h.cc(cc, 100, 1);
        require(std::abs(h.render(128).back() - .2f) < 1e-5f, "CC fade is channel-specific");
        h.cc(cc, 60);
        audio = h.render(2400);
        require(audio.front() > .2f && audio.front() < .203f && std::abs(audio.back() - .5f) < .001f,
            "CC fade smooths the change and reveals the already-playing body, not a new attack");
        h.cc(cc, 127);
        require(std::abs(h.render(2400).back() - .8f) < .001f, "CC fade reaches the high layer");
        h.cc(cc, 0);
        require(std::abs(h.render(2400).back() - .2f) < .001f, "CC fade can return without retriggering");
        h.off();
        require(h.render(1000).back() == 0 && h.engine.activeVoices() == 0, "CC fade layers both release");
        h.cc(cc, 127);
        h.on();
        require(std::abs(h.render(1200).back() - .8f) < .001f, "A new note starts at the current CC position");
        h.engine.panic();
        require(h.render(64).back() == 0, "Transport panic still clears crossfading voices");
    }
    Harness h;
    auto invalid = h.bank.zones[0];
    invalid.controllerFades[0] = { 128, 20, 100, false };
    require(!validMapping(invalid), "CC fades reject invalid controllers");
    invalid.controllerFades[0] = { 16, 60, 60, false };
    require(!validMapping(invalid), "CC fades reject empty ranges");
}

void stackedControllerFades()
{
    {
        // Four recordings ordered soft/straight, soft/vibrato, loud/straight, loud/vibrato.
        Harness h;
        h.bank.zones.clear();
        const std::array<float,4> levels { .12f, .34f, .53f, .91f };
        for (int i = 0; i < 4; ++i)
        {
            Zone z;
            z.sample = tone(levels[static_cast<std::size_t>(i)]);
            z.controllerFades[0] = { 74, 80, 110, i < 2 };
            z.controllerFades[7] = { 1, 100, 127, i % 2 == 0 };
            h.bank.zones.push_back(z);
        }
        h.use();
        h.on();
        const auto reaches = [&h](float gain)
        {
            require(std::abs(h.render(1800).back() - gain) < .001f
                && h.engine.activeVoices() == 4, "Independent fades select or combine four samples on one held note");
        };
        reaches(.12f);
        h.cc(74, 110); reaches(.53f);
        h.cc(1, 127); reaches(.91f);
        h.cc(74, 80); reaches(.34f);
        h.cc(74, 95); h.cc(1, 109);
        reaches(((.12f + .53f) * 2 + (.34f + .91f)) / 6);
        h.off();
        require(h.render(1000).back() == 0 && h.engine.activeVoices() == 0, "All four layers release");
    }
    {
        // A shared knob walks four sounds; the middle recordings each
        // need a falling ramp in addition to their rising ramp.
        Harness h;
        h.bank.zones.clear();
        const std::array<float,4> levels { .1f, .3f, .5f, .7f };
        const std::array<int,3> starts { 40, 80, 100 };
        const std::array<int,3> ends { 60, 100, 127 };
        for (int i = 0; i < 4; ++i)
        {
            Zone z;
            z.sample = tone(levels[static_cast<std::size_t>(i)]);
            if (i > 0) z.controllerFades[0] = { 16, starts[i - 1], ends[i - 1], false };
            if (i < 3) z.controllerFades[1] = { 16, starts[i], ends[i], true };
            if (i == 3) { z.low = 60; z.high = 72; }
            h.bank.zones.push_back(z);
        }
        h.use();
        h.on();
        for (auto [cc, expected] : std::array<std::pair<int,float>,7> {{
            { 0, .1f }, { 50, .2f }, { 80, .3f }, { 90, .4f },
            { 100, .5f }, { 127, .7f }, { 60, .3f } }})
        {
            h.cc(16, cc);
            require(std::abs(h.render(1800).back() - expected) < .001f
                && h.engine.activeVoices() == 4, "One CC stages four neighboring recordings without bump or retrigger");
        }
        h.off();
        h.render(1000);
        h.on (59);
        require(h.render(64).back() > 0 && h.engine.activeVoices() == 3, "Key ranges still determine eligible fade zones");
    }
}

// Matched recordings at equal gain cancel the gain envelopes in the
// comparison, so any sample-phase difference exposes synth vibrato.
void controllerFadeOwnsModWheel()
{
    const auto render = [] (int fadeCC, int wheel, int pressure, bool indexed)
    {
        Harness h;
        auto& z = h.bank.zones[0];
        z.sample = tone(.4f, 48000, true);
        if (fadeCC >= 0)
        {
            z.controllerFades[0] = { fadeCC, 0, 127, true };
            auto rising = z;
            rising.controllerFades[0].falling = false;
            h.bank.zones.push_back(rising);
        }
        if (indexed) h.use();
        else h.engine.use(h.bank);
        h.on();
        h.render(600);
        h.cc(1, wheel);
        h.engine.midi(0xd0, pressure, 0);
        auto rendered = h.render(9600);
        require(h.engine.controllerValue(1) == wheel, "UI controller meter reports rendered channel-one CC1");
        require(h.engine.controllerValue(-1) == 0 && h.engine.controllerValue(128) == 0, "UI controller meter bounds are safe");
        return rendered;
    };
    const auto difference = [](const std::vector<float>& x, const std::vector<float>& y)
    {
        float peak = 0;
        for (std::size_t i = 0; i < x.size(); ++i) peak = std::max(peak, std::abs(x[i] - y[i]));
        return peak;
    };
    const auto plain = render(-1, 0, 0, true);
    require(difference(plain, render(1, 127, 0, true)) < 1e-5f, "CC1 crossfade uses no pitch modulation on held notes");
    require(difference(plain, render(1, 127, 0, false)) < 1e-5f, "Unindexed banks also reserve CC1 for fades");
    require(difference(plain, render(-1, 127, 0, true)) > .05f, "An ordinary instrument retains default wheel vibrato");
    require(difference(plain, render(74, 127, 0, true)) > .05f, "A different crossfade CC does not steal wheel vibrato");
    require(difference(plain, render(1, 0, 127, true)) > .05f, "Channel pressure still drives vibrato independently");
}

void instrumentEqualizer()
{
    const auto energy = [](float gain, float centre)
    {
        Harness h;
        h.bank.zones.front().sample = tone(.25f, 48000., true);
        h.bank.settings.eqHz = centre;
        h.bank.settings.eqDb = gain;
        h.bank.settings.eqQ = 2;
        h.use();
        h.on();
        std::vector<float> out(8192, .075f);
        h.engine.render(out.data(), nullptr, static_cast<int>(out.size()));
        double sum = 0;
        for (std::size_t i = 4096; i < out.size(); ++i)
        {
            const auto signal = out[i] - .075f;
            sum += signal * signal;
        }
        return sum;
    };
    const auto flat = energy(0.f, 440.f);
    require(energy(-12.f, 440.f) < .08 * flat, "Instrument EQ cuts its centre frequency");
    require(energy(6.f, 440.f) > 3.8 * flat, "Instrument EQ boosts its centre frequency");
    require(std::abs(energy(-12.f, 6000.f) / flat - 1) < .02, "Instrument EQ leaves distant pitch intact");
    Harness empty;
    empty.bank.settings.eqDb = 12;
    empty.use();
    float dry[4] { .4f, -.2f, .1f, .3f };
    empty.engine.render(dry, nullptr, 4);
    require(dry[0] == .4f && dry[1] == -.2f && dry[2] == .1f && dry[3] == .3f,
            "Instrument EQ never filters existing host input");
}

void velocityVolumeAmount()
{
    const auto read = [](float amount, int velocity, bool authored, bool gated, int wheel, bool linear = false)
    {
        Harness h;
        h.bank.settings.velocityVolumeAmount = amount;
        auto& zone = h.bank.zones.front();
        zone.sample = tone(.5f);
        if (gated) zone.soft = 64;
        if (wheel >= 0) zone.controllerFades[0] = { .number = 1, .low = 0, .high = 127 };
        if (authored)
        {
            zone.sfz.enabled = true;
            zone.sfz.attack = zone.sfz.decay = 0;
            zone.sfz.sustain = 1;
            zone.sfz.velocityTrack = 100;
            auto& route = zone.sfz.mod.routes[0];
            route.source = 131;
            route.target = linear ? modAmplitude : modVolume;
            route.depth = linear ? -50 : -6;
            route.curve.fill (32767);
            zone.sfz.mod.count = 1;
            zone.sfz.mod.active = true;
        }
        h.use();
        if (wheel >= 0) h.cc(1, wheel);
        h.on(60, velocity);
        return h.render(256).back();
    };
    require(std::abs(read(100, 32, false, false, -1) - .5f * 32.f / 127.f) < .0001f,
            "100% preserves raw sample strike gain");
    require(std::abs(read(100, 64, true, false, -1) - .5f * std::pow(64.f / 127.f, 2.f) * std::pow(10.f, -6.f / 20.f)) < .0001f,
            "100% preserves SFZ tracking and its authored velocity volume route");
    require(std::abs(read(100, 127, true, false, -1, true) - .25f) < .0001f
            && std::abs(read(0, 32, true, false, -1, true) - .5f) < .0001f,
            "Velocity amount also scales authored linear amplitude routes");
    for (const auto authored : { false, true })
    {
        const auto weak = read(0, 32, authored, false, -1);
        require(std::abs(weak - .5f) < .0001f && read(0, 127, authored, false, -1) == weak,
                "0% removes note-on volume response for native and authored zones");
        const auto mid = read(50, 32, authored, false, -1);
        require(mid > read(100, 32, authored, false, -1) && mid < weak, "Intermediate amount reduces sensitivity");
    }
    require(read(0, 32, false, true, 127) == 0.f && read(0, 100, false, true, 127) > .49f,
            "0% preserves note-on velocity range gating");
    require(read(0, 32, false, false, 0) == 0.f && read(0, 32, false, false, 127) > .49f,
            "0% preserves the mod-wheel fade");
}

void modWheelVolumeDepth()
{
    auto make = [](float depth)
    {
        auto h=std::make_unique<Harness>();
        h->bank.settings.velocityVolumeAmount=0.f;
        h->bank.settings.modWheelDepthDb=depth;
        auto& pp=h->bank.zones.front();
        pp.sample=tone(.2f);
        pp.controllerFades[0]={ .number=1, .low=0, .high=127, .falling=true };
        auto ff=pp;
        ff.sample=tone(.4f);
        ff.controllerFades[0].falling=false;
        h->bank.zones.push_back(std::move(ff));
        h->use();
        return h;
    };
    const auto gain = [](int v) { return std::pow(10.f,-18.f*(1.f-float(v)/127.f)/20.f); };
    auto base=make(0), shaped=make(18);
    // No wheel message yet: the new loudness curve must be transparent.
    base->on(); shaped->on();
    require(base->render(500)==shaped->render(500), "No incoming CC1 leaves instrument loudness unchanged");
    for (const auto value : {127,64,0,64,127})
    {
        base->cc(1,value); shaped->cc(1,value);
        const auto reference=base->render(3200).back();
        const auto measured=shaped->render(3200).back();
        require(std::abs(measured-reference*gain(value))<.0001f, "Held-note PP/FF blend and dB endpoints combine on both sweeps");
    }
    auto isolated=make(18);
    isolated->cc(1,0,0);
    isolated->on(60,20,1);
    require(std::abs(isolated->render(2500).back()-.2f)<.0001f, "CC1 depth is MIDI-channel local");
    isolated->on(60,127,0);
    auto block=isolated->render(64);
    require(std::abs(block.front()-(.2f+.2f*gain(0)))<.0001f, "Wheel before note starts attenuated without a loud transient");
    isolated->cc(1,127,0);
    block=isolated->render(512);
    require(block.front()<.24f && block.back()>block.front(), "Wheel jump is smoothed on the held note");
    auto pitch=[](int value)
    {
        Harness h;
        h.bank.settings.modWheelDepthDb=18;
        h.bank.zones.front().sample=tone(.4f,48000,true);
        h.use(); h.cc(1,value); h.on();
        return h.render(4096);
    };
    const auto up=pitch(127), down=pitch(0);
    for(std::size_t i=0;i<up.size();++i)
        require(std::abs(down[i]-up[i]*gain(0))<.00001f, "Loudness CC1 alone adds no fallback pitch vibrato");
}

int main()
{
    modWheelVolumeDepth();
    velocityVolumeAmount();
    instrumentEqualizer();
    controllerCrossfade();
    stackedControllerFades();
    controllerFadeOwnsModWheel();
    authoredPianoEnvelope();
    authoredPianoControls();
    notesAndExpression();
    envelopeAndPitch();
    mappingAndStealing();
    loopsAndOneShots();
    modulation();
    timbre();
    nl41();
    {
        Harness h;
        auto sample = tone();
        std::fill (sample->left.begin(), sample->left.begin() + 100, 0.0f);
        Zone z; z.sample = sample; z.start = 100; z.end = 300;
        h.bank.zones = { z }; h.use(); h.on();
        const auto audio = h.render (400);
        require (audio[50] > 0 && audio[250] == 0, "trim begins at selected frame and stops at exclusive end");
    }
    {
        Harness h;
        auto sample=tone(0.25f);
        std::fill(sample->left.begin()+128,sample->left.end(),0.5f);
        Zone zone;zone.sample=sample;zone.offsetController=64;zone.offsetDepth=128;
        h.bank.zones={zone};h.bank.buildIndex();h.use();
        h.cc(64,127);h.on();
        require(h.render(16).back()>.26f,"controller selects a nonzero start position");
        auto bad=zone;bad.offsetDepth=-1;
        require(!validStartRange(bad),"negative reachable start is rejected");
        bad=zone;bad.end=128;
        require(!validStartRange(bad),"offset at the exclusive end is rejected");
    }
    {
        Harness h;
        auto sample=tone(0.25f);
        std::fill(sample->left.begin()+128,sample->left.end(),0.5f);
        Zone zone;zone.sample=sample;zone.sourceOffsetDepth=128;zone.sourceOffsetDefault=0;
        h.bank.zones={zone};h.bank.settings.sourceOffsetOverride=127;h.bank.buildIndex();h.use();h.on();
        require(h.render(16).back()>.26f,"native instrument Offset selects authored frame");
        h.engine.panic();h.bank.settings.sourceOffsetOverride=0;h.use();h.on();
        require(h.render(16).back()<.26f,"zero Offset override restores attack");
        auto bad=zone;bad.offsetController=119;bad.offsetDepth=64;bad.randomOffsetDepth=64;bad.end=256;
        require(!validStartRange(bad),"combined three-route exclusive end rejected");
    }
    {
        Harness h;
        Zone a;a.sample=tone(.125f);a.group=513;a.sequenceLength=2;a.sequencePosition=1;
        auto b=a;b.sample=tone(.5f);b.sequencePosition=2;
        h.bank.zones={a,b};h.bank.buildIndex();h.use();h.on();
        require(h.render(64).back()<.2f,"expanded RR first position");
        h.on(61);
        require(h.render(64).back()>.4f,"expanded RR advances to second position");
    }
    {
        Harness h;
        Group first;first.id=1;first.trigger=GroupTrigger::controller;first.controller=70;first.ccLow=1;
        first.extraCcCount=1;first.extraCc[0]={50,3,8};
        auto second=first;second.id=431;second.controller=71;
        h.bank.groups={first,second};
        Zone a;a.folder=1;a.sample=tone(.125f);a.low=36;a.high=84;
        auto b=a;b.folder=431;b.sample=tone(.25f);
        h.bank.zones={a,b};h.use();
        h.cc(50,4);h.cc(70,127);h.cc(71,127);h.on();
        require(std::abs(h.render(64).back()-.375f)<1.e-6f,"independent stops combine");
        h.cc(71,0);
        require(std::abs(h.render(64).back()-.375f)<1.e-6f,"existing stop voices retain their trigger-time mapping");
        h.on(62);
        require(std::abs(h.render(64).back()-.5f)<1.e-6f,"next note follows the new stop selection");
        h.on(30);
        require(std::abs(h.render(64).back()-.5f)<1.e-6f,"notes outside the manual range remain silent");
    }
    {
        using namespace experimental;
        BodyKernel kernel(48000,{0.5f,0.25f,-0.125f});
        BodyFilter body;
        body.prepare(48000,32);
        require(body.select(&kernel),"body kernel accepted");
        std::array<float,BodyFilter::fadeFrames> warm{};
        body.process(warm.data(),nullptr,warm.size());
        std::array<float,5> left{1,0,0,0,0}, right{};
        body.process(left.data(),right.data(),1);
        body.process(left.data()+1,right.data()+1,4);
        require(left==std::array<float,5>{.5f,.25f,-.125f,0,0}
                && right==std::array<float,5>{},"body onset, tail and stereo isolation");
        require(body.select(nullptr),"body bypass accepted");
        warm.fill(1);
        body.process(warm.data(),nullptr,warm.size());
        float dry=1;
        body.process(&dry,nullptr,1);
        require(dry==1 && BodyFilter::latencyFrames==0,"body settles to dry without an added delay");
    }
    {
        // Distinct pedal attack recordings and a release sample that
        // decays by three authored slopes according to note age.
        Harness h;
        h.bank.settings.pedalMode=PedalMode::piano;
        Group up;up.id=0;up.trigger=GroupTrigger::controller;up.controller=64;up.ccHigh=63;
        auto down=up;down.id=1;down.ccLow=64;down.ccHigh=127;
        Group tail;tail.id=2;tail.releaseTrigger=true;
        h.bank.groups={up,down,tail};
        Zone a;a.low=a.high=60;a.sample=tone(.25f);a.sfz.enabled=true;a.sfz.release=.001f;
        auto b=a;b.folder=1;b.sample=tone(.5f);
        auto r=a;r.folder=2;r.sample=tone(1.f);r.sfz.releaseDecay={0,6,3,.1f,.2f};
        r.sfz.velocityTrack=0;
        h.bank.zones={a,b,r};h.use();h.on();
        require(std::abs(h.render(4800).back()-.25f)<.001f,"Concert D pedal-up cohort");
        h.off();
        const auto early=h.render(240).back();
        require(std::abs(early-1.f)<.002f,"Concert D early release gain");
        h.engine.panic();h.cc(64,127);h.on();
        require(std::abs(h.render(4800).back()-.5f)<.001f,"Concert D pedal-down cohort");
        h.off();h.render(14400);h.cc(64,0);
        const auto late=h.render(240).back();
        require(std::abs(late-std::pow(10.f,-1.5f/20.f))<.003f,"Concert D cumulative release decay at damper closure");
        auto invalid=r;invalid.sfz.releaseDecay[0]=-1;
        require(!validMapping(invalid),"invalid release decay rejected");
    }
    {
        // Both indexed and ordinary gate matching use authored defaults
        // before the first MIDI CC; explicit zero and channel isolation matter.
        Harness h;
        Group low;low.id=0;low.trigger=GroupTrigger::controller;low.controller=104;low.ccHigh=63;low.ccInitial=127;
        auto high=low;high.id=1;high.ccLow=64;high.ccHigh=127;
        high.extraCc[0]={103,0,63,0};high.extraCcCount=1;
        h.bank.groups={low,high};
        Zone a;a.folder=0;a.sample=tone(.25f);
        auto b=a;b.folder=1;b.sample=tone(.5f);
        h.bank.zones={a,b};h.use();h.on();
        require(std::abs(h.render(64).back()-.5f)<1.e-6f,"GOS authored default selects upper cohort");
        h.cc(104,0,1);h.on(60,127,1);
        require(std::abs(h.render(64).back()-.75f)<1.e-6f,"GOS explicit zero selects lower cohort on its own channel");
        h.cc(103,127);h.on(62);
        require(std::abs(h.render(64).back()-.75f)<1.e-6f,"GOS secondary gate closes without cutting existing voice");
        h.cc(121,0);h.on(64);
        require(std::abs(h.render(64).back()-1.25f)<1.e-6f,"GOS reset restores authored defaults");
        auto invalid=high;invalid.extraCc[0].initial=128;
        require(!validGroup(invalid),"invalid GOS gate default rejected");
    }
    {
        auto fixture=std::make_unique<Harness>();auto& h=*fixture;Zone a,b;a.sample=tone(.25f);b.sample=tone(.5f);
        a.randomHigh=.5;b.randomLow=.5;
        h.bank.zones={a,b};h.use();
        bool low=false,high=false;
        for(int i=0;i<80;++i){
            h.on();const auto value=h.render(32).back();
            require(std::abs(value-.25f)<1.e-6f||std::abs(value-.5f)<1.e-6f,"JABB random layers mutually exclusive");
            low|=value<.3f;high|=value>.3f;
            h.off();h.render(600);
        }
        require(low&&high,"JABB event random reaches both layers");
        a.randomLow=.6;require(!validMapping(a),"JABB invalid random range rejected");
    }
    {
        auto fixture=std::make_unique<Harness>();auto& h=*fixture;Zone cymbal,choke;
        cymbal.low=cymbal.high=60;cymbal.sample=tone(.5f);
        cymbal.oneShot=true;cymbal.chokeGroup=2;cymbal.offBy=3;cymbal.chokeSeconds=.01f;
        choke.low=choke.high=61;choke.sample=tone(1.f);
        choke.chokeGroup=3;choke.offBy=2;choke.silentTrigger=true;
        h.bank.zones={cymbal,choke};h.use();
        h.on(60);require(std::abs(h.render(64).back()-.5f)<1.e-6f,"JABB cymbal starts");
        h.on(61,127,1);require(std::abs(h.render(600).back()-.5f)<1.e-6f,"silent choke isolated by channel");
        h.on(61);require(std::abs(h.render(600).back())<1.e-6f,"silent choke ends cymbal without sounding sample");
        h.on(61);require(std::abs(h.render(64).back())<1.e-6f,"standalone choke remains silent");
        choke.chokeGroup=0;require(!validMapping(choke),"silent trigger must have a choke identity");
    }
    {
        for(bool backward:{false,true})
        {
            Harness h;Zone z;z.sample=tone(.99f);auto mutableSample=tone(.99f);
            z.start=1000;z.end=1100;z.splitStart=backward?100:2000;z.splitEnd=z.splitStart+200;
            z.loop=true;z.loopStart=z.splitStart+100;z.loopEnd=z.splitStart+180;z.loopCrossfade=0;
            std::fill(mutableSample->left.begin()+z.start,mutableSample->left.begin()+z.end,.25f);
            std::fill(mutableSample->left.begin()+z.splitStart,mutableSample->left.begin()+z.splitEnd,.5f);
            z.sample=mutableSample;
            require(validMapping(z)&&validLoop(z,z.sample->frameCount()),"EXS4 valid disjoint segment");
            h.bank.zones={z};h.use();h.on();
            const auto out=h.render(350);
            require(std::abs(out[90]-.25f)<1.e-6f&&std::abs(out[110]-.5f)<1.e-6f&&std::abs(out[349]-.5f)<1.e-6f,"EXS4 attack and shared-tail loop playback");
            auto bad=z;bad.splitStart=z.start;require(!validMapping(bad),"EXS4 overlapping segment rejected");
            bad=z;bad.splitEnd=25000;require(!validMapping(bad),"EXS4 out of range tail rejected");
            bad=z;bad.loopStart=z.splitStart-1;require(!validMapping(bad),"EXS4 invalid tail loop rejected");
        }
    }
    {
        Harness h;
        Group normal;normal.id=0;normal.trigger=GroupTrigger::controller;normal.controller=20;normal.ccHigh=8;normal.ccInitial=0;
        normal.extraCc[0]={1,0,79,0};normal.extraCcCount=1;
        auto muted=normal;muted.id=1;muted.extraCc[0]={1,80,127,0};
        auto string=normal;string.id=2;string.ccLow=9;string.ccHigh=17;string.extraCcCount=0;
        h.bank.groups={normal,muted,string};
        Zone a;a.folder=0;a.sample=tone(.25f);auto b=a;b.folder=1;b.sample=tone(.5f);auto c=a;c.folder=2;c.sample=tone(.75f);
        h.bank.zones={a,b,c};h.use();h.on();
        require(std::abs(h.render(64).back()-.25f)<1.e-6f,"EXS5 guitar default cohort only");
        h.off();h.render(600);h.cc(1,80);h.on();
        require(std::abs(h.render(64).back()-.5f)<1.e-6f,"EXS5 muted cohort only");
        h.off();h.render(600);h.cc(20,9);h.on();
        require(std::abs(h.render(64).back()-.75f)<1.e-6f,"EXS5 isolated manual string");
        h.off();h.render(600);
    }
    {
        Harness h;auto sample=tone();Zone z;z.sample=sample;
        for(int i=0;i<24000;++i)sample->left[i]=i/24000.f;
        z.start=100;z.end=500;z.reverse=true;
        require(validMapping(z),"EXS15 reverse mapping");
        h.bank.zones={z};h.use();h.on();
        auto result=h.render(250);
        require(std::abs(result[10]-sample->left[489])<1.e-6f&&
                std::abs(result[200]-sample->left[299])<1.e-6f,"EXS15 reverse trimmed audio order");
        z.loop=true;require(!validMapping(z),"EXS15 reverse loop remains unsupported");
    }
    {
        Harness h;auto sample=tone();Zone z;z.sample=sample;
        for(int i=0;i<24000;++i)sample->left[i]=i/24000.f;
        z.start=100;z.end=500;z.loop=true;z.loopStart=120;z.loopEnd=141;z.loopCrossfade=0;z.pingPong=true;
        require(validMapping(z)&&validLoop(z,sample->frameCount()),"EXS15 alternating loop mapping");
        h.bank.zones={z};h.use();h.on();
        auto result=h.render(125);
        require(std::abs(result[40]-sample->left[140])<1.e-6f&&
                std::abs(result[50]-sample->left[130])<1.e-6f&&
                std::abs(result[60]-sample->left[120])<1.e-6f&&
                std::abs(result[80]-sample->left[140])<1.e-6f,"EXS15 alternating loop reflects at both inclusive endpoints");
        z.oneShot=true;require(!validMapping(z),"EXS15 one-shot alternating loop rejected");
    }
    std::cout << "Sampler playback, expression, mapping and offline render passed.\n";
}
