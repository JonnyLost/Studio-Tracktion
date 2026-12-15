// SPDX-License-Identifier: GPL-3.0-or-later
// Synthetic stress fixture with custom tall conductor sheets in MusicXML tenths.
const Score=require('../../notation/score.js');
function orchestra(staves){
    if(![10,30,60,100].includes(staves)) throw Error('Choose 10, 30, 60 or 100 staves.');
    const height=staves*130+520, width=1800;
    const page='<defaults><scaling><millimeters>7</millimeters><tenths>40</tenths></scaling>'+
        '<page-layout><page-height>'+height+'</page-height><page-width>'+width+'</page-width>'+
        '</page-layout></defaults>';
    return Score.study(staves,8).replace('<part-list>',page+'<part-list>');
}
if(require.main===module) process.stdout.write(orchestra(Number(process.argv[2])));
module.exports=orchestra;
