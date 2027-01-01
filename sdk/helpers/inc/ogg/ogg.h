/* ogg/ogg.h: the Ogg container (RFC 3533) for Violyx programs, with the names libvorbis
 * expects: bit packing (oggpack_*), packets into pages (ogg_stream_packetin, _pageout, _flush),
 * pages back into packets (ogg_sync_*, ogg_stream_pagein, _packetout).
 * Written for Violyx; the code is in sdk/helpers/vxoggframe.c.
 * SPDX-License-Identifier: BSD-3-Clause  (c) 2026-2027 Merecete */
#ifndef VX_OGG_H
#define VX_OGG_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef int16_t ogg_int16_t;
typedef uint16_t ogg_uint16_t;
typedef int32_t ogg_int32_t;
typedef uint32_t ogg_uint32_t;
typedef int64_t ogg_int64_t;
typedef uint64_t ogg_uint64_t;

/* memory for libvorbis */
#define _ogg_malloc  malloc
#define _ogg_calloc  calloc
#define _ogg_realloc realloc
#define _ogg_free    free

/* bits, lowest first. buffer and storage are read by libvorbis directly */
typedef struct {
    long endbyte;
    int endbit;
    unsigned char *buffer;
    unsigned char *ptr;
    long storage;
} oggpack_buffer;

typedef struct {
    unsigned char *header;
    long header_len;
    unsigned char *body;
    long body_len;
} ogg_page;

typedef struct {
    unsigned char *packet;
    long bytes;
    long b_o_s;
    long e_o_s;
    ogg_int64_t granulepos;
    ogg_int64_t packetno;
} ogg_packet;

/* one logical stream. The segments wait in lace[] (low 8 bits the length; 0x100 the first
   segment of a packet, 0x200 the end of the stream, 0x400 a gap) */
typedef struct {
    unsigned char *body;
    long body_cap, body_fill, body_out; /* body_out: bytes handed out, dropped at the next call */
    int *lace;
    ogg_int64_t *gran;
    long lace_cap, lace_fill, lace_whole, lace_out; /* lace_whole: segments of whole packets */
    unsigned char header[282];
    int e_o_s, b_o_s;
    long serialno, pageno;
    ogg_int64_t packetno, granulepos;
} ogg_stream_state;

/* incoming bytes, cut into pages */
typedef struct {
    unsigned char *data;
    long cap, fill, out;
    int lost;                 /* bytes were skipped since the last page */
    long head_bytes, body_bytes; /* the page being checked */
} ogg_sync_state;

/* bit packing */
void oggpack_writeinit(oggpack_buffer *b);
void oggpack_writetrunc(oggpack_buffer *b, long bits);
void oggpack_writealign(oggpack_buffer *b);
void oggpack_reset(oggpack_buffer *b);
void oggpack_writeclear(oggpack_buffer *b);
void oggpack_write(oggpack_buffer *b, unsigned long value, int bits);
void oggpack_readinit(oggpack_buffer *b, unsigned char *buf, int bytes);
long oggpack_look(oggpack_buffer *b, int bits);
long oggpack_look1(oggpack_buffer *b);
void oggpack_adv(oggpack_buffer *b, int bits);
void oggpack_adv1(oggpack_buffer *b);
long oggpack_read(oggpack_buffer *b, int bits);
long oggpack_read1(oggpack_buffer *b);
long oggpack_bytes(oggpack_buffer *b);
long oggpack_bits(oggpack_buffer *b);
unsigned char *oggpack_get_buffer(oggpack_buffer *b);

/* packets into pages */
int ogg_stream_init(ogg_stream_state *os, int serialno);
int ogg_stream_clear(ogg_stream_state *os);
int ogg_stream_reset(ogg_stream_state *os);
int ogg_stream_packetin(ogg_stream_state *os, ogg_packet *op);
int ogg_stream_pageout(ogg_stream_state *os, ogg_page *og);
int ogg_stream_flush(ogg_stream_state *os, ogg_page *og);
int ogg_stream_eos(ogg_stream_state *os);

/* pages back into packets */
int ogg_sync_init(ogg_sync_state *oy);
int ogg_sync_clear(ogg_sync_state *oy);
int ogg_sync_reset(ogg_sync_state *oy);
char *ogg_sync_buffer(ogg_sync_state *oy, long size);
int ogg_sync_wrote(ogg_sync_state *oy, long bytes);
long ogg_sync_pageseek(ogg_sync_state *oy, ogg_page *og);
int ogg_sync_pageout(ogg_sync_state *oy, ogg_page *og);
int ogg_stream_pagein(ogg_stream_state *os, ogg_page *og);
int ogg_stream_packetout(ogg_stream_state *os, ogg_packet *op);
int ogg_stream_packetpeek(ogg_stream_state *os, ogg_packet *op);

/* reading page headers */
void ogg_page_checksum_set(ogg_page *og);
int ogg_page_version(const ogg_page *og);
int ogg_page_continued(const ogg_page *og);
int ogg_page_bos(const ogg_page *og);
int ogg_page_eos(const ogg_page *og);
ogg_int64_t ogg_page_granulepos(const ogg_page *og);
int ogg_page_serialno(const ogg_page *og);
long ogg_page_pageno(const ogg_page *og);
int ogg_page_packets(const ogg_page *og);
void ogg_packet_clear(ogg_packet *op);

#ifdef __cplusplus
}
#endif
#endif
