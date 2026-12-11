/* Host test for kernel/resize.c and the partition formatters (kernel/format.c), on image files that
 * hold one partition: gcc -g -fsanitize=address,undefined -DHOST -Ibuild -Ikernel
 * tools/resizetest.c kernel/resize.c kernel/format.c kernel/exfat.c kernel/viofs.c kernel/vfsname.c
 * -o resizetest. tools/resizetest.sh runs it against the checkers of Linux (fsck.fat, fsck.exfat,
 * ntfs-3g).
 *   resizetest info IMG                 kind, label, usage and the limits
 *   resizetest resize IMG FS SECTORS    FS: fat32, exfat, ntfs, viofs
 *   resizetest fmt IMG fat32|exfat|viofs [LABEL]
 *   resizetest fill exfat|viofs IMG SEED N   writes N files in folders, deletes every third
 *   resizetest list exfat|viofs IMG          every file with a checksum
 *   resizetest fuzz IMG SEED ITER        damaged copies in memory: measured and resized, must
 *                                        never crash (ZONE, ZOFF: where the damage goes) */
#include "resize.h"
#include "format.h"
#include "exfat.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
static FILE *f;
static long long ns;
static int r_(uint64_t s, void *b) {
    if ((long long)s >= ns)
        return -1;
    fseeko(f, (off_t)s * 512, 0);
    return fread(b, 1, 512, f) == 512 ? 0 : -1;
}
static long cut = -1; /* CUT=n: the power fails after n written sectors */
static int w_(uint64_t s, const void *b) {
    if ((long long)s >= ns || cut == 0)
        return -1;
    if (cut > 0)
        cut--;
    fseeko(f, (off_t)s * 512, 0);
    return fwrite(b, 1, 512, f) == 512 ? 0 : -1;
}
static int rn_(uint64_t s, uint32_t n, void *b) {
    for (uint32_t i = 0; i < n; i++)
        if (r_(s + i, (char *)b + i * 512))
            return -1;
    return 0;
}
static int wn_(uint64_t s, uint32_t n, const void *b) {
    for (uint32_t i = 0; i < n; i++)
        if (w_(s + i, (const char *)b + i * 512))
            return -1;
    return 0;
}
static int f_(void) {
    return fflush(f) ? -1 : 0;
}
static vfs_dev dev(const char *p) {
    f = fopen(p, "r+b");
    if (!f) {
        perror(p);
        exit(2);
    }
    fseeko(f, 0, 2);
    ns = ftello(f) / 512;
    vfs_dev d = {r_, w_, f_, 0, (uint64_t)ns, 0, 0};
    if (getenv("MULTI")) {
        d.rdn = rn_;
        d.wrn = wn_;
    }
    return d;
}
static int kind(const char *s) {
    return !strcmp(s, "fat32") ? FS_FAT32
           : !strcmp(s, "exfat") ? FS_EXFAT
           : !strcmp(s, "ntfs")  ? FS_NTFS
           : !strcmp(s, "viofs") ? FS_VIOFS
                                 : -1;
}
static void prog(uint64_t a, uint64_t b) {
    (void)a;
    (void)b;
}
/* ---------- filling and listing through the drivers of Violyx ---------- */
static exfvol xv;
static int isx;
static unsigned rnd = 1;
static unsigned rr(void) {
    rnd = rnd * 1103515245 + 12345;
    return rnd >> 8;
}
static int mk(const char *p) {
    return isx ? exf_mkdir(&xv, p, 0) : vfs_mkdir(p, 0);
}
static int put(const char *p, const void *b, uint64_t n) {
    return isx ? exf_write(&xv, p, b, n, 0) : vfs_write(p, b, n, 0);
}
static int rm(const char *p) {
    return isx ? exf_remove(&xv, p) : vfs_remove(p);
}
static uint32_t sum(const unsigned char *b, uint64_t n) {
    uint32_t h = 2166136261u;
    for (uint64_t i = 0; i < n; i++)
        h = (h ^ b[i]) * 16777619u;
    return h;
}
typedef struct {
    int n;
    char name[256][256];
    int dir[256];
} lctx;
static unsigned char big[8 << 20];
static int lcb(const vfs_ent *e, void *a) {
    lctx *c = a;
    if (c->n < 256) {
        strcpy(c->name[c->n], e->name);
        c->dir[c->n++] = e->dir;
    }
    return 0;
}
/* the drivers keep state while listing: the folder first, then into its subfolders */
static void walk(const char *path) {
    lctx *c = calloc(1, sizeof *c);
    int r = isx ? exf_list(&xv, path, lcb, c) : vfs_list(path, lcb, c);
    if (r < 0)
        printf("LISTERR %s %d\n", path, r);
    for (int i = 0; i < c->n; i++) {
        char p[600];
        snprintf(p, sizeof p, "%s/%s", strcmp(path, "/") ? path : "", c->name[i]);
        if (c->dir[i]) {
            printf("D %s\n", p);
            walk(p);
        } else {
            int64_t n = isx ? exf_read(&xv, p, big, sizeof big) : vfs_read(p, big, sizeof big);
            if (n < 0)
                printf("READERR %s %lld\n", p, (long long)n);
            else
                printf("F %s %lld %08x\n", p, (long long)n, sum(big, (uint64_t)n));
        }
    }
    free(c);
}
/* ---------- damaged images: resizetest fuzz IMG SEED ITER ----------
 * The image is held in memory; every round changes bytes in its first MiBs and at random places,
 * then measures it and resizes it. Nothing may crash or hang (ASan, UBSan, alarm). */
static unsigned char *mem, *orig;
static int mr_(uint64_t s, void *b) {
    if ((long long)s >= ns)
        return -1;
    memcpy(b, mem + s * 512, 512);
    return 0;
}
static int mw_(uint64_t s, const void *b) {
    if ((long long)s >= ns)
        return -1;
    memcpy(mem + s * 512, b, 512);
    return 0;
}
static int mrn_(uint64_t s, uint32_t n, void *b) {
    if ((long long)(s + n) > ns)
        return -1;
    memcpy(b, mem + s * 512, (size_t)n * 512);
    return 0;
}
static int mwn_(uint64_t s, uint32_t n, const void *b) {
    if ((long long)(s + n) > ns)
        return -1;
    memcpy(mem + s * 512, b, (size_t)n * 512);
    return 0;
}
static int fuzz(const char *img, unsigned seed, int iters) {
    vfs_dev d0 = dev(img);
    size_t sz = (size_t)ns * 512;
    mem = malloc(sz);
    orig = malloc(sz);
    fseeko(f, 0, 0);
    if (fread(orig, 1, sz, f) != sz)
        return 2;
    (void)d0;
    rnd = seed;
    int ok = 0, resized = 0;
    for (int it = 0; it < iters; it++) {
        memcpy(mem, orig, sz);
        int n = 1 + (int)(rr() % 40);
        size_t zone = getenv("ZONE") ? (size_t)atol(getenv("ZONE")) : (4u << 20);
        if (zone > sz)
            zone = sz;
        for (int k = 0; k < n; k++) {
            size_t zoff = getenv("ZOFF") ? (size_t)atol(getenv("ZOFF")) : 0;
            size_t at = rr() % 4 == 0 ? (size_t)rr() * 251 % sz : (zoff + (size_t)(rr() % zone)) % sz;
            int how = (int)(rr() % 4);
            if (how == 0)
                mem[at] = (unsigned char)rr();
            else if (how == 1)
                mem[at] ^= (unsigned char)(1 << (rr() % 8));
            else if (how == 2 && at + 4 <= sz)
                memset(mem + at, 0xFF, 4);
            else if (at + 4 <= sz)
                memset(mem + at, 0, 4);
        }
        vfs_dev d = {mr_, mw_, f_, 0, (uint64_t)ns, rr() % 2 ? mrn_ : 0, rr() % 2 ? mwn_ : 0};
        fsinfo o;
        alarm(20);
        if (fs_measure(&d, &o))
            continue;
        ok++;
        if ((o.fs == FS_FAT32 || o.fs == FS_EXFAT || o.fs == FS_NTFS || o.fs == FS_VIOFS) &&
            !o.why && o.min && o.min < d.sectors) {
            uint64_t to = o.min + rr() % (d.sectors - o.min);
            if (!fs_resize(&d, o.fs, to, prog))
                resized++;
        }
        if (rr() % 3 == 0) /* expanding with a damaged file system: also only safely refused */
            fs_resize(&d, o.fs, d.sectors, prog);
        alarm(0);
    }
    printf("fuzz %s: %d measured, %d resized, no crash\n", img, ok, resized);
    return 0;
}
int main(int ac, char **av) {
    if (ac < 3)
        return 2;
    if (!strcmp(av[1], "fuzz") && ac >= 5)
        return fuzz(av[2], (unsigned)atoi(av[3]), atoi(av[4]));
    if (!strcmp(av[1], "info")) {
        vfs_dev d = dev(av[2]);
        fsinfo o;
        int r = fs_measure(&d, &o);
        printf("r=%d fs=%s label=\"%s\" used=%llu min=%llu growmax=%llu why=%d whyg=%d\n", r,
               fs_kind_name(o.fs), o.label, o.has_used ? (unsigned long long)o.used : 0ull,
               (unsigned long long)o.min, (unsigned long long)o.growmax, o.why, o.whyg);
        return r != 0;
    }
    if (!strcmp(av[1], "resize") && ac >= 5) {
        vfs_dev d = dev(av[2]);
        if (getenv("CUT"))
            cut = atol(getenv("CUT"));
        int r = fs_resize(&d, kind(av[3]), strtoull(av[4], 0, 0), prog);
        printf("resize: %d\n", r);
        return r != 0;
    }
    if (!strcmp(av[1], "fmt") && ac >= 4) {
        vfs_dev d = dev(av[2]);
        const char *l = ac > 4 ? av[4] : "";
        int r = !strcmp(av[3], "fat32")   ? fmtp_fat32(&d, 2048, l, 0x12345678, prog)
                : !strcmp(av[3], "exfat") ? fmtp_exfat(&d, 2048, l, 0x12345678, prog)
                                          : fmtp_viofs(&d, 1700000000, prog);
        printf("fmt: %d\n", r);
        return r != 0;
    }
    if ((!strcmp(av[1], "fill") || !strcmp(av[1], "list")) && ac >= 4) {
        isx = !strcmp(av[2], "exfat");
        vfs_dev d = dev(av[3]);
        d.rdn = rn_;
        d.wrn = wn_;
        int r = isx ? exf_mount(&xv, &d) : vfs_mount(&d);
        if (r) {
            printf("mount: %d\n", r);
            return 1;
        }
        if (!strcmp(av[1], "fill") && ac > 5 && !strcmp(av[5], "rm")) /* fill viofs IMG PATH rm */
            return rm(av[4]) != 0;
        if (!strcmp(av[1], "list")) {
            walk("/");
            return 0;
        }
        rnd = (unsigned)atoi(av[4]);
        int n = ac > 5 ? atoi(av[5]) : 200;
        char p[128];
        long fmb = getenv("FILLER") ? atol(getenv("FILLER")) : 0;
        for (long k = 0; k < fmb; k++) { /* space taken first, given back at the end */
            memset(big, 0x5A, 1 << 20);
            r = !k ? put("/filler", big, 1 << 20) : isx ? exf_append(&xv, "/filler", big, 1 << 20, 0) : vfs_append("/filler", big, 1 << 20, 0);
            if (r) {
                printf("filler: %d\n", r);
                break;
            }
        }
        for (int dd = 0; dd < 6; dd++) {
            snprintf(p, sizeof p, "/d%d", dd);
            mk(p);
            snprintf(p, sizeof p, "/d%d/sub", dd);
            mk(p);
        }
        for (int i = 0; i < n; i++) {
            uint64_t len = rr() % 4 == 0 ? rr() % (3 << 20) : rr() % 20000;
            for (uint64_t k = 0; k < len; k++)
                big[k] = (unsigned char)rr();
            int dd = (int)(rr() % 7);
            if (dd == 6)
                snprintf(p, sizeof p, "/f%d_with_a_long_name.bin", i);
            else
                snprintf(p, sizeof p, "/d%d/%s%d.dat", dd, rr() % 2 ? "sub/" : "", i);
            r = put(p, big, len);
            if (r == VE_NOSPC)
                break;
            if (r)
                printf("write %s: %d\n", p, r);
        }
        for (int i = 0; i < n; i += 3) { /* gaps in front, data stays behind */
            snprintf(p, sizeof p, "/f%d_with_a_long_name.bin", i);
            rm(p);
            for (int dd = 0; dd < 6; dd++) {
                snprintf(p, sizeof p, "/d%d/%d.dat", dd, i);
                rm(p);
                snprintf(p, sizeof p, "/d%d/sub/%d.dat", dd, i);
                rm(p);
            }
        }
        if (fmb)
            rm("/filler");
        fflush(f);
        return 0;
    }
    return 2;
}
