/*
 * model.c -- bit-exact model of the SSP renderer of the SVP Lara cartridge (cart/mesh.s), see model.h.
 * Project svp-lara-cart, Mike Wolak, EPROM Foundry Inc.
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Arithmetic as the SSP performs it: P = 2 X Y (signed 16 x 16), A 32-bit; hi(v) is bits 31..16, sign-extended.
 *   transform(c, s): xv = hi(2 x c + 2 z s), z2 = hi(-2 x s + 2 z c); yt = hi(2 y ct - 2 z2 st),
 *                    zt = hi(2 y st + 2 z2 ct)  (ct, st: TILT_C, TILT_S)
 *   project:         r = RECIP[(CAM_D - zt) >> 4]; sx = 128 - hi(2 xv r), sy = SCR_CY + hi(2 yt r)
 * Frame k: a = 4k & 255, c = SIN[a + 64], s = SIN[a].  Static parts (NSTATIC) at angle 0 in table order; the floor
 * (TMTAB row k & 63); then the parts of pose (k & 0x7FFF) mod NPOSE, ordered by the zt of their transformed centre
 * ascending (far first), ties by part index.
 * Face: vertices 0..3 (a triangle repeats vertex 2); culled when (x2 - x0)(y3 - y1) - (x3 - x1)(y2 - y0) >= 0;
 * d = hi(2 nxv LIGHT_X + 2 nyt LIGHT_Y + 2 nzt LIGHT_Z) of the transformed normal; colour =
 * LUT[material x 8 + max(0, d >> 12)] & 15; triangles (0, 1, 2) and, unless vertex 3 projects onto vertex 2,
 * (0, 2, 3).  Triangle: pixel centres (2x + 1, 2y + 1) against the doubled edge functions, top-left fill rule, rows
 * clipped to 0..191.
 * Floor: horizon (TM_HOR) and cross-lines one row each from the projection of (XWT, TM_FY, z) to that of (-XWT, TM_FY,
 * z), colour CLT[(z - TM_ZF) >> 5]; front-to-back lines one pixel a row from (x, TM_FY, TM_ZF) to (x, TM_FY,
 * ZCT[|x| >> 5]) by the left-edge stepping of the triangle filler, colours by FBAND runs from the top row.
 */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "model.h"

#define RSH 4                                     /* RECIP index shift (cart/mesh.s) */
#define TM_SH 5                                   /* floor table index shift (cart/mesh.s) */

static int add_sym(mtab_t *t, const char *name, long v)
{
    t->sym = realloc(t->sym, sizeof *t->sym * (size_t)(t->nsym + 1));
    t->val = realloc(t->val, sizeof *t->val * (size_t)(t->nsym + 1));
    if (!t->sym || !t->val) return 1;
    snprintf(t->sym[t->nsym], sizeof t->sym[0], "%s", name);
    t->val[t->nsym++] = v;
    return 0;
}

static int add_tab(mtab_t *t, const char *name)
{
    t->tab = realloc(t->tab, sizeof *t->tab * (size_t)(t->ntab + 1));
    t->tstart = realloc(t->tstart, sizeof *t->tstart * (size_t)(t->ntab + 1));
    t->tlen = realloc(t->tlen, sizeof *t->tlen * (size_t)(t->ntab + 1));
    if (!t->tab || !t->tstart || !t->tlen) return 1;
    snprintf(t->tab[t->ntab], sizeof t->tab[0], "%s", name);
    t->tstart[t->ntab] = t->nw; t->tlen[t->ntab++] = 0;
    return 0;
}

static int parse_num(const char *s, long *v)
{
    char *e;
    while (isspace((unsigned char)*s)) s++;
    *v = strtol(s, &e, 0);
    if (e == s) return 1;
    while (isspace((unsigned char)*e)) e++;
    return *e != 0;
}

int mtab_load(mtab_t *t, const char *path, const char **why)
{
    char line[1024], *c;
    FILE *f = fopen(path, "r");
    memset(t, 0, sizeof *t);
    *why = "cannot be opened";
    if (!f) return 1;
    *why = "not a table file of mkmesh";
    while (fgets(line, sizeof line, f)) {
        char name[64];
        long v;
        if ((c = strchr(line, ';'))) *c = 0;
        if ((c = strchr(line, '\n'))) *c = 0;
        if (strstr(line, " equ ") && sscanf(line, " %63[A-Za-z0-9_]", name) == 1) {
            if (parse_num(strstr(line, " equ ") + 5, &v) || add_sym(t, name, v)) { fclose(f); return 1; }
        } else if (sscanf(line, " %63[A-Za-z0-9_]:", name) == 1 && strchr(line, ':')) {
            if (add_tab(t, name)) { fclose(f); return 1; }
        } else if (sscanf(line, " dw %c", name) == 1) {
            char *s = strstr(line, "dw") + 2, *tok;
            if (!t->ntab) { fclose(f); return 1; }
            for (tok = strtok(s, ","); tok; tok = strtok(NULL, ",")) {
                char *plus = strchr(tok, '+');
                if (parse_num(plus ? plus + 1 : tok, &v)) { fclose(f); return 1; }
                t->w = realloc(t->w, sizeof *t->w * (size_t)(t->nw + 1));
                if (!t->w) { fclose(f); return 1; }
                t->w[t->nw++] = (int)v;
                t->tlen[t->ntab - 1]++;
            }
        }
    }
    fclose(f);
    return 0;
}

int mpal_load(uint16_t pal[16], const char *path, const char **why)
{
    char buf[4096], *s;
    size_t n;
    int i;
    FILE *f = fopen(path, "r");
    *why = "cannot be opened";
    if (!f) return 1;
    n = fread(buf, 1, sizeof buf - 1, f);
    fclose(f);
    buf[n] = 0;
    *why = "no palette0[16] initialiser";
    s = strstr(buf, "palette0[16]");
    if (!s || !(s = strchr(s, '{'))) return 1;
    s++;
    for (i = 0; i < 16; i++) {
        char *e;
        long v = strtol(s, &e, 0);
        if (e == s) return 1;
        pal[i] = (uint16_t)v;
        s = e;
        while (*s == ',' || isspace((unsigned char)*s)) s++;
    }
    return 0;
}

static long sym(const mtab_t *t, const char *name, int *ok)
{
    int i;
    for (i = 0; i < t->nsym; i++) if (!strcmp(t->sym[i], name)) return t->val[i];
    *ok = 0;
    return 0;
}
static const int *tab(const mtab_t *t, const char *name, int *len)
{
    int i;
    for (i = 0; i < t->ntab; i++) if (!strcmp(t->tab[i], name)) { if (len) *len = t->tlen[i]; return t->w + t->tstart[i]; }
    return NULL;
}
static int s16(long v) { return (int)(int16_t)(uint16_t)(v & 0xFFFF); }

const char *model_check(const mtab_t *t)
{
    static const char *syms[] = { "NSTATIC", "NDYN", "NPOSE", "CAM_D", "SCR_CY", "TILT_C", "TILT_S", "LIGHT_X",
                                  "LIGHT_Y", "LIGHT_Z", "TREAD", "TM_FY", "TM_ZF", "TM_CELL", "TM_HOR", NULL };
    static const char *tabs[] = { "SIN", "RECIP", "LUT", "TMTAB", "XWT", "ZCT", "CLT", "FBAND", "POSEBASE", "PARTS",
                                  "VERTS", "FACES", NULL };
    int i, ok = 1;
    for (i = 0; syms[i]; i++) { sym(t, syms[i], &ok); if (!ok) return syms[i]; }
    for (i = 0; tabs[i]; i++) if (!tab(t, tabs[i], NULL)) return tabs[i];
    return NULL;
}

/* ------------------------------------------------------------------ arithmetic */
typedef struct {
    const int *SIN, *RECIP, *LUT, *TMTAB, *XWT, *ZCT, *CLT, *FBAND, *POSEBASE, *PARTS, *VERTS, *FACES;
    int nfband;
    int nstatic, ndyn, npose, D, CY, ct, st, L[3], tread, FY, ZF, CELL, HOR;
    uint8_t (*fb)[MW];
    int nfront, ntri;
    const char *err;
} ctx_t;

static int32_t hi(int64_t acc)
{
    int32_t v = (int32_t)((uint32_t)(acc & 0xFFFFFFFF) >> 16);
    return v & 0x8000 ? v - 0x10000 : v;
}

static void transform(const ctx_t *m, int c, int s, int64_t x, int64_t y, int64_t z, int32_t o[3])
{
    int32_t z2 = hi(-2 * x * s + 2 * z * c);
    o[0] = hi(2 * x * c + 2 * z * s);
    o[1] = hi(2 * y * m->ct - 2 * (int64_t)z2 * m->st);
    o[2] = hi(2 * y * m->st + 2 * (int64_t)z2 * m->ct);
}

static void proj(const ctx_t *m, int c, int s, int x, int y, int z, int *sx, int *sy)
{
    int32_t t[3];
    int r;
    transform(m, c, s, x, y, z, t);
    r = m->RECIP[(m->D - t[2]) >> RSH];
    *sx = 128 - hi(2 * (int64_t)t[0] * r);
    *sy = m->CY + hi(2 * (int64_t)t[1] * r);
}

static int tri_fill(ctx_t *m, int x0, int x1, int x2, int y0, int y1, int y2, int col)
{
    int area = (x1 - x0) * (y2 - y0) - (y1 - y0) * (x2 - x0), minx, maxx, miny, maxy, px, py, ei;
    int ex[3][2], ey[3][2];
    if (area == 0) return 0;
    if (x0 < 0 || x1 < 0 || x2 < 0 || x0 > 255 || x1 > 255 || x2 > 255) {
        m->err = "a triangle vertex outside x 0..255 (the cartridge's 8-bit edge registers)";
        return 0;
    }
    if (area < 0) { int t = x1; x1 = x2; x2 = t; t = y1; y1 = y2; y2 = t; }
    minx = x0 < x1 ? (x0 < x2 ? x0 : x2) : (x1 < x2 ? x1 : x2);
    maxx = x0 > x1 ? (x0 > x2 ? x0 : x2) : (x1 > x2 ? x1 : x2);
    miny = y0 < y1 ? (y0 < y2 ? y0 : y2) : (y1 < y2 ? y1 : y2);
    maxy = y0 > y1 ? (y0 > y2 ? y0 : y2) : (y1 > y2 ? y1 : y2);
    if (miny < 0) miny = 0;
    if (maxy > MH - 1) maxy = MH - 1;
    if (miny > maxy) return 1;
    ex[0][0] = x0; ey[0][0] = y0; ex[0][1] = x1; ey[0][1] = y1;
    ex[1][0] = x1; ey[1][0] = y1; ex[1][1] = x2; ey[1][1] = y2;
    ex[2][0] = x2; ey[2][0] = y2; ex[2][1] = x0; ey[2][1] = y0;
    for (py = miny; py <= maxy; py++)
        for (px = minx; px <= maxx; px++) {
            int in = 1;
            for (ei = 0; ei < 3 && in; ei++) {
                int dx = ex[ei][1] - ex[ei][0], dy = ey[ei][1] - ey[ei][0];
                long e = (long)dx * (2 * py + 1 - 2 * ey[ei][0]) - (long)dy * (2 * px + 1 - 2 * ex[ei][0]);
                int tl = dy < 0 || (dy == 0 && dx > 0);
                in = e > 0 || (e == 0 && tl);
            }
            if (in) m->fb[py][px] = (uint8_t)col;
        }
    return 1;
}

static void draw_part(ctx_t *m, const int *rec, int c, int s)
{
    int nv = rec[1] + 1, nf = rec[3] + 1, sx[256], sy[256], i, j;
    const int *V = m->VERTS + rec[0], *F = m->FACES + rec[2];
    for (i = 0; i < nv && i < 256; i++) proj(m, c, s, s16(V[3 * i]), s16(V[3 * i + 1]), s16(V[3 * i + 2]), &sx[i], &sy[i]);
    for (j = 0; j < nf; j++) {
        const int *f = F + 8 * j;
        int xs[4], ys[4], k, a2, lev;
        int32_t n[3], d;
        for (k = 0; k < 4; k++) { xs[k] = sx[(f[k] & 0xFFFF) / 2]; ys[k] = sy[(f[k] & 0xFFFF) / 2]; }
        a2 = (xs[2] - xs[0]) * (ys[3] - ys[1]) - (xs[3] - xs[1]) * (ys[2] - ys[0]);
        if (a2 >= 0) continue;
        m->nfront++;
        transform(m, c, s, s16(f[4]), s16(f[5]), s16(f[6]), n);
        d = hi(2 * (int64_t)n[0] * m->L[0] + 2 * (int64_t)n[1] * m->L[1] + 2 * (int64_t)n[2] * m->L[2]);
        lev = d < 0 ? 0 : d >> 12;
        k = m->LUT[(f[7] & 0xFFFF) / 8 * 8 + lev] & 15;
        m->ntri += tri_fill(m, xs[0], xs[1], xs[2], ys[0], ys[1], ys[2], k);
        if (xs[3] != xs[2] || ys[3] != ys[2]) m->ntri += tri_fill(m, xs[0], xs[2], xs[3], ys[0], ys[2], ys[3], k);
    }
}

static int edge_line(ctx_t *m, int ux, int uy, int lx, int ly)
{
    int runs[MH + 1], nr = 0, b, h = ly - uy, w = lx - ux, sl, rl, e, x, y;
    for (b = 0; 2 * b + 1 < m->nfband; b++) {
        int r = m->FBAND[2 * b + 1] & 0xFFFF, need = ly - uy - nr, k;
        if (need < 0) need = 0;
        if (r > need) r = need;
        for (k = 0; k < r && nr <= MH; k++) runs[nr++] = m->FBAND[2 * b] & 15;
    }
    sl = 2 * h; rl = -2 * w; e = h + w; x = ux;
    for (y = uy; y < ly; y++) {
        int a = e + rl;
        if (a < 0) { do { a += sl; x++; } while (a < 0); }
        else while (a - sl >= 0) { a -= sl; x--; }
        e = a;
        if (y < 0 || y >= MH || x < 0 || x >= MW || y - uy >= nr) { m->err = "a floor line outside the frame"; return 1; }
        m->fb[y][x] = (uint8_t)runs[y - uy];
    }
    return 1;
}

static int zline(ctx_t *m, int c, int s, int z)
{
    int i = (z - m->ZF) >> TM_SH, w = s16(m->XWT[i]), col = m->CLT[i] & 15, xr, y, xl, y2;
    proj(m, c, s, -w, m->FY, z, &xr, &y);
    proj(m, c, s, w, m->FY, z, &xl, &y2);
    if (y != y2 || xl < 0 || xl > xr || xr > 255) { m->err = "a floor cross-line not on one row inside x 0..255"; return 1; }
    if (y >= 0 && y < MH) memset(&m->fb[y][xl], col, (size_t)(xr - xl + 1));
    return 1;
}

static int treadmill(ctx_t *m, unsigned k, int c, int s)
{
    const int *T = m->TMTAB + 8 * (k & 63);
    int x0 = s16(T[0]), nx = s16(T[1]), zf0 = s16(T[2]), nzf = s16(T[3]), zn0 = s16(T[4]), nzn = s16(T[5]), n = 0, i;
    if (m->HOR) n += zline(m, c, s, m->ZF);
    for (i = 0; i < nx; i++) {
        int x = x0 + i * m->CELL, zc = s16(m->ZCT[abs(x) >> TM_SH]), ux, uy, lx, ly;
        proj(m, c, s, x, m->FY, m->ZF, &ux, &uy);
        proj(m, c, s, x, m->FY, zc, &lx, &ly);
        n += edge_line(m, ux, uy, lx, ly);
    }
    for (i = 0; i < nzf; i++) n += zline(m, c, s, zf0 + 2 * i * m->CELL);
    for (i = 0; i < nzn; i++) n += zline(m, c, s, zn0 + i * m->CELL);
    return n;
}

int model_frame(const mtab_t *t, unsigned k, uint8_t fb[MH][MW], int *front, int *tris, const char **why)
{
    ctx_t m;
    int ok = 1, a = (int)((4 * k) & 255), c, s, i, j, keys[64], order[64], q;
    memset(&m, 0, sizeof m);
    m.SIN = tab(t, "SIN", NULL); m.RECIP = tab(t, "RECIP", NULL); m.LUT = tab(t, "LUT", NULL);
    m.TMTAB = tab(t, "TMTAB", NULL); m.XWT = tab(t, "XWT", NULL); m.ZCT = tab(t, "ZCT", NULL);
    m.CLT = tab(t, "CLT", NULL); m.FBAND = tab(t, "FBAND", &m.nfband); m.POSEBASE = tab(t, "POSEBASE", NULL);
    m.PARTS = tab(t, "PARTS", NULL); m.VERTS = tab(t, "VERTS", NULL); m.FACES = tab(t, "FACES", NULL);
    m.nstatic = (int)sym(t, "NSTATIC", &ok); m.ndyn = (int)sym(t, "NDYN", &ok); m.npose = (int)sym(t, "NPOSE", &ok);
    m.D = (int)sym(t, "CAM_D", &ok); m.CY = (int)sym(t, "SCR_CY", &ok);
    m.ct = s16(sym(t, "TILT_C", &ok)); m.st = s16(sym(t, "TILT_S", &ok));
    m.L[0] = s16(sym(t, "LIGHT_X", &ok)); m.L[1] = s16(sym(t, "LIGHT_Y", &ok)); m.L[2] = s16(sym(t, "LIGHT_Z", &ok));
    m.tread = (int)sym(t, "TREAD", &ok); m.FY = s16(sym(t, "TM_FY", &ok)); m.ZF = s16(sym(t, "TM_ZF", &ok));
    m.CELL = (int)sym(t, "TM_CELL", &ok); m.HOR = (int)sym(t, "TM_HOR", &ok);
    m.fb = fb;
    memset(fb, 0, (size_t)MH * MW);
    for (i = 0; i < m.nstatic; i++) draw_part(&m, m.PARTS + 8 * i, s16(m.SIN[64]), s16(m.SIN[0]));
    if (m.tread) m.ntri += treadmill(&m, k, s16(m.SIN[64]), s16(m.SIN[0]));
    s = s16(m.SIN[a]); c = s16(m.SIN[(a + 64) & 255]);
    q = (int)((k & 0x7FFF) % (unsigned)m.npose);
    if (m.ndyn > 64) { *why = "more than 64 parts a pose"; return 1; }
    {
        const int *base = m.PARTS + m.POSEBASE[q];
        for (i = 0; i < m.ndyn; i++) {
            int32_t o[3];
            const int *rec = base + 8 * i;
            transform(&m, c, s, s16(rec[4]), s16(rec[5]), s16(rec[6]), o);
            keys[i] = o[2]; order[i] = i;
        }
        for (i = 1; i < m.ndyn; i++)                 /* insertion sort by (key, index): stable */
            for (j = i; j > 0 && keys[order[j - 1]] > keys[order[j]]; j--) { int tt = order[j]; order[j] = order[j - 1]; order[j - 1] = tt; }
        for (i = 0; i < m.ndyn; i++) draw_part(&m, base + 8 * order[i], c, s);
    }
    *front = m.nfront; *tris = m.ntri;
    if (m.err) { *why = m.err; return 1; }
    return 0;
}

void model_pack(uint8_t fb[MH][MW], uint8_t out[MFRAME])
{
    int y, x;
    for (y = 0; y < MH; y++) for (x = 0; x < MROW; x++) out[y * MROW + x] = (uint8_t)(fb[y][2 * x] << 4 | fb[y][2 * x + 1]);
}
