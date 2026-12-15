"""Inspect the experimental Intel GitHub Actions artifact without launching Studio."""
import argparse
import hashlib
import io
from pathlib import Path
import plistlib
import struct
import zipfile

p = argparse.ArgumentParser(description=__doc__)
p.add_argument("artifact", type=Path)
p.add_argument("--engine", type=Path, help="Optional known engine.js from the pinned staging script")
args = p.parse_args()
contents = args.artifact.read_bytes()


def sha(data):
    return hashlib.sha256(data).hexdigest()


with zipfile.ZipFile(io.BytesIO(contents)) as archive:
    assert archive.testzip() is None
    binary = archive.read("Studio-Notation-Intel.zip")
    print("Artifact SHA256", sha(contents))
    print("Application ZIP SHA256", sha(binary))
    with (zipfile.ZipFile(io.BytesIO(binary)) as app,
          zipfile.ZipFile(io.BytesIO(archive.read("Studio-source.zip"))) as source):
        assert app.testzip() is None and source.testzip() is None
        print("Source revision", source.comment.decode("ascii"))
        resources = "Studio.app/Contents/Resources/Notation/"
        for file in (("index.html", "style.css", "score.js", "editor.js", "publish.py") +
                (("interaction.js",) if "notation/interaction.js" in source.namelist() else ())):
            original = "tools/notation/publish.py" if file=="publish.py" else "notation/"+file
            assert app.read(resources+file) == source.read(original), file
        if b"BravuraText.otf" in source.read("notation/stage.py"):
            font = app.read(resources+"BravuraText.otf")
            assert sha(font) == "bd5b1d0a43853e32eaa0851afe9a37e5967f88153270225890c32ae73d2a4942"
            assert app.read(resources+"Bravura-OFL.txt") == source.read("notation/Bravura-OFL.txt")
            print("PASS pinned Bravura Text and matching OFL license")
        engine = app.read(resources+"engine.js")
        assert len(engine) > 0
        print("Offline engine SHA256", sha(engine))
        if args.engine:
            assert args.engine.read_bytes() == engine
        base = "Studio.app/Contents/"
        bundle = plistlib.loads(app.read(base+"Info.plist"))
        assert bundle["CFBundleIdentifier"] == "org.studioproject.tracktion.notation-experiment"
        executable = app.read(base+"MacOS/Studio")
        magic, cpu, _, _, commands = struct.unpack_from("<5I",executable)
        assert (magic, cpu) == (0xfeedfacf,0x01000007), "Expected a thin x86_64 Mach-O"
        offset, target = 32, None
        for _ in range(commands):
            command, length = struct.unpack_from("<2I",executable,offset)
            assert length >= 8
            if command == 0x32:
                platform,target = struct.unpack_from("<2I",executable,offset+8)
                assert platform == 1
            offset += length
        assert target == 14<<16
        print("PASS x86_64, macOS 14.0, archive CRCs, bundle identifier and archived resources")
