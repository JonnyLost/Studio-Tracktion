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
assert.equal(Score.staffPitch({y:100,height:80},100,'G','key',0),77);
assert.equal(Score.staffPitch({y:100,height:80},100,'F','key',0),57);
assert.equal(Score.naturalPitch(3,4,'key',1),66);
assert.equal(Score.writtenKey(0,2),2);
console.log('PASS staff pitch, written key, score metadata and double-dotted 128th duration');
console.log('PASS projection, display quantisation, escaping, chords, voices, rests, ties and meter');
