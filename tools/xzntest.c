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
typedef struct {
    char type[48];
    char name[64];
    long metaint;
    int kbps;
} vxh_sinfo;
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
/* the radio: a recorded stream with title blocks, given out in pieces of random size */
static FILE *rx;
int vxh_open(const char *url, const char *hd, vxh_res *r, vxh_sinfo *si) {
    memset(si, 0, sizeof *si);
    rx = fopen(url, "rb");
    if (!rx)
        return -1;
    size_t l = strlen(url);
    int ogg = l > 4 && !strcmp(url + l - 4, ".ogg");
    si->metaint = ogg ? 0 : 8000;
    strcpy(si->type, ogg ? "application/ogg" : "audio/mpeg");
    return 0;
}
long vxh_read(void *b, long max) {
    if (!rx)
        return -1;
    long k = rand() % 3 ? rand() % 20000 + 1 : 0;
    if (k > max)
        k = max;
    long n = (long)fread(b, 1, (size_t)k, rx);
    return k && !n ? -1 : n;
}
void vxh_close(void) {
    if (rx)
        fclose(rx);
    rx = 0;
}
long xt_radio(const char *file, char *last);
long xt_mb(const char *toc, int tracks);
int main(int ac, char **av) {
    if (ac == 3 && !strcmp(av[1], "--radio")) {
        char t[200];
        long fr = xt_radio(av[2], t);
        printf("radio: %ld frames, last title [%s]\n", fr, t);
        return fr > 0 ? 0 : 1;
    }
    if (ac == 4 && !strcmp(av[1], "--mb"))
        return (int)xt_mb(av[2], atoi(av[3]));
    for (int i = 1; i < ac; i++) {
        long s = 0, n = xt_run(av[i], &s);
        printf("%s %ld %lx\n", av[i], n, s);
    }
    return 0;
}
