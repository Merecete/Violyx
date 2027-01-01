/* build: Violyx from its source code, without anything else. In Violyx, cc does it when it gets
 * the folder of the source instead of a C file (cc /home/violyx, or build in the Console); on
 * Linux build/host/vxbuild does the same for tests. Everything is Violyx's own: the front end and
 * vbe compile, vas assembles and links (also the kernel and Boot-Cat as UEFI program), and the
 * tools of tools/ (Python on Linux) are here in C: the font, the icons, the root certificates,
 * the packages, the signature, the disk image, the installer image, the ISO, the VDI and the
 * update file.
 *
 *   build [-k KEYFILE] [-n NOTES] [-o OUT] [-q] SOURCE
 *
 * OUT is SOURCE/build unless given. With the key (the secret update key) the kernel is signed,
 * Boot-Cat checks signatures and OUT/update gets the update (.vup and update.txt), as
 * make KEY=... and make update do. The steps are those of the Makefile; keep both in step.
 *
 * Copyright (c) 2026-2027, Merecete
 * SPDX-License-Identifier: BSD-3-Clause */
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "front/fe.h"
#include "vas.h"
#include "mbedtls/bignum.h"
#include "mbedtls/ecp.h"
#include "mbedtls/sha256.h"
#ifdef VIOLYX
#include "violyx.h"
#else
#include <dirent.h>
#include <sys/stat.h>
#include <sys/time.h>
#endif

int cc_icon(const char *path, unsigned char out[576]);
#include "../../sdk/examples/basic_net.h" /* the root of the network part of BASIC */

typedef unsigned char u8; /* u64 comes from fe.h */

/* ---------- the system underneath ---------- */
static long ms_now(void) {
#ifdef VIOLYX
    return vx_ms();
#else
    struct timeval t;
    gettimeofday(&t, 0);
    return t.tv_sec * 1000L + t.tv_usec / 1000;
#endif
}
static long fsize(const char *p) {
#ifdef VIOLYX
    vx_stat_t s;
    if (vx_stat(p, &s) < 0 || s.dir)
        return -1;
    return (long)s.size;
#else
    struct stat s;
    if (stat(p, &s) || S_ISDIR(s.st_mode))
        return -1;
    return (long)s.st_size;
#endif
}
int bld_isdir(const char *p) {
#ifdef VIOLYX
    vx_stat_t s;
    return vx_stat(p, &s) >= 0 && s.dir;
#else
    struct stat s;
    return !stat(p, &s) && S_ISDIR(s.st_mode);
#endif
}
static void mkdir1(const char *p) {
#ifdef VIOLYX
    vx_mkdir(p);
#else
    mkdir(p, 0755);
#endif
}
static void mkdirs(const char *path) {
    char b[1024];
    snprintf(b, sizeof b, "%s", path);
    for (char *s = b + 1; *s; s++)
        if (*s == '/') {
            *s = 0;
            if (!bld_isdir(b))
                mkdir1(b);
            *s = '/';
        }
    if (!bld_isdir(b))
        mkdir1(b);
}
static void random_bytes(u8 *b, int n) {
#ifdef VIOLYX
    for (int i = 0; i < n; i++)
        b[i] = (u8)vx_random(256);
#else
    FILE *f = fopen("/dev/urandom", "rb");
    if (!f || fread(b, 1, (size_t)n, f) != (size_t)n)
        for (int i = 0; i < n; i++)
            b[i] = (u8)rand();
    if (f)
        fclose(f);
#endif
}

static int quiet;
static void die(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    printf(TR("Fehler: ", "Error: "));
    vprintf(fmt, ap);
    printf("\n");
    va_end(ap);
    fflush(stdout);
    exit(1);
}
static void *xmalloc(size_t n) {
    void *p = malloc(n ? n : 1);
    if (!p)
        die(TR("zu wenig Speicher", "out of memory"));
    return p;
}
static void *xcalloc(size_t n) {
    void *p = xmalloc(n);
    memset(p, 0, n);
    return p;
}
static char *xstrdup(const char *s) {
    size_t n = strlen(s);
    char *d = xmalloc(n + 1);
    memcpy(d, s, n + 1);
    return d;
}
static char *fmt(const char *f, ...) {
    va_list ap, ap2;
    va_start(ap, f);
    va_copy(ap2, ap);
    int n = vsnprintf(0, 0, f, ap);
    va_end(ap);
    char *s = xmalloc((size_t)n + 1);
    vsnprintf(s, (size_t)n + 1, f, ap2);
    va_end(ap2);
    return s;
}

/* a whole file, with a 0 behind it; 0 when it is missing */
static u8 *read_file(const char *p, long *len) {
    long n = fsize(p);
    if (n < 0)
        return 0;
    u8 *b = xmalloc((size_t)n + 1);
#ifdef VIOLYX
    long k = 0;
    while (k < n) { /* in parts of 512 KB */
        long r = vx_read_at(p, b + k, (unsigned long)k, (size_t)(n - k > 524288 ? 524288 : n - k));
        if (r <= 0)
            break;
        k += r;
    }
    if (k != n) {
        free(b);
        return 0;
    }
#else
    FILE *f = fopen(p, "rb");
    if (!f || fread(b, 1, (size_t)n, f) != (size_t)n) {
        if (f)
            fclose(f);
        free(b);
        return 0;
    }
    fclose(f);
#endif
    b[n] = 0;
    if (len)
        *len = n;
    return b;
}
static u8 *must_read(const char *p, long *len) {
    u8 *b = read_file(p, len);
    if (!b)
        die(TR("%s fehlt", "%s is missing"), p);
    return b;
}
/* several pieces one after the other into one file */
static void write_parts(const char *p, int n, const void *const *d, const u64 *len) {
#ifdef VIOLYX
    int first = 1;
    for (int i = 0; i < n; i++) {
        u64 off = 0;
        do {
            u64 k = len[i] - off;
            if (!first && k > (1u << 20))
                k = 1u << 20; /* appending: up to 1 MB at a time */
            long r = first ? vx_write(p, (const u8 *)d[i] + off, (size_t)k)
                           : vx_append(p, (const u8 *)d[i] + off, (size_t)k);
            if (r < 0)
                die(TR("%s kann nicht geschrieben werden", "%s cannot be written"), p);
            first = 0;
            off += k;
        } while (off < len[i]);
    }
#else
    FILE *f = fopen(p, "wb");
    if (!f)
        die(TR("%s kann nicht geschrieben werden", "%s cannot be written"), p);
    for (int i = 0; i < n; i++)
        if (len[i] && fwrite(d[i], 1, (size_t)len[i], f) != len[i])
            die(TR("%s kann nicht geschrieben werden", "%s cannot be written"), p);
    if (fclose(f))
        die(TR("%s kann nicht geschrieben werden", "%s cannot be written"), p);
#endif
}
static void write_file(const char *p, const void *d, u64 n) {
    const void *dd[1] = {d};
    write_parts(p, 1, dd, &n);
}
/* only when it changed, so that the source keeps its dates (examples.h and the like) */
static void write_if_changed(const char *p, const void *d, u64 n) {
    long ol;
    u8 *o = read_file(p, &ol);
    int same = o && (u64)ol == n && !memcmp(o, d, (size_t)n);
    free(o);
    if (!same)
        write_file(p, d, n);
}

/* text as Python reads it: Windows line ends (\r\n) become \n, as when the source comes from
 * Git on Windows or from a ZIP made there */
static void crlf(char *t) {
    char *o = t;
    for (char *p = t; *p; p++)
        if (!(p[0] == '\r' && p[1] == '\n'))
            *o++ = *p;
    *o = 0;
}

/* the C files of a folder, sorted by name */
static int cmpstr(const void *a, const void *b) {
    return strcmp(*(char *const *)a, *(char *const *)b);
}
typedef struct {
    char **v;
    int n, cap;
} list;
static void ladd(list *l, char *s) {
    if (l->n == l->cap) {
        l->cap = l->cap ? l->cap * 2 : 64;
        char **v = realloc(l->v, sizeof *v * (size_t)l->cap);
        if (!v)
            die(TR("zu wenig Speicher", "out of memory"));
        l->v = v;
    }
    l->v[l->n++] = s;
}
static void cfiles(list *out, const char *root, const char *dir) {
    char *full = fmt("%s/%s", root, dir);
    list l = {0};
#ifdef VIOLYX
    static char b[65536];
    long n = vx_list_sizes(full, b, sizeof b);
    for (long i = 0; i + 9 < n;) {
        int isdir = b[i + 8];
        char *nm = b + i + 9;
        size_t k = strlen(nm);
        if (!isdir && k > 2 && !strcmp(nm + k - 2, ".c"))
            ladd(&l, fmt("%s/%s", dir, nm));
        i += 9 + (long)k + 1;
    }
#else
    DIR *d = opendir(full);
    struct dirent *e;
    while (d && (e = readdir(d))) {
        size_t k = strlen(e->d_name);
        if (k > 2 && !strcmp(e->d_name + k - 2, ".c"))
            ladd(&l, fmt("%s/%s", dir, e->d_name));
    }
    if (d)
        closedir(d);
#endif
    if (!l.n)
        die(TR("keine C-Dateien in %s", "no C files in %s"), full);
    qsort(l.v, (size_t)l.n, sizeof *l.v, cmpstr);
    for (int i = 0; i < l.n; i++)
        ladd(out, l.v[i]);
    free(l.v);
    free(full);
}

/* ---------- a growing buffer ---------- */
typedef struct {
    u8 *p;
    size_t n, cap;
} buf_t;
static void bput(buf_t *b, const void *d, size_t n) {
    if (b->n + n + 1 > b->cap) {
        size_t c = b->cap ? b->cap : 4096;
        while (c < b->n + n + 1)
            c *= 2;
        u8 *q = realloc(b->p, c);
        if (!q)
            die(TR("zu wenig Speicher", "out of memory"));
        b->p = q;
        b->cap = c;
    }
    if (n)
        memcpy(b->p + b->n, d, n);
    b->n += n;
    b->p[b->n] = 0;
}
static void bstr(buf_t *b, const char *s) {
    bput(b, s, strlen(s));
}
static void bprintf(buf_t *b, const char *f, ...) {
    char t[512];
    va_list ap;
    va_start(ap, f);
    int n = vsnprintf(t, sizeof t, f, ap);
    va_end(ap);
    if (n >= (int)sizeof t) {
        char *s = xmalloc((size_t)n + 1);
        va_start(ap, f);
        vsnprintf(s, (size_t)n + 1, f, ap);
        va_end(ap);
        bput(b, s, (size_t)n);
        free(s);
    } else
        bput(b, t, (size_t)n);
}
/* bytes as decimal numbers with commas, n per line */
static void bbytes(buf_t *b, const u8 *d, size_t n, size_t per, const char *indent, const char *end) {
    char t[8];
    for (size_t i = 0; i < n; i++) {
        if (i % per == 0)
            bstr(b, indent);
        int k = snprintf(t, sizeof t, "%d", d[i]);
        bput(b, t, (size_t)k);
        if (i % per == per - 1 || i == n - 1)
            bstr(b, end);
        else
            bput(b, ",", 1);
    }
}

/* ---------- where things are ---------- */
static char *root, *out, *ver;
static char *src(const char *rel) {
    return fmt("%s/%s", root, rel);
}
static char *outp(const char *rel) {
    return fmt("%s/%s", out, rel);
}

/* UTF-8 to CP437, as Python's encode("cp437") */
#include "../../kernel/cp437.h"
static int to_cp437(const char *s, buf_t *o) {
    const u8 *p = (const u8 *)s;
    while (*p) {
        unsigned c = *p++;
        if (c >= 0x80) {
            int k = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : 1;
            c &= 0x3F >> k;
            while (k-- && (*p & 0xC0) == 0x80)
                c = c << 6 | (*p++ & 0x3F);
            int f = -1;
            for (size_t i = 0; i < sizeof cp437_map / sizeof *cp437_map; i++)
                if (cp437_map[i].u == c)
                    f = cp437_map[i].c;
            if (f < 0)
                return -1;
            c = (unsigned)f;
        }
        u8 b = (u8)c;
        bput(o, &b, 1);
    }
    return 0;
}

/* ---------- compiling ---------- */
typedef struct {
    const char *inc[16]; /* folders below the source, "build/..." below OUT */
    const char *def[8];  /* NAME or NAME=VALUE */
    int noxmm, guard;
} flags;
static int ncompiled, nsteps;
static long t_start;
static char *inc_dir(const char *d) {
    if (!strncmp(d, "build", 5) && (d[5] == '/' || !d[5]))
        return fmt("%s%s", out, d + 5);
    return src(d);
}
/* the assembly of a C file (malloc), as cc -S with the flags */
static char *compile(const char *file, const flags *f) {
    char *path = src(file);
    ncompiled++;
    if (!quiet) {
        printf("  [%d] %s\n", ncompiled, file);
        fflush(stdout);
    }
    fe_reset(); /* "name" is found next to the file by the preprocessor itself */
    for (int i = 0; i < 16 && f->inc[i]; i++)
        pp_include_dir(inc_dir(f->inc[i]));
    for (int i = 0; i < 8 && f->def[i]; i++) {
        char *n = xstrdup(f->def[i]), *eq = strchr(n, '=');
        if (eq) {
            *eq = 0;
            pp_define(n, eq + 1);
        } else
            pp_define(n, "1");
    }
    vbe_noxmm = f->noxmm;
    vbe_stackprot = f->guard;
    size_t n;
    char *s = fe_compile(path, &n);
    if (!s)
        die(TR("%s fehlt", "%s is missing"), path);
    free(path);
    return s;
}

/* a set of assembly texts for vas */
typedef struct {
    vas_file *f;
    int n, cap;
} asmset;
static void aadd(asmset *a, const char *name, const char *text) {
    if (a->n == a->cap) {
        a->cap = a->cap ? a->cap * 2 : 64;
        vas_file *v = realloc(a->f, sizeof *v * (size_t)a->cap);
        if (!v)
            die(TR("zu wenig Speicher", "out of memory"));
        a->f = v;
    }
    a->f[a->n].name = name;
    a->f[a->n].text = text;
    a->n++;
}
static void acompile(asmset *a, const char *file, const flags *f) {
    aadd(a, file, compile(file, f));
}
static void acompile_all(asmset *a, list *files, const flags *f) {
    for (int i = 0; i < files->n; i++)
        acompile(a, files->v[i], f);
}
/* a hand-written assembly file of the source */
static void afile(asmset *a, const char *file) {
    char *p = src(file);
    aadd(a, file, (char *)must_read(p, 0));
    free(p);
}
static void afree(asmset *a, int from) {
    for (int i = from; i < a->n; i++)
        free((void *)a->f[i].text);
    a->n = from;
}

/* .incbin: "build/..." below OUT, the rest below the source; for the SDK first below sdk/ (ctx),
 * where its Makefile runs */
static int readfile(const char *name, unsigned char **data, size_t *len, void *ctx) {
    long n;
    *data = 0;
    if (ctx && name[0] != '/') {
        char *p = fmt("%s/%s/%s", root, (const char *)ctx, name);
        *data = read_file(p, &n);
        free(p);
    }
    if (!*data) {
        char *p = name[0] == '/' ? xstrdup(name) : inc_dir(name);
        *data = read_file(p, &n);
        free(p);
    }
    if (!*data)
        return -1;
    *len = (size_t)n;
    return 0;
}
static void freefile(unsigned char *d, void *ctx) {
    (void)ctx;
    free(d);
}
static u8 *link_files(asmset *a, int kernel, int pe, const char *what, size_t *len, const char *base) {
    vas_opts o;
    memset(&o, 0, sizeof o);
    o.base = kernel ? 0xffffffff80000000ull : pe ? 0x10000000ull : 0x640000400000ull;
    o.entry = pe ? "efi_main" : "_start";
    o.kernel = kernel;
    o.pe = pe;
    o.gc = !kernel; /* the kernel stays whole, as ld builds it */
    o.readfile = readfile;
    o.freefile = freefile;
    o.ctx = (void *)base;
    vas_result r;
    if (vas_build(a->f, a->n, &o, &r))
        die("%s: %s", what, r.err);
    *len = r.elf_len;
    return r.elf;
}

/* ---------- packages (sdk/mkvpk.py) ---------- */
typedef struct {
    const char *name, *title, *version, *author, *icon, *png;
    int cols, rows;
} vpkinfo;
static void fixstr(u8 *d, const char *s, int n, int cut) {
    buf_t b = {0};
    if (to_cp437(s, &b))
        die(TR("%s: Zeichen ohne CP437", "%s: a character without CP437"), s);
    if (cut && b.n > (size_t)cut)
        b.n = (size_t)cut;
    if ((int)b.n >= n)
        die(TR("zu lang: %s", "too long: %s"), s);
    memset(d, 0, (size_t)n);
    if (b.n)
        memcpy(d, b.p, b.n);
    free(b.p);
}
static void write_vpk(const char *path, const u8 *elf, size_t elen, const vpkinfo *v) {
    u8 h[256], px[576];
    memset(h, 0, sizeof h);
    int icon = 0;
    if (v->png) {
        char *p = src(v->png);
        if (cc_icon(p, px))
            die(TR("%s: kein brauchbares PNG", "%s: not a usable PNG"), p);
        free(p);
        icon = 1;
    }
    u64 l = elen + (icon ? 576 : 0);
    memcpy(h, "VPK1", 4);
    for (int i = 0; i < 4; i++)
        h[4 + i] = (u8)(l >> (8 * i));
    h[8] = (u8)v->cols, h[9] = (u8)(v->cols >> 8), h[10] = (u8)v->rows, h[11] = (u8)(v->rows >> 8);
    fixstr(h + 12, v->name, 24, 0);
    fixstr(h + 36, v->title, 24, 0);
    fixstr(h + 60, v->version ? v->version : ver, 12, 0);
    fixstr(h + 72, v->author ? v->author : "Merecete", 32, 0);
    /* the icon in text: three lines of six characters */
    const char *ic = v->icon ? v->icon : "      | [==] |      ";
    for (int i = 0; i < 3; i++) {
        const char *e = strchr(ic, '|');
        size_t k = e ? (size_t)(e - ic) : strlen(ic);
        char t[64];
        snprintf(t, sizeof t, "%.*s", (int)k, ic);
        /* six characters (not bytes) */
        int ch = 0;
        char *q = t;
        while (*q && ch < 6) {
            q++;
            while ((*q & 0xC0) == 0x80)
                q++;
            ch++;
        }
        *q = 0;
        fixstr(h + 104 + 7 * i, t, 7, 0);
        ic = e ? e + 1 : "";
    }
    if (icon) {
        memcpy(h + 128, "ICN1", 4);
        u64 at = 256 + elen;
        for (int i = 0; i < 4; i++)
            h[132 + i] = (u8)(at >> (8 * i));
    }
    const void *d[3] = {h, elf, px};
    u64 n[3] = {256, elen, icon ? 576 : 0};
    write_parts(path, 3, d, n);
}

/* ---------- generated headers ---------- */
/* build/font.h from the BDF font (tools/mkfont.py) */
static void gen_font(void) {
    char *p = src("fonts/vx-16-cp437.bdf");
    char *t = (char *)must_read(p, 0);
    crlf(t);
    static int g[256][16], have[256];
    memset(have, 0, sizeof have);
    memset(g, 0, sizeof g);
    int enc = -1, nr = -1;
    for (char *l = t; *l;) {
        char *e = strchr(l, '\n');
        if (e)
            *e = 0;
        while (*l == ' ' || *l == '\t' || *l == '\r')
            l++;
        if (!strncmp(l, "ENCODING", 8))
            enc = atoi(l + 8);
        else if (!strncmp(l, "BITMAP", 6))
            nr = 0;
        else if (!strncmp(l, "ENDCHAR", 7)) {
            if (enc >= 0 && enc < 256)
                have[enc] = 1;
            nr = -1;
        } else if (nr >= 0 && *l) {
            if (enc >= 0 && enc < 256 && nr < 16)
                g[enc][nr] = (int)strtol(l, 0, 16);
            nr++;
        }
        if (!e)
            break;
        l = e + 1;
    }
    buf_t b = {0};
    bstr(&b, "/* VX-16, the system font of Violyx (fonts/vx-16-cp437.bdf) */\nstatic const u8 font[256][16]={\n");
    for (int c = 0; c < 256; c++) {
        bstr(&b, "{");
        for (int r = 0; r < 16; r++)
            bprintf(&b, r ? ",%d" : "%d", have[c] ? g[c][r] : 0);
        bstr(&b, "},\n");
    }
    bstr(&b, "};\n");
    char *o = outp("font.h");
    write_if_changed(o, b.p, b.n);
    free(o), free(b.p), free(t), free(p);
}

/* build/appicons.h: the drawings in tools/mkicons.py, read as they are written there */
static void gen_icons(void) {
    char *p = src("tools/mkicons.py");
    char *t = (char *)must_read(p, 0);
    crlf(t);
    int col[256];
    for (int i = 0; i < 256; i++)
        col[i] = -1;
    char *c0 = strstr(t, "\nCOL = {");
    char *c1 = c0 ? strstr(c0, "\n}") : 0;
    if (!c0 || !c1)
        die("tools/mkicons.py: COL");
    for (char *q = c0; q < c1; q++) {
        /* a line comment ends at the line */
        if (*q == '#') {
            while (q < c1 && *q != '\n')
                q++;
            continue;
        }
        if (q[0] == '"' && q[1] && q[2] == '"' && q[3] == ':') {
            col[(u8)q[1]] = atoi(q + 4);
            q += 3;
        }
    }
    char *bl = strstr(t, "\nBUILTIN = [");
    char *be = bl ? strchr(bl, ']') : 0;
    if (!bl || !be)
        die("tools/mkicons.py: BUILTIN");
    buf_t b = {0};
    bstr(&b, "/* Program icons, 24x24 pixels in 256 colours, 0 is transparent. Made by tools/mkicons.py\n"
             " * from the drawings there, (c) 2026-2027 Merecete (BSD-3-Clause) */\n");
    for (char *q = bl + 12; q < be; q++) {
        if (*q != '"')
            continue;
        char *e = strchr(q + 1, '"');
        char name[32];
        snprintf(name, sizeof name, "%.*s", (int)(e - q - 1), q + 1);
        q = e;
        char key[64];
        snprintf(key, sizeof key, "ICONS[\"%s\"] = \"\"\"", name);
        char *d = strstr(t, key);
        if (!d)
            die("tools/mkicons.py: %s", name);
        d += strlen(key);
        while (*d == '\n')
            d++;
        bprintf(&b, "static const unsigned char icon_%s[576] = {\n", name);
        for (int y = 0; y < 24; y++) {
            bstr(&b, "    ");
            for (int x = 0; x < 24; x++) {
                int v = col[(u8)*d];
                if (v < 0)
                    die("tools/mkicons.py: %s %d,%d", name, x, y);
                bprintf(&b, x ? ", %d" : "%d", v);
                d++;
            }
            bstr(&b, ",\n");
            if (*d != '\n')
                die("tools/mkicons.py: %s, line %d", name, y + 1);
            d++;
        }
        bstr(&b, "};\n");
    }
    char *o = outp("appicons.h");
    write_if_changed(o, b.p, b.n);
    free(o), free(b.p), free(t), free(p);
}

/* build/ca_der.h: the root certificates (tools/mkca.py) */
static int b64v(int c) {
    if (c >= 'A' && c <= 'Z')
        return c - 'A';
    if (c >= 'a' && c <= 'z')
        return c - 'a' + 26;
    if (c >= '0' && c <= '9')
        return c - '0' + 52;
    if (c == '+')
        return 62;
    if (c == '/')
        return 63;
    return -1;
}
static void gen_ca(void) {
    char *p = src("third_party/cacert/cacert.pem");
    char *t = (char *)must_read(p, 0);
    buf_t der = {0};
    list off = {0}, len = {0};
    const char *B = "-----BEGIN CERTIFICATE-----", *E = "-----END CERTIFICATE-----";
    int count = 0;
    for (char *q = strstr(t, B); q; q = strstr(q, B)) {
        q += strlen(B);
        char *e = strstr(q, E);
        if (!e)
            break;
        size_t start = der.n;
        unsigned acc = 0;
        int bits = 0;
        for (; q < e; q++) {
            int v = b64v((u8)*q);
            if (v < 0)
                continue;
            acc = acc << 6 | (unsigned)v;
            bits += 6;
            if (bits >= 8) {
                bits -= 8;
                u8 c = (u8)(acc >> bits);
                bput(&der, &c, 1);
            }
        }
        ladd(&off, fmt("%zu", start));
        ladd(&len, fmt("%zu", der.n - start));
        count++;
        q = e;
    }
    buf_t b = {0};
    bprintf(&b, "#define CA_COUNT %d\nstatic const unsigned int ca_off[]={", count);
    for (int i = 0; i < off.n; i++)
        bprintf(&b, i ? ",%s" : "%s", off.v[i]);
    bstr(&b, "};\nstatic const unsigned int ca_len[]={");
    for (int i = 0; i < len.n; i++)
        bprintf(&b, i ? ",%s" : "%s", len.v[i]);
    bstr(&b, "};\nstatic const unsigned char ca_der[]={\n");
    bbytes(&b, der.p, der.n, 32, "", ",\n");
    bstr(&b, "};\n");
    char *o = outp("ca_der.h");
    write_if_changed(o, b.p, b.n);
    free(o), free(b.p), free(der.p), free(t), free(p);
}

/* files carried as C arrays (tools/mkccdata.py): the compiler's headers and library, the licences */
typedef struct {
    const char *path; /* as it is seen */
    const u8 *d;
    size_t n;
} cfile;
static void gen_ccdata(const char *outfile, const char *pre, const cfile *f, int n) {
    buf_t b = {0};
    bstr(&b, "/* made by tools/mkccdata.py */\n");
    bprintf(&b, "typedef struct { const char *path; const char *data; unsigned len; } %s_file;\n", pre);
    for (int i = 0; i < n; i++) {
        bprintf(&b, "static const char %s_d%d[] = {", pre, i);
        char t[8];
        for (size_t k = 0; k < f[i].n; k++) {
            int m = snprintf(t, sizeof t, "%d,", f[i].d[k]);
            bput(&b, t, (size_t)m);
        }
        bstr(&b, "0};\n");
    }
    bprintf(&b, "static const %s_file %s_files[] = {\n", pre, pre);
    for (int i = 0; i < n; i++)
        bprintf(&b, "    {\"%s\", %s_d%d, %zu},\n", f[i].path, pre, i, f[i].n);
    bstr(&b, "};\n");
    bprintf(&b, "static const int %s_nfiles = %d;\n", pre, n);
    write_if_changed(outfile, b.p, b.n);
    free(b.p);
}
/* assembly without .loc and .file lines, as mkccdata.py keeps it */
static u8 *strip_loc(const char *s, size_t *n) {
    buf_t b = {0};
    int first = 1;
    for (const char *l = s;;) {
        const char *e = strchr(l, '\n');
        size_t k = e ? (size_t)(e - l) : strlen(l);
        const char *q = l;
        while (q < l + k && (*q == ' ' || *q == '\t' || *q == '\r'))
            q++;
        if (strncmp(q, ".loc ", 5) && strncmp(q, ".file ", 6)) {
            if (!first)
                bput(&b, "\n", 1);
            bput(&b, l, k);
            first = 0;
        }
        if (!e)
            break;
        l = e + 1;
    }
    *n = b.n;
    if (!b.p)
        bput(&b, "", 0);
    return b.p;
}

static void gen_licences(void) {
    static const char *lic[][2] = {
        {"Violyx: BSD-3-Clause", "LICENSE"},
        {"Third-party components", "THIRD-PARTY-NOTICES.txt"},
        {"lwIP", "third_party/lwip/COPYING"},
        {"Mbed TLS", "third_party/mbedtls/LICENSE"},
        {"Root certificates (certifi)", "third_party/cacert/LICENSE-certifi.txt"},
        {"Realtek driver (OpenBSD rge)", "third_party/rge/LICENSE"},
        {"libvorbis", "third_party/vorbis/COPYING"},
        {"libwebp", "third_party/libwebp/COPYING"},
        {"libwebp: patent grant", "third_party/libwebp/PATENTS"},
    };
    int n = (int)(sizeof lic / sizeof *lic);
    cfile f[16];
    for (int i = 0; i < n; i++) {
        long len;
        char *p = src(lic[i][1]);
        f[i].path = lic[i][0];
        f[i].d = must_read(p, &len);
        f[i].n = (size_t)len;
        free(p);
    }
    char *o = outp("licdata.h");
    gen_ccdata(o, "lic", f, n);
    for (int i = 0; i < n; i++)
        free((void *)f[i].d);
    free(o);
}

/* sdk/examples/basic_help.h and kernel/examples.h (tools/mkbasex.py) */
static u8 *cp437_file(const char *rel, size_t *n) {
    char *p = src(rel);
    char *t = (char *)must_read(p, 0);
    crlf(t);
    buf_t b = {0};
    if (to_cp437(t, &b))
        die(TR("%s: Zeichen ohne CP437", "%s: a character without CP437"), p);
    if (!b.p)
        bput(&b, "", 0);
    free(t), free(p);
    *n = b.n;
    return b.p;
}
static void c_str(buf_t *o, const u8 *d, size_t n) {
    buf_t line = {0};
    int lines = 0;
    for (size_t i = 0; i < n; i++) {
        int ch = d[i];
        if (ch == 10) {
            bstr(&line, "\\n");
            bprintf(o, "%s\"%s\"", lines ? "\n    " : "", line.p);
            lines++;
            line.n = 0;
            line.p[0] = 0;
        } else if (ch == 34 || ch == 92) {
            char t[3] = {'\\', (char)ch, 0};
            bstr(&line, t);
        } else if (ch >= 32 && ch < 127 && !(ch == 63 && line.n && line.p[line.n - 1] == '?')) {
            char t[2] = {(char)ch, 0};
            bstr(&line, t);
        } else
            bprintf(&line, "\\x%02X\"\"", ch);
    }
    if (line.n) {
        bprintf(o, "%s\"%s\"", lines ? "\n    " : "", line.p);
        lines++;
    }
    if (!lines)
        bstr(o, "\"\"");
    free(line.p);
}
static void gen_basex(void) {
    buf_t h = {0};
    bstr(&h, "/* made by tools/mkbasex.py from sdk/examples/basic: do not change here */");
    static const char *help[2][2] = {{"hilfe.txt", "help_de"}, {"help.txt", "help_en"}};
    for (int i = 0; i < 2; i++) {
        char *rel = fmt("sdk/examples/basic/%s", help[i][0]);
        size_t n;
        u8 *d = cp437_file(rel, &n);
        bprintf(&h, "\nstatic const char %s[] =\n    ", help[i][1]);
        c_str(&h, d, n);
        bstr(&h, ";");
        free(d), free(rel);
    }
    bstr(&h, "\n");
    char *o = src("sdk/examples/basic_help.h");
    write_if_changed(o, h.p, h.n);
    free(o), free(h.p);

    static const char *ex[][3] = {
        {"LIESMICH.txt", "de", "sdk/examples/home/LIESMICH.txt"},
        {"README.txt", "en", "sdk/examples/home/README.txt"},
        {"BASIC/hallo.bas", "de", "sdk/examples/basic/hallo.bas"},
        {"BASIC/hello.bas", "en", "sdk/examples/basic/hello.bas"},
        {"BASIC/ratespiel.bas", "de", "sdk/examples/basic/ratespiel.bas"},
        {"BASIC/guess.bas", "en", "sdk/examples/basic/guess.bas"},
        {"BASIC/snake.bas", "de", "sdk/examples/basic/snake.bas"},
        {"BASIC/snake.bas", "en", "sdk/examples/basic/snake_en.bas"},
        {"BASIC/snake.png", "", "sdk/icons/snake.png"},
        {"BASIC/uhr.bas", "de", "sdk/examples/basic/uhr.bas"},
        {"BASIC/clock.bas", "en", "sdk/examples/basic/clock.bas"},
        {"BASIC/farben.bas", "de", "sdk/examples/basic/farben.bas"},
        {"BASIC/colours.bas", "en", "sdk/examples/basic/colours.bas"},
        {"BASIC/grafik.bas", "de", "sdk/examples/basic/grafik.bas"},
        {"BASIC/graphics.bas", "en", "sdk/examples/basic/graphics.bas"},
        {"BASIC/musik.bas", "de", "sdk/examples/basic/musik.bas"},
        {"BASIC/music.bas", "en", "sdk/examples/basic/music.bas"},
        {"BASIC/daten.bas", "de", "sdk/examples/basic/daten.bas"},
        {"BASIC/data.bas", "en", "sdk/examples/basic/data.bas"},
        {"BASIC/wetter.bas", "de", "sdk/examples/basic/wetter.bas"},
        {"BASIC/weather.bas", "en", "sdk/examples/basic/weather.bas"},
        {"C/hello.c", "", "sdk/examples/home/hello.c"},
        {"C/hello.png", "", "sdk/icons/hello.png"},
        {"C/worm.c", "", "sdk/examples/home/worm.c"},
        {"C/worm.png", "", "sdk/icons/snake.png"},
    };
    int ne = (int)(sizeof ex / sizeof *ex);
    buf_t k = {0};
    bstr(&k, "/* made by tools/mkbasex.py from sdk/examples: do not change here. The examples for programming\n"
             " * that Violyx puts into /home/Examples, see kernel/examples.c */");
    for (int i = 0; i < ne; i++) {
        size_t n, l = strlen(ex[i][2]);
        u8 *d;
        if (l > 4 && !strcmp(ex[i][2] + l - 4, ".png")) {
            long ln;
            char *p = src(ex[i][2]);
            d = must_read(p, &ln);
            n = (size_t)ln;
            free(p);
        } else
            d = cp437_file(ex[i][2], &n);
        bprintf(&k, "\nstatic const unsigned char ex_%d[%zu] = {\n    ", i, n);
        char t[8];
        for (size_t j = 0; j < n; j++) {
            int m = snprintf(t, sizeof t, "%d", d[j]);
            bput(&k, t, (size_t)m);
            if (j + 1 < n)
                bstr(&k, j % 24 == 23 ? ",\n    " : ", ");
        }
        bstr(&k, "};");
        free(d);
    }
    bstr(&k, "\nstatic const struct {\n    const char *path, *lang;\n    const unsigned char *data;\n"
             "    unsigned len;\n} examples[] = {");
    for (int i = 0; i < ne; i++)
        bprintf(&k, "\n    {\"%s\", \"%s\", ex_%d, sizeof ex_%d},", ex[i][0], ex[i][1], i, i);
    bstr(&k, "\n};\n#define NEXAMPLES ((int)(sizeof examples / sizeof examples[0]))\n");
    o = src("kernel/examples.h");
    write_if_changed(o, k.p, k.n);
    free(o), free(k.p);
}

/* ---------- the signature (tools/vupsign.py) ---------- */
/* Mbed TLS (boot/bc_mbed_config.h, as for Boot-Cat) needs these */
void *bc_calloc(size_t n, size_t s) {
    return calloc(n, s);
}
void kfree(void *p) {
    free(p);
}
int bc_nosnprintf(char *o, size_t n, const char *f, ...) {
    (void)f;
    if (n)
        o[0] = 0;
    return 0;
}
int bc_noprintf(const char *f, ...) {
    (void)f;
    return 0;
}
int bc_nofprintf(void *s, const char *f, ...) {
    (void)s, (void)f;
    return 0;
}
void bc_exit(int c) {
    exit(c);
}

static void hmac256(const u8 *key, size_t kl, const u8 *m1, size_t l1, const u8 *m2, size_t l2,
                    const u8 *m3, size_t l3, const u8 *m4, size_t l4, u8 out[32]) {
    u8 k[64], ip[64], op[64], h[32];
    memset(k, 0, 64);
    if (kl > 64)
        mbedtls_sha256(key, kl, k, 0);
    else
        memcpy(k, key, kl);
    for (int i = 0; i < 64; i++)
        ip[i] = k[i] ^ 0x36, op[i] = k[i] ^ 0x5c;
    mbedtls_sha256_context c;
    mbedtls_sha256_init(&c);
    mbedtls_sha256_starts(&c, 0);
    mbedtls_sha256_update(&c, ip, 64);
    if (l1)
        mbedtls_sha256_update(&c, m1, l1);
    if (l2)
        mbedtls_sha256_update(&c, m2, l2);
    if (l3)
        mbedtls_sha256_update(&c, m3, l3);
    if (l4)
        mbedtls_sha256_update(&c, m4, l4);
    mbedtls_sha256_finish(&c, h);
    mbedtls_sha256_starts(&c, 0);
    mbedtls_sha256_update(&c, op, 64);
    mbedtls_sha256_update(&c, h, 32);
    mbedtls_sha256_finish(&c, out);
    mbedtls_sha256_free(&c);
}

/* random numbers for Mbed TLS: it blinds the multiplication with them (the result stays the same) */
static int rng(void *ctx, unsigned char *b, size_t n) {
    (void)ctx;
    random_bytes(b, (int)n);
    return 0;
}
typedef struct {
    mbedtls_ecp_group g;
    mbedtls_mpi d;
    u8 dbin[32];
} key_t_;
static key_t_ key;
static int have_key;

static int hexv(int c) {
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}
static void hexstr(char *o, const u8 *d, int n) {
    static const char hx[] = "0123456789abcdef";
    for (int i = 0; i < n; i++)
        o[2 * i] = hx[d[i] >> 4], o[2 * i + 1] = hx[d[i] & 15];
    o[2 * n] = 0;
}
/* the key file, and that it belongs to system/update_key.h */
static void load_key(const char *path) {
    char *t = (char *)read_file(path, 0);
    if (!t)
        die(TR("Schlüssel %s fehlt", "key %s is missing"), path);
    char *q = strstr(t, "VIOLYX-UPDATE-KEY");
    if (!q)
        die(TR("kein Violyx-Update-Schlüssel: %s", "not a Violyx update key: %s"), path);
    q += 17;
    while (*q && hexv((u8)*q) < 0)
        q++;
    u8 d[64];
    int nh = 0;
    while (hexv((u8)q[nh]) >= 0 && nh < 128)
        nh++;
    if (nh < 1 || nh > 64)
        die(TR("kein Violyx-Update-Schlüssel: %s", "not a Violyx update key: %s"), path);
    memset(d, 0, sizeof d);
    /* right-aligned in 32 bytes */
    for (int i = 0; i < nh; i++) {
        int pos = 64 - nh + i;
        d[pos / 2] |= (u8)(hexv((u8)q[i]) << (pos & 1 ? 0 : 4));
    }
    memset(t, 0, strlen(t));
    free(t);
    mbedtls_ecp_group_init(&key.g);
    mbedtls_mpi_init(&key.d);
    memcpy(key.dbin, d, 32);
    memset(d, 0, sizeof d);
    mbedtls_ecp_point Q;
    mbedtls_ecp_point_init(&Q);
    u8 pub[65];
    size_t pl = 0;
    if (mbedtls_ecp_group_load(&key.g, MBEDTLS_ECP_DP_SECP256R1) ||
        mbedtls_mpi_read_binary(&key.d, key.dbin, 32) ||
        mbedtls_ecp_mul(&key.g, &Q, &key.d, &key.g.G, rng, 0) ||
        mbedtls_ecp_point_write_binary(&key.g, &Q, MBEDTLS_ECP_PF_UNCOMPRESSED, &pl, pub, sizeof pub))
        die(TR("der Schlüssel geht nicht", "the key does not work"));
    mbedtls_ecp_point_free(&Q);
    /* the public key of the system */
    char *kp = src("system/update_key.h");
    char *h = (char *)must_read(kp, 0);
    u8 sys[65];
    int n = 0;
    for (char *s = h; (s = strstr(s, "0x")) && n < 65; s += 2)
        if (hexv((u8)s[2]) >= 0 && hexv((u8)s[3]) >= 0)
            sys[n++] = (u8)(hexv((u8)s[2]) << 4 | hexv((u8)s[3]));
    if (n != 65 || pl != 65 || memcmp(sys, pub, 65))
        die(TR("dieser Schlüssel gehört nicht zu system/update_key.h",
               "this key does not belong to system/update_key.h"));
    free(h), free(kp);
    have_key = 1;
}
/* ECDSA P-256 over SHA-256, k after RFC 6979 as vupsign.py: r and s as 64 bytes */
static void sign(const u8 *msg, size_t n, u8 sig[64]) {
    u8 h[32], z[32], v[32], k[32], t[32];
    mbedtls_sha256(msg, n, h, 0);
    mbedtls_mpi N, Z, K, R, S, X;
    mbedtls_mpi_init(&N), mbedtls_mpi_init(&Z), mbedtls_mpi_init(&K), mbedtls_mpi_init(&R);
    mbedtls_mpi_init(&S), mbedtls_mpi_init(&X);
    mbedtls_mpi_copy(&N, &key.g.N);
    /* z = h mod N, as 32 bytes */
    mbedtls_mpi_read_binary(&Z, h, 32);
    mbedtls_mpi_mod_mpi(&X, &Z, &N);
    mbedtls_mpi_write_binary(&X, z, 32);
    memset(v, 1, 32);
    memset(k, 0, 32);
    u8 c0 = 0, c1 = 1;
    hmac256(k, 32, v, 32, &c0, 1, key.dbin, 32, z, 32, k);
    hmac256(k, 32, v, 32, 0, 0, 0, 0, 0, 0, v);
    hmac256(k, 32, v, 32, &c1, 1, key.dbin, 32, z, 32, k);
    hmac256(k, 32, v, 32, 0, 0, 0, 0, 0, 0, v);
    mbedtls_ecp_point P;
    mbedtls_ecp_point_init(&P);
    for (;;) {
        hmac256(k, 32, v, 32, 0, 0, 0, 0, 0, 0, v);
        memcpy(t, v, 32);
        mbedtls_mpi_read_binary(&K, t, 32);
        if (mbedtls_mpi_cmp_int(&K, 1) >= 0 && mbedtls_mpi_cmp_mpi(&K, &N) < 0) {
            /* r = (kG).x mod N, s = (z + r d) / k mod N */
            if (mbedtls_ecp_mul(&key.g, &P, &K, &key.g.G, rng, 0))
                die("ECDSA");
            mbedtls_mpi_mod_mpi(&R, &P.MBEDTLS_PRIVATE(X), &N);
            mbedtls_mpi_mul_mpi(&X, &R, &key.d);
            mbedtls_mpi_add_mpi(&X, &X, &Z);
            mbedtls_mpi_mod_mpi(&X, &X, &N);
            mbedtls_mpi_inv_mod(&S, &K, &N);
            mbedtls_mpi_mul_mpi(&S, &S, &X);
            mbedtls_mpi_mod_mpi(&S, &S, &N);
            if (mbedtls_mpi_cmp_int(&R, 0) && mbedtls_mpi_cmp_int(&S, 0))
                break;
        }
        hmac256(k, 32, v, 32, &c0, 1, 0, 0, 0, 0, k);
        hmac256(k, 32, v, 32, 0, 0, 0, 0, 0, 0, v);
    }
    mbedtls_mpi_write_binary(&R, sig, 32);
    mbedtls_mpi_write_binary(&S, sig + 32, 32);
    mbedtls_ecp_point_free(&P);
    mbedtls_mpi_free(&N), mbedtls_mpi_free(&Z), mbedtls_mpi_free(&K), mbedtls_mpi_free(&R);
    mbedtls_mpi_free(&S), mbedtls_mpi_free(&X);
    memset(k, 0, 32), memset(v, 0, 32);
}

/* ---------- CRC-32 (zlib) ---------- */
static uint32_t crc32_(const u8 *d, size_t n) {
    static uint32_t tab[256];
    if (!tab[1])
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t c = i;
            for (int k = 0; k < 8; k++)
                c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            tab[i] = c;
        }
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; i++)
        c = tab[(c ^ d[i]) & 255] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}
static void w16(u8 *p, u64 v) {
    p[0] = (u8)v, p[1] = (u8)(v >> 8);
}
static void w32(u8 *p, u64 v) {
    for (int i = 0; i < 4; i++)
        p[i] = (u8)(v >> (8 * i));
}
static void w64(u8 *p, u64 v) {
    for (int i = 0; i < 8; i++)
        p[i] = (u8)(v >> (8 * i));
}
static void b16(u8 *p, u64 v) {
    p[0] = (u8)(v >> 8), p[1] = (u8)v;
}
static void b32(u8 *p, u64 v) {
    for (int i = 0; i < 4; i++)
        p[i] = (u8)(v >> (24 - 8 * i));
}

/* ---------- FAT32 for the system partition (tools/mkimage.py) ---------- */
#define SEC 512
typedef struct fnode {
    char *name;
    int dir;
    const u8 *d;
    size_t n;
    struct fnode *kids, *next;
} fnode;
static fnode *fadd(fnode *root_, const char *path, const u8 *d, size_t n) {
    fnode *cur = root_;
    char *p = xstrdup(path[0] == '/' ? path + 1 : path);
    for (char *s = p;;) {
        char *e = strchr(s, '/');
        if (e)
            *e = 0;
        fnode **pp = &cur->kids, *x = 0;
        for (; *pp; pp = &(*pp)->next)
            if (!strcmp((*pp)->name, s)) {
                x = *pp;
                break;
            }
        if (!x) {
            /* sorted as Python sorts names: by bytes */
            pp = &cur->kids;
            while (*pp && strcmp((*pp)->name, s) < 0)
                pp = &(*pp)->next;
            x = xcalloc(sizeof *x);
            x->name = xstrdup(s);
            x->next = *pp;
            *pp = x;
        }
        if (!e) {
            x->d = d, x->n = n;
            break;
        }
        x->dir = 1;
        cur = x;
        s = e + 1;
    }
    free(p);
    return cur;
}
typedef struct {
    uint32_t *fat;
    int nfat, cfat;
    u8 *img;
    u64 sectors, res, fsz, data, clusters;
} fat32;
static int fat_new(fat32 *f, uint32_t v) {
    if (f->nfat == f->cfat) {
        f->cfat = f->cfat ? f->cfat * 2 : 1024;
        uint32_t *q = realloc(f->fat, sizeof *q * (size_t)f->cfat);
        if (!q)
            die(TR("zu wenig Speicher", "out of memory"));
        f->fat = q;
    }
    f->fat[f->nfat] = v;
    return f->nfat++;
}
static u8 *fat_cl(fat32 *f, int c) {
    return f->img + (f->data + (u64)(c - 2)) * SEC;
}
static int fat_alloc(fat32 *f, const u8 *d, size_t n) {
    int k = n ? (int)((n + SEC - 1) / SEC) : 1, first = f->nfat;
    for (int i = 0; i < k; i++)
        fat_new(f, i < k - 1 ? (uint32_t)(first + i + 1) : 0x0FFFFFFFu);
    if (fat_cl(f, first) + k * SEC > f->img + f->sectors * SEC)
        die(TR("die Systempartition ist zu klein", "the system partition is too small"));
    if (n)
        memcpy(fat_cl(f, first), d, n);
    return first;
}
static void fat_raw(buf_t *e, const u8 *n11, int attr, int c, u64 size) {
    u8 r[32];
    memset(r, 0, 32);
    memcpy(r, n11, 11);
    r[11] = (u8)attr;
    w16(r + 14, 0), w16(r + 16, 0x5C21), w16(r + 18, 0x5C21), w16(r + 20, (u64)c >> 16);
    w16(r + 22, 0), w16(r + 24, 0x5C21), w16(r + 26, (u64)c & 0xFFFF), w32(r + 28, size);
    bput(e, r, 32);
}
static void fat_entries(fat32 *f, fnode *dir, int parent, int me, int isroot, buf_t *e) {
    if (!isroot) {
        fat_raw(e, (const u8 *)".          ", 0x10, me, 0);
        fat_raw(e, (const u8 *)"..         ", 0x10, parent, 0);
    }
    int i = 0;
    for (fnode *x = dir->kids; x; x = x->next, i++) {
        int cl, attr;
        u64 size;
        if (x->dir) {
            cl = fat_new(f, 0x0FFFFFFFu); /* a folder takes one cluster */
            buf_t body = {0};
            fat_entries(f, x, isroot ? 0 : me, cl, 0, &body);
            if (body.n > SEC)
                die("FAT: %s", x->name);
            memcpy(fat_cl(f, cl), body.p, body.n);
            free(body.p);
            size = 0, attr = 0x10;
        } else {
            cl = fat_alloc(f, x->d, x->n);
            size = x->n, attr = 0x20;
        }
        /* a short name when the name is one, otherwise VX000001.EXT and a long name */
        const char *dot = strchr(x->name, '.');
        size_t bl = dot ? (size_t)(dot - x->name) : strlen(x->name);
        const char *ext = dot ? dot + 1 : "";
        int plain = bl <= 8 && strlen(ext) <= 3;
        for (const char *s = x->name; *s; s++)
            if (*s >= 'a' && *s <= 'z')
                plain = 0;
        if (dot && strchr(dot + 1, '.'))
            plain = 0;
        u8 sfn[12];
        memset(sfn, ' ', 11);
        if (plain) {
            memcpy(sfn, x->name, bl);
            memcpy(sfn + 8, ext, strlen(ext));
        } else {
            char t[16];
            snprintf(t, sizeof t, "VX%06d", i);
            memcpy(sfn, t, 8);
            for (int k = 0; k < 3 && ext[k]; k++)
                sfn[8 + k] = (u8)(ext[k] >= 'a' && ext[k] <= 'z' ? ext[k] - 32 : ext[k]);
            int ck = 0;
            for (int k = 0; k < 11; k++)
                ck = (((ck >> 1) | ((ck & 1) << 7)) + sfn[k]) & 255;
            /* the name in UTF-16 (ASCII here), a 0 and 0xFF up to a multiple of 13 */
            size_t nl = strlen(x->name);
            size_t ul = (nl + 1) * 2, pad = (ul + 25) / 26 * 26;
            u8 *u = xmalloc(pad);
            memset(u, 0xFF, pad);
            for (size_t k = 0; k < nl; k++)
                u[2 * k] = (u8)x->name[k], u[2 * k + 1] = 0;
            u[2 * nl] = u[2 * nl + 1] = 0;
            int parts = (int)(pad / 26);
            for (int n = parts; n >= 1; n--) {
                const u8 *q = u + (n - 1) * 26;
                u8 r[32];
                r[0] = (u8)(n | (n == parts ? 0x40 : 0));
                memcpy(r + 1, q, 10);
                r[11] = 0x0F, r[12] = 0, r[13] = (u8)ck;
                memcpy(r + 14, q + 10, 12);
                r[26] = r[27] = 0;
                memcpy(r + 28, q + 22, 4);
                bput(e, r, 32);
            }
            free(u);
        }
        fat_raw(e, sfn, attr, cl, size);
    }
}
static u8 *fat32_build(fnode *tree, u64 sectors) {
    fat32 f;
    memset(&f, 0, sizeof f);
    f.sectors = sectors;
    f.res = 32;
    u64 n = sectors - f.res;
    f.fsz = (n * 4 + SEC * 1 + 2 * 4) / (SEC + 2 * 4) + 1;
    f.data = f.res + 2 * f.fsz;
    f.clusters = sectors - f.data;
    f.img = xcalloc(sectors * SEC);
    fat_new(&f, 0x0FFFFFF8u), fat_new(&f, 0xFFFFFFFFu), fat_new(&f, 0x0FFFFFFFu);
    buf_t root_ = {0};
    fat_entries(&f, tree, 0, 0, 1, &root_);
    if (root_.n > SEC * 8)
        die("FAT: root");
    memcpy(fat_cl(&f, 2), root_.p, root_.n < SEC ? root_.n : SEC);
    for (int cur = 2, i = SEC; i < (int)root_.n; i += SEC) {
        int c = fat_new(&f, 0x0FFFFFFFu);
        f.fat[cur] = (uint32_t)c;
        memcpy(fat_cl(&f, c), root_.p + i, root_.n - (size_t)i < SEC ? root_.n - (size_t)i : SEC);
        cur = c;
    }
    free(root_.p);
    u8 *b = f.img;
    b[0] = 0xEB, b[1] = 0x58, b[2] = 0x90;
    memcpy(b + 3, "VIOLYX  ", 8);
    w16(b + 11, SEC), b[13] = 1, w16(b + 14, f.res), b[16] = 2, w16(b + 17, 0), w16(b + 19, 0);
    b[21] = 0xF8, w16(b + 22, 0), w16(b + 24, 63), w16(b + 26, 255), w32(b + 28, 0), w32(b + 32, sectors);
    w32(b + 36, f.fsz), w16(b + 40, 0), w16(b + 42, 0), w32(b + 44, 2), w16(b + 48, 1), w16(b + 50, 6);
    b[64] = 0x80, b[66] = 0x29;
    w32(b + 67, 0x56494F4C);
    memcpy(b + 71, "VIOLYX     ", 11);
    memcpy(b + 82, "FAT32   ", 8);
    b[510] = 0x55, b[511] = 0xAA;
    memcpy(b + 6 * SEC, b, SEC);
    u8 *fs = b + SEC;
    memcpy(fs, "RRaA", 4);
    memcpy(fs + 484, "rrAa", 4);
    w32(fs + 488, f.clusters - (u64)f.nfat + 2), w32(fs + 492, (u64)f.nfat);
    fs[510] = 0x55, fs[511] = 0xAA;
    memcpy(b + 7 * SEC, fs, SEC);
    for (int k = 0; k < 2; k++)
        for (int i = 0; i < f.nfat; i++)
            w32(b + (f.res + (u64)k * f.fsz) * SEC + 4 * (u64)i, f.fat[i]);
    free(f.fat);
    return b;
}

/* ---------- the disk image (tools/mkimage.py) ---------- */
#define START 2048ull
#define ESP_SEC (128ull * 1024)
#define FS_SEC (64ull * 1024)
#define TOTAL (START + ESP_SEC + FS_SEC + 2048)
static void guid4(u8 g[16]) {
    random_bytes(g, 16);
    g[6] = (u8)((g[6] & 0x0F) | 0x40);
    g[8] = (u8)((g[8] & 0x3F) | 0x80);
}
static void utf16name(u8 *d, const char *s, int max) {
    memset(d, 0, (size_t)max);
    for (int i = 0; s[i] && 2 * i + 1 < max; i++)
        d[2 * i] = (u8)s[i];
}
static u8 *make_image(const u8 *kernel, size_t kn, const u8 *efi, size_t en, const u8 *ins, size_t in) {
    fnode tree;
    memset(&tree, 0, sizeof tree);
    fadd(&tree, "/EFI/BOOT/BOOTX64.EFI", efi, en);
    fadd(&tree, "/boot/violyx.elf", kernel, kn);
    char *vs = fmt("%s\n", ver);
    fadd(&tree, "/boot/violyx.ver", (const u8 *)vs, strlen(vs));
    if (ins)
        fadd(&tree, "/boot/install.bin", ins, in);
    u8 *esp = fat32_build(&tree, ESP_SEC);
    u8 *img = xcalloc(TOTAL * SEC);
    memcpy(img + START * SEC, esp, ESP_SEC * SEC);
    free(esp);
    free(vs);
    u64 fs_lba = START + ESP_SEC;
    memcpy(img + fs_lba * SEC, "VIOFSNEW", 8);
    /* GPT */
    static const u8 esp_type[16] = {0x28, 0x73, 0x2A, 0xC1, 0x1F, 0xF8, 0xD2, 0x11,
                                    0xBA, 0x4B, 0x00, 0xA0, 0xC9, 0x3E, 0xC9, 0x3B};
    u8 *ents = xcalloc(128 * 128);
    memcpy(ents, esp_type, 16);
    guid4(ents + 16);
    w64(ents + 32, START), w64(ents + 40, START + ESP_SEC - 1);
    utf16name(ents + 56, "EFI System", 72);
    memcpy(ents + 128, "VIOLYXFSPARTITN1", 16);
    guid4(ents + 128 + 16);
    w64(ents + 128 + 32, fs_lba), w64(ents + 128 + 40, fs_lba + FS_SEC - 1);
    utf16name(ents + 128 + 56, "Violyx Daten", 72);
    uint32_t crc = crc32_(ents, 128 * 128);
    u8 disk[16];
    guid4(disk);
    for (int k = 0; k < 2; k++) {
        u64 me = k ? TOTAL - 1 : 1, alt = k ? 1 : TOTAL - 1, table = k ? TOTAL - 33 : 2;
        u8 *h = img + me * SEC;
        memcpy(h, "EFI PART", 8);
        w32(h + 8, 0x10000), w32(h + 12, 92), w32(h + 16, 0), w32(h + 20, 0);
        w64(h + 24, me), w64(h + 32, alt), w64(h + 40, 34), w64(h + 48, TOTAL - 34);
        memcpy(h + 56, disk, 16);
        w64(h + 72, table), w32(h + 80, 128), w32(h + 84, 128), w32(h + 88, crc);
        w32(h + 16, crc32_(h, 92));
        memcpy(img + table * SEC, ents, 128 * 128);
    }
    free(ents);
    u8 *mbr = img;
    static const u8 pe[8] = {0, 0, 2, 0, 0xEE, 0xFF, 0xFF, 0xFF};
    memcpy(mbr + 446, pe, 8);
    w32(mbr + 454, 1), w32(mbr + 458, TOTAL - 1 < 0xFFFFFFFFull ? TOTAL - 1 : 0xFFFFFFFFull);
    mbr[510] = 0x55, mbr[511] = 0xAA;
    return img;
}

/* the installer's copy of the image (tools/mksparse.py) */
static u8 *make_sparse(const u8 *d, u64 n, u64 *outlen) {
    typedef struct {
        u64 lba;
        uint32_t cnt, kind;
    } rec;
    rec *r = 0;
    int nr = 0, cr = 0;
    u64 data = 0;
    for (u64 i = 0; i < n;) {
        int z = 1;
        for (int b = 0; b < SEC; b++)
            if (d[i * SEC + (u64)b]) {
                z = 0;
                break;
            }
        if (z && i < START) { /* the partition tables: written by the installer itself */
            i++;
            continue;
        }
        u64 j = i;
        while (j < n && j - i < 4096) {
            int zj = 1;
            for (int b = 0; b < SEC; b++)
                if (d[j * SEC + (u64)b]) {
                    zj = 0;
                    break;
                }
            if (zj != z || (z && j < START))
                break;
            j++;
        }
        if (nr == cr) {
            cr = cr ? cr * 2 : 256;
            rec *q = realloc(r, sizeof *q * (size_t)cr);
            if (!q)
                die(TR("zu wenig Speicher", "out of memory"));
            r = q;
        }
        r[nr].lba = i, r[nr].cnt = (uint32_t)(j - i), r[nr].kind = z ? 0 : 1;
        if (!z)
            data += (j - i) * SEC;
        nr++;
        i = j;
    }
    u64 len = 24 + 16 * (u64)nr + data;
    u8 *o = xmalloc(len), *p = o;
    memcpy(p, "VIOINST1", 8);
    w64(p + 8, n), w32(p + 16, (u64)nr), w32(p + 20, 0);
    p += 24;
    for (int i = 0; i < nr; i++, p += 16)
        w64(p, r[i].lba), w32(p + 8, r[i].cnt), w32(p + 12, r[i].kind);
    for (int i = 0; i < nr; i++)
        if (r[i].kind) {
            memcpy(p, d + r[i].lba * SEC, (size_t)r[i].cnt * SEC);
            p += (size_t)r[i].cnt * SEC;
        }
    free(r);
    *outlen = len;
    return o;
}

/* ---------- the FAT12 image a firmware starts from a CD (tools/mkefiimg.py) ---------- */
static u8 *make_efiimg(const u8 *efi, size_t en, u64 *outlen) {
    u64 total = (en / SEC + 64 + 1023) / 1024 * 1024;
    if (total < 2880)
        total = 2880;
    int res = 1, nfat = 2, rootn = 224;
    u64 fsz = (total * 3 / 2 + SEC - 1) / SEC + 1;
    u64 rootsec = (u64)rootn * 32 / SEC, datasec = (u64)res + (u64)nfat * fsz + rootsec;
    u8 *img = xcalloc(total * SEC);
    u8 *bs = img;
    bs[0] = 0xEB, bs[1] = 0x3C, bs[2] = 0x90;
    memcpy(bs + 3, "BOOTCAT ", 8);
    w16(bs + 11, SEC), bs[13] = 1, w16(bs + 14, (u64)res), bs[16] = (u8)nfat, w16(bs + 17, (u64)rootn);
    w16(bs + 19, total < 65536 ? total : 0), bs[21] = 0xF0, w16(bs + 22, fsz), w16(bs + 24, 18);
    w16(bs + 26, 2), w32(bs + 28, 0), w32(bs + 32, total >= 65536 ? total : 0);
    bs[36] = 0, bs[38] = 0x29;
    w32(bs + 39, 0x0B0C47A7);
    memcpy(bs + 43, "BOOT-CAT   ", 11);
    memcpy(bs + 54, "FAT12   ", 8);
    bs[510] = 0x55, bs[511] = 0xAA;
    /* EFI, BOOT: one cluster each; then the file */
    static int fat[8192];
    memset(fat, 0, sizeof fat);
    fat[0] = 0xFF0, fat[1] = 0xFFF;
    int efi_cl = 2, boot_cl = 3, file_cl = 4;
    fat[efi_cl] = 0xFFF, fat[boot_cl] = 0xFFF;
    int n = en ? (int)((en + SEC - 1) / SEC) : 1;
    if (file_cl + n - 2 >= 4085)
        die("FAT12: Boot-Cat");
    for (int i = 0; i < n; i++)
        fat[file_cl + i] = i < n - 1 ? file_cl + i + 1 : 0xFFF;
    memcpy(img + (datasec + (u64)(file_cl - 2)) * SEC, efi, en);
    u8 r[32];
#define DIRENT(at, nm, attr, cl, size)                                                                     \
    do {                                                                                               \
        memset(r, 0, 32);                                                                              \
        memcpy(r, nm, 11);                                                                             \
        r[11] = (u8)(attr);                                                                            \
        w16(r + 26, (u64)(cl));                                                                        \
        w32(r + 28, (u64)(size));                                                                      \
        memcpy(at, r, 32);                                                                             \
    } while (0)
    u8 *root_ = img + (datasec - rootsec) * SEC;
    DIRENT(root_, "EFI        ", 0x10, efi_cl, 0);
    u8 *d1 = img + (datasec + (u64)(efi_cl - 2)) * SEC;
    DIRENT(d1, ".          ", 0x10, efi_cl, 0);
    DIRENT(d1 + 32, "..         ", 0x10, 0, 0);
    DIRENT(d1 + 64, "BOOT       ", 0x10, boot_cl, 0);
    u8 *d2 = img + (datasec + (u64)(boot_cl - 2)) * SEC;
    DIRENT(d2, ".          ", 0x10, boot_cl, 0);
    DIRENT(d2 + 32, "..         ", 0x10, efi_cl, 0);
    DIRENT(d2 + 64, "BOOTX64 EFI", 0x20, file_cl, en);
    u8 *ft = xcalloc(fsz * SEC);
    for (int c = 0; c < file_cl + n; c++) {
        int v = fat[c];
        size_t i = (size_t)c * 3 / 2;
        if (c & 1) {
            ft[i] = (u8)((ft[i] & 0x0F) | ((v << 4) & 0xF0));
            ft[i + 1] = (u8)((v >> 4) & 0xFF);
        } else {
            ft[i] = (u8)(v & 0xFF);
            ft[i + 1] = (u8)((ft[i + 1] & 0xF0) | ((v >> 8) & 0x0F));
        }
    }
    for (int k = 0; k < nfat; k++)
        memcpy(img + ((u64)res + (u64)k * fsz) * SEC, ft, fsz * SEC);
    free(ft);
    *outlen = total * SEC;
    return img;
}

/* ---------- the ISO with El Torito for UEFI (tools/mkiso.py) ---------- */
#define S2 2048ull
typedef struct {
    const char *name; /* "" for the root */
    int parent;
    u64 lba, n;
    fnode *node;
} isodir;
static u64 secs2(u64 n) {
    return n ? (n + S2 - 1) / S2 : 1;
}
static u8 stamp[7];
static int iso_rec(u8 *r, const char *name, int nl, u64 lba, u64 size, int dir) {
    int l = 33 + nl;
    l += l % 2;
    memset(r, 0, (size_t)l);
    r[0] = (u8)l;
    w32(r + 2, lba), b32(r + 6, lba), w32(r + 10, size), b32(r + 14, size);
    memcpy(r + 18, stamp, 7);
    r[25] = dir ? 2 : 0;
    w16(r + 28, 1), b16(r + 30, 1);
    r[32] = (u8)nl;
    memcpy(r + 33, name, (size_t)nl);
    return l;
}
static u8 *make_iso(fnode *tree, const u8 *efiimg, size_t efin, u64 *outlen) {
    time_t now = time(0);
    struct tm *g = gmtime(&now);
    stamp[0] = (u8)g->tm_year, stamp[1] = (u8)(g->tm_mon + 1), stamp[2] = (u8)g->tm_mday;
    stamp[3] = (u8)g->tm_hour, stamp[4] = (u8)g->tm_min, stamp[5] = (u8)g->tm_sec, stamp[6] = 0;
    isodir dirs[32];
    int nd = 1;
    dirs[0] = (isodir){"", 0, 0, 0, tree};
    for (int i = 0; i < nd; i++)
        for (fnode *x = dirs[i].node->kids; x; x = x->next)
            if (x->dir && nd < 32)
                dirs[nd++] = (isodir){x->name, i, 0, 0, x};
    u64 CAT = 19, PL = 20, PM = 21, lba = 22;
    for (int i = 0; i < nd; i++) {
        u64 used = 68;
        for (fnode *x = dirs[i].node->kids; x; x = x->next) {
            u64 l = 33 + strlen(x->name);
            l += l % 2;
            if (used % S2 + l > S2)
                used += S2 - used % S2;
            used += l;
        }
        dirs[i].lba = lba;
        dirs[i].n = secs2(used);
        lba += dirs[i].n;
    }
    /* the files, in the order of the folders */
    typedef struct {
        fnode *f;
        u64 lba;
    } ifile;
    ifile files[64];
    int nf = 0;
    for (int i = 0; i < nd; i++)
        for (fnode *x = dirs[i].node->kids; x; x = x->next)
            if (!x->dir && nf < 64) {
                files[nf].f = x;
                files[nf].lba = lba;
                nf++;
                lba += secs2(x->n);
            }
    u64 total = lba;
    u8 *img = xcalloc(total * S2);
    for (int i = 0; i < nd; i++) {
        isodir *d = &dirs[i], *p = &dirs[d->parent];
        u8 *b = img + d->lba * S2;
        u64 pos = 0;
        pos += (u64)iso_rec(b + pos, "\0", 1, d->lba, d->n * S2, 1);
        pos += (u64)iso_rec(b + pos, "\1", 1, p->lba, p->n * S2, 1);
        for (fnode *x = d->node->kids; x; x = x->next) {
            u8 r[300];
            int l;
            if (x->dir) {
                int c = 0;
                for (int k = 0; k < nd; k++)
                    if (dirs[k].node == x)
                        c = k;
                l = iso_rec(r, x->name, (int)strlen(x->name), dirs[c].lba, dirs[c].n * S2, 1);
            } else {
                u64 fl = 0;
                for (int k = 0; k < nf; k++)
                    if (files[k].f == x)
                        fl = files[k].lba;
                l = iso_rec(r, x->name, (int)strlen(x->name), fl, x->n, 0);
            }
            if (pos % S2 + (u64)l > S2)
                pos += S2 - pos % S2;
            memcpy(b + pos, r, (size_t)l);
            pos += (u64)l;
        }
    }
    /* path tables, little and big endian */
    u64 pl = 0;
    for (int le = 1; le >= 0; le--) {
        u8 *t = img + (le ? PL : PM) * S2;
        u64 o = 0;
        for (int i = 0; i < nd; i++) {
            const char *n = i ? dirs[i].name : "\0";
            int nl = i ? (int)strlen(n) : 1;
            t[o] = (u8)nl, t[o + 1] = 0;
            if (le)
                w32(t + o + 2, dirs[i].lba), w16(t + o + 6, (u64)dirs[i].parent + 1);
            else
                b32(t + o + 2, dirs[i].lba), b16(t + o + 6, (u64)dirs[i].parent + 1);
            memcpy(t + o + 8, n, (size_t)nl);
            o += 8 + (u64)nl + (u64)(nl % 2);
        }
        pl = o;
    }
    u64 efi_lba = 0;
    for (int k = 0; k < nf; k++) {
        memcpy(img + files[k].lba * S2, files[k].f->d, files[k].f->n);
        if (files[k].f->d == efiimg)
            efi_lba = files[k].lba;
    }
    u8 *pvd = img + 16 * S2;
    pvd[0] = 1;
    memcpy(pvd + 1, "CD001", 5);
    pvd[6] = 1;
    memset(pvd + 8, ' ', 64);
    memcpy(pvd + 8, "VIOLYX", 6);
    memcpy(pvd + 40, "VIOLYX", 6);
    w32(pvd + 80, total), b32(pvd + 84, total);
    w16(pvd + 120, 1), b16(pvd + 122, 1), w16(pvd + 124, 1), b16(pvd + 126, 1);
    w16(pvd + 128, S2), b16(pvd + 130, S2);
    w32(pvd + 132, pl), b32(pvd + 136, pl);
    w32(pvd + 140, PL);
    b32(pvd + 148, PM);
    iso_rec(pvd + 156, "\0", 1, dirs[0].lba, dirs[0].n * S2, 1);
    memset(pvd + 190, ' ', 128 + 256 + 128 + 111);
    char ts[64];
    snprintf(ts, sizeof ts, "%04d%02d%02d%02d%02d%02d00", g->tm_year + 1900, g->tm_mon + 1, g->tm_mday,
             g->tm_hour, g->tm_min, g->tm_sec);
    memcpy(pvd + 813, ts, 16), pvd[829] = 0;
    memcpy(pvd + 830, ts, 16), pvd[846] = 0;
    memset(pvd + 847, '0', 16), pvd[863] = 0;
    memset(pvd + 864, '0', 16), pvd[880] = 0;
    pvd[881] = 1;
    u8 *br = img + 17 * S2;
    memcpy(br, "\0CD001\1", 7);
    memcpy(br + 7, "EL TORITO SPECIFICATION", 23);
    w32(br + 71, CAT);
    memcpy(img + 18 * S2, "\xff" "CD001\1", 7);
    u8 *c = img + CAT * S2;
    c[0] = 1, c[1] = 0xEF; /* UEFI */
    memcpy(c + 4, "VIOLYX", 6);
    c[30] = 0x55, c[31] = 0xAA;
    unsigned w = 0;
    for (int o = 0; o < 32; o += 2)
        w += (unsigned)(c[o] | c[o + 1] << 8);
    w16(c + 28, (u64)((0x10000 - (w & 0xFFFF)) & 0xFFFF));
    c[32] = 0x88; /* bootable, no emulation: the FAT image with Boot-Cat */
    c[33] = 0;
    w16(c + 34, 0), c[36] = 0, c[37] = 0;
    w16(c + 38, efin / 512 < 0xFFFF ? efin / 512 : 0xFFFF);
    w32(c + 40, efi_lba);
    *outlen = total * S2;
    return img;
}

/* ---------- the VirtualBox disk (tools/mkvdi.py): header and block map, the image after it ---------- */
static u8 *vdi_header(u64 rawlen, u64 *hlen) {
    const u64 MB = 1 << 20, OB = MB, OD = 2 * MB;
    u64 blocks = rawlen / MB;
    u8 *h = xcalloc(OD);
    memcpy(h, "<<< Oracle VM VirtualBox Disk Image >>>\n", 40);
    w32(h + 64, 0xBEDA107F), w16(h + 68, 1), w16(h + 70, 1);
    w32(h + 72, 400), w32(h + 76, 2), w32(h + 80, 0);
    memcpy(h + 84, "Violyx", 6);
    w32(h + 340, OB), w32(h + 344, OD);
    w32(h + 348, 0), w32(h + 352, 0), w32(h + 356, 0), w32(h + 360, 512), w32(h + 364, 0);
    w64(h + 368, rawlen), w32(h + 376, MB), w32(h + 380, 0), w32(h + 384, blocks), w32(h + 388, blocks);
    u8 g[16];
    guid4(g); /* uuid4().bytes_le: the first three fields turned round */
    u8 le[16] = {g[3], g[2], g[1], g[0], g[5], g[4], g[7], g[6]};
    memcpy(le + 8, g + 8, 8);
    memcpy(h + 392, le, 16);
    guid4(g);
    u8 le2[16] = {g[3], g[2], g[1], g[0], g[5], g[4], g[7], g[6]};
    memcpy(le2 + 8, g + 8, 8);
    memcpy(h + 408, le2, 16);
    w32(h + 456, 0), w32(h + 460, 0), w32(h + 464, 0), w32(h + 468, 512);
    for (u64 i = 0; i < blocks; i++)
        w32(h + OB + 4 * i, i);
    *hlen = OD;
    return h;
}

/* ---------- the update (tools/vupsign.py pack) ---------- */
static void notes_of(const char *path, buf_t *o) {
    if (!path)
        return;
    char *t = (char *)must_read(path, 0);
    char *s = strstr(t, "## What's new");
    if (s) {
        s = strchr(s, '\n');
        if (!s) {
            free(t);
            return;
        }
        char *e = strstr(s, "\n## ");
        if (e)
            *e = 0;
        for (char *l = s; *l;) {
            char *nl = strchr(l, '\n');
            if (nl)
                *nl = 0;
            /* without ** and ` and the spaces at the end */
            buf_t ln = {0};
            for (char *q = l; *q; q++) {
                if (q[0] == '*' && q[1] == '*') {
                    q++;
                    continue;
                }
                if (*q == '`')
                    continue;
                bput(&ln, q, 1);
            }
            while (ln.n && (ln.p[ln.n - 1] == ' ' || ln.p[ln.n - 1] == '\t' || ln.p[ln.n - 1] == '\r'))
                ln.p[--ln.n] = 0;
            int blank = 1;
            for (size_t k = 0; k < ln.n; k++)
                if (ln.p[k] != ' ' && ln.p[k] != '\t')
                    blank = 0;
            const char *st = ln.p ? (const char *)ln.p : "";
            while (*st == ' ' || *st == '\t')
                st++;
            if (!blank && strcmp(st, "end")) {
                bput(o, ln.p, ln.n);
                bput(o, "\n", 1);
            }
            free(ln.p);
            if (!nl)
                break;
            l = nl + 1;
        }
    }
    free(t);
}
static void make_update(const u8 *kernel, size_t kn, const u8 *ins, size_t in, const char *notes) {
    buf_t nl = {0};
    notes_of(notes, &nl);
    buf_t body = {0};
    bprintf(&body, "VUP1\nversion %s\nfile boot/violyx.elf %zu\nfile boot/install.bin %zu\nnotes\n", ver, kn, in);
    if (nl.n)
        bput(&body, nl.p, nl.n);
    bstr(&body, "end\n");
    bput(&body, kernel, kn);
    bput(&body, ins, in);
    u8 sig[64];
    sign(body.p, body.n, sig);
    bput(&body, sig, 64);
    char *dir = outp("update");
    mkdirs(dir);
    char *name = fmt("Violyx_v%s.vup", ver);
    char *p = fmt("%s/%s", dir, name);
    write_file(p, body.p, body.n);
    u8 h[32];
    char hx[65];
    mbedtls_sha256(body.p, body.n, h, 0);
    hexstr(hx, h, 32);
    buf_t m = {0};
    bprintf(&m, "violyx-update 1\nversion %s\nfile %s\nsize %zu\nsha256 %s\nnotes\n", ver, name, body.n, hx);
    if (nl.n)
        bput(&m, nl.p, nl.n);
    bstr(&m, "end\n");
    sign(m.p, m.n, sig);
    char sh[129];
    hexstr(sh, sig, 64);
    bprintf(&m, "sig %s\n", sh);
    char *u = fmt("%s/update.txt", dir);
    write_file(u, m.p, m.n);
    printf("  %s\n  %s\n", p, u);
    free(u), free(m.p), free(p), free(name), free(dir), free(body.p), free(nl.p);
}

/* ---------- the steps ---------- */
static const char *I_FREE[] = {"system/cc/include-cc", "system/cc/include-free"};
static flags sys_flags(void) {
    flags f;
    memset(&f, 0, sizeof f);
    const char *inc[] = {"system", "system/web", "kernel", "build", I_FREE[0], I_FREE[1]};
    for (int i = 0; i < 6; i++)
        f.inc[i] = inc[i];
    f.def[0] = "RING3";
    f.guard = 1;
    return f;
}
static void fadd_inc(flags *f, const char *d) {
    int i = 0;
    while (i < 16 && f->inc[i])
        i++;
    if (i == 16)
        die("flags: inc");
    f->inc[i] = d;
}
static void fadd_def(flags *f, const char *d) {
    int i = 0;
    while (i < 8 && f->def[i])
        i++;
    if (i == 8)
        die("flags: def");
    f->def[i] = d;
}
static void add_umb(flags *f) {
    fadd_inc(f, "kernel/libc");
    fadd_inc(f, "third_party/mbedtls/include");
    fadd_inc(f, "kernel/mbed_port");
    fadd_def(f, "MBEDTLS_CONFIG_FILE=\"violyx_tls_config.h\"");
}
/* the C library of programs, flags as for cc's own (driver.c) */
static flags lib_flags(void) {
    flags f;
    memset(&f, 0, sizeof f);
    const char *inc[] = {"system/cc/include", I_FREE[0], I_FREE[1], "sdk", "system/cc/lib"};
    for (int i = 0; i < 5; i++)
        f.inc[i] = inc[i];
    f.def[0] = "VX_LIBC";
    return f;
}

static void step(const char *what) {
    nsteps++;
#ifndef VIOLYX
    if (getenv("VXBUILD_MEM")) { /* tests: the most memory so far */
        FILE *st = fopen("/proc/self/status", "r");
        char l[256];
        while (st && fgets(l, sizeof l, st))
            if (!strncmp(l, "VmHWM", 5))
                printf("  %s", l);
        if (st)
            fclose(st);
    }
#endif
    printf("%s (%ld s)\n", what, (ms_now() - t_start) / 1000);
    fflush(stdout);
}

/* the system programs (Makefile: SYSPROG, VPK_...) */
typedef struct {
    const char *name, *title, *src, *def;
    int cols, rows, dec, web, umb;
} sysprog;
static const sysprog SYS[] = {
    {"calc", "Rechner", "system/calc.c", 0, 40, 10, 0, 0, 0},
    {"calendar", "Kalender", "system/calendar.c", 0, 64, 17, 0, 0, 0},
    {"clock", "Uhr", "system/clock.c", 0, 30, 16, 0, 0, 0},
    {"voice", "Sprachnotizen", "system/voice.c", 0, 60, 16, 0, 0, 0},
    {"write", "Schreiben", "system/write.c", 0, 60, 15, 1, 0, 0},
    {"view", "Bildbetrachter", "system/viewer.c", 0, 42, 7, 1, 0, 0},
    {"paint", "Malen", "system/paint.c", 0, 60, 18, 1, 0, 0},
    {"files", "Dateien", "system/files.c", 0, 62, 16, 0, 0, 0},
    {"commands", "Konsole", "system/commands.c", 0, 62, 13, 1, 1, 1},
    {"web", "Violyx Browser", "system/web/browser.c", 0, 76, 20, 1, 1, 1},
    {"pong", "Pong", "system/pong.c", 0, 64, 18, 0, 0, 0},
    {"invaders", "Invaders", "system/games.c", "GAME=app_invaders", 64, 20, 0, 0, 0},
    {"chomp", "Byte-Runner", "system/games.c", "GAME=app_chomp", 42, 20, 0, 0, 0},
    {"mines", "Mines", "system/games.c", "GAME=app_mines", 50, 17, 0, 0, 0},
    {"update", "Aktualisieren", "system/update.c", 0, 68, 20, 1, 1, 1},
};
#define NSYS ((int)(sizeof SYS / sizeof *SYS))

/* everything that goes into the kernel, by name: the packages */
typedef struct {
    const char *name;
    char *path; /* the .vpk below OUT */
} pkg;
static pkg pkgs[32];
static int npkg;

static void build_sysprogs(void) {
    step(TR("Systemprogramme", "System programs"));
    flags fs = sys_flags();
    asmset rt = {0}, dec = {0}, web = {0};
    acompile(&rt, "system/rt.c", &fs);
    acompile(&rt, "kernel/str.c", &fs);
    acompile(&rt, "kernel/vfsname.c", &fs);
    acompile(&rt, "system/cc/lib/builtins.c", &fs);
    /* the decoders of pictures: decode.c and libwebp */
    flags fd = fs;
    fadd_inc(&fd, "sdk/helpers/inc");
    fadd_inc(&fd, "third_party/libwebp");
    acompile(&dec, "system/decode.c", &fd);
    flags fw = fs;
    fadd_def(&fw, "HAVE_CONFIG_H");
    fadd_inc(&fw, "sdk/helpers/inc");
    fadd_inc(&fw, "third_party/libwebp");
    fadd_def(&fw, "malloc=vxw_malloc");
    fadd_def(&fw, "calloc=vxw_calloc");
    fadd_def(&fw, "free=vxw_free");
    list wl = {0};
    cfiles(&wl, root, "third_party/libwebp/src/dec");
    cfiles(&wl, root, "third_party/libwebp/src/dsp");
    cfiles(&wl, root, "third_party/libwebp/src/utils");
    acompile_all(&dec, &wl, &fw);
    /* the internet: web/, Mbed TLS */
    flags fm = fs;
    add_umb(&fm);
    static const char *wf[] = {"system/web/http.c", "system/web/tls.c", "system/web/cookies.c", "system/web/html.c"};
    for (int i = 0; i < 4; i++)
        acompile(&web, wf[i], &fm);
    list ml = {0};
    cfiles(&ml, root, "third_party/mbedtls/library");
    acompile_all(&web, &ml, &fm);
    char *dir = outp("sys");
    mkdirs(dir);
    for (int i = 0; i < NSYS; i++) {
        const sysprog *s = &SYS[i];
        asmset a = {0};
        flags f = s->umb ? fm : fs;
        if (s->def)
            fadd_def(&f, s->def);
        acompile(&a, s->src, &f);
        int own = a.n;
        if (s->web)
            for (int k = 0; k < web.n; k++)
                aadd(&a, web.f[k].name, web.f[k].text);
        if (s->dec)
            for (int k = 0; k < dec.n; k++)
                aadd(&a, dec.f[k].name, dec.f[k].text);
        for (int k = 0; k < rt.n; k++)
            aadd(&a, rt.f[k].name, rt.f[k].text);
        size_t n;
        u8 *elf = link_files(&a, 0, 0, s->name, &n, 0);
        vpkinfo v = {s->name, s->title, 0, 0, 0, 0, s->cols, s->rows};
        char *p = fmt("%s/%s.vpk", dir, s->name);
        write_vpk(p, elf, n, &v);
        pkgs[npkg].name = s->name;
        pkgs[npkg++].path = p;
        free(elf);
        for (int k = 0; k < own; k++) /* only its own file: the shared ones are freed below */
            free((void *)a.f[k].text);
        free(a.f);
    }
    afree(&rt, 0), afree(&dec, 0), afree(&web, 0);
    free(rt.f), free(dec.f), free(web.f), free(dir);
}

/* the C library of programs as assembly (build/cc/lib) and what cc carries (build/cc/ccdata.h) */
static asmset libc;
static const char *LIBC[] = {"string", "stdlib", "stdio", "ctype", "math", "misc", "builtins", "vx"};
static void build_libc(void) {
    step(TR("C-Bibliothek", "C library"));
    flags f = lib_flags();
    char *dir = outp("cc/lib");
    mkdirs(dir);
    for (int i = 0; i < 9; i++) {
        char *file = i < 8 ? fmt("system/cc/lib/%s.c", LIBC[i]) : xstrdup("sdk/violyx.c");
        char *s = compile(file, &f);
        char *p = fmt("%s/%s.s", dir, i < 8 ? LIBC[i] : "violyx");
        write_file(p, s, strlen(s));
        aadd(&libc, fmt("%s.s", i < 8 ? LIBC[i] : "violyx"), s);
        free(p), free(file);
    }
    free(dir);
    /* ccdata.h: the headers, crt.s, fpu.s and the library */
    cfile cf[96];
    int n = 0;
    const char *hd[] = {"system/cc/include", "system/cc/include-cc", "system/cc/include-free"};
    for (int k = 0; k < 3; k++) {
        list hl = {0};
        char *full = src(hd[k]);
#ifdef VIOLYX
        static char b[65536];
        long ln = vx_list_sizes(full, b, sizeof b);
        for (long i = 0; i + 9 < ln;) {
            char *nm = b + i + 9;
            size_t kk = strlen(nm);
            if (!b[i + 8] && kk > 2 && !strcmp(nm + kk - 2, ".h"))
                ladd(&hl, xstrdup(nm));
            i += 9 + (long)kk + 1;
        }
#else
        DIR *d = opendir(full);
        struct dirent *e;
        while (d && (e = readdir(d))) {
            size_t kk = strlen(e->d_name);
            if (kk > 2 && !strcmp(e->d_name + kk - 2, ".h"))
                ladd(&hl, xstrdup(e->d_name));
        }
        if (d)
            closedir(d);
#endif
        qsort(hl.v, (size_t)hl.n, sizeof *hl.v, cmpstr);
        for (int i = 0; i < hl.n && n < 80; i++) {
            char *p = fmt("%s/%s", full, hl.v[i]);
            long ln;
            cf[n].path = fmt("/cc/include/%s", hl.v[i]);
            cf[n].d = must_read(p, &ln);
            cf[n].n = (size_t)ln;
            n++;
            free(p);
        }
        free(full);
    }
    const char *extra[][2] = {{"/cc/include/violyx.h", "sdk/violyx.h"}, {"/cc/include/chip.h", "sdk/chip.h"}};
    for (int i = 0; i < 2; i++) {
        char *p = src(extra[i][1]);
        long ln;
        cf[n].path = extra[i][0];
        cf[n].d = must_read(p, &ln);
        cf[n].n = (size_t)ln;
        n++;
        free(p);
    }
    const char *as[][2] = {{"/cc/lib/crt.s", "system/cc/lib/crt_violyx.s"}, {"/cc/lib/fpu.s", "system/cc/lib/fpu.s"}};
    for (int i = 0; i < 2; i++) {
        char *p = src(as[i][1]);
        char *t = (char *)must_read(p, 0);
        cf[n].path = as[i][0];
        cf[n].d = strip_loc(t, &cf[n].n);
        n++;
        free(t), free(p);
    }
    for (int i = 0; i < libc.n; i++) {
        cf[n].path = fmt("/cc/lib/%s", libc.f[i].name);
        cf[n].d = strip_loc(libc.f[i].text, &cf[n].n);
        n++;
    }
    /* Violyx-BASIC for cc spiel.bas: its runtime, and its network part: vxhttps with as much of
       Mbed TLS as vxh_request needs, cut out by the gc of vas (the same as in the Makefile) */
    flags fb = f;
    fadd_inc(&fb, "sdk/helpers");
    flags fr = fb;
    fadd_def(&fr, "BAS_HTTPS");
    char *basrt = compile("sdk/examples/basic_rt.h", &fr);
    flags fnet = fb;
    fadd_inc(&fnet, "third_party/mbedtls/include");
    fadd_inc(&fnet, "kernel/mbed_port");
    fadd_inc(&fnet, "build");
    fadd_def(&fnet, "MBEDTLS_CONFIG_FILE=\"violyx_tls_config.h\"");
    asmset na = {0};
    aadd(&na, "root.s", xstrdup(BAS_NETROOT));
    acompile(&na, "sdk/helpers/vxhttps.c", &fnet);
    acompile(&na, "sdk/helpers/vxogg.c", &fnet); /* its memory */
    list ml = {0};
    cfiles(&ml, root, "third_party/mbedtls/library");
    acompile_all(&na, &ml, &fnet);
    vas_result vr;
    memset(&vr, 0, sizeof vr);
    char *basnet = vas_gc_bundle(na.f, na.n, 1, "bas_netroot", &vr);
    if (!basnet)
        die("BASIC: %s", vr.err ? vr.err : "network part");
    afree(&na, 0);
    free(na.f);
    for (int k = 0; k < 2; k++) { /* for ccbasic.s, which takes them with .incbin */
        size_t ln;
        char *t = (char *)strip_loc(k ? basnet : basrt, &ln), *p = outp(k ? "cc/basic_net.txt" : "cc/basic_rt.txt");
        write_file(p, t, ln);
        free(t), free(p);
    }
    free(basrt), free(basnet);
    char *o = outp("cc/ccdata.h");
    gen_ccdata(o, "cc", cf, n);
    free(o);
    for (int i = 0; i < n; i++)
        free((void *)cf[i].d);
}
/* crt, fpu and the library, for a program of cc's kind */
static void add_libc(asmset *a) {
    afile(a, "system/cc/lib/crt_violyx.s");
    afile(a, "system/cc/lib/fpu.s");
    for (int i = 0; i < libc.n; i++)
        aadd(a, libc.f[i].name, libc.f[i].text);
}

/* cc itself: the compiler, vas, this builder and Mbed TLS for the signature */
static void build_cc(void) {
    step(TR("C-Compiler", "C compiler"));
    flags f = lib_flags();
    f.inc[0] = "system/cc/include";
    fadd_inc(&f, "system/cc");
    fadd_inc(&f, "build/cc");
    fadd_def(&f, "VIOLYX");
    static const char *cs[] = {"system/cc/front/lex.c", "system/cc/front/pp.c", "system/cc/front/parse.c",
                               "system/cc/front/gen.c", "system/cc/front/fe.c", "system/cc/driver.c",
                               "system/cc/icon.c", "system/cc/vas.c", "system/cc/vbe.c", "system/cc/basic.c",
                               "system/cc/build.c"};
    asmset a = {0};
    flags fb = f;
    fadd_inc(&fb, "boot");
    fadd_inc(&fb, "third_party/mbedtls/include");
    fadd_def(&fb, "MBEDTLS_CONFIG_FILE=\"bc_mbed_config.h\"");
    for (int i = 0; i < 11; i++)
        acompile(&a, cs[i], i == 10 ? &fb : &f);
    static const char *bm[] = {"sha256", "bignum", "bignum_core", "ecp", "ecp_curves", "ecdsa", "platform",
                               "platform_util", "constant_time", "asn1parse", "asn1write"};
    for (int i = 0; i < 11; i++) {
        char *p = fmt("third_party/mbedtls/library/%s.c", bm[i]);
        acompile(&a, p, &fb);
    }
    afile(&a, "system/cc/ccbasic.s"); /* the runtime of BASIC for its programs */
    int own = a.n;
    add_libc(&a);
    size_t n;
    u8 *elf = link_files(&a, 0, 0, "cc", &n, 0);
    vpkinfo v = {"cc", "C-Compiler", 0, 0, 0, 0, 76, 20};
    char *p = outp("sys/cc.vpk");
    write_vpk(p, elf, n, &v);
    pkgs[npkg].name = "cc";
    pkgs[npkg++].path = p;
    free(elf);
    for (int i = 0; i < own; i++)
        free((void *)a.f[i].text);
    free((void *)a.f[own].text), free((void *)a.f[own + 1].text); /* crt, fpu */
    free(a.f);
}

/* the programs of the SDK that come with Violyx (sdk/Makefile apps) */
static void build_apps(void) {
    step(TR("Beispielprogramme", "Example programs"));
    flags f = lib_flags();
    fadd_def(&f, "VIOLYX");
    fadd_inc(&f, "sdk/helpers/inc");
    fadd_inc(&f, "sdk/helpers");
    static const struct {
        const char *name, *title, *version, *icon;
        int cols, rows, big;
    } A[] = {
        {"basic", "BASIC", 0, "┌────┐|│ 10 │|└────┘", 70, 20, 2},
        {"snake", "Snake", "1.1", " ~~~~ |  ~~@ |      ", 60, 19, 0},
        {"bricks", "Bricks", "1.1", "##  ##|  ##  |  O   ", 60, 19, 0},
        {"novastrike", "Laser-Defence", 0, "  V   |  :   | /A\\ ", 60, 19, 0},
        {"xzn", "XZN", "1.4", "\\\\/ ~~ |/\\\\ ~~~|  ~~  ", 76, 20, 1},
    };
    char *dir = outp("apps");
    mkdirs(dir);
    for (int i = 0; i < 5; i++) {
        asmset a = {0};
        char *s = fmt("sdk/examples/%s.c", A[i].name);
        if (!A[i].big)
            acompile(&a, s, &f);
        else if (A[i].big == 2) {
            /* BASIC: HTTPS for HOLE$ and SENDE$, with Mbed TLS and the root certificates */
            flags fx = f;
            fadd_inc(&fx, "third_party/mbedtls/include");
            fadd_inc(&fx, "kernel/mbed_port");
            fadd_inc(&fx, "build");
            fadd_def(&fx, "MBEDTLS_CONFIG_FILE=\"violyx_tls_config.h\"");
            acompile(&a, s, &fx);
            acompile(&a, "sdk/helpers/vxhttps.c", &fx);
            acompile(&a, "sdk/helpers/vxogg.c", &fx); /* the memory of vxhttps */
            list ml = {0};
            cfiles(&ml, root, "third_party/mbedtls/library");
            acompile_all(&a, &ml, &fx);
        } else {
            /* XZN: Ogg Vorbis, HTTPS with Mbed TLS and the root certificates */
            flags fx = f;
            fadd_inc(&fx, "third_party/vorbis/include");
            fadd_inc(&fx, "third_party/vorbis/lib");
            fadd_inc(&fx, "third_party/mbedtls/include");
            fadd_inc(&fx, "kernel/mbed_port");
            fadd_inc(&fx, "build");
            fadd_def(&fx, "MBEDTLS_CONFIG_FILE=\"violyx_tls_config.h\"");
            acompile(&a, s, &fx);
            static const char *h[] = {"sdk/helpers/vxhttps.c", "sdk/helpers/vxogg.c", "sdk/helpers/vxoggframe.c"};
            for (int k = 0; k < 3; k++)
                acompile(&a, h[k], &fx);
            static const char *vb[] = {"analysis", "bitrate", "block", "codebook", "envelope", "floor0", "floor1",
                                       "info", "lpc", "lsp", "mapping0", "mdct", "psy", "registry", "res0",
                                       "sharedbook", "smallft", "vorbisenc", "window", "synthesis"};
            for (int k = 0; k < 20; k++) {
                char *p = fmt("third_party/vorbis/lib/%s.c", vb[k]);
                acompile(&a, p, &fx);
                free(p);
            }
            list ml = {0};
            cfiles(&ml, root, "third_party/mbedtls/library");
            acompile_all(&a, &ml, &fx);
        }
        int own = a.n;
        add_libc(&a);
        size_t n;
        u8 *elf = link_files(&a, 0, 0, A[i].name, &n, "sdk");
        char *png = fmt("sdk/icons/%s.png", A[i].name);
        vpkinfo v = {A[i].name, A[i].title, A[i].version ? A[i].version : "1.0", "Merecete", A[i].icon, png,
                     A[i].cols, A[i].rows};
        char *p = fmt("%s/%s.vpk", dir, A[i].name);
        write_vpk(p, elf, n, &v);
        pkgs[npkg].name = A[i].name;
        pkgs[npkg++].path = p;
        free(elf), free(png), free(s);
        for (int k = 0; k < own + 2; k++)
            free((void *)a.f[k].text);
        free(a.f);
    }
    free(dir);
}

/* build/apps.h and build/apps.s (tools/mkapps.py) */
static void gen_apps(void) {
    static const char *order[] = {"basic", "snake", "bricks", "novastrike", "xzn", "calc", "calendar",
                                  "clock", "voice", "write", "view", "paint", "files", "commands",
                                  "web", "pong", "invaders", "chomp", "mines", "cc", "update"};
    buf_t h = {0}, s = {0};
    bstr(&h, "/* made by tools/mkapps.py: the built-in packages, their bytes come from apps.s */");
    bstr(&s, "# made by tools/mkapps.py: the bytes of the built-in packages\n.section .rodata");
    for (int i = 0; i < (int)(sizeof order / sizeof *order); i++) {
        pkg *p = 0;
        for (int k = 0; k < npkg; k++)
            if (!strcmp(pkgs[k].name, order[i]))
                p = &pkgs[k];
        if (!p)
            die("%s.vpk", order[i]);
        bprintf(&h, "\nextern const unsigned char pkg_%s[%ld];", order[i], fsize(p->path));
        bprintf(&s, "\n.balign 16\n.globl pkg_%s\npkg_%s:\n    .incbin \"%s\"", order[i], order[i], p->path);
    }
    bstr(&h, "\n");
    bstr(&s, "\n.section .note.GNU-stack,\"\",@progbits\n");
    char *a = outp("apps.h"), *b = outp("apps.s");
    write_if_changed(a, h.p, h.n);
    write_if_changed(b, s.p, s.n);
    free(a), free(b), free(h.p), free(s.p);
}

/* Boot-Cat: the boot loader, a UEFI program (build/boot/BOOTX64.EFI) */
static u8 *build_bootcat(size_t *len) {
    step("Boot-Cat");
    flags f;
    memset(&f, 0, sizeof f);
    const char *inc[] = {"build", "boot", I_FREE[0], I_FREE[1]};
    for (int i = 0; i < 4; i++)
        f.inc[i] = inc[i];
    f.noxmm = 1;
    asmset a = {0};
    flags fb = f;
    if (have_key) {
        fadd_def(&fb, "BC_SIGNED");
        fadd_inc(&fb, "system");
        fadd_inc(&fb, "kernel/libc");
        fadd_inc(&fb, "third_party/mbedtls/include");
        fadd_def(&fb, "MBEDTLS_CONFIG_FILE=\"bc_mbed_config.h\"");
    }
    acompile(&a, "boot/bootcat.c", &fb);
    acompile(&a, "kernel/viofs.c", &f);
    if (have_key) {
        flags fm = f;
        fadd_inc(&fm, "kernel/libc");
        fadd_inc(&fm, "third_party/mbedtls/include");
        fadd_def(&fm, "MBEDTLS_CONFIG_FILE=\"bc_mbed_config.h\"");
        static const char *bm[] = {"sha256", "bignum", "bignum_core", "ecp", "ecp_curves", "ecdsa", "platform",
                                   "platform_util", "constant_time", "asn1parse", "asn1write"};
        for (int i = 0; i < 11; i++) {
            char *p = fmt("third_party/mbedtls/library/%s.c", bm[i]);
            acompile(&a, p, &fm);
        }
    }
    u8 *efi = link_files(&a, 0, 1, "Boot-Cat", len, 0);
    afree(&a, 0);
    free(a.f);
    char *d = outp("boot");
    mkdirs(d);
    char *p = outp("boot/BOOTX64.EFI");
    write_file(p, efi, *len);
    free(p), free(d);
    return efi;
}

/* the kernel (build/kernel.elf), signed with the key as build/violyx.elf */
static u8 *build_kernel(size_t *len) {
    step("Kernel");
    flags f;
    memset(&f, 0, sizeof f);
    const char *inc[] = {"build", "kernel/lwip_port", "kernel/libc", "third_party/lwip/src/include",
                         "third_party/mbedtls/include", "kernel/mbed_port", I_FREE[0], I_FREE[1]};
    for (int i = 0; i < 8; i++)
        f.inc[i] = inc[i];
    f.def[0] = "MBEDTLS_CONFIG_FILE=\"violyx_tls_config.h\"";
    f.noxmm = 1;
    f.guard = 1;
    asmset a = {0};
    afile(&a, "kernel/entry.s");
    afile(&a, "kernel/intro.s");
    afile(&a, "kernel/bootcat.s");
    list l = {0};
    cfiles(&l, root, "kernel");
    cfiles(&l, root, "third_party/lwip/src/core");
    cfiles(&l, root, "third_party/lwip/src/core/ipv4");
    ladd(&l, "third_party/lwip/src/netif/ethernet.c");
    static const char *km[] = {"sha256", "bignum", "bignum_core", "ecp", "ecp_curves", "ecdsa", "platform",
                               "platform_util", "constant_time", "asn1parse", "asn1write"};
    for (int i = 0; i < 11; i++)
        ladd(&l, fmt("third_party/mbedtls/library/%s.c", km[i]));
    acompile_all(&a, &l, &f);
    char *as = outp("apps.s");
    aadd(&a, "build/apps.s", (char *)must_read(as, 0));
    free(as);
    size_t n;
    u8 *elf = link_files(&a, 1, 0, "Kernel", &n, 0);
    afree(&a, 0);
    free(a.f);
    char *p = outp("kernel.elf");
    write_file(p, elf, n);
    free(p);
    if (have_key) { /* 64 bytes ECDSA over everything before, then VXKSIG01 */
        u8 *s = xmalloc(n + 72);
        memcpy(s, elf, n);
        sign(elf, n, s + n);
        memcpy(s + n + 64, "VXKSIG01", 8);
        free(elf);
        elf = s;
        n += 72;
    }
    p = outp("violyx.elf");
    write_file(p, elf, n);
    free(p);
    *len = n;
    return elf;
}

int vx_build(int argc, char **argv) {
    const char *keyf = 0, *notes = 0, *o = 0, *s = 0;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-k") && i + 1 < argc)
            keyf = argv[++i];
        else if (!strcmp(argv[i], "-n") && i + 1 < argc)
            notes = argv[++i];
        else if (!strcmp(argv[i], "-o") && i + 1 < argc)
            o = argv[++i];
        else if (!strcmp(argv[i], "-q"))
            quiet = 1;
        else if (argv[i][0] != '-' && !s)
            s = argv[i];
        else {
            printf(TR("Aufruf: build [-k SCHLÜSSEL] [-n NOTIZEN] [-o AUSGABE] [-q] QUELLORDNER\n",
                      "Usage: build [-k KEY] [-n NOTES] [-o OUT] [-q] SOURCE\n"));
            return 1;
        }
    }
    if (!s)
        s = ".";
    root = xstrdup(s);
    size_t rl = strlen(root);
    while (rl > 1 && root[rl - 1] == '/')
        root[--rl] = 0;
    out = o ? xstrdup(o) : fmt("%s/build", root);
    char *vp = src("kernel/version.h");
    char *vt = (char *)read_file(vp, 0);
    if (!vt)
        die(TR("%s ist kein Quellordner von Violyx (kernel/version.h fehlt)",
               "%s is not a source folder of Violyx (kernel/version.h is missing)"), root);
    char *q1 = strchr(vt, '"'), *q2 = q1 ? strchr(q1 + 1, '"') : 0;
    if (!q2)
        die("kernel/version.h");
    *q2 = 0;
    ver = xstrdup(q1 + 1);
    free(vt), free(vp);
    fe_file_prefix = fmt("%s/", root); /* __FILE__ relative, wherever the source is */
    t_start = ms_now();
    printf(TR("Baue Violyx %s aus %s nach %s\n", "Building Violyx %s from %s into %s\n"), ver, root, out);
    if (keyf) {
        load_key(keyf);
        printf(TR("Mit Signatur (Schlüssel passt)\n", "Signed (the key fits)\n"));
    }
    fflush(stdout);
    mkdirs(out);
    fe_init();

    step(TR("Erzeugte Dateien", "Generated files"));
    gen_font();
    gen_icons();
    gen_ca();
    gen_licences();
    gen_basex();
    build_libc();
    build_sysprogs();
    build_cc();
    build_apps();
    gen_apps();
    size_t en, kn;
    u8 *efi = build_bootcat(&en);
    u8 *kernel = build_kernel(&kn);

    step(TR("Abbilder", "Images"));
    u8 *base = make_image(kernel, kn, efi, en, 0, 0);
    u64 il;
    u8 *ins = make_sparse(base, TOTAL, &il);
    free(base);
    char *p = outp("install.bin");
    write_file(p, ins, il);
    free(p);
    u8 *img = make_image(kernel, kn, efi, en, ins, (size_t)il);
    p = outp("violyx.img");
    write_file(p, img, TOTAL * SEC);
    printf("  %s\n", p);
    free(p);
    u64 hl;
    u8 *vh = vdi_header(TOTAL * SEC, &hl);
    p = outp("violyx.vdi");
    const void *vd[2] = {vh, img};
    u64 vl[2] = {hl, TOTAL * SEC};
    write_parts(p, 2, vd, vl);
    printf("  %s\n", p);
    free(p), free(vh), free(img);
    u64 el;
    u8 *efiimg = make_efiimg(efi, en, &el);
    p = outp("boot/efi.img");
    write_file(p, efiimg, el);
    free(p);
    fnode tree;
    memset(&tree, 0, sizeof tree);
    fadd(&tree, "efi.img", efiimg, (size_t)el);
    fadd(&tree, "boot/violyx.elf", kernel, kn);
    fadd(&tree, "boot/install.bin", ins, (size_t)il);
    fadd(&tree, "EFI/BOOT/BOOTX64.EFI", efi, en);
    u64 isl;
    u8 *iso = make_iso(&tree, efiimg, (size_t)el, &isl);
    p = outp("violyx.iso");
    write_file(p, iso, isl);
    printf("  %s\n", p);
    free(p), free(iso), free(efiimg);
    if (have_key) {
        step(TR("Update", "Update"));
        make_update(kernel, kn, ins, (size_t)il, notes);
    }
    printf(TR("Fertig: %d Dateien übersetzt, %ld s\n", "Done: %d files compiled, %ld s\n"), ncompiled,
           (ms_now() - t_start) / 1000);
    fflush(stdout);
    return 0;
}
