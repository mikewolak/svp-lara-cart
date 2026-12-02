/*
 * polyfill.c -- scan conversion of a filled polygon with integer vertices into an 8-bit image: the edge list and
 * scan-line algorithm of Pillow 11.3.0 (src/libImaging/Draw.c: add_edge, polygon_generic without alpha, hline8,
 * the edge list of ImagingDrawPolygon with fill), ported to C99.  mkmesh uses it to select the texels of a face's
 * texture-page polygon; the selection equals Pillow's ImageDraw.polygon(xy, fill=1, outline=1) on an "L" image.
 *
 * Pillow: Copyright (c) 1997-2011 by Secret Labs AB, Copyright (c) 1995-2011 by Fredrik Lundh and contributors,
 * Copyright (c) 2010 by Jeffrey A. Clark and contributors.  Licence of this file's algorithm (MIT-CMU):
 *
 *   Permission to use, copy, modify and distribute this software and its documentation for any purpose and without
 *   fee is hereby granted, provided that the above copyright notice appears in all copies, and that both that
 *   copyright notice and this permission notice appear in supporting documentation, and that the name of Secret Labs
 *   AB or the author not be used in advertising or publicity pertaining to distribution of the software without
 *   specific, written prior permission.
 *
 *   SECRET LABS AB AND THE AUTHOR DISCLAIMS ALL WARRANTIES WITH REGARD TO THIS SOFTWARE, INCLUDING ALL IMPLIED
 *   WARRANTIES OF MERCHANTABILITY AND FITNESS.  IN NO EVENT SHALL SECRET LABS AB OR THE AUTHOR BE LIABLE FOR ANY
 *   SPECIAL, INDIRECT OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS,
 *   WHETHER IN AN ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF OR IN CONNECTION WITH THE
 *   USE OR PERFORMANCE OF THIS SOFTWARE.
 *
 * C99 port and the mask interface: project svp-lara-cart, Mike Wolak, EPROM Foundry Inc.
 *
 * Arithmetic: the scan-line intersection x is single precision, (y - y0) * dx + x0; ROUND_UP and ROUND_DOWN round
 * half away from and towards zero.  For the texture polygons of the level file the selection is the same with and
 * without a fused multiply-add in that expression.
 */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "polyfill.h"

#define ROUND_UP(f) ((int)((f) >= 0.0 ? floor((f) + 0.5F) : -floor(fabs(f) + 0.5F)))
#define ROUND_DOWN(f) ((int)((f) >= 0.0 ? ceil((f) - 0.5F) : -ceil(fabs(f) - 0.5F)))

typedef struct { int d; int x0, y0; int xmin, ymin, xmax, ymax; float dx; } edge_t;

static float xat(int y, const edge_t *e)
{
    return (float)(y - e->y0) * e->dx + (float)e->x0;
}

static void hline(unsigned char *im, int w, int h, int x0, int y0, int x1, int ink)
{
    if (y0 >= 0 && y0 < h) {
        if (x0 < 0) x0 = 0; else if (x0 >= w) return;
        if (x1 < 0) return; else if (x1 >= w) x1 = w - 1;
        if (x0 <= x1) memset(im + (size_t)y0 * (size_t)w + (size_t)x0, ink, (size_t)(x1 - x0 + 1));
    }
}

static int x_cmp(const void *a, const void *b)
{
    float diff = *(const float *)a - *(const float *)b;
    return diff < 0 ? -1 : diff > 0 ? 1 : 0;
}

static void add_edge(edge_t *e, int x0, int y0, int x1, int y1)
{
    if (x0 <= x1) e->xmin = x0, e->xmax = x1; else e->xmin = x1, e->xmax = x0;
    if (y0 <= y1) e->ymin = y0, e->ymax = y1; else e->ymin = y1, e->ymax = y0;
    if (y0 == y1) { e->d = 0; e->dx = 0.0f; }
    else { e->dx = ((float)(x1 - x0)) / (float)(y1 - y0); e->d = y0 == e->ymin ? 1 : -1; }
    e->x0 = x0; e->y0 = y0;
}

static void polygon_generic(unsigned char *im, int w, int h, int n, edge_t *e, int ink)
{
    edge_t *tab[16];
    float xx[32], alx, alo;
    int edge_count = 0, ymin = h - 1, ymax = 0, i, j, k;
    if (n <= 0) return;
    for (i = 0; i < n; i++) {
        if (ymin > e[i].ymin) ymin = e[i].ymin;
        if (ymax < e[i].ymax) ymax = e[i].ymax;
        if (e[i].ymin == e[i].ymax) { hline(im, w, h, e[i].xmin, e[i].ymin, e[i].xmax, ink); continue; }
        tab[edge_count++] = e + i;
    }
    if (ymin < 0) ymin = 0;
    if (ymax > h) ymax = h;
    for (; ymin <= ymax; ymin++) {
        j = 0;
        for (i = 0; i < edge_count; i++) {
            edge_t *cur = tab[i];
            if (ymin >= cur->ymin && ymin <= cur->ymax) {
                xx[j++] = xat(ymin, cur);
                if (ymin == cur->ymax && ymin < ymax) {
                    xx[j] = xx[j - 1]; j++;
                } else if ((ymin == cur->ymin || ymin == cur->ymax) && cur->dx != 0) {
                    for (k = 0; k < i; k++) {
                        edge_t *oe = tab[k];
                        if ((ymin != oe->ymin && ymin != oe->ymax) || oe->dx == 0) continue;
                        if (roundf(xx[j - 1]) == roundf(xat(ymin, oe))) {
                            int off = ymin == cur->ymax ? -1 : 1;
                            alx = xat(ymin + off, cur);
                            if (ymin + off >= oe->ymin && ymin + off <= oe->ymax) {
                                alo = xat(ymin + off, oe);
                                if (xx[j - 1] > alx + 1 && xx[j - 1] > alo + 1)
                                    xx[j - 1] = roundf((float)fmax(alx, alo)) + 1;
                                else if (xx[j - 1] < alx - 1 && xx[j - 1] < alo - 1)
                                    xx[j - 1] = roundf((float)fmin(alx, alo)) - 1;
                                break;
                            }
                        }
                    }
                }
            }
        }
        qsort(xx, (size_t)j, sizeof(float), x_cmp);
        for (i = 1; i < j; i += 2) hline(im, w, h, ROUND_UP(xx[i - 1]), ymin, ROUND_DOWN(xx[i]), ink);
    }
}

void polyfill(unsigned char *im, int w, int h, int count, const int (*xy)[2], int ink)
{
    edge_t e[8];
    int i, n, x0, y0, x1, y1;
    if (count <= 0 || count > 8) return;
    for (i = n = 0; i < count - 1; i++) {
        x0 = xy[i][0]; y0 = xy[i][1]; x1 = xy[i + 1][0]; y1 = xy[i + 1][1];
        if (y0 == y1 && i != 0 && y0 == xy[i - 1][1]) {
            edge_t *last = &e[n - 1];
            if (x1 > x0 && x0 > xy[i - 1][0]) { last->xmax = x1; continue; }
            else if (x1 < x0 && x0 < xy[i - 1][0]) { last->xmin = x1; continue; }
        }
        add_edge(&e[n++], x0, y0, x1, y1);
    }
    if (xy[i][0] != xy[0][0] || xy[i][1] != xy[0][1]) add_edge(&e[n++], xy[i][0], xy[i][1], xy[0][0], xy[0][1]);
    polygon_generic(im, w, h, n, e, ink);
}
