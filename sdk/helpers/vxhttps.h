/* HTTPS for SDK programs: one GET request over TLS (Mbed TLS), with the certificate checked
 * against the root certificates of Violyx (chain, name and date).
   SPDX-License-Identifier: BSD-3-Clause

   Link helpers/vxhttps.c, helpers/vxogg.c (memory with a real free) and the Mbed TLS library
   (see examples "xzn" in sdk/Makefile: MBED=1). The first use asks the user once whether the
   program may go online. The call waits until the answer is there (at most about 30 s). */
#pragma once
#include <stddef.h>
typedef struct {
    int status;    /* HTTP status, 0 = no answer */
    char err[80];  /* what went wrong, in English or German like the system */
    char location[400]; /* vxh_request: where a redirect (status 301 to 308) points, or "" */
} vxh_res;
/* GET https://host/path. headers: more header lines ("Name: value\r\n" each) or 0. The body
 * (without the HTTP header, chunks put together) goes into buf; returns its length, < 0 on
 * an error. buf gets a 0 at the end, so max must be one more than the longest body. */
long vxh_get(const char *host, const char *path, const char *headers, char *buf, long max,
             vxh_res *r);
/* Any request: method "GET" or "POST" (or another), the port (443 for the usual one), body with
 * blen bytes (or 0), sent with Content-Length. Otherwise as vxh_get; r->location names the
 * target of a redirect, which is not followed here. */
long vxh_request(const char *method, const char *host, int port, const char *path, const char *headers,
                 const char *body, long blen, char *buf, long max, vxh_res *r);
/* SHA-1 of n bytes into o (20 bytes), for checksums like the MusicBrainz disc ID */
void vxh_sha1(const void *b, size_t n, unsigned char *o);
/* ---------- Streams (internet radio) ----------
 * One stream at a time, besides vxh_get (but not at the same moment: a program has one network
 * connection). url: http://host[:port]/path or https://... Redirects are followed (up to 5).
 * headers as for vxh_get, e.g. "Icy-MetaData: 1\r\n" for the titles of a radio station. */
typedef struct {
    char type[48];  /* Content-Type, e.g. audio/mpeg */
    char name[64];  /* icy-name: the name the station gives itself */
    long metaint;   /* icy-metaint: bytes of sound between two title blocks, 0 = none */
    int kbps;       /* icy-br */
} vxh_sinfo;
/* Connects and reads the header (waits up to about 20 s). 0 = the sound follows, < 0 an error
   (r->status and r->err say which) */
int vxh_open(const char *url, const char *headers, vxh_res *r, vxh_sinfo *si);
/* Without waiting: > 0 bytes, 0 = nothing has come yet, < 0 = the stream has ended */
long vxh_read(void *buf, long max);
void vxh_close(void);

