import struct, sys
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import textures
MAGIC=0x50414D47
def rgb(r,g,b,a=255): return (a<<24)|(b<<16)|(g<<8)|r
def op(cmd,a=0,b=0,v=(),extra=0):
    v=list(v)+[0.0]*(6-len(v))
    return struct.pack("<BBH6fI",cmd,a,b,*v,extra&0xffffffff)
def write(scenes, tex=None, path='MAPS_DBG.BIN'):
    if tex is None: tex = textures.tex_entries()
    hdr=struct.pack("<6I",MAGIC,5,len(scenes),sum(len(s) for s in scenes),0,len(tex))
    dirs=b''; body=b''; start=0
    for s in scenes:
        dirs+=struct.pack("<II",start,len(s)); body+=b''.join(s); start+=len(s)
    data=hdr+dirs+body+b''.join(tex)
    open(path,'wb').write(data); print(len(data))
