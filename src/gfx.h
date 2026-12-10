#ifndef GFX_H

#define C4(r,g,b,a) ((unsigned int)(((a) << 24) | ((b) << 16) | ((g) << 8) | (r)))
#define GFX_H

#include <psptypes.h>

#define SCR_W 480
#define SCR_H 272

typedef struct {
    float u, v;
    unsigned int color;
    float nx, ny, nz;
    float x, y, z;
} Vertex;

typedef struct {
    float u, v;
    unsigned int color;
    float x, y, z;
} TexVertex;

typedef struct {
    unsigned int color;
    float x, y, z;
} ColorVertex;

#define CXRGB(r, g, b)      (0xFF000000u | ((u32)(b) << 16) | ((u32)(g) << 8) | (u32)(r))
#define CXRGBA(r, g, b, a)  (((u32)(a) << 24) | ((u32)(b) << 16) | ((u32)(g) << 8) | (u32)(r))

int  gfxInit(void);
void gfxShutdown(void);

void gfxBeginFrame(unsigned int clearColor);
void gfxEndFrame(void);

void gfxMode2D(void);
void gfxMode3D(void);

void fontInit(void);
int  fontMjWidth(const char *s, float scale);
void fontMjDrawText(float x, float y, const char *s, unsigned int color, float scale);

void gfxRect(float x, float y, float w, float h, unsigned int color);

void gfxTexQuad(float x, float y, float w, float h,
                float u0, float v0, float u1, float v1, unsigned int color);

void gfxBaseState(void);

char *gfxItoa(int v, char *buf);

unsigned int gfxFps(void);
unsigned int gfxFrameTimeUs(void);
unsigned int gfxSwapUs(void);
unsigned int gfxWaitUs(void);
void gfxSetSegments(unsigned int frameUs, unsigned int inputUs);
unsigned int gfxSegFrameUs(void);
unsigned int gfxSegInputUs(void);
unsigned int gfxPeriodUs(void);
unsigned int gfxPeriodMaxReset(void);
unsigned int gfxCpuPermille(void);
unsigned int gfxGePermille(void);
unsigned int gfxCpuUs(void);
unsigned int gfxGeUs(void);

void gfxStatReset(void);
unsigned int gfxStatVert(void);
unsigned int gfxStatTri(void);
unsigned int gfxStatLine(void);
void gfxDrawArrayStat(int prim, int vtype, int count, const void *indices, const void *vertices);

void gfxDrawArrayRaw(int prim, int vtype, int count, const void *indices, const void *vertices);

void gfxMTMode(int m);
void gfxMTLoadIdentity(void);
void gfxMTTranslate(float x, float y, float z);
void gfxMTScale(float x, float y, float z);
void gfxMTRotateX(float a);
void gfxMTRotateY(float a);
void gfxMTRotateZ(float a);
void gfxMTPush(void);
void gfxMTPop(void);

void  gfxMeasurePause(void);
void  gfxMeasureResume(void);
void  gfxBox(float *mn, float *mx);
int   gfxBoxValid(void);
void  gfxMinYBegin(void);
void  gfxMinYEnd(void);
float gfxMinY(void);
int   gfxMinYValid(void);

void *gfxEdramAlloc(unsigned int bytes, unsigned int align);
unsigned int gfxEdramUsed(void);
unsigned int gfxEdramSpan(void);

unsigned int gfxEdramBaseU(void);
unsigned int gfxEdramSize(void);
void  gfxEdramMarkKeep(void);
void  gfxEdramGeoEnable(int on);
void  gfxEdramRewind(void);
unsigned int gfxEdramFbBytes(void);

void *gfxAssetClaim(int tag, unsigned int bytes, unsigned int align, int hot, int *hit);
void  gfxAssetRelease(void);
void *gfxGeoClaim(unsigned int bytes);
void  gfxGeoReset(void);
unsigned int gfxGeoUsed(void);
unsigned int gfxVramUsed(void);
unsigned int gfxVramTotal(void);
unsigned int gfxVramFb(void);
int   gfxAssetReserve(unsigned int bytes);
void         gfxSceneBegin(void);
unsigned int gfxAssetUsed(void);
unsigned int gfxAssetSize(void);

#endif
