"""Exercise real WebKit gestures and the pinned engraving engine with a simulated Studio bridge."""
import argparse
from pathlib import Path
from statistics import median, quantiles
from xml.etree import ElementTree as ET

from playwright.sync_api import sync_playwright

parser = argparse.ArgumentParser()
parser.add_argument("resources", type=Path)
parser.add_argument("captures", type=Path)
args = parser.parse_args()
args.captures.mkdir(parents=True, exist_ok=True)


def part(number, name, clef, pitches):
    return dict(id=f"staff{number}", name=name, clef=clef, instrument="bowed-strings.violin",
                nativeDynamics=True, notes=[
                    dict(id=f"region{number}/{beat}", pitch=pitch, start=beat, duration=1, velocity=91, entry=True)
                    for beat, pitch in enumerate(pitches)
                ])


packet = dict(scope="n48-quartet", revision="one", ensemble=True, name="Direct editing quartet",
              numerator=4, denominator=4, length=48,
              parts=[part(0, "Violin I", "G", [74, 76, 77, 79, 81, 81, 77, 76] * 6),
                     part(1, "Violin II", "G", [62, 64, 65, 67] * 12),
                     part(2, "Viola", "C", [60, 62, 64, 65] * 12),
                     part(3, "Cello", "F", [48, 50, 52, 53] * 12)])

with sync_playwright() as playwright:
    browser = playwright.webkit.launch()
    page = browser.new_page(viewport={"width": 1366, "height": 768})
    errors = []
    page.on("pageerror", lambda error: errors.append(str(error)))
    page.add_init_script("""window.events={};window.sent=[];
        window.__JUCE__={backend:{addEventListener:(n,f)=>events[n]=f,emitEvent:(_,data)=>sent.push(data)}};""")
    page.goto((args.resources / "index.html").resolve().as_uri())

    def settle():
        page.evaluate("serial")
        page.evaluate("Promise.all([...document.images].map(img=>img.decode()))")

    def deliver():
        page.evaluate("packet=>events.clip(packet)", packet)
        settle()

    def location(note, scroll=False):
        return page.evaluate("""([id, scroll])=>{
            const n=ScoreInteraction.noteBox(id), p=pages[n.page];
            if(scroll) $('view').scrollTop=p.el.offsetTop+n.y*p.el.clientHeight/p.height-250;
            const r=p.el.getBoundingClientRect();
            return [r.left+(n.x+n.width*.5)*r.width/p.width,r.top+(n.y+n.height*.5)*r.height/p.height];
        }""", [note, scroll])

    def selected():
        return page.evaluate("[...ScoreInteraction.selection.ids]")

    def command():
        return page.evaluate("sent.at(-1)")

    def click_note(note, modifier=None):
        if modifier:
            page.keyboard.down(modifier)
        page.mouse.click(*location(note))
        if modifier:
            page.keyboard.up(modifier)
        settle()

    def drag(start, end):
        page.mouse.move(*start)
        page.mouse.down()
        page.mouse.move(*end, steps=11)
        page.mouse.up()
        settle()

    deliver()
    first=location("region0/0", True)
    page.evaluate("new Promise(resolve=>requestAnimationFrame(()=>requestAnimationFrame(resolve)))")
    settle()
    page.evaluate("""window.imagesBefore=pages.map(p=>p.img);
        window.drawPages=[]; const drawing=engine.saveSvg.bind(engine);
        engine.saveSvg=(...a)=>{drawPages.push(a[0]);return drawing(...a)};""")
    third = location("region0/2")
    drag((first[0]-8, min(first[1], third[1])-8), (third[0]+8, max(first[1], third[1])+8))
    assert selected() == ["region0/0", "region0/1", "region0/2"], selected()
    assert page.evaluate("!drawPages.includes(0) && pages[0].img===imagesBefore[0]")
    page.screenshot(path=args.captures / "lasso-selection.png")
    click_note("region0/3", "Shift")
    assert selected() == [f"region0/{i}" for i in range(4)] and page.locator(".score-range").count() > 0
    click_note("region0/1", "Meta")
    assert selected() == ["region0/0", "region0/2", "region0/3"] and page.locator(".score-range").count() == 0
    page.get_by_role("button", name="accent", exact=True).click()
    assert command()["op"] == "batch" and command()["action"] == "art" and command()["ids"] == selected()
    page.get_by_role("button", name="Crescendo", exact=True).click()
    assert command()["op"] == "span" and command()["id"] == "region0/0" and command()["end"] == "region0/3"

    violin = packet["parts"][0]["notes"]
    violin[0].update(hairpin="crescendo", hairpinEnd="region0/3", hairpinId="region0/pin")
    packet["revision"] = "two"
    deliver()
    location("region0/3", True)
    handle = page.locator('[data-span="region0/pin"][data-handle="end"]')
    box = handle.bounding_box()
    assert box, page.locator("[data-span]").count()
    destination = location("region0/5")
    page.evaluate("window.savedPage=pages[0].img;window.n48Moves=[];window.n48Press=performance.now()")
    page.mouse.move(box["x"] + box["width"] / 2, box["y"] + box["height"] / 2)
    page.mouse.down()
    for i in range(1, 8):
        x = box["x"] + (destination[0] - box["x"]) * i / 7
        page.mouse.move(x, destination[1])
        page.evaluate("""async()=>{const start=performance.now();
            await new Promise(requestAnimationFrame);n48Moves.push(performance.now()-start);}""")
    assert page.locator(".score-span-preview").count() > 0
    assert page.evaluate("pages[0].img===savedPage")
    page.screenshot(path=args.captures / "hairpin-endpoint-preview.png")
    page.mouse.up()
    settle()
    assert command()["op"] == "span" and command()["previous"] == "region0/0" and command()["end"] == "region0/5", command()
    times = page.evaluate("n48Moves")
    print(f"Hosted Linux WebKit pointer-to-frame samples {times}")
    print(f"Median {median(times):.1f} ms, p95 {quantiles(times,n=20,method='inclusive')[-1]:.1f} ms")

    violin[0]["hairpinEnd"] = "region0/5"
    packet["revision"] = "three"
    deliver()
    clip_xml = ET.fromstring(page.evaluate("engine.saveXml()"))
    assert clip_xml.find(".//measure[@number='1']//wedge[@type='crescendo']") is not None
    assert clip_xml.find(".//measure[@number='2']//wedge[@type='stop']") is not None
    page.get_by_role("button", name="Continuous", exact=True).click()
    settle()
    assert page.evaluate("ScoreInteraction.selection.span") == "region0/pin"
    assert page.locator('[data-span="region0/pin"][data-handle]').count() == 2
    page.get_by_role("button", name="Zoom in").click()
    assert page.locator('[data-span="region0/pin"][data-handle]').count() == 2
    page.focus("#view")
    page.keyboard.press("Delete")
    assert command()["op"] == "clearSpan" and command()["kind"] == "crescendo"
    page.keyboard.press("Escape")
    assert not selected() and page.locator(".score-span-handle").count() == 0
    violin[0]["hairpinEnd"]="region0/24"
    packet["revision"]="across-systems"
    deliver()
    page.get_by_role("button", name="Pages", exact=True).click()
    settle()
    location("region0/0", True)
    assert page.locator('.score-span-target[data-span="region0/pin"]').count() >= 2
    span_start = page.locator('.score-span-target[data-span="region0/pin"]').first
    bounds = span_start.bounding_box()
    assert bounds
    page.evaluate("document.querySelector('.score-span-target').dispatchEvent(new PointerEvent('pointerdown',{button:0,bubbles:true,pointerId:31,clientX:document.querySelector('.score-span-target').getBoundingClientRect().left+25,clientY:document.querySelector('.score-span-target').getBoundingClientRect().top+5}))")
    assert page.evaluate("ScoreInteraction.selection.span") == "region0/pin"
    page.evaluate("ScoreInteraction.cancelDrag()")

    # A whole marking may move to a pair of onsets that preserves its duration.
    violin[0]["hairpinEnd"]="region0/3"
    packet["revision"]="move-whole"
    deliver()
    location("region0/0", True)
    bounds = page.locator('.score-span-target[data-span="region0/pin"]').first.bounding_box()
    start = (bounds["x"]+bounds["width"]*.5, bounds["y"]+bounds["height"]*.5)
    target = location("region0/4")
    drag(start,(target[0],start[1]))
    assert command()["op"] == "span" and command()["previous"] == "region0/0", command()
    assert command()["id"] != "region0/0" and command()["end"] != "region0/3", command()

    violin[0].pop("hairpin")
    violin[0].pop("hairpinEnd")
    packet["revision"]="placement"
    deliver()
    page.focus("#view")
    page.keyboard.press("Escape")
    page.get_by_role("button", name="Diminuendo", exact=True).click()
    click_note("region0/2")
    assert command()["op"] == "span" and command()["kind"] == "diminuendo" and command()["id"] == "region0/2"
    page.focus("#view")
    page.keyboard.press("Escape")
    page.get_by_role("button", name="fermata", exact=True).click()
    click_note("region0/1")
    assert command()["op"] == "art" and command()["id"] == "region0/1" and command()["value"] == "fermata"

    # Objects on several staves remain independent of the time-range overlay.
    page.focus("#view")
    page.keyboard.press("Escape")
    a, b = location("region0/0",True), location("region1/1")
    drag((min(a[0],b[0])-6,a[1]-7),(max(a[0],b[0])+6,b[1]+7))
    assert {"region0/0","region0/1","region1/0","region1/1"}.issubset(selected()), selected()
    assert page.evaluate("!ScoreInteraction.selection.range")
    page.focus("#view")
    page.keyboard.press("Meta+a")
    assert len(selected()) == 192
    page.keyboard.press("Escape")

    violin.append(dict(id="region0/chord",pitch=81,start=0,duration=1,entry=True,velocity=92))
    packet["revision"]="chord"
    deliver()
    location("region0/0",True)
    click_note("region0/0","Alt")
    assert set(selected()) == {"region0/0","region0/chord"}, selected()
    page.focus("#view")
    page.keyboard.press("Meta+c")
    page.evaluate("tool('note');entryBeat=8")
    page.keyboard.press("Meta+v")
    pasted = command()
    assert pasted["op"] == "pasteNotes" and pasted["part"] == "staff0" and pasted["start"] == 8
    assert {(n["pitch"],n["velocity"],n["start"]) for n in pasted["notes"]} == {(74,91,0),(81,92,0)}
    page.get_by_role("button", name="Select", exact=True).click()
    page.focus("#view")
    page.keyboard.press("Escape")
    target = location("region0/6",True)
    glyph = page.get_by_role("button", name="pizzicato", exact=True).bounding_box()
    page.mouse.move(glyph["x"]+glyph["width"]/2,glyph["y"]+glyph["height"]/2)
    page.mouse.down()
    page.mouse.move(*target,steps=12)
    page.mouse.move(*target)
    page.mouse.up()
    settle()
    assert command()["op"] == "art" and command()["id"] == "region0/6" and command()["value"] == "pizzicato", command()
    # Relaunch after the WebKit native drag session and verify a region split.
    page.close()
    page = browser.new_page(viewport={"width": 1366, "height": 768})
    page.on("pageerror", lambda error: errors.append(str(error)))
    page.add_init_script("""window.events={};window.sent=[];
        window.__JUCE__={backend:{addEventListener:(n,f)=>events[n]=f,emitEvent:(_,data)=>sent.push(data)}};""")
    page.goto((args.resources / "index.html").resolve().as_uri())
    deliver()
    location("region0/6",True)
    click_note("region0/6")
    assert selected() == ["region0/6"], (selected(),command(),location("region0/6"))
    split_notes = violin[4:48]
    for note in split_notes:
        note["id"] = note["id"].replace("region0/", "split0/")
    packet["parts"][0]["regions"] = [["region0",0,4],["split0",4,48]]
    packet["revision"] = "regions"
    deliver()
    assert selected() == ["split0/6"], selected()
    location("region0/2", True)
    click_note("region0/2")
    page.evaluate("""()=>ScoreInteraction.selectNote(written.events.find(n=>n.id==='split0/5'),{shiftKey:true})""")
    assert set(selected()) == {"region0/2","region0/3","split0/4","split0/5"}, selected()
    page.get_by_role("button", name="Crescendo", exact=True).click()
    assert command()["op"] == "span" and command()["end"] == "split0/5", command()
    violin[2].update(hairpin="crescendo",hairpinEnd="split0/5",hairpinId="region0/long")
    packet["revision"] = "cross-region-span"
    deliver()
    end = page.locator('[data-span="region0/long"][data-handle="end"]').bounding_box()
    assert end
    drag((end["x"]+end["width"]/2,end["y"]+end["height"]/2),location("split0/6"))
    assert command()["previous"] == "region0/2" and command()["end"] == "split0/6", command()

    page.focus("#view")
    page.keyboard.press("Escape")
    click_note("region0/2")
    page.evaluate("""()=>ScoreInteraction.selectNote(written.events.find(n=>n.id==='region1/4'),{shiftKey:true})""")
    page.focus("#view")
    page.keyboard.press("Meta+c")
    page.evaluate("tool('note');selectStaff(written.parts[0].id,'');entryBeat=24")
    page.keyboard.press("Meta+v")
    pasted=command()
    assert pasted["op"]=="pasteNotes" and pasted["start"]==24
    assert {note["part"] for note in pasted["notes"]}=={"staff0","staff1"}
    assert {note["start"] for note in pasted["notes"]}=={0,1,2}
    page.evaluate("tool('select');$('duration').value='5';setDots(2);$('write-duration').click()")
    assert command()["action"] == "writtenDuration" and command()["value"] == .875 and len(command()["ids"]) >= 6
    print("PASS region-split selection identity, cross-region gestures, multi-staff clipboard and dotted written rhythm")
    # Keep the real editor busy long enough to exercise its clipboard gate.
    # The fixture must wait for the new score to become interactive.
    page.evaluate("""()=>{
        const rpc=engine.rpc.bind(engine);
        engine.rpc=(name,...args)=>name==='load'
            ? new Promise(resolve=>window.releaseClipboardLoad=resolve).then(()=>rpc(name,...args))
            : rpc(name,...args);
    }""")
    violin[1]["pitch"] += 1
    packet["revision"] = "slow-engraving"
    page.evaluate("next=>{events.clip(next);}",packet)
    page.wait_for_function("typeof releaseClipboardLoad==='function' && $('view').hasAttribute('aria-busy')")
    sent_before = page.evaluate("sent.length")
    page.evaluate("""$('view').dispatchEvent(new KeyboardEvent('keydown',{key:'v',metaKey:true,bubbles:true}))""")
    assert page.evaluate("sent.length") == sent_before
    page.evaluate("releaseClipboardLoad()")
    settle()
    page.wait_for_function("!$('view').hasAttribute('aria-busy')")
    page.evaluate("tool('note');selectStaff(written.parts[0].id,'');entryBeat=24")
    page.focus("#view")
    page.keyboard.press("Meta+v")
    assert command()["op"]=="pasteNotes" and command()["revision"]=="slow-engraving"
    print("PASS clipboard waits for the replacement engraving to become interactive")
    assert not errors, errors
    print("PASS quartet rectangular selection, range, additive toggle, bulk accent, graphical hairpin resize, cross-system hit targets, whole marking movement, placement and layout/zoom persistence")
