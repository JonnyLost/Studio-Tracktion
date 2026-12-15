"""Measure a fresh typed Engrave probe per score on Linux. Uses wait4 RSS in KiB."""
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time
import xml.etree.ElementTree as ET

if not sys.platform.startswith("linux"):
    raise SystemExit("Use Linux for the reported RSS units")
probe, assets = (Path(arg).resolve(strict=True) for arg in sys.argv[1:])
generator = Path(__file__).resolve().parents[2]/"tools/notation/orchestra.js"
for n in (10, 30, 60, 100):
    with tempfile.TemporaryDirectory() as d:
        work = Path(d)
        score = work/"test.musicxml"
        score.write_bytes(subprocess.check_output(["node", generator, str(n)]))
        with (work/"result").open("wb") as log:
            start = time.monotonic()
            with subprocess.Popen([probe, assets, score], cwd=work, stdout=log) as process:
                _, status, usage = os.wait4(process.pid, 0)
                process.returncode = os.waitstatus_to_exitcode(status)
                elapsed = time.monotonic() - start
                if process.returncode:
                    raise RuntimeError(f"Probe returned {process.returncode} at {n} staves")
        message = (work/"result").read_text().strip()
        assert "PASS revision 2, 8 measures" in message, message
        source = ET.parse(score)
        edited = ET.parse(work/"probe.musicxml")
        assert len(edited.findall("part")) == n
        assert all(len(p.findall("measure")) == 8 for p in edited.findall("part"))
        assert len(source.findall(".//pitch")) == len(edited.findall(".//pitch"))
        assert edited.findtext(".//pitch/step") == "G" and edited.findtext(".//pitch/octave") == "4"
        svg = ET.parse(work/"probe.svg").getroot()
        assert svg.tag.endswith("svg") and svg.find(".//{*}path") is not None
        cpu = usage.ru_utime + usage.ru_stime
        print(json.dumps(dict(staves=n, wallMs=round(1000*elapsed), cpuMs=round(1000*cpu),
                              cpuPercent=round(100*cpu/elapsed), peakMiB=round(usage.ru_maxrss/1024, 1),
                              firstPage=svg.get("viewBox"), result=message)), flush=True)
