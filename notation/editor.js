// SPDX-License-Identifier: GPL-3.0-or-later
'use strict';
const $ = id => document.getElementById(id);
const host = window.__JUCE__?.backend;
const statusText = msg => $('status').textContent = msg;
let engine, clip, written, mode='select', layout=0, zoom=1, pages=[], segments=[], measures=[];
let serial=Promise.resolve(), dirty=false, tick=-1;
function queue(fn) {
    serial = serial.then(fn).catch(e => { console.error(e); statusText(e.message || String(e)); });
    return serial;
}
function send(op,data={}) {
    host?.emitEvent('notation',{op,revision:clip?.revision,id:$('event').value,...data});
}
function validate(xml) {
    if (xml.length>8388608 || /<!ENTITY|<!DOCTYPE[^>]*\[/i.test(xml)) throw Error('Unsupported XML declaration or size.');
    const doc=new DOMParser().parseFromString(xml,'application/xml');
    if (doc.documentElement.localName!=='score-partwise' || doc.querySelector('parsererror,image'))
        throw Error('Choose uncompressed partwise MusicXML without external images.');
}
async function loadScore(xml,link=null) {
    validate(xml);
    statusText('Engraving…');
    const bytes=new TextEncoder().encode(xml);
    // Keep the local worker warm between clip revisions.
    if (engine && link && clip) {
        await engine.rpc('destroy',[]);
        await engine.rpc('load',['musicxml',bytes,[],true],[bytes.buffer]);
    } else {
        const previous=engine;
        engine=await Engraver.load('musicxml',bytes);
        previous?.destroy(false);
    }
    if (layout) await engine.setLayoutMode(layout);
    clip=link;
    document.body.classList.toggle('bound',!!clip);
    $('mode').textContent=clip?'Tracktion   /   Active MIDI clip':'MusicXML   /   Independent score';
    if (!clip) {tick=-1;send('detach');}
    dirty=false;
    tool('select');
    await render();
    if (clip) {
        $('event').replaceChildren(new Option('Select event',''));
        for(const n of written.events)
            $('event').add(new Option(Score.name(n.pitch)+'   ·   beat '+(n.start+1).toFixed(3),n.id));
        $('profile').textContent=clip.techniques.length?'Profile · '+clip.techniques.join(', '):'No linked profile';
        choose(clip.selected);
        statusText('Sixteenth-note display only. Shift-click a bar to seek. Undo affects the project.');
    } else statusText('Select a note to edit it, or choose Note and click the staff. Export to keep changes.');
}

function resize() {
    $('zoom').value=Math.round(zoom*100)+'%';
    const unit = Math.max(620,Math.min(1060,$('view').clientWidth-64))/2977.2;
    for(const p of pages) p.el.style.width=p.width*unit*zoom+'px';
}
function marker(id,box,pad=0) {
    $(id)?.remove();
    if (!box || !pages[box.page]) return;
    const p=pages[box.page],el=document.createElement('div');
    el.id=id;
    el.style.left=(box.x-pad)*100/p.width+'%';
    el.style.top=(box.y-pad)*100/p.height+'%';
    el.style.height=((box.height||box.sy)+2*pad)*100/p.height+'%';
    if(id==='focus') el.style.width=((box.width||box.sx)+2*pad)*100/p.width+'%';
    p.el.append(el);
}
async function highlight() {
    const box=await engine.getSelectionBoundingBox();
    const info=await engine.contextSelectionInfo();
    $('object').textContent=info?.selection?.type || 'Select a note or rest';
    marker('focus',box,8);
}
async function render() {
    const meta=await engine.metadata();
    measures=(await engine.measurePositions()).elements;
    segments=(await engine.segmentPositions()).elements.filter(s=>s.geometryAvailable);
    $('title').textContent=clip?.name || meta.title || meta.parts[0]?.name || 'Untitled';
    $('summary').textContent=meta.parts.length+' parts  ·  '+meta.measures+' bars';
    $('where').textContent=layout?'Continuous':meta.pages+' page'+(meta.pages===1?'':'s');
    const all=[];
    for(let i=0;i<meta.pages;++i) {
        // Use the image sandbox. Imported markup never becomes executable DOM.
        const svg=await engine.saveSvg(i,false,false);
        const [,width,height]=svg.match(/viewBox="0 0 ([\d.]+) ([\d.]+)"/);
        const el=document.createElement('div'),img=document.createElement('img');
        const url=URL.createObjectURL(new Blob([svg],{type:'image/svg+xml'}));
        el.className='sheet';
        img.alt='Score page '+(i+1);
        img.draggable=false;
        img.src=url;
        img.style.aspectRatio=width+'/'+height;
        img.onclick=e=>{
            const b=img.getBoundingClientRect();
            const x=(e.clientX-b.left)*width/b.width, y=(e.clientY-b.top)*height/b.height;
            queue(()=>point(i,x,y,e.shiftKey));
        };
        el.append(img);
        all.push({el,url,width:+width,height:+height});
    }
    pages.forEach(p=>URL.revokeObjectURL(p.url));
    pages=all;
    $('paper').replaceChildren(...pages.map(p=>p.el));
    resize();
    if(!clip) await highlight();
    if(clip) cursor(tick);
}
function choose(id) {
    const n=written?.events.find(e=>e.id===id);
    $('event').value=n?.id||'';
    $('object').textContent=n?Score.name(n.pitch)+'   ·   '+n.duration.toFixed(3)+' beats':'Select a performed note';
    marker('focus',n && segments.find(s=>s.writtenTick===n.at*120));
}
function cursor(beat) {
    tick=beat;
    if (!clip || beat<0 || beat>=clip.length) return marker('cursor');
    const i=segments.findLastIndex(s=>s.writtenTick<=beat*480);
    if (i<0) return;
    const s=segments[i], next=segments[i+1];
    const phase=(beat*480-s.writtenTick)/Math.max(1,(next?.writtenTick??clip.length*480)-s.writtenTick);
    const dx=next && next.page===s.page && next.x>s.x?next.x-s.x:s.sx;
    marker('cursor',{...s,x:s.x+dx*phase});
    const a=$('cursor')?.getBoundingClientRect(),b=$('view').getBoundingClientRect();
    if(a && (a.left<b.left || a.right>b.right || a.top<b.top || a.bottom>b.bottom))
        $('cursor').scrollIntoView({block:'nearest',inline:'center'});
}
function tool(id) {
    mode=id;
    for(const k of ['select','note','rest']) $(k).classList.toggle('active',k===mode);
    statusText(mode==='note' && clip?'Click a segment to insert the entry pitch.':'Click the score with the selected tool.');
}
async function point(page,x,y,shift) {
    if(clip) {
        const dist=s=>Math.abs(x-s.x)+Math.max(0,s.y-y,y-s.y-s.sy)*3;
        const m=measures.find(m=>m.page===page && x>=m.x && x<=m.x+m.sx && y>=m.y-120 && y<=m.y+m.sy+120);
        if(!m) return statusText('Click within a measure.');
        if(shift) return send('seek',{start:m.writtenTick/480});
        const s=segments.filter(s=>s.page===page && s.writtenTick>=m.writtenTick &&
            s.writtenTick<m.writtenTick+written.bar*120).sort((a,b)=>dist(a)-dist(b))[0];
        if(!s) return;
        if(mode==='note') return send('add',{start:s.writtenTick/480,pitch:+$('pitch').value,duration:2**(4-Number($('duration').value))});
        const hit=await engine.hitTestScoreObject(page,x,y);
        const candidates=written.events.filter(n=>n.at*120===s.writtenTick && n.voice===hit.location?.voiceIndex);
        if(hit.kind!=='note'||candidates.length!==1) return statusText('Choose the exact performed note in the inspector for chords and tied notes.');
        choose(candidates[0].id);
        return send('select');
    }
    if(mode==='select') {
        if(shift) await engine.selectMeasureAtPoint(page,x,y);
        else await engine.selectElementAtPoint(page,x,y);
        await highlight();
        return statusText('Use ↑ or ↓ to change pitch, or Delete to remove the selection.');
    }
    await engine.selectElementAtPoint(page,x,y);
    await engine.setNoteEntryMode(true);
    let ok;
    try {
        await engine.setInputDurationType(+$('duration').value);
        ok=mode==='rest'?await engine.enterRest():await engine.putNote(page,x,y,true);
    } finally { await engine.setNoteEntryMode(false); }
    await changed(ok);
}
async function changed(ok) {
    if(ok===false) return statusText('Select a compatible note, rest or measure first.');
    dirty=true;
    await render();
    statusText('Score edited. Export MusicXML to save this independent score.');
}
function command(id,method,op=id,data={}) {
    $(id).onclick=()=>queue(async()=>{
        if(clip) return send(op,data);
        await changed(await engine[method]());
    });
}
command('up','pitchUp','move',{steps:1,delta:0});
command('down','pitchDown','move',{steps:-1,delta:0});
command('delete','deleteSelection');
command('undo','undo');
command('redo','redo');
$('next').onclick=()=>queue(async()=>{await engine.selectNextChord();await highlight();});
$('earlier').onclick=()=>send('move',{steps:0,delta:-.25});
$('later').onclick=()=>send('move',{steps:0,delta:.25});
$('event').onchange=()=>{choose($('event').value);if($('event').value)send('select');};
for(const id of ['select','note','rest']) $(id).onclick=()=>tool(id);
for(const [id,sign] of [['more',1],['less',-1]]) $(id).onclick=()=>{
    zoom=Math.min(3,Math.max(.4,zoom+sign*.1));resize();
};
for(const [id,value] of [['line',2],['pages',0]]) $(id).onclick=()=>queue(async()=>{
    if(layout===value) return;
    await engine.setLayoutMode(value);
    layout=value;
    $('line').classList.toggle('active',!!layout);
    $('pages').classList.toggle('active',!layout);
    await render();
    if(clip) choose($('event').value);
});
'C♭ G♭ D♭ A♭ E♭ B♭ F C G D A E B F♯ C♯'.split(' ').forEach((k,i)=>$('key').add(new Option(k,i-7)));
const actions={
    dynamic:v=>engine.addDynamic(5+['pp','p','mp','mf','f','ff'].indexOf(v)),
    art:v=>engine.addArticulation('artic'+v[0].toUpperCase()+v.slice(1)+'Above'),
    voice:v=>engine.changeSelectedElementsVoice(+v-1),
    meter:v=>engine.setTimeSignature(...v.split('/').map(Number)),
    clef:v=>engine.setClef(+v),key:v=>engine.setKeySignature(+v)
};
for(const [id,fn] of Object.entries(actions)) $(id).onchange=()=>{
    const value=$(id).value;
    $(id).value='';
    if(value) queue(async()=>clip?send(id,{value}):changed(await fn(value)));
};
document.addEventListener('keydown',e=>{
    if(e.target.matches('input,select')) return;
    const action=({ArrowUp:'up',ArrowDown:'down',Backspace:'delete',Delete:'delete',Escape:'select'})[e.key]||
        ((e.metaKey||e.ctrlKey)&&e.key.toLowerCase()==='z'?(e.shiftKey?'redo':'undo'):null);
    if(action) {e.preventDefault();$(action).click();}
});
$('save').onclick=()=>queue(async()=>{
    const xml=await engine.saveXml();
    if(host) return send('save',{xml});
    const link=document.createElement('a');
    link.href=URL.createObjectURL(new Blob([xml],{type:'application/xml'}));
    link.download='Studio.musicxml';link.click();
    setTimeout(()=>URL.revokeObjectURL(link.href),1500);
    dirty=false;
});
function canReplace(){
    if(!dirty || $('status').textContent==='Unsaved edits. Export first or click again to discard.') return true;
    statusText('Unsaved edits. Export first or click again to discard.');return false;
}
$('open').onclick=()=>{if(canReplace()) host?send('open'):$('file').click();};
$('file').onchange=()=>queue(async()=>{
    const file=$('file').files[0];$('file').value='';
    if(file && file.size<=8388608) await loadScore(await file.text());
    else statusText('Choose a MusicXML file up to 8 MiB.');
});
$('reload').onclick=()=>{if(canReplace()) send('reload');};
$('play').onclick=()=>send('play');
$('stop').onclick=()=>send('stop');
window.addEventListener('resize',resize);
if(host){
    document.body.classList.add('native');
    const listen=(name,fn)=>host.addEventListener(name,fn);
    listen('clip',packet=>queue(async()=>{
        written=Score.projection(packet);
        await loadScore(written.xml,packet);
    }));
    listen('beat',value=>{tick=value;if(clip) cursor(value);});
    listen('selection',id=>queue(()=>{if(clip) choose(id);}));
    listen('notice',msg=>{if(msg==='MusicXML saved.') dirty=false;statusText(msg);});
    listen('scale',v=>{document.documentElement.style.fontSize=(14*v/100)+'px';resize();});
    listen('stale',msg=>{marker('cursor');statusText(msg);});
    listen('openXml',xml=>queue(()=>loadScore(xml)));
    listen('unavailable',msg=>queue(async()=>{if(!engine || clip) await loadScore(Score.study());statusText(msg);}));
    send('ready');
} else queue(()=>loadScore(Score.study()));
