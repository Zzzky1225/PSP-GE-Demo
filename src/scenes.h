#ifndef SCENES_H
#define SCENES_H

typedef struct {
    const char *name;
    const char *desc;
    void (*draw)(unsigned int frame);
    unsigned int clearColor;
} Scene;

#define SCENE_MAX 192
extern Scene g_scenes[];
extern int   g_sceneCount;
void  scenesTableInit(void);
int   scenesRegisterScene(const char *name, const char *desc, void (*draw)(unsigned int), unsigned clear);

void  scenesSetView(float yaw, float pitch, float off, float zoom);
void  scenesSetFrame(unsigned int frame);
void  scenesAssetPump(void);
void  scenesSceneEnter(int cur);
void  scenesLoadingDraw(int cur, float pct);
float scenesAssetProgress(void);
void  scenesResetView(void);
int   scenesIs3D(void);
void  scenesCamBasis(float *f, float *u);
float scenesZoom(void);
float scenesYaw(void);
float scenesPitch(void);
void  scenesEye(float *x, float *y, float *z);
void  scenesSetDolly(float d);
float scenesFitOff(void);

int   scenesLightTag(int i, float *x, float *y, unsigned int *col);
void  scenesSetLook(float yaw, float pitch);
float scenesLookYaw(void);
float scenesLookPitch(void);
void  scenesSetLook(float yaw, float pitch);
void  scenesAngles(float *ax, float *ay, float *az);
void  scenesOverlay(void);
void  scenesOverlayEnable(int on);
extern float g_scenesGridMs;
void  scenesPrewarm(void);
int   scenesLoadPack(void);
int   scenesReloadPack(void);
int   scenesPackCount(void);
int   scenesPackBase(void);
int   scenesHasPack(void);
int   scenesBuiltinTotal(void);
void  scenesDrawScene(int idx, unsigned int frame);

float scenesLift(void);
void  scenesGround(float y);
void  scenesAddSelfLook(float dy, float dp);
void  scenesSelfLook(float *y, float *p);
void  scenesSelfSet(float y, float p);

#endif
int  scenesPackError(void);
