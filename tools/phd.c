/*
 * phd.c -- reader of a Tomb Raider (1996) PC level file (.PHD, format version 0x20), see phd.h.
 * Project svp-lara-cart, Mike Wolak, EPROM Foundry Inc.
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Read order of the level (all little-endian): version; texture pages; 4 unused bytes; rooms (16-byte info, data
 * words, 32-byte portals, 8-byte sectors, ambient, 18-byte lights, 18-byte static meshes, alternate room and flags);
 * floor data; mesh data; mesh pointers; 32-byte animations; 6-byte state changes; 8-byte animation ranges; animation
 * commands; mesh tree; frames; 18-byte moveables; 32-byte static meshes; 20-byte object textures; 16-byte sprite
 * textures; 8-byte sprite sequences; 16-byte cameras; 16-byte sound sources; 20-byte boxes; overlaps; zones (6 words
 * a box); animated textures; 22-byte items; 8,192-byte light map; 768-byte palette (6-bit levels).
 *
 * Frame (TR1): bounding box (6 words), offset x, y, z (words 6-8), angle count (word 9), then 2 words a mesh:
 * b = first, a = second; x = (a & 0x3FF0) >> 4, y = (a & 0xF) << 6 | (b & 0xFC00) >> 10, z = b & 0x3FF, 1,024 a
 * turn; the joint rotation is Ry * Rx * Rz.  Frames are 10 + 2 x angle count words apart.  Mesh tree: 4 int32 a
 * mesh after the first (flags, x, y, z); flag 1 pops the saved transform, flag 2 pushes the current one.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "phd.h"

typedef struct { const phd_t *p; size_t pos; int bad; } rd_t;

static unsigned rd_u8(rd_t *r)
{
    if (r->pos + 1 > r->p->len) { r->bad = 1; return 0; }
    return r->p->buf[r->pos++];
}
static unsigned rd_u16(rd_t *r) { unsigned a = rd_u8(r); return a | rd_u8(r) << 8; }
static uint32_t rd_u32(rd_t *r) { uint32_t a = rd_u16(r); return a | (uint32_t)rd_u16(r) << 16; }
static void rd_skip(rd_t *r, size_t n) { if (r->pos + n > r->p->len) r->bad = 1; else r->pos += n; }

unsigned phd_u16(const phd_t *p, size_t off) { return p->buf[off] | p->buf[off + 1] << 8; }
static uint32_t u32at(const phd_t *p, size_t off) { return phd_u16(p, off) | (uint32_t)phd_u16(p, off + 2) << 16; }

int phd_load(phd_t *p, const char *path, const char **why)
{
    FILE *f = fopen(path, "rb");
    rd_t r;
    unsigned i, nrooms, nboxes, n;
    long len;
    memset(p, 0, sizeof *p);
    *why = "cannot be opened";
    if (!f) return 1;
    if (fseek(f, 0, SEEK_END) || (len = ftell(f)) < 0 || fseek(f, 0, SEEK_SET)) { fclose(f); *why = "cannot be read"; return 1; }
    p->len = (size_t)len;
    p->buf = malloc(p->len ? p->len : 1);
    if (!p->buf || fread(p->buf, 1, p->len, f) != p->len) { fclose(f); *why = "cannot be read"; return 1; }
    fclose(f);
    r.p = p; r.pos = 0; r.bad = 0;
    *why = "not a Tomb Raider PC level file of version 0x20";
    if (rd_u32(&r) != 0x20) return 1;
    p->ntiles = rd_u32(&r); p->tiles = r.pos; rd_skip(&r, (size_t)p->ntiles * 65536u);
    rd_skip(&r, 4);
    nrooms = rd_u16(&r);
    for (i = 0; i < nrooms && !r.bad; i++) {
        unsigned nz, nx;
        rd_skip(&r, 16);
        rd_skip(&r, 2 * (size_t)rd_u32(&r));
        rd_skip(&r, 32 * (size_t)rd_u16(&r));
        nz = rd_u16(&r); nx = rd_u16(&r); rd_skip(&r, 8 * (size_t)nz * nx);
        rd_skip(&r, 2);
        rd_skip(&r, 18 * (size_t)rd_u16(&r));
        rd_skip(&r, 18 * (size_t)rd_u16(&r));
        rd_skip(&r, 4);
    }
    rd_skip(&r, 2 * (size_t)rd_u32(&r));                          /* floor data */
    p->nmeshdata = 2 * (size_t)rd_u32(&r); p->meshdata = r.pos; rd_skip(&r, p->nmeshdata);
    p->nmeshptr = rd_u32(&r); p->meshptr = r.pos; rd_skip(&r, 4 * (size_t)p->nmeshptr);
    p->nanims = rd_u32(&r); p->anims = r.pos; rd_skip(&r, 32 * (size_t)p->nanims);
    rd_skip(&r, 6 * (size_t)rd_u32(&r)); rd_skip(&r, 8 * (size_t)rd_u32(&r)); rd_skip(&r, 2 * (size_t)rd_u32(&r));
    p->nnodes = rd_u32(&r); p->nodes = r.pos; rd_skip(&r, 4 * (size_t)p->nnodes);
    p->nframes = rd_u32(&r); p->frames = r.pos; rd_skip(&r, 2 * (size_t)p->nframes);
    p->nmodels = rd_u32(&r); p->models = r.pos; rd_skip(&r, 18 * (size_t)p->nmodels);
    rd_skip(&r, 32 * (size_t)rd_u32(&r));                          /* static meshes */
    p->notex = rd_u32(&r); p->otex = r.pos; rd_skip(&r, 20 * (size_t)p->notex);
    rd_skip(&r, 16 * (size_t)rd_u32(&r)); rd_skip(&r, 8 * (size_t)rd_u32(&r));
    rd_skip(&r, 16 * (size_t)rd_u32(&r)); rd_skip(&r, 16 * (size_t)rd_u32(&r));
    nboxes = rd_u32(&r); rd_skip(&r, 20 * (size_t)nboxes);
    rd_skip(&r, 2 * (size_t)rd_u32(&r));
    rd_skip(&r, 2 * 6 * (size_t)nboxes);
    rd_skip(&r, 2 * (size_t)rd_u32(&r));
    rd_skip(&r, 22 * (size_t)rd_u32(&r));
    rd_skip(&r, 8192);
    for (n = 0; n < 256; n++)
        for (i = 0; i < 3; i++) { int v = (int)rd_u8(&r) * 4; p->pal[n][i] = v > 255 ? 255 : v; }
    *why = "truncated or not a Tomb Raider PC level file";
    return r.bad;
}

void phd_otex(const phd_t *p, unsigned t, int *tile, int uv[4][2])
{
    size_t o = p->otex + 20u * t;
    int k;
    *tile = (int)(phd_u16(p, o + 2) & 0x7FFF);
    for (k = 0; k < 4; k++) { uv[k][0] = (int)(phd_u16(p, o + 4 + 4 * k) >> 8); uv[k][1] = (int)(phd_u16(p, o + 6 + 4 * k) >> 8); }
}

typedef double m3[3][3];

static void mul(m3 c, m3 a, m3 b)                   /* c = a b */
{
    m3 t; int i, j;
    for (i = 0; i < 3; i++)
        for (j = 0; j < 3; j++) t[i][j] = a[i][0] * b[0][j] + a[i][1] * b[1][j] + a[i][2] * b[2][j];
    memcpy(c, t, sizeof t);
}

static void mulv(double o[3], m3 a, const double v[3])
{
    int i;
    for (i = 0; i < 3; i++) o[i] = a[i][0] * v[0] + a[i][1] * v[1] + a[i][2] * v[2];
}

static void rot_yxz(m3 r, double ax, double ay, double az)
{
    double cx = cos(ax), sx = sin(ax), cy = cos(ay), sy = sin(ay), cz = cos(az), sz = sin(az);
    m3 X = {{1, 0, 0}, {0, cx, -sx}, {0, sx, cx}}, Y = {{cy, 0, sy}, {0, 1, 0}, {-sy, 0, cy}},
       Z = {{cz, -sz, 0}, {sz, cz, 0}, {0, 0, 1}};
    mul(r, Y, X); mul(r, r, Z);
}

static int grow(void **a, int *cap, int need, size_t el)
{
    if (need <= *cap) return 0;
    while (*cap < need) *cap = *cap ? 2 * *cap : 256;
    *a = realloc(*a, (size_t)*cap * el);
    return *a == NULL;
}

int phd_lara(const phd_t *p, int anim_rel, int fidx, phd_pose_t *q)
{
    unsigned mi, i;
    size_t m = 0, fr, an;
    int found = 0, mcount, mstart, sp = 0, vcap = 0, fcap = 0;
    uint32_t node, anim0, fsize;
    const double sc = 2 * PHD_PI / 1024;
    m3 R0 = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}, stR[64];
    double T0[3], stT[64][3];
    memset(q, 0, sizeof *q);
    for (mi = 0; mi < p->nmodels; mi++) {
        m = p->models + 18u * mi;
        if (u32at(p, m) == 0) { found = 1; break; }
    }
    if (!found) return 1;
    mcount = (int)phd_u16(p, m + 4); mstart = (int)phd_u16(p, m + 6); node = u32at(p, m + 8); anim0 = phd_u16(p, m + 16);
    an = p->anims + 32u * (anim0 + (uint32_t)anim_rel);
    fr = p->frames + 2u * (u32at(p, an) / 2);
    fsize = 10 + 2 * phd_u16(p, fr + 18);
    fr += 2u * fsize * (unsigned)fidx;
    q->mcount = mcount; q->anim = (int)anim0 + anim_rel; q->numangles = (int)phd_u16(p, fr + 18);
    T0[0] = (int16_t)phd_u16(p, fr + 12); T0[1] = (int16_t)phd_u16(p, fr + 14); T0[2] = (int16_t)phd_u16(p, fr + 16);
    for (i = 0; i < (unsigned)mcount; i++) {
        unsigned b, a, nn, pass;
        int nv, nq, base = q->nv;
        size_t o;
        if (i > 0) {
            size_t nd = p->nodes + 4u * (node + 4u * (i - 1));
            int32_t fl = (int32_t)u32at(p, nd);
            double d[3], t[3];
            d[0] = (int32_t)u32at(p, nd + 4); d[1] = (int32_t)u32at(p, nd + 8); d[2] = (int32_t)u32at(p, nd + 12);
            if (fl & 1) { if (sp > 0) { sp--; memcpy(R0, stR[sp], sizeof R0); memcpy(T0, stT[sp], sizeof T0); } }
            if (fl & 2) { if (sp < 64) { memcpy(stR[sp], R0, sizeof R0); memcpy(stT[sp], T0, sizeof T0); sp++; } }
            mulv(t, R0, d);
            T0[0] = T0[0] + t[0]; T0[1] = T0[1] + t[1]; T0[2] = T0[2] + t[2];
        }
        b = phd_u16(p, fr + 20 + 4 * i); a = phd_u16(p, fr + 22 + 4 * i);
        {
            m3 Rj;
            rot_yxz(Rj, ((a & 0x3FF0) >> 4) * sc, (((a & 0xF) << 6) | ((b & 0xFC00) >> 10)) * sc, (b & 0x3FF) * sc);
            mul(R0, R0, Rj);
        }
        o = p->meshdata + u32at(p, p->meshptr + 4u * ((unsigned)mstart + i)) + 10;
        nv = (int16_t)phd_u16(p, o); o += 2;
        if (grow((void **)&q->v, &vcap, q->nv + nv, sizeof *q->v)) return 2;
        for (nn = 0; nn < (unsigned)nv; nn++, o += 6) {
            double v[3], t[3];
            v[0] = (int16_t)phd_u16(p, o); v[1] = (int16_t)phd_u16(p, o + 2); v[2] = (int16_t)phd_u16(p, o + 4);
            mulv(t, R0, v);
            q->v[q->nv][0] = t[0] + T0[0]; q->v[q->nv][1] = t[1] + T0[1]; q->v[q->nv][2] = t[2] + T0[2];
            q->nv++;
        }
        nq = (int16_t)phd_u16(p, o); o += 2;
        o += nq > 0 ? 6u * (unsigned)nq : 2u * (unsigned)(-nq);
        for (pass = 0; pass < 4; pass++) {
            int n = pass & 1 ? 3 : 4, tex = pass < 2, cnt = (int16_t)phd_u16(p, o), c, k;
            o += 2;
            if (cnt > 0 && grow((void **)&q->f, &fcap, q->nf + cnt, sizeof *q->f)) return 2;
            for (c = 0; c < cnt; c++) {
                phd_face_t *f = &q->f[q->nf++];
                f->n = n; f->tex = tex; f->bone = (int)i;
                for (k = 0; k < n; k++) { f->idx[k] = base + (int)phd_u16(p, o); o += 2; }
                f->t = phd_u16(p, o); o += 2;
            }
        }
    }
    return 0;
}

void phd_pose_free(phd_pose_t *q) { free(q->v); free(q->f); memset(q, 0, sizeof *q); }
