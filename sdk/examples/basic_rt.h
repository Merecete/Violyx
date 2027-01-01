/* basic_rt.h: the runtime of Violyx-BASIC. Everything a BASIC program does when it runs is here:
 * numbers and texts, the screen, keys, files, arrays, DATA, pixel graphics and sprites, tones and
 * music, sound files and the internet.
 * SPDX-License-Identifier: BSD-3-Clause  (c) 2026-2027 Merecete
 *
 * It serves twice: the interpreter (basic.c) includes it, and the C compiler carries it as assembly
 * (/cc/basic/rt.s) for BASIC programs it turns into machine code (cc spiel.bas). Both call the
 * same functions, so a program behaves the same either way.
 *
 * Conventions: numbers are double. A text is a char * in CP437 ending with 0; NULL counts as "".
 * Text parameters are only read (the caller keeps them); a text a function returns is new and
 * belongs to the caller, who gives it back with bas_free. */
#include "violyx.h"
#include <math.h>
#define BAS_NONE (-1.5e308) /* an optional value that was not given */

/* ---------------------------------------------------------------- memory
   The SDK gives memory but takes none back, so the runtime keeps its own lists by size. */
static char *r_heap;
static size_t r_hpos, r_hcap;
static void *r_flist[30];
void bas_nomem(void);
void *bas_alloc(size_t n) {
    int c = 4;
    while (((size_t)1 << c) < n + 8)
        c++;
    if (c >= 30)
        bas_nomem();
    void *p = r_flist[c];
    if (p) {
        r_flist[c] = *(void **)p;
        char *q = p;
        for (size_t i = 0; i < n; i++) /* memory comes zeroed, as from vx_alloc */
            q[i] = 0;
        return p;
    }
    size_t sz = (size_t)1 << c;
    if (!r_heap || r_hpos + sz > r_hcap) {
        size_t want = sz > (8u << 20) ? sz : (8u << 20);
        r_heap = vx_alloc(want);
        if (!r_heap)
            bas_nomem();
        r_hpos = 0;
        r_hcap = want;
    }
    char *b = r_heap + r_hpos;
    r_hpos += sz;
    *(long *)b = c;
    return b + 8;
}
void bas_free(void *p) {
    if (!p)
        return;
    long c = *((long *)p - 1);
    *(void **)p = r_flist[c];
    r_flist[c] = p;
}
static size_t r_len(const char *s) {
    size_t n = 0;
    if (s)
        while (s[n])
            n++;
    return n;
}
static void r_cpy(void *d, const void *s, size_t n) {
    char *a = d;
    const char *b = s;
    while (n--)
        *a++ = *b++;
}
static void r_set(void *d, int v, size_t n) {
    char *a = d;
    while (n--)
        *a++ = (char)v;
}
static int r_cmp(const char *a, const char *b) {
    if (!a)
        a = "";
    if (!b)
        b = "";
    while (*a && *a == *b)
        a++, b++;
    return (unsigned char)*a - (unsigned char)*b;
}
static int r_up(int c) {
    return c >= 'a' && c <= 'z' ? c - 32 : c;
}
char *bas_dupn(const char *s, size_t n) {
    char *d = bas_alloc(n + 1);
    if (n)
        r_cpy(d, s, n);
    d[n] = 0;
    return d;
}
char *bas_dup(const char *s) {
    return bas_dupn(s ? s : "", r_len(s));
}
/* a text into a variable: the old one goes, the new one (the caller's) stays there */
void bas_sset(char **dst, char *own) {
    bas_free(*dst);
    *dst = own;
}

/* ---------------------------------------------------------------- state */
int bas_lineno;           /* the line of the statement that runs, for messages */
int bas_en;             /* English (or German) messages and names */
int bas_interp;         /* run by the interpreter (else a program of its own) */
char bas_resfile[300];  /* the interpreter started by Write: the result goes there */
static char r_err[180];
#define TR(de, en) (bas_en ? (en) : (de))
__attribute__((noreturn)) void bas_finish(int err);
__attribute__((noreturn)) void bas_fail(const char *de, const char *en, const char *x) {
    const char *m = TR(de, en);
    int k = 0;
    for (const char *p = m; *p && k < 150; p++)
        r_err[k++] = *p;
    if (x) {
        r_err[k++] = ':';
        r_err[k++] = ' ';
        for (const char *p = x; *p && k < 176; p++)
            r_err[k++] = *p;
    }
    r_err[k] = 0;
    bas_finish(1);
}
void bas_nomem(void) {
    bas_fail("Zu wenig Speicher", "Out of memory", 0);
}
__attribute__((noreturn)) void bas_divzero(void) {
    bas_fail("Division durch null", "Division by zero", 0);
}

/* calls of SUB and FUNCTION: too deep is an error rather than the end of the stack */
static int r_depth;
void bas_enter(void) {
    if (++r_depth > 3000)
        bas_fail("Zu tief verschachtelte Aufrufe", "Calls nested too deeply", 0);
}
void bas_leave(void) {
    r_depth--;
}

/* ---------------------------------------------------------------- numbers as text and back */
static double r_fl(double x) {
    double t = (double)(long)x;
    return t > x ? t - 1 : t;
}
static void r_num(double x, char *o) {
    char *p = o;
    if (x != x) {
        r_cpy(o, "NaN", 4);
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
    double full = r_fl(r * sc + .5);
    double ip = r_fl(full / sc + 1e-9 / sc);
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
double bas_textnum(const char *s, const char **end) {
    if (!s)
        s = "";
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
char *bas_str(double x) {
    char b[40];
    r_num(x, b);
    return bas_dup(b);
}
char *bas_cat(const char *a, const char *b) {
    size_t l1 = r_len(a), l2 = r_len(b);
    char *s = bas_alloc(l1 + l2 + 1);
    if (l1)
        r_cpy(s, a, l1);
    if (l2)
        r_cpy(s + l1, b, l2);
    s[l1 + l2] = 0;
    return s;
}
int bas_cmp(const char *a, const char *b) {
    int d = r_cmp(a, b);
    return d < 0 ? -1 : d > 0;
}
int bas_strue(const char *s) {
    return s && s[0];
}
double bas_idiv(double a, double b) {
    if ((long)b == 0)
        bas_divzero();
    return (double)((long)a / (long)b);
}
double bas_mod(double a, double b) {
    if (b == 0)
        bas_divzero();
    return a - b * r_fl(a / b);
}
double bas_pow(double x, double y) {
    if (y == (long)y && y >= 0 && y < 64) {
        double r = 1;
        for (long i = 0; i < (long)y; i++)
            r *= x;
        return r;
    }
    if (x < 0)
        bas_fail("Negative Zahl hoch Bruch", "Negative number to a fraction", 0);
    return x == 0 ? 0 : exp(y * log(x));
}

/* ---------------------------------------------------------------- the screen
   Kept here too, for scrolling and when the window changes. With GRAPHICS the cells show the
   picture, except those text was written into. */
#define SW 240
#define SH 90
static unsigned char r_ch[SH][SW], r_fg[SH][SW], r_bg[SH][SW], r_tx[SH][SW];
static int W = 60, H = 18, r_cx, r_cy, r_fgc = 15, r_bgc = 0, r_cursor, r_manual;
static long r_lastshow, r_sound_end;
static int r_gon; /* the pixel picture is on */
static void g_resize(int w, int h);
static void g_cells(void);
static void r_cell(int x, int y, int c) {
    if (x < 0 || y < 0 || x >= W || y >= H || x >= SW || y >= SH)
        return;
    r_ch[y][x] = (unsigned char)c, r_fg[y][x] = (unsigned char)r_fgc, r_bg[y][x] = (unsigned char)r_bgc;
    r_tx[y][x] = 1;
    vx_paint(x, y, (char)c, (uint8_t)r_fgc, (uint8_t)r_bgc);
}
static void r_repaint(void) {
    for (int y = 0; y < H && y < SH; y++)
        for (int x = 0; x < W && x < SW; x++)
            vx_paint(x, y, (char)(r_ch[y][x] ? r_ch[y][x] : ' '), r_fg[y][x], r_bg[y][x]);
    if (r_gon)
        g_cells();
}
static void r_check_size(void) {
    int w = vx_cols(), h = vx_rows();
    if (w > SW)
        w = SW;
    if (h > SH)
        h = SH;
    if (w != W || h != H) {
        for (int y = 0; y < SH; y++) /* new parts of the window get the background */
            for (int x = 0; x < SW; x++)
                if ((x >= W || y >= H) && !r_ch[y][x])
                    r_ch[y][x] = ' ', r_fg[y][x] = (unsigned char)r_fgc, r_bg[y][x] = (unsigned char)r_bgc;
        W = w, H = h;
        if (r_gon)
            g_resize(W * 4, H * 8);
        r_repaint();
    }
}
static void g_clear(int c);
static void r_clear(void) {
    for (int y = 0; y < SH; y++)
        for (int x = 0; x < SW; x++)
            r_ch[y][x] = ' ', r_fg[y][x] = (unsigned char)r_fgc, r_bg[y][x] = (unsigned char)r_bgc,
            r_tx[y][x] = 0;
    r_cx = r_cy = 0;
    if (r_gon)
        g_clear(r_bgc);
    r_repaint();
}
static void r_scroll(void) {
    for (int y = 1; y < H; y++) {
        r_cpy(r_ch[y - 1], r_ch[y], SW);
        r_cpy(r_fg[y - 1], r_fg[y], SW);
        r_cpy(r_bg[y - 1], r_bg[y], SW);
        r_cpy(r_tx[y - 1], r_tx[y], SW);
    }
    for (int x = 0; x < SW; x++)
        r_ch[H - 1][x] = ' ', r_fg[H - 1][x] = (unsigned char)r_fgc, r_bg[H - 1][x] = (unsigned char)r_bgc,
        r_tx[H - 1][x] = 0;
    r_repaint();
}
static void r_newline(void) {
    r_cx = 0;
    if (++r_cy >= H) {
        r_scroll();
        r_cy = H - 1;
    }
}
static void r_out(int c) {
    if (c == '\n') {
        r_newline();
        return;
    }
    if (r_cx >= W)
        r_newline();
    r_cell(r_cx++, r_cy, c);
}
static void r_outs(const char *s) {
    if (s)
        for (; *s; s++)
            r_out((unsigned char)*s);
}
static void g_show(void);
static void r_feed(void);
/* the sound file part, set by SPIELEDATEI: only programs that play files carry the MP3 decoder */
static void (*r_sffeed)(void);
static void r_show(void) {
    r_check_size();
    if (r_gon)
        g_show();
    if (r_cursor)
        vx_sys(23, 10, r_cx < W ? r_cx : W - 1, r_cy);
    vx_show();
    r_lastshow = vx_ms();
}

/* ---------------------------------------------------------------- keys
   Collected while the program runs; INKEY$ takes them one by one. */
static int r_kq[64], r_kqh, r_kqt;
static void r_poll(void) {
    int k;
    while ((k = vx_key())) {
        if (k >= VK_MENU + 64)
            continue;
        int n = (r_kqh + 1) & 63;
        if (n != r_kqt) {
            r_kq[r_kqh] = k;
            r_kqh = n;
        }
    }
    r_feed();
}
static int r_key(void) {
    r_poll();
    if (r_kqh == r_kqt)
        return 0;
    int k = r_kq[r_kqt];
    r_kqt = (r_kqt + 1) & 63;
    return k;
}
static int r_busy(void); /* music or a sound file still plays: waiting must wake up for it */
/* waits for the next key; music keeps playing meanwhile */
static int r_waitkey(void) {
    int k;
    while (!(k = r_key())) {
        vx_wait(r_busy() ? 40 : -1);
        r_poll();
    }
    return k;
}
static void r_maybe_show(void) {
    if (vx_ms() - r_lastshow >= 25) {
        r_poll();
        if (!r_manual)
            r_show();
    }
}
/* every few thousand steps of a long calculation: keys, music and the window go on */
void bas_tick(void) {
    r_maybe_show();
}
static void r_wait(long ms) {
    r_show();
    long end = vx_ms() + ms;
    for (;;) {
        long now = vx_ms();
        if (now >= end)
            break;
        long w = end - now;
        if (r_busy() && w > 40)
            w = 40;
        vx_wait(w);
        r_poll();
    }
}
static const char *const r_key_en[] = {"UP", "DOWN", "LEFT", "RIGHT", "HOME", "END", "PGUP", "PGDN",
                                       "INS", "DEL", "ENTER", "ESC", "BACKSPACE", "TAB"};
static const char *const r_key_de[] = {"HOCH", "RUNTER", "LINKS", "RECHTS", "POS1", "ENDE", "BILDAUF",
                                       "BILDAB", "EINFG", "ENTF", "ENTER", "ESC", "RUECKTASTE", "TAB"};
static char *r_keyname(int k, int de) {
    char b[8];
    if (!k)
        return bas_dup("");
    if (k >= VK_F1 && k <= VK_F12) {
        b[0] = 'F';
        int n = k - VK_F1 + 1, i = 1;
        if (n >= 10)
            b[i++] = '1';
        b[i++] = (char)('0' + n % 10);
        b[i] = 0;
        return bas_dup(b);
    }
    if (k >= VK_UP && k <= VK_TAB)
        return bas_dup((de ? r_key_de : r_key_en)[k - VK_UP]);
    if (k >= VK_MENU && k < VK_MENU + 64) { /* an item of the program's menu: MENU1, MENU2 ... */
        int n = k - VK_MENU + 1, i = 4;
        r_cpy(b, "MENU", 4);
        if (n >= 10)
            b[i++] = (char)('0' + n / 10);
        b[i++] = (char)('0' + n % 10);
        b[i] = 0;
        return bas_dup(b);
    }
    b[0] = (char)k;
    b[1] = 0;
    return bas_dup(b);
}
/* held keys, by name: the scan codes of the keyboard */
static int r_scan(const char *s) {
    static const struct {
        const char *n;
        int c;
    } m[] = {{"LEFT", 0x4B}, {"LINKS", 0x4B}, {"RIGHT", 0x4D}, {"RECHTS", 0x4D}, {"UP", 0x48},
             {"HOCH", 0x48}, {"DOWN", 0x50}, {"RUNTER", 0x50}, {"SPACE", 0x39}, {"LEERTASTE", 0x39},
             {" ", 0x39}, {"ENTER", 0x1C}, {"SHIFT", 0x2A}, {"UMSCHALT", 0x2A}, {"CTRL", 0x1D},
             {"STRG", 0x1D}, {"ALT", 0x38}, {"TAB", 0x0F}, {0, 0}};
    char u[20];
    int k = 0;
    for (; s && s[k] && k < 19; k++)
        u[k] = (char)r_up((unsigned char)s[k]);
    u[k] = 0;
    for (int i = 0; m[i].n; i++)
        if (!r_cmp(m[i].n, u))
            return m[i].c;
    if (k == 1) {
        static const char row1[] = "QWERTYUIOP", row2[] = "ASDFGHJKL", row3[] = "ZXCVBNM";
        int c = u[0];
        if (c >= '1' && c <= '9')
            return 0x02 + c - '1';
        if (c == '0')
            return 0x0B;
        if (!bas_en && c == 'Z') /* the German keyboard: Z and Y change places */
            c = 'Y';
        else if (!bas_en && c == 'Y')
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

/* ---------------------------------------------------------------- start and end */
__attribute__((noreturn)) void bas_finish(int err) {
    if (err) {
        if (r_cx)
            r_newline();
        r_fgc = vx_rgb(255, 110, 130);
        r_bgc = 0;
        char b[240], ln[16];
        r_num(bas_lineno, ln);
        int k = 0;
        const char *pre = TR("Fehler in Zeile ", "Error in line ");
        for (const char *p = pre; *p; p++)
            b[k++] = *p;
        for (const char *p = ln; *p; p++)
            b[k++] = *p;
        b[k++] = ':';
        b[k++] = ' ';
        for (const char *p = r_err; *p && k < 230; p++)
            b[k++] = *p;
        b[k] = 0;
        r_outs(b);
        r_newline();
        if (bas_resfile[0]) { /* for Write: ERR line, a tab, the message */
            char r[240];
            k = 0;
            for (const char *p = "ERR "; *p; p++)
                r[k++] = *p;
            for (const char *p = ln; *p; p++)
                r[k++] = *p;
            r[k++] = '\t';
            for (const char *p = r_err; *p && k < 236; p++)
                r[k++] = *p;
            r[k++] = '\n';
            r[k] = 0;
            vx_write(bas_resfile, r, r_len(r));
        }
        vx_sys(23, 9, (long)TR(" Fehler - eine Taste schliesst ", " Error - a key closes "), 0);
    } else {
        if (bas_resfile[0])
            vx_write(bas_resfile, "END\n", 4);
        vx_sys(23, 9, (long)TR(" Ende - eine Taste schliesst ", " End - a key closes "), 0);
    }
    vx_sys(23, 10, -1, 0);
    r_kqh = r_kqt = 0;
    r_manual = 0;
    r_show();
    r_waitkey();
    vx_exit();
    for (;;)
        ;
}
/* the start of a program: the language, the window as it is */
void bas_init(int interp) {
    bas_interp = interp;
    bas_en = vx_english();
    if (!interp) /* a program of its own: at least the Info window in its menu */
        vx_menu("*Info");
    r_check_size();
    r_clear();
}

/* ---------------------------------------------------------------- PRINT and INPUT */
void bas_print_s(const char *s) {
    r_outs(s);
}
void bas_print_n(double x) {
    char b[40];
    r_num(x, b);
    r_outs(b);
}
void bas_print_tab(void) { /* to the next column of 14 */
    int z = (r_cx / 14 + 1) * 14;
    if (z >= W)
        r_newline();
    else
        while (r_cx < z)
            r_out(' ');
}
void bas_print_nl(void) {
    r_newline();
}
void bas_print_end(void) {
    r_maybe_show();
}
static int r_line_input(char *b, int max) {
    int n = 0;
    int was = r_cursor;
    r_cursor = 1;
    for (;;) {
        r_show();
        int k = r_waitkey();
        if (k == VK_ENTER)
            break;
        if (k == VK_BS && n) {
            n--;
            if (r_cx > 0)
                r_cx--;
            else if (r_cy > 0) {
                r_cy--;
                r_cx = W - 1;
            }
            r_cell(r_cx, r_cy, ' ');
            continue;
        }
        if (k >= 32 && k < 256 && k != 127 && n < max - 1) {
            b[n++] = (char)k;
            r_out(k);
        }
    }
    b[n] = 0;
    r_cursor = was;
    if (!was)
        vx_sys(23, 10, -1, 0);
    r_newline();
    return n;
}
/* INPUT: types has one letter per variable (n a number, s a text); the answer is split at commas
   when there are several. mode 0: "? ", 1: prompt and "? ", 2: the prompt alone */
static char r_in[256];
static int r_inpos[16], r_inend[16];
void bas_input(const char *prompt, int mode, const char *types) {
    if (mode)
        r_outs(prompt);
    if (mode != 2)
        r_outs("? ");
    int nv = (int)r_len(types);
    if (nv > 16)
        nv = 16;
    for (;;) {
        r_line_input(r_in, sizeof r_in);
        const char *p = r_in;
        int ok = 1;
        for (int i = 0; i < nv; i++) {
            const char *e = p;
            while (*e && !(*e == ',' && i < nv - 1))
                e++;
            r_inpos[i] = (int)(p - r_in);
            r_inend[i] = (int)(e - r_in);
            if (types[i] == 'n') {
                const char *q;
                bas_textnum(p, &q);
                while (q < e && *q == ' ')
                    q++;
                if (q == p || q != e) {
                    ok = 0;
                    break;
                }
            }
            p = *e ? e + 1 : e;
        }
        if (ok)
            return;
        r_outs(TR("Bitte eine Zahl eingeben: ", "Please enter a number: "));
    }
}
double bas_input_n(int i) {
    return bas_textnum(r_in + r_inpos[i], 0);
}
char *bas_input_s(int i) {
    return bas_dupn(r_in + r_inpos[i], (size_t)(r_inend[i] - r_inpos[i]));
}

/* ---------------------------------------------------------------- arrays */
typedef struct {
    int d1, d2, str;
    void *v; /* double, or char * */
} basarr;
static long r_count(basarr *a) {
    return (long)(a->d1 + 1) * (a->d2 + 1);
}
void bas_arrfree(basarr **ap) {
    basarr *a = *ap;
    if (!a)
        return;
    if (a->str)
        for (long i = 0; i < r_count(a); i++)
            bas_free(((char **)a->v)[i]);
    bas_free(a->v);
    bas_free(a);
    *ap = 0;
}
/* DIM: d2 = 0 for one dimension; again: the old one goes */
void bas_dim(basarr **ap, double d1, double d2, int str, const char *name) {
    if (d1 < 0 || d2 < 0 || (d1 + 1) * (d2 + 1) > 4000000)
        bas_fail("Feldgr\x94""sse nicht m\x94""glich", "Array size not possible", name);
    basarr *a = bas_alloc(sizeof *a);
    a->d1 = (int)d1, a->d2 = (int)d2, a->str = str;
    a->v = bas_alloc((size_t)r_count(a) * (str ? sizeof(char *) : sizeof(double)));
    bas_arrfree(ap);
    *ap = a;
}
/* the place of an element; filled without DIM: 0 to 10, like in other BASICs; read first: a typo */
void *bas_elem(basarr **ap, double i, double j, int two, int write, int str, const char *name) {
    if (!*ap) {
        if (!write)
            bas_fail("Unbekannte Funktion oder Feld", "Unknown function or array", name);
        bas_dim(ap, 10, two ? 10 : 0, str, name);
    }
    basarr *a = *ap;
    long x = (long)i, y = (long)j;
    if (x < 0 || x > a->d1 || y < 0 || y > a->d2 || (two && !a->d2 && y))
        bas_fail("Index ausserhalb des Feldes", "Index outside the array", name);
    long k = x * (a->d2 + 1) + y;
    return a->str ? (void *)&((char **)a->v)[k] : (void *)&((double *)a->v)[k];
}

/* ---------------------------------------------------------------- DATA, READ, RESTORE */
typedef struct {
    const char *s; /* the text (also of a number, as it was written) */
    double n;
    int isnum;
} basdata;
static const basdata *r_data;
static int r_ndata, r_dpos;
void bas_data(const basdata *d, int n) {
    r_data = d, r_ndata = n, r_dpos = 0;
}
static const basdata *r_next_data(void) {
    if (r_dpos >= r_ndata)
        bas_fail("Keine DATEN mehr", "Out of DATA", 0);
    return &r_data[r_dpos++];
}
double bas_read_n(void) {
    const basdata *d = r_next_data();
    if (!d->isnum)
        bas_fail("LIES: Zahl erwartet bei DATEN", "READ: number expected in DATA", d->s);
    return d->n;
}
char *bas_read_s(void) {
    return bas_dup(r_next_data()->s);
}
void bas_restore(int i) {
    r_dpos = i;
}

/* ---------------------------------------------------------------- the commands of the text screen */
static int r_colour(double v) {
    if (v < 0 || v > 255)
        bas_fail("Farbe 0 bis 255", "Colour 0 to 255", 0);
    return (int)v;
}
void bas_cls(void) {
    r_clear();
}
void bas_color(double f, double b) {
    r_fgc = r_colour(f);
    if (b != -1)
        r_bgc = r_colour(b);
}
void bas_locate(double x, double y) {
    r_check_size();
    r_cx = x < 1 ? 0 : x > W ? W - 1 : (int)x - 1;
    r_cy = y < 1 ? 0 : y > H ? H - 1 : (int)y - 1;
}
void bas_plot(double x, double y, const char *ch, double f, double b) {
    int c = ch && ch[0] ? (unsigned char)ch[0] : ' ';
    int sf = r_fgc, sb = r_bgc;
    if (f != -1)
        r_fgc = r_colour(f);
    if (b != -1)
        r_bgc = r_colour(b);
    r_check_size();
    r_cell((int)x - 1, (int)y - 1, c);
    r_fgc = sf, r_bgc = sb;
    r_maybe_show();
}
static void r_box(int x1, int y1, int x2, int y2, int fill, int ch) {
    if (x1 > x2) {
        int t = x1;
        x1 = x2, x2 = t;
    }
    if (y1 > y2) {
        int t = y1;
        y1 = y2, y2 = t;
    }
    if (x1 < -1000 || y1 < -1000 || x2 > 1000 || y2 > 1000)
        return;
    for (int y = y1; y <= y2; y++)
        for (int x = x1; x <= x2; x++) {
            int c = ch;
            if (!fill) {
                int top = y == y1, bot = y == y2, l = x == x1, r = x == x2;
                if (!(top || bot || l || r))
                    continue;
                c = (top && l) ? 0xDA : (top && r) ? 0xBF : (bot && l) ? 0xC0 : (bot && r) ? 0xD9 : (top || bot) ? 0xC4 : 0xB3;
            }
            r_cell(x - 1, y - 1, c);
        }
}
void bas_box(double x1, double y1, double x2, double y2) {
    r_check_size();
    r_box((int)x1, (int)y1, (int)x2, (int)y2, 0, ' ');
    r_maybe_show();
}
void bas_fill(double x1, double y1, double x2, double y2, const char *ch) {
    r_check_size();
    r_box((int)x1, (int)y1, (int)x2, (int)y2, 1, ch && ch[0] ? (unsigned char)ch[0] : ' ');
    r_maybe_show();
}
void bas_screen(double c, double r) {
    if (c < 20 || r < 5 || c > SW || r > SH)
        bas_fail("Fenster: 20 bis 240 Spalten, 5 bis 90 Zeilen", "Screen: 20 to 240 columns, 5 to 90 rows", 0);
    vx_sys(23, 12, (long)c, (long)r);
    r_check_size();
}
void bas_title(const char *s) {
    vx_title(s ? s : "");
}
void bas_icon(const char *s) { /* ICON, VERSION, AUTHOR: read when installing or compiling */
    (void)s;
}
void bas_cursor(int on) {
    r_cursor = on;
    if (!on)
        vx_sys(23, 10, -1, 0);
}
void bas_wait(double ms) {
    r_wait(ms < 0 ? 0 : (long)ms);
}
static char *r_to_utf8(const char *s);
/* MENUE "Spiel|>Neu|>Pause|Ton an/aus|*Info": the program's menu in the menu bar, as for C
   programs (sdk/violyx.h, vx_menu): items with > belong to the one above, * marks Info. Choosing
   an item gives the key "MENU1", "MENU2" ... (counted over the items that can be chosen). */
void bas_menu(const char *items) {
    char *u = r_to_utf8(items && items[0] ? items : "*Info");
    if (vx_sys(23, 23, 1, 0) == 0) /* Violyx 0.5.2 and newer: UTF-8, umlauts too */
        vx_menu(u);
    else
        vx_menu(items && items[0] ? items : "*Info");
    bas_free(u);
}
/* SHOW: the picture appears now, and from then on only at SHOW, WAIT and when waiting for keys,
   so a program that draws a whole picture first shows no half ones */
void bas_show(void) {
    r_manual = 1;
    r_poll();
    r_show();
}
static void r_tone(int hz, int ms, int vol, int wave) {
    /* one tone after the other, the program goes on meanwhile */
    long now = vx_ms(), at = r_sound_end > now ? r_sound_end : now;
    long delay = at - now;
    if (delay > 65000)
        delay = 65000;
    if (hz >= 20 && vol > 0)
        vx_tone(hz, ms, vol > 100 ? 100 : vol, wave, (int)delay);
    r_sound_end = at + ms;
}
void bas_sound(double hz, double ms, double vol, double wave) {
    if (hz < 0 || ms < 0 || ms > 60000 || wave < 0 || wave > 3)
        bas_fail("TON: Frequenz, L\x84""nge und Welle pr\x81""fen", "SOUND: check frequency, length and wave", 0);
    r_tone((int)hz, (int)ms, (int)vol, (int)wave);
}
void bas_beep(void) {
    r_tone(880, 120, 40, VX_SQUARE);
}
static void r_write(const char *f, const char *t, int append) {
    vx_stat_t s;
    long r;
    if (append && vx_stat(f ? f : "", &s) >= 0)
        r = vx_append(f, t ? t : "", r_len(t));
    else
        r = vx_write(f ? f : "", t ? t : "", r_len(t));
    if (r < 0)
        bas_fail("Datei nicht schreibbar", "File cannot be written", f);
}
void bas_save(const char *f, const char *t) {
    r_write(f, t, 0);
}
void bas_append(const char *f, const char *t) {
    r_write(f, t, 1);
}

/* ---------------------------------------------------------------- built-in functions */
double bas_f_abs(double x) {
    return x < 0 ? -x : x;
}
double bas_f_int(double x) {
    return r_fl(x);
}
double bas_f_sqr(double x) {
    if (x < 0)
        bas_fail("Wurzel aus einer negativen Zahl", "Square root of a negative number", 0);
    return sqrt(x);
}
double bas_f_sin(double x) {
    return sin(x);
}
double bas_f_cos(double x) {
    return cos(x);
}
double bas_f_tan(double x) {
    double c = cos(x);
    return c == 0 ? 1e300 : sin(x) / c;
}
double bas_f_atn(double x) {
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
double bas_f_log(double x) {
    if (x <= 0)
        bas_fail("LOG braucht eine Zahl \x81""ber 0", "LOG needs a number above 0", 0);
    return log(x);
}
double bas_f_exp(double x) {
    return exp(x);
}
double bas_f_sgn(double x) {
    return x > 0 ? 1 : x < 0 ? -1 : 0;
}
double bas_f_rnd(double x) {
    (void)x;
    return (double)vx_random(1 << 30) / (double)(1 << 30);
}
/* ZUFALL(6): 1 to 6, ZUFALL(10, 20): 10 to 20 */
double bas_f_random(double a, double b) {
    long lo = 1, hi = (long)a;
    if (b != BAS_NONE) /* given */
        lo = (long)a, hi = (long)b;
    if (hi < lo) {
        long t = lo;
        lo = hi, hi = t;
    }
    long n = hi - lo + 1;
    return (double)(lo + vx_random((int)(n > 0x7FFFFFFF || n < 1 ? 0x7FFFFFFF : n)));
}
double bas_f_round(double x, double d) {
    double s = 1;
    for (int i = 0; i < (int)d && i < 12; i++)
        s *= 10;
    return r_fl(x * s + .5) / s;
}
double bas_f_min(double a, double b) {
    return a < b ? a : b;
}
double bas_f_max(double a, double b) {
    return a > b ? a : b;
}
double bas_f_len(const char *s) {
    return (double)r_len(s);
}
static char *r_part(const char *s, long st, long n) {
    long l = (long)r_len(s);
    if (st < 0) {
        n += st;
        st = 0;
    }
    if (st > l)
        st = l;
    if (n < 0)
        n = 0;
    if (st + n > l)
        n = l - st;
    return bas_dupn(s ? s + st : "", (size_t)n);
}
char *bas_f_left(const char *s, double n) {
    return r_part(s, 0, (long)n);
}
char *bas_f_right(const char *s, double n) {
    return r_part(s, (long)r_len(s) - (long)n, (long)n);
}
char *bas_f_mid(const char *s, double a, double n) {
    return r_part(s, (long)a - 1, n < 0 ? (long)r_len(s) : (long)n);
}
char *bas_f_ucase(const char *s) {
    char *r = bas_dup(s);
    for (char *p = r; *p; p++) {
        unsigned c = (unsigned char)*p;
        *p = (char)r_up((int)c);
        if (c == 0x84)
            *p = (char)0x8E;
        if (c == 0x94)
            *p = (char)0x99;
        if (c == 0x81)
            *p = (char)0x9A;
    }
    return r;
}
char *bas_f_lcase(const char *s) {
    char *r = bas_dup(s);
    for (char *p = r; *p; p++) {
        unsigned c = (unsigned char)*p;
        if (c >= 'A' && c <= 'Z')
            *p = (char)(c + 32);
        if (c == 0x8E)
            *p = (char)0x84;
        if (c == 0x99)
            *p = (char)0x94;
        if (c == 0x9A)
            *p = (char)0x81;
    }
    return r;
}
char *bas_f_str(double x) {
    return bas_str(x);
}
double bas_f_val(const char *s) {
    return bas_textnum(s, 0);
}
char *bas_f_chr(double x) {
    char b[2] = {(char)(int)x, 0};
    return bas_dup(b);
}
double bas_f_asc(const char *s) {
    return s ? (unsigned char)s[0] : 0;
}
/* FINDE(text$, such$ [, ab]): position from 1, 0 = not there */
double bas_f_instr(const char *h, const char *n, double from) {
    long f = (long)from - 1, hl = (long)r_len(h), nl = (long)r_len(n);
    if (!h)
        h = "";
    if (!n)
        n = "";
    for (long i = f < 0 ? 0 : f; i + nl <= hl; i++) {
        long k = 0;
        while (k < nl && h[i + k] == n[k])
            k++;
        if (k == nl)
            return (double)(i + 1);
    }
    return 0;
}
char *bas_f_trim(const char *s) {
    if (!s)
        s = "";
    while (*s == ' ')
        s++;
    size_t l = r_len(s);
    while (l && s[l - 1] == ' ')
        l--;
    return bas_dupn(s, l);
}
static char *r_rep(double n, int c) {
    long k = (long)n;
    if (k < 0)
        k = 0;
    if (k > 100000)
        bas_fail("Zu lang", "Too long", 0);
    char *r = bas_alloc((size_t)k + 1);
    r_set(r, c, (size_t)k);
    r[k] = 0;
    return r;
}
char *bas_f_space(double n) {
    return r_rep(n, ' ');
}
/* REIHE$(n, "x"); a number as the second value is the code of the character */
char *bas_f_string(double n, const char *c) {
    return r_rep(n, c && c[0] ? (unsigned char)c[0] : ' ');
}
char *bas_f_inkey(void) {
    r_maybe_show();
    return r_keyname(r_key(), 0);
}
char *bas_f_taste(void) {
    r_maybe_show();
    return r_keyname(r_key(), 1);
}
char *bas_f_waitkey(void) {
    r_show();
    return r_keyname(r_waitkey(), 0);
}
char *bas_f_wartetaste(void) {
    r_show();
    return r_keyname(r_waitkey(), 1);
}
double bas_f_keydown(const char *s) {
    int sc = r_scan(s);
    if (sc < 0)
        bas_fail("Unbekannte Taste", "Unknown key", s);
    r_maybe_show();
    return vx_held(sc) ? 1 : 0;
}
double bas_f_timer(void) {
    return (double)vx_ms() / 1000.0;
}
static void r_two(char *o, int v) {
    o[0] = (char)('0' + v / 10 % 10), o[1] = (char)('0' + v % 10);
}
char *bas_f_time(void) {
    char b[12];
    long t = (long)vx_time() % 86400;
    r_two(b, (int)(t / 3600)), b[2] = ':', r_two(b + 3, (int)(t / 60 % 60)), b[5] = ':';
    r_two(b + 6, (int)(t % 60)), b[8] = 0;
    return bas_dup(b);
}
static char *r_date(int de) {
    long d = (long)vx_time() / 86400;
    long z = d + 719468, era = (z >= 0 ? z : z - 146096) / 146097;
    long doe = z - era * 146097, yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    long yy = yoe + era * 400, doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
    int dd = (int)(doy - (153 * mp + 2) / 5 + 1), m = (int)(mp < 10 ? mp + 3 : mp - 9);
    int y = (int)(yy + (m <= 2));
    char b[12];
    if (de) {
        r_two(b, dd), b[2] = '.', r_two(b + 3, m), b[5] = '.';
        r_two(b + 6, y / 100), r_two(b + 8, y % 100), b[10] = 0;
    } else {
        r_two(b, y / 100), r_two(b + 2, y % 100), b[4] = '-', r_two(b + 5, m), b[7] = '-';
        r_two(b + 8, dd), b[10] = 0;
    }
    return bas_dup(b);
}
char *bas_f_date(void) {
    return r_date(0);
}
char *bas_f_datum(void) {
    return r_date(1);
}
double bas_f_cols(void) {
    r_check_size();
    return W;
}
double bas_f_rows(void) {
    r_check_size();
    return H;
}
/* a whole file: up to 4 MB, as text (the CR of other systems goes) */
static char *r_load(const char *f, int text, long *len) {
    vx_stat_t s;
    if (!f || vx_stat(f, &s) < 0 || s.dir)
        bas_fail("Datei nicht gefunden", "File not found", f);
    if (s.size > (text ? (1 << 22) : (64 << 20)))
        bas_fail(text ? "Datei zu gross (max. 4 MB)" : "Datei zu gross (max. 64 MB)",
                 text ? "File too big (4 MB max)" : "File too big (64 MB max)", f);
    char *r = bas_alloc((size_t)s.size + 1);
    long n = vx_read(f, r, (size_t)s.size);
    if (n < 0)
        bas_fail("Datei nicht lesbar", "File cannot be read", f);
    if (text) {
        long o = 0;
        for (long i = 0; i < n; i++)
            if (r[i] && r[i] != '\r')
                r[o++] = r[i];
        n = o;
    }
    r[n] = 0;
    if (len)
        *len = n;
    return r;
}
char *bas_f_load(const char *f) {
    return r_load(f, 1, 0);
}
double bas_f_exists(const char *f) {
    vx_stat_t s;
    return f && vx_stat(f, &s) >= 0 ? 1 : 0;
}
double bas_f_rgb(double r, double g, double b) {
    return vx_rgb((int)r, (int)g, (int)b);
}
double bas_f_pi(void) {
    return 3.14159265358979323846;
}
/* SPRACHE$: the language of Violyx, "DE" or "EN", for programs in both languages */
char *bas_f_language(void) {
    return bas_dup(bas_en ? "EN" : "DE");
}
double bas_f_posx(void) {
    return r_cx + 1;
}
double bas_f_posy(void) {
    return r_cy + 1;
}
/* the lines of a text, as from LADE$ */
static char *r_lines(const char *s, long want, long *count) {
    long n = 0;
    if (!s)
        s = "";
    const char *ls = s;
    for (const char *p = s;; p++) {
        if (*p == '\n' || !*p) {
            if (*p || p > ls) {
                n++;
                if (n == want)
                    return bas_dupn(ls, (size_t)(p - ls));
            }
            if (!*p)
                break;
            ls = p + 1;
        }
    }
    *count = n;
    return 0;
}
double bas_f_lines(const char *s) {
    long n;
    r_lines(s, -1, &n);
    return (double)n;
}
char *bas_f_line(const char *s, double i) {
    long n;
    char *r = r_lines(s, (long)i, &n);
    return r ? r : bas_dup("");
}

/* ---------------------------------------------------------------- pixel graphics
   Every cell of the window shows a block of 4 x 8 pixels of the picture: 80 x 25 cells are 320 x
   200 pixels. Pixels count from 0, 0 at the top left; colours are those of COLOR (0 to 255). A
   cell that text was written into shows the text until CLS. */
static unsigned char *g_px, *g_out; /* the picture, and the picture with the sprites on it */
static int g_w, g_h, g_dirty;
typedef struct {
    int w, h;
    unsigned char *px, *mask; /* mask 0: transparent */
} r_img;
#define NIMG 64
static r_img g_img[NIMG];
typedef struct {
    int on, x, y, img;
} r_spr;
static r_spr g_spr[NIMG];
static void g_resize(int w, int h) {
    if (w > 960)
        w = 960;
    if (h > 720)
        h = 720;
    unsigned char *n = bas_alloc((size_t)w * h), *o = bas_alloc((size_t)w * h);
    r_set(n, r_bgc, (size_t)w * h);
    for (int y = 0; y < h && y < g_h; y++)
        for (int x = 0; x < w && x < g_w; x++)
            n[y * w + x] = g_px[y * g_w + x];
    bas_free(g_px);
    bas_free(g_out);
    g_px = n, g_out = o, g_w = w, g_h = h;
    g_dirty = 1;
}
static void g_clear(int c) {
    if (g_px)
        r_set(g_px, c, (size_t)g_w * g_h);
    g_dirty = 1;
}
/* the cells without text show their block of the picture */
static void g_cells(void) {
    for (int y = 0; y < H && y < SH; y++)
        for (int x = 0; x < W && x < SW; x++)
            if (!r_tx[y][x])
                vx_pixcell(x, y, x, y);
}
static int g_anyspr(void) {
    for (int i = 0; i < NIMG; i++)
        if (g_spr[i].on)
            return 1;
    return 0;
}
static void g_blit(unsigned char *dst, const r_img *m, int x0, int y0) {
    for (int y = 0; y < m->h; y++) {
        int yy = y0 + y;
        if (yy < 0 || yy >= g_h)
            continue;
        for (int x = 0; x < m->w; x++) {
            int xx = x0 + x;
            if (xx >= 0 && xx < g_w && m->mask[y * m->w + x])
                dst[yy * g_w + xx] = m->px[y * m->w + x];
        }
    }
}
static void g_show(void) {
    if (!g_dirty || !g_px)
        return;
    const unsigned char *p = g_px;
    if (g_anyspr()) { /* the sprites lie on a copy: the picture under them stays */
        r_cpy(g_out, g_px, (size_t)g_w * g_h);
        for (int i = 0; i < NIMG; i++)
            if (g_spr[i].on && g_img[g_spr[i].img].px)
                g_blit(g_out, &g_img[g_spr[i].img], g_spr[i].x, g_spr[i].y);
        p = g_out;
    }
    vx_image(p, g_w, g_h);
    g_cells();
    g_dirty = 0;
}
/* GRAFIK [AN|AUS]: the window becomes a picture, or text again */
void bas_graphics(int on) {
    r_check_size();
    if (on) {
        if (!g_px || g_w != W * 4 || g_h != H * 8)
            g_resize(W * 4, H * 8);
        g_clear(r_bgc);
        for (int y = 0; y < SH; y++)
            for (int x = 0; x < SW; x++)
                r_tx[y][x] = 0;
        r_gon = 1;
        g_cells();
    } else {
        r_gon = 0;
        for (int y = 0; y < SH; y++)
            for (int x = 0; x < SW; x++)
                r_tx[y][x] = 0;
    }
    r_repaint();
    r_maybe_show();
}
static void g_need(void) { /* the first drawing turns the picture on */
    if (!r_gon)
        bas_graphics(1);
}
static int g_col(double c) {
    return c == -1 ? r_fgc : r_colour(c);
}
static void g_pset(int x, int y, int c) {
    if (x >= 0 && y >= 0 && x < g_w && y < g_h)
        g_px[y * g_w + x] = (unsigned char)c;
}
static void g_hline(int x1, int x2, int y, int c) {
    if (y < 0 || y >= g_h)
        return;
    if (x1 > x2) {
        int t = x1;
        x1 = x2, x2 = t;
    }
    if (x1 < 0)
        x1 = 0;
    if (x2 >= g_w)
        x2 = g_w - 1;
    for (int x = x1; x <= x2; x++)
        g_px[y * g_w + x] = (unsigned char)c;
}
static int g_clip(double v) { /* far outside stays far outside, without overflowing */
    return v < -100000 ? -100000 : v > 100000 ? 100000 : (int)r_fl(v);
}
static void g_line(int x1, int y1, int x2, int y2, int c) {
    int dx = x2 > x1 ? x2 - x1 : x1 - x2, sx = x1 < x2 ? 1 : -1;
    int dy = y2 > y1 ? y1 - y2 : y2 - y1, sy = y1 < y2 ? 1 : -1;
    int e = dx + dy;
    for (int n = 0; n < 300000; n++) {
        g_pset(x1, y1, c);
        if (x1 == x2 && y1 == y2)
            break;
        int e2 = 2 * e;
        if (e2 >= dy)
            e += dy, x1 += sx;
        if (e2 <= dx)
            e += dx, y1 += sy;
    }
}
/* after drawing: the picture has changed. The clock is asked only every 256 drawings (it is a
   system call), so a picture of thousands of PUNKT stays fast; WARTE, ZEIGE and the keys show it */
static void g_done(void) {
    static unsigned n;
    g_dirty = 1;
    if (!(++n & 255))
        r_maybe_show();
}
void bas_pset(double x, double y, double c) {
    g_need();
    g_pset(g_clip(x), g_clip(y), g_col(c));
    g_done();
}
void bas_line(double x1, double y1, double x2, double y2, double c) {
    g_need();
    g_line(g_clip(x1), g_clip(y1), g_clip(x2), g_clip(y2), g_col(c));
    g_done();
}
void bas_rect(double x1, double y1, double x2, double y2, double c, double fill) {
    g_need();
    int a = g_clip(x1), b = g_clip(y1), e = g_clip(x2), d = g_clip(y2), k = g_col(c);
    if (a > e) {
        int t = a;
        a = e, e = t;
    }
    if (b > d) {
        int t = b;
        b = d, d = t;
    }
    if (fill != 0) {
        for (int y = b < 0 ? 0 : b; y <= d && y < g_h; y++)
            g_hline(a, e, y, k);
    } else {
        g_hline(a, e, b, k);
        g_hline(a, e, d, k);
        g_line(a, b, a, d, k);
        g_line(e, b, e, d, k);
    }
    g_done();
}
/* an ellipse row by row: filled the whole width, else the edge from the row above or below */
static int g_half(int rx, int ry, int dy) {
    if (dy > ry)
        return -1;
    double f = 1 - (double)dy * dy / ((double)ry * ry);
    return (int)(rx * sqrt(f < 0 ? 0 : f) + .5);
}
static void g_ellipse(int cx, int cy, int rx, int ry, int c, int fill) {
    if (rx < 0)
        rx = -rx;
    if (ry < 0)
        ry = -ry;
    if (rx > 20000 || ry > 20000)
        return;
    if (!ry) {
        g_hline(cx - rx, cx + rx, cy, c);
        return;
    }
    for (int dy = 0; dy <= ry; dy++) {
        int hw = g_half(rx, ry, dy);
        if (fill) {
            g_hline(cx - hw, cx + hw, cy - dy, c);
            if (dy)
                g_hline(cx - hw, cx + hw, cy + dy, c);
            continue;
        }
        int out = g_half(rx, ry, dy + 1); /* the next row away from the middle is narrower */
        int lo = out < 0 ? -hw : out + 1 < hw ? out + 1 : hw;
        for (int s = -1; s <= 1; s += 2) {
            if (s == 1 && !dy)
                break;
            int y = cy + s * dy;
            if (lo <= -hw)
                g_hline(cx - hw, cx + hw, y, c);
            else {
                g_hline(cx + lo, cx + hw, y, c);
                g_hline(cx - hw, cx - lo, y, c);
            }
        }
    }
}
void bas_circle(double x, double y, double r, double c, double fill) {
    g_need();
    g_ellipse(g_clip(x), g_clip(y), g_clip(r), g_clip(r), g_col(c), fill != 0);
    g_done();
}
void bas_ellipse(double x, double y, double rx, double ry, double c, double fill) {
    g_need();
    g_ellipse(g_clip(x), g_clip(y), g_clip(rx), g_clip(ry), g_col(c), fill != 0);
    g_done();
}
void bas_triangle(double x1, double y1, double x2, double y2, double x3, double y3, double c, double fill) {
    g_need();
    int k = g_col(c);
    int ax = g_clip(x1), ay = g_clip(y1), bx = g_clip(x2), by = g_clip(y2), cx = g_clip(x3), cy = g_clip(y3);
    if (fill != 0) { /* row by row between the edges, sorted from the top */
        if (ay > by) {
            int t = ax; ax = bx; bx = t; t = ay; ay = by; by = t;
        }
        if (ay > cy) {
            int t = ax; ax = cx; cx = t; t = ay; ay = cy; cy = t;
        }
        if (by > cy) {
            int t = bx; bx = cx; cx = t; t = by; by = cy; cy = t;
        }
        for (int y = ay < 0 ? 0 : ay; y <= cy && y < g_h; y++) {
            double xl = cy == ay ? ax : ax + (double)(cx - ax) * (y - ay) / (cy - ay);
            double xr;
            if (y < by)
                xr = by == ay ? bx : ax + (double)(bx - ax) * (y - ay) / (by - ay);
            else
                xr = cy == by ? bx : bx + (double)(cx - bx) * (y - by) / (cy - by);
            g_hline((int)(xl + (xl < 0 ? -.5 : .5)), (int)(xr + (xr < 0 ? -.5 : .5)), y, k);
        }
    }
    g_line(ax, ay, bx, by, k);
    g_line(bx, by, cx, cy, k);
    g_line(cx, cy, ax, ay, k);
    g_done();
}
/* MALE x, y: the area of the colour at x, y gets the new one (row by row, with a list of places) */
void bas_paint(double fx, double fy, double c) {
    g_need();
    int x0 = g_clip(fx), y0 = g_clip(fy), k = g_col(c);
    if (x0 < 0 || y0 < 0 || x0 >= g_w || y0 >= g_h)
        return;
    int old = g_px[y0 * g_w + x0];
    if (old == k)
        return;
    int cap = 4096, n = 0;
    int *st = bas_alloc(sizeof(int) * 2 * (size_t)cap);
    st[n * 2] = x0, st[n * 2 + 1] = y0, n++;
    while (n) {
        n--;
        int x = st[n * 2], y = st[n * 2 + 1];
        if (g_px[y * g_w + x] != old)
            continue;
        int l = x, r = x;
        while (l > 0 && g_px[y * g_w + l - 1] == old)
            l--;
        while (r < g_w - 1 && g_px[y * g_w + r + 1] == old)
            r++;
        for (int i = l; i <= r; i++)
            g_px[y * g_w + i] = (unsigned char)k;
        for (int d = -1; d <= 1; d += 2) {
            int yy = y + d;
            if (yy < 0 || yy >= g_h)
                continue;
            for (int i = l; i <= r; i++) {
                if (g_px[yy * g_w + i] != old || (i > l && g_px[yy * g_w + i - 1] == old))
                    continue; /* one place per run of the old colour */
                if (n == cap) {
                    int *b = bas_alloc(sizeof(int) * 4 * (size_t)cap);
                    r_cpy(b, st, sizeof(int) * 2 * (size_t)cap);
                    bas_free(st);
                    st = b;
                    cap *= 2;
                }
                st[n * 2] = i, st[n * 2 + 1] = yy, n++;
            }
        }
    }
    bas_free(st);
    g_done();
}
double bas_f_point(double x, double y) {
    g_need();
    int a = g_clip(x), b = g_clip(y);
    if (a < 0 || b < 0 || a >= g_w || b >= g_h)
        return -1;
    return g_px[b * g_w + a];
}
double bas_f_width(void) {
    r_check_size();
    return W * 4;
}
double bas_f_height(void) {
    r_check_size();
    return H * 8;
}

/* ---------------------------------------------------------------- pictures and sprites */
#define VXI_MALLOC(n) bas_alloc(n)
#define VXI_FREE(p)   bas_free(p)
#include "vximage.h"
static int r_imgno(double n) {
    if (n < 0 || n >= NIMG || n != (int)n)
        bas_fail("Bildnummer 0 bis 63", "Picture number 0 to 63", 0);
    return (int)n;
}
static r_img *r_imgof(double n) {
    r_img *m = &g_img[r_imgno(n)];
    if (!m->px) {
        char b[8];
        r_num(n, b);
        bas_fail("Dieses Bild gibt es nicht", "There is no such picture", b);
    }
    return m;
}
static void r_imgfree(r_img *m) {
    bas_free(m->px);
    bas_free(m->mask);
    m->px = m->mask = 0;
}
/* LADEBILD n, "bild.png": PNG, JPEG, GIF or BMP; transparent stays transparent */
void bas_loadimage(double n, const char *f) {
    r_img *m = &g_img[r_imgno(n)];
    long len;
    char *d = r_load(f, 0, &len);
    int w, h;
    if (!vxi_info((const uint8_t *)d, (size_t)len, &w, &h) || w > 960 || h > 720) {
        bas_free(d);
        bas_fail("Kein brauchbares Bild (PNG, JPEG, GIF, BMP bis 960 x 720)",
                 "Not a usable picture (PNG, JPEG, GIF, BMP up to 960 x 720)", f);
    }
    uint8_t *rgba = vxi_load((const uint8_t *)d, (size_t)len, &w, &h, 0);
    bas_free(d);
    if (!rgba)
        bas_fail("Bild nicht lesbar", "Picture cannot be read", f);
    r_imgfree(m);
    m->w = w, m->h = h;
    m->px = bas_alloc((size_t)w * h);
    m->mask = bas_alloc((size_t)w * h);
    for (long i = 0; i < (long)w * h; i++) {
        const uint8_t *p = rgba + i * 4;
        m->mask[i] = p[3] >= 128;
        m->px[i] = vx_rgb(p[0], p[1], p[2]);
    }
    vxi_free(rgba);
}
/* NIMMBILD n, x1, y1, x2, y2: a part of the picture becomes picture n; colour 0 is transparent */
void bas_getimage(double n, double x1, double y1, double x2, double y2) {
    g_need();
    r_img *m = &g_img[r_imgno(n)];
    int a = g_clip(x1), b = g_clip(y1), e = g_clip(x2), d = g_clip(y2);
    if (a > e) {
        int t = a;
        a = e, e = t;
    }
    if (b > d) {
        int t = b;
        b = d, d = t;
    }
    if (a < 0 || b < 0 || e >= g_w || d >= g_h)
        bas_fail("NIMMBILD: ausserhalb der Grafik", "GETIMAGE: outside the picture", 0);
    r_imgfree(m);
    m->w = e - a + 1, m->h = d - b + 1;
    m->px = bas_alloc((size_t)m->w * m->h);
    m->mask = bas_alloc((size_t)m->w * m->h);
    for (int y = 0; y < m->h; y++)
        for (int x = 0; x < m->w; x++) {
            int c = g_px[(b + y) * g_w + a + x];
            m->px[y * m->w + x] = (unsigned char)c;
            m->mask[y * m->w + x] = c != 0;
        }
}
void bas_drawimage(double n, double x, double y) {
    g_need();
    g_blit(g_px, r_imgof(n), g_clip(x), g_clip(y));
    g_done();
}
double bas_f_imagewidth(double n) {
    return r_imgof(n)->w;
}
double bas_f_imageheight(double n) {
    return r_imgof(n)->h;
}
/* FIGUR n, x, y [, Bild]: a sprite over the picture (the picture under it stays) */
void bas_sprite(double n, double x, double y, double img) {
    g_need();
    int i = r_imgno(n), k = img == -1 ? i : r_imgno(img);
    r_imgof(k);
    g_spr[i].on = 1, g_spr[i].x = g_clip(x), g_spr[i].y = g_clip(y), g_spr[i].img = k;
    g_done();
}
void bas_spriteoff(double n) {
    g_spr[r_imgno(n)].on = 0;
    g_done();
}
/* TRIFFT(a, b): 1 when two sprites touch, pixel by pixel */
double bas_f_hit(double na, double nb) {
    r_spr *a = &g_spr[r_imgno(na)], *b = &g_spr[r_imgno(nb)];
    if (!a->on || !b->on || a == b)
        return 0;
    r_img *ma = &g_img[a->img], *mb = &g_img[b->img];
    int x1 = a->x > b->x ? a->x : b->x, y1 = a->y > b->y ? a->y : b->y;
    int x2 = a->x + ma->w < b->x + mb->w ? a->x + ma->w : b->x + mb->w;
    int y2 = a->y + ma->h < b->y + mb->h ? a->y + ma->h : b->y + mb->h;
    for (int y = y1; y < y2; y++)
        for (int x = x1; x < x2; x++)
            if (ma->mask[(y - a->y) * ma->w + x - a->x] && mb->mask[(y - b->y) * mb->w + x - b->x])
                return 1;
    return 0;
}

/* ---------------------------------------------------------------- music
   SPIELE "T120 O4 L4 C D E F G2": notes as letters (H is B, German), # or + sharp, - flat, a
   length after them (1 2 4 8 16 32, dots make them longer), R or P a rest, O octave, < and >
   an octave down and up, L the length of notes without one, T tempo (quarters a minute), V
   volume 0-100, W wave (0 square, 1 triangle, 2 saw, 3 noise). Up to four voices at once; the
   program goes on while they play. The notes go to the tones of the system shortly before their
   time, so there is never more waiting than a few hundred milliseconds. */
typedef struct {
    long at;
    int hz, ms, vol, wave;
} r_note;
static r_note *m_q;
static int m_n, m_cap;
static long m_vt[4], m_end;
static void m_add(long at, int hz, int ms, int vol, int wave) {
    if (m_n == m_cap) {
        int nc = m_cap ? m_cap * 2 : 256;
        r_note *q = bas_alloc(sizeof *q * (size_t)nc);
        if (m_n)
            r_cpy(q, m_q, sizeof *q * (size_t)m_n);
        bas_free(m_q);
        m_q = q, m_cap = nc;
    }
    m_q[m_n++] = (r_note){at, hz, ms, vol, wave};
}
static int m_num(const char **pp, int def) {
    const char *p = *pp;
    if (*p < '0' || *p > '9')
        return def;
    int v = 0;
    while (*p >= '0' && *p <= '9' && v < 100000)
        v = v * 10 + (*p++ - '0');
    *pp = p;
    return v;
}
static void m_voice(const char *s, int v) {
    static const int semi[7] = {9, 11, 0, 2, 4, 5, 7}; /* A B C D E F G */
    long now = vx_ms();
    long t = m_vt[v] > now ? m_vt[v] : now + 30;
    int oct = 4, len = 4, tempo = 120, vol = 40, wave = 0;
    const char *p = s ? s : "";
    while (*p) {
        int c = r_up((unsigned char)*p++);
        if (c == ' ' || c == '|' || c == ',' || c == '\t')
            continue;
        if (c == 'T' || c == 'L' || c == 'O' || c == 'V' || c == 'W') {
            int n = m_num(&p, -1);
            if (n < 0 || (c == 'T' && (n < 20 || n > 600)) || (c == 'L' && (n < 1 || n > 64)) ||
                (c == 'O' && n > 8) || (c == 'V' && n > 100) || (c == 'W' && n > 3))
                bas_fail("SPIELE: Wert fehlt oder passt nicht bei", "PLAY: value missing or wrong after",
                         c == 'T' ? "T" : c == 'L' ? "L" : c == 'O' ? "O" : c == 'V' ? "V" : "W");
            if (c == 'T')
                tempo = n;
            else if (c == 'L')
                len = n;
            else if (c == 'O')
                oct = n;
            else if (c == 'V')
                vol = n;
            else
                wave = n;
            continue;
        }
        if (c == '<' || c == '>') {
            oct += c == '>' ? 1 : -1;
            if (oct < 0)
                oct = 0;
            if (oct > 8)
                oct = 8;
            continue;
        }
        int note = -1;
        if ((c >= 'A' && c <= 'G') || c == 'H')
            note = c == 'H' ? 11 : semi[c - 'A'];
        else if (c != 'R' && c != 'P') {
            char x[2] = {(char)c, 0};
            bas_fail("SPIELE: unbekanntes Zeichen", "PLAY: unknown character", x);
        }
        if (note >= 0) {
            if (*p == '#' || *p == '+')
                note++, p++;
            else if (*p == '-')
                note--, p++;
        }
        int l = m_num(&p, len);
        if (l < 1 || l > 64)
            l = len;
        long ms = 240000L / ((long)tempo * l), add = ms;
        while (*p == '.') {
            add /= 2;
            ms += add;
            p++;
        }
        if (note >= 0) {
            int midi = 12 * (oct + 1) + note;
            int hz = (int)(440.0 * exp((midi - 69) * 0.05776226504666211) + .5); /* 2^(1/12) */
            int play = (int)(ms * 7 / 8);
            m_add(t, hz, play < 10 ? 10 : play, vol, wave);
        }
        t += ms;
    }
    m_vt[v] = t;
    if (t > m_end)
        m_end = t;
}
void bas_play(const char *a, const char *b, const char *c, const char *d) {
    const char *v[4] = {a, b, c, d};
    for (int i = 0; i < 4; i++)
        if (v[i] || i == 0)
            m_voice(v[i], i);
    r_feed();
}

/* ---------------------------------------------------------------- sound files
   SPIELEDATEI "lied.mp3": WAV (8 or 16 bit) and MP3, in the background like the music. They go
   through the sound stream of the program at 48 kHz in stereo. */
#include "vxmp3.h"
static struct {
    int on, mp3, ch, bits, rate;
    unsigned char *d;
    long n, pos, end;
    vxm_dec md;
    short pcm[VXM_MAX_SAMPLES];
    int pn, pp; /* frames in pcm, the next one */
    unsigned long frac, step;
    int cur[2], nxt[2];
} *sf;
static int sf_frame(int *o) { /* the next frame of the file, 0 at its end */
    if (!sf->mp3) {
        int fb = sf->ch * (sf->bits / 8);
        if (sf->pos + fb > sf->end)
            return 0;
        for (int c = 0; c < 2; c++) {
            const unsigned char *p = sf->d + sf->pos + (c < sf->ch ? c : 0) * (sf->bits / 8);
            o[c] = sf->bits == 8 ? (p[0] - 128) << 8 : (short)(p[0] | p[1] << 8);
        }
        sf->pos += fb;
        return 1;
    }
    while (sf->pp >= sf->pn) {
        if (sf->pos >= sf->n)
            return 0;
        vxm_info inf;
        long left = sf->n - sf->pos;
        int k = vxm_decode(&sf->md, sf->d + sf->pos, (int)(left > 1 << 20 ? 1 << 20 : left), sf->pcm, &inf);
        if (!inf.frame_bytes)
            return 0;
        sf->pos += inf.frame_bytes;
        if (k > 0) {
            sf->ch = inf.channels;
            if (inf.hz != sf->rate && inf.hz > 0) {
                sf->rate = inf.hz;
                sf->step = (unsigned long)(((unsigned long long)inf.hz << 32) / 48000);
            }
            sf->pn = k, sf->pp = 0;
        }
    }
    for (int c = 0; c < 2; c++)
        o[c] = sf->pcm[sf->pp * sf->ch + (c < sf->ch ? c : 0)];
    sf->pp++;
    return 1;
}
static void sf_stop(void) {
    if (!sf)
        return;
    bas_free(sf->d);
    sf->d = 0;
    sf->on = 0;
}
static void sf_feed(void) {
    static short out[2048 * 2];
    long room = vx_sys(22, 0, 0, 0);
    while (sf->on && room > 0) {
        int n = 0;
        while (n < 2048 && n < room) { /* from the rate of the file to 48 kHz, in between linearly */
            double f = (double)(sf->frac & 0xFFFFFFFFu) / 4294967296.0;
            for (int c = 0; c < 2; c++)
                out[n * 2 + c] = (short)(sf->cur[c] + (sf->nxt[c] - sf->cur[c]) * f);
            n++;
            sf->frac += sf->step;
            int stop = 0;
            while (sf->frac >> 32) {
                sf->frac -= 1ul << 32;
                sf->cur[0] = sf->nxt[0], sf->cur[1] = sf->nxt[1];
                if (!sf_frame(sf->nxt)) {
                    stop = 1;
                    break;
                }
            }
            if (stop) {
                sf_stop();
                break;
            }
        }
        if (n)
            vx_sys(22, (long)out, n, 0);
        room -= n;
    }
}
void bas_playfile(const char *f) {
    r_sffeed = sf_feed;
    if (!sf)
        sf = bas_alloc(sizeof *sf);
    sf_stop();
    long len;
    unsigned char *d = (unsigned char *)r_load(f, 0, &len);
    r_set(sf, 0, sizeof *sf);
    sf->d = d, sf->n = len;
    if (len > 44 && d[0] == 'R' && d[1] == 'I' && d[2] == 'F' && d[3] == 'F' && d[8] == 'W') {
        /* WAV: the chunks "fmt " and "data" */
        long p = 12;
        int fmt = 0;
        while (p + 8 <= len) {
            long sz = d[p + 4] | d[p + 5] << 8 | d[p + 6] << 16 | (long)d[p + 7] << 24;
            if (d[p] == 'f' && d[p + 1] == 'm' && d[p + 2] == 't' && sz >= 16) {
                fmt = d[p + 8] | d[p + 9] << 8;
                sf->ch = d[p + 10] | d[p + 11] << 8;
                sf->rate = (int)(d[p + 12] | d[p + 13] << 8 | d[p + 14] << 16 | (long)d[p + 15] << 24);
                sf->bits = d[p + 22] | d[p + 23] << 8;
            } else if (d[p] == 'd' && d[p + 1] == 'a' && d[p + 2] == 't' && d[p + 3] == 'a') {
                sf->pos = p + 8;
                sf->end = p + 8 + sz > len || sz < 0 ? len : p + 8 + sz;
                break;
            }
            p += 8 + sz + (sz & 1);
        }
        if (fmt != 1 || (sf->bits != 8 && sf->bits != 16) || sf->ch < 1 || sf->ch > 2 || sf->rate < 4000 ||
            sf->rate > 192000 || !sf->pos) {
            sf_stop();
            bas_fail("WAV: nur PCM mit 8 oder 16 Bit", "WAV: PCM with 8 or 16 bits only", f);
        }
        sf->step = (unsigned long)(((unsigned long long)sf->rate << 32) / 48000);
    } else {
        sf->mp3 = 1;
        vxm_init(&sf->md);
        sf->rate = 0, sf->step = 1ul << 32;
    }
    sf->on = 1;
    if (!sf_frame(sf->cur) || !sf_frame(sf->nxt)) {
        sf_stop();
        bas_fail("Keine Kl\x84nge in der Datei (WAV oder MP3)", "No sound in the file (WAV or MP3)", f);
    }
    sf_feed();
}
void bas_stopsound(void) {
    m_n = 0;
    for (int i = 0; i < 4; i++)
        m_vt[i] = 0;
    m_end = 0;
    sf_stop();
}
static int r_busy(void) {
    return m_n > 0 || (sf && sf->on);
}
/* the notes of the next moments to the system, the sound file onward */
static void r_feed(void) {
    if (m_n) {
        long now = vx_ms();
        int k = 0;
        for (int i = 0; i < m_n; i++) {
            r_note *q = &m_q[i];
            if (q->at <= now + 250) {
                long d = q->at - now;
                vx_tone(q->hz, q->ms, q->vol, q->wave, d > 0 ? (int)d : 0);
            } else
                m_q[k++] = *q;
        }
        m_n = k;
    }
    if (sf && sf->on && r_sffeed)
        r_sffeed();
}
double bas_f_playing(void) {
    r_feed();
    return r_busy() || m_end > vx_ms() || r_sound_end > vx_ms();
}

/* ---------------------------------------------------------------- the internet
   HOLE$("https://...") and SENDE$(url, text): the answer of a web server as text (UTF-8 becomes
   CP437, the characters of Violyx). Redirects are followed. NETZSTATUS gives the HTTP status of
   the last request (200 = fine, 0 = no connection), NETZFEHLER$ what went wrong. HTTPS needs
   Mbed TLS (BAS_HTTPS); plain HTTP comes from the kernel's TCP alone. */
static int r_nstatus;
static char r_nerr[100];
static const unsigned short r_cp437[128] = {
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
static int r_437(unsigned u) {
    if (u < 128)
        return (int)u;
    for (int k = 0; k < 128; k++)
        if (r_cp437[k] == u)
            return 128 + k;
    return '?';
}
/* text in UTF-8 becomes CP437 in place (text that is not UTF-8 stays as it is) */
static long r_from_utf8(char *b, long n) {
    for (long i = 0; i < n;) {
        unsigned c = (unsigned char)b[i];
        int m = c < 0x80 ? 0 : (c & 0xE0) == 0xC0 ? 1 : (c & 0xF0) == 0xE0 ? 2 : (c & 0xF8) == 0xF0 ? 3 : -1;
        if (m < 0)
            return n;
        for (int k = 1; k <= m; k++)
            if (i + k >= n || ((unsigned char)b[i + k] & 0xC0) != 0x80)
                return n;
        i += m + 1;
    }
    long o = 0;
    for (long i = 0; i < n;) {
        unsigned c = (unsigned char)b[i];
        int m = c < 0x80 ? 0 : (c & 0xE0) == 0xC0 ? 1 : (c & 0xF0) == 0xE0 ? 2 : 3;
        unsigned u = m == 0 ? c : m == 1 ? c & 0x1F : m == 2 ? c & 0x0F : c & 7;
        for (int k = 1; k <= m; k++)
            u = u << 6 | ((unsigned char)b[i + k] & 0x3F);
        i += m + 1;
        if (u != 0xFEFF)
            b[o++] = (char)r_437(u);
    }
    b[o] = 0;
    return o;
}
/* CP437 to UTF-8, for what goes to a server */
static char *r_to_utf8(const char *s) {
    size_t n = r_len(s);
    char *o = bas_alloc(n * 3 + 1), *p = o;
    for (size_t i = 0; i < n; i++) {
        unsigned c = (unsigned char)s[i];
        unsigned u = c < 128 ? c : r_cp437[c - 128];
        if (u < 0x80)
            *p++ = (char)u;
        else if (u < 0x800)
            *p++ = (char)(0xC0 | u >> 6), *p++ = (char)(0x80 | (u & 63));
        else
            *p++ = (char)(0xE0 | u >> 12), *p++ = (char)(0x80 | (u >> 6 & 63)), *p++ = (char)(0x80 | (u & 63));
    }
    *p = 0;
    return o;
}
static void r_nmsg(const char *de, const char *en) {
    const char *m = TR(de, en);
    int k = 0;
    while (m[k] && k < 99)
        r_nerr[k] = m[k], k++;
    r_nerr[k] = 0;
}
static int r_lower_eq(const char *a, const char *b, int n) {
    for (int i = 0; i < n; i++) {
        char x = a[i];
        if (x >= 'A' && x <= 'Z')
            x += 32;
        if (x != b[i])
            return 0;
    }
    return 1;
}
#define NETMAX (4 << 20)
/* the answer of a server (status line, header, body) into the body alone; the place a redirect
   names into loc */
static long r_answer(char *buf, long got, char *loc, int locmax) {
    long h = -1;
    for (long i = 0; i + 3 < got; i++)
        if (buf[i] == '\r' && buf[i + 1] == '\n' && buf[i + 2] == '\r' && buf[i + 3] == '\n') {
            h = i + 4;
            break;
        }
    if (h < 0 || got < 12 || !r_lower_eq(buf, "http/1.", 7)) {
        r_nmsg("Keine g\x81ltige Antwort", "No valid answer");
        return -1;
    }
    r_nstatus = (buf[9] - '0') * 100 + (buf[10] - '0') * 10 + (buf[11] - '0');
    int chunked = 0;
    loc[0] = 0;
    for (long i = 0; i < h; i++) {
        if (i && buf[i - 1] != '\n')
            continue;
        if (r_lower_eq(buf + i, "transfer-encoding:", 18))
            for (long j = i + 18; j + 7 <= h && buf[j] != '\n'; j++)
                if (r_lower_eq(buf + j, "chunked", 7))
                    chunked = 1;
        if (r_lower_eq(buf + i, "location:", 9)) {
            long j = i + 9;
            while (buf[j] == ' ')
                j++;
            int k = 0;
            while (j < h && buf[j] != '\r' && buf[j] != '\n' && k < locmax - 1)
                loc[k++] = buf[j++];
            loc[k] = 0;
        }
    }
    long o = 0;
    if (!chunked) {
        for (long i = h; i < got; i++)
            buf[o++] = buf[i];
    } else { /* size in hex, line, data, line ... until 0 */
        long i = h;
        while (i < got) {
            long sz = 0;
            for (;;) {
                char c = buf[i];
                int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
                if (d < 0 || i >= got)
                    break;
                if (sz < (1L << 40))
                    sz = sz * 16 + d;
                i++;
            }
            while (i < got && buf[i] != '\n')
                i++;
            i++;
            if (!sz || i >= got)
                break;
            if (sz > got - i)
                sz = got - i;
            for (long k = 0; k < sz; k++)
                buf[o + k] = buf[i + k];
            o += sz;
            i += sz + 2;
        }
    }
    buf[o] = 0;
    return o;
}
static void r_sendall(const char *b, long n) {
    long o = 0, until = vx_ms() + 20000;
    while (o < n && vx_ms() < until) {
        long r = vx_send(b + o, (size_t)(n - o));
        if (r < 0)
            return;
        if (!r)
            vx_wait(5);
        o += r;
    }
}
static long r_http(const char *method, const char *host, int port, const char *path, const char *body,
                   char *buf, long max, char *loc) {
    uint32_t ip;
    int e = vx_resolve(host, &ip);
    if (!e)
        e = vx_connect(ip, port);
    if (e) {
        if (e == VX_DENIED)
            r_nmsg("Darf nicht ins Internet", "Not allowed to go online");
        else if (e == VX_BUSY)
            r_nmsg("Das Netzwerk ist belegt", "The network is busy");
        else
            r_nmsg("Keine Verbindung", "No connection");
        return -1;
    }
    char *q = bas_alloc(r_len(path) + r_len(host) + 200);
    char num[24];
    r_num((double)r_len(body), num);
    const char *parts[] = {method, " ", path, " HTTP/1.0\r\nHost: ", host,
                           "\r\nUser-Agent: Violyx-BASIC\r\nAccept-Encoding: identity\r\nConnection: close\r\n",
                           body ? "Content-Type: application/x-www-form-urlencoded\r\nContent-Length: " : "",
                           body ? num : "", body ? "\r\n" : "", "\r\n"};
    long k = 0;
    for (unsigned i = 0; i < sizeof parts / sizeof parts[0]; i++)
        for (const char *s = parts[i]; *s; s++)
            q[k++] = *s;
    r_sendall(q, k);
    bas_free(q);
    if (body)
        r_sendall(body, (long)r_len(body));
    long got = 0, until = vx_ms() + 30000;
    while (got < max - 1 && vx_ms() < until) {
        long r = vx_recv(buf + got, (size_t)(max - 1 - got));
        if (r == 0)
            break; /* the server has closed: the answer is complete */
        if (r < 0 && r != VX_AGAIN)
            break;
        if (r == VX_AGAIN) {
            vx_wait(5);
            r_feed();
            continue;
        }
        got += r;
    }
    vx_disconnect();
    buf[got] = 0;
    return r_answer(buf, got, loc, 400);
}
#ifdef BAS_HTTPS
#include "vxhttps.h"
#endif
static char *r_request(const char *method, const char *url0, const char *body0) {
    r_nstatus = 0;
    r_nerr[0] = 0;
    char *url = r_to_utf8(url0), *body = body0 ? r_to_utf8(body0) : 0;
    char *buf = bas_alloc(NETMAX + 1);
    long n = -1;
    char loc[400];
    for (int hop = 0; hop < 6; hop++) {
        const char *u = url;
        int tls = 0, port = 80;
        if (r_lower_eq(u, "https://", 8))
            tls = 1, port = 443, u += 8;
        else if (r_lower_eq(u, "http://", 7))
            u += 7;
        else {
            r_nmsg("Die Adresse beginnt mit http:// oder https://", "The address starts with http:// or https://");
            break;
        }
        char host[200];
        int k = 0;
        while (*u && *u != '/' && *u != ':' && *u != '?' && k < 199)
            host[k++] = *u++;
        host[k] = 0;
        if (*u == ':') {
            u++;
            port = 0;
            while (*u >= '0' && *u <= '9')
                port = port * 10 + (*u++ - '0');
        }
        char *path = bas_cat(*u == '/' ? "" : "/", u);
        if (tls) {
#ifdef BAS_HTTPS
            vxh_res res;
            n = vxh_request(method, host, port, path, 0, body, body ? (long)r_len(body) : 0, buf, NETMAX + 1, &res);
            r_nstatus = res.status;
            for (k = 0; res.err[k] && k < 99; k++)
                r_nerr[k] = res.err[k];
            r_nerr[k] = 0;
            for (k = 0; res.location[k] && k < 399; k++)
                loc[k] = res.location[k];
            loc[k] = 0;
#else
            r_nmsg("HTTPS gibt es hier nicht", "HTTPS is not available here");
            n = -1;
#endif
        } else
            n = r_http(method, host, port, path, body, buf, NETMAX + 1, loc);
        bas_free(path);
        if (n < 0 || r_nstatus < 300 || r_nstatus > 308 || !loc[0])
            break;
        /* a redirect: GET to the new place (also after a POST, as browsers do) */
        char *nu;
        if (loc[0] == '/') {
            const char *s = url;
            int sl = 0;
            while (s[sl] && !(s[sl] == '/' && sl > 8))
                sl++;
            char *base = bas_dupn(url, (size_t)sl);
            nu = bas_cat(base, loc);
            bas_free(base);
        } else
            nu = bas_dup(loc);
        bas_free(url);
        url = nu;
        if (r_nstatus != 307 && r_nstatus != 308) {
            method = "GET";
            bas_free(body);
            body = 0;
        }
    }
    bas_free(url);
    bas_free(body);
    if (n < 0) {
        bas_free(buf);
        if (!r_nerr[0])
            r_nmsg("Keine Antwort", "No answer");
        return bas_dup("");
    }
    if (r_nstatus >= 400)
        r_nmsg("Der Server meldet einen Fehler", "The server reports an error");
    n = r_from_utf8(buf, n);
    char *r = bas_dupn(buf, (size_t)n);
    bas_free(buf);
    return r;
}
char *bas_f_get(const char *url) {
    return r_request("GET", url, 0);
}
char *bas_f_post(const char *url, const char *body) {
    return r_request("POST", url, body ? body : "");
}
double bas_f_netstatus(void) {
    return r_nstatus;
}
char *bas_f_neterror(void) {
    return bas_dup(r_nerr);
}
/* JSON$(text$, "main.temp") or "list[2].name": a value out of JSON. Texts come without quotes
   (and in CP437), numbers, true, false and null as written, objects and arrays as JSON. */
static const char *j_ws(const char *p) {
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')
        p++;
    return p;
}
static const char *j_skip(const char *p) { /* past one value */
    p = j_ws(p);
    if (*p == '"') {
        for (p++; *p && *p != '"'; p++)
            if (*p == '\\' && p[1])
                p++;
        return *p ? p + 1 : p;
    }
    if (*p == '{' || *p == '[') {
        int depth = 0;
        for (; *p; p++) {
            if (*p == '"') {
                p = j_skip(p) - 1;
                continue;
            }
            if (*p == '{' || *p == '[')
                depth++;
            else if ((*p == '}' || *p == ']') && !--depth)
                return p + 1;
        }
        return p;
    }
    while (*p && *p != ',' && *p != '}' && *p != ']' && *p != ' ' && *p != '\n' && *p != '\r' && *p != '\t')
        p++;
    return p;
}
static unsigned j_hex4(const char *p) {
    unsigned u = 0;
    for (int i = 0; i < 4; i++) {
        char c = p[i];
        int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
        if (d < 0)
            return '?';
        u = u * 16 + (unsigned)d;
    }
    return u;
}
char *bas_f_json(const char *text, const char *path) {
    const char *p = j_ws(text ? text : ""), *q = path ? path : "";
    while (*q) {
        if (*q == '.') {
            q++;
            continue;
        }
        if (*q == '[') { /* an element of an array */
            q++;
            long idx = 0;
            while (*q >= '0' && *q <= '9')
                idx = idx * 10 + (*q++ - '0');
            if (*q == ']')
                q++;
            if (*p != '[')
                return bas_dup("");
            p = j_ws(p + 1);
            for (long i = 0; i < idx; i++) {
                if (*p == ']' || !*p)
                    return bas_dup("");
                p = j_ws(j_skip(p));
                if (*p == ',')
                    p = j_ws(p + 1);
            }
            if (*p == ']' || !*p)
                return bas_dup("");
            continue;
        }
        const char *ks = q; /* a name in an object */
        while (*q && *q != '.' && *q != '[')
            q++;
        long kl = q - ks;
        if (*p != '{')
            return bas_dup("");
        p = j_ws(p + 1);
        int found = 0;
        while (*p == '"') {
            const char *e = j_skip(p);
            int same = e - p - 2 == kl;
            for (long i = 0; same && i < kl; i++)
                same = p[1 + i] == ks[i];
            p = j_ws(e);
            if (*p == ':')
                p = j_ws(p + 1);
            if (same) {
                found = 1;
                break;
            }
            p = j_ws(j_skip(p));
            if (*p == ',')
                p = j_ws(p + 1);
        }
        if (!found)
            return bas_dup("");
    }
    p = j_ws(p);
    const char *e = j_skip(p);
    if (*p != '"')
        return bas_dupn(p, (size_t)(e - p));
    char *r = bas_alloc((size_t)(e - p) + 1);
    long o = 0;
    for (p++; *p && *p != '"'; p++) {
        if (*p != '\\') {
            r[o++] = *p;
            continue;
        }
        p++;
        switch (*p) {
            case 'n': r[o++] = '\n'; break;
            case 't': r[o++] = '\t'; break;
            case 'r': break;
            case 'b': case 'f': break;
            case 'u': {
                unsigned u = j_hex4(p + 1);
                if (p[1] && p[2] && p[3] && p[4])
                    p += 4;
                if (u >= 0xD800 && u < 0xDC00 && p[1] == '\\' && p[2] == 'u') /* a pair: outside CP437 */
                    p += 6, u = '?';
                r[o++] = (char)r_437(u);
                break;
            }
            default:
                if (*p)
                    r[o++] = *p;
                else
                    p--;
        }
    }
    r[o] = 0;
    return r;
}
