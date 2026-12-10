#!/usr/bin/env python3
# maps.bin v2 汇编器：把"场景 = 一串 GE 指令"写成二进制
# EBOOT 侧是解释器（src/scenes.c 末尾整块），这里只负责把脚本编出来
import struct, os, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC  = os.path.join(ROOT, "src")
OUTDIR = os.path.join(ROOT, "build")
os.makedirs(OUTDIR, exist_ok=True)
sys.path.insert(0, os.path.join(ROOT, "tools"))

MAGIC = 0x50414D47  # 'GMAP'

# ---- 指令号（跟 scenes.c 里的 #define 一致） ----
END, MATID, TRANS, ROTX, ROTY, ROTZ, SCALE, PUSH, POP = 0, 1, 2, 3, 4, 5, 6, 7, 8
PIVOT, LMASK, LDIR, LHUE, C1, GUON, GUOFF, BLEND, DEPTHF = 9, 10, 11, 12, 13, 14, 15, 16, 17
FOG, TEX, DRAW, LINE, CALL = 18, 19, 20, 21, 22
# v3 补全的 GE 全集指令（EBOOT 只当状态机）
BLENDM, DEPTHM, ALPHAF, CTEST, FACE, SCISSOR, PROJ = 23, 24, 25, 26, 27, 28, 29
TXSCL, TXGEN, TXFUNC, LCOL, VBDRAW, TURN, GRID = 30, 31, 32, 33, 34, 35, 36

# GU 状态编号（脚本里用的那份对照表）
G_TEX, G_LIGHT, G_CULL, G_DEPTH, G_BLEND, G_FOG, G_ALPHA = 0, 1, 2, 3, 4, 5, 6

# DRAW 模型编号
DM_SPHERE, DM_CUBE, DM_TORUS, DM_PATCH, DM_FLOOR, DM_RING = 0, 1, 2, 3, 4, 5

def op(cmd, a=0, b=0, v=(), extra=0, flags=0):
    v = list(v) + [0.0] * (6 - len(v))
    return (cmd, a, b, flags, v, extra)

def pack_op(o):
    return struct.pack("<BBH6fI", o[0], o[1], o[2], *(o[4][:6]), o[5] & 0xFFFFFFFF)

def rgb(r, g, b, a=255):
    # ABGR8888
    return (a << 24) | (b << 16) | (g << 8) | r

def scene(name, desc, bg, ops):
    return (name, desc, bg, [pack_op(o) for o in ops])

SC = []

def add(name, desc, bg, ops):
    if i == 0:          # CLEAR 是纯 2D 的显示通路测试场景，不要地面网格
        ops = [op(GRID, a=0)] + ops
    SC.append(scene(name, desc, bg, ops))

# ---- 先把 EBOOT 里留下的那批 C 渲染器登记成 OC_CALL 条目 ----
import re
# EBOOT 侧渲染器表现在是 scenes_keep.inc（只含 KEEP 的渲染器，KEEP 顺序），
# 本脚本照它的顺序发 OC_CALL 下标，两边必须同源
L = open(os.path.join(SRC, 'scenes_keep.inc')).read().split('\n')
rows = []
for l in L:
    if not l.strip().startswith('{'):
        continue
    m = re.match(r'\s*\{ *"([^"]*)" *, *"([^"]*)" *, *([A-Za-z0-9_]+) *, *0x([0-9A-Fa-f]{8})u', l)
    if m:
        rows.append(m.groups())
BUILTIN = len(rows)
for i, (nm, ds, fn, bg) in enumerate(rows):
    add(nm, ds, int(bg, 16), [op(CALL, a=i), op(END)])
print('builtin rows', BUILTIN)

# 1) 三灯三球：矩阵 + 灯 + 球
add("TRI LIT", "three dir lights, three spheres", rgb(2, 4, 10),
    [op(PIVOT, v=[0, 0, -4.2, 2.4]),
     op(LMASK, b=3),
     op(GUOFF, b=G_TEX), op(GUON, b=G_LIGHT),
     op(LDIR, a=0, v=[-0.8, 0.2, 0.6]), op(LHUE, a=0, v=[0.0, 255]),
     op(LDIR, a=1, v=[0.8, 0.2, 0.6]),  op(LHUE, a=1, v=[0.33, 255]),
     op(LDIR, a=2, v=[0, -0.9, 0.6]),   op(LHUE, a=2, v=[0.66, 255]),
     op(MATID), op(TRANS, v=[-1.9, 0, -4.2]), op(SCALE, v=[1.0, 1.0, 1.0]),
     op(LMASK, b=1), op(GUON, b=G_LIGHT), op(DRAW, a=DM_SPHERE),
     op(MATID), op(TRANS, v=[0, 0, -4.2]), op(LMASK, b=2), op(DRAW, a=DM_SPHERE),
     op(MATID), op(TRANS, v=[1.9, 0, -4.2]), op(LMASK, b=4), op(DRAW, a=DM_SPHERE),
     op(GUON, b=G_CULL), op(END)])

# 2) 矩阵栈：一个模型画一排
stack_ops = [op(PIVOT, v=[0, 0, -5.0, 3.6]),
             op(LMASK, b=1), op(LDIR, a=0, v=[0.5, 0.4, 0.7]),
             op(LHUE, a=0, v=[0.10, 255]), op(GUON, b=G_LIGHT), op(GUOFF, b=G_TEX)]
for i in range(6):
    stack_ops.append(op(PUSH))
    stack_ops.append(op(MATID))
    stack_ops.append(op(TRANS, v=[-2.75 + i * 1.1, 0, -5.0]))
    stack_ops.append(op(ROTY, v=[i * 0.5]))
    stack_ops.append(op(ROTX, v=[0.3]))
    stack_ops.append(op(SCALE, v=[0.55, 0.55, 0.55]))
    stack_ops.append(op(DRAW, a=DM_CUBE))
    stack_ops.append(op(POP))
stack_ops += [op(END)]
add("STACK 6", "matrix push pop, six cubes", rgb(3, 5, 9), stack_ops)

# 3) 细分曲面（参数在指令里）
add("PATCH RIDGE", "hw tess patch, param morph", rgb(4, 4, 12),
    [op(PIVOT, v=[0, 0, -4.5, 2.2]),
     op(DRAW, a=DM_PATCH, v=[1.6, 2.5, -0.62, 0.15, 0.055, -4.5]),
     op(END)])

add("PATCH SHELL", "hw tess patch, wide shell", rgb(5, 3, 12),
    [op(PIVOT, v=[0, 0, -4.6, 2.3]),
     op(DRAW, a=DM_PATCH, v=[2.6, 3.0, -0.55, 0.50, 0.045, -4.6]),
     op(END)])

# 4) 纹理光斑地面（C1 顶点色 + 纹理矩阵滑动）
add("FLOOR POOL", "tex matrix light pool", rgb(3, 6, 10),
    [op(PIVOT, v=[0, 1.1, -5.2, 3.4]),
     op(C1, v=[255, 240, 210, 255]),
     op(TEX, v=[0]),
     op(DRAW, a=DM_FLOOR, v=[8.0, -0.85, 0.30]),
     op(END)])

# 5) 一圈叠起来的环（每环换色）
ring_ops = [op(PIVOT, v=[0, 0, -5.6, 3.0]), op(GUOFF, b=G_LIGHT), op(GUOFF, b=G_TEX)]
for i in range(6):
    ring_ops.append(op(DRAW, a=DM_RING, v=[0.55 + i * 0.19, -5.2, i * 0.09, -1.05 + i * 0.42]))
ring_ops += [op(END)]
add("RING STACK", "six rings, hue ladder", rgb(8, 4, 10), ring_ops)

# 6-8) 线带：李萨如 / 双螺旋 / 渐开螺旋
add("LINE LISS", "lissajous 3:2:5 ribbon", rgb(4, 4, 10),
    [op(PIVOT, v=[0, 0, -4.6, 1.9]), op(LINE, a=0, v=[3, 2, 5, 1.6, -4.6, 0.02]), op(END)])
add("LINE HELIX", "double helix streams", rgb(5, 8, 6),
    [op(PIVOT, v=[0, 0, -4.6, 2.1]), op(LINE, a=1, v=[1.0, 4.0, 0.0, 1.7, -4.0, 0.10]), op(END)])
add("LINE SPIRAL", "involute spiral", rgb(6, 6, 4),
    [op(PIVOT, v=[0, 0, -4.6, 1.7]), op(LINE, a=2, v=[1.0, 0.0, 0.0, 0.55, -4.0, 0.55]), op(END)])

# 9) 绕圈摆的立方体（push/pop 摆位）
circ = [op(PIVOT, v=[0, 0, -4.6, 2.6]), op(LMASK, b=0),
        op(LDIR, a=0, v=[0.5, 0.7, 0.6]), op(LHUE, a=0, v=[0.11, 255]),
        op(GUON, b=G_LIGHT), op(GUOFF, b=G_TEX)]
for i in range(8):
    import math
    th = i * math.pi / 4.0
    circ.append(op(PUSH))
    circ.append(op(MATID))
    circ.append(op(TRANS, v=[2.0 * math.cos(th), 0.9 * math.sin(th * 2), -5.6 + 2.0 * math.sin(th)]))
    circ.append(op(ROTY, v=[th]))
    circ.append(op(SCALE, v=[0.62, 0.62, 0.62]))
    circ.append(op(DRAW, a=DM_CUBE))
    circ.append(op(POP))
circ += [op(END)]
add("CUBE CIRCLE", "eight cubes on a circle", rgb(6, 8, 12), circ)

# 10) 雾里的纵深排
fogops = [op(PIVOT, v=[0, 0, -5.8, 4.8]), op(LMASK, b=1),
          op(LDIR, a=0, v=[0.3, 0.6, 0.7]), op(LHUE, a=0, v=[0.05, 255]),
          op(GUON, b=G_LIGHT), op(GUOFF, b=G_TEX),
          op(GUON, b=G_FOG),
          op(FOG, v=[3.5, 13.0], extra=rgb(0x30, 0x62, 0xA8))]
for i in range(6):
    fogops.append(op(MATID))
    fogops.append(op(TRANS, v=[(0.85 + i * 0.78) * (1 if i & 1 else -1), 0, -1.4 - i * 0.82]))
    fogops.append(op(SCALE, v=[0.9, 0.9, 0.9]))
    fogops.append(op(DRAW, a=DM_CUBE))
fogops += [op(GUOFF, b=G_FOG), op(END)]
add("FOG ROW", "fog depth over six cubes", rgb(4, 5, 8), fogops)

# 11) 环 + 螺旋：线框部分叠在环里
add("RING WEB", "rings plus spiral inside", rgb(4, 4, 10),
    [op(PIVOT, v=[0, 0, -4.8, 2.6]),
     op(DRAW, a=DM_RING, v=[0.60, -4.9, 0.00, -0.55]),
     op(DRAW, a=DM_RING, v=[0.95, -4.9, 0.12, -0.10]),
     op(DRAW, a=DM_RING, v=[1.30, -4.9, 0.30,  0.35]),
     op(DRAW, a=DM_RING, v=[1.65, -4.9, 0.55,  0.80]),
     op(LINE, a=2, v=[1.0, 0.0, 0.0, 0.42, -4.8, 0.60]),
     op(END)])

# 12) 三灯环面
add("TORUS LIT", "torus, three colored lights", rgb(5, 5, 12),
    [op(PIVOT, v=[0, 0, -4.4, 1.8]),
     op(LMASK, b=3), op(GUON, b=G_LIGHT), op(GUOFF, b=G_TEX),
     op(LDIR, a=0, v=[1.0, 0.2, 0.3]), op(LHUE, a=0, v=[0.98, 255]),
     op(LDIR, a=1, v=[-0.6, 0.7, 0.4]), op(LHUE, a=1, v=[0.35, 255]),
     op(LDIR, a=2, v=[0.2, -0.8, 0.5]), op(LHUE, a=2, v=[0.60, 255]),
     op(MATID), op(TRANS, v=[0, 0, -4.4]), op(ROTX, v=[0.55]),
     op(SCALE, v=[1.05, 1.05, 1.05]), op(DRAW, a=DM_TORUS), op(END)])

# 13) 混搭：曲面 + 环 + 地面光斑
add("MIXED", "patch + ring + floor pool", rgb(3, 4, 9),
    [op(PIVOT, v=[0, 0.4, -4.8, 3.0]),
     op(C1, v=[200, 220, 255, 255]),
     op(DRAW, a=DM_PATCH, v=[1.3, 2.2, -0.75, 0.22, 0.06, -4.8]),
     op(DRAW, a=DM_RING, v=[1.5, -4.8, 0.62]),
     op(TEX), op(DRAW, a=DM_FLOOR, v=[7.0, -1.0, 0.0]),
     op(END)])

# ============================================================
# v3：脚本自带顶点块（EBOOT 只当状态机，加几何不用重编）
# ============================================================
import struct as _st
import math as _m

def _cv(r,g,b,x,y,z):
    return _st.pack("<I3f", 0xFF000000 | (b<<16) | (g<<8) | r, x, y, z)

def _vblob_cube(scale=1.0):
    """12 个三角面、每顶点带色，颜色按面渐变；返回 (顶点块字节, 顶点数)"""
    s = scale
    V = [(-1,-1,-1),(1,-1,-1),(1,1,-1),(-1,1,-1),
         (-1,-1, 1),(1,-1, 1),(1,1, 1),(-1,1, 1)]
    F = [(0,2,1),(0,3,2),(4,5,6),(4,6,7),(0,1,5),(0,5,4),
         (3,7,6),(3,6,2),(0,4,7),(0,7,3),(1,2,6),(1,6,5)]
    cols = [(255,60,60),(255,200,40),(120,255,60),(60,220,255),
            (80,120,255),(200,60,255)]
    out = b""
    for fi,(a,b,c) in enumerate(F):
        r,g,bb = cols[fi % len(cols)]
        for k in (a,b,c):
            x,y,z = V[k]
            out += _cv(r,g,bb, x*s, y*s, z*s)
    return out, 36

_VBCUBE, _VBCUBE_N = _vblob_cube(0.9)
VB = _VBCUBE

# 场景：几何完全来自 bin（无 OC_CALL，EBOOT 不参与任何建模）
_vb_ops = [op(MATID),
           op(TRANS, v=[0, 0, -4.5]),
           op(GUOFF, b=1),                 # 关光照，用顶点色
           op(FACE, a=1),                  # CCW 正面
           op(TURN, a=1, v=[0.02, 0.35]),  # 绕 Y 自转
           op(VBDRAW, a=0, b=3, v=[float(_VBCUBE_N)], extra=0),
           op(END)]

# 场景：几何完全来自 bin（无 OC_CALL，EBOOT 不参与任何建模）
SC.append(("VB CUBE", "vertices straight from maps.bin",
           0xFF101014, [pack_op(o) for o in _vb_ops]))

# 排查单个场景：python3 gen_maps2.py --only 37  -> 输出 maps_dbg.bin（只含该场景）
# 卡上放了 maps_dbg.bin 时 EBOOT 优先读它；配合 SELECT+START 可热重读
import sys
if "--only" in sys.argv:
    k = int(sys.argv[sys.argv.index("--only") + 1])
    SC = [SC[k]]
    OUTNAME = os.path.join(OUTDIR, "maps_dbg.bin")
else:
    OUTNAME = os.path.join(OUTDIR, "maps.bin")


# ---- 只留关键测试场景：每个 GE 特性族各留一支代表作，重复的数学模型一律删掉 ----
KEEP = [
    # 2D / 状态机
    "CLEAR", "PRIMITIVES", "CUBE FLAT", "CULL SPLIT", "DEPTH",
    "BLEND", "SCISSOR", "FOG",
    # 纹理
    "TEXTURE", "FILTER", "MIPMAP", "CLUT", "ALPHA TEST",
    # 光照
    "LIGHT 1", "LIGHT 4", "SPECULAR", "GLOW",
    # 硬件曲面细分
    "BEZIER", "PATCHDIV", "PATCHTER",
    # 混合 / 模板 / 多遍
    "ADDSTACK", "STENCILHOLE", "MULTIPASS",
    # 整屏炫技
    "SYNTHWAVE", "GRIDWAVE", "ENVMAP", "BEAMFAN", "MEGATOR", "CUBEFLD",
    # 指令脚本（证明 bin 能自己建模，不需要 EBOOT 加代码）
    "TRI LIT", "STACK 6", "FOG ROW", "LINE HELIX", "CUBE CIRCLE", "VB CUBE",
]
_old = SC
SC = []
for _k in KEEP:
    for _s in _old:
        if _s[0] == _k:
            SC.append(_s); break

# 场景名/描述统一首字母大写（原来是小写句子的描述看着不整齐）
SC = [(n[:1].upper() + n[1:], d[:1].upper() + d[1:], bg, ops) for (n, d, bg, ops) in SC]

nops = sum(len(s[3]) for s in SC)
# v4：目录项只留 8 B（opStart + opCount），名字/描述/背景色搬到 EBOOT 的
# mapmeta.h（顺序与 KEEP 一一对应）。这样卡上只剩"指令脚本"，
# 元信息在程序里，符合"EBOOT 存参数、bin 只负责调用"的设计。
# v5：头多一个 ntex，文件末尾追加纹理块（包内自带图片，脚本用 OC_TEXFILE 取）
import textures as _tex
TEX = _tex.tex_entries()
head = struct.pack("<6I", MAGIC, 5, len(SC), nops, len(VB), len(TEX))
dirs = b""   # v4 的目录在下面按 opStart/opCount 逐条生成

# 目录里的 opStart/opCount 要算出来
out = []
start = 0
for s in SC:
    cnt = len(s[3])
    out.append(struct.pack("<II", start, cnt))
    start += cnt
body = b"".join(b"".join(s[3]) for s in SC)

# 顺手把 EBOOT 侧的元信息表(mapmeta.h)一起生成：表和 bin 必须同源同序，
# 手抄一遍迟早对不上。默认写到 ~/ge_demo/src/mapmeta.h，可用 --meta 覆盖
META_PATH = os.path.join(SRC, "mapmeta.h")
import sys as _sys, os as _os
for _i, _a in enumerate(_sys.argv):
    if _a == "--meta" and _i + 1 < len(_sys.argv):
        META_PATH = _sys.argv[_i + 1]

_ml = ["#define MAPMETA_N %d\n" % len(SC)]
_ml.append("static const char *const MAPMETA_NAME[MAPMETA_N] = {")
_ml.append(",\n".join('    "%s"' % n.replace('"', '\\"') for (n, d, bg, o) in SC))
_ml.append("};\n")
_ml.append("static const char *const MAPMETA_DESC[MAPMETA_N] = {")
_ml.append(",\n".join('    "%s"' % d.replace('"', '\\"') for (n, d, bg, o) in SC))
_ml.append("};\n")
_ml.append("static const unsigned int MAPMETA_BG[MAPMETA_N] = {")
_ml.append(",\n".join("    0x%08Xu" % bg for (n, d, bg, o) in SC))
_ml.append("};\n")
try:
    _os.makedirs(_os.path.dirname(META_PATH), exist_ok=True)
    open(META_PATH, "w").write("\n".join(_ml))
    print("meta ->", META_PATH)
except Exception as _e:
    print("meta write failed:", _e)

data = head + b"".join(out) + body + VB + b"".join(TEX)
open(OUTNAME, "wb").write(data)
print("scenes", len(SC), "ops", nops, "bytes", len(data), "tex", len(TEX), "->", OUTNAME)
