"""Verify actual WebKit score editing and the separate simulated Studio event boundary."""
import argparse
from pathlib import Path
import xml.etree.ElementTree as ET
from playwright.sync_api import sync_playwright

cli = argparse.ArgumentParser()
cli.add_argument("resources", type=Path)
cli.add_argument("screens", type=Path)
args = cli.parse_args()
args.screens.mkdir(exist_ok=True, parents=True)
url = (args.resources/"index.html").resolve().as_uri()

with sync_playwright() as p:
    browser = p.webkit.launch()
    t = browser.new_page(viewport={"width":1120,"height":600})
    t.add_init_script("""window.events={};window.sent=[];
        window.__JUCE__={backend:{addEventListener:(n,f)=>events[n]=f,emitEvent:(_,data)=>sent.push(data)}};""")
    t.goto(url)

    def settle():
        t.evaluate("serial")
        t.evaluate("Promise.all([...document.images].map(i=>i.decode()))")

    def click(button):
        t.click(f"#{button}")
        settle()

    def select_first():
        t.evaluate("async()=>{const s=segments[0];await point(0,s.x+16,s.y+25,false)}")
        assert t.inner_text("#object") == "Note"

    def xml():
        return ET.fromstring(t.evaluate("engine.saveXml()"))

    n=lambda pitch: f'<note><pitch><step>{pitch}</step><octave>5</octave></pitch><duration>4</duration><type>quarter</type></note>'
    score = '''<score-partwise version="4.0"><part-list><score-part id="P1"><part-name>Flute</part-name>
        </score-part></part-list><part id="P1"><measure number="1"><attributes><divisions>4</divisions>
        <time><beats>4</beats><beat-type>4</beat-type></time><clef><sign>G</sign><line>2</line></clef>
        </attributes>'''+n("D")+n("D")+n("E")+n("F")+"</measure></part></score-partwise>"
    for button, path in (("tie",".//tie"),("slur",".//slur"),("triplet",".//time-modification")):
        t.evaluate("s=>events.openXml(s)",score)
        settle()
        select_first()
        click(button)
        assert xml().find(path) is not None, (button,t.inner_text("#status"))
        click("undo")
        assert xml().find(path) is None
        click("redo")
        assert xml().find(path) is not None
    t.evaluate("s=>events.openXml(s)",score)
    settle()
    select_first()
    click("shorter")
    assert xml().findtext(".//note/type") == "eighth"
    t.fill("#tempo", "108")
    t.locator("#tempo").press("Tab")
    settle()
    assert xml().find(".//sound[@tempo='108']") is not None
    click("note")
    t.get_by_role("button",name="Eighth note",exact=True).click()
    t.evaluate("async()=>{const s=segments[0];await point(0,s.x+13,s.y+60,false,true)}")
    assert xml().find(".//chord") is not None
    click("undo")
    assert xml().find(".//chord") is None
    print("PASS score ties, slurs, triplets, duration, tempo, chord entry and history")

    packet=dict(name="Ensemble",revision="a",ensemble=True,length=8,numerator=4,denominator=4,
                meters=[[4,6,8]],tempi=[[0,112],[4,98]],selected="note-2",
                picture=[[0,"1M1 Arrival","00:00:00:00",True],[4.125,"Door closes","00:00:02:16",False]],parts=[
                  dict(id=f"region-{i}",name=name,instrument=f"{family}.{name.lower()}",techniques=[],
                       notes=[dict(id=f"note-{i}",start=i+.03,duration=.92,pitch=72-5*i,art="pizzicato")])
                  for i,(name,family) in enumerate([("Flute","woodwinds"),("Clarinet","woodwinds"),
                                                   ("Viola","bowed-strings"),("Cello","bowed-strings")])
                ])
    t.evaluate("s=>events.clip(s)",packet)
    settle()
    assert len(xml().findall("./part"))==4
    assert len(xml().findall("./part-list/part-group"))==4
    assert [bar.findtext("attributes/time/beats") for bar in xml().findall("./part[1]/measure")][:2]==["4","6"]
    assert xml().find(".//sound[@tempo='98']") is not None
    assert xml().findtext(".//words[.='pizzicato']")=="pizzicato"
    assert xml().findtext(".//rehearsal")=="1M1 Arrival 00:00:00:00"
    assert xml().findtext(".//words[.='Door closes 00:00:02:16']")=="Door closes 00:00:02:16"
    t.select_option("#picture","4.125")
    settle()
    assert t.evaluate("sent.at(-1).op==='seek' && sent.at(-1).start===4.125")

    assert t.input_value("#event")=="note-2", t.input_value("#event")
    t.click("#up")
    settle()
    assert t.evaluate("sent.at(-1)") == dict(op="move",revision="a",id="note-2",steps=1,delta=0)
    update=packet["parts"][2]
    update["transpose"]=2
    update["notes"][0].update(writtenDuration=.5,displayDuration=.5,spelling="flat")
    t.evaluate("s=>events.clip(s)",packet)
    settle()
    assert xml().findtext("./part[3]/measure/attributes/transpose/chromatic")=="-2"
    assert "MIDI " in t.inner_text("#object")
    t.select_option("#pitch-view","concert")
    settle()
    assert xml().find("./part[3]/measure/attributes/transpose") is None
    t.select_option("#part-view","Woodwinds")
    settle()
    assert len(xml().findall("./part"))==2
    t.select_option("#part-view","region-2")
    settle()
    assert len(xml().findall("./part"))==1
    t.select_option("#part-view","")
    settle()
    t.focus("#view")
    t.keyboard.press("Space")
    assert t.evaluate("sent.at(-1).op")=="transport"
    t.evaluate("window.beforeCursor=pages[0].img;events.beat(4.1)")
    assert t.query_selector("#cursor")
    first_cursor=t.eval_on_selector("#cursor","node=>node.style.left")
    t.evaluate("events.beat(1.1)")  # Simulate a loop wrapping backward.
    assert t.eval_on_selector("#cursor","node=>node.style.left") != first_cursor
    assert t.evaluate("window.beforeCursor===pages[0].img")

    t.evaluate("""events.appearance({size:15,light:false,canvas:'#050505',rail:'#080808',
      panel:'#0c0c0c',control:'#1b1b1b',raised:'#292929',edge:'#525252',
      well:'#101010',text:'#f7f6f2',muted:'#bdbdbd',accent:'#e8e6df',focus:'#deded9'})""")
    settle()
    assert t.evaluate("getComputedStyle(document.body).backgroundColor")=="rgb(5, 5, 5)"
    assert t.evaluate("getComputedStyle(document.querySelector('.sheet')).backgroundColor")=="rgb(255, 253, 247)"
    t.screenshot(path=args.screens/"ensemble-webkit.png")
    print("PASS four rendered staves, group and part views, linked commands, loop cursor, meter, tempo, frame landmarks and theme event")

    t.evaluate("s=>events.projectScore({musicxml:s,layout:0,zoom:.9})",score)
    settle()
    assert t.evaluate("document.querySelector('#zoom').value")=="90%"
    t.locator("#projectTools summary").click()
    click("store")
    assert t.evaluate("sent.at(-1).op")=="storeScore"
    assert t.evaluate("sent.at(-1).zoom")==.9
    t.locator("#projectTools summary").click()
    click("publish")
    assert t.locator("#publication").is_visible()
    t.fill("#publish-title","North Window")
    t.select_option("#publish-scope","parts")
    t.locator("#publication button[type=submit]").click()
    settle()
    data=t.evaluate("sent.at(-1)")
    assert data["op"]=="publish" and data["title"]=="North Window" and data["scope"]=="parts"
    click("cancel-publish")
    assert t.evaluate("sent.at(-1).op")=="cancelPublish"
    print("PASS stored score restore, project save request and publishing form/cancellation")

    t.evaluate("queue(()=>loadScore(Score.study(4,128)))")
    settle()
    drawn,total=t.evaluate("[pages.filter(p=>p.img).length,pages.length]")
    assert 0<drawn<total
    t.evaluate("window.initialPage=pages[0];$('view').scrollTop=$('view').scrollHeight")
    t.wait_for_function("pages.at(-1).img?.complete && !initialPage.img")
    assert t.evaluate("pages.at(-1).img.naturalWidth")>0
    print(f"PASS visible-page fetching and off-screen eviction ({drawn} of {total} at open)")
    t.evaluate("window.retainedEngraver=engine;setScoreViewportVisible(false)")
    assert t.evaluate("engine===retainedEngraver && !pages.some(p=>p.img)")
    t.evaluate("setScoreViewportVisible(true)")
    t.wait_for_function("pages.at(-1).img?.complete && engine===retainedEngraver")
    print("PASS hiding the score releases SVG images and restores the same editor on return")
    t.locator("#projectTools summary").click()
    click("release")
    assert t.evaluate("!engine && pages.length===0 && document.images.length===0")
    t.evaluate("s=>events.openXml(s)",score)
    settle()
    assert xml().findtext(".//note/pitch/step")=="D"
    print("PASS Close Score clears the engraving resources and allows a new worker")

    browser.close()
