#include "os.h"
#include "lwip/init.h"
#include "lwip/netif.h"
#include "lwip/etharp.h"
#include "lwip/timeouts.h"
#include "lwip/dhcp.h"
#include "lwip/dns.h"
#include "lwip/raw.h"
#include "lwip/tcp.h"
#include "lwip/icmp.h"
#include "lwip/inet_chksum.h"
#include "lwip/prot/ip4.h"
#include "netif/ethernet.h"
/* Intel E1000 (legacy descriptors) and the glue to lwIP */
#define R(o) (*(volatile u32 *)(base + (o)))
#define NR   32
#define NT   16
#define BSZ  2048
typedef struct __attribute__((packed)) {
    u64 addr;
    u16 len, csum;
    u8 st, err;
    u16 sp;
} rxd;
typedef struct __attribute__((packed)) {
    u64 addr;
    u16 len;
    u8 cso, cmd, st, css;
    u16 sp;
} txd;
static u64 base;
static rxd *rd;
static txd *td;
static u8 *rb, *tb;
static int ri, ti;
static struct netif nif;
static u8 mac[6];
static int present, started;
static u64 nextlink;
static u32 seed;
/* Random numbers for DNS ids, ports and TCP: from the processor (RDRAND) where there is one,
 * mixed with the time stamp counter, so answers from outside are hard to forge */
unsigned int net_rand(void) {
    static int hw = -1;
    if (hw < 0) {
        u32 a = 1, b, c = 0, d;
        __asm__ volatile("cpuid" : "+a"(a), "=b"(b), "+c"(c), "=d"(d));
        hw = (c >> 30) & 1;
    }
    u32 a, d, r = 0;
    if (hw) {
        unsigned char ok = 0;
        for (int i = 0; i < 16 && !ok; i++)
            __asm__ volatile("rdrand %0; setc %1" : "=r"(r), "=qm"(ok));
    }
    __asm__ volatile("rdtsc" : "=a"(a), "=d"(d));
    seed = seed * 1103515245u + 12345u + a;
    return (seed ^ (d << 7)) ^ r;
}
u32_t sys_now(void) {
    return (u32_t)(ticks * 10);
}
static int use_rge;
int rge_attach(const pci_t *, u8 *);
int rge_link(void);
int rge_send(const void *, int);
int rge_recv(void **);
void rge_recv_done(void);
void rge_tx_reset(void);
int net_link(void);
static err_t tx(struct netif *n, struct pbuf *p) {
    if (p->tot_len > BSZ)
        return ERR_BUF;
    if (!net_link())
        return ERR_IF; /* no cable: nothing to wait for */
    if (use_rge) {
        static u8 b[BSZ];
        pbuf_copy_partial(p, b, p->tot_len, 0);
        return rge_send(b, p->tot_len) ? ERR_TIMEOUT : ERR_OK;
    }
    txd *d = &td[ti];
    for (int i = 0; i < 2000 && !(d->st & 1); i++) /* at most 2 ms, interrupts are off */
        udelay(1);
    if (!(d->st & 1))
        return ERR_TIMEOUT;
    pbuf_copy_partial(p, tb + ti * BSZ, p->tot_len, 0);
    d->len = p->tot_len;
    d->st = 0;
    d->cmd = 1 | 2 | 8;
    ti = (ti + 1) % NT;
    R(0x3818) = ti;
    return ERR_OK;
}
static err_t nif_init(struct netif *n) {
    n->name[0] = 'e';
    n->name[1] = '0';
    n->output = etharp_output;
    n->linkoutput = tx;
    n->mtu = 1500;
    n->hwaddr_len = 6;
    memcpy(n->hwaddr, mac, 6);
    n->flags = NETIF_FLAG_BROADCAST | NETIF_FLAG_ETHARP | NETIF_FLAG_ETHERNET;
    return ERR_OK;
}
#include "lwip/dhcp.h"
void net_diag(void (*cb)(const char *, void *), void *a) {
    char l[72];
    rge_diag(cb, a);
    if (!started)
        return;
    struct dhcp *d = netif_dhcp_data(&nif);
    ksnprintf(l, 72, "lwip state %d tries %d link %d up %d ip %d", d ? d->state : -1,
              d ? d->tries : -1, netif_is_link_up(&nif) ? 1 : 0, netif_is_up(&nif) ? 1 : 0,
              dhcp_supplied_address(&nif) ? 1 : 0);
    cb(l, a);
}
void rge_probe(const pci_t *c) {
    if (present)
        return;
    if (!rge_attach(c, mac)) {
        use_rge = 1;
        present = 1;
    }
}
/* The network chips of the Intel chipsets (I217, I218, I219: the "PCH" family of e1000e) speak the
 * same registers and descriptors as the E1000, with a PHY of their own beside the chipset. After
 * the reset the chipset first loads its settings (STATUS bit 9), and a PHY that the firmware or
 * another system left asleep (ULP) is woken by toggling LANPHYPC, as Linux does. */
static int e1000_pch(u16 did) {
    static const u16 ids[] = {0x153A, 0x153B, 0x155A, 0x1559, 0x15A0, 0x15A1, 0x15A2, 0x15A3,
                              0x156F, 0x1570, 0x15B7, 0x15B8, 0x15B9, 0x15BB, 0x15BC, 0x15BD,
                              0x15BE, 0x15D6, 0x15D7, 0x15D8, 0x15E3, 0x0D4E, 0x0D4F, 0x0D4C,
                              0x0D4D, 0x0D53, 0x0D55, 0x15F9, 0x15FA, 0x15FB, 0x15FC, 0x1A1C,
                              0x1A1D, 0x1A1E, 0x1A1F};
    for (unsigned i = 0; i < sizeof ids / sizeof ids[0]; i++)
        if (did == ids[i])
            return 1;
    return 0;
}
int e1000_known(u16 did) { /* the cards this driver takes */
    return did == 0x100E || did == 0x100F || did == 0x1004 || did == 0x10D3 || e1000_pch(did);
}
/* reads PHY register r (PHY address 2 on the chipsets) through MDIC; -1 when it does not answer */
static int pch_phy_rd(int r) {
    R(0xF00) |= 1u << 5; /* EXTCNF_CTRL: software owns the MDIO */
    for (int i = 0; i < 100 && !(R(0xF00) & (1u << 5)); i++) {
        udelay(1000);
        R(0xF00) |= 1u << 5;
    }
    R(0x20) = (u32)r << 16 | 2u << 21 | 2u << 26;
    u32 v = 0;
    for (int i = 0; i < 2000; i++) {
        udelay(5);
        v = R(0x20);
        if (v & (1u << 28))
            break;
    }
    R(0xF00) &= ~(1u << 5);
    return (v & (1u << 28)) && !(v & (1u << 30)) ? (int)(v & 0xFFFF) : -1;
}
static int pch_phy_ok(void) {
    int id = pch_phy_rd(2); /* PHY identifier, high part */
    return id > 0 && id != 0xFFFF;
}
static void pch_wake_phy(void) {
    R(0x3C) = (R(0x3C) & ~0x0C000000u) | 0x08000000u; /* FEXTNVM3: PHY config counter 50 ms */
    u32 c = R(0);
    R(0) = (c | 0x10000u) & ~0x20000u; /* LANPHYPC override on, value 0 */
    (void)R(8);
    udelay(20);
    R(0) = c & ~0x30000u;
    (void)R(8);
    for (int i = 0; i < 20 && !(R(0x18) & 4); i++) /* CTRL_EXT LPCD: the PHY is back */
        udelay(5000);
    udelay(30000);
}
void e1000_init(const pci_t *c) {
    if (present)
        return;
    int pch = e1000_pch(c->did);
    pci_enable(c);
    base = pci_bar(c, 0);
    if (!base)
        return;
    mmio_map(base, 0x20000);
    R(0xD8) = ~0u;
    if (pch && !pch_phy_ok()) {
        R(0x18) |= 1u << 11; /* CTRL_EXT: force SMBus while the PHY is woken */
        udelay(50000);
        pch_wake_phy();
        R(0x18) &= ~(1u << 11);
    }
    R(0) |= 1u << 26;
    if (pch)
        udelay(20000); /* the chipset parts need longer before they answer again */
    for (int i = 0; i < 200000 && (R(0) & (1u << 26)); i++)
        udelay(1);
    udelay(2000);
    if (pch) { /* the settings from the NVM are loaded (MAC address, PHY) */
        for (int i = 0; i < 150 && !(R(8) & (1u << 9)); i++)
            udelay(1000);
        R(8) &= ~(1u << 9);
        if (!pch_phy_ok()) {
            pch_wake_phy();
        }
    }
    R(0xD8) = ~0u;
    R(0) |= (1 << 6) | (1 << 5);
    u32 lo = R(0x5400), hi = R(0x5404);
    if (!lo && !(hi & 0xFFFF)) {
        u16 w[3];
        for (int i = 0; i < 3; i++) {
            R(0x14) = 1 | (i << 8);
            u32 v = 0;
            for (int k = 0; k < 100000; k++) {
                v = R(0x14);
                if (v & 0x10)
                    break;
                udelay(1);
            }
            w[i] = v >> 16;
        }
        lo = w[0] | w[1] << 16;
        hi = w[2];
    }
    for (int i = 0; i < 4; i++)
        mac[i] = lo >> (i * 8);
    mac[4] = hi;
    mac[5] = hi >> 8;
    R(0x5400) = lo;
    R(0x5404) = (hi & 0xFFFF) | (1u << 31);
    for (int i = 0; i < 128; i++)
        R(0x5200 + i * 4) = 0;
    rd = dma_alloc(NR * sizeof(rxd));
    td = dma_alloc(NT * sizeof(txd));
    rb = dma_alloc(NR * BSZ);
    tb = dma_alloc(NT * BSZ);
    for (int i = 0; i < NR; i++)
        rd[i].addr = phys(rb + i * BSZ);
    for (int i = 0; i < NT; i++) {
        td[i].addr = phys(tb + i * BSZ);
        td[i].st = 1;
    }
    u64 p = phys(rd);
    R(0x2800) = p;
    R(0x2804) = p >> 32;
    R(0x2808) = NR * sizeof(rxd);
    R(0x2810) = 0;
    R(0x2818) = NR - 1;
    R(0x100) = 2 | (1 << 15) | (1 << 26);
    p = phys(td);
    R(0x3800) = p;
    R(0x3804) = p >> 32;
    R(0x3808) = NT * sizeof(txd);
    R(0x3810) = 0;
    R(0x3818) = 0;
    R(0x400) = 2 | 8 | (0x10 << 4) | (0x40 << 12);
    R(0x410) = 0x0060200A;
    present = 1;
}
void net_init(void) {
    if (!present)
        return;
    lwip_init();
    ip4_addr_t z;
    ip4_addr_set_zero(&z);
    netif_add(&nif, &z, &z, &z, 0, nif_init, ethernet_input);
    netif_set_default(&nif);
    netif_set_up(&nif);
    dhcp_start(&nif);
    started = 1;
}
static void dns_retry(void);
void net_poll(void) {
    if (!started)
        return;
    if (use_rge) {
        for (int i = 0; i < NR; i++) {
            void *b;
            int l = rge_recv(&b);
            if (l <= 0)
                break;
            struct pbuf *p = pbuf_alloc(PBUF_RAW, l, PBUF_POOL);
            if (p) {
                pbuf_take(p, b, l);
                if (nif.input(p, &nif) != ERR_OK)
                    pbuf_free(p);
            }
            rge_recv_done();
        }
    } else
        for (int i = 0; i < NR; i++) {
            rxd *d = &rd[ri];
            if (!(d->st & 1))
                break;
            if ((d->st & 2) && d->len && d->len <= BSZ) {
                struct pbuf *p = pbuf_alloc(PBUF_RAW, d->len, PBUF_POOL);
                if (p) {
                    pbuf_take(p, rb + ri * BSZ, d->len);
                    if (nif.input(p, &nif) != ERR_OK)
                        pbuf_free(p);
                }
            }
            d->st = 0;
            R(0x2818) = ri;
            ri = (ri + 1) % NR;
        }
    if (ticks >= nextlink) {
        static u64 since; /* link, but no address yet: since when */
        nextlink = ticks + 50;
        int up = net_link();
        if (up && !netif_is_link_up(&nif)) {
            if (use_rge)
                rge_tx_reset();
            netif_set_link_up(&nif); /* also starts DHCP again, with short waits */
            since = ticks;
        } else if (!up && netif_is_link_up(&nif)) {
            if (use_rge)
                rge_tx_reset();
            netif_set_link_down(&nif);
            dhcp_release_and_stop(&nif); /* the next cable may lead to another network */
            dhcp_start(&nif);
        }
        /* No answer from the DHCP server for 20 seconds after the cable came: start over, as
         * lwIP otherwise waits longer and longer between tries */
        if (up && !dhcp_supplied_address(&nif)) {
            if (!since)
                since = ticks;
            else if (ticks - since > 2000) {
                dhcp_release_and_stop(&nif);
                dhcp_start(&nif);
                since = ticks;
            }
        } else
            since = 0;
    }
    sys_check_timeouts();
    dns_retry();
}
int net_present(void) {
    return present;
}
int net_ready(void) {
    return started && dhcp_supplied_address(&nif);
}
int net_link(void) {
    return present && (use_rge ? rge_link() : (R(8) & 2) != 0);
}
static void ipstr(const ip4_addr_t *a, char *o) {
    ksnprintf(o, 16, "%d.%d.%d.%d", ip4_addr1(a), ip4_addr2(a), ip4_addr3(a), ip4_addr4(a));
}
const char *net_status(void) {
    static char b[48];
    if (!present)
        return TR("keine Netzwerkkarte", "no network card");
    if (!net_link())
        return TR("kein Kabel", "no cable");
    if (!net_ready())
        return TR("warte auf DHCP", "waiting for DHCP");
    char s[16];
    ipstr(netif_ip4_addr(&nif), s);
    ksnprintf(b, 48, "%s", s);
    return b;
}
void net_info(char *o, int n, int line) {
    o[0] = 0;
    char a[16];
    switch (line) {
        case 0:
            ksnprintf(o, n, "Status:  %s", net_status());
            break;
        case 1:
            if (present)
                ksnprintf(o, n, "MAC:     %02x:%02x:%02x:%02x:%02x:%02x", mac[0], mac[1], mac[2],
                          mac[3], mac[4], mac[5]);
            break;
        case 2:
            if (net_ready()) {
                ipstr(netif_ip4_addr(&nif), a);
                ksnprintf(o, n, TR("Adresse: %s", "Address: %s"), a);
            }
            break;
        case 3:
            if (net_ready()) {
                ipstr(netif_ip4_netmask(&nif), a);
                ksnprintf(o, n, TR("Maske:   %s", "Mask:    %s"), a);
            }
            break;
        case 4:
            if (net_ready()) {
                ipstr(netif_ip4_gw(&nif), a);
                ksnprintf(o, n, "Router:  %s", a);
            }
            break;
        case 5:
            if (net_ready()) {
                const ip_addr_t *d = dns_getserver(0);
                ipstr(d, a);
                ksnprintf(o, n, "DNS:     %s", a);
            }
            break;
    }
}
/* Waiting that Esc can cancel */
int net_aborted, net_bg;
static int esc(void) {
    key_t k;
    if (net_bg) {
        if (key_down(1)) {
            net_aborted = 1;
            return 1;
        }
        return 0;
    }
    while (key_poll(&k))
        if (k.key == K_ESC) {
            net_aborted = 1;
            return 1;
        }
    return 0;
}
/* Name lookup without waiting, for programs: start, then ask until there is an answer.
 * A first question often fails although the name exists: the router or the resolver behind it
 * does not know the name yet and answers "server failure" or nothing while it asks around; a
 * moment later it has the answer. So a failed lookup is asked again twice, a second apart, before
 * a program hears "not found". Each of the NCON connections (one per program) has its own
 * lookup. */
typedef struct {
    volatile int st;
    ip_addr_t ip;
    int gen, my, tries;
    u64 again; /* tick of the next try, 0: none */
    char name[256];
} dnsq_t;
static dnsq_t dq[NCON];
static void dns_cb2(const char *n, const ip_addr_t *a, void *x) {
    int s = (int)((long)x >> 24), g = (int)((long)x & 0xFFFFFF);
    if (s < 0 || s >= NCON || g != (dq[s].gen & 0xFFFFFF))
        return; /* an old, cancelled question */
    dnsq_t *q = &dq[s];
    if (a) {
        q->ip = *a;
        q->st = 1;
    } else if (q->tries < 2) {
        q->tries++;
        q->again = ticks + 100;
    } else
        q->st = -1;
}
static void *dns_arg(int s) {
    return (void *)((long)s << 24 | (dq[s].gen & 0xFFFFFF));
}
static void dns_retry(void) {
    for (int s = 0; s < NCON; s++) {
        dnsq_t *q = &dq[s];
        if (!q->again || ticks < q->again || !q->my)
            continue;
        q->again = 0;
        err_t e = dns_gethostbyname(q->name, &q->ip, dns_cb2, dns_arg(s));
        if (e == ERR_OK)
            q->st = 1;
        else if (e != ERR_INPROGRESS)
            q->st = -1;
    }
}
int dns_start(int s, const char *name) {
    if (!net_ready())
        return -3;
    dnsq_t *q = &dq[s];
    q->gen++;
    q->my = 1;
    q->st = 0;
    q->tries = 0;
    q->again = 0;
    size_t l = strlen(name);
    if (l >= sizeof q->name) {
        q->st = -1; /* otherwise dns_poll would say "still running" for ever */
        return -1;
    }
    memcpy(q->name, name, l + 1);
    err_t e = dns_gethostbyname(name, &q->ip, dns_cb2, dns_arg(s));
    if (e == ERR_OK)
        q->st = 1;
    else if (e != ERR_INPROGRESS)
        q->st = -1;
    return 0;
}
int dns_poll(int s, u32 *ip) {
    dnsq_t *q = &dq[s];
    if (!q->my)
        return -1;
    if (q->st == 1)
        *ip = ip4_addr_get_u32(&q->ip);
    return q->st;
}
void dns_cancel(int s) {
    dq[s].gen++;
    dq[s].my = 0;
    dq[s].again = 0;
}
static struct raw_pcb *pp;
static volatile int got;
static u16 wseq;
static u8 rttl;
static u8_t ping_rx(void *a, struct raw_pcb *pc, struct pbuf *p, const ip_addr_t *f) {
    u8 b[28];
    if (pbuf_copy_partial(p, b, 28, 0) < 28)
        return 0;
    struct ip_hdr *h = (void *)b;
    int hl = IPH_HL(h) * 4;
    struct icmp_echo_hdr e;
    if (pbuf_copy_partial(p, &e, sizeof e, hl) < sizeof e)
        return 0;
    if (e.type == ICMP_ER && e.id == 0x5649 && lwip_ntohs(e.seqno) == wseq) {
        got = 1;
        rttl = IPH_TTL(h);
        pbuf_free(p);
        return 1;
    }
    return 0;
}
int net_ping(u32 ip, u16 seq, int *ms, int *ttl) {
    if (!net_ready())
        return -3;
    if (!pp) {
        pp = raw_new(IP_PROTO_ICMP);
        if (!pp)
            return -1;
        raw_recv(pp, ping_rx, 0);
        raw_bind(pp, IP_ADDR_ANY);
    }
    struct pbuf *p = pbuf_alloc(PBUF_IP, sizeof(struct icmp_echo_hdr) + 32, PBUF_RAM);
    if (!p)
        return -1;
    struct icmp_echo_hdr *e = p->payload;
    e->type = ICMP_ECHO;
    e->code = 0;
    e->chksum = 0;
    e->id = 0x5649;
    e->seqno = lwip_htons(seq);
    memset(e + 1, 'V', 32);
    e->chksum = inet_chksum(e, p->len);
    wseq = seq;
    got = 0;
    ip_addr_t d;
    ip4_addr_set_u32(&d, ip);
    u64 t0 = ticks;
    err_t r = raw_sendto(pp, p, &d);
    pbuf_free(p);
    if (r != ERR_OK)
        return -1;
    u64 end = t0 + 200;
    while (!got && ticks < end) {
        idle();
        if (esc())
            return -2;
    }
    if (!got)
        return 1;
    *ms = (int)(ticks - t0) * 10;
    *ttl = rttl;
    return 0;
}

/* TCP client for programs, without waiting: the program asks again until there is something.
 * Receiving goes through a ring buffer. Up to NCON connections at the same time, one per program
 * (so the radio of XZN and the browser can both be online). */
#define RXS (256 * 1024)
typedef struct {
    struct tcp_pcb *tp;
    u8 *rx;
    volatile int rh, rt, conn, fin, terr;
} tcon_t;
static tcon_t tc[NCON];
static int rcount(tcon_t *c) {
    return (c->rh - c->rt + RXS) % RXS;
}
static err_t t_recv(void *a, struct tcp_pcb *p, struct pbuf *b, err_t e) {
    tcon_t *c = a;
    if (!c) { /* already given up */
        if (b)
            pbuf_free(b);
        return ERR_OK;
    }
    if (!b) {
        c->fin = 1;
        return ERR_OK;
    }
    if (rcount(c) + b->tot_len >= RXS - 1)
        return ERR_MEM;
    for (struct pbuf *q = b; q; q = q->next) {
        u8 *d = q->payload;
        for (int i = 0; i < q->len; i++) {
            c->rx[c->rh] = d[i];
            c->rh = (c->rh + 1) % RXS;
        }
    }
    pbuf_free(b);
    return ERR_OK;
}
static err_t t_conn(void *a, struct tcp_pcb *p, err_t e) {
    tcon_t *c = a;
    if (c)
        c->conn = 1;
    return ERR_OK;
}
static void t_err(void *a, err_t e) {
    tcon_t *c = a;
    if (!c)
        return;
    c->tp = 0;
    c->terr = 1;
    c->fin = 1;
}
static err_t t_sent(void *a, struct tcp_pcb *p, u16_t l) {
    return ERR_OK;
}
/* Connecting without waiting: tcp_state tells when it is done */
int tcp_start(int s, u32 ip, u16 port) {
    tcon_t *c = &tc[s];
    tcp_end(s);
    if (!net_ready())
        return -3;
    if (!c->rx)
        c->rx = kmalloc(RXS);
    if (!c->rx)
        return -1;
    c->rh = c->rt = 0;
    c->conn = 0;
    c->fin = 0;
    c->terr = 0;
    c->tp = tcp_new();
    if (!c->tp)
        return -1;
    tcp_arg(c->tp, c);
    tcp_recv(c->tp, t_recv);
    tcp_err(c->tp, t_err);
    tcp_sent(c->tp, t_sent);
    ip_addr_t d;
    ip4_addr_set_u32(&d, ip);
    if (tcp_connect(c->tp, &d, port, t_conn) != ERR_OK) {
        tcp_end(s);
        return -1;
    }
    return 0;
}
int tcp_state(int s) {
    tcon_t *c = &tc[s];
    if (c->terr && !rcount(c))
        return -1;
    return c->conn ? 1 : c->terr ? -1 : 0;
}
int tcp_send_nb(int s, const void *b, size_t n) {
    tcon_t *c = &tc[s];
    if (!c->tp || c->terr)
        return -1;
    if (!c->conn)
        return 0;
    int room = tcp_sndbuf(c->tp);
    if (room <= 0)
        return 0;
    int k = (size_t)room < n ? room : (int)n;
    if (tcp_write(c->tp, b, k, TCP_WRITE_FLAG_COPY) != ERR_OK)
        return 0;
    tcp_output(c->tp);
    return k;
}
/* > 0 bytes, 0 closed by the other side, -2 nothing yet, -1 error */
int tcp_recv_nb(int s, void *b, size_t n) {
    tcon_t *c = &tc[s];
    if (!rcount(c)) {
        if (c->fin)
            return c->terr ? -1 : 0;
        if (!c->tp)
            return -1;
        return -2;
    }
    u8 *d = b;
    size_t k = 0;
    while (k < n && rcount(c)) {
        d[k++] = c->rx[c->rt];
        c->rt = (c->rt + 1) % RXS;
    }
    /* tcp_recved takes at most 65535 at a time (u16): 65536 would announce 0 bytes, the
     * window would shrink for good and the connection stall */
    for (size_t r = k; c->tp && r;) {
        u16_t m = r > 0xFFFF ? 0xFFFF : (u16_t)r;
        tcp_recved(c->tp, m);
        r -= m;
    }
    return (int)k;
}
void tcp_end(int s) {
    tcon_t *c = &tc[s];
    if (c->tp) {
        tcp_arg(c->tp, 0);
        tcp_recv(c->tp, 0);
        tcp_err(c->tp, 0);
        tcp_sent(c->tp, 0);
        if (tcp_close(c->tp) != ERR_OK)
            tcp_abort(c->tp);
        c->tp = 0;
    }
    /* what was not read stays with this connection: the next program must not get it */
    c->rh = c->rt = 0;
    c->fin = 1;
}
