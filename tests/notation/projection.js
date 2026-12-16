// SPDX-License-Identifier: GPL-3.0-or-later
const assert = require('node:assert/strict');
const Score = require('../../notation/score.js');
const clip = {name:'Strings & <Winds>',length:8,numerator:4,denominator:4,notes:[
    {id:'low',start:.029,duration:.86,pitch:60,velocity:81,art:'accent',dynamic:'mf'},
    {id:'high',start:.034,duration:.925,pitch:64,velocity:90},
    {id:'other',start:.5,duration:.25,pitch:74},
    {id:'long',start:3.49,duration:2,pitch:65},
    {id:'bad',start:6,duration:.9,pitch:72,art:'staccato/><image',dynamic:'<evil>'}
]};
const before=JSON.stringify(clip);
const {events,xml,bar}=Score.projection(clip);
assert.equal(JSON.stringify(clip),before);
assert.equal(events.length,5);
assert.equal(events[0].len,128);
assert.equal(events[2].voice,1);
assert.equal(bar,512);
assert.ok(xml.includes('<chord/>'));
assert.ok(xml.includes('Strings &amp; &lt;Winds&gt;'));
assert.ok(xml.includes('<voice>2</voice>'));
assert.ok(xml.includes('<tied type="start"/>') && xml.includes('<tied type="stop"/>'));
assert.ok(!xml.includes('<image') && !xml.includes('<evil>'));
assert.equal(xml.match(/<accent\/>/g).length,1);
assert.equal(xml.match(/<mf\/>/g).length,1);
assert.equal(Score.projection({...clip,numerator:6,denominator:8}).bar,384);
assert.equal(Score.projection({...clip,notes:Array.from({length:5},(_,i)=>({
    start:0,pitch:40+i,duration:1+i
}))}).excluded,1);
assert.equal(Score.projection({...clip,notes:[]}).xml.match(/<rest\/>/g).length,2);
assert.equal(Score.name(61),'C#4');
const parts=['Flute','Clarinet','Viola','Cello'].map((name,i)=>({
    id:'source-'+i,name,instrument:i<2?'woodwinds.test':'bowed-strings.test',
    notes:[{id:'source-'+i+'/copied-note-id',pitch:60-i*4,start:i+.03,duration:.88}]
}));
const ensemble={...clip,parts,meters:[[4,6,8]],tempi:[[0,108],[5,124]]};
const full=Score.projection(ensemble);
assert.equal(full.parts.length,4);
assert.deepEqual(full.events.map(n=>n.at),[0,128,256,384]);
assert.deepEqual(full.bars.map(b=>[b.first,b.last,b.n,b.d]),[[0,512,4,4],[512,896,6,8],[896,1280,6,8]]);
assert.ok(full.xml.includes('<sound tempo="124.000"/>'));
assert.equal(full.xml.match(/group-symbol/g).length,4);
assert.equal(Score.projection(ensemble,'Woodwinds').parts.length,2);
assert.equal(Score.projection(ensemble,'source-2').events[0].pitch,52);
assert.equal(new Set(full.events.map(n=>n.id)).size,4);
const shortest=Score.durationBeats(9,2);
assert.equal(shortest,7/128);
const entered=Score.projection({...clip,name:'Little score',subtitle:'First movement',composer:'Composer',copyright:'2026',
    notes:[{id:'step',pitch:72,start:1/128,duration:shortest,entry:true}]});
assert.ok(entered.xml.includes('<type>128th</type><dot/><dot/>'));
assert.ok(entered.xml.includes('<movement-title>First movement</movement-title>'));
assert.ok(entered.xml.includes('<creator type="composer">Composer</creator>'));
assert.deepEqual(Score.staffNote({y:100,height:80},100,'G','key',0),{pitch:77,written:'F5'});
assert.deepEqual(Score.staffNote({y:100,height:80},100,'F','key',0),{pitch:57,written:'A3'});
assert.deepEqual(Score.namedPitch(3,4,'key',1),{pitch:66,written:'F#4'});
assert.equal(Score.spelling(65,false,'E#4'),'E#4');
assert.equal(Score.spelling(63,false,'E#4'),'D#4');
const enharmonic=Score.projection({...clip,notes:[{id:'f',start:0,duration:1,pitch:65,entry:true,written:'E#4'}]});
assert.ok(enharmonic.xml.includes('<step>E</step><alter>1</alter><octave>4</octave>'));
assert.equal(Score.writtenKey(0,2),2);
console.log('PASS staff pitch, written key, score metadata and double-dotted 128th duration');
const spanFixture={...clip,notes:[
    {id:'start',start:0,duration:1,pitch:60,hairpin:'crescendo',hairpinEnd:'end',slurEnd:'end'},
    {id:'middle',start:1,duration:1,pitch:62},
    {id:'end',start:4,duration:1,pitch:64}
]};
const untouched=JSON.stringify(spanFixture);
const spanXml=Score.projection(spanFixture).xml;
assert.ok(spanXml.includes('<wedge type="crescendo" number="1"/>'));
assert.ok(spanXml.includes('<wedge type="stop" number="1"/>'));
assert.ok(spanXml.includes('<slur type="start" number="1"/>'));
assert.ok(spanXml.includes('<slur type="stop" number="1"/>'));
assert.equal(JSON.stringify(spanFixture),untouched);
const missing=Score.projection({...spanFixture,notes:spanFixture.notes.slice(0,2)}).xml;
assert.ok(!missing.includes('<wedge') && !missing.includes('<slur'));
console.log('PASS persistent endpoint projection and missing-anchor protection');
console.log('PASS projection, display quantisation, escaping, chords, voices, rests, ties and meter');

const tiedNotes=[
    {id:'open-tie',start:3,duration:1,entry:true,pitch:64,tieEnd:'close-tie'},
    {id:'close-tie',start:4,duration:1,entry:true,pitch:64}
];
const linkedTie=Score.projection({...clip,notes:tiedNotes});
assert.equal((linkedTie.xml.match(/<tied type="start"\/>/g)||[]).length,1);
assert.equal((linkedTie.xml.match(/<tied type="stop"\/>/g)||[]).length,1);
const invalidTie=Score.projection({...clip,notes:[tiedNotes[0],{...tiedNotes[1],pitch:65}]});
assert.ok(!invalidTie.xml.includes('<tied'));
console.log('PASS linked written ties and same-pitch validation');

const splitScore = Score.projection({
    name:'Across two regions',length:8,numerator:4,denominator:4,parts:[
        {id:'strings',name:'Violin',clef:'G',notes:[
            {id:'left/lead',start:2,duration:1,pitch:65,entry:true,slurEnd:'right/second',hairpin:'crescendo',hairpinEnd:'right/second'},
            {id:'left/first',start:3,duration:1,pitch:67,entry:true,tieEnd:'right/second'},
            {id:'right/second',start:4,duration:1,pitch:67,entry:true}
        ]},
        {id:'piccolo',name:'Piccolo',clef:'G',transpose:-12,notes:[
            {id:'piano/other',start:4,duration:1,pitch:84,entry:true}
        ]}
    ]
});
assert.deepStrictEqual(splitScore.spans.map(s=>[s.kind,s.first,s.last]),[
    ['crescendo','left/lead','right/second'],['slur','left/lead','right/second'],['tie','left/first','right/second']
]);
assert.match(splitScore.xml, /<wedge type="stop"/);
assert.match(splitScore.xml, /<tied type="stop"/);
assert.match(splitScore.xml, /<octave-change>1<\/octave-change>/);
console.log("PASS multi-region MusicXML relationships and piccolo written pitch");
