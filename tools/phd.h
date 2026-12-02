/*
 * phd.h -- reader of a Tomb Raider (1996) PC level file (.PHD, format version 0x20): textures, palette, meshes,
 * animation frames and the mesh tree of moveable type 0 (Lara), and the posed mesh of one animation frame.
 * Project svp-lara-cart, Mike Wolak, EPROM Foundry Inc.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#ifndef PHD_H
#define PHD_H

#include <stdint.h>
#include <stddef.h>

#define PHD_PI 3.141592653589793              /* the double nearest pi */

typedef struct {
    unsigned char *buf; size_t len;               /* the whole file */
    size_t tiles; unsigned ntiles;                /* 8-bit texture pages, 256 x 256 bytes each */
    size_t meshdata; size_t nmeshdata;            /* mesh data, bytes */
    size_t meshptr; unsigned nmeshptr;            /* uint32 byte offsets into the mesh data */
    size_t anims; unsigned nanims;                /* 32-byte animation records */
    size_t nodes; unsigned nnodes;                /* int32 mesh-tree words */
    size_t frames; unsigned nframes;              /* uint16 frame words */
    size_t models; unsigned nmodels;              /* 18-byte moveable records */
    size_t otex; unsigned notex;                  /* 20-byte object texture records */
    int pal[256][3];                              /* palette, 6-bit levels x 4, at most 255 */
} phd_t;

typedef struct {                                  /* one face of the posed mesh */
    int n;                                        /* 3 or 4 vertices */
    int idx[4];                                   /* indices into the posed vertex list */
    int tex;                                      /* 1 textured (object texture t & 0x7FFF), 0 coloured (palette t & 0xFF) */
    unsigned t;
    int bone;                                     /* mesh number within the moveable */
} phd_face_t;

typedef struct {
    double (*v)[3]; int nv;                       /* posed vertices, level units */
    phd_face_t *f; int nf;
    int mcount, anim, numangles;
} phd_pose_t;

/* Reads the file; on failure returns non-zero and sets *why. */
int phd_load(phd_t *p, const char *path, const char **why);
/* Lara (moveable 0), animation anim0 + anim_rel, frame fidx: meshes posed through the mesh tree with the frame's
 * Y-X-Z joint rotations.  Returns non-zero when the level holds no moveable 0. */
int phd_lara(const phd_t *p, int anim_rel, int fidx, phd_pose_t *out);
void phd_pose_free(phd_pose_t *q);
/* object texture t: tile and the 4 corner (u, v) pairs, each the high byte of the 16-bit coordinate */
void phd_otex(const phd_t *p, unsigned t, int *tile, int uv[4][2]);
unsigned phd_u16(const phd_t *p, size_t off);

#endif
