// SPDX-License-Identifier: GPL-3.0-or-later
// Studio's projection is disposable. Never copy its grid or ties back to MIDI.
const Score = (() => {
    const escape = text => text.replaceAll('&','&amp;').replaceAll('<','&lt;').replaceAll('>','&gt;');
    const names = 'C C# D D# E F F# G G# A A# B'.split(' ');
    const flats = 'C Db D Eb E F Gb G Ab A Bb B'.split(' ');
    const name = (pitch,flat=false) => (flat?flats:names)[pitch % 12] + (Math.floor(pitch / 12) - 1);
    // A quarter note has 128 units. This represents double-dotted 128ths exactly.
    const divisions=128;
    const types=['whole','half','quarter','eighth','16th','32nd','64th','128th'];
    const durationBeats=(type,dots=0)=>2**(4-type)*(dots===2?1.75:dots===1?1.5:1);
    const durations=[...types,'256th','512th'].flatMap((type,i)=>[0,1,2].map(dots=>({
        units:durationBeats(i+2,dots)*divisions,type,dots
    }))).filter(d=>Number.isInteger(d.units)).sort((a,b)=>b.units-a.units);
    const letters='CDEFGAB';
    const natural=[0,2,4,5,7,9,11];
    function writtenKey(fifths,transpose=0) {
        let result=+fifths+({2:2,7:1,9:3}[transpose]||0);
        if(result>7) result-=12;
        if(result< -7) result+=12;
        return result;
    }
    function namedPitch(step,octave,accidental,fifths=0) {
        if(accidental==='key') {
            const letter=letters[step];
            accidental=fifths>0 && 'FCGDAEB'.slice(0,fifths).includes(letter)?1:
                fifths<0 && 'BEADGCF'.slice(0,-fifths).includes(letter)?-1:0;
        }
        const alter=Number(accidental);
        return {pitch:(octave+1)*12+natural[step]+alter,
            written:letters[step]+({[-1]:'b',0:'',1:'#'})[alter]+octave};
    }
    function clefFor(part) {
        if(['G','C','F'].includes(part.clef)) return part.clef;
        return part.notes.length && part.notes.reduce((sum,n)=>sum+n.pitch,0)/part.notes.length<57?'F':'G';
    }
    function staffNote(band,y,clef,accidental,fifths) {
        if(!(band?.height>0)) return null;
        // Top lines F5, G4 and A3 for treble, alto and bass.
        const top={G:5*7+3,C:4*7+4,F:3*7+5}[clef];
        const degree=top+Math.round((band.y-y)*8/band.height);
        return namedPitch((degree%7+7)%7,Math.floor(degree/7),accidental,fifths);
    }
    function spelling(pitch,flat,written='') {
        const match=/^([A-G])([#b]?)(-?\d)$/.exec(written);
        if(match) {
            const [,step,accidental,octave]=match;
            const alter=accidental==='#'?1:accidental==='b'?-1:0;
            if(namedPitch(letters.indexOf(step),Number(octave),alter).pitch===pitch) return written;
        }
        return name(pitch,flat);
    }
    function staffDegree(pitch,flat,written) {
        const note=spelling(pitch,flat,written);
        return Number(note.match(/-?\d+$/)[0])*7+letters.indexOf(note[0]);
    }
    function pitchXML(pitch,flat=false,written='') {
        const [,step,accidental,octave]=/^([A-G])([#b]?)(-?\d+)$/.exec(spelling(pitch,flat,written));
        return '<pitch><step>'+step+'</step>'+
            (accidental?(accidental==='b'?'<alter>-1</alter>':'<alter>1</alter>'):'')+
            '<octave>'+octave+'</octave></pitch>';
    }

    const grid = beat => Math.round(beat*divisions);
    const displayGrid=beat=>Math.round(beat*4)*(divisions/4);
    function measures(score) {
        const limit = Math.ceil(score.length*divisions-1e-8);
        const signatures = [[0,score.numerator,score.denominator],...(score.meters||[])
            .map(([at,n,d])=>[grid(at),n,d])];
        const bars=[];
        let first=0;
        for(let i=0;i<signatures.length;i++) {
            const [at,n,d]=signatures[i], size=4*divisions*n/d;
            if(!Number.isInteger(size)||size<1) throw Error('This meter cannot be shown on the score grid.');
            const next=signatures[i+1]?.[0] ?? Infinity;
            first=Math.max(first,at);
            while(first<limit && first<next) {
                const last=Math.min(first+size,next);
                bars.push({first,last,n,d,partial:last-first<size});
                first=last;
            }
        }
        if(!bars.length) throw Error('No measures in the score range.');
        return bars;
    }
    const techniques = new Set(['pizzicato','arco','spiccato','marcato','tremolo','con sordino','senza sordino']);
    function direction(label,kind='words',offset=0,sound='') {
        return '<direction><direction-type><'+kind+'>'+label+'</'+kind+'></direction-type>'+
            (offset?'<offset>'+offset+'</offset>':'')+sound+'</direction>';
    }
    function projectPart(part, bars, tempo, picture, fifths) {
        const end=bars.at(-1).last;
        const lanes=[[]],events=[];
        const notes=part.notes.map(n=>{
            const duration=n.displayDuration??n.duration;
            const nearBeat=Math.round(duration);
            const exact=n.entry || n.writtenDuration>0;
            const len=exact?grid(duration):nearBeat>=1 && duration<nearBeat && nearBeat-duration<=.16?
                grid(nearBeat):displayGrid(duration);
            const at=Math.max(0,Math.min(end-1,(n.entry?grid:displayGrid)(n.start)));
            const displayedPitch=n.pitch+(part.transpose||0);
            return {...n,displayedPitch,at,len:Math.max(exact?1:divisions/4,len),end:Math.min(end,at+Math.max(exact?1:divisions/4,len))};
        }).sort((a,b)=>a.at-b.at||b.len-a.len);
        let excluded=0;
        for(const n of notes) {
            let voice=lanes.findIndex(l=>l.length && l.at(-1).at===n.at && l.at(-1).end===n.end);
            if(voice<0) {
                voice=lanes.findIndex(l=>!l.length || l.at(-1).end<=n.at);
                if(voice<0) {
                    if(lanes.length===4) { ++excluded; continue; }
                    voice=lanes.push([])-1;
                }
                lanes[voice].push({at:n.at,end:n.end,notes:[]});
            }
            lanes[voice].at(-1).notes.push(n);
            events.push({...n,voice,part:part.id});
        }
        const eventById=new Map(events.map(e=>[e.id,e]));
        const wedges=[], spans=[], slurs=new Map(), tieStarts=new Set(), tieStops=new Set();
        const addSpan=(kind,first,last,id)=>spans.push({kind,first:first.id,last:last.id,
            id:id||kind+':'+first.id,part:part.id});
        let hairpinUntil=-1, slurUntil=-1;
        const ordered=events.slice().sort((a,b)=>a.at-b.at);
        for(const event of ordered) {
            const hairpin=eventById.get(event.hairpinEnd);
            if(['crescendo','diminuendo'].includes(event.hairpin) && hairpin &&
                hairpin.at>event.at && event.at>=hairpinUntil) {
                wedges.push({at:event.at,type:event.hairpin},{at:hairpin.at,type:'stop'});
                addSpan(event.hairpin,event,hairpin,event.hairpinId);
                hairpinUntil=hairpin.at;
            }
            const tie=eventById.get(event.tieEnd);
            if(tie && event.end===tie.at && tie.voice===event.voice && tie.pitch===event.pitch && !tieStops.has(tie.id)) {
                tieStarts.add(event.id);
                tieStops.add(tie.id);
                addSpan('tie',event,tie,event.tieId);
            }
            const slur=eventById.get(event.slurEnd);
            if(slur && slur.at>event.at && slur.voice===event.voice && event.at>=slurUntil) {
                const append=(id,type)=>slurs.set(id,(slurs.get(id)||'')+'<slur type="'+type+'" number="1"/>');
                append(event.id,'start');append(slur.id,'stop');slurUntil=slur.at;
                addSpan('slur',event,slur,event.slurId);
            }
        }
        wedges.sort((a,b)=>a.at-b.at||(a.type==='stop'?-1:1));
        const clef=clefFor(part);
        const clefLine=({G:2,C:3,F:4})[clef];
        const offset=Number(part.transpose)||0;
        const diatonic=({2:-1,7:-4,9:-5})[offset];
        const transpose=offset===-12?'<transpose><diatonic>0</diatonic><chromatic>0</chromatic><octave-change>1</octave-change></transpose>':diatonic?'<transpose><diatonic>'+diatonic+'</diatonic><chromatic>'+(-offset)+'</chromatic></transpose>':'';
        let xml='';
        bars.forEach(({first,last,n,d,partial},index)=>{
            const meter=!index || n!==bars[index-1].n || d!==bars[index-1].d;
            xml+='<measure number="'+(index+1)+'"'+(partial?' implicit="yes"':'')+'>';
            if(!index || meter) xml+='<attributes>'+(!index?'<divisions>'+divisions+'</divisions><key><fifths>'+writtenKey(fifths,offset)+'</fifths></key>':'')+
                (meter?'<time><beats>'+n+'</beats><beat-type>'+d+'</beat-type></time>':'')+
                (!index?'<clef><sign>'+clef+'</sign><line>'+clefLine+'</line></clef>'+transpose:'')+'</attributes>';
            for(const [beat,bpm] of tempo) {
                const tick=grid(beat);
                if(tick>=first && tick<last) xml+=direction('<beat-unit>quarter</beat-unit><per-minute>'+
                    Number(bpm).toFixed(1)+'</per-minute>','metronome',tick-first,'<sound tempo="'+Number(bpm).toFixed(3)+'"/>');
            }
            for(const [beat,label,timecode,cue] of picture) {
                const tick=grid(beat);
                if(tick>=first && tick<last)
                    xml+=direction(escape(label+' '+timecode),cue?'rehearsal':'words',tick-first);
            }
            for(const w of wedges) if(w.at>=first && w.at<last)
                xml+='<direction placement="below"><direction-type><wedge type="'+w.type+'" number="1"/></direction-type>'+
                    (w.at>first?'<offset>'+(w.at-first)+'</offset>':'')+'</direction>';
            lanes.forEach((lane,voice)=>{
                if(voice) xml+='<backup><duration>'+(last-first)+'</duration></backup>';
                let t=first;
                function emit(until,group) {
                    while(t<until) {
                        const remaining=until-t;
                        const exact=group && group.at===t && group.end===until ?
                            durations.find(d=>d.units===remaining) : null;
                        const {units:dur,type,dots}=exact||durations.find(d=>
                            d.units<=remaining && (t-first)%d.units===0);
                        const from=group && group.at<t, to=group && group.end>t+dur;
                        for(const [k,event] of (group?.notes||[null]).entries()) {
                            const tieIn=from || (group?.at===t && tieStops.has(event?.id));
                            const tieOut=to || (group?.end===t+dur && tieStarts.has(event?.id));
                            const ties=tag=>(tieIn?'<'+tag+' type="stop"/>':'')+(tieOut?'<'+tag+' type="start"/>':'');
                            if(!from && /^(pp|p|mp|mf|f|ff)$/.test(event?.dynamic))
                                xml+='<direction><direction-type><dynamics><'+event.dynamic+'/></dynamics></direction-type></direction>';
                            if(!from && techniques.has(event?.art)) xml+=direction(escape(event.art));
                            const articulation=!from && /^(staccato|accent|tenuto|strong-accent)$/.test(event?.art)
                                ? '<articulations><'+event.art+'/></articulations>':'';
                            const phrasing=!from && event ? (slurs.get(event.id)||'') : '';
                            const fermata=!from && event?.art==='fermata'?'<fermata/>':'';
                            xml+='<note>'+(k?'<chord/>':'')+(event?pitchXML(event.displayedPitch,event.spelling==='flat'||(!event.spelling && writtenKey(fifths,offset)<0),event.written):'<rest/>')+
                                '<duration>'+dur+'</duration>'+ties('tie')+'<voice>'+(voice+1)+'</voice><type>'+type+'</type>'+'<dot/>'.repeat(dots)+
                                (articulation||phrasing||fermata||tieIn||tieOut?'<notations>'+ties('tied')+phrasing+fermata+articulation+'</notations>':'')+'</note>';
                        }
                        t+=dur;
                    }
                }
                for(const g of lane) {
                    if(g.end<=first) continue;
                    if(g.at>=last) break;
                    emit(g.at);
                    emit(Math.min(g.end,last),g);
                }
                emit(last);
            });
            xml+='</measure>';
        });
        return {xml,events,spans,excluded};
    }
    function family(instrument) {
        return ({'bowed-strings':'Strings','plucked-strings':'Plucked strings',woodwinds:'Woodwinds',
            flutes:'Woodwinds','double-reeds':'Woodwinds','single-reeds':'Woodwinds',
            brass:'Brass',percussion:'Percussion',drums:'Percussion',keyboards:'Keyboards',voices:'Voices'})[instrument?.split('.')[0]]||'Other';
    }
    function projection(score, filter='', concert=false) {
        const bars=measures(score);
        const real=score.parts||[{id:'P1',name:score.name,notes:score.notes,techniques:score.techniques}];
        const visible=real.filter(p=>!filter||p.id===filter||family(p.instrument)===filter);
        if(!visible.length) throw Error('Choose a staff in the current score.');
        const events=[],spans=[];
        let list='',body='',excluded=0;
        for(const [i,p] of visible.entries()) {
            const id='P'+(i+1), label=escape(p.name||'Instrument');
            const groupLabel=p=>p?.brace||family(p?.instrument);
            const group=groupLabel(p);
            const opens=group!=='Other' && groupLabel(visible[i-1])!==group && groupLabel(visible[i+1])===group;
            const closes=group!=='Other' && groupLabel(visible[i-1])===group && groupLabel(visible[i+1])!==group;
            if(opens) list+='<part-group type="start" number="1"><group-name>'+escape(group)+'</group-name><group-symbol>'+
                (p.brace?'brace':'bracket')+'</group-symbol></part-group>';
            list+='<score-part id="'+id+'"><part-name>'+label+'</part-name></score-part>';
            if(closes) list+='<part-group type="stop" number="1"/>';
            const part=projectPart(concert?{...p,transpose:0}:p,bars,i===0?score.tempi||[]:[],i===0?score.picture||[]:[],score.key??0);
            body+='<part id="'+id+'">'+part.xml+'</part>';
            for(const e of part.events) events.push(e);
            for(const span of part.spans) spans.push(span);
            excluded+=part.excluded;
        }
        const title=escape(score.name||'Instrument');
        const metadata=(score.subtitle?'<movement-title>'+escape(score.subtitle)+'</movement-title>':'')+
            (score.composer||score.copyright?'<identification>'+
            (score.composer?'<creator type="composer">'+escape(score.composer)+'</creator>':'')+
            (score.copyright?'<rights>'+escape(score.copyright)+'</rights>':'')+'</identification>':'');
        return {xml:'<score-partwise version="4.0"><work><work-title>'+title+'</work-title></work>'+metadata+'<part-list>'+
            list+'</part-list>'+body+'</score-partwise>',events,spans,bars,parts:visible,excluded,
            bar:4*divisions*score.numerator/score.denominator};
    }

    // Original four-part study. The test harness can extend it for scaling tests.
    function study(staves=4,bars=12) {
        const parts = ['Flute','Violin','Viola','Cello'];
        const music = [[74,77,81,79,77,76,74,72],[65,69,72,69,67,65,64,62],[62,65,64,60],[50,45,46,48]];
        let list='',body='';
        for(let i=0;i<staves;i++){
            const j=i%4, id='P'+(i+1), instrument=parts[j]+(staves>4?' '+(1+Math.floor(i/4)):'');
            list+='<score-part id="'+id+'"><part-name>'+instrument+'</part-name><part-abbreviation>'+parts[j].slice(0,2)+'.</part-abbreviation></score-part>';
            body+='<part id="'+id+'">';
            for(let m=0;m<bars;m++){
                body+='<measure number="'+(m+1)+'">';
                if(!m) body+='<attributes><divisions>2</divisions><key><fifths>-1</fifths></key><time><beats>4</beats><beat-type>4</beat-type></time><clef>'+
                    ['<sign>G</sign><line>2</line>','<sign>G</sign><line>2</line>','<sign>C</sign><line>3</line>','<sign>F</sign><line>4</line>'][j]+'</clef></attributes>';
                if(!m || m===4) body+='<direction placement="below"><direction-type><dynamics>'+(m?'<mf/>':'<p/>')+'</dynamics></direction-type></direction>';
                const d = j===3?4:j===2 || (m+j)%3===1?2:1;
                for(let t=0;t<8;t+=d){
                    const pitch = music[j][(t/d+2*m)%music[j].length];
                    const rest = (t===0 && (m+j)%4===2) || (m===bars-1 && t>=4);
                    body+='<note>'+(rest?'<rest/>':pitchXML(pitch))+'<duration>'+d+'</duration><type>'+
                        ({1:'eighth',2:'quarter',4:'half'})[d]+'</type>'+
                        (!rest && t%4===0 && j===1?'<notations><articulations><staccato/></articulations></notations>':'')+'</note>';
                }
                body+='</measure>';
            }
            body+='</part>';
        }
        return '<score-partwise version="4.0"><work><work-title>North Window</work-title></work><part-list>'+list+'</part-list>'+body+'</score-partwise>';
    }
    return {projection,study,name,family,divisions,types,durationBeats,clefFor,staffNote,namedPitch,spelling,staffDegree,writtenKey};
})();
if(typeof module !== 'undefined') module.exports=Score;
