// SPDX-License-Identifier: GPL-3.0-or-later
// Appended only in the Intel WKWebView test directory. The harness waits for
// serial, then verifies a pitch edit on the restored four-part study.
queue(async()=>{
    const report=[];
    const paint=async()=>{
        await render();
        await Promise.all([...document.images].map(img=>img.decode()));
    };
    try {
        for (const n of [10,30,60,100]) {
            const bytes=new TextEncoder().encode(Score.study(n,8));
            await engine.rpc('destroy',[]);
            const start=performance.now();
            await engine.rpc('load',['musicxml',bytes,[],true],[bytes.buffer]);
            await engine.setLayoutMode(2);
            const loaded=performance.now();
            await paint();
            const ready=performance.now();
            const first=segments[0];
            const selected=await engine.selectElementAtPoint(0,first.x+16,first.y+25);
            if (!selected || (await engine.contextSelectionInfo()).selection.type!=='Note')
                throw Error('Selection failed');
            const before=performance.now();
            if (!await engine.pitchUp()) throw Error('Pitch failure');
            const edited=performance.now();
            await paint();
            const refreshed=performance.now();
            if (!await engine.undo() || (await engine.metadata()).parts.length!==n)
                throw Error('Undo or part count');
            const ms=(a,b)=>Math.round(b-a);
            report.push({staves:n,loadAndLayoutMs:ms(start,loaded),renderDecodeMs:ms(loaded,ready),
                pitchMs:ms(before,edited),refreshDecodeMs:ms(edited,refreshed),
                heapMiB:(await engine.memoryInfo()).wasmHeapBytes/1048576});
        }
    } finally {
        await engine.rpc('destroy',[]);
        await engine.rpc('load',['musicxml',new TextEncoder().encode(Score.study()),[],true]);
        await engine.setLayoutMode(0);
        await paint();
        const result=document.createElement('div');
        result.textContent='METRICS '+JSON.stringify(report);
        result.style='position:fixed;left:-10000px;top:0';
        document.body.append(result);
    }
});
