#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# SoundFont decoding needs Vorbis, not the Homebrew MPEG dependency closure.
# Studio's JUCE audio import codecs are configured independently.
set -eu
base=${1:?Pass the SoundFont dependency directory}
shift
source_dir="$base/libsndfile-source"
sh "$(dirname "$0")/fetch-pinned.sh" "$source_dir" https://github.com/libsndfile/libsndfile.git 72f6af15e8f85157bd622ed45b979025828b7001
cmake -S "$source_dir" -B "$base/libsndfile-build" -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
    -DCMAKE_INSTALL_PREFIX="$base/install" -DCMAKE_INSTALL_LIBDIR=lib \
    -DBUILD_SHARED_LIBS=ON -DENABLE_EXTERNAL_LIBS=ON -DENABLE_MPEG=OFF \
    -DBUILD_PROGRAMS=OFF -DBUILD_EXAMPLES=OFF -DBUILD_TESTING=OFF -DENABLE_CPACK=OFF \
    -DCMAKE_OSX_DEPLOYMENT_TARGET="${MACOSX_DEPLOYMENT_TARGET:-14.0}" "$@"
# Upstream may silently disable codecs if their development packages are absent.
# Never publish a dependency that makes SF3 disappear at runtime.
grep -q '^#define HAVE_EXTERNAL_XIPH_LIBS 1' "$base/libsndfile-build/src/config.h"
grep -q '^#define HAVE_MPEG 0' "$base/libsndfile-build/src/config.h"
cmake --build "$base/libsndfile-build" --parallel 3
cmake --install "$base/libsndfile-build"
test -f "$base/install/lib/cmake/SndFile/SndFileConfig.cmake"
if [ "$(uname -s)" = Darwin ]; then
    # Catch accidental codec linkage before spending time on the application.
    dependencies=$(otool -L "$base/install/lib/libsndfile.1.dylib")
    printf '%s\n' "$dependencies"
    if printf '%s\n' "$dependencies" | grep -E 'lib(mpg123|mp3lame)'; then
        echo "Unexpected MPEG dependency in SoundFont-only libsndfile" >&2
        exit 1
    fi
fi
mkdir -p "$base/install/share/doc/libsndfile"
cp "$source_dir/COPYING" "$base/install/share/doc/libsndfile/COPYING"
cp "$source_dir/AUTHORS" "$base/install/share/doc/libsndfile/AUTHORS"
cp "$source_dir/src/ALAC/LICENSE" "$base/install/share/doc/libsndfile/ALAC-LICENSE.txt"
cp "$source_dir/src/GSM610/COPYRIGHT" "$base/install/share/doc/libsndfile/GSM610-COPYRIGHT.txt"
# Preserve embedded codec attributions, including the Xiph BSD notice.
for codec in ALAC/ag_dec.c G72x/g72x.c ogg.c; do
    notice=$(printf '%s' "$codec" | tr / _)
    sed '/^#include/,$d' "$source_dir/src/$codec" > "$base/install/share/doc/libsndfile/$notice-NOTICES.txt"
done
# Ship the exact corresponding source and recipes with this shared decoder.
git -C "$source_dir" archive --format=tar.gz --prefix=libsndfile-1.2.2/ \
    72f6af15e8f85157bd622ed45b979025828b7001 \
    > "$base/install/share/doc/libsndfile/libsndfile-1.2.2-source.tar.gz"
cp "$(dirname "$0")/build-libsndfile.sh" "$(dirname "$0")/fetch-pinned.sh" \
    "$base/install/share/doc/libsndfile/"
