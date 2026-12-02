/*
 * fbcmp.c -- compares frame buffers of the SVP Lara cartridge with the reference frames of meshref.
 * Project svp-lara-cart, Mike Wolak, EPROM Foundry Inc.
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * SVP DRAM image: 128 KB, big-endian words; frame row y (0..191) at word 128 y, buffer b (frame k & 1) at words
 * 64 b .. 64 b + 63 of the row, 4 pixels a word, left pixel in bits 15..12.
 *
 * Simulator mode (FRAMES K DRAM): buffer K & 1 equals reference frame K and the other buffer is all zero (the
 * simulator starts from an all-zero DRAM and runs one command).
 *
 * Capture mode (-g): for each capture PREFIX (PREFIX.dram, PREFIX.ppm from lrshot) the reference frames equal to
 * buffer 0 (even frames) and buffer 1 (odd frames), and the reference frames equal to the screen: viewport rows
 * (height - 224) / 2 + 16 .. + 191, columns 0..255, each channel >> 5 against the CRAM levels of palette 0
 * (red bits 3..1, green 7..5, blue 11..9); the FPS sprites at x 188..251, y 4..11 are excluded where they overlap
 * the viewport.  A capture passes when its screen equals a reference frame and one of its buffers does.
 */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "cli.h"
#include "model.h"

#define DRAM_BYTES 0x20000
#define FPS_X0 188
#define FPS_Y0 4
#define FPS_X1 252
#define FPS_Y1 12

static uint8_t *frames;
static long nframes, first;
static int quiet;

static void help(void)
{
    printf("Usage: %s [OPTION]... FRAMES K DRAM\n", cli_prog);
    printf("  or:  %s -g -p PALETTE.H [OPTION]... FRAMES PREFIX...\n", cli_prog);
    printf("Compare frame buffers of the SVP Lara cartridge with the reference frames\n");
    printf("FRAMES written by meshref.\n");
    printf("First form: buffer K & 1 of the SVP DRAM image DRAM against frame K, and the\n");
    printf("other buffer against zero.\n");
    printf("Second form: each lrshot capture PREFIX.dram and PREFIX.ppm; the screen and\n");
    printf("the two buffers are matched against every frame in FRAMES.\n\n");
    printf("Options:\n");
    printf("  -f FIRST       frame number of the first frame in FRAMES (default 0)\n");
    printf("  -g             capture mode (second form)\n");
    printf("  -p FILE        palette.h of the cartridge (capture mode)\n");
    printf("  -q             print nothing but errors\n");
    printf("  -h, --help     display this help and exit\n");
    printf("  -V, --version  output version information and exit\n\n");
    printf("Standard output receives one result line, in capture mode one line a capture\n");
    printf("and a summary line; the first differing rows go to standard error.\n\n");
    printf("Exit status:\n");
    printf("  0  equal (every capture passes)\n  1  invalid command line\n  2  a file cannot be read\n");
    printf("  3  a difference\n\n");
    printf("Report bugs to: mike@epromfoundry.com\n");
}

static uint8_t *load(const char *name, long *len)
{
    FILE *f = fopen(name, "rb");
    uint8_t *b;
    long n = 0;
    if (!f) cli_error(2, "%s: %s", name, strerror(errno));
    if (fseek(f, 0, SEEK_END) || (n = ftell(f)) < 0 || fseek(f, 0, SEEK_SET)) cli_error(2, "%s: cannot be read", name);
    b = malloc((size_t)n + 1);
    if (!b || fread(b, 1, (size_t)n, f) != (size_t)n) cli_error(2, "%s: cannot be read", name);
    fclose(f);
    *len = n;
    return b;
}

static void unpack_dram(const uint8_t *d, int buf, uint8_t out[MFRAME])
{
    int y;
    for (y = 0; y < MH; y++) memcpy(out + y * MROW, d + 2 * (128 * y + 64 * buf), MROW);
}

static int zero(const uint8_t *p, size_t n) { size_t i; for (i = 0; i < n; i++) if (p[i]) return 0; return 1; }

static int sim_mode(long k, const char *dram)
{
    static uint8_t b[MFRAME], o[MFRAME];
    long len;
    uint8_t *d = load(dram, &len);
    const uint8_t *ref;
    int y, diff = 0, shown = 0;
    if (len != DRAM_BYTES) cli_error(2, "%s: not a 131072-byte DRAM image", dram);
    if (k < first || k >= first + nframes) cli_usage("frame %ld not in FRAMES (%ld-%ld)", k, first, first + nframes - 1);
    ref = frames + (size_t)(k - first) * MFRAME;
    unpack_dram(d, (int)(k & 1), b);
    unpack_dram(d, (int)(~k & 1), o);
    for (y = 0; y < MH; y++)
        if (memcmp(b + y * MROW, ref + y * MROW, MROW)) {
            int x;
            for (x = 0; x < MW; x++) {
                int pe = (ref[y * MROW + x / 2] >> (x & 1 ? 0 : 4)) & 15, pa = (b[y * MROW + x / 2] >> (x & 1 ? 0 : 4)) & 15;
                if (pe != pa) {
                    diff++;
                    if (shown++ < 8) fprintf(stderr, "%s: frame %ld pixel (%d, %d): expected %d, actual %d\n", cli_prog, k, x, y, pe, pa);
                }
            }
        }
    free(d);
    if (!quiet) printf("frame %ld: %d of %d pixels differ, other buffer %s\n", k, diff, MW * MH, zero(o, MFRAME) ? "zero" : "NOT ZERO");
    return diff || !zero(o, MFRAME) ? 3 : 0;
}

static int screen_eq(const uint8_t *ref, const uint8_t *img, int w, int vy0, const uint16_t pal[16])
{
    int y, x;
    for (y = 0; y < MH; y++)
        for (x = 0; x < MW; x++) {
            int c = (ref[y * MROW + x / 2] >> (x & 1 ? 0 : 4)) & 15, sy = vy0 + y;
            const uint8_t *p = img + 3 * ((size_t)sy * (size_t)w + (size_t)x);
            if (sy >= FPS_Y0 && sy < FPS_Y1 && x >= FPS_X0 && x < FPS_X1) continue;
            if ((p[0] >> 5) != ((pal[c] >> 1) & 7) || (p[1] >> 5) != ((pal[c] >> 5) & 7) || (p[2] >> 5) != ((pal[c] >> 9) & 7))
                return 0;
        }
    return 1;
}

static int capture_mode(int nprefix, char **prefix, const uint16_t pal[16])
{
    static uint8_t b[2][MFRAME];
    char name[4096];
    long *shown = malloc(sizeof *shown * (size_t)nprefix), *at = malloc(sizeof *at * (size_t)nprefix), len, k;
    int i, bad = 0, steps[64], nsteps = 0, s;
    if (!shown || !at) cli_error(2, "out of memory");
    for (i = 0; i < nprefix; i++) {
        uint8_t *d, *ppm, *img;
        int w, h, mx, off, vy0, bm[2] = { 0, 0 }, sm = 0, bb;
        long bk[2] = { -1, -1 }, sk = -1;
        const char *p = prefix[i] + strlen(prefix[i]);
        while (p > prefix[i] && p[-1] >= '0' && p[-1] <= '9') p--;
        at[i] = strtol(p, NULL, 10);
        snprintf(name, sizeof name, "%s.dram", prefix[i]);
        d = load(name, &len);
        if (len != DRAM_BYTES) cli_error(2, "%s: not a 131072-byte DRAM image", name);
        snprintf(name, sizeof name, "%s.ppm", prefix[i]);
        ppm = load(name, &len);
        ppm[len] = 0;
        if (sscanf((char *)ppm, "P6 %d %d %d%n", &w, &h, &mx, &off) != 3 || mx != 255 || w < MW || h < 224)
            cli_error(2, "%s: not a binary PPM of at least 256 x 224", name);
        img = ppm + off + 1;
        if ((long)(off + 1) + 3L * w * h > len) cli_error(2, "%s: truncated", name);
        vy0 = (h - 224) / 2 + 16;
        unpack_dram(d, 0, b[0]); unpack_dram(d, 1, b[1]);
        for (k = first; k < first + nframes; k++) {
            const uint8_t *ref = frames + (size_t)(k - first) * MFRAME;
            bb = (int)(k & 1);
            if (!memcmp(ref, b[bb], MFRAME)) { if (!bm[bb]) bk[bb] = k; bm[bb]++; }
            if (screen_eq(ref, img, w, vy0, pal)) { if (!sm) sk = k; sm++; }
        }
        shown[i] = sk;
        if (!(sm && (bm[0] || bm[1]))) bad++;
        if (!quiet) {
            printf("%s: screen ", prefix[i]);
            if (sm) printf("frame %ld", sk); else printf("NO MATCH");
            for (bb = 0; bb < 2; bb++) {
                printf("; buffer %d ", bb);
                if (bm[bb]) printf("frame %ld", bk[bb]); else printf("no frame (in progress)");
            }
            printf("\n");
        }
        free(d); free(ppm);
    }
    for (i = 1; i < nprefix; i++)
        if (at[i] - at[i - 1] == 4 && shown[i] >= 0 && shown[i - 1] >= 0) {
            int st = (int)(((shown[i] - shown[i - 1]) % nframes + nframes) % nframes), j, seen = 0;
            for (j = 0; j < nsteps; j++) if (steps[j] == st) seen = 1;
            if (!seen && nsteps < 64) steps[nsteps++] = st;
        }
    if (!quiet) {
        if (nsteps) {
            printf("displayed frame advance per 4 emulator frames:");
            for (s = 0; s < nsteps; s++) printf(" %d", steps[s]);
            printf("\n");
        }
        printf("%d of %d screens equal to a model frame\n", nprefix - bad, nprefix);
    }
    free(shown); free(at);
    return bad ? 3 : 0;
}

int main(int argc, char **argv)
{
    const char *palf = NULL, *why;
    long v, len;
    int ch, gm = 0;
    uint16_t pal[16];
    cli_begin(argc, argv, "fbcmp", help, NULL);
    opterr = 0;
    while ((ch = getopt(argc, argv, ":f:gp:qhV")) != -1) {
        switch (ch) {
        case 'f': if (!cli_number(optarg, &v) || v < 0 || v > 65535) cli_usage("invalid frame number '%s'", optarg);
                  first = v; break;
        case 'g': gm = 1; break;
        case 'p': palf = optarg; break;
        case 'q': quiet = 1; break;
        case 'h': cli_help(); break;
        case 'V': cli_version(); break;
        case ':': cli_bad_option(optopt, 1); break;
        default: cli_bad_option(optopt, 0); break;
        }
    }
    if (gm) {
        if (!palf) cli_usage("option -g requires -p");
        if (argc - optind < 2) cli_usage(argc - optind ? "missing operand after '%s'" : "missing operand", argv[optind]);
    } else {
        if (palf) cli_usage("option -p is valid only with -g");
        if (argc - optind < 3) cli_usage(argc - optind ? "missing operand after '%s'" : "missing operand", argv[argc - 1]);
        if (argc - optind > 3) cli_usage("extra operand '%s'", argv[optind + 3]);
    }
    frames = load(argv[optind], &len);
    if (len == 0 || len % MFRAME) cli_error(2, "%s: not a file of %d-byte frames", argv[optind], MFRAME);
    nframes = len / MFRAME;
    if (gm) {
        if (mpal_load(pal, palf, &why)) cli_error(2, "%s: %s", palf, why);
        return capture_mode(argc - optind - 1, argv + optind + 1, pal);
    }
    if (!cli_number(argv[optind + 1], &v) || v < 0 || v > 65535) cli_usage("invalid frame number '%s'", argv[optind + 1]);
    return sim_mode(v, argv[optind + 2]);
}
