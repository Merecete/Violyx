/* cc: the C compiler of Violyx. chibicc (by Rui Ueyama, MIT license) turns the C file into
 * assembly, vas makes the finished program out of it together with the C library, and the result
 * is packed as .vpk next to the source.
 *
 *   cc /home/spiel.c [-o /home/spiel.vpk] [-t Title] [-s 60x18] [-i icon.png] [-D NAME[=VALUE]]
 *      [-I folder] [-S]
 *
 * The program icon: -i gives a PNG (24x24, other sizes are scaled). Without -i, cc looks for
 * NAME.png next to the source, then in icons/ beside it and in ../icons/ (the layout of the SDK:
 * sdk/examples/snake.c and sdk/icons/snake.png), so the source code of Violyx compiles with its
 * icons as it is.
 *
 * The headers and the C library are built into the compiler, so it needs nothing else. */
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
    printf(TR("Aufruf: cc DATEI.c [-o PROGRAMM.vpk] [-t Titel] [-s 60x18] [-i Icon.png] [-D NAME]\n"
              "       [-I Ordner] [-S]\n"
              "In der Konsole: cc spiel.c   danach: run spiel.vpk oder install spiel.vpk\n"
              "Das Icon (PNG, 24x24) wird auch ohne -i gefunden: spiel.png neben der Quelle,\n"
              "in icons/ oder ../icons/\n",
              "Usage: cc FILE.c [-o PROGRAM.vpk] [-t Title] [-s 60x18] [-i icon.png] [-D NAME]\n"
              "       [-I folder] [-S]\n"
              "In the Console: cc game.c   then: run game.vpk or install game.vpk\n"
              "The icon (PNG, 24x24) is also found without -i: game.png next to the source,\n"
              "in icons/ or ../icons/\n"));
    exit(1);
}
/* the 256-byte header of a .vpk, see sdk/mkvpk.py */
static void put_str(unsigned char *h, const char *s, int n) {
    int k = 0;
    for (; s[k] && k < n - 1; k++)
        h[k] = (unsigned char)s[k];
}

int cc_icon(const char *path, unsigned char out[576]);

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

int main(int argc, char **argv) {
    char *in = 0, *out = 0, *title = 0, *icon = 0, *defs[32];
    int ndef = 0, cols = 76, rows = 20, keep_s = 0;
    for (int i = 1; i < argc; i++) {
        char *a = argv[i];
        if (!strcmp(a, "-o") && i + 1 < argc)
            out = argv[++i];
        else if (!strcmp(a, "-t") && i + 1 < argc)
            title = argv[++i];
        else if (!strcmp(a, "-i") && i + 1 < argc)
            icon = argv[++i];
        else if (!strcmp(a, "-s") && i + 1 < argc) {
            char *x;
            cols = (int)strtol(argv[++i], &x, 10);
            rows = *x == 'x' ? atoi(x + 1) : rows;
            if (cols < 20 || cols > 76 || rows < 5 || rows > 20) {
                printf(TR("Fenstergröße: 20-76 Spalten, 5-20 Zeilen\n",
                          "Window size: 20-76 columns, 5-20 rows\n"));
                exit(1);
            }
        } else if (!strncmp(a, "-D", 2) && ndef < 32)
            defs[ndef++] = a[2] ? a + 2 : (i + 1 < argc ? argv[++i] : "");
        else if (!strncmp(a, "-I", 2))
            strarray_push(&include_paths, a[2] ? a + 2 : (i + 1 < argc ? argv[++i] : "."));
        else if (!strcmp(a, "-S"))
            keep_s = 1;
        else if (!strcmp(a, "-E") && i + 1 < argc)
            cc_result = argv[++i];
        else if (!strcmp(a, "-r"))
            cc_run = 1;
        else if (a[0] == '-')
            usage();
        else
            in = a;
    }
    if (!in)
        usage();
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
    strarray_push(&include_paths, dirname(strdup(in)));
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
    Token *tok = tokenize_file(in);
    if (!tok) {
        printf(TR("%s: Datei nicht gefunden\n", "%s: file not found\n"), in);
        cc_report(TR("ERR 0\tDatei nicht gefunden\n", "ERR 0\tFile not found\n"));
        exit(1);
    }
    tok = preprocess(tok);
    Obj *prog = parse(tok);
    char *as;
    size_t asl;
    FILE *o = open_memstream(&as, &asl);
    codegen(prog, o);
    fclose(o);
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
    vas_file fs[24];
    int nf = 0;
    fs[nf++] = (vas_file){"crt.s", embedded_text("/cc/lib/crt.s")};
    for (int i = 0; i < cc_nfiles && nf < 23; i++)
        if (!strncmp(cc_files[i].path, "/cc/lib/", 8) && strcmp(cc_files[i].path, "/cc/lib/crt.s"))
            fs[nf++] = (vas_file){cc_files[i].path + 8, cc_files[i].data};
    fs[nf++] = (vas_file){in, as};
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
    put_str(v + 60, "1.0", 12);
    put_str(v + 72, "", 32);
    put_str(v + 104, "  cc  ", 7);
    put_str(v + 111, " .--. ", 7);
    put_str(v + 118, " '--' ", 7);
    memcpy(v + 256, r.elf, r.elf_len);
    if (has_icon) { /* at 128: "ICN1" and where the pixels start, see sdk/mkvpk.py */
        unsigned at = 256 + (unsigned)r.elf_len;
        memcpy(v + 128, "ICN1", 4);
        v[132] = (unsigned char)at, v[133] = (unsigned char)(at >> 8),
        v[134] = (unsigned char)(at >> 16), v[135] = (unsigned char)(at >> 24);
        memcpy(v + at, ipx, 576);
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
    printf(TR("Mit install %s erscheint es in der Programmübersicht (F2).\n",
              "With install %s it appears in the Programs overview (F2).\n"),
           out);
    printf(TR("Enter startet das Programm, Esc schließt.\n",
              "Enter starts the program, Esc closes.\n"));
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
