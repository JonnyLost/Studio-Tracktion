// SPDX-License-Identifier: GPL-3.0-or-later
// Studio's projection is disposable. Never copy its grid or ties back to MIDI.
const Score = (() => {
    const escape = text => text.replaceAll('&','&amp;').replaceAll('<','&lt;').replaceAll('>','&gt;');
    const names = 'C C# D D# E F F# G G# A A# B'.split(' ');
    const name = pitch => names[pitch % 12] + (Math.floor(pitch / 12) - 1);
    const durations = [[16,'whole'],[8,'half'],[4,'quarter'],[2,'eighth'],[1,'16th']];
    function pitchXML(pitch) {
        const key = names[pitch % 12];
        return '<pitch><step>'+key[0]+'</step>'+(key.length>1?'<alter>1</alter>':'')+
            '<octave>'+(Math.floor(pitch/12)-1)+'</octave></pitch>';
    }

    function projection(clip) {
        const bar = 16 * clip.numerator / clip.denominator;
        if (!Number.isInteger(bar) || bar < 1) throw Error('Unsupported meter');
        const count = Math.ceil(clip.length * 4 / bar);
        const lanes = [[]], events = [];
        const sorted = clip.notes.map(n => ({...n, at: Math.min(count*bar-1, Math.round(n.start*4)),
            len: Math.max(1, Math.round(n.duration*4))})).sort((a,b) => a.at-b.at || b.len-a.len);
        for (const n of sorted) {
            // Fill short release gaps before a beat on the written copy only.
            const beat = Math.round(n.duration);
            if (beat >= 1 && n.duration < beat && beat-n.duration <= .16)
                n.len = beat*4;
            n.end = Math.min(count*bar,n.at+n.len);
            let i = lanes.findIndex(l => l.length && l.at(-1).at===n.at && l.at(-1).end===n.end);
            if (i < 0) {
                i = lanes.findIndex(l => !l.length || l.at(-1).end<=n.at);
                if (i < 0) i = lanes.push([])-1;
                if (i >= 4) throw Error('More than four independent voices. Split the MIDI clip first.');
                lanes[i].push({at:n.at,end:n.end,notes:[]});
            }
            lanes[i].at(-1).notes.push(n);
            events.push({...n,voice:i});
        }
        const bass = sorted.length && sorted.reduce((a,n)=>a+n.pitch,0)/sorted.length < 57;
        const title = escape(clip.name || 'Instrument');
        let xml = '<score-partwise version="4.0"><work><work-title>'+title+
            '</work-title></work><part-list><score-part id="P1"><part-name>'+
            title+'</part-name></score-part></part-list><part id="P1">';
        for (let m=0; m<count; ++m) {
            const first = m*bar, last = first+bar;
            xml += '<measure number="'+(m+1)+'">';
            if (!m) xml += '<attributes><divisions>4</divisions><time><beats>'+clip.numerator+
                '</beats><beat-type>'+clip.denominator+'</beat-type></time><clef>'+
                (bass?'<sign>F</sign><line>4</line>':'<sign>G</sign><line>2</line>')+'</clef></attributes>';
            lanes.forEach((lane,i) => {
                if (i) xml += '<backup><duration>'+bar+'</duration></backup>';
                let t = first;
                function emit(until,group) {
                    while (t < until) {
                        const [d,type] = durations.find(([n]) => n<=until-t && (t-first)%n===0);
                        const left = group && group.at<t, right = group && group.end>t+d;
                        const ties = tag => (left?'<'+tag+' type="stop"/>':'')+(right?'<'+tag+' type="start"/>':'');
                        (group?.notes || [null]).forEach((n,k) => {
                            if (!left && /^(pp|p|mp|mf|f|ff)$/.test(n?.dynamic))
                                xml += '<direction><direction-type><dynamics><'+n.dynamic+'/></dynamics></direction-type></direction>';
                            const art = !left && /^(staccato|accent|tenuto)$/.test(n?.art)
                                ? '<articulations><'+n.art+'/></articulations>':'';
                            xml += '<note>'+(k?'<chord/>':'')+(n?pitchXML(n.pitch):'<rest/>')+
                                '<duration>'+d+'</duration>'+ties('tie')+'<voice>'+(i+1)+'</voice><type>'+type+'</type>'+
                                (art||left||right?'<notations>'+ties('tied')+art+'</notations>':'')+'</note>';
                        });
                        t += d;
                    }
                }
                for (const g of lane) {
                    if (g.end<=first) continue;
                    if (g.at>=last) break;
                    emit(g.at);
                    emit(Math.min(g.end,last),g);
                }
                emit(last);
            });
            xml += '</measure>';
        }
        return {xml:xml+'</part></score-partwise>',events,bar};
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
    return {projection,study,name};
})();
if(typeof module !== 'undefined') module.exports=Score;
