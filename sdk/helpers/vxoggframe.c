/* The Ogg container for Violyx programs (declared in helpers/inc/ogg/ogg.h): bit packing for
 * libvorbis, packets into pages for the encoder, pages back into packets for the players.
 * The page layout follows RFC 3533. Pages are cut the way the reference library cuts them
 * (a page closes after about 4 KB once it holds four packets, or at 255 segments; the first page
 * holds only the first packet), so an encoder writes the same bytes as before.
 * SPDX-License-Identifier: BSD-3-Clause  (c) 2026-2027 Merecete */
#include <ogg/ogg.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------ bit packing */

#define PACK_STEP 256
static const unsigned long low_mask[33] = {
    0x00000000, 0x00000001, 0x00000003, 0x00000007, 0x0000000f, 0x0000001f, 0x0000003f,
    0x0000007f, 0x000000ff, 0x000001ff, 0x000003ff, 0x000007ff, 0x00000fff, 0x00001fff,
    0x00003fff, 0x00007fff, 0x0000ffff, 0x0001ffff, 0x0003ffff, 0x0007ffff, 0x000fffff,
    0x001fffff, 0x003fffff, 0x007fffff, 0x00ffffff, 0x01ffffff, 0x03ffffff, 0x07ffffff,
    0x0fffffff, 0x1fffffff, 0x3fffffff, 0x7fffffff, 0xffffffff};

void oggpack_writeinit(oggpack_buffer *b) {
    memset(b, 0, sizeof *b);
    b->ptr = b->buffer = malloc(PACK_STEP);
    if (!b->buffer)
        return;
    b->buffer[0] = 0;
    b->storage = PACK_STEP;
}
void oggpack_writeclear(oggpack_buffer *b) {
    if (b->buffer)
        free(b->buffer);
    memset(b, 0, sizeof *b);
}
void oggpack_reset(oggpack_buffer *b) {
    if (!b->ptr)
        return;
    b->ptr = b->buffer;
    b->buffer[0] = 0;
    b->endbit = 0;
    b->endbyte = 0;
}
void oggpack_writetrunc(oggpack_buffer *b, long bits) {
    if (!b->ptr)
        return;
    long bytes = bits >> 3;
    b->ptr = b->buffer + bytes;
    b->endbyte = bytes;
    b->endbit = (int)(bits & 7);
    *b->ptr &= (unsigned char)low_mask[b->endbit];
}
/* value goes in from the lowest bit; bytes after the current one are set, not or-ed */
void oggpack_write(oggpack_buffer *b, unsigned long value, int bits) {
    if (bits < 0 || bits > 32) {
        oggpack_writeclear(b);
        return;
    }
    if (!b->ptr)
        return;
    if (b->endbyte >= b->storage - 4) {
        unsigned char *n = realloc(b->buffer, (size_t)(b->storage + PACK_STEP));
        if (!n) {
            oggpack_writeclear(b);
            return;
        }
        b->buffer = n;
        b->storage += PACK_STEP;
        b->ptr = b->buffer + b->endbyte;
    }
    value &= low_mask[bits];
    int e = b->endbit, total = bits + e;
    b->ptr[0] = (unsigned char)(b->ptr[0] | (value << e));
    for (int k = 1; k <= 4 && total >= 8 * k; k++)
        b->ptr[k] = (unsigned char)(8 * k - e >= 32 ? 0 : value >> (8 * k - e));
    b->endbyte += total / 8;
    b->ptr += total / 8;
    b->endbit = total & 7;
}
void oggpack_writealign(oggpack_buffer *b) {
    int bits = 8 - b->endbit;
    if (bits < 8)
        oggpack_write(b, 0, bits);
}
void oggpack_readinit(oggpack_buffer *b, unsigned char *buf, int bytes) {
    memset(b, 0, sizeof *b);
    b->buffer = b->ptr = buf;
    b->storage = bytes;
}
/* are there bits more bits? */
static int pack_room(oggpack_buffer *b, int bits) {
    return b->endbyte + (b->endbit + bits + 7) / 8 <= b->storage;
}
long oggpack_look(oggpack_buffer *b, int bits) {
    if (bits < 0 || bits > 32 || !b->ptr || !pack_room(b, bits))
        return -1;
    if (!bits)
        return 0;
    int e = b->endbit, need = (e + bits + 7) / 8;
    unsigned long long v = 0;
    for (int k = 0; k < need; k++)
        v |= (unsigned long long)b->ptr[k] << (8 * k);
    return (long)((v >> e) & low_mask[bits]);
}
long oggpack_look1(oggpack_buffer *b) {
    if (!b->ptr || b->endbyte >= b->storage)
        return -1;
    return (b->ptr[0] >> b->endbit) & 1;
}
static void pack_over(oggpack_buffer *b) {
    b->ptr = NULL;
    b->endbyte = b->storage;
    b->endbit = 1;
}
void oggpack_adv(oggpack_buffer *b, int bits) {
    if (!b->ptr || bits < 0 || !pack_room(b, bits)) {
        pack_over(b);
        return;
    }
    bits += b->endbit;
    b->ptr += bits / 8;
    b->endbyte += bits / 8;
    b->endbit = bits & 7;
}
void oggpack_adv1(oggpack_buffer *b) {
    oggpack_adv(b, 1);
}
long oggpack_read(oggpack_buffer *b, int bits) {
    long v = oggpack_look(b, bits);
    if (v < 0) {
        pack_over(b);
        return -1;
    }
    oggpack_adv(b, bits);
    return v;
}
long oggpack_read1(oggpack_buffer *b) {
    return oggpack_read(b, 1);
}
long oggpack_bytes(oggpack_buffer *b) {
    return b->endbyte + (b->endbit + 7) / 8;
}
long oggpack_bits(oggpack_buffer *b) {
    return b->endbyte * 8 + b->endbit;
}
unsigned char *oggpack_get_buffer(oggpack_buffer *b) {
    return b->buffer;
}

/* ------------------------------------------------------------ page headers */

static uint32_t crc_table[256];
static void crc_init(void) {
    if (crc_table[1])
        return;
    for (uint32_t i = 0; i < 256; i++) {
        uint32_t r = i << 24;
        for (int k = 0; k < 8; k++)
            r = r & 0x80000000u ? (r << 1) ^ 0x04c11db7u : r << 1;
        crc_table[i] = r;
    }
}
static uint32_t crc_add(uint32_t c, const unsigned char *p, long n) {
    for (long i = 0; i < n; i++)
        c = (c << 8) ^ crc_table[((c >> 24) ^ p[i]) & 255];
    return c;
}
void ogg_page_checksum_set(ogg_page *og) {
    if (!og)
        return;
    crc_init();
    memset(og->header + 22, 0, 4);
    uint32_t c = crc_add(0, og->header, og->header_len);
    c = crc_add(c, og->body, og->body_len);
    for (int i = 0; i < 4; i++)
        og->header[22 + i] = (unsigned char)(c >> (8 * i));
}
int ogg_page_version(const ogg_page *og) {
    return og->header[4];
}
int ogg_page_continued(const ogg_page *og) {
    return og->header[5] & 1;
}
int ogg_page_bos(const ogg_page *og) {
    return og->header[5] & 2;
}
int ogg_page_eos(const ogg_page *og) {
    return og->header[5] & 4;
}
ogg_int64_t ogg_page_granulepos(const ogg_page *og) {
    uint64_t g = 0;
    for (int i = 7; i >= 0; i--)
        g = g << 8 | og->header[6 + i];
    return (ogg_int64_t)g;
}
static uint32_t le32(const unsigned char *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}
int ogg_page_serialno(const ogg_page *og) {
    return (int)le32(og->header + 14);
}
long ogg_page_pageno(const ogg_page *og) {
    return (long)le32(og->header + 18);
}
int ogg_page_packets(const ogg_page *og) {
    int n = og->header[26], k = 0;
    for (int i = 0; i < n; i++)
        if (og->header[27 + i] < 255)
            k++;
    return k;
}
void ogg_packet_clear(ogg_packet *op) {
    free(op->packet);
    memset(op, 0, sizeof *op);
}

/* ------------------------------------------------------------ logical streams */

int ogg_stream_init(ogg_stream_state *os, int serialno) {
    if (!os)
        return -1;
    memset(os, 0, sizeof *os);
    os->body_cap = 16 * 1024;
    os->lace_cap = 1024;
    os->body = malloc((size_t)os->body_cap);
    os->lace = malloc((size_t)os->lace_cap * sizeof *os->lace);
    os->gran = malloc((size_t)os->lace_cap * sizeof *os->gran);
    if (!os->body || !os->lace || !os->gran) {
        ogg_stream_clear(os);
        return -1;
    }
    os->serialno = serialno;
    os->pageno = -1; /* numbered from 0 when writing; no gap before the first page read */
    return 0;
}
int ogg_stream_clear(ogg_stream_state *os) {
    if (os) {
        free(os->body);
        free(os->lace);
        free(os->gran);
        memset(os, 0, sizeof *os);
    }
    return 0;
}
int ogg_stream_reset(ogg_stream_state *os) {
    if (!os || !os->body)
        return -1;
    os->body_fill = os->body_out = 0;
    os->lace_fill = os->lace_whole = os->lace_out = 0;
    os->e_o_s = os->b_o_s = 0;
    os->pageno = -1;
    os->packetno = 0;
    os->granulepos = 0;
    return 0;
}
int ogg_stream_eos(ogg_stream_state *os) {
    return os && os->body ? os->e_o_s : 1;
}
static int body_room(ogg_stream_state *os, long more) {
    if (os->body_fill + more <= os->body_cap)
        return 1;
    long cap = os->body_fill + more + 1024;
    unsigned char *n = realloc(os->body, (size_t)cap);
    if (!n) {
        ogg_stream_clear(os);
        return 0;
    }
    os->body = n;
    os->body_cap = cap;
    return 1;
}
static int lace_room(ogg_stream_state *os, long more) {
    if (os->lace_fill + more < os->lace_cap)
        return 1;
    long cap = os->lace_fill + more + 32;
    int *l = realloc(os->lace, (size_t)cap * sizeof *l);
    if (!l) {
        ogg_stream_clear(os);
        return 0;
    }
    os->lace = l;
    ogg_int64_t *g = realloc(os->gran, (size_t)cap * sizeof *g);
    if (!g) {
        ogg_stream_clear(os);
        return 0;
    }
    os->gran = g;
    os->lace_cap = cap;
    return 1;
}
/* drop what earlier calls handed out */
static void drop_body_out(ogg_stream_state *os) {
    if (os->body_out) {
        os->body_fill -= os->body_out;
        if (os->body_fill)
            memmove(os->body, os->body + os->body_out, (size_t)os->body_fill);
        os->body_out = 0;
    }
}

int ogg_stream_packetin(ogg_stream_state *os, ogg_packet *op) {
    if (!os || !os->body)
        return -1;
    long bytes = op->bytes, segs = bytes / 255 + 1;
    drop_body_out(os);
    if (!body_room(os, bytes) || !lace_room(os, segs))
        return -1;
    memcpy(os->body + os->body_fill, op->packet, (size_t)bytes);
    os->body_fill += bytes;
    long i;
    for (i = 0; i < segs - 1; i++) {
        os->lace[os->lace_fill + i] = 255;
        os->gran[os->lace_fill + i] = os->granulepos;
    }
    os->lace[os->lace_fill + i] = (int)(bytes % 255);
    os->granulepos = os->gran[os->lace_fill + i] = op->granulepos;
    os->lace[os->lace_fill] |= 0x100;
    os->lace_fill += segs;
    os->packetno++;
    if (op->e_o_s)
        os->e_o_s = 1;
    return 0;
}

/* one page from the waiting segments: force makes one even if it is small */
static int make_page(ogg_stream_state *os, ogg_page *og, int force, long fill) {
    long most = os->lace_fill > 255 ? 255 : os->lace_fill;
    if (!most)
        return 0;
    long n = 0;
    ogg_int64_t gran = -1;
    if (!os->b_o_s) {
        /* the first page: only the first packet */
        gran = 0;
        for (n = 0; n < most; n++)
            if ((os->lace[n] & 255) < 255) {
                n++;
                break;
            }
    } else {
        long acc = 0;
        int done = 0, just = 0;
        for (n = 0; n < most; n++) {
            if (acc > fill && just >= 4) {
                force = 1;
                break;
            }
            acc += os->lace[n] & 255;
            if ((os->lace[n] & 255) < 255) {
                gran = os->gran[n];
                just = ++done;
            } else
                just = 0;
        }
        if (n == 255)
            force = 1;
    }
    if (!force)
        return 0;
    unsigned char *h = os->header;
    memcpy(h, "OggS", 4);
    h[4] = 0;
    h[5] = 0;
    if (!(os->lace[0] & 0x100))
        h[5] |= 1; /* goes on from the last page */
    if (!os->b_o_s)
        h[5] |= 2;
    if (os->e_o_s && os->lace_fill == n)
        h[5] |= 4;
    os->b_o_s = 1;
    uint64_t g = (uint64_t)gran;
    for (int i = 0; i < 8; i++, g >>= 8)
        h[6 + i] = (unsigned char)g;
    uint32_t s = (uint32_t)os->serialno;
    if (os->pageno == -1)
        os->pageno = 0;
    uint32_t pn = (uint32_t)os->pageno++;
    for (int i = 0; i < 4; i++) {
        h[14 + i] = (unsigned char)(s >> (8 * i));
        h[18 + i] = (unsigned char)(pn >> (8 * i));
        h[22 + i] = 0;
    }
    h[26] = (unsigned char)n;
    long bytes = 0;
    for (long i = 0; i < n; i++)
        bytes += h[27 + i] = (unsigned char)(os->lace[i] & 255);
    og->header = h;
    og->header_len = 27 + n;
    og->body = os->body + os->body_out;
    og->body_len = bytes;
    os->lace_fill -= n;
    memmove(os->lace, os->lace + n, (size_t)os->lace_fill * sizeof *os->lace);
    memmove(os->gran, os->gran + n, (size_t)os->lace_fill * sizeof *os->gran);
    os->body_out += bytes;
    ogg_page_checksum_set(og);
    return 1;
}
int ogg_stream_pageout(ogg_stream_state *os, ogg_page *og) {
    if (!os || !os->body)
        return 0;
    int force = (os->e_o_s && os->lace_fill) || (os->lace_fill && !os->b_o_s);
    return make_page(os, og, force, 4096);
}
int ogg_stream_flush(ogg_stream_state *os, ogg_page *og) {
    if (!os || !os->body)
        return 0;
    return make_page(os, og, 1, 4096);
}

/* ------------------------------------------------------------ reading */

int ogg_sync_init(ogg_sync_state *oy) {
    if (oy)
        memset(oy, 0, sizeof *oy);
    return 0;
}
int ogg_sync_clear(ogg_sync_state *oy) {
    if (oy) {
        free(oy->data);
        memset(oy, 0, sizeof *oy);
    }
    return 0;
}
int ogg_sync_reset(ogg_sync_state *oy) {
    if (!oy)
        return -1;
    oy->fill = oy->out = 0;
    oy->lost = 0;
    oy->head_bytes = oy->body_bytes = 0;
    return 0;
}
char *ogg_sync_buffer(ogg_sync_state *oy, long size) {
    if (oy->out) {
        oy->fill -= oy->out;
        if (oy->fill > 0)
            memmove(oy->data, oy->data + oy->out, (size_t)oy->fill);
        oy->out = 0;
    }
    if (size > oy->cap - oy->fill) {
        long cap = size + oy->fill + 4096;
        unsigned char *n = oy->data ? realloc(oy->data, (size_t)cap) : malloc((size_t)cap);
        if (!n) {
            ogg_sync_clear(oy);
            return NULL;
        }
        oy->data = n;
        oy->cap = cap;
    }
    return (char *)oy->data + oy->fill;
}
int ogg_sync_wrote(ogg_sync_state *oy, long bytes) {
    if (bytes < 0 || oy->fill + bytes > oy->cap)
        return -1;
    oy->fill += bytes;
    return 0;
}
/* > 0: a page of that many bytes; 0: more data needed; < 0: that many bytes skipped */
long ogg_sync_pageseek(ogg_sync_state *oy, ogg_page *og) {
    unsigned char *page = oy->data + oy->out;
    long avail = oy->fill - oy->out;
    if (!oy->data)
        return 0;
    if (!oy->head_bytes) {
        if (avail < 27)
            return 0;
        if (memcmp(page, "OggS", 4))
            goto skip;
        long hb = page[26] + 27;
        if (avail < hb)
            return 0;
        long bb = 0;
        for (int i = 0; i < page[26]; i++)
            bb += page[27 + i];
        oy->head_bytes = hb;
        oy->body_bytes = bb;
    }
    if (oy->head_bytes + oy->body_bytes > avail)
        return 0;
    {
        unsigned char sum[4];
        memcpy(sum, page + 22, 4);
        ogg_page t;
        t.header = page;
        t.header_len = oy->head_bytes;
        t.body = page + oy->head_bytes;
        t.body_len = oy->body_bytes;
        ogg_page_checksum_set(&t);
        if (memcmp(sum, page + 22, 4)) {
            memcpy(page + 22, sum, 4);
            goto skip;
        }
        if (og)
            *og = t;
        long n = oy->head_bytes + oy->body_bytes;
        oy->lost = 0;
        oy->out += n;
        oy->head_bytes = oy->body_bytes = 0;
        return n;
    }
skip:
    oy->head_bytes = oy->body_bytes = 0;
    {
        unsigned char *next = page + 1, *end = oy->data + oy->fill;
        while (next < end && *next != 'O')
            next++;
        oy->out = (long)(next - oy->data);
        return -(long)(next - page);
    }
}
int ogg_sync_pageout(ogg_sync_state *oy, ogg_page *og) {
    for (;;) {
        long r = ogg_sync_pageseek(oy, og);
        if (r > 0)
            return 1;
        if (r == 0)
            return 0;
        if (!oy->lost) {
            oy->lost = 1;
            return -1;
        }
    }
}

int ogg_stream_pagein(ogg_stream_state *os, ogg_page *og) {
    if (!os || !os->body)
        return -1;
    unsigned char *h = og->header, *body = og->body;
    long size = og->body_len;
    int segs = h[26], seg = 0;
    int bos = ogg_page_bos(og), eos = ogg_page_eos(og);
    long pageno = ogg_page_pageno(og);
    /* drop what was handed out */
    drop_body_out(os);
    if (os->lace_out) {
        long r = os->lace_out;
        if (os->lace_fill - r) {
            memmove(os->lace, os->lace + r, (size_t)(os->lace_fill - r) * sizeof *os->lace);
            memmove(os->gran, os->gran + r, (size_t)(os->lace_fill - r) * sizeof *os->gran);
        }
        os->lace_fill -= r;
        os->lace_whole -= r;
        os->lace_out = 0;
    }
    if (ogg_page_serialno(og) != (int)os->serialno || ogg_page_version(og) > 0)
        return -1;
    if (!lace_room(os, segs + 1))
        return -1;
    if (pageno != os->pageno) {
        /* a page is missing: the unfinished packet goes, a gap is noted */
        for (long i = os->lace_whole; i < os->lace_fill; i++)
            os->body_fill -= os->lace[i] & 255;
        os->lace_fill = os->lace_whole;
        if (os->pageno != -1) {
            os->lace[os->lace_fill++] = 0x400;
            os->lace_whole++;
        }
    }
    if (ogg_page_continued(og)) {
        /* nothing to continue: skip the rest of the packet */
        if (os->lace_fill < 1 || (os->lace[os->lace_fill - 1] & 255) < 255 ||
            os->lace[os->lace_fill - 1] == 0x400) {
            bos = 0;
            for (; seg < segs; seg++) {
                int v = h[27 + seg];
                body += v;
                size -= v;
                if (v < 255) {
                    seg++;
                    break;
                }
            }
        }
    }
    if (size > 0) {
        if (!body_room(os, size))
            return -1;
        memcpy(os->body + os->body_fill, body, (size_t)size);
        os->body_fill += size;
    }
    long last = -1;
    for (; seg < segs; seg++) {
        int v = h[27 + seg];
        os->lace[os->lace_fill] = v;
        os->gran[os->lace_fill] = -1;
        if (bos) {
            os->lace[os->lace_fill] |= 0x100;
            bos = 0;
        }
        if (v < 255)
            last = os->lace_fill;
        os->lace_fill++;
        if (v < 255)
            os->lace_whole = os->lace_fill;
    }
    if (last != -1)
        os->gran[last] = ogg_page_granulepos(og);
    if (eos) {
        os->e_o_s = 1;
        if (os->lace_fill > 0)
            os->lace[os->lace_fill - 1] |= 0x200;
    }
    os->pageno = pageno + 1;
    return 0;
}
static int packet_get(ogg_stream_state *os, ogg_packet *op, int adv) {
    if (!os || !os->body)
        return 0;
    long p = os->lace_out;
    if (os->lace_whole <= p)
        return 0;
    if (os->lace[p] & 0x400) {
        if (adv) {
            os->lace_out++;
            os->packetno++;
        }
        return -1;
    }
    int size = os->lace[p] & 255;
    long bytes = size;
    int eos = os->lace[p] & 0x200, bos = os->lace[p] & 0x100;
    while (size == 255) {
        int v = os->lace[++p];
        size = v & 255;
        if (v & 0x200)
            eos = 0x200;
        bytes += size;
    }
    if (op) {
        op->e_o_s = eos;
        op->b_o_s = bos;
        op->packet = os->body + os->body_out;
        op->packetno = os->packetno;
        op->granulepos = os->gran[p];
        op->bytes = bytes;
    }
    if (adv) {
        os->body_out += bytes;
        os->lace_out = p + 1;
        os->packetno++;
    }
    return 1;
}
int ogg_stream_packetout(ogg_stream_state *os, ogg_packet *op) {
    return packet_get(os, op, 1);
}
int ogg_stream_packetpeek(ogg_stream_state *os, ogg_packet *op) {
    return packet_get(os, op, 0);
}
