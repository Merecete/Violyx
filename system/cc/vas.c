/* vas: the assembler of Violyx, see vas.h. Two passes over all files: the first one finds the size
 * of every instruction and so the place of every label, the second one writes the bytes with the
 * symbols resolved. The size of an instruction never depends on the value of a symbol (symbols
 * always take 32 bits), so both passes agree. */
#include "vas.h"
#include <stdlib.h>
#include <string.h>

typedef uint8_t u8;
typedef int64_t i64;
typedef uint64_t u64;

/* ---------- small helpers ---------- */
typedef struct {
    u8 *p;
    size_t n, cap;
} buf;
static int bput(buf *b, const void *d, size_t n) {
    if (b->n + n > b->cap) {
        size_t c = b->cap ? b->cap * 2 : 4096;
        while (c < b->n + n)
            c *= 2;
        u8 *q = realloc(b->p, c);
        if (!q)
            return -1;
        b->p = q;
        b->cap = c;
    }
    if (d)
        memcpy(b->p + b->n, d, n);
    else
        memset(b->p + b->n, 0, n);
    b->n += n;
    return 0;
}
static int is_id(int c) {
    c &= 255; /* UTF-8 bytes belong to names too (C allows Unicode identifiers) */
    return c >= 0x80 || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' ||
           c == '.' || c == '$' || c == '@';
}
static int is_sp(int c) {
    return c == ' ' || c == '\t' || c == '\r';
}

/* ---------- symbols ---------- */
/* the sections; .rodata and .vxboot of their own only in a kernel (vas_opts.kernel), else
 * .rodata goes with .data */
enum { S_TEXT, S_DATA, S_BSS, S_RODATA, S_VXB, NSEC };
typedef struct sym {
    char *name;
    int file;    /* -1: global */
    int sec;     /* -1 undefined */
    u64 val;     /* offset in its section */
    u64 csize;   /* .comm */
    int calign;
    int globl;   /* this (file) declared it .globl */
    int loc;     /* declared .local in its file */
    struct sym *next;
} sym;
#define HSZ 8192
typedef struct {
    sym *h[HSZ];
    int file, pass, line, sec, listing, kernel;
    const vas_opts *opts;
    const char *fname;
    buf s[NSEC];
    u64 bss;
    u64 base[NSEC];
    char *err;
    buf list;
    int nlab[10], deflab[10]; /* numeric labels 0:-9: of this file */
    int pe;                   /* PE: the places of 64-bit addresses (offsets from the image base) */
    uint32_t *rel;
    int nrel, crel;
} as_t;
static unsigned hash(const char *s, int f) {
    unsigned h = 2166136261u ^ (unsigned)f;
    while (*s)
        h = (h ^ (u8)*s++) * 16777619u;
    return h % HSZ;
}
static sym *sfind(as_t *a, const char *n, int f) {
    for (sym *s = a->h[hash(n, f)]; s; s = s->next)
        if (s->file == f && !strcmp(s->name, n))
            return s;
    return 0;
}
static sym *sadd(as_t *a, const char *n, int f) {
    sym *s = sfind(a, n, f);
    if (s)
        return s;
    s = calloc(1, sizeof *s);
    if (!s)
        return 0;
    size_t l = strlen(n);
    s->name = malloc(l + 1);
    if (!s->name)
        return 0;
    memcpy(s->name, n, l + 1);
    s->file = f;
    s->sec = -1;
    unsigned h = hash(n, f);
    s->next = a->h[h];
    a->h[h] = s;
    return s;
}
/* A name as seen from the current file: its own one first, then the global one */
static sym *slook(as_t *a, const char *n) {
    sym *s = sfind(a, n, a->file);
    if (s && s->sec >= 0)
        return s;
    sym *g = sfind(a, n, -1);
    if (g)
        return g;
    return s;
}

static void fail(as_t *a, const char *m, const char *x) {
    if (a->err[0])
        return;
    /* "file:line: message x" */
    char *o = a->err;
    size_t k = 0, max = 255;
    for (const char *p = a->fname; *p && k < max; p++)
        o[k++] = *p;
    if (k < max)
        o[k++] = ':';
    char d[12];
    int dn = 0, l = a->line;
    do
        d[dn++] = (char)('0' + l % 10);
    while ((l /= 10) && dn < 11);
    while (dn && k < max)
        o[k++] = d[--dn];
    for (const char *p = ": "; *p && k < max; p++)
        o[k++] = *p;
    for (const char *p = m; *p && k < max; p++)
        o[k++] = *p;
    if (x) {
        if (k < max)
            o[k++] = ' ';
        for (const char *p = x; *p && k < max; p++)
            o[k++] = *p;
    }
    o[k] = 0;
}

/* ---------- expressions: a number, or a symbol plus or minus a number ---------- */
typedef struct {
    i64 v;
    sym *s;
    int has; /* something was read */
} expr;
/* PE: a 64-bit address at offset off of the current section, for the base relocations */
static void pe_rel(as_t *a, size_t off) {
    if (!a->pe || a->pass != 2 || a->listing)
        return;
    if (a->nrel == a->crel) {
        int n = a->crel ? a->crel * 2 : 1024;
        uint32_t *r = realloc(a->rel, sizeof *r * (size_t)n);
        if (!r) {
            fail(a, "out of memory", 0);
            return;
        }
        a->rel = r;
        a->crel = n;
    }
    a->rel[a->nrel++] = (uint32_t)(a->base[a->sec] + off - a->opts->base);
}
static const char *skipsp(const char *p) {
    while (is_sp(*p))
        p++;
    return p;
}
static const char *number(const char *p, i64 *v, int *ok) {
    u64 x = 0;
    *ok = 0;
    if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) {
        p += 2;
        for (;; p++) {
            int c = *p, d;
            if (c >= '0' && c <= '9')
                d = c - '0';
            else if (c >= 'a' && c <= 'f')
                d = c - 'a' + 10;
            else if (c >= 'A' && c <= 'F')
                d = c - 'A' + 10;
            else
                break;
            x = x * 16 + (u64)d;
            *ok = 1;
        }
    } else
        for (; *p >= '0' && *p <= '9'; p++) {
            x = x * 10 + (u64)(*p - '0');
            *ok = 1;
        }
    *v = (i64)x;
    return p;
}
/* name of a numeric label: "1b" / "1f" */
static void numlab(as_t *a, int d, int fwd, char *o) {
    int k = a->nlab[d] + (fwd ? 1 : 0);
    o[0] = '#';
    o[1] = (char)('0' + d);
    o[2] = '#';
    int i = 3;
    char t[12];
    int tn = 0;
    do
        t[tn++] = (char)('0' + k % 10);
    while ((k /= 10) && tn < 11);
    while (tn)
        o[i++] = t[--tn];
    o[i] = 0;
}
static const char *parse_expr(as_t *a, const char *p, expr *e) {
    e->v = 0;
    e->s = 0;
    e->has = 0;
    int sign = 1;
    p = skipsp(p);
    for (;;) {
        p = skipsp(p);
        if (*p == '-') {
            sign = -sign;
            p++;
            continue;
        }
        if (*p == '+') {
            p++;
            continue;
        }
        if (*p >= '0' && *p <= '9') {
            /* 1b / 1f */
            if (p[1] == 'b' || p[1] == 'f') {
                if (!is_id(p[2])) {
                    char n[24];
                    numlab(a, p[0] - '0', p[1] == 'f', n);
                    if (e->s)
                        fail(a, "two symbols in one expression", 0);
                    e->s = sadd(a, n, a->file);
                    e->has = 1;
                    p += 2;
                    goto next;
                }
            }
            i64 v;
            int ok;
            p = number(p, &v, &ok);
            e->v += sign * v;
            e->has = 1;
        } else if (is_id(*p) && *p != '$') {
            char n[256];
            int k = 0;
            while (is_id(*p) && k < 255) {
                if (*p == '@') { /* @PLT and the like: the plain symbol is meant */
                    if (!strncmp(p, "@PLT", 4))
                        p += 4;
                    else {
                        fail(a, "unsupported relocation", p);
                        return p;
                    }
                    break;
                }
                n[k++] = *p++;
            }
            n[k] = 0;
            if (sign < 0)
                fail(a, "negative symbol", n);
            if (e->s)
                fail(a, "two symbols in one expression", n);
            sym *s = slook(a, n);
            if (!s)
                s = sadd(a, n, a->file);
            e->s = s;
            e->has = 1;
        } else
            break;
    next:
        sign = 1;
        p = skipsp(p);
        if (*p != '+' && *p != '-')
            break;
    }
    return p;
}
static u64 eval(as_t *a, expr *e) {
    if (!e->s)
        return (u64)e->v;
    sym *s = e->s;
    if (s->sec < 0 || s->sec >= NSEC) {
        /* a symbol of the file may be global after all */
        if (s->file >= 0) {
            sym *g = sfind(a, s->name, -1);
            if (g && g->sec >= 0 && g->sec < NSEC)
                s = g;
        }
    }
    if (s->sec < 0 || s->sec >= NSEC) {
        if (a->pass == 2 && !a->listing)
            fail(a, "undefined symbol", s->name);
        return 0;
    }
    if (a->listing)
        return 0;
    return a->base[s->sec] + s->val + (u64)e->v;
}

/* ---------- registers and operands ---------- */
enum { R_GPR = 1, R_XMM, R_ST, R_RIP, R_SEG, R_CR };
typedef struct {
    const char *n;
    u8 cls, num, size, flg; /* flg 1: needs REX (spl..dil), 2: high byte (ah..bh) */
} regd;
static const regd regs[] = {
    {"rax", 1, 0, 8, 0},   {"rcx", 1, 1, 8, 0},   {"rdx", 1, 2, 8, 0},   {"rbx", 1, 3, 8, 0},
    {"rsp", 1, 4, 8, 0},   {"rbp", 1, 5, 8, 0},   {"rsi", 1, 6, 8, 0},   {"rdi", 1, 7, 8, 0},
    {"r8", 1, 8, 8, 0},    {"r9", 1, 9, 8, 0},    {"r10", 1, 10, 8, 0},  {"r11", 1, 11, 8, 0},
    {"r12", 1, 12, 8, 0},  {"r13", 1, 13, 8, 0},  {"r14", 1, 14, 8, 0},  {"r15", 1, 15, 8, 0},
    {"eax", 1, 0, 4, 0},   {"ecx", 1, 1, 4, 0},   {"edx", 1, 2, 4, 0},   {"ebx", 1, 3, 4, 0},
    {"esp", 1, 4, 4, 0},   {"ebp", 1, 5, 4, 0},   {"esi", 1, 6, 4, 0},   {"edi", 1, 7, 4, 0},
    {"r8d", 1, 8, 4, 0},   {"r9d", 1, 9, 4, 0},   {"r10d", 1, 10, 4, 0}, {"r11d", 1, 11, 4, 0},
    {"r12d", 1, 12, 4, 0}, {"r13d", 1, 13, 4, 0}, {"r14d", 1, 14, 4, 0}, {"r15d", 1, 15, 4, 0},
    {"ax", 1, 0, 2, 0},    {"cx", 1, 1, 2, 0},    {"dx", 1, 2, 2, 0},    {"bx", 1, 3, 2, 0},
    {"sp", 1, 4, 2, 0},    {"bp", 1, 5, 2, 0},    {"si", 1, 6, 2, 0},    {"di", 1, 7, 2, 0},
    {"r8w", 1, 8, 2, 0},   {"r9w", 1, 9, 2, 0},   {"r10w", 1, 10, 2, 0}, {"r11w", 1, 11, 2, 0},
    {"r12w", 1, 12, 2, 0}, {"r13w", 1, 13, 2, 0}, {"r14w", 1, 14, 2, 0}, {"r15w", 1, 15, 2, 0},
    {"al", 1, 0, 1, 0},    {"cl", 1, 1, 1, 0},    {"dl", 1, 2, 1, 0},    {"bl", 1, 3, 1, 0},
    {"spl", 1, 4, 1, 1},   {"bpl", 1, 5, 1, 1},   {"sil", 1, 6, 1, 1},   {"dil", 1, 7, 1, 1},
    {"ah", 1, 4, 1, 2},    {"ch", 1, 5, 1, 2},    {"dh", 1, 6, 1, 2},    {"bh", 1, 7, 1, 2},
    {"r8b", 1, 8, 1, 0},   {"r9b", 1, 9, 1, 0},   {"r10b", 1, 10, 1, 0}, {"r11b", 1, 11, 1, 0},
    {"r12b", 1, 12, 1, 0}, {"r13b", 1, 13, 1, 0}, {"r14b", 1, 14, 1, 0}, {"r15b", 1, 15, 1, 0},
    {"r8l", 1, 8, 1, 0},   {"r9l", 1, 9, 1, 0},   {"r10l", 1, 10, 1, 0}, {"r11l", 1, 11, 1, 0},
    {"r12l", 1, 12, 1, 0}, {"r13l", 1, 13, 1, 0}, {"r14l", 1, 14, 1, 0}, {"r15l", 1, 15, 1, 0},
    {"rip", 4, 0, 8, 0},   {"fs", 5, 4, 2, 0},    {"gs", 5, 5, 2, 0},    {"st", 3, 0, 10, 0},
    {"es", 5, 0, 2, 0},    {"cs", 5, 1, 2, 0},    {"ss", 5, 2, 2, 0},    {"ds", 5, 3, 2, 0},
    {"cr0", 6, 0, 8, 0},   {"cr2", 6, 2, 8, 0},   {"cr3", 6, 3, 8, 0},   {"cr4", 6, 4, 8, 0},
    {"cr8", 6, 8, 8, 0},
};
enum { O_NONE, O_REG, O_IMM, O_MEM, O_EXP };
typedef struct {
    int k;
    int cls, num, size, flg; /* O_REG */
    expr e;                  /* O_IMM, O_EXP, displacement of O_MEM */
    int base, idx, scale;    /* O_MEM: -1 none, base -2: rip */
    int ind;                 /* '*' */
    int seg;
} opnd;
static const char *parse_reg(as_t *a, const char *p, opnd *o) {
    char n[8];
    int k = 0;
    p++; /* % */
    while ((*p >= 'a' && *p <= 'z') || (*p >= '0' && *p <= '9')) {
        if (k < 7)
            n[k++] = *p;
        p++;
    }
    n[k] = 0;
    o->k = O_REG;
    if (!strncmp(n, "xmm", 3) && k > 3) {
        int v = 0;
        for (int i = 3; i < k; i++)
            v = v * 10 + n[i] - '0';
        if (v > 15)
            fail(a, "bad register", n);
        o->cls = R_XMM;
        o->num = v;
        o->size = 16;
        return p;
    }
    for (size_t i = 0; i < sizeof regs / sizeof *regs; i++)
        if (!strcmp(regs[i].n, n)) {
            o->cls = regs[i].cls;
            o->num = regs[i].num;
            o->size = regs[i].size;
            o->flg = regs[i].flg;
            if (o->cls == R_ST) { /* %st or %st(i) */
                p = skipsp(p);
                if (*p == '(') {
                    p = skipsp(p + 1);
                    o->num = *p - '0';
                    while (*p && *p != ')')
                        p++;
                    if (*p)
                        p++;
                }
            }
            return p;
        }
    fail(a, "unknown register", n);
    return p;
}
static const char *parse_opnd(as_t *a, const char *p, opnd *o) {
    memset(o, 0, sizeof *o);
    o->base = o->idx = -1;
    o->scale = 1;
    p = skipsp(p);
    if (*p == '*') {
        o->ind = 1;
        p = skipsp(p + 1);
    }
    if (*p == '$') {
        o->k = O_IMM;
        return parse_expr(a, p + 1, &o->e);
    }
    if (*p == '%') {
        const char *q = parse_reg(a, p, o);
        if (o->cls == R_SEG && *q == ':') { /* %fs:... */
            o->seg = o->num;
            p = q + 1;
            o->cls = 0;
        } else
            return q;
    }
    p = parse_expr(a, p, &o->e);
    p = skipsp(p);
    if (*p != '(') {
        o->k = O_EXP;
        if (o->seg)
            o->k = O_MEM;
        return p;
    }
    o->k = O_MEM;
    p = skipsp(p + 1);
    if (*p == '%') {
        opnd r;
        memset(&r, 0, sizeof r);
        p = parse_reg(a, p, &r);
        if (r.cls == R_RIP)
            o->base = -2;
        else if (r.cls == R_GPR && r.size == 8)
            o->base = r.num;
        else
            fail(a, "bad base register", 0);
        p = skipsp(p);
    }
    if (*p == ',') {
        p = skipsp(p + 1);
        if (*p == '%') {
            opnd r;
            memset(&r, 0, sizeof r);
            p = parse_reg(a, p, &r);
            if (r.cls != R_GPR || r.size != 8 || r.num == 4)
                fail(a, "bad index register", 0);
            o->idx = r.num;
            p = skipsp(p);
        }
        if (*p == ',') {
            i64 v;
            int ok;
            p = number(skipsp(p + 1), &v, &ok);
            if (v != 1 && v != 2 && v != 4 && v != 8)
                fail(a, "bad scale", 0);
            o->scale = (int)v;
            p = skipsp(p);
        }
    }
    if (*p != ')')
        fail(a, "expected )", 0);
    else
        p++;
    return p;
}

/* ---------- encoding ---------- */
typedef struct {
    u8 pfx[4];
    int npfx;
    int w;     /* REX.W */
    int rex;   /* REX needed anyway (spl..dil) */
    int hi8;   /* ah..bh used: no REX allowed */
    u8 op[3];
    int nop;
    int reg;   /* ModRM reg field, -1: no ModRM */
    opnd *rm;  /* r/m operand (register or memory) */
    int rmnum; /* r/m as register number when rm == 0 and reg >= 0 */
    int isz;   /* immediate size */
    expr imm;
    int rel;   /* rel32 to imm expression */
    int rel8;
    int oreg;  /* register in the low bits of the opcode (+r), -1 none */
} enc;
static void enc_init(enc *e) {
    memset(e, 0, sizeof *e);
    e->reg = -1;
    e->rmnum = -1;
    e->oreg = -1;
}
static void use_reg(enc *e, opnd *o) {
    if (o && o->k == O_REG && o->cls == R_GPR && o->size == 1) {
        if (o->flg & 1)
            e->rex = 1;
        if (o->flg & 2)
            e->hi8 = 1;
    }
}
static void emit(as_t *a, enc *e) {
    u8 b[32];
    int n = 0;
    for (int i = 0; i < e->npfx; i++)
        b[n++] = e->pfx[i];
    int R = e->reg >= 0 ? (e->reg >> 3) & 1 : 0, X = 0, B = 0;
    opnd *m = e->rm;
    if (m && m->k == O_REG)
        B = (m->num >> 3) & 1;
    else if (m && m->k == O_MEM) {
        if (m->base >= 0)
            B = (m->base >> 3) & 1;
        if (m->idx >= 0)
            X = (m->idx >> 3) & 1;
    } else if (e->rmnum >= 0)
        B = (e->rmnum >> 3) & 1;
    if (e->oreg >= 0)
        B = (e->oreg >> 3) & 1;
    if (e->w || R || X || B || e->rex) {
        if (e->hi8)
            fail(a, "ah/bh/ch/dh cannot be used here", 0);
        b[n++] = (u8)(0x40 | e->w << 3 | R << 2 | X << 1 | B);
    }
    for (int i = 0; i < e->nop; i++)
        b[n++] = e->op[i];
    if (e->oreg >= 0)
        b[n - 1] = (u8)(b[n - 1] + (e->oreg & 7));
    int ripat = -1;
    expr disp = {0, 0, 0};
    if (e->reg >= 0) {
        int r = e->reg & 7;
        if (m && m->k == O_REG)
            b[n++] = (u8)(0xC0 | r << 3 | (m->num & 7));
        else if (!m)
            b[n++] = (u8)(0xC0 | r << 3 | (e->rmnum & 7));
        else { /* memory */
            disp = m->e;
            int sym_ = disp.s != 0;
            i64 dv = disp.v;
            if (m->base == -2) { /* rip */
                b[n++] = (u8)(0x00 | r << 3 | 5);
                ripat = n;
                n += 4;
            } else if (m->base < 0) { /* absolute or index only */
                b[n++] = (u8)(0x00 | r << 3 | 4);
                int ss = m->scale == 8 ? 3 : m->scale == 4 ? 2 : m->scale == 2 ? 1 : 0;
                b[n++] = (u8)(ss << 6 | (m->idx >= 0 ? (m->idx & 7) : 4) << 3 | 5);
                u64 v = eval(a, &disp);
                if (a->pass == 2 && !a->listing && (i64)v != (int32_t)v)
                    fail(a, "address does not fit 32 bits", 0);
                if (a->pe && disp.s)
                    fail(a, "a 32-bit address cannot be moved (UEFI program)", 0);
                memcpy(b + n, &v, 4);
                n += 4;
            } else {
                int base = m->base & 7, mod;
                if (sym_)
                    mod = 2;
                else if (dv == 0 && base != 5)
                    mod = 0;
                else if (dv >= -128 && dv <= 127)
                    mod = 1;
                else
                    mod = 2;
                if (m->idx >= 0 || base == 4) {
                    int ss = m->scale == 8 ? 3 : m->scale == 4 ? 2 : m->scale == 2 ? 1 : 0;
                    b[n++] = (u8)(mod << 6 | r << 3 | 4);
                    b[n++] = (u8)(ss << 6 | (m->idx >= 0 ? (m->idx & 7) : 4) << 3 | base);
                } else
                    b[n++] = (u8)(mod << 6 | r << 3 | base);
                if (mod == 1)
                    b[n++] = (u8)dv;
                else if (mod == 2) {
                    u64 v = sym_ ? eval(a, &disp) : (u64)dv;
                    if (sym_ && a->pass == 2 && !a->listing && (i64)v != (int32_t)v)
                        fail(a, "address does not fit 32 bits", 0);
                    if (a->pe && sym_)
                        fail(a, "a 32-bit address cannot be moved (UEFI program)", 0);
                    memcpy(b + n, &v, 4);
                    n += 4;
                }
            }
        }
    }
    int immat = n;
    if (e->rel8)
        n += 1;
    else if (e->rel)
        n += 4;
    else if (e->isz) {
        u64 v = eval(a, &e->imm);
        if (a->pe && e->imm.s) {
            if (e->isz == 8)
                pe_rel(a, a->s[a->sec].n + (size_t)n);
            else
                fail(a, "a 32-bit address cannot be moved (UEFI program)", 0);
        }
        memcpy(b + n, &v, (size_t)e->isz);
        n += e->isz;
    }
    u64 here = a->base[a->sec] + a->s[a->sec].n, end = here + (u64)n;
    if (ripat >= 0) {
        i64 d = a->listing ? (disp.s ? 0 : disp.v) : (i64)(eval(a, &disp) - end);
        if (a->pass == 2 && !a->listing && d != (int32_t)d)
            fail(a, "target too far", 0);
        int32_t d32 = (int32_t)d;
        memcpy(b + ripat, &d32, 4);
    }
    if (e->rel || e->rel8) {
        i64 d = a->listing ? 0 : (i64)(eval(a, &e->imm) - end);
        if (e->rel8) {
            if (a->pass == 2 && (d < -128 || d > 127))
                fail(a, "short jump too far", 0);
            b[immat] = (u8)d;
        } else {
            int32_t d32 = (int32_t)d;
            memcpy(b + immat, &d32, 4);
        }
    }
    if (a->sec == S_BSS) {
        fail(a, "code in .bss", 0);
        return;
    }
    bput(&a->s[a->sec], b, (size_t)n);
}

/* ---------- instructions ---------- */
static int suffix_size(char c) {
    return c == 'b' ? 1 : c == 'w' ? 2 : c == 'l' ? 4 : c == 'q' ? 8 : 0;
}
static int opsize(opnd *o, int n, int suf) {
    for (int i = 0; i < n; i++)
        if (o[i].k == O_REG && o[i].cls == R_GPR)
            return o[i].size;
    return suf;
}
static void size_pfx(enc *e, int sz) {
    if (sz == 2)
        e->pfx[e->npfx++] = 0x66;
    if (sz == 8)
        e->w = 1;
}
static int fits8(expr *x) {
    return !x->s && x->v >= -128 && x->v <= 127;
}
static int fits32(expr *x) {
    return !x->s && x->v >= INT32_MIN && x->v <= INT32_MAX;
}
static const char *const ccs[] = {"o",  "no", "b", "ae", "e",  "ne", "be", "a",  "s",  "ns",
                                   "p",  "np", "l", "ge", "le", "g",  "c",  "nae", "nb", "nc",
                                   "z",  "nz", "na", "nbe", "pe", "po", "nge", "nl", "ng", "nle"};
static const u8 ccv[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15,
                         2, 2, 3, 3, 4, 5, 6, 7, 10, 11, 12, 13, 14, 15};
static int cond(const char *s) {
    for (size_t i = 0; i < sizeof ccs / sizeof *ccs; i++)
        if (!strcmp(ccs[i], s))
            return ccv[i];
    return -1;
}
/* ModRM with a register operand (reg field) and an r/m operand */
static void rm_reg(enc *e, int reg, opnd *rm) {
    e->reg = reg;
    e->rm = rm;
}
static int is_r(opnd *o) {
    return o->k == O_REG && o->cls == R_GPR;
}
static int is_x(opnd *o) {
    return o->k == O_REG && o->cls == R_XMM;
}
static int is_m(opnd *o) {
    return o->k == O_MEM;
}
static int is_rm(opnd *o) {
    return is_r(o) || is_m(o);
}
#define OP1(x) (e.op[0] = (x), e.nop = 1)
#define OP2(x, y) (e.op[0] = (x), e.op[1] = (y), e.nop = 2)
#define OP3(x, y, z) (e.op[0] = (x), e.op[1] = (y), e.op[2] = (z), e.nop = 3)

static void bad(as_t *a, const char *m) {
    fail(a, "unsupported instruction or operands:", m);
}
static void sse(as_t *a, enc *e, u8 pfx, u8 op, opnd *src, opnd *dst) {
    if (pfx)
        e->pfx[e->npfx++] = pfx;
    e->op[0] = 0x0F;
    e->op[1] = op;
    e->nop = 2;
    rm_reg(e, dst->num, src);
    emit(a, e);
}

/* system instructions: in/out, descriptor tables, control and segment registers, fxsave, rdrand.
 * What the kernel and its inline assembly need; 1 when it was one of them. */
static int sysinstr(as_t *a, enc *pe, const char *mn, opnd *o, int n) {
    enc e = *pe;
    /* in and out: the port a number or %dx */
    int isin = !strncmp(mn, "in", 2) && (!mn[2] || ((mn[2] == 'b' || mn[2] == 'w' || mn[2] == 'l') && !mn[3]));
    int isout = !strncmp(mn, "out", 3) && (!mn[3] || ((mn[3] == 'b' || mn[3] == 'w' || mn[3] == 'l') && !mn[4]));
    if ((isin || isout) && n == 2) {
        opnd *port = isin ? &o[0] : &o[1], *acc = isin ? &o[1] : &o[0];
        if (!is_r(acc) || acc->num != 0 || acc->size == 8 || acc->flg) {
            bad(a, mn);
            return 1;
        }
        if (acc->size == 2)
            e.pfx[e.npfx++] = 0x66;
        int w = acc->size != 1;
        if (port->k == O_IMM) {
            if (port->e.s || port->e.v < 0 || port->e.v > 255) {
                fail(a, "port number above 255: use %dx", 0);
                return 1;
            }
            OP1((u8)((isin ? 0xE4 : 0xE6) + w));
            e.isz = 1;
            e.imm = port->e;
        } else if (is_r(port) && port->num == 2 && port->size == 2)
            OP1((u8)((isin ? 0xEC : 0xEE) + w));
        else {
            bad(a, mn);
            return 1;
        }
        emit(a, &e);
        return 1;
    }
    /* lgdt lidt sgdt sidt invlpg: memory */
    static const struct {
        const char *n;
        u8 op2, r;
    } t01[] = {{"lgdt", 0x01, 2}, {"lgdtq", 0x01, 2}, {"lidt", 0x01, 3}, {"lidtq", 0x01, 3},
               {"sgdt", 0x01, 0}, {"sgdtq", 0x01, 0}, {"sidt", 0x01, 1}, {"sidtq", 0x01, 1},
               {"invlpg", 0x01, 7}, {"fxsave", 0xAE, 0}, {"fxrstor", 0xAE, 1},
               {"fxsave64", 0xAE, 0}, {"fxrstor64", 0xAE, 1}, {"fxsaveq", 0xAE, 0},
               {"fxrstorq", 0xAE, 1}};
    for (size_t i = 0; i < sizeof t01 / sizeof *t01; i++)
        if (!strcmp(mn, t01[i].n)) {
            if (n != 1 || !is_m(&o[0])) {
                bad(a, mn);
                return 1;
            }
            if (t01[i].op2 == 0xAE && (strstr(mn, "64") || mn[strlen(mn) - 1] == 'q'))
                e.w = 1;
            OP2(0x0F, t01[i].op2);
            rm_reg(&e, t01[i].r, &o[0]);
            emit(a, &e);
            return 1;
        }
    /* ltr lldt: a 16-bit register or memory */
    if ((!strcmp(mn, "ltr") || !strcmp(mn, "lldt") || !strcmp(mn, "ltrw") || !strcmp(mn, "lldtw")) && n == 1 &&
        is_rm(&o[0])) {
        OP2(0x0F, 0x00);
        rm_reg(&e, mn[1] == 't' ? 3 : 2, &o[0]);
        emit(a, &e);
        return 1;
    }
    /* rdrand rdseed: a register */
    if ((!strncmp(mn, "rdrand", 6) || !strncmp(mn, "rdseed", 6)) && n == 1 && is_r(&o[0]) &&
        o[0].size >= 2) {
        size_pfx(&e, o[0].size);
        OP2(0x0F, 0xC7);
        rm_reg(&e, mn[2] == 'r' ? 6 : 7, &o[0]);
        emit(a, &e);
        return 1;
    }
    /* mov to and from the control and segment registers */
    if (!strncmp(mn, "mov", 3) && (!mn[3] || ((mn[3] == 'q' || mn[3] == 'l' || mn[3] == 'w') && !mn[4])) && n == 2) {
        if (o[0].k == O_REG && o[0].cls == R_CR && is_r(&o[1]) && o[1].size == 8) {
            OP2(0x0F, 0x20);
            rm_reg(&e, o[0].num, &o[1]);
            emit(a, &e);
            return 1;
        }
        if (o[1].k == O_REG && o[1].cls == R_CR && is_r(&o[0]) && o[0].size == 8) {
            OP2(0x0F, 0x22);
            rm_reg(&e, o[1].num, &o[0]);
            emit(a, &e);
            return 1;
        }
        if (o[1].k == O_REG && o[1].cls == R_SEG && is_rm(&o[0])) {
            OP1(0x8E);
            rm_reg(&e, o[1].num, &o[0]);
            emit(a, &e);
            return 1;
        }
        if (o[0].k == O_REG && o[0].cls == R_SEG && is_rm(&o[1])) {
            if (is_r(&o[1]) && o[1].size == 8)
                e.w = 1;
            OP1(0x8C);
            rm_reg(&e, o[0].num, &o[1]);
            emit(a, &e);
            return 1;
        }
    }
    return 0;
}

static void instr(as_t *a, const char *mn, opnd *o, int n) {
    enc e;
    enc_init(&e);
    int L = (int)strlen(mn);
    char last = L ? mn[L - 1] : 0;
    /* prefixes written as their own word */
    if (!strcmp(mn, "lock") || !strcmp(mn, "rep") || !strcmp(mn, "repe") || !strcmp(mn, "repz") ||
        !strcmp(mn, "repne") || !strcmp(mn, "repnz")) {
        u8 p = mn[0] == 'l' ? 0xF0 : (mn[3] == 'n') ? 0xF2 : 0xF3;
        bput(&a->s[a->sec], &p, 1);
        return;
    }
    for (int i = 0; i < n; i++) {
        use_reg(&e, &o[i]);
        if (o[i].seg) {
            if (o[i].seg == 4 && is_m(&o[i]) && !o[i].e.s && o[i].base == -1) {
                /* only mov %fs:N, %reg */
            }
        }
    }
    /* a bare number or symbol is a memory operand at that address (movq %rax, 0), except as the
     * target of a jump or call */
    if (mn[0] != 'j' && strncmp(mn, "call", 4) && strncmp(mn, "loop", 4))
        for (int i = 0; i < n; i++)
            if (o[i].k == O_EXP) {
                o[i].k = O_MEM;
                o[i].base = o[i].idx = -1;
            }
    if (sysinstr(a, &e, mn, o, n))
        return;
    /* simple ones without operands */
    struct {
        const char *n;
        u8 b[3];
        int len;
    } simple[] = {{"ret", {0xC3}, 1},         {"retq", {0xC3}, 1},      {"leave", {0xC9}, 1},
                  {"leaveq", {0xC9}, 1},      {"cdq", {0x99}, 1},       {"cltd", {0x99}, 1},
                  {"cqo", {0x48, 0x99}, 2},   {"cqto", {0x48, 0x99}, 2}, {"cltq", {0x48, 0x98}, 2},
                  {"cdqe", {0x48, 0x98}, 2},  {"cwtl", {0x98}, 1},      {"nop", {0x90}, 1},
                  {"hlt", {0xF4}, 1},         {"ud2", {0x0F, 0x0B}, 2}, {"syscall", {0x0F, 0x05}, 2},
                  {"pause", {0xF3, 0x90}, 2}, {"stosb", {0xAA}, 1},     {"stosq", {0x48, 0xAB}, 2},
                  {"stosl", {0xAB}, 1},       {"movsb", {0xA4}, 1},     {"movsq", {0x48, 0xA5}, 2},
                  {"movsl", {0xA5}, 1},       {"cmpsb", {0xA6}, 1},     {"scasb", {0xAE}, 1},
                  {"faddp", {0xDE, 0xC1}, 2}, {"fmulp", {0xDE, 0xC9}, 2}, {"fsubrp", {0xDE, 0xE9}, 2},
                  {"fsubp", {0xDE, 0xE1}, 2}, {"fdivrp", {0xDE, 0xF9}, 2}, {"fdivp", {0xDE, 0xF1}, 2},
                  {"fchs", {0xD9, 0xE0}, 2},  {"fabs", {0xD9, 0xE1}, 2}, {"fldz", {0xD9, 0xEE}, 2},
                  {"fld1", {0xD9, 0xE8}, 2},  {"fcomip", {0xDF, 0xF1}, 2}, {"fucomip", {0xDF, 0xE9}, 2},
                  {"fcomp", {0xD8, 0xD9}, 2}, {"fxch", {0xD9, 0xC9}, 2}, {"fsqrt", {0xD9, 0xFA}, 2},
                  {"fninit", {0xDB, 0xE3}, 2}, {"fwait", {0x9B}, 1},    {"data16", {0x66}, 1},
                  {"rex64", {0x48}, 1},       {"fprem", {0xD9, 0xF8}, 2}, {"frndint", {0xD9, 0xFC}, 2},
                  {"fsin", {0xD9, 0xFE}, 2},  {"fcos", {0xD9, 0xFF}, 2}, {"fpatan", {0xD9, 0xF3}, 2},
                  {"fyl2x", {0xD9, 0xF1}, 2}, {"f2xm1", {0xD9, 0xF0}, 2}, {"fscale", {0xD9, 0xFD}, 2},
                  {"fldl2e", {0xD9, 0xEA}, 2}, {"fldln2", {0xD9, 0xED}, 2}, {"fptan", {0xD9, 0xF2}, 2},
                  {"fstp", {0xDD, 0xD9}, 2},
                  /* system instructions */
                  {"cli", {0xFA}, 1},         {"sti", {0xFB}, 1},       {"cld", {0xFC}, 1},
                  {"std", {0xFD}, 1},         {"cpuid", {0x0F, 0xA2}, 2}, {"rdtsc", {0x0F, 0x31}, 2},
                  {"rdtscp", {0x0F, 0x01, 0xF9}, 3}, {"rdmsr", {0x0F, 0x32}, 2}, {"wrmsr", {0x0F, 0x30}, 2},
                  {"mfence", {0x0F, 0xAE, 0xF0}, 3}, {"lfence", {0x0F, 0xAE, 0xE8}, 3},
                  {"sfence", {0x0F, 0xAE, 0xF8}, 3}, {"stac", {0x0F, 0x01, 0xCB}, 3},
                  {"clac", {0x0F, 0x01, 0xCA}, 3}, {"pushfq", {0x9C}, 1},   {"popfq", {0x9D}, 1},
                  {"pushf", {0x9C}, 1},       {"popf", {0x9D}, 1},      {"iretq", {0x48, 0xCF}, 2},
                  {"lretq", {0x48, 0xCB}, 2}, {"int3", {0xCC}, 1},      {"swapgs", {0x0F, 0x01, 0xF8}, 3},
                  {"wbinvd", {0x0F, 0x09}, 2}, {"xgetbv", {0x0F, 0x01, 0xD0}, 3}, {"clts", {0x0F, 0x06}, 2}};
    if (n == 0) {
        if (!strcmp(mn, "data16") || !strcmp(mn, "rex64")) {
            fail(a, "unsupported instruction (thread-local storage)", mn);
            return;
        }
        for (size_t i = 0; i < sizeof simple / sizeof *simple; i++)
            if (!strcmp(simple[i].n, mn)) {
                bput(&a->s[a->sec], simple[i].b, (size_t)simple[i].len);
                return;
            }
    }
    /* x87 with %st(i) */
    if (n >= 1 && o[0].k == O_REG && o[0].cls == R_ST) {
        int i = o[0].num & 7;
        u8 b[2] = {0, 0};
        if (!strcmp(mn, "fstp"))
            b[0] = 0xDD, b[1] = (u8)(0xD8 + i);
        else if (!strcmp(mn, "fld"))
            b[0] = 0xD9, b[1] = (u8)(0xC0 + i);
        else if (!strcmp(mn, "fxch"))
            b[0] = 0xD9, b[1] = (u8)(0xC8 + i);
        else if (!strcmp(mn, "fcomip") || !strcmp(mn, "fcomip"))
            b[0] = 0xDF, b[1] = (u8)(0xF0 + i);
        else if (!strcmp(mn, "fucomip"))
            b[0] = 0xDF, b[1] = (u8)(0xE8 + i);
        else if (!strcmp(mn, "fucomi"))
            b[0] = 0xDB, b[1] = (u8)(0xE8 + i);
        else if (n == 2 && o[1].k == O_REG && o[1].cls == R_ST && (o[1].num & 7) == 0 &&
                 (!strcmp(mn, "fadd") || !strcmp(mn, "fsub") || !strcmp(mn, "fmul") ||
                  !strcmp(mn, "fdiv"))) /* fxxx %st(i), %st */
            b[0] = 0xD8, b[1] = (u8)((mn[1] == 'a'   ? 0xC0
                                      : mn[1] == 's' ? 0xE0
                                      : mn[1] == 'm' ? 0xC8
                                                     : 0xF0) +
                                     i);
        else if (!strcmp(mn, "faddp"))
            b[0] = 0xDE, b[1] = (u8)(0xC0 + (n > 1 ? o[1].num & 7 : i));
        else if (!strcmp(mn, "fmulp"))
            b[0] = 0xDE, b[1] = (u8)(0xC8 + (n > 1 ? o[1].num & 7 : i));
        else {
            bad(a, mn);
            return;
        }
        bput(&a->s[a->sec], b, 2);
        return;
    }
    /* x87 with memory */
    struct {
        const char *n;
        u8 op, r;
    } fm[] = {{"fldt", 0xDB, 5},   {"fstpt", 0xDB, 7},  {"flds", 0xD9, 0},   {"fldl", 0xDD, 0},
              {"fstps", 0xD9, 3},  {"fstpl", 0xDD, 3},  {"fsts", 0xD9, 2},   {"fstl", 0xDD, 2},
              {"fildl", 0xDB, 0},  {"fildll", 0xDF, 5}, {"fildq", 0xDF, 5},  {"filds", 0xDF, 0},
              {"fistps", 0xDF, 3}, {"fistpl", 0xDB, 3}, {"fistpq", 0xDF, 7}, {"fistpll", 0xDF, 7},
              {"fnstcw", 0xD9, 7}, {"fldcw", 0xD9, 5},  {"fisttpl", 0xDB, 1}, {"fisttpq", 0xDD, 1},
              {"fadds", 0xD8, 0},  {"faddl", 0xDC, 0},  {"fmuls", 0xD8, 1},  {"fmull", 0xDC, 1}};
    if (n == 1 && is_m(&o[0]))
        for (size_t i = 0; i < sizeof fm / sizeof *fm; i++)
            if (!strcmp(fm[i].n, mn)) {
                OP1(fm[i].op);
                rm_reg(&e, fm[i].r, &o[0]);
                emit(a, &e);
                return;
            }
    /* SSE */
    struct {
        const char *n;
        u8 pfx, op;
    } ss[] = {{"addsd", 0xF2, 0x58},    {"subsd", 0xF2, 0x5C},   {"mulsd", 0xF2, 0x59},
              {"divsd", 0xF2, 0x5E},    {"addss", 0xF3, 0x58},   {"subss", 0xF3, 0x5C},
              {"mulss", 0xF3, 0x59},    {"divss", 0xF3, 0x5E},   {"sqrtsd", 0xF2, 0x51},
              {"sqrtss", 0xF3, 0x51},   {"minsd", 0xF2, 0x5D},   {"maxsd", 0xF2, 0x5F},
              {"minss", 0xF3, 0x5D},    {"maxss", 0xF3, 0x5F},   {"ucomisd", 0x66, 0x2E},
              {"ucomiss", 0, 0x2E},     {"comisd", 0x66, 0x2F},  {"comiss", 0, 0x2F},
              {"xorpd", 0x66, 0x57},    {"xorps", 0, 0x57},      {"andpd", 0x66, 0x54},
              {"andps", 0, 0x54},       {"orpd", 0x66, 0x56},    {"orps", 0, 0x56},
              {"andnpd", 0x66, 0x55},   {"cvtss2sd", 0xF3, 0x5A}, {"cvtsd2ss", 0xF2, 0x5A},
              {"pxor", 0x66, 0xEF},     {"movapd", 0x66, 0x28},  {"movaps", 0, 0x28},
              {"unpcklps", 0, 0x14},    {"unpcklpd", 0x66, 0x14}};
    if (n == 2 && is_x(&o[1]) && (is_x(&o[0]) || is_m(&o[0])))
        for (size_t i = 0; i < sizeof ss / sizeof *ss; i++)
            if (!strcmp(ss[i].n, mn)) {
                sse(a, &e, ss[i].pfx, ss[i].op, &o[0], &o[1]);
                return;
            }
    /* movaps / movapd / movups / movupd from a register into memory (a variadic function saves xmm0-7 so) */
    if ((!strcmp(mn, "movaps") || !strcmp(mn, "movapd") || !strcmp(mn, "movups") ||
         !strcmp(mn, "movupd")) && n == 2) {
        u8 p = mn[5] == 'd' ? 0x66 : 0;
        u8 op = mn[3] == 'a' ? 0x28 : 0x10;
        if (is_x(&o[1]) && (is_x(&o[0]) || is_m(&o[0])))
            sse(a, &e, p, op, &o[0], &o[1]);
        else if (is_x(&o[0]) && is_m(&o[1]))
            sse(a, &e, p, (u8)(op + 1), &o[1], &o[0]);
        else
            bad(a, mn);
        return;
    }
    if ((!strcmp(mn, "movsd") || !strcmp(mn, "movss")) && n == 2) {
        u8 p = mn[4] == 'd' ? 0xF2 : 0xF3;
        if (is_x(&o[1]) && (is_x(&o[0]) || is_m(&o[0])))
            sse(a, &e, p, 0x10, &o[0], &o[1]);
        else if (is_x(&o[0]) && is_m(&o[1]))
            sse(a, &e, p, 0x11, &o[1], &o[0]);
        else
            bad(a, mn);
        return;
    }
    if ((!strcmp(mn, "movq") || !strcmp(mn, "movd")) && n == 2 && (is_x(&o[0]) || is_x(&o[1]))) {
        int q = mn[3] == 'q';
        if (is_x(&o[1]) && is_r(&o[0])) { /* gpr -> xmm */
            e.pfx[e.npfx++] = 0x66;
            e.w = q;
            OP2(0x0F, 0x6E);
            rm_reg(&e, o[1].num, &o[0]);
        } else if (is_x(&o[0]) && is_r(&o[1])) { /* xmm -> gpr */
            e.pfx[e.npfx++] = 0x66;
            e.w = q;
            OP2(0x0F, 0x7E);
            rm_reg(&e, o[0].num, &o[1]);
        } else if (q && is_x(&o[1])) { /* mem/xmm -> xmm */
            e.pfx[e.npfx++] = 0xF3;
            OP2(0x0F, 0x7E);
            rm_reg(&e, o[1].num, &o[0]);
        } else if (q && is_x(&o[0]) && is_m(&o[1])) {
            e.pfx[e.npfx++] = 0x66;
            OP2(0x0F, 0xD6);
            rm_reg(&e, o[0].num, &o[1]);
        } else if (!q && is_x(&o[1]) && is_m(&o[0])) {
            e.pfx[e.npfx++] = 0x66;
            OP2(0x0F, 0x6E);
            rm_reg(&e, o[1].num, &o[0]);
        } else if (!q && is_x(&o[0]) && is_m(&o[1])) {
            e.pfx[e.npfx++] = 0x66;
            OP2(0x0F, 0x7E);
            rm_reg(&e, o[0].num, &o[1]);
        } else {
            bad(a, mn);
            return;
        }
        emit(a, &e);
        return;
    }
    /* cvtsi2sd[lq] / cvtsi2ss[lq], cvttsd2si[lq] / cvttss2si[lq], cvtsd2si / cvtss2si */
    if (!strncmp(mn, "cvtsi2s", 7) && n == 2 && is_x(&o[1])) {
        u8 p = mn[7] == 'd' ? 0xF2 : 0xF3;
        int sz = mn[8] ? suffix_size(mn[8]) : opsize(o, 1, 4);
        e.pfx[e.npfx++] = p;
        e.w = sz == 8;
        OP2(0x0F, 0x2A);
        rm_reg(&e, o[1].num, &o[0]);
        emit(a, &e);
        return;
    }
    if ((!strncmp(mn, "cvtts", 5) || !strncmp(mn, "cvts", 4)) && n == 2 && is_r(&o[1]) &&
        (strstr(mn, "2si"))) {
        int t = mn[3] == 't';
        const char *q = mn + (t ? 5 : 4); /* "d2si.." or "s2si.." */
        u8 p = q[0] == 'd' ? 0xF2 : 0xF3;
        e.pfx[e.npfx++] = p;
        e.w = o[1].size == 8;
        OP2(0x0F, t ? 0x2C : 0x2D);
        rm_reg(&e, o[1].num, &o[0]);
        emit(a, &e);
        return;
    }
    /* jumps and calls */
    if (!strcmp(mn, "jmp") || !strcmp(mn, "call") || !strcmp(mn, "callq") || !strcmp(mn, "jmpq")) {
        int call = mn[0] == 'c';
        if (n == 1 && o[0].ind) {
            OP1(0xFF);
            if (o[0].k == O_REG)
                rm_reg(&e, call ? 2 : 4, &o[0]);
            else
                rm_reg(&e, call ? 2 : 4, &o[0]);
            emit(a, &e);
            return;
        }
        if (n == 1 && o[0].k == O_EXP) {
            OP1(call ? 0xE8 : 0xE9);
            e.rel = 1;
            e.imm = o[0].e;
            emit(a, &e);
            return;
        }
        bad(a, mn);
        return;
    }
    if (mn[0] == 'j' && n == 1 && o[0].k == O_EXP) {
        int c = cond(mn + 1);
        if (c >= 0) {
            OP2(0x0F, (u8)(0x80 + c));
            e.rel = 1;
            e.imm = o[0].e;
            emit(a, &e);
            return;
        }
    }
    if (!strncmp(mn, "set", 3) && n == 1 && is_rm(&o[0])) {
        int c = cond(mn + 3);
        if (c >= 0) {
            OP2(0x0F, (u8)(0x90 + c));
            rm_reg(&e, 0, &o[0]);
            emit(a, &e);
            return;
        }
    }
    if (!strncmp(mn, "cmov", 4) && n == 2 && is_r(&o[1])) {
        char t[8];
        strncpy(t, mn + 4, 7);
        t[7] = 0;
        int c = cond(t);
        int sz = o[1].size;
        if (c < 0 && strlen(t) > 1) { /* cmovel etc. */
            t[strlen(t) - 1] = 0;
            c = cond(t);
        }
        if (c >= 0) {
            size_pfx(&e, sz);
            OP2(0x0F, (u8)(0x40 + c));
            rm_reg(&e, o[1].num, &o[0]);
            emit(a, &e);
            return;
        }
    }
    if (!strcmp(mn, "int") && n == 1 && o[0].k == O_IMM) {
        u8 b[2] = {0xCD, (u8)o[0].e.v};
        bput(&a->s[a->sec], b, 2);
        return;
    }
    if ((!strcmp(mn, "push") || !strcmp(mn, "pushq") || !strcmp(mn, "pop") || !strcmp(mn, "popq")) &&
        n == 1) {
        int push = mn[1] == 'u';
        if (is_r(&o[0]) && o[0].size == 8) {
            OP1(push ? 0x50 : 0x58);
            e.oreg = o[0].num;
            emit(a, &e);
            return;
        }
        if (push && o[0].k == O_IMM) {
            if (fits8(&o[0].e)) {
                OP1(0x6A);
                e.isz = 1;
            } else {
                OP1(0x68);
                e.isz = 4;
            }
            e.imm = o[0].e;
            emit(a, &e);
            return;
        }
        if (is_m(&o[0])) {
            OP1(push ? 0xFF : 0x8F);
            rm_reg(&e, push ? 6 : 0, &o[0]);
            emit(a, &e);
            return;
        }
        bad(a, mn);
        return;
    }
    /* movsx / movzx families: movsbl movsbw movsbq movswl movswq movslq movsxd movzbl movzbw
     * movzbq movzwl movzwq movzb movzx movsx */
    if (n == 2 && is_r(&o[1]) && (!strncmp(mn, "movs", 4) || !strncmp(mn, "movz", 4)) &&
        strcmp(mn, "movsd") && strcmp(mn, "movss") && strcmp(mn, "movsb") && strcmp(mn, "movsq") &&
        strcmp(mn, "movsl")) {
        int z = mn[3] == 'z';
        const char *t = mn + 4;
        int from = 0, to = o[1].size;
        if (!strcmp(t, "xd") || !strcmp(t, "lq"))
            from = 4;
        else if (t[0] == 'x' || t[0] == 0) /* movzx / movsx: size from the source */
            from = is_r(&o[0]) ? o[0].size : 0;
        else {
            from = suffix_size(t[0]);
            if (t[1])
                to = suffix_size(t[1]);
        }
        if (!from || (is_r(&o[0]) && o[0].size != from)) {
            bad(a, mn);
            return;
        }
        if (to != o[1].size) {
            bad(a, mn);
            return;
        }
        size_pfx(&e, to);
        if (from == 4) {
            if (z) { /* movzlq = mov 32 bit */
                bad(a, mn);
                return;
            }
            OP1(0x63);
        } else
            OP2(0x0F, (u8)((z ? 0xB6 : 0xBE) + (from == 2)));
        rm_reg(&e, o[1].num, &o[0]);
        emit(a, &e);
        return;
    }
    /* the rest: integer instructions with an optional size suffix */
    char base_[16];
    strncpy(base_, mn, 15);
    base_[15] = 0;
    int suf = 0;
    static const char *const known[] = {
        "mov", "add", "or",  "adc", "sbb", "and", "sub", "xor",  "cmp",  "test", "lea", "inc",
        "dec", "neg", "not", "mul", "imul", "div", "idiv", "shl", "sal", "shr",  "sar", "rol",
        "ror", "xchg", "cmpxchg", "bswap", "movabs", "xadd", "bt",  "bsr", "bsf", "movnti"};
    int found = 0;
    for (size_t i = 0; i < sizeof known / sizeof *known && !found; i++)
        if (!strcmp(base_, known[i]))
            found = 1;
    if (!found && L > 1 && suffix_size(last)) {
        base_[L - 1] = 0;
        for (size_t i = 0; i < sizeof known / sizeof *known && !found; i++)
            if (!strcmp(base_, known[i]))
                found = 1;
        if (found)
            suf = suffix_size(last);
        else
            strncpy(base_, mn, 15);
    }
    if (!found) {
        bad(a, mn);
        return;
    }
    int sz = opsize(o, n, suf);
    if (!strcmp(base_, "lea") || !strcmp(base_, "bswap"))
        sz = opsize(o + n - 1, 1, suf);
    if (!sz) {
        fail(a, "size unknown, a suffix (b, w, l, q) is needed:", mn);
        return;
    }
    static const char *const alu[] = {"add", "or", "adc", "sbb", "and", "sub", "xor", "cmp"};
    for (int k = 0; k < 8; k++)
        if (!strcmp(base_, alu[k])) {
            if (n != 2)
                break;
            size_pfx(&e, sz);
            if (o[0].k == O_IMM && !o[0].e.s && sz < 8) /* $0xfffffff0 on 32 bits is -16 */
                o[0].e.v = sz == 4 ? (int32_t)o[0].e.v : sz == 2 ? (int16_t)o[0].e.v : (int8_t)o[0].e.v;
            if (o[0].k == O_IMM && is_r(&o[1]) && o[1].num == 0 &&
                (sz == 1 || !fits8(&o[0].e))) { /* short form with al/ax/eax/rax */
                OP1((u8)(k * 8 + (sz == 1 ? 4 : 5)));
                e.isz = sz == 1 ? 1 : sz == 2 ? 2 : 4;
                e.imm = o[0].e;
                if (sz == 8 && !o[0].e.s && !fits32(&o[0].e)) {
                    fail(a, "immediate does not fit 32 bits", 0);
                    return;
                }
            } else if (o[0].k == O_IMM && is_rm(&o[1])) {
                if (sz == 1) {
                    OP1(0x80);
                    e.isz = 1;
                } else if (fits8(&o[0].e)) {
                    OP1(0x83);
                    e.isz = 1;
                } else {
                    OP1(0x81);
                    e.isz = sz == 2 ? 2 : 4;
                }
                if (sz == 8 && !o[0].e.s && !fits32(&o[0].e)) {
                    fail(a, "immediate does not fit 32 bits", 0);
                    return;
                }
                e.imm = o[0].e;
                rm_reg(&e, k, &o[1]);
            } else if (is_r(&o[0]) && is_rm(&o[1])) {
                OP1((u8)(k * 8 + (sz == 1 ? 0 : 1)));
                rm_reg(&e, o[0].num, &o[1]);
            } else if (is_m(&o[0]) && is_r(&o[1])) {
                OP1((u8)(k * 8 + (sz == 1 ? 2 : 3)));
                rm_reg(&e, o[1].num, &o[0]);
            } else
                break;
            emit(a, &e);
            return;
        }
    if (!strcmp(base_, "test") && n == 2) {
        size_pfx(&e, sz);
        if (o[0].k == O_IMM && is_r(&o[1]) && o[1].num == 0) {
            OP1(sz == 1 ? 0xA8 : 0xA9);
            e.isz = sz == 1 ? 1 : sz == 2 ? 2 : 4;
            e.imm = o[0].e;
        } else if (o[0].k == O_IMM && is_rm(&o[1])) {
            OP1(sz == 1 ? 0xF6 : 0xF7);
            e.isz = sz == 1 ? 1 : sz == 2 ? 2 : 4;
            e.imm = o[0].e;
            rm_reg(&e, 0, &o[1]);
        } else if (is_r(&o[0]) && is_rm(&o[1])) {
            OP1(sz == 1 ? 0x84 : 0x85);
            rm_reg(&e, o[0].num, &o[1]);
        } else if (is_m(&o[0]) && is_r(&o[1])) {
            OP1(sz == 1 ? 0x84 : 0x85);
            rm_reg(&e, o[1].num, &o[0]);
        } else {
            bad(a, mn);
            return;
        }
        emit(a, &e);
        return;
    }
    if ((!strcmp(base_, "mov") || !strcmp(base_, "movabs")) && n == 2) {
        if (o[0].seg || o[1].seg) {
            fail(a, "unsupported instruction (thread-local storage)", mn);
            return;
        }
        size_pfx(&e, sz);
        if (o[0].k == O_IMM && is_r(&o[1])) {
            if (sz == 8) {
                if (!o[0].e.s && fits32(&o[0].e) && base_[3] != 'a') {
                    OP1(0xC7);
                    e.isz = 4;
                    rm_reg(&e, 0, &o[1]);
                } else {
                    OP1(0xB8);
                    e.oreg = o[1].num;
                    e.isz = 8;
                }
            } else {
                OP1(sz == 1 ? 0xB0 : 0xB8);
                e.oreg = o[1].num;
                e.isz = sz;
            }
            e.imm = o[0].e;
        } else if (o[0].k == O_IMM && is_m(&o[1])) {
            OP1(sz == 1 ? 0xC6 : 0xC7);
            e.isz = sz == 1 ? 1 : sz == 2 ? 2 : 4;
            e.imm = o[0].e;
            rm_reg(&e, 0, &o[1]);
        } else if (is_r(&o[0]) && is_rm(&o[1])) {
            OP1(sz == 1 ? 0x88 : 0x89);
            rm_reg(&e, o[0].num, &o[1]);
        } else if (is_m(&o[0]) && is_r(&o[1])) {
            OP1(sz == 1 ? 0x8A : 0x8B);
            rm_reg(&e, o[1].num, &o[0]);
        } else {
            bad(a, mn);
            return;
        }
        emit(a, &e);
        return;
    }
    if (!strcmp(base_, "lea") && n == 2 && is_m(&o[0]) && is_r(&o[1])) {
        size_pfx(&e, o[1].size);
        OP1(0x8D);
        rm_reg(&e, o[1].num, &o[0]);
        emit(a, &e);
        return;
    }
    if (n == 1 && is_rm(&o[0])) {
        static const char *const un[] = {"inc", "dec", "not", "neg", "mul", "imul", "div", "idiv"};
        static const u8 unr[] = {0, 1, 2, 3, 4, 5, 6, 7};
        for (int k = 0; k < 8; k++)
            if (!strcmp(base_, un[k])) {
                size_pfx(&e, sz);
                OP1(k < 2 ? (sz == 1 ? 0xFE : 0xFF) : (sz == 1 ? 0xF6 : 0xF7));
                rm_reg(&e, unr[k], &o[0]);
                emit(a, &e);
                return;
            }
    }
    if (!strcmp(base_, "imul") && n >= 2 && is_r(&o[n - 1])) {
        size_pfx(&e, sz);
        if (n == 2 && is_rm(&o[0])) {
            OP2(0x0F, 0xAF);
            rm_reg(&e, o[1].num, &o[0]);
        } else if (n == 3 && o[0].k == O_IMM && is_rm(&o[1])) {
            if (fits8(&o[0].e)) {
                OP1(0x6B);
                e.isz = 1;
            } else {
                OP1(0x69);
                e.isz = sz == 2 ? 2 : 4;
            }
            e.imm = o[0].e;
            rm_reg(&e, o[2].num, &o[1]);
        } else if (n == 2 && o[0].k == O_IMM) { /* imul $n, %reg */
            if (fits8(&o[0].e)) {
                OP1(0x6B);
                e.isz = 1;
            } else {
                OP1(0x69);
                e.isz = sz == 2 ? 2 : 4;
            }
            e.imm = o[0].e;
            rm_reg(&e, o[1].num, &o[1]);
        } else {
            bad(a, mn);
            return;
        }
        emit(a, &e);
        return;
    }
    static const char *const sh[] = {"rol", "ror", "", "", "shl", "shr", "sal", "sar"};
    for (int k = 0; k < 8; k++)
        if (sh[k][0] && !strcmp(base_, sh[k])) {
            int r = k == 6 ? 4 : k;
            opnd *t = &o[n - 1];
            if (!is_rm(t))
                break;
            sz = is_r(t) ? t->size : suf; /* the count in %cl says nothing about the size */
            if (!sz) {
                fail(a, "size unknown, a suffix (b, w, l, q) is needed:", mn);
                return;
            }
            size_pfx(&e, sz);
            if (n == 1) {
                OP1(sz == 1 ? 0xD0 : 0xD1);
            } else if (o[0].k == O_IMM) {
                OP1(sz == 1 ? 0xC0 : 0xC1);
                e.isz = 1;
                e.imm = o[0].e;
            } else if (is_r(&o[0]) && o[0].num == 1 && o[0].size == 1) {
                OP1(sz == 1 ? 0xD2 : 0xD3);
            } else
                break;
            rm_reg(&e, r, t);
            emit(a, &e);
            return;
        }
    if ((!strcmp(base_, "xchg") || !strcmp(base_, "cmpxchg") || !strcmp(base_, "xadd")) && n == 2 &&
        is_r(&o[0]) && is_rm(&o[1])) {
        size_pfx(&e, sz);
        if (base_[0] == 'x' && base_[1] == 'c')
            OP1(sz == 1 ? 0x86 : 0x87);
        else if (base_[0] == 'x')
            OP2(0x0F, sz == 1 ? 0xC0 : 0xC1);
        else
            OP2(0x0F, sz == 1 ? 0xB0 : 0xB1);
        rm_reg(&e, o[0].num, &o[1]);
        emit(a, &e);
        return;
    }
    if ((!strcmp(base_, "bsr") || !strcmp(base_, "bsf")) && n == 2 && is_r(&o[1])) {
        size_pfx(&e, sz);
        OP2(0x0F, base_[2] == 'r' ? 0xBD : 0xBC);
        rm_reg(&e, o[1].num, &o[0]);
        emit(a, &e);
        return;
    }
    if (!strcmp(base_, "bswap") && n == 1 && is_r(&o[0]) && sz >= 4) {
        size_pfx(&e, sz);
        OP2(0x0F, 0xC8);
        e.oreg = o[0].num;
        emit(a, &e);
        return;
    }
    bad(a, mn);
}

/* ---------- directives ---------- */
static int setsec(as_t *a, const char *n) {
    if (!strncmp(n, ".text", 5))
        a->sec = S_TEXT;
    else if (!strncmp(n, ".rodata", 7))
        a->sec = a->kernel ? S_RODATA : S_DATA;
    else if (!strcmp(n, ".vxboot")) {
        if (!a->kernel) {
            fail(a, "the section .vxboot is only for the kernel", 0);
            return -1;
        }
        a->sec = S_VXB;
    } else if (!strncmp(n, ".data", 5))
        a->sec = S_DATA;
    else if (!strncmp(n, ".bss", 4))
        a->sec = S_BSS;
    else if (!strncmp(n, ".tdata", 6) || !strncmp(n, ".tbss", 5)) {
        fail(a, "thread-local variables are not supported", 0);
        return -1;
    } else if (!strncmp(n, ".note", 5) || !strncmp(n, ".comment", 8))
        a->sec = S_DATA; /* harmless */
    else {
        fail(a, "unknown section", n);
        return -1;
    }
    return 0;
}
static void data(as_t *a, const void *d, size_t n) {
    if (a->sec == S_BSS) {
        /* only zeros are allowed there */
        const u8 *p = d;
        for (size_t i = 0; p && i < n; i++)
            if (p[i])
                fail(a, "data in .bss", 0);
        a->bss += n;
        return;
    }
    bput(&a->s[a->sec], d, n);
}
static u64 pos(as_t *a) {
    return a->sec == S_BSS ? a->bss : a->s[a->sec].n;
}
static const char *string_lit(as_t *a, const char *p, int zero) {
    p = skipsp(p);
    if (*p != '"') {
        fail(a, "expected a string", 0);
        return p;
    }
    p++;
    while (*p && *p != '"') {
        u8 c = (u8)*p++;
        if (c == '\\') {
            c = (u8)*p++;
            switch (c) {
            case 'n': c = '\n'; break;
            case 't': c = '\t'; break;
            case 'r': c = '\r'; break;
            case 'b': c = '\b'; break;
            case 'f': c = '\f'; break;
            case 'v': c = '\v'; break;
            case 'a': c = 7; break;
            case '0': case '1': case '2': case '3': case '4': case '5': case '6': case '7': {
                int v = c - '0';
                for (int i = 0; i < 2 && *p >= '0' && *p <= '7'; i++)
                    v = v * 8 + (*p++ - '0');
                c = (u8)v;
                break;
            }
            case 'x': {
                int v = 0;
                while ((*p >= '0' && *p <= '9') || (*p >= 'a' && *p <= 'f') ||
                       (*p >= 'A' && *p <= 'F')) {
                    int d = *p <= '9' ? *p - '0' : (*p | 32) - 'a' + 10;
                    v = v * 16 + d;
                    p++;
                }
                c = (u8)v;
                break;
            }
            default: break;
            }
        }
        data(a, &c, 1);
    }
    if (*p == '"')
        p++;
    if (zero) {
        u8 z = 0;
        data(a, &z, 1);
    }
    return p;
}
static void directive(as_t *a, const char *d, const char *p) {
    char name[256];
    if (!strcmp(d, ".text") || !strcmp(d, ".data") || !strcmp(d, ".bss")) {
        setsec(a, d);
        return;
    }
    if (!strcmp(d, ".section")) {
        p = skipsp(p);
        int k = 0;
        while (*p && *p != ',' && !is_sp(*p) && k < 255)
            name[k++] = *p++;
        name[k] = 0;
        setsec(a, name);
        return;
    }
    if (!strcmp(d, ".file") || !strcmp(d, ".loc") || !strcmp(d, ".type") || !strcmp(d, ".size") ||
        !strcmp(d, ".ident") || !strcmp(d, ".local") || !strcmp(d, ".hidden") ||
        !strcmp(d, ".globl") || !strcmp(d, ".global") || !strcmp(d, ".weak") ||
        !strcmp(d, ".cfi_startproc") || !strcmp(d, ".cfi_endproc") || !strcmp(d, ".intel_syntax"))
        return; /* .globl was taken care of before the passes */
    if (!strcmp(d, ".align") || !strcmp(d, ".p2align") || !strcmp(d, ".balign")) {
        i64 v;
        int ok;
        number(skipsp(p), &v, &ok);
        if (d[1] == 'p')
            v = 1ll << (v & 31);
        if (v < 1 || v > 4096 || (v & (v - 1))) {
            fail(a, "bad alignment", 0);
            return;
        }
        while (pos(a) % (u64)v) {
            u8 f = a->sec == S_TEXT ? 0x90 : 0;
            data(a, &f, 1);
        }
        return;
    }
    if (!strcmp(d, ".zero") || !strcmp(d, ".skip") || !strcmp(d, ".space")) {
        i64 v;
        int ok;
        number(skipsp(p), &v, &ok);
        if (v < 0 || v > (1 << 28)) {
            fail(a, "bad size", 0);
            return;
        }
        if (a->sec == S_BSS)
            a->bss += (u64)v;
        else
            bput(&a->s[a->sec], 0, (size_t)v);
        return;
    }
    int sz = !strcmp(d, ".byte")                                              ? 1
             : !strcmp(d, ".short") || !strcmp(d, ".value") || !strcmp(d, ".word") ? 2
             : !strcmp(d, ".long") || !strcmp(d, ".int")                       ? 4
             : !strcmp(d, ".quad")                                            ? 8
                                                                              : 0;
    if (sz) {
        for (;;) {
            expr e;
            p = parse_expr(a, p, &e);
            if (!e.has) {
                fail(a, "expected a value", 0);
                return;
            }
            u64 v = eval(a, &e);
            if (e.s && sz != 8)
                fail(a, "a symbol needs 8 bytes (.quad)", 0);
            if (e.s && a->sec != S_BSS)
                pe_rel(a, a->s[a->sec].n);
            data(a, &v, (size_t)sz);
            p = skipsp(p);
            if (*p != ',')
                break;
            p++;
        }
        return;
    }
    if (!strcmp(d, ".incbin")) {
        /* .incbin "file"[, skip[, count]]: the bytes of a file, read by the caller */
        p = skipsp(p);
        if (*p != '"') {
            fail(a, ".incbin needs a file name in quotes", 0);
            return;
        }
        char fn[512];
        int k = 0;
        for (p++; *p && *p != '"' && k < 511; p++)
            fn[k++] = *p;
        fn[k] = 0;
        p = skipsp(*p == '"' ? p + 1 : p);
        i64 skip = 0, cnt = -1;
        int ok;
        if (*p == ',') {
            p = number(skipsp(p + 1), &skip, &ok);
            p = skipsp(p);
            if (*p == ',')
                number(skipsp(p + 1), &cnt, &ok);
        }
        unsigned char *fd = 0;
        size_t fl = 0;
        if (!a->opts->readfile || a->opts->readfile(fn, &fd, &fl, a->opts->ctx)) {
            fail(a, ".incbin: cannot read", fn);
            return;
        }
        if (skip < 0 || (size_t)skip > fl)
            skip = (i64)fl;
        size_t len = fl - (size_t)skip;
        if (cnt >= 0 && (size_t)cnt < len)
            len = (size_t)cnt;
        if (a->sec == S_BSS)
            fail(a, ".incbin in .bss", 0);
        else
            bput(&a->s[a->sec], fd + skip, len);
        if (a->opts->freefile)
            a->opts->freefile(fd, a->opts->ctx);
        return;
    }
    if (!strcmp(d, ".string") || !strcmp(d, ".asciz") || !strcmp(d, ".ascii")) {
        for (;;) {
            p = string_lit(a, p, d[3] != 'c' || d[5]);
            p = skipsp(p);
            if (*p != ',')
                break;
            p++;
        }
        return;
    }
    if (!strcmp(d, ".comm") || !strcmp(d, ".lcomm")) {
        p = skipsp(p);
        int k = 0;
        while (is_id(*p) && k < 255)
            name[k++] = *p++;
        name[k] = 0;
        p = skipsp(p);
        i64 size = 0, al = 1;
        int ok;
        if (*p == ',')
            p = number(skipsp(p + 1), &size, &ok);
        p = skipsp(p);
        if (*p == ',')
            number(skipsp(p + 1), &al, &ok);
        if (a->pass == 1) {
            sym *l = sfind(a, name, a->file);
            int g = d[1] == 'c' && !(l && l->loc);
            sym *s = sadd(a, name, g ? -1 : a->file);
            if (s && (u64)size > s->csize)
                s->csize = (u64)size;
            if (s && al > s->calign)
                s->calign = (int)al;
        }
        return;
    }
    fail(a, "unknown directive", d);
}

/* ---------- one line ---------- */
static void label(as_t *a, const char *n) {
    char t[24];
    if (n[0] >= '0' && n[0] <= '9' && !n[1]) { /* numeric label */
        int d = n[0] - '0';
        a->nlab[d]++;
        numlab(a, d, 0, t);
        n = t;
    }
    int f = a->file;
    sym *g = sfind(a, n, -1);
    if (g && g->globl == a->file + 1) /* declared .globl in this file */
        f = -1;
    if (a->pass == 1) {
        sym *s = sadd(a, n, f);
        if (!s) {
            fail(a, "out of memory", 0);
            return;
        }
        if (s->sec >= 0 && s->sec < NSEC) {
            fail(a, "symbol defined twice:", n);
            return;
        }
        s->sec = a->sec;
        s->val = pos(a);
    } else {
        sym *s = sfind(a, n, f);
        if (s && s->val != pos(a) && !a->err[0])
            fail(a, "internal: label moved", n);
    }
}
static void line(as_t *a, char *l) {
    /* comments */
    int q = 0;
    for (char *p = l; *p; p++) {
        if (*p == '"' && (p == l || p[-1] != '\\'))
            q = !q;
        if (!q && *p == '#') {
            *p = 0;
            break;
        }
        if (!q && p[0] == '/' && p[1] == '*') { /* C comments within the line */
            char *e = strstr(p + 2, "*/");
            if (!e) {
                *p = 0;
                break;
            }
            for (char *c = p; c < e + 2; c++)
                *c = ' ';
        }
    }
    char *p = (char *)skipsp(l);
    while (*p) {
        /* labels */
        char *s = p;
        while (is_id(*s))
            s++;
        if (s > p && *s == ':') {
            *s = 0;
            label(a, p);
            p = (char *)skipsp(s + 1);
            continue;
        }
        break;
    }
    if (!*p)
        return;
    char mn[32];
    int k = 0;
    while (*p && !is_sp(*p) && k < 31)
        mn[k++] = *p++;
    mn[k] = 0;
    p = (char *)skipsp(p);
    if (mn[0] == '.') {
        directive(a, mn, p);
        return;
    }
    /* "rep stosb", "lock cmpxchg ..." */
    if (!strcmp(mn, "rep") || !strcmp(mn, "lock") || !strcmp(mn, "repne") || !strcmp(mn, "repe") ||
        !strcmp(mn, "repz") || !strcmp(mn, "repnz")) {
        instr(a, mn, 0, 0);
        if (*p)
            line(a, p);
        return;
    }
    opnd o[3];
    int n = 0;
    while (*p && n < 3) {
        p = (char *)parse_opnd(a, p, &o[n++]);
        p = (char *)skipsp(p);
        if (*p == ',')
            p++;
        else
            break;
    }
    if (*skipsp(p)) {
        fail(a, "unexpected text", p);
        return;
    }
    instr(a, mn, o, n);
}
static void run_file(as_t *a, const vas_file *f) {
    const char *t = f->text;
    a->fname = f->name;
    a->line = 0;
    a->sec = S_TEXT;
    memset(a->nlab, 0, sizeof a->nlab);
    static char l[4096];
    while (*t && !a->err[0]) {
        a->line++;
        size_t start_text = a->s[a->sec].n;
        int start_sec = a->sec;
        int n = 0;
        while (*t && *t != '\n') {
            if (n < (int)sizeof l - 1)
                l[n++] = *t;
            t++;
        }
        if (*t)
            t++;
        l[n] = 0;
        /* several statements in one line, split at ; outside of strings */
        char *s = l;
        int q = 0;
        for (char *p = l;; p++) {
            if (*p == '"' && (p == l || p[-1] != '\\'))
                q = !q;
            if (*p == 0 || (*p == ';' && !q)) {
                int end = !*p;
                *p = 0;
                line(a, s);
                if (end)
                    break;
                s = p + 1;
            }
        }
        if (a->listing && a->pass == 2 && start_sec == a->sec && a->sec != S_BSS) {
            buf *b = &a->s[a->sec];
            if (b->n > start_text) {
                char h[16];
                for (const char *p = f->name; *p; p++)
                    bput(&a->list, p, 1);
                int ln = a->line, dn = 0;
                char d[12];
                do
                    d[dn++] = (char)('0' + ln % 10);
                while ((ln /= 10) && dn < 11);
                bput(&a->list, ":", 1);
                while (dn)
                    bput(&a->list, &d[--dn], 1);
                bput(&a->list, ":", 1);
                for (size_t i = start_text; i < b->n; i++) {
                    static const char hx[] = "0123456789abcdef";
                    h[0] = ' ';
                    h[1] = hx[b->p[i] >> 4];
                    h[2] = hx[b->p[i] & 15];
                    bput(&a->list, h, 3);
                }
                bput(&a->list, "\n", 1);
            }
        }
    }
}
/* .globl names: a pass before the others, so labels know they are global */
static void scan_globl(as_t *a, const vas_file *f, int fi) {
    const char *t = f->text;
    while (*t) {
        const char *s = t;
        while (*t && *t != '\n')
            t++;
        const char *p = skipsp(s);
        int loc = !strncmp(p, ".local", 6) && is_sp(p[6]);
        int glo = (!strncmp(p, ".globl", 6) && is_sp(p[6])) || (!strncmp(p, ".global", 7) && is_sp(p[7]));
        if (loc || glo) {
            p = skipsp(p + (loc ? 6 : p[6] == 'l' ? 7 : 6));
            for (;;) { /* one name or a list: .globl a, b, c */
                char n[256];
                int k = 0;
                while (is_id(*p) && k < 255)
                    n[k++] = *p++;
                n[k] = 0;
                if (!k)
                    break;
                sym *x = sadd(a, n, loc ? fi : -1);
                if (x && loc)
                    x->loc = 1;
                if (x && glo && !x->globl)
                    x->globl = fi + 1;
                p = skipsp(p);
                if (*p != ',')
                    break;
                p = skipsp(p + 1);
            }
        }
        if (*t)
            t++;
    }
}

/* ---------- leaving out what nothing uses ----------
 * Before assembling, every file is cut into pieces at its labels: a function with its jump
 * labels, a variable, a string. From the entry point on, each piece that is used marks the
 * pieces it names; the others are blanked out of the text, as a linker with --gc-sections
 * does with object files built with -ffunction-sections. Directives such as .text, .globl or
 * .comm stay. It errs on the side of keeping:
 * - code that does not end with ret or jmp keeps the piece after it (it runs on into it),
 * - data keeps the piece after it unless that one starts with an alignment of its own (a table
 *   in hand-written code may be read on past its label),
 * - a file with numeric labels (1: ... 1b) is kept whole,
 * - pieces in other sections (.vxboot) and text before the first label are always kept. */
typedef struct gref {
    int from;
    char *name;
} gref;
typedef struct gname {
    char *name;
    int file; /* -1 global */
    int chunk;
    struct gname *next;
} gname;
typedef struct {
    int file, sec, root, ends, aligned, live;
} gchunk;
typedef struct {
    gchunk *c;
    int nc, cc;
    gref *r;
    int nr, cr;
    gname *h[HSZ];
    char secs[32][40];
    int nsecs;
    int err;
} gc_t;
static void *grow(void *p, int *cap, int n, size_t sz, int *err) {
    if (n < *cap)
        return p;
    int nc = *cap ? *cap * 2 : 256;
    void *q = realloc(p, (size_t)nc * sz);
    if (!q) {
        *err = 1;
        return p;
    }
    *cap = nc;
    return q;
}
static char *gdup(const char *s, size_t n) {
    char *d = malloc(n + 1);
    if (d) {
        memcpy(d, s, n);
        d[n] = 0;
    }
    return d;
}
static gname *gfind(gc_t *g, const char *n, int f) {
    for (gname *x = g->h[hash(n, f)]; x; x = x->next)
        if (x->file == f && !strcmp(x->name, n))
            return x;
    return 0;
}
static void gput(gc_t *g, const char *n, int f, int chunk) {
    if (gfind(g, n, f))
        return;
    gname *x = calloc(1, sizeof *x);
    if (!x || !(x->name = gdup(n, strlen(n)))) {
        free(x);
        g->err = 1;
        return;
    }
    x->file = f;
    x->chunk = chunk;
    unsigned h = hash(n, f);
    x->next = g->h[h];
    g->h[h] = x;
}
static int gsec(gc_t *g, const char *n, size_t len) {
    if (len > 39)
        len = 39;
    for (int i = 0; i < g->nsecs; i++)
        if (strlen(g->secs[i]) == len && !strncmp(g->secs[i], n, len))
            return i;
    if (g->nsecs == 32)
        return 31;
    memcpy(g->secs[g->nsecs], n, len);
    g->secs[g->nsecs][len] = 0;
    return g->nsecs++;
}
static int gnormal(const char *n) {
    return !strncmp(n, ".text", 5) || !strncmp(n, ".data", 5) || !strncmp(n, ".rodata", 7) ||
           !strncmp(n, ".bss", 4);
}
static int gnew(gc_t *g, int file, int sec, int root) {
    g->c = grow(g->c, &g->cc, g->nc, sizeof *g->c, &g->err);
    if (g->err)
        return 0;
    gchunk *c = &g->c[g->nc];
    memset(c, 0, sizeof *c);
    c->file = file;
    c->sec = sec;
    c->root = root || !gnormal(g->secs[sec]);
    c->ends = 1;
    return g->nc++;
}
/* the names a statement uses: identifiers outside of strings, not registers or numbers */
static void grefs(gc_t *g, int chunk, const char *p) {
    while (*p) {
        if (*p == '"') {
            for (p++; *p && *p != '"'; p++)
                if (*p == '\\' && p[1])
                    p++;
            if (*p)
                p++;
            continue;
        }
        if (*p == '%') {
            p++;
            while (is_id(*p))
                p++;
            continue;
        }
        if (*p >= '0' && *p <= '9') {
            while (is_id(*p))
                p++;
            continue;
        }
        if (is_id(*p)) {
            const char *s = p;
            while (is_id(*p))
                p++;
            g->r = grow(g->r, &g->cr, g->nr, sizeof *g->r, &g->err);
            if (g->err)
                return;
            g->r[g->nr].from = chunk;
            g->r[g->nr].name = gdup(s, (size_t)(p - s));
            if (!g->r[g->nr].name) {
                g->err = 1;
                return;
            }
            g->nr++;
            continue;
        }
        p++;
    }
}
static int gis(const char *mn, const char *const *l) {
    for (; *l; l++)
        if (!strcmp(mn, *l))
            return 1;
    return 0;
}
static const char *const gcontent[] = {".ascii", ".asciz", ".string", ".byte", ".short", ".value",
                                       ".word", ".int", ".long", ".quad", ".zero", ".skip",
                                       ".space", ".incbin", 0};
static const char *const galign[] = {".align", ".balign", ".p2align", 0};
static const char *const gend[] = {"ret", "retq", "jmp", "jmpq", "iretq", "iret", "ud2", "lretq",
                                   "sysretq", 0};
/* one statement; mode 0: cut into pieces, mode 1: blank it if its piece is not used */
typedef struct {
    int file, chunk, cur[32], sec, pend, npend, numlab;
    char gl[64][64]; /* .globl names of this file are collected after the pass */
} gfile;
static int gstmt(gc_t *g, gfile *st, char *s, int len, int mode, int *stno, int **owner, int *nown,
                 int *cown) {
    char l[4096];
    if (len > (int)sizeof l - 1)
        len = (int)sizeof l - 1;
    memcpy(l, s, (size_t)len);
    l[len] = 0;
    /* comments, as line() */
    int q = 0;
    for (char *p = l; *p; p++) {
        if (*p == '"' && (p == l || p[-1] != '\\'))
            q = !q;
        if (!q && *p == '#') {
            *p = 0;
            break;
        }
        if (!q && p[0] == '/' && p[1] == '*') {
            char *e = strstr(p + 2, "*/");
            if (!e) {
                *p = 0;
                break;
            }
            for (char *c = p; c < e + 2; c++)
                *c = ' ';
        }
    }
    int no = (*stno)++;
    if (mode == 1) {
        int ch = no < *nown ? (*owner)[no] : -1;
        if (ch >= 0 && !g->c[ch].live)
            memset(s, ' ', (size_t)len);
        return 0;
    }
    int ch = -1; /* the piece this statement belongs to, -1: it always stays */
    char *p = (char *)skipsp(l);
    int labels = 0;
    while (*p) {
        char *e = p;
        while (is_id(*e))
            e++;
        if (e > p && *e == ':') {
            *e = 0;
            if (*p >= '0' && *p <= '9')
                st->numlab = 1;
            else {
                int text = !strncmp(g->secs[st->sec], ".text", 5);
                if (!(text && p[0] == '.' && p[1] == 'L') || st->cur[st->sec] < 0) {
                    /* a new piece starts here */
                    int c = gnew(g, st->file, st->sec, 0);
                    if (g->err)
                        return -1;
                    int prev = st->cur[st->sec];
                    if (prev >= 0)
                        g->c[c].aligned = st->npend > 0;
                    st->cur[st->sec] = c;
                    (void)prev;
                }
                ch = st->cur[st->sec];
                /* remember the label: global or not is known after the file */
                g->r = grow(g->r, &g->cr, g->nr, sizeof *g->r, &g->err);
                if (g->err)
                    return -1;
                g->r[g->nr].from = -2 - ch; /* a definition, not a use */
                g->r[g->nr].name = gdup(p, strlen(p));
                if (!g->r[g->nr].name)
                    return g->err = 1, -1;
                g->nr++;
            }
            labels = 1;
            p = (char *)skipsp(e + 1);
            continue;
        }
        break;
    }
    char mn[32];
    int k = 0;
    while (*p && !is_sp(*p) && k < 31)
        mn[k++] = *p++;
    mn[k] = 0;
    p = (char *)skipsp(p);
    int content = 0;
    if (!k) {
        content = 0;
    } else if (mn[0] == '.') {
        if (!strcmp(mn, ".text") || !strcmp(mn, ".data") || !strcmp(mn, ".bss"))
            st->sec = gsec(g, mn, strlen(mn));
        else if (!strcmp(mn, ".section")) {
            size_t n = 0;
            while (p[n] && p[n] != ',' && !is_sp(p[n]))
                n++;
            st->sec = gsec(g, p, n);
        } else if (gis(mn, galign)) {
            /* belongs to the piece of the next label, or else to the current one */
            if (st->npend < 64)
                st->npend++;
            g->r = grow(g->r, &g->cr, g->nr, sizeof *g->r, &g->err);
            if (g->err)
                return -1;
            g->r[g->nr].from = -1000000000 - no; /* placed later */
            g->r[g->nr].name = 0;
            g->nr++;
            return 0;
        } else if (gis(mn, gcontent))
            content = 1;
        else if (!strcmp(mn, ".globl") || !strcmp(mn, ".global")) {
            for (;;) {
                char n[64];
                int j = 0;
                while (is_id(*p) && j < 63)
                    n[j++] = *p++;
                n[j] = 0;
                if (!j)
                    break;
                gput(g, n, -100 - st->file, 0); /* marks: global in this file */
                p = (char *)skipsp(p);
                if (*p != ',')
                    break;
                p = (char *)skipsp(p + 1);
            }
        }
    } else
        content = 1;
    if (content || labels) {
        if (st->cur[st->sec] < 0) {
            /* text before the first label of its section stays */
            st->cur[st->sec] = gnew(g, st->file, st->sec, 1);
            if (g->err)
                return -1;
        }
        ch = st->cur[st->sec];
    }
    if (content) {
        int text = !strncmp(g->secs[st->sec], ".text", 5);
        if (text)
            g->c[ch].ends = gis(mn, gend);
        grefs(g, ch, p);
        if (g->err)
            return -1;
    }
    if (ch >= 0 || content) {
        /* the alignments before it go with it */
        for (int i = g->nr - 1; i >= 0 && st->npend; i--)
            if (g->r[i].from <= -1000000000) {
                int sn = -1000000000 - g->r[i].from;
                *owner = grow(*owner, cown, sn, sizeof **owner, &g->err);
                if (g->err)
                    return -1;
                while (*nown <= sn)
                    (*owner)[(*nown)++] = -1;
                (*owner)[sn] = ch;
                g->r[i].from = -1; /* done */
                st->npend--;
            }
        st->npend = 0;
    }
    *owner = grow(*owner, cown, no, sizeof **owner, &g->err);
    if (g->err)
        return -1;
    while (*nown <= no)
        (*owner)[(*nown)++] = -1;
    (*owner)[no] = ch;
    return 0;
}
/* every statement of a text, split as run_file does */
static int gwalk(gc_t *g, gfile *st, char *t, int mode, int **owner, int *nown, int *cown) {
    int stno = 0;
    while (*t) {
        char *ls = t;
        while (*t && *t != '\n')
            t++;
        char *le = t;
        if (le - ls > 4095)
            le = ls + 4095;
        char *s = ls;
        int q = 0;
        for (char *p = ls;; p++) {
            if (p < le && *p == '"' && (p == ls || p[-1] != '\\'))
                q = !q;
            if (p >= le || (*p == ';' && !q)) {
                if (gstmt(g, st, s, (int)(p - s), mode, &stno, owner, nown, cown))
                    return -1;
                if (p >= le)
                    break;
                s = p + 1;
            }
        }
        if (*t)
            t++;
    }
    return 0;
}
/* gives new texts (malloc) for the files, or 0 to use them as they are */
static char **gc_files(const vas_file *files, int nf, const char *entry, vas_result *r) {
    gc_t *g = calloc(1, sizeof *g);
    char **out = calloc((size_t)nf, sizeof *out);
    int **own = calloc((size_t)nf, sizeof *own);
    int *nown = calloc((size_t)nf, sizeof *nown);
    int *cown = calloc((size_t)nf, sizeof *cown);
    int *first = calloc((size_t)nf + 1, sizeof *first);
    gfile *st = calloc(1, sizeof *st);
    int ok = g && out && own && nown && cown && first && st;
    gsec(g ? g : (gc_t *)st, ".text", 5);
    for (int f = 0; ok && f < nf; f++) {
        size_t n = strlen(files[f].text);
        out[f] = malloc(n + 1);
        if (!out[f]) {
            ok = 0;
            break;
        }
        memcpy(out[f], files[f].text, n + 1);
        memset(st, 0, sizeof *st);
        st->file = f;
        for (int i = 0; i < 32; i++)
            st->cur[i] = -1;
        st->sec = 0;
        first[f] = g->nc;
        int r0 = g->nr;
        if (gwalk(g, st, out[f], 0, &own[f], &nown[f], &cown[f]) || g->err) {
            ok = 0;
            break;
        }
        first[f + 1] = g->nc;
        if (st->numlab) /* numeric labels: kept whole */
            for (int c = first[f]; c < g->nc; c++)
                g->c[c].root = 1;
        /* the labels of this file: global if the file said .globl */
        for (int i = r0; i < g->nr; i++)
            if (g->r[i].from <= -2 && g->r[i].from > -1000000000 && g->r[i].name) {
                int c = -2 - g->r[i].from;
                const char *nm = g->r[i].name;
                gput(g, nm, gfind(g, nm, -100 - f) ? -1 : f, c);
                free(g->r[i].name);
                g->r[i].name = 0;
                g->r[i].from = -1;
            }
        /* running on into the next piece */
        for (int c = first[f]; c < g->nc; c++) {
            gchunk *x = &g->c[c];
            int text = !strncmp(g->secs[x->sec], ".text", 5);
            for (int d = c + 1; d < g->nc; d++)
                if (g->c[d].sec == x->sec) {
                    if ((text && !x->ends) || (!text && !g->c[d].aligned)) {
                        /* a link by number: the target piece + 1 in the name slot */
                        g->r = grow(g->r, &g->cr, g->nr, sizeof *g->r, &g->err);
                        if (g->err)
                            break;
                        g->r[g->nr].from = c | 0x40000000;
                        g->r[g->nr].name = (char *)(intptr_t)(d + 1);
                        g->nr++;
                    }
                    break;
                }
        }
        if (g->err) {
            ok = 0;
            break;
        }
    }
    int dropped = 0;
    if (ok) {
        /* mark from the roots and the entry point */
        int *work = malloc(sizeof(int) * (size_t)(g->nc + 1));
        /* uses by piece: sort the references by their piece once */
        int *cnt = calloc((size_t)g->nc + 1, sizeof(int));
        int *idx = malloc(sizeof(int) * (size_t)(g->nr + 1));
        ok = work && cnt && idx;
        if (ok) {
            for (int i = 0; i < g->nr; i++) {
                int fr = g->r[i].from;
                if (fr >= 0)
                    cnt[(fr & 0x3fffffff) + 1]++;
            }
            for (int c = 0; c < g->nc; c++)
                cnt[c + 1] += cnt[c];
            int *pos_ = malloc(sizeof(int) * (size_t)(g->nc + 1));
            ok = pos_ != 0;
            if (ok) {
                memcpy(pos_, cnt, sizeof(int) * (size_t)(g->nc + 1));
                for (int i = 0; i < g->nr; i++) {
                    int fr = g->r[i].from;
                    if (fr >= 0)
                        idx[pos_[fr & 0x3fffffff]++] = i;
                }
                free(pos_);
                int nw = 0;
                for (int c = 0; c < g->nc; c++)
                    if (g->c[c].root) {
                        g->c[c].live = 1;
                        work[nw++] = c;
                    }
                gname *e = gfind(g, entry, -1);
                if (e && !g->c[e->chunk].live) {
                    g->c[e->chunk].live = 1;
                    work[nw++] = e->chunk;
                }
                if (!e)
                    ok = 0; /* vas_build says what is missing */
                while (ok && nw) {
                    int c = work[--nw];
                    int fl = g->c[c].file;
                    for (int j = cnt[c]; j < cnt[c + 1]; j++) {
                        gref *x = &g->r[idx[j]];
                        int t1 = -1, t2 = -1;
                        if (x->from & 0x40000000)
                            t1 = (int)(intptr_t)x->name - 1;
                        else {
                            gname *a1 = gfind(g, x->name, fl), *a2 = gfind(g, x->name, -1);
                            if (a1)
                                t1 = a1->chunk;
                            if (a2)
                                t2 = a2->chunk;
                        }
                        if (t1 >= 0 && !g->c[t1].live) {
                            g->c[t1].live = 1;
                            work[nw++] = t1;
                        }
                        if (t2 >= 0 && !g->c[t2].live) {
                            g->c[t2].live = 1;
                            work[nw++] = t2;
                        }
                    }
                }
            }
        }
        free(work);
        free(cnt);
        free(idx);
        if (ok) {
            for (int c = 0; c < g->nc; c++)
                dropped += !g->c[c].live;
            r->gc_kept = g->nc - dropped;
            r->gc_dropped = dropped;
            for (int f = 0; f < nf; f++) {
                memset(st, 0, sizeof *st);
                st->file = f;
                gwalk(g, st, out[f], 1, &own[f], &nown[f], &cown[f]);
            }
        }
    }
    /* free the tables */
    if (g) {
        for (int i = 0; i < g->nr; i++)
            if (!(g->r[i].from >= 0 && (g->r[i].from & 0x40000000)))
                free(g->r[i].name);
        free(g->r);
        free(g->c);
        for (int h = 0; h < HSZ; h++)
            for (gname *x = g->h[h], *nx; x; x = nx) {
                nx = x->next;
                free(x->name);
                free(x);
            }
    }
    for (int f = 0; own && f < nf; f++)
        free(own[f]);
    free(own);
    free(nown);
    free(cown);
    free(first);
    free(st);
    free(g);
    if (!ok || !dropped) {
        for (int f = 0; out && f < nf; f++)
            free(out[f]);
        free(out);
        return 0;
    }
    return out;
}
/* the gc on its own: each file's text with the unused pieces blanked out (spaces), or 0. For
   bundles that are made once and carried by cc, e.g. the network part of BASIC */
char **vas_gc_text(const vas_file *files, int nf, const char *entry, vas_result *r) {
    return gc_files(files, nf, entry, r);
}
/* a bundle: the lines of files[from..] that the gc keeps, blank ones left out, as one text; a line
   "#@file" starts each further file (vas_bundle_files splits it again) */
char *vas_gc_bundle(const vas_file *files, int nf, int from, const char *entry, vas_result *r) {
    char **t = gc_files(files, nf, entry, r);
    if (!t)
        return 0;
    size_t tot = 1;
    for (int i = from; i < nf; i++)
        tot += strlen(t[i]) + 8;
    char *o = malloc(tot), *q = o;
    for (int i = 0; i < nf; i++) {
        size_t start = (size_t)(q - o);
        if (o && i > from) { /* a file of its own for vas (its local labels): "#@file" between */
            memcpy(q, "#@file\n", 7);
            q += 7;
        }
        int any = 0;
        for (char *l = t[i]; o && i >= from && *l;) {
            char *e = strchr(l, '\n');
            if (!e)
                e = l + strlen(l);
            int blank = 1;
            for (char *c = l; c < e && blank; c++)
                blank = *c == ' ' || *c == '\t' || *c == '\r';
            if (!blank) {
                memcpy(q, l, (size_t)(e - l));
                q += e - l;
                *q++ = '\n';
                any = 1;
            }
            l = *e ? e + 1 : e;
        }
        if (o && !any) /* nothing of it stays: no mark either */
            q = o + start;
        free(t[i]);
    }
    free(t);
    if (o)
        *q = 0;
    return o;
}

/* ---------- ELF ---------- */
static void w16(u8 *p, u64 v) {
    p[0] = (u8)v;
    p[1] = (u8)(v >> 8);
}
static void w32(u8 *p, u64 v) {
    for (int i = 0; i < 4; i++)
        p[i] = (u8)(v >> (8 * i));
}
static void w64(u8 *p, u64 v) {
    for (int i = 0; i < 8; i++)
        p[i] = (u8)(v >> (8 * i));
}

static int build(const vas_file *files, int nf, const vas_opts *op, vas_result *r, char ***gt,
                 vas_file **gf, as_t **ap);
/* everything of a build back, except what the result keeps (the program, the listing) */
static void as_free(as_t *a, vas_result *r) {
    for (int h = 0; h < HSZ; h++)
        for (sym *s = a->h[h], *n; s; s = n) {
            n = s->next;
            free(s->name);
            free(s);
        }
    for (int i = 0; i < NSEC; i++)
        free(a->s[i].p);
    if (!r->list || (u8 *)r->list != a->list.p)
        free(a->list.p);
    free(a->rel);
    free(a);
}
static int cmpu32(const void *x, const void *y) {
    uint32_t a = *(const uint32_t *)x, b = *(const uint32_t *)y;
    return a < b ? -1 : a > b;
}
/* The UEFI program: DOS header, PE header, the sections .text (code), .data (data, read-only data
 * and .bss in memory) and .reloc (where the firmware adds the difference when it loads the
 * program somewhere else than at its image base). */
static int pe_image(as_t *a, const vas_opts *op, vas_result *r, u64 entry) {
    const u64 FA = 512; /* file alignment */
    u64 ib = op->base, tlen = a->s[S_TEXT].n, dlen = a->s[S_DATA].n;
    u64 trva = a->base[S_TEXT] - ib, drva = a->base[S_DATA] - ib;
    u64 dvsz = (a->base[S_BSS] - a->base[S_DATA]) + r->bss_size;
    if (!dvsz)
        dvsz = 1;
    u64 rrva = (drva + dvsz + 4095) & ~4095ull;
    /* the relocations: blocks of one 4 KB page each, entries "type 10 (64 bit) | offset" */
    qsort(a->rel, (size_t)a->nrel, sizeof *a->rel, cmpu32);
    buf rb = {0};
    for (int i = 0; i < a->nrel;) {
        uint32_t page = a->rel[i] & ~4095u;
        int j = i;
        while (j < a->nrel && (a->rel[j] & ~4095u) == page)
            j++;
        int ne = j - i, pad = ne & 1;
        u8 h[8];
        w32(h, page);
        w32(h + 4, (u64)(8 + 2 * (ne + pad)));
        bput(&rb, h, 8);
        for (int k = i; k < j; k++) {
            u8 en[2];
            w16(en, 0xA000u | (a->rel[k] & 4095u));
            bput(&rb, en, 2);
        }
        if (pad)
            bput(&rb, "\0\0", 2);
        i = j;
    }
    u64 rlen = rb.n;
    u64 hsz = FA; /* all headers fit in 512 bytes */
    u64 toff = hsz, tfsz = (tlen + FA - 1) / FA * FA;
    u64 doff = toff + tfsz, dfsz = (dlen + FA - 1) / FA * FA;
    u64 roff = doff + dfsz, rfsz = (rlen + FA - 1) / FA * FA;
    u64 total = roff + rfsz, imgsz = (rrva + (rlen ? rlen : 1) + 4095) & ~4095ull;
    u8 *f = calloc(1, (size_t)total);
    if (!f) {
        strcpy(r->err, "out of memory");
        return -1;
    }
    f[0] = 'M', f[1] = 'Z';
    w32(f + 0x3C, 0x40);
    u8 *p = f + 0x40;
    memcpy(p, "PE\0\0", 4);
    w16(p + 4, 0x8664);        /* x86-64 */
    w16(p + 6, 3);             /* sections */
    w16(p + 20, 240);          /* size of the optional header */
    w16(p + 22, 0x0022);       /* executable, addresses above 2 GB are fine */
    u8 *o = p + 24;
    w16(o, 0x20B);             /* PE32+ */
    w32(o + 4, tfsz);          /* size of code */
    w32(o + 8, dfsz + rfsz);   /* initialized data */
    w32(o + 16, entry - ib);   /* entry point */
    w32(o + 20, trva);         /* base of code */
    w64(o + 24, ib);
    w32(o + 32, 4096);         /* section alignment */
    w32(o + 36, FA);
    w16(o + 48, 1);            /* subsystem version */
    w32(o + 56, imgsz);
    w32(o + 60, hsz);
    w16(o + 68, 10);           /* subsystem: EFI application */
    w64(o + 72, 0x100000);     /* stack reserve, commit, heap reserve, commit */
    w64(o + 80, 0x1000);
    w64(o + 88, 0x100000);
    w64(o + 96, 0x1000);
    w32(o + 108, 16);          /* data directories */
    w32(o + 112 + 5 * 8, rrva); /* 5: base relocations */
    w32(o + 112 + 5 * 8 + 4, rlen);
    u8 *s = o + 240;
    static const char *nm[3] = {".text", ".data", ".reloc"};
    u64 va[3] = {trva, drva, rrva}, vs[3] = {tlen ? tlen : 1, dvsz, rlen ? rlen : 1};
    u64 fo[3] = {toff, doff, roff}, fs[3] = {tfsz, dfsz, rfsz};
    static const uint32_t ch[3] = {0x60000020u, 0xC0000040u, 0x42000040u};
    for (int i = 0; i < 3; i++, s += 40) {
        memcpy(s, nm[i], strlen(nm[i]));
        w32(s + 8, vs[i]);
        w32(s + 12, va[i]);
        w32(s + 16, fs[i]);
        w32(s + 20, fs[i] ? fo[i] : 0);
        w32(s + 36, ch[i]);
    }
    if (tlen)
        memcpy(f + toff, a->s[S_TEXT].p, tlen);
    if (dlen)
        memcpy(f + doff, a->s[S_DATA].p, dlen);
    if (rlen)
        memcpy(f + roff, rb.p, rlen);
    free(rb.p);
    r->elf = f;
    r->elf_len = (size_t)total;
    return 0;
}
int vas_build(const vas_file *files, int nf, const vas_opts *op, vas_result *r) {
    char **gt = 0;
    vas_file *gf = 0;
    as_t *a = 0;
    int e = build(files, nf, op, r, &gt, &gf, &a);
    if (a)
        as_free(a, r);
    free(gf);
    if (gt) {
        for (int i = 0; i < nf; i++)
            free(gt[i]);
        free(gt);
    }
    return e;
}
static int build(const vas_file *files, int nf, const vas_opts *op, vas_result *r, char ***gt,
                 vas_file **gf, as_t **ap) {
    memset(r, 0, sizeof *r);
    as_t *a = calloc(1, sizeof *a);
    *ap = a;
    if (!a) {
        strcpy(r->err, "out of memory");
        return -1;
    }
    a->err = r->err;
    a->listing = op->listing;
    a->kernel = op->kernel;
    a->pe = op->pe && !op->kernel;
    a->opts = op;
    char **gtext = 0;
    vas_file *gfiles = 0;
    if (op->gc && !op->listing && nf > 0) {
        gtext = gc_files(files, nf, op->entry ? op->entry : "_start", r);
        *gt = gtext;
        gfiles = gtext ? malloc(sizeof *gfiles * (size_t)nf) : 0;
        if (gfiles) {
            for (int i = 0; i < nf; i++) {
                gfiles[i].name = files[i].name;
                gfiles[i].text = gtext[i];
            }
            files = gfiles;
            *gf = gfiles;
        }
    }
    for (int i = 0; i < nf; i++)
        scan_globl(a, &files[i], i);
    for (a->pass = 1; a->pass <= 2 && !a->err[0]; a->pass++) {
        for (int s = 0; s < NSEC; s++)
            a->s[s].n = 0;
        a->bss = 0;
        for (int i = 0; i < nf && !a->err[0]; i++) {
            a->file = i;
            run_file(a, &files[i]);
        }
        if (a->pass == 1 && !a->err[0]) {
            /* common symbols that nobody defined go to .bss */
            for (int h = 0; h < HSZ; h++)
                for (sym *s = a->h[h]; s; s = s->next)
                    if (s->csize && s->sec < 0) {
                        u64 al = (u64)(s->calign > 0 ? s->calign : 1);
                        a->bss = (a->bss + al - 1) / al * al;
                        s->sec = S_BSS;
                        s->val = a->bss;
                        a->bss += s->csize;
                    }
            r->bss_size = a->bss;
            u64 t = a->s[S_TEXT].n, d = a->s[S_DATA].n;
            if (a->kernel) {
                /* as kernel/link.ld: .vxboot, .text, .rodata, .data with .bss, each from a page */
                a->base[S_VXB] = op->base;
                a->base[S_TEXT] = (op->base + a->s[S_VXB].n + 4095) & ~4095ull;
                a->base[S_RODATA] = (a->base[S_TEXT] + t + 4095) & ~4095ull;
                a->base[S_DATA] = (a->base[S_RODATA] + a->s[S_RODATA].n + 4095) & ~4095ull;
            } else if (a->pe) { /* after the headers in their own page */
                a->base[S_TEXT] = op->base + 4096;
                a->base[S_DATA] = (a->base[S_TEXT] + t + 4095) & ~4095ull;
            } else {
                a->base[S_TEXT] = op->base;
                a->base[S_DATA] = (op->base + t + 4095) & ~4095ull;
            }
            a->base[S_BSS] = (a->base[S_DATA] + d + 4095) & ~4095ull; /* up to .align 4096 */
            /* the global copy of a symbol is the one the files mean: link the file's .globl names */
        }
    }
    if (a->err[0]) {
        r->list = (char *)a->list.p;
        r->list_len = a->list.n;
        return -1;
    }
    r->text_size = a->s[S_TEXT].n;
    r->data_size = a->s[S_DATA].n;
    if (op->listing) {
        bput(&a->list, "", 1);
        r->list = (char *)a->list.p;
        r->list_len = a->list.n - 1;
        return 0;
    }
    expr en = {0, 0, 0};
    a->file = -1;
    en.s = sfind(a, op->entry ? op->entry : "_start", -1);
    if (!en.s || en.s->sec != S_TEXT) {
        strcpy(r->err, "no entry point (_start)");
        return -1;
    }
    u64 entry = eval(a, &en);
    if (a->pe) {
        return pe_image(a, op, r, entry);
    }
    if (a->kernel) {
        /* the file: header, 4 program headers, each segment from a page of the file */
        static const int sec[4] = {S_VXB, S_TEXT, S_RODATA, S_DATA};
        static const int flg[4] = {6, 5, 4, 6};
        u64 off[4], len[4], o_ = 4096;
        for (int i = 0; i < 4; i++) {
            off[i] = o_;
            len[i] = a->s[sec[i]].n;
            o_ = (o_ + len[i] + 4095) & ~4095ull;
        }
        size_t total = (size_t)(off[3] + len[3]);
        u8 *f = calloc(1, total);
        if (!f) {
            strcpy(r->err, "out of memory");
            return -1;
        }
        memcpy(f, "\x7f" "ELF\x02\x01\x01", 7);
        w16(f + 16, 2);
        w16(f + 18, 62);
        w32(f + 20, 1);
        w64(f + 24, entry);
        w64(f + 32, 64);
        w16(f + 52, 64);
        w16(f + 54, 56);
        w16(f + 56, 4);
        for (int i = 0; i < 4; i++) {
            u8 *ph = f + 64 + 56 * i;
            u64 msz = len[i];
            if (sec[i] == S_DATA)
                msz = (a->base[S_BSS] - a->base[S_DATA]) + r->bss_size;
            w32(ph, 1);
            w32(ph + 4, (u64)flg[i]);
            w64(ph + 8, off[i]);
            w64(ph + 16, a->base[sec[i]]);
            w64(ph + 24, a->base[sec[i]]);
            w64(ph + 32, len[i]);
            w64(ph + 40, msz ? msz : 1);
            w64(ph + 48, 4096);
            if (len[i])
                memcpy(f + off[i], a->s[sec[i]].p, len[i]);
        }
        r->elf = f;
        r->elf_len = total;
        return 0;
    }
    /* the file: header, 2 program headers, text at 0x1000, data at its page offset */
    u64 toff = 4096, tlen = a->s[S_TEXT].n;
    u64 doff = (toff + tlen + 4095) & ~4095ull, dlen = a->s[S_DATA].n;
    u64 msz = (a->base[S_BSS] - a->base[S_DATA]) + r->bss_size; /* with the common symbols of pass 1 */
    size_t total = (size_t)(doff + dlen);
    u8 *f = calloc(1, total);
    if (!f) {
        strcpy(r->err, "out of memory");
        return -1;
    }
    memcpy(f, "\x7f" "ELF\x02\x01\x01", 7);
    w16(f + 16, 2);
    w16(f + 18, 62);
    w32(f + 20, 1);
    w64(f + 24, entry);
    w64(f + 32, 64);
    w16(f + 52, 64);
    w16(f + 54, 56);
    w16(f + 56, 2);
    u8 *ph = f + 64;
    w32(ph, 1);
    w32(ph + 4, 5); /* R X */
    w64(ph + 8, toff);
    w64(ph + 16, a->base[S_TEXT]);
    w64(ph + 24, a->base[S_TEXT]);
    w64(ph + 32, tlen);
    w64(ph + 40, tlen ? tlen : 1);
    w64(ph + 48, 4096);
    ph += 56;
    w32(ph, 1);
    w32(ph + 4, 6); /* R W */
    w64(ph + 8, doff);
    w64(ph + 16, a->base[S_DATA]);
    w64(ph + 24, a->base[S_DATA]);
    w64(ph + 32, dlen);
    w64(ph + 40, msz ? msz : 1);
    w64(ph + 48, 4096);
    memcpy(f + toff, a->s[S_TEXT].p, tlen);
    if (dlen)
        memcpy(f + doff, a->s[S_DATA].p, dlen);
    r->elf = f;
    r->elf_len = total;
    return 0;
}
