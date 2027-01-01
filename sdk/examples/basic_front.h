/* basic_front.h: the language of Violyx-BASIC, read once. It turns the text of a program into
 * procedures of simple steps with typed expressions; the interpreter (basic.c) carries the steps
 * out, the C compiler (system/cc/basic.c) turns them into machine code. Both use this file, so
 * both understand exactly the same language.
 * SPDX-License-Identifier: BSD-3-Clause  (c) 2026-2027 Merecete
 *
 * The way through:
 *   tokens    each line into numbers, texts, names, keywords and operators (English and German
 *             keywords alike; names in upper case, umlauts as AE OE UE, ß as SS)
 *   split     a line into statements at ':' (and a one-line IF ... THEN ... ELSE)
 *   blocks    IF, FOR, DO, WHILE, SUB and FUNCTION find their ends
 *   steps     every statement becomes steps: jumps, assignments, commands, calls; expressions
 *             become trees whose type (number or text) is known before the program runs
 *
 * Before including: BF_ALLOC(n) (zeroed memory, never NULL), BF_FREE(p), and
 *   void bf_fail(int line, const char *de, const char *en, const char *x)  (does not return)
 * New commands are no reserved words: LINIE, KREIS, SPIELE ... count as commands only at the
 * start of a statement, so older programs keep their variables of the same name. The same goes
 * for functions without values (BREITE, SPIELT ...): a name the program assigns stays a variable. */
#ifndef BASIC_FRONT_H
#define BASIC_FRONT_H

#ifndef BAS_NONE
#define BAS_NONE (-1.5e308)
#endif

/* ---------------------------------------------------------------- the built-in functions
   name, German name ("" none), runtime function, result (n number, s text), parameters (n a
   number, s a text, c a character: a number is its code), how many must be given, the values
   of the others (texts: none) */
#define BAS_FUNCS(X) \
    X("ABS", "ABS", bas_f_abs, 'n', "n", 1, 0, 0) \
    X("INT", "GANZ", bas_f_int, 'n', "n", 1, 0, 0) \
    X("SQR", "WURZEL", bas_f_sqr, 'n', "n", 1, 0, 0) \
    X("SIN", "SIN", bas_f_sin, 'n', "n", 1, 0, 0) \
    X("COS", "COS", bas_f_cos, 'n', "n", 1, 0, 0) \
    X("TAN", "TAN", bas_f_tan, 'n', "n", 1, 0, 0) \
    X("ATN", "ATN", bas_f_atn, 'n', "n", 1, 0, 0) \
    X("LOG", "LOG", bas_f_log, 'n', "n", 1, 0, 0) \
    X("EXP", "EXP", bas_f_exp, 'n', "n", 1, 0, 0) \
    X("SGN", "VORZEICHEN", bas_f_sgn, 'n', "n", 1, 0, 0) \
    X("RND", "RND", bas_f_rnd, 'n', "n", 0, 0, 0) \
    X("RANDOM", "ZUFALL", bas_f_random, 'n', "nn", 1, BAS_NONE, 0) \
    X("ROUND", "RUNDE", bas_f_round, 'n', "nn", 1, 0, 0) \
    X("MIN", "MIN", bas_f_min, 'n', "nn", 2, 0, 0) \
    X("MAX", "MAX", bas_f_max, 'n', "nn", 2, 0, 0) \
    X("LEN", "LAENGE", bas_f_len, 'n', "s", 1, 0, 0) \
    X("LEFT$", "LINKS$", bas_f_left, 's', "sn", 2, 0, 0) \
    X("RIGHT$", "RECHTS$", bas_f_right, 's', "sn", 2, 0, 0) \
    X("MID$", "TEIL$", bas_f_mid, 's', "snn", 2, -1, 0) \
    X("UCASE$", "GROSS$", bas_f_ucase, 's', "s", 1, 0, 0) \
    X("LCASE$", "KLEIN$", bas_f_lcase, 's', "s", 1, 0, 0) \
    X("STR$", "TEXT$", bas_f_str, 's', "n", 1, 0, 0) \
    X("VAL", "WERT", bas_f_val, 'n', "s", 1, 0, 0) \
    X("CHR$", "ZEICHEN$", bas_f_chr, 's', "n", 1, 0, 0) \
    X("ASC", "CODE", bas_f_asc, 'n', "s", 1, 0, 0) \
    X("INSTR", "FINDE", bas_f_instr, 'n', "ssn", 2, 1, 0) \
    X("TRIM$", "KUERZE$", bas_f_trim, 's', "s", 1, 0, 0) \
    X("SPACE$", "LEER$", bas_f_space, 's', "n", 1, 0, 0) \
    X("STRING$", "REIHE$", bas_f_string, 's', "nc", 2, 0, 0) \
    X("INKEY$", "", bas_f_inkey, 's', "", 0, 0, 0) \
    X("", "TASTE$", bas_f_taste, 's', "", 0, 0, 0) \
    X("WAITKEY$", "", bas_f_waitkey, 's', "", 0, 0, 0) \
    X("", "WARTETASTE$", bas_f_wartetaste, 's', "", 0, 0, 0) \
    X("KEYDOWN", "GEDRUECKT", bas_f_keydown, 'n', "s", 1, 0, 0) \
    X("TIMER", "ZEIT", bas_f_timer, 'n', "", 0, 0, 0) \
    X("TIME$", "UHRZEIT$", bas_f_time, 's', "", 0, 0, 0) \
    X("DATE$", "", bas_f_date, 's', "", 0, 0, 0) \
    X("", "DATUM$", bas_f_datum, 's', "", 0, 0, 0) \
    X("COLS", "SPALTEN", bas_f_cols, 'n', "", 0, 0, 0) \
    X("ROWS", "ZEILEN", bas_f_rows, 'n', "", 0, 0, 0) \
    X("LOAD$", "LADE$", bas_f_load, 's', "s", 1, 0, 0) \
    X("EXISTS", "EXISTIERT", bas_f_exists, 'n', "s", 1, 0, 0) \
    X("RGB", "RGB", bas_f_rgb, 'n', "nnn", 3, 0, 0) \
    X("PI", "PI", bas_f_pi, 'n', "", 0, 0, 0) \
    X("POSX", "POSX", bas_f_posx, 'n', "", 0, 0, 0) \
    X("POSY", "POSY", bas_f_posy, 'n', "", 0, 0, 0) \
    X("LINES", "ZEILENZAHL", bas_f_lines, 'n', "s", 1, 0, 0) \
    X("LINE$", "ZEILE$", bas_f_line, 's', "sn", 2, 0, 0) \
    X("POINT", "PUNKTFARBE", bas_f_point, 'n', "nn", 2, 0, 0) \
    X("WIDTH", "BREITE", bas_f_width, 'n', "", 0, 0, 0) \
    X("HEIGHT", "HOEHE", bas_f_height, 'n', "", 0, 0, 0) \
    X("IMAGEWIDTH", "BILDBREITE", bas_f_imagewidth, 'n', "n", 1, 0, 0) \
    X("IMAGEHEIGHT", "BILDHOEHE", bas_f_imageheight, 'n', "n", 1, 0, 0) \
    X("HIT", "TRIFFT", bas_f_hit, 'n', "nn", 2, 0, 0) \
    X("PLAYING", "SPIELT", bas_f_playing, 'n', "", 0, 0, 0) \
    X("GET$", "HOLE$", bas_f_get, 's', "s", 1, 0, 0) \
    X("POST$", "SENDE$", bas_f_post, 's', "ss", 2, 0, 0) \
    X("NETSTATUS", "NETZSTATUS", bas_f_netstatus, 'n', "", 0, 0, 0) \
    X("NETERROR$", "NETZFEHLER$", bas_f_neterror, 's', "", 0, 0, 0) \
    X("JSON$", "JSON$", bas_f_json, 's', "ss", 2, 0, 0) \
    X("LANGUAGE$", "SPRACHE$", bas_f_language, 's', "", 0, 0, 0)

/* the keywords: English and German */
enum {
    K_PRINT = 1, K_INPUT, K_LET, K_IF, K_THEN, K_ELSE, K_ELSEIF, K_END, K_FOR, K_TO, K_STEP, K_NEXT,
    K_DO, K_LOOP, K_WHILE, K_UNTIL, K_WEND, K_EXIT, K_SUB, K_FUNCTION, K_RETURN, K_CALL, K_LOCAL,
    K_DIM, K_GOTO, K_CLS, K_COLOR, K_LOCATE, K_PLOT, K_BOX, K_FILL, K_SCREEN, K_TITLE, K_SOUND,
    K_BEEP, K_WAIT, K_SAVE, K_APPEND, K_RANDOMIZE, K_AND, K_OR, K_NOT, K_MOD, K_XOR, K_STOP,
    K_CURSOR, K_ON, K_OFF, K_REM, K_ICON
};

/* ---------------------------------------------------------------- the commands
   keyword (0: a name that counts as a command only at the start of a statement), name, German
   name, runtime function, parameters as above and o: AN/AUS (ON/OFF) that may be left out, O:
   one that must be there; how many must be given, the values of the others */
#define BAS_CMDS(X) \
    X(K_CLS, "CLS", "LEERE", bas_cls, "", 0, 0, 0, 0) \
    X(K_COLOR, "COLOR", "FARBE", bas_color, "nn", 1, -1, 0, 0) \
    X(K_LOCATE, "LOCATE", "POSITION", bas_locate, "nn", 2, 0, 0, 0) \
    X(K_PLOT, "PLOT", "SETZE", bas_plot, "nncnn", 3, -1, -1, 0) \
    X(K_BOX, "BOX", "RAHMEN", bas_box, "nnnn", 4, 0, 0, 0) \
    X(K_FILL, "FILL", "FUELLE", bas_fill, "nnnnc", 4, 0, 0, 0) \
    X(K_SCREEN, "SCREEN", "FENSTER", bas_screen, "nn", 2, 0, 0, 0) \
    X(K_TITLE, "TITLE", "TITEL", bas_title, "s", 1, 0, 0, 0) \
    X(K_ICON, "ICON", "SYMBOL", bas_icon, "s", 1, 0, 0, 0) \
    X(K_SOUND, "SOUND", "TON", bas_sound, "nnnn", 2, 40, 0, 0) \
    X(K_BEEP, "BEEP", "PIEP", bas_beep, "", 0, 0, 0, 0) \
    X(K_WAIT, "WAIT", "WARTE", bas_wait, "n", 1, 0, 0, 0) \
    X(K_SAVE, "SAVE", "SPEICHERE", bas_save, "ss", 2, 0, 0, 0) \
    X(K_APPEND, "APPEND", "ANHAENGE", bas_append, "ss", 2, 0, 0, 0) \
    X(K_CURSOR, "CURSOR", "CURSOR", bas_cursor, "O", 1, 0, 0, 0) \
    X(0, "GRAPHICS", "GRAFIK", bas_graphics, "o", 0, 1, 0, 0) \
    X(0, "PSET", "PUNKT", bas_pset, "nnn", 2, -1, 0, 0) \
    X(0, "LINE", "LINIE", bas_line, "nnnnn", 4, -1, 0, 0) \
    X(0, "RECT", "RECHTECK", bas_rect, "nnnnnn", 4, -1, 0, 0) \
    X(0, "CIRCLE", "KREIS", bas_circle, "nnnnn", 3, -1, 0, 0) \
    X(0, "ELLIPSE", "ELLIPSE", bas_ellipse, "nnnnnn", 4, -1, 0, 0) \
    X(0, "TRIANGLE", "DREIECK", bas_triangle, "nnnnnnnn", 6, -1, 0, 0) \
    X(0, "PAINT", "MALE", bas_paint, "nnn", 2, -1, 0, 0) \
    X(0, "LOADIMAGE", "LADEBILD", bas_loadimage, "ns", 2, 0, 0, 0) \
    X(0, "GETIMAGE", "NIMMBILD", bas_getimage, "nnnnn", 5, 0, 0, 0) \
    X(0, "DRAWIMAGE", "ZEICHNEBILD", bas_drawimage, "nnn", 3, 0, 0, 0) \
    X(0, "SPRITE", "FIGUR", bas_sprite, "nnnn", 3, -1, 0, 0) \
    X(0, "", "", bas_spriteoff, "n", 1, 0, 0, 0) \
    X(0, "SHOW", "ZEIGE", bas_show, "", 0, 0, 0, 0) \
    X(0, "PLAY", "SPIELE", bas_play, "ssss", 1, 0, 0, 0) \
    X(0, "PLAYFILE", "SPIELEDATEI", bas_playfile, "s", 1, 0, 0, 0) \
    X(0, "STOPSOUND", "STILLE", bas_stopsound, "", 0, 0, 0, 0) \
    X(0, "MENU", "MENUE", bas_menu, "s", 1, 0, 0, 0) \
    X(0, "VERSION", "VERSION", bas_icon, "s", 1, 0, 0, 0) \
    X(0, "AUTHOR", "AUTOR", bas_icon, "s", 1, 0, 0, 0)

typedef struct {
    const char *en, *de, *rt;
    char ret;
    const char *args;
    int min;
    double d[2];
} bf_fn;
typedef struct {
    int kw;
    const char *en, *de, *rt;
    const char *args;
    int min;
    double d[3];
} bf_cmd;
#define BF_FN_(en, de, rt, ret, args, min, d0, d1) {en, de, #rt, ret, args, min, {d0, d1}},
#define BF_CMD_(kw, en, de, rt, args, min, d0, d1, d2) {kw, en, de, #rt, args, min, {d0, d1, d2}},
static const bf_fn bf_fns[] = {BAS_FUNCS(BF_FN_){0, 0, 0, 0, 0, 0, {0, 0}}};
static const bf_cmd bf_cmds[] = {BAS_CMDS(BF_CMD_){0, 0, 0, 0, 0, 0, {0, 0, 0}}};
enum { BF_SPRITE = 26, BF_SPRITEOFF = 27 }; /* the places of bas_sprite and bas_spriteoff in bf_cmds */

static const struct {
    const char *w;
    int k;
} bf_kws[] = {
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
    {"FENSTER", K_SCREEN},    {"TITLE", K_TITLE},      {"TITEL", K_TITLE},      {"ICON", K_ICON},
    {"SYMBOL", K_ICON},       {"SOUND", K_SOUND},      {"TON", K_SOUND},        {"BEEP", K_BEEP},
    {"PIEP", K_BEEP},         {"WAIT", K_WAIT},        {"WARTE", K_WAIT},       {"SAVE", K_SAVE},
    {"SPEICHERE", K_SAVE},    {"APPEND", K_APPEND},    {"ANHAENGE", K_APPEND},  {"RANDOMIZE", K_RANDOMIZE},
    {"AND", K_AND},           {"UND", K_AND},          {"OR", K_OR},            {"ODER", K_OR},
    {"NOT", K_NOT},           {"NICHT", K_NOT},        {"MOD", K_MOD},          {"REST", K_MOD},
    {"XOR", K_XOR},           {"STOP", K_STOP},        {"HALT", K_STOP},        {"CURSOR", K_CURSOR},
    {"ON", K_ON},             {"AN", K_ON},            {"OFF", K_OFF},          {"AUS", K_OFF},
    {"REM", K_REM},           {"BEM", K_REM},          {0, 0}};

/* ---------------------------------------------------------------- what comes out
   An expression is a tree; ty says whether it gives a number (0) or a text (1). */
enum {
    N_NUM, N_STR, N_NULL, N_VAR, N_ELEM, N_NEG, N_NOT, N_AND, N_OR, N_XOR, N_ARITH, N_CAT, N_CMP,
    N_FN, N_CALL, N_TOSTR, N_TOCHR, N_SEP
};
/* variables: global or local scalars and arrays, by number */
enum { V_G, V_L, V_GA, V_LA };
#define VREF(s, i) ((s) << 28 | (i))
#define VSC(r)     ((r) >> 28)
#define VIX(r)     ((r)&0x0FFFFFFF)
typedef struct bnode bnode;
struct bnode {
    unsigned char k, ty;
    unsigned char call; /* a FUNCTION of the program is called inside (it may change variables) */
    int op;             /* operator; function; variables: the number of their name */
    int v;              /* variable, text, procedure */
    double n;
    bnode *a, *b;
    bnode **arg;
    int na;
};
/* the steps of a procedure */
enum {
    P_NOP, P_JMP, P_JF, P_JT, P_LET, P_FRES, P_PRINT, P_INPUT, P_CMD, P_DIM, P_FOR, P_NEXT,
    P_CALL, P_RET, P_END, P_READ, P_RESTORE
};
typedef struct {
    unsigned char k;
    int line;
    int t;          /* the target of a jump: the number of a step */
    int v;          /* variable, command, procedure, text, place in DATA */
    int x, y;       /* FOR/NEXT: the hidden limit and step; PRINT: new line at the end; INPUT: mode */
    bnode *a, *b, *c;
    bnode **arg;
    int na;
    char types[17]; /* INPUT: n or s for each variable */
    int tdelta;     /* while reading: the target is statement t, delta steps later */
} bop;
typedef struct {
    int name;               /* -1: the main program */
    int func, ty;           /* a FUNCTION, and the type it gives */
    int np;                 /* the parameters are the first local variables */
    int nloc;
    int *locname;           /* name numbers (-1: hidden) */
    unsigned char *locty;
    int nlarr;
    int *larrname;
    bop *ops;
    int nops, cops;
    int st, end;            /* its statements */
} bproc;
typedef struct {
    const char *s;
    double n;
    int isnum;
} bf_datum;
typedef struct {
    bproc *proc; /* proc[0] is the main program */
    int nproc;
    int nglob, ngarr;
    int *globname, *garrname;
    unsigned char *globty, *garrty;
    char **lits;
    int nlit;
    bf_datum *data;
    int ndata;
    char (*names)[40];
    int nnames;
    /* SCREEN, TITLE, ICON, VERSION and AUTHOR with fixed values at the start, for the package of a
       compiled program */
    int cols, rows;
    const char *title, *icon, *version, *author;
} bprog;

/* ---------------------------------------------------------------- small helpers */
static int bf_slen(const char *s) {
    int n = 0;
    while (s[n])
        n++;
    return n;
}
static int bf_scmp(const char *a, const char *b) {
    while (*a && *a == *b)
        a++, b++;
    return (unsigned char)*a - (unsigned char)*b;
}
static void bf_cpy(void *d, const void *s, int n) {
    char *a = d;
    const char *b = s;
    while (n-- > 0)
        *a++ = *b++;
}
static char *bf_dupn(const char *s, int n) {
    char *d = BF_ALLOC((size_t)n + 1);
    bf_cpy(d, s, n);
    d[n] = 0;
    return d;
}
#define BF_GROW(a, n, cap)                                                                          \
    do {                                                                                            \
        if ((n) >= (cap)) {                                                                         \
            int nc_ = (cap) ? (cap)*2 : 32;                                                         \
            void *na_ = BF_ALLOC(sizeof(*(a)) * (size_t)nc_);                                       \
            if (n)                                                                                  \
                bf_cpy(na_, (a), (int)(sizeof(*(a)) * (size_t)(n)));                                \
            BF_FREE(a);                                                                             \
            (a) = na_;                                                                              \
            (cap) = nc_;                                                                            \
        }                                                                                           \
    } while (0)

/* a source in UTF-8 (written on another computer) becomes CP437; one in CP437 stays as it is */
static const unsigned short bf_cp437[128] = {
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
static long bf_from_utf8(char *b, long n) {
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
                if (bf_cp437[k] == u)
                    x = (char)(128 + k);
        b[o++] = x;
    }
    return o;
}
static double bf_num(const char *s, const char **end) {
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
    if (*p == '.') {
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

/* ---------------------------------------------------------------- tokens */
enum { T_EOL, T_NUM, T_STR, T_ID, T_KW, T_OP, T_DATA };
enum { O_LE = 256, O_GE, O_NE };
typedef struct {
    unsigned char t;
    short k; /* keyword or operator */
    int v;   /* name number, text number */
    double n;
} bf_tok;
#define BF_MAXNAME 4000
static bf_tok *bf_tk;
static int bf_ntk, bf_ctk;
static char **bf_lits;
static int bf_nlit, bf_clit;
static char (*bf_names)[40];
static int bf_nnames;
static int bf_line; /* the line being read, for messages */
static int bf_en;   /* English names in messages (set before bf_read) */
#define BF_FAIL(de, en, x) bf_fail(bf_line, de, en, x)
static int bf_name(const char *s) {
    for (int i = 0; i < bf_nnames; i++)
        if (!bf_scmp(bf_names[i], s))
            return i;
    if (bf_nnames >= BF_MAXNAME)
        BF_FAIL("Zu viele Namen", "Too many names", 0);
    bf_cpy(bf_names[bf_nnames], s, bf_slen(s) + 1);
    return bf_nnames++;
}
static int bf_isletter(int c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_' || (c >= 0x80 && c <= 0xA5) || c == 0xE1;
}
/* a name as written -> upper case, umlauts as AE OE UE, ß as SS: Größe = GROESSE */
static int bf_norm(int c, char *o) {
    switch (c) {
        case 0x84: case 0x8E: o[0] = 'A', o[1] = 'E'; return 2;
        case 0x94: case 0x99: o[0] = 'O', o[1] = 'E'; return 2;
        case 0x81: case 0x9A: o[0] = 'U', o[1] = 'E'; return 2;
        case 0xE1: o[0] = 'S', o[1] = 'S'; return 2;
    }
    o[0] = (char)(c >= 'a' && c <= 'z' ? c - 32 : c);
    return 1;
}
static int bf_lit(const char *s, int n) {
    BF_GROW(bf_lits, bf_nlit, bf_clit);
    bf_lits[bf_nlit] = bf_dupn(s, n);
    return bf_nlit++;
}
static bf_tok *bf_tadd(void) {
    BF_GROW(bf_tk, bf_ntk, bf_ctk);
    bf_tok *t = &bf_tk[bf_ntk++];
    t->t = 0, t->k = 0, t->v = 0, t->n = 0;
    return t;
}
static int bf_kw(const char *b) {
    for (int q = 0; bf_kws[q].w; q++)
        if (!bf_scmp(bf_kws[q].w, b))
            return bf_kws[q].k;
    return 0;
}
/* one line into tokens; ends with T_EOL */
static void bf_tokens(const char *s, int n) {
    int i = 0, first = bf_ntk;
    while (i < n) {
        int c = (unsigned char)s[i];
        if (c == ' ' || c == '\t' || c == '\r') {
            i++;
            continue;
        }
        if (c == '\'')
            break; /* a comment up to the end of the line */
        bf_tok *t = bf_tadd();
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
            t->n = bf_num(b, 0);
            continue;
        }
        if (c == '"') {
            int j = ++i;
            while (j < n && s[j] != '"')
                j++;
            t->t = T_STR;
            t->v = bf_lit(s + i, j - i);
            i = j < n ? j + 1 : j;
            continue;
        }
        if (bf_isletter(c)) {
            char b[72];
            int k = 0;
            while (i < n && (bf_isletter((unsigned char)s[i]) || (s[i] >= '0' && s[i] <= '9')) && k < 40)
                k += bf_norm((unsigned char)s[i++], b + k);
            if (i < n && s[i] == '$' && k < 60)
                b[k++] = s[i++];
            b[k] = 0;
            int kw = bf_kw(b);
            if (kw == K_REM) { /* REM: the rest of the line is a comment */
                bf_ntk--;
                break;
            }
            /* DATA at the start of a statement: the rest of the line as it is written */
            int at_start = bf_ntk - 1 == first || (bf_tk[bf_ntk - 2].t == T_OP && bf_tk[bf_ntk - 2].k == ':');
            if (!kw && at_start && (!bf_scmp(b, "DATA") || !bf_scmp(b, "DATEN"))) {
                int j = i;
                while (j < n && (s[j] == ' ' || s[j] == '\t'))
                    j++;
                if (j >= n || (s[j] != '=' && s[j] != '(')) {
                    int e = j, q = 0;
                    while (e < n && (q || s[e] != '\'')) { /* up to a comment */
                        if (s[e] == '"')
                            q = !q;
                        e++;
                    }
                    t->t = T_DATA;
                    t->v = bf_lit(s + j, e - j);
                    i = n;
                    break;
                }
            }
            if (kw) {
                t->t = T_KW;
                t->k = (short)kw;
            } else {
                if (k > 38)
                    BF_FAIL("Name zu lang", "Name too long", b);
                t->t = T_ID;
                t->v = bf_name(b);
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
            BF_FAIL("Unbekanntes Zeichen", "Unknown character", x);
        }
    }
    bf_tadd()->t = T_EOL;
}

/* ---------------------------------------------------------------- statements and blocks */
enum { S_NONE, S_IF, S_ELSEIF, S_ELSE, S_ENDIF, S_FOR, S_NEXT, S_DO, S_LOOP, S_WHILE, S_WEND,
       S_SUB, S_ENDSUB, S_FUNC, S_ENDFUNC, S_EXIT, S_LABEL };
typedef struct {
    int line, a, b; /* source line, tokens a..b */
    int jump, end;  /* targets, see bf_blocks() */
    unsigned char kind, inl;
    int proc;
} bf_st;
static bf_st *bf_s;
static int bf_ns, bf_cs;
typedef struct {
    int name, st, end, np, func;
    int par[16];
} bf_sub;
static bf_sub bf_subs[256];
static int bf_nsubs;
typedef struct {
    int name, st;
    double num;
    int isnum, data;
} bf_label;
static bf_label *bf_labs;
static int bf_nlabs, bf_clabs;
static int bf_stadd(int line, int a) {
    BF_GROW(bf_s, bf_ns, bf_cs);
    bf_st *s = &bf_s[bf_ns];
    s->line = line, s->a = a, s->b = a, s->jump = s->end = -1, s->kind = 0, s->inl = 0, s->proc = 0;
    return bf_ns++;
}
static void bf_labadd(int name, int st, double num, int isnum) {
    BF_GROW(bf_labs, bf_nlabs, bf_clabs);
    bf_labs[bf_nlabs].name = name, bf_labs[bf_nlabs].st = st, bf_labs[bf_nlabs].num = num;
    bf_labs[bf_nlabs].isnum = isnum, bf_labs[bf_nlabs].data = 0;
    bf_nlabs++;
}
/* the tokens of a line into statements: ':' separates, a one-line IF ... THEN ... ELSE too */
static void bf_split(int line, int a, int b) {
    int s = a, depth = 0, ifst = -1, first = bf_ns;
    /* a line number or a label "Name:" at the start */
    if (bf_tk[a].t == T_NUM) {
        int k = bf_stadd(line, a);
        bf_s[k].b = a + 1;
        bf_s[k].kind = S_LABEL;
        bf_labadd(-1, k, bf_tk[a].n, 1);
        s = a + 1;
    } else if (bf_tk[a].t == T_ID && bf_tk[a + 1].t == T_OP && bf_tk[a + 1].k == ':') {
        int k = bf_stadd(line, a);
        bf_s[k].b = a + 2;
        bf_s[k].kind = S_LABEL;
        bf_labadd(bf_tk[a].v, k, 0, 0);
        s = a + 2;
    }
    for (int i = s; i <= b; i++) {
        int t = bf_tk[i].t, k = bf_tk[i].k;
        if (t == T_OP && k == '(')
            depth++;
        if (t == T_OP && k == ')')
            depth--;
        int cut = i == b || (t == T_OP && k == ':' && !depth);
        int then_cut = t == T_KW && k == K_THEN && bf_tk[i + 1].t != T_EOL;
        int else_cut = t == T_KW && k == K_ELSE && ifst >= 0 && i > s;
        if (else_cut) { /* ... THEN a ELSE b: the ELSE is a statement of its own */
            int q = bf_stadd(line, s);
            bf_s[q].b = i;
            q = bf_stadd(line, i);
            bf_s[q].b = i + 1;
            s = i + 1;
            continue;
        }
        if (cut || then_cut) {
            int e = then_cut ? i + 1 : i;
            if (e > s) {
                int q = bf_stadd(line, s);
                bf_s[q].b = e;
                if (then_cut && bf_tk[s].t == T_KW && bf_tk[s].k == K_IF) {
                    bf_s[q].inl = 1;
                    ifst = q;
                }
            }
            s = i + 1;
        }
    }
    /* a one-line IF: where its line ends, and its ELSE */
    for (int q = first; q < bf_ns; q++) {
        if (bf_s[q].inl == 1) {
            bf_s[q].end = bf_ns;
            for (int r = q + 1; r < bf_ns; r++)
                if (bf_tk[bf_s[r].a].t == T_KW && bf_tk[bf_s[r].a].k == K_ELSE) {
                    bf_s[q].jump = r;
                    bf_s[r].inl = 2;
                    bf_s[r].end = bf_ns;
                    break;
                }
        }
    }
}
static int bf_kwat(int p, int k) {
    return bf_tk[p].t == T_KW && bf_tk[p].k == k;
}
static int bf_findsub(int name) {
    for (int i = 0; i < bf_nsubs; i++)
        if (bf_subs[i].name == name)
            return i;
    return -1;
}
/* matches the blocks: every opening statement knows its end (end), IF its next branch (jump) */
static void bf_blocks(void) {
    int stack[256], sp = 0, cur = 0;
    for (int i = 0; i < bf_ns; i++) {
        bf_st *s = &bf_s[i];
        int a = s->a;
        bf_line = s->line;
        s->proc = cur;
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
        int k = bf_tk[a].t == T_KW ? bf_tk[a].k : 0;
        if (k == K_IF) {
            s->kind = S_IF;
            if (sp >= 256)
                BF_FAIL("Zu tief verschachtelt", "Nested too deeply", 0);
            stack[sp++] = i;
        } else if (k == K_ELSEIF || k == K_ELSE) {
            s->kind = k == K_ELSE && !bf_kwat(a + 1, K_IF) ? S_ELSE : S_ELSEIF;
            if (!sp || bf_s[stack[sp - 1]].kind != S_IF)
                BF_FAIL("SONST ohne WENN", "ELSE without IF", 0);
            int q = stack[sp - 1];
            while (bf_s[q].jump >= 0) /* the last branch so far */
                q = bf_s[q].jump;
            if (bf_s[q].kind == S_ELSE)
                BF_FAIL("Nach SONST kommt kein weiterer Zweig", "No branch after ELSE", 0);
            bf_s[q].jump = i;
        } else if (k == K_END && bf_kwat(a + 1, K_IF)) {
            s->kind = S_ENDIF;
            if (!sp || bf_s[stack[sp - 1]].kind != S_IF)
                BF_FAIL("ENDE WENN ohne WENN", "END IF without IF", 0);
            int q = stack[--sp];
            for (int r = q; r >= 0; r = bf_s[r].jump) {
                bf_s[r].end = i;
                if (bf_s[r].jump < 0) {
                    bf_s[r].jump = i;
                    break;
                }
            }
        } else if (k == K_FOR || k == K_DO || k == K_WHILE) {
            s->kind = k == K_FOR ? S_FOR : k == K_DO ? S_DO : S_WHILE;
            if (sp >= 256)
                BF_FAIL("Zu tief verschachtelt", "Nested too deeply", 0);
            stack[sp++] = i;
        } else if (k == K_NEXT || k == K_LOOP || k == K_WEND || (k == K_END && bf_kwat(a + 1, K_WHILE))) {
            int want = k == K_NEXT ? S_FOR : k == K_LOOP ? S_DO : S_WHILE;
            s->kind = k == K_NEXT ? S_NEXT : k == K_LOOP ? S_LOOP : S_WEND;
            if (!sp || bf_s[stack[sp - 1]].kind != want)
                BF_FAIL(k == K_NEXT   ? "WEITER ohne F\x9A""R"
                        : k == K_LOOP ? "SCHLEIFE ohne WIEDERHOLE"
                                      : "ENDE SOLANGE ohne SOLANGE",
                        k == K_NEXT ? "NEXT without FOR" : k == K_LOOP ? "LOOP without DO" : "WEND without WHILE", 0);
            int q = stack[--sp];
            bf_s[q].end = i;
            s->jump = q;
        } else if (k == K_SUB || k == K_FUNCTION) {
            s->kind = k == K_SUB ? S_SUB : S_FUNC;
            if (sp)
                BF_FAIL("PROZEDUR/FUNKTION nicht innerhalb eines Blocks", "SUB/FUNCTION not inside a block", 0);
            if (bf_tk[a + 1].t != T_ID)
                BF_FAIL("Name fehlt", "Name missing", 0);
            if (bf_findsub(bf_tk[a + 1].v) >= 0)
                BF_FAIL("Gibt es schon", "Already defined", bf_names[bf_tk[a + 1].v]);
            if (bf_nsubs >= 255)
                BF_FAIL("Zu viele Prozeduren", "Too many subs", 0);
            bf_sub *d = &bf_subs[bf_nsubs++];
            d->name = bf_tk[a + 1].v;
            d->st = i;
            d->func = k == K_FUNCTION;
            d->np = 0;
            int p = a + 2;
            if (bf_tk[p].t == T_OP && bf_tk[p].k == '(') {
                p++;
                while (!(bf_tk[p].t == T_OP && bf_tk[p].k == ')')) {
                    if (bf_tk[p].t != T_ID || d->np >= 16)
                        BF_FAIL("Parameter erwartet", "Parameter expected", 0);
                    d->par[d->np++] = bf_tk[p++].v;
                    if (bf_tk[p].t == T_OP && bf_tk[p].k == ',')
                        p++;
                    else if (!(bf_tk[p].t == T_OP && bf_tk[p].k == ')'))
                        BF_FAIL(") erwartet", ") expected", 0);
                }
            }
            stack[sp++] = i;
            cur = bf_nsubs; /* procedure 0 is the main program */
            s->proc = cur;
        } else if (k == K_END && (bf_kwat(a + 1, K_SUB) || bf_kwat(a + 1, K_FUNCTION))) {
            int f = bf_kwat(a + 1, K_FUNCTION);
            s->kind = f ? S_ENDFUNC : S_ENDSUB;
            if (!sp || bf_s[stack[sp - 1]].kind != (f ? S_FUNC : S_SUB))
                BF_FAIL("Ende ohne Anfang", "END without its start", 0);
            int q = stack[--sp];
            bf_s[q].end = i;
            s->jump = q;
            bf_subs[bf_nsubs - 1].end = i;
            cur = 0;
        } else if (k == K_EXIT) {
            s->kind = S_EXIT;
            int want = bf_kwat(a + 1, K_FOR) ? S_FOR : bf_kwat(a + 1, K_DO) ? S_DO : bf_kwat(a + 1, K_WHILE) ? S_WHILE
                     : bf_kwat(a + 1, K_SUB) ? S_SUB : bf_kwat(a + 1, K_FUNCTION) ? S_FUNC : 0;
            for (int q = sp - 1; q >= 0; q--) {
                int kk = bf_s[stack[q]].kind;
                if (want ? kk == want : (kk == S_FOR || kk == S_DO || kk == S_WHILE)) {
                    s->jump = stack[q];
                    break;
                }
            }
            if (s->jump < 0)
                BF_FAIL("VERLASSE ausserhalb einer Schleife", "EXIT outside a loop", 0);
        }
    }
    if (sp) {
        bf_line = bf_s[stack[sp - 1]].line;
        int kk = bf_s[stack[sp - 1]].kind;
        BF_FAIL(kk == S_IF    ? "ENDE WENN fehlt"
                : kk == S_FOR ? "WEITER fehlt"
                : kk == S_DO  ? "SCHLEIFE fehlt"
                : kk == S_WHILE ? "ENDE SOLANGE fehlt"
                                : "ENDE PROZEDUR/FUNKTION fehlt",
                kk == S_IF ? "END IF missing" : kk == S_FOR ? "NEXT missing" : kk == S_DO ? "LOOP missing"
                : kk == S_WHILE ? "WEND missing" : "END SUB/FUNCTION missing", 0);
    }
}

/* ---------------------------------------------------------------- variables */
static bprog *bf_p;
static int *bf_gslot, *bf_gaslot; /* by name: global scalar and array, or -1 */
static int bf_cglob, bf_cgarr, bf_cglobt, bf_cgarrt;
static unsigned char *bf_assigned; /* by name: the program assigns it somewhere */
static int bf_isstr(int name) {
    int l = bf_slen(bf_names[name]);
    return l && bf_names[name][l - 1] == '$';
}
static int bf_newglob(int name, int ty) {
    BF_GROW(bf_p->globname, bf_p->nglob, bf_cglob);
    BF_GROW(bf_p->globty, bf_p->nglob, bf_cglobt);
    int n = bf_p->nglob;
    bf_p->globname[n] = name;
    bf_p->globty[n] = (unsigned char)ty;
    return bf_p->nglob++;
}
static int bf_newgarr(int name) {
    BF_GROW(bf_p->garrname, bf_p->ngarr, bf_cgarr);
    BF_GROW(bf_p->garrty, bf_p->ngarr, bf_cgarrt);
    int n = bf_p->ngarr;
    bf_p->garrname[n] = name;
    bf_p->garrty[n] = (unsigned char)bf_isstr(name);
    return bf_p->ngarr++;
}
static int bf_newloc(bproc *pr, int name, int ty) {
    int n = pr->nloc;
    int *nn = BF_ALLOC(sizeof(int) * (size_t)(n + 1));
    unsigned char *nt = BF_ALLOC((size_t)n + 1);
    if (n) {
        bf_cpy(nn, pr->locname, (int)sizeof(int) * n);
        bf_cpy(nt, pr->locty, n);
    }
    BF_FREE(pr->locname);
    BF_FREE(pr->locty);
    pr->locname = nn, pr->locty = nt;
    nn[n] = name, nt[n] = (unsigned char)ty;
    return pr->nloc++;
}
static bproc *bf_cur; /* the procedure being read */
/* a scalar by name: local in a SUB if it is a parameter or LOCAL there, else global */
static int bf_var(int name) {
    for (int i = 0; i < bf_cur->nloc; i++)
        if (bf_cur->locname[i] == name)
            return VREF(V_L, i);
    if (bf_gslot[name] < 0)
        bf_gslot[name] = bf_newglob(name, bf_isstr(name));
    return VREF(V_G, bf_gslot[name]);
}
static int bf_arr(int name) {
    for (int i = 0; i < bf_cur->nlarr; i++)
        if (bf_cur->larrname[i] == name)
            return VREF(V_LA, i);
    if (bf_gaslot[name] < 0)
        bf_gaslot[name] = bf_newgarr(name);
    return VREF(V_GA, bf_gaslot[name]);
}
static int bf_hidden(void) { /* a number the program does not see: the limit and step of a FOR */
    if (bf_cur->name < 0)
        return VREF(V_G, bf_newglob(-1, 0));
    return VREF(V_L, bf_newloc(bf_cur, -1, 0));
}

/* ---------------------------------------------------------------- expressions */
static int bf_tp, bf_tb; /* the token being read, the end of the statement */
static bf_tok bf_eolt = {T_EOL, 0, 0, 0};
static bf_tok *bf_T(void) {
    return bf_tp < bf_tb ? &bf_tk[bf_tp] : &bf_eolt;
}
static int bf_isop(int c) {
    bf_tok *t = bf_T();
    return t->t == T_OP && t->k == c;
}
static int bf_iskw(int k) {
    bf_tok *t = bf_T();
    return t->t == T_KW && t->k == k;
}
static int bf_acceptop(int c) {
    if (bf_isop(c)) {
        bf_tp++;
        return 1;
    }
    return 0;
}
static int bf_acceptkw(int k) {
    if (bf_iskw(k)) {
        bf_tp++;
        return 1;
    }
    return 0;
}
static void bf_expect(int c) {
    if (!bf_acceptop(c)) {
        char x[4] = {(char)c, 0};
        BF_FAIL("Erwartet", "Expected", x);
    }
}
static int bf_atend(void) {
    return bf_T()->t == T_EOL;
}
static const char *bf_toktext(void) {
    static char b[48];
    bf_tok *t = bf_T();
    if (t->t == T_ID)
        return bf_names[t->v];
    if (t->t == T_KW)
        for (int i = 0; bf_kws[i].w; i++)
            if (bf_kws[i].k == t->k)
                return bf_kws[i].w;
    if (t->t == T_NUM)
        return "0..9";
    if (t->t == T_STR)
        return "\"...\"";
    if (t->t == T_OP) {
        if (t->k == O_LE)
            return "<=";
        if (t->k == O_GE)
            return ">=";
        if (t->k == O_NE)
            return "<>";
        b[0] = (char)t->k, b[1] = 0;
        return b;
    }
    return bf_en ? "end of line" : "Zeilenende";
}
static void bf_endcheck(void) {
    if (!bf_atend())
        BF_FAIL("Unerwartet", "Unexpected", bf_toktext());
}
static bnode *bf_node(int k, int ty) {
    bnode *n = BF_ALLOC(sizeof *n);
    n->k = (unsigned char)k, n->ty = (unsigned char)ty;
    return n;
}
static bnode *bf_bin(int k, int ty, int op, bnode *a, bnode *b) {
    bnode *n = bf_node(k, ty);
    n->op = op, n->a = a, n->b = b;
    n->call = (unsigned char)(a->call | (b ? b->call : 0));
    return n;
}
static bnode *bf_nnum(double v) {
    bnode *n = bf_node(N_NUM, 0);
    n->n = v;
    return n;
}
/* a value as a text: numbers are welcome where text is wanted */
static bnode *bf_totext(bnode *e) {
    if (e->ty)
        return e;
    bnode *n = bf_node(N_TOSTR, 1);
    n->a = e, n->call = e->call;
    return n;
}
static bnode *bf_tonum(bnode *e, const char *de, const char *en, const char *x) {
    if (e->ty)
        BF_FAIL(de, en, x);
    return e;
}
static bnode *bf_expr(void);
static bnode *bf_numexpr(void) {
    return bf_tonum(bf_expr(), "Zahl erwartet, nicht Text", "Number expected, not text", 0);
}
static int bf_findfn(int name) {
    for (int i = 0; bf_fns[i].rt; i++)
        if (!bf_scmp(bf_fns[i].en, bf_names[name]) || !bf_scmp(bf_fns[i].de, bf_names[name]))
            return i;
    return -1;
}
/* the values of a function or command, converted as its parameters want; left out: the defaults */
static void bf_args(bnode **v, int n, const char *types, int min, const double *defs, const char *what) {
    int nt = bf_slen(types);
    if (n < min || n > nt)
        BF_FAIL("Falsche Anzahl von Werten f\x81""r", "Wrong number of values for", what);
    for (int i = 0; i < nt; i++) {
        char t = types[i];
        if (i >= n) {
            v[i] = t == 'n' ? bf_nnum(defs[i - min]) : bf_node(N_NULL, 1);
            continue;
        }
        if (t == 'n')
            bf_tonum(v[i], "Zahl erwartet bei", "Number expected for", what);
        else if (t == 'c' && !v[i]->ty) {
            bnode *c = bf_node(N_TOCHR, 1);
            c->a = v[i], c->call = v[i]->call;
            v[i] = c;
        } else if (t == 's')
            v[i] = bf_totext(v[i]);
    }
}
static bnode *bf_fncall(int fi) {
    const bf_fn *f = &bf_fns[fi];
    bnode *v[8];
    int na = 0;
    if (bf_acceptop('(')) {
        if (!bf_isop(')'))
            do {
                if (na >= 6)
                    BF_FAIL("Zu viele Werte f\x81""r", "Too many values for", f->en[0] ? f->en : f->de);
                v[na++] = bf_expr();
            } while (bf_acceptop(','));
        bf_expect(')');
    }
    int nt = bf_slen(f->args);
    bf_args(v, na, f->args, f->min, f->d, f->en[0] ? f->en : f->de);
    bnode *n = bf_node(N_FN, f->ret == 's');
    n->op = fi;
    n->na = nt;
    n->arg = BF_ALLOC(sizeof(bnode *) * (size_t)(nt ? nt : 1));
    for (int i = 0; i < nt; i++) {
        n->arg[i] = v[i];
        n->call |= v[i]->call;
    }
    return n;
}
/* the values of a call of the program's own SUB or FUNCTION, as its parameters want them */
static bnode **bf_callargs(int si, bnode **args, int na) {
    bf_sub *d = &bf_subs[si];
    if (na != d->np)
        BF_FAIL("Falsche Anzahl von Werten f\x81""r", "Wrong number of values for", bf_names[d->name]);
    bnode **a = BF_ALLOC(sizeof(bnode *) * (size_t)(na ? na : 1));
    for (int i = 0; i < na; i++) {
        if (bf_isstr(d->par[i]))
            a[i] = bf_totext(args[i]);
        else
            a[i] = bf_tonum(args[i], "Text passt nicht in eine Zahlenvariable (Name ohne $)",
                            "Text does not fit into a number variable (name without $)", bf_names[d->par[i]]);
    }
    return a;
}
static bnode *bf_atom(void) {
    bf_tok *t = bf_T();
    if (t->t == T_NUM) {
        bf_tp++;
        return bf_nnum(t->n);
    }
    if (t->t == T_STR) {
        bf_tp++;
        bnode *n = bf_node(N_STR, 1);
        n->v = t->v;
        return n;
    }
    if (bf_acceptop('(')) {
        bnode *v = bf_expr();
        bf_expect(')');
        return v;
    }
    if (t->t == T_ID) {
        int name = t->v;
        bf_tp++;
        int fi = bf_findfn(name);
        if (fi >= 0 && !bf_isop('(') && (bf_fns[fi].min || bf_assigned[name]))
            fi = -1; /* LAENGE without (...), or BREITE that the program assigns: a variable */
        if (fi >= 0)
            return bf_fncall(fi);
        int si = bf_findsub(name);
        if (si >= 0) {
            if (!bf_subs[si].func)
                BF_FAIL("Eine PROZEDUR gibt keinen Wert", "A SUB gives no value", bf_names[name]);
            bnode *args[16];
            int na = 0;
            if (bf_acceptop('(')) {
                if (!bf_isop(')'))
                    do {
                        if (na >= 16)
                            BF_FAIL("Zu viele Werte", "Too many values", bf_names[name]);
                        args[na++] = bf_expr();
                    } while (bf_acceptop(','));
                bf_expect(')');
            }
            bnode *n = bf_node(N_CALL, bf_isstr(name));
            n->v = si + 1;
            n->arg = bf_callargs(si, args, na);
            n->na = na;
            n->call = 1;
            return n;
        }
        if (bf_isop('(')) { /* an element of an array */
            bf_tp++;
            bnode *n = bf_node(N_ELEM, bf_isstr(name));
            n->op = name;
            n->v = bf_arr(name);
            n->a = bf_numexpr();
            if (bf_acceptop(','))
                n->b = bf_numexpr();
            bf_expect(')');
            n->call = (unsigned char)(n->a->call | (n->b ? n->b->call : 0));
            return n;
        }
        bnode *n = bf_node(N_VAR, bf_isstr(name));
        n->op = name;
        n->v = bf_var(name);
        return n;
    }
    BF_FAIL("Unerwartet", "Unexpected", bf_toktext());
    return 0;
}
static bnode *bf_power(void) {
    bnode *a = bf_atom();
    if (bf_acceptop('^')) {
        bnode *b;
        if (bf_acceptop('-')) {
            b = bf_power();
            bf_tonum(b, "^ geht nur mit Zahlen", "^ works only with numbers", 0);
            b = bf_bin(N_NEG, 0, 0, b, 0);
        } else
            b = bf_power();
        if (a->ty || b->ty)
            BF_FAIL("^ geht nur mit Zahlen", "^ works only with numbers", 0);
        return bf_bin(N_ARITH, 0, '^', a, b);
    }
    return a;
}
static bnode *bf_unary(void) {
    if (bf_acceptop('-')) {
        bnode *v = bf_unary();
        if (v->ty)
            BF_FAIL("Minus vor Text", "Minus before text", 0);
        if (v->k == N_NUM) {
            v->n = -v->n;
            return v;
        }
        return bf_bin(N_NEG, 0, 0, v, 0);
    }
    if (bf_acceptop('+'))
        return bf_unary();
    return bf_power();
}
static bnode *bf_mul(void) {
    bnode *a = bf_unary();
    for (;;) {
        int op = bf_isop('*') ? '*' : bf_isop('/') ? '/' : bf_isop('\\') ? '\\' : bf_iskw(K_MOD) ? 'm' : 0;
        if (!op)
            return a;
        bf_tp++;
        bnode *b = bf_unary();
        if (a->ty || b->ty)
            BF_FAIL("Rechnen geht nur mit Zahlen", "Arithmetic works only with numbers", 0);
        a = bf_bin(N_ARITH, 0, op, a, b);
    }
}
static bnode *bf_add(void) {
    bnode *a = bf_mul();
    for (;;) {
        int op = bf_isop('+') ? '+' : bf_isop('-') ? '-' : bf_isop('&') ? '&' : 0;
        if (!op)
            return a;
        bf_tp++;
        bnode *b = bf_mul();
        if (op == '&' || (op == '+' && (a->ty || b->ty))) { /* joining texts; numbers become text */
            a = bf_bin(N_CAT, 1, 0, bf_totext(a), bf_totext(b));
            continue;
        }
        if (a->ty || b->ty)
            BF_FAIL("Minus geht nur mit Zahlen", "Minus works only with numbers", 0);
        a = bf_bin(N_ARITH, 0, op, a, b);
    }
}
static bnode *bf_compare(void) {
    bnode *a = bf_add();
    for (;;) {
        int op = 0;
        bf_tok *t = bf_T();
        if (t->t == T_OP && (t->k == '=' || t->k == '<' || t->k == '>' || t->k == O_LE || t->k == O_GE || t->k == O_NE))
            op = t->k;
        if (!op)
            return a;
        bf_tp++;
        bnode *b = bf_add();
        if (a->ty != b->ty)
            BF_FAIL("Text und Zahl lassen sich nicht vergleichen", "Text and number cannot be compared", 0);
        a = bf_bin(N_CMP, 0, op, a, b);
    }
}
static bnode *bf_not(void) {
    if (bf_acceptkw(K_NOT))
        return bf_bin(N_NOT, 0, 0, bf_not(), 0);
    return bf_compare();
}
static bnode *bf_and(void) {
    bnode *a = bf_not();
    while (bf_acceptkw(K_AND))
        a = bf_bin(N_AND, 0, 0, a, bf_not());
    return a;
}
static bnode *bf_expr(void) {
    bnode *a = bf_and();
    for (;;) {
        if (bf_acceptkw(K_OR))
            a = bf_bin(N_OR, 0, 0, a, bf_and());
        else if (bf_acceptkw(K_XOR))
            a = bf_bin(N_XOR, 0, 0, a, bf_and());
        else
            return a;
    }
}

/* ---------------------------------------------------------------- steps */
static bop *bf_op(int k) {
    BF_GROW(bf_cur->ops, bf_cur->nops, bf_cur->cops);
    bop *o = &bf_cur->ops[bf_cur->nops++];
    char *z = (char *)o;
    for (unsigned i = 0; i < sizeof *o; i++)
        z[i] = 0;
    o->k = (unsigned char)k;
    o->line = bf_line;
    o->t = -1;
    return o;
}
static void bf_jump(int k, bnode *c, int st, int delta) {
    bop *o = bf_op(k);
    o->a = c;
    o->t = st;
    o->tdelta = delta;
}
/* the place a value goes: a variable or an element; tp is at the name */
static bnode *bf_lvalue(void) {
    if (bf_T()->t != T_ID)
        BF_FAIL("Variable erwartet", "Variable expected", bf_toktext());
    int name = bf_T()->v;
    bf_tp++;
    if (bf_isop('(')) {
        bf_tp++;
        bnode *n = bf_node(N_ELEM, bf_isstr(name));
        n->op = name;
        n->v = bf_arr(name);
        n->a = bf_numexpr();
        if (bf_acceptop(','))
            n->b = bf_numexpr();
        bf_expect(')');
        return n;
    }
    bnode *n = bf_node(N_VAR, bf_isstr(name));
    n->op = name;
    n->v = bf_var(name);
    return n;
}
/* a value for a place of a type: text into NAME$, numbers into the others */
static bnode *bf_fit(bnode *v, int ty, int name) {
    if (ty)
        return bf_totext(v);
    if (v->ty)
        BF_FAIL("Text passt nicht in eine Zahlenvariable (Name ohne $)",
                "Text does not fit into a number variable (name without $)", name >= 0 ? bf_names[name] : 0);
    return v;
}
static void bf_let(bnode *dst) {
    bf_expect('=');
    bop *o = bf_op(P_LET);
    o->a = dst;
    o->b = bf_fit(bf_expr(), dst->ty, dst->op);
    bf_endcheck();
}
static void bf_dimlist(int local) {
    do {
        if (bf_T()->t != T_ID)
            BF_FAIL("Name erwartet", "Name expected", bf_toktext());
        int name = bf_T()->v;
        bf_tp++;
        if (local && !bf_isop('('))
            continue; /* LOKAL A: made before (see bf_locals) */
        if (!local || bf_isop('(')) {
            bf_expect('(');
            bop *o = bf_op(P_DIM);
            o->v = bf_arr(name);
            o->x = name;
            o->b = bf_numexpr();
            o->c = bf_acceptop(',') ? bf_numexpr() : bf_nnum(0);
            bf_expect(')');
        }
    } while (bf_acceptop(','));
    bf_endcheck();
}
static int bf_findcmd(int kw, int name) {
    for (int i = 0; bf_cmds[i].rt; i++) {
        if (kw ? bf_cmds[i].kw == kw
               : !bf_cmds[i].kw && bf_cmds[i].en[0] && (!bf_scmp(bf_cmds[i].en, bf_names[name]) || !bf_scmp(bf_cmds[i].de, bf_names[name])))
            return i;
    }
    return -1;
}
static void bf_command(int ci) {
    const bf_cmd *c = &bf_cmds[ci];
    const char *what = bf_en || !c->de[0] ? c->en : c->de;
    bnode *v[10];
    int na = 0, nt = bf_slen(c->args);
    if (nt == 1 && (c->args[0] == 'o' || c->args[0] == 'O')) { /* AN/AUS */
        int on = (int)c->d[0];
        if (bf_acceptkw(K_ON))
            on = 1;
        else if (bf_acceptkw(K_OFF))
            on = 0;
        else if (c->args[0] == 'O')
            BF_FAIL("AN oder AUS fehlt bei", "ON or OFF missing for", what);
        bf_endcheck();
        bop *o = bf_op(P_CMD);
        o->v = ci;
        o->na = 1;
        o->arg = BF_ALLOC(sizeof(bnode *));
        o->arg[0] = bf_nnum(on);
        return;
    }
    if (!bf_atend())
        do {
            if (na >= nt)
                BF_FAIL("Zu viele Werte f\x81""r", "Too many values for", what);
            v[na++] = bf_expr();
            if (na == 1 && ci == BF_SPRITE && bf_iskw(K_OFF)) { /* FIGUR n AUS */
                bf_tp++;
                bf_endcheck();
                bop *o = bf_op(P_CMD);
                o->v = BF_SPRITEOFF;
                o->na = 1;
                o->arg = BF_ALLOC(sizeof(bnode *));
                o->arg[0] = bf_tonum(v[0], "Zahl erwartet bei", "Number expected for", what);
                return;
            }
        } while (bf_acceptop(','));
    bf_endcheck();
    bf_args(v, na, c->args, c->min, c->d, what);
    bop *o = bf_op(P_CMD);
    o->v = ci;
    o->na = nt;
    o->arg = BF_ALLOC(sizeof(bnode *) * (size_t)(nt ? nt : 1));
    for (int i = 0; i < nt; i++)
        o->arg[i] = v[i];
}
static void bf_callstmt(int si) {
    bnode *args[16];
    int na = 0;
    int paren = bf_acceptop('(');
    if (!(paren ? bf_isop(')') : bf_atend()))
        do {
            if (na >= 16)
                BF_FAIL("Zu viele Werte", "Too many values", bf_names[bf_subs[si].name]);
            args[na++] = bf_expr();
        } while (bf_acceptop(','));
    if (paren)
        bf_expect(')');
    bf_endcheck();
    bop *o = bf_op(P_CALL);
    o->v = si + 1;
    o->arg = bf_callargs(si, args, na);
    o->na = na;
}
static void bf_print(void) {
    bnode *it[256];
    int n = 0, nl = 1;
    while (!bf_atend()) {
        if (n >= 255)
            BF_FAIL("Zu viel in einer Zeile", "Too much in one line", 0);
        if (bf_acceptop(';')) {
            nl = 0;
            it[n] = bf_node(N_SEP, 0);
            it[n++]->op = ';';
            continue;
        }
        if (bf_acceptop(',')) {
            nl = 0;
            it[n] = bf_node(N_SEP, 0);
            it[n++]->op = ',';
            continue;
        }
        it[n++] = bf_expr();
        nl = 1;
    }
    bop *o = bf_op(P_PRINT);
    o->x = nl;
    o->na = n;
    o->arg = BF_ALLOC(sizeof(bnode *) * (size_t)(n ? n : 1));
    for (int i = 0; i < n; i++)
        o->arg[i] = it[i];
}
static void bf_targets(bop *o) { /* the places of INPUT and READ */
    bnode *t[16];
    int n = 0;
    do {
        if (n >= 16)
            BF_FAIL("Zu viele Variablen", "Too many variables", 0);
        t[n] = bf_lvalue();
        o->types[n] = t[n]->ty ? 's' : 'n';
        n++;
    } while (bf_acceptop(','));
    o->types[n] = 0;
    o->na = n;
    o->arg = BF_ALLOC(sizeof(bnode *) * (size_t)n);
    for (int i = 0; i < n; i++)
        o->arg[i] = t[i];
    bf_endcheck();
}
static void bf_input(void) {
    bop *o = bf_op(P_INPUT);
    o->v = -1;
    if (bf_T()->t == T_STR && bf_tk[bf_tp + 1].t == T_OP && (bf_tk[bf_tp + 1].k == ';' || bf_tk[bf_tp + 1].k == ',')) {
        o->v = bf_T()->v;
        bf_tp++;
        o->x = bf_acceptop(';') ? 1 : (bf_tp++, 2);
    }
    bf_targets(o);
}
static int bf_labelst(int *proc) { /* GOTO and RESTORE: the statement of a label */
    bf_tok *t = bf_T();
    for (int i = 0; i < bf_nlabs; i++)
        if ((t->t == T_ID && !bf_labs[i].isnum && bf_labs[i].name == t->v) ||
            (t->t == T_NUM && bf_labs[i].isnum && bf_labs[i].num == t->n)) {
            if (proc)
                *proc = bf_s[bf_labs[i].st].proc;
            return i;
        }
    BF_FAIL("Sprungmarke nicht gefunden", "Label not found", bf_toktext());
    return -1;
}
/* DATA 1, 2.5, "Text", Wort: numbers, texts in quotes, and words as they are written */
static bf_datum *bf_dat;
static int bf_ndat, bf_cdat;
static void bf_data(const char *s) {
    const char *p = s;
    for (;;) {
        while (*p == ' ' || *p == '\t')
            p++;
        BF_GROW(bf_dat, bf_ndat, bf_cdat);
        bf_datum *d = &bf_dat[bf_ndat++];
        if (*p == '"') {
            const char *q = ++p;
            while (*p && *p != '"')
                p++;
            d->s = bf_dupn(q, (int)(p - q));
            d->isnum = 0;
            if (*p)
                p++;
            while (*p == ' ' || *p == '\t')
                p++;
        } else {
            const char *q = p;
            while (*p && *p != ',')
                p++;
            const char *e = p;
            while (e > q && (e[-1] == ' ' || e[-1] == '\t'))
                e--;
            d->s = bf_dupn(q, (int)(e - q));
            const char *end;
            d->n = bf_num(d->s, &end);
            d->isnum = !d->s[0] || (end != d->s && !*end);
        }
        if (*p != ',')
            break;
        p++;
    }
    if (*p)
        BF_FAIL("DATEN: Komma erwartet", "DATA: comma expected", 0);
}
/* one statement into steps */
static void bf_stmt(int i) {
    bf_st *s = &bf_s[i];
    bf_line = s->line;
    bf_tp = s->a;
    bf_tb = s->b;
    switch (s->kind) {
        case S_LABEL:
            return;
        case S_IF: {
            bf_tp++;
            bnode *c = bf_expr();
            if (!bf_acceptkw(K_THEN) && s->inl)
                BF_FAIL("DANN fehlt", "THEN missing", 0);
            if (!s->inl)
                bf_endcheck();
            if (s->inl)
                bf_jump(P_JF, c, s->jump >= 0 ? s->jump : s->end, s->jump >= 0 ? 1 : 0);
            else
                bf_jump(P_JF, c, s->jump, bf_s[s->jump].kind == S_ENDIF ? 0 : 1);
            return;
        }
        case S_ELSEIF: { /* the branch before ends here; then the test of this one */
            bf_jump(P_JMP, 0, s->end, 0);
            bf_tp++;
            if (bf_kwat(bf_tp - 1, K_ELSE))
                bf_tp++; /* ELSE IF */
            bnode *c = bf_expr();
            bf_acceptkw(K_THEN);
            bf_endcheck();
            bf_jump(P_JF, c, s->jump, bf_s[s->jump].kind == S_ENDIF ? 0 : 1);
            return;
        }
        case S_ELSE:
            bf_jump(P_JMP, 0, s->end, 0);
            return;
        case S_ENDIF:
            return;
        case S_FOR: {
            bf_tp++;
            if (bf_T()->t != T_ID || bf_isstr(bf_T()->v))
                BF_FAIL("Zahlenvariable erwartet", "Number variable expected", bf_toktext());
            int name = bf_T()->v;
            bf_tp++;
            bf_expect('=');
            bnode *a = bf_numexpr();
            if (!bf_acceptkw(K_TO))
                BF_FAIL("BIS fehlt", "TO missing", 0);
            bnode *b = bf_numexpr(), *st = bf_acceptkw(K_STEP) ? bf_numexpr() : bf_nnum(1);
            bf_endcheck();
            bop *o = bf_op(P_FOR);
            o->v = bf_var(name);
            o->a = a, o->b = b, o->c = st;
            o->x = bf_hidden(), o->y = bf_hidden();
            o->t = s->end, o->tdelta = 1; /* nothing to do: after the NEXT */
            return;
        }
        case S_NEXT: {
            bf_tp++;
            bf_st *f = &bf_s[s->jump];
            int fname = bf_tk[f->a + 1].v;
            if (bf_T()->t == T_ID) {
                if (bf_T()->v != fname)
                    BF_FAIL("WEITER geh\x94rt zu einer anderen Variablen", "NEXT belongs to another variable", bf_names[bf_T()->v]);
                bf_tp++;
            }
            bf_endcheck();
            /* the FOR is the step at the start of its statement */
            bop *o = bf_op(P_NEXT);
            o->t = s->jump, o->tdelta = 1;
            o->v = s->jump; /* filled in with the variables of the FOR when the steps are done */
            return;
        }
        case S_DO: {
            bf_tp++;
            if (bf_acceptkw(K_WHILE))
                bf_jump(P_JF, bf_expr(), s->end, 1);
            else if (bf_acceptkw(K_UNTIL) || bf_acceptkw(K_TO))
                bf_jump(P_JT, bf_expr(), s->end, 1);
            else
                bf_op(P_NOP);
            bf_endcheck();
            return;
        }
        case S_LOOP: {
            bf_tp++;
            if (bf_acceptkw(K_WHILE))
                bf_jump(P_JT, bf_expr(), s->jump, 0);
            else if (bf_acceptkw(K_UNTIL) || bf_acceptkw(K_TO))
                bf_jump(P_JF, bf_expr(), s->jump, 0);
            else
                bf_jump(P_JMP, 0, s->jump, 0);
            bf_endcheck();
            return;
        }
        case S_WHILE:
            bf_tp++;
            bf_jump(P_JF, bf_expr(), s->end, 1);
            bf_endcheck();
            return;
        case S_WEND:
            bf_jump(P_JMP, 0, s->jump, 0);
            return;
        case S_SUB:
        case S_FUNC:
            return;
        case S_ENDSUB:
        case S_ENDFUNC:
            bf_op(P_RET);
            return;
        case S_EXIT: {
            int o = s->jump, k = bf_s[o].kind;
            if (k == S_SUB || k == S_FUNC)
                bf_op(P_RET);
            else
                bf_jump(P_JMP, 0, bf_s[o].end, 1);
            return;
        }
    }
    bf_tok *t = bf_T();
    if (t->t == T_DATA) /* collected before (bf_read) */
        return;
    if (t->t == T_ID) {
        int name = t->v;
        int si = bf_findsub(name);
        int eq = bf_tp + 1 < bf_tb && bf_tk[bf_tp + 1].t == T_OP && bf_tk[bf_tp + 1].k == '=';
        if (si >= 0 && !eq) { /* Name args: a SUB (or a FUNCTION whose value is not needed) */
            bf_tp++;
            bf_callstmt(si);
            return;
        }
        if (bf_cur->func && name == bf_cur->name) { /* Name = value inside FUNCTION Name */
            bf_tp++;
            bf_expect('=');
            bop *o = bf_op(P_FRES);
            o->b = bf_fit(bf_expr(), bf_cur->ty, name);
            bf_endcheck();
            return;
        }
        /* an assignment: "Name =" or "Name(...) =" */
        int assign = eq;
        if (!assign && bf_tp + 1 < bf_tb && bf_tk[bf_tp + 1].t == T_OP && bf_tk[bf_tp + 1].k == '(') {
            int d = 0, j = bf_tp + 1;
            for (; j < bf_tb; j++) {
                if (bf_tk[j].t == T_OP && bf_tk[j].k == '(')
                    d++;
                if (bf_tk[j].t == T_OP && bf_tk[j].k == ')' && !--d)
                    break;
            }
            assign = j + 1 < bf_tb && bf_tk[j + 1].t == T_OP && bf_tk[j + 1].k == '=';
        }
        if (!assign) {
            int ci = bf_findcmd(0, name);
            if (ci >= 0) {
                bf_tp++;
                bf_command(ci);
                return;
            }
            BF_FAIL("Unbekannter Befehl", "Unknown command", bf_names[name]);
        }
        bf_let(bf_lvalue());
        return;
    }
    if (t->t != T_KW)
        BF_FAIL("Befehl erwartet", "Command expected", bf_toktext());
    int k = t->k;
    bf_tp++;
    int ci = bf_findcmd(k, 0);
    if (ci >= 0) {
        bf_command(ci);
        return;
    }
    switch (k) {
        case K_LET:
            bf_let(bf_lvalue());
            return;
        case K_PRINT:
            bf_print();
            return;
        case K_INPUT:
            bf_input();
            return;
        case K_END:
        case K_STOP:
            bf_endcheck();
            bf_op(P_END);
            return;
        case K_RETURN:
            if (bf_cur->name < 0)
                BF_FAIL("ZUR\x9A""CK ausserhalb einer PROZEDUR/FUNKTION", "RETURN outside a SUB/FUNCTION", 0);
            if (!bf_atend()) {
                if (!bf_cur->func)
                    BF_FAIL("Eine PROZEDUR gibt keinen Wert zur\x81""ck", "A SUB returns no value", 0);
                bop *o = bf_op(P_FRES);
                o->b = bf_fit(bf_expr(), bf_cur->ty, bf_cur->name);
                bf_endcheck();
            }
            bf_op(P_RET);
            return;
        case K_CALL: {
            if (bf_T()->t != T_ID || bf_findsub(bf_T()->v) < 0)
                BF_FAIL("Unbekannte PROZEDUR", "Unknown SUB", bf_toktext());
            int si = bf_findsub(bf_T()->v);
            bf_tp++;
            bf_callstmt(si);
            return;
        }
        case K_LOCAL:
            if (bf_cur->name < 0)
                BF_FAIL("LOKAL nur in PROZEDUR oder FUNKTION", "LOCAL only in a SUB or FUNCTION", 0);
            bf_dimlist(1);
            return;
        case K_DIM:
            bf_dimlist(0);
            return;
        case K_GOTO: {
            int pr;
            int li = bf_labelst(&pr);
            if (pr != s->proc)
                BF_FAIL("SPRINGE geht nur innerhalb derselben PROZEDUR", "GOTO works only within the same SUB", bf_toktext());
            bf_tp++;
            bf_endcheck();
            bf_jump(P_JMP, 0, bf_labs[li].st, 0);
            return;
        }
        case K_RANDOMIZE: /* the numbers are always new; a seed is accepted and not needed */
            return;
    }
    bf_tp--;
    BF_FAIL("Hier nicht erwartet", "Not expected here", bf_toktext());
}
/* READ, RESTORE: their names are no keywords either */
static int bf_readstmt(int i) {
    bf_st *s = &bf_s[i];
    bf_tok *t = &bf_tk[s->a];
    if (s->kind || t->t != T_ID || (s->a + 1 < s->b && bf_tk[s->a + 1].t == T_OP && (bf_tk[s->a + 1].k == '=' || bf_tk[s->a + 1].k == '(')))
        return 0;
    const char *n = bf_names[t->v];
    int rd = !bf_scmp(n, "READ") || !bf_scmp(n, "LIES"), rs = !bf_scmp(n, "RESTORE") || !bf_scmp(n, "ZURUECKSETZEN");
    if ((!rd && !rs) || bf_findsub(t->v) >= 0)
        return 0;
    bf_line = s->line;
    bf_tp = s->a + 1;
    bf_tb = s->b;
    if (rd) {
        bf_targets(bf_op(P_READ));
        return 1;
    }
    bop *o = bf_op(P_RESTORE);
    o->v = 0;
    if (!bf_atend()) {
        int li = bf_labelst(0);
        o->v = bf_labs[li].data;
        bf_tp++;
    }
    bf_endcheck();
    return 1;
}
/* the names a program assigns: those stay variables even where a function has the same name */
static void bf_mark(int p) {
    if (bf_tk[p].t == T_ID)
        bf_assigned[bf_tk[p].v] = 1;
}
static void bf_scan_assigned(void) {
    for (int i = 0; i < bf_ns; i++) {
        bf_st *s = &bf_s[i];
        int a = s->a;
        bf_tok *t = &bf_tk[a];
        if (t->t == T_ID && a + 1 < s->b && bf_tk[a + 1].t == T_OP && (bf_tk[a + 1].k == '=' || bf_tk[a + 1].k == '('))
            bf_mark(a);
        if (t->t == T_KW && (t->k == K_LET || t->k == K_FOR))
            bf_mark(a + 1);
        int list = (t->t == T_KW && (t->k == K_INPUT || t->k == K_LOCAL)) ||
                   (t->t == T_ID && (!bf_scmp(bf_names[t->v], "READ") || !bf_scmp(bf_names[t->v], "LIES")));
        if (list) {
            int d = 0;
            for (int j = a + 1; j < s->b; j++) {
                bf_tok *u = &bf_tk[j];
                if (u->t == T_OP && u->k == '(')
                    d++;
                if (u->t == T_OP && u->k == ')')
                    d--;
                if (!d && u->t == T_ID && (j == a + 1 || (bf_tk[j - 1].t == T_OP && (bf_tk[j - 1].k == ',' || bf_tk[j - 1].k == ';'))))
                    bf_mark(j);
            }
        }
    }
    for (int i = 0; i < bf_nsubs; i++)
        for (int k = 0; k < bf_subs[i].np; k++)
            bf_assigned[bf_subs[i].par[k]] = 1;
}
/* a SUB: its parameters, then the names of its LOCAL statements are its own variables */
static void bf_locals(bproc *pr, bf_sub *d) {
    for (int k = 0; k < d->np; k++)
        bf_newloc(pr, d->par[k], bf_isstr(d->par[k]));
    pr->np = d->np;
    for (int i = d->st + 1; i < d->end; i++) {
        bf_st *s = &bf_s[i];
        if (!bf_kwat(s->a, K_LOCAL))
            continue;
        int dpt = 0;
        for (int j = s->a + 1; j < s->b; j++) {
            bf_tok *u = &bf_tk[j];
            if (u->t == T_OP && u->k == '(')
                dpt++;
            if (u->t == T_OP && u->k == ')')
                dpt--;
            if (dpt || u->t != T_ID || !(j == s->a + 1 || (bf_tk[j - 1].t == T_OP && bf_tk[j - 1].k == ',')))
                continue;
            int nm = u->v, have = 0;
            for (int q = 0; q < pr->nloc; q++)
                have |= pr->locname[q] == nm;
            if (!have)
                bf_newloc(pr, nm, bf_isstr(nm));
            if (j + 1 < s->b && bf_tk[j + 1].t == T_OP && bf_tk[j + 1].k == '(') {
                int *na = BF_ALLOC(sizeof(int) * (size_t)(pr->nlarr + 1));
                if (pr->nlarr)
                    bf_cpy(na, pr->larrname, (int)sizeof(int) * pr->nlarr);
                BF_FREE(pr->larrname);
                pr->larrname = na;
                pr->larrname[pr->nlarr++] = nm;
            }
        }
    }
}
/* the start of a program: SCREEN, TITLE and ICON with fixed values, for the package of a compiled
   program (as the kernel reads them when it installs a BASIC program) */
static void bf_header(void) {
    for (int i = 0; i < bf_ns && i < 40; i++) {
        bf_st *s = &bf_s[i];
        bf_tok *t = &bf_tk[s->a];
        if (t->t != T_KW)
            continue;
        if (t->k == K_SCREEN && bf_tk[s->a + 1].t == T_NUM && bf_tk[s->a + 2].t == T_OP && bf_tk[s->a + 3].t == T_NUM && !bf_p->cols) {
            bf_p->cols = (int)bf_tk[s->a + 1].n;
            bf_p->rows = (int)bf_tk[s->a + 3].n;
        }
        if (t->k == K_TITLE && bf_tk[s->a + 1].t == T_STR && !bf_p->title)
            bf_p->title = bf_lits[bf_tk[s->a + 1].v];
        if (t->k == K_ICON && bf_tk[s->a + 1].t == T_STR && !bf_p->icon)
            bf_p->icon = bf_lits[bf_tk[s->a + 1].v];
    }
    for (int i = 0; i < bf_ns && i < 40; i++) { /* VERSION "1.0", AUTOR "2027 Merecete" */
        bf_st *s = &bf_s[i];
        bf_tok *t = &bf_tk[s->a];
        if (t->t != T_ID || bf_tk[s->a + 1].t != T_STR)
            continue;
        const char *n = bf_names[t->v], *v = bf_lits[bf_tk[s->a + 1].v];
        if (!bf_scmp(n, "VERSION") && !bf_p->version)
            bf_p->version = v;
        if ((!bf_scmp(n, "AUTHOR") || !bf_scmp(n, "AUTOR")) && !bf_p->author)
            bf_p->author = v;
    }
}
/* the step a statement's jump means: the first step of statement t (or of the next one in the
   same procedure), delta steps later */
static int *bf_sop;
static int bf_resolve(bproc *pr, int pi, int t, int delta) {
    for (int i = t; i < bf_ns; i++)
        if (bf_s[i].proc == pi && bf_sop[i] >= 0)
            return bf_sop[i] + delta;
    return pr->nops - 1; /* the end of the procedure */
}
/* reads a whole program; text in CP437 or UTF-8, n bytes (it is changed) */
static bprog *bf_read(char *text, long n) {
    bf_p = BF_ALLOC(sizeof *bf_p);
    bf_names = BF_ALLOC(sizeof *bf_names * BF_MAXNAME);
    bf_gslot = BF_ALLOC(sizeof(int) * BF_MAXNAME);
    bf_gaslot = BF_ALLOC(sizeof(int) * BF_MAXNAME);
    bf_assigned = BF_ALLOC(BF_MAXNAME);
    for (int i = 0; i < BF_MAXNAME; i++)
        bf_gslot[i] = bf_gaslot[i] = -1;
    n = bf_from_utf8(text, n);
    long ls = 0;
    int line = 1;
    for (long i = 0; i <= n; i++) {
        if (i == n || text[i] == '\n') {
            bf_line = line;
            int a = bf_ntk;
            bf_tokens(text + ls, (int)(i - ls));
            int e = bf_ntk - 1; /* the T_EOL */
            if (e > a)
                bf_split(line, a, e);
            ls = i + 1;
            line++;
        }
    }
    bf_blocks();
    bf_scan_assigned();
    bf_header();
    /* the procedures: the main program, then the SUBs and FUNCTIONs */
    bf_p->nproc = bf_nsubs + 1;
    bf_p->proc = BF_ALLOC(sizeof(bproc) * (size_t)bf_p->nproc);
    bf_p->proc[0].name = -1;
    for (int i = 0; i < bf_nsubs; i++) {
        bproc *pr = &bf_p->proc[i + 1];
        bf_sub *d = &bf_subs[i];
        pr->name = d->name;
        pr->func = d->func;
        pr->ty = bf_isstr(d->name);
        pr->st = d->st, pr->end = d->end;
        bf_locals(pr, d);
    }
    /* the DATA in the order of the program; RESTORE Label: the DATA from there on */
    for (int i = 0; i < bf_ns; i++) {
        bf_line = bf_s[i].line;
        if (bf_s[i].kind == S_LABEL)
            for (int l = 0; l < bf_nlabs; l++)
                if (bf_labs[l].st == i)
                    bf_labs[l].data = bf_ndat;
        if (!bf_s[i].kind && bf_tk[bf_s[i].a].t == T_DATA)
            bf_data(bf_lits[bf_tk[bf_s[i].a].v]);
    }
    /* statements into steps; the jumps first point to statements */
    bf_sop = BF_ALLOC(sizeof(int) * (size_t)(bf_ns + 1));
    for (int i = 0; i < bf_ns; i++) {
        bf_cur = &bf_p->proc[bf_s[i].proc];
        bf_sop[i] = bf_cur->nops;
        if (!bf_readstmt(i))
            bf_stmt(i);
    }
    for (int pi = 0; pi < bf_p->nproc; pi++) {
        bf_cur = &bf_p->proc[pi];
        bf_line = bf_cur->nops ? bf_cur->ops[bf_cur->nops - 1].line : 0;
        bf_op(pi ? P_RET : P_END);
    }
    for (int pi = 0; pi < bf_p->nproc; pi++) {
        bproc *pr = &bf_p->proc[pi];
        for (int i = 0; i < pr->nops; i++) {
            bop *o = &pr->ops[i];
            if (o->k == P_NEXT) { /* the variables of its FOR */
                bop *f = &pr->ops[bf_sop[o->v]];
                o->v = f->v, o->x = f->x, o->y = f->y;
            }
            if (o->k == P_JMP || o->k == P_JF || o->k == P_JT || o->k == P_FOR || o->k == P_NEXT)
                o->t = bf_resolve(pr, pi, o->t, o->tdelta);
        }
    }
    bf_p->lits = bf_lits, bf_p->nlit = bf_nlit;
    bf_p->data = bf_dat, bf_p->ndata = bf_ndat;
    bf_p->names = bf_names, bf_p->nnames = bf_nnames;
    return bf_p;
}
#endif
