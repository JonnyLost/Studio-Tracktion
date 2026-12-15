#!/usr/bin/env bash
# Run in a fresh temporary checkout only. No edits to Studio or shared dependencies.
set -eu
root="$(cd "$(dirname "$0")/../.." && pwd)"
work="${1:?New directory required}"
mode="${2:-probe}"
case "$mode" in
    probe) client=engrave-probe.cpp ;;
    service) client=engrave-service.cpp ;;
    *) echo "Use probe or service" >&2; exit 2 ;;
esac
mkdir "$work"
cd "$work"
git init -q engine
git -C engine fetch -q --depth=1 https://github.com/engrave-music/engrave.git 0ed07c30c3cc1014f3d7f76a3f04b9d005b7aaa4
git -C engine checkout -q --detach FETCH_HEAD
node -e 'process.stdout.write(require(process.argv[1]).study())' "$root/notation/score.js" > study.musicxml
cd engine
python3 tools/install_assets.py ../assets
cp "$root/tools/notation/$client" engrave/tests/example_embedder.cpp
opts=(--config=release --jobs=3 --keep_going)
if [[ "$(uname)" == Darwin ]]; then
    # The Darwin SDK declares strtod_l in xlocale.h. Enable Cairo's existing guard.
    opts+=('--per_file_copt=cairo-misc[.]c$@-DHAVE_XLOCALE_H=1')
    # Loia 0.23.0 uses absolute CLOCK_MONOTONIC deadlines. Darwin supplies
    # a relative wait instead. Convert the remaining duration at the call.
    cat > loia-darwin.patch <<'PATCH'
--- a/src/sync.cpp
+++ b/src/sync.cpp
@@ -148,5 +148,4 @@
     pthread_condattr_t attr;
     pthread_condattr_init(&attr);
-    pthread_condattr_setclock(&attr, CLOCK_MONOTONIC);
     pthread_cond_init(as_pc(storage_), &attr);
     pthread_condattr_destroy(&attr);
@@ -159,4 +158,4 @@
 bool CondVar::wait_until_raw(detail::RawMutex &mu, TimePoint deadline) noexcept {
-    const i64 ns = deadline.since_epoch().as_ns();
+    const i64 ns = (deadline - SteadyClock::now()).as_ns();
     if (ns <= 0) {
         return false;
@@ -165,5 +164,5 @@
     ts.tv_sec = static_cast<time_t>(ns / 1'000'000'000LL);
     ts.tv_nsec = static_cast<long>(ns % 1'000'000'000LL);
-    const int rc = pthread_cond_timedwait(as_pc(storage_), as_pm(mu.storage_), &ts);
+    const int rc = pthread_cond_timedwait_relative_np(as_pc(storage_), as_pm(mu.storage_), &ts);
     return rc != ETIMEDOUT;
 }
PATCH
    echo 'exports_files(["loia-darwin.patch"])' >> BUILD.bazel
    printf '\nsingle_version_override(module_name="loia", version="0.23.0", patches=["//:loia-darwin.patch"], patch_strip=1)\n' >> MODULE.bazel
    # Do not inject Linux __cxa_* symbols into a Mac application. Try the
    # matching platform C++ ABI and avoid ELF-specific identical-code folding.
    python3 - <<'PY'
from pathlib import Path
p=Path('bazel/engrave.bazelrc')
p.write_text(p.read_text().replace('build --linkopt=-nostdlib++','').replace('build --linkopt=--unwindlib=none','')
             .replace('--features=gc_sections',''))
p=Path('BUILD.bazel')
p.write_text(p.read_text().replace('srcs = ["engrave/src/runtime/cxxabi_shim.cpp"]','srcs = []'))
PY
fi
python3 tools/gen_module_deps.py --bazel "$(command -v bazel)"
bazel build "${opts[@]}" //:example_embedder
if [[ "$mode" == service ]]; then
    python3 "$root/tests/notation/native_service.py" bazel-bin/example_embedder "$PWD/../assets"
    exit
fi
bazel-bin/example_embedder "$PWD/../assets" "$PWD/../study.musicxml"
python3 - <<'PY'
from xml.etree import ElementTree as ET
root=ET.parse('probe.musicxml')
assert root.findtext('.//pitch/step')=='G' and root.findtext('.//pitch/octave')=='4'
assert ET.parse('probe.svg').getroot().tag.endswith('svg')
PY
