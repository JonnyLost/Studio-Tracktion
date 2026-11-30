// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <memory>
#include <array>
#include <string>
#include <vector>
#include <cstdint>
#include <fluidsynth/types.h>
namespace studio::soundfont
{
struct Preset { int bank = 0, program = 0; std::string name; };
struct Options { double rate = 44100; int polyphony = 128, interpolation = 4, bendRange = 2; float gain = .2f, attackOffset = 0, releaseOffset = 0, filterOffset = 0; bool reverb = false, chorus = false; std::array<int,6> controllerSources {7,10,11,1,91,93}; int memoryBudgetMiB=0; };
// One part, host-owned transport and audio. Construction/destruction are non-RT.
class Engine
{
public:
    Engine (const std::string& path, Options);
    ~Engine();
    Engine (const Engine&) = delete;
    Engine& operator= (const Engine&) = delete;
    bool select (int bank, int program) noexcept;
    void midi (unsigned status, unsigned a, unsigned b) noexcept;
    void panic() noexcept;
    void controller(unsigned cc,unsigned value) noexcept;
    void render (float* left, float* right, int frames) noexcept;
    int voices() const noexcept;
    std::uint64_t instanceToken() const noexcept { return token; }
    std::uint64_t estimatedMemoryBytes() const noexcept { return memoryBudget; }
    std::uint64_t estimatedSampleBytes() const noexcept { return sampleBudget; }
    int selectedBank() const noexcept { return activeBank; }
    int selectedProgram() const noexcept { return activeProgram; }
    const std::vector<Preset>& presets() const noexcept { return catalog; }
    const Options options;
private:
    fluid_settings_t* settings = nullptr;
    fluid_synth_t* synth = nullptr;
    int font = -1, bankMSB = 0, bankLSB = 0, activeBank=-1, activeProgram=-1;
    std::vector<Preset> catalog;
    std::string cachePath;
    std::uint64_t memoryBudget=0,sampleBudget=0,token=0;
};
}
