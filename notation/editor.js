// SPDX-License-Identifier: GPL-3.0-or-later
'use strict';
const $ = id => document.getElementById(id);
const host = window.__JUCE__?.backend;
const statusText = msg => $('status').textContent = msg;
let engine, clip, written, mode='select', layout=0, zoom=1, pages=[], segments=[], measures=[];
let serial=Promise.resolve(), dirty=false, tick=-1, filter="", entryPart="", concert=false, scrollScheduled=false;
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
    if (engine && link && document.body.classList.contains('bound')) {
        await engine.rpc('destroy',[]);
        await engine.rpc('load',['musicxml',bytes,[],true],[bytes.buffer]);
    } else {
        const previous=engine;
        engine=await Engraver.load('musicxml',bytes);
        previous?.destroy(false);
    }
    await engine.setLayoutMode(layout);
    clip=link;
    document.body.classList.toggle('bound',!!clip);
    $('mode').textContent=clip?(clip.ensemble?'Tracktion / Ensemble':'Tracktion / Selected region'):'MusicXML / Written score';
    if (!clip) {tick=-1;send('detach');}
    dirty=false;
    tool('select');
    await render();
    if (clip) {
        $('picture-row').hidden=!(clip.picture?.length);
        $('picture').replaceChildren(new Option('Go to cue or hit',''),
            ...(clip.picture||[]).map(([at,label,tc])=>new Option(label+' · '+tc,at)));
        $('part').replaceChildren(...written.parts.map(p=>new Option(p.name,p.id)));
        if(!written.parts.some(p=>p.id===entryPart)) entryPart=written.parts[0].id;
        selectStaff(written.events.find(e=>e.id===clip.selected)?.part||entryPart,clip.selected);
        const notice=[];
        if(clip.omitted) notice.push(clip.omitted+' other regions omitted.');
        if(written.excluded) notice.push(written.excluded+' notes exceed four voices.');
        statusText(notice.join(' ')||'Shift-click a bar to seek. Space uses the Studio transport.');
    } else statusText('Select a note to edit. Option-click in Note mode to add a chord tone.');
}

function selectStaff(part,id) {
    entryPart=part;
    $('part').value=part;
    const staff=written.parts.find(p=>p.id===part);
    const list=written.events.filter(n=>n.part===part);
    $('event').replaceChildren(new Option('Select event',''),
        ...list.map(n=>new Option(Score.name(n.pitch)+' · beat '+(n.start+1).toFixed(3),n.id)));
    $('transpose').value=String(staff?.transpose||0);
    $('profile').textContent=staff?.techniques?.length?staff.techniques.join(', '):'';
    choose(id);
}

function updateFilter() {
    const parts=clip.parts||[];
    const families=[...new Set(parts.map(p=>Score.family(p.instrument)))].filter(f=>f!=='Other');
    $('part-view').replaceChildren(new Option('Full score',''),
        ...families.map(f=>new Option(f,f)), ...parts.map(p=>new Option(p.name,p.id)));
    if(![...$('part-view').options].some(o=>o.value===filter)) filter='';
    $('part-view').value=filter;
}

async function project(packet) {
    clip=packet;
    updateFilter();
    written=Score.projection(packet,filter,concert);
    await loadScore(written.xml,packet);
}

function resize() {
    $('zoom').value=Math.round(zoom*100)+'%';
    const unit=Math.max(285,Math.min(1060,$('view').clientWidth-44))/2977.2;
    for(const p of pages) {
        p.el.style.width=p.width*unit*zoom+'px';
        p.el.style.aspectRatio=p.width+'/'+p.height;
    }
    scheduleVisible();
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
function freePage(page) {
    if(page.url) URL.revokeObjectURL(page.url);
    page.url=null;
    page.img?.remove();
    page.img=null;
}
async function drawPage(page) {
    if(page.img || !pages.includes(page)) return;
    const svg=await engine.saveSvg(page.index,false,false);
    if(!pages.includes(page)) return;
    const match=svg.match(/viewBox="0 0 ([\d.]+) ([\d.]+)"/);
    if(!match) throw Error('Could not read the engraved page size.');
    const [,width,height]=match.map(Number);
    const img=document.createElement('img');
    page.width=width;
    page.height=height;
    page.img=img;
    page.url=URL.createObjectURL(new Blob([svg],{type:'image/svg+xml'}));
    img.alt='Score page '+(page.index+1);
    img.draggable=false;
    img.src=page.url;
    img.onclick=e=>{
        $('view').focus({preventScroll:true});
        const b=img.getBoundingClientRect();
        const x=(e.clientX-b.left)*width/b.width, y=(e.clientY-b.top)*height/b.height;
        queue(()=>pages.includes(page)&&point(page.index,x,y,e.shiftKey,e.altKey));
    };
    page.el.prepend(img);
    resize();
}
function nearby(margin) {
    const view=$('view').getBoundingClientRect();
    return pages.filter(p=>{
        const box=p.el.getBoundingClientRect();
        return box.bottom>=view.top-margin && box.top<=view.bottom+margin;
    });
}
function scheduleVisible() {
    if(scrollScheduled) return;
    scrollScheduled=true;
    requestAnimationFrame(()=>queue(async()=>{
        try {
            const retain=new Set(nearby($('view').clientHeight));
            for(const p of pages) if(!retain.has(p) && p.img) freePage(p);
            const next=nearby(200).find(p=>!p.img);
            if(next) await drawPage(next);
        } finally { scrollScheduled=false; }
        if(nearby(200).some(p=>!p.img)) scheduleVisible();
    }));
}
async function render() {
    const meta=await engine.metadata();
    const geometry=await engine.measurePositions();
    measures=geometry.elements;
    segments=(await engine.segmentPositions()).elements.filter(s=>s.geometryAvailable);
    $('title').textContent=clip?.name || meta.title || meta.parts[0]?.name || 'Untitled';
    $('summary').textContent=meta.parts.length+' '+(meta.parts.length===1?'part':'parts')+' · '+meta.measures+' bars';
    $('where').textContent=layout?'Continuous':meta.pages+' page'+(meta.pages===1?'':'s');
    const scroll={top:$('view').scrollTop,left:$('view').scrollLeft};
    pages.forEach(freePage);
    pages=Array.from({length:meta.pages},(_,index)=>{
        const el=document.createElement('div');
        el.className='sheet';
        return {index,el,width:geometry.pageSize?.width||2977.2,height:geometry.pageSize?.height||4210};
    });
    $('paper').replaceChildren(...pages.map(p=>p.el));
    resize();
    $('view').scrollTo(scroll.left,scroll.top);
    for(const p of nearby(0)) await drawPage(p);
    if(!clip) await highlight();
    else cursor(tick,false);
}
$('view').addEventListener('scroll',scheduleVisible,{passive:true});
function choose(id) {
    const n=written?.events.find(e=>e.id===id);
    $('event').value=n?.id||'';
    const shown=n ? Score.name(n.displayedPitch,n.spelling==='flat') : '';
    $('object').textContent=n?
        shown+(n.pitch!==n.displayedPitch?' / MIDI '+Score.name(n.pitch):'')+' · '+n.duration.toFixed(3)+' beats':
        'Select a performed note';
    $('spelling').value=n?.spelling||'';
    $('written-duration').value=String(n?.writtenDuration||0);
    marker('focus',n && segments.find(s=>s.writtenTick===n.at*120));
}
function cursor(beat,follow=true) {
    tick=beat;
    if (!clip || beat<0 || beat>=clip.length) return marker('cursor');
    const i=segments.findLastIndex(s=>s.writtenTick<=beat*480);
    if (i<0) return;
    const s=segments[i], next=segments[i+1];
    const phase=(beat*480-s.writtenTick)/Math.max(1,(next?.writtenTick??clip.length*480)-s.writtenTick);
    const dx=next && next.page===s.page && next.x>s.x?next.x-s.x:s.sx;
    marker('cursor',{...s,x:s.x+dx*phase});
    const a=$('cursor')?.getBoundingClientRect(),b=$('view').getBoundingClientRect();
    if(follow && a && (a.left<b.left || a.right>b.right || a.top<b.top || a.bottom>b.bottom))
        $('cursor').scrollIntoView({block:'nearest',inline:'center'});
}
function tool(id) {
    mode=id;
    for(const k of ['select','note','rest']) $(k).classList.toggle('active',k===mode);
    statusText(mode==='note' && clip?'Click a segment to insert the entry pitch.':'Click the score with the selected tool.');
}
async function point(page,x,y,shift,addChord=false) {
    if(clip) {
        const dist=s=>Math.abs(x-s.x)+Math.max(0,s.y-y,y-s.y-s.sy)*3;
        const m=measures.find(m=>m.page===page && x>=m.x && x<=m.x+m.sx && y>=m.y-120 && y<=m.y+m.sy+120);
        if(!m) return statusText('Click within a measure.');
        if(shift) return send('seek',{start:m.writtenTick/480});
        const bar=written.bars.find(b=>b.first*120===m.writtenTick);
        const s=segments.filter(s=>s.page===page && s.writtenTick>=m.writtenTick &&
            (!bar||s.writtenTick<bar.last*120)).sort((a,b)=>dist(a)-dist(b))[0];
        if(!s) return;
        if(mode==='note') return send('add',{part:entryPart,start:s.writtenTick/480,pitch:+$('pitch').value,duration:2**(4-Number($('duration').value))});
        const hit=await engine.hitTestScoreObject(page,x,y);
        const location=hit.location||{};
        const staff=written.parts[location.staffIndex]|| (written.parts.length===1?written.parts[0]:null);
        let candidates=written.events.filter(n=>n.part===staff?.id && n.at*120===s.writtenTick && n.voice===location.voiceIndex);
        if(candidates.length>1) {
            const pitch=hit.pitch ?? hit.note?.pitch ?? hit.details?.pitch;
            if(Number.isInteger(pitch)) candidates=candidates.filter(n=>n.pitch===pitch||n.displayedPitch===pitch);
        }
        if(hit.kind!=='note'||candidates.length!==1) return statusText('Choose the staff and exact performed note in the inspector.');
        selectStaff(candidates[0].part,candidates[0].id);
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
        ok=mode==='rest'?await engine.enterRest():await engine.putNote(page,x,y,!addChord);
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
        if(!engine) return;
        if(clip) return send(op,data);
        await changed(await engine[method]());
    });
}
command('up','pitchUp','move',{steps:1,delta:0});
command('down','pitchDown','move',{steps:-1,delta:0});
command('delete','deleteSelection');
command('undo','undo');
command('redo','redo');
command('shorter','halfDuration','length',{delta:-.25});
command('longer','doubleDuration','length',{delta:.25});
command('tie','addTie');
command('slur','addSlur');
$('triplet').onclick=()=>queue(async()=>changed(await engine.addTuplet(3)));
$('tempo').onchange=()=>{
    const bpm=+$('tempo').value;
    if(bpm>=20 && bpm<=400) queue(async()=>changed(await engine.addTempoText(bpm)));
    $('tempo').value='';
};
$('picture').onchange=()=>{
    const at=$('picture').value;
    if(at!=='') send('seek',{start:Number(at)});
    $('picture').value='';
};
$('part').onchange=()=>selectStaff($('part').value);
$('pitch-view').onchange=()=>queue(async()=>{concert=$('pitch-view').value==='concert';await project(clip);});
$('transpose').onchange=()=>send('transpose',{part:entryPart,value:Number($('transpose').value)});
$('spelling').onchange=()=>{if($('event').value) send('spelling',{value:$('spelling').value});};
$('written-duration').onchange=()=>{if($('event').value) send('writtenDuration',{value:$('written-duration').value});};
$('part-view').onchange=()=>queue(async()=>{filter=$('part-view').value;await project(clip);});
$('next').onclick=()=>queue(async()=>{await engine.selectNextChord();await highlight();});
$('earlier').onclick=()=>send('move',{steps:0,delta:-.25});
$('later').onclick=()=>send('move',{steps:0,delta:.25});
$('event').onchange=()=>{choose($('event').value);if($('event').value)send('select');};
for(const id of ['select','note','rest']) $(id).onclick=()=>tool(id);
for(const [id,sign] of [['more',1],['less',-1]]) $(id).onclick=()=>{
    zoom=Math.min(3,Math.max(.4,zoom+sign*.1));resize();
};
for(const [id,value] of [['line',2],['pages',0]]) $(id).onclick=()=>queue(async()=>{
    if(!engine || layout===value) return;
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
    if(value) queue(async()=>{
        if(clip) return send(id,{value:value==='clear'?'':value});
        if(value==='clear') return statusText('Select the written mark and press Delete.');
        if(id==='art' && !['accent','staccato','tenuto'].includes(value))
            return changed(await engine.addStaffText(value));
        await changed(await fn(value));
    });
};
document.addEventListener('keydown',e=>{
    if(e.target.closest('input,select,button,summary')) return;
    if(e.code==='Space' && host) {e.preventDefault();send('transport');return;}
    if(clip && e.shiftKey && ['ArrowLeft','ArrowRight'].includes(e.key)) {
        e.preventDefault();$(e.key==='ArrowLeft'?'earlier':'later').click();return;
    }
    const action=({ArrowUp:'up',ArrowDown:'down',Backspace:'delete',Delete:'delete',Escape:'select'})[e.key]||
        ((e.metaKey||e.ctrlKey)&&e.key.toLowerCase()==='z'?(e.shiftKey?'redo':'undo'):null);
    if(action) {e.preventDefault();$(action).click();}
});
$('save').onclick=()=>queue(async()=>{
    if(!engine) return;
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
$('ensemble').onclick=()=>{if(canReplace()) send('ensemble');};
$('projectTools').addEventListener('click',event=>{
    if(event.target.tagName==='BUTTON') $('projectTools').open=false;
});
$('publish').onclick=()=>{if(engine) $('publication').showModal();};
$('close-publish').onclick=()=>$('publication').close();
$('cancel-publish').onclick=()=>send('cancelPublish');
$('publication-form').onsubmit=event=>{
    event.preventDefault();
    $('publication').close();
    queue(async()=>{
        const xml=await engine.saveXml();
        $('cancel-publish').hidden=false;
        send('publish',{xml,scope:$('publish-scope').value,format:$('publish-format').value,
            paper:$('publish-paper').value,staff:+$('publish-staff').value,title:$('publish-title').value,
            composer:$('publish-composer').value,changeTools:$('publish-tools').checked});
    });
};
$('store').onclick=()=>queue(async()=>{
    if(engine && !clip) send('storeScore',{xml:await engine.saveXml(),layout,zoom});
});
$('reopen').onclick=()=>{if(canReplace()) send('reopenScore');};
$('release').onclick=()=>{
    if(!canReplace()) return;
    queue(async()=>{
        if(engine) await engine.destroy(false);
        engine=clip=written=null;
        pages.forEach(freePage);
        pages=[]; segments=[]; measures=[];
        $('paper').replaceChildren();
        document.body.classList.remove('bound');
        $('mode').textContent='No score open';
        $('title').textContent='';
        $('summary').textContent='';
        $('object').textContent='';
        $('where').textContent='';
        dirty=false;
        send('detach');
        statusText('Open MusicXML, Ensemble or Selected Region to resume.');
    });
};
window.addEventListener('resize',resize);
if(host){
    document.body.classList.add('native');
    const listen=(name,fn)=>host.addEventListener(name,fn);
    listen('clip',packet=>queue(()=>project(packet)));
    listen('beat',value=>{tick=value;if(clip) cursor(value);});
    listen('selection',id=>queue(()=>{
        if(!clip) return;
        const event=written.events.find(n=>n.id===id);
        if(event) selectStaff(event.part,id);
        else choose('');
    }));
    listen('notice',msg=>{if(msg==='MusicXML saved.'||msg.startsWith('Written score stored.')) dirty=false;statusText(msg);});
    listen('appearance',config=>{
        const css=document.documentElement.style;
        css.fontSize=config.size+'px';
        css.colorScheme=config.light?'light':'dark';
        for(const [key,value] of Object.entries(config))
            if(key!=='size'&&key!=='light') css.setProperty('--'+key,value);
        resize();
    });
    listen('publishing',msg=>{$('cancel-publish').hidden=true;statusText(msg);});
    listen('projectScore',data=>queue(async()=>{
        zoom=Number(data.zoom)||1;
        layout=data.layout===2?2:0;
        $('line').classList.toggle('active',!!layout);
        $('pages').classList.toggle('active',!layout);
        await loadScore(data.musicxml);
    }));
    listen('stale',msg=>{marker('cursor');statusText(msg);});
    listen('openXml',xml=>queue(()=>loadScore(xml)));
    listen('unavailable',msg=>queue(async()=>{if(!engine || clip) await loadScore(Score.study());statusText(msg);}));
    send('ready');
} else queue(()=>loadScore(Score.study()));
