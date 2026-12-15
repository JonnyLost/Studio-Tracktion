"""Probe the pinned engine API directly. These commands are independent score operations."""
from pathlib import Path
import sys
import xml.etree.ElementTree as ET
from playwright.sync_api import sync_playwright

score = """<score-partwise version="4.0"><part-list><score-part id="P1">
<part-name>Keyboard</part-name></score-part></part-list>
<part id="P1"><measure number="1"><attributes><divisions>4</divisions><time>
<beats>4</beats><beat-type>4</beat-type></time><clef><sign>G</sign><line>2</line></clef></attributes>
<note><pitch><step>D</step><octave>5</octave></pitch><duration>4</duration><type>quarter</type></note>
<note><chord/><pitch><step>F</step><octave>5</octave></pitch><duration>4</duration><type>quarter</type></note>
<note><pitch><step>E</step><octave>5</octave></pitch><duration>8</duration><type>half</type></note>
<note><rest/><duration>4</duration><type>quarter</type></note>
</measure></part></score-partwise>"""

with sync_playwright() as p:
    browser = p.webkit.launch()
    page = browser.new_page(viewport={"width":1200,"height":680})
    page.goto((Path(sys.argv[1])/"index.html").resolve().as_uri())
    page.evaluate("serial")
    page.evaluate("xml=>loadScore(xml)",score)
    hits = page.evaluate("""async ()=>{
        const s=segments[0], boxes=new Map();
        for(let y=s.y-24;y<s.y+s.sy+28;y+=3){
            const hit=await engine.hitTestScoreObject(s.page,s.x+16,y);
            if(hit.kind==='note' && hit.geometry) boxes.set(hit.geometry.y,hit.geometry);
        }
        const hits=[];
        for(const g of boxes.values()){
            await engine.selectElementAtPoint(g.page,g.x+g.width/2,g.y+g.height/2);
            hits.push({type:await engine.selectionMimeType(),
              data:new TextDecoder().decode(await engine.selectionMimeData()),geometry:g});
        }
        return hits;
    }""")
    assert len(hits)>=2, hits
    observed = set()
    for hit in hits:
        node = ET.fromstring(hit["data"])
        assert "symbol" in hit["type"]
        observed.update(int(n.text) for n in node.findall(".//Note/pitch"))
    assert observed == {74,77}, hits
    print("PASS exact distinct chord pitches via notehead hit geometry and selection MIME")

    for command, variant, tag, kind in (
        ("addHairpin",0,"wedge","crescendo"),
        ("addHairpin",1,"wedge","diminuendo"),
        ("addPedal",0,"pedal","start"),
    ):
        page.evaluate("xml=>loadScore(xml)",score)
        result = page.evaluate("""async ([command,variant])=>{
            const m=measures[0], s=segments[0];
            if(!await engine.selectMeasureAtPoint(m.page,s.x+16,s.y+25)) throw Error('measure selection');
            if(!await engine[command](variant)) throw Error(command);
            return engine.saveXml();
        }""",[command,variant])
        assert ET.fromstring(result).find(f".//{tag}[@type='{kind}']") is not None, command
    print("PASS crescendo, diminuendo and pedal markers in MusicXML from engine API")

    page.evaluate("loadScore(Score.study(4,128))")
    bands, first, last = page.evaluate("""async()=>[await engine.staffSystemBands(),
        await engine.measureRangeForPage(0),await engine.measureRangeForPage(pages.length-1)]""")
    visible = [(b["page"],b["system"],b["partIndex"]) for b in bands]
    observed_first_system = min((p,s) for p,s,_ in visible)
    parts = {i for p,s,i in visible if (p,s)==observed_first_system}
    assert parts==set(range(4)), (observed_first_system,visible[:16],first,last)
    assert all(b["height"]>0 for b in bands)
    assert first["endMeasureIndex"]<last["startMeasureIndex"]
    print("PASS per-staff system bands and disjoint first/last page measure ranges")
    grand = """<score-partwise version="4.0"><part-list><score-part id="P1"><part-name>Piano</part-name>
    </score-part></part-list><part id="P1"><measure number="1"><attributes><divisions>1</divisions>
    <time><beats>4</beats><beat-type>4</beat-type></time><staves>2</staves>
    <clef number="1"><sign>G</sign><line>2</line></clef><clef number="2"><sign>F</sign><line>4</line></clef>
    </attributes><note><pitch><step>D</step><octave>5</octave></pitch><duration>4</duration>
    <voice>1</voice><type>whole</type><staff>1</staff></note><backup><duration>4</duration></backup>
    <note><pitch><step>C</step><octave>3</octave></pitch><duration>4</duration>
    <voice>5</voice><type>whole</type><staff>2</staff></note></measure></part></score-partwise>"""
    page.evaluate("xml=>loadScore(xml)",grand)
    back=ET.fromstring(page.evaluate("engine.saveXml()"))
    assert back.findtext(".//staves")=="2"
    assert {n.text for n in back.findall(".//note/staff")}=={"1","2"}
    print("PASS independent grand-staff MusicXML import and re-export")
    browser.close()
