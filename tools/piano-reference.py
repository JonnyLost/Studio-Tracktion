#!/usr/bin/env python3
"""Generate identical MIDI for ARIA and Studio, or measure a rendered WAV."""
# SPDX-License-Identifier: GPL-3.0-or-later
import argparse
from array import array
import json
import math
from pathlib import Path
import struct
import sys
import wave


def variable_number(number):
    encoded = [number & 127]
    while number >= 128:
        number >>= 7
        encoded.insert(0, 128 | (number & 127))
    return bytes(encoded)


def generate(directory):
    directory.mkdir()
    events = [(0, b"\xff\x51\x03\x0f\x42\x40"), (0, bytes([0xb0, 64, 0]))]
    isolated = []
    frame = 500   # 1,000 PPQ at 60 BPM gives one tick per millisecond.

    def note(start, end, key, velocity):
        events.extend(((start, bytes([0x90, key, velocity])), (end, bytes([0x80, key, 0]))))

    def pedal(at, value):
        events.append((at, bytes([0xb0, 64, value])))

    for key in (36, 60, 84):
        for velocity in (40, 104, 127):
            for duration in (80, 350, 1400):
                off = frame + duration
                finish = off + 4250
                note(frame, off, key, velocity)
                isolated.append({"key": key, "velocity": velocity, "on_ms": frame,
                                 "off_ms": off, "measure_to_ms": finish})
                frame = finish + 250

    pedal(frame, 127)
    for count in range(50):
        at = frame + 150 + count * 97
        note(at, at + 55, 60, 84 + count % 12)
    pedal(frame + 5200, 0)
    frame += 8000

    pedal(frame, 127)
    for key in (36, 48, 55, 60, 64, 67):
        note(frame + 150, frame + (2500 if key == 67 else 550), key, 118)
    pedal(frame + 900, 0)
    pedal(frame + 1050, 127)
    pedal(frame + 1900, 0)
    for key in (48, 55, 60, 64, 67, 72):
        note(frame + 5000, frame + 5420, key, 127)
    finish = frame + 10000

    track = bytearray()
    last = 0
    for time, data in sorted(events, key=lambda event: event[0]):
        track += variable_number(time - last) + data
        last = time
    track += variable_number(finish - last) + b"\xff\x2f\x00"
    midi = b"MThd" + struct.pack(">IHHH", 6, 0, 1, 1000) + b"MTrk" + struct.pack(">I", len(track)) + track
    (directory / "Piano Fidelity Acceptance.mid").write_bytes(midi)
    (directory / "notes.json").write_text(json.dumps({"isolated_notes": isolated, "end_ms": finish}, indent=2) + "\n")


def pcm_values(raw, width):
    if width == 3:
        raw = bytearray(raw)
        raw = b"".join(bytes((0, raw[i], raw[i + 1], raw[i + 2])) for i in range(0, len(raw), 3))
        width = 4
    pcm = array("h" if width == 2 else "i")
    pcm.frombytes(raw)
    if sys.byteorder != "little":
        pcm.byteswap()
    return pcm, float(1 << (width * 8 - 1))


def dbfs(value):
    return round(20 * math.log10(value), 3) if value > 0 else None


def measure(wav_path, notes_path, offset_ms):
    events = json.loads(notes_path.read_text())["isolated_notes"]
    with wave.open(str(wav_path), "rb") as wav:
        rate, channels, width = wav.getframerate(), wav.getnchannels(), wav.getsampwidth()
        if width not in (2, 3, 4):
            raise ValueError("Export signed integer PCM WAV at 16, 24 or 32 bits")
        report = {"file": wav_path.name, "sample_rate": rate, "channels": channels,
                  "alignment_offset_ms": offset_ms, "notes": []}
        for event in events:
            start = round((event["on_ms"] + offset_ms) * rate / 1000)
            release = round((event["off_ms"] + offset_ms) * rate / 1000)
            end = round((event["measure_to_ms"] + offset_ms) * rate / 1000)
            if start < 0 or end > wav.getnframes():
                raise ValueError("Audio does not cover the complete isolated-note sequence")
            wav.setpos(start)
            values, scale = pcm_values(wav.readframes(end - start), width)
            off = (release - start) * channels
            strike = values[:off]
            peak = max(map(abs, strike)) / scale
            rms = math.sqrt(sum(x * x for x in strike) / len(strike)) / scale
            tail = values[off:]
            bucket = max(1, round(rate * .01)) * channels
            windows = [math.sqrt(sum(x * x for x in tail[i:i + bucket]) / len(tail[i:i + bucket])) / scale
                       for i in range(0, len(tail), bucket)]
            def below(ratio):
                if peak <= 0:
                    return None
                last_loud = max((i for i, level in enumerate(windows) if level > peak * ratio), default=-1)
                return (last_loud + 1) * 10 if last_loud + 1 < len(windows) else None

            onset = next((i for i, sample in enumerate(strike) if peak > 0 and abs(sample) >= peak * scale * .1), None)
            report["notes"].append({**event, "peak_dbfs": dbfs(peak), "rms_dbfs": dbfs(rms),
                "attack_to_minus_20_db_ms": round(onset // channels * 1000 / rate, 2) if onset is not None else None,
                "tail_to_minus_20_db_ms": below(.1), "tail_to_minus_40_db_ms": below(.01),
                "tail_rms_dbfs": dbfs(math.sqrt(sum(x * x for x in tail) / len(tail)) / scale),
                "samples_at_full_scale": sum(abs(x) >= scale - 1 for x in values)})
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="operation", required=True)
    sub.add_parser("make").add_argument("directory", type=Path)
    capture = sub.add_parser("measure")
    capture.add_argument("wav", type=Path)
    capture.add_argument("notes", type=Path)
    capture.add_argument("--offset-ms", type=float, default=0)
    args = parser.parse_args()
    try:
        if args.operation == "make":
            generate(args.directory)
        else:
            print(json.dumps(measure(args.wav, args.notes, args.offset_ms), indent=2))
    except (OSError, ValueError, wave.Error) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
