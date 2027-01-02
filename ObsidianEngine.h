// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "SynthEngine.h"
#include <vector>
#include <algorithm>
#include <string>
#include <cstdint>
#include <limits>
namespace studio::obsidian {
constexpr int maxNodes = 12, maxSources = 4, quantum = 64;
enum class Kind { source, filter, mixer, output };
// Optional Z2.1 per-module score. Legacy nodes retain the Z2 field exactly.
enum class FieldShape { legacy, morph, drift, breath, pulse, arc, orbit };
struct FieldMapping {
    FieldShape shape=FieldShape::legacy;
    float speed=1, phase=0, gain=0, pan=0, tone=0, texture=0, tension=0, intensity=0;
};
// Pure bounded field; exposed for deterministic DSP tests. Phase is in cycles.
float evaluateField(FieldShape, double cycles) noexcept;
enum class FilterModel { legacy, lowpass, highpass, bandpass, notch, bitcrusher, combNegative, combPositive, compressor, formant, peaking, ringMod, tube, downsample, combPM, fm, mech };
struct FilterStage {
    FilterModel model=FilterModel::legacy;
    float cutoff=1800, resonance=0, drive=0, wet=1;
    int stages=1, character=0; // 1..5 bounded biquad sections; native voicing, not proprietary models.
    bool onePole=false;
};
struct Node {
    int id = 0;
    Kind kind = Kind::mixer;
    std::vector<int> inputs;
    synth::Patch source;
    float gain = 1, pan = 0, cutoff = 1800;
    float motionGain = 0, motionOctaves = 0; // Optional Z1 performance mappings; zero preserves old patches.
    bool enabled = true;
    FieldMapping field;
    FilterStage filter, secondFilter, thirdFilter;
    bool dualFilter=false, tripleFilter=false;
    float serialMix=1; // 0 parallel, 1 serial; intermediate blends are continuous.
};
// Version 1 graphs retain the original signal path. Version 2 opts in to a
// bounded, deterministic modulation field, not an additional synthesis engine.
struct EvolutionSettings {
    bool enabled = false, sync = false;
    float seconds = 60, beats = 64, depth = .75f, phase = 0;
};
struct EvolutionControls {
    float evolution = .65f, tension = .25f, texture = .5f, space = .4f, intensity = .5f;
    // Absolute project beat at the start of this render span; NaN means free preview.
    double beatStart = std::numeric_limits<double>::quiet_NaN(), beatStep = 0;
    float blendX=.5f, blendY=.5f, blendAmount=0; // Off by default, preserving existing recipes.
};
inline constexpr std::array<const char*,3> blendParameterIDs{"obsidianBlendX","obsidianBlendY","obsidianBlendAmount"};
inline constexpr std::array<float,3> blendDefaults{.5f,.5f,0.f};
inline constexpr std::array<const char*,5> evolutionParameterIDs {
    "obsidianEvolution", "obsidianTension", "obsidianTexture", "obsidianSpace", "obsidianIntensity"
};
inline constexpr std::array<const char*,5> evolutionParameterNames {
    "Evolution", "Tension", "Texture", "Space", "Intensity"
};
inline constexpr std::array<float,5> evolutionDefaults { .65f, .25f, .5f, .4f, .5f };
struct Definition { int version = 1; std::vector<Node> nodes; EvolutionSettings evolution; bool protectOutput=false; };
struct Plan {
    bool followsTempo=false;
    Definition definition; std::vector<int> order; int output = -1;
    std::array<std::array<int,maxNodes>,maxNodes> inputs{};
    std::array<int,maxNodes> inputCounts{};
};
// Preparation only. Failure leaves the previous plan unchanged.
bool compile (const Definition&, Plan&, std::string& error);
class Runtime {
public:
    Runtime (const Plan&, double sampleRate);
    bool valid() const { return good; }
    void clear() noexcept;
    unsigned activeVoices() const noexcept;
    unsigned activeSources() const noexcept;
    std::size_t memoryLowerBound() const noexcept;
    void midi (int status, int a, int b) noexcept;
    void render (float* left, float* right, int frames, float trim = 1, float macro = 0, const Plan* controls = nullptr, const EvolutionControls& evolution = {}) noexcept;
private:
    const Plan plan; // immutable topology and parameter snapshot, owned for DSP pointer lifetime
    double rate;
    bool good = true;
    std::array<std::unique_ptr<synth::Engine>, maxNodes> sources;
    std::array<std::array<std::array<float, quantum>, 2>, maxNodes> scratch {};
    std::array<std::array<float, 2>, maxNodes> filterState {};
    struct FilterMemory { float z1=0,z2=0; };
    struct CascadeMemory {
        std::array<FilterMemory,5> cells{};
        std::vector<float> delay;
        int index=0, counter=0;
        float held=0, envelope=0;
        double phase=0;
        void reset() noexcept {
            cells={};std::fill(delay.begin(),delay.end(),0.f);
            index=counter=0;held=envelope=0;phase=0;
        }
    };
    std::array<std::array<std::array<CascadeMemory,2>,3>,maxNodes> stageMemory{};
    std::array<float,maxNodes> firstG{},secondG{},thirdG{},targetG{},targetSecondG{},targetThirdG{};
    float processStage(float, float, const FilterStage&, CascadeMemory&) noexcept;
    float fade = 0, smoothedTrim = 0;
    std::array<float,maxNodes> gains{}, pans{}, cutoffs{};
    float smoothing=0, smoothedMacro=0;
    int clock=0;bool resetControls=true;
    std::array<float,maxNodes> poles{}, targetPoles{};
    std::array<float,maxNodes> evolutionGains{}, evolutionPans{}, evolutionMacros{};
    std::uint64_t elapsedSamples=0;
};
}
