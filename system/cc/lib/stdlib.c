/* C library of Violyx: memory, numbers, sorting, the start and the end of a program */
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include "sys.h"

int errno;

/* ---------- memory ----------
 * Small blocks (up to 1 KB) come in sizes of 16 bytes, each size with a list of its free blocks:
 * malloc and free take no time, however many there are (the compiler and vas make hundreds of
 * thousands). They are cut from pieces of 64 KB and stay small blocks. Bigger blocks are in a
 * list of free blocks in address order, where neighbours are joined. */
typedef struct blk {
    size_t size; /* bytes after the header */
    struct blk *next;
} blk;
#define HDR   16
#define ALIGN 16
#define SMALL 1024
static blk *freel;               /* big free blocks, in address order */
static blk *bins[SMALL / ALIGN + 1]; /* small free blocks by size */
static char *sp, *se;            /* the rest of the current piece for small blocks */
static void big_free(blk *b);
static void *grow(size_t n) {
    size_t want = n + HDR;
    if (want < 65536)
        want = 65536;
    want = (want + 4095) & ~(size_t)4095;
    blk *b = __os_sbrk((long)want);
    if (!b)
        return 0;
    b->size = want - HDR;
    big_free(b);
    return b;
}
static void *big_malloc(size_t n) {
    for (int tries = 0; tries < 2; tries++) {
        blk **pp = &freel;
        for (blk *b = freel; b; pp = &b->next, b = b->next)
            if (b->size >= n) {
                if (b->size >= n + HDR + SMALL + ALIGN) { /* split: the rest stays big */
                    blk *r = (blk *)((char *)b + HDR + n);
                    r->size = b->size - n - HDR;
                    r->next = b->next;
                    *pp = r;
                    b->size = n;
                } else
                    *pp = b->next;
                b->next = 0;
                return (char *)b + HDR;
            }
        if (!grow(n)) {
            errno = 12;
            return 0;
        }
    }
    return 0;
}
void *malloc(size_t n) {
    if (n > ((size_t)1 << 40))
        return 0;
    n = (n + ALIGN - 1) & ~(size_t)(ALIGN - 1);
    if (!n)
        n = ALIGN;
    if (n > SMALL)
        return big_malloc(n);
    blk *b = bins[n / ALIGN];
    if (b) {
        bins[n / ALIGN] = b->next;
        b->next = 0;
        return (char *)b + HDR;
    }
    if ((size_t)(se - sp) < n + HDR) { /* a new piece; the rest of the old one is lost */
        char *p = big_malloc(65536 - HDR);
        if (!p)
            return 0;
        sp = p;
        se = p + 65536 - HDR;
    }
    b = (blk *)sp;
    sp += n + HDR;
    b->size = n;
    b->next = 0;
    return (char *)b + HDR;
}
static void big_free(blk *b) {
    blk *prev = 0, *cur = freel;
    while (cur && cur < b) {
        prev = cur;
        cur = cur->next;
    }
    b->next = cur;
    if (prev)
        prev->next = b;
    else
        freel = b;
    if (cur && (char *)b + HDR + b->size == (char *)cur) { /* join the next one */
        b->size += HDR + cur->size;
        b->next = cur->next;
    }
    if (prev && (char *)prev + HDR + prev->size == (char *)b) { /* and the one before */
        prev->size += HDR + b->size;
        prev->next = b->next;
    }
}
void free(void *p) {
    if (!p)
        return;
    blk *b = (blk *)((char *)p - HDR);
    if (b->size <= SMALL) {
        b->next = bins[b->size / ALIGN];
        bins[b->size / ALIGN] = b;
        return;
    }
    big_free(b);
}
void *calloc(size_t n, size_t s) {
    if (s && n > ((size_t)1 << 40) / s)
        return 0;
    void *p = malloc(n * s);
    if (p)
        memset(p, 0, n * s);
    return p;
}
void *realloc(void *p, size_t n) {
    if (!p)
        return malloc(n);
    if (!n) {
        free(p);
        return 0;
    }
    blk *b = (blk *)((char *)p - HDR);
    if (b->size >= n)
        return p;
    void *q = malloc(n);
    if (!q)
        return 0;
    memcpy(q, p, b->size);
    free(p);
    return q;
}

/* ---------- start and end ---------- */
static void (*atx[32])(void);
static int natx;
int atexit(void (*f)(void)) {
    if (natx >= 32)
        return -1;
    atx[natx++] = f;
    return 0;
}
void __stdio_flush(void);
void exit(int c) {
    while (natx)
        atx[--natx]();
    __stdio_flush();
    __os_fini(c);
    __os_exit(c);
    for (;;)
        ;
}
void _Exit(int c) {
    __os_exit(c);
    for (;;)
        ;
}
void abort(void) {
    __stdio_flush();
    __os_write(2, "abort\n", 6);
    __os_fini(134);
    __os_exit(134);
    for (;;)
        ;
}
int main(int, char **);
int __os_args(char ***argv);
void __libc_start(void) {
    __os_init();
    char **argv;
    int argc = __os_args(&argv);
    exit(main(argc, argv));
}

/* ---------- numbers ---------- */
int abs(int x) {
    return x < 0 ? -x : x;
}
long labs(long x) {
    return x < 0 ? -x : x;
}
long long llabs(long long x) {
    return x < 0 ? -x : x;
}
div_t div(int a, int b) {
    div_t r;
    r.quot = a / b;
    r.rem = a % b;
    return r;
}
ldiv_t ldiv(long a, long b) {
    ldiv_t r;
    r.quot = a / b;
    r.rem = a % b;
    return r;
}
static unsigned long long strtox(const char *s, char **end, int base, int *neg, int *ok) {
    const char *p = s;
    while (isspace((unsigned char)*p))
        p++;
    *neg = 0;
    if (*p == '+' || *p == '-')
        *neg = *p++ == '-';
    if ((base == 0 || base == 16) && p[0] == '0' && (p[1] == 'x' || p[1] == 'X') &&
        isxdigit((unsigned char)p[2])) {
        p += 2;
        base = 16;
    } else if (base == 0)
        base = *p == '0' ? 8 : 10;
    unsigned long long v = 0;
    int any = 0, over = 0;
    for (;; p++) {
        int c = (unsigned char)*p, d;
        if (c >= '0' && c <= '9')
            d = c - '0';
        else if (c >= 'a' && c <= 'z')
            d = c - 'a' + 10;
        else if (c >= 'A' && c <= 'Z')
            d = c - 'A' + 10;
        else
            break;
        if (d >= base)
            break;
        if (v > (ULLONG_MAX - (unsigned)d) / (unsigned)base)
            over = 1;
        v = v * (unsigned)base + (unsigned)d;
        any = 1;
    }
    if (end)
        *end = (char *)(any ? p : s);
    *ok = !over;
    return over ? ULLONG_MAX : v;
}
long strtol(const char *s, char **e, int b) {
    int n, ok;
    unsigned long long v = strtox(s, e, b, &n, &ok);
    if (!ok || v > (unsigned long long)LONG_MAX + n) {
        errno = ERANGE;
        return n ? LONG_MIN : LONG_MAX;
    }
    return n ? (long)(0 - v) : (long)v;
}
long long strtoll(const char *s, char **e, int b) {
    return strtol(s, e, b);
}
unsigned long strtoul(const char *s, char **e, int b) {
    int n, ok;
    unsigned long long v = strtox(s, e, b, &n, &ok);
    if (!ok)
        errno = ERANGE;
    return n ? 0 - v : v;
}
unsigned long long strtoull(const char *s, char **e, int b) {
    return strtoul(s, e, b);
}
int atoi(const char *s) {
    return (int)strtol(s, 0, 10);
}
long atol(const char *s) {
    return strtol(s, 0, 10);
}
long long atoll(const char *s) {
    return strtol(s, 0, 10);
}
/* ---------- strtod, exactly ----------
 * The digits become a big integer D, the value is D * 10^E. Times 10^E for E >= 0, or divided by
 * 10^-E bit by bit for E < 0; the first 64 bits and whether anything is left decide the rounding
 * to the nearest double (half to even), subnormal numbers included. */
#define BLIMB 200
typedef struct {
    unsigned d[BLIMB];
    int n;
} big;
static void big_set(big *b, unsigned long long v) {
    b->n = 0;
    while (v) {
        b->d[b->n++] = (unsigned)v;
        v >>= 32;
    }
}
static void big_muladd(big *b, unsigned mul, unsigned add) {
    unsigned long long c = add;
    for (int i = 0; i < b->n; i++) {
        unsigned long long t = (unsigned long long)b->d[i] * mul + c;
        b->d[i] = (unsigned)t;
        c = t >> 32;
    }
    if (c && b->n < BLIMB)
        b->d[b->n++] = (unsigned)c;
}
static int big_bits(const big *b) {
    if (!b->n)
        return 0;
    unsigned t = b->d[b->n - 1];
    int k = 0;
    while (t) {
        k++;
        t >>= 1;
    }
    return (b->n - 1) * 32 + k;
}
static int big_bit(const big *b, int i) {
    return i / 32 < b->n ? (int)(b->d[i / 32] >> (i % 32) & 1) : 0;
}
static int big_cmp(const big *a, const big *b) {
    if (a->n != b->n)
        return a->n < b->n ? -1 : 1;
    for (int i = a->n - 1; i >= 0; i--)
        if (a->d[i] != b->d[i])
            return a->d[i] < b->d[i] ? -1 : 1;
    return 0;
}
static void big_sub(big *a, const big *b) { /* a -= b, a >= b */
    long long br = 0;
    for (int i = 0; i < a->n; i++) {
        long long t = (long long)a->d[i] - (i < b->n ? b->d[i] : 0) - br;
        br = t < 0;
        a->d[i] = (unsigned)(t + (br ? 1ll << 32 : 0));
    }
    while (a->n && !a->d[a->n - 1])
        a->n--;
}
static void big_shl1(big *a, int bit) { /* a = 2a + bit */
    unsigned c = (unsigned)bit;
    for (int i = 0; i < a->n; i++) {
        unsigned t = a->d[i];
        a->d[i] = t << 1 | c;
        c = t >> 31;
    }
    if (c && a->n < BLIMB)
        a->d[a->n++] = c;
    else if (!a->n && bit)
        a->d[a->n++] = 1;
}
/* top (highest bit at 63) * 2^exp2, plus a little more if sticky: the nearest double */
static double make_double(unsigned long long top, int exp2, int sticky) {
    union {
        double d;
        unsigned long long u;
    } r;
    int e = exp2 + 63; /* the exponent of the highest bit */
    if (e > 1023)
        return 1.0 / 0.0;
    int shift = 11;
    if (e < -1022)
        shift += -1022 - e;
    if (shift > 64) {
        /* below half of the smallest subnormal */
        return 0.0;
    }
    unsigned long long mant, rem, half;
    if (shift == 64) {
        mant = 0;
        rem = top;
        half = 1ull << 63;
    } else {
        mant = top >> shift;
        rem = top & ((1ull << shift) - 1);
        half = 1ull << (shift - 1);
    }
    if (rem > half || rem == half && (sticky || (mant & 1)))
        mant++;
    if (e < -1022) {
        /* subnormal (or the smallest normal after rounding) */
        r.u = mant;
        return r.d;
    }
    if (mant >> 53) {
        mant >>= 1;
        e++;
        if (e > 1023)
            return 1.0 / 0.0;
    }
    r.u = (unsigned long long)(e + 1023) << 52 | (mant & ((1ull << 52) - 1));
    return r.d;
}
/* a big number as a double: its first 64 bits */
static double big_double(const big *b, int exp2, int sticky) {
    int nb = big_bits(b);
    if (!nb)
        return 0.0;
    unsigned long long top = 0;
    for (int i = 0; i < 64; i++) {
        int pos = nb - 1 - i;
        top = top << 1 | (unsigned long long)(pos >= 0 ? big_bit(b, pos) : 0);
    }
    for (int i = nb - 65; i >= 0 && !sticky; i--)
        if (big_bit(b, i))
            sticky = 1;
    return make_double(top, exp2 + nb - 64, sticky);
}
static int hexv(int c) {
    return isdigit(c) ? c - '0' : (c | 32) - 'a' + 10;
}
double strtod(const char *s, char **end) {
    const char *p = s;
    while (isspace((unsigned char)*p))
        p++;
    int neg = 0;
    if (*p == '+' || *p == '-')
        neg = *p++ == '-';
    if (!strncasecmp(p, "inf", 3)) {
        if (end)
            *end = (char *)p + (strncasecmp(p, "infinity", 8) ? 3 : 8);
        return neg ? -1.0 / 0.0 : 1.0 / 0.0;
    }
    if (!strncasecmp(p, "nan", 3)) {
        p += 3;
        if (*p == '(') {
            const char *q = p + 1;
            while (isalnum((unsigned char)*q) || *q == '_')
                q++;
            if (*q == ')')
                p = q + 1;
        }
        if (end)
            *end = (char *)p;
        union {
            double d;
            unsigned long long u;
        } nan;
        nan.u = 0x7ff8000000000000ull | (unsigned long long)neg << 63;
        return nan.d;
    }
    double v;
    int any = 0;
    if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X') &&
        (isxdigit((unsigned char)p[2]) || p[2] == '.' && isxdigit((unsigned char)p[3]))) {
        /* hexadecimal: 0x1.8p3, exact up to the rounding */
        p += 2;
        unsigned long long m = 0;
        int ex = 0, sticky = 0, nd = 0;
        for (int frac = 0;; p++) {
            if (*p == '.' && !frac) {
                frac = 1;
                continue;
            }
            if (!isxdigit((unsigned char)*p))
                break;
            any = 1;
            int d = hexv((unsigned char)*p);
            if (nd < 16) {
                m = m << 4 | (unsigned)d;
                if (m)
                    nd++;
                if (frac)
                    ex -= 4;
            } else {
                if (d)
                    sticky = 1;
                if (!frac)
                    ex += 4;
            }
        }
        if (*p == 'p' || *p == 'P') {
            const char *q = p + 1;
            int en = 0;
            if (*q == '+' || *q == '-')
                en = *q++ == '-';
            if (isdigit((unsigned char)*q)) {
                long e2 = 0;
                while (isdigit((unsigned char)*q)) {
                    if (e2 < 100000)
                        e2 = e2 * 10 + (*q - '0');
                    q++;
                }
                ex += (int)(en ? -e2 : e2);
                p = q;
            }
        }
        if (end)
            *end = (char *)p;
        if (!m)
            return neg ? -0.0 : 0.0;
        int sh = 0;
        while (!(m >> 63)) {
            m <<= 1;
            sh++;
        }
        v = make_double(m, ex - sh, sticky);
        if (v == 1.0 / 0.0 || v == 0)
            errno = ERANGE;
        return neg ? -v : v;
    }
    /* decimal */
    static big D, T, R, Q;
    char dig[800];
    int nd = 0, e10 = 0, sticky = 0;
    for (int frac = 0;; p++) {
        if (*p == '.' && !frac) {
            frac = 1;
            continue;
        }
        if (!isdigit((unsigned char)*p))
            break;
        any = 1;
        if (!nd && *p == '0') {
            if (frac)
                e10--;
            continue;
        }
        if (nd < 800) {
            dig[nd++] = *p;
            if (frac)
                e10--;
        } else {
            if (*p != '0')
                sticky = 1;
            if (!frac)
                e10++;
        }
    }
    if (!any) {
        if (end)
            *end = (char *)s;
        return 0;
    }
    if (*p == 'e' || *p == 'E') {
        const char *q = p + 1;
        int en = 0;
        if (*q == '+' || *q == '-')
            en = *q++ == '-';
        if (isdigit((unsigned char)*q)) {
            long x = 0;
            while (isdigit((unsigned char)*q)) {
                if (x < 100000)
                    x = x * 10 + (*q - '0');
                q++;
            }
            e10 += (int)(en ? -x : x);
            p = q;
        }
    }
    if (end)
        *end = (char *)p;
    while (nd > 1 && dig[nd - 1] == '0') {
        nd--;
        e10++;
    }
    if (!nd)
        return neg ? -0.0 : 0.0;
    if (nd + e10 > 310) {
        errno = ERANGE;
        return neg ? -1.0 / 0.0 : 1.0 / 0.0;
    }
    if (nd + e10 < -330) {
        errno = ERANGE;
        return neg ? -0.0 : 0.0;
    }
    big_set(&D, 0);
    for (int i = 0; i < nd; i++)
        big_muladd(&D, 10, (unsigned)(dig[i] - '0'));
    if (e10 >= 0) {
        for (int i = 0; i < e10; i++)
            big_muladd(&D, 10, 0);
        v = big_double(&D, 0, sticky);
    } else {
        /* D / 10^-e10: enough bits of the quotient, and whether there is a remainder */
        big_set(&T, 1);
        for (int i = 0; i < -e10; i++)
            big_muladd(&T, 10, 0);
        int s2 = 66 + big_bits(&T) - big_bits(&D);
        if (s2 < 0)
            s2 = 0;
        int nb = big_bits(&D) + s2;
        big_set(&R, 0);
        big_set(&Q, 0);
        for (int i = nb - 1; i >= 0; i--) {
            int bit = i >= s2 ? big_bit(&D, i - s2) : 0;
            big_shl1(&R, bit);
            int q = 0;
            if (big_cmp(&R, &T) >= 0) {
                big_sub(&R, &T);
                q = 1;
            }
            big_shl1(&Q, q);
        }
        v = big_double(&Q, -s2, sticky || R.n);
    }
    if (v == 1.0 / 0.0 || v == 0)
        errno = ERANGE;
    return neg ? -v : v;
}
float strtof(const char *s, char **e) {
    return (float)strtod(s, e);
}
long double strtold(const char *s, char **e) {
    return strtod(s, e);
}
double atof(const char *s) {
    return strtod(s, 0);
}

/* ---------- sorting and searching ---------- */
static void swapb(char *a, char *b, size_t n) {
    while (n--) {
        char t = *a;
        *a++ = *b;
        *b++ = t;
    }
}
void qsort(void *base, size_t n, size_t sz, int (*cmp)(const void *, const void *)) {
    char *b = base;
    while (n > 1) {
        if (n < 8) { /* insertion sort */
            for (size_t i = 1; i < n; i++)
                for (size_t j = i; j && cmp(b + (j - 1) * sz, b + j * sz) > 0; j--)
                    swapb(b + (j - 1) * sz, b + j * sz, sz);
            return;
        }
        swapb(b, b + (n / 2) * sz, sz); /* the middle one as pivot */
        size_t i = 1, j = n - 1;
        for (;;) {
            while (i <= j && cmp(b + i * sz, b) < 0)
                i++;
            while (j >= i && cmp(b + j * sz, b) > 0)
                j--;
            if (i >= j)
                break;
            swapb(b + i * sz, b + j * sz, sz);
            i++;
            j--;
        }
        swapb(b, b + j * sz, sz);
        /* the smaller part by recursion, the larger one in the loop */
        if (j < n - j - 1) {
            qsort(b, j, sz, cmp);
            b += (j + 1) * sz;
            n -= j + 1;
        } else {
            qsort(b + (j + 1) * sz, n - j - 1, sz, cmp);
            n = j;
        }
    }
}
void *bsearch(const void *key, const void *base, size_t n, size_t sz,
              int (*cmp)(const void *, const void *)) {
    const char *b = base;
    while (n) {
        const char *m = b + (n / 2) * sz;
        int c = cmp(key, m);
        if (!c)
            return (void *)m;
        if (c > 0) {
            b = m + sz;
            n -= n / 2 + 1;
        } else
            n /= 2;
    }
    return 0;
}
static unsigned long long rnd = 1;
int rand(void) {
    rnd = rnd * 6364136223846793005ull + 1442695040888963407ull;
    return (int)(rnd >> 33) & RAND_MAX;
}
void srand(unsigned s) {
    rnd = s;
}
char *getenv(const char *n) {
    (void)n;
    return 0;
}
int system(const char *c) {
    (void)c;
    return -1;
}
