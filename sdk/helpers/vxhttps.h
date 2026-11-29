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
} vxh_res;
/* GET https://host/path. headers: more header lines ("Name: value\r\n" each) or 0. The body
 * (without the HTTP header, chunks put together) goes into buf; returns its length, < 0 on
 * an error. buf gets a 0 at the end, so max must be one more than the longest body. */
long vxh_get(const char *host, const char *path, const char *headers, char *buf, long max,
             vxh_res *r);
/* SHA-1 of n bytes into o (20 bytes), for checksums like the MusicBrainz disc ID */
void vxh_sha1(const void *b, size_t n, unsigned char *o);
