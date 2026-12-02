/*
 * model.h -- bit-exact model of the SSP renderer of the SVP Lara cartridge (cart/mesh.s), driven by the cartridge's
 * own data (tables.inc, palette.h).  Project svp-lara-cart, Mike Wolak, EPROM Foundry Inc.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#ifndef MODEL_H
#define MODEL_H

#include <stdint.h>

#define MW 256                                    /* frame buffer, pixels */
#define MH 192
#define MROW 128                                  /* packed bytes a row, 2 pixels a byte, left pixel in bits 7..4 */
#define MFRAME (MROW * MH)

typedef struct {                                  /* tables.inc: symbols and tables as signed 16-bit values */
    int nsym; char (*sym)[32]; long *val;
    int ntab; char (*tab)[32]; int *tstart, *tlen;
    int *w; int nw;
} mtab_t;

/* Reads tables.inc; returns non-zero and sets *why on failure. */
int mtab_load(mtab_t *t, const char *path, const char **why);
/* Reads palette.h: the 16 CRAM words of palette0. */
int mpal_load(uint16_t pal[16], const char *path, const char **why);
/* Checks that every symbol and table the model uses is present; returns the name of a missing one or NULL. */
const char *model_check(const mtab_t *t);
/* Renders frame k into fb (MH rows of MW palette indices); front faces and triangles drawn in *front, *tris.
 * Returns 0, or non-zero when a vertex leaves the cartridge's 8-bit x range (*why set). */
int model_frame(const mtab_t *t, unsigned k, uint8_t fb[MH][MW], int *front, int *tris, const char **why);
void model_pack(uint8_t fb[MH][MW], uint8_t out[MFRAME]);

#endif
