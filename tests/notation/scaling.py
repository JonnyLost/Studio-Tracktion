"""Measure full-score loading and a real edit while reusing the same MuseScore worker."""
from pathlib import Path
from playwright.sync_api import sync_playwright
import sys
import json

with sync_playwright() as p:
    b=p.webkit.launch()
    t=b.new_page(viewport={'width':1280,'height':800})
    t.goto((Path(sys.argv[1])/'index.html').resolve().as_uri())
    t.evaluate('serial')
    t.evaluate("""()=>{
        window.performanceTrial=async(n)=>{
            const bytes=new TextEncoder().encode(Score.study(n,8));
            await engine.rpc('destroy',[]);
            const start=performance.now();
            await engine.rpc('load',['musicxml',bytes,[],true],[bytes.buffer]);
            const loaded=performance.now();
            const meta=await engine.metadata();
            if(meta.parts.length!==n) throw Error('missing staff');
            const page=await engine.saveSvg(0);
            const first=performance.now();
            const pages=await engine.measurePositions();
            const pageOverflow=pages.elements.filter(e=>e.y+e.sy>pages.pageSize.height || e.y<0).length;
            const state=await engine.setLayoutMode(2);
            const segs=(await engine.segmentPositions()).elements;
            const s=segs[0];
            const selected=await engine.selectElementAtPoint(0,s.x+16,s.y+25);
            if(!selected || (await engine.contextSelectionInfo()).selection.type!=='Note') throw Error('selection failed');
            const before=performance.now();
            if(!await engine.pitchUp()) throw Error('pitch failed');
            const after=performance.now();
            const line=await engine.saveSvg(0);
            const done=performance.now();
            if(!await engine.undo()) throw Error('undo failed');
            if(!page.includes('<svg')||!line.includes('<svg')) throw Error('missing score');
            return {staves:n,pages:meta.pages,pageOverflow,loadMs:Math.round(loaded-start),
                firstPageMs:Math.round(first-loaded),editMs:Math.round(after-before),
                refreshLineMs:Math.round(done-after)};
        };
    }""")
    for i in range(3):
        for n in (10,30,60,100):
            print(json.dumps(dict(trial=i+1,**t.evaluate('n=>performanceTrial(n)',n))),flush=True)
    b.close()
