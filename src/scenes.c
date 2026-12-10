#include <pspkernel.h>
#include <pspiofilemgr.h>
#include <pspgu.h>
#include <pspgum.h>
#include <string.h>
#include <math.h>

#include "gfx.h"
#include "scenes.h"

#define sceGuDrawArray(p, v, c, i, vt)  gfxDrawArrayStat((p), (v), (c), (i), (vt))

#define CAM_PIVOT_Z  (-4.2f)
#define CAM_BASE_D   4.2f

static float camYaw   = 0.0f;
static float camPitch = 0.0f;
static float camOff   = 0.0f;
static float camZoom  = 1.0f;
static float camDolly = 0.0f;

static float s_eyeX = 0.0f, s_eyeY = 0.0f, s_eyeZ = 0.0f;
static float s_fx = 0.0f, s_fy = 0.0f, s_fz = 0.0f;
static float s_eyeReach = 0.0f, s_dolPrev = 0.0f;
static float s_selfY0 = 0.0f, s_selfP0 = 0.0f;
static int   s_eyeValid = 0;
static float s_inYaw = 0.0f, s_inPitch = 0.0f, s_inDol = 0.0f;

static float lookYaw  = 0.0f;
static float lookPitch= 0.0f;

static unsigned int s_litMask = 0u;
static float pivX = 0.0f, pivY = 0.0f, pivZ = CAM_PIVOT_Z;
static float pivAX = 0.0f, pivAY = 0.0f, pivAZ = 0.0f;
static int   pivN = 0;

static float bbMin[3] = {  1.0e9f,  1.0e9f,  1.0e9f };
static float bbMax[3] = { -1.0e9f, -1.0e9f, -1.0e9f };
static float fsin(float a);
static float fcos(float a);

static float s_fitOff = 0.0f;
static float bbR      = 0.0f;

#define FIT_TANV    0.700208f
#define FIT_TANH    1.235662f
#define FIT_MARGIN  1.35f

#define OBJ_MAX_FWD 8
static int   s_objN;
static int   camIs3D;

static float g_wv[3] = { 0.0f, 0.0f, 0.0f };
static int   s_skipFrames = 0;
static float eyeY_world = 0.0f;

static float s_selfYaw = 0.0f;
static float s_selfPitch = 0.0f;

static float s_groundY = -0.70f;

static int   s_camLatched = 0;
static float s_latPiv[3];
static float s_latFit = 0.0f;
static float s_latLift = 0.0f;
static float s_latWx = 0.0f, s_latWy = 0.0f, s_latWz = 0.0f;

void scenesGround(float y) { s_groundY = y; }
static float s_objPiv[OBJ_MAX_FWD][3];
static float s_objRad[OBJ_MAX_FWD];

static void pivNoteR(float x, float y, float z, float r)
{
    int k;

    if (r > bbR) bbR = r;

    pivAX += x; pivAY += y; pivAZ += z; pivN++;

    for (k = 0; k < 3; k++) {
        float c = (k == 0) ? x : ((k == 1) ? y : z);
        if (c < bbMin[k]) bbMin[k] = c;
        if (c > bbMax[k]) bbMax[k] = c;
    }
}

void scenesSetFrame(unsigned int frame)
{
    (void)frame;

    if (s_skipFrames > 0) {
        s_skipFrames--;
        pivAX = pivAY = pivAZ = 0.0f; pivN = 0;
        bbR = 0.0f;
        bbMin[0] = bbMin[1] = bbMin[2] =  1.0e9f;
        bbMax[0] = bbMax[1] = bbMax[2] = -1.0e9f;
        s_objN = 0;
        s_litMask = 0u;
        return;
    }

    if (pivN > 0) {
        pivX = pivAX / (float)pivN;
        pivY = pivAY / (float)pivN;
        pivZ = pivAZ / (float)pivN;

        if (pivN == 0) {

            s_fitOff = 0.0f;
        } else if (bbMin[0] <= bbMax[0]) {

            {
                float ex = 0.0f, ey = 0.0f;
                int c;

                for (c = 0; c < 8; c++) {
                    float dx = ((c & 1) ? bbMax[0] : bbMin[0]) - pivX;
                    float dy = ((c & 2) ? bbMax[1] : bbMin[1]) - pivY;

                    if (dx < 0.0f) dx = -dx;
                    if (dy < 0.0f) dy = -dy;
                    if (dx > ex) ex = dx;
                    if (dy > ey) ey = dy;
                }
                ex += bbR;
                ey += bbR;
                if (ex < 0.55f) ex = 0.55f;
                if (ey < 0.55f) ey = 0.55f;

                {
                    float tanV = FIT_TANV;
                    float tanH = FIT_TANV * (float)SCR_W / (float)SCR_H;
                    float dv   = ey / tanV;
                    float dh   = ex / tanH;
                    float d    = (dv > dh) ? dv : dh;

                    d *= FIT_MARGIN;
                    s_fitOff = d - CAM_BASE_D;
                }
            }

            if (s_fitOff < -1.60f) s_fitOff = -1.60f;
            if (s_fitOff >  60.0f) s_fitOff =  60.0f;
        }
    } else {
        s_fitOff = 0.0f;
    }

    {
        float minY = 1.0e9f;

        if (camIs3D && gfxMinYValid()) minY = gfxMinY();
        else                           minY = -s_groundY;

        if (!camIs3D) {
            g_wv[0] = g_wv[1] = g_wv[2] = 0.0f;
        } else if (minY > 1.0e8f) {

            g_wv[0] = -pivX; g_wv[1] = s_groundY; g_wv[2] = -pivZ;
        } else {
            g_wv[0] = -pivX;
            g_wv[1] = -minY;
            g_wv[2] = -pivZ;
            if (g_wv[0] >  60.0f) g_wv[0] =  60.0f;
            if (g_wv[0] < -60.0f) g_wv[0] = -60.0f;
            if (g_wv[2] >  60.0f) g_wv[2] =  60.0f;
            if (g_wv[2] < -60.0f) g_wv[2] = -60.0f;
            if (g_wv[1] >  8.0f) g_wv[1] =  8.0f;
            if (g_wv[1] < -8.0f) g_wv[1] = -8.0f;
            if (g_wv[1] > -0.02f && g_wv[1] < 0.02f) g_wv[1] = 0.0f;
        }
    }

    if (camIs3D) {

        if (!s_camLatched && pivN >= 2 && bbMin[0] <= bbMax[0]) {
            s_latPiv[0] = pivX; s_latPiv[1] = pivY; s_latPiv[2] = pivZ;
            s_latFit  = s_fitOff;
            s_latLift = 0.0f;
            s_latWx   = g_wv[0]; s_latWy = g_wv[1]; s_latWz = g_wv[2];
            s_camLatched = 1;
        } else if (s_camLatched) {
            pivX = s_latPiv[0]; pivY = s_latPiv[1]; pivZ = s_latPiv[2];
            s_fitOff  = s_latFit;
            g_wv[0] = s_latWx; g_wv[1] = s_latWy; g_wv[2] = s_latWz;
        }
    }

    pivAX = pivAY = pivAZ = 0.0f;
    pivN = 0;
    bbR  = 0.0f;
    bbMin[0] = bbMin[1] = bbMin[2] =  1.0e9f;
    bbMax[0] = bbMax[1] = bbMax[2] = -1.0e9f;
    s_litMask = 0u;
}

float scenesLift(void) { return g_wv[1]; }
void  scenesAddSelfLook(float dy, float dp)
{

    s_selfYaw += dy;
    s_selfPitch += dp;
    while (s_selfYaw >  6.2831853f) s_selfYaw -= 6.2831853f;
    while (s_selfYaw < -6.2831853f) s_selfYaw += 6.2831853f;
    if (s_selfPitch >  1.5707963f) s_selfPitch =  1.5707963f;
    if (s_selfPitch < -1.5707963f) s_selfPitch = -1.5707963f;
}
void  scenesSelfLook(float *y, float *p) { *y = s_selfYaw; *p = s_selfPitch; }
void  scenesSelfSet(float y, float p) { s_selfYaw = y; s_selfPitch = p; }

void scenesSetView(float yaw, float pitch, float off, float zoom)
{

    while (yaw >  6.2831853f) yaw -= 6.2831853f;
    while (yaw < -6.2831853f) yaw += 6.2831853f;
    if (pitch >  1.5707963f) pitch =  1.5707963f;
    if (pitch < -1.5707963f) pitch = -1.5707963f;
    camYaw = yaw;
    camPitch = pitch;
    camOff = off;
    camZoom = zoom;
}

void scenesSetDolly(float d) { camDolly = d; }
float scenesFitOff(void)      { return s_fitOff; }

void scenesResetView(void)
{
    s_eyeValid = 0;
    camYaw = 0.0f;
    camPitch = 0.0f;
    camOff = 0.0f;
    camDolly = 0.0f;
    camZoom = 1.0f;
    lookYaw = 0.0f;
    lookPitch = 0.0f;
}

int   scenesIs3D(void)    { return camIs3D; }
float scenesZoom(void)    { return camZoom; }
float scenesYaw(void)     { return camYaw; }
float scenesPitch(void)   { return camPitch; }
float scenesLookYaw(void)   { return lookYaw; }
float scenesLookPitch(void) { return lookPitch; }

void scenesSetLook(float yaw, float pitch)
{

    while (yaw >  6.2831853f) yaw -= 6.2831853f;
    while (yaw < -6.2831853f) yaw += 6.2831853f;
    if (pitch >  1.5707963f) pitch =  1.5707963f;
    if (pitch < -1.5707963f) pitch = -1.5707963f;
    lookYaw = yaw;
    lookPitch = pitch;
}
#include "tex.h"
#include "models_data.h"

#define sceGumMatrixMode(m)  (gfxMTMode((m)),  sceGumMatrixMode((m)))
#define sceGumLoadIdentity() (gfxMTLoadIdentity(), sceGumLoadIdentity())
#define sceGumTranslate(v)   (gfxMTTranslate((v)->x, (v)->y, (v)->z), sceGumTranslate((v)))
#define sceGumScale(v)       (gfxMTScale((v)->x, (v)->y, (v)->z), sceGumScale((v)))
#define sceGumRotateX(a)     (gfxMTRotateX((a)), sceGumRotateX((a)))
#define sceGumRotateY(a)     (gfxMTRotateY((a)), sceGumRotateY((a)))
#define sceGumRotateZ(a)     (gfxMTRotateZ((a)), sceGumRotateZ((a)))
#define sceGumPushMatrix()   (gfxMTPush(), sceGumPushMatrix())
#define sceGumPopMatrix()    (gfxMTPop(), sceGumPopMatrix())

#define VFMT3D (GU_VERTEX_32BITF | GU_NORMAL_32BITF | GU_COLOR_8888 | GU_TEXTURE_32BITF)
#define VFMT_TEX (GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF)
#define VFMT_COL (GU_COLOR_8888 | GU_VERTEX_32BITF)

typedef char vfmt_chk_col[(sizeof(ColorVertex) == 16) ? 1 : -1];
typedef char vfmt_chk_tex[(sizeof(TexVertex)   == 24) ? 1 : -1];
typedef char vfmt_chk_3d [(sizeof(Vertex)      == 36) ? 1 : -1];

static ScePspFVector3 lightDir[4] = {
    { -0.90f,  0.00f,  0.44f },
    {  0.90f,  0.00f,  0.44f },
    {  0.00f,  0.90f,  0.44f },
    {  0.00f, -0.90f,  0.44f },
};

static unsigned int lightDiffuse[4] = {
    C4(0xF0, 0xEE, 0xF6, 0xFF),
    C4(0xFF, 0x24, 0x1C, 0xFF),
    C4(0x28, 0xFF, 0x34, 0xFF),
    C4(0x2C, 0x50, 0xFF, 0xFF)
};

static unsigned int lightSpecular[4] = {
    C4(0xFF, 0xFF, 0xFF, 0xFF),
    C4(0xFF, 0x90, 0x80, 0xFF),
    C4(0x90, 0xFF, 0x98, 0xFF),
    C4(0x98, 0xA8, 0xFF, 0xFF)
};

static float fsin(float a);
static float fcos(float a);
static unsigned int hueColF(float t, unsigned int a);

static float camF[3] = { 0.0f, 0.0f, -1.0f };
static float camReach = 4.2f;
static int   g_gridOn = 1;
static float camU[3] = { 0.0f, 1.0f,  0.0f };

static unsigned int s_ltNow = 0;

#define OBJ_MAX OBJ_MAX_FWD

static float s_ltOff[4][3];
static float s_ltUnit[4][3];
static unsigned int s_rigMask = 0;
static unsigned int s_rigAim  = 0;

static const float LT_W [4] = { 0.17f, 0.29f, 0.43f, 0.61f };
static const float LT_PH[4] = { 0.00f, 2.11f, 4.37f, 5.62f };
static const float LT_R [4] = { 1.05f, 1.38f, 1.71f, 2.04f };
static const float LT_VW[4] = { 0.23f, 0.37f, 0.53f, 0.71f };
static const float LT_VP[4] = { 0.90f, 2.62f, 4.09f, 0.35f };
static const float LT_SV[4] = { 0.30f, 0.37f, 0.44f, 0.51f };
static const float LT_SF[4] = { 0.86f, 0.82f, 0.78f, 0.74f };
static const float LT_H0[4] = { 0.00f, 0.23f, 0.47f, 0.72f };
static const float LT_HS[4] = { 0.032f, 0.047f, 0.061f, 0.078f };
static const float LT_SP[4] = { 0.06f, 0.10f, 0.14f, 0.19f };

static void markDirLight(int i, float dx, float dy, float dz);
static void lightAim(float px, float py, float pz, float rad);

static void lightUpdate(unsigned int nowUs)
{

    float t = (float)(unsigned int)nowUs * 0.000001f;
    int i;

    for (i = 0; i < 4; i++) {
        float ph = t * LT_W[i] + LT_PH[i];
        float vb = t * LT_VW[i] + LT_VP[i];
        float rr = LT_R[i];
        float sw = 0.75f * rr * fcos(ph);
        float sv = LT_SV[i] * rr * fsin(vb) + LT_SF[i] * rr * 0.55f;

        float dx = sw;
        float dy = sv;

        float dz = 0.75f * rr * fsin(ph) * LT_SF[i] + 0.45f * rr;
        float d  = sqrtf(dx * dx + dy * dy + dz * dz);

        if (d < 1.0e-4f) d = 1.0f;
        s_ltOff[i][0] = dx / d;
        s_ltOff[i][1] = dy / d;
        s_ltOff[i][2] = dz / d;

        lightDiffuse[i]  = hueColF(LT_H0[i] + t * LT_HS[i], 0xFFu);
        lightSpecular[i] = hueColF(LT_H0[i] + t * LT_HS[i] + LT_SP[i], 0xFFu);
    }
}

static void lightAim(float px, float py, float pz, float rad)
{
    unsigned int bits = s_rigAim & s_rigMask;
    float br = rad * 1.65f + 0.30f;
    int i;

    if (br < 0.80f) br = 0.80f;
    if (br > 3.20f) br = 3.20f;

    if (s_objN < OBJ_MAX) {
        s_objPiv[s_objN][0] = px;
        s_objPiv[s_objN][1] = py;
        s_objPiv[s_objN][2] = pz;
        s_objRad[s_objN] = br;
        s_objN++;
    }

    for (i = 0; i < 4; i++) {
        if (!(bits & (1u << i))) continue;

        lightDir[i].x = s_ltOff[i][0];
        lightDir[i].y = s_ltOff[i][1];
        lightDir[i].z = s_ltOff[i][2];

        s_ltUnit[i][0] = s_ltOff[i][0];
        s_ltUnit[i][1] = s_ltOff[i][1];
        s_ltUnit[i][2] = s_ltOff[i][2];

        sceGuLight(i, GU_DIRECTIONAL, GU_DIFFUSE_AND_SPECULAR, &lightDir[i]);
    }
}

static void setLightDiffuse(int i, unsigned int c)
{
    lightDiffuse[i] = c;
    sceGuLightColor(i, GU_DIFFUSE, c);
}

static void setupLightMask(unsigned int mask, int separateSpecular)
{
    int i;
    unsigned int now = (unsigned int)sceKernelGetSystemTimeLow();

    if (now != s_ltNow) {
        s_ltNow = now;
        lightUpdate(now);
    }

    s_litMask |= mask;
    s_rigMask |= mask;
    s_rigAim   = mask;

    sceGuEnable(GU_LIGHTING);
    sceGuLightMode(separateSpecular ? GU_SEPARATE_SPECULAR_COLOR : GU_SINGLE_COLOR);

    for (i = 0; i < 4; i++) {
        if (mask & (1u << i)) {
            sceGuEnable(GU_LIGHT0 + i);

            sceGuLightColor(i, GU_DIFFUSE, lightDiffuse[i]);
            sceGuLightColor(i, GU_SPECULAR, lightSpecular[i]);
            sceGuLightAtt(i, 0.0f, 1.0f, 0.0f);

            { ScePspFVector3 dv; dv.x = s_ltOff[i][0]; dv.y = s_ltOff[i][1]; dv.z = s_ltOff[i][2];
              sceGuLight(i, GU_DIRECTIONAL, 3, &dv); }
        } else {
            sceGuDisable(GU_LIGHT0 + i);
        }
    }

    if (separateSpecular) {
        sceGuAmbient(C4(0x30, 0x30, 0x3A, 0xFF));
        sceGuModelColor(C4(0, 0, 0, 0xFF),
                        C4(0x40, 0x40, 0x40, 0xFF),
                        C4(0xFF, 0xFF, 0xFF, 0xFF),
                        C4(0xFF, 0xFF, 0xFF, 0xFF));
    } else {

        sceGuAmbient(C4(0x22, 0x22, 0x2A, 0xFF));
        sceGuModelColor(C4(0, 0, 0, 0xFF),
                        C4(0xFF, 0xFF, 0xFF, 0xFF),
                        C4(0xFF, 0xFF, 0xFF, 0xFF),
                        C4(0, 0, 0, 0xFF));
    }
    sceGuSpecular(40.0f);
}

static void setupLights(int count, int separateSpecular)
{
    setupLightMask((1u << count) - 1u, separateSpecular);
}

static float eyeX = 0.0f, eyeY = 0.0f, eyeZ = 0.0f;
void scenesEye(float *x, float *y, float *z)
{
    *x = eyeX; *y = eyeY; *z = eyeZ;
}

void scenesAngles(float *ax, float *ay, float *az)
{
    float fx = camF[0], fy = camF[1], fz = camF[2];
    float ux = camU[0], uy = camU[1], uz = camU[2];
    float rx = fy * uz - fz * uy;
    float ry = fz * ux - fx * uz;
    float rz = fx * uy - fy * ux;
    float rl = sqrtf(rx * rx + ry * ry + rz * rz);

    if (rl > 1.0e-6f) ry /= rl; else ry = 0.0f;
    if (fy >  1.0f) fy =  1.0f;
    if (fy < -1.0f) fy = -1.0f;
    if (ry >  1.0f) ry =  1.0f;
    if (ry < -1.0f) ry = -1.0f;

    *ax = asinf(fy) * 57.29578f;
    *ay = atan2f(-fx, -fz) * 57.29578f;
    *az = asinf(ry) * 57.29578f;
}

static void ensureHeavy(void);
static void ensureIntro(void);

static float fsin(float a);
static void fsCheck(void);

static ColorVertex *astPtr(int tag);
static ColorVertex *g_astBase[5];
static void          astLoading(int tag);

static void stateBaseline(void)
{
    sceGuDepthRange(65535, 0);
    sceGuDepthOffset(0);
    sceGuShadeModel(GU_SMOOTH);
    sceGuLightMode(GU_SINGLE_COLOR);
}

static void sceneRestore(void)
{
    sceGuOffset(2048 - (SCR_W / 2), 2048 - (SCR_H / 2));
    sceGuViewport(2048, 2048, SCR_W, SCR_H);
    sceGuScissor(0, 0, SCR_W, SCR_H);

    sceGuDisable(GU_STENCIL_TEST);
    sceGuDisable(GU_COLOR_TEST);
    sceGuDisable(GU_COLOR_LOGIC_OP);
    sceGuPixelMask(0x00000000u);
}

static void enter3D(void)
{
    stateBaseline();
    gfxMinYBegin();

    ensureIntro();
    fsCheck();
    ScePspFVector3 eye, lookAt, up;
    float cp, sp, cy, sy;
    float bx, by, bz, fx, fy, fz, reach, farz;

    {

        float ey2 = camYaw + lookYaw;
        float ep2 = camPitch + lookPitch;

        lookYaw   = 0.0f;
        lookPitch = 0.0f;

        if (ep2 >  1.5707963f) ep2 =  1.5707963f;
        if (ep2 < -1.5707963f) ep2 = -1.5707963f;
        while (ey2 >  6.2831853f) ey2 -= 6.2831853f;
        while (ey2 < -6.2831853f) ey2 += 6.2831853f;
        camYaw = ey2;
        camPitch = ep2;
    }

    {
        float a = camYaw + s_selfYaw;
        float p = camPitch + s_selfPitch;

        if (p >  1.5707963f) p =  1.5707963f;
        if (p < -1.5707963f) p = -1.5707963f;
        while (a >  6.2831853f) a -= 6.2831853f;
        while (a < -6.2831853f) a += 6.2831853f;
        cp = fcos(p); sp = fsin(p);
        cy = fcos(a); sy = fsin(a);
    }

    bx = sy * cp; by = sp; bz = cy * cp;

    camIs3D = 1;

    reach = CAM_BASE_D + camOff;
    if (reach < 0.35f) reach = 0.35f;
    camReach = reach;

    {
        float ux, uy, uz, ul;

        fx = -bx; fy = -by; fz = -bz;

        ux = -fx * fy;  uy = 1.0f - fy * fy;  uz = -fz * fy;
        ul = sqrtf(ux * ux + uy * uy + uz * uz);
        if (ul < 1.0e-4f) {

            float ay = camYaw + s_selfYaw;
            float sa = fsin(ay), ca = fcos(ay);
            float sg = (fy < 0.0f) ? -1.0f : 1.0f;

            ux = sg * sa; uy = 0.0f; uz = sg * ca;
            ul = sqrtf(ux * ux + uz * uz);
            if (ul < 1.0e-4f) { ux = 0.0f; uy = 0.0f; uz = -1.0f; ul = 1.0f; }
        }
        ux /= ul; uy /= ul; uz /= ul;

        up.x = ux; up.y = uy; up.z = uz;

        camF[0] = fx; camF[1] = fy; camF[2] = fz;
        camU[0] = ux; camU[1] = uy; camU[2] = uz;
    }

    {
        float rad = reach + camDolly;

        if (rad < 0.35f) rad = 0.35f;

        s_fx = pivX; s_fy = pivY; s_fz = pivZ;
        s_eyeX = pivX + rad * bx;
        s_eyeY = pivY + rad * by;
        s_eyeZ = pivZ + rad * bz;
        s_eyeReach = rad;
        s_dolPrev  = camDolly;
        s_inYaw    = camYaw;
        s_inPitch  = camPitch;
        s_inDol    = camDolly;
        s_selfY0   = s_selfYaw;
        s_selfP0   = s_selfPitch;
        s_eyeValid = 1;
        camReach   = rad;
    }

    eyeX = s_eyeX;
    eyeY = s_eyeY;
    eyeZ = s_eyeZ;

    eye.x = eyeX + g_wv[0];
    eye.y = eyeY + g_wv[1];
    eye.z = eyeZ + g_wv[2];

    lookAt.x = eye.x + fx;
    lookAt.y = eye.y + fy;
    lookAt.z = eye.z + fz;

    eyeY_world = eyeY;

    farz = 45.0f;
    {
        float span = reach + ((camDolly < 0.0f) ? -camDolly : camDolly);

        if (span * 3.0f > farz) farz = span * 3.0f;
    }
    if (farz > 3000.0f) farz = 3000.0f;

    sceGumMatrixMode(GU_PROJECTION);
    sceGumLoadIdentity();
    sceGumPerspective(70.0f / camZoom, (float)SCR_W / (float)SCR_H, 0.50f, farz);
    sceGumUpdateMatrix();

    sceGumMatrixMode(GU_VIEW);
    sceGumLoadIdentity();
    sceGumLookAt(&eye, &lookAt, &up);

    if (g_wv[0] != 0.0f || g_wv[1] != 0.0f || g_wv[2] != 0.0f) {
        ScePspFVector3 wT = { g_wv[0], g_wv[1], g_wv[2] };

        sceGumTranslate(&wT);
    }
    sceGumUpdateMatrix();

    sceGumMatrixMode(GU_MODEL);
    sceGumLoadIdentity();
    sceGumUpdateMatrix();

    sceGuEnable(GU_DEPTH_TEST);
    sceGuEnable(GU_CULL_FACE);

    sceGuDepthMask(GU_FALSE);

    s_rigMask = 0u;
    s_rigAim  = 0u;
    s_objN    = 0;
}

static void enter2D(void)
{
    gfxMinYEnd();
    camIs3D = 0;
    s_rigMask = 0u;
    s_rigAim  = 0u;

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

    sceGuDepthMask(GU_FALSE);
}

static float flattenTilt(float rx)
{
    return (rx > -0.8f && rx < 0.8f) ? 0.0f : rx;
}

static void placeModel(float tx, float ty, float tz, float rx, float ry)
{
    ScePspFVector3 t = { tx, ty, tz };

    rx = flattenTilt(rx);
    pivNoteR(tx, ty, tz, 1.45f);

    sceGumMatrixMode(GU_MODEL);
    sceGumLoadIdentity();
    sceGumTranslate(&t);
    sceGumRotateX(rx);
    sceGumRotateY(ry);
    sceGumUpdateMatrix();
    lightAim(tx, ty, tz, 1.45f);
}

static void placeModelS(float tx, float ty, float tz, float rx, float ry, float sc)
{
    ScePspFVector3 t = { tx, ty, tz };

    rx = flattenTilt(rx);
    pivNoteR(tx, ty, tz, 1.45f * ((sc < 0.0f) ? -sc : sc));
    ScePspFVector3 u = { sc, sc, sc };
    sceGumMatrixMode(GU_MODEL);
    sceGumLoadIdentity();
    sceGumTranslate(&t);
    sceGumRotateX(rx);
    sceGumRotateY(ry);
    sceGumScale(&u);
    sceGumUpdateMatrix();
    lightAim(tx, ty, tz, 1.45f * ((sc < 0.0f) ? -sc : sc));
}

static void scClear(unsigned int frame)
{
    (void)frame;
    enter2D();
    gfxRect(0, SCR_H / 2 - 1, SCR_W, 2, 0xFF303848u);
    gfxRect(SCR_W / 2 - 1, 0, 2, SCR_H, 0xFF303848u);
}

static void scPrimitives(unsigned int frame)
{
    ColorVertex *v;
    int i;
    float t = (float)(frame % 120) / 120.0f;

    enter2D();
    sceGuDisable(GU_BLEND);

    v = (ColorVertex *)sceGuGetMemory(24 * sizeof(ColorVertex));
    for (i = 0; i < 24; i++) {
        v[i].color = C4(0x30, 0xE0, 0xFF, 0xFF);
        v[i].x = 22.0f + (float)(i % 12) * 36.0f;
        v[i].y = 36.0f + (float)(i / 12) * 14.0f;
        v[i].z = 0.0f;
    }
    sceGuDrawArray(GU_POINTS, VFMT_COL, 24, 0, v);

    v = (ColorVertex *)sceGuGetMemory(8 * sizeof(ColorVertex));
    for (i = 0; i < 8; i++) {
        v[i].color = C4(0x50, 0xFF, 0x90, 0xFF);
        v[i].x = 20.0f + (float)i * 56.0f;
        v[i].y = 66.0f;
        v[i].z = 0.0f;
    }
    sceGuDrawArray(GU_LINES, VFMT_COL, 8, 0, v);

    v = (ColorVertex *)sceGuGetMemory(32 * sizeof(ColorVertex));
    for (i = 0; i < 32; i++) {
        v[i].color = C4(0xFF, 0xC0, 0x40, 0xFF);
        v[i].x = 10.0f + (float)i * 14.5f;
        v[i].y = 100.0f + 22.0f * (float)((i * 3) % 5) * 0.5f - 20.0f;
        v[i].z = 0.0f;
    }
    sceGuDrawArray(GU_LINE_STRIP, VFMT_COL, 32, 0, v);

    v = (ColorVertex *)sceGuGetMemory(16 * sizeof(ColorVertex));
    for (i = 0; i < 16; i++) {
        v[i].color = (i & 1) ? C4(0x20, 0x50, 0xC0, 0xFF) : C4(0xC0, 0x50, 0x20, 0xFF);
        v[i].x = 10.0f + (float)i * 28.0f;
        v[i].y = 150.0f + ((i & 1) ? 26.0f : -14.0f);
        v[i].z = 0.0f;
    }
    sceGuDrawArray(GU_TRIANGLE_STRIP, VFMT_COL, 16, 0, v);

    v = (ColorVertex *)sceGuGetMemory(14 * sizeof(ColorVertex));
    v[0].color = C4(0xFF, 0xFF, 0xFF, 0xFF);
    v[0].x = 410.0f; v[0].y = 205.0f; v[0].z = 0.0f;
    for (i = 1; i < 14; i++) {
        float a = t * 6.2831853f + (float)(i - 1) * (6.2831853f / 12.0f);
        v[i].color = C4(0x60, 0xFF, 0x60, 0xFF);
        v[i].x = 410.0f + 42.0f * fcos(a);
        v[i].y = 205.0f + 42.0f * fsin(a);
        v[i].z = 0.0f;
    }
    sceGuDrawArray(GU_TRIANGLE_FAN, VFMT_COL, 14, 0, v);
}

static void scCubeFlat(unsigned int frame)
{
    enter3D();
    sceGuDisable(GU_LIGHTING);
    sceGuDisable(GU_TEXTURE_2D);
    sceGuEnable(GU_CULL_FACE);

    placeModel(0.0f, 0.0f, -4.0f, 0.55f, (float)frame * 0.02f);
    sceGuDrawArray(GU_TRIANGLES, VFMT3D, mdl_cube_count, 0, mdl_cube);
}

static void scCullSplit(unsigned int frame)
{
    float yaw = (float)frame * 0.02f;

    enter3D();
    sceGuDisable(GU_LIGHTING);
    sceGuDisable(GU_TEXTURE_2D);
    sceGuDisable(GU_BLEND);

    sceGuScissor(0, 0, SCR_W / 2, SCR_H);
    sceGuDisable(GU_CULL_FACE);
    placeModel(-0.9f, 0.0f, -4.0f, 0.5f, yaw);
    sceGuDrawArray(GU_TRIANGLES, VFMT3D, mdl_cube_count, 0, mdl_cube);

    sceGuScissor(SCR_W / 2, 0, SCR_W / 2, SCR_H);
    sceGuEnable(GU_CULL_FACE);
    placeModel(0.9f, 0.0f, -4.0f, 0.5f, yaw);
    sceGuDrawArray(GU_TRIANGLES, VFMT3D, mdl_cube_count, 0, mdl_cube);

    sceGuScissor(0, 0, SCR_W, SCR_H);
}

static void scLight1(unsigned int frame)
{
    enter3D();
    sceGuDisable(GU_TEXTURE_2D);
    setupLights(1, 0);
    placeModel(0.0f, 0.0f, -4.2f, 0.0f, (float)frame * 0.012f);
    sceGuDrawArray(GU_TRIANGLES, VFMT3D, mdl_sphere_count, 0, mdl_sphere);
}

static void scLight4(unsigned int frame)
{
    int i;

    enter3D();
    sceGuDisable(GU_TEXTURE_2D);

    for (i = 0; i < 4; i++) {
        setupLightMask(1u << i, 0);
        placeModelS(-3.45f + (float)i * 2.30f, 0.0f, -4.2f,
                    0.0f, (float)frame * 0.012f + (float)i, 1.15f);
        sceGuDrawArray(GU_TRIANGLES, VFMT3D, mdl_sphere_count, 0, mdl_sphere);
    }
}

static void scSpecular(unsigned int frame)
{
    int i;

    enter3D();
    sceGuDisable(GU_TEXTURE_2D);

    for (i = 0; i < 2; i++) {
        setupLightMask(1u << i, 1);
        placeModelS(-1.75f + (float)i * 3.50f, 0.0f, -4.2f,
                    0.0f, (float)frame * 0.012f, 1.60f);
        sceGuDrawArray(GU_TRIANGLES, VFMT3D, mdl_sphere_count, 0, mdl_sphere);
    }
}

static void bindChecker(void)
{
    sceGuEnable(GU_TEXTURE_2D);
    sceGuTexMode(GU_PSM_5650, 0, 0, 0);
    sceGuTexFlush();
    sceGuTexImage(0, CHECKER_SIZE, CHECKER_SIZE, CHECKER_SIZE, checker);
    sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
    sceGuTexWrap(GU_REPEAT, GU_REPEAT);
}

static void scTexture(unsigned int frame)
{
    enter3D();
    sceGuDisable(GU_LIGHTING);
    bindChecker();
    sceGuTexFilter(GU_LINEAR, GU_LINEAR);
    sceGuTexLevelMode(GU_TEXTURE_AUTO, 0.0f);

    placeModel(0.0f, 0.0f, -4.0f, 0.35f, (float)frame * 0.02f);
    sceGuDrawArray(GU_TRIANGLES, VFMT3D, mdl_cube_count, 0, mdl_cube);
}

static void scFilterSplit(unsigned int frame)
{
    (void)frame;
    enter2D();
    bindChecker();
    sceGuTexWrap(GU_CLAMP, GU_CLAMP);
    sceGuTexLevelMode(GU_TEXTURE_CONST, 0.0f);

    sceGuScissor(0, 30, SCR_W / 2, SCR_H - 60);
    sceGuTexFilter(GU_NEAREST, GU_NEAREST);
    gfxTexQuad(8, 40, SCR_W / 2 - 16, SCR_H - 110, 0, 0, 1.0f, 1.0f, 0xFFFFFFFFu);

    sceGuScissor(SCR_W / 2, 30, SCR_W / 2, SCR_H - 60);
    sceGuTexFilter(GU_LINEAR, GU_LINEAR);
    gfxTexQuad(SCR_W / 2 + 8, 40, SCR_W / 2 - 16, SCR_H - 110, 0, 0, 1.0f, 1.0f, 0xFFFFFFFFu);

    sceGuScissor(0, 0, SCR_W, SCR_H);
    sceGuDisable(GU_TEXTURE_2D);
}

static void scMipmap(unsigned int frame)
{
    int lv;
    enter2D();
    (void)frame;

    sceGuEnable(GU_TEXTURE_2D);
    sceGuTexMode(GU_PSM_5650, 0, 0, 0);
    sceGuTexFlush();
    sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
    sceGuTexWrap(GU_CLAMP, GU_CLAMP);
    sceGuTexFilter(GU_LINEAR, GU_LINEAR);

    for (lv = 0; lv < 4; lv++) {
        const void *src;
        int size;
        float x = 8.0f + (float)lv * 118.0f;

        switch (lv) {
            case 0:  src = checker;             size = CHECKER_SIZE;      break;
            case 1:  src = checker_mip1;        size = CHECKER_SIZE / 2;  break;
            case 2:  src = checker_mip2;        size = CHECKER_SIZE / 4;  break;
            default: src = checker_mip3;        size = CHECKER_SIZE / 8;  break;
        }

        sceGuTexImage(0, size, size, size, src);
        sceGuTexLevelMode(GU_TEXTURE_CONST, (float)lv);
        gfxTexQuad(x, 60, 110, 140, 0, 0, 1.0f, 1.0f, 0xFFFFFFFFu);
    }

    sceGuDisable(GU_TEXTURE_2D);
}

static void scClut(unsigned int frame)
{
    texAnimClut(frame);
    enter2D();

    sceGuEnable(GU_TEXTURE_2D);
    sceGuTexMode(GU_PSM_T8, 0, 0, 0);
    sceGuTexFlush();
    sceGuTexImage(0, CLUT_SIZE, CLUT_SIZE, CLUT_SIZE, clut_idx);
    sceGuClutMode(GU_PSM_8888, 0, 0xFF, 0);
    sceGuClutLoad(CLUT_COUNT / 8, clut_palette);
    sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
    sceGuTexFilter(GU_NEAREST, GU_NEAREST);
    sceGuTexWrap(GU_CLAMP, GU_CLAMP);

    gfxTexQuad(60, 50, 170, 170, 0, 0, 1.0f, 1.0f, 0xFFFFFFFFu);

    sceGuClutLoad(CLUT_COUNT / 8, clut_palette_b);
    gfxTexQuad(250, 50, 170, 170, 0, 0, 1.0f, 1.0f, 0xFFFFFFFFu);

    sceGuDisable(GU_TEXTURE_2D);
}

static void scAlphaTest(unsigned int frame)
{
    (void)frame;
    enter2D();

    sceGuDisable(GU_TEXTURE_2D);
    gfxRect(24.0f, 44.0f, 192.0f, 184.0f, 0xFF15151Eu);
    gfxRect(264.0f, 44.0f, 192.0f, 184.0f, 0xFF15151Eu);
    gfxRect(239.0f, 44.0f, 2.0f, 184.0f, 0xFF3E4658u);

    sceGuEnable(GU_TEXTURE_2D);
    sceGuTexMode(GU_PSM_4444, 0, 0, 0);
    sceGuTexFlush();
    sceGuTexImage(0, HALFTONE_SIZE, HALFTONE_SIZE, HALFTONE_SIZE, halftone);
    sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
    sceGuTexFilter(GU_LINEAR, GU_LINEAR);
    sceGuTexWrap(GU_CLAMP, GU_CLAMP);

    sceGuDisable(GU_ALPHA_TEST);
    gfxTexQuad(35.0f, 51.0f, 170.0f, 170.0f, 0, 0, 1.0f, 1.0f, 0xFFFFFFFFu);

    sceGuEnable(GU_ALPHA_TEST);
    sceGuAlphaFunc(GU_GREATER, 0x60, 0xFF);
    gfxTexQuad(275.0f, 51.0f, 170.0f, 170.0f, 0, 0, 1.0f, 1.0f, 0xFFFFFFFFu);

    sceGuDisable(GU_ALPHA_TEST);
    sceGuDisable(GU_TEXTURE_2D);
}

static void scDepthSplit(unsigned int frame)
{
    float yaw = (float)frame * 0.02f;

    enter3D();
    sceGuDisable(GU_LIGHTING);
    sceGuDisable(GU_TEXTURE_2D);
    sceGuEnable(GU_CULL_FACE);

    sceGuScissor(0, 0, SCR_W / 2, SCR_H);
    sceGuDisable(GU_DEPTH_TEST);
    placeModel(-0.9f, 0.0f, -4.0f, 0.5f, yaw);
    sceGuDrawArray(GU_TRIANGLES, VFMT3D, mdl_cube_count, 0, mdl_cube);
    placeModel(-0.9f, 0.35f, -5.2f, 0.5f, yaw + 0.6f);
    sceGuDrawArray(GU_TRIANGLES, VFMT3D, mdl_cube_count, 0, mdl_cube);

    sceGuScissor(SCR_W / 2, 0, SCR_W / 2, SCR_H);
    sceGuEnable(GU_DEPTH_TEST);
    placeModel(0.9f, 0.0f, -4.0f, 0.5f, yaw);
    sceGuDrawArray(GU_TRIANGLES, VFMT3D, mdl_cube_count, 0, mdl_cube);
    placeModel(0.9f, 0.35f, -5.2f, 0.5f, yaw + 0.6f);
    sceGuDrawArray(GU_TRIANGLES, VFMT3D, mdl_cube_count, 0, mdl_cube);

    sceGuScissor(0, 0, SCR_W, SCR_H);
}

static void scBlend(unsigned int frame)
{
    int i;
    (void)frame;
    enter2D();
    sceGuEnable(GU_BLEND);
    sceGuDisable(GU_TEXTURE_2D);

    for (i = 0; i < 4; i++) {
        float x = 10.0f + (float)i * 118.0f;

        switch (i) {
            case 0: sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0); break;
            case 1: sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_FIX, 0, 0xFFFFFFFFu); break;
            case 2: sceGuBlendFunc(GU_ADD, GU_OTHER_COLOR, GU_FIX, 0, 0x00000000u); break;
            default: sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_OTHER_COLOR, 0, 0); break;
        }

        sceGuDisable(GU_BLEND);
        gfxRect(x, 50, 108, 150, 0xFF404040u);
        sceGuEnable(GU_BLEND);
        gfxRect(x + 10, 70, 88, 110, C4(0xFF, 0x40, 0x40, 0x80));
    }

    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
}

static void scFog(unsigned int frame)
{
    int i;
    enter3D();
    sceGuEnable(GU_DEPTH_TEST);
    sceGuEnable(GU_CULL_FACE);
    sceGuDisable(GU_TEXTURE_2D);

    setupLights(1, 0);
    sceGuFog(4.0f, 14.0f, C4(0x22, 0x2A, 0x3A, 0xFF));
    sceGuEnable(GU_FOG);

    for (i = 0; i < 6; i++) {
        float z = -2.4f - (float)i * 1.05f;
        float x = ((i & 1) ? 1.05f : -1.05f);
        placeModel(x, 0.0f, z, 2.20f, (float)frame * 0.01f + (float)i * 0.7f);
        sceGuDrawArray(GU_TRIANGLES, VFMT3D, mdl_cube_count, 0, mdl_cube);
    }
    sceGuDisable(GU_FOG);
}

static void scScissorMask(unsigned int frame)
{
    (void)frame;
    enter2D();
    sceGuDisable(GU_TEXTURE_2D);
    sceGuDisable(GU_BLEND);

    sceGuScissor(20, 80, 160, 120);
    gfxRect(0, 0, SCR_W, SCR_H, C4(0x20, 0x50, 0xA0, 0xFF));
    sceGuScissor(0, 0, SCR_W, SCR_H);

    sceGuPixelMask(0x0000F800u);
    gfxRect(250, 40, 210, 90, C4(0xFF, 0x80, 0x00, 0xFF));
    sceGuPixelMask(0x000000F8u);
    gfxRect(250, 150, 210, 90, C4(0xFF, 0x80, 0x00, 0xFF));
    sceGuPixelMask(0x00000000u);
}

static const unsigned char bezier_indices[16] = {
    0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15
};

static void scBezier(unsigned int frame)
{
    float yaw = (float)frame * 0.01f;

    enter3D();
    sceGuDisable(GU_TEXTURE_2D);
    sceGuDisable(GU_LIGHTING);
    sceGuEnable(GU_CULL_FACE);

    sceGuPatchPrim(GU_TRIANGLE_STRIP);

    {
        int div = 2 + (int)((frame / 8) % 15);
        sceGuPatchDivide((unsigned int)div, (unsigned int)div);
    }
    sceGuDisable(GU_PATCH_FACE);

    placeModel(0.0f, -0.3f, -2.6f, 0.9f, yaw);
    sceGumDrawBezier(GU_VERTEX_32BITF, 4, 4, bezier_indices, mdl_bezier);

    sceGuDisable(GU_DEPTH_TEST);
    sceGuPatchPrim(GU_LINE_STRIP);
    sceGuPatchDivide(8, 8);
    sceGumDrawBezier(GU_VERTEX_32BITF, 4, 4, bezier_indices, mdl_bezier);
    sceGuPatchPrim(GU_TRIANGLE_STRIP);
    sceGuEnable(GU_DEPTH_TEST);
}

#define GRID_N       96
#define KNOT_SEG     128
#define KNOT_RING    24
#define SPRH_ROWS    16
#define SPRH_COLS    32
#define TER_ROWS     26
#define TER_COLS     32
#define HELIX_N      34
#define RING_N       10
#define RING_SEG     96
#define CITY_N       320
#define STAR_N       220
#define SPRITE_N     1000
#define FW_BURSTS    6
#define FW_PER       64

#define GEOB_knotStrips (sizeof(Vertex) * (KNOT_SEG * 2 * (KNOT_RING + 1)))
static Vertex (*knotStrips)[2 * (KNOT_RING + 1)];
static Vertex sphStrips[SPRH_ROWS][2 * (SPRH_COLS + 1)];

#define GEOB_orbGlow (sizeof(Vertex) * (9 * SPRH_ROWS * 2 * (SPRH_COLS + 1)))
static Vertex (*orbGlow)[SPRH_ROWS][2 * (SPRH_COLS + 1)];

#define GEOB_orbRing (sizeof(Vertex) * (2 * RING_N * 2 * (RING_SEG + 1)))
static Vertex (*orbRing)[RING_N][2 * (RING_SEG + 1)];
static Vertex cityCube[8][36];
static Vertex terrStrips[TER_ROWS][2 * (TER_COLS + 1)];

#define GEOB_ringStrips (sizeof(Vertex) * (RING_N * 2 * (RING_SEG + 1)))
static Vertex (*ringStrips)[2 * (RING_SEG + 1)];

typedef struct { unsigned int color; float x, y, z; } SpriteVertex;

static unsigned char heavyReady = 0;

static int g_texBound = 0;

static void knotPoint(float t, float *px, float *py, float *pz)
{
    float r = 0.62f + 0.26f * fcos(2.0f * t);
    *px = r * fcos(3.0f * t);
    *py = r * fsin(3.0f * t);
    *pz = 0.30f * fsin(2.0f * t);
}

static float terrainH(float x, float z)
{
    return 1.05f * fsin(x * 0.45f) * fcos(z * 0.55f)
         + 0.40f * fsin((x + z) * 0.9f)
         + 0.22f * fcos(z * 1.7f);
}

static void buildHeavy(void)
{
    if (!knotStrips) { knotStrips = gfxGeoClaim(GEOB_knotStrips); if (!knotStrips) return; }
    if (!ringStrips) { ringStrips = gfxGeoClaim(GEOB_ringStrips); if (!ringStrips) return; }
    int i, j, s, r;

    for (i = 0; i < KNOT_SEG; i++) {
        float t  = (float)i / KNOT_SEG * 6.2831853f;
        float t2 = (float)(i + 1) / KNOT_SEG * 6.2831853f;
        float ax, ay, az, bx, by, bz, tx, ty, tz, nx, ny, nz, ux, uy, uz, len;

        knotPoint(t, &ax, &ay, &az);
        knotPoint(t2, &bx, &by, &bz);
        tx = bx - ax; ty = by - ay; tz = bz - az;
        len = sqrtf(tx * tx + ty * ty + tz * tz);
        tx /= len; ty /= len; tz /= len;
        nx = ty; ny = -tx; nz = 0.0f;
        len = sqrtf(nx * nx + ny * ny + nz * nz);
        if (len < 0.0001f) { nx = 1.0f; ny = 0.0f; nz = 0.0f; len = 1.0f; }
        nx /= len; ny /= len; nz /= len;
        ux = ty * nz - tz * ny;
        uy = tz * nx - tx * nz;
        uz = tx * ny - ty * nx;

        for (j = 0; j <= KNOT_RING; j++) {
            float a = (float)j / KNOT_RING * 6.2831853f;
            float ca = fcos(a), sa = fsin(a);
            Vertex *v0 = &knotStrips[i][j * 2 + 0];
            Vertex *v1 = &knotStrips[i][j * 2 + 1];
            float ox = nx * ca + ux * sa, oy = ny * ca + uy * sa, oz = nz * ca + uz * sa;

            v0->u = (float)j / KNOT_RING * 4.0f; v0->v = (float)i / KNOT_SEG * 24.0f;
            v0->color = 0xFFFFFFFFu;
            v0->nx = ox; v0->ny = oy; v0->nz = oz;
            v0->x = ax + ox * 0.095f; v0->y = ay + oy * 0.095f; v0->z = az + oz * 0.095f;

            v1->u = v0->u; v1->v = (float)(i + 1) / KNOT_SEG * 24.0f;
            v1->color = 0xFFFFFFFFu;
            v1->nx = ox; v1->ny = oy; v1->nz = oz;
            v1->x = bx + ox * 0.095f; v1->y = by + oy * 0.095f; v1->z = bz + oz * 0.095f;
        }
    }

    for (s = 0; s < SPRH_ROWS; s++) {
        float p0 = 3.14159265f * (float)s / (float)SPRH_ROWS;
        float p1 = 3.14159265f * (float)(s + 1) / (float)SPRH_ROWS;
        for (j = 0; j <= SPRH_COLS; j++) {
            float a = 6.2831853f * (float)j / (float)SPRH_COLS;
            float ca = fcos(a), sa = fsin(a);
            Vertex *v0 = &sphStrips[s][j * 2 + 0];
            Vertex *v1 = &sphStrips[s][j * 2 + 1];

            v0->u = (float)j / (float)SPRH_COLS; v0->v = (float)s / (float)SPRH_ROWS;
            v0->color = 0xFFFFFFFFu;
            v0->nx = fsin(p0) * ca; v0->ny = fsin(p0) * sa; v0->nz = fcos(p0);
            v0->x = v0->nx * 0.9f; v0->y = v0->ny * 0.9f; v0->z = v0->nz * 0.9f;

            v1->u = v0->u; v1->v = (float)(s + 1) / (float)SPRH_ROWS;
            v1->color = 0xFFFFFFFFu;
            v1->nx = fsin(p1) * ca; v1->ny = fsin(p1) * sa; v1->nz = fcos(p1);
            v1->x = v1->nx * 0.9f; v1->y = v1->ny * 0.9f; v1->z = v1->nz * 0.9f;
        }
    }

    {
        static const unsigned int tint[8] = {
            0xFFFF5040u, 0xFF40FF70u, 0xFF5060FFu, 0xFFFFE040u,
            0xFF40E0FFu, 0xFFFF50C0u, 0xFFC8C8C8u, 0xFF9080FFu
        };
        static const float fn[6][3] = {
            { 1,0,0 }, { -1,0,0 }, { 0,1,0 }, { 0,-1,0 }, { 0,0,1 }, { 0,0,-1 }
        };
        static const float fu[6][3] = {
            { 0,1,0 }, { 0,-1,0 }, { 0,0,1 }, { 0,0,-1 }, { 1,0,0 }, { -1,0,0 }
        };
        static const float fv[6][3] = {
            { 0,0,1 }, { 0,0,1 }, { 1,0,0 }, { 1,0,0 }, { 0,1,0 }, { 0,1,0 }
        };
        static const float corner[6][2] = {
            { -1, -1 }, { 1, -1 }, { 1, 1 },
            { -1, -1 }, { 1, 1 }, { -1, 1 }
        };

        for (j = 0; j < 6; j++) {
            for (i = 0; i < 6; i++) {
                float a = corner[i][0] * 0.5f, b = corner[i][1] * 0.5f;
                Vertex *vb = &cityCube[0][j * 6 + i];

                vb->u = (corner[i][0] + 1.0f) * 0.5f;
                vb->v = (corner[i][1] + 1.0f) * 0.5f;
                vb->color = 0xFFFFFFFFu;
                vb->nx = fn[j][0]; vb->ny = fn[j][1]; vb->nz = fn[j][2];
                vb->x = fn[j][0] * 0.5f + fu[j][0] * a + fv[j][0] * b;
                vb->y = fn[j][1] * 0.5f + fu[j][1] * a + fv[j][1] * b;
                vb->z = fn[j][2] * 0.5f + fu[j][2] * a + fv[j][2] * b;
            }
        }
        for (r = 1; r < 8; r++) {
            for (i = 0; i < 36; i++) {
                cityCube[r][i] = cityCube[0][i];
                cityCube[r][i].color = tint[r];
            }
        }
        for (i = 0; i < 36; i++) cityCube[0][i].color = tint[0];
    }

    for (r = 0; r < TER_ROWS; r++) {
        for (i = 0; i <= TER_COLS; i++) {
            float x0 = -14.0f + 28.0f * (float)i / (float)TER_COLS;
            float z0 = -3.0f - (float)r * 1.7f;
            float z1 = z0 - 1.7f;
            float h0 = terrainH(x0, z0);
            float h1 = terrainH(x0, z1);
            float dx = (terrainH(x0 + 0.2f, z0) - terrainH(x0 - 0.2f, z0)) / 0.4f;
            float dz = (terrainH(x0, z0 + 0.2f) - terrainH(x0, z0 - 0.2f)) / 0.4f;
            float len;
            Vertex *v0 = &terrStrips[r][i * 2 + 0];
            Vertex *v1 = &terrStrips[r][i * 2 + 1];

            v0->u = (float)i / 8.0f; v0->v = (float)r / 4.0f;
            v1->u = v0->u;           v1->v = (float)(r + 1) / 4.0f;
            v0->color = 0xFFFFFFFFu; v1->color = 0xFFFFFFFFu;
            v0->nx = -dx; v0->ny = 1.0f; v0->nz = -dz;
            len = sqrtf(v0->nx * v0->nx + 1.0f + v0->nz * v0->nz);
            v0->nx /= len; v0->ny /= len; v0->nz /= len;
            v1->nx = v0->nx; v1->ny = v0->ny; v1->nz = v0->nz;
            v0->x = x0; v0->y = h0; v0->z = z0;
            v1->x = x0; v1->y = h1; v1->z = z1;
        }
    }

    for (r = 0; r < RING_N; r++) {
        float ri0 = 1.02f + (float)r * 0.125f;
        float ri1 = ri0 + 0.100f;
        unsigned int ci = C4((unsigned int)(0xE0 - r * 12),
                             (unsigned int)(0x60 + r * 12),
                             (unsigned int)(0x30 + r * 18), 0x70);
        for (j = 0; j <= RING_SEG; j++) {
            float a = 6.2831853f * (float)j / (float)RING_SEG;
            float ca = fcos(a), sa = fsin(a);
            Vertex *v0 = &ringStrips[r][j * 2 + 0];
            Vertex *v1 = &ringStrips[r][j * 2 + 1];

            v0->u = (float)j / 8.0f; v0->v = 0.0f;
            v1->u = v0->u;           v1->v = 0.6f;
            v0->color = ci; v1->color = ci;
            v0->nx = 0.0f; v0->ny = 0.0f; v0->nz = 1.0f;
            v1->nx = 0.0f; v1->ny = 0.0f; v1->nz = 1.0f;
            v0->x = ca * ri0; v0->y = sa * ri0; v0->z = 0.0f;
            v1->x = ca * ri1; v1->y = sa * ri1; v1->z = 0.0f;
        }
    }

    heavyReady = 1;

    sceKernelDcacheWritebackAll();
}

static void buildSphOnly(void)
{
    int s, j;

    for (s = 0; s < SPRH_ROWS; s++) {
        float p0 = 3.14159265f * (float)s / (float)SPRH_ROWS;
        float p1 = 3.14159265f * (float)(s + 1) / (float)SPRH_ROWS;

        for (j = 0; j <= SPRH_COLS; j++) {
            float a = 6.2831853f * (float)j / (float)SPRH_COLS;
            float ca = fcos(a), sa = fsin(a);
            Vertex *v0 = &sphStrips[s][j * 2 + 0];
            Vertex *v1 = &sphStrips[s][j * 2 + 1];

            v0->u = (float)j / (float)SPRH_COLS; v0->v = (float)s / (float)SPRH_ROWS;
            v0->color = 0xFFFFFFFFu;
            v0->nx = fsin(p0) * ca; v0->ny = fsin(p0) * sa; v0->nz = fcos(p0);
            v0->x = v0->nx * 0.9f; v0->y = v0->ny * 0.9f; v0->z = v0->nz * 0.9f;

            v1->u = v0->u; v1->v = (float)(s + 1) / (float)SPRH_ROWS;
            v1->color = 0xFFFFFFFFu;
            v1->nx = fsin(p1) * ca; v1->ny = fsin(p1) * sa; v1->nz = fcos(p1);
            v1->x = v1->nx * 0.9f; v1->y = v1->ny * 0.9f; v1->z = v1->nz * 0.9f;
        }
    }
    sceKernelDcacheWritebackAll();
}

static void ensureHeavy(void)
{
    static int done = 0;

    if (done) return;
    done = 1;
    buildHeavy();
    buildSphOnly();
}

static void scGlow(unsigned int frame)
{
    int p, s;
    ScePspFVector3 t;

    enter3D();
    pivNoteR(0.00f, 0.00f, -4.20f, 2.60f);
    sceGuDisable(GU_TEXTURE_2D);
    sceGuDisable(GU_CULL_FACE);
    setupLights(1, 0);

    sceGuDepthMask(GU_TRUE);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_FIX, 0, 0xFFFFFFFF);
    sceGuEnable(GU_BLEND);
    lightAim(0.0f, 0.0f, -4.20f, 1.20f);

    for (p = 0; p < 7; p++) {
        float sc = 0.40f + (float)p * 0.145f;
        float ph = (float)frame * 0.05f + (float)p * 0.55f;

        setLightDiffuse(0,
                        C4((unsigned int)(70 + 90 * fsin(ph)),
                           (unsigned int)(60 + 80 * fsin(ph + 2.1f)),
                           (unsigned int)(110 + 90 * fsin(ph + 4.2f)), 0x55));
        sceGuAmbient(C4(0x00, 0x00, 0x00, 0xFF));

        sceGumMatrixMode(GU_MODEL);
        sceGumLoadIdentity();
        t.x = 0.0f; t.y = 0.0f; t.z = -4.2f;
        sceGumTranslate(&t);
        sceGumRotateX(0.35f);
        sceGumRotateY((float)frame * 0.012f + (float)p * 0.3f);
        t.x = sc; t.y = sc; t.z = sc;
        sceGumScale(&t);
        sceGumUpdateMatrix();

        for (s = 0; s < SPRH_ROWS; s++) {
            sceGuDrawArray(GU_TRIANGLE_STRIP, VFMT3D, 2 * (SPRH_COLS + 1), 0, sphStrips[s]);
        }
    }

    sceGuDisable(GU_LIGHTING);
    sceGuEnable(GU_CULL_FACE);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
}

#define TUBE_SEG   24
#define TUBE_RINGS 44

#define GEOB_tubeVerts (sizeof(Vertex) * (TUBE_SEG * (TUBE_RINGS + 1) * 2))
static Vertex (*tubeVerts)[(TUBE_RINGS + 1) * 2];
static int tubeReady = 0;

static void drawLine(float x0, float y0, float x1, float y1, unsigned int c)
{
    ColorVertex *lv = (ColorVertex *)sceGuGetMemory(2 * sizeof(ColorVertex));

    lv[0].color = c; lv[0].x = x0; lv[0].y = y0; lv[0].z = 0.0f;
    lv[1].color = c; lv[1].x = x1; lv[1].y = y1; lv[1].z = 0.0f;
    sceGuDrawArray(GU_LINES, GU_COLOR_8888 | GU_VERTEX_32BITF, 2, 0, lv);
}

static void scSynth(unsigned int frame)
{
    int i;
    float hy = 122.0f;

    enter2D();
    sceGuDisable(GU_TEXTURE_2D);
    sceGuDisable(GU_BLEND);

    for (i = 0; i < 15; i++) {
        float k = (float)i / 14.0f;
        gfxRect(0.0f, (float)i * hy / 15.0f, SCR_W, hy / 15.0f + 1.0f,
                C4((unsigned int)(14 + 46 * k),
                   (unsigned int)(6 + 10 * k),
                   (unsigned int)(34 + 70 * k), 0xFF));
    }

    gfxRect(0.0f, hy, SCR_W, SCR_H - hy, C4(0x08, 0x02, 0x12, 0xFF));

    {
        float cx = SCR_W * 0.5f, cy = hy - 22.0f, rr = 34.0f;
        int sl;
        for (sl = 0; sl < 34; sl++) {
            float dy = -rr + (float)sl * (2.0f * rr / 34.0f);
            float halfw;
            float k = (dy + rr) / (2.0f * rr);

            if (sl % 4 == 3) continue;
            halfw = rr * sqrtf(1.0f - (dy / rr) * (dy / rr));
            gfxRect(cx - halfw, cy + dy, halfw * 2.0f, 2.2f,
                    C4((unsigned int)(0xFF - 40 * k),
                       (unsigned int)(0x60 + 0x70 * k),
                       (unsigned int)(0x20 + 0x50 * k), 0xFF));
        }
    }

    sceGuEnable(GU_BLEND);

    sceGuDepthMask(GU_TRUE);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_FIX, 0, 0xFFFFFFFF);

    for (i = -14; i <= 14; i++) {
        float x1 = SCR_W * 0.5f + (float)i * 86.0f;

        if (x1 < -64.0f)      x1 = -64.0f;
        if (x1 > SCR_W + 64.0f) x1 = SCR_W + 64.0f;

        drawLine(SCR_W * 0.5f + (float)i * 10.0f, hy,
                 x1, (float)SCR_H,
                 C4(0xC0, 0x20, 0xD0, 0x78));
    }

    for (i = 1; i <= 11; i++) {
        float f = (float)i;
        float y = hy + (float)(SCR_H - (int)hy) * (f * f) / (f * f + 16.0f);
        float scroll = (float)(frame % 60u) / 60.0f;
        y += scroll * ((float)(SCR_H - (int)hy) / 12.0f);
        if (y > (float)SCR_H) continue;
        drawLine(0.0f, y, (float)SCR_W, y, C4(0x30, 0xE0, 0xFF, 0x70));
    }

    for (i = 0; i < SCR_H; i += 3) {
        gfxRect(0.0f, (float)i, SCR_W, 1.0f, 0x18000000u);
    }

    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
}

static void scEnvMap(unsigned int frame)
{
    int s;
    ScePspFMatrix4 tm;
    ScePspFVector3 t;
    float a = (float)frame * 0.02f;
    float ca = fcos(a) * 1.7f, sa = fsin(a) * 1.7f;

    enter3D();
    pivNoteR(0.00f, 0.00f, -4.20f, 2.20f);
    bindChecker();
    sceGuTexFilter(GU_LINEAR, GU_LINEAR);
    sceGuTexWrap(GU_REPEAT, GU_REPEAT);
    sceGuDisable(GU_LIGHTING);

    memset(&tm, 0, sizeof(tm));
    tm.x.x = ca;  tm.x.y = -sa;
    tm.y.x = sa;  tm.y.y = ca;
    tm.z.z = 1.0f;
    tm.w.x = 0.5f + 0.45f * fsin(a * 0.31f);
    tm.w.y = 0.5f + 0.45f * fcos(a * 0.27f);
    tm.w.w = 1.0f;
    sceGuSetMatrix(GU_TEXTURE, &tm);

    sceGumMatrixMode(GU_MODEL);
    sceGumLoadIdentity();
    t.x = 0.0f; t.y = 0.0f; t.z = -4.2f;
    sceGumTranslate(&t);
    sceGumRotateX(0.25f);
    sceGumRotateY((float)frame * 0.01f);
    t.x = 1.12f; t.y = 1.12f; t.z = 1.12f;
    sceGumScale(&t);
    sceGumUpdateMatrix();

    for (s = 0; s < SPRH_ROWS; s++) {
        sceGuDrawArray(GU_TRIANGLE_STRIP, VFMT3D, 2 * (SPRH_COLS + 1), 0, sphStrips[s]);
    }

    memset(&tm, 0, sizeof(tm));
    tm.x.x = 1.0f; tm.y.y = 1.0f; tm.z.z = 1.0f; tm.w.w = 1.0f;
    sceGuSetMatrix(GU_TEXTURE, &tm);
}

#if 0
static void scFireworks(unsigned int frame)
{
    int b, i, n = 0;
    static const unsigned int hue[FW_BURSTS] = {
        0xFF6060FFu, 0xFF60FFC0u, 0xFFFFC060u, 0xFFFF60C0u, 0xFF60C0FFu, 0xFFC0A0FFu
    };

    enter2D();
    sceGuDisable(GU_TEXTURE_2D);

    sceGuDepthMask(GU_TRUE);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_FIX, 0, 0xFFFFFFFF);
    sceGuEnable(GU_BLEND);

    for (b = 0; b < FW_BURSTS; b++) {
        unsigned int cyc = (frame + (unsigned int)(b * 25)) % 120u;
        float t = (float)cyc / 45.0f;
        float cx = 70.0f + (float)(b * 68);
        float cy = 70.0f + 46.0f * (float)((b * 5) & 3);
        float fade;

        if (t > 1.0f) continue;
        fade = 1.0f - t;
        fade = fade * fade;

        for (i = 0; i < FW_PER && n < SPRITE_N; i++) {
            float ang = (float)i * 6.2831853f / (float)FW_PER + (float)b * 0.7f;
            float spd = 0.45f + 0.55f * (float)((i * 13 + b * 5) % 11) / 10.0f;
            float rad = 150.0f * spd * t;
            float x = cx + fcos(ang) * rad;
            float y = cy + fsin(ang) * rad * 0.8f + 40.0f * t * t;
            float sz = 7.0f * fade + 2.0f;
            SpriteVertex *v = &sprVerts[n * 2];
            unsigned int c = hue[b] & 0x00FFFFFFu;
            unsigned int alpha = (unsigned int)(0xFF * fade);

            c |= (alpha << 24);
            v[0].color = c; v[0].x = x;      v[0].y = y;      v[0].z = 0.0f;
            v[1].color = c; v[1].x = x + sz; v[1].y = y + sz; v[1].z = 0.0f;
            n++;
        }
    }

    if (n > 0) {
        dcwb(sprVerts, (unsigned int)(n * 2) * sizeof(SpriteVertex));
        sceGuDrawArray(GU_SPRITES, GU_COLOR_8888 | GU_VERTEX_32BITF, n * 2, 0, sprVerts);
    }

    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
}
#endif

#define FLOOR_Y  (-1.10f)

static void drawBallAt(Vertex *strips, float x, float y, float z,
                       float sy, float spin, float sc)
{
    const int row = 2 * (SPRH_COLS + 1);
    int s;
    ScePspFVector3 t;

    if (strips == 0) strips = &sphStrips[0][0];

    sceGumMatrixMode(GU_MODEL);
    sceGumLoadIdentity();
    t.x = x; t.y = y; t.z = z;
    sceGumTranslate(&t);
    sceGumRotateY(spin);
    t.x = sc; t.y = sc * sy; t.z = sc;
    sceGumScale(&t);
    sceGumUpdateMatrix();

    {
        float r = 1.10f * ((sc < 0.0f) ? -sc : sc);

        pivNoteR(x, y, z, r);
        lightAim(x, y, z, r);
    }
    for (s = 0; s < SPRH_ROWS; s++)
        sceGuDrawArray(GU_TRIANGLE_STRIP, VFMT3D, row, 0, strips + s * row);
}

#define MF_BANDS 14

#define RIB_N 140

#define GLS_SEG 128

#define GEOB_glassV (sizeof(Vertex) * (GLS_SEG * (KNOT_RING + 1) * 2))
static Vertex (*glassV)[(KNOT_RING + 1) * 2];
static int glassReady = 0;

#define VOR_ARMS 4
#define VOR_PT   240

#define AUR_CURTAINS 7
#define AUR_ROWS     16

static int orbGlowReady = 0, orbRingReady = 0;

#define GAL_N 900

#if 0
static void scGalaxy(unsigned int frame)
{
    int i;
    float spin = (float)frame * 0.004f;

    if (!galReady) buildGalaxy();

    enter2D();
    sceGuDisable(GU_TEXTURE_2D);
    sceGuDisable(GU_BLEND);
    for (i = 0; i < 16; i++) {
        float k = (float)i / 15.0f;
        gfxRect(0.0f, (float)i * SCR_H / 16.0f, SCR_W, SCR_H / 16.0f + 1.0f,
                C4((unsigned int)(6 + 10 * k), (unsigned int)(4 + 4 * k),
                   (unsigned int)(14 + 16 * k), 0xFF));
    }

    enter3D();
    pivNoteR(0.00f, 0.00f, -6.20f, 3.40f);
    sceGuDisable(GU_TEXTURE_2D);
    sceGuDisable(GU_LIGHTING);
    sceGuDisable(GU_CULL_FACE);
    sceGuDisable(GU_DEPTH_TEST);
    sceGuDisable(GU_FOG);

    sceGuDepthMask(GU_TRUE);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_FIX, 0, 0xFFFFFFFF);
    sceGuEnable(GU_BLEND);

    for (i = 0; i < GAL_N; i++) {
        float rr = galR[i];
        float k  = rr / 3.15f;

        float th = galA[i] + spin;
        float x  = rr * fcos(th);
        float z  = rr * fsin(th) * 0.60f;

        float y  = -0.35f + 0.36f * rr * fsin(th) + galY[i];
        float sz = galS[i];
        SpriteVertex *v = &galV[i * 2];
        unsigned int c = C4((unsigned int)(0xFF - 0x90 * k),
                            (unsigned int)(0xF0 - 0x70 * k),
                            (unsigned int)(0xD0 + 0x20 * k),
                            (unsigned int)(0xE0 - 0x70 * k));

        v[0].color = c; v[0].x = x - sz; v[0].y = y - sz; v[0].z = -6.2f + z;
        v[1].color = c; v[1].x = x + sz; v[1].y = y + sz; v[1].z = -6.2f + z;
    }
    dcwb(galV, sizeof(galV));
    sceGuDrawArray(GU_SPRITES, GU_COLOR_8888 | GU_VERTEX_32BITF, GAL_N * 2, 0, galV);

    glow3D(0.0f, 0.0f, -6.2f, 0.55f, C4(0xFF, 0xF4, 0xE0, 0x50), C4(0xFF, 0x90, 0x40, 0x00), 24);
    glow3D(0.0f, 0.0f, -6.2f, 0.26f, C4(0xFF, 0xFF, 0xFF, 0x90), C4(0xFF, 0xC0, 0x80, 0x00), 20);

    sceGuDisable(GU_BLEND);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
    sceGuEnable(GU_DEPTH_TEST);
    sceGuEnable(GU_CULL_FACE);
}
#endif

#define POR_SEG   30
#define POR_RINGS 20

#define HOL_GRID 14

#define WARP_N 200

#define GW_COLS 24
#define GW_ROWS 20
#define GW_XS   2.80f
#define GW_ZN  (-2.60f)
#define GW_ZF  (-8.80f)

static void scGridWave(unsigned int frame)
{
    float t = (float)frame * 0.030f;
    ColorVertex *row[GW_ROWS + 1];
    int done = 0;
    int i, j;
    float stepx = (GW_XS * 2.0f) / (float)GW_COLS;
    float c1 = fcos(1.05f * stepx), s1 = fsin(1.05f * stepx);
    float c2 = fcos(2.20f * stepx), s2 = fsin(2.20f * stepx);

    enter3D();
    pivNoteR(0.00f, -0.60f, -5.60f, 4.60f);
    sceGuDisable(GU_TEXTURE_2D);
    sceGuDisable(GU_LIGHTING);
    sceGuDisable(GU_CULL_FACE);
    sceGuDisable(GU_BLEND);
    sceGuDisable(GU_FOG);
    sceGuEnable(GU_DEPTH_TEST);
    sceGuDepthMask(GU_FALSE);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);

    for (j = 0; j <= GW_ROWS; j++) {
        float z = GW_ZN + (GW_ZF - GW_ZN) * (float)j / (float)GW_ROWS;
        float cz = fcos(z * 0.85f - t * 1.30f);
        float a1 = t * 2.00f + z * 0.60f;
        float a2 = t * 3.10f + z * 2.20f;
        float ca1 = fcos(a1), sa1 = fsin(a1);
        float ca2 = fcos(a2), sa2 = fsin(a2);

        row[j] = (ColorVertex *)sceGuGetMemory((GW_COLS + 1) * sizeof(ColorVertex));
        if (!row[j]) break;

        for (i = 0; i <= GW_COLS; i++) {
            float x = -GW_XS + stepx * (float)i;
            float h = 0.34f * sa1 * cz + 0.13f * sa2;
            float k = (h + 0.47f) * 1.06f;
            float n1, n2;

            if (k < 0.0f) k = 0.0f; else if (k > 1.0f) k = 1.0f;
            row[j][i].color = C4((unsigned int)(8 + 24 * k),
                                 (unsigned int)(24 + 184 * k),
                                 (unsigned int)(88 + 160 * k), 0xFF);
            row[j][i].x = x;
            row[j][i].y = -0.45f + h;
            row[j][i].z = z;

            n1 = sa1 * c1 + ca1 * s1;
            ca1 = ca1 * c1 - sa1 * s1;
            sa1 = n1;
            n2 = sa2 * c2 + ca2 * s2;
            ca2 = ca2 * c2 - sa2 * s2;
            sa2 = n2;
        }
        sceGuDrawArray(GU_LINE_STRIP, VFMT_COL, GW_COLS + 1, 0, row[j]);
        done = j + 1;
    }

    if (done >= 2) {
        int total = (GW_COLS + 1) * (done - 1) * 2;
        ColorVertex *col = (ColorVertex *)sceGuGetMemory((unsigned int)total * sizeof(ColorVertex));

        if (col) {
            int idx = 0;
            for (i = 0; i <= GW_COLS; i++) {
                int r;
                for (r = 0; r < done - 1; r++) {
                    col[idx++] = row[r][i];
                    col[idx++] = row[r + 1][i];
                }
            }
            sceGuDrawArray(GU_LINES, VFMT_COL, total, 0, col);
        }
    }
}

#define GEOB_orbitBall (sizeof(Vertex) * (3 * SPRH_ROWS * 2 * (SPRH_COLS + 1)))
static Vertex (*orbitBall)[SPRH_ROWS][2 * (SPRH_COLS + 1)];
static int orbitReady = 0;
#define ORB_SEG 48

#define MX_COLS 44

static void *bezCtrl(unsigned int c0, unsigned int c1)
{
    typedef struct { unsigned int color; float x, y, z; } PCV;

    PCV *p = (PCV *)sceGuGetMemory((unsigned int)(16 * sizeof(PCV)));
    int i;

    if (p == 0) return 0;
    for (i = 0; i < 16; i++) {
        p[i].color = ((((i & 3) + (i >> 2)) & 1) ? c0 : c1);
        p[i].x = mdl_bezier[i * 3 + 0];
        p[i].y = mdl_bezier[i * 3 + 1] * 3.40f;
        p[i].z = mdl_bezier[i * 3 + 2];
    }
    return p;
}

static void s51PatchDiv(unsigned int frame)
{
    static const int divs[4] = { 2, 4, 8, 16 };
    (void)frame;
    static const unsigned int cols[4] = {
        C4(0x50, 0xA0, 0xFF, 0xFF), C4(0x50, 0xFF, 0xC0, 0xFF),
        C4(0xFF, 0xD0, 0x50, 0xFF), C4(0xFF, 0x60, 0x90, 0xFF)
    };
    int i;

    enter3D();
    pivNoteR(0.00f, 0.00f, -9.20f, 2.90f);
    sceGuDisable(GU_TEXTURE_2D);
    sceGuDisable(GU_LIGHTING);
    sceGuDisable(GU_CULL_FACE);
    sceGuPatchPrim(GU_TRIANGLE_STRIP);
    sceGuDisable(GU_PATCH_FACE);

    for (i = 0; i < 4; i++) {
        void *p = bezCtrl(cols[i], cols[i]);
        ScePspFVector3 t, s;

        if (p == 0) break;

        sceGuPatchDivide((unsigned int)divs[i], (unsigned int)divs[i]);

        t.x = -2.70f + 1.80f * (float)i;
        t.y = 0.0f;
        t.z = -9.20f;
        s.x = s.y = s.z = 0.85f;

        sceGumMatrixMode(GU_MODEL);
        sceGumLoadIdentity();
        sceGumTranslate(&t);
        sceGumScale(&s);

        sceGumRotateX(-1.57080f);
        sceGumRotateY(0.34f);
        sceGumUpdateMatrix();

        sceGumDrawBezier(GU_COLOR_8888 | GU_VERTEX_32BITF, 4, 4, bezier_indices, p);
    }

    sceGuPatchPrim(GU_TRIANGLE_STRIP);
    sceGuEnable(GU_CULL_FACE);
}

static void s65AddStack(unsigned int frame)
{
    enum { SEG = 40, LAY = 8 };

    ColorVertex *v = (ColorVertex *)sceGuGetMemory(
        (unsigned int)(LAY * 2 * (SEG + 1) * sizeof(ColorVertex)));
    int i, j;

    if (v == 0) return;

    enter3D();
    sceGuDisable(GU_TEXTURE_2D);
    sceGuDisable(GU_LIGHTING);
    sceGuDisable(GU_CULL_FACE);
    sceGuEnable(GU_BLEND);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_FIX, 0, 0xFFFFFFFFu);

    for (j = 0; j < LAY; j++) {
        ColorVertex *o = v + j * 2 * (SEG + 1);
        float r0 = 0.0f + 0.155f * (float)j;
        float r1 = r0 + 0.30f;
        float a  = 0.55f - 0.05f * (float)j;
        float ph = (float)frame * 0.02f + (float)j * 0.78f;
        unsigned int col = C4((unsigned int)(0x80 + 0x70 * (0.5f + 0.5f * fsin(ph))),
                              (unsigned int)(0x80 + 0x70 * (0.5f + 0.5f * fsin(ph + 2.09f))),
                              (unsigned int)(0x80 + 0x70 * (0.5f + 0.5f * fsin(ph + 4.19f))),
                              (unsigned int)(255.0f * a));

        for (i = 0; i <= SEG; i++) {
            float th = (float)i / (float)SEG * 6.28318f;
            float ct = fcos(th), st = fsin(th);

            o[i * 2 + 0].color = col;
            o[i * 2 + 0].x = r0 * ct;
            o[i * 2 + 0].y = r0 * st;
            o[i * 2 + 0].z = 0.0f;

            o[i * 2 + 1].color = col;
            o[i * 2 + 1].x = r1 * ct;
            o[i * 2 + 1].y = r1 * st;
            o[i * 2 + 1].z = 0.0f;
        }
    }

    placeModelS(0.0f, 0.0f, -6.40f, 0.0f, 0.0f, 1.45f);
    for (j = 0; j < LAY; j++) {
        sceGuDrawArray(GU_TRIANGLE_STRIP, VFMT_COL, 2 * (SEG + 1), 0,
                       v + j * 2 * (SEG + 1));
    }

    sceGuDisable(GU_BLEND);
    sceGuEnable(GU_CULL_FACE);
}

static void s75StencilHole(unsigned int frame)
{
    enum { SEG = 48 };

    ColorVertex *v = (ColorVertex *)sceGuGetMemory((unsigned int)(2 * (SEG + 1) * sizeof(ColorVertex)));
    float r = 74.0f + 10.0f * fsin((float)frame * 0.025f);
    float cx = 240.0f + 26.0f * fsin((float)frame * 0.017f);
    float cy = 148.0f + 18.0f * fcos((float)frame * 0.021f);
    int i;

    if (v == 0) return;

    enter2D();
    sceGuDisable(GU_LIGHTING);

    bindChecker();
    sceGuTexFilter(GU_LINEAR, GU_LINEAR);
    sceGuTexLevelMode(GU_TEXTURE_CONST, 0.0f);
    gfxTexQuad(0.0f, 0.0f, (float)SCR_W, (float)SCR_H, 0.0f, 0.0f, 5.0f, 2.9f,
               C4(0x40, 0x40, 0x50, 0xFF));

    sceGuEnable(GU_STENCIL_TEST);
    sceGuStencilFunc(GU_ALWAYS, 1, 0xFF);
    sceGuStencilOp(GU_KEEP, GU_KEEP, GU_REPLACE);
    sceGuDisable(GU_BLEND);

    for (i = 0; i <= SEG; i++) {
        float th = (float)i / (float)SEG * 6.28318f;
        v[i * 2 + 0].color = 0xFF000000u;
        v[i * 2 + 0].x = cx;
        v[i * 2 + 0].y = cy;
        v[i * 2 + 0].z = 0.0f;
        v[i * 2 + 1].color = 0xFF000000u;
        v[i * 2 + 1].x = cx + r * fcos(th);
        v[i * 2 + 1].y = cy + r * fsin(th);
        v[i * 2 + 1].z = 0.0f;
    }
    sceGuDrawArray(GU_TRIANGLE_STRIP, VFMT_COL, 2 * (SEG + 1), 0, v);

    sceGuStencilFunc(GU_EQUAL, 1, 0xFF);
    sceGuStencilOp(GU_KEEP, GU_KEEP, GU_KEEP);
    sceGuEnable(GU_BLEND);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_FIX, 0, 0xFFFFFFFFu);

    for (i = 0; i < 6; i++) {
        float rr = r * (0.22f + 0.14f * (float)i);
        unsigned int col = C4((unsigned int)(0x60 + 0x30 * (float)i),
                              (unsigned int)(0xE0 - 0x24 * (float)i),
                              (unsigned int)(0x40 + 0x20 * (float)i), 0xFFu);
        int k;

        for (k = 0; k <= SEG; k++) {
            float th = (float)k / (float)SEG * 6.28318f;
            v[k * 2 + 0].color = col;
            v[k * 2 + 0].x = cx;
            v[k * 2 + 0].y = cy;
            v[k * 2 + 0].z = 0.0f;
            v[k * 2 + 1].color = col;
            v[k * 2 + 1].x = cx + rr * fcos(th);
            v[k * 2 + 1].y = cy + rr * fsin(th);
            v[k * 2 + 1].z = 0.0f;
        }
        sceGuDrawArray(GU_TRIANGLE_STRIP, VFMT_COL, 2 * (SEG + 1), 0, v);
    }

    sceGuDisable(GU_STENCIL_TEST);
    sceGuDisable(GU_BLEND);
}

static void s79MultiPass(unsigned int frame)
{
    int i;
    float ph = (float)frame * 0.010f;

    enter3D();
    sceGuDisable(GU_TEXTURE_2D);

    unsigned int keep[4];

    setupLightMask(0x3u, 0);

    markDirLight(0, -0.60f, 0.42f, 0.68f);
    markDirLight(1,  0.62f, -0.20f, 0.76f);
    for (i = 0; i < 4; i++) keep[i] = lightDiffuse[i];
    sceGuAmbient(C4(0x90, 0x90, 0xB0, 0xFF));
    for (i = 0; i < 4; i++) setLightDiffuse(i, 0xFF000000u);
    drawBallAt(0, -2.30f, 0.0f, -5.20f, 1.0f, 0.0f, 1.55f);

    setupLightMask(0x3u, 0);
    markDirLight(0, -0.60f, 0.42f, 0.68f);
    markDirLight(1,  0.62f, -0.20f, 0.76f);
    for (i = 0; i < 4; i++) setLightDiffuse(i, keep[i]);
    sceGuAmbient(0xFF0A0A10u);
    drawBallAt(0, 0.0f, 0.0f, -5.20f, 1.0f, ph, 1.55f);

    setupLightMask(0x3u, 1);
    markDirLight(0, -0.60f, 0.42f, 0.68f);
    markDirLight(1,  0.62f, -0.20f, 0.76f);
    for (i = 0; i < 4; i++) setLightDiffuse(i, keep[i]);
    drawBallAt(0, 2.30f, 0.0f, -5.20f, 1.0f, ph, 1.55f);
}

#if 0
static void s85PointLight(unsigned int frame)
{
    static const float px[4] = { -2.25f, -2.25f,  2.25f,  2.25f };
    static const float py[4] = {  1.10f, -1.10f,  1.10f, -1.10f };
    ScePspFVector3 lp;
    int i;

    enter3D();
    sceGuDisable(GU_CULL_FACE);
    sceGuDisable(GU_TEXTURE_2D);
    sceGuEnable(GU_LIGHTING);
    sceGuLightMode(GU_SINGLE_COLOR);

    lp.x = 0.0f; lp.y = 0.0f; lp.z = -4.60f;

    sceGuEnable(GU_LIGHT0);
    sceGuLight(0, GU_POINTLIGHT, GU_DIFFUSE_AND_SPECULAR, &lp);
    sceGuLightAtt(0, 0.10f, 0.30f, 0.0f);
    markPointLight(0, lp.x, lp.y, lp.z, 0);
    setLightDiffuse(0, C4(0xFF, 0xC8, 0x70, 0xFF));
    setLightSpecular(0, C4(0xFF, 0xFF, 0xFF, 0xFF));
    sceGuAmbient(0xFF101018u);

    for (i = 0; i < 4; i++) {
        drawBallAt(0, px[i], py[i], -4.60f, 1.0f, (float)frame * 0.010f, 0.95f);
    }
}
#endif

#if 0
static void s86Atten(unsigned int frame)
{
    static const float a1[4] = { 0.00f, 0.22f, 0.55f, 1.10f };
    static const float a2[4] = { 0.00f, 0.00f, 0.30f, 0.90f };
    ScePspFVector3 lp;
    int i;

    enter3D();
    sceGuDisable(GU_TEXTURE_2D);
    sceGuEnable(GU_LIGHTING);
    sceGuLightMode(GU_SINGLE_COLOR);
    sceGuAmbient(0xFF08080Cu);

    for (i = 0; i < 4; i++) {
        float x = -3.05f + 2.03f * (float)i;

        sceGuDisable(GU_LIGHT1); sceGuDisable(GU_LIGHT2); sceGuDisable(GU_LIGHT3);
        sceGuEnable(GU_LIGHT0);
        lp.x = x; lp.y = 2.20f; lp.z = -4.20f;
        sceGuLight(0, GU_POINTLIGHT, GU_DIFFUSE_AND_SPECULAR, &lp);
        sceGuLightAtt(0, 0.0f, a1[i], a2[i]);
        markPointLight(0, lp.x, lp.y, lp.z, 0);
        setLightDiffuse(0, C4(0xC0, 0xE0, 0xFF, 0xFF));
        setLightSpecular(0, 0xFFFFFFFFu);

        drawBallAt(0, x, 0.0f, -5.00f, 1.0f, (float)frame * 0.006f, 0.86f);
    }
}
#endif

#if 0
static void s88LightOrbit(unsigned int frame)
{
    ScePspFVector3 ld;
    float a = (float)frame * 0.030f;
    float len;

    enter3D();
    sceGuDisable(GU_CULL_FACE);
    sceGuDisable(GU_TEXTURE_2D);
    setupLightMask(1u, 1);

    sceGuModelColor(C4(0x08, 0x08, 0x10, 0xFF),
                    C4(0x66, 0x66, 0x78, 0xFF),
                    C4(0xFF, 0xFF, 0xFF, 0xFF),
                    C4(0xFF, 0xFF, 0xFF, 0xFF));

    ld.x = 0.80f * fcos(a);
    ld.y = 0.80f * fsin(a);
    ld.z = 0.62f;
    len = sqrtf(ld.x * ld.x + ld.y * ld.y + ld.z * ld.z);
    if (len < 0.001f) len = 1.0f;
    ld.x /= len; ld.y /= len; ld.z /= len;

    markDirLight(0, ld.x, ld.y, ld.z);
    sceGuLight(0, GU_DIRECTIONAL, GU_DIFFUSE_AND_SPECULAR, &ld);
    setLightDiffuse(0, C4(0xFF, 0xE8, 0xC0, 0xFF));

    drawBallAt(0, 0.0f, 0.0f, -4.60f, 1.0f, 0.0f, 1.70f);
}
#endif

#if 0
static void s97Kaleido3D(unsigned int frame)
{
    enum { SEG = 6 };

    ColorVertex *v = (ColorVertex *)sceGuGetMemory((unsigned int)(SEG * 3 * 6 * sizeof(ColorVertex)));
    int s, k;

    if (v == 0) return;

    enter3D();
    sceGuDisable(GU_TEXTURE_2D);
    sceGuDisable(GU_LIGHTING);
    sceGuDisable(GU_CULL_FACE);
    sceGuEnable(GU_BLEND);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_FIX, 0, 0xFFFFFFFFu);

    for (s = 0; s < SEG; s++) {
        float a0 = (float)s / (float)SEG * 6.28318f + (float)frame * 0.008f;

        for (k = 0; k < 3; k++) {
            ColorVertex *o = v + (s * 3 + k) * 6;
            float a1 = a0 + (0.10f + 0.09f * (float)k);
            float r0 = 0.25f + 0.30f * (float)k;
            float r1 = 2.20f;
            float ta = a0 + 1.047f;
            unsigned int c = C4((unsigned int)(0x70 + 0x50 * (float)k),
                                (unsigned int)(0x50 + 0x40 * (float)s),
                                (unsigned int)(0xFF - 0x30 * (float)k),
                                (unsigned int)(0x60 + 0x30 * (float)k));

            o[0].color = c; o[0].x = r0 * fcos(a0); o[0].y = r0 * fsin(a0); o[0].z = 0.0f;
            o[1].color = c; o[1].x = r0 * fcos(ta); o[1].y = r0 * fsin(ta); o[1].z = 0.0f;
            o[2].color = c; o[2].x = r1 * fcos(a1); o[2].y = r1 * fsin(a1); o[2].z = 0.0f;
            o[3].color = c; o[3].x = r0 * fcos(a0); o[3].y = r0 * fsin(a0); o[3].z = 0.0f;
            o[4].color = c; o[4].x = r1 * fcos(a1); o[4].y = r1 * fsin(a1); o[4].z = 0.0f;
            o[5].color = c; o[5].x = r1 * fcos(a1 + 0.18f); o[5].y = r1 * fsin(a1 + 0.18f); o[5].z = 0.0f;
        }
    }

    placeModel(0.0f, 0.0f, -6.40f, 0.0f, 0.0f);
    sceGuDrawArray(GU_TRIANGLES, VFMT_COL, SEG * 3 * 6, 0, v);

    sceGuDisable(GU_BLEND);
    sceGuEnable(GU_CULL_FACE);
}
#endif

#if 0
static void s98Spiral(unsigned int frame)
{
    enum { N = 300, ARM = 2 };

    ColorVertex *v = (ColorVertex *)sceGuGetMemory((unsigned int)(ARM * N * 2 * sizeof(ColorVertex)));
    int k, i;

    if (v == 0) return;

    enter3D();
    sceGuDisable(GU_TEXTURE_2D);
    sceGuDisable(GU_LIGHTING);
    sceGuDisable(GU_CULL_FACE);
    sceGuEnable(GU_BLEND);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_FIX, 0, 0xFFFFFFFFu);

    for (k = 0; k < ARM; k++) {
        ColorVertex *o = v + k * N * 2;
        float off = (float)k * 3.14159f;

        for (i = 0; i < N; i++) {
            float t = (float)i / (float)N;
            float a = off + t * 7.60f + (float)frame * 0.008f;
            float r = 0.12f + 2.55f * t;
            float w = 0.05f + 0.30f * t;
            float rx = fcos(a), ry = fsin(a);
            unsigned int col = C4((unsigned int)(0xFF - 0xA0 * t),
                                  (unsigned int)(0x80 + 0x60 * t),
                                  (unsigned int)(0x40 + 0xBF * t),
                                  (unsigned int)(0xF0 - 0xD0 * t));

            o[i * 2 + 0].color = col;
            o[i * 2 + 0].x = (r + w) * rx;
            o[i * 2 + 0].y = (r + w) * ry;
            o[i * 2 + 0].z = 0.0f;

            o[i * 2 + 1].color = col;
            o[i * 2 + 1].x = (r - w) * rx;
            o[i * 2 + 1].y = (r - w) * ry;
            o[i * 2 + 1].z = 0.0f;
        }
    }

    placeModel(0.0f, 0.0f, -7.00f, 0.0f, (float)frame * 0.003f);
    for (k = 0; k < ARM; k++) {
        sceGuDrawArray(GU_TRIANGLE_STRIP, VFMT_COL, N * 2, 0, v + k * N * 2);
    }

    {
        ColorVertex *c = (ColorVertex *)sceGuGetMemory((unsigned int)(36 * 3 * sizeof(ColorVertex)));
        if (c != 0) {
            int q;
            for (q = 0; q < 36; q++) {
                float a0 = (float)q / 36.0f * 6.28318f;
                float a1 = (float)(q + 1) / 36.0f * 6.28318f;
                c[q * 3 + 0].color = C4(0xFF, 0xF0, 0xD0, 0xFF);
                c[q * 3 + 0].x = 0.0f; c[q * 3 + 0].y = 0.0f; c[q * 3 + 0].z = 0.0f;
                c[q * 3 + 1].color = 0x00FFD0C0u;
                c[q * 3 + 1].x = 0.62f * fcos(a0); c[q * 3 + 1].y = 0.62f * fsin(a0); c[q * 3 + 1].z = 0.0f;
                c[q * 3 + 2].color = 0x00FFD0C0u;
                c[q * 3 + 2].x = 0.62f * fcos(a1); c[q * 3 + 2].y = 0.62f * fsin(a1); c[q * 3 + 2].z = 0.0f;
            }
            sceGuDrawArray(GU_TRIANGLES, VFMT_COL, 36 * 3, 0, c);
        }
    }

    sceGuDisable(GU_BLEND);
    sceGuEnable(GU_CULL_FACE);
}
#endif

static int introReady = 0;
static void buildIntro2(void);

static unsigned int hueColF(float t, unsigned int a)
{
    float h = t * 6.2831853f;
    int r = (int)(128.0f + 127.0f * fsin(h));
    int g = (int)(128.0f + 127.0f * fsin(h + 2.0943951f));
    int b = (int)(128.0f + 127.0f * fsin(h + 4.1887902f));

    if (r < 0) r = 0;
    if (r > 255) r = 255;
    if (g < 0) g = 0;
    if (g > 255) g = 255;
    if (b < 0) b = 0;
    if (b > 255) b = 255;
    return C4((unsigned int)r, (unsigned int)g, (unsigned int)b, a);
}

static unsigned int hueCol(float t, unsigned int a)
{
    float h = t * 6.2831853f;
    int r = (int)(128.0f + 127.0f * fsin(h));
    int g = (int)(128.0f + 127.0f * fsin(h + 2.0943951f));
    int b = (int)(128.0f + 127.0f * fsin(h + 4.1887902f));

    if (r < 0) r = 0;
    if (r > 255) r = 255;
    if (g < 0) g = 0;
    if (g > 255) g = 255;
    if (b < 0) b = 0;
    if (b > 255) b = 255;
    return C4((unsigned int)r, (unsigned int)g, (unsigned int)b, a);
}

#define INR_ON()  enter3D();                      \
                  sceGuDisable(GU_TEXTURE_2D);    \
                  sceGuDisable(GU_LIGHTING);      \
                  sceGuEnable(GU_BLEND);          \
                  sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_FIX, 0, 0xFFFFFFFFu)

#define INR_OFF() sceGuDisable(GU_BLEND)

#define MB_N 200
static ColorVertex mbV[MB_N * 2] __attribute__((aligned(16)));

static void initMobius(void)
{
    int i;

    for (i = 0; i < MB_N; i++) {
        float t = (float)i / (float)(MB_N - 1);
        float u = t * 6.2831853f;
        float cu = fcos(u * 0.5f), su = fsin(u * 0.5f);
        float cu2 = fcos(u), su2 = fsin(u);
        float rr = (1.15f + 0.62f * cu) * 1.42f;
        float zz = 0.62f * su * 1.42f;

        mbV[i * 2 + 0].color = hueCol(t, 0xB4u);
        mbV[i * 2 + 0].x = rr * cu2;
        mbV[i * 2 + 0].y = rr * su2;
        mbV[i * 2 + 0].z = zz;

        mbV[i * 2 + 1].color = hueCol(t + 0.42f, 0xB4u);
        mbV[i * 2 + 1].x = (1.15f - 0.62f * cu) * 1.42f * cu2;
        mbV[i * 2 + 1].y = (1.15f - 0.62f * cu) * 1.42f * su2;
        mbV[i * 2 + 1].z = -zz;
    }
}

#define HY_N 84
static ColorVertex hyV[HY_N * 4] __attribute__((aligned(16)));

static void initHyperbol(void)
{
    int i;

    for (i = 0; i < HY_N; i++) {
        float u = (float)i / (float)HY_N * 6.2831853f;
        float cu = fcos(u), su = fsin(u);
        float a = 0.84f, c = 1.06f, v0 = -1.72f, v1 = 1.72f;
        int k;

        for (k = 0; k < 2; k++) {
            float uu = u + (k ? 1.5707963f : 0.0f);
            float cuu = fcos(uu), suu = fsin(uu);
            float sg = k ? -1.0f : 1.0f;

            hyV[(i * 2 + k) * 2 + 0].color = hueCol((float)i / (float)HY_N + (k ? 0.5f : 0.0f), 0x8Cu);
            hyV[(i * 2 + k) * 2 + 0].x = a * (cuu - sg * v0 * suu);
            hyV[(i * 2 + k) * 2 + 0].y = c * v0;
            hyV[(i * 2 + k) * 2 + 0].z = a * (suu + sg * v0 * cuu);

            hyV[(i * 2 + k) * 2 + 1].color = hueCol((float)i / (float)HY_N + (k ? 0.5f : 0.0f) + 0.15f, 0x8Cu);
            hyV[(i * 2 + k) * 2 + 1].x = a * (cuu - sg * v1 * suu);
            hyV[(i * 2 + k) * 2 + 1].y = c * v1;
            hyV[(i * 2 + k) * 2 + 1].z = a * (suu + sg * v1 * cuu);
        }
        (void)cu; (void)su;
    }
}

#if 0
static void sHyperbol(unsigned int frame)
{
    INR_ON();
    placeModel(0.0f, 0.0f, -6.40f, 0.30f, (float)frame * 0.004f);
    sceGuDrawArray(GU_LINES, VFMT_COL, HY_N * 4, 0, hyV);
    INR_OFF();
}
#endif

#define LZ_N 20000

#define GEOB_lzV (sizeof(ColorVertex) * (LZ_N))
static ColorVertex *lzV;

#define AZ_N 16000
static ColorVertex azV[AZ_N] __attribute__((aligned(16)));

static void initAizawa(void)
{
    float x = 0.1f, y = 0.0f, z = 0.0f;
    int i;

    for (i = 0; i < AZ_N + 1500; i++) {
        float dx = (z - 0.7f) * x - 3.5f * y;
        float dy = 3.5f * x + (z - 0.7f) * y;
        float dz = 0.6f + 0.95f * z - z * z * z * 0.33333f
                 - (x * x + y * y) * (1.0f + 0.25f * z) + 0.1f * z * x * x * x;

        x += dx * 0.008f; y += dy * 0.008f; z += dz * 0.008f;

        if (i >= 1500) {
            int j = i - 1500;

            azV[j].color = hueCol((float)j / (float)AZ_N, 0x9Cu);
            azV[j].x = x * 1.55f;
            azV[j].y = y * 1.55f;
            azV[j].z = (z - 0.75f) * 1.55f;
        }
    }
}

#if 0
static void sAizawa(unsigned int frame)
{
    INR_ON();
    placeModel(0.0f, 0.0f, -6.90f, 0.24f, (float)frame * 0.004f);
    sceGuDrawArray(GU_LINE_STRIP, VFMT_COL, AZ_N, 0, azV);
    INR_OFF();
}
#endif

#define TH_N 16000

#define GEOB_thV (sizeof(ColorVertex) * (TH_N))
static ColorVertex *thV;

#define HR_N 12000
static ColorVertex hrV[HR_N] __attribute__((aligned(16)));

static void initHarmono(void)
{
    int i;

    for (i = 0; i < HR_N; i++) {
        float t = (float)i / (float)HR_N * 88.0f;
        float x = 1.00f * fsin(2.01f * t + 0.0f) * expf(-0.020f * t)
                + 0.92f * fsin(2.99f * t + 1.1f) * expf(-0.031f * t);
        float y = 1.00f * fsin(3.02f * t + 2.2f) * expf(-0.025f * t)
                + 0.84f * fsin(4.01f * t + 3.3f) * expf(-0.040f * t);

        hrV[i].color = hueCol((float)i / (float)HR_N, 0xA8u);
        hrV[i].x = x * 2.30f;
        hrV[i].y = y * 2.30f;
        hrV[i].z = 0.55f * fsin(t * 0.63f);
    }
}

#if 0
static void sHarmono(unsigned int frame)
{
    INR_ON();
    placeFlat(-6.60f, 0.10f, (float)frame * 0.0035f);
    sceGuDrawArray(GU_LINE_STRIP, VFMT_COL, HR_N, 0, hrV);
    INR_OFF();
}
#endif

#define BF_N 6000

#define GEOB_bfV (sizeof(ColorVertex) * (BF_N))
static ColorVertex *bfV;

#define SE_N 1000

#define GEOB_seV (sizeof(ColorVertex) * (4 * SE_N))
static ColorVertex (*seV)[SE_N];

#define FL_L 6
#define FL_N 720
static ColorVertex flV[FL_L][FL_N];

static void initFlower3D(void)
{
    int k, i;

    for (k = 0; k < FL_L; k++) {
        float kk = 5.0f + (float)k;

        for (i = 0; i < FL_N; i++) {
            float t = (float)i / (float)(FL_N - 1);
            float th = t * 6.2831853f;
            float r = 2.20f * fcos(kk * th) * (0.72f + 0.28f * fcos(th));

            flV[k][i].color = hueCol((float)k * 0.16f + t * 0.3f, 0xB0u);
            flV[k][i].x = r * fcos(th);
            flV[k][i].y = r * fsin(th);
            flV[k][i].z = ((float)k - 2.5f) * 0.40f;
        }
    }
}

#if 0
static void sFlower3D(unsigned int frame)
{
    int k;

    INR_ON();
    for (k = 0; k < FL_L; k++) {
        placeFlat(-7.00f, 0.55f + (float)k * 0.11f,
                  (float)frame * 0.0040f * ((k & 1) ? -1.0f : 1.0f));
        sceGuDrawArray(GU_LINE_STRIP, VFMT_COL, FL_N, 0, flV[k]);
    }
    INR_OFF();
}
#endif

#define PS_T 12
static ColorVertex psV[PS_T * 3] __attribute__((aligned(16)));

static void initPrismStar(void)
{
    int i;

    for (i = 0; i < PS_T; i++) {
        float a0 = (float)i / (float)PS_T * 6.2831853f;
        float a1 = (float)(i + 1) / (float)PS_T * 6.2831853f;
        float r0 = (i & 1) ? 0.72f : 2.35f;
        float r1 = (i & 1) ? 2.35f : 0.72f;
        float z0 = (i & 1) ? 0.45f : -0.45f;

        psV[i * 3 + 0].color = 0xFFFFFFFFu;
        psV[i * 3 + 0].x = 0.0f; psV[i * 3 + 0].y = 0.0f; psV[i * 3 + 0].z = z0;
        psV[i * 3 + 1].color = hueCol((float)i / (float)PS_T, 0xA6u);
        psV[i * 3 + 1].x = fcos(a0) * r0; psV[i * 3 + 1].y = fsin(a0) * r0; psV[i * 3 + 1].z = z0;
        psV[i * 3 + 2].color = hueCol((float)(i + 1) / (float)PS_T, 0xA6u);
        psV[i * 3 + 2].x = fcos(a1) * r1; psV[i * 3 + 2].y = fsin(a1) * r1; psV[i * 3 + 2].z = -z0;
    }
}

#define IC_V 12
#define IC_E 30
static ColorVertex icV[IC_E * 2] __attribute__((aligned(16)));

static void initSolidWire(const float *vp, int nv, ColorVertex *out, float target)
{
    int i, j, n = 0;

    for (i = 0; i < nv; i++) {
        for (j = i + 1; j < nv; j++) {
            float dx = vp[i * 3 + 0] - vp[j * 3 + 0];
            float dy = vp[i * 3 + 1] - vp[j * 3 + 1];
            float dz = vp[i * 3 + 2] - vp[j * 3 + 2];
            float d = sqrtf(dx * dx + dy * dy + dz * dz);

            if (fabsf(d - target) < 0.06f) {
                out[n * 2 + 0].color = hueCol((float)i / (float)nv, 0xB8u);
                out[n * 2 + 0].x = vp[i * 3 + 0] * 1.30f;
                out[n * 2 + 0].y = vp[i * 3 + 1] * 1.30f;
                out[n * 2 + 0].z = vp[i * 3 + 2] * 1.30f;
                out[n * 2 + 1].color = hueCol((float)j / (float)nv, 0xB8u);
                out[n * 2 + 1].x = vp[j * 3 + 0] * 1.30f;
                out[n * 2 + 1].y = vp[j * 3 + 1] * 1.30f;
                out[n * 2 + 1].z = vp[j * 3 + 2] * 1.30f;
                n++;
            }
        }
    }
}

static void initIcosa(void)
{
    static const float PHI = 1.6180340f;
    float vp[IC_V * 3];
    int i;

    for (i = 0; i < 4; i++) {
        int s0 = (i & 1) ? -1 : 1;
        int s1 = (i & 2) ? -1 : 1;

        vp[i * 3 + 0] = 0.0f;
        vp[i * 3 + 1] = (float)s0;
        vp[i * 3 + 2] = (float)s1 * PHI;
    }
    for (i = 0; i < 4; i++) {
        int s0 = (i & 1) ? -1 : 1;
        int s1 = (i & 2) ? -1 : 1;

        vp[(i + 4) * 3 + 0] = (float)s0;
        vp[(i + 4) * 3 + 1] = (float)s1 * PHI;
        vp[(i + 4) * 3 + 2] = 0.0f;
    }
    for (i = 0; i < 4; i++) {
        int s0 = (i & 1) ? -1 : 1;
        int s1 = (i & 2) ? -1 : 1;

        vp[(i + 8) * 3 + 0] = (float)s0 * PHI;
        vp[(i + 8) * 3 + 1] = 0.0f;
        vp[(i + 8) * 3 + 2] = (float)s1;
    }
    initSolidWire(vp, IC_V, icV, 2.0f);
}

#define DD_V 20
static ColorVertex ddV[30 * 2] __attribute__((aligned(16)));

static void initDodeca(void)
{
    static const float PHI = 1.6180340f;
    static const float IP  = 0.6180340f;
    float vp[DD_V * 3];
    int i, n = 0;

    for (i = 0; i < 8; i++) {
        vp[n * 3 + 0] = (float)((i & 1) ? -1 : 1);
        vp[n * 3 + 1] = (float)((i & 2) ? -1 : 1);
        vp[n * 3 + 2] = (float)((i & 4) ? -1 : 1);
        n++;
    }
    for (i = 0; i < 4; i++) {
        vp[n * 3 + 0] = 0.0f;
        vp[n * 3 + 1] = (float)((i & 1) ? -1 : 1) * IP;
        vp[n * 3 + 2] = (float)((i & 2) ? -1 : 1) * PHI;
        n++;
    }
    for (i = 0; i < 4; i++) {
        vp[n * 3 + 0] = (float)((i & 1) ? -1 : 1) * IP;
        vp[n * 3 + 1] = (float)((i & 2) ? -1 : 1) * PHI;
        vp[n * 3 + 2] = 0.0f;
        n++;
    }
    for (i = 0; i < 4; i++) {
        vp[n * 3 + 0] = (float)((i & 1) ? -1 : 1) * PHI;
        vp[n * 3 + 1] = 0.0f;
        vp[n * 3 + 2] = (float)((i & 2) ? -1 : 1) * IP;
        n++;
    }
    initSolidWire(vp, DD_V, ddV, 2.0f / PHI);
}

static ColorVertex ogV[8 * 3 + 12 * 2] __attribute__((aligned(16)));

static void initOctagram(void)
{
    static const float vx[6][3] = {
        { 1.55f, 0.0f, 0.0f }, { -1.55f, 0.0f, 0.0f },
        { 0.0f, 1.55f, 0.0f }, { 0.0f, -1.55f, 0.0f },
        { 0.0f, 0.0f, 1.55f }, { 0.0f, 0.0f, -1.55f }
    };
    static const int face[8][3] = {
        { 0, 2, 4 }, { 0, 4, 3 }, { 0, 3, 5 }, { 0, 5, 2 },
        { 1, 4, 2 }, { 1, 3, 4 }, { 1, 5, 3 }, { 1, 2, 5 }
    };
    static const int edge[12][2] = {
        { 0, 2 }, { 0, 3 }, { 0, 4 }, { 0, 5 },
        { 1, 2 }, { 1, 3 }, { 1, 4 }, { 1, 5 },
        { 2, 4 }, { 4, 3 }, { 3, 5 }, { 5, 2 }
    };
    int i;

    for (i = 0; i < 8; i++) {
        int k;

        for (k = 0; k < 3; k++) {
            int id = face[i][k];

            ogV[i * 3 + k].color = hueCol((float)i / 8.0f + (float)k * 0.06f, 0x8Cu);
            ogV[i * 3 + k].x = vx[id][0];
            ogV[i * 3 + k].y = vx[id][1];
            ogV[i * 3 + k].z = vx[id][2];
        }
    }
    for (i = 0; i < 12; i++) {
        int k;

        for (k = 0; k < 2; k++) {
            int id = edge[i][k];

            ogV[24 + i * 2 + k].color = 0xFFFFFFFFu;
            ogV[24 + i * 2 + k].x = vx[id][0] * 1.06f;
            ogV[24 + i * 2 + k].y = vx[id][1] * 1.06f;
            ogV[24 + i * 2 + k].z = vx[id][2] * 1.06f;
        }
    }
}

#if 0
static void sOctagram(unsigned int frame)
{
    INR_ON();
    sceGuDisable(GU_CULL_FACE);
    placeModel(0.0f, 0.0f, -6.50f, 0.30f, (float)frame * 0.005f);
    sceGuDrawArray(GU_TRIANGLES, VFMT_COL, 24, 0, ogV);
    sceGuDrawArray(GU_LINES, VFMT_COL, 24, 0, ogV + 24);
    placeModel(0.0f, 0.0f, -6.50f, -0.55f, -(float)frame * 0.006f);
    sceGuDrawArray(GU_TRIANGLES, VFMT_COL, 24, 0, ogV);
    INR_OFF();
}
#endif

#define SC_SEG 320
#define SC_Q   6
static ColorVertex scV[(SC_SEG - 1) * SC_Q * 6] __attribute__((aligned(16)));

static void initSpringCoil(void)
{
    float ring[SC_SEG][(SC_Q + 1) * 3];
    int i, q, n = 0;

    for (i = 0; i < SC_SEG; i++) {
        float t = (float)i / (float)(SC_SEG - 1);
        float u = t * 6.2831853f * 3.10f;
        float R = 1.45f, h = 3.40f, tube = 0.27f;
        float cx = R * fcos(u), cy = h * (t - 0.5f), cz = R * fsin(u);
        float tx = -R * fsin(u), ty = h / 6.2831853f * 3.10f, tz = R * fcos(u);
        float tl = sqrtf(tx * tx + ty * ty + tz * tz);
        float rx, ry, rz, ux, uy, uz;

        tx /= tl; ty /= tl; tz /= tl;
        rx = tz; ry = 0.0f; rz = -tx;
        tl = sqrtf(rx * rx + rz * rz);
        if (tl < 1.0e-5f) { rx = 1.0f; rz = 0.0f; tl = 1.0f; }
        rx /= tl; rz /= tl;
        ux = ry * tz - rz * ty;
        uy = rz * tx - rx * tz;
        uz = rx * ty - ry * tx;

        for (q = 0; q <= SC_Q; q++) {
            float ang = (float)q / (float)SC_Q * 6.2831853f;
            float ca = fcos(ang) * tube, sa = fsin(ang) * tube;

            ring[i][q * 3 + 0] = cx + rx * ca + ux * sa;
            ring[i][q * 3 + 1] = cy + ry * ca + uy * sa;
            ring[i][q * 3 + 2] = cz + rz * ca + uz * sa;
        }
    }

    for (i = 0; i + 1 < SC_SEG; i++) {
        float t = (float)i / (float)(SC_SEG - 1);

        for (q = 0; q < SC_Q; q++) {
            float *p00 = &ring[i][q * 3],         *p01 = &ring[i][(q + 1) * 3];
            float *p10 = &ring[i + 1][q * 3],     *p11 = &ring[i + 1][(q + 1) * 3];
            unsigned int c0 = hueCol(t, 0xB0u), c1 = hueCol(t + 0.05f, 0x9Cu);

            scV[n].color = c0; scV[n].x = p00[0]; scV[n].y = p00[1]; scV[n].z = p00[2]; n++;
            scV[n].color = c1; scV[n].x = p10[0]; scV[n].y = p10[1]; scV[n].z = p10[2]; n++;
            scV[n].color = c1; scV[n].x = p11[0]; scV[n].y = p11[1]; scV[n].z = p11[2]; n++;
            scV[n].color = c0; scV[n].x = p00[0]; scV[n].y = p00[1]; scV[n].z = p00[2]; n++;
            scV[n].color = c1; scV[n].x = p11[0]; scV[n].y = p11[1]; scV[n].z = p11[2]; n++;
            scV[n].color = c0; scV[n].x = p01[0]; scV[n].y = p01[1]; scV[n].z = p01[2]; n++;
        }
    }
}

#if 0
static void sSpringCoil(unsigned int frame)
{
    INR_ON();
    sceGuDisable(GU_CULL_FACE);
    placeModel(0.0f, 0.0f, -7.20f, 0.22f, (float)frame * 0.004f);
    sceGuDrawArray(GU_TRIANGLES, VFMT_COL, (SC_SEG - 1) * SC_Q * 6, 0, scV);
    INR_OFF();
}
#endif

#define TS_N 300
#define TS_Q 6

#define GEOB_tsV (sizeof(ColorVertex) * ((TS_N - 1) * TS_Q * 6))
static ColorVertex *tsV;

#define RB_N 400
static ColorVertex rbV[RB_N * 2] __attribute__((aligned(16)));

static void initRibbonTw(void)
{
    int i;

    for (i = 0; i < RB_N; i++) {
        float t = (float)i / (float)(RB_N - 1);
        float y = (t - 0.5f) * 4.60f;
        float ph = t * 6.2831853f * 2.60f;
        float w = 1.15f * (0.45f + 0.55f * fsin(t * 3.14159f));

        rbV[i * 2 + 0].color = hueCol(t * 1.6f, 0xC8u);
        rbV[i * 2 + 0].x = fcos(ph) * w;
        rbV[i * 2 + 0].y = y;
        rbV[i * 2 + 0].z = fsin(ph) * w;

        rbV[i * 2 + 1].color = hueCol(t * 1.6f + 0.5f, 0x60u);
        rbV[i * 2 + 1].x = -fcos(ph) * w;
        rbV[i * 2 + 1].y = y;
        rbV[i * 2 + 1].z = -fsin(ph) * w;
    }
}

#if 0
static void sRibbonTw(unsigned int frame)
{
    INR_ON();
    sceGuDisable(GU_CULL_FACE);
    placeModel(0.0f, 0.0f, -6.60f, 0.10f, (float)frame * 0.004f);
    sceGuDrawArray(GU_TRIANGLE_STRIP, VFMT_COL, RB_N * 2, 0, rbV);
    INR_OFF();
}
#endif

#define TP_N 360
static ColorVertex tpV[TP_N * 2] __attribute__((aligned(16)));

static void initTapering(void)
{
    int i;

    for (i = 0; i < TP_N; i++) {
        float t = (float)i / (float)(TP_N - 1);
        float u = t * 6.2831853f * 4.10f;
        float r = 2.35f * (1.0f - t) + 0.18f;
        float w = 0.34f * (1.0f - t) + 0.03f;

        tpV[i * 2 + 0].color = hueCol(t, 0xC0u);
        tpV[i * 2 + 0].x = fcos(u) * (r + w);
        tpV[i * 2 + 0].y = fsin(u) * (r + w);
        tpV[i * 2 + 0].z = (t - 0.5f) * 2.60f;

        tpV[i * 2 + 1].color = hueCol(t + 0.35f, 0x80u);
        tpV[i * 2 + 1].x = fcos(u) * (r - w);
        tpV[i * 2 + 1].y = fsin(u) * (r - w);
        tpV[i * 2 + 1].z = (t - 0.5f) * 2.60f;
    }
}

#if 0
static void sTapering(unsigned int frame)
{
    INR_ON();
    sceGuDisable(GU_CULL_FACE);
    placeModel(0.0f, 0.0f, -6.80f, 0.85f, (float)frame * 0.005f);
    sceGuDrawArray(GU_TRIANGLE_STRIP, VFMT_COL, TP_N * 2, 0, tpV);
    INR_OFF();
}
#endif

#define TW_L 26
static ColorVertex twV[TW_L * 6] __attribute__((aligned(16)));

static void initGradTower(void)
{
    int i;

    for (i = 0; i < TW_L; i++) {
        float t = (float)i / (float)(TW_L - 1);
        float ang = t * 6.2831853f * 1.35f;
        float a = 1.85f * (1.0f - t * 0.62f);
        float y = (t - 0.5f) * 4.20f;
        float ca = fcos(ang), sa = fsin(ang);
        int q;

        for (q = 0; q < 6; q++) {

            static const float ux[6] = { -1.0f, 1.0f, 1.0f, -1.0f, 1.0f, -1.0f };
            static const float uy[6] = { 0.0f, 0.0f, 1.0f, 0.0f, 1.0f, 1.0f };
            float lx = ux[q] * a, ly = uy[q] * 0.34f;
            float px = lx * ca - ly * sa;
            float pz = lx * sa + ly * ca;

            twV[i * 6 + q].color = hueCol(t * 0.9f + uy[q] * 0.25f, 0xB6u);
            twV[i * 6 + q].x = px;
            twV[i * 6 + q].y = y + uy[q] * 0.30f;
            twV[i * 6 + q].z = pz;
        }
    }
}

#if 0
static void sGradTower(unsigned int frame)
{
    INR_ON();
    sceGuDisable(GU_CULL_FACE);
    placeModel(0.0f, 0.0f, -7.40f, 0.06f, (float)frame * 0.005f);
    sceGuDrawArray(GU_TRIANGLES, VFMT_COL, TW_L * 6, 0, twV);
    INR_OFF();
}
#endif

#define KL_W 6
#define KL_T 90
static ColorVertex klV[KL_W * KL_T * 3] __attribute__((aligned(16)));

static void initKaleido4(void)
{
    int w, i;

    for (w = 0; w < KL_W; w++) {
        float base = (float)w / (float)KL_W * 6.2831853f;

        for (i = 0; i < KL_T; i++) {
            float t0 = (float)i / (float)KL_T;
            float t1 = (float)(i + 1) / (float)KL_T;
            float a0 = base + t0 * (6.2831853f / (float)KL_W);
            float a1 = base + t1 * (6.2831853f / (float)KL_W);
            float r0 = 0.55f + 1.85f * fabsf(fsin(t0 * 12.0f + (float)w));
            float r1 = 0.55f + 1.85f * fabsf(fsin(t1 * 12.0f + (float)w));
            int o = (w * KL_T + i) * 3;

            klV[o + 0].color = 0xFFFFFFFFu;
            klV[o + 0].x = 0.0f; klV[o + 0].y = 0.0f; klV[o + 0].z = 0.0f;

            klV[o + 1].color = hueCol(t0 + (float)w * 0.16f, 0x76u);
            klV[o + 1].x = fcos(a0) * r0;
            klV[o + 1].y = fsin(a0) * r0;
            klV[o + 1].z = 0.30f * fsin(t0 * 6.2831853f);

            klV[o + 2].color = hueCol(t1 + (float)w * 0.16f, 0x76u);
            klV[o + 2].x = fcos(a1) * r1;
            klV[o + 2].y = fsin(a1) * r1;
            klV[o + 2].z = 0.30f * fsin(t1 * 6.2831853f);
        }
    }
}

#if 0
static void sKaleido4(unsigned int frame)
{
    INR_ON();
    sceGuDisable(GU_CULL_FACE);
    placeFlat(-6.80f, 0.14f, (float)frame * 0.0028f);
    sceGuDrawArray(GU_TRIANGLES, VFMT_COL, KL_W * KL_T * 3, 0, klV);
    INR_OFF();
}
#endif

#define SP_LV 6
#define SP_T  243
static ColorVertex spV[SP_T * 3] __attribute__((aligned(16)));

static void initSierpinski(void)
{
    float tri[SP_T][6];
    int n = 1, i;

    tri[0][0] = -2.20f; tri[0][1] = -1.55f;
    tri[0][2] = 2.20f;  tri[0][3] = -1.55f;
    tri[0][4] = 0.0f;   tri[0][5] = 2.25f;

    for (i = 1; i < SP_LV; i++) {
        int k, cnt = n;

        for (k = 0; k < cnt; k++) {
            float x0 = tri[k][0], y0 = tri[k][1];
            float x1 = tri[k][2], y1 = tri[k][3];
            float x2 = tri[k][4], y2 = tri[k][5];
            float mx0 = (x0 + x1) * 0.5f, my0 = (y0 + y1) * 0.5f;
            float mx1 = (x1 + x2) * 0.5f, my1 = (y1 + y2) * 0.5f;
            float mx2 = (x2 + x0) * 0.5f, my2 = (y2 + y0) * 0.5f;

            tri[k][0] = x0;  tri[k][1] = y0;  tri[k][2] = mx0; tri[k][3] = my0; tri[k][4] = mx2; tri[k][5] = my2;
            tri[cnt + k][0] = mx0; tri[cnt + k][1] = my0; tri[cnt + k][2] = x1; tri[cnt + k][3] = y1; tri[cnt + k][4] = mx1; tri[cnt + k][5] = my1;
            if (n * 3 <= SP_T) {
                tri[n * 2 + k][0] = mx2; tri[n * 2 + k][1] = my2; tri[n * 2 + k][2] = mx1; tri[n * 2 + k][3] = my1; tri[n * 2 + k][4] = x2; tri[n * 2 + k][5] = y2;
            }
        }
        n *= 3;
    }

    for (i = 0; i < SP_T; i++) {
        int q;

        for (q = 0; q < 3; q++) {
            spV[i * 3 + q].color = hueCol((float)i / (float)SP_T * 3.0f, 0x7Eu);
            spV[i * 3 + q].x = tri[i][q * 2 + 0];
            spV[i * 3 + q].y = tri[i][q * 2 + 1];
            spV[i * 3 + q].z = ((float)i / (float)SP_T - 0.5f) * 0.50f;
        }
    }
}

#define FB2_N 1400

#define GEOB_fb2V (sizeof(ColorVertex) * (FB2_N * 2))
static ColorVertex *fb2V;

#define CB_N 22
static ColorVertex cbV[CB_N * 36] __attribute__((aligned(16)));

static void addCube(ColorVertex *o, float cx, float cy, float cz, float s, float hue)
{
    static const int f[6][4] = {
        { 0, 1, 3, 2 }, { 4, 5, 7, 6 }, { 0, 1, 5, 4 },
        { 2, 3, 7, 6 }, { 0, 2, 6, 4 }, { 1, 3, 7, 5 }
    };
    float vp[8][3];
    int i, q, n = 0;

    for (i = 0; i < 8; i++) {
        vp[i][0] = cx + ((i & 1) ? s : -s);
        vp[i][1] = cy + ((i & 2) ? s : -s);
        vp[i][2] = cz + ((i & 4) ? s : -s);
    }
    for (i = 0; i < 6; i++) {
        for (q = 0; q < 6; q++) {
            static const int ord[6] = { 0, 1, 2, 0, 2, 3 };
            int id = f[i][ord[q]];

            o[n].color = hueCol(hue + (float)i * 0.05f, 0x8Cu);
            o[n].x = vp[id][0];
            o[n].y = vp[id][1];
            o[n].z = vp[id][2];
            n++;
        }
    }
}

static void initSpiralCube(void)
{
    int i;

    for (i = 0; i < CB_N; i++) {
        float t = (float)i / (float)(CB_N - 1);
        float u = t * 6.2831853f * 2.20f;

        addCube(cbV + i * 36, fcos(u) * 1.70f, (t - 0.5f) * 4.10f, fsin(u) * 1.70f,
                0.20f + 0.12f * (1.0f - t), t);
    }
}

#if 0
static void sSpiralCube(unsigned int frame)
{
    INR_ON();
    sceGuDisable(GU_CULL_FACE);
    placeModel(0.0f, 0.0f, -7.40f, 0.10f, (float)frame * 0.005f);
    sceGuDrawArray(GU_TRIANGLES, VFMT_COL, CB_N * 36, 0, cbV);
    INR_OFF();
}
#endif

#define WV_R 80
#define WV_C 80
static ColorVertex wvV[WV_R][(WV_C + 1) * 2];

static void initWaveRib(void)
{
    int r, c;

    for (r = 0; r < WV_R; r++) {
        float tz = (float)r / (float)(WV_R - 1);

        for (c = 0; c <= WV_C; c++) {
            float tx = (float)c / (float)WV_C;
            float x = (tx - 0.5f) * 5.00f;
            float z = (tz - 0.5f) * 5.00f;
            float y = 0.42f * fsin(x * 1.9f + z * 1.3f)
                    + 0.26f * fsin(x * 3.1f - z * 2.4f);

            wvV[r][c * 2 + 0].color = hueCol(tx * 0.8f + tz * 0.35f, 0x88u);
            wvV[r][c * 2 + 0].x = x;
            wvV[r][c * 2 + 0].y = y;
            wvV[r][c * 2 + 0].z = z;

            wvV[r][c * 2 + 1].color = hueCol(tx * 0.8f + tz * 0.35f + 0.12f, 0x30u);
            wvV[r][c * 2 + 1].x = x;
            wvV[r][c * 2 + 1].y = y - 0.55f;
            wvV[r][c * 2 + 1].z = z;
        }
    }
}

#define CT_R 7
#define CT_S 200

#define GEOB_ct2V (sizeof(ColorVertex) * (CT_R * (CT_S + 1) * 2))
static ColorVertex (*ct2V)[(CT_S + 1) * 2];

#if 0
static void sContour(unsigned int frame)
{
    if (!ct2V) { initContour(); if (!ct2V) return; }
    int k;

    INR_ON();
    placeFlat(-6.40f, 0.26f, (float)frame * 0.0028f);
    for (k = 0; k < CT_R; k++)
        sceGuDrawArray(GU_LINES, VFMT_COL, (CT_S + 1) * 2, 0, ct2V[k]);
    INR_OFF();
}
#endif

#define TR_N 80000
#define TR_WIN 6000
static ColorVertex *trV = 0;

static void buildTrailStorm(int i0, int i1)
{

    trV = g_astBase[0];
    if (!trV) return;
    int i;

    for (i = i0; i < i1; i++) {
        float a, r, len, z, dr;
        float x0, y0, x1, y1;

        unsigned int seed = 0x9E3779B9u ^ ((unsigned int)i * 2654435761u);

        seed = seed * 1103515245u + 12345u;
        a = (float)((seed >> 8) & 0xFFFF) / 65535.0f * 6.2831853f;
        seed = seed * 1103515245u + 12345u;
        r = 0.35f + (float)((seed >> 8) & 0xFFFF) / 65535.0f * 2.05f;
        seed = seed * 1103515245u + 12345u;
        len = 0.12f + (float)((seed >> 8) & 0xFFFF) / 65535.0f * 0.55f;
        seed = seed * 1103515245u + 12345u;
        z = -0.6f - (float)((seed >> 8) & 0xFFFF) / 65535.0f * 8.4f;

        dr = 0.22f;
        x0 = fcos(a) * r;
        y0 = fsin(a) * r;
        x1 = fcos(a + len * 0.9f) * (r - dr * len);
        y1 = fsin(a + len * 0.9f) * (r - dr * len);

        trV[i * 2 + 0].color = hueCol(a / 6.2831853f + r * 0.42f, 0xE0u);
        trV[i * 2 + 0].x = x0;
        trV[i * 2 + 0].y = y0;
        trV[i * 2 + 0].z = z;

        trV[i * 2 + 1].color = hueCol(a / 6.2831853f + r * 0.42f + 0.06f, 0x00u);
        trV[i * 2 + 1].x = x1;
        trV[i * 2 + 1].y = y1;
        trV[i * 2 + 1].z = z;
    }
}

static int trEnsure(void)
{
    ColorVertex *p = astPtr(1001);

    if (!p) { astLoading(1001); return 0; }
    trV = p;
    return 1;
}

static void sTrailStorm(unsigned int frame)
{
    if (!trEnsure()) return;

    int i0 = (int)((unsigned int)frame * 190u % (unsigned int)(TR_N - TR_WIN)) & ~1;

    INR_ON();
    placeModel(0.0f, 0.0f, -6.80f, 0.20f, (float)frame * 0.0035f);
    sceGuDrawArray(GU_LINES, VFMT_COL, TR_WIN * 2, 0, trV + i0 * 2);
    INR_OFF();
}

static void buildIntro2(void)
{
    initOctagram();
    initSpringCoil();
    initRibbonTw();
    initTapering();
    initGradTower();
    initKaleido4();
    initSierpinski();
    initSpiralCube();
    initWaveRib();
}

#define SURF_ON()  enter3D();                       \
                   sceGuDisable(GU_TEXTURE_2D);     \
                   sceGuDisable(GU_LIGHTING);       \
                   sceGuDisable(GU_CULL_FACE);      \
                   sceGuEnable(GU_BLEND);           \
                   sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0)
#define SURF_OFF() sceGuDisable(GU_BLEND); sceGuEnable(GU_CULL_FACE)

#define QUAD2(arr, n, A, B, C, D, ca, cb)                    \
    do {                                                     \
        (arr)[n].color = (ca); (arr)[n].x = (A)[0]; (arr)[n].y = (A)[1]; (arr)[n].z = (A)[2]; (n)++; \
        (arr)[n].color = (cb); (arr)[n].x = (B)[0]; (arr)[n].y = (B)[1]; (arr)[n].z = (B)[2]; (n)++; \
        (arr)[n].color = (cb); (arr)[n].x = (C)[0]; (arr)[n].y = (C)[1]; (arr)[n].z = (C)[2]; (n)++; \
        (arr)[n].color = (ca); (arr)[n].x = (A)[0]; (arr)[n].y = (A)[1]; (arr)[n].z = (A)[2]; (n)++; \
        (arr)[n].color = (cb); (arr)[n].x = (C)[0]; (arr)[n].y = (C)[1]; (arr)[n].z = (C)[2]; (n)++; \
        (arr)[n].color = (ca); (arr)[n].x = (D)[0]; (arr)[n].y = (D)[1]; (arr)[n].z = (D)[2]; (n)++; \
    } while (0)

#define FS_N 512
static float fsTab[FS_N + 1];
static int fsReady = 0;

static void fsBuild(void)
{
    float h = 6.28318530718f / (float)FS_N;
    float sh = sinf(h), ch = cosf(h);
    float sn = 0.0f, cs = 1.0f;
    int i;

    for (i = 0; i < FS_N; i++) {
        float ns, nc;

        fsTab[i] = sn;
        ns = sn * ch + cs * sh;
        nc = cs * ch - sn * sh;
        sn = ns; cs = nc;
    }
    fsTab[FS_N] = 0.0f;
    fsReady = 1;
}

static void fsCheck(void)
{
    if (fsTab[64] > -0.1f && fsTab[64] < 0.1f) fsBuild();
}

static float fsin(float a)
{
    float x;
    int i;
    float f;

    if (!fsReady) fsBuild();
    x = a * 81.4873308631f;
    i = (int)x;
    f = x - (float)i;

    i = (i + FS_N * 64) & (FS_N - 1);
    return fsTab[i] + (fsTab[i + 1] - fsTab[i]) * f;
}

static float fcos(float a)
{
    return fsin(a + 1.57079632679f);
}

static void placeMath(float tx, float ty, float tz, unsigned int frame, float sc)
{
    float t = (float)frame * 0.0166667f;

    placeModelS(tx, ty + 0.085f * fsin(t * 0.90f), tz,
                0.21f + 0.15f * fsin(t * 0.63f),
                t * 0.45f,
                sc * (1.0f + 0.048f * fsin(t * 1.21f)));
}

#define KLB_N 80
static ColorVertex klbV[(KLB_N - 1) * (KLB_N - 1) * 6] __attribute__((aligned(16)));

static void klbP(float u, float v, float *o)
{
    float t = 2.0f + fcos(u * 0.5f) * fsin(v) - fsin(u * 0.5f) * fsin(2.0f * v);

    o[0] = t * fcos(u) * 0.52f;
    o[1] = t * fsin(u) * 0.52f;
    o[2] = (fsin(u * 0.5f) * fsin(v) + fcos(u * 0.5f) * fsin(2.0f * v)) * 0.52f;
}

static void initKleinbu(void)
{
    int i, j; unsigned int n = 0;

    for (i = 0; i < KLB_N - 1; i++) {
        for (j = 0; j < KLB_N - 1; j++) {
            float u0 = 6.2831853f * (float)i / (float)(KLB_N - 1);
            float u1 = 6.2831853f * (float)(i + 1) / (float)(KLB_N - 1);
            float v0 = 6.2831853f * (float)j / (float)(KLB_N - 1);
            float v1 = 6.2831853f * (float)(j + 1) / (float)(KLB_N - 1);
            float p00[3], p10[3], p11[3], p01[3];
            unsigned int c0 = hueCol((float)i / (float)KLB_N * 1.7f, 0xFFu);

            klbP(u0, v0, p00); klbP(u1, v0, p10);
            klbP(u1, v1, p11); klbP(u0, v1, p01);
            QUAD2(klbV, n, p00, p10, p11, p01, c0, c0);
        }
    }
}

#if 0
static void sKleinbu(unsigned int frame)
{
    SURF_ON();
    placeModel(0.0f, 0.0f, -7.20f, 0.30f, (float)frame * 0.0038f);
    sceGuDrawArray(GU_TRIANGLES, VFMT_COL, (KLB_N - 1) * (KLB_N - 1) * 6, 0, klbV);
    SURF_OFF();
}
#endif

#define SSH_N 88
static ColorVertex sshV[(SSH_N - 1) * (SSH_N - 1) * 6] __attribute__((aligned(16)));

static float sshR(float ang, float m, float n1, float n2, float n3)
{
    float t1 = powf(fabsf(fcos(m * ang * 0.25f)), n2);
    float t2 = powf(fabsf(fsin(m * ang * 0.25f)), n3);

    if (t1 + t2 < 1.0e-6f) return 0.0f;
    return powf(t1 + t2, -1.0f / n1);
}

static void sshP(float th, float ph, float *o)
{
    float r1 = sshR(th, 7.0f, 0.6f, 1.4f, 1.4f);
    float r2 = sshR(ph, 7.0f, 0.6f, 1.4f, 1.4f);
    float cr = 2.20f * r2 * fcos(ph);

    o[0] = cr * r1 * fcos(th);
    o[1] = cr * r1 * fsin(th);
    o[2] = 2.20f * r2 * fsin(ph);
}

static void initSuperSh(void)
{
    int i, j; unsigned int n = 0;

    for (i = 0; i < SSH_N - 1; i++) {
        for (j = 0; j < SSH_N - 1; j++) {
            float t0 = 6.2831853f * (float)i / (float)(SSH_N - 1);
            float t1 = 6.2831853f * (float)(i + 1) / (float)(SSH_N - 1);
            float f0 = -1.5707963f + 3.1415927f * (float)j / (float)(SSH_N - 1);
            float f1 = -1.5707963f + 3.1415927f * (float)(j + 1) / (float)(SSH_N - 1);
            float p00[3], p10[3], p11[3], p01[3];
            unsigned int c0 = hueCol((float)j / (float)SSH_N * 2.2f, 0xFFu);

            sshP(t0, f0, p00); sshP(t1, f0, p10);
            sshP(t1, f1, p11); sshP(t0, f1, p01);
            QUAD2(sshV, n, p00, p10, p11, p01, c0, c0);
        }
    }
}

#if 0
static void sSuperSh(unsigned int frame)
{
    SURF_ON();
    placeModel(0.0f, 0.0f, -8.20f, 0.22f, (float)frame * 0.0034f);
    sceGuDrawArray(GU_TRIANGLES, VFMT_COL, (SSH_N - 1) * (SSH_N - 1) * 6, 0, sshV);
    SURF_OFF();
}
#endif

#define SHR_N 88
static ColorVertex shrV[(SHR_N - 1) * SHR_N * 6] __attribute__((aligned(16)));

static void shrP(float th, float ph, float *o)
{
    float r = 1.0f + 0.34f * fcos(4.0f * th) * fsin(3.0f * ph)
                   + 0.18f * fcos(6.0f * ph) + 0.10f * fsin(8.0f * th + ph);
    float rc = r * fcos(ph);

    o[0] = 2.15f * rc * fcos(th);
    o[1] = 2.15f * rc * fsin(th);
    o[2] = 2.15f * r * fsin(ph);
}

static void initSphHarm(void)
{
    int i, j; unsigned int n = 0;

    for (i = 0; i < SHR_N - 1; i++) {
        for (j = 0; j < SHR_N; j++) {
            float t0 = 6.2831853f * (float)i / (float)(SHR_N - 1);
            float t1 = 6.2831853f * (float)(i + 1) / (float)(SHR_N - 1);
            float f0 = -1.5707963f + 3.1415927f * (float)j / (float)(SHR_N - 1);
            float f1 = -1.5707963f + 3.1415927f * (float)(j + 1) / (float)(SHR_N - 1);
            float p00[3], p10[3], p11[3], p01[3];
            unsigned int c0 = hueCol((float)i / (float)SHR_N * 2.0f, 0xFFu);

            if (j == SHR_N - 1) f1 = f0;
            shrP(t0, f0, p00); shrP(t1, f0, p10);
            shrP(t1, f1, p11); shrP(t0, f1, p01);
            QUAD2(shrV, n, p00, p10, p11, p01, c0, c0);
        }
    }
}

#if 0
static void sSphHarm(unsigned int frame)
{
    SURF_ON();
    placeModel(0.0f, 0.0f, -7.40f, 0.18f, (float)frame * 0.0031f);
    sceGuDrawArray(GU_TRIANGLES, VFMT_COL, (SHR_N - 1) * SHR_N * 6, 0, shrV);
    SURF_OFF();
}
#endif

#define ENP_N 88
static ColorVertex *enpV = 0;

static void enpP(float u, float v, float *o)
{
    o[0] = (u - u * u * u / 3.0f + u * v * v) * 0.30f;
    o[1] = (v - v * v * v / 3.0f + v * u * u) * 0.30f;
    o[2] = (u * u - v * v) * 0.30f;
}

static void buildEnneper(int i0, int i1)
{

    enpV = g_astBase[1];
    if (!enpV) return;
    int i, j; unsigned int n = (unsigned int)i0 * (unsigned int)(ENP_N - 1) * 6u;

    for (i = i0; i < i1; i++) {
        for (j = 0; j < ENP_N - 1; j++) {
            float u0 = -1.9f + 3.8f * (float)i / (float)(ENP_N - 1);
            float u1 = -1.9f + 3.8f * (float)(i + 1) / (float)(ENP_N - 1);
            float v0 = -1.9f + 3.8f * (float)j / (float)(ENP_N - 1);
            float v1 = -1.9f + 3.8f * (float)(j + 1) / (float)(ENP_N - 1);
            float p00[3], p10[3], p11[3], p01[3];
            unsigned int c0 = hueCol((float)i / (float)ENP_N + (float)j / (float)ENP_N, 0xFFu);

            enpP(u0, v0, p00); enpP(u1, v0, p10);
            enpP(u1, v1, p11); enpP(u0, v1, p01);
            QUAD2(enpV, n, p00, p10, p11, p01, c0, c0);
        }
    }
}

static int enpEnsure(void)
{
    ColorVertex *p = astPtr(1002);

    if (!p) { astLoading(1002); return 0; }
    enpV = p;
    return 1;
}

static void sEnneper(unsigned int frame)
{
    if (!enpEnsure()) return;

    SURF_ON();
    placeModel(0.0f, 0.0f, -6.80f, 0.34f, (float)frame * 0.0042f);
    sceGuDrawArray(GU_TRIANGLES, VFMT_COL, (ENP_N - 1) * (ENP_N - 1) * 6, 0, enpV);
    SURF_OFF();
}

#define DNI_N 96
static ColorVertex dniV[(DNI_N - 1) * (DNI_N - 1) * 6] __attribute__((aligned(16)));

static void dniP(float u, float v, float *o)
{
    float sv = fsin(v);
    float zz;

    if (sv < 1.0e-3f) sv = 1.0e-3f;
    zz = fcos(v) + logf(tanf(v * 0.5f));

    o[0] = fcos(u) * sv * 0.98f;
    o[2] = fsin(u) * sv * 0.98f;
    o[1] = zz * 0.62f + 0.22f * u - 1.35f;
}

static void initDini(void)
{
    int i, j; unsigned int n = 0;

    for (i = 0; i < DNI_N - 1; i++) {
        for (j = 0; j < DNI_N - 1; j++) {
            float u0 = 12.566371f * (float)i / (float)(DNI_N - 1);
            float u1 = 12.566371f * (float)(i + 1) / (float)(DNI_N - 1);
            float v0 = 0.13f + 1.34f * (float)j / (float)(DNI_N - 1);
            float v1 = 0.13f + 1.34f * (float)(j + 1) / (float)(DNI_N - 1);
            float p00[3], p10[3], p11[3], p01[3];
            unsigned int c0 = hueCol((float)i / (float)DNI_N * 2.6f, 0xFFu);

            dniP(u0, v0, p00); dniP(u1, v0, p10);
            dniP(u1, v1, p11); dniP(u0, v1, p01);
            QUAD2(dniV, n, p00, p10, p11, p01, c0, c0);
        }
    }
}

#if 0
static void sDini(unsigned int frame)
{
    SURF_ON();
    placeMath(0.0f, -0.55f, -7.90f, frame, 1.0f);
    sceGuDrawArray(GU_TRIANGLES, VFMT_COL, (DNI_N - 1) * (DNI_N - 1) * 6, 0, dniV);
    SURF_OFF();
}
#endif

#define RMN_N 80
static ColorVertex rmnV[(RMN_N - 1) * (RMN_N - 1) * 6] __attribute__((aligned(16)));

static void rmnP(float u, float v, float *o)
{
    float cv = fcos(v);
    float s2v = fsin(2.0f * v);

    o[0] = 2.35f * fsin(2.0f * u) * cv * cv;
    o[1] = 2.35f * fsin(u) * s2v;
    o[2] = 2.35f * fcos(u) * s2v;
}

static void initRoman(void)
{
    int i, j; unsigned int n = 0;

    for (i = 0; i < RMN_N - 1; i++) {
        for (j = 0; j < RMN_N - 1; j++) {
            float u0 = 3.1415927f * (float)i / (float)(RMN_N - 1);
            float u1 = 3.1415927f * (float)(i + 1) / (float)(RMN_N - 1);
            float v0 = 3.1415927f * (float)j / (float)(RMN_N - 1);
            float v1 = 3.1415927f * (float)(j + 1) / (float)(RMN_N - 1);
            float p00[3], p10[3], p11[3], p01[3];
            unsigned int c0 = hueCol((float)j / (float)RMN_N * 1.9f +
                                     (float)i / (float)RMN_N * 1.1f, 0xFFu);

            rmnP(u0, v0, p00); rmnP(u1, v0, p10);
            rmnP(u1, v1, p11); rmnP(u0, v1, p01);
            QUAD2(rmnV, n, p00, p10, p11, p01, c0, c0);
        }
    }
}

#if 0
static void sRoman(unsigned int frame)
{
    SURF_ON();
    placeMath(0.0f, 0.0f, -7.00f, frame, 1.0f);
    sceGuDrawArray(GU_TRIANGLES, VFMT_COL, (RMN_N - 1) * (RMN_N - 1) * 6, 0, rmnV);
    SURF_OFF();
}
#endif

#define CTN_N 72

#define GEOB_ctnV (sizeof(ColorVertex) * ((CTN_N - 1) * (CTN_N - 1) * 6))
static ColorVertex *ctnV;

#define HYT_N 64
static ColorVertex hytV[(HYT_N - 1) * (HYT_N - 1) * 6] __attribute__((aligned(16)));

static void hytP(float u, float v, float *o)
{
    float X = 1.30f * fcos(u), Y = 1.30f * fsin(u);
    float Z = 0.88f * fcos(v), W = 0.88f * fsin(v);
    float X2, Y2, Z2, W2, k;

    X2 = X * 0.6428f - W * 0.7660f;
    W2 = X * 0.7660f + W * 0.6428f;
    Y2 = Y * 0.8660f - Z * 0.5000f;
    Z2 = Y * 0.5000f + Z * 0.8660f;

    k  = 2.30f / (3.10f + W2);
    o[0] = X2 * k;
    o[1] = Y2 * k;
    o[2] = Z2 * k;
}

static void initHypTor(void)
{
    int i, j; unsigned int n = 0;

    for (i = 0; i < HYT_N - 1; i++) {
        for (j = 0; j < HYT_N - 1; j++) {
            float u0 = 6.2831853f * (float)i / (float)(HYT_N - 1);
            float u1 = 6.2831853f * (float)(i + 1) / (float)(HYT_N - 1);
            float v0 = 6.2831853f * (float)j / (float)(HYT_N - 1);
            float v1 = 6.2831853f * (float)(j + 1) / (float)(HYT_N - 1);
            float p00[3], p10[3], p11[3], p01[3];
            unsigned int c0 = hueCol((float)i / (float)HYT_N * 1.6f +
                                     (float)j / (float)HYT_N * 0.9f, 0xFFu);

            hytP(u0, v0, p00); hytP(u1, v0, p10);
            hytP(u1, v1, p11); hytP(u0, v1, p01);
            QUAD2(hytV, n, p00, p10, p11, p01, c0, c0);
        }
    }
}

#if 0
static void sHypTor(unsigned int frame)
{
    SURF_ON();
    placeMath(0.0f, 0.0f, -7.00f, frame, 1.0f);
    sceGuDrawArray(GU_TRIANGLES, VFMT_COL, (HYT_N - 1) * (HYT_N - 1) * 6, 0, hytV);
    SURF_OFF();
}
#endif

#define BOU_N 96
static ColorVertex bouV[(BOU_N - 1) * (BOU_N - 1) * 6] __attribute__((aligned(16)));

static void bouP(float u, float v, float *o)
{
    float uu = u * u;
    float c2 = fcos(2.0f * v), s2 = fsin(2.0f * v);

    o[0] = (u * fcos(v) - uu * 0.5f * c2) * 0.88f;
    o[1] = (-u * fsin(v) - uu * 0.5f * s2) * 0.88f;
    o[2] = (0.9428f * powf(u, 1.5f) * fcos(1.5f * v)) * 0.88f;
}

static void initBour(void)
{
    int i, j; unsigned int n = 0;

    for (i = 0; i < BOU_N - 1; i++) {
        for (j = 0; j < BOU_N - 1; j++) {
            float u0 = 0.02f + 1.72f * (float)i / (float)(BOU_N - 1);
            float u1 = 0.02f + 1.72f * (float)(i + 1) / (float)(BOU_N - 1);
            float v0 = 6.2831853f * (float)j / (float)(BOU_N - 1);
            float v1 = 6.2831853f * (float)(j + 1) / (float)(BOU_N - 1);
            float p00[3], p10[3], p11[3], p01[3];
            unsigned int c0 = hueCol((float)i / (float)BOU_N * 1.4f +
                                     (float)j / (float)BOU_N * 1.1f, 0xFFu);

            bouP(u0, v0, p00); bouP(u1, v0, p10);
            bouP(u1, v1, p11); bouP(u0, v1, p01);
            QUAD2(bouV, n, p00, p10, p11, p01, c0, c0);
        }
    }
}

#if 0
static void sBour(unsigned int frame)
{
    SURF_ON();
    placeMath(0.0f, 0.0f, -7.00f, frame, 1.0f);
    sceGuDrawArray(GU_TRIANGLES, VFMT_COL, (BOU_N - 1) * (BOU_N - 1) * 6, 0, bouV);
    SURF_OFF();
}
#endif

#define MMP_N 88
static ColorVertex mmpV[(MMP_N - 1) * (MMP_N - 1) * 6] __attribute__((aligned(16)));

static void mmpP(float th, float ph, float *o)
{
    float r = 1.0f + 0.40f * fsin(5.0f * th) * fsin(4.0f * ph)
                   + 0.16f * fcos(9.0f * ph) + 0.08f * fcos(7.0f * th);
    float rc = r * fcos(ph);

    o[0] = 2.05f * rc * fcos(th);
    o[1] = 2.05f * rc * fsin(th);
    o[2] = 2.05f * r * fsin(ph);
}

static void initMmp(void)
{
    int i, j; unsigned int n = 0;

    for (i = 0; i < MMP_N - 1; i++) {
        for (j = 0; j < MMP_N - 1; j++) {
            float t0 = 6.2831853f * (float)i / (float)(MMP_N - 1);
            float t1 = 6.2831853f * (float)(i + 1) / (float)(MMP_N - 1);
            float f0 = -1.5707963f + 3.1415927f * (float)j / (float)(MMP_N - 1);
            float f1 = -1.5707963f + 3.1415927f * (float)(j + 1) / (float)(MMP_N - 1);
            float p00[3], p10[3], p11[3], p01[3];
            unsigned int c0 = hueCol((float)i / (float)MMP_N * 2.4f +
                                     (float)j / (float)MMP_N * 0.8f, 0xFFu);

            mmpP(t0, f0, p00); mmpP(t1, f0, p10);
            mmpP(t1, f1, p11); mmpP(t0, f1, p01);
            QUAD2(mmpV, n, p00, p10, p11, p01, c0, c0);
        }
    }
}

#if 0
static void sMmp(unsigned int frame)
{
    SURF_ON();
    placeMath(0.0f, 0.0f, -7.40f, frame, 1.0f);
    sceGuDrawArray(GU_TRIANGLES, VFMT_COL, (MMP_N - 1) * (MMP_N - 1) * 6, 0, mmpV);
    SURF_OFF();
}
#endif

#define TFK_SEG 420
#define TFK_Q   6

#define GEOB_tfkV (sizeof(ColorVertex) * ((TFK_SEG - 1) * TFK_Q * 6))
static ColorVertex *tfkV;

#define RLD_N 48
#define RLD_L 9
#define RLD_P 33

#define GEOB_rldV (sizeof(ColorVertex) * ((RLD_N - 1) * (RLD_N - 1) * 6))
static ColorVertex *rldV;

#define HOP_NF 36
#define HOP_NP 44
static ColorVertex hopV[HOP_NF * HOP_NP] __attribute__((aligned(16)));

static void initHopf(void)
{
    int f, p; unsigned int n = 0;

    for (f = 0; f < HOP_NF; f++) {
        float th = 3.1415927f * (float)f / (float)HOP_NF;
        float ph = 6.2831853f * (float)f / (float)HOP_NF * 3.0f;

        for (p = 0; p < HOP_NP; p++) {
            float ps = 6.2831853f * (float)p / (float)(HOP_NP - 1);
            float a1 = ph + ps, a2 = ph - ps;
            float x = fcos(th * 0.5f) * fcos(a1);
            float y = fcos(th * 0.5f) * fsin(a1);
            float z = fsin(th * 0.5f) * fcos(a2);
            float w = fsin(th * 0.5f) * fsin(a2);
            float d = 1.0f - w;

            if (d < 0.46f) d = 0.46f;
            hopV[n].x = x / d * 1.48f;
            hopV[n].y = y / d * 1.48f;
            hopV[n].z = z / d * 1.48f;
            hopV[n].color = hueCol((float)f / (float)HOP_NF * 2.2f +
                                  (float)p / (float)HOP_NP * 0.3f, 0xB0u);
            n++;
        }
    }
}

static const float geoP0[12][3] = {
    { -1.0f, 1.618f, 0.0f }, { 1.0f, 1.618f, 0.0f },
    { -1.0f, -1.618f, 0.0f }, { 1.0f, -1.618f, 0.0f },
    { 0.0f, -1.0f, 1.618f }, { 0.0f, 1.0f, 1.618f },
    { 0.0f, -1.0f, -1.618f }, { 0.0f, 1.0f, -1.618f },
    { 1.618f, 0.0f, -1.0f }, { 1.618f, 0.0f, 1.0f },
    { -1.618f, 0.0f, -1.0f }, { -1.618f, 0.0f, 1.0f }
};
static const int geoF0[20][3] = {
    { 0, 11, 5 }, { 0, 5, 1 }, { 0, 1, 7 }, { 0, 7, 10 }, { 0, 10, 11 },
    { 1, 5, 9 }, { 5, 11, 4 }, { 11, 10, 2 }, { 10, 7, 6 }, { 7, 1, 8 },
    { 3, 9, 4 }, { 3, 4, 2 }, { 3, 2, 6 }, { 3, 6, 8 }, { 3, 8, 9 },
    { 4, 9, 5 }, { 2, 4, 11 }, { 6, 2, 10 }, { 8, 6, 7 }, { 9, 8, 1 }
};
#define GEO_F 20
static ColorVertex geoV[GEO_F * 4 * 3 * 2] __attribute__((aligned(16)));
static ColorVertex geoFil[GEO_F * 4 * 3] __attribute__((aligned(16)));
static unsigned int geoFilN = 0;

static void geoNorm(float *p)
{
    float l = sqrtf(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]);

    if (l < 1.0e-6f) return;
    p[0] /= l; p[1] /= l; p[2] /= l;
}

static void geoMid(const float *a, const float *b, float *o)
{
    o[0] = (a[0] + b[0]) * 0.5f;
    o[1] = (a[1] + b[1]) * 0.5f;
    o[2] = (a[2] + b[2]) * 0.5f;
    geoNorm(o);
}

static void initGeode(void)
{
    int f, e; unsigned int n = 0;

    geoFilN = 0;
    for (f = 0; f < 20; f++) {
        float v0[3], v1[3], v2[3], m01[3], m12[3], m20[3];
        int i;

        for (i = 0; i < 3; i++) {
            v0[i] = geoP0[geoF0[f][0]][i];
            v1[i] = geoP0[geoF0[f][1]][i];
            v2[i] = geoP0[geoF0[f][2]][i];
        }
        geoNorm(v0); geoNorm(v1); geoNorm(v2);
        geoMid(v0, v1, m01); geoMid(v1, v2, m12); geoMid(v2, v0, m20);

        for (i = 0; i < 3; i++) { m01[i] *= 2.6f; m12[i] *= 2.6f; m20[i] *= 2.6f; }

        {
            float *t[4][3];
            float s0[3], s1[3], s2[3];

            for (i = 0; i < 3; i++) {
                s0[i] = v0[i] * 2.6f; s1[i] = v1[i] * 2.6f; s2[i] = v2[i] * 2.6f;
            }
            t[0][0] = s0; t[0][1] = m01; t[0][2] = m20;
            t[1][0] = m01; t[1][1] = s1; t[1][2] = m12;
            t[2][0] = m20; t[2][1] = m12; t[2][2] = s2;
            t[3][0] = m01; t[3][1] = m12; t[3][2] = m20;

            for (i = 0; i < 4; i++) {
                unsigned int c0 = hueCol((float)i * 0.7f, 0xFFu);
                unsigned int cf = C4(8, 13, 26, 0xFF);

                for (e = 0; e < 3; e++) {
                    float *a = t[i][e], *b = t[i][(e + 1) % 3];

                    geoV[n].color = c0; geoV[n].x = a[0]; geoV[n].y = a[1]; geoV[n].z = a[2]; n++;
                    geoV[n].color = c0; geoV[n].x = b[0]; geoV[n].y = b[1]; geoV[n].z = b[2]; n++;

                    geoFil[geoFilN].color = cf;
                    geoFil[geoFilN].x = a[0] * 0.962f;
                    geoFil[geoFilN].y = a[1] * 0.962f;
                    geoFil[geoFilN].z = a[2] * 0.962f;
                    geoFilN++;
                }
            }
        }
    }
}

#if 0
static void sGeode(unsigned int frame)
{
    SURF_ON();
    sceGuDisable(GU_BLEND);
    placeMath(0.0f, 0.0f, -7.20f, frame, 1.0f);
    sceGuDrawArray(GU_TRIANGLES, VFMT_COL, geoFilN, 0, geoFil);
    sceGuDrawArray(GU_LINES, VFMT_COL, GEO_F * 4 * 3 * 2, 0, geoV);
    SURF_OFF();
}
#endif

#define LIS_N 260
#define LIS_C 20

#define GEOB_lisV (sizeof(ColorVertex) * (LIS_C * LIS_N))
static ColorVertex *lisV;

#define CEL_SEG 300
#define CEL_Q   5
static ColorVertex celV[CEL_SEG * CEL_Q * 6] __attribute__((aligned(16)));

static void celC(float t, float *c)
{
    float rr = 1.62f + 0.46f * fcos(7.0f * t);

    c[0] = rr * fcos(t);
    c[1] = 0.66f * fsin(7.0f * t);
    c[2] = rr * fsin(t);
}

static void initCeltic(void)
{
    static float cc[CEL_SEG][3];
    static float fr[CEL_SEG][3];
    float tube = 0.135f;
    int i, q;
    unsigned int n = 0;

    for (i = 0; i < CEL_SEG; i++)
        celC(6.2831853f * (float)i / (float)CEL_SEG, cc[i]);

    fr[0][0] = 0.0f; fr[0][1] = 1.0f; fr[0][2] = 0.0f;
    for (i = 0; i < CEL_SEG; i++) {
        int a = i, b = (i + 1) % CEL_SEG;
        float tx = cc[b][0] - cc[a][0];
        float ty = cc[b][1] - cc[a][1];
        float tz = cc[b][2] - cc[a][2];
        float tl = sqrtf(tx * tx + ty * ty + tz * tz);

        if (tl < 1.0e-6f) { tx = 0.0f; ty = 1.0f; tz = 0.0f; tl = 1.0f; }
        tx /= tl; ty /= tl; tz /= tl;

        if (i > 0) {
            float d = fr[i - 1][0] * tx + fr[i - 1][1] * ty + fr[i - 1][2] * tz;

            fr[i][0] = fr[i - 1][0] - tx * d;
            fr[i][1] = fr[i - 1][1] - ty * d;
            fr[i][2] = fr[i - 1][2] - tz * d;
            tl = sqrtf(fr[i][0] * fr[i][0] + fr[i][1] * fr[i][1] + fr[i][2] * fr[i][2]);
            if (tl < 1.0e-5f) {
                fr[i][0] = ty; fr[i][1] = -tx; fr[i][2] = 0.0f;
                tl = sqrtf(fr[i][0] * fr[i][0] + fr[i][1] * fr[i][1]);
                if (tl < 1.0e-5f) { fr[i][0] = 1.0f; fr[i][1] = 0.0f; tl = 1.0f; }
            }
            fr[i][0] /= tl; fr[i][1] /= tl; fr[i][2] /= tl;
        }
    }

    for (i = 0; i < CEL_SEG; i++) {
        int b = (i + 1) % CEL_SEG;
        float tx = cc[b][0] - cc[i][0];
        float ty = cc[b][1] - cc[i][1];
        float tz = cc[b][2] - cc[i][2];
        float ux = fr[i][1] * tz - fr[i][2] * ty;
        float uy = fr[i][2] * tx - fr[i][0] * tz;
        float uz = fr[i][0] * ty - fr[i][1] * tx;
        float ul = sqrtf(ux * ux + uy * uy + uz * uz);
        unsigned int c0 = hueCol((float)i / (float)CEL_SEG * 2.4f, 0xFFu);
        int j;
        float ring[2][CEL_Q + 1][3];

        if (ul < 1.0e-6f) { ux = 1.0f; uy = 0.0f; uz = 0.0f; ul = 1.0f; }
        ux /= ul; uy /= ul; uz /= ul;

        for (j = 0; j < 2; j++) {
            int id = (j == 0) ? i : b;

            for (q = 0; q <= CEL_Q; q++) {
                float ang = 6.2831853f * (float)q / (float)CEL_Q;
                float ca = fcos(ang) * tube, sa = fsin(ang) * tube;

                ring[j][q][0] = cc[id][0] + fr[id][0] * ca + ux * sa;
                ring[j][q][1] = cc[id][1] + fr[id][1] * ca + uy * sa;
                ring[j][q][2] = cc[id][2] + fr[id][2] * ca + uz * sa;
            }
        }
        for (q = 0; q < CEL_Q; q++)
            QUAD2(celV, n, ring[0][q], ring[1][q], ring[1][q + 1], ring[0][q + 1], c0, c0);
    }
}

#if 0
static void sCeltic(unsigned int frame)
{
    SURF_ON();
    placeMath(0.0f, 0.0f, -6.90f, frame, 1.0f);
    sceGuDrawArray(GU_TRIANGLES, VFMT_COL, CEL_SEG * CEL_Q * 6, 0, celV);
    SURF_OFF();
}
#endif

#define TEN_N 620
#define TEN_WL 10
#define TEN_MR 24
static ColorVertex tenV[TEN_N * 2] __attribute__((aligned(16)));
static ColorVertex tenW[TEN_WL * 25 + TEN_MR * 17] __attribute__((aligned(16)));

static void initTennis(void)
{
    int i, s;

    for (s = 0; s < 2; s++) {
        float sg = (s == 0) ? 1.0f : -1.0f;

        for (i = 0; i < TEN_N; i++) {
            float th = 3.1415927f * (float)i / (float)(TEN_N - 1);
            float ph = sg * 5.0f * th + (float)s * 0.5f;
            float st = fsin(th);

            tenV[s * TEN_N + i].x = 2.05f * st * fcos(ph);
            tenV[s * TEN_N + i].y = 2.05f * st * fsin(ph);
            tenV[s * TEN_N + i].z = 2.05f * fcos(th);
            tenV[s * TEN_N + i].color = hueCol((float)i / (float)TEN_N * 2.4f +
                                               (float)s * 0.5f, 0xD8u);
        }
    }
    {
        unsigned int n = 0;
        unsigned int dim = C4(24, 34, 46, 0xFF);
        int li, mi;

        for (li = 0; li < TEN_WL; li++) {
            float th = 3.1415927f * (float)(li + 1) / (float)(TEN_WL + 1);
            int q;

            for (q = 0; q <= 24; q++) {
                float ph = 6.2831853f * (float)q / 24.0f;

                tenW[n].color = dim;
                tenW[n].x = 2.02f * fsin(th) * fcos(ph);
                tenW[n].y = 2.02f * fsin(th) * fsin(ph);
                tenW[n].z = 2.02f * fcos(th);
                n++;
            }
        }
        for (mi = 0; mi < TEN_MR; mi++) {
            float ph = 6.2831853f * (float)mi / (float)TEN_MR;
            int q;

            for (q = 0; q <= 16; q++) {
                float th = 3.1415927f * (float)q / 16.0f;

                tenW[n].color = dim;
                tenW[n].x = 2.02f * fsin(th) * fcos(ph);
                tenW[n].y = 2.02f * fsin(th) * fsin(ph);
                tenW[n].z = 2.02f * fcos(th);
                n++;
            }
        }
    }
}

#if 0
static void sTennis(unsigned int frame)
{
    int s;

    INR_ON();
    placeMath(0.0f, 0.0f, -7.00f, frame, 1.0f);
    for (s = 0; s < TEN_WL; s++)
        sceGuDrawArray(GU_LINE_STRIP, VFMT_COL, 25, 0, &tenW[s * 25]);
    for (s = 0; s < TEN_MR; s++)
        sceGuDrawArray(GU_LINE_STRIP, VFMT_COL, 17, 0,
                       &tenW[TEN_WL * 25 + s * 17]);
    for (s = 0; s < 2; s++)
        sceGuDrawArray(GU_LINE_STRIP, VFMT_COL, TEN_N, 0, &tenV[s * TEN_N]);
    INR_OFF();
}
#endif

#define MB2_N 64
#define MB2_W 10
static ColorVertex mb2V[2 * (MB2_N - 1) * MB2_W * 6] __attribute__((aligned(16)));

static void mb2P(float u, float v, float *o, float ph, int band)
{
    float c = fcos(u * 0.5f + ph);
    float rr = 1.0f + v * 0.42f * c;
    float x = rr * fcos(u) * 1.55f;
    float y = rr * fsin(u) * 1.55f;
    float z = v * 0.42f * fsin(u * 0.5f + ph) * 1.55f;

    if (band) {
        float t = y;

        y = -z;
        z = t;
    }
    o[0] = x; o[1] = y; o[2] = z;
}

static void initMobius2(void)
{
    int b, i, j; unsigned int n = 0;

    for (b = 0; b < 2; b++) {
        float ph = (b == 0) ? 0.0f : 1.5707963f;

        for (i = 0; i < MB2_N - 1; i++) {
            for (j = 0; j < MB2_W; j++) {
                float u0 = 6.2831853f * (float)i / (float)(MB2_N - 1);
                float u1 = 6.2831853f * (float)(i + 1) / (float)(MB2_N - 1);
                float v0 = -1.0f + 2.0f * (float)j / (float)MB2_W;
                float v1 = -1.0f + 2.0f * (float)(j + 1) / (float)MB2_W;
                float p00[3], p10[3], p11[3], p01[3];
                unsigned int c0 = hueCol((float)i / (float)MB2_N * 2.0f +
                                         (float)b * 0.9f, 0xFFu);

                mb2P(u0, v0, p00, ph, b); mb2P(u1, v0, p10, ph, b);
                mb2P(u1, v1, p11, ph, b); mb2P(u0, v1, p01, ph, b);
                QUAD2(mb2V, n, p00, p10, p11, p01, c0, c0);
            }
        }
    }
}

#if 0
static void sMobius2(unsigned int frame)
{
    SURF_ON();
    placeMath(0.0f, 0.0f, -7.00f, frame, 1.0f);
    sceGuDrawArray(GU_TRIANGLES, VFMT_COL, 2 * (MB2_N - 1) * MB2_W * 6, 0, mb2V);
    SURF_OFF();
}
#endif

#define WCV_S 8
#define WCV_N (WCV_S * WCV_S * WCV_S)
static ColorVertex wcvV[WCV_N * 6] __attribute__((aligned(16)));

static void initWaveCube(void)
{
    int i, j, k; unsigned int n = 0;

    for (i = 0; i < WCV_S; i++) {
        for (j = 0; j < WCV_S; j++) {
            for (k = 0; k < WCV_S; k++) {
                float x = -1.0f + 2.0f * (float)i / (float)(WCV_S - 1);
                float y = -1.0f + 2.0f * (float)j / (float)(WCV_S - 1);
                float z = -1.0f + 2.0f * (float)k / (float)(WCV_S - 1);
                float r = sqrtf(x * x + y * y + z * z);
                float s = 1.75f, d = 0.055f;
                unsigned int c = hueCol(r * 1.9f + y * 0.8f, 0xC0u);
                int e;

                x *= s; y *= s; z *= s;
                for (e = 0; e < 3; e++) {
                    float ax = x, ay = y, az = z;
                    float bx = x, by = y, bz = z;

                    if (e == 0) { ax -= d; bx += d; }
                    else if (e == 1) { ay -= d; by += d; }
                    else { az -= d; bz += d; }

                    wcvV[n].color = c; wcvV[n].x = ax; wcvV[n].y = ay; wcvV[n].z = az; n++;
                    wcvV[n].color = c; wcvV[n].x = bx; wcvV[n].y = by; wcvV[n].z = bz; n++;
                }
            }
        }
    }
}

#if 0
static void sWaveCube(unsigned int frame)
{
    INR_ON();
    placeMath(0.0f, 0.0f, -7.60f, frame, 1.0f);
    sceGuDrawArray(GU_LINES, VFMT_COL, WCV_N * 6, 0, wcvV);
    INR_OFF();
}
#endif

#define STP_N 20
#define STP_COL 10
static ColorVertex stpV[STP_N * 12] __attribute__((aligned(16)));
static ColorVertex stpC[STP_COL * 6] __attribute__((aligned(16)));
static ColorVertex stpR[2 * 44] __attribute__((aligned(16)));
static unsigned int stpN = 0, stpCN = 0, stpRN = 0;

static void stpQuad(float x0, float y0, float z0, float x1, float y1, float z1,
                    float x2, float y2, float z2, float x3, float y3, float z3,
                    unsigned int c)
{
    stpV[stpN].color = c; stpV[stpN].x = x0; stpV[stpN].y = y0; stpV[stpN].z = z0; stpN++;
    stpV[stpN].color = c; stpV[stpN].x = x1; stpV[stpN].y = y1; stpV[stpN].z = z1; stpN++;
    stpV[stpN].color = c; stpV[stpN].x = x2; stpV[stpN].y = y2; stpV[stpN].z = z2; stpN++;
    stpV[stpN].color = c; stpV[stpN].x = x0; stpV[stpN].y = y0; stpV[stpN].z = z0; stpN++;
    stpV[stpN].color = c; stpV[stpN].x = x2; stpV[stpN].y = y2; stpV[stpN].z = z2; stpN++;
    stpV[stpN].color = c; stpV[stpN].x = x3; stpV[stpN].y = y3; stpV[stpN].z = z3; stpN++;
}

static void initSpiralSt(void)
{
    int i, q;
    float r0 = 0.32f, r1 = 1.32f;

    stpN = 0; stpCN = 0; stpRN = 0;
    for (i = 0; i < STP_N; i++) {
        float a0 = (float)i * 0.31f, a1 = a0 + 0.285f;
        float y = -1.55f + 0.163f * (float)i;
        unsigned int c = hueCol((float)i / (float)STP_N * 2.5f, 0xE8u);

        stpQuad(r0 * fcos(a0), y, r0 * fsin(a0),
                r1 * fcos(a0), y, r1 * fsin(a0),
                r1 * fcos(a1), y, r1 * fsin(a1),
                r0 * fcos(a1), y, r0 * fsin(a1), c);

        stpQuad(r1 * fcos(a0), y, r1 * fsin(a0),
                r1 * fcos(a0), y + 0.163f, r1 * fsin(a0),
                r1 * fcos(a1), y + 0.163f, r1 * fsin(a1),
                r1 * fcos(a1), y, r1 * fsin(a1), c);
    }

    for (q = 0; q < STP_COL; q++) {
        float b0 = 6.2831853f * (float)q / (float)STP_COL;
        float b1 = 6.2831853f * (float)(q + 1) / (float)STP_COL;
        float x0 = 0.30f * fcos(b0), z0 = 0.30f * fsin(b0);
        float x1 = 0.30f * fcos(b1), z1 = 0.30f * fsin(b1);
        unsigned int c = C4(70, 92, 130, 0xFF);

        stpC[stpCN].color = c; stpC[stpCN].x = x0; stpC[stpCN].y = -1.60f; stpC[stpCN].z = z0; stpCN++;
        stpC[stpCN].color = c; stpC[stpCN].x = x0; stpC[stpCN].y = 1.60f; stpC[stpCN].z = z0; stpCN++;
        stpC[stpCN].color = c; stpC[stpCN].x = x1; stpC[stpCN].y = 1.60f; stpC[stpCN].z = z1; stpCN++;
        stpC[stpCN].color = c; stpC[stpCN].x = x0; stpC[stpCN].y = -1.60f; stpC[stpCN].z = z0; stpCN++;
        stpC[stpCN].color = c; stpC[stpCN].x = x1; stpC[stpCN].y = 1.60f; stpC[stpCN].z = z1; stpCN++;
        stpC[stpCN].color = c; stpC[stpCN].x = x1; stpC[stpCN].y = -1.60f; stpC[stpCN].z = z1; stpCN++;
    }

    for (i = 0; i + 1 < 44; i++) {
        float t0 = 0.163f * 20.0f * (float)i / 43.0f;
        float t1 = 0.163f * 20.0f * (float)(i + 1) / 43.0f;
        float a0 = t0 / 0.163f * 0.31f, a1 = t1 / 0.163f * 0.31f;
        float y0 = -1.55f + t0 + 0.163f, y1 = -1.55f + t1 + 0.163f;
        unsigned int c = hueCol((float)i / 44.0f * 2.2f, 0xFFu);

        stpR[stpRN].color = c; stpR[stpRN].x = r1 * fcos(a0); stpR[stpRN].y = y0; stpR[stpRN].z = r1 * fsin(a0); stpRN++;
        stpR[stpRN].color = c; stpR[stpRN].x = r1 * fcos(a1); stpR[stpRN].y = y1; stpR[stpRN].z = r1 * fsin(a1); stpRN++;
    }
}

#if 0
static void sSpiralSt(unsigned int frame)
{
    SURF_ON();
    placeMath(0.0f, 0.0f, -7.40f, frame, 1.15f);
    sceGuDrawArray(GU_TRIANGLES, VFMT_COL, stpN, 0, stpV);
    sceGuDrawArray(GU_TRIANGLES, VFMT_COL, stpCN, 0, stpC);
    sceGuDrawArray(GU_LINES, VFMT_COL, stpRN, 0, stpR);
    SURF_OFF();
}
#endif

#define PSD_N 72
static ColorVertex psdV[(PSD_N - 1) * (PSD_N - 1) * 6] __attribute__((aligned(16)));

static void psdP(float u, float v, float *o)
{
    float ch = coshf(u * 0.95f);

    o[0] = 1.55f * fcos(v) / ch;
    o[2] = 1.55f * fsin(v) / ch;
    o[1] = (u * 0.95f - tanhf(u * 0.95f)) * 1.15f - 1.30f;
}

static void initPseudo(void)
{
    int i, j; unsigned int n = 0;

    for (i = 0; i < PSD_N - 1; i++) {
        for (j = 0; j < PSD_N - 1; j++) {
            float u0 = 0.02f + 3.15f * (float)i / (float)(PSD_N - 1);
            float u1 = 0.02f + 3.15f * (float)(i + 1) / (float)(PSD_N - 1);
            float v0 = 6.2831853f * (float)j / (float)(PSD_N - 1);
            float v1 = 6.2831853f * (float)(j + 1) / (float)(PSD_N - 1);
            float p00[3], p10[3], p11[3], p01[3];
            unsigned int c0 = hueCol((float)i / (float)PSD_N * 2.6f, 0xFFu);

            psdP(u0, v0, p00); psdP(u1, v0, p10);
            psdP(u1, v1, p11); psdP(u0, v1, p01);
            QUAD2(psdV, n, p00, p10, p11, p01, c0, c0);
        }
    }
}

#if 0
static void sPseudo(unsigned int frame)
{
    SURF_ON();
    placeMath(0.0f, 0.10f, -7.20f, frame, 1.45f);
    sceGuDrawArray(GU_TRIANGLES, VFMT_COL, (PSD_N - 1) * (PSD_N - 1) * 6, 0, psdV);
    SURF_OFF();
}
#endif

#define SHE_N 96
static ColorVertex *sheV = 0;

static void sheP(float u, float v, float *o)
{
    float e = expf(u / 18.849556f);
    float cw = fcos(v * 0.5f);

    o[0] = 2.0f * (1.0f - e) * fcos(u) * cw * cw * 0.42f;
    o[2] = 2.0f * (-1.0f + e) * fsin(u) * cw * cw * 0.42f;
    o[1] = (1.0f - expf(u / 9.424778f) - fsin(v) + e * fsin(v)) * 0.42f + 1.40f;
}

static void buildSeashell(int i0, int i1)
{

    sheV = g_astBase[2];
    if (!sheV) return;
    int i, j; unsigned int n = (unsigned int)i0 * (unsigned int)(SHE_N - 1) * 6u;

    for (i = i0; i < i1; i++) {
        for (j = 0; j < SHE_N - 1; j++) {
            float u0 = 18.849556f * (float)i / (float)(SHE_N - 1);
            float u1 = 18.849556f * (float)(i + 1) / (float)(SHE_N - 1);
            float v0 = 6.2831853f * (float)j / (float)(SHE_N - 1);
            float v1 = 6.2831853f * (float)(j + 1) / (float)(SHE_N - 1);
            float p00[3], p10[3], p11[3], p01[3];
            unsigned int c0 = hueCol((float)i / (float)SHE_N * 1.2f +
                                     (float)j / (float)SHE_N * 1.6f, 0xFFu);

            sheP(u0, v0, p00); sheP(u1, v0, p10);
            sheP(u1, v1, p11); sheP(u0, v1, p01);
            QUAD2(sheV, n, p00, p10, p11, p01, c0, c0);
        }
    }
}

static int sheEnsure(void)
{
    ColorVertex *p = astPtr(1003);

    if (!p) { astLoading(1003); return 0; }
    sheV = p;
    return 1;
}

static void sSeashell(unsigned int frame)
{
    if (!sheEnsure()) return;

    SURF_ON();
    placeMath(0.0f, -0.05f, -7.20f, frame, 1.50f);
    sceGuDrawArray(GU_TRIANGLES, VFMT_COL, (SHE_N - 1) * (SHE_N - 1) * 6, 0, sheV);
    SURF_OFF();
}

#define TSP_SEG 600
#define TSP_Q   6
static ColorVertex tspV[(TSP_SEG - 1) * TSP_Q * 6] __attribute__((aligned(16)));

static void tspC(float t, float *c)
{
    float rc = 1.55f + 0.55f * fcos(5.0f * t);

    c[0] = rc * fcos(3.0f * t);
    c[1] = rc * fsin(3.0f * t);
    c[2] = 0.55f * fsin(5.0f * t);
}

static void initTorSpir(void)
{
    int i, q; unsigned int n = 0;
    static float cc[TSP_SEG][3];
    static float rr[TSP_SEG][3];
    float px[TSP_SEG * (TSP_Q + 1)], py[TSP_SEG * (TSP_Q + 1)], pz[TSP_SEG * (TSP_Q + 1)];
    float tx, ty, tz, tl, tube = 0.13f;

    for (i = 0; i < TSP_SEG; i++) {
        float t = 6.2831853f * (float)i / (float)(TSP_SEG - 1);
        tspC(t, cc[i]);
    }
    rr[0][0] = 1.0f; rr[0][1] = 0.0f; rr[0][2] = 0.0f;

    for (i = 0; i < TSP_SEG; i++) {
        int a = i, b = (i + 1) % TSP_SEG;

        tx = cc[b][0] - cc[a][0]; ty = cc[b][1] - cc[a][1]; tz = cc[b][2] - cc[a][2];
        tl = sqrtf(tx * tx + ty * ty + tz * tz);
        if (tl < 1.0e-6f) { tx = 0.0f; ty = 1.0f; tz = 0.0f; tl = 1.0f; }
        tx /= tl; ty /= tl; tz /= tl;

        if (i > 0) {
            float d = rr[i - 1][0] * tx + rr[i - 1][1] * ty + rr[i - 1][2] * tz;

            rr[i][0] = rr[i - 1][0] - tx * d;
            rr[i][1] = rr[i - 1][1] - ty * d;
            rr[i][2] = rr[i - 1][2] - tz * d;
            tl = sqrtf(rr[i][0] * rr[i][0] + rr[i][1] * rr[i][1] + rr[i][2] * rr[i][2]);
            if (tl < 1.0e-5f) {
                rr[i][0] = ty; rr[i][1] = -tx; rr[i][2] = 0.0f;
                tl = sqrtf(rr[i][0] * rr[i][0] + rr[i][1] * rr[i][1]);
                if (tl < 1.0e-5f) { rr[i][0] = 1.0f; rr[i][1] = 0.0f; tl = 1.0f; }
            }
            rr[i][0] /= tl; rr[i][1] /= tl; rr[i][2] /= tl;
        }
        {
            float ux = rr[i][1] * tz - rr[i][2] * ty;
            float uy = rr[i][2] * tx - rr[i][0] * tz;
            float uz = rr[i][0] * ty - rr[i][1] * tx;

            for (q = 0; q <= TSP_Q; q++) {
                float ang = 6.2831853f * (float)q / (float)TSP_Q;
                float ca = fcos(ang) * tube, sa = fsin(ang) * tube;
                int k = i * (TSP_Q + 1) + q;

                px[k] = cc[i][0] + rr[i][0] * ca + ux * sa;
                py[k] = cc[i][1] + rr[i][1] * ca + uy * sa;
                pz[k] = cc[i][2] + rr[i][2] * ca + uz * sa;
            }
        }
    }

    for (i = 0; i + 1 < TSP_SEG; i++) {
        float t = (float)i / (float)TSP_SEG;

        for (q = 0; q < TSP_Q; q++) {
            int k00 = i * (TSP_Q + 1) + q, k01 = k00 + 1;
            int k10 = (i + 1) * (TSP_Q + 1) + q, k11 = k10 + 1;
            unsigned int c0 = hueCol(t * 2.2f, 0xFFu);
            unsigned int c1 = hueCol(t * 2.2f + 0.12f, 0xFFu);
            float a3[3], b3[3], c3[3], d3[3];

            a3[0] = px[k00]; a3[1] = py[k00]; a3[2] = pz[k00];
            b3[0] = px[k10]; b3[1] = py[k10]; b3[2] = pz[k10];
            c3[0] = px[k11]; c3[1] = py[k11]; c3[2] = pz[k11];
            d3[0] = px[k01]; d3[1] = py[k01]; d3[2] = pz[k01];
            QUAD2(tspV, n, a3, b3, c3, d3, c0, c1);
        }
    }
}

#if 0
static void sTorSpir(unsigned int frame)
{
    SURF_ON();
    placeMath(0.0f, 0.0f, -7.60f, frame, 1.0f);
    sceGuDrawArray(GU_TRIANGLES, VFMT_COL, (TSP_SEG - 1) * TSP_Q * 6, 0, tspV);
    SURF_OFF();
}
#endif

#define STT_N 80
static ColorVertex sttV[(STT_N - 1) * (STT_N - 1) * 6] __attribute__((aligned(16)));

static float sttSp(float c, float e)
{
    float a = fabsf(c);

    if (a < 1.0e-5f) return 0.0f;
    a = powf(a, e);
    return (c < 0.0f) ? -a : a;
}

static void sttP(float u, float v, float *o)
{
    float sx = sttSp(fcos(v), 0.58f);
    float sy = sttSp(fsin(v), 0.58f);

    o[0] = (1.55f + 0.62f * sx) * fcos(u) * 0.95f;
    o[1] = (1.55f + 0.62f * sx) * fsin(u) * 0.95f;
    o[2] = 0.62f * sy * 0.95f;
}

static void initSuperTor(void)
{
    int i, j; unsigned int n = 0;

    for (i = 0; i < STT_N - 1; i++) {
        for (j = 0; j < STT_N - 1; j++) {
            float u0 = 6.2831853f * (float)i / (float)(STT_N - 1);
            float u1 = 6.2831853f * (float)(i + 1) / (float)(STT_N - 1);
            float v0 = 6.2831853f * (float)j / (float)(STT_N - 1);
            float v1 = 6.2831853f * (float)(j + 1) / (float)(STT_N - 1);
            float p00[3], p10[3], p11[3], p01[3];
            unsigned int c0 = hueCol((float)i / (float)STT_N * 1.4f +
                                     (float)j / (float)STT_N * 1.8f, 0xFFu);

            sttP(u0, v0, p00); sttP(u1, v0, p10);
            sttP(u1, v1, p11); sttP(u0, v1, p01);
            QUAD2(sttV, n, p00, p10, p11, p01, c0, c0);
        }
    }
}

#if 0
static void sSuperTor(unsigned int frame)
{
    SURF_ON();
    placeMath(0.0f, 0.0f, -7.20f, frame, 1.0f);
    sceGuDrawArray(GU_TRIANGLES, VFMT_COL, (STT_N - 1) * (STT_N - 1) * 6, 0, sttV);
    SURF_OFF();
}
#endif

#define MEN_G 9
#define MEN_MAX 216

#define GEOB_menV (sizeof(ColorVertex) * (MEN_MAX * 36))
static ColorVertex *menV;

static float tscP[16][4];
static int tscE[32][2];
static int tscReady = 0;

static void initTesseract(void)
{
    int i, j, n = 0;

    for (i = 0; i < 16; i++) {
        tscP[i][0] = ((i & 1) ? 1.0f : -1.0f) * 0.62f;
        tscP[i][1] = ((i & 2) ? 1.0f : -1.0f) * 0.62f;
        tscP[i][2] = ((i & 4) ? 1.0f : -1.0f) * 0.62f;
        tscP[i][3] = ((i & 8) ? 1.0f : -1.0f) * 0.62f;
    }
    for (i = 0; i < 16; i++) {
        for (j = 0; j < 4; j++) {
            int k = i ^ (1 << j);

            if (k > i) { tscE[n][0] = i; tscE[n][1] = k; n++; }
        }
    }
    tscReady = 1;
}

#define BRN_SEG 300
#define BRN_Q   6

#define GEOB_brnV (sizeof(ColorVertex) * (3 * (BRN_SEG - 1) * BRN_Q * 6))
static ColorVertex *brnV;

#define KLG_N 92
static ColorVertex *klgV = 0;

static void klgP(float u, float v, float *o)
{
    float cu = fcos(u), su = fsin(u);
    float half = 1.0f - 0.5f * fcos(u);
    float x, y;

    if (u < 3.1415927f) {
        x = 6.0f * cu * (1.0f + su) + 4.0f * half * cu * fcos(v);
        y = 16.0f * su + 4.0f * half * su * fcos(v);
    } else {
        x = 6.0f * cu * (1.0f + su) + 4.0f * half * fcos(v + 3.1415927f);
        y = 16.0f * su;
    }

    o[0] = x * 0.115f;
    o[1] = y * 0.115f;
    o[2] = 4.0f * half * fsin(v) * 0.115f;
}

static void buildKleinBagel(int i0, int i1)
{

    klgV = g_astBase[3];
    if (!klgV) return;
    int i, j; unsigned int n = (unsigned int)i0 * (unsigned int)(KLG_N - 1) * 6u;

    for (i = i0; i < i1; i++) {
        for (j = 0; j < KLG_N - 1; j++) {
            float u0 = 6.2831853f * (float)i / (float)(KLG_N - 1);
            float u1 = 6.2831853f * (float)(i + 1) / (float)(KLG_N - 1);
            float v0 = 6.2831853f * (float)j / (float)(KLG_N - 1);
            float v1 = 6.2831853f * (float)(j + 1) / (float)(KLG_N - 1);
            float p00[3], p10[3], p11[3], p01[3];
            unsigned int c0 = hueCol((float)i / (float)KLG_N * 2.6f +
                                     (float)j / (float)KLG_N * 0.5f, 0xFFu);

            klgP(u0, v0, p00); klgP(u1, v0, p10);
            klgP(u1, v1, p11); klgP(u0, v1, p01);
            QUAD2(klgV, n, p00, p10, p11, p01, c0, c0);
        }
    }
}

static int klgEnsure(void)
{
    ColorVertex *p = astPtr(1004);

    if (!p) { astLoading(1004); return 0; }
    klgV = p;
    return 1;
}

static void sKleinBagel(unsigned int frame)
{
    if (!klgEnsure()) return;

    SURF_ON();
    placeMath(0.0f, 0.10f, -7.20f, frame, 1.0f);
    sceGuDrawArray(GU_TRIANGLES, VFMT_COL, (KLG_N - 1) * (KLG_N - 1) * 6, 0, klgV);
    SURF_OFF();
}

#define DHL_SEG 560
#define DHL_Q   6
static ColorVertex *dhlV = 0;

static void buildDoubleHelix(int i0, int i1)
{

    dhlV = g_astBase[4];
    if (!dhlV) return;
    int s, i, q; unsigned int n = 0;

    static float px[2][DHL_SEG * (DHL_Q + 1)], py[2][DHL_SEG * (DHL_Q + 1)];
    static float pz[2][DHL_SEG * (DHL_Q + 1)];
    float tube = 0.20f;

    for (s = 0; s < 2; s++) {
        for (i = 0; i < DHL_SEG; i++) {
            float t = 6.2831853f * 2.4f * (float)i / (float)(DHL_SEG - 1);
            float ang = t + (float)s * 3.1415927f;
            float cx = 1.15f * fcos(ang);
            float cz = 1.15f * fsin(ang);
            float cy = -1.85f + 3.70f * (float)i / (float)(DHL_SEG - 1);
            float rx = fcos(ang), ry = 0.0f, rz = fsin(ang);
            float ux = 0.0f, uy = 1.0f, uz = 0.0f;

            for (q = 0; q <= DHL_Q; q++) {
                float a2 = 6.2831853f * (float)q / (float)DHL_Q;
                float ca = fcos(a2) * tube, sa = fsin(a2) * tube;
                int k = i * (DHL_Q + 1) + q;

                px[s][k] = cx + rx * ca + ux * sa;
                py[s][k] = cy + ry * ca + uy * sa;
                pz[s][k] = cz + rz * ca + uz * sa;
            }
        }
    }

    for (s = i0; s < i1; s++) {
        n = (unsigned int)s * (unsigned int)(DHL_SEG - 1) * (unsigned int)DHL_Q * 6u;
        for (i = 0; i + 1 < DHL_SEG; i++) {
            float t = (float)i / (float)DHL_SEG;

            for (q = 0; q < DHL_Q; q++) {
                int k00 = i * (DHL_Q + 1) + q, k01 = k00 + 1;
                int k10 = (i + 1) * (DHL_Q + 1) + q, k11 = k10 + 1;
                unsigned int c0 = hueCol(t * 2.2f + (float)s * 2.0f, 0xFFu);
                unsigned int c1 = hueCol(t * 2.2f + 0.10f + (float)s * 2.0f, 0xFFu);
                float a3[3], b3[3], c3[3], d3[3];

                a3[0] = px[s][k00]; a3[1] = py[s][k00]; a3[2] = pz[s][k00];
                b3[0] = px[s][k10]; b3[1] = py[s][k10]; b3[2] = pz[s][k10];
                c3[0] = px[s][k11]; c3[1] = py[s][k11]; c3[2] = pz[s][k11];
                d3[0] = px[s][k01]; d3[1] = py[s][k01]; d3[2] = pz[s][k01];
                QUAD2(dhlV, n, a3, b3, c3, d3, c0, c1);
            }
        }
    }
}

static int dhlEnsure(void)
{
    ColorVertex *p = astPtr(1005);

    if (!p) { astLoading(1005); return 0; }
    dhlV = p;
    return 1;
}

static void sDoubleHelix(unsigned int frame)
{
    if (!dhlEnsure()) return;

    SURF_ON();
    placeMath(0.0f, 0.0f, -7.60f, frame, 1.0f);
    sceGuDrawArray(GU_TRIANGLES, VFMT_COL, 2 * (DHL_SEG - 1) * DHL_Q * 6, 0, dhlV);
    SURF_OFF();
}

static void buildIntro(void)
{
    fsBuild();

    initMobius();
    initHyperbol();
    initAizawa();
    initHarmono();
    initFlower3D();
    initPrismStar();
    initIcosa();
    initDodeca();
    initKleinbu();
    initSuperSh();
    initSphHarm();
    initDini();
    initRoman();
    initHypTor();
    initBour();
    initMmp();
    initHopf();
    initGeode();
    initCeltic();
    initTennis();
    initMobius2();
    initWaveCube();
    initSpiralSt();
    initPseudo();
    initTorSpir();
    initSuperTor();
    initTesseract();
    buildIntro2();
    introReady = 1;
}

static void ensureIntro(void)
{
    if (!introReady) buildIntro();
}

#if 0
static void sTorPulse(unsigned int frame)
{
    enum { RV = 14, SV = 22, RU = 10, SU = 18 };
    ColorVertex *v = (ColorVertex *)sceGuGetMemory(
        (unsigned int)((RV * SV + RU * SU) * 2 * sizeof(ColorVertex)));
    float t = (float)frame * 0.06f;
    unsigned int n = 0;
    int i, j;

    if (v == 0) return;
    for (i = 0; i < RV; i++) {
        float vv = 6.2831853f * (float)i / (float)RV;
        float R = 1.32f + 0.24f * fsin(3.0f * vv + t);
        unsigned int c = hueCol((float)i / (float)RV * 1.3f, 0xC0u);

        for (j = 0; j + 1 < SV; j++) {
            float u0 = 6.2831853f * (float)j / (float)(SV - 1);
            float u1 = 6.2831853f * (float)(j + 1) / (float)(SV - 1);
            float r0 = 0.50f + 0.10f * fsin(4.0f * u0 - t * 1.4f);
            float r1 = 0.50f + 0.10f * fsin(4.0f * u1 - t * 1.4f);

            v[n].color = c;
            v[n].x = (R + r0 * fcos(u0)) * fcos(vv);
            v[n].y = r0 * fsin(u0);
            v[n].z = (R + r0 * fcos(u0)) * fsin(vv);
            n++;
            v[n].color = c;
            v[n].x = (R + r1 * fcos(u1)) * fcos(vv);
            v[n].y = r1 * fsin(u1);
            v[n].z = (R + r1 * fcos(u1)) * fsin(vv);
            n++;
        }
    }
    for (i = 0; i < RU; i++) {
        float uu = 6.2831853f * (float)i / (float)RU;
        float r = 0.50f + 0.10f * fsin(4.0f * uu - t * 1.4f);
        unsigned int c = hueCol((float)i / (float)RU * 1.3f + 0.5f, 0xB0u);

        for (j = 0; j + 1 < SU; j++) {
            float v0 = 6.2831853f * (float)j / (float)(SU - 1);
            float v1 = 6.2831853f * (float)(j + 1) / (float)(SU - 1);
            float R0 = 1.32f + 0.24f * fsin(3.0f * v0 + t);
            float R1 = 1.32f + 0.24f * fsin(3.0f * v1 + t);

            v[n].color = c;
            v[n].x = (R0 + r * fcos(uu)) * fcos(v0);
            v[n].y = r * fsin(uu);
            v[n].z = (R0 + r * fcos(uu)) * fsin(v0);
            n++;
            v[n].color = c;
            v[n].x = (R1 + r * fcos(uu)) * fcos(v1);
            v[n].y = r * fsin(uu);
            v[n].z = (R1 + r * fcos(uu)) * fsin(v1);
            n++;
        }
    }
    INR_ON();
    placeModelS(0.0f, 0.0f, -6.30f, 0.42f + 0.12f * fsin(t * 0.5f), t * 0.24f, 1.0f);
    sceGuDrawArray(GU_LINES, VFMT_COL, n, 0, v);
    INR_OFF();
}
#endif

#if 0
static void sSpirMorph(unsigned int frame)
{
    enum { C = 4, P = 120 };
    ColorVertex *v = (ColorVertex *)sceGuGetMemory(
        (unsigned int)(C * (P - 1) * 2 * sizeof(ColorVertex)));
    float t = (float)frame * 0.05f;
    unsigned int n = 0;
    int i, j;

    if (v == 0) return;
    for (i = 0; i < C; i++) {
        float k = 2.4f + 1.4f * fsin(t * 0.35f + (float)i * 0.9f);

        for (j = 0; j + 1 < P; j++) {
            float u0 = 6.2831853f * (float)j / (float)(P - 1);
            float u1 = 6.2831853f * (float)(j + 1) / (float)(P - 1);
            unsigned int c = hueCol((float)i / (float)C * 1.0f + u0 * 0.35f, 0xD0u);
            float r0 = 1.05f + 0.55f * fsin(k * u0 + t * 1.5f + (float)i * 1.1f);
            float r1 = 1.05f + 0.55f * fsin(k * u1 + t * 1.5f + (float)i * 1.1f);

            v[n].color = c;
            v[n].x = r0 * fcos(u0);
            v[n].y = 0.90f * fsin(2.0f * u0 - t * 1.1f + (float)i * 0.5f);
            v[n].z = 0.62f * r0 * fsin(u0);
            n++;
            v[n].color = c;
            v[n].x = r1 * fcos(u1);
            v[n].y = 0.90f * fsin(2.0f * u1 - t * 1.1f + (float)i * 0.5f);
            v[n].z = 0.62f * r1 * fsin(u1);
            n++;
        }
    }
    INR_ON();
    placeModelS(0.0f, 0.0f, -6.00f, 0.62f + 0.12f * fsin(t * 0.6f), t * 0.20f, 1.60f);
    sceGuDrawArray(GU_LINES, VFMT_COL, n, 0, v);
    INR_OFF();
}
#endif

#if 0
static void sLissa4D(unsigned int frame)
{
    enum { C = 4, P = 120 };
    ColorVertex *v = (ColorVertex *)sceGuGetMemory(
        (unsigned int)(C * (P - 1) * 2 * sizeof(ColorVertex)));
    float t = (float)frame * 0.04f;
    unsigned int n = 0;
    int i, j;

    if (v == 0) return;
    for (i = 0; i < C; i++) {
        float a = 3.0f + 1.7f * fsin(t * 0.42f + (float)i * 0.8f);
        float b = 2.0f + 1.3f * fcos(t * 0.31f + (float)i * 1.3f);
        float c = 4.0f + 1.1f * fsin(t * 0.27f + (float)i * 0.5f);

        for (j = 0; j + 1 < P; j++) {
            float u0 = 3.1415927f * (float)j / (float)(P - 1);
            float u1 = 3.1415927f * (float)(j + 1) / (float)(P - 1);
            unsigned int cc = hueCol((float)i / (float)C * 0.9f + u0 * 0.5f, 0xC8u);

            v[n].color = cc;
            v[n].x = 2.05f * fsin(a * u0 + t);
            v[n].y = 2.05f * fsin(b * u0 + (float)i * 0.9f);
            v[n].z = 2.05f * fsin(c * u0 - t * 0.8f);
            n++;
            v[n].color = cc;
            v[n].x = 2.05f * fsin(a * u1 + t);
            v[n].y = 2.05f * fsin(b * u1 + (float)i * 0.9f);
            v[n].z = 2.05f * fsin(c * u1 - t * 0.8f);
            n++;
        }
    }
    INR_ON();
    placeModelS(0.0f, 0.0f, -6.20f, 0.40f + 0.14f * fsin(t * 0.5f), t * 0.16f, 1.0f);
    sceGuDrawArray(GU_LINES, VFMT_COL, n, 0, v);
    INR_OFF();
}
#endif

#define PV_N    76
#define PV_CNT  ((PV_N - 1) * (PV_N - 1) * 6)
static ColorVertex pvB[PV_CNT] __attribute__((aligned(16)));
static int pvCur = -1;

static void pvPt(int which, float u, float v, float *o)
{
    if (which == 0) {
        float uu = 6.2831853f * u;
        float vv = 0.06f + 3.02f * v;
        float sv = fsin(vv), cv = fcos(vv);
        float r  = 1.00f + 0.34f * fsin(5.0f * uu) * sv
                        + 0.15f * fsin(8.0f * vv);

        o[0] = r * sv * fcos(uu);
        o[1] = r * cv;
        o[2] = r * sv * fsin(uu);
    } else if (which == 1) {
        float sx = (u - 0.5f) * 5.20f;
        float sy = (v - 0.5f) * 3.00f;

        o[0] = sx;
        o[1] = sy + 0.42f * fsin(3.7f * sx + 2.1f * sy)
                  + 0.22f * fsin(7.9f * sx - 5.3f * sy)
                  + 0.12f * fsin(13.1f * sx + 9.7f * sy)
                  + 0.06f * fsin(21.3f * sx - 16.9f * sy);
        o[2] = 0.32f * fsin(2.3f * sx) * fcos(1.7f * sy);
    } else if (which == 2) {
        float a   = 6.2831853f * u;
        float rad = (0.12f + 1.72f * v) * (0.56f + 0.44f * fcos(5.0f * a));

        o[0] = rad * fcos(a);
        o[1] = rad * fsin(a);
        o[2] = 0.62f * fsin(7.0f * a) * v * v;
    } else {
        float a  = 6.2831853f * u;
        float ph = (0.10f + 2.90f * v) * 6.2831853f;
        float rr = 0.26f;
        float cx = 1.02f * fcos(ph);
        float cz = 1.02f * fsin(ph);

        o[0] = cx + rr * fcos(a) * fcos(ph);
        o[1] = (v - 0.5f) * 4.60f + rr * fsin(a);
        o[2] = cz + rr * fcos(a) * fsin(ph);
    }
}

static void pvBuild(int which)
{
    int i, j;
    unsigned int n = 0;

    if (fsTab[64] > -0.1f && fsTab[64] < 0.1f) fsBuild();

    for (i = 0; i < PV_N - 1; i++) {
        float u0 = (float)i / (float)(PV_N - 1);
        float u1 = (float)(i + 1) / (float)(PV_N - 1);

        for (j = 0; j < PV_N - 1; j++) {
            float v0 = (float)j / (float)(PV_N - 1);
            float v1 = (float)(j + 1) / (float)(PV_N - 1);
            float p00[3], p10[3], p11[3], p01[3];
            unsigned int c0 = hueColF(u0 * 1.6f + v0 * 2.2f, 0xB0u);
            unsigned int c1 = hueColF(u1 * 1.6f + v1 * 2.2f, 0xB0u);

            pvPt(which, u0, v0, p00);
            pvPt(which, u1, v0, p10);
            pvPt(which, u1, v1, p11);
            pvPt(which, u0, v1, p01);
            QUAD2(pvB, n, p00, p10, p11, p01, c0, c1);
        }
    }
}

static void pvDraw(void)
{
    int left = PV_CNT, off = 0;

    while (left > 0) {
        int k = (left > 60000) ? 60000 : left;

        sceGuDrawArray(GU_TRIANGLES, VFMT_COL, k, 0, pvB + off);
        off += k; left -= k;
    }
}

static const float pvRad[4] = { 1.55f, 2.65f, 1.90f, 2.35f };

static void pvPlace(float tz, unsigned int frame, float sc, float k)
{
    float t  = (float)frame * 0.0166667f;
    float rx = 0.21f + 0.15f * fsin(t * 0.63f) + k * 0.42f;
    float ry = t * 0.45f + k * 0.42f;
    float sw = sc * (1.0f + 0.048f * fsin(t * 1.21f)) * (1.0f + k * 0.06f);

    placeModelS(0.0f, 0.0f, tz, rx, ry, sw);

    pivNoteR(0.0f, 0.0f, tz,
             pvRad[(pvCur < 0) ? 0 : ((pvCur > 3) ? 3 : pvCur)] * sw);
}

#define CMB_SEG     200
#define VFMT_TEXLIT (GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_NORMAL_32BITF | GU_VERTEX_32BITF)

static void comboBand(float tz, unsigned int frame, float sc)
{
    Vertex *v = (Vertex *)sceGuGetMemory(sizeof(Vertex) * 2u * (CMB_SEG + 1u));
    float t = (float)frame * 0.0166667f;
    int i;

    sceGuEnable(GU_TEXTURE_2D);
    sceGuTexMode(GU_PSM_4444, 0, 0, 0);
    sceGuTexFlush();
    sceGuTexImage(0, HALFTONE_SIZE, HALFTONE_SIZE, HALFTONE_SIZE, halftone);
    sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
    sceGuTexFilter(GU_LINEAR, GU_LINEAR);
    sceGuTexWrap(GU_REPEAT, GU_REPEAT);

    setupLightMask(0x0Fu, 0);

    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_FIX, 0, 0xFFFFFFFFu);
    sceGuEnable(GU_BLEND);

    sceGumMatrixMode(GU_MODEL);
    sceGumLoadIdentity();
    sceGumUpdateMatrix();

    for (i = 0; i <= CMB_SEG; i++) {
        float a  = 6.2831853f * (float)i / (float)CMB_SEG;
        float ca = fcos(a), sa = fsin(a);
        float R  = sc * 2.10f + sc * 0.20f * fsin(t * 1.10f + a * 3.0f);
        float hw = sc * 0.26f + sc * 0.10f * fsin(t * 0.90f + a * 5.0f);
        float yc = sc * 0.62f * fsin(t * 0.60f + a * 2.0f);
        float u  = (float)i / (float)CMB_SEG * 6.0f;
        unsigned int c0 = hueColF(a * 0.24f + t * 0.09f,        0x90u);
        unsigned int c1 = hueColF(a * 0.24f + t * 0.09f + 0.10f, 0xE0u);

        v[2 * i].u = u;            v[2 * i].v = 0.0f;
        v[2 * i].color = c0;
        v[2 * i].nx = ca;          v[2 * i].ny = 0.0f;  v[2 * i].nz = sa;
        v[2 * i].x = R * ca;       v[2 * i].y = yc + hw; v[2 * i].z = tz + R * sa;

        v[2 * i + 1].u = u;            v[2 * i + 1].v = 1.0f;
        v[2 * i + 1].color = c1;
        v[2 * i + 1].nx = ca;          v[2 * i + 1].ny = 0.0f;  v[2 * i + 1].nz = sa;
        v[2 * i + 1].x = R * ca;       v[2 * i + 1].y = yc - hw; v[2 * i + 1].z = tz + R * sa;
    }

    sceGuDrawArray(GU_TRIANGLE_STRIP, VFMT_TEXLIT, 2u * (CMB_SEG + 1u), 0, v);

    sceGuDisable(GU_LIGHTING);
    sceGuDisable(GU_TEXTURE_2D);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
}

#define COMBO_FOG_ON()   sceGuFog(7.0f, 26.0f, C4(0x06, 0x08, 0x12, 0xFF)); \
                         sceGuEnable(GU_FOG)
#define COMBO_FOG_OFF()  sceGuDisable(GU_FOG)

#define PV_SCENE(idx, zz, sc)                                \
    do {                                                     \
        if (pvCur != (idx) || pvB[0].color == 0u) {           \
            pvBuild(idx); pvCur = (idx);                      \
        }                                                    \
        SURF_ON();                                           \
        COMBO_FOG_ON();                                      \
        pvPlace((zz),          frame, (sc), 0.0f); pvDraw();  \
        pvPlace((zz) - 0.95f,  frame, (sc), 1.0f); pvDraw();  \
        pvPlace((zz) - 1.90f,  frame, (sc), 2.0f); pvDraw();  \
        comboBand((zz), frame, (sc));                        \
        COMBO_FOG_OFF();                                     \
    } while (0)

static void sMegaTorus(unsigned int frame)  { PV_SCENE(0, -7.00f, 2.05f); SURF_OFF(); }
#if 0
static void sRoseDense(unsigned int frame)  { PV_SCENE(2, -4.40f, 1.05f); SURF_OFF(); }
static void sHelixDense(unsigned int frame) { PV_SCENE(3, -8.20f, 1.00f); SURF_OFF(); }
#endif

#define PV2_N   81
#define PV2_CNT ((PV2_N - 1) * (PV2_N - 1) * 6)

#if 0
static void sKuen(unsigned int frame)    { PV2_SCENE(0, -6.20f, 1.00f); SURF_OFF(); }
static void sShell2(unsigned int frame)  { PV2_SCENE(1, -6.80f, 1.00f); SURF_OFF(); }
#endif
#if 0
static void sSuperE3(unsigned int frame) { PV2_SCENE(2, -4.60f, 1.00f); SURF_OFF(); }
static void sTwistor(unsigned int frame){ PV2_SCENE(3, -4.60f, 1.00f); SURF_OFF(); }
#endif

#define LT_R   2.10f
#define LT_H   0.085f

static ColorVertex ltV[4 * 48] __attribute__((aligned(16)));

static unsigned int s_ltType[4];
static float s_ltX[4], s_ltY[4], s_ltZ[4];
static float centX, centY, centZ;

static void markDirLight(int i, float dx, float dy, float dz)
{
    float l = sqrtf(dx * dx + dy * dy + dz * dz);

    if (l < 1.0e-4f) return;
    s_ltType[i] = 1u;
    s_ltUnit[i][0] = dx / l;
    s_ltUnit[i][1] = dy / l;
    s_ltUnit[i][2] = dz / l;
    s_rigMask &= ~(1u << i);
    s_rigAim   = 0u;
    s_litMask |= (1u << i);

    {
        ScePspFVector3 v;

        v.x = s_ltUnit[i][0]; v.y = s_ltUnit[i][1]; v.z = s_ltUnit[i][2];
        sceGuEnable(GU_LIGHT0 + i);
        sceGuLight(i, GU_DIRECTIONAL, GU_DIFFUSE_AND_SPECULAR, &v);
    }
}

static int ltProj(float wx, float wy, float wz, float *ndx, float *ndy, float *zc)
{
    float relx = wx - eyeX, rely = wy - eyeY, relz = wz - eyeZ;
    float rX, rY, rZ, xc, yc, ty;

    *zc = relx * camF[0] + rely * camF[1] + relz * camF[2];
    if (*zc <= 0.05f) return 0;

    rX = camF[1] * camU[2] - camF[2] * camU[1];
    rY = camF[2] * camU[0] - camF[0] * camU[2];
    rZ = camF[0] * camU[1] - camF[1] * camU[0];
    xc = relx * rX + rely * rY + relz * rZ;
    yc = relx * camU[0] + rely * camU[1] + relz * camU[2];
    ty = 0.7002075f / ((camZoom < 0.05f) ? 0.05f : camZoom);
    *ndx = xc / (*zc * ty * ((float)SCR_W / (float)SCR_H));
    *ndy = yc / (*zc * ty);
    return 1;
}

static float ltTagX[4], ltTagY[4];
static unsigned int ltTagC[4];
static int ltTagOk[4];

int scenesLightTag(int i, float *x, float *y, unsigned int *col)
{
    if (i < 0 || i > 3 || !ltTagOk[i]) return 0;
    *x = ltTagX[i]; *y = ltTagY[i]; *col = ltTagC[i];
    return 1;
}

static int overlayOn = 1;

static int hudRectHit(float x, float y, float pad)
{
    float W = (float)SCR_W, H = (float)SCR_H;

    if (x < 205.0f + pad && y < 76.0f + pad) return 1;

    if (x > W - 205.0f - pad && y < 76.0f + pad) return 1;

    if (x > W - 96.0f - pad && y > H - 100.0f - pad) return 1;
    return 0;
}

void scenesOverlayEnable(int on) { overlayOn = on; }

void scenesOverlay(void)
{
    float cx8[8], cy8[8], cz8[8];
    int i, k, n = 0;

    for (i = 0; i < 4; i++) ltTagOk[i] = 0;
    if (!overlayOn) return;
    if (!camIs3D || s_litMask == 0u) return;

    {
        float mx = 0.0f, my = 0.0f, mz = 0.0f;
        int   cnt = (s_objN > 0) ? s_objN : 0;

        for (k = 0; k < cnt; k++) {
            mx += s_objPiv[k][0]; my += s_objPiv[k][1]; mz += s_objPiv[k][2];
        }
        if (cnt > 0) { mx /= (float)cnt; my /= (float)cnt; mz /= (float)cnt; }
        else         { mx = pivX; my = pivY; mz = pivZ; }

        centX = mx; centY = my; centZ = mz;
    }

    for (i = 0; i < 4; i++) {
        float lx, ly, lz;
        float px, py, pz;
        unsigned int c;
        unsigned int type;
        float dxv, dyv, dzv, dl;
        float ux, uy, uz;

        if (!(s_litMask & (1u << i))) continue;

        c    = lightDiffuse[i];
        type = s_ltType[i];

        if (type >= 2u) {
            lx = s_ltX[i]; ly = s_ltY[i]; lz = s_ltZ[i];
            px = centX;    py = centY;    pz = centZ;
        } else {
            int oi = 0;
            float rad;

            if (s_objN > 0) {
                oi  = i % s_objN;
                rad = s_objRad[oi];
                px  = s_objPiv[oi][0];
                py  = s_objPiv[oi][1];
                pz  = s_objPiv[oi][2];
            } else {
                rad = 1.20f;
                px  = pivX; py = pivY; pz = pivZ;
            }

            {

                float d = rad * 0.55f + 0.15f;

                lx = px + s_ltUnit[i][0] * d;
                ly = py + s_ltUnit[i][1] * d;
                lz = pz + s_ltUnit[i][2] * d;
            }
        }

        dxv = px - lx; dyv = py - ly; dzv = pz - lz;
        dl  = sqrtf(dxv * dxv + dyv * dyv + dzv * dzv);
        if (dl < 0.001f) continue;
        ux = dxv / dl; uy = dyv / dl; uz = dzv / dl;

        {

            float ndx, ndy, zc;

            ltTagOk[i] = 0;
            if (ltProj(lx, ly, lz, &ndx, &ndy, &zc)) {
                float sx = (ndx * 0.5f + 0.5f) * (float)SCR_W;
                float sy = (0.5f - ndy * 0.5f) * (float)SCR_H;

                if (hudRectHit(sx, sy, 10.0f)) continue;

                if (sx > 2.0f && sx < (float)SCR_W - 22.0f &&
                    sy > 16.0f && sy < (float)SCR_H - 40.0f) {
                    ltTagX[i] = sx; ltTagY[i] = sy; ltTagC[i] = c; ltTagOk[i] = 1;
                }
            }
        }

        {
            float ex_, ey_, ez_, pl;
            float fx_, fy_, fz_;

            if (type == 2u) {

                ex_ = camF[1] * camU[2] - camF[2] * camU[1];
                ey_ = camF[2] * camU[0] - camF[0] * camU[2];
                ez_ = camF[0] * camU[1] - camF[1] * camU[0];
                pl  = sqrtf(ex_ * ex_ + ey_ * ey_ + ez_ * ez_);
                if (pl < 0.0001f) continue;
                ex_ /= pl; ey_ /= pl; ez_ /= pl;
                fx_ = camU[0]; fy_ = camU[1]; fz_ = camU[2];
            } else {

                ex_ = uy * camU[2] - uz * camU[1];
                ey_ = uz * camU[0] - ux * camU[2];
                ez_ = ux * camU[1] - uy * camU[0];
                pl  = sqrtf(ex_ * ex_ + ey_ * ey_ + ez_ * ez_);

                if (pl < 0.10f) {
                    ex_ = uy * camF[2] - uz * camF[1];
                    ey_ = uz * camF[0] - ux * camF[2];
                    ez_ = ux * camF[1] - uy * camF[0];
                    pl  = sqrtf(ex_ * ex_ + ey_ * ey_ + ez_ * ez_);
                }
                if (pl < 0.0001f) continue;
                ex_ /= pl; ey_ /= pl; ez_ /= pl;

                fx_ = uy * ez_ - uz * ey_;
                fy_ = uz * ex_ - ux * ez_;
                fz_ = ux * ey_ - uy * ex_;
            }

            if (type == 3u) {

                float bcx = lx + ux * 0.90f;
                float bcy = ly + uy * 0.90f;
                float bcz = lz + uz * 0.90f;
                float R   = 0.42f;

                for (k = 0; k < 8; k++) {
                    float th = 0.7853982f * (float)k;
                    float ca = fcos(th), sa = fsin(th);

                    cx8[k] = bcx + (ex_ * ca + fx_ * sa) * R;
                    cy8[k] = bcy + (ey_ * ca + fy_ * sa) * R;
                    cz8[k] = bcz + (ez_ * ca + fz_ * sa) * R;
                }
                for (k = 0; k < 8; k++) {
                    int a = k, b = (k + 1) & 7;

                    ltV[n].color = c; ltV[n].x = lx;    ltV[n].y = ly;    ltV[n].z = lz;    n++;
                    ltV[n].color = c; ltV[n].x = cx8[k]; ltV[n].y = cy8[k]; ltV[n].z = cz8[k]; n++;
                    ltV[n].color = c; ltV[n].x = cx8[a]; ltV[n].y = cy8[a]; ltV[n].z = cz8[a]; n++;
                    ltV[n].color = c; ltV[n].x = cx8[b]; ltV[n].y = cy8[b]; ltV[n].z = cz8[b]; n++;
                }
            } else {

                float aw = (type == 2u) ? 0.20f : 0.36f;
                float ah = (type == 2u) ? 0.20f : 0.19f;
                float qx[4], qy[4], qz[4];

                qx[0] = lx - ex_ * aw - fx_ * ah; qy[0] = ly - ey_ * aw - fy_ * ah; qz[0] = lz - ez_ * aw - fz_ * ah;
                qx[1] = lx + ex_ * aw - fx_ * ah; qy[1] = ly + ey_ * aw - fy_ * ah; qz[1] = lz + ez_ * aw - fz_ * ah;
                qx[2] = lx + ex_ * aw + fx_ * ah; qy[2] = ly + ey_ * aw + fy_ * ah; qz[2] = lz + ez_ * aw + fz_ * ah;
                qx[3] = lx - ex_ * aw + fx_ * ah; qy[3] = ly - ey_ * aw + fy_ * ah; qz[3] = lz - ez_ * aw + fz_ * ah;

                for (k = 0; k < 4; k++) {
                    int b = (k + 1) & 3;

                    ltV[n].color = c; ltV[n].x = qx[k]; ltV[n].y = qy[k]; ltV[n].z = qz[k]; n++;
                    ltV[n].color = c; ltV[n].x = qx[b]; ltV[n].y = qy[b]; ltV[n].z = qz[b]; n++;
                }
                (void)0;
            }
        }

        if (type == 2u && s_objN > 0) {

            int cnt = (s_objN > 4) ? 4 : s_objN;

            for (k = 0; k < cnt; k++) {
                ltV[n].color = c; ltV[n].x = lx; ltV[n].y = ly; ltV[n].z = lz; n++;
                ltV[n].color = c;
                ltV[n].x = s_objPiv[k][0];
                ltV[n].y = s_objPiv[k][1];
                ltV[n].z = s_objPiv[k][2]; n++;
            }
        } else {
            ltV[n].color = c; ltV[n].x = lx; ltV[n].y = ly; ltV[n].z = lz; n++;
            ltV[n].color = c; ltV[n].x = px; ltV[n].y = py; ltV[n].z = pz; n++;
        }

        if (type != 2u) {
            float ex_ = uy * camU[2] - uz * camU[1];
            float ey_ = uz * camU[0] - ux * camU[2];
            float ez_ = ux * camU[1] - uy * camU[0];
            float pl  = sqrtf(ex_ * ex_ + ey_ * ey_ + ez_ * ez_);

            if (pl < 0.10f) {
                ex_ = uy * 1.0f - uz * 0.0f;
                ey_ = uz * 0.0f - ux * 1.0f;
                ez_ = ux * 0.0f - uy * 0.0f;
                pl  = sqrtf(ex_ * ex_ + ey_ * ey_ + ez_ * ez_);
            }

            if (pl > 0.0001f) {
                float L = dl * 0.11f;
                float hx, hy, hz, bx, by, bz;

                if (L > 0.34f) L = 0.34f;
                ex_ /= pl; ey_ /= pl; ez_ /= pl;

                hx = (lx + px) * 0.5f + ux * L * 0.5f;
                hy = (ly + py) * 0.5f + uy * L * 0.5f;
                hz = (lz + pz) * 0.5f + uz * L * 0.5f;
                bx = hx - ux * L;
                by = hy - uy * L;
                bz = hz - uz * L;

                ltV[n].color = c; ltV[n].x = hx; ltV[n].y = hy; ltV[n].z = hz; n++;
                ltV[n].color = c; ltV[n].x = bx + ex_ * L * 0.5f;
                ltV[n].y = by + ey_ * L * 0.5f; ltV[n].z = bz + ez_ * L * 0.5f; n++;

                ltV[n].color = c; ltV[n].x = hx; ltV[n].y = hy; ltV[n].z = hz; n++;
                ltV[n].color = c; ltV[n].x = bx - ex_ * L * 0.5f;
                ltV[n].y = by - ey_ * L * 0.5f; ltV[n].z = bz - ez_ * L * 0.5f; n++;

                ltV[n].color = c; ltV[n].x = bx + ex_ * L * 0.5f;
                ltV[n].y = by + ey_ * L * 0.5f; ltV[n].z = bz + ez_ * L * 0.5f; n++;
                ltV[n].color = c; ltV[n].x = bx - ex_ * L * 0.5f;
                ltV[n].y = by - ey_ * L * 0.5f; ltV[n].z = bz - ez_ * L * 0.5f; n++;
            }
        }
    }

    if (n == 0) return;

    sceGuDisable(GU_LIGHTING);
    sceGuDisable(GU_TEXTURE_2D);
    sceGuDisable(GU_BLEND);
    sceGuDisable(GU_CULL_FACE);
    sceGuDisable(GU_FOG);
    sceGuDisable(GU_COLOR_TEST);
    sceGuDisable(GU_ALPHA_TEST);
    sceGuEnable(GU_DEPTH_TEST);
    sceGuDepthFunc(GU_GEQUAL);
    sceGuDepthMask(GU_FALSE);

    sceGumMatrixMode(GU_MODEL);
    sceGumLoadIdentity();
    sceGumUpdateMatrix();

    sceKernelDcacheWritebackRange(ltV, (unsigned int)n * sizeof(ColorVertex));
    gfxDrawArrayRaw(GU_LINES, VFMT_COL, (unsigned int)n, 0, ltV);
}

typedef struct { float re, im; } Cplx;

static Cplx cMul(Cplx a, Cplx b)
{
    Cplx r;
    r.re = a.re * b.re - a.im * b.im;
    r.im = a.re * b.im + a.im * b.re;
    return r;
}

static Cplx cDiv(Cplx a, Cplx b)
{
    float d = b.re * b.re + b.im * b.im;
    Cplx r;

    if (d < 1.0e-12f) d = 1.0e-12f;
    r.re = (a.re * b.re + a.im * b.im) / d;
    r.im = (a.im * b.re - a.re * b.im) / d;
    return r;
}

static void sCubeField(unsigned int frame)
{
    float t = (float)frame * 0.0045f;
    int x, y, z;

    enter3D();
    sceGuDisable(GU_TEXTURE_2D);
    setupLightMask(0xFu, 1);
    sceGuEnable(GU_CULL_FACE);

    for (z = 0; z < 4; z++) {
        for (y = 0; y < 4; y++) {
            for (x = 0; x < 4; x++) {
                float px = -2.55f + 1.70f * (float)x;
                float py = -1.95f + 1.30f * (float)y;
                float pz = -6.60f + 1.45f * (float)z;
                float ph = t * (1.10f + 0.35f * (float)(x + y + z));

                placeModelS(px, py, pz, ph * 0.66f, ph, 0.46f);
                sceGuDrawArray(GU_TRIANGLES, VFMT3D, mdl_cube_count, 0, mdl_cube);
            }
        }
    }
}

#define ORB3_SEG 96

#define BOYS_R 16
#define BOYS_C 160
#define BOYS_STRIDE 324

static Vertex boysV[BOYS_R][BOYS_STRIDE] __attribute__((aligned(16)));
static float  boysP[BOYS_R + 1][BOYS_C + 1][3];
static int    boysReady = 0;
static float  boysRad   = 1.0f;

static void boysPoint(float rr, float th, float *ox, float *oy, float *oz)
{
    Cplx w, w2, w3, w4, w6, den, n1, n2, n3, q1, q2;
    float g1, g2, g3, dd;

    w.re = rr * fcos(th); w.im = rr * fsin(th);
    w2 = cMul(w, w);
    w3 = cMul(w2, w);
    w4 = cMul(w2, w2);
    w6 = cMul(w3, w3);

    den.re = w6.re - 1.7320508f * w3.im - 1.0f;
    den.im = w6.im + 1.7320508f * w3.re;

    n1.re = 1.0f - w4.re; n1.im = 0.0f - w4.im;
    n2.re = 1.0f + w4.re; n2.im = 0.0f + w4.im;
    n1 = cMul(w, n1);
    n2 = cMul(w, n2);

    q1 = cDiv(n1, den);
    q2 = cDiv(n2, den);

    g1 = -1.5f * q1.im;
    g2 = -1.5f * q2.re;

    n3.re = 1.0f + w6.re; n3.im = w6.im;
    n3 = cDiv(n3, den);
    g3 = n3.im - 0.5f;

    dd = g1 * g1 + g2 * g2 + g3 * g3;
    if (dd < 1.0e-5f) dd = 1.0e-5f;
    *ox = g1 / dd * 0.62f;
    *oy = g2 / dd * 0.62f;
    *oz = g3 / dd * 0.62f;
}

static void buildBoys(void)
{
    int s, j, k;

    boysRad = 0.05f;
    for (s = 0; s <= BOYS_R; s++) {
        float th = 3.1415927f * (float)s / (float)BOYS_R;

        for (j = 0; j <= BOYS_C; j++) {
            float rr = 0.90f * (float)j / (float)BOYS_C;
            float ax, ay, az, r;

            boysPoint(rr, th, &ax, &ay, &az);
            boysP[s][j][0] = ax; boysP[s][j][1] = ay; boysP[s][j][2] = az;
            r = sqrtf(ax * ax + ay * ay + az * az);
            if (r > boysRad) boysRad = r;
        }
    }

    if (boysRad > 0.001f) {
        float k = 1.55f / boysRad;

        for (s = 0; s <= BOYS_R; s++)
            for (j = 0; j <= BOYS_C; j++) {
                boysP[s][j][0] *= k;
                boysP[s][j][1] *= k;
                boysP[s][j][2] *= k;
            }
        boysRad = 1.55f;
    }

    for (s = 0; s < BOYS_R; s++) {
        for (j = 0; j <= BOYS_C; j++) {
            float d1[3], d2[3], nx, ny, nz, nl;
            int j0 = (j > 0) ? j - 1 : 0;
            int j1 = (j < BOYS_C) ? j + 1 : BOYS_C;
            int s0 = (s > 0) ? s - 1 : 0;
            int s1 = (s < BOYS_R) ? s + 1 : BOYS_R;

            for (k = 0; k < 3; k++) {
                d1[k] = boysP[s][j1][k] - boysP[s][j0][k];
                d2[k] = boysP[s1][j][k] - boysP[s0][j][k];
            }
            nx = d1[1] * d2[2] - d1[2] * d2[1];
            ny = d1[2] * d2[0] - d1[0] * d2[2];
            nz = d1[0] * d2[1] - d1[1] * d2[0];
            nl = sqrtf(nx * nx + ny * ny + nz * nz);
            if (nl < 1.0e-5f) {
                nx = boysP[s][j][0]; ny = boysP[s][j][1]; nz = boysP[s][j][2];
                nl = sqrtf(nx * nx + ny * ny + nz * nz);
                if (nl < 1.0e-5f) { nx = 0.0f; ny = 0.0f; nz = 1.0f; nl = 1.0f; }
            }
            nx /= nl; ny /= nl; nz /= nl;

            for (k = 0; k < 2; k++) {
                int sr = (k == 0) ? s : (s + 1);
                Vertex *vp = &boysV[s][j * 2 + k];

                vp->u = (float)j / (float)BOYS_C;
                vp->v = (float)sr / (float)BOYS_R;
                vp->color = hueCol((float)j / (float)BOYS_C * 0.55f +
                                   (float)s / (float)BOYS_R * 0.45f, 0xFFu);
                vp->nx = nx; vp->ny = ny; vp->nz = nz;
                vp->x = boysP[sr][j][0];
                vp->y = boysP[sr][j][1];
                vp->z = boysP[sr][j][2];
            }
        }
    }
    boysReady = 1;
}

#if 0
static void sBoys(unsigned int frame)
{
    float t = (float)frame * 0.006f;
    int s;

    if (!boysReady) buildBoys();

    enter3D();
    sceGuDisable(GU_TEXTURE_2D);
    sceGuDisable(GU_CULL_FACE);
    setupLightMask(0x3u, 1);

    placeModelS(0.0f, 0.0f, -6.60f, t * 0.55f, t, 1.00f);
    pivNoteR(0.0f, 0.0f, -6.60f, boysRad);
    for (s = 0; s < BOYS_R; s++) {
        sceGuDrawArray(GU_TRIANGLE_STRIP, VFMT3D, 2 * (BOYS_C + 1), 0, boysV[s]);
    }
    sceGuEnable(GU_CULL_FACE);
}
#endif

#define KLN_R 24
#define KLN_C 160
#define KLN_STRIDE 324

static Vertex klnV[KLN_R][KLN_STRIDE] __attribute__((aligned(16)));
static float  klnP[KLN_R + 1][KLN_C + 1][3];
static int    klnReady = 0;
static float  klnRad    = 1.0f;

static void klnPoint(float u, float v, float *ox, float *oy, float *oz)
{
    float cu = fcos(u), su = fsin(u);
    float rr = 2.0f + fcos(u * 0.5f) * fsin(v) - fsin(u * 0.5f) * fsin(2.0f * v);

    *ox = rr * cu * 0.70f;
    *oy = rr * su * 0.70f;
    *oz = (fsin(u * 0.5f) * fsin(v) + fcos(u * 0.5f) * fsin(2.0f * v)) * 0.70f;
}

static void buildKln(void)
{
    int s, j, k;

    klnRad = 0.05f;
    for (s = 0; s <= KLN_R; s++) {
        float u = 6.2831853f * (float)s / (float)KLN_R;

        for (j = 0; j <= KLN_C; j++) {
            float v = 6.2831853f * (float)j / (float)KLN_C;
            float ax, ay, az, r;

            klnPoint(u, v, &ax, &ay, &az);
            klnP[s][j][0] = ax; klnP[s][j][1] = ay; klnP[s][j][2] = az;
            r = sqrtf(ax * ax + ay * ay + az * az);
            if (r > klnRad) klnRad = r;
        }
    }

    for (s = 0; s < KLN_R; s++) {
        for (j = 0; j <= KLN_C; j++) {
            float d1[3], d2[3], nx, ny, nz, nl;
            int j0 = (j > 0) ? j - 1 : KLN_C - 1;
            int j1 = (j < KLN_C) ? j + 1 : 1;
            int s0 = (s > 0) ? s - 1 : KLN_R - 1;
            int s1 = (s < KLN_R) ? s + 1 : 1;

            for (k = 0; k < 3; k++) {
                d1[k] = klnP[s][j1][k] - klnP[s][j0][k];
                d2[k] = klnP[s1][j][k] - klnP[s0][j][k];
            }
            nx = d1[1] * d2[2] - d1[2] * d2[1];
            ny = d1[2] * d2[0] - d1[0] * d2[2];
            nz = d1[0] * d2[1] - d1[1] * d2[0];
            nl = sqrtf(nx * nx + ny * ny + nz * nz);
            if (nl < 1.0e-5f) { nx = 0.0f; ny = 0.0f; nz = 1.0f; nl = 1.0f; }
            nx /= nl; ny /= nl; nz /= nl;

            for (k = 0; k < 2; k++) {
                int sr = (k == 0) ? s : (s + 1);
                Vertex *vp = &klnV[s][j * 2 + k];

                vp->u = (float)j / (float)KLN_C;
                vp->v = (float)sr / (float)KLN_R;
                vp->color = hueCol((float)s / (float)KLN_R * 0.60f +
                                   (float)j / (float)KLN_C * 0.40f, 0xFFu);
                vp->nx = nx; vp->ny = ny; vp->nz = nz;
                vp->x = klnP[sr][j][0];
                vp->y = klnP[sr][j][1];
                vp->z = klnP[sr][j][2];
            }
        }
    }
    klnReady = 1;
}

#if 0
static void sKlein8(unsigned int frame)
{
    float t = (float)frame * 0.006f;
    int s;

    if (!klnReady) buildKln();

    enter3D();
    sceGuDisable(GU_TEXTURE_2D);
    setupLightMask(0x3u, 1);

    placeModelS(0.0f, 0.0f, -6.80f, t * 0.50f, t * 0.90f, 1.00f);
    pivNoteR(0.0f, 0.0f, -6.80f, klnRad);
    for (s = 0; s < KLN_R; s++) {
        sceGuDrawArray(GU_TRIANGLE_STRIP, VFMT3D, 2 * (KLN_C + 1), 0, klnV[s]);
    }
}
#endif

#define WS_R 22
#define WS_C 104
#define WS_STRIDE 210
#define WS_Z (-7.60f)

#define GEOB_wsV (sizeof(Vertex) * (WS_R * WS_STRIDE))
static Vertex (*wsV)[WS_STRIDE];
static float  wsP[WS_R + 1][WS_C + 1][3];
static float  wsRad = 0.05f;
static int    wsReady = 0;

static float wsH(float x, float y)
{
    return 0.34f * fsin(x * 1.90f + y * 0.60f)
         + 0.22f * fsin(y * 2.60f - x * 0.40f)
         + 0.13f * fcos(x * 3.10f + y * 1.30f);
}

static void buildWaves(void)
{
    if (!wsV) { wsV = gfxGeoClaim(GEOB_wsV); if (!wsV) return; }
    int s, j, k;

    wsRad = 0.05f;
    for (s = 0; s <= WS_R; s++) {
        float yy = -1.50f + 3.10f * (float)s / (float)WS_R;

        for (j = 0; j <= WS_C; j++) {
            float xx = -2.10f + 4.20f * (float)j / (float)WS_C;
            float zz = wsH(xx, yy);
            float r;

            wsP[s][j][0] = xx; wsP[s][j][1] = yy; wsP[s][j][2] = zz;
            r = sqrtf(xx * xx + yy * yy + zz * zz);
            if (r > wsRad) wsRad = r;
        }
    }

    for (s = 0; s < WS_R; s++) {
        for (j = 0; j <= WS_C; j++) {
            float d1[3], d2[3], nx, ny, nz, nl;
            int j0 = (j > 0) ? j - 1 : 0;
            int j1 = (j < WS_C) ? j + 1 : WS_C;
            int s0 = (s > 0) ? s - 1 : 0;
            int s1 = (s < WS_R) ? s + 1 : WS_R;

            for (k = 0; k < 3; k++) {
                d1[k] = wsP[s][j1][k] - wsP[s][j0][k];
                d2[k] = wsP[s1][j][k] - wsP[s0][j][k];
            }
            nx = d1[1] * d2[2] - d1[2] * d2[1];
            ny = d1[2] * d2[0] - d1[0] * d2[2];
            nz = d1[0] * d2[1] - d1[1] * d2[0];
            nl = sqrtf(nx * nx + ny * ny + nz * nz);
            if (nl < 1.0e-5f) { nx = 0.0f; ny = 0.0f; nz = 1.0f; nl = 1.0f; }
            nx /= nl; ny /= nl; nz /= nl;
            if (nz < 0.0f) { nx = -nx; ny = -ny; nz = -nz; }

            for (k = 0; k < 2; k++) {
                int sr = (k == 0) ? s : (s + 1);
                Vertex *vp = &wsV[s][j * 2 + k];

                vp->u = (float)j / (float)WS_C;
                vp->v = (float)sr / (float)WS_R;
                vp->color = hueCol(0.52f + 0.30f * (wsP[sr][j][1] + 1.50f) / 3.10f +
                                   wsP[sr][j][2] * 0.20f, 0xFFu);
                vp->nx = nx; vp->ny = ny; vp->nz = nz;
                vp->x = wsP[sr][j][0];
                vp->y = wsP[sr][j][1];
                vp->z = wsP[sr][j][2];
            }
        }
    }
    wsReady = 1;
}

#define HC_R 18
#define HC_C 96
#define HC_STRIDE 194
#define HC_Z (-6.60f)

static Vertex hcV[HC_R][HC_STRIDE] __attribute__((aligned(16)));
static float  hcP[HC_R + 1][HC_C + 1][3];
static float  hcRad = 0.05f;
static int    hcReady = 0;

static void hcPoint(float rr, float aa, float *ox, float *oy, float *oz)
{
    *ox = rr * fcos(aa);
    *oy = 0.46f * (aa - 3.1415927f);
    *oz = rr * fsin(aa);
}

static void buildHc(void)
{
    const float turns = 6.2831853f;
    int s, j, k;

    hcRad = 0.05f;
    for (s = 0; s <= HC_R; s++) {
        float rr = 0.18f + 1.55f * (float)s / (float)HC_R;

        for (j = 0; j <= HC_C; j++) {
            float aa = turns * (float)j / (float)HC_C;
            float ax, ay, az, r;

            hcPoint(rr, aa, &ax, &ay, &az);
            hcP[s][j][0] = ax; hcP[s][j][1] = ay; hcP[s][j][2] = az;
            r = sqrtf(ax * ax + ay * ay + az * az);
            if (r > hcRad) hcRad = r;
        }
    }

    for (s = 0; s < HC_R; s++) {
        for (j = 0; j <= HC_C; j++) {
            float d1[3], d2[3], nx, ny, nz, nl;
            int j0 = (j > 0) ? j - 1 : 0;
            int j1 = (j < HC_C) ? j + 1 : HC_C;
            int s0 = (s > 0) ? s - 1 : 0;
            int s1 = (s < HC_R) ? s + 1 : HC_R;

            for (k = 0; k < 3; k++) {
                d1[k] = hcP[s][j1][k] - hcP[s][j0][k];
                d2[k] = hcP[s1][j][k] - hcP[s0][j][k];
            }
            nx = d1[1] * d2[2] - d1[2] * d2[1];
            ny = d1[2] * d2[0] - d1[0] * d2[2];
            nz = d1[0] * d2[1] - d1[1] * d2[0];
            nl = sqrtf(nx * nx + ny * ny + nz * nz);
            if (nl < 1.0e-5f) { nx = 0.0f; ny = 1.0f; nz = 0.0f; nl = 1.0f; }
            nx /= nl; ny /= nl; nz /= nl;

            if (nx * hcP[s][j][0] + nz * hcP[s][j][2] < 0.0f) {
                nx = -nx; ny = -ny; nz = -nz;
            }

            for (k = 0; k < 2; k++) {
                int sr = (k == 0) ? s : (s + 1);
                Vertex *vp = &hcV[s][j * 2 + k];

                vp->u = (float)j / (float)HC_C;
                vp->v = (float)sr / (float)HC_R;
                vp->color = hueCol((float)sr / (float)HC_R * 0.35f +
                                   (float)j / (float)HC_C * 0.65f, 0xFFu);
                vp->nx = nx; vp->ny = ny; vp->nz = nz;
                vp->x = hcP[sr][j][0];
                vp->y = hcP[sr][j][1];
                vp->z = hcP[sr][j][2];
            }
        }
    }
    hcReady = 1;
}

#if 0
static void sHelcoid(unsigned int frame)
{
    float t = (float)frame * 0.006f;
    int s;

    if (!hcReady) buildHc();

    enter3D();
    sceGuDisable(GU_TEXTURE_2D);
    sceGuDisable(GU_CULL_FACE);
    setupLightMask(0x3u, 1);

    placeModelS(0.0f, 0.0f, HC_Z, 1.00f, t * 0.42f, 0.92f);
    pivNoteR(0.0f, 0.0f, HC_Z, hcRad * 0.92f);
    for (s = 0; s < HC_R; s++) {
        sceGuDrawArray(GU_TRIANGLE_STRIP, VFMT3D, 2 * (HC_C + 1), 0, hcV[s]);
    }
    sceGuEnable(GU_CULL_FACE);
}
#endif

#define CAT_R 40
#define CAT_C 40
#define CAT_STRIDE 82
#define CAT_Z (-7.00f)

static Vertex catV[CAT_R][CAT_STRIDE] __attribute__((aligned(16)));
static float  catP[CAT_R + 1][CAT_C + 1][3];
static float  catRad = 0.05f;
static int    catReady = 0;

static void catPoint(float uu, float vv, float *ox, float *oy, float *oz)
{
    float u2 = uu * uu, v2 = vv * vv;

    *ox = uu - u2 * uu * 0.3333333f + uu * v2;
    *oy = vv - v2 * vv * 0.3333333f + vv * u2;
    *oz = u2 - v2;
}

static void buildCat(void)
{
    const float lim = 0.92f;
    int s, j, k;

    catRad = 0.05f;
    for (s = 0; s <= CAT_R; s++) {
        float vv = -lim + 2.0f * lim * (float)s / (float)CAT_R;

        for (j = 0; j <= CAT_C; j++) {
            float uu = -lim + 2.0f * lim * (float)j / (float)CAT_C;
            float ax, ay, az, r;

            catPoint(uu, vv, &ax, &ay, &az);
            catP[s][j][0] = ax; catP[s][j][1] = ay; catP[s][j][2] = az;
            r = sqrtf(ax * ax + ay * ay + az * az);
            if (r > catRad) catRad = r;
        }
    }

    for (s = 0; s < CAT_R; s++) {
        for (j = 0; j <= CAT_C; j++) {
            float d1[3], d2[3], nx, ny, nz, nl;
            int j0 = (j > 0) ? j - 1 : 0;
            int j1 = (j < CAT_C) ? j + 1 : CAT_C;
            int s0 = (s > 0) ? s - 1 : 0;
            int s1 = (s < CAT_R) ? s + 1 : CAT_R;

            for (k = 0; k < 3; k++) {
                d1[k] = catP[s][j1][k] - catP[s][j0][k];
                d2[k] = catP[s1][j][k] - catP[s0][j][k];
            }
            nx = d1[1] * d2[2] - d1[2] * d2[1];
            ny = d1[2] * d2[0] - d1[0] * d2[2];
            nz = d1[0] * d2[1] - d1[1] * d2[0];
            nl = sqrtf(nx * nx + ny * ny + nz * nz);
            if (nl < 1.0e-5f) { nx = 0.0f; ny = 0.0f; nz = 1.0f; nl = 1.0f; }
            nx /= nl; ny /= nl; nz /= nl;

            if (nx * catP[s][j][0] + ny * catP[s][j][1] + nz * catP[s][j][2] < 0.0f) {
                nx = -nx; ny = -ny; nz = -nz;
            }

            for (k = 0; k < 2; k++) {
                int sr = (k == 0) ? s : (s + 1);
                Vertex *vp = &catV[s][j * 2 + k];

                vp->u = (float)j / (float)CAT_C;
                vp->v = (float)sr / (float)CAT_R;
                vp->color = hueCol((float)sr / (float)CAT_R * 0.60f +
                                   (float)j / (float)CAT_C * 0.40f, 0xFFu);
                vp->nx = nx; vp->ny = ny; vp->nz = nz;
                vp->x = catP[sr][j][0];
                vp->y = catP[sr][j][1];
                vp->z = catP[sr][j][2];
            }
        }
    }
    catReady = 1;
}

#if 0
static void sCatalan(unsigned int frame)
{
    float t = (float)frame * 0.006f;
    int s;

    if (!catReady) buildCat();

    enter3D();
    sceGuDisable(GU_TEXTURE_2D);
    sceGuDisable(GU_CULL_FACE);
    setupLightMask(0x3u, 1);

    placeModelS(0.0f, 0.0f, CAT_Z, 0.22f, t * 0.55f, 0.74f);
    pivNoteR(0.0f, 0.0f, CAT_Z, catRad * 0.74f);
    for (s = 0; s < CAT_R; s++) {
        sceGuDrawArray(GU_TRIANGLE_STRIP, VFMT3D, 2 * (CAT_C + 1), 0, catV[s]);
    }
    sceGuEnable(GU_CULL_FACE);
}
#endif

#define C24_Z (-7.40f)
static float c24V[24][4];
static int   c24Init = 0;

static void c24Build(void)
{
    static const int PA[6][2] = {
        { 0, 1 }, { 0, 2 }, { 0, 3 }, { 1, 2 }, { 1, 3 }, { 2, 3 }
    };
    int p, s0, s1, n = 0;

    for (p = 0; p < 6; p++) {
        for (s0 = 0; s0 < 2; s0++) {
            for (s1 = 0; s1 < 2; s1++) {
                c24V[n][0] = c24V[n][1] = c24V[n][2] = c24V[n][3] = 0.0f;
                c24V[n][PA[p][0]] = (s0 == 0) ? -1.0f : 1.0f;
                c24V[n][PA[p][1]] = (s1 == 0) ? -1.0f : 1.0f;
                n++;
            }
        }
    }
    c24Init = 1;
}

#define K38_S      160
#define K38_A      12
#define K38_STRIDE 26
#define K38_Z      (-7.40f)

#define GEOB_k38V (sizeof(Vertex) * (K38_S * K38_STRIDE))
static Vertex (*k38V)[K38_STRIDE];
static float  k38C[K38_S][3];
static float  k38N[K38_S][3];
static float  k38B[K38_S][3];
static float  k38Rad = 0.05f;
static int    k38Ready = 0;

static void k38Pt(float uu, float *o)
{
    float a = 2.0f * uu, b = 5.0f * uu;
    float rr = 2.30f + 0.80f * fcos(b);

    o[0] = rr * fcos(a);
    o[1] = 0.80f * fsin(b);
    o[2] = rr * fsin(a);
}

static void buildK38(void)
{
    if (!k38V) { k38V = gfxGeoClaim(GEOB_k38V); if (!k38V) return; }
    const float tube = 0.16f;
    int s, j, k;

    for (s = 0; s < K38_S; s++) {
        float u0 = 6.2831853f * (float)s / (float)K38_S;
        float p0[3], p1[3], t[3], nn[3], bb[3], l;

        k38Pt(u0, p0);
        k38Pt(u0 + 0.0045f, p1);

        t[0] = p1[0] - p0[0]; t[1] = p1[1] - p0[1]; t[2] = p1[2] - p0[2];
        l = sqrtf(t[0] * t[0] + t[1] * t[1] + t[2] * t[2]);
        if (l < 1.0e-6f) l = 1.0f;
        t[0] /= l; t[1] /= l; t[2] /= l;

        nn[0] = -t[2]; nn[1] = 0.0f; nn[2] = t[0];
        l = sqrtf(nn[0] * nn[0] + nn[2] * nn[2]);
        if (l < 1.0e-4f) { nn[0] = 1.0f; nn[1] = 0.0f; nn[2] = 0.0f; l = 1.0f; }
        nn[0] /= l; nn[2] /= l;

        bb[0] = t[1] * nn[2] - t[2] * nn[1];
        bb[1] = t[2] * nn[0] - t[0] * nn[2];
        bb[2] = t[0] * nn[1] - t[1] * nn[0];

        k38C[s][0] = p0[0]; k38C[s][1] = p0[1]; k38C[s][2] = p0[2];
        k38N[s][0] = nn[0]; k38N[s][1] = nn[1]; k38N[s][2] = nn[2];
        k38B[s][0] = bb[0]; k38B[s][1] = bb[1]; k38B[s][2] = bb[2];
    }

    k38Rad = 0.05f;
    for (s = 0; s < K38_S; s++) {
        int sr = (s + 1 < K38_S) ? (s + 1) : 0;

        for (j = 0; j <= K38_A; j++) {
            float vv = 6.2831853f * (float)j / (float)K38_A;
            float cv = fcos(vv), sv = fsin(vv);
            int si;

            for (k = 0; k < 2; k++) {
                si = (k == 0) ? s : sr;

                {
                    Vertex *vp = &k38V[s][j * 2 + k];
                    float nx = cv * k38N[si][0] + sv * k38B[si][0];
                    float ny = cv * k38N[si][1] + sv * k38B[si][1];
                    float nz = cv * k38N[si][2] + sv * k38B[si][2];
                    float px = k38C[si][0] + tube * nx;
                    float py = k38C[si][1] + tube * ny;
                    float pz = k38C[si][2] + tube * nz;
                    float r  = sqrtf(px * px + py * py + pz * pz);

                    if (r > k38Rad) k38Rad = r;

                    vp->u = (float)j / (float)K38_A;
                    vp->v = (float)si / (float)K38_S;
                    vp->color = hueCol((float)si / (float)K38_S * 0.74f +
                                       (float)j / (float)K38_A * 0.26f, 0xFFu);
                    vp->nx = nx; vp->ny = ny; vp->nz = nz;
                    vp->x = px; vp->y = py; vp->z = pz;
                }
            }
        }
    }
    k38Ready = 1;
}

void scenesPrewarm(void)
{
    fsCheck();
    ensureHeavy();
    ensureIntro();
    buildBoys();
    buildKln();
    buildHc();
    buildCat();
    buildWaves();
    buildK38();
    c24Build();
    sceKernelDcacheWritebackAll();
}

#define GEOB_toonV (sizeof(Vertex) * (2304))
static Vertex *toonV;
static int toonReady = 0;

#define BEAM_TEX 64
static unsigned short beamTex[BEAM_TEX * BEAM_TEX];
static int beamReady = 0;

static void beamBuild(void)
{
    int x, y;

    for (y = 0; y < BEAM_TEX; y++) {
        for (x = 0; x < BEAM_TEX; x++) {
            float dx = (float)x - 31.5f;
            float dy = (float)y - 31.5f;
            float r  = sqrtf(dx * dx + dy * dy) / 31.5f;
            int a;

            if (r > 1.0f) r = 1.0f;
            r = 1.0f - r;
            a = (int)(r * r * 15.0f + 0.6f);
            if (a > 15) a = 15;
            beamTex[y * BEAM_TEX + x] = (unsigned short)((a << 12) | 0x0EEEu);
        }
    }
    beamReady = 1;
}

static void beamQuad(TexVertex *bv, float bx, float bz, float tx, float tz,
                     float c, float s, float wb, float wt)
{
    unsigned int col = 0xFFFFFFFFu;

    bv[0].u = 0.0f; bv[0].v = 1.0f; bv[0].color = col;
    bv[0].x = bx - c * wb; bv[0].y = -1.40f; bv[0].z = bz - s * wb;
    bv[1].u = 1.0f; bv[1].v = 1.0f; bv[1].color = col;
    bv[1].x = bx + c * wb; bv[1].y = -1.40f; bv[1].z = bz + s * wb;
    bv[2].u = 1.0f; bv[2].v = 0.0f; bv[2].color = col;
    bv[2].x = tx + c * wt; bv[2].y = 2.60f; bv[2].z = tz + s * wt;
    bv[3] = bv[0];
    bv[4] = bv[2];
    bv[5].u = 0.0f; bv[5].v = 0.0f; bv[5].color = col;
    bv[5].x = tx - c * wt; bv[5].y = 2.60f; bv[5].z = tz - s * wt;
}

static void sBeamFan(unsigned int frame)
{
    float a = (float)frame * 0.008f;
    TexVertex bv[6];
    int i;

    enter3D();
    if (!beamReady) beamBuild();
    sceGuDisable(GU_LIGHTING);
    sceGuDisable(GU_CULL_FACE);
    sceGuEnable(GU_TEXTURE_2D);
    sceGuEnable(GU_BLEND);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_FIX, 0, 0xFFFFFFFF);
    sceGuDepthMask(GU_FALSE);
    sceGuTexMode(GU_PSM_4444, 0, 0, 0);
    sceGuTexFlush();
    sceGuTexImage(0, BEAM_TEX, BEAM_TEX, BEAM_TEX, beamTex);
    sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
    sceGuTexFilter(GU_LINEAR, GU_LINEAR);
    sceGuTexWrap(GU_CLAMP, GU_CLAMP);

    for (i = 0; i < 9; i++) {
        float ang = a + (float)i * 0.698f;
        float c   = fcos(ang), s = fsin(ang);
        float rad = 0.55f;
        float bx  = c * rad, bz = -5.20f + s * rad;
        float tx  = c * 1.90f, tz = -5.20f + s * 1.90f;
        float w   = 0.40f + 0.10f * fsin((float)frame * 0.05f + (float)i);

        beamQuad(bv, bx, bz, tx, tz, c, s, 0.09f, w);
        {
            unsigned int tint = (i & 1) ? C4(0xFF, 0xD8, 0xA0, 0xFF) : C4(0x98, 0xC8, 0xFF, 0xFF);
            int q;

            for (q = 0; q < 6; q++) bv[q].color = tint;
        }
        sceGuDrawArray(GU_TRIANGLES, VFMT_TEX, 6, 0, bv);
        sceGuDrawArray(GU_TRIANGLES, VFMT_TEX, 6, 0, bv);
    }

    {
        float c = fcos(a), s = fsin(a);
        unsigned int c1 = 0x70FFFFFFu, c0 = 0x20FFFFFFu;

        bv[0].u = 0; bv[0].v = 0; bv[0].color = c1;
        bv[0].x = c * 0.55f - 1.1f; bv[0].y = -1.39f; bv[0].z = -5.20f + s * 0.55f;
        bv[1].u = 1; bv[1].v = 0; bv[1].color = c1;
        bv[1].x = c * 0.55f + 1.1f; bv[1].y = -1.39f; bv[1].z = -5.20f + s * 0.55f;
        bv[2].u = 1; bv[2].v = 1; bv[2].color = c0;
        bv[2].x = c * 0.55f + 1.1f; bv[2].y = -1.39f; bv[2].z = -5.20f + s * 0.55f + 2.2f;
        bv[3] = bv[0];
        bv[4] = bv[2];
        bv[5].u = 0; bv[5].v = 1; bv[5].color = c0;
        bv[5].x = c * 0.55f - 1.1f; bv[5].y = -1.39f; bv[5].z = -5.20f + s * 0.55f + 2.2f;
        sceGuDrawArray(GU_TRIANGLES, VFMT_TEX, 6, 0, bv);
    }

    sceGuDisable(GU_TEXTURE_2D);
    sceGuDisable(GU_BLEND);
    sceGuDepthMask(GU_TRUE);
    sceGuEnable(GU_CULL_FACE);

    pivNoteR(0.0f, 0.55f, -5.10f, 2.90f);
}

#define LEAF_TEX 32
#define LEAF_N   300

#define GEOB_leafV (sizeof(TexVertex) * (12 * LEAF_N))
static TexVertex *leafV;
static int leafReady = 0;

static ColorVertex terPatch[4][16] __attribute__((aligned(16)));
static int terReady = 0;

static float terH(float x, float z)
{
    return 0.95f * fsin(0.90f * x + 0.30f * z)
         + 0.45f * fsin(1.90f * z - 0.55f * x)
         + 0.22f * fcos(2.60f * x + 2.10f * z);
}

static void terBuild(void)
{
    int p, i, j;

    for (p = 0; p < 4; p++) {
        float px = (float)(p & 1) * 3.60f - 1.80f;
        float pz = (float)(p >> 1) * 3.60f - 5.40f;

        for (i = 0; i < 4; i++) {
            for (j = 0; j < 4; j++) {
                float x = px - 1.80f + (float)j * 1.20f;
                float z = pz - 1.80f + (float)i * 1.20f;
                float y = terH(x, z);
                int n = i * 4 + j;

                terPatch[p][n].x = x;
                terPatch[p][n].y = y;
                terPatch[p][n].z = z;
                {
                    unsigned int cc;

                    if (y < -0.35f)      cc = C4(0x12, 0x2A, 0x34, 0xFF);
                    else if (y < 0.05f)  cc = C4(0x22, 0x4A, 0x40, 0xFF);
                    else if (y < 0.55f)  cc = C4(0x4A, 0x76, 0x46, 0xFF);
                    else if (y < 0.95f)  cc = C4(0x8A, 0x8A, 0x58, 0xFF);
                    else                 cc = C4(0xC8, 0xB4, 0x84, 0xFF);
                    terPatch[p][n].color = cc;
                }
            }
        }
    }
    terReady = 1;
}

static void sPatchTer(unsigned int frame)
{
    int p;

    enter3D();
    if (!terReady) terBuild();
    sceGuDisable(GU_TEXTURE_2D);
    sceGuDisable(GU_LIGHTING);
    sceGuDisable(GU_CULL_FACE);
    sceGuPatchPrim(GU_TRIANGLE_STRIP);
    sceGuDisable(GU_PATCH_FACE);

    {
        int div = 8 + (int)((frame / 10) % 5);
        sceGuPatchDivide((unsigned int)div, (unsigned int)div);
    }
    for (p = 0; p < 4; p++) {
        sceGumMatrixMode(GU_MODEL);
        sceGumLoadIdentity();
        sceGumUpdateMatrix();
        sceGumDrawBezier(GU_COLOR_8888 | GU_VERTEX_32BITF, 4, 4,
                         bezier_indices, terPatch[p]);
    }

    sceGuDisable(GU_DEPTH_TEST);
    sceGuPatchPrim(GU_LINE_STRIP);
    sceGuPatchDivide(8, 8);
    for (p = 0; p < 4; p++) {
        sceGumMatrixMode(GU_MODEL);
        sceGumLoadIdentity();
        sceGumUpdateMatrix();
        sceGumDrawBezier(GU_COLOR_8888 | GU_VERTEX_32BITF, 4, 4,
                         bezier_indices, terPatch[p]);
    }
    sceGuEnable(GU_DEPTH_TEST);
    sceGuPatchPrim(GU_TRIANGLE_STRIP);
    sceGuEnable(GU_CULL_FACE);

    pivNoteR(0.0f, 0.0f, -4.20f, 4.30f);
}

#define AST_N 5

typedef struct {
    int tag;
    unsigned int bytes;
    int rows;
    int chunk;
    void (*build)(int, int);
} AssetDef;

static const AssetDef g_asset[AST_N] = {
    { 1001, (unsigned int)(TR_N * 2) * (unsigned int)sizeof(ColorVertex),      TR_N,      9000, buildTrailStorm    },
    { 1002, (unsigned int)((ENP_N - 1) * (ENP_N - 1) * 6) * (unsigned int)sizeof(ColorVertex), ENP_N - 1, 13, buildEnneper },
    { 1003, (unsigned int)((SHE_N - 1) * (SHE_N - 1) * 6) * (unsigned int)sizeof(ColorVertex), SHE_N - 1, 13, buildSeashell },
    { 1004, (unsigned int)((KLG_N - 1) * (KLG_N - 1) * 6) * (unsigned int)sizeof(ColorVertex), KLG_N - 1, 13, buildKleinBagel },
    { 1005, (unsigned int)(2 * (DHL_SEG - 1) * DHL_Q * 6) * (unsigned int)sizeof(ColorVertex), 2, 1, buildDoubleHelix },
};

static int astReady[AST_N];
static ColorVertex *astP[AST_N];
static struct { int a; int next; } jb[AST_N];
static int jbN = 0;

static int astIdx(int tag)
{
    int i;

    for (i = 0; i < AST_N; i++) if (g_asset[i].tag == tag) return i;
    return -1;
}

static ColorVertex *astPtr(int tag)
{
    int a = astIdx(tag);

    if (a < 0) return 0;
    return astReady[a] ? astP[a] : 0;
}

static char astName[24] = "";
static char astDesc[40] = "";
static int  astCur = -1;

static void astLoading(int tag)
{
    int a = astIdx(tag), k, pc = 0;

    if (a >= 0) {
        for (k = 0; k < jbN; k++) {
            if (jb[k].a == a) {
                pc = (int)((jb[k].next * 100) / (g_asset[a].rows ? g_asset[a].rows : 1));
            }
        }
    }
    enter2D();
    gfxRect(0, 0, SCR_W, SCR_H, 0xFF06080Bu);

    fontMjDrawText(SCR_W / 2 - fontMjWidth("LOADING", 1.0f) * 0.5f, SCR_H / 2 - 28.0f,
                   "LOADING", C4(0xFF, 0xE2, 0x3A, 0xFF), 1.0f);
    if (astName[0]) fontMjDrawText(SCR_W / 2 - fontMjWidth(astName, 1.0f) * 0.5f, SCR_H / 2 - 8.0f,
                                   astName, C4(0xFF, 0xC0, 0x60, 0xFF), 1.0f);
    gfxRect(SCR_W / 2 - 96, SCR_H / 2 + 12, 192, 12, 0xFF1A1E24u);
    gfxRect(SCR_W / 2 - 94, SCR_H / 2 + 14, 188.0f * (float)pc / 100.0f, 8, C4(0xFF, 0xD2, 0x3A, 0xFF));
    gfxRect(SCR_W / 2 - 94, SCR_H / 2 + 14, 188.0f * (float)pc / 100.0f, 3, C4(0xFF, 0xF0, 0x9A, 0xFF));
}

float scenesAssetProgress(void)
{
    int k;

    if (astCur < 0) return 1.0f;
    if (astReady[astCur]) return 1.0f;
    for (k = 0; k < jbN; k++) {
        if (jb[k].a == astCur) {
            int rows = g_asset[astCur].rows ? g_asset[astCur].rows : 1;

            return (float)jb[k].next / (float)rows;
        }
    }
    return 0.0f;
}

static int uToStr(unsigned int v, char *o)
{
    char t[12];
    int n = 0, i;

    do { t[n++] = (char)('0' + (v % 10u)); v /= 10u; } while (v);
    for (i = 0; i < n; i++) o[i] = t[n - 1 - i];
    return n;
}

void scenesLoadingDraw(int cur, float pct)
{
    int   bw = 240, bh = 8;
    float w = (float)bw * (pct > 1.0f ? 1.0f : (pct < 0.0f ? 0.0f : pct));
    float bx = (float)(SCR_W / 2 - bw / 2);
    float by = 150.0f;

    enter2D();
    gfxRect(0, 0, SCR_W, SCR_H, 0xFF05060Au);
    gfxRect(0, 0, SCR_W, 1, C4(0x2A, 0x32, 0x3A, 0xFF));

    fontMjDrawText(8.0f, 6.0f, "GE DEMO", C4(0x50, 0x5C, 0x68, 0xFF), 1.0f);
    fontMjDrawText(SCR_W - 8.0f - fontMjWidth("v3.8", 1.0f), 6.0f, "v3.8",
                   C4(0x50, 0x5C, 0x68, 0xFF), 1.0f);

    fontMjDrawText(SCR_W / 2 - fontMjWidth("LOADING", 2.0f) * 0.5f, 84.0f,
                   "LOADING", C4(0xFF, 0xE2, 0x3A, 0xFF), 2.0f);
    if (astName[0]) fontMjDrawText(SCR_W / 2 - fontMjWidth(astName, 1.0f) * 0.5f, 116.0f,
                                   astName, C4(0xFF, 0xC8, 0x62, 0xFF), 1.0f);
    if (astDesc[0]) fontMjDrawText(SCR_W / 2 - fontMjWidth(astDesc, 1.0f) * 0.5f, 128.0f,
                                   astDesc, C4(0x76, 0x80, 0x8C, 0xFF), 1.0f);

    gfxRect(bx - 1, by - 1, bw + 2, bh + 2, C4(0x22, 0x26, 0x2C, 0xFF));
    gfxRect(bx, by, bw, bh, C4(0x14, 0x17, 0x1C, 0xFF));
    if (w > 0.5f) {
        gfxRect(bx, by, w, bh, C4(0xFF, 0xD2, 0x3A, 0xFF));
        gfxRect(bx, by, w, 2, C4(0xFF, 0xF2, 0xA0, 0xFF));
    }
    {
        char b[16];
        int  p = (int)(pct * 100.0f + 0.5f), n = 0;

        if (p > 100) p = 100;
        if (p < 0)   p = 0;
        n += uToStr((unsigned int)p, b + n);
        b[n++] = '%'; b[n] = 0;
        fontMjDrawText(bx + bw + 6, by - 1, b, C4(0xB0, 0xBA, 0xC6, 0xFF), 1.0f);
    }

    if (gfxAssetSize() > 0) {
        char b[48];
        int  n = 0;

        n += uToStr(gfxAssetUsed() >> 10, b + n);
        b[n++] = 'K'; b[n++] = ' '; b[n++] = '/'; b[n++] = ' ';
        n += uToStr(gfxAssetSize() >> 10, b + n);
        b[n++] = 'K';
        b[n] = 0;
        fontMjDrawText(8.0f, SCR_H - 12.0f, b, C4(0x46, 0x50, 0x5A, 0xFF), 1.0f);
    }
    {
        char b[24];
        int  n = 0;

        b[n++] = 'M'; b[n++] = 'A'; b[n++] = 'P'; b[n++] = ' ';
        n += uToStr((unsigned int)(cur + 1), b + n);
        b[n++] = ' '; b[n++] = '/'; b[n++] = ' ';
        n += uToStr(g_sceneCount, b + n);
        b[n] = 0;
        fontMjDrawText(SCR_W - 8.0f - fontMjWidth(b, 1.0f), SCR_H - 12.0f, b,
                       C4(0x46, 0x50, 0x5A, 0xFF), 1.0f);
    }
}

static void astQueue(int a)
{
    int i, hit;

    if (a < 0 || astReady[a]) return;
    for (i = 0; i < jbN; i++) if (jb[i].a == a) return;
    astP[a] = (ColorVertex *)gfxAssetClaim(g_asset[a].tag, g_asset[a].bytes, 16u, 1, &hit);
    if (!astP[a]) return;
    g_astBase[a] = astP[a];
    if (hit) { astReady[a] = 1; return; }
    jb[jbN].a = a;
    jb[jbN].next = 0;
    jbN++;
}

static void (*sceneRenderer(int idx))(unsigned int);

static int astSceneAsset(int idx)
{
    void (*f)(unsigned int) = sceneRenderer(idx);

    if (f == sTrailStorm)  return 0;
    if (f == sEnneper)     return 1;
    if (f == sSeashell)    return 2;
    if (f == sKleinBagel)  return 3;
    if (f == sDoubleHelix) return 4;
    return -1;
}

void scenesAssetPump(void)
{
    int k;

    for (k = 0; k < jbN; k++) {
        int a = jb[k].a, i0 = jb[k].next, i1 = i0 + g_asset[a].chunk;

        if (i1 > g_asset[a].rows) i1 = g_asset[a].rows;
        if (i0 < i1) g_asset[a].build(i0, i1);
        jb[k].next = i1;
        if (jb[k].next >= g_asset[a].rows) {
            astReady[a] = 1;
            jb[k] = jb[jbN - 1];
            jbN--;
            k--;
        }
    }
}

static void geoReleaseAll(void)
{
    gfxGeoReset();
    brnV = 0;
    ctnV = 0;
    lzV = 0;
    thV = 0;
    tsV = 0;
    rldV = 0;
    tfkV = 0;
    menV = 0;
    lisV = 0;
    bfV = 0;
    seV = 0;
    fb2V = 0;
    ct2V = 0;
    wsV = 0;
    k38V = 0;
    glassV = 0;
    tubeVerts = 0;
    toonV = 0;
    leafV = 0;
    knotStrips = 0;
    ringStrips = 0;
    orbGlow = 0;
    orbRing = 0;
    orbitBall = 0;
    heavyReady = 0;
    glassReady = 0;
    wsReady = 0;
    k38Ready = 0;
    tubeReady = 0;
    toonReady = 0;
    leafReady = 0;
    orbGlowReady = 0;
    orbRingReady = 0;
    orbitReady = 0;
}

void scenesSceneEnter(int cur)
{
    int i;

    s_camLatched = 0;

    gfxSceneBegin();
    geoReleaseAll();
    for (i = 0; i < AST_N; i++) {
        astReady[i] = 0;
        astP[i] = 0;
        g_astBase[i] = 0;
    }
    jbN = 0;

    astName[0] = astDesc[0] = 0;
    if (cur >= 0 && cur < g_sceneCount) {
        const char *nm = g_scenes[cur].name, *ds = g_scenes[cur].desc;
        int n = 0;

        while (nm[n] && n < 23) { astName[n] = nm[n]; n++; }
        astName[n] = 0;
        n = 0;
        while (ds[n] && n < 39) { astDesc[n] = ds[n]; n++; }
        astDesc[n] = 0;
    }
    astCur = astSceneAsset(cur);
    astQueue(astCur);
}

#define SCENE_MAX 192
Scene g_scenes[SCENE_MAX] __attribute__((aligned(16)));
int   g_sceneCount = 0;

#define ST_U 10
#define ST_V 4

const Scene g_scenesBuiltin[] = {

#include "scenes_keep.inc"
};

const int g_sceneCountBuiltin = (int)(sizeof(g_scenesBuiltin) / sizeof(g_scenesBuiltin[0]));

void scenesBegin3D(void) { enter3D(); }

void scenesPivot(float x, float y, float z, float r) { pivNoteR(x, y, z, r); }

const void *scenesModel(int id, int *count, int *mode)
{
    switch (id) {
    case 0: if (count) *count = mdl_cube_count;   if (mode) *mode = mdl_cube_mode;   return mdl_cube;
    case 1: if (count) *count = mdl_sphere_count; if (mode) *mode = mdl_sphere_mode; return mdl_sphere;
    case 2: if (count) *count = mdl_torus_count;  if (mode) *mode = mdl_torus_mode;  return mdl_torus;
    case 3: if (count) *count = 48;               if (mode) *mode = GU_TRIANGLE_STRIP; return mdl_bezier;
    default: break;
    }
    if (count) *count = 0;
    if (mode) *mode = 0;
    return 0;
}

void scenesTableInit(void)
{

    g_sceneCount = 0;
}

int scenesRegisterScene(const char *name, const char *desc, void (*draw)(unsigned int), unsigned clear)
{
    if (!draw || g_sceneCount >= SCENE_MAX) return -1;
    g_scenes[g_sceneCount].name  = name;
    g_scenes[g_sceneCount].desc  = desc;
    g_scenes[g_sceneCount].draw  = draw;
    g_scenes[g_sceneCount].clearColor = clear;
    return g_sceneCount++;
}

#define OPC_BYTES   32
#define OPC_MAX     512
#define SCN_MAX     64

typedef struct {
    unsigned char  cmd;
    unsigned char  a;
    unsigned short b;
    float          v[6];
    unsigned int   extra;
} Opcode;

typedef struct {
    char         name[16];
    char         desc[28];
    unsigned int bg;
    unsigned int opStart;
    unsigned int opCount;
} PackScene;

#define OC_END      0
#define OC_MATID    1
#define OC_TRANS    2
#define OC_ROTX     3
#define OC_ROTY     4
#define OC_ROTZ     5
#define OC_SCALE    6
#define OC_PUSH     7
#define OC_POP      8
#define OC_PIVOT    9
#define OC_LMASK   10
#define OC_LDIR    11
#define OC_LHUE    12
#define OC_C1      13
#define OC_GUON    14
#define OC_GUOFF   15
#define OC_BLEND   16
#define OC_DEPTHF  17
#define OC_FOG     18
#define OC_TEX     19
#define PK_FLAG_SRCFIX 1u
#define OC_DRAW    20
#define OC_LINE    21
#define OC_CALL    22

#define OC_BLENDM  23
#define OC_DEPTHM  24
#define OC_ALPHAF  25
#define OC_CTEST   26
#define OC_FACE    27
#define OC_SCISSOR 28
#define OC_PROJ    29
#define OC_TXSCL   30
#define OC_TXGEN   31
#define OC_TXFUNC  32
#define OC_LCOL    33
#define OC_VBDRAW  34
#define OC_TURN    35
#define OC_GRID    36

#define OC_TEXSEL  37
#define OC_TEXWRAP 38
#define OC_TEXLOD  39
#define OC_LPOINT  40

#define OC_LAMB    41
#define OC_STENCIL 42
#define OC_VP      43

#define OC_LOGOP   44
#define OC_CTESTF  45
#define OC_LMODE   46
#define OC_MATLIGHT 47
#define OC_SHADE   48
#define OC_DEPTHR  49
#define OC_DEPTHO  50
#define OC_PIXMASK 51

#define OC_TEXFILE 53
#define OC_CLUT    54

#define DM_SPHERE   0
#define DM_CUBE     1
#define DM_TORUS    2
#define DM_PATCH    3
#define DM_FLOOR    4
#define DM_RING     5

#define VB_STORE  (256 * 1024)
static unsigned char g_vstore[VB_STORE] __attribute__((aligned(16)));

#define TEX_STORE (256 * 1024)
#define TEX_MAX   16
typedef struct {
    unsigned short w, h;
    unsigned char  psm;
    unsigned char  clutN;
    unsigned int   clutEntries;
    unsigned int   off;
    unsigned int   clutOff;
} TexEnt;
static unsigned char g_texstore[TEX_STORE] __attribute__((aligned(16)));
static TexEnt        g_tex[TEX_MAX];
static int           g_texCount = 0;
static unsigned int  g_vlen = 0;

enum { PACK_ERR_NONE = 0, PACK_ERR_OPEN, PACK_ERR_MAGIC, PACK_ERR_VER,
       PACK_ERR_BIG, PACK_ERR_READ };
static int s_packErr = PACK_ERR_NONE;
static Opcode     g_opc[OPC_MAX];
static PackScene  g_psc[SCN_MAX];
static int        g_opcCount = 0;
static int        g_pscCount = 0;
static int        g_pkBase   = -1;
static int        g_pkSel    = -1;
static int        g_pkFrameSeed = 0;
static unsigned int g_c1Col  = 0xFFFFFFFFu;

static const unsigned int guBit[19] = {
    GU_TEXTURE_2D, GU_LIGHTING, GU_CULL_FACE, GU_DEPTH_TEST, GU_BLEND,
    GU_FOG, GU_ALPHA_TEST, GU_SCISSOR_TEST, GU_DITHER,
    GU_STENCIL_TEST, GU_COLOR_TEST, GU_LINE_SMOOTH,
    GU_LIGHT0, GU_LIGHT1, GU_LIGHT2, GU_LIGHT3,
    GU_CLIP_PLANES, GU_PATCH_CULL_FACE, GU_FACE_NORMAL_REVERSE
};

void scenesCamBasis(float *f, float *u)
{
    f[0] = camF[0]; f[1] = camF[1]; f[2] = camF[2];
    u[0] = camU[0]; u[1] = camU[1]; u[2] = camU[2];
}

static void camRight(float *r)
{
    r[0] = camF[1] * camU[2] - camF[2] * camU[1];
    r[1] = camF[2] * camU[0] - camF[0] * camU[2];
    r[2] = camF[0] * camU[1] - camF[1] * camU[0];
}

#define GRID_KX   1.36f
#define GRID_KY   0.80f
#define GRID_NEAR 0.60f

static int clipSegCam(float *w0, float *w1, float *ca, float *cb, float *r, float *u)
{
    float a[3], b[3], d[3], t0 = 0.0f, t1 = 1.0f;
    static const float PN[5][3] = { { 0.0f, 0.0f, 1.0f },
                                    { 1.0f, 0.0f, GRID_KX }, { -1.0f, 0.0f, GRID_KX },
                                    { 0.0f, 1.0f, GRID_KY }, { 0.0f, -1.0f, GRID_KY } };
    static const float PC[5] = { GRID_NEAR, 0.0f, 0.0f, 0.0f, 0.0f };
    int i;

    d[0] = w0[0] - eyeX; d[1] = w0[1] - eyeY; d[2] = w0[2] - eyeZ;
    a[0] = d[0] * r[0] + d[1] * r[1] + d[2] * r[2];
    a[1] = d[0] * u[0] + d[1] * u[1] + d[2] * u[2];
    a[2] = d[0] * camF[0] + d[1] * camF[1] + d[2] * camF[2];

    d[0] = w1[0] - eyeX; d[1] = w1[1] - eyeY; d[2] = w1[2] - eyeZ;
    b[0] = d[0] * r[0] + d[1] * r[1] + d[2] * r[2];
    b[1] = d[0] * u[0] + d[1] * u[1] + d[2] * u[2];
    b[2] = d[0] * camF[0] + d[1] * camF[1] + d[2] * camF[2];

    for (i = 0; i < 5; i++) {
        float fa = PN[i][0] * a[0] + PN[i][1] * a[1] + PN[i][2] * a[2] - PC[i];
        float fb = PN[i][0] * b[0] + PN[i][1] * b[1] + PN[i][2] * b[2] - PC[i];

        if (fa < 0.0f && fb < 0.0f) return 0;
        if (fa < 0.0f) { float t = fa / (fa - fb); if (t > t0) t0 = t; }
        else if (fb < 0.0f) { float t = fa / (fa - fb); if (t < t1) t1 = t; }
    }
    if (t0 >= t1) return 0;

    ca[0] = a[0] + (b[0] - a[0]) * t0;
    ca[1] = a[1] + (b[1] - a[1]) * t0;
    ca[2] = a[2] + (b[2] - a[2]) * t0;
    cb[0] = a[0] + (b[0] - a[0]) * t1;
    cb[1] = a[1] + (b[1] - a[1]) * t1;
    cb[2] = a[2] + (b[2] - a[2]) * t1;
    return 1;
}

static void camToWorld(const float *c, float *w, const float *r, const float *u)
{
    w[0] = eyeX + c[0] * r[0] + c[1] * u[0] + c[2] * camF[0];
    w[1] = eyeY + c[0] * r[1] + c[1] * u[1] + c[2] * camF[1];
    w[2] = eyeZ + c[0] * r[2] + c[1] * u[2] + c[2] * camF[2];
}

static float g_gridY = 0.0f;

static void gridLine(float x0, float z0, float x1, float z1, unsigned int c)
{
    float p0[3], p1[3], ca[3], cb[3], r[3];
    struct { unsigned int c; float x, y, z; } *v;

    p0[0] = x0; p0[1] = g_gridY; p0[2] = z0;
    p1[0] = x1; p1[1] = g_gridY; p1[2] = z1;
    camRight(r);
    if (!clipSegCam(p0, p1, ca, cb, r, camU)) return;
    camToWorld(ca, p0, r, camU);
    camToWorld(cb, p1, r, camU);

    v = (void *)sceGuGetMemory(2 * 16);
    if (!v) return;
    v[0].c = c; v[0].x = p0[0]; v[0].y = p0[1]; v[0].z = p0[2];
    v[1].c = c; v[1].x = p1[0]; v[1].y = p1[1]; v[1].z = p1[2];
    sceGuDrawArray(GU_LINES, GU_VERTEX_32BITF | GU_COLOR_8888, 2, 0, v);
}

static void gridLine2px(float x0, float z0, float x1, float z1, unsigned int c)
{
    float p0[3], p1[3], ca[3], cb[3], r[3];
    float sx, sy, dx, dy, len, px, py;
    float ax, ay, bx, by, w0[3], w1[3], w2[3], w3[3];
    float q0[3], q1[3], q2[3], q3[3];
    struct { unsigned int c; float x, y, z; } *v;

    p0[0] = x0; p0[1] = g_gridY; p0[2] = z0;
    p1[0] = x1; p1[1] = g_gridY; p1[2] = z1;
    camRight(r);
    if (!clipSegCam(p0, p1, ca, cb, r, camU)) return;

    sx = ca[0] / (GRID_KX * ca[2]);  sy = ca[1] / (GRID_KY * ca[2]);
    dx = cb[0] / (GRID_KX * cb[2]) - sx;
    dy = cb[1] / (GRID_KY * cb[2]) - sy;
    len = sqrtf(dx * dx + dy * dy);
    if (len < 1.0e-6f) return;
    px = -dy / len * 0.5f;
    py =  dx / len * 0.5f;

    ax = GRID_KX * ca[2] * (2.0f / (float)SCR_W) * px;
    ay = GRID_KY * ca[2] * (2.0f / (float)SCR_H) * py;
    bx = GRID_KX * cb[2] * (2.0f / (float)SCR_W) * px;
    by = GRID_KY * cb[2] * (2.0f / (float)SCR_H) * py;

    q0[0] = ca[0] - ax; q0[1] = ca[1] - ay; q0[2] = ca[2];
    q1[0] = ca[0] + ax; q1[1] = ca[1] + ay; q1[2] = ca[2];
    q2[0] = cb[0] + bx; q2[1] = cb[1] + by; q2[2] = cb[2];
    q3[0] = cb[0] - bx; q3[1] = cb[1] - by; q3[2] = cb[2];

    camToWorld(q0, w0, r, camU);
    camToWorld(q1, w1, r, camU);
    camToWorld(q2, w2, r, camU);
    camToWorld(q3, w3, r, camU);

    v = (void *)sceGuGetMemory(6 * 16);
    if (!v) return;
    v[0].c = c; v[0].x = w0[0]; v[0].y = w0[1]; v[0].z = w0[2];
    v[1].c = c; v[1].x = w1[0]; v[1].y = w1[1]; v[1].z = w1[2];
    v[2].c = c; v[2].x = w2[0]; v[2].y = w2[1]; v[2].z = w2[2];
    v[3].c = c; v[3].x = w0[0]; v[3].y = w0[1]; v[3].z = w0[2];
    v[4].c = c; v[4].x = w2[0]; v[4].y = w2[1]; v[4].z = w2[2];
    v[5].c = c; v[5].x = w3[0]; v[5].y = w3[1]; v[5].z = w3[2];
    sceGuDrawArray(GU_TRIANGLES, GU_VERTEX_32BITF | GU_COLOR_8888, 6, 0, v);
}

float g_scenesGridMs = 0.0f;

#define GRID_R   20
#define GRID_SUB 2
#define GRID_FINE 6

static void drawGroundGrid(void)
{
    float step, cx, cz, half, sub;
    int   j, D, ns;

    if (!g_gridOn) return;
    if (!camIs3D) return;

    step = 1.0f;
    D    = GRID_R;
    half = (float)D * step;
    sub  = step / (float)GRID_SUB;
    ns   = D * GRID_SUB;

    g_gridY = -g_wv[1];

    {
        float ex = eyeX + g_wv[0];
        float ez = eyeZ + g_wv[2];

        cx = (float)(int)(ex + (ex >= 0.0f ? 0.5f : -0.5f)) - g_wv[0];
        cz = (float)(int)(ez + (ez >= 0.0f ? 0.5f : -0.5f)) - g_wv[2];
    }

    sceGuDisable(GU_LIGHTING);
    sceGuDisable(GU_FOG);
    sceGuDisable(GU_TEXTURE_2D);
    sceGuDisable(GU_CULL_FACE);
    sceGuEnable(GU_DEPTH_TEST);
    sceGuDepthMask(GU_TRUE);
    sceGuEnable(GU_BLEND);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);

    for (j = -D; j <= D; j++) {
        float o   = cz + (float)j * step;
        int   ad  = (j < 0) ? -j : j;
        unsigned int col = (ad <= D / 2) ? 0x40C0D0E8u
                        : (ad <= (D * 3) / 4) ? 0x28C0D0E8u : 0x12C0D0E8u;

        if (j == 0) continue;

        gridLine(cx - half, o, cx + half, o, col);
        gridLine(cx + (float)j * step, cz - half,
                 cx + (float)j * step, cz + half, col);
    }

    for (j = -GRID_FINE * GRID_SUB; j <= GRID_FINE * GRID_SUB; j++) {
        float o = cz + (float)j * sub;

        if ((j % GRID_SUB) == 0) continue;
        if (j == 0) continue;

        gridLine(cx - (float)GRID_FINE, o, cx + (float)GRID_FINE, o, 0x1CC0D0E8u);
        gridLine(cx + (float)j * sub, cz - (float)GRID_FINE,
                 cx + (float)j * sub, cz + (float)GRID_FINE, 0x1CC0D0E8u);
    }
    (void)ns;

    {
        float ax = -g_wv[0], az = -g_wv[2];

        gridLine2px(cx - half, 0.0f, cx + half, 0.0f, 0x9A7090FFu);
        gridLine2px(ax - half, az, ax + half, az, 0x9A7090FFu);
        gridLine2px(0.0f, cz - half, 0.0f, cz + half, 0x9AFF6060u);
        gridLine2px(ax, az - half, ax, az + half, 0x9AFF6060u);
    }

    sceGuDepthMask(GU_FALSE);
    sceGuDisable(GU_CULL_FACE);
    sceGuDisable(GU_BLEND);
}

static void pkDraw(unsigned int frame);

static void pkRegister(const PackScene *s)
{
    int idx;
    PackScene *dst;

    if (g_pscCount >= SCN_MAX) return;
    if (g_pkBase < 0) g_pkBase = g_sceneCount;

    dst = &g_psc[g_pscCount];
    *dst = *s;

    idx = scenesRegisterScene(dst->name, dst->desc, pkDraw, dst->bg);
    if (idx < 0) return;
    if (idx - g_pkBase != g_pscCount) { g_pscCount = idx - g_pkBase; return; }
    g_pscCount++;
}

#include "mapmeta.h"

int scenesLoadPack(void)
{
    s_packErr = PACK_ERR_NONE;
    static const char *paths[6] = {

        "ms0:/PSP/GAME/GE_DEMO/MAPS_DBG.BIN",
        "ms0:/PSP/GAME/GE_DEMO/MAPS.BIN",
        "ms0:/MAPS.BIN",
        "ms0:/PSP/GAME/GE_DEMO/maps.bin",
        "ms0:/maps.bin",
        "MAPS.BIN"
    };
    SceUID fd = -1;
    int k;

    for (k = 0; k < 6; k++) {
        fd = sceIoOpen(paths[k], PSP_O_RDONLY, 0);
        if (fd >= 0) break;
    }
    if (fd < 0) { s_packErr = PACK_ERR_OPEN; return 0; }

    {
        unsigned int hdr[5];
        int ver;

        if (sceIoRead(fd, hdr, 4 * sizeof(unsigned int)) != (int)(4 * sizeof(unsigned int)) ||
            hdr[0] != 0x50414D47u ) {
            sceIoClose(fd);
            s_packErr = PACK_ERR_MAGIC;
            return 0;
        }
        ver = (int)hdr[1];

        if (ver != 4 && ver != 5) { sceIoClose(fd); s_packErr = PACK_ERR_VER; return 0; }
        if (sceIoRead(fd, &hdr[4], sizeof(unsigned int)) != (int)sizeof(unsigned int)) {
            sceIoClose(fd);
            s_packErr = PACK_ERR_READ;
            return 0;
        }
        g_vlen = 0;
        g_texCount = 0;
        {
            unsigned int ntex = 0;
            unsigned int nsc = hdr[2];
            unsigned int nop = hdr[3];
            unsigned int i;

            if (ver == 5) {
                unsigned int nt;

                if (sceIoRead(fd, &nt, sizeof(nt)) != (int)sizeof(nt)) {
                    sceIoClose(fd);
                    s_packErr = PACK_ERR_READ;
                    return 0;
                }
                if (nt > TEX_MAX) { sceIoClose(fd); s_packErr = PACK_ERR_BIG; return 0; }
                ntex = nt;
            }
            if (nsc > SCN_MAX || nop > OPC_MAX) { sceIoClose(fd); s_packErr = PACK_ERR_BIG; return 0; }

            for (i = 0; i < nsc; i++) {
                unsigned int ent[2];
                unsigned int bg = 0xFF101018u;
                const char *nm = "SCENE";
                const char *de = "";

                if (sceIoRead(fd, ent, sizeof(ent)) != (int)sizeof(ent)) {
                    sceIoClose(fd);
                    return 0;
                }
                g_psc[i].opStart = ent[0];
                g_psc[i].opCount = ent[1];
                if ((int)i < MAPMETA_N) {
                    nm = MAPMETA_NAME[i];
                    de = MAPMETA_DESC[i];
                    bg = MAPMETA_BG[i];
                }
                memset(g_psc[i].name, 0, sizeof(g_psc[i].name));
                memset(g_psc[i].desc, 0, sizeof(g_psc[i].desc));
                strncpy(g_psc[i].name, nm, 15);
                strncpy(g_psc[i].desc, de, 27);
                g_psc[i].bg = bg;
            }
            if (sceIoRead(fd, g_opc, (int)(sizeof(Opcode) * nop)) !=
                (int)(sizeof(Opcode) * nop)) {
                sceIoClose(fd);
                return 0;
            }
            for (i = 0; i < nsc; i++) {
                PackScene s = g_psc[i];

                s.name[15] = 0;
                s.desc[27] = 0;
                if (s.name[0] < 32 || s.name[0] > 126) continue;
                if (s.opStart > nop || s.opCount > nop - s.opStart) continue;
                pkRegister(&s);
            }
            g_opcCount = (int)nop;

            if (hdr[4]) {
                unsigned int vl = hdr[4];

                if (vl > VB_STORE) { sceIoClose(fd); s_packErr = PACK_ERR_BIG; return 0; }
                if (sceIoRead(fd, g_vstore, (int)vl) == (int)vl) g_vlen = vl;
                else { s_packErr = PACK_ERR_READ; }
            }

            {
                unsigned int tbase = 0;
                unsigned int cb     = 0;
                int ti;

                for (ti = 0; ti < (int)ntex; ti++) {
                    unsigned int th[3];
                    unsigned int w, h, bytes;
                    unsigned char psm, clutN;
                    unsigned int alen, blen, entries;

                    if (sceIoRead(fd, th, 12) != 12) { s_packErr = PACK_ERR_READ; break; }
                    w     = th[0] & 0xFFFFu;
                    h     = th[0] >> 16;
                    psm   = (unsigned char)(th[1] & 0xFFu);
                    clutN = (unsigned char)((th[1] >> 8) & 0xFFu);
                    bytes = th[2];
                    if (w == 0 || h == 0 || bytes == 0) { s_packErr = PACK_ERR_BIG; break; }

                    if (w > 512u || h > 512u || (w & (w - 1u)) || (h & (h - 1u))) {
                        s_packErr = PACK_ERR_BIG; break;
                    }
                    alen = bytes;
                    blen = 0;
                    entries = (unsigned int)clutN;
                    if (psm == GU_PSM_T8 && clutN == 0) entries = 256;
                    if (entries) blen = entries * 4u;
                    if (alen > TEX_STORE || blen > TEX_STORE) { s_packErr = PACK_ERR_BIG; break; }
                    tbase = (tbase + 15u) & ~15u;
                    if (tbase > TEX_STORE - alen || tbase + alen > TEX_STORE - blen) {
                        s_packErr = PACK_ERR_BIG; break;
                    }
                    if (sceIoRead(fd, &g_texstore[tbase], (int)alen) != (int)alen) {
                        s_packErr = PACK_ERR_READ; break;
                    }
                    g_tex[ti].w     = (unsigned short)w;
                    g_tex[ti].h     = (unsigned short)h;
                    g_tex[ti].psm   = psm;
                    g_tex[ti].clutN = clutN;
                    g_tex[ti].clutEntries = entries;
                    g_tex[ti].off   = tbase;
                    g_tex[ti].clutOff = (tbase + alen + 15u) & ~15u;
                    tbase = g_tex[ti].clutOff;
                    if (blen) {
                        if (sceIoRead(fd, &g_texstore[tbase], (int)blen) != (int)blen) {
                            s_packErr = PACK_ERR_READ; break;
                        }
                        tbase += blen;
                        cb += blen;
                    }
                }
                g_texCount = ti;
                (void)cb;
                if (s_packErr != PACK_ERR_NONE) {
                    sceIoClose(fd);
                    g_texCount = 0;
                    return 0;
                }
            }
        }
        sceIoClose(fd);
    }
    return g_pscCount;
}

int scenesPackError(void) { return s_packErr; }

int scenesReloadPack(void)
{
    g_sceneCount = 0;
    g_pscCount   = 0;
    g_pkBase     = -1;
    g_pkSel      = -1;
    g_opcCount   = 0;
    g_pkFrameSeed = 0;
    return scenesLoadPack();
}

int scenesPackCount(void) { return g_pscCount; }
int scenesHasPack(void)   { return g_pscCount > 0; }
int scenesBuiltinTotal(void) { return g_sceneCountBuiltin; }
int scenesPackBase(void)  { return g_pkBase; }

void scenesDrawScene(int idx, unsigned int frame)
{
    if (idx >= 0 && idx < g_sceneCount) {
        if (g_pkBase >= 0 && idx >= g_pkBase && idx < g_pkBase + g_pscCount)
            g_pkSel = idx - g_pkBase;
        else
            g_pkSel = -1;
        g_scenes[idx].draw(frame);
    }
}

static void (*sceneRenderer(int idx))(unsigned int)
{
    if (idx < 0 || idx >= g_sceneCount) return 0;
    if (g_pkBase >= 0 && idx >= g_pkBase && idx < g_pkBase + g_pscCount) {
        const PackScene *sc = &g_psc[idx - g_pkBase];

        if (sc->opCount > 0 && sc->opStart < (unsigned int)g_opcCount) {
            const Opcode *o = &g_opc[sc->opStart];

            if (o->cmd == OC_CALL && (int)o->a < g_sceneCountBuiltin)
                return g_scenesBuiltin[o->a].draw;
        }
        return 0;
    }
    return g_scenes[idx].draw;
}

static void pkPatchDraw(const Opcode *o, unsigned int frame)
{
    typedef struct { unsigned int color; float x, y, z; } PCV;
    static PCV pb[16] __attribute__((aligned(16)));
    float amp  = o->v[0];
    float wid  = o->v[1];
    float tilt = o->v[2];
    float hue  = o->v[3];
    float spd  = o->v[4];
    float k    = 0.5f + 0.5f * fsin((float)frame * spd);
    float kk   = k * k * (3.0f - 2.0f * k);
    kk = 0.72f + 0.28f * kk;
    int   i;

    for (i = 0; i < 16; i++) {
        int   iu = i & 3, iv = i >> 2;
        float fu = (float)iu / 3.0f - 0.5f;
        float fv = (float)iv / 3.0f - 0.5f;
        float ax = fu * wid, ay = 0.10f * fsin(fu * 6.0f), az = fv * wid;
        float bx = fu * (wid * 0.86f);
        float by = amp - amp * 3.3f * (fu * fu + fv * fv);
        float bz = fv * (wid * 0.86f);
        float h;

        pb[i].x = ax + (bx - ax) * kk;
        pb[i].y = ay + (by - ay) * kk;
        pb[i].z = az + (bz - az) * kk;

        h = pb[i].y * 0.55f + 0.55f;
        if (h < 0.0f) h = 0.0f;
        if (h > 1.0f) h = 1.0f;
        pb[i].color = hueColF(hue + h * 0.42f, 0x60u + (unsigned int)(h * 0x9F));
    }
    sceKernelDcacheWritebackRange(pb, (unsigned int)(16 * sizeof(PCV)));

    sceGuDisable(GU_LIGHTING);
    sceGuDisable(GU_CULL_FACE);
    sceGuPatchPrim(GU_TRIANGLE_STRIP);
    sceGuDisable(GU_PATCH_FACE);

    sceGumMatrixMode(GU_MODEL);
    sceGumLoadIdentity();
    { ScePspFVector3 tv = { 0.0f, 0.0f, o->v[5] }; sceGumTranslate(&tv); }
    sceGumRotateX(tilt);
    sceGumRotateY((float)frame * 0.16f);
    sceGumUpdateMatrix();

    sceGuPatchDivide(12, 12);
    sceGumDrawBezier(GU_COLOR_8888 | GU_VERTEX_32BITF, 4, 4, bezier_indices, pb);

    sceGuDisable(GU_DEPTH_TEST);
    sceGuPatchPrim(GU_LINE_STRIP);
    sceGuPatchDivide(8, 8);
    sceGumDrawBezier(GU_COLOR_8888 | GU_VERTEX_32BITF, 4, 4, bezier_indices, pb);
    sceGuPatchPrim(GU_TRIANGLE_STRIP);
    sceGuEnable(GU_DEPTH_TEST);
    sceGuEnable(GU_CULL_FACE);
}

static void pkFloorDraw(const Opcode *o)
{
    TexVertex *g = (TexVertex *)sceGuGetMemory((unsigned int)(6 * sizeof(TexVertex)));
    ScePspFVector3 t;
    float half = o->v[0], yy = o->v[1], slide = o->v[2];

    if (g == 0) return;

    sceGuDisable(GU_LIGHTING);
    sceGuEnable(GU_TEXTURE_2D);
    if (!g_texBound) {

        sceGuTexMode(GU_PSM_4444, 0, 0, 0);
        sceGuTexFlush();
        sceGuTexImage(0, HALFTONE_SIZE, HALFTONE_SIZE, HALFTONE_SIZE, halftone);
        sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
        sceGuTexFilter(GU_LINEAR, GU_LINEAR);
        sceGuTexWrap(GU_CLAMP, GU_CLAMP);
        sceGuTexLevelMode(GU_TEXTURE_CONST, 0.0f);
    }
    sceGuDisable(GU_CULL_FACE);

    sceGumMatrixMode(GU_TEXTURE);
    sceGumLoadIdentity();
    t.x = 0.5f + slide; t.y = 0.55f; t.z = 0.0f;
    sceGumTranslate(&t);
    t.x = 0.46f; t.y = 0.46f; t.z = 1.0f;
    sceGumScale(&t);
    t.x = -0.5f; t.y = -0.5f; t.z = 0.0f;
    sceGumTranslate(&t);
    sceGumUpdateMatrix();
    sceGumMatrixMode(GU_MODEL);

    {
        unsigned int c = g_c1Col;

        g[0].u = 0.0f; g[0].v = 0.0f; g[0].color = c; g[0].x = -half; g[0].y = yy; g[0].z = -2.0f;
        g[1].u = 1.0f; g[1].v = 0.0f; g[1].color = c; g[1].x =  half; g[1].y = yy; g[1].z = -2.0f;
        g[2].u = 1.0f; g[2].v = 1.0f; g[2].color = c; g[2].x =  half; g[2].y = yy; g[2].z = -12.0f;
        g[3].u = 0.0f; g[3].v = 0.0f; g[3].color = c; g[3].x = -half; g[3].y = yy; g[3].z = -2.0f;
        g[4].u = 1.0f; g[4].v = 1.0f; g[4].color = c; g[4].x =  half; g[4].y = yy; g[4].z = -12.0f;
        g[5].u = 0.0f; g[5].v = 1.0f; g[5].color = c; g[5].x = -half; g[5].y = yy; g[5].z = -12.0f;
    }

    sceGuEnable(GU_BLEND);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_FIX, 0, 0xFFFFFFFFu);
    sceGuDrawArray(GU_TRIANGLES, VFMT_TEX, 6, 0, g);
    sceGuDisable(GU_BLEND);
    sceGuEnable(GU_CULL_FACE);

    sceGumMatrixMode(GU_TEXTURE);
    sceGumLoadIdentity();
    sceGumUpdateMatrix();
    sceGumMatrixMode(GU_MODEL);
}

static void pkRingDraw(const Opcode *o)
{
    ColorVertex *v = (ColorVertex *)sceGuGetMemory((unsigned int)(65 * sizeof(ColorVertex)));
    float rad = o->v[0], zz = o->v[1], hue = o->v[2], yoff = o->v[3];
    int   i;

    if (v == 0) return;
    sceGuDisable(GU_TEXTURE_2D);
    sceGuDisable(GU_LIGHTING);
    sceGuDisable(GU_CULL_FACE);
    sceGuDisable(GU_DEPTH_TEST);

    for (i = 0; i < 65; i++) {
        float th = (float)i / 64.0f * 6.2831853f;

        v[i].x = rad * fcos(th);
        v[i].y = yoff + rad * fsin(th);
        v[i].z = zz;
        v[i].color = hueColF(hue + (float)i / 64.0f * 0.5f, 0xFFu);
    }
    sceKernelDcacheWritebackRange(v, (unsigned int)(65 * sizeof(ColorVertex)));
    sceGuDrawArray(GU_LINE_STRIP, VFMT_COL, 65, 0, v);
    sceGuEnable(GU_DEPTH_TEST);
    sceGuEnable(GU_CULL_FACE);
}

static void pkLineDraw(const Opcode *o)
{
    #define LK_N 220
    ColorVertex *v = (ColorVertex *)sceGuGetMemory((unsigned int)(LK_N * sizeof(ColorVertex)));
    int   kind = o->a;
    float fa = o->v[0], fb = o->v[1], fc = o->v[2];
    float amp = o->v[3], zz = o->v[4], hue = o->v[5];
    int   i;

    if (v == 0) return;
    sceGuDisable(GU_TEXTURE_2D);
    sceGuDisable(GU_LIGHTING);
    sceGuDisable(GU_CULL_FACE);
    sceGuDisable(GU_DEPTH_TEST);

    for (i = 0; i < LK_N; i++) {
        float u = (float)i / (float)(LK_N - 1);

        if (kind == 0) {
            float th = (float)g_pkFrameSeed * 0.02f + u * 6.2831853f;

            v[i].x = amp * fsin(fa * th);
            v[i].y = amp * 0.72f * fsin(fb * th + 1.2f);
            v[i].z = zz + amp * 0.45f * fcos(fc * th);
        } else if (kind == 1) {
            float th = (float)g_pkFrameSeed * 0.03f + u * 9.0f + fc;

            v[i].x = amp * fcos(th);
            v[i].y = 0.55f * amp * fsin(th);
            v[i].z = zz - fb * u;
        } else {
            float th = u * 12.0f;

            v[i].x = amp * th * fcos(th) * 0.35f;
            v[i].y = amp * th * fsin(th) * 0.35f;
            v[i].z = zz;
        }
        v[i].color = hueColF(hue + u * 0.55f, 0xFFu);
    }
    sceKernelDcacheWritebackRange(v, (unsigned int)(LK_N * sizeof(ColorVertex)));
    sceGuDrawArray(GU_LINE_STRIP, VFMT_COL, LK_N, 0, v);
    sceGuEnable(GU_DEPTH_TEST);
    sceGuEnable(GU_CULL_FACE);
}

static unsigned char g_pscIs3D[SCN_MAX] = { 1, 1, 1, 1 };

static void pkRun(const PackScene *sc, unsigned int frame, int sel)
{
    const Opcode *op = &g_opc[sc->opStart];
    int n = (int)sc->opCount;
    int i;
    int mstack = 0;

    g_pkFrameSeed = (int)frame;
    g_c1Col = 0xFFFFFFFFu;
    g_gridOn = 1;
    for (i = 0; i < n; i++)
        if (op[i].cmd == OC_GRID && op[i].a == 0) { g_gridOn = 0; break; }
    enter3D();
    if (sel >= 0 && sel < SCN_MAX && g_pscIs3D[sel]) {
        unsigned int g0 = sceKernelGetSystemTimeLow();

        gfxMeasurePause();
        drawGroundGrid();
        gfxMeasureResume();
        g_scenesGridMs = (float)(sceKernelGetSystemTimeLow() - g0) * 0.001f;
    } else {
        g_scenesGridMs = 0.0f;
    }

    for (i = 0; i < n; i++) {
        const Opcode *o = &op[i];

        switch (o->cmd) {
        case OC_END:
            i = n;
            break;

        case OC_MATID:
            sceGumMatrixMode(GU_MODEL);
            sceGumLoadIdentity();
            sceGumUpdateMatrix();
            break;

        case OC_TRANS:
            { ScePspFVector3 tv = { o->v[0], o->v[1], o->v[2] }; sceGumTranslate(&tv); }
            sceGumUpdateMatrix();
            break;

        case OC_ROTX: sceGumRotateX(o->v[0]); sceGumUpdateMatrix(); break;
        case OC_ROTY: sceGumRotateY(o->v[0]); sceGumUpdateMatrix(); break;
        case OC_ROTZ: sceGumRotateZ(o->v[0]); sceGumUpdateMatrix(); break;
        case OC_SCALE: {
            ScePspFVector3 s = { o->v[0], o->v[1], o->v[2] };

            sceGumScale(&s); sceGumUpdateMatrix();
            break;
        }

        case OC_PUSH:
            if (mstack < 24) { sceGumPushMatrix(); mstack++; }
            break;
        case OC_POP:
            if (mstack > 0) { sceGumPopMatrix(); sceGumUpdateMatrix(); mstack--; }
            break;

        case OC_PIVOT:
            pivNoteR(o->v[0], o->v[1], o->v[2], o->v[3]);
            break;

        case OC_LMASK:
            setupLightMask((o->b >= 4) ? 0xFu : ((1u << o->b) - 1u), 0);
            break;

        case OC_LDIR: {
            ScePspFVector3 d = { o->v[0], o->v[1], o->v[2] };

            if ((int)o->a < 0 || (int)o->a > 3) break;
            sceGuLight((int)o->a, GU_DIRECTIONAL, GU_DIFFUSE_AND_SPECULAR, &d);
            break;
        }

        case OC_LHUE:
            if ((int)o->a < 0 || (int)o->a > 3) break;
            setLightDiffuse((int)o->a, hueColF(o->v[0], (unsigned int)o->v[1]));
            break;

        case OC_C1:
            g_c1Col = C4((int)o->v[0], (int)o->v[1], (int)o->v[2], (int)o->v[3]);
            break;

        case OC_GUON:
            if (o->b < 19) sceGuEnable(guBit[o->b]);
            break;

        case OC_GUOFF:
            if (o->b < 19) sceGuDisable(guBit[o->b]);
            break;

        case OC_BLEND:
            sceGuEnable(GU_BLEND);

            sceGuBlendFunc((int)o->a, (int)o->b, (int)o->extra, 0, 0xFFFFFFFFu);
            break;

        case OC_DEPTHF:
            sceGuDepthFunc((int)o->b);
            break;

        case OC_FOG:
            sceGuFog(o->v[0], o->v[1], o->extra);
            sceGuEnable(GU_FOG);
            break;

        case OC_TEX:
            g_texBound = 1;
            sceGuEnable(GU_TEXTURE_2D);
            sceGuTexMode(GU_PSM_4444, 0, 0, 0);
            sceGuTexFlush();
            sceGuTexImage(0, HALFTONE_SIZE, HALFTONE_SIZE, HALFTONE_SIZE, halftone);
            sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
            sceGuTexFilter(GU_LINEAR, GU_LINEAR);
            break;

        case OC_DRAW:
            switch (o->a) {
            case DM_SPHERE:
                sceGuDrawArray(GU_TRIANGLES, VFMT3D, mdl_sphere_count, 0, mdl_sphere);
                break;
            case DM_CUBE:
                sceGuDrawArray(GU_TRIANGLES, VFMT3D, mdl_cube_count, 0, mdl_cube);
                break;
            case DM_TORUS:
                sceGuDrawArray(GU_TRIANGLES, VFMT3D, mdl_torus_count, 0, mdl_torus);
                break;
            case DM_PATCH:
                pkPatchDraw(o, frame);
                break;
            case DM_FLOOR:
                pkFloorDraw(o);
                break;
            case DM_RING:
                pkRingDraw(o);
                break;
            default:
                break;
            }
            break;

        case OC_BLENDM: {
            int op = (int)o->v[0];

            sceGuEnable(GU_BLEND);
            sceGuBlendFunc(op == 3 ? GU_MAX : (op == 2 ? GU_MIN : GU_ADD),
                           (int)o->a, (int)o->b, 0, o->extra);
            break;
        }

        case OC_DEPTHM:
            sceGuDepthMask(o->a ? GU_FALSE : GU_TRUE);
            break;

        case OC_ALPHAF:
            sceGuAlphaFunc((int)o->v[1], (int)o->v[0], 0xFF);
            sceGuEnable(GU_ALPHA_TEST);
            break;

        case OC_CTEST:
            if (o->a == 0) sceGuDisable(GU_COLOR_TEST);
            else { sceGuColorFunc((int)o->a, 0x00000000u, 0xFFFFFFFFu);
                   sceGuEnable(GU_COLOR_TEST); }
            break;

        case OC_FACE:
            sceGuFrontFace(o->a ? GU_CCW : GU_CW);
            break;

        case OC_SCISSOR: {
            int x0 = (int)o->v[0], y0 = (int)o->v[1];
            int x1 = (int)(o->v[0] + o->v[2]), y1 = (int)(o->v[1] + o->v[3]);

            if (x0 < 0) x0 = 0;
            if (y0 < 0) y0 = 0;
            if (x1 > SCR_W) x1 = SCR_W;
            if (y1 > SCR_H) y1 = SCR_H;
            if (x1 < x0) x1 = x0;
            if (y1 < y0) y1 = y0;
            sceGuScissor(x0, y0, x1, y1);
            break;
        }

        case OC_PROJ: {
            float fovy = o->v[0], zn = o->v[1], zf = o->v[2];

            if (fovy < 1.0f)  fovy = 1.0f;
            if (fovy > 179.0f) fovy = 179.0f;
            if (zn < 0.05f) zn = 0.05f;
            if (zf <= zn + 0.05f) zf = zn + 0.05f;

            sceGumMatrixMode(GU_PROJECTION);
            sceGumLoadIdentity();
            sceGumPerspective(fovy, (float)SCR_W / (float)SCR_H, zn, zf);
            sceGumUpdateMatrix();
            sceGumMatrixMode(GU_MODEL);
            break;
        }

        case OC_TXSCL:
            sceGuTexOffset(o->v[0], o->v[1]);
            sceGuTexScale(o->v[2], o->v[3]);
            break;

        case OC_TXGEN:
            sceGuTexMapMode((int)o->a, 0, 0);
            break;

        case OC_TXFUNC:
            sceGuTexFunc((int)o->a, GU_TCC_RGBA);
            break;

        case OC_LCOL:
            if ((int)o->a < 0 || (int)o->a > 3) break;
            setLightDiffuse((int)o->a, o->extra);
            break;

        case OC_GRID:
            break;

        case OC_TEXSEL: {
            int a = (int)o->a;

            g_texBound = 1;
            sceGuEnable(GU_TEXTURE_2D);
            sceGuTexFlush();
            if (a == 1 || a == 2) {
                int lv;

                sceGuTexMode(GU_PSM_5650, (a == 2) ? 3 : 0, 0, 0);
                for (lv = 0; lv <= ((a == 2) ? 3 : 0); lv++) {
                    const void *src = checker;
                    int sz = CHECKER_SIZE;
                    if (lv == 1) { src = checker_mip1; sz = CHECKER_SIZE / 2; }
                    if (lv == 2) { src = checker_mip2; sz = CHECKER_SIZE / 4; }
                    if (lv == 3) { src = checker_mip3; sz = CHECKER_SIZE / 8; }
                    sceGuTexImage(lv, sz, sz, sz, src);
                }
            } else {
                sceGuTexMode(GU_PSM_4444, 0, 0, 0);
                sceGuTexImage(0, HALFTONE_SIZE, HALFTONE_SIZE, HALFTONE_SIZE, halftone);
            }
            sceGuTexFlush();
            sceGuTexFilter((a == 2) ? GU_LINEAR_MIPMAP_LINEAR : GU_LINEAR,
                           (a == 2) ? GU_LINEAR_MIPMAP_LINEAR : GU_LINEAR);
            sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
            break;
        }

        case OC_TEXWRAP:
            sceGuTexWrap((int)o->a, (int)o->b);
            break;

        case OC_TEXLOD:
            sceGuTexLevelMode((o->v[0] < 0.5f) ? GU_TEXTURE_AUTO
                             : (o->v[0] < 1.5f ? GU_TEXTURE_CONST : GU_TEXTURE_SLOPE),
                             o->v[1]);
            break;

        case OC_LPOINT: {
            ScePspFVector3 pos = { o->v[0], o->v[1], o->v[2] };
            int li = (int)o->a;

            if (li < 0 || li > 3) break;
            if (o->b == 1) {

                ScePspFVector3 dir = { -o->v[0], -o->v[1], -o->v[2] };
                float len = sqrtf(dir.x * dir.x + dir.y * dir.y + dir.z * dir.z);
                float exp = (float)(o->extra & 0xFFu);
                float cut = (float)((o->extra >> 8) & 0xFFu);

                if (len < 1.0e-4f) { dir.x = 0.0f; dir.y = 0.0f; dir.z = -1.0f; }
                else { dir.x /= len; dir.y /= len; dir.z /= len; }
                sceGuLight(li, GU_SPOTLIGHT, GU_DIFFUSE_AND_SPECULAR, &pos);
                sceGuLightSpot(li, &dir, exp, cut);
            } else {
                sceGuLight(li, GU_POINTLIGHT, GU_DIFFUSE_AND_SPECULAR, &pos);
            }
            sceGuLightAtt(li, o->v[3], o->v[4], o->v[5]);
            sceGuEnable(guBit[12 + li]);
            break;
        }

        case OC_LAMB:
            sceGuAmbient(o->extra);
            break;

        case OC_STENCIL:
            if (o->v[3] != 0.0f) sceGuEnable(GU_STENCIL_TEST);
            else                 sceGuDisable(GU_STENCIL_TEST);
            sceGuStencilFunc((int)o->a, (int)o->b, (int)(o->extra & 0xFFu));
            sceGuStencilOp((int)o->v[0], (int)o->v[1], (int)o->v[2]);
            break;

        case OC_LOGOP:
            if (o->a == 0) { sceGuDisable(GU_COLOR_LOGIC_OP); break; }
            sceGuEnable(GU_COLOR_LOGIC_OP);
            sceGuLogicalOp((int)o->a);
            break;

        case OC_CTESTF:
            if (o->v[3] != 0.0f) sceGuEnable(GU_COLOR_TEST);
            else                 sceGuDisable(GU_COLOR_TEST);
            sceGuColorFunc((int)o->a, o->b, (int)(o->extra & 0xFFFFFFu));
            break;

        case OC_LMODE:
            sceGuLightMode((o->a == 0) ? GU_SINGLE_COLOR : GU_SEPARATE_SPECULAR_COLOR);
            break;

        case OC_MATLIGHT: {
            int li = (int)o->a;

            if (li < 0 || li > 3) break;
            sceGuLightColor(li, (o->b == 0) ? GU_AMBIENT_AND_DIFFUSE
                                            : GU_DIFFUSE_AND_SPECULAR,
                            o->extra);
            break;
        }

        case OC_SHADE:
            sceGuShadeModel((o->a == 0) ? GU_FLAT : GU_SMOOTH);
            break;

        case OC_DEPTHR: {
            int za = (int)o->v[0], zb = (int)o->v[1];

            if (za < 0) za = 0;
            if (za > 65535) za = 65535;
            if (zb < 0) zb = 0;
            if (zb > 65535) zb = 65535;
            sceGuDepthRange(za, zb);
            break;
        }

        case OC_DEPTHO:
            sceGuDepthOffset((int)o->v[0]);
            break;

        case OC_PIXMASK:
            sceGuPixelMask(o->extra);
            break;

        case OC_TEXFILE: {
            int i = (int)o->a;

            if (i < 0 || i >= g_texCount) break;
            g_texBound = 1;
            sceGuEnable(GU_TEXTURE_2D);
            sceGuTexMode((int)g_tex[i].psm, 0, 0, 0);
            if (g_tex[i].clutEntries) {
                sceGuClutMode(GU_PSM_8888, 0, 0xFF, 0);
                sceGuClutLoad((int)(g_tex[i].clutEntries / 8), &g_texstore[g_tex[i].clutOff]);
            }
            sceGuTexImage(0, g_tex[i].w, g_tex[i].h, g_tex[i].w,
                          &g_texstore[g_tex[i].off]);
            sceGuTexFlush();
            if (o->b == 0) {
                sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
                sceGuTexFilter(GU_LINEAR, GU_LINEAR);
            }
            break;
        }

        case OC_CLUT: {
            int i = (int)o->a;

            if (i < 0 || i >= g_texCount || g_tex[i].clutEntries == 0) break;
            sceGuClutMode(GU_PSM_8888, 0, 0xFF, 0);
            sceGuClutLoad((int)(g_tex[i].clutEntries / 8), &g_texstore[g_tex[i].clutOff]);
            break;
        }

        case OC_VP: {

            int vx = (int)o->v[0], vy = (int)o->v[1];
            int vw = (int)o->v[2], vh = (int)o->v[3];

            {
                int x1 = vx + vw, y1 = vy + vh;

                if (x1 > SCR_W) x1 = SCR_W;
                if (y1 > SCR_H) y1 = SCR_H;
                if (vx < 0) vx = 0;
                if (vy < 0) vy = 0;
                vw = x1 - vx;
                vh = y1 - vy;
            }
            if (vw <= 0 || vh <= 0) break;
            sceGuViewport(2048 + vx + vw / 2 - SCR_W / 2,
                          2048 - vy - vh / 2 + SCR_H / 2, vw, vh);
            sceGuOffset((unsigned int)(2048 - vx - vw / 2),
                        (unsigned int)(2048 - vy - vh / 2));
            break;
        }

        case OC_TURN: {
            float a = (float)fmod((double)o->v[1] + (double)frame * (double)o->v[0],
                                  6.283185307179586);

            if (o->a == 0) sceGumRotateX(a);
            else if (o->a == 1) sceGumRotateY(a);
            else sceGumRotateZ(a);
            sceGumUpdateMatrix();
            break;
        }

        case OC_VBDRAW: {
            int cnt = (int)o->v[0];
            unsigned int off = o->extra;

            unsigned int stride = (o->a == 1) ? (unsigned int)sizeof(Vertex) : 16u;

            if (cnt > 0 && off <= g_vlen &&
                (unsigned int)cnt <= (g_vlen - off) / stride) {
                sceGuDrawArray((int)(unsigned char)o->b,
                               (o->a == 1) ? VFMT3D
                                           : (GU_VERTEX_32BITF | GU_COLOR_8888),
                               cnt, 0, g_vstore + off);
            }
            break;
        }

        case OC_LINE:
            pkLineDraw(o);
            break;

        case OC_CALL:
            if ((int)o->a < g_sceneCountBuiltin)
                g_scenesBuiltin[o->a].draw(frame);
            break;

        default:
            break;
        }
    }

    if (sel >= 0 && sel < SCN_MAX) g_pscIs3D[sel] = (unsigned char)(camIs3D ? 1 : 0);

    sceneRestore();
}

static void pkDraw(unsigned int frame)
{
    if (g_pkSel < 0 || g_pkSel >= g_pscCount) return;
    g_texBound = 0;
    pkRun(&g_psc[g_pkSel], frame, g_pkSel);
}

