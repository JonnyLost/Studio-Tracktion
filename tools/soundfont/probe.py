#!/usr/bin/env python3
"""Offline FluidSynth feasibility probe; no Studio or audio-device dependency."""
import argparse, ctypes as C, ctypes.util, json, math, os, time
from array import array

def run(path, library=None):
    lib=C.CDLL(library or ctypes.util.find_library('fluidsynth') or 'libfluidsynth.so.3')
    P,I,D,F,S=C.c_void_p,C.c_int,C.c_double,C.c_float,C.c_char_p
    def bind(name, result, *args):
        f=getattr(lib,name); f.restype=result; f.argtypes=args; return f
    new_settings=bind('new_fluid_settings',P)
    del_settings=bind('delete_fluid_settings',None,P)
    setint=bind('fluid_settings_setint',I,P,S,I)
    setnum=bind('fluid_settings_setnum',I,P,S,D)
    new_synth=bind('new_fluid_synth',P,P)
    del_synth=bind('delete_fluid_synth',None,P)
    load=bind('fluid_synth_sfload',I,P,S,I)
    getbank=bind('fluid_synth_get_sfont_by_id',P,P,I)
    start=bind('fluid_sfont_iteration_start',None,P)
    nextp=bind('fluid_sfont_iteration_next',P,P)
    name=bind('fluid_preset_get_name',S,P)
    banknum=bind('fluid_preset_get_banknum',I,P)
    prognum=bind('fluid_preset_get_num',I,P)
    select=bind('fluid_synth_program_select',I,P,I,I,I,I)
    on=bind('fluid_synth_noteon',I,P,I,I,I)
    off=bind('fluid_synth_noteoff',I,P,I,I)
    silence=bind('fluid_synth_all_sounds_off',I,P,I)
    render=bind('fluid_synth_write_float',I,P,I,P,I,I,P,I,I)
    cc=bind('fluid_synth_cc',I,P,I,I,I)
    version=bind('fluid_version_str',S)().decode()
    def check(v):
        if v != 0: raise RuntimeError(f'FluidSynth returned {v}')
    settings=new_settings(); synth=None
    if not settings: raise RuntimeError('settings allocation failed')
    try:
        for key,value in [(b'synth.reverb.active',0),(b'synth.chorus.active',0),(b'synth.polyphony',128),(b'synth.midi-channels',16)]:
            check(setint(settings,key,value))
        check(setnum(settings,b'synth.sample-rate',48000.0))
        check(setnum(settings,b'synth.gain',0.2))
        synth=new_synth(settings)
        if not synth: raise RuntimeError('synth allocation failed')
        t=time.perf_counter(); sid=load(synth,os.fsencode(path),0); elapsed=time.perf_counter()-t
        if sid<0: raise RuntimeError('bank load failed')
        font=getbank(synth,sid)
        if not font: raise RuntimeError('bank lookup failed')
        start(font); presets=[]
        while True:
            p=nextp(font)
            if not p: break
            presets.append((banknum(p),prognum(p),name(p).decode(errors='replace')))
        n=48000; buf=(F*(2*n))(); base=C.cast(buf,P)
        def audio(frames):
            check(render(synth,frames,base,0,2,base,1,2))
            return array('f',buf[:2*frames])
        rows=[]
        for bank,program,label in presets:
            channel=9 if bank==128 else 0
            check(silence(synth,channel)); check(select(synth,channel,sid,bank,program))
            notes=(36,38,42) if bank==128 else (48,60,72)
            for note in notes: check(on(synth,channel,note,100))
            samples=audio(n); peak=max(map(abs,samples)); delta=math.sqrt(sum((a-b)**2 for a,b in zip(samples[::2],samples[1::2]))/n)
            rms=math.sqrt(sum(x*x for x in samples)/len(samples))
            for note in notes: off(synth,channel,note)  # one-shot voices may already have ended
            audio(4096); check(silence(synth,channel))
            rows.append(dict(bank=bank,program=program,name=label,peak=peak,rms=rms,lr_difference_rms=delta,finite=all(map(math.isfinite,samples)),audible=peak>1e-6))
        return dict(version=version,rate=48000,load_seconds=elapsed,bank_bytes=os.path.getsize(path),effects='disabled',presets=rows)
    finally:
        if synth: del_synth(synth)
        del_settings(settings)

if __name__=='__main__':
    ap=argparse.ArgumentParser(); ap.add_argument('bank'); ap.add_argument('--library'); args=ap.parse_args()
    result=run(args.bank,args.library); print(json.dumps(result,indent=2))
    if not result['presets'] or not all(p['finite'] and p['audible'] for p in result['presets']): raise SystemExit(1)
