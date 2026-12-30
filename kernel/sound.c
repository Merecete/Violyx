#include "os.h"
/* Sound: Intel HD Audio (real PCs, QEMU, VirtualBox), AC'97 (VirtualBox) and USB audio. All play
 * the same ring buffer. A small mixer in the timer creates the tones: 48 kHz, 16 bit, stereo, no
 * files and no firmware. */
#define RATE   48000
#define FRAMES 16384
#define LAT    3000 /* how far ahead the mixer writes: 62 ms ... */
#define LATMAX 7600 /* ... up to 158 ms on a computer whose timer comes late now and then */
#define VOICES 12
enum {
    S_NONE,
    S_HDA,
    S_AC97,
    S_USB
};
typedef struct {
    u32 ph, inc, lf;
    int left, total, delay, vol, wave;
    int pan; /* 0 both channels, 1 only left, 2 only right, 3 right inverted (sound test) */
} voice;
static voice vo[VOICES];
static short *ring;
static int kind;
static u32 wp, silent;
static int fading, fgain = 256; /* shutdown: the sound fades out within a quarter second */
int cfg_vol = 7;
void snd_tone_pan(int freq, int ms, int vol, int wave, int delay, int pan);
void snd_tone(int freq, int ms, int vol, int wave, int delay) {
    snd_tone_pan(freq, ms, vol, wave, delay, 0);
}
void snd_tone_pan(int freq, int ms, int vol, int wave, int delay, int pan) {
    if (!kind || fading || !cfg_vol || freq < 20 || freq > 16000 || ms <= 0)
        return;
    if (ms > 4000)
        ms = 4000;
    if (vol < 1)
        return;
    if (vol > 100)
        vol = 100;
    if (delay < 0)
        delay = 0;
    if (delay > 10000)
        delay = 10000;
    u64 f;
    __asm__ volatile("pushfq; pop %0; cli" : "=r"(f));
    voice *v = &vo[0];
    for (int i = 0; i < VOICES; i++) {
        if (!vo[i].left) {
            v = &vo[i];
            break;
        }
        if (vo[i].left + vo[i].delay < v->left + v->delay)
            v = &vo[i];
    }
    v->ph = 0;
    v->inc = (u32)(((u64)freq << 32) / RATE);
    v->left = v->total = ms * (RATE / 1000);
    v->delay = delay * (RATE / 1000);
    v->vol = vol * 90;
    v->wave = wave;
    v->lf = 0xACE1u ^ (u32)freq;
    v->pan = pan;
    if (f & 0x200)
        __asm__ volatile("sti");
}
static int sample(voice *v) {
    int s;
    u32 p = v->ph;
    v->ph += v->inc;
    switch (v->wave) {
        case 1: {
            int t = (int)(p >> 16);
            s = t < 32768 ? t * 2 - 32768 : (65535 - t) * 2 - 32767;
            break;
        }
        case 2:
            s = (int)(p >> 16) - 32768;
            break;
        case 3: {
            if ((p ^ v->ph) & 0x80000000u || p > v->ph) {
                u32 b = (v->lf ^ (v->lf >> 2) ^ (v->lf >> 3) ^ (v->lf >> 5)) & 1;
                v->lf = (v->lf >> 1) | (b << 15);
            }
            s = (v->lf & 1) ? 26000 : -26000;
            break;
        }
        default:
            s = (p & 0x80000000u) ? -22000 : 22000;
    }
    int at = v->total - v->left, rel = v->left, e = 256;
    if (at < 96)
        e = at * 256 / 96;
    int r = v->total / 3;
    if (r > 2400)
        r = 2400;
    if (rel < r)
        e = e * rel / r;
    return (int)(((long)s * v->vol / 9000 * e) >> 8);
}
static void mix(u32, u32);
/* Music streams: every program that plays music or sound data (XZN, games from the SDK) gets a
 * channel of its own, the startup sound too. The mixer adds all channels and the tones, so they
 * play at the same time and no program can disturb the sound of another one. Stereo, 48 kHz.
 * Volume and pause act here, so they take effect at once. */
#define SF  131072
#define NCH 6
typedef struct {
    short *b;
    volatile u32 h, t;
    int gl, gr, pause;
    u64 done;       /* frames played since the channel was given to its owner */
    const void *own;
    u64 last;       /* ticks of the last write: the owner is playing */
    int empty;
} chan;
static chan chn[NCH];
/* Measurements for the sound report (Console: sound), since the last report: how often a stream
 * ran empty while its program was playing, how long it stayed silent, how late the timer came
 * and how often it was so late that the sound chip played old data again. */
static u32 m_under, m_under_fr, m_late, m_maxgap, m_written;
/* the timer: how often the mixer ran and its longest pause (by the TSC), and the lead it now keeps */
static u32 lat = LAT, m_ticks, m_maxpause;
static u64 m_t0, m_last;
static inline u32 c_used(const chan *c) {
    return (c->t + SF - c->h) % SF;
}
static inline void irq_off(u64 *f) {
    __asm__ volatile("pushfq; pop %0; cli" : "=r"(*f));
}
static inline void irq_on(u64 f) {
    if (f & 0x200)
        __asm__ volatile("sti");
}
/* the channel of an owner; with make, a free one is given to it (0 when all are taken) */
static chan *chan_of(const void *own, int make) {
    for (int i = 0; i < NCH; i++)
        if (chn[i].own == own)
            return &chn[i];
    if (!make)
        return 0;
    for (int i = 0; i < NCH; i++)
        if (!chn[i].own) {
            chan *c = &chn[i];
            if (!c->b) {
                c->b = kmalloc(SF * 4);
                if (!c->b)
                    return 0;
            }
            u64 f;
            irq_off(&f);
            c->h = c->t = 0;
            c->gl = c->gr = 256;
            c->pause = 0;
            c->done = 0;
            c->empty = 0;
            c->last = 0;
            c->own = own;
            irq_on(f);
            return c;
        }
    return 0;
}
long snd_stream(const void *own, const short *src, u32 n) {
    if (!kind)
        return -1;
    chan *c = chan_of(own, 1);
    if (!c)
        return -1;
    u32 room = SF - 1 - c_used(c);
    if (!src)
        return room;
    if (n > room)
        n = room;
    m_written += n;
    c->last = ticks;
    u32 t = c->t;
    for (u32 i = 0; i < n; i++) {
        c->b[t * 2] = src[i * 2];
        c->b[t * 2 + 1] = src[i * 2 + 1];
        t = (t + 1) % SF;
    }
    c->t = t;
    return n;
}
/* the program has ended: its channel is free again (the buffer stays for the next one) */
void snd_stream_close(const void *own) {
    chan *c = chan_of(own, 0);
    if (!c)
        return;
    u64 f;
    irq_off(&f);
    c->h = c->t;
    c->own = 0;
    irq_on(f);
}
void snd_stream_flush(const void *own) {
    chan *c = chan_of(own, 0);
    if (!c)
        return;
    u64 f;
    irq_off(&f);
    c->h = c->t;
    irq_on(f);
}
u64 snd_stream_pos(const void *own) {
    chan *c = chan_of(own, 0);
    return c ? c->done : 0;
}
void snd_stream_gain(const void *own, int l, int r) {
    chan *c = chan_of(own, 0);
    if (c) {
        c->gl = l;
        c->gr = r;
    }
}
void snd_stream_pause(const void *own, int p) {
    chan *c = chan_of(own, 0);
    if (c)
        c->pause = p;
}
/* ---------- The startup sound ----------
 * Plays on a channel of its own: snd_tick fills it from the sound in the kernel, a little ahead,
 * until it is done. Programs that play at the same time are simply heard together with it. */
static const short *intro_p;
static u32 intro_n;
static volatile int intro_on;
static const char intro_own[] = "intro";
int snd_intro(const short *p, u32 frames) {
    if (!kind || !frames)
        return -1;
    snd_intro_stop();
    if (!chan_of(intro_own, 1))
        return -1;
    u64 f;
    irq_off(&f);
    intro_p = p;
    intro_n = frames;
    intro_on = 1;
    irq_on(f);
    return 0;
}
void snd_intro_stop(void) {
    u64 f;
    irq_off(&f);
    intro_on = 0;
    irq_on(f);
    snd_stream_close(intro_own); /* what is still waiting is dropped */
}
static void intro_feed(void) {
    chan *c = chan_of(intro_own, 0);
    if (!c) {
        intro_on = 0;
        return;
    }
    u32 room = SF - 1 - c_used(c), n = intro_n < room ? intro_n : room, t = c->t;
    for (u32 i = 0; i < n; i++) {
        c->b[t * 2] = intro_p[i * 2];
        c->b[t * 2 + 1] = intro_p[i * 2 + 1];
        t = (t + 1) % SF;
    }
    c->t = t;
    intro_p += n * 2;
    intro_n -= n;
    if (!intro_n)
        intro_on = 0; /* the channel is freed once it has played out, in mix() */
}
void snd_fade(void) {
    fading = 1;
}
/* Music and tones together can go past the loudest value. Bending the wave (before 0.5.1)
 * changes its shape and sounds squeezed or overdriven, and cutting it off crackles. Instead the
 * whole sound gets quieter for a moment, like the limiter of a mixing desk: at once as far as
 * needed, then slowly back (about a quarter second). The shape of the wave stays as it is. */
#define LIMIT 32000
static u32 lim = 65536; /* the gain of the limiter, 65536 = full */
static inline void limit(int *l, int *r) {
    int a = *l < 0 ? -*l : *l, b = *r < 0 ? -*r : *r, p = a > b ? a : b;
    if ((long)p * lim > (long)LIMIT << 16)
        lim = (u32)(((long)LIMIT << 16) / p);
    *l = (int)(((long)*l * lim) >> 16);
    *r = (int)(((long)*r * lim) >> 16);
    if (lim < 65536)
        lim += (65536 - lim) / 12000 + 1;
    if (*l > 32767)
        *l = 32767;
    if (*l < -32768)
        *l = -32768;
    if (*r > 32767)
        *r = 32767;
    if (*r < -32768)
        *r = -32768;
}
static void mix(u32 from, u32 n) {
    short *d = ring + from * 2;
    int act = 0;
    for (int i = 0; i < VOICES; i++)
        act |= vo[i].left;
    int str = 0;
    for (int k = 0; k < NCH; k++) {
        chan *c = &chn[k];
        if (!c->own || c->pause)
            continue;
        u32 have = c_used(c);
        if (have)
            str = 1;
        /* its program was playing just now (it wrote within half a second), but ran out */
        if (c->own != intro_own && ticks - c->last < 50) {
            if (have < n) {
                if (!c->empty)
                    m_under++;
                c->empty = 1;
                m_under_fr += n - have;
            } else
                c->empty = 0;
        }
    }
    if (!intro_on && chan_of(intro_own, 0) && !c_used(chan_of(intro_own, 0)))
        snd_stream_close(intro_own); /* the startup sound has played out */
    if ((!act && !str) || !fgain) {
        if (silent >= FRAMES)
            return;
        for (u32 i = 0; i < n * 2; i++)
            d[i] = 0;
        silent += n;
        return;
    }
    silent = 0;
    int g = cfg_vol;
    for (u32 i = 0; i < n; i++) {
        int l = 0, r = 0;
        for (int k = 0; k < VOICES; k++) {
            voice *v = &vo[k];
            if (!v->left)
                continue;
            if (v->delay) {
                v->delay--;
                continue;
            }
            int m = sample(v);
            l += v->pan == 2 ? 0 : m;
            r += v->pan == 1 ? 0 : v->pan == 3 ? -m : m;
            v->left--;
        }
        if (str)
            for (int k = 0; k < NCH; k++) {
                chan *c = &chn[k];
                u32 h = c->h;
                if (!c->own || c->pause || h == c->t)
                    continue;
                l += c->b[h * 2] * c->gl / 256;
                r += c->b[h * 2 + 1] * c->gr / 256;
                c->h = (h + 1) % SF;
                c->done++;
            }
        if (fading && fgain && !(i & 31))
            fgain--;
        l = l * g / 10 * fgain / 256;
        r = r * g / 10 * fgain / 256;
        limit(&l, &r);
        d[i * 2] = (short)l;
        d[i * 2 + 1] = (short)r;
    }
}
/* ---------- Devices: up to 4 sound chips, one plays. Graphics cards provide HDMI, the mainboard
 * the speakers ---------- */
#define ND 4
typedef struct {
    int kind, ana, dig, eld, sd;
    volatile u8 *hb;
    u32 *corb, *rirb;
    u32 rp;
    u16 nam, nab;
    void *abd;
    short *ring;
    u16 ven, did;
    char mon[20];
    u8 pin[8], np, cad[8];
    u8 apin[8], acad[8], nap; /* the analog output pins, for the report */
    u32 acfg[8];
    u32 upos;
    char uname[24];
    /* recording: the best input pin, the converter (ADC) that reaches it, the input stream */
    int in_c, in_afg, in_pin, in_adc, in_score, isd;
    short *iring;
    u32 ipos;
} sdev;
static sdev dv[ND];
static int nd, ad = -1;
static int rin = -1, rrun; /* the device that records, and whether it runs */
int cfg_out;
static sdev *D;
#define R32(o) (*(volatile u32 *)(D->hb + (o)))
#define R16(o) (*(volatile u16 *)(D->hb + (o)))
#define R8(o)  (*(volatile u8 *)(D->hb + (o)))
static u32 hcmd(int cad, int nid, u32 v) {
    u32 w = (R16(0x48) + 1) & 255;
    D->corb[w] = (u32)cad << 28 | (u32)nid << 20 | v;
    R16(0x48) = (u16)w;
    for (int i = 0; i < 20000; i++) {
        u32 e = R8(0x58);
        if (e != D->rp) {
            D->rp = (D->rp + 1) & 255;
            R8(0x5D) = 5;
            return D->rirb[D->rp * 2];
        }
        udelay(1);
    }
    return 0;
}
#define PARM(c, n, p) hcmd(c, n, 0xF0000 | (p))
static int conns(int c, int n, int *o, int max) {
    u32 l = PARM(c, n, 0x0E);
    int cnt = l & 127, lng = (l >> 7) & 1, k = 0, prev = 0;
    if (lng)
        return 0;
    for (int i = 0; i < cnt && k < max; i += 4) {
        u32 e = hcmd(c, n, 0xF0200 | i);
        for (int j = 0; j < 4 && i + j < cnt && k < max; j++) {
            int v = (e >> (j * 8)) & 255, id = v & 127;
            if (v & 128) {
                for (int x = prev + 1; x <= id && k < max; x++)
                    o[k++] = x;
            } else
                o[k++] = id;
            prev = id;
        }
    }
    return k;
}
static int gain(int c, int n, int afg, int wc, int p) {
    u32 a = (wc & 8) ? PARM(c, n, p) : PARM(c, afg, p);
    return a & 127;
}
static void amp_out(int c, int n, int afg, int wc) {
    if (wc & 4)
        hcmd(c, n, 0x30000 | 0xB000 | gain(c, n, afg, wc, 0x12));
}
/* Walks back from a pin to a converter and puts everything on stream 1. dig: digital converter for
 * HDMI */
static int route(int c, int afg, int n, int d, u32 fmt, int dig) {
    if (d > 6)
        return 0;
    u32 wc = PARM(c, n, 9);
    int t = (wc >> 20) & 15;
    hcmd(c, n, 0x70500);
    if (t == 0) {
        if (!!(wc & (1 << 9)) != dig)
            return 0;
        hcmd(c, n, 0x20000 | fmt);
        hcmd(c, n, 0x70610);
        if (dig) {
            hcmd(c, n, 0x70D01);
            hcmd(c, n, 0x72D01);
        }
        amp_out(c, n, afg, wc);
        return 1;
    }
    if (t != 2 && t != 3 && t != 4)
        return 0;
    int l[32], m = conns(c, n, l, 32);
    for (int i = 0; i < m; i++)
        if (route(c, afg, l[i], d + 1, fmt, dig)) {
            if (t == 2) {
                /* a mixer: only the converter is heard. Its other inputs (on Realtek chips the
                 * loopback of the microphone and line inputs and the PC beep) are often open
                 * after the start and add hiss and crackling, so they are muted, as Linux does */
                if (wc & 2)
                    for (int j = 0; j < m && j < 16; j++)
                        if (j != i)
                            hcmd(c, n, 0x30000 | 0x7000 | (u32)j << 8 | 0x80);
                if (wc & 2)
                    hcmd(c, n, 0x30000 | 0x7000 | (u32)i << 8 | gain(c, n, afg, wc, 0x0D));
            } else if (m > 1 || dig)
                hcmd(c, n, 0x70100 | i);
            amp_out(c, n, afg, wc);
            return 1;
        }
    return 0;
}
/* Recording: is pin reachable from widget n (walking the connections from the converter)?
 * prog: also switch the selectors and open the amplifiers on the way. */
static int in_route(int c, int afg, int n, int pin, int d, int prog) {
    if (n == pin)
        return 1;
    if (d > 5)
        return 0;
    u32 wc = PARM(c, n, 9);
    int t = (wc >> 20) & 15;
    if (t != 1 && t != 2 && t != 3)
        return 0;
    int l[32], m = conns(c, n, l, 32);
    for (int i = 0; i < m; i++)
        if (in_route(c, afg, l[i], pin, d + 1, prog)) {
            if (prog) {
                hcmd(c, n, 0x70500);
                if (t != 2 && m > 1)
                    hcmd(c, n, 0x70100 | i);
                if (wc & 2) { /* input amplifier: 0 dB, for a mixer the input i */
                    u32 cap = (wc & 8) ? PARM(c, n, 0x0D) : PARM(c, afg, 0x0D);
                    int z = cap & 127, idx = t == 2 ? i : 0;
                    hcmd(c, n, 0x30000 | 0x7000 | (u32)idx << 8 | (u32)z);
                }
                if (t != 1)
                    amp_out(c, n, afg, wc);
            }
            return 1;
        }
    return 0;
}
static void in_pin(int c, int f, int n, u32 pc, u32 cfg) {
    int dev = (cfg >> 20) & 15, con = cfg >> 30;
    if (!(pc & 32) || con == 1 || (dev != 0xA && dev != 8))
        return;
    int score = dev == 0xA ? (con == 0 ? 3 : 2) : 1;
    if (score <= D->in_score)
        return;
    u32 s = PARM(c, f, 4);
    int a = (s >> 16) & 255, b = s & 255;
    for (int x = a; x < a + b; x++) {
        u32 wc = PARM(c, x, 9);
        if (((wc >> 20) & 15) != 1 || (wc & (1 << 9)))
            continue;
        if (in_route(c, f, x, n, 0, 0)) {
            D->in_c = c;
            D->in_afg = f;
            D->in_pin = n;
            D->in_adc = x;
            D->in_score = score;
            return;
        }
    }
}
/* Audio InfoFrame: tells the display that stereo PCM is coming */
static void infoframe(int c, int n) {
    u8 f[14] = {0x84, 0x01, 0x0A, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    u8 sum = 0;
    for (int i = 0; i < 14; i++)
        sum += f[i];
    f[3] = (u8)(0x100 - sum);
    hcmd(c, n, 0x73000);
    for (int i = 0; i < 14; i++)
        hcmd(c, n, 0x73100 | f[i]);
    hcmd(c, n, 0x732C0);
}
static void eld_name(int c, int n) {
    u32 sz = hcmd(c, n, 0xF2E08) & 0xFF;
    if (sz < 20 || sz > 256)
        return;
    u8 e[64];
    int k = sz < 64 ? sz : 64;
    for (int i = 0; i < k; i++) {
        u32 v = hcmd(c, n, 0xF2F00 | i);
        if (!(v & 0x80000000u))
            return;
        e[i] = (u8)v;
    }
    /* the ELD Violyx gives Intel graphics itself has no maker: it does not say the display really
     * has speakers, so it does not count for the automatic choice (headphones stay heard) */
    if (!e[16] && !e[17])
        return;
    int mnl = e[4] & 31, o = 0;
    for (int i = 0; i < mnl && 20 + i < k && o < 19; i++)
        if (e[20 + i] >= 32 && e[20 + i] < 127)
            D->mon[o++] = e[20 + i];
    D->mon[o] = 0;
    D->eld = 1;
}
/* Realtek codecs keep settings of their own in "coefficients" (vendor widget 0x20) */
static void rt_coef(int c, int idx, u32 v) {
    hcmd(c, 0x20, 0x50000 | (u32)idx);
    hcmd(c, 0x20, 0x40000 | (v & 0xFFFF));
}
static u32 rt_coef_rd(int c, int idx) {
    hcmd(c, 0x20, 0x50000 | (u32)idx);
    return hcmd(c, 0x20, 0xC0000) & 0xFFFF;
}
/* Intel display codecs from Haswell on (HDMI and DisplayPort of the graphics) show only one pin
 * and one converter until all of them are switched on with a vendor verb on node 8, as Linux does
 * (intel_haswell_enable_all_pins) */
static int intel_disp(u32 vid) {
    return (vid >> 16) == 0x8086 && (vid & 0xFFFF) >= 0x2807 && (vid & 0xFFFF) <= 0x281F;
}
static void codec(int c) {
    u32 vid = PARM(c, 0, 0);
    int idisp = intel_disp(vid);
    if (idisp) {
        u32 v = hcmd(c, 8, 0xF8100);
        if (v != 0xFFFFFFFFu && !(v & 1)) {
            hcmd(c, 8, 0x78100 | ((v | 1) & 0xFF));
            udelay(2000);
        }
    }
    /* Realtek ALC283 (Intel NUC and many notebooks): its headphone amplifier (capless, direct
     * drive) is off until it is set to high power while the pin is switched on, as Linux does
     * (alc283_init); the 3k pull-down of the combo jack goes off too */
    int alc283 = vid == 0x10EC0283;
    if (alc283) {
        rt_coef(c, 0x43, 0x9004);
        rt_coef(c, 0x46, rt_coef_rd(c, 0x46) & ~(3u << 12));
    }
    u32 sub = PARM(c, 0, 4);
    int st = (sub >> 16) & 255, nn = sub & 255;
    for (int f = st; f < st + nn; f++) {
        if ((PARM(c, f, 5) & 255) != 1)
            continue;
        hcmd(c, f, 0x70500);
        udelay(30000);
        u32 s = PARM(c, f, 4);
        int a = (s >> 16) & 255, b = s & 255;
        for (int n = a; n < a + b; n++) {
            u32 wc = PARM(c, n, 9);
            if (idisp && (wc & (1 << 10)))
                hcmd(c, n, 0x70500); /* every pin and converter on (power state D0) */
            if (((wc >> 20) & 15) != 4)
                continue;
            u32 pc = PARM(c, n, 0x0C), cfg = hcmd(c, n, 0xF1C00);
            int dev = (cfg >> 20) & 15, con = cfg >> 30;
            in_pin(c, f, n, pc, cfg);
            if (!(pc & 16) || con == 1)
                continue;
            int hd = (wc & (1 << 9)) && (pc & ((1 << 7) | (1 << 24)));
            if (hd || dev == 4 || dev == 5) {
                if (!(wc & (1 << 9)))
                    continue;
                if (!route(c, f, n, 0, 0x11, 1))
                    continue;
                hcmd(c, n, 0x70740);
                if (D->np < 8) {
                    D->pin[D->np] = (u8)n;
                    D->cad[D->np++] = (u8)c;
                }
                if (pc & ((1 << 7) | (1 << 24))) {
                    infoframe(c, n);
                    u32 se = hcmd(c, n, 0xF0900);
                    if ((se >> 30) & 1)
                        eld_name(c, n);
                }
                D->dig++;
                continue;
            }
            if (dev > 2)
                continue;
            if (D->nap < 8) {
                D->apin[D->nap] = (u8)n;
                D->acad[D->nap] = (u8)c;
                D->acfg[D->nap++] = cfg;
            }
            if (!route(c, f, n, 0, 0x11, 0))
                continue;
            hcmd(c, n, 0x70700 | (dev == 2 ? 0xC0 : 0x40));
            if (pc & (1 << 16))
                hcmd(c, n, 0x70C02);
            D->ana++;
        }
    }
    if (alc283) {
        udelay(85000);
        rt_coef(c, 0x43, 0x9614); /* the headphone amplifier back to normal mode */
    }
}
static void hda_init(const pci_t *p) {
    pci_enable(p);
    /* As Linux does: traffic class 0 (TCSEL, 0x44 bits 0-2; else "playback static" on some
     * codecs), and on Intel chipsets the controller has to snoop the processor caches when it
     * fetches the sound (PCIe device control 0x78, bit 11 "no snoop" off). Without it the chip
     * reads samples still sitting in the cache from memory: crackling, chopped sound. */
    pci_wr(p, 0x44, pci_rd(p, 0x44) & ~7u);
    if (p->ven == 0x8086) {
        u32 dc = pci_rd(p, 0x78);
        if (dc != 0xFFFFFFFFu && (dc & 0x800))
            pci_wr(p, 0x78, dc & ~0x800u & 0xFFFFu); /* status half (RW1C) left alone */
    }
    u64 bar = pci_bar(p, 0);
    if (!bar || nd >= ND)
        return;
    D = &dv[nd];
    memset(D, 0, sizeof *D);
    mmio_map(bar, 0x4000);
    D->hb = (volatile u8 *)bar;
    R32(8) = 0;
    for (int i = 0; i < 1000 && (R32(8) & 1); i++)
        udelay(100);
    udelay(1000);
    R32(8) = 1;
    for (int i = 0; i < 2000 && !(R32(8) & 1); i++)
        udelay(100);
    if (!(R32(8) & 1))
        return;
    udelay(2000);
    u32 cads = R16(0x0E);
    u32 g = R16(0);
    int iss = (g >> 8) & 15, oss = (g >> 12) & 15;
    if (!cads || !oss)
        return;
    D->corb = dma_alloc(4096);
    D->rirb = dma_alloc(4096);
    R8(0x4C) = 0;
    R8(0x5C) = 0;
    udelay(1000);
    R8(0x4E) = 2;
    R8(0x5E) = 2;
    R32(0x40) = (u32)phys(D->corb);
    R32(0x44) = (u32)(phys(D->corb) >> 32);
    R32(0x50) = (u32)phys(D->rirb);
    R32(0x54) = (u32)(phys(D->rirb) >> 32);
    R16(0x4A) = 0x8000;
    for (int i = 0; i < 1000 && !(R16(0x4A) & 0x8000); i++)
        udelay(10);
    R16(0x4A) = 0;
    for (int i = 0; i < 1000 && (R16(0x4A) & 0x8000); i++)
        udelay(10);
    R16(0x48) = 0;
    R16(0x58) = 0x8000;
    R16(0x5A) = 1;
    D->rp = 0;
    R8(0x5C) = 3;
    R8(0x4C) = 2;
    udelay(1000);
    for (int c = 0; c < 15; c++)
        if (cads & (1u << c))
            codec(c);
    if (!D->ana && !D->dig && !D->in_score) {
        R8(0x4C) = 0;
        R8(0x5C) = 0;
        return;
    }
    if (D->in_score && iss) { /* recording: input stream 0, started by snd_rec_start */
        D->isd = 0x80;
        D->iring = dma_alloc(FRAMES * 4);
        u64 *ib = dma_alloc(4096);
        ib[0] = phys(D->iring);
        ib[1] = FRAMES * 2;
        ib[2] = phys(D->iring) + FRAMES * 2;
        ib[3] = FRAMES * 2;
        u32 isd = 0x80;
        R8(isd) = 1;
        for (int i = 0; i < 1000 && !(R8(isd) & 1); i++)
            udelay(10);
        R8(isd) = 0;
        for (int i = 0; i < 1000 && (R8(isd) & 1); i++)
            udelay(10);
        R32(isd + 0x18) = (u32)phys(ib);
        R32(isd + 0x1C) = (u32)(phys(ib) >> 32);
        R32(isd + 8) = FRAMES * 4;
        R16(isd + 0xC) = 1;
        R16(isd + 0x12) = 0x11;
        R8(isd + 2) = 0x20; /* stream 2; playback has 1 */
        if (rin < 0)
            rin = nd;
    } else
        D->in_score = 0;
    u32 sd = 0x80 + (u32)iss * 0x20;
    D->sd = (int)sd;
    D->ring = dma_alloc(FRAMES * 4);
    u64 *bdl = dma_alloc(4096);
    bdl[0] = phys(D->ring);
    bdl[1] = FRAMES * 2;
    bdl[2] = phys(D->ring) + FRAMES * 2;
    bdl[3] = FRAMES * 2;
    R8(sd) = 1;
    for (int i = 0; i < 1000 && !(R8(sd) & 1); i++)
        udelay(10);
    R8(sd) = 0;
    for (int i = 0; i < 1000 && (R8(sd) & 1); i++)
        udelay(10);
    R32(sd + 0x18) = (u32)phys(bdl);
    R32(sd + 0x1C) = (u32)(phys(bdl) >> 32);
    R32(sd + 8) = FRAMES * 4;
    R16(sd + 0xC) = 1;
    R16(sd + 0x12) = 0x11;
    R8(sd + 2) = 0x10;
    R8(sd) = 2;
    D->kind = D->ana || D->dig ? S_HDA : S_NONE; /* only an input: not for playing */
    D->ven = p->ven;
    D->did = p->did;
    nd++;
}
/* ---------- AC'97 ---------- */
typedef struct __attribute__((packed)) {
    u32 a;
    u16 n, f;
} abd_t;
static void ac97_init(const pci_t *p) {
    if (nd >= ND)
        return;
    pci_enable(p);
    u32 b0 = pci_rd(p, 0x10), b1 = pci_rd(p, 0x14);
    if (!(b0 & 1) || !(b1 & 1))
        return;
    D = &dv[nd];
    memset(D, 0, sizeof *D);
    pci_wr(p, 4, pci_rd(p, 4) | 5);
    u16 nam = (u16)(b0 & ~3u), nab = (u16)(b1 & ~3u);
    D->nam = nam;
    D->nab = nab;
    outl(nab + 0x2C, 2);
    udelay(20000);
    for (int i = 0; i < 1000 && !(inl(nab + 0x30) & 0x100); i++)
        udelay(100);
    outw(nam, 0);
    udelay(1000);
    outw(nam + 2, 0);
    outw(nam + 4, 0);
    outw(nam + 0x18, 0x0808);
    D->ring = dma_alloc(FRAMES * 4);
    abd_t *abd = dma_alloc(4096);
    D->abd = abd;
    for (int i = 0; i < 32; i++) {
        abd[i].a = (u32)phys(D->ring) + (u32)i * 2048;
        abd[i].n = 1024;
        abd[i].f = 0;
    }
    outb(nab + 0x1B, 2);
    for (int i = 0; i < 1000 && (inb(nab + 0x1B) & 2); i++)
        udelay(10);
    outl(nab + 0x10, (u32)phys(abd));
    outb(nab + 0x15, 31);
    outb(nab + 0x1B, 1);
    D->kind = S_AC97;
    D->ana = 1;
    D->ven = p->ven;
    D->did = p->did;
    nd++;
}
/* The Intel graphics of Haswell and Broadwell: Violyx switches its sound to the display on, and the
 * sound report shows what it passes on */
static pci_t igpu;
static volatile u32 *igpu_mm; /* its registers from 0x40000 on, mapped at the start */
static u32 igpu_khz[3];       /* the pixel clock per output that Violyx gave sound, in kHz */
static u8 igpu_why[3];        /* else why not: 1 not HDMI, 2 port, 3 clock source, 4 PLL */
static u32 igpu_seen[3];      /* the pixel clock found, also when it fits no HDMI clock */
static int igpu_pw = -1;      /* the display power well: -1 not looked at, 0 off, 1 on */
#define GR(o) igpu_mm[((o) - 0x40000) / 4]
/* Haswell and Broadwell: the firmware lights the screen but leaves sound to the display off; on
 * Windows and Linux the graphics driver passes it on. As Linux does (hsw_audio_codec_enable): sound
 * on for the output, the speaker data (ELD) for the sound chip, the pixel clock for the sound clock.
 * The ELD says what every HDMI display with speakers takes: stereo PCM at 32, 44.1 and 48 kHz,
 * since Violyx has no EDID of the display. Only for outputs in HDMI mode, timing stays untouched. */
static int igpu_hswbdw(u16 did) {
    int h = did >> 8;
    return h == 0x16 || h == 0x04 || h == 0x0A || h == 0x0D || h == 0x0C;
}
static const u32 hdmi_khz[14] = {25175, 25200, 27000,  27027,  54000,  54054,  74176,
                                 74250, 148352, 148500, 296703, 297000, 593407, 594000};
static void igpu_audio_on(void) {
    /* the display power well must be on: its state is in the registers of the BIOS (CTL1) and of
     * the driver (CTL2); the firmware switches it on with its own */
    igpu_pw = ((GR(0x45400) | GR(0x45404)) >> 30) & 1;
    if (!igpu_pw)
        return;
    static const u8 eld[28] = {0x10, 0, 6, 0,                   /* ELD version 2, 6 dwords */
                               0x64, 0x10, 0, 0x01,             /* CEA 3, name 4, 1 SAD, HDMI, FL/FR */
                               0, 0, 0, 0, 0, 0, 0, 0,          /* port id */
                               0, 0, 0, 0,                      /* maker, product */
                               'H', 'D', 'M', 'I',              /* name */
                               0x09, 0x07, 0x07, 0};            /* LPCM 2 ch; 32/44.1/48 kHz; 16/20/24 bit */
    static const u32 tr[3] = {0x60400, 0x61400, 0x62400};
    for (int t = 0; t < 3; t++) {
        u32 fc = GR(tr[t]);
        if (!(fc >> 31))
            continue;
        if (((fc >> 24) & 7) != 0) { /* in HDMI mode */
            igpu_why[t] = 1;
            continue;
        }
        int port = (fc >> 28) & 7;
        if (port > 4) {
            igpu_why[t] = 2;
            continue;
        }
        u32 sel = GR(0x46100 + port * 4) >> 29, w;
        if (sel == 4)
            w = GR(0x46040);
        else if (sel == 5)
            w = GR(0x46060);
        else {
            igpu_why[t] = 3;
            continue;
        }
        u32 ref = ((w >> 28) & 3) == 3 ? 2700000 : 135000, r = w & 0xFF, p = (w >> 8) & 0x3F,
            n = (w >> 16) & 0xFF;
        if (!r || !p || !n) {
            igpu_why[t] = 4;
            continue;
        }
        u32 khz = (u32)((u64)ref * n / 10 / (p * r) * 2);
        igpu_seen[t] = khz;
        int best = -1;
        u32 bd = khz / 200; /* within half a per cent */
        for (int i = 0; i < 14; i++) {
            u32 d = khz > hdmi_khz[i] ? khz - hdmi_khz[i] : hdmi_khz[i] - khz;
            if (d <= bd) {
                bd = d;
                best = i;
            }
        }
        /* as Linux does (audio_config_hdmi_pixel_clock): before display version 12 every clock above
         * 148.5 MHz, and every one not in the table, takes the default setting (25.2 MHz); the
         * hardware measures the sound clock itself (2560x1440 at 60 Hz is 241.5 MHz) */
        if (best < 0 || khz > 148500 + 742)
            best = 1;
        u32 v = GR(0x650C0);
        v |= 1u << (t * 4 + 2);  /* audio output enable */
        v &= ~(1u << (t * 4));  /* ELD invalid while it is written */
        GR(0x650C0) = v;
        GR(0x650B4 + t * 0x100) = GR(0x650B4 + t * 0x100) & ~(0x1Fu << 5);
        for (int i = 0; i < 7; i++)
            GR(0x65050 + t * 0x100) = (u32)eld[i * 4] | (u32)eld[i * 4 + 1] << 8 |
                                      (u32)eld[i * 4 + 2] << 16 | (u32)eld[i * 4 + 3] << 24;
        GR(0x650C0) = GR(0x650C0) | 1u << (t * 4); /* ELD valid */
        u32 cf = GR(0x65000 + t * 0x100);
        cf &= ~((1u << 29) | (1u << 28) | (0xFu << 16));
        GR(0x65000 + t * 0x100) = cf | (u32)best << 16;
        igpu_khz[t] = khz;
        udelay(2000);
    }
}
void snd_probe(const pci_t *p) {
    if (p->cls == 3 && p->ven == 0x8086 && !p->bus && p->dev == 2 && !igpu_mm &&
        igpu_hswbdw(p->did)) {
        u64 bar = pci_bar(p, 0);
        if (bar && (pci_rd(p, 4) & 2)) {
            igpu = *p;
            mmio_map(bar + 0x40000, 0x30000);
            igpu_mm = (volatile u32 *)(bar + 0x40000);
            igpu_audio_on(); /* before the sound chip, so its pins see the display */
        }
    }
    if (p->cls != 4)
        return;
    if (p->sub == 3)
        hda_init(p);
    else if (p->sub == 1)
        ac97_init(p);
}
/* Chooses the output: 0 automatic, 1 speakers, 2 HDMI. Automatic only picks HDMI when a display
 * with sound is reported */
void snd_select(void) {
    int best = -1, sc = -1;
    for (int i = 0; i < nd; i++) {
        sdev *d = &dv[i];
        if (!d->kind)
            continue;
        int v = cfg_out == 1   ? (d->ana ? 2 : 0)
                : cfg_out == 2 ? (d->dig ? 2 + d->eld : 0)
                               : (d->kind == S_USB   ? 4
                                  : d->dig && d->eld ? 3
                                  : d->ana           ? 2
                                  : d->dig           ? 1
                                                     : 0);
        if (v > sc) {
            sc = v;
            best = i;
        }
    }
    u64 f;
    __asm__ volatile("pushfq; pop %0; cli" : "=r"(f));
    if (best != ad) {
        if (ad >= 0 && dv[ad].ring)
            memset(dv[ad].ring, 0, FRAMES * 4);
        ad = best;
        wp = 0;
        silent = 0;
    }
    if (best >= 0) {
        ring = dv[best].ring;
        kind = dv[best].kind;
        dv[best].upos = 0;
    } else {
        kind = 0;
        ad = -1;
    }
    if (f & 0x200)
        __asm__ volatile("sti");
}
int snd_add_usb(const char *name) {
    if (nd >= ND)
        return -1;
    sdev *d = &dv[nd];
    memset(d, 0, sizeof *d);
    d->ring = kmalloc(FRAMES * 4);
    if (!d->ring)
        return -1;
    memset(d->ring, 0, FRAMES * 4);
    d->kind = S_USB;
    d->ana = 1;
    strlcpy_(d->uname, name, 24);
    nd++;
    snd_select();
    return nd - 1;
}
void snd_usb_gone(int i) {
    if (i < 0 || i >= nd)
        return;
    u64 f;
    __asm__ volatile("pushfq; pop %0; cli" : "=r"(f));
    dv[i].kind = 0;
    dv[i].ana = 0;
    if (ad == i) {
        ad = -1;
        kind = 0;
    }
    if (f & 0x200)
        __asm__ volatile("sti");
    snd_select();
}
void usb_audio_feed(const short *, u32, u32 *);
void usb_audio_info(void (*)(const char *, void *), void *, int);
int snd_has_hdmi(void) {
    for (int i = 0; i < nd; i++)
        if (dv[i].dig)
            return 1;
    return 0;
}
/* Intel graphics of Haswell and Broadwell: which outputs run in which mode, and whether sound and
 * the speaker data (ELD) are passed on; registers as in Linux (i915) */
static void igpu_report(void (*cb)(const char *, void *), void *a) {
    if (!igpu_mm)
        return;
    char l[80];
    u32 vld = GR(0x650C0);
    ksnprintf(l, 80, TR("Intel-Grafik %04x: Ton an Bildschirm %08x", "Intel graphics %04x: sound to display %08x"),
              igpu.did, vld);
    cb(l, a);
    static const char *const md[] = {"HDMI", "DVI", "DP", "DP-MST", "FDI", "?", "?", "?"};
    static const u32 tr[] = {0x60400, 0x61400, 0x62400, 0x6F400};
    for (int t = 0; t < 4; t++) {
        u32 fc = GR(tr[t]);
        if (!(fc >> 31))
            continue;
        if (t == 3) {
            ksnprintf(l, 80, TR("  Ausgang eDP: an (eingebauter Bildschirm)", "  Output eDP: on (built-in screen)"));
        } else {
            ksnprintf(l, 80,
                      TR("  Ausgang %c: Port %c, %s, Ton %s, ELD %s, Konfig %08x",
                         "  Output %c: port %c, %s, sound %s, ELD %s, config %08x"),
                      'A' + t, 'A' + (int)((fc >> 28) & 7), md[(fc >> 24) & 7],
                      vld >> (t * 4 + 2) & 1 ? TR("an", "on") : TR("aus", "off"),
                      vld >> (t * 4) & 1 ? TR("ja", "yes") : TR("nein", "no"), GR(0x65000 + t * 0x100));
        }
        cb(l, a);
        if (t < 3 && !igpu_khz[t]) {
            ksnprintf(l, 80, TR("    nicht eingeschaltet: Grund %d, Strom %d, Takt %u kHz",
                                "    not switched on: reason %d, power %d, clock %u kHz"),
                      igpu_why[t], igpu_pw, igpu_seen[t]);
            cb(l, a);
        }
        if (t < 3 && igpu_khz[t]) {
            u32 ht = (GR(0x60000 + t * 0x1000) >> 16 & 0x1FFF) + 1,
                vt = (GR(0x6000C + t * 0x1000) >> 16 & 0x1FFF) + 1;
            ksnprintf(l, 80, TR("    von Violyx eingeschaltet: Pixeltakt %u kHz, %ux%u, %u Hz",
                                "    switched on by Violyx: pixel clock %u kHz, %ux%u, %u Hz"),
                      igpu_khz[t], ht, vt, ht && vt ? igpu_khz[t] * 1000 / (ht * vt) : 0);
            cb(l, a);
        }
    }
}
static void snd_measure(void (*cb)(const char *, void *), void *a) {
    char l[80];
    ksnprintf(l, 80, TR("Messung seit dem letzten Bericht:", "Measured since the last report:"));
    cb(l, a);
    ksnprintf(l, 80, TR("  Musik geliefert       %u ms", "  Music delivered       %u ms"),
              m_written / (RATE / 1000));
    cb(l, a);
    ksnprintf(l, 80, TR("  Musik leergelaufen    %u mal, %u ms still",
                        "  Music ran out         %u times, %u ms silent"),
              m_under, m_under_fr / (RATE / 1000));
    cb(l, a);
    ksnprintf(l, 80, TR("  Mischer verspaetet    %u mal, laengste Luecke %u ms",
                        "  Mixer too late        %u times, longest gap %u ms"),
              m_late, m_maxgap / (RATE / 1000));
    cb(l, a);
    u32 lo, hi;
    __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi));
    u64 t = (u64)hi << 32 | lo, ms = m_t0 && tsc_khz ? (t - m_t0) / tsc_khz : 0;
    ksnprintf(l, 80,
              TR("  Takt                  %u/s, Pause bis %u ms, Vorlauf %u ms",
                 "  Timer                 %u/s, pause up to %u ms, lead %u ms"),
              ms ? (u32)((u64)m_ticks * 1000 / ms) : 0, m_maxpause, lat / (RATE / 1000));
    cb(l, a);
    m_under = m_under_fr = m_late = m_maxgap = m_written = 0;
    m_ticks = m_maxpause = 0;
    m_t0 = t;
}
/* the sound card that plays, in a few words (for "info" in the Console) */
void snd_summary(char *o, int n) {
    if (ad < 0 || ad >= nd || !dv[ad].kind) {
        ksnprintf(o, n, "%s", TR("keine Soundkarte", "no sound card"));
        return;
    }
    sdev *d = &dv[ad];
    if (d->kind == S_USB) {
        ksnprintf(o, n, "USB Audio %s", d->uname);
        return;
    }
    const char *mk = d->ven == 0x10DE   ? "NVIDIA "
                     : d->ven == 0x1002 ? "AMD "
                     : d->ven == 0x8086 ? "Intel "
                     : d->ven == 0x10EC ? "Realtek "
                                        : "";
    ksnprintf(o, n, "%s%s", mk, d->kind == S_HDA ? "HD Audio" : "AC'97");
}
void snd_report(void (*cb)(const char *, void *), void *a) {
    snd_measure(cb, a);
    char l[80];
    int any = 0;
    for (int i = 0; i < nd; i++)
        any |= dv[i].kind != 0;
    if (!any) {
        cb(TR("Keine Soundkarte gefunden", "No sound card found"), a);
        usb_audio_info(cb, a, 1);
        rec_report(cb, a);
        return;
    }
    for (int i = 0; i < nd; i++) {
        sdev *d = &dv[i];
        if (!d->kind)
            continue;
        if (d->kind == S_USB) {
            ksnprintf(l, 80, "%s USB Audio %s  %s", i == ad ? TR("spielt ", "active ") : "       ",
                      d->uname, TR("Lautsprecher", "Speakers"));
            cb(l, a);
            usb_audio_info(cb, a, 0);
            continue;
        }
        const char *mk = d->ven == 0x10DE   ? "NVIDIA"
                         : d->ven == 0x1002 ? "AMD"
                         : d->ven == 0x8086 ? "Intel"
                         : d->ven == 0x10EC ? "Realtek"
                                            : "";
        ksnprintf(l, 80, "%s %s %s %04x:%04x  %s%s%s",
                  i == ad ? TR("spielt ", "active ") : "       ",
                  d->kind == S_HDA ? "HD Audio" : "AC'97", mk, d->ven, d->did,
                  d->ana ? TR("Lautsprecher ", "Speakers ") : "", d->dig ? "HDMI/DP " : "",
                  d->mon[0] ? d->mon : "");
        cb(l, a);
        if (d->kind == S_HDA) {
            D = d;
            u32 p1 = R32(d->sd + 4);
            udelay(40000);
            u32 p2 = R32(d->sd + 4);
            ksnprintf(l, 80,
                      TR("        Datenstrom %s, Status %02x", "        Stream %s, status %02x"),
                      p1 != p2 ? TR("laeuft", "running") : TR("STEHT", "STOPPED"), R8(d->sd + 3));
            cb(l, a);
            for (int k = 0; k < d->nap; k++) { /* the analog outputs: to find a silent one */
                static const char *const dn[] = {"Line out", "Speaker", "HP out"};
                u32 se = hcmd(d->acad[k], d->apin[k], 0xF0900),
                    ctl = hcmd(d->acad[k], d->apin[k], 0xF0700), cf = d->acfg[k];
                ksnprintf(l, 80,
                          TR("        Pin %d.%02x: %s %08x, Stecker %s, an %02x",
                             "        pin %d.%02x: %s %08x, plugged %s, on %02x"),
                          d->acad[k], d->apin[k], dn[((cf >> 20) & 15) < 3 ? (cf >> 20) & 15 : 0], cf,
                          se >> 31 ? TR("ja", "yes") : TR("nein", "no"), ctl & 255);
                cb(l, a);
            }
            for (int k = 0; k < d->np; k++) {
                u32 se = hcmd(d->cad[k], d->pin[k], 0xF0900),
                    ctl = hcmd(d->cad[k], d->pin[k], 0xF0700),
                    cv = hcmd(d->cad[k], d->pin[k], 0xF0100);
                ksnprintf(l, 80,
                          TR("        HDMI-Pin %d.%02x: Bildschirm %s, ELD %s, an %02x, Wahl %u",
                             "        HDMI pin %d.%02x: display %s, ELD %s, on %02x, sel %u"),
                          d->cad[k], d->pin[k], se >> 31 ? TR("ja", "yes") : TR("nein", "no"),
                          (se >> 30) & 1 ? TR("ja", "yes") : TR("nein", "no"), ctl & 255, cv & 255);
                cb(l, a);
            }
        }
    }
    usb_audio_info(cb, a, 1);
    igpu_report(cb, a);
    cb(TR("Ausgang waehlen: Einstellungen, Ausgabe", "Choose the output: Settings, Output"), a);
    rec_report(cb, a);
}
/* From the timer: fills the ring up to a little ahead of the play position */
/* ---------- Recording from HD Audio ---------- */
int snd_rec_name(char *o, int max) {
    if (rin < 0)
        return 0;
    sdev *d = &dv[rin];
    ksnprintf(o, max, "%s (%s)", d->in_score == 3 ? TR("Mikrofonbuchse", "microphone jack")
                                 : d->in_score == 2 ? TR("eingebautes Mikrofon", "built-in microphone")
                                                    : "Line-In",
              d->ven == 0x8086 ? "Intel HDA" : d->ven == 0x1022 ? "AMD HDA" : "HD Audio");
    return 1;
}
int snd_rec_start(int *rate, char *name, int max) {
    if (rin < 0)
        return -1;
    sdev *sv = D;
    D = &dv[rin];
    int c = D->in_c, f = D->in_afg, pin = D->in_pin, adc = D->in_adc;
    hcmd(c, f, 0x70500);
    hcmd(c, pin, 0x70500);
    in_route(c, f, adc, pin, 0, 1);
    /* the pin: input on, for a microphone the bias voltage (80 %, else 50 %) */
    u32 pc = PARM(c, pin, 0x0C), cfg = hcmd(c, pin, 0xF1C00);
    u32 ctl = 0x20;
    if (((cfg >> 20) & 15) == 0xA)
        ctl |= (pc & (1 << 12)) ? 4 : (pc & (1 << 9)) ? 1 : 0;
    hcmd(c, pin, 0x70700 | ctl);
    u32 wc = PARM(c, pin, 9);
    if (wc & 2) { /* the boost of the pin: about +20 dB for a microphone, 0 for line in */
        u32 cap = (wc & 8) ? PARM(c, pin, 0x0D) : PARM(c, f, 0x0D);
        int steps = (cap >> 8) & 127, g = ((cfg >> 20) & 15) == 0xA ? (steps < 2 ? steps : 2) : 0;
        hcmd(c, pin, 0x30000 | 0x7000 | (u32)g);
    }
    hcmd(c, adc, 0x70500);
    hcmd(c, adc, 0x20000 | 0x11);  /* 48 kHz, 16 bit, stereo */
    hcmd(c, adc, 0x70600 | 0x20); /* stream 2, channel 0 */
    u32 awc = PARM(c, adc, 9);
    if (awc & 2) {
        u32 cap = (awc & 8) ? PARM(c, adc, 0x0D) : PARM(c, f, 0x0D);
        hcmd(c, adc, 0x30000 | 0x7000 | (cap & 127));
    }
    memset(D->iring, 0, FRAMES * 4);
    u32 isd = (u32)D->isd;
    R8(isd + 3) = 0x1C; /* clear the status bits */
    R8(isd) = 2;         /* run */
    D->ipos = 0;
    rrun = 1;
    snd_rec_name(name, max);
    *rate = RATE;
    D = sv;
    return 0;
}
void snd_rec_stop(void) {
    if (rin < 0 || !rrun)
        return;
    rrun = 0;
    sdev *sv = D;
    D = &dv[rin];
    R8(D->isd) = 0;
    hcmd(D->in_c, D->in_pin, 0x70700); /* input off */
    D = sv;
}
/* new frames of the input stream into the recording ring; in the timer */
static void rec_tick(void) {
    sdev *d = &dv[rin];
    u32 pos = (*(volatile u32 *)(d->hb + d->isd + 4) / 4) % FRAMES;
    while (d->ipos != pos) {
        rec_put(d->iring[d->ipos * 2], d->iring[d->ipos * 2 + 1]);
        d->ipos = (d->ipos + 1) % FRAMES;
    }
}
static void snd_tick_(void);
/* From the timer. It works on D, so it gives D back as it found it: the interrupted code (the
 * sound command, a program starting a recording) may be in the middle of using it. */
void snd_tick(void) {
    sdev *sv = D;
    snd_tick_();
    D = sv;
}
static void snd_tick_(void) {
    if (rrun)
        rec_tick();
    if (intro_on)
        intro_feed();
    if (!kind || ad < 0)
        return;
    D = &dv[ad];
    u32 pos;
    if (kind == S_USB)
        pos = D->upos % FRAMES;
    else if (kind == S_HDA)
        pos = (R32(D->sd + 4) / 4) % FRAMES;
    else {
        u16 nab = D->nab;
        u32 civ = inb(nab + 0x14) & 31;
        pos = (civ * 512 + 512 - (inw(nab + 0x18) / 2)) % FRAMES;
        outb(nab + 0x15, (civ + 30) & 31);
    }
    /* the pause since the last turn: a timer that comes late (seen on real PCs with a big screen)
     * lets the chip play past what was mixed, which sounds chopped and crackling. Then the mixer
     * keeps a longer lead, up to LATMAX. */
    {
        u32 lo, hi;
        __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi));
        u64 t = (u64)hi << 32 | lo;
        if (m_last && tsc_khz) {
            u32 ms = (u32)((t - m_last) / tsc_khz);
            if (ms > m_maxpause)
                m_maxpause = ms;
            u32 fr = ms * (RATE / 1000);
            if (fr * 2 > lat && lat < LATMAX)
                lat = fr * 2 > LATMAX ? LATMAX : fr * 2;
        }
        if (!m_t0)
            m_t0 = t;
        m_last = t;
        m_ticks++;
    }
    u32 want = (pos + lat) % FRAMES, n = (want + FRAMES - wp) % FRAMES;
    if (n > FRAMES / 2) {
        wp = pos;
        n = lat;
        m_late++; /* the chip has already played past what was mixed: old sound again */
    }
    if (n > m_maxgap)
        m_maxgap = n;
    while (n) {
        u32 k = FRAMES - wp;
        if (k > n)
            k = n;
        mix(wp, k);
        wp = (wp + k) % FRAMES;
        n -= k;
    }
    if (kind == S_USB)
        usb_audio_feed(D->ring, FRAMES, &D->upos);
}

int snd_ok(void) {
    return kind != 0;
}
