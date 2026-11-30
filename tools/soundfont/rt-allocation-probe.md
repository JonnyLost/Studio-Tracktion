# Linux backend allocation probe

This glibc-only test interposes `malloc`, `calloc`, `realloc` and non-null `free`
on the calling thread, including calls from shared FluidSynth. It is a test tool;
never preload it into released Studio. Bank preparation and destruction are
outside the traced interval. Each of 15 rate/buffer cases traces 256 iterations
of notes, voice exhaustion, preset changes, all CC numbers, pressure, bend,
rendering, note-off, voice diagnostics and panic. Internal effects are enabled.
CSV counts must both be zero for a successful exit.

After building Studio and the pinned dependency on Linux, replace the dependency
path below with its installation prefix:

```sh
sf_prefix=/absolute/path/to/soundfont-dependency/install
cc -shared -fPIC -O2 tools/soundfont/rt-allocation-hook.c -o /tmp/rt-allocation-hook.so
c++ -std=c++20 -O2 -I. -I"$sf_prefix/include" tools/soundfont/rt-allocation-probe.cpp build-s1/libStudioSoundFontEngine.a -L"$sf_prefix/lib" -lfluidsynth -ldl -Wl,-rpath,"$sf_prefix/lib" -o /tmp/rt-allocation-probe
LD_PRELOAD=/tmp/rt-allocation-hook.so /tmp/rt-allocation-probe tests/fixtures/soundfont/original.sf2
LD_PRELOAD=/tmp/rt-allocation-hook.so /tmp/rt-allocation-probe tests/fixtures/soundfont/original.sf3
```

Scope: this measures these backend paths and fixtures, not every Studio callback,
allocator API, MIDI sequence or malformed file. It does not detect mutexes,
syscalls, page faults or deadline misses, and is not an Intel macOS measurement.
FluidSynth must be built without OpenMP as in the dependency script: an earlier
local build with OpenMP enabled invoked the OpenMP runtime's deallocation path
once per render call, even with one synthesis CPU configured. The committed
dependency script now explicitly rejects that build configuration.
