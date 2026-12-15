#!/usr/bin/env python3
"""Prepare offline resources from a single verified OTS 4.7.4 build. No runtime downloads."""
import base64
import hashlib
from pathlib import Path
import sys
import urllib.request

REV = '1511e516a8b23d282118b9884092aaa3added6a5'
REPO = f'OurTextScores/OTS_WebEditor/{REV}'
out = Path(sys.argv[1])
out.mkdir(exist_ok=True, parents=True)


def get(name, digest):
    if name.endswith('mjs'):
        url = f'https://raw.githubusercontent.com/{REPO}/webmscore-fork/web-public/{name}'
    else:
        url = f'https://media.githubusercontent.com/media/{REPO}/public/{name}'
    with urllib.request.urlopen(url, timeout=90) as stream:
        content = stream.read()
    if hashlib.sha256(content).hexdigest() != digest:
        raise ValueError('Wrong engine digest for ' + name)
    return content


# Decode inside the worker. Opaque WebKit origins reject cross-worker blob fetches. Never fetch file://
# URLs from a worker or require a local server, CDN, or relaxed file security.
source = get('webmscore.webpack.mjs', '44a133e67ae80c70f35e6881f6ee3de290d881f3dfd885e44f89665c4d3f0fe2').decode()
for ext, digest, mime in [
    ('wasm', 'bc2ada322c188c9f4ba76297e571377821fe7fcd60a5d2eef6b32914d4c549de', 'application/wasm'),
    ('data', 'ee4213e9bc985f0dce6d43b418c66cd6a717a416899872c1a8dda40f5722a206', 'application/octet-stream')
]:
    filename = 'webmscore.lib.' + ext
    encoded = base64.b64encode(get(filename, digest)).decode()
    key = "wasmBinary" if ext == "wasm" else "getPreloadedPackage"
    value = "localAsset('" + encoded + "')"
    if ext == "data":
        value = "()=>" + value + ".buffer"
    anchor = "  moduleOptions.getArguments ="
    assert source.count(anchor) == 1
    source = source.replace(anchor, f"  moduleOptions.{key} = {value};\n" + anchor)
source = source.replace("const WebMscoreWorker = function () {", """const WebMscoreWorker = function () {
function localAsset(text) {
    const raw = atob(text), bytes = new Uint8Array(raw.length);
    for (let i = 0; i < raw.length; i++) bytes[i] = raw.charCodeAt(i);
    return bytes;
}""")
source = source.replace('export { WebMscoreW as default };', 'window.Engraver = WebMscoreW;')
(out / 'engine.js').write_text("""// Adapted for Studio offline loading from OurTextScores/OTS_WebEditor
// GPL-3.0, see notation/README.md and stage.py for provenance and modifications.
""" + source)
