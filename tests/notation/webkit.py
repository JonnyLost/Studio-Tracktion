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
    assert not network,network
    assert not errors,errors
    print('PASS. No network requests or page errors.')
    b.close()
