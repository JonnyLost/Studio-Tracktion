// SPDX-License-Identifier: GPL-3.0-or-later
// Appended only to a staged editor for benchmarks. The Swift harness checks
// exported pitch after this task restores the original four-part study.
queue(async()=>{
    const measurements=[];
    const ms=(a,b)=>Math.round((b-a)*10)/10;
    const decode=async()=>Promise.all([...document.images].map(img=>img.decode()));
    const frame=()=>new Promise(resolve=>requestAnimationFrame(()=>requestAnimationFrame(resolve)));
    // Scroll rendering is ordinarily queued by the UI. Advance it directly
    // here so it can finish within this benchmark's serialized test task.
    const visible=async()=>{
        for(const p of nearby(0)) await drawPage(p);
        await decode();
        await frame();
    };
    const tall=n=>{
        const height=n*130+520;
        return Score.study(n,8).replace('<part-list>','<defaults><scaling><millimeters>7</millimeters>'+
            '<tenths>40</tenths></scaling><page-layout><page-height>'+height+'</page-height>'+
            '<page-width>1800</page-width></page-layout></defaults><part-list>');
    };
    try {
        for (const n of [10,30,60,100]) {
            statusText('Benchmark · '+n+' staves');
            const bytes=new TextEncoder().encode(tall(n));
            const startEpochMs=Date.now();
            await engine.rpc('destroy',[]);
            const start=performance.now();
            await engine.rpc('load',['musicxml',bytes,[],true],[bytes.buffer]);
            layout=0;
            await engine.setLayoutMode(layout);
            const loaded=performance.now();
            await render();
            await visible();
            const ready=performance.now(), rendered=pages.filter(p=>p.img).length, total=pages.length;
            const edit=[], command=[];
            for(let i=0;i<8;i++) {
                const first=segments[0];
                await engine.selectElementAtPoint(0,first.x+16,first.y+25);
                if ((await engine.contextSelectionInfo()).selection.type!=='Note') throw Error('Selection failed');
                const before=performance.now();
                if (!await engine.pitchUp()) throw Error('Pitch failure');
                const edited=performance.now();
                await render();
                await visible();
                command.push(ms(before,edited));
                edit.push(ms(before,performance.now()));
                if (!await engine.undo()) throw Error('Undo');
            }
            if ((await engine.metadata()).parts.length!==n) throw Error('Part count mismatch');
            const scrolled=performance.now();
            $('view').scrollTop=pages.at(-1).el.offsetTop-pages[0].el.offsetTop;
            await visible();
            const scroll=ms(scrolled,performance.now());
            const zoomed=performance.now();
            zoom=1.1;
            resize();
            await frame();
            const zoomMs=ms(zoomed,performance.now());
            zoom=1;
            $('view').scrollTo(0,0);
            resize();
            await visible();
            const idleEpochMs=Date.now();
            await new Promise(resolve=>setTimeout(resolve,700));
            const sorted=[...edit].sort((a,b)=>a-b);
            measurements.push({staves:n,pages:total,renderedAtFirstPaint:rendered,loadAndLayoutMs:ms(start,loaded),
                firstVisibleMs:ms(loaded,ready),firstPaintFromLoadMs:ms(start,ready),
                editMedianMs:(sorted[3]+sorted[4])/2,editP95Ms:sorted[Math.ceil(.95*sorted.length)-1],
                coldScrollMs:scroll,zoomMs,edit,command,startEpochMs,idleEpochMs,endEpochMs:Date.now()});
        }
    } finally {
        await engine.rpc('destroy',[]);
        await engine.rpc('load',['musicxml',new TextEncoder().encode(Score.study()),[],true]);
        layout=0;
        await engine.setLayoutMode(0);
        await render();
        await decode();
        const result=document.createElement('div');
        result.id='scale-results';
        result.textContent='METRICS '+JSON.stringify(measurements);
        result.style='position:fixed;left:-10000px;top:0';
        document.body.append(result);
    }
});
