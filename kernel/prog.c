/* Installable programs: packages (.vpk), ELF loader, address spaces, system calls. Everything from
 * a package counts as hostile. The check needs no kernel and can be tested on the host. Programs
 * run in ring 3 in the address space slice PML4[200]. The kernel stays out of their reach, because
 * only this slice carries the user bit. Each program is a coroutine: it runs until it waits, its
 * time slice ends or it makes a mistake. A mistake ends only this program. */
#ifdef HOST
#include <stdint.h>
#include <string.h>
typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
#else
#include "os.h"
#endif
#define UBASE   0x640000000000ull
#define ULOAD   (UBASE + 0x400000ull)
#define UHEAP   (UBASE + 0x40000000ull)
#define USTACK  (UBASE + 0x7FF00000ull)
#define USTKSZ  0x100000ull
#define UEND    (USTACK + USTKSZ)
#define MAXCODE (64ull << 20)
#define MAXHEAP (256ull << 20)
#define MAXHEAP_CC (448ull << 20) /* the compiler: big tables of numbers in a source (fonts, codebooks);
                                     still below the lowest stack (USTACK - 496 MB) */
#define VPK_MAX (32ull << 20)
#define VPK_HDR 256
typedef struct __attribute__((packed)) {
    char magic[4];
    u32 elf;
    u16 cols, rows;
    char name[24], title[24], version[12], author[32], icon[3][7];
} vpk_h;
static int nulstr(const char *s, int n, int minlen) {
    int i = 0;
    for (; i < n && s[i]; i++)
        if ((u8)s[i] < 32 || s[i] == 127)
            return 0;
    return i < n && i >= minlen;
}
/* A picture icon (from Violyx 0.3.5 on): 24x24 pixels at the end of the package, inside the
 * part of the ELF file, so that older versions still take the package and show its text icon.
 * At 128 in the header: "ICN1" and where the pixels start. */
static int vpk_icon(const u8 *b, u32 *off) {
    if (memcmp(b + 128, "ICN1", 4))
        return 0;
    *off = b[132] | (u32)b[133] << 8 | (u32)b[134] << 16 | (u32)b[135] << 24;
    return 1;
}
/* At 136: "KND1" and the kind of package: 1 = a screen saver (it does not appear among the
 * programs but in the settings, and runs in full screen while nobody types) */
static int vpk_kind(const u8 *b) {
    if (memcmp(b + 136, "KND1", 4))
        return 0;
    return b[140];
}
static int vpk_check(const u8 *b, u64 n) {
    if (n < VPK_HDR + 64 || n > VPK_MAX)
        return 0;
    const vpk_h *h = (const vpk_h *)b;
    if (memcmp(h->magic, "VPK1", 4))
        return 0;
    if ((u64)h->elf + VPK_HDR != n)
        return 0;
    if (h->cols < 20 || h->cols > 76 || h->rows < 5 || h->rows > 20)
        return 0;
    if (!nulstr(h->name, 24, 1) || !nulstr(h->title, 24, 1) || !nulstr(h->version, 12, 1) ||
        !nulstr(h->author, 32, 0))
        return 0;
    for (int i = 0; h->name[i]; i++) {
        char c = h->name[i];
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_'))
            return 0;
    }
    for (int i = 0; i < 3; i++)
        if (!nulstr(h->icon[i], 7, 0))
            return 0;
    u32 io;
    if (vpk_icon(b, &io) && (io < VPK_HDR + 64 || (u64)io + 576 != n))
        return 0;
    return 1;
}
typedef struct {
    u64 off, vaddr, filesz, memsz;
    u32 flags;
} seg_t;
static u64 r64(const u8 *p) {
    u64 v = 0;
    for (int i = 7; i >= 0; i--)
        v = v << 8 | p[i];
    return v;
}
static u32 r32(const u8 *p) {
    return (u32)p[0] | (u32)p[1] << 8 | (u32)p[2] << 16 | (u32)p[3] << 24;
}
static u32 r16(const u8 *p) {
    return (u32)p[0] | (u32)p[1] << 8;
}
/* Returns the entry point and segments, or 0 if the ELF is rejected */
static int elf_check(const u8 *b, u64 n, u64 *entry, seg_t *s, int *ns) {
    if (n < 64 ||
        memcmp(b,
               "\x7f"
               "ELF\x02\x01\x01",
               7) ||
        r16(b + 16) != 2 || r16(b + 18) != 62)
        return 0;
    u64 ph = r64(b + 32);
    u32 pes = r16(b + 54), pn = r16(b + 56);
    if (pes != 56 || !pn || pn > 16 || ph > n || (u64)pn * 56 > n - ph)
        return 0;
    u64 e = r64(b + 24);
    int c = 0, xok = 0;
    u64 last = 0, total = 0;
    for (u32 i = 0; i < pn; i++) {
        const u8 *p = b + ph + (u64)i * 56;
        if (r32(p) != 1)
            continue;
        u32 fl = r32(p + 4);
        u64 of = r64(p + 8), va = r64(p + 16), fs = r64(p + 32), ms = r64(p + 40);
        if (!ms)
            continue;
        if (c >= 8 || fs > ms || ms > MAXCODE || va < ULOAD || va >= UHEAP || va + ms > UHEAP ||
            (va & 4095) || of > n || fs > n - of || (fl & 3) == 3 || (fl & ~7u))
            return 0;
        if (va < last)
            return 0;
        last = (va + ms + 4095) & ~4095ull;
        total += (ms + 4095) & ~4095ull;
        if (total > MAXCODE)
            return 0;
        if ((fl & 1) && e >= va && e < va + ms)
            xok = 1;
        s[c].off = of;
        s[c].vaddr = va;
        s[c].filesz = fs;
        s[c].memsz = ms;
        s[c].flags = fl;
        c++;
    }
    if (!c || !xok)
        return 0;
    *entry = e;
    *ns = c;
    return 1;
}
#ifndef HOST
/* ---------- Pages ---------- */
#define CMAX   240
#define RMAX   100
#define PTE_P  1ull
#define PTE_W  2ull
#define PTE_U  4ull
#define PTE_NX (1ull << 63)
#define PA     0x000FFFFFFFFFF000ull
#define SLOT   200
/* The pages of programs come from blocks of 8 MB taken from the heap as they are needed. A
 * block goes back to the heap as soon as none of its pages is used any more, so that a program
 * that has ended leaves no memory behind. At least 32 MB of the heap stay for the kernel. */
#define CHUNK    (8ull << 20)
#define NCHUNK   64
#define KRESERVE (32ull << 20)
typedef struct {
    u8 *raw;   /* from kmalloc */
    u64 base;  /* first page */
    u32 next;  /* pages not handed out yet, from the start */
    u32 used;  /* pages in use */
    void *fl;  /* pages given back */
} chunk_t;
static chunk_t pgc[NCHUNK];
#define CPAGES ((u32)(CHUNK / 4096) - 1)
static void *pg_alloc(void) {
    void *p = 0;
    chunk_t *c = 0;
    for (int i = 0; i < NCHUNK && !p; i++) {
        c = &pgc[i];
        if (!c->raw)
            continue;
        if (c->fl) {
            p = c->fl;
            c->fl = *(void **)p;
        } else if (c->next < CPAGES)
            p = (void *)(c->base + 4096ull * c->next++);
    }
    if (!p) {
        if (heap_free() < CHUNK + KRESERVE)
            return 0;
        for (int i = 0; i < NCHUNK && !p; i++) {
            c = &pgc[i];
            if (c->raw)
                continue;
            if (!(c->raw = kmalloc(CHUNK)))
                return 0;
            c->base = ((u64)c->raw + 4095) & ~4095ull;
            c->next = 1;
            c->used = 0;
            c->fl = 0;
            p = (void *)c->base;
        }
        if (!p)
            return 0;
    }
    c->used++;
    memset(p, 0, 4096);
    return p;
}
static void pg_put(void *p) {
    u64 a = (u64)p;
    for (int i = 0; i < NCHUNK; i++) {
        chunk_t *c = &pgc[i];
        if (!c->raw || a < c->base || a >= c->base + 4096ull * CPAGES)
            continue;
        if (--c->used == 0) { /* the whole block is free again: back to the heap */
            kfree(c->raw);
            c->raw = 0;
            return;
        }
        *(void **)p = c->fl;
        c->fl = p;
        return;
    }
}
#define V(e) ((u64 *)(((e) & PA) + hhdm_off()))
static u64 *walk(u64 root, u64 va, int make) {
    u64 e = root, *t;
    int sh[3] = {30, 21, 12};
    t = V(e);
    for (int l = 0; l < 2; l++) {
        u64 *q = &t[(va >> sh[l]) & 511];
        if (!(*q & PTE_P)) {
            if (!make)
                return 0;
            void *n = pg_alloc();
            if (!n)
                return 0;
            *q = phys(n) | PTE_P | PTE_W | PTE_U;
        }
        t = V(*q);
    }
    return &t[(va >> 12) & 511];
}
static void *map_page(u64 root, u64 va, u64 fl) {
    u64 *e = walk(root, va, 1);
    if (!e)
        return 0;
    if (*e & PTE_P)
        return V(*e);
    void *p = pg_alloc();
    if (!p)
        return 0;
    *e = phys(p) | PTE_P | PTE_U | fl;
    return p;
}
static void as_free(u64 root) {
    u64 *a = V(root);
    for (int i = 0; i < 512; i++)
        if (a[i] & PTE_P) {
            u64 *b = V(a[i]);
            for (int j = 0; j < 512; j++)
                if (b[j] & PTE_P) {
                    u64 *c = V(b[j]);
                    for (int k = 0; k < 512; k++)
                        if (c[k] & PTE_P)
                            pg_put(V(c[k]));
                    pg_put(c);
                }
            pg_put(b);
        }
    pg_put(a);
}
/* ---------- Program state ---------- */
enum {
    P_RUN,
    P_WAIT,
    P_DONE,
    P_DEAD
};
#define NIMG   32
#define IMGMAX (24u << 20)
#define NGRANT 8
typedef struct {
    u64 root, brk, wake, hbase, stk; /* hbase, stk: where heap and stack start, by chance */
    regs r;
    u8 fxraw[528];
    u8 *fx;
    int state, kh, kt, dirty;
    u32 keys[32];
    u32 *cells;
    int cols, rows, sc, sr;
    char name[24], base[VFS_PATH], msg[70];
    win_t *w;
    int bg, esc, f1;
    struct {
        u8 *px;
        int w, h;
        u64 cap; /* size of the memory block, it can be larger than w * h */
        u8 gid;
    } im[NIMG]; /* pictures for pixel cells, slot 0 is the one of vx_image */
    u64 imbytes;
    int sys;  /* built-in system program: whole file system, system services */
    int lim;  /* built-in program that reads foreign data (web pages, pictures): only the folders
                 of a normal program; L_NET internet without asking, L_INST may install */
    u64 hash; /* of the package: the internet permission belongs to it */
    int cl_n; /* refused requests to close, for the forced end */
    u64 cl_t;
    int net;                      /* 1 may use the network, -1 refused for this run */
    int mic;                      /* the same for the microphone */
    int bi;                       /* index in the built-in table or -1 */
    int lw, lh;                   /* window size at the last drawing */
    int ccur, ccx, ccy;           /* text cursor */
    char arg[VFS_PATH];           /* file or address it was started with */
    char grant[NGRANT][VFS_PATH]; /* files the user chose for it in a dialog */
    int ng;
    char ver[12], author[32]; /* from the package, for the Info window */
    int saver;                /* runs as screen saver: may show full screen pictures */
    int nslot;                /* its network connection + 1, 0 = none */
} proc_t;
#define L_NET  1
#define L_INST 2
#define L_LIM  4  /* marks a limited built-in program */
#define L_RO   8  /* may only read */
#define L_WALL 16 /* may set a picture as background */
#define L_ARGS 32 /* the argument is a command line: "/home/a.c -o b.vpk" (the compiler) */
#define L_RUN  64 /* may start a package it can read (the compiler, after building it) */
#define NBG    4
static proc_t *bgp[NBG];
static proc_t *cur;
static u64 kctx, slice_end;
static u8 ustack[262144] __attribute__((aligned(16)));
u64 proc_stack_top(void) {
    return ((u64)ustack + sizeof ustack) & ~15ull;
}
void proc_enter(regs *, u64 *);
void proc_back(u64);
extern u64 *kpml4(void);
extern int smap_on;
static void cr3_flush(void) {
    u64 c;
    __asm__ volatile("mov %%cr3,%0; mov %0,%%cr3" : "=r"(c));
}
static void leave_(regs *r) {
    proc_t *p = cur;
    p->r = *r;
    __asm__ volatile("fxsave64 (%0)" ::"r"(p->fx) : "memory");
    proc_back(kctx);
}
static void proc_run(proc_t *p) {
    if (cur)
        return;
    __asm__("cli");
    cur = p;
    kpml4()[SLOT] = p->root | PTE_P | PTE_W | PTE_U;
    cr3_flush();
    __asm__ volatile("fxrstor64 (%0)" ::"r"(p->fx));
    regs *f = (regs *)(ustack + sizeof ustack - sizeof(regs) - 16);
    *f = p->r;
    slice_end = ticks + 2;
    proc_enter(f, &kctx);
    if (smap_on) /* back from a system call that waits: program memory closed again */
        __asm__ volatile("clac" ::: "memory");
    kpml4()[SLOT] = 0;
    cr3_flush();
    cur = 0;
    __asm__("sti");
}
void proc_tick(regs *r) {
    if (cur && ticks >= slice_end)
        leave_(r);
}
void proc_fault(regs *r) {
    proc_t *p = cur;
    p->state = P_DEAD;
    ksnprintf(p->msg, 70,
              TR("Programmfehler %d bei %lx: beendet.", "Program error %d at %lx: stopped."),
              (int)r->no, r->rip);
    leave_(r);
}
/* Checks that a range belongs to the program. After that the kernel may touch it directly. */
static int uok(proc_t *p, u64 a, u64 n, int wr) {
    if (a < UBASE || a >= UEND || n > UEND - a)
        return 0;
    if (!n)
        return 1;
    for (u64 v = a & ~4095ull; v < a + n; v += 4096) {
        u64 *e = walk(p->root, v, 0);
        if (!e || !(*e & PTE_P) || (wr && !(*e & PTE_W)))
            return 0;
    }
    return 1;
}
static int ustr(proc_t *p, u64 a, char *o, int max) {
    for (int i = 0; i < max; i++) {
        if (!uok(p, a + i, 1, 0))
            return 0;
        o[i] = *(char *)(a + i);
        if (!o[i])
            return 1;
    }
    return 0;
}
static int prefix(const char *p, const char *d) {
    size_t l = strlen(d);
    return strlen(p) >= l && !memcmp(p, d, l) && (!p[l] || p[l] == '/');
}
static int upath(proc_t *p, u64 a, char *o) {
    static char t[VFS_PATH];
    if (!ustr(p, a, t, VFS_PATH))
        return 0;
    if (vfs_norm(p->base, t, o, VFS_PATH))
        return 0;
    if (p->sys)
        return 1;
    for (int i = 0; i < p->ng; i++)
        if (!strcmp(o, p->grant[i]))
            return 1;
    return prefix(o, p->base) || prefix(o, "/home") || prefix(o, "/downloads") ||
           (prefix(o, "/drives") && !fsx_foreign_sys(o));
}
/* The system files Boot-Cat starts (/system/boot): only the kernel changes them, during an
 * update. No program may write, delete or move them, nor move or delete a folder above them. */
static int bootfiles(const char *o) {
    return prefix(o, "/system/boot");
}
static int above_boot(const char *o) {
    return bootfiles(o) || prefix("/system/boot", o);
}
/* Folders a normal program may fill, but not delete or move: its own folder and the shared ones */
static int keep(proc_t *p, const char *o) {
    return !p->sys && (!strcmp(o, p->base) || !strcmp(o, "/home") || !strcmp(o, "/downloads"));
}
static void grant(proc_t *p, const char *path) {
    if (p->sys)
        return;
    for (int i = 0; i < p->ng; i++)
        if (!strcmp(p->grant[i], path))
            return;
    if (p->ng == NGRANT) {
        memmove(p->grant[0], p->grant[1], (NGRANT - 1) * VFS_PATH);
        p->ng--;
    }
    strlcpy_(p->grant[p->ng++], path, VFS_PATH);
}
typedef struct {
    u8 *o;
    u64 n, max;
} lc_t;
static int lcb(const vfs_ent *e, void *x) {
    lc_t *c = x;
    u64 l = strlen(e->name);
    if (c->n + l + 2 > c->max)
        return 1;
    memcpy(c->o + c->n, e->name, l);
    c->n += l;
    if (e->dir)
        c->o[c->n++] = '/';
    c->o[c->n++] = 0;
    return 0;
}
static void pkey_add(proc_t *p, u32 v) {
    int n = (p->kt + 1) % 32;
    if (n != p->kh) {
        p->keys[p->kt] = v;
        p->kt = n;
    }
}
static long sys_service(proc_t *p, u64 op, u64 b, u64 c);
static int lcb2(const vfs_ent *e, void *x) {
    lc_t *c = x;
    u64 l = strlen(e->name);
    if (c->n + l + 10 > c->max)
        return 1;
    memcpy(c->o + c->n, &e->size, 8);
    c->o[c->n + 8] = (u8)e->dir;
    memcpy(c->o + c->n + 9, e->name, l + 1);
    c->n += l + 10;
    return 0;
}
/* Copies a {buffer, length} pair from the program and checks it */
static int ubuf(proc_t *p, u64 a, u8 **b, u64 *n) {
    u64 q[2];
    if (!uok(p, a, sizeof q, 0))
        return 0;
    memcpy(q, (void *)a, sizeof q);
    if (!q[1] || q[1] > (1u << 20) || !uok(p, q[0], q[1], 1))
        return 0;
    *b = (u8 *)q[0];
    *n = q[1];
    return 1;
}
/* ---------- System dialogs for programs ---------- */
#define DLGMAX 1280   /* longest input: addresses in the browser */
static u64 dlg_ticks; /* time programs spent in dialogs of the system */
static long sys_dialog(proc_t *p, u64 kind, u64 a) {
    static char t[64], m[256], io[DLGMAX];
    u64 q[5]; /* title, text, buffer, size, flags */
    if (!p->w || !uok(p, a, sizeof q, 0))
        return VE_INVAL;
    if (p->saver) /* nobody is there to answer */
        return VE_DENIED;
    memcpy(q, (void *)a, sizeof q);
    t[0] = m[0] = 0;
    if ((q[0] && !ustr(p, q[0], t, 64)) || (q[1] && !ustr(p, q[1], m, 256)))
        return VE_INVAL;
    long v = VE_INVAL;
    u64 t0 = ticks;
    __asm__("sti");
    switch (kind) {
        case 0:
            dlg_msg(t, m);
            v = 0;
            break;
        case 1:
            v = dlg_confirm(t, m);
            break;
        case 2:
        case 3: {
            u64 max = q[3];
            if (max < 2 || max > DLGMAX || (kind == 3 && max > VFS_PATH) || !uok(p, q[2], max, 1))
                break;
            io[0] = 0;
            if (kind == 2) {
                memcpy(io, (void *)q[2], max);
                io[max - 1] = 0;
                dlg_fresh = (int)(q[4] & 1);
                v = dlg_input(t, m, io, (int)max);
            } else {
                v = dlg_pick(t, io, (int)max);
                if (v)
                    grant(p, io);
            }
            if (v)
                memcpy((void *)q[2], io, strlen(io) + 1);
            break;
        }
        case 4:
            v = dlg_savechoice();
            break;
    }
    __asm__("cli");
    dlg_ticks += ticks - t0;
    return v;
}
/* ---------- Network: TCP and DNS stay in the kernel, everything above runs in the program
 * ---------- */
static proc_t *net_owner[NCON]; /* the program of each network connection */
static u64 netok[16]; /* packages the user allowed the internet in this session */
static int netokn;
static int net_allowed(proc_t *p) {
    if (p->sys || (p->lim & L_NET) || p->net > 0)
        return 1;
    if (p->net < 0)
        return 0;
    for (int i = 0; i < netokn; i++)
        if (netok[i] == p->hash) { /* the same package, not only the same name */
            p->net = 1;
            return 1;
        }
    char m[120];
    ksnprintf(
        m, 120,
        TR("\"%s\" möchte ins Internet. Erlauben?", "\"%s\" wants to use the internet. Allow?"),
        p->w ? p->w->title : p->name);
    u64 t0 = ticks;
    __asm__("sti");
    int y = dlg_confirm(TR("Internetzugang", "Internet access"), m);
    __asm__("cli");
    dlg_ticks += ticks - t0;
    p->net = y ? 1 : -1;
    if (y && netokn < 16)
        netok[netokn++] = p->hash;
    return y;
}
/* The microphone: like the internet, a program asks once; the answer holds for this run, a yes
 * for the package until Violyx is shut down. System programs (Voice notes) need not ask. */
static u64 micok[16];
static int micokn;
static int mic_allowed(proc_t *p) {
    if (p->sys || p->mic > 0)
        return 1;
    if (p->mic < 0)
        return 0;
    for (int i = 0; i < micokn; i++)
        if (micok[i] == p->hash) {
            p->mic = 1;
            return 1;
        }
    char m[120];
    ksnprintf(m, 120,
              TR("\"%s\" möchte das Mikrofon benutzen. Erlauben?",
                 "\"%s\" wants to use the microphone. Allow?"),
              p->w ? p->w->title : p->name);
    u64 t0 = ticks;
    __asm__("sti");
    int y = dlg_confirm(TR("Mikrofon", "Microphone"), m);
    __asm__("cli");
    dlg_ticks += ticks - t0;
    p->mic = y ? 1 : -1;
    if (y && micokn < 16)
        micok[micokn++] = p->hash;
    return y;
}
/* gives the program a network connection of its own, if one is free */
static int net_mine(proc_t *p) {
    int s = p->nslot - 1;
    if (s >= 0 && s < NCON && net_owner[s] == p)
        return 1;
    for (s = 0; s < NCON; s++)
        if (!net_owner[s]) {
            net_owner[s] = p;
            p->nslot = s + 1;
            return 1;
        }
    return 0;
}
static int net_slot(proc_t *p) { /* its connection, or -1 */
    int s = p->nslot - 1;
    return s >= 0 && s < NCON && net_owner[s] == p ? s : -1;
}
static void net_release(proc_t *p) {
    int s = net_slot(p);
    if (s >= 0) {
        tcp_end(s);
        dns_cancel(s);
        net_owner[s] = 0;
    }
    p->nslot = 0;
}
#define VE_BUSY  (-12)
#define VE_AGAIN (-13)
static long sys_net(proc_t *p, u64 op, u64 b, u64 c) {
    static char t[256];
    switch (op) {
        case 0: { /* status text, returns 1 when the network is ready */
            if (!uok(p, b, c, 1) || !c)
                return VE_INVAL;
            const char *s = net_status();
            u64 l = strlen(s);
            if (l >= c)
                l = c - 1;
            memcpy((void *)b, s, l);
            ((char *)b)[l] = 0;
            return net_ready();
        }
        case 1: /* start a name lookup */
            if (!ustr(p, b, t, 256))
                return VE_INVAL;
            if (!net_allowed(p))
                return VE_DENIED;
            if (!net_mine(p))
                return VE_BUSY;
            return dns_start(net_slot(p), t);
        case 2: { /* result of the lookup: 0 still running, 1 done (IPv4 in *c), <0 failed */
            if (net_slot(p) < 0 || !uok(p, c, 4, 1))
                return VE_INVAL;
            u32 ip = 0;
            int r = dns_poll(net_slot(p), &ip);
            if (r == 1)
                *(u32 *)c = ip;
            return r;
        }
        case 3: /* connect: b = IPv4, c = port; returns at once */
            if (!net_allowed(p))
                return VE_DENIED;
            if (!net_mine(p))
                return VE_BUSY;
            return tcp_start(net_slot(p), (u32)b, (u16)c);
        case 4: /* state: 0 connecting, 1 connected, <0 failed */
            if (net_slot(p) < 0)
                return VE_INVAL;
            return tcp_state(net_slot(p));
        case 5: /* send: bytes taken (0 = no room just now) */
            if (net_slot(p) < 0 || !uok(p, b, c, 0))
                return VE_INVAL;
            return tcp_send_nb(net_slot(p), (const void *)b, c > 65536 ? 65536 : c);
        case 6: /* receive: bytes, 0 = closed, VE_AGAIN = nothing yet */
            if (net_slot(p) < 0 || !uok(p, b, c, 1))
                return VE_INVAL;
            {
                int r = tcp_recv_nb(net_slot(p), (void *)b, c > 65536 ? 65536 : c);
                return r == -2 ? VE_AGAIN : r;
            }
        case 7: /* close and give the connection free for others */
            net_release(p);
            return 0;
        case 8: { /* ping b = IPv4, c = sequence; returns ms | ttl << 16, 1 = no answer */
            if (!net_allowed(p))
                return VE_DENIED;
            int ms = 0, ttl = 0;
            __asm__("sti");
            int r = net_ping((u32)b, (u16)c, &ms, &ttl);
            __asm__("cli");
            if (r < 0)
                return r == -2 ? VE_AGAIN : VE_IO;
            return r ? 1 : (long)ms | (long)ttl << 16;
        }
        case 9: { /* information line b into the buffer c (80 bytes): addresses of this computer,
                     only for the system programs */
            if (!p->sys)
                return VE_DENIED;
            if (!uok(p, c, 80, 1))
                return VE_INVAL;
            net_info((char *)c, 80, (int)b);
            return 0;
        }
    }
    return VE_INVAL;
}
/* ---------- Window control for programs ---------- */
static long win_control(proc_t *p, u64 op, u64 b, u64 c) {
    win_t *w = p->w;
    static char t[64];
    switch (op) {
        case 9: /* footer in the frame */
            if (!b) {
                w->foot[0] = 0;
                return 0;
            }
            if (!ustr(p, b, t, 64))
                return VE_INVAL;
            for (char *q = t; *q; q++)
                if ((u8)*q < 32)
                    *q = ' ';
            strlcpy_(w->foot, t, 64);
            return 0;
        case 10: /* text cursor at b, c; b < 0 hides it */
            p->ccur = (long)b >= 0;
            p->ccx = (int)b;
            p->ccy = (int)c;
            return 0;
        case 11: /* full screen without frame, menu bar and status line */
            w->full = b != 0;
            ui_render(); /* takes the new size at once */
            return 0;
        case 12: /* new size, centred */
            if (b < 10 || c < 3 || b > 1000 || c > 1000)
                return VE_INVAL;
            if (w->zoomed)
                win_zoom(w);
            win_resize(w, (int)b, (int)c);
            return 0;
        case 13: /* zoom: b = 1 toggles, 0 only asks */
            if (b)
                win_zoom(w);
            return w->zoomed;
        case 14: /* is the window in front? */
            return win_top() == w;
        case 15:
            win_raise(w);
            return 0;
        case 16: /* 1 keeps the violet colours, 0 follows the colour scheme */
            w->fixed = b != 0;
            return 0;
        case 17: /* no longer in the background */
            for (int i = 0; i < NBG; i++)
                if (bgp[i] == p)
                    bgp[i] = 0;
            p->bg = 0;
            return 0;
        case 18: /* screen colour of palette entry b as 0xRRGGBB */
            return (long)(ui_rgb((int)(b & 15)) & 0xFFFFFF);
        case 20: /* size of the screen in cells */
            return (long)W << 16 | H;
        case 22: /* a frame of its own: b = line | inactive line << 8 | background << 16 |
                    title << 24 in the 256 colours, 0 = the frame of the colour scheme */
            for (int i = 0; i < 4; i++) {
                u8 c = (u8)(b >> (i * 8));
                w->ownframe[i] = b && c < 16 ? 16 : c; /* the cube and the greys only */
            }
            return 0;
        case 21: /* 1: Ctrl+Arrows go to the program instead of moving the window */
            w->ownkeys = b != 0;
            return 0;
        case 23: /* 1: the menu (vx_menu) comes in UTF-8, with umlauts; Violyx before 0.5.2
                    answers VE_INVAL, so a program knows to write it in ASCII */
            w->umenu = b != 0;
            return 0;
        case 19: /* name of the program menu */
            if (!ustr(p, b, t, 20))
                return VE_INVAL;
            strlcpy_(w->aname, t, 20);
            return 0;
    }
    return VE_INVAL;
}
void proc_syscall(regs *r) {
    proc_t *p = cur;
    if (!p)
        return;
    u64 a = r->rdi, b = r->rsi, c = r->rdx;
    static char pa[VFS_PATH], pb[VFS_PATH];
    long v = VE_DENIED;
    if ((p->lim & L_RO) && (r->rax == 12 || (r->rax >= 14 && r->rax <= 16))) {
        r->rax = (u64)v; /* the viewer writes nothing */
        return;
    }
    switch (r->rax) {
        case 0:
            p->state = P_DONE;
            if (a == 134) { /* the stack guard of the program found damage */
                p->state = P_DEAD;
                ksnprintf(p->msg, 70,
                          TR("Programmfehler: Stapel beschädigt, beendet.",
                             "Program error: stack damaged, stopped."));
            }
            leave_(r);
            break;
        case 1: {
            int cw_ = b ? (int)b : p->cols, ch_ = b ? (int)c : p->rows;
            if (cw_ < 1 || cw_ > CMAX || ch_ < 1 || ch_ > RMAX) {
                v = VE_INVAL;
                break;
            }
            u64 n = (u64)cw_ * ch_ * 2;
            if (!uok(p, a, n, 0)) {
                v = VE_INVAL;
                break;
            }
            for (int y = 0; y < ch_; y++)
                for (int x = 0; x < cw_; x++) {
                    u16 q = ((u16 *)a)[y * cw_ + x];
                    p->cells[y * CMAX + x] =
                        (u32)(q & 255) | (u32)((q >> 8) & 15) << 8 | (u32)(q >> 12) << 16;
                }
            p->sc = cw_;
            p->sr = ch_;
            prog_dirty = 1;
            v = 0;
            break;
        }
        case 18: {
            int cw_ = (int)b, ch_ = (int)c;
            if (cw_ < 1 || cw_ > CMAX || ch_ < 1 || ch_ > RMAX) {
                v = VE_INVAL;
                break;
            }
            u64 n = (u64)cw_ * ch_ * 4;
            if (!uok(p, a, n, 0)) {
                v = VE_INVAL;
                break;
            }
            for (int y = 0; y < ch_; y++)
                memcpy(p->cells + y * CMAX, (u32 *)a + y * cw_, (u64)cw_ * 4);
            p->sc = cw_;
            p->sr = ch_;
            prog_dirty = 1;
            v = 0;
            break;
        }
        case 2:
            if (p->kh != p->kt) {
                v = 0;
                break;
            }
            r->rax = 0;
            p->state = P_WAIT;
            p->wake = (long)a < 0 ? ~0ull : ticks + (a + 9) / 10;
            leave_(r);
            break;
        case 3:
            if (p->kh == p->kt)
                v = -1;
            else {
                v = p->keys[p->kh];
                p->kh = (p->kh + 1) % 32;
            }
            break;
        case 4: {
            int cw_ = cw(p->w), ch_ = ch(p->w);
            if (cw_ > CMAX)
                cw_ = CMAX;
            if (ch_ > RMAX)
                ch_ = RMAX;
            v = (long)cw_ << 16 | ch_;
            break;
        }
        case 33: /* recording: a = 0 start input c (b: {int rate; char name[40]}), 1 read
                    (b: buffer, c: stereo frames), 2 stop, 3 name of input c into b (40 bytes;
                    0 = there is none). Only a program with a window, and the status line shows
                    REC as long as it runs. */
            if (!p->w) {
                v = VE_DENIED;
                break;
            }
            if (a == 0) {
                if (!uok(p, b, 44, 1)) {
                    v = VE_INVAL;
                    break;
                }
                if (!mic_allowed(p)) {
                    v = VE_DENIED;
                    break;
                }
                int r = 0;
                char nm[40];
                memset(nm, 0, sizeof nm); /* nothing of the kernel's stack to the program */
                v = rec_open(p, (int)c, &r, nm, sizeof nm);
                if (!v) {
                    *(int *)b = r;
                    memcpy((char *)b + 4, nm, 40);
                }
            } else if (a == 1) {
                if (c > 48000 * 8 || !uok(p, b, c * 4, 1)) {
                    v = VE_INVAL;
                    break;
                }
                v = rec_read(p, (short *)b, (u32)c);
            } else if (a == 2) {
                rec_close(p);
                v = 0;
            } else if (a == 3) {
                char nm[40];
                memset(nm, 0, sizeof nm);
                if (!uok(p, b, 40, 1)) {
                    v = VE_INVAL;
                    break;
                }
                v = rec_name((int)c, nm, sizeof nm);
                if (v)
                    memcpy((void *)b, nm, 40);
            } else
                v = VE_INVAL;
            break;
        case 32: /* free space on the drive of a path */
            v = upath(p, a, pa) ? fsx_free(pa) : VE_DENIED;
            break;
        case 31: /* append to the end of an existing file, in parts of up to 1 MB */
            if (!upath(p, a, pa) || bootfiles(pa)) {
                v = VE_DENIED;
                break;
            }
            if (c > (1u << 20) || !uok(p, b, c, 0)) {
                v = VE_INVAL;
                break;
            }
            __asm__("sti");
            v = fsx_append(pa, (void *)b, c, fs_now());
            __asm__("cli");
            break;
        case 26: { /* part of a file: b points to {buffer, offset, length} */
            u64 q[3];
            if (!upath(p, a, pa)) {
                v = VE_DENIED;
                break;
            }
            if (!uok(p, b, sizeof q, 0)) {
                v = VE_INVAL;
                break;
            }
            memcpy(q, (void *)b, sizeof q);
            if (q[2] > (512u << 10))
                q[2] = 512u << 10; /* small parts keep the rest of the system running */
            if (!uok(p, q[0], q[2], 1)) {
                v = VE_INVAL;
                break;
            }
            __asm__("sti");
            v = fsx_read_at(pa, (void *)q[0], q[1], q[2]);
            __asm__("cli");
            break;
        }
        case 25: { /* program menu in the menu bar: "item|item|item" */
            static char t[1024];
            if (!p->w)
                break;
            int utf = p->sys || p->lim || p->w->umenu;
            if (ustr(p, a, t, utf ? sizeof t : 400)) {
                t[399] = 0; /* other programs: ASCII, up to 400 characters (with submenus) */
                for (char *q = t; *q; q++)
                    if ((u8)*q < 32 || (u8)*q > 126)
                        *q = '?';
                strlcpy_(p->w->amenu, t, 400);
                if (utf && ustr(p, a, p->w->amenu, sizeof p->w->amenu)) { /* UTF-8 */
                    u8 *q = (u8 *)p->w->amenu;
                    while (*q) { /* control characters and broken sequences become ? */
                        int n = *q < 0x80 ? 1 : (*q >> 5) == 6 ? 2 : (*q >> 4) == 14 ? 3 : (*q >> 3) == 30 ? 4 : 0;
                        int ok = n > 0 && !(n == 1 && *q < 32);
                        for (int k = 1; ok && k < n; k++)
                            if ((q[k] & 0xC0) != 0x80)
                                ok = 0;
                        if (!ok) {
                            *q++ = '?';
                            continue;
                        }
                        q += n;
                    }
                }
                if (!p->w->aname[0])
                    strlcpy_(p->w->aname, p->w->title, 20);
                v = 0;
            } else
                v = VE_INVAL;
            break;
        }
        case 5: {
            static char t[40];
            if (ustr(p, a, t, 40)) {
                win_title(p->w, t);
                v = 0;
            } else
                v = VE_INVAL;
            break;
        }
        case 22:
            if (!p->w)
                break;
            if (!a) { /* every program plays on a channel of its own */
                v = snd_stream(p, 0, 0);
                break;
            }
            if (b > 65536 || !uok(p, a, b * 4, 0)) {
                v = VE_INVAL;
                break;
            }
            v = snd_stream(p, (const short *)a, (u32)b);
            break;
        case 23:
            if (!p->w)
                break;
            v = 0;
            switch (a) {
                case 0:
                    snd_stream_flush(p);
                    break;
                case 1:
                    v = (long)snd_stream_pos(p);
                    break;
                case 2:
                    for (int i = 0; i < NBG; i++)
                        if (!bgp[i] || bgp[i] == p) {
                            bgp[i] = p;
                            p->bg = 1;
                            break;
                        }
                    break;
                case 3:
                    p->esc = (int)b;
                    break;
                case 8:
                    p->f1 = (int)b;
                    break;
                case 4:
                    if ((long)b >= 0 && (b > 1000 || c > 1000))
                        v = VE_INVAL;
                    else
                        win_place(p->w, -1, -1, (int)b, (int)c);
                    break;
                case 5: /* back to full size: first the normal size of the package, so
                           F5 later returns to a usable window and not to the mini size */
                    if (p->w->zoomed)
                        break;
                    win_resize(p->w, p->cols, p->rows);
                    win_zoom(p->w);
                    break;
                case 6:
                    snd_stream_gain(p, (int)b, (int)c);
                    break;
                case 7:
                    snd_stream_pause(p, (int)b);
                    break;
                default:
                    v = win_control(p, a, b, c);
            }
            break;
        case 24: { /* Picture for pixel cells: width divisible by 4, height by 8, 256 colours per
                      pixel. Bits 16-20 of c choose one of 32 slots. */
            int iw = (int)b, ih = (int)(c & 0xFFFF), sl = (int)((c >> 16) & 31);
            if (!p->w || iw < 4 || ih < 8 || iw > 960 || ih > 800 || (iw & 3) || (ih & 7) ||
                !uok(p, a, (u64)iw * ih, 0)) {
                v = VE_INVAL;
                break;
            }
            u64 need = (u64)iw * ih, have = p->im[sl].px ? p->im[sl].cap : 0;
            if (have < need) {
                if (p->imbytes - have + need > IMGMAX) {
                    v = VE_NOSPC;
                    break;
                }
                p->imbytes -= have;
                kfree(p->im[sl].px);
                p->im[sl].px = kmalloc(need);
                p->im[sl].w = p->im[sl].h = 0;
                p->im[sl].cap = 0;
                if (!p->im[sl].px) {
                    v = VE_NOMEM;
                    break;
                }
                p->im[sl].cap = need;
                p->imbytes += need;
            }
            memcpy(p->im[sl].px, (void *)a, (u64)iw * ih);
            p->im[sl].w = iw;
            p->im[sl].h = ih;
            p->im[sl].gid = gfx_newid();
            p->dirty = 1;
            prog_dirty = 1;
            v = 0;
            break;
        }
        case 34: /* screen saver: a = 0 asks the size of the picture (width << 16 | height), else
                    a picture of b x c pixels in the 256 colours, stretched to the screen */
            if (!p->saver)
                v = VE_DENIED;
            else if (!a)
                v = saver_size();
            else if ((long)b < 1 || (long)c < 1 || b > 4096 || c > 4096 || !uok(p, a, b * c, 0))
                v = VE_INVAL;
            else {
                saver_frame((const u8 *)a, (int)b, (int)c);
                v = 0;
            }
            break;
        case 27: { /* folder listing with sizes: u64 size, u8 folder, name, 0 */
            if (!upath(p, a, pa)) {
                v = VE_DENIED;
                break;
            }
            if (!uok(p, b, c, 1)) {
                v = VE_INVAL;
                break;
            }
            lc_t l = {(u8 *)b, 0, c};
            __asm__("sti");
            v = fsx_list(pa, lcb2, &l);
            __asm__("cli");
            if (!v)
                v = (long)l.n;
            break;
        }
        case 28:
            v = sys_dialog(p, a, b);
            break;
        case 29:
            v = sys_net(p, a, b, c);
            break;
        case 30:
            v = sys_service(p, a, b, c);
            break;
        case 21:
            snd_tone_pan((int)a, (int)b, (int)(c & 255), (int)((c >> 8) & 15),
                         (int)((c >> 16) & 0xFFFF), (int)((c >> 32) & 3));
            v = 0;
            break;
        case 6:
            v = fs_now();
            break;
        case 7:
            v = (long)(ticks * 10);
            break;
        case 8: {
            u64 inc = (a + 4095) & ~4095ull, mh = (p->lim & L_RUN) ? MAXHEAP_CC : MAXHEAP;
            if (inc > mh || p->brk - p->hbase + inc > mh) {
                v = -1;
                break;
            }
            v = (long)p->brk;
            u64 e = p->brk + inc, o = p->brk;
            for (; o < e; o += 4096)
                if (!map_page(p->root, o, PTE_W | PTE_NX)) {
                    v = -1;
                    break;
                }
            p->brk = o;
            break;
        }
        case 9: /* held keys only for the window in front and only while no menu or dialog of
                   the system is open: otherwise a program could follow what is typed elsewhere */
            v = ui_keys_free && p->w && win_top() == p->w ? key_down((u8)a) : 0;
            break;
        case 10:
            v = cfg_lang;
            break;
        case 11:
            if (!upath(p, a, pa)) {
                v = VE_DENIED;
                break;
            }
            if (!uok(p, b, c, 1)) {
                v = VE_INVAL;
                break;
            }
            __asm__("sti");
            v = fsx_read(pa, (void *)b, c);
            __asm__("cli");
            break;
        case 12:
            if (!upath(p, a, pa) || bootfiles(pa)) {
                v = VE_DENIED;
                break;
            }
            if (!uok(p, b, c, 0)) {
                v = VE_INVAL;
                break;
            }
            __asm__("sti");
            v = fsx_write(pa, (void *)b, c, fs_now());
            __asm__("cli");
            break;
        case 13: {
            if (!upath(p, a, pa)) {
                v = VE_DENIED;
                break;
            }
            if (!uok(p, b, 16, 1)) {
                v = VE_INVAL;
                break;
            }
            vfs_ent e;
            __asm__("sti");
            v = fsx_stat(pa, &e);
            __asm__("cli");
            if (!v) {
                ((u64 *)b)[0] = e.size;
                ((u64 *)b)[1] = (u64)e.dir;
            }
            break;
        }
        case 14:
            if (!upath(p, a, pa) || bootfiles(pa)) {
                v = VE_DENIED;
                break;
            }
            __asm__("sti");
            v = fsx_mkdir(pa, fs_now());
            __asm__("cli");
            break;
        case 15:
            if (!upath(p, a, pa)) {
                v = VE_DENIED;
                break;
            }
            if (!strcmp(pa, p->base) || keep(p, pa) || above_boot(pa)) {
                v = VE_DENIED;
                break;
            }
            __asm__("sti");
            v = fsx_remove(pa);
            __asm__("cli");
            break;
        case 16:
            if (!upath(p, a, pa) || !upath(p, b, pb)) {
                v = VE_DENIED;
                break;
            }
            if (!strcmp(pa, p->base) || keep(p, pa) || keep(p, pb) || above_boot(pa) ||
                bootfiles(pb)) {
                v = VE_DENIED;
                break;
            }
            __asm__("sti");
            v = fsx_rename(pa, pb);
            __asm__("cli");
            break;
        case 17: {
            if (!upath(p, a, pa)) {
                v = VE_DENIED;
                break;
            }
            if (!uok(p, b, c, 1)) {
                v = VE_INVAL;
                break;
            }
            lc_t l = {(u8 *)b, 0, c};
            __asm__("sti");
            v = fsx_list(pa, lcb, &l);
            __asm__("cli");
            if (!v)
                v = (long)l.n;
            break;
        }
        default:
            v = VE_INVAL;
    }
    r->rax = (u64)v;
}
int prog_dirty; /* a program has drawn: the screen should be drawn again */
/* ---------- Window ---------- */
static void pw_draw(win_t *w) {
    proc_t *p = w->st;
    if (cw(w) != p->lw || ch(w) != p->lh) { /* new size: wake the program so it draws again */
        p->lw = cw(w);
        p->lh = ch(w);
        if (p->state == P_WAIT)
            p->wake = 0;
    }
    cfill(w, AT(C_VOID, C_LAV));
    int of = ui_fixed;
    int ox = (cw(w) - p->sc) / 2, oy = (ch(w) - p->sr) / 2;
    if (ox < 0)
        ox = 0;
    if (oy < 0)
        oy = 0;
    for (int y = 0; y < p->sr && y < ch(w); y++)
        for (int x = 0; x < p->sc && x < cw(w); x++) {
            u32 c = p->cells[y * CMAX + x];
            if (c >> 31) {
                int ix = (c >> 8) & 255, iy = (c >> 16) & 127, sl = (c >> 23) & (NIMG - 1);
                ui_fixed = w->fixed | (c & 1);
                if (p->im[sl].px && ix < p->im[sl].w / 4 && iy < p->im[sl].h / 8)
                    cputg(w, ox + x, oy + y, p->im[sl].gid, p->im[sl].px, p->im[sl].w, ix, iy);
                else
                    cput8(w, ox + x, oy + y, ' ', 0, 0);
                continue;
            }
            ui_fixed = w->fixed | ((c >> 24) & 1); /* bit 24: this cell keeps the violet colours */
            cput8(w, ox + x, oy + y, (u8)c, (u8)(c >> 8), (u8)(c >> 16));
        }
    ui_fixed = of;
    if (p->ccur && p->ccx >= 0 && p->ccy >= 0 && p->ccx < cw(w) && p->ccy < ch(w)) {
        w->cur = 1;
        w->cx = ox + p->ccx;
        w->cy = oy + p->ccy;
    }
    if (p->state == P_DEAD) {
        ctext(w, 1, 0, AT(C_VOID, C_HOT), p->msg);
        ctext(w, 1, 1, AT(C_VOID, C_LAV),
              TR("Esc schließt das Fenster.", "Esc closes the window."));
    }
}
static void pw_step(win_t *w) {
    proc_t *p = w->st;
    if (p->state == P_RUN || (p->state == P_WAIT && (p->kh != p->kt || ticks >= p->wake))) {
        p->state = P_RUN;
        proc_run(p);
    }
    if (p->state == P_DONE)
        win_close(w);
}
static void pw_key(win_t *w, key_t k) {
    pkey_add(w->st, (u32)k.key | (u32)k.mods << 16);
}
static int runnable(proc_t *p) {
    return p->state == P_RUN || (p->state == P_WAIT && (p->kh != p->kt || ticks >= p->wake));
}
/* Closing: a program that asked for it (mode 2) gets Esc and runs at once until it has ended or
 * waits for the user again. So it can ask about unsaved changes, also when switching off. */
/* A program that keeps refusing (three times within ten seconds) can be ended anyway: no program
 * may stay on the screen against the will of the user, also not in full screen. */
static int refused(proc_t *p) {
    if (ticks - p->cl_t > 1000)
        p->cl_n = 0;
    p->cl_t = ticks;
    if (++p->cl_n < 3)
        return 0;
    p->cl_n = 0;
    char m[120];
    ksnprintf(m, 120,
              TR("\"%s\" lässt sich nicht schließen. Sofort beenden? Nicht Gespeichertes geht "
                 "verloren.",
                 "\"%s\" does not close. End it now? Anything not saved is lost."),
              p->w ? p->w->title : p->name);
    return dlg_confirm(TR("Programm beenden", "End program"), m);
}
static int pw_close(win_t *w) {
    proc_t *p = w->st;
    if (p->state > P_WAIT)
        return 1;
    if (p->esc == 2) {
        if (cur)
            return 0;
        pkey_add(p, K_ESC | (ui_quitting ? 8u << 16 : 0)); /* 8: switching off */
        u64 end = ticks + 300;
        while (p->state <= P_WAIT && ticks < end) {
            if (p->state == P_WAIT && p->kh == p->kt)
                break; /* it has taken Esc and waits again: it stays open */
            if (runnable(p)) {
                p->state = P_RUN;
                u64 d0 = dlg_ticks;
                proc_run(p);
                end += dlg_ticks - d0; /* time in a dialog does not count, busy time does */
            } else
                idle();
        }
        return p->state > P_WAIT || refused(p);
    }
    if (p->esc && !ui_quitting) {
        pkey_add(p, K_ESC);
        return refused(p);
    }
    return 1;
}
/* 1 while a program runs: its dialogs must not start other programs */
int prog_active(void) {
    return cur != 0;
}
void prog_bg(void) {
    if (cur)
        return;
    for (int i = 0; i < NBG; i++) {
        proc_t *p = bgp[i];
        if (p && runnable(p)) {
            p->state = P_RUN;
            proc_run(p);
        }
    }
}
static proc_t *single_p[24];
static void pw_free(win_t *w) {
    proc_t *p = w->st;
    for (int i = 0; i < NIMG; i++)
        kfree(p->im[i].px);
    net_release(p);
    rec_close(p); /* a recording ends with its program */
    if (p->bi >= 0 && single_p[p->bi] == p)
        single_p[p->bi] = 0;
    snd_stream_close(p); /* its sound ends with it, the channel is free again */
    if (p->bg) {
        for (int i = 0; i < NBG; i++)
            if (bgp[i] == p)
                bgp[i] = 0;
    }
    as_free(p->root);
    kfree(p->cells);
    kfree(p);
}
static const app_t pw_app = {pw_draw, pw_key, pw_step, pw_close, pw_free, pw_step};
/* 1 for windows of Violyx itself: the kernel's, the system programs' and the built-in packages' */
int prog_builtin(win_t *w) {
    if (w->app != &pw_app)
        return 1;
    proc_t *p = w->st;
    return p->sys || p->bi >= 0;
}
/* Version and author of an installed package a window belongs to; 0 for Violyx's own programs and
 * the built-in packages, which carry the version of the system */
const char *prog_version(win_t *w, const char **author) {
    if (w->app != &pw_app)
        return 0;
    proc_t *p = w->st;
    if (p->sys || p->bi >= 0 || !p->ver[0])
        return 0;
    if (author)
        *author = p->author;
    return p->ver;
}
int prog_wants(win_t *w, int key) {
    if (w->app != &pw_app)
        return 0;
    proc_t *p = w->st;
    return key == K_F1 && p->f1 && p->state <= P_WAIT;
}
static proc_t *lastp;
static int load(const u8 *b, u64 n, const char *base) {
    const vpk_h *h = (const vpk_h *)b;
    const u8 *el = b + VPK_HDR;
    u64 en = h->elf, entry;
    seg_t s[8];
    int ns;
    if (!elf_check(el, en, &entry, s, &ns))
        return VE_FORMAT;
    if (win_full()) /* said before anything is taken, and only once */
        return VE_MANYWIN;
    proc_t *p = kmalloc(sizeof *p);
    if (!p)
        return VE_NOMEM;
    memset(p, 0, sizeof *p);
    p->hash = 0xcbf29ce484222325ull; /* FNV-1a over the whole package */
    for (u64 i = 0; i < n; i++)
        p->hash = (p->hash ^ b[i]) * 0x100000001b3ull;
    p->cells = kmalloc(CMAX * RMAX * 4);
    void *rt = pg_alloc();
    if (!p->cells || !rt) {
        if (rt)
            pg_put(rt);
        kfree(p->cells);
        kfree(p);
        return VE_NOMEM;
    }
    p->root = phys(rt);
    p->cols = h->cols;
    p->rows = h->rows;
    for (int i = 0; i < CMAX * RMAX; i++)
        p->cells[i] = (u32)' ' | (u32)C_LAV << 8 | (u32)C_VOID << 16;
    p->sc = h->cols;
    p->sr = h->rows;
    for (int i = 0; i < ns; i++) {
        seg_t *q = &s[i];
        u64 fl = ((q->flags & 2) ? PTE_W : 0) | ((q->flags & 1) ? 0 : PTE_NX);
        for (u64 o = 0; o < q->memsz; o += 4096) {
            u8 *pg = map_page(p->root, q->vaddr + o, fl);
            if (!pg)
                goto oom;
            if (o < q->filesz) {
                u64 k = q->filesz - o;
                if (k > 4096)
                    k = 4096;
                memcpy(pg, el + q->off + o, k);
            }
        }
    }
    /* Stack and heap start at places chosen by chance (ASLR), so an attack cannot know in advance
     * where the data of a program lies: the stack somewhere in 496 MB below its old place, the
     * heap up to 16 MB later, and the stack pointer anywhere in the first 4 KB */
    p->stk = USTACK - (u64)(net_rand() % 0x1F000u) * 4096;
    for (u64 o = 0; o < USTKSZ; o += 4096)
        if (!map_page(p->root, p->stk + o, PTE_W | PTE_NX))
            goto oom;
    p->hbase = UHEAP + (u64)(net_rand() % 4096u) * 4096;
    p->brk = p->hbase;
    p->fx = (u8 *)(((u64)p->fxraw + 15) & ~15ull);
    memset(p->fx, 0, 512);
    p->fx[0] = 0x7F;
    p->fx[1] = 3;
    p->fx[24] = 0x80;
    p->fx[25] = 0x1F;
    p->r.rip = entry;
    p->r.rsp = p->stk + USTKSZ - 16 - (u64)(net_rand() % 256u) * 16;
    p->r.cs = 0x23;
    p->r.ss = 0x1B;
    p->r.rflags = 0x202;
    strlcpy_(p->name, h->name, 24);
    strlcpy_(p->base, base, VFS_PATH);
    strlcpy_(p->ver, h->version, 12);
    strlcpy_(p->author, h->author, 32);
    p->bi = -1;
    p->state = P_RUN;
    lastp = p;
    /* the built-in programs carry German titles; in English their window starts with the English
     * one (most programs set their own title soon after, the image viewer only once the picture
     * is decoded) */
    static const char *const tt[][2] = {
        {"Rechner", "Calculator"},   {"Kalender", "Calendar"},    {"Uhr", "Clock"},
        {"Sprachnotizen", "Voice notes"}, {"Schreiben", "Write"}, {"Bildbetrachter", "Image viewer"},
        {"Malen", "Paint"},    {"Dateien", "Files"},        {"Konsole", "Console"},
        {"Aktualisieren", "Update"}};
    const char *title = h->title;
    if (cfg_lang)
        for (unsigned i = 0; i < sizeof tt / sizeof tt[0]; i++)
            if (!strcmp(title, tt[i][0]))
                title = tt[i][1];
    p->w = win_open(title, (80 - h->cols - 2) / 2, 1 + (21 - h->rows) / 2, h->cols + 2,
                    h->rows + 2, &pw_app, p);
    if (!p->w)
        goto oom;
    p->w->fixed = 1; /* programs keep their own (violet) colours */
    return 0;
oom:
    as_free(p->root);
    kfree(p->cells);
    kfree(p);
    return VE_NOMEM; /* the memory of the computer is used up (no disk is full here) */
}
/* Reads and checks a package */
static u8 *pkg_read(const char *path, u64 *n, int *err) {
    vfs_ent e;
    int r = fsx_stat(path, &e);
    if (r) {
        *err = r;
        return 0;
    }
    if (e.dir || e.size > VPK_MAX || e.size < VPK_HDR + 64) {
        *err = VE_FORMAT;
        return 0;
    }
    u8 *b = kmalloc(e.size + 1);
    if (!b) {
        *err = VE_NOMEM;
        return 0;
    }
    int64_t l = fsx_read(path, b, e.size);
    if (l < 0) {
        *err = (int)l;
        kfree(b);
        return 0;
    }
    u64 en;
    seg_t s[8];
    int ns;
    if (!vpk_check(b, (u64)l) || !elf_check(b + VPK_HDR, (u64)l - VPK_HDR, &en, s, &ns)) {
        kfree(b);
        *err = VE_FORMAT;
        return 0;
    }
    *n = (u64)l;
    return b;
}
int prog_run_file(const char *path, const char *base) {
    u64 n;
    int e = 0;
    u8 *b = pkg_read(path, &n, &e);
    if (!b)
        return e;
    if (vpk_kind(b) == 1) { /* a screen saver: shown once in the next turn of the interface */
        kfree(b);
        strlcpy_(saver_try, path, VFS_PATH);
        return 0;
    }
    e = load(b, n, base ? base : fsx_home());
    kfree(b);
    return e;
}
static int safe_name(const char *s) {
    if (!*s || strlen(s) > 23)
        return 0;
    for (; *s; s++)
        if (!((*s >= 'a' && *s <= 'z') || (*s >= '0' && *s <= '9') || *s == '-' || *s == '_'))
            return 0;
    return 1;
}
/* Built-in programs: packages like the ones from the SDK, only already inside the kernel. The
 * system programs among them may use the whole file system and the system services; everything
 * else about them is as protected as any other program. */
#include "apps.h"
#define K_OPEN 0x1BE /* a running single program got a new file or address (svc 1 reads it) */
static const struct {
    const char *name;
    const u8 *d;
    u64 n;
    u8 sys, single, lim;
} builtin[] = {{"snake", pkg_snake, sizeof pkg_snake, 0, 0, 0},
               {"bricks", pkg_bricks, sizeof pkg_bricks, 0, 0, 0},
               {"novastrike", pkg_novastrike, sizeof pkg_novastrike, 0, 0, 0},
               {"xzn", pkg_xzn, sizeof pkg_xzn, 0, 1, 0},
               {"pong", pkg_pong, sizeof pkg_pong, 0, 0, 0},
               {"invaders", pkg_invaders, sizeof pkg_invaders, 0, 0, 0},
               {"chomp", pkg_chomp, sizeof pkg_chomp, 0, 0, 0},
               {"mines", pkg_mines, sizeof pkg_mines, 0, 0, 0},
               {"cc", pkg_cc, sizeof pkg_cc, 0, 0, L_LIM | L_ARGS | L_RUN},
               {"basic", pkg_basic, sizeof pkg_basic, 0, 0, L_LIM | L_ARGS},
               {"calc", pkg_calc, sizeof pkg_calc, 1, 0, 0},
               {"calendar", pkg_calendar, sizeof pkg_calendar, 1, 1, 0},
               {"clock", pkg_clock, sizeof pkg_clock, 1, 1, 0},
               {"voice", pkg_voice, sizeof pkg_voice, 1, 1, 0},
               {"write", pkg_write, sizeof pkg_write, 1, 0, 0},
               {"view", pkg_view, sizeof pkg_view, 0, 0, L_LIM | L_RO | L_WALL},
               {"paint", pkg_paint, sizeof pkg_paint, 1, 1, 0},
               {"files", pkg_files, sizeof pkg_files, 1, 0, 0},
               {"commands", pkg_commands, sizeof pkg_commands, 1, 0, 0},
               {"web", pkg_web, sizeof pkg_web, 0, 1, L_LIM | L_NET | L_INST},
               {"update", pkg_update, sizeof pkg_update, 1, 1, 0}};
#define NBUILT ((int)(sizeof builtin / sizeof builtin[0]))
static int is_builtin(const char *n) {
    for (int i = 0; i < NBUILT; i++)
        if (!strcmp(builtin[i].name, n))
            return 1;
    return 0;
}
static int run_builtin(int i, const char *arg) {
    if (builtin[i].single && single_p[i] && single_p[i]->w) {
        proc_t *o = single_p[i];
        win_raise(o->w);
        if (arg && *arg) {
            strlcpy_(o->arg, arg, VFS_PATH);
            pkey_add(o, K_OPEN);
        }
        return 0;
    }
    char d[VFS_PATH];
    if (builtin[i].sys)
        strlcpy_(d, "/system", VFS_PATH);
    else if (builtin[i].lim & L_NET) { /* the browser: bookmarks, history and cookies */
        strlcpy_(d, "/system/browser", VFS_PATH);
        if (fs_ok())
            fsx_mkdir(d, fs_now());
    } else if (builtin[i].lim) { /* the viewer: the folder of the picture, for the next one;
                                    the compiler: the folder of the source file */
        strlcpy_(d, fsx_home(), VFS_PATH);
        if (arg && (arg[0] == '/' || (arg[0] == '"' && arg[1] == '/'))) {
            const char *a = arg[0] == '"' ? arg + 1 : arg;
            strlcpy_(d, a, VFS_PATH);
            if (builtin[i].lim & L_ARGS) /* only the first word, up to a space or quote */
                for (char *q = d; *q; q++)
                    if (*q == (arg[0] == '"' ? '"' : ' ')) {
                        *q = 0;
                        break;
                    }
            char *s = strrchr(d, '/');
            if (s)
                s[s == d] = 0;
            else
                strlcpy_(d, fsx_home(), VFS_PATH);
        }
    } else {
        ksnprintf(d, VFS_PATH, "/programs/%s/data", builtin[i].name);
        if (fs_ok()) {
            char a[VFS_PATH];
            ksnprintf(a, VFS_PATH, "/programs/%s", builtin[i].name);
            fsx_mkdir("/programs", fs_now());
            fsx_mkdir(a, fs_now());
            fsx_mkdir(d, fs_now());
        }
    }
    int r = vpk_check(builtin[i].d, builtin[i].n) ? load(builtin[i].d, builtin[i].n, d) : VE_FORMAT;
    if (r)
        return r;
    proc_t *p = lastp;
    p->bi = i;
    p->sys = builtin[i].sys;
    p->lim = builtin[i].lim;
    /* the tools of the system follow the colour scheme from the start, not only once they have
     * drawn for the first time (the image viewer decodes first); the games keep their violet */
    if ((builtin[i].sys || builtin[i].lim) && p->w)
        p->w->fixed = 0;
    if (arg) {
        strlcpy_(p->arg, arg, VFS_PATH);
        if (p->lim && !(p->lim & (L_NET | L_ARGS)) && arg[0] == '/')
            grant(p, arg); /* the picture itself, also when it lies in / */
    }
    if (builtin[i].single)
        single_p[i] = p;
    if (!cur) { /* first steps at once: the window shows its real title and content */
        proc_run(p);
        if (p->state == P_DONE)
            win_close(p->w);
    }
    return 0;
}
/* Starts a built-in program by name, with a file or address or without (0) */
int prog_open(const char *name, const char *arg) {
    for (int i = 0; i < NBUILT; i++)
        if (!strcmp(builtin[i].name, name)) {
            int r = run_builtin(i, arg);
            if (r)
                dlg_msg(name, vfs_errstr(r, cfg_lang));
            return r;
        }
    return VE_NOENT;
}
void app_snake(void) {
    prog_open("snake", 0);
}
void app_bricks(void) {
    prog_open("bricks", 0);
}
void app_novastrike(void) {
    prog_open("novastrike", 0);
}
void app_xzn(void) {
    prog_open("xzn", 0);
}
void app_pong(void) {
    prog_open("pong", 0);
}
void app_invaders(void) {
    prog_open("invaders", 0);
}
void app_chomp(void) {
    prog_open("chomp", 0);
}
void app_mines(void) {
    prog_open("mines", 0);
}
void app_calc(void) {
    prog_open("calc", 0);
}
void app_calendar(void) {
    prog_open("calendar", 0);
}
void app_clock(void) {
    prog_open("clock", 0);
}
void app_voice(void) {
    prog_open("voice", 0);
}
void app_write(const char *file) {
    prog_open("write", file);
}
void app_view(const char *file) {
    prog_open("view", file);
}
void app_paint(void) {
    prog_open("paint", 0);
}
void app_files(void) {
    prog_open("files", 0);
}
void app_shell(void) {
    prog_open("commands", 0);
}
void app_update(const char *file) {
    prog_open("update", file);
}
void app_web(void) {
    prog_open("web", 0);
}
void web_app_open(const char *url) {
    prog_open("web", url);
}
int prog_run(const char *name) {
    if (!safe_name(name))
        return VE_INVAL;
    if (is_builtin(name)) /* the built-in programs start by name too */
        return prog_open(name, 0);
    char a[VFS_PATH], d[VFS_PATH];
    ksnprintf(a, VFS_PATH, "/programs/%s/app.vpk", name);
    ksnprintf(d, VFS_PATH, "/programs/%s/data", name);
    fsx_mkdir(d, fs_now());
    return prog_run_file(a, d);
}
void *prog_saver_start(const char *name) {
    /* the name of an installed one, or the path of a package that is only being tried */
    if ((name[0] != '/' && (!safe_name(name) || is_builtin(name))) || cur)
        return 0;
    char a[VFS_PATH], d[VFS_PATH];
    if (name[0] == '/') {
        strlcpy_(a, name, VFS_PATH);
        strlcpy_(d, fsx_home(), VFS_PATH);
    } else {
        ksnprintf(a, VFS_PATH, "/programs/%s/app.vpk", name);
        ksnprintf(d, VFS_PATH, "/programs/%s/data", name);
    }
    u64 n;
    int e = 0;
    u8 *b = pkg_read(a, &n, &e);
    if (!b)
        return 0;
    if (vpk_kind(b) != 1) {
        kfree(b);
        return 0;
    }
    fsx_mkdir(d, fs_now());
    e = load(b, n, d);
    kfree(b);
    if (e)
        return 0;
    lastp->saver = 1;
    return lastp;
}
/* 1 it ran, 0 it waits, -1 it has ended */
int prog_saver_step(void *h) {
    proc_t *p = h;
    int ran = 0;
    if (runnable(p)) {
        p->state = P_RUN;
        proc_run(p);
        ran = 1;
    }
    return p->state > P_WAIT ? -1 : ran;
}
void prog_saver_stop(void *h) {
    proc_t *p = h;
    if (p->state <= P_WAIT)
        p->state = P_DONE;
    win_close(p->w);
}
int prog_install(const char *path) {
    if (!fs_ok())
        return VE_NOFS;
    u64 n;
    int e = 0;
    u8 *b = pkg_read(path, &n, &e);
    if (!b)
        return e;
    const vpk_h *h = (const vpk_h *)b;
    char q[72], t[VFS_PATH], a[VFS_PATH];
    if (is_builtin(h->name)) { /* it would never show up next to the built-in one */
        char m[120];
        ksnprintf(m, sizeof m,
                  TR("Den Namen \"%s\" hat schon ein eingebautes Programm. Gib der Datei einen anderen Namen.",
                     "The name \"%s\" belongs to a built-in program. Give the file another name."),
                  h->name);
        dlg_msg(TR("Programm installieren", "Install program"), m);
        kfree(b);
        return VE_DENIED;
    }
    ksnprintf(q, 72, TR("%s %s installieren?", "Install %s %s?"), h->title, h->version);
    ksnprintf(t, VFS_PATH, "/programs/%s", h->name);
    ksnprintf(a, VFS_PATH, "%s/app.vpk", t);
    vfs_ent v;
    int sv = vpk_kind(b) == 1;
    const char *ti = !fsx_stat(t, &v) ? (sv ? TR("Bildschirmschoner ersetzen", "Replace screen saver")
                                            : TR("Programm ersetzen", "Replace program"))
                     : sv ? TR("Bildschirmschoner installieren", "Install screen saver")
                          : TR("Programm installieren", "Install program");
    if (!dlg_confirm(ti, q)) {
        kfree(b);
        return VE_DENIED;
    }
    fsx_mkdir("/programs", fs_now());
    fsx_mkdir(t, fs_now());
    e = fsx_write(a, b, n, fs_now());
    char nm[24], tt[24];
    strlcpy_(nm, h->name, 24);
    strlcpy_(tt, h->title, 24);
    kfree(b);
    if (e || !sv)
        return e;
    /* a screen saver: chosen right away, if wanted. 1 tells the caller that it was one. */
    ksnprintf(q, 72, TR("\"%s\" gleich als Bildschirmschoner verwenden?",
                        "Use \"%s\" as screen saver now?"), tt);
    if (dlg_confirm(TR("Bildschirmschoner", "Screen saver"), q))
        saver_choose(nm);
    else
        dlg_msg(TR("Bildschirmschoner", "Screen saver"),
                TR("Installiert. Du findest ihn in den Einstellungen unter Bildschirmschoner.",
                   "Installed. You find it in the settings under Screen saver."));
    return 1;
}
/* A BASIC program as a program of its own: the interpreter (the built-in package "basic") with
 * the name, title and size of the program in its header and marked as installed, and the
 * program itself as main.bas in its data folder, where the interpreter finds it when it starts.
 * Title and size come from TITLE/TITEL "..." and SCREEN/FENSTER c, r in the program. */
static int word_at(const char *s, const char *w) { /* w at s, upper or lower case, then not a letter */
    for (; *w; s++, w++)
        if ((*s >= 'a' && *s <= 'z' ? *s - 32 : *s) != *w)
            return 0;
    return !((*s >= 'A' && *s <= 'Z') || (*s >= 'a' && *s <= 'z') || *s == '$');
}
int prog_install_basic(const char *path, const u8 *icon) {
    if (!fs_ok())
        return VE_NOFS;
    vfs_ent e;
    int r = fsx_stat(path, &e);
    if (r)
        return r;
    if (e.dir || e.size > (2u << 20))
        return VE_INVAL;
    char *src = kmalloc(e.size + 1);
    if (!src)
        return VE_NOMEM;
    int64_t n = fsx_read(path, src, e.size);
    if (n < 0) {
        kfree(src);
        return (int)n;
    }
    src[n] = 0;
    /* the name: the file name without .bas, small, only a-z 0-9 - _ */
    const char *b = strrchr(path, '/');
    b = b ? b + 1 : path;
    char nm[24], title[24];
    int k = 0;
    for (const char *q = b; *q && *q != '.' && k < 19; q++) {
        char c = *q >= 'A' && *q <= 'Z' ? *q + 32 : *q;
        nm[k++] = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' ? c : '-';
    }
    nm[k] = 0;
    if (!k || is_builtin(nm)) { /* "snake.bas" may not take the place of the built-in Snake */
        char t2[24];
        ksnprintf(t2, 24, "bas-%s", k ? nm : "prog");
        strlcpy_(nm, t2, 24);
    }
    k = 0;
    for (const char *q = b; *q && *q != '.' && k < 23; q++)
        title[k++] = (u8)*q < 32 ? ' ' : *q;
    title[k] = 0;
    int cols = 60, rows = 18;
    for (const char *l = src; *l;) { /* TITLE and SCREEN at the start of a line */
        const char *q = l;
        while (*q == ' ' || *q == '	')
            q++;
        if (word_at(q, "TITLE") || word_at(q, "TITEL")) {
            const char *a = strchr(q, '"');
            const char *nl = strchr(q, '\n');
            if (a && (!nl || a < nl)) {
                k = 0;
                for (a++; *a && *a != '"' && *a != '\n' && k < 23; a++)
                    title[k++] = (u8)*a < 32 ? ' ' : *a;
                title[k] = 0;
            }
        } else if (word_at(q, "SCREEN") || word_at(q, "FENSTER")) {
            q += word_at(q, "SCREEN") ? 6 : 7;
            int c = 0, rr = 0;
            while (*q == ' ')
                q++;
            while (*q >= '0' && *q <= '9')
                c = c * 10 + *q++ - '0';
            while (*q == ' ' || *q == ',')
                q++;
            while (*q >= '0' && *q <= '9')
                rr = rr * 10 + *q++ - '0';
            if (c && rr) {
                cols = c < 20 ? 20 : c > 76 ? 76 : c;
                rows = rr < 5 ? 5 : rr > 20 ? 20 : rr;
            }
        }
        while (*l && *l != '\n')
            l++;
        if (*l)
            l++;
    }
    int bi = 0;
    while (bi < NBUILT && strcmp(builtin[bi].name, "basic"))
        bi++;
    if (bi == NBUILT || !title[0]) {
        kfree(src);
        return VE_FORMAT;
    }
    u64 pn = builtin[bi].n;
    u8 *pk = kmalloc(pn);
    if (!pk) {
        kfree(src);
        return VE_NOMEM;
    }
    memcpy(pk, builtin[bi].d, pn);
    vpk_h *h = (vpk_h *)pk;
    memset(h->name, 0, 24);
    strlcpy_(h->name, nm, 24);
    memset(h->title, 0, 24);
    strlcpy_(h->title, title, 24);
    h->cols = (u16)cols;
    h->rows = (u16)rows;
    /* the program of the user: version 1.0 and no author of Violyx in its Info window */
    memset(h->version, 0, 12);
    strlcpy_(h->version, "1.0", 12);
    memset(h->author, 0, 32);
    char ic[5] = "    ";
    for (int i = 0; i < 4 && title[i]; i++)
        ic[i] = title[i] >= 'a' && title[i] <= 'z' ? title[i] - 32 : title[i];
    memcpy(h->icon[0], "\xDA\xC4\xC4\xC4\xC4\xBF", 7);
    ksnprintf(h->icon[1], 7, "\xB3%s\xB3", ic);
    memcpy(h->icon[2], "\xC0\xC4\xC4\xC4\xC4\xD9", 7);
    /* a picture of its own in place of the one of BASIC (the package of BASIC always has one) */
    u32 at = 0;
    if (icon && !memcmp(pk + 128, "ICN1", 4)) {
        memcpy(&at, pk + 132, 4);
        if (at >= VPK_HDR && (u64)at + 576 <= pn)
            memcpy(pk + at, icon, 576);
    }
    for (u64 i = 0; i + 15 <= pn; i++) /* marked: it runs main.bas from its folder */
        if (!memcmp(pk + i, "VXBASIC:BUILTIN", 15)) {
            memcpy(pk + i + 8, "INSTALL", 7);
            break;
        }
    char t[VFS_PATH], a[VFS_PATH], q2[80];
    ksnprintf(t, VFS_PATH, "/programs/%s", nm);
    ksnprintf(q2, 80, TR("\"%s\" als Programm installieren?", "Install \"%s\" as a program?"), title);
    vfs_ent v;
    if (!dlg_confirm(!fsx_stat(t, &v) ? TR("Programm ersetzen", "Replace program")
                                      : TR("BASIC-Programm installieren", "Install BASIC program"),
                     q2)) {
        kfree(pk);
        kfree(src);
        return VE_DENIED;
    }
    fsx_mkdir("/programs", fs_now());
    fsx_mkdir(t, fs_now());
    ksnprintf(a, VFS_PATH, "%s/app.vpk", t);
    r = fsx_write(a, pk, pn, fs_now());
    if (!r) {
        ksnprintf(a, VFS_PATH, "%s/data", t);
        fsx_mkdir(a, fs_now());
        ksnprintf(a, VFS_PATH, "%s/data/main.bas", t);
        r = fsx_write(a, src, (u64)n, fs_now());
    }
    kfree(pk);
    kfree(src);
    return r;
}
int prog_uninstall(const char *name) {
    if (!safe_name(name))
        return VE_INVAL;
    char t[VFS_PATH];
    ksnprintf(t, VFS_PATH, "/programs/%s", name);
    int r = fsx_rmtree(t);
    if (!r) { /* an icon of the user for it goes too */
        char k[40];
        ksnprintf(k, sizeof k, "p-%s", name);
        icons_set(k, 0);
    }
    return r;
}
int prog_scan(prog_info *o, int max, int kind) {
    if (!fs_ok())
        return 0;
    fs_item *it;
    int n = fs_load("/programs", &it), c = 0;
    if (n < 0) {
        kfree(it);
        return 0;
    }
    static u8 h[VPK_HDR];
    for (int i = 0; i < n && c < max; i++) {
        if (!it[i].dir)
            continue;
        char a[VFS_PATH];
        ksnprintf(a, VFS_PATH, "/programs/%s/app.vpk", it[i].name);
        if (fsx_read(a, h, VPK_HDR) != VPK_HDR)
            continue;
        vpk_h *v = (vpk_h *)h;
        if (memcmp(v->magic, "VPK1", 4) || !nulstr(v->name, 24, 1) || !nulstr(v->title, 24, 1) ||
            strcmp(v->name, it[i].name) || is_builtin(v->name) || vpk_kind(h) != kind)
            continue;
        int ok = 1;
        for (int k = 0; k < 3; k++)
            ok &= nulstr(v->icon[k], 7, 0);
        if (!ok)
            continue;
        memcpy(o[c].name, v->name, 24);
        memcpy(o[c].title, v->title, 24);
        memcpy(o[c].icon, v->icon, 21);
        u32 io;
        vfs_ent st;
        o[c].haspx = vpk_icon(h, &io) && !fsx_stat(a, &st) && !st.dir && (u64)io + 576 == st.size &&
                     io >= VPK_HDR + 64 && fsx_read_at(a, o[c].px, io, 576) == 576;
        c++;
    }
    kfree(it);
    return c;
}
/* ---------- System services for programs ---------- */
typedef struct {
    u8 *b;
    u64 n, max;
} rep_t;
static void rep_line(const char *l, void *x) {
    rep_t *r = x;
    u64 k = strlen(l);
    if (r->n + k + 2 > r->max)
        return;
    memcpy(r->b + r->n, l, k);
    r->n += k;
    r->b[r->n++] = '\n';
    r->b[r->n] = 0;
}
#include "vxboot.h"
extern const vxb_info *boot; /* main.c: what Boot-Cat handed over (the screen) */
/* "info" in the Console: the system on one page. The names stand in capitals, the values
 * after them; the last line (only \x01) is the row of the 16 colours, which the Console draws */
static void sys_info_lines(rep_t *r) {
    char l[16][80], v[64];
    const char *k[16];
    int n = 0;
    /* the processor: its name from CPUID, the threads from leaf 0xB (or leaf 1) */
    {
        u32 a = 0x80000000, b, c, d;
        __asm__ volatile("cpuid" : "+a"(a), "=b"(b), "=c"(c), "=d"(d));
        char nm[49];
        nm[0] = 0;
        if (a >= 0x80000004) {
            u32 *q = (u32 *)nm;
            for (u32 f = 0; f < 3; f++) {
                u32 e = 0x80000002 + f, z = 0;
                __asm__ volatile("cpuid" : "+a"(e), "=b"(b), "+c"(z), "=d"(d));
                q[f * 4] = e;
                q[f * 4 + 1] = b;
                q[f * 4 + 2] = z;
                q[f * 4 + 3] = d;
            }
            nm[48] = 0;
        }
        char *p = nm;
        while (*p == ' ')
            p++;
        int L = strlen(p);
        while (L > 0 && p[L - 1] == ' ')
            p[--L] = 0;
        u32 mx = 0, th = 0;
        __asm__ volatile("cpuid" : "+a"(mx), "=b"(b), "=c"(c), "=d"(d));
        if (mx >= 0xB) {
            u32 e = 0xB, z = 1;
            __asm__ volatile("cpuid" : "+a"(e), "=b"(b), "+c"(z), "=d"(d));
            th = b & 0xFFFF;
        }
        if (!th && mx >= 1) {
            u32 e = 1;
            __asm__ volatile("cpuid" : "+a"(e), "=b"(b), "=c"(c), "=d"(d));
            th = (b >> 16) & 255;
        }
        if (!*p)
            p = (char *)"x86-64";
        if (th > 1)
            ksnprintf(v, 64, TR("%s (%u Threads)", "%s (%u threads)"), p, th);
        else
            ksnprintf(v, 64, "%s", p);
        k[n] = "CPU";
        strlcpy_(l[n++], v, 80);
    }
    {
        u64 fr = heap_free() >> 20, tot = mem_total_kb / 1024;
        if (fr >= 1024)
            ksnprintf(v, 64, TR("%ld MB, %ld,%ld GB frei", "%ld MB, %ld.%ld GB free"), tot, fr / 1024,
                      fr % 1024 * 10 / 1024);
        else
            ksnprintf(v, 64, TR("%ld MB, %ld MB frei", "%ld MB, %ld MB free"), tot, fr);
        k[n] = "RAM";
        strlcpy_(l[n++], v, 80);
    }
    {
        const char *st = fs_status(), *pa = strchr(st, '(');
        if (fs_ok()) {
            u64 t_, f_;
            vfs_usage(&t_, &f_, 0);
            ksnprintf(v, 64, TR("%ld MB frei von %ld MB%s%s", "%ld MB free of %ld MB%s%s"), f_ >> 20,
                      t_ >> 20, pa ? " " : "", pa ? pa : "");
        } else
            ksnprintf(v, 64, "%s", st);
        k[n] = TR("PLATTE", "DISK");
        strlcpy_(l[n++], v, 80);
    }
    ksnprintf(v, 64, TR("%dx%d, Farbschema %s", "%dx%d, colour scheme %s"), (int)boot->fb_width,
              (int)boot->fb_height, scheme_name(cfg_scheme));
    k[n] = TR("BILDSCHIRM", "SCREEN");
    strlcpy_(l[n++], v, 80);
    k[n] = TR("SCHRIFT", "FONT");
    strlcpy_(l[n++], "VX-16 (8x16)", 80);
    {
        u64 s_ = ticks / 100;
        ksnprintf(v, 64, "%d:%02d:%02d", (u32)(s_ / 3600), (u32)((s_ / 60) % 60), (u32)(s_ % 60));
        k[n] = TR("LAUFZEIT", "UPTIME");
        strlcpy_(l[n++], v, 80);
    }
    k[n] = TR("NETZ", "NET");
    strlcpy_(l[n++], net_status(), 80);
    snd_summary(v, 64);
    k[n] = TR("TON", "SOUND");
    strlcpy_(l[n++], v, 80);
    {
        int bi, in;
        app_counts(&bi, &in);
        ksnprintf(v, 64, TR("%d von Violyx, %d installiert", "%d of Violyx, %d installed"), bi, in);
        k[n] = TR("PROGRAMME", "PROGRAMS");
        strlcpy_(l[n++], v, 80);
    }
    /* the heading, a line as long as the longest one, the values in a column */
    char t[80];
    int wmax = 0;
    for (int i = 0; i < n; i++) {
        int w = 14 + (int)strlen(l[i]);
        if (w > wmax)
            wmax = w;
    }
    if (wmax > 76)
        wmax = 76;
    rep_line("VIOLYX " VERSION " x86_64", r);
    for (int i = 0; i < wmax && i < 79; i++)
        t[i] = '-';
    t[wmax < 79 ? wmax : 79] = 0;
    rep_line(t, r);
    rep_line("", r);
    for (int i = 0; i < n; i++) {
        char lab[16];
        ksnprintf(lab, 16, "%s:", k[i]);
        ksnprintf(t, 80, "%14s%s", lab, l[i]);
        rep_line(t, r);
    }
    rep_line("", r);
    rep_line("\x01", r);
}
static void pci_report(int all, void (*cb)(const char *, void *), void *a) {
    static pci_t d[256];
    int n = pci_scan(d, 256), shown = 0;
    static const char *cn[] = {"?",           "Massenspeicher",
                               "Netzwerk",    "Grafik",
                               "Multimedia",  "Speicher",
                               "Bruecke",     "Schnittstelle",
                               "System",      "Eingabe",
                               "Dock",        "CPU",
                               "Seriell/USB", "Funk"},
                      *ce[] = {"?",      "Storage", "Network",    "Display", "Multimedia",
                               "Memory", "Bridge",  "Comm",       "System",  "Input",
                               "Dock",   "CPU",     "Serial/USB", "Wireless"};
    char l[80];
    for (int i = 0; i < n; i++) {
        if (!all && (d[i].cls == 6 || d[i].cls == 8 || d[i].cls == 5 || d[i].cls == 0x11 ||
                     d[i].cls == 0x13))
            continue;
        shown++;
        const char *mk = d[i].ven == 0x10DE   ? "NVIDIA"
                         : d[i].ven == 0x1002 ? "AMD"
                         : d[i].ven == 0x8086 ? "Intel"
                         : d[i].ven == 0x10EC ? "Realtek"
                         : d[i].ven == 0x1022 ? "AMD"
                                              : "";
        ksnprintf(l, 80, "%02x:%02x.%d  %04x:%04x  %s %s%s", d[i].bus, d[i].dev, d[i].fn, d[i].ven,
                  d[i].did, d[i].cls < 14 ? (cfg_lang ? ce : cn)[d[i].cls] : "?", mk,
                  d[i].cls == 4 && d[i].sub == 3 ? " (HD Audio)" : "");
        cb(l, a);
    }
    ksnprintf(l, 80,
              TR("%d von %d Geräten, Brücken und Systemteile ausgeblendet (geraete alle)",
                 "%d of %d devices, bridges and system parts hidden (devices all)"),
              shown, n);
    cb(l, a);
}
static int sys_path(proc_t *p, u64 a, char *o) {
    return a && upath(p, a, o);
}
static long ustrout(proc_t *p, u64 a, const char *s) {
    u8 *b;
    u64 n;
    if (!ubuf(p, a, &b, &n))
        return VE_INVAL;
    u64 l = strlen(s);
    if (l >= n)
        l = n - 1;
    memcpy(b, s, l);
    b[l] = 0;
    return (long)l;
}
static long sys_service(proc_t *p, u64 op, u64 b, u64 c) {
    static char pa[VFS_PATH], pb[VFS_PATH], t[80];
    long v = VE_DENIED;
    /* open, argument, home folder and the simple states are there for every program */
    if (!p->sys && op != 0 && op != 1 && !(op == 14 && b == 0) && !(op == 13 && b <= 1) &&
        !(op == 4 && (p->lim & L_INST)) &&  /* the browser installs, the kernel asks first */
        !(op == 18 && (p->lim & L_WALL)) && /* the image viewer sets the background */
        !(op == 6 && (p->lim & L_RUN)) &&   /* the compiler starts what it built */
        op != 8)                            /* opening a CD tray: see there */
        return VE_DENIED;
    __asm__("sti");
    switch (op) {
        case 0: { /* open a built-in program, c = file or address or 0 */
            char nm[24];
            if (!ustr(p, b, nm, 24)) {
                v = VE_INVAL;
                break;
            }
            pa[0] = 0;
            if (c) {
                if (!ustr(p, c, pb, VFS_PATH)) {
                    v = VE_INVAL;
                    break;
                }
                /* only the browser takes an address, everything else is a file and goes through
                 * the access check: "x://../../system/..." is a path too */
                if (p->sys && (!strcmp(nm, "cc") || !strcmp(nm, "basic"))) {
                    /* a command line ("path" -E file) from Write or the Console, not one path:
                     * the programs check every file they open themselves */
                    strlcpy_(pa, pb, VFS_PATH);
                } else if (!strcmp(nm, "web")) {
                    strlcpy_(pa, pb, VFS_PATH);
                    /* the browser may go online without asking: for another program it would
                     * be a way out with data, so that program needs the permission itself */
                    int ok = p->sys || (p->lim & L_NET) || net_allowed(p);
                    __asm__("sti");
                    if (!ok)
                        break;
                } else if (!upath(p, c, pa)) {
                    v = VE_DENIED;
                    break;
                }
            }
            /* not a way around the access check: the file manager, and the compiler, which works
             * in the folder of its source and may start what it builds */
            if (!p->sys && (!strcmp(nm, "files") || !strcmp(nm, "cc")))
                break;
            v = prog_open(nm, c ? pa : 0);
            break;
        }
        case 1:
            v = ustrout(p, b, p->arg);
            break;
        case 2: { /* reports as text lines */
            u8 *o;
            u64 n;
            if (!ubuf(p, c, &o, &n)) {
                v = VE_INVAL;
                break;
            }
            rep_t r = {o, 0, n - 1};
            o[0] = 0;
            switch (b) {
                case 0:
                    usb_report(rep_line, &r);
                    break;
                case 1:
                    snd_report(rep_line, &r);
                    break;
                case 2:
                    net_diag(rep_line, &r);
                    break;
                case 3:
                case 4:
                    pci_report(b == 4, rep_line, &r);
                    break;
                case 5:
                    ksnprintf(t, 80,
                              TR("RAM %ld KB, Heap frei %ld KB", "RAM %ld KB, heap free %ld KB"),
                              mem_total_kb, heap_free() / 1024);
                    rep_line(t, &r);
                    break;
                case 6:
                    if (!fs_ok())
                        rep_line(fs_status(), &r);
                    else {
                        u64 tt, f;
                        u32 nn;
                        vfs_usage(&tt, &f, &nn);
                        ksnprintf(t, 80,
                                  TR("%ld MB frei von %ld MB, %d Dateien",
                                     "%ld MB free of %ld MB, %d files"),
                                  f >> 20, tt >> 20, nn);
                        rep_line(t, &r);
                    }
                    break;
                case 7:
                    sys_info_lines(&r);
                    break;
                default:
                    v = VE_INVAL;
                    goto out;
            }
            v = (long)r.n;
            break;
        }
        case 3:
            __asm__("cli");
            reboot();
            break;
        case 4:
            v = sys_path(p, b, pa) ? prog_install(pa) : VE_INVAL;
            break;
        case 5:
            v = ustr(p, b, t, 24) ? prog_run(t) : VE_INVAL;
            break;
        case 6: /* a package: system programs anywhere, the compiler only what it may read */
            if (p->sys ? sys_path(p, b, pa) : upath(p, b, pa))
                v = prog_run_file(pa, 0);
            else
                v = p->sys ? VE_INVAL : VE_DENIED;
            break;
        case 7:
            v = ustr(p, b, t, 24) ? prog_uninstall(t) : VE_INVAL;
            break;
        case 8: /* any program may open a CD tray (XZN does), only system programs unplug sticks */
            if (!ustr(p, b, t, 16))
                v = VE_INVAL;
            else if (!p->sys && (t[0] != 'c' || t[1] != 'd'))
                v = VE_DENIED;
            else
                v = fsx_eject(t);
            break;
        case 9:
            if (ustr(p, b, t, 16)) {
                drive_format(t);
                v = 0;
            } else
                v = VE_INVAL;
            break;
        case 10:
            v = sys_path(p, b, pa) && sys_path(p, c, pb) ? fsx_copy(pa, pb) : VE_INVAL;
            break;
        case 11:
            v = sys_path(p, b, pa) ? fsx_rmtree(pa) : VE_INVAL;
            break;
        case 12: {
            char d[60];
            if (!ustr(p, b, t, 16)) {
                v = VE_INVAL;
                break;
            }
            fsx_info(t, d, 60);
            v = ustrout(p, c, d);
            break;
        }
        case 13: /* states: 0 system disk ready, 1 drive generation, 2 folder reachable without
                    asking, 3 drive can be formatted */
            if (b == 0)
                v = fs_ok();
            else if (b == 1)
                v = (long)fsx_gen;
            else if (b == 2)
                v = sys_path(p, c, pa) ? fsx_quiet(pa) : 0;
            else if (b == 3)
                v = ustr(p, c, t, 16) ? fsx_can_format(t) : VE_INVAL;
            else
                v = VE_INVAL;
            break;
        case 14: /* texts: 0 home folder, 1 state of the system disk, 2 first drive */
            if (b == 0)
                v = ustrout(p, c, fsx_home());
            else if (b == 1)
                v = ustrout(p, c, fs_status());
            else if (b == 2) {
                if (!fsx_first(pa, VFS_PATH))
                    pa[0] = 0;
                v = ustrout(p, c, pa);
            } else
                v = VE_INVAL;
            break;
        case 15: /* new background from a picture, b = "VWP1" and 80x50 colour bytes */
            if (!uok(p, b, 4004, 0) || memcmp((void *)b, "VWP1", 4))
                v = VE_INVAL;
            else
                v = wall_use((const u8 *)b + 4);
            break;
        case 16:
            v = sys_path(p, b, pa) ? wall_open_file(pa) : VE_INVAL;
            break;
        case 17: /* is a path write protected? */
            v = sys_path(p, b, pa) ? fsx_protected(pa) : VE_INVAL;
            break;
        case 18: { /* the picture of the image viewer as background: b = "VPB1", columns and
                      rows (16 bit each), the path of the picture (VFS_PATH bytes), then the
                      picture cells of 4x8 pixels */
            const u8 *h = (const u8 *)b;
            if (!uok(p, b, 8 + VFS_PATH, 0) || memcmp(h, "VPB1", 4)) {
                v = VE_INVAL;
                break;
            }
            int cc = h[4] | h[5] << 8, rr = h[6] | h[7] << 8;
            if (cc < 1 || rr < 1 || cc > 240 || rr > 100 ||
                !uok(p, b + 8 + VFS_PATH, (u64)cc * rr * 32, 0)) {
                v = VE_INVAL;
                break;
            }
            if (!upath(p, b + 8, pa)) { /* a picture the program may read itself */
                v = VE_DENIED;
                break;
            }
            v = wall_photo_set(h + 8 + VFS_PATH, cc, rr, pa);
            break;
        }
        case 19: /* grow the data area into free space behind it (asks first) */
            fs_grow_offer(1);
            v = 0;
            break;
        case 20: /* update: b = the checked .vup, c = its size */
            v = c && c <= (64u << 20) && uok(p, b, c, 0) ? upd_apply((const u8 *)b, c) : VE_INVAL;
            break;
        case 21: /* back to the previous version */
            v = upd_rollback();
            break;
        case 23: { /* a BASIC program as a program of its own; c: its icon (24x24 colours) or 0 */
            static u8 ic[576];
            int has = c && uok(p, c, sizeof ic, 0);
            if (has)
                memcpy(ic, (const void *)c, sizeof ic);
            v = sys_path(p, b, pa) ? prog_install_basic(pa, has ? ic : 0) : VE_INVAL;
            break;
        }
        case 24: { /* the icons of the Programs overview (Paint): b = icon_ent[c] */
            if (c <= 0 || c > 200 || !uok(p, b, (u64)c * sizeof(icon_ent), 1)) {
                v = VE_INVAL;
                break;
            }
            v = icons_list((icon_ent *)b, (int)c);
            break;
        }
        case 25: { /* an icon of the user for a program: b = its key, c = 576 pixels or 0 (its own) */
            static u8 ic[576];
            if (!ustr(p, b, t, 32) || (c && !uok(p, c, sizeof ic, 0))) {
                v = VE_INVAL;
                break;
            }
            if (c)
                memcpy(ic, (const void *)c, sizeof ic);
            v = icons_set(t, c ? ic : 0);
            break;
        }
        case 22: { /* can an update go in? b receives the previous version (24 bytes) */
            static char al[24];
            v = upd_info(al, 24);
            if (b && uok(p, b, 24, 1))
                memcpy((void *)b, al, 24);
            break;
        }
        default:
            v = VE_INVAL;
    }
out:
    __asm__("cli");
    return v;
}
#endif
