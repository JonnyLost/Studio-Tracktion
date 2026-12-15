"""Linux diagnostic: time identical first-page displays with WPE WebKit.

Use a staged app resource directory, the standalone Engrave helper and its
assets. This measures a page, not the full Studio renderer or audio graph.
"""
import argparse
import json
from pathlib import Path
import selectors
from statistics import median
import subprocess
from tempfile import TemporaryDirectory
from time import perf_counter

from playwright.sync_api import sync_playwright


PRESENT = """async svg=>{
    const image=document.createElement('img');
    image.style.cssText='display:block;width:100%;height:auto';
    const url=URL.createObjectURL(new Blob([svg],{type:'image/svg+xml'}));
    try {
        image.src=url;
        document.querySelector('#paper').replaceChildren(image);
        await image.decode();
        await new Promise(resolve=>requestAnimationFrame(()=>requestAnimationFrame(resolve)));
        return [image.naturalWidth,image.naturalHeight];
    } finally {
        URL.revokeObjectURL(url);
    }
}"""


def request(process, selector, command):
    process.stdin.write(f"1 {command}\n")
    process.stdin.flush()
    if not selector.select(timeout=30):
        raise TimeoutError(command)
    status = process.stdout.readline().split()
    if status[:2] != ["1", "OK"]:
        raise RuntimeError(f"Engrave rejected {command} with {status}")
    return status[2:]


def engine_page(browser, resources):
    page = browser.new_page(viewport={"width": 1280, "height": 800})
    page.goto((resources/"index.html").as_uri())
    page.evaluate("serial")
    # The diagnostic presents an identical first-page element for each engine.
    # Removing the regular viewer avoids measuring background prefetch.
    page.evaluate("pages.forEach(freePage); pages=[];")
    return page


def record(name, staves, load, first, edits, dimensions, svg_bytes):
    print(json.dumps(dict(engine=name, staves=staves,
        loadMs=round(load*1000, 1), firstFromLoadMs=round(first*1000, 1),
        editMedianMs=round(median(edits)*1000, 1), editP95Ms=round(max(edits)*1000, 1),
        svgBytes=svg_bytes, svgDimensions=dimensions)), flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("resources", type=Path)
    parser.add_argument("helper", type=Path)
    parser.add_argument("assets", type=Path)
    args = parser.parse_args()
    source = Path(__file__).resolve().parents[2]/"tools/notation/orchestra.js"
    with sync_playwright() as playwright, TemporaryDirectory() as folder:
        browser = playwright.webkit.launch()
        wasm = engine_page(browser, args.resources.resolve())
        native = engine_page(browser, args.resources.resolve())
        native.evaluate("engine.destroy(false)")
        work = Path(folder)
        with subprocess.Popen([args.helper.resolve(), args.assets.resolve()], cwd=work,
                              stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True,
                              bufsize=1) as process, selectors.DefaultSelector() as selector:
            selector.register(process.stdout, selectors.EVENT_READ)
            try:
                request(process, selector, "PING")
                for staves in (10, 30, 60, 100):
                    xml = subprocess.check_output(["node", source, str(staves)], text=True)
                    (work/"input.musicxml").write_text(xml)
                    start = perf_counter()
                    generation, rev, parts, measures = request(process, selector, "LOAD")
                    assert (int(parts), int(measures)) == (staves, 8)
                    loaded = perf_counter()
                    request(process, selector, f"PAGE {generation} {rev} 0")
                    svg = (work/"page.svg").read_text()
                    dimensions = native.evaluate(PRESENT, svg)
                    first = perf_counter() - start
                    note, *_ = request(process, selector, f"FIRST {generation} {rev}")
                    edits = []
                    for _ in range(8):
                        before = perf_counter()
                        updated, = request(process, selector, f"PITCH {generation} {rev} {note} 75")
                        request(process, selector, f"PAGE {generation} {updated} 0")
                        native.evaluate(PRESENT, (work/"page.svg").read_text())
                        edits.append(perf_counter()-before)
                        rev, = request(process, selector, f"PITCH {generation} {updated} {note} 74")
                    record("Engrave", staves, loaded-start, first, edits, dimensions, len(svg.encode()))

                    start = perf_counter()
                    wasm.evaluate("""async xml=>{
                        await engine.rpc('destroy',[]);
                        const data=new TextEncoder().encode(xml);
                        await engine.rpc('load',['musicxml',data,[],true],[data.buffer]);
                        await engine.setLayoutMode(0);
                    }""", xml)
                    loaded = perf_counter()
                    svg = wasm.evaluate("engine.saveSvg(0)")
                    dimensions = wasm.evaluate(PRESENT, svg)
                    first = perf_counter() - start
                    metadata = wasm.evaluate("engine.metadata()")
                    assert len(metadata["parts"]) == staves and metadata["measures"] == 8
                    edits = []
                    for _ in range(8):
                        assert wasm.evaluate("""async()=>{
                            const s=(await engine.segmentPositions()).elements[0];
                            await engine.selectElementAtPoint(0,s.x+16,s.y+25);
                            return (await engine.contextSelectionInfo()).selection.type==='Note';
                        }""")
                        before = perf_counter()
                        assert wasm.evaluate("engine.pitchUp()")
                        wasm.evaluate(PRESENT, wasm.evaluate("engine.saveSvg(0)"))
                        edits.append(perf_counter()-before)
                        assert wasm.evaluate("engine.undo()")
                    record("MuseScore", staves, loaded-start, first, edits, dimensions, len(svg.encode()))
            finally:
                if process.poll() is None:
                    try:
                        request(process, selector, "QUIT")
                        assert process.wait(timeout=5) == 0
                    finally:
                        if process.poll() is None:
                            process.kill()
        browser.close()


if __name__ == "__main__":
    main()
