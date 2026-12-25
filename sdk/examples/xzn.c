/* XZN for Violyx - a keyboard music player, the Violyx edition of Xenon-Zones.
   SPDX-License-Identifier: BSD-3-Clause
   Plays MP3/MP2, OGG, FLAC and WAV, and with xzncodec.h AIFF, CAF/ALAC, WavPack, True Audio,
   DSD, Matroska audio and AC3. Files come from the system, USB sticks or CDs.
   The player runs on in the background while other windows are on top.
   Space play/pause, Left/Right seek, Up/Down volume, N next, P previous, S stop, M mute,
   R repeat, Z shuffle, B/V balance, E equalizer, C colours, W mini player, I info,
   A add files, Tab playlist, T or Shift+F10 edit tags, F1 or H shows all keys. */
#include "violyx.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>
/* ---------- memory: one arena per track, reset when the next track starts ---------- */
static char *hb, *hp, *he;
#ifndef HOSTTEST
void *malloc(size_t n) {
    n = (n + 31) & ~(size_t)15;
    while ((size_t)(he - hp) < n) {
        size_t g = n > (1 << 22) ? n : (1 << 22);
        char *p = vx_alloc(g);
        if (!p)
            return 0;
        if (!hb)
            hb = hp = p;
        he = p + ((g + 4095) & ~(size_t)4095);
    }
    size_t *b = (size_t *)hp;
    *b = n;
    hp += n;
    return b + 2;
}
void free(void *p) {
    (void)p;
}
void *realloc(void *p, size_t n) {
    if (!p)
        return malloc(n);
    size_t o = ((size_t *)p)[-2] - 16;
    if (n <= o)
        return p;
    void *q = malloc(n);
    if (q)
        memcpy(q, p, o);
    return q;
}
void qsort(void *b, size_t n, size_t s,
           int (*c)(const void *, const void *)) { /* few items, called while opening */
    char *a = b, t[64];
    if (s > 64)
        return;
    for (size_t i = 1; i < n; i++) {
        memcpy(t, a + i * s, s);
        size_t j = i;
        while (j && c(a + (j - 1) * s, t) > 0) {
            memcpy(a + j * s, a + (j - 1) * s, s);
            j--;
        }
        memcpy(a + j * s, t, s);
    }
}
#endif
/* ---------- decoders ---------- */
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-variable"
#pragma GCC diagnostic ignored "-Wunused-but-set-variable"
#define MINIMP3_IMPLEMENTATION
#include "minimp3.h"
#define STB_VORBIS_NO_STDIO
#define STB_VORBIS_NO_PUSHDATA_API
#define STB_VORBIS_MAX_CHANNELS 8
#define get_bits                vb_get_bits
#include "stb_vorbis.c"
#undef get_bits
#undef L
#undef R
#undef C
#undef M
#define DR_FLAC_IMPLEMENTATION
#define DR_FLAC_NO_STDIO
#define DR_FLAC_NO_OGG
#define DR_FLAC_NO_SIMD
#define DR_FLAC_NO_WCHAR
#define DRFLAC_ASSERT(x) ((void)0)
#include "dr_flac.h"
#include "xzncodec.h" /* AIFF, CAF/ALAC, True Audio, WavPack, DSD, Matroska, AC3 */
#include "xznlogo.h"
#include "xznflac.h" /* CD rips */
#include "xznogg.h"
#define tg_alloc(n) vx_alloc(n)
#include "xzntags.h" /* Edit tags: MP3, FLAC, OGG and WAV */
#include "vxhttps.h" /* MusicBrainz lookups for CDs without CD-Text */

__asm__(
    ".section .rodata\n.globl intro_mp3\n.globl intro_end\nintro_mp3:\n.incbin \"assets/xzn-intro.mp3\"\nintro_end:\n.text\n");
extern const unsigned char intro_mp3[], intro_end[];

/* ---------- system calls for audio ---------- */
static long au_free(void) {
    return vx_sys(22, 0, 0, 0);
}
static long au_write(const short *b, long n) {
    return vx_sys(22, (long)b, n, 0);
}
static void au_flush(void) {
    vx_sys(23, 0, 0, 0);
}
static long au_pos(void) {
    return vx_sys(23, 1, 0, 0);
}
static void au_gain(int l, int r) {
    vx_sys(23, 6, l, r);
}
static void au_pause(int p) {
    vx_sys(23, 7, p, 0);
}

/* ---------- playlist and state ---------- */
#define MAXT  1000
#define PATHN 150
#define NAMEN 70
typedef struct {
    char path[PATHN], name[NAMEN];
    int secs;
} track;
static track list[MAXT + 1]; /* list[MAXT]: the CD track playing from the CD window */
static int nt, cur = -1, sel, top_, shown = -1;
static int nm_next; /* the next track whose name is looked up in its tags */
static int cdmode, cd_play = -1; /* playing from the CD window, its track */
static int cd_next(int dir);
static long resume_ms; /* where the remembered track goes on after starting XZN */
static int order[MAXT];
enum {
    F_MP3 = 1,
    F_OGG,
    F_FLAC,
    F_WAV,
    F_GEN,  /* one of xzncodec.h */
    F_RADIO /* an MP3 stream from the internet */
};
typedef struct {
    int vol, bal, mute, rep, shuf, scheme, cur, pos, eqon, preset, mini;
    float eq[10], pre;
} saved;
static saved st = {80, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, {0}, 0};
static int playing, paused, fmt, srate, chans, kbps, focus_list, overlay;
enum {
    O_NONE,
    O_EQ,
    O_HELP,
    O_INFO,
    O_ADD,
    O_FIND,
    O_ABOUT,
    O_LIC,
    O_CD,
    O_TAGS,  /* Edit tags */
    O_CTX,   /* the context menu of a track (Shift+F10, the menu key) */
    O_RADIO  /* the internet radio window */
};
static const char *errmsg = 0;
static char title[140], artist[70], song[70];
static long total, dec_pos;   /* source frames */
static long t_start, base_ms; /* mix position where the track began, and its offset */
static long written, flushed; /* frames written to the kernel */
static int pend = -1;
static long moved_at = -1000; /* a track was moved: its arrow button lights up */
static int moved_dir;
static long pend_at, pend_base;
/* What the screen shows about the track you hear. With gapless playing the next track is
 * already loaded (fmt, srate ... are its values) while the last one still plays. */
typedef struct {
    char nm[16];
    int srate, chans, kbps;
    long total;
} tinfo;
static tinfo si, pi_;
static const unsigned char *file;
static long flen;

/* mp3 */
static mp3dec_t mp3;
static long mp3_off;
static int *mp3_seek;
static int mp3_nseek;
static short mp3_pcm[MINIMP3_MAX_SAMPLES_PER_FRAME];
static int mp3_have, mp3_at;
/* others */
static stb_vorbis *vb;
static drflac *fl;
static long wav_off, wav_end;
static int wav_bits;
static xdec gd; /* the other formats */
static int mp3_layer;
/* DSD is read in parts: a window of the file */
static char gd_path[PATHN];
static unsigned char *gd_win;
static long gd_wo = -1, gd_wn;
static long gd_fetch(xdec *d, void *b, long off, long len) {
    (void)d;
    if (!gd_win && !(gd_win = malloc(1 << 18)))
        return 0;
    if (off < gd_wo || off + len > gd_wo + gd_wn) {
        gd_wo = off & ~4095L;
        gd_wn = 0;
        while (gd_wn < (1 << 18)) {
            long k = vx_read_at(gd_path, gd_win + gd_wn, (unsigned long)(gd_wo + gd_wn),
                                (size_t)((1 << 18) - gd_wn));
            if (k <= 0)
                break;
            gd_wn += k;
        }
        if (off < gd_wo || off >= gd_wo + gd_wn)
            return 0;
    }
    long k = gd_wo + gd_wn - off;
    if (k > len)
        k = len;
    memcpy(b, gd_win + (off - gd_wo), (size_t)k);
    return k;
}

static void note_title(void);
static int mp3_open(void) {
    long o = 0;
    if (flen > 10 && !memcmp(file, "ID3", 3))
        o = 10 + ((file[6] & 127) << 21 | (file[7] & 127) << 14 | (file[8] & 127) << 7 |
                  (file[9] & 127));
    if (o >= flen)
        o = 0;
    mp3dec_init(&mp3);
    mp3_off = o;
    mp3_nseek = 0;
    mp3_seek = malloc(sizeof(int) * 14400);
    long frames = 0, next = 0, bytes = 0, n = 0;
    mp3dec_frame_info_t in;
    srate = 0;
    while (o < flen) {
        int s =
            mp3dec_decode_frame(&mp3, file + o, (int)(flen - o > 16384 ? 16384 : flen - o), 0, &in);
        if (!in.frame_bytes)
            break;
        if (s) {
            if (!srate) {
                srate = in.hz;
                chans = in.channels;
                mp3_layer = in.layer;
            }
            if (frames >= next && mp3_nseek < 14400) {
                mp3_seek[mp3_nseek++] = (int)o;
                next += srate / 2;
            }
            frames += s;
            bytes += in.frame_bytes;
            n++;
        }
        o += in.frame_bytes;
    }
    if (!srate)
        return 0;
    total = frames;
    kbps = frames ? (int)(bytes * 8 / (frames * 1000 / srate + 1)) : 0;
    mp3dec_init(&mp3);
    mp3_have = mp3_at = 0;
    return 1;
}
static int mp3_read(short *o, int n) {
    int g = 0;
    while (g < n) {
        if (mp3_at >= mp3_have) {
            mp3dec_frame_info_t in;
            if (mp3_off >= flen)
                break;
            long left = flen - mp3_off;
            int s = mp3dec_decode_frame(&mp3, file + mp3_off, (int)(left > 16384 ? 16384 : left),
                                        mp3_pcm, &in);
            if (!in.frame_bytes)
                break;
            mp3_off += in.frame_bytes;
            mp3_have = s;
            mp3_at = 0;
            if (in.channels == 1)
                for (int i = s - 1; i >= 0; i--) {
                    mp3_pcm[i * 2 + 1] = mp3_pcm[i];
                    mp3_pcm[i * 2] = mp3_pcm[i];
                }
            continue;
        }
        o[g * 2] = mp3_pcm[mp3_at * 2];
        o[g * 2 + 1] = mp3_pcm[mp3_at * 2 + 1];
        mp3_at++;
        g++;
    }
    return g;
}
static int wav_open(void) {
    if (flen < 44 || memcmp(file, "RIFF", 4) || memcmp(file + 8, "WAVE", 4))
        return 0;
    long o = 12;
    int ok = 0;
    while (o + 8 <= flen) {
        long l = file[o + 4] | file[o + 5] << 8 | file[o + 6] << 16 | (long)file[o + 7] << 24;
        if (l < 0)
            return 0;
        if (!memcmp(file + o, "fmt ", 4) && l >= 16 && o + 24 <= flen) {
            int tag = file[o + 8] | file[o + 9] << 8;
            chans = file[o + 10];
            srate = file[o + 12] | file[o + 13] << 8 | file[o + 14] << 16;
            wav_bits = file[o + 22];
            if ((tag != 1 && tag != 0xFFFE) || chans < 1 || chans > 2 ||
                (wav_bits != 8 && wav_bits != 16 && wav_bits != 24) || srate < 4000)
                return 0;
            ok = 1;
        }
        if (!memcmp(file + o, "data", 4)) {
            if (!ok)
                return 0;
            wav_off = o + 8;
            wav_end = wav_off + l;
            if (wav_end > flen)
                wav_end = flen;
            total = (wav_end - wav_off) / (chans * wav_bits / 8);
            kbps = srate * chans * wav_bits / 1000;
            return 1;
        }
        o += 8 + l + (l & 1);
    }
    return 0;
}
static int wav_read(short *o, int n) {
    int bs = wav_bits / 8, g = 0;
    for (; g < n && wav_off + bs * chans <= wav_end; g++) {
        for (int c = 0; c < 2; c++) {
            const unsigned char *p = file + wav_off + (c < chans ? c : 0) * bs;
            o[g * 2 + c] =
                bs == 1 ? (short)((p[0] - 128) << 8) : (short)(p[bs - 2] | p[bs - 1] << 8);
        }
        wav_off += bs * chans;
    }
    return g;
}
static void to_ascii(const unsigned char *s, int n, char *o, int max);
/* ---------- internet radio ----------
 * A station sends MP3 without end. What comes from the network goes into rb_, minus the title
 * blocks (ICY) the station puts in every metaint bytes; the decoder takes from there. Before
 * the sound starts, and again when the network falls behind, a few seconds are buffered. */
#define RSN  64  /* stations */
#define RNAM 60
#define RURL 300
typedef struct {
    char name[RNAM], url[RURL];
} station;
static station rs[RSN];
static int nrs, rs_sel, rs_top, rs_loaded;
static int radio = -1;      /* the station playing, -1 = none */
static int r_state;          /* RS_ below */
enum { RS_OFF, RS_BUF, RS_PLAY, RS_ERR };
static char r_msg[100], r_now[140], r_type[48];
static long r_metaint, r_mcount, r_mleft, r_mn;
static char r_meta[600];
static unsigned char rb_[1 << 19];
static long rb_len, rb_pos;
static int r_kbps, r_ended;
static long r_bufat; /* when buffering began */
static void r_set(char *o, const char *de, const char *en, int max) {
    xc_cpy(o, vx_english() ? en : de, max);
}
/* the StreamTitle='...' of a title block becomes the line shown */
static void r_show(const char *t, int k);
static void r_title(void) {
    const char *p = r_meta;
    for (; *p; p++)
        if (!memcmp(p, "StreamTitle='", 13))
            break;
    if (!*p)
        return;
    p += 13;
    char t[140];
    int k = 0;
    for (; *p && k < 138; p++) {
        if (*p == '\'' && (p[1] == ';' || !p[1]))
            break;
        t[k++] = *p;
    }
    r_show(t, k);
}
/* a song title from the station (UTF-8 or Latin-1) becomes the line shown */
static void r_show(const char *t, int k) {
    if (k > 139)
        k = 139;
    /* UTF-8 or Latin-1: with the encoding byte of ID3 in front, for to_ascii */
    unsigned char u[141];
    int utf = 1;
    for (int i = 0; i < k; i++) {
        unsigned char c = (unsigned char)t[i];
        if (c >= 0xC2 && c < 0xF0 && i + 1 < k && ((unsigned char)t[i + 1] & 0xC0) == 0x80)
            i++;
        else if (c >= 0x80)
            utf = 0;
    }
    u[0] = utf ? 3 : 0;
    memcpy(u + 1, t, (size_t)k);
    to_ascii(u, k + 1, r_now, sizeof r_now);
    title[0] = 0;
    int n = 0;
    for (const char *a = rs[radio].name; *a && n < 60; a++)
        title[n++] = *a;
    if (r_now[0]) {
        for (const char *a = ": "; *a; a++)
            title[n++] = *a;
        for (const char *a = r_now; *a && n < 138; a++)
            title[n++] = *a;
    }
    title[n] = 0;
}
/* Ogg Vorbis stations: pages from rb_ into libogg, packets into libvorbis. At every new song
 * such a station starts a new logical stream (chained Ogg) with fresh headers, whose comments
 * carry artist and title. */
static int r_ogg, r_oinit, r_odsp, r_ohdr, r_osync, r_obad;
static ogg_sync_state r_oy;
static ogg_stream_state r_os;
static vorbis_info r_vi;
static vorbis_comment r_vc;
static vorbis_dsp_state r_vd;
static vorbis_block r_vb;
static void og_clear(void) {
    if (r_odsp) {
        vorbis_block_clear(&r_vb);
        vorbis_dsp_clear(&r_vd);
        r_odsp = 0;
    }
    if (r_oinit) {
        ogg_stream_clear(&r_os);
        vorbis_comment_clear(&r_vc);
        vorbis_info_clear(&r_vi);
        r_oinit = 0;
    }
    r_ohdr = 0;
}
static void og_close(void) {
    og_clear();
    if (r_osync)
        ogg_sync_clear(&r_oy);
    r_osync = 0;
    r_ogg = 0;
}
static void og_newstream(int serial) {
    og_clear();
    vorbis_info_init(&r_vi);
    vorbis_comment_init(&r_vc);
    ogg_stream_init(&r_os, serial);
    r_oinit = 1;
    r_obad = 0;
}
static void og_comments(void) {
    char *ar = vorbis_comment_query(&r_vc, "ARTIST", 0), *ti = vorbis_comment_query(&r_vc, "TITLE", 0);
    char t[160];
    int k = 0;
    for (const char *a = ar; a && *a && k < 70; a++)
        t[k++] = *a;
    if (ar && *ar && ti && *ti)
        for (const char *a = " - "; *a; a++)
            t[k++] = *a;
    for (const char *a = ti; a && *a && k < 150; a++)
        t[k++] = *a;
    t[k] = 0;
    r_show(t, k);
}
static void og_packet(ogg_packet *op) {
    if (r_obad)
        return;
    if (r_ohdr < 3) {
        if (vorbis_synthesis_headerin(&r_vi, &r_vc, op) < 0) {
            r_obad = op->bytes >= 8 && !memcmp(op->packet, "OpusHead", 8) ? 2 : 1;
            return;
        }
        if (++r_ohdr == 3) {
            if (vorbis_synthesis_init(&r_vd, &r_vi) || vorbis_block_init(&r_vd, &r_vb)) {
                r_obad = 1;
                return;
            }
            r_odsp = 1;
            og_comments();
            if (fmt == F_RADIO && srate && (long)r_vi.rate != srate) /* another rate after a song */
                srate = (int)r_vi.rate;
        }
        return;
    }
    if (r_odsp && !vorbis_synthesis(&r_vb, op))
        vorbis_synthesis_blockin(&r_vd, &r_vb);
}
/* one step: 1 = something happened, 0 = more data is needed */
static int og_step(void) {
    if (r_oinit) {
        ogg_packet op;
        int p = ogg_stream_packetout(&r_os, &op);
        if (p == 1) {
            og_packet(&op);
            return 1;
        }
        if (p < 0)
            return 1; /* a gap in the stream: go on */
    }
    ogg_page og;
    if (ogg_sync_pageout(&r_oy, &og) == 1) {
        if (ogg_page_bos(&og))
            og_newstream(ogg_page_serialno(&og));
        if (r_oinit)
            ogg_stream_pagein(&r_os, &og);
        return 1;
    }
    long left = rb_len - rb_pos;
    if (left <= 0)
        return 0;
    long k = left > 8192 ? 8192 : left;
    char *b = ogg_sync_buffer(&r_oy, k);
    if (!b)
        return 0;
    memcpy(b, rb_ + rb_pos, (size_t)k);
    ogg_sync_wrote(&r_oy, k);
    rb_pos += k;
    return 1;
}
static int og_read(short *o, int n) {
    int g = 0;
    while (g < n) {
        if (r_odsp) {
            float **pcm;
            int a = vorbis_synthesis_pcmout(&r_vd, &pcm);
            if (a > 0) {
                int k = a < n - g ? a : n - g, two = r_vi.channels > 1;
                for (int i = 0; i < k; i++)
                    for (int c = 0; c < 2; c++) {
                        float v = pcm[two ? c : 0][i] * 32767.0f;
                        o[(g + i) * 2 + c] = v > 32767 ? 32767 : v < -32768 ? -32768 : (short)v;
                    }
                vorbis_synthesis_read(&r_vd, k);
                g += k;
                continue;
            }
        }
        if (!og_step())
            break;
    }
    return g;
}
static void radio_close(void) {
    if (radio < 0 && r_state == RS_OFF)
        return;
    vxh_close();
    og_close();
    radio = -1;
    r_state = RS_OFF;
    r_now[0] = 0;
}
/* takes what has come from the network, without waiting */
static void radio_net(void) {
    if (radio < 0 || r_ended)
        return;
    if (rb_pos > (long)sizeof rb_ / 2) { /* the decoded part goes */
        memmove(rb_, rb_ + rb_pos, (size_t)(rb_len - rb_pos));
        rb_len -= rb_pos;
        rb_pos = 0;
    }
    for (int turn = 0; turn < 16; turn++) {
        static unsigned char t[16384];
        long room = (long)sizeof rb_ - rb_len;
        if (room < (long)sizeof t)
            return; /* full: the network waits (paused, or far ahead) */
        long n = vxh_read(t, sizeof t);
        if (n == 0)
            return;
        if (n < 0) {
            r_ended = 1;
            return;
        }
        for (long i = 0; i < n;) {
            if (r_mleft > 0) { /* inside a title block */
                if (r_mn < (long)sizeof r_meta - 1)
                    r_meta[r_mn++] = (char)t[i];
                i++;
                if (!--r_mleft) {
                    r_meta[r_mn] = 0;
                    r_title();
                    r_mcount = r_metaint;
                }
                continue;
            }
            if (r_metaint && !r_mcount) { /* the length byte of the next block, times 16 */
                r_mleft = t[i++] * 16;
                r_mn = 0;
                if (!r_mleft)
                    r_mcount = r_metaint;
                continue;
            }
            long k = n - i;
            if (r_metaint && k > r_mcount)
                k = r_mcount;
            memcpy(rb_ + rb_len, t + i, (size_t)k);
            rb_len += k;
            i += k;
            if (r_metaint)
                r_mcount -= k;
        }
    }
}
/* decodes for the player: frames, 0 = nothing there just now (it never ends by itself) */
static int radio_read(short *o, int n) {
    int g = 0;
    while (g < n) {
        if (mp3_at >= mp3_have) {
            long left = rb_len - rb_pos;
            if (left < 2048 && !r_ended) /* wait for a whole frame */
                break;
            if (left <= 0)
                break;
            mp3dec_frame_info_t in;
            int s_ = mp3dec_decode_frame(&mp3, rb_ + rb_pos, (int)(left > 16384 ? 16384 : left),
                                         mp3_pcm, &in);
            if (!in.frame_bytes) {
                if (left > 16384)
                    rb_pos += 1024; /* nothing in 16 KB: not MP3, skip ahead */
                break;
            }
            rb_pos += in.frame_bytes;
            if (!s_)
                continue;
            mp3_have = s_;
            mp3_at = 0;
            if (in.channels == 1)
                for (int i = s_ - 1; i >= 0; i--) {
                    mp3_pcm[i * 2 + 1] = mp3_pcm[i];
                    mp3_pcm[i * 2] = mp3_pcm[i];
                }
            continue;
        }
        o[g * 2] = mp3_pcm[mp3_at * 2];
        o[g * 2 + 1] = mp3_pcm[mp3_at * 2 + 1];
        mp3_at++;
        g++;
    }
    return g;
}
static int read_src(short *o, int n) {
    switch (fmt) {
        case F_MP3:
            return mp3_read(o, n);
        case F_OGG:
            return stb_vorbis_get_samples_short_interleaved(vb, 2, o, n * 2);
        case F_FLAC: {
            static short t[8192 * 8];
            int ch = chans > 8 ? 8 : chans, k = n > 8192 ? 8192 : n;
            int g = (int)drflac_read_pcm_frames_s16(fl, (drflac_uint64)k, t);
            for (int i = 0; i < g; i++) {
                o[i * 2] = t[i * chans];
                o[i * 2 + 1] = t[i * chans + (ch > 1)];
            }
            return g;
        }
        case F_WAV:
            return wav_read(o, n);
        case F_GEN:
            return gd.read(&gd, o, n);
        case F_RADIO:
            return r_ogg ? og_read(o, n) : radio_read(o, n);
    }
    return 0;
}
static void seek_src(long fr) {
    if (fr < 0)
        fr = 0;
    if (total && fr >= total)
        fr = total - 1;
    switch (fmt) {
        case F_MP3: {
            long i = srate ? fr / (srate / 2) : 0;
            if (i >= mp3_nseek)
                i = mp3_nseek - 1;
            if (i < 0)
                i = 0;
            mp3_off = mp3_seek[i];
            mp3dec_init(&mp3);
            mp3_have = mp3_at = 0;
            break;
        }
        case F_OGG:
            stb_vorbis_seek_frame(vb, (unsigned)fr);
            break;
        case F_FLAC:
            drflac_seek_to_pcm_frame(fl, (drflac_uint64)fr);
            break;
        case F_WAV:
            wav_off = (wav_off - wav_off) + 0;
            {
                long o = 12;
                while (o + 8 <= flen && memcmp(file + o, "data", 4)) {
                    long l = file[o + 4] | file[o + 5] << 8 | file[o + 6] << 16 |
                             (long)file[o + 7] << 24;
                    o += 8 + l + (l & 1);
                }
                wav_off = o + 8 + fr * chans * (wav_bits / 8);
            }
            break;
        case F_GEN:
            gd.seek(&gd, fr);
            break;
    }
    dec_pos = fr;
}

/* ---------- tags ---------- */
static void to_ascii(const unsigned char *s, int n, char *o, int max) {
    int enc = n ? s[0] : 0, k = 0;
    s++;
    n--;
    int be = 0, i = 0;
    if ((enc == 1 || enc == 2) && n >= 2) {
        if (enc == 1) {
            be = s[0] == 0xFE;
            i = 2;
        } else
            be = 1;
        for (; i + 1 < n && k < max - 1; i += 2) {
            int c = be ? s[i] << 8 | s[i + 1] : s[i + 1] << 8 | s[i];
            if (!c)
                break;
            o[k++] = c < 127     ? (char)c
                     : c == 0xE4 ? (char)0x84
                     : c == 0xF6 ? (char)0x94
                     : c == 0xFC ? (char)0x81
                     : c == 0xC4 ? (char)0x8E
                     : c == 0xD6 ? (char)0x99
                     : c == 0xDC ? (char)0x9A
                     : c == 0xDF ? (char)0xE1
                                 : '?';
        }
    } else
        for (; i < n && k < max - 1 && s[i]; i++) {
            int c = s[i];
            if (enc == 3 && c >= 0xC0 && i + 1 < n) {
                c = (c & 31) << 6 | (s[++i] & 63);
            } else if (enc == 3 && c >= 0x80)
                c = '?';
            o[k++] = c < 127     ? (char)c
                     : c == 0xE4 ? (char)0x84
                     : c == 0xF6 ? (char)0x94
                     : c == 0xFC ? (char)0x81
                     : c == 0xC4 ? (char)0x8E
                     : c == 0xD6 ? (char)0x99
                     : c == 0xDC ? (char)0x9A
                     : c == 0xDF ? (char)0xE1
                                 : '?';
        }
    o[k] = 0;
    while (k && o[k - 1] == ' ')
        o[--k] = 0;
}
static void read_id3(void) {
    if (flen < 10 || memcmp(file, "ID3", 3))
        return;
    int ver = file[3];
    if (ver < 3 || ver > 4)
        return;
    long end = 10 + ((long)(file[6] & 127) << 21 | (file[7] & 127) << 14 | (file[8] & 127) << 7 |
                     (file[9] & 127)),
         o = 10;
    if (end > flen)
        end = flen;
    if (file[5] & 0x80)
        return; /* unsynchronised tags are rare, skip them */
    while (o + 10 < end && file[o]) {
        long l =
            ver == 4
                ? ((long)(file[o + 4] & 127) << 21 | (file[o + 5] & 127) << 14 |
                   (file[o + 6] & 127) << 7 | (file[o + 7] & 127))
                : ((long)file[o + 4] << 24 | file[o + 5] << 16 | file[o + 6] << 8 | file[o + 7]);
        const unsigned char *d = file + o + 10;
        if (l <= 0 || o + 10 + l > end)
            break;
        if (!memcmp(file + o, "TIT2", 4))
            to_ascii(d, (int)l, song, 70);
        if (!memcmp(file + o, "TPE1", 4))
            to_ascii(d, (int)l, artist, 70);
        o += 10 + l;
    }
}

/* ---------- sound path: resample to 48 kHz, equalizer, spectrum ---------- */
#define BLOCK 1024
#define FFTN  512
static const int bands[10] = {60, 170, 310, 600, 1000, 3000, 6000, 12000, 14000, 16000};
static const char *const band_txt[10] = {"60", "170", "310", "600", "1k",
                                         "3k", "6k",  "12k", "14k", "16k"};
static const struct {
    const char *n;
    signed char g[10];
} presets[8] = {{"Flat", {0, 0, 0, 0, 0, 0, 0, 0, 0, 0}},
                {"Rock", {5, 4, 2, -1, -2, 1, 3, 5, 5, 5}},
                {"Pop", {-1, 2, 4, 5, 4, 1, -1, -1, 1, 2}},
                {"Jazz", {4, 3, 1, 2, -1, -1, 0, 2, 3, 4}},
                {"Classical", {4, 3, 2, 0, 0, 0, -2, -3, -3, -4}},
                {"Bass", {8, 7, 5, 2, 0, 0, 0, 0, 0, 0}},
                {"Treble", {0, 0, 0, 0, 0, 2, 4, 6, 7, 8}},
                {"Vocal", {-2, -1, 2, 4, 5, 4, 2, 0, -1, -2}}};
typedef struct {
    float b0, b1, b2, a1, a2, z[2][2];
    int on;
} biquad;
static biquad eqf[10];
static float preamp = 1;
static void eq_update(void) {
    preamp = st.eqon ? (float)pow(10.0, st.pre / 20.0) : 1;
    for (int i = 0; i < 10; i++) {
        biquad *b = &eqf[i];
        b->on = st.eqon && (st.eq[i] > 0.01f || st.eq[i] < -0.01f);
        if (!b->on)
            continue;
        double A = pow(10.0, st.eq[i] / 40.0), w = 2 * M_PI * bands[i] / 48000,
               al = sin(w) / (2 * 1.4), c = cos(w), a0 = 1 + al / A;
        b->b0 = (float)((1 + al * A) / a0);
        b->b1 = (float)(-2 * c / a0);
        b->b2 = (float)((1 - al * A) / a0);
        b->a1 = (float)(-2 * c / a0);
        b->a2 = (float)((1 - al / A) / a0);
    }
}
static float scope[FFTN];
static int scope_at;
static short src[BLOCK * 4 + 8];
static int src_n, src_i;
static unsigned src_frac;
static int src_eof;
static void reset_path(void) {
    src_n = src_i = 0;
    src_frac = 0;
    src_eof = 0;
}
static void next_track(int dir, int from_end);
/* Fills out with n frames at 48 kHz. Returns frames, 0 at the end of the file */
static int produce(short *out, int n) {
    unsigned step = (unsigned)(((unsigned long)srate << 16) / 48000);
    int g = 0;
    while (g < n) {
        if (src_i + 1 >= src_n) {
            if (src_n) {
                src[0] = src[(src_n - 1) * 2];
                src[1] = src[(src_n - 1) * 2 + 1];
            }
            int k = read_src(src + 2, BLOCK);
            dec_pos += k;
            if (k <= 0) {
                if (fmt != F_RADIO) /* a radio station has only not sent enough yet */
                    src_eof = 1;
                break;
            }
            src_n = k + 1;
            src_i = 0;
        }
        int a = src_i, fr = (int)(src_frac >> 2); /* src_frac is 16 bit */
        int l = (src[a * 2] * (16384 - fr) + src[a * 2 + 2] * fr) >> 14;
        int r = (src[a * 2 + 1] * (16384 - fr) + src[a * 2 + 3] * fr) >> 14;
        out[g * 2] = (short)l;
        out[g * 2 + 1] = (short)r;
        g++;
        src_frac += step;
        src_i += (int)(src_frac >> 16);
        src_frac &= 0xFFFF;
    }
    return g;
}
static void shape(short *b, int n) {
    int any = preamp != 1;
    for (int i = 0; i < 10; i++)
        any |= eqf[i].on;
    for (int i = 0; i < n; i++) {
        float m = (b[i * 2] + b[i * 2 + 1]) * 0.5f;
        scope[scope_at] = m;
        scope_at = (scope_at + 1) % FFTN;
    }
    if (!any)
        return;
    for (int c = 0; c < 2; c++)
        for (int i = 0; i < n; i++) {
            float x = b[i * 2 + c] * preamp;
            for (int k = 0; k < 10; k++) {
                biquad *f = &eqf[k];
                if (!f->on)
                    continue;
                float y = f->b0 * x + f->z[c][0];
                f->z[c][0] = f->b1 * x - f->a1 * y + f->z[c][1];
                f->z[c][1] = f->b2 * x - f->a2 * y;
                x = y;
            }
            b[i * 2 + c] = x > 32000 ? 32000 : x < -32000 ? -32000 : (short)x;
        }
}
static void set_gain(void) {
    int v = st.mute ? 0 : st.vol * 256 / 100, l = v, r = v;
    if (st.bal > 0)
        l = v * (100 - st.bal) / 100;
    else
        r = v * (100 + st.bal) / 100;
    au_gain(l, r);
}

/* ---------- opening tracks ---------- */
static int ends(const char *s, const char *e) {
    int a = (int)strlen(s), b = (int)strlen(e);
    if (a < b)
        return 0;
    for (int i = 0; i < b; i++) {
        char c = s[a - b + i];
        if (c >= 'A' && c <= 'Z')
            c += 32;
        if (c != e[i])
            return 0;
    }
    return 1;
}
static int audio_name(const char *s) {
    static const char *const ex[] = {".mp3",  ".mp2", ".mp1", ".mpa",  ".ogg",  ".oga",
                                     ".flac", ".wav", ".aif", ".aiff", ".aifc", ".caf",
                                     ".wv",   ".tta", ".dsf", ".dff",  ".mka",  ".ac3"};
    for (unsigned i = 0; i < sizeof ex / sizeof ex[0]; i++)
        if (ends(s, ex[i]))
            return 1;
    return 0;
}
static void base_name(const char *p, char *o, int n) {
    const char *b = p;
    for (const char *q = p; *q; q++)
        if (*q == '/')
            b = q + 1;
    int i = 0;
    for (; b[i] && i < n - 1; i++)
        o[i] = b[i];
    o[i] = 0;
}
static void save_list(void);
static void draw(long t);
static void numtxt(char *o, long v);
/* WAV files are read while playing when they are big or come from a CD: no waiting */
static int stream_wav(const char *p) {
    vx_stat_t s;
    if (!ends(p, ".wav") || vx_stat(p, &s) < 0 || s.dir)
        return 0;
    return s.size > (24u << 20) || !memcmp(p, "/drives/cd", 10);
}
/* title and artist from the Vorbis comments of a FLAC file */
static void flac_tags(void) {
    long o = 4;
    for (int b = 0; b < 64 && o + 4 <= flen; b++) {
        int last = file[o] & 0x80, type = file[o] & 0x7F;
        long l = (long)file[o + 1] << 16 | file[o + 2] << 8 | file[o + 3];
        o += 4;
        if (o + l > flen)
            return;
        if (type == 4 && l >= 8) {
            const unsigned char *p = file + o, *e = p + l;
            long vl = (long)xc_le32(p);
            if (vl < 0 || vl > l - 8)
                return;
            p += 4 + vl;
            long n = (long)xc_le32(p);
            p += 4;
            for (long i = 0; i < n && p + 4 <= e; i++) {
                long cl = (long)xc_le32(p);
                p += 4;
                if (cl < 0 || cl > e - p)
                    return;
                if (cl > 6 && !song[0] && !memcmp(p, "TITLE=", 6))
                    mka_str(song, p + 6, cl - 6);
                if (cl > 7 && !artist[0] && !memcmp(p, "ARTIST=", 7))
                    mka_str(artist, p + 7, cl - 7);
                p += cl;
            }
            return;
        }
        if (last)
            return;
        o += l;
    }
}
static int load_track(int i) {
    track *t = &list[i];
    hp = hb;
    vb = 0;
    fl = 0;
    fmt = 0;
    total = 0;
    dec_pos = 0;
    kbps = 0;
    artist[0] = song[0] = 0;
    errmsg = 0;
    memset(&gd, 0, sizeof gd);
    gd_wo = -1;
    gd_wn = 0;
    gd_win = 0;
    mp3_layer = 3;
    if (!strcmp(t->path, "*intro")) {
        file = intro_mp3;
        flen = intro_end - intro_mp3;
    } else if (ends(t->path, ".dsf") || ends(t->path, ".dff") || stream_wav(t->path)) {
        /* DSD, big WAV files and audio CDs: only the start now, the rest while playing */
        vx_stat_t s;
        if (vx_stat(t->path, &s) < 0 || s.dir) {
            errmsg = vx_english() ? "File not found" : "Datei nicht gefunden";
            return 0;
        }
        xc_cpy(gd_path, t->path, PATHN);
        unsigned char *h = malloc(65536);
        long hn = h ? vx_read_at(t->path, h, 0, 65536) : 0;
        gd.fetch = gd_fetch;
        gd.n = (long)s.size;
        int wv = ends(t->path, ".wav");
        if (hn <= 0 || !(wv ? wavs_open(&gd, h, hn) : dsd_open(&gd, h, hn))) {
            errmsg =
                vx_english() ? "Unsupported or damaged file" : "Datei defekt oder Format unbekannt";
            return 0;
        }
        free(h);
        if (gd.title[0])
            xc_cpy(song, gd.title, sizeof song);
        if (gd.artist[0])
            xc_cpy(artist, gd.artist, sizeof artist);
        file = 0;
        flen = (long)s.size;
        fmt = F_GEN;
        srate = gd.srate;
        chans = gd.chans;
        total = gd.total;
        kbps = gd.kbps;
        t->secs = srate ? (int)(total / srate) : 0;
        return 1;
    } else {
        vx_stat_t s;
        if (vx_stat(t->path, &s) < 0 || s.dir || s.size > (200u << 20)) {
            errmsg = vx_english() ? "File not found" : "Datei nicht gefunden";
            return 0;
        }
        char *b = malloc(s.size + 16);
        if (!b) {
            errmsg = vx_english() ? "File too large" : "Datei zu gross";
            return 0;
        }
        /* Read in parts: the music before, the visualizer and other programs keep running */
        static char msg[40];
        long n = 0, last = vx_ms();
        while (n < (long)s.size) {
            long k = vx_read_at(t->path, b + n, (unsigned long)n, s.size - n);
            if (k <= 0)
                break;
            n += k;
            if (vx_ms() - last > 60) {
                const char *l = vx_english() ? "Loading " : "Lade ";
                int m = 0;
                for (; l[m]; m++)
                    msg[m] = l[m];
                numtxt(msg + m, (long)((long long)n * 100 / (long long)s.size));
                m = (int)strlen(msg);
                msg[m++] = ' ';
                msg[m++] = '%';
                msg[m] = 0;
                errmsg = msg;
                draw(vx_ms());
                errmsg = 0;
                last = vx_ms();
            }
        }
        if (n <= 0 || n < (long)s.size) {
            free(b);
            errmsg = vx_english() ? "Cannot read file" : "Datei nicht lesbar";
            return 0;
        }
        file = (unsigned char *)b;
        flen = n;
    }
    int ok = 0;
    /* first the formats of xzncodec.h; Matroska may give back a stream for the others */
    gd.f = file;
    gd.n = flen;
    int gr = xd_open(&gd, t->path);
    if (gr == 2) {
        file = gd.f;
        flen = gd.n;
    }
    if (gd.title[0])
        xc_cpy(song, gd.title, sizeof song);
    if (gd.artist[0])
        xc_cpy(artist, gd.artist, sizeof artist);
    if (gr == 1) {
        fmt = F_GEN;
        srate = gd.srate;
        chans = gd.chans;
        total = gd.total;
        kbps = gd.kbps;
        ok = 1;
    } else if (flen > 4 && !memcmp(file, "OggS", 4)) {
        int e;
        vb = stb_vorbis_open_memory(file, (int)flen, &e, 0);
        if (vb) {
            stb_vorbis_info in = stb_vorbis_get_info(vb);
            srate = (int)in.sample_rate;
            chans = in.channels;
            total = stb_vorbis_stream_length_in_samples(vb);
            kbps = total ? (int)(flen * 8 / (total * 1000 / srate + 1)) : 0;
            fmt = F_OGG;
            ok = chans >= 1;
        }
    } else if (flen > 4 && !memcmp(file, "fLaC", 4)) {
        flac_tags();
        fl = drflac_open_memory(file, (size_t)flen, 0);
        if (fl) {
            srate = (int)fl->sampleRate;
            chans = fl->channels;
            total = (long)fl->totalPCMFrameCount;
            kbps = total ? (int)(flen * 8 / (total * 1000 / srate + 1)) : 0;
            fmt = F_FLAC;
            ok = 1;
        }
    } else if (flen > 4 && !memcmp(file, "RIFF", 4)) {
        ok = wav_open();
        if (ok) {
            fmt = F_WAV;
            wav_tags(file, flen, song, artist, 0);
        }
    } else {
        read_id3();
        ok = mp3_open();
        if (ok)
            fmt = F_MP3;
    }
    if (!ok || srate < 4000 || srate > 192000) {
        fmt = 0;
        errmsg =
            vx_english() ? "Unsupported or damaged file" : "Datei defekt oder Format unbekannt";
        return 0;
    }
    t->secs = srate ? (int)(total / srate) : 0;
    return 1;
}
static void set_title(int i) {
    track *t = &list[i];
    if (song[0] && artist[0]) {
        int k = 0;
        for (const char *a = artist; *a && k < 60; a++)
            title[k++] = *a;
        title[k++] = ' ';
        title[k++] = '-';
        title[k++] = ' ';
        for (const char *a = song; *a && k < 130; a++)
            title[k++] = *a;
        title[k] = 0;
    } else if (song[0]) {
        memcpy(title, song, sizeof song);
        title[69] = 0;
    } else {
        int k = 0;
        for (; t->name[k]; k++)
            title[k] = t->name[k];
        title[k] = 0;
    }
}
/* Starts track i. gapless keeps what is already in the stream */
static void snap(tinfo *t) {
    const char *f = fmt == F_MP3    ? (mp3_layer == 2   ? "MP2"
                                       : mp3_layer == 1 ? "MP1"
                                                        : "MP3")
                    : fmt == F_OGG  ? "Ogg Vorbis"
                    : fmt == F_FLAC ? "FLAC"
                    : fmt == F_WAV  ? "WAV"
                    : fmt == F_GEN  ? gd.name
                    : fmt == F_RADIO ? (r_ogg ? "Vorbis Radio" : "MP3 Radio")
                                    : "";
    int k = 0;
    for (; f && f[k] && k < 15; k++)
        t->nm[k] = f[k];
    t->nm[k] = 0;
    t->srate = srate;
    t->chans = chans;
    t->kbps = kbps;
    t->total = total;
}
static void radio_close(void);
static void play(int i, long start_ms, int gapless) {
    resume_ms = 0;
    radio_close(); /* a track from the list or the CD ends the radio */
    if (i < 0 || (i >= nt && i != MAXT))
        return;
    if (i < nt)
        cdmode = 0;
    int prev_shown = shown;
    (void)prev_shown;
    cur = i;
    if (!load_track(i)) {
        playing = 0;
        shown = i;
        memset(&si, 0, sizeof si);
        title[0] = 0;
        base_name(list[i].name, title, 70);
        if (!gapless)
            au_flush();
        return;
    }
    reset_path();
    for (int k = 0; k < 10; k++) {
        eqf[k].z[0][0] = eqf[k].z[0][1] = eqf[k].z[1][0] = eqf[k].z[1][1] = 0;
    }
    if (start_ms > 0)
        seek_src(start_ms / 1000 * srate);
    long now = au_pos();
    if (!gapless) {
        au_flush();
        au_pause(0);
        paused = 0;
        flushed = written = now;
        t_start = now;
        base_ms = start_ms;
        shown = i;
        set_title(i);
        pend = -1;
        snap(&si);
    } else {
        pend = i;
        pend_at = written;
        pend_base = 0;
        snap(&pi_);
    }
    playing = 1;
    if (i < nt) {
        st.cur = i;
        save_list();
    }
}
static long now_ms(void) {
    if (!playing && !fmt)
        return 0;
    long p = au_pos() - t_start;
    if (p < 0)
        p = 0;
    return base_ms + p * 10 / 480;
}
static void seek_to(long ms) {
    if (!fmt || fmt == F_RADIO) /* live: nothing to seek */
        return;
    if (ms < 0)
        ms = 0;
    if (ms > total * 1000 / srate)
        ms = total * 1000 / srate;
    seek_src(ms / 100 * srate / 10);
    reset_path();
    au_flush();
    long now = au_pos();
    written = now;
    t_start = now;
    base_ms = ms;
    playing = 1;
    pend = -1;
}
static void stop_(void) {
    radio_close();
    playing = 0;
    paused = 0;
    au_flush();
    au_pause(0);
    fmt = 0;
    base_ms = 0;
}
static int pick_next(int dir) {
    if (cdmode)
        return cd_next(dir);
    if (!nt)
        return -1;
    if (st.shuf)
        return vx_random(nt);
    int n = cur + dir;
    if (n >= nt)
        return st.rep ? 0 : -1;
    if (n < 0)
        return 0;
    return n;
}
static void radio_start(int i);
static void next_track(int dir, int auto_) {
    if (radio >= 0) { /* N and P change the station */
        if (!auto_ && nrs)
            radio_start((radio + dir + nrs) % nrs);
        return;
    }
    int n = st.rep == 2 && auto_ ? cur : pick_next(dir);
    if (cur == MAXT && !cdmode && !(st.rep == 2 && auto_)) {
        /* a single file opened from Files: at its end XZN stops, N and P go to the playlist */
        n = auto_ || !nt ? -1 : sel >= 0 && sel < nt ? sel : 0;
        if (n < 0) {
            if (auto_)
                playing = 0;
            return;
        }
    }
    if (n < 0) {
        if (auto_)
            playing = 0;
        return;
    }
    play(n, 0, auto_);
    if (n < nt && n >= top_ + 8)
        top_ = n - 2;
}
static void radio_tick(void);
static void pump(void) {
    static short o[BLOCK * 2];
    if (radio >= 0) {
        radio_tick();
        if (r_state != RS_PLAY)
            return;
    }
    /* Up to 1.5 seconds ahead, filled up completely on every turn: while a game keeps the
     * system busy, XZN gets its turn less often and then has to catch up at once */
    for (int k = 0; k < 96 && playing; k++) {
        long inflight = written - au_pos();
        if (inflight > 72000 || au_free() < BLOCK)
            break;
        int n = produce(o, BLOCK);
        if (n > 0) {
            shape(o, n);
            au_write(o, n);
            written += n;
        } else if (fmt == F_RADIO)
            break; /* the network has not sent more yet */
        if (src_eof) {
            next_track(1, 1);
            break;
        }
    }
    if (pend >= 0 && au_pos() >= pend_at) { /* the new track is now audible */
        t_start = pend_at;
        base_ms = 0;
        shown = pend;
        set_title(pend);
        pend = -1;
        si = pi_;
    }
}

/* ---------- the radio: stations, starting, buffering ---------- */
static const char *const rs_def[][2] = {
    {"SomaFM: Groove Salad", "http://ice1.somafm.com/groovesalad-128-mp3"},
    {"SomaFM: Vaporwaves", "http://ice1.somafm.com/vaporwaves-128-mp3"},
    {"SomaFM: DEF CON Radio", "http://ice1.somafm.com/defcon-128-mp3"},
    {"SomaFM: Space Station Soma", "http://ice1.somafm.com/spacestation-128-mp3"},
    {"SomaFM: Drone Zone", "http://ice1.somafm.com/dronezone-128-mp3"},
    {"SomaFM: Secret Agent", "http://ice1.somafm.com/secretagent-128-mp3"},
};
/* messages of vxhttps come in UTF-8: the umlauts into the characters of Violyx */
static void u8cpy(char *o, const char *s, int max) {
    int k = 0;
    for (; *s && k < max - 1; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == 0xC3 && s[1]) {
            unsigned char d = (unsigned char)*++s;
            o[k++] = d == 0xA4 ? (char)0x84 : d == 0xB6 ? (char)0x94 : d == 0xBC ? (char)0x81
                   : d == 0x84 ? (char)0x8E : d == 0x96 ? (char)0x99 : d == 0x9C ? (char)0x9A
                   : d == 0x9F ? (char)0xE1 : '?';
        } else
            o[k++] = c < 128 ? (char)c : '?';
    }
    o[k] = 0;
}
static void rs_save(void) {
    static char b[RSN * (RNAM + RURL + 2)];
    long k = 0;
    for (int i = 0; i < nrs; i++) {
        for (const char *a = rs[i].name; *a; a++)
            b[k++] = *a;
        b[k++] = '\t';
        for (const char *a = rs[i].url; *a; a++)
            b[k++] = *a;
        b[k++] = '\n';
    }
    vx_write("radio", b, k);
}
static void rs_load(void) {
    if (rs_loaded)
        return;
    rs_loaded = 1;
    static char b[RSN * (RNAM + RURL + 2) + 1];
    long n = vx_read("radio", b, sizeof b - 1);
    nrs = 0;
    if (n < 0) { /* the first time: a few stations to start with */
        for (unsigned i = 0; i < sizeof rs_def / sizeof rs_def[0]; i++) {
            xc_cpy(rs[nrs].name, rs_def[i][0], RNAM);
            xc_cpy(rs[nrs].url, rs_def[i][1], RURL);
            nrs++;
        }
        return;
    }
    b[n] = 0;
    for (char *p = b; *p && nrs < RSN;) {
        char *e = p;
        while (*e && *e != '\n')
            e++;
        char *tab = p;
        while (tab < e && *tab != '\t')
            tab++;
        if (tab < e) {
            int a = (int)(tab - p), u = (int)(e - tab - 1);
            if (u > 0 && e[-1] == '\r')
                u--;
            if (a > RNAM - 1)
                a = RNAM - 1;
            if (u > RURL - 1)
                u = RURL - 1;
            memcpy(rs[nrs].name, p, (size_t)a);
            rs[nrs].name[a] = 0;
            memcpy(rs[nrs].url, tab + 1, (size_t)u);
            rs[nrs].url[u] = 0;
            if (u > 0)
                nrs++;
        }
        p = *e ? e + 1 : e;
    }
}
static int has(const char *s, const char *sub) {
    for (; *s; s++) {
        int i = 0;
        while (sub[i] && s[i] == sub[i])
            i++;
        if (!sub[i])
            return 1;
    }
    return 0;
}
static void radio_fail(const char *m) {
    u8cpy(r_msg, m, sizeof r_msg);
    vxh_close();
    r_state = RS_ERR;
    r_ended = 1;
    errmsg = r_msg;
    playing = 0;
    fmt = 0;
    au_flush();
}
static void radio_start(int i) {
    if (i < 0 || i >= nrs)
        return;
    stop_();
    cdmode = 0;
    cur = shown = -1;
    errmsg = 0;
    radio = i;
    rs_sel = i;
    r_state = RS_BUF;
    r_ended = 0;
    rb_len = rb_pos = 0;
    r_now[0] = 0;
    xc_cpy(title, rs[i].name, sizeof title);
    r_set(r_msg, "Verbinde ...", "Connecting ...", sizeof r_msg);
    draw(0); /* the message on the screen before the wait */
    vxh_res r;
    vxh_sinfo si_;
    static char url[RURL];
    xc_cpy(url, rs[i].url, RURL);
    for (int level = 0;; level++) {
        if (vxh_open(url, "Icy-MetaData: 1\r\n", &r, &si_) < 0) {
            radio_fail(r.err[0] ? r.err : vx_english() ? "No connection" : "Keine Verbindung");
            return;
        }
        int lst = has(si_.type, "scpls") || has(si_.type, "mpegurl") || ends(url, ".pls") ||
                  ends(url, ".m3u");
        if (!lst)
            break;
        if (level) {
            radio_fail(vx_english() ? "Playlist inside a playlist" : "Playlist in einer Playlist");
            return;
        }
        /* a playlist (.pls, .m3u): the first address in it */
        static char pl[16384];
        long n = 0, until = vx_ms() + 10000;
        while (n < (long)sizeof pl - 1 && vx_ms() < until) {
            long k = vxh_read(pl + n, (long)sizeof pl - 1 - n);
            if (k < 0)
                break;
            if (!k)
                vx_wait(10);
            n += k;
        }
        pl[n] = 0;
        vxh_close();
        char *a = 0;
        for (char *p = pl; *p && !a; p++)
            if ((p[0] == 'h' && p[1] == 't' && p[2] == 't' && p[3] == 'p') && (p == pl || p[-1] == '=' ||
                                                                                p[-1] == '\n'))
                a = p;
        if (!a) {
            radio_fail(vx_english() ? "No address in the playlist" : "Keine Adresse in der Playlist");
            return;
        }
        int k = 0;
        while (a[k] && a[k] != '\r' && a[k] != '\n' && k < RURL - 1) {
            url[k] = a[k];
            k++;
        }
        url[k] = 0;
    }
    int ogg = has(si_.type, "ogg") || has(si_.type, "vorbis");
    if (si_.type[0] && !ogg && !has(si_.type, "mpeg") && !has(si_.type, "mp3") && !has(si_.type, "octet")) {
        char m[100];
        int k = 0;
        const char *a = vx_english() ? "Only MP3 and Ogg Vorbis work (this one sends "
                                     : "Nur MP3 und Ogg Vorbis gehen (dieser sendet ";
        for (; *a; a++)
            m[k++] = *a;
        for (a = si_.type; *a && *a != ';' && k < 95; a++)
            m[k++] = *a;
        m[k++] = ')';
        m[k] = 0;
        radio_fail(m);
        return;
    }
    xc_cpy(r_type, si_.type, sizeof r_type);
    if (!rs[i].name[0] && si_.name[0])
        xc_cpy(title, si_.name, sizeof title);
    r_metaint = si_.metaint;
    r_mcount = r_metaint;
    r_mleft = 0;
    r_kbps = si_.kbps;
    fmt = F_RADIO;
    og_close();
    r_ogg = ogg; /* or found by the first bytes, when the station gives no type */
    total = 0;
    kbps = r_kbps;
    srate = 0;
    mp3dec_init(&mp3);
    mp3_have = mp3_at = 0;
    r_bufat = vx_ms();
    r_set(r_msg, "Puffere ...", "Buffering ...", sizeof r_msg);
}
/* every turn: take from the network, start when enough is there, buffer again when it runs dry */
static void radio_tick(void) {
    if (r_state != RS_BUF && r_state != RS_PLAY)
        return;
    radio_net();
    long have = rb_len - rb_pos, ahead = written - au_pos();
    if (r_state == RS_BUF) {
        long need = (r_kbps > 0 && r_kbps < 400 ? r_kbps : 128) * 1000 / 8 * 3; /* 3 seconds */
        /* enough for 3 seconds, or a few seconds of waiting on a station with a low rate */
        if (have >= need || (have > 4096 && (r_ended || vx_ms() - r_bufat > 4000))) {
            if (!r_ogg && !playing && have >= 4 && !memcmp(rb_ + rb_pos, "OggS", 4))
                r_ogg = 1;
            if (r_ogg) { /* the three headers tell the sample rate */
                if (!r_osync) {
                    ogg_sync_init(&r_oy);
                    r_osync = 1;
                }
                while (r_ohdr < 3 && !r_obad && og_step())
                    ;
                if (r_ohdr < 3) {
                    radio_fail(r_obad == 2 ? (vx_english() ? "Ogg Opus does not work yet (only Vorbis)"
                                                           : "Ogg Opus geht noch nicht (nur Vorbis)")
                                           : (vx_english() ? "This is not Ogg Vorbis" : "Das ist kein Ogg Vorbis"));
                    return;
                }
                if (!playing) {
                    srate = (int)r_vi.rate;
                    chans = r_vi.channels;
                    if (!r_kbps)
                        kbps = (int)(r_vi.bitrate_nominal / 1000);
                    reset_path();
                    au_flush();
                    au_pause(0);
                    paused = 0;
                    flushed = written = t_start = au_pos();
                    base_ms = 0;
                    pend = -1;
                    playing = 1;
                    snap(&si);
                }
                r_state = RS_PLAY;
                r_msg[0] = 0;
                return;
            }
            /* the first frame tells the sample rate */
            mp3dec_frame_info_t in;
            int s_ = 0;
            for (int tries = 0; tries < 64; tries++) {
                long left = rb_len - rb_pos;
                if (left < 512)
                    break;
                s_ = mp3dec_decode_frame(&mp3, rb_ + rb_pos, (int)(left > 16384 ? 16384 : left), 0, &in);
                if (s_)
                    break;
                rb_pos += in.frame_bytes ? in.frame_bytes : 1024;
            }
            mp3dec_init(&mp3);
            if (!s_) {
                radio_fail(vx_english() ? "This is not MP3" : "Das ist kein MP3");
                return;
            }
            if (!playing || in.hz != srate) { /* the start (not after buffering again) */
                srate = in.hz;
                chans = in.channels;
                if (!r_kbps)
                    kbps = in.bitrate_kbps;
                reset_path();
                au_flush();
                au_pause(0);
                paused = 0;
                flushed = written = t_start = au_pos();
                base_ms = 0;
                pend = -1;
                playing = 1;
                snap(&si);
            }
            r_state = RS_PLAY;
            r_msg[0] = 0;
            return;
        }
        if (r_ended)
            radio_fail(vx_english() ? "The station ended the connection" : "Der Sender hat die Verbindung beendet");
        else if (!have && vx_ms() - r_bufat > 20000)
            radio_fail(vx_english() ? "The station sends nothing" : "Der Sender schickt nichts");
        return;
    }
    if (have < 2048 && ahead < 4800) { /* run dry */
        if (r_ended) {
            radio_fail(vx_english() ? "The station ended the connection" : "Der Sender hat die Verbindung beendet");
            return;
        }
        if (paused)
            return;
        r_state = RS_BUF;
        r_bufat = vx_ms();
        r_set(r_msg, "Puffere ...", "Buffering ...", sizeof r_msg);
    }
}

/* ---------- saving ---------- */
static void save_state(void) {
    st.pos = playing || fmt ? (int)(now_ms() / 1000) : (int)(resume_ms / 1000);
    vx_write("state", &st, sizeof st);
}
static char lb[MAXT * (PATHN + NAMEN + 12)];
static void save_list(void) {
    int o = 0;
    for (int i = 0; i < nt; i++) {
        track *t = &list[i];
        for (const char *s = t->path; *s; s++)
            lb[o++] = *s;
        lb[o++] = '\t';
        for (const char *s = t->name; *s; s++)
            lb[o++] = *s;
        lb[o++] = '\t';
        char d[12];
        int n = 0, v = t->secs;
        do {
            d[n++] = (char)('0' + v % 10);
            v /= 10;
        } while (v);
        while (n)
            lb[o++] = d[--n];
        lb[o++] = '\n';
    }
    vx_write("playlist", lb, (size_t)o);
    save_state();
}
static void add_track(const char *path, const char *name) {
    if (nt >= MAXT || strlen(path) >= PATHN)
        return;
    for (int i = 0; i < nt; i++)
        if (!strcmp(list[i].path, path))
            return;
    if (nm_next > nt)
        nm_next = nt;
    track *t = &list[nt++];
    memcpy(t->path, path, strlen(path) + 1);
    int i = 0;
    for (; name[i] && i < NAMEN - 1; i++)
        t->name[i] = name[i];
    t->name[i] = 0;
    t->secs = 0;
}
static void load_list(void) {
    long n = vx_read("playlist", lb, sizeof lb - 1);
    nt = 0;
    if (n > 0) {
        lb[n] = 0;
        char *p = lb;
        while (*p && nt < MAXT) {
            char *e = p;
            while (*e && *e != '\n')
                e++;
            char *a = p;
            while (a < e && *a != '\t')
                a++;
            char *b = a + 1;
            while (b < e && *b != '\t')
                b++;
            if (a < e && b < e && a - p < PATHN && b - a - 1 < NAMEN) {
                track *t = &list[nt++];
                memcpy(t->path, p, (size_t)(a - p));
                t->path[a - p] = 0;
                memcpy(t->name, a + 1, (size_t)(b - a - 1));
                t->name[b - a - 1] = 0;
                t->secs = 0;
                for (char *q = b + 1; q < e && *q >= '0' && *q <= '9'; q++)
                    t->secs = t->secs * 10 + *q - '0';
            }
            p = *e ? e + 1 : e;
        }
    }
    if (!nt)
        add_track("*intro", "XZN Intro (Sample)");
}

/* ---------- colours, drawing ---------- */
typedef struct {
    const char *n;
    uint8_t bg, panel, raised, dim, text, hi, lcd, bar1, bar2, top;
} scheme;
static const scheme schemes[5] = {{"Violet", 233, 235, 238, 98, 189, 231, 141, 93, 141, 201},
                                  {"Amber", 233, 235, 238, 137, 223, 231, 215, 172, 215, 226},
                                  {"Cyan", 233, 235, 238, 67, 152, 231, 80, 31, 80, 123},
                                  {"Rose", 233, 235, 238, 132, 218, 231, 211, 161, 211, 225},
                                  {"Lime", 233, 235, 238, 71, 151, 231, 119, 34, 119, 193}};
static const scheme *S;
static int W, H;
static void fillr(int x, int y, int w, int h, uint8_t bg) {
    for (int j = 0; j < h; j++)
        for (int i = 0; i < w; i++)
            vx_paint(x + i, y + j, ' ', S->text, bg);
}
static int tx(int x, int y, const char *s, uint8_t fg, uint8_t bg, int max) {
    int n = 0;
    for (; *s && n < max; s++, n++)
        vx_paint(x++, y, *s, fg, bg);
    return n;
}
static void mmss(char *o, long s) {
    if (s < 0)
        s = 0;
    if (s > 359999)
        s = 359999;
    long m = s / 60;
    if (m > 99) {
        o[0] = (char)('0' + m / 100);
        o++;
        m %= 100;
    }
    o[0] = (char)('0' + m / 10);
    o[1] = (char)('0' + m % 10);
    o[2] = ':';
    o[3] = (char)('0' + s % 60 / 10);
    o[4] = (char)('0' + s % 10);
    o[5] = 0;
}
static void numtxt(char *o, long v) {
    char d[12];
    int n = 0;
    do {
        d[n++] = (char)('0' + v % 10);
        v /= 10;
    } while (v);
    while (n)
        *o++ = d[--n];
    *o = 0;
}
static int button(int x, int y, const char *s, int on) {
    int n = (int)strlen(s);
    vx_paint(x, y, ' ', S->hi, on ? S->bar2 : S->raised);
    tx(x + 1, y, s, on ? 16 : S->hi, on ? S->bar2 : S->raised, n);
    vx_paint(x + n + 1, y, ' ', S->hi, on ? S->bar2 : S->raised);
    return n + 3;
}
static void half(int x, int y2,
                 uint8_t c) { /* a pixel at half-cell height, drawn with the buffer of the row */
    static uint8_t row[240][100][2];
    if (x < 0 || x >= 240 || y2 < 0 || y2 >= 200)
        return;
    row[x][y2 / 2][y2 & 1] = c;
    vx_paint(x, y2 / 2, (char)0xDF, row[x][y2 / 2][0], row[x][y2 / 2][1]);
}

/* The banner is a real picture: 4x8 pixels per cell, so the XZN lettering stays smooth */
static uint8_t bimg[960 * 64];
static void idx_rgb(int i, int *r, int *g, int *b) {
    static const uint8_t L6[6] = {0, 95, 135, 175, 215, 255};
    if (i >= 232) {
        *r = *g = *b = 8 + 10 * (i - 232);
        return;
    }
    if (i < 16)
        i = 16;
    i -= 16;
    *r = L6[i / 36];
    *g = L6[i / 6 % 6];
    *b = L6[i % 6];
}
/* Four close shades per scheme, from dark to light, mixed with ordered dithering into a soft
 * gradient */
static const uint8_t grad[5][4] = {
    {54, 55, 91, 92}, {94, 130, 136, 172}, {23, 24, 30, 31}, {89, 125, 126, 162}, {22, 28, 34, 70}};
static const signed char bayer[4][4] = {
    {0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
static int lv(int v) {
    return v < 48 ? 0 : v < 115 ? 1 : (v - 35) / 40 > 5 ? 5 : (v - 35) / 40;
}
static uint8_t near_rgb(int r, int g, int b) {
    return (uint8_t)(16 + 36 * lv(r) + 6 * lv(g) + lv(b));
}
static void banner(int y, int h, long t) {
    int pw = W * 4, ph = h * 8;
    if (pw > 960)
        pw = 960;
    if (ph > 32)
        ph = 32;
    const uint8_t *g = grad[st.scheme];
    int sheen = (int)(t / 25) % (pw + 120) - 60; /* a soft light moves slowly across */
    for (int j = 0; j < ph; j++)
        for (int i = 0; i < pw; i++) {
            int f = (ph - 1 - j) * 400 / ph + i * 200 / pw; /* 0..600: light at the bottom right */
            int d = i - sheen - j / 2;
            if (d < 0)
                d = -d;
            if (d < 40)
                f += (40 - d) * 3;
            if (f > 599)
                f = 599;
            int k = f / 200, part = (f % 200) * 16 / 200;
            bimg[j * pw + i] = g[k + (part > bayer[j & 3][i & 3])];
        }
    int big = ph >= 32, lw = big ? LOGOB_W : LOGOS_W, lh = big ? LOGOB_H : LOGOS_H;
    const unsigned char *lp = big ? logoB_px : logoS_px;
    int ox = big ? 12 : 6, oy = (ph - lh) / 2;
    for (int j = 0; j < lh; j++)
        for (int i = 0; i < lw; i++) {
            int a = lp[j * lw + i], X = ox + i, Y = oy + j;
            if (!a || X >= pw || Y < 0 || Y >= ph)
                continue;
            int r, gg, b;
            idx_rgb(bimg[Y * pw + X], &r, &gg, &b);
            bimg[Y * pw + X] = a > 200
                                   ? 231
                                   : near_rgb(r + (255 - r) * a / 255, gg + (255 - gg) * a / 255,
                                              b + (255 - b) * a / 255);
        }
    if (overlay == O_ABOUT) { /* the logo for the Info window sits below the banner */
        for (int j = 0; j < 32; j++) {
            memset(bimg + (ph + j) * pw, 0, (size_t)pw);
            memcpy(bimg + (ph + j) * pw, logo_icon + j * 32, 32);
        }
        vx_image(bimg, pw, ph + 32);
    } else
        vx_image(bimg, pw, ph);
    for (int j = 0; j < ph / 8; j++)
        for (int i = 0; i < pw / 4; i++)
            vx_pixcell(i, y + j, i, j);
}
static void slider(int x, int y, int w, int v, int max, uint8_t fg) {
    int p = max ? v * w / max : 0;
    for (int i = 0; i < w; i++)
        vx_paint(x + i, y, (char)(i < p ? 0xDB : 0xB0), i < p ? fg : S->raised, S->panel);
}
/* FFT on the newest samples, drawn as bars */
static float bar[120], peak[120];
static void spectrum(int y, int h, int w, int bars) {
    static float re[FFTN], im[FFTN], win[FFTN];
    static int ready;
    if (!ready) {
        ready = 1;
        for (int i = 0; i < FFTN; i++)
            win[i] = (float)(0.5 - 0.5 * cos(2 * M_PI * i / FFTN));
    }
    for (int i = 0; i < FFTN; i++) {
        re[i] = scope[(scope_at + i) % FFTN] * win[i] / 32768.0f;
        im[i] = 0;
    }
    for (int i = 1, j = 0; i < FFTN; i++) {
        int b = FFTN >> 1;
        for (; j & b; b >>= 1)
            j ^= b;
        j ^= b;
        if (i < j) {
            float t = re[i];
            re[i] = re[j];
            re[j] = t;
        }
    }
    for (int l = 2; l <= FFTN; l <<= 1) {
        double a = -2 * M_PI / l;
        float wr = (float)cos(a), wi = (float)sin(a);
        for (int i = 0; i < FFTN; i += l) {
            float cr = 1, ci = 0;
            for (int k = 0; k < l / 2; k++) {
                int p = i + k, q = p + l / 2;
                float xr = re[q] * cr - im[q] * ci, xi = re[q] * ci + im[q] * cr;
                re[q] = re[p] - xr;
                im[q] = im[p] - xi;
                re[p] += xr;
                im[p] += xi;
                float t = cr * wr - ci * wi;
                ci = cr * wi + ci * wr;
                cr = t;
            }
        }
    }
    if (bars > 120)
        bars = 120;
    for (int b = 0; b < bars; b++) {
        int a = 1 + (int)(pow(180.0, (double)b / bars)),
            e = 1 + (int)(pow(180.0, (double)(b + 1) / bars));
        if (e <= a)
            e = a + 1;
        float m = 0;
        for (int i = a; i < e && i < FFTN / 2; i++) {
            float v = re[i] * re[i] + im[i] * im[i];
            if (v > m)
                m = v;
        }
        float d = (float)((10 * log(m / (float)(FFTN * FFTN / 16) + 1e-9) / 2.302585 + 60) /
                          60); /* -60..0 dB */
        if (paused || !playing)
            d = 0;
        if (d < 0)
            d = 0;
        if (d > 1)
            d = 1;
        bar[b] = d > bar[b] ? d : bar[b] * 0.82f;
        peak[b] = bar[b] > peak[b] ? bar[b] : peak[b] - 0.03f;
    }
    int cw = w / bars;
    if (cw < 1)
        cw = 1;
    int px = h * 2;
    for (int b = 0; b < bars; b++) {
        int v = (int)(bar[b] * px + .5f), pk = (int)(peak[b] * px + .5f);
        for (int j = 0; j < px; j++) {
            int fromb = px - 1 - j;
            uint8_t c = fromb < v ? (fromb * 3 > px * 2 ? S->top
                                     : fromb * 3 > px   ? S->bar2
                                                        : S->bar1)
                                  : (fromb == pk && pk > 1 ? S->hi : S->panel);
            for (int k = 0; k < cw - (cw > 1); k++)
                half(b * cw + k, y * 2 + j, c);
            if (cw > 1)
                half(b * cw + cw - 1, y * 2 + j, S->panel);
        }
    }
}

/* ---------- picker for files ---------- */
static char pk_path[PATHN], pk_buf[32768];
static char *pk_it[1024];
static int pk_n, pk_sel, pk_top;
static void pk_load(void) {
    pk_n = pk_sel = pk_top = 0;
    if (!pk_path[0]) {
        static char *r[3] = {"home/", "downloads/", "drives/"};
        for (int i = 0; i < 3; i++)
            pk_it[pk_n++] = r[i];
        return;
    }
    long n = vx_list(pk_path, pk_buf, sizeof pk_buf);
    if (n <= 0)
        return;
    for (char *p = pk_buf; p < pk_buf + n && pk_n < 1024;) {
        int l = (int)strlen(p);
        if (p[l - 1] == '/' || audio_name(p))
            pk_it[pk_n++] = p;
        p += l + 1;
    }
}
static int join(char *o, const char *a, const char *b) {
    int n = 0;
    for (; *a && n < PATHN - 2; a++)
        o[n++] = *a;
    if (!n || o[n - 1] != '/')
        o[n++] = '/';
    for (; *b && n < PATHN - 1; b++)
        o[n++] = *b;
    if (n && o[n - 1] == '/')
        n--;
    o[n] = 0;
    return n;
}
static void add_folder(const char *dir, int depth) {
    static char buf[4][8192];
    if (depth > 3)
        return;
    long n = vx_list(dir, buf[depth], sizeof buf[depth]);
    if (n <= 0)
        return;
    for (char *p = buf[depth]; p < buf[depth] + n;) {
        int l = (int)strlen(p);
        char f[PATHN];
        join(f, dir, p);
        if (p[l - 1] == '/')
            add_folder(f, depth + 1);
        else if (audio_name(p)) {
            char nm[NAMEN];
            base_name(f, nm, NAMEN);
            add_track(f, nm);
        }
        p += l + 1;
    }
}
/* ---------- ripping an audio CD to FLAC, OGG or WAV ---------- */
static void set_overlay(int o);
#define RIPN 99
static char rp_src[PATHN], rp_name[RIPN][NAMEN], rp_album[70], rp_artist[70], rp_dir[PATHN];
static char rp_tg[9][12], rp_out[PATHN];
static const char *rp_msg;
enum { RF_FLAC, RF_WAV, RF_OGG };
static int rp_n, rp_fmt, rp_tgt, rp_ntg, rp_state, rp_i, rp_open_; /* rp_fmt: RF_FLAC, ... */
static xo_enc rp_ogg;
static int rp_pick[RIPN], rp_cnt, rp_k, rp_eject; /* tracks to rip, how many, the k-th now */
static long rp_pos, rp_size, rp_hlen, rp_on, rp_done, rp_all, rp_t0;
static unsigned rp_fno;
static unsigned char rp_obuf[1 << 20], rp_ibuf[XF_BLOCK * 4 * 16];
enum {
    R_SETUP,
    R_RUN,
    R_DONE,
    R_ERR
};
/* the characters FAT and exFAT do not allow in names are left out */
static void rp_clean(char *o, const char *s, int max) {
    int k = 0;
    for (; *s && k < max - 1; s++) {
        char c = *s;
        if (c == '/' || c == '\\' || c == ':' || c == '|')
            c = '-';
        if (c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || (unsigned char)c < 32)
            continue;
        if (c == ' ' && (!k || o[k - 1] == ' '))
            continue;
        o[k++] = c;
    }
    while (k && (o[k - 1] == ' ' || o[k - 1] == '.'))
        k--;
    o[k] = 0;
}
static void cd_eject_now(void);
static void rp_open(const char *dir) {
    rp_n = rp_state = rp_tgt = rp_ntg = 0;
    rp_album[0] = rp_artist[0] = 0;
    rp_msg = 0;
    xc_cpy(rp_src, dir, PATHN);
    static char b[8192];
    long n = vx_list(dir, b, sizeof b);
    for (char *p = b; n > 0 && p < b + n && rp_n < RIPN;) {
        int l = (int)strlen(p);
        if (ends(p, ".wav"))
            xc_cpy(rp_name[rp_n++], p, NAMEN);
        p += l + 1;
    }
    if (rp_n) { /* album and artist from the first track (CD-Text) */
        char f[PATHN], t[70] = "";
        join(f, dir, rp_name[0]);
        long k = vx_read_at(f, rp_ibuf, 0, 2048);
        if (k > 0)
            wav_tags(rp_ibuf, k, t, rp_artist, rp_album);
    }
    xc_cpy(rp_tg[rp_ntg++], "home", 12);
    n = vx_list("/drives", b, sizeof b);
    for (char *p = b; n > 0 && p < b + n && rp_ntg < 9;) {
        int l = (int)strlen(p);
        if (!memcmp(p, "usb", 3) && l < 12) {
            xc_cpy(rp_tg[rp_ntg], p, 12);
            if (l && rp_tg[rp_ntg][l - 1] == '/')
                rp_tg[rp_ntg][l - 1] = 0;
            rp_ntg++;
        }
        p += l + 1;
    }
}
/* the folder for the rip: Music/Artist - Album, a number added if it is there already */
static void rp_folder(char *o) {
    char base[PATHN], nm[140];
    const char *mus = vx_english() ? "Music" : "Musik";
    if (rp_tgt)
        join(base, "/drives", rp_tg[rp_tgt]);
    else
        xc_cpy(base, "/home", PATHN);
    join(base, base, mus);
    if (rp_artist[0] && rp_album[0]) {
        int k = 0;
        for (const char *a = rp_artist; *a && k < 60; a++)
            nm[k++] = *a;
        for (const char *a = " - "; *a; a++)
            nm[k++] = *a;
        for (const char *a = rp_album; *a && k < 130; a++)
            nm[k++] = *a;
        nm[k] = 0;
    } else
        xc_cpy(nm, rp_album[0] ? rp_album : "Audio-CD", 70);
    char c[80];
    rp_clean(c, nm, 70);
    if (!c[0])
        xc_cpy(c, "Audio-CD", 80);
    join(o, base, c);
    vx_stat_t s;
    for (int i = 2; i < 100 && vx_stat(o, &s) >= 0; i++) {
        char t[90];
        int k = (int)strlen(c);
        memcpy(t, c, (size_t)k);
        t[k++] = ' ';
        numtxt(t + k, i);
        join(o, base, t);
    }
}
static void rp_fail(const char *de, const char *en) {
    rp_msg = vx_english() ? en : de;
    rp_state = R_ERR;
    if (rp_open_)
        vx_remove(rp_out); /* no half track */
    rp_open_ = 0;
    xo_end(&rp_ogg);
}
static void rp_start(void) {
    rp_folder(rp_dir);
    char base[PATHN];
    xc_cpy(base, rp_dir, PATHN);
    int l = (int)strlen(base);
    while (l && base[l - 1] != '/')
        l--;
    base[l ? l - 1 : 0] = 0;
    rp_all = rp_done = rp_cnt = rp_k = 0;
    for (int i = 0; i < rp_n; i++) {
        if (!rp_pick[i])
            continue;
        rp_cnt++;
        char f[PATHN];
        vx_stat_t s;
        join(f, rp_src, rp_name[i]);
        if (vx_stat(f, &s) >= 0)
            rp_all += (long)s.size;
    }
    /* enough room? FLAC needs about 60 to 70 percent of the CD, OGG about 15 */
    long fr = vx_free(base[0] ? base : "/home"),
         need = rp_fmt == RF_WAV ? rp_all : rp_fmt == RF_OGG ? rp_all / 6 : rp_all / 10 * 7;
    if (fr >= 0 && fr < need + (2l << 20)) {
        static char m[120];
        char a[16], b[16];
        numtxt(a, fr >> 20);
        numtxt(b, need >> 20);
        const char *p[5] = {vx_english() ? "Not enough room: " : "Zu wenig Platz: ", a,
                            vx_english() ? " MB free, about " : " MB frei, etwa ", b,
                            vx_english() ? " MB needed. Z: other drive"
                                         : " MB noetig. Z: anderes Ziel"};
        int k = 0;
        for (int i = 0; i < 5; i++)
            for (const char *c = p[i]; *c && k < 118; c++)
                m[k++] = *c;
        m[k] = 0;
        rp_open_ = 0;
        rp_msg = m;
        rp_state = R_ERR;
        return;
    }
    vx_mkdir(base);
    if (vx_mkdir(rp_dir) < 0) {
        rp_fail("Ordner kann nicht angelegt werden", "Cannot create the folder");
        return;
    }
    rp_open_ = 0;
    for (rp_i = 0; rp_i < rp_n && !rp_pick[rp_i]; rp_i++)
        ;
    rp_state = R_RUN;
    rp_t0 = vx_ms();
}
static int rp_flush(void) {
    long r = rp_on ? vx_append(rp_out, rp_obuf, (size_t)rp_on) : 0;
    if (r < 0) {
        if (r == VX_FULL)
            rp_fail("Ziel ist voll. Z waehlt einen USB-Stick", "The drive is full. Z: USB stick");
        else
            rp_fail("Schreiben fehlgeschlagen", "Writing failed");
        return 0;
    }
    rp_on = 0;
    return 1;
}
static int mb_have; /* the names of the CD come from MusicBrainz (below, at the CD window) */
static char cd_tt[RIPN][70], cd_ta[RIPN][70];
/* the next track: its header and the tags */
static int rp_begin(void) {
    char f[PATHN], title[70] = "", art[70] = "", alb[70] = "";
    vx_stat_t s;
    join(f, rp_src, rp_name[rp_i]);
    long k = vx_stat(f, &s) >= 0 ? vx_read_at(f, rp_ibuf, 0, 4096) : -1;
    if (k < 44) {
        rp_fail("CD kann nicht gelesen werden", "Cannot read the CD");
        return 0;
    }
    rp_size = (long)s.size;
    rp_hlen = 0;
    for (long o = 12; o + 8 <= k;) { /* where the sound starts */
        long l = (long)xc_le32(rp_ibuf + o + 4);
        if (!memcmp(rp_ibuf + o, "data", 4)) {
            rp_hlen = o + 8;
            break;
        }
        if (l < 0)
            break;
        o += 8 + l + (l & 1);
    }
    if (!rp_hlen) {
        rp_fail("CD kann nicht gelesen werden", "Cannot read the CD");
        return 0;
    }
    wav_tags(rp_ibuf, k, title, art, alb);
    char nm[NAMEN + 8];
    xc_cpy(nm, rp_name[rp_i], NAMEN);
    int l = (int)strlen(nm);
    if (l > 4)
        nm[l - 4] = 0;
    if (!title[0] && mb_have && cd_tt[rp_i][0]) { /* the names from MusicBrainz */
        xc_cpy(title, cd_tt[rp_i], 70);
        xc_cpy(art, cd_ta[rp_i], 70);
        nm[0] = (char)('0' + (rp_i + 1) / 10 % 10);
        nm[1] = (char)('0' + (rp_i + 1) % 10);
        nm[2] = ' ';
        xc_cpy(nm + 3, title, NAMEN - 3);
    }
    char cl[NAMEN + 8];
    rp_clean(cl, nm, NAMEN);
    l = (int)strlen(cl);
    const char *ext = rp_fmt == RF_WAV ? ".wav" : rp_fmt == RF_OGG ? ".ogg" : ".flac";
    memcpy(cl + l, ext, strlen(ext) + 1);
    join(rp_out, rp_dir, cl);
    rp_on = 0;
    if (rp_fmt == RF_WAV) { /* WAV: the header of the CD, with its tags */
        memcpy(rp_obuf, rp_ibuf, (size_t)rp_hlen);
        rp_on = rp_hlen;
    } else {
        static char tg[5][90];
        const char *key[5] = {"TITLE=", "ARTIST=", "ALBUM=", "TRACKNUMBER=", "ALBUMARTIST="};
        const char *val[5] = {title, art[0] ? art : rp_artist, alb[0] ? alb : rp_album, "",
                              rp_artist};
        char nr[8];
        numtxt(nr, rp_i + 1);
        val[3] = nr;
        const char *tp[5];
        for (int i = 0; i < 5; i++) {
            int n = 0;
            for (const char *a = key[i]; *a; a++)
                tg[i][n++] = *a;
            for (const char *a = val[i]; *a && n < 88; a++)
                tg[i][n++] = *a;
            tg[i][n] = 0;
            tp[i] = tg[i];
        }
        if (rp_fmt == RF_OGG) {
            rp_on = xo_begin(&rp_ogg, (uint32_t)(vx_ms() * 2654435761u + (unsigned)rp_i), tp, 5,
                             rp_obuf);
            if (rp_on < 0) {
                rp_fail("OGG-Encoder startet nicht", "The OGG encoder does not start");
                return 0;
            }
        } else
            rp_on = xf_head(rp_obuf, (uint64_t)((rp_size - rp_hlen) / 4), tp, 5);
        rp_fno = 0;
    }
    if (vx_write(rp_out, rp_obuf, (size_t)rp_on) < 0) {
        rp_fail("Schreiben fehlgeschlagen", "Writing failed");
        return 0;
    }
    rp_on = 0;
    rp_open_ = 1;
    rp_pos = rp_hlen;
    return 1;
}
/* a piece of work, about 40 ms: reading the CD sets the pace */
static void rp_step(void) {
    long until = vx_ms() + 40;
    while (rp_state == R_RUN && vx_ms() < until) {
        if (!rp_open_ && !rp_begin())
            return;
        char f[PATHN];
        join(f, rp_src, rp_name[rp_i]);
        long want = rp_size - rp_pos, got = 0,
             most = rp_fmt == RF_OGG ? 1 << 16 : (long)sizeof rp_ibuf; /* OGG: more work */
        if (want > most)
            want = most;
        while (got < want) {
            long k =
                vx_read_at(f, rp_ibuf + got, (unsigned long)(rp_pos + got), (size_t)(want - got));
            if (k <= 0)
                break;
            got += k;
        }
        if (got < want) {
            rp_fail("Lesefehler: CD entnommen?", "Read error: CD taken out?");
            return;
        }
        int end = rp_pos + got >= rp_size;
        if (rp_fmt == RF_WAV) {
            memcpy(rp_obuf + rp_on, rp_ibuf, (size_t)got);
            rp_on += got;
        } else if (rp_fmt == RF_OGG) {
            rp_on += xo_feed(&rp_ogg, (const int16_t *)rp_ibuf, (int)(got / 4), rp_obuf + rp_on);
            if (end) {
                rp_on += xo_feed(&rp_ogg, 0, 0, rp_obuf + rp_on);
                xo_end(&rp_ogg);
            }
        } else
            for (long o = 0; o < got; o += XF_BLOCK * 4) {
                int nfr = (int)((got - o) / 4 < XF_BLOCK ? (got - o) / 4 : XF_BLOCK);
                if (nfr <= 0)
                    break;
                rp_on += xf_frame(rp_obuf + rp_on, (const int16_t *)(rp_ibuf + o), nfr, rp_fno++);
            }
        rp_pos += got;
        rp_done += got;
        if ((rp_on > (long)sizeof rp_obuf - (long)sizeof rp_ibuf - XF_FRAME * 16 || end) &&
            !rp_flush())
            return;
        if (end) {
            rp_open_ = 0;
            rp_k++;
            while (++rp_i < rp_n && !rp_pick[rp_i])
                ;
            if (rp_i >= rp_n) {
                rp_state = R_DONE;
                if (rp_eject)
                    cd_eject_now();
                return;
            }
        }
    }
}
/* ---------- the CD window (D or the CD button): play and rip an audio CD ---------- */
static char cd_dir[24], cd_tt[RIPN][70], cd_ta[RIPN][70], cd_sig[80], cd_drv[512], cd_toc[1200];
static int cd_has, cd_sel, cd_top, cd_mark[RIPN], cd_secs[RIPN];
static long cd_chk;
static const char *cd_msg;
/* ---------- names of CD tracks from MusicBrainz (musicbrainz.org, data under CC0) ----------
 * A CD without CD-Text has only "Track 01" and so on. Its table of contents (the kernel offers it
 * as cdtoc.txt: first and last track, end of the audio, the start of each track) gives the disc
 * ID of MusicBrainz; with it and the table itself as a second chance (similar CDs) XZN asks
 * musicbrainz.org and takes album, artist and the titles of the tracks. The answer is kept in
 * the program's folder, so the CD is known at once the next time, also offline. */
enum { MB_NONE, MB_WAIT, MB_FOUND, MB_NOTFOUND, MB_ERR };
static int mb_state, mb_shown, mb_have; /* mb_have: the names in cd_tt come from MusicBrainz */
static char mb_id[32], mb_toc[400], mb_err[80];
static int mb_first, mb_last, mb_ntoc;
static long mb_off[100];
/* the disc ID: SHA-1 of first and last track and 100 offsets in hex, in a Base64 for URLs */
static int mb_discid(const char *toc) {
    long v[103];
    int n = 0;
    for (const char *p = toc; *p && n < 103;) {
        while (*p == ' ')
            p++;
        if (*p < '0' || *p > '9')
            break;
        long x = 0;
        while (*p >= '0' && *p <= '9')
            x = x * 10 + (*p++ - '0');
        v[n++] = x;
    }
    if (n < 4 || v[0] < 1 || v[1] < v[0] || v[1] > 99 || n != 3 + (int)(v[1] - v[0] + 1))
        return 0;
    mb_first = (int)v[0];
    mb_last = (int)v[1];
    memset(mb_off, 0, sizeof mb_off);
    mb_off[0] = v[2];
    for (int i = 3; i < n; i++)
        mb_off[mb_first + i - 3] = v[i];
    static char h[2 + 2 + 800 + 1];
    const char *hx = "0123456789ABCDEF";
    int k = 0;
    h[k++] = hx[mb_first >> 4 & 15];
    h[k++] = hx[mb_first & 15];
    h[k++] = hx[mb_last >> 4 & 15];
    h[k++] = hx[mb_last & 15];
    for (int i = 0; i < 100; i++)
        for (int b = 28; b >= 0; b -= 4)
            h[k++] = hx[mb_off[i] >> b & 15];
    unsigned char d[21];
    vxh_sha1(h, (size_t)k, d);
    d[20] = 0;
    const char *al = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789._";
    k = 0;
    for (int i = 0; i < 21; i += 3) { /* 20 bytes: 27 characters and one "-" */
        unsigned x = (unsigned)d[i] << 16 | (unsigned)(i + 1 < 21 ? d[i + 1] : 0) << 8 |
                     (i + 2 < 21 ? d[i + 2] : 0);
        mb_id[k++] = al[x >> 18 & 63];
        mb_id[k++] = al[x >> 12 & 63];
        mb_id[k++] = i + 1 < 20 ? al[x >> 6 & 63] : '-';
        mb_id[k++] = i + 2 < 20 ? al[x & 63] : '-';
    }
    mb_id[28] = 0;
    /* the table for the second chance: numbers joined by "+" */
    k = 0;
    for (int i = 0; i < n && k < (int)sizeof mb_toc - 12; i++) {
        char t[16];
        numtxt(t, v[i]);
        if (i)
            mb_toc[k++] = '+';
        for (const char *a = t; *a; a++)
            mb_toc[k++] = *a;
    }
    mb_toc[k] = 0;
    mb_ntoc = n - 3;
    return 1;
}
/* A small JSON reader: the answer becomes a tree of nodes in one table */
enum { J_OBJ, J_ARR, J_STR, J_NUM, J_LIT };
typedef struct {
    int type, child, next, kl, vl;
    const char *k, *v;
} jnode;
#define JMAX 30000
static jnode *jn;
static int jcount;
static const char *jp;
static void jws(void) {
    while (*jp == ' ' || *jp == '\n' || *jp == '\r' || *jp == '\t')
        jp++;
}
static int jstr(const char **o, int *l) { /* at '"': the raw text up to the closing '"' */
    jp++;
    *o = jp;
    while (*jp && *jp != '"') {
        if (*jp == '\\' && jp[1])
            jp++;
        jp++;
    }
    if (*jp != '"')
        return 0;
    *l = (int)(jp - *o);
    jp++;
    return 1;
}
static int jval(int depth) {
    jws();
    if (jcount >= JMAX || depth > 40)
        return -1;
    int me = jcount++;
    jnode *n = &jn[me];
    n->child = n->next = -1;
    n->k = 0;
    n->kl = 0;
    if (*jp == '{' || *jp == '[') {
        int obj = *jp == '{';
        n->type = obj ? J_OBJ : J_ARR;
        jp++;
        int last = -1;
        for (;;) {
            jws();
            if (*jp == (obj ? '}' : ']')) {
                jp++;
                return me;
            }
            const char *k = 0;
            int kl = 0;
            if (obj) {
                if (*jp != '"' || !jstr(&k, &kl))
                    return -1;
                jws();
                if (*jp++ != ':')
                    return -1;
            }
            int c = jval(depth + 1);
            if (c < 0)
                return -1;
            jn[c].k = k;
            jn[c].kl = kl;
            if (last < 0)
                jn[me].child = c;
            else
                jn[last].next = c;
            last = c;
            jws();
            if (*jp == ',')
                jp++;
        }
    }
    if (*jp == '"') {
        n->type = J_STR;
        return jstr(&n->v, &n->vl) ? me : -1;
    }
    n->type = (*jp == '-' || (*jp >= '0' && *jp <= '9')) ? J_NUM : J_LIT;
    n->v = jp;
    while (*jp && *jp != ',' && *jp != '}' && *jp != ']' && *jp != ' ' && *jp != '\n')
        jp++;
    n->vl = (int)(jp - n->v);
    return n->vl ? me : -1;
}
static int jget(int o, const char *k) { /* the member k of object o, or -1 */
    if (o < 0)
        return -1;
    int l = (int)strlen(k);
    for (int c = jn[o].child; c >= 0; c = jn[c].next)
        if (jn[c].kl == l && !memcmp(jn[c].k, k, (size_t)l))
            return c;
    return -1;
}
static long jnum(int o) {
    long v = 0;
    if (o < 0)
        return -1;
    for (int i = 0; i < jn[o].vl && jn[o].v[i] >= '0' && jn[o].v[i] <= '9'; i++)
        v = v * 10 + (jn[o].v[i] - '0');
    return v;
}
static int jlen(int o) {
    int n = 0;
    for (int c = o >= 0 ? jn[o].child : -1; c >= 0; c = jn[c].next)
        n++;
    return n;
}
/* the text of a JSON string in the characters of the screen (code page 437) */
static char cp437(unsigned u) {
    static const unsigned short m[][2] = {
        {0xC7, 0x80}, {0xFC, 0x81}, {0xE9, 0x82}, {0xE2, 0x83}, {0xE4, 0x84}, {0xE0, 0x85},
        {0xE5, 0x86}, {0xE7, 0x87}, {0xEA, 0x88}, {0xEB, 0x89}, {0xE8, 0x8A}, {0xEF, 0x8B},
        {0xEE, 0x8C}, {0xEC, 0x8D}, {0xC4, 0x8E}, {0xC5, 0x8F}, {0xC9, 0x90}, {0xE6, 0x91},
        {0xC6, 0x92}, {0xF4, 0x93}, {0xF6, 0x94}, {0xF2, 0x95}, {0xFB, 0x96}, {0xF9, 0x97},
        {0xFF, 0x98}, {0xD6, 0x99}, {0xDC, 0x9A}, {0xA2, 0x9B}, {0xA3, 0x9C}, {0xA5, 0x9D},
        {0xE1, 0xA0}, {0xED, 0xA1}, {0xF3, 0xA2}, {0xFA, 0xA3}, {0xF1, 0xA4}, {0xD1, 0xA5},
        {0xAA, 0xA6}, {0xBA, 0xA7}, {0xBF, 0xA8}, {0xA1, 0xAD}, {0xAB, 0xAE}, {0xBB, 0xAF},
        {0xDF, 0xE1}, {0xB0, 0xF8}, {0xB7, 0xFA}};
    if (u >= 32 && u < 127)
        return (char)u;
    for (unsigned i = 0; i < sizeof m / sizeof m[0]; i++)
        if (m[i][0] == u)
            return (char)m[i][1];
    if (u == 0x2018 || u == 0x2019 || u == 0xB4 || u == 0x2032)
        return '\'';
    if (u == 0x201C || u == 0x201D || u == 0x201E)
        return '"';
    if (u == 0x2010 || u == 0x2011 || u == 0x2012 || u == 0x2013 || u == 0x2014)
        return '-';
    /* letters with marks the font does not have: the letter alone */
    static const char *lat = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTsaaaaaaaceeeeiiiidnooooo/ouuuuyty";
    if (u >= 0xC0 && u <= 0xFF)
        return lat[u - 0xC0];
    return '?';
}
static void jtext(int o, char *out, int max) {
    int k = 0;
    if (o >= 0 && jn[o].type == J_STR)
        for (int i = 0; i < jn[o].vl && k < max - 3;) {
            const unsigned char *p = (const unsigned char *)jn[o].v + i;
            unsigned u;
            if (p[0] == '\\') {
                i += 2;
                switch (p[1]) {
                    case 'n':
                    case 't':
                    case 'r':
                        u = ' ';
                        break;
                    case 'u': {
                        u = 0;
                        for (int q = 0; q < 4 && i < jn[o].vl; q++, i++) {
                            char c = jn[o].v[i];
                            u = u * 16 + (unsigned)(c <= '9' ? c - '0' : (c | 32) - 'a' + 10);
                        }
                        if (u >= 0xD800 && u < 0xE000) /* half of a pair: outside the font */
                            u = '?';
                        break;
                    }
                    default:
                        u = p[1];
                }
            } else if (p[0] < 0x80) {
                u = p[0];
                i++;
            } else { /* UTF-8 */
                int n = p[0] >= 0xF0 ? 4 : p[0] >= 0xE0 ? 3 : 2;
                u = p[0] & (0x3F >> (n - 1));
                for (int q = 1; q < n; q++)
                    u = u << 6 | (p[q] & 0x3F);
                i += n;
            }
            if (u == 0x2026) { /* the three dots */
                out[k++] = '.';
                out[k++] = '.';
                out[k++] = '.';
                continue;
            }
            if (u == '?' && k && out[k - 1] == '?')
                continue;
            out[k++] = cp437(u);
        }
    out[k] = 0;
}
/* "Artist feat. Other": the names and the joining words of an artist-credit */
static void jcredit(int o, char *out, int max) {
    int k = 0;
    out[0] = 0;
    for (int c = o >= 0 ? jn[o].child : -1; c >= 0 && k < max - 1; c = jn[c].next) {
        char t[80];
        jtext(jget(c, "name"), t, 80);
        for (const char *a = t; *a && k < max - 1; a++)
            out[k++] = *a;
        jtext(jget(c, "joinphrase"), t, 80);
        for (const char *a = t; *a && k < max - 1; a++)
            out[k++] = *a;
    }
    out[k] = 0;
}
/* the medium of a release that is this CD: the one with our disc ID, else one with as many
 * tracks */
static int mb_medium(int rel, int exact) {
    int media = jget(rel, "media");
    for (int m = media >= 0 ? jn[media].child : -1; m >= 0; m = jn[m].next) {
        int discs = jget(m, "discs"), tr = jget(m, "tracks");
        if (exact) {
            for (int d = discs >= 0 ? jn[discs].child : -1; d >= 0; d = jn[d].next) {
                int id = jget(d, "id");
                if (id >= 0 && jn[id].vl == 28 && !memcmp(jn[id].v, mb_id, 28))
                    return m;
            }
        } else if (jlen(tr) == mb_ntoc)
            return m;
    }
    return -1;
}
static void mb_save(void) { /* album, artist, then per track title and artist */
    static char b[RIPN * 150 + 300];
    int k = 0;
    const char *l[2] = {rp_album, rp_artist};
    for (int i = 0; i < 2; i++) {
        for (const char *a = l[i]; *a; a++)
            b[k++] = *a;
        b[k++] = '\n';
    }
    for (int i = 0; i < rp_n; i++) {
        for (const char *a = cd_tt[i]; *a; a++)
            b[k++] = *a;
        b[k++] = '\t';
        for (const char *a = cd_ta[i]; *a; a++)
            b[k++] = *a;
        b[k++] = '\n';
    }
    char f[48] = "mb-";
    xc_cpy(f + 3, mb_id, 40);
    vx_write(f, b, (size_t)k);
}
static int mb_load(void) {
    static char b[RIPN * 150 + 300];
    char f[48] = "mb-";
    xc_cpy(f + 3, mb_id, 40);
    long n = vx_read(f, b, sizeof b - 1);
    if (n <= 0)
        return 0;
    b[n] = 0;
    char *p = b;
    for (int line = 0; *p; line++) {
        char *e = p;
        while (*e && *e != '\n')
            e++;
        char c = *e;
        *e = 0;
        if (line == 0)
            xc_cpy(rp_album, p, 70);
        else if (line == 1)
            xc_cpy(rp_artist, p, 70);
        else if (line - 2 < rp_n) {
            char *t = p;
            while (*t && *t != '\t')
                t++;
            if (*t)
                *t++ = 0;
            else
                t = p + strlen(p);
            xc_cpy(cd_tt[line - 2], p, 70);
            xc_cpy(cd_ta[line - 2], t, 70);
        }
        if (!c)
            break;
        p = e + 1;
    }
    mb_have = 1;
    return 1;
}
static void mb_lookup(void) {
    static char ans[1 << 20];
    vxh_res r;
    char path[600];
    int k = 0;
    const char *parts[] = {"/ws/2/discid/", mb_id, "?toc=", mb_toc,
                           "&cdstubs=no&inc=recordings+artist-credits&fmt=json"};
    for (unsigned i = 0; i < 5; i++)
        for (const char *a = parts[i]; *a && k < (int)sizeof path - 1; a++)
            path[k++] = *a;
    path[k] = 0;
    long n = vxh_get("musicbrainz.org", path,
                     "User-Agent: XZN-Violyx/1.4 ( https://merecete.org/violyx/ )\r\n"
                     "Accept: application/json\r\n",
                     ans, sizeof ans, &r);
    if (n < 0 || (r.status != 200 && r.status != 404)) {
        mb_state = MB_ERR;
        if (n < 0)
            xc_cpy(mb_err, r.err, 80);
        else {
            xc_cpy(mb_err, "MusicBrainz: HTTP ", 80);
            numtxt(mb_err + 18, r.status);
        }
        return;
    }
    if (!jn)
        jn = vx_alloc(sizeof(jnode) * JMAX);
    jcount = 0;
    jp = ans;
    int root = r.status == 200 && jn ? jval(0) : -1, rel = -1, med = -1;
    int rels = jget(root, "releases");
    for (int pass = 1; pass >= 0 && med < 0; pass--) /* first the disc ID, then similar CDs */
        for (int c = rels >= 0 ? jn[rels].child : -1; c >= 0 && med < 0; c = jn[c].next)
            if ((med = mb_medium(c, pass)) >= 0)
                rel = c;
    int tr = jget(med, "tracks");
    if (rel < 0 || jlen(tr) != rp_n) {
        mb_state = MB_NOTFOUND;
        return;
    }
    jtext(jget(rel, "title"), rp_album, 70);
    jcredit(jget(rel, "artist-credit"), rp_artist, 70);
    int i = 0;
    for (int t = jn[tr].child; t >= 0 && i < rp_n; t = jn[t].next, i++) {
        jtext(jget(t, "title"), cd_tt[i], 70);
        if (!cd_tt[i][0]) /* the title of the recording */
            jtext(jget(jget(t, "recording"), "title"), cd_tt[i], 70);
        jcredit(jget(t, "artist-credit"), cd_ta[i], 70);
    }
    mb_have = 1;
    mb_state = MB_FOUND;
    mb_save();
}
static long cd_sig_read(char *o) { /* the table of contents: changes with the disc */
    char f[PATHN];
    join(f, cd_dir, "cdtoc.txt");
    long n = vx_read(f, o, 79);
    o[n > 0 ? n : 0] = 0;
    return n;
}
/* looks for an audio CD in all drives: the first one with "cdtoc.txt" */
static void cd_scan(void) {
    if (rp_state == R_RUN)
        return;
    cd_has = 0;
    cd_dir[0] = 0;
    cd_sel = cd_top = 0;
    cd_msg = 0;
    memset(cd_mark, 0, sizeof cd_mark);
    static char b[512], c[4096];
    long n = vx_list("/drives", b, sizeof b);
    for (char *p = b; n > 0 && p < b + n && !cd_dir[0];) {
        int l = (int)strlen(p);
        if (!memcmp(p, "cd", 2) && l < 8) {
            char d[24], nm[8];
            xc_cpy(nm, p, 8);
            if (nm[l - 1] == '/')
                nm[l - 1] = 0;
            join(d, "/drives", nm);
            long m = vx_list(d, c, sizeof c);
            for (char *q = c; m > 0 && q < c + m; q += strlen(q) + 1)
                if (!strcmp(q, "cdtoc.txt"))
                    xc_cpy(cd_dir, d, 24);
        }
        p += l + 1;
    }
    if (!cd_dir[0])
        return;
    rp_open(cd_dir);
    for (int i = 0; i < rp_n; i++) {
        char f[PATHN];
        vx_stat_t s;
        join(f, cd_dir, rp_name[i]);
        cd_secs[i] = vx_stat(f, &s) >= 0 ? (int)(s.size / 176400) : 0;
        cd_tt[i][0] = cd_ta[i][0] = 0;
        long k = vx_read_at(f, rp_ibuf, 0, 1024);
        if (k > 0)
            wav_tags(rp_ibuf, k, cd_tt[i], cd_ta[i], 0);
        if (!cd_tt[i][0]) { /* no CD-Text: the file name without .wav */
            xc_cpy(cd_tt[i], rp_name[i], 70);
            int l = (int)strlen(cd_tt[i]);
            if (l > 4)
                cd_tt[i][l - 4] = 0;
        }
    }
    cd_sig_read(cd_sig);
    char f[PATHN]; /* the whole table of contents (the signature above is only its start) */
    join(f, cd_dir, "cdtoc.txt");
    long tn = vx_read(f, cd_toc, sizeof cd_toc - 1);
    cd_toc[tn > 0 ? tn : 0] = 0;
    cd_has = rp_n > 0;
    /* without CD-Text: the names from MusicBrainz, kept from before or looked up now */
    mb_state = MB_NONE;
    mb_have = 0;
    if (cd_has && !rp_album[0] && mb_discid(cd_toc) && mb_ntoc == rp_n && !mb_load()) {
        mb_state = MB_WAIT;
        mb_shown = 0;
    }
}
static void cd_set(int i) {
    track *t = &list[MAXT];
    join(t->path, cd_dir, rp_name[i]);
    xc_cpy(t->name, mb_have && cd_tt[i][0] ? cd_tt[i] : rp_name[i], NAMEN);
    t->secs = cd_secs[i];
    cd_play = i;
}
static void cd_playtrack(int i) {
    if (!cd_has || i < 0 || i >= rp_n)
        return;
    cd_set(i);
    cdmode = 1;
    play(MAXT, 0, 0);
}
/* the next CD track for N, P and the end of a track; MAXT or -1 */
static int cd_next(int dir) {
    if (!cd_has || !rp_n)
        return -1;
    int n = st.shuf ? (int)vx_random(rp_n) : cd_play + dir;
    if (n >= rp_n) {
        if (!st.rep)
            return -1;
        n = 0;
    }
    if (n < 0)
        n = 0;
    cd_set(n);
    return MAXT;
}
static void cd_eject_now(void) {
    if (!cd_dir[0])
        return;
    if (cdmode) {
        stop_();
        cdmode = 0;
        cd_play = -1;
        shown = cur = -1;
        title[0] = 0;
    }
    vx_eject_cd(cd_dir + 8);
    cd_has = 0;
    cd_msg = vx_english() ? "Tray opened" : "Laufwerk geoeffnet";
}
/* every three seconds while the window is open: a new disc, or the disc gone */
static void cd_tick(void) {
    if (overlay == O_CD && mb_state == MB_WAIT && rp_state != R_RUN) {
        if (!mb_shown++) /* first the message on the screen, then the wait */
            return;
        if (radio >= 0) { /* XZN has one connection, and the radio uses it */
            mb_state = MB_ERR;
            xc_cpy(mb_err, vx_english() ? "The radio is playing" : "Das Radio spielt", 80);
            return;
        }
        mb_lookup();
        cd_chk = vx_ms();
        return;
    }
    if (overlay != O_CD || rp_state == R_RUN || vx_ms() - cd_chk < 3000)
        return;
    cd_chk = vx_ms();
    if (cd_has) {
        char t[80];
        if (cd_sig_read(t) <= 0 || strcmp(t, cd_sig))
            cd_scan();
        return;
    }
    static char b[512];
    long n = vx_list("/drives", b, sizeof b);
    if (n < 0)
        n = 0;
    b[n < (long)sizeof b ? n : (long)sizeof b - 1] = 0;
    for (long i = 0; i < n; i++)
        if (!b[i])
            b[i] = ' ';
    if (strcmp(b, cd_drv)) { /* drives came or went: look once, so a "no" is not asked again */
        xc_cpy(cd_drv, b, sizeof cd_drv);
        cd_scan();
    }
}
/* ---------- the radio window ---------- */
static void radio_open(void) {
    rs_load();
    set_overlay(O_RADIO);
    if (radio >= 0)
        rs_sel = radio;
}
static int rs_edit(int i) { /* asks name and address; i = -1 adds. 1 = changed */
    station t;
    int en = vx_english();
    if (i >= 0)
        t = rs[i];
    else
        t.name[0] = 0, xc_cpy(t.url, "http://", RURL);
    if (!vx_input(en ? "Radio station" : "Radiosender", en ? "Name of the station:" : "Name des Senders:",
                  t.name, RNAM))
        return 0;
    if (!vx_input(en ? "Radio station" : "Radiosender",
                  en ? "Address of the stream (http:// or https://, MP3 or Ogg Vorbis):"
                     : "Adresse des Streams (http:// oder https://, MP3 oder Ogg Vorbis):",
                  t.url, RURL))
        return 0;
    if (!t.url[0] || !strcmp(t.url, "http://"))
        return 0;
    if (!t.name[0])
        xc_cpy(t.name, t.url, RNAM);
    if (i < 0) {
        if (nrs >= RSN)
            return 0;
        i = nrs++;
    }
    rs[i] = t;
    rs_sel = i;
    rs_save();
    return 1;
}
static void radio_key(int k, int sh) {
    if (k == VK_ESC || k == 'o' || k == 'O') {
        set_overlay(O_NONE);
        return;
    }
    int page = H - 8 > 1 ? H - 8 : 1;
    switch (k) {
        case VK_UP:
            if (sh && rs_sel > 0) { /* Shift: move the station */
                station t = rs[rs_sel];
                rs[rs_sel] = rs[rs_sel - 1];
                rs[rs_sel - 1] = t;
                if (radio == rs_sel)
                    radio--;
                else if (radio == rs_sel - 1)
                    radio++;
                rs_sel--;
                rs_save();
            } else if (rs_sel > 0)
                rs_sel--;
            return;
        case VK_DOWN:
            if (sh && rs_sel < nrs - 1) {
                station t = rs[rs_sel];
                rs[rs_sel] = rs[rs_sel + 1];
                rs[rs_sel + 1] = t;
                if (radio == rs_sel)
                    radio++;
                else if (radio == rs_sel + 1)
                    radio--;
                rs_sel++;
                rs_save();
            } else if (rs_sel < nrs - 1)
                rs_sel++;
            return;
        case VK_PGUP:
            rs_sel = rs_sel > page ? rs_sel - page : 0;
            return;
        case VK_PGDN:
            rs_sel = rs_sel + page < nrs ? rs_sel + page : nrs - 1;
            return;
        case VK_HOME:
            rs_sel = 0;
            return;
        case VK_END:
            rs_sel = nrs ? nrs - 1 : 0;
            return;
        case VK_ENTER:
        case 'p':
        case 'P':
            if (nrs)
                radio_start(rs_sel);
            return;
        case 's':
        case 'S':
            if (radio >= 0)
                stop_();
            return;
        case 'a':
        case 'A':
            rs_edit(-1);
            return;
        case 'e':
        case 'E':
            if (nrs)
                rs_edit(rs_sel);
            return;
        case VK_DEL:
        case 'r':
        case 'R':
            if (!nrs)
                return;
            {
                char q[RNAM + 40];
                int n = 0;
                for (const char *a = vx_english() ? "Remove \"" : "\""; *a; a++)
                    q[n++] = *a;
                for (const char *a = rs[rs_sel].name; *a; a++)
                    q[n++] = *a;
                for (const char *a = vx_english() ? "\"?" : "\" entfernen?"; *a; a++)
                    q[n++] = *a;
                q[n] = 0;
                if (!vx_ask(vx_english() ? "Radio station" : "Radiosender", q))
                    return;
            }
            if (radio == rs_sel)
                stop_();
            else if (radio > rs_sel)
                radio--;
            memmove(&rs[rs_sel], &rs[rs_sel + 1], sizeof(station) * (size_t)(nrs - rs_sel - 1));
            nrs--;
            if (rs_sel >= nrs && rs_sel)
                rs_sel--;
            rs_save();
            return;
    }
}
static void draw_radio(void) {
    int en = vx_english(), rows = H - 6;
    fillr(1, 0, W - 2, H, S->raised);
    tx(3, 0, en ? "XZN-RADIO  Internet radio" : "XZN-RADIO  Internet-Radio", S->lcd, S->raised, 30);
    /* what plays */
    fillr(2, 1, W - 4, 1, S->panel);
    char b[200];
    int k = 0;
    if (radio >= 0) {
        const char *a = r_state == RS_PLAY ? (paused ? "|| " : "\x10 ") : "";
        for (; *a; a++)
            b[k++] = *a;
        for (a = rs[radio].name; *a && k < 80; a++)
            b[k++] = *a;
        if (r_state == RS_PLAY && r_now[0]) {
            for (a = ": "; *a; a++)
                b[k++] = *a;
            for (a = r_now; *a && k < 190; a++)
                b[k++] = *a;
        } else if (r_state != RS_PLAY && r_msg[0]) {
            for (a = "  -  "; *a; a++)
                b[k++] = *a;
            for (a = r_msg; *a && k < 190; a++)
                b[k++] = *a;
            if (r_state == RS_BUF && fmt == F_RADIO) { /* how far the buffer is */
                long need = (r_kbps > 0 && r_kbps < 400 ? r_kbps : 128) * 1000 / 8 * 3,
                     p = (rb_len - rb_pos) * 100 / need;
                b[k++] = ' ';
                numtxt(b + k, p > 99 ? 99 : p);
                k = (int)strlen(b);
                b[k++] = '%';
            }
        }
    } else {
        const char *a = en ? "Enter on a station plays it" : "Enter auf einem Sender spielt ihn";
        for (; *a; a++)
            b[k++] = *a;
    }
    b[k] = 0;
    tx(3, 1, b, radio >= 0 && r_state == RS_ERR ? S->top : S->hi, S->panel, W - 6);
    /* the stations */
    if (rs_sel < rs_top)
        rs_top = rs_sel;
    if (rs_sel >= rs_top + rows)
        rs_top = rs_sel - rows + 1;
    fillr(2, 2, W - 4, rows, S->bg);
    if (!nrs)
        tx(4, 3, en ? "No stations. A adds one." : "Keine Sender. A fuegt einen hinzu.", S->dim, S->bg, W - 8);
    int uw = W >= 90 ? W / 2 - 6 : 0; /* the address on wide windows */
    for (int r = 0; r < rows && rs_top + r < nrs; r++) {
        int i = rs_top + r, y = 2 + r, me = i == rs_sel, now = i == radio;
        int bg = me ? S->bar2 : S->bg, fg = me ? 16 : now ? S->lcd : S->text;
        fillr(2, y, W - 4, 1, bg);
        vx_paint(3, y, now ? (char)0x10 : ' ', me ? 16 : S->lcd, bg);
        tx(5, y, rs[i].name, fg, bg, W - 8 - uw);
        if (uw)
            tx(W - 3 - uw, y, rs[i].url, me ? 16 : S->dim, bg, uw);
    }
    /* the buttons, as in XZN on other systems */
    int y = 2 + rows;
    fillr(2, y, W - 4, 2, S->raised);
    int x = 3;
    x += button(x, y + 1, en ? "PLAY" : "SPIELEN", radio >= 0 && r_state == RS_PLAY);
    x += button(x, y + 1, "STOP", 0);
    int r = W - 3 - (en ? 25 : 34);
    r += button(r, y + 1, en ? "ADD" : "HINZU", 0);
    r += button(r, y + 1, en ? "EDIT" : "AENDERN", 0);
    button(r, y + 1, en ? "REMOVE" : "ENTFERNEN", 0);
    tx(3, H - 1,
       en ? "Enter play  S stop  A add  E edit  Del remove  Shift+Up/Down move"
          : "Enter spielen  S Stopp  A hinzu  E aendern  Entf weg  Umsch+Hoch/Runter",
       S->dim, S->raised, W - 6);
}
static void cd_open(void) {
    set_overlay(O_CD);
    if (rp_state != R_RUN)
        cd_scan();
    static char b[512];
    long n = vx_list("/drives", b, sizeof b);
    for (long i = 0; i < n; i++)
        if (!b[i])
            b[i] = ' ';
    b[n > 0 ? (n < (long)sizeof b ? n : (long)sizeof b - 1) : 0] = 0;
    xc_cpy(cd_drv, b, sizeof cd_drv);
    cd_chk = vx_ms();
    if (cd_play >= 0 && cdmode)
        cd_sel = cd_play;
}
static void cd_key(int k) {
    int run = rp_state == R_RUN;
    if (k == VK_ESC || k == 'd' || k == 'D') {
        set_overlay(O_NONE);
        return;
    }
    if (k >= 'A' && k <= 'Z')
        k += 32;
    switch (k) {
        case VK_UP:
            if (cd_sel > 0)
                cd_sel--;
            return;
        case VK_DOWN:
            if (cd_sel < rp_n - 1)
                cd_sel++;
            return;
        case VK_PGUP:
            cd_sel = cd_sel > 8 ? cd_sel - 8 : 0;
            return;
        case VK_PGDN:
            cd_sel = cd_sel + 8 < rp_n ? cd_sel + 8 : rp_n - 1;
            return;
        case VK_HOME:
            cd_sel = 0;
            return;
        case VK_END:
            cd_sel = rp_n - 1;
            return;
        case VK_ENTER:
            if (cd_has && !run)
                cd_playtrack(cd_sel);
            return;
        case ' ':
            if (cd_has && !run) {
                cd_mark[cd_sel] = !cd_mark[cd_sel];
                if (cd_sel < rp_n - 1)
                    cd_sel++;
            }
            return;
        case 'r': { /* rip: the marked tracks, or all of them */
            if (!cd_has || run)
                return;
            int any = 0;
            for (int i = 0; i < rp_n; i++)
                any |= cd_mark[i];
            for (int i = 0; i < rp_n; i++)
                rp_pick[i] = any ? cd_mark[i] : 1;
            if (cdmode && playing) /* the drive cannot do both at full speed */
                stop_();
            rp_start();
            return;
        }
        case 'x':
            if (run)
                rp_fail("Abgebrochen", "Cancelled");
            return;
        case 'f':
            if (!run)
                rp_fmt = rp_fmt == RF_FLAC ? RF_OGG : rp_fmt == RF_OGG ? RF_WAV : RF_FLAC;
            return;
        case 'z':
            if (!run && rp_ntg)
                rp_tgt = (rp_tgt + 1) % rp_ntg;
            return;
        case 'a':
            rp_eject = !rp_eject;
            return;
        case 'e':
            if (!run)
                cd_eject_now();
            return;
        case 's':
            if (cdmode)
                stop_();
            return;
        case 'n': /* the names from MusicBrainz, (again) now */
            if (cd_has && !run && mb_discid(cd_toc) && mb_ntoc == rp_n) {
                mb_state = MB_WAIT;
                mb_shown = 0;
            }
            return;
        case 'l':
            if (!run) {
                cd_scan();
                if (!cd_has)
                    cd_msg = vx_english() ? "No audio CD found" : "Keine Audio-CD gefunden";
            }
            return;
        case 'o': /* the rip into the playlist */
            if (rp_state == R_DONE && rp_dir[0]) {
                int was = nt;
                add_folder(rp_dir, 0);
                if (nt != was)
                    save_list();
                cd_msg = vx_english() ? "Added to the playlist" : "Zur Playlist hinzugefuegt";
            }
            return;
    }
}
static void draw_cd(void) {
    int en = vx_english(), rows = H - 8;
    char b[160];
    fillr(1, 0, W - 2, H, S->raised);
    tx(3, 0, "XZN-CD", S->lcd, S->raised, 12);
    if (cd_dir[0])
        tx(W - 8, 0, cd_dir + 8, S->dim, S->raised, 5);
    fillr(2, 1, W - 4, 1, S->panel);
    if (cd_has) {
        int k = 0;
        const char *al = rp_album[0] ? rp_album : en ? "Audio CD" : "Audio-CD";
        if (rp_artist[0]) {
            for (const char *a = rp_artist; *a && k < 60; a++)
                b[k++] = *a;
            for (const char *a = " - "; *a; a++)
                b[k++] = *a;
        }
        for (const char *a = al; *a && k < 120; a++)
            b[k++] = *a;
        if (!rp_album[0] || mb_have)
            for (const char *a = mb_have ? "  (MusicBrainz)" : en ? "  (no CD-Text)" : "  (kein CD-Text)";
                 *a; a++)
                b[k++] = *a;
        b[k] = 0;
        tx(3, 1, b, S->hi, S->panel, W - 6);
    } else
        tx(3, 1, en ? "No audio CD" : "Keine Audio-CD", S->dim, S->panel, W - 6);
    /* the tracks */
    if (cd_sel < cd_top)
        cd_top = cd_sel;
    if (cd_sel >= cd_top + rows)
        cd_top = cd_sel - rows + 1;
    fillr(2, 2, W - 4, rows, S->bg);
    if (!cd_has) {
        tx(4, 3,
           en ? "Put an audio CD into the drive. XZN finds it by itself."
              : "Lege eine Audio-CD ins Laufwerk. XZN findet sie von selbst.",
           S->dim, S->bg, W - 8);
        tx(4, 4, en ? "L looks again now." : "L sucht sofort noch einmal.", S->dim, S->bg, W - 8);
    }
    for (int r = 0; cd_has && r < rows && cd_top + r < rp_n; r++) {
        int i = cd_top + r, y = 2 + r, me = i == cd_sel, now = cdmode && i == cd_play;
        int bg = me ? S->bar2 : S->bg, fg = me ? 16 : now ? S->lcd : S->text;
        fillr(2, y, W - 4, 1, bg);
        vx_paint(3, y, now ? (char)0x10 : cd_mark[i] ? (char)0xFB : ' ', me ? 16 : S->lcd, bg);
        char t[12];
        numtxt(t, i + 1);
        if (i < 9) {
            t[1] = t[0];
            t[0] = '0';
            t[2] = 0;
        }
        tx(5, y, t, me ? 16 : S->dim, bg, 2);
        mmss(t, cd_secs[i]);
        tx(9, y, t, me ? 16 : S->dim, bg, 6);
        int k = 0;
        for (const char *a = cd_tt[i]; *a && k < 90; a++)
            b[k++] = *a;
        if (cd_ta[i][0] && strcmp(cd_ta[i], rp_artist)) {
            for (const char *a = "  \xfa  "; *a; a++)
                b[k++] = *a;
            for (const char *a = cd_ta[i]; *a && k < 150; a++)
                b[k++] = *a;
        }
        b[k] = 0;
        tx(16, y, b, fg, bg, W - 19);
    }
    /* settings */
    int y = 2 + rows;
    fillr(2, y, W - 4, 4, S->raised);
    tx(3, y, "Format", S->dim, S->raised, 6);
    tx(10, y, rp_fmt == RF_WAV ? "WAV " : rp_fmt == RF_OGG ? "OGG " : "FLAC", S->hi, S->raised, 4);

    char f[PATHN];
    if (rp_state == R_RUN || rp_state == R_DONE)
        xc_cpy(f, rp_dir, PATHN);
    else if (cd_has)
        rp_folder(f);
    else
        f[0] = 0;
    int ax = W - 22;
    if (f[0]) {
        tx(16, y, en ? "Save to" : "Ziel", S->dim, S->raised, 7);
        tx(en ? 24 : 21, y, f, S->text, S->raised, W - (en ? 27 : 24));
    }
    y++;
    if (rp_state != R_ERR) { /* an error message gets the whole line */
        tx(ax, y + 1, rp_eject ? "[x]" : "[ ]", S->hi, S->raised, 3);
        tx(ax + 4, y + 1, en ? "A eject at end" : "A Auswurf am Ende", S->dim, S->raised, 17);
    }
    /* progress and state */
    int marked = 0;
    for (int i = 0; i < rp_n; i++)
        marked += cd_mark[i];
    if (rp_state == R_RUN || rp_state == R_DONE) {
        int pct = rp_state == R_DONE ? 100 : rp_all ? (int)((long long)rp_done * 100 / rp_all) : 0;
        int w = W - 6, fw = w * pct / 100;
        fillr(3, y, fw, 1, S->lcd);
        fillr(3 + fw, y, w - fw, 1, S->panel);
        int k = 0;
        const char *a =
            rp_state == R_DONE ? (en ? "Done: " : "Fertig: ") : (en ? "Ripping " : "Rippe ");
        for (; *a; a++)
            b[k++] = *a;
        numtxt(b + k, rp_state == R_DONE ? rp_cnt : rp_k + 1);
        k = (int)strlen(b);
        for (a = en ? " of " : " von "; *a; a++)
            b[k++] = *a;
        numtxt(b + k, rp_cnt);
        k = (int)strlen(b);
        b[k++] = ' ';
        b[k++] = ' ';
        numtxt(b + k, pct);
        k = (int)strlen(b);
        b[k++] = '%';
        long sec = (vx_ms() - rp_t0) / 1000;
        if (rp_state == R_RUN && sec > 2 && rp_done) { /* speed against playing the CD */
            for (a = "   "; *a; a++)
                b[k++] = *a;
            numtxt(b + k, (long)((long long)rp_done / 176400 / sec));
            k = (int)strlen(b);
            b[k++] = 'x';
        }
        if (rp_state == R_RUN && rp_i < rp_n) {
            for (a = "   "; *a; a++)
                b[k++] = *a;
            for (a = cd_tt[rp_i]; *a && k < 150; a++)
                b[k++] = *a;
        }
        b[k] = 0;
        tx(3, y + 1, b, S->lcd, S->raised, ax - 4);
    } else {
        fillr(3, y, W - 6, 1, S->panel);
        const char *m = cd_msg;
        if (!m && mb_state == MB_WAIT)
            m = en ? "Looking up the names at musicbrainz.org ..." : "Suche die Namen bei musicbrainz.org ...";
        else if (!m && mb_state == MB_NOTFOUND)
            m = en ? "MusicBrainz does not know this CD (N tries again)"
                   : "MusicBrainz kennt diese CD nicht (N sucht noch einmal)";
        else if (!m && mb_state == MB_ERR) {
            int k = 0;
            for (const char *a = mb_err; *a && k < 70; a++)
                b[k++] = *a;
            for (const char *a = en ? " (N tries again)" : " (N nochmal)"; *a; a++)
                b[k++] = *a;
            b[k] = 0;
            m = b;
        }
        if (rp_state == R_ERR)
            m = rp_msg;
        else if (!m && cdmode && playing) {
            int k = 0;
            for (const char *a = en ? "Playing the CD in XZN (" : "Spielt die CD in XZN ("; *a; a++)
                b[k++] = *a;
            numtxt(b + k, rp_n);
            k = (int)strlen(b);
            for (const char *a = en ? " tracks)" : " Titel)"; *a; a++)
                b[k++] = *a;
            b[k] = 0;
            m = b;
        } else if (!m && cd_has) {
            int k = 0;
            numtxt(b, marked ? marked : rp_n);
            k = (int)strlen(b);
            for (const char *a = marked ? (en ? " marked for ripping" : " zum Rippen markiert")
                                        : (en ? " tracks" : " Titel");
                 *a; a++)
                b[k++] = *a;
            b[k] = 0;
            m = b;
        }
        tx(3, y + 1, m ? m : "", rp_state == R_ERR ? S->hi : S->dim, S->raised,
           rp_state == R_ERR ? W - 6 : ax - 4);
    }
    const char *h =
        rp_state == R_RUN ? (en ? "X cancel  A eject when done  Esc close (ripping goes on)"
                                : "X abbrechen  A Auswurf am Ende  Esc schliessen (rippt weiter)")
        : rp_state == R_DONE
            ? (en ? "Enter play  R rip  O rip to playlist  E eject  L look again  Esc close"
                  : "Enter spielen  R rippen  O Rip in Playlist  E Auswerfen  L neu  Esc zu")
            : (en ? "Enter play  Space mark  R rip  F format  Z save to  E eject  Esc close"
                  : "Enter spielen  Leer markieren  R rippen  F Format  Z Ziel  E Auswurf  Esc");
    tx(3, H - 1, h, S->dim, S->raised, W - 6);
}
static void pk_key(int k) {
    int vis = H - 6;
    if (k == VK_UP && pk_sel)
        pk_sel--;
    if (k == VK_DOWN && pk_sel < pk_n - 1)
        pk_sel++;
    if (k == VK_PGUP) {
        pk_sel -= vis;
        if (pk_sel < 0)
            pk_sel = 0;
    }
    if (k == VK_PGDN) {
        pk_sel += vis;
        if (pk_sel >= pk_n)
            pk_sel = pk_n - 1;
        if (pk_sel < 0)
            pk_sel = 0;
    }
    if (pk_sel < pk_top)
        pk_top = pk_sel;
    if (pk_sel >= pk_top + vis)
        pk_top = pk_sel - vis + 1;
    if (k == VK_BS) {
        int l = (int)strlen(pk_path);
        while (l && pk_path[l - 1] != '/')
            l--;
        if (l)
            l--;
        pk_path[l] = 0;
        pk_load();
    }
    if ((k == 'f' || k == 'F') && pk_path[0]) { /* the whole folder shown right now */
        int was = nt;
        add_folder(pk_path, 0);
        if (nt != was) {
            save_list();
            if (!playing && !fmt)
                play(was, 0, 0);
        }
        return;
    }
    if (k == VK_ENTER && pk_n) {
        char f[PATHN], *it = pk_it[pk_sel];
        int l = (int)strlen(it);
        join(f, pk_path[0] ? pk_path : "/", it);
        if (it[l - 1] == '/') {
            memcpy(pk_path, f, PATHN);
            pk_load();
            return;
        }
        int was = nt;
        char nm[NAMEN];
        base_name(f, nm, NAMEN);
        add_track(f, nm);
        if (nt != was) {
            save_list();
            if (!playing && !fmt)
                play(was, 0, 0);
        }
    }
}
static void draw_picker(void) {
    int bw = W - 8, x = 4, y = 1, bh = H - 2;
    fillr(x, y, bw, bh, S->raised);
    tx(x + 2, y, vx_english() ? "ADD FILES" : "DATEIEN HINZUFUEGEN", S->hi, S->raised, bw);
    tx(x + 2, y + 1, pk_path[0] ? pk_path : "/", S->lcd, S->raised, bw - 4);
    fillr(x + 1, y + 2, bw - 2, bh - 4, S->bg);
    int vis = H - 6;
    if (!pk_n)
        tx(x + 3, y + 3, vx_english() ? "No music files here" : "Hier liegt keine Musik", S->dim,
           S->bg, bw - 6);
    for (int i = 0; i < vis && pk_top + i < pk_n; i++) {
        int s = pk_top + i == pk_sel;
        char *it = pk_it[pk_top + i];
        int d = it[strlen(it) - 1] == '/';
        if (s)
            fillr(x + 1, y + 2 + i, bw - 2, 1, S->raised);
        tx(x + 3, y + 2 + i, it, d ? S->lcd : S->text, s ? S->raised : S->bg, bw - 6);
    }
    tx(x + 2, y + bh - 1,
       vx_english() ? "Enter open/add  F add folder  Backspace up  Esc done"
                    : "Enter oeffnen/hinzu  F ganzer Ordner  Ruecktaste hoch  Esc fertig",
       S->dim, S->raised, bw - 4);
}
/* ---------- overlays ---------- */
static int eq_sel;
static void eq_preset(int p) {
    st.preset = p;
    for (int i = 0; i < 10; i++)
        st.eq[i] = presets[p].g[i];
    st.pre = 0;
    eq_update();
}
static void eq_key(int k) {
    if (k == VK_LEFT && eq_sel)
        eq_sel--;
    if (k == VK_RIGHT && eq_sel < 10)
        eq_sel++;
    float *v = eq_sel == 0 ? &st.pre : &st.eq[eq_sel - 1];
    if (k == VK_UP && *v < 12) {
        *v += 1;
        eq_update();
    }
    if (k == VK_DOWN && *v > -12) {
        *v -= 1;
        eq_update();
    }
    if (k == 'o' || k == 'O') {
        st.eqon = !st.eqon;
        eq_update();
    }
    if (k == 'r' || k == 'R')
        eq_preset(0);
    if (k == 't' || k == 'T' || k == VK_TAB)
        eq_preset((st.preset + 1) % 8);
    vx_write("state", &st, sizeof st);
}
static void draw_eq(void) {
    int bw = 60, bh = 18, x = (W - bw) / 2, y = (H - bh) / 2;
    if (y < 0)
        y = 0;
    fillr(x, y, bw, bh, S->raised);
    tx(x + 2, y + 1, "10-BAND EQUALIZER", S->lcd, S->raised, 30);
    tx(x + bw - 16, y + 1, "Preamp", S->dim, S->raised, 8);
    button(x + bw - 8, y + 1, st.eqon ? "ON" : "OFF", st.eqon);
    for (int c = 0; c < 11; c++) {
        int cx = x + 3 + c * 5 - (c ? 0 : 0);
        float v = c ? st.eq[c - 1] : st.pre;
        int on = eq_sel == c, cy = y + 4, rows = 9;
        tx(cx - (c ? 0 : 0), y + 3, c ? band_txt[c - 1] : "PRE", on ? S->hi : S->dim, S->raised, 4);
        int knob = (int)((12 - v) * (rows - 1) / 24 + .5f);
        for (int r = 0; r < rows; r++)
            vx_paint(cx + 1, cy + r, r == knob ? (char)0xDB : (char)0xB3,
                     r == knob ? (on ? S->top : S->bar2) : S->dim, S->raised);
        char n[8];
        int iv = (int)(v < 0 ? -v : v);
        n[0] = v < 0 ? '-' : '+';
        numtxt(n + 1, iv);
        tx(cx, y + 13, iv ? n : " 0", on ? S->hi : S->dim, S->raised, 3);
    }
    tx(x + 2, y + 14, "Preset:", S->dim, S->raised, 8);
    button(x + 10, y + 14, presets[st.preset].n, 0);
    tx(x + 2, y + 16,
       vx_english() ? "Arrows band and gain  T preset  O on/off  R reset"
                    : "Pfeile Band und Pegel  T Preset  O an/aus  R reset",
       S->dim, S->raised, bw - 4);
}
static void draw_help(void) {
    static const char *const de[] = {"PLAYBACK",
                                     "Leertaste  Play / Pause",
                                     "Links/Rechts  5 s zurueck/vor",
                                     "Bild auf/ab  1 Minute",
                                     "Hoch/Runter  Lautstaerke",
                                     "M  Stumm",
                                     "N / P  Naechster / voriger Titel",
                                     "S  Stopp",
                                     "R  Wiederholen",
                                     "Z  Zufall",
                                     "B / V  Balance links / rechts",
                                     "FENSTER",
                                     "E  Equalizer",
                                     "C  Farbschema",
                                     "W  Mini-Player",
                                     "I  Dateiinfo",
                                     "PLAYLIST",
                                     "Tab  Playlist bedienen, Enter spielt",
                                     "A  Dateien und Ordner hinzufuegen",
                                     "Entf  Titel entfernen",
                                     "Umschalt+Hoch/Runter  Titel verschieben",
                                     "X  Liste leeren",
                                     "/  Suchen",
                                     "T  Tags bearbeiten",
                                     "Umschalt+F10  Kontextmenue",
                                     "AUDIO-CD",
                                     "D  CD-Fenster: spielen, rippen",
                                     "INTERNET-RADIO",
                                     "O  Radio-Fenster: Sender spielen",
                                     0};
    static const char *const en[] = {"PLAYBACK",
                                     "Space  Play / Pause",
                                     "Left/Right  Seek 5 s",
                                     "Page Up/Down  1 minute",
                                     "Up/Down  Volume",
                                     "M  Mute",
                                     "N / P  Next / previous track",
                                     "S  Stop",
                                     "R  Repeat",
                                     "Z  Shuffle",
                                     "B / V  Balance left / right",
                                     "WINDOWS",
                                     "E  Equalizer",
                                     "C  Colour scheme",
                                     "W  Mini player",
                                     "I  File info",
                                     "PLAYLIST",
                                     "Tab  Use the playlist, Enter plays",
                                     "A  Add files and folders",
                                     "Del  Remove track",
                                     "Shift+Up/Down  Move track",
                                     "X  Clear list",
                                     "/  Search",
                                     "T  Edit tags",
                                     "Shift+F10  Context menu",
                                     "AUDIO CD",
                                     "D  CD window: play, rip",
                                     "INTERNET RADIO",
                                     "O  Radio window: play stations",
                                     0};
    const char *const *t = vx_english() ? en : de;
    fillr(1, 0, W - 2, H, S->raised);
    tx(3, 0, vx_english() ? "KEYS  (F1, H or Esc closes)" : "TASTEN  (F1, H oder Esc schliesst)",
       S->lcd, S->raised, 40);
    int x = 3, y = 1, half_ = W >= 70 ? 11 : 99, n = 0;
    for (int i = 0; t[i]; i++, n++) {
        if (n == half_) {
            x = W / 2;
            y = 1;
        }
        int head = t[i][0] >= 'A' && t[i][1] >= 'A' && t[i][1] <= 'Z';
        tx(x, y++, t[i], head ? S->lcd : S->text, S->raised, W / 2 - 4);
    }
}
/* Info window like in XZN on other systems, a little slimmer */
static int banner_rows;
static const char *const xzn_lic[] = {
    "BSD 3-Clause License",
    "Copyright (c) 2026, Merecete",
    "Redistribution and use in source and binary forms, with or without",
    "modification, are permitted provided that the following conditions",
    "are met:",
    "1. Redistributions of source code must retain the above copyright",
    "   notice, this list of conditions and the following disclaimer.",
    "2. Redistributions in binary form must reproduce the above copyright",
    "   notice, this list of conditions and the following disclaimer in",
    "   the documentation and/or other materials provided with the",
    "   distribution.",
    "3. Neither the name of the copyright holder nor the names of its",
    "   contributors may be used to endorse or promote products derived",
    "   from this software without specific prior written permission.",
    "THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS",
    "\"AS IS\" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT",
    "LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR",
    "A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT",
    "HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT,",
    "INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING,",
    "BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS",
    "OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED",
    "AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT",
    "LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY",
    "WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE",
    "POSSIBILITY OF SUCH DAMAGE.",
    0};
/* the licence of XZN, L in the Info window */
static int lic_top;
static int lic_max(void) {
    int n = 0;
    while (xzn_lic[n])
        n++;
    return n - (H - 2) > 0 ? n - (H - 2) : 0;
}
static void draw_lic(void) {
    fillr(1, 0, W - 2, H, S->panel);
    fillr(1, 0, W - 2, 1, S->bar1);
    const char *t = lic_max() ? (vx_english() ? "XZN - licence (Up/Down scroll, other key: back)"
                                              : "XZN - Lizenz (Hoch/Runter, andere Taste: zurueck)")
                              : (vx_english() ? "XZN - licence (any key goes back)"
                                              : "XZN - Lizenz (Taste: zurueck)");
    tx(3, 0, t, 231, S->bar1, W - 6);
    for (int i = 0; xzn_lic[lic_top + i] && i + 2 < H; i++)
        tx(3, i + 1, xzn_lic[lic_top + i], lic_top + i ? S->text : S->lcd, S->panel, W - 6);
}
static void draw_about(void) {
    int bw = W - 4 < 60 ? W - 4 : 60, bh = 17, x = (W - bw) / 2, y = (H - bh) / 2;
    if (y < 0)
        y = 0;
    fillr(x, y, bw, bh, S->panel);
    fillr(x, y, bw, 1, S->bar1);
    tx(x + 2, y, "Info - XZN", 231, S->bar1, bw - 4);
    for (int j = 0; j < 4; j++)
        for (int i = 0; i < 8; i++)
            vx_pixcell(x + 2 + i, y + 2 + j, i, banner_rows + j);
    tx(x + 12, y + 3, "XENON-ZONES (XZN)", S->lcd, S->panel, bw - 14);
    for (int i = 2; i < bw - 2; i++) {
        vx_paint(x + i, y + 7, (char)0xC4, S->dim, S->panel);
        vx_paint(x + i, y + 10, (char)0xC4, S->dim, S->panel);
    }
    tx(x + 2, y + 8, "Classic media player vibes and cyberpunk aesthetics.", S->hi, S->panel,
       bw - 4);
    tx(x + 2, y + 12, "Violyx Version", S->dim, S->panel, bw - 4);
    tx(x + 2, y + 13, "(c) 2026 Merecete", S->dim, S->panel, bw - 4);
    tx(x + 2, y + 14, "Released under the BSD 3-Clause License.", S->dim, S->panel, bw - 4);
    const char *l = vx_english() ? "L Licence" : "L Lizenz";
    button(x + 2, y + 15, l, 0);
    const char *c = vx_english() ? "Close" : "Schliessen";
    button(x + bw - (int)strlen(c) - 5, y + 15, c, 1);
}
static void draw_info(void) {
    int bw = W > 64 ? 60 : W - 4, x = (W - bw) / 2, y = H / 2 - 5;
    char b[40];
    if (y < 0)
        y = 0;
    fillr(x, y, bw, 10, S->raised);
    tx(x + 2, y, "INFO", S->lcd, S->raised, 10);
    if (shown < 0)
        return;
    tx(x + 2, y + 2, title, S->hi, S->raised, bw - 4);
    tx(x + 2, y + 3, list[shown].path, S->text, S->raised, bw - 4);
    tx(x + 2, y + 5, si.nm[0] ? si.nm : "-", S->text, S->raised, 12);
    numtxt(b, si.srate);
    int k = (int)strlen(b);
    memcpy(b + k, " Hz", 4);
    tx(x + 14, y + 5, b, S->text, S->raised, 12);
    tx(x + 26, y + 5, si.chans > 1 ? "Stereo" : "Mono", S->text, S->raised, 8);
    numtxt(b, si.kbps);
    k = (int)strlen(b);
    memcpy(b + k, " kbit/s", 8);
    tx(x + 34, y + 5, b, S->text, S->raised, 14);
    tx(x + 2, y + 8, "Esc", S->dim, S->raised, 5);
}
static char find_[32];
static int find_n;
static void find_go(int from) {
    if (!find_n)
        return;
    for (int i = 0; i < nt; i++) {
        int t = (from + i) % nt;
        const char *s = list[t].name;
        for (; *s; s++) {
            int k = 0;
            for (; k < find_n; k++) {
                char a = s[k], b = find_[k];
                if (a >= 'A' && a <= 'Z')
                    a += 32;
                if (b >= 'A' && b <= 'Z')
                    b += 32;
                if (a != b)
                    break;
            }
            if (k == find_n) {
                sel = t;
                return;
            }
        }
    }
}

/* ---------- main screens ---------- */
static long scroll_t;
static void draw_marquee(int x, int y, int w) {
    char b[200];
    int n = 0;
    if (shown == MAXT && cdmode) {
        b[n++] = '[';
        b[n++] = 'C';
        b[n++] = 'D';
        b[n++] = ' ';
        numtxt(b + n, cd_play + 1);
        n = (int)strlen(b);
        b[n++] = '/';
        numtxt(b + n, rp_n);
        n = (int)strlen(b);
        b[n++] = ']';
        b[n++] = ' ';
    } else if (nt && shown >= 0 && shown < nt) { /* not a single file from Files */
        b[n++] = '[';
        numtxt(b + n, shown + 1);
        n = (int)strlen(b);
        b[n++] = '/';
        numtxt(b + n, nt);
        n = (int)strlen(b);
        b[n++] = ']';
        b[n++] = ' ';
    }
    for (const char *s = errmsg ? errmsg : title; *s && n < 180; s++)
        b[n++] = *s;
    b[n] = 0;
    if (n <= w) {
        fillr(x, y, w, 1, S->bg);
        tx(x, y, b, S->hi, S->bg, w);
        return;
    }
    int o = (int)(scroll_t / 6) % (n + 8);
    for (int i = 0; i < w; i++) {
        int p = (o + i) % (n + 8);
        vx_paint(x + i, y, p < n ? b[p] : ' ', S->hi, S->bg);
    }
}
static void draw_transport(int y, int mini) {
    char t[10], u[10];
    long ms = now_ms(), len = si.srate ? si.total / si.srate : 0;
    mmss(t, ms / 1000);
    mmss(u, len);
    int x = 1;
    fillr(0, y, W, 1, S->panel);
    x += tx(x, y, t, S->lcd, S->bg, 7);
    vx_paint(x++, y, '/', S->dim, S->panel);
    x += tx(x, y, fmt == F_RADIO ? "LIVE " : fmt ? u : "--:--", S->lcd, S->bg, 7);
    x += 1;
    x += button(x, y, "|<", 0);
    x += button(x, y, paused || !playing ? ">" : "||", playing && !paused);
    x += button(x, y, "[]", !playing && !fmt);
    x += button(x, y, ">|", 0);
    if (!mini) {
        int r = W - 28;
        r += button(r, y, "RADIO", radio >= 0 || overlay == O_RADIO);
        r += button(r, y, "CD", cdmode || overlay == O_CD);
        static const char *const rp[3] = {"REP:OFF", "REP:ALL", "REP:ONE"};
        r += button(r, y, rp[st.rep], st.rep != 0) + 0;
        button(r, y, vx_english() ? "RND" : "ZUF", st.shuf);
    }
}
static void draw_seek(int y);
/* Mini player like the original: logo, state and the title running as a ticker on top, time and
 * volume slider below, then the buttons and the seek bar. No visualizer. */
static void draw_mini(void) {
    char t[10], u[10];
    fillr(0, 0, W, H, S->panel);
    tx(1, 0, " XZN ", 231, 53, 5);
    vx_paint(7, 0, ' ', S->lcd, S->raised);
    vx_paint(8, 0, !playing ? (char)0xFE : paused ? (char)0xBA : (char)0x10, S->lcd, S->raised);
    vx_paint(9, 0, ' ', S->lcd, S->raised);
    int mx = 11, mw = W - mx - 1;
    const char *s = errmsg ? errmsg : title;
    int n = (int)strlen(s);
    fillr(mx, 0, mw, 1, S->bg);
    if (n) { /* runs from right to left all the time, one copy at a time */
        int per = n + 6 > mw + 2 ? n + 6 : mw + 2, o = (int)(scroll_t / 5) % per;
        for (int i = 0; i < mw; i++) {
            int p = (o + i) % per;
            vx_paint(mx + i, 0, p < n ? s[p] : ' ', S->hi, S->bg);
        }
    }
    long ms = now_ms(), len = si.srate ? si.total / si.srate : 0;
    mmss(t, ms / 1000);
    mmss(u, len);
    fillr(1, 1, 15, 1, S->bg);
    int x = 2;
    x += tx(x, 1, t, S->lcd, S->bg, 7);
    x += tx(x, 1, " / ", S->dim, S->bg, 3);
    tx(x, 1, fmt == F_RADIO ? "LIVE " : fmt ? u : "--:--", S->lcd, S->bg, 7);
    int vx = W / 2 - 2, vw = W - vx - 6;
    tx(vx, 1, "VOL", st.mute ? S->top : S->dim, S->panel, 3);
    int k = (st.mute ? 0 : st.vol) * (vw - 1) / 100;
    for (int i = 0; i < vw; i++)
        vx_paint(vx + 4 + i, 1, (char)(i == k ? 0xDB : 0xC4),
                 i == k  ? S->hi
                 : i < k ? S->bar2
                         : S->raised,
                 S->panel);
    x = 1;
    x += button(x, 2, "|<", 0);
    x += button(x, 2, paused || !playing ? ">" : "||", playing && !paused);
    x += button(x, 2, "[]", !playing && !fmt);
    button(x, 2, ">|", 0);
    static const char *const rp[3] = {"REP:OFF", "REP:ALL", "REP:ONE"};
    const char *z = vx_english() ? "RND" : "ZUF";
    int r = W - 1 - ((int)strlen(rp[st.rep]) + 3) - ((int)strlen(z) + 3);
    r += button(r, 2, rp[st.rep], st.rep != 0);
    button(r, 2, z, st.shuf);
    draw_seek(3);
}
static void draw_seek(int y) {
    long ms = now_ms(), len = si.srate ? si.total * 1000 / si.srate : 0;
    int p = len ? (int)(ms * W / len) : 0;
    for (int i = 0; i < W; i++)
        vx_paint(i, y,
                 (char)(i == p  ? 0xDB
                        : i < p ? 0xCD
                                : 0xC4),
                 i <= p ? S->bar2 : S->raised, S->panel);
}
static void draw_vol(int y) {
    char b[8];
    fillr(0, y, W, 1, S->panel);
    tx(1, y, "VOL", st.mute ? S->top : S->dim, S->panel, 3);
    slider(5, y, 20, st.mute ? 0 : st.vol, 100, S->bar2);
    numtxt(b, st.vol);
    tx(26, y, b, S->dim, S->panel, 3);
    tx(31, y, "BAL", S->dim, S->panel, 3);
    for (int i = 0; i < 16; i++)
        vx_paint(35 + i, y, (char)(i == (st.bal + 100) * 15 / 200 ? 0xDB : 0xC4),
                 i == (st.bal + 100) * 15 / 200 ? S->bar2 : S->raised, S->panel);
    tx(W - 18, y, "EQ", st.eqon ? S->lcd : S->dim, S->panel, 2);
    tx(W - 15, y, presets[st.preset].n, S->dim, S->panel, 9);
    tx(W - 5, y, st.mute ? "MUTE" : "", S->top, S->panel, 4);
}
static int list_y, list_rows; /* where the tracks are on screen, for the context menu */
static void draw_list(int y, int rows) {
    char b[10];
    list_y = y + 1;
    list_rows = rows;
    fillr(0, y, W, 1, S->raised);
    tx(1, y, "PLAYLIST", focus_list ? S->hi : S->lcd, S->raised, 10);
    numtxt(b, nt);
    int k = (int)strlen(b);
    tx(W - k - 7, y, b, S->dim, S->raised, k);
    tx(W - 6, y, vx_english() ? "items" : "Titel", S->dim, S->raised, 5);
    if (focus_list) {
        if (sel < top_)
            top_ = sel;
        if (sel >= top_ + rows)
            top_ = sel - rows + 1;
    } else if (shown >= 0 && shown < nt && !(shown >= top_ && shown < top_ + rows)) {
        top_ = shown - rows / 2;
    }
    if (top_ > nt - rows)
        top_ = nt - rows;
    if (top_ < 0)
        top_ = 0;
    for (int i = 0; i < rows; i++) {
        int t = top_ + i, r = y + 1 + i, s = focus_list && t == sel;
        uint8_t bg = s ? S->raised : S->bg;
        fillr(0, r, W, 1, bg);
        if (t >= nt)
            continue;
        int me = t == shown;
        if (me)
            vx_paint(0, r, (char)0x0E, S->top, bg);
        tx(2, r, list[t].name, me ? S->top : S->text, bg, W - 10);
        if (list[t].secs) {
            mmss(b, list[t].secs);
            tx(W - 6, r, b, S->dim, bg, 6);
        }
    }
}
static void draw_ctx(void);
static void draw_tags(void);
static void draw_radio(void);
static const char *tg_note;
static long tg_note_until;
static void draw(long t) {
    W = vx_cols();
    H = vx_rows();
    /* the window frame in the colours of the theme (older Violyx ignore it) */
    static const scheme *framed;
    if (framed != S) {
        framed = S;
        vx_frame(S->lcd, S->dim, S->panel, S->hi);
    }
    vx_clear(0);
    fillr(0, 0, W, H, S->panel);
    if (st.mini) {
        draw_mini();
        vx_show();
        return;
    }
    int bh = H >= 30 ? 4 : 2;
    banner_rows = bh; /* small banner, twice as high on big screens like the original */
    int spec = 3, y = 0;
    int rest = H - (bh + 5 + spec + 2);
    if (rest > 14) {
        spec = 5;
        rest -= 2;
    }
    banner(0, bh, t);
    y = bh;
    fillr(0, y, W, 1, S->bg);
    vx_paint(1, y, !playing ? (char)0xFE : paused ? (char)0xBA : (char)0x10, S->lcd, S->bg);
    draw_marquee(3, y, W - 4);
    y++;
    draw_transport(y, 0);
    y++;
    draw_seek(y);
    y++;
    draw_vol(y);
    y++;
    spectrum(y, spec, W, W >= 120 ? 60 : W / 2);
    y += spec;
    draw_list(y, H - y - 3);
    /* below the list, at the right like in the original: the arrow buttons that move the
       selected track (Shift+Up/Down) */
    fillr(0, H - 2, W, 1, S->panel);
    {
        int on = vx_ms() - moved_at < 250;
        const char *h = vx_english() ? "Shift+Up/Down" : "Umschalt+Hoch/Runter";
        int hl = (int)strlen(h);
        if (W >= hl + 14)
            tx(W - 10 - hl - 1, H - 2, h, S->dim, S->panel, hl);
        button(W - 9, H - 2, "\x1E", on && moved_dir < 0);
        button(W - 5, H - 2, "\x1F", on && moved_dir > 0);
    }
    y = H - 1;
    fillr(0, y, W, 1, S->raised);
    if (overlay == O_FIND) {
        tx(1, y, vx_english() ? "Search: " : "Suche: ", S->lcd, S->raised, 8);
        tx(9, y, find_, S->hi, S->raised, 30);
    } else {
        char b[80];
        int n = 0;
        if (fmt && si.nm[0]) {
            const char *f = si.nm;
            for (; *f && n < 30; f++)
                b[n++] = *f >= 'A' && *f <= 'Z' ? (char)(*f + 32) : *f;
            b[n++] = ' ';
            numtxt(b + n, si.srate);
            n = (int)strlen(b);
            b[n++] = ' ';
            b[n++] = 'H';
            b[n++] = 'z';
            b[n++] = ' ';
            const char *ch_ = si.chans > 1 ? "stereo" : "mono";
            for (; *ch_; ch_++)
                b[n++] = *ch_;
        }
        b[n] = 0;
        if (radio >= 0 && r_state != RS_PLAY && r_msg[0])
            tx(1, y, r_msg, S->hi, S->raised, W - 4 - (vx_english() ? 46 : 51));
        else if (tg_note && vx_ms() < tg_note_until)
            tx(1, y, tg_note, S->hi, S->raised, W / 2);
        else
            tx(1, y, b, S->dim, S->raised, W / 2);
        const char *h = vx_english() ? "F1 keys  A add  O radio  D CD  Tab list  E EQ"
                                     : "F1 Tasten  A hinzu  O Radio  D CD  Tab Liste  E EQ";
        tx(W - (int)strlen(h) - 1, y, h, S->dim, S->raised, W);
    }
    if (overlay == O_EQ)
        draw_eq();
    if (overlay == O_HELP)
        draw_help();
    if (overlay == O_ABOUT)
        draw_about();
    if (overlay == O_LIC)
        draw_lic();
    if (overlay == O_INFO)
        draw_info();
    if (overlay == O_ADD)
        draw_picker();
    if (overlay == O_CD)
        draw_cd();
    if (overlay == O_RADIO)
        draw_radio();
    if (overlay == O_CTX)
        draw_ctx();
    if (overlay == O_TAGS)
        draw_tags();
    vx_show();
}
static void set_overlay(int o) {
    overlay = o;
    vx_sys(23, 3, o != O_NONE, 0);
}
static void toggle_pause(void) {
    if (radio >= 0) { /* the radio: pause while it plays, nothing while it buffers */
        if (r_state == RS_ERR) { /* try again */
            radio_start(radio);
            return;
        }
        if (playing) {
            paused = !paused;
            au_pause(paused);
        }
        return;
    }
    if (!playing && !fmt) {
        if (nt) {
            long r = resume_ms;
            play(cur >= 0 ? cur : 0, r, 0);
        }
        return;
    }
    if (!playing) {
        play(cur, resume_ms, 0);
        return;
    }
    paused = !paused;
    au_pause(paused);
}
static void set_mini(int on) {
    st.mini = on;
    if (on)
        vx_sys(23, 4, 50, 4);
    else
        vx_sys(23, 5, 0, 0);
    save_state();
}
static void set_overlay(int o);
static void set_mini(int on);
/* Shift+Up/Down in the playlist: the selected track moves one place up or down, like the arrow
 * buttons of the original. The track playing stays the one playing. */
static void move_track(int d) {
    moved_at = vx_ms();
    moved_dir = d;
    int a = sel, b = sel + d;
    if (a < 0 || b < 0 || a >= nt || b >= nt)
        return;
    track t = list[a];
    list[a] = list[b];
    list[b] = t;
#define SWAPI(v)                                                                                   \
    do {                                                                                           \
        if ((v) == a)                                                                              \
            (v) = b;                                                                               \
        else if ((v) == b)                                                                         \
            (v) = a;                                                                               \
    } while (0)
    SWAPI(cur);
    SWAPI(shown);
    SWAPI(pend);
#undef SWAPI
    sel = b;
    save_list();
}
/* A music file opened from Files (Enter on it): played right away, but not put into the
 * playlist; only A in XZN adds tracks there. If it is in the list already, it plays from there.
 * Otherwise it plays from the spare place list[MAXT], like a CD track, and when it ends XZN stops.
 * A second one while XZN runs comes the same way. */
static int open_arg(void) {
    char a[PATHN + 8];
    long q[2] = {(long)a, (long)sizeof a};
    if (vx_sys(30, 1, (long)q, 0) < 0 || !a[0] || strlen(a) >= PATHN || !audio_name(a))
        return 0;
    int i = 0;
    while (i < nt && strcmp(list[i].path, a))
        i++;
    set_overlay(O_NONE);
    if (i < nt)
        sel = i;
    else {
        track *t = &list[MAXT];
        memset(t, 0, sizeof *t);
        xc_cpy(t->path, a, PATHN);
        base_name(a, t->name, NAMEN);
        cd_play = -1;
        cdmode = 0; /* a single file, not the CD */
        i = MAXT;
    }
    if (au_free() >= 0) /* without a sound card nothing plays */
        play(i, 0, 0);
    return 1;
}
/* ---------- Edit tags: the window of the original, for the keyboard ----------
 * Shift+F10 (or the menu key) on a track opens its context menu with "Edit tags...", T opens the
 * window right away. Six fields, Tab or Up/Down go from one to the next, Enter saves, Esc
 * cancels. Saving writes a new copy of the file next to it, piece by piece while the music goes
 * on, and only then puts it in place of the old one: if the power goes off in between, the old
 * file is still there. Fields that were not touched stay in the file exactly as they were. */
#define TGW 120 /* characters per field */
static tg_plan tgp;
static tg_vals tgv;
static int tg_track = -1, tg_focus, tg_cur, tg_ro, tg_saving, tg_resume;
static char tg_ed[TG_N][TGW + 1], tg_path[PATHN], tg_tmp[PATHN + 12], tg_old[PATHN + 12];
static const char *tg_msg;
static int ctx_item;
static long tg_rd_(void *c, void *b, long off, long n) {
    long k = vx_read_at((const char *)c, b, (unsigned long)off, (size_t)n);
    return k < 0 ? 0 : k;
}
static int tg_wr_(void *c, const void *b, long n, int first) {
    long r = first ? vx_write((const char *)c, b, (size_t)n) : vx_append((const char *)c, b, (size_t)n);
    return r < 0 ? -1 : 0;
}
/* UTF-8 of the file <-> the characters of Violyx */
static void tg_to437(const char *s, char *o, int max) {
    int k = 0, c;
    while ((c = tg_u8get(&s)) && k < max) {
        int x = c < 127 && c >= 32 ? c : '?';
        if (c >= 128)
            for (int i = 0; i < 128; i++)
                if (xf_cp437[i] == c)
                    x = 128 + i;
        o[k++] = (char)x;
    }
    o[k] = 0;
}
static void tg_from437(const char *s, char *o, int max) {
    int k = 0;
    for (; *s && k < max - 5; s++) {
        int c = (unsigned char)*s;
        k += tg_u8put(o + k, c < 128 ? c : xf_cp437[c - 128]);
    }
    o[k] = 0;
}
static int tg_writable(const char *p) {
    static const char *const ok[3] = {"/home/", "/downloads/", "/drives/"};
    if (!memcmp(p, "/drives/cd", 10))
        return 0;
    for (int i = 0; i < 3; i++)
        if (!memcmp(p, ok[i], strlen(ok[i])))
            return 1;
    return 0;
}
static void nm_set(int i, const tg_vals *v);
static void tg_open(int i) {
    int en = vx_english();
    if (i < 0 || i >= nt)
        return;
    if (st.mini)
        set_mini(0);
    tg_track = i;
    tg_focus = tg_cur = tg_saving = 0;
    tg_msg = 0;
    tg_ro = 1;
    memset(tg_ed, 0, sizeof tg_ed);
    tg_cpy(tg_path, list[i].path);
    set_overlay(O_TAGS);
    vx_stat_t s;
    int k = tg_kind(tg_path);
    if (tg_path[0] != '/' || vx_stat(tg_path, &s) < 0 || s.dir) {
        tg_msg = en ? "This track is not a file that can be changed."
                    : "Dieser Titel ist keine Datei, die man aendern kann.";
        return;
    }
    if (!k) {
        tg_msg = en ? "Tags can be changed in MP3, FLAC, OGG and WAV files."
                    : "Tags lassen sich in MP3-, FLAC-, OGG- und WAV-Dateien aendern.";
        return;
    }
    int r = tg_load(&tgp, k, (long)s.size, tg_rd_, tg_path, &tgv);
    if (r) {
        tg_msg = r == TG_EBIG ? (en ? "The tags of this file are too big." : "Die Tags dieser Datei sind zu gross.")
                 : r == TG_EIO ? (en ? "The file could not be read." : "Die Datei liess sich nicht lesen.")
                               : (en ? "The tags of this file are not understood."
                                     : "Die Tags dieser Datei sind unbekannt.");
        return;
    }
    for (int f = 0; f < TG_N; f++)
        tg_to437(tgv.v[f], tg_ed[f], TGW);
    if (!tg_writable(tg_path)) {
        tg_msg = en ? "Only files in /home, /downloads or on USB drives can be changed."
                    : "Nur Dateien in /home, /downloads oder auf USB-Laufwerken lassen sich aendern.";
        return;
    }
    tg_ro = 0;
    tg_cur = (int)strlen(tg_ed[0]);
}
static void tg_close(void) {
    if (tg_saving) /* cancelled while saving: the old file stays, the copy goes */
        vx_remove(tg_tmp);
    tg_saving = 0;
    set_overlay(O_NONE);
}
static void tg_fail(const char *de, const char *en) {
    if (tg_saving)
        vx_remove(tg_tmp);
    tg_saving = 0;
    tg_msg = vx_english() ? en : de;
}
static void tg_save(void) {
    int changed = 0;
    for (int f = 0; f < TG_N; f++) {
        char o[TGW + 1];
        tg_to437(tgv.v[f], o, TGW);
        tgv.ch[f] = strcmp(o, tg_ed[f]) != 0; /* only what was really changed */
        if (tgv.ch[f])
            tg_from437(tg_ed[f], tgv.nv[f], TG_LEN);
        changed |= tgv.ch[f];
    }
    if (!changed) {
        tg_close();
        return;
    }
    size_t n = strlen(tg_path);
    if (n + 10 >= sizeof tg_tmp) {
        tg_fail("Der Dateiname ist zu lang.", "The file name is too long.");
        return;
    }
    if (tg_make(&tgp, &tgv)) {
        tg_fail("Die neuen Tags passen nicht in den Speicher.", "The new tags do not fit into memory.");
        return;
    }
    long fr = vx_free(tg_path);
    if (fr >= 0 && fr < tgp.total + (1 << 20)) {
        tg_fail("Nicht genug Platz fuer die neue Datei.", "Not enough space for the new file.");
        return;
    }
    memcpy(tg_tmp, tg_path, n);
    memcpy(tg_tmp + n, ".xzn-neu", 9);
    memcpy(tg_old, tg_path, n);
    memcpy(tg_old + n, ".xzn-alt", 9);
    vx_remove(tg_tmp);
    tg_msg = 0;
    tg_saving = 1;
    tg_resume = tg_track == cur && playing && !cdmode && fmt;
}
/* one piece per turn of the main loop, so the music does not stop */
static void tg_tick(void) {
    if (!tg_saving)
        return;
    long t = vx_ms();
    int r = 0;
    while (!r && vx_ms() - t < 25) /* a little at a time, the sound must not run dry */
        r = tg_step(&tgp, tg_rd_, tg_path, tg_wr_, tg_tmp);
    if (!r)
        return;
    vx_stat_t s;
    if (r < 0 || vx_stat(tg_tmp, &s) < 0 || (long)s.size != tgp.total) {
        tg_fail("Die neue Datei liess sich nicht schreiben.", "The new file could not be written.");
        return;
    }
    /* the new file is complete: now it takes the place of the old one */
    vx_remove(tg_old);
    if (vx_rename(tg_path, tg_old) < 0) {
        tg_fail("Die Datei liess sich nicht ersetzen.", "The file could not be replaced.");
        return;
    }
    if (vx_rename(tg_tmp, tg_path) < 0) {
        vx_rename(tg_old, tg_path);
        tg_fail("Die Datei liess sich nicht ersetzen.", "The file could not be replaced.");
        return;
    }
    vx_remove(tg_old);
    tg_saving = 0;
    if (tg_track < nt && !strcmp(list[tg_track].path, tg_path)) { /* the new name in the list */
        for (int f = 0; f < TG_N; f++)
            if (tgv.ch[f])
                memcpy(tgv.v[f], tgv.nv[f], TG_LEN);
        nm_set(tg_track, &tgv);
        save_list();
    }
    if (tg_resume && cur == tg_track && playing) { /* on at the same place, from the new file */
        int was = paused;
        play(cur, now_ms(), 0);
        if (was) {
            paused = 1;
            au_pause(1);
        }
    }
    tg_note = vx_english() ? "Tags saved" : "Tags gespeichert";
    tg_note_until = vx_ms() + 3000;
    set_overlay(O_NONE);
}
static void tg_key(int k, int sh) {
    if (tg_saving) {
        if (k == VK_ESC)
            tg_close();
        return;
    }
    int nf = tg_ro ? 0 : TG_N; /* fields, then Save and Cancel */
    if (tg_ro) {
        if (k == VK_ESC || k == VK_ENTER)
            tg_close();
        return;
    }
    char *e = tg_focus < nf ? tg_ed[tg_focus] : 0;
    int n = e ? (int)strlen(e) : 0;
    switch (k) {
        case VK_ESC:
            tg_close();
            return;
        case VK_ENTER:
            if (tg_focus == nf + 1)
                tg_close();
            else
                tg_save();
            return;
        case VK_TAB:
        case VK_DOWN:
        case VK_UP:
            tg_focus = (tg_focus + ((k == VK_UP || (k == VK_TAB && sh)) ? nf + 1 : 1)) % (nf + 2);
            tg_cur = tg_focus < nf ? (int)strlen(tg_ed[tg_focus]) : 0;
            return;
        case VK_LEFT:
            if (e && tg_cur)
                tg_cur--;
            else if (!e)
                tg_focus = nf;
            return;
        case VK_RIGHT:
            if (e && tg_cur < n)
                tg_cur++;
            else if (!e)
                tg_focus = nf + 1;
            return;
        case VK_HOME:
            tg_cur = 0;
            return;
        case VK_END:
            tg_cur = n;
            return;
        case VK_BS:
            if (e && tg_cur) {
                memmove(e + tg_cur - 1, e + tg_cur, (size_t)(n - tg_cur + 1));
                tg_cur--;
            }
            return;
        case VK_DEL:
            if (e && tg_cur < n)
                memmove(e + tg_cur, e + tg_cur + 1, (size_t)(n - tg_cur));
            return;
    }
    if (e && k >= 32 && k < 255 && k != 127 && n < TGW) {
        memmove(e + tg_cur + 1, e + tg_cur, (size_t)(n - tg_cur + 1));
        e[tg_cur++] = (char)k;
    }
}
static void draw_tags(void) {
    int en = vx_english();
    static const char *const lde[TG_N] = {"Titel:", "Interpret:", "Album:", "Genre:", "Jahr:", "Track:"};
    static const char *const len_[TG_N] = {"Title:", "Artist:", "Album:", "Genre:", "Year:", "Track:"};
    const char *const *lb = en ? len_ : lde;
    int gap = H >= 26 ? 2 : 1; /* a free line between the fields, like the original, if there is room */
    int fe = 6 + (TG_N - 1) * gap; /* the last field */
    int bw = W - 4 < 72 ? W - 4 : 72, bh = fe + 6, x = (W - bw) / 2, y = (H - bh) / 2;
    if (y < 0)
        y = 0;
    fillr(x, y, bw, bh, S->panel);
    fillr(x, y, bw, 1, S->bar1);
    const char *t = en ? "EDIT TAGS" : "TAGS BEARBEITEN";
    tx(x + (bw - (int)strlen(t)) / 2, y, t, 231, S->bar1, bw);
    tx(x + bw - 4, y, "\xFE", 231, S->bar1, 1); /* the close box of the original: Esc */
    tx(x + 3, y + 2, t, S->lcd, S->panel, bw - 6);
    char nm[NAMEN];
    base_name(tg_path, nm, NAMEN);
    tx(x + 3, y + 3, nm, S->hi, S->panel, bw - 6);
    for (int i = 2; i < bw - 2; i++) {
        vx_paint(x + i, y + 4, (char)0xC4, S->lcd, S->panel);
        vx_paint(x + i, y + fe + 2, (char)0xC4, S->lcd, S->panel);
    }
    int lx = x + 3, fx = x + 16, fw = bw - 19;
    for (int f = 0; f < TG_N; f++) {
        int fy = y + 6 + f * gap, on = !tg_ro && !tg_saving && tg_focus == f;
        tx(lx, fy, lb[f], on ? S->hi : S->text, S->panel, 12);
        fillr(fx, fy, fw, 1, S->bg);
        const char *v = tg_ed[f];
        int n = (int)strlen(v), from = 0;
        if (on && tg_cur >= fw) /* long text: the part with the cursor */
            from = tg_cur - fw + 1;
        else if (!on && n > fw)
            from = 0;
        tx(fx, fy, v + from, tg_ro ? S->dim : S->hi, S->bg, fw);
        if (on) {
            int cx = fx + tg_cur - from;
            char c = tg_cur < n ? v[tg_cur] : ' ';
            vx_paint(cx, fy, c, S->bg, S->lcd); /* the cursor */
        }
    }
    int by = y + fe + 3; /* the buttons, below them a line of help */
    if (tg_saving) {
        long pc = tgp.total ? tgp.done * 100 / tgp.total : 0;
        char b[48];
        const char *s = en ? "Saving ... " : "Speichern ... ";
        int k = (int)strlen(s);
        memcpy(b, s, (size_t)k);
        numtxt(b + k, pc);
        k = (int)strlen(b);
        memcpy(b + k, " %", 3);
        int bar = bw - 6, fill = (int)(bar * pc / 100);
        for (int i = 0; i < bar; i++)
            vx_paint(x + 3 + i, by, i < fill ? (char)0xDB : (char)0xB0, S->lcd, S->panel);
        tx(x + 3, by + 1, b, S->hi, S->panel, bw - 6);
        return;
    }
    if (tg_msg)
        tx(x + 3, by + 1, tg_msg, S->top, S->panel, bw - 6);
    else
        tx(x + 3, by + 1,
           en ? "Tab/Up/Down: next field   Enter: save   Esc: cancel"
              : "Tab/Hoch/Runter: naechstes Feld   Enter: speichern   Esc: abbrechen",
           S->dim, S->panel, bw - 6);
    const char *sv = en ? "Save" : "Speichern", *cc = en ? "Cancel" : "Abbrechen";
    if (!tg_ro)
        button(x + 3, by, sv, tg_focus == TG_N);
    button(x + bw - (int)strlen(cc) - 6, by, cc, tg_ro || tg_focus == TG_N + 1);
}
/* the context menu at the selected track */
static void draw_ctx(void) {
    const char *it = vx_english() ? " Edit tags...   T " : " Tags bearbeiten...   T ";
    int w = (int)strlen(it), r = sel - top_;
    if (r < 0 || r >= list_rows)
        r = 0;
    int x = 6, y = list_y + r + 1;
    if (y + 3 > H)
        y = list_y + r - 3;
    fillr(x, y, w + 2, 3, S->raised);
    for (int i = 0; i < w + 2; i++) {
        vx_paint(x + i, y, (char)0xC4, S->lcd, S->raised);
        vx_paint(x + i, y + 2, (char)0xC4, S->lcd, S->raised);
    }
    vx_paint(x, y, (char)0xDA, S->lcd, S->raised);
    vx_paint(x + w + 1, y, (char)0xBF, S->lcd, S->raised);
    vx_paint(x, y + 2, (char)0xC0, S->lcd, S->raised);
    vx_paint(x + w + 1, y + 2, (char)0xD9, S->lcd, S->raised);
    vx_paint(x, y + 1, (char)0xB3, S->lcd, S->raised);
    vx_paint(x + w + 1, y + 1, (char)0xB3, S->lcd, S->raised);
    tx(x + 1, y + 1, it, 16, S->bar2, w);
}
static void ctx_open(void) {
    if (!nt)
        return;
    if (st.mini)
        set_mini(0);
    focus_list = 1;
    if (sel >= nt)
        sel = nt - 1;
    ctx_item = 0;
    set_overlay(O_CTX);
}
/* The playlist shows "Artist - Title" from the tags, like the original; without tags the file
 * name. One track per turn of the main loop is looked at (the first 256 KB of the file), so a
 * long list does not hold up the music; the names are kept in the saved playlist. */
static int tg_name(const tg_vals *v, char *o) {
    const char *a = v->v[TG_ARTIST], *t = v->v[TG_TITLE];
    if (!t[0])
        return 0;
    char u[2 * TG_LEN + 4];
    int k = 0;
    if (a[0]) {
        while (*a)
            u[k++] = *a++;
        memcpy(u + k, " - ", 3);
        k += 3;
    }
    while (*t)
        u[k++] = *t++;
    u[k] = 0;
    tg_to437(u, o, NAMEN - 1);
    return 1;
}
static void nm_set(int i, const tg_vals *v) {
    char n[NAMEN];
    if (!tg_name(v, n))
        base_name(list[i].path, n, NAMEN);
    if (strcmp(n, list[i].name)) {
        memcpy(list[i].name, n, strlen(n) + 1);
        if (i == shown && !playing)
            set_title(i);
    }
}
static void nm_tick(void) {
    static tg_plan np;
    static tg_vals nv;
    static uint8_t *b;
    static int dirty;
    if (nm_next >= nt) {
        if (dirty)
            save_list();
        dirty = 0;
        return;
    }
    int i = nm_next++;
    const char *p = list[i].path;
    int k = tg_kind(p);
    if (!k || p[0] != '/' || !memcmp(p, "/drives/cd", 10))
        return;
    if (!b && !(b = vx_alloc(256 << 10)))
        return;
    long n = vx_read_at(p, b, 0, 256 << 10);
    if (n <= 0 || tg_peek(&np, k, b, n, &nv))
        return;
    char old[NAMEN];
    memcpy(old, list[i].name, NAMEN);
    nm_set(i, &nv);
    dirty |= strcmp(old, list[i].name) != 0;
}
static void key(int full) {
    int k = full & 0xFFFF, sh = (full >> 16) & 1;
    if (k == 0x1BE) { /* Files sent another music file */
        open_arg();
        return;
    }
    if (overlay == O_TAGS) { /* the tag window has every key, also the menu */
        if (k < VK_MENU || k > VK_MENU + 8)
            tg_key(k, sh);
        return;
    }
    if (k == VK_MENU + 4) { /* Edit tags */
        tg_open(focus_list ? sel : shown >= 0 && shown < nt ? shown : sel);
        return;
    }
    if (k >= VK_MENU && k < VK_MENU + 4) { /* the XZN menu in the menu bar */
        if (k == VK_MENU + 3) {
            set_overlay(O_NONE);
            set_mini(!st.mini);
            return;
        }
        if (k == VK_MENU + 2) {
            st.scheme = (st.scheme + 1) % 5;
            S = &schemes[st.scheme];
            save_state();
            return;
        }
        if (st.mini)
            set_mini(0);
        set_overlay(k == VK_MENU ? O_ABOUT : O_HELP);
        return;
    }
    if (overlay == O_FIND) {
        if (k == VK_ESC || k == VK_ENTER) {
            set_overlay(O_NONE);
            if (k == VK_ENTER) {
                play(sel, 0, 0);
            }
            return;
        }
        if (k == VK_BS && find_n)
            find_[--find_n] = 0;
        else if (k >= 32 && k < 127 && find_n < 30) {
            find_[find_n++] = (char)k;
            find_[find_n] = 0;
        } else if (k == VK_DOWN) {
            find_go(sel + 1);
            return;
        }
        find_go(0);
        return;
    }
    if (overlay == O_EQ) {
        if (k == VK_ESC || k == 'e' || k == 'E')
            set_overlay(O_NONE);
        else
            eq_key(k);
        return;
    }
    if (overlay == O_ADD) {
        if (k == VK_ESC)
            set_overlay(O_NONE);
        else
            pk_key(k);
        return;
    }
    if (overlay == O_CD) {
        cd_key(k);
        return;
    }
    if (overlay == O_RADIO) {
        radio_key(k, sh);
        return;
    }
    if (overlay == O_CTX) {
        set_overlay(O_NONE);
        if (k == VK_ENTER || k == 't' || k == 'T')
            tg_open(sel);
        return;
    }
    if (overlay == O_ABOUT && (k == 'l' || k == 'L')) {
        lic_top = 0;
        set_overlay(O_LIC);
        return;
    }
    if (overlay == O_LIC) {
        int m = lic_max();
        if (k == VK_UP || k == VK_DOWN || k == VK_PGUP || k == VK_PGDN) {
            lic_top += k == VK_UP ? -1 : k == VK_DOWN ? 1 : k == VK_PGUP ? -(H - 3) : H - 3;
            lic_top = lic_top < 0 ? 0 : lic_top > m ? m : lic_top;
        } else
            set_overlay(O_ABOUT);
        return;
    }
    if (overlay != O_NONE) {
        set_overlay(O_NONE);
        return;
    }
    if (k == VK_F10 && sh) { /* Shift+F10 or the menu key: the context menu, like a right click */
        ctx_open();
        return;
    }
    if (k == 't' || k == 'T') {
        tg_open(focus_list ? sel : shown >= 0 && shown < nt ? shown : sel);
        return;
    }
    if (focus_list) {
        int page = H > 24 ? H - 16 : 8;
        switch (k) {
            case VK_UP:
                if (sh)
                    move_track(-1);
                else if (sel)
                    sel--;
                return;
            case VK_DOWN:
                if (sh)
                    move_track(1);
                else if (sel < nt - 1)
                    sel++;
                return;
            case VK_PGUP:
                sel -= page;
                if (sel < 0)
                    sel = 0;
                return;
            case VK_PGDN:
                sel += page;
                if (sel >= nt)
                    sel = nt - 1;
                if (sel < 0)
                    sel = 0;
                return;
            case VK_HOME:
                sel = 0;
                return;
            case VK_END:
                sel = nt ? nt - 1 : 0;
                return;
            case VK_ENTER:
                if (nt)
                    play(sel, 0, 0);
                return;
            case VK_DEL:
                if (nt) {
                    if (sel == cur)
                        stop_();
                    memmove(&list[sel], &list[sel + 1], sizeof(track) * (size_t)(nt - sel - 1));
                    nt--;
                    if (cur > sel && cur < MAXT) {
                        cur--;
                        shown--;
                    } else if (cur == sel) {
                        cur = shown = -1;
                        title[0] = 0;
                    }
                    if (sel >= nt && sel)
                        sel--;
                    save_list();
                }
                return;
        }
    }
    switch (k) {
        case ' ':
            toggle_pause();
            break;
        case VK_LEFT:
            seek_to(now_ms() - (sh ? 30000 : 5000));
            break;
        case VK_RIGHT:
            seek_to(now_ms() + (sh ? 30000 : 5000));
            break;
        case VK_PGUP:
            seek_to(now_ms() - 60000);
            break;
        case VK_PGDN:
            seek_to(now_ms() + 60000);
            break;
        case VK_UP:
            st.vol += 5;
            if (st.vol > 100)
                st.vol = 100;
            st.mute = 0;
            set_gain();
            break;
        case VK_DOWN:
            st.vol -= 5;
            if (st.vol < 0)
                st.vol = 0;
            set_gain();
            break;
        case 'm':
        case 'M':
            st.mute = !st.mute;
            set_gain();
            break;
        case 'n':
        case 'N':
            next_track(1, 0);
            break;
        case 'p':
        case 'P':
            if (now_ms() > 3000)
                seek_to(0);
            else
                next_track(-1, 0);
            break;
        case 's':
        case 'S':
            stop_();
            break;
        case 'r':
        case 'R':
            st.rep = (st.rep + 1) % 3;
            save_state();
            break;
        case 'z':
        case 'Z':
            st.shuf = !st.shuf;
            save_state();
            break;
        case 'b':
        case 'B':
            st.bal -= 10;
            if (st.bal < -100)
                st.bal = -100;
            set_gain();
            break;
        case 'v':
        case 'V':
            st.bal += 10;
            if (st.bal > 100)
                st.bal = 100;
            set_gain();
            break;
        case 'c':
        case 'C':
            st.scheme = (st.scheme + 1) % 5;
            S = &schemes[st.scheme];
            save_state();
            break;
        case 'e':
        case 'E':
            set_overlay(O_EQ);
            break;
        case 'h':
        case 'H':
        case VK_F1:
            set_overlay(O_HELP);
            break;
        case 'd':
        case 'D':
            cd_open();
            break;
        case 'o':
        case 'O':
            radio_open();
            break;
        case 'i':
        case 'I':
            set_overlay(O_INFO);
            break;
        case 'a':
        case 'A':
            pk_load();
            set_overlay(O_ADD);
            break;
        case 'w':
        case 'W':
            set_mini(!st.mini);
            break;
        case 'x':
        case 'X':
            stop_();
            nt = 0;
            cur = shown = -1;
            sel = 0;
            title[0] = 0;
            save_list();
            break;
        case '/':
            find_n = 0;
            find_[0] = 0;
            focus_list = 1;
            set_overlay(O_FIND);
            break;
        case VK_TAB:
            focus_list = !focus_list;
            if (focus_list && shown >= 0 && shown < nt)
                sel = shown;
            break;
    }
}
int main(void) {
    S = &schemes[0];
    saved s;
    long n = vx_read("state", &s, sizeof s);
    if (n == sizeof s) {
        st = s;
        if (st.vol < 0 || st.vol > 100)
            st.vol = 80;
        if (st.bal < -100 || st.bal > 100)
            st.bal = 0;
        if (st.rep < 0 || st.rep > 2)
            st.rep = 0;
        if (st.scheme < 0 || st.scheme > 4)
            st.scheme = 0;
        if (st.preset < 0 || st.preset > 7)
            st.preset = 0;
        for (int i = 0; i < 10; i++)
            if (!(st.eq[i] >= -12 && st.eq[i] <= 12))
                st.eq[i] = 0;
        if (!(st.pre >= -12 && st.pre <= 12))
            st.pre = 0;
        S = &schemes[st.scheme];
    }
    load_list();
    vx_sys(23, 2, 0, 0); /* keep running while other windows are on top */
    vx_sys(23, 8, 1, 0); /* F1 shows the XZN keys, like in the original */
    vx_menu(vx_english() ? "Info|Keys (F1)|Colour scheme (C)|Mini player (W)|Edit tags (T)"
                         : "Info|Tasten (F1)|Farbschema (C)|Mini-Player (W)|Tags bearbeiten (T)");
    vx_sys(23, 5, 0, 0);
    if (st.mini)
        vx_sys(23, 4, 50, 4);
    eq_update();
    set_gain();
    int opened = open_arg(); /* started with a music file from Files */
    if (au_free() < 0)
        errmsg = vx_english() ? "No sound card found" : "Keine Soundkarte gefunden";
    else if (opened)
        ;
    else if (nt) { /* the last track waits at its position: Space starts it */
        cur = st.cur >= 0 && st.cur < nt ? st.cur : 0;
        resume_ms = (long)st.pos * 1000;
        set_title(cur);
    }
    long next = 0, savet = vx_ms() + 20000, t0 = vx_ms();
    for (;;) {
        long full;
        while ((full = vx_sys(3, 0, 0, 0)) >= 0)
            key((int)full);
        pump();
        tg_tick();
        if (!tg_saving && rp_state != R_RUN)
            nm_tick();
        if (rp_state == R_RUN)
            rp_step();
        cd_tick();
        long now = vx_ms();
        if (now >= next) {
            next = now + 66;
            scroll_t++;
            draw(now - t0);
        }
        if (now >= savet) {
            savet = now + 20000;
            if (playing)
                save_state();
        }
        vx_wait(rp_state == R_RUN || tg_saving ? 1 : playing ? 20 : 60);
    }
}
#ifdef HOSTTEST
/* MusicBrainz: the answer comes from the test's vxh_get; prints what XZN took */
int printf(const char *, ...);
long xt_mb(const char *toc, int tracks) {
    rp_n = tracks;
    rp_album[0] = rp_artist[0] = 0;
    if (!mb_discid(toc))
        return -1;
    mb_lookup();
    printf("id %s toc %s state %d\nalbum [%s] artist [%s]\n", mb_id, mb_toc, mb_state, rp_album,
           rp_artist);
    for (int i = 0; i < rp_n; i++)
        printf("%2d [%s] [%s]\n", i + 1, cd_tt[i], cd_ta[i]);
    return mb_state;
}
/* the radio without a network: the stream comes from the test's vxh_read */
int printf(const char *, ...);
long xt_radio(const char *file, char *last) {
    last[0] = 0;
    vxh_res r;
    vxh_sinfo si_;
    if (vxh_open(file, 0, &r, &si_) < 0)
        return -1;
    nrs = 1;
    xc_cpy(rs[0].name, "Test", RNAM);
    radio = 0;
    r_state = RS_BUF;
    r_ended = 0;
    rb_len = rb_pos = 0;
    r_metaint = r_mcount = si_.metaint;
    r_mleft = 0;
    mp3dec_init(&mp3);
    mp3_have = mp3_at = 0;
    og_close();
    r_ogg = has(si_.type, "ogg");
    if (r_ogg) {
        ogg_sync_init(&r_oy);
        r_osync = 1;
    }
    long frames = 0;
    static short o[BLOCK * 2];
    for (int idle = 0; idle < 1000;) {
        radio_net();
        int n = r_ogg ? og_read(o, BLOCK) : radio_read(o, BLOCK);
        if (r_ogg && r_now[0] && strcmp(last, r_now)) { /* each new song */
            strcpy(last, r_now);
            printf("  song: [%s] at %ld\n", r_now, frames);
        }
        frames += n;
        idle = n ? 0 : idle + 1;
    }
    strcpy(last, r_now);
    vxh_close();
    og_close();
    return frames;
}
long xt_run(const char *path, long *sum) {
    static short o[BLOCK * 2];
    nt = 0;
    add_track(path, "x");
    eq_preset(1);
    st.pre = -3;
    eq_update();
    if (!load_track(0))
        return -1;
    reset_path();
    long frames = 0;
    unsigned long h = 5381;
    for (;;) {
        int n = produce(o, BLOCK);
        if (n <= 0)
            break;
        shape(o, n);
        for (int i = 0; i < n * 2; i += 97)
            h = h * 33 + (unsigned short)o[i];
        frames += n;
        if (frames > 48000L * 2000)
            break;
    }
    if (fmt)
        seek_src(total / 2);
    short b[64];
    read_src(b, 16);
    *sum = (long)h;
    return frames;
}
#endif
