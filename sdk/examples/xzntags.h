/* xzntags.h - the tags of MP3 (ID3v2 and ID3v1), FLAC, OGG Vorbis and WAV (LIST INFO) for XZN:
   read them and write a new copy of the file with changed tags.
   SPDX-License-Identifier: BSD-3-Clause

   Only what was changed is written new; everything else in the tags (cover pictures, comments,
   lyrics, other frames) stays as it was, byte for byte. The new file is made as a list of parts:
   new tag bytes from memory and ranges of the old file, copied piece by piece (tg_step), so a
   player can go on playing while a big file is saved. The caller writes into a new file and only
   replaces the old one when everything is there.

   The includer defines tg_alloc(n) (zeroed memory, may never be freed). */
#include <stdint.h>
#include <string.h>

enum { TG_TITLE, TG_ARTIST, TG_ALBUM, TG_GENRE, TG_YEAR, TG_TRACK, TG_N };
enum { TGF_NONE, TGF_MP3, TGF_FLAC, TGF_OGG, TGF_WAV };
enum { TG_OK = 0, TG_EFMT = -1, TG_EIO = -2, TG_EBIG = -3 };
#define TG_LEN   256        /* bytes of UTF-8 per value */
#define TG_MAXH  (64 << 20) /* the most tag bytes held in memory (big cover pictures) */
#define TG_CHUNK (1 << 20)  /* what one tg_step copies at most */

typedef long (*tg_rd)(void *c, void *b, long off, long n);           /* bytes read */
typedef int (*tg_wr)(void *c, const void *b, long n, int first);     /* 0 = written */

typedef struct {
    char v[TG_N][TG_LEN];  /* in the file now (UTF-8) */
    char nv[TG_N][TG_LEN]; /* to be written */
    unsigned char ch[TG_N];
    unsigned char ok[TG_N]; /* the value could be read (else it stays untouched unless changed) */
} tg_vals;

typedef struct {
    long a, b;           /* range of the old file, or ... */
    const uint8_t *m;    /* ... bytes in memory (then b - a is the length) */
    int ogg;             /* Ogg pages in it get new numbers */
} tg_seg;

typedef struct {
    int fmt, peek; /* peek: only the beginning of the file is there, take what it has */
    long size;
    /* what tg_load found */
    uint8_t *h;
    long hn, hcap;
    int ver, v2flags;     /* MP3: ID3v2 version (0: none) */
    long tag_end;         /* MP3: where the audio starts; FLAC: end of the metadata */
    long body_end;        /* MP3: end of the audio (before ID3v1) */
    uint8_t v1[128];
    int has_v1;
    long fl_base;         /* FLAC: where "fLaC" is */
    long og_p0, og_end;   /* OGG: length of page 0, end of the header pages */
    uint32_t og_serial, og_next;
    long og_c, og_cn, og_s, og_sn; /* OGG: comment and setup packets in pk */
    uint8_t *pk, *cp;
    long pkcap, cpcap;
    /* WAV: the chunks */
    struct {
        char id[4];
        long off, len; /* len with the pad byte */
        int info;
    } ch[64];
    int nch, wav_data;
    long info_off, info_len; /* WAV: the first LIST INFO in h */
    /* the new file */
    uint8_t *o;
    long on, ocap;
    tg_seg sg[48];
    int ns;
    long total;
    /* copying */
    int si;
    long sp, done;
    uint8_t *cb;
    long cbn, cbcap;
    int first;
} tg_plan;

/* ---------- small helpers ---------- */
static uint32_t tg_be32(const uint8_t *p) {
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}
static uint32_t tg_le32(const uint8_t *p) {
    return (uint32_t)p[3] << 24 | (uint32_t)p[2] << 16 | (uint32_t)p[1] << 8 | p[0];
}
static void tg_put_le32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}
static long tg_ss(const uint8_t *p) { /* syncsafe */
    return (long)(p[0] & 127) << 21 | (long)(p[1] & 127) << 14 | (long)(p[2] & 127) << 7 |
           (p[3] & 127);
}
static void tg_cpy(char *d, const char *s) {
    while ((*d++ = *s++))
        ;
}
static int tg_lc(int c) {
    return c >= 'A' && c <= 'Z' ? c + 32 : c;
}
/* read exactly n bytes at off */
static int tg_get(tg_rd rd, void *c, long off, void *b, long n) {
    long g = 0;
    while (g < n) {
        long w = n - g > (512 << 10) ? (512 << 10) : n - g;
        long k = rd(c, (uint8_t *)b + g, off + g, w);
        if (k <= 0)
            return TG_EIO;
        g += k;
    }
    return TG_OK;
}
static uint8_t *tg_room(uint8_t **b, long *cap, long n) {
    if (n > *cap) {
        long c = *cap ? *cap : 65536;
        while (c < n)
            c *= 2;
        uint8_t *q = (uint8_t *)tg_alloc((size_t)c);
        if (!q)
            return 0;
        *b = q; /* the old block is not kept: callers fill it anew */
        *cap = c;
    }
    return *b;
}
/* the output buffer grows and keeps what is in it */
static uint8_t *tg_out(tg_plan *p, long n) {
    if (p->on + n > p->ocap) {
        long c = p->ocap ? p->ocap : 65536;
        while (c < p->on + n)
            c *= 2;
        uint8_t *q = (uint8_t *)tg_alloc((size_t)c);
        if (!q)
            return 0;
        if (p->on)
            memcpy(q, p->o, (size_t)p->on);
        p->o = q;
        p->ocap = c;
    }
    uint8_t *r = p->o + p->on;
    p->on += n;
    return r;
}
static int tg_outb(tg_plan *p, const void *b, long n) {
    uint8_t *q = tg_out(p, n);
    if (!q)
        return TG_EBIG;
    if (n)
        memcpy(q, b, (size_t)n);
    return TG_OK;
}
/* UTF-8 */
static int tg_u8get(const char **s) {
    const uint8_t *p = (const uint8_t *)*s;
    int c = p[0];
    if (!c)
        return 0;
    if (c < 0x80) {
        *s += 1;
        return c;
    }
    int n = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
    if (!n) {
        *s += 1;
        return 0xFFFD;
    }
    int v = c & (0x3F >> n);
    for (int i = 1; i <= n; i++) {
        if ((p[i] & 0xC0) != 0x80) {
            *s += i;
            return 0xFFFD;
        }
        v = v << 6 | (p[i] & 63);
    }
    *s += n + 1;
    return v;
}
static int tg_u8put(char *o, int c) {
    if (c < 0x80) {
        o[0] = (char)c;
        return 1;
    }
    if (c < 0x800) {
        o[0] = (char)(0xC0 | c >> 6);
        o[1] = (char)(0x80 | (c & 63));
        return 2;
    }
    if (c < 0x10000) {
        o[0] = (char)(0xE0 | c >> 12);
        o[1] = (char)(0x80 | (c >> 6 & 63));
        o[2] = (char)(0x80 | (c & 63));
        return 3;
    }
    o[0] = (char)(0xF0 | c >> 18);
    o[1] = (char)(0x80 | (c >> 12 & 63));
    o[2] = (char)(0x80 | (c >> 6 & 63));
    o[3] = (char)(0x80 | (c & 63));
    return 4;
}
/* text in some encoding (ID3: 0 Latin-1, 1 UTF-16 with BOM, 2 UTF-16BE, 3 UTF-8) -> UTF-8
 * value; stops at the first 0 (of several values the first one) */
static void tg_set(char *o, const uint8_t *s, long n, int enc) {
    int k = 0;
    long i = 0;
    int be = enc == 2;
    static char u[TG_LEN * 2];
    if (enc == 3) { /* checked UTF-8: through the decoder */
        long m = 0;
        while (m < n && m < (long)sizeof u - 1 && s[m])
            u[m] = (char)s[m], m++;
        u[m] = 0;
    } else if (enc == 1 && n >= 2 && ((s[0] == 0xFE && s[1] == 0xFF) || (s[0] == 0xFF && s[1] == 0xFE))) {
        be = s[0] == 0xFE;
        i = 2;
    }
    const char *q = u;
    while (k < TG_LEN - 5) {
        int c;
        if (enc == 3)
            c = tg_u8get(&q);
        else if (enc == 1 || enc == 2) {
            if (i + 1 >= n)
                break;
            c = be ? s[i] << 8 | s[i + 1] : s[i + 1] << 8 | s[i];
            i += 2;
            if (c >= 0xD800 && c < 0xDC00 && i + 1 < n) {
                int d = be ? s[i] << 8 | s[i + 1] : s[i + 1] << 8 | s[i];
                if (d >= 0xDC00 && d < 0xE000) {
                    c = 0x10000 + ((c - 0xD800) << 10) + (d - 0xDC00);
                    i += 2;
                }
            }
        } else {
            if (i >= n)
                break;
            c = s[i++];
        }
        if (!c)
            break;
        if (c < 32)
            c = ' ';
        k += tg_u8put(o + k, c);
    }
    o[k] = 0;
    while (k && o[k - 1] == ' ')
        o[--k] = 0;
}
static int tg_latin_ok(const char *s) {
    int c;
    while ((c = tg_u8get(&s)))
        if (c > 255)
            return 0;
    return 1;
}
static long tg_latin(uint8_t *o, const char *s, long max) { /* '?' for what Latin-1 lacks */
    long n = 0;
    int c;
    while ((c = tg_u8get(&s)) && n < max)
        o[n++] = (uint8_t)(c > 255 ? '?' : c);
    return n;
}
/* the value a field gets in the new file */
static const char *tg_val(const tg_vals *v, int f) {
    return v->ch[f] ? v->nv[f] : v->v[f];
}

/* ---------- ID3 genres: "(17)" in old tags means Rock ---------- */
static const char *const tg_genres[80] = {
    "Blues", "Classic Rock", "Country", "Dance", "Disco", "Funk", "Grunge", "Hip-Hop", "Jazz",
    "Metal", "New Age", "Oldies", "Other", "Pop", "R&B", "Rap", "Reggae", "Rock", "Techno",
    "Industrial", "Alternative", "Ska", "Death Metal", "Pranks", "Soundtrack", "Euro-Techno",
    "Ambient", "Trip-Hop", "Vocal", "Jazz+Funk", "Fusion", "Trance", "Classical", "Instrumental",
    "Acid", "House", "Game", "Sound Clip", "Gospel", "Noise", "Alternative Rock", "Bass", "Soul",
    "Punk", "Space", "Meditative", "Instrumental Pop", "Instrumental Rock", "Ethnic", "Gothic",
    "Darkwave", "Techno-Industrial", "Electronic", "Pop-Folk", "Eurodance", "Dream",
    "Southern Rock", "Comedy", "Cult", "Gangsta", "Top 40", "Christian Rap", "Pop/Funk", "Jungle",
    "Native US", "Cabaret", "New Wave", "Psychedelic", "Rave", "Showtunes", "Trailer", "Lo-Fi",
    "Tribal", "Acid Punk", "Acid Jazz", "Polka", "Retro", "Musical", "Rock & Roll", "Hard Rock"};
static void tg_genre_name(char *g) { /* "(17)" or "17" -> "Rock" */
    const char *s = g;
    int par = *s == '(', n = 0, d = 0;
    if (par)
        s++;
    while (*s >= '0' && *s <= '9' && d < 4)
        n = n * 10 + (*s++ - '0'), d++;
    if (!d || (par && *s++ != ')'))
        return;
    if (*s) { /* "(17)Rock": the text after it */
        memmove(g, s, strlen(s) + 1);
        return;
    }
    if (n < 80)
        tg_cpy(g, tg_genres[n]);
}

/* ---------- MP3: ID3v2 at the start, ID3v1 at the end ---------- */
static const char *const tg_id3[3][TG_N] = {{"TT2", "TP1", "TAL", "TCO", "TYE", "TRK"},
                                            {"TIT2", "TPE1", "TALB", "TCON", "TYER", "TRCK"},
                                            {"TIT2", "TPE1", "TALB", "TCON", "TDRC", "TRCK"}};
static int tg_id3_field(int ver, const uint8_t *id) {
    int n = ver == 2 ? 3 : 4;
    for (int f = 0; f < TG_N; f++)
        if (!memcmp(id, tg_id3[ver == 2 ? 0 : ver == 3 ? 1 : 2][f], (size_t)n))
            return f;
    if (ver >= 3 && (!memcmp(id, "TYER", 4) || !memcmp(id, "TDRC", 4)))
        return TG_YEAR; /* the other version's year */
    return -1;
}
static long tg_unsync(uint8_t *b, long n) { /* FF 00 -> FF */
    long k = 0;
    for (long i = 0; i < n; i++) {
        b[k++] = b[i];
        if (b[i] == 0xFF && i + 1 < n && b[i + 1] == 0)
            i++;
    }
    return k;
}
/* walks the frames of the tag in h: calls back with id, frame start, total length, data */
typedef void (*tg_fcb)(tg_plan *p, tg_vals *v, const uint8_t *fr, long flen, const uint8_t *d,
                       long dn, int fl2);
static void tg_frames(tg_plan *p, tg_vals *v, tg_fcb cb) {
    int ver = p->ver, hl = ver == 2 ? 6 : 10;
    long o = 0, n = p->hn;
    if (ver >= 3 && (p->v2flags & 0x40) && n >= 4) /* extended header */
        o = ver == 3 ? 4 + (long)tg_be32(p->h) : tg_ss(p->h);
    while (o + hl <= n && p->h[o]) {
        const uint8_t *f = p->h + o;
        long l = ver == 2   ? (long)f[3] << 16 | f[4] << 8 | f[5]
                 : ver == 3 ? (long)tg_be32(f + 4)
                            : tg_ss(f + 4);
        if (l < 0 || o + hl + l > n)
            break;
        cb(p, v, f, hl + l, f + hl, l, ver == 2 ? 0 : f[9]);
        o += hl + l;
    }
}
static void tg_mp3_read1(tg_plan *p, tg_vals *v, const uint8_t *fr, long flen, const uint8_t *d,
                         long dn, int fl2) {
    (void)flen;
    int f = tg_id3_field(p->ver, fr);
    if (f < 0 || v->ok[f] || dn < 1)
        return;
    if (p->ver == 3 && (fl2 & 0xC0))
        return; /* compressed or encrypted */
    if (p->ver == 4 && (fl2 & 0x0C))
        return;
    static uint8_t t[2048];
    long n = dn > (long)sizeof t ? (long)sizeof t : dn;
    memcpy(t, d, (size_t)n);
    long s = 0;
    if (p->ver == 4 && (fl2 & 0x02))
        n = tg_unsync(t, n);
    if (p->ver == 4 && (fl2 & 0x01))
        s = 4;
    if (s >= n)
        return;
    tg_set(v->v[f], t + s + 1, n - s - 1, t[s] <= 3 ? t[s] : 0);
    if (f == TG_GENRE)
        tg_genre_name(v->v[f]);
    v->ok[f] = 1;
}
static int tg_mp3_load(tg_plan *p, tg_rd rd, void *c, tg_vals *v) {
    uint8_t h[10];
    p->ver = 0;
    p->tag_end = 0;
    if (p->size >= 10 && !tg_get(rd, c, 0, h, 10) && !memcmp(h, "ID3", 3) && h[3] >= 2 &&
        h[3] <= 4 && h[3] != 0xFF) {
        long n = tg_ss(h + 6);
        p->ver = h[3];
        p->v2flags = h[5];
        p->tag_end = 10 + n + (p->ver == 4 && (h[5] & 0x10) ? 10 : 0);
        if (p->peek && 10 + n > p->size)
            n = p->size - 10;
        if (n > TG_MAXH || (!p->peek && p->tag_end > p->size))
            return TG_EBIG;
        if (!tg_room(&p->h, &p->hcap, n + 1) || tg_get(rd, c, 10, p->h, n))
            return TG_EIO;
        p->hn = n;
        if (p->ver < 4 && (h[5] & 0x80))
            p->hn = tg_unsync(p->h, n);
        tg_frames(p, v, tg_mp3_read1);
    }
    p->body_end = p->size;
    p->has_v1 = 0;
    if (!p->peek && p->size - p->tag_end >= 128 && !tg_get(rd, c, p->size - 128, p->v1, 128) &&
        !memcmp(p->v1, "TAG", 3)) {
        p->has_v1 = 1;
        p->body_end = p->size - 128;
        /* what ID3v2 does not have comes from ID3v1, and is written into the new tag too */
        const int off[4] = {3, 33, 63, 93}, len[4] = {30, 30, 30, 4},
                  fld[4] = {TG_TITLE, TG_ARTIST, TG_ALBUM, TG_YEAR};
        for (int i = 0; i < 4; i++)
            if (!v->v[fld[i]][0]) {
                tg_set(v->v[fld[i]], p->v1 + off[i], len[i], 0);
                v->ok[fld[i]] = 1;
            }
        if (!v->v[TG_TRACK][0] && !p->v1[125] && p->v1[126]) {
            char *t = v->v[TG_TRACK];
            int x = p->v1[126];
            if (x >= 100)
                *t++ = (char)('0' + x / 100);
            if (x >= 10)
                *t++ = (char)('0' + x / 10 % 10);
            *t++ = (char)('0' + x % 10);
            *t = 0;
            v->ok[TG_TRACK] = 1;
        }
        if (!v->v[TG_GENRE][0] && p->v1[127] < 80) {
            tg_cpy(v->v[TG_GENRE], tg_genres[p->v1[127]]);
            v->ok[TG_GENRE] = 1;
        }
    }
    for (int f = 0; f < TG_N; f++)
        v->ok[f] = 1; /* a field that is not there is known to be empty */
    return TG_OK;
}
static void tg_mp3_copy1(tg_plan *p, tg_vals *v, const uint8_t *fr, long flen, const uint8_t *d,
                         long dn, int fl2) {
    (void)d;
    (void)dn;
    (void)fl2;
    int f = tg_id3_field(p->ver, fr);
    if (f >= 0 && v->ch[f])
        return; /* written new */
    tg_outb(p, fr, flen);
}
static int tg_frame(tg_plan *p, int ver, const char *id, const char *val) {
    long n = (long)strlen(val);
    if (!n)
        return TG_OK;
    uint8_t *h = tg_out(p, 10);
    if (!h)
        return TG_EBIG;
    long st = p->on;
    memcpy(h, id, 4);
    if (ver == 4) {
        uint8_t e = 3;
        tg_outb(p, &e, 1);
        tg_outb(p, val, n);
    } else if (tg_latin_ok(val)) {
        uint8_t e = 0;
        tg_outb(p, &e, 1);
        uint8_t *q = tg_out(p, n);
        if (!q)
            return TG_EBIG;
        p->on = st + 1 + tg_latin(q, val, n);
    } else {
        uint8_t e[3] = {1, 0xFF, 0xFE};
        tg_outb(p, e, 3);
        const char *s = val;
        int c;
        while ((c = tg_u8get(&s))) {
            uint8_t u[4];
            if (c >= 0x10000) {
                int a = 0xD800 + ((c - 0x10000) >> 10), b = 0xDC00 + ((c - 0x10000) & 0x3FF);
                u[0] = (uint8_t)a, u[1] = (uint8_t)(a >> 8), u[2] = (uint8_t)b,
                u[3] = (uint8_t)(b >> 8);
                tg_outb(p, u, 4);
            } else {
                u[0] = (uint8_t)c, u[1] = (uint8_t)(c >> 8);
                tg_outb(p, u, 2);
            }
        }
    }
    if (!p->o)
        return TG_EBIG;
    long l = p->on - st;
    h = p->o + st - 10; /* the buffer may have moved */
    if (ver == 4)
        h[4] = (uint8_t)(l >> 21 & 127), h[5] = (uint8_t)(l >> 14 & 127),
        h[6] = (uint8_t)(l >> 7 & 127), h[7] = (uint8_t)(l & 127);
    else
        h[4] = (uint8_t)(l >> 24), h[5] = (uint8_t)(l >> 16), h[6] = (uint8_t)(l >> 8),
        h[7] = (uint8_t)l;
    h[8] = h[9] = 0;
    return TG_OK;
}
static int tg_seg_mem(tg_plan *p, long a, long b) { /* bytes a..b of p->o, set at the end */
    if (p->ns >= 48)
        return TG_EFMT;
    tg_seg *s = &p->sg[p->ns++];
    s->a = a;
    s->b = b;
    s->m = (const uint8_t *)1; /* fixed in tg_fix: p->o may still move */
    s->ogg = 0;
    return TG_OK;
}
static int tg_seg_file(tg_plan *p, long a, long b, int ogg) {
    if (b <= a)
        return TG_OK;
    if (p->ns && !p->sg[p->ns - 1].m && p->sg[p->ns - 1].b == a && p->sg[p->ns - 1].ogg == ogg) {
        p->sg[p->ns - 1].b = b;
        return TG_OK;
    }
    if (p->ns >= 48)
        return TG_EFMT;
    tg_seg *s = &p->sg[p->ns++];
    s->a = a;
    s->b = b;
    s->m = 0;
    s->ogg = ogg;
    return TG_OK;
}
static int tg_mp3_make(tg_plan *p, tg_vals *v) {
    int ver = p->ver == 4 ? 4 : 3;
    if (p->ver == 2) /* old 3-letter frames are not copied: all values are written new */
        for (int f = 0; f < TG_N; f++)
            if (!v->ch[f]) {
                tg_cpy(v->nv[f], v->v[f]);
                v->ch[f] = 1;
            }
    if (!p->ver) /* a first tag: values that came from ID3v1 go into it too */
        for (int f = 0; f < TG_N; f++)
            if (!v->ch[f] && v->v[f][0]) {
                tg_cpy(v->nv[f], v->v[f]);
                v->ch[f] = 1;
            }
    uint8_t *h = tg_out(p, 10);
    if (!h)
        return TG_EBIG;
    memcpy(h, "ID3", 3);
    h[3] = (uint8_t)ver;
    h[4] = h[5] = 0;
    if (p->ver >= 3) {
        /* a changed year removes both kinds of year frames */
        tg_frames(p, v, tg_mp3_copy1);
    }
    for (int f = 0; f < TG_N; f++)
        if (v->ch[f] && tg_frame(p, ver, tg_id3[ver == 3 ? 1 : 2][f], v->nv[f]))
            return TG_EBIG;
    long pad = 2048;
    uint8_t *z = tg_out(p, pad);
    if (!z)
        return TG_EBIG;
    memset(z, 0, (size_t)pad);
    long n = p->on - 10;
    if (n >= (1L << 28))
        return TG_EBIG;
    h = p->o;
    h[6] = (uint8_t)(n >> 21 & 127), h[7] = (uint8_t)(n >> 14 & 127), h[8] = (uint8_t)(n >> 7 & 127),
    h[9] = (uint8_t)(n & 127);
    long v1 = p->on;
    if (p->has_v1) { /* ID3v1 gets the new values as far as they fit */
        uint8_t *t = tg_out(p, 128);
        if (!t)
            return TG_EBIG;
        memcpy(t, p->v1, 128);
        const int off[4] = {3, 33, 63, 93}, len[4] = {30, 30, 30, 4},
                  fld[4] = {TG_TITLE, TG_ARTIST, TG_ALBUM, TG_YEAR};
        for (int i = 0; i < 4; i++)
            if (v->ch[fld[i]]) {
                memset(t + off[i], 0, (size_t)len[i]);
                tg_latin(t + off[i], v->nv[fld[i]], len[i]);
            }
        if (v->ch[TG_TRACK]) {
            int x = 0;
            for (const char *s = v->nv[TG_TRACK]; *s >= '0' && *s <= '9' && x < 1000; s++)
                x = x * 10 + *s - '0';
            if (x > 0 && x < 256) {
                t[125] = 0;
                t[126] = (uint8_t)x;
            } else if (!t[125])
                t[126] = 0;
        }
        if (v->ch[TG_GENRE]) {
            t[127] = 255;
            for (int g = 0; g < 80; g++) {
                const char *a = tg_genres[g], *b = v->nv[TG_GENRE];
                while (*a && tg_lc(*a) == tg_lc(*b))
                    a++, b++;
                if (!*a && !*b)
                    t[127] = (uint8_t)g;
            }
        }
    }
    tg_seg_mem(p, 0, v1);
    tg_seg_file(p, p->tag_end, p->body_end, 0);
    if (p->has_v1)
        tg_seg_mem(p, v1, v1 + 128);
    return TG_OK;
}

/* ---------- Vorbis comments: FLAC and OGG ---------- */
static const char *const tg_vc[TG_N] = {"TITLE", "ARTIST", "ALBUM", "GENRE", "DATE", "TRACKNUMBER"};
static int tg_vc_field(const uint8_t *s, long n) {
    for (int f = 0; f < TG_N; f++) {
        long k = (long)strlen(tg_vc[f]);
        if (n > k && s[k] == '=') {
            long i = 0;
            while (i < k && tg_lc(s[i]) == tg_lc(tg_vc[f][i]))
                i++;
            if (i == k)
                return f;
        }
    }
    return -1;
}
/* b: vendor length, vendor, count, comments */
static int tg_vc_read(const uint8_t *b, long n, tg_vals *v) {
    if (n < 8)
        return TG_EFMT;
    long vl = (long)tg_le32(b);
    if (vl < 0 || vl > n - 8)
        return TG_EFMT;
    const uint8_t *q = b + 4 + vl, *e = b + n;
    long cnt = (long)tg_le32(q);
    q += 4;
    for (long i = 0; i < cnt; i++) {
        if (e - q < 4)
            return TG_EFMT;
        long l = (long)tg_le32(q);
        q += 4;
        if (l < 0 || l > e - q)
            return TG_EFMT;
        int f = tg_vc_field(q, l);
        if (f >= 0 && !v->v[f][0]) {
            long k = (long)strlen(tg_vc[f]) + 1;
            tg_set(v->v[f], q + k, l - k, 3);
        }
        q += l;
    }
    for (int f = 0; f < TG_N; f++)
        v->ok[f] = 1;
    return TG_OK;
}
/* the new comment block: old comments that were not changed, then the changed ones */
static int tg_vc_make(tg_plan *p, const uint8_t *b, long n, tg_vals *v) {
    static const char vend[] = "Violyx XZN";
    long vl = 0, cnt = 0;
    const uint8_t *q = 0, *e = b + n;
    if (b && n >= 8) {
        vl = (long)tg_le32(b);
        q = b + 4 + vl;
    }
    if (b && n >= 8 && vl <= n - 8) {
        tg_outb(p, b, 4 + vl);
    } else {
        uint8_t l[4];
        tg_put_le32(l, sizeof vend - 1);
        tg_outb(p, l, 4);
        tg_outb(p, vend, sizeof vend - 1);
        q = 0;
    }
    long cpos = p->on;
    if (!tg_out(p, 4))
        return TG_EBIG;
    if (q) {
        long c0 = (long)tg_le32(q);
        q += 4;
        for (long i = 0; i < c0 && e - q >= 4; i++) {
            long l = (long)tg_le32(q);
            if (l < 0 || l > e - q - 4)
                break;
            int f = tg_vc_field(q + 4, l);
            if (f < 0 || !v->ch[f]) {
                tg_outb(p, q, 4 + l);
                cnt++;
            }
            q += 4 + l;
        }
    }
    for (int f = 0; f < TG_N; f++)
        if (v->ch[f] && v->nv[f][0]) {
            long kl = (long)strlen(tg_vc[f]), l = kl + 1 + (long)strlen(v->nv[f]);
            uint8_t h[4];
            tg_put_le32(h, (uint32_t)l);
            tg_outb(p, h, 4);
            tg_outb(p, tg_vc[f], kl);
            tg_outb(p, "=", 1);
            tg_outb(p, v->nv[f], l - kl - 1);
            cnt++;
        }
    if (!p->o)
        return TG_EBIG;
    tg_put_le32(p->o + cpos, (uint32_t)cnt);
    return TG_OK;
}

/* ---------- FLAC ---------- */
static int tg_flac_load(tg_plan *p, tg_rd rd, void *c, tg_vals *v) {
    uint8_t h[10];
    long o = 0;
    if (tg_get(rd, c, 0, h, 10))
        return TG_EIO;
    if (!memcmp(h, "ID3", 3)) /* an ID3 tag before it: kept as it is */
        o = 10 + tg_ss(h + 6) + ((h[5] & 0x10) ? 10 : 0);
    p->fl_base = o;
    if (o + 8 > p->size || tg_get(rd, c, o, h, 4) || memcmp(h, "fLaC", 4))
        return TG_EFMT;
    long e = o + 4;
    for (int b = 0; b < 1024; b++) { /* find the end of the metadata */
        if (e + 4 > p->size || tg_get(rd, c, e, h, 4))
            return TG_EFMT;
        long l = (long)h[1] << 16 | h[2] << 8 | h[3];
        e += 4 + l;
        if (p->peek && e > p->size) {
            e = p->size;
            break;
        }
        if (e > p->size || e - o > TG_MAXH)
            return TG_EBIG;
        if (h[0] & 0x80)
            break;
    }
    p->tag_end = e;
    long n = e - o;
    if (!tg_room(&p->h, &p->hcap, n) || tg_get(rd, c, o, p->h, n))
        return TG_EIO;
    p->hn = n;
    for (long q = 4; q + 4 <= n;) {
        long l = (long)p->h[q + 1] << 16 | p->h[q + 2] << 8 | p->h[q + 3];
        if (q + 4 + l > n)
            break;
        if ((p->h[q] & 0x7F) == 4)
            return tg_vc_read(p->h + q + 4, l, v);
        if (p->h[q] & 0x80)
            break;
        q += 4 + l;
    }
    for (int f = 0; f < TG_N; f++)
        v->ok[f] = 1;
    return TG_OK;
}
static int tg_flac_make(tg_plan *p, tg_vals *v) {
    const uint8_t *vc = 0;
    long vcn = 0;
    if (!tg_outb(p, "fLaC", 4) && p->hn < 8)
        return TG_EFMT;
    int first = 1;
    for (long q = 4; q + 4 <= p->hn;) {
        int t = p->h[q] & 0x7F, last = p->h[q] & 0x80;
        long l = (long)p->h[q + 1] << 16 | p->h[q + 2] << 8 | p->h[q + 3];
        if (q + 4 + l > p->hn)
            return TG_EFMT;
        if (t == 4 && !vc) {
            vc = p->h + q + 4;
            vcn = l;
        }
        if (t != 4 && t != 1) {
            long at = p->on;
            if (tg_outb(p, p->h + q, 4 + l))
                return TG_EBIG;
            p->o[at] &= 0x7F;
        }
        if (first && t != 0)
            return TG_EFMT; /* STREAMINFO must be first */
        if (first) { /* the comments right after STREAMINFO */
            first = 0;
            if (!vc) { /* look ahead for the old comment block */
                for (long r = q + 4 + l; r + 4 <= p->hn;) {
                    long m = (long)p->h[r + 1] << 16 | p->h[r + 2] << 8 | p->h[r + 3];
                    if ((p->h[r] & 0x7F) == 4) {
                        vc = p->h + r + 4;
                        vcn = m;
                        break;
                    }
                    if (p->h[r] & 0x80)
                        break;
                    r += 4 + m;
                }
            }
            long at = p->on;
            if (!tg_out(p, 4) || tg_vc_make(p, vc, vcn, v))
                return TG_EBIG;
            long m = p->on - at - 4;
            if (m >= (1L << 24))
                return TG_EBIG;
            p->o[at] = 4;
            p->o[at + 1] = (uint8_t)(m >> 16), p->o[at + 2] = (uint8_t)(m >> 8),
                      p->o[at + 3] = (uint8_t)m;
        }
        if (last)
            break;
        q += 4 + l;
    }
    long pad = 4096; /* room for the next change */
    uint8_t *z = tg_out(p, 4 + pad);
    if (!z)
        return TG_EBIG;
    memset(z, 0, (size_t)(4 + pad));
    z[0] = 0x80 | 1;
    z[1] = (uint8_t)(pad >> 16), z[2] = (uint8_t)(pad >> 8), z[3] = (uint8_t)pad;
    tg_seg_file(p, 0, p->fl_base, 0);
    tg_seg_mem(p, 0, p->on);
    tg_seg_file(p, p->tag_end, p->size, 0);
    return TG_OK;
}

/* ---------- OGG Vorbis ---------- */
static uint32_t tg_crc_t[256];
static uint32_t tg_ogg_crc(const uint8_t *b, long n) {
    if (!tg_crc_t[1])
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t r = i << 24;
            for (int k = 0; k < 8; k++)
                r = r & 0x80000000u ? r << 1 ^ 0x04C11DB7u : r << 1;
            tg_crc_t[i] = r;
        }
    uint32_t c = 0;
    for (long i = 0; i < n; i++)
        c = c << 8 ^ tg_crc_t[(c >> 24 ^ b[i]) & 255];
    return c;
}
static long tg_page_len(const uint8_t *b, long n) { /* 0: not complete, -1: not a page */
    if (n < 27)
        return 0;
    if (memcmp(b, "OggS", 4) || b[4])
        return -1;
    if (n < 27 + b[26])
        return 0;
    long l = 27 + b[26];
    for (int i = 0; i < b[26]; i++)
        l += b[27 + i];
    return n < l ? 0 : l;
}
static int tg_ogg_load(tg_plan *p, tg_rd rd, void *c, tg_vals *v) {
    long have = 0, o = 0, pn = 0;
    int pk = 0; /* packets done */
    p->og_cn = p->og_sn = 0;
    if (!tg_room(&p->pk, &p->pkcap, 1 << 16))
        return TG_EBIG;
    long pkn = 0;
    for (;;) {
        long l = have > o ? tg_page_len(p->h + o, have - o) : 0;
        if (l < 0)
            return TG_EFMT;
        if (!l) { /* more of the file */
            long want = have + 65536 > p->size ? p->size - have : 65536;
            if (want <= 0 || have + want > TG_MAXH)
                return TG_EFMT;
            if (have + want > p->hcap) {
                uint8_t *old = p->h;
                long oc = p->hcap;
                p->hcap = 0;
                if (!tg_room(&p->h, &p->hcap, have + want))
                    return TG_EBIG;
                if (oc && have)
                    memcpy(p->h, old, (size_t)have);
            }
            if (tg_get(rd, c, have, p->h + have, want))
                return TG_EIO;
            have += want;
            continue;
        }
        const uint8_t *g = p->h + o;
        uint32_t ser = tg_le32(g + 14), seq = tg_le32(g + 18);
        if (!pn) {
            if (!(g[5] & 2))
                return TG_EFMT;
            p->og_serial = ser;
        } else if (ser != p->og_serial)
            return TG_EFMT; /* another stream in between: not for us */
        long d = o + 27 + g[26];
        for (int i = 0; i < g[26]; i++) {
            int s = g[27 + i];
            if (pkn + s > p->pkcap) {
                uint8_t *old = p->pk;
                long oc = p->pkcap;
                p->pkcap = 0;
                if (!tg_room(&p->pk, &p->pkcap, pkn + s + 65536))
                    return TG_EBIG;
                if (oc)
                    memcpy(p->pk, old, (size_t)pkn);
            }
            memcpy(p->pk + pkn, p->h + d, (size_t)s);
            pkn += s;
            d += s;
            if (s < 255) { /* a packet ends */
                pk++;
                if (pk == 1) {
                    if (pkn < 7 || memcmp(p->pk, "\x01vorbis", 7) || i != g[26] - 1)
                        return TG_EFMT;
                    p->og_p0 = o + l;
                    pkn = 0;
                } else if (pk == 2) {
                    p->og_cn = pkn;
                } else if (pk == 3) {
                    p->og_c = 0;
                    p->og_s = p->og_cn;
                    p->og_sn = pkn - p->og_cn;
                    if (i != g[26] - 1)
                        return TG_EFMT; /* the setup header ends its page */
                    p->og_end = o + l;
                    p->og_next = seq + 1;
                    p->hn = have;
                    if (p->og_cn < 7 + 9 || memcmp(p->pk, "\x03vorbis", 7))
                        return TG_EFMT;
                    return tg_vc_read(p->pk + 7, p->og_cn - 7, v);
                }
            }
        }
        o += l;
        pn++;
        if (pn > 4096)
            return TG_EFMT;
    }
}
/* two packets -> pages, numbered from *seq on */
static int tg_ogg_pages(tg_plan *p, const uint8_t *a, long an, const uint8_t *b, long bn,
                        uint32_t *seq) {
    long nl = an / 255 + 1 + bn / 255 + 1, li = 0, pos = 0;
    int cont = 0;
    while (li < nl) {
        int ns = nl - li > 255 ? 255 : (int)(nl - li);
        long at = p->on, body = 0;
        uint8_t *h = tg_out(p, 27 + ns);
        if (!h)
            return TG_EBIG;
        memset(h, 0, 27);
        memcpy(h, "OggS", 4);
        h[5] = (uint8_t)(cont ? 1 : 0);
        h[26] = (uint8_t)ns;
        tg_put_le32(h + 14, p->og_serial);
        tg_put_le32(h + 18, (*seq)++);
        int ended = 0, last = 255;
        for (int i = 0; i < ns; i++, li++) {
            /* lacing value li: packet a has an/255+1 of them, then packet b */
            long ia = an / 255 + 1;
            long r = li < ia ? (li == ia - 1 ? an % 255 : 255) : (li - ia == bn / 255 ? bn % 255 : 255);
            p->o[at + 27 + i] = (uint8_t)r;
            body += r;
            last = (int)r;
            if (r < 255)
                ended = 1;
        }
        cont = last == 255;
        uint64_t gp = ended ? 0 : ~(uint64_t)0;
        for (int i = 0; i < 8; i++)
            p->o[at + 6 + i] = (uint8_t)(gp >> (8 * i));
        if (!tg_out(p, body))
            return TG_EBIG;
        for (long d = p->on - body; d < p->on; d++, pos++)
            p->o[d] = pos < an ? a[pos] : b[pos - an];
        uint8_t *pg = p->o + at;
        tg_put_le32(pg + 22, tg_ogg_crc(pg, p->on - at));
    }
    return TG_OK;
}
static int tg_ogg_make(tg_plan *p, tg_vals *v) {
    if (tg_outb(p, p->h, p->og_p0))
        return TG_EBIG;
    long cs = p->on;
    if (tg_outb(p, "\x03vorbis", 7) || tg_vc_make(p, p->pk + 7, p->og_cn - 7, v) ||
        tg_outb(p, "\x01", 1))
        return TG_EBIG;
    long cn = p->on - cs;
    /* the comment packet sits at the end of o for now: copy it out, then make the pages */
    uint8_t *cp = tg_room(&p->cp, &p->cpcap, cn);
    if (!cp)
        return TG_EBIG;
    memcpy(cp, p->o + cs, (size_t)cn);
    p->on = cs;
    uint32_t seq = 1;
    if (tg_ogg_pages(p, cp, cn, p->pk + p->og_s, p->og_sn, &seq))
        return TG_EBIG;
    p->og_next = seq - p->og_next; /* from here on: how much later page numbers move */
    tg_seg_mem(p, 0, p->on);
    tg_seg_file(p, p->og_end, p->size, p->og_next != 0);
    return TG_OK;
}

/* ---------- WAV ---------- */
static const char *const tg_wi[TG_N] = {"INAM", "IART", "IPRD", "IGNR", "ICRD", "ITRK"};
/* WAV text is Latin-1 in old files and UTF-8 in newer ones */
static int tg_is_u8(const uint8_t *s, long n) {
    int multi = 0;
    for (long i = 0; i < n && s[i];) {
        int c = s[i], m = c < 0x80 ? 0 : (c & 0xE0) == 0xC0 ? 1 : (c & 0xF0) == 0xE0 ? 2 : (c & 0xF8) == 0xF0 ? 3 : -1;
        if (m < 0)
            return 0;
        for (int k = 1; k <= m; k++)
            if (i + k >= n || (s[i + k] & 0xC0) != 0x80)
                return 0;
        multi |= m > 0;
        i += m + 1;
    }
    return multi;
}
static int tg_wfield(const uint8_t *id) {
    for (int f = 0; f < TG_N; f++)
        if (!memcmp(id, tg_wi[f], 4))
            return f;
    return !memcmp(id, "IPRT", 4) ? TG_TRACK : -1; /* the track, as some programs write it */
}
static int tg_wav_load(tg_plan *p, tg_rd rd, void *c, tg_vals *v) {
    uint8_t h[12];
    if (p->size < 12 || tg_get(rd, c, 0, h, 12) || memcmp(h, "RIFF", 4) || memcmp(h + 8, "WAVE", 4))
        return TG_EFMT;
    long o = 12;
    p->nch = 0;
    p->wav_data = -1;
    p->info_off = -1;
    p->hn = 0;
    while (o + 8 <= p->size) {
        if (p->nch >= 64 || tg_get(rd, c, o, h, 12 <= p->size - o ? 12 : 8))
            return TG_EFMT;
        long l = (long)tg_le32(h + 4);
        long t = 8 + l + (l & 1);
        if (o + t > p->size)
            t = p->size - o; /* the last chunk may be cut short */
        int k = p->nch++;
        memcpy(p->ch[k].id, h, 4);
        p->ch[k].off = o;
        p->ch[k].len = t;
        p->ch[k].info = !memcmp(h, "LIST", 4) && l >= 4 && !memcmp(h + 8, "INFO", 4);
        if (!memcmp(h, "data", 4) && p->wav_data < 0)
            p->wav_data = k;
        if (p->ch[k].info && p->info_off < 0 && l <= (1 << 20)) {
            if (!tg_room(&p->h, &p->hcap, l) || tg_get(rd, c, o + 8, p->h, l))
                return TG_EIO;
            p->hn = l;
            p->info_off = 4;
            for (long q = 4; q + 8 <= l;) {
                long sl = (long)tg_le32(p->h + q + 4);
                if (sl < 0 || q + 8 + sl > l)
                    break;
                int f = tg_wfield(p->h + q);
                if (f >= 0 && !v->v[f][0])
                    tg_set(v->v[f], p->h + q + 8, sl, tg_is_u8(p->h + q + 8, sl) ? 3 : 0);
                q += 8 + sl + (sl & 1);
            }
        }
        o += t;
    }
    if (p->wav_data < 0)
        return TG_EFMT;
    for (int f = 0; f < TG_N; f++)
        v->ok[f] = 1;
    return TG_OK;
}
static int tg_wav_make(tg_plan *p, tg_vals *v) {
    if (tg_outb(p, "RIFF\0\0\0\0WAVE", 12))
        return TG_EBIG;
    tg_seg_mem(p, 0, 12);
    /* the new INFO list: the other entries of the old one, then the values */
    long is = p->on;
    if (tg_outb(p, "LIST\0\0\0\0INFO", 12))
        return TG_EBIG;
    if (p->info_off >= 0)
        for (long q = 4; q + 8 <= p->hn;) {
            long sl = (long)tg_le32(p->h + q + 4);
            if (sl < 0 || q + 8 + sl > p->hn)
                break;
            int f = tg_wfield(p->h + q);
            if (f < 0)
                tg_outb(p, p->h + q, 8 + sl + (sl & 1));
            q += 8 + sl + (sl & 1);
        }
    int any = 0;
    for (int f = 0; f < TG_N; f++) {
        const char *s = tg_val(v, f);
        long n = (long)strlen(s);
        if (!n)
            continue;
        any = 1;
        for (int twice = 0; twice < (f == TG_TRACK ? 2 : 1); twice++) {
            tg_outb(p, twice ? "IPRT" : tg_wi[f], 4); /* the track under both names */
            long at = p->on;
            uint8_t *q = tg_out(p, 4 + n + 2);
            if (!q)
                return TG_EBIG;
            long k = n; /* UTF-8, as newer programs write it (and read it back) */
            memcpy(q + 4, s, (size_t)n);
            q[4 + k] = 0; /* with its 0, like other programs write it */
            k++;
            tg_put_le32(q, (uint32_t)k);
            p->on = at + 4 + k + (k & 1);
            if (k & 1)
                p->o[p->on - 1] = 0;
        }
    }
    if (!p->o)
        return TG_EBIG;
    long il = p->on - is;
    tg_put_le32(p->o + is + 4, (uint32_t)(il - 8));
    /* chunks before data, the INFO list, then data and the rest; old INFO lists go */
    for (int k = 0; k < p->nch; k++) {
        if (k == p->wav_data && any)
            tg_seg_mem(p, is, p->on);
        if (!p->ch[k].info)
            tg_seg_file(p, p->ch[k].off, p->ch[k].off + p->ch[k].len, 0);
    }
    return TG_OK;
}

/* ---------- for the caller ---------- */
static int tg_kind(const char *path) {
    const char *e = 0;
    for (const char *s = path; *s; s++)
        if (*s == '.')
            e = s + 1;
    if (!e)
        return TGF_NONE;
    char x[6] = {0};
    for (int i = 0; i < 5 && e[i]; i++)
        x[i] = (char)tg_lc(e[i]);
    if (!strcmp(x, "mp3") || !strcmp(x, "mp2"))
        return TGF_MP3;
    if (!strcmp(x, "flac"))
        return TGF_FLAC;
    if (!strcmp(x, "ogg") || !strcmp(x, "oga"))
        return TGF_OGG;
    if (!strcmp(x, "wav"))
        return TGF_WAV;
    return TGF_NONE;
}
static int tg_load_(tg_plan *p, int peek, int fmt, long size, tg_rd rd, void *c, tg_vals *v) {
    memset(v, 0, sizeof *v);
    p->peek = peek;
    p->fmt = fmt;
    p->size = size;
    p->hn = 0;
    switch (fmt) {
        case TGF_MP3:
            return tg_mp3_load(p, rd, c, v);
        case TGF_FLAC:
            return tg_flac_load(p, rd, c, v);
        case TGF_OGG:
            return tg_ogg_load(p, rd, c, v);
        case TGF_WAV:
            return tg_wav_load(p, rd, c, v);
    }
    return TG_EFMT;
}
/* reads the tags of a file of size bytes */
static int tg_load(tg_plan *p, int fmt, long size, tg_rd rd, void *c, tg_vals *v) {
    return tg_load_(p, 0, fmt, size, rd, c, v);
}
/* the tags from the first n bytes of a file, only for showing them: a plan from here is never
 * used for writing */
typedef struct {
    const uint8_t *b;
    long n;
} tg_mem;
static long tg_rdmem(void *c, void *o, long off, long k) {
    tg_mem *m = (tg_mem *)c;
    if (off < 0 || off >= m->n)
        return 0;
    if (k > m->n - off)
        k = m->n - off;
    memcpy(o, m->b + off, (size_t)k);
    return k;
}
static int tg_peek(tg_plan *p, int fmt, const uint8_t *b, long n, tg_vals *v) {
    tg_mem m = {b, n};
    int r = tg_load_(p, 1, fmt, n, tg_rdmem, &m, v);
    p->peek = 0;
    p->fmt = TGF_NONE; /* so tg_make refuses it */
    return r;
}
/* works out the new file; then tg_step copies it */
static int tg_make(tg_plan *p, tg_vals *v) {
    p->on = 0;
    p->ns = 0;
    int r = TG_EFMT;
    switch (p->fmt) {
        case TGF_MP3:
            r = tg_mp3_make(p, v);
            break;
        case TGF_FLAC:
            r = tg_flac_make(p, v);
            break;
        case TGF_OGG:
            r = tg_ogg_make(p, v);
            break;
        case TGF_WAV:
            r = tg_wav_make(p, v);
            break;
    }
    if (r)
        return r;
    p->total = 0;
    for (int i = 0; i < p->ns; i++) {
        if (p->sg[i].m)
            p->sg[i].m = p->o + p->sg[i].a;
        p->total += p->sg[i].b - p->sg[i].a;
    }
    if (p->fmt == TGF_WAV) {
        if (p->total - 8 > 0xFFFFFFFFL)
            return TG_EBIG;
        tg_put_le32(p->o + 4, (uint32_t)(p->total - 8));
    }
    p->si = 0;
    p->sp = 0;
    p->done = 0;
    p->cbn = 0;
    p->first = 1;
    return TG_OK;
}
static int tg_emit(tg_plan *p, tg_wr wr, void *c, const uint8_t *b, long n) {
    while (n > 0) {
        long k = n > TG_CHUNK ? TG_CHUNK : n;
        if (wr(c, b, k, p->first))
            return TG_EIO;
        p->first = 0;
        p->done += k;
        b += k;
        n -= k;
    }
    return TG_OK;
}
/* copies the next part; 1 = the new file is complete, 0 = more to do, < 0 error */
static int tg_step(tg_plan *p, tg_rd rd, void *rc, tg_wr wr, void *wc) {
    if (!tg_room(&p->cb, &p->cbcap, TG_CHUNK + 70000))
        return TG_EBIG;
    if (p->si >= p->ns)
        return p->done == p->total ? 1 : TG_EIO;
    tg_seg *s = &p->sg[p->si];
    if (s->m) {
        long n = s->b - s->a - p->sp;
        if (n > TG_CHUNK)
            n = TG_CHUNK;
        if (tg_emit(p, wr, wc, s->m + p->sp, n))
            return TG_EIO;
        p->sp += n;
    } else {
        long n = s->b - s->a - p->sp;
        if (n > TG_CHUNK)
            n = TG_CHUNK;
        if (n > 0 && tg_get(rd, rc, s->a + p->sp, p->cb + p->cbn, n))
            return TG_EIO;
        p->sp += n;
        p->cbn += n;
        int end = p->sp >= s->b - s->a;
        long o = 0;
        if (s->ogg) { /* new page numbers for our stream */
            while (o < p->cbn) {
                long l = tg_page_len(p->cb + o, p->cbn - o);
                if (l < 0) { /* not a page here: up to the next one as it is */
                    long q = o + 1;
                    while (q + 4 <= p->cbn && memcmp(p->cb + q, "OggS", 4))
                        q++;
                    if (q + 4 > p->cbn && !end) {
                        o = q;
                        break;
                    }
                    o = q + 4 > p->cbn ? p->cbn : q;
                    continue;
                }
                if (!l)
                    break;
                uint8_t *g = p->cb + o;
                if (tg_le32(g + 14) == p->og_serial) {
                    tg_put_le32(g + 18, tg_le32(g + 18) + p->og_next);
                    g[22] = g[23] = g[24] = g[25] = 0;
                    tg_put_le32(g + 22, tg_ogg_crc(g, l));
                }
                o += l;
            }
            if (end)
                o = p->cbn;
        } else
            o = p->cbn;
        if (tg_emit(p, wr, wc, p->cb, o))
            return TG_EIO;
        memmove(p->cb, p->cb + o, (size_t)(p->cbn - o));
        p->cbn -= o;
    }
    if (p->sp >= s->b - s->a && !p->cbn) {
        p->si++;
        p->sp = 0;
    }
    if (p->si >= p->ns)
        return p->done == p->total ? 1 : TG_EIO;
    return 0;
}
