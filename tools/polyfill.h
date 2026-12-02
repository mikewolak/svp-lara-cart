/*
 * polyfill.h -- filled polygon scan conversion into an 8-bit image (polyfill.c; algorithm of Pillow 11.3.0,
 * MIT-CMU licence, notice in polyfill.c).  Project svp-lara-cart, Mike Wolak, EPROM Foundry Inc.
 */
#ifndef POLYFILL_H
#define POLYFILL_H

/* Sets the pixels of the polygon xy[0..count-1] (x, y; at most 8 vertices) in the w x h row-major image im to ink. */
void polyfill(unsigned char *im, int w, int h, int count, const int (*xy)[2], int ink);

#endif
