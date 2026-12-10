# GE Demo — PSP GE（Graphics Engine）脚本化渲染实验

[![build](https://github.com/Zzzky1225/PSP-GE-Demo/actions/workflows/build.yml/badge.svg)](https://github.com/Zzzky1225/PSP-GE-Demo/actions/workflows/build.yml)
[![license](https://img.shields.io/badge/license-GPL--3.0-blue.svg)](LICENSE)

把 PSP 的 GE 当成一台"指令机器"：EBOOT 只负责程序外壳（HUD / 输入 / 帧统计 / 状态机），
所有场景内容都写成 GE 指令脚本，打包在外部文件 `MAPS.BIN` 里。改场景不用重编 EBOOT，
换一个 bin 按 `SELECT + START` 就能热重读。

- 平台：PSP-1000/2000/3000（自制固件或 PPSSPP 均可），PSP SDK（pspdev）
- 语言：C（C89/C99 均可），无第三方依赖
- 版本：1.0（v4.x 及更早均为测试期版本）
- 输出：`EBOOT.PBP`（约 470KB，大头是顶点表）+ `MAPS.BIN`（约 22KB）

## 预览

| SYNTHWAVE | MEGATOR | CUBEFLD |
|---|---|---|
| ![](docs/preview/synthwave.png) | ![](docs/preview/megator.png) | ![](docs/preview/cubefield.png) |

| SPECULAR | BEZIER | STENCILHOLE |
|---|---|---|
| ![](docs/preview/specular.png) | ![](docs/preview/bezier.png) | ![](docs/preview/stencilhole.png) |

截图里的 HUD 是程序自带的调试信息（仿 Minecraft F3），按住 START 0.8 秒可整体隐藏。

## 下载

不想装工具链就直接取现成构建：[Releases](https://github.com/Zzzky1225/PSP-GE-Demo/releases) 里有两个文件，
拷到记忆棒同一目录即可运行：

```
ms0:/PSP/GAME/GE_DEMO/EBOOT.PBP
ms0:/PSP/GAME/GE_DEMO/MAPS.BIN
```

## 功能

- 54 条 GE 指令：矩阵栈、图元、灯（方向/点/聚光）、混合、深度、雾、纹理（含包内贴图与
  T8+CLUT）、模板、视口、剪裁、逻辑操作、颜色测试、像素掩码、硬件曲面细分、脚本自带顶点块
- 场景表来自外部 `MAPS.BIN`（v4/v5），缺失/损坏按原因分档报错（NOT FOUND / BAD FILE /
  BAD VERSION / TOO BIG / READ ERROR）
- 仿 Minecraft F3 的 HUD：参数左右两栏、XYZ 三轴指示器、帧耗时拆分明细、帧时间图表
- 相机：摇杆环绕（眼点跟球面）、面键第一人称自转、↑↓ 沿视线推拉、L/R 变焦
- 每个场景独立取景：场景中心归 XZ=0、底贴 Y=0、灯光标记真实存在于场景中
- 3D 场景带无限延伸的 Y=0 网格（脚本可 `OC_GRID a=0` 关闭），2D 场景自动隐藏

## 编译

需要 [pspdev](https://github.com/pspdev/pspdev) 工具链（`psp-config` 在 PATH 里）。

```bash
export PSPDEV=$HOME/pspdev          # 改成你的安装路径
export PATH="$PSPDEV/bin:$PATH"
make
```

产物是 `EBOOT.PBP`。改完源码记得先 `rm -f src/*.o` 再 `make`，否则不会重链。

`MAPS.BIN` 由 `tools/scene_builder.py` 生成（会同时刷新 `src/mapmeta.h`，两者必须成对）：

```bash
python3 tools/scene_builder.py            # -> build/maps.bin
python3 tools/scene_builder.py --only 22  # 只打包第 22 个场景 -> build/maps_dbg.bin
```

## 运行

把 `EBOOT.PBP` 和 `MAPS.BIN` 放到记忆棒：

```
ms0:/PSP/GAME/GE_DEMO/EBOOT.PBP
ms0:/PSP/GAME/GE_DEMO/MAPS.BIN
```

`MAPS_DBG.BIN` 若存在会**优先**读取，用于单场景排查。

## 按键

| 按键 | 作用 |
|---|---|
| 摇杆 | 绕场景中心环绕（眼点跟随球面） |
| ↑ / ↓ | 沿当前视线前后推拉（按住连续） |
| ← / → | 上一个 / 下一个场景（抬起触发） |
| L / R | 缩小 / 放大（按住连续） |
| △ / ✕ / □ / ○ | 第一人称自转：上 / 下 / 左 / 右（偏航 ±360 循环，俯仰钳 ±90） |
| START 轻点 | 暂停 / 继续（抬起触发） |
| START 按住 0.8s | 显示 / 隐藏 HUD（一次按住只触发一次） |
| SELECT 轻点 | 重置当前场景（重走一遍 LOADING） |
| SELECT + START | 热重读 MAPS.BIN（任一键松开时触发） |

关掉 HUD 只剩纯画面，保留右上角的 `n/总数`。

## MAPS.BIN 格式（v5）

```
u32 MAGIC      = 'GMAP' (0x50414D47)
u32 version    = 5
u32 nscenes    = 场景数（≤ 64）
u32 nops       = 指令总数（≤ 512）
u32 vbBytes    = 顶点块字节数（≤ 256KB，可为 0）
u32 ntextures  = 纹理数（≤ 16）

场景目录 nscenes × 8B：
  u32 opStart, u32 opCount          // 名字/描述/背景色在 EBOOT 的 mapmeta.h，按顺序对应

指令池 nops × 32B：
  u8 cmd, u8 a, u8 b, u8 flags
  float v[6]
  u32 extra

顶点块 vbBytes（OC_VBDRAW 用）
纹理块 ntextures × (12B 头 + 数据 + 调色板)：
  u16 w, u16 h, u8 psm, u8 clutN, u8 pad, u8 pad
  u32 bytes
  数据 bytes（16 字节对齐）
  调色板 clutN*4（T8 且 clutN=0 表示 256 项；16 字节对齐）
```

v4 是旧格式（无 ntextures/纹理块），加载器仍然接受。

## 指令表

`a`/`b` 是 u8，`v[n]` 是 float，`extra` 是 u32（颜色一律 ABGR8888）。

| # | 指令 | 参数 | 作用 |
|---|---|---|---|
| 0 | `END` | — | 结束本场景 |
| 1 | `MATID` | — | 模型矩阵复位 |
| 2 | `TRANS` | v0..2 | 平移 |
| 3/4/5 | `ROTX/Y/Z` | v0 | 绕轴旋转（弧度） |
| 6 | `SCALE` | v0..2 | 缩放 |
| 7/8 | `PUSH/POP` | — | 矩阵栈（深度上限 24） |
| 9 | `PIVOT` | v0..3 | 登记场景中心与半径（取景用） |
| 10 | `LMASK` | b | 开前 b 盏灯（≥4 = 全开） |
| 11 | `LDIR` | a=灯号, v0..2 | 方向光（顶点→光源） |
| 12 | `LHUE` | a=灯号, v0=色相, v1=亮度 | 灯色 |
| 13 | `C1` | v0..3 | 顶点色 r,g,b,a（下一句 DRAW 用） |
| 14/15 | `GUON/GUOFF` | b=状态号 | 开/关 GE 状态（表见下） |
| 16 | `BLEND` | a=src, b=dst, extra=固定色 | 混合 |
| 17 | `DEPTHF` | b | 深度比较函数 |
| 18 | `FOG` | v0=近, v1=远, extra=色 | 雾 |
| 19 | `TEX` | — | 内置 halftone 纹理 |
| 20 | `DRAW` | a=模型号 | 画内置模型（0 球 / 1 立方 / 2 环面 / 3 曲面 / 4 地板 / 5 圆环） |
| 21 | `LINE` | v0..5 | 画线（两端点） |
| 22 | `CALL` | a=内置渲染器下标 | 调 C 渲染器（下标即 `scenes_keep.inc` 顺序） |
| 23 | `BLENDM` | v0=0add/1sub/2min/3max, a=src, b=dst, extra=固定色 | 扩展混合 |
| 24 | `DEPTHM` | a=0 关写 / 1 开写 | 深度写屏蔽 |
| 25 | `ALPHAF` | v0=阈值, v1=函数 | Alpha 测试 |
| 26 | `CTEST` | a=函数（0 关） | 颜色测试（简版） |
| 27 | `FACE` | a=0 CW / 1 CCW | 正面绕序 |
| 28 | `SCISSOR` | v0..3 = x,y,w,h | 剪裁矩形 |
| 29 | `PROJ` | v0=fov(度), v1=near, v2=far | 透视投影（自动钳到合法范围） |
| 30 | `TXSCL` | v0..3 = offU, offV, sclU, sclV | 纹理坐标变换 |
| 31 | `TXGEN` | a=GU_TEXGEN_* | 纹理坐标生成 |
| 32 | `TXFUNC` | a=GU_TFX_* | 纹理混合方式 |
| 33 | `LCOL` | a=灯号, extra=色 | 灯色（完整） |
| 34 | `VBDRAW` | a=格式, b=图元, v0=数量, extra=偏移 | 画脚本自带顶点 |
| 35 | `TURN` | a=轴, v0=每帧角速度, v1=基准角 | 自转（相位按帧折回，长时间不漂） |
| 36 | `GRID` | a=0 关 | 地面网格（默认开） |
| 37 | `TEXSEL` | a=0 halftone / 1 棋盘 / 2 棋盘+mip | 选内置纹理 |
| 38 | `TEXWRAP` | a=wrapS, b=wrapT | 纹理环绕 |
| 39 | `TEXLOD` | v0=模式(0自动/1常量/2斜率), v1=bias | LOD |
| 40 | `LPOINT` | a=灯号, b=0点/1聚, v0..2=位置, v3..5=衰减, extra=切角/指数 | 点光/聚光 |
| 41 | `LAMB` | extra=色 | 环境光 |
| 42 | `STENCIL` | a=函数, b=参考值, extra=掩码, v0..2=sfail/zfail/zpass, v3≠0 开 | 模板 |
| 43 | `VP` | v0..3 = x,y,w,h | 视口（越界按屏幕求交） |
| 44 | `LOGOP` | a=op（0 关） | 颜色逻辑操作 |
| 45 | `CTESTF` | a=函数, b=参考色, extra=掩码, v3≠0 开 | 颜色测试（全参数） |
| 46 | `LMODE` | a=0 单色高光 / 1 高光分离 | 光照模型 |
| 47 | `MATLIGHT` | a=灯号, b=分量, extra=色 | 材质光分量 |
| 48 | `SHADE` | a=0 平面 / 1 高洛德 | 着色模型 |
| 49 | `DEPTHR` | v0=近, v1=远（0..65535） | 深度范围 |
| 50 | `DEPTHO` | v0 | 深度偏移 |
| 51 | `PIXMASK` | extra | 像素掩码（1 位禁止写、0 位允许写） |
| 52 | — | — | 空号：PSP GE 没有用户裁剪面 |
| 53 | `TEXFILE` | a=包内纹理号, b=1 不改 filter | 用包内贴图 |
| 54 | `CLUT` | a=包内纹理号 | 装调色板 |

`OC_GUON/GUOFF` 的状态号（表下标，`b` 越界忽略）：

```
0 TEXTURE_2D   1 LIGHTING     2 CULL_FACE    3 DEPTH_TEST   4 BLEND
5 FOG          6 ALPHA_TEST   7 SCISSOR      8 DEPTH_MASK   9 STENCIL_TEST
10 COLOR_TEST  11 LINE_SMOOTH 12..15 LIGHT0..3
16 CLIP_PLANES(空枚举)        17 PATCH_CULL_FACE   18 FACE_NORMAL_REVERSE
```

## 工具

- `tools/scene_builder.py` — 指令脚本编译器：把 `src/scenes_keep.inc` 里的内置渲染器登记成
  `OC_CALL`，再按 `KEEP` 列表生成 `MAPS.BIN` 与 `src/mapmeta.h`。`--only N` 输出单场景探针包。
- `tools/probe_pack.py` — 手写探针包的小工具：`op(cmd,a,b,v,extra)` + `write([scene])`。
- `tools/textures.py` — 包内两张程序化贴图（5650 径向渐变、T8 索引斜坡 + 256 项调色板）。

## 目录

```
src/                  EBOOT 源码（main / gfx / scenes / tex + 生成的头文件）
tools/                MAPS.BIN 打包与探针工具
docs/preview/         README 预览截图
docs/DEVELOPMENT.md   开发手册（包格式、指令语义、历次修正与验收记录）
.github/workflows/    CI：pspdev 容器内编译，产物上传 artifact
```

## 已知限制

- 主要在 PPSSPP 上验证；真机 PSP-3000 的模板缓冲、T8 CLUT、像素掩码语义仍在确认中。
- GE 没有用户裁剪面，`52` 号故意留空。
- 纹理边长必须是 2 的幂且 ≤ 512，加载器会拒绝不合规的包。
- EBOOT 约 470KB，占用主要来自 `mdl_torus`（110KB）与 `mdl_sphere`（83KB）的顶点表。

## 许可

GNU General Public License v3.0，版权行 `Copyright (C) 2026 Zzzky1225`，全文见 `LICENSE`。
衍生作品必须以同一许可证开源；与 pspdev/pspsdk（BSD 系）链接不冲突。
