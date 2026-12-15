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
assert.equal(events[0].len,4);
assert.equal(events[2].voice,1);
assert.equal(bar,16);
assert.ok(xml.includes('<chord/>'));
assert.ok(xml.includes('Strings &amp; &lt;Winds&gt;'));
assert.ok(xml.includes('<voice>2</voice>'));
assert.ok(xml.includes('<tied type="start"/>') && xml.includes('<tied type="stop"/>'));
assert.ok(!xml.includes('<image') && !xml.includes('<evil>'));
assert.equal(xml.match(/<accent\/>/g).length,1);
assert.equal(xml.match(/<mf\/>/g).length,1);
assert.equal(Score.projection({...clip,numerator:6,denominator:8}).bar,12);
assert.throws(()=>Score.projection({...clip,notes:Array.from({length:5},(_,i)=>({
    start:0,pitch:40+i,duration:1+i
}))}),/four independent voices/);
assert.equal(Score.projection({...clip,notes:[]}).xml.match(/<rest\/>/g).length,2);
assert.equal(Score.name(61),'C#4');
console.log('PASS projection, display quantisation, escaping, chords, voices, rests, ties and meter');
