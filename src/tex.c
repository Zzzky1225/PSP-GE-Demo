#include <math.h>
#include <pspkernel.h>
#include "tex.h"

unsigned short checker[CHECKER_SIZE * CHECKER_SIZE];
unsigned short checker_mip1[(CHECKER_SIZE / 2) * (CHECKER_SIZE / 2)];
unsigned short checker_mip2[(CHECKER_SIZE / 4) * (CHECKER_SIZE / 4)];
unsigned short checker_mip3[(CHECKER_SIZE / 8) * (CHECKER_SIZE / 8)];

unsigned short halftone[HALFTONE_SIZE * HALFTONE_SIZE];

unsigned char  clut_idx[CLUT_SIZE * CLUT_SIZE];
unsigned int   clut_palette[CLUT_COUNT];
unsigned int   clut_palette_b[CLUT_COUNT];

static unsigned short rgb565(int r, int g, int b)
{
    return (unsigned short)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
}

static unsigned short rgba4444(int r, int g, int b, int a)
{
    return (unsigned short)(((a >> 4) << 12) | ((b >> 4) << 8) | ((g >> 4) << 4) | (r >> 4));
}

static void makeChecker(unsigned short *dst, int size, int cell, int cells_at_0)
{
    int x, y;
    for (y = 0; y < size; y++) {
        for (x = 0; x < size; x++) {
            int cx = x / cell;
            int cy = y / cell;
            int on = ((cx + cy) & 1);
            dst[y * size + x] = on ? rgb565(230, 230, 235) : rgb565(40, 44, 60);
        }
    }
    (void)cells_at_0;
}

static void downsample(const unsigned short *src, int sw, unsigned short *dst, int dw)
{
    int x, y;
    for (y = 0; y < dw; y++) {
        for (x = 0; x < dw; x++) {

            unsigned int r = 0, g = 0, b = 0;
            int i, j;
            for (j = 0; j < 2; j++) {
                for (i = 0; i < 2; i++) {
                    unsigned short p = src[(y * 2 + j) * sw + (x * 2 + i)];
                    r += (p >> 11) & 0x1F;
                    g += (p >> 5) & 0x3F;
                    b += p & 0x1F;
                }
            }
            r >>= 2; g >>= 2; b >>= 2;
            dst[y * dw + x] = (unsigned short)((r << 11) | (g << 5) | b);
        }
    }
}

void texInit(void)
{
    int x, y;

    makeChecker(checker, CHECKER_SIZE, 16, 0);
    downsample(checker,      CHECKER_SIZE, checker_mip1, CHECKER_SIZE / 2);
    downsample(checker_mip1, CHECKER_SIZE / 2, checker_mip2, CHECKER_SIZE / 4);
    downsample(checker_mip2, CHECKER_SIZE / 4, checker_mip3, CHECKER_SIZE / 8);

    for (y = 0; y < HALFTONE_SIZE; y++) {
        for (x = 0; x < HALFTONE_SIZE; x++) {
            float dx = (float)x - HALFTONE_SIZE / 2.0f + 0.5f;
            float dy = (float)y - HALFTONE_SIZE / 2.0f + 0.5f;

            float d = sqrtf(dx * dx + dy * dy) / (HALFTONE_SIZE * 0.41f);
            int a = (int)(255.0f * (1.0f - d));
            int r = 250, g = 190, b = 70;
            if (a < 0) a = 0;
            if (a > 255) a = 255;
            if (d > 1.0f) { a = 0; r = 0; g = 0; b = 0; }
            halftone[y * HALFTONE_SIZE + x] = rgba4444(r, g, b, a);
        }
    }

    for (y = 0; y < CLUT_SIZE; y++) {
        for (x = 0; x < CLUT_SIZE; x++) {
            int idx = ((x * CLUT_COUNT) / CLUT_SIZE);
            float dx = (float)x - CLUT_SIZE / 2.0f + 0.5f;
            float dy = (float)y - CLUT_SIZE / 2.0f + 0.5f;
            float d = sqrtf(dx * dx + dy * dy);
            int ring = (int)(d / 5.0f);
            idx = (idx + ring) % CLUT_COUNT;
            clut_idx[y * CLUT_SIZE + x] = (unsigned char)idx;
        }
    }

    for (x = 0; x < CLUT_COUNT; x++) {
        int r = (x * 255) / (CLUT_COUNT - 1);
        clut_palette[x]   = 0xFF000000u | ((unsigned int)(255 - r) << 16) | ((unsigned int)((r / 2) + 64) << 8) | (unsigned int)r;
        clut_palette_b[x] = 0xFF000000u | ((unsigned int)((r / 2) + 20) << 16) | ((unsigned int)r << 8) | (unsigned int)(255 - r);
    }

    sceKernelDcacheWritebackRange(checker, sizeof(checker));
    sceKernelDcacheWritebackRange(checker_mip1, sizeof(checker_mip1));
    sceKernelDcacheWritebackRange(checker_mip2, sizeof(checker_mip2));
    sceKernelDcacheWritebackRange(checker_mip3, sizeof(checker_mip3));
    sceKernelDcacheWritebackRange(halftone, sizeof(halftone));
    sceKernelDcacheWritebackRange(clut_idx, sizeof(clut_idx));
    sceKernelDcacheWritebackRange(clut_palette, sizeof(clut_palette));
    sceKernelDcacheWritebackRange(clut_palette_b, sizeof(clut_palette_b));
}

void texAnimClut(unsigned int frame)
{
    int i;

    int shift = (int)((frame / 4) % CLUT_COUNT);
    for (i = 0; i < CLUT_COUNT; i++) {
        int src = (i + shift) % CLUT_COUNT;
        clut_palette[i] = (0xFF000000u
                          | (((src * 255) / (CLUT_COUNT - 1)) << 8)
                          | ((unsigned int)(255 - (src * 255) / (CLUT_COUNT - 1)) << 16));
    }

    sceKernelDcacheWritebackRange(clut_palette, sizeof(clut_palette));
}
