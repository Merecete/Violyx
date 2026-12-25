/* Calculator: a program in ring 3. Type a sum and press Enter, or press the buttons with the
 * arrow keys and Enter. The buttons take the colours of the colour scheme. */
#include "common.h"
/* ---------- Calculator ---------- */
/* Fixed point: 4 decimal places, 64 bit, up to about 900 trillion */
typedef long long i64;
#define SC     10000
#define I64MAX 0x7FFFFFFFFFFFFFFFLL
typedef struct {
    char in[32];
    int n;
    char hist[8][72];
    int hn;
    int sel;   /* the chosen button */
    int fresh; /* the input is a result: a digit starts anew, an operator goes on with it */
} calc_t;
/* the buttons, row by row: \x08 is Backspace, C clears */
#define BC 4
#define BR 5
static const char BTN[BR][BC] = {{'C', '(', ')', '/'},
                                 {'7', '8', '9', '*'},
                                 {'4', '5', '6', '-'},
                                 {'1', '2', '3', '+'},
                                 {'0', ',', 8, '='}};
#define SEL_EQ (4 * BC + 3)
static const char *cp;
static int cerr;
static u64 udm(u64 n, u64 d, u64 *r) {
    u64 q = 0, m = 0;
    for (int i = 63; i >= 0; i--) {
        m = (m << 1) | ((n >> i) & 1);
        if (m >= d) {
            m -= d;
            q |= 1ULL << i;
        }
    }
    if (r)
        *r = m;
    return q;
}
static i64 cadd(i64 a, i64 b) {
    i64 r;
    if (__builtin_add_overflow(a, b, &r)) {
        cerr = 3;
        return 0;
    }
    return r;
}
static i64 cm(i64 a, i64 b) {
    i64 r;
    if (__builtin_mul_overflow(a, b, &r)) {
        cerr = 3;
        return 0;
    }
    return r;
}
static u64 mag(i64 v) {
    return v < 0 ? -(u64)v : (u64)v;
}
static i64 cmul(i64 a, i64 b) {
    int neg = (a < 0) != (b < 0);
    u64 af, bf, ai = udm(mag(a), SC, &af), bi = udm(mag(b), SC, &bf);
    i64 r = cm(cm((i64)ai, (i64)bi), SC);
    r = cadd(r, cm((i64)ai, (i64)bf));
    r = cadd(r, cm((i64)af, (i64)bi));
    r = cadd(r, (i64)udm(af * bf, SC, 0));
    return neg ? -r : r;
}
static i64 cdiv(i64 a, i64 b) {
    if (!b) {
        cerr = 2;
        return 0;
    }
    int neg = (a < 0) != (b < 0);
    u64 m, q = udm(mag(a), mag(b), &m);
    i64 r = cm((i64)q, SC);
    int f = 0;
    for (int i = 0; i < 4; i++) {
        if (m > 0x1999999999999999ULL) {
            cerr = 3;
            return 0;
        }
        m *= 10;
        u64 d = udm(m, mag(b), &m);
        f = f * 10 + (int)d;
    }
    r = cadd(r, f);
    return neg ? -r : r;
}
static i64 cmod(i64 a, i64 b) {
    if (!b) {
        cerr = 2;
        return 0;
    }
    u64 m;
    udm(mag(a), mag(b), &m);
    return a < 0 ? -(i64)m : (i64)m;
}
static i64 cexpr(void);
static void ws(void) {
    while (*cp == ' ')
        cp++;
}
static i64 catom(void) {
    ws();
    if (*cp == '-') {
        cp++;
        return -catom();
    }
    if (*cp == '(') {
        cp++;
        i64 v = cexpr();
        ws();
        if (*cp == ')')
            cp++;
        else
            cerr = 1;
        return v;
    }
    if ((*cp < '0' || *cp > '9') && *cp != ',' && *cp != '.') {
        cerr = 1;
        return 0;
    }
    i64 v = 0;
    while (*cp >= '0' && *cp <= '9') {
        if (v > 92233720368546LL) {
            cerr = 3;
            return 0;
        }
        v = v * 10 + *cp++ - '0';
    }
    v *= SC;
    if (*cp == ',' || *cp == '.') {
        cp++;
        int f = SC / 10;
        while (*cp >= '0' && *cp <= '9') {
            v += f * (*cp++ - '0');
            f /= 10;
        }
    }
    return v;
}
static i64 cterm(void) {
    i64 v = catom();
    for (;;) {
        ws();
        char o = *cp;
        if (o == 'x' || o == 'X')
            o = '*';
        if (o == ':')
            o = '/';
        if (o != '*' && o != '/' && o != '%')
            return v;
        cp++;
        i64 r = catom();
        v = o == '*' ? cmul(v, r) : o == '/' ? cdiv(v, r) : cmod(v, r);
        if (cerr)
            return 0;
    }
}
static i64 cexpr(void) {
    i64 v = cterm();
    for (;;) {
        ws();
        char o = *cp;
        if (o != '+' && o != '-')
            return v;
        cp++;
        i64 r = cterm();
        v = cadd(v, o == '+' ? r : -r);
        if (cerr)
            return 0;
    }
}
static void cfmt(i64 v, char *o) {
    u64 fr, ip = udm(mag(v), SC, &fr);
    char t[24];
    int n = 0, p = 0;
    if (v < 0)
        o[p++] = '-';
    do {
        u64 r;
        ip = udm(ip, 10, &r);
        t[n++] = '0' + (int)r;
    } while (ip);
    while (n)
        o[p++] = t[--n];
    if (fr) {
        o[p++] = cfg_lang ? '.' : ',';
        int f = (int)fr;
        int d = SC / 10;
        while (f && d) {
            o[p++] = '0' + f / d;
            f %= d;
            d /= 10;
        }
    }
    o[p] = 0;
}
static u8 blabel(char b) {
    switch (b) {
        case '/': return 0xF6; /* the division sign of the font */
        case '*': return 'x';
        case 8: return 0x1B; /* an arrow to the left: delete one */
        case ',': return cfg_lang ? '.' : ',';
    }
    return (u8)b;
}
static void ca_draw(win_t *w) {
    win_title(w, TR("Rechner", "Calculator"));
    calc_t *c = w->st;
    cfill(w, T);
    int W_ = cw(w), bw = 5, gap = 2, gw = BC * bw + (BC - 1) * gap, x0 = (W_ - gw) / 2;
    int by = ch(w) - BR * 2 + 1; /* buttons at the bottom, one empty row between them */
    if (by < 3)
        by = ch(w) - BR;
    int step = by == ch(w) - BR ? 1 : 2, hx = 1;
    /* a big window (zoomed): the whole calculator in the middle, the sums above it lined up
     * with the buttons, instead of the buttons at the bottom and the sums far on the left */
    if (ch(w) > 16) {
        int hr = ch(w) - (2 + BR * 2 - 1) - 2; /* room for the sums: at most eight */
        if (hr > 8)
            hr = 8;
        int bh = hr + 2 + BR * 2 - 1; /* the sums, the input and its line, the buttons */
        by = (ch(w) - bh) / 2 + hr + 2;
        step = 2;
        hx = x0;
    }
    /* the sums before, the last ones on top of the input */
    int dy = by - 2, room = hx == 1 || dy < 8 ? dy : 8;
    for (int i = 0; i < c->hn && i < room; i++)
        ctext(w, hx, dy - 1 - i, DIM, c->hist[c->hn - 1 - i]);
    /* the input, on the right like on a calculator */
    for (int x = hx == 1 ? 0 : x0; x < (hx == 1 ? W_ : x0 + gw); x++)
        cput(w, x, dy, ' ', AT(C_PANEL, C_GLOW));
    int n = c->n ? c->n : 1, ix = x0 + gw - n;
    if (ix < 1)
        ix = 1;
    ctext(w, x0, dy, HI, "=");
    ctext(w, ix, dy, AT(C_PANEL, C_GLOW), c->n ? c->in : "0");
    for (int x = x0; x < x0 + gw; x++)
        cput(w, x, dy + 1, 0xC4, DIM);
    w->cx = ix + c->n;
    w->cy = dy;
    w->cur = !c->fresh;
    for (int r = 0; r < BR; r++)
        for (int k = 0; k < BC; k++) {
            char b = BTN[r][k];
            int x = x0 + k * (bw + gap), y = by + r * step, on = c->sel == r * BC + k;
            int op = !(b >= '0' && b <= '9') && b != ',';
            u8 a = on ? SEL : AT(C_PANEL, C_DIM), l = on ? SEL : op ? AT(C_PANEL, C_HOT) : T;
            cput(w, x, y, '[', a);
            for (int i = 1; i < bw - 1; i++)
                cput(w, x + i, y, ' ', on ? SEL : T);
            cput(w, x + bw - 1, y, ']', a);
            cput(w, x + 2, y, blabel(b), l);
        }
}
/* one key or button */
static void press(win_t *w, calc_t *c, int key) {
    if (key == 'C' || key == K_DEL) {
        c->in[0] = 0, c->n = 0, c->fresh = 0;
        return;
    }
    if (key == K_BS || key == 8) {
        if (c->fresh)
            c->in[0] = 0, c->n = 0, c->fresh = 0;
        else if (c->n)
            c->in[--c->n] = 0;
        return;
    }
    if (key == '=' || key == K_ENTER) {
        if (!c->n || c->fresh)
            return;
        cp = c->in;
        cerr = 0;
        i64 v = cexpr();
        ws();
        if (*cp && !cerr)
            cerr = 1;
        while (c->hn >= 8) {
            memmove(c->hist[0], c->hist[1], (c->hn - 1) * 72);
            c->hn--;
        }
        char r[32];
        if (!cerr)
            cfmt(v, r);
        ksnprintf(c->hist[c->hn], 72, "%s = %s", c->in,
                  cerr == 2   ? TR("Division durch 0", "Division by 0")
                  : cerr == 3 ? TR("Zahl zu groß", "Number too large")
                  : cerr      ? TR("Eingabefehler", "Input error")
                              : r);
        c->hn++;
        if (cerr) {
            c->in[0] = 0, c->n = 0, c->fresh = 0;
        } else { /* the result stays, to go on with it */
            strlcpy_(c->in, r, sizeof c->in);
            c->n = (int)strlen(c->in);
            c->fresh = 1;
        }
        return;
    }
    if (key < 32 || key >= 127 || c->n >= 31)
        return;
    if (c->fresh) { /* after a result: a number starts a new sum, an operator goes on */
        if ((key >= '0' && key <= '9') || key == ',' || key == '.' || key == '(')
            c->in[0] = 0, c->n = 0;
        c->fresh = 0;
    }
    c->in[c->n++] = (char)key;
    c->in[c->n] = 0;
    (void)w;
}
static void ca_key(win_t *w, key_t k) {
    calc_t *c = w->st;
    int r = c->sel / BC, q = c->sel % BC;
    if (k.key == K_UP || k.key == K_DOWN || k.key == K_LEFT || k.key == K_RIGHT) {
        if (k.key == K_UP)
            r = (r + BR - 1) % BR;
        else if (k.key == K_DOWN)
            r = (r + 1) % BR;
        else if (k.key == K_LEFT)
            q = (q + BC - 1) % BC;
        else
            q = (q + 1) % BC;
        c->sel = r * BC + q;
    } else if (k.key == K_ENTER) /* Enter presses the chosen button (at first "=") */
        press(w, c, BTN[r][q] == ',' ? (cfg_lang ? '.' : ',') : BTN[r][q]);
    else if (k.key == K_BS || k.key == K_DEL)
        press(w, c, k.key);
    else if (k.key >= 32 && k.key < 127 && !(k.mods & (M_CTRL | M_ALT))) {
        press(w, c, k.key == 'c' ? 'C' : k.key);
        c->sel = SEL_EQ; /* after typing, Enter means "=" again */
    }
}
static const app_t ca_app = {ca_draw, ca_key, 0, 0, simple_free};
void app_calc(void) {
    calc_t *c = kmalloc(sizeof *c);
    if (!c)
        return;
    memset(c, 0, sizeof *c);
    c->sel = SEL_EQ;
    win_t *mw = win_open(TR("Rechner", "Calculator"), 36, 3, 32, 16, &ca_app, c);
    win_menu(mw, TR("Rechner", "Calculator"), "*Info");
    if (!mw)
        kfree(c);
}
void prog_main(void) {
    app_calc();
}
