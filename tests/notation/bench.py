"""Warm WebKit, one cold load then incremental worker reuse. Synthetic score per size."""
import json
import sys
import threading
import time
from pathlib import Path
import psutil
from playwright.sync_api import sync_playwright

root = Path(sys.argv[1]).resolve()
process = psutil.Process()
def sample():
    rss = cpu = 0
    for child in process.children(recursive=True):
        try:
            rss += child.memory_info().rss
            t = child.cpu_times()
            cpu += t.user + t.system
        except psutil.Error:
            pass
    return rss / 1048576, cpu

with sync_playwright() as p:
    b=p.webkit.launch()
    t=b.new_page(viewport={'width':1280,'height':800})
    t.goto((root/'index.html').as_uri())
    t.evaluate('serial')
    t.evaluate('''async()=>{
        await engine.setLayoutMode(2);
        window.benchScore=async n=>{
            const data=new TextEncoder().encode(Score.study(n,8));
            const start=performance.now();
            await engine.rpc('destroy',[]);
            await engine.rpc('load',['musicxml',data,[],true],[data.buffer]);
            await engine.setLayoutMode(2);
            const layout=performance.now();
            const svg=await engine.saveSvg(0);
            const done=performance.now();
            const image=new Image();
            const url=URL.createObjectURL(new Blob([svg],{type:'image/svg+xml'}));
            image.src=url;
            await image.decode();
            URL.revokeObjectURL(url);
            const decoded=performance.now();
            const meta=await engine.metadata();
            if(meta.parts.length!==n || meta.measures!==8) throw Error("wrong score size");
            return {staves:n,xmlAndLayoutMs:Math.round(layout-start),svgMs:Math.round(done-layout),
                decodeMs:Math.round(decoded-done),svgChars:svg.length,wasmMiB:(await engine.memoryInfo()).wasmHeapBytes/1048576};
        }
    }''')
    for n in (10,30,60,100):
        rss,cpu=sample()
        peak=[rss]
        stop=threading.Event()
        def watch():
            while not stop.wait(.025):
                peak.append(sample()[0])
        thread=threading.Thread(target=watch)
        thread.start()
        start=time.perf_counter()
        try:
            data=t.evaluate('n=>benchScore(n)', n)
        finally:
            stop.set()
            thread.join()
        end,used=sample()
        elapsed=time.perf_counter()-start
        data.update(wallSec=round(elapsed,3),cpuSec=round(used-cpu,3),
            cpuPercent=round((used-cpu)*100/elapsed),rssBeforeMiB=round(rss),
            peakRssMiB=round(max(peak+[end])),rssAfterMiB=round(end))
        print(json.dumps(data),flush=True)
    b.close()
