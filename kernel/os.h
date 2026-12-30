#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdarg.h>
#include "viofs.h"
#include "version.h"
extern int cfg_lang, cfg_kbd;
#define TR(de, en) (cfg_lang ? (en) : (de))
typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;

/* Port access */
static inline void outb(u16 p, u8 v) {
    __asm__ volatile("outb %0,%1" ::"a"(v), "Nd"(p));
}
static inline u8 inb(u16 p) {
    u8 v;
    __asm__ volatile("inb %1,%0" : "=a"(v) : "Nd"(p));
    return v;
}
static inline u16 inw(u16 p) {
    u16 v;
    __asm__ volatile("inw %1,%0" : "=a"(v) : "Nd"(p));
    return v;
}
static inline void outw(u16 p, u16 v) {
    __asm__ volatile("outw %0,%1" ::"a"(v), "Nd"(p));
}
static inline void outl(u16 p, u32 v) {
    __asm__ volatile("outl %0,%1" ::"a"(v), "Nd"(p));
}
static inline u32 inl(u16 p) {
    u32 v;
    __asm__ volatile("inl %1,%0" : "=a"(v) : "Nd"(p));
    return v;
}
/* Waits n microseconds. After the start measured the TSC (tsc_khz, main.c) by the clock;
 * before that with port 0x80, which takes 1 us in QEMU but up to 7 us on some real PCs. */
extern u64 tsc_khz;
static inline void udelay(u32 n) {
    if (tsc_khz) {
        u32 lo, hi;
        __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi));
        u64 t0 = (u64)hi << 32 | lo, w = (u64)n * tsc_khz / 1000;
        for (;;) {
            __asm__ volatile("pause");
            __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi));
            if (((u64)hi << 32 | lo) - t0 >= w)
                return;
        }
    }
    while (n--)
        inb(0x80);
}

/* lib.c */
void *memset(void *, int, size_t);
void *memcpy(void *, const void *, size_t);
void *memmove(void *, const void *, size_t);
int memcmp(const void *, const void *, size_t);
size_t strlen(const char *);
int strcmp(const char *, const char *);
void strlcpy_(char *, const char *, size_t);
int ksnprintf(char *, size_t, const char *, ...);
void heap_init(u64 start, u64 end);
void *kmalloc(size_t);
void kfree(void *);
u64 heap_free(void);
void *dma_alloc(size_t);
void *dma32_alloc(size_t);
u64 phys(const void *);
void mmio_map(u64, u64);
const u8 *boot_part_guid(void);
const char *boot_kernel_path(void);
/* Updates (update.c): the new system onto the boot partition, the previous one kept */
int upd_info(char *alt, int n);
int upd_apply(const u8 *vup, u64 n);
int upd_rollback(void);
void upd_boot_check(void);
void upd_loader(void);
void efi_bootcat_reset(void);
int efi_available(void); /* started by UEFI, variables can be set */
int efi_add_boot(int idx, u64 start, u64 len, const u8 *guid);
unsigned int net_rand(void);

/* main.c */
extern volatile u64 ticks;
extern u64 mem_total_kb;
void idle(void);
void reboot(void);
void poweroff(void);
void acpi_poweroff(u64 rsdp);
void panic(const char *);
typedef struct {
    u8 h, m, s, day, mon;
    u16 year;
} rtc_t;
void rtc_read(rtc_t *);
void rtc_set(const rtc_t *);
u32 rtc_unix(const rtc_t *);
void rtc_from_unix(u32, rtc_t *);
extern int cfg_wall;
int cfg_save(void);
void cfg_load(void);

/* kbd.c */
enum {
    K_MENU = 0x1C0, /* K_MENU + n: item n of the program menu */
    K_F1 = 0x100,
    K_F2,
    K_F3,
    K_F4,
    K_F5,
    K_F6,
    K_F7,
    K_F8,
    K_F9,
    K_F10,
    K_F11,
    K_F12,
    K_UP,
    K_DOWN,
    K_LEFT,
    K_RIGHT,
    K_HOME,
    K_END,
    K_PGUP,
    K_PGDN,
    K_INS,
    K_DEL,
    K_ENTER,
    K_ESC,
    K_BS,
    K_TAB,
    K_REBOOT,
    K_PRINT /* never reaches windows: key_poll takes a screenshot (shot.c) */
};
#define M_SHIFT 1
#define M_CTRL  2
#define M_ALT   4
typedef struct {
    u16 key;
    u8 mods;
} key_t;
void kbd_init(void);
void kbd_irq(void);
void kbd_in(u8 scancode);
int key_poll(key_t *);
void key_unget(key_t k); /* puts a key back: it comes next */
int key_down(u8 scancode);

/* disk.c: ATA and VioFS */
typedef struct blkdev {
    const char *name;
    u64 sectors;
    void *p;
    char model[41];
    int usb, gone;
    u32 id;
    int (*rd)(struct blkdev *, u64, void *);
    int (*wr)(struct blkdev *, u64, const void *);
    int (*fl)(struct blkdev *);
    int (*off)(struct blkdev *); /* before power off: park, stop or shut down the drive */
    /* optional: several sectors in one command (much faster on USB) */
    int (*rdn)(struct blkdev *, u64, u32, void *);
    int (*wrn)(struct blkdev *, u64, u32, const void *);
    int cd;                           /* a CD or DVD: read only, not a disk for installing */
    int (*eject)(struct blkdev *);    /* optional: opens the tray */
    struct cdda *audio;               /* an audio CD: its tracks (cdda.h) */
} blkdev;
void blk_shutdown(int off);
blkdev *blk_register(const char *name, u64 sectors, void *p, int (*rd)(blkdev *, u64, void *),
                     int (*wr)(blkdev *, u64, const void *), int (*fl)(blkdev *));
int blk_count(void); /* disks only, without CD drives */
blkdev *blk_get(int);
int blk_count_all(void); /* with CDs, for /drives */
blkdev *blk_get_all(int);
/* CD and DVD drives (cdrom.c): the transport sends a 12-byte SCSI command with data coming in */
typedef struct cdrive {
    int (*pkt)(struct cdrive *, const u8 *cdb, void *buf, u32 len);
    void *p;
    blkdev *dev; /* while a disc is in */
    char model[41];
    u64 next;
    int dead, usb;
    u8 *cbuf;    /* read ahead: blocks cblk .. cblk+ccnt-1 */
    u32 cblk, ccnt;
    struct cdda *a; /* an audio CD is in */
    u32 errs;       /* audio sectors that could not be read and became silence */
    u8 *abuf;       /* audio read ahead: sectors ablk .. ablk+acnt-1, filled while idle */
    u32 ablk, acnt, apos, astop; /* apos: last sector asked for; astop: read ahead failed here */
    u64 aseen;      /* when a program last read audio */
} cdrive;
void cd_add(cdrive *c);
void cd_remove(cdrive *c);
void cd_poll(void);
void ide_probe(void);
void blk_gone(blkdev *);
blkdev *fs_device(void);
int boot_drive(blkdev *);
int fs_attach(blkdev *);
void blk_model_ata(blkdev *, const u16 *);
void install_set_image(const void *, u64);
int install_available(void);
void app_install(void);
/* pci.c and drivers */
typedef struct {
    u8 bus, dev, fn, cls, sub, pif;
    u16 ven, did;
} pci_t;
extern u64 pci_ecam;
u64 acpi_mcfg(u64);
int pci_scan(pci_t *, int max);
u32 pci_rd(const pci_t *, u8 off);
void pci_wr(const pci_t *, u8 off, u32 v);
u64 pci_bar(const pci_t *, int n);
void pci_enable(const pci_t *);
int pci_d0(const pci_t *);
void usb_report(void (*)(const char *, void *), void *);
extern int usb_hold;
void usb_hotplug(void);
void ahci_init(const pci_t *);
void nvme_init(const pci_t *);
void xhci_init(const pci_t *);
void xhci_poll(void);
void e1000_init(const pci_t *);
int e1000_known(u16 did);
void rge_probe(const pci_t *);
void rge_diag(void (*)(const char *, void *), void *);
void net_diag(void (*)(const char *, void *), void *);
void net_init(void);
void net_poll(void);
int net_present(void);
int net_ready(void);
const char *net_status(void);
void net_info(char *, int, int);
extern int net_aborted;
#define NCON 4 /* network connections of programs at the same time, one per program */
int tcp_start(int s, u32 ip, u16 port);
int tcp_state(int s);
int tcp_send_nb(int s, const void *, size_t);
int tcp_recv_nb(int s, void *, size_t);
int dns_start(int s, const char *);
int dns_poll(int s, u32 *);
void dns_cancel(int s);
void tcp_end(int s);
extern int net_bg;
int atoi(const char *);
int strncmp(const char *, const char *, size_t);
char *strstr(const char *, const char *);
char *strchr(const char *, int);
char *strrchr(const char *, int);
int net_ping(u32 ip, u16 seq, int *ms, int *ttl);
extern int usb_keyboards;
/* USB keyboards of every controller: the layout of their reports (HID report descriptor) and
 * what is held, made into PS/2 scan codes */
typedef struct {
    int rid, modoff, arroff, arrn, arrsz, nbm;
    int bmoff[4], bmmin[4], bmn[4];
    u8 last[8];
} hidkb_t;
void hidkb_layout(hidkb_t *, const u8 *, int);
void hidkb_input(hidkb_t *, const u8 *, int);
void hidkb_stop(void);
/* usb2.c: EHCI, UHCI and OHCI */
void usb2_add(const pci_t *);
void usb2_start(void);
void usb2_hotplug(void);
void usb2_poll(void);
void usb2_report(void (*)(const char *, void *), void *);
int usb2_count(void);
extern int usb2_keyboards;
void xhci_intel_route(const pci_t *);
const char *usb_status(void);
int fs_init(void);
int fs_ok(void);
const char *fs_status(void);
/* Growing the Violyx partition into free space behind it (a stick written with the image) */
int fs_grow_info(u64 *now, u64 *after);
int fs_grow(void (*prog)(u64, u64));
void fs_grow_offer(int asked); /* the question; asked = 1 from the command: also says why not */
int fs_part(u64 *lba, u64 *n);                       /* the running VioFS partition */
int fs_grow_part(u64 n, void (*prog)(u64, u64));     /* its partition is now n sectors */
int fs_grow_pending(void);                           /* the partition is larger than VioFS */
void fs_grow_auto(void);                             /* grows it, with a progress bar */
void app_parts(void);                                /* parts.c: Partitions */
u32 fs_now(void);
void fs_detach(void);
int fs_live(void);

/* prog.c: installable programs */
typedef struct {
    u64 r15, r14, r13, r12, r11, r10, r9, r8, rdi, rsi, rbp, rbx, rdx, rcx, rax, no, err, rip, cs,
        rflags, rsp, ss;
} regs;
typedef struct {
    char name[24], title[24], icon[3][7];
    u8 haspx;     /* a picture icon: 24x24 pixels, 0 transparent */
    u8 px[576];
} prog_info;
/* Icons of the Programs overview, for Paint: key "b-..." a built-in program, "p-NAME" an
 * installed one; px what it shows now, orig its own (has: it has a picture), over: a picture of
 * the user replaces it (kept in /system/icons/KEY.icn) */
typedef struct {
    char key[32], title[24];
    u8 has, over, orig[576], px[576];
} icon_ent;
int icons_list(icon_ent *o, int max);
int icons_set(const char *key, const u8 *px); /* px 0: back to its own */
void proc_syscall(regs *);
void proc_fault(regs *);
void proc_tick(regs *);
u64 proc_stack_top(void);
u64 hhdm_off(void);
void snd_probe(const pci_t *);
void snd_tick(void);
void snd_tone(int freq, int ms, int vol, int wave, int delay);
void snd_tone_pan(int freq, int ms, int vol, int wave, int delay, int pan);
long snd_stream(const void *own, const short *, u32);
void snd_stream_close(const void *own);
int snd_intro(const short *, u32 frames); /* the startup sound; 0 = it plays */
void snd_intro_stop(void);
void intro_play(void); /* the startup sound of Violyx, if it is switched on */
extern int cfg_intro;
void snd_stream_flush(const void *own);
u64 snd_stream_pos(const void *own);
void snd_stream_gain(const void *own, int, int);
void snd_stream_pause(const void *own, int);
void snd_fade(void);
void prog_bg(void);
int prog_active(void);
void snd_select(void);
int snd_has_hdmi(void);
void snd_report(void (*)(const char *, void *), void *);
void snd_summary(char *, int);
void app_counts(int *builtin, int *installed);
extern int cfg_out;
int snd_ok(void);
/* rec.c: recording, from USB audio (xhci.c) or HD Audio (sound.c) */
enum { REC_USB = 1, REC_HDA = 2 };
#define VE_BUSY (-12)
void rec_put(short l, short r);
int rec_active(void);
int rec_open(void *who, int n, int *rate, char *name, int max);
int rec_name(int n, char *, int);
long rec_read(void *who, short *dst, u32 max);
void rec_close(void *who);
void rec_report(void (*)(const char *, void *), void *);
int usb_rec_start(int n, int *rate, char *name, int max);
void usb_rec_stop(void);
int usb_rec_name(int n, char *, int);
int usb_rec_alive(void);
void usb_rec_notes(void (*cb)(const char *, void *), void *a);
extern char usb_rec_err[64];
int snd_rec_start(int *rate, char *name, int max);
void snd_rec_stop(void);
int snd_rec_name(char *, int);
extern int cfg_vol;
int prog_run(const char *);
int prog_open(const char *name, const char *arg);
void drive_format(const char *name);
int wall_use(const u8 *);
int prog_run_file(const char *, const char *);
int prog_install(const char *);
int prog_uninstall(const char *);
int prog_scan(prog_info *, int, int kind); /* kind 0 programs, 1 screen savers */
/* An installed screen saver: started without being seen, it shows its pictures through
 * saver_frame; step runs it a little (-1: it has ended), stop ends it */
void *prog_saver_start(const char *name);
int prog_saver_step(void *h);
void prog_saver_stop(void *h);
void saver_frame(const u8 *px, int w, int h);
long saver_size(void);
void saver_choose(const char *pkg);
void saver_cycle(int d); /* an installed screen saver becomes the chosen one */
extern char cfg_saver_pkg[24]; /* pixels of the screen saver picture: width << 16 | height, 0 = none */

/* drives.c: VioFS and USB drives under /drives */
extern u32 fsx_gen;
void drives_sync(void);
void drives_reset(void);
int fsx_stat(const char *, vfs_ent *);
int64_t fsx_read(const char *, void *, u64);
int64_t fsx_read_at(const char *, void *, u64 off, u64 max);
int fsx_write(const char *, const void *, u64, u32);
int fsx_append(const char *, const void *, u64, u32);
int64_t fsx_free(const char *);
int fsx_mkdir(const char *, u32);
int fsx_remove(const char *);
void examples_seed(void);   /* the examples for programming in /home/Examples, once */
void examples_lang(int from); /* the language changed: unchanged examples follow it */
int fsx_rename(const char *, const char *);
int fsx_list(const char *, int (*)(const vfs_ent *, void *), void *);
int fsx_protected(const char *);
int fsx_foreign_sys(const char *);
int fsx_rmtree(const char *);
int fsx_copy(const char *, const char *);
int fsx_quiet(const char *);
int fsx_first(char *, int);
const char *fsx_home(void);
void fsx_info(const char *, char *, int);
int fsx_eject(const char *);
int fsx_can_format(const char *);
int fsx_format(const char *, int exfat, const char *label, void (*prog)(u64, u64));
const char *fsx_type(const char *);

/* Violyx palette: 16 colours, written to the VGA hardware in ui_init() */
enum {
    C_VOID,
    C_DESK,
    C_PANEL,
    C_RAISE,
    C_SEL,
    C_DIM,
    C_MID,
    C_SOFT,
    C_SHADOW,
    C_VIOLET,
    C_NEON,
    C_LAV,
    C_HOT,
    C_WALL,
    C_ORCH,
    C_GLOW
};
/* Colours of the logo: with ui_fixed 3 (cells) or fixed 2 (ui_blit) these places of the palette
 * show the rows of the logo and its shadow instead. The logo pictures use none of them otherwise. */
#define L_ROW1  C_HOT
#define L_ROW2  C_ORCH
#define L_ROW3  C_NEON
#define L_ROW4  C_VIOLET
#define L_ROW5  C_WALL
#define L_SHADE C_PANEL
#define AT(b, f) (((b) << 4) | (f))

/* ui.c */
extern int scr_w, scr_h;
#define W scr_w
#define H scr_h
struct win;
typedef struct {
    void (*draw)(struct win *);
    void (*key)(struct win *, key_t);
    void (*tick)(struct win *);
    int (*can_close)(struct win *);
    void (*destroy)(struct win *);
    void (*frame)(struct win *);
} app_t;
typedef struct win {
    int x, y, w, h, sx, sy, sw, sh, zoomed;
    char title[40];
    const app_t *app;
    void *st;
    int cx, cy, cur;
    char foot[64];
    char aname[20];  /* program name for its menu and Info window */
    int fixed;       /* program window: keeps the violet colours whatever the colour scheme */
    int full;        /* covers the whole screen without a frame while it is in front */
    char amenu[1024]; /* menu of the program, items separated by |, ">" in front: in the submenu of the
                      * entry above; chosen items arrive as K_MENU + n (n counts what can be chosen)
                      */
    int umenu;       /* the program writes its menu in UTF-8 (umlauts), from 0.5.2 on */
    int ownkeys;     /* Ctrl+Arrows go to the program (an editor selects with them) instead
                        of moving and resizing the window */
    u8 ownframe[4];  /* a frame of its own (XZN, its colour theme), 256-colour indices: line,
                        line when inactive, background, title; all 0: the colour scheme */
} win_t;
int prog_builtin(win_t *w);
const char *prog_version(win_t *w, const char **author);
void put(int x, int y, u8 ch, u8 attr);
void text(int x, int y, u8 attr, const char *s);
void fill(int x, int y, int w, int h, u8 ch, u8 attr);
void cput(win_t *, int x, int y, u8 ch, u8 attr); /* inside the window, with clipping */
void ctext(win_t *, int x, int y, u8 attr, const char *);
void cfill(win_t *, u8 attr);
int cw(win_t *);
int ch(win_t *);
win_t *win_open(const char *t, int x, int y, int w, int h, const app_t *, void *st);
void win_close(win_t *);
int win_full(void); /* 1: no more windows can be opened */
void win_raise(win_t *);
void win_next(void);
void win_zoom(win_t *);
win_t *win_top(void);
int ui_can_quit(void);
void win_title(win_t *, const char *);
void fb_init(void *addr, u32 w, u32 h, u32 pitch, u32 bpp, u32 rs, u32 gs, u32 bs);
/* the drawn part of the screen (the text grid) for screenshots */
void ui_screen(u8 **fb, u32 *pitch, u32 *bpp, u32 *rs, u32 *gs, u32 *bs, int *x, int *y, int *w,
               int *h);
/* shot.c: Print Screen */
void shot_take(void);
void ui_bootstep(const char *s);
void ui_boothdr(const char *s);
void ui_bootmark(int x, char c);
int shot_save(void);
extern char shot_note[100];
extern u64 shot_until;
void ui_panic(const char *a, const char *b);
void ui_goodbye(const char *, const char *);
void ui_init(void);
void ui_splash(void);
void ui_show(void);
void ui_blit(const u8 *img, const u8 *prev, int w, int h, int fixed);
void ui_blank(void);
#define SAVERS 6
#define SWAITS 7
extern int cfg_saver, cfg_swait;
extern int cfg_spin; /* window view: 0 normal, 1 the spindle (F6) */
void spindle_run(void);
extern const int saver_min[SWAITS];
const char *saver_name(int);
void saver_run(int kind);
void saver_run_file(const char *path);
extern char saver_try[];
const u8 *clock_picture(int pw, int ph);
key_t key_wait(void);
int ui_wait(key_t *);
extern int prog_dirty;
/* backgrounds: 0-5 patterns, 6 the logo, 7 the old own picture (no longer offered),
 * 8 white, 9 black; pictures come from the image viewer */
#define WALLS 10
void win_place(struct win *, int, int, int, int);
void win_resize(struct win *, int cols, int rows);
void win_menu(struct win *, const char *name, const char *items);
void gput(int, int, u8, const u8 *, int, int, int);
void gfx_forget(u8); /* a picture whose memory is freed */
int prog_wants(struct win *, int);
u8 gfx_newid(void);
void cputg(struct win *, int, int, u8, const u8 *, int, int, int);
extern int ui_quitting;
extern int ui_keys_free; /* 1 while the window in front gets the keys, no system menu open */
u32 ui_rgb(int);
void put8(int, int, u8, u8, u8);
void cput8(struct win *, int, int, u8, u8, u8);
void wall_set(int);
extern int ui_fixed;
#define SCHEMES 7
extern int cfg_scheme;
void scheme_set(int);
const char *scheme_name(int);
int scheme_id(int);
int scheme_from_id(int);
const char *wall_name(int);
void wall_image(int);
void wall_paint(void);
int wall_open_file(const char *);
/* A picture from the image viewer as background, in picture cells. It falls back to the chosen
 * background while its file is missing (a stick that is not plugged in). */
int wall_photo_set(const u8 *px, int cols, int rows, const char *src);
void wall_photo_clear(void);
void wall_photo_load(void);
void wall_photo_check(void);
const char *wall_photo_name(void); /* file name of the picture, 0 when there is none */
int fsx_exists(const char *);
void app_paint(void);
void dlg_box(const char *, int w, int h, int *x, int *y);
void dlg_frame(const char *, int w, int h, int *x, int *y);
void ui_under(void (*)(void));
void fb_list(char *, int); /* f: draw it below dialogs, 0: no longer */
void dlg_about(void);
int dlg_savechoice(void);
void ui_run(void);
void ui_render(void);
void dlg_msg(const char *title, const char *text);
int dlg_confirm(const char *title, const char *text);
extern int dlg_fresh;
int dlg_input(const char *title, const char *prompt, char *buf, int max);
int dlg_pick(const char *title, char *out, int max);
typedef struct {
    char name[251];
    int dir;
    u64 size;
} fs_item;
int fs_load(const char *path, fs_item **out);

/* apps.c */
void app_write(const char *file);
void app_files(void);
void app_shell(void);
void app_calc(void);
void app_info(void);
void app_help(void);
void app_xzn(void);
void app_launcher(void);
extern int launcher_picked;
void app_pong(void);
void app_invaders(void);
void app_chomp(void);
void app_mines(void);
void app_calendar(void);
void app_clock(void);
void app_voice(void);
void app_view(const char *file);
void app_snake(void);

int prog_install_basic(const char *, const u8 *icon);
void app_bricks(void);
void app_novastrike(void);
void app_settings(void);
void app_web(void);
void app_update(const char *file);
void web_app_open(const char *);
