#include "os.h"
#include "fat.h"
#include "version.h"
/* Updates: the system is one file, violyx.elf. An update (.vup) brings a new one, and on a stick
 * also the new installer image install.bin. The program Update checks the signature first; here
 * the files are put into place.
 *
 * Where they live (the "store"): on a system that Boot-Cat starts by UEFI, in VioFS under
 * /system/boot (violyx.elf, violyx-alt.elf, install.bin, their .ver files and boot.conf, the
 * configuration Boot-Cat reads). Otherwise, as before, on the boot partition (FAT32) under /boot
 * with /limine.conf. A system that still has them on the boot partition moves them once
 * (upd_loader); the copies there stay as a fallback for Boot-Cat.
 *
 * Safe against power failures: both file systems replace a file by writing it completely first.
 * Order:
 *   1. the running system is copied to violyx-alt.elf (the previous version)
 *   2. the configuration gets a boot menu with both versions (5 seconds, at the next start only)
 *   3. install.bin, if there is one
 *   4. violyx.elf
 * At every point there is a system that starts. When the new version has started, it puts the
 * normal configuration back. Whoever chooses the previous version in the menu is asked whether to
 * go back to it. */
static blkdev *ud;
static fatvol uv;
static int u_rd(uint64_t s, void *b) {
    return ud->rd(ud, s, b);
}
static int u_wr(uint64_t s, const void *b) {
    return ud->wr(ud, s, b);
}
static int u_rdn(uint64_t s, uint32_t n, void *b) {
    return ud->rdn(ud, s, n, b);
}
static int u_wrn(uint64_t s, uint32_t n, const void *b) {
    return ud->wrn(ud, s, n, b);
}
static int u_fl(void) {
    return ud->fl(ud);
}
/* The boot partition the running system came from: found by its GUID in the partition tables */
static int esp_mount(void) {
    const u8 *g = boot_part_guid();
    if (!g || fs_live())
        return VE_NOENT;
    static u8 h[512], s[512];
    for (int j = 0; j < blk_count_all(); j++) {
        blkdev *d = blk_get_all(j);
        if (d->cd || d->gone || d->rd(d, 1, h) || memcmp(h, "EFI PART", 8))
            continue;
        u64 el = *(u64 *)(h + 72);
        u32 cnt = *(u32 *)(h + 80), esz = *(u32 *)(h + 84);
        if (esz < 128 || esz > 512 || (esz & 127) || cnt > 256)
            continue;
        for (u32 i = 0; i < cnt; i++) {
            if (d->rd(d, el + i * esz / 512, s))
                break;
            u8 *e = s + (i * esz) % 512;
            if (memcmp(e + 16, g, 16))
                continue;
            u64 a = *(u64 *)(e + 32), b = *(u64 *)(e + 40);
            if (b < a || b >= d->sectors)
                return VE_FORMAT;
            ud = d;
            vfs_dev v = {u_rd, u_wr, u_fl, a, b - a + 1, d->rdn ? u_rdn : 0, d->wrn ? u_wrn : 0};
            return fat_mount(&uv, &v);
        }
    }
    return VE_NOENT;
}
/* ---------- the store ---------- */
static int vio; /* 1: the files are in VioFS under /system/boot */
#define VB "/system/boot"
/* "/boot/violyx.elf" -> "/system/boot/violyx.elf", "/limine.conf" -> "/system/boot/boot.conf" */
static const char *sp(const char *p) {
    static char o[4][64];
    static int k;
    if (!vio)
        return p;
    char *r = o[k++ & 3];
    if (!strcmp(p, "/limine.conf"))
        return VB "/boot.conf";
    ksnprintf(r, 64, VB "%s", p + 5); /* p starts with /boot */
    return r;
}
static int has(const char *p) {
    vfs_ent e;
    return vio ? !vfs_stat(sp(p), &e) : !fat_stat(&uv, p, &e);
}
static int s_write(const char *p, const void *b, u64 n) {
    return vio ? vfs_write(sp(p), b, n, fs_now()) : fat_write(&uv, p, b, n, fs_now());
}
static int64_t s_read(const char *p, void *b, u64 max) {
    return vio ? vfs_read(sp(p), b, max) : fat_read(&uv, p, b, max);
}
static int s_flush(void) {
    return vio ? 0 : uv.d.fl();
}
/* The configuration on the boot partition: /boot/boot.conf (Boot-Cat), or /limine.conf of a
 * system that came from Violyx 0.4 and has not written its configuration since */
static const char *esp_conf(void) {
    vfs_ent e;
    if (fat_stat(&uv, "/boot/boot.conf", &e) && !fat_stat(&uv, "/limine.conf", &e))
        return "/limine.conf";
    return "/boot/boot.conf";
}
static int64_t conf_read(char *b, u64 max) {
    return vio ? vfs_read(VB "/boot.conf", b, max) : fat_read(&uv, esp_conf(), b, max);
}
/* the system started by UEFI from an installed disk, VioFS there and Boot-Cat's store made */
static int vio_ok(void) {
    vfs_ent e;
    return efi_available() && !fs_live() && fs_ok() && !vfs_stat(VB "/violyx.elf", &e);
}
/* 0 = the store is there (and, for the boot partition, mounted) */
static int st_open(void) {
    vio = vio_ok();
    if (vio)
        return 0;
    return esp_mount();
}
/* the configuration: normal (straight into Violyx) or with the menu of both versions */
static int write_conf(int menu, const char *newv, const char *oldv) {
    static char c[1200];
    int mod = has("/boot/install.bin"), k = 0;
    const char *pre = vio ? "" : "boot():", *dir = vio ? VB : "/boot";
    char mline[96];
    ksnprintf(mline, sizeof mline, "    module_path: %s%s/install.bin\n", pre, dir);
    if (!menu)
        k = ksnprintf(c, sizeof c, "timeout: 0\nquiet: yes\n\n/Violyx\n    protocol: limine\n"
                                   "    path: %s%s/violyx.elf\n%s",
                      pre, dir, mod ? mline : "");
    else
        k = ksnprintf(c, sizeof c,
                      "# violyx-update: this menu is shown once after an update\n"
                      "timeout: 5\n\n/Violyx %s\n"
                      "    comment: %s\n    protocol: limine\n    path: %s%s/violyx.elf\n%s"
                      "/Violyx %s (%s)\n    protocol: limine\n"
                      "    path: %s%s/violyx-alt.elf\n%s",
                      newv, TR("Die neue Version", "The new version"), pre, dir, mod ? mline : "",
                      oldv, TR("vorherige Version", "previous version"), pre, dir, mod ? mline : "");
    if (vio)
        return s_write("/limine.conf", c, (u64)k);
    vfs_ent e;
    fat_mkdir(&uv, "/boot", fs_now());
    int r = fat_write(&uv, "/boot/boot.conf", c, (u64)k, fs_now());
    if (!r && !fat_stat(&uv, "/limine.conf", &e)) /* Boot-Cat reads boot.conf first anyway */
        fat_remove(&uv, "/limine.conf");
    return r;
}
static u8 *read_all(const char *p, u64 *n) {
    vfs_ent e;
    if ((vio ? vfs_stat(sp(p), &e) : fat_stat(&uv, p, &e)) || e.dir || !e.size || e.size > (64u << 20))
        return 0;
    u8 *b = kmalloc(e.size);
    if (!b)
        return 0;
    int64_t r = s_read(p, b, e.size);
    if (r != (int64_t)e.size) {
        kfree(b);
        return 0;
    }
    *n = e.size;
    return b;
}
/* The version of a system file, from the .ver file next to it ("" when unknown) */
static void rdver(const char *p, char *o) {
    int64_t k = s_read(p, o, 23);
    o[k > 0 ? k : 0] = 0;
    for (int i = 0; o[i]; i++)
        if (o[i] == '\n' || o[i] == '\r')
            o[i] = 0;
}
static int wrver(const char *p, const char *v) {
    char t[26];
    int k = ksnprintf(t, sizeof t, "%s\n", v);
    return s_write(p, t, (u64)k);
}
/* What is there: 0 = an update can be put in; alt receives the previous version ("" = none) */
int upd_info(char *alt, int n) {
    alt[0] = 0;
    int r = st_open();
    if (r)
        return r;
    if (!has("/boot/violyx.elf"))
        return VE_FORMAT;
    if (has("/boot/violyx-alt.elf")) {
        char v[24];
        rdver("/boot/violyx-alt.ver", v);
        strlcpy_(alt, v[0] ? v : "?", n);
    }
    return 0;
}
/* The files of an update whose signature the program has checked. Header lines up to "end":
 * "version X", "file boot/violyx.elf SIZE", "file boot/install.bin SIZE"; then the files; then
 * 64 bytes of signature. */
int upd_sig_ok(const u8 *msg, u64 n, const u8 *sig); /* sig.c */
int upd_apply(const u8 *b, u64 n) {
    if (n < 80 || memcmp(b, "VUP1\n", 5))
        return VE_FORMAT;
    /* checked again here: only a file signed by Violyx changes the system */
    if (!upd_sig_ok(b, n - 64, b + n - 64))
        return VE_DENIED;
    u64 h = 0;
    for (u64 i = 5; i + 5 <= n && i < 65536; i++)
        if (!memcmp(b + i, "\nend\n", 5)) {
            h = i + 5;
            break;
        }
    if (!h)
        return VE_FORMAT;
    char ver[24] = "";
    struct {
        const char *name;
        u64 off, len;
    } f[2] = {{"/boot/violyx.elf", 0, 0}, {"/boot/install.bin", 0, 0}};
    u64 o = h;
    for (u64 i = 5; i < h;) {
        const char *l = (const char *)b + i;
        u64 e = i;
        while (e < h && b[e] != '\n')
            e++;
        int ln = (int)(e - i);
        if (ln > 8 && !memcmp(l, "version ", 8) && ln - 8 < (int)sizeof ver) {
            memcpy(ver, l + 8, ln - 8);
            ver[ln - 8] = 0;
        }
        for (int k = 0; k < 2; k++) {
            int nl = (int)strlen(f[k].name + 1); /* without the leading / */
            if (ln > 6 + nl && !memcmp(l, "file ", 5) && !memcmp(l + 5, f[k].name + 1, nl) &&
                l[5 + nl] == ' ') {
                u64 s = 0;
                for (int q = 6 + nl; q < ln && l[q] >= '0' && l[q] <= '9' && s < n; q++)
                    s = s * 10 + (u64)(l[q] - '0');
                if (s > n || o > n - s) /* every file inside the update */
                    return VE_FORMAT;
                f[k].off = o;
                f[k].len = s;
                o += s;
            }
        }
        if (ln == 5 && !memcmp(l, "notes", 5))
            break; /* the notes are text for people */
        i = e + 1;
    }
    if (!f[0].len || o + 64 != n || !ver[0])
        return VE_FORMAT;
    int r = st_open();
    if (r)
        return r;
    if (!has("/boot/violyx.elf"))
        return VE_FORMAT;
    /* 1. the running system becomes the previous version */
    u64 cn;
    u8 *cur = read_all("/boot/violyx.elf", &cn);
    if (!cur)
        return VE_IO;
    r = s_write("/boot/violyx-alt.elf", cur, cn);
    kfree(cur);
    char cv[24];
    rdver("/boot/violyx.ver", cv);
    if (!r)
        r = wrver("/boot/violyx-alt.ver", cv[0] ? cv : VERSION);
    /* 2. the menu with both, 3. the installer image, 4. the new system */
    if (!r)
        r = write_conf(1, ver, VERSION);
    if (!r && f[1].len && has("/boot/install.bin"))
        r = s_write("/boot/install.bin", b + f[1].off, f[1].len);
    if (!r)
        r = s_write("/boot/violyx.elf", b + f[0].off, f[0].len);
    if (!r)
        r = wrver("/boot/violyx.ver", ver);
    if (!r && s_flush())
        r = VE_IO;
    return r;
}
/* Back to the previous version: the two systems change places */
int upd_rollback(void) {
    char alt[24];
    int r = upd_info(alt, sizeof alt);
    if (r)
        return r;
    if (!alt[0])
        return VE_NOENT;
    u64 an, cn;
    u8 *a = read_all("/boot/violyx-alt.elf", &an), *c = read_all("/boot/violyx.elf", &cn);
    if (!a || !c) {
        kfree(a);
        kfree(c);
        return VE_IO;
    }
    char cv[24];
    rdver("/boot/violyx.ver", cv);
    if (!cv[0])
        strlcpy_(cv, "?", 24);
    /* the menu first: whichever file is where, both entries start something */
    r = write_conf(1, alt, cv);
    if (!r)
        r = s_write("/boot/violyx-alt.elf", c, cn);
    if (!r)
        r = wrver("/boot/violyx-alt.ver", cv);
    if (!r)
        r = s_write("/boot/violyx.elf", a, an);
    if (!r)
        r = wrver("/boot/violyx.ver", alt);
    if (!r)
        r = write_conf(0, 0, 0);
    kfree(a);
    kfree(c);
    if (!r && s_flush())
        r = VE_IO;
    return r;
}
/* At the start, once the desktop is there: after an update the menu goes away again, or, when the
 * previous version was chosen, it asks whether to stay with it */
void upd_boot_check(void) {
    if (st_open())
        return;
    char c[64];
    int64_t k = conf_read(c, sizeof c - 1);
    if (k < 16)
        return;
    c[k] = 0;
    if (memcmp(c, "# violyx-update", 15))
        return;
    const char *p = boot_kernel_path();
    size_t pl = strlen(p);
    int alt = pl >= 14 && !strcmp(p + pl - 14, "violyx-alt.elf");
    const char *T_ = TR("Aktualisieren", "Update");
    /* the running system knows its version best: the label of its file is corrected */
    wrver(alt ? "/boot/violyx-alt.ver" : "/boot/violyx.ver", VERSION);
    if (!alt) {
        if (!write_conf(0, 0, 0)) {
            s_flush();
            char t[120];
            ksnprintf(t, sizeof t, TR("Violyx ist jetzt Version %s.", "Violyx is now version %s."),
                      VERSION);
            dlg_msg(T_, t);
        }
        return;
    }
    char t[200];
    ksnprintf(t, sizeof t,
              TR("Du hast die vorherige Version %s gestartet. Bei ihr bleiben und die neue wieder "
                 "entfernen?",
                 "You started the previous version %s. Stay with it and remove the new one?"),
              VERSION);
    if (dlg_confirm(T_, t)) {
        int x, y;
        dlg_box(T_, 50, 5, &x, &y);
        text(x + 3, y + 2, AT(C_RAISE, C_LAV),
             TR("Bitte warten, nicht ausschalten ...", "Please wait, do not switch off ..."));
        ui_show();
        int r = upd_rollback();
        dlg_msg(T_, !r ? TR("Erledigt. Violyx startet wieder wie gewohnt mit dieser Version.",
                            "Done. Violyx starts as usual again, with this version.")
                       : TR("Das ging nicht. Das Startmenü bleibt, beide Versionen sind da.",
                            "That did not work. The boot menu stays, both versions are there."));
    }
}

/* At every start of a system that UEFI started from its disk: Boot-Cat on the boot partition, the
 * one this kernel carries (an older one or Limine is replaced, Limine's files go), and the system
 * files moved into VioFS once. A system started by BIOS is left as it is. */
extern const u8 bootcat_efi[], bootcat_efi_end[];
static int copy_in(const char *p) { /* from the boot partition into the store in VioFS */
    u64 n;
    vio = 0;
    u8 *b = read_all(p, &n);
    if (!b)
        return 0;
    vio = 1;
    int r = s_write(p, b, n);
    kfree(b);
    return r;
}
void upd_loader(void) {
    const char *p = boot_kernel_path();
    size_t pl = strlen(p);
    if (pl >= 14 && !strcmp(p + pl - 14, "violyx-alt.elf"))
        return; /* the previous version was chosen: leave everything as it is */
    if (!efi_available() || fs_live())
        return;
    vio = 0;
    if (esp_mount())
        return;
    /* 1. Boot-Cat */
    u64 bn = (u64)(bootcat_efi_end - bootcat_efi), cn = 0;
    u8 *cur = read_all("/EFI/BOOT/BOOTX64.EFI", &cn);
    int same = cur && cn == bn && !memcmp(cur, bootcat_efi, bn);
    kfree(cur);
    int ch = 0;
    if (!same && !fat_write(&uv, "/EFI/BOOT/BOOTX64.EFI", bootcat_efi, bn, fs_now()))
        ch = 1;
    static const char *const old[] = {"/EFI/BOOT/LIMINE.EFI", "/limine-bios.sys"};
    for (int i = 0; i < 2; i++)
        if (has(old[i]) && !fat_remove(&uv, old[i]))
            ch = 1;
    if (ch)
        uv.d.fl();
    /* 2. the system files into VioFS, once. Only into a data area of at least 128 MB: an update
     * needs room for the new and the previous version, a small one (an image written to a disk
     * of its size) keeps them on the boot partition, where there is room for both. */
    vfs_ent e;
    if (!fs_ok() || !vfs_stat(VB "/violyx.elf", &e) || !has("/boot/violyx.elf") ||
        vfs_size() < 262144)
        return;
    vfs_mkdir("/system", fs_now());
    vfs_mkdir(VB, fs_now());
    char conf[64], nv[24], ov[24];
    int64_t k = fat_read(&uv, esp_conf(), conf, sizeof conf - 1);
    conf[k > 0 ? k : 0] = 0;
    int menu = !memcmp(conf, "# violyx-update", 15) && has("/boot/violyx-alt.elf");
    rdver("/boot/violyx.ver", nv);
    rdver("/boot/violyx-alt.ver", ov);
    static const char *const f[] = {"/boot/violyx.ver", "/boot/violyx-alt.elf", "/boot/violyx-alt.ver",
                                    "/boot/install.bin"};
    for (int i = 0; i < 4; i++) {
        vio = 0;
        if (has(f[i]) && copy_in(f[i]))
            return;
    }
    vio = 1;
    if (write_conf(menu, nv[0] ? nv : VERSION, ov[0] ? ov : "?"))
        return;
    copy_in("/boot/violyx.elf"); /* last: from now on Boot-Cat takes the system from VioFS */
}
