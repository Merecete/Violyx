/* basic.c: Violyx-BASIC as machine code. cc spiel.bas reads the program with the front end of the
 * interpreter (sdk/examples/basic_front.h), writes the intermediate language of vbe for its steps
 * and the data as assembly; vas then puts it together with the runtime of BASIC (/cc/basic/rt.s,
 * the same basic_rt.h the interpreter has) into a package of its own.
 *
 * How a program looks in machine code:
 *   - the main program is main(); every SUB and FUNCTION a function of its own (bas__p1, ...)
 *     with its parameters as arguments (numbers in d, texts in l)
 *   - global variables are 8 bytes of data each (bas__g...), arrays a pointer (bas__a...);
 *     local ones are slots of the function, which vbe keeps in registers where it can
 *   - a text that comes out of an expression belongs to it or is only borrowed (a variable, a
 *     text of the program); what belongs to it is given back with bas_free after use
 *   - before each step the line goes into bas_lineno, for messages; loops ask bas_tick now and
 *     then, so keys, music and the window go on during long calculations
 * BSD-3-Clause, (c) 2026-2027 Merecete */
#include <setjmp.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "basic.h"

static void *bc_alloc(size_t n) {
    void *p = calloc(1, n ? n : 1);
    if (!p) {
        printf("Zu wenig Speicher / out of memory\n");
        exit(1);
    }
    return p;
}
#define BF_ALLOC(n) bc_alloc(n)
#define BF_FREE(p)  free(p)
static int bc_line;
static char bc_msg[300];
static jmp_buf bc_jb;
static void bf_fail(int line, const char *de, const char *en, const char *x);
#include "../../sdk/examples/basic_front.h"
__attribute__((noreturn)) static void bf_fail_(int line, const char *de, const char *en, const char *x) {
    bc_line = line;
    snprintf(bc_msg, sizeof bc_msg, "%s%s%s", bf_en ? en : de, x ? ": " : "", x ? x : "");
    longjmp(bc_jb, 1);
}
static void bf_fail(int line, const char *de, const char *en, const char *x) {
    bf_fail_(line, de, en, x);
}

/* ---------------------------------------------------------------- writing */
typedef struct {
    char *s;
    size_t n, cap;
} bc_buf;
static bc_buf bc_il, bc_data;
static void bc_put(bc_buf *b, const char *f, ...) {
    va_list ap;
    for (;;) {
        size_t room = b->cap - b->n;
        va_start(ap, f);
        int k = b->cap ? vsnprintf(b->s + b->n, room, f, ap) : -1;
        va_end(ap);
        if (k >= 0 && (size_t)k < room) {
            b->n += (size_t)k;
            return;
        }
        size_t nc = b->cap ? b->cap * 2 : 65536;
        while (k >= 0 && nc < b->n + (size_t)k + 1)
            nc *= 2;
        char *ns = realloc(b->s, nc);
        if (!ns) {
            printf("Zu wenig Speicher / out of memory\n");
            exit(1);
        }
        b->s = ns, b->cap = nc;
    }
}
#define IL(...) bc_put(&bc_il, __VA_ARGS__)

static bprog *bc_p;
static bproc *bc_pr;  /* the procedure being written */
static int bc_pi;
static int bc_t;      /* the next temporary */
static int bc_lab;    /* the next label of its own */
static int bc_used_divz;
static unsigned char *bc_nameused;
typedef struct {
    char r[24]; /* the operand: %t5, $bas__s3, 0 */
    int own;    /* a text that must be given back */
} bc_val;
static bc_val bc_tmp(void) {
    bc_val v;
    snprintf(v.r, sizeof v.r, "%%t%d", bc_t++);
    v.own = 0;
    return v;
}
static const char *bc_name(int n) { /* the name of a variable, for messages of the runtime */
    static char b[24];
    bc_nameused[n] = 1;
    snprintf(b, sizeof b, "$bas__n%d", n);
    return b;
}
/* the place of a scalar: a symbol or a slot (both are addresses for load and store) */
static void bc_place(int r, char *o, size_t n) {
    if (VSC(r) == V_G)
        snprintf(o, n, "$bas__g%d", VIX(r));
    else
        snprintf(o, n, "%%t%d", VIX(r)); /* the locals are the first temporaries */
}
static void bc_arrplace(int r, char *o, size_t n) {
    if (VSC(r) == V_GA)
        snprintf(o, n, "$bas__a%d", VIX(r));
    else
        snprintf(o, n, "%%t%d", bc_pr->nloc + VIX(r));
}
static char bc_res[24]; /* the slot of the value of a FUNCTION */
static bc_val bc_num(bnode *e);
static bc_val bc_str(bnode *e);
static void bc_free(bc_val v) {
    if (v.own)
        IL("\tcall $bas_free(l %s)\n", v.r);
}
/* a borrowed text that later values (which call a FUNCTION of the program) might change: a copy */
static bc_val bc_keep(bnode *e, int later_call) {
    bc_val v = bc_str(e);
    if (!v.own && later_call) {
        bc_val c = bc_tmp();
        IL("\t%s =l call $bas_dup(l %s)\n", c.r, v.r);
        c.own = 1;
        return c;
    }
    return v;
}
static bc_val bc_dconst(double d) {
    union {
        double d;
        unsigned long long u;
    } x;
    x.d = d;
    bc_val a = bc_tmp(), v = bc_tmp();
    IL("\t%s =l copy %llu\n\t%s =d cast %s\n", a.r, x.u, v.r, a.r);
    return v;
}
static void bc_setline(int line) {
    IL("\tstorew %d, $bas_lineno\n", line);
}
static int bc_curline;
static bc_val bc_elem(bnode *e, int write) {
    bc_val i = bc_num(e->a), j = e->b ? bc_num(e->b) : bc_dconst(0), p = bc_tmp();
    char ap[24];
    bc_arrplace(e->v, ap, sizeof ap);
    IL("\t%s =l call $bas_elem(l %s, d %s, d %s, w %d, w %d, w %d, l %s)\n", p.r, ap, i.r, j.r, e->b != 0,
       write, e->ty, bc_name(e->op));
    return p;
}
/* a value as a truth: 0 or 1 in a w */
static bc_val bc_truth(bnode *e) {
    bc_val r = bc_tmp();
    if (e->ty) {
        bc_val s = bc_str(e);
        IL("\t%s =w call $bas_strue(l %s)\n", r.r, s.r);
        bc_free(s);
    } else {
        bc_val n = bc_num(e), z = bc_dconst(0);
        IL("\t%s =w cned %s, %s\n", r.r, n.r, z.r);
    }
    return r;
}
static bc_val bc_wtod(bc_val w) {
    bc_val r = bc_tmp();
    IL("\t%s =d swtof %s\n", r.r, w.r);
    return r;
}
/* the values of a function or command of the runtime, in its call */
static void bc_args(const char *types, bnode **arg, int na, char *out, size_t on, bc_val *owned, int *nown) {
    out[0] = 0;
    *nown = 0;
    for (int i = 0; i < na; i++) {
        int later = 0;
        for (int j = i + 1; j < na; j++)
            later |= arg[j]->call;
        char t = types[i], one[64];
        if (t == 'n') {
            bc_val v = bc_num(arg[i]);
            snprintf(one, sizeof one, "d %s", v.r);
        } else if (t == 'o' || t == 'O')
            snprintf(one, sizeof one, "w %d", (int)arg[i]->n);
        else {
            bc_val v = bc_keep(arg[i], later);
            if (v.own)
                owned[(*nown)++] = v;
            snprintf(one, sizeof one, "l %s", v.r);
        }
        size_t k = strlen(out);
        snprintf(out + k, on - k, "%s%s", i ? ", " : "", one);
    }
}
/* the values of a call of the program's own procedure: numbers, and texts that belong to it */
static void bc_callargs(bnode **arg, int na, char *out, size_t on) {
    out[0] = 0;
    for (int i = 0; i < na; i++) {
        char one[48];
        if (arg[i]->ty) {
            bc_val v = bc_str(arg[i]);
            if (!v.own) {
                bc_val c = bc_tmp();
                IL("\t%s =l call $bas_dup(l %s)\n", c.r, v.r);
                v = c;
            }
            snprintf(one, sizeof one, "l %s", v.r);
        } else {
            bc_val v = bc_num(arg[i]);
            snprintf(one, sizeof one, "d %s", v.r);
        }
        size_t k = strlen(out);
        snprintf(out + k, on - k, "%s%s", i ? ", " : "", one);
    }
}
static bc_val bc_usercall(bnode **arg, int na, int pi) {
    char a[2048];
    bc_callargs(arg, na, a, sizeof a);
    bproc *pr = &bc_p->proc[pi];
    bc_val r = bc_tmp();
    if (pr->func)
        IL("\t%s =%c call $bas__p%d(%s)\n", r.r, pr->ty ? 'l' : 'd', pi, a);
    else
        IL("\tcall $bas__p%d(%s)\n", pi, a);
    bc_setline(bc_curline); /* the procedure set its own lines */
    r.own = pr->ty;
    return r;
}
static bc_val bc_num(bnode *e) {
    bc_val r;
    char pl[24];
    switch (e->k) {
        case N_NUM:
            return bc_dconst(e->n);
        case N_VAR:
            bc_place(e->v, pl, sizeof pl);
            r = bc_tmp();
            IL("\t%s =d loadd %s\n", r.r, pl);
            return r;
        case N_ELEM: {
            bc_val p = bc_elem(e, 0);
            r = bc_tmp();
            IL("\t%s =d loadd %s\n", r.r, p.r);
            return r;
        }
        case N_NEG: {
            bc_val a = bc_num(e->a);
            r = bc_tmp();
            IL("\t%s =d neg %s\n", r.r, a.r);
            return r;
        }
        case N_NOT: {
            bc_val t = bc_truth(e->a), w = bc_tmp();
            IL("\t%s =w ceqw %s, 0\n", w.r, t.r);
            return bc_wtod(w);
        }
        case N_AND:
        case N_OR:
        case N_XOR: { /* both sides are worked out, as in other BASICs */
            bc_val a = bc_truth(e->a), b = bc_truth(e->b), w = bc_tmp();
            IL("\t%s =w %s %s, %s\n", w.r, e->k == N_AND ? "and" : e->k == N_OR ? "or" : "xor", a.r, b.r);
            return bc_wtod(w);
        }
        case N_ARITH: {
            bc_val a = bc_num(e->a), b = bc_num(e->b);
            r = bc_tmp();
            switch (e->op) {
                case '+': IL("\t%s =d add %s, %s\n", r.r, a.r, b.r); break;
                case '-': IL("\t%s =d sub %s, %s\n", r.r, a.r, b.r); break;
                case '*': IL("\t%s =d mul %s, %s\n", r.r, a.r, b.r); break;
                case '/': {
                    bc_val z = bc_dconst(0), c = bc_tmp();
                    int l = bc_lab++;
                    IL("\t%s =w ceqd %s, %s\n\tjnz %s, @divz, @k%d\n@k%d\n", c.r, b.r, z.r, c.r, l, l);
                    IL("\t%s =d div %s, %s\n", r.r, a.r, b.r);
                    bc_used_divz = 1;
                    break;
                }
                case '\\': IL("\t%s =d call $bas_idiv(d %s, d %s)\n", r.r, a.r, b.r); break;
                case 'm': IL("\t%s =d call $bas_mod(d %s, d %s)\n", r.r, a.r, b.r); break;
                default: IL("\t%s =d call $bas_pow(d %s, d %s)\n", r.r, a.r, b.r); break;
            }
            return r;
        }
        case N_CMP: {
            static const struct {
                int op;
                const char *d, *w;
            } c[] = {{'=', "ceqd", "ceqw"}, {'<', "cltd", "csltw"}, {'>', "cgtd", "csgtw"},
                     {O_LE, "cled", "cslew"}, {O_GE, "cged", "csgew"}, {O_NE, "cned", "cnew"}};
            int k = 0;
            while (c[k].op != e->op)
                k++;
            bc_val w = bc_tmp();
            if (e->a->ty) {
                bc_val a = bc_keep(e->a, e->b->call), b = bc_str(e->b), d = bc_tmp();
                IL("\t%s =w call $bas_cmp(l %s, l %s)\n", d.r, a.r, b.r);
                bc_free(a);
                bc_free(b);
                IL("\t%s =w %s %s, 0\n", w.r, c[k].w, d.r);
            } else {
                bc_val a = bc_num(e->a), b = bc_num(e->b);
                IL("\t%s =w %s %s, %s\n", w.r, c[k].d, a.r, b.r);
            }
            return bc_wtod(w);
        }
        case N_FN: {
            char a[1024];
            bc_val own[8];
            int no;
            bc_args(bf_fns[e->op].args, e->arg, e->na, a, sizeof a, own, &no);
            r = bc_tmp();
            IL("\t%s =d call $%s(%s)\n", r.r, bf_fns[e->op].rt, a);
            for (int i = 0; i < no; i++)
                bc_free(own[i]);
            return r;
        }
        case N_CALL:
            return bc_usercall(e->arg, e->na, e->v);
    }
    return bc_dconst(0);
}
static bc_val bc_str(bnode *e) {
    bc_val r;
    char pl[24];
    switch (e->k) {
        case N_STR:
            snprintf(r.r, sizeof r.r, "$bas__s%d", e->v);
            r.own = 0;
            return r;
        case N_NULL:
            strcpy(r.r, "0");
            r.own = 0;
            return r;
        case N_VAR:
            bc_place(e->v, pl, sizeof pl);
            r = bc_tmp();
            IL("\t%s =l loadl %s\n", r.r, pl);
            return r;
        case N_ELEM: {
            bc_val p = bc_elem(e, 0);
            r = bc_tmp();
            IL("\t%s =l loadl %s\n", r.r, p.r);
            return r;
        }
        case N_CAT: {
            bc_val a = bc_keep(e->a, e->b->call), b = bc_str(e->b);
            r = bc_tmp();
            IL("\t%s =l call $bas_cat(l %s, l %s)\n", r.r, a.r, b.r);
            bc_free(a);
            bc_free(b);
            r.own = 1;
            return r;
        }
        case N_FN: {
            char a[1024];
            bc_val own[8];
            int no;
            bc_args(bf_fns[e->op].args, e->arg, e->na, a, sizeof a, own, &no);
            r = bc_tmp();
            IL("\t%s =l call $%s(%s)\n", r.r, bf_fns[e->op].rt, a);
            for (int i = 0; i < no; i++)
                bc_free(own[i]);
            r.own = 1;
            return r;
        }
        case N_CALL:
            return bc_usercall(e->arg, e->na, e->v);
        case N_TOSTR:
        case N_TOCHR: {
            bc_val n = bc_num(e->a);
            r = bc_tmp();
            IL("\t%s =l call $%s(d %s)\n", r.r, e->k == N_TOSTR ? "bas_str" : "bas_f_chr", n.r);
            r.own = 1;
            return r;
        }
    }
    strcpy(r.r, "0");
    r.own = 0;
    return r;
}
/* a value into a place (a variable, a slot or an element's address); a text gets its own copy */
static void bc_storeto(const char *addr, int text, bc_val v) {
    if (!text) {
        IL("\tstored %s, %s\n", v.r, addr);
        return;
    }
    if (!v.own) {
        bc_val c = bc_tmp();
        IL("\t%s =l call $bas_dup(l %s)\n", c.r, v.r);
        v = c;
    }
    bc_val old = bc_tmp();
    IL("\t%s =l loadl %s\n\tcall $bas_free(l %s)\n\tstorel %s, %s\n", old.r, addr, old.r, v.r, addr);
}
/* into a variable or an element: the index first, then the value, then the place */
static void bc_assign(bnode *dst, bc_val (*value)(void *), void *ctx) {
    if (dst->k == N_VAR) {
        char pl[24];
        bc_place(dst->v, pl, sizeof pl);
        bc_storeto(pl, dst->ty, value(ctx));
        return;
    }
    bc_val i = bc_num(dst->a), j = dst->b ? bc_num(dst->b) : bc_dconst(0);
    bc_val v = value(ctx), p = bc_tmp();
    char ap[24];
    bc_arrplace(dst->v, ap, sizeof ap);
    IL("\t%s =l call $bas_elem(l %s, d %s, d %s, w %d, w 1, w %d, l %s)\n", p.r, ap, i.r, j.r, dst->b != 0,
       dst->ty, bc_name(dst->op));
    bc_storeto(p.r, dst->ty, v);
}
static bc_val bc_vexpr(void *ctx) {
    bnode *e = ctx;
    return e->ty ? bc_str(e) : bc_num(e);
}
typedef struct {
    int text, i;
    const char *fs, *fn; /* the runtime's function for a text and for a number */
} bc_getter;
static bc_val bc_vget(void *ctx) {
    bc_getter *g = ctx;
    bc_val v = bc_tmp();
    if (g->i >= 0)
        IL("\t%s =%c call $%s(w %d)\n", v.r, g->text ? 'l' : 'd', g->text ? g->fs : g->fn, g->i);
    else
        IL("\t%s =%c call $%s()\n", v.r, g->text ? 'l' : 'd', g->text ? g->fs : g->fn);
    v.own = g->text;
    return v;
}
/* loops: now and then keys, music and the window */
static void bc_tick(void) {
    int l = bc_lab++;
    bc_val c = bc_tmp(), d = bc_tmp(), m = bc_tmp();
    IL("\t%s =w loadw $bas__tick\n\t%s =w add %s, 1\n\tstorew %s, $bas__tick\n", c.r, d.r, c.r, d.r);
    IL("\t%s =w and %s, 4095\n\tjnz %s, @k%d, @tk%d\n@tk%d\n\tcall $bas_tick()\n@k%d\n", m.r, d.r, m.r, l, l, l, l);
}
static void bc_op(bop *o, int pc) {
    IL("@o%d\n", pc);
    if (o->k != P_NOP && o->k != P_JMP && o->k != P_RET) {
        bc_curline = o->line;
        bc_setline(o->line);
    }
    switch (o->k) {
        case P_NOP:
            break;
        case P_JMP:
            if (o->t <= pc)
                bc_tick();
            IL("\tjmp @o%d\n", o->t);
            return;
        case P_JF:
        case P_JT: {
            if (o->t <= pc)
                bc_tick();
            bc_val c = bc_truth(o->a);
            if (o->k == P_JF)
                IL("\tjnz %s, @o%d, @o%d\n", c.r, pc + 1, o->t);
            else
                IL("\tjnz %s, @o%d, @o%d\n", c.r, o->t, pc + 1);
            return;
        }
        case P_LET:
            bc_assign(o->a, bc_vexpr, o->b);
            break;
        case P_FRES:
            bc_storeto(bc_res, bc_pr->ty, bc_vexpr(o->b));
            break;
        case P_PRINT:
            for (int i = 0; i < o->na; i++) {
                bnode *e = o->arg[i];
                if (e->k == N_SEP) {
                    if (e->op == ',')
                        IL("\tcall $bas_print_tab()\n");
                    continue;
                }
                if (e->ty) {
                    bc_val s = bc_str(e);
                    IL("\tcall $bas_print_s(l %s)\n", s.r);
                    bc_free(s);
                } else {
                    bc_val n = bc_num(e);
                    IL("\tcall $bas_print_n(d %s)\n", n.r);
                }
            }
            if (o->x)
                IL("\tcall $bas_print_nl()\n");
            IL("\tcall $bas_print_end()\n");
            break;
        case P_INPUT: {
            int tl = bf_lit(o->types, bf_slen(o->types)); /* the types as a text of the program */
            if (o->v >= 0)
                IL("\tcall $bas_input(l $bas__s%d, w %d, l $bas__s%d)\n", o->v, o->x, tl);
            else
                IL("\tcall $bas_input(l 0, w 0, l $bas__s%d)\n", tl);
            for (int i = 0; i < o->na; i++) {
                bc_getter g = {o->types[i] == 's', i, "bas_input_s", "bas_input_n"};
                bc_assign(o->arg[i], bc_vget, &g);
            }
            break;
        }
        case P_CMD: {
            char a[1024];
            bc_val own[8];
            int no;
            bc_args(bf_cmds[o->v].args, o->arg, o->na, a, sizeof a, own, &no);
            IL("\tcall $%s(%s)\n", bf_cmds[o->v].rt, a);
            for (int i = 0; i < no; i++)
                bc_free(own[i]);
            break;
        }
        case P_DIM: {
            bc_val a = bc_num(o->b), b = bc_num(o->c);
            char ap[24];
            bc_arrplace(o->v, ap, sizeof ap);
            IL("\tcall $bas_dim(l %s, d %s, d %s, w %d, l %s)\n", ap, a.r, b.r, bf_isstr(o->x), bc_name(o->x));
            break;
        }
        case P_FOR:
        case P_NEXT: {
            char pv[24], px[24], py[24];
            bc_place(o->v, pv, sizeof pv);
            bc_place(o->x, px, sizeof px);
            bc_place(o->y, py, sizeof py);
            bc_val v, lim, st;
            int on = o->k == P_FOR ? o->t : pc + 1, off = o->k == P_FOR ? pc + 1 : o->t;
            if (o->k == P_FOR) { /* start, limit, step, in this order */
                v = bc_num(o->a);
                lim = bc_num(o->b);
                st = bc_num(o->c);
                IL("\tstored %s, %s\n\tstored %s, %s\n\tstored %s, %s\n", v.r, pv, lim.r, px, st.r, py);
            } else {
                bc_tick();
                bc_val old = bc_tmp();
                st = bc_tmp();
                lim = bc_tmp();
                v = bc_tmp();
                IL("\t%s =d loadd %s\n\t%s =d loadd %s\n\t%s =d add %s, %s\n\tstored %s, %s\n", old.r, pv, st.r, py,
                   v.r, old.r, st.r, v.r, pv);
                IL("\t%s =d loadd %s\n", lim.r, px);
            }
            /* FOR: past the end already -> after the NEXT; NEXT: still inside -> back */
            bc_val z = bc_dconst(0), neg = bc_tmp(), c1 = bc_tmp(), c2 = bc_tmp();
            int l = bc_lab++;
            IL("\t%s =w cltd %s, %s\n\tjnz %s, @fn%d, @fp%d\n", neg.r, st.r, z.r, neg.r, l, l);
            if (o->k == P_FOR) {
                IL("@fp%d\n\t%s =w cgtd %s, %s\n\tjnz %s, @o%d, @o%d\n", l, c1.r, v.r, lim.r, c1.r, on, off);
                IL("@fn%d\n\t%s =w cltd %s, %s\n\tjnz %s, @o%d, @o%d\n", l, c2.r, v.r, lim.r, c2.r, on, off);
            } else {
                IL("@fp%d\n\t%s =w cled %s, %s\n\tjnz %s, @o%d, @o%d\n", l, c1.r, v.r, lim.r, c1.r, off, on);
                IL("@fn%d\n\t%s =w cged %s, %s\n\tjnz %s, @o%d, @o%d\n", l, c2.r, v.r, lim.r, c2.r, off, on);
            }
            return;
        }
        case P_CALL: {
            bc_val r = bc_usercall(o->arg, o->na, o->v);
            bc_free(r);
            break;
        }
        case P_RET:
            IL("\tjmp @ret\n");
            return;
        case P_END:
            IL("\tcall $bas_finish(w 0)\n\thlt\n");
            return;
        case P_READ:
            for (int i = 0; i < o->na; i++) {
                bc_getter g = {o->types[i] == 's', -1, "bas_read_s", "bas_read_n"};
                bc_assign(o->arg[i], bc_vget, &g);
            }
            break;
        case P_RESTORE:
            IL("\tcall $bas_restore(w %d)\n", o->v);
            break;
    }
    IL("\tjmp @o%d\n", pc + 1);
}
static void bc_proc(int pi, const char *entry) {
    bproc *pr = &bc_p->proc[pi];
    bc_pr = pr, bc_pi = pi, bc_used_divz = 0;
    int nl = pr->nloc, na = pr->nlarr;
    bc_t = nl + na + 1; /* locals, local arrays, the value, then the temporaries */
    snprintf(bc_res, sizeof bc_res, "%%t%d", nl + na);
    if (!pi)
        IL("export function w $%s() {\n@start\n", entry);
    else {
        IL("function %s$bas__p%d(", pr->func ? (pr->ty ? "l " : "d ") : "", pi);
        for (int i = 0; i < pr->np; i++)
            IL("%s%c %%p%d", i ? ", " : "", pr->locty[i] ? 'l' : 'd', i);
        IL(") {\n@start\n");
    }
    /* the local variables: slots, at first 0 (a text 0 is ""), the parameters in theirs */
    for (int i = 0; i < nl; i++) {
        IL("\t%%t%d =l alloc8 8\n", i);
        if (i < pr->np)
            IL("\tstore%c %%p%d, %%t%d\n", pr->locty[i] ? 'l' : 'd', i, i);
        else
            IL("\tstorel 0, %%t%d\n", i);
    }
    for (int i = 0; i < na; i++)
        IL("\t%%t%d =l alloc8 8\n\tstorel 0, %%t%d\n", nl + i, nl + i);
    if (pi) {
        IL("\t%s =l alloc8 8\n\tstorel 0, %s\n", bc_res, bc_res);
        IL("\tcall $bas_enter()\n");
    } else {
        IL("\tcall $bas_init(w 0)\n");
        IL("\tcall $bas_data(l $bas__data, w %d)\n", bc_p->ndata);
    }
    IL("\tjmp @o0\n");
    for (int i = 0; i < pr->nops; i++)
        bc_op(&pr->ops[i], i);
    IL("@o%d\n", pr->nops); /* never reached: every procedure ends with RET or END */
    IL("\tjmp @ret\n@ret\n");
    if (pi) { /* the texts and arrays of the procedure go; the value back */
        for (int i = 0; i < pr->nloc; i++)
            if (pr->locty[i]) {
                bc_val s = bc_tmp();
                IL("\t%s =l loadl %%t%d\n\tcall $bas_free(l %s)\n", s.r, i, s.r);
            }
        for (int i = 0; i < pr->nlarr; i++)
            IL("\tcall $bas_arrfree(l %%t%d)\n", nl + i);
        IL("\tcall $bas_leave()\n");
        if (pr->func) {
            bc_val r = bc_tmp();
            IL("\t%s =%c load%c %s\n", r.r, pr->ty ? 'l' : 'd', pr->ty ? 'l' : 'd', bc_res);
            if (pr->ty) { /* "" rather than nothing, as the caller gives it back */
                bc_val n = bc_tmp(), z = bc_tmp();
                int l = bc_lab++;
                IL("\t%s =w ceql %s, 0\n\tjnz %s, @e%d, @k%d\n@e%d\n", z.r, r.r, z.r, l, l, l);
                IL("\t%s =l call $bas_dup(l 0)\n\tret %s\n@k%d\n", n.r, n.r, l);
            }
            IL("\tret %s\n", r.r);
        } else
            IL("\tret\n");
    } else
        IL("\tcall $bas_finish(w 0)\n\thlt\n");
    if (bc_used_divz)
        IL("@divz\n\tcall $bas_divzero()\n\thlt\n");
    IL("}\n");
}
/* bytes of a text as assembly */
static void bc_bytes(const char *s, int n) {
    bc_put(&bc_data, "\t.byte ");
    for (int i = 0; i < n; i++)
        bc_put(&bc_data, "%d,", (unsigned char)s[i]);
    bc_put(&bc_data, "0\n");
}
/* the whole program: the IL into bc_il, the data into bc_data. 0, or the line of an error
   (*msg then says what it is) */
static int bc_program(char *src, long n, int english, const char *entry, bprog **out, const char **msg) {
    bf_en = english;
    if (setjmp(bc_jb)) {
        *msg = bc_msg;
        return bc_line ? bc_line : 1;
    }
    bc_p = bf_read(src, n);
    *out = bc_p;
    bc_nameused = bc_alloc((size_t)bc_p->nnames + 1);
    for (int pi = 0; pi < bc_p->nproc; pi++)
        bc_proc(pi, entry);
    /* the data: texts, variables, names, DATA */
    bc_put(&bc_data, ".section .rodata\n");
    for (int i = 0; i < bf_nlit; i++) {
        bc_put(&bc_data, ".balign 1\nbas__s%d:\n", i);
        bc_bytes(bf_lits[i], bf_slen(bf_lits[i]));
    }
    for (int i = 0; i < bc_p->nnames; i++)
        if (bc_nameused[i]) {
            bc_put(&bc_data, "bas__n%d:\n", i);
            bc_bytes(bc_p->names[i], bf_slen(bc_p->names[i]));
        }
    for (int i = 0; i < bc_p->ndata; i++) {
        bc_put(&bc_data, "bas__d%d:\n", i);
        bc_bytes(bc_p->data[i].s, bf_slen(bc_p->data[i].s));
    }
    bc_put(&bc_data, ".balign 8\nbas__data:\n");
    for (int i = 0; i < bc_p->ndata; i++) {
        union {
            double d;
            unsigned long long u;
        } x;
        x.d = bc_p->data[i].n;
        bc_put(&bc_data, "\t.quad bas__d%d\n\t.quad %llu\n\t.long %d, 0\n", i, x.u, bc_p->data[i].isnum);
    }
    bc_put(&bc_data, "\t.quad 0\n");
    for (int i = 0; i < bc_p->nglob; i++)
        bc_put(&bc_data, ".comm bas__g%d, 8, 8\n", i);
    for (int i = 0; i < bc_p->ngarr; i++)
        bc_put(&bc_data, ".comm bas__a%d, 8, 8\n", i);
    bc_put(&bc_data, ".comm bas__tick, 4, 4\n");
    return 0;
}
void vbe_compile_mem(char *il, size_t len, FILE *out);
int bas_compile(char *src, long n, int english, char **out, const char **msg, bas_info *info) {
    bprog *p;
    int e = bc_program(src, n, english, "main", &p, msg);
    if (e)
        return e;
    size_t an = 0;
    FILE *m = open_memstream(out, &an);
    vbe_compile_mem(bc_il.s, bc_il.n, m);
    fwrite(bc_data.s, 1, bc_data.n, m);
    fclose(m);
    info->cols = p->cols, info->rows = p->rows, info->title = p->title, info->icon = p->icon;
    info->version = p->version, info->author = p->author;
    info->net = strstr(*out, "bas_f_get") || strstr(*out, "bas_f_post");
    return 0;
}
