#ifndef TEX_H
#define TEX_H

#include <psptypes.h>

#define CHECKER_SIZE   128
#define HALFTONE_SIZE  64
#define CLUT_SIZE      64
#define CLUT_COUNT     16

extern unsigned short checker[CHECKER_SIZE * CHECKER_SIZE];
extern unsigned short checker_mip1[(CHECKER_SIZE / 2) * (CHECKER_SIZE / 2)];
extern unsigned short checker_mip2[(CHECKER_SIZE / 4) * (CHECKER_SIZE / 4)];
extern unsigned short checker_mip3[(CHECKER_SIZE / 8) * (CHECKER_SIZE / 8)];

extern unsigned short halftone[HALFTONE_SIZE * HALFTONE_SIZE];

extern unsigned char  clut_idx[CLUT_SIZE * CLUT_SIZE];
extern unsigned int   clut_palette[CLUT_COUNT];
extern unsigned int   clut_palette_b[CLUT_COUNT];

void texInit(void);
void texAnimClut(unsigned int frame);

#endif
