/* Host test of the decoders in XZN, see tools/xzntest.sh */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
long xt_run(const char *, long *);
void *xm(size_t n) {
    return malloc(n ? n : 1);
}
void xf(void *p) {
    (void)p;
}
void *xr(void *p, size_t n) {
    return realloc(p, n ? n : 1);
}
void xq(void *b, size_t n, size_t s, int (*c)(const void *, const void *)) {
    qsort(b, n, s, c);
}
void *vx_alloc(size_t n) {
    return calloc(1, n);
}
long vx_sys(long n, long a, long b, long c) {
    if (n == 13) {
        struct stat s;
        if (stat((char *)a, &s))
            return -1;
        ((long *)b)[0] = s.st_size;
        ((long *)b)[1] = 0;
        return 0;
    }
    if (n == 11) {
        FILE *f = fopen((char *)a, "rb");
        if (!f)
            return -1;
        long r = fread((void *)b, 1, c, f);
        fclose(f);
        return r;
    }
    if (n == 26) { /* part of a file: b points to {buffer, offset, length} */
        unsigned long *q = (unsigned long *)b;
        FILE *f = fopen((char *)a, "rb");
        if (!f)
            return -1;
        fseek(f, (long)q[1], 0);
        long r = fread((void *)q[0], 1, q[2] > (512u << 10) ? (512u << 10) : q[2], f);
        fclose(f);
        return r;
    }
    if (n == 22)
        return a ? b : 100000;
    return 0;
}
int vx_cols(void) {
    return 80;
}
int vx_rows(void) {
    return 25;
}
void vx_clear(unsigned char a) {
}
void vx_paint(int x, int y, char c, unsigned char f, unsigned char b) {
}
void vx_show(void) {
}
int vx_random(int n) {
    return 0;
}
unsigned char vx_rgb(int r, int g, int b) {
    return 16;
}
void vx_pixcell(int x, int y, int a, int b) {
}
/* HTTPS and SHA-1 for the MusicBrainz lookup: the answer from the file in $MB_JSON */
#include <openssl/sha.h>
typedef struct {
    int status;
    char err[80];
} vxh_res;
long vxh_get(const char *host, const char *path, const char *hd, char *buf, long max, vxh_res *r) {
    fprintf(stderr, "GET https://%s%s\n%s", host, path, hd);
    const char *f = getenv("MB_JSON");
    FILE *x = f ? fopen(f, "rb") : 0;
    r->err[0] = 0;
    if (!x) {
        r->status = 404;
        strcpy(buf, "{\"error\": \"Not Found\"}");
        return (long)strlen(buf);
    }
    long n = (long)fread(buf, 1, (size_t)max - 1, x);
    fclose(x);
    buf[n] = 0;
    r->status = 200;
    return n;
}
void vxh_sha1(const void *b, size_t n, unsigned char *o) {
    SHA1(b, n, o);
}
long xt_mb(const char *toc, int tracks);
int main(int ac, char **av) {
    if (ac == 4 && !strcmp(av[1], "--mb"))
        return (int)xt_mb(av[2], atoi(av[3]));
    for (int i = 1; i < ac; i++) {
        long s = 0, n = xt_run(av[i], &s);
        printf("%s %ld %lx\n", av[i], n, s);
    }
    return 0;
}
