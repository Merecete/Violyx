/* Paint ("Malen"): draws pictures of 80x50 pixels and program icons of 24x24, a program in ring 3. In the window every pixel
 * has the same size: one cell wide and half a cell high (the half-block character), or a whole
 * multiple of that when the window is big enough. Colours: 0-15 Violyx, 16-231 colour cube,
 * 232-255 grey. Pictures are saved as PNG (640x400, each pixel 8x8), with the 80x50 colour
 * numbers in an extra chunk "vxPt", so Paint opens its own pictures exactly as they were. The
 * old format "VWP1" + 4000 colour bytes still opens. A PNG can be set as background in the image
 * viewer (H). Icons: 24x24 pixels as the Programs overview shows them, colour 0 transparent;
 * saved as a PNG of 24x24 (transparent where 0, as cc and BASIC take it) with the chunk "vxIc",
 * given to a program in the overview, or a program's own icon changed (kernel: icons_set). */
#ifdef HOST
#include <stdint.h>
#include <string.h>
typedef uint8_t u8;
typedef uint16_t u16;
#else
#include "os.h"
#endif
#define WSZ 4000 /* room for the biggest: a picture of 80x50 */
#define IW  24   /* an icon: 24x24 */
static int PW = 80, PH = 50, icon; /* what is being painted now: a picture, or an icon */
/* Fills the connected area. Each pixel goes on the stack at most once. */
static void pf_fill(u8 *c, int x, int y, u8 v) {
    static u16 st[WSZ];
    u8 o = c[y * PW + x];
    if (o == v)
        return;
    int n = 0;
    c[y * PW + x] = v;
    st[n++] = (u16)(y * PW + x);
    while (n) {
        int p = st[--n], a = p % PW, b = p / PW;
        static const int dx[4] = {1, -1, 0, 0}, dy[4] = {0, 0, 1, -1};
        for (int i = 0; i < 4; i++) {
            int u = a + dx[i], w = b + dy[i];
            if (u < 0 || u >= PW || w < 0 || w >= PH || c[w * PW + u] != o)
                continue;
            c[w * PW + u] = v;
            st[n++] = (u16)(w * PW + u);
        }
    }
}
static int wv_ok(const u8 *b, long n) {
    return n == WSZ + 4 && !memcmp(b, "VWP1", 4);
}
#ifndef HOST
/* ---------- Paint ---------- */
static int wfile(const char *p, u8 *out) {
    static u8 b[WSZ + 4];
    int64_t n = fsx_read(p, b, WSZ + 4);
    if (n < 0)
        return (int)n;
    if (!wv_ok(b, n))
        return VE_FORMAT;
    memcpy(out, b + 4, WSZ);
    return 0;
}
/* ---------- PNG ---------- */
static u32 crc_t[256];
static u32 crc(u32 c, const u8 *b, long n) {
    if (!crc_t[1])
        for (u32 i = 0; i < 256; i++) {
            u32 v = i;
            for (int k = 0; k < 8; k++)
                v = v & 1 ? 0xEDB88320u ^ (v >> 1) : v >> 1;
            crc_t[i] = v;
        }
    c = ~c;
    for (long i = 0; i < n; i++)
        c = crc_t[(c ^ b[i]) & 0xFF] ^ (c >> 8);
    return ~c;
}
static u8 *be32(u8 *o, u32 v) {
    o[0] = (u8)(v >> 24), o[1] = (u8)(v >> 16), o[2] = (u8)(v >> 8), o[3] = (u8)v;
    return o + 4;
}
/* one chunk: length, type, data, CRC */
static u8 *chunk(u8 *o, const char *t, const u8 *d, u32 n) {
    o = be32(o, n);
    memcpy(o, t, 4);
    if (n)
        memcpy(o + 4, d, n);
    u32 c = crc(0, o, (long)n + 4);
    return be32(o + 4 + n, c);
}
/* The Violyx colours 0-15 as they look in the default scheme */
static const u8 VXPAL[16][3] = {
    {0x08, 0x06, 0x0F}, {0x1C, 0x12, 0x30}, {0x16, 0x0F, 0x28}, {0x2A, 0x1C, 0x4A},
    {0x4A, 0x2C, 0x8A}, {0x6B, 0x5B, 0x95}, {0x9A, 0x7A, 0xE0}, {0xB8, 0xA2, 0xF0},
    {0x04, 0x03, 0x08}, {0xA9, 0x70, 0xFF}, {0xE0, 0x40, 0xFF}, {0xDC, 0xCC, 0xFF},
    {0xFF, 0x5C, 0xC8}, {0x08, 0x06, 0x0F}, {0xC9, 0xA0, 0xFF}, {0xF4, 0xEC, 0xFF}};
static void rgb_of(int i, u8 *o) {
    static const u8 L[6] = {0, 95, 135, 175, 215, 255};
    if (i < 16)
        memcpy(o, VXPAL[i], 3);
    else if (i < 232)
        i -= 16, o[0] = L[i / 36], o[1] = L[i / 6 % 6], o[2] = L[i % 6];
    else
        o[0] = o[1] = o[2] = (u8)(8 + 10 * (i - 232));
}
#define PS   8 /* one picture pixel = 8x8 pixels in the PNG; an icon pixel is one */
#define PNGW (80 * PS)
#define PNGH (50 * PS)
/* Makes the PNG: 256 colours with a palette, the image data as "stored" deflate blocks (no
 * compression, so no zlib is needed), plus the chunk vxPt (a picture) or vxIc (an icon, whose
 * colour 0 is transparent). Returns the length. */
static long png_make(const u8 *c, u8 *o) {
    static const u8 sig[8] = {0x89, 'P', 'N', 'G', 13, 10, 26, 10};
    u8 *p = o, h[13], pl[768];
    int ps = icon ? 1 : PS, w = PW * ps, hh = PH * ps;
    memcpy(p, sig, 8);
    p += 8;
    be32(h, (u32)w);
    be32(h + 4, (u32)hh);
    h[8] = 8, h[9] = 3, h[10] = h[11] = h[12] = 0; /* 8 bit, palette */
    p = chunk(p, "IHDR", h, 13);
    for (int i = 0; i < 256; i++)
        rgb_of(i, pl + i * 3);
    p = chunk(p, "PLTE", pl, 768);
    if (icon) {
        static const u8 t0[1] = {0}; /* colour 0 fully transparent */
        p = chunk(p, "tRNS", t0, 1);
        p = chunk(p, "vxIc", c, IW * IW);
    } else
        p = chunk(p, "vxPt", c, WSZ);
    /* raw lines: a filter byte 0, then the colour numbers */
    static u8 raw[PNGH * (PNGW + 1)];
    long rn = 0;
    for (int y = 0; y < hh; y++) {
        raw[rn++] = 0;
        for (int x = 0; x < w; x++)
            raw[rn++] = c[(y / ps) * PW + x / ps];
    }
    /* zlib: header, stored blocks of at most 65535 bytes, Adler-32 */
    u8 *z = p + 8, *q = z; /* the IDAT data is written in place, its chunk header later */
    *q++ = 0x78, *q++ = 0x01;
    u32 a = 1, b = 0;
    for (long i = 0; i < rn; i++)
        a = (a + raw[i]) % 65521, b = (b + a) % 65521;
    for (long i = 0; i < rn;) {
        long n = rn - i > 65535 ? 65535 : rn - i;
        *q++ = i + n == rn;
        *q++ = (u8)n, *q++ = (u8)(n >> 8), *q++ = (u8)~n, *q++ = (u8)(~n >> 8);
        memcpy(q, raw + i, (u64)n);
        q += n, i += n;
    }
    q = be32(q, (b << 16) | a);
    u32 zn = (u32)(q - z);
    be32(p, zn);
    memcpy(p + 4, "IDAT", 4);
    be32(q, crc(0, p + 4, (long)zn + 4));
    p = q + 4;
    p = chunk(p, "IEND", 0, 0);
    return p - o;
}
/* A PNG made by Paint: the colour numbers from its chunk vxPt (picture) or vxIc (icon, *ic = 1).
 * 0 = found */
static int png_own(const u8 *d, long n, u8 *out, int *ic) {
    if (n < 8 || memcmp(d, "\x89PNG", 4))
        return 1;
    for (long i = 8; i + 12 <= n;) {
        u32 l = (u32)d[i] << 24 | (u32)d[i + 1] << 16 | (u32)d[i + 2] << 8 | d[i + 3];
        if (i + 12 + (long)l > n)
            return 1;
        if (!memcmp(d + i + 4, "vxPt", 4) && l == WSZ) {
            memcpy(out, d + i + 8, WSZ);
            *ic = 0;
            return 0;
        }
        if (!memcmp(d + i + 4, "vxIc", 4) && l == IW * IW) {
            memcpy(out, d + i + 8, IW * IW);
            *ic = 1;
            return 0;
        }
        i += 12 + (long)l;
    }
    return 1;
}
/* a small PNG (up to 64x64): it opens as an icon */
static int png_small(const u8 *d, long n) {
    if (n < 24 || memcmp(d, "\x89PNG", 4) || memcmp(d + 12, "IHDR", 4))
        return 0;
    u32 w = (u32)d[16] << 24 | (u32)d[17] << 16 | (u32)d[18] << 8 | d[19];
    u32 h = (u32)d[20] << 24 | (u32)d[21] << 16 | (u32)d[22] << 8 | d[23];
    return w && h && w <= 64 && h <= 64;
}
static int own_png, got_icon; /* the last pimport: a picture of Paint; an icon */
/* Loads a PNG, JPEG, GIF or BMP picture: cut to the shape of the screen, scaled down to 80x50
 * and turned into the 256 colours. A start for painting over it. */
static int pimport(const char *p, u8 *out) {
    vfs_ent e;
    int r = fsx_stat(p, &e);
    if (r)
        return r;
    if (e.dir)
        return VE_INVAL;
    if (!e.size || e.size > (48u << 20))
        return e.size ? VE_NOSPC : VE_FORMAT;
    u8 *d = kmalloc(e.size), *o = kmalloc(12 + WSZ);
    if (!d || !o) {
        kfree(d);
        kfree(o);
        return VE_NOSPC;
    }
    int64_t n = fsx_read(p, d, e.size);
    got_icon = 0;
    if (n > 0 && !png_own(d, (long)n, out, &got_icon)) { /* one of our own: exactly as it was */
        own_png = 1;
        kfree(d);
        kfree(o);
        return 0;
    }
    if (n > 0 && png_small(d, (long)n)) { /* a small picture: an icon, made as cc makes it */
        long k = prog_decode(4, d, (u64)n, out, IW * IW, 0, 0, 0, 0, 0);
        kfree(d);
        kfree(o);
        got_icon = 1;
        return k == IW * IW ? 0 : VE_FORMAT;
    }
    long k = n < 0 ? (long)n
                   : prog_decode(3, d, (u64)n, o, 12 + WSZ, 80, 50, ((long)W << 16) | (H * 2),
                                 15000, 0);
    if (k == 12 + WSZ)
        memcpy(out, o + 12, WSZ);
    kfree(d);
    kfree(o);
    return k == 12 + WSZ ? 0 : k < 0 ? (int)k : k == 12 ? VE_NOSPC : VE_FORMAT;
}
static u8 cv[WSZ], und[WSZ];
/* The colours of the colour window, by name. The last line opens all 256 colours. */
static const struct {
    u8 c;
    const char *de, *en;
} CL[] = {{16, "Schwarz", "Black"},          {238, "Dunkelgrau", "Dark grey"},
          {244, "Grau", "Grey"},              {250, "Hellgrau", "Light grey"},
          {231, "Weiß", "White"},             {52, "Dunkelrot", "Dark red"},
          {196, "Rot", "Red"},                {210, "Lachs", "Salmon"},
          {211, "Rosa", "Pink"},              {201, "Magenta", "Magenta"},
          {C_HOT, "Violyx-Pink", "Violyx pink"}, {C_VIOLET, "Violyx-Violett", "Violyx violet"},
          {93, "Violett", "Violet"},          {135, "Lila", "Purple"},
          {183, "Lavendel", "Lavender"},      {17, "Nachtblau", "Navy"},
          {21, "Blau", "Blue"},               {33, "Himmelblau", "Sky blue"},
          {117, "Hellblau", "Light blue"},    {30, "Petrol", "Teal"},
          {44, "Türkis", "Turquoise"},        {51, "Cyan", "Cyan"},
          {22, "Dunkelgrün", "Dark green"},   {34, "Grün", "Green"},
          {46, "Hellgrün", "Bright green"},   {120, "Mintgrün", "Mint"},
          {100, "Oliv", "Olive"},             {226, "Gelb", "Yellow"},
          {229, "Hellgelb", "Pale yellow"},   {220, "Gold", "Gold"},
          {208, "Orange", "Orange"},          {215, "Hellorange", "Light orange"},
          {94, "Braun", "Brown"},             {137, "Hellbraun", "Light brown"},
          {223, "Beige", "Beige"}};
#define NCL ((int)(sizeof CL / sizeof CL[0]))
static const char *cname(int c) {
    if (icon && c == 0)
        return TR("Durchsichtig", "Transparent");
    for (int i = 0; i < NCL; i++)
        if (CL[i].c == c)
            return TR(CL[i].de, CL[i].en);
    return 0;
}
/* the keys, shown with F1 ("key|what it does") */
static const char *const PK_de[] = {
    "Pfeile|Bewegen", "Leertaste|Malen (gehalten: beim Bewegen)", "D|Stift ab oder auf (malt beim Bewegen)",
    "Tab|Farbe wählen", "W|Strichstärke wählen", "P|Pipette: Farbe aus dem Bild",
    "F|Fläche füllen", "U|Rückgängig", "N|Neues Bild", "I|Neues Icon (24 x 24)",
    "O|Öffnen (PNG, JPEG ...)", "S|Speichern (als PNG)",
    "F10|Menü, auch: Icon eines Programms", "|ändern, einem Programm geben", "Esc|Beenden (fragt nach dem Speichern)", 0};
static const char *const PK_en[] = {
    "Arrows|Move", "Space|Paint (held: while moving)", "D|Pen down or up (paints while moving)", "Tab|Choose colour",
    "W|Choose line width", "P|Pipette: colour from the picture", "F|Fill area", "U|Undo",
    "N|New image", "I|New icon (24 x 24)", "O|Open (PNG, JPEG ...)", "S|Save (as PNG)",
    "F10|Menu, also: change the icon", "|of a program, give it to one", "Esc|Quit (asks about saving)", 0};
enum { M_NONE, M_COL, M_ALL, M_SIZE, M_KEYS, M_PROG };
enum { PA_EDIT, PA_GIVE, PA_RESET }; /* what the list of programs is for */
typedef struct {
    int px, py, col, pen, size, dirty, mode, sel, top, gc, gr, act;
    int pick;   /* the pipette: the arrows look for a colour, Space or Enter takes it */
    int stroke; /* Space is held: one stroke, one step of undo */
    u64 st_t;   /* when Space was last seen: a pause starts a new stroke */
    char path[VFS_PATH];
    char key[32], ktitle[24]; /* the icon of this program is being changed */
} paint_t;
/* the programs of the overview with their icons, for the list */
#define MAXIE 100
static icon_ent ie[MAXIE];
static int nie, lix[MAXIE], nl;
/* picture or icon: the size, the pen in the middle */
static void set_mode(paint_t *p, int ic) {
    icon = ic;
    PW = ic ? IW : 80;
    PH = ic ? IW : 50;
    p->px = PW / 2;
    p->py = PH / 2;
    if (!ic && p->col == 0)
        p->col = 196;
}
static paint_t P_;
static void undo_save(void) {
    memcpy(und, cv, WSZ);
}
/* paints with the chosen width: 1, 2x2 or 3x3 pixels around the pen */
static void dab(paint_t *p) {
    int a = p->size == 3 ? -1 : 0, b = p->size == 1 ? 0 : 1;
    for (int y = p->py + a; y <= p->py + b; y++)
        for (int x = p->px + a; x <= p->px + b; x++)
            if (x >= 0 && y >= 0 && x < PW && y < PH)
                cv[y * PW + x] = (u8)p->col;
    p->dirty = 1;
}
static int under(paint_t *p, int x, int y) { /* inside the pen? */
    int a = p->size == 3 ? -1 : 0, b = p->size == 1 ? 0 : 1;
    return x >= p->px + a && x <= p->px + b && y >= p->py + a && y <= p->py + b;
}
/* Colour picker with all 256 colours */
static int gridc(int c, int r) {
    if (r == 0)
        return c < 16 ? c : -1;
    if (r <= 6)
        return 16 + 36 * (r - 1) + c;
    return c < 24 ? 232 + c : -1;
}
/* a small framed window inside Paint, like the dialogs; returns the first inner row */
static void box(win_t *w, int x0, int y0, int bw, int bh, const char *title, const char *foot) {
    u8 fr = AT(C_RAISE, C_NEON);
    for (int y = 0; y < bh; y++)
        for (int x = 0; x < bw; x++) {
            u8 c = ' ';
            if (y == 0 || y == bh - 1)
                c = x == 0 ? (y ? 0xC0 : 0xDA) : x == bw - 1 ? (y ? 0xD9 : 0xBF) : 0xC4;
            else if (x == 0 || x == bw - 1)
                c = 0xB3;
            cput(w, x0 + x, y0 + y, c, fr);
        }
    char t[48];
    ksnprintf(t, 48, " %s ", title);
    ctext(w, x0 + (bw - (int)strlen(t)) / 2, y0, AT(C_RAISE, C_GLOW), t);
    if (foot)
        ctext(w, x0 + 2, y0 + bh - 2, AT(C_RAISE, C_MID), foot);
}
/* a list of lines in a box: Up/Down choose, the list scrolls */
static void list_draw(win_t *w, paint_t *p, const char *title, int n, int lw) {
    int rows = ch(w) - 6 < n ? ch(w) - 6 : n;
    if (rows < 1)
        rows = 1;
    int bw = lw + 6, bh = rows + 4, x0 = (cw(w) - bw) / 2, y0 = (ch(w) - bh) / 2;
    if (p->sel < p->top)
        p->top = p->sel;
    if (p->sel >= p->top + rows)
        p->top = p->sel - rows + 1;
    box(w, x0, y0, bw, bh, title, TR("Enter wählt, Esc zurück", "Enter chooses, Esc back"));
    for (int i = 0; i < rows && p->top + i < n; i++) {
        int k = p->top + i, on = k == p->sel;
        u8 a = on ? AT(C_SEL, C_GLOW) : AT(C_RAISE, C_LAV);
        for (int x = 1; x < bw - 1; x++)
            cput(w, x0 + x, y0 + 1 + i, ' ', a);
        if (p->mode == M_COL) {
            if (icon && k == 0) { /* an icon: transparent, shown as a chequer */
                ui_fixed = 1;
                cput8(w, x0 + 2, y0 + 1 + i, 0xDF, 240, 236);
                cput8(w, x0 + 3, y0 + 1 + i, 0xDF, 236, 240);
                ui_fixed = 0;
                ctext(w, x0 + 5, y0 + 1 + i, a, TR("Durchsichtig", "Transparent"));
            } else if (k - icon < NCL) {
                int q = k - icon;
                ui_fixed = 1;
                cput8(w, x0 + 2, y0 + 1 + i, 0xDB, CL[q].c, CL[q].c);
                cput8(w, x0 + 3, y0 + 1 + i, 0xDB, CL[q].c, CL[q].c);
                ui_fixed = 0;
                ctext(w, x0 + 5, y0 + 1 + i, a, TR(CL[q].de, CL[q].en));
            } else if (k - icon == NCL)
                ctext(w, x0 + 5, y0 + 1 + i, a, TR("Alle 256 Farben ...", "All 256 colours ..."));
            else
                ctext(w, x0 + 5, y0 + 1 + i, a, TR("Pipette: aus dem Bild ...", "Pipette: from the picture ..."));
        } else {
            static const char *sd[3] = {"Fein (1 Pixel)", "Mittel (2 x 2)", "Breit (3 x 3)"},
                              *se[3] = {"Thin (1 pixel)", "Medium (2 x 2)", "Wide (3 x 3)"};
            static const u8 sw[3] = {0xC4, 0xDC, 0xDB}; /* a thin, a half and a full line */
            for (int j = 0; j < 3; j++)
                cput8(w, x0 + 2 + j, y0 + 1 + i, sw[k], C_GLOW, on ? C_SEL : C_RAISE);
            ctext(w, x0 + 6, y0 + 1 + i, a, TR(sd[k], se[k]));
        }
    }
    if (p->top > 0)
        cput(w, x0 + bw - 2, y0, 0x18, AT(C_RAISE, C_NEON));
    if (p->top + rows < n)
        cput(w, x0 + bw - 2, y0 + bh - 1, 0x19, AT(C_RAISE, C_NEON));
}
static void grid_draw(win_t *w, paint_t *p) {
    int bw = 76, bh = 13, x0 = (cw(w) - bw) / 2, y0 = (ch(w) - bh) / 2;
    if (x0 < 0)
        x0 = 0;
    box(w, x0, y0, bw, bh, TR("Alle Farben", "All colours"),
        TR("Pfeile, Enter wählt, Esc zurück", "Arrows, Enter chooses, Esc back"));
    for (int y = 0; y < 8; y++)
        for (int x = 0; x < 36; x++) {
            int v = gridc(x, y);
            if (v < 0)
                continue;
            int on = x == p->gc && y == p->gr;
            ui_fixed = 1;
            cput8(w, x0 + 2 + x * 2, y0 + 2 + y, on ? '[' : ' ', 231, (u8)v);
            cput8(w, x0 + 3 + x * 2, y0 + 2 + y, on ? ']' : ' ', 231, (u8)v);
            ui_fixed = 0;
        }
}
static void keys_draw(win_t *w) {
    const char *const *t = TR(PK_de, PK_en);
    int n = 0;
    while (t[n])
        n++;
    int bw = 54, bh = n + 4, x0 = (cw(w) - bw) / 2, y0 = (ch(w) - bh) / 2;
    if (x0 < 0)
        x0 = 0;
    if (y0 < 0)
        y0 = 0;
    box(w, x0, y0, bw, bh, TR("Tasten", "Keys"), TR("Esc oder F1 schließt", "Esc or F1 closes"));
    for (int i = 0; i < n; i++) {
        const char *l = t[i], *b = l;
        while (*b != '|')
            b++;
        char k[16];
        int m = (int)(b - l) < 15 ? (int)(b - l) : 15;
        memcpy(k, l, (u64)m);
        k[m] = 0;
        ctext(w, x0 + 2, y0 + 1 + i, AT(C_RAISE, C_GLOW), k);
        ctext(w, x0 + 14, y0 + 1 + i, AT(C_RAISE, C_LAV), b + 1);
    }
}
/* The list of programs: their names on the left (* = an icon of the user), the icon of the
 * chosen one big on the right, transparent parts as a chequer */
static void prog_draw(win_t *w, paint_t *p) {
    static const char *td[3] = {"Icon eines Programms ändern", "Icon einem Programm geben",
                                "Original-Icon zurück"},
                      *te[3] = {"Change the icon of a program", "Give the icon to a program",
                                "Back to the original icon"};
    int rows = 12, lw = 24, bw = lw + 2 + IW + 6, bh = rows + 5;
    int x0 = (cw(w) - bw) / 2, y0 = (ch(w) - bh) / 2;
    if (x0 < 0)
        x0 = 0;
    if (y0 < 0)
        y0 = 0;
    box(w, x0, y0, bw, bh, TR(td[p->act], te[p->act]),
        p->act == PA_RESET ? TR("Enter stellt zurück, Esc zurück", "Enter resets, Esc back")
                           : TR("Enter wählt, Esc zurück", "Enter chooses, Esc back"));
    if (!nl) {
        ctext(w, x0 + 2, y0 + 2, AT(C_RAISE, C_LAV),
              p->act == PA_RESET ? TR("Kein Programm hat ein eigenes Icon.", "No program has an icon of yours.")
                                 : TR("Keine Programme gefunden.", "No programs found."));
        return;
    }
    if (p->sel < p->top)
        p->top = p->sel;
    if (p->sel >= p->top + rows)
        p->top = p->sel - rows + 1;
    for (int i = 0; i < rows && p->top + i < nl; i++) {
        int k = p->top + i, on = k == p->sel;
        u8 a = on ? AT(C_SEL, C_GLOW) : AT(C_RAISE, C_LAV);
        for (int x = 1; x < lw + 1; x++)
            cput(w, x0 + x, y0 + 1 + i, ' ', a);
        char t[32];
        ksnprintf(t, 32, "%s%s", ie[lix[k]].over ? "* " : "  ", ie[lix[k]].title);
        t[lw - 1] = 0;
        ctext(w, x0 + 1, y0 + 1 + i, a, t);
    }
    /* the chosen icon: one pixel = one cell wide and half a cell high */
    const u8 *ic = ie[lix[p->sel]].px;
    int has = ie[lix[p->sel]].has || ie[lix[p->sel]].over, ix = x0 + lw + 3;
    ui_fixed = 1;
    for (int y = 0; y < IW / 2; y++)
        for (int x = 0; x < IW; x++) {
            u8 c[2];
            for (int h = 0; h < 2; h++) {
                int Y = 2 * y + h;
                u8 v = has ? ic[Y * IW + x] : 0;
                c[h] = v ? v : (u8)(((x + Y) & 1) ? 240 : 236);
            }
            cput8(w, ix + x, y0 + 1 + y, 0xDF, c[0], c[1]);
        }
    ui_fixed = 0;
    if (!has)
        ctext(w, ix, y0 + 1 + IW / 2, AT(C_RAISE, C_MID), TR("(nur ein Text-Icon)", "(a text icon only)"));
    if (p->top > 0) /* more above or below: arrows at the left end of the frame */
        cput(w, x0 + 2, y0, 0x18, AT(C_RAISE, C_NEON));
    if (p->top + rows < nl)
        cput(w, x0 + 2, y0 + bh - 1, 0x19, AT(C_RAISE, C_NEON));
}
static const char *pbase(const char *q) {
    const char *b = q;
    for (; *q; q++)
        if (*q == '/')
            b = q + 1;
    return b;
}
static void pa_draw(win_t *w) {
    paint_t *p = w->st;
    int cols = cw(w), rows = ch(w) - 1, hr = rows * 2;
    char t[48];
    if (p->key[0])
        ksnprintf(t, 48, "%s%s %s", p->dirty ? "* " : "", TR("Icon von", "Icon of"), p->ktitle);
    else
        ksnprintf(t, 48, "%s%s", p->dirty ? "* " : "",
                  p->path[0] ? pbase(p->path) : icon ? TR("Neues Icon", "New icon") : TR("Malen", "Paint"));
    win_title(w, t);
    /* one pixel = s cells wide and s half-cells high: the same size everywhere */
    int s = cols / PW < hr / PH ? cols / PW : hr / PH;
    if (s < 1)
        s = 1;
    int vw = cols / s < PW ? cols / s : PW, vh = hr / s < PH ? hr / s : PH; /* pixels seen */
    int vx = p->px - vw / 2, vy = p->py - vh / 2; /* scrolls when the window is too small */
    if (vx > PW - vw)
        vx = PW - vw;
    if (vy > PH - vh)
        vy = PH - vh;
    if (vx < 0)
        vx = 0;
    if (vy < 0)
        vy = 0;
    int ox = (cols - vw * s) / 2, oh = (hr - vh * s) / 2 & ~1; /* oh in half cells, even */
    int blink = (P_.mode == M_NONE);
    /* the window follows the colour scheme; only the picture keeps its own colours */
    cfill(w, AT(C_PANEL, C_LAV));
    ui_fixed = 1;
    for (int y = 0; y < rows; y++)
        for (int x = 0; x < cols; x++) {
            u8 c[2];
            for (int h = 0; h < 2; h++) {
                int X = x - ox, Y = 2 * y + h - oh;
                if (X < 0 || Y < 0 || X >= vw * s || Y >= vh * s) {
                    c[h] = 0xFF; /* around the picture: the window */
                    continue;
                }
                int ix = vx + X / s, iy = vy + Y / s;
                u8 v = cv[iy * PW + ix];
                if (blink && under(p, ix, iy)) { /* the pen: exactly the colour chosen */
                    u8 pc = p->pick ? cv[p->py * PW + p->px] : (u8)p->col;
                    v = pc;
                    if (p->pick) { /* the pipette: a frame around one pixel, the colour inside */
                        int edge = (X % s == 0 || X % s == s - 1 || Y % s == 0 || Y % s == s - 1) || s == 1;
                        if (edge)
                            v = (pc == 231 || pc == C_GLOW) ? 16 : 231;
                    }
                }
                if (icon && v == 0) /* transparent: a chequer, one square per pixel */
                    v = (u8)(((ix + iy) & 1) ? 240 : 236);
                c[h] = v;
            }
            if (c[0] == 0xFF && c[1] == 0xFF)
                continue;
            if (c[0] == 0xFF || c[1] == 0xFF) { /* half picture, half window */
                ui_fixed = 0;
                cput8(w, x, y, c[0] == 0xFF ? 0xDC : 0xDF, c[0] == 0xFF ? c[1] : c[0], C_PANEL);
                ui_fixed = 1;
                continue;
            }
            cput8(w, x, y, 0xDF, c[0], c[1]);
        }
    ui_fixed = 0;
    /* the line at the bottom: position, colour, width, pen */
    u8 a = AT(C_RAISE, C_LAV);
    for (int x = 0; x < cols; x++)
        cput(w, x, rows, ' ', a);
    ui_fixed = 1; /* the colour sample keeps the colour of the picture */
    int shown = p->pick ? cv[p->py * PW + p->px] : p->col; /* the pipette shows what it finds */
    if (icon && shown == 0) {
        cput8(w, 1, rows, 0xDF, 240, 236);
        cput8(w, 2, rows, 0xDF, 236, 240);
    } else {
        cput8(w, 1, rows, 0xDB, (u8)shown, (u8)shown);
        cput8(w, 2, rows, 0xDB, (u8)shown, (u8)shown);
    }
    ui_fixed = 0;
    const char *cn = icon && shown == 0 ? TR("Durchsichtig", "Transparent") : cname(shown);
    char num[8];
    if (!cn) {
        ksnprintf(num, 8, "%d", shown);
        cn = num;
    }
    char st[96];
    if (p->pick)
        ksnprintf(st, 96, TR("Pipette: %s   Leertaste oder Enter nimmt sie, Esc bricht ab",
                             "Pipette: %s   Space or Enter takes it, Esc cancels"),
                  cn);
    else if (p->key[0]) /* the icon of a program: where S puts it, and how it becomes a file */
        ksnprintf(st, 96, TR("%s   %d,%d   S: für %s   Speichern unter: als Datei",
                             "%s   %d,%d   S: for %s   Save as: as a file"),
                  cn, p->px, p->py, p->ktitle);
    else
        ksnprintf(st, 96, TR("%s%s   Strich %d   %d,%d   Stift %s", "%s%s   Width %d   %d,%d   Pen %s"),
                  icon ? "Icon 24x24   " : "", cn, p->size, p->px, p->py, p->pen ? TR("ab", "down") : TR("auf", "up"));
    ctext(w, 4, rows, a, st);
    if (p->mode == M_COL)
        list_draw(w, p, TR("Farbe", "Colour"), NCL + 2 + icon, 28);
    else if (p->mode == M_SIZE)
        list_draw(w, p, TR("Strichstärke", "Line width"), 3, 20);
    else if (p->mode == M_ALL)
        grid_draw(w, p);
    else if (p->mode == M_KEYS)
        keys_draw(w);
    else if (p->mode == M_PROG)
        prog_draw(w, p);
}
/* Asks for the name and saves. 1 = saved */
static int psave(char *path, int ask) {
    char n[VFS_PATH], q[VFS_PATH];
    if (path[0])
        strlcpy_(n, path, VFS_PATH);
    else
        ksnprintf(n, VFS_PATH, "%s/%s", fsx_home(), icon ? "icon.png" : TR("bild.png", "picture.png"));
    int l = (int)strlen(n);
    if (l > 4 && !strcmp(n + l - 4, ".vwp")) /* old pictures are saved as PNG from now on */
        memcpy(n + l - 4, ".png", 5);
    if ((ask || !path[0]) &&
        !dlg_input(TR("Speichern", "Save"),
                   icon ? TR("Pfad und Name (spiel.png neben spiel.bas oder spiel.c):",
                             "Path and name (game.png next to game.bas or game.c):")
                        : TR("Pfad und Dateiname:", "Path and file name:"),
                   n, VFS_PATH - 1))
        return 0;
    l = (int)strlen(n);
    if (l < 5 || strcmp(n + l - 4, ".png")) /* always a .png at the end */
        strlcpy_(n + l, ".png", VFS_PATH - l);
    if (vfs_norm(fsx_home(), n, q, VFS_PATH))
        return 0;
    static u8 b[PNGH * (PNGW + 1) + 8 * 1024];
    long bn = png_make(cv, b);
    int r = fsx_write(q, b, (u64)bn, fs_now());
    if (r) {
        dlg_msg(TR("Speichern", "Save"), vfs_errstr(r, cfg_lang));
        return 0;
    }
    strlcpy_(path, q, VFS_PATH);
    return 1;
}
/* The icon goes to a program of the overview: it shows it from now on in place of its own */
static int icon_give(paint_t *p, int k) {
    int r = prog_icon_set(ie[k].key, cv);
    if (r) {
        dlg_msg(TR("Icon", "Icon"), vfs_errstr(r, cfg_lang));
        return 0;
    }
    memcpy(ie[k].px, cv, IW * IW);
    ie[k].over = 1;
    if (p->key[0] && !strcmp(p->key, ie[k].key))
        p->dirty = 0;
    return 1;
}
/* Opens a picture: a PNG made by Paint or an old .vwp exactly, a small picture as an icon, any
 * other picture as a start to paint over (it gets a new name when saved) */
static void pload(paint_t *p, const char *n) {
    static u8 t[WSZ];
    int r = wfile(n, t), own = !r;
    got_icon = 0;
    if (r == VE_FORMAT) {
        own_png = 0;
        r = pimport(n, t);
        own = own_png;
    }
    if (r) {
        dlg_msg(TR("Malen", "Paint"), vfs_errstr(r, cfg_lang));
        return;
    }
    set_mode(p, got_icon);
    p->key[0] = 0;
    memcpy(cv, t, WSZ);
    undo_save();
    if (own || got_icon)
        strlcpy_(p->path, n, VFS_PATH);
    else
        p->path[0] = 0;
    p->dirty = !own;
}
static void popen_(paint_t *p) {
    char n[VFS_PATH];
    if (dlg_pick(TR("Bild öffnen", "Open image"), n, VFS_PATH))
        pload(p, n);
}
static void choose(paint_t *p, int what) {
    p->mode = what;
    p->top = 0;
    if (what == M_COL) {
        p->sel = 0;
        for (int i = 0; i < NCL; i++)
            if (CL[i].c == p->col)
                p->sel = i + icon;
    } else if (what == M_SIZE)
        p->sel = p->size - 1;
    else if (what == M_ALL) {
        p->gc = 0, p->gr = 1;
        for (int y = 0; y < 8; y++)
            for (int x = 0; x < 36; x++)
                if (gridc(x, y) == p->col)
                    p->gc = x, p->gr = y;
    }
}
/* the list of programs for one of the three: change an icon, give one, back to the original */
/* Every icon of the overview as a PNG of 24x24 in /home/Icons: to look at, change and use again */
static void icons_export(void) {
    nie = prog_icons(ie, MAXIE);
    char d[VFS_PATH], a[VFS_PATH];
    ksnprintf(d, VFS_PATH, "%s/Icons", fsx_home());
    fsx_mkdir(d, fs_now());
    int oi = icon, ow = PW, oh = PH, c = 0, err = 0;
    icon = 1, PW = PH = IW; /* png_make makes an icon */
    static u8 b[4096];
    for (int i = 0; i < nie; i++) {
        if (!ie[i].has && !ie[i].over)
            continue;
        char nm[32];
        int k = 0;
        for (const char *q = ie[i].title; *q && k < 30; q++) /* a file name from the title */
            nm[k++] = (*q >= 'a' && *q <= 'z') || (*q >= 'A' && *q <= 'Z') || (*q >= '0' && *q <= '9') ||
                              *q == '-' || *q == '_' || *q == ' '
                          ? *q
                          : '-';
        nm[k] = 0;
        ksnprintf(a, VFS_PATH, "%s/%s.png", d, nm);
        if (fsx_write(a, b, (u64)png_make(ie[i].px, b), fs_now()))
            err++;
        else
            c++;
    }
    icon = oi, PW = ow, PH = oh;
    char m[120];
    ksnprintf(m, sizeof m, TR("%d Icons liegen jetzt in %s.%s", "%d icons are now in %s.%s"), c, d,
              err ? TR(" Einige ließen sich nicht speichern.", " Some could not be saved.") : "");
    dlg_msg(TR("Icons", "Icons"), m);
}
static void prog_list(paint_t *p, int act) {
    if (act == PA_GIVE && !icon) {
        dlg_msg(TR("Icon", "Icon"), TR("Erst ein Icon malen: Neues Icon (I) oder das Icon eines Programms.",
                                       "Paint an icon first: New icon (I) or the icon of a program."));
        return;
    }
    nie = prog_icons(ie, MAXIE);
    if (nie < 0)
        nie = 0;
    nl = 0;
    for (int i = 0; i < nie; i++)
        if (act != PA_RESET || ie[i].over)
            lix[nl++] = i;
    p->act = act;
    p->mode = M_PROG;
    p->sel = p->top = 0;
    for (int i = 0; i < nl; i++)
        if (p->key[0] && !strcmp(ie[lix[i]].key, p->key))
            p->sel = i;
}
static int psave(char *path, int ask);
static void prog_enter(paint_t *p) {
    if (!nl) {
        p->mode = M_NONE;
        return;
    }
    icon_ent *e = &ie[lix[p->sel]];
    char q[96];
    if (p->act == PA_EDIT) {
        if (p->dirty) {
            int c = dlg_savechoice();
            if (c == 0 || (c == 1 && !psave(p->path, 0)))
                return;
        }
        set_mode(p, 1);
        memset(cv, 0, WSZ);
        if (e->has || e->over)
            memcpy(cv, e->px, IW * IW);
        undo_save();
        strlcpy_(p->key, e->key, 32);
        strlcpy_(p->ktitle, e->title, 24);
        p->path[0] = 0;
        p->dirty = 0;
        p->mode = M_NONE;
    } else if (p->act == PA_GIVE) {
        ksnprintf(q, 96, TR("Dieses Icon für \"%s\" nehmen?", "Use this icon for \"%s\"?"), e->title);
        if (dlg_confirm(TR("Icon geben", "Give icon"), q) && icon_give(p, lix[p->sel]))
            p->mode = M_NONE;
    } else {
        ksnprintf(q, 96, TR("\"%s\" bekommt sein eigenes Icon zurück?", "\"%s\" gets its own icon back?"),
                  e->title);
        if (!dlg_confirm(TR("Original-Icon", "Original icon"), q))
            return;
        int r = prog_icon_set(e->key, 0);
        if (r)
            dlg_msg(TR("Icon", "Icon"), vfs_errstr(r, cfg_lang));
        p->mode = M_NONE;
    }
}
static void pa_key(win_t *w, key_t k) {
    paint_t *p = w->st;
    int K = k.key;
    if (p->mode == M_PROG) {
        if (K == K_UP && p->sel > 0)
            p->sel--;
        else if (K == K_DOWN && p->sel < nl - 1)
            p->sel++;
        else if (K == K_PGUP)
            p->sel = p->sel > 8 ? p->sel - 8 : 0;
        else if (K == K_PGDN)
            p->sel = p->sel + 8 < nl ? p->sel + 8 : (nl ? nl - 1 : 0);
        else if (K == K_HOME)
            p->sel = 0;
        else if (K == K_END)
            p->sel = nl ? nl - 1 : 0;
        else if (K == K_ENTER)
            prog_enter(p);
        return;
    }
    if (p->mode != M_NONE) { /* one of the small windows is open */
        int n = p->mode == M_COL ? NCL + 2 + icon : 3;
        if (p->mode == M_KEYS) {
            if (K == K_F1 || K == K_ENTER)
                p->mode = M_NONE;
        } else if (p->mode == M_ALL) {
            if (K == K_LEFT && p->gc)
                p->gc--;
            else if (K == K_RIGHT && p->gc < 35)
                p->gc++;
            else if (K == K_UP && p->gr)
                p->gr--;
            else if (K == K_DOWN && p->gr < 7)
                p->gr++;
            while (gridc(p->gc, p->gr) < 0)
                p->gc--;
            if (K == K_ENTER) {
                p->col = gridc(p->gc, p->gr);
                p->mode = M_NONE;
            }
        } else {
            if (K == K_UP && p->sel > 0)
                p->sel--;
            else if (K == K_DOWN && p->sel < n - 1)
                p->sel++;
            else if (K == K_PGUP)
                p->sel = p->sel > 8 ? p->sel - 8 : 0;
            else if (K == K_PGDN)
                p->sel = p->sel + 8 < n ? p->sel + 8 : n - 1;
            else if (K == K_HOME)
                p->sel = 0;
            else if (K == K_END)
                p->sel = n - 1;
            else if (K == K_ENTER) {
                if (p->mode == M_SIZE) {
                    p->size = p->sel + 1;
                    p->mode = M_NONE;
                } else if (p->sel == NCL + icon)
                    choose(p, M_ALL);
                else if (p->sel == NCL + icon + 1) {
                    p->mode = M_NONE;
                    p->pick = 1;
                } else {
                    p->col = icon && p->sel == 0 ? 0 : CL[p->sel - icon].c;
                    p->mode = M_NONE;
                }
            }
        }
        return;
    }
    if (K >= K_MENU && K < K_MENU + 18) { /* the menu: the same as the keys */
        /* in the order of the menu: File, Tools, Icon, Keys (Info is handled by Violyx) */
        static const u16 mk[] = {'n', 'o', 's', 'S', K_TAB, 'p', 'w', 'd', 'f', 'u',
                                 'i', 5, 1, 2, 3, 4, K_F1, 0};
        K = mk[K - K_MENU];
        if (K == 5) { /* the picture as a PNG somewhere, without changing what it belongs to */
            char n[VFS_PATH];
            strlcpy_(n, p->key[0] ? "" : p->path, VFS_PATH);
            if (p->key[0]) /* the icon of a program: a file named after it */
                ksnprintf(n, VFS_PATH, "%s/%s.png", fsx_home(), p->ktitle);
            psave(n, 1);
            return;
        }
        if (K == 4) {
            icons_export();
            return;
        }
        if (K >= 1 && K <= 3) {
            prog_list(p, K == 1 ? PA_EDIT : K == 2 ? PA_GIVE : PA_RESET);
            return;
        }
        if (K == 'S') {
            if (psave(p->path, 1)) {
                p->dirty = 0;
                p->key[0] = 0; /* from now on a file of its own */
            }
            return;
        }
    }
    if (p->pick) { /* the pipette: only moving, taking and cancelling */
        if (K == ' ' || K == K_ENTER || K == 'p' || K == 'P') {
            p->col = cv[p->py * PW + p->px];
            p->pick = 0;
            return;
        }
        if (K != K_LEFT && K != K_RIGHT && K != K_UP && K != K_DOWN)
            return;
    }
    int nx = p->px, ny = p->py;
    if (K == K_LEFT && nx)
        nx--;
    else if (K == K_RIGHT && nx < PW - 1)
        nx++;
    else if (K == K_UP && ny)
        ny--;
    else if (K == K_DOWN && ny < PH - 1)
        ny++;
    if (nx != p->px || ny != p->py) {
        p->px = nx;
        p->py = ny;
        /* paints with the pen down, or while Space is held (scan code 0x39) */
        int held = !p->pick && key_down(0x39);
        if (ticks - p->st_t > 70)
            p->stroke = 0;
        if (held)
            p->st_t = ticks;
        if (held && !p->stroke) {
            undo_save();
            p->stroke = 1;
        }
        if (!held)
            p->stroke = 0;
        if (!p->pick && (p->pen || held))
            dab(p);
        return;
    }
    if (K >= 'A' && K <= 'Z')
        K += 32;
    switch (K) {
        case K_F1:
            p->mode = M_KEYS;
            break;
        case K_TAB:
            choose(p, M_COL);
            break;
        case 'w':
            choose(p, M_SIZE);
            break;
        case 'p':
            p->pick = 1;
            break;
        case 'd':
            p->pen = !p->pen;
            if (p->pen) {
                undo_save();
                dab(p);
            }
            break;
        case ' ': /* held down it repeats: one undo for the whole stroke */
            if (ticks - p->st_t > 70)
                p->stroke = 0;
            p->st_t = ticks;
            if (!p->stroke)
                undo_save();
            p->stroke = 1;
            dab(p);
            break;
        case 'f':
            undo_save();
            pf_fill(cv, p->px, p->py, (u8)p->col);
            p->dirty = 1;
            break;
        case 'u': {
            static u8 t[WSZ];
            memcpy(t, cv, WSZ);
            memcpy(cv, und, WSZ);
            memcpy(und, t, WSZ);
            p->dirty = 1;
            break;
        }
        case 'n':
        case 'i': /* a new picture is black, a new icon transparent */
            if (p->dirty) {
                int c = dlg_savechoice();
                if (c == 0 || (c == 1 && !psave(p->path, 0)))
                    break;
            }
            set_mode(p, K == 'i');
            memset(cv, K == 'i' ? 0 : 16, WSZ);
            undo_save();
            p->path[0] = 0;
            p->key[0] = 0;
            p->dirty = 0;
            break;
        case 'o':
            popen_(p);
            break;
        case 's':
            if (p->key[0]) { /* the icon of a program: it shows the change right away */
                for (int i = 0; i < nie; i++)
                    if (!strcmp(ie[i].key, p->key))
                        icon_give(p, i);
            } else if (psave(p->path, 0))
                p->dirty = 0;
            break;
    }
}
/* Esc: first closes a small window, then asks about saving */
static int pa_close(win_t *w) {
    paint_t *p = w->st;
    if (p->pick) {
        p->pick = 0;
        return 0;
    }
    if (p->mode == M_ALL) {
        p->mode = M_COL;
        return 0;
    }
    if (p->mode != M_NONE) {
        p->mode = M_NONE;
        return 0;
    }
    if (!p->dirty)
        return 1;
    int c = dlg_savechoice();
    if (c == 0)
        return 0;
    if (c == 2)
        return 1;
    if (p->key[0]) {
        for (int i = 0; i < nie; i++)
            if (!strcmp(ie[i].key, p->key))
                return icon_give(p, i);
        return 0;
    }
    return psave(p->path, 0);
}
static const app_t pa_app = {pa_draw, pa_key, 0, pa_close, 0, 0};
/* Files hands over another picture while Paint runs */
void prog_reopen(void) {
    char a[VFS_PATH];
    if (!sys_arg(a, VFS_PATH))
        return;
    if (P_.dirty) {
        int c = dlg_savechoice();
        if (c == 0 || (c == 1 && !psave(P_.path, 0)))
            return;
    }
    pload(&P_, a);
}
void prog_main(void) {
    paint_t *p = &P_;
    p->px = PW / 2;
    p->py = PH / 2;
    p->col = 196;
    p->size = 1;
    memset(cv, 16, WSZ); /* a new picture is black */
    undo_save();
    vx_sys(23, 8, 1, 0); /* F1 shows the keys of Paint */
    win_t *w = win_open(TR("Malen", "Paint"), 0, 0, PW + 2, PH / 2 + 3, &pa_app, p);
    win_zoom(w); /* as big as the screen allows, the bars stay */
    char a[VFS_PATH];
    if (sys_arg(a, VFS_PATH)) /* opened from Files */
        pload(p, a);
    win_menu(w, TR("Malen", "Paint"),
             TR("Datei|>Neues Bild (N)|>Öffnen ... (O)|>Speichern (S)|>Speichern unter ...|Werkzeug|"
                ">Farbe ... (Tab)|>Pipette (P)|>Strichstärke ... (W)|>Stift ab/auf (D)|>Fläche füllen (F)|"
                ">Rückgängig (U)|Icon|>Neues Icon (I)|>Als PNG-Datei speichern ...|>Icon eines Programms ändern ...|>Icon einem Programm geben ...|"
                ">Original-Icon zurück ...|>Alle Icons als PNG speichern|Tasten (F1)|*Info",
                "File|>New image (N)|>Open ... (O)|>Save (S)|>Save as ...|Tools|>Colour ... (Tab)|"
                ">Pipette (P)|>Line width ... (W)|>Pen down/up (D)|>Fill area (F)|>Undo (U)|Icon|>New icon (I)|"
                ">Save as a PNG file ...|"
                ">Change the icon of a program ...|>Give the icon to a program ...|>Back to the original icon ...|"
                ">Save all icons as PNG|Keys (F1)|*Info"));
}
#endif
