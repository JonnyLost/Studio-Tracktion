"""Verify 8-bar stress scores actually fit the declared conductor page."""
import sys
from pathlib import Path
import subprocess
from playwright.sync_api import sync_playwright

with sync_playwright() as p:
    b=p.webkit.launch()
    t=b.new_page(viewport={'width':1280,'height':820})
    t.goto((Path(sys.argv[1])/'index.html').resolve().as_uri())
    t.evaluate('serial')
    for n in (10,30,60,100):
        xml=subprocess.check_output(['node',Path(__file__).resolve().parents[2]/'tools/notation/orchestra.js',str(n)],text=True)
        result=t.evaluate("""async xml=>{
            await engine.rpc('destroy',[]);
            await engine.rpc('load',['musicxml',new TextEncoder().encode(xml),[],true]);
            await render();
            await Promise.all([...document.images].map(i=>i.decode()));
            const meta=await engine.metadata();
            return {staves:meta.parts.length, pages:pages.length, height:pages[0].height,
                overflow:measures.filter(m=>m.y<0 || m.y+m.sy>pages[m.page].height).length,
                measures:measures.length};
        }""",xml)
        print(result,flush=True)
        assert result['staves']==n and result['measures']==8 and result['overflow']==0
    b.close()
