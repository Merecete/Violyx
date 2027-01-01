/* vximage.h: pictures from memory into RGBA pixels (8 bits each, alpha last).
 * PNG (all colour types and depths, interlaced too), JPEG (baseline and progressive, grey, YCbCr,
 * RGB, CMYK and YCCK), GIF (the first picture) and BMP (1 to 32 bits, bit fields).
 * Header only, all functions static.
 *
 *   int vxi_info(data, n, &w, &h)          1 if it is a picture this can read; its size
 *   uint8_t *vxi_load(data, n, &w, &h, sh) the pixels, or NULL; free them with vxi_free
 *
 * sh = 1, 2 or 3 decodes a JPEG at 1/2, 1/4 or 1/8 of its size (other formats ignore it), so a
 * photo of any size needs little memory; w and h then receive the smaller size, rounded up.
 *
 * Before including: VXI_MALLOC(n) and VXI_FREE(p) (default malloc and free), VXI_MAX_DIM (largest
 * width or height, default 30000). Memory is given back in the reverse order it was taken, so
 * a simple stack allocator gets everything back.
 * SPDX-License-Identifier: BSD-3-Clause  (c) 2026-2027 Merecete */
#ifndef VXIMAGE_H
#define VXIMAGE_H
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "vxinflate.h"
#ifndef VXI_MALLOC
#include <stdlib.h>
#define VXI_MALLOC(n) malloc(n)
#define VXI_FREE(p)   free(p)
#endif
#ifndef VXI_MAX_DIM
#define VXI_MAX_DIM 30000
#endif

static void vxi_free(void *p) {
    VXI_FREE(p);
}
static void *vxi_alloc(size_t a, size_t b, size_t c) {
    if (!a || !b || !c || a > ((size_t)1 << 40) / b / c)
        return NULL;
    return VXI_MALLOC(a * b * c);
}
static uint32_t vxi_be32(const uint8_t *p) {
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}
static uint32_t vxi_le32(const uint8_t *p) {
    return (uint32_t)p[3] << 24 | (uint32_t)p[2] << 16 | (uint32_t)p[1] << 8 | p[0];
}
static unsigned vxi_le16(const uint8_t *p) {
    return (unsigned)(p[0] | p[1] << 8);
}
static int vxi_dims_ok(long w, long h) {
    return w > 0 && h > 0 && w <= VXI_MAX_DIM && h <= VXI_MAX_DIM;
}

/* ---------------------------------------------------------------- PNG */

static int vxi_is_png(const uint8_t *d, size_t n) {
    return n >= 33 && !memcmp(d, "\x89PNG\r\n\x1a\n", 8) && !memcmp(d + 12, "IHDR", 4);
}

static int vxi_paeth(int a, int b, int c) {
    int p = a + b - c, pa = p > a ? p - a : a - p, pb = p > b ? p - b : b - p,
        pc = p > c ? p - c : c - p;
    if (pa <= pb && pa <= pc)
        return a;
    return pb <= pc ? b : c;
}

/* undo the filters of one picture (or one pass): rows of 1 + rb bytes, in place */
static int vxi_png_unfilter(uint8_t *raw, uint32_t h, size_t rb, int bpp) {
    uint8_t *prev = NULL;
    for (uint32_t y = 0; y < h; y++) {
        uint8_t *row = raw + y * (rb + 1);
        int f = row[0];
        uint8_t *c = row + 1;
        uint8_t *p = prev ? prev + 1 : NULL;
        switch (f) {
        case 0:
            break;
        case 1:
            for (size_t i = (size_t)bpp; i < rb; i++)
                c[i] = (uint8_t)(c[i] + c[i - bpp]);
            break;
        case 2:
            if (p)
                for (size_t i = 0; i < rb; i++)
                    c[i] = (uint8_t)(c[i] + p[i]);
            break;
        case 3:
            for (size_t i = 0; i < rb; i++) {
                int a = i >= (size_t)bpp ? c[i - bpp] : 0, b = p ? p[i] : 0;
                c[i] = (uint8_t)(c[i] + ((a + b) >> 1));
            }
            break;
        case 4:
            for (size_t i = 0; i < rb; i++) {
                int a = i >= (size_t)bpp ? c[i - bpp] : 0, b = p ? p[i] : 0,
                    cc = p && i >= (size_t)bpp ? p[i - bpp] : 0;
                c[i] = (uint8_t)(c[i] + vxi_paeth(a, b, cc));
            }
            break;
        default:
            return 0;
        }
        prev = row;
    }
    return 1;
}

typedef struct {
    int ct, depth, ch; /* colour type, bits, channels */
    uint8_t pal[256][4];
    int has_trns;
    unsigned trns[3]; /* grey or RGB key, in the depth of the picture */
} vxi_pnginfo;

/* one sample of a row */
static unsigned vxi_png_sample(const uint8_t *row, size_t i, int depth) {
    if (depth == 8)
        return row[i];
    if (depth == 16)
        return (unsigned)(row[i * 2] << 8 | row[i * 2 + 1]);
    size_t bit = i * (size_t)depth;
    return (unsigned)(row[bit >> 3] >> (8 - depth - (bit & 7))) & ((1u << depth) - 1);
}

/* one unfiltered row into RGBA pixels at out, every step-th pixel */
static void vxi_png_row(const vxi_pnginfo *pi, const uint8_t *row, uint32_t n, uint8_t *out,
                        size_t step) {
    static const uint8_t scale[17] = {0, 255, 85, 0, 17, 0, 0, 0, 1};
    for (uint32_t x = 0; x < n; x++, out += step * 4) {
        unsigned v[4];
        for (int c = 0; c < pi->ch; c++)
            v[c] = vxi_png_sample(row, (size_t)x * (size_t)pi->ch + (size_t)c, pi->depth);
        uint8_t r, g, b, a = 255;
#define VXI8(s) (uint8_t)(pi->depth == 16 ? (s) >> 8 : (s) * scale[pi->depth])
        switch (pi->ct) {
        case 0:
            r = g = b = VXI8(v[0]);
            if (pi->has_trns && v[0] == pi->trns[0])
                a = 0;
            break;
        case 2:
            r = VXI8(v[0]);
            g = VXI8(v[1]);
            b = VXI8(v[2]);
            if (pi->has_trns && v[0] == pi->trns[0] && v[1] == pi->trns[1] && v[2] == pi->trns[2])
                a = 0;
            break;
        case 3: {
            const uint8_t *p = pi->pal[v[0] & 255];
            r = p[0];
            g = p[1];
            b = p[2];
            a = p[3];
            break;
        }
        case 4:
            r = g = b = VXI8(v[0]);
            a = VXI8(v[1]);
            break;
        default:
            r = VXI8(v[0]);
            g = VXI8(v[1]);
            b = VXI8(v[2]);
            a = VXI8(v[3]);
            break;
        }
#undef VXI8
        out[0] = r;
        out[1] = g;
        out[2] = b;
        out[3] = a;
    }
}

static uint8_t *vxi_png(const uint8_t *d, size_t n, int *pw, int *ph, int info_only) {
    if (!vxi_is_png(d, n))
        return NULL;
    uint32_t w = vxi_be32(d + 16), h = vxi_be32(d + 20);
    vxi_pnginfo pi;
    memset(&pi, 0, sizeof pi);
    pi.depth = d[24];
    pi.ct = d[25];
    int lace = d[28];
    if (d[26] || d[27] || lace > 1 || !vxi_dims_ok(w, h))
        return NULL;
    static const int chans[7] = {1, 0, 3, 1, 2, 0, 4};
    if (pi.ct > 6 || !chans[pi.ct])
        return NULL;
    pi.ch = chans[pi.ct];
    int dp = pi.depth;
    if (!(dp == 1 || dp == 2 || dp == 4 || dp == 8 || dp == 16) || (pi.ct == 3 && dp > 8) ||
        ((pi.ct == 2 || pi.ct == 4 || pi.ct == 6) && dp < 8))
        return NULL;
    *pw = (int)w;
    *ph = (int)h;
    if (info_only)
        return (uint8_t *)d;
    for (int i = 0; i < 256; i++)
        pi.pal[i][3] = 255;
    /* chunks: palette, transparency and the size of the data */
    size_t idat = 0, p = 8;
    int havepal = 0;
    while (p + 12 <= n) {
        uint32_t len = vxi_be32(d + p);
        const uint8_t *t = d + p + 4, *c = d + p + 8;
        if (len > n - p - 12)
            break;
        if (!memcmp(t, "PLTE", 4)) {
            for (uint32_t i = 0; i < len / 3 && i < 256; i++) {
                pi.pal[i][0] = c[i * 3];
                pi.pal[i][1] = c[i * 3 + 1];
                pi.pal[i][2] = c[i * 3 + 2];
            }
            havepal = 1;
        } else if (!memcmp(t, "tRNS", 4)) {
            if (pi.ct == 3)
                for (uint32_t i = 0; i < len && i < 256; i++)
                    pi.pal[i][3] = c[i];
            else if (pi.ct == 0 && len >= 2) {
                pi.trns[0] = (unsigned)(c[0] << 8 | c[1]);
                pi.has_trns = 1;
            } else if (pi.ct == 2 && len >= 6) {
                for (int i = 0; i < 3; i++)
                    pi.trns[i] = (unsigned)(c[i * 2] << 8 | c[i * 2 + 1]);
                pi.has_trns = 1;
            }
            if (pi.depth < 16)
                for (int i = 0; i < 3; i++)
                    pi.trns[i] &= (1u << pi.depth) - 1;
        } else if (!memcmp(t, "IDAT", 4))
            idat += len;
        else if (!memcmp(t, "IEND", 4))
            break;
        p += 12 + len;
    }
    if (!idat || (pi.ct == 3 && !havepal))
        return NULL;
    /* the passes */
    static const int sx[7] = {0, 4, 0, 2, 0, 1, 0}, sy[7] = {0, 0, 4, 0, 2, 0, 1},
                     dx[7] = {8, 8, 4, 4, 2, 2, 1}, dy[7] = {8, 8, 8, 4, 4, 2, 2};
    int npass = lace ? 7 : 1;
    size_t total = 0;
    int bitspp = pi.ch * pi.depth, bpp = (bitspp + 7) / 8;
    for (int k = 0; k < npass; k++) {
        uint32_t pw2 = lace ? (w - (uint32_t)sx[k] + (uint32_t)dx[k] - 1) / (uint32_t)dx[k] : w;
        uint32_t ph2 = lace ? (h - (uint32_t)sy[k] + (uint32_t)dy[k] - 1) / (uint32_t)dy[k] : h;
        if (w <= (uint32_t)sx[k] || h <= (uint32_t)sy[k])
            continue;
        total += (size_t)ph2 * (1 + ((size_t)pw2 * (size_t)bitspp + 7) / 8);
    }
    uint8_t *out = vxi_alloc(w, h, 4);
    if (!out)
        return NULL;
    uint8_t *z = VXI_MALLOC(idat);
    if (!z) {
        VXI_FREE(out);
        return NULL;
    }
    size_t zo = 0;
    for (p = 8; p + 12 <= n;) {
        uint32_t len = vxi_be32(d + p);
        if (len > n - p - 12)
            break;
        if (!memcmp(d + p + 4, "IDAT", 4)) {
            memcpy(z + zo, d + p + 8, len);
            zo += len;
        }
        p += 12 + len;
    }
    uint8_t *raw = VXI_MALLOC(total + 1);
    size_t got = 0;
    if (!raw) {
        VXI_FREE(z);
        VXI_FREE(out);
        return NULL;
    }
    vxz_zlib(z, zo, raw, total, &got);
    if (got < total) /* a short file: the rest stays black, as far as it came */
        memset(raw + got, 0, total - got);
    memset(out, 0, (size_t)w * h * 4);
    uint8_t *r = raw;
    int ok = 1;
    for (int k = 0; k < npass && ok; k++) {
        if (w <= (uint32_t)sx[k] || h <= (uint32_t)sy[k])
            continue;
        uint32_t pw2 = lace ? (w - (uint32_t)sx[k] + (uint32_t)dx[k] - 1) / (uint32_t)dx[k] : w;
        uint32_t ph2 = lace ? (h - (uint32_t)sy[k] + (uint32_t)dy[k] - 1) / (uint32_t)dy[k] : h;
        size_t rb = ((size_t)pw2 * (size_t)bitspp + 7) / 8;
        ok = vxi_png_unfilter(r, ph2, rb, bpp);
        for (uint32_t y = 0; y < ph2 && ok; y++) {
            uint32_t oy = lace ? (uint32_t)sy[k] + y * (uint32_t)dy[k] : y;
            uint32_t ox = lace ? (uint32_t)sx[k] : 0;
            vxi_png_row(&pi, r + y * (rb + 1) + 1, pw2, out + ((size_t)oy * w + ox) * 4,
                        lace ? (size_t)dx[k] : 1);
        }
        r += (size_t)ph2 * (rb + 1);
    }
    VXI_FREE(raw);
    VXI_FREE(z);
    if (!ok) {
        VXI_FREE(out);
        return NULL;
    }
    return out;
}

/* ---------------------------------------------------------------- GIF */

static int vxi_is_gif(const uint8_t *d, size_t n) {
    return n >= 13 && (!memcmp(d, "GIF87a", 6) || !memcmp(d, "GIF89a", 6));
}

static uint8_t *vxi_gif(const uint8_t *d, size_t n, int *pw, int *ph, int info_only) {
    if (!vxi_is_gif(d, n))
        return NULL;
    unsigned w = vxi_le16(d + 6), h = vxi_le16(d + 8);
    if (!vxi_dims_ok(w, h))
        return NULL;
    *pw = (int)w;
    *ph = (int)h;
    if (info_only)
        return (uint8_t *)d;
    uint8_t gpal[256][3], lpal[256][3];
    int flags = d[10];
    size_t p = 13;
    memset(gpal, 0, sizeof gpal);
    if (flags & 0x80) {
        int k = 2 << (flags & 7);
        if (p + (size_t)k * 3 > n)
            return NULL;
        memcpy(gpal, d + p, (size_t)k * 3);
        p += (size_t)k * 3;
    }
    int trans = -1;
    while (p < n) {
        int b = d[p++];
        if (b == 0x3b)
            break;
        if (b == 0x21) { /* extension */
            if (p >= n)
                return NULL;
            int label = d[p++];
            if (label == 0xf9 && p + 5 <= n && d[p] >= 4) {
                if (d[p + 1] & 1)
                    trans = d[p + 4];
            }
            while (p < n && d[p]) /* skip the sub-blocks */
                p += (size_t)d[p] + 1;
            p++;
            continue;
        }
        if (b != 0x2c || p + 9 > n)
            return NULL;
        unsigned fx = vxi_le16(d + p), fy = vxi_le16(d + p + 2), fw = vxi_le16(d + p + 4),
                 fh = vxi_le16(d + p + 6);
        int lf = d[p + 8];
        p += 9;
        uint8_t(*pal)[3] = gpal;
        if (lf & 0x80) {
            int k = 2 << (lf & 7);
            if (p + (size_t)k * 3 > n)
                return NULL;
            memcpy(lpal, d + p, (size_t)k * 3);
            p += (size_t)k * 3;
            pal = lpal;
        }
        if (p >= n)
            return NULL;
        int minc = d[p++];
        if (minc < 1 || minc > 11)
            return NULL;
        uint8_t *out = vxi_alloc(w, h, 4);
        if (!out)
            return NULL;
        memset(out, 0, (size_t)w * h * 4);
        /* the LZW codes: prefix and suffix per entry, written from the back */
        static uint16_t pre[4096];
        static uint8_t suf[4096], first[4096], stack[4097];
        int clear = 1 << minc, end = clear + 1, next = clear + 2, size = minc + 1, old = -1;
        for (int i = 0; i < clear; i++) {
            suf[i] = (uint8_t)i;
            first[i] = (uint8_t)i;
            pre[i] = 0xffff;
        }
        uint32_t bits = 0;
        int nb = 0, blk = 0;
        unsigned x = 0, y = 0, pass = 0;
        int lace = lf & 0x40;
        static const unsigned ystart[4] = {0, 4, 2, 1}, ystep[4] = {8, 8, 4, 2};
        int done = 0;
        while (!done) {
            while (nb < size) {
                if (!blk) {
                    if (p >= n || !d[p]) {
                        done = 1;
                        break;
                    }
                    blk = d[p++];
                }
                if (p >= n) {
                    done = 1;
                    break;
                }
                bits |= (uint32_t)d[p++] << nb;
                nb += 8;
                blk--;
            }
            if (done)
                break;
            int code = (int)(bits & ((1u << size) - 1));
            bits >>= size;
            nb -= size;
            if (code == clear) {
                next = clear + 2;
                size = minc + 1;
                old = -1;
                continue;
            }
            if (code == end)
                break;
            int sp = 0, c = code;
            if (old < 0) {
                if (code >= clear)
                    break;
            } else if (code > next || (code == next && next >= 4096))
                break;
            else {
                if (code == next) {
                    stack[sp++] = first[old];
                    c = old;
                }
                if (next < 4096) {
                    pre[next] = (uint16_t)old;
                    suf[next] = first[code == next ? old : code];
                    first[next] = first[old];
                    next++;
                    if (next == (1 << size) && size < 12)
                        size++;
                }
            }
            while (c >= 0 && c != 0xffff && sp < 4097) {
                stack[sp++] = suf[c];
                c = c < clear ? -1 : pre[c];
            }
            old = code;
            while (sp) {
                int v = stack[--sp];
                if (y < fh && x < fw) {
                    unsigned ox = fx + x, oy = fy + y;
                    if (ox < w && oy < h && v != trans) {
                        uint8_t *o = out + ((size_t)oy * w + ox) * 4;
                        o[0] = pal[v][0];
                        o[1] = pal[v][1];
                        o[2] = pal[v][2];
                        o[3] = 255;
                    }
                }
                if (++x >= fw) {
                    x = 0;
                    if (lace) {
                        y += ystep[pass];
                        while (y >= fh && pass < 3)
                            y = ystart[++pass];
                    } else
                        y++;
                }
            }
        }
        /* the rest of the screen gets the background colour (like other decoders) */
        int bg = d[11];
        if ((flags & 0x80) && bg > 0)
            for (unsigned yy = 0; yy < h; yy++)
                for (unsigned xx = 0; xx < w; xx++)
                    if (xx < fx || yy < fy || xx >= fx + fw || yy >= fy + fh) {
                        uint8_t *o = out + ((size_t)yy * w + xx) * 4;
                        o[0] = gpal[bg][0];
                        o[1] = gpal[bg][1];
                        o[2] = gpal[bg][2];
                        o[3] = 255;
                    }
        return out; /* only the first picture */
    }
    return NULL;
}

/* ---------------------------------------------------------------- BMP */

static int vxi_is_bmp(const uint8_t *d, size_t n) {
    if (n < 26 || d[0] != 'B' || d[1] != 'M')
        return 0;
    uint32_t hs = vxi_le32(d + 14);
    return hs == 12 || hs == 40 || hs == 52 || hs == 56 || hs == 108 || hs == 124;
}

/* a masked value scaled to 8 bits */
static int vxi_mask8(uint32_t v, uint32_t m) {
    if (!m)
        return 0;
    int s = 0, bits = 0;
    while (!(m & 1)) {
        m >>= 1;
        s++;
    }
    while (m & 1) {
        m >>= 1;
        bits++;
    }
    v = (v >> s) & ((1u << bits) - 1);
    if (bits >= 8)
        return (int)(v >> (bits - 8));
    /* repeat the bits to fill 8 */
    unsigned r = 0;
    int k = 8;
    while (k > 0) {
        if (k >= bits)
            r |= v << (k - bits);
        else
            r |= v >> (bits - k);
        k -= bits;
    }
    return (int)(r & 255);
}

static uint8_t *vxi_bmp(const uint8_t *d, size_t n, int *pw, int *ph, int info_only) {
    if (!vxi_is_bmp(d, n))
        return NULL;
    uint32_t off = vxi_le32(d + 10), hs = vxi_le32(d + 14);
    long w, h;
    int bpp, comp = 0;
    uint32_t ncol = 0, mr = 0, mg = 0, mb = 0, ma = 0;
    if (hs == 12) {
        w = (long)vxi_le16(d + 18);
        h = (long)(int16_t)vxi_le16(d + 20);
        bpp = (int)vxi_le16(d + 24);
    } else {
        if (n < 14 + 40)
            return NULL;
        w = (int32_t)vxi_le32(d + 18);
        h = (int32_t)vxi_le32(d + 22);
        bpp = (int)vxi_le16(d + 28);
        comp = (int)vxi_le32(d + 30);
        ncol = vxi_le32(d + 46);
        if (comp == 3 || comp == 6) {
            /* the masks follow the header (40) or are part of it (52 and more) */
            if (n < 14 + 40 + 16)
                return NULL;
            mr = vxi_le32(d + 54);
            mg = vxi_le32(d + 58);
            mb = vxi_le32(d + 62);
            if (comp == 6 || hs >= 56)
                ma = vxi_le32(d + 66);
        } else if (comp != 0)
            return NULL; /* compressed: not supported */
    }
    int top = h < 0;
    if (top)
        h = -h;
    if (!vxi_dims_ok(w, h) || !(bpp == 1 || bpp == 4 || bpp == 8 || bpp == 16 || bpp == 24 || bpp == 32))
        return NULL;
    *pw = (int)w;
    *ph = (int)h;
    if (info_only)
        return (uint8_t *)d;
    uint8_t pal[256][3];
    memset(pal, 0, sizeof pal);
    if (bpp <= 8) {
        int esz = hs == 12 ? 3 : 4;
        size_t pp = 14 + hs + ((hs == 40 && (comp == 3 || comp == 6)) ? (comp == 6 ? 16 : 12) : 0);
        uint32_t k = ncol && ncol <= 256 ? ncol : 1u << bpp;
        for (uint32_t i = 0; i < k && pp + (size_t)esz <= n; i++, pp += (size_t)esz) {
            pal[i][0] = d[pp + 2];
            pal[i][1] = d[pp + 1];
            pal[i][2] = d[pp];
        }
    }
    int usemask = 0;
    if (bpp == 16 || bpp == 32) {
        if (!(comp == 3 || comp == 6)) {
            if (bpp == 16) {
                mr = 0x7c00;
                mg = 0x3e0;
                mb = 0x1f;
            } else {
                mr = 0xff0000;
                mg = 0xff00;
                mb = 0xff;
                ma = 0xff000000;
            }
        }
        usemask = 1;
    }
    size_t stride = (((size_t)w * (size_t)bpp + 31) / 32) * 4;
    if (off >= n)
        return NULL;
    uint8_t *out = vxi_alloc((size_t)w, (size_t)h, 4);
    if (!out)
        return NULL;
    int anyalpha = 0;
    for (long y = 0; y < h; y++) {
        long oy = top ? y : h - 1 - y;
        const uint8_t *row = d + off + (size_t)y * stride;
        uint8_t *o = out + (size_t)oy * (size_t)w * 4;
        for (long x = 0; x < w; x++, o += 4) {
            size_t bitpos = (size_t)x * (size_t)bpp;
            if (row + bitpos / 8 + (size_t)(bpp + 7) / 8 > d + n) {
                o[0] = o[1] = o[2] = 0;
                o[3] = 255;
                continue;
            }
            if (bpp <= 8) {
                int v = (row[bitpos >> 3] >> (8 - bpp - (int)(bitpos & 7))) & ((1 << bpp) - 1);
                o[0] = pal[v][0];
                o[1] = pal[v][1];
                o[2] = pal[v][2];
                o[3] = 255;
            } else if (bpp == 24) {
                const uint8_t *q = row + x * 3;
                o[0] = q[2];
                o[1] = q[1];
                o[2] = q[0];
                o[3] = 255;
            } else if (usemask) {
                const uint8_t *q = row + bitpos / 8;
                uint32_t v = bpp == 16 ? vxi_le16(q) : vxi_le32(q);
                o[0] = (uint8_t)vxi_mask8(v, mr);
                o[1] = (uint8_t)vxi_mask8(v, mg);
                o[2] = (uint8_t)vxi_mask8(v, mb);
                o[3] = ma ? (uint8_t)vxi_mask8(v, ma) : 255;
                if (o[3])
                    anyalpha = 1;
            }
        }
    }
    /* 32 bits with an alpha that is zero everywhere: not meant as alpha */
    if (ma && !anyalpha)
        for (size_t i = 0; i < (size_t)w * (size_t)h; i++)
            out[i * 4 + 3] = 255;
    return out;
}

/* ---------------------------------------------------------------- JPEG */

typedef struct {
    uint8_t fast[1 << 9];  /* index into vals+1 by the next 9 bits, 0: longer */
    uint8_t flen[1 << 9];
    uint16_t code[256];    /* canonical codes per symbol index */
    uint8_t size[257];
    uint8_t vals[256];
    int32_t maxcode[18];
    int delta[17];
} vxi_huff;

typedef struct {
    int id, h, v, tq, td, ta;
    int bw, bh;          /* blocks across and down, padded to whole MCUs */
    int pw, ph;          /* the plane (at the reduced size) */
    uint8_t *plane;
    int16_t *coef;       /* progressive: all coefficients */
    int dcpred;
    int eobrun;
} vxi_jcomp;

typedef struct {
    const uint8_t *p, *end;
    uint32_t bits;
    int nb;
    int marker; /* a marker was met: no more data until it is handled */
    uint16_t q[4][64];
    vxi_huff dc[4], ac[4];
    vxi_jcomp c[4];
    int nc, w, h, hmax, vmax, mcux, mcuy, progressive, restart, sh;
    int adobe; /* -1 none, else the transform */
    int jfif;
    /* the current scan */
    int ns, sc[4], ss, se, ah, al;
} vxi_jpeg;

static const uint8_t vxi_zz[64 + 16] = {
    0,  1,  8,  16, 9,  2,  3,  10, 17, 24, 32, 25, 18, 11, 4,  5,  12, 19, 26, 33,
    40, 48, 41, 34, 27, 20, 13, 6,  7,  14, 21, 28, 35, 42, 49, 56, 57, 50, 43, 36,
    29, 22, 15, 23, 30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54,
    47, 55, 62, 63,
    /* overrun guard */
    63, 63, 63, 63, 63, 63, 63, 63, 63, 63, 63, 63, 63, 63, 63, 63};

static int vxi_jhuff_build(vxi_huff *t, const uint8_t *counts) {
    int k = 0, code = 0;
    for (int i = 0; i < 16; i++)
        for (int j = 0; j < counts[i]; j++) {
            if (k >= 256)
                return 0;
            t->size[k++] = (uint8_t)(i + 1);
        }
    t->size[k] = 0;
    k = 0;
    for (int j = 1; j <= 16; j++) {
        t->delta[j] = k - code;
        if (t->size[k] == j) {
            while (t->size[k] == j)
                t->code[k++] = (uint16_t)code++;
            if (code - 1 >= (1 << j))
                return 0;
        }
        t->maxcode[j] = code << (16 - j);
        code <<= 1;
    }
    t->maxcode[17] = 0x7fffffff;
    memset(t->fast, 0, sizeof t->fast);
    for (int i = 0; i < k; i++) {
        int s = t->size[i];
        if (s <= 9) {
            int c = t->code[i] << (9 - s), m = 1 << (9 - s);
            for (int j = 0; j < m; j++) {
                t->fast[c + j] = (uint8_t)(i + 1 > 255 ? 0 : i + 1);
                t->flen[c + j] = (uint8_t)s;
            }
        }
    }
    /* index 255 does not fit in fast (0 means none): those go the slow way */
    for (int i = 0; i < (1 << 9); i++)
        if (t->fast[i] == 0)
            t->flen[i] = 0;
    return 1;
}

static void vxi_jfill(vxi_jpeg *j) {
    while (j->nb <= 24) {
        int b = 0;
        if (!j->marker && j->p < j->end) {
            b = *j->p++;
            if (b == 0xff) {
                int c = j->p < j->end ? *j->p : 0xd9;
                while (c == 0xff && j->p < j->end) { /* fill bytes */
                    j->p++;
                    c = j->p < j->end ? *j->p : 0xd9;
                }
                if (c == 0)
                    j->p++;
                else {
                    j->marker = c;
                    b = 0;
                    j->p--; /* stay on the 0xff of the marker */
                }
            }
        }
        j->bits |= (uint32_t)b << (24 - j->nb);
        j->nb += 8;
    }
}

static int vxi_jdecode(vxi_jpeg *j, const vxi_huff *t) {
    if (j->nb < 16)
        vxi_jfill(j);
    int i = (int)(j->bits >> (32 - 9));
    int k = t->fast[i];
    if (k) {
        int s = t->flen[i];
        j->bits <<= s;
        j->nb -= s;
        return t->vals[k - 1];
    }
    uint32_t top = j->bits >> 16;
    int s;
    for (s = 1; s <= 16; s++)
        if ((int32_t)top < t->maxcode[s])
            break;
    if (s > 16) {
        j->bits <<= 16;
        j->nb -= 16;
        return -1;
    }
    int c = (int)(j->bits >> (32 - s));
    j->bits <<= s;
    j->nb -= s;
    int idx = c + t->delta[s];
    if (idx < 0 || idx > 255)
        return -1;
    return t->vals[idx];
}

static int vxi_jbits(vxi_jpeg *j, int n) {
    if (!n)
        return 0;
    if (j->nb < n)
        vxi_jfill(j);
    int v = (int)(j->bits >> (32 - n));
    j->bits <<= n;
    j->nb -= n;
    return v;
}
/* n bits as a signed value (the JPEG way) */
static int vxi_jextend(vxi_jpeg *j, int n) {
    if (!n)
        return 0;
    if (n > 16)
        return 0;
    int v = vxi_jbits(j, n);
    return v < (1 << (n - 1)) ? v - (1 << n) + 1 : v;
}

/* the inverse DCT (the slow accurate integer one, in two passes) to an 8x8 of bytes */
#define VXI_FIX(x) ((int32_t)((x)*8192 + 0.5))
static uint8_t vxi_clamp(int v) {
    return (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v);
}
static void vxi_idct(const int *in, uint8_t *out, int stride) {
    int ws[64];
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < 8; i++) {
            const int *s;
            int st;
            if (!pass) {
                s = in + i;
                st = 8;
                if (!s[8] && !s[16] && !s[24] && !s[32] && !s[40] && !s[48] && !s[56]) {
                    int dc = s[0] * 4;
                    for (int k = 0; k < 8; k++)
                        ws[k * 8 + i] = dc;
                    continue;
                }
            } else {
                s = ws + i * 8;
                st = 1;
            }
            int64_t z2 = s[2 * st], z3 = s[6 * st];
            int64_t z1 = (z2 + z3) * VXI_FIX(0.541196100);
            int64_t t2 = z1 + z3 * -VXI_FIX(1.847759065), t3 = z1 + z2 * VXI_FIX(0.765366865);
            z2 = s[0];
            z3 = s[4 * st];
            int64_t t0 = (z2 + z3) * 8192, t1 = (z2 - z3) * 8192;
            int64_t a10 = t0 + t3, a13 = t0 - t3, a11 = t1 + t2, a12 = t1 - t2;
            t0 = s[7 * st];
            t1 = s[5 * st];
            t2 = s[3 * st];
            t3 = s[1 * st];
            z1 = t0 + t3;
            z2 = t1 + t2;
            z3 = t0 + t2;
            int64_t z4 = t1 + t3, z5 = (z3 + z4) * VXI_FIX(1.175875602);
            t0 *= VXI_FIX(0.298631336);
            t1 *= VXI_FIX(2.053119869);
            t2 *= VXI_FIX(3.072711026);
            t3 *= VXI_FIX(1.501321110);
            z1 *= -VXI_FIX(0.899976223);
            z2 *= -VXI_FIX(2.562915447);
            z3 *= -VXI_FIX(1.961570560);
            z4 *= -VXI_FIX(0.390180644);
            z3 += z5;
            z4 += z5;
            t0 += z1 + z3;
            t1 += z2 + z4;
            t2 += z2 + z3;
            t3 += z1 + z4;
            int64_t r[8] = {a10 + t3, a11 + t2, a12 + t1, a13 + t0,
                            a13 - t0, a12 - t1, a11 - t2, a10 - t3};
            if (!pass) {
                for (int k = 0; k < 8; k++)
                    ws[k * 8 + i] = (int)((r[k] + (1 << 10)) >> 11);
            } else {
                for (int k = 0; k < 8; k++)
                    out[i * stride + k] =
                        vxi_clamp((int)((r[k] + ((int64_t)1 << 17)) >> 18) + 128);
            }
        }
    }
}

/* one dequantized block (natural order) into the plane of component c at block (bx, by) */
static void vxi_jput(vxi_jpeg *j, vxi_jcomp *c, int bx, int by, const int *blk) {
    int sh = j->sh, bs = 8 >> sh;
    uint8_t *dst = c->plane + (size_t)(by * bs) * (size_t)c->pw + (size_t)(bx * bs);
    if (sh == 0) {
        vxi_idct(blk, dst, c->pw);
        return;
    }
    if (sh == 3) {
        *dst = vxi_clamp(((blk[0] + 4) >> 3) + 128);
        return;
    }
    uint8_t t[64];
    vxi_idct(blk, t, 8);
    int f = 1 << sh, area = f * f;
    for (int y = 0; y < bs; y++)
        for (int x = 0; x < bs; x++) {
            int s = 0;
            for (int yy = 0; yy < f; yy++)
                for (int xx = 0; xx < f; xx++)
                    s += t[(y * f + yy) * 8 + x * f + xx];
            dst[(size_t)y * (size_t)c->pw + (size_t)x] = (uint8_t)((s + area / 2) / area);
        }
}

/* baseline: one block straight to the plane */
static int vxi_jblock_base(vxi_jpeg *j, vxi_jcomp *c, int bx, int by) {
    int coef[64];
    memset(coef, 0, sizeof coef);
    int t = vxi_jdecode(j, &j->dc[c->td]);
    if (t < 0 || t > 16)
        return 0;
    c->dcpred += vxi_jextend(j, t);
    const uint16_t *q = j->q[c->tq];
    coef[0] = c->dcpred * q[0];
    for (int k = 1; k < 64;) {
        int rs = vxi_jdecode(j, &j->ac[c->ta]);
        if (rs < 0)
            return 0;
        int r = rs >> 4, s = rs & 15;
        if (!s) {
            if (r != 15)
                break;
            k += 16;
            continue;
        }
        k += r;
        if (k > 63)
            return 0;
        coef[vxi_zz[k]] = vxi_jextend(j, s) * q[k];
        k++;
    }
    if (bx < c->bw && by < c->bh)
        vxi_jput(j, c, bx, by, coef);
    return 1;
}

/* progressive: the coefficients of one block */
static int vxi_jblock_prog(vxi_jpeg *j, vxi_jcomp *c, int bx, int by) {
    if (bx >= c->bw || by >= c->bh)
        return 1;
    int16_t *b = c->coef + ((size_t)by * (size_t)c->bw + (size_t)bx) * 64;
    if (j->ss == 0) { /* DC */
        if (j->ah == 0) {
            int t = vxi_jdecode(j, &j->dc[c->td]);
            if (t < 0 || t > 16)
                return 0;
            c->dcpred += vxi_jextend(j, t);
            b[0] = (int16_t)(c->dcpred * (1 << j->al));
        } else if (vxi_jbits(j, 1))
            b[0] = (int16_t)(b[0] | (1 << j->al));
        return 1;
    }
    /* AC */
    if (j->ah == 0) {
        if (c->eobrun) {
            c->eobrun--;
            return 1;
        }
        for (int k = j->ss; k <= j->se;) {
            int rs = vxi_jdecode(j, &j->ac[c->ta]);
            if (rs < 0)
                return 0;
            int r = rs >> 4, s = rs & 15;
            if (!s) {
                if (r < 15) {
                    c->eobrun = (1 << r) - 1;
                    if (r)
                        c->eobrun += vxi_jbits(j, r);
                    break;
                }
                k += 16;
                continue;
            }
            k += r;
            if (k > 63)
                return 0;
            b[vxi_zz[k]] = (int16_t)(vxi_jextend(j, s) * (1 << j->al));
            k++;
        }
        return 1;
    }
    /* AC refinement */
    int p1 = 1 << j->al, m1 = -1 * (1 << j->al);
    int k = j->ss;
    if (!c->eobrun) {
        for (; k <= j->se;) {
            int rs = vxi_jdecode(j, &j->ac[c->ta]);
            if (rs < 0)
                return 0;
            int r = rs >> 4, s = rs & 15, v = 0;
            if (!s) {
                if (r < 15) {
                    c->eobrun = 1 << r;
                    if (r)
                        c->eobrun += vxi_jbits(j, r);
                    break;
                }
            } else
                v = vxi_jbits(j, 1) ? p1 : m1;
            /* skip r zero coefficients, refining the non-zero ones on the way */
            while (k <= j->se) {
                int16_t *z = &b[vxi_zz[k]];
                if (*z) {
                    if (vxi_jbits(j, 1) && !(*z & p1))
                        *z = (int16_t)(*z >= 0 ? *z + p1 : *z + m1);
                } else {
                    if (r == 0) {
                        if (v)
                            *z = (int16_t)v;
                        k++;
                        break;
                    }
                    r--;
                }
                k++;
            }
        }
    }
    if (c->eobrun) {
        for (; k <= j->se; k++) {
            int16_t *z = &b[vxi_zz[k]];
            if (*z && vxi_jbits(j, 1) && !(*z & p1))
                *z = (int16_t)(*z >= 0 ? *z + p1 : *z + m1);
        }
        c->eobrun--;
    }
    return 1;
}

static void vxi_jreset(vxi_jpeg *j) {
    j->bits = 0;
    j->nb = 0;
    j->marker = 0;
    for (int i = 0; i < 4; i++) {
        j->c[i].dcpred = 0;
        j->c[i].eobrun = 0;
    }
}

/* after an interval: on to the RST marker, past it */
static int vxi_jrestart(vxi_jpeg *j) {
    if (!j->marker) {
        /* find the marker */
        while (j->p + 1 < j->end && !(j->p[0] == 0xff && j->p[1] != 0 && j->p[1] != 0xff))
            j->p++;
        if (j->p + 1 >= j->end)
            return 0;
        j->marker = j->p[1];
    }
    if (j->marker >= 0xd0 && j->marker <= 0xd7) {
        j->p += 2;
        vxi_jreset(j);
        return 1;
    }
    return 0;
}

static int vxi_jscan(vxi_jpeg *j) {
    vxi_jreset(j);
    int n = 0;
    if (j->ns == 1) {
        /* one component: its own blocks, only as many as it really has */
        vxi_jcomp *c = &j->c[j->sc[0]];
        int cw = (j->w * c->h + j->hmax - 1) / j->hmax, ch = (j->h * c->v + j->vmax - 1) / j->vmax;
        int bw = (cw + 7) / 8, bh = (ch + 7) / 8;
        for (int by = 0; by < bh; by++)
            for (int bx = 0; bx < bw; bx++) {
                if (j->restart && n && n % j->restart == 0 && !vxi_jrestart(j))
                    return 1;
                n++;
                if (!(j->progressive ? vxi_jblock_prog(j, c, bx, by)
                                     : vxi_jblock_base(j, c, bx, by)))
                    return 0;
            }
        return 1;
    }
    for (int my = 0; my < j->mcuy; my++)
        for (int mx = 0; mx < j->mcux; mx++) {
            if (j->restart && n && n % j->restart == 0 && !vxi_jrestart(j))
                return 1;
            n++;
            for (int s = 0; s < j->ns; s++) {
                vxi_jcomp *c = &j->c[j->sc[s]];
                for (int y = 0; y < c->v; y++)
                    for (int x = 0; x < c->h; x++) {
                        int bx = mx * c->h + x, by = my * c->v + y;
                        if (!(j->progressive ? vxi_jblock_prog(j, c, bx, by)
                                             : vxi_jblock_base(j, c, bx, by)))
                            return 0;
                    }
            }
        }
    return 1;
}

/* the header up to the frame; 1 when the size is known */
static int vxi_jframe(vxi_jpeg *j, const uint8_t *s, size_t len, int prog) {
    if (len < 6 || s[0] != 8)
        return 0;
    j->h = s[1] << 8 | s[2];
    j->w = s[3] << 8 | s[4];
    j->nc = s[5];
    if (!(j->nc == 1 || j->nc == 3 || j->nc == 4) || len < 6 + (size_t)j->nc * 3)
        return 0;
    if (!vxi_dims_ok(j->w, j->h))
        return 0;
    j->progressive = prog;
    j->hmax = j->vmax = 1;
    for (int i = 0; i < j->nc; i++) {
        vxi_jcomp *c = &j->c[i];
        c->id = s[6 + i * 3];
        c->h = s[7 + i * 3] >> 4;
        c->v = s[7 + i * 3] & 15;
        c->tq = s[8 + i * 3] & 3;
        if (c->h < 1 || c->h > 4 || c->v < 1 || c->v > 4)
            return 0;
        if (c->h > j->hmax)
            j->hmax = c->h;
        if (c->v > j->vmax)
            j->vmax = c->v;
    }
    for (int i = 0; i < j->nc; i++)
        if (j->hmax % j->c[i].h || j->vmax % j->c[i].v)
            return 0;
    j->mcux = (j->w + 8 * j->hmax - 1) / (8 * j->hmax);
    j->mcuy = (j->h + 8 * j->vmax - 1) / (8 * j->vmax);
    for (int i = 0; i < j->nc; i++) {
        vxi_jcomp *c = &j->c[i];
        c->bw = j->mcux * c->h;
        c->bh = j->mcuy * c->v;
        c->pw = c->bw * (8 >> j->sh);
        c->ph = c->bh * (8 >> j->sh);
    }
    return 1;
}

/* fancy upsampling of one output row of a component, like libjpeg's triangle filter for
   2x1 and 2x2; nearest for other factors */
static void vxi_jup(const vxi_jcomp *c, int fx, int fy, int y, int w, uint8_t *o) {
    int py = y / fy;
    const uint8_t *r0 = c->plane + (size_t)py * (size_t)c->pw;
    if (fx == 1 && fy == 1) {
        memcpy(o, r0, (size_t)w);
        return;
    }
    int maxy = c->ph - 1;
    if (fy == 2 && (fx == 1 || fx == 2)) {
        /* the nearer and the farther row */
        int oy = (y & 1) ? py + 1 : py - 1;
        if (oy < 0)
            oy = 0;
        if (oy > maxy)
            oy = maxy;
        const uint8_t *r1 = c->plane + (size_t)oy * (size_t)c->pw;
        if (fx == 1) {
            for (int x = 0; x < w; x++)
                o[x] = (uint8_t)((3 * r0[x] + r1[x] + 2) >> 2);
            return;
        }
        int n = (w + 1) / 2;
        for (int x = 0; x < n; x++) {
            int t = 3 * r0[x] + r1[x];
            int tl = x ? 3 * r0[x - 1] + r1[x - 1] : t;
            int tr = x + 1 < c->pw ? 3 * r0[x + 1] + r1[x + 1] : t;
            o[2 * x] = (uint8_t)((3 * t + tl + 8) >> 4);
            if (2 * x + 1 < w)
                o[2 * x + 1] = (uint8_t)((3 * t + tr + 7) >> 4);
        }
        return;
    }
    if (fy == 1 && fx == 2) {
        int n = (w + 1) / 2;
        for (int x = 0; x < n; x++) {
            int t = r0[x];
            int tl = x ? r0[x - 1] : t, tr = x + 1 < c->pw ? r0[x + 1] : t;
            o[2 * x] = (uint8_t)((3 * t + tl + 2) >> 2);
            if (2 * x + 1 < w)
                o[2 * x + 1] = (uint8_t)((3 * t + tr + 2) >> 2);
        }
        return;
    }
    for (int x = 0; x < w; x++)
        o[x] = r0[x / fx];
}

static uint8_t vxi_mul8(int x, int y) {
    unsigned t = (unsigned)(x * y + 128);
    return (uint8_t)((t + (t >> 8)) >> 8);
}

static uint8_t *vxi_jpeg_load(const uint8_t *d, size_t n, int *pw, int *ph, int sh, int info_only) {
    if (n < 4 || d[0] != 0xff || d[1] != 0xd8)
        return NULL;
    static vxi_jpeg jj; /* big; one at a time */
    vxi_jpeg *j = &jj;
    memset(j, 0, sizeof *j);
    j->sh = sh < 0 ? 0 : sh > 3 ? 3 : sh;
    j->adobe = -1;
    size_t p = 2;
    int frame = 0;
    uint8_t *out = NULL;
    int ok = 0;
    /* all allocations: out, then planes / coefficients; freed in reverse */
    for (;;) {
        while (p < n && d[p] != 0xff)
            p++;
        while (p < n && d[p] == 0xff)
            p++;
        if (p >= n)
            break;
        int m = d[p++];
        if (m == 0xd9)
            break;
        if (m >= 0xd0 && m <= 0xd7)
            continue;
        if (p + 2 > n)
            break;
        size_t len = (size_t)(d[p] << 8 | d[p + 1]);
        if (len < 2 || p + len > n)
            break;
        const uint8_t *s = d + p + 2;
        size_t sl = len - 2;
        p += len;
        if (m == 0xc0 || m == 0xc1 || m == 0xc2) {
            if (frame || !vxi_jframe(j, s, sl, m == 0xc2))
                goto fail;
            frame = 1;
            int fw = (j->w + (1 << j->sh) - 1) >> j->sh, fh = (j->h + (1 << j->sh) - 1) >> j->sh;
            *pw = fw;
            *ph = fh;
            if (info_only)
                return (uint8_t *)d;
            out = vxi_alloc((size_t)fw, (size_t)fh, 4);
            if (!out)
                goto fail;
            for (int i = 0; i < j->nc; i++) {
                vxi_jcomp *c = &j->c[i];
                c->plane = vxi_alloc((size_t)c->pw, (size_t)c->ph, 1);
                if (!c->plane)
                    goto fail;
                memset(c->plane, 128, (size_t)c->pw * (size_t)c->ph);
                if (j->progressive) {
                    c->coef = vxi_alloc((size_t)c->bw * (size_t)c->bh, 64, sizeof(int16_t));
                    if (!c->coef)
                        goto fail;
                    memset(c->coef, 0, (size_t)c->bw * (size_t)c->bh * 64 * sizeof(int16_t));
                }
            }
        } else if (m >= 0xc3 && m <= 0xcf && m != 0xc4 && m != 0xc8 && m != 0xcc)
            goto fail; /* lossless, hierarchical or arithmetic: not supported */
        else if (m == 0xdb) {
            size_t i = 0;
            while (i < sl) {
                int pq = s[i] >> 4, tq = s[i] & 3;
                i++;
                if (i + (pq ? 128u : 64u) > sl)
                    goto fail;
                for (int k = 0; k < 64; k++)
                    j->q[tq][k] = pq ? (uint16_t)(s[i + 2 * k] << 8 | s[i + 2 * k + 1]) : s[i + k];
                i += pq ? 128 : 64;
            }
        } else if (m == 0xc4) {
            size_t i = 0;
            while (i + 17 <= sl) {
                int tc = s[i] >> 4, th = s[i] & 3, tot = 0;
                for (int k = 0; k < 16; k++)
                    tot += s[i + 1 + k];
                if (tot > 256 || i + 17 + (size_t)tot > sl)
                    goto fail;
                vxi_huff *t = tc ? &j->ac[th] : &j->dc[th];
                memcpy(t->vals, s + i + 17, (size_t)tot);
                if (!vxi_jhuff_build(t, s + i + 1))
                    goto fail;
                i += 17 + (size_t)tot;
            }
        } else if (m == 0xdd) {
            if (sl >= 2)
                j->restart = s[0] << 8 | s[1];
        } else if (m == 0xee) {
            if (sl >= 12 && !memcmp(s, "Adobe", 5))
                j->adobe = s[11];
        } else if (m == 0xe0) {
            if (sl >= 5 && !memcmp(s, "JFIF", 5))
                j->jfif = 1;
        } else if (m == 0xda) {
            if (!frame || !sl)
                goto fail;
            j->ns = s[0];
            if (j->ns < 1 || j->ns > 4 || sl < 4 + (size_t)j->ns * 2)
                goto fail;
            for (int i = 0; i < j->ns; i++) {
                int id = s[1 + i * 2], k;
                for (k = 0; k < j->nc; k++)
                    if (j->c[k].id == id)
                        break;
                if (k == j->nc)
                    goto fail;
                j->sc[i] = k;
                j->c[k].td = s[2 + i * 2] >> 4 & 3;
                j->c[k].ta = s[2 + i * 2] & 3;
            }
            const uint8_t *t = s + 1 + j->ns * 2;
            j->ss = t[0];
            j->se = t[1];
            j->ah = t[2] >> 4;
            j->al = t[2] & 15;
            if (j->progressive) {
                if (j->ss > 63 || j->se > 63 || j->ss > j->se || (j->ss && j->ns != 1) ||
                    j->al > 13)
                    goto fail;
            }
            j->p = d + p;
            j->end = d + n;
            ok = 1;
            if (!vxi_jscan(j)) /* broken data: show what came so far */
                break;
            /* on after the scan data: the next marker */
            p = (size_t)(j->p - d);
            while (p + 1 < n && !(d[p] == 0xff && d[p + 1] != 0 && !(d[p + 1] >= 0xd0 && d[p + 1] <= 0xd7) && d[p + 1] != 0xff))
                p++;
        }
    }
    if (!frame || !ok)
        goto fail;
    if (j->progressive)
        for (int i = 0; i < j->nc; i++) {
            vxi_jcomp *c = &j->c[i];
            const uint16_t *q = j->q[c->tq];
            for (int by = 0; by < c->bh; by++)
                for (int bx = 0; bx < c->bw; bx++) {
                    const int16_t *b = c->coef + ((size_t)by * (size_t)c->bw + (size_t)bx) * 64;
                    int blk[64];
                    for (int k = 0; k < 64; k++)
                        blk[vxi_zz[k]] = b[vxi_zz[k]] * q[k];
                    vxi_jput(j, c, bx, by, blk);
                }
        }
    {
        int fw = *pw, fh = *ph;
        uint8_t *rows = vxi_alloc((size_t)fw, 4, 1);
        if (!rows)
            goto fail;
        int rgb = j->nc == 3 &&
                  ((j->c[0].id == 'R' && j->c[1].id == 'G' && j->c[2].id == 'B') ||
                   (j->adobe == 0 && !j->jfif));
        for (int y = 0; y < fh; y++) {
            uint8_t *cr[4];
            for (int i = 0; i < j->nc; i++) {
                cr[i] = rows + (size_t)i * (size_t)fw;
                vxi_jup(&j->c[i], j->hmax / j->c[i].h, j->vmax / j->c[i].v, y, fw, cr[i]);
            }
            uint8_t *o = out + (size_t)y * (size_t)fw * 4;
            for (int x = 0; x < fw; x++, o += 4) {
                int r, g, b;
                if (j->nc == 1)
                    r = g = b = cr[0][x];
                else if (rgb) {
                    r = cr[0][x];
                    g = cr[1][x];
                    b = cr[2][x];
                } else if (j->nc == 4 && j->adobe == 0) {
                    int k = cr[3][x];
                    r = vxi_mul8(cr[0][x], k);
                    g = vxi_mul8(cr[1][x], k);
                    b = vxi_mul8(cr[2][x], k);
                } else {
                    /* YCbCr in fixed point (16 bits after the point) */
                    int Y = cr[0][x] << 16, cb = cr[1][x] - 128, crr = cr[2][x] - 128;
                    r = (Y + 91881 * crr + 32768) >> 16;
                    g = (Y - 22554 * cb - 46802 * crr + 32768) >> 16;
                    b = (Y + 116130 * cb + 32768) >> 16;
                    r = vxi_clamp(r);
                    g = vxi_clamp(g);
                    b = vxi_clamp(b);
                    if (j->nc == 4 && j->adobe == 2) {
                        int k = cr[3][x];
                        r = vxi_mul8(255 - r, k);
                        g = vxi_mul8(255 - g, k);
                        b = vxi_mul8(255 - b, k);
                    }
                }
                o[0] = (uint8_t)r;
                o[1] = (uint8_t)g;
                o[2] = (uint8_t)b;
                o[3] = 255;
            }
        }
        VXI_FREE(rows);
    }
    for (int i = j->nc - 1; i >= 0; i--) {
        if (j->c[i].coef)
            VXI_FREE(j->c[i].coef);
        if (j->c[i].plane)
            VXI_FREE(j->c[i].plane);
    }
    return out;
fail:
    if (frame && info_only)
        return (uint8_t *)d;
    for (int i = 3; i >= 0; i--) {
        if (j->c[i].coef)
            VXI_FREE(j->c[i].coef);
        if (j->c[i].plane)
            VXI_FREE(j->c[i].plane);
    }
    if (out)
        VXI_FREE(out);
    return NULL;
}

/* ---------------------------------------------------------------- all */

static uint8_t *vxi_load(const uint8_t *d, int n, int *w, int *h, int sh) {
    if (n <= 0)
        return NULL;
    size_t sz = (size_t)n;
    if (vxi_is_png(d, sz))
        return vxi_png(d, sz, w, h, 0);
    if (d[0] == 0xff && sz > 1 && d[1] == 0xd8)
        return vxi_jpeg_load(d, sz, w, h, sh, 0);
    if (vxi_is_gif(d, sz))
        return vxi_gif(d, sz, w, h, 0);
    if (vxi_is_bmp(d, sz))
        return vxi_bmp(d, sz, w, h, 0);
    return NULL;
}

static int vxi_info(const uint8_t *d, int n, int *w, int *h) {
    if (n <= 0)
        return 0;
    size_t sz = (size_t)n;
    if (vxi_is_png(d, sz))
        return vxi_png(d, sz, w, h, 1) != NULL;
    if (d[0] == 0xff && sz > 1 && d[1] == 0xd8)
        return vxi_jpeg_load(d, sz, w, h, 0, 1) != NULL;
    if (vxi_is_gif(d, sz))
        return vxi_gif(d, sz, w, h, 1) != NULL;
    if (vxi_is_bmp(d, sz))
        return vxi_bmp(d, sz, w, h, 1) != NULL;
    return 0;
}
#endif
