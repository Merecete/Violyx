#include "os.h"
/* Text desktop: shadow buffer, windows, menu bar, dialogs. Keyboard only. */
#define MAXWIN 72 /* the spindle shows them in up to nine views of eight */
enum {
    A_DESK = AT(C_WALL, C_DESK),
    A_SEL = AT(C_SEL, C_GLOW),
    A_SELK = AT(C_SEL, C_HOT),
    A_FR = AT(C_PANEL, C_NEON),
    A_FRI = AT(C_PANEL, C_DIM),
    A_TIT = AT(C_PANEL, C_GLOW),
    A_DLG = AT(C_RAISE, C_LAV),
    A_DLGF = AT(C_RAISE, C_NEON),
    A_DLGT = AT(C_RAISE, C_GLOW),
    A_IN = AT(C_VOID, C_GLOW),
    A_SHD = AT(C_SHADOW, C_VOID)
};
/* The bars at the top and bottom. The schemes Dark, Light and Yellow draw them in C_SOFT with the
 * text in C_PANEL (black on white, white on black, black on yellow), every other one in C_RAISE. */
static int bw_scheme;
#define A_BAR  (bw_scheme ? AT(C_SOFT, C_PANEL) : AT(C_RAISE, C_LAV))
#define A_BARK (bw_scheme ? AT(C_SOFT, C_HOT) : AT(C_RAISE, C_HOT))
#define A_BARV (bw_scheme ? AT(C_SOFT, C_VIOLET) : AT(C_RAISE, C_NEON))
#define MAXW 240
#define MAXH 100
int scr_w = 80, scr_h = 25;
static u32 sb[MAXH][MAXW], pv[MAXH][MAXW];
static win_t wins[MAXWIN];
static win_t *z[MAXWIN];
static int nw;
static int cx = -1, cy = -1;

void put(int x, int y, u8 c, u8 a) {
    if (x >= 0 && y >= 0 && x < W && y < H)
        sb[y][x] = (u32)c | (u32)(a & 15) << 8 | (u32)(a >> 4) << 16 | (u32)ui_fixed << 24;
}
void put8(int x, int y, u8 c, u8 fg, u8 bg) {
    if (x >= 0 && y >= 0 && x < W && y < H)
        sb[y][x] = (u32)c | (u32)fg << 8 | (u32)bg << 16 | (u32)ui_fixed << 24;
}
static int u8dec(const char **s) {
    const u8 *p = (const u8 *)*s;
    u8 c = *p++;
    int r = c;
    if (c == 0xC3) {
        u8 d = *p++;
        switch (d) {
            case 0xA4:
                r = 0x84;
                break;
            case 0xB6:
                r = 0x94;
                break;
            case 0xBC:
                r = 0x81;
                break;
            case 0x84:
                r = 0x8E;
                break;
            case 0x96:
                r = 0x99;
                break;
            case 0x9C:
                r = 0x9A;
                break;
            case 0x9F:
                r = 0xE1;
                break;
            default:
                r = '?';
        }
    } else if (c == 0xC2) {
        u8 d = *p++;
        r = d == 0xA7 ? 0x15 : d == 0xB0 ? 0xF8 : '?';
    }
    *s = (const char *)p;
    return r;
}
void text(int x, int y, u8 a, const char *s) {
    while (*s) {
        put(x++, y, u8dec(&s), a);
    }
}
void fill(int x, int y, int w, int h, u8 c, u8 a) {
    for (int j = 0; j < h; j++)
        for (int i = 0; i < w; i++)
            put(x + i, y + j, c, a);
}
/* Graphics output: character grid on the framebuffer, only changed cells are drawn */
#include "font.h"
#include "datefmt.h"
static u8 *fb;
static u32 fbw, fbh, fbp, fbb, fbr, fbg, fbl;
static int sc = 1, ox, oy, force = 1, pcx = -1, pcy = -1;
static u32 col[256], colv[16]; /* colv: the violet colours 0-15 for programs and pictures */
static u32 coll[16];           /* colv with the colours of the logo, cells with bit 25 */
static u32 colk;               /* key letters and version in the bars of the Red scheme */
/* The logo: five rows from pink to deep violet, and its shadow. They take the places of colours
 * the logo pictures do not use otherwise (see os.h, L_ROW1 ...). */
static const u8 logo_rgb[6][4] = {{L_ROW1, 0xFB, 0x00, 0xBB}, {L_ROW2, 0xEB, 0x00, 0xB3},
                                  {L_ROW3, 0xCA, 0x02, 0xB5}, {L_ROW4, 0x98, 0x1E, 0xC9},
                                  {L_ROW5, 0x48, 0x11, 0x87}, {L_SHADE, 0x16, 0x0E, 0x25}};
int ui_fixed; /* cells drawn while set keep the violet colours whatever the colour scheme */
static u8 pal[16][3];
static int plevel = 16;
static inline void px(u8 *d, u32 c) {
    if (fbb == 4)
        *(u32 *)d = c;
    else
        memcpy(d, &c, fbb);
}
/* Picture cells: with bit 31 set, a cell holds no character but a 4x8-pixel piece of a picture.
 * Windows, dialogs and shadows keep working as usual, only the drawing of the cell differs.
 * Ids 1-223 go to programs (gfx_newid), 224-239 to the icons of the program overview, 250 is the
 * background picture. */
#define GN 32
#define HALF_CH 0x04000000u /* upper half in the shadow colour, see shadow() */
#define BAR_KEY 0x08000000u /* text in the accent of the bars (colk), see bar_put() */
#define HALF_PX 0x00000002u
static struct {
    u8 id;
    const u8 *px;
    int stride;
} gt[GN];
static int gn, gnext;
static u8 gid;
u8 gfx_newid(void) {
    if (++gid == 0 || gid >= 224)
        gid = 1;
    return gid;
}
static int gslot(u8 id, const u8 *px, int stride) {
    for (int i = 0; i < gn; i++)
        if (gt[i].id == id) {
            gt[i].px = px;
            gt[i].stride = stride;
            return 1;
        }
    int i;
    if (gn < GN)
        i = gn++;
    else { /* the oldest goes, but never the fixed ids of the system (background, icons) */
        do {
            i = gnext;
            gnext = (gnext + 1) % GN;
        } while (gt[i].id >= 224);
    }
    gt[i].id = id;
    gt[i].px = px;
    gt[i].stride = stride;
    return 1;
}
static void gcell(int x, int y, u32 v) {
    u8 id = (u8)(v >> 23);
    int ix = (v >> 8) & 255, iy = (v >> 16) & 127;
    const u8 *p = 0;
    int st = 0;
    for (int i = 0; i < gn; i++)
        if (gt[i].id == id) {
            p = gt[i].px;
            st = gt[i].stride;
        }
    int cw_ = 8 * sc, ch_ = 16 * sc, bs = 2 * sc;
    const u32 *lo = (v & 1) ? colv : col; /* bit 0: fixed violet colours */
    for (int r = 0; r < ch_; r++) {
        u8 *q = fb + (oy + y * ch_ + r) * fbp + (ox + x * cw_) * fbb;
        const u8 *row = p ? p + (u64)iy * 8 * st + (u64)(r / bs) * st + ix * 4 : 0;
        for (int k = 0; k < cw_; k++) {
            u8 i = row ? row[k / bs] : 2;
            u32 c = (v & HALF_PX) && r < ch_ / 2 ? col[A_SHD >> 4] : i < 16 ? lo[i] : col[i];
            px(q, c);
            q += fbb;
        }
    }
}
void gfx_forget(u8 id) {
    for (int i = 0; i < gn; i++)
        if (gt[i].id == id)
            gt[i].px = 0;
    /* the cells on the screen showed the old picture: they are drawn again even when the next
     * picture uses the same id and places (a new background over the old one) */
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++)
            if (pv[y][x] >> 31 && (u8)(pv[y][x] >> 23 & 255) == id)
                pv[y][x] = 0;
}
void gput(int x, int y, u8 id, const u8 *px, int stride, int ix, int iy) {
    if (x >= 0 && y >= 0 && x < W && y < H) {
        gslot(id, px, stride);
        sb[y][x] = 0x80000020u | (u32)(ui_fixed & 1) | (u32)(ix & 255) << 8 |
                   (u32)(iy & 127) << 16 | (u32)id << 23;
    }
}
void cputg(win_t *w, int x, int y, u8 id, const u8 *px, int stride, int ix, int iy) {
    if (x >= 0 && y >= 0 && x < cw(w) && y < ch(w))
        gput(w->x + 1 + x, w->y + 1 + y, id, px, stride, ix, iy);
}
static void cell(int x, int y, u32 v, int ul) {
    if (v >> 31) {
        gcell(x, y, v);
        return;
    }
    const u8 *g = font[v & 0xFF];
    /* bit 24: fixed violet colours, bit 25: those of the logo */
    const u32 *lo = (v >> 25) & 1 ? coll : (v >> 24) & 1 ? colv : col;
    u8 fi = (v >> 8) & 255, bi = (v >> 16) & 255;
    u32 fg = v & BAR_KEY ? colk : fi < 16 ? lo[fi] : col[fi], bg = bi < 16 ? lo[bi] : col[bi];
    u32 sfg = col[cfg_scheme ? C_SHADOW : A_SHD & 15], sbg = col[A_SHD >> 4];
    for (int r = 0; r < 16; r++) {
        u8 bits = (ul && r >= 14) ? 0xFF : g[r];
        if ((v & HALF_CH) && r == 0) {
            fg = sfg, bg = sbg;
        } else if ((v & HALF_CH) && r == 8) {
            fg = v & BAR_KEY ? colk : fi < 16 ? lo[fi] : col[fi];
            bg = bi < 16 ? lo[bi] : col[bi];
        }
        for (int s = 0; s < sc; s++) {
            u8 *d = fb + (oy + (y * 16 + r) * sc + s) * fbp + (ox + x * 8 * sc) * fbb;
            for (int c = 0; c < 8; c++) {
                u32 k = (bits & (0x80 >> c)) ? fg : bg;
                for (int t = 0; t < sc; t++) {
                    px(d, k);
                    d += fbb;
                }
            }
        }
    }
}
static void present(void) {
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            int cur = x == cx && y == cy, was = x == pcx && y == pcy;
            if (force || sb[y][x] != pv[y][x] || cur != was) {
                pv[y][x] = sb[y][x];
                cell(x, y, sb[y][x], cur);
            }
        }
    pcx = cx;
    pcy = cy;
    force = 0;
}
void ui_screen(u8 **f, u32 *p, u32 *bpp, u32 *rs, u32 *gs, u32 *bs, int *x, int *y, int *w,
               int *h) {
    *f = fb;
    *p = fbp;
    *bpp = fbb * 8;
    *rs = fbr;
    *gs = fbg;
    *bs = fbl;
    *x = ox;
    *y = oy;
    *w = W * 8 * sc;
    *h = H * 16 * sc;
}
void fb_init(void *a, u32 w, u32 h, u32 p, u32 bpp, u32 rs, u32 gs, u32 bs) {
    fb = a;
    fbw = w;
    fbh = h;
    fbp = p;
    fbb = bpp / 8;
    fbr = rs;
    fbg = gs;
    fbl = bs;
    sc = w / 640 < h / 400 ? w / 640 : h / 400;
    if (sc < 1)
        sc = 1;
    W = w / (8 * sc);
    H = h / (16 * sc);
    if (W > MAXW)
        W = MAXW;
    if (H > MAXH)
        H = MAXH;
    ox = (w - W * 8 * sc) / 2;
    oy = (h - H * 16 * sc) / 2;
    memset(a, 0, (u64)p * h);
}
/* Every frame is one thin line in the middle of the cells; active and inactive windows only
 * differ in colour. (dbl is left from the double frames of earlier versions.) */
static void frame(int x, int y, int w, int h, int dbl, u8 a) {
    (void)dbl;
    put(x, y, 0xDA, a);
    put(x + w - 1, y, 0xBF, a);
    put(x, y + h - 1, 0xC0, a);
    put(x + w - 1, y + h - 1, 0xD9, a);
    for (int i = 1; i < w - 1; i++) {
        put(x + i, y, 0xC4, a);
        put(x + i, y + h - 1, 0xC4, a);
    }
    for (int i = 1; i < h - 1; i++) {
        put(x, y + i, 0xB3, a);
        put(x + w - 1, y + i, 0xB3, a);
    }
}
/* The shadow: one column right of the box and half a row under it (8 pixels each way). The
 * half row keeps what is there and only marks the cell: bit 26 for characters, bit 1 for
 * picture cells; the upper half of such a cell is drawn in the shadow colour. */
static void shadow(int x, int y, int w, int h) {
    for (int i = 0; i < h - 1; i++) {
        int X = x + w, Y = y + 1 + i;
        if (X < W && Y < H)
            sb[Y][X] = (sb[Y][X] >> 31 ? ' ' : sb[Y][X] & 0xFF) | (u32)(A_SHD & 15) << 8 |
                       (u32)(A_SHD >> 4) << 16;
        if (cfg_scheme && X < W && Y < H) /* every scheme but Default: a solid shadow */
            sb[Y][X] = ' ' | (u32)C_SHADOW << 8 | (u32)C_SHADOW << 16;
    }
    for (int i = 1; i < w + 1; i++) {
        int X = x + i, Y = y + h;
        if (X < W && Y < H - 1) /* not on the bar at the bottom */
            sb[Y][X] |= sb[Y][X] >> 31 ? HALF_PX : HALF_CH;
    }
}

/* Drawing inside a window */
static win_t *clip;
int cw(win_t *w) {
    return w->w - 2;
}
int ch(win_t *w) {
    return w->h - 2;
}
void cput(win_t *w, int x, int y, u8 c, u8 a) {
    if (x >= 0 && y >= 0 && x < cw(w) && y < ch(w))
        put(w->x + 1 + x, w->y + 1 + y, c, a);
}
void ctext(win_t *w, int x, int y, u8 a, const char *s) {
    while (*s) {
        cput(w, x++, y, u8dec(&s), a);
    }
}
void cput8(win_t *w, int x, int y, u8 c, u8 fg, u8 bg) {
    if (x >= 0 && y >= 0 && x < cw(w) && y < ch(w))
        put8(w->x + 1 + x, w->y + 1 + y, c, fg, bg);
}
void cfill(win_t *w, u8 a) {
    fill(w->x + 1, w->y + 1, cw(w), ch(w), ' ', a);
}

/* Windows */
int win_full(void) {
    return nw == MAXWIN;
}
win_t *win_top(void) {
    return nw ? z[nw - 1] : 0;
}
win_t *win_open(const char *t, int x, int y, int w, int h, const app_t *a, void *st) {
    if (nw == MAXWIN) {
        dlg_msg(TR("Hinweis", "Notice"), TR("Zu viele offene Fenster.", "Too many open windows."));
        return 0;
    }
    win_t *p = 0;
    for (int i = 0; i < MAXWIN; i++)
        if (!wins[i].app) {
            p = &wins[i];
            break;
        }
    memset(p, 0, sizeof *p);
    (void)x;
    (void)y;
    if (w > W)
        w = W;
    if (h > H - 2)
        h = H - 2;
    p->x = (W - w) / 2;
    p->y = 1 + (H - 2 - h) / 2;
    p->w = w;
    p->h = h;
    p->app = a;
    p->st = st;
    strlcpy_(p->title, t, 40);
    p->amenu[0] = 0;
    p->aname[0] = 0;
    if (p->x + w > W)
        p->x = W - w;
    if (p->y + h > H - 1)
        p->y = H - 1 - h;
    z[nw++] = p;
    return p;
}
void win_close(win_t *w) {
    if (w->app->can_close && !w->app->can_close(w))
        return;
    if (w->app->destroy)
        w->app->destroy(w);
    int i = 0;
    for (; i < nw; i++)
        if (z[i] == w)
            break;
    for (; i < nw - 1; i++)
        z[i] = z[i + 1];
    nw--;
    w->app = 0;
}
void win_raise(win_t *w) {
    int i = 0;
    for (; i < nw; i++)
        if (z[i] == w)
            break;
    if (i == nw)
        return;
    for (; i < nw - 1; i++)
        z[i] = z[i + 1];
    z[nw - 1] = w;
}
void win_next(void) {
    if (nw < 2)
        return;
    win_t *t = z[nw - 1];
    for (int i = nw - 1; i > 0; i--)
        z[i] = z[i - 1];
    z[0] = t;
}
void win_zoom(win_t *w) {
    if (w->zoomed) {
        w->x = w->sx;
        w->y = w->sy;
        w->w = w->sw;
        w->h = w->sh;
        w->zoomed = 0;
    } else {
        w->sx = w->x;
        w->sy = w->y;
        w->sw = w->w;
        w->sh = w->h;
        w->x = 0;
        w->y = 1;
        w->w = W;
        w->h = H - 2;
        w->zoomed = 1;
    }
}
void win_title(win_t *w, const char *t) {
    strlcpy_(w->title, t, 40);
}
/* Recolours the frame, title and foot just drawn with the program's own colours (XZN takes
 * those of its colour theme): every cell of the border keeps its character. */
static void own_frame(win_t *w, int active) {
    u8 ln = active ? w->ownframe[0] : w->ownframe[1], bg = w->ownframe[2], ti = w->ownframe[3];
    for (int x = w->x; x < w->x + w->w; x++)
        for (int k = 0; k < 2; k++) {
            int y = k ? w->y + w->h - 1 : w->y;
            if (x < 0 || x >= W || y < 0 || y >= H)
                continue;
            u8 c = (u8)sb[y][x];
            int line = c == 0xC4 || c == 0xDA || c == 0xBF || c == 0xC0 || c == 0xD9;
            put8(x, y, c, line || !active ? ln : (k ? ln : ti), bg);
        }
    for (int y = w->y + 1; y < w->y + w->h - 1; y++)
        for (int k = 0; k < 2; k++) {
            int x = k ? w->x + w->w - 1 : w->x;
            if (x >= 0 && x < W && y >= 0 && y < H)
                put8(x, y, (u8)sb[y][x], ln, bg);
        }
}
static void draw_win(win_t *w, int active) {
    u8 a = active ? A_FR : A_FRI;
    int of = ui_fixed;
    ui_fixed = w->fixed;
    fill(w->x, w->y, w->w, w->h, ' ', AT(C_PANEL, C_LAV));
    w->cur = 0;
    clip = w;
    w->app->draw(w);
    /* the frame, the title and the foot follow the colour scheme also around a program that keeps
     * its own violet colours inside (games, XZN): every window then has the same frame */
    ui_fixed = of;
    frame(w->x, w->y, w->w, w->h, active, a);
    char t[42];
    ksnprintf(t, 42, " %s ", w->title);
    int l = 0;
    for (const char *s = t; *s; l++)
        u8dec(&s);
    if (l > w->w - 4)
        l = w->w - 4;
    text(w->x + (w->w - l) / 2, w->y, active ? A_TIT : a, t);
    if (active && w->foot[0])
        text(w->x + 2, w->y + w->h - 1, a, w->foot);
    if (w->ownframe[0]) /* a frame of its own: the same cells in the colours of the program */
        own_frame(w, active);
    ui_fixed = of;
    if (!w->zoomed && !w->full)
        shadow(w->x, w->y, w->w, w->h);
    if (active && w->cur) {
        cx = w->x + 1 + w->cx;
        cy = w->y + 1 + w->cy;
    }
}

/* Menu */
typedef struct {
    const char *de, *en;
    void (*fn)(void);
    const char *hkde, *hken;
} mi;
#define MT(m) TR((m).de, (m).en)
#define MK(m) TR((m).hkde, (m).hken)
static void a_close(void) {
    if (win_top())
        win_close(win_top());
}
void win_place(win_t *w, int x, int y, int cols, int rows) {
    if (cols < 0) {
        if (!w->zoomed)
            win_zoom(w);
        return;
    }
    if (w->zoomed)
        win_zoom(w);
    if (cols + 2 > W)
        cols = W - 2;
    if (rows + 2 > H - 2)
        rows = H - 4;
    if (cols < 4)
        cols = 4;
    if (rows < 1)
        rows = 1;
    w->w = cols + 2;
    w->h = rows + 2;
    /* no position given: bottom right, like Windows > bottom right */
    w->x = x < 0 ? W - w->w : x;
    w->y = y < 0 ? H - 1 - w->h : y;
}
void win_resize(win_t *w, int cols, int rows) {
    if (cols + 2 > W)
        cols = W - 2;
    if (rows + 2 > H - 2)
        rows = H - 4;
    if (cols < 4)
        cols = 4;
    if (rows < 1)
        rows = 1;
    w->w = cols + 2;
    w->h = rows + 2;
    w->x = (W - w->w) / 2;
    w->y = 1 + (H - 2 - w->h) / 2;
}
static void a_zoom(void) {
    if (win_top())
        win_zoom(win_top());
}
int ui_quitting;
int ui_can_quit(void) {
    ui_quitting = 1;
    for (int i = nw - 1; i >= 0; i--)
        if (z[i]->app->can_close && !z[i]->app->can_close(z[i])) {
            ui_quitting = 0;
            return 0;
        }
    ui_quitting = 0;
    return 1;
}
u32 ui_rgb(int i) {
    i &= 15;
    return (u32)pal[i][0] << 16 | (u32)pal[i][1] << 8 | pal[i][2];
}
static void a_reboot(void) {
    /* first the question, then the programs: they may close for good when asked */
    if (dlg_confirm(TR("Neustart", "Restart"),
                    TR("Violyx jetzt neu starten?", "Restart Violyx now?")) &&
        ui_can_quit())
        reboot();
}
static void a_off(void) {
    if (dlg_confirm(TR("Ausschalten", "Shut down"),
                    TR("Violyx jetzt beenden?", "Shut down Violyx now?")) &&
        ui_can_quit())
        poweroff();
}
static void a_update(void) {
    app_update(0);
}
static const mi m_sys[] = {{"Hilfe", "Help", app_help, "F1", "F1"},
                           {"Über Violyx", "About Violyx", dlg_about, 0, 0},
                           {"Einstellungen", "Settings", app_settings, 0, 0},
                           {"Systeminfo", "System info", app_info, 0, 0},
                           {"Aktualisieren", "Update", a_update, 0, 0},
                           {"Installieren", "Install", app_install, 0, 0},
                           {"Partitionen", "Partitions", app_parts, 0, 0},
                           {"Neustart", "Restart", a_reboot, "Strg+Alt+Entf", "Ctrl+Alt+Del"},
                           {"Ausschalten", "Shut down", a_off, 0, 0},
                           {0, 0, 0, 0, 0}};
/* Programs menu: the overview, below it the open windows, topmost first */
static const mi m_app[] = {{"Übersicht", "Overview", app_launcher, "F2", "F2"}, {0, 0, 0, 0, 0}};
static mi dyn[MAXWIN + 2];
static win_t *dynw[MAXWIN + 1];
static const mi *app_items(void) {
    dyn[0] = m_app[0];
    int n = 1;
    for (int i = nw - 1; i >= 0; i--) {
        win_t *w = z[i];
        dyn[n].de = dyn[n].en = w->title;
        dyn[n].fn = 0;
        dyn[n].hkde = i == nw - 1 ? "aktiv" : 0;
        dyn[n].hken = i == nw - 1 ? "active" : 0;
        dynw[n] = w;
        n++;
    }
    memset(&dyn[n], 0, sizeof dyn[n]);
    return dyn;
}
static void menu_run(const mi *it, int i) {
    if (it[i].fn)
        it[i].fn();
    else if (it == dyn)
        win_raise(dynw[i]);
}
/* Moves the topmost window to a corner or the centre: 0 centre, 1 top left, 2 top right, 3 bottom
 * left, 4 bottom right */
static void place(int c) {
    win_t *w = win_top();
    if (!w)
        return;
    if (w->zoomed)
        win_zoom(w);
    int l = 0, r = W - w->w, t = 1,
        b = H - 1 - w->h; /* right above the bar; the bar covers the thin shadow */
    if (r < 0)
        r = 0;
    if (b < 1)
        b = 1;
    w->x = c == 0 ? r / 2 : (c == 1 || c == 3) ? l : r;
    w->y = c == 0 ? 1 + (H - 2 - w->h) / 2 : (c == 1 || c == 2) ? t : b;
    if (w->y < 1)
        w->y = 1;
}
static void p_mid(void) {
    place(0);
}
static void p_lo(void) {
    place(1);
}
static void p_ro(void) {
    place(2);
}
static void p_lu(void) {
    place(3);
}
static void p_ru(void) {
    place(4);
}
static void a_next(void) { /* F6: the next window, or the spindle */
    if (cfg_spin)
        spindle_run();
    else
        win_next();
}
static const mi m_win[] = {{"Zoomen", "Zoom", a_zoom, "F5", "F5"},
                           {"Mittig", "Centre", p_mid, 0, 0},
                           {"Links oben", "Top left", p_lo, 0, 0},
                           {"Rechts oben", "Top right", p_ro, 0, 0},
                           {"Links unten", "Bottom left", p_lu, 0, 0},
                           {"Rechts unten", "Bottom right", p_ru, 0, 0},
                           {"Nächstes", "Next", a_next, "F6", "F6"},
                           {"Schließen", "Close", a_close, "Strg+W", "Ctrl+W"},
                           {0, 0, 0, 0, 0}};
static const struct {
    const char *de, *en;
    const mi *it;
} menus[] = {{"System", "System", m_sys},
             {"Programme", "Programs", m_app},
             {"Fenster", "Windows", m_win}};
/* Help is in the System menu (and on F1). The fourth menu belongs to the active program: its name, and the items it set in amenu */
static int has_amenu(void) {
    win_t *w = win_top();
    return w && w->amenu[0];
}
#define NM (3 + has_amenu())
static const char *mname(int i) {
    if (i < 3)
        return MT(menus[i]);
    static char t[20];
    win_t *w = win_top();
    strlcpy_(t, w->aname[0] ? w->aname : w->title, 20);
    return t;
}
/* Gives a window its own menu. Items starting with * are handled here, for example "*Info" */
void win_menu(win_t *w, const char *name, const char *items) {
    if (!w)
        return;
    strlcpy_(w->aname, name, 20);
    strlcpy_(w->amenu, items, sizeof w->amenu);
}
#include "licdata.h"
/* The licences: of Violyx, of XZN and of every component inside. Left/Right changes the text,
 * Up/Down and Page Up/Down scroll, Esc goes back. */
/* a line of a table: two spaces after its first word */
static int cols_(const char *t, u32 n) {
    u32 i = 0;
    while (i < n && t[i] == ' ')
        i++;
    for (; i + 1 < n && t[i] != '\n'; i++)
        if (t[i] == ' ' && t[i + 1] == ' ')
            return 1;
    return 0;
}
static void dlg_license(int d) {
    static u32 ls[1200], le[1200];
    int top = 0, cur = -1, n = 0;
    for (;;) {
        int bw = W - 6, bh = H - 4, tw = bw - 4, rows = bh - 4, x, y;
        if (d < 0)
            d = lic_nfiles - 1;
        if (d >= lic_nfiles)
            d = 0;
        static char rb[40000];
        static u32 rn;
        const char *src = lic_files[d].path;
        if (cur != d) {
            cur = d;
            top = 0;
            n = 0;
            /* the texts are broken at 80 columns: lines of one paragraph are joined again */
            const char *t = lic_files[d].data;
            u32 len = lic_files[d].len, ln = 0, ls0 = 0;
            rn = 0;
            for (u32 i = 0; i < len && rn < sizeof rb - 1; i++) {
                if (!i || t[i - 1] == '\n') { /* Markdown: no ``` lines, no # before headings */
                    if (i + 3 <= len && t[i] == '`' && t[i + 1] == '`' && t[i + 2] == '`') {
                        while (i < len && t[i] != '\n')
                            i++;
                        continue;
                    }
                    while (i + 1 < len && t[i] == '#' && (t[i + 1] == '#' || t[i + 1] == ' '))
                        i++;
                    if (i < len && t[i] == ' ' && i && t[i - 1] == '#')
                        i++;
                }
                char c = t[i];
                if (c == '\r')
                    continue;
                if (c != '\n') {
                    rb[rn++] = c;
                    ln++;
                    continue;
                }
                u32 j = i + 1;
                while (j < len && t[j] == ' ')
                    j++;
                char nx = j < len ? t[j] : '\n', pv = rn ? rb[rn - 1] : '.';
                int join = ln >= 50 && ((nx >= 'a' && nx <= 'z') ||
                                        (pv != '.' && pv != ':' && pv != ';' &&
                                         ((nx >= 'A' && nx <= 'Z') || nx == '(' || nx == '"')));
                /* tables stay as they are: lines with columns (two spaces inside), lines deep in a
                 * column, and lines both indented by two (the descriptions in the notices) */
                u32 ind = 0; /* the indent of this line; a deep one is the column of a table */
                while (ls0 + ind < rn && rb[ls0 + ind] == ' ')
                    ind++;
                int two = (j == i + 3 && ind == 2) || ind >= 8;
                if (join && (two || cols_(t + i + 1, len - i - 1) || cols_(rb + ls0, rn - ls0)))
                    join = 0;
                if (join) {
                    rb[rn++] = ' ';
                    i = j - 1;
                    ln = 50; /* the joined line counts as long */
                } else {
                    rb[rn++] = '\n';
                    ln = 0;
                    ls0 = rn;
                }
            }
            /* lines that fit the box: broken at spaces */
            u32 p = 0;
            while (p < rn && n < 1200) {
                u32 s = p, sp = 0;
                int col = 0;
                while (p < rn && rb[p] != '\n') {
                    if (((u8)rb[p] & 0xC0) != 0x80) {
                        if (col == tw)
                            break;
                        col++;
                    }
                    if (rb[p] == ' ')
                        sp = p;
                    p++;
                }
                u32 e = p;
                if (p < rn && rb[p] != '\n' && sp > s) {
                    e = sp; /* the word that did not fit goes to the next line */
                    p = sp + 1;
                } else if (p < rn && rb[p] == '\n')
                    p++;
                ls[n] = s;
                le[n] = e;
                n++;
            }
        }
        if (top > n - rows)
            top = n - rows;
        if (top < 0)
            top = 0;
        char t[60];
        ksnprintf(t, 60, "%s (%d/%d)", src, d + 1, lic_nfiles);
        dlg_box(TR("Lizenzen", "Licences"), bw, bh, &x, &y);
        text(x + 2, y + 1, AT(C_RAISE, C_NEON), t);
        for (int r = 0; r < rows && top + r < n; r++) {
            char b[256];
            int k = 0;
            for (u32 i = ls[top + r]; i < le[top + r] && k < 250; i++) {
                char c = rb[i];
                if (c == '\r')
                    continue;
                b[k++] = c == '\t' ? ' ' : c;
            }
            b[k] = 0;
            text(x + 2, y + 2 + r, A_DLG, b);
        }
        text(x + 2, y + bh - 2, A_DLG,
             TR("Links/Rechts: anderer Text   Hoch/Runter/Bild: blättern   Esc: zurück",
                "Left/Right: other text   Up/Down/Page: scroll   Esc: back"));
        cx = -1;
        present();
        key_t k;
        if (!ui_wait(&k))
            continue;
        switch (k.key) {
            case K_ESC:
            case K_ENTER:
                return;
            case K_LEFT:
                d--;
                break;
            case K_RIGHT:
            case K_TAB:
                d++;
                break;
            case K_UP:
                top--;
                break;
            case K_DOWN:
                top++;
                break;
            case K_PGUP:
                top -= rows - 1;
                break;
            case K_PGDN:
                top += rows - 1;
                break;
            case K_HOME:
                top = 0;
                break;
            case K_END:
                top = n;
                break;
        }
    }
}
/* Info window for a program: name, version of the system, copyright, licence */
static void about_prog(win_t *w, const char *name) {
    int x, y, own = prog_builtin(w);
    char t[40], v[24], c[48];
    const char *au = 0, *pv = prog_version(w, &au);
    ksnprintf(t, 40, "Info - %s", name);
    for (;;) {
        dlg_box(t, 40, own ? 11 : 9, &x, &y);
        text(x + 20 - (int)strlen(name) / 2, y + 2, AT(C_RAISE, C_NEON), name);
        ksnprintf(v, 24, "Version %s", pv ? pv : VERSION);
        text(x + 20 - (int)strlen(v) / 2, y + 4, A_DLG, v);
        if (!own && au && au[0]) { /* someone else's program: its author, nothing of Violyx */
            ksnprintf(c, 48, "(c) %s", au);
            text(x + 20 - (int)strlen(c) / 2, y + 5, A_DLG, c);
        }
        if (own) {
            text(x + 9, y + 5, A_DLG, "(c) 2026-2027 Merecete");
            text(x + 6, y + 6, A_DLG, TR("Lizenz: BSD-3-Clause", "Licence: BSD-3-Clause"));
            text(x + 4, y + 8, A_SEL, TR(" [ L ] Lizenzen ", " [ L ] Licences "));
            text(x + 23, y + 8, A_SEL, " [ Enter ] ");
        } else
            text(x + 14, y + 7, A_SEL, " [ Enter ] ");
        cx = -1;
        present();
        key_t k;
        if (!ui_wait(&k))
            continue;
        if (k.key == K_ENTER || k.key == K_ESC)
            return;
        if (own && (k.key == 'l' || k.key == 'L'))
            dlg_license(0);
    }
}
static int mx(int i) {
    int x = 2;
    for (int k = 0; k < i; k++)
        x += strlen(mname(k)) + 3;
    return x;
}
static int mkey(int i) {
    char c = mname(i)[0];
    return c >= 'A' && c <= 'Z' ? c + 32 : c;
}
/* The program menu from its "a|b|c" string. An entry with ">" in front belongs to a submenu: the
 * entry above it opens that submenu (shown with "->"). "*" in front: handled here ("*Info").
 * Choosing an entry sends K_MENU + n, n counting only the entries that can be chosen, in order:
 * programs without submenus number their entries as always. */
#define PMAX 128
static struct {
    const char *t;
    u8 sub, sys; /* in a submenu; "*" */
    int leaf;    /* the n of K_MENU + n, -1 for an entry that opens a submenu */
} pe[PMAX];
static int prog_parse(void) {
    static char buf[sizeof((win_t *)0)->amenu];
    win_t *w = win_top();
    strlcpy_(buf, w ? w->amenu : "", sizeof buf);
    int n = 0, leaf = 0;
    char *p = buf;
    while (*p && n < PMAX) {
        pe[n].sub = *p == '>';
        if (pe[n].sub)
            p++;
        pe[n].sys = *p == '*';
        if (pe[n].sys)
            p++;
        pe[n].t = p;
        n++;
        while (*p && *p != '|')
            p++;
        if (*p)
            *p++ = 0;
    }
    for (int i = 0; i < n; i++) /* followed by submenu entries: it opens them */
        pe[i].leaf = !pe[i].sub && i + 1 < n && pe[i + 1].sub ? -1 : leaf++;
    return n;
}
static void prog_pick(int i) {
    win_t *w = win_top();
    if (!w) /* the program has ended meanwhile */
        return;
    if (pe[i].sys) {
        about_prog(w, w->aname[0] ? w->aname : w->title);
        return;
    }
    if (w && w->app->key) {
        key_t k;
        memset(&k, 0, sizeof k);
        k.key = (u16)(K_MENU + pe[i].leaf);
        w->app->key(w, k);
    }
}
/* Key letters and the version in the bars. On the bright red of the Red scheme the violet of
 * the other schemes is hard to read, there they take a deep violet (colk). */
#define SCHEME_RED 5
static void bar_put(int x, int y, u8 c, u8 a) {
    put(x, y, c, a);
    if (cfg_scheme == SCHEME_RED && x >= 0 && y >= 0 && x < W && y < H)
        sb[y][x] |= BAR_KEY;
}
static void bar_text(int x, int y, u8 a, const char *s) {
    while (*s)
        bar_put(x++, y, (u8)u8dec(&s), a);
}
static void bar(int open) {
    fill(0, 0, W, 1, ' ', A_BAR);
    for (int i = 0; i < NM; i++) {
        u8 n = i == open ? A_SEL : A_BAR, k = i == open ? A_SELK : A_BARK;
        int x = mx(i);
        const char *t = mname(i);
        put(x - 1, 0, ' ', n);
        text(x, 0, n, t);
        if (i == open)
            put(x, 0, t[0], k);
        else
            bar_put(x, 0, t[0], k);
        put(x + strlen(t), 0, ' ', n);
    }
    rtc_t r;
    rtc_read(&r);
    char d[24], c[32];
    date_fmt(d, 24, r.year, r.mon, r.day, cfg_lang);
    ksnprintf(c, 32, "%s  %02d:%02d", d, r.h, r.m);
    text(W - 2 - date_width(c), 0, A_BAR, c);
}
static void status(void) {
    fill(0, H - 1, W, 1, ' ', A_BAR);
    static const char *k[][3] = {{"F1", "Hilfe", "Help"},    {"F2", "Programme", "Programs"},
                                 {"F3", "Dateien", "Files"}, {"F4", "Konsole", "Console"},
                                 {"F10", "Menü", "Menu"},    {"Esc", "Zu", "Close"}};
    int x = 1;
    for (unsigned i = 0; i < 6; i++) {
        bar_text(x, H - 1, A_BARK, k[i][0]);
        x += strlen(k[i][0]) + 1;
        const char *t = k[i][cfg_lang ? 2 : 1];
        text(x, H - 1, A_BAR, t);
        int l = 0;
        for (const char *p = t; *p; p++)
            if ((*p & 0xC0) != 0x80)
                l++;
        x += l + 2;
    }
    char v[24];
    ksnprintf(v, 24, "VIOLYX %s", VERSION);
    if (cfg_scheme == SCHEME_RED)
        bar_text(W - (int)strlen(v) - 1, H - 1, A_BAR, v);
    else if (cfg_scheme >= 4) /* Blue, Green: the same violet as in Default */
        for (int i = 0; v[i]; i++)
            put8(W - (int)strlen(v) - 1 + i, H - 1, (u8)v[i], 171, C_RAISE);
    else
        text(W - (int)strlen(v) - 1, H - 1, A_BARV, v);
    if (rec_active()) /* a program records: always to be seen */
        text(W - (int)strlen(v) - 7, H - 1, AT(C_HOT, C_VOID), " REC ");
    if (ticks < shot_until) { /* a screenshot was saved */
        fill(0, H - 1, W - (int)strlen(v) - 2, 1, ' ', A_BAR);
        bar_text(1, H - 1, A_BARK, shot_note);
    }
}
/* Screens that are not windows (the programs overview) register how they draw themselves, so a
 * dialog opened from them keeps them visible underneath */
static void (*under[4])(void);
static int nunder;
void ui_under(void (*f)(void)) {
    if (f && nunder < 4)
        under[nunder++] = f;
    else if (!f && nunder)
        nunder--;
}
void ui_render(void) {
    cx = -1;
    prog_dirty = 0;
    /* full screen windows: the whole screen while in front, otherwise like a zoomed window */
    for (int i = 0; i < nw; i++)
        if (z[i]->full) {
            if (!z[i]->zoomed)
                win_zoom(z[i]);
            int top = i == nw - 1;
            z[i]->x = top ? -1 : 0;
            z[i]->y = top ? -1 : 1;
            z[i]->w = top ? W + 2 : W;
            z[i]->h = top ? H + 2 : H - 2;
        }
    if (nw && z[nw - 1]->full) {
        draw_win(z[nw - 1], 1);
        return;
    }
    wall_paint();
    bar(-1);
    status();
    for (int i = cfg_spin && nw ? nw - 1 : 0; i < nw; i++) /* the spindle view: only the window in front */
        draw_win(z[i], i == nw - 1);
    for (int i = 0; i < nunder; i++)
        under[i]();
}
/* Waits for a key like key_wait, but returns 0 early when a program in the background has drawn
 * something new (at most 25 times a second): menus and dialogs then draw themselves again, so XZN
 * and other programs keep moving underneath. */
static u64 tick_sec; /* the second the windows last got their tick */
static void tick_all(void) {
    if (ticks / 100 == tick_sec || prog_active())
        return;
    tick_sec = ticks / 100;
    for (int i = 0; i < nw; i++)
        if (z[i]->app->tick)
            z[i]->app->tick(z[i]);
    prog_dirty = 1;
}
/* The last key: the screen saver starts after the chosen time without one, on the desktop as in
 * menus, dialogs, the programs overview and the spindle */
static u64 ui_input;
static int saver_due(void) {
    return cfg_saver && ticks - ui_input >= (u64)saver_min[cfg_swait] * 6000;
}
int ui_wait(key_t *k) {
    u64 t = ticks + 4;
    for (;;) {
        if (key_poll(k)) {
            ui_input = ticks;
            return 1;
        }
        /* not while a program waits for this dialog: it must not run a second one */
        if (saver_due() && !prog_active()) {
            int f = ui_keys_free;
            ui_keys_free = 0;
            saver_run(cfg_saver);
            ui_keys_free = f;
            ui_input = ticks;
            return 0; /* the menu or dialog draws itself again */
        }
        tick_all(); /* the clock keeps running while a menu is open */
        if (shot_save() || (shot_until && ticks >= shot_until)) {
            if (ticks >= shot_until)
                shot_until = 0;
            return 0; /* Print Screen in a menu or dialog: draw again for the note */
        }
        if (prog_dirty && ticks >= t)
            return 0;
        idle();
    }
}
key_t key_wait(void) {
    key_t k;
    while (!key_poll(&k)) {
        shot_save();
        idle();
    }
    return k;
}
/* One list of a menu: a frame, the entries, keys on the right, "->" where a submenu opens; when
 * the screen is too low it shows a part and scrolls with the choice (arrows in the frame) */
static void mbox(int x, int y, int wd, const char **lab, const char **hk, const u8 *par, int n, int sel,
                 int *top) {
    int rows = H - 2 - y - 1; /* above the status bar */
    if (rows > n)
        rows = n;
    if (rows < 1)
        rows = 1;
    if (sel < *top)
        *top = sel;
    if (sel >= *top + rows)
        *top = sel - rows + 1;
    if (*top > n - rows)
        *top = n - rows;
    if (*top < 0)
        *top = 0;
    fill(x, y, wd, rows + 2, ' ', A_DLG);
    frame(x, y, wd, rows + 2, 0, A_DLG);
    shadow(x, y, wd, rows + 2);
    for (int r = 0; r < rows; r++) {
        int i = *top + r;
        u8 a = i == sel ? A_SEL : A_DLG;
        fill(x + 1, y + 1 + r, wd - 2, 1, ' ', a);
        text(x + 2, y + 1 + r, a, lab[i]);
        if (par[i])
            text(x + wd - 4, y + 1 + r, a, "->");
        else if (hk[i])
            text(x + wd - 2 - strlen(hk[i]), y + 1 + r, a, hk[i]);
    }
    if (*top > 0)
        put(x + wd / 2, y, 0x1E, A_DLG);
    if (*top + rows < n)
        put(x + wd / 2, y + rows + 1, 0x1F, A_DLG);
}
static int mwidth(const char **lab, const char **hk, const u8 *par, int n) {
    int wd = 0;
    for (int i = 0; i < n; i++) {
        int l = 0;
        for (const char *p = lab[i]; *p; l++)
            u8dec(&p);
        if (par[i])
            l += 4;
        else if (hk[i])
            l += strlen(hk[i]) + 2;
        if (l > wd)
            wd = l;
    }
    return wd + 4;
}
/* the next entry starting with letter c after s, or -1; *hits: how many there are */
static int mletter(const char **lab, int n, int s, int c, int *hits) {
    int first = -1, after = -1;
    *hits = 0;
    for (int i = 0; i < n; i++) {
        char d = lab[i][0];
        if (d >= 'A' && d <= 'Z')
            d += 32;
        if (d == (char)c) {
            ++*hits;
            if (first < 0)
                first = i;
            if (after < 0 && i > s)
                after = i;
        }
    }
    return after >= 0 ? after : first;
}
static void menu(int m) {
    int s = 0, top = 0, sub = 0, ss = 0, stop = 0;
    static const char *lab[PMAX], *hk[PMAX], *slab[PMAX], *shk[PMAX];
    static u8 par[PMAX], spar[PMAX];
    static int idx[PMAX], sidx[PMAX]; /* list place -> entry */
    for (;;) {
        ui_render();
        bar(m);
        if (m >= NM)
            m = 0;
        const mi *it = 0;
        int n = 0, all = 0;
        if (m == 3) { /* the program: entries of the top list, with submenus */
            all = prog_parse();
            for (int i = 0; i < all; i++)
                if (!pe[i].sub) {
                    lab[n] = pe[i].t;
                    hk[n] = 0;
                    par[n] = pe[i].leaf < 0;
                    idx[n++] = i;
                }
        } else {
            it = m == 1 ? app_items() : menus[m].it;
            for (; it[n].de && n < PMAX; n++) {
                lab[n] = MT(it[n]);
                hk[n] = it[n].hkde ? MK(it[n]) : 0;
                par[n] = 0;
                idx[n] = n;
            }
        }
        if (!n)
            return;
        if (s >= n)
            s = n - 1;
        int wd = mwidth(lab, hk, par, n), x = mx(m) - 1, y = 1;
        if (x + wd >= W - 2)
            x = W - wd - 2;
        mbox(x, y, wd, lab, hk, par, n, s, &top);
        /* the submenu of the chosen entry, right of it (left when there is no room) */
        int sn = 0;
        if (sub && m == 3 && par[s]) {
            for (int i = idx[s] + 1; i < all && pe[i].sub; i++) {
                slab[sn] = pe[i].t;
                shk[sn] = 0;
                spar[sn] = 0;
                sidx[sn++] = i;
            }
            if (ss >= sn)
                ss = sn - 1;
            int sw = mwidth(slab, shk, spar, sn), sx = x + wd - 1, sy = y + (s - top);
            if (sx + sw > W - 1)
                sx = x - sw + 1;
            if (sx < 0)
                sx = 0;
            if (sy + sn + 2 > H - 1)
                sy = H - 1 - (sn + 2);
            if (sy < 1)
                sy = 1;
            mbox(sx, sy, sw, slab, shk, spar, sn, ss, &stop);
        } else
            sub = 0;
        cx = -1;
        present();
        key_t k;
        if (!ui_wait(&k))
            continue;
        if (sub) { /* keys in the submenu */
            switch (k.key) {
                case K_ESC:
                case K_LEFT:
                    sub = 0;
                    break;
                case K_F10:
                    return;
                case K_UP:
                    ss = (ss + sn - 1) % sn;
                    break;
                case K_DOWN:
                    ss = (ss + 1) % sn;
                    break;
                case K_HOME:
                    ss = 0;
                    break;
                case K_END:
                    ss = sn - 1;
                    break;
                case K_PGUP:
                    ss = ss > 8 ? ss - 8 : 0;
                    break;
                case K_PGDN:
                    ss = ss + 8 < sn ? ss + 8 : sn - 1;
                    break;
                case K_ENTER:
                    prog_pick(sidx[ss]);
                    return;
                default:
                    if (k.key < 256) {
                        int hits, f = mletter(slab, sn, ss, k.key, &hits);
                        if (hits == 1) {
                            prog_pick(sidx[f]);
                            return;
                        }
                        if (hits > 1)
                            ss = f;
                    }
            }
            continue;
        }
        switch (k.key) {
            case K_ESC:
            case K_F10:
                return;
            case K_UP:
                s = (s + n - 1) % n;
                break;
            case K_DOWN:
                s = (s + 1) % n;
                break;
            case K_HOME:
                s = 0;
                break;
            case K_END:
                s = n - 1;
                break;
            case K_PGUP:
                s = s > 8 ? s - 8 : 0;
                break;
            case K_PGDN:
                s = s + 8 < n ? s + 8 : n - 1;
                break;
            case K_LEFT:
                m = (m + NM - 1) % NM;
                s = top = 0;
                break;
            case K_RIGHT:
                if (par[s]) { /* into the submenu */
                    sub = 1;
                    ss = stop = 0;
                    break;
                }
                m = (m + 1) % NM;
                s = top = 0;
                break;
            case K_ENTER:
                outb(0xE9, 'm');
                if (par[s]) {
                    sub = 1;
                    ss = stop = 0;
                    break;
                }
                if (m == 3)
                    prog_pick(idx[s]);
                else
                    menu_run(it, s);
                return;
            default:
                if (k.key < 256) {
                    int hits, f = mletter(lab, n, s, k.key, &hits);
                    if (hits == 1 && !par[f]) {
                        outb(0xE9, 'h');
                        if (m == 3)
                            prog_pick(idx[f]);
                        else
                            menu_run(it, f);
                        return;
                    }
                    if (hits == 1) { /* the letter of a submenu: it opens */
                        s = f;
                        sub = 1;
                        ss = stop = 0;
                    } else if (hits > 1)
                        s = f;
                }
        }
    }
}

/* Dialogs */
void dlg_box(const char *t, int w, int h, int *x, int *y) {
    ui_render();
    dlg_frame(t, w, h, x, y);
}
/* The box alone, without drawing the screen below again */
void dlg_frame(const char *t, int w, int h, int *x, int *y) {
    *x = (W - w) / 2;
    *y = (H - h) / 2;
    fill(*x, *y, w, h, ' ', A_DLG);
    frame(*x, *y, w, h, 1, A_DLGF);
    shadow(*x, *y, w, h);
    char b[44];
    ksnprintf(b, 44, " %s ", t);
    text(*x + (w - (int)strlen(b)) / 2, *y, A_DLGT, b);
}
/* Long texts of messages and questions are broken into lines at the spaces (at most 64
 * characters, counted in UTF-8 characters, and 6 lines) */
#define WL 6
static int wrap(const char *s, char l[WL][200], int *wid) {
    int n = 0;
    *wid = 0;
    while (*s && n < WL) {
        int len = 0, chars = 0, cut = 0, cutc = 0;
        while (s[len]) {
            if ((s[len] & 0xC0) != 0x80) {
                if (chars == 64)
                    break;
                chars++;
            }
            if (s[len] == ' ') {
                cut = len;
                cutc = chars - 1;
            }
            len++;
        }
        if (s[len] && cut) {
            len = cut;
            chars = cutc;
        }
        if (len > 199)
            len = 199;
        memcpy(l[n], s, len);
        l[n][len] = 0;
        if (chars > *wid)
            *wid = chars;
        n++;
        s += len;
        while (*s == ' ')
            s++;
    }
    return n;
}
void dlg_msg(const char *t, const char *s) {
    int x, y, w;
    static char l[WL][200];
    int n = wrap(s, l, &w);
    w += 6;
    if (w < 30)
        w = 30;
redraw:
    dlg_box(t, w, 6 + n, &x, &y);
    for (int i = 0; i < n; i++)
        text(x + 3, y + 2 + i, A_DLG, l[i]);
    text(x + w / 2 - 6, y + 3 + n, A_SEL, TR(" [ Enter ] ", " [ Enter ] "));
    cx = -1;
    present();
    for (;;) {
        key_t k;
        if (!ui_wait(&k))
            goto redraw;
        if (k.key == K_ENTER || k.key == K_ESC)
            return;
    }
}
int dlg_confirm(const char *t, const char *s) {
    int x, y, w;
    static char l[WL][200];
    int n = wrap(s, l, &w);
    w += 6;
    if (w < 34)
        w = 34;
redraw:
    dlg_box(t, w, 6 + n, &x, &y);
    for (int i = 0; i < n; i++)
        text(x + 3, y + 2 + i, A_DLG, l[i]);
    text(x + w / 2 - 11, y + 3 + n, A_SEL, TR(" J = Ja ", " Y = Yes "));
    text(x + w / 2 + 2, y + 3 + n, A_SEL, TR(" N = Nein ", " N = No "));
    cx = -1;
    present();
    for (;;) {
        key_t k;
        if (!ui_wait(&k))
            goto redraw;
        if (k.key == 'y' || k.key == 'Y' || k.key == 'j' || k.key == 'J')
            return 1;
        if (k.key == 'n' || k.key == 'N' || k.key == K_ESC)
            return 0;
    }
}
int dlg_fresh;
/* A line to edit: the cursor moves with Left/Right, Home and End; letters go in where it stands,
 * Backspace and Del remove left and right of it. A suggested text (dlg_fresh) is replaced by
 * the first letter typed, unless the cursor was moved first to change it. */
int dlg_input(const char *t, const char *p, char *b, int max) {
    int n = strlen(b), cur = n, fresh = dlg_fresh;
    dlg_fresh = 0;
    for (;;) {
        /* as wide as the question, up to the screen; longer ones go on two lines */
        int x, y, pl = (int)strlen(p), w = pl + 6, two = 0, cut = pl;
        if (w < 50)
            w = 50;
        if (w > W - 2)
            w = W - 2;
        if (pl > w - 6) {
            two = 1;
            cut = w - 6;
            for (int i = cut; i > (w - 6) / 2; i--)
                if (p[i] == ' ') {
                    cut = i;
                    break;
                }
        }
        dlg_box(t, w, 7 + two, &x, &y);
        char l1[160];
        int c1 = cut < 159 ? cut : 159;
        memcpy(l1, p, (size_t)c1);
        l1[c1] = 0;
        text(x + 3, y + 2, A_DLG, l1);
        if (two) {
            const char *r = p + cut + (p[cut] == ' ');
            char l2[160];
            int c2 = 0;
            while (r[c2] && c2 < w - 6 && c2 < 159) {
                l2[c2] = r[c2];
                c2++;
            }
            l2[c2] = 0;
            text(x + 3, y + 3, A_DLG, l2);
        }
        int fw = w - 6, iy = y + 3 + two;
        fill(x + 3, iy, fw, 1, ' ', A_IN);
        /* the visible part follows the cursor */
        int s = cur > fw - 1 ? cur - (fw - 1) : 0;
        for (int i = s; i < n && i - s < fw; i++)
            put(x + 3 + i - s, iy, b[i], A_IN);
        text(x + 3, iy + 2, A_DLG,
             TR("Enter = OK   Esc = Abbrechen   \x1B\x1A = Cursor",
                "Enter = OK   Esc = Cancel   \x1B\x1A = cursor"));
        cx = x + 3 + cur - s;
        cy = iy;
        present();
        key_t k;
        if (!ui_wait(&k))
            continue;
        if (k.key == K_ENTER)
            return n > 0;
        if (k.key == K_ESC)
            return 0;
        if (k.key == K_LEFT || k.key == K_RIGHT || k.key == K_HOME || k.key == K_END) {
            fresh = 0; /* the suggestion is to be changed, not replaced */
            if (k.key == K_LEFT && cur > 0)
                cur--;
            else if (k.key == K_RIGHT && cur < n)
                cur++;
            else if (k.key == K_HOME)
                cur = 0;
            else if (k.key == K_END)
                cur = n;
        } else if (k.key == K_BS) {
            fresh = 0;
            if (cur > 0) {
                memmove(b + cur - 1, b + cur, (size_t)(n - cur + 1));
                cur--;
                n--;
            }
        } else if (k.key == K_DEL) {
            fresh = 0;
            if (cur < n) {
                memmove(b + cur, b + cur + 1, (size_t)(n - cur));
                n--;
            }
        } else if (k.key >= 32 && k.key < 256 && !(k.mods & (M_CTRL | M_ALT))) {
            if (fresh) {
                n = cur = 0;
                b[0] = 0;
                fresh = 0;
            }
            if (n < max - 1) {
                memmove(b + cur + 1, b + cur, (size_t)(n - cur + 1));
                b[cur++] = (char)k.key;
                n++;
            }
        }
    }
}
static int cmpi(const fs_item *a, const fs_item *b) {
    if (a->dir != b->dir)
        return b->dir - a->dir;
    return strcmp(a->name, b->name);
}
typedef struct {
    fs_item *it;
    int n, cap;
} loadc;
static int loadcb(const vfs_ent *e, void *x) {
    loadc *l = x;
    if (l->n >= l->cap)
        return 1;
    fs_item *i = &l->it[l->n++];
    strlcpy_(i->name, e->name, 251);
    i->dir = e->dir;
    i->size = e->size;
    return 0;
}
int fs_load(const char *p, fs_item **o) {
    loadc l = {kmalloc(1024 * sizeof(fs_item)), 0, 1024};
    *o = l.it;
    if (!l.it)
        return -1;
    if (fsx_list(p, loadcb, &l) < 0)
        return -1;
    for (int i = 1; i < l.n; i++) {
        static fs_item t;
        memcpy(&t, &l.it[i], sizeof t);
        int k = i - 1;
        while (k >= 0 && cmpi(&l.it[k], &t) > 0) {
            memcpy(&l.it[k + 1], &l.it[k], sizeof t);
            k--;
        }
        memcpy(&l.it[k + 1], &t, sizeof t);
    }
    return l.n;
}
int dlg_pick(const char *t, char *o, int max) {
    static char cwd[VFS_PATH];
    if (!cwd[0] || !fsx_quiet(cwd))
        strlcpy_(cwd, fsx_home(), VFS_PATH);
    int vis = 12, s = 0, top = 0;
    for (;;) {
        fs_item *it;
        int n = fs_load(cwd, &it);
        if (n < 0) {
            kfree(it);
            strlcpy_(cwd, "/", VFS_PATH);
            n = fs_load(cwd, &it);
            if (n < 0) {
                kfree(it);
                return 0;
            }
        }
        if (s >= n)
            s = n ? n - 1 : 0;
        for (;;) {
            int x, y;
            dlg_box(t, 60, vis + 6, &x, &y);
            text(x + 3, y + 1, AT(C_RAISE, C_NEON), cwd);
            if (s < top)
                top = s;
            if (s >= top + vis)
                top = s - vis + 1;
            for (int i = 0; i < vis && top + i < n; i++) {
                fs_item *e = &it[top + i];
                char l[58];
                if (e->dir)
                    ksnprintf(l, 58, " [%s]", e->name);
                else
                    ksnprintf(l, 58, " %s", e->name);
                u8 a = top + i == s ? A_SEL : A_DLG;
                fill(x + 2, y + 2 + i, 56, 1, ' ', a);
                text(x + 2, y + 2 + i, a, l);
            }
            if (!n)
                text(x + 3, y + 2, A_DLG, TR("(leer)", "(empty)"));
            text(x + 3, y + vis + 3, A_DLG,
                 TR("Enter Öffnen  Rücktaste Hoch  Esc Abbrechen",
                    "Enter Open  Backspace Up  Esc Cancel"));
            cx = -1;
            present();
            key_t k = key_wait();
            if (k.key == K_UP && s)
                s--;
            else if (k.key == K_DOWN && s < n - 1)
                s++;
            else if (k.key == K_ESC) {
                kfree(it);
                return 0;
            } else if (k.key == K_BS) {
                char p[VFS_PATH * 2];
                ksnprintf(p, sizeof p, "%s/..", cwd);
                vfs_norm("/", p, cwd, VFS_PATH);
                s = 0;
                top = 0;
                break;
            } else if (k.key == K_ENTER && n) {
                char p[VFS_PATH + 260];
                ksnprintf(p, sizeof p, "%s/%s", strcmp(cwd, "/") ? cwd : "", it[s].name);
                if (it[s].dir) {
                    strlcpy_(cwd, p, VFS_PATH);
                    s = 0;
                    top = 0;
                    break;
                }
                strlcpy_(o, p, max);
                kfree(it);
                return 1;
            }
        }
        kfree(it);
    }
}
static const struct {
    const char *n, *en;
    u8 c[16][3];
} schemes[SCHEMES] = {
    {"Standard",
     "Default",
     {{0x08, 0x06, 0x0F},
      {0x1C, 0x12, 0x30},
      {0x16, 0x0F, 0x28},
      {0x2A, 0x1C, 0x4A},
      {0x4A, 0x2C, 0x8A},
      {0x6B, 0x5B, 0x95},
      {0x9A, 0x7A, 0xE0},
      {0xB8, 0xA2, 0xF0},
      {0x04, 0x03, 0x08},
      {0xA9, 0x70, 0xFF},
      {0xE0, 0x40, 0xFF},
      {0xDC, 0xCC, 0xFF},
      {0xFF, 0x5C, 0xC8},
      {0x08, 0x06, 0x0F},
      {0xC9, 0xA0, 0xFF},
      {0xF4, 0xEC, 0xFF}}},
    {"Dunkel",
     "Dark",
     {{0x00, 0x00, 0x00},  /* VOID */
      {0x24, 0x24, 0x24},  /* DESK: pattern of the desktop */
      {0x00, 0x00, 0x00},  /* PANEL: windows */
      {0x00, 0x00, 0x00},  /* RAISE: menus, dialogs */
      {0x7A, 0x3C, 0xD8},  /* SEL: the selection, violet */
      {0x80, 0x80, 0x80},  /* DIM: frame of inactive windows */
      {0xB0, 0xB0, 0xB0},  /* MID */
      {0xFF, 0xFF, 0xFF},  /* SOFT: the bars */
      {0xFF, 0xFF, 0xFF},  /* SHADOW: white */
      {0xA9, 0x70, 0xFF},  /* VIOLET */
      {0xFF, 0xFF, 0xFF},  /* NEON: frames */
      {0xFF, 0xFF, 0xFF},  /* LAV: text */
      {0xFF, 0x3C, 0xB4},  /* HOT: key letters, pink */
      {0x10, 0x10, 0x10},  /* WALL */
      {0xFF, 0xFF, 0xFF},  /* ORCH: text */
      {0xFF, 0xFF, 0xFF}}}, /* GLOW */
    {"Hell",
     "Light",
     {{0xFF, 0xFF, 0xFF},
      {0xC8, 0xC8, 0xC8},
      {0xFF, 0xFF, 0xFF},
      {0xFF, 0xFF, 0xFF},
      {0xD2, 0xB4, 0xFF},
      {0x90, 0x90, 0x90},
      {0x50, 0x50, 0x50},
      {0x00, 0x00, 0x00},
      {0x00, 0x00, 0x00},
      {0x7A, 0x3C, 0xD8},
      {0x00, 0x00, 0x00},
      {0x00, 0x00, 0x00},
      {0xE0, 0x10, 0x90},
      {0xE8, 0xE8, 0xE8},
      {0x00, 0x00, 0x00},
      {0x00, 0x00, 0x00}}},
    /* Yellow works like Dark: black windows, yellow text, frames and shadows, yellow bars */
    {"Gelb",
     "Yellow",
     {{0x00, 0x00, 0x00},  /* VOID: input fields */
      {0x30, 0x30, 0x30},  /* DESK */
      {0x00, 0x00, 0x00},  /* PANEL: windows, black */
      {0x00, 0x00, 0x00},  /* RAISE: menus, dialogs */
      {0x6E, 0x5A, 0x00},  /* SEL: the selection, dark gold */
      {0x8A, 0x74, 0x00},  /* DIM: frame of inactive windows */
      {0xB0, 0x96, 0x00},  /* MID */
      {0xFF, 0xD7, 0x00},  /* SOFT: the bars, yellow */
      {0xFF, 0xD7, 0x00},  /* SHADOW: yellow */
      {0x7A, 0x3C, 0xD8},  /* VIOLET: the version in the bar */
      {0xFF, 0xD7, 0x00},  /* NEON: frames, yellow */
      {0xFF, 0xD7, 0x00},  /* LAV: text, yellow */
      {0x2E, 0x6B, 0xFF},  /* HOT: key letters, blue */
      {0x18, 0x18, 0x18},  /* WALL */
      {0xFF, 0xD7, 0x00},  /* ORCH */
      {0xFF, 0xD7, 0x00}}}, /* GLOW */
    /* Blue, Red and Green: windows and bars in one colour */
    {"Blau",
     "Blue",
     {{0x00, 0x1E, 0x5A},
      {0x30, 0x30, 0x30},
      {0x00, 0x50, 0xC8},
      {0x00, 0x50, 0xC8},
      {0x00, 0x2F, 0x86},
      {0x6F, 0x8F, 0xD0},
      {0xB4, 0xC8, 0xF0},
      {0x00, 0x50, 0xC8},
      {0x00, 0x00, 0x00},
      {0xFF, 0x6E, 0xC7},
      {0xFF, 0xFF, 0xFF},
      {0xFF, 0xFF, 0xFF},
      {0xFF, 0x6E, 0xC7},
      {0x18, 0x18, 0x18},
      {0xFF, 0xFF, 0xFF},
      {0xFF, 0xFF, 0xFF}}},
    {"Rot",
     "Red",
     {{0x5A, 0x00, 0x00},
      {0x30, 0x30, 0x30},
      {0xC4, 0x00, 0x00},
      {0xC4, 0x00, 0x00},
      {0x7A, 0x00, 0x00},
      {0xE0, 0x80, 0x80},
      {0xFF, 0xC8, 0xC8},
      {0xC4, 0x00, 0x00},
      {0x00, 0x00, 0x00},
      {0xB4, 0x8C, 0xFF},
      {0xFF, 0xFF, 0xFF},
      {0xFF, 0xFF, 0xFF},
      {0xB4, 0x8C, 0xFF},
      {0x18, 0x18, 0x18},
      {0xFF, 0xFF, 0xFF},
      {0xFF, 0xFF, 0xFF}}},
    {"Grün",
     "Green",
     {{0x00, 0x3A, 0x1A},  /* VOID */
      {0x30, 0x30, 0x30},  /* DESK */
      {0x00, 0x87, 0x3A},  /* PANEL: windows, green */
      {0x00, 0x87, 0x3A},  /* RAISE: bars, menus, dialogs */
      {0x00, 0x5A, 0x26},  /* SEL */
      {0x80, 0xC8, 0xA0},  /* DIM */
      {0xC8, 0xF0, 0xD8},  /* MID */
      {0x00, 0x87, 0x3A},  /* SOFT */
      {0x00, 0x00, 0x00},  /* SHADOW */
      {0x7F, 0xD4, 0xFF},  /* VIOLET */
      {0xFF, 0xFF, 0xFF},  /* NEON: frames, white */
      {0xFF, 0xFF, 0xFF},  /* LAV: text, white */
      {0x7F, 0xD4, 0xFF},  /* HOT: key letters, light blue */
      {0x18, 0x18, 0x18},  /* WALL */
      {0xFF, 0xFF, 0xFF},  /* ORCH */
      {0xFF, 0xFF, 0xFF}}}, /* GLOW */
};
/* The settings file keeps the numbers of 0.3.x: 0 was Violet, 1-5 the schemes that are gone
 * (they become Default), Dark and Light were 6 and 7; Yellow, Blue, Red and Green follow. */
int scheme_id(int i) {
    return i ? i + 5 : 0;
}
int scheme_from_id(int id) {
    return id >= 6 && id < 6 + SCHEMES - 1 ? id - 5 : 0;
}
#define pal0 schemes[cfg_scheme < SCHEMES ? cfg_scheme : 0].c
int cfg_scheme;
const char *scheme_name(int i) {
    return TR(schemes[i].n, schemes[i].en);
}
void scheme_set(int i) {
    cfg_scheme = i;
    bw_scheme = i >= 1 && i <= 3;
    memcpy(pal, pal0, sizeof pal);
    wall_set(cfg_wall);
}
static void pal_set(int level) {
    plevel = level;
    for (int i = 0; i < 16; i++) {
        u32 r = pal[i][0] * level / 16, g = pal[i][1] * level / 16, b = pal[i][2] * level / 16;
        col[i] = (r << fbr) | (g << fbg) | (b << fbl);
        const u8 *q = schemes[0].c[i];
        r = q[0] * level / 16;
        g = q[1] * level / 16;
        b = q[2] * level / 16;
        colv[i] = (r << fbr) | (g << fbg) | (b << fbl);
        coll[i] = colv[i];
    }
    for (int i = 0; i < 6; i++) {
        const u8 *q = logo_rgb[i];
        u32 r = q[1] * level / 16, g = q[2] * level / 16, b = q[3] * level / 16;
        coll[q[0]] = (r << fbr) | (g << fbg) | (b << fbl);
    }
    colk = ((u32)(0x3C * level / 16) << fbr) | ((u32)(0x00 * level / 16) << fbg) |
           ((u32)(0x70 * level / 16) << fbl); /* deep violet */
    static const u8 L[6] = {0, 95, 135, 175, 215, 255};
    for (int i = 16; i < 256; i++) {
        u32 r, g, b;
        if (i < 232) {
            int v = i - 16;
            r = L[v / 36];
            g = L[(v / 6) % 6];
            b = L[v % 6];
        } else
            r = g = b = 8 + 10 * (i - 232);
        r = r * level / 16;
        g = g * level / 16;
        b = b * level / 16;
        col[i] = (r << fbr) | (g << fbg) | (b << fbl);
    }
    force = 1;
}
static const struct {
    const char *n, *en;
    u8 bg[3], ha[3];
} walls[6] = {{"Nacht", "Night", {0x08, 0x06, 0x0F}, {0x1C, 0x12, 0x30}},
              {"Violett", "Violet", {0x1E, 0x0C, 0x3C}, {0x30, 0x18, 0x5C}},
              {"Mitternacht", "Midnight", {0x06, 0x0E, 0x2C}, {0x10, 0x20, 0x48}},
              {"Beere", "Berry", {0x2A, 0x08, 0x24}, {0x44, 0x12, 0x3A}},
              {"Petrol", "Petrol", {0x04, 0x20, 0x28}, {0x0A, 0x34, 0x3E}},
              {"Graphit", "Graphite", {0x16, 0x16, 0x1A}, {0x28, 0x28, 0x2E}}};
/* plain backgrounds without a pattern; their numbers follow the logo (6) and the old own
 * picture (7) */
static const struct {
    const char *n, *en;
    u8 c[3];
} plain[2] = {{"Weiß", "White", {0xFF, 0xFF, 0xFF}}, {"Schwarz", "Black", {0x00, 0x00, 0x00}}};
const char *wall_name(int i) {
    if (i == 6)
        return "Logo";
    if (i == 7)
        return TR("Eigenes Bild", "Own image");
    if (i >= 8 && i < WALLS)
        return TR(plain[i - 8].n, plain[i - 8].en);
    return TR(walls[i].n, walls[i].en);
}
void wall_set(int i) {
    cfg_wall = i;
    int k = i < 6 ? i : 0;
    memcpy(pal[C_WALL], k ? walls[k].bg : pal0[C_WALL], 3);
    memcpy(pal[C_DESK], k ? walls[k].ha : pal0[C_DESK], 3);
    if (i >= 8 && i < WALLS) { /* white or black: the pattern in one colour */
        memcpy(pal[C_WALL], plain[i - 8].c, 3);
        memcpy(pal[C_DESK], plain[i - 8].c, 3);
    }
    pal_set(16);
    if (i == 6 || i == 7)
        wall_image(i);
}
/* Characters on the screen: UTF-8 continuation bytes take no cell */
static int ulen(const char *s) {
    int n = 0;
    for (; *s; s++)
        n += ((u8)*s & 0xC0) != 0x80;
    return n;
}
void dlg_about(void) {
    const int w = 64;
    for (;;) {
        int x, y;
        dlg_box("Info", w, 14, &x, &y);
        char v[20];
        ksnprintf(v, 20, "Version %s", VERSION);
        const char *l[] = {"Violyx",
                           v,
                           "",
                           TR("Tastaturoptimiertes 64-Bit-Betriebssystem.",
                              "Keyboard-optimised 64-bit operating system."),
                           TR("Aufgebaut auf einem 256-Farben-Raster.", "Built on a 256-colour grid."),
                           "",
                           "(c) 2026-2027 Merecete",
                           TR("Lizenz: BSD-3-Clause", "Licence: BSD-3-Clause")};
        for (int i = 0; i < 8; i++) /* every line centred inside the frame */
            text(x + (w - ulen(l[i])) / 2, y + 2 + i, i ? A_DLG : AT(C_RAISE, C_NEON), l[i]);
        const char *b1 = TR(" [ L ] Lizenzen ", " [ L ] Licences ");
        text(x + w / 2 - ulen(b1) - 1, y + 11, A_SEL, b1);
        text(x + w / 2 + 1, y + 11, A_SEL, " [ Enter ] ");
        cx = -1;
        present();
        key_t k;
        if (!ui_wait(&k))
            continue;
        if (k.key == K_ENTER || k.key == K_ESC)
            return;
        if (k.key == 'l' || k.key == 'L')
            dlg_license(0);
    }
}
int dlg_savechoice(void) {
    int x, y;
    dlg_box(TR("Nicht gespeichert", "Not saved"), 50, 7, &x, &y);
    text(x + 5, y + 2, A_DLG,
         TR("Änderungen vor dem Schließen speichern?", "Save changes before closing?"));
    text(x + 3, y + 4, A_SEL, TR(" J Speichern ", " Y Save "));
    text(x + 18, y + 4, A_SEL, TR(" N Verwerfen ", " N Discard "));
    text(x + 34, y + 4, A_SEL, TR(" Esc Zurück ", " Esc Back "));
    ui_show();
    for (;;) {
        key_t k = key_wait();
        if (k.key == 's' || k.key == 'S' || k.key == 'j' || k.key == 'J' || k.key == 'y' ||
            k.key == 'Y')
            return 1;
        if (k.key == 'n' || k.key == 'N' || k.key == (u16)(cfg_lang ? 'd' : 'v') ||
            k.key == (u16)(cfg_lang ? 'D' : 'V'))
            return 2;
        if (k.key == K_ESC)
            return 0;
    }
}
void ui_init(void) {
    bw_scheme = cfg_scheme >= 1 && cfg_scheme <= 3;
    memcpy(pal, pal0, sizeof pal);
    wall_set(cfg_wall);
    wall_photo_load();
}
void ui_goodbye(const char *a, const char *b) {
    memcpy(pal, pal0, sizeof pal);
    pal_set(16);
    fill(0, 0, W, H, ' ', AT(C_VOID, C_LAV));
    text((W - (int)strlen(a)) / 2, H / 2 - 1, AT(C_VOID, C_NEON), a);
    text((W - (int)strlen(b)) / 2, H / 2 + 1, AT(C_VOID, C_LAV), b);
    cx = -1;
    present();
}
void ui_panic(const char *a, const char *b) {
    memcpy(pal, pal0, sizeof pal);
    pal_set(16);
    fill(0, 0, W, H, ' ', AT(C_HOT, C_VOID));
    text(4, 2, AT(C_HOT, C_VOID), a);
    if (b)
        text(4, 4, AT(C_HOT, C_VOID), b);
    cx = -1;
    present();
}
/* Screen savers: a picture of w x h pixels in blocks of 2*sc screen pixels, like picture cells.
 * fixed: colours 0-15 stay violet. prev: the picture shown before (or 0); rows that did not
 * change are skipped. Every row is built in normal memory and copied to the screen in one go:
 * the graphics memory is never read, which is very slow on real hardware. */
void ui_blit(const u8 *img, const u8 *prev, int w, int h, int fixed) {
    static u8 line[MAXW * 8 * 4 * 4];
    int bs = 2 * sc;
    u64 n = (u64)w * bs * fbb;
    if (n > sizeof line)
        return;
    const u32 *lo = fixed == 2 ? coll : fixed ? colv : col;
    for (int y = 0; y < h; y++) {
        const u8 *row = img + (u64)y * w;
        if (prev && !memcmp(row, prev + (u64)y * w, w))
            continue;
        u8 *q = line;
        for (int x = 0; x < w; x++) {
            u8 i = row[x];
            u32 c = i < 16 ? lo[i] : col[i];
            for (int b = 0; b < bs; b++) {
                if (fbb == 4)
                    *(u32 *)q = c;
                else
                    memcpy(q, &c, fbb);
                q += fbb;
            }
        }
        for (int r = 0; r < bs; r++)
            memcpy(fb + (u64)(oy + y * bs + r) * fbp + (u64)ox * fbb, line, n);
    }
    force = 1; /* afterwards the desktop is drawn again in full */
}
/* The whole screen black, also the border around the text grid */
void ui_blank(void) {
    for (u32 y = 0; y < fbh; y++)
        memset(fb + (u64)y * fbp, 0, (u64)fbw * fbb);
    force = 1;
}
void ui_show(void) {
    cx = -1;
    present();
}
/* Diagnosis build (make EXTRA=-DBOOTDIAG): each step of the start as a line on the screen,
 * shown at once, so the last line tells where a PC stops */
static int boot_hdr; /* lines at the top that stay (the hand-over of the USB controllers) */
void ui_bootstep(const char *s) {
    static int row;
    if (row < boot_hdr)
        row = boot_hdr;
    if (row >= H - 1) {
        fill(0, boot_hdr, W, H - boot_hdr, ' ', AT(C_VOID, C_LAV));
        row = boot_hdr;
    }
    char t[16]; /* time since the start: where it waits shows */
    ksnprintf(t, 16, "%3d.%02d ", (int)(ticks / 100), (int)(ticks % 100));
    text(0, row, AT(C_VOID, C_MID), t);
    text(7, row++, AT(C_VOID, C_LAV), s);
    present();
}
void ui_boothdr(const char *s) {
    if (boot_hdr >= 6)
        return;
    fill(0, boot_hdr, W, 1, ' ', AT(C_VOID, C_HOT));
    text(0, boot_hdr++, AT(C_VOID, C_HOT), s);
    present();
}
void ui_bootmark(int x, char c) { /* the poll running now, at the bottom right */
    put(W - 8 + x, H - 1, (u8)c, AT(C_HOT, C_VOID));
    present();
}
void ui_splash(void) {
#ifdef BOOTDIAG
    ui_bootstep("Start fertig, warte 10 s (unten rechts: U=USB C=CD P=Programme N=Netz)");
    u64 e0 = ticks + 1000;
    key_t k0;
    while (ticks < e0 && !key_poll(&k0))
        idle();
    return;
#endif
    static const char *l[] = {
        "#   #  ###   ###   #     #   #  #   #", "#   #   #   #   #  #      # #    # # ",
        "#   #   #   #   #  #       #      #  ", " # #    #   #   #  #       #     # # ",
        "  #    ###   ###   #####   #    #   #"};
    static const u8 c[] = {L_ROW1, L_ROW2, L_ROW3, L_ROW4, L_ROW5};
    int lx = (W - 74) / 2, ly = (H - 5) / 2;
    ui_fixed = 3; /* the boot logo always keeps its colours */
    fill(0, 0, W, H, ' ', AT(C_VOID, C_VOID));
    for (int y = 0; y < 5; y++)
        for (int x = 0; l[y][x]; x++)
            if (l[y][x] == '#') {
                put(lx + x * 2, ly + y, 0xDB, AT(C_VOID, c[y]));
                put(lx + 1 + x * 2, ly + y, 0xDB, AT(C_VOID, c[y]));
            }
    ui_fixed = 0;
    cx = -1;
    pal_set(0);
    present();
    key_t k;
    for (int i = 1; i <= 16; i++) {
        pal_set(i);
        present();
        u64 t = ticks + 3;
        while (ticks < t)
            idle();
    }
    u64 e = ticks + 200;
    while (ticks < e && !key_poll(&k))
        idle();
    while (key_poll(&k))
        ;
}
#include "spindle.h"
static int win_key(key_t k) {
    win_t *w = win_top();
    if (!w)
        return 0;
    int c = k.mods & M_CTRL, s = k.mods & M_SHIFT;
    if (w->ownkeys)
        return 0;
    if (c && !s && (k.key == K_LEFT || k.key == K_RIGHT || k.key == K_UP || k.key == K_DOWN) &&
        !w->zoomed) {
        int dx = k.key == K_LEFT    ? -1
                 : k.key == K_RIGHT ? 1
                                    : 0,
            dy = k.key == K_UP     ? -1
                 : k.key == K_DOWN ? 1
                                   : 0;
        int nx = w->x + dx, ny = w->y + dy;
        if (nx >= 0 && nx + w->w <= W)
            w->x = nx;
        if (ny >= 1 && ny + w->h <= H - 1)
            w->y = ny;
        return 1;
    }
    /* the size of a window is the program's: F5 zooms it, no free resizing */
    return 0;
}
int ui_keys_free;
void ui_run(void) {
    u64 nf = 0;
    ui_input = ticks;
    for (;;) {
        ui_render();
        present();
        key_t k;
        while (!key_poll(&k)) {
            ui_keys_free = 1; /* held keys belong to the window in front */
            if (saver_try[0]) { /* a screen saver package is being tried (run, the compiler) */
                static char t[VFS_PATH];
                strlcpy_(t, saver_try, VFS_PATH);
                saver_try[0] = 0;
                ui_keys_free = 0;
                saver_run_file(t);
                ui_input = ticks;
                continue;
            }
            /* screen saver after the chosen time without a key */
            if (saver_due()) {
                ui_keys_free = 0;
                saver_run(cfg_saver);
                ui_input = ticks;
                continue;
            }
            win_t *tw = win_top();
            if (tw && tw->app->frame && ticks >= nf) {
                nf = ticks + 4;
                tw->app->frame(tw);
                prog_bg(); /* music in the background first, before the (slow) drawing */
                ui_render();
                present();
            }
            if (prog_dirty && ticks >= nf) { /* a program in the background drew something */
                nf = ticks + 4;
                ui_render();
                present();
            }
            if (ticks / 100 != tick_sec) {
                tick_all();
                ui_render();
                present();
            }
            if (shot_save()) { /* Print Screen was pressed */
                ui_render();
                present();
            }
            idle();
        }
        /* programs in the background also run while keys come quickly one after the other (a game
         * held down), still with the held keys free as between two keys: a game asking for them
         * must not see them let go at every repeat */
        ui_keys_free = 1;
        prog_bg();
        ui_keys_free = 0; /* menus and dialogs of the system: no program sees the keys */
        ui_input = ticks;
        if (k.key == K_REBOOT) {
            a_reboot();
            continue;
        }
        {
            win_t *fw = win_top(); /* a full screen program gets every key, Esc closes it */
            if (fw && fw->full) {
                if (k.key == K_ESC)
                    a_close();
                else if (fw->app->key)
                    fw->app->key(fw, k);
                continue;
            }
        }
        if (k.key == K_F10 && !(k.mods & M_SHIFT)) { /* Shift+F10 is the program's context menu */
            menu(0);
            continue;
        }
        if (k.key == K_ESC) {
            a_close();
            continue;
        }
        if (k.mods & M_ALT) {
            int done = 0;
            for (int i = 0; i < NM; i++)
                if (k.key == (u16)mkey(i)) {
                    menu(i);
                    done = 1;
                    break;
                }
            if (done)
                continue;
            if (k.key == K_F3) {
                a_close();
                continue;
            }
        }
        switch (k.key) {
            case K_F1: {
                win_t *tw = win_top();
                if (tw && prog_wants(tw, K_F1))
                    break;
                app_help();
                continue;
            }
            case K_F2:
                app_launcher();
                continue;
            case K_F3:
                app_files();
                continue;
            case K_F4:
                app_shell();
                continue;
            case K_F5:
                a_zoom();
                continue;
            case K_F6:
                if (cfg_spin)
                    spindle_run();
                else
                    win_next();
                continue;
            case K_F7:
                app_web();
                continue;
            case K_F9:
                app_calc();
                continue;
        }
        if ((k.mods & M_CTRL) && k.key == 'w') {
            a_close();
            continue;
        }
        if (win_key(k))
            continue;
        win_t *w = win_top();
        if (w && w->app->key)
            w->app->key(w, k);
    }
}
