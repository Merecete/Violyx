#include "os.h"
#define T   AT(C_PANEL, C_ORCH)
#define DIM AT(C_PANEL, C_MID)
#define HI  AT(C_PANEL, C_NEON)
#define SEL AT(C_SEL, C_GLOW)
#define ST  AT(C_VOID, C_VIOLET)
#define SI  AT(C_VOID, C_NEON)
static void simple_free(win_t *w) {
    kfree(w->st);
}
/* ---------- Formatting a USB drive ---------- */
static void fmt_prog(u64 a, u64 b) {
    int x, y;
    dlg_box(TR("Formatieren", "Format"), 60, 8, &x, &y);
    text(x + 3, y + 2, AT(C_RAISE, C_LAV), TR("Formatiere ...", "Formatting ..."));
    int w = b ? (int)(a * 52 / b) : 0;
    if (w > 52)
        w = 52;
    fill(x + 3, y + 4, 54, 1, 0xB0, AT(C_VOID, C_DIM));
    fill(x + 3, y + 4, w, 1, 0xDB, AT(C_VOID, C_NEON));
    text(x + 3, y + 6, AT(C_RAISE, C_LAV),
         TR("Bitte den Stick nicht abziehen.", "Please do not unplug the stick."));
    ui_show();
}
/* Asks step by step: file system, name, a warning (No is preselected) and a typed word */
void drive_format(const char *name) {
    const char *T_ = TR("Formatieren", "Format");
    int r = fsx_can_format(name);
    if (r) {
        dlg_msg(T_, r == VE_DENIED ? TR("Violyx läuft von diesem Laufwerk, es bleibt unverändert.",
                                        "Violyx runs from this drive, it stays unchanged.")
                                   : vfs_errstr(r, cfg_lang));
        return;
    }
    char info[60], t[100];
    fsx_info(name, info, 60);
    int ex = 0, x, y;
    for (;;) {
        ksnprintf(t, 100, TR("%s formatieren", "Format %s"), name);
        dlg_box(t, 70, 12, &x, &y);
        ksnprintf(t, 100, TR("Laufwerk:     %s", "Drive:        %s"), info);
        text(x + 3, y + 2, AT(C_RAISE, C_LAV), t);
        text(x + 3, y + 4, AT(C_RAISE, C_LAV), TR("Dateisystem:", "File system:"));
        text(x + 17, y + 4, AT(C_SEL, C_GLOW), ex ? " < exFAT > " : " < FAT32 > ");
        text(x + 3, y + 6, AT(C_RAISE, C_MID),
             ex ? TR("Für große Dateien über 4 GB, Windows, macOS, Linux.",
                     "For large files over 4 GB, Windows, macOS, Linux.")
                : TR("Läuft überall, auch an Autoradio und TV. Bis 4 GB je Datei.",
                     "Works everywhere, also in cars and TVs. Up to 4 GB per file."));
        text(x + 3, y + 9, AT(C_RAISE, C_DIM),
             TR("Pfeile wählen   Enter weiter   Esc abbrechen",
                "Arrows choose   Enter continue   Esc cancel"));
        ui_show();
        key_t k;
        if (!ui_wait(&k))
            continue;
        if (k.key == K_ESC)
            return;
        if (k.key == K_ENTER)
            break;
        if (k.key == K_LEFT || k.key == K_RIGHT || k.key == ' ')
            ex = !ex;
    }
    char lab[12] = "VIOLYX";
    dlg_fresh = 1;
    if (!dlg_input(TR("Name des Laufwerks", "Drive name"),
                   TR("Name, bis 11 Zeichen:", "Name, up to 11 characters:"), lab, 12))
        return;
    int yes = 0;
    for (;;) {
        dlg_box(TR("ACHTUNG", "WARNING"), 64, 12, &x, &y);
        u8 h = AT(C_HOT, C_VOID);
        fill(x + 2, y + 2, 60, 2, ' ', h);
        text(x + 4, y + 2, h,
             TR("ALLE DATEN AUF DIESEM LAUFWERK WERDEN", "ALL DATA ON THIS DRIVE WILL BE"));
        text(x + 4, y + 3, h, TR("UNWIDERRUFLICH GELÖSCHT.", "PERMANENTLY ERASED."));
        ksnprintf(t, 100, "%s: %s", name, info);
        text(x + 3, y + 5, AT(C_RAISE, C_LAV), t);
        text(x + 3, y + 7, AT(C_RAISE, C_GLOW), TR("Wirklich formatieren?", "Really format?"));
        text(x + 20, y + 9, yes ? AT(C_RAISE, C_LAV) : AT(C_SEL, C_GLOW), TR("  Nein  ", "  No  "));
        text(x + 34, y + 9, yes ? AT(C_HOT, C_VOID) : AT(C_RAISE, C_LAV), TR("  Ja  ", "  Yes  "));
        ui_show();
        key_t k;
        if (!ui_wait(&k))
            continue;
        if (k.key == K_ESC || k.key == 'n' || k.key == 'N')
            return;
        if (k.key == K_LEFT || k.key == K_RIGHT || k.key == K_TAB)
            yes = !yes;
        if (k.key == K_ENTER) {
            if (!yes)
                return;
            break;
        }
    }
    char wd[16];
    wd[0] = 0;
    if (!dlg_input(TR("Letzte Bestätigung", "Final confirmation"),
                   TR("Zum Formatieren FORMATIEREN eintippen:", "Type FORMAT to format:"), wd,
                   16) ||
        strcmp(wd, TR("FORMATIEREN", "FORMAT"))) {
        dlg_msg(T_,
                TR("Abgebrochen. Es wurde nichts verändert.", "Cancelled. Nothing was changed."));
        return;
    }
    fmt_prog(0, 1);
    r = fsx_format(name, ex, lab, fmt_prog);
    if (!r)
        ksnprintf(t, 100, TR("%s ist jetzt mit %s formatiert.", "%s is now formatted with %s."),
                  name, ex ? "exFAT" : "FAT32");
    dlg_msg(T_, !r              ? t
                : r == VE_NOSPC ? (ex ? TR("Das Laufwerk ist zu klein.", "The drive is too small.")
                                      : TR("Zu klein für FAT32, bitte exFAT wählen.",
                                           "Too small for FAT32, please choose exFAT."))
                : r == VE_INVAL ? TR("Laufwerke über 2 TB werden nicht unterstützt.",
                                     "Drives over 2 TB are not supported.")
                                : TR("Schreibfehler! Das Laufwerk ist unvollständig formatiert.",
                                     "Write error! The drive is incompletely formatted."));
}
/* ---------- Growing the data area of a stick ---------- */
static void sizetxt(u64 b, char *o, int n) {
    if (b >= (10ull << 30))
        ksnprintf(o, n, "%ld GB", (long)(b >> 30));
    else if (b >= (1ull << 30))
        ksnprintf(o, n, "%ld,%ld GB", (long)(b >> 30), (long)((b % (1ull << 30)) * 10 >> 30));
    else
        ksnprintf(o, n, "%ld MB", (long)(b >> 20));
}
static void grow_prog(u64 a, u64 b) {
    int x, y;
    dlg_box(TR("Datenbereich vergrößern", "Growing the data area"), 60, 8, &x, &y);
    text(x + 3, y + 2, AT(C_RAISE, C_LAV),
         TR("Dateien werden umgeräumt ...", "Moving files into place ..."));
    int w = b ? (int)(a * 52 / b) : 0;
    if (w > 52)
        w = 52;
    fill(x + 3, y + 4, 54, 1, 0xB0, AT(C_VOID, C_DIM));
    fill(x + 3, y + 4, w, 1, 0xDB, AT(C_VOID, C_NEON));
    text(x + 3, y + 6, AT(C_RAISE, C_LAV),
         TR("Bitte den Stick nicht abziehen.", "Please do not unplug the stick."));
    ui_show();
}
/* Offers to use the whole stick for the data. asked: from the command, then it also says when
 * there is nothing to grow. */
void fs_grow_offer(int asked) {
    const char *T_ = TR("Datenbereich vergrößern", "Grow the data area");
    u64 now, after;
    if (fs_grow_info(&now, &after)) {
        if (asked)
            dlg_msg(T_, fs_ok() ? TR("Hinter dem Datenbereich ist kein freier Platz, er nutzt das "
                                     "Laufwerk schon ganz.",
                                     "There is no free space behind the data area, it already "
                                     "uses the whole drive.")
                                : fs_status());
        return;
    }
    char a[24], b[24], t[300];
    sizetxt(now, a, 24);
    sizetxt(after, b, 24);
    ksnprintf(t, 300,
              TR("Violyx nutzt auf diesem %s nur %s für deine Dateien, möglich sind %s. Den "
                 "Datenbereich auf das ganze Laufwerk vergrößern? Deine Dateien bleiben erhalten.",
                 "On this %s Violyx uses only %s for your files, %s are possible. Grow the data "
                 "area to the whole drive? Your files are kept."),
              fs_device()->usb ? TR("USB-Stick", "USB stick") : TR("Laufwerk", "drive"), a, b);
    if (!dlg_confirm(T_, t)) {
        if (!asked)
            dlg_msg(T_, TR("Später geht es mit dem Befehl grow in der Konsole.",
                           "You can do it later with the command grow in the Console."));
        return;
    }
    grow_prog(0, 1);
    int r = fs_grow(grow_prog);
    u64 tt, f;
    vfs_usage(&tt, &f, 0);
    sizetxt(f, a, 24);
    sizetxt(tt, b, 24);
    ksnprintf(t, 300, TR("Fertig. %s frei von %s.", "Done. %s free of %s."), a, b);
    dlg_msg(T_, !r ? t
                : r == VE_NOSPC
                    ? TR("Zu wenig Arbeitsspeicher. Es wurde nichts verändert.",
                         "Not enough memory. Nothing was changed.")
                : r == VE_INVAL
                    ? TR("Der Datenbereich ist beschädigt, es wurde nichts verändert.",
                         "The data area is damaged, nothing was changed.")
                    : TR("Schreibfehler! Deine Dateien sind sicher, mit grow kann es noch einmal "
                         "versucht werden.",
                         "Write error! Your files are safe, grow can try it again."));
}
/* The Violyx partition was expanded (Partitions, possibly from another Violyx): the data area
 * follows at the start, the user asked for it already */
void fs_grow_auto(void) {
    if (!fs_grow_pending())
        return;
    grow_prog(0, 1);
    u64 at, sz;
    if (fs_part(&at, &sz))
        return;
    int r = fs_grow_part(sz, grow_prog);
    if (r)
        dlg_msg(TR("Datenbereich vergrößern", "Grow the data area"),
                TR("Der Datenbereich konnte nicht vergrößert werden. Deine Dateien sind sicher.",
                   "The data area could not be grown. Your files are safe."));
}
/* ---------- Settings ---------- */
typedef struct {
    int sel, dirty;
    rtc_t t;
    const char *msg;
} set_t;
static int mdays(int m, int y) {
    static const u8 d[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    return m == 2 && y % 4 == 0 ? 29 : d[m - 1];
}
static void se_tick(win_t *w) {
    set_t *s = w->st;
    if (!s->dirty)
        rtc_read(&s->t);
}
static void se_draw(win_t *w) {
    set_t *s = w->st;
    win_title(w, TR("Einstellungen", "Settings"));
    static const char *lbd[] = {"Tag",      "Monat",       "Jahr",       "Stunde",
                                "Minute",   "Hintergrund", "Farbschema", "Sprache",
                                "Tastatur", "Lautstärke",  "Ausgabe",    "Startklang",
                                "Bildschirmschoner", "Wartezeit", "Fensteransicht"},
                      *lbe[] = {"Day",        "Month",         "Year",     "Hour",     "Minute",
                                "Background", "Colour scheme", "Language", "Keyboard", "Volume",
                                "Output",     "Startup sound", "Screen saver",  "Wait",
                                "Window view"};
    const char **lb = cfg_lang ? lbe : lbd;
    int v[] = {s->t.day, s->t.mon, s->t.year, s->t.h, s->t.m};
    cfill(w, T);
    ctext(w, 2, 0, HI, TR("Datum und Uhrzeit", "Date and time"));
    ctext(w, 2, 7, HI, TR("Darstellung", "Appearance"));
    char pn[40]; /* a picture from the image viewer */
    if (wall_photo_name())
        ksnprintf(pn, 30, "%s %s", TR("Bild", "Picture"), wall_photo_name());
    for (int i = 0; i < 15; i++) {
        int y = i < 5 ? i + 1 : i + 3;
        char b[50];
        if (i == 14)
            ksnprintf(b, 50, "%17s  < %s >", lb[i], cfg_spin ? TR("Spindel", "Spindle") : "Normal");
        else if (i == 12)
            ksnprintf(b, 50, "%17s  < %s >", lb[i], saver_name(cfg_saver));
        else if (i == 11) {
            if (snd_ok())
                ksnprintf(b, 50, "%17s  < %s >", lb[i], cfg_intro ? TR("An", "On") : TR("Aus", "Off"));
            else
                ksnprintf(b, 50, "%17s  -", lb[i]);
        } else if (i == 13)
            ksnprintf(b, 50, "%17s  < %d min >", lb[i], saver_min[cfg_swait]);
        else if (i == 10) {
            static const char *od[] = {"Automatisch", "Lautsprecher", "HDMI"},
                              *oe[] = {"Automatic", "Speakers", "HDMI"};
            if (snd_ok())
                ksnprintf(b, 50, "%17s  < %s >", lb[i], (cfg_lang ? oe : od)[cfg_out]);
            else
                ksnprintf(b, 50, "%17s  -", lb[i]);
        } else if (i == 9) {
            if (snd_ok())
                ksnprintf(b, 50, "%17s  < %d >", lb[i], cfg_vol);
            else
                ksnprintf(b, 50, "%17s  %s", lb[i], TR("keine Soundkarte", "no sound card"));
        } else if (i < 5)
            ksnprintf(b, 50, "%17s  < %02d >", lb[i], v[i]);
        else
            ksnprintf(b, 50, "%17s  < %s >", lb[i],
                      i == 5   ? (wall_photo_name() ? pn : wall_name(cfg_wall))
                      : i == 6 ? scheme_name(cfg_scheme)
                      : i == 7 ? (cfg_lang ? "English" : "Deutsch")
                               : (cfg_kbd ? "US" : TR("Deutsch", "German")));
        int sel = s->sel == i;
        if (sel)
            for (int x = 1; x < cw(w) - 1; x++)
                cput(w, x, y, ' ', SEL);
        ctext(w, 2, y, sel ? SEL : T, b);
    }
    ctext(w, 2, 18, s->msg ? AT(C_PANEL, C_HOT) : DIM,
          s->msg                      ? s->msg
          : s->dirty                  ? TR("Enter übernimmt die Uhrzeit", "Enter applies the time")
          : s->sel == 12 && cfg_saver ? TR("Enter zeigt eine Vorschau", "Enter shows a preview")
          : s->sel == 11 && snd_ok()  ? TR("Enter spielt den Startklang", "Enter plays the startup sound")
          : s->sel == 14              ? TR("Spindel: ein Fenster, F6 zeigt alle", "Spindle: one window, F6 shows all")
                                      : TR("Pfeile wählen und ändern", "Arrows select and change"));
}
static void se_key(win_t *w, key_t k) {
    set_t *s = w->st;
    if (k.key == K_UP)
        s->sel = (s->sel + 14) % 15;
    else if (k.key == K_DOWN)
        s->sel = (s->sel + 1) % 15;
    else if (k.key == K_LEFT || k.key == K_RIGHT) {
        int d = k.key == K_RIGHT ? 1 : -1;
        s->msg = 0;
        if (s->sel >= 5) {
            if (s->sel == 5) {
                if (wall_photo_name()) /* back to the background of the settings */
                    wall_photo_clear();
                else { /* the order in the settings: patterns, white, black, the logo last */
                    static const u8 order[] = {0, 1, 2, 3, 4, 5, 8, 9, 6};
                    int no = (int)sizeof order, k = 0;
                    for (int i = 0; i < no; i++)
                        if (order[i] == cfg_wall)
                            k = i;
                    wall_set(order[(k + no + d) % no]);
                }
            } else if (s->sel == 6)
                scheme_set((cfg_scheme + SCHEMES + d) % SCHEMES);
            else if (s->sel == 7) {
                cfg_lang = !cfg_lang;
                examples_lang(!cfg_lang); /* unchanged examples follow the language */
            }
            else if (s->sel == 8)
                cfg_kbd = !cfg_kbd;
            else if (s->sel == 12)
                saver_cycle(d);
            else if (s->sel == 14)
                cfg_spin = !cfg_spin;
            else if (s->sel == 11) {
                if (!snd_ok())
                    return;
                cfg_intro = !cfg_intro;
                if (!cfg_intro)
                    snd_intro_stop();
            } else if (s->sel == 13)
                cfg_swait = (cfg_swait + SWAITS + d) % SWAITS;
            else if (s->sel == 10) {
                cfg_out = (cfg_out + 3 + d) % 3;
                snd_select();
                snd_tone(523, 120, 60, 1, 0);
                snd_tone(784, 160, 60, 1, 130);
            } else {
                cfg_vol += d;
                if (cfg_vol < 0)
                    cfg_vol = 0;
                if (cfg_vol > 10)
                    cfg_vol = 10;
                snd_tone(660, 120, 60, 1, 0);
            }
            if (cfg_save())
                s->msg = TR("Nur bis zum nächsten Start gültig", "Valid until next restart only");
            return;
        }
        rtc_t *t = &s->t;
        s->dirty = 1;
        t->s = 0;
        if (s->sel == 0) {
            int m = mdays(t->mon, t->year);
            t->day = (t->day - 1 + m + d) % m + 1;
        } else if (s->sel == 1)
            t->mon = (t->mon - 1 + 12 + d) % 12 + 1;
        else if (s->sel == 2)
            t->year = 2000 + (t->year - 2000 + 100 + d) % 100;
        else if (s->sel == 3)
            t->h = (t->h + 24 + d) % 24;
        else
            t->m = (t->m + 60 + d) % 60;
        int m = mdays(t->mon, t->year);
        if (t->day > m)
            t->day = m;
    } else if (k.key == K_ENTER && s->sel == 12 && cfg_saver) {
        saver_run(cfg_saver); /* preview */
    } else if (k.key == K_ENTER && s->sel == 11 && snd_ok()) {
        snd_intro_stop(); /* plays it from the start, even when it is switched off */
        int on = cfg_intro;
        cfg_intro = 1;
        intro_play();
        cfg_intro = on;
    } else if (k.key == K_ENTER && s->dirty) {
        rtc_set(&s->t);
        s->dirty = 0;
        s->msg = cfg_save()
                     ? TR("Nur bis zum nächsten Start gültig", "Valid until next restart only")
                     : TR("Uhrzeit gespeichert", "Time saved");
    }
}
static const app_t se_app = {se_draw, se_key, se_tick, 0, simple_free};
void app_settings(void) {
    set_t *s = kmalloc(sizeof *s);
    if (!s)
        return;
    memset(s, 0, sizeof *s);
    rtc_read(&s->t);
    if (!win_open(TR("Einstellungen", "Settings"), 18, 2, 46, 21, &se_app, s))
        kfree(s);
}
/* ---------- Programs overview ---------- */
#include "xznicon.h"
#include "appicons.h"
static void l_write(void) {
    app_write(0);
}
static const struct {
    const char *n, *en;
    void (*fn)(void);
    const char *ic[3];
    u8 c;
    const u8 *px; /* picture icon, 24x24 */
} progs[] = {
    {"Schreiben",
     "Write",
     l_write,
     {"\xDA\xC4\xC4\xC4\xC4\xBF", "\xB3\xF0\xF0\xF0 \xB3", "\xC0\xC4\xC4\xC4\xC4\xD9"},
     C_NEON, icon_write},
    {"Browser",
     "Browser",
     app_web,
     {"\xDA\xC4\xC2\xC2\xC4\xBF", "\xC3\xC4\xC5\xC5\xC4\xB4", "\xC0\xC4\xC1\xC1\xC4\xD9"},
     C_HOT, icon_internet},
    {"Dateien",
     "Files",
     app_files,
     {"\xDC\xDC\xDC   ", "\xDB\xDB\xDB\xDB\xDB\xDB", "\xDB\xDB\xDB\xDB\xDB\xDB"},
     C_VIOLET, icon_files},
    {"Konsole",
     "Console",
     app_shell,
     {"\xDA\xC4\xC4\xC4\xC4\xBF", "\xB3>_  \xB3", "\xC0\xC4\xC4\xC4\xC4\xD9"},
     C_ORCH, icon_commands},
    {"Rechner",
     "Calculator",
     app_calc,
     {"\xDA\xC4\xC4\xC4\xC4\xBF", "\xB3+-x:\xB3", "\xC0\xC4\xC4\xC4\xC4\xD9"},
     C_HOT, icon_calc},
    {"Kalender",
     "Calendar",
     app_calendar,
     {"\xDA\xC2\xC4\xC4\xC2\xBF", "\xC3\xC4\xC4\xC4\xC4\xB4", "\xC0\xC4\xC4\xC4\xC4\xD9"},
     C_ORCH, icon_calendar},
    {"Uhr", "Clock", app_clock, {" /\xC4\xC4\\ ", "\xB3 \xC0\xC4 \xB3", " \\\xC4\xC4/ "}, C_NEON, icon_clock},
    {"Sprachnotizen",
     "Voice notes",
     app_voice,
     {"  \xDB\xDB  ", " \xC0\xDF\xDF\xD9 ", "  \xC4\xC1\xC4 "},
     C_HOT, icon_voice},
    {"Malen",
     "Paint",
     app_paint,
     {"\xDB\xDB\xB1\xB1\xB0\xB0", "\xDB\xDB\xB1\xB1\xB0\xB0", "  \xFE   "},
     C_HOT, icon_paint},
    {"XZN", "XZN", app_xzn, {"\xDB \xDB   ", "  \xDB \x0E ", "\xDB \xDB   "}, C_NEON, xzn_icon},
    {"Pong", "Pong", app_pong, {"\xDB    \xDB", "\xDB \xFE  \xDB", "\xDB    \xDB"}, C_NEON, icon_pong},
    {"Invaders", "Invaders", app_invaders, {" /@\\  ", "  \xB3   ", " \xDC\xDB\xDC  "}, C_HOT, icon_invaders},
    {"Byte-Runner",
     "Byte-Runner",
     app_chomp,
     {"\xDB\xDB\xDB\xDB\xDB\xDB", "<( \xF9 \xEA", "\xDB\xDB\xDB\xDB\xDB\xDB"},
     C_ORCH, icon_chomp},
    {"Mines",
     "Mines",
     app_mines,
     {"\xFA\xFA 1 \xFA", "\xFA \x0F 2\xFA", "\xFA\xFA \x10 \xFA"},
     C_VIOLET, icon_mines},
    {"Snake", "Snake", app_snake, {" ~~~~ ", "  ~~@ ", "      "}, C_NEON, icon_snake},
    {"Bricks", "Bricks", app_bricks, {"##  ##", "  ##  ", "  O   "}, C_HOT, icon_bricks},
    {"Laser-Defence", "Laser-Defence", app_novastrike, {"  V   ", "  :   ", " /A\\ "}, C_ORCH, icon_novastrike},
    {"Einstellungen",
     "Settings",
     app_settings,
     {"\xC4\xFE\xC4\xC4\xC4\xC4", "\xC4\xC4\xC4\xC4\xFE\xC4", "\xC4\xC4\xFE\xC4\xC4\xC4"},
     C_VIOLET, icon_settings},
    {"Systeminfo",
     "System info",
     app_info,
     {" \xDA\xC4\xC4\xBF ", " \xB3i \xB3 ", " \xC0\xC4\xC4\xD9 "},
     C_ORCH, icon_sysinfo},
    {"Partitionen",
     "Partitions",
     app_parts,
     {"\xDA\xC4\xC4\xC4\xC4\xBF", "\xB3\xDB\xB2\xB0\xB0\xB3", "\xC0\xC4\xC4\xC4\xC4\xD9"},
     C_NEON, icon_partitions},
    {"Hilfe", "Help", app_help, {" \xDA\xC4\xC4\xBF ", " \xB3? \xB3 ", " \xC0\xC4\xC4\xD9 "}, C_HOT, icon_help}
#ifdef LAUNCHER_TEST
    ,
    {"Hilfe", "Help", app_help, {"  99  ", "  99  ", "  99  "}, C_NEON},
    {"Hilfe", "Help", app_help, {"  10  ", "  10  ", "  10  "}, C_VIOLET},
    {"Hilfe", "Help", app_help, {"  11  ", "  11  ", "  11  "}, C_ORCH},
    {"Hilfe", "Help", app_help, {"  12  ", "  12  ", "  12  "}, C_HOT},
    {"Hilfe", "Help", app_help, {"  13  ", "  13  ", "  13  "}, C_NEON},
    {"Hilfe", "Help", app_help, {"  14  ", "  14  ", "  14  "}, C_VIOLET}
#endif
};
#define NP    ((int)(sizeof progs / sizeof progs[0]))
#define PC    4
#define PV    2 /* visible rows */
#define MAXIP 48
static prog_info ipr[MAXIP];
/* The overview draws itself from these, also below a dialog opened from it */
static int lp_s, lp_top, lp_ni;
/* ---------- icons of the user: drawn in Paint, in place of a program's own ---------- */
#define ICDIR "/system/icons"
#define MAXOV (NP + MAXIP)
static struct {
    char key[32];
    u8 px[576];
} ov[MAXOV];
static int nov, ov_loaded, ov_gen;
static void key_builtin(int i, char *k) { /* "b-" and the English name: "b-laser-defence" */
    int n = 2;
    k[0] = 'b';
    k[1] = '-';
    for (const char *q = progs[i].en; *q && n < 31; q++)
        k[n++] = *q >= 'A' && *q <= 'Z' ? *q + 32 : *q == ' ' ? '-' : *q;
    k[n] = 0;
}
static int key_ok(const char *k) {
    int n = 0;
    for (; k[n]; n++)
        if (n >= 31 || !((k[n] >= 'a' && k[n] <= 'z') || (k[n] >= '0' && k[n] <= '9') || k[n] == '-' ||
                         k[n] == '_'))
            return 0;
    return n > 2 && (k[0] == 'b' || k[0] == 'p') && k[1] == '-';
}
static int ov_write(const char *key, const u8 *px);
static int icon_unpng(const u8 *d, u32 n, u8 *px);
static void ov_load(void) {
    if (ov_loaded)
        return;
    ov_loaded = 1;
    nov = 0;
    fs_item *it;
    int n = fs_ok() ? fs_load(ICDIR, &it) : -1;
    if (n < 0)
        return;
    static u8 b[4096];
    for (int i = 0; i < n && nov < MAXOV; i++) {
        int l = strlen(it[i].name), old = l > 4 && !strcmp(it[i].name + l - 4, ".icn");
        if (it[i].dir || l < 5 || l > 35 || (!old && strcmp(it[i].name + l - 4, ".png")))
            continue;
        char k[32];
        memcpy(k, it[i].name, l - 4);
        k[l - 4] = 0;
        char a[VFS_PATH];
        ksnprintf(a, VFS_PATH, ICDIR "/%s", it[i].name);
        if (!key_ok(k))
            continue;
        if (old) { /* the raw colours of the first 0.5.1 builds: from now on a PNG */
            if (fsx_read(a, ov[nov].px, 576) != 576 || ov_write(k, ov[nov].px))
                continue;
            fsx_remove(a);
        } else {
            int64_t m = fsx_read(a, b, sizeof b);
            if (m <= 0 || icon_unpng(b, (u32)m, ov[nov].px))
                continue;
        }
        int dup = 0; /* x.icn and x.png both there: one entry */
        for (int j = 0; j < nov; j++)
            dup |= !strcmp(ov[j].key, k);
        if (dup)
            continue;
        strlcpy_(ov[nov].key, k, 32);
        nov++;
    }
    kfree(it);
}
/* The icons are kept as PNG files of 24x24 pixels (palette, colour 0 transparent), so any picture
 * program can open them; the chunk "vxIc" holds the 576 colour numbers, which is what Violyx reads
 * back (Paint writes it too). */
static u32 png_crc(u32 c, const u8 *b, u32 n) {
    c = ~c;
    for (u32 i = 0; i < n; i++) {
        c ^= b[i];
        for (int k = 0; k < 8; k++)
            c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
    }
    return ~c;
}
static u8 *png_be(u8 *o, u32 v) {
    o[0] = (u8)(v >> 24), o[1] = (u8)(v >> 16), o[2] = (u8)(v >> 8), o[3] = (u8)v;
    return o + 4;
}
static u8 *png_chunk(u8 *o, const char *t, const u8 *d, u32 n) {
    o = png_be(o, n);
    memcpy(o, t, 4);
    if (n)
        memcpy(o + 4, d, n);
    return png_be(o + 4 + n, png_crc(0, o, n + 4));
}
static u32 icon_png(const u8 *px, u8 *o) { /* o: 2400 bytes are enough */
    static const u8 vx[16][3] = { /* colours 0-15 as in the default scheme (as Paint) */
        {0x08, 0x06, 0x0F}, {0x1C, 0x12, 0x30}, {0x16, 0x0F, 0x28}, {0x2A, 0x1C, 0x4A},
        {0x4A, 0x2C, 0x8A}, {0x6B, 0x5B, 0x95}, {0x9A, 0x7A, 0xE0}, {0xB8, 0xA2, 0xF0},
        {0x04, 0x03, 0x08}, {0xA9, 0x70, 0xFF}, {0xE0, 0x40, 0xFF}, {0xDC, 0xCC, 0xFF},
        {0xFF, 0x5C, 0xC8}, {0x08, 0x06, 0x0F}, {0xC9, 0xA0, 0xFF}, {0xF4, 0xEC, 0xFF}};
    static const u8 L[6] = {0, 95, 135, 175, 215, 255};
    u8 *p = o, h[13], pl[768], raw[24 * 25];
    memcpy(p, "\x89PNG\r\n\x1A\n", 8);
    p += 8;
    png_be(h, 24);
    png_be(h + 4, 24);
    h[8] = 8, h[9] = 3, h[10] = h[11] = h[12] = 0;
    p = png_chunk(p, "IHDR", h, 13);
    for (int i = 0; i < 256; i++) {
        u8 *c = pl + i * 3;
        if (i < 16)
            memcpy(c, vx[i], 3);
        else if (i < 232)
            c[0] = L[(i - 16) / 36], c[1] = L[(i - 16) / 6 % 6], c[2] = L[(i - 16) % 6];
        else
            c[0] = c[1] = c[2] = (u8)(8 + 10 * (i - 232));
    }
    p = png_chunk(p, "PLTE", pl, 768);
    static const u8 t0[1] = {0};
    p = png_chunk(p, "tRNS", t0, 1);
    p = png_chunk(p, "vxIc", px, 576);
    for (int y = 0; y < 24; y++) {
        raw[y * 25] = 0;
        memcpy(raw + y * 25 + 1, px + y * 24, 24);
    }
    u8 z[2 + 5 + sizeof raw + 4], *q = z; /* zlib: one stored block */
    u32 a = 1, b = 0, n = sizeof raw;
    for (u32 i = 0; i < n; i++)
        a = (a + raw[i]) % 65521, b = (b + a) % 65521;
    *q++ = 0x78, *q++ = 0x01, *q++ = 1;
    *q++ = (u8)n, *q++ = (u8)(n >> 8), *q++ = (u8)~n, *q++ = (u8)(~n >> 8);
    memcpy(q, raw, n);
    q = png_be(q + n, (b << 16) | a);
    p = png_chunk(p, "IDAT", z, (u32)(q - z));
    p = png_chunk(p, "IEND", 0, 0);
    return (u32)(p - o);
}
/* the 576 colour numbers of an icon PNG made by Violyx (its chunk vxIc); 0 = found */
static int icon_unpng(const u8 *d, u32 n, u8 *px) {
    if (n < 8 || memcmp(d, "\x89PNG", 4))
        return 1;
    for (u32 i = 8; i + 12 <= n;) {
        u32 l = (u32)d[i] << 24 | (u32)d[i + 1] << 16 | (u32)d[i + 2] << 8 | d[i + 3];
        if (l > n || i + 12 + l > n)
            return 1;
        if (!memcmp(d + i + 4, "vxIc", 4) && l == 576) {
            memcpy(px, d + i + 8, 576);
            return 0;
        }
        i += 12 + l;
    }
    return 1;
}
static int ov_write(const char *key, const u8 *px) {
    static u8 b[2400];
    char a[VFS_PATH];
    ksnprintf(a, VFS_PATH, ICDIR "/%s.png", key);
    fsx_mkdir(ICDIR, fs_now());
    return fsx_write(a, b, icon_png(px, b), fs_now());
}
static const u8 *ov_get(const char *key) {
    ov_load();
    for (int i = 0; i < nov; i++)
        if (!strcmp(ov[i].key, key))
            return ov[i].px;
    return 0;
}
/* for "info" in the Console: programs of Violyx and installed ones */
void app_counts(int *builtin, int *installed) {
    static prog_info pi[MAXIP];
    int c = 0;
    for (int i = 0; i < NP; i++) {
        int dup = 0;
        for (int j = 0; j < i; j++)
            dup |= progs[j].fn == progs[i].fn;
        c += !dup;
    }
    *builtin = c;
    *installed = prog_scan(pi, MAXIP, 0);
}
int icons_list(icon_ent *o, int max) {
    static prog_info pi[MAXIP];
    int c = 0, ni = prog_scan(pi, MAXIP, 0);
    for (int i = 0; i < NP + ni && c < max; i++) {
        icon_ent *e = &o[c];
        memset(e, 0, sizeof *e);
        if (i < NP) {
            int dup = 0; /* the same program twice in the table (test entries) */
            for (int j = 0; j < i; j++)
                dup |= progs[j].fn == progs[i].fn;
            if (dup)
                continue;
            key_builtin(i, e->key);
            strlcpy_(e->title, TR(progs[i].n, progs[i].en), 24);
            if (progs[i].px) {
                e->has = 1;
                memcpy(e->orig, progs[i].px, 576);
            }
        } else {
            prog_info *q = &pi[i - NP];
            ksnprintf(e->key, 32, "p-%s", q->name);
            strlcpy_(e->title, q->title, 24);
            if (q->haspx) {
                e->has = 1;
                memcpy(e->orig, q->px, 576);
            }
        }
        const u8 *u = ov_get(e->key);
        e->over = u != 0;
        memcpy(e->px, u ? u : e->orig, 576);
        c++;
    }
    return c;
}
int icons_set(const char *key, const u8 *px) {
    if (!key_ok(key) || !fs_ok())
        return VE_INVAL;
    char a[VFS_PATH];
    ksnprintf(a, VFS_PATH, ICDIR "/%s.png", key);
    int r;
    if (px)
        r = ov_write(key, px);
    else {
        r = fsx_remove(a);
        if (r == VE_NOENT)
            r = 0;
    }
    ksnprintf(a, VFS_PATH, ICDIR "/%s.icn", key); /* one of the first builds */
    fsx_remove(a);
    ov_loaded = 0; /* read again, and the overview draws its tiles anew */
    ov_gen++;
    return r;
}
static void lp_draw(void) {
    int s = lp_s, top = lp_top, all = NP + lp_ni;
    int x, y, rows = (all + PC - 1) / PC;
    dlg_frame(TR("Programme", "Programs"), 66, 17, &x, &y);
    for (int i = top * PC; i < all && i < (top + PV) * PC; i++) {
        int tx = x + 3 + (i % PC) * 15, ty = y + 2 + (i / PC - top) * 7, sel = i == s;
        u8 bg = sel ? C_SEL : C_RAISE;
        fill(tx, ty, 15, 6, ' ', AT(bg, C_LAV));
        int inst = i >= NP;
        const char *pn = inst ? ipr[i - NP].title : TR(progs[i].n, progs[i].en);
        int l = strlen(pn);
        if (l > 14)
            l = 14;
        /* the middle of the name, in dots of the picture (4 to a cell) from cell 3 of the tile: the
           name stands in whole cells, the picture is moved by dots to stand right above it */
        int mid = (15 - l) / 2 * 4 + l * 2 - 12;
        const u8 *px = inst ? (ipr[i - NP].haspx ? ipr[i - NP].px : 0) : progs[i].px;
        { /* a picture of the user in its place */
            char k[32];
            if (inst)
                ksnprintf(k, 32, "p-%s", ipr[i - NP].name);
            else
                key_builtin(i, k);
            const u8 *u = ov_get(k);
            if (u)
                px = u;
        }
        if (px) { /* a picture: transparent where 0, so the tile shows through */
            static u8 tile[PC * PV][2][36 * 32];
            static int key[PC * PV], bank[PC * PV];
            int t = i - top * PC, k = (i * 2 + sel + 1) + ov_gen * 4096 + (cfg_scheme << 24); /* a new picture: new cells */
            if (key[t] != k) { /* other content, other id: the screen draws the cells anew */
                key[t] = k;
                bank[t] ^= 1;
            }
            u8 *b = tile[t][bank[t]];
            u8 id = (u8)(224 + t + 8 * bank[t]);
            /* where the drawing in the picture really is: its middle goes over the name */
            int lo = 24, hi = -1;
            for (int q = 0; q < 576; q++)
                if (px[q]) {
                    if (q % 24 < lo)
                        lo = q % 24;
                    if (q % 24 > hi)
                        hi = q % 24;
                }
            int am = hi >= lo ? lo + hi + 1 : 24; /* twice its middle */
            if (cfg_scheme == 1 || cfg_scheme == 3) {
                /* Dark, Yellow: black windows; each icon stands on a dark grey tile of its own,
                   32 x 32 dots with the icon in the middle, so black shows */
                u8 tc = 234; /* just lighter than black */
                int so = mid - 16, io = 16 - am / 2; /* the square under the name, the drawing in it */
                if (so < 0)
                    so = 0;
                if (so > 4)
                    so = 4;
                if (io < 0)
                    io = 0;
                if (io > 8)
                    io = 8;
                for (int q = 0; q < 36 * 32; q++) {
                    int sx = q % 36 - so, qx = sx - io, qy = q / 36 - 4;
                    u8 v = qx >= 0 && qx < 24 && qy >= 0 && qy < 24 ? px[qy * 24 + qx] : 0;
                    b[q] = sx < 0 || sx >= 32 ? bg : v ? v : tc;
                }
                for (int r = 0; r < 4; r++)
                    for (int c = 0; c < 9; c++)
                        gput(tx + 3 + c, ty + r, id, b, 36, c, r);
            } else {
                int o = mid - am / 2; /* from cell 3 */
                if (o < 0)
                    o = 0;
                if (o > 12)
                    o = 12;
                for (int q = 0; q < 36 * 24; q++) {
                    int qx = q % 36 - o;
                    u8 v = qx >= 0 && qx < 24 ? px[q / 36 * 24 + qx] : 0;
                    b[q] = v ? v : bg;
                }
                for (int r = 0; r < 3; r++)
                    for (int c = 0; c < 9; c++)
                        gput(tx + 3 + c, ty + 1 + r, id, b, 36, c, r);
            }
        } else
            for (int r = 0; r < 3; r++) {
                const char *ic = inst ? ipr[i - NP].icon[r] : progs[i].ic[r];
                for (int c = 0; c < 6 && ic[c]; c++)
                    put(tx + 4 + c, ty + 1 + r, (u8)ic[c],
                        AT(bg, sel    ? C_GLOW
                               : inst ? C_NEON
                                      : progs[i].c));
            }
        for (int c = 0; c < l; c++)
            put(tx + (15 - l) / 2 + c, ty + 4, (u8)pn[c], AT(bg, sel ? C_GLOW : C_LAV));
        if (!inst)
            text(tx + (15 - l) / 2, ty + 4, AT(bg, sel ? C_GLOW : C_LAV), pn);
    }
    if (top > 0)
        put(x + 33, y + 1, 0x1E, AT(C_RAISE, C_HOT));
    if (top + PV < rows)
        put(x + 33, y + 15, 0x1F, AT(C_RAISE, C_HOT));
    if (s >= NP)
        text(x + 3, y + 15, AT(C_RAISE, C_MID), TR("Entf deinstalliert", "Del uninstalls"));
}
static int launcher_loop(void);
int launcher_picked; /* set when the overview started something (the spindle then closes) */
void app_launcher(void) {
    lp_ni = prog_scan(ipr, MAXIP, 0);
    ui_under(lp_draw);
    int s = launcher_loop();
    ui_under(0); /* what starts now draws over the desktop, not over the overview */
    if (s < 0)
        return;
    launcher_picked = 1;
    if (s < NP)
        progs[s].fn();
    else {
        int r = prog_run(ipr[s - NP].name);
        if (r)
            dlg_msg(ipr[s - NP].title, vfs_errstr(r, cfg_lang));
    }
}
/* Returns the chosen entry or -1 */
static int launcher_loop(void) {
    for (;;) {
        int s = lp_s, all = NP + lp_ni, rows = (all + PC - 1) / PC;
        if (s >= all)
            s = all - 1;
        if (s / PC < lp_top)
            lp_top = s / PC;
        if (s / PC >= lp_top + PV)
            lp_top = s / PC - PV + 1; /* the view follows the selection */
        lp_s = s;
        ui_render();
        ui_show();
        key_t k;
        if (!ui_wait(&k))
            continue;
        if (k.key == K_ESC || k.key == K_F2)
            return -1;
        if (k.key == K_ENTER)
            return s;
        if (k.key == K_DEL && s >= NP) {
            char q[72];
            ksnprintf(q, 72, TR("%s und seine Daten löschen?", "Delete %s and its data?"),
                      ipr[s - NP].title);
            if (dlg_confirm(TR("Deinstallieren", "Uninstall"), q)) {
                int r = prog_uninstall(ipr[s - NP].name);
                if (r)
                    dlg_msg(TR("Deinstallieren", "Uninstall"), vfs_errstr(r, cfg_lang));
                lp_ni = prog_scan(ipr, MAXIP, 0);
            }
            continue;
        }
        if (k.key == K_RIGHT) {
            if (s < all - 1)
                s++;
        } else if (k.key == K_LEFT) {
            if (s)
                s--;
        } else if (k.key == K_DOWN) {
            if (s / PC < rows - 1) {
                s += PC;
                if (s >= all)
                    s = all - 1;
            }
        } else if (k.key == K_UP) {
            if (s >= PC)
                s -= PC;
        }
        lp_s = s;
    }
}
/* ---------- System info ---------- */
static void in_draw(win_t *w) {
    char b[60];
    rtc_t r;
    rtc_read(&r);
    u64 s = ticks / 100;
    cfill(w, T);
    ctext(w, 1, 0, HI, "Violyx " VERSION);
    ksnprintf(b, 60, TR("RAM:      %ld MB", "RAM:      %ld MB"), mem_total_kb / 1024);
    ctext(w, 1, 2, T, b);
    ksnprintf(b, 60, TR("Heap:     %ld KB frei", "Heap:     %ld KB free"), heap_free() / 1024);
    ctext(w, 1, 3, T, b);
    ksnprintf(b, 60, TR("Laufzeit: %d:%02d:%02d", "Uptime:   %d:%02d:%02d"), (u32)(s / 3600),
              (u32)((s / 60) % 60), (u32)(s % 60));
    ctext(w, 1, 4, T, b);
    {
        u64 t_, f_;
        vfs_usage(&t_, &f_, 0); /* the number of files is not shown: counting reads every inode */
        ksnprintf(b, 60, TR("Platte:   %ld MB frei von %ld MB", "Disk:     %ld MB free of %ld MB"),
                  f_ >> 20, t_ >> 20);
        ctext(w, 1, 5, T, b);
    }
    ksnprintf(b, 60, TR("Status:   %s", "Status:   %s"), fs_status());
    ctext(w, 1, 6, T, b);
    ksnprintf(b, 60, TR("USB-Tastaturen: %d", "USB keyboards: %d"), usb_keyboards + usb2_keyboards);
    ctext(w, 1, 7, T, b);
    ksnprintf(b, 60, TR("Netzwerk: %s", "Network:  %s"), net_status());
    ctext(w, 1, 8, T, b);
    char f[48];
    fb_list(f, 48);
    ksnprintf(b, 60, TR("Bildschirme: %s", "Screens:  %s"), f);
    ctext(w, 1, 9, T, b);
}
static const app_t in_app = {in_draw, 0, 0, 0, 0};
void app_info(void) {
    win_open(TR("Systeminfo", "System info"), 18, 6, 50, 12, &in_app, 0);
}
/* ---------- Help ---------- */
/* One key per line: "#" starts a heading, "key|what it does" a line, "" an empty line. The window
 * scrolls with the arrow keys, so it can stay small. */
static const char *help_de[] = {"#Willkommen bei Violyx!",
                                "",
                                "#Überall",
                                "F1|Hilfe",
                                "F2|Programme",
                                "F3|Dateien",
                                "F4|Konsole",
                                "F5|Zoomen",
                                "F6|Nächstes Fenster (Spindel)",
                                "F7|Browser",
                                "F9|Rechner",
                                "F10|Menüleiste",
                                "Alt+S, P, F|Menü direkt öffnen",
                                "Esc|Fenster schließen",
                                "Strg+W, Alt+F3|Fenster schließen",
                                "Druck|Screenshot nach /home/Screenshots",
                                "",
                                "#Fenster",
                                "Strg+Pfeile|Verschieben",
                                "Menü Fenster|Mittig oder in eine Ecke",
                                "",
                                "#Programme",
                                "F1|In Schreiben und XZN: die Tasten",
                                "F8|In Schreiben: Programm starten",
                                "|(C, BASIC), Beispiele in",
                                "|/home/Examples",
                                "",
                                "#Laufwerke",
                                "USB-Sticks, SD-Karten, CDs und weitere",
                                "Partitionen liegen im Ordner /drives,",
                                "in Dateien (F3).",
                                "Platten einteilen: System > Partitionen",
                                "Image auf Stick/SD-Karte: dort, Enter",
                                "",
                                "#Sprache",
                                "System > Einstellungen > Sprache",
                                0};
static const char *help_en[] = {"#Welcome to Violyx!",
                                "",
                                "#Everywhere",
                                "F1|Help",
                                "F2|Programs",
                                "F3|Files",
                                "F4|Console",
                                "F5|Zoom",
                                "F6|Next window (spindle)",
                                "F7|Browser",
                                "F9|Calculator",
                                "F10|Menu bar",
                                "Alt+S, P, W|Open a menu directly",
                                "Esc|Close the window",
                                "Ctrl+W, Alt+F3|Close the window",
                                "Print Screen|Screenshot to /home/Screenshots",
                                "",
                                "#Windows",
                                "Ctrl+Arrows|Move",
                                "Windows menu|Centre or a corner",
                                "",
                                "#Programs",
                                "F1|In Write and XZN: their keys",
                                "F8|In Write: start the program",
                                "|(C, BASIC), examples in",
                                "|/home/Examples",
                                "",
                                "#Drives",
                                "USB sticks, SD cards, CDs and further",
                                "partitions are in the folder /drives,",
                                "in Files (F3).",
                                "Dividing disks: System > Partitions",
                                "Image onto a stick/SD card: there, Enter",
                                "",
                                "#Language",
                                "System > Settings > Language",
                                0};
static int he_top;
static int he_lines(void) {
    const char **h = cfg_lang ? help_en : help_de;
    int n = 0;
    while (h[n])
        n++;
    return n;
}
static void he_draw(win_t *w) {
    win_title(w, TR("Hilfe", "Help"));
    cfill(w, T);
    const char **help = cfg_lang ? help_en : help_de;
    /* the first and the last row are for the arrows, like in the Programs overview */
    int rows = ch(w) - 3, n = he_lines();
    if (he_top > n - rows)
        he_top = n - rows;
    if (he_top < 0)
        he_top = 0;
    for (int i = 0; i < rows && he_top + i < n; i++) {
        int y = i + 1;
        const char *l = help[he_top + i];
        const char *bar = 0;
        for (const char *q = l; *q; q++)
            if (*q == '|')
                bar = q;
        if (l[0] == '#')
            ctext(w, 2, y, HI, l + 1);
        else if (bar) {
            char k[40];
            int m = (int)(bar - l) < 39 ? (int)(bar - l) : 39;
            memcpy(k, l, (u64)m);
            k[m] = 0;
            ctext(w, 4, y, AT(C_PANEL, C_GLOW), k);
            ctext(w, 22, y, T, bar + 1);
        } else
            ctext(w, 4, y, T, l);
    }
    /* there is more above or below: the arrows of the Programs overview */
    if (he_top > 0)
        cput(w, cw(w) / 2, 0, 0x1E, AT(C_PANEL, C_HOT));
    if (he_top + rows < n)
        cput(w, cw(w) / 2, rows + 1, 0x1F, AT(C_PANEL, C_HOT));
    int st = ch(w) - 1;
    for (int x = 0; x < cw(w); x++)
        cput(w, x, st, ' ', AT(C_RAISE, C_LAV));
    ctext(w, 1, st, AT(C_RAISE, C_LAV),
          TR("\x18\x19 Bild auf/ab: blättern   Esc: schließen",
             "\x18\x19 Page Up/Down: scroll   Esc: close"));
}
static void he_key(win_t *w, key_t k) {
    int rows = ch(w) - 3;
    if (k.key == K_UP)
        he_top--;
    else if (k.key == K_DOWN)
        he_top++;
    else if (k.key == K_PGUP)
        he_top -= rows - 1;
    else if (k.key == K_PGDN || k.key == ' ')
        he_top += rows - 1;
    else if (k.key == K_HOME)
        he_top = 0;
    else if (k.key == K_END)
        he_top = he_lines();
}
static const app_t he_app = {he_draw, he_key, 0, 0, 0};
void app_help(void) {
    he_top = 0;
    win_open(TR("Hilfe", "Help"), 12, 2, 58, 20, &he_app, 0);
}
