# 程序化生成两张包内纹理（给 MAPS.BIN v5 用）
# T0: 64x64 PSM5650 径向渐变（亮青->深蓝）
# T1: 64x64 PSM_T8 棋盘索引图 + 256 项 8888 调色板（红->紫->蓝）
import struct, math
GU_PSM_5650 = 2
GU_PSM_T8   = 5

def tex5650(w=64, h=64):
    d = bytearray(w*h*2)
    for y in range(h):
        for x in range(w):
            dx = (x - w*0.5)/(w*0.5); dy = (y - h*0.5)/(h*0.5)
            r = max(0.0, 1.0 - math.sqrt(dx*dx+dy*dy))
            R = int(255*(0.05+0.55*(1.0-r)))
            G = int(255*(0.35+0.65*r))
            B = int(255*(0.55+0.45*(1.0-r*r)))
            c = ((R>>3)<<11)|((G>>2)<<5)|(B>>3)
            struct.pack_into("<H", d, (y*w+x)*2, c)
    return bytes(d)

def tex_t8(w=64, h=64):
    d = bytearray(w*h)
    for y in range(h):
        for x in range(w):
            d[y*w+x] = int(x*255.0/(w-1))   # 整条 0..255 索引斜坡：只装了 64 项就会看出断层
    return bytes(d)

def clut256():
    out = bytearray(256*4)
    for i in range(256):
        t = i/255.0
        R = int(255*(1.0-t)); G = int(255*(0.9*math.sin(t*3.1416))); B = int(255*t)
        A = 255
        struct.pack_into("<I", out, i*4, (A<<24)|(B<<16)|(G<<8)|R)   # ABGR8888
    return bytes(out)

def tex_entries():
    a = tex5650(); b = tex_t8(); c = clut256()
    # 头 12B: w,h,psm,clutN,pad,bytes  -> "<HHBBHI"
    e0 = struct.pack("<HHBBHI", 64, 64, GU_PSM_5650, 0, 0, len(a)) + a
    e1 = struct.pack("<HHBBHI", 64, 64, GU_PSM_T8, 0, 0, len(b)) + b + c   # clutN=0 => T8 256 项
    return [e0, e1]
