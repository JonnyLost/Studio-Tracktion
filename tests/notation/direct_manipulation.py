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
    assert not errors, errors
    print("PASS quartet rectangular selection, range, additive toggle, bulk accent, graphical hairpin resize across bars and layout/zoom persistence")
