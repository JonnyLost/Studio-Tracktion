// SPDX-License-Identifier: GPL-3.0-or-later
// Linux/glibc-only allocation check of the production engine, including its DSO.
#include "SoundFontEngine.h"
#include <fluidsynth.h>
#include <dlfcn.h>
#include <array>
#include <cstdio>
#include <stdexcept>

int main(int argc, char** argv)
{
    if (argc != 2) return 2;
    auto begin = reinterpret_cast<void (*)()>(dlsym(RTLD_DEFAULT, "studio_rt_begin"));
    auto end = reinterpret_cast<void (*)(std::uint64_t*, std::uint64_t*)>(dlsym(RTLD_DEFAULT, "studio_rt_end"));
    if (!begin || !end) { std::fputs("Preload rt-allocation-hook.so\n", stderr); return 2; }
    // Match Studio's registration-time logging policy before the traced section.
    for (int level = FLUID_PANIC; level <= FLUID_DBG; ++level)
        fluid_set_log_function(level, nullptr, nullptr);
    try
    {
        std::puts("rate,frames,allocations,deallocations");
        std::uint64_t totalAllocated = 0, totalFreed = 0;
        for (double rate : {44100., 48000., 96000.})
        for (int frames : {64, 128, 256, 512, 1024})
        {
            studio::soundfont::Options options;
            options.rate = rate;
            options.polyphony = 32;
            options.reverb = options.chorus = true;
            studio::soundfont::Engine engine(argv[1], options);
            std::array<float, 1024> left {}, right {};
            begin();
            for (int block = 0; block < 256; ++block)
            {
                if (block % 32 == 0)
                {
                    const auto& preset = engine.presets()[size_t(block / 32) % engine.presets().size()];
                    engine.select(preset.bank, preset.program);
                }
                for (unsigned note = 36; note < 100; ++note)
                    engine.midi(0x90, note, 100); // Deliberately exhaust 32 voices.
                for (unsigned cc = 0; cc < 128; ++cc)
                    engine.midi(0xb0, cc, unsigned(block) % 128);
                engine.midi(0xa0, 60, unsigned(block) % 128);
                engine.midi(0xd0, unsigned(block) % 128, 0);
                engine.midi(0xe0, unsigned(block) % 128, 64);
                engine.midi(0xc0, 0, 0);
                engine.render(left.data(), right.data(), frames);
                for (unsigned note = 36; note < 100; ++note) engine.midi(0x80, note, 0);
                engine.voices();
            }
            engine.panic();
            std::uint64_t allocated = 0, freed = 0;
            end(&allocated, &freed);
            totalAllocated += allocated; totalFreed += freed;
            std::printf("%.0f,%d,%llu,%llu\n", rate, frames,
                        static_cast<unsigned long long>(allocated), static_cast<unsigned long long>(freed));
        }
        return totalAllocated == 0 && totalFreed == 0 ? 0 : 1;
    }
    catch (const std::exception& error) { std::fprintf(stderr, "%s\n", error.what()); return 1; }
}
