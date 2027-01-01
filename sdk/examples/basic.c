/* Violyx-BASIC: a small BASIC for Violyx, with English and German commands (also mixed).
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Modern style without line numbers: blocks (IF/WENN ... END IF/ENDE WENN, FOR/FÜR ... NEXT/
 * WEITER, DO/WIEDERHOLE ... LOOP/SCHLEIFE, WHILE/SOLANGE ... WEND/ENDE SOLANGE), SUB/PROZEDUR
 * and FUNCTION/FUNKTION with parameters, numbers, texts (NAME$), arrays (DIM/FELD), DATA/DATEN,
 * colours, text at any place, pixel graphics and sprites, keys (also held ones for games), tones,
 * music and sound files, files, the internet and random numbers.
 *
 *   basic spiel.bas [-E RESULTFILE]
 *
 * Started without a program it shows its start page: help, examples, a new program. Write
 * starts programs with F8 and passes -E: the result (RUN, END or ERR line message) lands in that
 * file, so Write can jump to the line of an error. An installed BASIC program (see the kernel,
 * prog_install_basic) is this interpreter with the program as main.bas in its data folder.
 *
 * This is the interpreter. The language itself is read by basic_front.h, and what a program does
 * when it runs is in basic_rt.h; the C compiler uses both too and turns a program into machine
 * code (cc spiel.bas), which then behaves exactly like here. */
#include "violyx.h"
#include <math.h>
#ifndef HOSTTEST
#define BAS_HTTPS /* HTTPS with Mbed TLS (helpers/vxhttps.c) */
#endif
#include "basic_rt.h"
#define BF_ALLOC(n) bas_alloc(n)
#define BF_FREE(p)  bas_free(p)
__attribute__((noreturn)) static void bf_fail(int line, const char *de, const char *en, const char *x) {
    bas_lineno = line;
    bas_fail(de, en, x);
}
#include "basic_front.h"

/* ---------------------------------------------------------------- calling the runtime
   The functions and commands of the language are functions of the runtime with numbers (double)
   and texts or switches (pointers, ints). In the calling convention of x86-64 the numbers go into
   xmm registers and the rest into the general ones, each kind in its own order, so one shape of
   call serves all of them. */
typedef double (*bi_fd)(double, double, double, double, double, double, double, double, void *, void *,
                        void *, void *, void *, void *);
typedef void *(*bi_fp)(double, double, double, double, double, double, double, double, void *, void *,
                       void *, void *, void *, void *);
#define BI_FN_(en, de, rt, ret, args, min, d0, d1) (void *)rt,
#define BI_CMD_(kw, en, de, rt, args, min, d0, d1, d2) (void *)rt,
static void *const bi_fnp[] = {BAS_FUNCS(BI_FN_) 0};
static void *const bi_cmdp[] = {BAS_CMDS(BI_CMD_) 0};

typedef union {
    double n;
    char *s;
} bi_cell;
typedef struct {
    bi_cell *L;
    basarr **LA;
    bi_cell res;
} bi_frame;
static bprog *P;
static bi_cell *G;
static basarr **GA;
static bi_frame *F; /* the procedure that runs; 0: the main program */

static bi_cell *bi_var(int r) {
    return VSC(r) == V_G ? &G[VIX(r)] : &F->L[VIX(r)];
}
static basarr **bi_arr(int r) {
    return VSC(r) == V_GA ? &GA[VIX(r)] : &F->LA[VIX(r)];
}
static double bi_num(bnode *e);
static char *bi_str(bnode *e, int *own);
static int bi_truth(bnode *e) {
    if (!e->ty)
        return bi_num(e) != 0;
    int own;
    char *s = bi_str(e, &own);
    int r = s && s[0];
    if (own)
        bas_free(s);
    return r;
}
/* a text value that must stay valid while later values are worked out: those may call a FUNCTION
   of the program, which may change the variable it came from */
static char *bi_keep(bnode *e, int *own, int later_call) {
    char *s = bi_str(e, own);
    if (!*own && later_call && s) {
        s = bas_dup(s);
        *own = 1;
    }
    return s;
}
static void *bi_elem(bnode *e, int write) {
    double i = bi_num(e->a), j = e->b ? bi_num(e->b) : 0;
    return bas_elem(bi_arr(e->v), i, j, e->b != 0, write, e->ty, P->names[e->op]);
}
/* a function or command of the runtime with its values */
static void *bi_rt(void *fn, const char *types, bnode **arg, int na, int ret_text, double *num) {
    double d[8] = {0, 0, 0, 0, 0, 0, 0, 0};
    void *p[6] = {0, 0, 0, 0, 0, 0};
    char *owned[6];
    int nd = 0, np = 0, no = 0;
    for (int i = 0; i < na; i++) {
        int later = 0;
        for (int j = i + 1; j < na; j++)
            later |= arg[j]->call;
        char t = types[i];
        if (t == 'n')
            d[nd++] = bi_num(arg[i]);
        else if (t == 'o' || t == 'O')
            p[np++] = (void *)(long)bi_num(arg[i]);
        else {
            int own;
            char *s = bi_keep(arg[i], &own, later);
            if (own)
                owned[no++] = s;
            p[np++] = s;
        }
    }
    void *r = 0;
    if (ret_text)
        r = ((bi_fp)fn)(d[0], d[1], d[2], d[3], d[4], d[5], d[6], d[7], p[0], p[1], p[2], p[3], p[4], p[5]);
    else {
        double x = ((bi_fd)fn)(d[0], d[1], d[2], d[3], d[4], d[5], d[6], d[7], p[0], p[1], p[2], p[3], p[4], p[5]);
        if (num)
            *num = x;
    }
    for (int i = 0; i < no; i++)
        bas_free(owned[i]);
    return r;
}
static bi_cell bi_call(int pi, bnode **arg, int na);
static double bi_num(bnode *e) {
    switch (e->k) {
        case N_NUM:
            return e->n;
        case N_VAR:
            return bi_var(e->v)->n;
        case N_ELEM:
            return *(double *)bi_elem(e, 0);
        case N_NEG:
            return -bi_num(e->a);
        case N_NOT:
            return !bi_truth(e->a);
        case N_AND: { /* both sides are worked out, as in other BASICs */
            int x = bi_truth(e->a), y = bi_truth(e->b);
            return x && y;
        }
        case N_OR: {
            int x = bi_truth(e->a), y = bi_truth(e->b);
            return x || y;
        }
        case N_XOR: {
            int x = bi_truth(e->a), y = bi_truth(e->b);
            return x != y;
        }
        case N_ARITH: {
            double a = bi_num(e->a), b = bi_num(e->b);
            switch (e->op) {
                case '+': return a + b;
                case '-': return a - b;
                case '*': return a * b;
                case '/':
                    if (b == 0)
                        bas_divzero();
                    return a / b;
                case '\\': return bas_idiv(a, b);
                case 'm': return bas_mod(a, b);
                default: return bas_pow(a, b);
            }
        }
        case N_CMP: {
            double c;
            if (e->a->ty) {
                int o1, o2;
                char *a = bi_keep(e->a, &o1, e->b->call), *b = bi_str(e->b, &o2);
                c = bas_cmp(a, b);
                if (o1)
                    bas_free(a);
                if (o2)
                    bas_free(b);
            } else {
                double a = bi_num(e->a), b = bi_num(e->b);
                c = a < b ? -1 : a > b ? 1 : 0;
            }
            switch (e->op) {
                case '=': return c == 0;
                case '<': return c < 0;
                case '>': return c > 0;
                case O_LE: return c <= 0;
                case O_GE: return c >= 0;
                default: return c != 0;
            }
        }
        case N_FN: {
            double x = 0;
            bi_rt(bi_fnp[e->op], bf_fns[e->op].args, e->arg, e->na, 0, &x);
            return x;
        }
        case N_CALL:
            return bi_call(e->v, e->arg, e->na).n;
    }
    return 0;
}
static char *bi_str(bnode *e, int *own) {
    *own = 0;
    switch (e->k) {
        case N_STR:
            return P->lits[e->v];
        case N_NULL:
            return 0;
        case N_VAR:
            return bi_var(e->v)->s;
        case N_ELEM:
            return *(char **)bi_elem(e, 0);
        case N_CAT: {
            int o1, o2;
            char *a = bi_keep(e->a, &o1, e->b->call), *b = bi_str(e->b, &o2);
            char *r = bas_cat(a, b);
            if (o1)
                bas_free(a);
            if (o2)
                bas_free(b);
            *own = 1;
            return r;
        }
        case N_FN:
            *own = 1;
            return bi_rt(bi_fnp[e->op], bf_fns[e->op].args, e->arg, e->na, 1, 0);
        case N_CALL: {
            char *s = bi_call(e->v, e->arg, e->na).s;
            *own = 1;
            return s ? s : bas_dup("");
        }
        case N_TOSTR:
            *own = 1;
            return bas_str(bi_num(e->a));
        case N_TOCHR:
            *own = 1;
            return bas_f_chr(bi_num(e->a));
    }
    return 0;
}
/* a value into its place; the text belongs to the place afterwards */
static void bi_store(bi_cell *c, int text, bnode *v) {
    if (!text) {
        c->n = bi_num(v);
        return;
    }
    int own;
    char *s = bi_str(v, &own);
    bas_sset(&c->s, own ? s : bas_dup(s));
}
static void bi_assign(bnode *dst, bnode *v) {
    if (dst->k == N_VAR) {
        bi_store(bi_var(dst->v), dst->ty, v);
        return;
    }
    /* an element: index first, then the value, then the place (the value may DIM the array anew) */
    double i = bi_num(dst->a), j = dst->b ? bi_num(dst->b) : 0;
    bi_cell c = {0};
    if (dst->ty) {
        int own;
        char *s = bi_str(v, &own);
        c.s = own ? s : bas_dup(s);
    } else
        c.n = bi_num(v);
    void *p = bas_elem(bi_arr(dst->v), i, j, dst->b != 0, 1, dst->ty, P->names[dst->op]);
    if (dst->ty)
        bas_sset((char **)p, c.s);
    else
        *(double *)p = c.n;
}
static void bi_run(int pi);
static bi_cell bi_call(int pi, bnode **arg, int na) {
    bproc *pr = &P->proc[pi];
    bi_frame nf;
    nf.L = bas_alloc(sizeof(bi_cell) * (size_t)(pr->nloc ? pr->nloc : 1));
    nf.LA = bas_alloc(sizeof(basarr *) * (size_t)(pr->nlarr ? pr->nlarr : 1));
    nf.res.s = 0;
    nf.res.n = 0;
    for (int i = 0; i < na; i++) /* the values, worked out where the call stands */
        bi_store(&nf.L[i], pr->locty[i], arg[i]);
    int line = bas_lineno;
    bi_frame *old = F;
    F = &nf;
    bas_enter();
    bi_run(pi);
    bas_leave();
    F = old;
    bas_lineno = line;
    for (int i = 0; i < pr->nloc; i++)
        if (pr->locty[i])
            bas_free(nf.L[i].s);
    for (int i = 0; i < pr->nlarr; i++)
        bas_arrfree(&nf.LA[i]);
    bas_free(nf.L);
    bas_free(nf.LA);
    if (pr->ty && !nf.res.s)
        nf.res.s = bas_dup("");
    return nf.res;
}
static void bi_print(bop *o) {
    for (int i = 0; i < o->na; i++) {
        bnode *e = o->arg[i];
        if (e->k == N_SEP) {
            if (e->op == ',')
                bas_print_tab();
            continue;
        }
        if (e->ty) {
            int own;
            char *s = bi_str(e, &own);
            bas_print_s(s);
            if (own)
                bas_free(s);
        } else
            bas_print_n(bi_num(e));
    }
    if (o->x)
        bas_print_nl();
    bas_print_end();
}
static void bi_put(bnode *dst, int text, double n, char *s) { /* INPUT and READ */
    if (dst->k == N_VAR) {
        bi_cell *c = bi_var(dst->v);
        if (text)
            bas_sset(&c->s, s);
        else
            c->n = n;
        return;
    }
    double i = bi_num(dst->a), j = dst->b ? bi_num(dst->b) : 0;
    void *p = bas_elem(bi_arr(dst->v), i, j, dst->b != 0, 1, text, P->names[dst->op]);
    if (text)
        bas_sset((char **)p, s);
    else
        *(double *)p = n;
}
static void bi_run(int pi) {
    bproc *pr = &P->proc[pi];
    int pc = 0;
    static unsigned cnt;
    for (;;) {
        bop *o = &pr->ops[pc];
        bas_lineno = o->line;
        if (!(++cnt & 2047))
            bas_tick(); /* a long calculation still lets the window breathe */
        switch (o->k) {
            case P_NOP:
                pc++;
                break;
            case P_JMP:
                pc = o->t;
                break;
            case P_JF:
                pc = bi_truth(o->a) ? pc + 1 : o->t;
                break;
            case P_JT:
                pc = bi_truth(o->a) ? o->t : pc + 1;
                break;
            case P_LET:
                bi_assign(o->a, o->b);
                pc++;
                break;
            case P_FRES:
                bi_store(&F->res, pr->ty, o->b);
                pc++;
                break;
            case P_PRINT:
                bi_print(o);
                pc++;
                break;
            case P_INPUT:
                bas_input(o->v >= 0 ? P->lits[o->v] : 0, o->x, o->types);
                for (int i = 0; i < o->na; i++)
                    if (o->types[i] == 's')
                        bi_put(o->arg[i], 1, 0, bas_input_s(i));
                    else
                        bi_put(o->arg[i], 0, bas_input_n(i), 0);
                pc++;
                break;
            case P_CMD:
                bi_rt(bi_cmdp[o->v], bf_cmds[o->v].args, o->arg, o->na, 0, 0);
                pc++;
                break;
            case P_DIM: {
                double a = bi_num(o->b), b = bi_num(o->c);
                bas_dim(bi_arr(o->v), a, b, bf_isstr(o->x), P->names[o->x]);
                pc++;
                break;
            }
            case P_FOR: {
                double a = bi_num(o->a), lim = bi_num(o->b), st = bi_num(o->c);
                bi_var(o->v)->n = a;
                bi_var(o->x)->n = lim;
                bi_var(o->y)->n = st;
                pc = (st >= 0 && a > lim) || (st < 0 && a < lim) ? o->t : pc + 1;
                break;
            }
            case P_NEXT: {
                bi_cell *v = bi_var(o->v);
                double lim = bi_var(o->x)->n, st = bi_var(o->y)->n;
                v->n += st;
                pc = (st >= 0 && v->n <= lim) || (st < 0 && v->n >= lim) ? o->t : pc + 1;
                break;
            }
            case P_CALL: {
                bi_cell r = bi_call(o->v, o->arg, o->na);
                if (P->proc[o->v].ty)
                    bas_free(r.s);
                pc++;
                break;
            }
            case P_RET:
                return;
            case P_END:
                bas_finish(0);
            case P_READ:
                for (int i = 0; i < o->na; i++)
                    if (o->types[i] == 's')
                        bi_put(o->arg[i], 1, 0, bas_read_s());
                    else
                        bi_put(o->arg[i], 0, bas_read_n(), 0);
                pc++;
                break;
            case P_RESTORE:
                bas_restore(o->v);
                pc++;
                break;
        }
    }
}

/* ---------------------------------------------------------------- loading and running a program */
static void run_program(const char *path) {
    const char *b = path;
    for (const char *p = path; *p; p++)
        if (*p == '/')
            b = p + 1;
    char t[130];
    int k = 0;
    for (const char *p = "BASIC - "; *p; p++)
        t[k++] = *p;
    for (const char *p = b; *p && k < 128; p++)
        t[k++] = *p;
    t[k] = 0;
    vx_title(t);
    bas_init(1);
    bas_lineno = 0;
    vx_stat_t s;
    if (vx_stat(path, &s) < 0 || s.dir)
        bas_fail("Datei nicht gefunden", "File not found", path);
    if (s.size > (2 << 20))
        bas_fail("Das Programm ist zu gross (max. 2 MB)", "The program is too big (2 MB max)", 0);
    char *src = bas_alloc((size_t)s.size + 2);
    long n = vx_read(path, src, (size_t)s.size);
    if (n < 0)
        bas_fail("Datei nicht lesbar", "File cannot be read", path);
    bf_en = bas_en;
    P = bf_read(src, n);
    G = bas_alloc(sizeof(bi_cell) * (size_t)(P->nglob ? P->nglob : 1));
    GA = bas_alloc(sizeof(basarr *) * (size_t)(P->ngarr ? P->ngarr : 1));
    bas_data((const basdata *)P->data, P->ndata);
    if (bas_resfile[0])
        vx_write(bas_resfile, "RUN\n", 4);
    bi_run(0);
    bas_finish(0);
}

/* ---------------------------------------------------------------- the start page: help, examples, a new program */
#include "basic_help.h"
static void help_page(void) {
    const char *h = bas_en ? help_en : help_de;
    const char *ln[500];
    int n = 0;
    for (const char *p = h; *p && n < 500;) {
        ln[n++] = p;
        while (*p && *p != '\n')
            p++;
        if (*p)
            p++;
    }
    int top = 0;
    r_check_size();
    int w0 = W, h0 = H;
    if (W < 80) /* the help is written for 80 columns */
        vx_sys(23, 12, 80, H < 24 ? 24 : H);
    for (;;) {
        r_check_size();
        r_fgc = 15, r_bgc = 0;
        r_clear();
        int rows = H - 1;
        for (int i = 0; i < rows && top + i < n; i++) {
            const char *p = ln[top + i];
            int head = p[0] >= 'A' && p[0] <= 'Z' && p[1] >= 'A' && p[1] <= 'Z';
            r_fgc = head ? 14 : 15;
            r_cx = 0, r_cy = i;
            while (*p && *p != '\n' && r_cx < W)
                r_cell(r_cx++, r_cy, (unsigned char)*p++);
        }
        r_fgc = 9;
        r_cx = 0, r_cy = H - 1;
        const char *f = TR(" Pfeile, Bild auf/ab: bl\x84""ttern   Esc: schlie\xE1""en", " Arrows, Page Up/Down: scroll   Esc: close");
        while (*f && r_cx < W)
            r_cell(r_cx++, r_cy, (unsigned char)*f++);
        r_show();
        int k = r_waitkey();
        if (k == VK_DOWN)
            top++;
        else if (k == VK_UP)
            top--;
        else if (k == VK_PGDN || k == ' ')
            top += rows - 1;
        else if (k == VK_PGUP)
            top -= rows - 1;
        else if (k == VK_HOME)
            top = 0;
        else if (k == VK_END)
            top = n - rows;
        else if (k == VK_BS || k == 'q' || k == 'Q' || k == VK_ENTER) {
            if (W != w0 || H != h0)
                vx_sys(23, 12, w0, h0);
            r_check_size();
            return;
        }
        if (top > n - rows)
            top = n - rows;
        if (top < 0)
            top = 0;
    }
}
/* an installed BASIC program is this interpreter, marked by the kernel when it installs it */
static volatile const char mark[] = "VXBASIC:BUILTIN";
int main(void) {
    bas_en = vx_english();
    char a[600];
    long q[2] = {(long)a, (long)sizeof a};
    if (vx_sys(30, 1, (long)q, 0) < 0)
        a[0] = 0;
    /* "path" -E result: the arguments as Write and the Console give them */
    char path[300] = "";
    const char *p = a;
    while (*p == ' ')
        p++;
    for (int w = 0; *p && w < 3; w++) {
        char word[300];
        int k = 0, quoted = *p == '"';
        if (quoted)
            p++;
        while (*p && (quoted ? *p != '"' : *p != ' ') && k < 299)
            word[k++] = *p++;
        if (quoted && *p == '"')
            p++;
        word[k] = 0;
        while (*p == ' ')
            p++;
        if (!r_cmp(word, "-E")) {
            k = 0;
            quoted = *p == '"';
            if (quoted)
                p++;
            while (*p && (quoted ? *p != '"' : *p != ' ') && k < 299)
                bas_resfile[k++] = *p++;
            bas_resfile[k] = 0;
            if (quoted && *p == '"')
                p++;
            while (*p == ' ')
                p++;
        } else if (!path[0])
            r_cpy(path, word, (size_t)k + 1);
    }
    if (mark[8] != 'I') /* BASIC itself in the Info window, also while it runs a program;
                           an installed program keeps its own name there */
        vx_sys(23, 19, (long)"BASIC", 0);
    vx_menu("*Info"); /* the Info window of the system: name, version, licence */
    if (!path[0] && mark[8] == 'I') /* installed: its program lies next to it */
        r_cpy(path, "main.bas", 9);
    if (!path[0]) { /* "basic" alone, or BASIC commands in the menu of Write: the help */
        help_page();
        return 0;
    }
    run_program(path);
    return 0;
}
