/* vxinflate.h: unpacking deflate (RFC 1951), with the zlib (RFC 1950) and gzip (RFC 1952)
 * frames around it. Header only, all functions static.
 *
 *   int vxz_inflate(in, n, out, cap, &outlen, &inused)   raw deflate
 *   int vxz_zlib(in, n, out, cap, &outlen)                a zlib stream (PNG)
 *   int vxz_gzip(in, n, out, cap, &outlen)                a gzip file
 *
 * They return 1 when the stream ended properly, 0 on an error or when the input or the room for
 * the output ran out; outlen then says how much came out until there.
 * SPDX-License-Identifier: BSD-3-Clause  (c) 2026-2027 Merecete */
#ifndef VXINFLATE_H
#define VXINFLATE_H
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define VXZ_FAST 10 /* bits looked up at once */

typedef struct {
    /* fast table: index = next VXZ_FAST bits (lowest first);
       entry = symbol << 4 | length (0: longer code, use the slow way) */
    uint16_t fast[1 << VXZ_FAST];
    /* canonical codes for the slow way */
    uint16_t count[16];  /* codes of each length */
    uint16_t sym[320];   /* the symbols in code order */
} vxz_huff;

typedef struct {
    const uint8_t *p, *end;
    uint64_t bits; /* lowest bit first */
    int nb;
    int over; /* bytes read past the end (as zeros) */
} vxz_in;

static void vxz_fill(vxz_in *s) {
    while (s->nb <= 56) {
        uint64_t b;
        if (s->p < s->end)
            b = *s->p++;
        else {
            b = 0;
            s->over++;
        }
        s->bits |= b << s->nb;
        s->nb += 8;
    }
}
static unsigned vxz_get(vxz_in *s, int n) {
    if (s->nb < n)
        vxz_fill(s);
    unsigned v = (unsigned)(s->bits & ((1ull << n) - 1));
    s->bits >>= n;
    s->nb -= n;
    return v;
}

/* more bits used than the input had: the bit buffer loads up to 8 bytes ahead (zeros past the
 * end), and only bits taken from those zeros mean a broken stream */
static int vxz_past(const vxz_in *s) {
    return s->over * 8 > s->nb;
}

static unsigned vxz_rev(unsigned v, int n) {
    unsigned r = 0;
    for (int i = 0; i < n; i++, v >>= 1)
        r = r << 1 | (v & 1);
    return r;
}

/* the table from the code lengths; 0 if the lengths do not make a code */
static int vxz_build(vxz_huff *h, const uint8_t *len, int n) {
    uint16_t next[16];
    memset(h->count, 0, sizeof h->count);
    memset(h->fast, 0, sizeof h->fast);
    for (int i = 0; i < n; i++)
        h->count[len[i]]++;
    h->count[0] = 0;
    int left = 1;
    for (int l = 1; l < 16; l++) {
        left <<= 1;
        left -= h->count[l];
        if (left < 0)
            return 0; /* too many codes */
    }
    next[1] = 0;
    for (int l = 1; l < 15; l++)
        next[l + 1] = (uint16_t)(next[l] + h->count[l]);
    uint16_t offs[16];
    memcpy(offs, next, sizeof offs);
    for (int i = 0; i < n; i++)
        if (len[i])
            h->sym[offs[len[i]]++] = (uint16_t)i;
    /* the codes, for the fast table */
    unsigned code = 0;
    int k = 0;
    for (int l = 1; l < 16; l++) {
        for (int i = 0; i < h->count[l]; i++, k++) {
            if (l <= VXZ_FAST) {
                unsigned r = vxz_rev(code, l);
                for (unsigned j = r; j < (1u << VXZ_FAST); j += 1u << l)
                    h->fast[j] = (uint16_t)(h->sym[k] << 4 | l);
            }
            code++;
        }
        code <<= 1;
    }
    return 1;
}

static int vxz_decode(vxz_in *s, const vxz_huff *h) {
    if (s->nb < 16)
        vxz_fill(s);
    unsigned e = h->fast[s->bits & ((1u << VXZ_FAST) - 1)];
    if (e) {
        int l = e & 15;
        s->bits >>= l;
        s->nb -= l;
        return e >> 4;
    }
    /* bit by bit, canonical */
    int code = 0, first = 0, index = 0;
    for (int l = 1; l < 16; l++) {
        code |= (int)(s->bits & 1);
        s->bits >>= 1;
        s->nb--;
        int c = h->count[l];
        if (code - c < first)
            return h->sym[index + (code - first)];
        index += c;
        first += c;
        first <<= 1;
        code <<= 1;
    }
    return -1;
}

static const uint16_t vxz_lbase[29] = {3,  4,  5,  6,  7,  8,  9,  10, 11,  13,
                                       15, 17, 19, 23, 27, 31, 35, 43, 51,  59,
                                       67, 83, 99, 115, 131, 163, 195, 227, 258};
static const uint8_t vxz_lext[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2,
                                     2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
static const uint16_t vxz_dbase[30] = {1,    2,    3,    4,    5,    7,     9,     13,
                                       17,   25,   33,   49,   65,   97,    129,   193,
                                       257,  385,  513,  769,  1025, 1537,  2049,  3073,
                                       4097, 6145, 8193, 12289, 16385, 24577};
static const uint8_t vxz_dext[30] = {0, 0, 0, 0, 1, 1, 2, 2,  3,  3,  4,  4,  5,  5,  6,
                                     6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

static int vxz_inflate(const uint8_t *in, size_t n, uint8_t *out, size_t cap, size_t *outlen,
                       size_t *inused) {
    vxz_in s;
    s.p = in;
    s.end = in + n;
    s.bits = 0;
    s.nb = 0;
    s.over = 0;
    size_t o = 0;
    int ok = 0;
    static vxz_huff lit, dist; /* big for the stack of small programs */
    for (;;) {
        int last = (int)vxz_get(&s, 1);
        int type = (int)vxz_get(&s, 2);
        if (vxz_past(&s))
            break;
        if (type == 0) {
            /* stored: to a byte boundary, LEN, NLEN */
            int drop = s.nb & 7;
            s.bits >>= drop;
            s.nb -= drop;
            unsigned len = vxz_get(&s, 16), nlen = vxz_get(&s, 16);
            if ((len ^ 0xffff) != nlen)
                break;
            /* the bytes still in the bit buffer first */
            while (len && s.nb >= 8) {
                if (o >= cap)
                    goto done;
                out[o++] = (uint8_t)s.bits;
                s.bits >>= 8;
                s.nb -= 8;
                len--;
            }
            if ((size_t)(s.end - s.p) < len) {
                size_t k = (size_t)(s.end - s.p);
                if (k > cap - o)
                    k = cap - o;
                memcpy(out + o, s.p, k);
                o += k;
                s.p += k;
                goto done;
            }
            if (len > cap - o) {
                memcpy(out + o, s.p, cap - o);
                o = cap;
                goto done;
            }
            memcpy(out + o, s.p, len);
            o += len;
            s.p += len;
        } else if (type == 1 || type == 2) {
            uint8_t lens[320];
            if (type == 1) {
                /* the fixed codes */
                int i = 0;
                for (; i < 144; i++)
                    lens[i] = 8;
                for (; i < 256; i++)
                    lens[i] = 9;
                for (; i < 280; i++)
                    lens[i] = 7;
                for (; i < 288; i++)
                    lens[i] = 8;
                vxz_build(&lit, lens, 288);
                for (i = 0; i < 30; i++)
                    lens[i] = 5;
                vxz_build(&dist, lens, 30);
            } else {
                int hlit = (int)vxz_get(&s, 5) + 257, hdist = (int)vxz_get(&s, 5) + 1,
                    hclen = (int)vxz_get(&s, 4) + 4;
                static const uint8_t order[19] = {16, 17, 18, 0, 8,  7, 9,  6, 10, 5,
                                                  11, 4,  12, 3, 13, 2, 14, 1, 15};
                uint8_t cl[19];
                memset(cl, 0, sizeof cl);
                for (int i = 0; i < hclen; i++)
                    cl[order[i]] = (uint8_t)vxz_get(&s, 3);
                vxz_huff clh;
                if (!vxz_build(&clh, cl, 19))
                    break;
                int i = 0;
                while (i < hlit + hdist) {
                    int c = vxz_decode(&s, &clh);
                    if (c < 0)
                        goto done;
                    if (c < 16)
                        lens[i++] = (uint8_t)c;
                    else {
                        int rep, v = 0;
                        if (c == 16) {
                            if (!i)
                                goto done;
                            v = lens[i - 1];
                            rep = 3 + (int)vxz_get(&s, 2);
                        } else if (c == 17)
                            rep = 3 + (int)vxz_get(&s, 3);
                        else
                            rep = 11 + (int)vxz_get(&s, 7);
                        if (i + rep > hlit + hdist)
                            goto done;
                        while (rep--)
                            lens[i++] = (uint8_t)v;
                    }
                    if (vxz_past(&s))
                        goto done;
                }
                if (!vxz_build(&lit, lens, hlit) || !vxz_build(&dist, lens + hlit, hdist))
                    break;
            }
            /* the data */
            for (;;) {
                int c = vxz_decode(&s, &lit);
                if (c < 0 || vxz_past(&s))
                    goto done;
                if (c < 256) {
                    if (o >= cap)
                        goto done;
                    out[o++] = (uint8_t)c;
                    continue;
                }
                if (c == 256)
                    break;
                c -= 257;
                if (c >= 29)
                    goto done;
                unsigned len = vxz_lbase[c] + vxz_get(&s, vxz_lext[c]);
                int d = vxz_decode(&s, &dist);
                if (d < 0 || d >= 30)
                    goto done;
                size_t back = vxz_dbase[d] + vxz_get(&s, vxz_dext[d]);
                if (back > o)
                    goto done;
                uint8_t *q = out + o, *f = q - back;
                if (len > cap - o) {
                    size_t k = cap - o;
                    for (size_t j = 0; j < k; j++)
                        q[j] = f[j];
                    o = cap;
                    goto done;
                }
                if (back >= 8 && len >= 8) {
                    size_t j = 0;
                    for (; j + 8 <= len; j += 8)
                        memcpy(q + j, f + j, 8); /* back >= 8: no overlap within 8 */
                    for (; j < len; j++)
                        q[j] = f[j];
                } else
                    for (unsigned j = 0; j < len; j++)
                        q[j] = f[j];
                o += len;
            }
        } else
            break;
        if (last) {
            ok = 1;
            break;
        }
    }
done:
    if (outlen)
        *outlen = o;
    if (inused) {
        /* bits taken = bytes loaded * 8 - bits still in the buffer */
        size_t bits = ((size_t)(s.p - in) + (size_t)s.over) * 8 - (size_t)s.nb;
        size_t used = (bits + 7) / 8;
        *inused = used > n ? n : used;
    }
    return ok;
}

/* zlib: two bytes in front, the Adler-32 at the end (not checked) */
static int vxz_zlib(const uint8_t *in, size_t n, uint8_t *out, size_t cap, size_t *outlen) {
    if (outlen)
        *outlen = 0;
    if (n < 2 || (in[0] & 15) != 8 || ((in[0] << 8) | in[1]) % 31 || (in[1] & 32))
        return 0;
    return vxz_inflate(in + 2, n - 2, out, cap, outlen, NULL);
}

/* gzip: a header with optional parts in front (one member) */
static int vxz_gzip(const uint8_t *in, size_t n, uint8_t *out, size_t cap, size_t *outlen) {
    if (outlen)
        *outlen = 0;
    if (n < 18 || in[0] != 0x1f || in[1] != 0x8b || in[2] != 8)
        return 0;
    int fl = in[3];
    size_t i = 10;
    if (fl & 4) {
        if (i + 2 > n)
            return 0;
        i += 2 + (size_t)(in[i] | in[i + 1] << 8);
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
        return 0;
    return vxz_inflate(in + i, n - i, out, cap, outlen, NULL);
}
#endif
