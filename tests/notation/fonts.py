"""Audit metadata from actual packed font bytes, not a list of installed OS fonts."""
import hashlib
import io
from pathlib import Path
import re
import sys
from fontTools.ttLib import TTFont

root=Path(sys.argv[1])
pack=(root/'webmscore.lib.data').read_bytes()
wrapper=(root/'webmscore.webpack.mjs').read_text()
assert hashlib.sha256(pack).hexdigest()=='ee4213e9bc985f0dce6d43b418c66cd6a717a416899872c1a8dda40f5722a206'
assert hashlib.sha256(wrapper.encode()).hexdigest()=='44a133e67ae80c70f35e6881f6ee3de290d881f3dfd885e44f89665c4d3f0fe2'
for name,start,end in re.findall(r'filename:\s*"([^"]+\.(?:otf|ttf))",\s*start:\s*(\d+),\s*end:\s*(\d+)',wrapper):
    buf=pack[int(start):int(end)]
    names=TTFont(io.BytesIO(buf))['name']
    print('##',name)
    print('SHA-256',hashlib.sha256(buf).hexdigest())
    print()
    for key in (0,13,14):
        print((names.getDebugName(key) or 'No metadata in this field').strip())
        print()
