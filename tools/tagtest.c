/* Host test for sdk/examples/xzntags.h: show, change and fuzz the tags of files.
   tagtest show FILE
   tagtest set FILE OUT [title=..] [artist=..] [album=..] [genre=..] [year=..] [track=..]
   tagtest fuzz FILE N        (random damage, must neither crash nor read outside) */
#include <stdio.h>
#include <stdlib.h>
#define tg_alloc(n) calloc(1, n)
#include "../sdk/examples/xzntags.h"
typedef struct {
    unsigned char *b;
    long n;
} mem;
static long rd(void *c, void *b, long off, long n) {
    mem *m = c;
    if (off < 0 || off >= m->n)
        return 0;
    if (n > m->n - off)
        n = m->n - off;
    memcpy(b, m->b + off, (size_t)n);
    return n;
}
static int wr(void *c, const void *b, long n, int first) {
    FILE **f = c;
    (void)first;
    return fwrite(b, 1, (size_t)n, *f) == (size_t)n ? 0 : -1;
}
static int wr_null(void *c, const void *b, long n, int first) {
    (void)c, (void)b, (void)n, (void)first;
    return 0;
}
static mem load(const char *p) {
    mem m = {0, 0};
    FILE *f = fopen(p, "rb");
    if (!f)
        return m;
    fseek(f, 0, SEEK_END);
    m.n = ftell(f);
    fseek(f, 0, SEEK_SET);
    m.b = malloc((size_t)m.n + 1);
    if (fread(m.b, 1, (size_t)m.n, f) != (size_t)m.n)
        m.n = 0;
    fclose(f);
    return m;
}
static const char *names[TG_N] = {"title", "artist", "album", "genre", "year", "track"};
int main(int argc, char **argv) {
    if (argc < 3)
        return 2;
    mem m = load(argv[2]);
    tg_plan p;
    tg_vals v;
    memset(&p, 0, sizeof p);
    int k = tg_kind(argv[2]);
    if (!strcmp(argv[1], "fuzz")) {
        int n = argc > 3 ? atoi(argv[3]) : 1000;
        srand(1);
        unsigned char *orig = malloc((size_t)m.n);
        memcpy(orig, m.b, (size_t)m.n);
        int ok = 0;
        for (int i = 0; i < n; i++) {
            memcpy(m.b, orig, (size_t)m.n);
            long lim = m.n < 200000 ? m.n : 200000;
            int hits = 1 + rand() % 8;
            for (int h = 0; h < hits; h++)
                m.b[rand() % lim] = (unsigned char)rand();
            mem t = m;
            if (rand() % 4 == 0)
                t.n = rand() % m.n;
            memset(&p, 0, sizeof p);
            if (tg_load(&p, k, t.n, rd, &t, &v))
                continue;
            strcpy(v.nv[TG_TITLE], "Fuzz \xc3\xa4");
            v.ch[TG_TITLE] = 1;
            if (tg_make(&p, &v))
                continue;
            int r;
            while (!(r = tg_step(&p, rd, &t, wr_null, 0)))
                ;
            ok += r == 1;
        }
        printf("fuzz %d runs, %d written\n", n, ok);
        return 0;
    }
    if (!strcmp(argv[1], "peek")) { /* only the first N bytes, like the playlist names */
        long n = argc > 3 ? atol(argv[3]) : 262144;
        int r2 = tg_peek(&p, k, m.b, n < m.n ? n : m.n, &v);
        printf("peek %d: %s - %s\n", r2, v.v[TG_ARTIST], v.v[TG_TITLE]);
        return 0;
    }
    int r = tg_load(&p, k, m.n, rd, &m, &v);
    if (r) {
        printf("load error %d\n", r);
        return 1;
    }
    if (!strcmp(argv[1], "show")) {
        for (int f = 0; f < TG_N; f++)
            printf("%s=%s\n", names[f], v.v[f]);
        return 0;
    }
    for (int i = 4; i < argc; i++)
        for (int f = 0; f < TG_N; f++) {
            size_t l = strlen(names[f]);
            if (!strncmp(argv[i], names[f], l) && argv[i][l] == '=') {
                strcpy(v.nv[f], argv[i] + l + 1);
                v.ch[f] = 1;
            }
        }
    if ((r = tg_make(&p, &v))) {
        printf("make error %d\n", r);
        return 1;
    }
    FILE *o = fopen(argv[3], "wb");
    int steps = 0;
    while (!(r = tg_step(&p, rd, &m, wr, &o)))
        steps++;
    fclose(o);
    if (r != 1) {
        printf("step error %d\n", r);
        return 1;
    }
    printf("written %ld bytes in %d steps%s\n", p.total, steps + 1, p.fmt == TGF_OGG && p.og_next ? " (ogg pages renumbered)" : "");
    return 0;
}
