#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
base=${1:-"$PWD/soundfont-dependency"}
if [ "$#" -gt 0 ]; then shift; fi
mkdir -p "$base"
if [ "$(uname -s)" = Darwin ]; then
    "$(dirname "$0")/build-pcre2.sh" "$base" "$@"
fi
if [ ! -d "$base/source/.git" ]; then
    git init "$base/source"
    git -C "$base/source" fetch --depth 1 https://github.com/FluidSynth/fluidsynth.git 8a76c4f8c1cfa1476bbb3106dbfae5a6fc047fff
    git -C "$base/source" checkout --detach FETCH_HEAD
fi
[ "$(git -C "$base/source" rev-parse HEAD)" = 8a76c4f8c1cfa1476bbb3106dbfae5a6fc047fff ]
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
