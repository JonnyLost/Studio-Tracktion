"""Test SVG reuse opportunities. Re-render every page to establish ground truth."""
import json
from pathlib import Path
import sys
from playwright.sync_api import sync_playwright

with sync_playwright() as p:
    b = p.webkit.launch()
    tab = b.new_page()
    tab.goto((Path(sys.argv[1])/"index.html").resolve().as_uri())
    tab.evaluate("serial")
    for staves, bars in ((4, 128), (10, 48)):
        data = tab.evaluate("""async ([staves, bars]) => {
            const xml = new TextEncoder().encode(Score.study(staves, bars));
            await engine.rpc('destroy', []);
            const start = performance.now();
            await engine.rpc('load',['musicxml',xml.slice(),[],false]);
            const progress = await engine.layoutUntilPageState(0);
            const firstPreview = await engine.saveSvg(0, false, false);
            const previewMs = Math.round(performance.now()-start);
            await engine.rpc('destroy',[]);
            const regular = performance.now();
            await engine.rpc('load',['musicxml',xml,[],true],[xml.buffer]);
            const regularPage = await engine.saveSvg(0, false, false);
            const regularMs = Math.round(performance.now()-regular);
            const draw = async () => {
                const pages = (await engine.metadata()).pages;
                const svg = [], ms = [];
                for(let i = 0; i < pages; i++) {
                    const start = performance.now();
                    svg.push(await engine.saveSvg(i, false, false));
                    ms.push(performance.now() - start);
                }
                const positions = (await engine.measurePositions()).elements;
                return {svg, ms, positions};
            };
            const original = await draw();
            const initialXml = await engine.saveXml();
            const first = (await engine.segmentPositions()).elements[0];
            await engine.selectElementAtPoint(0, first.x+16, first.y+25);
            const selected = await engine.contextSelectionInfo();
            if (selected.selection.type !== 'Note' || !(await engine.pitchUp())) throw Error('Edit');
            const updated = await draw();
            if (!await engine.undo()) throw Error('Undo');
            await engine.clearSelection();
            const restored = await draw();
            const restoredXml = await engine.saveXml();
            const diagnostic = [];
            for(let i = 0; i < original.svg.length; i++) {
                const a = original.svg[i], b = restored.svg[i];
                if (a===b || !b) continue;
                let j=0;
                while(a[j]===b[j]) j++;
                const sample=s=>s.slice(Math.max(0,j-35),j+60);
                diagnostic.push({page:i+1, before:sample(a), after:sample(b)});
            }
            function compare(view) {
                const changed = [], moved = [];
                for (let i=0; i<Math.max(original.svg.length, view.svg.length); i++)
                    if(original.svg[i]!==view.svg[i]) changed.push(i+1);
                view.positions.forEach((r,i)=>{
                    if(['x','y','sx','sy','page'].some(k=>original.positions[i][k]!==r[k])) moved.push(i+1);
                });
                return {pages:view.svg.length, changed, moved,
                    firstSvgMs:Math.round(view.ms[0]), totalSvgMs:Math.round(view.ms.reduce((x,y)=>x+y,0))};
            }
            return {staves, bars, progress, previewMs, regularMs, samePreview:firstPreview===regularPage,
                diagnostic, undoXml:initialXml===restoredXml, pages:original.svg.length, edit:compare(updated), undo:compare(restored)};
        }""", [staves, bars])
        print(json.dumps(data), flush=True)
        assert data["samePreview"] and data["undoXml"]
        assert data["pages"] > 1 and 1 in data["edit"]["changed"]
    b.close()
