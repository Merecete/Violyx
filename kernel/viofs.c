#include "viofs.h"
#ifdef HOST
#include <string.h>
#include <stdlib.h>
#define kmalloc malloc
#define kfree   free
#else
void *kmalloc(size_t);
void kfree(void *);
void *memcpy(void *, const void *, size_t);
void *memset(void *, int, size_t);
size_t strlen(const char *);
int strcmp(const char *, const char *);
int strncmp(const char *, const char *, size_t);
int memcmp(const void *, const void *, size_t);
#endif
/* Crash safety through write order: bitmap and data first, then the inode, finally the directory
 * entry. A power failure can lose blocks but never corrupt data. */
typedef uint32_t u32;
typedef uint64_t u64;
typedef uint8_t u8;
#define BS   4096
#define PB   (BS / 4)
#define NDIR 12
#define DE   256
typedef struct {
    char magic[8];
    u32 ver, blocks, bmap_start, bmap_n, ino_start, ino_n, data_start, ninodes;
} super;
typedef struct {
    u32 type, mtime;
    u64 size;
    u32 d[NDIR];
    u32 ind, dind;
    u8 pad[56];
} inode;
typedef char inode_size_check[sizeof(inode) == 128 ? 1 : -1];
typedef struct {
    u32 ino;
    u8 type, len;
    char name[VFS_NAME];
} dirent;
typedef char dirent_size_check[sizeof(dirent) == 256 ? 1 : -1];
enum {
    T_FREE,
    T_FILE,
    T_DIR
};
#define NC 64
/* Everything of one mounted file system. The system's own is `root`; more VioFS partitions
 * (/drives) get one each, and vfs_use() says which one the calls mean. */
struct vfs_vol {
    struct {
        u32 b;
        int ok;
        u8 d[BS];
    } cache[NC];
    vfs_dev dev;
    super sb;
    int mounted;
    u64 freeblk;
    u32 hint, ihint;
};
static struct vfs_vol root = {.hint = 1, .ihint = 2};
static struct vfs_vol *S = &root;
vfs_vol *vfs_vol_new(void) {
    vfs_vol *v = kmalloc(sizeof *v);
    if (v) {
        memset(v, 0, sizeof *v);
        v->hint = 1;
        v->ihint = 2;
    }
    return v;
}
void vfs_vol_free(vfs_vol *v) {
    if (v && v != &root) {
        if (S == v)
            S = &root;
        kfree(v);
    }
}
/* 0 = the system's file system; returns the one used before */
vfs_vol *vfs_use(vfs_vol *v) {
    vfs_vol *o = S == &root ? 0 : S;
    S = v ? v : &root;
    return o;
}
/* the rest of the file means the file system in use */
#define cache   (S->cache)
#define dev     (S->dev)
#define sb      (S->sb)
#define mounted (S->mounted)
#define freeblk (S->freeblk)
#define hint    (S->hint)
#define ihint   (S->ihint)
static int rawr(u32 b, void *p) {
    if (dev.rdn) /* the whole block in one command */
        return dev.rdn(dev.start + (u64)b * 8, 8, p) ? VE_IO : 0;
    for (int i = 0; i < 8; i++)
        if (dev.rd(dev.start + (u64)b * 8 + i, (u8 *)p + i * 512))
            return VE_IO;
    return 0;
}
static int raww(u32 b, const void *p) {
    for (int i = 0; i < 8; i++)
        if (dev.wr(dev.start + (u64)b * 8 + i, (const u8 *)p + i * 512))
            return VE_IO;
    return 0;
}
static u8 *bget(u32 b) {
    int s = b % NC;
    if (cache[s].ok && cache[s].b == b)
        return cache[s].d;
    if (rawr(b, cache[s].d)) {
        cache[s].ok = 0;
        return 0;
    }
    cache[s].b = b;
    cache[s].ok = 1;
    return cache[s].d;
}
static int bput(u32 b, const void *p) {
    int s = b % NC;
    if (raww(b, p)) {
        cache[s].ok = 0;
        return VE_IO;
    }
    if (p != cache[s].d)
        memcpy(cache[s].d, p, BS);
    cache[s].b = b;
    cache[s].ok = 1;
    return 0;
}
static void cache_clear(void) {
    for (int i = 0; i < NC; i++)
        cache[i].ok = 0;
}
static int bit(u32 b) {
    u8 *p = bget(sb.bmap_start + b / (BS * 8));
    if (!p)
        return -1;
    return p[(b % (BS * 8)) / 8] >> (b % 8) & 1;
}
static int setbit(u32 b, int v) {
    u32 m = sb.bmap_start + b / (BS * 8);
    u8 *p = bget(m);
    if (!p)
        return VE_IO;
    u8 mask = 1 << (b % 8);
    u32 o = (b % (BS * 8)) / 8;
    if (v)
        p[o] |= mask;
    else
        p[o] &= ~mask;
    return bput(m, p);
}
static u32 balloc(void) {
    if (!freeblk)
        return 0;
    for (u32 n = 0; n < sb.blocks; n++) {
        u32 b = hint + n;
        if (b >= sb.blocks)
            b -= sb.blocks - sb.data_start;
        if (b < sb.data_start)
            continue;
        int v = bit(b);
        if (v < 0)
            return 0;
        if (!v) {
            if (setbit(b, 1))
                return 0;
            freeblk--;
            hint = b + 1;
            if (hint >= sb.blocks)
                hint = sb.data_start;
            return b;
        }
    }
    return 0;
}
static void bfree(u32 b) {
    if (b < sb.data_start || b >= sb.blocks)
        return;
    if (!setbit(b, 0))
        freeblk++;
}
static int iget(u32 n, inode *o) {
    if (!n || n >= sb.ninodes)
        return VE_IO;
    u8 *p = bget(sb.ino_start + n / (BS / 128));
    if (!p)
        return VE_IO;
    memcpy(o, p + (n % (BS / 128)) * 128, 128);
    return 0;
}
static int iput(u32 n, const inode *i) {
    u32 b = sb.ino_start + n / (BS / 128);
    u8 *p = bget(b);
    if (!p)
        return VE_IO;
    memcpy(p + (n % (BS / 128)) * 128, i, 128);
    return bput(b, p);
}
static u32 ialloc(void) {
    for (u32 k = 0; k < sb.ninodes; k++) {
        u32 n = ihint + k;
        if (n >= sb.ninodes)
            n = 2 + (n - sb.ninodes);
        if (n < 2)
            continue;
        inode i;
        if (iget(n, &i))
            return 0;
        if (i.type == T_FREE) {
            ihint = n + 1;
            if (ihint >= sb.ninodes)
                ihint = 2;
            return n;
        }
    }
    return 0;
}
/* Block number for a file position; with create, missing blocks are added */
static u32 ptr(u32 *slot, int *dirty, int create) {
    if (*slot)
        return *slot;
    if (!create)
        return 0;
    u32 b = balloc();
    if (!b)
        return 0;
    static u8 z[BS];
    memset(z, 0, BS);
    if (bput(b, z)) {
        bfree(b);
        return 0;
    }
    *slot = b;
    *dirty = 1;
    return b;
}
static u32 bmap(inode *i, u64 idx, int create) {
    if (idx < NDIR) {
        if (!i->d[idx] && create) {
            u32 b = balloc();
            if (!b)
                return 0;
            i->d[idx] = b;
        }
        return i->d[idx];
    }
    idx -= NDIR;
    int dirty = 0;
    u32 ib;
    if (idx < PB)
        ib = ptr(&i->ind, &dirty, create);
    else {
        idx -= PB;
        if (idx >= (u64)PB * PB)
            return 0;
        u32 db = ptr(&i->dind, &dirty, create);
        if (!db)
            return 0;
        u8 *p = bget(db);
        if (!p)
            return 0;
        u32 *t = (u32 *)p, e = t[idx / PB];
        if (!e && create) {
            e = ptr(&e, &dirty, 1);
            if (!e)
                return 0;
            p = bget(db);
            if (!p)
                return 0;
            ((u32 *)p)[idx / PB] = e;
            if (bput(db, p))
                return 0;
        }
        ib = e;
        idx %= PB;
    }
    if (!ib)
        return 0;
    u8 *p = bget(ib);
    if (!p)
        return 0;
    u32 b = ((u32 *)p)[idx];
    if (!b && create) {
        b = balloc();
        if (!b)
            return 0;
        p = bget(ib);
        if (!p)
            return 0;
        ((u32 *)p)[idx] = b;
        if (bput(ib, p))
            return 0;
    }
    return b;
}
static void ifree(inode *i) {
    static u32 t1[PB], t2[PB];
    for (int k = 0; k < NDIR; k++)
        bfree(i->d[k]);
    if (i->ind) {
        u8 *p = bget(i->ind);
        if (p) {
            memcpy(t1, p, BS);
            for (u32 k = 0; k < PB; k++)
                bfree(t1[k]);
        }
        bfree(i->ind);
    }
    if (i->dind) {
        u8 *p = bget(i->dind);
        if (p) {
            memcpy(t2, p, BS);
            for (u32 j = 0; j < PB; j++) {
                if (!t2[j])
                    continue;
                u8 *q = bget(t2[j]);
                if (q) {
                    memcpy(t1, q, BS);
                    for (u32 k = 0; k < PB; k++)
                        bfree(t1[k]);
                }
                bfree(t2[j]);
            }
        }
        bfree(i->dind);
    }
}
static int namelen(const char *s, const char *e) {
    return (int)(e - s);
}
/* Looks up a directory entry; returns the inode, optionally block and slot */
static int dfind(inode *dir, const char *n, int l, u32 *ino, u8 *type, u32 *bo, int *sl) {
    u64 cnt = dir->size / BS;
    for (u64 k = 0; k < cnt; k++) {
        u32 b = bmap(dir, k, 0);
        if (!b)
            continue;
        u8 *p = bget(b);
        if (!p)
            return VE_IO;
        for (int s = 0; s < BS / DE; s++) {
            dirent *d = (dirent *)(p + s * DE);
            if (d->ino && d->len == l && !strncmp(d->name, n, l)) {
                *ino = d->ino;
                if (type)
                    *type = d->type;
                if (bo)
                    *bo = b;
                if (sl)
                    *sl = s;
                return 0;
            }
        }
    }
    return VE_NOENT;
}
static int lookup(const char *path, u32 *ino) {
    if (path[0] != '/')
        return VE_INVAL;
    u32 cur = 1;
    const char *p = path;
    while (*p) {
        while (*p == '/')
            p++;
        if (!*p)
            break;
        const char *e = p;
        while (*e && *e != '/')
            e++;
        inode d;
        if (iget(cur, &d))
            return VE_IO;
        if (d.type != T_DIR)
            return VE_NOTDIR;
        u32 n;
        int r = dfind(&d, p, namelen(p, e), &n, 0, 0, 0);
        if (r)
            return r;
        cur = n;
        p = e;
    }
    *ino = cur;
    return 0;
}
/* Splits a path into the parent directory and the last name */
static int split(const char *path, u32 *parent, const char **name, int *nl) {
    size_t l = strlen(path);
    if (l < 2 || path[0] != '/' || l >= VFS_PATH)
        return VE_INVAL;
    const char *e = path + l;
    while (e > path + 1 && e[-1] == '/')
        e--;
    const char *s = e;
    while (s > path && s[-1] != '/')
        s--;
    int n = (int)(e - s);
    if (n <= 0 || n > VFS_NAME)
        return VE_INVAL;
    if ((n == 1 && s[0] == '.') || (n == 2 && s[0] == '.' && s[1] == '.'))
        return VE_INVAL;
    for (int i = 0; i < n; i++)
        if (s[i] == '/' || (u8)s[i] < 32)
            return VE_INVAL;
    *name = s;
    *nl = n;
    char par[VFS_PATH];
    size_t pl = s - path;
    if (pl >= VFS_PATH)
        return VE_INVAL;
    memcpy(par, path, pl);
    par[pl] = 0;
    int r = lookup(par, parent);
    if (r)
        return r;
    inode d;
    if (iget(*parent, &d))
        return VE_IO;
    return d.type == T_DIR ? 0 : VE_NOTDIR;
}
static int dadd(u32 pn, inode *dir, const char *n, int l, u32 ino, u8 type, u32 now) {
    u64 cnt = dir->size / BS;
    for (u64 k = 0; k < cnt; k++) {
        u32 b = bmap(dir, k, 0);
        if (!b)
            continue;
        u8 *p = bget(b);
        if (!p)
            return VE_IO;
        for (int s = 0; s < BS / DE; s++) {
            dirent *d = (dirent *)(p + s * DE);
            if (!d->ino) {
                memset(d, 0, DE);
                memcpy(d->name, n, l);
                d->type = type;
                d->len = (u8)l;
                d->ino = ino;
                int r = bput(b, p);
                if (r)
                    return r;
                dir->mtime = now;
                return iput(pn, dir);
            }
        }
    }
    u32 b = bmap(dir, cnt, 1);
    if (!b)
        return VE_NOSPC;
    static u8 z[BS];
    memset(z, 0, BS);
    dirent *d = (dirent *)z;
    memcpy(d->name, n, l);
    d->type = type;
    d->len = (u8)l;
    d->ino = ino;
    int r = bput(b, z);
    if (r)
        return r;
    dir->size = (cnt + 1) * BS;
    dir->mtime = now;
    return iput(pn, dir);
}
static int dclear(u32 b, int sl) {
    u8 *p = bget(b);
    if (!p)
        return VE_IO;
    memset(p + sl * DE, 0, DE);
    return bput(b, p);
}
static int rawrn(u32 b, u32 n, void *p);
/* Counts the free blocks: the bitmap in pieces of 16 blocks, many sectors per command */
static void countfree(void) {
    static u8 t[16 * BS];
    freeblk = 0;
    for (u32 m = 0; m < sb.bmap_n; m += 16) {
        u32 k = sb.bmap_n - m > 16 ? 16 : sb.bmap_n - m;
        if (rawrn(sb.bmap_start + m, k, t)) { /* the slow way, block by block */
            freeblk = 0;
            for (u32 b = sb.data_start; b < sb.blocks; b++)
                if (bit(b) == 0)
                    freeblk++;
            return;
        }
        u64 b0 = (u64)m * BS * 8, b1 = b0 + (u64)k * BS * 8;
        u64 lo = b0 < sb.data_start ? sb.data_start : b0, hi = b1 > sb.blocks ? sb.blocks : b1;
        for (u64 b = lo; b < hi;) {
            u64 o = b - b0;
            if (!(o & 63) && b + 64 <= hi) { /* 64 blocks at once */
                u64 w;
                memcpy(&w, t + o / 8, 8);
                w = w - ((w >> 1) & 0x5555555555555555ull); /* set bits, without a library */
                w = (w & 0x3333333333333333ull) + ((w >> 2) & 0x3333333333333333ull);
                w = (w + (w >> 4)) & 0x0F0F0F0F0F0F0F0Full;
                freeblk += 64 - ((w * 0x0101010101010101ull) >> 56);
                b += 64;
                continue;
            }
            if (!(t[o / 8] >> (o % 8) & 1))
                freeblk++;
            b++;
        }
    }
}
int vfs_mkdir(const char *path, u32 now);
int vfs_format(const vfs_dev *d, u32 now) {
    dev = *d;
    cache_clear();
    mounted = 0;
    u64 blocks = d->sectors / 8;
    if (blocks < 256)
        return VE_NOSPC;
    if (blocks > 0xFFFFFFF0ull)
        blocks = 0xFFFFFFF0ull;
    u64 ni = blocks / 8;
    if (ni < 64)
        ni = 64;
    if (ni > 65536)
        ni = 65536;
    memset(&sb, 0, sizeof sb);
    memcpy(sb.magic, "VIOFS2\0\0", 8);
    sb.ver = 2;
    sb.blocks = (u32)blocks;
    sb.bmap_start = 1;
    sb.bmap_n = (u32)((blocks + BS * 8 - 1) / (BS * 8));
    sb.ino_start = 1 + sb.bmap_n;
    sb.ninodes = (u32)ni;
    sb.ino_n = (u32)((ni * 128 + BS - 1) / BS);
    sb.data_start = sb.ino_start + sb.ino_n;
    if (sb.data_start + 16 >= sb.blocks)
        return VE_NOSPC;
    static u8 z[BS];
    memset(z, 0, BS);
    for (u32 i = 0; i < sb.bmap_n + sb.ino_n; i++)
        if (raww(1 + i, z))
            return VE_IO;
    for (u32 b = 0; b < sb.data_start; b++) {
        u32 m = 1 + b / (BS * 8);
        u8 *p = bget(m);
        if (!p)
            return VE_IO;
        p[(b % (BS * 8)) / 8] |= 1 << (b % 8);
        if (b % (BS * 8) == BS * 8 - 1 || b == sb.data_start - 1) {
            if (bput(m, p))
                return VE_IO;
        }
    }
    freeblk = sb.blocks - sb.data_start;
    hint = sb.data_start;
    ihint = 2;
    inode r;
    memset(&r, 0, sizeof r);
    r.type = T_DIR;
    r.mtime = now;
    if (iput(1, &r))
        return VE_IO;
    memset(z, 0, BS);
    memcpy(z, &sb, sizeof sb);
    if (raww(0, z))
        return VE_IO;
    d->fl();
    mounted = 1;
    return 0;
}

/* ---------- Growing into a larger partition ----------
 * The layout (bitmap, inode table, data) gets a larger bitmap and inode table, which reach into
 * the first data blocks. Those blocks are copied into the new space first, every pointer to them
 * changes in copies of the inode table and of the indirect blocks, and the new bitmap and inode
 * table are prepared in the new space as well. Until then the old file system stays untouched.
 * A record in block 0 then names the prepared copy; copying it into place and writing the new
 * superblock can be repeated after a power failure, the mount finishes it. */
#define GROW_OFF 2048
typedef struct {
    char magic[8];
    super n;     /* the new layout */
    u32 stage;   /* first block of the prepared bitmap + inode table */
    u32 sum;
} growrec;
static u32 gsum(const growrec *g) {
    const u8 *p = (const u8 *)g;
    u32 h = 2166136261u;
    for (size_t i = 0; i < offsetof(growrec, sum); i++)
        h = (h ^ p[i]) * 16777619u;
    return h;
}
/* n blocks at once, through the multi-sector commands of the drive when it has them */
static int rawrn(u32 b, u32 n, void *p) {
    if (!dev.rdn) {
        for (u32 i = 0; i < n; i++)
            if (rawr(b + i, (u8 *)p + (u64)i * BS))
                return VE_IO;
        return 0;
    }
    while (n) {
        u32 k = n > 16 ? 16 : n;
        if (dev.rdn(dev.start + (u64)b * 8, k * 8, p))
            return VE_IO;
        b += k;
        n -= k;
        p = (u8 *)p + (u64)k * BS;
    }
    return 0;
}
static int rawwn(u32 b, u32 n, const void *p) {
    if (!dev.wrn) {
        for (u32 i = 0; i < n; i++)
            if (raww(b + i, (const u8 *)p + (u64)i * BS))
                return VE_IO;
        return 0;
    }
    while (n) {
        u32 k = n > 16 ? 16 : n;
        if (dev.wrn(dev.start + (u64)b * 8, k * 8, p))
            return VE_IO;
        b += k;
        n -= k;
        p = (const u8 *)p + (u64)k * BS;
    }
    return 0;
}
/* Copies the prepared bitmap and inode table into place and writes the new superblock */
static int grow_finish(const growrec *g) {
    static u8 t[16 * BS];
    u32 all = g->n.bmap_n + g->n.ino_n;
    for (u32 i = 0; i < all; i += 16) {
        u32 k = all - i > 16 ? 16 : all - i;
        if (rawrn(g->stage + i, k, t) || rawwn(1 + i, k, t))
            return VE_IO;
    }
    if (dev.fl())
        return VE_IO;
    static u8 z[BS];
    memset(z, 0, BS);
    memcpy(z, &g->n, sizeof g->n);
    if (raww(0, z) || dev.fl())
        return VE_IO;
    return 0;
}
typedef struct {
    super o, n;
    u32 next;  /* next free block in the new space */
    u8 *bm;    /* the new bitmap */
    void (*prog)(u64, u64);
    u64 done, total;
} grow_t;
static void gmark(grow_t *g, u32 b) {
    g->bm[b / 8] |= (u8)(1 << (b % 8));
}
static int gvalid(grow_t *g, u32 b) {
    return b >= g->o.data_start && b < g->o.blocks;
}
/* in the area that becomes bitmap and inode table: must move */
static int gzone(grow_t *g, u32 b) {
    return b < g->n.data_start;
}
static int gtake(grow_t *g, u32 *b) {
    if (g->next >= g->n.blocks)
        return VE_NOSPC;
    *b = g->next++;
    return 0;
}
/* A data block: moved out of the zone if needed. */
static int gdata(grow_t *g, u32 *p) {
    static u8 t[BS];
    if (!*p)
        return 0;
    if (!gvalid(g, *p))
        return VE_INVAL;
    if (gzone(g, *p)) {
        u32 nb;
        if (gtake(g, &nb) || rawrn(*p, 1, t) || rawwn(nb, 1, t))
            return VE_IO;
        *p = nb;
        if (g->prog && !(++g->done % 64))
            g->prog(g->done, g->total);
    }
    gmark(g, *p);
    return 0;
}
/* A block of pointers (depth 1: to data, depth 2: to blocks of pointers). A changed one is written
 * to a new place, never over the old one. */
static int gptrs(grow_t *g, u32 *p, int depth) {
    if (!*p)
        return 0;
    if (!gvalid(g, *p))
        return VE_INVAL;
    u32 *t = kmalloc(BS);
    if (!t)
        return VE_NOSPC;
    int r = rawrn(*p, 1, t), ch = 0;
    for (u32 i = 0; !r && i < PB; i++) {
        u32 was = t[i];
        r = depth > 1 ? gptrs(g, &t[i], depth - 1) : gdata(g, &t[i]);
        ch |= t[i] != was;
    }
    if (!r && (ch || gzone(g, *p))) {
        u32 nb;
        r = gtake(g, &nb);
        if (!r)
            r = rawwn(nb, 1, t);
        if (!r)
            *p = nb;
    }
    if (!r)
        gmark(g, *p);
    kfree(t);
    return r;
}
int vfs_grow(u64 sectors, void (*prog)(u64, u64)) {
    if (!mounted)
        return VE_IO;
    u64 blocks = sectors / 8;
    if (blocks > 0xFFFFFFF0ull)
        blocks = 0xFFFFFFF0ull;
    if (blocks <= sb.blocks)
        return 0;
    grow_t g;
    memset(&g, 0, sizeof g);
    g.o = sb;
    g.n = sb;
    g.n.blocks = (u32)blocks;
    g.n.bmap_n = (u32)((blocks + BS * 8 - 1) / (BS * 8));
    u64 ni = blocks / 8;
    if (ni > 65536)
        ni = 65536;
    if (ni < sb.ninodes)
        ni = sb.ninodes;
    g.n.ninodes = (u32)ni;
    g.n.ino_start = 1 + g.n.bmap_n;
    g.n.ino_n = (u32)((ni * 128 + BS - 1) / BS);
    g.n.data_start = g.n.ino_start + g.n.ino_n;
    g.next = sb.blocks > g.n.data_start ? sb.blocks : g.n.data_start;
    if (g.next + g.n.bmap_n + g.n.ino_n + 64 >= blocks)
        return VE_NOSPC;
    u64 ibytes = (u64)g.n.ino_n * BS, bbytes = (u64)g.n.bmap_n * BS;
    u8 *it = kmalloc(ibytes);
    g.bm = kmalloc(bbytes);
    if (!it || !g.bm) {
        kfree(it);
        kfree(g.bm);
        return VE_NOSPC;
    }
    memset(it, 0, ibytes);
    memset(g.bm, 0, bbytes);
    dev.sectors = sectors;
    g.prog = prog;
    g.total = (u64)(g.n.data_start - g.o.data_start) + 1;
    int r = rawrn(sb.ino_start, sb.ino_n, it);
    for (u32 b = 0; b < g.n.data_start; b++)
        gmark(&g, b);
    /* every file and folder: its blocks, moved where needed */
    for (u32 n = 1; !r && n < sb.ninodes; n++) {
        inode *i = (inode *)(it + (u64)n * 128);
        if (i->type == T_FREE)
            continue;
        for (int k = 0; !r && k < NDIR; k++)
            r = gdata(&g, &i->d[k]);
        if (!r)
            r = gptrs(&g, &i->ind, 1);
        if (!r)
            r = gptrs(&g, &i->dind, 2);
    }
    /* the prepared bitmap and inode table go behind everything that was moved */
    growrec rec;
    memset(&rec, 0, sizeof rec);
    if (!r) {
        rec.stage = g.next;
        if ((u64)rec.stage + g.n.bmap_n + g.n.ino_n > blocks)
            r = VE_NOSPC;
    }
    if (!r)
        r = rawwn(rec.stage, g.n.bmap_n, g.bm);
    if (!r)
        r = rawwn(rec.stage + g.n.bmap_n, g.n.ino_n, it);
    kfree(it);
    kfree(g.bm);
    if (!r && dev.fl())
        r = VE_IO;
    if (!r) { /* the record: from here on the growing is finished, also after a power failure */
        memcpy(rec.magic, "VIOGROW1", 8);
        rec.n = g.n;
        rec.sum = gsum(&rec);
        static u8 z[BS];
        if (rawr(0, z))
            r = VE_IO;
        else {
            memcpy(z + GROW_OFF, &rec, sizeof rec);
            r = raww(0, z) || dev.fl() ? VE_IO : 0;
        }
    }
    if (!r)
        r = grow_finish(&rec);
    if (prog)
        prog(g.total, g.total);
    cache_clear();
    if (r) /* the old file system is still whole (or the record finishes it at the next start) */
        return r;
    sb = g.n;
    hint = sb.data_start;
    ihint = 2;
    countfree();
    return 0;
}
int vfs_mount(const vfs_dev *d) {
    dev = *d;
    cache_clear();
    mounted = 0;
    static u8 b[BS];
    if (rawr(0, b))
        return VE_IO;
    memcpy(&sb, b, sizeof sb);
    {
        growrec g; /* growing that a power failure interrupted: finish it */
        memcpy(&g, b + GROW_OFF, sizeof g);
        if (!memcmp(g.magic, "VIOGROW1", 8) && g.sum == gsum(&g) && !memcmp(sb.magic, "VIOFS2\0\0", 8) &&
            g.n.blocks <= d->sectors / 8 && g.n.blocks > sb.blocks && g.stage >= g.n.data_start &&
            (u64)g.stage + g.n.bmap_n + g.n.ino_n <= g.n.blocks) {
            if (grow_finish(&g))
                return VE_IO;
            sb = g.n;
            cache_clear();
        }
    }
    if (memcmp(sb.magic, "VIOFS2\0\0", 8) || sb.ver != 2 || sb.blocks > d->sectors / 8 ||
        sb.data_start >= sb.blocks || sb.ninodes < 3 || sb.bmap_start != 1 ||
        sb.ino_start != 1 + sb.bmap_n || (u64)sb.ninodes * 128 > (u64)sb.ino_n * BS ||
        sb.data_start < sb.ino_start + sb.ino_n || (u64)sb.bmap_n * BS * 8 < sb.blocks)
        return VE_INVAL;
    hint = sb.data_start;
    ihint = 2;
    countfree();
    mounted = 1;
    return 0;
}
void vfs_unmount(void) {
    mounted = 0;
    cache_clear();
}
int vfs_mounted(void) {
    return mounted;
}
int vfs_stat(const char *path, vfs_ent *e) {
    if (!mounted)
        return VE_IO;
    u32 n;
    int r = lookup(path, &n);
    if (r)
        return r;
    inode i;
    if (iget(n, &i))
        return VE_IO;
    if (e) {
        e->dir = i.type == T_DIR;
        e->size = i.size;
        e->mtime = i.mtime;
        const char *s = path;
        for (const char *p = path; *p; p++)
            if (*p == '/' && p[1])
                s = p + 1;
        size_t l = strlen(s);
        if (l > VFS_NAME)
            l = VFS_NAME;
        memcpy(e->name, s, l);
        e->name[l] = 0;
    }
    return 0;
}
int64_t vfs_read(const char *path, void *buf, u64 max) {
    return vfs_read_at(path, buf, 0, max);
}
/* Reads up to max bytes from offset off on */
int64_t vfs_read_at(const char *path, void *buf, u64 off, u64 max) {
    if (!mounted)
        return VE_IO;
    u32 n;
    int r = lookup(path, &n);
    if (r)
        return r;
    inode i;
    if (iget(n, &i))
        return VE_IO;
    if (i.type == T_DIR)
        return VE_ISDIR;
    if (off >= i.size)
        return 0;
    u64 sz = i.size - off < max ? i.size - off : max, o = 0;
    while (o < sz) {
        u64 at = off + o, in = at % BS;
        u32 b = bmap(&i, at / BS, 0);
        u64 c = BS - in < sz - o ? BS - in : sz - o;
        if (b && !in && c == BS && dev.rdn) {
            /* whole blocks one after the other on the disk: up to 16 straight into the buffer
             * (the cache writes through, so the disk is always current) */
            u32 k = 1;
            while (k < 16 && o + (u64)(k + 1) * BS <= sz && bmap(&i, at / BS + k, 0) == b + k)
                k++;
            if (rawrn(b, k, (u8 *)buf + o))
                return VE_IO;
            o += (u64)k * BS;
            continue;
        }
        if (!b)
            memset((u8 *)buf + o, 0, c);
        else {
            u8 *p = bget(b);
            if (!p)
                return VE_IO;
            memcpy((u8 *)buf + o, p + in, c);
        }
        o += c;
    }
    return (int64_t)sz;
}
int vfs_write(const char *path, const void *buf, u64 len, u32 now) {
    if (!mounted)
        return VE_IO;
    if (len > (u64)(NDIR + PB + (u64)PB * PB) * BS)
        return VE_NOSPC;
    u32 pn;
    const char *nm;
    int nl;
    int r = split(path, &pn, &nm, &nl);
    if (r)
        return r;
    inode dir;
    if (iget(pn, &dir))
        return VE_IO;
    u32 old = 0;
    r = dfind(&dir, nm, nl, &old, 0, 0, 0);
    if (r && r != VE_NOENT)
        return r;
    inode oi;
    int ex = !r;
    if (ex) {
        if (iget(old, &oi))
            return VE_IO;
        if (oi.type == T_DIR)
            return VE_ISDIR;
    }
    if ((len / BS + 1) * 102 / 100 + 4 > freeblk)
        return VE_NOSPC;
    inode ni;
    memset(&ni, 0, sizeof ni);
    ni.type = T_FILE;
    ni.mtime = now;
    ni.size = len;
    static u8 t[BS];
    u64 o = 0;
    while (o < len) {
        u32 b = bmap(&ni, o / BS, 1);
        if (!b) {
            ifree(&ni);
            return VE_NOSPC;
        }
        u64 c = len - o > BS ? BS : len - o;
        memset(t, 0, BS);
        memcpy(t, (const u8 *)buf + o, c);
        if (raww(b, t)) {
            ifree(&ni);
            return VE_IO;
        }
        int s = b % NC;
        if (cache[s].b == b)
            cache[s].ok = 0;
        o += c;
    }
    dev.fl();
    u32 n = old;
    if (!ex) {
        n = ialloc();
        if (!n) {
            ifree(&ni);
            return VE_NOSPC;
        }
    }
    if (iput(n, &ni)) {
        ifree(&ni);
        return VE_IO;
    }
    dev.fl();
    if (ex)
        ifree(&oi);
    else {
        r = dadd(pn, &dir, nm, nl, n, T_FILE, now);
        if (r) {
            ni.type = T_FREE;
            iput(n, &ni);
            ifree(&ni);
            return r;
        }
    }
    dev.fl();
    return 0;
}
/* Adds len bytes to the end of an existing file. Data and blocks first, the new size last: after a
 * power failure the file has its old size or the new one. */
int vfs_append(const char *path, const void *buf, u64 len, u32 now) {
    if (!mounted)
        return VE_IO;
    u32 n;
    int r = lookup(path, &n);
    if (r)
        return r;
    inode i;
    if (iget(n, &i))
        return VE_IO;
    if (i.type == T_DIR)
        return VE_ISDIR;
    if (i.size + len > (u64)(NDIR + PB + (u64)PB * PB) * BS)
        return VE_NOSPC;
    if ((len / BS + 1) * 102 / 100 + 4 > freeblk)
        return VE_NOSPC;
    static u8 t[BS];
    u64 o = 0;
    while (o < len) {
        u64 at = i.size + o, in = at % BS;
        u32 b = bmap(&i, at / BS, 1);
        if (!b) {
            iput(n, &i); /* blocks already taken stay with the file, past its size */
            return VE_NOSPC;
        }
        u64 c = BS - in < len - o ? BS - in : len - o;
        if (in) {
            u8 *p = bget(b);
            if (!p) {
                iput(n, &i);
                return VE_IO;
            }
            memcpy(t, p, BS);
        } else
            memset(t, 0, BS);
        memcpy(t + in, (const u8 *)buf + o, c);
        if (bput(b, t)) {
            iput(n, &i);
            return VE_IO;
        }
        o += c;
    }
    dev.fl();
    i.size += len;
    i.mtime = now;
    if (iput(n, &i))
        return VE_IO;
    dev.fl();
    return 0;
}
int vfs_mkdir(const char *path, u32 now) {
    if (!mounted)
        return VE_IO;
    u32 pn;
    const char *nm;
    int nl;
    int r = split(path, &pn, &nm, &nl);
    if (r)
        return r;
    inode dir;
    if (iget(pn, &dir))
        return VE_IO;
    u32 x;
    if (!dfind(&dir, nm, nl, &x, 0, 0, 0))
        return VE_EXIST;
    u32 n = ialloc();
    if (!n)
        return VE_NOSPC;
    inode i;
    memset(&i, 0, sizeof i);
    i.type = T_DIR;
    i.mtime = now;
    if (iput(n, &i))
        return VE_IO;
    r = dadd(pn, &dir, nm, nl, n, T_DIR, now);
    if (r) {
        i.type = T_FREE;
        iput(n, &i);
        return r;
    }
    dev.fl();
    return 0;
}
static int empty(inode *d) {
    u64 c = d->size / BS;
    for (u64 k = 0; k < c; k++) {
        u32 b = bmap(d, k, 0);
        if (!b)
            continue;
        u8 *p = bget(b);
        if (!p)
            return 0;
        for (int s = 0; s < BS / DE; s++)
            if (((dirent *)(p + s * DE))->ino)
                return 0;
    }
    return 1;
}
int vfs_remove(const char *path) {
    if (!mounted)
        return VE_IO;
    u32 pn;
    const char *nm;
    int nl;
    int r = split(path, &pn, &nm, &nl);
    if (r)
        return r;
    inode dir;
    if (iget(pn, &dir))
        return VE_IO;
    u32 n, bo;
    int sl;
    r = dfind(&dir, nm, nl, &n, 0, &bo, &sl);
    if (r)
        return r;
    inode i;
    if (iget(n, &i))
        return VE_IO;
    if (i.type == T_DIR && !empty(&i))
        return VE_NOTEMPTY;
    if (dclear(bo, sl))
        return VE_IO;
    dev.fl();
    inode f = i;
    f.type = T_FREE;
    if (iput(n, &f))
        return VE_IO;
    ifree(&i);
    dev.fl();
    return 0;
}
int vfs_rename(const char *from, const char *to) {
    if (!mounted)
        return VE_IO;
    u32 sp, dp;
    const char *sn, *dn;
    int sl, dl;
    int r = split(from, &sp, &sn, &sl);
    if (r)
        return r;
    r = split(to, &dp, &dn, &dl);
    if (r)
        return r;
    size_t fl = strlen(from);
    if (!strncmp(to, from, fl) && (to[fl] == '/' || !to[fl]))
        return VE_INVAL;
    inode sd, dd;
    if (iget(sp, &sd) || iget(dp, &dd))
        return VE_IO;
    u32 n, bo, x;
    u8 ty;
    int slot;
    r = dfind(&sd, sn, sl, &n, &ty, &bo, &slot);
    if (r)
        return r;
    if (!dfind(&dd, dn, dl, &x, 0, 0, 0))
        return VE_EXIST;
    r = dadd(dp, &dd, dn, dl, n, ty, sd.mtime);
    if (r)
        return r;
    if (iget(sp, &sd))
        return VE_IO;
    r = dfind(&sd, sn, sl, &n, &ty, &bo, &slot);
    if (r)
        return r;
    if (dclear(bo, slot))
        return VE_IO;
    dev.fl();
    return 0;
}
int vfs_list(const char *path, int (*cb)(const vfs_ent *, void *), void *arg) {
    if (!mounted)
        return VE_IO;
    u32 n;
    int r = lookup(path, &n);
    if (r)
        return r;
    inode d;
    if (iget(n, &d))
        return VE_IO;
    if (d.type != T_DIR)
        return VE_NOTDIR;
    u64 c = d.size / BS;
    static vfs_ent e;
    static u8 blk[BS];
    for (u64 k = 0; k < c; k++) {
        u32 b = bmap(&d, k, 0);
        if (!b)
            continue;
        u8 *p = bget(b);
        if (!p)
            return VE_IO;
        memcpy(blk, p, BS);
        for (int s = 0; s < BS / DE; s++) {
            dirent *x = (dirent *)(blk + s * DE);
            if (!x->ino || x->len > VFS_NAME)
                continue;
            memcpy(e.name, x->name, x->len);
            e.name[x->len] = 0;
            e.dir = x->type == T_DIR;
            inode i;
            if (iget(x->ino, &i))
                return VE_IO;
            e.size = i.size;
            e.mtime = i.mtime;
            if (cb(&e, arg))
                return 0;
        }
    }
    return 0;
}
u64 vfs_size(void) {
    return mounted ? (u64)sb.blocks * 8 : 0;
}
void vfs_usage(u64 *t, u64 *f, u32 *files) {
    if (!mounted) {
        *t = *f = 0;
        if (files)
            *files = 0;
        return;
    }
    *t = (u64)(sb.blocks - sb.data_start) * BS;
    *f = freeblk * BS;
    if (files) { /* the inode table in pieces of 16 blocks */
        static u8 t[16 * BS];
        u32 c = 0;
        for (u32 m = 0; m < sb.ino_n; m += 16) {
            u32 k = sb.ino_n - m > 16 ? 16 : sb.ino_n - m;
            if (rawrn(sb.ino_start + m, k, t))
                break;
            for (u32 j = 0; j < k * (BS / 128); j++) {
                u32 n = m * (BS / 128) + j;
                if (n >= 2 && n < sb.ninodes && ((inode *)(t + (u64)j * 128))->type == T_FILE)
                    c++;
            }
        }
        *files = c;
    }
}
