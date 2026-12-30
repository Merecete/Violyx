/* The spindle: with the window view "Spindle" (settings) the desktop shows one window at a time,
 * and F6 opens this view. The open windows hang round a turning rod: only the chosen one
 * straight on the right, all others at an angle (the next one in front on the left, the rest
 * behind the rod). Left/Right turn it, Enter brings the chosen window to
 * the front, Esc or F6 go back. With more than eight windows, the keys 1 to 9 switch between views
 * of up to eight. Every window keeps its size on the rod.
 *
 * Included by ui.c. The kernel uses no floating point, so all of it is fixed point: lengths in
 * thousandths of a unit, sines and cosines times 16384. The picture is drawn in logical pixels
 * (8 x 16 per cell) and put on the screen enlarged like the cells. */
#include "sintab.h"
int cfg_spin; /* window view: 0 normal, 1 spindle */
#define SP_MAX MAXWIN
typedef struct {
    win_t *w;
    u32 *cell;   /* the window as drawn: its cells */
    int cw, chh; /* size in cells */
    int tw, th;  /* size in logical pixels */
    int wu, hu;  /* size on the rod, in thousandths */
    struct {
        u8 id;
        const u8 *px;
        int stride;
    } g[GN]; /* the pictures its cells point to */
    int ng;
} sp_win;
static sp_win sp[SP_MAX];
static int sp_n;
static u32 *sp_img;           /* the picture, 0xRRGGBB */
static int sp_pw, sp_ph;      /* its size: the screen in logical pixels */
static long sp_f, sp_cx0, sp_cy0;
static u32 sp_rc[256], sp_rv[16], sp_rl[16]; /* the colours as 0xRRGGBB */
static int sp_press;          /* the arrow lit while turning: -1, 0, 1 */
#define SP_CZ (-6200L)        /* the camera: in front of the rod and above */
#define SP_CY 1550L
#define SP_R0 100L            /* the windows start this far from the middle of the rod */

static u32 sp_rgb_of(u32 c) {
    return ((c >> fbr) & 255) << 16 | ((c >> fbg) & 255) << 8 | ((c >> fbl) & 255);
}
static u32 sp_rgb3(const u8 *p) {
    return (u32)p[0] << 16 | (u32)p[1] << 8 | p[2];
}
static u32 sp_scale(u32 c, int k) { /* k/256, clamped */
    int r = (int)((c >> 16) & 255) * k >> 8, g = (int)((c >> 8) & 255) * k >> 8,
        b = (int)(c & 255) * k >> 8;
    if (r > 255)
        r = 255;
    if (g > 255)
        g = 255;
    if (b > 255)
        b = 255;
    return (u32)r << 16 | (u32)g << 8 | (u32)b;
}
static void sp_blend(int x, int y, u32 c, int a) {
    if (x < 0 || y < 16 || x >= sp_pw || y >= sp_ph - 16 || a <= 0)
        return;
    u32 *p = &sp_img[(long)y * sp_pw + x];
    if (a >= 256) {
        *p = c;
        return;
    }
    u32 o = *p;
    int r = (int)((o >> 16) & 255), g = (int)((o >> 8) & 255), b = (int)(o & 255);
    r += (((int)((c >> 16) & 255) - r) * a) >> 8;
    g += (((int)((c >> 8) & 255) - g) * a) >> 8;
    b += (((int)(c & 255) - b) * a) >> 8;
    *p = (u32)r << 16 | (u32)g << 8 | (u32)b;
}
/* angles in 1/32 degree */
#define SP_DEG 32
static void sp_sincos(long a, int *s, int *c) {
    a %= 360 * SP_DEG;
    if (a < 0)
        a += 360 * SP_DEG;
    int i = (int)(a >> 4), f = (int)(a & 15), j = (i + 1) % 720;
    *s = sintab[i] + (sintab[j] - sintab[i]) * f / 16;
    int ic = (i + 180) % 720, jc = (ic + 1) % 720;
    *c = sintab[ic] + (sintab[jc] - sintab[ic]) * f / 16;
}
static void sp_proj(long x, long y, long z, long *sx, long *sy) {
    long dz = z - SP_CZ;
    if (dz < 100)
        dz = 100;
    *sx = sp_cx0 + sp_f * x / dz;
    *sy = sp_cy0 + sp_f * (SP_CY - y) / dz;
}
static void sp_line(long x0, long y0, long x1, long y1, u32 c, int a) {
    long dx = x1 > x0 ? x1 - x0 : x0 - x1, dy = y1 > y0 ? y1 - y0 : y0 - y1;
    long sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, e = dx - dy;
    for (int n = 0; n < 4000; n++) {
        sp_blend((int)x0, (int)y0, c, a);
        if (x0 == x1 && y0 == y1)
            break;
        long e2 = 2 * e;
        if (e2 > -dy) {
            e -= dy;
            x0 += sx;
        }
        if (e2 < dx) {
            e += dx;
            y0 += sy;
        }
    }
}
static void sp_text(int x, int y, const char *s, u32 c) {
    while (*s) {
        const u8 *g = font[u8dec(&s) & 255];
        for (int r = 0; r < 16; r++)
            for (int k = 0; k < 8; k++)
                if (g[r] & (0x80 >> k))
                    sp_blend(x + k, y + r, c, 256);
        x += 8;
    }
}
static int sp_tlen(const char *s) {
    int n = 0;
    while (*s) {
        u8dec(&s);
        n++;
    }
    return n;
}
/* one pixel of a window as it was drawn */
static u32 sp_texel(const sp_win *s, int x, int y) {
    u32 v = s->cell[(y >> 4) * s->cw + (x >> 3)];
    int px = x & 7, py = y & 15;
    if (v >> 31) { /* a piece of a picture: 4 x 8 pixels in a cell */
        u8 id = (u8)(v >> 23);
        int ix = (v >> 8) & 255, iy = (v >> 16) & 127;
        for (int i = 0; i < s->ng; i++)
            if (s->g[i].id == id && s->g[i].px) {
                u8 c = s->g[i].px[(long)iy * 8 * s->g[i].stride + (long)(py >> 1) * s->g[i].stride +
                                  ix * 4 + (px >> 1)];
                return c < 16 ? ((v & 1) ? sp_rv[c] : sp_rc[c]) : sp_rc[c];
            }
        return sp_rc[C_PANEL];
    }
    const u32 *lo = (v >> 25) & 1 ? sp_rl : (v >> 24) & 1 ? sp_rv : sp_rc;
    u8 fi = (v >> 8) & 255, bi = (v >> 16) & 255;
    int on = font[v & 0xFF][py] & (0x80 >> px);
    if (on)
        return v & BAR_KEY ? sp_rgb_of(colk) : fi < 16 ? lo[fi] : sp_rc[fi];
    return bi < 16 ? lo[bi] : sp_rc[bi];
}
/* a window on the rod at angle ang (1/32 degree): brightness k/256, opacity a/256 */
static void sp_panel(const sp_win *w, long ang, int k, int a, int la, int sel) {
    int s, c;
    sp_sincos(ang, &s, &c);
    long wu = w->wu, hu = w->hu;
    long hx, hy_, tx, ty_; /* columns of the hinge and the far edge */
    sp_proj(c * SP_R0 >> 14, 0, s * SP_R0 >> 14, &hx, &hy_);
    sp_proj(c * (SP_R0 + wu) >> 14, 0, s * (SP_R0 + wu) >> 14, &tx, &ty_);
    long x0 = hx < tx ? hx : tx, x1 = hx < tx ? tx : hx;
    int back = c < 0; /* we see its back: drawn mirrored, so it still reads the right way round */
    if (back)
        k = k * 6 / 10;
    if (x0 < 0)
        x0 = 0;
    if (x1 >= sp_pw)
        x1 = sp_pw - 1;
    for (long X = x0; a > 4 && X <= x1; X++) {
        long dx2 = 2 * X + 1 - 2 * sp_cx0;
        long den = dx2 * s - 2 * sp_f * c;
        if (!den)
            continue;
        long d = dx2 * SP_CZ * 16384 / den;
        if (d < SP_R0 || d >= SP_R0 + wu)
            continue;
        long dz = (s * d >> 14) - SP_CZ;
        if (dz < 100)
            continue;
        long top = sp_cy0 * 256 + sp_f * 256 * (SP_CY - hu / 2) / dz;
        long bot = sp_cy0 * 256 + sp_f * 256 * (SP_CY + hu / 2) / dz;
        if (bot <= top)
            continue;
        int u = (int)((d - SP_R0) * w->tw / wu);
        if (u >= w->tw)
            u = w->tw - 1;
        if (back)
            u = w->tw - 1 - u;
        long ya = (top + 127) >> 8, yb = (bot - 128) >> 8;
        long step = ((long)w->th << 24) / (bot - top);
        long vq = (ya * 256 + 128 - top) * ((long)w->th << 16) / (bot - top);
        if (ya < 16) {
            vq += step * (16 - ya);
            ya = 16;
        }
        if (yb > sp_ph - 17)
            yb = sp_ph - 17;
        for (long y = ya; y <= yb; y++, vq += step) {
            int v = (int)(vq >> 16);
            if (v < 0)
                v = 0;
            if (v >= w->th)
                v = w->th - 1;
            /* the window is shown smaller than it is: four pixels mixed, so thin lines and
             * letters stay visible instead of falling through the gaps */
            int u1 = u + 1 < w->tw ? u + 1 : u, v1 = v + 1 < w->th ? v + 1 : v;
            u32 t0 = sp_texel(w, u, v), t1 = sp_texel(w, u1, v), t2 = sp_texel(w, u, v1),
                t3 = sp_texel(w, u1, v1);
            u32 t = ((((t0 >> 16) & 255) + ((t1 >> 16) & 255) + ((t2 >> 16) & 255) + ((t3 >> 16) & 255)) >> 2) << 16 |
                    ((((t0 >> 8) & 255) + ((t1 >> 8) & 255) + ((t2 >> 8) & 255) + ((t3 >> 8) & 255)) >> 2) << 8 |
                    (((t0 & 255) + (t1 & 255) + (t2 & 255) + (t3 & 255)) >> 2);
            sp_blend((int)X, (int)y, k < 256 ? sp_scale(t, k) : t, a);
        }
    }
    /* the outline */
    long q[4][2];
    sp_proj(c * SP_R0 >> 14, hu / 2, s * SP_R0 >> 14, &q[0][0], &q[0][1]);
    sp_proj(c * (SP_R0 + wu) >> 14, hu / 2, s * (SP_R0 + wu) >> 14, &q[1][0], &q[1][1]);
    sp_proj(c * (SP_R0 + wu) >> 14, -hu / 2, s * (SP_R0 + wu) >> 14, &q[2][0], &q[2][1]);
    sp_proj(c * SP_R0 >> 14, -hu / 2, s * SP_R0 >> 14, &q[3][0], &q[3][1]);
    u32 lc = sp_rgb3(pal[C_MID]);
    for (int i = 0; i < 4; i++) {
        int j = (i + 1) % 4;
        sp_line(q[i][0], q[i][1], q[j][0], q[j][1], lc, la);
    }
}
/* an octagonal prism around the axis from y0 to y1 (thousandths), filled in the colour of the
 * scheme and lit from the front left */
static u32 sp_outline(void) { /* black; white in the Dark scheme, where black would vanish */
    return cfg_scheme == 1 ? 0xFFFFFF : 0x000000;
}
static u32 sp_grid(void) { /* the edges: in the colour of the scheme; white in Light, dark in Dark */
    return cfg_scheme == 2 ? 0xFFFFFF : cfg_scheme == 1 ? 0x1A1A1A : sp_rgb3(pal[C_NEON]);
}
/* an edge of the wire frame with a border round it: pass 0 the border, pass 1 the line */
static void sp_wire(long x0, long y0, long x1, long y1, int pass, int a) {
    if (pass)
        sp_line(x0, y0, x1, y1, sp_grid(), a);
    else
        for (int dy = -1; dy <= 1; dy++)
            for (int dx = -1; dx <= 1; dx++)
                if (dx || dy)
                    sp_line(x0 + dx, y0 + dy, x1 + dx, y1 + dy, sp_outline(), a);
}
static void sp_prism(long rad, long y0, long y1, int a) {
    long pt[8][2], pb[8][2];
    for (int k = 0; k < 8; k++) {
        int s, c;
        sp_sincos((long)(2 * k + 1) * 45 * SP_DEG / 2, &s, &c);
        long x = rad * c >> 14, z = rad * s >> 14, X, Y;
        sp_proj(x, y1, z, &X, &Y);
        pt[k][0] = X, pt[k][1] = Y;
        sp_proj(x, y0, z, &X, &Y);
        pb[k][0] = X, pb[k][1] = Y;
    }
    /* only the edges: a wire frame you can see through; first all borders, then the lines */
    for (int pass = 0; pass < 2; pass++)
        for (int k = 0; k < 8; k++) {
            int n = (k + 1) % 8, s, c;
            sp_sincos((long)(k + 1) * 45 * SP_DEG, &s, &c); /* the normal of this side */
            int ea = s > -3000 ? a / 2 : a;                  /* the edges behind are fainter */
            sp_wire(pt[k][0], pt[k][1], pb[k][0], pb[k][1], pass, ea);
            sp_wire(pb[k][0], pb[k][1], pb[n][0], pb[n][1], pass, ea);
            sp_wire(pt[k][0], pt[k][1], pt[n][0], pt[n][1], pass, a);
        }
}
static void sp_arrow1(long x, long y, int dir, u32 c) {
    for (int t = 0; t < 2; t++)
        for (int j = 0; j < 16; j++)
            sp_blend((int)(x + dir * j), (int)y + t, c, 256);
    for (int j = 1; j < 6; j++)
        for (int t = 0; t < 2; t++) {
            sp_blend((int)(x + dir * (15 - j)), (int)(y - j + t), c, 256);
            sp_blend((int)(x + dir * (15 - j)), (int)(y + j + t), c, 256);
        }
}
static void sp_arrow(long x, long y, int dir, int hot) {
    if (hot)
        x += dir * 2;
    for (int dy = -1; dy <= 1; dy++) /* the outline: the arrow moved one pixel each way */
        for (int dx = -1; dx <= 1; dx++)
            if (dx || dy)
                sp_arrow1(x + dx, y + dy, dir, sp_outline());
    sp_arrow1(x, y, dir, sp_rgb3(pal[hot ? C_HOT : C_MID]));
}
static long sp_rodh(void) { /* the height of a window over the whole screen */
    return (long)(H - 2) * 16 * 2150 / sp_pw;
}
/* The foot is drawn first: every window hangs above it, so a window never seems to cut into it;
 * the rod and the arrows come between the windows behind and those in front. */
/* the foot: a flat cone, eight-sided, wide at the bottom and as narrow as the rod at the top */
static void sp_foot(int a) {
    long ph = sp_rodh(), y1 = -ph / 2 - 70, y0 = y1 - 110, rt = 110, rb = 430;
    long t[8][2], bo[8][2], T[8][3], B[8][3];
    for (int k = 0; k < 8; k++) {
        int s, c;
        sp_sincos((long)(2 * k + 1) * 45 * SP_DEG / 2, &s, &c);
        T[k][0] = rt * c >> 14, T[k][1] = y1, T[k][2] = rt * s >> 14;
        B[k][0] = rb * c >> 14, B[k][1] = y0, B[k][2] = rb * s >> 14;
        long dz = T[k][2] - SP_CZ;
        t[k][0] = sp_cx0 * 256 + sp_f * 256 * T[k][0] / dz;
        t[k][1] = sp_cy0 * 256 + sp_f * 256 * (SP_CY - y1) / dz;
        dz = B[k][2] - SP_CZ;
        bo[k][0] = sp_cx0 * 256 + sp_f * 256 * B[k][0] / dz;
        bo[k][1] = sp_cy0 * 256 + sp_f * 256 * (SP_CY - y0) / dz;
    }
    for (int pass = 0; pass < 2; pass++) /* first all borders, then the lines */
    for (int k = 0; k < 8; k++) {
        int n = (k + 1) % 8, s, c;
        sp_sincos((long)(k + 1) * 45 * SP_DEG, &s, &c); /* the direction of this side */
        /* its normal leans up: (c * h, rb - rt, s * h); the sides turned away are fainter */
        long h = y1 - y0, nx = c * h >> 14, ny = rb - rt, nz = s * h >> 14;
        long mx = (rt + rb) / 2 * c >> 14, my = (y0 + y1) / 2, mz = (rt + rb) / 2 * s >> 14;
        int ea = (0 - mx) * nx + (SP_CY - my) * ny + (SP_CZ - mz) * nz <= 0 ? a / 2 : a;
        sp_wire(t[k][0] >> 8, t[k][1] >> 8, bo[k][0] >> 8, bo[k][1] >> 8, pass, ea);
        sp_wire(bo[k][0] >> 8, bo[k][1] >> 8, bo[n][0] >> 8, bo[n][1] >> 8, pass, ea);
        sp_wire(t[k][0] >> 8, t[k][1] >> 8, t[n][0] >> 8, t[n][1] >> 8, pass, a);
    }
}
static void sp_rod(int a) {
    long ph = sp_rodh(), top = ph / 2 + 15, bot = -ph / 2 - 70; /* as high as the tallest window */
    sp_prism(75, bot, top, a);
    if (a > 128) {
        long lx, ly, rx, ry;
        sp_proj(-430, bot - 90, -430, &lx, &ly); /* beside the foot, low down */
        sp_proj(430, bot - 90, -430, &rx, &ry);
        sp_arrow(lx - 10, ly, -1, sp_press < 0);
        sp_arrow(rx + 10, ry, 1, sp_press > 0);
    }
}
static u32 *sp_bg; /* the background of the desktop, drawn once when the spindle opens */
static void sp_back(void) {
    long o = 16L * sp_pw, n = (long)(sp_ph - 32) * sp_pw;
    if (sp_bg)
        memcpy(sp_img + o, sp_bg + o, (u64)n * 4);
    else
        for (long i = 0; i < n; i++)
            sp_img[o + i] = sp_rc[C_VOID];
}
/* the angle of place i of n (1/32 degree): 0 the chosen one (360 = the same place again), 1 the
 * next one in front on the left, then behind the rod from the left to behind the chosen one */
static long sp_place(long i, int n) {
    if (i <= 0)
        return 360L * SP_DEG;
    if (i >= n)
        return 0;
    if (i == 1)
        return 215L * SP_DEG;
    if (n <= 3)
        return 145L * SP_DEG;
    return 145L * SP_DEG - (i - 2) * 120L * SP_DEG / (n - 3);
}
/* the windows first .. first+n-1, turned by s/256 steps, all of it at opacity all/256 */
static void sp_scene(int first, int n, long s, int all, int sel) {
    struct {
        int i, k, a, la, sel;
        long ang, depth;
    } p[16];
    int m = 0;
    /* the chosen one straight on the right; the next one at an angle in front on the left; the
     * others at an angle behind the rod, from the left round to behind the chosen one. Turning
     * moves every window one place, all the same way round. */
    long span = (long)n * 256;
    for (int j = 0; j < n; j++) {
        long r = ((long)j * 256 - s) % span;
        if (r < 0)
            r += span;
        long i0 = r >> 8, f = r & 255;
        long ang = sp_place(i0, n) + (sp_place(i0 + 1, n) - sp_place(i0, n)) * f / 256;
        int si, co;
        sp_sincos(ang, &si, &co);
        int chosen = r < 128 || r > span - 128;
        p[m].i = first + j;
        p[m].ang = ang;
        p[m].sel = 0;
        p[m].k = chosen ? 256 : 128 + (co > 0 ? 64 * co / 16384 : 0);
        p[m].a = all;
        p[m].la = all * 9 / 10;
        p[m].depth = si * (SP_R0 + sp[first + j].wu / 2) >> 14;
        m++;
    }
    for (int a = 0; a < m; a++) /* far ones first */
        for (int b = a + 1; b < m; b++)
            if (p[b].depth > p[a].depth) {
                __typeof__(p[0]) t = p[a];
                p[a] = p[b];
                p[b] = t;
            }
    sp_foot(all);
    int rod = 0;
    for (int k = 0; k < m; k++) {
        if (!rod && p[k].depth <= 0) {
            sp_rod(all);
            rod = 1;
        }
        sp_panel(&sp[p[k].i], p[k].ang, p[k].k, p[k].a, p[k].la, p[k].sel);
    }
    if (!rod)
        sp_rod(all);
}
/* the bars: the menu bar as always with "Spindle" as its last menu, below the keys */
static void sp_bars(int views) {
    (void)views;
    bar(-1); /* the menus of the chosen window: it is in front while the spindle is open */
    status(); /* the bar at the bottom as always */
    for (int x = 0; x < W; x++) {
        cell(x, 0, sb[0][x], 0);
        cell(x, H - 1, sb[H - 1][x], 0);
    }
}
static void sp_show(void) {
    static u32 line[MAXW * 8 * 4];
    for (int y = 16; y < sp_ph - 16; y++) {
        const u32 *s = sp_img + (long)y * sp_pw;
        u32 *q = line;
        for (int x = 0; x < sp_pw; x++) {
            u32 c = s[x];
            u32 v = ((c >> 16) & 255) << fbr | ((c >> 8) & 255) << fbg | (c & 255) << fbl;
            for (int b = 0; b < sc; b++)
                *q++ = v;
        }
        for (int r = 0; r < sc; r++) {
            u8 *d = fb + (u64)(oy + y * sc + r) * fbp + (u64)ox * fbb;
            if (fbb == 4)
                memcpy(d, line, (u64)sp_pw * sc * 4);
            else
                for (int x = 0; x < sp_pw * sc; x++)
                    memcpy(d + x * fbb, &line[x], fbb);
        }
    }
}
/* one picture: the view with the chosen window, the name below, the views at the top right */
static void sp_draw(int first, int n, long s, int all, int view, int views, int name) {
    sp_back();
    sp_scene(first, n, s, all, 1);
    if (views > 1) {
        const char *t = TR("Ansicht", "View");
        int x = sp_pw - 8 * (sp_tlen(t) + 1 + 3 * views) - 8;
        sp_text(x, 24, t, sp_rgb3(pal[C_MID]));
        x += 8 * (sp_tlen(t) + 1);
        for (int v = 0; v < views; v++) {
            char b[4] = {(char)('1' + v), 0};
            if (v == view) {
                for (int y = 24; y < 40; y++)
                    for (int xx = x - 8; xx < x + 16; xx++)
                        sp_blend(xx, y, sp_rgb3(pal[C_SEL]), 256);
                sp_text(x, 24, b, sp_rgb3(pal[C_GLOW]));
            } else
                sp_text(x, 24, b, sp_rgb3(pal[C_MID]));
            x += 24;
        }
    }
    (void)name; /* the name of the chosen window is in the menu bar */
    sp_show();
}
static void sp_cells_free(void) {
    for (int i = 0; i < sp_n; i++)
        kfree(sp[i].cell);
    sp_n = 0;
}
static void sp_free(void) {
    sp_cells_free();
    kfree(sp_img);
    kfree(sp_bg);
    sp_img = sp_bg = 0;
}
/* takes a picture of every window: each one drawn alone, its cells kept; and of the
 * background of the desktop */
static int sp_take(void) {
    ui_render(); /* puts the full screen windows where they belong */
    sp_cells_free();
    __typeof__(gt[0]) keep[GN];
    int kn = gn, kx = gnext;
    memcpy(keep, gt, sizeof keep);
    if (!sp_bg && (sp_bg = kmalloc((u64)sp_pw * sp_ph * 4))) {
        sp_win d; /* the whole screen as one window */
        static u32 cells[MAXH * MAXW];
        wall_paint();
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++)
                cells[y * W + x] = sb[y][x] & ~(sb[y][x] >> 31 ? HALF_PX : HALF_CH);
        d.cell = cells;
        d.cw = W;
        d.ng = gn;
        for (int g = 0; g < gn; g++) {
            d.g[g].id = gt[g].id;
            d.g[g].px = gt[g].px;
            d.g[g].stride = gt[g].stride;
        }
        for (int y = 16; y < sp_ph - 16; y++)
            for (int x = 0; x < sp_pw; x++)
                sp_bg[(long)y * sp_pw + x] = sp_texel(&d, x, y);
    }
    for (int i = 0; i < MAXWIN; i++) {
        win_t *w = &wins[i];
        if (!w->app)
            continue;
        sp_win *s = &sp[sp_n];
        s->w = w;
        s->cw = w->w;
        s->chh = w->h;
        s->cell = kmalloc((u64)s->cw * s->chh * 4);
        if (!s->cell) {
            memcpy(gt, keep, sizeof keep);
            gn = kn;
            gnext = kx;
            return 0;
        }
        sp_n++;
        gn = 0; /* only the pictures of this window */
        draw_win(w, 1);
        for (int y = 0; y < s->chh; y++)
            for (int x = 0; x < s->cw; x++) {
                int X = w->x + x, Y = w->y + y;
                s->cell[y * s->cw + x] = X >= 0 && Y >= 0 && X < W && Y < H
                                             ? sb[Y][X] & ~(sb[Y][X] >> 31 ? HALF_PX : HALF_CH)
                                             : ' ' | (u32)C_PANEL << 16;
            }
        s->ng = gn;
        for (int g = 0; g < gn; g++) {
            s->g[g].id = gt[g].id;
            s->g[g].px = gt[g].px;
            s->g[g].stride = gt[g].stride;
        }
        s->tw = s->cw * 8;
        s->th = s->chh * 16;
        s->wu = (int)((long)s->tw * 2150 / sp_pw);
        s->hu = (int)((long)s->th * 2150 / sp_pw);
    }
    memcpy(gt, keep, sizeof keep); /* the pictures of the desktop as they were */
    gn = kn;
    gnext = kx;
    cx = -1;
    return sp_n;
}
/* While a menu is open the spindle stays underneath: its last picture, at half size in the 256
 * colours, as a picture in the cells (id 251). */
#define SP_PIC 251
static u8 *sp_pic;
static u16 *sp_near; /* nearest colour + 1 for 15-bit colours, 0: not known yet */
static u8 sp_nearest(u32 c) {
    int key = (int)((c >> 19) & 31) << 10 | (int)((c >> 11) & 31) << 5 | (int)((c >> 3) & 31);
    if (sp_near[key])
        return (u8)(sp_near[key] - 1);
    int r = (int)((c >> 16) & 255), g = (int)((c >> 8) & 255), bl = (int)(c & 255), best = 0;
    long bd = 1L << 40;
    for (int i = 0; i < 256; i++) {
        u32 q = sp_rc[i];
        long dr = r - (int)((q >> 16) & 255), dg = g - (int)((q >> 8) & 255), db = bl - (int)(q & 255);
        long d = 3 * dr * dr + 4 * dg * dg + 2 * db * db;
        if (d < bd)
            bd = d, best = i;
    }
    sp_near[key] = (u16)(best + 1);
    return (u8)best;
}
static void sp_under(void) {
    if (!sp_pic)
        return;
    for (int y = 1; y < H - 1; y++)
        for (int x = 0; x < W; x++)
            gput(x, y, SP_PIC, sp_pic, W * 4, x, y);
}
static int sp_active;
/* a menu (m >= 0) or the programs overview (m < 0) over the spindle; 1: the windows have
 * changed (something was started or closed), the spindle closes */
static int sp_menu(int m) {
    win_t *before[MAXWIN];
    int nb = nw;
    memcpy(before, z, sizeof before);
    int pw = W * 4, ph = H * 8;
    sp_pic = kmalloc((u64)pw * ph);
    if (!sp_near)
        sp_near = kmalloc(32768 * 2);
    if (sp_near)
        memset(sp_near, 0, 32768 * 2);
    if (sp_pic && sp_near)
        for (int y = 0; y < ph; y++)
            for (int x = 0; x < pw; x++) {
                const u32 *a = sp_img + (long)(2 * y) * sp_pw + 2 * x, *c = a + sp_pw;
                u32 rr = ((a[0] >> 16 & 255) + (a[1] >> 16 & 255) + (c[0] >> 16 & 255) + (c[1] >> 16 & 255)) / 4,
                    gg = ((a[0] >> 8 & 255) + (a[1] >> 8 & 255) + (c[0] >> 8 & 255) + (c[1] >> 8 & 255)) / 4,
                    bb = ((a[0] & 255) + (a[1] & 255) + (c[0] & 255) + (c[1] & 255)) / 4;
                sp_pic[(long)y * pw + x] = sp_nearest(rr << 16 | gg << 8 | bb);
            }
    else {
        kfree(sp_pic);
        sp_pic = 0;
    }
    /* the spindle was drawn straight onto the screen, past the cells: what the screen remembers
     * of its cells is out of date, so everything is drawn anew (else a menu or the overview
     * that looks the same as last time would not be drawn at all) */
    force = 1;
    ui_under(sp_under);
    launcher_picked = 0;
    if (m >= 0)
        menu(m);
    else
        app_launcher(); /* F2: the overview as on the desktop, the spindle behind it */
    ui_under(0);
    gfx_forget(SP_PIC);
    kfree(sp_pic);
    sp_pic = 0;
    if (nw != nb || launcher_picked) /* something was started: show it */
        return 1;
    for (int i = 0; i < nw; i++) { /* a window that is new, or one that went */
        int found = 0;
        for (int j = 0; j < nb; j++)
            if (z[i] == before[j])
                found = 1;
        if (!found)
            return 1;
    }
    return 0;
}
static key_t sp_k; /* a key that came while turning: handled next */
static int sp_have;
static int key_peek(void) {
    if (!sp_have && key_poll(&sp_k))
        sp_have = 1;
    return sp_have;
}
static int sp_get(key_t *k) {
    ui_input = ticks; /* a key: the screen saver waits again */
    if (sp_have) {
        *k = sp_k;
        sp_have = 0;
        return 1;
    }
    return key_poll(k);
}
static int sp_wait(int ms) { /* lets programs in the background run; 1 when a key is waiting */
    u64 until = ticks + (u64)(ms / 10);
    do {
        prog_bg();
        if (key_peek())
            return 1;
        idle();
    } while (ticks < until);
    return 0;
}
void spindle_run(void) {
    if (!nw || sp_active)
        return;
    sp_pw = W * 8;
    sp_ph = H * 16;
    for (int i = 0; i < 256; i++)
        sp_rc[i] = sp_rgb_of(col[i]);
    for (int i = 0; i < 16; i++) {
        sp_rv[i] = sp_rgb_of(colv[i]);
        sp_rl[i] = sp_rgb_of(coll[i]);
    }
    sp_img = kmalloc((u64)sp_pw * sp_ph * 4);
    if (!sp_img)
        return;
    if (!sp_take()) {
        sp_free();
        force = 1;
        return;
    }
    sp_active = 1;
    /* the size of the scene follows the screen: the height, but not wider than it allows */
    sp_f = (long)sp_ph * 27 / 10;
    if (sp_f > (long)sp_pw * 5 / 3)
        sp_f = (long)sp_pw * 5 / 3;
    sp_cx0 = (long)sp_pw * 37 / 100;
    sp_cy0 = (long)sp_ph * 45 / 100 - sp_f * SP_CY / -SP_CZ;
    /* the order of the windows before: Esc brings it back */
    win_t *zs[MAXWIN];
    int nzs = nw;
    memcpy(zs, z, sizeof zs);
    int sel = 0;
    win_t *top = win_top();
    for (int i = 0; i < sp_n; i++)
        if (sp[i].w == top)
            sel = i;
    int views = (sp_n + 7) / 8; /* eight windows in each view, at most nine views (72 windows) */
    int view = sel / 8, pos[9] = {0};
    pos[view] = sel % 8;
#define SP_FIRST(v) ((v) * 8)
#define SP_COUNT(v) (sp_n - (v) * 8 < 8 ? sp_n - (v) * 8 : 8)
    sp_press = 0;
    int back = 0; /* Esc: the old order again */
    u64 sec = ticks / 100 + 1;
    int redraw = 1;
    for (;;) {
        int n = SP_COUNT(view), first = SP_FIRST(view);
        if (redraw) {
            win_raise(sp[first + pos[view]].w); /* its menus in the bar */
            sp_bars(views);
            sp_draw(first, n, (long)pos[view] * 256, 256, view, views, first + pos[view]);
            redraw = 0;
        }
        if (!sp_wait(1000)) {
            if (saver_due()) { /* the screen saver, then the spindle as it was */
                saver_run(cfg_saver);
                ui_input = ticks;
                redraw = 1;
                continue;
            }
            if (ticks / 100 >= sec) { /* the clock in the bar */
                sec = ticks / 100 + 1;
                sp_bars(views);
            }
            continue;
        }
        key_t k;
        if (!sp_get(&k))
            continue;
        if (k.key == K_ESC || k.key == K_F6) {
            back = 1;
            break;
        }
        if (k.key == K_ENTER)
            break; /* the chosen window is in front already */
        if ((k.key == K_F1 || k.key == K_F3 || k.key == K_F4 || k.key == K_F5 || k.key == K_F7 ||
             k.key == K_F9) &&
            !(k.mods & M_ALT)) {
            key_unget(k); /* as on the desktop, for the chosen window */
            break;
        }
        int m = -1, over = 0;
        if (k.key == K_F2 && !(k.mods & M_ALT))
            over = 1, m = -2; /* the programs overview over the spindle */
        else if (k.key == K_F10 && !(k.mods & M_SHIFT))
            over = 1, m = 0;
        else if (k.mods & M_ALT)
            for (int i = 0; i < NM; i++)
                if (k.key == (u16)mkey(i))
                    over = 1, m = i;
        if (over) {
            if (sp_menu(m))
                break; /* a window opened or closed: back to the desktop */
            if (!nw || !sp_take()) /* the menu may have changed what a window shows */
                break;
            redraw = 1;
            continue;
        }
        if ((k.key == K_LEFT || k.key == K_RIGHT) && n > 1) {
            int d = k.key == K_RIGHT ? 1 : -1;
            sp_press = d;
            /* turning: about 0.3 seconds, eased; a key in between ends it at once */
            u64 t0 = ticks;
            for (;;) {
                long t = (long)(ticks - t0) * 256 / 30;
                if (t >= 256 || key_peek())
                    break;
                long e = t * t * (768 - 2 * t) >> 16; /* smoothstep */
                sp_draw(first, n, (long)pos[view] * 256 + d * e, 256, view, views, -1);
                prog_bg();
            }
            pos[view] = (pos[view] + d + n) % n;
            sp_press = 0;
            redraw = 1;
            continue;
        }
        if (k.key >= '1' && k.key <= '9' && k.key - '1' < views && k.key - '1' != view) {
            int to = k.key - '1', m2 = SP_COUNT(to);
            u64 t0 = ticks;
            for (;;) { /* the old view turns away, the new one turns in */
                long t = (long)(ticks - t0) * 256 / 35;
                if (t >= 256 || key_peek())
                    break;
                long e = t * t * (768 - 2 * t) >> 16;
                sp_draw(first, n, (long)pos[view] * 256 + e * 640 / 256, 256 - e, view, views, -1);
                prog_bg();
            }
            t0 = ticks;
            for (;;) {
                long t = (long)(ticks - t0) * 256 / 35;
                if (t >= 256 || key_peek())
                    break;
                long e = t * t * (768 - 2 * t) >> 16;
                sp_draw(SP_FIRST(to), m2, (long)pos[to] * 256 - (256 - e) * 640 / 256, e, to, views, -1);
                prog_bg();
            }
            view = to;
            redraw = 1;
            continue;
        }
    }
    if (back && nw == nzs)
        memcpy(z, zs, sizeof zs);
    sp_free();
    sp_active = 0;
    force = 1;
    ui_render();
    present();
}
