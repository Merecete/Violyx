#include "os.h"
#include "fat.h"
#include "exfat.h"
#include "format.h"
#include "iso9660.h"
#include "cdda.h"
/* Drives: puts USB disks, CDs and the further partitions of internal disks under /drives on top of
 * VioFS. USB sticks and CDs: Violyx asks before the first access, and until then not a single
 * sector of them is read. CDs are read only. Internal disks: their partitions with a file system
 * of Violyx (VioFS, made in Partitions) appear as disk1, disk2 ... right away; FAT32 and exFAT
 * partitions there too, but only after the same question, since they may belong to another
 * system. The partition Violyx runs from never appears, and other partitions (NTFS, Linux, EFI)
 * stay untouched. The prompt sits here on purpose, in one central place, so no program can get
 * around it. */
#define NUSB  8 /* usb1 .. usb8, then cd1 .. cd4, then disk1 .. disk8 */
#define NCD   4
#define NDISK 8
#define DISK0 (NUSB + NCD)
#define MAXD  (DISK0 + NDISK)
typedef struct {
    blkdev *d;
    u32 id;
    int allowed, st, ex, iso, cda; /* ex: exFAT, iso: a CD with ISO 9660, cda: an audio CD */
    int vio;                       /* VioFS, in vv */
    u64 pa, pn;                    /* disk1 ..: the partition (sectors) */
    fatvol v;
    exfvol x;
    isovol c;
    vfs_vol *vv;
} drv_t;
static drv_t dr[MAXD];
static blkdev *cur;
u32 fsx_gen = 1;
static int t_rd(uint64_t s, void *b) {
    return cur && !cur->gone ? cur->rd(cur, s, b) : -1;
}
static int t_wr(uint64_t s, const void *b) {
    return cur && !cur->gone ? cur->wr(cur, s, b) : -1;
}
static int t_rdn(uint64_t s, uint32_t n, void *b) {
    return cur && !cur->gone ? cur->rdn(cur, s, n, b) : -1;
}
static int t_wrn(uint64_t s, uint32_t n, const void *b) {
    return cur && !cur->gone ? cur->wrn(cur, s, n, b) : -1;
}
static int t_fl(void) {
    return cur && !cur->gone ? cur->fl(cur) : -1;
}
static void drop(drv_t *x) {
    x->d = 0;
    x->allowed = 0;
    x->st = 0;
    x->vio = 0;
    vfs_vol_free(x->vv);
    x->vv = 0;
    fsx_gen++;
}
static const char T_VIO[16] = "VIOLYXFSPARTITN1";
static const u8 BASIC[16] = {0xA2, 0xA0, 0xD0, 0xEB, 0xE5, 0xB9, 0x33, 0x44,
                             0x87, 0xC0, 0x68, 0xB6, 0xB7, 0x26, 0x99, 0xC7};
/* What lies at sector a: 1 VioFS, 2 FAT32 or exFAT, 0 something else */
static int kind_at(blkdev *d, u64 a) {
    static u8 b[512];
    if (a >= d->sectors || d->rd(d, a, b))
        return 0;
    if (!memcmp(b, "VIOFS2\0\0", 8))
        return 1;
    if (!memcmp(b + 82, "FAT32   ", 8) || !memcmp(b + 3, "EXFAT   ", 8))
        return 2;
    return 0;
}
typedef struct {
    blkdev *d;
    u64 a, n;
    int vio;
} cand_t;
/* The partitions of the internal disks that can appear */
static int inner_find(cand_t *c, int max) {
    static u8 h[512], s[512];
    int k = 0;
    u64 la = 0, ln = 0;
    blkdev *sys = fs_device();
    if (sys && fs_part(&la, &ln))
        sys = 0;
    for (int j = 0; j < blk_count_all() && k < max; j++) {
        blkdev *d = blk_get_all(j);
        if (d->usb || d->cd || d->gone)
            continue;
        if (d->rd(d, 1, h))
            continue;
        if (!memcmp(h, "EFI PART", 8)) {
            u64 el = *(u64 *)(h + 72);
            u32 cnt = *(u32 *)(h + 80), esz = *(u32 *)(h + 84);
            if (esz < 128 || esz > 512 || (esz & 127) || cnt > 256)
                continue;
            for (u32 i = 0; i < cnt && k < max; i++) {
                if ((i * esz) % 512 == 0 && d->rd(d, el + i * esz / 512, s)) /* kind_at has its own */
                    break;
                u8 *e = s + (i * esz) % 512;
                int vio = !memcmp(e, T_VIO, 16);
                if (!vio && memcmp(e, BASIC, 16))
                    continue;
                u64 a = *(u64 *)(e + 32), b = *(u64 *)(e + 40);
                if (b < a || (d == sys && a == la))
                    continue;
                int t = kind_at(d, a);
                if (!t || (vio && t != 1))
                    continue;
                c[k++] = (cand_t){d, a, b - a + 1, t == 1};
            }
            continue;
        }
        if (d->rd(d, 0, s) || s[510] != 0x55 || s[511] != 0xAA)
            continue;
        static u8 m[512];
        memcpy(m, s, 512);
        for (int i = 0; i < 4 && k < max; i++) {
            u8 *e = m + 446 + i * 16;
            if (e[4] != 0x0B && e[4] != 0x0C && e[4] != 0x1C && e[4] != 0x07)
                continue;
            u32 a, n;
            memcpy(&a, e + 8, 4);
            memcpy(&n, e + 12, 4);
            if (d == sys && a == la)
                continue;
            if (kind_at(d, a) == 2)
                c[k++] = (cand_t){d, a, n, 0};
        }
    }
    return k;
}
static int inner_dirty = 1, last_n = -1;
static void inner_scan(void) {
    cand_t c[NDISK];
    int n = inner_find(c, NDISK), keep[NDISK] = {0};
    for (int i = DISK0; i < MAXD; i++) {
        if (!dr[i].d)
            continue;
        int f = -1;
        for (int k = 0; k < n && f < 0; k++)
            if (c[k].d == dr[i].d && c[k].a == dr[i].pa && c[k].n == dr[i].pn && dr[i].id == c[k].d->id)
                f = k;
        if (f < 0)
            drop(&dr[i]);
        else
            keep[f] = 1;
    }
    for (int k = 0; k < n; k++)
        for (int i = DISK0; i < MAXD && !keep[k]; i++)
            if (!dr[i].d) {
                drv_t *x = &dr[i];
                x->d = c[k].d;
                x->id = c[k].d->id;
                x->pa = c[k].a;
                x->pn = c[k].n;
                x->vio = c[k].vio;
                x->allowed = c[k].vio; /* Violyx's own file system: no question */
                x->st = 0;
                keep[k] = 1;
                fsx_gen++;
            }
}
void drives_sync(void) {
    for (int i = 0; i < MAXD; i++)
        if (dr[i].d && (dr[i].d->gone || dr[i].d->id != dr[i].id)) {
            drop(&dr[i]);
            inner_dirty = 1;
        }
    if (blk_count_all() != last_n) {
        last_n = blk_count_all();
        inner_dirty = 1;
    }
    if (inner_dirty) {
        inner_dirty = 0;
        inner_scan();
    }
    for (int j = 0; j < blk_count_all(); j++) {
        blkdev *d = blk_get_all(j);
        if ((!d->usb && !d->cd) || d == fs_device())
            continue;
        int have = 0;
        for (int i = 0; i < DISK0; i++)
            if (dr[i].d == d)
                have = 1;
        if (have)
            continue;
        for (int i = d->cd ? NUSB : 0; i < (d->cd ? DISK0 : NUSB); i++)
            if (!dr[i].d) {
                dr[i].d = d;
                dr[i].id = d->id;
                dr[i].allowed = 0;
                dr[i].st = 0;
                fsx_gen++;
                break;
            }
    }
    wall_photo_check();
}
void drives_reset(void) {
    for (int i = 0; i < MAXD; i++) {
        if (i >= DISK0 && dr[i].d) { /* the partitions may have changed: found anew */
            drop(&dr[i]);
            continue;
        }
        dr[i].allowed = 0;
        dr[i].st = 0;
    }
    inner_dirty = 1;
    fsx_gen++;
    drives_sync();
}
/* Finds the FAT32 or exFAT partition. Data partitions only: EFI system partitions and VioFS are
 * left untouched */
static int try_(drv_t *x, u64 st, u64 n) {
    if (st >= cur->sectors)
        return VE_FORMAT;
    if (st + n > cur->sectors || !n)
        n = cur->sectors - st;
    vfs_dev v = {t_rd, t_wr, t_fl, st, n, cur->rdn ? t_rdn : 0, cur->wrn ? t_wrn : 0};
    x->ex = 0;
    int r = fat_mount(&x->v, &v);
    if (r != VE_FORMAT)
        return r;
    r = exf_mount(&x->x, &v);
    if (!r)
        x->ex = 1;
    return r;
}
/* VioFS in a partition, in a file system state of its own */
static int try_vio(drv_t *x, u64 st, u64 n) {
    if (!x->vv && !(x->vv = vfs_vol_new()))
        return VE_NOSPC;
    vfs_dev v = {t_rd, t_wr, t_fl, st, n, cur->rdn ? t_rdn : 0, cur->wrn ? t_wrn : 0};
    vfs_vol *o = vfs_use(x->vv);
    int r = vfs_mount(&v);
    vfs_use(o);
    if (r == VE_INVAL)
        return VE_FORMAT;
    if (!r)
        x->vio = 1;
    return r;
}
static int find_fat(drv_t *x) {
    static u8 s[512], h[512];
    x->iso = 0;
    x->cda = 0;
    x->ex = 0;
    if (x->pn) /* a partition of an internal disk */
        return x->vio ? try_vio(x, x->pa, x->pn) : try_(x, x->pa, x->pn);
    x->vio = 0;
    if (cur->cd && cur->audio) { /* an audio CD: its tracks as WAV files */
        x->cda = 1;
        return 0;
    }
    if (cur->cd) { /* a CD or DVD: ISO 9660 over the whole disc */
        vfs_dev v = {t_rd, t_wr, t_fl, 0, cur->sectors, cur->rdn ? t_rdn : 0, 0};
        int r = iso_mount(&x->c, &v);
        if (!r)
            x->iso = 1;
        return r;
    }
    if (cur->rd(cur, 1, h))
        return VE_IO;
    if (!memcmp(h, "EFI PART", 8)) {
        u64 el = *(u64 *)(h + 72);
        u32 cnt = *(u32 *)(h + 80), esz = *(u32 *)(h + 84);
        if (esz < 128 || esz > 512 || (esz & 127) || cnt > 256)
            return VE_FORMAT;
        for (u32 i = 0; i < cnt; i++) {
            if (cur->rd(cur, el + i * esz / 512, s))
                return VE_IO;
            u8 *e = s + (i * esz) % 512;
            int vio = !memcmp(e, T_VIO, 16);
            if (!vio && memcmp(e, BASIC, 16))
                continue;
            u64 a = *(u64 *)(e + 32), b = *(u64 *)(e + 40);
            if (b < a)
                continue;
            int r = vio ? try_vio(x, a, b - a + 1) : try_(x, a, b - a + 1);
            if (r != VE_FORMAT)
                return r;
        }
        return VE_FORMAT;
    }
    if (cur->rd(cur, 0, s))
        return VE_IO;
    if (s[510] != 0x55 || s[511] != 0xAA)
        return VE_FORMAT;
    int r = try_(x, 0, cur->sectors);
    if (r != VE_FORMAT)
        return r;
    for (int i = 0; i < 4; i++) {
        u8 *e = s + 446 + i * 16;
        if (e[4] != 0x0B && e[4] != 0x0C && e[4] != 0x1C && e[4] != 0x07)
            continue; /* FAT32 or exFAT (0x07 is shared with NTFS, the mount tells them apart) */
        u32 a, n;
        memcpy(&a, e + 8, 4);
        memcpy(&n, e + 12, 4);
        static u8 k[512];
        memcpy(k, s, 512);
        r = try_(x, a, n);
        if (r != VE_FORMAT)
            return r;
        memcpy(s, k, 512);
    }
    return VE_FORMAT;
}
static void dname(int i, char *o, int n) {
    if (i < NUSB)
        ksnprintf(o, n, "usb%d", i + 1);
    else if (i < DISK0)
        ksnprintf(o, n, "cd%d", i - NUSB + 1);
    else
        ksnprintf(o, n, "disk%d", i - DISK0 + 1);
}
static void desc(drv_t *x, char *o, int n) {
    u64 mb = (x->pn ? x->pn : x->d->sectors) / 2048;
    const char *m = x->d->model[0] ? x->d->model : x->d->cd ? "CD/DVD" : "USB";
    const char *t = x->pn && x->vio                ? ", VioFS"
                    : x->allowed && x->st == 1 ? (x->cda   ? ", Audio-CD"
                                                  : x->iso ? ", ISO 9660"
                                                  : x->vio ? ", VioFS"
                                                  : x->ex  ? ", exFAT"
                                                           : ", FAT32")
                                               : "";
    if (mb >= 2048)
        ksnprintf(o, n, "%s, %ld GB%s", m, mb / 1024, t);
    else
        ksnprintf(o, n, "%s, %ld MB%s", m, mb, t);
}
/* A call into the VioFS of a drive, then back to the system's */
#define VIO(x, call)                                                                               \
    ({                                                                                             \
        vfs_vol *o_ = vfs_use((x)->vv);                                                            \
        __auto_type r_ = (call);                                                                   \
        vfs_use(o_);                                                                               \
        r_;                                                                                        \
    })
/* 0 = VioFS, 1 = /drives itself, 2 = on a drive */
static int split(const char *p, int *i, const char **rel) {
    if (memcmp(p, "/drives", 7) || (p[7] && p[7] != '/'))
        return 0;
    const char *q = p + 7;
    while (*q == '/')
        q++;
    if (!*q)
        return 1;
    *i = -1;
    *rel = "/";
    if (!memcmp(q, "usb", 3) && q[3] >= '1' && q[3] <= '8' && (!q[4] || q[4] == '/')) {
        *i = q[3] - '1';
        if (q[4])
            *rel = q + 4;
    } else if (!memcmp(q, "cd", 2) && q[2] >= '1' && q[2] <= '0' + NCD && (!q[3] || q[3] == '/')) {
        *i = NUSB + q[2] - '1';
        if (q[3])
            *rel = q + 3;
    } else if (!memcmp(q, "disk", 4) && q[4] >= '1' && q[4] <= '0' + NDISK &&
               (!q[5] || q[5] == '/')) {
        *i = DISK0 + q[4] - '1';
        if (q[5])
            *rel = q + 5;
    }
    return 2;
}
/* The disk a path lies on, when it is on a drive under /drives (0 otherwise: VioFS) */
blkdev *fsx_blk(const char *p) {
    int i = -1;
    const char *rel;
    if (split(p, &i, &rel) == 2 && i >= 0 && i < MAXD)
        return dr[i].d;
    return 0;
}
static int open_(int i) {
    if (i < 0 || i >= MAXD || !dr[i].d || dr[i].d->gone)
        return VE_NOENT;
    drv_t *x = &dr[i];
    if (!x->allowed) {
        char t[40], s[72], m[60], nm[8];
        u32 id = x->id;
        desc(x, m, 60);
        dname(i, nm, 8);
        ksnprintf(t, 40, TR("Laufwerk %s öffnen", "Open drive %s"), nm);
        ksnprintf(s, 72, TR("%s: Zugriff erlauben?", "%s: allow access?"), m);
        int yes = dlg_confirm(t, s);
        if (!x->d || x->d->gone || x->id != id)
            return VE_NOENT;
        if (!yes)
            return VE_DENIED;
        x->allowed = 1;
        x->st = 0;
        fsx_gen++;
    }
    cur = x->d;
    if (x->st == 0) {
        x->st = find_fat(x);
        if (!x->st)
            x->st = 1;
    }
    if (x->st < 0) {
        int r = x->st;
        if (r == VE_IO)
            x->st = 0;
        return r;
    }
    return 0;
}
int fsx_stat(const char *p, vfs_ent *e) {
    int i;
    const char *r;
    int k = split(p, &i, &r);
    if (k == 1 || (k == 0 && !fs_ok() && !strcmp(p, "/"))) {
        if (e) {
            memset(e, 0, sizeof *e);
            e->dir = 1;
        }
        return 0;
    }
    if (k == 0)
        return fs_ok() ? vfs_stat(p, e) : VE_NOFS;
    int o = open_(i);
    return o           ? o
           : dr[i].vio ? VIO(&dr[i], vfs_stat(r, e))
           : dr[i].cda ? cda_stat(dr[i].d->audio, r, e)
           : dr[i].iso ? iso_stat(&dr[i].c, r, e)
           : dr[i].ex  ? exf_stat(&dr[i].x, r, e)
                       : fat_stat(&dr[i].v, r, e);
}
/* a CD: nothing may be written */
static int ro(int k, int i) {
    return k == 2 && i >= NUSB && i < MAXD && dr[i].d && dr[i].d->cd;
}
/* Is the file there? Without asking the user and without opening the drive for programs: only
 * for the background picture, which falls back to the chosen background when its stick is gone */
int fsx_exists(const char *p) {
    int i;
    const char *r;
    vfs_ent e;
    int k = split(p, &i, &r);
    if (k == 0)
        return fs_ok() && !vfs_stat(p, &e) && !e.dir;
    if (k == 1 || i < 0 || i >= MAXD || !dr[i].d || dr[i].d->gone)
        return 0;
    drv_t *x = &dr[i];
    int al = x->allowed, st = x->st;
    x->allowed = 1; /* no question, only for this look */
    int o = open_(i);
    int ok = !o &&
             !(x->vio   ? VIO(x, vfs_stat(r, &e))
               : x->cda ? cda_stat(x->d->audio, r, &e)
               : x->iso ? iso_stat(&x->c, r, &e)
               : x->ex  ? exf_stat(&x->x, r, &e)
                        : fat_stat(&x->v, r, &e)) &&
             !e.dir;
    if (!al) {
        x->allowed = 0;
        x->st = st;
    }
    return ok;
}
int64_t fsx_read(const char *p, void *b, u64 m) {
    int i;
    const char *r;
    int k = split(p, &i, &r);
    if (k == 1)
        return VE_ISDIR;
    if (k == 0)
        return fs_ok() ? vfs_read(p, b, m) : VE_NOFS;
    int o = open_(i);
    return o           ? o
           : dr[i].vio ? VIO(&dr[i], vfs_read(r, b, m))
           : dr[i].cda ? cda_read_at(dr[i].d->audio, r, b, 0, m)
           : dr[i].iso ? iso_read(&dr[i].c, r, b, m)
           : dr[i].ex  ? exf_read(&dr[i].x, r, b, m)
                       : fat_read(&dr[i].v, r, b, m);
}
/* A part of a file: up to m bytes from offset off on */
int64_t fsx_read_at(const char *p, void *b, u64 off, u64 m) {
    int i;
    const char *r;
    int k = split(p, &i, &r);
    if (k == 1)
        return VE_ISDIR;
    if (k == 0)
        return fs_ok() ? vfs_read_at(p, b, off, m) : VE_NOFS;
    int o = open_(i);
    return o           ? o
           : dr[i].vio ? VIO(&dr[i], vfs_read_at(r, b, off, m))
           : dr[i].cda ? cda_read_at(dr[i].d->audio, r, b, off, m)
           : dr[i].iso ? iso_read_at(&dr[i].c, r, b, off, m)
           : dr[i].ex  ? exf_read_at(&dr[i].x, r, b, off, m)
                       : fat_read_at(&dr[i].v, r, b, off, m);
}
int fsx_write(const char *p, const void *b, u64 l, u32 now) {
    int i, x;
    const char *r;
    int k = split(p, &i, &r);
    if (k == 1)
        return VE_ISDIR;
    if (k == 0)
        x = fs_ok() ? vfs_write(p, b, l, now) : VE_NOFS;
    else if (ro(k, i))
        return VE_DENIED;
    else {
        x = open_(i);
        if (!x)
            x = dr[i].vio  ? VIO(&dr[i], vfs_write(r, b, l, now))
                : dr[i].ex ? exf_write(&dr[i].x, r, b, l, now)
                           : fat_write(&dr[i].v, r, b, l, now);
    }
    fsx_gen++;
    return x;
}
/* Free bytes on the drive of p; -1 when not known (FAT and exFAT drives are not counted) */
int64_t fsx_free(const char *p) {
    int i;
    const char *r;
    int k = split(p, &i, &r);
    if (k == 2 && i >= 0 && i < MAXD && dr[i].d && dr[i].vio && dr[i].st == 1 && fsx_quiet(p)) {
        u64 t, f;
        vfs_vol *o = vfs_use(dr[i].vv);
        vfs_usage(&t, &f, 0);
        vfs_use(o);
        return (int64_t)f;
    }
    if (k || !fs_ok())
        return -1;
    u64 t, f;
    vfs_usage(&t, &f, 0); /* without counting the files: that reads every inode */
    return (int64_t)f;
}
/* Adds l bytes to the end of an existing file */
int fsx_append(const char *p, const void *b, u64 l, u32 now) {
    int i, x;
    const char *r;
    int k = split(p, &i, &r);
    if (k == 1)
        return VE_ISDIR;
    if (k == 0)
        x = fs_ok() ? vfs_append(p, b, l, now) : VE_NOFS;
    else if (ro(k, i))
        return VE_DENIED;
    else {
        x = open_(i);
        if (!x)
            x = dr[i].vio  ? VIO(&dr[i], vfs_append(r, b, l, now))
                : dr[i].ex ? exf_append(&dr[i].x, r, b, l, now)
                           : fat_append(&dr[i].v, r, b, l, now);
    }
    fsx_gen++;
    return x;
}
int fsx_mkdir(const char *p, u32 now) {
    int i, x;
    const char *r;
    int k = split(p, &i, &r);
    if (k == 1)
        return VE_DENIED;
    if (k == 0)
        x = fs_ok() ? vfs_mkdir(p, now) : VE_NOFS;
    else if (ro(k, i))
        return VE_DENIED;
    else {
        x = open_(i);
        if (!x)
            x = dr[i].vio  ? VIO(&dr[i], vfs_mkdir(r, now))
                : dr[i].ex ? exf_mkdir(&dr[i].x, r, now)
                           : fat_mkdir(&dr[i].v, r, now);
    }
    fsx_gen++;
    return x;
}
int fsx_protected(const char *p) {
    int i;
    const char *r;
    int k = split(p, &i, &r);
    if (k == 1)
        return 1;
    if (k == 2) {
        while (*r == '/')
            r++;
        return !*r;
    }
    return 0;
}
/* 1 when p lies in the system or program folders of another Violyx on a drive (a VioFS partition
 * or stick, /drives/disk1/system ...): only system programs may go there, so a program cannot
 * change what another installation starts */
int fsx_foreign_sys(const char *p) {
    int i;
    const char *r;
    if (split(p, &i, &r) != 2 || i < 0 || i >= MAXD || !dr[i].d || !dr[i].vio)
        return 0;
    while (*r == '/')
        r++;
    for (const char *d = "system"; d; d = d[0] == 's' ? "programs" : 0) {
        size_t l = strlen(d);
        if (!strncmp(r, d, l) && (!r[l] || r[l] == '/'))
            return 1;
    }
    return 0;
}
int fsx_remove(const char *p) {
    int i, x;
    const char *r;
    if (fsx_protected(p))
        return VE_DENIED;
    int k = split(p, &i, &r);
    if (k == 0)
        x = fs_ok() ? vfs_remove(p) : VE_NOFS;
    else if (ro(k, i))
        return VE_DENIED;
    else {
        x = open_(i);
        if (!x)
            x = dr[i].vio  ? VIO(&dr[i], vfs_remove(r))
                : dr[i].ex ? exf_remove(&dr[i].x, r)
                           : fat_remove(&dr[i].v, r);
    }
    fsx_gen++;
    return x;
}
/* A folder of a VioFS drive: collected first, handed on with the system's VioFS in use again,
 * since the callback may use it */
typedef struct {
    vfs_ent *e;
    int n, cap;
} vl_t;
static int vl_add(const vfs_ent *e, void *p) {
    vl_t *l = p;
    if (l->n == l->cap) {
        int c = l->cap ? l->cap * 2 : 32;
        vfs_ent *m = kmalloc((size_t)c * sizeof *m);
        if (!m)
            return 1;
        if (l->n)
            memcpy(m, l->e, (size_t)l->n * sizeof *m);
        kfree(l->e);
        l->e = m;
        l->cap = c;
    }
    l->e[l->n++] = *e;
    return 0;
}
static int vio_list(drv_t *x, const char *r, int (*cb)(const vfs_ent *, void *), void *a) {
    vl_t l = {0, 0, 0};
    int v = VIO(x, vfs_list(r, vl_add, &l));
    for (int k = 0; !v && k < l.n; k++)
        if (cb(&l.e[k], a))
            break;
    kfree(l.e);
    return v;
}
typedef struct {
    int (*cb)(const vfs_ent *, void *);
    void *a;
} rc_t;
static int rootcb(const vfs_ent *e, void *x) {
    rc_t *c = x;
    return strcmp(e->name, "drives") ? c->cb(e, c->a) : 0;
}
/* Names from a stick or a disc come from outside: one with "/", a control character, "." or ".."
 * could make a path mean something else, so such entries are not shown at all */
typedef struct {
    int (*cb)(const vfs_ent *, void *);
    void *a;
} safe_t;
static int safe_cb(const vfs_ent *e, void *x) {
    safe_t *s = x;
    const char *n = e->name;
    if (!n[0] || !strcmp(n, ".") || !strcmp(n, ".."))
        return 0;
    for (; *n; n++)
        if (*n == '/' || (u8)*n < 32 || *n == 127)
            return 0;
    return s->cb(e, s->a);
}
int fsx_list(const char *p, int (*cb_)(const vfs_ent *, void *), void *a_) {
    int i;
    const char *r;
    int k = split(p, &i, &r);
    static vfs_ent e;
    safe_t sf = {cb_, a_};
    int (*cb)(const vfs_ent *, void *) = cb_;
    void *a = a_;
    if (k == 2)
        cb = safe_cb, a = &sf;
    if (k == 1) {
        for (int n = 0; n < MAXD; n++)
            if (dr[n].d) {
                memset(&e, 0, sizeof e);
                dname(n, e.name, 8);
                e.dir = 1;
                if (cb(&e, a))
                    break;
            }
        return 0;
    }
    if (k == 2) {
        int o = open_(i);
        if (!o && dr[i].vio)
            return vio_list(&dr[i], r, cb, a);
        return o           ? o
               : dr[i].cda ? cda_list(dr[i].d->audio, r, cb, a)
               : dr[i].iso ? iso_list(&dr[i].c, r, cb, a)
               : dr[i].ex  ? exf_list(&dr[i].x, r, cb, a)
                           : fat_list(&dr[i].v, r, cb, a);
    }
    if (!strcmp(p, "/")) {
        rc_t c = {cb, a};
        if (fs_ok()) {
            int x = vfs_list(p, rootcb, &c);
            if (x < 0)
                return x;
        }
        memset(&e, 0, sizeof e);
        strlcpy_(e.name, "drives", 8);
        e.dir = 1;
        cb(&e, a);
        return 0;
    }
    return fs_ok() ? vfs_list(p, cb, a) : VE_NOFS;
}
int fsx_rmtree(const char *p) {
    if (fsx_protected(p))
        return VE_DENIED;
    vfs_ent e;
    int r = fsx_stat(p, &e);
    if (r)
        return r;
    if (e.dir) {
        fs_item *it;
        int n = fs_load(p, &it);
        if (n < 0) {
            kfree(it);
            return VE_IO;
        }
        char *c = kmalloc(VFS_PATH + 260);
        if (!c) {
            kfree(it);
            return VE_NOSPC;
        }
        for (int i = 0; i < n; i++) {
            ksnprintf(c, VFS_PATH + 260, "%s/%s", p, it[i].name);
            r = fsx_rmtree(c);
            if (r) {
                kfree(c);
                kfree(it);
                return r;
            }
        }
        kfree(c);
        kfree(it);
    }
    return fsx_remove(p);
}
static int under(const char *a, const char *b) {
    size_t l = strlen(a);
    return strlen(b) >= l && !memcmp(a, b, l) && (!b[l] || b[l] == '/');
}
#define CPART (1u << 20)
int fsx_copy(const char *a, const char *b) {
    if (under(a, b))
        return VE_INVAL;
    if (fsx_protected(a) || fsx_protected(b))
        return VE_DENIED;
    vfs_ent e;
    int r = fsx_stat(a, &e);
    if (r)
        return r;
    if (e.dir) {
        r = fsx_mkdir(b, fs_now());
        if (r && r != VE_EXIST)
            return r;
        fs_item *it;
        int n = fs_load(a, &it);
        if (n < 0) {
            kfree(it);
            return VE_IO;
        }
        char *x = kmalloc(2 * (VFS_PATH + 260));
        if (!x) {
            kfree(it);
            return VE_NOSPC;
        }
        char *y = x + VFS_PATH + 260;
        r = 0;
        for (int i = 0; i < n && !r; i++) {
            ksnprintf(x, VFS_PATH + 260, "%s/%s", a, it[i].name);
            ksnprintf(y, VFS_PATH + 260, "%s/%s", b, it[i].name);
            if (strlen(x) >= VFS_PATH || strlen(y) >= VFS_PATH)
                r = VE_INVAL;
            else
                r = fsx_copy(x, y);
        }
        kfree(x);
        kfree(it);
        return r;
    }
    /* in parts of 1 MB: any size fits, however little memory there is */
    u64 sz = e.size, part = sz < CPART ? sz : CPART, o = 0;
    char *m = kmalloc(part + 1);
    if (!m)
        return VE_NOSPC;
    u32 now = fs_now();
    do {
        u64 want = sz - o < part ? sz - o : part;
        int64_t n = want ? fsx_read_at(a, m, o, want) : 0;
        if (n < 0 || (u64)n != want) {
            r = n < 0 ? (int)n : VE_IO;
            break;
        }
        r = o ? fsx_append(b, m, (u64)n, now) : fsx_write(b, m, (u64)n, now);
        o += (u64)n;
    } while (!r && o < sz);
    kfree(m);
    if (r && o)
        fsx_remove(b); /* no half copies */
    return r;
}
int fsx_rename(const char *a, const char *b) {
    int i = -1, j = -1;
    const char *r, *s;
    if (fsx_protected(a) || fsx_protected(b))
        return VE_DENIED;
    int k = split(a, &i, &r), l = split(b, &j, &s);
    int x;
    if (ro(k, i) || ro(l, j))
        return VE_DENIED;
    if (k == 0 && l == 0)
        x = fs_ok() ? vfs_rename(a, b) : VE_NOFS;
    else if (k == 2 && l == 2 && i == j) {
        x = open_(i);
        if (!x)
            x = dr[i].vio  ? VIO(&dr[i], vfs_rename(r, s))
                : dr[i].ex ? exf_rename(&dr[i].x, r, s)
                           : fat_rename(&dr[i].v, r, s);
    } else {
        if (under(a, b))
            return VE_INVAL;
        vfs_ent e;
        x = fsx_stat(b, &e);
        if (!x)
            return VE_EXIST;
        if (x != VE_NOENT)
            return x;
        x = fsx_copy(a, b);
        if (!x)
            x = fsx_rmtree(a);
    }
    fsx_gen++;
    return x;
}
int fsx_quiet(const char *p) {
    int i;
    const char *r;
    if (split(p, &i, &r) != 2)
        return 1;
    return i >= 0 && i < MAXD && dr[i].d && !dr[i].d->gone && dr[i].allowed && dr[i].st >= 0;
}
int fsx_first(char *o, int n) {
    for (int i = 0; i < NUSB; i++) /* only a stick: a CD cannot take files */
        if (dr[i].d) {
            ksnprintf(o, n, "/drives/usb%d", i + 1);
            return 1;
        }
    return 0;
}
const char *fsx_home(void) {
    static char b[24];
    if (fs_ok())
        return "/home";
    if (fsx_first(b, 24))
        return b;
    return "/drives";
}
void fsx_info(const char *name, char *o, int n) {
    o[0] = 0;
    char p[32];
    int i;
    const char *r;
    ksnprintf(p, 32, "/drives/%s", name);
    if (split(p, &i, &r) == 2 && i >= 0 && dr[i].d)
        desc(&dr[i], o, n);
}
/* Formatting: the caller has asked the user. Only USB drives in /drives, never the drive Violyx
 * runs from. */
static blkdev *fdev;
static int f_rd(uint64_t s, void *b) {
    return fdev && !fdev->gone ? fdev->rd(fdev, s, b) : -1;
}
static int f_wr(uint64_t s, const void *b) {
    return fdev && !fdev->gone ? fdev->wr(fdev, s, b) : -1;
}
static int f_wrn(uint64_t s, uint32_t n, const void *b) {
    return fdev && !fdev->gone ? fdev->wrn(fdev, s, n, b) : -1;
}
static int f_fl(void) {
    return fdev && !fdev->gone ? fdev->fl(fdev) : -1;
}
static int drv_index(const char *name) {
    char p[VFS_PATH];
    int i;
    const char *r;
    ksnprintf(p, VFS_PATH, "/drives/%s", name[0] == '/' ? name + 8 : name);
    if (split(p, &i, &r) != 2 || i < 0 || i >= MAXD || !dr[i].d || dr[i].d->gone)
        return -1;
    return i;
}
int fsx_can_format(const char *name) {
    int i = drv_index(name);
    if (i < 0)
        return VE_NOENT;
    blkdev *d = dr[i].d;
    if (!d->usb || d->cd || d == fs_device() || boot_drive(d))
        return VE_DENIED;
    return 0;
}
int fsx_format(const char *name, int exfat, const char *label, void (*prog)(u64, u64)) {
    int r = fsx_can_format(name);
    if (r)
        return r;
    int i = drv_index(name);
    fdev = dr[i].d;
    vfs_dev v = {f_rd, f_wr, f_fl, 0, fdev->sectors, 0, fdev->wrn ? f_wrn : 0};
    r = exfat ? fmt_exfat(&v, label, (u32)(ticks * 2654435761u) ^ 0x56494F4C, prog)
              : fmt_fat32(&v, label, (u32)(ticks * 2654435761u) ^ 0x56494F4C, prog);
    fdev = 0;
    dr[i].allowed = 1; /* formatted with consent: the drive may be used right away */
    dr[i].st = 0;
    fsx_gen++;
    return r;
}
const char *fsx_type(const char *name) {
    int i = drv_index(name);
    if (i < 0 || !dr[i].allowed || dr[i].st != 1)
        return 0;
    return dr[i].cda   ? "Audio-CD"
           : dr[i].iso ? "ISO 9660"
           : dr[i].vio ? "VioFS"
           : dr[i].ex  ? "exFAT"
                       : "FAT32";
}
int fsx_eject(const char *name) {
    char p[VFS_PATH];
    int i;
    const char *r;
    ksnprintf(p, VFS_PATH, "/drives/%s", name[0] == '/' ? name + 8 : name);
    if (split(p, &i, &r) != 2 || i < 0 || i >= MAXD || !dr[i].d)
        return VE_NOENT;
    if (dr[i].allowed && !dr[i].d->gone)
        dr[i].d->fl(dr[i].d);
    dr[i].allowed = i >= DISK0 && dr[i].vio; /* Violyx's own partition: no question next time */
    dr[i].st = 0;
    fsx_gen++;
    if (dr[i].d->cd && dr[i].d->eject && !dr[i].d->gone) /* a CD drive opens its tray */
        dr[i].d->eject(dr[i].d);
    return 0;
}
