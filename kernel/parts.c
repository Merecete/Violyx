#include "os.h"
#include "resize.h"
#include "format.h"
/* Partitions: the disks with their partitions and file systems. Partitions can be deleted, made,
 * formatted (VioFS, FAT32, exFAT), reduced and expanded. Every change that can lose data needs the
 * word for it typed in: LÖSCHEN, FORMATIEREN, VERKLEINERN, VERGRÖSSERN (DELETE, FORMAT, REDUCE,
 * EXPAND). The partitions Violyx is running from are protected. A disk image (violyx.img) can be
 * written onto a whole disk, a USB stick or an SD card (SCHREIBEN / WRITE), and is read back to
 * check it. The file systems themselves are
 * changed by resize.c and format.c; here the partition tables (GPT and MBR) and the dialogs. */
static u32 crc32(const u8 *p, size_t n) {
    u32 c = ~0u;
    while (n--) {
        c ^= *p++;
        for (int i = 0; i < 8; i++)
            c = (c >> 1) ^ (0xEDB88320u & -(c & 1));
    }
    return ~c;
}
static const u8 T_ESP[16] = {0x28, 0x73, 0x2A, 0xC1, 0x1F, 0xF8, 0xD2, 0x11,
                             0xBA, 0x4B, 0x00, 0xA0, 0xC9, 0x3E, 0xC9, 0x3B};
static const u8 T_MSR[16] = {0x16, 0xE3, 0xC9, 0xE3, 0x5C, 0x0B, 0xB8, 0x4D,
                             0x81, 0x7D, 0xF9, 0x2D, 0xF0, 0x02, 0x15, 0xAE};
static const u8 T_DATA[16] = {0xA2, 0xA0, 0xD0, 0xEB, 0xE5, 0xB9, 0x33, 0x44,
                              0x87, 0xC0, 0x68, 0xB6, 0xB7, 0x26, 0x99, 0xC7};
static const u8 T_WRE[16] = {0xA4, 0xBB, 0x94, 0xDE, 0xD1, 0x06, 0x40, 0x4D,
                             0xA1, 0x6A, 0xBF, 0xD5, 0x01, 0x79, 0xD6, 0xAC};
static const u8 T_LNX[16] = {0xAF, 0x3D, 0xC6, 0x0F, 0x83, 0x84, 0x72, 0x47,
                             0x8E, 0x79, 0x3D, 0x69, 0xD8, 0x47, 0x7D, 0xE4};
static const u8 T_ROOT[16] = {0xE3, 0xBC, 0x68, 0x4F, 0xCD, 0xE8, 0xB1, 0x4D,
                              0x96, 0xE7, 0xFB, 0xCA, 0xF9, 0x84, 0xB7, 0x09};
static const u8 T_HOME[16] = {0xE1, 0xC7, 0x3A, 0x93, 0xB4, 0x2E, 0x13, 0x4F,
                              0xB8, 0x44, 0x0E, 0x14, 0xE2, 0xAE, 0xF9, 0x15};
static const u8 T_SWAP[16] = {0x6D, 0xFD, 0x57, 0x06, 0xAB, 0xA4, 0xC4, 0x43,
                              0x84, 0xE5, 0x09, 0x33, 0xC8, 0x4B, 0x4F, 0x4F};
static const u8 T_LVM[16] = {0x79, 0xD3, 0xD6, 0xE6, 0x07, 0xF5, 0xC2, 0x44,
                             0xA2, 0x3C, 0x23, 0x8F, 0x2A, 0x3D, 0xF9, 0x28};
static const u8 T_BIOS[16] = {0x48, 0x61, 0x68, 0x21, 0x49, 0x64, 0x6F, 0x6E,
                              0x74, 0x4E, 0x65, 0x65, 0x64, 0x45, 0x46, 0x49};
static const u8 T_APFS[16] = {0xEF, 0x57, 0x34, 0x7C, 0x00, 0x00, 0xAA, 0x11,
                              0xAA, 0x11, 0x00, 0x30, 0x65, 0x43, 0xEC, 0xAC};
static const char T_VIO[16] = "VIOLYXFSPARTITN1";
#define AL  2048ull /* partitions start and end on whole MiB */
#define MAXP 160
enum { K_NONE, K_MBR, K_GPT, K_BADGPT, K_WHOLE };
typedef struct {
    u64 a, b;   /* first and last sector */
    int idx;    /* entry in the table, -1 free space */
    u8 gt[16];  /* GPT type */
    u8 mt;      /* MBR type */
    char name[37];
    fsinfo fi;
    int measured;
    int prot;   /* 1 Violyx runs from it, 2 extended (MBR), 3 outside the usable area */
} part_t;
static struct {
    blkdev *d;
    int kind;
    u8 h[512], mbr[512];
    u8 *tb;
    u32 cnt, esz, secs;
    u64 el, first, last, alt;
    int moved; /* the copy of the GPT goes to the end of the drive */
    part_t p[MAXP];
    int np;
} K;

/* ---------- The drive as a vfs_dev for resize.c and format.c ---------- */
static blkdev *cd;
static int t_rd(u64 s, void *b) {
    return cd && !cd->gone ? cd->rd(cd, s, b) : -1;
}
static int t_wr(u64 s, const void *b) {
    return cd && !cd->gone ? cd->wr(cd, s, b) : -1;
}
static int t_rdn(u64 s, u32 n, void *b) {
    return cd && !cd->gone ? cd->rdn(cd, s, n, b) : -1;
}
static int t_wrn(u64 s, u32 n, const void *b) {
    return cd && !cd->gone ? cd->wrn(cd, s, n, b) : -1;
}
static int t_fl(void) {
    return cd && !cd->gone ? cd->fl(cd) : -1;
}
static vfs_dev pdev(u64 a, u64 n) {
    cd = K.d;
    vfs_dev v = {t_rd, t_wr, t_fl, a, n, K.d->rdn ? t_rdn : 0, K.d->wrn ? t_wrn : 0};
    return v;
}

/* ---------- Reading the tables ---------- */
static int isfree(const u8 *e) {
    for (int k = 0; k < 16; k++)
        if (e[k])
            return 0;
    return 1;
}
static u8 *ent(u32 i) {
    return K.tb + (u64)i * K.esz;
}
static void pname(const u8 *e, char *o) {
    int k = 0;
    for (int i = 0; i < 36; i++) {
        u16 c = *(const u16 *)(e + 56 + i * 2);
        if (!c)
            break;
        o[k++] = c >= 32 && c < 127 ? (char)c : '?';
    }
    o[k] = 0;
}
static int gpt_read(void) {
    blkdev *d = K.d;
    if (d->rd(d, 1, K.h) || memcmp(K.h, "EFI PART", 8))
        return -1;
    u32 hs = *(u32 *)(K.h + 12), c = *(u32 *)(K.h + 16);
    if (hs < 92 || hs > 512)
        return -1;
    *(u32 *)(K.h + 16) = 0;
    u32 cc = crc32(K.h, hs);
    *(u32 *)(K.h + 16) = c;
    K.el = *(u64 *)(K.h + 72);
    K.cnt = *(u32 *)(K.h + 80);
    K.esz = *(u32 *)(K.h + 84);
    K.first = *(u64 *)(K.h + 40);
    K.last = *(u64 *)(K.h + 48);
    K.alt = *(u64 *)(K.h + 32);
    if (c != cc || K.esz < 128 || K.esz > 512 || K.esz % 128 || !K.cnt || K.cnt > 1024 ||
        K.first > K.last || K.last >= d->sectors || K.alt >= d->sectors || K.el < 2)
        return -1;
    K.secs = (K.cnt * K.esz + 511) / 512;
    if (K.secs > 256 || K.el + K.secs > K.first || K.alt <= K.last || K.alt - K.last <= K.secs)
        return -1;
    K.tb = kmalloc(K.secs * 512);
    if (!K.tb)
        return -1;
    for (u32 i = 0; i < K.secs; i++)
        if (d->rd(d, K.el + i, K.tb + i * 512))
            return -1;
    if (crc32(K.tb, K.cnt * K.esz) != *(u32 *)(K.h + 88))
        return -1;
    /* the drive is larger than the table knows (an image written to a larger stick): the copy
     * of the table moves to the real end with the next change, the space before it is free */
    u32 res = K.secs < 32 ? 32 : K.secs;
    if (K.alt + 1 < d->sectors && d->sectors - 2 - res > K.last) {
        K.alt = d->sectors - 1;
        K.last = d->sectors - 2 - res;
        *(u64 *)(K.h + 32) = K.alt;
        *(u64 *)(K.h + 48) = K.last;
        K.moved = 1;
    }
    return 0;
}
static int gpt_write(void) {
    blkdev *d = K.d;
    *(u32 *)(K.h + 88) = crc32(K.tb, K.cnt * K.esz);
    u32 hs = *(u32 *)(K.h + 12);
    static u8 b[512];
    u64 bel = K.alt - K.secs;
    if (!d->rd(d, K.alt, b) && !memcmp(b, "EFI PART", 8) && *(u64 *)(b + 72) > K.last &&
        *(u64 *)(b + 72) + K.secs <= K.alt)
        bel = *(u64 *)(b + 72);
    if (bel <= K.last)
        return -1;
    for (u32 i = 0; i < K.secs; i++)
        if (d->wr(d, K.el + i, K.tb + i * 512))
            return -1;
    *(u32 *)(K.h + 16) = 0;
    *(u32 *)(K.h + 16) = crc32(K.h, hs);
    if (d->wr(d, 1, K.h))
        return -1;
    for (u32 i = 0; i < K.secs; i++)
        if (d->wr(d, bel + i, K.tb + i * 512))
            return -1;
    memcpy(b, K.h, 512);
    *(u64 *)(b + 24) = K.alt;
    *(u64 *)(b + 32) = 1;
    *(u64 *)(b + 72) = bel;
    *(u32 *)(b + 16) = 0;
    *(u32 *)(b + 16) = crc32(b, hs);
    if (d->wr(d, K.alt, b))
        return -1;
    if (K.moved && !d->rd(d, 0, b) && b[510] == 0x55 && b[511] == 0xAA) {
        u64 v = d->sectors - 1 > 0xFFFFFFFFu ? 0xFFFFFFFFu : d->sectors - 1;
        for (int i = 0; i < 4; i++) /* the protective MBR covers the whole drive */
            if (b[446 + i * 16 + 4] == 0xEE)
                *(u32 *)(b + 446 + i * 16 + 12) = (u32)v;
        if (d->wr(d, 0, b))
            return -1;
        K.moved = 0;
    }
    return d->fl(d);
}
static int mbr_write(void) {
    return K.d->wr(K.d, 0, K.mbr) || K.d->fl(K.d) ? -1 : 0;
}
/* The partition Violyx runs from (VioFS) and its boot partition */
static int running(u64 a, const u8 *guid) {
    u64 la, ln;
    if (K.d == fs_device() && !fs_part(&la, &ln) && la == a)
        return 1;
    const u8 *bp = boot_drive(K.d) ? boot_part_guid() : 0;
    return guid && bp && !memcmp(guid, bp, 16);
}
static u64 up(u64 a) {
    return (a + AL - 1) / AL * AL;
}
static void addp(u64 a, u64 b, int idx) {
    if (K.np >= MAXP)
        return;
    part_t *p = &K.p[K.np++];
    memset(p, 0, sizeof *p);
    p->a = a;
    p->b = b;
    p->idx = idx;
}
/* The partitions sorted by their start, with the free space between them */
static void layout(u64 first, u64 last, const u64 *as, const u64 *bs, const int *ix, int n) {
    int ord[MAXP];
    for (int i = 0; i < n; i++) {
        int k = i;
        while (k && as[ord[k - 1]] > as[i]) {
            ord[k] = ord[k - 1];
            k--;
        }
        ord[k] = i;
    }
    u64 pos = first;
    for (int j = 0; j <= n; j++) {
        u64 nx = j < n ? as[ord[j]] : last + 1;
        if (nx > up(pos) && nx - up(pos) >= AL)
            addp(up(pos), nx - 1, -1);
        if (j == n)
            break;
        addp(as[ord[j]], bs[ord[j]], ix[ord[j]]);
        if (bs[ord[j]] + 1 > pos)
            pos = bs[ord[j]] + 1;
    }
}
static void busy(const char *t);
/* Kind, label and usage of every partition (reads their allocation tables) */
static void probe_all(void) {
    int shown = 0;
    for (int i = 0; i < K.np; i++) {
        part_t *p = &K.p[i];
        if (p->idx < 0 || p->prot == 2)
            continue;
        if (!shown++)
            busy(TR("Partitionen werden gelesen", "Reading the partitions"));
        vfs_dev v = pdev(p->a, p->b - p->a + 1);
        fs_measure(&v, &p->fi);
        p->measured = 1;
    }
}
static void disk_load(blkdev *d) {
    kfree(K.tb);
    memset(&K, 0, sizeof K);
    K.d = d;
    static u8 s[512];
    if (d->rd(d, 0, K.mbr))
        return;
    if (!gpt_read()) {
        K.kind = K_GPT;
        u64 as[MAXP], bs[MAXP];
        int ix[MAXP], n = 0;
        for (u32 i = 0; i < K.cnt; i++) {
            u8 *e = ent(i);
            if (isfree(e) || *(u64 *)(e + 40) < *(u64 *)(e + 32))
                continue;
            if (n == (MAXP - 2) / 2) { /* more than shown: free space could not be told */
                K.kind = K_BADGPT;
                K.np = 0;
                return;
            }
            as[n] = *(u64 *)(e + 32);
            bs[n] = *(u64 *)(e + 40);
            ix[n++] = (int)i;
        }
        layout(K.first, K.last, as, bs, ix, n);
        u64 pos = K.first;
        for (int i = 0; i < K.np; i++) {
            part_t *p = &K.p[i];
            if (p->idx < 0)
                continue;
            u8 *e = ent((u32)p->idx);
            memcpy(p->gt, e, 16);
            pname(e, p->name);
            if (p->a < K.first || p->b > K.last || p->a < pos)
                p->prot = 3;
            if (running(p->a, e + 16))
                p->prot = 1;
            if (p->b + 1 > pos)
                pos = p->b + 1;
        }
        probe_all();
        return;
    }
    kfree(K.tb);
    K.tb = 0;
    int sig = K.mbr[510] == 0x55 && K.mbr[511] == 0xAA, prot = 0, types = 0;
    for (int i = 0; i < 4; i++) {
        u8 t = K.mbr[446 + i * 16 + 4];
        types += t != 0;
        prot |= t == 0xEE;
    }
    if (sig && prot) {
        K.kind = K_BADGPT;
        return;
    }
    /* a file system over the whole drive, without a table (some sticks) */
    vfs_dev v = pdev(0, d->sectors);
    fsinfo fi;
    fs_probe(&v, &fi);
    if (fi.fs != FS_EMPTY && fi.fs != FS_UNKNOWN && (fi.fs != FS_FAT32 || !types || K.mbr[0] == 0xEB)) {
        if (fi.fs == FS_FAT32 || fi.fs == FS_EXFAT || fi.fs == FS_NTFS || fi.fs == FS_FAT16 ||
            fi.fs == FS_FAT12 ||
            !sig || !types) {
            K.kind = K_WHOLE;
            addp(0, d->sectors - 1, -2);
            K.p[0].fi = fi;
            K.p[0].prot = 3;
            return;
        }
    }
    if (!sig || !types) {
        K.kind = K_NONE;
        return;
    }
    K.kind = K_MBR;
    u64 as[4], bs[4];
    int ix[4], n = 0;
    for (int i = 0; i < 4; i++) {
        u8 *e = K.mbr + 446 + i * 16;
        u32 a = *(u32 *)(e + 8), c = *(u32 *)(e + 12);
        if (!e[4] || !c)
            continue;
        as[n] = a;
        bs[n] = (u64)a + c - 1;
        ix[n++] = i;
    }
    u64 last = d->sectors > 0xFFFFFFFFull ? 0xFFFFFFFEull : d->sectors - 1;
    layout(1, last, as, bs, ix, n);
    u64 pos = 1;
    for (int i = 0; i < K.np; i++) {
        part_t *p = &K.p[i];
        if (p->idx < 0)
            continue;
        p->mt = K.mbr[446 + p->idx * 16 + 4];
        if (p->mt == 0x05 || p->mt == 0x0F || p->mt == 0x85)
            p->prot = 2;
        if (p->b >= d->sectors || p->a < pos)
            p->prot = 3;
        if (running(p->a, 0))
            p->prot = 1;
        if (p->b + 1 > pos)
            pos = p->b + 1;
    }
    (void)s;
    probe_all();
}

/* ---------- Words ---------- */
static void szs(u64 sec, char *o, int n) {
    u64 mb = sec / 2048;
    if (mb >= 100 * 1024)
        ksnprintf(o, n, "%ld GB", (long)(mb / 1024));
    else if (mb >= 1024)
        ksnprintf(o, n, "%ld%s%ld GB", (long)(mb / 1024), TR(",", "."),
                  (long)(mb % 1024 * 10 / 1024));
    else
        ksnprintf(o, n, "%ld MB", (long)mb);
}
static const char *role(part_t *p) {
    if (p->idx == -1)
        return TR("frei", "free");
    if (p->prot == 1)
        return TR("Violyx (läuft gerade)", "Violyx (running now)");
    if (p->prot == 2)
        return TR("erweiterte Partition", "extended partition");
    if (K.kind == K_GPT) {
        if (!memcmp(p->gt, T_ESP, 16))
            return TR("EFI-System", "EFI system");
        if (!memcmp(p->gt, T_MSR, 16))
            return TR("Microsoft reserviert", "Microsoft reserved");
        if (!memcmp(p->gt, T_WRE, 16))
            return TR("Windows-Wiederherstellung", "Windows recovery");
        if (!memcmp(p->gt, T_VIO, 16))
            return "Violyx";
        if (!memcmp(p->gt, T_SWAP, 16))
            return "Linux-Swap";
        if (!memcmp(p->gt, T_LNX, 16) || !memcmp(p->gt, T_ROOT, 16) || !memcmp(p->gt, T_HOME, 16))
            return "Linux";
        if (!memcmp(p->gt, T_LVM, 16))
            return "Linux LVM";
        if (!memcmp(p->gt, T_BIOS, 16))
            return "BIOS boot";
        if (!memcmp(p->gt, T_APFS, 16))
            return "macOS";
        if (!memcmp(p->gt, T_DATA, 16))
            return p->fi.fs == FS_NTFS || p->fi.fs == FS_BITLOCKER ? "Windows" : TR("Daten", "Data");
    }
    if (K.kind == K_MBR) {
        if (p->mt == 0x07 && (p->fi.fs == FS_NTFS || p->fi.fs == FS_BITLOCKER))
            return "Windows";
        if (p->mt == 0x27)
            return TR("Windows-Wiederherstellung", "Windows recovery");
        if (p->mt == 0x83)
            return "Linux";
        if (p->mt == 0x82)
            return "Linux-Swap";
        if (p->mt == 0xEF)
            return TR("EFI-System", "EFI system");
    }
    return TR("Daten", "Data");
}
static const char *fsname(part_t *p) {
    if (p->idx == -1)
        return "";
    if (p->prot == 2)
        return "";
    if (p->fi.fs == FS_EMPTY)
        return TR("leer", "empty");
    if (p->fi.fs == FS_UNKNOWN)
        return TR("unbekannt", "unknown");
    return fs_kind_name(p->fi.fs);
}

/* ---------- Drawing ---------- */
static int sel, top;
static int nd, di; /* disks, the shown one */
static blkdev *dsk(int i) {
    return blk_get(i);
}
static u8 segc(int i) {
    static const u8 c[] = {C_VIOLET, C_NEON, C_ORCH, C_HOT, C_LAV, C_SOFT};
    return c[(unsigned)(i + 60) % 6]; /* -2: a file system without a table */
}
#define PW   76
#define ROWS 10
static void pt_draw(int *ox, int *oy) {
    int x, y, n = K.np, rows = n < ROWS ? n : ROWS;
    if (rows < 1)
        rows = 1;
    dlg_frame(TR("Partitionen", "Partitions"), PW, rows + 14, &x, &y);
    *ox = x;
    *oy = y;
    char t[120], z[16];
    blkdev *d = K.d;
    szs(d->sectors, z, 16);
    const char *kd = K.kind == K_GPT     ? "GPT"
                     : K.kind == K_MBR   ? "MBR"
                     : K.kind == K_WHOLE ? TR("ohne Tabelle", "no table")
                     : K.kind == K_BADGPT ? TR("GPT beschädigt", "GPT damaged")
                                          : TR("leer", "empty");
    char md[31];
    strlcpy_(md, d->model[0] ? d->model : TR("unbekanntes Modell", "unknown model"), 31);
    ksnprintf(t, 120, "%s %s %d/%d   %s   %s   %s   (%s)", nd > 1 ? "\x11" : " ",
              TR("Platte", "Disk"), di + 1, nd, d->name, z, md, kd);
    text(x + 2, y + 2, AT(C_RAISE, C_GLOW), t);
    if (nd > 1)
        put(x + PW - 4, y + 2, 0x10, AT(C_RAISE, C_GLOW));
    /* the bar: every partition as wide as its share of the disk */
    int bw = PW - 6;
    fill(x + 3, y + 3, bw, 1, 0xB0, AT(C_RAISE, C_DIM));
    for (int i = 0; i < n; i++) {
        part_t *p = &K.p[i];
        int a = (int)(p->a * (u64)bw / d->sectors), b = (int)((p->b + 1) * (u64)bw / d->sectors);
        if (b <= a)
            b = a + 1;
        if (b > bw)
            b = bw;
        u8 at = p->idx == -1 ? AT(C_RAISE, i == sel ? C_GLOW : C_DIM) : AT(C_RAISE, segc(p->idx));
        u8 ch = p->idx == -1 ? 0xB0 : i == sel ? 0xDB : 0xB1;
        for (int k = a; k < b; k++)
            put(x + 3 + k, y + 3, ch, at);
    }
    u8 hm = AT(C_RAISE, C_MID);
    text(x + 4, y + 5, hm, TR("Nr", "No"));
    text(x + 12, y + 5, hm, TR("Größe", "Size"));
    text(x + 21, y + 5, hm, TR("Dateisystem", "File system"));
    text(x + 37, y + 5, hm, TR("Belegt", "Used"));
    text(x + 46, y + 5, hm, TR("Bezeichnung", "Name"));
    if (!n) {
        text(x + 4, y + 6,
             AT(C_RAISE, C_LAV),
             K.kind == K_BADGPT ? TR("Die Partitionstabelle ist beschädigt.",
                                     "The partition table is damaged.")
                                : TR("Keine Partitionstabelle: die Platte ist leer.",
                                     "No partition table: the disk is empty."));
    }
    if (sel < top)
        top = sel;
    if (sel >= top + ROWS)
        top = sel - ROWS + 1;
    for (int r = 0; r < rows && top + r < n; r++) {
        int i = top + r;
        part_t *p = &K.p[i];
        char nr[8], u[16] = "", nm[40];
        if (p->idx >= 0)
            ksnprintf(nr, 8, "%d", p->idx + 1);
        else
            strlcpy_(nr, p->idx == -2 ? "-" : "", 8);
        szs(p->b - p->a + 1, z, 16);
        if (p->measured && p->fi.has_used)
            szs(p->fi.used / 512, u, 16);
        const char *lb = p->fi.label[0] ? p->fi.label : p->name;
        if (lb[0] && p->prot != 1 && strlen(role(p)) + strlen(lb) + 3 <= PW - 50)
            ksnprintf(nm, 40, "%s \"%s\"", role(p), lb);
        else
            strlcpy_(nm, role(p), 40);
        u8 a = i == sel                  ? AT(C_SEL, C_GLOW)
               : p->idx == -1 || p->prot ? AT(C_RAISE, C_DIM)
                                         : AT(C_RAISE, C_LAV);
        int ry = y + 6 + r;
        fill(x + 3, ry, PW - 6, 1, ' ', a);
        text(x + 4, ry, a, nr);
        text(x + 17 - (int)strlen(z), ry, a, z); /* sizes right-aligned */
        text(x + 21, ry, a, fsname(p));
        text(x + 43 - (int)strlen(u), ry, a, u);
        nm[PW - 50] = 0;
        text(x + 46, ry, a, nm);
        if (p->idx != -1 && i != sel)
            put(x + 3, y + 6 + r, 0xFE, AT(C_RAISE, segc(p->idx)));
    }
    if (top > 0)
        put(x + PW / 2, y + 5, 0x1E, AT(C_RAISE, C_HOT));
    if (top + ROWS < n)
        put(x + PW / 2, y + 6 + rows, 0x1F, AT(C_RAISE, C_HOT));
    text(x + 3, y + rows + 8, AT(C_RAISE, C_MID),
         TR("\x18\x19 wählen   \x1B\x1A Platte   Enter Aktionen   Esc schließen",
            "\x18\x19 select   \x1B\x1A disk   Enter actions   Esc close"));
    text(x + 3, y + rows + 10, AT(C_RAISE, C_MID),
         TR("Löschen, Formatieren, Größe ändern und Image schreiben fragen",
            "Deleting, formatting, resizing and writing an image ask for"));
    text(x + 3, y + rows + 11, AT(C_RAISE, C_MID),
         TR("nach dem Wort dafür, erst dann wird geschrieben.",
            "the word for it, nothing is written before."));
}

/* ---------- Dialogs ---------- */
static int menu(const char *title, const char **it, const int *ok, int n, const char *note) {
    int s = 0;
    while (s < n - 1 && !ok[s])
        s++;
    int w = 56;
    for (int i = 0; note && i < 2; i++) {
        int l = 0;
        for (const char *c = note; *c; c++)
            l += (*c & 0xC0) != 0x80;
        if (l + 6 > w)
            w = l + 6 > W - 2 ? W - 2 : l + 6;
    }
    for (;;) {
        int x, y;
        dlg_box(title, w, n + 7 + (note ? 1 : 0), &x, &y);
        for (int i = 0; i < n; i++) {
            u8 a = i == s ? AT(C_SEL, C_GLOW) : ok[i] ? AT(C_RAISE, C_LAV) : AT(C_RAISE, C_DIM);
            fill(x + 2, y + 2 + i, w - 4, 1, ' ', a);
            text(x + 3, y + 2 + i, a, it[i]);
        }
        if (note)
            text(x + 3, y + n + 3, AT(C_RAISE, C_MID), note);
        text(x + 3, y + n + 4 + (note ? 1 : 0), AT(C_RAISE, C_MID),
             TR("Enter wählen   Esc zurück", "Enter choose   Esc back"));
        ui_show();
        key_t k = key_wait();
        if (k.key == K_ESC)
            return -1;
        if (k.key == K_UP && s)
            s--;
        else if (k.key == K_DOWN && s < n - 1)
            s++;
        else if (k.key == K_ENTER && ok[s])
            return s;
    }
}
/* The warning in red, details below, then the word: 1 only when it was typed exactly */
static int confirm_word(const char *title, const char *h1, const char *h2, const char *d1,
                        const char *d2, const char *d3, const char *word) {
    char in[24] = "";
    int n = 0;
    for (;;) {
        int x, y, w = 70;
        dlg_box(title, w, 17, &x, &y);
        u8 h = AT(C_HOT, C_VOID);
        fill(x + 2, y + 2, w - 4, 2, ' ', h);
        text(x + 4, y + 2, h, h1);
        if (h2)
            text(x + 4, y + 3, h, h2);
        const char *dl[3] = {d1, d2, d3};
        for (int i = 0; i < 3; i++)
            if (dl[i])
                text(x + 3, y + 5 + i, AT(C_RAISE, C_LAV), dl[i]);
        /* an umlaut can also be typed as OE (a keyboard without Ö) */
        char alt[24];
        int ai = 0, hasu = 0;
        for (int i = 0; word[i] && ai < 22; i++)
            if ((u8)word[i] == 0x99) {
                alt[ai++] = 'O';
                alt[ai++] = 'E';
                hasu = 1;
            } else
                alt[ai++] = word[i];
        alt[ai] = 0;
        char t[100], wu[32]; /* the word for the screen: UTF-8 */
        int wi = 0;
        for (int i = 0; word[i] && wi < 29; i++)
            if ((u8)word[i] == 0x99) {
                wu[wi++] = (char)0xC3;
                wu[wi++] = (char)0x96;
            } else
                wu[wi++] = word[i];
        wu[wi] = 0;
        if (hasu)
            ksnprintf(t, 100, "Zum Bestätigen %s eintippen (oder %s):", wu, alt);
        else
            ksnprintf(t, 100, TR("Zum Bestätigen %s eintippen:", "Type %s to confirm:"), wu);
        text(x + 3, y + 10, AT(C_RAISE, C_GLOW), t);
        fill(x + 3, y + 12, 30, 1, ' ', AT(C_VOID, C_GLOW));
        for (int i = 0; i < n; i++)
            put(x + 3 + i, y + 12, (u8)in[i], AT(C_VOID, C_GLOW));
        put(x + 3 + n, y + 12, '_', AT(C_VOID, C_HOT));
        text(x + 3, y + 14, AT(C_RAISE, C_MID),
             TR("Enter bestätigen   Esc abbrechen", "Enter confirm   Esc cancel"));
        ui_show();
        key_t k = key_wait();
        if (k.key == K_ESC)
            return 0;
        if (k.key == K_ENTER) {
            in[n] = 0;
            return !strcmp(in, word) || (hasu && !strcmp(in, alt));
        }
        if (k.key == K_BS && n)
            n--;
        else if (k.key >= 32 && k.key < 256 && n < 22 && !(k.mods & (M_CTRL | M_ALT)))
            in[n++] = (char)k.key;
    }
}
static void cancelled(void) {
    dlg_msg(TR("Partitionen", "Partitions"),
            TR("Abgebrochen. Es wurde nichts verändert.", "Cancelled. Nothing was changed."));
}
static const char *P_T;
static void prog(u64 a, u64 b) {
    int x, y;
    dlg_box(P_T, 60, 8, &x, &y);
    text(x + 3, y + 2, AT(C_RAISE, C_LAV), TR("Bitte warten ...", "Please wait ..."));
    int w = b ? (int)(a * 52 / b) : 0;
    if (w > 52)
        w = 52;
    fill(x + 3, y + 4, 54, 1, 0xB0, AT(C_VOID, C_DIM));
    fill(x + 3, y + 4, w, 1, 0xDB, AT(C_VOID, C_NEON));
    text(x + 3, y + 6, AT(C_RAISE, C_LAV),
         TR("Bitte nicht ausschalten.", "Please do not turn off."));
    ui_show();
}
static void busy(const char *t) {
    P_T = t;
    prog(0, 1);
}
/* A size typed in: "500", "500 MB", "12 GB", "1,5 TB". In sectors, 0 if not readable */
static u64 parse_size(const char *s) {
    u64 v = 0, frac = 0, fd = 1;
    int any = 0, dot = 0;
    while (*s == ' ')
        s++;
    for (; (*s >= '0' && *s <= '9') || *s == ',' || *s == '.'; s++) {
        if (*s == ',' || *s == '.') {
            if (dot)
                return 0;
            dot = 1;
            continue;
        }
        any = 1;
        if (dot) {
            if (fd < 1000) {
                frac = frac * 10 + (u64)(*s - '0');
                fd *= 10;
            }
        } else
            v = v * 10 + (u64)(*s - '0');
        if (v > (1ull << 32))
            return 0;
    }
    if (!any)
        return 0;
    while (*s == ' ')
        s++;
    u64 mul = 2048; /* MB */
    if (*s == 'g' || *s == 'G')
        mul = 2048ull * 1024;
    else if (*s == 't' || *s == 'T')
        mul = 2048ull * 1024 * 1024;
    else if (*s && *s != 'm' && *s != 'M')
        return 0;
    return v * mul + frac * mul / fd;
}
/* Asks for a size between lo and hi (sectors), suggests def; rounded down to whole MiB */
static u64 ask_size(const char *title, u64 lo, u64 hi, u64 def) {
    char a[16], b[16], q[160], in[24];
    szs(lo, a, 16);
    szs(hi, b, 16);
    ksnprintf(q, 160, TR("Neue Größe (%s bis %s, z. B. 500 MB oder 20 GB):",
                         "New size (%s to %s, e.g. 500 MB or 20 GB):"),
              a, b);
    szs(def, in, 24);
    char was[24];
    strlcpy_(was, in, 24);
    dlg_fresh = 1;
    if (!dlg_input(title, q, in, 24))
        return 0;
    /* the suggestion taken as it is: exactly that, not the rounded figure */
    u64 n = !strcmp(in, was) ? def : parse_size(in) / AL * AL;
    if (!n || n < lo || n > hi) {
        char t[200];
        ksnprintf(t, 200, TR("\"%s\" passt nicht: möglich sind %s bis %s.",
                             "\"%s\" does not fit: %s to %s are possible."),
                  in, a, b);
        dlg_msg(title, t);
        return 0;
    }
    return n;
}
static void result(const char *t, int r, const char *ok) {
    dlg_msg(t, !r            ? ok
               : r == VE_NOSPC ? TR("Nicht genug Platz oder Arbeitsspeicher dafür.",
                                    "Not enough space or memory for it.")
               : r == VE_DENIED
                   ? TR("Das Dateisystem ist nicht sauber geschlossen worden.",
                        "The file system was not closed cleanly.")
               : r == VE_INVAL ? TR("Das Dateisystem hat eine Form, die Violyx nicht sicher ändern kann. "
                                    "Es wurde nichts verändert.",
                                    "The file system has a form Violyx cannot change safely. "
                                    "Nothing was changed.")
                               : TR("Schreib- oder Lesefehler! Bitte die Platte prüfen.",
                                    "Write or read error! Please check the disk."));
}
static const char *why_txt(int w) {
    switch (w) {
    case RZ_KIND:
        return TR("geht mit diesem Dateisystem nicht", "not possible with this file system");
    case RZ_DIRTY:
        return TR("nicht sauber heruntergefahren: Windows ganz herunterfahren",
                  "not shut down cleanly: shut Windows down completely");
    case RZ_HIBER:
        return TR("Windows-Schnellstart aktiv: Windows ganz herunterfahren",
                  "Windows fast startup is on: shut Windows down completely");
    case RZ_BAD:
        return TR("defekte Bereiche eingetragen", "bad clusters are recorded");
    case RZ_MEM:
        return TR("zu wenig Arbeitsspeicher", "not enough memory");
    case RZ_IO:
        return TR("Lesefehler", "read error");
    case RZ_FULL:
        return TR("zu voll", "too full");
    case RZ_LIMIT:
        return TR("Dateisystem ist schon am Limit", "file system is at its limit");
    default:
        return TR("unbekannte Form, wird nicht verändert", "unknown form, left unchanged");
    }
}
static int measure(part_t *p) {
    if (p->measured)
        return 0;
    busy(TR("Partition wird untersucht", "Examining the partition"));
    vfs_dev v = pdev(p->a, p->b - p->a + 1);
    int r = fs_measure(&v, &p->fi);
    p->measured = 1;
    return r;
}

/* ---------- Changes ---------- */
static void newguid(u8 *g) {
    for (int i = 0; i < 16; i += 4) {
        u32 r = net_rand() ^ (u32)(ticks * 2654435761u) ^ (u32)(i * 0x9E3779B9u);
        memcpy(g + i, &r, 4);
    }
    g[7] = (g[7] & 0x0F) | 0x40;
    g[8] = (g[8] & 0x3F) | 0x80;
}
static void setname(u8 *e, const char *nm) {
    memset(e + 56, 0, 72);
    for (int i = 0; nm[i] && i < 36; i++)
        *(u16 *)(e + 56 + i * 2) = (u8)nm[i];
}
static void before_write(void) {
    drives_reset(); /* nothing of this disk stays open under /drives */
}
/* Writes the table after a change of one entry; 0 ok */
static int table_write(void) {
    return K.kind == K_GPT ? gpt_write() : mbr_write();
}
static void set_end(part_t *p, u64 b) {
    if (K.kind == K_GPT)
        *(u64 *)(ent((u32)p->idx) + 40) = b;
    else
        *(u32 *)(K.mbr + 446 + p->idx * 16 + 12) = (u32)(b - p->a + 1);
}
/* Formats the area of p; sets its type. fs: 0 VioFS, 1 FAT32, 2 exFAT */
static int do_format(part_t *p, int fs, const char *label) {
    vfs_dev v = pdev(p->a, p->b - p->a + 1);
    u32 ser = net_rand() ^ (u32)ticks;
    int r = fs == 0   ? fmtp_viofs(&v, fs_now(), prog)
            : fs == 1 ? fmtp_fat32(&v, p->a, label, ser, prog)
                      : fmtp_exfat(&v, p->a, label, ser, prog);
    if (r)
        return r;
    if (K.kind == K_GPT) {
        u8 *e = ent((u32)p->idx);
        if (!(fs == 1 && !memcmp(e, T_ESP, 16))) /* an EFI partition stays one */
            memcpy(e, fs == 0 ? (const u8 *)T_VIO : T_DATA, 16);
        if (label && label[0])
            setname(e, label);
        else if (fs == 0)
            setname(e, "VioFS");
    } else
        K.mbr[446 + p->idx * 16 + 4] = fs == 1 ? 0x0C : 0x07;
    return table_write() ? VE_IO : 0;
}
static const char *fs_choice(int *fs, int mbr) {
    const char *it[3] = {TR("VioFS     für Violyx", "VioFS     for Violyx"),
                         TR("FAT32     für alle Systeme, Dateien bis 4 GB",
                            "FAT32     for all systems, files up to 4 GB"),
                         TR("exFAT     für alle Systeme, große Dateien",
                            "exFAT     for all systems, large files")};
    int ok[3] = {!mbr, 1, 1};
    int s = menu(TR("Dateisystem wählen", "Choose a file system"), it, ok, 3,
                 mbr ? TR("VioFS braucht eine GPT-Partitionstabelle.",
                          "VioFS needs a GPT partition table.")
                     : 0);
    *fs = s;
    return s < 0 ? 0 : s == 0 ? "VioFS" : s == 1 ? "FAT32" : "exFAT";
}
static int ask_label(int fs, char *lb) {
    lb[0] = 0;
    if (fs == 0)
        return 1;
    dlg_fresh = 0;
    if (!dlg_input(TR("Bezeichnung", "Label"),
                   TR("Bezeichnung (bis 11 Zeichen, leer lassen geht auch):",
                      "Label (up to 11 letters, may stay empty):"),
                   lb, 12)) {
        if (lb[0])
            return 0;
    }
    return 1;
}
static void act_format(part_t *p) {
    int fs;
    const char *fn = fs_choice(&fs, K.kind == K_MBR);
    if (!fn)
        return;
    char lb[12];
    if (!ask_label(fs, lb))
        return;
    char d1[100], d2[100], z[16];
    szs(p->b - p->a + 1, z, 16);
    ksnprintf(d1, 100, TR("Partition %d, %s, jetzt: %s %s", "Partition %d, %s, now: %s %s"),
              p->idx + 1, z, fsname(p), p->fi.label);
    ksnprintf(d2, 100, TR("Wird zu: %s%s%s", "Becomes: %s%s%s"), fn, lb[0] ? ", " : "", lb);
    const char *d3 = 0;
    if (K.kind == K_GPT && !memcmp(p->gt, T_ESP, 16))
        d3 = TR("Hier liegen Startdateien: andere Systeme starten danach evtl. nicht mehr!",
                "Boot files are here: other systems may no longer start!");
    else if (p->fi.fs == FS_NTFS || p->fi.fs == FS_BITLOCKER)
        d3 = TR("Das ist wahrscheinlich ein Windows-Laufwerk!", "This is probably a Windows drive!");
    if (!confirm_word(TR("Formatieren", "Format"),
                      TR("ALLE DATEN AUF DIESER PARTITION WERDEN GELÖSCHT.",
                         "ALL DATA ON THIS PARTITION WILL BE ERASED."),
                      TR("Die anderen Partitionen bleiben, wie sie sind.",
                         "The other partitions stay as they are."),
                      d1, d2, d3, TR("FORMATIEREN", "FORMAT"))) {
        cancelled();
        return;
    }
    before_write();
    P_T = TR("Formatieren", "Formatting");
    int r = do_format(p, fs, lb);
    result(TR("Formatieren", "Format"), r, TR("Fertig formatiert.", "Formatted."));
}
static void act_delete(part_t *p) {
    char d1[100], z[16];
    szs(p->b - p->a + 1, z, 16);
    ksnprintf(d1, 100, TR("Partition %d, %s, %s, %s", "Partition %d, %s, %s, %s"), p->idx + 1, z,
              fsname(p), role(p));
    const char *d2 = 0;
    if (!memcmp(p->gt, T_ESP, 16) && K.kind == K_GPT)
        d2 = TR("Hier liegen Startdateien: andere Systeme starten danach evtl. nicht mehr!",
                "Boot files are here: other systems may no longer start!");
    else if (p->fi.fs == FS_NTFS || p->fi.fs == FS_BITLOCKER)
        d2 = TR("Das ist wahrscheinlich ein Windows-Laufwerk!", "This is probably a Windows drive!");
    if (!confirm_word(TR("Löschen", "Delete"),
                      TR("DIESE PARTITION WIRD GELÖSCHT.", "THIS PARTITION WILL BE DELETED."),
                      TR("Ihre Daten sind danach nicht mehr erreichbar.",
                         "Its data can no longer be reached."),
                      d1, d2, 0, TR("L\x99SCHEN", "DELETE"))) {
        cancelled();
        return;
    }
    before_write();
    if (K.kind == K_GPT)
        memset(ent((u32)p->idx), 0, K.esz);
    else
        memset(K.mbr + 446 + p->idx * 16, 0, 16);
    int r = table_write() ? VE_IO : 0;
    result(TR("Löschen", "Delete"), r, TR("Die Partition ist gelöscht.", "The partition is deleted."));
}
static void act_new(part_t *p) {
    u64 n = ask_size(TR("Neue Partition", "New partition"), AL * 2, p->b + 1 - p->a,
                     p->b + 1 - p->a);
    if (!n)
        return;
    int fs;
    const char *fn = fs_choice(&fs, K.kind == K_MBR);
    if (!fn)
        return;
    char lb[12];
    if (!ask_label(fs, lb))
        return;
    int ix = -1;
    if (K.kind == K_GPT) {
        for (u32 i = 0; i < K.cnt && ix < 0; i++)
            if (isfree(ent(i)))
                ix = (int)i;
    } else
        for (int i = 0; i < 4 && ix < 0; i++)
            if (!K.mbr[446 + i * 16 + 4])
                ix = i;
    if (ix < 0) {
        dlg_msg(TR("Neue Partition", "New partition"),
                TR("In der Partitionstabelle ist kein Eintrag mehr frei.",
                   "There is no free entry left in the partition table."));
        return;
    }
    char t[200], z[16];
    szs(n, z, 16);
    ksnprintf(t, 200, TR("Neue Partition mit %s, %s%s%s anlegen? Andere Partitionen bleiben, wie sie sind.",
                         "Make a new partition of %s, %s%s%s? Other partitions stay as they are."),
              z, fn, lb[0] ? ", " : "", lb);
    if (!dlg_confirm(TR("Neue Partition", "New partition"), t)) {
        cancelled();
        return;
    }
    before_write();
    part_t q = *p;
    q.idx = ix;
    q.b = p->a + n - 1;
    if (K.kind == K_GPT) {
        u8 *e = ent((u32)ix), g[16];
        memset(e, 0, K.esz);
        newguid(g);
        memcpy(e, T_DATA, 16);
        memcpy(e + 16, g, 16);
        *(u64 *)(e + 32) = q.a;
        *(u64 *)(e + 40) = q.b;
    } else {
        u8 *e = K.mbr + 446 + ix * 16;
        memset(e, 0, 16);
        e[1] = e[5] = 0xFE;
        e[2] = e[3] = e[6] = e[7] = 0xFF;
        e[4] = 0x0C;
        *(u32 *)(e + 8) = (u32)q.a;
        *(u32 *)(e + 12) = (u32)n;
    }
    P_T = TR("Neue Partition", "New partition");
    /* the area first, the entry with it: a half-made partition never appears */
    int r = do_format(&q, fs, lb);
    result(TR("Neue Partition", "New partition"), r,
           TR("Die neue Partition ist fertig.", "The new partition is ready."));
}
static part_t *after(int i) {
    return i + 1 < K.np && K.p[i + 1].idx == -1 && K.p[i + 1].a == up(K.p[i].b + 1) ? &K.p[i + 1]
                                                                                    : 0;
}
static void act_reduce(int i) {
    part_t *p = &K.p[i];
    u64 cur = p->b - p->a + 1;
    if (p->fi.fs == FS_NTFS) {
        if (!dlg_confirm(TR("Windows verkleinern", "Reduce Windows"),
                         TR("Vorher: wichtige Daten sichern, Windows ganz herunterfahren (Schnellstart "
                            "aus) und den BitLocker-Schlüssel bereithalten. Violyx verschiebt nichts: "
                            "Platz gibt es nur hinter den letzten Daten. Windows prüft danach "
                            "vielleicht einmal die Platte. Weiter?",
                            "Before: back up important data, shut Windows down completely (fast "
                            "startup off) and keep the BitLocker key at hand. Violyx moves nothing: "
                            "only the space behind the last data is freed. Windows may check the "
                            "disk once afterwards. Continue?")))
            return;
    }
    u64 n = ask_size(TR("Verkleinern", "Reduce"), p->fi.min, cur - AL, p->fi.min > cur / 2 ? p->fi.min : cur / 2);
    if (!n)
        return;
    char d1[100], d2[100], a[16], b[16];
    szs(cur, a, 16);
    szs(n, b, 16);
    ksnprintf(d1, 100, TR("Partition %d, %s, %s: von %s auf %s", "Partition %d, %s, %s: from %s to %s"),
              p->idx + 1, fsname(p), role(p), a, b);
    szs(cur - n, a, 16);
    ksnprintf(d2, 100, TR("Dahinter werden %s frei.", "%s become free behind it."), a);
    if (!confirm_word(TR("Verkleinern", "Reduce"),
                      TR("DIE PARTITION WIRD VERKLEINERT.", "THE PARTITION WILL BE REDUCED."),
                      p->fi.fs == FS_NTFS
                          ? TR("Frei wird nur der Platz hinter den Daten. Nicht ausschalten!",
                               "Only the space behind the data is freed. Do not turn off!")
                          : TR("Daten am Ende werden nach vorn verschoben. Nicht ausschalten!",
                               "Data at its end moves to the front. Do not turn off!"),
                      d1, d2, 0,
                      TR("VERKLEINERN", "REDUCE"))) {
        cancelled();
        return;
    }
    before_write();
    P_T = TR("Verkleinern", "Reducing");
    prog(0, 1);
    int r = 0;
    if (p->fi.fs != FS_EMPTY) {
        vfs_dev v = pdev(p->a, cur);
        r = fs_resize(&v, p->fi.fs, n, prog);
    }
    if (!r) { /* the file system first, the table after */
        set_end(p, p->a + n - 1);
        r = table_write() ? VE_IO : 0;
    }
    result(TR("Verkleinern", "Reduce"), r,
           p->fi.fs == FS_NTFS
               ? TR("Fertig verkleinert. Windows prüft bei seinem nächsten Start einmal die "
                    "Platte, das ist so gewollt.",
                    "Reduced. Windows checks the disk once at its next start, that is intended.")
               : TR("Fertig verkleinert.", "Reduced."));
}
static void act_expand(int i) {
    part_t *p = &K.p[i], *f = after(i);
    u64 cur = p->b - p->a + 1, room = f ? f->b + 1 - p->a : cur, mx = room;
    int live = p->prot == 1;
    if (p->fi.fs == FS_FAT32 || p->fi.fs == FS_EXFAT)
        mx = p->fi.growmax < mx ? p->fi.growmax : mx;
    if (K.kind == K_MBR && p->a + mx > 0xFFFFFFFFull)
        mx = 0xFFFFFFFFull - p->a;
    u64 n = ask_size(TR("Vergrößern", "Expand"), cur + AL, mx, mx);
    if (!n)
        return;
    char d1[100], a[16], b[16];
    szs(cur, a, 16);
    szs(n, b, 16);
    ksnprintf(d1, 100, TR("Partition %d, %s, %s: von %s auf %s", "Partition %d, %s, %s: from %s to %s"),
              p->idx + 1, fsname(p), role(p), a, b);
    if (!confirm_word(TR("Vergrößern", "Expand"),
                      TR("DIE PARTITION WIRD VERGRÖSSERT.", "THE PARTITION WILL BE EXPANDED."),
                      TR("Sie wächst in den freien Platz dahinter. Nicht ausschalten!",
                         "It grows into the free space behind it. Do not turn off!"),
                      d1,
                      p->fi.fs == FS_VIOFS && !live
                          ? TR("Das Violyx dort nutzt den Platz bei seinem nächsten Start.",
                               "The Violyx there uses the space at its next start.")
                          : 0,
                      0, TR("VERGR\x99SSERN", "EXPAND"))) {
        cancelled();
        return;
    }
    before_write();
    P_T = TR("Vergrößern", "Expanding");
    prog(0, 1);
    /* the table first: the file system grows into a partition that is already there */
    set_end(p, p->a + n - 1);
    int r = table_write() ? VE_IO : 0;
    if (!r && live)
        r = fs_grow_part(n, prog);
    else if (!r && (p->fi.fs == FS_FAT32 || p->fi.fs == FS_EXFAT)) {
        vfs_dev v = pdev(p->a, n);
        r = fs_resize(&v, p->fi.fs, n, prog);
    }
    result(TR("Vergrößern", "Expand"), r, TR("Fertig vergrößert.", "Expanded."));
}
static void act_table(void) {
    const char *t = TR("Neue Partitionstabelle", "New partition table");
    char d1[100], z[16];
    szs(K.d->sectors, z, 16);
    ksnprintf(d1, 100, TR("Platte %s, %s, %s", "Disk %s, %s, %s"), K.d->name, z,
              K.d->model[0] ? K.d->model : TR("unbekanntes Modell", "unknown model"));
    if (!confirm_word(t,
                      TR("ALLE PARTITIONEN DIESER PLATTE WERDEN GELÖSCHT.",
                         "ALL PARTITIONS OF THIS DISK WILL BE DELETED."),
                      TR("Danach ist sie leer, mit einer neuen GPT-Tabelle.",
                         "Then it is empty, with a new GPT table."),
                      d1, 0, 0, TR("L\x99SCHEN", "DELETE"))) {
        cancelled();
        return;
    }
    before_write();
    blkdev *d = K.d;
    u64 tot = d->sectors;
    static u8 z0[512], h[512];
    memset(z0, 0, 512);
    u8 *tb = kmalloc(32 * 512);
    int r = tb ? 0 : VE_NOSPC;
    for (u64 s = 0; !r && s < 34; s++)
        if (d->wr(d, s, z0) || d->wr(d, tot - 1 - s, z0))
            r = VE_IO;
    if (!r) {
        memset(tb, 0, 32 * 512);
        memset(h, 0, 512);
        memcpy(h, "EFI PART", 8);
        *(u32 *)(h + 8) = 0x10000;
        *(u32 *)(h + 12) = 92;
        *(u64 *)(h + 24) = 1;
        *(u64 *)(h + 32) = tot - 1;
        *(u64 *)(h + 40) = AL;
        *(u64 *)(h + 48) = tot - 34;
        newguid(h + 56);
        *(u64 *)(h + 72) = 2;
        *(u32 *)(h + 80) = 128;
        *(u32 *)(h + 84) = 128;
        *(u32 *)(h + 88) = crc32(tb, 128 * 128);
        u8 b[512];
        for (int k = 0; k < 2 && !r; k++) { /* the copy at the end first */
            memcpy(b, h, 512);
            if (!k) {
                *(u64 *)(b + 24) = tot - 1;
                *(u64 *)(b + 32) = 1;
                *(u64 *)(b + 72) = tot - 33;
            }
            *(u32 *)(b + 16) = crc32(b, 92);
            for (int s = 0; s < 32 && !r; s++)
                if (d->wr(d, (k ? 2 : tot - 33) + s, tb + s * 512))
                    r = VE_IO;
            if (!r && d->wr(d, k ? 1 : tot - 1, b))
                r = VE_IO;
        }
        static u8 m[512];
        memset(m, 0, 512);
        u8 *e = m + 446; /* protective MBR */
        e[1] = 0x00;
        e[2] = 0x02;
        e[4] = 0xEE;
        e[5] = e[6] = e[7] = 0xFF;
        *(u32 *)(e + 8) = 1;
        *(u32 *)(e + 12) = tot - 1 > 0xFFFFFFFFu ? 0xFFFFFFFFu : (u32)(tot - 1);
        m[510] = 0x55;
        m[511] = 0xAA;
        if (!r && (d->wr(d, 0, m) || d->fl(d)))
            r = VE_IO;
    }
    kfree(tb);
    result(t, r, TR("Die Platte hat jetzt eine leere GPT-Partitionstabelle.",
                    "The disk now has an empty GPT partition table."));
}
/* An image onto the whole disk: read into memory first (it may lie on a drive that is closed
 * for writing), written, read back and compared. A GPT in it gets its copy at the end of the disk,
 * so that the rest of a bigger stick can be used for partitions. */
blkdev *fsx_blk(const char *p);
static void act_image(void) {
    const char *t = TR("Image schreiben", "Write image");
    blkdev *d = K.d;
    char path[VFS_PATH], m[200], a[16], b[16];
    if (!dlg_pick(TR("Image wählen (z. B. violyx.img)", "Choose the image (e.g. violyx.img)"), path,
                  VFS_PATH))
        return;
    vfs_ent e;
    if (fsx_stat(path, &e) || e.dir || !e.size) {
        dlg_msg(t, TR("Die Datei kann nicht gelesen werden.", "The file cannot be read."));
        return;
    }
    if (fsx_blk(path) == d) {
        dlg_msg(t, TR("Das Image liegt auf genau dieser Platte. Bitte erst woanders hin kopieren.",
                      "The image lies on this very disk. Please copy it somewhere else first."));
        return;
    }
    u64 secs = (e.size + 511) / 512;
    szs(secs < 2048 ? 2048 : secs, a, 16);
    szs(d->sectors, b, 16);
    if (secs > d->sectors) {
        ksnprintf(m, 200, TR("Das Image (%s) ist größer als die Platte (%s).",
                             "The image (%s) is bigger than the disk (%s)."),
                  a, b);
        dlg_msg(t, m);
        return;
    }
    u8 *img = kmalloc(secs * 512);
    if (!img) {
        dlg_msg(t, TR("Zu wenig Arbeitsspeicher für dieses Image.", "Not enough memory for this image."));
        return;
    }
    busy(TR("Image lesen", "Reading the image"));
    memset(img + e.size, 0, secs * 512 - e.size);
    int r = 0;
    for (u64 o = 0; o < e.size && !r; o += 1u << 20) {
        u64 k = e.size - o < (1u << 20) ? e.size - o : 1u << 20;
        if (fsx_read_at(path, img + o, o, k) != (int64_t)k)
            r = VE_IO;
        prog(o + k, e.size);
    }
    if (r) {
        kfree(img);
        dlg_msg(t, TR("Die Datei kann nicht gelesen werden.", "The file cannot be read."));
        return;
    }
    char d1[100], d2[100];
    ksnprintf(d1, 100, TR("Platte %s, %s, %s", "Disk %s, %s, %s"), d->name, b,
              d->model[0] ? d->model : TR("unbekanntes Modell", "unknown model"));
    const char *fn = strrchr(path, '/');
    char nm[52];
    strlcpy_(nm, fn ? fn + 1 : path, sizeof nm); /* shortened for the line */
    ksnprintf(d2, 100, "Image %s, %s", nm, a);
    if (!confirm_word(t,
                      TR("ALLES AUF DIESER PLATTE WIRD ÜBERSCHRIEBEN.",
                         "EVERYTHING ON THIS DISK WILL BE OVERWRITTEN."),
                      TR("Danach enthält sie nur das Image.", "Then it holds only the image."), d1, d2,
                      TR("Danach wird alles zurückgelesen und geprüft.",
                         "Afterwards everything is read back and checked."),
                      TR("SCHREIBEN", "WRITE"))) {
        kfree(img);
        cancelled();
        return;
    }
    before_write();
    const u32 CH = 2048; /* 1 MB at a time */
    busy(t);
    for (u64 s = 0; s < secs && !r; s += CH) {
        u32 n = secs - s < CH ? (u32)(secs - s) : CH;
        if (d->wrn)
            r = d->wrn(d, s, n, img + s * 512) ? VE_IO : 0;
        else
            for (u32 i = 0; i < n && !r; i++)
                r = d->wr(d, s + i, img + (s + i) * 512) ? VE_IO : 0;
        prog(s + n, secs);
    }
    if (!r && d->fl(d))
        r = VE_IO;
    /* read back: every sector as it should be */
    u8 *chk = r ? 0 : kmalloc((u64)CH * 512);
    if (!r && !chk)
        r = VE_NOSPC;
    busy(TR("Image prüfen", "Checking the image"));
    int bad = 0;
    for (u64 s = 0; s < secs && !r && !bad; s += CH) {
        u32 n = secs - s < CH ? (u32)(secs - s) : CH;
        if (d->rdn)
            r = d->rdn(d, s, n, chk) ? VE_IO : 0;
        else
            for (u32 i = 0; i < n && !r; i++)
                r = d->rd(d, s + i, chk + i * 512) ? VE_IO : 0;
        if (!r && memcmp(chk, img + s * 512, (u64)n * 512))
            bad = 1;
        prog(s + n, secs);
    }
    kfree(chk);
    /* the copy of the GPT at the end of the disk */
    int gpt = !r && !bad && secs > 34 && !memcmp(img + 512, "EFI PART", 8) && d->sectors > secs;
    if (gpt) {
        u8 h[512];
        memcpy(h, img + 512, 512);
        u32 hs = *(u32 *)(h + 12), es = *(u32 *)(h + 84), ne = *(u32 *)(h + 80);
        u64 el = *(u64 *)(h + 72), tsec = ((u64)ne * es + 511) / 512, tot = d->sectors;
        if (hs >= 92 && hs <= 512 && el == 2 && es >= 128 && tsec && tsec <= 128 && 2 + tsec <= secs) {
            *(u64 *)(h + 32) = tot - 1;         /* where the copy is */
            *(u64 *)(h + 48) = tot - 2 - tsec;  /* the last usable sector */
            *(u32 *)(h + 16) = 0;
            *(u32 *)(h + 16) = crc32(h, hs);
            u8 c[512];
            memcpy(c, h, 512);
            *(u64 *)(c + 24) = tot - 1;
            *(u64 *)(c + 32) = 1;
            *(u64 *)(c + 72) = tot - 1 - tsec;
            *(u32 *)(c + 16) = 0;
            *(u32 *)(c + 16) = crc32(c, hs);
            for (u64 i = 0; i < tsec && !r; i++)
                r = d->wr(d, tot - 1 - tsec + i, img + (2 + i) * 512) ? VE_IO : 0;
            /* the protective MBR over the whole disk */
            u8 *pm = img;
            if (pm[510] == 0x55 && pm[511] == 0xAA && pm[446 + 4] == 0xEE)
                *(u32 *)(pm + 446 + 12) = tot - 1 > 0xFFFFFFFFu ? 0xFFFFFFFFu : (u32)(tot - 1);
            if (!r && (d->wr(d, tot - 1, c) || d->wr(d, 1, h) || d->wr(d, 0, pm) || d->fl(d)))
                r = VE_IO;
        }
    }
    kfree(img);
    if (bad)
        dlg_msg(t, TR("Beim Prüfen stimmen Daten nicht überein: der Stick oder die Karte ist "
                      "vermutlich defekt.",
                      "The check found different data: the stick or card is probably faulty."));
    else {
        ksnprintf(m, 200, TR("Das Image (%s) ist geschrieben und geprüft. Die Platte kann jetzt "
                             "abgezogen werden.",
                             "The image (%s) is written and checked. The disk can be removed now."),
                  a);
        result(t, r, m);
    }
}
static int has_running(void) {
    for (int i = 0; i < K.np; i++)
        if (K.p[i].prot == 1)
            return 1;
    return 0;
}
static void actions(void) {
    part_t *p = K.np ? &K.p[sel] : 0;
    const char *T = TR("Aktionen", "Actions");
    if (p && p->idx == -1) {
        const char *it[3] = {TR("Neue Partition anlegen ...", "Make a new partition ..."),
                             TR("Neue Partitionstabelle für die ganze Platte ...",
                                "New partition table for the whole disk ..."),
                             TR("Image auf die ganze Platte schreiben ...",
                                "Write an image onto the whole disk ...")};
        int ok[3] = {K.kind == K_GPT || K.kind == K_MBR, !has_running(), !has_running() && !K.d->cd};
        int s = menu(T, it, ok, 3, 0);
        if (s == 0)
            act_new(p);
        else if (s == 1)
            act_table();
        else if (s == 2)
            act_image();
        return;
    }
    if (!p || p->idx == -2 || K.kind == K_BADGPT || K.kind == K_NONE) {
        const char *it[2] = {TR("Neue Partitionstabelle für die ganze Platte ...",
                                "New partition table for the whole disk ..."),
                             TR("Image auf die ganze Platte schreiben ...",
                                "Write an image onto the whole disk ...")};
        int ok[2] = {!has_running(), !has_running() && !K.d->cd};
        int s = menu(T, it, ok, 2, 0);
        if (s == 0)
            act_table();
        else if (s == 1)
            act_image();
        return;
    }
    measure(p);
    int i = sel, live = p->prot == 1, fs = p->fi.fs;
    part_t *f = after(i);
    if (fs == FS_EMPTY) { /* nothing in it: only the entry changes */
        p->fi.why = 0;
        p->fi.min = AL * 2;
    }
    int canred = !p->prot &&
                 (fs == FS_FAT32 || fs == FS_EXFAT || fs == FS_NTFS || fs == FS_VIOFS ||
                  fs == FS_EMPTY) &&
                 !p->fi.why && p->fi.min + AL <= p->b - p->a + 1;
    int canexp = f && (p->prot == 0 || (live && fs == FS_VIOFS)) &&
                 (fs == FS_VIOFS || fs == FS_EMPTY ||
                  ((fs == FS_FAT32 || fs == FS_EXFAT) && !p->fi.whyg &&
                   p->fi.growmax >= p->b - p->a + 1 + AL));
    int canfmt = !p->prot, candel = !p->prot;
    char nt[100] = "";
    if (p->prot == 1)
        strlcpy_(nt, TR("Violyx läuft von hier: nur Vergrößern geht.",
                        "Violyx runs from here: only expanding works."),
                 100);
    else if (p->prot)
        strlcpy_(nt, TR("Geschützt: wird nicht verändert.", "Protected: left unchanged."), 100);
    else if (fs == FS_BITLOCKER)
        strlcpy_(nt, TR("BitLocker: in Windows verkleinern.", "BitLocker: reduce it in Windows."),
                 100);
    else if (!canred && (fs == FS_FAT32 || fs == FS_EXFAT || fs == FS_NTFS || fs == FS_VIOFS))
        ksnprintf(nt, 100, TR("Verkleinern: %s", "Reduce: %s"),
                  p->fi.why ? why_txt(p->fi.why) : why_txt(RZ_FULL));
    else if (!canexp && !f)
        strlcpy_(nt, TR("Vergrößern: dahinter ist kein freier Platz.",
                        "Expand: there is no free space behind it."),
                 100);
    else if (!canexp && fs == FS_NTFS)
        strlcpy_(nt, TR("Vergrößern: unter Windows (Datenträgerverwaltung).",
                        "Expand: in Windows (Disk Management)."),
                 100);
    else if (!canexp)
        ksnprintf(nt, 100, TR("Vergrößern: %s", "Expand: %s"),
                  why_txt(p->fi.whyg ? p->fi.whyg : RZ_KIND));
    if (canred && p->fi.has_used) {
        char a[16];
        szs(p->fi.min, a, 16);
        int l = strlen(nt);
        ksnprintf(nt + l, 100 - l, "%s%s %s", l ? "  " : "", TR("kleinstmöglich:", "smallest:"), a);
    }
    const char *it[6] = {TR("Formatieren ...", "Format ..."), TR("Verkleinern ...", "Reduce ..."),
                         TR("Vergrößern ...", "Expand ..."), TR("Löschen ...", "Delete ..."),
                         TR("Neue Partitionstabelle für die ganze Platte ...",
                            "New partition table for the whole disk ..."),
                         TR("Image auf die ganze Platte schreiben ...",
                            "Write an image onto the whole disk ...")};
    int ok[6] = {canfmt, canred, canexp, candel, !has_running(), !has_running() && !K.d->cd};
    int s = menu(T, it, ok, 6, nt[0] ? nt : 0);
    if (s == 0)
        act_format(p);
    else if (s == 1)
        act_reduce(i);
    else if (s == 2)
        act_expand(i);
    else if (s == 3)
        act_delete(p);
    else if (s == 4)
        act_table();
    else if (s == 5)
        act_image();
}
static void pt_under(void) {
    int x, y;
    if (K.d)
        pt_draw(&x, &y);
}
static void pt_run(void) {
    nd = blk_count();
    if (!nd) {
        dlg_msg(TR("Partitionen", "Partitions"),
                TR("Keine unterstützte Platte gefunden.", "No supported disk found."));
        return;
    }
    if (di >= nd)
        di = 0;
    disk_load(dsk(di));
    sel = top = 0;
    ui_under(pt_under);
    for (;;) {
        if (sel >= K.np)
            sel = K.np ? K.np - 1 : 0;
        ui_render(); /* the partitions are drawn by pt_under, also below every dialog */
        ui_show();
        key_t k = key_wait();
        if (k.key == K_ESC)
            break;
        if (k.key == K_UP && sel)
            sel--;
        else if (k.key == K_DOWN && sel < K.np - 1)
            sel++;
        else if ((k.key == K_LEFT || k.key == K_RIGHT) && nd > 1) {
            di = (di + (k.key == K_LEFT ? nd - 1 : 1)) % nd;
            disk_load(dsk(di));
            sel = top = 0;
        } else if (k.key == K_ENTER) {
            int was = sel;
            actions();
            nd = blk_count();
            if (di >= nd)
                di = 0;
            disk_load(dsk(di)); /* what is on the disk now */
            sel = was;
        }
    }
    ui_under(0);
    kfree(K.tb);
    K.tb = 0;
    K.d = 0;
}
void app_parts(void) {
    usb_hold = 1;
    pt_run();
    usb_hold = 0;
    drives_reset();
}
