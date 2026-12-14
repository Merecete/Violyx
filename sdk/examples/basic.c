/* Violyx-BASIC: a small BASIC for Violyx, with English and German commands (also mixed).
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Modern style without line numbers: blocks (IF/WENN ... END IF/ENDE WENN, FOR/FÜR ... NEXT/
 * WEITER, DO/WIEDERHOLE ... LOOP/SCHLEIFE, WHILE/SOLANGE ... WEND/ENDE SOLANGE), SUB/PROZEDUR
 * and FUNCTION/FUNKTION with parameters, numbers, texts (NAME$), arrays (DIM/FELD), colours,
 * text at any place, boxes, keys (also held ones for games), tones, files and random numbers.
 *
 *   basic spiel.bas [-E RESULTFILE]
 *
 * Started without a program it shows its start page: help, examples, a new program. Write
 * starts programs with F8 and passes -E: the result (RUN, END or ERR line message) lands in that
 * file, so Write can jump to the line of an error. An installed BASIC program (see the kernel,
 * prog_install_basic) is this interpreter with the program as main.bas in its data folder.
 *
 * The program is cut into tokens once when it is loaded, blocks are matched before it runs; then
 * statements are carried out one after the other, expressions by recursive descent. */
#include "violyx.h"
#include <math.h>

/* ---------- memory: the SDK gives memory, but takes none back; this keeps its own lists ---------- */
static char *heap;
static size_t hpos, hcap;
static void *flist[28];
static int cls_of(size_t n) {
    int c = 4;
    while (((size_t)1 << c) < n + 8)
        c++;
    return c;
}
static void *bmalloc(size_t n) {
    int c = cls_of(n);
    if (c >= 28)
        return 0;
    void *p = flist[c];
    if (p) {
        flist[c] = *(void **)p;
        return p;
    }
    size_t sz = (size_t)1 << c;
    if (!heap || hpos + sz > hcap) {
        size_t want = sz > (8u << 20) ? sz : (8u << 20);
        heap = vx_alloc(want);
        if (!heap)
            return 0;
        hpos = 0;
        hcap = want;
    }
    char *b = heap + hpos;
    hpos += sz;
    *(long *)b = c;
    return b + 8;
}
static void bfree(void *p) {
    if (!p)
        return;
    long c = *((long *)p - 1);
    *(void **)p = flist[c];
    flist[c] = p;
}
static size_t slen(const char *s) {
    size_t n = 0;
    while (s[n])
        n++;
    return n;
}
static void mcpy(void *d, const void *s, size_t n) {
    char *a = d;
    const char *b = s;
    while (n--)
        *a++ = *b++;
}
static void mset(void *d, int v, size_t n) {
    char *a = d;
    while (n--)
        *a++ = (char)v;
}
static int scmp(const char *a, const char *b) {
    while (*a && *a == *b)
        a++, b++;
    return (unsigned char)*a - (unsigned char)*b;
}
static char *sdup(const char *s, size_t n) {
    char *d = bmalloc(n + 1);
    if (!d)
        return 0;
    mcpy(d, s, n);
    d[n] = 0;
    return d;
}
static int up(int c) {
    return c >= 'a' && c <= 'z' ? c - 32 : c;
}

/* ---------- characters: Violyx shows CP437; a file from elsewhere may be UTF-8 ---------- */
static const uint16_t cp437[128] = {
    0xC7,   0xFC,   0xE9,   0xE2,   0xE4,   0xE0,   0xE5,   0xE7,   0xEA,   0xEB,   0xE8,   0xEF,
    0xEE,   0xEC,   0xC4,   0xC5,   0xC9,   0xE6,   0xC6,   0xF4,   0xF6,   0xF2,   0xFB,   0xF9,
    0xFF,   0xD6,   0xDC,   0xA2,   0xA3,   0xA5,   0x20A7, 0x192,  0xE1,   0xED,   0xF3,   0xFA,
    0xF1,   0xD1,   0xAA,   0xBA,   0xBF,   0x2310, 0xAC,   0xBD,   0xBC,   0xA1,   0xAB,   0xBB,
    0x2591, 0x2592, 0x2593, 0x2502, 0x2524, 0x2561, 0x2562, 0x2556, 0x2555, 0x2563, 0x2551, 0x2557,
    0x255D, 0x255C, 0x255B, 0x2510, 0x2514, 0x2534, 0x252C, 0x251C, 0x2500, 0x253C, 0x255E, 0x255F,
    0x255A, 0x2554, 0x2569, 0x2566, 0x2560, 0x2550, 0x256C, 0x2567, 0x2568, 0x2564, 0x2565, 0x2559,
    0x2558, 0x2552, 0x2553, 0x256B, 0x256A, 0x2518, 0x250C, 0x2588, 0x2584, 0x258C, 0x2590, 0x2580,
    0x3B1,  0xDF,   0x393,  0x3C0,  0x3A3,  0x3C3,  0xB5,   0x3C4,  0x3A6,  0x398,  0x3A9,  0x3B4,
    0x221E, 0x3C6,  0x3B5,  0x2229, 0x2261, 0xB1,   0x2265, 0x2264, 0x2320, 0x2321, 0xF7,   0x2248,
    0xB0,   0x2219, 0xB7,   0x221A, 0x207F, 0xB2,   0x25A0, 0xA0};
/* a source in UTF-8 (written on another computer) becomes CP437; one in CP437 stays as it is */
static long from_utf8(char *b, long n) {
    int multi = 0;
    for (long i = 0; i < n;) {
        unsigned c = (unsigned char)b[i];
        int m = c < 0x80 ? 0 : (c & 0xE0) == 0xC0 ? 1 : (c & 0xF0) == 0xE0 ? 2 : (c & 0xF8) == 0xF0 ? 3 : -1;
        if (m < 0)
            return n;
        for (int k = 1; k <= m; k++)
            if (i + k >= n || ((unsigned char)b[i + k] & 0xC0) != 0x80)
                return n;
        multi |= m > 0;
        i += m + 1;
    }
    if (!multi)
        return n;
    long o = 0;
    for (long i = 0; i < n;) {
        unsigned c = (unsigned char)b[i];
        int m = c < 0x80 ? 0 : (c & 0xE0) == 0xC0 ? 1 : (c & 0xF0) == 0xE0 ? 2 : 3;
        unsigned u = m == 0 ? c : m == 1 ? c & 0x1F : m == 2 ? c & 0x0F : c & 7;
        for (int k = 1; k <= m; k++)
            u = u << 6 | ((unsigned char)b[i + k] & 0x3F);
        i += m + 1;
        if (u == 0xFEFF)
            continue; /* the mark some editors put first */
        char x = '?';
        if (u < 128)
            x = (char)u;
        else
            for (int k = 0; k < 128; k++)
                if (cp437[k] == u)
                    x = (char)(128 + k);
        b[o++] = x;
    }
    return o;
}

/* ---------- values ---------- */
typedef struct {
    int t; /* 0 number, 1 text */
    double n;
    char *s;
} val;
static val vnum(double n) {
    val v = {0, n, 0};
    return v;
}
static val vstr_n(const char *s, size_t n) {
    val v = {1, 0, sdup(s, n)};
    return v;
}
static val vstr(const char *s) {
    return vstr_n(s, slen(s));
}
static void vfree(val *v) {
    if (v->t == 1)
        bfree(v->s);
    v->s = 0;
}

/* ---------- numbers as text and back ---------- */
static double fl(double x) {
    double t = (double)(long)x;
    return t > x ? t - 1 : t;
}
static void num_text(double x, char *o) {
    char *p = o;
    if (x != x) {
        mcpy(o, "NaN", 4);
        return;
    }
    if (x < 0) {
        *p++ = '-';
        x = -x;
    }
    if (x >= 1e15 || (x > 0 && x < 1e-5)) { /* exponent form */
        int e = 0;
        while (x >= 10) {
            x /= 10;
            e++;
        }
        while (x < 1) {
            x *= 10;
            e--;
        }
        long m = (long)(x * 1e9 + .5);
        if (m >= 10000000000L) {
            m /= 10;
            e++;
        }
        char d[16];
        int k = 0;
        for (int i = 0; i < 10; i++, m /= 10)
            d[9 - i] = (char)('0' + m % 10);
        *p++ = d[0];
        int last = 9;
        while (last > 0 && d[last] == '0')
            last--;
        if (last > 0) {
            *p++ = '.';
            for (k = 1; k <= last; k++)
                *p++ = d[k];
        }
        *p++ = 'E';
        if (e < 0) {
            *p++ = '-';
            e = -e;
        }
        char t[8];
        int n = 0;
        do
            t[n++] = (char)('0' + e % 10);
        while ((e /= 10));
        while (n)
            *p++ = t[--n];
        *p = 0;
        return;
    }
    /* up to 10 significant digits, no zeros at the end */
    double r = x;
    int ie = 0;
    for (double q = r; q >= 1; q /= 10)
        ie++;
    int dec = 10 - ie;
    if (dec < 0)
        dec = 0;
    if (dec > 9)
        dec = 9;
    double sc = 1;
    for (int i = 0; i < dec; i++)
        sc *= 10;
    double full = fl(r * sc + .5);
    double ip = fl(full / sc + 1e-9 / sc);
    if (ip * sc > full)
        ip -= 1;
    unsigned long ipart = (unsigned long)ip;
    unsigned long frac = (unsigned long)(full - ip * sc + .5);
    if (frac >= (unsigned long)sc) {
        ipart++;
        frac -= (unsigned long)sc;
    }
    char t[24];
    int n = 0;
    do
        t[n++] = (char)('0' + ipart % 10);
    while ((ipart /= 10));
    while (n)
        *p++ = t[--n];
    if (frac) {
        char f[12];
        for (int i = dec - 1; i >= 0; i--, frac /= 10)
            f[i] = (char)('0' + frac % 10);
        int last = dec - 1;
        while (last >= 0 && f[last] == '0')
            last--;
        if (last >= 0) {
            *p++ = '.';
            for (int i = 0; i <= last; i++)
                *p++ = f[i];
        }
    }
    *p = 0;
}
/* the number at the start of s; *end: where it stopped (s itself when there is none) */
static double text_num(const char *s, const char **end) {
    const char *p = s;
    while (*p == ' ' || *p == '\t')
        p++;
    int neg = 0;
    if (*p == '-' || *p == '+')
        neg = *p++ == '-';
    double v = 0;
    int any = 0;
    while (*p >= '0' && *p <= '9') {
        v = v * 10 + (*p++ - '0');
        any = 1;
    }
    if (*p == '.' || (*p == ',' && p[1] >= '0' && p[1] <= '9' && 0)) {
        p++;
        double f = .1;
        while (*p >= '0' && *p <= '9') {
            v += (*p++ - '0') * f;
            f /= 10;
            any = 1;
        }
    }
    if (any && (*p == 'e' || *p == 'E')) {
        const char *q = p + 1;
        int en = 0, e = 0;
        if (*q == '-' || *q == '+')
            en = *q++ == '-';
        if (*q >= '0' && *q <= '9') {
            while (*q >= '0' && *q <= '9')
                e = e * 10 + (*q++ - '0');
            while (e--)
                v = en ? v / 10 : v * 10;
            p = q;
        }
    }
    if (end)
        *end = any ? p : s;
    return neg ? -v : v;
}

/* ---------- keywords: English and German ---------- */
enum {
    K_PRINT = 1, K_INPUT, K_LET, K_IF, K_THEN, K_ELSE, K_ELSEIF, K_END, K_FOR, K_TO, K_STEP, K_NEXT,
    K_DO, K_LOOP, K_WHILE, K_UNTIL, K_WEND, K_EXIT, K_SUB, K_FUNCTION, K_RETURN, K_CALL, K_LOCAL,
    K_DIM, K_GOTO, K_CLS, K_COLOR, K_LOCATE, K_PLOT, K_BOX, K_FILL, K_SCREEN, K_TITLE, K_SOUND,
    K_BEEP, K_WAIT, K_SAVE, K_APPEND, K_RANDOMIZE, K_AND, K_OR, K_NOT, K_MOD, K_XOR, K_STOP,
    K_CURSOR, K_ON, K_OFF, K_REM
};
static const struct {
    const char *w;
    int k;
} kws[] = {
    {"PRINT", K_PRINT},       {"DRUCKE", K_PRINT},     {"INPUT", K_INPUT},      {"FRAGE", K_INPUT},
    {"LET", K_LET},           {"IF", K_IF},            {"WENN", K_IF},          {"THEN", K_THEN},
    {"DANN", K_THEN},         {"ELSE", K_ELSE},        {"SONST", K_ELSE},       {"ELSEIF", K_ELSEIF},
    {"SONSTWENN", K_ELSEIF},  {"END", K_END},          {"ENDE", K_END},         {"FOR", K_FOR},
    {"FUER", K_FOR},          {"TO", K_TO},            {"BIS", K_TO},           {"STEP", K_STEP},
    {"SCHRITT", K_STEP},      {"NEXT", K_NEXT},        {"WEITER", K_NEXT},      {"DO", K_DO},
    {"WIEDERHOLE", K_DO},     {"LOOP", K_LOOP},        {"SCHLEIFE", K_LOOP},    {"WHILE", K_WHILE},
    {"SOLANGE", K_WHILE},     {"UNTIL", K_UNTIL},      {"WEND", K_WEND},        {"EXIT", K_EXIT},
    {"VERLASSE", K_EXIT},     {"SUB", K_SUB},          {"PROZEDUR", K_SUB},     {"FUNCTION", K_FUNCTION},
    {"FUNKTION", K_FUNCTION}, {"RETURN", K_RETURN},    {"ZURUECK", K_RETURN},   {"CALL", K_CALL},
    {"RUFE", K_CALL},         {"LOCAL", K_LOCAL},      {"LOKAL", K_LOCAL},      {"DIM", K_DIM},
    {"FELD", K_DIM},          {"GOTO", K_GOTO},        {"SPRINGE", K_GOTO},     {"CLS", K_CLS},
    {"LEERE", K_CLS},         {"COLOR", K_COLOR},      {"FARBE", K_COLOR},      {"LOCATE", K_LOCATE},
    {"POSITION", K_LOCATE},   {"PLOT", K_PLOT},        {"SETZE", K_PLOT},       {"BOX", K_BOX},
    {"RAHMEN", K_BOX},        {"FILL", K_FILL},        {"FUELLE", K_FILL},      {"SCREEN", K_SCREEN},
    {"FENSTER", K_SCREEN},    {"TITLE", K_TITLE},      {"TITEL", K_TITLE},      {"SOUND", K_SOUND},
    {"TON", K_SOUND},         {"BEEP", K_BEEP},        {"PIEP", K_BEEP},        {"WAIT", K_WAIT},
    {"WARTE", K_WAIT},        {"SAVE", K_SAVE},        {"SPEICHERE", K_SAVE},   {"APPEND", K_APPEND},
    {"ANHAENGE", K_APPEND},   {"RANDOMIZE", K_RANDOMIZE}, {"AND", K_AND},       {"UND", K_AND},
    {"OR", K_OR},             {"ODER", K_OR},          {"NOT", K_NOT},          {"NICHT", K_NOT},
    {"MOD", K_MOD},           {"REST", K_MOD},         {"XOR", K_XOR},          {"STOP", K_STOP},
    {"HALT", K_STOP},         {"CURSOR", K_CURSOR},    {"ON", K_ON},            {"AN", K_ON},
    {"OFF", K_OFF},           {"AUS", K_OFF},          {"REM", K_REM},          {"BEM", K_REM},
    {0, 0}};

/* ---------- built-in functions ---------- */
enum {
    F_ABS = 1, F_INT, F_SQR, F_SIN, F_COS, F_TAN, F_ATN, F_LOG, F_EXP, F_SGN, F_RND, F_RANDOM,
    F_ROUND, F_MIN, F_MAX, F_LEN, F_LEFT, F_RIGHT, F_MID, F_UCASE, F_LCASE, F_STR, F_VAL, F_CHR,
    F_ASC, F_INSTR, F_TRIM, F_SPACE, F_STRING, F_INKEY, F_WAITKEY, F_KEYDOWN, F_TIMER, F_TIME,
    F_DATE, F_COLS, F_ROWS, F_LOAD, F_EXISTS, F_RGB, F_PI, F_CSRX, F_CSRY, F_LINES, F_LINE
};
static const struct {
    const char *w;
    int f, min, max, str; /* arguments, gives text */
} fns[] = {
    {"ABS", F_ABS, 1, 1, 0},          {"INT", F_INT, 1, 1, 0},          {"GANZ", F_INT, 1, 1, 0},
    {"SQR", F_SQR, 1, 1, 0},          {"WURZEL", F_SQR, 1, 1, 0},       {"SIN", F_SIN, 1, 1, 0},
    {"COS", F_COS, 1, 1, 0},          {"TAN", F_TAN, 1, 1, 0},          {"ATN", F_ATN, 1, 1, 0},
    {"LOG", F_LOG, 1, 1, 0},          {"EXP", F_EXP, 1, 1, 0},          {"SGN", F_SGN, 1, 1, 0},
    {"VORZEICHEN", F_SGN, 1, 1, 0},   {"RND", F_RND, 0, 1, 0},          {"RANDOM", F_RANDOM, 1, 2, 0},
    {"ZUFALL", F_RANDOM, 1, 2, 0},    {"ROUND", F_ROUND, 1, 2, 0},      {"RUNDE", F_ROUND, 1, 2, 0},
    {"MIN", F_MIN, 2, 2, 0},          {"MAX", F_MAX, 2, 2, 0},          {"LEN", F_LEN, 1, 1, 0},
    {"LAENGE", F_LEN, 1, 1, 0},       {"LEFT$", F_LEFT, 2, 2, 1},       {"LINKS$", F_LEFT, 2, 2, 1},
    {"RIGHT$", F_RIGHT, 2, 2, 1},     {"RECHTS$", F_RIGHT, 2, 2, 1},    {"MID$", F_MID, 2, 3, 1},
    {"TEIL$", F_MID, 2, 3, 1},        {"UCASE$", F_UCASE, 1, 1, 1},     {"GROSS$", F_UCASE, 1, 1, 1},
    {"LCASE$", F_LCASE, 1, 1, 1},     {"KLEIN$", F_LCASE, 1, 1, 1},     {"STR$", F_STR, 1, 1, 1},
    {"TEXT$", F_STR, 1, 1, 1},        {"VAL", F_VAL, 1, 1, 0},          {"WERT", F_VAL, 1, 1, 0},
    {"CHR$", F_CHR, 1, 1, 1},         {"ZEICHEN$", F_CHR, 1, 1, 1},     {"ASC", F_ASC, 1, 1, 0},
    {"CODE", F_ASC, 1, 1, 0},         {"INSTR", F_INSTR, 2, 3, 0},      {"FINDE", F_INSTR, 2, 3, 0},
    {"TRIM$", F_TRIM, 1, 1, 1},       {"KUERZE$", F_TRIM, 1, 1, 1},     {"SPACE$", F_SPACE, 1, 1, 1},
    {"LEER$", F_SPACE, 1, 1, 1},      {"STRING$", F_STRING, 2, 2, 1},   {"REIHE$", F_STRING, 2, 2, 1},
    {"INKEY$", F_INKEY, 0, 0, 1},     {"TASTE$", F_INKEY, 0, 0, 1},     {"WAITKEY$", F_WAITKEY, 0, 0, 1},
    {"WARTETASTE$", F_WAITKEY, 0, 0, 1}, {"KEYDOWN", F_KEYDOWN, 1, 1, 0}, {"GEDRUECKT", F_KEYDOWN, 1, 1, 0},
    {"TIMER", F_TIMER, 0, 0, 0},      {"ZEIT", F_TIMER, 0, 0, 0},       {"TIME$", F_TIME, 0, 0, 1},
    {"UHRZEIT$", F_TIME, 0, 0, 1},    {"DATE$", F_DATE, 0, 0, 1},       {"DATUM$", F_DATE, 0, 0, 1},
    {"COLS", F_COLS, 0, 0, 0},        {"SPALTEN", F_COLS, 0, 0, 0},     {"ROWS", F_ROWS, 0, 0, 0},
    {"ZEILEN", F_ROWS, 0, 0, 0},      {"LOAD$", F_LOAD, 1, 1, 1},       {"LADE$", F_LOAD, 1, 1, 1},
    {"EXISTS", F_EXISTS, 1, 1, 0},    {"EXISTIERT", F_EXISTS, 1, 1, 0}, {"RGB", F_RGB, 3, 3, 0},
    {"PI", F_PI, 0, 0, 0},            {"POSX", F_CSRX, 0, 0, 0},        {"POSY", F_CSRY, 0, 0, 0},
    {"LINES", F_LINES, 1, 1, 0},      {"ZEILENZAHL", F_LINES, 1, 1, 0}, {"LINE$", F_LINE, 2, 2, 1},
    {"ZEILE$", F_LINE, 2, 2, 1},      {0, 0, 0, 0, 0}};

/* ---------- tokens ---------- */
enum { T_EOL, T_NUM, T_STR, T_ID, T_KW, T_OP };
enum { O_LE = 256, O_GE, O_NE };
typedef struct {
    unsigned char t;
    short k;    /* keyword or operator */
    int v;      /* name number, text number */
    double n;
} tok;
#define MAXTOK  200000
#define MAXST   40000
#define MAXNAME 4000
static tok *tk;
static int ntk;
static char **lits; /* texts in the program */
static int nlit, caplit;
static char (*names)[40];
static int nnames;
typedef struct {
    int line, a, b;   /* source line, tokens a..b */
    int jump, end;    /* targets, see prepare() */
    unsigned char kind, inl;
} stmt;
static stmt *st;
static int nst;
static char err_msg[160];
static int err_line;
static void *jb[5];
static int run_line; /* line of the statement that runs, for messages */
static int EN;
#define TR(de, en) (EN ? (en) : (de))
__attribute__((noreturn)) static void fail(const char *m, const char *x) {
    int k = 0;
    for (const char *p = m; *p && k < 150; p++)
        err_msg[k++] = *p;
    if (x) {
        err_msg[k++] = ':';
        err_msg[k++] = ' ';
        for (const char *p = x; *p && k < 158; p++)
            err_msg[k++] = *p;
    }
    err_msg[k] = 0;
    err_line = run_line;
    __builtin_longjmp(jb, 1);
}
static int name_id(const char *s) {
    for (int i = 0; i < nnames; i++)
        if (!scmp(names[i], s))
            return i;
    if (nnames >= MAXNAME)
        fail(TR("Zu viele Namen", "Too many names"), 0);
    mcpy(names[nnames], s, slen(s) + 1);
    return nnames++;
}
static int is_letter(int c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_' || (c >= 0x80 && c <= 0xA5) ||
           c == 0xE1;
}
/* a name as written -> upper case, umlauts as AE OE UE, ß as SS: Größe = GROESSE */
static int norm_char(int c, char *o) {
    switch (c) {
        case 0x84: case 0x8E: o[0] = 'A', o[1] = 'E'; return 2;
        case 0x94: case 0x99: o[0] = 'O', o[1] = 'E'; return 2;
        case 0x81: case 0x9A: o[0] = 'U', o[1] = 'E'; return 2;
        case 0xE1: o[0] = 'S', o[1] = 'S'; return 2;
    }
    o[0] = (char)up(c);
    return 1;
}
static void lit_add(const char *s, int n, tok *t) {
    if (nlit == caplit) {
        int nc = caplit ? caplit * 2 : 256;
        char **nl = bmalloc((size_t)nc * sizeof *nl);
        if (!nl)
            fail(TR("Zu wenig Speicher", "Out of memory"), 0);
        if (nlit)
            mcpy(nl, lits, (size_t)nlit * sizeof *nl);
        bfree(lits);
        lits = nl;
        caplit = nc;
    }
    lits[nlit] = sdup(s, (size_t)n);
    t->t = T_STR;
    t->v = nlit++;
}
static tok *tadd(void) {
    if (ntk >= MAXTOK - 2)
        fail(TR("Das Programm ist zu lang", "The program is too long"), 0);
    tok *t = &tk[ntk++];
    mset(t, 0, sizeof *t);
    return t;
}
/* one line into tokens; ends with T_EOL */
static void tokenize_line(const char *s, int n) {
    int i = 0;
    while (i < n) {
        int c = (unsigned char)s[i];
        if (c == ' ' || c == '\t' || c == '\r') {
            i++;
            continue;
        }
        if (c == '\'')
            break; /* a comment up to the end of the line */
        tok *t = tadd();
        if ((c >= '0' && c <= '9') || (c == '.' && i + 1 < n && s[i + 1] >= '0' && s[i + 1] <= '9')) {
            char b[64];
            int k = 0;
            while (i < n && k < 63 &&
                   ((s[i] >= '0' && s[i] <= '9') || s[i] == '.' ||
                    ((s[i] == 'e' || s[i] == 'E') && i + 1 < n &&
                     ((s[i + 1] >= '0' && s[i + 1] <= '9') || s[i + 1] == '-' || s[i + 1] == '+')) ||
                    ((s[i] == '-' || s[i] == '+') && k && (b[k - 1] == 'e' || b[k - 1] == 'E'))))
                b[k++] = s[i++];
            b[k] = 0;
            t->t = T_NUM;
            t->n = text_num(b, 0);
            continue;
        }
        if (c == '"') {
            int j = ++i;
            while (j < n && s[j] != '"')
                j++;
            lit_add(s + i, j - i, t);
            i = j < n ? j + 1 : j;
            continue;
        }
        if (is_letter(c)) {
            char b[64];
            int k = 0;
            while (i < n && (is_letter((unsigned char)s[i]) || (s[i] >= '0' && s[i] <= '9')) && k < 40)
                k += norm_char((unsigned char)s[i++], b + k);
            if (i < n && s[i] == '$' && k < 60)
                b[k++] = s[i++];
            b[k] = 0;
            int kw = 0;
            for (int q = 0; kws[q].w; q++)
                if (!scmp(kws[q].w, b))
                    kw = kws[q].k;
            if (kw == K_REM) { /* REM: the rest of the line is a comment */
                ntk--;
                break;
            }
            if (kw) {
                t->t = T_KW;
                t->k = (short)kw;
            } else {
                if (k > 38)
                    fail(TR("Name zu lang", "Name too long"), b);
                t->t = T_ID;
                t->v = name_id(b);
            }
            continue;
        }
        t->t = T_OP;
        i++;
        if (c == '<' && i < n && s[i] == '=')
            t->k = O_LE, i++;
        else if (c == '>' && i < n && s[i] == '=')
            t->k = O_GE, i++;
        else if (c == '<' && i < n && s[i] == '>')
            t->k = O_NE, i++;
        else if (c == '?')
            t->t = T_KW, t->k = K_PRINT;
        else if (c == '+' || c == '-' || c == '*' || c == '/' || c == '\\' || c == '^' || c == '(' ||
                 c == ')' || c == ',' || c == ';' || c == ':' || c == '=' || c == '<' || c == '>' ||
                 c == '#' || c == '&')
            t->k = (short)c;
        else {
            char x[4] = {(char)c, 0};
            fail(TR("Unbekanntes Zeichen", "Unknown character"), x);
        }
    }
    tadd()->t = T_EOL;
}

/* ---------- statements and blocks ---------- */
enum { S_NONE, S_IF, S_ELSEIF, S_ELSE, S_ENDIF, S_FOR, S_NEXT, S_DO, S_LOOP, S_WHILE, S_WEND,
       S_SUB, S_ENDSUB, S_FUNC, S_ENDFUNC, S_EXIT, S_LABEL };
typedef struct {
    int name, st, end, np, func;
    int par[16];
} subdef;
static subdef subs[256];
static int nsubs;
typedef struct {
    int name, st;
    double num;
    int isnum;
} label;
static label labels[1024];
static int nlabels;
static int stadd(int line, int a) {
    if (nst >= MAXST)
        fail(TR("Das Programm ist zu lang", "The program is too long"), 0);
    stmt *s = &st[nst];
    mset(s, 0, sizeof *s);
    s->line = line;
    s->a = a;
    s->jump = s->end = -1;
    return nst++;
}
/* the tokens of a line into statements: ':' separates, a one-line IF ... THEN ... ELSE too */
static void split_line(int line, int a, int b) {
    int s = a;
    int depth = 0;
    int ifst = -1; /* a one-line IF of this line */
    int first = nst;
    /* a line number or a label "Name:" at the start */
    if (tk[a].t == T_NUM) {
        int k = stadd(line, a);
        st[k].b = a + 1;
        st[k].kind = S_LABEL;
        if (nlabels < 1024)
            labels[nlabels++] = (label){-1, k, tk[a].n, 1};
        s = a + 1;
    } else if (tk[a].t == T_ID && tk[a + 1].t == T_OP && tk[a + 1].k == ':') {
        int k = stadd(line, a);
        st[k].b = a + 2;
        st[k].kind = S_LABEL;
        if (nlabels < 1024)
            labels[nlabels++] = (label){tk[a].v, k, 0, 0};
        s = a + 2;
    }
    for (int i = s; i <= b; i++) {
        int t = tk[i].t, k = tk[i].k;
        if (t == T_OP && k == '(')
            depth++;
        if (t == T_OP && k == ')')
            depth--;
        int cut = i == b || (t == T_OP && k == ':' && !depth);
        int then_cut = t == T_KW && k == K_THEN && tk[i + 1].t != T_EOL;
        int else_cut = t == T_KW && k == K_ELSE && ifst >= 0 && i > s;
        if (else_cut) { /* ... THEN a ELSE b: the ELSE is a statement of its own */
            int q = stadd(line, s);
            st[q].b = i;
            q = stadd(line, i);
            st[q].b = i + 1;
            s = i + 1;
            continue;
        }
        if (cut || then_cut) {
            int e = then_cut ? i + 1 : i;
            if (e > s) {
                int q = stadd(line, s);
                st[q].b = e;
                if (then_cut && tk[s].t == T_KW && tk[s].k == K_IF) {
                    st[q].inl = 1;
                    ifst = q;
                }
            }
            s = i + 1;
        }
    }
    /* a one-line IF: where its line ends, and its ELSE */
    for (int q = first; q < nst; q++) {
        if (st[q].inl) {
            st[q].end = nst;
            for (int r = q + 1; r < nst; r++)
                if (tk[st[r].a].t == T_KW && tk[st[r].a].k == K_ELSE) {
                    st[q].jump = r;
                    st[r].inl = 2;
                    st[r].end = nst;
                    break;
                }
        }
    }
}
static int kw_at(int p, int k) {
    return tk[p].t == T_KW && tk[p].k == k;
}
static int find_sub(int name) {
    for (int i = 0; i < nsubs; i++)
        if (subs[i].name == name)
            return i;
    return -1;
}
/* matches the blocks: every opening statement knows its end (end), IF its next branch (jump) */
static void prepare(void) {
    int stack[256], sp = 0;
    for (int i = 0; i < nst; i++) {
        stmt *s = &st[i];
        int a = s->a;
        run_line = s->line;
        if (s->kind == S_LABEL)
            continue;
        if (s->inl == 1) {
            s->kind = S_IF;
            continue;
        }
        if (s->inl == 2) {
            s->kind = S_ELSE;
            continue;
        }
        int k = tk[a].t == T_KW ? tk[a].k : 0;
        if (k == K_IF) {
            s->kind = S_IF;
            if (sp >= 256)
                fail(TR("Zu tief verschachtelt", "Nested too deeply"), 0);
            stack[sp++] = i;
        } else if (k == K_ELSEIF || (k == K_ELSE && kw_at(a + 1, K_IF)) || k == K_ELSE) {
            s->kind = k == K_ELSE && !kw_at(a + 1, K_IF) ? S_ELSE : S_ELSEIF;
            if (!sp || st[stack[sp - 1]].kind != S_IF)
                fail(TR("SONST ohne WENN", "ELSE without IF"), 0);
            int q = stack[sp - 1];
            while (st[q].jump >= 0) /* the last branch so far */
                q = st[q].jump;
            if (st[q].kind == S_ELSE)
                fail(TR("Nach SONST kommt kein weiterer Zweig", "No branch after ELSE"), 0);
            st[q].jump = i;
        } else if (k == K_END && (kw_at(a + 1, K_IF))) {
            s->kind = S_ENDIF;
            if (!sp || st[stack[sp - 1]].kind != S_IF)
                fail(TR("ENDE WENN ohne WENN", "END IF without IF"), 0);
            int q = stack[--sp];
            for (int r = q; r >= 0; r = st[r].jump) {
                st[r].end = i;
                if (st[r].jump < 0) {
                    st[r].jump = i;
                    break;
                }
            }
        } else if (k == K_FOR || k == K_DO || k == K_WHILE) {
            s->kind = k == K_FOR ? S_FOR : k == K_DO ? S_DO : S_WHILE;
            if (sp >= 256)
                fail(TR("Zu tief verschachtelt", "Nested too deeply"), 0);
            stack[sp++] = i;
        } else if (k == K_NEXT || k == K_LOOP || k == K_WEND || (k == K_END && kw_at(a + 1, K_WHILE))) {
            int want = k == K_NEXT ? S_FOR : k == K_LOOP ? S_DO : S_WHILE;
            s->kind = k == K_NEXT ? S_NEXT : k == K_LOOP ? S_LOOP : S_WEND;
            if (!sp || st[stack[sp - 1]].kind != want)
                fail(k == K_NEXT   ? TR("WEITER ohne F\x9A""R", "NEXT without FOR")
                     : k == K_LOOP ? TR("SCHLEIFE ohne WIEDERHOLE", "LOOP without DO")
                                   : TR("ENDE SOLANGE ohne SOLANGE", "WEND without WHILE"),
                     0);
            int q = stack[--sp];
            st[q].end = i;
            s->jump = q;
        } else if (k == K_SUB || k == K_FUNCTION) {
            s->kind = k == K_SUB ? S_SUB : S_FUNC;
            if (sp)
                fail(TR("PROZEDUR/FUNKTION nicht innerhalb eines Blocks", "SUB/FUNCTION not inside a block"), 0);
            if (tk[a + 1].t != T_ID)
                fail(TR("Name fehlt", "Name missing"), 0);
            if (find_sub(tk[a + 1].v) >= 0)
                fail(TR("Gibt es schon", "Already defined"), names[tk[a + 1].v]);
            if (nsubs >= 256)
                fail(TR("Zu viele Prozeduren", "Too many subs"), 0);
            subdef *d = &subs[nsubs++];
            d->name = tk[a + 1].v;
            d->st = i;
            d->func = k == K_FUNCTION;
            d->np = 0;
            int p = a + 2;
            if (tk[p].t == T_OP && tk[p].k == '(') {
                p++;
                while (!(tk[p].t == T_OP && tk[p].k == ')')) {
                    if (tk[p].t != T_ID || d->np >= 16)
                        fail(TR("Parameter erwartet", "Parameter expected"), 0);
                    d->par[d->np++] = tk[p++].v;
                    if (tk[p].t == T_OP && tk[p].k == ',')
                        p++;
                    else if (!(tk[p].t == T_OP && tk[p].k == ')'))
                        fail(TR(") erwartet", ") expected"), 0);
                }
            }
            stack[sp++] = i;
        } else if (k == K_END && (kw_at(a + 1, K_SUB) || kw_at(a + 1, K_FUNCTION))) {
            int f = kw_at(a + 1, K_FUNCTION);
            s->kind = f ? S_ENDFUNC : S_ENDSUB;
            if (!sp || st[stack[sp - 1]].kind != (f ? S_FUNC : S_SUB))
                fail(TR("Ende ohne Anfang", "END without its start"), 0);
            int q = stack[--sp];
            st[q].end = i;
            s->jump = q;
            subs[nsubs - 1].end = i;
        } else if (k == K_EXIT) {
            s->kind = S_EXIT;
            int want = kw_at(a + 1, K_FOR) ? S_FOR : kw_at(a + 1, K_DO) ? S_DO : kw_at(a + 1, K_WHILE) ? S_WHILE
                     : kw_at(a + 1, K_SUB) ? S_SUB : kw_at(a + 1, K_FUNCTION) ? S_FUNC : 0;
            for (int q = sp - 1; q >= 0; q--) {
                int kk = st[stack[q]].kind;
                if (want ? kk == want : (kk == S_FOR || kk == S_DO || kk == S_WHILE)) {
                    s->jump = stack[q];
                    break;
                }
            }
            if (s->jump < 0)
                fail(TR("VERLASSE ausserhalb einer Schleife", "EXIT outside a loop"), 0);
        }
    }
    if (sp) {
        run_line = st[stack[sp - 1]].line;
        int kk = st[stack[sp - 1]].kind;
        fail(kk == S_IF    ? TR("ENDE WENN fehlt", "END IF missing")
             : kk == S_FOR ? TR("WEITER fehlt", "NEXT missing")
             : kk == S_DO  ? TR("SCHLEIFE fehlt", "LOOP missing")
             : kk == S_WHILE ? TR("ENDE SOLANGE fehlt", "WEND missing")
                           : TR("ENDE PROZEDUR/FUNKTION fehlt", "END SUB/FUNCTION missing"),
             0);
    }
}

/* ---------- variables ---------- */
typedef struct {
    int d1, d2, isstr;
    val *v;
} arr;
typedef struct {
    val v;
    arr *a;
    int set;
} var;
static var *gv; /* the global variables, by name number */
typedef struct {
    int name;
    var x;
} local;
typedef struct {
    int sub, ret, rtp, rb, nloc;
    local loc[40];
    val result;
} frame;
#define MAXFR 200
static frame *frs;
static int nfr;
typedef struct {
    int st, depth, name;
    double lim, step;
} loopf;
static loopf lps[256];
static int nlp;
static int is_strname(int n) {
    size_t l = slen(names[n]);
    return l && names[n][l - 1] == '$';
}
static var *vref(int n) {
    if (nfr) {
        frame *f = &frs[nfr - 1];
        for (int i = 0; i < f->nloc; i++)
            if (f->loc[i].name == n)
                return &f->loc[i].x;
    }
    return &gv[n];
}
static void vinit(var *x, int n) {
    if (!x->set) {
        x->v = is_strname(n) ? vstr("") : vnum(0);
        x->set = 1;
    }
}
static var *local_new(int n) {
    frame *f = &frs[nfr - 1];
    for (int i = 0; i < f->nloc; i++)
        if (f->loc[i].name == n)
            return &f->loc[i].x;
    if (f->nloc >= 40)
        fail(TR("Zu viele lokale Variablen", "Too many local variables"), 0);
    local *l = &f->loc[f->nloc++];
    mset(l, 0, sizeof *l);
    l->name = n;
    vinit(&l->x, n);
    return &l->x;
}
static void arr_make(var *x, int n, int d1, int d2) {
    if (d1 < 0 || d2 < 0 || (long)(d1 + 1) * (d2 + 1) > 4000000)
        fail(TR("Feldgr\x94""sse nicht m\x94""glich", "Array size not possible"), names[n]);
    arr *a = bmalloc(sizeof *a);
    long cnt = (long)(d1 + 1) * (d2 + 1);
    val *v = bmalloc((size_t)cnt * sizeof *v);
    if (!a || !v)
        fail(TR("Zu wenig Speicher", "Out of memory"), 0);
    a->d1 = d1, a->d2 = d2, a->isstr = is_strname(n), a->v = v;
    for (long i = 0; i < cnt; i++)
        v[i] = a->isstr ? vstr("") : vnum(0);
    if (x->a) { /* DIM again: the old one goes */
        long oc = (long)(x->a->d1 + 1) * (x->a->d2 + 1);
        for (long i = 0; i < oc; i++)
            vfree(&x->a->v[i]);
        bfree(x->a->v);
        bfree(x->a);
    }
    x->a = a;
}

/* ---------- the screen: kept here too, for scrolling and when the window changes ---------- */
#define SW 240
#define SH 90
static unsigned char sch[SH][SW], sfg[SH][SW], sbg[SH][SW];
static int W = 60, H = 18, cx, cy, fgc = 15, bgc = 0, cursor_on;
static long last_show, sound_end;
static void cell(int x, int y, int c) {
    if (x < 0 || y < 0 || x >= W || y >= H || x >= SW || y >= SH)
        return;
    sch[y][x] = (unsigned char)c, sfg[y][x] = (unsigned char)fgc, sbg[y][x] = (unsigned char)bgc;
    vx_paint(x, y, (char)c, (uint8_t)fgc, (uint8_t)bgc);
}
static void repaint(void) {
    for (int y = 0; y < H && y < SH; y++)
        for (int x = 0; x < W && x < SW; x++)
            vx_paint(x, y, (char)(sch[y][x] ? sch[y][x] : ' '), sfg[y][x], sbg[y][x]);
}
static void check_size(void) {
    int w = vx_cols(), h = vx_rows();
    if (w > SW)
        w = SW;
    if (h > SH)
        h = SH;
    if (w != W || h != H) {
        for (int y = 0; y < SH; y++) /* new parts of the window get the background */
            for (int x = 0; x < SW; x++)
                if ((x >= W || y >= H) && !sch[y][x])
                    sch[y][x] = ' ', sfg[y][x] = (unsigned char)fgc, sbg[y][x] = (unsigned char)bgc;
        W = w, H = h;
        repaint();
    }
}
static void clear_screen(void) {
    for (int y = 0; y < SH; y++)
        for (int x = 0; x < SW; x++)
            sch[y][x] = ' ', sfg[y][x] = (unsigned char)fgc, sbg[y][x] = (unsigned char)bgc;
    cx = cy = 0;
    repaint();
}
static void scroll(void) {
    for (int y = 1; y < H; y++) {
        mcpy(sch[y - 1], sch[y], SW);
        mcpy(sfg[y - 1], sfg[y], SW);
        mcpy(sbg[y - 1], sbg[y], SW);
    }
    for (int x = 0; x < SW; x++)
        sch[H - 1][x] = ' ', sfg[H - 1][x] = (unsigned char)fgc, sbg[H - 1][x] = (unsigned char)bgc;
    repaint();
}
static void newline(void) {
    cx = 0;
    if (++cy >= H) {
        scroll();
        cy = H - 1;
    }
}
static void out_char(int c) {
    if (c == '\n') {
        newline();
        return;
    }
    if (cx >= W)
        newline();
    cell(cx++, cy, c);
}
static void out_text(const char *s) {
    for (; *s; s++)
        out_char((unsigned char)*s);
}
static void show(void) {
    check_size();
    if (cursor_on)
        vx_sys(23, 10, cx < W ? cx : W - 1, cy);
    vx_show();
    last_show = vx_ms();
}

/* ---------- keys: collected while the program runs, INKEY$ takes them one by one ---------- */
static int kq[64], kqh, kqt;
static void poll_keys(void) {
    int k;
    while ((k = vx_key())) {
        if (k >= VK_MENU)
            continue;
        int n = (kqh + 1) & 63;
        if (n != kqt) {
            kq[kqh] = k;
            kqh = n;
        }
    }
}
static int key_get(void) {
    poll_keys();
    if (kqh == kqt)
        return 0;
    int k = kq[kqt];
    kqt = (kqt + 1) & 63;
    return k;
}
static void maybe_show(void) {
    if (vx_ms() - last_show >= 25) {
        poll_keys();
        show();
    }
}
static void wait_ms(long ms) {
    show();
    long end = vx_ms() + ms;
    for (;;) {
        long now = vx_ms();
        if (now >= end)
            break;
        vx_wait(end - now);
        poll_keys();
    }
}
static const char *const key_en[] = {"UP", "DOWN", "LEFT", "RIGHT", "HOME", "END", "PGUP", "PGDN",
                                     "INS", "DEL", "ENTER", "ESC", "BACKSPACE", "TAB"};
static const char *const key_de[] = {"HOCH", "RUNTER", "LINKS", "RECHTS", "POS1", "ENDE", "BILDAUF",
                                     "BILDAB", "EINFG", "ENTF", "ENTER", "ESC", "RUECKTASTE", "TAB"};
static val key_val(int k, int de) {
    char b[8];
    if (!k)
        return vstr("");
    if (k >= VK_F1 && k <= VK_F12) {
        b[0] = 'F';
        int n = k - VK_F1 + 1, i = 1;
        if (n >= 10)
            b[i++] = '1';
        b[i++] = (char)('0' + n % 10);
        b[i] = 0;
        return vstr(b);
    }
    if (k >= VK_UP && k <= VK_TAB) {
        const char *const *names_ = de ? key_de : key_en;
        return vstr(names_[k - VK_UP]);
    }
    b[0] = (char)k;
    b[1] = 0;
    return vstr(b);
}
/* held keys, by name: the scan codes of the keyboard */
static int scan_of(const char *s) {
    static const struct {
        const char *n;
        int c;
    } m[] = {{"LEFT", 0x4B}, {"LINKS", 0x4B}, {"RIGHT", 0x4D}, {"RECHTS", 0x4D}, {"UP", 0x48},
             {"HOCH", 0x48}, {"DOWN", 0x50}, {"RUNTER", 0x50}, {"SPACE", 0x39}, {"LEERTASTE", 0x39},
             {" ", 0x39}, {"ENTER", 0x1C}, {"SHIFT", 0x2A}, {"UMSCHALT", 0x2A}, {"CTRL", 0x1D},
             {"STRG", 0x1D}, {"ALT", 0x38}, {"TAB", 0x0F}, {0, 0}};
    char u[20];
    int k = 0;
    for (; s[k] && k < 19; k++)
        u[k] = (char)up((unsigned char)s[k]);
    u[k] = 0;
    for (int i = 0; m[i].n; i++)
        if (!scmp(m[i].n, u))
            return m[i].c;
    if (k == 1) {
        static const char row1[] = "QWERTYUIOP", row2[] = "ASDFGHJKL", row3[] = "ZXCVBNM";
        int c = u[0];
        if (c >= '1' && c <= '9')
            return 0x02 + c - '1';
        if (c == '0')
            return 0x0B;
        if (!EN && c == 'Z') /* the German keyboard: Z and Y change places */
            c = 'Y';
        else if (!EN && c == 'Y')
            c = 'Z';
        for (int i = 0; row1[i]; i++)
            if (row1[i] == c)
                return 0x10 + i;
        for (int i = 0; row2[i]; i++)
            if (row2[i] == c)
                return 0x1E + i;
        for (int i = 0; row3[i]; i++)
            if (row3[i] == c)
                return 0x2C + i;
    }
    return -1;
}

/* ---------- reading the tokens of the statement that runs ---------- */
static int pc, tp, tb; /* statement, token, end of the statement's tokens */
static int stopped;
static tok eolt = {T_EOL, 0, 0, 0};
static tok *T(void) {
    return tp < tb ? &tk[tp] : &eolt;
}
static int is_op(int c) {
    tok *t = T();
    return t->t == T_OP && t->k == c;
}
static int is_kw(int k) {
    tok *t = T();
    return t->t == T_KW && t->k == k;
}
static int accept_op(int c) {
    if (is_op(c)) {
        tp++;
        return 1;
    }
    return 0;
}
static int accept_kw(int k) {
    if (is_kw(k)) {
        tp++;
        return 1;
    }
    return 0;
}
static void expect_op(int c) {
    if (!accept_op(c)) {
        char x[4] = {(char)c, 0};
        fail(TR("Erwartet", "Expected"), x);
    }
}
static int at_end(void) {
    return T()->t == T_EOL;
}
static const char *tok_text(void) {
    static char b[48];
    tok *t = T();
    if (t->t == T_ID)
        return names[t->v];
    if (t->t == T_KW)
        for (int i = 0; kws[i].w; i++)
            if (kws[i].k == t->k)
                return kws[i].w;
    if (t->t == T_NUM) {
        num_text(t->n, b);
        return b;
    }
    if (t->t == T_STR)
        return "\"...\"";
    if (t->t == T_OP) {
        b[0] = (char)t->k, b[1] = 0;
        if (t->k == O_LE)
            return "<=";
        if (t->k == O_GE)
            return ">=";
        if (t->k == O_NE)
            return "<>";
        return b;
    }
    return TR("Zeilenende", "end of line");
}

/* ---------- expressions ---------- */
static val expr(void);
static val call_user(int si, val *args, int na);
static double nexpr(void) {
    val v = expr();
    if (v.t) {
        vfree(&v);
        fail(TR("Zahl erwartet, nicht Text", "Number expected, not text"), 0);
    }
    return v.n;
}
static char *sexpr(void) {
    val v = expr();
    if (!v.t) {
        char b[40];
        num_text(v.n, b);
        return sdup(b, slen(b)); /* numbers are welcome where text is wanted */
    }
    return v.s;
}
static int truth(val v) {
    int r = v.t ? v.s[0] != 0 : v.n != 0;
    vfree(&v);
    return r;
}
static val *arr_elem(var *x, int n, int write) {
    /* tp is at '(' */
    expect_op('(');
    double i = nexpr(), j = 0;
    int two = accept_op(',');
    if (two)
        j = nexpr();
    expect_op(')');
    if (!x->a) { /* filled without DIM: 0 to 10, like in other BASICs; read first: a typo */
        if (!write)
            fail(TR("Unbekannte Funktion oder Feld", "Unknown function or array"), names[n]);
        arr_make(x, n, 10, two ? 10 : 0);
    }
    long a = (long)i, b = (long)j;
    if (a < 0 || a > x->a->d1 || b < 0 || b > x->a->d2 || (two && !x->a->d2 && b))
        fail(TR("Index ausserhalb des Feldes", "Index outside the array"), names[n]);
    return &x->a->v[a * (x->a->d2 + 1) + b];
}
static int fn_find(int name) {
    for (int i = 0; fns[i].w; i++)
        if (!scmp(fns[i].w, names[name]))
            return i;
    return -1;
}
static double rnd01(void) {
    return (double)vx_random(1 << 30) / (double)(1 << 30);
}
static double atan_(double x) {
    int inv = 0, neg = x < 0;
    if (neg)
        x = -x;
    if (x > 1) {
        x = 1 / x;
        inv = 1;
    }
    /* atan(x) for 0..1: halve the angle twice, then the series */
    double y = x / (1 + sqrt(1 + x * x));
    y = y / (1 + sqrt(1 + y * y));
    double y2 = y * y, s = 0, p = y;
    for (int k = 0; k < 12; k++, p *= y2)
        s += (k & 1 ? -p : p) / (2 * k + 1);
    s *= 4;
    if (inv)
        s = 1.5707963267948966 - s;
    return neg ? -s : s;
}
static void days_to_date(long d, int *y, int *m, int *dd) {
    long z = d + 719468, era = (z >= 0 ? z : z - 146096) / 146097;
    long doe = z - era * 146097, yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    long yy = yoe + era * 400, doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
    *dd = (int)(doy - (153 * mp + 2) / 5 + 1);
    *m = (int)(mp < 10 ? mp + 3 : mp - 9);
    *y = (int)(yy + (*m <= 2));
}
static void two(char *o, int v) {
    o[0] = (char)('0' + v / 10 % 10), o[1] = (char)('0' + v % 10);
}
static val builtin(int fi, int de) {
    int f = fns[fi].f;
    val a[3] = {{0, 0, 0}, {0, 0, 0}, {0, 0, 0}};
    int na = 0;
    if (accept_op('(')) {
        if (!is_op(')'))
            do {
                if (na >= 3)
                    fail(TR("Zu viele Werte f\x81""r", "Too many values for"), fns[fi].w);
                a[na++] = expr();
            } while (accept_op(','));
        expect_op(')');
    }
    if (na < fns[fi].min || na > fns[fi].max)
        fail(TR("Falsche Anzahl von Werten f\x81""r", "Wrong number of values for"), fns[fi].w);
    /* which are text: the first of the text functions and LEN, ASC, VAL, INSTR, LOAD$ ... */
    for (int i = 0; i < na; i++) {
        int want_text = (f == F_LEFT || f == F_RIGHT || f == F_MID || f == F_UCASE || f == F_LCASE ||
                         f == F_TRIM || f == F_LEN || f == F_ASC || f == F_VAL || f == F_LOAD ||
                         f == F_EXISTS || f == F_KEYDOWN || f == F_LINES || f == F_LINE) && i == 0;
        want_text |= f == F_INSTR && i < 2;
        want_text |= f == F_STRING && i == 1;
        if (want_text && !a[i].t) {
            char b[40];
            num_text(a[i].n, b);
            a[i] = vstr(b);
        } else if (!want_text && a[i].t && !(f == F_STRING && i == 1)) {
            for (int k = 0; k < na; k++)
                vfree(&a[k]);
            fail(TR("Zahl erwartet bei", "Number expected for"), fns[fi].w);
        }
    }
    val r = vnum(0);
    double x = na ? a[0].n : 0;
    char b[64];
    switch (f) {
        case F_ABS: r.n = x < 0 ? -x : x; break;
        case F_INT: r.n = fl(x); break;
        case F_SQR:
            if (x < 0)
                fail(TR("Wurzel aus einer negativen Zahl", "Square root of a negative number"), 0);
            r.n = sqrt(x);
            break;
        case F_SIN: r.n = sin(x); break;
        case F_COS: r.n = cos(x); break;
        case F_TAN: {
            double c = cos(x);
            r.n = c == 0 ? 1e300 : sin(x) / c;
            break;
        }
        case F_ATN: r.n = atan_(x); break;
        case F_LOG:
            if (x <= 0)
                fail(TR("LOG braucht eine Zahl \x81""ber 0", "LOG needs a number above 0"), 0);
            r.n = log(x);
            break;
        case F_EXP: r.n = exp(x); break;
        case F_SGN: r.n = x > 0 ? 1 : x < 0 ? -1 : 0; break;
        case F_RND: r.n = rnd01(); break;
        case F_RANDOM: { /* ZUFALL(6): 1 to 6, ZUFALL(10, 20): 10 to 20 */
            long lo = na == 2 ? (long)a[0].n : 1, hi = na == 2 ? (long)a[1].n : (long)a[0].n;
            if (hi < lo) {
                long t = lo;
                lo = hi, hi = t;
            }
            r.n = (double)(lo + vx_random((int)(hi - lo + 1 > 0x7FFFFFFF ? 0x7FFFFFFF : hi - lo + 1)));
            break;
        }
        case F_ROUND: {
            double s = 1;
            for (int i = 0; na == 2 && i < (int)a[1].n && i < 12; i++)
                s *= 10;
            r.n = fl(x * s + .5) / s;
            break;
        }
        case F_MIN: r.n = a[0].n < a[1].n ? a[0].n : a[1].n; break;
        case F_MAX: r.n = a[0].n > a[1].n ? a[0].n : a[1].n; break;
        case F_LEN: r.n = (double)slen(a[0].s); break;
        case F_LEFT: case F_RIGHT: case F_MID: {
            long l = (long)slen(a[0].s), s = 0, n = 0;
            if (f == F_LEFT)
                n = (long)a[1].n;
            else if (f == F_RIGHT)
                n = (long)a[1].n, s = l - n;
            else {
                s = (long)a[1].n - 1;
                n = na == 3 ? (long)a[2].n : l;
            }
            if (s < 0) {
                n += s;
                s = 0;
            }
            if (s > l)
                s = l;
            if (n < 0)
                n = 0;
            if (s + n > l)
                n = l - s;
            r = vstr_n(a[0].s + s, (size_t)n);
            break;
        }
        case F_UCASE: case F_LCASE: {
            r = vstr(a[0].s);
            for (char *p = r.s; *p; p++) {
                unsigned c = (unsigned char)*p;
                if (f == F_UCASE) {
                    *p = (char)up((int)c);
                    if (c == 0x84) *p = (char)0x8E;
                    if (c == 0x94) *p = (char)0x99;
                    if (c == 0x81) *p = (char)0x9A;
                } else {
                    if (c >= 'A' && c <= 'Z') *p = (char)(c + 32);
                    if (c == 0x8E) *p = (char)0x84;
                    if (c == 0x99) *p = (char)0x94;
                    if (c == 0x9A) *p = (char)0x81;
                }
            }
            break;
        }
        case F_STR: num_text(x, b); r = vstr(b); break;
        case F_VAL: r.n = text_num(a[0].s, 0); break;
        case F_CHR: b[0] = (char)(int)x, b[1] = 0; r = vstr(b); break;
        case F_ASC: r.n = (unsigned char)a[0].s[0]; break;
        case F_INSTR: { /* FINDE(text$, such$ [, ab]): position from 1, 0 = not there */
            const char *h = a[0].s, *n = a[1].s;
            long from = na == 3 ? (long)a[2].n - 1 : 0, hl = (long)slen(h), nl = (long)slen(n);
            r.n = 0;
            for (long i = from < 0 ? 0 : from; i + nl <= hl; i++) {
                long k = 0;
                while (k < nl && h[i + k] == n[k])
                    k++;
                if (k == nl) {
                    r.n = (double)(i + 1);
                    break;
                }
            }
            break;
        }
        case F_TRIM: {
            const char *s = a[0].s;
            while (*s == ' ')
                s++;
            size_t l = slen(s);
            while (l && s[l - 1] == ' ')
                l--;
            r = vstr_n(s, l);
            break;
        }
        case F_SPACE: case F_STRING: {
            long n = (long)(f == F_SPACE ? x : a[0].n);
            if (n < 0)
                n = 0;
            if (n > 100000)
                fail(TR("Zu lang", "Too long"), 0);
            char c = f == F_SPACE ? ' ' : a[1].t ? a[1].s[0] : (char)(int)a[1].n;
            r.t = 1;
            r.s = bmalloc((size_t)n + 1);
            if (!r.s)
                fail(TR("Zu wenig Speicher", "Out of memory"), 0);
            mset(r.s, c, (size_t)n);
            r.s[n] = 0;
            break;
        }
        case F_INKEY:
            maybe_show();
            r = key_val(key_get(), de);
            break;
        case F_WAITKEY: {
            int k;
            show();
            while (!(k = key_get())) {
                vx_wait(-1);
                poll_keys();
            }
            r = key_val(k, de);
            break;
        }
        case F_KEYDOWN: {
            int sc = scan_of(a[0].s);
            if (sc < 0)
                fail(TR("Unbekannte Taste", "Unknown key"), a[0].s);
            maybe_show();
            r.n = vx_held(sc) ? 1 : 0;
            break;
        }
        case F_TIMER: r.n = (double)vx_ms() / 1000.0; break;
        case F_TIME: {
            long t = (long)vx_time() % 86400;
            two(b, (int)(t / 3600)), b[2] = ':', two(b + 3, (int)(t / 60 % 60)), b[5] = ':',
                two(b + 6, (int)(t % 60)), b[8] = 0;
            r = vstr(b);
            break;
        }
        case F_DATE: {
            int y, m, d;
            days_to_date((long)vx_time() / 86400, &y, &m, &d);
            if (de) {
                two(b, d), b[2] = '.', two(b + 3, m), b[5] = '.';
                two(b + 6, y / 100), two(b + 8, y % 100), b[10] = 0;
            } else {
                two(b, y / 100), two(b + 2, y % 100), b[4] = '-', two(b + 5, m), b[7] = '-';
                two(b + 8, d), b[10] = 0;
            }
            r = vstr(b);
            break;
        }
        case F_COLS: check_size(); r.n = W; break;
        case F_ROWS: check_size(); r.n = H; break;
        case F_LOAD: {
            vx_stat_t s;
            if (vx_stat(a[0].s, &s) < 0 || s.dir)
                fail(TR("Datei nicht gefunden", "File not found"), a[0].s);
            if (s.size > (1 << 22))
                fail(TR("Datei zu gross (max. 4 MB)", "File too big (4 MB max)"), a[0].s);
            r.t = 1;
            r.s = bmalloc((size_t)s.size + 1);
            if (!r.s)
                fail(TR("Zu wenig Speicher", "Out of memory"), 0);
            long n = vx_read(a[0].s, r.s, (size_t)s.size);
            if (n < 0)
                fail(TR("Datei nicht lesbar", "File cannot be read"), a[0].s);
            long o = 0;
            for (long i = 0; i < n; i++)
                if (r.s[i] && r.s[i] != '\r')
                    r.s[o++] = r.s[i];
            r.s[o] = 0;
            break;
        }
        case F_EXISTS: {
            vx_stat_t s;
            r.n = vx_stat(a[0].s, &s) >= 0 ? 1 : 0;
            break;
        }
        case F_RGB: r.n = vx_rgb((int)a[0].n, (int)a[1].n, (int)a[2].n); break;
        case F_PI: r.n = 3.14159265358979323846; break;
        case F_CSRX: r.n = cx + 1; break;
        case F_CSRY: r.n = cy + 1; break;
        case F_LINES: case F_LINE: { /* lines of a text, as from LADE$ */
            const char *s = a[0].s;
            long want = f == F_LINE ? (long)a[1].n : -1, n = 0;
            const char *ls = s;
            r = f == F_LINE ? vstr("") : vnum(0);
            for (const char *p = s;; p++) {
                if (*p == '\n' || !*p) {
                    if (*p || p > ls) {
                        n++;
                        if (n == want) {
                            vfree(&r);
                            r = vstr_n(ls, (size_t)(p - ls));
                            break;
                        }
                    }
                    if (!*p)
                        break;
                    ls = p + 1;
                }
            }
            if (f == F_LINES)
                r.n = (double)n;
            break;
        }
    }
    for (int i = 0; i < na; i++)
        vfree(&a[i]);
    return r;
}
static val atom(void) {
    tok *t = T();
    if (t->t == T_NUM) {
        tp++;
        return vnum(t->n);
    }
    if (t->t == T_STR) {
        tp++;
        return vstr(lits[t->v]);
    }
    if (accept_op('(')) {
        val v = expr();
        expect_op(')');
        return v;
    }
    if (t->t == T_ID) {
        int n = t->v;
        tp++;
        int fi = fn_find(n);
        if (fi >= 0 && fns[fi].min && !is_op('('))
            fi = -1; /* LAENGE without (...) is a variable of that name */
        if (fi >= 0) {
            const char *w = names[n]; /* the German names give German key names and dates */
            int de = !scmp(w, "TASTE$") || !scmp(w, "WARTETASTE$") || !scmp(w, "DATUM$");
            return builtin(fi, de);
        }
        int si = find_sub(n);
        if (si >= 0) {
            if (!subs[si].func)
                fail(TR("Eine PROZEDUR gibt keinen Wert", "A SUB gives no value"), names[n]);
            val args[16];
            int na = 0;
            if (accept_op('(')) {
                if (!is_op(')'))
                    do {
                        if (na >= 16)
                            fail(TR("Zu viele Werte", "Too many values"), names[n]);
                        args[na++] = expr();
                    } while (accept_op(','));
                expect_op(')');
            }
            return call_user(si, args, na);
        }
        var *x = vref(n);
        if (is_op('(')) {
            val *e = arr_elem(x, n, 0);
            return e->t ? vstr(e->s) : vnum(e->n);
        }
        vinit(x, n);
        return x->v.t ? vstr(x->v.s) : vnum(x->v.n);
    }
    fail(TR("Unerwartet", "Unexpected"), tok_text());
}
static val power(void) {
    val a = atom();
    if (accept_op('^')) {
        val b;
        if (accept_op('-')) {
            b = power();
            if (!b.t)
                b.n = -b.n;
        } else
            b = power();
        if (a.t || b.t)
            fail(TR("^ geht nur mit Zahlen", "^ works only with numbers"), 0);
        double x = a.n, y = b.n, r;
        if (y == (long)y && y >= 0 && y < 64) {
            r = 1;
            for (long i = 0; i < (long)y; i++)
                r *= x;
        } else if (x < 0)
            fail(TR("Negative Zahl hoch Bruch", "Negative number to a fraction"), 0);
        else
            r = x == 0 ? 0 : exp(y * log(x));
        return vnum(r);
    }
    return a;
}
static val unary(void) {
    if (accept_op('-')) {
        val v = unary();
        if (v.t)
            fail(TR("Minus vor Text", "Minus before text"), 0);
        v.n = -v.n;
        return v;
    }
    if (accept_op('+'))
        return unary();
    return power();
}
static val mul(void) {
    val a = unary();
    for (;;) {
        int op = is_op('*') ? '*' : is_op('/') ? '/' : is_op('\\') ? '\\' : is_kw(K_MOD) ? 'm' : 0;
        if (!op)
            return a;
        tp++;
        val b = unary();
        if (a.t || b.t)
            fail(TR("Rechnen geht nur mit Zahlen", "Arithmetic works only with numbers"), 0);
        if ((op == '/' || op == '\\' || op == 'm') && b.n == 0)
            fail(TR("Division durch null", "Division by zero"), 0);
        if (op == '*')
            a.n *= b.n;
        else if (op == '/')
            a.n /= b.n;
        else if (op == '\\')
            a.n = (double)((long)a.n / (long)b.n);
        else
            a.n = a.n - b.n * fl(a.n / b.n);
    }
}
static val add(void) {
    val a = mul();
    for (;;) {
        int op = is_op('+') ? '+' : is_op('-') ? '-' : is_op('&') ? '&' : 0;
        if (!op)
            return a;
        tp++;
        val b = mul();
        if (op == '&' || (op == '+' && (a.t || b.t))) { /* joining texts; numbers become text */
            char x[40], y[40];
            const char *s1 = a.t ? a.s : (num_text(a.n, x), x), *s2 = b.t ? b.s : (num_text(b.n, y), y);
            size_t l1 = slen(s1), l2 = slen(s2);
            char *s = bmalloc(l1 + l2 + 1);
            if (!s)
                fail(TR("Zu wenig Speicher", "Out of memory"), 0);
            mcpy(s, s1, l1);
            mcpy(s + l1, s2, l2 + 1);
            vfree(&a);
            vfree(&b);
            a.t = 1, a.s = s;
            continue;
        }
        if (a.t || b.t)
            fail(TR("Minus geht nur mit Zahlen", "Minus works only with numbers"), 0);
        a.n = op == '+' ? a.n + b.n : a.n - b.n;
    }
}
static val compare(void) {
    val a = add();
    for (;;) {
        int op = 0;
        tok *t = T();
        if (t->t == T_OP && (t->k == '=' || t->k == '<' || t->k == '>' || t->k == O_LE || t->k == O_GE || t->k == O_NE))
            op = t->k;
        if (!op)
            return a;
        tp++;
        val b = add();
        double d;
        if (a.t && b.t)
            d = scmp(a.s, b.s);
        else if (!a.t && !b.t)
            d = a.n < b.n ? -1 : a.n > b.n ? 1 : 0;
        else
            fail(TR("Text und Zahl lassen sich nicht vergleichen", "Text and number cannot be compared"), 0);
        vfree(&a);
        vfree(&b);
        int r = op == '=' ? d == 0 : op == '<' ? d < 0 : op == '>' ? d > 0 : op == O_LE ? d <= 0 : op == O_GE ? d >= 0 : d != 0;
        a = vnum(r);
    }
}
static val lnot(void) {
    if (accept_kw(K_NOT))
        return vnum(!truth(lnot()));
    return compare();
}
static val land(void) {
    val a = lnot();
    while (accept_kw(K_AND)) {
        int x = truth(a), y = truth(lnot());
        a = vnum(x && y);
    }
    return a;
}
static val expr(void) {
    val a = land();
    for (;;) {
        if (accept_kw(K_OR)) {
            int x = truth(a), y = truth(land());
            a = vnum(x || y);
        } else if (accept_kw(K_XOR)) {
            int x = truth(a), y = truth(land());
            a = vnum(x != y);
        } else
            return a;
    }
}

/* ---------- statements ---------- */
static char result_path[300];
static void result(const char *s) {
    if (result_path[0])
        vx_write(result_path, s, slen(s));
}
static void end_check(void) {
    if (!at_end())
        fail(TR("Unerwartet", "Unexpected"), tok_text());
}
/* a value into a variable or array element: text into NAME$, numbers into the others */
static void store(val *dst, int isstr, val v, int name) {
    if (isstr && !v.t) {
        char b[40];
        num_text(v.n, b);
        v = vstr(b);
    } else if (!isstr && v.t) {
        vfree(&v);
        fail(TR("Text passt nicht in eine Zahlenvariable (Name ohne $)",
                "Text does not fit into a number variable (name without $)"),
             names[name]);
    }
    vfree(dst);
    *dst = v;
}
/* the place a name with an optional (index) stands for; tp is at the name */
static val *lvalue(int *namep) {
    if (T()->t != T_ID)
        fail(TR("Variable erwartet", "Variable expected"), tok_text());
    int n = T()->v;
    tp++;
    *namep = n;
    var *x = vref(n);
    if (is_op('('))
        return arr_elem(x, n, 1);
    vinit(x, n);
    return &x->v;
}
static int line_input(char *b, int max) {
    int n = 0;
    int was = cursor_on;
    cursor_on = 1;
    for (;;) {
        show();
        int k = key_get();
        if (!k) {
            vx_wait(-1);
            continue;
        }
        if (k == VK_ENTER)
            break;
        if (k == VK_BS && n) {
            n--;
            if (cx > 0)
                cx--;
            else if (cy > 0) {
                cy--;
                cx = W - 1;
            }
            cell(cx, cy, ' ');
            continue;
        }
        if (k >= 32 && k < 256 && k != 127 && n < max - 1) {
            b[n++] = (char)k;
            out_char(k);
        }
    }
    b[n] = 0;
    cursor_on = was;
    if (!was)
        vx_sys(23, 10, -1, 0);
    newline();
    return n;
}
static void do_print(void) {
    int nl = 1;
    while (!at_end()) {
        if (accept_op(';')) {
            nl = 0;
            continue;
        }
        if (accept_op(',')) { /* to the next column of 14 */
            nl = 0;
            int z = (cx / 14 + 1) * 14;
            if (z >= W)
                newline();
            else
                while (cx < z)
                    out_char(' ');
            continue;
        }
        val v = expr();
        if (v.t)
            out_text(v.s);
        else {
            char b[40];
            num_text(v.n, b);
            out_text(b);
        }
        vfree(&v);
        nl = 1;
    }
    if (nl)
        newline();
    maybe_show();
}
static void do_input(void) {
    if (T()->t == T_STR && (tk[tp + 1].t == T_OP && (tk[tp + 1].k == ';' || tk[tp + 1].k == ','))) {
        out_text(lits[T()->v]);
        tp++;
        if (accept_op(';'))
            out_text("? ");
        else
            tp++;
    } else
        out_text("? ");
    int start = tp;
    for (;;) {
        char b[256];
        line_input(b, sizeof b);
        tp = start;
        const char *p = b;
        int ok = 1;
        do {
            int n;
            val *d = lvalue(&n);
            /* several variables: the answer is split at commas */
            const char *e = p;
            while (*e && !(*e == ',' && !at_end() && is_op(',')))
                e++;
            if (is_strname(n))
                store(d, 1, vstr_n(p, (size_t)(e - p)), n);
            else {
                const char *q;
                double v = text_num(p, &q);
                while (q < e && (*q == ' '))
                    q++;
                if (q == p || q != e) {
                    ok = 0;
                    break;
                }
                store(d, 0, vnum(v), n);
            }
            p = *e ? e + 1 : e;
        } while (accept_op(','));
        if (ok)
            break;
        out_text(TR("Bitte eine Zahl eingeben: ", "Please enter a number: "));
    }
    end_check();
}
static int label_of(void) {
    tok *t = T();
    for (int i = 0; i < nlabels; i++)
        if ((t->t == T_ID && !labels[i].isnum && labels[i].name == t->v) ||
            (t->t == T_NUM && labels[i].isnum && labels[i].num == t->n))
            return labels[i].st;
    fail(TR("Sprungmarke nicht gefunden", "Label not found"), tok_text());
}
static void pop_loops(void) {
    while (nlp && lps[nlp - 1].depth > nfr)
        nlp--;
}
static void do_return(void) {
    frame *f = &frs[nfr - 1];
    (void)f;
    nfr--;
    pop_loops();
}
static void free_frame(frame *f) {
    for (int i = 0; i < f->nloc; i++) {
        vfree(&f->loc[i].x.v);
        if (f->loc[i].x.a) {
            arr *a = f->loc[i].x.a;
            long c = (long)(a->d1 + 1) * (a->d2 + 1);
            for (long k = 0; k < c; k++)
                vfree(&a->v[k]);
            bfree(a->v);
            bfree(a);
        }
    }
    f->nloc = 0;
}
static void run(int level);
static val call_user(int si, val *args, int na) {
    subdef *d = &subs[si];
    if (na != d->np) {
        for (int i = 0; i < na; i++)
            vfree(&args[i]);
        fail(TR("Falsche Anzahl von Werten f\x81""r", "Wrong number of values for"), names[d->name]);
    }
    if (nfr >= MAXFR)
        fail(TR("Zu tief verschachtelte Aufrufe", "Calls nested too deeply"), names[d->name]);
    frame *f = &frs[nfr];
    mset(f, 0, sizeof *f);
    f->sub = si;
    f->result = is_strname(d->name) ? vstr("") : vnum(0);
    int spc = pc, stp = tp, stb = tb;
    nfr++;
    for (int i = 0; i < na; i++) {
        var *x = local_new(d->par[i]);
        store(&x->v, is_strname(d->par[i]), args[i], d->par[i]);
    }
    pc = d->st + 1;
    run(nfr);
    val r = frs[nfr].result; /* the frame that just ended */
    free_frame(&frs[nfr]);
    pc = spc, tp = stp, tb = stb;
    run_line = st[pc].line;
    return r;
}
static void call_stmt(int si) {
    val args[16];
    int na = 0;
    int paren = accept_op('(');
    if (!(paren ? is_op(')') : at_end()))
        do {
            if (na >= 16)
                fail(TR("Zu viele Werte", "Too many values"), names[subs[si].name]);
            args[na++] = expr();
        } while (accept_op(','));
    if (paren)
        expect_op(')');
    end_check();
    val r = call_user(si, args, na);
    vfree(&r);
    pc++;
}
static int colour_arg(double v) {
    if (v < 0 || v > 255)
        fail(TR("Farbe 0 bis 255", "Colour 0 to 255"), 0);
    return (int)v;
}
static void box(int x1, int y1, int x2, int y2, int fill, int ch) {
    if (x1 > x2) {
        int t = x1;
        x1 = x2, x2 = t;
    }
    if (y1 > y2) {
        int t = y1;
        y1 = y2, y2 = t;
    }
    for (int y = y1; y <= y2; y++)
        for (int x = x1; x <= x2; x++) {
            int c = ch;
            if (!fill) {
                int top = y == y1, bot = y == y2, l = x == x1, r = x == x2;
                if (!(top || bot || l || r))
                    continue;
                c = (top && l) ? 0xDA : (top && r) ? 0xBF : (bot && l) ? 0xC0 : (bot && r) ? 0xD9 : (top || bot) ? 0xC4 : 0xB3;
            }
            cell(x - 1, y - 1, c);
        }
}
static void exec(void) {
    stmt *s = &st[pc];
    run_line = s->line;
    tp = s->a;
    tb = s->b;
    switch (s->kind) {
        case S_LABEL:
            pc++;
            return;
        case S_IF: {
            tp++;
            int c = truth(expr());
            if (!accept_kw(K_THEN) && s->inl)
                fail(TR("DANN fehlt", "THEN missing"), 0);
            if (!s->inl)
                end_check();
            if (c) {
                pc++;
                return;
            }
            if (s->inl) {
                pc = s->jump >= 0 ? s->jump + 1 : s->end;
                return;
            }
            for (int q = s->jump;; q = st[q].jump) { /* the next branches */
                if (st[q].kind == S_ELSEIF) {
                    tp = st[q].a + 1;
                    tb = st[q].b;
                    run_line = st[q].line;
                    if (kw_at(tp - 1, K_ELSE))
                        tp++; /* ELSE IF */
                    int c2 = truth(expr());
                    accept_kw(K_THEN);
                    end_check();
                    if (c2) {
                        pc = q + 1;
                        return;
                    }
                    continue;
                }
                pc = q + 1; /* ELSE: its branch; END IF: after it */
                return;
            }
        }
        case S_ELSEIF:
        case S_ELSE: /* the branch before ends here */
            pc = s->inl ? s->end : s->end + 1;
            return;
        case S_ENDIF:
            pc++;
            return;
        case S_FOR: {
            tp++;
            if (T()->t != T_ID || is_strname(T()->v))
                fail(TR("Zahlenvariable erwartet", "Number variable expected"), tok_text());
            int n = T()->v;
            tp++;
            expect_op('=');
            double a = nexpr();
            if (!accept_kw(K_TO))
                fail(TR("BIS fehlt", "TO missing"), 0);
            double b = nexpr(), stp = 1;
            if (accept_kw(K_STEP))
                stp = nexpr();
            end_check();
            var *x = vref(n);
            vinit(x, n);
            x->v.n = a;
            while (nlp && lps[nlp - 1].st == pc) /* the same loop again (GOTO back) */
                nlp--;
            if ((stp >= 0 && a > b) || (stp < 0 && a < b)) {
                pc = s->end + 1;
                return;
            }
            if (nlp >= 256)
                fail(TR("Zu viele Schleifen", "Too many loops"), 0);
            lps[nlp++] = (loopf){pc, nfr, n, b, stp};
            pc++;
            return;
        }
        case S_NEXT: {
            tp++;
            int n = T()->t == T_ID ? T()->v : -1;
            if (n >= 0)
                tp++;
            end_check();
            while (nlp && lps[nlp - 1].depth == nfr && n >= 0 && lps[nlp - 1].name != n)
                nlp--;
            if (!nlp || lps[nlp - 1].depth != nfr || lps[nlp - 1].st != s->jump)
                fail(TR("WEITER ohne laufendes F\x9A""R", "NEXT without a running FOR"), 0);
            loopf *l = &lps[nlp - 1];
            var *x = vref(l->name);
            x->v.n += l->step;
            if ((l->step >= 0 && x->v.n <= l->lim) || (l->step < 0 && x->v.n >= l->lim))
                pc = l->st + 1;
            else {
                nlp--;
                pc++;
            }
            return;
        }
        case S_DO: {
            tp++;
            int go = 1;
            if (accept_kw(K_WHILE))
                go = truth(expr());
            else if (accept_kw(K_UNTIL) || accept_kw(K_TO))
                go = !truth(expr());
            end_check();
            pc = go ? pc + 1 : s->end + 1;
            return;
        }
        case S_LOOP: {
            tp++;
            int again = 1;
            if (accept_kw(K_WHILE))
                again = truth(expr());
            else if (accept_kw(K_UNTIL) || accept_kw(K_TO))
                again = !truth(expr());
            end_check();
            pc = again ? s->jump : pc + 1;
            return;
        }
        case S_WHILE: {
            tp++;
            int go = truth(expr());
            end_check();
            pc = go ? pc + 1 : s->end + 1;
            return;
        }
        case S_WEND:
            pc = s->jump;
            return;
        case S_SUB:
        case S_FUNC: /* the definition is not run where it stands */
            pc = s->end + 1;
            return;
        case S_ENDSUB:
        case S_ENDFUNC:
            if (!nfr)
                fail(TR("ENDE PROZEDUR ohne Aufruf", "END SUB without a call"), 0);
            do_return();
            return;
        case S_EXIT: {
            int o = s->jump, k = st[o].kind;
            if (k == S_SUB || k == S_FUNC) {
                if (!nfr)
                    fail(TR("VERLASSE PROZEDUR ohne Aufruf", "EXIT SUB without a call"), 0);
                do_return();
                return;
            }
            while (nlp && lps[nlp - 1].depth == nfr && lps[nlp - 1].st >= o)
                nlp--;
            pc = st[o].end + 1;
            return;
        }
    }
    tok *t = T();
    if (t->t == T_ID) {
        int n = t->v;
        int si = find_sub(n);
        int eq = tp + 1 < tb && tk[tp + 1].t == T_OP && tk[tp + 1].k == '=';
        if (si >= 0 && !eq) { /* Name args: a SUB (or a FUNCTION
                                                               whose value is not needed) */
            tp++;
            call_stmt(si);
            return;
        }
        if (nfr && n == subs[frs[nfr - 1].sub].name) { /* Name = value inside FUNCTION Name */
            tp++;
            expect_op('=');
            val v = expr();
            end_check();
            store(&frs[nfr - 1].result, is_strname(n), v, n);
            pc++;
            return;
        }
        int nn;
        val *d = lvalue(&nn);
        if (!accept_op('='))
            fail(TR("Unbekannter Befehl", "Unknown command"), names[n]);
        val v = expr();
        end_check();
        store(d, is_strname(nn), v, nn);
        pc++;
        return;
    }
    if (t->t != T_KW)
        fail(TR("Befehl erwartet", "Command expected"), tok_text());
    int k = t->k;
    tp++;
    switch (k) {
        case K_LET: {
            int nn;
            val *d = lvalue(&nn);
            expect_op('=');
            val v = expr();
            end_check();
            store(d, is_strname(nn), v, nn);
            break;
        }
        case K_PRINT:
            do_print();
            break;
        case K_INPUT:
            do_input();
            break;
        case K_END:
        case K_STOP:
            if (!at_end())
                fail(TR("Unerwartet", "Unexpected"), tok_text());
            stopped = 1;
            return;
        case K_RETURN: {
            if (!nfr)
                fail(TR("ZUR\x9A""CK ausserhalb einer PROZEDUR/FUNKTION", "RETURN outside a SUB/FUNCTION"), 0);
            frame *f = &frs[nfr - 1];
            if (!at_end()) {
                if (!subs[f->sub].func)
                    fail(TR("Eine PROZEDUR gibt keinen Wert zur\x81""ck", "A SUB returns no value"), 0);
                val v = expr();
                end_check();
                store(&f->result, is_strname(subs[f->sub].name), v, subs[f->sub].name);
            }
            do_return();
            return;
        }
        case K_CALL: {
            if (T()->t != T_ID || find_sub(T()->v) < 0)
                fail(TR("Unbekannte PROZEDUR", "Unknown SUB"), tok_text());
            int si = find_sub(T()->v);
            tp++;
            call_stmt(si);
            return;
        }
        case K_LOCAL:
            if (!nfr)
                fail(TR("LOKAL nur in PROZEDUR oder FUNKTION", "LOCAL only in a SUB or FUNCTION"), 0);
            do {
                if (T()->t != T_ID)
                    fail(TR("Name erwartet", "Name expected"), tok_text());
                var *x = local_new(T()->v);
                int n = T()->v;
                tp++;
                if (accept_op('(')) {
                    int d1 = (int)nexpr(), d2 = 0;
                    if (accept_op(','))
                        d2 = (int)nexpr();
                    expect_op(')');
                    arr_make(x, n, d1, d2);
                }
            } while (accept_op(','));
            end_check();
            break;
        case K_DIM:
            do {
                if (T()->t != T_ID)
                    fail(TR("Name erwartet", "Name expected"), tok_text());
                int n = T()->v;
                tp++;
                expect_op('(');
                int d1 = (int)nexpr(), d2 = 0;
                if (accept_op(','))
                    d2 = (int)nexpr();
                expect_op(')');
                arr_make(vref(n), n, d1, d2);
            } while (accept_op(','));
            end_check();
            break;
        case K_GOTO: {
            int q = label_of();
            tp++;
            end_check();
            pc = q;
            return;
        }
        case K_CLS:
            end_check();
            clear_screen();
            break;
        case K_COLOR: {
            int f = colour_arg(nexpr());
            int b = bgc;
            if (accept_op(','))
                b = colour_arg(nexpr());
            end_check();
            fgc = f, bgc = b;
            break;
        }
        case K_LOCATE: {
            int x = (int)nexpr();
            expect_op(',');
            int y = (int)nexpr();
            end_check();
            check_size();
            cx = x < 1 ? 0 : x > W ? W - 1 : x - 1;
            cy = y < 1 ? 0 : y > H ? H - 1 : y - 1;
            break;
        }
        case K_PLOT: { /* SETZE x, y, "Zeichen" [, Farbe [, Hintergrund]] */
            int x = (int)nexpr();
            expect_op(',');
            int y = (int)nexpr();
            expect_op(',');
            val c = expr();
            int ch = c.t ? (unsigned char)c.s[0] : (int)c.n;
            vfree(&c);
            int sf = fgc, sb = bgc;
            if (accept_op(',')) {
                fgc = colour_arg(nexpr());
                if (accept_op(','))
                    bgc = colour_arg(nexpr());
            }
            end_check();
            check_size();
            cell(x - 1, y - 1, ch ? ch : ' ');
            fgc = sf, bgc = sb;
            maybe_show();
            break;
        }
        case K_BOX:
        case K_FILL: {
            int v[4];
            for (int i = 0; i < 4; i++) {
                if (i)
                    expect_op(',');
                v[i] = (int)nexpr();
            }
            int ch = ' ';
            if (k == K_FILL && accept_op(',')) {
                val c = expr();
                ch = c.t ? (c.s[0] ? (unsigned char)c.s[0] : ' ') : (int)c.n;
                vfree(&c);
            }
            end_check();
            check_size();
            box(v[0], v[1], v[2], v[3], k == K_FILL, ch);
            maybe_show();
            break;
        }
        case K_SCREEN: {
            int c = (int)nexpr();
            expect_op(',');
            int r = (int)nexpr();
            end_check();
            if (c < 20 || r < 5 || c > SW || r > SH)
                fail(TR("Fenster: 20 bis 240 Spalten, 5 bis 90 Zeilen", "Screen: 20 to 240 columns, 5 to 90 rows"), 0);
            vx_sys(23, 12, c, r);
            check_size();
            break;
        }
        case K_TITLE: {
            char *t2 = sexpr();
            end_check();
            vx_title(t2);
            bfree(t2);
            break;
        }
        case K_SOUND:
        case K_BEEP: {
            int hz = 880, ms = 120, vol = 40;
            if (k == K_SOUND) {
                hz = (int)nexpr();
                expect_op(',');
                ms = (int)nexpr();
                if (accept_op(','))
                    vol = (int)nexpr();
            }
            end_check();
            if (hz < 0 || ms < 0 || ms > 60000)
                fail(TR("TON: Frequenz und L\x84""nge pr\x81""fen", "SOUND: check frequency and length"), 0);
            /* one tone after the other, the program goes on meanwhile */
            long now = vx_ms(), at = sound_end > now ? sound_end : now;
            long delay = at - now;
            if (delay > 65000)
                delay = 65000;
            if (hz >= 20 && vol > 0)
                vx_tone(hz, ms, vol > 100 ? 100 : vol, VX_SQUARE, (int)delay);
            sound_end = at + ms;
            break;
        }
        case K_WAIT: {
            double ms = nexpr();
            end_check();
            if (ms < 0)
                ms = 0;
            wait_ms((long)ms);
            break;
        }
        case K_SAVE:
        case K_APPEND: {
            char *f = sexpr();
            expect_op(',');
            char *t2 = sexpr();
            end_check();
            long r;
            vx_stat_t s2;
            if (k == K_APPEND && vx_stat(f, &s2) >= 0)
                r = vx_append(f, t2, slen(t2));
            else
                r = vx_write(f, t2, slen(t2));
            if (r < 0)
                fail(TR("Datei nicht schreibbar", "File cannot be written"), f);
            bfree(f);
            bfree(t2);
            break;
        }
        case K_RANDOMIZE: /* the numbers are always new; a seed is accepted and not needed */
            while (!at_end())
                tp++;
            break;
        case K_CURSOR:
            if (accept_kw(K_ON))
                cursor_on = 1;
            else if (accept_kw(K_OFF)) {
                cursor_on = 0;
                vx_sys(23, 10, -1, 0);
            } else
                fail(TR("CURSOR AN oder AUS", "CURSOR ON or OFF"), 0);
            end_check();
            break;
        default:
            tp--;
            fail(TR("Hier nicht erwartet", "Not expected here"), tok_text());
    }
    pc++;
}
static void run(int level) {
    static unsigned cnt;
    while (!stopped && nfr >= level) {
        if (pc >= nst) {
            if (nfr)
                fail(TR("ENDE PROZEDUR fehlt", "END SUB missing"), 0);
            stopped = 1;
            return;
        }
        exec();
        if (!(++cnt & 2047))
            maybe_show(); /* a long calculation still lets the window breathe */
    }
}

/* ---------- loading and running a program ---------- */
static char prog_name[120];
static int load_program(const char *path) {
    vx_stat_t s;
    if (vx_stat(path, &s) < 0 || s.dir)
        fail(TR("Datei nicht gefunden", "File not found"), path);
    if (s.size > (2 << 20))
        fail(TR("Das Programm ist zu gross (max. 2 MB)", "The program is too big (2 MB max)"), 0);
    char *b = bmalloc((size_t)s.size + 2);
    if (!b)
        fail(TR("Zu wenig Speicher", "Out of memory"), 0);
    long n = vx_read(path, b, (size_t)s.size);
    if (n < 0)
        fail(TR("Datei nicht lesbar", "File cannot be read"), path);
    n = from_utf8(b, n);
    b[n] = 0;
    long ls = 0;
    int line = 1;
    for (long i = 0; i <= n; i++) {
        if (i == n || b[i] == '\n') {
            run_line = line;
            int a = ntk;
            tokenize_line(b + ls, (int)(i - ls));
            int e = ntk - 1; /* the T_EOL */
            if (e > a)
                split_line(line, a, e);
            ls = i + 1;
            line++;
        }
    }
    bfree(b);
    prepare();
    return 0;
}
static void wait_any_key(void) {
    kqh = kqt = 0;
    show();
    for (;;) {
        vx_wait(-1);
        if (key_get())
            return;
    }
}
static void finish(int err) {
    if (err) {
        if (cx)
            newline();
        fgc = vx_rgb(255, 110, 130);
        bgc = 0;
        char b[220], ln[16];
        num_text(err_line, ln);
        int k = 0;
        const char *pre = TR("Fehler in Zeile ", "Error in line ");
        for (const char *p = pre; *p; p++)
            b[k++] = *p;
        for (const char *p = ln; *p; p++)
            b[k++] = *p;
        b[k++] = ':';
        b[k++] = ' ';
        for (const char *p = err_msg; *p && k < 210; p++)
            b[k++] = *p;
        b[k] = 0;
        out_text(b);
        newline();
        /* for Write: ERR line, a tab, the message */
        char r[220];
        k = 0;
        for (const char *p = "ERR "; *p; p++)
            r[k++] = *p;
        for (const char *p = ln; *p; p++)
            r[k++] = *p;
        r[k++] = '\t';
        for (const char *p = err_msg; *p && k < 216; p++)
            r[k++] = *p;
        r[k++] = '\n';
        r[k] = 0;
        result(r);
        vx_sys(23, 9, (long)TR(" Fehler - eine Taste schliesst ", " Error - a key closes "), 0);
    } else {
        result("END\n");
        vx_sys(23, 9, (long)TR(" Ende - eine Taste schliesst ", " End - a key closes "), 0);
    }
    vx_sys(23, 10, -1, 0);
    wait_any_key();
    vx_exit();
}
static void run_program(const char *path) {
    const char *b = path;
    for (const char *p = path; *p; p++)
        if (*p == '/')
            b = p + 1;
    int k = 0;
    for (; b[k] && k < 100; k++)
        prog_name[k] = b[k];
    prog_name[k] = 0;
    char t[130];
    k = 0;
    for (const char *p = "BASIC - "; *p; p++)
        t[k++] = *p;
    for (const char *p = prog_name; *p && k < 128; p++)
        t[k++] = *p;
    t[k] = 0;
    vx_title(t);
    check_size();
    clear_screen();
    if (__builtin_setjmp(jb)) {
        finish(1);
        return;
    }
    load_program(path);
    result("RUN\n");
    pc = 0;
    run(0);
    finish(0);
}

/* ---------- the start page: help, examples, a new program ---------- */
#include "basic_examples.h"
static void page_top(const char *title) {
    fgc = 15, bgc = 0;
    clear_screen();
    fgc = 14;
    out_text(title);
    newline();
    fgc = 9;
    for (int i = 0; i < W; i++)
        out_char(0xC4);
    fgc = 15;
}
static void help_page(void) {
    const char *h = EN ? help_en : help_de;
    const char *ln[400];
    int n = 0;
    for (const char *p = h; *p && n < 400;) {
        ln[n++] = p;
        while (*p && *p != '\n')
            p++;
        if (*p)
            p++;
    }
    int top = 0, w0 = W, h0 = H;
    if (W < 80) /* the help is written for 80 columns */
        vx_sys(23, 12, 80, H < 24 ? 24 : H);
    for (;;) {
        check_size();
        fgc = 15, bgc = 0;
        clear_screen();
        int rows = H - 1;
        for (int i = 0; i < rows && top + i < n; i++) {
            const char *p = ln[top + i];
            int head = p[0] >= 'A' && p[0] <= 'Z' && p[1] >= 'A' && p[1] <= 'Z';
            fgc = head ? 14 : 15;
            cx = 0, cy = i;
            while (*p && *p != '\n' && cx < W)
                cell(cx++, cy, (unsigned char)*p++);
        }
        fgc = 9;
        cx = 0, cy = H - 1;
        const char *f = TR(" Pfeile, Bild auf/ab: bl\x84""ttern   R\x81""cktaste: zur\x81""ck", " Arrows, Page Up/Down: scroll   Backspace: back");
        while (*f && cx < W)
            cell(cx++, cy, (unsigned char)*f++);
        show();
        int k;
        while (!(k = key_get()))
            vx_wait(-1);
        if (k == VK_DOWN)
            top++;
        else if (k == VK_UP)
            top--;
        else if (k == VK_PGDN || k == ' ')
            top += rows - 1;
        else if (k == VK_PGUP)
            top -= rows - 1;
        else if (k == VK_HOME)
            top = 0;
        else if (k == VK_END)
            top = n - rows;
        else if (k == VK_BS || k == 'q' || k == 'Q' || k == VK_ENTER) {
            if (W != w0 || H != h0)
                vx_sys(23, 12, w0, h0);
            check_size();
            return;
        }
        if (top > n - rows)
            top = n - rows;
        if (top < 0)
            top = 0;
    }
}
static const char *home_dir = "/home/BASIC";
static void join(char *o, const char *a, const char *b) {
    int k = 0;
    for (; *a; a++)
        o[k++] = *a;
    o[k++] = '/';
    for (; *b && k < 250; b++)
        o[k++] = *b;
    o[k] = 0;
}
/* the example as a file in /home/BASIC (if it is not there yet), then Write or BASIC opens it */
static void example_open(int i, int run_it) {
    char p[260];
    vx_mkdir(home_dir);
    join(p, home_dir, bas_examples[i].file);
    vx_stat_t s;
    if (vx_stat(p, &s) < 0)
        vx_write(p, bas_examples[i].text, slen(bas_examples[i].text));
    vx_open(run_it ? "basic" : "write", p);
}
static void examples_page(void) {
    int idx[NEX], n = 0, sel = 0;
    for (int i = 0; i < NEX; i++)
        if (!scmp(bas_examples[i].lang, EN ? "en" : "de"))
            idx[n++] = i;
    for (;;) {
        check_size();
        page_top(TR("Beispiele", "Examples"));
        for (int i = 0; i < n; i++) {
            const char *d = EN ? bas_examples[idx[i]].en : bas_examples[idx[i]].de;
            fgc = i == sel ? 0 : 15;
            bgc = i == sel ? 14 : 0;
            cx = 2, cy = 2 + i;
            out_text(" ");
            out_text(bas_examples[idx[i]].file);
            while (cx < 20)
                out_char(' ');
            out_text(d);
            out_text(" ");
            fgc = 15, bgc = 0;
        }
        cx = 0, cy = 3 + n;
        fgc = 7;
        out_text(TR("  Enter: in Schreiben \x94""ffnen   S: gleich starten   R\x81""cktaste: zur\x81""ck",
                    "  Enter: open in Write   S: start right away   Backspace: back"));
        newline();
        out_text(TR("  Die Dateien liegen dann in /home/BASIC.", "  The files are then in /home/BASIC."));
        show();
        int k;
        while (!(k = key_get()))
            vx_wait(-1);
        if (k == VK_DOWN && sel < n - 1)
            sel++;
        else if (k == VK_UP && sel)
            sel--;
        else if (k == VK_ENTER)
            example_open(idx[sel], 0);
        else if (k == 's' || k == 'S')
            example_open(idx[sel], 1);
        else if (k == VK_BS || k == 'q' || k == 'Q')
            return;
    }
}
static void new_program(void) {
    char nm[64] = "";
    if (!vx_input(TR("Neues Programm", "New program"), TR("Name des Programms:", "Name of the program:"), nm, 40) || !nm[0])
        return;
    char f[80];
    int k = 0;
    for (const char *p = nm; *p && k < 60; p++)
        f[k++] = *p == '/' ? '-' : *p;
    f[k] = 0;
    if (!(k > 4 && f[k - 4] == '.' && (f[k - 3] | 32) == 'b' && (f[k - 2] | 32) == 'a' && (f[k - 1] | 32) == 's'))
        mcpy(f + k, ".bas", 5);
    char p[260];
    vx_mkdir(home_dir);
    join(p, home_dir, f);
    vx_stat_t s;
    if (vx_stat(p, &s) < 0) {
        const char *de = "' %\n' F8 startet das Programm, Esc schlie\xE1t sein Fenster.\n"
                         "' Die Hilfe zu allen Befehlen: Programm BASIC, Punkt Hilfe.\n"
                         "TITEL \"%\"\nLEERE\nDRUCKE \"Hallo!\"\n";
        const char *en = "' %\n' F8 starts the program, Esc closes its window.\n"
                         "' Help on all commands: the program BASIC, item Help.\n"
                         "TITLE \"%\"\nCLS\nPRINT \"Hello!\"\n";
        char t[600];
        int o = 0;
        for (const char *q = EN ? en : de; *q && o < 560; q++)
            if (*q == '%')
                for (const char *r = nm; *r && o < 560; r++)
                    t[o++] = *r == '"' ? '\'' : *r;
            else
                t[o++] = *q;
        vx_write(p, t, (size_t)o);
    }
    vx_open("write", p);
}
static void start_page(void) {
    vx_title("BASIC");
    int sel = 0;
    for (;;) {
        check_size();
        page_top(TR("Violyx-BASIC", "Violyx BASIC"));
        const char *it[3] = {TR("Hilfe: alle Befehle", "Help: all commands"), TR("Beispiele", "Examples"),
                             TR("Neues Programm", "New program")};
        for (int i = 0; i < 3; i++) {
            cx = 2, cy = 2 + i;
            fgc = i == sel ? 0 : 15;
            bgc = i == sel ? 14 : 0;
            char d[4] = {' ', (char)('1' + i), ' ', 0};
            out_text(d);
            out_text(it[i]);
            out_text(" ");
            fgc = 15, bgc = 0;
        }
        cx = 0, cy = 6;
        fgc = 7;
        out_text(TR("  Programme schreibst du in Schreiben, F8 startet sie dort.",
                    "  You write programs in Write, F8 starts them there."));
        newline();
        out_text(TR("  Befehle auf Deutsch und Englisch, auch gemischt.",
                    "  Commands in English and German, also mixed."));
        show();
        int k;
        while (!(k = key_get()))
            vx_wait(-1);
        if (k == VK_DOWN && sel < 2)
            sel++;
        else if (k == VK_UP && sel)
            sel--;
        else if (k >= '1' && k <= '3')
            sel = k - '1', k = VK_ENTER;
        if (k == VK_ENTER) {
            if (sel == 0)
                help_page();
            else if (sel == 1)
                examples_page();
            else
                new_program();
        }
    }
}

/* an installed BASIC program is this interpreter, marked by the kernel when it installs it */
static volatile const char mark[] = "VXBASIC:BUILTIN";
int main(void) {
    EN = vx_english();
    tk = vx_alloc(MAXTOK * sizeof *tk);
    st = vx_alloc(MAXST * sizeof *st);
    names = vx_alloc(MAXNAME * sizeof *names);
    gv = vx_alloc(MAXNAME * sizeof *gv);
    frs = vx_alloc(MAXFR * sizeof *frs);
    if (!tk || !st || !names || !gv || !frs)
        return 1;
    char a[600];
    long q[2] = {(long)a, (long)sizeof a};
    if (vx_sys(30, 1, (long)q, 0) < 0)
        a[0] = 0;
    /* "path" -E result: the arguments as Write and the Console give them */
    char path[300] = "";
    const char *p = a;
    while (*p == ' ')
        p++;
    for (int w = 0; *p && w < 3; w++) {
        char word[300];
        int k = 0, quoted = *p == '"';
        if (quoted)
            p++;
        while (*p && (quoted ? *p != '"' : *p != ' ') && k < 299)
            word[k++] = *p++;
        if (quoted && *p == '"')
            p++;
        word[k] = 0;
        while (*p == ' ')
            p++;
        if (!scmp(word, "-E")) {
            k = 0;
            quoted = *p == '"';
            if (quoted)
                p++;
            while (*p && (quoted ? *p != '"' : *p != ' ') && k < 299)
                result_path[k++] = *p++;
            result_path[k] = 0;
            if (quoted && *p == '"')
                p++;
            while (*p == ' ')
                p++;
        } else if (!path[0])
            mcpy(path, word, (size_t)k + 1);
    }
    if (mark[8] != 'I') /* BASIC itself in the Info window, also while it runs a program;
                           an installed program keeps its own name there */
        vx_sys(23, 19, (long)"BASIC", 0);
    vx_menu("*Info"); /* the Info window of the system: name, version, licence */
    if (!path[0] && mark[8] == 'I') /* installed: its program lies next to it */
        mcpy(path, "main.bas", 9);
    if (!path[0]) {
        start_page();
        return 0;
    }
    run_program(path);
    return 0;
}
