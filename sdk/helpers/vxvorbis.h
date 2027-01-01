/* vxvorbis.h: Ogg Vorbis files from memory, with the decoder of libvorbis (which the programs
 * carry for the encoder anyway) and the Ogg code of Violyx. Only the first logical stream.
 *
 *   vxv *vxv_open(data, n)          NULL if it is no Vorbis file; v->channels, v->rate
 *   long vxv_length(v)              samples per channel (from the last page)
 *   int vxv_read(v, out, n)         up to n stereo frames (16 bit, interleaved); 0 at the end
 *   int vxv_seek(v, frame)          exact to the sample
 *   long vxv_tell(v)                the next frame read
 *   void vxv_close(v)
 *
 * Header only; needs malloc and free. The file must stay in memory while it is open.
 * SPDX-License-Identifier: BSD-3-Clause  (c) 2026-2027 Merecete */
#ifndef VXVORBIS_H
#define VXVORBIS_H
#include <stdint.h>
#include <string.h>
#include <vorbis/codec.h>

typedef struct {
    long off;
    int64_t gran;
} vxv_page;

typedef struct {
    const uint8_t *data;
    long n;
    int serial;
    vxv_page *pg;
    long npg, at;  /* pages of the stream; the next one to read */
    long first;    /* the first page with sound */
    ogg_stream_state os;
    vorbis_info vi;
    vorbis_comment vc;
    vorbis_dsp_state vd;
    vorbis_block vb;
    int channels, rate;
    int64_t length;
    int64_t pos;   /* the frame of the next sample handed out; -1: not known yet */
    int64_t skip_to; /* after a seek: drop samples before this frame */
    int ended;
} vxv;

/* the page at off: its length, or 0 if there is none */
static long vxv_pagelen(const uint8_t *d, long n, long off) {
    if (off + 27 > n || memcmp(d + off, "OggS", 4) || d[off + 4])
        return 0;
    int segs = d[off + 26];
    if (off + 27 + segs > n)
        return 0;
    long body = 0;
    for (int i = 0; i < segs; i++)
        body += d[off + 27 + i];
    if (off + 27 + segs + body > n)
        return 0;
    return 27 + segs + body;
}
static void vxv_mkpage(vxv *v, long off, ogg_page *og) {
    const uint8_t *p = v->data + off;
    og->header = (unsigned char *)p;
    og->header_len = 27 + p[26];
    og->body = (unsigned char *)p + og->header_len;
    og->body_len = vxv_pagelen(v->data, v->n, off) - og->header_len;
}
static int64_t vxv_gran(const uint8_t *p) {
    uint64_t g = 0;
    for (int i = 7; i >= 0; i--)
        g = g << 8 | p[6 + i];
    return (int64_t)g;
}

static void vxv_close(vxv *v) {
    if (!v)
        return;
    vorbis_block_clear(&v->vb);
    vorbis_dsp_clear(&v->vd);
    vorbis_comment_clear(&v->vc);
    vorbis_info_clear(&v->vi);
    ogg_stream_clear(&v->os);
    free(v->pg);
    free(v);
}

static vxv *vxv_open(const uint8_t *d, long n) {
    if (n < 58 || memcmp(d, "OggS", 4))
        return NULL;
    vxv *v = malloc(sizeof *v);
    if (!v)
        return NULL;
    memset(v, 0, sizeof *v);
    v->data = d;
    v->n = n;
    v->serial = (int)(d[14] | d[15] << 8 | d[16] << 16 | (uint32_t)d[17] << 24);
    /* the pages of the first stream; damaged parts are skipped up to the next "OggS" */
    long cnt = 0;
    for (int pass = 0; pass < 2; pass++) {
        long o = 0, k = 0;
        while (o < n) {
            long l = vxv_pagelen(d, n, o);
            if (!l) {
                o++;
                while (o + 4 <= n && memcmp(d + o, "OggS", 4))
                    o++;
                if (o + 4 > n)
                    break;
                continue;
            }
            int s = (int)(d[o + 14] | d[o + 15] << 8 | d[o + 16] << 16 | (uint32_t)d[o + 17] << 24);
            if (s == v->serial) {
                if (pass) {
                    v->pg[k].off = o;
                    v->pg[k].gran = vxv_gran(d + o);
                }
                k++;
            }
            o += l;
        }
        if (!pass) {
            cnt = k;
            v->pg = malloc(sizeof(vxv_page) * (size_t)(cnt ? cnt : 1));
            if (!v->pg) {
                free(v);
                return NULL;
            }
        }
    }
    v->npg = cnt;
    vorbis_info_init(&v->vi);
    vorbis_comment_init(&v->vc);
    ogg_stream_init(&v->os, v->serial);
    /* the three headers */
    int heads = 0;
    long i = 0;
    while (heads < 3 && i < v->npg) {
        ogg_page og;
        vxv_mkpage(v, v->pg[i++].off, &og);
        ogg_stream_pagein(&v->os, &og);
        ogg_packet op;
        while (heads < 3 && ogg_stream_packetout(&v->os, &op) == 1) {
            if (vorbis_synthesis_headerin(&v->vi, &v->vc, &op) < 0)
                goto bad;
            heads++;
        }
    }
    if (heads < 3 || vorbis_synthesis_init(&v->vd, &v->vi))
        goto bad;
    vorbis_block_init(&v->vd, &v->vb);
    v->first = v->at = i;
    v->channels = v->vi.channels;
    v->rate = (int)v->vi.rate;
    for (long k = v->npg - 1; k >= 0; k--)
        if (v->pg[k].gran > 0) {
            v->length = v->pg[k].gran;
            break;
        }
    v->pos = 0;
    v->skip_to = 0;
    return v;
bad:
    vorbis_comment_clear(&v->vc);
    vorbis_info_clear(&v->vi);
    ogg_stream_clear(&v->os);
    free(v->pg);
    free(v);
    return NULL;
}

static long vxv_length(vxv *v) {
    return (long)v->length;
}
static long vxv_tell(vxv *v) {
    return (long)(v->pos < v->skip_to ? v->skip_to : v->pos);
}

/* the next packet into the decoder; 0 at the end */
static int vxv_feed(vxv *v) {
    for (;;) {
        ogg_packet op;
        int r = ogg_stream_packetout(&v->os, &op);
        if (r == 1) {
            if (!vorbis_synthesis(&v->vb, &op))
                vorbis_synthesis_blockin(&v->vd, &v->vb);
            if (v->pos < 0 && op.granulepos >= 0) { /* after a seek: now the place is known */
                float **pcm;
                int a = vorbis_synthesis_pcmout(&v->vd, &pcm);
                v->pos = op.granulepos - (a > 0 ? a : 0);
            }
            return 1;
        }
        if (r < 0)
            continue;
        if (v->at >= v->npg)
            return 0;
        ogg_page og;
        vxv_mkpage(v, v->pg[v->at++].off, &og);
        ogg_stream_pagein(&v->os, &og);
    }
}

static short vxv_s16(float f) {
    int x = (int)(f * 32768.0f + (f >= 0 ? 0.5f : -0.5f));
    return (short)(x > 32767 ? 32767 : x < -32768 ? -32768 : x);
}

static int vxv_read(vxv *v, short *o, int n) {
    int g = 0;
    while (g < n) {
        float **pcm;
        int a = vorbis_synthesis_pcmout(&v->vd, &pcm);
        if (a > 0) {
            if (v->pos < 0) { /* place not known: drop */
                vorbis_synthesis_read(&v->vd, a);
                continue;
            }
            if (v->pos < v->skip_to) {
                int64_t d = v->skip_to - v->pos;
                int k = d < a ? (int)d : a;
                vorbis_synthesis_read(&v->vd, k);
                v->pos += k;
                continue;
            }
            int k = a < n - g ? a : n - g, ch = v->channels;
            for (int i = 0; i < k; i++) {
                float l, r;
                if (ch == 1)
                    l = r = pcm[0][i];
                else if (ch == 2) {
                    l = pcm[0][i];
                    r = pcm[1][i];
                } else {
                    /* Vorbis order: 3 = L C R, 4 = L R SL SR, 5 = L C R SL SR, 6 = + LFE, ... */
                    float c = 0, sl = 0, sr = 0;
                    if (ch == 3 || ch >= 5) {
                        l = pcm[0][i];
                        c = pcm[1][i];
                        r = pcm[2][i];
                        if (ch >= 5) {
                            sl = pcm[3][i];
                            sr = pcm[4][i];
                        }
                    } else {
                        l = pcm[0][i];
                        r = pcm[1][i];
                        sl = pcm[2][i];
                        sr = pcm[3][i];
                    }
                    l = (l + 0.707f * c + 0.707f * sl) * 0.6f;
                    r = (r + 0.707f * c + 0.707f * sr) * 0.6f;
                }
                o[(g + i) * 2] = vxv_s16(l);
                o[(g + i) * 2 + 1] = vxv_s16(r);
            }
            vorbis_synthesis_read(&v->vd, k);
            v->pos += k;
            g += k;
            continue;
        }
        if (!vxv_feed(v))
            break;
    }
    return g;
}

static int vxv_seek(vxv *v, long frame) {
    if (frame < 0)
        frame = 0;
    /* the last page that ends at or before the frame */
    long lo = v->first, hi = v->npg - 1, best = -1;
    while (lo <= hi) {
        long m = (lo + hi) / 2;
        long k = m;
        while (k >= lo && v->pg[k].gran < 0) /* pages that end no packet */
            k--;
        if (k < lo) {
            lo = m + 1;
            continue;
        }
        if (v->pg[k].gran <= frame) {
            best = k;
            lo = m + 1;
        } else
            hi = k - 1;
    }
    vorbis_synthesis_restart(&v->vd);
    ogg_stream_reset(&v->os);
    v->skip_to = frame;
    if (best < 0) { /* from the beginning */
        v->at = v->first;
        v->pos = 0;
    } else {
        v->at = best;
        v->pos = -1;
    }
    return 1;
}
#endif
