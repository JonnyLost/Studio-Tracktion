#!/usr/bin/env python3
"""Compare PCM16 stereo standalone WAV with StudioSoundFontReference float output.
Usage: compare-reference.py standalone.wav wrapper.f32
Only compares the initial sustained chord; not full MIDI timing acceptance.
"""
import array,json,math,pathlib,sys,wave
with wave.open(sys.argv[1]) as f:
    assert (f.getnchannels(),f.getsampwidth(),f.getframerate())==(2,2,48000)
    reference=array.array('h',f.readframes(48000))
wrapper=array.array('f');wrapper.frombytes(pathlib.Path(sys.argv[2]).read_bytes())
reference=[x/32768 for x in reference];n=40000
assert len(wrapper)>=n and len(reference)>=n+256
errors=[]
for shift in range(129):
    error=math.sqrt(sum((x-y)**2 for x,y in zip(wrapper[:n],reference[shift*2:shift*2+n]))/n)
    errors.append((error,shift))
error,shift=min(errors)
print(json.dumps(dict(aligned_rms_error=error,reference_delay_frames=shift,compared_frames=n//2),indent=2))
if not math.isfinite(error) or error>4e-5:raise SystemExit(1)
