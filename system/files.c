/* Files: the file manager, a program in ring 3 */
#include "common.h"
/* music files open in XZN */
static int is_music(const char *p) {
    static const char *const ex[] = {".mp3", ".mp2", ".mp1", ".mpa", ".ogg", ".oga",
                                     ".flac", ".wav", ".aif", ".aiff", ".aifc", ".caf",
                                     ".wv",  ".tta", ".dsf", ".dff", ".mka", ".ac3"};
    size_t l = strlen(p);
    for (unsigned i = 0; i < sizeof ex / sizeof ex[0]; i++) {
        size_t e = strlen(ex[i]), k = 0;
        if (l <= e)
            continue;
        while (k < e) {
            char c = p[l - e + k];
            if (c >= 'A' && c <= 'Z')
                c += 32;
            if (c != ex[i][k])
                break;
            k++;
        }
        if (k == e)
            return 1;
    }
    return 0;
}
/* ---------- Files ---------- */
#define MRK AT(C_RAISE, C_GLOW) /* marked with Shift */
typedef struct {
    char cwd[VFS_PATH];
    fs_item *it;
    int n, s, top;
    u32 gen;
    u8 *mark;   /* marked with Shift: one per entry */
    int anchor; /* where the marking with Shift began, -1: nothing marked */
} fm_t;
static void fm_unmark(fm_t *f) {
    if (f->mark)
        memset(f->mark, 0, (size_t)(f->n > 0 ? f->n : 1));
    f->anchor = -1;
}
static void fm_load(fm_t *f) {
    f->gen = fsx_gen;
    kfree(f->it);
    kfree(f->mark);
    f->it = 0;
    f->n = fs_load(f->cwd, &f->it);
    if (f->n < 0) {
        f->n = 0;
    }
    f->mark = kmalloc((size_t)(f->n > 0 ? f->n : 1));
    fm_unmark(f);
    if (f->s >= f->n)
        f->s = f->n ? f->n - 1 : 0;
}
static int fm_marked(fm_t *f) { /* how many are marked */
    int c = 0;
    for (int i = 0; f->mark && i < f->n; i++)
        c += f->mark[i];
    return c;
}
/* Shift with a moving key: everything from where the marking began to the cursor */
static void fm_span(fm_t *f) {
    if (!f->mark)
        return;
    int a = f->anchor < f->s ? f->anchor : f->s, b = f->anchor < f->s ? f->s : f->anchor;
    for (int i = 0; i < f->n; i++)
        f->mark[i] = i >= a && i <= b;
}
static void fm_path(fm_t *f, const char *name, char *o, int n) {
    ksnprintf(o, n, "%s/%s", strcmp(f->cwd, "/") ? f->cwd : "", name);
}
static void fm_draw(win_t *w) {
    fm_t *f = w->st;
    win_title(w, TR("Dateien", "Files"));
    cfill(w, T);
    ctext(w, 1, 0, HI, f->cwd);
    int atd = !strcmp(f->cwd, "/drives");
    int vis = ch(w) - 2;
    if (f->s < f->top)
        f->top = f->s;
    if (f->s >= f->top + vis)
        f->top = f->s - vis + 1;
    for (int i = 0; i < vis && f->top + i < f->n; i++) {
        fs_item *e = &f->it[f->top + i];
        char l[300], z[16];
        if (e->dir)
            ksnprintf(l, 300, "[%s]", e->name);
        else
            ksnprintf(l, 300, "%s", e->name);
        /* long names end with ".." before the size column instead of running into it */
        int room = e->dir ? cw(w) - 2 : cw(w) - 12, nc = 0, k = 0;
        for (; l[k]; k++)
            if (((unsigned char)l[k] & 0xC0) != 0x80 && ++nc > room)
                break;
        if (l[k] && room > 3) {
            int keep = room - 2; /* characters before the ".." */
            nc = 0;
            for (k = 0; l[k]; k++)
                if (((unsigned char)l[k] & 0xC0) != 0x80 && ++nc > keep)
                    break;
            if (e->dir) /* the ] takes one more place */
                for (k--; k > 0 && ((unsigned char)l[k] & 0xC0) == 0x80; k--)
                    ;
            l[k++] = '.', l[k++] = '.';
            if (e->dir)
                l[k++] = ']';
            l[k] = 0;
        }
        int sel = f->top + i == f->s, mk = f->mark && f->mark[f->top + i];
        u8 a = sel ? SEL : mk ? MRK : T;
        if (sel || mk)
            for (int x = 0; x < cw(w); x++)
                cput(w, x, i + 1, ' ', a);
        ctext(w, 1, i + 1, a, l);
        if (!e->dir) {
            sizes(e->size, z, 16);
            ctext(w, cw(w) - 10, i + 1, sel || mk ? a : DIM, z);
        } else if (atd) {
            char d[60];
            fsx_info(e->name, d, 60);
            ctext(w, 9, i + 1, sel ? SEL : DIM, d);
        }
    }
    if (!f->n)
        ctext(w, 1, 2, DIM,
              atd ? TR("Kein USB-Laufwerk gefunden. Stecke einen Stick ein (FAT32 oder exFAT).",
                       "No USB drive found. Plug in a stick (FAT32 or exFAT).")
                  : TR("Ordner ist leer.", "Folder is empty."));
    if (atd && !fs_ok()) {
        char st[64];
        ksnprintf(st, 64, TR("Systemplatte: %s", "System disk: %s"), fs_status());
        ctext(w, 1, ch(w) - 2, DIM, st);
    }
    if (atd)
        ctext(w, 1, ch(w) - 1, DIM,
              TR("Enter Öffnen  Rück Hoch  E Auswerfen  F Formatieren",
                 "Enter Open  Bksp Up  E Eject  F Format"));
    else if (fm_marked(f)) {
        char t[80];
        ksnprintf(t, 80, TR("%d markiert  C Kopie  M Verschieben  Entf Weg",
                            "%d marked  C Copy  M Move  Del Delete"),
                  fm_marked(f));
        ctext(w, 1, ch(w) - 1, DIM, t);
    } else
        ctext(w, 1, ch(w) - 1, DIM,
              TR("Enter Öffnen Rück Hoch Umsch. Markieren C Kopie M Versch. R Name",
                 "Enter Open Bksp Up Shift Mark C Copy M Move R Name Del Delete"));
}
/* ---------- copying, moving and deleting, with a progress box ---------- */
typedef struct {
    const char *title; /* Copy, Move, Delete */
    u64 total, done;   /* bytes (deleting: entries) */
    char now[VFS_NAME + 1];
    int stop;          /* Esc was pressed */
    win_t *w;
    u64 shown;         /* when it was last drawn */
} job_t;
static void job_show(job_t *j) { /* draws the box now, in the middle of the work */
    if (ticks - j->shown < 5 && j->done < j->total)
        return;
    j->shown = ticks;
    key_t k;
    while (key_poll(&k))
        if (k.key == K_ESC)
            j->stop = 1;
    win_t *w = j->w;
    fm_draw(w);
    int bw = cw(w) - 8 < 50 ? cw(w) - 8 : 50, x, y;
    dlg_box(j->title, bw, 7, &x, &y);
    char t[80];
    int room = bw - 4, nc = 0, k2 = 0;
    for (; j->now[k2]; k2++) /* the name, cut to the box */
        if (((unsigned char)j->now[k2] & 0xC0) != 0x80 && ++nc > room)
            break;
    if (k2 > 79)
        k2 = 79;
    memcpy(t, j->now, (size_t)k2); /* (this ksnprintf knows no %.*s) */
    t[k2] = 0;
    text(x + 2, y + 2, AT(C_RAISE, C_LAV), t);
    int bar = bw - 10, fillc = j->total ? (int)(j->done * (u64)bar / j->total) : bar;
    if (fillc > bar)
        fillc = bar;
    for (int i = 0; i < bar; i++)
        put(x + 2 + i, y + 3, i < fillc ? 0xDB : 0xB0, AT(C_RAISE, C_NEON));
    ksnprintf(t, 80, "%3d %%", j->total ? (int)(j->done * 100 / j->total) : 100);
    text(x + 3 + bar, y + 3, AT(C_RAISE, C_GLOW), t);
    text(x + 2, y + 5, AT(C_RAISE, C_MID), TR("Esc bricht ab", "Esc stops"));
    ui_present();
    ui_render();
}
static void job_name(job_t *j, const char *path) {
    const char *s = strrchr(path, '/');
    strlcpy_(j->now, s ? s + 1 : path, sizeof j->now);
}
static void count(const char *p, u64 *bytes) { /* the size of a file or a whole folder */
    vfs_ent e;
    if (fsx_stat(p, &e))
        return;
    if (!e.dir) {
        *bytes += e.size;
        return;
    }
    fs_item *it = 0;
    int n = fs_load(p, &it);
    for (int i = 0; i < n; i++) {
        char *x = kmalloc(VFS_PATH + 260);
        if (!x)
            break;
        ksnprintf(x, VFS_PATH + 260, "%s/%s", p, it[i].name);
        if (strlen(x) < VFS_PATH)
            count(x, bytes);
        kfree(x);
    }
    kfree(it);
}
static int inside(const char *a, const char *b) { /* b is a or lies in a */
    size_t l = strlen(a);
    return strlen(b) >= l && !memcmp(a, b, l) && (!b[l] || b[l] == '/' || !strcmp(a, "/"));
}
#define PART (256u * 1024)
static u8 *cbuf; /* the buffer for copying, in parts: any size fits */
static int copy_one(job_t *j, const char *a, const char *b) {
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
        fs_item *it = 0;
        int n = fs_load(a, &it);
        if (n < 0) {
            kfree(it);
            return VE_IO;
        }
        char *x = kmalloc(2 * (VFS_PATH + 260));
        if (!x) {
            kfree(it);
            return VE_NOMEM;
        }
        char *y = x + VFS_PATH + 260;
        r = 0;
        for (int i = 0; i < n && !r && !j->stop; i++) {
            ksnprintf(x, VFS_PATH + 260, "%s/%s", a, it[i].name);
            ksnprintf(y, VFS_PATH + 260, "%s/%s", b, it[i].name);
            r = strlen(x) >= VFS_PATH || strlen(y) >= VFS_PATH ? VE_INVAL : copy_one(j, x, y);
        }
        kfree(x);
        kfree(it);
        return r;
    }
    job_name(j, a);
    u64 o = 0;
    u32 now = fs_now();
    do {
        u64 want = e.size - o < PART ? e.size - o : PART;
        int64_t n = want ? fsx_read_at(a, cbuf, o, want) : 0;
        if (n < 0 || (u64)n != want) {
            r = n < 0 ? (int)n : VE_IO;
            break;
        }
        r = o ? (int)fsx_append(b, cbuf, (u64)n) : fsx_write(b, cbuf, (u64)n, now);
        o += (u64)n;
        j->done += (u64)n;
        job_show(j);
    } while (!r && o < e.size && !j->stop);
    if ((r || j->stop) && o < e.size)
        fsx_remove(b); /* no half files */
    return r;
}
/* the drive a path is on: "" for the system disk, else the name under /drives */
static void vol(const char *p, char *o, int n) {
    o[0] = 0;
    if (!memcmp(p, "/drives/", 8)) {
        const char *s = p + 8, *e = strchr(s, '/');
        int l = e ? (int)(e - s) : (int)strlen(s);
        if (l > n - 1)
            l = n - 1;
        memcpy(o, s, (size_t)l);
        o[l] = 0;
    }
}
/* the entries to work on: the marked ones, or the one under the cursor */
static int picked(fm_t *f, int i) {
    return fm_marked(f) ? f->mark[i] : i == f->s;
}
/* copy (mv 0) or move (mv 1) the chosen entries into the folder dst */
static int transfer(win_t *w, fm_t *f, const char *dst, int mv) {
    job_t j = {mv ? TR("Verschieben", "Move") : TR("Kopieren", "Copy"), 0, 0, "", 0, w, 0};
    char a[VFS_PATH + 260], b[VFS_PATH + 260], va[40], vb[40];
    vol(dst, vb, 40);
    int nsel = 0;
    for (int i = 0; i < f->n; i++) /* first how much there is, for the bar */
        if (picked(f, i)) {
            fm_path(f, f->it[i].name, a, sizeof a);
            vol(a, va, 40);
            if (!mv || strcmp(va, vb))
                count(a, &j.total);
            nsel++;
        }
    if (!nsel)
        return 0;
    cbuf = kmalloc(PART);
    if (!cbuf)
        return VE_NOMEM;
    int r = 0, all = 0; /* all: replace every existing one without asking again */
    for (int i = 0; i < f->n && !r && !j.stop; i++) {
        if (!picked(f, i))
            continue;
        fm_path(f, f->it[i].name, a, sizeof a);
        ksnprintf(b, sizeof b, "%s/%s", strcmp(dst, "/") ? dst : "", f->it[i].name);
        if (strlen(b) >= VFS_PATH) {
            r = VE_INVAL;
            break;
        }
        if (!strcmp(a, b))
            continue; /* already there */
        if (inside(a, b)) { /* a folder into itself */
            r = VE_INVAL;
            break;
        }
        vfs_ent e;
        int ex = fsx_stat(b, &e);
        if (ex == VE_DENIED) {
            r = ex;
            break;
        }
        if (!ex && !all) {
            char t[VFS_NAME + 40];
            ksnprintf(t, sizeof t, TR("%s gibt es dort schon. Ersetzen?", "%s is there already. Replace it?"),
                      f->it[i].name);
            if (!dlg_confirm(j.title, t))
                continue;
            if (nsel > 1)
                all = 1;
        }
        vol(a, va, 40);
        if (mv && !strcmp(va, vb)) { /* on the same drive: moving is only a new name */
            if (!ex)
                fsx_rmtree(b);
            job_name(&j, a);
            job_show(&j);
            r = fsx_rename(a, b);
            continue;
        }
        if (!ex && (!e.dir || !f->it[i].dir))
            fsx_rmtree(b); /* replacing: a file, or a folder by a file or the other way round */
        r = copy_one(&j, a, b);
        if (!r && !j.stop && mv)
            r = fsx_rmtree(a); /* moved to another drive: copied, then the original goes */
    }
    kfree(cbuf);
    cbuf = 0;
    return r;
}
static int remove_all(win_t *w, fm_t *f) {
    job_t j = {TR("Löschen", "Delete"), 0, 0, "", 0, w, 0};
    char a[VFS_PATH + 260];
    for (int i = 0; i < f->n; i++)
        j.total += (u64)picked(f, i);
    int r = 0;
    for (int i = 0; i < f->n && !r && !j.stop; i++) {
        if (!picked(f, i))
            continue;
        fm_path(f, f->it[i].name, a, sizeof a);
        job_name(&j, a);
        job_show(&j);
        r = fsx_rmtree(a);
        j.done++;
    }
    return r;
}
static void fm_key(win_t *w, key_t k) {
    fm_t *f = w->st;
    char p[VFS_PATH + 260], q[VFS_PATH + 260], n[VFS_NAME + 1];
    int r = 0;
    if (k.key >= K_MENU && k.key < K_MENU + 9) { /* the Files menu uses the same keys */
        static const u16 mk[9] = {'c', 'm', 'r', K_DEL, 'n', 'o', 'k', 'e', 'f'};
        k.key = mk[k.key - K_MENU];
        k.mods = 0;
    }
    /* moving; with Shift it marks everything from where it began */
    if (k.key == K_UP || k.key == K_DOWN || k.key == K_HOME || k.key == K_END || k.key == K_PGUP ||
        k.key == K_PGDN) {
        int old = f->s, page = ch(w) - 3 > 1 ? ch(w) - 3 : 1;
        if (k.key == K_UP && f->s)
            f->s--;
        else if (k.key == K_DOWN && f->s < f->n - 1)
            f->s++;
        else if (k.key == K_HOME)
            f->s = 0;
        else if (k.key == K_END)
            f->s = f->n ? f->n - 1 : 0;
        else if (k.key == K_PGUP)
            f->s = f->s > page ? f->s - page : 0;
        else if (k.key == K_PGDN)
            f->s = f->s + page < f->n ? f->s + page : (f->n ? f->n - 1 : 0);
        if (k.mods & M_SHIFT && f->n) {
            if (f->anchor < 0)
                f->anchor = old;
            fm_span(f);
        } else
            fm_unmark(f);
        return;
    }
    if (k.key == 'a' && k.mods & M_CTRL && f->mark && f->n) { /* Ctrl+A: all */
        memset(f->mark, 1, (size_t)f->n);
        f->anchor = 0;
        return;
    }
    if (k.key == K_BS) {
        if (strcmp(f->cwd, "/")) {
            ksnprintf(p, sizeof p, "%s/..", f->cwd);
            vfs_norm("/", p, f->cwd, VFS_PATH);
            f->s = f->top = 0;
            fm_load(f);
        }
        return;
    }
    if (k.key == 'n' || k.key == 'N') {
        app_write(0);
        return;
    }
    if (k.key == 'k' || k.key == 'K') { /* a Console in the chosen folder, or in this one */
        if (f->n && f->it[f->s].dir)
            fm_path(f, f->it[f->s].name, p, sizeof p);
        else
            strlcpy_(p, f->cwd, sizeof p);
        prog_open("commands", p);
        return;
    }
    if (k.key == 'o' || k.key == 'O') {
        n[0] = 0;
        if (dlg_input(TR("Neuer Ordner", "New folder"), TR("Name:", "Name:"), n, VFS_NAME)) {
            fm_path(f, n, p, sizeof p);
            r = fsx_mkdir(p, fs_now());
            fm_load(f);
        }
    } else if (f->n && k.key == K_ENTER) {
        fm_path(f, f->it[f->s].name, p, sizeof p);
        if (f->it[f->s].dir) {
            vfs_ent e;
            r = fsx_stat(p, &e);
            if (r == VE_DENIED)
                return;
            if (!r) {
                strlcpy_(f->cwd, p, VFS_PATH);
                f->s = f->top = 0;
                fm_load(f);
            }
        } else {
            size_t L = strlen(p);
            if (L > 4 && !strcmp(p + L - 4, ".vup")) { /* an update for Violyx itself */
                prog_open("update", p);
                return;
            }
            if (L > 4 && !strcmp(p + L - 4, ".vpk")) {
                r = fs_ok() ? prog_install(p)
                    : dlg_confirm(TR("Programm", "Program"),
                                  TR("Dieses Programm jetzt starten?", "Start this program now?"))
                        ? prog_run_file(p, 0)
                        : VE_DENIED;
                if (r == VE_DENIED || r == 1) /* 1: a screen saver, the kernel has told */
                    return;
                if (!r && fs_ok()) {
                    dlg_msg(TR("Programm", "Program"), TR("Installiert. Du findest es unter F2.",
                                                          "Installed. Find it under F2."));
                    return;
                }
            } else if (L > 4 && !strcmp(p + L - 4, ".vwp")) { /* an old picture of Paint */
                prog_open("paint", p);
                return;
            } else if (view_is_image(p)) {
                app_view(p);
                return;
            } else if (is_music(p)) { /* XZN plays it, a running XZN takes it into its list */
                prog_open("xzn", p);
                return;
            } else {
                app_write(p);
                return;
            }
        }
    } else if (!strcmp(f->cwd, "/drives")) {
        if (f->n && (k.key == 'f' || k.key == 'F')) {
            drive_format(f->it[f->s].name);
            fm_load(f);
            return;
        }
        if (f->n && (k.key == 'e' || k.key == 'E')) {
            r = fsx_eject(f->it[f->s].name);
            if (!r) {
                ksnprintf(p, sizeof p,
                          TR("%s kann jetzt abgezogen werden.", "%s can be removed now."),
                          f->it[f->s].name);
                dlg_msg(TR("Auswerfen", "Eject"), p);
            }
        }
    } else if (f->n && (k.key == 'c' || k.key == 'C' || k.key == 'm' || k.key == 'M')) {
        /* copy or move: only the folder they go to is asked for, the names stay */
        int mv = k.key == 'm' || k.key == 'M';
        char d[VFS_PATH], t[VFS_PATH];
        if (!memcmp(f->cwd, "/drives/", 8) && fs_ok())
            strlcpy_(d, "/home/", VFS_PATH);
        else if (fsx_first(t, VFS_PATH))
            ksnprintf(d, VFS_PATH, "%s/", t);
        else
            ksnprintf(d, VFS_PATH, "%s/", strcmp(f->cwd, "/") ? f->cwd : "");
        const char *tt = mv ? TR("Verschieben", "Move") : TR("Kopieren", "Copy");
        if (dlg_input(tt, TR("In den Ordner:", "Into the folder:"), d, VFS_PATH - 1)) {
            vfs_ent e;
            if (vfs_norm(f->cwd, d, q, VFS_PATH))
                r = VE_INVAL;
            else if ((r = fsx_stat(q, &e)) == VE_DENIED)
                return;
            else if (!r && !e.dir)
                r = VE_NOTDIR;
            if (!r)
                r = transfer(w, f, q, mv);
            fm_load(f);
        }
    } else if (f->n && (k.key == 'r' || k.key == 'R')) {
        /* a new name, or a whole new path from / on */
        fm_path(f, f->it[f->s].name, p, sizeof p);
        strlcpy_(q, p, VFS_PATH);
        if (dlg_input(TR("Umbenennen", "Rename"), TR("Neuer Pfad:", "New path:"), q,
                      VFS_PATH - 1)) {
            char t[VFS_PATH];
            if (vfs_norm(f->cwd, q, t, VFS_PATH))
                r = VE_INVAL;
            else if (strcmp(p, t))
                r = fsx_rename(p, t);
            fm_load(f);
        }
    } else if (f->n && k.key == K_DEL) {
        char t[300];
        int c = fm_marked(f);
        if (c > 1)
            ksnprintf(t, sizeof t, TR("%d Einträge samt Inhalt löschen?",
                                      "Delete %d entries with their contents?"), c);
        else {
            int i = c ? 0 : f->s;
            while (c && !f->mark[i])
                i++;
            ksnprintf(t, sizeof t,
                      f->it[i].dir ? TR("Ordner %s samt Inhalt löschen?",
                                        "Delete folder %s with contents?")
                                   : TR("%s löschen?", "Delete %s?"),
                      f->it[i].name);
        }
        if (dlg_confirm(TR("Löschen", "Delete"), t)) {
            r = remove_all(w, f);
            fm_load(f);
        }
    }
    if (r)
        dlg_msg(TR("Dateien", "Files"), vfs_errstr(r, cfg_lang));
}
static void fm_tick(win_t *w) {
    fm_t *f = w->st;
    if (f->gen == fsx_gen)
        return;
    if (!fsx_quiet(f->cwd)) {
        strlcpy_(f->cwd, "/drives", VFS_PATH);
        f->s = f->top = 0;
    }
    fm_load(f);
}
static void fm_free(win_t *w) {
    fm_t *f = w->st;
    kfree(f->it);
    kfree(f->mark);
    kfree(f);
}
static void fm_free_direct(void *p) {
    fm_t *f = p;
    kfree(f->it);
    kfree(f->mark);
    kfree(f);
}
static const app_t fm_app = {fm_draw, fm_key, fm_tick, 0, fm_free};
void app_files(void) {
    fm_t *f = kmalloc(sizeof *f);
    if (!f)
        return;
    memset(f, 0, sizeof *f);
    strlcpy_(f->cwd, fsx_home(), VFS_PATH);
    if (!fsx_quiet(f->cwd))
        strlcpy_(f->cwd, "/drives", VFS_PATH);
    fm_load(f);
    win_t *mw = win_open(TR("Dateien", "Files"), 3, 2, 64, 18, &fm_app, f);
    win_menu(
        mw, TR("Dateien", "Files"),
        TR("Kopieren (C)|Verschieben (M)|Umbenennen (R)|Löschen (Entf)|Neue Datei (N)|Neuer Ordner "
           "(O)|Mit Konsole öffnen (K)|Auswerfen (E)|Formatieren (F)",
           "Copy (C)|Move (M)|Rename (R)|Delete (Del)|New file (N)|New folder (O)|Open in Console "
           "(K)|Eject (E)|Format (F)"));
    if (!mw)
        fm_free_direct(f);
}
void prog_main(void) {
    app_files();
}
