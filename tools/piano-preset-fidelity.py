#!/usr/bin/env python3
"""Audit converted piano presets or apply reviewed envelope fields to a new copy."""
# SPDX-License-Identifier: GPL-3.0-or-later
import argparse
from array import array
from collections import Counter
from functools import lru_cache
import hashlib
import json
import math
import os
from pathlib import Path
import tempfile
import sys
import wave
import xml.etree.ElementTree as ET

SHAPES = ("sfzAttackShape", "sfzDecayShape", "sfzReleaseShape")
CONTROLS = ("sfzPianoControls", "sfzPianoRelease", "sfzPianoCrossfadeDepth")
TIMES = ("sfzAttack", "sfzHold", "sfzDecay", "sfzSustain", "sfzRelease")
MAPPING = ("folder", "root", "low", "high", "soft", "hard", "start", "end",
           "loop", "loopStart", "loopEnd", "oneShot", "group", "sequenceLength",
           "sequencePosition")


def preset(path):
    if path.stat().st_size > 64 * 1024 * 1024:
        raise ValueError("Preset exceeds 64 MiB")
    root = ET.parse(path).getroot()
    if root.tag != "STUDIO_SAMPLER" or not root.findall("ZONE"):
        raise ValueError(f"{path.name} is not a populated Studio preset")
    return root


def wav_path(zone, directory):
    relative = zone.get("relative")
    recording = directory / relative if relative else Path(zone.attrib["file"])
    return recording.resolve(strict=True)


@lru_cache(maxsize=8192)
def file_sha(path):
    digest = hashlib.sha256()
    with path.open("rb") as source:
        for chunk in iter(lambda: source.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


@lru_cache(maxsize=8192)
def decoded_sha(path):
    """Hash little-endian decoded samples at a canonical signed 32 bits."""
    with wave.open(str(path), "rb") as source:
        width = source.getsampwidth()
        if not 1 <= width <= 4:
            raise ValueError("Expected integer PCM WAV")
        meta = (source.getnchannels(), source.getframerate(), source.getnframes())
        digest = hashlib.sha256(repr(meta).encode())
        for chunk in iter(lambda: source.readframes(16384), b""):
            if width == 1:
                pcm = array("i", ((sample - 128) << 24 for sample in chunk))
            elif width == 2:
                narrow = array("h")
                narrow.frombytes(chunk)
                if sys.byteorder != "little":
                    narrow.byteswap()
                pcm = array("i", (sample << 16 for sample in narrow))
            elif width == 3:
                padded = bytearray(len(chunk) * 4 // 3)
                padded[1::4], padded[2::4], padded[3::4] = chunk[::3], chunk[1::3], chunk[2::3]
                digest.update(padded)
                continue
            else:
                digest.update(chunk)
                continue
            if sys.byteorder != "little":
                pcm.byteswap()
            digest.update(pcm.tobytes())
    return digest.hexdigest()



def zone_key(zone):
    return tuple(zone.get(key, "0") for key in MAPPING)


def groups(root):
    return {g.get("id"): {k: v for k, v in g.attrib.items() if k not in ("name", "mute", "solo")}
            for g in root.findall("GROUP")}


def audit(path):
    root = preset(path)
    zones = root.findall("ZONE")
    cohort_counts = Counter(z.get("folder", "0") for z in zones)
    envelopes = {}
    for folder in sorted(cohort_counts, key=int):
        values = Counter(tuple(z.get(field, "0") for field in TIMES + SHAPES)
                         for z in zones if z.get("folder", "0") == folder)
        envelopes[folder] = [{"regions": count, **dict(zip(TIMES + SHAPES, key))}
                             for key, count in values.most_common()]
    return {"name": root.get("name"), "schema": root.get("version"),
            "source_id": root.get("sourceInstrument"), "preset_sha256": file_sha(path.resolve()),
            "piano_mode": root.get("pedalMode", "0"), "gain_db": root.get("gain"),
            "recording_references": len({z.get("relative") or z.get("file") for z in zones}),
            "groups": groups(root), "regions_by_group": cohort_counts, "envelopes": envelopes}


def repair(original_path, report_path, output):
    original = preset(original_path)
    original_id = original.get("sourceInstrument")
    report = ET.parse(report_path).getroot()
    if (report.tag != "STUDIO_P11_PIANO_REPORT" or report.get("state") != "review-complete"
            or not original_id or int(original.get("version", "0")) > 21):
        raise ValueError("Choose an existing GPO5 preset and a completed P1.1 envelope review")
    matches = [item for item in report.findall("./PROGRAMS/PROGRAM")
               if item.get("id") == original_id and item.get("status") == "review-candidate"]
    if len(matches) != 1:
        raise ValueError("Review does not contain exactly one verified candidate for this preset")
    row = matches[0]
    name = row.attrib["preset"]
    if Path(name).name != name:
        raise ValueError("Invalid candidate path in review")
    candidate_path = report_path.parent / name
    if file_sha(candidate_path.resolve()) != row.get("presetSha256"):
        raise ValueError("Candidate checksum changed since review")
    candidate = preset(candidate_path)
    if (candidate.get("version") != "21" or candidate.get("sourceInstrument") != original_id
            or groups(original) != groups(candidate)):
        raise ValueError("Original and reviewed group programming differ")
    reviewed = {zone_key(z): z for z in candidate.findall("ZONE")}
    old_zones = original.findall("ZONE")
    if (len(reviewed) != len(old_zones) or len({zone_key(z) for z in old_zones}) != len(old_zones)
            or any(zone_key(z) not in reviewed for z in old_zones)):
        raise ValueError("The preset has different or ambiguous zone mappings")
    changed = 0
    for zone in old_zones:
        source = reviewed[zone_key(zone)]
        existing_wav = wav_path(zone, original_path.parent)
        reviewed_wav = wav_path(source, candidate_path.parent)
        if file_sha(existing_wav) != file_sha(reviewed_wav):
            raise ValueError(f"Recording differs from review for key {zone.get('root')}")
        for field in SHAPES:
            if field in zone.attrib:
                raise ValueError("Preset already has authored shapes. Open it directly or use the original backup.")
            if field in source.attrib:
                shape = float(source.attrib[field])
                if not math.isfinite(shape) or abs(shape) > 25:
                    raise ValueError("Invalid reviewed envelope shape")
                zone.set(field, source.attrib[field])
                changed += int(shape != 0)
        for field in CONTROLS:
            if field in source.attrib:
                zone.set(field, source.attrib[field])
        # Only lift the old translator's cap. Keep any other user duration.
        if (float(zone.get("sfzDecay", "0")) == 100 and float(source.get("sfzDecay", "0")) > 100
                and "sfzDecayShape" in source.attrib):
            zone.set("sfzDecay", source.attrib["sfzDecay"])
        zone.attrib.pop("relative", None)
        zone.set("file", str(existing_wav))
    if not changed:
        raise ValueError("Review supplied no shaped stages")
    if "pianoDecayTimes" in candidate.attrib:
        original.set("pianoDecayTimes", candidate.attrib["pianoDecayTimes"])
    original.set("version", "21")
    with tempfile.NamedTemporaryFile(dir=output.parent) as temp:
        ET.ElementTree(original).write(temp, encoding="utf-8", xml_declaration=True)
        temp.flush()
        os.link(temp.name, output)  # Atomic creation. The existing preset and any output file are preserved.
    print(f"{output.name}: {changed} shaped stages across {len(old_zones)} verified regions")


def compare(first, second):
    def signatures(path):
        root = preset(path)
        by_recording = Counter()
        by_mapping = Counter()
        group_metadata = groups(root)
        for zone in root.findall("ZONE"):
            pcm = decoded_sha(wav_path(zone, path.parent))
            by_recording[pcm] += 1
            group = group_metadata.get(zone.get("folder"), {})
            programming = tuple(sorted((k, v) for k, v in zone.attrib.items() if k not in ("file", "relative", "folder")))
            by_mapping[(pcm, programming, tuple(sorted(group.items())))] += 1
        return by_recording, by_mapping
    a, a_mapping = signatures(first)
    b, b_mapping = signatures(second)
    return {"first": first.name, "second": second.name, "shared_recordings": len(a & b),
            "first_recordings": len(a), "second_recordings": len(b),
            "identical_recording_and_zone_programming": sum((a_mapping & b_mapping).values()),
            "first_regions": sum(a.values()), "second_regions": sum(b.values())}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="operation", required=True)
    sub.add_parser("audit").add_argument("preset", type=Path)
    edit = sub.add_parser("repair")
    edit.add_argument("original", type=Path)
    edit.add_argument("review_report", type=Path)
    edit.add_argument("output", type=Path)
    match = sub.add_parser("compare")
    match.add_argument("first", type=Path)
    match.add_argument("second", type=Path)
    args = parser.parse_args()
    try:
        if args.operation == "repair":
            repair(args.original, args.review_report, args.output)
        elif args.operation == "audit":
            print(json.dumps(audit(args.preset), indent=2))
        else:
            print(json.dumps(compare(args.first, args.second), indent=2))
    except (OSError, ValueError, KeyError, ET.ParseError, wave.Error) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
