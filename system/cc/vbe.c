/* vbe: the backend of cc, Violyx's own. It reads the intermediate language that the front end
 * writes (front/gen.c: temporaries, blocks, one instruction a line) and writes x86-64 assembly
 * for vas.
 *
 * The way through for each function:
 *   read      the IL text into blocks of instructions
 *   abi       calls, parameters and returns as the System V ABI wants them
 *   promote   local variables whose address is never taken leave the stack for registers
 *   isel      the IL instructions become x86 instructions on virtual registers
 *   regalloc  graph colouring with coalescing (George/Appel), spilling where needed
 *   emit      the frame and the assembly text
 *
 * BSD-3-Clause, (c) 2026-2027 Merecete */
#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef int64_t i64;
typedef uint64_t u64;

/* ---------- small helpers ---------- */
static void die(char *msg);

static void *xcalloc(size_t n) {
    void *p = calloc(1, n ? n : 1);
    if (!p)
        die("out of memory");
    return p;
}
static void *xrealloc(void *p, size_t n) {
    p = realloc(p, n ? n : 1);
    if (!p)
        die("out of memory");
    return p;
}
#define GROW(a, n, cap)                                                                            \
    do {                                                                                           \
        if ((n) >= (cap)) {                                                                        \
            (cap) = (cap) ? (cap) * 2 : 16;                                                        \
            while ((cap) <= (n))                                                                   \
                (cap) *= 2;                                                                        \
            (a) = xrealloc((a), sizeof(*(a)) * (cap));                                             \
        }                                                                                          \
    } while (0)

/* memory that lives as long as one function: freed all at once */
typedef struct Chunk {
    struct Chunk *next;
    size_t used, size;
} Chunk;
static Chunk *arena;
static void *amem(size_t n) {
    n = (n + 15) & ~(size_t)15;
    if (!arena || arena->used + n > arena->size) {
        size_t sz = n + 64 > 65536 ? n + 64 : 65536;
        Chunk *c = xcalloc(sizeof(Chunk) + 16 + sz);
        c->size = sz;
        c->next = arena;
        arena = c;
    }
    char *p = (char *)arena + sizeof(Chunk) + 16 + arena->used;
    arena->used += n;
    memset(p, 0, n);
    return p;
}
static void afree(void) {
    while (arena) {
        Chunk *n = arena->next;
        free(arena);
        arena = n;
    }
}
static char *astrn(char *s, int n) {
    char *d = amem(n + 1);
    memcpy(d, s, n);
    d[n] = 0;
    return d;
}

/* ---------- the program as the backend holds it ---------- */

/* a reference: an operand of an instruction */
typedef uint32_t Ref;
enum { RNONE, RTMP, RCON, RMEM };
#define REF(k, v) ((Ref)(k) << 28 | (Ref)(v))
#define RK(r) ((int)((r) >> 28))
#define RV(r) ((int)((r)&0x0fffffff))
#define TMP(v) REF(RTMP, v)
#define ISTMP(r) (RK(r) == RTMP)

/* the classes of values */
enum { KW, KL, KS, KD, KAGG };
#define KFLT(k) ((k) == KS || (k) == KD)

/* the machine registers: 0-15 in the order of their numbers, then xmm0-15 */
enum { RAX, RCX, RDX, RBX, RSP, RBP, RSI, RDI, R8, R9, R10, R11, R12, R13, R14, R15, XMM0 };
#define NPHYS 32
#define ISPHYS(r) (ISTMP(r) && RV(r) < NPHYS)

/* load kinds (also the kinds of ext) and store kinds */
enum { LSB, LUB, LSH, LUH, LSW, LUW, LL, LS, LD };
enum { SB, SH, SW, SL, SS, SD };
static int lsize[] = {1, 1, 2, 2, 4, 4, 8, 4, 8};
static int ssize[] = {1, 2, 4, 8, 4, 8};

/* x86 conditions, and two more for the flags of ucomis: equal and ordered, unequal or unordered */
enum { XZ, XNZ, XL, XLE, XG, XGE, XB, XBE, XA, XAE, XP, XNP, XS, XNS, XFEQ, XFNE };
static char *ccname[] = {"z", "nz", "l", "le", "g", "ge", "b", "be", "a", "ae", "p", "np", "s", "ns"};
static int ccneg[] = {XNZ, XZ, XGE, XG, XLE, XL, XAE, XA, XBE, XB, XNP, XP, XNS, XS, XFNE, XFEQ};
static int ccswap[] = {XZ, XNZ, XG, XGE, XL, XLE, XA, XAE, XB, XBE, XP, XNP, XS, XNS, XFEQ, XFNE};

/* conditions of the IL; the float ones are for the flags of ucomis */
enum { CEQ, CNE, CSLT, CSLE, CSGT, CSGE, CULT, CULE, CUGT, CUGE, /* integers */
       CFEQ, CFNE, CFLT, CFLE, CFGT, CFGE, CFO, CFUO };      /* floats */

enum {
    /* the IL */
    O_NOP, O_COPY, O_ADD, O_SUB, O_NEG, O_DIV, O_REM, O_UDIV, O_UREM, O_MUL, O_AND, O_OR, O_XOR,
    O_SAR, O_SHR, O_SHL, O_CMP, O_STORE, O_LOAD, O_EXT, O_EXTS, O_TRUNCD, O_STOSI, O_STOUI,
    O_DTOSI, O_DTOUI, O_SWTOF, O_UWTOF, O_SLTOF, O_ULTOF, O_CAST, O_ALLOC, O_VASTART, O_BLIT,
    O_SQRT, O_CALL, O_ADDR, O_SPADJ, O_ASM,
    /* x86 */
    X_MOV, X_LOAD, X_STORE, X_LEA, X_ALU, X_IMUL3, X_SHIFT, X_NEG, X_NOT, X_CQO, X_DIV, X_CMP,
    X_TEST, X_SETCC, X_CMOV, X_FALU, X_FCMP, X_CVT, X_CAST, X_SQRT, X_CALL, X_REPMOVS, X_SPADJ,
    X_FZERO, X_EXT, X_SALLOC, X_ASM,
};
/* X_ALU */
enum { A_ADD, A_SUB, A_AND, A_OR, A_XOR, A_IMUL };
/* X_SHIFT */
enum { SH_SHL, SH_SHR, SH_SAR };
/* X_CVT: aux = kind | from class << 4 */
enum { CV_I2F, CV_F2I, CV_F2F };

typedef struct {
    short op;
    char k;   /* the class of the result (of the operands for stores, compares) */
    char k2;  /* compares, conversions: the class of the operands */
    int aux;
    Ref to, a, b;
} Ins;

/* block ends */
enum { J_NONE, J_JMP, J_JNZ, J_JCC, J_RET, J_HLT };

typedef struct {
    char *name;
    Ins *ins;
    int n, cap;
    int jk, cc;
    Ref jarg;       /* jnz: the value; ret: the value (IL) */
    int jaux;       /* ret after abi: the registers it gives back */
    int s1, s2;     /* the next blocks */
    char *l1, *l2;  /* their names until they are resolved */
    int *pred, npred, cpred;
    int loop;       /* loop depth */
    int rpo, vis;
    u64 *in, *out;
} Blk;

typedef struct {
    int k;          /* 0 a number, 1 a symbol (+ v) */
    i64 v;
    char *sym;
} Con;

typedef struct {
    Ref base, index;
    int scale;
    i64 disp;
    int con;        /* a symbol (rip-relative), or -1 */
    int slot;       /* a stack slot (from %rbp), or -1 */
} Mem;

typedef struct {
    int size, align, off;
} Slot;

typedef struct {
    char k;         /* class (int or float register) */
    char slotaddr;  /* defined by alloc: the address of a slot */
    int slot;
    int ndef, nuse;
    int defb, defi; /* the place of the definition, if there is one */
    int spill;      /* its stack slot once spilled, or -1 */
    float cost;
    char nospill;   /* made by spilling: spilling it again would not help */
    char kd;        /* the class it is defined with (KW..KD), the widest of them */
} Tmp;

/* aggregate types: :aN */
typedef struct {
    int size, align;
    int mem;        /* passed in memory */
    int ne;         /* number of eightbytes */
    char ec[2];     /* each eightbyte: 0 integer, 1 sse */
} Agg;

/* the type of a parameter, an argument or a return value */
typedef struct {
    int k;          /* KW..KD, KAGG, or -1 nothing */
    int agg;
} Aty;

typedef struct {
    Aty ty;
    Ref r;
} Arg;

typedef struct {
    Aty ret;
    Arg *args;
    int nargs;
    int vararg;     /* the index of the first variadic argument, or -1 */
    int msabi;      /* the Microsoft x64 convention (UEFI) */
} Call;

/* inline assembly: each operand in a register chosen when the line is read, a memory operand
 * (its address in a register) or a number; the instruction uses and defines those registers */
#define ASMOPS 30
typedef struct {
    char kind;      /* o output, b output also read, i input, m memory, n number, t as output d */
    char size;      /* bytes, for the name of the register */
    int reg;        /* the register (o b i m) */
    i64 imm;        /* n: the number; t: the output */
} AsmOpnd;
typedef struct {
    char *tmpl;
    int nop;
    AsmOpnd op[ASMOPS];
    u64 clob;       /* registers it changes besides its outputs */
} AsmIns;
static AsmIns *asms;
static int nasms, casms;

/* the function being compiled */
static Blk *blk;
static int nblk, cblk;
static Tmp *tmp;
static int ntmp, ctmp;
static Con *con;
static int ncon, ccon;
static Mem *mem;
static int nmem, cmem;
static Slot *slot;
static int nslot, cslot;
static Call *calls;
static int ncall, ccall;
static Agg *agg;
static int nagg, cagg;

static char *fname;
static int fexport;
static Aty fret;
static Aty *fpar;
static int *fpartmp; /* the temporaries of the parameters */
static int nfpar;
static int fvararg;

static FILE *outf;
static int dynstack; /* the function moves the stack pointer itself (alloca) */

/* switches of the compiler (cc -mgeneral-regs-only, -fstack-protector-strong) */
int vbe_noxmm;     /* no xmm registers: kernel code, which must not touch the registers of programs */
int vbe_stackprot; /* a guard value below the frame of functions with slots on the stack */
static int nallocslots; /* the slots of variables (alloc), before the spill slots */
static int fnosp;       /* this function without the guard (no_stack_protector) */
static int fmsabi;      /* called in the Microsoft convention (ms_abi): a piece in front */

/* ---------- making things ---------- */
static int newtmp(int k) {
    GROW(tmp, ntmp, ctmp);
    Tmp *t = &tmp[ntmp];
    memset(t, 0, sizeof(Tmp));
    t->k = KFLT(k) ? 1 : 0;
    t->spill = -1;
    t->defb = -1;
    return ntmp++;
}
static Ref newcon(int k, i64 v, char *sym) {
    GROW(con, ncon, ccon);
    con[ncon].k = k;
    con[ncon].v = v;
    con[ncon].sym = sym;
    return REF(RCON, ncon++);
}
static Ref icon(i64 v) {
    /* small numbers are many: keep them once */
    static int last[64];
    static int lastn;
    (void)lastn;
    if (v >= -16 && v < 48) {
        int i = last[v + 16];
        if (i < ncon && con[i].k == 0 && con[i].v == v)
            return REF(RCON, i);
        Ref r = newcon(0, v, NULL);
        last[v + 16] = RV(r);
        return r;
    }
    return newcon(0, v, NULL);
}
static Ref newmem(Ref base, Ref index, int scale, i64 disp, int c, int s) {
    GROW(mem, nmem, cmem);
    Mem *m = &mem[nmem];
    m->base = base;
    m->index = index;
    m->scale = scale;
    m->disp = disp;
    m->con = c;
    m->slot = s;
    return REF(RMEM, nmem++);
}
static int newslot(int size, int align) {
    GROW(slot, nslot, cslot);
    slot[nslot].size = size;
    slot[nslot].align = align;
    slot[nslot].off = 0;
    return nslot++;
}
static int newblk(char *name) {
    GROW(blk, nblk, cblk);
    Blk *b = &blk[nblk];
    memset(b, 0, sizeof(Blk));
    b->name = name;
    b->s1 = b->s2 = -1;
    return nblk++;
}
static Ins *emit(Blk *b, int op, int k, Ref to, Ref a, Ref c) {
    GROW(b->ins, b->n, b->cap);
    Ins *i = &b->ins[b->n++];
    memset(i, 0, sizeof(Ins));
    i->op = op;
    i->k = k;
    i->k2 = k;
    i->to = to;
    i->a = a;
    i->b = c;
    return i;
}

/* ---------- reading the IL ---------- */
static char *src, *p;
static int lineno;

static void die(char *msg) {
    fprintf(stderr, "vbe: %s", msg);
    if (fname)
        fprintf(stderr, " (function %s)", fname);
    if (src && p) {
        char *s = p, *e = p;
        while (s > src && s[-1] != '\n')
            s--;
        while (*e && *e != '\n')
            e++;
        fprintf(stderr, "\n  at: %.*s", (int)(e - s), s);
    }
    fprintf(stderr, "\n");
    exit(1);
}

static void blank(void) {
    while (*p == ' ' || *p == '\t' || *p == '\r')
        p++;
}
static int isname(int c) {
    return c >= 'a' && c <= 'z' || c >= 'A' && c <= 'Z' || c >= '0' && c <= '9' || c == '_' ||
           c == '.' || c == '$';
}
static int word(char *w) {
    blank();
    int n = strlen(w);
    if (strncmp(p, w, n) || isname(p[n]))
        return 0;
    p += n;
    return 1;
}
static void expect(int c) {
    blank();
    if (*p != c) {
        char m[32];
        snprintf(m, sizeof(m), "'%c' expected", c);
        die(m);
    }
    p++;
}
static int accept(int c) {
    blank();
    if (*p != c)
        return 0;
    p++;
    return 1;
}
static char *name(void) {
    blank();
    char *s = p;
    while (isname(*p))
        p++;
    if (p == s)
        die("name expected");
    return astrn(s, p - s);
}
static i64 number(void) {
    blank();
    int neg = 0;
    if (*p == '-') {
        neg = 1;
        p++;
    }
    if (*p < '0' || *p > '9')
        die("number expected");
    u64 v = 0;
    while (*p >= '0' && *p <= '9')
        v = v * 10 + (*p++ - '0');
    return neg ? -(i64)v : (i64)v;
}

static unsigned hashstr(char *s, int n);
/* the symbols: each name once in the table of constants of the function */
static int *shash;
static int cshash, nshash;
static Ref symcon(char *n) {
    if (nshash * 2 >= cshash) {
        int oc = cshash;
        int *o = shash;
        cshash = oc ? oc * 2 : 256;
        shash = xcalloc(sizeof(int) * cshash);
        for (int j = 0; j < cshash; j++)
            shash[j] = -1;
        for (int j = 0; j < oc; j++)
            if (o[j] >= 0) {
                unsigned h = hashstr(con[o[j]].sym, strlen(con[o[j]].sym)) & (cshash - 1);
                while (shash[h] >= 0)
                    h = (h + 1) & (cshash - 1);
                shash[h] = o[j];
            }
        free(o);
    }
    unsigned h = hashstr(n, strlen(n)) & (cshash - 1);
    while (shash[h] >= 0) {
        if (!strcmp(con[shash[h]].sym, n))
            return REF(RCON, shash[h]);
        h = (h + 1) & (cshash - 1);
    }
    Ref r = newcon(1, 0, n);
    shash[h] = RV(r);
    nshash++;
    return r;
}

/* the temporaries %tN and %pN: numbers to indexes */
static int *tmap, *pmap;
static int ctmap, cpmap;
static int tmpref(void) {
    /* at '%' */
    p++;
    char c = *p++;
    if (c != 't' && c != 'p' || *p < '0' || *p > '9')
        die("temporary expected");
    int n = 0;
    while (*p >= '0' && *p <= '9')
        n = n * 10 + (*p++ - '0');
    int **map = c == 't' ? &tmap : &pmap;
    int *cap = c == 't' ? &ctmap : &cpmap;
    if (n >= *cap) {
        int nc = *cap ? *cap : 256;
        while (nc <= n)
            nc *= 2;
        *map = xrealloc(*map, sizeof(int) * nc);
        for (int i = *cap; i < nc; i++)
            (*map)[i] = -1;
        *cap = nc;
    }
    if ((*map)[n] < 0)
        (*map)[n] = newtmp(KL);
    return (*map)[n];
}

static double strtod_il(char *s, char **end) {
    return strtod(s, end);
}

/* an operand: a temporary, a number, a symbol, or s_/d_ a float */
static Ref operand(void) {
    blank();
    if (*p == '%')
        return TMP(tmpref());
    if (*p == '$') {
        p++;
        char *n = name();
        return symcon(n);
    }
    if ((*p == 's' || *p == 'd') && p[1] == '_') {
        int d = *p == 'd';
        p += 2;
        char *e;
        double v = strtod_il(p, &e);
        if (e == p)
            die("float expected");
        p = e;
        union {
            double d;
            u64 u;
        } ud;
        union {
            float f;
            uint32_t u;
        } uf;
        if (d) {
            ud.d = v;
            return icon((i64)ud.u);
        }
        uf.f = (float)v;
        return icon((i64)uf.u);
    }
    return icon(number());
}

static int kclass(char c) {
    switch (c) {
    case 'w': return KW;
    case 'l': return KL;
    case 's': return KS;
    case 'd': return KD;
    }
    die("class expected");
    return 0;
}

/* an ABI type: w l s d, ub sb uh sh, :aN */
static Aty abity(void) {
    Aty t;
    t.agg = 0;
    blank();
    if (*p == ':') {
        p++;
        if (*p++ != 'a')
            die("type expected");
        t.k = KAGG;
        t.agg = (int)number();
        if (t.agg >= nagg)
            die("unknown type");
        return t;
    }
    if ((*p == 'u' || *p == 's') && (p[1] == 'b' || p[1] == 'h') && !isname(p[2])) {
        p += 2;
        t.k = KW;
        return t;
    }
    if (isname(p[1]))
        die("type expected");
    t.k = kclass(*p++);
    return t;
}

static void typedef_(void) {
    /* type :aN = align A { ... } */
    blank();
    expect(':');
    if (*p++ != 'a')
        die("type name expected");
    int n = (int)number();
    expect('=');
    int al = 8;
    if (word("align"))
        al = (int)number();
    expect('{');
    Agg a;
    memset(&a, 0, sizeof(a));
    a.align = al;
    int ne = 0;
    while (!accept('}')) {
        blank();
        char c = *p++;
        int sz = 0, ec = 0;
        switch (c) {
        case 's': sz = 4, ec = 1; break;
        case 'd': sz = 8, ec = 1; break;
        case 'w': sz = 4; break;
        case 'l': sz = 8; break;
        case 'h': sz = 2; break;
        case 'b':
            blank();
            sz = (*p >= '0' && *p <= '9') ? (int)number() : 1;
            break;
        default: die("type item expected");
        }
        if (ne < 2)
            a.ec[ne] = ec;
        ne++;
        a.size += sz;
        accept(',');
    }
    if (a.size > 16 || a.size == 0 || ne > 2) {
        a.mem = 1;
    } else {
        a.ne = (a.size + 7) / 8;
    }
    if (a.size == 0)
        a.size = 1;
    GROW(agg, n, cagg);
    while (nagg <= n)
        memset(&agg[nagg++], 0, sizeof(Agg));
    agg[n] = a;
}

typedef struct {
    char *name;
    int op, aux, k2;
} Opname;

static Opname opnames[] = {
    {"copy", O_COPY}, {"add", O_ADD}, {"sub", O_SUB}, {"neg", O_NEG}, {"div", O_DIV},
    {"rem", O_REM}, {"udiv", O_UDIV}, {"urem", O_UREM}, {"mul", O_MUL}, {"and", O_AND},
    {"or", O_OR}, {"xor", O_XOR}, {"sar", O_SAR}, {"shr", O_SHR}, {"shl", O_SHL},
    {"ceqw", O_CMP, CEQ, KW}, {"cnew", O_CMP, CNE, KW}, {"csltw", O_CMP, CSLT, KW},
    {"cslew", O_CMP, CSLE, KW}, {"csgtw", O_CMP, CSGT, KW}, {"csgew", O_CMP, CSGE, KW},
    {"cultw", O_CMP, CULT, KW}, {"culew", O_CMP, CULE, KW}, {"cugtw", O_CMP, CUGT, KW},
    {"cugew", O_CMP, CUGE, KW},
    {"ceql", O_CMP, CEQ, KL}, {"cnel", O_CMP, CNE, KL}, {"csltl", O_CMP, CSLT, KL},
    {"cslel", O_CMP, CSLE, KL}, {"csgtl", O_CMP, CSGT, KL}, {"csgel", O_CMP, CSGE, KL},
    {"cultl", O_CMP, CULT, KL}, {"culel", O_CMP, CULE, KL}, {"cugtl", O_CMP, CUGT, KL},
    {"cugel", O_CMP, CUGE, KL},
    {"ceqs", O_CMP, CFEQ, KS}, {"cnes", O_CMP, CFNE, KS}, {"clts", O_CMP, CFLT, KS},
    {"cles", O_CMP, CFLE, KS}, {"cgts", O_CMP, CFGT, KS}, {"cges", O_CMP, CFGE, KS},
    {"cos", O_CMP, CFO, KS}, {"cuos", O_CMP, CFUO, KS},
    {"ceqd", O_CMP, CFEQ, KD}, {"cned", O_CMP, CFNE, KD}, {"cltd", O_CMP, CFLT, KD},
    {"cled", O_CMP, CFLE, KD}, {"cgtd", O_CMP, CFGT, KD}, {"cged", O_CMP, CFGE, KD},
    {"cod", O_CMP, CFO, KD}, {"cuod", O_CMP, CFUO, KD},
    {"storeb", O_STORE, SB}, {"storeh", O_STORE, SH}, {"storew", O_STORE, SW},
    {"storel", O_STORE, SL}, {"stores", O_STORE, SS}, {"stored", O_STORE, SD},
    {"loadsb", O_LOAD, LSB}, {"loadub", O_LOAD, LUB}, {"loadsh", O_LOAD, LSH},
    {"loaduh", O_LOAD, LUH}, {"loadsw", O_LOAD, LSW}, {"loaduw", O_LOAD, LUW},
    {"loadw", O_LOAD, LSW}, {"loadl", O_LOAD, LL}, {"loads", O_LOAD, LS}, {"loadd", O_LOAD, LD},
    {"extsb", O_EXT, LSB}, {"extub", O_EXT, LUB}, {"extsh", O_EXT, LSH}, {"extuh", O_EXT, LUH},
    {"extsw", O_EXT, LSW}, {"extuw", O_EXT, LUW},
    {"exts", O_EXTS}, {"truncd", O_TRUNCD}, {"stosi", O_STOSI}, {"stoui", O_STOUI},
    {"dtosi", O_DTOSI}, {"dtoui", O_DTOUI}, {"swtof", O_SWTOF}, {"uwtof", O_UWTOF},
    {"sltof", O_SLTOF}, {"ultof", O_ULTOF}, {"cast", O_CAST},
    {"alloc4", O_ALLOC, 4}, {"alloc8", O_ALLOC, 8}, {"alloc16", O_ALLOC, 16},
    {"valloc4", O_ALLOC, 4 | 0x100}, {"valloc8", O_ALLOC, 8 | 0x100},
    {"valloc16", O_ALLOC, 16 | 0x100},
    {"vastart", O_VASTART}, {"blit", O_BLIT}, {"sqrt", O_SQRT}, {"call", O_CALL},
    {NULL},
};
#define OPHASH 256
static short ophash[OPHASH];
static int ophashed;
static unsigned hashstr(char *s, int n) {
    unsigned h = 2166136261u;
    for (int i = 0; i < n; i++)
        h = (h ^ (unsigned char)s[i]) * 16777619u;
    return h;
}
static Opname *opname(void) {
    if (!ophashed) {
        for (int i = 0; i < OPHASH; i++)
            ophash[i] = -1;
        for (int i = 0; opnames[i].name; i++) {
            unsigned h = hashstr(opnames[i].name, strlen(opnames[i].name)) % OPHASH;
            while (ophash[h] >= 0)
                h = (h + 1) % OPHASH;
            ophash[h] = i;
        }
        ophashed = 1;
    }
    blank();
    char *s = p;
    while (isname(*p))
        p++;
    int n = p - s;
    unsigned h = hashstr(s, n) % OPHASH;
    while (ophash[h] >= 0) {
        Opname *o = &opnames[ophash[h]];
        if ((int)strlen(o->name) == n && !strncmp(o->name, s, n))
            return o;
        h = (h + 1) % OPHASH;
    }
    p = s;
    die("unknown instruction");
    return NULL;
}

static char *label(void) {
    blank();
    if (*p != '@')
        die("label expected");
    p++;
    return name();
}

static void endline(void) {
    blank();
    if (*p == '#')
        while (*p && *p != '\n')
            p++;
    if (*p == '\n') {
        p++;
        lineno++;
    } else if (*p)
        die("end of line expected");
}

/* the blocks by name */
static int *lhash;
static int clhash;
static void lput(char *n, int b) {
    unsigned h = hashstr(n, strlen(n)) & (clhash - 1);
    while (lhash[h] >= 0)
        h = (h + 1) & (clhash - 1);
    lhash[h] = b;
}
static int lget(char *n) {
    unsigned h = hashstr(n, strlen(n)) & (clhash - 1);
    while (lhash[h] >= 0) {
        if (!strcmp(blk[lhash[h]].name, n))
            return lhash[h];
        h = (h + 1) & (clhash - 1);
    }
    die("unknown label");
    return -1;
}

static void compile_fn(void);

/* a register by its name, any size (for clobbers); -1 unknown */
static int regbyname(char *n) {
    static char *names[4][16] = {
        {"rax", "rcx", "rdx", "rbx", "rsp", "rbp", "rsi", "rdi", "r8", "r9", "r10", "r11", "r12", "r13", "r14", "r15"},
        {"eax", "ecx", "edx", "ebx", "esp", "ebp", "esi", "edi", "r8d", "r9d", "r10d", "r11d", "r12d", "r13d", "r14d", "r15d"},
        {"ax", "cx", "dx", "bx", "sp", "bp", "si", "di", "r8w", "r9w", "r10w", "r11w", "r12w", "r13w", "r14w", "r15w"},
        {"al", "cl", "dl", "bl", "spl", "bpl", "sil", "dil", "r8b", "r9b", "r10b", "r11b", "r12b", "r13b", "r14b", "r15b"}};
    if (*n == '%')
        n++;
    for (int s = 0; s < 4; s++)
        for (int r = 0; r < 16; r++)
            if (!strcmp(n, names[s][r]))
                return r;
    if (!strncmp(n, "xmm", 3) && n[3] >= '0' && n[3] <= '9') {
        int x = atoi(n + 3);
        if (x < 16)
            return XMM0 + x;
    }
    return -1;
}
static int fixedreg(int c) {
    switch (c) {
    case 'a': return RAX;
    case 'b': return RBX;
    case 'c': return RCX;
    case 'd': return RDX;
    case 'S': return RSI;
    case 'D': return RDI;
    }
    return -1;
}
/* asm "template" operands ; clobbers  (the form is described in gen.c of the front end) */
static void asmline(Blk *b) {
    blank();
    if (*p != '"')
        die("asm template expected");
    p++;
    char *t = amem(strlen(p) + 1), *d = t;
    while (*p && *p != '"' && *p != '\n') {
        if (*p == '\\') {
            p++;
            if (*p == 'n')
                *d++ = '\n', p++;
            else if (*p == 't')
                *d++ = '\t', p++;
            else if (*p == 'x') {
                int v = 0;
                p++;
                for (int k = 0; k < 2 && isxdigit((unsigned char)*p); k++, p++)
                    v = v * 16 + (*p <= '9' ? *p - '0' : (*p | 32) - 'a' + 10);
                *d++ = (char)v;
            } else
                *d++ = *p++;
        } else
            *d++ = *p++;
    }
    if (*p != '"')
        die("end of asm template expected");
    p++;
    *d = 0;
    GROW(asms, nasms, casms);
    AsmIns *a = &asms[nasms];
    memset(a, 0, sizeof *a);
    a->tmpl = t;
    char letter[ASMOPS];
    int k[ASMOPS];
    Ref in[ASMOPS], out[ASMOPS];
    blank();
    while (*p && *p != ';' && *p != '\n') {
        if (a->nop >= ASMOPS)
            die("too many asm operands");
        AsmOpnd *o = &a->op[a->nop];
        int i = a->nop++;
        letter[i] = 0;
        in[i] = out[i] = 0;
        k[i] = KL;
        o->kind = *p++;
        o->reg = -1;
        o->size = 8;
        switch (o->kind) {
        case 'o': case 'b': case 'i':
            blank();
            letter[i] = *p++;
            blank();
            k[i] = kclass(*p++);
            o->size = (char)number();
            if (o->kind != 'i') {
                blank();
                if (*p != '%')
                    die("asm output expected");
                out[i] = TMP(tmpref());
                tmp[RV(out[i])].k = KFLT(k[i]) ? 1 : 0;
                if (k[i] > tmp[RV(out[i])].kd)
                    tmp[RV(out[i])].kd = k[i];
            }
            if (o->kind != 'o')
                in[i] = operand();
            break;
        case 'm':
            letter[i] = 'r';
            in[i] = operand();
            break;
        case 'n':
        case 't':
            o->imm = number();
            break;
        default:
            die("asm operand expected");
        }
        blank();
        if (!accept(','))
            break;
        blank();
    }
    /* the clobbers */
    if (accept(';')) {
        for (;;) {
            blank();
            char *s0 = p;
            while (*p && *p != ',' && *p != '\n' && *p != ' ')
                p++;
            if (p > s0) {
                char nm[16];
                int n = p - s0 < 15 ? (int)(p - s0) : 15;
                memcpy(nm, s0, n);
                nm[n] = 0;
                int r = regbyname(nm);
                if (r >= 0)
                    a->clob |= (u64)1 << r;
            }
            if (!accept(','))
                break;
        }
    }
    /* the registers: the fixed ones first, then free ones for r q x and the addresses of m. An
     * output only (o) may share its register with an input: it is written after the inputs are
     * read ("=a"(x) : "a"(y), as gcc allows) */
    u64 used = a->clob | (u64)1 << RSP | (u64)1 << RBP, uin = 0, uout = 0;
    for (int i = 0; i < a->nop; i++) {
        int r = fixedreg(letter[i]);
        if (r < 0)
            continue;
        int rd = a->op[i].kind != 'o', wr = a->op[i].kind == 'o' || a->op[i].kind == 'b';
        if ((a->clob >> r & 1) || (rd && (uin >> r & 1)) || (wr && (uout >> r & 1)))
            die("asm: a register asked for twice");
        a->op[i].reg = r;
        if (rd)
            uin |= (u64)1 << r;
        if (wr)
            uout |= (u64)1 << r;
        used |= (u64)1 << r;
    }
    static const int rpool[] = {R10, R11, R8, R9, RSI, RDI, RCX, RDX, RAX, RBX, R12, R13, R14, R15};
    static const int qpool[] = {RAX, RCX, RDX, RBX};
    for (int i = 0; i < a->nop; i++) {
        AsmOpnd *o = &a->op[i];
        if (o->reg >= 0 || !letter[i])
            continue;
        const int *pool = rpool;
        int np = 14;
        if (letter[i] == 'q')
            pool = qpool, np = 4;
        int r = -1;
        if (letter[i] == 'x' && vbe_noxmm)
            die("asm: x operand in code without xmm registers");
        if (letter[i] == 'x') {
            for (int x = XMM0; x < XMM0 + 16 && r < 0; x++)
                if (!(used >> x & 1))
                    r = x;
        } else
            for (int j = 0; j < np && r < 0; j++)
                if (!(used >> pool[j] & 1))
                    r = pool[j];
        if (r < 0)
            die("asm: no register left");
        o->reg = r;
        used |= (u64)1 << r;
    }
    /* the inputs into their registers, the instruction, the outputs out of them */
    for (int i = 0; i < a->nop; i++)
        if (in[i])
            emit(b, O_COPY, a->op[i].kind == 'm' ? KL : k[i], TMP(a->op[i].reg), in[i], 0);
    emit(b, O_ASM, KL, 0, 0, 0)->aux = nasms;
    for (int i = 0; i < a->nop; i++)
        if (out[i])
            emit(b, O_COPY, k[i], out[i], TMP(a->op[i].reg), 0);
    nasms++;
}

static void function(int export) {
    /* function [ret] $name(params) { */
    fexport = export;
    fret.k = -1;
    blank();
    if (*p != '$')
        fret = abity();
    blank();
    if (*p++ != '$')
        die("function name expected");
    fname = name();
    expect('(');
    nfpar = 0;
    fvararg = 0;
    int cpar = 0;
    fpar = NULL;
    Aty *pars = NULL;
    int *pt = NULL;
    while (!accept(')')) {
        blank();
        if (!strncmp(p, "...", 3)) {
            p += 3;
            fvararg = 1;
            accept(',');
            continue;
        }
        Aty t = abity();
        blank();
        if (*p != '%')
            die("parameter expected");
        int tn = tmpref();
        if (nfpar >= cpar) {
            cpar = cpar ? cpar * 2 : 8;
            pars = xrealloc(pars, sizeof(Aty) * cpar);
            pt = xrealloc(pt, sizeof(int) * cpar);
        }
        pars[nfpar] = t;
        pt[nfpar] = tn;
        nfpar++;
        accept(',');
    }
    fpar = amem(sizeof(Aty) * (nfpar + 1));
    int *fpt = amem(sizeof(int) * (nfpar + 1));
    for (int i = 0; i < nfpar; i++) {
        fpar[i] = pars[i];
        fpt[i] = pt[i];
        tmp[pt[i]].k = (fpar[i].k == KS || fpar[i].k == KD) ? 1 : 0;
        tmp[pt[i]].kd = fpar[i].k == KAGG ? KL : fpar[i].k;
    }
    free(pars);
    free(pt);
    expect('{');
    endline();

    /* the body */
    Blk *b = NULL;
    int ended = 1;
    for (;;) {
        blank();
        if (*p == '\n') {
            p++;
            lineno++;
            continue;
        }
        if (*p == '}') {
            p++;
            endline();
            break;
        }
        if (!*p)
            die("unexpected end");
        if (*p == '@') {
            char *l = label();
            if (b && !ended) {
                b->jk = J_JMP;
                b->l1 = l;
            }
            int bi = newblk(l);
            b = &blk[bi];
            ended = 0;
            endline();
            continue;
        }
        if (!b || ended) {
            /* instructions without a label of their own: never reached */
            char nm[32];
            snprintf(nm, sizeof(nm), ".dead%d", nblk);
            int nb = newblk(astrn(nm, strlen(nm)));
            b = &blk[nb];
            ended = 0;
        }
        /* the jumps */
        if (word("jmp")) {
            b->jk = J_JMP;
            b->l1 = label();
            ended = 1;
            endline();
            continue;
        }
        if (word("jnz")) {
            b->jk = J_JNZ;
            b->jarg = operand();
            expect(',');
            b->l1 = label();
            expect(',');
            b->l2 = label();
            ended = 1;
            endline();
            continue;
        }
        if (word("ret")) {
            b->jk = J_RET;
            blank();
            if (*p != '\n' && *p != '#')
                b->jarg = operand();
            ended = 1;
            endline();
            continue;
        }
        if (word("hlt")) {
            b->jk = J_HLT;
            ended = 1;
            endline();
            continue;
        }
        if (word("asm")) {
            asmline(b);
            endline();
            continue;
        }
        /* an instruction */
        Ref to = 0;
        int k = KW;
        Aty rty;
        rty.k = -1;
        rty.agg = 0;
        blank();
        if (*p == '%') {
            to = TMP(tmpref());
            expect('=');
            blank();
            rty = abity();
            k = rty.k == KAGG ? KL : rty.k;
            if (vbe_noxmm && KFLT(k))
                die("floating point in code without xmm registers (-mgeneral-regs-only)");
            tmp[RV(to)].k = KFLT(k) ? 1 : 0;
            if (k > tmp[RV(to)].kd)
                tmp[RV(to)].kd = k;
        }
        Opname *o = opname();
        Ins *i = emit(b, o->op, k, to, 0, 0);
        i->aux = o->aux;
        if (o->op == O_CMP)
            i->k2 = o->k2;
        if (o->op == O_CALL) {
            /* call target(args) */
            GROW(calls, ncall, ccall);
            Call *c = &calls[ncall];
            i->aux = ncall++;
            memset(c, 0, sizeof(Call));
            c->ret = rty;
            c->vararg = -1;
            c->msabi = word("msabi");
            i->a = operand();
            expect('(');
            int ca = 0;
            Arg *args = NULL;
            while (!accept(')')) {
                blank();
                if (!strncmp(p, "...", 3)) {
                    p += 3;
                    c->vararg = c->nargs;
                    accept(',');
                    continue;
                }
                Aty t = abity();
                Ref r = operand();
                if (c->nargs >= ca) {
                    ca = ca ? ca * 2 : 8;
                    Arg *na = amem(sizeof(Arg) * ca);
                    if (args)
                        memcpy(na, args, sizeof(Arg) * c->nargs);
                    args = na;
                }
                args[c->nargs].ty = t;
                args[c->nargs].r = r;
                c->nargs++;
                accept(',');
            }
            c->args = args;
            endline();
            continue;
        }
        blank();
        if (*p != '\n' && *p != '#') {
            i->a = operand();
            if (accept(',')) {
                i->b = operand();
                if (accept(',')) {
                    /* blit src, dst, size */
                    Ref n = operand();
                    if (RK(n) != RCON)
                        die("size expected");
                    i->aux = (int)con[RV(n)].v;
                }
            }
        }
        if (o->op == O_STORE)
            i->k = o->aux == SS ? KS : o->aux == SD ? KD : o->aux == SL ? KL : KW;
        endline();
    }
    if (b && !ended)
        b->jk = J_HLT;

    /* the names of the blocks */
    int need = 16;
    while (need < nblk * 2)
        need *= 2;
    if (need > clhash) {
        clhash = need;
        lhash = xrealloc(lhash, sizeof(int) * clhash);
    }
    for (int j = 0; j < clhash; j++)
        lhash[j] = -1;
    for (int j = 0; j < nblk; j++)
        lput(blk[j].name, j);
    for (int j = 0; j < nblk; j++) {
        if (blk[j].l1)
            blk[j].s1 = lget(blk[j].l1);
        if (blk[j].l2)
            blk[j].s2 = lget(blk[j].l2);
    }
    fpartmp = fpt;
    compile_fn();
}

/* ---------- the System V ABI ---------- */
static int iregs[] = {RDI, RSI, RDX, RCX, R8, R9};

/* the new instructions of a block while it is rewritten */
static Ins *nins;
static int nn, cn;
static Ins *put(int op, int k, Ref to, Ref a, Ref b) {
    GROW(nins, nn, cn);
    Ins *i = &nins[nn++];
    memset(i, 0, sizeof(Ins));
    i->op = op;
    i->k = k;
    i->k2 = k;
    i->to = to;
    i->a = a;
    i->b = b;
    return i;
}
static void setins(Blk *b) {
    /* the block takes the new instructions */
    if (b->cap < nn) {
        b->cap = nn;
        b->ins = xrealloc(b->ins, sizeof(Ins) * (nn ? nn : 1));
    }
    memcpy(b->ins, nins, sizeof(Ins) * nn);
    b->n = nn;
    nn = 0;
}

/* the stack slots made on the way; they go to the start */
static Ins *allocs;
static int nalloc, calloc_;
static Ref newalloc(int size, int align) {
    int t = newtmp(KL);
    tmp[t].kd = KL;
    GROW(allocs, nalloc, calloc_);
    Ins *i = &allocs[nalloc++];
    memset(i, 0, sizeof(Ins));
    i->op = O_ALLOC;
    i->k = KL;
    i->to = TMP(t);
    i->a = icon(size);
    i->aux = align;
    return TMP(t);
}
static Ref memat(Ref base, i64 off) {
    return newmem(base, 0, 0, off, -1, -1);
}
static Ref newt(int k) {
    int t = newtmp(k);
    tmp[t].kd = k;
    return TMP(t);
}

/* an eightbyte of an aggregate: its size, class, and the load and store for it */
static int partsize(Agg *a, int e) {
    int n = a->size - 8 * e;
    return n > 8 ? 8 : n;
}
static int partk(int sz, int ec) {
    if (ec)
        return sz == 4 ? KS : KD;
    return sz == 1 || sz == 2 || sz == 4 ? KW : KL;
}
static int partload(int sz, int ec) {
    if (ec)
        return sz == 4 ? LS : LD;
    return sz == 1 ? LUB : sz == 2 ? LUH : sz == 4 ? LUW : LL;
}
static int partstore(int sz, int ec) {
    if (ec)
        return sz == 4 ? SS : SD;
    return sz == 1 ? SB : sz == 2 ? SH : sz == 4 ? SW : SL;
}
static Ref loadpart(Ref addr, Agg *a, int e) {
    int sz = partsize(a, e), ec = a->ec[e];
    int k = partk(sz, ec);
    Ref t = newt(k);
    put(O_LOAD, k, t, memat(addr, 8 * e), 0)->aux = partload(sz, ec);
    return t;
}
static void storepart(Ref v, Ref addr, Agg *a, int e) {
    int sz = partsize(a, e), ec = a->ec[e];
    int k = partk(sz, ec);
    put(O_STORE, k, 0, v, memat(addr, 8 * e))->aux = partstore(sz, ec);
}
static int aggregs(Agg *a, int *ni, int *nf) {
    if (a->mem)
        return 0;
    *ni = *nf = 0;
    for (int e = 0; e < a->ne; e++)
        if (a->ec[e])
            (*nf)++;
        else
            (*ni)++;
    return 1;
}
static int round8(int n) {
    return (n + 7) & ~7;
}
static Ref slotfor(Agg *a) {
    /* a slot for an aggregate that came in registers: whole eightbytes */
    return newalloc((a->size + 15) & ~15, a->align > 8 ? 16 : 8);
}

/* A call of the Microsoft x64 convention, as UEFI uses it: the first four arguments in rcx, rdx,
 * r8, r9 (or xmm0-3, by their place), 32 bytes kept free on the stack for the callee, the rest
 * above them. rsi, rdi and xmm6-15 it keeps, but they count as changed here, as by any call. */
static void lowercall_ms(Ins *ci) {
    static const int msregs[4] = {RCX, RDX, R8, R9};
    Call *c = &calls[ci->aux];
    if (c->vararg >= 0 || c->ret.k == KAGG)
        die("ms_abi: variadic calls and structs returned are not supported");
    int n = c->nargs;
    int st = (32 + (n > 4 ? 8 * (n - 4) : 0) + 15) & ~15;
    put(O_SPADJ, KL, 0, 0, 0)->aux = st;
    for (int j = 4; j < n; j++) {
        Aty t = c->args[j].ty;
        if (t.k == KAGG)
            die("ms_abi: structs as arguments are not supported");
        put(O_STORE, t.k, 0, c->args[j].r, memat(TMP(RSP), 32 + 8 * (j - 4)))->aux =
            t.k == KS ? SS : t.k == KD ? SD : t.k == KL ? SL : SW;
    }
    int fmask = 0;
    for (int j = 0; j < n && j < 4; j++) {
        Aty t = c->args[j].ty;
        if (t.k == KAGG)
            die("ms_abi: structs as arguments are not supported");
        if (KFLT(t.k))
            fmask |= 1 << j;
        put(O_COPY, t.k, TMP(KFLT(t.k) ? XMM0 + j : msregs[j]), c->args[j].r, 0);
    }
    put(O_CALL, KL, 0, ci->a, 0)->aux = (n < 4 ? n : 4) | 1 << 9 | fmask << 12;
    put(O_SPADJ, KL, 0, 0, 0)->aux = -st;
    if (ci->to)
        put(O_COPY, ci->k, ci->to, TMP(KFLT(ci->k) ? XMM0 : RAX), 0);
}
static void lowercall(Ins *ci) {
    Call *c = &calls[ci->aux];
    if (c->msabi) {
        lowercall_ms(ci);
        return;
    }
    int ni = 0, nf = 0, st = 0;
    Ref hidden = 0;
    int bigret = c->ret.k == KAGG && agg[c->ret.agg].mem;
    if (bigret) {
        Agg *a = &agg[c->ret.agg];
        hidden = newalloc(a->size, a->align > 8 ? 16 : 8);
        ni = 1;
    }
    /* where each argument goes: -1 a register, else its place on the stack */
    int *where = amem(sizeof(int) * (c->nargs + 1));
    for (int j = 0; j < c->nargs; j++) {
        Aty t = c->args[j].ty;
        where[j] = -1;
        if (t.k == KAGG) {
            Agg *a = &agg[t.agg];
            int ai, af;
            if (aggregs(a, &ai, &af) && ni + ai <= 6 && nf + af <= 8) {
                ni += ai;
                nf += af;
            } else {
                int al = a->align > 8 ? 16 : 8;
                st = (st + al - 1) & ~(al - 1);
                where[j] = st;
                st += round8(a->size);
            }
        } else if (KFLT(t.k)) {
            if (nf < 8)
                nf++;
            else
                where[j] = st, st += 8;
        } else {
            if (ni < 6)
                ni++;
            else
                where[j] = st, st += 8;
        }
    }
    st = (st + 15) & ~15;
    if (st)
        put(O_SPADJ, KL, 0, 0, 0)->aux = st;
    for (int j = 0; j < c->nargs; j++) {
        if (where[j] < 0)
            continue;
        Aty t = c->args[j].ty;
        Ref m = memat(TMP(RSP), where[j]);
        if (t.k == KAGG)
            put(O_BLIT, KL, 0, c->args[j].r, m)->aux = agg[t.agg].size;
        else
            put(O_STORE, t.k, 0, c->args[j].r, m)->aux =
                t.k == KS ? SS : t.k == KD ? SD : t.k == KL ? SL : SW;
    }
    /* the register arguments: the loads first, then the moves */
    Ref rv[16];
    int rp[16], rk[16];
    int nr = 0;
    ni = nf = 0;
    if (bigret) {
        rv[nr] = hidden, rp[nr] = RDI, rk[nr] = KL, nr++;
        ni = 1;
    }
    for (int j = 0; j < c->nargs; j++) {
        if (where[j] >= 0)
            continue;
        Aty t = c->args[j].ty;
        if (t.k == KAGG) {
            Agg *a = &agg[t.agg];
            for (int e = 0; e < a->ne; e++) {
                Ref v = loadpart(c->args[j].r, a, e);
                rv[nr] = v;
                rk[nr] = partk(partsize(a, e), a->ec[e]);
                rp[nr] = a->ec[e] ? XMM0 + nf++ : iregs[ni++];
                nr++;
            }
        } else {
            rv[nr] = c->args[j].r;
            rk[nr] = t.k;
            rp[nr] = KFLT(t.k) ? XMM0 + nf++ : iregs[ni++];
            nr++;
        }
    }
    for (int j = 0; j < nr; j++)
        put(O_COPY, rk[j], TMP(rp[j]), rv[j], 0);
    if (c->vararg >= 0)
        put(O_COPY, KW, TMP(RAX), icon(nf), 0);
    put(O_CALL, KL, 0, ci->a, 0)->aux = ni | nf << 4 | (c->vararg >= 0) << 8;
    if (st)
        put(O_SPADJ, KL, 0, 0, 0)->aux = -st;
    /* the result */
    if (!ci->to)
        return;
    if (c->ret.k == KAGG) {
        Agg *a = &agg[c->ret.agg];
        if (bigret) {
            put(O_COPY, KL, ci->to, hidden, 0);
            return;
        }
        Ref s = slotfor(a);
        int ri = 0, rf = 0;
        for (int e = 0; e < a->ne; e++) {
            Ref v = a->ec[e] ? TMP(XMM0 + rf++) : TMP(ri++ ? RDX : RAX);
            storepart(v, s, a, e);
        }
        put(O_COPY, KL, ci->to, s, 0);
        return;
    }
    put(O_COPY, ci->k, ci->to, TMP(KFLT(ci->k) ? XMM0 : RAX), 0);
}

static Ref hiddenpar;  /* the address for a big aggregate to return */
static Ref savearea;   /* variadic functions: where the registers are kept */
static int vgp, vfp, vst;

static void abi(void) {
    nalloc = 0;
    hiddenpar = savearea = 0;
    /* the parameters, at the start */
    nn = 0;
    int ni = 0, nf = 0, st = 0;
    if (fret.k == KAGG && agg[fret.agg].mem) {
        hiddenpar = newt(KL);
        put(O_COPY, KL, hiddenpar, TMP(RDI), 0);
        ni = 1;
    }
    /* count first, so the save area can come before anything touches the registers */
    int ni0 = ni;
    for (int j = 0; j < nfpar; j++) {
        Aty t = fpar[j];
        if (t.k == KAGG) {
            Agg *a = &agg[t.agg];
            int ai, af;
            if (aggregs(a, &ai, &af) && ni + ai <= 6 && nf + af <= 8) {
                ni += ai, nf += af;
            } else {
                int al = a->align > 8 ? 16 : 8;
                st = (st + al - 1) & ~(al - 1);
                st += round8(a->size);
            }
        } else if (KFLT(t.k)) {
            if (nf < 8)
                nf++;
            else
                st += 8;
        } else {
            if (ni < 6)
                ni++;
            else
                st += 8;
        }
    }
    if (fvararg) {
        savearea = newalloc(176, 16);
        vgp = ni, vfp = nf, vst = st;
        for (int k = ni; k < 6; k++)
            put(O_STORE, KL, 0, TMP(iregs[k]), memat(savearea, 8 * k))->aux = SL;
        if (vbe_noxmm)
            vfp = 8; /* no float arguments: va_arg of a double would take it from the stack */
        else
            for (int k = nf; k < 8; k++)
                put(O_STORE, KD, 0, TMP(XMM0 + k), memat(savearea, 48 + 16 * k))->aux = SD;
    }
    ni = ni0, nf = 0, st = 0;
    for (int j = 0; j < nfpar; j++) {
        Aty t = fpar[j];
        Ref pt = TMP(fpartmp[j]);
        if (t.k == KAGG) {
            Agg *a = &agg[t.agg];
            int ai, af;
            if (aggregs(a, &ai, &af) && ni + ai <= 6 && nf + af <= 8) {
                Ref s = slotfor(a);
                for (int e = 0; e < a->ne; e++)
                    storepart(TMP(a->ec[e] ? XMM0 + nf++ : iregs[ni++]), s, a, e);
                put(O_COPY, KL, pt, s, 0);
            } else {
                int al = a->align > 8 ? 16 : 8;
                st = (st + al - 1) & ~(al - 1);
                put(O_ADDR, KL, pt, memat(TMP(RBP), 16 + st), 0);
                st += round8(a->size);
            }
        } else if (KFLT(t.k)) {
            if (nf < 8)
                put(O_COPY, t.k, pt, TMP(XMM0 + nf++), 0);
            else {
                put(O_LOAD, t.k, pt, memat(TMP(RBP), 16 + st), 0)->aux = t.k == KS ? LS : LD;
                st += 8;
            }
        } else {
            if (ni < 6)
                put(O_COPY, t.k, pt, TMP(iregs[ni++]), 0);
            else {
                put(O_LOAD, t.k, pt, memat(TMP(RBP), 16 + st), 0)->aux = t.k == KL ? LL : LSW;
                st += 8;
            }
        }
    }
    int npre = nn;
    Ins *pre = amem(sizeof(Ins) * (npre + 1));
    memcpy(pre, nins, sizeof(Ins) * npre);
    nn = 0;

    for (int bi = 0; bi < nblk; bi++) {
        Blk *b = &blk[bi];
        if (bi == 0)
            for (int j = 0; j < npre; j++) {
                GROW(nins, nn, cn);
                nins[nn++] = pre[j];
            }
        for (int j = 0; j < b->n; j++) {
            Ins *i = &b->ins[j];
            if (i->op == O_CALL) {
                Ins c = *i;
                lowercall(&c);
                continue;
            }
            if (i->op == O_VASTART) {
                Ref t = i->a;
                put(O_STORE, KW, 0, icon(8 * vgp), memat(t, 0))->aux = SW;
                put(O_STORE, KW, 0, icon(48 + 16 * vfp), memat(t, 4))->aux = SW;
                Ref x = newt(KL);
                put(O_ADDR, KL, x, memat(TMP(RBP), 16 + vst), 0);
                put(O_STORE, KL, 0, x, memat(t, 8))->aux = SL;
                put(O_STORE, KL, 0, savearea, memat(t, 16))->aux = SL;
                continue;
            }
            GROW(nins, nn, cn);
            nins[nn++] = *i;
        }
        if (b->jk == J_RET) {
            b->jaux = 0;
            if (b->jarg && fret.k == KAGG) {
                Agg *a = &agg[fret.agg];
                if (a->mem) {
                    put(O_BLIT, KL, 0, b->jarg, hiddenpar)->aux = a->size;
                    put(O_COPY, KL, TMP(RAX), hiddenpar, 0);
                    b->jaux = 1 << RAX;
                } else {
                    Ref v[2];
                    int r[2], ri = 0, rf = 0;
                    for (int e = 0; e < a->ne; e++) {
                        v[e] = loadpart(b->jarg, a, e);
                        r[e] = a->ec[e] ? XMM0 + rf++ : (ri++ ? RDX : RAX);
                    }
                    for (int e = 0; e < a->ne; e++) {
                        put(O_COPY, partk(partsize(a, e), a->ec[e]), TMP(r[e]), v[e], 0);
                        b->jaux |= 1 << r[e];
                    }
                }
            } else if (b->jarg && fret.k >= 0) {
                int r = KFLT(fret.k) ? XMM0 : RAX;
                put(O_COPY, fret.k, TMP(r), b->jarg, 0);
                b->jaux = 1 << r;
            }
            b->jarg = 0;
        }
        setins(b);
    }
    /* the slots made here go to the start */
    if (nalloc && nblk) {
        Blk *b = &blk[0];
        nn = 0;
        for (int j = 0; j < nalloc; j++) {
            GROW(nins, nn, cn);
            nins[nn++] = allocs[j];
        }
        for (int j = 0; j < b->n; j++) {
            GROW(nins, nn, cn);
            nins[nn++] = b->ins[j];
        }
        setins(b);
    }
}

/* ---------- local variables into registers ---------- */
/* A slot whose address is only ever used to load from it and store to it, always with the same
 * width, becomes a temporary: a store a copy into it, a load a copy (or an extension) out of it.
 * The temporaries are not in SSA form, so there is nothing more to it. */
static void promote(void) {
    int n0 = ntmp;
    /* per temporary: 0 not a slot, 1 a candidate, 2 not promotable; the store kind seen */
    char *st = xcalloc(n0);
    signed char *sk = xcalloc(n0);
    signed char *lk = xcalloc(n0);
    for (int bi = 0; bi < nblk; bi++)
        for (int j = 0; j < blk[bi].n; j++) {
            Ins *i = &blk[bi].ins[j];
            if (i->op == O_ALLOC && ISTMP(i->to) && RK(i->a) == RCON && con[RV(i->a)].v <= 8 &&
                !(i->aux & 0x100)) {
                int t = RV(i->to);
                st[t] = st[t] ? 2 : 1;
                sk[t] = -1;
                lk[t] = -1;
            }
        }
    /* every use that is not the address of a load or a store spoils it */
#define SPOIL(r)                                                                                   \
    do {                                                                                           \
        if (ISTMP(r) && RV(r) < n0)                                                                \
            st[RV(r)] = 2;                                                                         \
        else if (RK(r) == RMEM) {                                                                  \
            Mem *m_ = &mem[RV(r)];                                                                 \
            if (ISTMP(m_->base) && RV(m_->base) < n0)                                              \
                st[RV(m_->base)] = 2;                                                              \
            if (ISTMP(m_->index) && RV(m_->index) < n0)                                            \
                st[RV(m_->index)] = 2;                                                             \
        }                                                                                          \
    } while (0)
    for (int bi = 0; bi < nblk; bi++) {
        Blk *b = &blk[bi];
        for (int j = 0; j < b->n; j++) {
            Ins *i = &b->ins[j];
            if (i->op == O_ALLOC)
                continue;
            if (i->op == O_LOAD && ISTMP(i->a) && st[RV(i->a)] == 1) {
                int t = RV(i->a);
                if (lk[t] < 0)
                    lk[t] = i->aux;
                else if (lsize[lk[t]] != lsize[i->aux] || (lk[t] >= LS) != (i->aux >= LS))
                    st[t] = 2;
                continue;
            }
            if (i->op == O_STORE && ISTMP(i->b) && st[RV(i->b)] == 1) {
                int t = RV(i->b);
                SPOIL(i->a);
                if (sk[t] < 0)
                    sk[t] = i->aux;
                else if (sk[t] != i->aux)
                    st[t] = 2;
                continue;
            }
            SPOIL(i->a);
            SPOIL(i->b);
            SPOIL(i->to);
        }
        if (b->jarg)
            SPOIL(b->jarg);
    }
#undef SPOIL
    /* the loads must fit the stores */
    int *var = xcalloc(sizeof(int) * n0);
    for (int t = 0; t < n0; t++) {
        if (st[t] != 1)
            continue;
        int vk;
        if (sk[t] >= 0) {
            static int s2l[] = {LSB, LSH, LSW, LL, LS, LD};
            int l = s2l[sk[t]];
            if (lk[t] >= 0 && (lsize[lk[t]] != lsize[l] || (lk[t] >= LS) != (l >= LS))) {
                st[t] = 2;
                continue;
            }
            vk = sk[t] == SS ? KS : sk[t] == SD ? KD : sk[t] == SL ? KL : KW;
        } else if (lk[t] >= 0) {
            vk = lk[t] == LS ? KS : lk[t] == LD ? KD : lk[t] == LL ? KL : KW;
        } else {
            vk = KL;
        }
        var[t] = RV(newt(vk));
    }
    /* the rewrite */
    for (int bi = 0; bi < nblk; bi++) {
        Blk *b = &blk[bi];
        for (int j = 0; j < b->n; j++) {
            Ins *i = &b->ins[j];
            if (i->op == O_ALLOC && ISTMP(i->to) && st[RV(i->to)] == 1) {
                i->op = O_NOP;
                i->to = 0;
                continue;
            }
            if (i->op == O_STORE && ISTMP(i->b) && RV(i->b) < n0 && st[RV(i->b)] == 1) {
                int v = var[RV(i->b)];
                int vk = tmp[v].kd;
                i->op = O_COPY;
                i->to = TMP(v);
                i->b = 0;
                i->k = vk;
                i->aux = 0;
                continue;
            }
            if (i->op == O_LOAD && ISTMP(i->a) && RV(i->a) < n0 && st[RV(i->a)] == 1) {
                int v = var[RV(i->a)];
                int l = i->aux;
                i->a = TMP(v);
                if (l == LSB || l == LUB || l == LSH || l == LUH ||
                    i->k == KL && (l == LSW || l == LUW)) {
                    i->op = O_EXT;
                } else {
                    i->op = O_COPY;
                    i->aux = 0;
                }
                continue;
            }
        }
    }
    free(st);
    free(sk);
    free(lk);
    free(var);
}


/* a definition that the next one in the same block overwrites before any use: gone
 * (a front end may set a variable to zero before it gives it its value) */
static void clearref(int *pendb, Ref r) {
    if (ISTMP(r))
        pendb[RV(r)] = -1;
    else if (RK(r) == RMEM) {
        Mem *m = &mem[RV(r)];
        clearref(pendb, m->base);
        clearref(pendb, m->index);
    }
}
static void deadcopies(void) {
    int *pend = xcalloc(sizeof(int) * ntmp), *pendb = xcalloc(sizeof(int) * ntmp);
    for (int t = 0; t < ntmp; t++)
        pendb[t] = -1;
    for (int bi = 0; bi < nblk; bi++) {
        Blk *b = &blk[bi];
        for (int j = 0; j < b->n; j++) {
            Ins *i = &b->ins[j];
            clearref(pendb, i->a);
            clearref(pendb, i->b);
            if (RK(i->to) == RMEM)
                clearref(pendb, i->to);
            if (!ISTMP(i->to) || RV(i->to) < NPHYS)
                continue;
            int t = RV(i->to);
            switch (i->op) {
            case O_COPY: case O_ADD: case O_SUB: case O_MUL: case O_AND: case O_OR: case O_XOR:
            case O_SHL: case O_SHR: case O_SAR: case O_NEG: case O_EXT: case O_CMP: case O_LOAD:
            case O_CAST:
                if (pendb[t] == bi) {
                    Ins *o = &b->ins[pend[t]];
                    o->op = O_NOP;
                    o->to = o->a = o->b = 0;
                }
                pend[t] = j;
                pendb[t] = bi;
                break;
            default:
                pendb[t] = -1;
            }
        }
        if (b->jarg)
            clearref(pendb, b->jarg);
        /* what is left pending lives on into the next blocks */
        for (int j = 0; j < b->n; j++)
            if (ISTMP(b->ins[j].to))
                pendb[RV(b->ins[j].to)] = -1;
    }
    free(pend);
    free(pendb);
}

/* ---------- definitions and uses ---------- */
static void countref(Ref r) {
    if (ISTMP(r))
        tmp[RV(r)].nuse++;
    else if (RK(r) == RMEM) {
        Mem *m = &mem[RV(r)];
        if (ISTMP(m->base))
            tmp[RV(m->base)].nuse++;
        if (ISTMP(m->index))
            tmp[RV(m->index)].nuse++;
    }
}
static void usedef(void) {
    for (int t = 0; t < ntmp; t++) {
        tmp[t].ndef = tmp[t].nuse = 0;
        tmp[t].defb = -1;
    }
    for (int bi = 0; bi < nblk; bi++) {
        Blk *b = &blk[bi];
        for (int j = 0; j < b->n; j++) {
            Ins *i = &b->ins[j];
            if (ISTMP(i->to)) {
                Tmp *t = &tmp[RV(i->to)];
                t->ndef++;
                t->defb = bi;
                t->defi = j;
            } else if (RK(i->to) == RMEM)
                countref(i->to);
            countref(i->a);
            countref(i->b);
        }
        countref(b->jarg);
    }
}

/* ---------- instruction selection ---------- */
static int fits32(i64 v) {
    return v == (i64)(int32_t)v;
}
static Ins *defof(Ref r) {
    if (!ISTMP(r) || RV(r) < NPHYS)
        return NULL;
    Tmp *t = &tmp[RV(r)];
    if (t->ndef != 1 || t->defb < 0)
        return NULL;
    return &blk[t->defb].ins[t->defi];
}
/* an integer constant, or a temporary that holds one */
static int isconst(Ref r, i64 *v) {
    if (RK(r) == RCON && con[RV(r)].k == 0) {
        *v = con[RV(r)].v;
        return 1;
    }
    Ins *d = defof(r);
    if (d && d->op == O_COPY && !KFLT(d->k) && RK(d->a) == RCON && con[RV(d->a)].k == 0) {
        *v = con[RV(d->a)].v;
        if (d->k == KW)
            *v = (int32_t)*v;
        return 1;
    }
    return 0;
}
/* a temporary whose value never changes once it is there: defined once */
static int fixed(Ref r) {
    if (!ISTMP(r) || RV(r) < NPHYS)
        return 0;
    return tmp[RV(r)].ndef == 1 && tmp[RV(r)].defb >= 0;
}
/* while selecting: the block, and the last definition of each temporary in it so far */
static int iselb, *sdef, *sdefb, nsdef;
/* x read by the definition d (of a temporary) has the same value here: x never changes, or d is
 * earlier in this block and x was not set since */
static int fixat(Ref x, Ins *d) {
    if (fixed(x))
        return 1;
    if (!ISTMP(x) || RV(x) < NPHYS || RV(x) >= nsdef || !ISTMP(d->to))
        return 0;
    Tmp *t = &tmp[RV(d->to)];
    if (t->defb != iselb)
        return 0;
    return !(sdefb[RV(x)] == iselb && sdef[RV(x)] > t->defi);
}

static Ref slotmem(int t, i64 disp) {
    return newmem(0, 0, 0, disp, -1, tmp[t].slot);
}
static Ref memoff(Ref m, i64 off) {
    Mem o = mem[RV(m)];
    return newmem(o.base, o.index, o.scale, o.disp + off, o.con, o.slot);
}

static Ref ireg(Ref r, int k);
static int scaled(Ref r, Ref *idx, int *sc) {
    Ins *d = defof(r);
    i64 v;
    if (!d || d->k != KL || !fixat(d->a, d) || tmp[RV(d->a)].slotaddr)
        return 0;
    if (d->op == O_MUL && isconst(d->b, &v) && (v == 1 || v == 2 || v == 4 || v == 8)) {
        *idx = d->a;
        *sc = (int)v;
        return 1;
    }
    if (d->op == O_SHL && isconst(d->b, &v) && v >= 0 && v <= 3) {
        *idx = d->a;
        *sc = 1 << v;
        return 1;
    }
    return 0;
}

/* base + index * scale: an added constant on either goes into the displacement */
static Ref bimem(Ref base, Ref idx, int sc) {
    i64 disp = 0, v;
    for (int k = 0; k < 2; k++) {
        Ref *r = k ? &idx : &base;
        Ins *d = defof(*r);
        if (d && d->op == O_ADD && d->k == KL && isconst(d->b, &v) && fits32(v * (k ? sc : 1)) &&
            fixat(d->a, d) && !tmp[RV(d->a)].slotaddr) {
            disp += v * (k ? sc : 1);
            *r = d->a;
        }
    }
    if (!fits32(disp))
        return newmem(base, idx, sc, 0, -1, -1);
    return newmem(base, idx, sc, disp, -1, -1);
}

/* an address as a memory operand: the additions that make it fold into it */
static Ref addr(Ref r) {
    i64 v;
    if (RK(r) == RMEM) {
        Mem m = mem[RV(r)];
        if (ISTMP(m.base) && RV(m.base) >= NPHYS) {
            Ref a = addr(m.base);
            if (fits32(mem[RV(a)].disp + m.disp)) {
                mem[RV(a)].disp += m.disp;
                return a;
            }
            Ref x = ireg(m.base, KL);
            return newmem(x, 0, 0, m.disp, -1, -1);
        }
        if (RK(m.base) == RCON && !m.index) {
            /* a constant or symbol as the base (a part of a global struct): fold it in */
            Ref a = addr(m.base);
            if (fits32(mem[RV(a)].disp + m.disp) && !mem[RV(a)].base) {
                mem[RV(a)].disp += m.disp;
                return a;
            }
            Ref x = ireg(m.base, KL);
            return newmem(x, 0, 0, m.disp, -1, -1);
        }
        return newmem(m.base, m.index, m.scale, m.disp, m.con, m.slot);
    }
    if (RK(r) == RCON) {
        Con *c = &con[RV(r)];
        if (c->k == 1)
            return newmem(0, 0, 0, 0, RV(r), -1);
        if (fits32(c->v))
            return newmem(0, 0, 0, c->v, -1, -1);
        return newmem(ireg(r, KL), 0, 0, 0, -1, -1);
    }
    int t = RV(r);
    if (t >= NPHYS && tmp[t].slotaddr)
        return slotmem(t, 0);
    Ins *d = defof(r);
    if (d && d->k == KL) {
        if (d->op == O_ADD) {
            Ref a = d->a, b = d->b;
            if (isconst(a, &v) && !isconst(b, &v)) {
                Ref x = a;
                a = b;
                b = x;
            }
            if (isconst(b, &v) && fits32(v) && (fixat(a, d) || RK(a) == RCON)) {
                Ref m = addr(a);
                if (fits32(mem[RV(m)].disp + v)) {
                    mem[RV(m)].disp += v;
                    return m;
                }
            }
            /* a symbol and an index: the address of the symbol into a register first */
            if (RK(a) == RCON && con[RV(a)].k == 1 && fixat(b, d) && !tmp[RV(b)].slotaddr) {
                Ref x = a;
                a = b;
                b = x;
            }
            if (RK(b) == RCON && con[RV(b)].k == 1 && fixat(a, d) && !tmp[RV(a)].slotaddr) {
                Ref idx = a;
                int sc = 1;
                scaled(a, &idx, &sc);
                Ref base = ireg(b, KL);
                return newmem(base, idx, sc, 0, -1, -1);
            }
            if (fixat(a, d) && fixat(b, d) && !tmp[RV(a)].slotaddr && !tmp[RV(b)].slotaddr) {
                Ref idx;
                int sc;
                if (scaled(b, &idx, &sc))
                    return bimem(a, idx, sc);
                if (scaled(a, &idx, &sc))
                    return bimem(b, idx, sc);
                return bimem(a, b, 1);
            }
            if (fixed(b) && tmp[RV(b)].slotaddr && fixat(a, d) && !tmp[RV(a)].slotaddr) {
                Ref m = slotmem(RV(b), 0);
                mem[RV(m)].index = a;
                mem[RV(m)].scale = 1;
                return m;
            }
            if (fixed(a) && tmp[RV(a)].slotaddr && fixat(b, d) && !tmp[RV(b)].slotaddr) {
                Ref m = slotmem(RV(a), 0);
                Ref idx;
                int sc;
                if (scaled(b, &idx, &sc)) {
                    mem[RV(m)].index = idx;
                    mem[RV(m)].scale = sc;
                } else {
                    mem[RV(m)].index = b;
                    mem[RV(m)].scale = 1;
                }
                return m;
            }
        }
        if (d->op == O_COPY && (fixat(d->a, d) || RK(d->a) == RCON && con[RV(d->a)].k == 1))
            return addr(d->a);
    }
    return newmem(r, 0, 0, 0, -1, -1);
}

/* a value in a register of class k */
static Ref ireg(Ref r, int k) {
    if (ISTMP(r)) {
        int t = RV(r);
        if (t >= NPHYS && tmp[t].slotaddr) {
            Ref x = newt(KL);
            put(X_LEA, KL, x, slotmem(t, 0), 0);
            return x;
        }
        return r;
    }
    if (RK(r) == RMEM) {
        Ref x = newt(KL);
        put(X_LEA, KL, x, addr(r), 0);
        return x;
    }
    Con *c = &con[RV(r)];
    Ref x = newt(k);
    if (c->k == 1) {
        put(X_LEA, KL, x, newmem(0, 0, 0, 0, RV(r), -1), 0);
        return x;
    }
    if (KFLT(k)) {
        if (c->v == 0) {
            put(X_FZERO, k, x, 0, 0);
            return x;
        }
        Ref y = newt(k == KS ? KW : KL);
        put(X_MOV, k == KS ? KW : KL, y, r, 0);
        put(X_CAST, k, x, y, 0);
        return x;
    }
    put(X_MOV, k, x, r, 0);
    return x;
}
/* a register or an immediate that fits */
static Ref iarg(Ref r, int k) {
    i64 v;
    if (!KFLT(k) && isconst(r, &v)) {
        if (k == KW)
            return icon((int32_t)v);
        if (fits32(v))
            return icon(v);
        if (RK(r) == RCON)
            return ireg(r, k);
    }
    return ireg(r, k);
}
/* the source of a move: anything but a float constant */
static Ref mval(Ref r, int k) {
    i64 v;
    if (!KFLT(k) && isconst(r, &v))
        return icon(k == KW ? (int32_t)v : v);
    return ireg(r, k);
}

static int iccmap[] = {XZ, XNZ, XL, XLE, XG, XGE, XB, XBE, XA, XAE};

/* a compare: sets the flags, gives the condition */
static int selcmp(Ins *i) {
    int k = i->k2, cc = i->aux;
    Ref a = i->a, b = i->b;
    i64 v;
    if (!KFLT(k)) {
        cc = iccmap[cc];
        if (isconst(a, &v) && !isconst(b, &v)) {
            Ref x = a;
            a = b;
            b = x;
            cc = ccswap[cc];
        }
        Ref ra = ireg(a, k);
        Ref rb = iarg(b, k);
        if (RK(rb) == RCON && con[RV(rb)].v == 0)
            put(X_TEST, k, 0, ra, ra);
        else
            put(X_CMP, k, 0, ra, rb);
        return cc;
    }
    Ref ra = ireg(a, k), rb = ireg(b, k);
    switch (cc) {
    case CFEQ: put(X_FCMP, k, 0, ra, rb); return XFEQ;
    case CFNE: put(X_FCMP, k, 0, ra, rb); return XFNE;
    case CFGT: put(X_FCMP, k, 0, ra, rb); return XA;
    case CFGE: put(X_FCMP, k, 0, ra, rb); return XAE;
    case CFLT: put(X_FCMP, k, 0, rb, ra); return XA;
    case CFLE: put(X_FCMP, k, 0, rb, ra); return XAE;
    case CFO: put(X_FCMP, k, 0, ra, rb); return XNP;
    default: put(X_FCMP, k, 0, ra, rb); return XP;
    }
}

static void blit(Ref ms, Ref md, int n) {
    if (n > 64) {
        put(X_LEA, KL, TMP(RSI), ms, 0);
        put(X_LEA, KL, TMP(RDI), md, 0);
        put(X_MOV, KL, TMP(RCX), icon(n), 0);
        put(X_REPMOVS, KL, 0, 0, 0);
        return;
    }
    int off = 0;
    static int sz[] = {8, 4, 2, 1};
    static int lk[] = {LL, LUW, LUH, LUB};
    static int sk[] = {SL, SW, SH, SB};
    for (int j = 0; j < 4; j++)
        while (n - off >= sz[j]) {
            int k = sz[j] == 8 ? KL : KW;
            Ref t = newt(k);
            put(X_LOAD, k, t, memoff(ms, off), 0)->aux = lk[j];
            put(X_STORE, k, 0, t, memoff(md, off))->aux = sk[j];
            off += sz[j];
        }
}

static int alu(int op) {
    switch (op) {
    case O_ADD: return A_ADD;
    case O_SUB: return A_SUB;
    case O_AND: return A_AND;
    case O_OR: return A_OR;
    case O_XOR: return A_XOR;
    default: return A_IMUL;
    }
}

/* 2^63 as a float of class k, in a register */
static Ref two63(int k) {
    Ref c = k == KS ? icon(0x5f000000) : icon(0x43e0000000000000ll);
    return ireg(c, k);
}

static void sel(Ins *i) {
    Ref to = i->to, a = i->a, b = i->b;
    int k = i->k;
    i64 v;
    switch (i->op) {
    case O_ALLOC:
        if (RK(a) != RCON) {
            /* a size known only now: below the stack (alloca, variable-length arrays) */
            Ref x = newt(KL);
            put(X_MOV, KL, x, ireg(a, KL), 0);
            put(X_ALU, KL, x, icon(15), 0)->aux = A_ADD;
            put(X_ALU, KL, x, icon(-16), 0)->aux = A_AND;
            put(X_SALLOC, KL, to, x, 0);
            dynstack = 1;
        }
        return;
    case O_NOP:
        return;
    case O_COPY:
        if (ISTMP(a) && !(RV(a) >= NPHYS && tmp[RV(a)].slotaddr)) {
            put(X_MOV, k, to, a, 0);
        } else if (RK(a) == RCON && con[RV(a)].k == 0 && !KFLT(k)) {
            put(X_MOV, k, to, a, 0);
        } else if (!KFLT(k)) {
            put(X_LEA, KL, to, addr(a), 0);
        } else {
            put(X_MOV, k, to, ireg(a, k), 0);
        }
        return;
    case O_ADDR:
        put(X_LEA, KL, to, addr(a), 0);
        return;
    case O_ADD:
    case O_SUB:
    case O_AND:
    case O_OR:
    case O_XOR:
    case O_MUL:
    case O_DIV:
        if (KFLT(k)) {
            static int fop[] = {[O_ADD] = A_ADD, [O_SUB] = A_SUB, [O_MUL] = A_IMUL, [O_DIV] = 9};
            Ref d = b == to ? newt(k) : to;
            Ref rb = ireg(b, k);
            put(X_MOV, k, d, ireg(a, k), 0);
            put(X_FALU, k, d, rb, 0)->aux = fop[i->op];
            if (d != to)
                put(X_MOV, k, to, d, 0);
            return;
        }
        if (i->op == O_DIV)
            goto div;
        if (i->op != O_SUB && isconst(a, &v) && !isconst(b, &v)) {
            Ref x = a;
            a = b;
            b = x;
        }
        if (i->op == O_MUL && isconst(b, &v) && (k == KW || fits32(v))) {
            put(X_IMUL3, k, to, ireg(a, k), icon(k == KW ? (int32_t)v : v));
            return;
        }
        {
            Ref d = b == to ? newt(k) : to;
            Ref rb = iarg(b, k);
            put(X_MOV, k, d, mval(a, k), 0);
            put(X_ALU, k, d, rb, 0)->aux = alu(i->op);
            if (d != to)
                put(X_MOV, k, to, d, 0);
        }
        return;
    case O_NEG:
        if (KFLT(k)) {
            int ik = k == KS ? KW : KL;
            Ref x = newt(ik);
            put(X_CAST, ik, x, ireg(a, k), 0);
            put(X_ALU, ik, x, ireg(icon(k == KS ? (i64)0x80000000 : (i64)0x8000000000000000ull), ik), 0)
                ->aux = A_XOR;
            put(X_CAST, k, to, x, 0);
            return;
        }
        put(X_MOV, k, to, mval(a, k), 0);
        put(X_NEG, k, to, 0, 0);
        return;
    case O_REM:
    case O_UDIV:
    case O_UREM:
    div : {
        int sg = i->op == O_DIV || i->op == O_REM;
        Ref rb = ireg(b, k);
        put(X_MOV, k, TMP(RAX), mval(a, k), 0);
        if (sg)
            put(X_CQO, k, 0, 0, 0);
        else
            put(X_MOV, KW, TMP(RDX), icon(0), 0);
        put(X_DIV, k, 0, rb, 0)->aux = sg;
        put(X_MOV, k, to, TMP(i->op == O_REM || i->op == O_UREM ? RDX : RAX), 0);
        return;
    }
    case O_SAR:
    case O_SHR:
    case O_SHL: {
        int sh = i->op == O_SAR ? SH_SAR : i->op == O_SHR ? SH_SHR : SH_SHL;
        if (isconst(b, &v)) {
            put(X_MOV, k, to, mval(a, k), 0);
            put(X_SHIFT, k, to, icon(v & (k == KL ? 63 : 31)), 0)->aux = sh;
            return;
        }
        Ref d = b == to ? newt(k) : to;
        Ref rb = ireg(b, KW);
        put(X_MOV, k, d, mval(a, k), 0);
        put(X_MOV, KW, TMP(RCX), rb, 0);
        put(X_SHIFT, k, d, TMP(RCX), 0)->aux = sh;
        if (d != to)
            put(X_MOV, k, to, d, 0);
        return;
    }
    case O_CMP: {
        int cc = selcmp(i);
        if (cc == XFEQ || cc == XFNE) {
            Ref x = newt(KW);
            put(X_SETCC, k, to, 0, 0)->aux = cc == XFEQ ? XZ : XNZ;
            put(X_SETCC, KW, x, 0, 0)->aux = cc == XFEQ ? XNP : XP;
            put(X_ALU, KW, to, x, 0)->aux = cc == XFEQ ? A_AND : A_OR;
            return;
        }
        put(X_SETCC, k, to, 0, 0)->aux = cc;
        return;
    }
    case O_STORE: {
        Ref m = addr(b);
        int s = i->aux;
        if (s == SS || s == SD) {
            if (RK(a) == RCON) {
                s = s == SS ? SW : SL;
                put(X_STORE, s == SW ? KW : KL, 0, iarg(a, s == SW ? KW : KL), m)->aux = s;
                return;
            }
            put(X_STORE, s == SS ? KS : KD, 0, ireg(a, s == SS ? KS : KD), m)->aux = s;
            return;
        }
        int kk = s == SL ? KL : KW;
        put(X_STORE, kk, 0, iarg(a, kk), m)->aux = s;
        return;
    }
    case O_LOAD:
        put(X_LOAD, k, to, addr(a), 0)->aux = i->aux;
        return;
    case O_EXT:
        if (isconst(a, &v)) {
            switch (i->aux) {
            case LSB: v = (int8_t)v; break;
            case LUB: v = (uint8_t)v; break;
            case LSH: v = (int16_t)v; break;
            case LUH: v = (uint16_t)v; break;
            case LSW: v = (int32_t)v; break;
            case LUW: v = (uint32_t)v; break;
            }
            put(X_MOV, k, to, icon(v), 0);
            return;
        }
        if ((i->aux == LSW || i->aux == LUW) && k == KW) {
            put(X_MOV, KW, to, ireg(a, KW), 0);
            return;
        }
        put(X_EXT, k, to, ireg(a, KL), 0)->aux = i->aux;
        return;
    case O_EXTS:
        put(X_CVT, KD, to, ireg(a, KS), 0)->aux = CV_F2F | KS << 4;
        return;
    case O_TRUNCD:
        put(X_CVT, KS, to, ireg(a, KD), 0)->aux = CV_F2F | KD << 4;
        return;
    case O_STOSI:
    case O_DTOSI: {
        int fk = i->op == O_STOSI ? KS : KD;
        put(X_CVT, k, to, ireg(a, fk), 0)->aux = CV_F2I | fk << 4;
        return;
    }
    case O_STOUI:
    case O_DTOUI: {
        int fk = i->op == O_STOUI ? KS : KD;
        Ref ra = ireg(a, fk);
        if (k == KW) {
            Ref x = newt(KL);
            put(X_CVT, KL, x, ra, 0)->aux = CV_F2I | fk << 4;
            put(X_MOV, KW, to, x, 0);
            return;
        }
        /* below 2^63 directly; above with 2^63 taken off and put back as the top bit */
        Ref t1 = newt(KL), f2 = newt(fk), t2 = newt(KL), d = newt(KL);
        put(X_CVT, KL, t1, ra, 0)->aux = CV_F2I | fk << 4;
        Ref m = two63(fk);
        put(X_MOV, fk, f2, ra, 0);
        put(X_FALU, fk, f2, m, 0)->aux = A_SUB;
        put(X_CVT, KL, t2, f2, 0)->aux = CV_F2I | fk << 4;
        put(X_ALU, KL, t2, ireg(icon((i64)0x8000000000000000ull), KL), 0)->aux = A_XOR;
        put(X_MOV, KL, d, t1, 0);
        put(X_TEST, KL, 0, t1, t1);
        put(X_CMOV, KL, d, t2, 0)->aux = XS;
        put(X_MOV, KL, to, d, 0);
        return;
    }
    case O_SWTOF:
    case O_SLTOF: {
        int ik = i->op == O_SWTOF ? KW : KL;
        put(X_CVT, k, to, ireg(a, ik), 0)->aux = CV_I2F | ik << 4;
        return;
    }
    case O_UWTOF: {
        Ref x = newt(KL);
        put(X_EXT, KL, x, ireg(a, KW), 0)->aux = LUW;
        put(X_CVT, k, to, x, 0)->aux = CV_I2F | KL << 4;
        return;
    }
    case O_ULTOF: {
        /* negative as a signed number: half of it (keeping the lowest bit), converted, doubled */
        Ref ra = ireg(a, KL);
        int ik = k == KS ? KW : KL;
        Ref f1 = newt(k), h = newt(KL), lo = newt(KL), f2 = newt(k), i1 = newt(ik), i2 = newt(ik);
        Ref d = newt(ik);
        put(X_CVT, k, f1, ra, 0)->aux = CV_I2F | KL << 4;
        put(X_MOV, KL, h, ra, 0);
        put(X_SHIFT, KL, h, icon(1), 0)->aux = SH_SHR;
        put(X_MOV, KL, lo, ra, 0);
        put(X_ALU, KL, lo, icon(1), 0)->aux = A_AND;
        put(X_ALU, KL, h, lo, 0)->aux = A_OR;
        put(X_CVT, k, f2, h, 0)->aux = CV_I2F | KL << 4;
        put(X_FALU, k, f2, f2, 0)->aux = A_ADD;
        put(X_CAST, ik, i1, f1, 0);
        put(X_CAST, ik, i2, f2, 0);
        put(X_MOV, ik, d, i1, 0);
        put(X_TEST, KL, 0, ra, ra);
        put(X_CMOV, ik, d, i2, 0)->aux = XS;
        put(X_CAST, k, to, d, 0);
        return;
    }
    case O_CAST:
        if (KFLT(k)) {
            if (RK(a) == RCON) {
                put(X_MOV, k, to, ireg(a, k), 0);
                return;
            }
            put(X_CAST, k, to, ireg(a, k == KS ? KW : KL), 0);
        } else
            put(X_CAST, k, to, ireg(a, k == KW ? KS : KD), 0);
        return;
    case O_SQRT:
        put(X_SQRT, k, to, ireg(a, k), 0);
        return;
    case O_BLIT:
        {
            Ref ms = addr(a);
            Ref md = addr(b);
            blit(ms, md, i->aux);
        }
        return;
    case O_CALL: {
        Ref t = a;
        if (!(RK(a) == RCON && con[RV(a)].k == 1))
            t = ireg(a, KL);
        put(X_CALL, KL, 0, t, 0)->aux = i->aux;
        return;
    }
    case O_SPADJ:
        put(X_SPADJ, KL, 0, 0, 0)->aux = i->aux;
        return;
    case O_ASM:
        put(X_ASM, KL, 0, 0, 0)->aux = i->aux;
        return;
    }
    die("cannot select instruction");
}

static void isel(void) {
    /* the slots */
    nslot = 0;
    for (int bi = 0; bi < nblk; bi++)
        for (int j = 0; j < blk[bi].n; j++) {
            Ins *i = &blk[bi].ins[j];
            if (i->op == O_ALLOC && RK(i->a) == RCON) {
                int t = RV(i->to);
                int sz = (int)con[RV(i->a)].v;
                tmp[t].slotaddr = 1;
                tmp[t].slot = newslot(sz ? sz : 1, i->aux & 0xff);
            }
        }
    nallocslots = nslot;
    usedef();
    nsdef = ntmp;
    sdef = xcalloc(sizeof(int) * (nsdef + 1));
    sdefb = xcalloc(sizeof(int) * (nsdef + 1));
    for (int t = 0; t < nsdef; t++)
        sdefb[t] = -1;
    Ins **mi = xcalloc(sizeof(Ins *) * (nblk + 1));
    int *mn = xcalloc(sizeof(int) * (nblk + 1));
    for (int bi = 0; bi < nblk; bi++) {
        Blk *b = &blk[bi];
        nn = 0;
        /* a compare right before the jnz that is its only use goes into the jump */
        Ins *fuse = NULL;
        if (b->jk == J_JNZ && b->n && ISTMP(b->jarg)) {
            Ins *l = &b->ins[b->n - 1];
            if (l->op == O_CMP && l->to == b->jarg && tmp[RV(l->to)].nuse == 1)
                fuse = l;
        }
        iselb = bi;
        for (int j = 0; j < b->n; j++) {
            Ins *i = &b->ins[j];
            if (i != fuse)
                sel(i);
            if (ISTMP(i->to) && RV(i->to) < nsdef) {
                sdef[RV(i->to)] = j;
                sdefb[RV(i->to)] = bi;
            }
        }
        if (b->jk == J_JNZ) {
            i64 v;
            if (fuse) {
                b->cc = selcmp(fuse);
                b->jk = J_JCC;
            } else if (isconst(b->jarg, &v)) {
                b->jk = J_JMP;
                if (!v)
                    b->s1 = b->s2;
                b->s2 = -1;
            } else {
                int k = ISTMP(b->jarg) && tmp[RV(b->jarg)].kd == KL ? KL : KW;
                Ref r = ireg(b->jarg, k);
                put(X_TEST, k, 0, r, r);
                b->cc = XNZ;
                b->jk = J_JCC;
            }
            b->jarg = 0;
        }
        mi[bi] = xrealloc(NULL, sizeof(Ins) * (nn ? nn : 1));
        memcpy(mi[bi], nins, sizeof(Ins) * nn);
        mn[bi] = nn;
        nn = 0;
    }
    for (int bi = 0; bi < nblk; bi++) {
        free(blk[bi].ins);
        blk[bi].ins = mi[bi];
        blk[bi].n = blk[bi].cap = mn[bi];
    }
    free(mi);
    free(mn);
    free(sdef);
    free(sdefb);
    nsdef = 0;
}

/* ---------- the flow graph ---------- */
static int nothread;
static int *rpo;
static int nrpo;

static void cfg(void) {
    /* jumps to blocks that only jump on go straight there */
    for (int bi = 0; bi < nblk && !nothread; bi++) {
        Blk *b = &blk[bi];
        for (int s = 0; s < 2; s++) {
            int *t = s ? &b->s2 : &b->s1;
            for (int hop = 0; *t >= 0 && hop < 8; hop++) {
                Blk *c = &blk[*t];
                if (c->n || c->jk != J_JMP || c->s1 == *t)
                    break;
                *t = c->s1;
            }
        }
        if (b->jk == J_JCC && b->s1 == b->s2) {
            /* both ways to the same place: the compare is not needed (dce takes it) */
            b->jk = J_JMP;
            b->s2 = -1;
        }
    }
    /* what can be reached, depth first */
    int *seen = xcalloc(sizeof(int) * nblk);
    int *stk = xcalloc(sizeof(int) * (nblk + 1) * 2);
    int *post = xcalloc(sizeof(int) * (nblk + 1));
    int np = 0, sp = 0;
    stk[sp++] = 0;
    stk[sp++] = 0;
    seen[0] = 1;
    while (sp) {
        int bi = stk[sp - 2], st = stk[sp - 1];
        Blk *b = &blk[bi];
        int nx = st == 0 ? b->s1 : st == 1 ? b->s2 : -2;
        if (nx == -2) {
            post[np++] = bi;
            sp -= 2;
            continue;
        }
        stk[sp - 1]++;
        if (nx >= 0 && !seen[nx]) {
            seen[nx] = 1;
            stk[sp++] = nx;
            stk[sp++] = 0;
        }
    }
    /* the blocks that are left keep their order */
    int *map = xcalloc(sizeof(int) * nblk);
    int n = 0;
    for (int bi = 0; bi < nblk; bi++) {
        if (seen[bi]) {
            map[bi] = n;
            if (n != bi)
                blk[n] = blk[bi];
            n++;
        } else {
            map[bi] = -1;
            free(blk[bi].ins);
            free(blk[bi].pred);
        }
    }
    nblk = n;
    for (int bi = 0; bi < nblk; bi++) {
        Blk *b = &blk[bi];
        if (b->s1 >= 0)
            b->s1 = map[b->s1];
        if (b->s2 >= 0)
            b->s2 = map[b->s2];
        b->npred = 0;
        b->loop = 0;
    }
    for (int bi = 0; bi < nblk; bi++) {
        Blk *b = &blk[bi];
        int s[2] = {b->s1, b->s2};
        for (int j = 0; j < 2; j++)
            if (s[j] >= 0) {
                Blk *c = &blk[s[j]];
                GROW(c->pred, c->npred, c->cpred);
                c->pred[c->npred++] = bi;
            }
    }
    free(rpo);
    rpo = xcalloc(sizeof(int) * (nblk + 1));
    nrpo = 0;
    for (int j = np - 1; j >= 0; j--)
        rpo[nrpo++] = map[post[j]];
    for (int j = 0; j < nrpo; j++)
        blk[rpo[j]].rpo = j;
    /* loop depth, roughly: each back edge makes the blocks between its ends one deeper */
    for (int bi = 0; bi < nblk; bi++) {
        Blk *b = &blk[bi];
        int s[2] = {b->s1, b->s2};
        for (int j = 0; j < 2; j++)
            if (s[j] >= 0 && blk[s[j]].rpo <= b->rpo)
                for (int r = blk[s[j]].rpo; r <= b->rpo; r++)
                    blk[rpo[r]].loop++;
    }
    free(seen);
    free(stk);
    free(post);
    free(map);
}

/* ---------- what each instruction reads and writes ---------- */
static int uses[48], defs[48];
static int nu, nd;
static void addu(Ref r) {
    if (ISTMP(r)) {
        int t = RV(r);
        if (t != RSP && t != RBP)
            uses[nu++] = t;
    } else if (RK(r) == RMEM) {
        Mem *m = &mem[RV(r)];
        addu(m->base);
        addu(m->index);
    }
}
static void addd(Ref r) {
    if (ISTMP(r) && RV(r) != RSP && RV(r) != RBP)
        defs[nd++] = RV(r);
}
static int callersaved[] = {RAX, RCX, RDX, RSI, RDI, R8, R9, R10, R11};
static void insregs(Ins *i) {
    nu = nd = 0;
    switch (i->op) {
    case X_MOV:
    case X_LOAD:
    case X_LEA:
    case X_EXT:
    case X_CVT:
    case X_CAST:
    case X_SQRT:
    case X_IMUL3:
        addu(i->a);
        addd(i->to);
        break;
    case X_SETCC:
    case X_FZERO:
        addd(i->to);
        break;
    case X_SALLOC:
        addu(i->a);
        addd(i->to);
        break;
    case X_STORE:
    case X_CMP:
    case X_TEST:
    case X_FCMP:
        addu(i->a);
        addu(i->b);
        break;
    case X_ALU:
    case X_FALU:
    case X_SHIFT:
    case X_CMOV:
        addu(i->to);
        addu(i->a);
        addd(i->to);
        break;
    case X_NEG:
    case X_NOT:
        addu(i->to);
        addd(i->to);
        break;
    case X_CQO:
        uses[nu++] = RAX;
        defs[nd++] = RDX;
        break;
    case X_DIV:
        addu(i->a);
        uses[nu++] = RAX;
        uses[nu++] = RDX;
        defs[nd++] = RAX;
        defs[nd++] = RDX;
        break;
    case X_CALL: {
        addu(i->a);
        if (i->aux >> 9 & 1) { /* ms_abi: the argument registers by their place */
            static const int msregs[4] = {RCX, RDX, R8, R9};
            for (int j = 0; j < (i->aux & 15); j++)
                uses[nu++] = i->aux >> (12 + j) & 1 ? XMM0 + j : msregs[j];
            for (int j = 0; j < 9; j++)
                defs[nd++] = callersaved[j];
            for (int j = 0; j < 16; j++)
                defs[nd++] = XMM0 + j;
            break;
        }
        int ni = i->aux & 15, nf = i->aux >> 4 & 15;
        for (int j = 0; j < ni; j++)
            uses[nu++] = iregs[j];
        for (int j = 0; j < nf; j++)
            uses[nu++] = XMM0 + j;
        if (i->aux >> 8 & 1)
            uses[nu++] = RAX;
        for (int j = 0; j < 9; j++)
            defs[nd++] = callersaved[j];
        for (int j = 0; j < 16; j++)
            defs[nd++] = XMM0 + j;
        break;
    }
    case X_REPMOVS:
        uses[nu++] = RSI;
        uses[nu++] = RDI;
        uses[nu++] = RCX;
        defs[nd++] = RSI;
        defs[nd++] = RDI;
        defs[nd++] = RCX;
        break;
    case X_ASM: {
        AsmIns *a = &asms[i->aux];
        for (int j = 0; j < a->nop; j++) {
            AsmOpnd *o = &a->op[j];
            if (o->kind == 'i' || o->kind == 'b' || o->kind == 'm')
                uses[nu++] = o->reg;
            if (o->kind == 'o' || o->kind == 'b')
                defs[nd++] = o->reg;
        }
        for (int r = 0; r < NPHYS; r++)
            if (a->clob >> r & 1)
                defs[nd++] = r;
        break;
    }
    }
}
static int pure(Ins *i) {
    switch (i->op) {
    case X_MOV: case X_LOAD: case X_LEA: case X_EXT: case X_CVT: case X_CAST: case X_SQRT:
    case X_IMUL3: case X_SETCC: case X_FZERO: case X_ALU: case X_FALU: case X_SHIFT: case X_CMOV:
    case X_NEG: case X_NOT:
        return 1;
    }
    return 0;
}
static int setsflags(Ins *i) {
    switch (i->op) {
    case X_CMP: case X_TEST: case X_FCMP: case X_ALU: case X_SHIFT: case X_NEG: case X_IMUL3:
    case X_DIV: case X_CALL: case X_SPADJ: case X_SALLOC: case X_ASM:
        return 1;
    }
    return 0;
}

/* ---------- liveness ---------- */
static int nw;
#define BSET(s, t) ((s)[(t) >> 6] |= (u64)1 << ((t)&63))
#define BCLR(s, t) ((s)[(t) >> 6] &= ~((u64)1 << ((t)&63)))
#define BHAS(s, t) ((s)[(t) >> 6] >> ((t)&63) & 1)

static void jregs(Blk *b) {
    /* the registers a block end reads */
    nu = nd = 0;
    if (b->jk == J_RET)
        for (int r = 0; r < NPHYS; r++)
            if (b->jaux >> r & 1)
                uses[nu++] = r;
}

static void liveness(void) {
    nw = (ntmp + 63) / 64;
    u64 *gen = xcalloc(sizeof(u64) * nw * nblk);
    u64 *kill = xcalloc(sizeof(u64) * nw * nblk);
    for (int bi = 0; bi < nblk; bi++) {
        Blk *b = &blk[bi];
        free(b->in);
        free(b->out);
        b->in = xcalloc(sizeof(u64) * nw);
        b->out = xcalloc(sizeof(u64) * nw);
        u64 *g = gen + (size_t)bi * nw, *k = kill + (size_t)bi * nw;
        jregs(b);
        for (int j = 0; j < nu; j++)
            BSET(g, uses[j]);
        for (int j = b->n - 1; j >= 0; j--) {
            insregs(&b->ins[j]);
            for (int d = 0; d < nd; d++) {
                BSET(k, defs[d]);
                BCLR(g, defs[d]);
            }
            for (int u = 0; u < nu; u++)
                BSET(g, uses[u]);
        }
    }
    int changed = 1;
    while (changed) {
        changed = 0;
        for (int r = nrpo - 1; r >= 0; r--) {
            int bi = rpo[r];
            Blk *b = &blk[bi];
            u64 *g = gen + (size_t)bi * nw, *k = kill + (size_t)bi * nw;
            u64 *s1 = b->s1 >= 0 ? blk[b->s1].in : NULL;
            u64 *s2 = b->s2 >= 0 ? blk[b->s2].in : NULL;
            for (int w = 0; w < nw; w++) {
                u64 o = (s1 ? s1[w] : 0) | (s2 ? s2[w] : 0);
                b->out[w] = o;
                u64 in = g[w] | (o & ~k[w]);
                if (in != b->in[w]) {
                    b->in[w] = in;
                    changed = 1;
                }
            }
        }
    }
    free(gen);
    free(kill);
}

/* ---------- dead code ---------- */
static int dce(void) {
    int removed = 0;
    u64 *live = xcalloc(sizeof(u64) * nw);
    for (int bi = 0; bi < nblk; bi++) {
        Blk *b = &blk[bi];
        memcpy(live, b->out, sizeof(u64) * nw);
        jregs(b);
        for (int j = 0; j < nu; j++)
            BSET(live, uses[j]);
        int flags = b->jk == J_JCC;
        int w = b->n;
        /* backwards, keeping what is needed at the end of the array */
        for (int j = b->n - 1; j >= 0; j--) {
            Ins *i = &b->ins[j];
            int dead = 0;
            if (i->op == X_CMP || i->op == X_TEST || i->op == X_FCMP) {
                dead = !flags;
            } else if (pure(i) && ISTMP(i->to) && !BHAS(live, RV(i->to))) {
                dead = 1;
            } else if (i->op == X_MOV && i->to == i->a) {
                dead = 1;
            }
            if (dead) {
                removed++;
                continue;
            }
            if (i->op == X_SETCC || i->op == X_CMOV)
                flags = 1;
            else if (setsflags(i))
                flags = 0;
            insregs(i);
            for (int d = 0; d < nd; d++)
                BCLR(live, defs[d]);
            for (int u = 0; u < nu; u++)
                BSET(live, uses[u]);
            b->ins[--w] = *i;
        }
        if (w) {
            memmove(b->ins, b->ins + w, sizeof(Ins) * (b->n - w));
            b->n -= w;
        }
    }
    free(live);
    return removed;
}

/* ---------- register allocation ---------- */
/* Iterated register coalescing (George and Appel): the temporaries are the nodes of a graph whose
 * edges join those that are alive at the same time; the machine registers are nodes with their
 * colour given. Moves join their two ends into one node where that cannot make the colouring
 * fail. What cannot get a colour goes to the stack, and it starts again. */
typedef struct {
    int *a;
    int n, cap;
} Vec;
/* the number of the lowest set bit */
static int ctz64(u64 x) {
    static const char tab[64] = {
        0,  1,  2,  53, 3,  7,  54, 27, 4,  38, 41, 8,  34, 55, 48, 28, 62, 5,  39, 46, 44, 42,
        22, 9,  24, 35, 59, 56, 49, 18, 29, 11, 63, 52, 6,  26, 37, 40, 33, 47, 61, 45, 43, 21,
        23, 58, 17, 10, 51, 25, 36, 32, 60, 20, 57, 16, 50, 31, 19, 15, 30, 14, 13, 12};
    return tab[((x & -x) * 0x022fdd63cc95386dull) >> 58];
}
static void vpush(Vec *v, int x) {
    GROW(v->a, v->n, v->cap);
    v->a[v->n++] = x;
}

enum { NINIT, NPRE, NSIMP, NFREEZE, NSPILLW, NSPILLED, NCOAL, NCOLORED, NSELECT };
enum { MWORK, MACTIVE, MCOAL, MCONSTR, MFROZEN };
typedef struct {
    int dst, src;
    int st;
} Move;

static int nnode;
static Vec *adj, *movel;
static int *degree, *alias, *color, *stamp;
static char *state;
static int curstamp;
static Move *mv;
static int nmv, cmv;
static Vec wsimp, wfreeze, wspill, wmoves, selstack;
static int nk[2] = {14, 16};
static int order[2][16] = {
    {RAX, RCX, RDX, RSI, RDI, R8, R9, R10, R11, RBX, R12, R13, R14, R15},
    {XMM0, XMM0 + 1, XMM0 + 2, XMM0 + 3, XMM0 + 4, XMM0 + 5, XMM0 + 6, XMM0 + 7, XMM0 + 8,
     XMM0 + 9, XMM0 + 10, XMM0 + 11, XMM0 + 12, XMM0 + 13, XMM0 + 14, XMM0 + 15},
};
static int regmask[2];

/* the set of edges: a bit matrix while it is small, a hash table beyond */
static uint8_t *bm;
static u64 *eh;
static size_t ehcap, ehn;
static int usebm;

static int cls(int n) {
    return n < NPHYS ? n >= XMM0 : tmp[n].k;
}
static size_t tri(int u, int v) {
    if (u < v) {
        int x = u;
        u = v;
        v = x;
    }
    return (size_t)u * (u - 1) / 2 + v;
}
static int hasedge(int u, int v) {
    if (usebm) {
        size_t i = tri(u, v);
        return bm[i >> 3] >> (i & 7) & 1;
    }
    u64 key = (u64)(u > v ? u : v) << 32 | (u64)(u > v ? v : u);
    key++;
    size_t h = (size_t)((key * 0x9E3779B97F4A7C15ull) >> 20) & (ehcap - 1);
    while (eh[h]) {
        if (eh[h] == key)
            return 1;
        h = (h + 1) & (ehcap - 1);
    }
    return 0;
}
static void setedge(int u, int v) {
    if (usebm) {
        size_t i = tri(u, v);
        bm[i >> 3] |= 1 << (i & 7);
        return;
    }
    if (ehn * 2 >= ehcap) {
        size_t oc = ehcap;
        u64 *o = eh;
        ehcap = oc ? oc * 2 : 1 << 16;
        eh = xcalloc(sizeof(u64) * ehcap);
        ehn = 0;
        for (size_t j = 0; j < oc; j++)
            if (o[j]) {
                size_t h = (size_t)((o[j] * 0x9E3779B97F4A7C15ull) >> 20) & (ehcap - 1);
                while (eh[h])
                    h = (h + 1) & (ehcap - 1);
                eh[h] = o[j];
                ehn++;
            }
        free(o);
    }
    u64 key = (u64)(u > v ? u : v) << 32 | (u64)(u > v ? v : u);
    key++;
    size_t h = (size_t)((key * 0x9E3779B97F4A7C15ull) >> 20) & (ehcap - 1);
    while (eh[h])
        h = (h + 1) & (ehcap - 1);
    eh[h] = key;
    ehn++;
}
static void addedge(int u, int v) {
    if (u == v || u < NPHYS && v < NPHYS || cls(u) != cls(v))
        return;
    if (hasedge(u, v))
        return;
    setedge(u, v);
    if (state[u] != NPRE) {
        vpush(&adj[u], v);
        degree[u]++;
    }
    if (state[v] != NPRE) {
        vpush(&adj[v], u);
        degree[v]++;
    }
}

static int getalias(int n) {
    while (state[n] == NCOAL)
        n = alias[n];
    return n;
}
static int moverelated(int n) {
    Vec *v = &movel[n];
    for (int j = 0; j < v->n; j++) {
        int st = mv[v->a[j]].st;
        if (st == MWORK || st == MACTIVE)
            return 1;
    }
    return 0;
}
static int gone(int n) {
    return state[n] == NSELECT || state[n] == NCOAL;
}
static void enablemoves(int n) {
    Vec *v = &movel[n];
    for (int j = 0; j < v->n; j++) {
        int m = v->a[j];
        if (mv[m].st == MACTIVE) {
            mv[m].st = MWORK;
            vpush(&wmoves, m);
        }
    }
}
static void decdegree(int m) {
    if (state[m] == NPRE)
        return;
    int d = degree[m]--;
    if (d != nk[cls(m)])
        return;
    enablemoves(m);
    Vec *v = &adj[m];
    for (int j = 0; j < v->n; j++)
        if (!gone(v->a[j]))
            enablemoves(v->a[j]);
    if (state[m] == NSPILLW) {
        if (moverelated(m)) {
            state[m] = NFREEZE;
            vpush(&wfreeze, m);
        } else {
            state[m] = NSIMP;
            vpush(&wsimp, m);
        }
    }
}
static void simplify(int n) {
    state[n] = NSELECT;
    vpush(&selstack, n);
    Vec *v = &adj[n];
    for (int j = 0; j < v->n; j++)
        if (!gone(v->a[j]))
            decdegree(v->a[j]);
}
static void addwork(int u) {
    if (state[u] == NFREEZE && !moverelated(u) && degree[u] < nk[cls(u)]) {
        state[u] = NSIMP;
        vpush(&wsimp, u);
    }
}
static int george(int u, int v) {
    /* u a machine register: every neighbour of v is harmless to it */
    Vec *a = &adj[v];
    int k = nk[cls(v)];
    for (int j = 0; j < a->n; j++) {
        int t = a->a[j];
        if (gone(t))
            continue;
        if (!(degree[t] < k || state[t] == NPRE || hasedge(t, u)))
            return 0;
    }
    return 1;
}
static int briggs(int u, int v) {
    int k = nk[cls(u)], n = 0;
    curstamp++;
    for (int s = 0; s < 2; s++) {
        Vec *a = &adj[s ? v : u];
        for (int j = 0; j < a->n; j++) {
            int t = a->a[j];
            if (gone(t) || stamp[t] == curstamp)
                continue;
            stamp[t] = curstamp;
            if (degree[t] >= k && ++n >= k)
                return 0;
        }
    }
    return 1;
}
static void combine(int u, int v) {
    state[v] = NCOAL;
    alias[v] = u;
    Vec *mvv = &movel[v];
    for (int j = 0; j < mvv->n; j++)
        vpush(&movel[u], mvv->a[j]);
    if (u >= NPHYS) {
        tmp[u].cost += tmp[v].cost;
        tmp[u].nospill = tmp[u].nospill && tmp[v].nospill;
    }
    enablemoves(v);
    Vec *a = &adj[v];
    for (int j = 0; j < a->n; j++) {
        int t = a->a[j];
        if (gone(t))
            continue;
        addedge(t, u);
        decdegree(t);
    }
    if (state[u] == NFREEZE && degree[u] >= nk[cls(u)]) {
        state[u] = NSPILLW;
        vpush(&wspill, u);
    }
}
static void coalesce(int m) {
    int x = getalias(mv[m].dst), y = getalias(mv[m].src), u, v;
    if (state[y] == NPRE)
        u = y, v = x;
    else
        u = x, v = y;
    if (u == v) {
        mv[m].st = MCOAL;
        addwork(u);
    } else if (state[v] == NPRE || hasedge(u, v)) {
        mv[m].st = MCONSTR;
        addwork(u);
        addwork(v);
    } else if (state[u] == NPRE ? george(u, v) : briggs(u, v)) {
        mv[m].st = MCOAL;
        combine(u, v);
        addwork(u);
    } else {
        mv[m].st = MACTIVE;
    }
}
static void freezemoves(int u) {
    Vec *v = &movel[u];
    for (int j = 0; j < v->n; j++) {
        int m = v->a[j];
        if (mv[m].st != MWORK && mv[m].st != MACTIVE)
            continue;
        int x = mv[m].dst, y = mv[m].src;
        int o = getalias(y) == getalias(u) ? getalias(x) : getalias(y);
        mv[m].st = MFROZEN;
        if (state[o] == NFREEZE && !moverelated(o)) {
            state[o] = NSIMP;
            vpush(&wsimp, o);
        }
    }
}
static int popw(Vec *w, int st) {
    while (w->n) {
        int n = w->a[--w->n];
        if (state[n] == st)
            return n;
    }
    return -1;
}
static int selectspill(void) {
    int best = -1, j, o = 0;
    float bc = 0;
    int bnos = 1;
    for (j = 0; j < wspill.n; j++) {
        int n = wspill.a[j];
        if (state[n] != NSPILLW)
            continue;
        wspill.a[o++] = n;
        /* the cheapest per edge; temporaries from earlier spills only when nothing else is left */
        float c = tmp[n].cost / (degree[n] + 1);
        int nos = tmp[n].nospill;
        if (best < 0 || nos < bnos || nos == bnos && c < bc)
            best = n, bc = c, bnos = nos;
    }
    wspill.n = o;
    if (best < 0)
        return 0;
    state[best] = NSIMP;
    vpush(&wsimp, best);
    freezemoves(best);
    return 1;
}

static float weight(int depth) {
    float w = 1;
    for (int j = 0; j < depth && j < 7; j++)
        w *= 8;
    return w;
}

static void build(void) {
    nnode = ntmp;
    adj = xcalloc(sizeof(Vec) * nnode);
    movel = xcalloc(sizeof(Vec) * nnode);
    degree = xcalloc(sizeof(int) * nnode);
    alias = xcalloc(sizeof(int) * nnode);
    color = xcalloc(sizeof(int) * nnode);
    stamp = xcalloc(sizeof(int) * nnode);
    state = xcalloc(nnode);
    curstamp = 0;
    nmv = 0;
    wsimp.n = wfreeze.n = wspill.n = wmoves.n = selstack.n = 0;
    for (int n = 0; n < NPHYS; n++) {
        state[n] = NPRE;
        color[n] = n;
        degree[n] = 1 << 28;
    }
    for (int n = NPHYS; n < nnode; n++)
        tmp[n].cost = 0;
    usebm = (size_t)nnode * nnode / 16 < (size_t)8 << 20;
    if (usebm) {
        bm = xcalloc(tri(nnode, 0) / 8 + 8);
    } else {
        ehcap = 1 << 16;
        ehn = 0;
        eh = xcalloc(sizeof(u64) * ehcap);
    }
    u64 *live = xcalloc(sizeof(u64) * nw);
    for (int bi = 0; bi < nblk; bi++) {
        Blk *b = &blk[bi];
        float wt = weight(b->loop);
        memcpy(live, b->out, sizeof(u64) * nw);
        jregs(b);
        for (int j = 0; j < nu; j++)
            BSET(live, uses[j]);
        for (int j = b->n - 1; j >= 0; j--) {
            Ins *i = &b->ins[j];
            insregs(i);
            if (i->op == X_MOV && ISTMP(i->a) && ISTMP(i->to) && nu == 1 && nd == 1 &&
                cls(uses[0]) == cls(defs[0])) {
                int d = defs[0], s = uses[0];
                BCLR(live, s);
                if (d != s) {
                    GROW(mv, nmv, cmv);
                    mv[nmv].dst = d;
                    mv[nmv].src = s;
                    mv[nmv].st = MWORK;
                    vpush(&movel[d], nmv);
                    vpush(&movel[s], nmv);
                    vpush(&wmoves, nmv);
                    nmv++;
                }
            }
            for (int d = 0; d < nd; d++)
                BSET(live, defs[d]);
            for (int d = 0; d < nd; d++) {
                int dn = defs[d];
                if (dn >= NPHYS)
                    tmp[dn].cost += wt;
                for (int w = 0; w < nw; w++) {
                    u64 x = live[w];
                    while (x) {
                        int bit = ctz64(x);
                        x &= x - 1;
                        addedge(w * 64 + bit, dn);
                    }
                }
            }
            for (int d = 0; d < nd; d++)
                BCLR(live, defs[d]);
            for (int u = 0; u < nu; u++) {
                BSET(live, uses[u]);
                if (uses[u] >= NPHYS)
                    tmp[uses[u]].cost += wt;
            }
        }
    }
    free(live);
}

static void freegraph(void) {
    for (int n = 0; n < nnode; n++) {
        free(adj[n].a);
        free(movel[n].a);
    }
    free(adj);
    free(movel);
    free(degree);
    free(alias);
    free(stamp);
    free(state);
    free(bm);
    bm = NULL;
    free(eh);
    eh = NULL;
    ehcap = 0;
}

/* gives the colours; returns the number of temporaries that got none */
static int colour(void) {
    for (int n = NPHYS; n < nnode; n++) {
        if (degree[n] >= nk[cls(n)]) {
            state[n] = NSPILLW;
            vpush(&wspill, n);
        } else if (moverelated(n)) {
            state[n] = NFREEZE;
            vpush(&wfreeze, n);
        } else {
            state[n] = NSIMP;
            vpush(&wsimp, n);
        }
    }
    for (;;) {
        int n = popw(&wsimp, NSIMP);
        if (n >= 0) {
            simplify(n);
            continue;
        }
        if (wmoves.n) {
            int m = wmoves.a[--wmoves.n];
            if (mv[m].st == MWORK)
                coalesce(m);
            continue;
        }
        n = popw(&wfreeze, NFREEZE);
        if (n >= 0) {
            state[n] = NSIMP;
            vpush(&wsimp, n);
            freezemoves(n);
            continue;
        }
        if (selectspill())
            continue;
        break;
    }
    int nspill = 0;
    while (selstack.n) {
        int n = selstack.a[--selstack.n];
        int c = cls(n);
        unsigned ok = regmask[c];
        Vec *a = &adj[n];
        for (int j = 0; j < a->n; j++) {
            int w = getalias(a->a[j]);
            if (state[w] == NCOLORED || state[w] == NPRE)
                ok &= ~(1u << color[w]);
        }
        if (!ok) {
            state[n] = NSPILLED;
            tmp[n].spill = -2;
            nspill++;
            continue;
        }
        state[n] = NCOLORED;
        /* a colour that one of its moves already has saves that move */
        int pick = -1;
        Vec *ml = &movel[n];
        for (int j = 0; j < ml->n && pick < 0; j++) {
            Move *m = &mv[ml->a[j]];
            int o = getalias(m->dst) == n ? getalias(m->src) : getalias(m->dst);
            if ((state[o] == NCOLORED || state[o] == NPRE) && ok >> color[o] & 1)
                pick = color[o];
        }
        if (pick < 0)
            for (int j = 0; j < nk[c]; j++)
                if (ok >> order[c][j] & 1) {
                    pick = order[c][j];
                    break;
                }
        color[n] = pick;
    }
    for (int n = NPHYS; n < nnode; n++)
        if (state[n] == NCOAL)
            color[n] = color[getalias(n)];
    return nspill;
}

/* the temporaries that got no colour go to the stack */
static Ref spillmem(int t) {
    return newmem(0, 0, 0, 0, -1, tmp[t].spill);
}
static int spilled(Ref r) {
    return ISTMP(r) && RV(r) >= NPHYS && tmp[RV(r)].spill >= 0;
}
static int sold[8], snew[8], ns;
static Ref fresh(int t, int load) {
    for (int z = 0; z < ns; z++)
        if (sold[z] == t)
            return TMP(snew[z]);
    int f = tmp[t].k;
    int v = newtmp(f ? KD : KL);
    tmp[v].kd = f ? KD : KL;
    tmp[v].nospill = 1;
    sold[ns] = t;
    snew[ns++] = v;
    if (load)
        put(X_LOAD, f ? KD : KL, TMP(v), spillmem(t), 0)->aux = f ? LD : LL;
    return TMP(v);
}
static Ref fixop(Ref r) {
    if (spilled(r))
        return fresh(RV(r), 1);
    if (RK(r) == RMEM) {
        Mem m = mem[RV(r)];
        if (spilled(m.base) || spilled(m.index)) {
            Ref nb = spilled(m.base) ? fresh(RV(m.base), 1) : m.base;
            Ref ni = spilled(m.index) ? fresh(RV(m.index), 1) : m.index;
            return newmem(nb, ni, m.scale, m.disp, m.con, m.slot);
        }
    }
    return r;
}
static void rewrite(void) {
    int nt0 = ntmp;
    for (int t = NPHYS; t < nt0; t++)
        if (tmp[t].spill == -2)
            tmp[t].spill = newslot(8, 8);
    for (int bi = 0; bi < nblk; bi++) {
        Blk *b = &blk[bi];
        nn = 0;
        for (int j = 0; j < b->n; j++) {
            Ins i = b->ins[j];
            /* moves to or from the stack directly */
            if (i.op == X_MOV) {
                int st = spilled(i.to), sa = spilled(i.a);
                if (st && !sa) {
                    int f = tmp[RV(i.to)].k;
                    if (ISTMP(i.a)) {
                        put(X_STORE, f ? KD : KL, 0, i.a, spillmem(RV(i.to)))->aux = f ? SD : SL;
                        continue;
                    }
                    if (RK(i.a) == RCON && !f && fits32(con[RV(i.a)].v) && i.k == KL) {
                        put(X_STORE, KL, 0, i.a, spillmem(RV(i.to)))->aux = SL;
                        continue;
                    }
                }
                if (sa && !st) {
                    int f = tmp[RV(i.a)].k;
                    int lk = f ? LD : i.k == KW ? LUW : LL;
                    put(X_LOAD, f ? KD : i.k, i.to, spillmem(RV(i.a)), 0)->aux = lk;
                    continue;
                }
            }
            ns = 0;
            insregs(&i);
            int wr = 0, rd = 0;
            if (spilled(i.to)) {
                for (int d = 0; d < nd; d++)
                    if (defs[d] == RV(i.to))
                        wr = 1;
                for (int u = 0; u < nu; u++)
                    if (uses[u] == RV(i.to))
                        rd = 1;
            }
            int tt = ISTMP(i.to) ? RV(i.to) : -1;
            i.a = fixop(i.a);
            i.b = fixop(i.b);
            if (wr || rd)
                i.to = fresh(tt, rd);
            else
                i.to = fixop(i.to);
            GROW(nins, nn, cn);
            nins[nn++] = i;
            if (wr) {
                int f = tmp[tt].k;
                put(X_STORE, f ? KD : KL, 0, i.to, spillmem(tt))->aux = f ? SD : SL;
            }
        }
        setins(b);
    }
}

/* ---------- optimization on the IL ---------- */
/* dominators (Cooper, Harvey, Kennedy) */
static int *idom;
static int *dchild, *dnext; /* the dominator tree: first child, next sibling */
static int intersect(int a, int b) {
    while (a != b) {
        while (blk[a].rpo > blk[b].rpo)
            a = idom[a];
        while (blk[b].rpo > blk[a].rpo)
            b = idom[b];
    }
    return a;
}
static void doms(void) {
    free(idom);
    free(dchild);
    free(dnext);
    idom = xcalloc(sizeof(int) * (nblk + 1));
    dchild = xcalloc(sizeof(int) * (nblk + 1));
    dnext = xcalloc(sizeof(int) * (nblk + 1));
    for (int b = 0; b < nblk; b++)
        idom[b] = -1, dchild[b] = dnext[b] = -1;
    idom[rpo[0]] = rpo[0];
    int changed = 1;
    while (changed) {
        changed = 0;
        for (int r = 1; r < nrpo; r++) {
            int b = rpo[r], nd = -1;
            for (int j = 0; j < blk[b].npred; j++) {
                int p = blk[b].pred[j];
                if (idom[p] < 0)
                    continue;
                nd = nd < 0 ? p : intersect(p, nd);
            }
            if (nd != idom[b]) {
                idom[b] = nd;
                changed = 1;
            }
        }
    }
    for (int r = nrpo - 1; r >= 1; r--) {
        int b = rpo[r];
        if (idom[b] < 0)
            continue;
        dnext[b] = dchild[idom[b]];
        dchild[idom[b]] = b;
    }
}
static int dominates(int a, int b) {
    while (b != a) {
        if (b == rpo[0] || idom[b] < 0)
            return 0;
        b = idom[b];
    }
    return 1;
}

/* the last definition of each temporary in the block being looked at */
static int *ldef, *ldefb;
static int memk;
static int curb;

static int single(Ref r) {
    return ISTMP(r) && RV(r) >= NPHYS && tmp[RV(r)].ndef == 1 && tmp[RV(r)].defb >= 0;
}

/* a copy taken back to where its value comes from */
static Ref prop(Ref r) {
    for (int depth = 0; depth < 32; depth++) {
        if (ISTMP(r) && RV(r) >= NPHYS && !single(r)) {
            /* changes: what it was last set to in this block, if that is a constant or a
             * temporary that never changes */
            int t = RV(r);
            if (ldefb[t] != curb)
                return r;
            Ins *d = &blk[curb].ins[ldef[t]];
            if (d->op != O_COPY || d->to != r)
                return r;
            Ref s = d->a;
            if (RK(s) == RCON && con[RV(s)].k == 0) {
                if (d->k == KW && con[RV(s)].v != (int32_t)con[RV(s)].v)
                    return icon((int32_t)con[RV(s)].v);
                return s;
            }
            if (single(s) && !tmp[RV(s)].slotaddr && tmp[RV(s)].k == tmp[t].k &&
                !(d->k == KL && tmp[RV(s)].kd == KW)) {
                r = s;
                continue;
            }
            return r;
        }
        if (!single(r))
            return r;
        Tmp *t = &tmp[RV(r)];
        Ins *d = &blk[t->defb].ins[t->defi];
        if (d->op != O_COPY)
            return r;
        Ref s = d->a;
        if (RK(s) == RCON) {
            /* a symbol stays in its temporary: its address can then be shared and leave loops */
            if (con[RV(s)].k == 1)
                return r;
            if (d->k == KW && con[RV(s)].v != (int32_t)con[RV(s)].v)
                return icon((int32_t)con[RV(s)].v);
            return s;
        }
        if (!ISTMP(s) || RV(s) < NPHYS)
            return r;
        Tmp *ts = &tmp[RV(s)];
        if (ts->k != t->k || d->k == KL && ts->kd == KW)
            return r;
        if (ts->slotaddr)
            return r;
        if (ts->ndef == 1 && ts->defb >= 0) {
            r = s;
            continue;
        }
        /* changes elsewhere: only within the block, if it was not set again since */
        if (t->defb == curb && !(ldefb[RV(s)] == curb && ldef[RV(s)] > t->defi))
            return s;
        return r;
    }
    return r;
}

/* the value numbers */
typedef struct {
    short op;
    char k, k2;
    int aux;
    Ref a, b;
    Ref val;
    int blk, idx;
    char local;
    int next;
} VN;
static VN *vn;
static int nvn, cvn;
static int *vbucket;
static int nbucket;
static unsigned vhash(int op, int k, int k2, int aux, Ref a, Ref b) {
    unsigned h = op * 31u + k * 7u + k2 * 13u + (unsigned)aux * 101u;
    h = h * 2654435761u ^ a;
    h = h * 2654435761u ^ b;
    return (h ^ h >> 15) & (nbucket - 1);
}
static int multi(Ref r) {
    return ISTMP(r) && !single(r);
}
static int stillgood(VN *e, Ref r) {
    /* a temporary that changes: not set again since the entry was made */
    if (!ISTMP(r) || single(r))
        return 1;
    return !(ldefb[RV(r)] == curb && ldef[RV(r)] > e->idx);
}
static VN *vfind(Ins *i) {
    unsigned h = vhash(i->op, i->k, i->k2, i->aux, i->a, i->b);
    for (int e = vbucket[h]; e >= 0; e = vn[e].next) {
        VN *v = &vn[e];
        if (v->op != i->op || v->k != i->k || v->k2 != i->k2 || v->aux != i->aux || v->a != i->a ||
            v->b != i->b)
            continue;
        if (v->local) {
            if (v->blk != curb)
                continue;
            if (v->op == O_LOAD && memk > v->idx)
                continue;
            if (!stillgood(v, v->a) || !stillgood(v, v->b) || !stillgood(v, v->val))
                continue;
        }
        return v;
    }
    return NULL;
}
static void vadd(int op, int k, int k2, int aux, Ref a, Ref b, Ref val, int idx, int local) {
    GROW(vn, nvn, cvn);
    VN *v = &vn[nvn];
    v->op = op;
    v->k = k;
    v->k2 = k2;
    v->aux = aux;
    v->a = a;
    v->b = b;
    v->val = val;
    v->blk = curb;
    v->idx = idx;
    v->local = local;
    unsigned h = vhash(op, k, k2, aux, a, b);
    v->next = vbucket[h];
    vbucket[h] = nvn++;
}
static void vpop(int mark) {
    while (nvn > mark) {
        VN *v = &vn[--nvn];
        unsigned h = vhash(v->op, v->k, v->k2, v->aux, v->a, v->b);
        vbucket[h] = v->next;
    }
}

static int conv(Ref r, i64 *v) {
    if (RK(r) == RCON && con[RV(r)].k == 0) {
        *v = con[RV(r)].v;
        return 1;
    }
    return 0;
}
static void tocopy(Ins *i, Ref a) {
    i->op = O_COPY;
    i->a = a;
    i->b = 0;
    i->aux = 0;
    i->k2 = i->k;
}
static i64 trunc_k(i64 v, int k) {
    return k == KW ? (i64)(int32_t)v : v;
}

/* constants worked out, and the simple identities */
static void fold(Ins *i) {
    i64 a = 0, b = 0;
    int k = i->k;
    if (KFLT(k) && i->op != O_CMP)
        return;
    int ca = conv(i->a, &a), cb = conv(i->b, &b);
    switch (i->op) {
    case O_ADD:
    case O_SUB:
    case O_MUL:
    case O_AND:
    case O_OR:
    case O_XOR:
    case O_SHL:
    case O_SHR:
    case O_SAR:
    case O_DIV:
    case O_REM:
    case O_UDIV:
    case O_UREM:
        if (ca && cb) {
            u64 ua = k == KW ? (uint32_t)a : (u64)a, ub = k == KW ? (uint32_t)b : (u64)b;
            i64 sa = trunc_k(a, k), sb = trunc_k(b, k);
            int sh = (int)(b & (k == KW ? 31 : 63));
            i64 r;
            switch (i->op) {
            case O_ADD: r = (i64)((u64)a + (u64)b); break;
            case O_SUB: r = (i64)((u64)a - (u64)b); break;
            case O_MUL: r = (i64)((u64)a * (u64)b); break;
            case O_AND: r = a & b; break;
            case O_OR: r = a | b; break;
            case O_XOR: r = a ^ b; break;
            case O_SHL: r = (i64)(ua << sh); break;
            case O_SHR: r = (i64)(ua >> sh); break;
            case O_SAR: r = sa >> sh; break;
            default:
                if (!sb || sb == -1)
                    return;
                if (i->op == O_DIV)
                    r = sa / sb;
                else if (i->op == O_REM)
                    r = sa % sb;
                else if (i->op == O_UDIV)
                    r = (i64)(ua / ub);
                else
                    r = (i64)(ua % ub);
            }
            tocopy(i, icon(trunc_k(r, k)));
            return;
        }
        if (ca && !cb && (i->op == O_ADD || i->op == O_MUL || i->op == O_AND || i->op == O_OR ||
                          i->op == O_XOR)) {
            Ref x = i->a;
            i->a = i->b;
            i->b = x;
            int t = ca;
            ca = cb, cb = t;
            i64 y = a;
            a = b, b = y;
        }
        if (!cb)
            return;
        b = trunc_k(b, k);
        switch (i->op) {
        case O_ADD:
        case O_SUB:
        case O_OR:
        case O_XOR:
        case O_SHL:
        case O_SHR:
        case O_SAR:
            if (b == 0)
                tocopy(i, i->a);
            return;
        case O_MUL:
            if (b == 1)
                tocopy(i, i->a);
            else if (b == 0)
                tocopy(i, icon(0));
            else if (b > 0 && (b & (b - 1)) == 0) {
                int s = 0;
                while ((1ll << s) != b)
                    s++;
                i->op = O_SHL;
                i->b = icon(s);
            }
            return;
        case O_AND:
            if (b == 0)
                tocopy(i, icon(0));
            else if (b == -1)
                tocopy(i, i->a);
            return;
        case O_DIV:
        case O_UDIV:
            if (b == 1)
                tocopy(i, i->a);
            return;
        }
        return;
    case O_CMP:
        if (KFLT(i->k2) || !ca || !cb)
            return;
        {
            int kk = i->k2;
            i64 sa = trunc_k(a, kk), sb = trunc_k(b, kk);
            u64 ua = kk == KW ? (uint32_t)a : (u64)a, ub = kk == KW ? (uint32_t)b : (u64)b;
            int r;
            switch (i->aux) {
            case CEQ: r = sa == sb; break;
            case CNE: r = sa != sb; break;
            case CSLT: r = sa < sb; break;
            case CSLE: r = sa <= sb; break;
            case CSGT: r = sa > sb; break;
            case CSGE: r = sa >= sb; break;
            case CULT: r = ua < ub; break;
            case CULE: r = ua <= ub; break;
            case CUGT: r = ua > ub; break;
            default: r = ua >= ub; break;
            }
            tocopy(i, icon(r));
        }
        return;
    case O_EXT:
        if (!ca) {
            /* already extended that way: a copy */
            if (!single(i->a))
                return;
            Ins *d = &blk[tmp[RV(i->a)].defb].ins[tmp[RV(i->a)].defi];
            int e = i->aux, uns = e == LUB || e == LUH || e == LUW;
            if (d->op == O_CMP && !KFLT(d->k)) {
                tocopy(i, i->a);
                return;
            }
            if ((d->op == O_LOAD || d->op == O_EXT) && d->aux <= LUW) {
                int l = d->aux, luns = l == LUB || l == LUH || l == LUW;
                if (lsize[l] <= lsize[e] && luns && (uns || lsize[l] < lsize[e])) {
                    tocopy(i, i->a);
                    return;
                }
                if (lsize[l] <= lsize[e] && !luns && !uns && d->k == k) {
                    tocopy(i, i->a);
                    return;
                }
            }
            if (d->op == O_AND && !KFLT(d->k) && conv(d->b, &b) && b >= 0 &&
                b < (1ll << (lsize[e] * 8 - (uns ? 0 : 1))) && (d->k == KW || d->k == k)) {
                tocopy(i, i->a);
                return;
            }
            return;
        }
        switch (i->aux) {
        case LSB: a = (int8_t)a; break;
        case LUB: a = (uint8_t)a; break;
        case LSH: a = (int16_t)a; break;
        case LUH: a = (uint16_t)a; break;
        case LSW: a = (int32_t)a; break;
        case LUW: a = (uint32_t)a; break;
        }
        tocopy(i, icon(trunc_k(a, k)));
        return;
    case O_NEG:
        if (ca)
            tocopy(i, icon(trunc_k((i64)(0 - (u64)a), k)));
        return;
    }
}

static int cseable(int op) {
    switch (op) {
    case O_ADD: case O_SUB: case O_NEG: case O_DIV: case O_REM: case O_UDIV: case O_UREM:
    case O_MUL: case O_AND: case O_OR: case O_XOR: case O_SAR: case O_SHR: case O_SHL:
    case O_CMP: case O_EXT: case O_EXTS: case O_TRUNCD: case O_STOSI: case O_STOUI:
    case O_DTOSI: case O_DTOUI: case O_SWTOF: case O_UWTOF: case O_SLTOF: case O_ULTOF:
    case O_CAST: case O_SQRT: case O_LOAD:
        return 1;
    }
    return 0;
}
static int commutes(Ins *i) {
    switch (i->op) {
    case O_ADD: case O_MUL: case O_AND: case O_OR: case O_XOR:
        return 1;
    case O_CMP:
        return i->aux == CEQ || i->aux == CNE || i->aux == CFEQ || i->aux == CFNE;
    }
    return 0;
}
static int physref(Ref r) {
    if (ISTMP(r))
        return RV(r) < NPHYS;
    return RK(r) == RMEM;
}

static void gvnblock(int bi) {
    Blk *b = &blk[bi];
    curb = bi;
    memk = -1;
    for (int j = 0; j < b->n; j++) {
        Ins *i = &b->ins[j];
        if (i->op != O_ALLOC && i->op != O_NOP) {
            i->a = prop(i->a);
            i->b = prop(i->b);
            fold(i);
        }
        int symcopy = i->op == O_COPY && RK(i->a) == RCON && con[RV(i->a)].k == 1;
        if ((cseable(i->op) || symcopy) && single(i->to) && !physref(i->a) && !physref(i->b)) {
            if (commutes(i) && i->a > i->b) {
                Ref x = i->a;
                i->a = i->b;
                i->b = x;
            }
            VN *e = vfind(i);
            if (e) {
                tocopy(i, e->val);
            } else {
                int local = i->op == O_LOAD || multi(i->a) || multi(i->b);
                vadd(i->op, i->k, i->k2, i->aux, i->a, i->b, i->to, j, local);
            }
        }
        if (ISTMP(i->to)) {
            ldef[RV(i->to)] = j;
            ldefb[RV(i->to)] = bi;
        }
        switch (i->op) {
        case O_STORE:
            memk = j;
            /* what was stored can be loaded back without memory */
            if (!physref(i->b) && !physref(i->a) && (ISTMP(i->a) || RK(i->a) == RCON)) {
                switch (i->aux) {
                case SL: vadd(O_LOAD, KL, KL, LL, i->b, 0, i->a, j, 1); break;
                case SW:
                    vadd(O_LOAD, KW, KW, LSW, i->b, 0, i->a, j, 1);
                    vadd(O_LOAD, KW, KW, LUW, i->b, 0, i->a, j, 1);
                    break;
                case SS: vadd(O_LOAD, KS, KS, LS, i->b, 0, i->a, j, 1); break;
                case SD: vadd(O_LOAD, KD, KD, LD, i->b, 0, i->a, j, 1); break;
                }
            }
            break;
        case O_BLIT:
        case O_CALL:
        case O_VASTART:
        case O_ASM:
            memk = j;
            break;
        }
    }
    if (b->jarg)
        b->jarg = prop(b->jarg);
}

static void gvn(void) {
    usedef();
    free(ldef);
    free(ldefb);
    ldef = xcalloc(sizeof(int) * ntmp);
    ldefb = xcalloc(sizeof(int) * ntmp);
    for (int t = 0; t < ntmp; t++)
        ldefb[t] = -1;
    nbucket = 1024;
    int ni = 0;
    for (int bi = 0; bi < nblk; bi++)
        ni += blk[bi].n;
    while (nbucket < ni * 2)
        nbucket *= 2;
    vbucket = xrealloc(vbucket, sizeof(int) * nbucket);
    for (int h = 0; h < nbucket; h++)
        vbucket[h] = -1;
    nvn = 0;
    /* along the dominator tree, without recursion: each entry is (block, mark) */
    int *stk = xcalloc(sizeof(int) * (nblk + 1) * 2);
    int sp = 0;
    stk[sp++] = rpo[0];
    stk[sp++] = -1;
    while (sp) {
        int mark = stk[--sp], bi = stk[--sp];
        if (mark >= 0) {
            /* leaving the block: its entries go */
            vpop(mark);
            continue;
        }
        int m = nvn;
        gvnblock(bi);
        stk[sp++] = bi;
        stk[sp++] = m;
        for (int c = dchild[bi]; c >= 0; c = dnext[c]) {
            stk[sp++] = c;
            stk[sp++] = -1;
        }
    }
    free(stk);
}


/* the loop depth of each block: natural loops from the back edges */
static void loopdepth(void) {
    char *in = xcalloc(nblk + 1);
    int *stk = xcalloc(sizeof(int) * (nblk + 1));
    for (int b = 0; b < nblk; b++)
        blk[b].loop = 0;
    for (int h = 0; h < nblk; h++) {
        int any = 0;
        memset(in, 0, nblk);
        int sp = 0;
        for (int j = 0; j < blk[h].npred; j++) {
            int p = blk[h].pred[j];
            if (!dominates(h, p))
                continue;
            any = 1;
            in[h] = 1;
            if (!in[p]) {
                in[p] = 1;
                stk[sp++] = p;
            }
        }
        if (!any)
            continue;
        while (sp) {
            int b = stk[--sp];
            for (int j = 0; j < blk[b].npred; j++) {
                int p = blk[b].pred[j];
                if (!in[p]) {
                    in[p] = 1;
                    stk[sp++] = p;
                }
            }
        }
        for (int b = 0; b < nblk; b++)
            blk[b].loop += in[b];
    }
    free(in);
    free(stk);
}

/* a jump to a small block that ends in a conditional jump takes a copy of it: the loops get
 * their test at the bottom, and one jump less each time round */
static void taildup(void) {
    for (int bi = 0; bi < nblk; bi++) {
        Blk *b = &blk[bi];
        if (b->jk != J_JMP || b->s1 == bi)
            continue;
        Blk *h = &blk[b->s1];
        if (h->jk != J_JCC || h->n > 3 || h->s1 == b->s1 || h->s2 == b->s1)
            continue;
        int hi = b->s1;
        (void)hi;
        for (int j = 0; j < h->n; j++) {
            GROW(b->ins, b->n, b->cap);
            b->ins[b->n++] = h->ins[j];
        }
        b->jk = J_JCC;
        b->cc = h->cc;
        b->s1 = h->s1;
        b->s2 = h->s2;
    }
}

/* ---------- loop-invariant code out of loops ---------- */

static void addpreheaders(void) {
    /* the headers: targets of back edges */
    char *hdr = xcalloc(nblk + 1);
    int nh = 0;
    for (int bi = 0; bi < nblk; bi++) {
        int s[2] = {blk[bi].s1, blk[bi].s2};
        for (int j = 0; j < 2; j++)
            if (s[j] >= 0 && dominates(s[j], bi) && !hdr[s[j]]) {
                hdr[s[j]] = 1;
                nh++;
            }
    }
    if (!nh) {
        free(hdr);
        return;
    }
    int n0 = nblk;
    Blk *old = blk;
    int *map = xcalloc(sizeof(int) * (n0 + 1)), *ph = xcalloc(sizeof(int) * (n0 + 1));
    int cnew = n0 + nh + 1;
    Blk *nb = xcalloc(sizeof(Blk) * cnew);
    int n = 0;
    for (int bi = 0; bi < n0; bi++) {
        if (hdr[bi] && bi != rpo[0]) {
            Blk *p = &nb[n];
            memset(p, 0, sizeof(Blk));
            p->name = "ph";
            p->jk = J_JMP;
            p->s1 = -2 - bi; /* resolved below */
            p->s2 = -1;
            ph[bi] = n++;
        } else
            ph[bi] = -1;
        nb[n] = old[bi];
        map[bi] = n++;
    }
    for (int j = 0; j < n; j++) {
        Blk *b = &nb[j];
        if (b->s1 <= -2) {
            b->s1 = map[-2 - b->s1];
            continue;
        }
        int src = -1;
        for (int bi = 0; bi < n0; bi++)
            if (map[bi] == j)
                src = bi;
        int *s[2] = {&b->s1, &b->s2};
        for (int q = 0; q < 2; q++) {
            int t = *s[q];
            if (t < 0)
                continue;
            if (ph[t] >= 0 && !dominates(t, src))
                *s[q] = ph[t];
            else
                *s[q] = map[t];
        }
    }
    free(old);
    blk = nb;
    nblk = n;
    cblk = cnew;
    free(map);
    free(ph);
    free(hdr);
}

static void licm(void) {
    nothread = 1;
    addpreheaders();
    cfg();
    doms();
    loopdepth();
    usedef();
    /* the loops: a header and the blocks of its body */
    char *inl = xcalloc(nblk + 1);
    int *stk = xcalloc(sizeof(int) * (nblk + 1));
    int *stamp_ = xcalloc(sizeof(int) * ntmp);
    int *order_ = xcalloc(sizeof(int) * (nblk + 1));
    int nl = 0;
    /* the headers, the inner loops first: deeper rpo position of the header is not enough,
     * take the loop depth */
    int *hd = xcalloc(sizeof(int) * (nblk + 1));
    for (int bi = 0; bi < nblk; bi++) {
        int isb = 0;
        for (int j = 0; j < blk[bi].npred; j++)
            if (dominates(bi, blk[bi].pred[j]))
                isb = 1;
        if (isb)
            hd[nl++] = bi;
    }
    for (int x = 0; x < nl; x++)
        for (int y = x + 1; y < nl; y++)
            if (blk[hd[y]].loop > blk[hd[x]].loop) {
                int t = hd[x];
                hd[x] = hd[y];
                hd[y] = t;
            }
    int st = 0;
    for (int li = 0; li < nl; li++) {
        int h = hd[li];
        /* the preheader: the one predecessor from outside */
        int pre = -1, npre = 0;
        for (int j = 0; j < blk[h].npred; j++) {
            int p = blk[h].pred[j];
            if (!dominates(h, p))
                pre = p, npre++;
        }
        if (npre != 1 || blk[pre].jk != J_JMP)
            continue;
        memset(inl, 0, nblk);
        int sp = 0;
        inl[h] = 1;
        for (int j = 0; j < blk[h].npred; j++) {
            int p = blk[h].pred[j];
            if (dominates(h, p) && !inl[p]) {
                inl[p] = 1;
                stk[sp++] = p;
            }
        }
        while (sp) {
            int b = stk[--sp];
            for (int j = 0; j < blk[b].npred; j++) {
                int p = blk[b].pred[j];
                if (!inl[p]) {
                    inl[p] = 1;
                    stk[sp++] = p;
                }
            }
        }
        /* what is set in the loop */
        st++;
        int no = 0;
        for (int r = 0; r < nrpo; r++)
            if (inl[rpo[r]])
                order_[no++] = rpo[r];
        for (int q = 0; q < no; q++) {
            Blk *b = &blk[order_[q]];
            for (int j = 0; j < b->n; j++)
                if (ISTMP(b->ins[j].to))
                    stamp_[RV(b->ins[j].to)] = st;
        }
        /* move what does not change */
        Blk *pb = &blk[pre];
        for (int q = 0; q < no; q++) {
            int bi = order_[q];
            for (int j = 0; j < blk[bi].n; j++) {
                Ins *i = &blk[bi].ins[j];
                switch (i->op) {
                case O_COPY: case O_ADD: case O_SUB: case O_MUL: case O_AND: case O_OR:
                case O_XOR: case O_SHL: case O_SHR: case O_SAR: case O_NEG: case O_EXT:
                case O_EXTS: case O_TRUNCD: case O_CAST: case O_SWTOF: case O_SLTOF:
                case O_UWTOF: case O_ULTOF: case O_SQRT:
                    break;
                default:
                    continue;
                }
                if (!single(i->to))
                    continue;
                int ok = 1;
                Ref ops[2] = {i->a, i->b};
                for (int q2 = 0; q2 < 2 && ok; q2++) {
                    Ref r = ops[q2];
                    if (!r || RK(r) == RCON)
                        continue;
                    if (!ISTMP(r) || RV(r) < NPHYS || tmp[RV(r)].slotaddr && 0) {
                        ok = 0;
                        break;
                    }
                    Tmp *t = &tmp[RV(r)];
                    if (single(r))
                        ok = !inl[t->defb];
                    else
                        ok = stamp_[RV(r)] != st;
                }
                if (!ok)
                    continue;
                /* a constant to copy is no gain: it becomes an immediate */
                if (i->op == O_COPY && RK(i->a) == RCON && con[RV(i->a)].k == 0)
                    continue;
                Ins c = *i;
                i->op = O_NOP;
                i->to = i->a = i->b = 0;
                GROW(pb->ins, pb->n, pb->cap);
                pb->ins[pb->n] = c;
                tmp[RV(c.to)].defb = pre;
                tmp[RV(c.to)].defi = pb->n;
                pb->n++;
            }
        }
    }
    free(inl);
    free(stk);
    free(stamp_);
    free(order_);
    free(hd);
}

/* ---------- the frame and the assembly ---------- */
static char *rn64[] = {"rax", "rcx", "rdx", "rbx", "rsp", "rbp", "rsi", "rdi",
                       "r8",  "r9",  "r10", "r11", "r12", "r13", "r14", "r15"};
static char *rn32[] = {"eax", "ecx", "edx",  "ebx",  "esp",  "ebp",  "esi",  "edi",
                       "r8d", "r9d", "r10d", "r11d", "r12d", "r13d", "r14d", "r15d"};
static char *rn16[] = {"ax",  "cx",  "dx",   "bx",   "sp",   "bp",   "si",   "di",
                       "r8w", "r9w", "r10w", "r11w", "r12w", "r13w", "r14w", "r15w"};
static char *rn8[] = {"al",  "cl",  "dl",   "bl",   "spl",  "bpl",  "sil",  "dil",
                      "r8b", "r9b", "r10b", "r11b", "r12b", "r13b", "r14b", "r15b"};
static int csregs[] = {RBX, R12, R13, R14, R15};
static int csused[5], ncs, hasframe, fsize, lbase;

static void preg(int r, int sz) {
    if (r >= XMM0) {
        fprintf(outf, "%%xmm%d", r - XMM0);
        return;
    }
    char **t = sz == 8 ? rn64 : sz == 4 ? rn32 : sz == 2 ? rn16 : rn8;
    fprintf(outf, "%%%s", t[r]);
}
static void pmem(Ref r) {
    Mem *m = &mem[RV(r)];
    if (m->con >= 0) {
        Con *c = &con[m->con];
        i64 d = c->v + m->disp;
        if (d)
            fprintf(outf, "%s%+lld(%%rip)", c->sym, (long long)d);
        else
            fprintf(outf, "%s(%%rip)", c->sym);
        return;
    }
    i64 d = m->disp;
    int base = ISTMP(m->base) ? RV(m->base) : -1;
    if (m->slot >= 0) {
        d += slot[m->slot].off;
        base = RBP;
    }
    if (d || base < 0)
        fprintf(outf, "%lld", (long long)d);
    if (base < 0 && !ISTMP(m->index))
        return;
    fputc('(', outf);
    if (base >= 0)
        fprintf(outf, "%%%s", rn64[base]);
    if (ISTMP(m->index))
        fprintf(outf, ", %%%s, %d", rn64[RV(m->index)], m->scale ? m->scale : 1);
    fputc(')', outf);
}
static void pop(Ref r, int sz) {
    switch (RK(r)) {
    case RTMP: preg(RV(r), sz); break;
    case RCON: {
        i64 v = con[RV(r)].v;
        if (sz == 1)
            v = (int8_t)v;
        else if (sz == 2)
            v = (int16_t)v;
        else if (sz == 4)
            v = (int32_t)v;
        fprintf(outf, "$%lld", (long long)v);
        break;
    }
    case RMEM: pmem(r); break;
    }
}
static int ksz(int k) {
    return k == KW || k == KS ? 4 : 8;
}
static char ksuf(int k) {
    return k == KW ? 'l' : 'q';
}
static void ins2(char *mn, Ref a, int sa, Ref b, int sb) {
    fprintf(outf, "\t%s ", mn);
    pop(a, sa);
    fputs(", ", outf);
    pop(b, sb);
    fputc('\n', outf);
}
static void ins1(char *mn, Ref a, int sa) {
    fprintf(outf, "\t%s ", mn);
    pop(a, sa);
    fputc('\n', outf);
}
static char mbuf[32];
static char *mn(char *base, int k) {
    snprintf(mbuf, sizeof(mbuf), "%s%c", base, ksuf(k));
    return mbuf;
}

/* inline assembly: the template with its operands. %N, %kN %bN %wN %qN (the register in 32, 8, 16
 * or 64 bits), %= (a number of its own for each use), %% */
static void emitasm(AsmIns *a) {
    static int uniq;
    uniq++;
    fputc('\t', outf);
    for (char *t = a->tmpl; *t; t++) {
        if (*t == '\n') {
            fputs("\n\t", outf);
            continue;
        }
        if (*t != '%') {
            fputc(*t, outf);
            continue;
        }
        t++;
        if (*t == '%') {
            fputc('%', outf);
            continue;
        }
        if (*t == '=') {
            fprintf(outf, "%d", uniq);
            continue;
        }
        int sz = 0;
        if (*t == 'k' || *t == 'b' || *t == 'w' || *t == 'q') {
            sz = *t == 'k' ? 4 : *t == 'b' ? 1 : *t == 'w' ? 2 : 8;
            t++;
        }
        if (*t < '0' || *t > '9')
            die("asm: % without an operand number");
        int n = *t - '0';
        while (t[1] >= '0' && t[1] <= '9' && n < 100)
            n = n * 10 + (*++t - '0');
        if (n >= a->nop)
            die("asm: operand number too high");
        AsmOpnd *o = &a->op[n];
        if (o->kind == 't')
            o = &a->op[o->imm];
        if (o->kind == 'n')
            fprintf(outf, "$%lld", (long long)o->imm);
        else if (o->kind == 'm')
            fprintf(outf, "(%%%s)", rn64[o->reg]);
        else
            preg(o->reg, sz ? sz : o->size);
    }
    fputc('\n', outf);
}
static void emitins(Ins *i) {
    int k = i->k, sz = ksz(k);
    switch (i->op) {
    case X_MOV:
        if (KFLT(k)) {
            if (i->to != i->a)
                ins2("movaps", i->a, 16, i->to, 16);
            return;
        }
        if (RK(i->a) == RCON) {
            i64 v = con[RV(i->a)].v;
            if (k == KW)
                v = (int32_t)v;
            if (v == 0)
                ins2("xorl", i->to, 4, i->to, 4);
            else if (k == KW)
                fprintf(outf, "\tmovl $%d, %%%s\n", (int)v, rn32[RV(i->to)]);
            else if ((u64)v <= 0xffffffffull)
                fprintf(outf, "\tmovl $%lld, %%%s\n", (long long)v, rn32[RV(i->to)]);
            else if (fits32(v))
                fprintf(outf, "\tmovq $%lld, %%%s\n", (long long)v, rn64[RV(i->to)]);
            else if (0)
                fprintf(outf, "\tmovl $%lld, %%%s\n", (long long)v, rn32[RV(i->to)]);
            else
                fprintf(outf, "\tmovabsq $%lld, %%%s\n", (long long)v, rn64[RV(i->to)]);
            return;
        }
        if (i->to != i->a)
            ins2(mn("mov", k), i->a, sz, i->to, sz);
        return;
    case X_LOAD: {
        static char *ldw[] = {"movsbl", "movzbl", "movswl", "movzwl", "movl", "movl", "movq", "movss", "movsd"};
        static char *ldl[] = {"movsbq", "movzbl", "movswq", "movzwl", "movslq", "movl", "movq", "movss", "movsd"};
        int l = i->aux;
        char *m = k == KL ? ldl[l] : ldw[l];
        int dsz = l == LL ? 8 : (k == KL && (l == LSB || l == LSH || l == LSW)) ? 8 : 4;
        ins2(m, i->a, 8, i->to, KFLT(k) ? 16 : dsz);
        return;
    }
    case X_STORE: {
        static char *stm[] = {"movb", "movw", "movl", "movq", "movss", "movsd"};
        int s = i->aux;
        int vs = s == SS || s == SD ? 16 : ssize[s];
        ins2(stm[s], i->a, vs, i->b, 8);
        return;
    }
    case X_LEA:
        ins2("leaq", i->a, 8, i->to, 8);
        return;
    case X_ALU: {
        static char *an[] = {"add", "sub", "and", "or", "xor", "imul"};
        ins2(mn(an[i->aux], k), i->a, sz, i->to, sz);
        return;
    }
    case X_IMUL3:
        fprintf(outf, "\timul%c ", ksuf(k));
        pop(i->b, sz);
        fputs(", ", outf);
        pop(i->a, sz);
        fputs(", ", outf);
        pop(i->to, sz);
        fputc('\n', outf);
        return;
    case X_SHIFT: {
        static char *sn[] = {"shl", "shr", "sar"};
        ins2(mn(sn[i->aux], k), i->a, ISTMP(i->a) ? 1 : sz, i->to, sz);
        return;
    }
    case X_NEG:
        ins1(mn("neg", k), i->to, sz);
        return;
    case X_NOT:
        ins1(mn("not", k), i->to, sz);
        return;
    case X_CQO:
        fputs(k == KW ? "\tcltd\n" : "\tcqto\n", outf);
        return;
    case X_DIV:
        ins1(mn(i->aux ? "idiv" : "div", k), i->a, sz);
        return;
    case X_CMP:
        ins2(mn("cmp", k), i->b, sz, i->a, sz);
        return;
    case X_TEST:
        ins2(mn("test", k), i->b, sz, i->a, sz);
        return;
    case X_SETCC:
        fprintf(outf, "\tset%s ", ccname[i->aux]);
        pop(i->to, 1);
        fputs("\n\tmovzbl ", outf);
        pop(i->to, 1);
        fputs(", ", outf);
        pop(i->to, 4);
        fputc('\n', outf);
        return;
    case X_CMOV:
        fprintf(outf, "\tcmov%s ", ccname[i->aux]);
        pop(i->a, sz);
        fputs(", ", outf);
        pop(i->to, sz);
        fputc('\n', outf);
        return;
    case X_FALU: {
        static char *fn[] = {"add", "sub", 0, 0, 0, "mul", 0, 0, 0, "div"};
        snprintf(mbuf, sizeof(mbuf), "%s%s", fn[i->aux], k == KS ? "ss" : "sd");
        ins2(mbuf, i->a, 16, i->to, 16);
        return;
    }
    case X_FCMP:
        ins2(k == KS ? "ucomiss" : "ucomisd", i->b, 16, i->a, 16);
        return;
    case X_CVT: {
        int from = i->aux >> 4;
        switch (i->aux & 15) {
        case CV_I2F:
            ins2(k == KS ? "cvtsi2ss" : "cvtsi2sd", i->a, ksz(from), i->to, 16);
            return;
        case CV_F2I:
            snprintf(mbuf, sizeof(mbuf), "cvtt%s2si%c", from == KS ? "ss" : "sd", ksuf(k));
            ins2(mbuf, i->a, 16, i->to, sz);
            return;
        default:
            ins2(from == KS ? "cvtss2sd" : "cvtsd2ss", i->a, 16, i->to, 16);
            return;
        }
    }
    case X_CAST:
        if (KFLT(k))
            ins2("movq", i->a, 8, i->to, 16);
        else
            ins2("movq", i->a, 16, i->to, 8);
        return;
    case X_SQRT:
        ins2(k == KS ? "sqrtss" : "sqrtsd", i->a, 16, i->to, 16);
        return;
    case X_CALL:
        if (RK(i->a) == RCON)
            fprintf(outf, "\tcallq %s\n", con[RV(i->a)].sym);
        else
            fprintf(outf, "\tcallq *%%%s\n", rn64[RV(i->a)]);
        return;
    case X_REPMOVS:
        fputs("\trep movsb\n", outf);
        return;
    case X_ASM:
        emitasm(&asms[i->aux]);
        return;
    case X_SPADJ:
        if (i->aux > 0)
            fprintf(outf, "\tsubq $%d, %%rsp\n", i->aux);
        else
            fprintf(outf, "\taddq $%d, %%rsp\n", -i->aux);
        return;
    case X_FZERO:
        ins2("pxor", i->to, 16, i->to, 16);
        return;
    case X_SALLOC:
        ins2("subq", i->a, 8, TMP(RSP), 8);
        ins2("movq", TMP(RSP), 8, i->to, 8);
        return;
    case X_EXT: {
        int l = i->aux;
        switch (l) {
        case LSB: ins2(k == KL ? "movsbq" : "movsbl", i->a, 1, i->to, sz); return;
        case LUB: ins2("movzbl", i->a, 1, i->to, 4); return;
        case LSH: ins2(k == KL ? "movswq" : "movswl", i->a, 2, i->to, sz); return;
        case LUH: ins2("movzwl", i->a, 2, i->to, 4); return;
        case LSW: ins2("movslq", i->a, 4, i->to, 8); return;
        default: ins2("movl", i->a, 4, i->to, 4); return;
        }
    }
    }
    die("cannot emit instruction");
}

static void plabel(int b) {
    fprintf(outf, ".Lv%d", lbase + b);
}
static void jmpto(char *j, int b) {
    fprintf(outf, "\t%s ", j);
    plabel(b);
    fputc('\n', outf);
}

static void emitfn(void) {
    /* the guard value: right below %rbp, above everything an overflow could run over */
    int guard = vbe_stackprot && !fnosp && (nallocslots > 0 || dynstack);
    /* the slots below %rbp */
    int off = guard ? 8 : 0;
    for (int s = 0; s < nslot; s++) {
        int al = slot[s].align < 4 ? 4 : slot[s].align;
        off += slot[s].size;
        off = (off + al - 1) / al * al;
        slot[s].off = -off;
    }
    /* the callee-saved registers in use, and whether there must be a frame */
    memset(csused, 0, sizeof(csused));
    int calls = 0, userbp = off > 0;
    for (int bi = 0; bi < nblk; bi++)
        for (int j = 0; j < blk[bi].n; j++) {
            Ins *i = &blk[bi].ins[j];
            if (i->op == X_CALL || i->op == X_SPADJ)
                calls = 1;
            insregs(i);
            for (int d = 0; d < nd; d++)
                for (int c = 0; c < 5; c++)
                    if (defs[d] == csregs[c])
                        csused[c] = 1;
            Ref rs[3] = {i->to, i->a, i->b};
            for (int q = 0; q < 3; q++)
                if (RK(rs[q]) == RMEM) {
                    Mem *m = &mem[RV(rs[q])];
                    if (m->slot >= 0 || ISTMP(m->base) && RV(m->base) == RBP)
                        userbp = 1;
                }
        }
    ncs = 0;
    for (int c = 0; c < 5; c++)
        ncs += csused[c];
    hasframe = calls || userbp || dynstack || guard;
    fsize = (off + 7) & ~7;
    if (hasframe)
        while ((fsize + 8 * ncs) % 16)
            fsize += 8;

    fputs(".text\n.balign 16\n", outf);
    if (fexport)
        fprintf(outf, ".globl %s\n", fname);
    if (fmsabi) {
        /* called by the Microsoft convention (the UEFI firmware calls efi_main so): arguments in
         * rcx, rdx, r8, r9 to the registers of the System V convention, and rsi, rdi and
         * xmm6-15 are kept for the caller. The stack stays aligned to 16 for the call. */
        fprintf(outf, "%s:\n\tpushq %%rdi\n\tpushq %%rsi\n\tsubq $168, %%rsp\n", fname);
        if (!vbe_noxmm)
            for (int x = 6; x < 16; x++)
                fprintf(outf, "\tmovups %%xmm%d, %d(%%rsp)\n", x, (x - 6) * 16);
        fprintf(outf, "\tmovq %%rcx, %%rdi\n\tmovq %%rdx, %%rsi\n\tmovq %%r8, %%rdx\n"
                      "\tmovq %%r9, %%rcx\n\tcall %s.sysv\n", fname);
        if (!vbe_noxmm)
            for (int x = 6; x < 16; x++)
                fprintf(outf, "\tmovups %d(%%rsp), %%xmm%d\n", (x - 6) * 16, x);
        fputs("\taddq $168, %rsp\n\tpopq %rsi\n\tpopq %rdi\n\tret\n.balign 16\n", outf);
        fprintf(outf, "%s.sysv:\n", fname);
    } else
        fprintf(outf, "%s:\n", fname);
    if (hasframe) {
        fputs("\tpushq %rbp\n\tmovq %rsp, %rbp\n", outf);
        if (fsize)
            fprintf(outf, "\tsubq $%d, %%rsp\n", fsize);
    }
    if (guard)
        fputs("\tmovq __stack_chk_guard(%rip), %r11\n\tmovq %r11, -8(%rbp)\n", outf);
    for (int c = 0; c < 5; c++)
        if (csused[c])
            fprintf(outf, "\tpushq %%%s\n", rn64[csregs[c]]);
    /* the targets of jumps back: the starts of loops, aligned */
    char *back = xcalloc(nblk + 1);
    for (int bi = 0; bi < nblk; bi++) {
        if (blk[bi].s1 >= 0 && blk[bi].s1 <= bi)
            back[blk[bi].s1] = 1;
        if (blk[bi].s2 >= 0 && blk[bi].s2 <= bi)
            back[blk[bi].s2] = 1;
    }
    for (int bi = 0; bi < nblk; bi++) {
        Blk *b = &blk[bi];
        if (bi && back[bi])
            fputs(".p2align 4\n", outf);
        if (bi)
            plabel(bi), fputs(":\n", outf);
        for (int j = 0; j < b->n; j++)
            emitins(&b->ins[j]);
        int next = bi + 1 < nblk ? bi + 1 : -1;
        switch (b->jk) {
        case J_JMP:
            if (b->s1 != next)
                jmpto("jmp", b->s1);
            break;
        case J_JCC:
            if (b->cc == XFEQ) {
                jmpto("jp", b->s2);
                if (b->s1 == next)
                    jmpto("jnz", b->s2);
                else {
                    jmpto("jz", b->s1);
                    if (b->s2 != next)
                        jmpto("jmp", b->s2);
                }
            } else if (b->cc == XFNE) {
                jmpto("jp", b->s1);
                if (b->s1 == next)
                    jmpto("jz", b->s2);
                else {
                    jmpto("jnz", b->s1);
                    if (b->s2 != next)
                        jmpto("jmp", b->s2);
                }
            } else if (b->s1 == next) {
                snprintf(mbuf, sizeof(mbuf), "j%s", ccname[ccneg[b->cc]]);
                jmpto(mbuf, b->s2);
            } else {
                snprintf(mbuf, sizeof(mbuf), "j%s", ccname[b->cc]);
                jmpto(mbuf, b->s1);
                if (b->s2 != next)
                    jmpto("jmp", b->s2);
            }
            break;
        case J_RET:
            if (guard)
                fprintf(outf, "\tmovq -8(%%rbp), %%r11\n\txorq __stack_chk_guard(%%rip), %%r11\n"
                              "\tjnz .Lsg%d\n", lbase);
            if (dynstack && ncs)
                fprintf(outf, "\tleaq -%d(%%rbp), %%rsp\n", fsize + 8 * ncs);
            for (int c = 4; c >= 0; c--)
                if (csused[c])
                    fprintf(outf, "\tpopq %%%s\n", rn64[csregs[c]]);
            if (hasframe)
                fputs("\tleave\n", outf);
            fputs("\tret\n", outf);
            break;
        default:
            fputs("\tud2\n", outf);
        }
    }
    if (guard)
        fprintf(outf, ".Lsg%d:\n\tcallq __stack_chk_fail\n\tud2\n", lbase);
    fprintf(outf, ".type %s, @function\n.size %s, .-%s\n", fname, fname, fname);
    lbase += nblk + guard;
    free(back);
}

/* ---------- a look inside (VBE_DUMP=1) ---------- */
static char *opn[] = {"nop", "copy", "add", "sub", "neg", "div", "rem", "udiv", "urem", "mul", "and", "or", "xor",
    "sar", "shr", "shl", "cmp", "store", "load", "ext", "exts", "truncd", "stosi", "stoui",
    "dtosi", "dtoui", "swtof", "uwtof", "sltof", "ultof", "cast", "alloc", "vastart", "blit",
    "sqrt", "call", "addr", "spadj", "asm",
    "X_mov", "X_load", "X_store", "X_lea", "X_alu", "X_imul3", "X_shift", "X_neg", "X_not", "X_cqo", "X_div", "X_cmp",
    "X_test", "X_setcc", "X_cmov", "X_falu", "X_fcmp", "X_cvt", "X_cast", "X_sqrt", "X_call", "X_repmovs", "X_spadj",
    "X_fzero", "X_ext", "X_salloc", "X_asm"};
static void dref(Ref r) {
    switch (RK(r)) {
    case RNONE: fprintf(stderr, "_"); break;
    case RTMP: if (RV(r) < NPHYS) fprintf(stderr, "%%%s", RV(r) < 16 ? rn64[RV(r)] : "xmm"); else fprintf(stderr, "%%%d%s", RV(r), tmp[RV(r)].ndef == 1 ? "" : "*"); break;
    case RCON: if (con[RV(r)].k) fprintf(stderr, "$%s", con[RV(r)].sym); else fprintf(stderr, "%lld", (long long)con[RV(r)].v); break;
    case RMEM: { Mem *m = &mem[RV(r)]; fprintf(stderr, "["); dref(m->base); fprintf(stderr, "+"); dref(m->index); fprintf(stderr, "*%d+%lld s%d c%d]", m->scale, (long long)m->disp, m->slot, m->con); }
    }
}
static void dump(char *what) {
    if (!getenv("VBE_DUMP"))
        return;
    fprintf(stderr, "=== %s %s\n", fname, what);
    for (int bi = 0; bi < nblk; bi++) {
        Blk *b = &blk[bi];
        fprintf(stderr, "@%d %s (loop %d):\n", bi, b->name ? b->name : "", b->loop);
        for (int j = 0; j < b->n; j++) {
            Ins *i = &b->ins[j];
            fprintf(stderr, "\t");
            if (i->to) { dref(i->to); fprintf(stderr, " =%d ", i->k); }
            fprintf(stderr, "%s.%d ", opn[i->op], i->aux);
            dref(i->a); fprintf(stderr, ", "); dref(i->b); fprintf(stderr, "\n");
        }
        fprintf(stderr, "\tjk%d cc%d ", b->jk, b->cc); dref(b->jarg); fprintf(stderr, " -> %d %d\n", b->s1, b->s2);
    }
}

/* the registers instead of the temporaries */
static Ref mapref(Ref r) {
    if (ISTMP(r) && RV(r) >= NPHYS)
        return TMP(color[RV(r)]);
    if (RK(r) == RMEM) {
        Mem *m = &mem[RV(r)];
        if (ISTMP(m->base) && RV(m->base) >= NPHYS)
            m->base = TMP(color[RV(m->base)]);
        if (ISTMP(m->index) && RV(m->index) >= NPHYS)
            m->index = TMP(color[RV(m->index)]);
    }
    return r;
}
static void assign(void) {
    for (int bi = 0; bi < nblk; bi++) {
        Blk *b = &blk[bi];
        int w = 0;
        for (int j = 0; j < b->n; j++) {
            Ins i = b->ins[j];
            i.to = mapref(i.to);
            i.a = mapref(i.a);
            i.b = mapref(i.b);
            if (i.op == X_MOV && i.to == i.a)
                continue;
            b->ins[w++] = i;
        }
        b->n = w;
    }
}

static void regalloc(void) {
    regmask[0] = regmask[1] = 0;
    for (int j = 0; j < nk[0]; j++)
        regmask[0] |= 1u << order[0][j];
    for (int j = 0; j < nk[1]; j++)
        regmask[1] |= 1u << order[1][j];
    for (int it = 0;; it++) {
        liveness();
        build();
        int ns = colour();
        if (getenv("VBE_RA")) fprintf(stderr, "ra %s round %d: %d temps, %d spills, %zu edges%s\n", fname, it, ntmp, ns, usebm ? 0 : ehn, usebm ? " (matrix)" : "");
        if (!ns)
            break;
        freegraph();
        free(color);
        if (it > 40)
            die("register allocation does not end");
        rewrite();
    }
    assign();
    freegraph();
    free(color);
}

static void compile_fn(void) {
    dynstack = 0;
    abi();
    promote();
    deadcopies();
    nothread = 0;
    cfg();
    doms();
    gvn();
    licm();
    gvn();
    dump("opt");
    nothread = 0;
    isel();
    cfg();
    taildup();
    cfg();
    doms();
    loopdepth();
    dump("isel");
    for (int r = 0; r < 4; r++) {
        liveness();
        if (!dce())
            break;
    }
    regalloc();
    emitfn();
    for (int bi = 0; bi < nblk; bi++) {
        free(blk[bi].ins);
        free(blk[bi].pred);
        free(blk[bi].in);
        free(blk[bi].out);
    }
    nblk = 0;
}

static void beginfn(void) {
    afree();
    ntmp = ncon = nmem = nslot = ncall = nblk = nasms = 0;
    for (int r = 0; r < NPHYS; r++)
        newtmp(r >= XMM0 ? KD : KL);
    for (int j = 0; j < cshash; j++)
        shash[j] = -1;
    nshash = 0;
    for (int j = 0; j < ctmap; j++)
        tmap[j] = -1;
    for (int j = 0; j < cpmap; j++)
        pmap[j] = -1;
    fname = NULL;
}

static void compile_all(FILE *out);
/* the whole input in memory */
void vbe_compile_mem(char *il, size_t len, FILE *out) {
    src = xrealloc(NULL, len + 1);
    memcpy(src, il, len);
    src[len] = 0;
    compile_all(out);
}
/* the whole input: types and functions */
void vbe_compile(FILE *in, FILE *out) {
    size_t cap = 1 << 16, n = 0;
    src = xrealloc(NULL, cap);
    for (;;) {
        if (n + 4096 > cap) {
            cap *= 2;
            src = xrealloc(src, cap);
        }
        size_t r = fread(src + n, 1, cap - n - 1, in);
        if (!r)
            break;
        n += r;
    }
    src[n] = 0;
    compile_all(out);
}
static void compile_all(FILE *out) {
    p = src;
    outf = out;
    nagg = 0;
    lineno = 1;
    lbase = 0; /* each file counts its labels from 0: the same output in one process or many */
    for (;;) {
        blank();
        if (!*p)
            break;
        if (*p == '\n') {
            p++;
            lineno++;
            continue;
        }
        if (*p == '#') {
            endline();
            continue;
        }
        if (word("type")) {
            typedef_();
            endline();
            continue;
        }
        fmsabi = word("msabi");
        fnosp = word("nosp");
        int ex = word("export");
        if (word("function")) {
            beginfn();
            function(ex);
            continue;
        }
        die("function or type expected");
    }
    fputs(".section .note.GNU-stack,\"\",@progbits\n", outf);
    afree();
    free(src);
    src = p = NULL;
    fname = NULL;
}
