/* Console: the command line of Violyx, a program in ring 3 */
#include "common.h"
#include "datefmt.h"
#include "web/web.h"
/* ---------- Console ---------- */
#define SL 400 /* lines kept in the output */
#define SW 78
#define SH 32 /* earlier inputs, reached with Shift+Up */
typedef struct {
    char l[SL][SW + 1];
    int n;
    char in[SW];
    int il, ic; /* length and cursor position of the input */
    int top;
    char cwd[VFS_PATH];
    char hist[SH][SW];
    int hn, hp;
} sh_t;
static void sh_put(sh_t *s, const char *t) {
    if (s->n == SL) {
        memmove(s->l[0], s->l[1], (SL - 1) * (SW + 1));
        s->n--;
    }
    strlcpy_(s->l[s->n++], t, SW + 1);
    s->top = 0;
}
#define HOLE_MAX (1024 * 1024)
static sh_t *sh_cur;
static void sh_prog(const char *t) {
    sh_put(sh_cur, t);
    ui_render();
    ui_show();
}
typedef struct {
    sh_t *s;
    int n;
} shl;
static int sh_ls(const vfs_ent *e, void *x) {
    shl *l = x;
    char b[100], z[16];
    sizes(e->size, z, 16);
    if (e->dir)
        ksnprintf(b, 100, "[%s]", e->name);
    else
        ksnprintf(b, 100, "%24s %s", e->name, z);
    sh_put(l->s, b);
    l->n++;
    return 0;
}
static void sh_err(sh_t *s, int r) {
    if (r)
        sh_put(s, vfs_errstr(r, cfg_lang));
}
static int sh_path(sh_t *s, const char *a, char *o) {
    if (vfs_norm(s->cwd, a, o, VFS_PATH)) {
        sh_err(s, VE_INVAL);
        return -1;
    }
    return 0;
}
/* unzip: a ZIP archive into a folder. Stored and deflated files, no ZIP64 and no encryption;
 * names with .. or a leading / are refused, so nothing lands outside the folder. */
long prog_inflate(const u8 *in, u64 n, u8 *out, u64 cap);
static u32 zcrc(const u8 *d, u64 n) {
    static u32 tab[256];
    if (!tab[1])
        for (u32 i = 0; i < 256; i++) {
            u32 c = i;
            for (int k = 0; k < 8; k++)
                c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            tab[i] = c;
        }
    u32 c = 0xFFFFFFFFu;
    for (u64 i = 0; i < n; i++)
        c = tab[(c ^ d[i]) & 255] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}
static u32 z16(const u8 *p) {
    return (u32)p[0] | (u32)p[1] << 8;
}
static u32 z32(const u8 *p) {
    return z16(p) | z16(p + 2) << 16;
}
/* every folder on the way to a file */
static void zdirs(const char *path) {
    char b[VFS_PATH];
    strlcpy_(b, path, VFS_PATH);
    for (char *q = b + 1; *q; q++)
        if (*q == '/') {
            *q = 0;
            vfs_ent e;
            if (fsx_stat(b, &e))
                fsx_mkdir(b, fs_now());
            *q = '/';
        }
}
static void sh_unzip(sh_t *s, const char *zip, const char *dir) {
    vfs_ent e;
    char m[VFS_PATH + 64];
    if (fsx_stat(zip, &e) || e.dir) {
        sh_err(s, VE_NOENT);
        return;
    }
    if (e.size < 22 || e.size > (512ull << 20)) {
        sh_err(s, VE_FORMAT);
        return;
    }
    u8 *z = kmalloc(e.size + 64);
    if (!z) {
        sh_err(s, VE_NOSPC);
        return;
    }
    u64 n = e.size;
    int64_t got = fsx_read(zip, z, n);
    memset(z + n, 0, 64);
    /* the end of the central directory, at most 64 KB of comment behind it */
    long eo = -1;
    for (long i = (long)n - 22; got == (int64_t)n && i >= 0 && i >= (long)n - 65557; i--)
        if (z32(z + i) == 0x06054b50) {
            eo = i;
            break;
        }
    if (eo < 0) {
        sh_put(s, TR("Kein ZIP-Archiv", "Not a ZIP archive"));
        kfree(z);
        return;
    }
    u32 cnt = z16(z + eo + 10), cdo = z32(z + eo + 16);
    if (fsx_stat(dir, &e))
        fsx_mkdir(dir, fs_now());
    u32 files = 0, bad = 0;
    u64 bytes = 0;
    u64 at = cdo;
    for (u32 i = 0; i < cnt; i++) {
        if (at + 46 > n || z32(z + at) != 0x02014b50) {
            bad++;
            break;
        }
        const u8 *c = z + at;
        if (at + 46 + z16(c + 28) + z16(c + 30) + z16(c + 32) > n) { /* the entry within the file */
            bad++;
            break;
        }
        u32 flags = z16(c + 8), meth = z16(c + 10), crc = z32(c + 16), csz = z32(c + 20),
            usz = z32(c + 24), nl = z16(c + 28), xl = z16(c + 30), cl = z16(c + 32), lo = z32(c + 42);
        char name[VFS_PATH];
        u32 k = nl < VFS_PATH - 1 ? nl : VFS_PATH - 1;
        memcpy(name, c + 46, k);
        name[k] = 0;
        at += 46 + nl + xl + cl;
        int dirent = k && name[k - 1] == '/';
        if (dirent)
            name[--k] = 0;
        int safe = k && name[0] != '/' && !strstr(name, "..") && !strchr(name, '\\') && nl < VFS_PATH - 1;
        char path[VFS_PATH];
        if (!safe || ksnprintf(path, VFS_PATH, "%s/%s", dir, name) >= VFS_PATH) {
            ksnprintf(m, sizeof m, TR("Übersprungen: %s", "Skipped: %s"), name);
            sh_put(s, m);
            bad++;
            continue;
        }
        if (dirent) {
            zdirs(path);
            if (fsx_stat(path, &e))
                fsx_mkdir(path, fs_now());
            continue;
        }
        if ((flags & 1) || (meth != 0 && meth != 8) || csz == 0xFFFFFFFFu || usz == 0xFFFFFFFFu ||
            (u64)lo + 30 > n || z32(z + lo) != 0x04034b50) {
            ksnprintf(m, sizeof m, TR("Nicht lesbar: %s", "Cannot read: %s"), name);
            sh_put(s, m);
            bad++;
            continue;
        }
        u64 d = (u64)lo + 30 + z16(z + lo + 26) + z16(z + lo + 28);
        if (d + csz > n) {
            bad++;
            continue;
        }
        u8 *o = meth ? kmalloc(usz ? usz : 1) : z + d;
        long ol = !o ? -1 : meth ? prog_inflate(z + d, csz, o, usz) : (long)csz;
        if (ol != (long)usz || zcrc(o, usz) != crc) {
            ksnprintf(m, sizeof m, TR("Beschädigt: %s", "Damaged: %s"), name);
            sh_put(s, m);
            bad++;
        } else {
            zdirs(path);
            int r = fsx_write(path, o, usz, fs_now());
            if (r) {
                ksnprintf(m, sizeof m, "%s: %s", name, vfs_errstr(r, cfg_lang));
                sh_put(s, m);
                bad++;
            } else {
                files++;
                bytes += usz;
            }
        }
        if (meth && o)
            kfree(o);
    }
    kfree(z);
    ksnprintf(m, sizeof m, TR("%u Dateien (%ld KB) nach %s%s", "%u files (%ld KB) into %s%s"), files,
              (long)((bytes + 1023) / 1024), dir,
              bad ? TR(", mit Fehlern", ", with errors") : "");
    sh_put(s, m);
}

/* A report of the system, line by line */
static void sh_report(sh_t *s, int kind) {
    char *b = kmalloc(65536);
    if (!b)
        return;
    int n = sys_report(kind, b, 65536);
    if (n < 0)
        sh_err(s, n);
    else {
        char *p = b;
        while (*p) {
            char *e = strchr(p, '\n');
            if (e)
                *e = 0;
            sh_put(s, p);
            if (!e)
                break;
            p = e + 1;
        }
    }
    kfree(b);
}
/* All commands: names (aliases separated by spaces), arguments and a short description */
static const struct {
    const char *n, *ade, *aen, *de, *en;
} sh_cmds[] = {
    {"dir ls", "[ORDNER]", "[FOLDER]", "Zeigt den Inhalt eines Ordners mit den Größen.",
     "Shows what is in a folder, with sizes."},
    {"cd", "[ORDNER]", "[FOLDER]",
     "Wechselt den Ordner. .. geht eine Ebene hoch, ohne Angabe nach /.",
     "Changes the folder. .. goes up one level, nothing goes to /."},
    {"pwd", "", "", "Zeigt den aktuellen Ordner.", "Shows the current folder."},
    {"mkdir", "NAME", "NAME", "Legt einen Ordner an.", "Creates a folder."},
    {"del rm rmdir", "NAME", "NAME", "Löscht eine Datei oder einen leeren Ordner.",
     "Deletes a file or an empty folder."},
    {"cp", "QUELLE ZIEL", "SOURCE TARGET",
     "Kopiert Dateien und ganze Ordner, auch zwischen Platte und Stick.",
     "Copies files and whole folders, also between disk and stick."},
    {"mv", "QUELLE ZIEL", "SOURCE TARGET",
     "Verschiebt oder benennt um. Ist ZIEL ein Ordner, landet es darin.",
     "Moves or renames. If TARGET is a folder, it goes into it."},
    {"type cat", "DATEI", "FILE", "Zeigt eine Textdatei (bis 16 KB).",
     "Shows a text file (up to 16 KB)."},
    {"edit", "[DATEI]", "[FILE]", "Öffnet die Datei in Schreiben.", "Opens the file in Write."},
    {"view bild", "DATEI", "FILE", "Öffnet ein Bild im Bildbetrachter.",
     "Opens a picture in the image viewer."},
    {"cc", "DATEI.c|.bas [-o X.vpk] [-s 60x18] [-t Titel]", "FILE.c|.bas [-o X.vpk] [-s 60x18] [-t Title]",
     "Übersetzt ein C- oder BASIC-Programm zu einem Paket. Ohne Optionen nimmt cc Titel, Größe und Icon aus den #pragma vpk-Zeilen (C) oder TITEL, FENSTER und SYMBOL am Anfang (BASIC) (cc ohne Datei: alles).",
     "Compiles a C or BASIC program into a package. Without options cc takes title, size and icon from the #pragma vpk lines (C) or TITLE, SCREEN and ICON at the start (BASIC) (cc without a file: everything)."},
    {"build", "[ORDNER] [-k SCHLÜSSEL] [-n NOTIZEN]", "[FOLDER] [-k KEY] [-n NOTES]",
     "Baut Violyx aus seinem Quellcode (ohne Ordner: der aktuelle) nach ORDNER/build: violyx.img, .iso und .vdi. Mit dem Update-Schlüssel signiert, dazu das Update.",
     "Builds Violyx from its source code (without a folder: the current one) into FOLDER/build: violyx.img, .iso and .vdi. With the update key signed, and the update."},
    {"unzip", "DATEI.zip [ORDNER]", "FILE.zip [FOLDER]",
     "Entpackt ein ZIP-Archiv, ohne Ordner in einen neuen Ordner neben der Datei mit ihrem Namen (z. B. den Quellcode von Violyx, danach: build ORDNER).",
     "Unpacks a ZIP archive, without a folder into a new folder next to it with its name (for example the source code of Violyx, then: build FOLDER)."},
    {"basic", "DATEI.bas", "FILE.bas", "Startet ein BASIC-Programm (ohne Datei: alle Befehle). Beispiele: /home/Examples.",
     "Starts a BASIC program (without a file: all commands). Examples: /home/Examples."},
    {"df", "", "", "Zeigt den freien Platz der Systemplatte.",
     "Shows the free space of the system disk."},
    {"eject", "usb1 / cd1", "usb1 / cd1", "Meldet einen USB-Stick sicher ab oder öffnet das CD-Laufwerk.",
     "Signs a USB stick off safely or opens the CD drive."},
    {"format", "usb1", "usb1", "Formatiert einen USB-Stick mit FAT32 oder exFAT.",
     "Formats a USB stick with FAT32 or exFAT."},
    {"grow", "", "", "Vergrößert den Violyx-Datenbereich auf das ganze Laufwerk (fragt vorher).",
     "Grows the Violyx data area to the whole drive (asks first)."},
    {"update", "[DATEI.vup]", "[FILE.vup]", "Aktualisiert Violyx, online oder aus einer Update-Datei.",
     "Updates Violyx, online or from an update file."},
    {"usb", "", "", "Listet USB-Controller und -Geräte.", "Lists USB controllers and devices."},
    {"install", "DATEI.vpk | DATEI.bas", "FILE.vpk | FILE.bas", "Installiert ein Programm.",
     "Installs a program."},
    {"run", "NAME | DATEI.vpk", "NAME | FILE.vpk",
     "Startet ein installiertes Programm oder ein Paket.",
     "Starts an installed program or a package."},
    {"uninstall", "NAME", "NAME", "Entfernt ein Programm mit seinen Daten.",
     "Removes a program and its data."},
    {"web", "[ADRESSE]", "[ADDRESS]", "Öffnet den Browser.", "Opens the browser."},
    {"uhr clock", "", "", "Öffnet die Uhr.", "Opens the clock."},
    {"netz net", "", "", "Zeigt Netzwerkkarte, Adresse, Gateway und DNS.",
     "Shows network card, address, gateway and DNS."},
    {"ping", "NAME", "NAME", "Schickt vier Pings an einen Rechner.", "Sends four pings to a host."},
    {"hole fetch", "ADRESSE", "ADDRESS", "Lädt eine Seite und zeigt Status und Anfang.",
     "Loads a page and shows its status and beginning."},
    {"netdiag", "", "", "Ausführliche Netzwerkdiagnose.", "Detailed network diagnosis."},
    {"info", "", "", "Zeigt das System auf einen Blick: Prozessor, Speicher, Platte, Bildschirm und mehr.",
     "Shows the system at a glance: processor, memory, disk, screen and more."},
    {"ver", "", "", "Zeigt die Version.", "Shows the version."},
    {"zeit time", "", "", "Zeigt Datum und Uhrzeit.", "Shows date and time."},
    {"mem", "", "", "Zeigt den Arbeitsspeicher.", "Shows the memory."},
    {"geraete devices pci", "[alle]", "[all]", "PCI-Geräte, mit alle auch Brücken und Ähnliches.",
     "PCI devices, with all also bridges and the like."},
    {"sound", "[test]", "[test]", "Soundgeräte und Ausgänge, mit Testton. sound test: Stereotest.",
     "Sound devices and outputs, with a test tone. sound test: stereo test."},
    {"neustart restart reboot", "", "", "Startet Violyx geordnet neu.",
     "Restarts Violyx in order."},
    {"echo", "TEXT", "TEXT", "Gibt den Text aus.", "Prints the text."},
    {"cls clear", "", "", "Leert die Ausgabe.", "Clears the output."},
    {"hilfe help", "[BEFEHL]", "[COMMAND]", "Übersicht, oder die Hilfe zu einem Befehl.",
     "Overview, or the help for one command."},
};
#define NCMD ((int)(sizeof sh_cmds / sizeof sh_cmds[0]))
static int sh_is(const char *names, const char *w) {
    size_t l = strlen(w);
    for (const char *p = names; *p;) {
        const char *e = p;
        while (*e && *e != ' ')
            e++;
        if ((size_t)(e - p) == l && !memcmp(p, w, l))
            return 1;
        p = *e ? e + 1 : e;
    }
    return 0;
}
static void sh_help(sh_t *s, const char *a) {
    if (!*a) {
        static const char *de[] = {"Dateien:   dir cd pwd mkdir del cp mv type edit view df",
                                   "Sticks:    eject format usb",
                                   "Programme: install run uninstall web uhr",
                                   "Netz:      netz ping hole netdiag",
                                   "System:    info ver zeit mem geraete sound neustart echo cls",
                                   "hilfe BEFEHL erklärt einen Befehl. Pfeile und Bild: blättern,",
                                   "Shift+Pfeil hoch: frühere Eingaben, Tab ergänzt Befehle und",
                                   "Namen. Namen mit Leerzeichen in Anführungszeichen:",
                                   "cp \"Mein Lied.mp3\" /home"},
                          *en[] = {"Files:     dir cd pwd mkdir del cp mv type edit view df",
                                   "Sticks:    eject format usb",
                                   "Programs:  install run uninstall web clock",
                                   "Network:   net ping fetch netdiag",
                                   "System:    info ver time mem devices sound restart echo cls",
                                   "help COMMAND explains a command. Arrows and Page: scroll,",
                                   "Shift+Up: earlier inputs, Tab completes commands and names.",
                                   "Names with spaces in quotes:",
                                   "cp \"My song.mp3\" /home"};
        for (int i = 0; i < 9; i++)
            sh_put(s, TR(de[i], en[i]));
        return;
    }
    for (int i = 0; i < NCMD; i++)
        if (sh_is(sh_cmds[i].n, a)) {
            char b[SW + 1];
            ksnprintf(b, sizeof b, "%s %s", a, TR(sh_cmds[i].ade, sh_cmds[i].aen));
            sh_put(s, b);
            ksnprintf(b, sizeof b, "  %s", TR(sh_cmds[i].de, sh_cmds[i].en));
            sh_put(s, b);
            if (strchr(sh_cmds[i].n, ' ')) {
                ksnprintf(b, sizeof b, TR("  Auch: %s", "  Also: %s"), sh_cmds[i].n);
                sh_put(s, b);
            }
            return;
        }
    sh_put(s,
           TR("Diesen Befehl gibt es nicht. Tippe: hilfe", "There is no such command. Type: help"));
}
/* One word: quotes allow spaces ("My song.mp3"). The word is ended with a 0. */
static char *sh_word(char **p) {
    char *s = *p;
    while (*s == ' ')
        s++;
    char *w = s;
    if (*s == '"') {
        w = ++s;
        while (*s && *s != '"')
            s++;
    } else
        while (*s && *s != ' ')
            s++;
    if (*s)
        *s++ = 0;
    while (*s == ' ')
        s++;
    *p = s;
    return w;
}
static void sh_exec(sh_t *s) {
    if (!fsx_quiet(s->cwd))
        strlcpy_(s->cwd, "/drives", VFS_PATH);
    char line[SW + 4];
    ksnprintf(line, SW + 4, "> %s", s->in);
    sh_put(s, line);
    if (s->in[0] && (!s->hn || strcmp(s->hist[s->hn - 1], s->in))) { /* remember the input */
        if (s->hn == SH) {
            memmove(s->hist[0], s->hist[1], (SH - 1) * SW);
            s->hn--;
        }
        strlcpy_(s->hist[s->hn++], s->in, SW);
    }
    s->hp = s->hn;
    char *rest = s->in, *c = sh_word(&rest);
    static char two[SW];
    strlcpy_(two, rest, SW); /* for mv/cp, which take two words */
    char *a = rest;
    size_t al = strlen(a);
    while (al && a[al - 1] == ' ')
        a[--al] = 0;
    if (a[0] == '"' && strcmp(c, "echo")) { /* one name in quotes */
        a++;
        al--;
        if (al && a[al - 1] == '"')
            a[--al] = 0;
    }
    char b[80];
    static char p[VFS_PATH], q[VFS_PATH];
    if (!*c) {
    } else if (!strcmp(c, "hilfe") || !strcmp(c, "help")) {
        sh_help(s, a);
    } else if (!strcmp(c, "cls") || !strcmp(c, "clear"))
        s->n = 0;
    else if (!strcmp(c, "ver"))
        sh_put(s, "Violyx " VERSION);
    else if (!strcmp(c, "echo"))
        sh_put(s, a);
    else if ((!strcmp(c, "netz") || !strcmp(c, "net"))) {
        for (int i = 0; i < 6; i++) {
            net_info(b, 80, i);
            if (b[0])
                sh_put(s, b);
        }
    } else if (!strcmp(c, "ping")) {
        if (!*a)
            sh_put(s, TR("Aufruf: ping NAME", "Usage: ping NAME"));
        else {
            u32 ip;
            char t[16];
            int r = net_resolve(a, &ip, t);
            if (r == -3)
                sh_put(s, net_status());
            else if (r == -2)
                sh_put(s, TR("Abgebrochen.", "Cancelled."));
            else if (r)
                sh_put(s, TR("Name nicht gefunden.", "Name not found."));
            else {
                int rx = 0, n = 0;
                ksnprintf(b, 80, TR("Ping an %s [%s]", "Pinging %s [%s]"), a, t);
                sh_put(s, b);
                ui_render();
                ui_show();
                for (int i = 1; i <= 4; i++) {
                    int ms = 0, ttl = 0;
                    r = net_ping(ip, i, &ms, &ttl);
                    if (r == -2) {
                        sh_put(s, TR("Abgebrochen.", "Cancelled."));
                        break;
                    }
                    n++;
                    if (r == 0) {
                        rx++;
                        if (ms)
                            ksnprintf(b, 80,
                                      TR("Antwort von %s: Folge %d, Zeit %d ms, TTL %d",
                                         "Reply from %s: seq %d, time %d ms, TTL %d"),
                                      t, i, ms, ttl);
                        else
                            ksnprintf(b, 80,
                                      TR("Antwort von %s: Folge %d, Zeit <10 ms, TTL %d",
                                         "Reply from %s: seq %d, time <10 ms, TTL %d"),
                                      t, i, ttl);
                    } else
                        ksnprintf(b, 80, TR("Zeitüberschreitung (Folge %d)", "Timed out (seq %d)"),
                                  i);
                    sh_put(s, b);
                    ui_render();
                    ui_show();
                }
                ksnprintf(b, 80, TR("%d gesendet, %d empfangen", "%d sent, %d received"), n, rx);
                sh_put(s, b);
            }
        }
    } else if ((!strcmp(c, "hole") || !strcmp(c, "fetch"))) {
        if (!*a)
            sh_put(s, TR("Aufruf: hole ADRESSE", "Usage: fetch ADDRESS"));
        else {
            char *w = kmalloc(HOLE_MAX);
            http_res r;
            if (!w)
                sh_put(s, TR("Nicht genug Speicher.", "Not enough memory."));
            else {
                sh_cur = s;
                int n = http_fetch(a, 0, w, HOLE_MAX, &r, sh_prog, HTTP_NOCOOKIE);
                if (n < 0)
                    sh_put(s, r.err);
                else {
                    ksnprintf(b, 80, "HTTP %d, %d bytes, %s%s", r.status, r.length,
                              r.tls ? TR("verschlüsselt, Zertifikat geprüft",
                                         "encrypted, certificate verified")
                                    : TR("UNVERSCHLÜSSELT", "NOT ENCRYPTED"),
                              r.truncated ? TR(", gekürzt", ", truncated") : "");
                    sh_put(s, b);
                    if (r.tls && tls_weak())
                        sh_put(s,
                               TR("Warnung: CPU ohne Zufallsgenerator, Verschlüsselung schwächer.",
                                  "Warning: CPU has no random generator, encryption is weaker."));
                    if (r.type[0]) {
                        ksnprintf(b, 80, TR("Typ: %s", "Type: %s"), r.type);
                        sh_put(s, b);
                    }
                    char *p = w;
                    for (int l = 0; l < 14 && *p;) {
                        char *e = p;
                        while (*e && *e != '\n')
                            e++;
                        char sv = *e;
                        *e = 0;
                        if (e > p && e[-1] == '\r')
                            e[-1] = 0;
                        for (char *q = p; *q; q++)
                            if (*q == '\t')
                                *q = ' ';
                        while (*p == ' ')
                            p++;
                        if (*p) {
                            sh_put(s, p);
                            l++;
                        }
                        *e = sv;
                        p = *e ? e + 1 : e;
                    }
                }
                kfree(w);
            }
        }
    } else if (!strcmp(c, "web"))
        web_app_open(*a ? a : 0);
    else if ((!strcmp(c, "neustart") || !strcmp(c, "restart") || !strcmp(c, "reboot"))) {
        reboot();
    } else if (!strcmp(c, "hallo") && !*a) { /* not in the help: a small surprise */
        sh_put(s, "hey!");
    } else if (!strcmp(c, "info")) {
        sh_report(s, REP_INFO);
        snd_tone(1320, 45, 25, 0, 0); /* a short beep: here it is */
    } else if (!strcmp(c, "mem")) {
        sh_report(s, REP_MEM);
    } else if ((!strcmp(c, "zeit") || !strcmp(c, "time"))) {
        rtc_t r;
        rtc_read(&r);
        char d[24];
        date_fmt(d, 24, r.year, r.mon, r.day, cfg_lang);
        ksnprintf(b, 80, "%s  %02d:%02d:%02d", d, r.h, r.m, r.s);
        sh_put(s, b);
    } else if (!strcmp(c, "usb"))
        sh_report(s, REP_USB);
    else if (!strcmp(c, "pci") || !strcmp(c, "geraete") || !strcmp(c, "devices")) {
        sh_report(s, !strcmp(a, "alle") || !strcmp(a, "all") ? REP_DEVICES_ALL : REP_DEVICES);
    } else if (!strcmp(c, "sound") && (!strcmp(a, "test") || !strcmp(a, "stereo"))) {
        /* left, right, both alike, both opposite: shows a missing, swapped or inverted channel */
        sh_put(s, TR("Stereotest, je 1 Sekunde:", "Stereo test, 1 second each:"));
        sh_put(s, TR("  1 nur links   2 nur rechts   3 beide gleich (Mitte)",
                     "  1 left only   2 right only   3 both alike (centre)"));
        sh_put(s, TR("  4 beide gegenläufig: klingt diffus, ohne Mitte",
                     "  4 both opposite: sounds diffuse, without centre"));
        sh_put(s, TR("Richtig: 3 klar in der Mitte, 4 hohl.",
                     "Right: 3 clear in the centre, 4 hollow."));
        sh_put(s, TR("Umgekehrt: ein Kanal ist verpolt.", "The other way round: one channel is inverted."));
        for (int i = 0; i < 4; i++)
            snd_tone_pan(330, 900, 70, 1, i * 1200, i == 0 ? 1 : i == 1 ? 2 : i == 2 ? 0 : 3);
    } else if (!strcmp(c, "sound")) {
        sh_report(s, REP_SOUND);
        snd_tone(523, 140, 70, 1, 0);
        snd_tone(659, 140, 70, 1, 150);
        snd_tone(784, 220, 70, 1, 300);
    } else if (!strcmp(c, "netdiag"))
        sh_report(s, REP_NETDIAG);
    else if (!strcmp(c, "install")) {
        if (vfs_norm(s->cwd, a, p, VFS_PATH))
            sh_err(s, VE_INVAL);
        else {
            size_t L = strlen(p);
            int bas = L > 4 && (p[L - 4] == '.') && (p[L - 3] | 32) == 'b' && (p[L - 2] | 32) == 'a' &&
                      (p[L - 1] | 32) == 's';
            static u8 ic[576];
            char which[VFS_PATH];
            int ir = bas ? bas_icon(p, ic, which, VFS_PATH) : 1;
            if (ir == 2) {
                char m[VFS_PATH + 80];
                ksnprintf(m, sizeof m, TR("%s ist kein brauchbares Bild, es bekommt das Symbol von BASIC.",
                                          "%s is not a usable picture, it gets the icon of BASIC."),
                          which);
                sh_put(s, m);
            }
            int r = bas ? prog_install_basic(p, ir ? 0 : ic) : prog_install(p);
            if (r < 0)
                sh_err(s, r);
            else
                sh_put(s, TR("Installiert.", "Installed."));
        }
    } else if (!strcmp(c, "basic")) {
        if (!*a) {
            int r = prog_open("basic", 0);
            if (r < 0)
                sh_err(s, r);
        } else if (!sh_path(s, a, p)) {
            static char cl[VFS_PATH + 4];
            ksnprintf(cl, sizeof cl, "\"%s\"", p);
            int r = prog_open("basic", cl);
            if (r < 0)
                sh_err(s, r);
        }
    } else if (!strcmp(c, "run")) {
        size_t L = strlen(a);
        int r;
        if (L > 4 && !strcmp(a + L - 4, ".vpk")) {
            if (vfs_norm(s->cwd, a, p, VFS_PATH))
                r = VE_INVAL;
            else
                r = prog_run_file(p, 0);
        } else
            r = prog_run(a);
        if (r)
            sh_err(s, r);
    } else if (!strcmp(c, "uninstall")) {
        /* a program that came with Violyx has no app.vpk of its own: it stays, only its data
         * (settings, playlist, best scores) can go */
        char f[VFS_PATH], q[200];
        vfs_ent e;
        ksnprintf(f, VFS_PATH, "/programs/%s", a);
        int own = *a && !fsx_stat(f, &e); /* the folder is there, */
        ksnprintf(f, VFS_PATH, "/programs/%s/app.vpk", a);
        own = own && fsx_stat(f, &e) != 0; /* but no package in it */
        ksnprintf(q, sizeof q,
                  TR("%s gehört zu Violyx und bleibt. Gelöscht werden nur seine Daten "
                     "(Einstellungen, Rekorde, Listen). Fortfahren?",
                     "%s is part of Violyx and stays. Only its data is deleted (settings, best "
                     "scores, lists). Go on?"),
                  a);
        if (own && !dlg_confirm(TR("Daten löschen", "Delete data"), q)) {
            sh_put(s, TR("Nichts gelöscht.", "Nothing deleted."));
            return;
        }
        int r = prog_uninstall(a);
        if (r)
            sh_err(s, r);
        else
            sh_put(s, own ? TR("Daten gelöscht, das Programm bleibt.", "Data deleted, the program stays.")
                          : TR("Entfernt.", "Removed."));
    } else if (!strcmp(c, "eject")) {
        if (!*a && !memcmp(s->cwd, "/drives/", 8))
            a = s->cwd + 8;
        char dn[8];
        int k = 0;
        while (a[k] && a[k] != '/' && k < 7) {
            dn[k] = a[k];
            k++;
        }
        dn[k] = 0;
        if (!k)
            sh_put(s, TR("Aufruf: eject usb1", "Usage: eject usb1"));
        else {
            int r = fsx_eject(dn);
            if (r)
                sh_err(s, r);
            else {
                ksnprintf(b, 80, TR("%s kann jetzt abgezogen werden.", "%s can be removed now."),
                          dn);
                sh_put(s, b);
            }
        }
    } else if (!strcmp(c, "grow"))
        data_grow();
    else if (!strcmp(c, "update")) {
        if (!*a)
            prog_open("update", 0);
        else if (!sh_path(s, a, p))
            prog_open("update", p);
    }
    else if (!strcmp(c, "format")) {
        if (!*a)
            sh_put(s, TR("Aufruf: format usb1", "Usage: format usb1"));
        else
            drive_format(!memcmp(a, "/drives/", 8) ? a + 8 : a);
    } else if (!strcmp(c, "pwd"))
        sh_put(s, s->cwd);
    else if (!strcmp(c, "df"))
        sh_report(s, REP_DF);
    else if (!strcmp(c, "cd")) {
        if (!sh_path(s, *a ? a : "/", p)) {
            vfs_ent e;
            int r = fsx_stat(p, &e);
            if (r)
                sh_err(s, r);
            else if (!e.dir)
                sh_err(s, VE_NOTDIR);
            else
                strlcpy_(s->cwd, p, VFS_PATH);
        }
    } else if (!strcmp(c, "dir") || !strcmp(c, "ls")) {
        if (!sh_path(s, *a ? a : ".", p)) {
            shl l = {s, 0};
            int r = fsx_list(p, sh_ls, &l);
            sh_err(s, r);
            if (!r) {
                ksnprintf(b, 80, TR("%d Einträge", "%d entries"), l.n);
                sh_put(s, b);
            }
        }
    } else if (!strcmp(c, "mkdir")) {
        if (!sh_path(s, a, p))
            sh_err(s, fsx_mkdir(p, fs_now()));
    } else if (!strcmp(c, "del") || !strcmp(c, "rm") || !strcmp(c, "rmdir")) {
        if (!sh_path(s, a, p)) {
            int r = fsx_remove(p);
            if (r)
                sh_err(s, r);
            else
                sh_put(s, TR("Gelöscht.", "Deleted."));
        }
    } else if (!strcmp(c, "mv") || !strcmp(c, "cp")) {
        char *r2 = two;
        a = sh_word(&r2);
        char *d = sh_word(&r2);
        if (!*a || !*d)
            sh_put(s, TR("Aufruf: mv/cp QUELLE ZIEL", "Usage: mv/cp SOURCE TARGET"));
        else if (!sh_path(s, a, p) && !sh_path(s, d, q)) {
            vfs_ent e;
            if (!fsx_stat(q, &e) && e.dir) {
                char t[VFS_PATH + 260];
                ksnprintf(t, sizeof t, "%s/%s", strcmp(q, "/") ? q : "", base(p));
                strlcpy_(q, t, VFS_PATH);
            }
            if (c[0] == 'm')
                sh_err(s, fsx_rename(p, q));
            else
                sh_err(s, fsx_copy(p, q));
        }
    } else if (!strcmp(c, "edit")) {
        if (*a) {
            if (!sh_path(s, a, p))
                app_write(p);
        } else
            app_write(0);
    } else if (!strcmp(c, "cc") || !strcmp(c, "build")) {
        /* the files become whole paths from here, the rest goes to the compiler as it is; build
         * is cc with the source folder of Violyx (cc builds the system when it gets a folder) */
        static char ba[VFS_PATH];
        if (c[0] == 'b' && (!*a || *a == '-')) { /* the folder first: cc gets its rights from it */
            ksnprintf(ba, sizeof ba, *a ? ". %s" : ".", a);
            a = ba;
        }
        static char cl[VFS_PATH];
        int n = 0, err = 0, raw_next = 0;
        cl[0] = 0;
        const char *w = a;
        while (*w && !err) {
            while (*w == ' ')
                w++;
            if (!*w)
                break;
            char wd[VFS_PATH];
            int k = 0, q = *w == '"';
            if (q)
                w++;
            while (*w && (q ? *w != '"' : *w != ' ') && k < VFS_PATH - 1)
                wd[k++] = *w++;
            if (q && *w == '"')
                w++;
            wd[k] = 0;
            const char *out = wd;
            /* every C file and the values of -o, -i, -I are files; -t, -s, -v, -a, -D, -E have text */
            if (wd[0] != '-' && !raw_next) {
                if (sh_path(s, wd, p)) {
                    err = 1;
                    break;
                }
                out = p;
            }
            raw_next = wd[0] == '-' && !raw_next && wd[1] && strchr("tsvaDE", wd[1]) && !wd[2];
            int has_sp = strchr(out, ' ') != 0;
            int m = ksnprintf(cl + n, sizeof cl - (size_t)n, has_sp ? "%s\"%s\"" : "%s%s",
                              n ? " " : "", out);
            if (m < 0 || n + m >= (int)sizeof cl - 1) {
                sh_err(s, VE_INVAL);
                err = 1;
                break;
            }
            n += m;
        }
        if (!err) {
            if (!*a)
                sh_put(s, TR("cc DATEI.c  (siehe help cc)", "cc FILE.c  (see help cc)"));
            else {
                int r = prog_open("cc", cl);
                if (r < 0)
                    sh_err(s, r);
            }
        }
    } else if (!strcmp(c, "unzip")) {
        char w1[VFS_PATH], w2[VFS_PATH];
        const char *r = a;
        int k = 0;
        while (*r && *r != ' ' && k < VFS_PATH - 1)
            w1[k++] = *r++;
        w1[k] = 0;
        while (*r == ' ')
            r++;
        if (!w1[0])
            sh_put(s, TR("unzip DATEI.zip [ORDNER]", "unzip FILE.zip [FOLDER]"));
        else if (!sh_path(s, w1, p)) {
            if (*r)
                sh_path(s, r, w2) ? (void)0 : sh_unzip(s, p, w2);
            else { /* next to it, named like it without .zip */
                strlcpy_(w2, p, VFS_PATH);
                size_t l = strlen(w2);
                if (l > 4 && (!strcmp(w2 + l - 4, ".zip") || !strcmp(w2 + l - 4, ".ZIP")))
                    w2[l - 4] = 0;
                else if (l + 7 < VFS_PATH)
                    memcpy(w2 + l, "-unzip", 7);
                sh_unzip(s, p, w2);
            }
        }
    } else if (!strcmp(c, "view") || !strcmp(c, "bild")) {
        if (!sh_path(s, a, p))
            app_view(p);
    } else if (!strcmp(c, "uhr") || !strcmp(c, "clock")) {
        app_clock();
    } else if (!strcmp(c, "type") || !strcmp(c, "cat")) {
        static char f[16384];
        if (!sh_path(s, a, p)) {
            int64_t n = fsx_read(p, f, sizeof f - 1);
            if (n < 0)
                sh_err(s, (int)n);
            else {
                f[n] = 0;
                char *t = f;
                while (t < f + n) {
                    char *e = t;
                    while (*e && *e != '\n')
                        e++;
                    char sv = *e;
                    *e = 0;
                    sh_put(s, t);
                    *e = sv;
                    t = e + 1;
                }
            }
        }
    } else
        sh_put(s, TR("Unbekannter Befehl. Tippe: hilfe", "Unknown command. Type: help"));
    s->in[0] = 0;
    s->il = s->ic = 0;
}
/* ---------- Tab completion ---------- */
#define NCAND 64
static char cand[NCAND][VFS_NAME + 1];
static int ncand, cdir[NCAND];
static const char *cpre;
static int cmp_pre(const char *a, const char *pre) {
    for (; *pre; a++, pre++) {
        u8 x = (u8)*a, y = (u8)*pre;
        if (x >= 'A' && x <= 'Z')
            x += 32;
        if (y >= 'A' && y <= 'Z')
            y += 32;
        if (x != y)
            return 0;
    }
    return 1;
}
static int ccb(const vfs_ent *e, void *x) {
    (void)x;
    if (ncand < NCAND && cmp_pre(e->name, cpre)) {
        strlcpy_(cand[ncand], e->name, VFS_NAME + 1);
        cdir[ncand++] = e->dir;
    }
    return 0;
}
static void sh_complete(sh_t *s) {
    int q = 0, st = 0;
    for (int i = 0; i < s->ic; i++) {
        if (s->in[i] == '"')
            q = !q;
        else if (s->in[i] == ' ' && !q)
            st = i + 1;
    }
    int first = 1;
    for (int i = 0; i < st; i++)
        if (s->in[i] != ' ')
            first = 0;
    char tok[SW];
    int tl = s->ic - st;
    memcpy(tok, s->in + st, tl);
    tok[tl] = 0;
    char *t = tok[0] == '"' ? tok + 1 : tok;
    char dirp[SW];
    dirp[0] = 0;
    ncand = 0;
    if (first) {
        cpre = t;
        for (int i = 0; i < NCMD; i++)
            for (const char *p = sh_cmds[i].n; *p;) {
                const char *e = p;
                while (*e && *e != ' ')
                    e++;
                char w[24];
                int l = (int)(e - p) < 23 ? (int)(e - p) : 23;
                memcpy(w, p, l);
                w[l] = 0;
                if (ncand < NCAND && cmp_pre(w, cpre)) {
                    strlcpy_(cand[ncand], w, VFS_NAME + 1);
                    cdir[ncand++] = 0;
                }
                p = *e ? e + 1 : e;
            }
    } else {
        char *sl = strrchr(t, '/');
        if (sl) {
            int dl = (int)(sl - t) + 1;
            memcpy(dirp, t, dl);
            dirp[dl] = 0;
            cpre = sl + 1;
        } else
            cpre = t;
        static char p[VFS_PATH];
        if (vfs_norm(s->cwd, dirp[0] ? dirp : ".", p, VFS_PATH) || fsx_list(p, ccb, 0) < 0)
            return;
    }
    if (!ncand)
        return;
    /* the common beginning of all candidates */
    int cl = (int)strlen(cand[0]);
    for (int i = 1; i < ncand; i++) {
        int k = 0;
        while (k < cl && cand[i][k] && cmp_pre(cand[i] + k, (char[]){cand[0][k], 0}))
            k++;
        cl = k;
    }
    char nt[SW * 2];
    int quote = tok[0] == '"';
    char name[VFS_NAME + 1];
    memcpy(name, cand[0], cl);
    name[cl] = 0;
    if (strchr(name, ' ') || strchr(dirp, ' '))
        quote = 1;
    ksnprintf(nt, sizeof nt, "%s%s%s", quote ? "\"" : "", dirp, name);
    if (ncand == 1) {
        int k = (int)strlen(nt);
        if (k > (int)sizeof nt - 3) /* a very long name: no room for the end, and it would not */
            return;                 /* fit into the input line anyway */
        if (cdir[0])
            nt[k++] = '/';
        else {
            if (quote)
                nt[k++] = '"';
            nt[k++] = ' ';
        }
        nt[k] = 0;
    } else { /* several: show them */
        char b[SW + 1];
        int bl = 0;
        b[0] = 0;
        for (int i = 0; i < ncand; i++) {
            int l = (int)strlen(cand[i]) + (cdir[i] ? 1 : 0);
            if (bl && bl + l + 2 > 60) {
                sh_put(s, b);
                bl = 0;
                b[0] = 0;
            }
            bl += ksnprintf(b + bl, sizeof b - bl, "%s%s%s", bl ? "  " : "", cand[i],
                            cdir[i] ? "/" : "");
        }
        if (bl)
            sh_put(s, b);
    }
    /* replace the word before the cursor */
    int nl = (int)strlen(nt), after = s->il - s->ic;
    if (st + nl + after >= SW)
        return;
    memmove(s->in + st + nl, s->in + s->ic, after + 1);
    memcpy(s->in + st, nt, nl);
    s->il = st + nl + after;
    s->ic = st + nl;
}
/* Same background as Clock and Calendar, so the Console follows the colour scheme */
#define CO_T AT(C_PANEL, C_LAV)  /* output */
#define CO_P AT(C_PANEL, C_NEON) /* prompt */
#define CO_I AT(C_PANEL, C_GLOW) /* what is typed */
/* Splits a line into rows of at most W characters, at a space where it can: returns the number
 * of rows, o[] gets the byte where each row starts (at most 8 rows) */
static int sh_wrap(const char *t, int ww, int *o) {
    int n = 0, len = (int)strlen(t), p = 0;
    if (ww < 8)
        ww = 8;
    do {
        o[n++] = p;
        int c = 0, q = p, sp = -1;
        while (q < len && c < ww) { /* ww characters (UTF-8: continuation bytes do not count) */
            if (t[q] == ' ')
                sp = q;
            q++;
            while (q < len && ((unsigned char)t[q] & 0xC0) == 0x80)
                q++;
            c++;
        }
        if (q < len && t[q] != ' ' && sp > p) /* break after the last space */
            q = sp + 1;
        while (q < len && t[q] == ' ') /* no row starts with spaces */
            q++;
        p = q;
    } while (p < len && n < 8);
    o[n] = len;
    return n;
}
static void sh_draw(win_t *w) {
    win_title(w, TR("Konsole", "Console"));
    sh_t *s = w->st;
    cfill(w, CO_T);
    int h = ch(w) - 1, ww = cw(w), end = s->n - s->top;
    if (end < 0)
        end = 0;
    /* from the end backwards: which lines fit, wrapped to the width of the window */
    int first = end, rows = 0;
    while (first > 0) {
        int o[9], r = sh_wrap(s->l[first - 1], ww, o);
        if (rows + r > h)
            break;
        rows += r;
        first--;
    }
    int y = 0;
    for (int i = first; i < end; i++) {
        int o[9], r = sh_wrap(s->l[i], ww, o);
        for (int k = 0; k < r; k++, y++) {
            char b[SW * 4 + 1];
            int m = o[k + 1] - o[k];
            memcpy(b, s->l[i] + o[k], (u64)m);
            while (m > 0 && b[m - 1] == ' ')
                m--;
            b[m] = 0;
            if (b[0] == 1 && !b[1]) /* from "info": the 16 colours of the scheme */
                for (int c = 0; c < 16; c++) {
                    cput(w, c * 3, y, ' ', AT(c, c));
                    cput(w, c * 3 + 1, y, ' ', AT(c, c));
                }
            else
                ctext(w, 0, y, CO_T, b);
        }
    }
    char pr[40];
    int cl = strlen(s->cwd);
    ksnprintf(pr, 40, "%s> ", cl > 24 ? s->cwd + cl - 24 : s->cwd);
    int pl = strlen(pr);
    ctext(w, 0, y, CO_P, pr);
    int o = s->ic > cw(w) - pl - 1 ? s->ic - cw(w) + pl + 1 : 0;
    for (int i = o; i < s->il; i++)
        cput(w, pl + i - o, y, s->in[i], CO_I);
    w->cx = pl + s->ic - o;
    w->cy = y;
    w->cur = 1;
}
static void sh_key(win_t *w, key_t k) {
    sh_t *s = w->st;
    if (k.key == K_ENTER)
        sh_exec(s);
    else if (k.key == K_BS) {
        if (s->ic) {
            memmove(s->in + s->ic - 1, s->in + s->ic, s->il - s->ic + 1);
            s->ic--;
            s->il--;
        }
    } else if (k.key == K_DEL) {
        if (s->ic < s->il) {
            memmove(s->in + s->ic, s->in + s->ic + 1, s->il - s->ic);
            s->il--;
        }
    } else if (k.key == K_LEFT) {
        if (s->ic)
            s->ic--;
    } else if (k.key == K_RIGHT) {
        if (s->ic < s->il)
            s->ic++;
    } else if (k.key == K_HOME)
        s->ic = 0;
    else if (k.key == K_END)
        s->ic = s->il;
    /* (Ctrl+arrows move the window) */
    else if ((k.key == K_UP || k.key == K_DOWN) && !(k.mods & M_SHIFT)) { /* scroll by a line */
        if (k.key == K_UP && s->top < s->n - 1)
            s->top++;
        else if (k.key == K_DOWN && s->top > 0)
            s->top--;
    } else if (k.key == K_UP || k.key == K_DOWN) { /* Shift: earlier inputs */
        if (k.key == K_UP && s->hp > 0)
            s->hp--;
        else if (k.key == K_DOWN && s->hp < s->hn)
            s->hp++;
        else
            return;
        strlcpy_(s->in, s->hp < s->hn ? s->hist[s->hp] : "", SW);
        s->il = s->ic = (int)strlen(s->in);
    } else if (k.key == K_TAB)
        sh_complete(s);
    else if (k.key == K_PGUP) {
        if (s->top < s->n)
            s->top += ch(w) - 1;
    } else if (k.key == K_PGDN) {
        s->top -= ch(w) - 1;
        if (s->top < 0)
            s->top = 0;
    } else if (k.key >= 32 && k.key < 256 && !(k.mods & (M_CTRL | M_ALT)) && s->il < SW - 1) {
        memmove(s->in + s->ic + 1, s->in + s->ic, s->il - s->ic + 1);
        s->in[s->ic++] = (char)k.key;
        s->il++;
    }
}
static const app_t sh_app = {sh_draw, sh_key, 0, 0, simple_free};
static void sh_open(const char *dir) {
    sh_t *s = kmalloc(sizeof *s);
    if (!s)
        return;
    memset(s, 0, sizeof *s);
    vfs_ent e;
    if (dir && *dir && !fsx_stat(dir, &e) && e.dir) /* opened from Files in a folder */
        strlcpy_(s->cwd, dir, VFS_PATH);
    else {
        strlcpy_(s->cwd, fsx_home(), VFS_PATH);
        if (!fsx_quiet(s->cwd))
            strlcpy_(s->cwd, "/drives", VFS_PATH);
    }
    sh_put(s, TR("Violyx " VERSION " - Konsole", "Violyx " VERSION " - Console"));
    sh_put(s, "(c) 2026-2027 Merecete");
    sh_put(s, TR("Tippe hilfe zum Auflisten der Befehle", "Type help for a list of commands"));
    sh_put(s, "");
    win_t *mw = win_open(TR("Konsole", "Console"), 8, 4, 64, 15, &sh_app, s);
    win_menu(mw, TR("Konsole", "Console"), "*Info");
    if (!mw)
        kfree(s);
}
void prog_main(void) {
    static char a[VFS_PATH];
    sh_open(sys_arg(a, VFS_PATH) ? a : 0);
}
