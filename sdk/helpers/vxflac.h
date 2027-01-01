/* vxflac.h: a FLAC decoder (all block sizes, 4 to 32 bits, up to 8 channels, fixed and LPC
 * prediction, both Rice codings), from memory or through a read function.
 *
 *   vxf *vxf_open_mem(data, n)                 the file in memory (it must stay there)
 *   vxf *vxf_open(read, seek, user)            read(user, buf, n) -> bytes; seek(user, pos) -> 1/0
 *   v->channels, v->rate, v->bits, v->total    total: frames, 0 if not known
 *   long vxf_read_s16(v, out, n)               up to n frames, all channels interleaved, 16 bit
 *   int vxf_seek(v, frame)                     exact to the frame (needs seek or memory)
 *   void vxf_close(v)
 *
 * An ID3v2 tag in front is skipped. 16-bit output keeps the upper 16 bits of deeper samples.
 * Header only; needs malloc and free.
 * SPDX-License-Identifier: BSD-3-Clause  (c) 2026-2027 Merecete */
#ifndef VXFLAC_H
#define VXFLAC_H
#include <stdint.h>
#include <string.h>

typedef long (*vxf_readfn)(void *u, void *buf, long n);
typedef int (*vxf_seekfn)(void *u, long pos);

typedef struct {
    vxf_readfn rd;
    vxf_seekfn sk;
    void *u;
    const uint8_t *mem; /* memory instead of rd */
    long memn;
    uint8_t buf[16384];
    long bpos, blen;   /* in buf */
    long boff;         /* file offset of buf[0] */
    int eof;
    uint64_t cache;    /* bit reader: top bits first */
    int nb, pad;       /* bits in it; bytes of zeros put in after the end */
    int err;           /* the frame is broken */
    /* the stream */
    int channels, rate, bits, minblock, maxblock;
    int fbits;         /* bits of the frame being handed out */
    long total;
    long first;        /* offset of the first frame */
    int fixed;         /* fixed block size */
    int32_t *pcm;      /* the decoded frame, channel after channel (maxblock each) */
    int blk, at;       /* samples in the frame, next one handed out */
    long frame_start;  /* sample number of the frame */
    long skip_to;      /* after a seek */
} vxf;

/* ---- bytes */
static int vxf_fill(vxf *f) {
    if (f->eof)
        return 0;
    /* the last bytes stay, so the bit reader can give back what it took too early */
    long keep = f->blen < 8 ? f->blen : 8;
    memmove(f->buf, f->buf + f->blen - keep, (size_t)keep);
    f->boff += f->blen - keep;
    f->bpos = keep;
    f->blen = keep;
    long room = (long)sizeof f->buf - keep, k;
    if (f->mem) {
        k = f->memn - (f->boff + keep);
        if (k > room)
            k = room;
        if (k > 0)
            memcpy(f->buf + keep, f->mem + f->boff + keep, (size_t)k);
    } else
        k = f->rd(f->u, f->buf + keep, room);
    if (k <= 0) {
        f->eof = 1;
        return 0;
    }
    f->blen += k;
    return 1;
}
static int vxf_byte(vxf *f) {
    if (f->bpos >= f->blen && !vxf_fill(f))
        return -1;
    return f->buf[f->bpos++];
}
/* the file offset of the next byte (with the bit reader empty) */
static long vxf_tellb(vxf *f) {
    return f->boff + f->bpos;
}
static int vxf_goto(vxf *f, long pos) {
    f->nb = 0;
    f->cache = 0;
    f->pad = 0;
    f->eof = 0;
    if (pos >= f->boff && pos <= f->boff + f->blen) {
        f->bpos = pos - f->boff;
        return 1;
    }
    if (f->mem) {
        if (pos > f->memn)
            return 0;
    } else if (!f->sk || !f->sk(f->u, pos))
        return 0;
    f->boff = pos;
    f->blen = 0;
    f->bpos = 0;
    return 1;
}

/* ---- bits */
static void vxf_refill(vxf *f) {
    while (f->nb <= 56) {
        int b = vxf_byte(f);
        if (b < 0) {
            b = 0;
            f->pad++;
        }
        f->cache |= (uint64_t)b << (56 - f->nb);
        f->nb += 8;
    }
}
static void vxf_reset_bits(vxf *f) {
    f->nb = 0;
    f->cache = 0;
    f->pad = 0;
}
static uint32_t vxf_get(vxf *f, int n) { /* n <= 32 */
    if (!n)
        return 0;
    if (f->nb < n)
        vxf_refill(f);
    uint32_t v = (uint32_t)(f->cache >> (64 - n));
    f->cache <<= n;
    f->nb -= n;
    return v;
}
static int32_t vxf_sget(vxf *f, int n) {
    if (!n)
        return 0;
    uint32_t v = vxf_get(f, n);
    if (n < 32 && (v >> (n - 1)))
        v |= ~0u << n;
    return (int32_t)v;
}
static uint32_t vxf_unary(vxf *f) {
    uint32_t q = 0;
    for (;;) {
        if (!f->cache) { /* only zeros in the cache */
            q += (uint32_t)f->nb;
            f->nb = 0;
            if (q > (1u << 20)) { /* the end of the file, or garbage */
                f->err = 1;
                return 0;
            }
            vxf_refill(f);
            continue;
        }
        int z = __builtin_clzll(f->cache);
        f->cache <<= z + 1;
        f->nb -= z + 1;
        return q + (uint32_t)z;
    }
}
/* back to whole bytes: unread bytes in the cache go back to the buffer */
static void vxf_align(vxf *f) {
    long back = f->nb / 8 - f->pad;
    if (back < 0)
        back = 0;
    f->bpos -= back;
    if (f->bpos < 0)
        f->bpos = 0;
    vxf_reset_bits(f);
}

/* CRC-8 of a frame header, polynomial x^8 + x^2 + x + 1 */
static uint8_t vxf_crc8(const uint8_t *p, int n) {
    uint8_t c = 0;
    for (int i = 0; i < n; i++) {
        c ^= p[i];
        for (int k = 0; k < 8; k++)
            c = (uint8_t)(c & 0x80 ? (c << 1) ^ 0x07 : c << 1);
    }
    return c;
}

/* ---- frames */

typedef struct {
    int blk, rate, chmode, bps;
    long num; /* sample number of the first sample */
} vxf_fhead;

/* a frame header at the current (byte) position; 0 if there is none */
static int vxf_header(vxf *f, vxf_fhead *h) {
    uint8_t hb[16];
    int n = 0;
    for (int i = 0; i < 4; i++) {
        int b = vxf_byte(f);
        if (b < 0)
            return 0;
        hb[n++] = (uint8_t)b;
    }
    if (hb[0] != 0xff || (hb[1] & 0xfe) != 0xf8)
        return 0;
    int varblk = hb[1] & 1, bsc = hb[2] >> 4, src = hb[2] & 15, chm = hb[3] >> 4,
        ssc = (hb[3] >> 1) & 7;
    if (bsc == 0 || src == 15 || chm > 10 || ssc == 3 || (hb[3] & 1))
        return 0;
    /* the number, coded like UTF-8 */
    int b = vxf_byte(f);
    if (b < 0)
        return 0;
    hb[n++] = (uint8_t)b;
    uint64_t num;
    int more;
    if (!(b & 0x80)) {
        num = (uint64_t)b;
        more = 0;
    } else if ((b & 0xe0) == 0xc0) {
        num = (uint64_t)(b & 0x1f);
        more = 1;
    } else if ((b & 0xf0) == 0xe0) {
        num = (uint64_t)(b & 0x0f);
        more = 2;
    } else if ((b & 0xf8) == 0xf0) {
        num = (uint64_t)(b & 0x07);
        more = 3;
    } else if ((b & 0xfc) == 0xf8) {
        num = (uint64_t)(b & 0x03);
        more = 4;
    } else if ((b & 0xfe) == 0xfc) {
        num = (uint64_t)(b & 0x01);
        more = 5;
    } else if (b == 0xfe) {
        num = 0;
        more = 6;
    } else
        return 0;
    while (more--) {
        b = vxf_byte(f);
        if (b < 0 || (b & 0xc0) != 0x80)
            return 0;
        hb[n++] = (uint8_t)b;
        num = num << 6 | (uint64_t)(b & 0x3f);
    }
    int blk;
    if (bsc == 1)
        blk = 192;
    else if (bsc <= 5)
        blk = 576 << (bsc - 2);
    else if (bsc == 6 || bsc == 7) {
        int v = vxf_byte(f);
        if (v < 0)
            return 0;
        hb[n++] = (uint8_t)v;
        if (bsc == 7) {
            int w = vxf_byte(f);
            if (w < 0)
                return 0;
            hb[n++] = (uint8_t)w;
            v = v << 8 | w;
        }
        blk = v + 1;
    } else
        blk = 256 << (bsc - 8);
    static const int rates[12] = {0,    88200, 176400, 192000, 8000,  16000,
                                  22050, 24000, 32000,  44100,  48000, 96000};
    int rate;
    if (src < 12)
        rate = src ? rates[src] : f->rate;
    else {
        int v = vxf_byte(f);
        if (v < 0)
            return 0;
        hb[n++] = (uint8_t)v;
        if (src != 12) {
            int w = vxf_byte(f);
            if (w < 0)
                return 0;
            hb[n++] = (uint8_t)w;
            v = v << 8 | w;
        }
        rate = src == 12 ? v * 1000 : src == 13 ? v : v * 10;
    }
    int c8 = vxf_byte(f);
    if (c8 < 0 || vxf_crc8(hb, n) != c8)
        return 0;
    static const int sizes[8] = {0, 8, 12, 0, 16, 20, 24, 32};
    h->bps = ssc ? sizes[ssc] : f->bits;
    h->blk = blk;
    h->rate = rate;
    h->chmode = chm;
    if (varblk)
        h->num = (long)num;
    else
        h->num = (long)(num * (uint64_t)(f->fixed ? f->minblock : blk));
    if (blk > f->maxblock || h->bps < 4)
        return 0;
    int ch = chm < 8 ? chm + 1 : 2;
    if (ch != f->channels)
        return 0;
    return 1;
}

static int vxf_residual(vxf *f, int32_t *s, int blk, int order) {
    int method = (int)vxf_get(f, 2);
    if (method > 1)
        return 0;
    int pbits = method ? 5 : 4, esc = method ? 31 : 15;
    int porder = (int)vxf_get(f, 4);
    int parts = 1 << porder;
    if ((blk >> porder) < order || (blk & (parts - 1)))
        return 0;
    int i = order;
    for (int p = 0; p < parts; p++) {
        int n = (blk >> porder) - (p ? 0 : order);
        int k = (int)vxf_get(f, pbits);
        if (k == esc) {
            int raw = (int)vxf_get(f, 5);
            for (int j = 0; j < n; j++)
                s[i++] = vxf_sget(f, raw);
            continue;
        }
        for (int j = 0; j < n; j++) {
            uint32_t q = vxf_unary(f), v = q << k | vxf_get(f, k);
            s[i++] = (int32_t)(v >> 1) ^ -(int32_t)(v & 1);
            if (f->err)
                return 0;
        }
        if (f->err)
            return 0;
    }
    return 1;
}

static int vxf_subframe(vxf *f, int32_t *s, int blk, int bps) {
    if (vxf_get(f, 1))
        return 0;
    int type = (int)vxf_get(f, 6), wasted = 0;
    if (vxf_get(f, 1))
        wasted = (int)vxf_unary(f) + 1;
    if (wasted >= bps)
        return 0;
    bps -= wasted;
    if (type == 0) {
        int32_t v = vxf_sget(f, bps);
        for (int i = 0; i < blk; i++)
            s[i] = v;
    } else if (type == 1) {
        for (int i = 0; i < blk; i++)
            s[i] = vxf_sget(f, bps);
    } else if (type >= 8 && type <= 12) {
        int order = type - 8;
        if (order > blk)
            return 0;
        for (int i = 0; i < order; i++)
            s[i] = vxf_sget(f, bps);
        if (!vxf_residual(f, s, blk, order))
            return 0;
        switch (order) {
        case 1:
            for (int i = 1; i < blk; i++)
                s[i] = (int32_t)((uint32_t)s[i] + (uint32_t)s[i - 1]);
            break;
        case 2:
            for (int i = 2; i < blk; i++)
                s[i] = (int32_t)((uint32_t)s[i] + 2u * (uint32_t)s[i - 1] - (uint32_t)s[i - 2]);
            break;
        case 3:
            for (int i = 3; i < blk; i++)
                s[i] = (int32_t)((uint32_t)s[i] + 3u * (uint32_t)s[i - 1] - 3u * (uint32_t)s[i - 2] +
                                 (uint32_t)s[i - 3]);
            break;
        case 4:
            for (int i = 4; i < blk; i++)
                s[i] = (int32_t)((uint32_t)s[i] + 4u * (uint32_t)s[i - 1] - 6u * (uint32_t)s[i - 2] +
                                 4u * (uint32_t)s[i - 3] - (uint32_t)s[i - 4]);
            break;
        }
    } else if (type >= 32) {
        int order = type - 31;
        if (order > blk)
            return 0;
        for (int i = 0; i < order; i++)
            s[i] = vxf_sget(f, bps);
        int prec = (int)vxf_get(f, 4) + 1;
        if (prec == 16)
            return 0;
        int shift = vxf_sget(f, 5);
        if (shift < 0)
            shift = 0;
        int32_t c[32];
        for (int i = 0; i < order; i++)
            c[i] = vxf_sget(f, prec);
        if (!vxf_residual(f, s, blk, order))
            return 0;
        if (bps + prec + 5 <= 32) { /* fits in 32 bits (16-bit audio) */
            for (int i = order; i < blk; i++) {
                uint32_t sum = 0;
                for (int j = 0; j < order; j++)
                    sum += (uint32_t)c[j] * (uint32_t)s[i - 1 - j];
                s[i] = (int32_t)((uint32_t)s[i] + (uint32_t)((int32_t)sum >> shift));
            }
        } else
            for (int i = order; i < blk; i++) {
                uint64_t sum = 0;
                for (int j = 0; j < order; j++)
                    sum += (uint64_t)((int64_t)c[j] * s[i - 1 - j]);
                s[i] = (int32_t)((uint32_t)s[i] + (uint32_t)((int64_t)sum >> shift));
            }
    } else
        return 0;
    if (wasted)
        for (int i = 0; i < blk; i++)
            s[i] = (int32_t)((uint32_t)s[i] << wasted);
    return 1;
}

/* the next frame into pcm; 0 at the end. Damaged frames are skipped. */
static int vxf_frame(vxf *f) {
    for (;;) {
        long start = vxf_tellb(f);
        vxf_fhead h;
        if (!vxf_header(f, &h)) {
            if (f->eof && f->bpos >= f->blen)
                return 0;
            /* look for the next sync code one byte further on */
            if (!vxf_goto(f, start + 1))
                return 0;
            for (;;) {
                int b = vxf_byte(f);
                if (b < 0)
                    return 0;
                if (b == 0xff) {
                    int c = vxf_byte(f);
                    if (c < 0)
                        return 0;
                    if ((c & 0xfe) == 0xf8) {
                        vxf_goto(f, vxf_tellb(f) - 2);
                        break;
                    }
                    if (c == 0xff)
                        vxf_goto(f, vxf_tellb(f) - 1);
                }
            }
            continue;
        }
        vxf_reset_bits(f);
        f->err = 0;
        int ok = 1;
        for (int c = 0; c < f->channels && ok; c++) {
            int bps = h.bps;
            if ((h.chmode == 8 && c == 1) || (h.chmode == 9 && c == 0) || (h.chmode == 10 && c == 1))
                bps++;
            ok = vxf_subframe(f, f->pcm + (long)c * f->maxblock, h.blk, bps) && !f->err;
        }
        if (!ok) {
            if (!vxf_goto(f, start + 2))
                return 0;
            continue;
        }
        vxf_align(f);
        vxf_byte(f); /* CRC-16 */
        vxf_byte(f);
        int32_t *a = f->pcm, *b = f->pcm + f->maxblock;
        int n = h.blk;
        if (h.chmode == 8)
            for (int i = 0; i < n; i++)
                b[i] = (int32_t)((uint32_t)a[i] - (uint32_t)b[i]);
        else if (h.chmode == 9)
            for (int i = 0; i < n; i++)
                a[i] = (int32_t)((uint32_t)a[i] + (uint32_t)b[i]);
        else if (h.chmode == 10)
            for (int i = 0; i < n; i++) {
                int64_t m = (int64_t)a[i] * 2 | (b[i] & 1), s = b[i];
                a[i] = (int32_t)((m + s) >> 1);
                b[i] = (int32_t)((m - s) >> 1);
            }
        f->blk = n;
        f->at = 0;
        f->frame_start = h.num;
        f->fbits = h.bps;
        return 1;
    }
}

static void vxf_close(vxf *f) {
    if (f) {
        free(f->pcm);
        free(f);
    }
}

static vxf *vxf_open_any(vxf *f) {
    uint8_t h[10];
    int i;
    for (i = 0; i < 4; i++) {
        int b = vxf_byte(f);
        if (b < 0)
            goto bad;
        h[i] = (uint8_t)b;
    }
    if (!memcmp(h, "ID3", 3)) { /* tags in front */
        for (; i < 10; i++) {
            int b = vxf_byte(f);
            if (b < 0)
                goto bad;
            h[i] = (uint8_t)b;
        }
        long sz = 10 + ((h[6] & 127L) << 21 | (h[7] & 127L) << 14 | (h[8] & 127L) << 7 | (h[9] & 127L)) +
                  (h[5] & 16 ? 10 : 0);
        if (!vxf_goto(f, sz))
            goto bad;
        for (i = 0; i < 4; i++) {
            int b = vxf_byte(f);
            if (b < 0)
                goto bad;
            h[i] = (uint8_t)b;
        }
    }
    if (memcmp(h, "fLaC", 4))
        goto bad;
    int last = 0, info = 0;
    while (!last) {
        int t = vxf_byte(f), l1 = vxf_byte(f), l2 = vxf_byte(f), l3 = vxf_byte(f);
        if (t < 0 || l3 < 0)
            goto bad;
        last = t & 0x80;
        long len = (long)l1 << 16 | l2 << 8 | l3;
        if ((t & 127) == 0 && len >= 34) {
            uint8_t s[34];
            for (int k = 0; k < 34; k++) {
                int b = vxf_byte(f);
                if (b < 0)
                    goto bad;
                s[k] = (uint8_t)b;
            }
            f->minblock = s[0] << 8 | s[1];
            f->maxblock = s[2] << 8 | s[3];
            f->rate = s[10] << 12 | s[11] << 4 | s[12] >> 4;
            f->channels = ((s[12] >> 1) & 7) + 1;
            f->bits = ((s[12] & 1) << 4 | s[13] >> 4) + 1;
            f->total = (long)(((uint64_t)(s[13] & 15) << 32) | (uint64_t)s[14] << 24 |
                              (uint64_t)s[15] << 16 | (uint64_t)s[16] << 8 | s[17]);
            info = 1;
            len -= 34;
        }
        if (!vxf_goto(f, vxf_tellb(f) + len))
            goto bad;
    }
    if (!info || f->rate < 1 || f->bits < 4 || f->bits > 32)
        goto bad;
    if (f->maxblock < 16)
        f->maxblock = 65535;
    f->fixed = f->minblock == f->maxblock;
    f->first = vxf_tellb(f);
    f->pcm = malloc(sizeof(int32_t) * (size_t)f->maxblock * (size_t)f->channels);
    if (!f->pcm)
        goto bad;
    return f;
bad:
    free(f);
    return NULL;
}
static vxf *vxf_new(void) {
    vxf *f = malloc(sizeof *f);
    if (f)
        memset(f, 0, sizeof *f);
    return f;
}
static vxf *vxf_open_mem(const uint8_t *d, long n) {
    vxf *f = vxf_new();
    if (!f)
        return NULL;
    f->mem = d;
    f->memn = n;
    return vxf_open_any(f);
}
static vxf *vxf_open(vxf_readfn rd, vxf_seekfn sk, void *u) {
    vxf *f = vxf_new();
    if (!f)
        return NULL;
    f->rd = rd;
    f->sk = sk;
    f->u = u;
    return vxf_open_any(f);
}

static long vxf_read_s16(vxf *f, short *o, long n) {
    long g = 0;
    while (g < n) {
        if (f->at >= f->blk) {
            if (!vxf_frame(f))
                break;
            if (f->skip_to > f->frame_start) { /* after a seek */
                long d = f->skip_to - f->frame_start;
                f->at = d >= f->blk ? f->blk : (int)d;
            }
            f->skip_to = 0;
            continue;
        }
        int sh = 32 - f->fbits, ch = f->channels;
        long k = f->blk - f->at;
        if (k > n - g)
            k = n - g;
        for (long i = 0; i < k; i++)
            for (int c = 0; c < ch; c++) {
                int32_t v = f->pcm[(long)c * f->maxblock + f->at + i];
                o[(g + i) * ch + c] = (short)((int32_t)((uint32_t)v << sh) >> 16);
            }
        f->at += (int)k;
        g += k;
    }
    return g;
}

/* the first sample number of the frame that starts at or after pos; its offset to *at */
static long vxf_probe(vxf *f, long pos, long *at) {
    if (!vxf_goto(f, pos))
        return -1;
    for (int tries = 0; tries < 1 << 20; tries++) {
        int b = vxf_byte(f);
        if (b < 0)
            return -1;
        if (b != 0xff)
            continue;
        long p = vxf_tellb(f) - 1;
        vxf_goto(f, p);
        vxf_fhead h;
        if (vxf_header(f, &h)) {
            *at = p;
            return h.num;
        }
        vxf_goto(f, p + 1);
    }
    return -1;
}

static int vxf_seek(vxf *f, long frame) {
    if (frame < 0)
        frame = 0;
    if (f->total && frame >= f->total)
        frame = f->total - 1;
    /* bisect over the file for the last frame starting at or before the frame */
    /* in memory: bisect over the file for a frame starting before it; otherwise from the start */
    long lo = f->first, hi = f->mem ? f->memn : f->first, best = f->first;
    if (!f->mem && !f->sk)
        return 0;
    for (int it = 0; it < 64 && hi - lo > 64; it++) {
        long mid = lo + (hi - lo) / 2, at;
        long num = vxf_probe(f, mid, &at);
        if (num < 0 || num > frame)
            hi = mid;
        else {
            best = at;
            lo = at + 1;
            if (frame - num < 65536 * 2)
                break;
        }
    }
    vxf_goto(f, best);
    f->blk = f->at = 0;
    f->skip_to = frame;
    /* go frame by frame up to the one holding the sample */
    for (;;) {
        long p = vxf_tellb(f);
        vxf_fhead h;
        if (!vxf_header(f, &h)) {
            vxf_goto(f, p);
            break;
        }
        vxf_goto(f, p);
        if (h.num + h.blk > frame)
            break;
        if (!vxf_frame(f))
            break;
        f->blk = f->at = 0;
    }
    f->skip_to = frame;
    return 1;
}
#endif
