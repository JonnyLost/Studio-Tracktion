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
    assert t.evaluate('document.fonts.load("16px StudioScoreSymbols", "\uE1D5").then(fonts=>fonts.length===1)')
    t.get_by_role('button',name='Engrave',exact=True).click()
    assert t.locator('#engrave-panel').is_visible()
    settle()
    prior=t.evaluate('engine.getStyleValues(["staffDistance","minSystemDistance"])')
    t.fill('#engrave-staff-space','10')
    t.fill('#engrave-system-space','16')
    click('engrave-spacing')
    assert t.evaluate('engine.getStyleValues(["staffDistance","minSystemDistance"])')=={
       'staffDistance':10,'minSystemDistance':16}
    click('undo')
    assert t.evaluate('engine.getStyleValues(["staffDistance","minSystemDistance"])')==prior
    click('engrave-fit')
    assert t.evaluate('layout===0 && zoom>0')
    t.get_by_role('button',name='Compose',exact=True).click()
    print('Offline SMuFL font, Compose and Engrave modes, fit page and undoable staff spacing passed')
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
    t.get_by_role('button',name='Eighth note',exact=True).click()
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
    before_zoom=t.evaluate('zoom')
    click('more')
    assert t.evaluate('engine.getLayoutMode()')==2
    assert t.evaluate('zoom')>before_zoom
    shot('continuous')
    click('pages')
    assert notes()==expected
    print('MusicXML export/reopen, layout independence and zoom passed')
    empty='<score-partwise version="4.0"><part-list><score-part id="P1"><part-name>Flute</part-name></score-part>' \
        '</part-list><part id="P1"><measure number="1"><attributes><divisions>4</divisions><time><beats>4</beats>' \
        '<beat-type>4</beat-type></time><clef><sign>G</sign><line>2</line></clef></attributes><note><rest measure="yes"/><duration>16</duration></note>' \
        '</measure><measure number="2"><note><rest measure="yes"/><duration>16</duration></note></measure></part></score-partwise>'
    t.evaluate('document=>loadScore(document)',empty)
    t.evaluate('async()=>{const s=segments[0];await point(s.page,s.x+12,s.y+20,false)}')
    click('note')
    assert t.evaluate("document.activeElement.id")=='view'
    t.get_by_role('button',name='Quarter note',exact=True).click()
    t.focus('#view')
    for key in ('c','Shift+e','d','g','a','b'):
        t.keyboard.press(key)
        settle()
    parsed=xml()
    assert list(map(len,[parsed.findall('./part/measure[1]/note/pitch'),
                        parsed.findall('./part/measure[2]/note/pitch')]))==[5,1],ET.tostring(parsed)
    assert parsed.findtext('./part/measure[1]/note[2]/pitch/step')=='E'
    assert parsed.find('./part/measure[1]/note[2]/chord') is not None
    assert parsed.findtext('./part/measure[2]/note[1]/pitch/step')=='B'
    assert t.query_selector('#entry-mark')
    t.keyboard.press('r')
    t.keyboard.press('Enter')
    settle()
    assert xml().findtext('./part/measure[2]/note[1]/pitch/step')=='B'
    assert xml().find('./part/measure[2]/note[2]/rest') is not None
    print('Independent A–G, Shift chord tone, entry cursor and measure advancement passed')
    t.close()
    t=open_page(True)
    assert t.evaluate('sent[0].op')=='ready'
    packet=dict(name='First violins',length=16,revision='a',numerator=4,denominator=4,
        notes=[dict(id=str(i),pitch=n,start=i+.03,duration=.96) for i,n in
               enumerate([67,71,74,76,74,72,71,69,67,66,62,64,67,69,71,74])],techniques=[],selected='2')
    t.evaluate('events.unavailable("Open a MIDI region.")')
    settle()
    t.evaluate('''packet=>{
        const original=Engraver.load;
        const wait=new Promise(resolve=>window.resumeScoreLoad=resolve);
        Engraver.load=(...args)=>wait.then(()=>original.apply(Engraver,args));
        window.staleImage=pages[0].img;
        events.clip(packet);
    }''',packet)
    t.wait_for_function("document.getElementById('view').getAttribute('aria-busy')==='true'")
    t.evaluate("document.getElementById('note').click()")
    assert t.evaluate("mode==='select' && pages[0].img===staleImage")
    t.evaluate("resumeScoreLoad()")
    settle()
    assert t.evaluate("!$('view').hasAttribute('aria-busy') && pages[0].img!==staleImage && staffBands.length>0")
    print('Score entry waits for new staff geometry when the previous page is still visible')
    assert t.input_value('#event')=='2'
    t.evaluate('window.firstImage=pages[0].img')
    packet['revision']='performance-only'
    packet['notes'][2]['performedArt']='Manual fixture'
    t.evaluate('c=>events.clip(c)',packet)
    settle()
    assert t.evaluate("pages[0].img===firstImage && clip.revision==='performance-only'")
    packet['revision']='a'
    t.evaluate('c=>events.clip(c)',packet)
    settle()
    t.evaluate('events.beat(5.5)')
    t.evaluate('window.playhead=$("cursor");events.beat(5.6)')
    assert t.evaluate('$("cursor")===playhead')
    print('Performance-only edit reused engraving and transport reused its cursor node')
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
    click('seek-score')
    t.mouse.click(*locate(4))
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
    t.get_by_role('button',name='Eighth note',exact=True).click()
    t.mouse.click(*t.evaluate("""()=>{
        const s=segments.find(s=>s.writtenTick===1920), m=measures.find(m=>m.writtenTick===1920);
        const band=bandFor(m,m.y+m.sy/2),p=pages[s.page],r=p.el.getBoundingClientRect();
        return [r.left+s.x*r.width/p.width,r.top+band.y*r.height/p.height];
    }"""))
    settle()
    entry=t.evaluate('sent.at(-1)')
    assert entry==dict(op='add',id='',part='P1',start=4,notes=[dict(pitch=77,velocity=100,written='F5')],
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
    assert key_entry['op']=='add' and key_entry['start']==4.5 and key_entry['notes']==[dict(pitch=67,velocity=100,written='G4')],key_entry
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
    t.evaluate("window.ccPacket=JSON.parse(JSON.stringify(clip));ccPacket.parts=[{id:'P1',name:'First violins',authoredDynamics:true,notes:ccPacket.notes}];events.clip(ccPacket)")
    settle()
    t.evaluate("ScoreInteraction.nativeSelection('pitch')")
    t.get_by_text('Advanced playback',exact=True).click()
    assert t.locator('#native-dynamic-controller option[value="1"]').is_enabled()
    t.select_option('#native-dynamic-controller','1')
    t.get_by_role('button',name='Apply written dynamics to selected native sampler region').click()
    assert t.evaluate("sent.at(-1).op==='applyDynamics' && sent.at(-1).controller===1")
    t.evaluate('''()=>{
        ccPacket.parts[0].nativeMappings=[{label:'Sustain',token:'test-review'}];
        ccPacket.revision='before-follow';
        events.clip(ccPacket);
    }''')
    settle()
    follow=t.locator('#native-follow-techniques')
    assert follow.is_enabled() and not follow.is_checked()
    follow.click()
    assert not follow.is_checked()
    assert t.evaluate("sent.at(-1).op==='followTechniques' && sent.at(-1).enabled")
    t.evaluate('''()=>{
        window.preFollowImage=pages[0].img;
        ccPacket.parts[0].notes.find(note=>note.id==='pitch').followTechniques=true;
        ccPacket.revision='accepted-follow';
        events.clip(ccPacket);
    }''')
    settle()
    assert follow.is_checked() and t.evaluate('pages[0].img===preFollowImage')
    print('Authored CC1 and acknowledged technique-follow controls passed')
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
    click('new-score')
    t.fill('#score-title','Brass sketch')
    t.fill('#score-composer','Studio')
    t.select_option('#score-template','brass')
    t.select_option('#score-meter','6/8')
    t.fill('#score-bpm','108')
    t.evaluate("events.scoreParts(['brass', [['Trumpet I',''],['Trumpet II','Existing local patch']]])")
    t.locator('#score-sounds summary').click()
    t.get_by_role('button',name='Browse the Studio Library for Trumpet I',exact=True).click()
    assert t.evaluate('sent.at(-1).op')=='browseScoreLibrary'
    assert t.evaluate('sent.at(-1).partIndex')==0
    t.get_by_role('button',name='Choose a native preset for Trumpet I',exact=True).click()
    assert t.evaluate('sent.at(-1).op')=='chooseScorePreset'
    assert t.evaluate('sent.at(-1).partIndex')==0
    t.get_by_role('button',name='Use Studio Synth').click()
    assert t.evaluate('sent.at(-1).op')=='clearScorePreset'
    t.locator('#score-sounds summary').click()
    shot('new-score-dialog')
    t.click('#score-setup button[type=submit]')
    settle()
    assert t.evaluate('sent.at(-1)')==dict(op='newScore',id='b',revision='c',name='Brass sketch',
        subtitle='',composer='Studio',copyright='',template='brass',bpm=108,key=0,bars=16,
        numerator=6,denominator=8)

    brass=dict(name='Brass sketch',composer='Studio',copyright='2026',revision='d',
               ensemble=True,length=6,numerator=6,denominator=8,tempi=[[0,108]],key=-2,parts=[
        dict(id=f'brass-{i}',name=name,instrument='brass.'+name.lower(),transpose=transpose,clef=clef,notes=[
             dict(id=f'tone-{i}',pitch=pitch,start=0,duration=1.5,entry=True),
             dict(id=f'phrase-{i}',pitch=pitch+2,start=1.5,duration=1.5,entry=True)])
        for i,(name,pitch,transpose,clef) in enumerate([
             ('Trumpet I',70,2,'G'),('Trumpet II',65,2,'G'),('Horn',58,7,'G'),
             ('Trombone',53,0,'F'),('Tuba',41,0,'F')])])
    t.evaluate('c=>events.clip(c)',brass)
    settle()
    projection=t.evaluate('written.xml')
    (args.artifacts/'brass.musicxml').write_text(projection)
    assert xml().findtext('./part[3]/measure/attributes/transpose/chromatic')=='-7'
    for width,height in [(1280,720),(1366,768),(1920,1080)]:
        t.set_viewport_size({'width':width,'height':height})
        settle()
        assert t.evaluate("document.documentElement.scrollWidth===innerWidth && $('view').clientHeight>innerHeight*.55")
        t.screenshot(path=args.artifacts/f'brass-{width}.png')
    print('New Score form, transposing brass projection and three viewport sizes passed')
    precise=dict(name='Precision score',revision='e',key=1,length=8,numerator=4,denominator=4,notes=[
        dict(id='short-1',pitch=65,written='E#4',start=0,duration=7/128,entry=True),
        dict(id='short-2',pitch=68,written='Ab4',start=7/128,duration=7/128,entry=True),
        dict(id='fast-3',pitch=69,written='A4',start=14/128,duration=4/128,entry=True),
        dict(id='late',pitch=72,start=3.5,duration=1,entry=True)])
    t.evaluate('c=>events.clip(c)',precise)
    settle()
    result=xml()
    grid=int(result.findtext('.//divisions'))
    first=result.findall('./part/measure[1]/note[pitch]')[:3]
    assert [(n.findtext('pitch/step'),n.findtext('pitch/alter'),n.findtext('type'),len(n.findall('dot')),
             int(n.findtext('duration'))/grid) for n in first]==[
        ('E','1','128th',2,7/128),('A','-1','128th',2,7/128),('A',None,'128th',0,4/128)]
    assert result.find('.//tie[@type="start"]') is not None
    assert result.find('.//tie[@type="stop"]') is not None
    print('Linked engraving retained consecutive double-dotted 128ths, E-sharp, A-flat and barline ties')
    t.get_by_role('button',name='Publish',exact=True).click()
    assert t.locator('#publish-panel').is_visible() and not t.locator('#compose-panel').is_visible()
    click('publish-print')
    assert t.locator('#publication').is_visible()
    click('close-publish')
    print('Publish mode opened the existing offline publishing dialog')
    assert not network,network
    assert not errors,errors
    print('PASS. No network requests or page errors.')
    b.close()
