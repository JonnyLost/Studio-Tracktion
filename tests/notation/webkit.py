"""Run against a local directory containing notation/{index.html,*.js,style.css} and staged engine.js."""
import argparse
from pathlib import Path
import xml.etree.ElementTree as ET
from playwright.sync_api import sync_playwright

parser=argparse.ArgumentParser()
parser.add_argument('root',type=Path)
parser.add_argument('artifacts',type=Path)
args=parser.parse_args()
args.artifacts.mkdir(parents=True,exist_ok=True)
url=(args.root/'index.html').resolve().as_uri()

# Only the JUCE event boundary is simulated. Rendering and all score operations
# run in the actual bundled MuseScore worker.
mock="""
window.events={}; window.sent=[];
window.__JUCE__={backend:{
    addEventListener:(name,callback)=>events[name]=callback,
    emitEvent:(id,packet)=>sent.push(packet)
}};
"""
errors=[]
network=[]

def open_page(linked):
    t=b.new_page(viewport={'width':1360,'height':930})
    if linked: t.add_init_script(mock)
    t.on('pageerror',lambda e:errors.append(str(e)))
    t.on('request',lambda r:network.append(r.url) if r.url.startswith(('http:','https:')) else None)
    t.on('console',lambda m:print('console',m.text[:200]) if m.type=='error' else None)
    t.goto(url)
    return t

def settle():
    t.evaluate('serial')
    t.evaluate('Promise.all([...document.images].map(i=>i.decode()))')

def click(id):
    t.click('#'+id)
    settle()

def locate(i=0,dy=25):
    return t.evaluate("""([i,dy])=>{
        const s=segments[i],p=pages[s.page],r=p.el.getBoundingClientRect();
        return [r.left+(s.x+16)*r.width/p.width,r.top+(s.y+dy)*r.height/p.height];
    }""",[i,dy])

def xml():
    return ET.fromstring(t.evaluate('engine.saveXml()'))

def notes():
    return [ET.tostring(p) for p in xml().findall('.//pitch')]

def shot(name):
    settle()
    t.screenshot(path=args.artifacts/(name+'.png'))

with sync_playwright() as p:
    b=p.webkit.launch()
    t=open_page(False)
    settle()
    assert len(xml().findall('part'))==4
    for field,value,path,expected_value in [
        ('clef','20','.//clef/sign','F'), ('key','2','.//key/fifths','2'),
        ('meter','3/4','.//time/beats','3'), ('voice','2',".//note[voice='2']/voice",'2')
    ]:
        t.mouse.click(*locate())
        settle()
        t.select_option('#'+field,value)
        settle()
        assert xml().findtext(path)==expected_value,field
        click('undo')
    print('Clef, key, meter and second voice passed')
    before=notes()
    t.mouse.click(*locate())
    settle()
    assert t.inner_text('#object')=='Note'
    click('up')
    changed=notes()
    assert changed[0]!=before[0] and changed[1:]==before[1:]
    print('Pitch edit',before[0],changed[0])
    shot('page-edit')
    click('undo')
    assert notes()==before
    click('redo')
    assert notes()==changed
    t.mouse.click(*locate())
    settle()
    count=len(xml().findall('.//staccato'))
    t.select_option('#art','staccato')
    settle()
    assert len(xml().findall('.//staccato'))==count+1
    t.mouse.click(*locate(2, -25))
    settle()
    count=len(xml().findall('.//mf'))
    t.select_option('#dynamic','mf')
    settle()
    assert len(xml().findall('.//mf'))==count+1
    print('Selection, undo, redo, articulation, dynamic passed')
    t.mouse.click(*locate())
    settle()
    click('delete')
    assert len(notes())==len(before)-1
    click('note')
    t.select_option('#duration','5')
    t.mouse.click(*locate())
    settle()
    assert len(notes())==len(before)
    print('Delete and note entry passed')
    click('rest')
    t.mouse.click(*locate())
    settle()
    assert len(notes())<len(before)
    print('Rest entry passed')
    click('select')
    with t.expect_download() as result:
        click('save')
    out=args.artifacts/'edited.musicxml'
    result.value.save_as(out)
    expected=notes()
    t.set_input_files('#file',out)
    settle()
    assert notes()==expected
    click('line')
    click('more')
    assert t.evaluate('engine.getLayoutMode()')==2
    assert t.evaluate('zoom')>1
    shot('continuous')
    click('pages')
    assert notes()==expected
    print('MusicXML export/reopen, layout independence and zoom passed')
    t.close()
    t=open_page(True)
    assert t.evaluate('sent[0].op')=='ready'
    packet=dict(name='First violins',length=16,revision='a',numerator=4,denominator=4,
        notes=[dict(id=str(i),pitch=n,start=i+.03,duration=.96) for i,n in
               enumerate([67,71,74,76,74,72,71,69,67,66,62,64,67,69,71,74])],techniques=[],selected='2')
    t.evaluate('c=>events.clip(c)',packet)
    settle()
    assert t.input_value('#event')=='2'
    t.evaluate('events.beat(5.5)')
    assert t.query_selector('#cursor')
    shot('clip-projection')
    click('up')
    assert t.evaluate('sent.at(-1)')==dict(op='move',id='2',steps=1,delta=0,revision='a')
    packet['notes'][2]['pitch']+=1
    packet['revision']='b'
    t.evaluate('c=>events.clip(c)',packet)
    settle()
    assert t.evaluate('clip.revision')=='b'
    t.evaluate('events.selection("4")')
    settle()
    assert t.input_value('#event')=='4'
    t.mouse.click(*locate(0,74))
    settle()
    print('Selected',t.evaluate('sent.at(-1)'))
    assert t.evaluate('sent.at(-1).op')=='select' and t.evaluate('sent.at(-1).id')=='0'
    t.keyboard.down('Shift')
    t.mouse.click(*locate(4))
    t.keyboard.up('Shift')
    settle()
    assert t.evaluate('sent.at(-1).op')=='seek' and t.evaluate('sent.at(-1).start')==4
    print('Mock host cursor, move, reload, two-way selection, seek passed')
    for button,delta in [('earlier',-.25),('later',.25)]:
        click(button)
        assert t.evaluate('sent.at(-1)')==dict(op='move',id='0',steps=0,delta=delta,revision='b')
    for field,value in [('art','tenuto'),('dynamic','pp')]:
        t.select_option('#'+field,value)
        settle()
        assert t.evaluate('sent.at(-1)')==dict(op=field,id='0',value=value,revision='b')
    click('delete')
    assert t.evaluate('sent.at(-1)')==dict(op='delete',id='0',revision='b')
    click('note')
    t.select_option('#duration','5')
    t.mouse.click(*t.evaluate("""()=>{
        const s=segments.find(s=>s.writtenTick===1920), m=measures.find(m=>m.writtenTick===1920);
        const band=bandFor(m,m.y+m.sy/2),p=pages[s.page],r=p.el.getBoundingClientRect();
        return [r.left+s.x*r.width/p.width,r.top+band.y*r.height/p.height];
    }"""))
    settle()
    entry=t.evaluate('sent.at(-1)')
    assert entry==dict(op='add',id='',part='P1',start=4,notes=[dict(pitch=77,velocity=100)],
                      duration=.5,revision='b',audition=True,spelling=''),entry
    packet['notes'].append(dict(id='pitch',pitch=77,start=4,duration=.5,entry=True))
    packet['selected']='pitch'
    packet['revision']='c'
    t.evaluate('c=>events.clip(c)',packet)
    settle()
    assert t.evaluate('entryBeat')==4.5
    t.focus('#view')
    t.keyboard.press('G')
    settle()
    key_entry=t.evaluate('sent.at(-1)')
    assert key_entry['op']=='add' and key_entry['start']==4.5 and key_entry['notes']==[dict(pitch=67,velocity=100)],key_entry
    t.evaluate('events.notice("Entry cancelled.")')
    t.evaluate('events.midiState(true)')
    t.evaluate('events.midiChord([{pitch:60,velocity:82},{pitch:64,velocity:91}])')
    settle()
    midi_entry=t.evaluate('sent.at(-1)')
    assert midi_entry['notes']==[dict(pitch=60,velocity=82),dict(pitch=64,velocity=91)] and not midi_entry['audition'],midi_entry
    t.evaluate('events.notice("Entry cancelled.")')
    t.focus('#view')
    t.keyboard.press('R')
    t.keyboard.press('Enter')
    settle()
    assert t.evaluate('entryBeat')==5 and t.evaluate('sent.at(-1)')==midi_entry
    click('select')
    for action in ('undo','redo'):
        click(action)
        assert t.evaluate('sent.at(-1).op')==action
    print('Mock host horizontal moves, marks, deletion, entry and transport requests passed')
    compound=dict(name='Horns & strings',length=9,revision='c',numerator=6,denominator=8,
        notes=[dict(id='a',pitch=60,start=.03,duration=4.9,art='accent',dynamic='pp'),
               dict(id='b',pitch=64,start=.02,duration=4.9),
               dict(id='c',pitch=67,start=.52,duration=.96),
               dict(id='d',pitch=69,start=1.01,duration=1.98),
               dict(id='e',pitch=74,start=1.25,duration=1.02)],techniques=['Short / staccato'],selected='b')
    t.evaluate('c=>events.clip(c)',compound)
    settle()
    assert t.input_value('#event')=='b'
    assert t.inner_text('#profile').endswith('Short / staccato')
    parsed=xml()
    assert len(parsed.findall('part/measure'))==3
    assert parsed.findtext('.//time/beats')=='6' and parsed.findtext('.//time/beat-type')=='8'
    assert {n.text for n in parsed.findall('.//voice')}==set('1234')
    for tag in ('accent','pp','chord','backup','rest','tie','tied'):
        assert parsed.find('.//'+tag) is not None,tag
    assert len(parsed.findall('.//tie[@type="stop"]'))==len(parsed.findall('.//tie[@type="start"]'))
    assert t.evaluate('clip.notes')==compound['notes']
    print('Four voices, chord, ties, marks, profile, rests and 6/8 survived engraving and XML export')
    assert not network,network
    assert not errors,errors
    print('PASS. No network requests or page errors.')
    b.close()
