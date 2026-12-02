/*
 * mkmesh.c -- generator of the figure, floor and table data of the SVP Lara cartridge (cart/mesh.s): reads Lara's
 * running animation from a Tomb Raider (1996) PC level file and writes tables.inc (ssp16as source) and palette.h
 * (68000 CRAM words).  Project svp-lara-cart, Mike Wolak, EPROM Foundry Inc.
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Figure: 11 poses, frames 0, 2, .. 20 of Lara's animation 0 (moveable 0).  Each pose is centred on the bounding box
 * of pose 0, scaled to 640 units tall and moved so that pose 0's lowest point is at y = 315; one part a mesh, faces
 * wound so that the Newell normal points out of the closed mesh.  Face colour: the mean of the non-zero texels of
 * its texture-page polygon (polyfill.c) through the level palette, or its palette colour.  Three materials: weighted
 * k-means (30 iterations, weight |n| + 1) of the face colours of pose 0, started from the colours at 1/6, 1/2 and
 * 5/6 of the order by R + G + B; material colour = round(level x 7 / 255 x 1.25), at most 7, in 3-bit levels.
 *
 * Camera and floor: camera at z = 4200 looking at -z, focal length 900 pixels, tilt -14 degrees about X, origin on
 * screen row 100.  Floor plane y = 330: an infinite treadmill floor (cell 160 units, 21 units a frame) to the
 * horizon where the cross-line spacing falls below 2 pixels; table formulas in treadmill().
 *
 * Arithmetic: IEEE double, every operation rounded on its own (no contraction; the Makefile builds this file with
 * -ffp-contract=off); round() is round half to even (rint).  Fixed point of the cartridge: P = 2 X Y, hi() is bits
 * 31..16 of the 32-bit accumulator.
 */
#include <errno.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "cli.h"
#include "phd.h"
#include "polyfill.h"

#define PI PHD_PI
#define D_CAM 4200
#define F_FOC 900.0
#define RSH 4
#define TILT (-14.0)
#define AMB 0.30
#define CY 100
#define FLOOR_Y 330
#define WALL_Z (-1000)
#define NEAR_Z 700
#define LINE_PX 1.6
#define NSH 4
#define TM_CELL 160
#define TM_SH 5
#define SCR_MARGIN 124
#define CROSS_PX 1.2
#define THIN_PX 5.0
#define NPOSE 11                                  /* frames 0, 2, .. 20 */
#define MAXB 64

static const double LIGHT[3] = { -0.45, -0.55, 0.70 };
static const int BG[3] = { 0, 0, 0 }, GREEN[3] = { 0, 7, 2 }, HOR[3] = { 0, 3, 1 };

static int SIN[256], RECIP[1024], LQ[3], CT, ST, TM_V;

static double pyround(double x) { return rint(x); }
static int q15(double x) { double r = pyround(x * 32767); return r > 32767 ? 32767 : r < -32767 ? -32767 : (int)r; }
static int cram(int r, int g, int b) { return (b << 9) | (g << 5) | (r << 1); }
static long pmod(long a, long b) { long m = a % b; return m < 0 ? m + b : m; }
static long fdiv(long a, long b) { long q = a / b; return (a % b != 0 && ((a < 0) != (b < 0))) ? q - 1 : q; }

static int32_t hi(int64_t acc)
{
    uint32_t a = (uint32_t)(acc & 0xFFFFFFFF);
    int32_t v = (int32_t)(a >> 16);
    return v & 0x8000 ? v - 0x10000 : v;
}

static void transform(int c, int s, int ct, int st, int64_t x, int64_t y, int64_t z, int32_t o[3])
{
    int32_t xv = hi(2 * x * c + 2 * z * s), z2 = hi(-2 * x * s + 2 * z * c);
    o[0] = xv; o[1] = hi(2 * y * ct - 2 * (int64_t)z2 * st); o[2] = hi(2 * y * st + 2 * (int64_t)z2 * ct);
}

static void tables_init(void)
{
    int i;
    double ln = 0;
    for (i = 0; i < 256; i++) SIN[i] = q15(sin(2 * PI * i / 256));
    for (i = 0; i < 1024; i++) {
        double r = pyround(F_FOC * 32768 / ((i << RSH) + (1 << (RSH - 1))));
        RECIP[i] = r > 32767 ? 32767 : (int)r;
    }
    for (i = 0; i < 3; i++) ln = ln + LIGHT[i] * LIGHT[i];
    ln = sqrt(ln);
    for (i = 0; i < 3; i++) LQ[i] = q15(LIGHT[i] / ln);
    CT = q15(cos(TILT * (PI / 180.0))); ST = q15(sin(TILT * (PI / 180.0)));
    TM_V = (int)pyround(TM_CELL * 2 / 15.0);
}

/* ------------------------------------------------------------------ float projection (sizes the floor lines) */
static void fproj(double x, double y, double z, double o[3])
{
    double ct = cos(TILT * (PI / 180.0)), st = sin(TILT * (PI / 180.0));
    double yt = y * ct - z * st, zt = y * st + z * ct, d = D_CAM - zt;
    o[0] = 128 - F_FOC * x / d; o[1] = CY + F_FOC * yt / d; o[2] = d;
}
static double fy(double z) { double o[3]; fproj(0, FLOOR_Y, z, o); return o[1]; }
static double fd(double z) { double o[3]; fproj(0, FLOOR_Y, z, o); return o[2]; }
static double sx_off(double x, double z) { double o[3]; fproj(x, FLOOR_Y, z, o); return fabs(o[0] - 128); }
static double hw(double z) { return LINE_PX / 2 * fd(z) / F_FOC; }

static double thick(double z, double px)          /* depth half thickness of a floor line at z giving px rows */
{
    double lo = 0.1, h = 400.0, m;
    int i;
    for (i = 0; i < 50; i++) {
        m = (lo + h) / 2;
        if (fy(z + m) - fy(z - m) > px) h = m; else lo = m;
    }
    return lo;
}

static void room_size(int *wf, int *wh)          /* floor half width at the near edge and wall height (report only) */
{
    double lo = 1.0, h = 3000.0, m, o[3];
    int i;
    for (i = 0; i < 60; i++) { m = (lo + h) / 2; fproj(m, FLOOR_Y, NEAR_Z, o); if (o[0] > 4) lo = m; else h = m; }
    *wf = (int)floor(lo);
    lo = 0.0; h = 4000.0;
    for (i = 0; i < 60; i++) { m = (lo + h) / 2; fproj(0, FLOOR_Y - m, WALL_Z, o); if (o[1] > 2) lo = m; else h = m; }
    *wh = (int)floor(lo);
}

/* ------------------------------------------------------------------ treadmill floor */
#define MAXZ 256
static int nzb, HWT[MAXZ], THK[MAXZ], XWT[MAXZ], nzct, ZCT[MAXZ], TMTAB[512], ZF, NZ, XMAX, ZTHIN;

static int zrow(int z)                            /* the cartridge's projected row of a floor point at z, angle 0 */
{
    int32_t t[3];
    transform(SIN[64], SIN[0], CT, ST, 0, FLOOR_Y, z, t);
    return CY + hi(2 * (int64_t)t[1] * RECIP[(D_CAM - t[2]) >> RSH]);
}

static void zlines(int pz, int step, int lo, int hi_, int *out, int *n)
{
    int z = ZF + (int)pmod(pz - ZF, step);
    *n = 0;
    while (z <= NZ) {
        if (lo <= z && z < hi_ && ZF < z && z < NZ) out[(*n)++] = z;
        z += step;
    }
}

static int near_taken(int r, const int *taken, int nt)
{
    int i;
    for (i = 0; i < nt; i++) if (abs(r - taken[i]) < 2) return 1;
    return 0;
}

static int icmp(const void *a, const void *b) { int x = *(const int *)a, y = *(const int *)b; return x < y ? -1 : x > y; }

/*
 * Ground plane from the screen bottom (row 190) to the far z ZF where the spacing of cross-lines one cell apart falls
 * below 2 pixels.  Per z bucket ((z - ZF) >> 5): HWT half width of a front-to-back line (LINE_PX on screen), THK
 * half thickness of a cross-line (CROSS_PX rows, at least 1), XWT cross-line half extent (screen width less the
 * margin); ZCT by |x| bucket: the near z where a front-to-back line leaves the screen.  Beyond ZTHIN (cross-line
 * spacing below THIN_PX) every second cross-line.  Per frame k (TMTAB, 8 words): first x-line, x-line count, first
 * far cross-line, far count, first near cross-line, near count, 0, 0; the floor offset is R (cos t, -sin t),
 * t = 2 pi (4k & 255) / 256, R = TM_V / (2 pi / 64).  Cross-lines keep one row each: far lines are dropped from
 * either end of their run until no two rows are closer than 2.
 */
static int treadmill(void)
{
    int z, i, b, k, n;
    double R;
    z = 0;
    while (fy(z) - fy(z - TM_CELL) >= 2.0) z -= 16;
    ZF = z;
    z = 2000;
    while (fy(z) > 190.0) z -= 4;
    NZ = z;
    n = ((NZ - ZF) >> TM_SH) + 2;
    if (n > MAXZ) return 1;
    nzb = n;
    for (i = 0; i < n; i++) {
        int zb = ZF + (i << TM_SH);
        int h = (int)pyround(hw(zb + (1 << TM_SH) - 1));
        int t = (int)ceil(thick(zb + (1 << TM_SH) - 1, CROSS_PX));
        HWT[i] = h > 1 ? h : 1; THK[i] = t > 1 ? t : 1;
    }
    for (i = 0; i < n; i++) {
        int zb = ZF + (i << TM_SH), a = zb + (1 << TM_SH) + THK[i], c = NZ + THK[n - 1];
        XWT[i] = (int)(SCR_MARGIN * fd(a < c ? a : c) / F_FOC);
    }
    XMAX = XWT[0] - 2 * HWT[0];
    nzct = (XMAX >> TM_SH) + 1;
    if (nzct > MAXZ) return 1;
    for (b = 0; b < nzct; b++) {
        int xm = (b + 1) << TM_SH;
        z = NZ;
        while (z > ZF && sx_off(xm + hw(z) + 1, z) > SCR_MARGIN) z -= 4;
        ZCT[b] = z;
    }
    z = NZ;
    while (z > ZF && fy(z) - fy(z - TM_CELL) >= THIN_PX) z -= 16;
    ZTHIN = z;
    R = TM_V / (2 * PI / 64);
    for (k = 0; k < 64; k++) {
        double th = 2 * PI * ((4 * k) & 255) / 256;
        int px = (int)pyround(R * cos(th)), pz = (int)pyround(-R * sin(th));
        int x0 = -XMAX + (int)pmod(px + XMAX, TM_CELL), nx = (int)fdiv(XMAX - x0, TM_CELL) + 1;
        int far[MAXZ], nfar, near[MAXZ], nnear, taken[MAXZ + 1], nt = 0, rows[2 * MAXZ + 1], nr = 0, j, lo;
        zlines(pz, 2 * TM_CELL, ZF, ZTHIN, far, &nfar);
        zlines(pz, TM_CELL, ZTHIN, NZ + 1, near, &nnear);
        for (i = j = 0; i < nnear; i++) if (zrow(near[i]) >= 0 && zrow(near[i]) <= 191) near[j++] = near[i];
        nnear = j;
        for (i = 0; i < nnear; i++) taken[nt++] = zrow(near[i]);
        taken[nt++] = zrow(ZF);
        for (i = j = 0; i < nfar; i++) if (zrow(far[i]) >= 0 && zrow(far[i]) <= 191) far[j++] = far[i];
        nfar = j;
        while (nfar && near_taken(zrow(far[nfar - 1]), taken, nt)) nfar--;
        lo = 0;
        while (lo < nfar && near_taken(zrow(far[lo]), taken, nt)) lo++;
        for (i = 0; i < nt; i++) rows[nr++] = taken[i];
        for (i = lo; i < nfar; i++) rows[nr++] = zrow(far[i]);
        qsort(rows, (size_t)nr, sizeof *rows, icmp);
        for (i = 1; i < nr; i++) if (rows[i] - rows[i - 1] < 2) return 2;
        TMTAB[8 * k + 0] = x0; TMTAB[8 * k + 1] = nx;
        TMTAB[8 * k + 2] = nfar > lo ? far[lo] : 0; TMTAB[8 * k + 3] = nfar - lo;
        TMTAB[8 * k + 4] = nnear ? near[0] : 0; TMTAB[8 * k + 5] = nnear;
        TMTAB[8 * k + 6] = 0; TMTAB[8 * k + 7] = 0;
    }
    return 0;
}

/* ------------------------------------------------------------------ figure */
typedef struct { int n, idx[4], bone; double nrm[3], rgb[3]; } face_t;
typedef struct { double (*v)[3]; int nv; face_t *f; int nf; } pose_t;

static void cross(const double a[3], const double b[3], double o[3])
{
    o[0] = a[1] * b[2] - a[2] * b[1]; o[1] = a[2] * b[0] - a[0] * b[2]; o[2] = a[0] * b[1] - a[1] * b[0];
}
static double dot(const double a[3], const double b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

/*
 * One pose centred on ctr (the pose's own bounding-box centre when ctr is NULL; the centre used is returned in
 * ctr_out): Newell normals of the faces, flipped with the winding when the signed volume is negative, normalised;
 * face colours.
 */
static int pose_build(const phd_t *p, int fidx, const double *ctr, double ctr_out[3], pose_t *o)
{
    phd_pose_t q;
    int i, k, c;
    double lo[3], hv[3], vol = 0;
    static unsigned char mask[65536];
    if (phd_lara(p, 0, fidx, &q)) return 1;
    for (c = 0; c < 3; c++) { lo[c] = hv[c] = q.v[0][c]; }
    for (i = 1; i < q.nv; i++)
        for (c = 0; c < 3; c++) { if (q.v[i][c] < lo[c]) lo[c] = q.v[i][c]; if (q.v[i][c] > hv[c]) hv[c] = q.v[i][c]; }
    for (c = 0; c < 3; c++) ctr_out[c] = ctr ? ctr[c] : (lo[c] + hv[c]) / 2;
    o->nv = q.nv; o->v = malloc(sizeof *o->v * (size_t)q.nv);
    o->nf = q.nf; o->f = malloc(sizeof *o->f * (size_t)q.nf);
    if (!o->v || !o->f) return 2;
    for (i = 0; i < q.nv; i++) for (c = 0; c < 3; c++) o->v[i][c] = q.v[i][c] - ctr_out[c];
    for (i = 0; i < q.nf; i++) {
        face_t *f = &o->f[i];
        double n[3] = { 0, 0, 0 }, t[3];
        f->n = q.f[i].n; f->bone = q.f[i].bone;
        for (k = 0; k < f->n; k++) f->idx[k] = q.f[i].idx[k];
        for (k = 0; k < f->n; k++) {
            cross(o->v[f->idx[k]], o->v[f->idx[(k + 1) % f->n]], t);
            n[0] = n[0] + t[0]; n[1] = n[1] + t[1]; n[2] = n[2] + t[2];
        }
        for (c = 0; c < 3; c++) f->nrm[c] = n[c];
        {
            double s = 0;
            for (k = 1; k < f->n - 1; k++) { cross(o->v[f->idx[k]], o->v[f->idx[k + 1]], t); s = s + dot(o->v[f->idx[0]], t); }
            vol = vol + s;
        }
    }
    for (i = 0; i < q.nf; i++) {
        face_t *f = &o->f[i];
        double nn;
        if (vol < 0) {
            for (k = 0; k < f->n / 2; k++) { int t = f->idx[k]; f->idx[k] = f->idx[f->n - 1 - k]; f->idx[f->n - 1 - k] = t; }
            for (c = 0; c < 3; c++) f->nrm[c] = -f->nrm[c];
        }
        nn = sqrt(dot(f->nrm, f->nrm));
        if (nn != 0) for (c = 0; c < 3; c++) f->nrm[c] = f->nrm[c] / nn;
        else { f->nrm[0] = 0; f->nrm[1] = 0; f->nrm[2] = 1.0; }
        if (q.f[i].tex) {
            int tile, uv[4][2], xy[4][2], x, y;
            long sum[3] = { 0, 0, 0 }, cnt = 0;
            const unsigned char *tp;
            phd_otex(p, q.f[i].t & 0x7FFF, &tile, uv);
            for (k = 0; k < f->n; k++) {
                int s = vol < 0 ? f->n - 1 - k : k;
                xy[k][0] = uv[s][0]; xy[k][1] = uv[s][1];
            }
            memset(mask, 0, sizeof mask);
            polyfill(mask, 256, 256, f->n, (const int (*)[2])xy, 1);
            if ((unsigned)tile >= p->ntiles) return 3;
            tp = p->buf + p->tiles + 65536u * (unsigned)tile;
            for (y = 0; y < 256; y++)
                for (x = 0; x < 256; x++)
                    if (mask[256 * y + x] && tp[256 * y + x]) {
                        for (c = 0; c < 3; c++) sum[c] += p->pal[tp[256 * y + x]][c];
                        cnt++;
                    }
            for (c = 0; c < 3; c++) f->rgb[c] = cnt ? (double)sum[c] / (double)cnt : 128.0;
        } else
            for (c = 0; c < 3; c++) f->rgb[c] = p->pal[q.f[i].t & 0xFF][c];
    }
    phd_pose_free(&q);
    return 0;
}

static double pairwise(const double *a, long n)   /* the summation order of an add reduction along a contiguous axis */
{
    long i;
    if (n < 8) {
        double r = 0.;
        for (i = 0; i < n; i++) r += a[i];
        return r;
    } else if (n <= 128) {
        double r[8], res;
        long j;
        for (j = 0; j < 8; j++) r[j] = a[j];
        for (i = 8; i < n - (n % 8); i += 8) for (j = 0; j < 8; j++) r[j] += a[i + j];
        res = ((r[0] + r[1]) + (r[2] + r[3])) + ((r[4] + r[5]) + (r[6] + r[7]));
        for (; i < n; i++) res += a[i];
        return res;
    } else {
        long n2 = n / 2;
        n2 -= n2 % 8;
        return pairwise(a, n2) + pairwise(a + n2, n - n2);
    }
}

static const face_t *sort_faces;
static int sum_cmp(const void *a, const void *b)
{
    int i = *(const int *)a, j = *(const int *)b;
    const double *x = sort_faces[i].rgb, *y = sort_faces[j].rgb;
    double sx = 0. + x[0] + x[1] + x[2], sy = 0. + y[0] + y[1] + y[2];
    return sx < sy ? -1 : sx > sy ? 1 : (i > j) - (i < j);
}

static int argmin3(const double rgb[3], double C[3][3])
{
    int k, best = 0;
    double bd = 0;
    for (k = 0; k < 3; k++) {
        double d0 = rgb[0] - C[k][0], d1 = rgb[1] - C[k][1], d2 = rgb[2] - C[k][2];
        double d = 0. + d0 * d0 + d1 * d1 + d2 * d2;
        if (k == 0 || d < bd) { bd = d; best = k; }
    }
    return best;
}

/* Three materials of pose 0: weighted k-means of the face colours; lab[i] = material of face i, mats in 3-bit RGB. */
static int materials(const pose_t *P, int *lab, int mats[3][3])
{
    int n = P->nf, i, k, c, it, *ord = malloc(sizeof *ord * (size_t)n);
    double C[3][3], *w = malloc(sizeof *w * (size_t)n), *ws = malloc(sizeof *ws * (size_t)n);
    if (!ord || !w || !ws) return 1;
    for (i = 0; i < n; i++) { ord[i] = i; w[i] = sqrt(dot(P->f[i].nrm, P->f[i].nrm)) + 1; }
    sort_faces = P->f;
    qsort(ord, (size_t)n, sizeof *ord, sum_cmp);
    for (c = 0; c < 3; c++) {
        C[0][c] = P->f[ord[n / 6]].rgb[c]; C[1][c] = P->f[ord[n / 2]].rgb[c]; C[2][c] = P->f[ord[5 * n / 6]].rgb[c];
    }
    for (it = 0; it < 30; it++) {
        for (i = 0; i < n; i++) lab[i] = argmin3(P->f[i].rgb, C);
        for (k = 0; k < 3; k++) {
            double num[3] = { 0, 0, 0 }, scl;
            long m = 0;
            for (i = 0; i < n; i++)
                if (lab[i] == k) {
                    for (c = 0; c < 3; c++) num[c] = num[c] + P->f[i].rgb[c] * w[i];
                    ws[m++] = w[i];
                }
            if (!m) continue;
            scl = 0. + pairwise(ws, m);
            for (c = 0; c < 3; c++) C[k][c] = num[c] / scl;
        }
    }
    for (k = 0; k < 3; k++)
        for (c = 0; c < 3; c++) { double v = pyround(C[k][c] * 7 / 255 * 1.25); mats[k][c] = v > 7 ? 7 : (int)v; }
    free(ord); free(w); free(ws);
    return 0;
}

/* ------------------------------------------------------------------ output */
static FILE *out_f;
static void wword(int v) { fprintf(out_f, "0x%04X", (unsigned)v & 0xFFFFu); }
static void table(const char *name, const int *v, int n, int per)
{
    int i, j;
    fprintf(out_f, "%s:\n", name);
    for (i = 0; i < n; i += per) {
        fputs("\tdw ", out_f);
        for (j = i; j < n && j < i + per; j++) { if (j > i) fputs(", ", out_f); wword(v[j]); }
        fputc('\n', out_f);
    }
}

typedef struct { int nv, nf, (*v)[3], (*fi)[4], (*nq)[3], *mm, cen[3]; char name[16]; } part_t;

static void help(void)
{
    printf("Usage: %s [OPTION]... LEVEL.PHD\n", cli_prog);
    printf("Read Lara's running animation (moveable 0, animation 0, frames 0, 2, .. 20)\n");
    printf("from the Tomb Raider (1996) PC level file LEVEL.PHD and write the figure,\n");
    printf("floor and table data of the SVP Lara cartridge: DIR/tables.inc (ssp16as\n");
    printf("source) and DIR/palette.h (CRAM words of palette 0).\n");
    printf("Default: DIR is the current directory.\n\n");
    printf("Options:\n");
    printf("  -o DIR         output directory, which must exist\n");
    printf("  -q             print nothing but errors\n");
    printf("  -h, --help     display this help and exit\n");
    printf("  -V, --version  output version information and exit\n\n");
    printf("Standard output receives one result line (parts, vertices, faces, data\n");
    printf("words); diagnostics go to standard error.\n\n");
    printf("Exit status:\n");
    printf("  0  success\n  1  invalid command line\n  2  LEVEL.PHD cannot be read or is not a\n");
    printf("     version 0x20 level\n  3  an output file cannot be written\n");
    printf("  4  the level data do not fit the cartridge's limits\n\n");
    printf("Report bugs to: mike@epromfoundry.com\n");
}

int main(int argc, char **argv)
{
    const char *dir = ".", *why;
    char path[4096];
    int ch, quiet = 0, i, j, k, c, b, q, *lab, mats[3][3], pal[16], np = 0, LUT[32], CLT[MAXZ], FBAND[2];
    int nparts = 0, wf, wh, nverts = 0, nfaces = 0, fig_faces = 0, *VERTS = NULL, nVERTS = 0, *FACES = NULL, nFACES = 0;
    int (*PREC)[7], ndyn = 0;
    double ctr[3], lo[3], hv[3], off[3], sc, ysh = 0;
    phd_t p;
    pose_t P[NPOSE];
    part_t *parts;
    cli_begin(argc, argv, "mkmesh", help,
              "Polygon scan conversion from Pillow 11.3.0 (MIT-CMU licence, notice in polyfill.c).");
    opterr = 0;
    while ((ch = getopt(argc, argv, ":o:qhV")) != -1) {
        switch (ch) {
        case 'o': dir = optarg; break;
        case 'q': quiet = 1; break;
        case 'h': cli_help(); break;
        case 'V': cli_version(); break;
        case ':': cli_bad_option(optopt, 1); break;
        default: cli_bad_option(optopt, 0); break;
        }
    }
    if (argc - optind < 1) cli_usage("missing operand");
    if (argc - optind > 1) cli_usage("extra operand '%s'", argv[optind + 1]);
    if (phd_load(&p, argv[optind], &why)) cli_error(2, "%s: %s", argv[optind], why);
    tables_init();

    /* poses: centre and scale of pose 0 for all */
    for (q = 0; q < NPOSE; q++) {
        if (pose_build(&p, 2 * q, q ? ctr : NULL, ctr, &P[q])) cli_error(2, "%s: pose of frame %d cannot be built", argv[optind], 2 * q);
        if (q == 0) {
            for (c = 0; c < 3; c++) { lo[c] = hv[c] = P[0].v[0][c]; }
            for (i = 1; i < P[0].nv; i++)
                for (c = 0; c < 3; c++) { if (P[0].v[i][c] < lo[c]) lo[c] = P[0].v[i][c]; if (P[0].v[i][c] > hv[c]) hv[c] = P[0].v[i][c]; }
            sc = 640.0 / (hv[1] - lo[1]);
            off[0] = (lo[0] + hv[0]) / 2; off[1] = 0; off[2] = (lo[2] + hv[2]) / 2;
            for (i = 0; i < P[0].nv; i++) { double y = (P[0].v[i][1] - off[1]) * sc; if (i == 0 || y > ysh) ysh = y; }
            ysh = 315 - ysh;
        }
        for (i = 0; i < P[q].nv; i++) {
            for (c = 0; c < 3; c++) P[q].v[i][c] = (P[q].v[i][c] - off[c]) * sc;
            P[q].v[i][1] = P[q].v[i][1] + ysh;
        }
        if (P[q].nf != P[0].nf) cli_error(4, "pose %d: %d faces, pose 0 has %d", q, P[q].nf, P[0].nf);
    }
    lab = malloc(sizeof *lab * (size_t)P[0].nf);
    if (!lab || materials(&P[0], lab, mats)) cli_error(4, "out of memory");

    /* parts: one a mesh (bone), vertices in ascending index order, faces in level order */
    parts = calloc((size_t)NPOSE * MAXB, sizeof *parts);
    PREC = calloc((size_t)NPOSE * MAXB, sizeof *PREC);
    if (!parts || !PREC) cli_error(4, "out of memory");
    for (q = 0; q < NPOSE; q++) {
        int nb = 0;
        int *remap = malloc(sizeof *remap * (size_t)P[q].nv);
        if (!remap) cli_error(4, "out of memory");
        for (b = 0; b < MAXB; b++) {
            part_t *pt = &parts[nparts];
            int nf = 0, nv = 0;
            for (i = 0; i < P[q].nf; i++) if (P[q].f[i].bone == b) nf++;
            if (!nf) continue;
            for (i = 0; i < P[q].nv; i++) remap[i] = -1;
            for (i = 0; i < P[q].nf; i++)
                if (P[q].f[i].bone == b) for (k = 0; k < P[q].f[i].n; k++) remap[P[q].f[i].idx[k]] = 0;
            for (i = 0; i < P[q].nv; i++) if (remap[i] == 0) remap[i] = nv++;
            if (nv > 80) cli_error(4, "mesh%d: %d vertices, more than 80", b, nv);
            if (nf > 256) cli_error(4, "mesh%d: %d faces, more than 256", b, nf);
            pt->nv = nv; pt->nf = nf;
            pt->v = malloc(sizeof *pt->v * (size_t)nv); pt->fi = malloc(sizeof *pt->fi * (size_t)nf);
            pt->nq = malloc(sizeof *pt->nq * (size_t)nf); pt->mm = malloc(sizeof *pt->mm * (size_t)nf);
            if (!pt->v || !pt->fi || !pt->nq || !pt->mm) cli_error(4, "out of memory");
            snprintf(pt->name, sizeof pt->name, "mesh%d", b);
            for (i = 0; i < P[q].nv; i++)
                if (remap[i] >= 0) for (c = 0; c < 3; c++) pt->v[remap[i]][c] = (int)pyround(P[q].v[i][c]);
            for (c = 0; c < 3; c++) {
                double s = 0;
                for (i = 0; i < nv; i++) s = s + (double)pt->v[i][c];
                pt->cen[c] = (int)pyround(s / nv);
            }
            for (i = j = 0; i < P[q].nf; i++) {
                const face_t *f = &P[q].f[i];
                double pv[4][3], n[3] = { 0, 0, 0 }, t[3], nn;
                if (f->bone != b) continue;
                for (k = 0; k < f->n; k++) { pt->fi[j][k] = remap[f->idx[k]]; for (c = 0; c < 3; c++) pv[k][c] = pt->v[pt->fi[j][k]][c]; }
                if (f->n == 3) pt->fi[j][3] = pt->fi[j][2];
                for (k = 0; k < f->n; k++) { cross(pv[k], pv[(k + 1) % f->n], t); for (c = 0; c < 3; c++) n[c] = n[c] + t[c]; }
                nn = sqrt(dot(n, n));
                for (c = 0; c < 3; c++) pt->nq[j][c] = q15(n[c] / nn);
                pt->mm[j] = lab[i];                     /* the material of the same face of pose 0 */
                j++;
            }
            nparts++; nb++;
        }
        if (q == 0) ndyn = nb;
        else if (nb != ndyn) cli_error(4, "pose %d: %d parts, pose 0 has %d", q, nb, ndyn);
        free(remap);
    }
    for (i = 0; i < ndyn; i++) fig_faces += parts[i].nf;

    room_size(&wf, &wh);
    switch (treadmill()) {
    case 1: cli_error(4, "floor tables larger than %d entries", MAXZ); break;
    case 2: cli_error(4, "two floor cross-lines closer than 2 rows"); break;
    default: break;
    }

    /* palette: background, 3 materials x 4 shades, floor, horizon, fill */
    pal[np++] = cram(BG[0], BG[1], BG[2]);
    for (k = 0; k < 3; k++)
        for (i = 0; i < NSH; i++) {
            double f = AMB + (1 - AMB) * (i + 1) / NSH;
            int v[3];
            for (c = 0; c < 3; c++) { double r = pyround(mats[k][c] * f); v[c] = r > 7 ? 7 : (int)r; }
            pal[np++] = cram(v[0], v[1], v[2]);
        }
    pal[np++] = cram(GREEN[0], GREEN[1], GREEN[2]);             /* 13: floor */
    pal[np++] = cram(HOR[0], HOR[1], HOR[2]);                   /* 14: horizon */
    while (np < 16) pal[np++] = cram(0, 2, 1);
    for (k = 0; k < 3; k++) for (i = 0; i < 8; i++) LUT[8 * k + i] = (1 + k * NSH + (i * NSH) / 8) * 0x1111;
    for (i = 24; i < 32; i++) LUT[i] = 13 * 0x1111;
    for (i = 0; i < nzb; i++) CLT[i] = 13 * 0x1111;
    FBAND[0] = 13 * 0x1111; FBAND[1] = 0x7FFF;

    for (i = 0; i < nparts; i++) {
        part_t *pt = &parts[i];
        PREC[i][0] = nVERTS; PREC[i][1] = pt->nv; PREC[i][2] = nFACES; PREC[i][3] = pt->nf;
        PREC[i][4] = pt->cen[0]; PREC[i][5] = pt->cen[1]; PREC[i][6] = pt->cen[2];
        VERTS = realloc(VERTS, sizeof *VERTS * (size_t)(nVERTS + 3 * pt->nv));
        FACES = realloc(FACES, sizeof *FACES * (size_t)(nFACES + 8 * pt->nf));
        if (!VERTS || !FACES) cli_error(4, "out of memory");
        for (j = 0; j < pt->nv; j++) for (c = 0; c < 3; c++) VERTS[nVERTS++] = pt->v[j][c];
        for (j = 0; j < pt->nf; j++) {
            for (k = 0; k < 4; k++) FACES[nFACES++] = 2 * pt->fi[j][k];
            for (c = 0; c < 3; c++) FACES[nFACES++] = pt->nq[j][c];
            FACES[nFACES++] = pt->mm[j] * 8;
        }
        nverts += pt->nv; nfaces += pt->nf;
    }

    snprintf(path, sizeof path, "%s/tables.inc", dir);
    out_f = fopen(path, "w");
    if (!out_f) cli_error(3, "%s: %s", path, strerror(errno));
    fprintf(out_f, "; generated by mkmesh -- do not edit\n");
    fprintf(out_f, "NPART equ %d\nNSTATIC equ %d\nNDYN equ %d\nCAM_D equ %d\nSCR_CY equ %d\nTILT_C equ ", nparts, 0, ndyn,
            D_CAM, CY);
    wword(CT); fputs("\nTILT_S equ ", out_f); wword(ST); fputc('\n', out_f);
    fprintf(out_f, "NPOSE equ %d\nPOSEBIG equ %d\n", NPOSE, NPOSE * 64);
    fputs("LIGHT_X equ ", out_f); wword(LQ[0]); fputs("\nLIGHT_Y equ ", out_f); wword(LQ[1]);
    fputs("\nLIGHT_Z equ ", out_f); wword(LQ[2]); fputc('\n', out_f);
    table("SIN", SIN, 256, 8); table("RECIP", RECIP, 1024, 8); table("LUT", LUT, 32, 8);
    fprintf(out_f, "TREAD equ 1\nTM_HF equ %d\nTM_FY equ %d\nTM_ZF equ ", HWT[0], FLOOR_Y);
    wword(ZF);
    fprintf(out_f, "\nTM_CELL equ %d\nTM_HOR equ %d\n", TM_CELL, 1);
    table("TMTAB", TMTAB, 512, 8); table("HWT", HWT, nzb, 8); table("THK", THK, nzb, 8);
    table("XWT", XWT, nzb, 8); table("ZCT", ZCT, nzct, 8); table("CLT", CLT, nzb, 8); table("FBAND", FBAND, 2, 2);
    fprintf(out_f, "HORW equ 0x%04X\n", 14 * 0x1111);
    fprintf(out_f, "FLOORW equ 0x%04X\n", (unsigned)LUT[24]);
    fputs("POSEBASE:\n", out_f);
    for (q = 0; q < NPOSE; q++) fprintf(out_f, "\tdw PARTS + %d\n", 8 * ndyn * q);
    fputs("PARTS:\n", out_f);
    for (i = 0; i < nparts; i++) {
        fprintf(out_f, "\tdw VERTS + %d, %d, FACES + %d, %d, ", PREC[i][0], PREC[i][1] - 1, PREC[i][2], PREC[i][3] - 1);
        wword(PREC[i][4]); fputs(", ", out_f); wword(PREC[i][5]); fputs(", ", out_f); wword(PREC[i][6]);
        fputs(", 0\n", out_f);
    }
    table("VERTS", VERTS, nVERTS, 3);
    table("FACES", FACES, nFACES, 8);
    if (ferror(out_f) || fclose(out_f)) cli_error(3, "%s: write error", path);

    snprintf(path, sizeof path, "%s/palette.h", dir);
    out_f = fopen(path, "w");
    if (!out_f) cli_error(3, "%s: %s", path, strerror(errno));
    fprintf(out_f, "/* generated by mkmesh -- palette 0, CRAM words */\n");
    fprintf(out_f, "static const unsigned short palette0[16] = {\n    ");
    for (i = 0; i < 16; i++) fprintf(out_f, "%s0x%04X", i ? ", " : "", (unsigned)pal[i]);
    fprintf(out_f, "\n};\n");
    if (ferror(out_f) || fclose(out_f)) cli_error(3, "%s: write error", path);

    if (!quiet)
        printf("%s: parts %d (static %d), vertices %d, faces %d (figure %d), floor half width %d, wall height %d, "
               "data words %d\n", dir, nparts, 0, nverts, nfaces, fig_faces, wf, wh, nVERTS + nFACES + 8 * nparts);
    return 0;
}
