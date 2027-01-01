/* The program icon for cc: a PNG becomes the 24x24 picture icon of a .vpk, the same way
 * sdk/mkvpk.py --icon-png makes it on another system. Pictures of another size are scaled to
 * 24x24, transparent pixels (alpha below one half) stay transparent, all others take the
 * nearest of the 240 colours of the screen.
 *
 * Copyright (c) 2026-2027, Merecete
 * SPDX-License-Identifier: BSD-3-Clause */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* the picture decoder of the SDK; only its PNG part is used here */
#define VXI_MAX_DIM 4096
#pragma GCC diagnostic ignored "-Wunused-function"
#include "../../sdk/helpers/vximage.h"

static const int L[6] = {0, 95, 135, 175, 215, 255};
static void rgb(int i, int *r, int *g, int *b) {
    if (i < 232) {
        *r = L[(i - 16) / 36];
        *g = L[(i - 16) / 6 % 6];
        *b = L[(i - 16) % 6];
    } else
        *r = *g = *b = 8 + 10 * (i - 232);
}
static unsigned char nearest(int r, int g, int b) {
    int best = 16;
    long bd = -1;
    for (int i = 16; i < 256; i++) {
        int R, G, B;
        rgb(i, &R, &G, &B);
        long d = (long)(R - r) * (R - r) + (long)(G - g) * (G - g) + (long)(B - b) * (B - b);
        if (bd < 0 || d < bd) {
            bd = d;
            best = i;
        }
    }
    return (unsigned char)best;
}

/* 0 when the icon was made, otherwise 1 (file missing) or 2 (not a usable PNG) */
int cc_icon(const char *path, unsigned char out[576]) {
    FILE *f = fopen(path, "r");
    if (!f)
        return 1;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n <= 0 || n > (8L << 20)) {
        fclose(f);
        return 2;
    }
    unsigned char *d = malloc((size_t)n);
    if (!d || fread(d, 1, (size_t)n, f) != (size_t)n) {
        fclose(f);
        free(d);
        return 2;
    }
    fclose(f);
    int w, h;
    unsigned char *p = vxi_png(d, (size_t)n, &w, &h, 0);
    free(d);
    if (!p || w < 1 || h < 1) {
        if (p)
            vxi_free(p);
        return 2;
    }
    /* each of the 24x24 pixels is the average of its part of the picture */
    for (int y = 0; y < 24; y++)
        for (int x = 0; x < 24; x++) {
            int x0 = x * w / 24, x1 = (x + 1) * w / 24, y0 = y * h / 24, y1 = (y + 1) * h / 24;
            if (x1 <= x0)
                x1 = x0 + 1;
            if (y1 <= y0)
                y1 = y0 + 1;
            long r = 0, g = 0, b = 0, a = 0, k = 0;
            for (int j = y0; j < y1; j++)
                for (int i = x0; i < x1; i++) {
                    const unsigned char *q = p + ((long)j * w + i) * 4;
                    r += q[0] * q[3];
                    g += q[1] * q[3];
                    b += q[2] * q[3];
                    a += q[3];
                    k++;
                }
            if (a < k * 128)
                out[y * 24 + x] = 0; /* transparent: the tile shows through */
            else
                out[y * 24 + x] = nearest((int)(r / a), (int)(g / a), (int)(b / a));
        }
    vxi_free(p);
    return 0;
}
