#!/usr/bin/env python3
"""Original standalone FluidSynth demo, not a Studio offline-export acceptance test."""
import ctypes as C, pathlib, wave, struct, argparse
p=argparse.ArgumentParser();p.add_argument('library');p.add_argument('bank');p.add_argument('output');a=p.parse_args()
l=C.CDLL(a.library);P=C.c_void_p;I=C.c_int

def bind(n,r,*args):
 f=getattr(l,n);f.restype=r;f.argtypes=args;return f
settings=bind('new_fluid_settings',P)();setnum=bind('fluid_settings_setnum',I,P,C.c_char_p,C.c_double);setint=bind('fluid_settings_setint',I,P,C.c_char_p,I)
setnum(settings,b'synth.sample-rate',48000);setnum(settings,b'synth.gain',.2);setint(settings,b'synth.reverb.active',0);setint(settings,b'synth.chorus.active',0)
s=bind('new_fluid_synth',P,P)(settings);sf=bind('fluid_synth_sfload',I,P,C.c_char_p,I)(s,a.bank.encode(),0)
select=bind('fluid_synth_program_select',I,P,I,I,I,I);on=bind('fluid_synth_noteon',I,P,I,I,I);off=bind('fluid_synth_all_sounds_off',I,P,I);render=bind('fluid_synth_write_float',I,P,I,P,I,I,P,I,I)
buf=(C.c_float*(48000*2))();audio=bytearray()
for bank,program in [(0,0),(0,1),(0,2),(128,0)]:
 assert select(s,0,sf,bank,program)==0
 for n in [48,60,67]:on(s,0,n,100)
 render(s,48000,buf,0,2,buf,1,2)
 audio.extend(struct.pack('<'+'h'*len(buf),*(int(max(-1,min(1,x))*32767) for x in buf)))
 off(s,0)
with wave.open(a.output,'wb') as w:w.setnchannels(2);w.setsampwidth(2);w.setframerate(48000);w.writeframes(audio)
bind('delete_fluid_synth',None,P)(s);bind('delete_fluid_settings',None,P)(settings)
