#!/usr/bin/env bash
# Run in a fresh temporary checkout only. No edits to Studio or shared dependencies.
set -eu
root="$(cd "$(dirname "$0")/../.." && pwd)"
work="${1:?New directory required}"
mkdir "$work"
cd "$work"
git init -q engine
git -C engine fetch -q --depth=1 https://github.com/engrave-music/engrave.git 0ed07c30c3cc1014f3d7f76a3f04b9d005b7aaa4
git -C engine checkout -q --detach FETCH_HEAD
node -e 'process.stdout.write(require(process.argv[1]).study())' "$root/notation/score.js" > study.musicxml
cd engine
python3 tools/install_assets.py ../assets
cp "$root/tools/notation/engrave-probe.cpp" engrave/tests/example_embedder.cpp
opts=(--config=release --jobs=3 --keep_going)
if [[ "$(uname)" == Darwin ]]; then
    # The Darwin SDK declares strtod_l in xlocale.h. Enable Cairo's existing guard.
    opts+=('--per_file_copt=cairo-misc[.]c$@-DHAVE_XLOCALE_H=1')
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
bazel-bin/example_embedder "$PWD/../assets" "$PWD/../study.musicxml"
python3 - <<'PY'
from xml.etree import ElementTree as ET
root=ET.parse('probe.musicxml')
assert root.findtext('.//pitch/step')=='G' and root.findtext('.//pitch/octave')=='4'
assert ET.parse('probe.svg').getroot().tag.endswith('svg')
PY
