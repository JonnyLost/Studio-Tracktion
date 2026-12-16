// SPDX-License-Identifier: GPL-3.0-or-later
'use strict';
const $ = id => document.getElementById(id);
const host = window.__JUCE__?.backend;
const statusText = msg => $('status').textContent = msg;
let engine, clip, written, mode='select', layout=0, zoom=1, pages=[], segments=[], measures=[];
let serial=Promise.resolve(), dirty=false, tick=-1, filter="", entryPart="", concert=false, scrollScheduled=false, viewportActive=true;
let staffBands=[], entryBeat=0, dots=0, pendingStep=null, lastStep=null, clipboard=null, writing=false;
const timeOf = units => units/Score.divisions;
const engineTick = units => timeOf(units)*480;
const selectedDuration = () => Score.durationBeats(Number($('duration').value),dots);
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
    const preserveEntry=!!link && document.body.classList.contains('bound');
    validate(xml);
    statusText('Engraving…');
    const canvas=$('view');
    canvas.setAttribute('aria-busy','true');
    try {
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
        writing=false;
        clip=link;
        document.body.classList.toggle('bound',!!clip);
        $('mode').textContent=clip?(clip.ensemble?'Tracktion / Ensemble':'Tracktion / Selected region'):'MusicXML / Written score';
        if (!clip) {tick=-1;ScoreInteraction.detach();send('detach');}
        dirty=false;
        if(!preserveEntry) {
            entryBeat=0;
            lastStep=null;
            tool('select');
        }
        await render();
        if (clip) refreshLinkedControls();
        else statusText('Select a note to edit. Option-click in Note mode to add a chord tone.');
    } finally {
        canvas.removeAttribute('aria-busy');
    }
}

function refreshLinkedControls() {
    $('picture-row').hidden=!(clip.picture?.length);
    $('picture').replaceChildren(new Option('Go to cue or hit',''),
        ...(clip.picture||[]).map(([at,label,tc])=>new Option(label+' · '+tc,at)));
    $('part').replaceChildren(...written.parts.map(p=>new Option(p.name,p.id)));
    if(!written.parts.some(p=>p.id===entryPart)) entryPart=written.parts[0].id;
    selectStaff(written.events.find(e=>e.id===clip.selected)?.part||entryPart,clip.selected);
    ScoreInteraction.refreshSelection(clip.selected);
    const notice=[];
    if(clip.omitted) notice.push(clip.omitted+' other regions omitted.');
    if(written.excluded) notice.push(written.excluded+' notes exceed four voices.');
    markEntry();
    statusText(notice.join(' ')||(mode==='note'?'Click a staff or enter A–G.':'Drag to select notes. Shift-click extends a passage. Use Seek or Space for transport.'));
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
    ScoreInteraction.resetForPacket(packet);
    clip=packet;
    updateFilter();
    if(pendingStep && pendingStep.revision!==packet.revision) {
        entryBeat=pendingStep.next;
        lastStep=pendingStep.last;
        pendingStep=null;
    }
    const next=Score.projection(packet,filter,concert);
    const keepEngraving=engine && document.body.classList.contains('bound') && written?.xml===next.xml;
    written=next;
    if(keepEngraving) {ScoreInteraction.rebuildGeometry();refreshLinkedControls();}
    else await loadScore(written.xml,packet);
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
    let el=$(id);
    if (!box || !pages[box.page]) {
        el?.remove();
        return;
    }
    const p=pages[box.page];
    if(!el){
        el=document.createElement('div');
        el.id=id;
    }
    el.style.left=(box.x-pad)*100/p.width+'%';
    el.style.top=(box.y-pad)*100/p.height+'%';
    el.style.height=((box.height||box.sy)+2*pad)*100/p.height+'%';
    if(id==='focus') el.style.width=((box.width||box.sx)+2*pad)*100/p.width+'%';
    if(el.parentElement!==p.el) p.el.append(el);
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
    page.interaction?.remove();
    page.interaction=null;
}
async function drawPage(page) {
    if(!viewportActive || page.img || !pages.includes(page)) return;
    const svg=await engine.saveSvg(page.index,false,false);
    if(!viewportActive || !pages.includes(page)) return;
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
        if(clip && mode==='select') return;
        $('view').focus({preventScroll:true});
        const b=img.getBoundingClientRect();
        const x=(e.clientX-b.left)*width/b.width, y=(e.clientY-b.top)*height/b.height;
        queue(()=>pages.includes(page)&&point(page.index,x,y,e.shiftKey,e.altKey));
    };
    page.el.prepend(img);
    ScoreInteraction.plottedSpans(svg,page);
    ScoreInteraction.paintPage(page);
    resize();
}
function nearby(margin) {
    const view=$('view').getBoundingClientRect();
    return pages.filter(p=>{
        const box=p.el.getBoundingClientRect();
        return box.bottom>=view.top-margin && box.top<=view.bottom+margin;
    });
}
function setScoreViewportVisible(active) {
    if(viewportActive===active) return;
    viewportActive=active;
    if(active) scheduleVisible();
    else pages.forEach(freePage);
}
function scheduleVisible() {
    if(!viewportActive || scrollScheduled) return;
    scrollScheduled=true;
    requestAnimationFrame(()=>queue(async()=>{
        try {
            if(!viewportActive) return;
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
    staffBands=clip?await engine.staffSystemBands():[];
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
    ScoreInteraction.rebuildGeometry();
    resize();
    $('view').scrollTo(scroll.left,scroll.top);
    for(const p of nearby(0)) await drawPage(p);
    if(!clip) {
        await highlight();
        if(writing && mode!=='select') marker('entry-mark',await engine.getNoteInputCursorRect());
    } else cursor(tick,false);
}
$('view').addEventListener('scroll',scheduleVisible,{passive:true});
function choose(id) {
    const n=written?.events.find(e=>e.id===id);
    $('event').value=n?.id||'';
    const shown=n ? Score.spelling(n.displayedPitch,n.spelling==='flat',n.written) : '';
    $('object').textContent=n?
        shown+(n.pitch!==n.displayedPitch?' / MIDI '+Score.name(n.pitch):'')+' · '+n.duration.toFixed(3)+' beats':
        'Select a performed note';
    $('spelling').value=n?.spelling||'';
    $('reset-duration').disabled=!ScoreInteraction.selected().some(note=>note.writtenDuration>0);
    const binding=$('native-technique-binding');
    if(binding){
        const staff=written?.parts.find(p=>p.id===n?.part);
        const dynamicController=$('native-dynamic-controller');
        dynamicController.querySelector('option[value="1"]').disabled=!staff?.authoredDynamics;
        if(dynamicController.value==='1' && !staff?.authoredDynamics) dynamicController.value='11';
        binding.replaceChildren(new Option('Exact catalog match',''),...(staff?.nativeMappings||[])
            .map(m=>new Option(m.label,m.token)));
        if(n?.techniqueBinding && !Array.from(binding.options).some(o=>o.value===n.techniqueBinding))
            binding.add(new Option('Previous binding — review required',n.techniqueBinding));
        binding.value=n?.techniqueBinding||'';
        binding.disabled=!n || !staff?.nativeMappings?.length ||
            !['pizzicato','arco','con sordino','senza sordino','tremolo'].includes(n.art);
        const follow=$('native-follow-techniques');
        follow.checked=!!n?.followTechniques;
        follow.disabled=!n || !staff?.nativeMappings?.length;
        const followDynamics=$('native-follow-dynamics');
        followDynamics.checked=!!n?.followDynamics;
        followDynamics.disabled=!n || !staff?.nativeDynamics;
        $('technique-state').textContent=n?.performedArt?
            (n.generatedArt?'Score-generated: ':'Manual: ')+n.performedArt:'No assigned playback technique';
    }
    marker('focus',n && segments.find(s=>Math.abs(s.writtenTick-engineTick(n.at))<.6));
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
function setDots(count) {
    dots=count;
    $('dot').setAttribute('aria-pressed',dots===1);
    $('double-dot').setAttribute('aria-pressed',dots===2);
}
function bandFor(measure,y,part=-1) {
    return staffBands.filter(b=>b.page===measure.page && (part<0||b.partIndex===part) &&
        b.y+b.height>=measure.y-20 && b.y<=measure.y+measure.sy+20)
        .sort((a,b)=>Math.abs(y-a.y-a.height/2)-Math.abs(y-b.y-b.height/2))[0];
}
function segmentsFor(measure) {
    const bar=written.bars.find(b=>Math.abs(engineTick(b.first)-measure.writtenTick)<.6);
    return segments.filter(s=>s.page===measure.page && s.writtenTick>=measure.writtenTick-.6 &&
        (!bar||s.writtenTick<engineTick(bar.last)-.6) && s.x>=measure.x && s.x<=measure.x+measure.sx);
}
function beatAt(measure,x) {
    const anchors=segmentsFor(measure);
    const nearby=anchors.reduce((best,s)=>Math.abs(s.x-x)<Math.abs((best?.x??Infinity)-x)?s:best,null);
    if(nearby && Math.abs(nearby.x-x)<30) return Math.round(nearby.writtenTick*Score.divisions/480)/Score.divisions;
    const bar=written.bars.find(b=>Math.abs(engineTick(b.first)-measure.writtenTick)<.6);
    if(!bar) return measure.writtenTick/480;
    const first=anchors[0]?.x??measure.x, last=measure.x+measure.sx;
    const left=anchors.findLast(a=>a.x<=x), right=anchors.find(a=>a.x>=x);
    const a=left?.writtenTick/480 || timeOf(bar.first);
    const b=right ? right.writtenTick/480 : timeOf(bar.last);
    const fraction=Math.max(0,Math.min(1,(x-(left?.x??first))/Math.max(1,(right?.x??last)-(left?.x??first))));
    const quantum=Math.min(.25,Score.durationBeats(Number($('duration').value)));
    return Math.max(timeOf(bar.first),Math.min(timeOf(bar.last)-quantum,Math.round((a+(b-a)*fraction)/quantum)*quantum));
}
function markEntry() {
    if(!clip || mode==='select') {
        $('entry-location').textContent='';
        return marker('entry-mark');
    }
    const part=written.parts.findIndex(p=>p.id===entryPart);
    const bar=written.bars.find(b=>entryBeat>=timeOf(b.first) && entryBeat<timeOf(b.last));
    const measure=bar && measures.find(m=>Math.abs(m.writtenTick-engineTick(bar.first))<.6);
    const band=measure && bandFor(measure,measure.y,part);
    const track=written.parts[part];
    $('entry-location').textContent=track?track.name+' · beat '+(entryBeat+1).toFixed(3):'';
    if(!measure || !band) return marker('entry-mark');
    const anchors=segmentsFor(measure), tick=entryBeat*480;
    const s=anchors.findLast(seg=>seg.writtenTick<=tick+.6);
    const next=anchors.find(seg=>seg.writtenTick>tick+.6);
    const start=s?.x??measure.x;
    const fraction=(tick-(s?.writtenTick??measure.writtenTick))/
        Math.max(1,(next?.writtenTick??engineTick(bar.last))-(s?.writtenTick??measure.writtenTick));
    marker('entry-mark',{page:measure.page,x:start+
        ((next?.x??(measure.x+measure.sx))-start)*Math.max(0,Math.min(1,fraction)),y:band.y,height:band.height});
}
function tool(id) {
    mode=id;
    for(const k of ['select','note','rest']) $(k).classList.toggle('active',k===mode);
    if(id==='select' && writing) queue(endWrittenEntry);
    if(id==='select' && $('midi-step').checked) {
        $('midi-step').checked=false;
        send('midiStep',{enabled:false});
    }
    markEntry();
    statusText(id==='note'?'Click a staff or use A–G. R selects rests.':id==='rest'?
        'Use Enter to advance or click a staff. Linked rests leave existing notes intact.':'Click a note to select it.');
}
function writeStep(notes,addChord=false,fromPrevious=false) {
    if(!clip || !entryPart) return;
    if(pendingStep) return statusText('Wait for the score to refresh.');
    const duration=selectedDuration();
    const start=fromPrevious && lastStep?.part===entryPart ? lastStep.start : entryBeat;
    if(start<0 || start+duration>clip.length+1e-8)
        return statusText('The selected duration extends past the score.');
    if(!notes.length) {
        entryBeat+=duration;
        lastStep=null;
        return markEntry();
    }
    const staff=written.parts.find(p=>p.id===entryPart);
    const transposition=concert?0:staff?.transpose||0;
    const sounding=notes.map(n=>({pitch:n.pitch-(n.sounding?0:transposition),velocity:n.velocity??100,...(n.written?{written:n.written}:{})}));
    if(sounding.some(n=>!Number.isInteger(n.pitch)||n.pitch<0||n.pitch>127))
        return statusText('Pitch is outside the MIDI range.');
    pendingStep={revision:clip.revision,next:addChord?entryBeat:start+duration,last:{part:entryPart,start}};
    send('add',{part:entryPart,start,notes:sounding,duration,
        audition:$('entry-audition').checked && !notes[0].sounding,
        spelling:$('accidental').value==='-1'?'flat':''});
}
function stepByLetter(letter,chord) {
    const step='CDEFGAB'.indexOf(letter.toUpperCase());
    if(clip) {
        const staff=written.parts.find(p=>p.id===entryPart);
        const key=Score.writtenKey(clip.key??0,concert?0:staff?.transpose??0);
        return writeStep([Score.namedPitch(step,Number($('entry-octave').value),$('accidental').value,key)],chord,chord);
    }
    return enterWritten(()=>engine.addPitchByStep(step,chord));
}
async function endWrittenEntry() {
    if(writing) await engine.setNoteEntryMode(false);
    writing=false;
    marker('entry-mark');
}
async function enterWritten(operation,restart=false) {
    if(restart) await endWrittenEntry();
    if(!writing) writing=await engine.setNoteEntryMode(true);
    if(!writing) return statusText('Select a note or rest to start entry.');
    await engine.setInputDurationType(Number($('duration').value));
    if(dots===1) await engine.toggleInputDot();
    await engine.setInputAccidentalType(({key:0,'-1':1,'0':2,'1':3})[$('accidental').value]);
    await changed(await operation());
}
async function linkedNoteAt(page,x,y,m) {
    const hit=await engine.hitTestScoreObject(page,x,y);
    if(hit.kind!=='note') return null;
    const s=segmentsFor(m).sort((a,b)=>Math.abs(a.x-x)-Math.abs(b.x-x))[0];
    if(!s) return;
    const location=hit.location||{};
    const staff=written.parts[location.staffIndex]|| (written.parts.length===1?written.parts[0]:null);
    let candidates=written.events.filter(n=>n.part===staff?.id &&
        n.at<=s.writtenTick*Score.divisions/480+.5 && n.end>s.writtenTick*Score.divisions/480-.2 && n.voice===location.voiceIndex);
    if(candidates.length>1 && hit.geometry) {
        const g=hit.geometry;
        await engine.selectElementAtPoint(page,g.x+g.width/2,g.y+g.height/2);
        if((await engine.selectionMimeType()).includes('symbol')) {
            const xml=new DOMParser().parseFromString(new TextDecoder().decode(await engine.selectionMimeData()),'application/xml');
            const pitches=xml.querySelectorAll('Note > pitch');
            if(pitches.length===1) candidates=candidates.filter(n=>n.displayedPitch===Number(pitches[0].textContent));
        }
    }
    return candidates.length===1?candidates[0]:null;
}
async function point(page,x,y,shift,addChord=false) {
    if(clip) {
        const m=measures.find(m=>m.page===page && x>=m.x && x<=m.x+m.sx && y>=m.y-120 && y<=m.y+m.sy+120);
        if(!m) return statusText('Click within a measure.');
        if(mode!=='select') {
            const band=bandFor(m,y);
            if(!band || y<band.y-band.height || y>band.y+band.height*2)
                return statusText('Click a staff or one of its nearby ledger lines.');
            const part=written.parts[band.partIndex];
            if(!part) return;
            selectStaff(part.id,'');
            entryBeat=beatAt(m,x);
            const offset=concert?0:part.transpose||0;
            const note=Score.staffNote(band,y,Score.clefFor(part),$('accidental').value,Score.writtenKey(clip.key??0,offset));
            return writeStep(mode==='rest'?[]:[note],addChord);
        }
        const hit=await linkedNoteAt(page,x,y,m);
        if(hit) ScoreInteraction.selectNote(hit,{shiftKey:shift});
        return;
    }
    if(mode==='select') {
        if(shift) await engine.selectMeasureAtPoint(page,x,y);
        else await engine.selectElementAtPoint(page,x,y);
        await highlight();
        return statusText('Use ↑ or ↓ to change pitch, or Delete to remove the selection.');
    }
    await engine.selectElementAtPoint(page,x,y);
    await enterWritten(()=>mode==='rest'?engine.enterRest():engine.putNote(page,x,y,!addChord),true);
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
        if(clip) {
            if(op==='delete') return ScoreInteraction.remove();
            if((op==='move'||op==='length') && ScoreInteraction.selected().length>1)
                return statusText('Select one note to change pitch or duration.');
            return send(op,data);
        }
        if(id==='undo'||id==='redo') await endWrittenEntry();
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
$('part').onchange=()=>{selectStaff($('part').value);markEntry();};
$('pitch-view').onchange=()=>queue(async()=>{concert=$('pitch-view').value==='concert';await project(clip);});
$('transpose').onchange=()=>send('transpose',{part:entryPart,value:Number($('transpose').value)});
$('spelling').onchange=()=>{if($('event').value) send('spelling',{value:$('spelling').value});};
$('write-duration').onclick=()=>ScoreInteraction.mark('writtenDuration',selectedDuration());
$('reset-duration').onclick=()=>ScoreInteraction.mark('writtenDuration',0);
$('part-view').onchange=()=>queue(async()=>{filter=$('part-view').value;await project(clip);});
$('next').onclick=()=>queue(async()=>{await engine.selectNextChord();await highlight();});
$('earlier').onclick=()=>ScoreInteraction.move(-.25);
$('later').onclick=()=>ScoreInteraction.move(.25);
$('event').onchange=()=>{
    const event=written.events.find(n=>n.id===$('event').value);
    if(event) ScoreInteraction.selectNote(event);
    else ScoreInteraction.clear();
};
for(const id of ['select','note','rest']) $(id).onclick=()=>{
    if($('view').hasAttribute('aria-busy')) return;
    ScoreInteraction.cancelPlacement();
    ScoreInteraction.setSeek(false);
    tool(id);
    $('view').focus({preventScroll:true});
};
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
    if(clip) ScoreInteraction.refreshSelection();
});
'C♭ G♭ D♭ A♭ E♭ B♭ F C G D A E B F♯ C♯'.split(' ').forEach((k,i)=>{
    $('key').add(new Option(k,i-7));
    $('score-key').add(new Option(k,i-7,i===7,i===7));
});
$('dot').onclick=()=>setDots(dots===1?0:1);
$('double-dot').onclick=()=>setDots(dots===2?0:2);
$('midi-step').onchange=()=>{
    if($('midi-step').checked) tool('note');
    send('midiStep',{enabled:$('midi-step').checked});
    $('view').focus();
};
function scorePartSounds([name,parts]) {
    if(name!==$('score-template').value) return;
    const list=$('score-part-sounds');
    list.replaceChildren();
    parts.forEach(([label, sound],partIndex)=>{
        const row=document.createElement('div');
        row.className='score-sound';
        const details=document.createElement('p');
        const part=document.createElement('strong');
        part.textContent=label;
        details.append(part,document.createTextNode(sound ? ' · '+sound : ' · Studio Synth'));
        const choose=document.createElement('button');
        choose.type='button';choose.textContent='Choose native preset…';
        choose.setAttribute('aria-label','Choose a native preset for '+label);
        choose.onclick=()=>send('chooseScorePreset',{template:name,partIndex});
        const browse=document.createElement('button');
        browse.type='button';browse.textContent='Browse Library…';
        browse.setAttribute('aria-label','Browse the Studio Library for '+label);
        browse.onclick=()=>send('browseScoreLibrary',{template:name,partIndex});
        row.append(details,browse,choose);
        if(sound){
            const reset=document.createElement('button');
            reset.type='button';reset.textContent='Use Studio Synth';
            reset.onclick=()=>send('clearScorePreset',{template:name,partIndex});
            row.append(reset);
        }
        list.append(row);
    });
}
function requestScoreParts() {
    $('score-part-sounds').replaceChildren();
    send('scoreParts',{template:$('score-template').value});
}
$('score-template').onchange=requestScoreParts;
$('new-score').onclick=()=>{
    if(!canReplace()) return;
    requestScoreParts();
    $('score-setup').showModal();
};
$('close-setup').onclick=()=>$('score-setup').close();
$('score-setup-form').onsubmit=e=>{
    e.preventDefault();
    const [numerator,denominator]=$('score-meter').value.split('/').map(Number);
    send('newScore',{name:$('score-title').value,subtitle:$('score-subtitle').value,
        composer:$('score-composer').value,copyright:$('score-rights').value,
        template:$('score-template').value,key:Number($('score-key').value),
        bpm:Number($('score-bpm').value),bars:Number($('score-bars').value),numerator,denominator});
    $('score-setup').close();
};
for(const [button,method,argument] of [['crescendo','addHairpin',0],['diminuendo','addHairpin',1],['pedal','addPedal',0],['grace','addGraceNote',1]])
    $(button).onclick=()=>queue(async()=>{if(engine && !clip) await changed(await engine[method](argument));});
$('copy-score').onclick=()=>queue(async()=>{
    if(!engine || clip) return;
    const type=await engine.selectionMimeType(), data=await engine.selectionMimeData();
    if(!type||!data.length) return statusText('Select a note or range to copy.');
    clipboard={type,data};
    $('paste-score').disabled=false;
    statusText('Copied to the notation clipboard.');
});
$('paste-score').onclick=()=>queue(async()=>{
    if(engine && !clip && clipboard) await changed(await engine.pasteSelection(clipboard.type,clipboard.data));
});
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
        if(clip) return ScoreInteraction.mark(id,value==='clear'?'':value);
        if(value==='clear') return statusText('Select the written mark and press Delete.');
        if(id==='art' && value==='fermata') return changed(await engine.addFermata(0));
        if(id==='art' && !['accent','staccato','tenuto'].includes(value))
            return changed(await engine.addStaffText(value));
        await changed(await fn(value));
    });
};
// N4.2: direct-access musical controls. Keep the existing selectors as the
// single command state and accessible fallback; palette buttons call the same
// validated handlers used by the N3 editor.
function installTraditionalPalette() {
    const nav=document.querySelector('nav');
    const duration=$('duration'), accidental=$('accidental');
    const style=document.createElement('style');
    style.textContent='.symbol-group{display:flex;gap:3px;align-items:center;flex-wrap:wrap}.symbol-group button{min-width:2rem;padding:.25rem .38rem;line-height:1.1}.symbol-group .music-glyph{font-size:1.35rem;font-family:StudioScoreSymbols,"Apple Symbols",sans-serif}.symbol-group button[aria-pressed="true"]{background:var(--accent);color:#191919}.symbol-palettes{margin:.65rem 0}.symbol-palettes summary{color:var(--accent);padding:.35rem 0}.symbol-palettes .symbol-group{margin:.4rem 0}.symbol-palettes button{flex:0 0 auto}.symbol-palettes button:disabled{opacity:.45;cursor:default}';
    document.head.append(style);
    const group=(label,parent,before=null)=>{
        const el=document.createElement('div');
        el.className='symbol-group';el.setAttribute('role','group');el.setAttribute('aria-label',label);
        parent.insertBefore(el,before);
        return el;
    };
    const button=(parent,label,glyph,action,music=false)=>{
        const b=document.createElement('button');
        b.type='button';b.textContent=glyph;b.title=label;b.setAttribute('aria-label',label);
        if(music) b.className='music-glyph';
        b.onclick=()=>{if(!$('view').hasAttribute('aria-busy')) action();};
        parent.append(b);return b;
    };
    const chooseOption=(el,value)=>{
        el.value=value;
        el.dispatchEvent(new Event('change',{bubbles:true}));
    };
    const durations=group('Note and rest duration',nav,duration);
    const durationButtons=[];
    const noteGlyphs=[0xe1d2,0xe1d3,0xe1d5,0xe1d7,0xe1d9,0xe1db,0xe1dd,0xe1df].map(n=>String.fromCodePoint(n));
    const restGlyphs=Array.from({length:8},(_,i)=>String.fromCodePoint(0xe4e3+i));
    for(const [i,opt] of Array.from(duration.options).entries()){
        const b=button(durations,opt.text+' duration',noteGlyphs[i],()=>{
            chooseOption(duration,opt.value);syncDuration();
            $('view').focus({preventScroll:true});
        },true);
        durationButtons.push([b,opt.value,i]);
    }
    function syncDuration(){
        for(const [b,v,i] of durationButtons){
            b.textContent=mode==='rest'?restGlyphs[i]:noteGlyphs[i];
            b.setAttribute('aria-pressed',String(duration.value===v));
            b.setAttribute('aria-label',duration.options[i].text+(mode==='rest'?' rest':' note'));
        }
    }
    duration.addEventListener('change',syncDuration);
    for(const id of ['note','rest','select']) $(id).addEventListener('click',syncDuration);
    const accidentalGroup=group('Entry accidental',nav,accidental);
    const accidentalButtons=[];
    for(const [value,glyph,label] of [['key','Key','Follow key signature'],['-1','\ue260','Flat'],['0','\ue261','Natural'],['1','\ue262','Sharp']]){
        const b=button(accidentalGroup,label,glyph,()=>{chooseOption(accidental,value);syncAccidental();$('view').focus({preventScroll:true});},true);
        accidentalButtons.push([b,value]);
    }
    function syncAccidental(){for(const [b,v] of accidentalButtons)b.setAttribute('aria-pressed',String(accidental.value===v));}
    accidental.addEventListener('change',syncAccidental);
    // The legacy selectors remain in the DOM for existing keyboard paths,
    // automated tests and command handlers. Direct buttons are keyboard accessible.
    duration.hidden=true;accidental.hidden=true;
    const palettes=document.createElement('details');palettes.className='symbol-palettes';palettes.open=true;
    const heading=document.createElement('summary');heading.textContent='Musical symbols';palettes.append(heading);
    const compose=$('compose-panel');
    compose.insertBefore(palettes,compose.querySelector('h3'));
    const markButton=(container,label,glyph,op,value,music=false)=>{
        const element=button(container,label,glyph,()=>chooseOption($(op),value||'clear'),music);
        const independent=element.onclick;
        ScoreInteraction.palette(element,op,value);
        const linked=element.onclick;
        element.onclick=e=>clip?linked(e):independent(e);
        return element;
    };
    const dynamics=group('Dynamics',palettes);
    for(const [v,glyph] of [['pp','\ue52b'],['p','\ue520'],['mp','\ue52c'],['mf','\ue52d'],['f','\ue522'],['ff','\ue52f']])
        markButton(dynamics,'Dynamic '+v,glyph,'dynamic',v,true);
    const articulations=group('Articulations and techniques',palettes);
    for(const [v,glyph,music] of [['staccato','\ue4a2',true],['tenuto','\ue4a4',true],['accent','\ue4a0',true],
        ['fermata','\ue4c0',true],['pizzicato','pizz.'],['arco','arco'],['spiccato','spicc.'],['marcato','marc.'],['tremolo','trem.'],['','Clear']])
        markButton(articulations,v||'Clear written articulation',glyph,'art',v,music);
    const phrasing=group('Independent score phrasing',palettes);
    phrasing.classList.add('free');
    for(const [id,label,glyph] of [['tie','Tie','Tie'],['slur','Slur','Slur'],['triplet','Triplet','3'],['crescendo','Crescendo','<'],['diminuendo','Diminuendo','>'],['pedal','Pedal','Ped.'],['grace','Grace note','Grace']])
        button(phrasing,label,glyph,()=>$(id).click());
    const spans=group('Linked score phrasing',palettes);
    spans.classList.add('linked');
    for(const [kind,path] of [['crescendo','M22 4L2 10L22 16'],['diminuendo','M2 4L22 10L2 16'],
        ['slur','M1 14C5 2 19 2 23 14'],['tie','M2 8Q12 18 22 8']]) {
        const element=button(spans,kind[0].toUpperCase()+kind.slice(1),'',()=>{});
        const svg=document.createElementNS('http://www.w3.org/2000/svg','svg');
        svg.setAttribute('viewBox','0 0 24 20');svg.setAttribute('class','phrase-glyph');svg.setAttribute('aria-hidden','true');
        const stroke=document.createElementNS(svg.namespaceURI,'path');
        stroke.setAttribute('d',path);svg.append(stroke);element.append(svg);
        ScoreInteraction.palette(element,'span',kind);
    }
    const followScore=document.createElement('label');
    followScore.className='linked follow-score';
    followScore.textContent='Follow score dynamics';
    const followDynamics=document.createElement('input');
    followDynamics.type='checkbox';followDynamics.id='native-follow-dynamics';followDynamics.disabled=true;
    followDynamics.onchange=()=>{
        const enabled=followDynamics.checked;
        followDynamics.checked=!enabled;
        send('followDynamics',{enabled});
    };
    followScore.append(followDynamics);palettes.after(followScore);
    const inspector=document.createElement('details');
    inspector.className='linked score-playback-settings';
    const advanced=document.createElement('summary');
    advanced.textContent='Advanced playback';inspector.append(advanced);followScore.after(inspector);
    const interpretation=group('Score dynamics playback',inspector);
    interpretation.classList.add('notation-dynamics');
    const dynamicLabel=document.createElement('label');
    dynamicLabel.textContent='Dynamics output';
    const dynamicController=document.createElement('select');dynamicController.id='native-dynamic-controller';
    dynamicController.add(new Option('CC11 gain','11'));
    const authored=new Option('Authored CC1','1');
    authored.disabled=true;
    dynamicController.add(authored);
    dynamicLabel.append(dynamicController);interpretation.append(dynamicLabel);
    button(interpretation,'Apply written dynamics to selected native sampler region','Apply dynamics',()=>{
        if(!$('event').value) return statusText('Select a note in the target region first.');
        send('applyDynamics',{controller:Number(dynamicController.value)});
    });
    button(interpretation,'Remove only score-generated dynamics','Clear generated',()=>{
        if(!$('event').value) return statusText('Select a note in the target region first.');
        send('clearDynamics');
    });
    const techniqueTools=group('Native sampler technique playback',inspector);
    techniqueTools.classList.add('linked');
    const bindingLabel=document.createElement('label');
    bindingLabel.textContent='Reviewed group';
    const binding=document.createElement('select');binding.id='native-technique-binding';
    binding.setAttribute('aria-label','Authored sampler group for selected written technique');
    binding.disabled=true;
    binding.onchange=()=>send('bindTechnique',{value:binding.value});
    bindingLabel.append(binding);techniqueTools.append(bindingLabel);
    const followLabel=document.createElement('label');
    followLabel.textContent='Follow score technique edits';
    const follow=document.createElement('input');follow.type='checkbox';follow.id='native-follow-techniques';
    follow.disabled=true;
    follow.onchange=()=>{
        const enabled=follow.checked;
        follow.checked=!enabled;
        send('followTechniques',{enabled});
    };
    followLabel.append(follow);techniqueTools.append(followLabel);
    const state=document.createElement('p');state.id='technique-state';techniqueTools.append(state);
    button(techniqueTools,'Apply written sustained techniques in selected native sampler region','Apply techniques',()=>{
        if(!$('event').value) return statusText('Select a note in the target region first.');
        send('applyTechniques');
    });
    button(techniqueTools,'Clear only notation-generated articulation assignments','Clear techniques',()=>{
        if(!$('event').value) return statusText('Select a note in the target region first.');
        send('clearTechniques');
    });
    // Keyboard entry can change tool mode without a button click.
    new MutationObserver(syncDuration).observe($('rest'),{attributes:true,attributeFilter:['class']});
    syncDuration();syncAccidental();
}
ScoreInteraction.install();
installTraditionalPalette();
for(const tab of $('score-workflow').querySelectorAll('button')){
    tab.onclick=()=>{
        for(const button of $('score-workflow').querySelectorAll('button')){
            const active=button===tab;
            button.setAttribute('aria-pressed',String(active));
            $(button.dataset.panel+'-panel').hidden=!active;
        }
        if(tab.dataset.panel==='engrave') queue(refreshSpacing);
    };
}
const spacingFields={'engrave-staff-space':'staffDistance','engrave-system-space':'minSystemDistance'};
async function refreshSpacing() {
    if(!engine || clip || !$('engrave-spacing').offsetWidth) return;
    const settings=await engine.getStyleValues(Object.values(spacingFields));
    for(const [id,key] of Object.entries(spacingFields)) $(id).value=settings[key];
}
$('engrave-spacing').onclick=()=>queue(async()=>{
    if(!engine || clip) return;
    const values={};
    for(const [id,key] of Object.entries(spacingFields)) {
        if(!$(id).reportValidity() || !$(id).value) return;
        values[key]=Number($(id).value);
    }
    await changed(await engine.setStyleValues(values));
    await refreshSpacing();
});
$('engrave-pages').onclick=()=>$('pages').click();
$('engrave-line').onclick=()=>$('line').click();
$('engrave-fit').onclick=()=>queue(async()=>{
    if(!engine) return;
    if(layout!==0) {
        await engine.setLayoutMode(0);
        layout=0;
        $('line').classList.remove('active');
        $('pages').classList.add('active');
        await render();
    }
    const first=nearby(0)[0]||pages[0];
    if(!first) return;
    const unit=Math.max(285,Math.min(1060,$('view').clientWidth-44))/2977.2;
    const padding=2*parseFloat(getComputedStyle($('paper')).paddingTop);
    zoom=Math.min(3,Math.max(.15,($('view').clientHeight-padding)/(first.height*unit)));
    resize();
    $('view').scrollTo(0,first.el.offsetTop-pages[0].el.offsetTop);
});
$('publish-xml').onclick=()=>$('save').click();
$('publish-print').onclick=()=>$('publish').click();


document.addEventListener('keydown',e=>{
    if(e.target.closest('input,select,button,summary,dialog,[contenteditable]') ||
        document.querySelector('dialog[open]')) return;
    if(e.target.closest('#view') && engine && !$('view').hasAttribute('aria-busy')) {
        const key=e.key.toLowerCase();
        if(key==='escape') {
            e.preventDefault();ScoreInteraction.cancelDrag();ScoreInteraction.cancelPlacement();ScoreInteraction.closeMenu();
            ScoreInteraction.setSeek(false);ScoreInteraction.clear();tool('select');return;
        }
        if((e.metaKey||e.ctrlKey) && ['a','c','x','v'].includes(key)) {
            if(clip) {
                e.preventDefault();
                if(key==='a') ScoreInteraction.selectAll();
                if(key==='c'||key==='x') ScoreInteraction.copy(key==='x');
                if(key==='v') ScoreInteraction.paste();
            } else if(key==='c'||key==='v') {
                e.preventDefault();$(key==='c'?'copy-score':'paste-score').click();
            }
            return;
        }
    }
    if(e.target.closest('#view') && !$('view').hasAttribute('aria-busy') && !e.altKey && !e.metaKey && !e.ctrlKey && engine) {
        const key=e.key.toLowerCase();
        if(key==='n'||key==='r') {
            e.preventDefault();
            tool(key==='n'?'note':'rest');
            return;
        }
        if(mode==='note' && /^[a-g]$/.test(key)) {
            e.preventDefault();
            if(!e.repeat) queue(()=>stepByLetter(key,e.shiftKey));
            return;
        }
        if(mode==='rest' && e.key==='Enter') {
            e.preventDefault();
            if(!e.repeat) queue(()=>clip?writeStep([]):enterWritten(()=>engine.enterRest()));
            return;
        }
    }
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
        writing=false;
        lastStep=pendingStep=null;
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
    listen('scoreParts',scorePartSounds);
    listen('beat',value=>{tick=value;if(clip) cursor(value);});
    listen('selection',id=>queue(()=>{
        if(!clip) return;
        ScoreInteraction.nativeSelection(id);
    }));
    listen('midiState',enabled=>{$('midi-step').checked=enabled;});
    listen('midiChord',notes=>queue(()=>{if(clip && mode==='note' && $('midi-step').checked) writeStep(notes.map(n=>({...n,sounding:true})));}));
    listen('notice',msg=>{pendingStep=null;if(msg==='MusicXML saved.'||msg.startsWith('Written score stored.')) dirty=false;statusText(msg);});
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
    listen('stale',msg=>{pendingStep=null;marker('cursor');statusText(msg);});
    listen('openXml',xml=>queue(()=>loadScore(xml)));
    listen('unavailable',msg=>queue(async()=>{if(!engine || clip) await loadScore(Score.study());statusText(msg);}));
    send('ready');
} else queue(()=>loadScore(Score.study()));
