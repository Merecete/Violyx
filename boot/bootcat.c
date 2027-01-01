/* Boot-Cat: the boot loader of Violyx (UEFI).
 *
 * It finds the system of an installed Violyx in VioFS (/system/boot, with boot.conf), or on a
 * live medium on its FAT partition or the ISO 9660 file system of a CD; lists other systems of
 * the computer as a boot manager; shows the menu of the new and the previous version after an
 * update; and starts the kernel. Kernel and Boot-Cat speak the Violyx boot protocol
 * (kernel/vxboot.h): screen, memory map, the direct map of memory, ACPI, where the kernel came
 * from, modules, EFI system table and EFI memory map. A kernel of 0.5.1 or older (the previous
 * version after an update) gets the same in the older form it expects (old_answer).
 *
 * Copyright (c) 2026-2027, Merecete
 * SPDX-License-Identifier: BSD-3-Clause */
#include "efi.h"
#include "../kernel/vxboot.h"
#include "font.h"
#include "../kernel/viofs.h"

#define HHDM      0xffff800000000000ull
#define PAGE      4096ull
#define BIG       0x200000ull
#define MAXENT    8
#define MAXMOD    4
#define MAXMAP    1024

static system_table *ST;
static boot_services *BS;
static handle IMG;
static handle self_dev; /* the partition Boot-Cat was started from */

/* ---------- small helpers ---------- */
void *memset(void *d, int c, size_t n) {
    u8 *p = d;
    while (n--)
        *p++ = (u8)c;
    return d;
}
void *memcpy(void *d, const void *s, size_t n) {
    u8 *a = d;
    const u8 *b = s;
    while (n--)
        *a++ = *b++;
    return d;
}
void *memmove(void *d, const void *s, size_t n) {
    u8 *a = d;
    const u8 *b = s;
    if (a < b)
        while (n--)
            *a++ = *b++;
    else
        while (n--)
            a[n] = b[n];
    return d;
}
/* what the VioFS code (kernel/viofs.c, built in) needs */
size_t strlen(const char *s) {
    size_t n = 0;
    while (s[n])
        n++;
    return n;
}
int memcmp(const void *a, const void *b, size_t n) {
    const u8 *x = a, *y = b;
    for (; n; n--, x++, y++)
        if (*x != *y)
            return *x - *y;
    return 0;
}
int strcmp(const char *a, const char *b) {
    for (; *a && *a == *b; a++, b++)
        ;
    return (u8)*a - (u8)*b;
}
int strncmp(const char *a, const char *b, size_t n) {
    for (; n && *a && *a == *b; n--, a++, b++)
        ;
    return n ? (u8)*a - (u8)*b : 0;
}
void *kmalloc(size_t n) {
    void *p;
    return BS->alloc_pool(M_LOADER_DATA, n, &p) ? 0 : p;
}
void kfree(void *p) {
    if (p)
        BS->free_pool(p);
}
static int memeq(const void *a, const void *b, size_t n) {
    const u8 *x = a, *y = b;
    while (n--)
        if (*x++ != *y++)
            return 0;
    return 1;
}
static size_t slen(const char *s) {
    size_t n = 0;
    while (s[n])
        n++;
    return n;
}
static int lower(int c) {
    return c >= 'A' && c <= 'Z' ? c + 32 : c;
}
static void say(const char *s) { /* a line on the firmware's text console (errors only) */
    u16 b[160];
    int i = 0;
    while (*s && i < 157)
        b[i++] = (u8)*s++;
    b[i++] = '\r';
    b[i++] = '\n';
    b[i] = 0;
    ST->con_out->out(ST->con_out, b);
}
/* how Violyx recognises Boot-Cat on its boot partition (and keeps it up to date) */
__attribute__((used)) static const char marker[] = "BOOT-CAT-LOADER " "1";
static void fail(const char *s) {
    ST->con_out->clear(ST->con_out);
    say("Boot-Cat");
    say("");
    say(s);
    for (;;)
        BS->stall(1000000);
}
/* pages below 4 GB when it matters (page tables, stack: they must be reachable while switching) */
static u64 pages(u64 n, u32 type, int low) {
    u64 a = low ? 0xFFFFFFFFull : 0;
    if (BS->alloc_pages(low ? MAX_ADDRESS : ANY_PAGES, type, n, &a))
        fail("Out of memory");
    memset((void *)a, 0, n * PAGE);
    return a;
}

/* ---------- files: the FAT partition, or ISO 9660 on a CD ---------- */
static file *root;
static block_io *disk; /* the whole disk or CD Boot-Cat came from */
static int optical;

static int disk_read(u64 off, u64 n, void *dst) {
    u32 bs = disk->media->block_size;
    u64 first = off / bs, last = (off + n + bs - 1) / bs;
    if ((off % bs) == 0 && (n % bs) == 0)
        return !disk->read(disk, disk->media->media_id, first, n, dst);
    u64 len = (last - first) * bs;
    u8 *tmp;
    if (BS->alloc_pool(M_LOADER_DATA, len, (void **)&tmp))
        return 0;
    int ok = !disk->read(disk, disk->media->media_id, first, len, tmp);
    if (ok)
        memcpy(dst, tmp + off % bs, n);
    BS->free_pool(tmp);
    return ok;
}
/* finds a path like /boot/violyx.elf on the CD: position and size */
static int iso_find(const char *path, u64 *pos, u64 *size) {
    u8 pvd[2048];
    if (!disk || !disk_read(16 * 2048ull, 2048, pvd) || !memeq(pvd + 1, "CD001", 5))
        return 0;
    u64 ext = *(u32 *)(pvd + 156 + 2), len = *(u32 *)(pvd + 156 + 10);
    while (*path == '/')
        path++;
    while (*path) {
        const char *e = path;
        while (*e && *e != '/')
            e++;
        size_t nl = (size_t)(e - path);
        u8 *dir;
        if (BS->alloc_pool(M_LOADER_DATA, len + 2048, (void **)&dir) || !disk_read(ext * 2048, len, dir))
            return 0;
        int found = 0;
        for (u64 o = 0; o < len;) {
            u8 rl = dir[o];
            if (!rl) { /* the rest of this sector is empty */
                o = (o / 2048 + 1) * 2048;
                continue;
            }
            u8 n = dir[o + 32];
            const u8 *nm = dir + o + 33;
            u8 l = n;
            for (u8 i = 0; i < n; i++)
                if (nm[i] == ';')
                    l = i; /* "VIOLYX.ELF;1" */
            if (l && nm[l - 1] == '.')
                l--;
            int same = l == nl;
            for (u8 i = 0; same && i < l; i++)
                same = lower(nm[i]) == lower(path[i]);
            if (same) {
                ext = *(u32 *)(dir + o + 2);
                len = *(u32 *)(dir + o + 10);
                found = 1;
                break;
            }
            o += rl;
        }
        BS->free_pool(dir);
        if (!found)
            return 0;
        path = *e ? e + 1 : e;
    }
    *pos = ext * 2048;
    *size = len;
    return 1;
}
/* VioFS: the system files of an installed Violyx live in /system/boot there. The partition is
 * found by its type in the GPT of the disk Boot-Cat came from; it is only read. */
static int vio_on;
/* the VioFS code asks for sectors of the whole disk (it adds the start of the partition itself) */
static int v_rd(uint64_t sec, void *b) {
    return !disk_read(sec * 512, 512, b);
}
static int v_rdn(uint64_t sec, uint32_t n, void *b) {
    return !disk_read(sec * 512, (u64)n * 512, b);
}
static int v_wr(uint64_t sec, const void *b) {
    (void)sec;
    (void)b;
    return -1; /* Boot-Cat never writes */
}
static int v_fl(void) {
    return 0;
}
static void vio_mount(void) {
    if (!disk || optical || disk->media->block_size != 512)
        return;
    u8 h[512];
    if (!disk_read(512, 512, h) || !memeq(h, "EFI PART", 8))
        return;
    u64 el = *(u64 *)(h + 72);
    u32 cnt = *(u32 *)(h + 80), esz = *(u32 *)(h + 84);
    if (esz < 128 || esz > 512 || cnt > 256)
        return;
    u8 e[512];
    for (u32 i = 0; i < cnt; i++) {
        if (!disk_read(el * 512 + (u64)i * esz, esz, e))
            return;
        if (!memeq(e, "VIOLYXFSPARTITN1", 16))
            continue;
        u64 a = *(u64 *)(e + 32), b = *(u64 *)(e + 40);
        if (b <= a)
            return;
        vfs_dev d = {v_rd, v_wr, v_fl, a, b - a + 1, v_rdn, 0};
        vio_on = !vfs_mount(&d);
        return;
    }
}
/* reads a whole file into fresh pages of the given type; size in *n */
static u8 *load(const char *path, u32 type, u64 *n) {
    if (memeq(path, "/system/", 8)) { /* from VioFS */
        vfs_ent e;
        if (!vio_on || vfs_stat(path, &e) || e.dir || !e.size)
            return 0;
        u8 *b = (u8 *)pages((e.size + PAGE - 1) / PAGE + 1, type, 0);
        if (vfs_read(path, b, e.size) != (int64_t)e.size)
            return 0;
        *n = e.size;
        return b;
    }
    if (root) {
        u16 w[200];
        int i = 0;
        for (const char *p = path; *p && i < 199; p++)
            w[i++] = *p == '/' ? '\\' : (u8)*p;
        w[i] = 0;
        file *f;
        if (!root->open(root, &f, w, 1, 0)) {
            u8 info[512];
            u64 is = sizeof info;
            if (!f->info(f, &G_FILE_INFO, &is, info)) {
                u64 size = *(u64 *)(info + 8);
                u8 *b = (u8 *)pages((size + PAGE - 1) / PAGE + 1, type, 0);
                u64 got = size;
                if (!f->read(f, &got, b) && got == size) {
                    f->close(f);
                    *n = size;
                    return b;
                }
            }
            f->close(f);
        }
    }
    u64 pos, size;
    if (iso_find(path, &pos, &size)) {
        u8 *b = (u8 *)pages((size + PAGE - 1) / PAGE + 1, type, 0);
        if (disk_read(pos, (size + 2047) / 2048 * 2048, b)) {
            *n = size;
            return b;
        }
    }
    return 0;
}

/* ---------- where Boot-Cat came from ---------- */
static u32 part_index, mbr_id;
static u8 disk_guid[16], part_guid[16];
static void boot_device(void) {
    loaded_image *li;
    if (BS->handle_proto(IMG, &G_LOADED_IMAGE, (void **)&li))
        fail("No loaded image");
    self_dev = li->device;
    fs *v;
    if (!BS->handle_proto(li->device, &G_FS, (void **)&v))
        v->open_volume(v, &root);
    dev_path *dp;
    if (BS->handle_proto(li->device, &G_DEVICE_PATH, (void **)&dp))
        return;
    /* copy the path up to the partition (hard disk) or boot image (CD) node and look for the
     * block device of the whole disk there */
    u8 cut[1024];
    u64 o = 0;
    for (dev_path *n = dp; n->type != 0x7F && o + n->len + 4 < sizeof cut; n = (dev_path *)((u8 *)n + n->len)) {
        if (n->len < 4)
            break;
        if (n->type == 4 && n->sub == 1) { /* hard disk: partition number and signature */
            const u8 *h = (const u8 *)n;
            part_index = *(const u32 *)(h + 4);
            if (h[41] == 1)
                mbr_id = *(const u32 *)(h + 24);
            else if (h[41] == 2)
                memcpy(part_guid, h + 24, 16);
            break;
        }
        if (n->type == 4 && n->sub == 2) { /* El Torito boot image on a CD */
            optical = 1;
            break;
        }
        memcpy(cut + o, n, n->len);
        o += n->len;
    }
    dev_path *end = (dev_path *)(cut + o);
    end->type = 0x7F;
    end->sub = 0xFF;
    end->len = 4;
    void *p = cut;
    handle h;
    if (!BS->locate_device_path(&G_BLOCK_IO, &p, &h) && ((dev_path *)p)->type == 0x7F &&
        !BS->handle_proto(h, &G_BLOCK_IO, (void **)&disk)) {
        if (disk->media->block_size == 2048)
            optical = 1;
        if (!optical) {
            u8 b[4096];
            if (disk->media->block_size <= sizeof b && disk_read(disk->media->block_size, 512, b) &&
                memeq(b, "EFI PART", 8))
                memcpy(disk_guid, b + 56, 16);
        }
    }
}

/* ---------- the configuration (boot.conf, the same form as limine.conf of earlier versions) ---------- */
typedef struct {
    char name[48], path[128], mods[MAXMOD][128];
    int nmods;
} entry;
static entry ents[MAXENT];
static int nent, timeout;

static const char *strip_boot(const char *v) { /* boot():/boot/x -> /boot/x */
    if (memeq(v, "boot():", 7))
        return v + 7;
    return v;
}
static void copy_val(char *d, const char *v, size_t max) {
    size_t i = 0;
    while (v[i] && v[i] != '\n' && v[i] != '\r' && i < max - 1) {
        d[i] = v[i];
        i++;
    }
    d[i] = 0;
}
static void parse_conf(const char *c, u64 n) {
    entry *e = 0;
    for (u64 i = 0; i < n;) {
        const char *l = c + i;
        u64 ll = 0;
        while (i + ll < n && l[ll] != '\n')
            ll++;
        char line[256];
        copy_val(line, l, ll + 1 < sizeof line ? ll + 1 : sizeof line);
        i += ll + 1;
        const char *s = line;
        while (*s == ' ' || *s == '\t')
            s++;
        if (*s == '/') { /* a new entry */
            if (nent < MAXENT) {
                e = &ents[nent++];
                memset(e, 0, sizeof *e);
                copy_val(e->name, s + 1, sizeof e->name);
            } else
                e = 0;
            continue;
        }
        const char *colon = s;
        while (*colon && *colon != ':')
            colon++;
        if (!*colon)
            continue;
        size_t kl = (size_t)(colon - s);
        const char *v = colon + 1;
        while (*v == ' ')
            v++;
        if (kl == 7 && memeq(s, "timeout", 7) && !e) {
            timeout = 0;
            for (; *v >= '0' && *v <= '9'; v++)
                timeout = timeout * 10 + *v - '0';
        } else if (e && kl == 4 && memeq(s, "path", 4))
            copy_val(e->path, strip_boot(v), sizeof e->path);
        else if (e && kl == 11 && memeq(s, "module_path", 11) && e->nmods < MAXMOD)
            copy_val(e->mods[e->nmods++], strip_boot(v), sizeof e->mods[0]);
    }
}

/* ---------- the screen ---------- */
static gop *G;
static u32 *fb, fbw, fbh, fbs;
static int rgb_order; /* 0: red in the lowest byte, 1: blue in the lowest byte */
static u32 rgb(u32 c) {
    return rgb_order ? c : ((c & 0xFF) << 16) | (c & 0xFF00) | ((c >> 16) & 0xFF);
}
static void screen_init(void) {
    if (BS->locate_proto(&G_GOP, 0, (void **)&G) || !G->mode)
        fail("No graphics (GOP)");
    /* the monitor's own resolution from its EDID, else the current one; small ones grow */
    u32 want_w = 0, want_h = 0;
    edid_active *ed;
    if (!BS->locate_proto(&G_EDID, 0, (void **)&ed) && ed->size >= 128 && ed->edid) {
        const u8 *d = ed->edid + 54;
        want_w = d[2] | (u32)(d[4] & 0xF0) << 4;
        want_h = d[5] | (u32)(d[7] & 0xF0) << 4;
    }
    u32 best = G->mode->mode, bw = G->mode->info->w, bh = G->mode->info->h;
    for (u32 m = 0; m < G->mode->max; m++) {
        gop_info *in;
        u64 sz;
        if (G->query(G, m, &sz, &in) || in->format > 2)
            continue;
        int exact = want_w && in->w == want_w && in->h == want_h;
        int bigger = !want_w && bw < 1024 && in->w <= 1920 && in->h <= 1200 &&
                     (u64)in->w * in->h > (u64)bw * bh;
        if (exact || bigger) {
            best = m;
            bw = in->w;
            bh = in->h;
            if (exact)
                break;
        }
    }
    if (best != G->mode->mode)
        G->set(G, best);
    gop_info *i = G->mode->info;
    fb = (u32 *)G->mode->fb;
    fbw = i->w;
    fbh = i->h;
    fbs = i->scan;
    rgb_order = i->format == 1 || (i->format == 2 && i->bmask == 0xFF);
}
static void rect(int x, int y, int w, int h, u32 c) {
    if (!fb)
        return;
    c = rgb(c);
    for (int j = y; j < y + h; j++)
        if (j >= 0 && (u32)j < fbh)
            for (int i = x; i < x + w; i++)
                if (i >= 0 && (u32)i < fbw)
                    fb[(u64)j * fbs + i] = c;
}
static int SC = 1; /* scale of the font: 2 on big screens */
static void glyph(int x, int y, u8 ch, u32 fg, u32 bg) {
    fg = rgb(fg);
    bg = rgb(bg);
    for (int r = 0; r < 16 * SC; r++) {
        u8 bits = font[ch][r / SC];
        u32 *p = fb + (u64)(y + r) * fbs + x;
        for (int c = 0; c < 8 * SC; c++)
            p[c] = (bits & (0x80 >> (c / SC))) ? fg : bg;
    }
}
static void str(int col, int row, const char *s, u32 fg, u32 bg) {
    for (; *s; s++, col++)
        glyph(col * 8 * SC, row * 16 * SC, (u8)*s, fg, bg);
}
/* the colours of Violyx */
#define C_DESK 0x08060F
#define C_BOX  0x1C1230
#define C_LINE 0xE040FF
#define C_TEXT 0xDCCCFF
#define C_SEL  0x4A2C8A
#define C_GLOW 0xF4ECFF
#define C_DIM  0x9A7AE0
#define C_HOT  0xFF5CC8

static int menu(void) {
    SC = fbw >= 1600 && fbh >= 900 ? 2 : 1;
    int cols = (int)(fbw / (8 * SC)), rows = (int)(fbh / (16 * SC));
    int bw = 52, bh = nent + 8, bx = (cols - bw) / 2, by = (rows - bh) / 2;
    int sel = 0, left = timeout * 100;
    ST->con_in->reset(ST->con_in, 0);
    rect(0, 0, (int)fbw, (int)fbh, C_DESK);
    int cw = 8 * SC, chh = 16 * SC;
    rect(bx * cw, by * chh, bw * cw, bh * chh, C_BOX);
    /* the frame: one thin line, like the windows of Violyx */
    int x0 = bx * cw + cw / 2, y0 = by * chh + chh / 2, x1 = (bx + bw) * cw - cw / 2,
        y1 = (by + bh) * chh - chh / 2;
    rect(x0, y0, x1 - x0, SC, C_LINE);
    rect(x0, y1, x1 - x0 + SC, SC, C_LINE);
    rect(x0, y0, SC, y1 - y0, C_LINE);
    rect(x1, y0, SC, y1 - y0, C_LINE);
    const char *ti = " Boot-Cat ";
    str(bx + (bw - (int)slen(ti)) / 2, by, ti, C_GLOW, C_BOX);
    str(bx + 3, by + 2, "Violyx", C_HOT, C_BOX);
    /* drawn only when something changes: the screen of the firmware has no second buffer, and
     * clearing and drawing again 25 times a second could be seen as flickering */
    int dsel = -1, dsec = -2;
    for (;;) {
        int sec = left >= 0 ? (left + 99) / 100 : -1;
        if (sel == dsel && sec == dsec)
            goto keys;
        dsel = sel, dsec = sec;
        for (int i = 0; i < nent; i++) {
            u32 bg = i == sel ? C_SEL : C_BOX;
            rect((bx + 2) * cw, (by + 4 + i) * chh, (bw - 4) * cw, chh, bg);
            str(bx + 3, by + 4 + i, ents[i].name, i == sel ? C_GLOW : C_TEXT, bg);
        }
        char h[60] = "\x18\x19  Enter";
        if (left >= 0) {
            int s = (left + 99) / 100;
            size_t k = slen(h);
            memcpy(h + k, "   ", 3);
            k += 3;
            if (s >= 10)
                h[k++] = (char)('0' + s / 10);
            h[k++] = (char)('0' + s % 10);
            h[k++] = ' ';
            h[k++] = 's';
            h[k] = 0;
        }
        rect((bx + 2) * cw, (by + bh - 2) * chh, (bw - 4) * cw, chh, C_BOX);
        str(bx + 3, by + bh - 2, h, C_DIM, C_BOX);
    keys:;
        key_in k;
        for (int w = 0; w < 4; w++) {
            if (!ST->con_in->read(ST->con_in, &k)) {
                left = -1; /* a key: no more counting down */
                if (k.scan == 1)
                    sel = (sel + nent - 1) % nent;
                else if (k.scan == 2)
                    sel = (sel + 1) % nent;
                else if (k.ch == '\r' || k.ch == '\n')
                    return sel;
                break;
            }
            BS->stall(10000);
            if (left > 0 && --left == 0)
                return sel;
        }
    }
}

/* ---------- the boot manager: other systems on this computer ----------
 * They come from the start entries of the firmware (Windows and Linux add theirs when they are
 * installed) and from a look onto every EFI partition for the Windows Boot Manager. When there
 * is at least one, Boot-Cat lists them on black, each in its own colour, Violyx in violet. The
 * one started last is chosen; after 5 seconds it starts, unless a key was pressed. */
typedef struct {
    char name[64];
    u32 color;
    handle h;
    u16 path[160];
    int rem; /* on a stick, a card or a CD: never chosen by itself */
} os_t;
#define MAXOS 12
static os_t oss[MAXOS];
static int nos;

static int ci_has(const char *s, const char *w) { /* contains, ignoring case */
    size_t n = slen(w);
    for (; *s; s++) {
        size_t i = 0;
        while (i < n && s[i] && lower(s[i]) == lower(w[i]))
            i++;
        if (i == n)
            return 1;
    }
    return 0;
}
/* Windows in green, every Linux in red, anything else in light grey */
#define C_WIN   0x3CD26E
#define C_LINUX 0xF0503C
static int is_linux(const char *n, const u16 *path) {
    static const char *const w[] = {"linux", "ubuntu", "fedora", "debian", "mint", "arch", "suse",
                                    "manjaro", "pop", "elementary", "zorin", "kali", "centos",
                                    "rhel", "rocky", "alma", "gentoo", "void", "nixos", "endeavour",
                                    "mx", "grub", "shim", "systemd"};
    char p[160];
    int k = 0;
    for (; path[k] && k < 159; k++)
        p[k] = path[k] < 128 ? (char)path[k] : '?';
    p[k] = 0;
    for (unsigned i = 0; i < sizeof w / sizeof w[0]; i++)
        if (ci_has(n, w[i]) || ci_has(p, w[i]))
            return 1;
    return 0;
}
static int is_windows(const char *n, const u16 *path) {
    char p[160];
    int k = 0;
    for (; path[k] && k < 159; k++)
        p[k] = path[k] < 128 ? (char)path[k] : '?';
    p[k] = 0;
    return ci_has(n, "windows") || ci_has(p, "\\microsoft\\");
}
static const dev_path *hd_node(const dev_path *d, u64 max) {
    for (u64 o = 0; o + 4 <= max && d->type != 0x7F && d->len >= 4; o += d->len, d = (const dev_path *)((const u8 *)d + d->len))
        if (d->type == 4 && d->sub == 1)
            return d;
    return 0;
}
static int same_hd(const dev_path *a, const dev_path *b) { /* the same partition */
    const u8 *x = (const u8 *)a, *y = (const u8 *)b;
    if (x[41] != y[41] || *(const u32 *)(x + 4) != *(const u32 *)(y + 4))
        return 0;
    return memeq(x + 24, y + 24, x[41] == 1 ? 4 : 16);
}
static int ci_path_eq(const u16 *a, const u16 *b) {
    for (; *a && *b; a++, b++)
        if (lower(*a == '/' ? '\\' : *a) != lower(*b == '/' ? '\\' : *b))
            return 0;
    return *a == *b;
}
/* a stick, a card or a CD: on USB, an SD/eMMC reader, or a medium that can be taken out */
static int is_removable(handle h) {
    dev_path *dp;
    block_io *b;
    if (!BS->handle_proto(h, &G_DEVICE_PATH, (void **)&dp))
        for (int k = 0; k < 32 && dp->type != 0x7F && dp->len >= 4; k++, dp = (dev_path *)((u8 *)dp + dp->len))
            if (dp->type == 3 && (dp->sub == 5 || dp->sub == 15 || dp->sub == 16 || dp->sub == 0x1A))
                return 1;
    return !BS->handle_proto(h, &G_BLOCK_IO, (void **)&b) && b->media && b->media->removable;
}
static void os_add(const char *name, handle h, const u16 *path) {
    for (int i = 0; i < nos; i++)
        if (oss[i].h == h && ci_path_eq(oss[i].path, path))
            return; /* the same loader under another entry */
    if (nos >= MAXOS)
        return;
    os_t *o = &oss[nos++];
    size_t i = 0;
    while (name[i] && i < sizeof o->name - 1) {
        o->name[i] = name[i];
        i++;
    }
    o->name[i] = 0;
    if (is_windows(name, path)) { /* "Windows Boot Manager" is just Windows */
        memcpy(o->name, "Windows", 8);
        o->color = C_WIN;
    } else if (is_linux(name, path)) {
        if (o->name[0] >= 'a' && o->name[0] <= 'z') /* "ubuntu" -> "Ubuntu" */
            o->name[0] = (char)(o->name[0] - 32);
        o->color = C_LINUX;
    } else
        o->color = 0xD0D0D0;
    o->h = h;
    int j = 0; /* always from the root: \\EFI\\... */
    if (path[0] != '\\' && path[0] != '/')
        o->path[j++] = '\\';
    for (i = 0; path[i] && j < 159; i++)
        o->path[j++] = path[i];
    o->path[j] = 0;
    o->rem = is_removable(h);
}
static handle *fs_handles;
static u64 nfs;
static void os_from_firmware(void) {
    runtime_services *rt = ST->rt;
    u16 order[128];
    u64 sz = sizeof order;
    if (rt->get_var(u"BootOrder", &G_GLOBAL, 0, &sz, order))
        return;
    for (u64 k = 0; k < sz / 2; k++) {
        static const char hx[] = "0123456789ABCDEF";
        u16 vn[9] = {'B', 'o', 'o', 't', hx[order[k] >> 12 & 15], hx[order[k] >> 8 & 15], hx[order[k] >> 4 & 15], hx[order[k] & 15], 0};
        u8 b[2048];
        u64 bs = sizeof b;
        if (rt->get_var(vn, &G_GLOBAL, 0, &bs, b) || bs < 8)
            continue;
        u32 attr = *(u32 *)b;
        u16 fl = *(u16 *)(b + 4);
        if (!(attr & 1) || (attr & 8) || (attr & 0x1F00))
            continue; /* inactive, hidden, or a firmware application */
        char name[64];
        u64 o = 6;
        int n = 0;
        while (o + 1 < bs && *(u16 *)(b + o)) {
            u16 c = *(u16 *)(b + o);
            if (n < 63)
                name[n++] = c < 128 ? (char)c : '?';
            o += 2;
        }
        name[n] = 0;
        o += 2;
        if (o + fl > bs || !n)
            continue;
        const dev_path *dp = (const dev_path *)(b + o), *hd = hd_node(dp, fl);
        if (!hd)
            continue; /* no partition: a network, a USB slot, a firmware tool */
        u16 path[160];
        int pl = 0;
        u64 q = 0;
        for (const dev_path *d = dp; q + 4 <= fl && d->type != 0x7F && d->len >= 4; q += d->len, d = (const dev_path *)((const u8 *)d + d->len))
            if (d->type == 4 && d->sub == 4)
                for (const u16 *c = (const u16 *)((const u8 *)d + 4); *c && pl < 158 && (const u8 *)c < (const u8 *)d + d->len; c++) {
                    if (pl && path[pl - 1] == '\\' && *c == '\\')
                        continue;
                    path[pl++] = *c;
                }
        path[pl] = 0;
        if (!pl)
            continue;
        for (u64 i = 0; i < nfs; i++) {
            dev_path *fp;
            if (BS->handle_proto(fs_handles[i], &G_DEVICE_PATH, (void **)&fp))
                continue;
            const dev_path *fh = hd_node(fp, 4096);
            if (fh && same_hd(fh, hd)) {
                if (fs_handles[i] != self_dev)
                    os_add(name, fs_handles[i], path);
                break;
            }
        }
    }
}
/* ---------- systems without a firmware entry ----------
 * Every other volume is looked at: the Windows Boot Manager, the loaders of Linux, BSD and rEFInd
 * in \EFI\<name>\, and last the standard file \EFI\BOOT\BOOTX64.EFI that every bootable stick,
 * card or disk has. That one only counts on a volume nothing else was found on, since installed
 * systems keep a copy of their loader there. */
static const guid G_FSINFO = {0x09576E93, 0x6D3F, 0x11D2, {0x8E, 0x39, 0x00, 0xA0, 0xC9, 0x69, 0x72, 0x3B}};
static int has_file(file *r, const u16 *p) {
    file *f;
    if (r->open(r, &f, p, 1, 0))
        return 0;
    f->close(f);
    return 1;
}
/* an entry from this volume already, in this folder (0: anywhere) */
static int vol_has(handle h, const u16 *dir, int dl) {
    for (int i = 0; i < nos; i++) {
        if (oss[i].h != h)
            continue;
        if (!dir)
            return 1;
        int k = 0;
        while (k < dl && oss[i].path[k] && lower(oss[i].path[k] == '/' ? '\\' : oss[i].path[k]) == lower(dir[k]))
            k++;
        if (k == dl)
            return 1;
    }
    return 0;
}
static void u16cat(u16 *d, const u16 *a, int max) {
    int n = 0;
    while (d[n])
        n++;
    while (*a && n < max - 1)
        d[n++] = *a++;
    d[n] = 0;
}
static int ci_eq16(const u16 *a, const char *b) {
    for (; *a && *b; a++, b++)
        if (lower(*a) != lower(*b))
            return 0;
    return !*a && !*b;
}
/* the label of a volume, unless it is one of the usual ones that say nothing */
static void vol_label(file *r, char *o, int max) {
    static u8 b[512];
    u64 sz = sizeof b - 2;
    o[0] = 0;
    if (r->info(r, &G_FSINFO, &sz, b) || sz < 38)
        return;
    b[sz] = b[sz + 1] = 0;
    const u16 *l = (const u16 *)(b + 36);
    int n = 0;
    for (; l[n] && n < max - 1; n++)
        o[n] = l[n] >= 32 && l[n] < 127 ? (char)l[n] : '?';
    while (n && o[n - 1] == ' ')
        n--;
    o[n] = 0;
    static const char *const dull[] = {"NO NAME", "EFI", "ESP", "SYSTEM", "BOOT", "EFI SYSTEM", "EFISYS"};
    for (unsigned i = 0; i < sizeof dull / sizeof dull[0]; i++)
        if (n == (int)slen(dull[i]) && ci_has(o, dull[i]))
            o[0] = 0;
}
/* Boot-Cat itself in a BOOTX64.EFI: another Violyx */
static int is_bootcat(file *r, const u16 *p) {
    static u8 b[128 * 1024];
    file *f;
    if (r->open(r, &f, p, 1, 0))
        return 0;
    u64 n = sizeof b;
    int ok = !f->read(f, &n, b);
    f->close(f);
    for (u64 i = 0; ok && i + 17 <= n; i++)
        if (b[i] == 'B' && memeq(b + i, "BOOT-CAT-LOADER 1", 17))
            return 1;
    return 0;
}
static void os_scan(void) {
    static const u16 win[] = u"\\EFI\\Microsoft\\Boot\\bootmgfw.efi";
    static const u16 dflt[] = u"\\EFI\\BOOT\\BOOTX64.EFI";
    static const u16 *const ld[] = {u"shimx64.efi", u"grubx64.efi", u"loader.efi", u"refind_x64.efi",
                                    u"systemd-bootx64.efi"};
    for (u64 i = 0; i < nfs; i++) {
        handle h = fs_handles[i];
        if (h == self_dev)
            continue;
        fs *v;
        file *r, *d;
        if (BS->handle_proto(h, &G_FS, (void **)&v) || v->open_volume(v, &r))
            continue;
        if (has_file(r, win) && !vol_has(h, u"\\EFI\\Microsoft\\", 15))
            os_add("Windows", h, win);
        /* \EFI\<name>\: Linux, BSD, rEFInd */
        if (!r->open(r, &d, u"\\EFI", 1, 0)) {
            static u8 e[1024];
            for (int guard = 0; guard < 64; guard++) {
                u64 n = sizeof e - 2;
                if (d->read(d, &n, e) || !n)
                    break;
                e[n] = e[n + 1] = 0;
                if (!(*(u64 *)(e + 72) & 0x10) || n < 84)
                    continue; /* not a folder */
                const u16 *nm = (const u16 *)(e + 80);
                if (nm[0] == '.' || ci_eq16(nm, "BOOT") || ci_eq16(nm, "Microsoft"))
                    continue;
                u16 dir[80] = u"\\EFI\\";
                u16cat(dir, nm, 70);
                u16cat(dir, u"\\", 80);
                int dl = 0;
                while (dir[dl])
                    dl++;
                if (vol_has(h, dir, dl))
                    continue;
                for (unsigned k = 0; k < sizeof ld / sizeof ld[0]; k++) {
                    u16 p[160] = {0};
                    u16cat(p, dir, 160);
                    u16cat(p, ld[k], 160);
                    if (!has_file(r, p))
                        continue;
                    char name[64];
                    int q = 0;
                    for (; nm[q] && q < 40; q++)
                        name[q] = nm[q] < 128 ? (char)nm[q] : '?';
                    name[q] = 0;
                    if (ci_eq16(nm, "refind"))
                        memcpy(name, "rEFInd", 7);
                    else if (ci_eq16(nm, "freebsd"))
                        memcpy(name, "FreeBSD", 8);
                    os_add(name, h, p);
                    break;
                }
            }
            d->close(d);
        }
        /* the standard file, on a volume nothing else came from */
        if (!vol_has(h, 0, 0) && has_file(r, dflt)) {
            char name[64], lb[40];
            vol_label(r, lb, sizeof lb);
            int rem = is_removable(h);
            const char *base = is_bootcat(r, dflt) ? "Violyx" : lb[0] ? lb : rem ? "USB / SD" : "Other system";
            int q = 0;
            for (; base[q] && q < 40; q++)
                name[q] = base[q];
            name[q] = 0;
            if (memeq(base, "Violyx", 7)) /* not to be mixed up with this one */
                memcpy(name + q, rem ? " (USB)" : " (2)", rem ? 7 : 5);
            os_add(name, h, dflt);
        }
        r->close(r);
    }
}
static void os_start(os_t *o) {
    dev_path *dp;
    if (BS->handle_proto(o->h, &G_DEVICE_PATH, (void **)&dp))
        return;
    u8 full[2048];
    u64 n = 0;
    for (dev_path *d = dp; d->type != 0x7F && d->len >= 4 && n + d->len < 1500; d = (dev_path *)((u8 *)d + d->len)) {
        memcpy(full + n, d, d->len);
        n += d->len;
    }
    u64 pl = 0;
    while (o->path[pl])
        pl++;
    dev_path *f = (dev_path *)(full + n);
    f->type = 4;
    f->sub = 4;
    f->len = (u16)(4 + (pl + 1) * 2);
    memcpy(full + n + 4, o->path, (pl + 1) * 2);
    n += f->len;
    dev_path *e = (dev_path *)(full + n);
    e->type = 0x7F;
    e->sub = 0xFF;
    e->len = 4;
    handle img;
    if (BS->load_image(0, IMG, full, 0, 0, &img))
        return;
    rect(0, 0, (int)fbw, (int)fbh, 0);
    BS->start_image(img, 0, 0);
}
static int manager(void) {
    /* the system started last, else Violyx */
    char last[64] = "";
    u64 ls = sizeof last - 1;
    if (ST->rt->get_var(u"BootCatLast", &G_BOOTCAT, 0, &ls, last))
        ls = 0;
    last[ls] = 0;
    int n = nos + 1, sel = 0; /* 0: Violyx, then the others */
    for (int i = 0; i < nos; i++)
        if (ls && !oss[i].rem && memeq(oss[i].name, last, ls + 1))
            sel = i + 1;
    int NS = fbh >= 1000 ? 3 : 2, cw = 8 * NS, chh = 16 * NS, gap = chh * 2;
    int top = (int)fbh / 2 - (n * gap) / 2, left = 500; /* 5 seconds */
    ST->con_in->reset(ST->con_in, 0);
    rect(0, 0, (int)fbw, (int)fbh, 0);
    int dsel = -1, dsec = -2; /* drawn only on a change, see menu() */
    for (;;) {
        int sec = left > 0 ? (left + 99) / 100 : -1;
        if (sel == dsel && sec == dsec)
            goto keys;
        if (sel != dsel) { /* the names: only when the choice moved */
            for (int i = 0; i < n; i++) {
                const char *nm = i ? oss[i - 1].name : "Violyx";
                u32 c = i ? oss[i - 1].color : 0xB070FF;
                if (i != sel) /* the others a little darker */
                    c = ((c >> 16 & 255) * 5 / 9) << 16 | ((c >> 8 & 255) * 5 / 9) << 8 | (c & 255) * 5 / 9;
                int w = (int)slen(nm) * cw, x = ((int)fbw - w) / 2, y = top + i * gap;
                rect(0, y - chh / 4, (int)fbw, chh + chh / 2, 0);
                for (int k = 0; nm[k]; k++) {
                    int sv = SC;
                    SC = NS;
                    glyph(x + k * cw, y, (u8)nm[k], c, 0);
                    SC = sv;
                }
                if (i == sel) /* a line under the chosen one */
                    rect(x, y + chh + NS, w, NS, c);
            }
        }
        /* the seconds, small and grey, at the bottom */
        int sv = SC;
        SC = NS > 2 ? 2 : 1;
        int sy = (int)fbh - 16 * SC * 3;
        rect(0, sy, (int)fbw, 16 * SC, 0);
        if (left > 0) {
            char t[4] = {0};
            int s = (left + 99) / 100, k = 0;
            if (s >= 10)
                t[k++] = (char)('0' + s / 10);
            t[k++] = (char)('0' + s % 10);
            str(((int)fbw / (8 * SC) - k) / 2, sy / (16 * SC), t, 0x6A6A78, 0);
        }
        SC = sv;
        dsel = sel, dsec = sec;
    keys:;
        key_in k;
        int moved = 0;
        for (int w = 0; w < 4 && !moved; w++) {
            if (!ST->con_in->read(ST->con_in, &k)) {
                if (k.scan == 1 || k.scan == 2) {
                    sel = (sel + (k.scan == 1 ? n - 1 : 1)) % n;
                    left = -1; /* chosen by hand: wait for Enter */
                    moved = 1;
                } else if (k.ch == '\r' || k.ch == '\n')
                    left = 0;
            }
            if (left == 0)
                break;
            BS->stall(10000);
            if (left > 0)
                left--;
        }
        if (left == 0) {
            const char *nm = sel ? oss[sel - 1].name : "Violyx";
            /* a stick is not remembered: next time it may be gone */
            if (!(sel && oss[sel - 1].rem) && !(ls == slen(nm) && memeq(last, nm, ls)))
                ST->rt->set_var(u"BootCatLast", &G_BOOTCAT, 7, slen(nm), nm);
            return sel;
        }
    }
}

/* ---------- the kernel ---------- */
typedef struct {
    u8 ident[16];
    u16 type, machine;
    u32 version;
    u64 entry, phoff, shoff;
    u32 flags;
    u16 ehsize, phentsize, phnum, shentsize, shnum, shstrndx;
} elf_hdr;
typedef struct {
    u32 type, flags;
    u64 offset, vaddr, paddr, filesz, memsz, align;
} elf_ph;

static u64 k_virt, k_phys, k_size, k_entry;
static void load_kernel(const u8 *f, u64 n) {
    const elf_hdr *e = (const elf_hdr *)f;
    if (n < sizeof *e || !memeq(e->ident, "\x7f" "ELF", 4) || e->ident[4] != 2 || e->machine != 62)
        fail("The kernel is not a 64-bit ELF file");
    u64 lo = ~0ull, hi = 0;
    for (int i = 0; i < e->phnum; i++) {
        const elf_ph *p = (const elf_ph *)(f + e->phoff + (u64)i * e->phentsize);
        if (p->type != 1)
            continue;
        if (p->vaddr < lo)
            lo = p->vaddr;
        if (p->vaddr + p->memsz > hi)
            hi = p->vaddr + p->memsz;
    }
    if (hi <= lo)
        fail("The kernel has nothing to load");
    lo &= ~(PAGE - 1);
    hi = (hi + PAGE - 1) & ~(PAGE - 1);
    /* one piece of memory for all of it, 2 MB aligned so big pages could map it */
    k_size = hi - lo;
    k_phys = pages(k_size / PAGE, M_LOADER_CODE, 0);
    k_virt = lo;
    for (int i = 0; i < e->phnum; i++) {
        const elf_ph *p = (const elf_ph *)(f + e->phoff + (u64)i * e->phentsize);
        if (p->type == 1 && p->offset + p->filesz <= n)
            memcpy((u8 *)(k_phys + p->vaddr - lo), f + p->offset, p->filesz);
    }
    k_entry = e->entry;
}

/* ---------- page tables ---------- */
static u64 *pml4;
static u64 table(void) {
    return pages(1, M_LOADER_DATA, 1);
}
static u64 *next(u64 *t, int i) {
    if (!(t[i] & 1))
        t[i] = table() | 3;
    return (u64 *)(t[i] & 0x000FFFFFFFFFF000ull);
}
/* virtual v -> physical p, n bytes, in 2 MB pages (fl: extra flags of the big page) */
static void map_big(u64 v, u64 p, u64 n, u64 fl) {
    for (u64 o = 0; o < n; o += BIG) {
        u64 va = v + o;
        u64 *pd = next(next(pml4, (va >> 39) & 511), (va >> 30) & 511);
        u64 *e = &pd[(va >> 21) & 511];
        if (!(*e & 1))
            *e = (p + o) | 3 | (1 << 7) | fl;
    }
}
static void map_small(u64 v, u64 p, u64 n) {
    for (u64 o = 0; o < n; o += PAGE) {
        u64 va = v + o;
        u64 *pt = next(next(next(pml4, (va >> 39) & 511), (va >> 30) & 511), (va >> 21) & 511);
        pt[(va >> 12) & 511] = (p + o) | 3;
    }
}
static void map_range(u64 phys, u64 len, u64 fl) {
    u64 a = phys & ~(BIG - 1), b = (phys + len + BIG - 1) & ~(BIG - 1);
    map_big(HHDM + a, a, b - a, fl);
    if (b <= 0x10000000000ull)
        map_big(a, a, b - a, fl); /* the same one to one, for the switch (the kernel drops it) */
}

/* ---------- start ---------- */
static u64 memmap_type(u32 t) {
    switch (t) {
        case M_BS_CODE:
        case M_BS_DATA:
        case M_CONVENTIONAL:
            return VXB_USABLE;
        case M_LOADER_CODE:
            return VXB_KERNEL;
        case M_LOADER_DATA:
            return VXB_LOADER;
        case M_ACPI_RECLAIM:
            return VXB_ACPI_RECLAIM;
        case M_ACPI_NVS:
            return VXB_ACPI_NVS;
        case M_UNUSABLE:
            return VXB_BAD;
        default:
            return VXB_RESERVED;
    }
}
#define V(x) ((u64)(x) + HHDM) /* what the kernel sees of a physical address */

__attribute__((noreturn)) static void jump(u64 cr3, u64 rsp, u64 entry, void *gdtr) {
    __asm__ volatile(
        "cli\n"
        /* PAT: 0 WB, 1 WT, 2 UC-, 3 UC, 4 WP, 5 WC, 6 UC-, 7 UC */
        "mov $0x277, %%ecx\n"
        "mov $0x00070406, %%eax\n"
        "mov $0x00070105, %%edx\n"
        "wrmsr\n"
        /* NX on (the kernel marks program pages not executable) */
        "mov $0xC0000080, %%ecx\n"
        "rdmsr\n"
        "or $0x800, %%eax\n"
        "wrmsr\n"
        "lgdt (%3)\n"
        "mov %0, %%cr3\n"
        "mov %1, %%rsp\n"
        "mov $0x30, %%ax\n"
        "mov %%ax, %%ds\n"
        "mov %%ax, %%es\n"
        "mov %%ax, %%ss\n"
        "mov %%ax, %%fs\n"
        "mov %%ax, %%gs\n"
        "pushq $0x28\n"
        "pushq %2\n"
        "xor %%rbp, %%rbp\n"
        "lretq\n" ::"r"(cr3),
        "r"(rsp), "r"(entry), "r"(gdtr)
        : "rax", "rcx", "rdx", "memory");
    __builtin_unreachable();
}


/* ---------- the signature of the kernel ----------
 * A release of Violyx signs its kernel with the same key as its updates: 72 bytes at the end of
 * violyx.elf, the ECDSA signature (P-256) of SHA-256 over everything before it and "VXKSIG01".
 * Boot-Cat of a release (BC_SIGNED) checks it before the kernel runs. A kernel that was changed
 * or damaged on the disk is not started without asking: Boot-Cat takes the previous version if
 * that one is right, otherwise it says so and starts only when START is typed. A Boot-Cat built
 * without the key (your own build) starts every kernel, as before. */
#define SIG_TAIL 72
#ifdef BC_SIGNED
#include "update_key.h"
#include "mbedtls/ecdsa.h"
#include "mbedtls/sha256.h"
void *bc_calloc(size_t n, size_t s) {
    if (s && n > (size_t)-1 / s)
        return 0;
    void *p = kmalloc(n * s ? n * s : 1);
    if (p)
        memset(p, 0, n * s);
    return p;
}
int bc_nosnprintf(char *o, size_t n, const char *f, ...) {
    (void)f;
    if (n)
        o[0] = 0;
    return 0;
}
int bc_noprintf(const char *f, ...) {
    (void)f;
    return 0;
}
int bc_nofprintf(void *s, const char *f, ...) {
    (void)s;
    (void)f;
    return 0;
}
void bc_exit(int c) {
    (void)c;
    for (;;)
        ;
}
/* 1: signed by Violyx, 0: no signature, -1: a signature that does not fit (changed) */
static int kernel_sig(const u8 *f, u64 n) {
    if (n < SIG_TAIL + 64 || !memeq(f + n - 8, "VXKSIG01", 8))
        return 0;
    u8 h[32];
    if (mbedtls_sha256(f, n - SIG_TAIL, h, 0))
        return -1;
    const u8 *sig = f + n - SIG_TAIL;
    mbedtls_ecp_group g;
    mbedtls_ecp_point q;
    mbedtls_mpi r, s;
    mbedtls_ecp_group_init(&g);
    mbedtls_ecp_point_init(&q);
    mbedtls_mpi_init(&r);
    mbedtls_mpi_init(&s);
    int ok = !mbedtls_ecp_group_load(&g, MBEDTLS_ECP_DP_SECP256R1) &&
             !mbedtls_ecp_point_read_binary(&g, &q, update_pub, sizeof update_pub) &&
             !mbedtls_mpi_read_binary(&r, sig, 32) && !mbedtls_mpi_read_binary(&s, sig + 32, 32) &&
             !mbedtls_ecdsa_verify(&g, h, 32, &q, &r, &s);
    mbedtls_mpi_free(&r);
    mbedtls_mpi_free(&s);
    mbedtls_ecp_point_free(&q);
    mbedtls_ecp_group_free(&g);
    return ok ? 1 : -1;
}
/* a few lines on black, in the colours of the boot manager */
static void sig_screen(const char *const *l, int n, int y0) {
    SC = fbw >= 1900 && fbh >= 1000 ? 3 : fbw >= 1100 ? 2 : 1; /* big, like the boot manager */
    int cols = (int)(fbw / (8 * SC)), rows = (int)(fbh / (16 * SC));
    rect(0, 0, (int)fbw, (int)fbh, 0);
    int top = (rows - n) / 2 + y0;
    for (int i = 0; i < n; i++) {
        int w = (int)slen(l[i]);
        str((cols - w) / 2, top + i, l[i], i == 0 ? C_LINUX : i < 3 ? 0xF4ECFF : 0xB070FF, 0);
    }
}
static void sig_wait(int ms) {
    BS->stall((u64)ms * 1000);
}
/* the kernel is not right: Enter START to start it anyway, Esc restarts the computer */
static void sig_ask(int bad) {
    const char *l[] = {
        bad ? "Der Violyx-Kernel wurde ver\x84ndert oder ist besch\x84" "digt."
            : "Der Violyx-Kernel ist nicht von Violyx signiert.",
        bad ? "The Violyx kernel was changed or is damaged."
            : "The Violyx kernel is not signed by Violyx.",
        "",
        "Nur wenn du ihn selbst ver\x84ndert hast: START tippen und Enter.",
        "Only if you changed it yourself: type START and Enter.",
        "Esc: neu starten / restart",
        "",
        "> _"};
    char in[8] = "";
    int k = 0;
    ST->con_in->reset(ST->con_in, 0);
    for (;;) {
        char t[16] = "> ";
        memcpy(t + 2, in, (size_t)k);
        t[2 + k] = '_';
        t[3 + k] = 0;
        l[7] = t;
        sig_screen(l, 8, 0);
        key_in c;
        while (ST->con_in->read(ST->con_in, &c))
            sig_wait(10);
        if (c.scan == 0x17)
            ST->rt->reset_system(0, 0, 0, 0);
        else if (c.ch == 8 && k)
            k--;
        else if (c.ch == '\r' || c.ch == '\n') {
            if (k == 5 && memeq(in, "START", 5))
                return;
            k = 0;
        } else if (c.ch >= 'a' && c.ch <= 'z' && k < 6)
            in[k++] = (char)(c.ch - 32);
        else if (c.ch >= 'A' && c.ch <= 'Z' && k < 6)
            in[k++] = (char)c.ch;
    }
}
#endif
/* the answers for the kernel come one after the other from one block of bootloader memory */
static u8 *rp;
static void *take(u64 n) {
    void *r = rp;
    rp += (n + 15) & ~15ull;
    return r;
}
#define TAKE(T) ((T *)take(sizeof(T)))
/* ---------- the older form: a kernel of Violyx 0.5.1 or older ----------
 * Up to 0.5.1 kernel and Boot-Cat used the requests of the Limine boot protocol: four ID words
 * each, the answer at word 5, in the layout below. A kernel without the Violyx request (the
 * previous version kept after an update) gets the same information that way. Can go once no
 * such kernel can be in violyx-alt.elf any more. */
static u64 *find_old(u64 a, u64 b) {
    for (u64 o = 0; o + 48 <= k_size; o += 8) {
        u64 *q = (u64 *)(k_phys + o);
        if (q[0] == 0xc7b1dd30df4c8b88ull && q[1] == 0x0a82e883a194f07bull && q[2] == a && q[3] == b)
            return q;
    }
    return 0;
}
typedef struct {
    u64 revision, address, size, path, cmdline;
    u32 media, unused, tftp_ip, tftp_port, partition_index, mbr_disk_id;
    u8 disk_guid[16], part_guid[16], uuid[16];
} old_file;
typedef struct {
    u64 address, width, height, pitch;
    u16 bpp;
    u8 model, red_size, red_shift, green_size, green_shift, blue_size, blue_shift, unused[7];
    u64 edid_size, edid, mode_count, modes;
} old_fb;
static u64 old_file_of(const vxb_info *vi, const vxb_file *f) {
    old_file *o = TAKE(old_file);
    o->address = f->address;
    o->size = f->size;
    o->path = V(f->path);
    o->cmdline = V(f->path + slen(f->path));
    o->media = vi->optical;
    o->partition_index = vi->partition_index;
    o->mbr_disk_id = vi->mbr_disk_id;
    memcpy(o->disk_guid, vi->gpt_disk_guid, 16);
    memcpy(o->part_guid, vi->gpt_part_guid, 16);
    return V(o);
}
static void old_answer(vxb_info *vi, vxb_mem *ment, u64 *mptr) {
    for (u64 o = 0; o + 24 <= k_size; o += 8) { /* the base revision: 3 is what the old kernels ask */
        u64 *b = (u64 *)(k_phys + o);
        if (b[0] == 0xf9562b2d5c95a6c8ull && b[1] == 0x6a7b384944536bdcull) {
            if (b[2] > 3)
                fail("The kernel needs a newer boot protocol");
            b[1] = b[2];
            b[2] = 0;
            break;
        }
    }
    u64 *q, *r;
    if ((q = find_old(0x48dcf1cb8ad2b852ull, 0x63984e959a98244bull))) { /* direct map */
        r = (u64 *)take(16);
        r[1] = vi->hhdm;
        q[5] = V(r);
    }
    if ((q = find_old(0x9d5827dcd881dd75ull, 0xa3148604f6fab11bull))) { /* screen */
        old_fb *f = TAKE(old_fb);
        f->address = vi->fb;
        f->width = vi->fb_width;
        f->height = vi->fb_height;
        f->pitch = vi->fb_pitch;
        f->bpp = (u16)vi->fb_bpp;
        f->model = 1;
        f->red_size = f->green_size = f->blue_size = 8;
        f->red_shift = vi->fb_red_shift;
        f->green_shift = vi->fb_green_shift;
        f->blue_shift = vi->fb_blue_shift;
        u64 *l = (u64 *)take(8);
        *l = V(f);
        r = (u64 *)take(24);
        r[1] = 1;
        r[2] = V(l);
        q[5] = V(r);
    }
    if (vi->rsdp && (q = find_old(0xc5e77b6b397e7b43ull, 0x27637845accdcf3cull))) {
        r = (u64 *)take(16);
        r[1] = vi->rsdp;
        q[5] = V(r);
    }
    if ((q = find_old(0xad97e90e83f1ed67ull, 0x31eb5d1c5ff23b69ull))) { /* the kernel file */
        r = (u64 *)take(16);
        r[1] = old_file_of(vi, &vi->kernel);
        q[5] = V(r);
    }
    if ((q = find_old(0x3e7e279702be32afull, 0xca1c4f3bd1280ceeull))) { /* modules */
        u64 *l = (u64 *)take(8 * VXB_MAXMOD);
        for (u64 i = 0; i < vi->module_count; i++)
            l[i] = old_file_of(vi, &vi->modules[i]);
        r = (u64 *)take(24);
        r[1] = vi->module_count;
        r[2] = V(l);
        q[5] = V(r);
    }
    if ((q = find_old(0x5ceba5163eaaf6d6ull, 0x0a6981610cf65fccull))) { /* EFI system table */
        r = (u64 *)take(16);
        r[1] = vi->efi_st;
        q[5] = V(r);
    }
    if ((q = find_old(0x7df62a431d6872d5ull, 0xa4fcdfb3e57306c8ull))) { /* EFI memory map */
        r = (u64 *)take(40);
        r[1] = vi->efi_map;
        r[2] = vi->efi_map_size;
        r[3] = vi->efi_desc_size;
        r[4] = vi->efi_desc_version;
        q[5] = V(r);
    }
    if ((q = find_old(0x67cf3d9d378a806full, 0xe304acdfc50c3c62ull))) { /* memory map */
        for (u64 i = 0; i < vi->mem_count; i++)
            mptr[i] = V(&ment[i]);
        r = (u64 *)take(24);
        r[1] = vi->mem_count;
        r[2] = V(mptr);
        q[5] = V(r);
    }
}

/* A system file from VioFS, or else its copy on the boot partition (/system/boot/x -> /boot/x):
 * a damaged or deleted file in VioFS does not stop Violyx from starting */
static u8 *load_any(const char *path, u32 type, u64 *n) {
    u8 *b = load(path, type, n);
    if (b || !memeq(path, "/system/boot/", 13))
        return b;
    char alt[140];
    memcpy(alt, "/boot/", 6);
    int i = 0;
    for (; path[13 + i] && i < 120; i++)
        alt[6 + i] = path[13 + i];
    alt[6 + i] = 0;
    return load(alt, type, n);
}
status API efi_main(handle image, system_table *st) {
    ST = st;
    BS = st->bs;
    IMG = image;
    BS->set_watchdog(0, 0, 0, 0);
    boot_device();

    /* the configuration: entries and how long the menu waits */
    u64 cn;
    vio_mount();
    u8 *conf = load("/system/boot/boot.conf", M_LOADER_DATA, &cn); /* an installed Violyx */
    if (!conf)
        conf = load("/boot/boot.conf", M_LOADER_DATA, &cn);
    if (!conf) /* written by the updater of Violyx 0.4 */
        conf = load("/limine.conf", M_LOADER_DATA, &cn);
    if (conf)
        parse_conf((const char *)conf, cn);
    if (!nent) { /* no configuration: the usual place */
        nent = 1;
        memcpy(ents[0].name, "Violyx", 7);
        memcpy(ents[0].path, "/boot/violyx.elf", 17);
        memcpy(ents[0].mods[0], "/boot/install.bin", 18);
        ents[0].nmods = 1;
    }
    screen_init();
    /* other systems: the boot manager; it comes back only for Violyx (or when one fails) */
    {
        BS->locate_handle_buffer(2, &G_FS, 0, &nfs, &fs_handles);
        os_from_firmware();
        os_scan();
        while (nos) {
            int m = manager();
            if (!m)
                break;
            os_start(&oss[m - 1]); /* returns only when it could not start */
        }
        if (nos)
            rect(0, 0, (int)fbw, (int)fbh, 0);
    }
    int pick = 0;
    if (timeout > 0 && nent > 1)
        pick = menu();
    entry *e = &ents[pick];

    u64 kn;
    u8 *kf = load_any(e->path, M_LOADER_DATA, &kn);
    if (!kf)
        fail("The kernel was not found");
#ifdef BC_SIGNED
    {
        int sv = kernel_sig(kf, kn);
        if (sv != 1 && pick == 0) { /* another entry with a right kernel: the previous version
                                      (not when that kernel was chosen in the menu on purpose) */
            for (int j = 0; j < nent; j++) {
                u64 n2;
                u8 *k2 = j == pick ? 0 : load_any(ents[j].path, M_LOADER_DATA, &n2);
                if (k2 && kernel_sig(k2, n2) == 1) {
                    const char *l[] = {"Der Violyx-Kernel ist nicht in Ordnung.",
                                       "The Violyx kernel is not right.", "",
                                       "Boot-Cat startet die vorherige Version:",
                                       "Boot-Cat starts the previous version:", ents[j].name};
                    sig_screen(l, 6, 0);
                    sig_wait(4000);
                    pick = j;
                    e = &ents[j];
                    kf = k2;
                    kn = n2;
                    sv = 1;
                    break;
                }
            }
        }
        if (sv != 1)
            sig_ask(sv < 0);
        rect(0, 0, (int)fbw, (int)fbh, 0);
    }
#endif
    load_kernel(kf, kn);

    /* the answer for the kernel, in one block of bootloader memory */
    rp = (u8 *)pages(16, M_LOADER_DATA, 0);
    vxb_info *vi = TAKE(vxb_info);
    vi->version = VXB_VERSION;
    vi->size = sizeof *vi;
    vi->hhdm = HHDM;
    memcpy(vi->kernel.path, e->path, slen(e->path) < 127 ? slen(e->path) + 1 : 127);
    vi->kernel.address = V(kf);
    vi->kernel.size = kn;
    vi->optical = optical ? 1 : 0;
    vi->partition_index = part_index;
    vi->mbr_disk_id = mbr_id;
    memcpy(vi->gpt_disk_guid, disk_guid, 16);
    memcpy(vi->gpt_part_guid, part_guid, 16);
    for (int i = 0; i < e->nmods && vi->module_count < VXB_MAXMOD; i++) {
        u64 mn;
        u8 *m = load_any(e->mods[i], M_LOADER_CODE, &mn);
        if (!m)
            continue;
        vxb_file *f = &vi->modules[vi->module_count++];
        f->address = V(m);
        f->size = mn;
        memcpy(f->path, e->mods[i], slen(e->mods[i]) < 127 ? slen(e->mods[i]) + 1 : 127);
    }
    gop_info *gi = G->mode->info;
    vi->fb = V(G->mode->fb);
    vi->fb_width = gi->w;
    vi->fb_height = gi->h;
    vi->fb_pitch = (u64)gi->scan * 4;
    vi->fb_bpp = 32;
    vi->fb_red_shift = rgb_order ? 16 : 0;
    vi->fb_green_shift = 8;
    vi->fb_blue_shift = rgb_order ? 0 : 16;
    for (u64 i = 0; i < ST->ntables; i++)
        if (memeq(&ST->tables[i].g, &G_ACPI20, 16) || (!vi->rsdp && memeq(&ST->tables[i].g, &G_ACPI10, 16)))
            vi->rsdp = (u64)ST->tables[i].table;
    vi->efi_st = (u64)ST;

    /* stack, GDT and room for the memory maps, all before the last memory map */
    u64 stack = pages(16, M_LOADER_DATA, 1);
    u64 *gdt = (u64 *)pages(1, M_LOADER_DATA, 1);
    gdt[5] = 0x00AF9A000000FFFFull; /* 0x28: 64-bit code */
    gdt[6] = 0x00CF92000000FFFFull; /* 0x30: data */
    struct __attribute__((packed)) {
        u16 lim;
        u64 base;
    } *gdtr = (void *)(gdt + 8);
    gdtr->lim = 7 * 8 - 1;
    gdtr->base = (u64)gdt; /* reloaded by the kernel soon; until then one to one and HHDM */
    vxb_mem *ment = (vxb_mem *)pages(MAXMAP * sizeof(vxb_mem) / PAGE + 1, M_LOADER_DATA, 0);
    u64 *mptr = (u64 *)pages(MAXMAP * 8 / PAGE + 1, M_LOADER_DATA, 0); /* for old_answer */
    u64 msize = 0, mkey, dsize;
    u32 dver;
    BS->get_memory_map(&msize, 0, &mkey, &dsize, &dver);
    u64 mcap = msize + 64 * dsize + PAGE;
    u8 *emap = (u8 *)pages(mcap / PAGE + 1, M_LOADER_DATA, 0);

    /* page tables: HHDM over all memory the firmware lists (not the device windows), the
     * framebuffer write-combining, the kernel at its address; made from a map taken now,
     * the page tables themselves come from memory that is listed already */
    pml4 = (u64 *)table();
    msize = mcap;
    if (BS->get_memory_map(&msize, (mem_desc *)emap, &mkey, &dsize, &dver))
        fail("No memory map");
    map_range(0, 0x100000000ull, 0); /* the first 4 GB always */
    for (u64 o = 0; o + dsize <= msize; o += dsize) {
        mem_desc *d = (mem_desc *)(emap + o);
        if (d->type == M_MMIO || d->type == M_MMIO_PORT || d->type == M_RESERVED)
            continue;
        map_range(d->phys, d->pages * PAGE, 0);
    }
    u64 fbp = G->mode->fb, fbn = G->mode->fb_size;
    /* write-combining for the screen: PAT 5 (PAT bit of big pages = bit 12, and PWT) */
    for (u64 a = fbp & ~(BIG - 1); a < fbp + fbn; a += BIG) {
        u64 va = HHDM + a;
        u64 *pd = next(next(pml4, (va >> 39) & 511), (va >> 30) & 511);
        pd[(va >> 21) & 511] = a | 3 | (1 << 7) | (1 << 12) | (1 << 3);
    }
    map_small(k_virt, k_phys, k_size);
    /* Boot-Cat itself: wherever the firmware put it, it must stay reachable for the switch */
    loaded_image *li;
    if (!BS->handle_proto(IMG, &G_LOADED_IMAGE, (void **)&li))
        map_big((u64)li->base & ~(BIG - 1), (u64)li->base & ~(BIG - 1), li->size + BIG, 0);

    /* the request of the kernel */
    static const u64 R_VX[4] = {VXB_MAGIC0, VXB_MAGIC1, 0, 0};
    u64 *vq = 0;
    for (u64 o = 0; o + 32 <= k_size; o += 8) {
        u64 *q = (u64 *)(k_phys + o);
        if (q[0] == R_VX[0] && q[1] == R_VX[1]) {
            vq = q;
            break;
        }
    }
    if (vq && vq[2] > VXB_VERSION)
        fail("The kernel needs a newer Boot-Cat");

    /* the last memory map, and goodbye to the firmware */
    for (int tries = 0;; tries++) {
        msize = mcap;
        if (BS->get_memory_map(&msize, (mem_desc *)emap, &mkey, &dsize, &dver))
            fail("No memory map");
        if (!BS->exit_boot_services(IMG, mkey)) {
            break;
        }
        if (tries > 4)
            fail("The firmware does not let go");
    }
    /* the map for the kernel: sorted by the firmware already, neighbours of one kind merged */
    u64 n = 0;
    for (u64 o = 0; o + dsize <= msize && n < MAXMAP; o += dsize) {
        mem_desc *d = (mem_desc *)(emap + o);
        u64 t = memmap_type(d->type), b = d->phys, l = d->pages * PAGE;
        if (d->type == M_MMIO || d->type == M_MMIO_PORT)
            continue;
        if (b >= fbp && b < fbp + fbn)
            continue;
        if (n && ment[n - 1].type == t && ment[n - 1].base + ment[n - 1].length == b) {
            ment[n - 1].length += l;
            continue;
        }
        ment[n].base = b;
        ment[n].length = l;
        ment[n].type = t;
        n++;
    }
    if (n < MAXMAP) {
        ment[n].base = fbp;
        ment[n].length = (fbn + PAGE - 1) & ~(PAGE - 1);
        ment[n].type = VXB_SCREEN;
        n++;
    }
    /* keep it sorted: the framebuffer entry goes to its place */
    for (u64 i = n - 1; i > 0 && ment[i].base < ment[i - 1].base; i--) {
        vxb_mem t = ment[i];
        ment[i] = ment[i - 1];
        ment[i - 1] = t;
    }
    vi->mem_count = n;
    vi->mem = V(ment);
    vi->efi_map = V(emap);
    vi->efi_map_size = msize;
    vi->efi_desc_size = dsize;
    vi->efi_desc_version = dver;
    if (vq)
        vq[3] = V(vi);
    else
        old_answer(vi, ment, mptr);
    jump((u64)pml4, V(stack + 16 * PAGE), k_entry, gdtr);
}
