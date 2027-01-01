/* HTTPS for SDK programs, see vxhttps.h. The TLS part follows the one of the browser
 * (system/web/tls.c), the network comes from the kernel (vx_resolve, vx_connect, vx_send,
 * vx_recv).
   SPDX-License-Identifier: BSD-3-Clause */
#include "violyx.h"
#include "vxhttps.h"
#include "vxogg.h"
#include "mbedtls/ssl.h"
#include "mbedtls/entropy.h"
#include "mbedtls/ctr_drbg.h"
#include "mbedtls/x509_crt.h"
#include "mbedtls/platform_time.h"
#include "mbedtls/sha1.h"
#include "psa/crypto.h"
#include "ca_der.h"
#include <stdarg.h>

/* ---------- what Mbed TLS needs from its surroundings (violyx_tls_config.h) ---------- */
char *strchr(const char *s, int c) {
    for (;; s++) {
        if (*s == (char)c)
            return (char *)s;
        if (!*s)
            return 0;
    }
}
void *k_calloc(size_t n, size_t s) {
    return vxo_calloc(n, s);
}
void kfree(void *p) {
    vxo_free(p);
}
int k_noprintf(const char *f, ...) {
    return 0;
}
int k_nofprintf(void *a, const char *f, ...) {
    return 0;
}
void k_exit(int c) {
    vx_exit();
}
/* a small snprintf: %d %i %u %x %X %c %s %p and %%, with l, z, 0 and a width */
static void put(char *o, size_t n, size_t *k, char c) {
    if (*k + 1 < n)
        o[*k] = c;
    (*k)++;
}
int ksnprintf(char *o, size_t n, const char *f, ...) {
    va_list ap;
    va_start(ap, f);
    size_t k = 0;
    for (; *f; f++) {
        if (*f != '%') {
            put(o, n, &k, *f);
            continue;
        }
        f++;
        int zero = 0, w = 0, lng = 0;
        if (*f == '0')
            zero = 1, f++;
        while (*f >= '0' && *f <= '9')
            w = w * 10 + (*f++ - '0');
        while (*f == 'l' || *f == 'z')
            lng = 1, f++;
        char t[24];
        int tn = 0, neg = 0;
        unsigned long long v = 0;
        switch (*f) {
            case 'd':
            case 'i': {
                long long s = lng ? va_arg(ap, long long) : va_arg(ap, int);
                if (s < 0)
                    neg = 1, s = -s;
                v = (unsigned long long)s;
                do
                    t[tn++] = (char)('0' + v % 10);
                while ((v /= 10));
                break;
            }
            case 'u':
                v = lng ? va_arg(ap, unsigned long long) : va_arg(ap, unsigned);
                do
                    t[tn++] = (char)('0' + v % 10);
                while ((v /= 10));
                break;
            case 'x':
            case 'X':
            case 'p':
                v = *f == 'p' ? (unsigned long long)va_arg(ap, void *)
                    : lng     ? va_arg(ap, unsigned long long)
                              : va_arg(ap, unsigned);
                do
                    t[tn++] = "0123456789abcdef0123456789ABCDEF"[(v & 15) + (*f == 'X' ? 16 : 0)];
                while ((v >>= 4));
                break;
            case 'c':
                t[tn++] = (char)va_arg(ap, int);
                break;
            case 's': {
                const char *s = va_arg(ap, const char *);
                int l = 0;
                for (const char *q = s ? s : "(null)"; *q; q++)
                    l++;
                for (; l < w; w--)
                    put(o, n, &k, ' ');
                for (const char *q = s ? s : "(null)"; *q; q++)
                    put(o, n, &k, *q);
                continue;
            }
            case '%':
                t[tn++] = '%';
                break;
            default:
                if (!*f)
                    f--;
                continue;
        }
        if (neg)
            w--;
        if (neg && zero)
            put(o, n, &k, '-');
        for (; tn < w; w--)
            put(o, n, &k, zero ? '0' : ' ');
        if (neg && !zero)
            put(o, n, &k, '-');
        while (tn)
            put(o, n, &k, t[--tn]);
    }
    if (n)
        o[k < n ? k : n - 1] = 0;
    va_end(ap);
    return (int)k;
}
/* the clock of Violyx is local time; for certificate dates a few hours do not matter */
long long k_time(long long *t) {
    long long v = (long long)vx_time();
    if (t)
        *t = v;
    return v;
}
mbedtls_ms_time_t mbedtls_ms_time(void) {
    return (mbedtls_ms_time_t)vx_ms();
}
struct tm *mbedtls_platform_gmtime_r(const mbedtls_time_t *tt, struct tm *o) {
    long long t = *tt, d = t / 86400, s = t % 86400;
    if (s < 0)
        s += 86400, d--;
    memset(o, 0, sizeof *o);
    o->tm_hour = (int)(s / 3600);
    o->tm_min = (int)(s / 60 % 60);
    o->tm_sec = (int)(s % 60);
    /* days since 1970 to a date (H. Hinnant's algorithm) */
    d += 719468;
    long long era = (d >= 0 ? d : d - 146096) / 146097, doe = d - era * 146097;
    long long yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    long long y = yoe + era * 400, doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    long long mp = (5 * doy + 2) / 153, dd = doy - (153 * mp + 2) / 5 + 1,
              m = mp < 10 ? mp + 3 : mp - 9;
    o->tm_mday = (int)dd;
    o->tm_mon = (int)m - 1;
    o->tm_year = (int)(y + (m <= 2)) - 1900;
    return o;
}
static int cpu_ok(int leaf, int reg, int bit) {
    unsigned a = (unsigned)leaf, b, c = 0, d;
    __asm__ volatile("cpuid" : "+a"(a), "=b"(b), "+c"(c), "=d"(d));
    return ((reg == 1 ? b : c) >> bit) & 1;
}
int mbedtls_hardware_poll(void *x, unsigned char *o, size_t n, size_t *ol) {
    int sd = cpu_ok(7, 1, 18), rd = cpu_ok(1, 2, 30);
    size_t i = 0;
    while (i < n) {
        unsigned long long v = 0;
        unsigned char ok = 0;
        for (int t = 0; t < 64 && !ok; t++) {
            if (sd)
                __asm__ volatile("rdseed %0; setc %1" : "=r"(v), "=q"(ok));
            else if (rd)
                __asm__ volatile("rdrand %0; setc %1" : "=r"(v), "=q"(ok));
            else
                break;
        }
        for (int k = 0; k < 16; k++) { /* the time stamp counter mixed in */
            unsigned a, d;
            __asm__ volatile("rdtsc" : "=a"(a), "=d"(d));
            v = (v << 7 | v >> 57) ^ a ^ ((unsigned long long)d << 32);
            for (volatile int z = 0; z < 50; z++)
                ;
        }
        for (int k = 0; k < 8 && i < n; k++) {
            o[i++] = (unsigned char)v;
            v >>= 8;
        }
    }
    *ol = n;
    return 0;
}

/* ---------- TLS over the kernel's TCP connection ---------- */
static mbedtls_ssl_context ssl;
static mbedtls_ssl_config cf;
static mbedtls_x509_crt ca;
static mbedtls_entropy_context en;
static mbedtls_ctr_drbg_context dr;
static int ready;
static long deadline;
static int nowait; /* the stream reads without waiting: "nothing yet" goes back to the caller */
static int b_send(void *c, const unsigned char *b, size_t n) {
    for (;;) {
        long r = vx_send(b, n);
        if (r > 0)
            return (int)r;
        if (r < 0 || vx_ms() > deadline)
            return MBEDTLS_ERR_SSL_INTERNAL_ERROR;
        vx_wait(5);
    }
}
static int b_recv(void *c, unsigned char *b, size_t n) {
    for (;;) {
        long r = vx_recv(b, n);
        if (r > 0)
            return (int)r;
        if (r == 0)
            return MBEDTLS_ERR_SSL_CONN_EOF;
        if (r == VX_AGAIN && nowait)
            return MBEDTLS_ERR_SSL_WANT_READ;
        if (r != VX_AGAIN || vx_ms() > deadline)
            return MBEDTLS_ERR_SSL_INTERNAL_ERROR;
        vx_wait(5);
    }
}
static int setup(void) {
    if (ready)
        return 0;
    mbedtls_ssl_config_init(&cf);
    mbedtls_x509_crt_init(&ca);
    mbedtls_entropy_init(&en);
    mbedtls_ctr_drbg_init(&dr);
    if (psa_crypto_init() != PSA_SUCCESS)
        return -1;
    if (mbedtls_ctr_drbg_seed(&dr, mbedtls_entropy_func, &en, (const unsigned char *)"vxhttps", 7))
        return -1;
    int good = 0;
    for (unsigned i = 0; i < CA_COUNT; i++)
        if (!mbedtls_x509_crt_parse_der_nocopy(&ca, ca_der + ca_off[i], ca_len[i]))
            good++;
    if (!good)
        return -1;
    if (mbedtls_ssl_config_defaults(&cf, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM,
                                    MBEDTLS_SSL_PRESET_DEFAULT))
        return -1;
    mbedtls_ssl_conf_authmode(&cf, MBEDTLS_SSL_VERIFY_REQUIRED);
    mbedtls_ssl_conf_ca_chain(&cf, &ca, 0);
    mbedtls_ssl_conf_rng(&cf, mbedtls_ctr_drbg_random, &dr);
    mbedtls_ssl_conf_min_tls_version(&cf, MBEDTLS_SSL_VERSION_TLS1_2);
    ready = 1;
    return 0;
}
static void msg(vxh_res *r, const char *de, const char *en_) {
    const char *s = vx_english() ? en_ : de;
    int i = 0;
    for (; s[i] && i < 79; i++)
        r->err[i] = s[i];
    r->err[i] = 0;
}
static int hexv(char c) {
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10
                                        : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                                               : -1;
}
static int lower_eq(const char *a, const char *b, int n) {
    for (int i = 0; i < n; i++) {
        char x = a[i], y = b[i];
        if (x >= 'A' && x <= 'Z')
            x += 32;
        if (x != y)
            return 0;
    }
    return 1;
}
long vxh_get(const char *host, const char *path, const char *headers, char *buf, long max,
             vxh_res *r) {
    return vxh_request("GET", host, 443, path, headers, 0, 0, buf, max, r);
}
long vxh_request(const char *method, const char *host, int port, const char *path, const char *headers,
                 const char *body, long blen, char *buf, long max, vxh_res *r) {
    r->status = 0;
    r->err[0] = 0;
    r->location[0] = 0;
    if (max < 2)
        return -1;
    uint32_t ip;
    int e = vx_resolve(host, &ip);
    if (!e)
        e = vx_connect(ip, port);
    if (e) {
        if (e == VX_DENIED)
            msg(r, "Darf nicht ins Internet", "Not allowed to go online");
        else if (e == VX_BUSY)
            msg(r, "Das Netzwerk ist belegt", "The network is busy");
        else
            msg(r, "Keine Verbindung", "No connection");
        return -1;
    }
    deadline = vx_ms() + 30000;
    long n = -1;
    if (setup()) {
        msg(r, "TLS-Einrichtung fehlgeschlagen", "TLS setup failed");
        vx_disconnect();
        return -1;
    }
    mbedtls_ssl_init(&ssl);
    if (mbedtls_ssl_setup(&ssl, &cf) || mbedtls_ssl_set_hostname(&ssl, host)) {
        msg(r, "TLS-Einrichtung fehlgeschlagen", "TLS setup failed");
        goto out;
    }
    mbedtls_ssl_set_bio(&ssl, 0, b_send, b_recv, 0);
    for (;;) {
        int x = mbedtls_ssl_handshake(&ssl);
        if (!x)
            break;
        if (x == MBEDTLS_ERR_SSL_WANT_READ || x == MBEDTLS_ERR_SSL_WANT_WRITE)
            continue;
        uint32_t f = mbedtls_ssl_get_verify_result(&ssl);
        if (x == MBEDTLS_ERR_X509_CERT_VERIFY_FAILED || (f && f != 0xFFFFFFFFu))
            msg(r, (f & MBEDTLS_X509_BADCERT_FUTURE) ? "Zertifikat noch nicht gültig (Uhrzeit?)"
                                                     : "Zertifikat abgelehnt",
                (f & MBEDTLS_X509_BADCERT_FUTURE) ? "Certificate not valid yet (clock?)"
                                                  : "Certificate rejected");
        else
            msg(r, "Sichere Verbindung fehlgeschlagen", "Secure connection failed");
        goto out;
    }
    /* the request */
    static char q[3072];
    int k = 0;
    char cl[48] = "";
    if (body) { /* Content-Length: n */
        char d[24];
        int nd = 0;
        long v = blen;
        do
            d[nd++] = (char)('0' + v % 10);
        while ((v /= 10));
        const char *t = "Content-Length: ";
        int c = 0;
        while (*t)
            cl[c++] = *t++;
        while (nd)
            cl[c++] = d[--nd];
        cl[c++] = '\r', cl[c++] = '\n', cl[c] = 0;
    }
    const char *parts[] = {method, " ", path, " HTTP/1.1\r\nHost: ", host,
                           "\r\nAccept-Encoding: identity\r\nConnection: close\r\n",
                           body && !headers ? "Content-Type: application/x-www-form-urlencoded\r\n" : "",
                           cl, headers ? headers : "", "\r\n"};
    for (unsigned i = 0; i < sizeof parts / sizeof parts[0]; i++)
        for (const char *s = parts[i]; *s && k < (int)sizeof q - 1; s++)
            q[k++] = *s;
    for (int pass = 0; pass < 2; pass++) { /* the header, then the body */
        const char *w = pass ? body : q;
        long wl = pass ? (body ? blen : 0) : k;
        for (long o = 0; o < wl;) {
            int x = mbedtls_ssl_write(&ssl, (const unsigned char *)w + o, (size_t)(wl - o));
            if (x == MBEDTLS_ERR_SSL_WANT_READ || x == MBEDTLS_ERR_SSL_WANT_WRITE)
                continue;
            if (x < 0) {
                msg(r, "Senden fehlgeschlagen", "Sending failed");
                goto out;
            }
            o += x;
        }
    }
    /* the answer, up to max - 1 bytes */
    long got = 0;
    for (;;) {
        if (got >= max - 1)
            break;
        int x = mbedtls_ssl_read(&ssl, (unsigned char *)buf + got, (size_t)(max - 1 - got));
        if (x == MBEDTLS_ERR_SSL_WANT_READ || x == MBEDTLS_ERR_SSL_WANT_WRITE ||
            x == MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET)
            continue;
        if (x <= 0)
            break; /* closed (the server ends after the answer) or an error */
        got += x;
    }
    buf[got] = 0;
    /* status line, header, body */
    long h = -1;
    for (long i = 0; i + 3 < got; i++)
        if (buf[i] == '\r' && buf[i + 1] == '\n' && buf[i + 2] == '\r' && buf[i + 3] == '\n') {
            h = i + 4;
            break;
        }
    if (h < 0 || got < 12 || !lower_eq(buf, "http/1.", 7)) {
        msg(r, "Keine gültige Antwort", "No valid answer");
        goto out;
    }
    r->status = (buf[9] - '0') * 100 + (buf[10] - '0') * 10 + (buf[11] - '0');
    int chunked = 0;
    for (long i = 0; i < h; i++) {
        if (i && buf[i - 1] != '\n')
            continue;
        if (lower_eq(buf + i, "transfer-encoding:", 18)) {
            for (long j = i + 18; j + 7 <= h && buf[j] != '\n'; j++)
                if (lower_eq(buf + j, "chunked", 7))
                    chunked = 1;
        }
        if (lower_eq(buf + i, "location:", 9)) {
            long j = i + 9;
            while (j < h && buf[j] == ' ')
                j++;
            int c = 0;
            while (j < h && buf[j] != '\r' && buf[j] != '\n' && c < (int)sizeof r->location - 1)
                r->location[c++] = buf[j++];
            r->location[c] = 0;
        }
    }
    long o = 0;
    if (!chunked) {
        memmove(buf, buf + h, (size_t)(got - h));
        o = got - h;
    } else { /* size in hex, line, data, line ... until 0 */
        long i = h;
        while (i < got) {
            long sz = 0;
            int d;
            while (i < got && (d = hexv(buf[i])) >= 0) {
                if (sz < (1L << 40)) /* a broken size must not overflow into a negative one */
                    sz = sz * 16 + d;
                i++;
            }
            while (i < got && buf[i] != '\n')
                i++;
            i++;
            if (!sz || i >= got)
                break;
            if (sz > got - i)
                sz = got - i;
            memmove(buf + o, buf + i, (size_t)sz);
            o += sz;
            i += sz + 2;
        }
    }
    buf[o] = 0;
    n = o;
out:
    mbedtls_ssl_close_notify(&ssl);
    mbedtls_ssl_free(&ssl);
    vx_disconnect();
    return n;
}
void vxh_sha1(const void *b, size_t n, unsigned char *o) {
    mbedtls_sha1((const unsigned char *)b, n, o);
}

/* ---------- streams ---------- */
static mbedtls_ssl_context sss; /* the stream's own TLS state, apart from vxh_get */
static int s_open, s_tls, s_chunked, s_ch;   /* s_ch: chunk state, see s_dechunk */
static long s_left;                          /* bytes left in the chunk */
static unsigned char s_pre[4096];            /* sound that came with the header */
static long s_tn, s_ti;                      /* the chunked reader's buffer: what is in it */
static int s_pren, s_prei;
static void s_end(void) {
    if (s_open && s_tls) {
        nowait = 1;
        mbedtls_ssl_close_notify(&sss);
        mbedtls_ssl_free(&sss);
    }
    nowait = 0;
    if (s_open)
        vx_disconnect();
    s_open = s_tls = 0;
    s_tn = s_ti = 0; /* nothing of this stream may be read as the start of the next one */
}
void vxh_close(void) {
    s_end();
}
/* the bytes as they come from the connection: > 0, 0 nothing yet, < 0 ended */
static long s_raw(unsigned char *b, long n) {
    if (s_prei < s_pren) {
        long k = s_pren - s_prei < n ? s_pren - s_prei : n;
        memcpy(b, s_pre + s_prei, (size_t)k);
        s_prei += (int)k;
        return k;
    }
    if (!s_tls) {
        long r = vx_recv(b, (size_t)n);
        return r == VX_AGAIN ? 0 : r > 0 ? r : -1;
    }
    nowait = 1;
    int x = mbedtls_ssl_read(&sss, b, (size_t)n);
    nowait = 0;
    if (x == MBEDTLS_ERR_SSL_WANT_READ || x == MBEDTLS_ERR_SSL_WANT_WRITE ||
        x == MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET)
        return 0;
    return x > 0 ? x : -1;
}
/* waits for the header: returns its length (with the empty line), the rest goes to s_pre */
static int s_header(char *h, int max) {
    int n = 0;
    long until = vx_ms() + 20000;
    while (vx_ms() < until) {
        unsigned char c[512];
        long k = s_raw(c, sizeof c);
        if (k < 0)
            return -1;
        if (!k) {
            vx_wait(10);
            continue;
        }
        for (long i = 0; i < k; i++) {
            if (n < max - 1)
                h[n++] = (char)c[i];
            if (n >= 4 && h[n - 1] == '\n' && h[n - 2] == '\r' && h[n - 3] == '\n' &&
                h[n - 4] == '\r') {
                h[n] = 0;
                long rest = k - i - 1;
                if (rest > (long)sizeof s_pre)
                    rest = sizeof s_pre;
                memcpy(s_pre, c + i + 1, (size_t)rest);
                s_pren = (int)rest;
                s_prei = 0;
                return n;
            }
            if (n >= max - 1)
                return -1;
        }
    }
    return -1;
}
/* the value of a header field (name in lower case with ':'), or 0 */
static const char *s_field(const char *h, const char *name, char *o, int max) {
    int l = (int)strlen(name);
    for (const char *p = h; *p; p++)
        if ((p == h || p[-1] == '\n') && lower_eq(p, name, l)) {
            p += l;
            while (*p == ' ')
                p++;
            int k = 0;
            while (*p && *p != '\r' && *p != '\n' && k < max - 1)
                o[k++] = *p++;
            o[k] = 0;
            return o;
        }
    return 0;
}
int vxh_open(const char *url_in, const char *headers, vxh_res *r, vxh_sinfo *si) {
    static char url[512], h[4096], host[128], path[400], q[1200];
    int i = 0;
    for (; url_in[i] && i < (int)sizeof url - 1; i++)
        url[i] = url_in[i];
    url[i] = 0;
    memset(si, 0, sizeof *si);
    r->status = 0;
    r->err[0] = 0;
    s_end();
    for (int hop = 0; hop < 6; hop++) {
        /* the address: scheme, host, port, path */
        const char *p = url;
        int tls = 0, port = 80;
        if (lower_eq(p, "https://", 8))
            tls = 1, port = 443, p += 8;
        else if (lower_eq(p, "http://", 7))
            p += 7;
        else if (lower_eq(p, "icy://", 6))
            p += 6;
        int k = 0;
        while (*p && *p != '/' && *p != ':' && *p != '?' && k < (int)sizeof host - 1)
            host[k++] = *p++;
        host[k] = 0;
        if (*p == ':') {
            port = 0;
            for (p++; *p >= '0' && *p <= '9'; p++)
                port = port * 10 + (*p - '0');
        }
        k = 0;
        if (*p != '/')
            path[k++] = '/';
        while (*p && k < (int)sizeof path - 1) {
            if (*p == ' ') { /* a space in the address */
                if (k + 3 >= (int)sizeof path - 1)
                    break;
                path[k++] = '%', path[k++] = '2', path[k++] = '0', p++;
            } else
                path[k++] = *p++;
        }
        path[k] = 0;
        if (!host[0] || port <= 0 || port > 65535) {
            msg(r, "Ungültige Adresse", "Invalid address");
            return -1;
        }
        uint32_t ip;
        int e = vx_resolve(host, &ip);
        if (!e)
            e = vx_connect(ip, port);
        if (e) {
            if (e == VX_DENIED)
                msg(r, "Darf nicht ins Internet", "Not allowed to go online");
            else if (e == VX_BUSY)
                msg(r, "Das Netzwerk ist belegt", "The network is busy");
            else
                msg(r, "Keine Verbindung", "No connection");
            return -1;
        }
        s_open = 1;
        s_tls = 0;
        s_pren = s_prei = 0;
        deadline = vx_ms() + 20000;
        if (tls) {
            if (setup()) {
                msg(r, "TLS-Einrichtung fehlgeschlagen", "TLS setup failed");
                s_end();
                return -1;
            }
            mbedtls_ssl_init(&sss);
            s_tls = 1;
            if (mbedtls_ssl_setup(&sss, &cf) || mbedtls_ssl_set_hostname(&sss, host)) {
                msg(r, "TLS-Einrichtung fehlgeschlagen", "TLS setup failed");
                s_end();
                return -1;
            }
            mbedtls_ssl_set_bio(&sss, 0, b_send, b_recv, 0);
            for (;;) {
                int x = mbedtls_ssl_handshake(&sss);
                if (!x)
                    break;
                if (x == MBEDTLS_ERR_SSL_WANT_READ || x == MBEDTLS_ERR_SSL_WANT_WRITE)
                    continue;
                uint32_t f = mbedtls_ssl_get_verify_result(&sss);
                if (x == MBEDTLS_ERR_X509_CERT_VERIFY_FAILED || (f && f != 0xFFFFFFFFu))
                    msg(r, (f & MBEDTLS_X509_BADCERT_FUTURE) ? "Zertifikat noch nicht gültig (Uhrzeit?)"
                                                             : "Zertifikat abgelehnt",
                        (f & MBEDTLS_X509_BADCERT_FUTURE) ? "Certificate not valid yet (clock?)"
                                                          : "Certificate rejected");
                else
                    msg(r, "Sichere Verbindung fehlgeschlagen", "Secure connection failed");
                s_end();
                return -1;
            }
        }
        /* the request; HTTP/1.0 so that the server does not cut the sound into chunks */
        k = 0;
        char pt[8];
        int pn = 0;
        if (port != (tls ? 443 : 80)) {
            char d[6];
            int dn = 0, v = port;
            while (v) {
                d[dn++] = (char)('0' + v % 10);
                v /= 10;
            }
            pt[pn++] = ':';
            while (dn)
                pt[pn++] = d[--dn];
        }
        pt[pn] = 0;
        const char *parts[] = {"GET ", path, " HTTP/1.0\r\nHost: ", host, pt,
                               "\r\nUser-Agent: XZN-Violyx/1.4\r\nAccept: */*\r\n"
                               "Connection: close\r\n",
                               headers ? headers : "", "\r\n"};
        for (unsigned j = 0; j < sizeof parts / sizeof parts[0]; j++)
            for (const char *c = parts[j]; *c && k < (int)sizeof q - 1; c++)
                q[k++] = *c;
        for (int o = 0; o < k;) {
            long x;
            if (s_tls) {
                x = mbedtls_ssl_write(&sss, (const unsigned char *)q + o, (size_t)(k - o));
                if (x == MBEDTLS_ERR_SSL_WANT_READ || x == MBEDTLS_ERR_SSL_WANT_WRITE)
                    continue;
            } else {
                x = vx_send(q + o, (size_t)(k - o));
                if (!x) {
                    if (vx_ms() > deadline)
                        x = -1;
                    else {
                        vx_wait(5);
                        continue;
                    }
                }
            }
            if (x < 0) {
                msg(r, "Senden fehlgeschlagen", "Sending failed");
                s_end();
                return -1;
            }
            o += (int)x;
        }
        int hl = s_header(h, sizeof h);
        if (hl < 12 || !(lower_eq(h, "http/1.", 7) || lower_eq(h, "icy ", 4))) {
            msg(r, "Keine gültige Antwort", "No valid answer");
            s_end();
            return -1;
        }
        const char *sp = h;
        while (*sp && *sp != ' ')
            sp++;
        while (*sp == ' ')
            sp++;
        r->status = (sp[0] - '0') * 100 + (sp[1] - '0') * 10 + (sp[2] - '0');
        char v[400];
        if (r->status >= 300 && r->status < 400 && s_field(h, "location:", v, sizeof v)) {
            s_end();
            if (v[0] == '/') { /* on the same server */
                int n = 0;
                const char *pre = tls ? "https://" : "http://";
                for (const char *c = pre; *c; c++)
                    url[n++] = *c;
                for (const char *c = host; *c && n < (int)sizeof url - 1; c++)
                    url[n++] = *c;
                for (const char *c = pt; *c && n < (int)sizeof url - 1; c++)
                    url[n++] = *c;
                for (const char *c = v; *c && n < (int)sizeof url - 1; c++)
                    url[n++] = *c;
                url[n] = 0;
            } else {
                int n = 0;
                for (; v[n] && n < (int)sizeof url - 1; n++)
                    url[n] = v[n];
                url[n] = 0;
            }
            continue;
        }
        if (r->status != 200) {
            char t[40] = "HTTP ";
            t[5] = (char)('0' + r->status / 100 % 10);
            t[6] = (char)('0' + r->status / 10 % 10);
            t[7] = (char)('0' + r->status % 10);
            t[8] = 0;
            msg(r, t, t);
            s_end();
            return -1;
        }
        if (s_field(h, "content-type:", v, sizeof v)) {
            int n = 0;
            for (; v[n] && n < (int)sizeof si->type - 1; n++)
                si->type[n] = v[n] >= 'A' && v[n] <= 'Z' ? (char)(v[n] + 32) : v[n];
            si->type[n] = 0;
        }
        if (s_field(h, "icy-name:", v, sizeof v)) {
            int n = 0;
            for (; v[n] && n < (int)sizeof si->name - 1; n++)
                si->name[n] = v[n];
            si->name[n] = 0;
        }
        if (s_field(h, "icy-metaint:", v, sizeof v))
            for (const char *c = v; *c >= '0' && *c <= '9' && si->metaint < 1000000; c++)
                si->metaint = si->metaint * 10 + (*c - '0');
        if (s_field(h, "icy-br:", v, sizeof v))
            for (const char *c = v; *c >= '0' && *c <= '9' && si->kbps < 100000; c++)
                si->kbps = si->kbps * 10 + (*c - '0');
        s_chunked = 0;
        if (s_field(h, "transfer-encoding:", v, sizeof v))
            for (const char *c = v; *c; c++)
                if (lower_eq(c, "chunked", 7))
                    s_chunked = 1;
        s_ch = 0;
        s_left = 0;
        return 0;
    }
    msg(r, "Zu viele Weiterleitungen", "Too many redirects");
    return -1;
}
/* chunked: size in hex, line end, data, line end, ... (s_ch 0 size, 1 rest of the size line,
   2 data, 3 line end after the data) */
long vxh_read(void *buf, long max) {
    if (!s_open)
        return -1;
    unsigned char *b = buf;
    if (!s_chunked)
        return s_raw(b, max);
    static unsigned char t[8192];
    if (s_ti >= s_tn) {
        long k = s_raw(t, sizeof t);
        if (k <= 0)
            return k;
        s_tn = k;
        s_ti = 0;
    }
    long o = 0;
    while (s_ti < s_tn && o < max) {
        unsigned char c = t[s_ti];
        if (s_ch == 2) {
            long k = s_tn - s_ti < s_left ? s_tn - s_ti : s_left;
            if (k > max - o)
                k = max - o;
            memcpy(b + o, t + s_ti, (size_t)k);
            o += k;
            s_ti += k;
            s_left -= k;
            if (!s_left)
                s_ch = 3;
            continue;
        }
        s_ti++;
        if (s_ch == 0) {
            int d = hexv((char)c);
            if (d >= 0) {
                if (s_left < (1L << 40))
                    s_left = s_left * 16 + d;
            } else
                s_ch = c == '\n' ? (s_left ? 2 : 4) : 1;
        } else if (s_ch == 1) {
            if (c == '\n')
                s_ch = s_left ? 2 : 4;
        } else if (s_ch == 3) {
            if (c == '\n')
                s_ch = 0, s_left = 0;
        }
        if (s_ch == 4) /* the last chunk */
            return o ? o : -1;
    }
    return o;
}

