// SPDX-License-Identifier: GPL-3.0-or-later
// Studio's projection is disposable. Never copy its grid or ties back to MIDI.
const Score = (() => {
    const escape = text => text.replaceAll('&','&amp;').replaceAll('<','&lt;').replaceAll('>','&gt;');
    const names = 'C C# D D# E F F# G G# A A# B'.split(' ');
    const flats = 'C Db D Eb E F Gb G Ab A Bb B'.split(' ');
    const name = (pitch,flat=false) => (flat?flats:names)[pitch % 12] + (Math.floor(pitch / 12) - 1);
    const durations = [[16,'whole'],[8,'half'],[4,'quarter'],[2,'eighth'],[1,'16th']];
    function pitchXML(pitch, flat=false) {
        const key=(flat?flats:names)[pitch % 12];
        return '<pitch><step>'+key[0]+'</step>'+(key.length>1?(flat?'<alter>-1</alter>':'<alter>1</alter>'):'')+
            '<octave>'+(Math.floor(pitch/12)-1)+'</octave></pitch>';
    }

    const grid = beat => Math.round(beat*4);
    function measures(score) {
        const limit = Math.ceil(score.length*4);
        const signatures = [[0,score.numerator,score.denominator],...(score.meters||[])
            .map(([at,n,d])=>[grid(at),n,d])];
        const bars=[];
        let first=0;
        for(let i=0;i<signatures.length;i++) {
            const [at,n,d]=signatures[i], size=16*n/d;
            if(!Number.isInteger(size)||size<1) throw Error('This meter cannot be shown on the sixteenth-note grid.');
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
    function projectPart(part, bars, tempo, picture) {
        const end=bars.at(-1).last;
        const lanes=[[]],events=[];
        const notes=part.notes.map(n=>{
            const duration=n.displayDuration??n.duration;
            const nearBeat=Math.round(duration);
            const len=nearBeat>=1 && duration<nearBeat && nearBeat-duration<=.16?nearBeat*4:grid(duration);
            const at=Math.max(0,Math.min(end-1,grid(n.start)));
            const displayedPitch=n.pitch+(part.transpose||0);
            return {...n,displayedPitch,at,len:Math.max(1,len),end:Math.min(end,at+Math.max(1,len))};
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
        const bass=notes.length && notes.reduce((sum,n)=>sum+n.pitch,0)/notes.length<57;
        const offset=Number(part.transpose)||0;
        const diatonic=({2:-1,7:-4,9:-5})[offset];
        const transpose=diatonic?'<transpose><diatonic>'+diatonic+'</diatonic><chromatic>'+(-offset)+'</chromatic></transpose>':'';
        let xml='';
        bars.forEach(({first,last,n,d,partial},index)=>{
            const meter=!index || n!==bars[index-1].n || d!==bars[index-1].d;
            xml+='<measure number="'+(index+1)+'"'+(partial?' implicit="yes"':'')+'>';
            if(!index || meter) xml+='<attributes>'+(!index?'<divisions>4</divisions>':'')+
                (meter?'<time><beats>'+n+'</beats><beat-type>'+d+'</beat-type></time>':'')+
                (!index?'<clef>'+(bass?'<sign>F</sign><line>4</line>':'<sign>G</sign><line>2</line>')+'</clef>'+transpose:'')+'</attributes>';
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
            lanes.forEach((lane,voice)=>{
                if(voice) xml+='<backup><duration>'+(last-first)+'</duration></backup>';
                let t=first;
                function emit(until,group) {
                    while(t<until) {
                        const [dur,type]=durations.find(([v])=>v<=until-t&&(t-first)%v===0);
                        const from=group && group.at<t, to=group && group.end>t+dur;
                        const ties=tag=>(from?'<'+tag+' type="stop"/>':'')+(to?'<'+tag+' type="start"/>':'');
                        for(const [k,event] of (group?.notes||[null]).entries()) {
                            if(!from && /^(pp|p|mp|mf|f|ff)$/.test(event?.dynamic))
                                xml+='<direction><direction-type><dynamics><'+event.dynamic+'/></dynamics></direction-type></direction>';
                            if(!from && techniques.has(event?.art)) xml+=direction(escape(event.art));
                            const articulation=!from && /^(staccato|accent|tenuto|strong-accent)$/.test(event?.art)
                                ? '<articulations><'+event.art+'/></articulations>':'';
                            xml+='<note>'+(k?'<chord/>':'')+(event?pitchXML(event.displayedPitch,event.spelling==='flat'):'<rest/>')+
                                '<duration>'+dur+'</duration>'+ties('tie')+'<voice>'+(voice+1)+'</voice><type>'+type+'</type>'+
                                (articulation||from||to?'<notations>'+ties('tied')+articulation+'</notations>':'')+'</note>';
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
        return {xml,events,excluded};
    }
    function family(instrument) {
        return ({'bowed-strings':'Strings','plucked-strings':'Plucked strings',woodwinds:'Woodwinds',
            flutes:'Woodwinds','double-reeds':'Woodwinds','single-reeds':'Woodwinds',
            brass:'Brass',percussion:'Percussion',keyboards:'Keyboards',voices:'Voices'})[instrument?.split('.')[0]]||'Other';
    }
    function projection(score, filter='', concert=false) {
        const bars=measures(score);
        const real=score.parts||[{id:'P1',name:score.name,notes:score.notes,techniques:score.techniques}];
        const visible=real.filter(p=>!filter||p.id===filter||family(p.instrument)===filter);
        if(!visible.length) throw Error('Choose a staff in the current score.');
        const events=[];
        let list='',body='',excluded=0;
        for(const [i,p] of visible.entries()) {
            const id='P'+(i+1), label=escape(p.name||'Instrument');
            const group=family(p.instrument);
            const opens=group!=='Other' && family(visible[i-1]?.instrument)!==group && family(visible[i+1]?.instrument)===group;
            const closes=group!=='Other' && family(visible[i-1]?.instrument)===group && family(visible[i+1]?.instrument)!==group;
            if(opens) list+='<part-group type="start" number="1"><group-name>'+group+'</group-name><group-symbol>bracket</group-symbol></part-group>';
            list+='<score-part id="'+id+'"><part-name>'+label+'</part-name></score-part>';
            if(closes) list+='<part-group type="stop" number="1"/>';
            const part=projectPart(concert?{...p,transpose:0}:p,bars,i===0?score.tempi||[]:[],i===0?score.picture||[]:[]);
            body+='<part id="'+id+'">'+part.xml+'</part>';
            for(const e of part.events) events.push(e);
            excluded+=part.excluded;
        }
        const title=escape(score.name||'Instrument');
        return {xml:'<score-partwise version="4.0"><work><work-title>'+title+'</work-title></work><part-list>'+
            list+'</part-list>'+body+'</score-partwise>',events,bars,parts:visible,excluded,
            bar:16*score.numerator/score.denominator};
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
    return {projection,study,name,family};
})();
if(typeof module !== 'undefined') module.exports=Score;
