#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
base=${1:-"$PWD/soundfont-dependency"}
if [ "$#" -gt 0 ]; then shift; fi
mkdir -p "$base"
if [ "$(uname -s)" = Darwin ]; then
    "$(dirname "$0")/build-pcre2.sh" "$base" "$@"
    sh "$(dirname "$0")/build-libsndfile.sh" "$base" "$@"
    # FluidSynth tries SndFile's CMake config before pkg-config. Pin both
    # discovery paths so a runner's Homebrew libsndfile cannot win selection.
    export PKG_CONFIG_PATH="$base/install/lib/pkgconfig:${PKG_CONFIG_PATH:-}"
    # libsndfile's shared install name uses @rpath. Unbundled test/benchmark
    # clients must resolve it beside FluidSynth, without DYLD environment
    # overrides. BundleUtilities later rewrites the application closure.
    set -- "$@" "-DSndFile_DIR=$base/install/lib/cmake/SndFile" "-DCMAKE_INSTALL_RPATH=@loader_path"
fi
sh "$(dirname "$0")/fetch-pinned.sh" "$base/source" https://github.com/FluidSynth/fluidsynth.git 8a76c4f8c1cfa1476bbb3106dbfae5a6fc047fff
cmake -S "$base/source" -B "$base/build" -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX="$base/install" -DBUILD_SHARED_LIBS=ON \
    -Denable-framework=OFF -Denable-floats=ON -Denable-openmp=OFF \
    -Denable-alsa=OFF -Denable-aufile=OFF -Denable-dbus=OFF \
    -Denable-jack=OFF -Denable-ladspa=OFF -Denable-libinstpatch=OFF \
    -Denable-network=OFF -Denable-oss=OFF -Denable-pipewire=OFF \
    -Denable-portaudio=OFF -Denable-pulseaudio=OFF -Denable-readline=OFF \
    -Denable-sdl2=OFF -Denable-coreaudio=OFF -Denable-coremidi=OFF \
    -Denable-libsndfile=ON "$@"
if ! grep -q "^#define LIBSNDFILE_HASVORBIS 1" "$base/build/config.h"; then
    echo "FluidSynth requires libsndfile with Ogg/Vorbis for Studio SF3 playback" >&2
    exit 1
fi
if grep -q '^#define HAVE_OPENMP 1' "$base/build/config.h"; then
    echo "Studio requires OpenMP disabled: its runtime may allocate/free while mixing" >&2
    exit 1
fi
cmake --build "$base/build" --parallel 3
cmake --install "$base/build"
