#include "resize.h"
#ifdef HOST
#include <stdlib.h>
#include <string.h>
#define kmalloc malloc
#define kfree   free
#else
void *kmalloc(size_t);
void kfree(void *);
void *memcpy(void *, const void *, size_t);
void *memset(void *, int, size_t);
int memcmp(const void *, const void *, size_t);
#endif
/* File systems in a partition: what they are, how full, and changing their size.
 *
 * Reducing moves the data that lies beyond the new end into free space in front of it, where the
 * file system allows that (FAT32, exFAT, VioFS). The order of the writes keeps the file system
 * whole at every step: first the copies, then the tables that point to them, the old places are
 * given free last. A power failure in between can leave lost clusters, never wrong data.
 *
 * NTFS (Windows) is only reduced when nothing lies beyond the new end, nothing is moved there.
 * It is refused when Windows was not shut down completely (fast startup, hibernation, a volume
 * marked for checking), when bad clusters are recorded, and when its tables are in a form this code
 * does not know. Expanding goes as far as the existing allocation tables reach. */
typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef int64_t i64;
#define VE_BUSY_ (-100) /* marked dirty: needs a check first */

static u16 R16(const u8 *p) {
    return (u16)(p[0] | p[1] << 8);
}
static u32 R32(const u8 *p) {
    return (u32)p[0] | (u32)p[1] << 8 | (u32)p[2] << 16 | (u32)p[3] << 24;
}
static u64 R64(const u8 *p) {
    return R32(p) | (u64)R32(p + 4) << 32;
}
static void W16(u8 *p, u32 v) {
    p[0] = (u8)v;
    p[1] = (u8)(v >> 8);
}
static void W32(u8 *p, u32 v) {
    W16(p, v & 0xFFFF);
    W16(p + 2, v >> 16);
}
static void W64(u8 *p, u64 v) {
    W32(p, (u32)v);
    W32(p + 4, (u32)(v >> 32));
}
static int strcmp_(const char *a, const char *b) {
    while (*a && *a == *b)
        a++, b++;
    return (u8)*a - (u8)*b;
}
static u32 B32(const u8 *p) { /* big endian (XFS) */
    return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3];
}
static u64 B64(const u8 *p) {
    return (u64)B32(p) << 32 | B32(p + 4);
}

/* ---------- Sectors of the partition ---------- */
static const vfs_dev *D;
static int rd(u64 s, void *b) {
    return s < D->sectors && !D->rd(D->start + s, b) ? 0 : VE_IO;
}
static int wr(u64 s, const void *b) {
    return s < D->sectors && !D->wr(D->start + s, b) ? 0 : VE_IO;
}
static int rdn(u64 s, u64 n, void *b) {
    if (s + n > D->sectors)
        return VE_IO;
    while (n) {
        u32 k = n > 128 ? 128 : (u32)n;
        if (D->rdn) {
            if (D->rdn(D->start + s, k, b))
                return VE_IO;
        } else
            for (u32 i = 0; i < k; i++)
                if (D->rd(D->start + s + i, (u8 *)b + i * 512))
                    return VE_IO;
        s += k;
        n -= k;
        b = (u8 *)b + k * 512;
    }
    return 0;
}
static int wrn(u64 s, u64 n, const void *b) {
    if (s + n > D->sectors)
        return VE_IO;
    while (n) {
        u32 k = n > 128 ? 128 : (u32)n;
        if (D->wrn) {
            if (D->wrn(D->start + s, k, b))
                return VE_IO;
        } else
            for (u32 i = 0; i < k; i++)
                if (D->wr(D->start + s + i, (const u8 *)b + i * 512))
                    return VE_IO;
        s += k;
        n -= k;
        b = (const u8 *)b + k * 512;
    }
    return 0;
}
static int fl(void) {
    return D->fl() ? VE_IO : 0;
}
static void *zalloc(u64 n) {
    if (n > (512ull << 20))
        return 0;
    void *p = kmalloc((size_t)n ? (size_t)n : 1);
    if (p)
        memset(p, 0, (size_t)n);
    return p;
}
static void (*PROG)(u64, u64);
static u64 pdone, ptotal;
static void step(u64 n) {
    u64 was = pdone;
    pdone += n;
    if (PROG && was / 64 != pdone / 64)
        PROG(pdone < ptotal ? pdone : ptotal, ptotal);
}
static void label_ascii(char *o, int max, const u8 *s, int n, int utf16) {
    int k = 0;
    for (int i = 0; i < n && k < max - 1; i++) {
        u32 c = utf16 ? R16(s + i * 2) : s[i];
        if (!c)
            break;
        o[k++] = c >= 32 && c < 127 ? (char)c : '?';
    }
    while (k && o[k - 1] == ' ')
        k--;
    o[k] = 0;
}

const char *fs_kind_name(int fs) {
    static const char *n[FS_NFS] = {"-",     "?",     "VioFS",     "FAT32", "FAT16",
                                    "exFAT", "NTFS",  "BitLocker", "ext2",  "ext3",
                                    "ext4",  "ReiserFS", "Btrfs",  "XFS",   "Linux-Swap",
                                    "HFS+",  "APFS",  "LUKS",      "LVM",   "ISO 9660",
                                    "F2FS",  "FAT12"};
    return fs >= 0 && fs < FS_NFS ? n[fs] : "?";
}

/* ---------- Recognising ---------- */
int fs_probe(const vfs_dev *d, fsinfo *o) {
    D = d;
    memset(o, 0, sizeof *o);
    o->fs = FS_UNKNOWN;
    o->why = o->whyg = RZ_KIND;
    static u8 s[512], t[512];
    if (rd(0, s))
        return VE_IO;
    int zero = 1;
    for (int i = 0; i < 512; i++)
        if (s[i])
            zero = 0;
    if (!memcmp(s + 3, "NTFS    ", 8)) {
        o->fs = FS_NTFS;
        return 0;
    }
    if (!memcmp(s + 3, "-FVE-FS-", 8)) {
        o->fs = FS_BITLOCKER;
        return 0;
    }
    if (!memcmp(s + 3, "EXFAT   ", 8)) {
        o->fs = FS_EXFAT;
        return 0; /* the label is in the root directory: fs_measure */
    }
    if (!memcmp(s, "VIOFS2\0\0", 8) || !memcmp(s, "VIOFSNEW", 8)) {
        o->fs = FS_VIOFS;
        return 0;
    }
    if (!memcmp(s, "LUKS\xBA\xBE", 6)) {
        o->fs = FS_LUKS;
        return 0;
    }
    if (!memcmp(s, "XFSB", 4)) {
        o->fs = FS_XFS;
        label_ascii(o->label, sizeof o->label, s + 108, 12, 0);
        return 0;
    }
    if (s[510] == 0x55 && s[511] == 0xAA && R16(s + 11) == 512 && s[13] && R16(s + 14)) {
        if (!memcmp(s + 82, "FAT32   ", 8) || (!R16(s + 22) && R32(s + 36))) {
            o->fs = FS_FAT32;
            label_ascii(o->label, sizeof o->label, s + 71, 11, 0);
            if (!strcmp_(o->label, "NO NAME"))
                o->label[0] = 0;
            return 0;
        }
        if (!memcmp(s + 54, "FAT1", 4)) {
            o->fs = s[58] == '2' ? FS_FAT12 : FS_FAT16;
            label_ascii(o->label, sizeof o->label, s + 43, 11, 0);
            if (!strcmp_(o->label, "NO NAME"))
                o->label[0] = 0;
            return 0;
        }
    }
    if (!rd(1, t) && !memcmp(t, "LABELONE", 8)) {
        o->fs = FS_LVM;
        return 0;
    }
    if (!rd(32, t) && !memcmp(t, "NXSB", 4)) {
        o->fs = FS_APFS;
        return 0;
    }
    if (!rd(2, t)) { /* the superblock of ext2/3/4, HFS+ and F2FS at 1 KiB */
        if (R16(t + 56) == 0xEF53) {
            u32 compat = R32(t + 0x5C), incompat = R32(t + 0x60);
            o->fs = incompat & 0x2C0 ? FS_EXT4 : compat & 4 ? FS_EXT3 : FS_EXT2;
            label_ascii(o->label, sizeof o->label, t + 0x78, 16, 0);
            return 0;
        }
        if ((t[0] == 'H' && (t[1] == '+' || t[1] == 'X')) && t[2] == 0) {
            o->fs = FS_HFSP;
            return 0;
        }
        if (R32(t) == 0xF2F52010) {
            o->fs = FS_F2FS;
            return 0;
        }
    }
    if (!rd(7, t) && !memcmp(t + 502, "SWAPSPACE2", 10)) {
        o->fs = FS_SWAP;
        if (!rd(2, t))
            label_ascii(o->label, sizeof o->label, t + 28, 16, 0);
        return 0;
    }
    if (!rd(128, t)) { /* 64 KiB: ReiserFS and Btrfs */
        if (!memcmp(t + 52, "ReIsEr", 6)) {
            o->fs = FS_REISER;
            label_ascii(o->label, sizeof o->label, t + 100, 16, 0);
            return 0;
        }
        if (!memcmp(t + 64, "_BHRfS_M", 8)) {
            o->fs = FS_BTRFS;
            label_ascii(o->label, sizeof o->label, t + 0x12B, 32, 0);
            return 0;
        }
    }
    if (!rd(64, t) && !memcmp(t + 1, "CD001", 5)) {
        o->fs = FS_ISO;
        return 0;
    }
    if (zero) {
        /* nothing at the start: also nothing a little further? */
        int z2 = 1;
        if (!rd(2, t))
            for (int i = 0; i < 512; i++)
                if (t[i])
                    z2 = 0;
        if (z2)
            o->fs = FS_EMPTY;
    }
    return 0;
}

/* ---------- FAT32 ---------- */
typedef struct {
    u8 bs[512];
    u32 spc, rsvd, nf, fz, root, fsi, bk, cl; /* clusters are numbered 2 .. cl+1 */
    u64 tot, data;
    u32 *fat;
    u8 *dirty; /* FAT sectors that changed */
} f32_t;
static int f32_open(f32_t *f, int load) {
    memset(f, 0, sizeof *f);
    u8 *s = f->bs;
    if (rd(0, s))
        return VE_IO;
    if (s[510] != 0x55 || s[511] != 0xAA || R16(s + 11) != 512)
        return VE_FORMAT;
    f->spc = s[13];
    f->rsvd = R16(s + 14);
    f->nf = s[16];
    f->fz = R32(s + 36);
    f->tot = R16(s + 19) ? R16(s + 19) : R32(s + 32);
    if (!f->spc || (f->spc & (f->spc - 1)) || !f->rsvd || !f->nf || f->nf > 2 || !f->fz ||
        R16(s + 22) || R16(s + 17))
        return VE_FORMAT;
    if (R16(s + 40) & 0x80) /* the FATs are not kept the same: not handled */
        return VE_INVAL;
    f->root = R32(s + 44);
    f->fsi = R16(s + 48);
    f->bk = R16(s + 50);
    f->data = f->rsvd + (u64)f->nf * f->fz;
    if (f->data >= f->tot || f->tot > D->sectors)
        return VE_FORMAT;
    u64 cl = (f->tot - f->data) / f->spc;
    if (cl > (u64)f->fz * 128 - 2)
        cl = (u64)f->fz * 128 - 2;
    if (cl < 65525 || cl > 0x0FFFFFF5)
        return VE_FORMAT;
    f->cl = (u32)cl;
    if (f->root < 2 || f->root >= f->cl + 2)
        return VE_FORMAT;
    if (!load)
        return 0;
    f->fat = zalloc((u64)f->fz * 512);
    f->dirty = zalloc(f->fz / 8 + 1);
    if (!f->fat || !f->dirty)
        return VE_NOSPC;
    return rdn(f->rsvd, f->fz, f->fat);
}
static void f32_close(f32_t *f) {
    kfree(f->fat);
    kfree(f->dirty);
    f->fat = 0;
    f->dirty = 0;
}
static u32 F(f32_t *f, u32 c) {
    return f->fat[c] & 0x0FFFFFFF;
}
static void FSET(f32_t *f, u32 c, u32 v) {
    f->fat[c] = (f->fat[c] & 0xF0000000) | (v & 0x0FFFFFFF);
    f->dirty[c / 128 / 8] |= (u8)(1 << (c / 128 % 8));
}
static int f32_flush(f32_t *f) {
    for (u32 k = 0; k < f->nf; k++)
        for (u32 s = 0; s < f->fz; s++)
            if (f->dirty[s / 8] >> (s % 8) & 1)
                if (wr(f->rsvd + (u64)k * f->fz + s, (u8 *)f->fat + (u64)s * 512))
                    return VE_IO;
    memset(f->dirty, 0, f->fz / 8 + 1);
    return fl();
}
static int bget_(const u8 *m, u64 i) {
    return m[i / 8] >> (i % 8) & 1;
}
static void bset_(u8 *m, u64 i) {
    m[i / 8] |= (u8)(1 << (i % 8));
}
/* Every directory: marks its clusters in isdir, and in fix the directory clusters in front of lim
 * that name a cluster from lim on (they are rewritten in place). */
static int f32_walk(f32_t *f, u32 lim, u8 *isdir, u8 *fix) {
    u32 n = f->cl + 2, sp = 0, cap = 1024;
    u32 *st = kmalloc(cap * 4);
    u8 *seen = zalloc(n / 8 + 1), *b = kmalloc(f->spc * 512);
    int r = st && seen && b ? 0 : VE_NOSPC;
    if (!r)
        st[sp++] = f->root;
    while (!r && sp) {
        u32 c = st[--sp], steps = 0;
        if (bget_(seen, c))
            continue;
        bset_(seen, c);
        while (!r && c >= 2 && c < n) {
            if (++steps > f->cl || bget_(isdir, c)) {
                r = VE_INVAL; /* a loop or two directories in one cluster */
                break;
            }
            bset_(isdir, c);
            if (rdn(f->data + (u64)(c - 2) * f->spc, f->spc, b)) {
                r = VE_IO;
                break;
            }
            for (u32 o = 0; o < f->spc * 512; o += 32) {
                u8 *e = b + o;
                if (!e[0])
                    break;
                if (e[0] == 0xE5 || (e[11] & 0x3F) == 0x0F || ((e[11] & 0x08) && !(e[11] & 0x10)))
                    continue;
                u32 t = R16(e + 26) | (u32)R16(e + 20) << 16;
                if (t && (t < 2 || t >= n)) {
                    r = VE_INVAL;
                    break;
                }
                if (t >= lim && c < lim)
                    bset_(fix, c);
                if ((e[11] & 0x10) && e[0] != '.' && t) {
                    if (sp == cap) {
                        u32 *ns = kmalloc(cap * 8);
                        if (!ns) {
                            r = VE_NOSPC;
                            break;
                        }
                        memcpy(ns, st, cap * 4);
                        kfree(st);
                        st = ns;
                        cap *= 2;
                    }
                    st[sp++] = t;
                }
            }
            u32 nx = F(f, c);
            if (nx >= 0x0FFFFFF8)
                break;
            c = nx;
        }
    }
    kfree(st);
    kfree(seen);
    kfree(b);
    return r;
}
static void f32_fixdir(f32_t *f, u8 *b, u32 lim, const u32 *mp) {
    for (u32 o = 0; o < f->spc * 512; o += 32) {
        u8 *e = b + o;
        if (!e[0])
            break;
        if (e[0] == 0xE5 || (e[11] & 0x3F) == 0x0F || ((e[11] & 0x08) && !(e[11] & 0x10)))
            continue;
        u32 t = R16(e + 26) | (u32)R16(e + 20) << 16;
        if (t >= lim && t < f->cl + 2 && mp[t - lim]) {
            W16(e + 26, mp[t - lim] & 0xFFFF);
            W16(e + 20, mp[t - lim] >> 16);
        }
    }
}
static u32 f32_free(f32_t *f, u32 lim) {
    u32 n = 0;
    for (u32 c = 2; c < lim; c++)
        n += !F(f, c);
    return n;
}
/* The boot sectors and the FSInfo sectors with the new size */
static int f32_head(f32_t *f, u64 tot, u32 freec) {
    static u8 s[512];
    W32(f->bs + 32, (u32)tot);
    W16(f->bs + 19, 0);
    for (int k = 0; k < 2; k++) {
        u32 at = k ? f->fsi : f->bk + f->fsi;
        if (!f->fsi || (k == 0 && !f->bk) || at >= f->rsvd)
            continue;
        if (rd(at, s))
            return VE_IO;
        if (R32(s) == 0x41615252 && R32(s + 484) == 0x61417272) {
            W32(s + 488, freec);
            W32(s + 492, 0xFFFFFFFF);
            if (wr(at, s))
                return VE_IO;
        }
    }
    if (f->bk && f->bk < f->rsvd && wr(f->bk, f->bs))
        return VE_IO;
    if (fl() || wr(0, f->bs))
        return VE_IO;
    return fl();
}
static int f32_shrink(f32_t *f, u64 n) {
    if (n <= f->data)
        return VE_NOSPC;
    u64 ncl = (n - f->data) / f->spc;
    if (ncl > f->cl)
        ncl = f->cl;
    if (ncl < 65525)
        return VE_NOSPC;
    u32 lim = (u32)ncl + 2, end = f->cl + 2, H = end - lim, moves = 0;
    u32 *mp = zalloc((u64)H * 4 + 4);
    u8 *isdir = zalloc(end / 8 + 1), *fix = zalloc(end / 8 + 1), *b = kmalloc(f->spc * 512);
    int r = mp && isdir && fix && b ? 0 : VE_NOSPC;
    /* the new places: free clusters in front of lim */
    u32 fr = 2;
    for (u32 c = lim; !r && c < end; c++) {
        u32 v = F(f, c);
        if (!v)
            continue;
        if (v == 0x0FFFFFF7) {
            r = VE_INVAL; /* a bad cluster cannot move */
            break;
        }
        while (fr < lim && F(f, fr))
            fr++;
        if (fr >= lim) {
            r = VE_NOSPC;
            break;
        }
        mp[c - lim] = fr;
        FSET(f, fr, 0x0FFFFFFF); /* taken; only in memory until the copies are written */
        moves++;
    }
    if (!r && f->root >= lim && !mp[f->root - lim])
        r = VE_INVAL;
    if (!r)
        r = f32_walk(f, lim, isdir, fix);
    ptotal = (u64)moves + 8;
    /* 1. the copies; directories already point to the new places */
    for (u32 c = lim; !r && c < end; c++) {
        if (!mp[c - lim])
            continue;
        if (rdn(f->data + (u64)(c - 2) * f->spc, f->spc, b)) {
            r = VE_IO;
            break;
        }
        if (bget_(isdir, c))
            f32_fixdir(f, b, lim, mp);
        if (wrn(f->data + (u64)(mp[c - lim] - 2) * f->spc, f->spc, b))
            r = VE_IO;
        step(1);
    }
    /* 2. the FAT entries of the copies */
    for (u32 c = lim; !r && c < end; c++)
        if (mp[c - lim]) {
            u32 v = F(f, c);
            FSET(f, mp[c - lim], v >= lim && v < end && mp[v - lim] ? mp[v - lim] : v);
        }
    if (!r)
        r = fl() || f32_flush(f) ? VE_IO : 0;
    /* 3. everything in front of lim points to the copies */
    for (u32 c = 2; !r && c < lim; c++) {
        u32 v = F(f, c);
        if (v >= lim && v < end && mp[v - lim])
            FSET(f, c, mp[v - lim]);
    }
    for (u32 c = 2; !r && c < lim; c++)
        if (bget_(fix, c)) {
            u64 s = f->data + (u64)(c - 2) * f->spc;
            if (rdn(s, f->spc, b)) {
                r = VE_IO;
                break;
            }
            f32_fixdir(f, b, lim, mp);
            if (wrn(s, f->spc, b))
                r = VE_IO;
        }
    if (!r && f->root >= lim)
        W32(f->bs + 44, f->root = mp[f->root - lim]);
    if (!r)
        r = f32_flush(f);
    /* 4. the old places are free, then the smaller size */
    for (u32 c = lim; !r && c < end; c++)
        if (F(f, c))
            FSET(f, c, 0);
    if (!r)
        r = f32_flush(f);
    if (!r)
        r = f32_head(f, n > 0xFFFFFFFFull ? 0xFFFFFFFFull : n, f32_free(f, lim));
    kfree(mp);
    kfree(isdir);
    kfree(fix);
    kfree(b);
    return r;
}
static u64 f32_growmax(f32_t *f) {
    u64 cap = (u64)f->fz * 128 - 2;
    if (cap > 0x0FFFFFF5)
        cap = 0x0FFFFFF5;
    u64 m = f->data + cap * f->spc;
    return m > 0xFFFFFFFFull ? 0xFFFFFFFFull : m;
}
static int f32_expand(f32_t *f, u64 n) {
    u64 mx = f32_growmax(f);
    if (n > mx)
        n = mx;
    u64 ncl = (n - f->data) / f->spc;
    if (ncl <= f->cl)
        return VE_NOSPC;
    for (u64 c = f->cl + 2; c < ncl + 2; c++)
        if (F(f, (u32)c))
            return VE_INVAL; /* the FAT must be empty there */
    return f32_head(f, n, f32_free(f, (u32)ncl + 2));
}
static int f32_measure(fsinfo *o) {
    f32_t f;
    int r = f32_open(&f, 1);
    if (r) {
        f32_close(&f);
        o->why = o->whyg = r == VE_NOSPC ? RZ_MEM : r == VE_IO ? RZ_IO : RZ_COMPLEX;
        return 0;
    }
    u32 used = 0;
    for (u32 c = 2; c < f.cl + 2; c++)
        used += F(&f, c) != 0;
    o->has_used = 1;
    o->used = (u64)used * f.spc * 512;
    u64 mc = (u64)used + used / 64 + 64;
    if (mc < 65525)
        mc = 65525;
    o->min = (f.data + mc * f.spc + 2047) / 2048 * 2048;
    o->why = o->min < D->sectors ? RZ_OK : RZ_FULL;
    o->growmax = f32_growmax(&f);
    o->whyg = o->growmax > f.tot + 2048 ? RZ_OK : RZ_LIMIT;
    f32_close(&f);
    return 0;
}

/* ---------- exFAT ---------- */
typedef struct {
    u8 bs[512];
    u32 fo, fl, heap, cl, root, sh, spc, cs, lim;
    u64 vol;
    u32 *fat;
    u8 *df;       /* FAT sectors that changed */
    u8 *bm;       /* the allocation bitmap */
    u64 bmlen;    /* its DataLength */
    u32 *bmc, nbmc; /* its clusters */
    u8 *db;       /* bitmap sectors that changed */
    u32 hint;
    u64 bme_sec;  /* where the bitmap entry of the root directory is */
    u32 bme_off;
    u32 upfirst;
    u64 uplen;
} ex_t;
#define EOC 0xFFFFFFFFu
static u32 XF(ex_t *x, u32 c) {
    return x->fat[c];
}
static void XFSET(ex_t *x, u32 c, u32 v) {
    x->fat[c] = v;
    x->df[c / 128 / 8] |= (u8)(1 << (c / 128 % 8));
}
static int xbit(ex_t *x, u32 c) {
    return x->bm[(c - 2) / 8] >> ((c - 2) % 8) & 1;
}
static void xbset(ex_t *x, u32 c, int v) {
    u32 i = c - 2;
    if (v)
        x->bm[i / 8] |= (u8)(1 << (i % 8));
    else
        x->bm[i / 8] &= (u8)~(1 << (i % 8));
    x->db[i / 8 / 512 / 8] |= (u8)(1 << (i / 8 / 512 % 8));
}
static u64 xsec(ex_t *x, u32 c) {
    return x->heap + ((u64)(c - 2) << x->sh);
}
/* The clusters of an allocation: n of them; *o is allocated */
static int xchain(ex_t *x, u32 first, int nofat, u64 len, u32 **o, u32 *n) {
    *o = 0;
    *n = 0;
    if (!first)
        return 0;
    u64 want = (len + x->cs - 1) / x->cs;
    u32 cap = nofat ? (u32)want : 16, k = 0;
    if (nofat && (want > x->cl || first < 2 || first + want > (u64)x->cl + 2))
        return VE_INVAL;
    u32 *l = kmalloc((u64)(cap ? cap : 1) * 4);
    if (!l)
        return VE_NOSPC;
    if (nofat)
        for (u32 i = 0; i < want; i++)
            l[k++] = first + i;
    else
        for (u32 c = first;;) {
            if (c < 2 || c >= x->cl + 2 || k > x->cl) {
                kfree(l);
                return VE_INVAL;
            }
            if (k == cap) {
                u32 *nl = kmalloc((u64)cap * 8);
                if (!nl) {
                    kfree(l);
                    return VE_NOSPC;
                }
                memcpy(nl, l, (u64)cap * 4);
                kfree(l);
                l = nl;
                cap *= 2;
            }
            l[k++] = c;
            u32 v = XF(x, c);
            if (v == EOC)
                break;
            c = v;
        }
    *o = l;
    *n = k;
    return 0;
}
static int xflush(ex_t *x) {
    for (u32 s = 0; s < x->fl; s++)
        if (x->df[s / 8] >> (s % 8) & 1)
            if (wr(x->fo + s, (u8 *)x->fat + (u64)s * 512))
                return VE_IO;
    memset(x->df, 0, x->fl / 8 + 1);
    u64 bs = (x->bmlen + 511) / 512;
    for (u64 s = 0; s < bs; s++)
        if (x->db[s / 8] >> (s % 8) & 1) {
            u64 o = s * 512;
            u32 ci = (u32)(o / x->cs);
            if (ci >= x->nbmc)
                return VE_INVAL;
            static u8 t[512];
            memset(t, 0, 512);
            memcpy(t, x->bm + o, x->bmlen - o > 512 ? 512 : (size_t)(x->bmlen - o));
            if (wr(xsec(x, x->bmc[ci]) + (o % x->cs) / 512, t))
                return VE_IO;
        }
    memset(x->db, 0, (size_t)((x->bmlen + 511) / 512 / 8 + 1));
    return fl();
}
static void ex_close(ex_t *x) {
    kfree(x->fat);
    kfree(x->df);
    kfree(x->bm);
    kfree(x->bmc);
    kfree(x->db);
    x->fat = 0;
    x->df = x->bm = x->db = 0;
    x->bmc = 0;
}
static u16 setsum(const u8 *e, int cnt) {
    u16 c = 0;
    for (int i = 0; i < cnt * 32; i++)
        if (i != 2 && i != 3)
            c = (u16)(((c & 1) ? 0x8000 : 0) + (c >> 1) + e[i]);
    return c;
}
/* A whole directory into memory */
static int xreaddir(ex_t *x, u32 first, int nofat, u64 len, u32 **cl, u32 *n, u8 **b) {
    *b = 0;
    int r = xchain(x, first, nofat, len, cl, n);
    if (r)
        return r;
    if (!*n || (u64)*n * x->cs > (256ull << 20))
        return VE_INVAL;
    *b = kmalloc((u64)*n * x->cs);
    if (!*b)
        return VE_NOSPC;
    for (u32 i = 0; i < *n; i++)
        if (rdn(xsec(x, (*cl)[i]), x->spc, *b + (u64)i * x->cs))
            return VE_IO;
    return 0;
}
static int xwritedir(ex_t *x, const u32 *cl, const u8 *b, u64 from, u64 to) {
    for (u64 o = from / 512 * 512; o < to; o += 512)
        if (wr(xsec(x, cl[o / x->cs]) + (o % x->cs) / 512, b + o))
            return VE_IO;
    return 0;
}
static int ex_open(ex_t *x) {
    memset(x, 0, sizeof *x);
    u8 *s = x->bs;
    if (rd(0, s) || memcmp(s + 3, "EXFAT   ", 8))
        return VE_FORMAT;
    if (s[108] != 9 || s[110] != 1 || s[109] > 16)
        return VE_INVAL; /* 512-byte sectors and one FAT only */
    x->vol = R64(s + 72);
    x->fo = R32(s + 80);
    x->fl = R32(s + 84);
    x->heap = R32(s + 88);
    x->cl = R32(s + 92);
    x->root = R32(s + 96);
    x->sh = s[109];
    x->spc = 1u << x->sh;
    x->cs = 512u << x->sh;
    if (x->vol > D->sectors || x->fo < 24 || (u64)x->fo + x->fl > x->heap || x->cl < 1 ||
        x->heap + ((u64)x->cl << x->sh) > x->vol || (u64)x->fl * 128 < (u64)x->cl + 2 ||
        x->root < 2 || x->root >= x->cl + 2)
        return VE_FORMAT;
    if (R16(s + 106) & 2)
        return VE_BUSY_; /* marked dirty */
    x->fat = zalloc((u64)x->fl * 512);
    x->df = zalloc(x->fl / 8 + 1);
    if (!x->fat || !x->df)
        return VE_NOSPC;
    if (rdn(x->fo, x->fl, x->fat))
        return VE_IO;
    /* the root directory: bitmap and up-case table */
    u32 *cl, n;
    u8 *b;
    int r = xreaddir(x, x->root, 0, 0, &cl, &n, &b);
    u32 bfirst = 0;
    for (u64 o = 0; !r && o < (u64)n * x->cs; o += 32) {
        u8 *e = b + o;
        if (!e[0])
            break;
        if (e[0] == 0x81 && !(e[1] & 1) && !bfirst) {
            bfirst = R32(e + 20);
            x->bmlen = R64(e + 24);
            x->bme_sec = xsec(x, cl[o / x->cs]) + (o % x->cs) / 512;
            x->bme_off = (u32)(o % 512);
        } else if (e[0] == 0x82) {
            x->upfirst = R32(e + 20);
            x->uplen = R64(e + 24);
        }
    }
    kfree(cl);
    kfree(b);
    if (r)
        return r;
    if (!bfirst || x->bmlen < ((u64)x->cl + 7) / 8 || x->bmlen > (256ull << 20))
        return VE_FORMAT;
    r = xchain(x, bfirst, 0, x->bmlen, &x->bmc, &x->nbmc);
    if (r)
        return r;
    if ((u64)x->nbmc * x->cs < x->bmlen)
        return VE_INVAL;
    x->bm = zalloc((u64)x->nbmc * x->cs);
    x->db = zalloc((x->bmlen + 511) / 512 / 8 + 2);
    if (!x->bm || !x->db)
        return VE_NOSPC;
    for (u32 i = 0; i < x->nbmc; i++)
        if (rdn(xsec(x, x->bmc[i]), x->spc, x->bm + (u64)i * x->cs))
            return VE_IO;
    return 0;
}
static u32 xused(ex_t *x) {
    u32 u = 0;
    for (u32 c = 2; c < x->cl + 2; c++)
        u += (u32)xbit(x, c);
    return u;
}
static u32 xalloc(ex_t *x) {
    if (x->hint < 2)
        x->hint = 2;
    for (u32 c = x->hint; c < x->lim; c++)
        if (!xbit(x, c)) {
            x->hint = c + 1;
            return c;
        }
    return 0;
}
/* Moves the clusters of one allocation that lie from lim on. e: its directory entry (FirstCluster at
 * 20, DataLength at 24, flags at 1), or 0 for the root directory. 1 = the entry changed. */
static int xmove(ex_t *x, u8 *e) {
    u32 first = e ? R32(e + 20) : x->root, n;
    int nofat = e ? (e[1] & 2) != 0 : 0;
    u32 *l;
    int r = xchain(x, first, nofat, e ? R64(e + 24) : 0, &l, &n);
    if (r)
        return r;
    int any = 0;
    for (u32 i = 0; i < n; i++)
        any |= l[i] >= x->lim;
    if (!any) {
        kfree(l);
        return 0;
    }
    if (!e && first >= x->lim) {
        kfree(l);
        return VE_INVAL;
    }
    u32 *nw = kmalloc((u64)n * 4);
    u8 *b = kmalloc(x->cs);
    if (!nw || !b)
        r = VE_NOSPC;
    for (u32 i = 0; !r && i < n; i++) {
        nw[i] = l[i];
        if (l[i] < x->lim)
            continue;
        u32 c = xalloc(x);
        if (!c) {
            r = VE_NOSPC;
            break;
        }
        if (rdn(xsec(x, l[i]), x->spc, b) || wrn(xsec(x, c), x->spc, b)) {
            r = VE_IO;
            break;
        }
        xbset(x, c, 1);
        nw[i] = c;
        step(1);
    }
    /* the copies with their chain, then the clusters in front point to them */
    for (u32 i = 0; !r && i < n; i++)
        if (nw[i] != l[i])
            XFSET(x, nw[i], i + 1 < n ? nw[i + 1] : EOC);
    if (!r)
        r = fl() || xflush(x) ? VE_IO : 0;
    for (u32 i = 0; !r && i < n; i++)
        if (nw[i] == l[i] && (nofat || XF(x, l[i]) != (i + 1 < n ? nw[i + 1] : EOC)))
            XFSET(x, nw[i], i + 1 < n ? nw[i + 1] : EOC);
    if (!r)
        r = xflush(x);
    if (!r && e) {
        W32(e + 20, nw[0]);
        e[1] &= (u8)~2; /* the clusters are now named by the FAT */
    }
    kfree(l);
    kfree(nw);
    kfree(b);
    return r ? r : e ? 1 : 0;
}
/* A directory and everything below it, deepest first. Its own clusters are moved by the caller. */
static int xdir(ex_t *x, u32 first, int nofat, u64 len, int depth) {
    if (depth > 64)
        return VE_INVAL;
    u32 *cl, n;
    u8 *b;
    int r = xreaddir(x, first, nofat, len, &cl, &n, &b);
    u64 bl = (u64)n * x->cs;
    for (u64 o = 0; !r && o < bl; o += 32) {
        u8 t = b[o];
        if (!t)
            break;
        if (t >= 0x80 && t < 0xC0 && t != 0x85 && t != 0x81 && t != 0x82 && t != 0x83 &&
            t != 0xA0 && t != 0xA1) {
            r = VE_INVAL; /* an entry with clusters this code does not know */
            break;
        }
        if (t != 0x85)
            continue;
        u32 sc = b[o + 1];
        if (sc < 1 || o + (sc + 1) * 32 > bl || R16(b + o + 2) != setsum(b + o, (int)sc + 1)) {
            r = VE_INVAL;
            break;
        }
        int ch = 0, dir = R16(b + o + 4) & 0x10;
        for (u32 k = 1; !r && k <= sc; k++) {
            u8 *e = b + o + k * 32;
            if (!(e[0] & 0x80) || e[0] < 0xC0 || !(e[1] & 1) || !R32(e + 20))
                continue;
            if (k == 1 && e[0] == 0xC0 && dir)
                r = xdir(x, R32(e + 20), (e[1] & 2) != 0, R64(e + 24), depth + 1);
            if (!r) {
                int m = xmove(x, e);
                if (m < 0)
                    r = m;
                else
                    ch |= m;
            }
        }
        if (!r && ch) {
            W16(b + o + 2, setsum(b + o, (int)sc + 1));
            r = xwritedir(x, cl, b, o, o + (sc + 1) * 32);
            if (!r)
                r = fl();
        }
        o += sc * 32;
    }
    kfree(cl);
    kfree(b);
    return r;
}
/* Main and backup boot region with the new size and its checksum */
static int xboot(ex_t *x, u64 vol, u32 ncl) {
    u8 *b = kmalloc(12 * 512);
    if (!b)
        return VE_NOSPC;
    int r = rdn(0, 12, b);
    if (!r) {
        W64(b + 72, vol);
        W32(b + 92, ncl);
        u32 used = 0;
        for (u32 c = 2; c < ncl + 2; c++)
            used += (u32)xbit(x, c);
        b[112] = (u8)((u64)used * 100 / ncl);
        u32 c = 0;
        for (int i = 0; i < 11 * 512; i++)
            if (i != 106 && i != 107 && i != 112)
                c = ((c & 1) ? 0x80000000u : 0) + (c >> 1) + b[i];
        for (int k = 0; k < 128; k++)
            W32(b + 11 * 512 + k * 4, c);
        r = wrn(12, 12, b) || fl() || wrn(0, 12, b) || fl() ? VE_IO : 0;
    }
    kfree(b);
    return r;
}
/* The DataLength of the bitmap in the root directory */
static int xbmlen(ex_t *x, u64 len) {
    static u8 s[512];
    if (rd(x->bme_sec, s))
        return VE_IO;
    if (s[x->bme_off] != 0x81)
        return VE_INVAL;
    W64(s + x->bme_off + 24, len);
    return wr(x->bme_sec, s) || fl() ? VE_IO : 0;
}
static int ex_shrink(ex_t *x, u64 n) {
    if (n <= x->heap)
        return VE_NOSPC;
    u64 ncl = (n - x->heap) >> x->sh;
    if (ncl > x->cl)
        ncl = x->cl;
    if (ncl < 16)
        return VE_NOSPC;
    x->lim = (u32)ncl + 2;
    u32 high = 0, freel = 0;
    for (u32 c = 2; c < x->cl + 2; c++)
        if (c >= x->lim)
            high += (u32)xbit(x, c);
        else
            freel += !xbit(x, c);
    if (high > freel)
        return VE_NOSPC;
    /* bitmap and up-case table stay where they are: only checked */
    for (u32 i = 0; i < x->nbmc; i++)
        if (x->bmc[i] >= x->lim)
            return VE_INVAL;
    u32 *l, k;
    int r = xchain(x, x->upfirst, 0, x->uplen, &l, &k);
    for (u32 i = 0; !r && i < k; i++)
        if (l[i] >= x->lim)
            r = VE_INVAL;
    kfree(l);
    if (r)
        return r;
    ptotal = high + 8;
    r = xdir(x, x->root, 0, 0, 0);
    if (!r) {
        int m = xmove(x, 0); /* the root directory itself */
        if (m < 0)
            r = m;
    }
    if (r)
        return r;
    /* nothing lies there any more: the old places are free, the bitmap gets shorter */
    for (u32 c = x->lim; c < x->cl + 2; c++)
        if (xbit(x, c))
            xbset(x, c, 0);
    u64 nlen = (ncl + 7) / 8;
    u32 need = (u32)((nlen + x->cs - 1) / x->cs);
    if (need < x->nbmc) {
        XFSET(x, x->bmc[need - 1], EOC);
        for (u32 i = need; i < x->nbmc; i++) {
            xbset(x, x->bmc[i], 0);
            XFSET(x, x->bmc[i], 0);
        }
    }
    r = xflush(x);
    if (!r)
        r = xbmlen(x, nlen);
    if (!r)
        r = xboot(x, n, (u32)ncl);
    return r;
}
static u64 ex_growmax(ex_t *x) {
    u64 cap = (u64)x->fl * 128 - 2;
    if (cap > 0xFFFFFFF5)
        cap = 0xFFFFFFF5;
    return x->heap + (cap << x->sh);
}
static int ex_expand(ex_t *x, u64 n) {
    u64 mx = ex_growmax(x);
    if (n > mx)
        n = mx;
    u64 ncl = (n - x->heap) >> x->sh;
    if (ncl <= x->cl)
        return VE_NOSPC;
    x->lim = x->cl + 2;
    u64 nlen = (ncl + 7) / 8;
    u32 need = (u32)((nlen + x->cs - 1) / x->cs);
    if (need > x->nbmc) { /* the bitmap needs more clusters: zeroed, at the end of its chain */
        u32 add = need - x->nbmc;
        u32 *nc = kmalloc((u64)need * 4);
        u8 *nb = zalloc((u64)need * x->cs), *z = zalloc(x->cs);
        u8 *ndb = zalloc((nlen + 511) / 512 / 8 + 2);
        if (!nc || !nb || !z || !ndb) {
            kfree(nc), kfree(nb), kfree(z), kfree(ndb);
            return VE_NOSPC;
        }
        memcpy(nc, x->bmc, (u64)x->nbmc * 4);
        memcpy(nb, x->bm, (u64)x->nbmc * x->cs);
        int r = 0;
        for (u32 i = 0; !r && i < add; i++) {
            u32 c = xalloc(x);
            if (!c || wrn(xsec(x, c), x->spc, z))
                r = c ? VE_IO : VE_NOSPC;
            nc[x->nbmc + i] = c;
            if (c)
                xbset(x, c, 1);
        }
        kfree(z);
        if (r) {
            kfree(nc), kfree(nb), kfree(ndb);
            return r;
        }
        for (u32 i = x->nbmc; i < need; i++) {
            XFSET(x, nc[i], i + 1 < need ? nc[i + 1] : EOC);
            nb[(nc[i] - 2) / 8] |= (u8)(1 << ((nc[i] - 2) % 8));
        }
        r = xflush(x); /* the new clusters with their chain and their bits */
        if (r) {
            kfree(nc), kfree(nb), kfree(ndb);
            return r;
        }
        XFSET(x, x->bmc[x->nbmc - 1], nc[x->nbmc]);
        kfree(x->bmc);
        kfree(x->bm);
        kfree(x->db);
        x->bmc = nc;
        x->bm = nb;
        x->db = ndb;
        x->nbmc = need;
    }
    u64 olen = x->bmlen;
    x->bmlen = nlen;
    for (u64 c = x->cl + 2; c < ncl + 2; c++) {
        XFSET(x, (u32)c, 0);
        x->bm[(c - 2) / 8] &= (u8)~(1 << ((c - 2) % 8));
    }
    for (u64 o = olen / 512 * 512; o < nlen; o += 512)
        x->db[o / 512 / 8] |= (u8)(1 << (o / 512 % 8));
    int r = xflush(x);
    if (!r)
        r = xbmlen(x, nlen);
    if (!r)
        r = xboot(x, n, (u32)ncl);
    return r;
}
static int ex_measure(fsinfo *o) {
    ex_t x;
    int r = ex_open(&x);
    if (r) {
        ex_close(&x);
        o->why = o->whyg = r == VE_NOSPC ? RZ_MEM : r == VE_IO ? RZ_IO : r == VE_BUSY_ ? RZ_DIRTY
                                                                                      : RZ_COMPLEX;
        return 0;
    }
    /* the label */
    u32 *cl, n;
    u8 *b;
    if (!xreaddir(&x, x.root, 0, 0, &cl, &n, &b)) {
        for (u64 k = 0; k < (u64)n * x.cs && b[k]; k += 32)
            if (b[k] == 0x83) {
                label_ascii(o->label, sizeof o->label, b + k + 2, b[k + 1] > 11 ? 11 : b[k + 1],
                            1);
                break;
            }
    }
    kfree(cl);
    kfree(b);
    u32 used = xused(&x);
    o->has_used = 1;
    o->used = (u64)used * x.cs;
    u64 mc = (u64)used + used / 64 + 64;
    o->min = (x.heap + (mc << x.sh) + 2047) / 2048 * 2048;
    o->why = o->min < D->sectors ? RZ_OK : RZ_FULL;
    o->growmax = ex_growmax(&x);
    o->whyg = o->growmax > x.vol + 2048 ? RZ_OK : RZ_LIMIT;
    ex_close(&x);
    return 0;
}

/* ---------- NTFS ---------- */
typedef struct {
    u64 vcn, lcn, len;
    int sparse;
} run_t;
typedef struct {
    u32 spc, cs, rs, mirrn;
    u64 tot, ncl, mft, mirr;
    run_t *mr; /* where the MFT is */
    int nmr;
    u8 *rec;   /* one record */
} nt_t;
/* Decodes a runlist; *o is allocated */
static int runs(const u8 *p, const u8 *end, u64 vcn, run_t **o, int *n) {
    int cap = 16, k = 0;
    run_t *l = kmalloc(cap * sizeof(run_t));
    if (!l)
        return VE_NOSPC;
    i64 lcn = 0;
    while (p < end && *p) {
        int ls = *p & 15, os = *p >> 4;
        if (!ls || ls > 8 || os > 8 || p + 1 + ls + os > end) {
            kfree(l);
            return VE_INVAL;
        }
        p++;
        u64 len = 0;
        for (int i = 0; i < ls; i++)
            len |= (u64)p[i] << (8 * i);
        p += ls;
        i64 off = 0;
        if (os) {
            for (int i = 0; i < os; i++)
                off |= (i64)p[i] << (8 * i);
            if (p[os - 1] & 0x80 && os < 8)
                off |= (i64)(~0ull << (8 * os));
            p += os;
            lcn += off;
        }
        if (!len || lcn < 0) {
            kfree(l);
            return VE_INVAL;
        }
        if (k == cap) {
            run_t *nl = kmalloc(cap * 2 * sizeof(run_t));
            if (!nl) {
                kfree(l);
                return VE_NOSPC;
            }
            memcpy(nl, l, cap * sizeof(run_t));
            kfree(l);
            l = nl;
            cap *= 2;
        }
        l[k].vcn = vcn;
        l[k].lcn = (u64)lcn;
        l[k].len = len;
        l[k].sparse = !os;
        k++;
        vcn += len;
    }
    *o = l;
    *n = k;
    return 0;
}
/* Sector of byte o of an attribute with these runs; -1 sparse or outside */
static i64 runsec(const nt_t *t, const run_t *r, int n, u64 o) {
    u64 v = o / t->cs;
    for (int i = 0; i < n; i++)
        if (v >= r[i].vcn && v < r[i].vcn + r[i].len) {
            if (r[i].sparse)
                return -1;
            u64 c = r[i].lcn + v - r[i].vcn;
            if (c >= t->ncl)
                return -1;
            return (i64)(c * t->spc + (o % t->cs) / 512);
        }
    return -1;
}
static int unfix(u8 *b, u32 sz) {
    u32 uo = R16(b + 4), uc = R16(b + 6);
    if (uc != sz / 512 + 1 || uo + uc * 2 > sz || uo < 8)
        return VE_INVAL;
    u16 usn = R16(b + uo);
    for (u32 i = 1; i < uc; i++) {
        u8 *p = b + i * 512 - 2;
        if (R16(p) != usn)
            return VE_INVAL;
        W16(p, R16(b + uo + 2 * i));
    }
    return 0;
}
static void refix(u8 *b, u32 sz) {
    u32 uo = R16(b + 4), uc = R16(b + 6);
    u16 usn = (u16)(R16(b + uo) + 1);
    if (!usn || usn == 0xFFFF)
        usn = 1;
    W16(b + uo, usn);
    for (u32 i = 1; i < uc && i <= sz / 512; i++) {
        u8 *p = b + i * 512 - 2;
        W16(b + uo + 2 * i, R16(p));
        W16(p, usn);
    }
}
/* The attributes of a record lie inside it */
static int rec_ok(nt_t *t, const u8 *r) {
    u32 ao = R16(r + 20), used = R32(r + 24);
    return ao >= 24 && used <= t->rs && ao + 8 <= used;
}
static int nt_rec(nt_t *t, u64 i, u8 *b) {
    for (u32 k = 0; k < t->rs / 512; k++) {
        i64 s = runsec(t, t->mr, t->nmr, i * t->rs + k * 512);
        if (s < 0 || rd((u64)s, b + k * 512))
            return s < 0 ? VE_INVAL : VE_IO;
    }
    if (memcmp(b, "FILE", 4) || unfix(b, t->rs) || !(R16(b + 22) & 1) || !rec_ok(t, b))
        return VE_INVAL;
    return 0;
}
/* Writes record i back (b as read, without the fixups) and its mirror */
static int nt_wrec(nt_t *t, u64 i, const u8 *b) {
    u8 *c = kmalloc(t->rs);
    if (!c)
        return VE_NOSPC;
    memcpy(c, b, t->rs);
    refix(c, t->rs);
    int r = 0;
    for (u32 k = 0; !r && k < t->rs / 512; k++) {
        i64 s = runsec(t, t->mr, t->nmr, i * t->rs + k * 512);
        if (s < 0 || wr((u64)s, c + k * 512))
            r = VE_IO;
        if (!r && i < t->mirrn && wr(t->mirr * t->spc + (i * t->rs) / 512 + k, c + k * 512))
            r = VE_IO;
    }
    kfree(c);
    return r;
}
/* The attribute of this type (and name, 0 = unnamed) in a record, or 0. Only attributes whose
 * header, name and value (resident) or runlist (non-resident) lie inside them are returned. */
static u8 *nt_attr(nt_t *t, u8 *rec, u32 type, const char *name) {
    u32 o = R16(rec + 20), used = R32(rec + 24);
    if (used > t->rs)
        return 0;
    while (o + 16 <= used) {
        u8 *a = rec + o;
        u32 ty = R32(a), len = R32(a + 4);
        if (ty == 0xFFFFFFFF || len < 16 || (len & 7) || len > used - o)
            return 0;
        int nl = a[9];
        u32 no = R16(a + 10);
        int sound = no + (u32)nl * 2 <= len &&
                    (a[8] ? len >= 64 && R16(a + 32) >= 64 && R16(a + 32) < len
                          : len >= 24 && R16(a + 20) >= 24 && (u64)R16(a + 20) + R32(a + 16) <= len);
        if (ty == type && sound) {
            int ok = 1;
            const u8 *nm = a + no;
            if (!name)
                ok = !nl;
            else {
                int l = 0;
                while (name[l])
                    l++;
                ok = nl == l;
                for (int i = 0; ok && i < l; i++)
                    ok = R16(nm + i * 2) == (u8)name[i];
            }
            if (ok)
                return a;
        }
        o += len;
    }
    return 0;
}
/* The value of a resident attribute when it has at least need bytes, or 0 */
static u8 *rval(u8 *a, u32 need) {
    return a && !a[8] && R32(a + 16) >= need ? a + R16(a + 20) : 0;
}
static int nt_runs(u8 *a, run_t **r, int *n) {
    if (!a[8])
        return VE_INVAL;
    u32 len = R32(a + 4), mo = R16(a + 32);
    if (mo >= len)
        return VE_INVAL;
    return runs(a + mo, a + len, R64(a + 16), r, n);
}
/* All the data of a non-resident attribute (at most max bytes) */
static int nt_read(nt_t *t, u8 *a, u64 max, u8 **o, u64 *n) {
    *o = 0;
    run_t *r;
    int k, e = nt_runs(a, &r, &k);
    if (e)
        return e;
    u64 sz = R64(a + 48);
    if (sz > max)
        sz = max;
    u8 *b = zalloc(sz + t->cs);
    if (!b) {
        kfree(r);
        return VE_NOSPC;
    }
    for (u64 p = 0; p < sz;) {
        u64 v = p / t->cs;
        int f = -1;
        for (int i = 0; i < k; i++)
            if (v >= r[i].vcn && v < r[i].vcn + r[i].len)
                f = i;
        if (f < 0) {
            kfree(r);
            kfree(b);
            return VE_INVAL;
        }
        u64 cnt = r[f].vcn + r[f].len - v,      /* clusters of this run from here */
            cap = (sz - p + t->cs - 1) / t->cs; /* and as many as still fit */
        if (cnt > cap)
            cnt = cap;
        if (cnt > 64)
            cnt = 64;
        if (!r[f].sparse) {
            u64 c = r[f].lcn + v - r[f].vcn;
            if (c + cnt > t->ncl || rdn(c * t->spc, cnt * t->spc, b + p)) {
                kfree(r);
                kfree(b);
                return VE_IO;
            }
        }
        p += cnt * t->cs;
    }
    kfree(r);
    *o = b;
    *n = sz;
    return 0;
}
static void nt_close(nt_t *t) {
    kfree(t->mr);
    kfree(t->rec);
    t->mr = 0;
    t->rec = 0;
}
static int nt_open(nt_t *t) {
    memset(t, 0, sizeof *t);
    static u8 s[512];
    if (rd(0, s) || memcmp(s + 3, "NTFS    ", 8) || R16(s + 11) != 512)
        return VE_FORMAT;
    u32 spc = s[13];
    if (spc > 0x80)
        spc = 1u << (256 - spc);
    if (!spc || (spc & (spc - 1)) || spc > 4096)
        return VE_FORMAT;
    t->spc = spc;
    t->cs = spc * 512;
    t->tot = R64(s + 40);
    t->ncl = t->tot / spc;
    t->mft = R64(s + 48);
    t->mirr = R64(s + 56);
    int c = (int8_t)s[64];
    t->rs = c < 0 ? 1u << -c : (u32)c * t->cs;
    if (t->tot + 1 > D->sectors || t->rs < 512 || t->rs > 4096 || t->mft >= t->ncl ||
        t->mirr >= t->ncl)
        return VE_FORMAT;
    t->rec = kmalloc(t->rs);
    if (!t->rec)
        return VE_NOSPC;
    /* record 0 lies at the start of the MFT: its data names where the rest is */
    if (rdn(t->mft * spc, t->rs / 512, t->rec) || memcmp(t->rec, "FILE", 4) ||
        unfix(t->rec, t->rs) || !rec_ok(t, t->rec))
        return VE_INVAL;
    u8 *a = nt_attr(t, t->rec, 0x80, 0);
    if (!a || !a[8] || R64(a + 16))
        return VE_INVAL;
    int r = nt_runs(a, &t->mr, &t->nmr);
    if (r)
        return r;
    if (nt_rec(t, 1, t->rec)) /* the mirror: how many records it holds */
        return VE_INVAL;
    a = nt_attr(t, t->rec, 0x80, 0);
    if (!a || !a[8])
        return VE_INVAL;
    t->mirrn = (u32)(R64(a + 48) / t->rs);
    return 0;
}
static int lowc(int c) {
    return c >= 'A' && c <= 'Z' ? c + 32 : c;
}
/* Looks for a name in the index entries from e to end; its record reference or 0 */
static u64 ix_find(const u8 *e, const u8 *end, const char *nm) {
    while (e + 16 <= end) {
        u32 len = R16(e + 8), kl = R16(e + 10), f = R32(e + 12);
        if (len < 16 || e + len > end)
            return 0;
        if (f & 2)
            break;
        if (kl >= 66 && 16 + 66 + (u32)e[16 + 64] * 2 <= len) {
            const u8 *k = e + 16;
            int l = k[64], ok = 1, i = 0;
            for (; nm[i] && ok; i++)
                ok = i < l && lowc(R16(k + 66 + i * 2)) == lowc((u8)nm[i]);
            if (ok && i == l)
                return R64(e);
        }
        e += len;
    }
    return 0;
}
/* A file in the root folder: its record reference, 0 = none, ~0 = the folder cannot be read */
static u64 nt_rootfile(nt_t *t, const char *nm) {
    u8 *rec = t->rec;
    if (nt_rec(t, 5, rec))
        return ~0ull;
    u8 *a = nt_attr(t, rec, 0x90, "$I30"), *v = rval(a, 32);
    if (!v)
        return ~0ull;
    u8 *h = v + 16;
    u32 bsz = R32(v + 8), vl = R32(a + 16);
    if (R32(h) >= R32(h + 4) || R32(h + 4) > vl - 16)
        return ~0ull;
    u64 ref = ix_find(h + R32(h), h + R32(h + 4), nm);
    if (ref)
        return ref;
    a = nt_attr(t, rec, 0xA0, "$I30");
    if (!a) /* a small folder: everything is in the index root */
        return 0;
    if (!a[8] || bsz < 512 || bsz > 65536 || (bsz & 511))
        return ~0ull;
    u8 *d;
    u64 n;
    if (nt_read(t, a, 64ull << 20, &d, &n))
        return ~0ull;
    for (u64 o = 0; !ref && o + bsz <= n; o += bsz) {
        u8 *b = d + o;
        if (memcmp(b, "INDX", 4) || unfix(b, bsz))
            continue;
        u8 *ih = b + 0x18;
        if (R32(ih + 4) > bsz - 0x18 || R32(ih) >= R32(ih + 4))
            continue;
        ref = ix_find(ih + R32(ih), ih + R32(ih + 4), nm);
    }
    kfree(d);
    return ref;
}
/* RZ_OK when Windows was shut down completely */
static int nt_clean(nt_t *t) {
    u8 *rec = t->rec;
    if (nt_rec(t, 3, rec))
        return RZ_COMPLEX;
    u8 *a = nt_attr(t, rec, 0x70, 0), *vi = rval(a, 12);
    if (!vi)
        return RZ_COMPLEX;
    if (R16(vi + 10) & 1)
        return RZ_DIRTY; /* marked for checking */
    /* the log: clean, or empty */
    if (nt_rec(t, 2, rec))
        return RZ_COMPLEX;
    a = nt_attr(t, rec, 0x80, 0);
    if (!a || !a[8])
        return RZ_COMPLEX;
    u8 *d;
    u64 n;
    if (nt_read(t, a, 8192, &d, &n) || n < 8192) {
        kfree(d);
        return RZ_COMPLEX;
    }
    int empty = 1, res = RZ_COMPLEX;
    for (int i = 0; i < 4096; i++)
        if (d[i] != 0xFF)
            empty = 0;
    if (empty)
        res = RZ_OK;
    else {
        u64 best = 0;
        int found = 0;
        for (int p = 0; p < 2; p++) {
            u8 *b = d + p * 4096;
            if (!memcmp(b, "CHKD", 4)) {
                res = RZ_DIRTY;
                found = -1;
                break;
            }
            if (memcmp(b, "RSTR", 4) || R32(b + 16) != 4096 || unfix(b, 4096))
                continue;
            u32 ro = R16(b + 24);
            if (ro + 16 > 4096)
                continue;
            u8 *ra = b + ro;
            u64 lsn = R64(ra);
            if (!found || lsn >= best) {
                best = lsn;
                found = 1;
                res = (R16(ra + 12) == 0xFFFF || (R16(ra + 14) & 2)) ? RZ_OK : RZ_DIRTY;
            }
        }
    }
    kfree(d);
    if (res)
        return res;
    /* fast startup or hibernation: hiberfil.sys starts with "hibr" */
    u64 ref = nt_rootfile(t, "hiberfil.sys");
    if (ref == ~0ull)
        return RZ_COMPLEX;
    if (ref) {
        u64 i = ref & 0xFFFFFFFFFFFFull;
        if (nt_rec(t, i, rec) || R16(rec + 16) != (u16)(ref >> 48))
            return RZ_COMPLEX;
        a = nt_attr(t, rec, 0x80, 0);
        if (!a)
            return RZ_COMPLEX;
        if (a[8] && R64(a + 48)) {
            run_t *r;
            int k;
            static u8 s[512];
            if (nt_runs(a, &r, &k))
                return RZ_COMPLEX;
            int bad = !k || r[0].sparse || rd(r[0].lcn * t->spc, s);
            kfree(r);
            if (bad)
                return RZ_COMPLEX;
            if (!memcmp(s, "hibr", 4) || !memcmp(s, "HIBR", 4))
                return RZ_HIBER;
        }
    }
    return RZ_OK;
}
/* $Bitmap: the clusters in use and the highest one */
static int nt_bitmap(nt_t *t, u64 *used, u64 *high) {
    if (nt_rec(t, 6, t->rec))
        return VE_INVAL;
    u8 *a = nt_attr(t, t->rec, 0x80, 0);
    if (!a || !a[8] || R64(a + 48) < (t->ncl + 7) / 8)
        return VE_INVAL;
    u8 *d;
    u64 n;
    int r = nt_read(t, a, (t->ncl + 7) / 8, &d, &n);
    if (r)
        return r;
    *used = 0;
    *high = 0;
    for (u64 c = 0; c < t->ncl; c++)
        if (d[c / 8] >> (c % 8) & 1) {
            (*used)++;
            *high = c;
        }
    kfree(d);
    return 0;
}
/* $BadClus: only sparse runs (no bad clusters) */
static int nt_badok(nt_t *t) {
    if (nt_rec(t, 8, t->rec))
        return 0;
    u8 *a = nt_attr(t, t->rec, 0x80, "$Bad");
    if (!a || !a[8])
        return 0;
    run_t *r;
    int k, ok = 1;
    if (nt_runs(a, &r, &k))
        return 0;
    for (int i = 0; i < k; i++)
        ok &= r[i].sparse;
    kfree(r);
    return ok;
}
static int nt_measure(fsinfo *o) {
    nt_t t;
    int r = nt_open(&t);
    if (!r && !nt_rec(&t, 3, t.rec)) {
        u8 *a = nt_attr(&t, t.rec, 0x60, 0), *v = rval(a, 2);
        if (v)
            label_ascii(o->label, sizeof o->label, v, (int)(R32(a + 16) / 2), 1);
    }
    u64 used = 0, high = 0;
    if (!r)
        r = nt_bitmap(&t, &used, &high);
    if (r) {
        o->why = r == VE_NOSPC ? RZ_MEM : r == VE_IO ? RZ_IO : RZ_COMPLEX;
        nt_close(&t);
        return 0;
    }
    o->has_used = 1;
    o->used = used * t.cs;
    o->whyg = RZ_KIND;
    o->why = nt_clean(&t);
    if (!o->why && !nt_badok(&t))
        o->why = RZ_BAD;
    /* nothing is moved: the end can come right behind the last cluster in use */
    o->min = ((high + 1) * t.spc + 1 + 2047) / 2048 * 2048;
    if (!o->why && o->min >= D->sectors)
        o->why = RZ_FULL;
    nt_close(&t);
    return 0;
}
/* Rewrites a non-resident attribute for a new size: sizes and, for $Bad, its one sparse run */
static int nt_sizes(u8 *a, u64 data, u64 alloc, int sparse_run, u64 clusters) {
    u64 od = R64(a + 48), oi = R64(a + 56);
    W64(a + 48, data);
    W64(a + 56, oi == od ? data : oi < data ? oi : data);
    if (alloc)
        W64(a + 40, alloc);
    if (sparse_run) {
        u32 len = R32(a + 4), mo = R16(a + 32);
        u8 enc[9];
        int l = 0;
        u64 v = clusters;
        do {
            enc[l++] = (u8)v;
            v >>= 8;
        } while (v || (enc[l - 1] & 0x80));
        if (mo + 1 + l + 1 > len)
            return VE_INVAL;
        memset(a + mo, 0, len - mo);
        a[mo] = (u8)l;
        memcpy(a + mo + 1, enc, l);
        W64(a + 24, clusters - 1);
    }
    return 0;
}
static int nt_shrink(nt_t *t, u64 n) {
    int c = nt_clean(t);
    if (c)
        return c == RZ_COMPLEX ? VE_INVAL : VE_BUSY_;
    if (!nt_badok(t))
        return VE_INVAL;
    u64 used, high;
    int r = nt_bitmap(t, &used, &high);
    if (r)
        return r;
    u64 tot = n - 1, ncl = tot / t->spc;
    if (n < 2 || ncl <= high + 1 || tot >= t->tot)
        return VE_NOSPC;
    ptotal = 4;
    /* the copy of the boot sector at the new end */
    static u8 bs[512];
    if (rd(0, bs))
        return VE_IO;
    W64(bs + 40, tot);
    if (wr(n - 1, bs) || fl())
        return VE_IO;
    step(1);
    /* $BadClus: one sparse run as long as the volume */
    if (nt_rec(t, 8, t->rec))
        return VE_INVAL;
    u8 *a = nt_attr(t, t->rec, 0x80, "$Bad");
    if (!a || !a[8])
        return VE_INVAL;
    r = nt_sizes(a, ncl * t->cs, ncl * t->cs, 1, ncl);
    if (!r)
        r = nt_wrec(t, 8, t->rec);
    if (r)
        return r;
    /* $Bitmap: shorter; the clusters past the end have no bit any more */
    if (nt_rec(t, 6, t->rec))
        return VE_INVAL;
    a = nt_attr(t, t->rec, 0x80, 0);
    if (!a || !a[8])
        return VE_INVAL;
    u64 bl = (ncl + 63) / 64 * 8;
    if (bl > R64(a + 40))
        return VE_INVAL;
    /* the bits past the new end, up to the end of the bitmap, are set: there are no clusters */
    {
        run_t *rl;
        int k;
        if (nt_runs(a, &rl, &k))
            return VE_INVAL;
        static u8 s[512];
        u64 lasts = ~0ull;
        for (u64 c = ncl; !r && c < bl * 8; c++) {
            i64 sec = runsec(t, rl, k, c / 8);
            if (sec < 0) {
                r = VE_INVAL;
                break;
            }
            if ((u64)sec != lasts) {
                if (lasts != ~0ull && wr(lasts, s))
                    r = VE_IO;
                if (!r && rd((u64)sec, s))
                    r = VE_IO;
                lasts = (u64)sec;
            }
            s[(c / 8) % 512] |= (u8)(1 << (c % 8));
        }
        if (!r && lasts != ~0ull && wr(lasts, s))
            r = VE_IO;
        kfree(rl);
        if (r)
            return r;
    }
    r = nt_sizes(a, bl, 0, 0, 0);
    if (!r)
        r = nt_wrec(t, 6, t->rec);
    if (!r)
        r = fl();
    if (r)
        return r;
    step(1);
    /* last the boot sector */
    if (wr(0, bs) || fl())
        return VE_IO;
    step(1);
    /* Windows checks the volume once at its next start, as after any change from outside */
    if (!nt_rec(t, 3, t->rec)) {
        u8 *v = rval(nt_attr(t, t->rec, 0x70, 0), 12);
        if (v) {
            W16(v + 10, R16(v + 10) | 1);
            nt_wrec(t, 3, t->rec);
            fl();
        }
    }
    step(1);
    return 0;
}

/* ---------- VioFS (not the one Violyx is running from) ---------- */
#define VBS 4096
typedef struct {
    char magic[8];
    u32 ver, blocks, bmap_start, bmap_n, ino_start, ino_n, data_start, ninodes;
} vsuper;
typedef struct {
    u32 type, mtime;
    u64 size;
    u32 d[12];
    u32 ind, dind;
    u8 pad[56];
} vinode;
typedef struct {
    vsuper sb;
    u8 *bm;
    u32 nb, *mp, hint;
    u8 *pb; /* a block of pointers */
} vx_t;
static int vrd(u32 b, void *p) {
    return rdn((u64)b * 8, 8, p);
}
static int vwr(u32 b, const void *p) {
    return wrn((u64)b * 8, 8, p);
}
static int vx_open(vx_t *v) {
    memset(v, 0, sizeof *v);
    u8 *b = kmalloc(VBS);
    if (!b)
        return VE_NOSPC;
    int r = vrd(0, b);
    memcpy(&v->sb, b, sizeof v->sb);
    kfree(b);
    vsuper *s = &v->sb;
    if (r)
        return r;
    if (memcmp(s->magic, "VIOFS2\0\0", 8) || s->ver != 2 || s->bmap_start != 1 ||
        (u64)s->blocks * 8 > D->sectors || s->data_start >= s->blocks ||
        s->ino_start != 1 + s->bmap_n || (u64)s->bmap_n * VBS * 8 < s->blocks ||
        (u64)s->ninodes * 128 > (u64)s->ino_n * VBS || s->data_start < s->ino_start + s->ino_n)
        return VE_FORMAT;
    v->bm = kmalloc((u64)s->bmap_n * VBS);
    if (!v->bm)
        return VE_NOSPC;
    for (u32 i = 0; i < s->bmap_n; i++)
        if (vrd(1 + i, v->bm + (u64)i * VBS))
            return VE_IO;
    return 0;
}
static void vx_close(vx_t *v) {
    kfree(v->bm);
    kfree(v->mp);
    kfree(v->pb);
    v->bm = v->pb = 0;
    v->mp = 0;
}
static u32 vmap(vx_t *v, u32 b) {
    return b >= v->nb && b < v->sb.blocks && v->mp[b - v->nb] ? v->mp[b - v->nb] : b;
}
/* A block of pointers (depth 1: to data, 2: to blocks of pointers), where it lies now */
static int vptrs(vx_t *v, u32 b, int depth) {
    if (!b)
        return 0;
    if (b >= v->sb.blocks)
        return VE_INVAL;
    u32 at = vmap(v, b);
    u32 *p = kmalloc(VBS);
    if (!p)
        return VE_NOSPC;
    int r = vrd(at, p), ch = 0;
    for (u32 i = 0; !r && i < VBS / 4; i++) {
        if (!p[i])
            continue;
        if (depth > 1)
            r = vptrs(v, p[i], depth - 1);
        u32 m = vmap(v, p[i]);
        ch |= m != p[i];
        p[i] = m;
    }
    if (!r && ch)
        r = vwr(at, p);
    kfree(p);
    return r;
}
static int vx_wbm(vx_t *v) {
    for (u32 i = 0; i < v->sb.bmap_n; i++)
        if (vwr(1 + i, v->bm + (u64)i * VBS))
            return VE_IO;
    return fl();
}
static int vx_shrink(vx_t *v, u64 n) {
    vsuper *s = &v->sb;
    u64 nb = n / 8;
    if (nb >= s->blocks || nb < (u64)s->data_start + 64)
        return VE_NOSPC;
    v->nb = (u32)nb;
    u32 H = s->blocks - v->nb, moves = 0;
    v->mp = zalloc((u64)H * 4 + 4);
    u8 *b = kmalloc(VBS);
    u8 *it = kmalloc((u64)s->ino_n * VBS);
    int r = v->mp && b && it ? 0 : VE_NOSPC;
#define VB(x) (v->bm[(x) / 8] >> ((x) % 8) & 1)
#define VS(x) (v->bm[(x) / 8] |= (u8)(1 << ((x) % 8)))
#define VC(x) (v->bm[(x) / 8] &= (u8)~(1 << ((x) % 8)))
    u32 fr = s->data_start;
    for (u32 x = v->nb; !r && x < s->blocks; x++)
        if (VB(x)) {
            while (fr < v->nb && VB(fr))
                fr++;
            if (fr >= v->nb)
                r = VE_NOSPC;
            else {
                v->mp[x - v->nb] = fr;
                VS(fr);
                moves++;
            }
        }
    ptotal = (u64)moves + 8;
    /* 1. the copies, with their bits */
    for (u32 x = v->nb; !r && x < s->blocks; x++)
        if (v->mp[x - v->nb]) {
            if (vrd(x, b) || vwr(v->mp[x - v->nb], b))
                r = VE_IO;
            step(1);
        }
    if (!r)
        r = fl() || vx_wbm(v) ? VE_IO : 0;
    /* 2. every pointer to them: blocks of pointers first, then the inodes */
    for (u32 i = 0; !r && i < s->ino_n; i++)
        if (vrd(s->ino_start + i, it + (u64)i * VBS))
            r = VE_IO;
    for (u32 i = 0; !r && i < s->ino_n; i++) {
        int ch = 0;
        for (u32 k = 0; !r && k < VBS / 128; k++) {
            u64 no = (u64)i * (VBS / 128) + k;
            vinode *in = (vinode *)(it + no * 128);
            if (no >= s->ninodes || !in->type || in->type > 2)
                continue;
            r = vptrs(v, in->ind, 1);
            if (!r)
                r = vptrs(v, in->dind, 2);
            for (int q = 0; q < 12; q++) {
                u32 m = vmap(v, in->d[q]);
                ch |= m != in->d[q];
                in->d[q] = m;
            }
            u32 m1 = vmap(v, in->ind), m2 = vmap(v, in->dind);
            ch |= m1 != in->ind || m2 != in->dind;
            in->ind = m1;
            in->dind = m2;
        }
        if (!r && ch)
            r = vwr(s->ino_start + i, it + (u64)i * VBS);
    }
    if (!r)
        r = fl();
    /* 3. the old places free, then the smaller size */
    for (u32 x = v->nb; !r && x < s->blocks; x++)
        VC(x);
    if (!r)
        r = vx_wbm(v);
    if (!r) {
        s->blocks = v->nb;
        memset(b, 0, VBS);
        memcpy(b, s, sizeof *s);
        r = vwr(0, b) || fl() ? VE_IO : 0;
    }
#undef VB
#undef VS
#undef VC
    kfree(b);
    kfree(it);
    return r;
}
static int vx_measure(fsinfo *o) {
    vx_t v;
    int r = vx_open(&v);
    if (r) {
        vx_close(&v);
        o->why = r == VE_NOSPC ? RZ_MEM : r == VE_IO ? RZ_IO : RZ_COMPLEX;
        o->whyg = RZ_OK;
        o->growmax = 0xFFFFFFF0ull * 8;
        return 0;
    }
    u64 used = 0;
    for (u32 x = v.sb.data_start; x < v.sb.blocks; x++)
        used += v.bm[x / 8] >> (x % 8) & 1;
    o->has_used = 1;
    o->used = used * VBS;
    o->min = (((u64)v.sb.data_start + used + used / 64 + 256) * 8 + 2047) / 2048 * 2048;
    o->why = o->min < D->sectors ? RZ_OK : RZ_FULL;
    o->growmax = 0xFFFFFFF0ull * 8;
    o->whyg = RZ_OK;
    vx_close(&v);
    return 0;
}

/* ---------- The rest ---------- */
static void other_usage(fsinfo *o) {
    static u8 t[512];
    if ((o->fs == FS_EXT2 || o->fs == FS_EXT3 || o->fs == FS_EXT4) && !rd(2, t)) {
        u64 bs = 1024ull << R32(t + 0x18);
        int b64 = (R32(t + 0x60) & 0x80) && R16(t + 0xFE) >= 64;
        u64 cnt = R32(t + 4) | (b64 ? (u64)R32(t + 0x150) << 32 : 0);
        u64 fr = R32(t + 0x0C) | (b64 ? (u64)R32(t + 0x158) << 32 : 0);
        if (fr <= cnt) {
            o->has_used = 1;
            o->used = (cnt - fr) * bs;
        }
    } else if (o->fs == FS_XFS && !rd(0, t)) {
        u64 bs = B32(t + 4), cnt = B64(t + 8), fr = B64(t + 144);
        if (fr <= cnt) {
            o->has_used = 1;
            o->used = (cnt - fr) * bs;
        }
    } else if (o->fs == FS_BTRFS && !rd(128, t)) {
        o->has_used = 1;
        o->used = R64(t + 0x78);
    } else if (o->fs == FS_REISER && !rd(128, t)) {
        u64 cnt = R32(t), fr = R32(t + 4), bs = R16(t + 44);
        if (fr <= cnt) {
            o->has_used = 1;
            o->used = (cnt - fr) * bs;
        }
    }
}
int fs_measure(const vfs_dev *d, fsinfo *o) {
    int r = fs_probe(d, o);
    if (r)
        return r;
    D = d;
    switch (o->fs) {
    case FS_FAT32:
        return f32_measure(o);
    case FS_EXFAT:
        return ex_measure(o);
    case FS_NTFS:
        return nt_measure(o);
    case FS_VIOFS:
        return vx_measure(o);
    default:
        other_usage(o);
        return 0;
    }
}
int fs_resize(const vfs_dev *d, int fs, u64 n, void (*prog)(u64, u64)) {
    D = d;
    PROG = prog;
    pdone = 0;
    ptotal = 1;
    int r = VE_INVAL;
    if (fs == FS_FAT32) {
        f32_t f;
        r = f32_open(&f, 1);
        if (!r)
            r = n < f.tot ? f32_shrink(&f, n) : f32_expand(&f, n);
        f32_close(&f);
    } else if (fs == FS_EXFAT) {
        ex_t x;
        r = ex_open(&x);
        if (!r)
            r = n < x.vol ? ex_shrink(&x, n) : ex_expand(&x, n);
        ex_close(&x);
    } else if (fs == FS_NTFS) {
        nt_t t;
        r = nt_open(&t);
        if (!r)
            r = n < t.tot + 1 ? nt_shrink(&t, n) : VE_INVAL;
        nt_close(&t);
    } else if (fs == FS_VIOFS) {
        vx_t v;
        r = vx_open(&v);
        if (!r)
            r = n < (u64)v.sb.blocks * 8 ? vx_shrink(&v, n) : VE_INVAL;
        vx_close(&v);
    }
    if (prog)
        prog(ptotal, ptotal);
    return r == VE_BUSY_ ? VE_DENIED : r;
}
