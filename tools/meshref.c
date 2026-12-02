/*
 * meshref.c -- bit-exact reference frames of the SVP Lara cartridge: renders frames FIRST .. FIRST + N - 1 with the
 * model of model.c from the cartridge's tables.inc and writes them packed, 24,576 bytes a frame (192 rows of
 * 128 bytes, left pixel in bits 7..4).  Project svp-lara-cart, Mike Wolak, EPROM Foundry Inc.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "cli.h"
#include "model.h"

static void help(void)
{
    printf("Usage: %s [OPTION]... -o OUT TABLES.INC\n", cli_prog);
    printf("Render frames of the SVP Lara cartridge with the bit-exact model of its SSP\n");
    printf("renderer from the cartridge data TABLES.INC and write them to OUT, 24576\n");
    printf("bytes a frame (192 rows of 128 bytes, 4 bits a pixel, left pixel in bits\n");
    printf("7-4).\n");
    printf("Default: frames 0 to 63.\n\n");
    printf("Options:\n");
    printf("  -o FILE        output file of packed frames\n");
    printf("  -f FIRST       first frame number (0..65535, default 0)\n");
    printf("  -n N           number of frames (1..65536, default 64)\n");
    printf("  -v             one line a frame on standard error: front faces, triangles\n");
    printf("  -q             print nothing but errors\n");
    printf("  -h, --help     display this help and exit\n");
    printf("  -V, --version  output version information and exit\n\n");
    printf("Standard output receives one result line (frames, front faces and triangles\n");
    printf("a frame); diagnostics go to standard error.\n\n");
    printf("Exit status:\n");
    printf("  0  success\n  1  invalid command line\n  2  TABLES.INC cannot be read or OUT cannot be\n");
    printf("     written\n  3  a frame leaves the ranges of the cartridge's renderer\n\n");
    printf("Report bugs to: mike@epromfoundry.com\n");
}

int main(int argc, char **argv)
{
    static uint8_t fb[MH][MW], pk[MFRAME];
    const char *out = NULL, *why, *miss;
    long first = 0, n = 64, v, k;
    int ch, quiet = 0, verbose = 0, front, tris, fmin = 0, fmax = 0, tmin = 0, tmax = 0;
    FILE *f;
    mtab_t t;
    cli_begin(argc, argv, "meshref", help, NULL);
    opterr = 0;
    while ((ch = getopt(argc, argv, ":o:f:n:vqhV")) != -1) {
        switch (ch) {
        case 'o': out = optarg; break;
        case 'f': if (!cli_number(optarg, &v) || v < 0 || v > 65535) cli_usage("invalid frame number '%s'", optarg);
                  first = v; break;
        case 'n': if (!cli_number(optarg, &v) || v < 1 || v > 65536) cli_usage("invalid frame count '%s'", optarg);
                  n = v; break;
        case 'v': verbose = 1; break;
        case 'q': quiet = 1; break;
        case 'h': cli_help(); break;
        case 'V': cli_version(); break;
        case ':': cli_bad_option(optopt, 1); break;
        default: cli_bad_option(optopt, 0); break;
        }
    }
    if (argc - optind < 1) cli_usage("missing operand");
    if (argc - optind > 1) cli_usage("extra operand '%s'", argv[optind + 1]);
    if (!out) cli_usage("option -o is required");
    if (mtab_load(&t, argv[optind], &why)) cli_error(2, "%s: %s", argv[optind], why);
    if ((miss = model_check(&t))) cli_error(2, "%s: no symbol or table %s", argv[optind], miss);
    f = fopen(out, "wb");
    if (!f) cli_error(2, "%s: %s", out, strerror(errno));
    for (k = first; k < first + n; k++) {
        if (model_frame(&t, (unsigned)k, fb, &front, &tris, &why)) cli_error(3, "frame %ld: %s", k, why);
        model_pack(fb, pk);
        if (fwrite(pk, 1, MFRAME, f) != MFRAME) cli_error(2, "%s: write error", out);
        if (verbose) fprintf(stderr, "%s: frame %ld: %d front faces, %d triangles\n", cli_prog, k, front, tris);
        if (k == first || front < fmin) fmin = front;
        if (k == first || front > fmax) fmax = front;
        if (k == first || tris < tmin) tmin = tris;
        if (k == first || tris > tmax) tmax = tris;
    }
    if (fclose(f)) cli_error(2, "%s: write error", out);
    if (!quiet)
        printf("%s: frames %ld-%ld, front faces %d-%d, triangles %d-%d a frame\n", out, first, first + n - 1, fmin,
               fmax, tmin, tmax);
    return 0;
}
