/* vxdec: unpacks data from the network, built into the system. Runs as a ring 3 program without a
 * window and without file access. A malicious image can at most crash this helper. The kernel
 * checks everything it gets back. Mode 0: image (PNG, JPEG, GIF, BMP) -> 256-colour pixels, 4x8 per
 * text cell. Mode 1: gzip -> plain data. */
#ifdef VXDEC_LIB
/* Built into a program (image viewer, browser): it supplies out(), a_malloc, a_free, a_realloc */
#include <string.h>
#else
#include "violyx.h"
#include <string.h>
static inline long in_size(void) {
    return vx_sys(19, 0, 0, 0);
}
static inline long in_arg(int i) {
    return vx_sys(19, 0, i, 0);
}
static inline void in_read(void *b, long n) {
    vx_sys(19, (long)b, n, 0);
}
static inline void out(const void *b, long n, int flag) {
    vx_sys(20, (long)b, n, flag);
}
/* Heap: stb_image rarely frees memory, a bump pointer is enough */
typedef struct {
    size_t n;
    size_t pad;
} blk;
static char *hp, *he, *last;
static void *a_malloc(size_t n) {
    n = (n + 15) & ~(size_t)15;
    if (n > (size_t)60 << 20)
        return 0;
    while ((size_t)(he - hp) < n + sizeof(blk)) {
        size_t g = n + sizeof(blk) > (1 << 20) ? n + sizeof(blk) : (1 << 20);
        char *p = vx_alloc(g);
        if (!p)
            return 0;
        if (!hp)
            hp = p;
        else if (p != he)
            return 0;
        he = p + ((g + 4095) & ~(size_t)4095);
    }
    blk *b = (blk *)hp;
    b->n = n;
    last = hp;
    hp += n + sizeof(blk);
    return b + 1;
}
static void a_free(void *p) {
    if (!p)
        return;
    blk *b = (blk *)p - 1;
    if ((char *)b == last) {
        hp = last;
        last = 0;
    }
}
static void *a_realloc(void *p, size_t n) {
    if (!p)
        return a_malloc(n);
    blk *b = (blk *)p - 1;
    if (n <= b->n)
        return p;
    size_t o = b->n;
    void *q = a_malloc(n);
    if (q)
        memcpy(q, p, o);
    return q;
}
#endif
#define STBI_MALLOC  a_malloc
#define STBI_FREE    a_free
#define STBI_REALLOC a_realloc
#define STBI_NO_STDIO
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#define STBI_NO_PSD
#define STBI_NO_TGA
#define STBI_NO_PIC
#define STBI_NO_PNM
#define STBI_NO_FAILURE_STRINGS
#define STBI_NO_THREAD_LOCALS
#define STBI_MAX_DIMENSIONS 30000 /* JPEG photos; other formats stay below 12 megapixels */
#define STBI_ASSERT(x)      ((void)0)
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#pragma GCC diagnostic ignored "-Wunused-function"
#include "stb_image.h"
#ifdef VXDEC_WEBP
/* WebP through libwebp (decoder only, plain C) */
#include "src/webp/decode.h"
static int is_webp(const uint8_t *in, int n) {
    return n >= 16 && !memcmp(in, "RIFF", 4) && !memcmp(in + 8, "WEBP", 4);
}
#else
#define is_webp(in, n) 0
#endif
static int px_info(const uint8_t *in, int n, int *w, int *h) {
    int c;
#ifdef VXDEC_WEBP
    if (is_webp(in, n))
        return WebPGetInfo(in, (size_t)n, w, h);
#endif
    return stbi_info_from_memory(in, n, w, h, &c);
}
static int is_jpeg(const uint8_t *in, int n) {
    return n >= 4 && in[0] == 0xff && in[1] == 0xd8 && !is_webp(in, n);
}
/* sh > 0 decodes a JPEG at 1/2, 1/4 or 1/8 of its size: a photo of any size then needs little
 * memory (w and h receive the smaller size) */
static uint8_t *px_load(const uint8_t *in, int n, int *w, int *h, int sh) {
    int c;
#ifdef VXDEC_WEBP
    if (is_webp(in, n))
        return WebPDecodeRGBA(in, (size_t)n, w, h);
#endif
    stbi__vx_shift = is_jpeg(in, n) ? sh : 0;
    uint8_t *p = stbi_load_from_memory(in, n, w, h, &c, 4);
    stbi__vx_shift = 0;
    return p;
}
static void px_free(const uint8_t *in, int n, uint8_t *p) {
#ifdef VXDEC_WEBP
    if (is_webp(in, n)) {
        WebPFree(p);
        return;
    }
#endif
    stbi_image_free(p);
}
#define MINPX 32
static int cube(int v) {
    return v < 48 ? 0 : v < 115 ? 1 : (v - 35) / 40;
}
static const uint8_t L[6] = {0, 95, 135, 175, 215, 255};
static int sq(int v) {
    return v * v;
}
static uint8_t nearest(int r, int g, int b) {
    if (r < 0)
        r = 0;
    if (r > 255)
        r = 255;
    if (g < 0)
        g = 0;
    if (g > 255)
        g = 255;
    if (b < 0)
        b = 0;
    if (b > 255)
        b = 255;
    int cr = cube(r), cg = cube(g), cb = cube(b);
    int d = sq(r - L[cr]) + sq(g - L[cg]) + sq(b - L[cb]);
    int q = (r * 3 + g * 6 + b) / 10, gi = (q - 3) / 10;
    if (gi < 0)
        gi = 0;
    if (gi > 23)
        gi = 23;
    int v = 8 + 10 * gi, e = sq(r - v) + sq(g - v) + sq(b - v);
    return e < d ? (uint8_t)(232 + gi) : (uint8_t)(16 + 36 * cr + 6 * cg + cb);
}
/* Too large to decode: modes 2 and 3 answer with a header of 0 x 0 cells and the size */
static void too_big(int mode, int hd, int w, int h) {
    if (mode < 2)
        return;
    uint8_t o[12] = {0, 0, 0, 0, (uint8_t)w, (uint8_t)(w >> 8), (uint8_t)h, (uint8_t)(h >> 8)};
    out(o, hd, 0);
}
/* Mode 0 (browser): 4-byte header, tiny images are skipped. Mode 2 (image viewer): 12-byte header
 * that also holds the original and the shown size; bit 24 of bg enlarges small images to fit, bit
 * 25 fills the whole area and cuts off what sticks out (for a background). */
/* Mode 3 (Paint): exactly maxc x maxr pixels, cut to fill an area whose sides are in the ratio
 * bg>>16 : bg&0xffff (the shape of the screen), 12-byte header like mode 2. */
/* Mode 4: the 24x24 picture icon of a program, made exactly like cc does it (system/cc/icon.c):
 * the picture stretched to 24x24, each pixel the average of its part, transparent where less
 * than half covered (0), the others the nearest of the 240 colours, without dithering. */
static void icon24(const uint8_t *in, int n) {
    int w, h;
    if (!px_info(in, n, &w, &h) || w < 1 || h < 1 || (long)w * h > 12000000L)
        return;
    int lw = w, lh = h;
    uint8_t *p = px_load(in, n, &lw, &lh, 0);
    if (!p)
        return;
    uint8_t o[576];
    for (int y = 0; y < 24; y++)
        for (int x = 0; x < 24; x++) {
            int x0 = x * lw / 24, x1 = (x + 1) * lw / 24, y0 = y * lh / 24, y1 = (y + 1) * lh / 24;
            if (x1 <= x0)
                x1 = x0 + 1;
            if (y1 <= y0)
                y1 = y0 + 1;
            long r = 0, g = 0, b = 0, a = 0, k = 0;
            for (int j = y0; j < y1; j++)
                for (int i = x0; i < x1; i++) {
                    const uint8_t *q = p + ((long)j * lw + i) * 4;
                    r += q[0] * q[3];
                    g += q[1] * q[3];
                    b += q[2] * q[3];
                    a += q[3];
                    k++;
                }
            uint8_t best = 0;
            if (a >= k * 128) {
                int R = (int)(r / a), G = (int)(g / a), B = (int)(b / a);
                long bd = -1;
                for (int c = 16; c < 256; c++) {
                    int cr, cg, cb;
                    if (c < 232) {
                        cr = L[(c - 16) / 36];
                        cg = L[(c - 16) / 6 % 6];
                        cb = L[(c - 16) % 6];
                    } else
                        cr = cg = cb = 8 + 10 * (c - 232);
                    long d = (long)(cr - R) * (cr - R) + (long)(cg - G) * (cg - G) + (long)(cb - B) * (cb - B);
                    if (bd < 0 || d < bd) {
                        bd = d;
                        best = (uint8_t)c;
                    }
                }
            }
            o[y * 24 + x] = best;
        }
    px_free(in, n, p);
    out(o, 576, 0);
}
static void image(int mode, const uint8_t *in, int n, int maxc, int maxr, uint32_t bg) {
    if (mode == 4) {
        icon24(in, n);
        return;
    }
    int w, h, hd = mode >= 2 ? 12 : 4, up = mode == 2 && (bg >> 24) & 1,
                 cover = mode == 2 && (bg >> 25) & 1;
    long aw = mode == 3 ? (long)(bg >> 16) : 0, ah = mode == 3 ? (long)(bg & 0xffff) : 0;
    if (mode == 3) {
        if (maxc < 1 || maxr < 1 || maxc > 400 || maxr > 400)
            return;
        if (aw < 1 || ah < 1) {
            aw = maxc;
            ah = maxr;
        }
        bg = 0;
    }
    if (!px_info(in, n, &w, &h) || w < 1 || h < 1)
        return;
    /* Most formats are decoded whole, so they may have up to 12 megapixels. JPEG photos are decoded
     * at a smaller scale when they are big, so they can be much larger. */
    int jpg = is_jpeg(in, n);
    if ((long)w * h > (jpg ? 400000000L : 12000000L)) {
        too_big(mode, hd, w, h);
        return;
    }
    if (mode == 0 && (w < MINPX || h < MINPX)) {
        uint8_t z[4] = {0, 0, 0, 0};
        out(z, 4, 0);
        return;
    }
    /* A cell has 4x8 pixels. Small images stay 1:1, large ones are scaled down to fit, the rest
     * stays background. */
    long dw = w, dh = h, sx = 0, sy = 0, sw = w, sh = h; /* the part of the image used */
    if (mode == 3) {
        dw = maxc;
        dh = maxr;
        if ((long)w * ah > (long)h * aw) {
            sw = h * aw / ah;
            sx = (w - sw) / 2;
        } else {
            sh = w * ah / aw;
            sy = (h - sh) / 2;
        }
        if (sw < 1)
            sw = 1;
        if (sh < 1)
            sh = 1;
    } else if (cover) {
        dw = maxc * 4;
        dh = maxr * 8;
        if ((long)w * dh > (long)h * dw) { /* wider than the area: cut left and right */
            sw = h * dw / dh;
            sx = (w - sw) / 2;
        } else {
            sh = w * dh / dw;
            sy = (h - sh) / 2;
        }
        if (sw < 1)
            sw = 1;
        if (sh < 1)
            sh = 1;
    } else if (up && dw < maxc * 4 && dh < maxr * 8) {
        if (dw * maxr * 8 > dh * maxc * 4) {
            dh = dh * maxc * 4 / dw;
            dw = maxc * 4;
        } else {
            dw = dw * maxr * 8 / dh;
            dh = maxr * 8;
        }
    }
    if (mode != 3 && dw > maxc * 4) {
        dh = dh * maxc * 4 / dw;
        dw = maxc * 4;
    }
    if (mode != 3 && dh > maxr * 8) {
        dw = dw * maxr * 8 / dh;
        dh = maxr * 8;
    }
    if (dw < 1)
        dw = 1;
    if (dh < 1)
        dh = 1;
    /* a big JPEG: decode it only as large as needed, at least as large as it is shown */
    int scale = 0;
    if (jpg)
        while (scale < 3 && (sw >> (scale + 1)) >= dw && (sh >> (scale + 1)) >= dh)
            scale++;
    int lw = w, lh = h;
    uint8_t *p = px_load(in, n, &lw, &lh, scale);
    if (!p) {
        if ((long)w * h > 12000000L)
            too_big(mode, hd, w, h); /* a progressive JPEG needs all of it at once */
        return;
    }
    if (lw != w || lh != h) { /* the part used, in the smaller picture */
        sx = sx * lw / w;
        sy = sy * lh / h;
        sw = sw * lw / w;
        sh = sh * lh / h;
        if (sw < 1)
            sw = 1;
        if (sh < 1)
            sh = 1;
        if (sx + sw > lw)
            sx = lw - sw;
        if (sy + sh > lh)
            sy = lh - sh;
    }
    long cols = (dw + 3) / 4, rows = (dh + 7) / 8;
    long pw = cols * 4, ph = rows * 8;
    if (mode == 3) {
        cols = pw = dw;
        rows = ph = dh;
    } else if (cols > 240 || rows > 100) {
        px_free(in, n, p);
        return;
    }
    uint8_t *o = a_malloc(hd + pw * ph);
    int *rgb = a_malloc(dw * dh * 4 * sizeof(int));
    short *er = a_malloc((dw + 2) * 6 * sizeof(short));
    if (!o || !rgb || !er) {
        a_free(er);
        a_free(rgb);
        a_free(o);
        px_free(in, n, p);
        return;
    }
    o[0] = (uint8_t)cols;
    o[1] = (uint8_t)(cols >> 8);
    o[2] = (uint8_t)rows;
    o[3] = (uint8_t)(rows >> 8);
    o[4] = (uint8_t)w;
    o[5] = (uint8_t)(w >> 8);
    o[6] = (uint8_t)h;
    o[7] = (uint8_t)(h >> 8);
    o[8] = (uint8_t)dw;
    o[9] = (uint8_t)(dw >> 8);
    o[10] = (uint8_t)dh;
    o[11] = (uint8_t)(dh >> 8);
    memset(o + hd, mode == 3 ? 16 : 2, pw * ph);
    int br = (bg >> 16) & 255, bgg = (bg >> 8) & 255, bb = bg & 255;
    for (long y = 0; y < dh; y++) {
        long y0 = sy + y * sh / dh, y1 = sy + (y + 1) * sh / dh;
        if (y1 <= y0)
            y1 = y0 + 1;
        for (long x = 0; x < dw; x++) {
            long x0 = sx + x * sw / dw, x1 = sx + (x + 1) * sw / dw;
            if (x1 <= x0)
                x1 = x0 + 1;
            long sr = 0, sg = 0, sb = 0, sa = 0, cnt = 0;
            for (long j = y0; j < y1; j++) {
                const uint8_t *q = p + (j * lw + x0) * 4;
                for (long i = x0; i < x1; i++, q += 4) {
                    int a = q[3];
                    sr += (q[0] * a + br * (255 - a)) / 255;
                    sg += (q[1] * a + bgg * (255 - a)) / 255;
                    sb += (q[2] * a + bb * (255 - a)) / 255;
                    sa += a;
                    cnt++;
                }
            }
            int *t = rgb + (y * dw + x) * 4;
            t[0] = (int)(sr / cnt);
            t[1] = (int)(sg / cnt);
            t[2] = (int)(sb / cnt);
            t[3] = (int)(sa / cnt);
        }
    }
    /* Error diffusion: makes gradients in 256 colours look smoother */
    memset(er, 0, (dw + 2) * 6 * sizeof(short));
    short *e0 = er, *e1 = er + (dw + 2) * 3;
    for (long y = 0; y < dh; y++) {
        memset(e1, 0, (dw + 2) * 3 * sizeof(short));
        for (long x = 0; x < dw; x++) {
            int *t = rgb + (y * dw + x) * 4;
            if (t[3] < 16)
                continue;
            int want[3];
            for (int k = 0; k < 3; k++)
                want[k] = t[k] + e0[(x + 1) * 3 + k] / 16;
            uint8_t i = nearest(want[0], want[1], want[2]);
            o[hd + y * pw + x] = i;
            int got[3];
            if (i >= 232)
                got[0] = got[1] = got[2] = 8 + 10 * (i - 232);
            else {
                int v = i - 16;
                got[0] = L[v / 36];
                got[1] = L[(v / 6) % 6];
                got[2] = L[v % 6];
            }
            for (int k = 0; k < 3; k++) {
                int d = (want[k] - got[k]) * 3 / 4;
                if (d > 60)
                    d = 60;
                if (d < -60)
                    d = -60;
                e0[(x + 2) * 3 + k] += (short)(d * 7);
                e1[x * 3 + k] += (short)(d * 3);
                e1[(x + 1) * 3 + k] += (short)(d * 5);
                e1[(x + 2) * 3 + k] += (short)d;
            }
        }
        short *s = e0;
        e0 = e1;
        e1 = s;
    }
    out(o, hd + pw * ph, 0);
    a_free(er); /* matters when the decoder is built into a program */
    a_free(rgb);
    a_free(o);
    px_free(in, n, p);
}
static void gunzip(const uint8_t *in, long n, long cap) {
    if (n < 18 || in[0] != 0x1F || in[1] != 0x8B || in[2] != 8)
        return;
    int fl = in[3];
    long i = 10;
    if (fl & 0xE0)
        return;
    if (fl & 4) {
        if (i + 2 > n)
            return;
        i += 2 + (in[i] | in[i + 1] << 8);
    }
    if (fl & 8) {
        while (i < n && in[i])
            i++;
        i++;
    }
    if (fl & 16) {
        while (i < n && in[i])
            i++;
        i++;
    }
    if (fl & 2)
        i += 2;
    if (i >= n)
        return;
    char *o = a_malloc((size_t)cap);
    if (!o)
        return;
    stbi__zbuf z;
    z.zbuffer = (stbi_uc *)in + i;
    z.zbuffer_end = (stbi_uc *)in + n;
    int ok = stbi__do_zlib(&z, o, (int)cap, 0, 0);
    long l = z.zout_start ? z.zout - z.zout_start : 0;
    if (l > 0 || ok)
        out(o, l, !ok);
    a_free(o);
}
#ifndef VXDEC_LIB
int main(void) {
    long n = in_size();
    int mode = (int)in_arg(1);
    long a1 = in_arg(2), a2 = in_arg(3), a3 = in_arg(4);
    if (n <= 0 || n > (48L << 20))
        return 0;
    uint8_t *in = vx_alloc((size_t)n + 64);
    if (!in)
        return 0;
    in_read(in, n);
    memset(in + n, 0, 64);
    if (mode == 0 || mode == 2 || mode == 3)
        image(mode, in, (int)n, (int)a1, (int)a2, (uint32_t)a3);
    else if (mode == 1)
        gunzip(in, n, a1);
    return 0;
}
#endif
