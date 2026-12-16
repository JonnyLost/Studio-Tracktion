// SPDX-License-Identifier: GPL-3.0-or-later
'use strict';

const ScoreInteraction = (() => {
    const namespace='http://www.w3.org/2000/svg';
    const spanKinds=['crescendo','diminuendo','slur','tie'];
    const empty=()=>({ids:new Set(),anchor:null,range:null,span:null});
    let selection=empty(), placement=null, drag=null, scope=null, seek=false, hostEcho=null;
    let notes=new Map(), pagesByNote=new Map(), spans=[], spansById=new Map(), bands=[], clipboard=null;
    let frame=0, generation=0, lasso, menu, pendingSpan;
    const view=()=>$('view');
    const live=()=>clip && mode==='select' && !view().hasAttribute('aria-busy');
    const data=()=>written?.events.filter(n=>selection.ids.has(n.id))||[];
    const partIndex=id=>written.parts.findIndex(p=>p.id===id);
    const center=box=>({x:box.x+box.width/2,y:box.y+box.height/2});
    const projectPoint=(page,x,y)=>{
        const b=page.el.getBoundingClientRect();
        return {x:b.left+x*b.width/page.width,y:b.top+y*b.height/page.height};
    };
    const scorePoint=(x,y)=>{
        const hit=document.elementFromPoint(x,y)?.closest('.sheet');
        const p=pages.find(p=>p.el===hit && p.img);
        if(!p) return null;
        const b=p.el.getBoundingClientRect();
        return {page:p.index,x:(x-b.left)*p.width/b.width,y:(y-b.top)*p.height/b.height};
    };
    function measureAt(p) {
        return p && measures.find(m=>m.page===p.page && p.x>=m.x && p.x<=m.x+m.sx &&
            p.y>=m.y-70 && p.y<=m.y+m.sy+100);
    }
    function resetForPacket(packet) {
        if(scope!==packet.scope && scope!==null) {
            selection=empty();
            placement=null;
            hostEcho=null;pendingSpan=null;
        }
        scope=packet.scope;
        const identifiers=new Map(), active=new Set();
        const oldParts=new Map((clip?.parts||[]).flatMap(p=>p.notes.map(n=>[n.id,p.id])));
        for(const p of packet.parts||[{notes:packet.notes||[]}]) for(const n of p.notes) {
            active.add(n.id);
            const key=p.id+'|'+n.id.slice(n.id.indexOf('/')+1);
            identifiers.set(key,identifiers.has(key)?null:n.id);
        }
        const resolve=id=>active.has(id)?id:identifiers.get(oldParts.get(id)+'|'+id.slice(id.indexOf('/')+1));
        selection.ids=new Set([...selection.ids].map(resolve).filter(Boolean));
        if(selection.anchor?.id) {
            const next=resolve(selection.anchor.id);
            selection.anchor=next?{...selection.anchor,id:next}:null;
        }
        if(drag && drag.revision!==packet.revision) cancelDrag();
        if(placement && placement.revision!==packet.revision) cancelPlacement();
    }

    function rebuildGeometry() {
        ++generation;
        notes=new Map();pagesByNote=new Map();spans=[];spansById=new Map();bands=[];
        if(!clip) return;
        const byTick=new Map(segments.map(s=>[Math.round(s.writtenTick*Score.divisions/480),s]));
        const byPart=new Map();
        for(const band of staffBands) {
            const system=measures.filter(m=>m.page===band.page && band.y>=m.y-25 && band.y<=m.y+m.sy+25);
            if(!system.length) continue;
            const first=system[0],last=system.at(-1);
            const bar=written.bars.find(b=>Math.abs(engineTick(b.first)-last.writtenTick)<.6);
            const geometry={...band,left:first.x,right:last.x+last.sx,first:first.writtenTick,last:bar?engineTick(bar.last):Infinity};
            const entries=byPart.get(band.partIndex)||[];
            entries.push(geometry);byPart.set(band.partIndex,entries);bands.push(geometry);
        }
        const partInfo=new Map(written.parts.map((part,index)=>[part.id,{index,clef:Score.clefFor(concert?{...part,transpose:0}:part),
            fifths:Score.writtenKey(clip.key??0,concert?0:part.transpose||0)}]));
        for(const n of written.events) {
            const s=byTick.get(n.at),part=partInfo.get(n.part);
            if(!s || !part) continue;
            const band=byPart.get(part.index)?.find(b=>b.page===s.page && b.first<=s.writtenTick && s.writtenTick<b.last);
            if(!band) continue;
            const degree=Score.staffDegree(n.displayedPitch,n.spelling==='flat'||(!n.spelling&&part.fifths<0),n.written);
            const top={G:38,C:32,F:26}[part.clef];
            const space=band.height/4;
            const box={...n,page:s.page,band,x:s.x,y:band.y+(top-degree)*space/2-space*.32,
                width:space*1.28,height:space*.64};
            notes.set(n.id,box);
            const list=pagesByNote.get(s.page)||[];
            list.push(box);pagesByNote.set(s.page,list);
        }
        for(const span of written.spans) {
            const first=notes.get(span.first),last=notes.get(span.last);
            if(!first||!last) continue;
            const pieces=spanPieces(span.kind,first,last);
            spans.push({...span,pieces});spansById.set(span.id,spans.at(-1));
        }
    }
    function spanPieces(kind,first,last) {
        const hairpin=kind==='crescendo'||kind==='diminuendo';
        return bands.filter(b=>b.partIndex===first.band.partIndex && b.first<=engineTick(last.at) &&
            b.last>engineTick(first.at))
            .map(b=>{
                const from=b===first.band,to=b===last.band;
                const offset=hairpin?b.height*1.7:-b.height*.32;
                return {page:b.page,from,to, x1:from?first.x:b.left+20,x2:to?last.x:b.right-12,
                    y1:hairpin?b.y+offset:from?Math.min(b.y,first.y)+offset:b.y+offset,
                    y2:hairpin?b.y+offset:to?Math.min(b.y,last.y)+offset:b.y+offset,
                    opening:b.height*(hairpin?.13:.21)};
            }).filter(g=>g.x2>g.x1);
    }
    // Read plotted spanner segments once per visible SVG. The engraving itself remains an image.
    function plottedSpans(svg,page) {
        page.plotted=[];
        if(!clip || !spans.some(s=>s.pieces.some(p=>p.page===page.index))) return;
        const doc=new DOMParser().parseFromString(svg,'image/svg+xml');
        const values=s=>(s?.match(/-?(?:\d+\.?\d*|\.\d+)(?:e[-+]?\d+)?/gi)||[]).map(Number);
        for(const el of doc.querySelectorAll('.HairpinSegment,.SlurSegment,.TieSegment')) {
            const matrix=values(el.parentElement?.getAttribute('transform'));
            if(matrix.length!==6) continue;
            const hairpin=el.classList.contains('HairpinSegment');
            const points=values(el.getAttribute(hairpin?'points':'d'));
            const [a,b,c,d,e,f]=matrix;
            const point=i=>({x:a*points[i]+c*points[i+1]+e,y:b*points[i]+d*points[i+1]+f});
            if(points.length<(hairpin?4:8)) continue;
            const p1=point(0),p2=point(2),p3=point(4),p4=point(6);
            const edge=hairpin?(points.length>=6?p3:p2):p4;
            const ends=hairpin && points.length>=6?[p1,p2,p3].sort((u,v)=>u.x-v.x):[p1,edge];
            const first=ends[0],last=ends.at(-1);
            page.plotted.push({type:hairpin?'hairpin':el.classList.contains('TieSegment')?'tie':'slur',
                x1:first.x,x2:last.x,y1:first.y,y2:last.y,
                opening:hairpin?Math.abs(edge.y-p1.y)/2:Math.abs(p2.y-first.y),
                path:hairpin?'M'+[p1,p2,...(points.length>=6?[p3]:[])].map(p=>p.x+','+p.y).join('L'):
                    'M'+p1.x+','+p1.y+'C'+[p2,p3,p4].map(p=>p.x+','+p.y).join(' '),
                centerY:(p1.y+edge.y)/2});
        }
    }
    function pathFor(kind,g) {
        const {x1,x2,y1,y2,opening}=g;
        if(kind==='crescendo') return `M${x2},${y2-opening}L${x1},${y1}L${x2},${y2+opening}`;
        if(kind==='diminuendo') return `M${x1},${y1-opening}L${x2},${y2}L${x1},${y1+opening}`;
        const inset=(x2-x1)*.24;
        return `M${x1},${y1}C${x1+inset},${y1-opening} ${x2-inset},${y2-opening} ${x2},${y2}`;
    }
    function graphic(tag,attributes,parent) {
        const el=document.createElementNS(namespace,tag);
        for(const [key,value] of Object.entries(attributes)) el.setAttribute(key,value);
        parent.append(el);
        return el;
    }
    function paintPage(page) {
        page.interaction?.remove();
        if(!clip || !page.img) return;
        const layer=page.interaction=graphic('svg',{class:'score-overlay',viewBox:`0 0 ${page.width} ${page.height}`,'aria-hidden':'true'},page.el);
        const range=selection.range;
        if(range) {
            for(const b of bands) {
                if(b.page!==page.index || b.partIndex<range.low || b.partIndex>range.high ||
                    b.last<=engineTick(range.first)||b.first>=engineTick(range.last)) continue;
                const first=segments.find(s=>s.page===b.page && s.writtenTick>=engineTick(range.first) && s.writtenTick>=b.first && s.writtenTick<b.last);
                const last=segments.find(s=>s.page===b.page && s.writtenTick>=engineTick(range.last) && s.writtenTick<b.last);
                const left=range.first<=b.first*Score.divisions/480?b.left:first?.x??b.left;
                const right=last?.x??b.right;
                if(right>left) graphic('rect',{class:'score-range',x:left,y:b.y-15,width:right-left,height:b.height+30,rx:5},layer);
            }
        }
        for(const n of pagesByNote.get(page.index)||[]) {
            if(!selection.ids.has(n.id)) continue;
            graphic('rect',{class:'score-note-selection',x:n.x-4,y:n.y-4,width:n.width+8,height:n.height+8,rx:5,'data-note':n.id},layer);
        }
        for(const span of spans) for(const g of span.pieces) {
            if(g.page!==page.index) continue;
            const shape=spanKinds.indexOf(span.kind)<2?'hairpin':span.kind;
            const candidates=(page.plotted||[]).filter(p=>p.type===shape && p.x1<g.x2+35 && p.x2>g.x1-35);
            const distance=p=>Math.abs(p.x1-g.x1)+Math.abs(p.x2-g.x2)+2*Math.abs(p.centerY-(g.y1+g.y2)/2);
            const actual=candidates.sort((a,b)=>distance(a)-distance(b))[0];
            const found=actual && distance(actual)<300?actual:null;
            const path=found?.path||pathFor(span.kind,g);
            graphic('path',{d:path,class:'score-span-target','data-span':span.id},layer);
            if(selection.span!==span.id) continue;
            graphic('path',{d:path,class:'score-span-selected'},layer);
            for(const [side,visible,x,y] of [['start',g.from,found?.x1??g.x1,g.y1],['end',g.to,found?.x2??g.x2,g.y2]]) {
                if(!visible) continue;
                const cy=found && Math.abs(found.centerY-y)<130?found.centerY:y;
                graphic('circle',{class:'score-span-handle',cx:x,cy,r:13,'data-span':span.id,'data-handle':side},layer);
            }
        }
        paintPreview(page);
    }
    function paintPreview(page) {
        const layer=page.interaction;
        if(!layer) return;
        layer.querySelector('.score-drag-layer')?.remove();
        if(!drag?.preview) return;
        const group=graphic('g',{class:'score-drag-layer'},layer);
        for(const g of drag.preview.pieces) {
            if(g.page===page.index) graphic('path',{d:pathFor(drag.preview.kind,g),class:'score-span-preview'},group);
        }
    }
    function paint() { for(const p of pages) if(p.img) paintPage(p); }
    function present(primary) {
        const current=data();
        const n=current.find(n=>n.id===primary)||current.at(-1);
        if(n) selectStaff(n.part,n.id);
        else choose('');
        marker('focus');
        if(current.length>1 || selection.range)
            $('object').textContent=selection.range?`Passage · ${current.length} notes`:`${current.length} notes selected`;
        const span=spansById.get(selection.span);
        if(span) $('object').textContent=span.kind[0].toUpperCase()+span.kind.slice(1)+' · drag a handle';
        paint();
    }
    function nativeSelection(id) {
        if(id===hostEcho) {hostEcho=null;return;}
        if(id && selection.ids.has(id)) return;
        if(id) {
            selection=empty();
            const n=written.events.find(n=>n.id===id);
            if(n){selection.ids.add(id);selection.anchor=n;}
        } else if(selection.ids.size<=1 && !selection.range && !selection.span) selection=empty();
        present(id);
    }
    function refreshSelection(id) {
        if(selection.anchor?.id)
            selection.anchor=written.events.find(n=>n.id===selection.anchor.id)||selection.anchor;
        if(pendingSpan) {
            const match=spans.find(s=>s.kind===pendingSpan.kind && s.first===pendingSpan.first && s.last===pendingSpan.last);
            if(match) {selection={...empty(),span:match.id};pendingSpan=null;}
            else if(pendingSpan.revision!==clip?.revision) pendingSpan=null;
        }
        if(id && mode!=='select' && !selection.ids.has(id)) return nativeSelection(id);
        if(selection.span && !spansById.has(selection.span)) selection.span=null;
        if(selection.ids.size<=1 && !selection.range && !selection.span && id && !selection.ids.has(id)) return nativeSelection(id);
        present();
    }
    function selectNote(note,mod={}) {
        if(!note) return;
        const {shiftKey,metaKey,altKey}=mod;
        const previous=selection.anchor;
        if(shiftKey && previous) setRange(previous,note);
        else {
            if(!metaKey) selection=empty();
            selection.span=null;selection.range=null;selection.anchor=note;
            const members=altKey?written.events.filter(n=>n.part===note.part && n.at===note.at && n.voice===note.voice):[note];
            for(const n of members) {
                if(metaKey && selection.ids.has(n.id)) selection.ids.delete(n.id);
                else selection.ids.add(n.id);
            }
        }
        present(note.id);
        if(selection.ids.size===1 && !selection.range) {
            hostEcho=[...selection.ids][0];
            send('select',{id:hostEcho});
        }
    }
    function setRange(a,b) {
        const first=Math.min(a.at,b.at),last=Math.max(a.last??a.at+1,b.last??b.at+1);
        const low=Math.min(partIndex(a.part),partIndex(b.part)),high=Math.max(partIndex(a.part),partIndex(b.part));
        selection={ids:new Set(written.events.filter(n=>n.at>=first && n.at<last &&
            partIndex(n.part)>=low && partIndex(n.part)<=high).map(n=>n.id)),anchor:a,
            range:{first,last,low,high},span:null};
    }
    function clear() {
        if(!clip) return queue(async()=>{if(engine) {await engine.clearSelection();await highlight();}});
        selection=empty();present();
    }
    function selectAll() {
        if(!clip) return;
        selection={...empty(),ids:new Set(written.events.map(n=>n.id))};
        present();
    }
    function detach() {
        cancelDrag();cancelPlacement();setSeek(false);
        selection=empty();scope=null;hostEcho=null;pendingSpan=null;
    }
    function click(point,mod) {
        const m=measureAt(point);
        if(!m) {if(!placement) clear();return;}
        if(seek || mod.altKey&&mod.shiftKey) {
            setSeek(false);return send('seek',{start:m.writtenTick/480});
        }
        const revision=clip.revision, layoutVersion=generation, pending=placement;
        return queue(async()=>{
            if(clip?.revision!==revision || generation!==layoutVersion) return;
            const hit=await linkedNoteAt(point.page,point.x,point.y,m);
            if(clip?.revision!==revision || generation!==layoutVersion) return;
            if(pending) return applyPlacement(hit||nearestAnchor(point),pending);
            if(hit) return selectNote(hit,mod);
            const band=bandFor(m,point.y);
            const bar=written.bars.find(b=>Math.abs(engineTick(b.first)-m.writtenTick)<.6);
            if(!band || !bar) return clear();
            const part=written.parts[band.partIndex];
            if(!part || point.y<band.y-band.height*.4 || point.y>band.y+band.height*1.4) return clear();
            const to={part:part.id,at:bar.first,last:bar.last};
            setRange(mod.shiftKey&&selection.anchor?selection.anchor:to,to);
            selectStaff(part.id,'');present();
        });
    }
    function nearestAnchor(p,part) {
        const m=measureAt(p);
        if(!m) return null;
        const staff=part||written.parts[bandFor(m,p.y)?.partIndex]?.id;
        const candidates=(pagesByNote.get(p.page)||[]).filter(n=>n.part===staff&&n.band.first<=m.writtenTick&&n.band.last>m.writtenTick);
        const cost=n=>Math.abs(n.x-p.x)+Math.abs(center(n).y-p.y)*.12;
        return candidates.sort((a,b)=>cost(a)-cost(b))[0];
    }
    const label=kind=>kind[0].toUpperCase()+kind.slice(1);
    const region=n=>n.id.includes('/')?n.id.slice(0,n.id.indexOf('/')):n.part;
    function validSpan(kind,a,b) {
        return a && b && a.part===b.part && a.at<b.at &&
            (kind!=='slur'||a.voice===b.voice) &&
            (kind!=='tie'||(a.voice===b.voice&&a.pitch===b.pitch&&a.end===b.at));
    }
    function defaultEnd(kind,first) {
        const possible=written.events.filter(n=>validSpan(kind,first,n)).sort((a,b)=>a.at-b.at);
        if(kind==='tie') return possible[0];
        return possible.find(n=>n.at>=first.at+Score.divisions)||possible[0];
    }
    function placeSpan(kind,first,last,previous) {
        if(!validSpan(kind,first,last))
            return statusText(kind==='tie'?'A tie needs adjacent notes with the same pitch and voice.':'Choose a later note on the same staff.');
        pendingSpan={kind,first:first.id,last:last.id,revision:clip.revision};
        send('span',{kind,id:first.id,end:last.id,...(previous?{previous:previous.first}:{})});
    }
    function applyMark(op,value,targets=data()) {
        if(!targets.length) return;
        const ordered=targets.slice().sort((a,b)=>a.at-b.at);
        if(op==='dynamic') {
            const firstByRegion=new Map();
            for(const n of ordered) if(!firstByRegion.has(region(n))) firstByRegion.set(region(n),n);
            targets=[...firstByRegion.values()];
        }
        if(targets.length===1) send(op,{id:targets[0].id,value});
        else send('batch',{action:op,ids:targets.map(n=>n.id),value});
    }
    function arm(op,value,button) {
        const targets=data();
        if(op==='span' && targets.length) {
            const sorted=targets.slice().sort((a,b)=>a.at-b.at);
            const first=sorted[0], last=value==='tie'||sorted.length===1?defaultEnd(value,first):sorted.at(-1);
            if(sorted.some(n=>n.part!==first.part)) return statusText('Choose a passage on one staff for this marking.');
            return placeSpan(value,first,last);
        }
        if(op!=='span' && targets.length) return applyMark(op,value,targets);
        if(!value) return statusText('Select notes to clear their written articulation.');
        if(placement?.button===button) return cancelPlacement();
        setPlacement(op,value,button);
    }
    function setPlacement(op,value,button) {
        cancelPlacement();setSeek(false);tool('select');
        placement={op,value,button,revision:clip.revision};
        button?.setAttribute('aria-pressed','true');
        view().classList.add('placing-mark');
        statusText('Click a note to place '+label(value)+'. Escape cancels.');
    }
    function cancelPlacement() {
        placement?.button?.setAttribute('aria-pressed','false');
        placement=null;
        view().classList.remove('placing-mark');
    }
    function applyPlacement(note,pending) {
        if(pending.revision!==clip.revision) return;
        if(!note) return statusText('Choose a note on the intended staff.');
        const {op,value}=pending;
        cancelPlacement();
        selectNote(note,{metaKey:false});
        if(op==='span') return placeSpan(value,note,defaultEnd(value,note));
        applyMark(op,value,[note]);
    }
    function setSeek(active) {
        seek=active;
        $('seek-score').setAttribute('aria-pressed',String(active));
        view().classList.toggle('seeking-score',active);
        if(active) statusText('Click a measure to move the Studio playhead.');
    }
    function spanPreview(point) {
        const span=drag.span,first=notes.get(span.first),last=notes.get(span.last);
        const next=nearestAnchor(point,span.part);
        if(!first || !last || !next) return null;
        let a=first,b=last;
        if(drag.side==='start') a=next;
        else if(drag.side==='end') b=next;
        else {
            const displacement=next.at-drag.pivot.at;
            const candidates=written.events.filter(n=>n.part===span.part);
            a=candidates.find(n=>n.at===first.at+displacement && n.voice===first.voice && n.pitch===first.pitch)
                ||candidates.find(n=>n.at===first.at+displacement && n.voice===first.voice);
            b=candidates.find(n=>n.at===last.at+displacement && n.voice===last.voice && (span.kind!=='tie'||n.pitch===a?.pitch));
        }
        if(!validSpan(span.kind,a,b)) return null;
        a=notes.get(a.id);b=notes.get(b.id);
        return a&&b?{kind:span.kind,a,b,pieces:spanPieces(span.kind,a,b)}:null;
    }
    function updateDrag() {
        frame=0;
        if(!drag?.moved) return;
        if(drag.span) {
            drag.preview=spanPreview(scorePoint(drag.x,drag.y));
            for(const page of pages) if(page.img) paintPreview(page);
            return;
        }
        const x=drag.x,y=drag.y;
        const box=drag.page.el.getBoundingClientRect();
        const x0=box.left+drag.origin.x*box.width/drag.page.width;
        const y0=box.top+drag.origin.y*box.height/drag.page.height;
        const left=Math.min(x,x0),top=Math.min(y,y0),right=Math.max(x,x0),bottom=Math.max(y,y0);
        Object.assign(lasso.style,{display:'block',left:left+'px',top:top+'px',width:right-left+'px',height:bottom-top+'px'});
        const current=new Set(drag.base);
        for(const page of pages) {
            const b=page.el.getBoundingClientRect();
            if(b.right<left||b.left>right||b.bottom<top||b.top>bottom) continue;
            for(const n of pagesByNote.get(page.index)||[]) {
                const c=center(n), at=projectPoint(page,c.x,c.y);
                if(at.x>=left && at.x<=right && at.y>=top && at.y<=bottom) current.add(n.id);
            }
        }
        if(current.size!==selection.ids.size || [...current].some(id=>!selection.ids.has(id))) {
            selection={...empty(),ids:current,anchor:notes.get([...current][0])};
            $('object').textContent=`${current.size} notes selected`;
            paint();
        }
    }
    function cancelDrag() {
        if(!drag) return;
        if(view().hasPointerCapture(drag.pointer)) view().releasePointerCapture(drag.pointer);
        drag=null;
        lasso.style.display='none';
        paint();
    }
    function pointerDown(e) {
        if(!menu.hidden && !menu.contains(e.target)) closeMenu();
        if(!live() || e.button!==0) return;
        if(menu.contains(e.target)) return;
        const p=scorePoint(e.clientX,e.clientY);
        if(!p) return;
        e.preventDefault();
        view().focus({preventScroll:true});
        const span=spansById.get(e.target.dataset.span);
        if(span && !placement && !seek) {
            selection={...empty(),span:span.id};
            present();
        }
        drag={page:pages[p.page],origin:p,startX:e.clientX,startY:e.clientY,x:e.clientX,y:e.clientY,
            revision:clip.revision,generation,pointer:e.pointerId,base:e.metaKey?selection.ids:new Set(),
            ...(span&&!placement&&!seek?{span,side:e.target.dataset.handle,pivot:nearestAnchor(p,span.part)||notes.get(span.first)}:{})};
        if(e.isTrusted) view().setPointerCapture(e.pointerId);
    }
    function pointerMove(e) {
        if(!drag || e.pointerId!==drag.pointer || seek || placement) return;
        drag.x=e.clientX;drag.y=e.clientY;
        drag.moved ||= Math.hypot(e.clientX-drag.startX,e.clientY-drag.startY)>4;
        if(drag.moved && !frame) frame=requestAnimationFrame(updateDrag);
    }
    function pointerUp(e) {
        if(!drag || e.pointerId!==drag.pointer) return;
        const ended=drag;
        if(ended.revision!==clip?.revision || ended.generation!==generation) return cancelDrag();
        if(ended.moved) {
            ended.x=e.clientX;ended.y=e.clientY;
            if(frame) cancelAnimationFrame(frame);
            updateDrag();
        }
        cancelDrag();
        if(ended.span && ended.preview) {
            const {a,b,kind}=ended.preview;
            if(a.id!==ended.span.first || b.id!==ended.span.last) placeSpan(kind,a,b,ended.span);
        } else if(!ended.span && !ended.moved) click(ended.origin,e);
        else if(!ended.span) present();
    }
    function remove() {
        const span=spansById.get(selection.span);
        if(span) return send('clearSpan',{id:span.first,kind:span.kind});
        const ids=data().map(n=>n.id);
        if(ids.length===1) send('delete',{id:ids[0]});
        else if(ids.length) send('batch',{action:'delete',ids});
    }
    function copy(cut=false) {
        const targets=data();
        if(!targets.length) return statusText('Select notes or a passage to copy.');
        const top=selection.range?.low??Math.min(...targets.map(n=>partIndex(n.part)));
        const start=Math.min(selection.range?timeOf(selection.range.first):Infinity,...targets.map(n=>n.start));
        clipboard=targets.map(n=>({id:n.id,staffOffset:partIndex(n.part)-top,start:n.start-start,duration:n.duration,
            pitch:n.pitch,velocity:n.velocity,written:n.written,spelling:n.spelling,entry:n.entry,
            writtenDuration:n.writtenDuration,art:n.art,dynamic:n.dynamic,hairpin:n.hairpin,hairpinEnd:n.hairpinEnd,
            slurEnd:n.slurEnd,tieEnd:n.tieEnd}));
        if(cut) remove();
        else statusText(`Copied ${targets.length} notes to the score clipboard.`);
    }
    function paste() {
        if(!clipboard) return statusText('Copy notes in the score first.');
        const current=data().at(0);
        const at=mode!=='select'?entryBeat:selection.range?timeOf(selection.range.first):current?.start;
        if(at===undefined) return statusText('Select the destination note or measure, or place the entry cursor.');
        const top=mode!=='select'?partIndex(entryPart):selection.range?.low??partIndex(current?.part||entryPart);
        const part=written.parts[top]?.id;
        const notes=clipboard.map(({staffOffset,...note})=>({...note,part:written.parts[top+staffOffset]?.id}));
        if(!part || notes.some(n=>!n.part)) return statusText('Choose a destination with enough visible staves below it.');
        send('pasteNotes',{part,start:at,notes});
    }
    function move(delta) {
        const ids=data().map(n=>n.id);
        if(ids.length===1) send('move',{id:ids[0],steps:0,delta});
        else if(ids.length) send('batch',{action:'move',ids,delta});
    }
    function closeMenu() { if(menu) menu.hidden=true; }
    async function context(e) {
        if(!live()) return;
        const point=scorePoint(e.clientX,e.clientY), m=measureAt(point);
        if(!m) return;
        const revision=clip.revision, x=e.clientX, y=e.clientY;
        e.preventDefault();
        const span=spansById.get(e.target.dataset.span);
        if(span) {selection={...empty(),span:span.id};present();}
        else if(!selection.ids.size && !selection.range) await click(point,{});
        if(clip?.revision!==revision) return;
        const item=(name,action)=>{
            const b=document.createElement('button');b.textContent=name;
            b.onclick=()=>{closeMenu();view().focus({preventScroll:true});action();};
            menu.append(b);
        };
        menu.replaceChildren();
        if(selection.ids.size) {
            item('Copy notes',()=>copy());item('Cut notes',()=>copy(true));
            item('Delete notes',remove);
        }
        if(selection.span) item('Delete marking',remove);
        if(clipboard) item('Paste notes',paste);
        item('Seek to measure',()=>send('seek',{start:m.writtenTick/480}));
        menu.hidden=false;
        const panel=view().getBoundingClientRect();
        menu.style.left=Math.min(x,panel.right-menu.offsetWidth)+'px';
        menu.style.top=Math.min(y,panel.bottom-menu.offsetHeight)+'px';
        menu.firstElementChild.focus({preventScroll:true});
    }
    function install() {
        menu=document.createElement('div');menu.id='score-context';menu.hidden=true;
        menu.setAttribute('role','group');menu.setAttribute('aria-label','Score selection commands');
        view().append(menu);
        menu.onkeydown=e=>{if(e.key==='Escape'){e.preventDefault();closeMenu();view().focus({preventScroll:true});}};
        view().addEventListener('contextmenu',context);
        lasso=document.createElement('div');lasso.id='score-lasso';lasso.setAttribute('aria-hidden','true');
        view().append(lasso);
        for(const [type,fn] of [['pointerdown',pointerDown],['pointermove',pointerMove],['pointerup',pointerUp],
            ['pointercancel',cancelDrag],['scroll',()=>{if(drag?.moved && !frame) frame=requestAnimationFrame(updateDrag);}]])
            view().addEventListener(type,fn);
        $('seek-score').onclick=()=>{cancelPlacement();tool('select');setSeek(!seek);view().focus({preventScroll:true});};
        view().addEventListener('dragover',e=>{if(live()&&placement) {e.preventDefault();e.dataTransfer.dropEffect='copy';}});
        view().addEventListener('drop',e=>{
            if(!live()||!placement) return;
            e.preventDefault();e.dataTransfer.dropEffect='copy';click(scorePoint(e.clientX,e.clientY),e);
        });
    }
    function palette(button,op,value) {
        button.onclick=()=>{if(live()||clip&&!view().hasAttribute('aria-busy')) {arm(op,value,button);view().focus({preventScroll:true});}};
        if(value==='') return;
        button.draggable=true;
        button.ondragstart=e=>{
            if(!clip) return e.preventDefault();
            setPlacement(op,value,button);
            e.dataTransfer.setData('text/plain',value);
            e.dataTransfer.effectAllowed='copy';
        };
        button.ondragend=e=>{if(e.dataTransfer.dropEffect==='none') cancelPlacement();};
    }
    return {install,detach,rebuildGeometry,plottedSpans,resetForPacket,refreshSelection,nativeSelection,
        paintPage,selectNote,selectAll,clear,cancelDrag,cancelPlacement,setSeek,remove,copy,paste,palette,move,closeMenu,
        noteBox:id=>notes.get(id),selected:data,mark:(op,value)=>applyMark(op,value),get selection(){return selection;}};
})();
