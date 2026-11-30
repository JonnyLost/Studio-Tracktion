#!/usr/bin/env python3
"""Generate original mathematical-wave SoundFonts. No third-party recordings.
Generated audio and banks are CC0-1.0. Generator code: GPL-3.0-or-later.
"""
import math, struct as s, pathlib, argparse, ctypes as C, ctypes.util

def word(*v): return s.pack('<'+'H'*len(v),*(x&65535 for x in v))
def chunk(tag,b): return tag.encode()+s.pack('<I',len(b))+b+(b'\0' if len(b)%2 else b'')
def group(kind,*parts): return chunk('LIST',kind.encode()+b''.join(parts))
def name(t): return t.encode()[:19].ljust(20,b'\0')
def ogg(samples):
    lib=C.CDLL(ctypes.util.find_library('sndfile') or 'libsndfile.so.1')
    class Info(C.Structure): _fields_=[('frames',C.c_int64),('rate',C.c_int),('channels',C.c_int),('format',C.c_int),('sections',C.c_int),('seekable',C.c_int)]
    import tempfile,os
    fd,path=tempfile.mkstemp(suffix='.ogg');os.close(fd)
    lib.sf_open.argtypes=[C.c_char_p,C.c_int,C.POINTER(Info)];lib.sf_open.restype=C.c_void_p
    lib.sf_write_short.argtypes=[C.c_void_p,C.POINTER(C.c_short),C.c_int64];lib.sf_write_short.restype=C.c_int64
    lib.sf_close.argtypes=[C.c_void_p]
    info=Info(0,48000,1,0x200060,0,0);f=lib.sf_open(os.fsencode(path),0x20,C.byref(info))
    if not f:raise RuntimeError('Vorbis encoder unavailable')
    buf=(C.c_short*len(samples))(*samples);assert lib.sf_write_short(f,buf,len(samples))==len(samples);lib.sf_close(f)
    data=pathlib.Path(path).read_bytes();os.unlink(path);return data

def make(compressed=False):
    pcm=b'';sh=b'';frames=4800
    for i in range(4):
        values=[int(12000*math.sin(2*math.pi*(220 if i in (0,2) else 330)*t/48000)) for t in range(frames)]
        data=ogg(values) if compressed else s.pack('<'+'h'*frames,*values)+b'\0'*92
        start=len(pcm) if compressed else len(pcm)//2;end=start+(len(data) if compressed else frames)
        # Samples 2/3 form a linked pair; right=2, left=4.
        typ=1 if i<2 else (4 if i==2 else 2)
        sh+=name('Wave '+str(i))+s.pack('<IIIIIBbHH',start,end,0 if compressed else start,frames if compressed else end,48000,60,0,3 if i==2 else 2 if i==3 else 0,typ|(16 if compressed else 0))
        pcm+=data
    sh+=name('EOS')+b'\0'*26
    presets=[('Mono loop',0,0,[(0,127,0,0)]),('Stereo linked',0,1,[(0,127,2,-500),(0,127,3,500)]),('Velocity layers',0,2,[(0,63,0,0),(64,127,1,0)]),('Envelope',0,3,[(0,127,0,0)]),('Filter',0,4,[(0,127,0,0)]),('Exclusive',0,5,[(0,127,0,0)]),('Other bank',1,0,[(0,127,1,0)]),('Percussion',128,0,[(0,127,0,0)])]
    ph=pb=pg=ins=ib=ig=im=b'';bag=gen=mod=0
    for index,(label,bank,program,zones) in enumerate(presets):
        ph+=name(label)+word(program,bank,index)+b'\0'*12;pb+=word(index,0);pg+=word(41,index)
        ins+=name(label)+word(bag)
        for lo,hi,sample,pan in zones:
            ib+=word(gen,mod);bag+=1
            if label=='Filter':
                im+=word(0x82,48,960,0,0);mod+=1
            gens=[(43,36|(96<<8)),(44,lo|(hi<<8)),(17,pan),(54,1)]
            if label=='Envelope':gens += [(34,-2400),(38,-1200)]
            if label=='Filter':gens += [(8,7000),(10,2400)]
            if label=='Exclusive':gens += [(57,1)]
            gens += [(53,sample)];gen+=len(gens)
            for op,v in gens:ig+=word(op,v)
    ph+=name('EOP')+word(0,0,len(presets))+b'\0'*12;pb+=word(len(presets),0);pg+=b'\0'*4
    ins+=name('EOI')+word(bag);ib+=word(gen,mod);ig+=b'\0'*4;im+=b'\0'*10
    info=group('INFO',chunk('ifil',word(3 if compressed else 2,1)),chunk('isng',b'EMU8000\0'),chunk('INAM',b'Studio original fixtures\0\0'),chunk('ICOP',b'CC0-1.0 mathematical waves\0\0'))
    pd=group('pdta',*[chunk(tag,data) for tag,data in [('phdr',ph),('pbag',pb),('pmod',b'\0'*10),('pgen',pg),('inst',ins),('ibag',ib),('imod',im),('igen',ig),('shdr',sh)]])
    return chunk('RIFF',b'sfbk'+info+group('sdta',chunk('smpl',pcm))+pd)
if __name__=='__main__':
    a=argparse.ArgumentParser();a.add_argument('directory');args=a.parse_args();d=pathlib.Path(args.directory);d.mkdir(parents=True,exist_ok=True)
    (d/'original.sf2').write_bytes(make());(d/'original.sf3').write_bytes(make(True));(d/'invalid.sf2').write_bytes(b'RIFF\xff\xff\xff\xffsfbkbroken')
