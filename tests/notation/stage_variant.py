# SPDX-License-Identifier: GPL-3.0-or-later
"""Use the exact Studio adapter with local outputs from the pinned scratch build."""
import base64
from pathlib import Path
import sys

studio, bundle, output = (Path(arg).resolve() for arg in sys.argv[1:])
adapter = (studio/"notation/stage.py").read_text()
start = adapter.index("source = get(")
end = adapter.index("def adapt(", start)
replacement = '''source = (bundle/'webmscore.webpack.mjs').read_text()
assets = {ext: base64.b64encode((bundle/('webmscore.lib.'+ext)).read_bytes()).decode()
          for ext in ('wasm','data')}

'''
sys.argv = ["stage.py", str(output)]
exec(compile(adapter[:start] + replacement + adapter[end:], str(studio/"notation/stage.py"), "exec"),
     {"bundle": bundle, "__name__": "__main__"})
