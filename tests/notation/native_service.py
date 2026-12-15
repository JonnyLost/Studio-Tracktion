"""Exercise the standalone Engrave protocol on the same tall conductor fixtures as WebKit."""
import argparse
from contextlib import contextmanager
import json
from pathlib import Path
import resource
import selectors
from statistics import median
import subprocess
import sys
import tempfile
from time import perf_counter
import xml.etree.ElementTree as ET

parser = argparse.ArgumentParser()
parser.add_argument("helper", type=Path)
parser.add_argument("assets", type=Path)
args = parser.parse_args()
helper = args.helper.resolve(strict=True)
assets = args.assets.resolve(strict=True)
generator = Path(__file__).resolve().parents[2] / "tools/notation/orchestra.js"


@contextmanager
def session(folder):
    with subprocess.Popen([helper, assets], cwd=folder, stdin=subprocess.PIPE,
                          stdout=subprocess.PIPE, text=True, bufsize=1) as process:
        with selectors.DefaultSelector() as sel:
            sel.register(process.stdout, selectors.EVENT_READ)

            def request(command, error=None, version=1):
                process.stdin.write(f"{version} {command}\n")
                process.stdin.flush()
                if not sel.select(timeout=30):
                    raise TimeoutError(command)
                tokens = process.stdout.readline().strip().split()
                assert len(tokens) >= 2 and tokens[0] == "1", (command, tokens)
                if error:
                    assert tokens[1:] == ["ERR", error], (command, tokens)
                    return []
                assert tokens[1] == "OK", (command, tokens)
                return tokens[2:]

            try:
                request("PING")
                request("PING", error="protocol", version=2)
                yield request, process
            finally:
                if process.poll() is None:
                    process.kill()
                    process.wait(timeout=5)


def timed(request, command):
    start = perf_counter()
    result = request(command)
    return result, (perf_counter() - start)*1000


def center(start, size):
    return float(start) + float(size)/2


def export_pitch(request, generation, revision, folder):
    request(f"XML {generation} {revision}")
    root = ET.parse(folder/"score.musicxml")
    first = root.find(".//pitch")
    step = {"C":0, "D":2, "E":4, "F":5, "G":7, "A":9, "B":11}[first.findtext("step")]
    return (int(first.findtext("octave")) + 1)*12 + step + int(first.findtext("alter") or 0)


with tempfile.TemporaryDirectory() as directory:
    work = Path(directory)
    with session(work) as (call, child):
        for n in (10, 30, 60, 100):
            xml = subprocess.check_output(["node", generator, str(n)])
            (work/"input.musicxml").write_bytes(xml)
            (generation, revision, parts, measures), load = timed(call, "LOAD")
            assert (int(parts), int(measures)) == (n, 8)
            _, first = timed(call, f"PAGE {generation} {revision} 0")
            svg = ET.parse(work/"page.svg").getroot()
            assert svg.tag.endswith("svg")
            first_note, staff, voice, page, x, y, width, height = call(f"FIRST {generation} {revision}")
            point = f"{page} 0 1 {center(x,width):.6f} {center(y,height):.6f}"
            assert call(f"HIT {generation} {revision} {point}")[:4] == [first_note, staff, voice, page]
            assert call(f"HIT {generation} {revision} {page} 0 1 0 0") == ["NONE"]
            call(f"HIT {generation} {revision} {page} 0 1 nan 0", error="hit-arguments")
            assert int(call(f"BARS {generation} {revision}")[0]) == 8
            original = export_pitch(call, generation, revision, work)
            assert original == 74, original

            edits, commands = [], []
            for i in range(8):
                (updated,), command = timed(call, f"PITCH {generation} {revision} {first_note} 75")
                assert int(updated) > int(revision)
                if i == 0:
                    call(f"HIT {generation} {revision} {point}", error="stale")
                    _, _, _, page, x, y, width, height = call(f"FIRST {generation} {updated}")
                    moved = f"{page} 0 1 {center(x,width):.6f} {center(y,height):.6f}"
                    assert moved != point
                    assert call(f"HIT {generation} {updated} {moved}")[0] == first_note
                _, redraw = timed(call, f"PAGE {generation} {updated} 0")
                edits.append(command + redraw)
                commands.append(command)
                (revision,) = call(f"PITCH {generation} {updated} {first_note} 74")
            assert export_pitch(call, generation, revision, work) == original
            # First operation is valid, the second names no element. Verify
            # typed Atomic mode preserves the revision and the first note.
            call(f"PITCH {generation} {revision} {first_note} 75 A_A 68", error="atomic-edit")
            assert export_pitch(call, generation, revision, work) == original
            call(f"PITCH {generation} 1 {first_note} 75", error="stale")
            call(f"FIRST {int(generation)+1} {revision}", error="stale")
            print("NATIVE_PHASE", json.dumps(dict(staves=n, loadMs=round(load,1), firstSvgMs=round(first,1),
                  editMedianMs=round(median(edits),1), editP95Ms=round(max(edits),1),
                  commandMedianMs=round(median(commands),1))), flush=True)
        (updated,) = call(f"PITCH {generation} {revision} {first_note} 75")
        call(f"SAVE {generation} {updated}")
        assert export_pitch(call, generation, updated, work) == 75
        # Simulate a killed helper after the client has received a durable
        # checkpoint acknowledgement. The next process has its own session.
        child.kill()
        child.wait(timeout=5)
    with session(work) as (call, child):
        generation, revision, parts, measures = call("RESUME")
        assert (parts, measures) == ("100", "8")
        assert call(f"FIRST {generation} {revision}")[0] == first_note
        assert export_pitch(call, generation, revision, work) == 75
        # Different notes on the same chord share an onset and horizontal
        # position. Locate each note by vertical geometry and edit only one.
        (work/"input.musicxml").write_text("""<score-partwise version="4.0">
          <part-list><score-part id="P1"><part-name>Flute</part-name></score-part></part-list>
          <part id="P1"><measure number="1"><attributes><divisions>1</divisions>
          <time><beats>4</beats><beat-type>4</beat-type></time><clef><sign>G</sign><line>2</line></clef>
          </attributes><note><pitch><step>C</step><octave>4</octave></pitch><duration>4</duration>
          <type>whole</type></note><note><chord/><pitch><step>C</step><octave>5</octave></pitch>
          <duration>4</duration><type>whole</type></note></measure></part></score-partwise>""")
        new_generation, revision, _, _ = call("LOAD")
        note, _, _, page, x, y, w, h = call(f"FIRST {new_generation} {revision}")
        call(f"HIT {generation} {revision} {page} 0 1 0 0", error="stale")
        call(f"HIT {new_generation} {revision} {page} 0 9 0 0", error="hit-arguments")
        found = set()
        for offset in range(-8, 9):
            point = f"{page} 0 1 {center(x,w):.6f} {center(y,h)+offset*float(h)/2:.6f}"
            reply = call(f"HIT {new_generation} {revision} {point}")
            if reply != ["NONE"]:
                found.add(reply[0])
        assert len(found) == 2 and note in found, found
        selected, = found - {note}
        edited, = call(f"PITCH {new_generation} {revision} {selected} 67")
        call(f"XML {new_generation} {edited}")
        pitches = ET.parse(work/"score.musicxml").findall(".//pitch")
        assert sorted(pitch.findtext("step") for pitch in pitches) == ["C", "G"]
        call("QUIT")
        assert child.wait(timeout=5) == 0
usage = resource.getrusage(resource.RUSAGE_CHILDREN)
# Borrowed fixture generator is a small Node subprocess. On this workload the
# helper has the largest RSS, but ru_maxrss is across all subprocesses.
divisor = 1024*1024 if sys.platform == "darwin" else 1024
print("NATIVE_TOTAL", json.dumps(dict(peakChildMiB=round(usage.ru_maxrss/divisor,1),
      childCPUSeconds=round(usage.ru_utime+usage.ru_stime,2))))
print("PASS native protocol, measure geometry, note hit-testing, atomic edits, stale rejection, SVG, MusicXML and crash recovery")
