/* cc: the C compiler of Violyx, all of it Violyx's own: the front end (front/) reads the C file
 * and writes the intermediate language, the backend (vbe.c) optimizes it and writes the assembly,
 * vas makes the finished program out of it together with the C library, and the result is packed
 * as .vpk next to the source.
 *
 *   cc /home/spiel.c [-o /home/spiel.vpk] [-t Title] [-s 60x18] [-i icon.png] [-D NAME[=VALUE]]
 *      [-I folder] [-S]
 *   cc /home/spiel.bas [-o ...]                a BASIC program as machine code (basic.c)
 *   cc /home/violyx [-k KEYFILE] [-n NOTES]   builds Violyx itself from its source (build.c)
 *
 * The program icon: -i gives a PNG (24x24, other sizes are scaled). Without -i, cc looks for
 * NAME.png next to the source, then in icons/ beside it and in ../icons/ (the layout of the SDK:
 * sdk/examples/snake.c and sdk/icons/snake.png), so the source code of Violyx compiles with its
 * icons as it is.
 *
 * The headers and the C library are built into the compiler, so it needs nothing else. */
#include "front/fe.h"
#include <libgen.h>
#include <strings.h>
#include <stdbool.h>
#include "vas.h"
#include "violyx.h"
#include "ccdata.h" /* made by tools/mkccdata.py: headers and the library as assembly */
#include "basic.h"  /* Violyx-BASIC: its programs as machine code (basic.c) */
extern const char bas_rt_text[], bas_net_text[]; /* its runtime and network part (ccbasic.s) */

static char *base_file; /* the first file: errors in it go to Write with their line */

long __os_fsize(const char *path);
#define EN vx_english()
#undef TR
#define TR(de, en) (EN ? (en) : (de))
int fe_english(void) {
    return vx_english();
}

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
int fe_exists(char *path) {
    for (int i = 0; i < cc_nfiles; i++)
        if (!strcmp(cc_files[i].path, path))
            return 1;
    return __os_fsize(path) >= 0;
}

static void usage(void) {
    printf(TR("Aufruf: cc DATEI.c [MEHR.c ...] [-o PROGRAMM.vpk] [-t Titel] [-s 60x18]\n"
              "       [-i Icon.png] [-v 1.0] [-a Autor] [-saver] [-D NAME] [-I Ordner] [-S]\n"
              "In der Konsole: cc spiel.c   danach: run spiel.vpk oder install spiel.vpk\n"
              "Das Icon (PNG, 24x24) findet cc auch ohne -i: spiel.png neben der Quelle,\n"
              "in icons/ oder ../icons/. Die Quelle kann selbst nennen, wie das Programm\n"
              "wird: #pragma vpk title \"Spiel\", size 60x18, version, author, icon,\n"
              "text, saver und source \"lib/teil.c\" für weitere C-Dateien. Header aus\n"
              "Bibliotheken anderer liegen im Ordner lib/ neben der Quelle.\n"
              "BASIC: cc spiel.bas macht Maschinencode daraus; Titel, Größe und Icon\n"
              "kommen aus TITEL, FENSTER und SYMBOL am Anfang des Programms.\n",
              "Usage: cc FILE.c [MORE.c ...] [-o PROGRAM.vpk] [-t Title] [-s 60x18]\n"
              "       [-i icon.png] [-v 1.0] [-a Author] [-saver] [-D NAME] [-I dir] [-S]\n"
              "In the Console: cc game.c   then: run game.vpk or install game.vpk\n"
              "The icon (PNG, 24x24) is also found without -i: game.png next to the source,\n"
              "in icons/ or ../icons/. The source can say itself what the program becomes:\n"
              "#pragma vpk title \"Game\", size 60x18, version, author, icon, text, saver\n"
              "and source \"lib/part.c\" for more C files. Headers of libraries of others\n"
              "go in the folder lib/ next to the source.\n"
              "BASIC: cc game.bas makes machine code of it; title, size and icon come\n"
              "from TITLE, SCREEN and ICON at the start of the program.\n"));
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

static void cc_report(const char *s);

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

int bld_isdir(const char *p);
int vx_build(int argc, char **argv);
int main(int argc, char **argv) {
    /* a folder instead of a C file: the source code of Violyx, cc builds the system (build.c) */
    for (int i = 1; i < argc; i++) {
        if (argv[i][0] == '-') {
            if (argv[i][1] && strchr("oktsviaDIEn", argv[i][1]) && !argv[i][2])
                i++; /* its value */
            continue;
        }
        if (bld_isdir(argv[i]))
            return vx_build(argc, argv);
        break;
    }
    char *in = 0, *out = 0, *title = 0, *icon = 0, *version = 0, *author = 0, *defs[32], *incs[32];
    int nincs = 0;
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
        else if (!strncmp(a, "-I", 2) && nincs < 32)
            incs[nincs++] = a[2] ? a + 2 : (i + 1 < argc ? argv[++i] : ".");
        else if (!strcmp(a, "-S"))
            keep_s = 1;
        else if (!strcmp(a, "-O0")) /* (the old switch without the optimizer: ignored) */
            ;
        else if (!strcmp(a, "-E") && i + 1 < argc)
            cc_result = argv[++i];
        else if (!strcmp(a, "-r"))
            cc_run = 1;
        else if (!strcmp(a, "-mgeneral-regs-only")) /* kernel code: no xmm registers */
            vbe_noxmm = 1;
        else if (!strncmp(a, "-fstack-protector", 17)) /* a guard value below the frames */
            vbe_stackprot = 1;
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
    int bas = il > 4 && !strcasecmp(in + il - 4, ".bas");
    if (!bas && (il < 3 || strcmp(in + il - 2, ".c"))) {
        printf(TR("%s: eine C-Datei (.c) oder ein BASIC-Programm (.bas) angeben\n",
                  "%s: give a C file (.c) or a BASIC program (.bas)\n"), in);
        exit(1);
    }
    /* BASIC: read now, so that SCREEN, TITLE and ICON at its start give the package its size, title
       and icon (as when Violyx installs a BASIC program) */
    char *bas_asm = 0;
    int bas_net = 0;
    if (bas) {
        long sz = __os_fsize(in);
        FILE *bf = sz >= 0 && sz < (2 << 20) ? fopen(in, "rb") : 0;
        if (!bf) {
            printf(TR("%s: Datei nicht gefunden\n", "%s: file not found\n"), in);
            exit(1);
        }
        char *src = malloc((size_t)sz + 2);
        long got = (long)fread(src, 1, (size_t)sz, bf);
        fclose(bf);
        printf(TR("Übersetze %s ...\n", "Compiling %s ...\n"), in);
        bas_info bi;
        const char *msg;
        int e = bas_compile(src, got, EN, &bas_asm, &msg, &bi);
        if (e) {
            printf(TR("Fehler in Zeile %d: %s\n", "Error in line %d: %s\n"), e, msg);
            char m[400];
            snprintf(m, sizeof m, "ERR %d\t%s\n", e, msg);
            cc_report(m);
            exit(1);
        }
        bas_net = bi.net;
        bas_info *bp = &bi;
        if (!title && bp->title)
            title = strdup(bp->title);
        if (!version && bp->version) /* the Info window: version and (c) author */
            version = strdup(bp->version);
        if (!author && bp->author)
            author = strdup(bp->author);
        if (!sized) { /* the window at the start; SCREEN in the program makes it bigger */
            cols = bp->cols ? bp->cols : 70, rows = bp->rows ? bp->rows : 20;
            cols = cols < 20 ? 20 : cols > 76 ? 76 : cols;
            rows = rows < 5 ? 5 : rows > 20 ? 20 : rows;
        }
        if (!icon && bp->icon) {
            char *d = dirname(strdup(in));
            icon = bp->icon[0] == '/' ? strdup(bp->icon) : malloc(strlen(d) + strlen(bp->icon) + 2);
            if (bp->icon[0] != '/')
                sprintf(icon, "%s/%s", d, bp->icon);
        }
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
        size_t sl = il - (bas ? 4 : 2); /* "x.c" or "x.bas" becomes "x.vpk" */
        out = malloc(sl + 5);
        memcpy(out, in, sl);
        strcpy(out + sl, ".vpk");
    }

    if (!bas)
        printf(TR("Übersetze %s ...\n", "Compiling %s ...\n"), in);
    long t0 = vx_ms();
    /* the compiler: for each file its own folder, the -I folders, lib/ next to the main source, then
     * the built-in headers; each file starts with nothing of the one before */
    char *sdir = dirname(strdup(in)), *ldir = malloc(strlen(sdir) + 5);
    sprintf(ldir, "%s/lib", sdir); /* libraries of others, next to the source */
    base_file = in;
    fe_init();
    char *srcas[96];
    char *as = 0;
    size_t asl = 0;
    for (int f = 0; f < nsrc; f++) {
        if (bas) { /* already in machine language */
            srcas[f] = bas_asm;
            nsrc = 1;
            break;
        }
        if (f)
            printf("  %s\n", srcs[f]);
        fe_reset();
        pp_include_dir(dirname(strdup(srcs[f])));
        for (int i = 0; i < nincs; i++)
            pp_include_dir(incs[i]);
        pp_include_dir(sdir);
        pp_include_dir(ldir);
        pp_include_dir("/cc/include");
        for (int i = 0; i < ndef; i++) {
            char *d = strdup(defs[i]), *eq = strchr(d, '=');
            if (eq) {
                *eq = 0;
                pp_define(d, eq + 1);
            } else
                pp_define(d, "1");
        }
        size_t len;
        srcas[f] = fe_compile(srcs[f], &len);
        if (!srcas[f]) {
            printf(TR("%s: Datei nicht gefunden\n", "%s: file not found\n"), srcs[f]);
            char m[300];
            snprintf(m, sizeof m, TR("ERR 0\t%s: Datei nicht gefunden\n", "ERR 0\t%s: file not found\n"),
                     srcs[f]);
            cc_report(m);
            exit(1);
        }
    }
    fe_free_all(); /* the memory of the last file */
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
    vas_file fs[256 + 96];
    int nf = 0;
    fs[nf++] = (vas_file){"crt.s", embedded_text("/cc/lib/crt.s")};
    for (int i = 0; i < cc_nfiles && nf < 23; i++)
        if (!strncmp(cc_files[i].path, "/cc/lib/", 8) && strcmp(cc_files[i].path, "/cc/lib/crt.s"))
            fs[nf++] = (vas_file){cc_files[i].path + 8, cc_files[i].data};
    if (bas) { /* the runtime of BASIC, and HTTPS only for programs that go online */
        fs[nf++] = (vas_file){"basic_rt.s", bas_rt_text};
        if (bas_net) { /* its files, each one on its own for vas (their local labels) */
            char *t = strdup(bas_net_text);
            for (char *f = t; f && nf < 250;) {
                char *e = strstr(f, "#@file\n");
                if (e)
                    *e = 0;
                fs[nf++] = (vas_file){"basic_net.s", f};
                f = e ? e + 7 : 0;
            }
        }
    }
    for (int f = 0; f < nsrc; f++)
        fs[nf++] = (vas_file){srcs[f], srcas[f]};
    vas_opts op = {0x640000400000ull, "_start", 0};
    op.gc = 1; /* only what the program uses of the library */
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
