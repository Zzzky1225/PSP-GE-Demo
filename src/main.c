#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspctrl.h>
#include <pspgu.h>
#include <psppower.h>
#include <pspsysmem.h>
#include <pspmodulemgr.h>
#include <pspsdk.h>
#include <string.h>
#include <math.h>

#include "gfx.h"
#include "scenes.h"
#include "tex.h"

PSP_MODULE_INFO("GE Demo", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(PSP_THREAD_ATTR_USER | PSP_THREAD_ATTR_VFPU);

PSP_HEAP_SIZE_KB(1024);

static int exitRequest = 0;

static int exitCallback(int arg1, int arg2, void *common)
{
    (void)arg1; (void)arg2; (void)common;
    exitRequest = 1;
    return 0;
}

static int callbackThread(SceSize args, void *argp)
{
    int cbid;
    (void)args; (void)argp;
    cbid = sceKernelCreateCallback("Exit Callback", exitCallback, NULL);
    sceKernelRegisterExitCallback(cbid);
    sceKernelSleepThreadCB();
    return 0;
}

static void setupCallbacks(void)
{
    int thid = sceKernelCreateThread("update_thread", callbackThread, 0x11, 0xFA0, 0, 0);
    if (thid >= 0) sceKernelStartThread(thid, 0, 0);
}

static int packScenes = 0;

static char *strs(char *p, const char *t)
{
    while (*t) *p++ = *t++;
    return p;
}

static char *pm(char *p, unsigned int permille)
{
    unsigned int w = permille / 10u;
    unsigned int f = permille % 10u;

    if (w > 999u) w = 999u;
    p = gfxItoa((int)w, p);
    *p++ = '.';
    *p++ = (char)('0' + f);
    *p++ = '%';
    return p;
}

static char *fx1(char *p, float v)
{
    int neg = 0, i, f;
    if (v < 0.0f) { neg = 1; v = -v; }
    i = (int)v;
    f = (int)((v - (float)i) * 10.0f + 0.5f);
    if (f >= 10) { f -= 10; i++; }
    if (neg) *p++ = '-';
    p = gfxItoa(i, p);
    *p++ = '.';
    *p++ = (char)('0' + f);
    return p;
}

static char *fx3(char *p, float v)
{
    int neg = 0, i, f;

    if (v < 0.0f) { neg = 1; v = -v; }
    i = (int)v;
    f = (int)((v - (float)i) * 1000.0f + 0.5f);
    if (f >= 1000) { f -= 1000; i++; }
    if (neg && (i != 0 || f != 0)) *p++ = '-';
    p = gfxItoa(i, p);
    *p++ = '.';
    *p++ = (char)('0' + f / 100);
    *p++ = (char)('0' + (f / 10) % 10);
    *p++ = (char)('0' + f % 10);
    return p;
}

static unsigned int selfBytes = 0u;
static unsigned int memTotalBoot = 0u;

static void hudBox(float x, float y, const char *t, unsigned int col)
{
    if (!t || !t[0]) return;

    fontMjDrawText(x, y, t, col, 1.0f);
}

static void hudRightAt(const char *t, float xRight, float y, unsigned int col)
{
    if (!t || !t[0]) return;
    hudBox(xRight - fontMjWidth(t, 1.0f), y, t, col);
}

static void hudRight(const char *t, float y, unsigned int col)
{
    if (!t || !t[0]) return;
    hudBox((float)SCR_W - fontMjWidth(t, 1.0f) - 5.0f, y, t, col);
}

static int hudOn = 1;

#define PROF_N 9
static float gProf[PROF_N];
static unsigned int gSegUs[PROF_N];
static int   gProfFill = 0;

#define FT_N 104
static float gFtHist[FT_N];
static int   gFtIdx = 0;

static void profAdd(int i, unsigned int dtUs)
{
    float ms = (float)dtUs * 0.001f;

    if (i == 0) {
        gProf[0] = ms;
        gFtHist[gFtIdx] = ms;
        gFtIdx = (gFtIdx + 1) % FT_N;
        return;
    }
    if (gProfFill < 8) gProf[i] = (gProf[i] * (float)gProfFill + ms) / (float)(gProfFill + 1);
    else                 gProf[i] = gProf[i] * 0.90f + ms * 0.10f;
}

static void drawFrameGraph(void)
{
    float x0 = 2.0f, w = (float)FT_N, h = 34.0f;

    float y0 = (float)SCR_H - 54.0f - h;
    int   i, k;

    {
        float ly = y0 + h - h * (16.7f / 33.3f);

        (void)ly;
        gfxRect(x0, y0, w, 1.0f, 0xC06060FFu);
        fontMjDrawText(x0 + w + 4.0f, y0 - 3.0f, "30fps", 0xFF7070FFu, 1.0f);
    }

    for (i = 0; i < FT_N; i++) {
        float ms = gFtHist[(gFtIdx + i) % FT_N];
        float bh, by;
        unsigned int c;

        if (ms <= 16.7f)      c = 0x0040E040u;
        else if (ms <= 33.3f) c = 0x0040D0FFu;
        else                  c = 0x004040FFu;

        {
            unsigned int a = (unsigned int)i * 0xFFu / (unsigned int)(FT_N - 1);

            c |= (a << 24);
        }

        if (ms < 0.0f) ms = 0.0f;
        bh = h * (ms / 33.3f);
        if (bh > y0 + h - 2.0f) bh = y0 + h - 2.0f;
        if (bh < 1.0f) bh = 1.0f;
        by = y0 + h - bh;

        bh = (float)(int)bh;
        if (bh < 1.0f) bh = 1.0f;
        by = (float)(int)by;

        k = (gFtIdx + i) % FT_N;
        (void)k;
        gfxRect(x0 + (float)i, by, 1.0f, bh, c);
    }
}

static void drawAxisGizmo(void)
{
    struct { unsigned int c; float x, y, z; } *v;
    float f[3], u[3], r[3];
    float cx = 26.0f, cy = (float)SCR_H - 24.0f, L = 16.0f;
    int   i, k = 0;
    static const float AX[3][3] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };
    static const unsigned int AC[3] = { 0xFF4040FFu, 0xFF40FF40u, 0xFFFF8040u };
    static const char *AN[3] = { "X", "Y", "Z" };

    scenesCamBasis(f, u);
    r[0] = f[1] * u[2] - f[2] * u[1];
    r[1] = f[2] * u[0] - f[0] * u[2];
    r[2] = f[0] * u[1] - f[1] * u[0];

    v = (void *)sceGuGetMemory(6 * 16 + 16);
    if (!v) return;

    sceGuDisable(GU_DEPTH_TEST);
    sceGuEnable(GU_BLEND);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);

    for (i = 0; i < 3; i++) {
        float dx = AX[i][0] * r[0] + AX[i][1] * r[1] + AX[i][2] * r[2];
        float dy = -(AX[i][0] * u[0] + AX[i][1] * u[1] + AX[i][2] * u[2]);
        float ex = cx + dx * L, ey = cy + dy * L;
        float lx = cx + dx * (L + 4.0f), ly = cy + dy * (L + 4.0f);

        v[k].c = AC[i]; v[k].x = cx; v[k].y = cy; v[k].z = 0.0f; k++;
        v[k].c = AC[i]; v[k].x = ex; v[k].y = ey; v[k].z = 0.0f; k++;

        if (lx < 2.0f) lx = 2.0f;
        if (lx > (float)SCR_W - 12.0f) lx = (float)SCR_W - 12.0f;
        if (ly < 12.0f) ly = 12.0f;
        if (ly > (float)SCR_H - 10.0f) ly = (float)SCR_H - 10.0f;
        fontMjDrawText(lx, ly - 4.0f, AN[i], AC[i], 1.0f);
    }

    sceGuDisable(GU_TEXTURE_2D);
    sceGuDrawArray(GU_LINES, GU_VERTEX_32BITF | GU_COLOR_8888, k, 0, v);
}

static float g_hudYaw = 0.0f;

static void drawHud(int index, int paused)
{
    char buf[96];
    char *p;
    const Scene *s = &g_scenes[index];

    gfxMode2D();
    sceGuDisable(GU_DEPTH_TEST);

    sceGuDisable(GU_CULL_FACE);

    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
    sceGuEnable(GU_BLEND);

    {
        p = buf;
        p = gfxItoa(index + 1, p);
        *p++ = '/';
        p = gfxItoa(g_sceneCount, p);
        *p = 0;
        hudRight(buf, 2.0f, C4(0xFF, 0xFF, 0xFF, 0xFF));
    }

    if (!hudOn) return;

    {
        float ex = 0.0f, ey = 0.0f, ez = 0.0f;
        float rax = 0.0f, ray = 0.0f, raz = 0.0f;
        int yawDeg = 0, pitDeg = 0, zt = 0;

        if (scenesIs3D()) {
            scenesEye(&ex, &ey, &ez);
            scenesAngles(&rax, &ray, &raz);

            {

                float sy, sp;
                float yd, pd;

                scenesSelfLook(&sy, &sp);
                yd = (scenesYaw() + sy) * 57.2958f;
                pd = (scenesPitch() + sp) * 57.2958f;
                while (yd >  360.0f) yd -= 720.0f;
                while (yd < -360.0f) yd += 720.0f;
                if (pd >  90.0f) pd =  90.0f;
                if (pd < -90.0f) pd = -90.0f;

                yawDeg = (int)(yd + (yd < 0.0f ? -0.5f : 0.5f));
                pitDeg = (int)(pd + (pd < 0.0f ? -0.5f : 0.5f));
                g_hudYaw = yd;
            }
            zt     = (int)(scenesZoom() * 10.0f + 0.5f);
        }

        hudBox(2.0f, 2.0f, "GE DEMO 1.0", C4(0xFF, 0xFF, 0xFF, 0xFF));
        hudBox(2.0f, 11.0f, s->name, C4(0xF0, 0xFF, 0xFF, 0xFF));
        hudBox(2.0f, 20.0f, s->desc, C4(0xA8, 0xA8, 0xB4, 0xFF));

        if (scenesIs3D()) {
            p = buf;
            p = strs(p, "XYZ "); p = fx3(p, ex);
            p = strs(p, " ");   p = fx3(p, ey);
            p = strs(p, " ");   p = fx3(p, ez);
            *p = 0;
            hudBox(2.0f, 29.0f, buf, C4(0xFF, 0xFF, 0xFF, 0xFF));

            p = buf;

            p = strs(p, "YAW ");  p = gfxItoa(yawDeg, p); p = strs(p, "\xB0");
            p = strs(p, " PIT "); p = gfxItoa(pitDeg, p); p = strs(p, "\xB0");
            p = strs(p, " ZOM "); p = gfxItoa(zt / 10, p);
            *p++ = '.'; *p++ = (char)('0' + (zt % 10));
            *p = 0;
            hudBox(2.0f, 38.0f, buf, C4(0xFF, 0xFF, 0xFF, 0xFF));

            p = buf;
            p = strs(p, "ROT "); p = fx3(p, rax);                     p = strs(p, "\xB0");
            *p++ = ' ';           p = fx3(p, g_hudYaw);
                                  p = strs(p, "\xB0");
            *p++ = ' ';           p = fx3(p, raz);                     p = strs(p, "\xB0");
            *p = 0;
            hudBox(2.0f, 47.0f, buf, C4(0xB8, 0xC8, 0xD8, 0xFF));
        } else {
            hudBox(2.0f, 29.0f, "XYZ -", C4(0xB8, 0xB8, 0xC0, 0xFF));
            hudBox(2.0f, 38.0f, "YAW - PIT - ZOM -", C4(0xB8, 0xB8, 0xC0, 0xFF));
            hudBox(2.0f, 47.0f, "ROT -", C4(0xB8, 0xB8, 0xC0, 0xFF));
        }

        {
            int cpuMhz = scePowerGetCpuClockFrequency();
            int busMhz = scePowerGetBusClockFrequency();

            p = buf;
            p = strs(p, "CPU "); p = gfxItoa(cpuMhz, p);
            *p++ = '/';          p = gfxItoa(busMhz, p);
            p = strs(p, "MHz");
            *p = 0;
            hudRight(buf, 11.0f, C4(0xD0, 0xD0, 0xD8, 0xFF));
        }
        {

            int ms10 = (int)((gfxPeriodUs() + 50u) / 100u);

            p = buf;
            p = strs(p, "FPS "); p = gfxItoa((int)gfxFps(), p);
            *p++ = ' ';
            p = gfxItoa(ms10 / 10, p);
            *p++ = '.';
            *p++ = (char)('0' + (ms10 % 10));
            p = strs(p, "ms");
            *p = 0;
            hudRight(buf, 20.0f, C4(0xC8, 0xFF, 0xC8, 0xFF));
        }
        {
            p = buf;
            p = strs(p, "LD C"); p = pm(p, gfxCpuPermille());
            p = strs(p, " G");    p = pm(p, gfxGePermille());
            *p = 0;
            hudRight(buf, 29.0f, C4(0xC0, 0xE0, 0xFF, 0xFF));
        }
        {
            unsigned int fb  = (unsigned int) sceKernelTotalFreeMemSize();
            unsigned int tot = memTotalBoot;
            unsigned int used = (tot > fb) ? (tot - fb) : 0u;
            unsigned int upct = (unsigned int)((unsigned long long)used * 100u
                                                / (unsigned long long)tot);
            int ukb = (int)(used >> 10);
            int tkb = (int)(tot  >> 10);

            if (upct > 100u) upct = 100u;
            p = buf;
            p = strs(p, "RAM ");
            p = gfxItoa(ukb, p);
            *p++ = 'K';
            *p++ = '/';
            p = gfxItoa(tkb, p);
            *p++ = 'K';
            *p++ = ' ';
            p = gfxItoa((int)upct, p);
            *p++ = '%';
            *p = 0;
            hudRight(buf, 38.0f, C4(0xFF, 0xFF, 0xFF, 0xFF));
        }
        {
            unsigned int used = gfxVramUsed();
            unsigned int tot  = gfxVramTotal();
            unsigned int pct  = (tot > 0u) ? (unsigned int)((unsigned long long)used * 100u
                                                            / (unsigned long long)tot) : 0u;
            int ukb = (int)(used >> 10);
            int tkb = (int)(tot  >> 10);

            if (pct > 100u) pct = 100u;
            p = buf;
            p = strs(p, "VRAM ");
            p = gfxItoa(ukb, p);
            *p++ = 'K';
            *p++ = '/';
            p = gfxItoa(tkb, p);
            *p++ = 'K';
            *p++ = ' ';
            p = gfxItoa((int)pct, p);
            *p++ = '%';
            *p = 0;
            hudRight(buf, 47.0f, C4(0xFF, 0xE0, 0x90, 0xFF));
        }

        {
            p = buf;
            p = strs(p, "GEO");
            p = gfxItoa((int)gfxGeoUsed(), p);
            *p++ = ' '; *p++ = 'V'; p = gfxItoa((int)gfxStatVert(), p);
            *p++ = ' '; *p++ = 'T'; p = gfxItoa((int)gfxStatTri(), p);
            *p++ = ' '; *p++ = 'L'; p = gfxItoa((int)gfxStatLine(), p);
            *p = 0;
            hudRight(buf, 56.0f, C4(0xC8, 0xD8, 0xC8, 0xFF));
        }

        {
            static const char *nm[PROF_N] = { "FRM", "PRP", "DRW", "GRD", "OVL", "HUD", "GE", "WAI", "SWP" };
            int k;

            float vw = 0.0f, lw = 0.0f;
            float valRight = (float)SCR_W - 6.0f;
            float labLeft;

            vw = fontMjWidth("88.8ms", 1.0f);
            for (k = 0; k < PROF_N; k++) {
                float w = fontMjWidth(nm[k], 1.0f);

                if (w > lw) lw = w;
            }
            labLeft = valRight - vw - 6.0f - lw;

            static const unsigned int pc[PROF_N] = {
                C4(0xFF, 0xFF, 0xFF, 0xFF),
                C4(0xFF, 0xC8, 0x60, 0xFF),
                C4(0x80, 0xE8, 0x90, 0xFF),
                C4(0x60, 0xD8, 0xA8, 0xFF),
                C4(0xC0, 0x90, 0xFF, 0xFF),
                C4(0xFF, 0x98, 0xD0, 0xFF),
                C4(0x70, 0xC0, 0xFF, 0xFF),
                C4(0xFF, 0x70, 0x70, 0xFF),
                C4(0xA0, 0xA8, 0xB8, 0xFF)
            };

            for (k = 0; k < PROF_N; k++) {
                char t[16];
                unsigned int col = pc[k];
                float v = gProf[k];

                if (v > 99.9f) v = 99.9f;

                float y = (float)SCR_H - 12.0f - (float)(PROF_N - 1 - k) * 9.0f;

                hudBox(labLeft, y, nm[k], col);

                p = t;
                p = fx1(p, v);
                *p++ = 'm'; *p++ = 's';
                *p = 0;
                hudRightAt(t, valRight, y, col);
            }
        }

        if (paused) {
            int w = fontMjWidth("PAUSE", 1.0f);

            hudBox(((float)SCR_W - (float)w) * 0.5f, 56.0f, "PAUSE",
                   C4(0xFF, 0xD0, 0x40, 0xFF));
        }
    }

    if (scenesIs3D()) {
        {
            int i;

            for (i = 0; i < 4; i++) {
                float lx, ly;
                unsigned int lc;

                if (scenesLightTag(i, &lx, &ly, &lc)) {
                    char t[3];

                    t[0] = 'L';
                    t[1] = (char)('1' + i);
                    t[2] = 0;
                    {
                        float bx2 = lx + 9.0f;
                        float by2 = ly - 13.0f;

                        if (bx2 < 2.0f) bx2 = 2.0f;
                        if (bx2 > (float)SCR_W - 18.0f) bx2 = (float)SCR_W - 18.0f;
                        if (by2 < 17.0f) by2 = 17.0f;
                        if (by2 > (float)SCR_H - 42.0f) by2 = (float)SCR_H - 42.0f;

                        fontMjDrawText(bx2, by2, t,
                                       (lc & 0x00FFFFFFu) | 0xFF000000u, 1.0f);
                    }
                }
            }
        }

        drawAxisGizmo();
    }

    drawFrameGraph();
}

int main(void)
{
    SceCtrlData pad;
    int index = 0;
    int lastIndex = -1;
    int loadFrames = 0;
    int loading = 0;
    unsigned int frame = 0;
    int paused = 0;
    unsigned int old = 0;
    int selHot = 0;
    int startHeld = 0;
    int startFired = 0;
    unsigned int startDownT = 0;
    float camYaw = 0.0f, camPitch = 0.35f, camOff = 0.0f, camZoom = 1.0f;
    float camDolly = 0.0f;
    int   camFit = 1;
    int   camFitN = 0;

    setupCallbacks();

    scePowerSetClockFrequency(333, 333, 166);

    {
        SceKernelModuleInfo mi;
        SceUID id;

        memset(&mi, 0, sizeof(mi));
        mi.size = sizeof(mi);
        id = sceKernelGetModuleIdByAddress((void *)&main);
        if (id >= 0 && sceKernelQueryModuleInfo(id, &mi) >= 0) {
            selfBytes = (unsigned int)(mi.text_size + mi.data_size + mi.bss_size);
        }
        if (selfBytes == 0u) selfBytes = 1u;
    }

    memTotalBoot = selfBytes + (unsigned int)sceKernelTotalFreeMemSize();
    if (memTotalBoot == 0u) memTotalBoot = 1u;

    gfxInit();
    texInit();

    scenesTableInit();
    scenesLoadPack();
    {
        int before = g_sceneCount;

        packScenes = g_sceneCount - before;
    }

    scenesOverlayEnable(hudOn);

    gfxBeginFrame(0xFF0A0A0E);
    gfxMode2D();
    fontMjDrawText(SCR_W / 2 - fontMjWidth("BUILDING GEOMETRY", 1.0f) * 0.5f, 128.0f,
                   "BUILDING GEOMETRY", C4(0x90, 0xE0, 0xB0, 0xFF), 1.0f);
    gfxEndFrame();
    scenesPrewarm();

    if (g_sceneCount <= 0) {
        sceCtrlSetSamplingCycle(0);
        sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);
        for (;;) {
            unsigned int t = sceKernelGetSystemTimeLow();
            int blink = (int)((t / 400000u) & 1u);

            const char *t2 = "NOT FOUND";
            const char *sub = "the scene table is missing";

            switch (scenesPackError()) {
            case 2: t2 = "BAD FILE";    sub = "not a GMAP pack"; break;
            case 3: t2 = "BAD VERSION"; sub = "this build reads v4 / v5 packs"; break;
            case 4: t2 = "TOO BIG";     sub = "pack exceeds EBOOT capacity"; break;
            case 5: t2 = "READ ERROR";  sub = "read failed, try copying it again"; break;
            default: break;
            }

            gfxBeginFrame(0xFF05060Au);
            gfxMode2D();
            gfxRect(0, 0, SCR_W, 1, C4(0x2A, 0x32, 0x3A, 0xFF));

            fontMjDrawText(8.0f, 6.0f, "GE DEMO", C4(0x50, 0x5C, 0x68, 0xFF), 1.0f);
            fontMjDrawText(SCR_W - 8.0f - fontMjWidth("v1.0", 1.0f), 6.0f, "v1.0",
                           C4(0x50, 0x5C, 0x68, 0xFF), 1.0f);

            fontMjDrawText(SCR_W / 2 - fontMjWidth("MAPS.BIN", 2.0f) * 0.5f, 72.0f,
                           "MAPS.BIN", blink ? C4(0xFF, 0xD2, 0x3A, 0xFF) : C4(0xC8, 0x9C, 0x20, 0xFF), 2.0f);
            fontMjDrawText(SCR_W / 2 - fontMjWidth(t2, 2.0f) * 0.5f, 98.0f,
                           t2, blink ? C4(0xFF, 0xD2, 0x3A, 0xFF) : C4(0xC8, 0x9C, 0x20, 0xFF), 2.0f);

            fontMjDrawText(SCR_W / 2 - fontMjWidth(sub, 1.0f) * 0.5f, 132.0f,
                           sub, C4(0x8A, 0x96, 0xA2, 0xFF), 1.0f);

            fontMjDrawText(SCR_W / 2 - fontMjWidth("copy it to  ms0:/PSP/GAME/GE_DEMO/", 1.0f) * 0.5f, 154.0f,
                           "copy it to  ms0:/PSP/GAME/GE_DEMO/", C4(0xD0, 0xD8, 0xE0, 0xFF), 1.0f);
            fontMjDrawText(SCR_W / 2 - fontMjWidth("then SELECT+START to reload", 1.0f) * 0.5f, 168.0f,
                           "then SELECT+START to reload", C4(0x6E, 0x78, 0x84, 0xFF), 1.0f);

            fontMjDrawText(8.0f, SCR_H - 12.0f, "tried: GE_DEMO/MAPS.BIN, /MAPS.BIN, lowercase",
                           C4(0x40, 0x48, 0x52, 0xFF), 1.0f);
            gfxEndFrame();

            sceCtrlPeekBufferPositive(&pad, 1);
            if (pad.Buttons & PSP_CTRL_HOME) break;
            if ((pad.Buttons & (PSP_CTRL_SELECT | PSP_CTRL_START)) == (PSP_CTRL_SELECT | PSP_CTRL_START)) {
                scenesReloadPack();
                if (g_sceneCount > 0) break;
            }
        }
        if (g_sceneCount <= 0) { gfxShutdown(); sceKernelExitGame(); return 0; }
    }

    sceCtrlSetSamplingCycle(0);
    sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);
    scenesSetView(0.0f, 0.0f, 0.0f, 1.0f);

#ifdef AUTODEMO
    index = 21;
#endif

    while (!exitRequest) {
        if (index != lastIndex) {
            scenesSceneEnter(index); lastIndex = index;
            gProfFill = 0;
            { int k; for (k = 0; k < PROF_N; k++) gProf[k] = 0.0f; }
            loading = 1; loadFrames = 0;
        }
        scenesAssetPump();

        if (loading) {
            float ap;

            loadFrames++;
            ap = scenesAssetProgress();
            {
                float tp = (float)loadFrames / 26.0f;
                float pct = ap < tp ? ap : tp;

                if (tp > 1.0f) tp = 1.0f;
                if (loadFrames >= 26 && ap >= 1.0f) loading = 0;
                gfxBeginFrame(0xFF05060Au);
                scenesLoadingDraw(index, pct);
                gfxEndFrame();
            }
            sceCtrlPeekBufferPositive(&pad, 1);
            old = pad.Buttons;
            if (pad.Buttons & PSP_CTRL_HOME) break;
            if (!loading) {  }
            else continue;
        }

        const Scene *s = &g_scenes[index];

        unsigned int t0 = sceKernelGetSystemTimeLow();
        unsigned int t1, t2, tp;

        scenesSetFrame(frame);
        gfxBeginFrame(s->clearColor);
        gfxStatReset();
        tp = sceKernelGetSystemTimeLow();
        gSegUs[1] = tp - t0;
        profAdd(1, gSegUs[1]);

        scenesDrawScene(index, frame);
        gfxMinYEnd();
        t2 = sceKernelGetSystemTimeLow();
        gSegUs[2] = t2 - tp;
        profAdd(2, gSegUs[2]);
        profAdd(3, (unsigned int)(g_scenesGridMs * 1000.0f));

        scenesOverlay();
        tp = sceKernelGetSystemTimeLow();
        gSegUs[4] = tp - t2;
        profAdd(4, gSegUs[4]);

        drawHud(index, paused);
        t1 = sceKernelGetSystemTimeLow();
        gSegUs[5] = t1 - tp;
        profAdd(5, gSegUs[5]);
        gfxEndFrame();
        t2 = sceKernelGetSystemTimeLow();
        gSegUs[3] = (unsigned int)(g_scenesGridMs * 1000.0f);
        gSegUs[6] = gfxGeUs();
        gSegUs[7] = gfxWaitUs();
        gSegUs[8] = gfxSwapUs();
        profAdd(6, gSegUs[6]);
        profAdd(7, gSegUs[7]);
        profAdd(8, gSegUs[8]);

        profAdd(0, gSegUs[1] + gSegUs[2] + gSegUs[4] + gSegUs[5]
                   + gSegUs[6] + gSegUs[7] + gSegUs[8]);
        if (gProfFill < 8) gProfFill++;

        {
            unsigned int down;
            unsigned int up;
            unsigned int now;
            int lx, ly;
            float dt;
            int hotFired = 0;

            sceCtrlPeekBufferPositive(&pad, 1);
            now = pad.Buttons;
            lx = pad.Lx;
            ly = pad.Ly;

            down = now & ~old;
            up   = old & ~now;

            dt = (float)gfxPeriodUs() * 0.000001f;
            if (dt > 0.050f) dt = 0.050f;
            if (dt < 0.001f) dt = 0.001f;

            {
                unsigned int t = sceKernelGetSystemTimeLow();

                if (down & PSP_CTRL_START) {
                    startHeld = 1;
                    startFired = 0;
                    startDownT = t;
                }

                if (startHeld && !startFired && (now & PSP_CTRL_START) &&
                    !(now & PSP_CTRL_SELECT) && t - startDownT >= 800000u) {
                    hudOn = !hudOn;
                    scenesOverlayEnable(hudOn);
                    startFired = 1;
                }
            }

            t2 = sceKernelGetSystemTimeLow();
            gfxSetSegments(t1 - t0, t2 - t1);
            old = now;

            if ((down & PSP_CTRL_START)  && (now & PSP_CTRL_SELECT)) selHot = 1;
            if ((down & PSP_CTRL_SELECT) && (now & PSP_CTRL_START))  selHot = 1;
            if (selHot && (up & (PSP_CTRL_SELECT | PSP_CTRL_START))) {
                int n = scenesReloadPack();

                hotFired = 1;
                selHot = 0;
                if (n > 0) {
                    startHeld = 0; startFired = 0;
                    if (index >= n) index = 0;
                    lastIndex = -1;
                    loading = 1; loadFrames = 0; frame = 0;
                    scenesResetView();
                    camYaw = camPitch = camOff = camDolly = 0.0f; camZoom = 1.0f;
                    scenesSelfSet(0.0f, 0.0f);
                    camFit = 1; camFitN = 0;
                    old = now;
                    continue;
                }
            }

            if (up & PSP_CTRL_RIGHT) {
                index = (index + 1) % g_sceneCount;
                scenesResetView();
                camYaw = camPitch = camOff = camDolly = 0.0f; camZoom = 1.0f;
                scenesSelfSet(0.0f, 0.0f);
                camFit = 1; camFitN = 0;
            }
            if (up & PSP_CTRL_LEFT) {
                index = (index + g_sceneCount - 1) % g_sceneCount;
                scenesResetView();
                camYaw = camPitch = camOff = camDolly = 0.0f; camZoom = 1.0f;
                scenesSelfSet(0.0f, 0.0f);
                camFit = 1; camFitN = 0;
            }

            if (!hotFired && (up & PSP_CTRL_START) && !startFired) paused = !paused;
            if (up & PSP_CTRL_START) { startHeld = 0; startFired = 0; }
            if (!hotFired && (up & PSP_CTRL_SELECT)) {
                lastIndex = -1;
                frame = 0;
                scenesResetView();
                camYaw = camPitch = camOff = camDolly = 0.0f; camZoom = 1.0f;
                scenesSelfSet(0.0f, 0.0f);
                camFit = 1; camFitN = 0;
            }

            if (now & PSP_CTRL_UP) {
                camDolly += 2.4f * dt;
                camFit = 0; camFitN = 0;
            }
            if (now & PSP_CTRL_DOWN) {
                camDolly -= 2.4f * dt;
                camFit = 0; camFitN = 0;
            }
            if (camDolly >  400.0f) camDolly =  400.0f;
            if (camDolly < -400.0f) camDolly = -400.0f;

            if (camFit && scenesIs3D()) {
                camFitN++;
                if (camFitN > 2) {
                    camOff = scenesFitOff();
                    camFit = 0;
                }
            }

            if (now & PSP_CTRL_LTRIGGER) camZoom -= 0.05f;
            if (now & PSP_CTRL_RTRIGGER) camZoom += 0.05f;
            if (camZoom < 0.50f) camZoom = 0.50f;
            if (camZoom > 5.00f) camZoom = 5.00f;

            if (scenesIs3D()) {
                if (now & PSP_CTRL_TRIANGLE) scenesAddSelfLook(0.0f,  1.15f * dt);
                if (now & PSP_CTRL_CROSS)    scenesAddSelfLook(0.0f, -1.15f * dt);
                if (now & PSP_CTRL_SQUARE)   scenesAddSelfLook(-1.55f * dt, 0.0f);
                if (now & PSP_CTRL_CIRCLE)   scenesAddSelfLook( 1.55f * dt, 0.0f);

            }

            lx = (int)pad.Lx - 128;
            ly = (int)pad.Ly - 128;
            if (scenesIs3D()) {
                float nx = 0.0f, ny = 0.0f;

                if (lx >  26) nx = (float)(lx -  26) / 101.0f;
                if (lx < -26) nx = (float)(lx +  26) / 101.0f;
                if (ly >  26) ny = (float)(ly -  26) / 101.0f;
                if (ly < -26) ny = (float)(ly +  26) / 101.0f;
                if (nx >  1.0f) nx =  1.0f;
                if (nx < -1.0f) nx = -1.0f;
                if (ny >  1.0f) ny =  1.0f;
                if (ny < -1.0f) ny = -1.0f;

                camYaw   += nx * 1.55f * dt;
                camPitch -= ny * 1.15f * dt;
                if (camPitch >  1.5707963f) camPitch =  1.5707963f;
                if (camPitch < -1.5707963f) camPitch = -1.5707963f;
            }

            while (camYaw >  6.2831853f) camYaw -= 6.2831853f;
            while (camYaw < -6.2831853f) camYaw += 6.2831853f;

            scenesSetView(camYaw, camPitch, camOff, camZoom);
            scenesSetDolly(camDolly);
        }

#ifdef AUTODEMO

        {
            static unsigned int autoNext = 0;
            unsigned int nowUs = sceKernelGetSystemTimeLow();
            if (autoNext == 0) autoNext = nowUs + 4600000u;
            if (nowUs >= autoNext) {
                autoNext = nowUs + 4600000u;
                index = (index + 1) % g_sceneCount;
                scenesResetView();
                camYaw = camPitch = camOff = camDolly = 0.0f; camZoom = 1.0f;
                camFit = 1; camFitN = 0;
            }
        }
#endif

        if (!paused) frame++;
    }

    gfxShutdown();
    sceKernelExitGame();
    return 0;
}
