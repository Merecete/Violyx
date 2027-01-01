/* gen.c: the tree into the intermediate language of vbe (temporaries, blocks, one instruction a line,
 * in the form QBE made known), and the data of the program as assembly.
 * Every local variable gets a slot (alloc); the backend keeps in registers what it can.
 * BSD-3-Clause, (c) 2026-2027 Merecete */
#include "fe.h"

static Buf *il, *dat, tys;
static int ntmp, nlbl;
static int ended; /* the last instruction jumped: the next one needs a block of its own */
static Var *fn;

/* ---------- values ---------- */
enum { V_NONE, V_TMP, V_CON, V_SYM };
typedef struct {
    int kind;
    i64 v;
    char *s;
} Val;

static Val vtmp(int t) {
    Val x = {V_TMP, t, NULL};
    return x;
}
static Val vcon(i64 c) {
    Val x = {V_CON, c, NULL};
    return x;
}
static Val vsym(char *s) {
    Val x = {V_SYM, 0, s};
    return x;
}
static Val vnone(void) {
    Val x = {V_NONE, 0, NULL};
    return x;
}
static char vb[8][64];
static int vbi;
static char *pv(Val v) {
    char *b = vb[vbi++ & 7];
    switch (v.kind) {
    case V_TMP: snprintf(b, 64, "%%t%lld", (long long)v.v); break;
    case V_CON: snprintf(b, 64, "%lld", (long long)v.v); break;
    case V_SYM: snprintf(b, 64, "$%.60s", v.s); break;
    default: snprintf(b, 64, "0");
    }
    return b;
}
static int newtmp(void) {
    return ++ntmp;
}

/* an instruction */
static void I(const char *fmt, ...) {
    if (ended) {
        buf_printf(il, "@L%d\n", ++nlbl);
        ended = 0;
    }
    buf_putc(il, '\t');
    char tmp[512];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(tmp, sizeof tmp, fmt, ap);
    va_end(ap);
    if (n >= (int)sizeof tmp) {
        char *d = malloc(n + 1);
        va_start(ap, fmt);
        vsnprintf(d, n + 1, fmt, ap);
        va_end(ap);
        buf_put(il, d, n);
        free(d);
    } else
        buf_put(il, tmp, n);
    buf_putc(il, '\n');
}
static int newlabel(void) {
    return ++nlbl;
}
static void label(int l) {
    buf_printf(il, "@L%d\n", l);
    ended = 0;
}
static void jmp(int l) {
    I("jmp @L%d", l);
    ended = 1;
}
static void jnz(Val v, int yes, int no) {
    I("jnz %s, @L%d, @L%d", pv(v), yes, no);
    ended = 1;
}

/* ---------- types ---------- */
static char cls(Type *t) {
    switch (t->kind) {
    case TY_BOOL: case TY_CHAR: case TY_SHORT: case TY_INT: case TY_ENUM:
        return 'w';
    case TY_FLOAT:
        return 's';
    case TY_DOUBLE:
        return 'd';
    }
    return 'l';
}

/* only floats in the bytes [lo, hi) of the type? */
static int flo(Type *t, int lo, int hi, int off) {
    if (is_agg(t)) {
        for (Member *m = t->mem; m; m = m->next)
            if (!flo(m->ty, lo, hi, off + m->offset))
                return 0;
        return 1;
    }
    if (t->kind == TY_ARRAY) {
        for (int i = 0; i < t->len; i++)
            if (!flo(t->base, lo, hi, off + t->base->size * i))
                return 0;
        return 1;
    }
    return off < lo || hi <= off || is_flonum(t);
}

static Type **aggs;
static int naggs, caggs;
int fe_aggid(Type *t) {
    Type *r = t->origin ? t->origin : t;
    for (int i = 0; i < naggs; i++)
        if (aggs[i] == r || aggs[i]->size == r->size && aggs[i]->align == r->align && r->size > 16)
            return i;
    if (naggs == caggs) {
        caggs = caggs ? caggs * 2 : 32;
        aggs = realloc(aggs, sizeof(Type *) * caggs);
    }
    aggs[naggs] = r;
    int al = r->align < 1 ? 1 : r->align;
    buf_printf(&tys, "type :a%d = align %d {", naggs, al);
    if (r->size > 16 || r->size == 0) {
        buf_printf(&tys, " b %d }\n", r->size ? r->size : 1);
    } else {
        for (int lo = 0; lo < r->size; lo += 8) {
            int n = r->size - lo < 8 ? r->size - lo : 8;
            if (lo)
                buf_putc(&tys, ',');
            if (flo(r, lo, lo + 8, 0) && (n == 4 || n == 8))
                buf_puts(&tys, n == 4 ? " s" : " d");
            else if (n == 8)
                buf_puts(&tys, " l");
            else if (n == 4)
                buf_puts(&tys, " w");
            else
                buf_printf(&tys, " b %d", n);
        }
        buf_puts(&tys, " }\n");
    }
    return naggs++;
}
static char abibuf[4][16];
static int abin;
static char *abity(Type *t) {
    char *b = abibuf[abin++ & 3];
    switch (t->kind) {
    case TY_BOOL: return "ub";
    case TY_CHAR: return t->uns ? "ub" : "sb";
    case TY_SHORT: return t->uns ? "uh" : "sh";
    case TY_STRUCT:
    case TY_UNION:
        snprintf(b, 16, ":a%d", fe_aggid(t));
        return b;
    }
    b[0] = cls(t);
    b[1] = 0;
    return b;
}

/* a value of a small type made full: the upper bits of w from the lower ones */
static Val extend(Val v, Type *t) {
    const char *op = NULL;
    switch (t->kind) {
    case TY_BOOL: op = "extub"; break;
    case TY_CHAR: op = t->uns ? "extub" : "extsb"; break;
    case TY_SHORT: op = t->uns ? "extuh" : "extsh"; break;
    }
    if (!op)
        return v;
    int r = newtmp();
    I("%%t%d =w %s %s", r, op, pv(v));
    return vtmp(r);
}

static const char *loadop(Type *t) {
    switch (t->kind) {
    case TY_BOOL: return "loadub";
    case TY_CHAR: return t->uns ? "loadub" : "loadsb";
    case TY_SHORT: return t->uns ? "loaduh" : "loadsh";
    case TY_INT: case TY_ENUM: return "loadw";
    case TY_FLOAT: return "loads";
    case TY_DOUBLE: return "loadd";
    }
    return "loadl";
}
static const char *storeop(Type *t) {
    switch (t->kind) {
    case TY_BOOL: case TY_CHAR: return "storeb";
    case TY_SHORT: return "storeh";
    case TY_INT: case TY_ENUM: return "storew";
    case TY_FLOAT: return "stores";
    case TY_DOUBLE: return "stored";
    }
    return "storel";
}
static Val load(Val a, Type *t) {
    if (is_agg(t) || t->kind == TY_ARRAY || t->kind == TY_FUNC)
        return a; /* an aggregate is its address */
    int r = newtmp();
    I("%%t%d =%c %s %s", r, cls(t), loadop(t), pv(a));
    return vtmp(r);
}
static void store(Val v, Val a, Type *t) {
    if (is_agg(t) || t->kind == TY_ARRAY) {
        I("blit %s, %s, %d", pv(v), pv(a), t->size);
        return;
    }
    I("%s %s, %s", storeop(t), pv(v), pv(a));
}
static Val binop(const char *op, char k, Val a, Val b) {
    int r = newtmp();
    I("%%t%d =%c %s %s, %s", r, k, op, pv(a), pv(b));
    return vtmp(r);
}
static Val copyv(char k, Val a) {
    int r = newtmp();
    I("%%t%d =%c copy %s", r, k, pv(a));
    return vtmp(r);
}
/* a float constant: its bits, then as a float */
static Val fcon(double d, Type *t) {
    int r = newtmp();
    if (t->kind == TY_FLOAT) {
        float f = (float)d;
        uint32_t u;
        memcpy(&u, &f, 4);
        int x = newtmp();
        I("%%t%d =w copy %lld", x, (long long)u);
        I("%%t%d =s cast %%t%d", r, x);
    } else {
        u64 u;
        memcpy(&u, &d, 8);
        int x = newtmp();
        I("%%t%d =l copy %lld", x, (long long)u);
        I("%%t%d =d cast %%t%d", r, x);
    }
    return vtmp(r);
}

/* ---------- conversions ---------- */
static Val to_bool(Val v, Type *from) {
    int r = newtmp();
    if (is_flonum(from)) {
        Val z = fcon(0, from);
        I("%%t%d =w cne%c %s, %s", r, cls(from), pv(v), pv(z));
    } else
        I("%%t%d =w cne%c %s, 0", r, cls(from), pv(v));
    return vtmp(r);
}
static Val convert(Val v, Type *from, Type *to) {
    if (to->kind == TY_VOID)
        return v;
    if (to->kind == TY_BOOL)
        return from->kind == TY_BOOL ? v : to_bool(v, from);
    if (is_agg(to) || to->kind == TY_ARRAY)
        return v;
    if (from->kind == TY_ARRAY || from->kind == TY_FUNC)
        from = ty_ulong;
    char fk = cls(from), tk = cls(to);
    if (is_flonum(from) && is_flonum(to)) {
        if (fk == tk)
            return v;
        int r = newtmp();
        I("%%t%d =%c %s %s", r, tk, fk == 's' ? "exts" : "truncd", pv(v));
        return vtmp(r);
    }
    if (is_flonum(from)) {
        int r = newtmp();
        const char *op;
        if (to->uns && to->size >= 4)
            op = fk == 's' ? "stoui" : "dtoui";
        else
            op = fk == 's' ? "stosi" : "dtosi";
        I("%%t%d =%c %s %s", r, tk, op, pv(v));
        return extend(vtmp(r), to);
    }
    if (is_flonum(to)) {
        int r = newtmp();
        const char *op;
        if (fk == 'w')
            op = from->uns && from->size == 4 ? "uwtof" : "swtof";
        else
            op = from->uns ? "ultof" : "sltof";
        I("%%t%d =%c %s %s", r, tk, op, pv(v));
        return vtmp(r);
    }
    /* integers and pointers */
    if (fk == 'w' && tk == 'l') {
        int r = newtmp();
        I("%%t%d =l %s %s", r, from->uns ? "extuw" : "extsw", pv(v));
        return vtmp(r);
    }
    if (fk == 'l' && tk == 'w') {
        Val w = copyv('w', v);
        return extend(w, to);
    }
    if (to->size < 4) {
        /* a small type: the value as it fits, unless it fits already */
        int fits = from->size < to->size ? (from->uns || !to->uns)
                                         : from->size == to->size && from->uns == to->uns;
        if (from->kind == TY_BOOL)
            fits = 1;
        if (!fits)
            return extend(v, to);
    }
    return v;
}

/* ---------- expressions ---------- */
static Val gen(Node *n);
static Val addr(Node *n);
static void gen_stmt(Node *n);
static void cond_jump(Node *n, int yes, int no);

static int is_volatile_var(Var *v);

static Val var_addr(Var *v) {
    if (!v->local)
        return vsym(v->asmname);
    if (v->vlaptr) {
        int r = newtmp();
        I("%%t%d =l loadl %%t%d", r, v->vlaptr->slot);
        return vtmp(r);
    }
    return vtmp(v->slot);
}

static Val addr(Node *n) {
    switch (n->kind) {
    case N_VAR:
        return var_addr(n->var);
    case N_DEREF:
        return gen(n->l);
    case N_MEMBER: {
        Val b = is_agg(n->l->ty) ? gen(n->l) : addr(n->l);
        if (n->ival == 0)
            return b;
        return binop("add", 'l', b, vcon(n->ival));
    }
    case N_COMMA:
        gen(n->l);
        return addr(n->r);
    case N_CALL:
    case N_COND:
    case N_STMTEXPR:
    case N_ASSIGN:
    case N_VAARG:
        if (is_agg(n->ty))
            return gen(n);
        break;
    }
    fe_error(n->tok, TR("kein L-Wert", "not an lvalue"));
    return vnone();
}

/* a bit field: read, write */
static Val bit_read(Val a, Member *m, Type *t) {
    Type *ut = m->ty;
    char k = ut->size == 8 ? 'l' : 'w';
    int r = newtmp();
    const char *ld = ut->size == 8 ? "loadl" : ut->size == 4 ? "loadw" : ut->size == 2 ? "loaduh" : "loadub";
    I("%%t%d =%c %s %s", r, k, ld, pv(a));
    Val v = vtmp(r);
    int bits = k == 'l' ? 64 : 32;
    int up = bits - m->bitoff - m->bitw;
    if (up > 0)
        v = binop("shl", k, v, vcon(up));
    if (bits - m->bitw > 0)
        v = binop(ut->uns || ut->kind == TY_BOOL ? "shr" : "sar", k, v, vcon(bits - m->bitw));
    (void)t;
    return v;
}
static void bit_write(Val a, Member *m, Val v) {
    Type *ut = m->ty;
    char k = ut->size == 8 ? 'l' : 'w';
    int r = newtmp();
    const char *ld = ut->size == 8 ? "loadl" : ut->size == 4 ? "loadw" : ut->size == 2 ? "loaduh" : "loadub";
    I("%%t%d =%c %s %s", r, k, ld, pv(a));
    u64 mask = m->bitw >= 64 ? ~0ull : ((1ull << m->bitw) - 1);
    Val nv = binop("and", k, v, vcon((i64)mask));
    if (m->bitoff)
        nv = binop("shl", k, nv, vcon(m->bitoff));
    Val old = binop("and", k, vtmp(r), vcon((i64)~(mask << m->bitoff)));
    Val x = binop("or", k, old, nv);
    const char *st = ut->size == 8 ? "storel" : ut->size == 4 ? "storew" : ut->size == 2 ? "storeh" : "storeb";
    I("%s %s, %s", st, pv(x), pv(a));
}

static const char *arith_op(int kind, Type *t) {
    switch (kind) {
    case N_ADD: return "add";
    case N_SUB: return "sub";
    case N_MUL: return "mul";
    case N_DIV: return t->uns && !is_flonum(t) ? "udiv" : "div";
    case N_MOD: return t->uns ? "urem" : "rem";
    case N_AND: return "and";
    case N_OR: return "or";
    case N_XOR: return "xor";
    case N_SHL: return "shl";
    case N_SHR: return t->uns ? "shr" : "sar";
    }
    return "?";
}

/* x op y in the type t, as the IL wants it: small types kept extended */
static Val arith_val(int kind, Type *t, Val a, Val b) {
    Val r = binop(arith_op(kind, t), cls(t), a, b);
    return r;
}

static Val compare_val(int kind, Type *ot, Val a, Val b) {
    int r = newtmp();
    char k = cls(ot);
    const char *c;
    if (is_flonum(ot))
        c = kind == N_EQ ? "ceq" : kind == N_NE ? "cne" : kind == N_LT ? "clt" : "cle";
    else if (ot->uns || ot->kind == TY_PTR)
        c = kind == N_EQ ? "ceq" : kind == N_NE ? "cne" : kind == N_LT ? "cult" : "cule";
    else
        c = kind == N_EQ ? "ceq" : kind == N_NE ? "cne" : kind == N_LT ? "cslt" : "csle";
    I("%%t%d =w %s%c %s, %s", r, c, k, pv(a), pv(b));
    return vtmp(r);
}

static Val call(Node *n);
static Val va_arg_addr(Node *n);
static Val builtin(Node *n);

static void zero_mem(Val a, int size) {
    if (size > 128) {
        I("call $memset(l %s, w 0, l %d)", pv(a), size);
        return;
    }
    int off = 0;
    while (size - off >= 8) {
        Val p = off ? binop("add", 'l', a, vcon(off)) : a;
        I("storel 0, %s", pv(p));
        off += 8;
    }
    static const struct {
        int n;
        const char *op;
    } t[] = {{4, "storew"}, {2, "storeh"}, {1, "storeb"}};
    for (int i = 0; i < 3; i++)
        while (size - off >= t[i].n) {
            Val p = off ? binop("add", 'l', a, vcon(off)) : a;
            I("%s 0, %s", t[i].op, pv(p));
            off += t[i].n;
        }
}

static Val gen(Node *n) {
    Type *t = n->ty;
    switch (n->kind) {
    case N_NUM:
        return vcon(cls(t) == 'w' ? (i64)(int32_t)n->ival : n->ival);
    case N_FNUM:
        return fcon(n->fval, t);
    case N_VAR:
        if (n->var->ty->kind == TY_FUNC)
            return vsym(n->var->asmname);
        return load(var_addr(n->var), t);
    case N_ADDR:
        if (n->l->kind == N_VAR && n->l->var->ty->kind == TY_FUNC)
            return vsym(n->l->var->asmname);
        return addr(n->l);
    case N_DEREF:
        return load(gen(n->l), t);
    case N_MEMBER:
        if (n->mem->bitw > 0)
            return bit_read(addr(n), n->mem, t);
        return load(addr(n), t);
    case N_CAST: {
        Val v = gen(n->l);
        return convert(v, n->l->ty, t);
    }
    case N_NEG: {
        Val v = gen(n->l);
        int r = newtmp();
        I("%%t%d =%c neg %s", r, cls(t), pv(v));
        return vtmp(r);
    }
    case N_NOT: {
        Val v = gen(n->l);
        Type *lt = n->l->ty;
        int r = newtmp();
        if (is_flonum(lt)) {
            Val z = fcon(0, lt);
            I("%%t%d =w ceq%c %s, %s", r, cls(lt), pv(v), pv(z));
        } else
            I("%%t%d =w ceq%c %s, 0", r, cls(lt), pv(v));
        return vtmp(r);
    }
    case N_BITNOT: {
        Val v = gen(n->l);
        return binop("xor", cls(t), v, vcon(-1));
    }
    case N_ADD: case N_SUB: case N_MUL: case N_DIV: case N_MOD: case N_AND: case N_OR:
    case N_XOR: case N_SHL: case N_SHR: {
        Val a = gen(n->l);
        Val b = gen(n->r);
        return arith_val(n->kind, t, a, b);
    }
    case N_EQ: case N_NE: case N_LT: case N_LE: {
        Val a = gen(n->l);
        Val b = gen(n->r);
        return compare_val(n->kind, n->l->ty, a, b);
    }
    case N_LOGAND:
    case N_LOGOR: {
        int yes = newlabel(), no = newlabel(), end = newlabel();
        int r = newtmp();
        cond_jump(n, yes, no);
        label(yes);
        I("%%t%d =w copy 1", r);
        jmp(end);
        label(no);
        I("%%t%d =w copy 0", r);
        jmp(end);
        label(end);
        return vtmp(r);
    }
    case N_ASSIGN: {
        if (n->l->kind == N_MEMBER && n->l->mem->bitw > 0) {
            Val v = gen(n->r);
            Val a = addr(n->l);
            bit_write(a, n->l->mem, v);
            /* the value as the field holds it */
            Member *m = n->l->mem;
            char k = m->ty->size == 8 ? 'l' : 'w';
            int bits = k == 'l' ? 64 : 32;
            Val x = v;
            if (bits - m->bitw > 0) {
                x = binop("shl", k, x, vcon(bits - m->bitw));
                x = binop(m->ty->uns || m->ty->kind == TY_BOOL ? "shr" : "sar", k, x, vcon(bits - m->bitw));
            }
            return x;
        }
        Val v = gen(n->r);
        Val a = addr(n->l);
        store(v, a, t);
        return is_agg(t) || t->kind == TY_ARRAY ? a : v;
    }
    case N_OPASSIGN: {
        Node *l = n->l;
        Type *ot = n->fty;
        int bit = l->kind == N_MEMBER && l->mem->bitw > 0;
        Val a = addr(l);
        Val old = bit ? bit_read(a, l->mem, l->ty) : load(a, l->ty);
        Val b = gen(n->r);
        Val res;
        if (l->ty->kind == TY_PTR) {
            res = binop(n->op == N_ADD ? "add" : "sub", 'l', old, b);
        } else {
            Val x = convert(old, l->ty, ot);
            res = arith_val(n->op, ot, x, b);
            res = convert(res, ot, l->ty);
        }
        if (bit) {
            bit_write(a, l->mem, res);
            return res;
        }
        store(res, a, l->ty);
        return res;
    }
    case N_PREINC:
    case N_POSTINC: {
        Node *l = n->l;
        int bit = l->kind == N_MEMBER && l->mem->bitw > 0;
        Val a = addr(l);
        Val old = bit ? bit_read(a, l->mem, l->ty) : load(a, l->ty);
        Val nw;
        Type *lt = l->ty;
        if (lt->kind == TY_PTR) {
            Val step = gen(n->r);
            nw = binop(n->op > 0 ? "add" : "sub", 'l', old, step);
        } else if (lt->kind == TY_BOOL) {
            nw = n->op > 0 ? vcon(1) : binop("xor", 'w', old, vcon(1));
        } else if (is_flonum(lt)) {
            Val one = fcon(1.0, lt);
            nw = binop(n->op > 0 ? "add" : "sub", cls(lt), old, one);
        } else {
            nw = binop(n->op > 0 ? "add" : "sub", cls(lt), old, vcon(1));
            nw = extend(nw, lt);
        }
        if (bit)
            bit_write(a, l->mem, nw);
        else
            store(nw, a, lt);
        return n->kind == N_PREINC ? nw : old;
    }
    case N_COND: {
        int yes = newlabel(), no = newlabel(), end = newlabel();
        cond_jump(n->cond, yes, no);
        if (t->kind == TY_VOID) {
            label(yes);
            gen(n->then);
            jmp(end);
            label(no);
            gen(n->els);
            jmp(end);
            label(end);
            return vnone();
        }
        int r = newtmp();
        char k = is_agg(t) ? 'l' : cls(t);
        label(yes);
        Val a = gen(n->then);
        I("%%t%d =%c copy %s", r, k, pv(a));
        jmp(end);
        label(no);
        Val b = gen(n->els);
        I("%%t%d =%c copy %s", r, k, pv(b));
        jmp(end);
        label(end);
        return vtmp(r);
    }
    case N_COMMA:
        gen(n->l);
        return gen(n->r);
    case N_CALL:
        return call(n);
    case N_STMTEXPR: {
        Node *s = n->body;
        if (s->kind == N_BLOCK) {
            Node *x = s->body;
            for (; x && x->next; x = x->next)
                gen_stmt(x);
            if (x && x->kind == N_EXPR && t->kind != TY_VOID)
                return gen(x->l);
            if (x)
                gen_stmt(x);
            return vnone();
        }
        gen_stmt(s);
        return vnone();
    }
    case N_MEMZERO:
        zero_mem(var_addr(n->var), n->var->ty->size);
        return vnone();
    case N_VASTART: {
        Val ap = gen(n->l);
        I("vastart %s", pv(ap));
        return vnone();
    }
    case N_VAARG: {
        Val a = va_arg_addr(n);
        return load(a, t);
    }
    case N_ALLOCA: {
        Val s = gen(n->l);
        int r = newtmp();
        I("%%t%d =l alloc16 %s", r, pv(s));
        return vtmp(r);
    }
    case N_BUILTIN:
        return builtin(n);
    }
    fe_error(n->tok, TR("Ausdruck nicht übersetzbar (%d)", "cannot compile expression (%d)"), n->kind);
    return vnone();
}

/* conditional jumps without a value in between where possible */
static void cond_jump(Node *n, int yes, int no) {
    switch (n->kind) {
    case N_LOGAND: {
        int mid = newlabel();
        cond_jump(n->l, mid, no);
        label(mid);
        cond_jump(n->r, yes, no);
        return;
    }
    case N_LOGOR: {
        int mid = newlabel();
        cond_jump(n->l, yes, mid);
        label(mid);
        cond_jump(n->r, yes, no);
        return;
    }
    case N_NOT:
        cond_jump(n->l, no, yes);
        return;
    case N_NUM:
        jmp(n->ival ? yes : no);
        return;
    case N_EQ: case N_NE: case N_LT: case N_LE: {
        Val v = gen(n);
        jnz(v, yes, no);
        return;
    }
    }
    Val v = gen(n);
    Type *t = n->ty;
    if (is_flonum(t) || t->kind == TY_BOOL && 0)
        v = to_bool(v, t);
    else if (t->kind == TY_ARRAY || t->kind == TY_FUNC)
        ;
    jnz(v, yes, no);
}

/* ---------- calls ---------- */
/* ---------- functions put inline ---------- */
/* A call of a small function defined in this file becomes its body: no call, and what it does
 * meets the code around it in the backend. */
typedef struct Inl {
    struct Inl *up;
    Var *fn;
    int end;   /* the label after it */
    int ret;   /* the temporary of its value (of a struct: the slot) */
    Type *rty;
} Inl;
static Inl *inl;
static int ninl, inl_budget;

/* The size of a function for the inliner counts the functions that will be put inline into it
 * as well: a small function that calls a big one used only there is not small. */
static int calls_setjmp(Node *n);
static int count_nodes(Node *n, int max);
static int inl_limit(Var *f) {
    if (f->isstatic && f->ncalls == 1)
        return 1500;
    return f->isinline ? 300 : 160;
}
static int inl_size(Var *f) {
    if (f->nnodes == -1 || f->nnodes == 0) {
        if (calls_setjmp(f->body)) {
            f->nnodes = -2;
            return -1;
        }
        f->nnodes = -3; /* being counted */
        f->nnodes = count_nodes(f->body, 4000);
        if (f->nnodes <= 0)
            f->nnodes = 1;
    }
    return f->nnodes < 0 ? -1 : f->nnodes;
}
static int count_nodes(Node *n, int max) {
    int c = 0;
    for (; n && c <= max; n = n->next) {
        c++;
        if (n->kind == N_CALL && n->l->kind == N_ADDR && n->l->l->kind == N_VAR) {
            Var *g = n->l->l->var;
            if (g->ty->kind == TY_FUNC && g->isdef && g->body && !g->rec && !g->ty->variadic &&
                g->nnodes != -2 && g->nnodes != -3) {
                int s = inl_size(g);
                if (s > 0 && s <= inl_limit(g))
                    c += s;
            }
        }
        if (n->kind == N_ALLOCA || n->kind == N_VASTART || n->kind == N_LABELADDR ||
            n->kind == N_GOTOEXPR)
            return 1 << 20;
        Node *kids[] = {n->l, n->r, n->cond, n->then, n->els, n->init, n->inc, n->body};
        for (int i = 0; i < 8; i++)
            if (kids[i])
                c += count_nodes(kids[i], max - c);
    }
    return c;
}
static void count_calls(Node *n) {
    for (; n; n = n->next) {
        if (n->kind == N_CALL && n->l->kind == N_ADDR && n->l->l->kind == N_VAR) {
            n->l->l->var->ncalls++;
            for (Node *a = n->body; a; a = a->next)
                count_calls(a);
            continue;
        }
        if (n->kind == N_ADDR && n->l->kind == N_VAR && n->l->var->ty->kind == TY_FUNC)
            n->l->var->ncalls += 1000;
        if (n->kind == N_VAR && n->var->ty->kind == TY_FUNC)
            n->var->ncalls += 1000;
        Node *kids[] = {n->l, n->r, n->cond, n->then, n->els, n->init, n->inc, n->body};
        for (int i = 0; i < 8; i++)
            if (kids[i])
                count_calls(kids[i]);
    }
}
/* Functions that call themselves, directly or round a cycle (a parser descending recursively),
 * are not put inline: each of them would carry copies of the others, and the code grows many
 * times without getting faster. Tarjan's algorithm over the calls of this file. */
static Var **sccstk;
static int nscc, sccn, sccidx_;
static void callees(Node *n, Var ***out, int *no, int *co) {
    for (; n; n = n->next) {
        if (n->kind == N_CALL && n->l->kind == N_ADDR && n->l->l->kind == N_VAR) {
            Var *f = n->l->l->var;
            if (f->ty->kind == TY_FUNC && f->body) {
                if (*no == *co) {
                    *co = *co ? *co * 2 : 16;
                    *out = realloc(*out, sizeof(Var *) * *co);
                }
                (*out)[(*no)++] = f;
            }
        }
        Node *kids[] = {n->l, n->r, n->cond, n->then, n->els, n->init, n->inc, n->body};
        for (int i = 0; i < 8; i++)
            if (kids[i])
                callees(kids[i], out, no, co);
    }
}
static void scc(Var *v) {
    v->sccidx = v->scclow = ++sccidx_;
    sccstk[sccn++] = v;
    v->onstk = 1;
    Var **cs = NULL;
    int nc = 0, cc_ = 0;
    callees(v->body, &cs, &nc, &cc_);
    for (int i = 0; i < nc; i++) {
        Var *w = cs[i];
        if (w == v)
            v->rec = 1;
        if (!w->sccidx) {
            scc(w);
            if (w->scclow < v->scclow)
                v->scclow = w->scclow;
        } else if (w->onstk && w->sccidx < v->scclow)
            v->scclow = w->sccidx;
    }
    free(cs);
    if (v->scclow == v->sccidx) {
        int k = sccn;
        while (sccstk[--k] != v)
            ;
        int size = sccn - k;
        for (int j = k; j < sccn; j++) {
            sccstk[j]->onstk = 0;
            if (size > 1)
                sccstk[j]->rec = 1;
        }
        sccn = k;
    }
}
static void find_recursion(Var *prog) {
    int n = 0;
    for (Var *v = prog; v; v = v->next)
        if (v->ty->kind == TY_FUNC) {
            v->rec = v->sccidx = v->scclow = v->onstk = 0;
            n++;
        }
    sccstk = realloc(sccstk, sizeof(Var *) * (n + 1));
    sccn = sccidx_ = 0;
    (void)nscc;
    for (Var *v = prog; v; v = v->next)
        if (v->ty->kind == TY_FUNC && v->body && !v->sccidx)
            scc(v);
}
static int calls_setjmp(Node *n);
static int can_inline(Node *n) {
    if (!(n->l->kind == N_ADDR && n->l->l->kind == N_VAR))
        return 0;
    Var *f = n->l->l->var;
    if (!f->isdef || !f->body || f == fn || ninl >= 6 || f->ty->variadic || f->nnodes == -2 || f->rec)
        return 0;
    for (Inl *x = inl; x; x = x->up)
        if (x->fn == f)
            return 0;
    int np = 0, na = 0;
    for (Var *p = f->params; p; p = p->pnext)
        np++;
    for (Node *a = n->body; a; a = a->next)
        na++;
    if (np != na)
        return 0;
    int limit = inl_limit(f);
    if (inl_size(f) < 0)
        return 0;
    if (f->nnodes > limit || inl_budget + f->nnodes > 12000)
        return 0;
    inl_budget += f->nnodes;
    return 1;
}

typedef struct ULabel ULabel;
static ULabel *ulabels;
typedef struct Loop Loop;
static Loop *loops;

static void alloc_slot(Var *v, int volat) {
    int sz = v->vlaptr ? 8 : v->ty->size;
    if (sz <= 0)
        sz = 1;
    int al = v->align > 8 ? 16 : v->align > 4 ? 8 : 4;
    if (v->vlaptr)
        al = 8;
    v->slot = newtmp();
    I("%%t%d =l %salloc%d %d", v->slot, volat ? "v" : "", al, sz);
}

static Val gen_inline(Node *n) {
    Var *f = n->l->l->var;
    int na = 0;
    for (Node *a = n->body; a; a = a->next)
        na++;
    Val *av = fe_alloc(sizeof(Val) * (na + 1));
    int i = 0;
    for (Node *a = n->body; a; a = a->next)
        av[i++] = gen(a);
    for (Var *v = f->locals; v; v = v->next)
        alloc_slot(v, v->vol || v->ty->vol);
    i = 0;
    for (Var *p = f->params; p; p = p->pnext, i++)
        store(av[i], vtmp(p->slot), p->ty);
    Inl c;
    c.up = inl;
    c.fn = f;
    c.end = newlabel();
    c.rty = f->ty->ret;
    c.ret = 0;
    if (is_agg(c.rty)) {
        c.ret = newtmp();
        I("%%t%d =l alloc%d %d", c.ret, c.rty->align > 8 ? 16 : c.rty->align < 4 ? 4 : c.rty->align,
          c.rty->size ? c.rty->size : 1);
    } else if (c.rty->kind != TY_VOID) {
        c.ret = newtmp();
        char k = cls(c.rty);
        if (k == 's' || k == 'd') {
            Val z = fcon(0, c.rty);
            I("%%t%d =%c copy %s", c.ret, k, pv(z));
        } else
            I("%%t%d =%c copy 0", c.ret, k);
    }
    ULabel *su = ulabels;
    Loop *sl = loops;
    ulabels = NULL;
    loops = NULL;
    inl = &c;
    ninl++;
    gen_stmt(f->body);
    jmp(c.end);
    label(c.end);
    ninl--;
    inl = c.up;
    ulabels = su;
    loops = sl;
    if (c.rty->kind == TY_VOID)
        return vnone();
    return vtmp(c.ret);
}

/* sqrt, sqrtf, fabs, fabsf of the C library as instructions (as gcc does) */
static int math_call(Node *n, Val *out) {
    if (!(n->l->kind == N_ADDR && n->l->l->kind == N_VAR) || !n->body || n->body->next)
        return 0;
    Var *f = n->l->l->var;
    if (f->body)
        return 0;
    char *s = f->asmname;
    Type *at = n->body->ty;
    if (!is_flonum(at) || !is_flonum(n->ty) || cls(at) != cls(n->ty))
        return 0;
    int d = at->kind == TY_DOUBLE;
    int sq = !strcmp(s, d ? "sqrt" : "sqrtf"), fa = !strcmp(s, d ? "fabs" : "fabsf");
    if (!sq && !fa)
        return 0;
    Val a = gen(n->body);
    int r = newtmp();
    if (sq) {
        I("%%t%d =%c sqrt %s", r, cls(at), pv(a));
    } else {
        Val b = vtmp(newtmp());
        I("%s =%c cast %s", pv(b), d ? 'l' : 'w', pv(a));
        Val m = binop("and", d ? 'l' : 'w', b, vcon(d ? 0x7fffffffffffffffll : 0x7fffffff));
        I("%%t%d =%c cast %s", r, cls(at), pv(m));
    }
    *out = vtmp(r);
    return 1;
}

static Val call(Node *n) {
    Val mv;
    if (math_call(n, &mv))
        return mv;
    if (can_inline(n))
        return gen_inline(n);
    Type *ft = n->fty;
    /* the arguments, from left to right */
    int na = 0;
    for (Node *a = n->body; a; a = a->next)
        na++;
    Val *vals = fe_alloc(sizeof(Val) * (na + 1));
    Type **tys2 = fe_alloc(sizeof(Type *) * (na + 1));
    int i = 0;
    for (Node *a = n->body; a; a = a->next, i++) {
        vals[i] = gen(a);
        tys2[i] = a->ty;
    }
    Val callee;
    if (n->l->kind == N_ADDR && n->l->l->kind == N_VAR && n->l->l->var->ty->kind == TY_FUNC)
        callee = vsym(n->l->l->var->asmname);
    else
        callee = gen(n->l);
    Buf b = {0};
    Type *rt = n->ty;
    int r = 0;
    if (rt->kind != TY_VOID) {
        r = newtmp();
        buf_printf(&b, "%%t%d =%s ", r, abity(rt));
    }
    buf_printf(&b, "call %s%s(", ft->msabi ? "msabi " : "", pv(callee));
    int fixed = 0;
    for (Param *p = ft->params; p; p = p->next)
        fixed++;
    int var = ft->variadic || ft->oldstyle;
    if (ft->oldstyle)
        fixed = 0;
    for (i = 0; i < na; i++) {
        if (i)
            buf_puts(&b, ", ");
        if (var && i == fixed)
            buf_puts(&b, "..., ");
        Type *at = tys2[i];
        if (at->kind == TY_ARRAY || at->kind == TY_FUNC)
            at = ty_ulong;
        buf_printf(&b, "%s %s", abity(at), pv(vals[i]));
    }
    if (var && na == fixed && ft->variadic)
        buf_puts(&b, na ? ", ..." : "...");
    buf_putc(&b, ')');
    I("%s", b.s);
    free(b.s);
    if (rt->kind == TY_VOID)
        return vnone();
    if (is_agg(rt))
        return vtmp(r);
    return extend(vtmp(r), rt);
}

/* va_arg: the address of the next argument of type t */
static Val va_arg_addr(Node *n) {
    Type *t = n->ty;
    Val ap = gen(n->l);
    int res = newtmp();
    int ni = 0, nf = 0, mem = 0;
    if (is_agg(t)) {
        if (t->size > 16)
            mem = 1;
        else
            for (int lo = 0; lo < t->size; lo += 8)
                if (flo(t, lo, lo + 8, 0))
                    nf++;
                else
                    ni++;
    } else if (is_flonum(t))
        nf = 1;
    else
        ni = 1;
    int lmem = newlabel(), lend = newlabel();
    if (!mem) {
        int lreg = newlabel();
        Val gp = vnone(), fp = vnone();
        Val apf = binop("add", 'l', ap, vcon(4));
        if (ni) {
            gp = vtmp(newtmp());
            I("%s =w loadw %s", pv(gp), pv(ap));
        }
        if (nf) {
            fp = vtmp(newtmp());
            I("%s =w loadw %s", pv(fp), pv(apf));
        }
        /* enough registers left for all of it? */
        Val ok = vnone();
        if (ni) {
            ok = vtmp(newtmp());
            I("%s =w cslew %s, %d", pv(ok), pv(gp), 48 - 8 * ni);
        }
        if (nf) {
            Val o2 = vtmp(newtmp());
            I("%s =w cslew %s, %d", pv(o2), pv(fp), 176 - 16 * nf);
            ok = ok.kind == V_NONE ? o2 : binop("and", 'w', ok, o2);
        }
        jnz(ok, lreg, lmem);
        label(lreg);
        Val save = vtmp(newtmp());
        Val aps = binop("add", 'l', ap, vcon(16));
        I("%s =l loadl %s", pv(save), pv(aps));
        if (!is_agg(t) || ni == 0 && nf == 1 || nf == 0) {
            /* one kind: in place in the save area */
            Val off = ni ? gp : fp;
            Val o64 = vtmp(newtmp());
            I("%s =l extuw %s", pv(o64), pv(off));
            I("%%t%d =l add %s, %s", res, pv(save), pv(o64));
            Val no = binop("add", 'w', off, vcon(ni ? 8 * ni : 16 * nf));
            I("storew %s, %s", pv(no), pv(ni ? ap : apf));
        } else {
            /* mixed, or two floats (16 bytes apart there): put together in the variable */
            Val dst = var_addr(n->tmp);
            Val g = gp, f = fp;
            for (int lo = 0, k = 0; lo < t->size; lo += 8, k++) {
                int isf = flo(t, lo, lo + 8, 0);
                Val off = isf ? f : g;
                Val o64 = vtmp(newtmp());
                I("%s =l extuw %s", pv(o64), pv(off));
                Val src = binop("add", 'l', save, o64);
                Val v = vtmp(newtmp());
                I("%s =l loadl %s", pv(v), pv(src));
                Val d = lo ? binop("add", 'l', dst, vcon(lo)) : dst;
                I("storel %s, %s", pv(v), pv(d));
                if (isf)
                    f = binop("add", 'w', f, vcon(16));
                else
                    g = binop("add", 'w', g, vcon(8));
            }
            if (ni)
                I("storew %s, %s", pv(g), pv(ap));
            if (nf)
                I("storew %s, %s", pv(f), pv(apf));
            I("%%t%d =l copy %s", res, pv(dst));
        }
        jmp(lend);
    } else
        jmp(lmem);
    label(lmem);
    {
        Val apo = binop("add", 'l', ap, vcon(8));
        Val p = vtmp(newtmp());
        I("%s =l loadl %s", pv(p), pv(apo));
        if (t->align > 8) {
            p = binop("add", 'l', p, vcon(15));
            p = binop("and", 'l', p, vcon(-16));
        }
        int sz = (t->size + 7) / 8 * 8;
        Val np = binop("add", 'l', p, vcon(sz));
        I("storel %s, %s", pv(np), pv(apo));
        I("%%t%d =l copy %s", res, pv(p));
        jmp(lend);
    }
    label(lend);
    return vtmp(res);
}

enum { BI_BSWAP16 = 1, BI_BSWAP32, BI_BSWAP64, BI_CLZ, BI_CLZL, BI_CTZ, BI_CTZL, BI_POPCOUNT,
       BI_POPCOUNTL, BI_TRAP, BI_UNREACHABLE };

static Val bswap(Val v, int bytes) {
    char k = bytes == 8 ? 'l' : 'w';
    Val r = vnone();
    for (int i = 0; i < bytes; i++) {
        /* byte i to byte bytes-1-i */
        Val b = i ? binop("shr", k, v, vcon(8 * i)) : v;
        b = binop("and", k, b, vcon(255));
        int to = bytes - 1 - i;
        if (to)
            b = binop("shl", k, b, vcon(8 * to));
        r = r.kind == V_NONE ? b : binop("or", k, r, b);
    }
    return r;
}
static Val builtin(Node *n) {
    switch (n->op) {
    case BI_BSWAP16: return bswap(gen(n->l), 2);
    case BI_BSWAP32: return bswap(gen(n->l), 4);
    case BI_BSWAP64: return bswap(gen(n->l), 8);
    case BI_CLZ: case BI_CLZL: case BI_CTZ: case BI_CTZL: case BI_POPCOUNT: case BI_POPCOUNTL: {
        Val v = gen(n->l);
        int wide = n->op == BI_CLZL || n->op == BI_CTZL || n->op == BI_POPCOUNTL;
        if (!wide) {
            int x = newtmp();
            I("%%t%d =l extuw %s", x, pv(v));
            v = vtmp(x);
        }
        const char *f = n->op == BI_CLZ || n->op == BI_CLZL ? "__vx_clz"
                        : n->op == BI_CTZ || n->op == BI_CTZL ? "__vx_ctz" : "__vx_popcount";
        int r = newtmp();
        I("%%t%d =w call $%s(l %s)", r, f, pv(v));
        if (!wide && (n->op == BI_CLZ))
            return binop("sub", 'w', vtmp(r), vcon(32));
        return vtmp(r);
    }
    case BI_TRAP:
        I("call $abort()");
        return vnone();
    case BI_UNREACHABLE:
        return vnone();
    }
    return vnone();
}

/* ---------- statements ---------- */
struct Loop {
    struct Loop *up;
    int brk, cont;
};
static int retlabel;

/* the labels of the program */
struct ULabel {
    struct ULabel *next;
    Name *name;
    int id;
};
static int ulabel(Name *n) {
    for (ULabel *u = ulabels; u; u = u->next)
        if (u->name == n)
            return u->id;
    ULabel *u = fe_alloc(sizeof(ULabel));
    u->name = n;
    u->id = newlabel();
    u->next = ulabels;
    ulabels = u;
    return u->id;
}

/* switch: the cases sorted, then a tree of comparisons */
static int cmp_case(const void *a, const void *b) {
    Node *x = *(Node **)a, *y = *(Node **)b;
    return x->lo < y->lo ? -1 : x->lo > y->lo;
}
static void switch_tree(Val v, char k, int uns, Node **cs, int n, int dflt) {
    if (n <= 4) {
        for (int i = 0; i < n; i++) {
            Node *c = cs[i];
            int nx = newlabel();
            int r = newtmp();
            if (c->lo == c->hi)
                I("%%t%d =%c ceq%c %s, %lld", r, 'w', k, pv(v), (long long)c->lo);
            else {
                Val d = binop("sub", k, v, vcon(c->lo));
                I("%%t%d =w cule%c %s, %lld", r, k, pv(d), (long long)(c->hi - c->lo));
            }
            jnz(vtmp(r), c->id, nx);
            label(nx);
        }
        jmp(dflt);
        return;
    }
    int m = n / 2;
    int left = newlabel(), right = newlabel();
    int r = newtmp();
    I("%%t%d =w c%slt%c %s, %lld", r, uns ? "u" : "s", k, pv(v), (long long)cs[m]->lo);
    jnz(vtmp(r), left, right);
    label(left);
    switch_tree(v, k, uns, cs, m, dflt);
    label(right);
    switch_tree(v, k, uns, cs + m, n - m, dflt);
}

/* ---------- inline assembly ----------
 * The front end chooses for every operand what it is: a register of a kind (r, q, x), a fixed
 * register (a b c d S D), memory (m: its address), a number (n) or the same place as an output
 * (a digit). The line for vbe:
 *   asm "template" o L k size %tN, b L k size %tN val, i L k size val, m addr, n num, t d ; clobbers
 * o: an output in a register, b: an output that is read too (+), i: an input in a register,
 * m: memory at addr, n: a number, t: the same place as output d. */
static int asm_kind(AsmOp *o, int input, i64 *imm) {
    const char *c = o->cons;
    while (*c == '=' || *c == '+' || *c == '&' || *c == '%')
        c++;
    int fixed = 0, reg = 0, mem_ = 0, nimm = 0, anyimm = 0, tie = -1;
    for (; *c; c++) {
        if (strchr("abcdSD", *c) && !fixed)
            fixed = *c;
        else if (strchr("rqxR", *c) && !reg)
            reg = *c == 'R' ? 'r' : *c;
        else if (*c == 'm' || *c == 'o' || *c == 'V')
            mem_ = 1;
        else if (*c == 'N')
            nimm = 1;
        else if (strchr("inIJKMe", *c))
            anyimm = 1;
        else if (*c >= '0' && *c <= '9' && tie < 0)
            tie = *c - '0';
        else if (*c == 'g') {
            reg = reg ? reg : 'r';
            anyimm = 1;
        }
    }
    if (input && (nimm || anyimm) && is_integer(o->e->ty) && is_const_expr(o->e)) {
        i64 v = const_eval(o->e);
        if (anyimm || v >= 0 && v <= 255) {
            *imm = v;
            return 'n';
        }
    }
    if (input && tie >= 0)
        return 't' + 256 * tie;
    if (fixed)
        return fixed;
    if (reg)
        return reg;
    if (mem_)
        return 'm';
    fe_error(o->e->tok, TR("asm-Bedingung \"%s\" wird nicht unterstützt",
                           "asm constraint \"%s\" is not supported"), o->cons);
    return 0;
}
static void asm_esc(Buf *b, const char *s) {
    buf_putc(b, '"');
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\')
            buf_printf(b, "\\%c", c);
        else if (c == '\n')
            buf_puts(b, "\\n");
        else if (c == '\t')
            buf_puts(b, "\\t");
        else if (c < 32 || c == 127)
            buf_printf(b, "\\x%02x", c);
        else
            buf_putc(b, c);
    }
    buf_putc(b, '"');
}
static int asm_size(Type *t) {
    if (t->kind == TY_ARRAY || t->kind == TY_FUNC || t->kind == TY_PTR)
        return 8;
    return t->size > 0 && t->size <= 8 ? t->size : 8;
}
static char asm_cls(Type *t) {
    if (t->kind == TY_ARRAY || t->kind == TY_FUNC)
        return 'l';
    return cls(t);
}
static void gen_asm(Node *n) {
    Asm *a = n->asmi;
    int nop = a->nout + a->nin;
    Val adr[ASM_MAXOP], inv[ASM_MAXOP];
    int kind[ASM_MAXOP], res[ASM_MAXOP], tied[ASM_MAXOP];
    i64 imm[ASM_MAXOP];
    for (int i = 0; i < a->nout; i++) {
        AsmOp *o = &a->op[i];
        kind[i] = asm_kind(o, 0, &imm[i]);
        adr[i] = addr(o->e);
        tied[i] = 0;
        res[i] = 0;
        if (kind[i] != 'm') {
            res[i] = newtmp();
            if (o->cons[0] == '+') {
                inv[i] = load(adr[i], o->e->ty);
                tied[i] = 1;
            }
        }
    }
    for (int i = a->nout; i < nop; i++) {
        AsmOp *o = &a->op[i];
        kind[i] = asm_kind(o, 1, &imm[i]);
        if (kind[i] == 'n')
            continue;
        if ((kind[i] & 255) == 't') {
            int d = kind[i] >> 8;
            if (d >= a->nout || kind[d] == 'm')
                fe_error(o->e->tok, TR("asm: Operand %d gibt es nicht", "asm: there is no operand %d"), d);
            inv[d] = gen(o->e);
            tied[d] = 1;
            continue;
        }
        if (kind[i] == 'm') {
            adr[i] = addr(o->e);
            continue;
        }
        inv[i] = gen(o->e);
    }
    Buf b = {0};
    buf_puts(&b, "asm ");
    asm_esc(&b, a->tmpl);
    for (int i = 0; i < nop; i++) {
        AsmOp *o = &a->op[i];
        Type *t = o->e->ty;
        buf_puts(&b, i ? ", " : " ");
        int k = kind[i];
        if (k == 'm')
            buf_printf(&b, "m %s", pv(adr[i]));
        else if (k == 'n')
            buf_printf(&b, "n %lld", (long long)imm[i]);
        else if ((k & 255) == 't')
            buf_printf(&b, "t %d", k >> 8);
        else if (i < a->nout && tied[i])
            buf_printf(&b, "b %c %c %d %%t%d %s", k, asm_cls(t), asm_size(t), res[i], pv(inv[i]));
        else if (i < a->nout)
            buf_printf(&b, "o %c %c %d %%t%d", k, asm_cls(t), asm_size(t), res[i]);
        else
            buf_printf(&b, "i %c %c %d %s", k, asm_cls(t), asm_size(t), pv(inv[i]));
    }
    buf_printf(&b, " ; %s", a->clob);
    buf_putc(&b, 0);
    I("%s", b.s);
    free(b.s);
    for (int i = 0; i < a->nout; i++)
        if (kind[i] != 'm')
            store(vtmp(res[i]), adr[i], a->op[i].e->ty);
}

static void gen_stmt(Node *n) {
    switch (n->kind) {
    case N_ASM:
        gen_asm(n);
        return;
    case N_NULL:
        return;
    case N_BLOCK:
        for (Node *s = n->body; s; s = s->next)
            gen_stmt(s);
        return;
    case N_EXPR:
        gen(n->l);
        return;
    case N_IF: {
        int yes = newlabel(), no = newlabel(), end = newlabel();
        cond_jump(n->cond, yes, no);
        label(yes);
        gen_stmt(n->then);
        jmp(end);
        label(no);
        if (n->els)
            gen_stmt(n->els);
        jmp(end);
        label(end);
        return;
    }
    case N_WHILE: {
        int top = newlabel(), body = newlabel(), end = newlabel();
        Loop l = {loops, end, top};
        loops = &l;
        jmp(top);
        label(top);
        cond_jump(n->cond, body, end);
        label(body);
        gen_stmt(n->body);
        jmp(top);
        label(end);
        loops = l.up;
        return;
    }
    case N_DO: {
        int body = newlabel(), cont = newlabel(), end = newlabel();
        Loop l = {loops, end, cont};
        loops = &l;
        jmp(body);
        label(body);
        gen_stmt(n->body);
        jmp(cont);
        label(cont);
        cond_jump(n->cond, body, end);
        label(end);
        loops = l.up;
        return;
    }
    case N_FOR: {
        int top = newlabel(), body = newlabel(), cont = newlabel(), end = newlabel();
        if (n->init)
            gen_stmt(n->init);
        Loop l = {loops, end, cont};
        loops = &l;
        jmp(top);
        label(top);
        if (n->cond)
            cond_jump(n->cond, body, end);
        else
            jmp(body);
        label(body);
        gen_stmt(n->body);
        jmp(cont);
        label(cont);
        if (n->inc)
            gen(n->inc);
        jmp(top);
        label(end);
        loops = l.up;
        return;
    }
    case N_SWITCH: {
        Val v = gen(n->cond);
        char k = cls(n->cond->ty);
        int end = newlabel();
        int nc = 0;
        for (Node *c = n->cases; c; c = c->cases)
            nc++;
        Node **cs = fe_alloc(sizeof(Node *) * (nc + 1));
        int i = 0;
        for (Node *c = n->cases; c; c = c->cases) {
            c->id = newlabel();
            cs[i++] = c;
        }
        qsort(cs, nc, sizeof(Node *), cmp_case);
        if (n->dflt)
            n->dflt->id = newlabel();
        Val vv = copyv(k, v);
        switch_tree(vv, k, n->cond->ty->uns, cs, nc, n->dflt ? n->dflt->id : end);
        Loop l = {loops, end, loops ? loops->cont : 0};
        loops = &l;
        gen_stmt(n->body);
        jmp(end);
        label(end);
        loops = l.up;
        return;
    }
    case N_CASE:
        jmp(n->id);
        label(n->id);
        gen_stmt(n->body);
        return;
    case N_BREAK:
        jmp(loops->brk);
        return;
    case N_CONTINUE: {
        Loop *l = loops;
        while (l && !l->cont)
            l = l->up;
        jmp(l->cont);
        return;
    }
    case N_GOTO:
        jmp(ulabel(n->label));
        return;
    case N_LABEL: {
        int id = ulabel(n->label);
        jmp(id);
        label(id);
        gen_stmt(n->body);
        return;
    }
    case N_RETURN: {
        if (inl) {
            if (n->l) {
                Val v = gen(n->l);
                if (is_agg(inl->rty))
                    I("blit %s, %%t%d, %d", pv(v), inl->ret, inl->rty->size);
                else if (inl->rty->kind != TY_VOID)
                    I("%%t%d =%c copy %s", inl->ret, cls(inl->rty), pv(v));
            }
            jmp(inl->end);
            return;
        }
        Type *rt = fn->ty->ret;
        if (n->l) {
            Val v = gen(n->l);
            if (rt->kind == TY_VOID) {
                I("ret");
            } else
                I("ret %s", pv(v));
        } else if (rt->kind != TY_VOID && !is_agg(rt))
            I("ret 0");
        else if (is_agg(rt))
            I("hlt");
        else
            I("ret");
        ended = 1;
        return;
    }
    case N_DECL:
        return;
    }
    gen(n);
}

/* ---------- functions ---------- */
static int calls_setjmp(Node *n);

static void gen_func(Var *f) {
    fn = f;
    inl = NULL;
    ninl = 0;
    inl_budget = 0;
    ntmp = 0;
    nlbl = 0;
    ulabels = NULL;
    loops = NULL;
    ended = 0;
    Type *ft = f->ty;
    int sj = calls_setjmp(f->body);
    int export = !f->isstatic && !(f->isinline && !f->isextern);
    if (!strcmp(f->asmname, "main"))
        export = 1;
    if (ft->msabi) {
        /* a function the firmware calls (efi_main): vbe puts a small piece in front that takes
         * the arguments of the Microsoft convention; up to 4 whole numbers or pointers */
        int n = 0, ok = !ft->ret || ft->ret->kind == TY_VOID || is_integer(ft->ret) ||
                        ft->ret->kind == TY_PTR;
        for (Var *p = f->params; p; p = p->pnext, n++)
            if (!(is_integer(p->ty) || p->ty->kind == TY_PTR))
                ok = 0;
        if (!ok || n > 4 || ft->variadic)
            fe_error(f->tok, "ms_abi: only up to 4 whole numbers or pointers as parameters");
    }
    buf_printf(il, "%s%s%sfunction ", ft->msabi ? "msabi " : "", f->nosp ? "nosp " : "",
               export ? "export " : "");
    if (ft->ret->kind != TY_VOID)
        buf_printf(il, "%s ", abity(ft->ret));
    buf_printf(il, "$%s(", f->asmname);
    int np = 0;
    for (Var *p = f->params; p; p = p->pnext) {
        Type *pt = p->ty;
        buf_printf(il, "%s%s %%p%d", np ? ", " : "", abity(pt), np);
        np++;
    }
    if (ft->variadic)
        buf_printf(il, "%s...", np ? ", " : "");
    buf_puts(il, ") {\n@start\n");
    /* the slots of the variables */
    np = 0;
    for (Var *v = f->locals; v; v = v->next)
        v->slot = 0;
    int pi = 0;
    for (Var *p = f->params; p; p = p->pnext, pi++) {
        if (is_agg(p->ty)) {
            p->slot = newtmp();
            I("%%t%d =l copy %%p%d", p->slot, pi);
        }
    }
    for (Var *v = f->locals; v; v = v->next) {
        if (v->slot)
            continue;
        alloc_slot(v, sj || v->vol || v->ty->vol);
    }
    pi = 0;
    for (Var *p = f->params; p; p = p->pnext, pi++) {
        if (is_agg(p->ty))
            continue;
        Val pv_ = vnone();
        char tmpb[16];
        snprintf(tmpb, sizeof tmpb, "%%p%d", pi);
        (void)pv_;
        I("%s %s, %%t%d", storeop(p->ty), tmpb, p->slot);
    }
    gen_stmt(f->body);
    if (!ended) {
        if (!strcmp(f->asmname, "main") || ft->ret->kind != TY_VOID && !is_agg(ft->ret))
            I("ret 0");
        else if (is_agg(ft->ret))
            I("hlt");
        else
            I("ret");
    }
    buf_puts(il, "}\n");
}

static int calls_setjmp(Node *n) {
    for (; n; n = n->next) {
        if (n->kind == N_CALL && n->l->kind == N_ADDR && n->l->l->kind == N_VAR) {
            char *s = n->l->l->var->asmname;
            if (!strcmp(s, "setjmp") || !strcmp(s, "_setjmp") || !strcmp(s, "sigsetjmp") ||
                !strcmp(s, "__builtin_setjmp"))
                return 1;
        }
        Node *kids[] = {n->l, n->r, n->cond, n->then, n->els, n->init, n->inc, n->body};
        for (int i = 0; i < 8; i++)
            if (kids[i] && calls_setjmp(kids[i]))
                return 1;
    }
    return 0;
}

/* ---------- data ---------- */
static void gen_data(Var *v) {
    int size = v->ty->size;
    int al = v->align < 1 ? 1 : v->align;
    if (v->ty->kind == TY_ARRAY && size >= 16 && al < 16)
        al = 16;
    char *name = v->asmname;
    if (!v->data && v->section) {
        buf_printf(dat, ".section %s,\"aw\"\n", v->section);
        if (!v->isstatic)
            buf_printf(dat, ".globl %s\n", name);
        buf_printf(dat, ".balign %d\n%s:\n\t.zero %d\n", al, name, size ? size : 1);
        return;
    }
    if (!v->data) {
        if (!v->isstatic) {
            buf_printf(dat, ".comm %s, %d, %d\n", name, size ? size : 1, al);
            return;
        }
        buf_printf(dat, ".bss\n.balign %d\n%s:\n\t.zero %d\n", al, name, size ? size : 1);
        return;
    }
    if (v->section)
        buf_printf(dat, ".section %s,\"aw\"\n", v->section);
    else
        buf_printf(dat, "%s\n", v->isstr ? ".section .rodata" : ".data");
    if (!v->isstatic)
        buf_printf(dat, ".globl %s\n", name);
    buf_printf(dat, ".balign %d\n%s:\n", al, name);
    Reloc *r = v->rel;
    int pos = 0;
    while (pos < size) {
        if (r && r->offset == pos) {
            if (r->addend)
                buf_printf(dat, "\t.quad %s%+lld\n", r->sym, (long long)r->addend);
            else
                buf_printf(dat, "\t.quad %s\n", r->sym);
            r = r->next;
            pos += 8;
            continue;
        }
        int end = r ? r->offset : size;
        /* zeros in a row */
        int z = pos;
        while (z < end && !v->data[z])
            z++;
        if (z - pos >= 16 || z == end && z > pos) {
            buf_printf(dat, "\t.zero %d\n", z - pos);
            pos = z;
            continue;
        }
        buf_puts(dat, "\t.byte ");
        int k = 0;
        while (pos < end && k < 32) {
            if (k)
                buf_putc(dat, ',');
            buf_printf(dat, "%d", (unsigned char)v->data[pos]);
            pos++, k++;
            /* stop before a long run of zeros */
            if (pos + 16 <= end && !memcmp(v->data + pos, "\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0", 16))
                break;
        }
        buf_putc(dat, '\n');
    }
}

void fe_gen(Var *prog, Buf *ilout, Buf *data) {
    il = ilout;
    dat = data;
    tys.n = 0;
    naggs = 0;
    Buf body = {0};
    il = &body;
    for (Var *v = prog; v; v = v->next)
        if (v->ty->kind == TY_FUNC) {
            v->ncalls = 0;
            v->nnodes = -1;
        }
    for (Var *v = prog; v; v = v->next)
        if (v->ty->kind == TY_FUNC && v->body)
            count_calls(v->body);
    find_recursion(prog);
    for (Var *v = prog; v; v = v->next) {
        if (v->ty->kind == TY_FUNC) {
            if (!v->isdef || !v->body)
                continue;
            if ((v->isstatic || v->isinline && !v->isextern) && !v->used &&
                strcmp(v->asmname, "main"))
                continue;
            gen_func(v);
            continue;
        }
        if (!v->isdef)
            continue;
        if (v->isstatic && !v->used && !v->isstr && 0)
            continue;
        gen_data(v);
    }
    if (fe_topasm.n) {
        buf_put(dat, fe_topasm.s, fe_topasm.n);
        buf_puts(dat, "\n.text\n");
        fe_topasm.n = 0;
    }
    /* the types first */
    if (tys.n)
        buf_put(ilout, tys.s, tys.n);
    if (body.n)
        buf_put(ilout, body.s, body.n);
    free(body.s);
}
