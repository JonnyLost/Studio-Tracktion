// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "SynthEngine.h"
#include <vector>
#include <string>
namespace studio::obsidian {
constexpr int maxNodes = 12, maxSources = 4, quantum = 64;
enum class Kind { source, filter, mixer, output };
struct Node {
    int id = 0;
    Kind kind = Kind::mixer;
    std::vector<int> inputs;
    synth::Patch source;
    float gain = 1, pan = 0, cutoff = 1800;
    float motionGain = 0, motionOctaves = 0; // Optional Z1 performance mappings; zero preserves old patches.
    bool enabled = true;
};
struct Definition { int version = 1; std::vector<Node> nodes; };
struct Plan {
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
    void render (float* left, float* right, int frames, float trim = 1, float macro = 0, const Plan* controls = nullptr) noexcept;
private:
    const Plan plan; // immutable topology and parameter snapshot, owned for DSP pointer lifetime
    double rate;
    bool good = true;
    std::array<std::unique_ptr<synth::Engine>, maxNodes> sources;
    std::array<std::array<std::array<float, quantum>, 2>, maxNodes> scratch {};
    std::array<std::array<float, 2>, maxNodes> filterState {};
    float fade = 0, smoothedTrim = 0;
    std::array<float,maxNodes> gains{}, pans{}, cutoffs{};
    float smoothing=0, smoothedMacro=0;
    int clock=0;bool resetControls=true;
    std::array<float,maxNodes> poles{}, targetPoles{};
};
}
