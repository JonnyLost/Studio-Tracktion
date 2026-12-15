#!/usr/bin/env python3
"""Prepare offline resources from a single verified OTS 4.7.4 build. No runtime downloads."""
import base64
import hashlib
from pathlib import Path
import re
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


# Transfer the verified bytes. Opaque WebKit origins reject cross-worker blob fetches. Never fetch file://
# URLs from a worker or require a local server, CDN, or relaxed file security.
source = get('webmscore.webpack.mjs', '44a133e67ae80c70f35e6881f6ee3de290d881f3dfd885e44f89665c4d3f0fe2').decode()
assets = {}
for ext, digest in [
    ('wasm', 'bc2ada322c188c9f4ba76297e571377821fe7fcd60a5d2eef6b32914d4c549de'),
    ('data', 'ee4213e9bc985f0dce6d43b418c66cd6a717a416899872c1a8dda40f5722a206')
]:
    filename = 'webmscore.lib.' + ext
    data = get(filename, digest)
    assets[ext] = base64.b64encode(data).decode()
    if ext == 'data':
        match = re.search(r'filename:\s*"/res/fonts/bravura/BravuraText\.otf",\s*start:\s*(\d+),\s*end:\s*(\d+)', source)
        if not match:
            raise ValueError('The pinned OTS data does not contain the notation UI font')
        start, end = map(int, match.groups())
        font = data[start:end]
        if hashlib.sha256(font).hexdigest() != 'bd5b1d0a43853e32eaa0851afe9a37e5967f88153270225890c32ae73d2a4942':
            raise ValueError('Unexpected Bravura Text font digest')
        (out / 'BravuraText.otf').write_bytes(font)


def adapt(pattern, replacement):
    global source
    if source.count(pattern) != 1:
        raise ValueError('Unexpected OTS wrapper structure')
    source = source.replace(pattern, replacement)


# Do not stringify 36 MiB of inline literals inside WebMscoreWorker. Transfer
# ArrayBuffers before the ready RPC. Worker messages preserve FIFO order.
adapt("'('+WebMscoreWorker.toString()+')()'",
      "'self.onmessage = ({data: assets}) => ('+WebMscoreWorker.toString()+')(assets)'")
adapt('const WebMscoreWorker = function () {', 'const WebMscoreWorker = function (assets) {')
adapt('  moduleOptions.getArguments =', """  moduleOptions.wasmBinary = assets.wasm;
  moduleOptions.getPreloadedPackage = () => assets.data;
  moduleOptions.getArguments =""")
adapt('this.worker=new Worker(url);', """this.worker=new Worker(url);
const initial = localAssets();
this.worker.postMessage(initial, [initial.wasm, initial.data]);""")
adapt('export { WebMscoreW as default };', 'window.Engraver = WebMscoreW;')
(out / 'engine.js').write_text("""// Adapted for Studio offline loading from OurTextScores/OTS_WebEditor
// GPL-3.0, see notation/NOTICE.md and stage.py for provenance and modifications.
function localAssets() {
    function decode(text) {
        const raw = atob(text), bytes = new Uint8Array(raw.length);
        for (let i = 0; i < raw.length; i++) bytes[i] = raw.charCodeAt(i);
        return bytes.buffer;
    }
    return {wasm:decode('%s'),data:decode('%s')};
}
""" % (assets['wasm'],assets['data']) + source)
