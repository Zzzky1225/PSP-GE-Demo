#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspgu.h>
#include <math.h>
#include <pspgum.h>
#include <pspge.h>
#include <string.h>
#include <stdlib.h>
#include <pspsysmem.h>

#include "gfx.h"
#include "font_mojangles.h"

#define BUF_W 512

static unsigned int __attribute__((aligned(16))) displayList[0x100000 / 4];
static void *fbp0, *fbp1, *zbp;

static unsigned int fpsCount = 0;
static unsigned int fpsValue = 0;
static unsigned int fpsLast  = 0;
static unsigned int frameTimeUs = 0;
static unsigned int frameStart = 0;
static unsigned int submitEnd = 0;
static unsigned int syncEnd = 0;
static unsigned int lastStamp = 0;
static unsigned int cpuUs = 0, geUs = 0;
static unsigned int cpuPm = 0, gePm = 0;
static unsigned int swapUs = 0, waitUs = 0;
static unsigned int periodUs = 0;
static unsigned int periodMax = 0;

#define PER_N 16
static unsigned int perRing[PER_N];
static unsigned int cpuRing[PER_N];
static unsigned int geRing[PER_N];
static int perPos = 0, perFill = 0;

static unsigned int medianU(const unsigned int *src, int n)
{
    unsigned int t[PER_N];
    int i, j;

    for (i = 0; i < n; i++) t[i] = src[i];
    for (i = 1; i < n; i++) {
        unsigned int v = t[i];
        j = i - 1;
        while (j >= 0 && t[j] > v) { t[j + 1] = t[j]; j--; }
        t[j + 1] = v;
    }
    return t[n / 2];
}

static unsigned int segFrameUs = 0, segInputUs = 0;
void gfxSetSegments(unsigned int frameUs, unsigned int inputUs)
{
    segFrameUs = frameUs;
    segInputUs = inputUs;
}
unsigned int gfxSegFrameUs(void) { return segFrameUs; }
unsigned int gfxSegInputUs(void) { return segInputUs; }
unsigned int gfxPeriodUs(void) { return periodUs; }
unsigned int gfxPeriodMaxReset(void) { unsigned int v = periodMax; periodMax = 0; return v; }
unsigned int gfxWaitUs(void) { return waitUs; }
unsigned int gfxSwapUs(void) { return swapUs; }

unsigned int gfxFps(void) { return fpsValue; }
unsigned int gfxFrameTimeUs(void) { return frameTimeUs; }
unsigned int gfxCpuPermille(void) { return cpuPm; }
unsigned int gfxGePermille(void) { return gePm; }

static unsigned int stVert = 0, stTri = 0, stLine = 0;

void gfxStatReset(void) { stVert = 0; stTri = 0; stLine = 0; }
unsigned int gfxStatVert(void) { return stVert; }
unsigned int gfxStatTri(void)  { return stTri;  }
unsigned int gfxStatLine(void) { return stLine; }

static float mtCur[16];
static float mtStack[8][16];
static int   mtSp = 0;
static int   mtMode = 0;
static float minYWorld = 0.0f;
static float boxMin[3], boxMax[3];

#define GBX_MAX 384
static float gbxB[GBX_MAX][6];
static int   gbxN = 0;
static int   minYOn = 0;
static int   minYOk = 0;
static int   boxOk  = 0;
static float gbxMedian = 0.0f;

static void mtIdent(float *m)
{
    int i;
    for (i = 0; i < 16; i++) m[i] = 0.0f;
    m[0] = m[5] = m[10] = m[15] = 1.0f;
}

static void mtMul(float *dst, const float *a, const float *b)
{
    float t[16];
    int i, j, k;

    for (i = 0; i < 4; i++)
        for (j = 0; j < 4; j++) {
            float v = 0.0f;
            for (k = 0; k < 4; k++) v += a[i * 4 + k] * b[k * 4 + j];
            t[i * 4 + j] = v;
        }
    for (i = 0; i < 16; i++) dst[i] = t[i];
}

void gfxMTMode(int m) { mtMode = m; }

void gfxMTLoadIdentity(void)
{
    if (mtMode == GU_MODEL) mtIdent(mtCur);
}

void gfxMTTranslate(float x, float y, float z)
{
    float o[16];

    if (mtMode != GU_MODEL) return;
    mtIdent(o);
    o[3] = x; o[7] = y; o[11] = z;
    mtMul(mtCur, mtCur, o);
}

void gfxMTScale(float x, float y, float z)
{
    float o[16];

    if (mtMode != GU_MODEL) return;
    mtIdent(o);
    o[0] = x; o[5] = y; o[10] = z;
    mtMul(mtCur, mtCur, o);
}

void gfxMTRotateX(float a)
{
    float o[16], c, s;

    if (mtMode != GU_MODEL) return;
    c = cosf(a); s = sinf(a);
    mtIdent(o);
    o[5] = c;  o[6] = -s;
    o[9] = s;  o[10] = c;
    mtMul(mtCur, mtCur, o);
}

void gfxMTRotateY(float a)
{
    float o[16], c, s;

    if (mtMode != GU_MODEL) return;
    c = cosf(a); s = sinf(a);
    mtIdent(o);
    o[0] = c;  o[2] = s;
    o[8] = -s; o[10] = c;
    mtMul(mtCur, mtCur, o);
}

void gfxMTRotateZ(float a)
{
    float o[16], c, s;

    if (mtMode != GU_MODEL) return;
    c = cosf(a); s = sinf(a);
    mtIdent(o);
    o[0] = c;  o[1] = -s;
    o[4] = s;  o[5] = c;
    mtMul(mtCur, mtCur, o);
}

void gfxMTPush(void)
{
    if (mtMode != GU_MODEL || mtSp >= 8) return;
    {
        int i;
        for (i = 0; i < 16; i++) mtStack[mtSp][i] = mtCur[i];
    }
    mtSp++;
}

void gfxMTPop(void)
{
    if (mtMode != GU_MODEL || mtSp <= 0) return;
    mtSp--;
    {
        int i;
        for (i = 0; i < 16; i++) mtCur[i] = mtStack[mtSp][i];
    }
}

void gfxMinYBegin(void)
{
    mtIdent(mtCur);
    minYWorld = 1.0e9f; minYOn = 1; minYOk = 0; boxOk = 0; gbxN = 0;
    boxMin[0] = boxMin[1] = boxMin[2] =  1.0e9f;
    boxMax[0] = boxMax[1] = boxMax[2] = -1.0e9f;
}

static void filterSubjectBox(void)
{
    float sz[GBX_MAX];
    int i, j, n;

    n = gbxN;
    if (n <= 0) return;

    for (i = 0; i < n; i++) {
        float dx = gbxB[i][3] - gbxB[i][0];
        float dy = gbxB[i][4] - gbxB[i][1];
        float dz = gbxB[i][5] - gbxB[i][2];

        sz[i] = dx;
        if (dy > sz[i]) sz[i] = dy;
        if (dz > sz[i]) sz[i] = dz;
    }
    {
        float tmp;

        for (i = 1; i < n; i++) {
            tmp = sz[i];
            for (j = i - 1; j >= 0 && sz[j] > tmp; j--) sz[j + 1] = sz[j];
            sz[j + 1] = tmp;
        }
        gbxMedian = sz[n / 2];
    }
    if (gbxMedian < 0.02f) gbxMedian = 0.02f;

    boxMin[0] = boxMin[1] = boxMin[2] =  1.0e9f;
    boxMax[0] = boxMax[1] = boxMax[2] = -1.0e9f;
    {
        float thr = gbxMedian * 6.0f;
        int   keep = 0;

        for (i = 0; i < n; i++) {
            float dx = gbxB[i][3] - gbxB[i][0];
            float dy = gbxB[i][4] - gbxB[i][1];
            float dz = gbxB[i][5] - gbxB[i][2];
            float s  = dx;

            if (dy > s) s = dy;
            if (dz > s) s = dz;
            if (s > thr) continue;
            keep++;
            for (j = 0; j < 3; j++) {
                if (gbxB[i][j]     < boxMin[j]) boxMin[j] = gbxB[i][j];
                if (gbxB[i][j + 3] > boxMax[j]) boxMax[j] = gbxB[i][j + 3];
            }
        }
        if (keep == 0) {
            for (i = 0; i < n; i++)
                for (j = 0; j < 3; j++) {
                    if (gbxB[i][j]     < boxMin[j]) boxMin[j] = gbxB[i][j];
                    if (gbxB[i][j + 3] > boxMax[j]) boxMax[j] = gbxB[i][j + 3];
                }
        }
    }
}

void gfxMinYEnd(void)
{
    if (minYOn) {
        filterSubjectBox();

        if (boxMin[0] <= boxMax[0]) minYWorld = boxMin[1];
    }
    if (minYOn) { minYOk = (minYWorld < 1.0e8f); minYOn = 0; }
    if (boxMin[0] <= boxMax[0]) boxOk = 1;
}
float gfxMinY(void)     { return minYWorld; }
int   gfxMinYValid(void) { return minYOk; }
void  gfxBox(float *mn, float *mx)
{
    mn[0] = boxMin[0]; mn[1] = boxMin[1]; mn[2] = boxMin[2];
    mx[0] = boxMax[0]; mx[1] = boxMax[1]; mx[2] = boxMax[2];
}
int   gfxBoxValid(void) { return boxOk; }

static int vtxPosOffset(int vtype, int *strideOut)
{
    int off = 0;

    if (vtype & GU_TEXTURE_32BITF)      off += 8;
    else if (vtype & GU_TEXTURE_16BIT)  off += 4;
    else if (vtype & GU_TEXTURE_8BIT)   off += 2;

    if (vtype & GU_COLOR_8888)          off += 4;
    else if (vtype & (GU_COLOR_5650 | GU_COLOR_5551 | GU_COLOR_4444)) off += 2;

    if (vtype & GU_NORMAL_32BITF)       off += 12;
    else if (vtype & GU_NORMAL_16BIT)   off += 6;
    else if (vtype & GU_NORMAL_8BIT)    off += 3;

    if (!(vtype & GU_VERTEX_32BITF)) return -1;

    *strideOut = off + 12;
    return off;
}

static int mtPause = 0;

void gfxMeasurePause(void)  { mtPause = 1; }
void gfxMeasureResume(void) { mtPause = 0; }

static void measureMinY(const void *v, int vtype, int count)
{
    int stride = 0, off = vtxPosOffset(vtype, &stride);
    int i;
    float lx0 = 1.0e9f, ly0 = 1.0e9f, lz0 = 1.0e9f;
    float lx1 = -1.0e9f, ly1 = -1.0e9f, lz1 = -1.0e9f;

    if (mtPause) return;
    if (off < 0 || stride <= 0 || !v || count <= 0) return;

    for (i = 0; i < count; i++) {
        const float *p = (const float *)((const char *)v + (size_t)i * (size_t)stride + (size_t)off);

        if (p[0] < lx0) lx0 = p[0];
        if (p[0] > lx1) lx1 = p[0];
        if (p[1] < ly0) ly0 = p[1];
        if (p[1] > ly1) ly1 = p[1];
        if (p[2] < lz0) lz0 = p[2];
        if (p[2] > lz1) lz1 = p[2];
    }
    if (lx0 > lx1) return;

    for (i = 0; i < 8; i++) {
        float x = (i & 1) ? lx1 : lx0;
        float y = (i & 2) ? ly1 : ly0;
        float z = (i & 4) ? lz1 : lz0;
        float wx = mtCur[0] * x + mtCur[1] * y + mtCur[2] * z + mtCur[3];
        float wy = mtCur[4] * x + mtCur[5] * y + mtCur[6] * z + mtCur[7];
        float wz = mtCur[8] * x + mtCur[9] * y + mtCur[10] * z + mtCur[11];

        if (wy < minYWorld) minYWorld = wy;
        if (wx < boxMin[0]) boxMin[0] = wx;
        if (wx > boxMax[0]) boxMax[0] = wx;
        if (wy < boxMin[1]) boxMin[1] = wy;
        if (wy > boxMax[1]) boxMax[1] = wy;
        if (wz < boxMin[2]) boxMin[2] = wz;
        if (wz > boxMax[2]) boxMax[2] = wz;
    }

    if (gbxN < GBX_MAX) {
        float t;

        gbxB[gbxN][0] = 1.0e9f; gbxB[gbxN][1] = 1.0e9f; gbxB[gbxN][2] = 1.0e9f;
        gbxB[gbxN][3] = -1.0e9f; gbxB[gbxN][4] = -1.0e9f; gbxB[gbxN][5] = -1.0e9f;
        for (i = 0; i < 8; i++) {
            float x = (i & 1) ? lx1 : lx0;
            float y = (i & 2) ? ly1 : ly0;
            float z = (i & 4) ? lz1 : lz0;
            float wx = mtCur[0] * x + mtCur[1] * y + mtCur[2] * z + mtCur[3];
            float wy = mtCur[4] * x + mtCur[5] * y + mtCur[6] * z + mtCur[7];
            float wz = mtCur[8] * x + mtCur[9] * y + mtCur[10] * z + mtCur[11];

            if (wx < gbxB[gbxN][0]) gbxB[gbxN][0] = wx;
            if (wy < gbxB[gbxN][1]) gbxB[gbxN][1] = wy;
            if (wz < gbxB[gbxN][2]) gbxB[gbxN][2] = wz;
            if (wx > gbxB[gbxN][3]) gbxB[gbxN][3] = wx;
            if (wy > gbxB[gbxN][4]) gbxB[gbxN][4] = wy;
            if (wz > gbxB[gbxN][5]) gbxB[gbxN][5] = wz;
        }
        (void)t;
        gbxN++;
    }
}

void gfxDrawArrayStat(int prim, int vtype, int count, const void *indices, const void *vertices)
{
    if (count > 0) {
        switch (prim) {
        case GU_TRIANGLES:    stTri  += (unsigned int)(count / 3); break;
        case GU_TRIANGLE_STRIP:
        case GU_TRIANGLE_FAN: if (count > 2) stTri += (unsigned int)(count - 2); break;
        case GU_LINES:        stLine += (unsigned int)(count / 2); break;
        case GU_LINE_STRIP:   if (count > 1) stLine += (unsigned int)(count - 1); break;
        case GU_POINTS:       stLine += (unsigned int)count; break;
        default: break;
        }
        stVert += (unsigned int)count;
    }
    if (minYOn && !indices) measureMinY(vertices, vtype, count);
    sceGuDrawArray(prim, vtype, count, indices, vertices);
}

void gfxDrawArrayRaw(int prim, int vtype, int count, const void *indices, const void *vertices)
{
    sceGuDrawArray(prim, vtype, count, indices, vertices);
}

unsigned int gfxCpuUs(void) { return cpuUs; }
unsigned int gfxGeUs(void) { return geUs; }

static unsigned int edramCur = 0;
static unsigned int edramEnd = 0;
static unsigned int edramBase = 0;
static unsigned int edramKeep = 0;

unsigned int gfxEdramSize(void) { return (unsigned int)sceGeEdramGetSize(); }

unsigned int gfxEdramFbBytes(void)
{
    if (!edramBase) return 0u;
    return edramBase - (unsigned int)sceGeEdramGetAddr();
}

int gDbgAlloc = 0, gDbgFail = 0;

void *gfxEdramAlloc(unsigned int bytes, unsigned int align)
{
    gDbgAlloc++;

    if (!edramCur) {

        unsigned int vb = (unsigned int)sceGeEdramGetAddr();
        unsigned int b  = vb ? vb : 0x04000000u;
        unsigned int sz = (unsigned int)sceGeEdramGetSize();

        if (!sz) sz = 2u * 1024u * 1024u;
        edramCur  = (b + gfxVramFb() + 63u) & ~63u;
        edramBase = edramCur;
        edramEnd  = b + sz;
    }

    {
        unsigned int p = (edramCur + (align - 1u)) & ~(align - 1u);

        if (bytes == 0u || align == 0u || p + bytes > edramEnd) {
            gDbgFail++;
            return 0;
        }
        edramCur = p + bytes;
        return (void *)(size_t)p;
    }
}

void gfxEdramMarkKeep(void)
{
    if (edramCur > edramKeep) edramKeep = edramCur;
}

void gfxEdramRewind(void)
{
    if (!edramBase) return;
    edramCur = (edramKeep > edramBase) ? edramKeep : edramBase;
}

unsigned int gfxEdramSpan(void) { return (edramBase && edramEnd > edramBase) ? (edramEnd - edramBase) : 0u; }
unsigned int gfxEdramBaseU(void) { return edramBase; }

unsigned int gfxEdramUsed(void)
{
    if (!edramBase || edramCur <= edramBase) return 0u;
    return edramCur - edramBase;
}

#define AST_MAX    12

static unsigned char *astMem = 0;
static unsigned char *astRaw = 0;
static unsigned int   astCap = 0;
static SceUID         astUid = -1;
static unsigned int astUsed = 0;
static int astTag[AST_MAX];
static int astHits[AST_MAX];
static void *astPtr[AST_MAX];
static unsigned int astBytes[AST_MAX];
static int astCount = 0;
static int astLive = 0;

static void astCacheClear(void)
{
    int i;

    for (i = 0; i < AST_MAX; i++) {
        astTag[i] = -1;
        astHits[i] = 0;
        astPtr[i] = 0;
        astBytes[i] = 0;
    }
    astCount = 0;
}

static void astInit(void)
{
    astCacheClear();
    astUsed = 0;
    astLive = 1;
}

void gfxAssetRelease(void)
{
    gfxEdramRewind();
    if (astUid >= 0) { sceKernelFreePartitionMemory(astUid); astUid = -1; }
    else if (astRaw) { free(astRaw); }
    astRaw = 0;
    astMem = 0;
    astCap = 0;
    astUsed = 0;
}

int gfxAssetReserve(unsigned int bytes)
{
    gfxAssetRelease();
    astCacheClear();
    if (bytes == 0u) return 1;
    bytes += 64u * 1024u;

    astUid = sceKernelAllocPartitionMemory(PSP_MEMORY_PARTITION_USER, "astArena",
                                           PSP_SMEM_Low, bytes + 64u, 0);
    if (astUid >= 0) {
        astRaw = (unsigned char *)sceKernelGetBlockHeadAddr(astUid);
    } else {
        astUid = -1;
        astRaw = (unsigned char *)malloc(bytes + 64u);
    }
    if (!astRaw) { astCap = 0; return 0; }
    astMem = (unsigned char *)(((unsigned int)astRaw + 63u) & ~63u);
    astCap = bytes;
    return 1;
}

void gfxSceneBegin(void) { astInit(); gfxAssetRelease(); }

unsigned int gfxAssetUsed(void) { return astUsed; }
unsigned int gfxAssetSize(void) { return astCap; }

void *gfxAssetClaim(int tag, unsigned int bytes, unsigned int align, int hot, int *hit)
{
    int i;

    if (!astLive) astInit();
    *hit = 0;
    for (i = 0; i < astCount; i++) {
        if (astTag[i] == tag) {
            astHits[i]++;
            *hit = 1;
            return astPtr[i];
        }
    }
    {
        void *p = 0;

        if (hot) p = gfxEdramAlloc(bytes, align);
        if (!p) {
            unsigned int a = (astUsed + (align - 1u)) & ~(align - 1u);

            if (!astMem || a + bytes > astCap) {
                if (!gfxAssetReserve(a + bytes)) return 0;
                a = 0;
            }
            p = (void *)(astMem + a);
            astUsed = a + bytes;
        }
        if (astCount < AST_MAX) {
            astTag[astCount] = tag;
            astHits[astCount] = 1;
            astPtr[astCount] = p;
            astBytes[astCount] = bytes;
            astCount++;
        }
        return p;
    }
}

int gfxInit(void)
{

    fbp0 = guGetStaticVramBuffer(BUF_W, SCR_H, GU_PSM_8888);
    fbp1 = guGetStaticVramBuffer(BUF_W, SCR_H, GU_PSM_8888);
    zbp  = guGetStaticVramBuffer(BUF_W, SCR_H, GU_PSM_4444);

    sceDisplaySetMode(0, SCR_W, SCR_H);

    sceGuInit();

    sceGuStart(GU_DIRECT, displayList);
    sceGuDrawBuffer(GU_PSM_8888, fbp0, BUF_W);
    sceGuDispBuffer(SCR_W, SCR_H, fbp1, BUF_W);
    sceGuDepthBuffer(zbp, BUF_W);
    sceGuOffset(2048 - (SCR_W / 2), 2048 - (SCR_H / 2));
    sceGuViewport(2048, 2048, SCR_W, SCR_H);
    sceGuDepthRange(65535, 0);

    sceGuScissor(0, 0, SCR_W, SCR_H);
    sceGuEnable(GU_SCISSOR_TEST);

    sceGuDepthFunc(GU_GEQUAL);
    sceGuEnable(GU_DEPTH_TEST);
    sceGuFrontFace(GU_CW);
    sceGuShadeModel(GU_SMOOTH);
    sceGuEnable(GU_CULL_FACE);

    sceGuDisable(GU_BLEND);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);

    sceGuDisable(GU_TEXTURE_2D);
    sceGuDisable(GU_LIGHTING);

    sceGuFinish();
    sceGuSync(0, 0);
    sceDisplayWaitVblankStart();
    sceGuDisplay(GU_TRUE);

    fontInit();

    fpsLast = sceKernelGetSystemTimeLow();
    return 0;
}

void gfxShutdown(void)
{
    sceGuDisplay(GU_FALSE);
    sceGuTerm();
}

void gfxBeginFrame(unsigned int clearColor)
{
    frameStart = sceKernelGetSystemTimeLow();
    if (lastStamp == 0) lastStamp = frameStart;

    sceGuStart(GU_DIRECT, displayList);
    gfxBaseState();
    sceGuClearColor(clearColor);
    sceGuClearDepth(0);
    sceGuClearStencil(0);
    sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT | GU_STENCIL_BUFFER_BIT);
}

void gfxEndFrame(void)
{
    unsigned int period;

    sceKernelDcacheWritebackAll();

    sceGuFinish();
    submitEnd = sceKernelGetSystemTimeLow();
    sceGuSync(0, 0);
    syncEnd = sceKernelGetSystemTimeLow();

    frameTimeUs = syncEnd - frameStart;
    {
        unsigned int periodNow;
        cpuUs = submitEnd - frameStart;
        geUs  = syncEnd - submitEnd;

        {
            unsigned int w0 = sceKernelGetSystemTimeLow();

            sceDisplayWaitVblankStart();

            waitUs = sceKernelGetSystemTimeLow() - w0;
        }
        {
            unsigned int t0 = sceKernelGetSystemTimeLow();
            sceGuSwapBuffers();
            swapUs = sceKernelGetSystemTimeLow() - t0;
        }
        {
            unsigned int now = sceKernelGetSystemTimeLow();
            unsigned int mp;

            periodNow = now - lastStamp;
            lastStamp = now;
            if (periodNow == 0) periodNow = 1;

            perRing[perPos] = periodNow;
            cpuRing[perPos] = cpuUs;
            geRing[perPos]  = geUs;
            perPos = (perPos + 1) & (PER_N - 1);
            if (perFill < PER_N) perFill++;

            mp = medianU(perRing, perFill);
            if (mp == 0) mp = 1;
            periodUs = mp;
            cpuPm = (medianU(cpuRing, perFill) * 1000u) / mp;
            gePm  = (medianU(geRing,  perFill) * 1000u) / mp;
            if (periodNow > periodMax) periodMax = periodNow;
        }
        period = periodNow;
    }
    (void)period;

    fpsCount++;
    {
        unsigned int now = sceKernelGetSystemTimeLow();
        if (now - fpsLast >= 1000000u) {

            fpsValue = (fpsCount > 60u) ? 60u : fpsCount;
            fpsCount = 0;
            fpsLast = now;
        }
    }
}

void gfxMode3D(void)
{
    sceGumMatrixMode(GU_PROJECTION);
    sceGumLoadIdentity();
    sceGumPerspective(75.0f, (float)SCR_W / (float)SCR_H, 0.5f, 100.0f);

    sceGumMatrixMode(GU_VIEW);
    sceGumLoadIdentity();

    sceGumMatrixMode(GU_MODEL);
    sceGumLoadIdentity();
    sceGumUpdateMatrix();

    sceGuEnable(GU_DEPTH_TEST);
    sceGuEnable(GU_CULL_FACE);
}

void gfxMode2D(void)
{

    sceGumMatrixMode(GU_PROJECTION);
    sceGumLoadIdentity();
    sceGumOrtho(0.0f, (float)SCR_W, (float)SCR_H, 0.0f, -1.0f, 1.0f);

    sceGumMatrixMode(GU_VIEW);
    sceGumLoadIdentity();

    sceGumMatrixMode(GU_MODEL);
    sceGumLoadIdentity();
    sceGumUpdateMatrix();

    sceGuDisable(GU_DEPTH_TEST);
    sceGuDisable(GU_CULL_FACE);

    sceGuDisable(GU_LIGHTING);
}

static void fontMjInit(void);

void fontInit(void)
{
    fontMjInit();
}

void gfxTexQuad(float x, float y, float w, float h,
                float u0, float v0, float u1, float v1, unsigned int color)
{
    TexVertex *v = (TexVertex *)sceGuGetMemory(6 * sizeof(TexVertex));
    v[0].u = u0; v[0].v = v0; v[0].color = color; v[0].x = x;     v[0].y = y;     v[0].z = 0.0f;
    v[1].u = u1; v[1].v = v0; v[1].color = color; v[1].x = x + w; v[1].y = y;     v[1].z = 0.0f;
    v[2].u = u1; v[2].v = v1; v[2].color = color; v[2].x = x + w; v[2].y = y + h; v[2].z = 0.0f;
    v[3].u = u0; v[3].v = v0; v[3].color = color; v[3].x = x;     v[3].y = y;     v[3].z = 0.0f;
    v[4].u = u1; v[4].v = v1; v[4].color = color; v[4].x = x + w; v[4].y = y + h; v[4].z = 0.0f;
    v[5].u = u0; v[5].v = v1; v[5].color = color; v[5].x = x;     v[5].y = y + h; v[5].z = 0.0f;
    stVert += 6u; stTri += 2u;
    sceGuDrawArray(GU_TRIANGLES,
                   GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF,
                   6, 0, v);
}

char *gfxItoa(int v, char *buf)
{
    char tmp[12];
    int n = 0, i = 0;
    unsigned int u;

    if (v < 0) { buf[i++] = '-'; u = (unsigned int)(-v); }
    else       { u = (unsigned int)v; }

    if (u == 0) { buf[i++] = '0'; buf[i] = 0; return buf + i; }
    while (u) { tmp[n++] = (char)('0' + (u % 10u)); u /= 10u; }
    while (n > 0) buf[i++] = tmp[--n];
    buf[i] = 0;
    return buf + i;
}

void gfxBaseState(void)
{

    sceGuDisable(GU_LIGHTING);
    sceGuDisable(GU_TEXTURE_2D);

    sceGuTexFlush();
    sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
    sceGuTexFilter(GU_NEAREST, GU_NEAREST);
    sceGuTexWrap(GU_REPEAT, GU_REPEAT);
    sceGuClutMode(GU_PSM_8888, 0, 0xFF, 0);
    sceGuTexLevelMode(GU_TEXTURE_AUTO, 0.0f);

    sceGuOffset(2048 - (SCR_W / 2), 2048 - (SCR_H / 2));
    sceGuViewport(2048, 2048, SCR_W, SCR_H);

    sceGuDisable(GU_ALPHA_TEST);
    sceGuDisable(GU_STENCIL_TEST);
    sceGuDisable(GU_COLOR_LOGIC_OP);
    sceGuDisable(GU_DITHER);
    sceGuDisable(GU_FOG);
    sceGuDisable(GU_LINE_SMOOTH);
    sceGuPixelMask(0x00000000u);

    sceGuDepthMask(GU_FALSE);
    sceGuDepthFunc(GU_GEQUAL);
    sceGuEnable(GU_DEPTH_TEST);

    sceGuEnable(GU_SCISSOR_TEST);
    sceGuScissor(0, 0, SCR_W, SCR_H);

    sceGuEnable(GU_CULL_FACE);
    sceGuFrontFace(GU_CW);
    sceGuShadeModel(GU_SMOOTH);

    sceGuEnable(GU_BLEND);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);

    sceGumMatrixMode(GU_PROJECTION);
    sceGumLoadIdentity();
    sceGumOrtho(0.0f, (float)SCR_W, (float)SCR_H, 0.0f, -1.0f, 1.0f);
    sceGumMatrixMode(GU_VIEW);
    sceGumLoadIdentity();
    sceGumMatrixMode(GU_MODEL);
    sceGumLoadIdentity();
    sceGumUpdateMatrix();
}

void gfxRect(float x, float y, float w, float h, unsigned int color)
{
    ColorVertex *v = (ColorVertex *)sceGuGetMemory(6 * sizeof(ColorVertex));
    int i;

    x = (float)(int)x;
    y = (float)(int)y;
    if (w > 0.0f && w < 1.0f) w = 1.0f;
    if (h > 0.0f && h < 1.0f) h = 1.0f;

    sceGuDisable(GU_TEXTURE_2D);

    float xs[6] = { x, x + w, x + w, x, x + w, x };
    float ys[6] = { y, y,     y + h, y, y + h, y + h };
    for (i = 0; i < 6; i++) {
        v[i].color = color;
        v[i].x = xs[i];
        v[i].y = ys[i];
        v[i].z = 0.0f;
    }
    stVert += 6u; stTri += 2u;
    sceGuDrawArray(GU_TRIANGLES, GU_COLOR_8888 | GU_VERTEX_32BITF, 6, 0, v);
}

#define GEO_MAX_BLK 32
static SceUID  geoUid[GEO_MAX_BLK];
static void   *geoRaw[GEO_MAX_BLK];
static void   *geoPtr[GEO_MAX_BLK];
static int     geoUsed = 0;
static unsigned int geoBytes = 0;
static int     geoN    = 0;

unsigned int gfxGeoUsed(void) { return geoBytes; }

void gfxGeoReset(void)
{
    int i;

    gfxEdramRewind();

    for (i = 0; i < geoUsed; i++) {
        if (geoUid[i] >= 0) sceKernelFreePartitionMemory(geoUid[i]);
        else if (geoRaw[i]) free(geoRaw[i]);
        geoUid[i] = -1;
        geoRaw[i] = 0;
        geoPtr[i] = 0;
    }
    geoUsed = 0;
    geoBytes = 0;
}

void *gfxGeoClaim(unsigned int bytes)
{
    void *raw = 0, *p;
    SceUID uid = -1;
    int sz = (int)(bytes + 127u);

    if (!bytes || geoUsed >= GEO_MAX_BLK) return 0;

    {
        void *e = gfxEdramAlloc(bytes, 64u);

        if (e) {
            geoUid[geoUsed] = -2;
            geoRaw[geoUsed] = 0;
            geoPtr[geoUsed] = e;
            geoUsed++;
            geoBytes += bytes;
            geoN++;
            sceKernelDcacheWritebackAll();
            return e;
        }
    }

    uid = sceKernelAllocPartitionMemory(PSP_MEMORY_PARTITION_USER, "geoBlk",
                                        PSP_SMEM_Low, sz, 0);
    if (uid >= 0) raw = sceKernelGetBlockHeadAddr(uid);
    if (!raw) { uid = -1; raw = malloc(bytes + 64u); }
    if (!raw) return 0;

    p = (void *)(((unsigned int)raw + 63u) & ~63u);
    geoUid[geoUsed] = uid;
    geoRaw[geoUsed] = raw;
    geoPtr[geoUsed] = p;
    geoUsed++;
    geoBytes += bytes;
    geoN++;
    return p;
}

unsigned int gfxVramFb(void)
{
    return 512u * 272u * 4u * 2u + 512u * 272u * 2u;
}

unsigned int gfxVramUsed(void)
{
    return gfxVramFb() + gfxEdramUsed();
}

unsigned int gfxVramTotal(void)
{
    return (unsigned int)sceGeEdramGetSize();
}

#define MJ_COLS   16
#define MJ_CELL_W 8
#define MJ_CELL_H 8
#define MJ_TEX_W  128
#define MJ_TEX_H  128

static unsigned char mjTex[MJ_TEX_W * MJ_TEX_H] __attribute__((aligned(16)));
static unsigned int  mjClut[256] __attribute__((aligned(16)));

static void fontMjInit(void)
{
    int i, x, y, n;

    memset(mjTex, 0, sizeof(mjTex));

    for (i = 0; i < 95; i++) {
        int cx = (i % MJ_COLS) * MJ_CELL_W;
        int cy = (i / MJ_COLS) * MJ_CELL_H;

        for (y = 0; y < 8; y++) {
            unsigned char bits = mj_ascii[i].bmp[y];

            for (x = 0; x < 8; x++)
                mjTex[(cy + y) * MJ_TEX_W + (cx + x)] = (bits >> (7 - x)) & 1;
        }
    }

    {
        static const unsigned char degBits[8] = { 0x60, 0x90, 0x60, 0, 0, 0, 0, 0 };
        int cx = (95 % MJ_COLS) * MJ_CELL_W;
        int cy = (95 / MJ_COLS) * MJ_CELL_H;

        for (y = 0; y < 8; y++) {
            unsigned char bits = degBits[y];

            for (x = 0; x < 8; x++)
                mjTex[(cy + y) * MJ_TEX_W + (cx + x)] = (bits >> (7 - x)) & 1;
        }
    }

    mjClut[0] = 0x00000000u;
    mjClut[1] = 0xFFFFFFFFu;
    for (n = 2; n < 256; n++) mjClut[n] = 0xFFFFFFFFu;

    sceKernelDcacheWritebackRange(mjTex, sizeof(mjTex));
    sceKernelDcacheWritebackRange(mjClut, sizeof(mjClut));
}

int fontMjWidth(const char *s, float scale)
{
    float w = 0.0f;

    if (!s) return 0;
    while (*s) {
        int c = (int)(unsigned char)*s++;

        if (c == 0xB0) { w += 4.0f + 1.0f; continue; }
        if (c < 32 || c > 126) continue;
        w += (float)mj_ascii[c - 32].width + 1.0f;
    }
    return (int)(w * scale);
}

void fontMjDrawText(float x, float y, const char *s, unsigned int color, float scale)
{
    TexVertex *v;
    const char *p;
    int n = 0, i = 0;
    float px;

    if (!s) return;

    x = (float)(int)x;
    y = (float)(int)y;
    px = x;
    p = s;
    while (*p++) n++;
    if (n <= 0) return;

    sceGuEnable(GU_TEXTURE_2D);
    sceGuTexMode(GU_PSM_T8, 0, 0, 0);
    sceGuTexFlush();
    sceGuTexImage(0, MJ_TEX_W, MJ_TEX_H, MJ_TEX_W, mjTex);
    sceGuClutMode(GU_PSM_8888, 0, 0xFF, 0);
    sceGuClutLoad(256 / 8, mjClut);
    sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
    sceGuTexFilter(GU_NEAREST, GU_NEAREST);

    v = (TexVertex *)sceGuGetMemory(6 * n * sizeof(TexVertex));
    p = s;
    while (*p) {
        int c = (int)(unsigned char)*p++;
        int idx, gw, gl, cx, cy;
        float u0, v0, u1, v1, gx, gy, ex, ey;

        if (c == 0xB0) { idx = 95; gw = 4; gl = 0; }
        else if (c >= 32 && c <= 126) {
            idx = c - 32;
            gw = mj_ascii[idx].width;
            gl = mj_ascii[idx].left;
        } else continue;
        cx = (idx % MJ_COLS) * MJ_CELL_W;
        cy = (idx / MJ_COLS) * MJ_CELL_H;
        u0 = (float)(cx + gl) / (float)MJ_TEX_W;
        v0 = (float)cy / (float)MJ_TEX_H;
        u1 = u0 + (float)gw / (float)MJ_TEX_W;
        v1 = v0 + (float)MJ_CELL_H / (float)MJ_TEX_H;

        gx = px;
        gy = y;
        ex = gx + (float)gw * scale;
        ey = gy + 8.0f * scale;
        px += ((float)gw + 1.0f) * scale;

        v[0].u = u0; v[0].v = v0; v[0].x = gx; v[0].y = gy; v[0].z = 0.0f; v[0].color = color;
        v[1].u = u1; v[1].v = v0; v[1].x = ex; v[1].y = gy; v[1].z = 0.0f; v[1].color = color;
        v[2].u = u1; v[2].v = v1; v[2].x = ex; v[2].y = ey; v[2].z = 0.0f; v[2].color = color;
        v[3].u = u0; v[3].v = v0; v[3].x = gx; v[3].y = gy; v[3].z = 0.0f; v[3].color = color;
        v[4].u = u1; v[4].v = v1; v[4].x = ex; v[4].y = ey; v[4].z = 0.0f; v[4].color = color;
        v[5].u = u0; v[5].v = v1; v[5].x = gx; v[5].y = ey; v[5].z = 0.0f; v[5].color = color;

        v += 6;
        i++;
    }
    stVert += 6u * (unsigned int)i;
    stTri  += 2u * (unsigned int)i;
    sceGuDrawArray(GU_TRIANGLES, GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF,
                   6 * i, 0, v - 6 * i);
}
