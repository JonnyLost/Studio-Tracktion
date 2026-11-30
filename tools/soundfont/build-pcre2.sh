#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Match the GLib runtime ABI while preserving Studio's macOS 14 baseline.
set -eu
base=${1:?Pass the SoundFont dependency directory}
shift
source_dir="$base/pcre2-source"
if [ ! -d "$source_dir/.git" ]; then
    git init "$source_dir"
    git -C "$source_dir" fetch --depth 1 https://github.com/PCRE2Project/pcre2.git f454e231fe5006dd7ff8f4693fd2b8eb94333429
    git -C "$source_dir" checkout --detach FETCH_HEAD
fi
[ "$(git -C "$source_dir" rev-parse HEAD)" = f454e231fe5006dd7ff8f4693fd2b8eb94333429 ]
git -C "$source_dir" submodule update --init --depth 1
cmake -S "$source_dir" -B "$base/pcre2-build" -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX="$base/install" -DBUILD_SHARED_LIBS=ON -DBUILD_STATIC_LIBS=OFF \
    -DPCRE2_BUILD_PCRE2_8=ON -DPCRE2_BUILD_PCRE2_16=OFF -DPCRE2_BUILD_PCRE2_32=OFF \
    -DPCRE2_SUPPORT_JIT=ON -DPCRE2_BUILD_PCRE2GREP=OFF -DPCRE2_BUILD_TESTS=ON \
    -DCMAKE_OSX_DEPLOYMENT_TARGET="${MACOSX_DEPLOYMENT_TARGET:-14.0}" "$@"
cmake --build "$base/pcre2-build" --parallel 3
ctest --test-dir "$base/pcre2-build" --output-on-failure
cmake --install "$base/pcre2-build"
mkdir -p "$base/install/share/doc/pcre2"
cp "$source_dir/LICENCE.md" "$base/install/share/doc/pcre2/LICENCE.md"
cp "$source_dir/deps/sljit/LICENSE" "$base/install/share/doc/pcre2/SLJIT-LICENSE.txt"
