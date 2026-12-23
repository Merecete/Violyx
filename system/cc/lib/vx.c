/* The system layer for Violyx: memory, files and time through the system calls, and a console in
 * the program's window for standard output and input. A program that only draws with the vx_
 * functions never sees the console. */
#include <stddef.h>
#include <string.h>
#include <stdlib.h>
#include "violyx.h"
#include "sys.h"

/* ---------- console ---------- */
#define CL 1000 /* lines kept */
#define CC 200  /* characters per line */
static unsigned char *ch, *at; /* CL x CC */
static int top, cur, col, used, scroll; /* top: oldest line in the ring, cur: line written now */
static long last;
static int attr_out = VX_ATTR(VC_BLACK, VC_LAVENDER), attr_err = VX_ATTR(VC_BLACK, VC_HOT);
static int con_open(void) {
    if (ch)
        return 1;
    ch = malloc(CL * CC);
    at = malloc(CL * CC);
    if (!ch || !at)
        return 0;
    memset(ch, ' ', CL * CC);
    memset(at, attr_out, CL * CC);
    used = 1;
    return 1;
}
static int lines(void) { /* lines in use */
    return (cur - top + CL) % CL + 1;
}
static void newline(void) {
    cur = (cur + 1) % CL;
    if (cur == top)
        top = (top + 1) % CL;
    memset(ch + cur * CC, ' ', CC);
    memset(at + cur * CC, attr_out, CC);
    col = 0;
}
static void draw(int cursor) {
    int w = vx_cols(), h = vx_rows();
    vx_clear(VX_ATTR(VC_BLACK, VC_LAVENDER));
    int n = lines(), first = n - h - scroll;
    if (first < 0)
        first = 0;
    for (int y = 0; y < h && first + y < n; y++) {
        int l = (top + first + y) % CL;
        for (int x = 0; x < w && x < CC; x++)
            if (ch[l * CC + x] != ' ' || at[l * CC + x] != attr_out)
                vx_put(x, y, (char)ch[l * CC + x], at[l * CC + x]);
        if (cursor && !scroll && l == cur && col < w)
            vx_put(col, y, '_', VX_ATTR(VC_BLACK, VC_GLOW));
    }
    if (scroll) {
        const char *m = vx_english() ? " PgDn: further down " : " Bild runter: weiter ";
        vx_text(w - (int)strlen(m), h - 1, m, VX_ATTR(VC_SEL, VC_GLOW));
    }
    vx_show();
    last = vx_ms();
}
static void put_c(unsigned char c, int a) {
    if (c == '\n') {
        newline();
        return;
    }
    if (c == '\r') {
        col = 0;
        return;
    }
    if (c == '\b') {
        if (col)
            col--;
        return;
    }
    if (c == '\t') {
        do
            put_c(' ', a);
        while (col % 8);
        return;
    }
    if (col >= CC || col >= vx_cols())
        newline();
    ch[cur * CC + col] = c;
    at[cur * CC + col] = (unsigned char)a;
    col++;
}
/* The console shows the 256 characters of Violyx (code page 437). Text in UTF-8, as the compiler
 * and most programs write it, is turned into those: the umlauts, accents and box characters that
 * exist there, and ? for the rest. A byte that does not start a valid UTF-8 sequence stays as it
 * is, so programs that write code page 437 themselves still work. */
static const struct {
    unsigned short u;
    unsigned char c;
} cp437[] = {
    {0xA0, 255}, {0xA1, 173}, {0xA2, 155}, {0xA3, 156}, {0xA5, 157}, {0xAA, 166}, {0xAB, 174},
    {0xAC, 170}, {0xB0, 248}, {0xB1, 241}, {0xB2, 253}, {0xB5, 230}, {0xB7, 250}, {0xBA, 167},
    {0xBB, 175}, {0xBC, 172}, {0xBD, 171}, {0xBF, 168}, {0xC4, 142}, {0xC5, 143}, {0xC6, 146},
    {0xC7, 128}, {0xC9, 144}, {0xD1, 165}, {0xD6, 153}, {0xDC, 154}, {0xDF, 225}, {0xE0, 133},
    {0xE1, 160}, {0xE2, 131}, {0xE4, 132}, {0xE5, 134}, {0xE6, 145}, {0xE7, 135}, {0xE8, 138},
    {0xE9, 130}, {0xEA, 136}, {0xEB, 137}, {0xEC, 141}, {0xED, 161}, {0xEE, 140}, {0xEF, 139},
    {0xF1, 164}, {0xF2, 149}, {0xF3, 162}, {0xF4, 147}, {0xF6, 148}, {0xF7, 246}, {0xF9, 151},
    {0xFA, 163}, {0xFB, 150}, {0xFC, 129}, {0xFF, 152}, {0x192, 159}, {0x393, 226}, {0x398, 233},
    {0x3A3, 228}, {0x3A6, 232}, {0x3A9, 234}, {0x3B1, 224}, {0x3B4, 235}, {0x3B5, 238},
    {0x3C0, 227}, {0x3C3, 229}, {0x3C4, 231}, {0x3C6, 237}, {0x207F, 252}, {0x20A7, 158},
    {0x2219, 249}, {0x221A, 251}, {0x221E, 236}, {0x2229, 239}, {0x2248, 247}, {0x2261, 240},
    {0x2264, 243}, {0x2265, 242}, {0x2310, 169}, {0x2320, 244}, {0x2321, 245}, {0x2500, 196},
    {0x2502, 179}, {0x250C, 218}, {0x2510, 191}, {0x2514, 192}, {0x2518, 217}, {0x251C, 195},
    {0x2524, 180}, {0x252C, 194}, {0x2534, 193}, {0x253C, 197}, {0x2550, 205}, {0x2551, 186},
    {0x2552, 213}, {0x2553, 214}, {0x2554, 201}, {0x2555, 184}, {0x2556, 183}, {0x2557, 187},
    {0x2558, 212}, {0x2559, 211}, {0x255A, 200}, {0x255B, 190}, {0x255C, 189}, {0x255D, 188},
    {0x255E, 198}, {0x255F, 199}, {0x2560, 204}, {0x2561, 181}, {0x2562, 182}, {0x2563, 185},
    {0x2564, 209}, {0x2565, 210}, {0x2566, 203}, {0x2567, 207}, {0x2568, 208}, {0x2569, 202},
    {0x256A, 216}, {0x256B, 215}, {0x256C, 206}, {0x2580, 223}, {0x2584, 220}, {0x2588, 219},
    {0x258C, 221}, {0x2590, 222}, {0x2591, 176}, {0x2592, 177}, {0x2593, 178}, {0x25A0, 254}
};
static unsigned char to_cp437(unsigned u) {
    for (unsigned i = 0; i < sizeof cp437 / sizeof cp437[0]; i++)
        if (cp437[i].u == u)
            return cp437[i].c;
    return '?';
}
static unsigned char u8b[4];
static int u8n, u8need; /* bytes of an unfinished sequence (a write may end in the middle) */
static void put_b(unsigned char c, int a) {
    if (u8need) {
        if ((c & 0xC0) == 0x80) {
            u8b[u8n++] = c;
            if (u8n < u8need)
                return;
            unsigned u = u8need == 2 ? (u8b[0] & 31u) << 6 | (u8b[1] & 63u)
                         : u8need == 3 ? (u8b[0] & 15u) << 12 | (u8b[1] & 63u) << 6 | (u8b[2] & 63u)
                                       : (u8b[0] & 7u) << 18 | (u8b[1] & 63u) << 12 | (u8b[2] & 63u) << 6 | (u8b[3] & 63u);
            u8need = 0;
            put_c(u < 128 ? (unsigned char)u : to_cp437(u), a);
            return;
        }
        for (int i = 0; i < u8n; i++) /* not UTF-8 after all: the bytes as they are */
            put_c(u8b[i], a);
        u8need = 0;
    }
    if (c >= 0xC2 && c <= 0xF4) {
        u8b[0] = c;
        u8n = 1;
        u8need = c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
        return;
    }
    put_c(c, a);
}
long __os_write(int fd, const char *b, long n) {
    if (!con_open())
        return -1;
    for (long i = 0; i < n; i++)
        put_b((unsigned char)b[i], fd == 2 ? attr_err : attr_out);
    scroll = 0;
    if (vx_ms() - last >= 40) /* not more often than 25 times a second */
        draw(0);
    return n;
}
/* Scrolling back while the program waits */
static int scroll_key(int k) {
    int h = vx_rows(), max = lines() - h;
    if (max < 0)
        max = 0;
    if (k == VK_PGUP)
        scroll += h - 1;
    else if (k == VK_PGDN)
        scroll -= h - 1;
    else if (k == VK_HOME)
        scroll = max;
    else if (k == VK_END)
        scroll = 0;
    else
        return 0;
    if (scroll > max)
        scroll = max;
    if (scroll < 0)
        scroll = 0;
    return 1;
}
static char inl[512];
static int inn, inp, ineof;
int __os_getchar(void) {
    if (inp < inn)
        return (unsigned char)inl[inp++];
    if (ineof || !con_open())
        return -1;
    inn = inp = 0;
    int start = col;
    for (;;) {
        draw(1);
        vx_wait(-1);
        int k;
        while ((k = vx_key())) {
            if (scroll_key(k))
                continue;
            scroll = 0;
            if (k == VK_ENTER) {
                inl[inn++] = '\n';
                put_c('\n', attr_out);
                draw(0);
                return (unsigned char)inl[inp++];
            }
            if (k == VK_BS) {
                if (inn) {
                    inn--;
                    if (col > start)
                        col--;
                    ch[cur * CC + col] = ' ';
                }
            } else if (k == 4 && !inn) { /* Ctrl+D: end of input */
                ineof = 1;
                return -1;
            } else if (k >= 32 && k < 256 && inn < (int)sizeof inl - 2) {
                inl[inn++] = (char)k;
                put_c((unsigned char)k, VX_ATTR(VC_BLACK, VC_GLOW));
            }
        }
    }
}
void __os_fini(int code) {
    if (!used)
        return;
    const char *m = vx_english() ? "[End. Esc closes the window]" : "[Ende. Esc schließt das Fenster]";
    if (col)
        put_c('\n', attr_out);
    if (code)
        for (const char *p = vx_english() ? "Exit code " : "Rückgabewert "; *p; p++)
            put_c((unsigned char)*p, attr_err);
    if (code) {
        char d[12];
        int k = 0, v = code < 0 ? -code : code;
        do
            d[k++] = (char)('0' + v % 10);
        while ((v /= 10) && k < 11);
        if (code < 0)
            put_c('-', attr_err);
        while (k)
            put_c((unsigned char)d[--k], attr_err);
        put_c('\n', attr_out);
    }
    for (const char *p = m; *p; p++)
        put_c((unsigned char)*p, VX_ATTR(VC_BLACK, VC_DIM));
    scroll = 0;
    for (;;) {
        draw(0);
        vx_wait(-1);
        int k;
        while ((k = vx_key()))
            if (!scroll_key(k)) {
                if (k == VK_ESC || k == VK_ENTER)
                    return;
            } else
                break;
    }
}

/* ---------- the rest of the system ---------- */
void __os_exit(int c) {
    (void)c;
    vx_exit();
}
void *__os_sbrk(long n) {
    long p = vx_sys(8, n, 0, 0);
    return p == -1 ? 0 : (void *)p;
}
long __os_fsize(const char *p) {
    vx_stat_t s;
    if (vx_stat(p, &s) < 0 || s.dir)
        return -1;
    return (long)s.size;
}
long __os_fread(const char *p, void *b, long n) {
    long k = 0;
    while (k < n) { /* in parts of 512 KB */
        long r = vx_read_at(p, (char *)b + k, (unsigned long)k, (size_t)(n - k > 524288 ? 524288 : n - k));
        if (r <= 0)
            break;
        k += r;
    }
    return k;
}
long __os_fwrite(const char *p, const void *b, long n) {
    return vx_write(p, b, (size_t)n) < 0 ? -1 : 0;
}
int __os_remove(const char *p) {
    return vx_remove(p) < 0 ? -1 : 0;
}
int __os_rename(const char *a, const char *b) {
    return vx_rename(a, b) < 0 ? -1 : 0;
}
long __os_time(void) {
    return (long)vx_time();
}
long __os_ms(void) {
    return vx_ms();
}
void __os_init(void) {
}
/* argc and argv from the text the program was started with (Console: "run prog.vpk words") */
static char argbuf[512];
static char *argvv[32];
int __os_args(char ***argv) {
    int n = 0;
    argvv[n++] = "program";
    unsigned long q[2] = {(unsigned long)argbuf, sizeof argbuf};
    long r = vx_sys(30, 1, (long)q, 0);
    if (r > 0) {
        argbuf[sizeof argbuf - 1] = 0;
        char *p = argbuf;
        while (*p && n < 31) {
            while (*p == ' ')
                p++;
            if (!*p)
                break;
            if (*p == '"') { /* "words with spaces" */
                argvv[n++] = ++p;
                while (*p && *p != '"')
                    p++;
            } else {
                argvv[n++] = p;
                while (*p && *p != ' ')
                    p++;
            }
            if (*p)
                *p++ = 0;
        }
    }
    argvv[n] = 0;
    *argv = argvv;
    return n;
}
