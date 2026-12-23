/* cc: the C compiler of Violyx. chibicc (by Rui Ueyama, MIT license) reads the C file, QBE (by
 * Quentin Carbonneaux, MIT license, third_party/qbe) optimizes it and writes the assembly (see
 * chibicc/qbegen.c), vas makes the finished program out of it together with the C library, and
 * the result is packed as .vpk next to the source.
 *
 *   cc /home/spiel.c [-o /home/spiel.vpk] [-t Title] [-s 60x18] [-i icon.png] [-D NAME[=VALUE]]
 *      [-I folder] [-S] [-O0]
 *
 * -O0 makes the code without QBE, as before Violyx 0.5.2 (slower, for comparing).
 *
 * The program icon: -i gives a PNG (24x24, other sizes are scaled). Without -i, cc looks for
 * NAME.png next to the source, then in icons/ beside it and in ../icons/ (the layout of the SDK:
 * sdk/examples/snake.c and sdk/icons/snake.png), so the source code of Violyx compiles with its
 * icons as it is.
 *
 * The headers and the C library are built into the compiler, so it needs nothing else. */
#define CC_DRIVER /* the driver itself uses the C library directly */
#include "chibicc/chibicc.h"
#include "vas.h"
#include "violyx.h"
#include "ccdata.h" /* made by tools/mkccdata.py: headers and the library as assembly */

StringArray include_paths;
bool opt_fpic;
bool opt_fcommon = true;
char *base_file;

long __os_fsize(const char *path);
#define EN vx_english()
#define TR(de, en) (EN ? (en) : (de))

char *cc_embedded(char *path) {
    for (int i = 0; i < cc_nfiles; i++)
        if (!strcmp(cc_files[i].path, path)) {
            char *b = malloc(cc_files[i].len + 1);
            if (!b)
                return 0;
            memcpy(b, cc_files[i].data, cc_files[i].len);
            b[cc_files[i].len] = 0;
            return b;
        }
    return 0;
}
static const char *embedded_text(const char *path) {
    for (int i = 0; i < cc_nfiles; i++)
        if (!strcmp(cc_files[i].path, path))
            return cc_files[i].data;
    return 0;
}
bool file_exists(char *path) {
    for (int i = 0; i < cc_nfiles; i++)
        if (!strcmp(cc_files[i].path, path))
            return true;
    return __os_fsize(path) >= 0;
}

static void usage(void) {
    printf(TR("Aufruf: cc DATEI.c [MEHR.c ...] [-o PROGRAMM.vpk] [-t Titel] [-s 60x18]\n"
              "       [-i Icon.png] [-v 1.0] [-a Autor] [-saver] [-D NAME] [-I Ordner] [-S] [-O0]\n"
              "In der Konsole: cc spiel.c   danach: run spiel.vpk oder install spiel.vpk\n"
              "Das Icon (PNG, 24x24) findet cc auch ohne -i: spiel.png neben der Quelle,\n"
              "in icons/ oder ../icons/. Die Quelle kann selbst nennen, wie das Programm\n"
              "wird: #pragma vpk title \"Spiel\", size 60x18, version, author, icon,\n"
              "text, saver und source \"lib/teil.c\" für weitere C-Dateien. Header aus\n"
              "Bibliotheken anderer liegen im Ordner lib/ neben der Quelle.\n",
              "Usage: cc FILE.c [MORE.c ...] [-o PROGRAM.vpk] [-t Title] [-s 60x18]\n"
              "       [-i icon.png] [-v 1.0] [-a Author] [-saver] [-D NAME] [-I dir] [-S] [-O0]\n"
              "In the Console: cc game.c   then: run game.vpk or install game.vpk\n"
              "The icon (PNG, 24x24) is also found without -i: game.png next to the source,\n"
              "in icons/ or ../icons/. The source can say itself what the program becomes:\n"
              "#pragma vpk title \"Game\", size 60x18, version, author, icon, text, saver\n"
              "and source \"lib/part.c\" for more C files. Headers of libraries of others\n"
              "go in the folder lib/ next to the source.\n"));
    exit(1);
}
/* the 256-byte header of a .vpk, see sdk/mkvpk.py */
static const unsigned short cp437_hi[128] = {
    0xC7, 0xFC, 0xE9, 0xE2, 0xE4, 0xE0, 0xE5, 0xE7, 0xEA, 0xEB, 0xE8, 0xEF,
    0xEE, 0xEC, 0xC4, 0xC5, 0xC9, 0xE6, 0xC6, 0xF4, 0xF6, 0xF2, 0xFB, 0xF9,
    0xFF, 0xD6, 0xDC, 0xA2, 0xA3, 0xA5, 0x20A7, 0x192, 0xE1, 0xED, 0xF3, 0xFA,
    0xF1, 0xD1, 0xAA, 0xBA, 0xBF, 0x2310, 0xAC, 0xBD, 0xBC, 0xA1, 0xAB, 0xBB,
    0x2591, 0x2592, 0x2593, 0x2502, 0x2524, 0x2561, 0x2562, 0x2556, 0x2555, 0x2563, 0x2551, 0x2557,
    0x255D, 0x255C, 0x255B, 0x2510, 0x2514, 0x2534, 0x252C, 0x251C, 0x2500, 0x253C, 0x255E, 0x255F,
    0x255A, 0x2554, 0x2569, 0x2566, 0x2560, 0x2550, 0x256C, 0x2567, 0x2568, 0x2564, 0x2565, 0x2559,
    0x2558, 0x2552, 0x2553, 0x256B, 0x256A, 0x2518, 0x250C, 0x2588, 0x2584, 0x258C, 0x2590, 0x2580,
    0x3B1, 0xDF, 0x393, 0x3C0, 0x3A3, 0x3C3, 0xB5, 0x3C4, 0x3A6, 0x398, 0x3A9, 0x3B4,
    0x221E, 0x3C6, 0x3B5, 0x2229, 0x2261, 0xB1, 0x2265, 0x2264, 0x2320, 0x2321, 0xF7, 0x2248,
    0xB0, 0x2219, 0xB7, 0x221A, 0x207F, 0xB2, 0x25A0, 0xA0};
/* UTF-8 (a source from Linux) becomes CP437 like in all of Violyx; other bytes stay as they are */
static void put_str(unsigned char *h, const char *s, int n) {
    const unsigned char *p = (const unsigned char *)s;
    for (int k = 0; *p && k < n - 1; k++) {
        unsigned c = *p++;
        if ((c & 0xE0) == 0xC0 && (p[0] & 0xC0) == 0x80)
            c = (c & 31) << 6 | (*p++ & 63);
        else if ((c & 0xF0) == 0xE0 && (p[0] & 0xC0) == 0x80 && (p[1] & 0xC0) == 0x80)
            c = (c & 15) << 12 | (p[0] & 63) << 6 | (p[1] & 63), p += 2;
        else {
            h[k] = (unsigned char)c;
            continue;
        }
        h[k] = '?';
        for (int i = 0; i < 128; i++)
            if (cp437_hi[i] == c)
                h[k] = (unsigned char)(128 + i);
    }
}

int cc_icon(const char *path, unsigned char out[576]);

/* ---------- the memory of the compiler ----------
 * chibicc never frees anything. Its memory comes from blocks of 8 MB here, cut off one after the
 * other; after each C file all blocks go back at once (ar_release), so a program of many files
 * needs no more memory than its biggest file. */
static void cc_report(const char *s);
#define AR_BLK ((size_t)8 << 20)
typedef struct ablk {
    struct ablk *next;
    char *end;
} ablk;
static ablk *ar_list, *ar_mark;
static char *ar_cur, *ar_end, *ar_mcur, *ar_mend;
static void ar_oom(void) {
    printf(TR("Zu wenig Speicher: die Datei ist zu groß für den Compiler\n",
              "Out of memory: the file is too big for the compiler\n"));
    cc_report(TR("ERR 0\tZu wenig Speicher\n", "ERR 0\tOut of memory\n"));
    exit(1);
}
static ablk *ar_mine(void *p) { /* the block of a piece, 0 if it is from the C library */
    for (ablk *b = ar_list; b; b = b->next)
        if ((char *)p > (char *)b && (char *)p < b->end)
            return b;
    return 0;
}
void *cc_malloc(size_t n) {
    n = (n + 15) & ~(size_t)15;
    if (n > AR_BLK / 8) { /* a big piece gets a block of its own */
        ablk *b = malloc(n + 16);
        if (!b)
            ar_oom();
        b->next = ar_list, ar_list = b, b->end = (char *)b + n + 16;
        return (char *)b + 16;
    }
    if ((size_t)(ar_end - ar_cur) < n) {
        ablk *b = malloc(AR_BLK);
        if (!b)
            ar_oom();
        b->next = ar_list, ar_list = b, b->end = (char *)b + AR_BLK;
        ar_cur = (char *)b + 16, ar_end = b->end;
    }
    void *p = ar_cur;
    ar_cur += n;
    return p;
}
void *cc_calloc(size_t n, size_t s) {
    void *p = cc_malloc(n * s);
    memset(p, 0, n * s);
    return p;
}
void *cc_realloc(void *p, size_t n) {
    if (!p)
        return cc_malloc(n);
    ablk *b = ar_mine(p);
    if (!b) { /* from the C library (rare) */
        void *q = realloc(p, n);
        if (!q)
            ar_oom();
        return q;
    }
    /* the old size is not kept: copy what can be there, up to the end of its block */
    void *q = cc_malloc(n);
    size_t c = (size_t)(b->end - (char *)p);
    memmove(q, p, c < n ? c : n); /* q can lie right behind p */
    return q;
}
void cc_free(void *p) {
    if (p && !ar_mine(p))
        free(p);
}
char *cc_strndup(const char *s, size_t n) {
    size_t l = 0;
    while (l < n && s[l])
        l++;
    char *d = cc_malloc(l + 1);
    memcpy(d, s, l);
    d[l] = 0;
    return d;
}
char *cc_strdup(const char *s) {
    return cc_strndup(s, (size_t)-1);
}
static void ar_set_mark(void) {
    ar_mark = ar_list, ar_mcur = ar_cur, ar_mend = ar_end;
}
static void ar_release(void) {
    while (ar_list != ar_mark) {
        ablk *b = ar_list;
        ar_list = b->next;
        free(b);
    }
    ar_cur = ar_mcur, ar_end = ar_mend;
}

/* -E FILE: the result for Write (F8): "OK", or "ERR line<TAB>message" for the first error in the
 * source file (line 0 when it is in another file). -r: start the program right after building,
 * without waiting for Enter; on an error the window closes, Write shows it at its line. */
static char *cc_result;
static int cc_run;
static void cc_report(const char *s) {
    if (!cc_result)
        return;
    FILE *f = fopen(cc_result, "w");
    if (f) {
        fputs(s, f);
        fclose(f);
    }
}
void cc_report_error(char *filename, int line_no, char *fmt, va_list ap) {
    static int done;
    if (!cc_result || done)
        return;
    done = 1;
    char m[300], r[400];
    vsnprintf(m, sizeof m, fmt, ap);
    int own = filename && base_file && !strcmp(filename, base_file);
    if (own || !filename)
        snprintf(r, sizeof r, "ERR %d\t%s\n", own ? line_no : 0, m);
    else
        snprintf(r, sizeof r, "ERR 0\t%s:%d: %s\n", basename(strdup(filename)), line_no, m);
    cc_report(r);
}

/* "60x18" into cols and rows; 0 = a valid size */
static int parse_size(const char *a, int *cols, int *rows) {
    char *x;
    int c = (int)strtol(a, &x, 10), r = *x == 'x' ? atoi(x + 1) : *rows;
    if (c < 20 || c > 76 || r < 5 || r > 20)
        return 1;
    *cols = c, *rows = r;
    return 0;
}
/* The settings in the source itself, so that "cc game.c" and F8 in Write make the whole program:
 *   #pragma vpk title "Space Trader"   size 76x20   version "1.2.2"   author "Merecete"
 *   #pragma vpk icon "pictures/game.png" (from the folder of the source)   #pragma vpk saver
 * Given on the command line, an option wins. The compiler itself skips these lines. */
static char *pv_title, *pv_version, *pv_author, *pv_icon, *pv_size, *pv_text;
static int pv_saver;
static char *srcs[96]; /* the C files of the program: the first one, then cc a.c b.c and #pragma vpk source */
static int nsrc;
static char *pv_value(char *p) { /* "text" or a word */
    while (*p == ' ' || *p == '\t')
        p++;
    char *e;
    if (*p == '"') {
        e = strchr(++p, '"');
        if (!e)
            return 0;
    } else
        for (e = p; *e && *e != ' ' && *e != '\t' && *e != '\r' && *e != '\n'; e++)
            ;
    return strndup(p, (size_t)(e - p));
}
static void read_pragmas(const char *in) {
    FILE *f = fopen(in, "r");
    if (!f)
        return;
    char l[512];
    for (int n = 0; n < 400 && fgets(l, sizeof l, f); n++) { /* at the start of the file */
        char *p = l;
        while (*p == ' ' || *p == '\t')
            p++;
        if (*p != '#')
            continue;
        for (p++; *p == ' ' || *p == '\t'; p++)
            ;
        if (strncmp(p, "pragma", 6))
            continue;
        for (p += 6; *p == ' ' || *p == '\t'; p++)
            ;
        if (strncmp(p, "vpk", 3) || (p[3] != ' ' && p[3] != '\t'))
            continue;
        for (p += 3; *p == ' ' || *p == '\t'; p++)
            ;
        char **to = !strncmp(p, "title", 5)     ? &pv_title
                    : !strncmp(p, "version", 7) ? &pv_version
                    : !strncmp(p, "author", 6)  ? &pv_author
                    : !strncmp(p, "icon", 4)    ? &pv_icon
                    : !strncmp(p, "size", 4)    ? &pv_size
                    : !strncmp(p, "text", 4)    ? &pv_text
                                                : 0;
        if (!strncmp(p, "saver", 5))
            pv_saver = 1;
        if (!strncmp(p, "source", 6)) { /* #pragma vpk source "lib/a.c" "lib/b.c" ...: from the folder */
            char *d = dirname(strdup(in));
            for (p += 6; nsrc < 96;) {
                while (*p == ' ' || *p == '\t')
                    p++;
                if (!*p || *p == '\r' || *p == '\n' || *p == '/')
                    break;
                char *v = pv_value(p);
                if (!v || !*v)
                    break;
                p += strlen(v) + (*p == '"' ? 2 : 0);
                if (v[0] == '/')
                    srcs[nsrc++] = v;
                else {
                    srcs[nsrc] = malloc(strlen(d) + strlen(v) + 2);
                    sprintf(srcs[nsrc++], "%s/%s", d, v);
                }
            }
            continue;
        }
        if (!to)
            continue;
        while (*p && *p != ' ' && *p != '\t')
            p++;
        *to = pv_value(p);
    }
    fclose(f);
}

int main(int argc, char **argv) {
    char *in = 0, *out = 0, *title = 0, *icon = 0, *version = 0, *author = 0, *defs[32];
    int ndef = 0, cols = 76, rows = 20, keep_s = 0, saver = 0, sized = 0;
    for (int i = 1; i < argc; i++) {
        char *a = argv[i];
        if (!strcmp(a, "-o") && i + 1 < argc)
            out = argv[++i];
        else if (!strcmp(a, "-v") && i + 1 < argc)
            version = argv[++i];
        else if (!strcmp(a, "-a") && i + 1 < argc)
            author = argv[++i];
        else if (!strcmp(a, "-saver"))
            saver = 1;
        else if (!strcmp(a, "-t") && i + 1 < argc)
            title = argv[++i];
        else if (!strcmp(a, "-i") && i + 1 < argc)
            icon = argv[++i];
        else if (!strcmp(a, "-s") && i + 1 < argc) {
            if (parse_size(argv[++i], &cols, &rows)) {
                printf(TR("Fenstergröße: 20-76 Spalten, 5-20 Zeilen\n",
                          "Window size: 20-76 columns, 5-20 rows\n"));
                exit(1);
            }
            sized = 1;
        } else if (!strncmp(a, "-D", 2) && ndef < 32)
            defs[ndef++] = a[2] ? a + 2 : (i + 1 < argc ? argv[++i] : "");
        else if (!strncmp(a, "-I", 2))
            strarray_push(&include_paths, a[2] ? a + 2 : (i + 1 < argc ? argv[++i] : "."));
        else if (!strcmp(a, "-S"))
            keep_s = 1;
        else if (!strcmp(a, "-O0")) /* without the optimizer QBE, as before 0.5.2 */
            opt_qbe = false;
        else if (!strcmp(a, "-E") && i + 1 < argc)
            cc_result = argv[++i];
        else if (!strcmp(a, "-r"))
            cc_run = 1;
        else if (a[0] == '-')
            usage();
        else if (!in)
            in = a;
        else if (nsrc < 95)
            srcs[1 + nsrc++] = a; /* more files after the first one */
    }
    if (!in)
        usage();
    srcs[0] = in, nsrc++;
    read_pragmas(in);
    if (!title)
        title = pv_title;
    if (!version)
        version = pv_version;
    if (!author)
        author = pv_author;
    saver |= pv_saver;
    if (!sized && pv_size && parse_size(pv_size, &cols, &rows))
        printf(TR("#pragma vpk size %s: 20-76 Spalten, 5-20 Zeilen, nehme 76x20\n",
                  "#pragma vpk size %s: 20-76 columns, 5-20 rows, taking 76x20\n"),
               pv_size);
    if (!icon && pv_icon) { /* from the folder of the source */
        char *d = dirname(strdup(in));
        icon = pv_icon[0] == '/' ? pv_icon : malloc(strlen(d) + strlen(pv_icon) + 2);
        if (icon != pv_icon)
            sprintf(icon, "%s/%s", d, pv_icon);
    }
    size_t il = strlen(in);
    if (il < 3 || strcmp(in + il - 2, ".c")) {
        printf(TR("%s: eine C-Datei (.c) angeben\n", "%s: give a C file (.c)\n"), in);
        exit(1);
    }
    /* program name from the file name */
    char *bn = basename(strdup(in));
    char name[24], deftitle[24];
    int k = 0;
    for (char *p = bn; *p && *p != '.' && k < 23; p++) {
        char c = *p;
        if (c >= 'A' && c <= 'Z')
            c = (char)(c + 32);
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_'))
            c = '_';
        name[k] = c;
        deftitle[k] = *p;
        k++;
    }
    name[k] = deftitle[k] = 0;
    if (!k)
        strcpy(name, "program"), strcpy(deftitle, "Program");
    if (!title)
        title = deftitle;
    if (!out) {
        out = malloc(il + 3); /* "x.c" becomes "x.vpk": two more bytes */
        memcpy(out, in, il - 2);
        strcpy(out + il - 2, ".vpk");
    }

    printf(TR("Übersetze %s ...\n", "Compiling %s ...\n"), in);
    long t0 = vx_ms();
    /* the compiler: the folder of the file, then the built-in headers */
    char *sdir = dirname(strdup(in)), *ldir = malloc(strlen(sdir) + 5);
    sprintf(ldir, "%s/lib", sdir); /* libraries of others, next to the source */
    int fslot = include_paths.len; /* the folder of the file being compiled (a library's own) */
    strarray_push(&include_paths, sdir);
    strarray_push(&include_paths, sdir);
    strarray_push(&include_paths, ldir);
    strarray_push(&include_paths, "/cc/include");
    init_macros();
    undef_macro("__linux");
    undef_macro("__linux__");
    undef_macro("__gnu_linux__");
    undef_macro("__unix");
    undef_macro("__unix__");
    define_macro("__violyx__", "1");
    define_macro("VX_LIBC", "1");
    for (int i = 0; i < ndef; i++) {
        char *eq = strchr(defs[i], '=');
        if (eq)
            define_macro(strndup(defs[i], (size_t)(eq - defs[i])), eq + 1);
        else
            define_macro(defs[i], "1");
    }
    base_file = in;
    init_keywords(); /* the tables that stay for all files, then the mark for ar_release */
    init_typenames();
    ar_set_mark();
    char *srcas[96];
    char *as = 0;
    size_t asl = 0;
    for (int f = 0; f < nsrc; f++) {
        if (f) { /* the next file starts with nothing of the one before */
            printf("  %s\n", srcs[f]);
            reset_macros();
            reset_scope();
            init_macros();
            undef_macro("__linux");
            undef_macro("__linux__");
            undef_macro("__gnu_linux__");
            undef_macro("__unix");
            undef_macro("__unix__");
            define_macro("__violyx__", "1");
            define_macro("VX_LIBC", "1");
            for (int i = 0; i < ndef; i++) {
                char *eq = strchr(defs[i], '=');
                if (eq)
                    define_macro(strndup(defs[i], (size_t)(eq - defs[i])), eq + 1);
                else
                    define_macro(defs[i], "1");
            }
        }
        include_paths.data[fslot] = dirname(strdup(srcs[f]));
        Token *tok = tokenize_file(srcs[f]);
        if (!tok) {
            printf(TR("%s: Datei nicht gefunden\n", "%s: file not found\n"), srcs[f]);
            char m[300];
            snprintf(m, sizeof m, TR("ERR 0\t%s: Datei nicht gefunden\n", "ERR 0\t%s: file not found\n"),
                     srcs[f]);
            cc_report(m);
            exit(1);
        }
        tok = preprocess(tok);
        Obj *prog = parse(tok);
        FILE *o = open_memstream(&srcas[f], &asl);
        codegen(prog, o);
        fclose(o);
        ar_release(); /* the assembly stays (memory of the C library), everything else goes */
        reset_files();
    }
    as = srcas[0];
    asl = strlen(as);
    if (keep_s) {
        char *sp = strdup(out);
        size_t ol = strlen(sp);
        if (ol > 4 && !strcmp(sp + ol - 4, ".vpk"))
            strcpy(sp + ol - 4, ".s");
        FILE *sf = fopen(sp, "w");
        if (sf) {
            fwrite(as, 1, asl, sf);
            fclose(sf);
        }
    }

    /* assembling: start, mathematics, the C library (one file per part) and the program in one go */
    vas_file fs[24 + 96];
    int nf = 0;
    fs[nf++] = (vas_file){"crt.s", embedded_text("/cc/lib/crt.s")};
    for (int i = 0; i < cc_nfiles && nf < 23; i++)
        if (!strncmp(cc_files[i].path, "/cc/lib/", 8) && strcmp(cc_files[i].path, "/cc/lib/crt.s"))
            fs[nf++] = (vas_file){cc_files[i].path + 8, cc_files[i].data};
    for (int f = 0; f < nsrc; f++)
        fs[nf++] = (vas_file){srcs[f], srcas[f]};
    vas_opts op = {0x640000400000ull, "_start", 0};
    vas_result r;
    if (vas_build(fs, nf, &op, &r)) {
        /* "undefined symbol foo": a function that is missing everywhere */
        printf(TR("Fehler beim Zusammensetzen: %s\n", "Error while building: %s\n"), r.err);
        char m[400];
        snprintf(m, sizeof m, TR("ERR 0\tFehler beim Zusammensetzen: %s\n", "ERR 0\tError while building: %s\n"), r.err);
        cc_report(m);
        exit(1);
    }
    /* the icon: given with -i, or NAME.png next to the source, in icons/ or in ../icons/ */
    unsigned char ipx[576];
    int has_icon = 0;
    if (icon) {
        int e = cc_icon(icon, ipx);
        if (e) {
            printf(e == 1 ? TR("%s: Icon nicht gefunden\n", "%s: icon not found\n")
                          : TR("%s: kein brauchbares PNG für das Icon\n",
                               "%s: not a usable PNG for the icon\n"),
                   icon);
            exit(1);
        }
        has_icon = 1;
    } else {
        char *dir = dirname(strdup(in)), cand[512];
        const char *where[3] = {"%s/%s.png", "%s/icons/%s.png", "%s/../icons/%s.png"};
        char *stem = strdup(bn);
        char *dot = strrchr(stem, '.');
        if (dot)
            *dot = 0;
        for (int i = 0; i < 3 && !has_icon; i++) {
            snprintf(cand, sizeof cand, where[i], dir, stem);
            if (__os_fsize(cand) > 0 && !cc_icon(cand, ipx)) {
                has_icon = 1;
                icon = strdup(cand);
            }
        }
    }
    if (has_icon)
        printf(TR("Icon: %s\n", "Icon: %s\n"), icon);
    size_t ilen = has_icon ? 576 : 0;
    unsigned char *v = calloc(1, 256 + r.elf_len + ilen);
    if (!v) {
        printf(TR("Zu wenig Speicher\n", "Out of memory\n"));
        exit(1);
    }
    memcpy(v, "VPK1", 4);
    unsigned l = (unsigned)(r.elf_len + ilen); /* the icon at the end, inside the ELF part */
    v[4] = (unsigned char)l, v[5] = (unsigned char)(l >> 8), v[6] = (unsigned char)(l >> 16),
    v[7] = (unsigned char)(l >> 24);
    v[8] = (unsigned char)cols, v[10] = (unsigned char)rows;
    put_str(v + 12, name, 24);
    put_str(v + 36, title, 24);
    put_str(v + 60, version ? version : "1.0", 12);
    put_str(v + 72, author ? author : "", 32);
    /* the icon in text (Violyx before 0.3.5): #pragma vpk text "line1|line2|line3" */
    char *tl[3] = {"  cc  ", " .--. ", " '--' "};
    if (pv_text) {
        char *t = strdup(pv_text);
        for (int i = 0; i < 3; i++) {
            tl[i] = t;
            char *b = strchr(t, '|');
            if (b)
                *b = 0, t = b + 1;
            else
                t = "";
        }
    }
    for (int i = 0; i < 3; i++) {
        unsigned char l[32] = {0};
        put_str(l, tl[i], 32);
        memcpy(v + 104 + i * 7, l, 6); /* six characters */
        v[110 + i * 7] = 0;
    }
    memcpy(v + 256, r.elf, r.elf_len);
    if (has_icon) { /* at 128: "ICN1" and where the pixels start, see sdk/mkvpk.py */
        unsigned at = 256 + (unsigned)r.elf_len;
        memcpy(v + 128, "ICN1", 4);
        v[132] = (unsigned char)at, v[133] = (unsigned char)(at >> 8),
        v[134] = (unsigned char)(at >> 16), v[135] = (unsigned char)(at >> 24);
        memcpy(v + at, ipx, 576);
    }
    if (saver) { /* at 136: "KND1" and the kind, 1 = a screen saver (sdk/mkvpk.py --saver) */
        memcpy(v + 136, "KND1", 4);
        v[140] = 1;
    }
    FILE *f = fopen(out, "w");
    if (!f || fwrite(v, 1, 256 + l, f) != 256 + l || fclose(f)) {
        printf(TR("%s: kann nicht geschrieben werden\n", "%s: cannot be written\n"), out);
        cc_report(TR("ERR 0\tDas Programm kann nicht geschrieben werden\n", "ERR 0\tThe program cannot be written\n"));
        exit(1);
    }
    cc_report("OK\n");
    if (cc_run) { /* from Write: the program starts at once */
        long e = vx_sys(30, 6, (long)out, 0);
        if (e >= 0)
            _Exit(0);
    }
    long ms = vx_ms() - t0;
    printf(TR("Fertig: %s (%lu KB, %ld ms)\n", "Done: %s (%lu KB, %ld ms)\n"), out,
           (unsigned long)((256 + l + 1023) / 1024), ms);
    if (saver) {
        printf(TR("Mit install %s wird es ein Bildschirmschoner (Einstellungen).\n",
                  "With install %s it becomes a screen saver (settings).\n"),
               out);
        printf(TR("Enter zeigt den Bildschirmschoner, Esc schließt.\n",
                  "Enter shows the screen saver, Esc closes.\n"));
    } else {
        printf(TR("Mit install %s erscheint es in der Programmübersicht (F2).\n",
                  "With install %s it appears in the Programs overview (F2).\n"),
               out);
        printf(TR("Enter startet das Programm, Esc schließt.\n",
                  "Enter starts the program, Esc closes.\n"));
    }
    fflush(stdout);
    for (;;) {
        int c = getchar();
        if (c == '\n') {
            long e = vx_sys(30, 6, (long)out, 0);
            if (e >= 0)
                _Exit(0); /* the program runs: this window is not needed any more */
            printf(TR("Starten nicht möglich (%ld)\n", "Cannot start (%ld)\n"), e);
            return 0;
        }
        if (c < 0)
            return 0;
    }
}
