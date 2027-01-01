/* parse.c: C into a tree. Types, declarations, initializers, expressions, statements, and the
 * values of constant expressions.
 * BSD-3-Clause, (c) 2026-2027 Merecete */
#include "fe.h"

/* ---------- types ---------- */
static Type tv_void = {TY_VOID, 1, 1}, tv_bool = {TY_BOOL, 1, 1, 1}, tv_char = {TY_CHAR, 1, 1},
            tv_schar = {TY_CHAR, 1, 1}, tv_uchar = {TY_CHAR, 1, 1, 1},
            tv_short = {TY_SHORT, 2, 2}, tv_ushort = {TY_SHORT, 2, 2, 1},
            tv_int = {TY_INT, 4, 4}, tv_uint = {TY_INT, 4, 4, 1}, tv_long = {TY_LONG, 8, 8},
            tv_ulong = {TY_LONG, 8, 8, 1}, tv_float = {TY_FLOAT, 4, 4},
            tv_double = {TY_DOUBLE, 8, 8}, tv_ldouble = {TY_DOUBLE, 8, 8, 0, 0, 0, 1};
Type *ty_void = &tv_void, *ty_bool = &tv_bool, *ty_char = &tv_char, *ty_schar = &tv_schar,
     *ty_uchar = &tv_uchar, *ty_short = &tv_short, *ty_ushort = &tv_ushort, *ty_int = &tv_int,
     *ty_uint = &tv_uint, *ty_long = &tv_long, *ty_ulong = &tv_ulong, *ty_float = &tv_float,
     *ty_double = &tv_double, *ty_ldouble = &tv_ldouble;
/* __auto_type: the type of the initializer (a variable of gcc's kind, as C23 auto) */
static Type tv_autotype = {TY_VOID, 1, 1};

static Type *new_type(int kind, int size, int align) {
    Type *t = fe_alloc(sizeof(Type));
    t->kind = kind;
    t->size = size;
    t->align = align;
    return t;
}
Type *ptr_to(Type *base) {
    Type *t = new_type(TY_PTR, 8, 8);
    t->base = base;
    t->uns = 1;
    return t;
}
Type *array_of(Type *base, int len) {
    Type *t = new_type(TY_ARRAY, len < 0 ? 0 : base->size * len, base->align);
    t->base = base;
    t->len = len;
    return t;
}
Type *func_type(Type *ret) {
    Type *t = new_type(TY_FUNC, 1, 1);
    t->ret = ret;
    return t;
}
Type *unqual(Type *t) {
    while (t->origin && (t->cnst || t->vol))
        t = t->origin;
    return t;
}
Type *qualified(Type *t, int cnst, int vol) {
    if (!cnst && !vol)
        return t;
    if ((t->cnst || !cnst) && (t->vol || !vol))
        return t;
    Type *q = fe_alloc(sizeof(Type));
    *q = *t;
    q->cnst = (char)(t->cnst | cnst);
    q->vol = (char)(t->vol | vol);
    Type *o = q->origin = t->origin ? t->origin : t;
    q->quals = NULL;
    if ((is_agg(o) || o->kind == TY_ENUM) && !o->complete) {
        /* const struct S *p; before struct S { ... }: completed together with S */
        q->quals = o->quals;
        o->quals = q;
    }
    return q;
}
/* A struct, union or enum is complete now: so are its qualified copies */
static void complete_quals(Type *t) {
    for (Type *q = t->quals, *nx; q; q = nx) {
        nx = q->quals;
        char c = q->cnst, v = q->vol;
        Type *o = q->origin;
        *q = *t;
        q->cnst = c;
        q->vol = v;
        q->origin = o;
        q->quals = NULL;
    }
    t->quals = NULL;
}
int is_integer(Type *t) {
    int k = t->kind;
    return k == TY_BOOL || k == TY_CHAR || k == TY_SHORT || k == TY_INT || k == TY_LONG ||
           k == TY_ENUM;
}
int is_flonum(Type *t) {
    return t->kind == TY_FLOAT || t->kind == TY_DOUBLE;
}
int is_arith(Type *t) {
    return is_integer(t) || is_flonum(t);
}
int is_ptr(Type *t) {
    return t->kind == TY_PTR || t->kind == TY_ARRAY;
}
int is_scalar(Type *t) {
    return is_arith(t) || t->kind == TY_PTR;
}
int is_agg(Type *t) {
    return t->kind == TY_STRUCT || t->kind == TY_UNION;
}
static Type *root(Type *t) {
    return t->origin ? t->origin : t;
}
int same_type(Type *a, Type *b) {
    if (a == b)
        return 1;
    if (root(a) == root(b))
        return 1;
    if (a->kind != b->kind)
        return 0;
    switch (a->kind) {
    case TY_CHAR: case TY_SHORT: case TY_INT: case TY_LONG:
        return a->uns == b->uns;
    case TY_VOID: case TY_BOOL: case TY_FLOAT: case TY_DOUBLE:
        return 1;
    case TY_PTR:
        return same_type(a->base, b->base);
    case TY_ARRAY:
        return same_type(a->base, b->base) && (a->len == b->len || a->len < 0 || b->len < 0);
    case TY_FUNC: {
        if (!same_type(a->ret, b->ret) || a->variadic != b->variadic)
            return 0;
        Param *p = a->params, *q = b->params;
        for (; p && q; p = p->next, q = q->next)
            if (!same_type(p->ty, q->ty))
                return 0;
        return !p && !q;
    }
    }
    return 0;
}
static Type *enum_type(void) {
    Type *t = new_type(TY_ENUM, 4, 4);
    return t;
}
static Type *struct_type(int kind) {
    Type *t = new_type(kind, 0, 1);
    return t;
}

/* the type both operands of an arithmetic operation get */
static int rank(Type *t) {
    switch (t->kind) {
    case TY_BOOL: return 1;
    case TY_CHAR: return 2;
    case TY_SHORT: return 3;
    case TY_INT: case TY_ENUM: return 4;
    case TY_LONG: return 5;
    }
    return 0;
}
static Type *promoted(Type *t) {
    if (is_integer(t) && rank(t) < 4)
        return ty_int;
    if (t->kind == TY_ENUM)
        return t->uns ? ty_uint : ty_int;
    return t;
}
static Type *common(Type *a, Type *b) {
    if (a->kind == TY_DOUBLE || b->kind == TY_DOUBLE)
        return ty_double;
    if (a->kind == TY_FLOAT || b->kind == TY_FLOAT)
        return ty_float;
    if (is_ptr(a))
        return ptr_to(a->base);
    a = promoted(a);
    b = promoted(b);
    if (a->size != b->size)
        return a->size > b->size ? unqual(a) : unqual(b);
    if (b->uns)
        return a->kind == TY_LONG || b->kind == TY_LONG ? ty_ulong : ty_uint;
    if (a->uns)
        return a->kind == TY_LONG || b->kind == TY_LONG ? ty_ulong : ty_uint;
    return a->kind == TY_LONG || b->kind == TY_LONG ? ty_long : ty_int;
}

/* ---------- names and scopes ---------- */
enum { S_VAR, S_TYPEDEF, S_ENUMC, S_TAG };
typedef struct Sym {
    struct Sym *shadow; /* what the name meant before */
    struct Sym *next;   /* in its scope */
    Name *name;
    int kind;
    Var *var;
    Type *ty;
    i64 val;
} Sym;

typedef struct Scope {
    struct Scope *up;
    Sym *syms;
} Scope;
static Scope *scope;
static int depth;

static void enter(void) {
    Scope *s = fe_alloc(sizeof(Scope));
    s->up = scope;
    scope = s;
    depth++;
}
static void leave(void) {
    for (Sym *s = scope->syms; s; s = s->next) {
        if (s->kind == S_TAG)
            s->name->tag = s->shadow;
        else
            s->name->sym = s->shadow;
    }
    scope = scope->up;
    depth--;
}
static Sym *declare(Name *n, int kind) {
    Sym *s = fe_alloc(sizeof(Sym));
    s->name = n;
    s->kind = kind;
    if (kind == S_TAG) {
        s->shadow = n->tag;
        n->tag = s;
    } else {
        s->shadow = n->sym;
        n->sym = s;
    }
    s->next = scope->syms;
    scope->syms = s;
    return s;
}
static int in_this_scope(Sym *s) {
    for (Sym *x = scope->syms; x; x = x->next)
        if (x == s)
            return 1;
    return 0;
}

/* ---------- the tokens ---------- */
static Tok *tok;
static Var *globals, *globals_last;
static Var *cfn;     /* the function being parsed */
static int nstr;     /* string literals so far */
static int nstatic;  /* local static variables so far */
static int breakok, contok;
static Node *cur_switch;

static void next(void) {
    tok = tok->next;
}
static int is(int p) {
    return tok->kind == T_PUNCT && tok->punct == p;
}
static int accept(int p) {
    if (is(p)) {
        next();
        return 1;
    }
    return 0;
}
static const char *pname(int p) {
    static char b[4];
    switch (p) {
    case P_ARROW: return "->";
    case P_ELLIPSIS: return "...";
    }
    b[0] = (char)p;
    b[1] = 0;
    return b;
}
static void expect(int p) {
    if (!accept(p))
        fe_error(tok, TR("'%s' erwartet", "'%s' expected"), pname(p));
}
static int kw(Tok *t) {
    return t->kind == T_IDENT ? t->name->kw : 0;
}
static int iskw(int k) {
    return kw(tok) == k;
}
static int acceptkw(int k) {
    if (iskw(k)) {
        next();
        return 1;
    }
    return 0;
}
static Name *ident(void) {
    if (tok->kind != T_IDENT || tok->name->kw)
        fe_error(tok, TR("Name erwartet", "identifier expected"));
    Name *n = tok->name;
    next();
    return n;
}

static void add_global(Var *v) {
    if (globals_last)
        globals_last->next = v;
    else
        globals = v;
    globals_last = v;
}

void parse_init(void) {
    static const struct {
        const char *s;
        int k;
    } kws[] = {
        {"void", K_VOID}, {"_Bool", K_BOOL}, {"char", K_CHAR},
        {"short", K_SHORT}, {"int", K_INT}, {"long", K_LONG}, {"float", K_FLOAT},
        {"double", K_DOUBLE}, {"signed", K_SIGNED}, {"unsigned", K_UNSIGNED},
        {"struct", K_STRUCT}, {"union", K_UNION}, {"enum", K_ENUM}, {"typedef", K_TYPEDEF},
        {"static", K_STATIC}, {"extern", K_EXTERN}, {"auto", K_AUTO},
        {"register", K_REGISTER}, {"inline", K_INLINE}, {"const", K_CONST},
        {"volatile", K_VOLATILE}, {"restrict", K_RESTRICT}, {"_Noreturn", K_NORETURN},
        {"_Alignas", K_ALIGNAS}, {"_Alignof", K_ALIGNOF},
        {"_Atomic", K_ATOMIC}, {"_Thread_local", K_THREAD},
        {"__thread", K_THREAD}, {"sizeof", K_SIZEOF}, {"typeof", K_TYPEOF}, {"if", K_IF},
        {"else", K_ELSE}, {"while", K_WHILE}, {"do", K_DO}, {"for", K_FOR},
        {"switch", K_SWITCH}, {"case", K_CASE}, {"default", K_DEFAULT}, {"break", K_BREAK},
        {"continue", K_CONTINUE}, {"goto", K_GOTO}, {"return", K_RETURN},
        {"_Static_assert", K_STATIC_ASSERT},
        {"_Generic", K_GENERIC}, {"asm", K_ASM}, {"__asm__", K_ASM}, {"__asm", K_ASM},
        {"__attribute__", K_ATTRIBUTE}, {"__attribute", K_ATTRIBUTE},
        {"__extension__", K_EXTENSION}, {"_Complex", K_COMPLEX}, {"__int128", K_INT128},
        {"__builtin_va_list", K_BUILTIN_VA_LIST}, {"__auto_type", K_AUTO_TYPE},
    };
    fe_permanent(1);
    for (unsigned i = 0; i < sizeof kws / sizeof kws[0]; i++)
        intern(kws[i].s, (int)strlen(kws[i].s))->kw = kws[i].k;
    fe_permanent(0);
}
void parse_reset(void) {
    globals = globals_last = NULL;
    scope = NULL;
    depth = 0;
    nstr = nstatic = 0;
    cfn = NULL;
}

/* ---------- nodes ---------- */
static Node *new_node(int kind, Tok *t) {
    Node *n = fe_alloc(sizeof(Node));
    n->kind = kind;
    n->tok = t;
    return n;
}
static Node *new_num(i64 v, Type *ty, Tok *t) {
    Node *n = new_node(N_NUM, t);
    n->ival = v;
    n->ty = ty;
    return n;
}
static Node *new_var(Var *v, Tok *t) {
    Node *n = new_node(N_VAR, t);
    n->var = v;
    n->ty = v->ty;
    v->used = 1;
    return n;
}
static Node *new_cast(Node *e, Type *ty) {
    if (e->ty == ty || same_type(e->ty, ty) && e->ty->kind != TY_PTR && !is_agg(ty) &&
                           unqual(e->ty) == unqual(ty))
        return e;
    if (ty->kind == TY_VOID || !is_agg(ty)) {
        Node *n = new_node(N_CAST, e->tok);
        n->l = e;
        n->ty = unqual(ty);
        return n;
    }
    return e;
}

/* an array or a function used as a value: its address */
static Node *rval(Node *e) {
    if (!e->ty)
        return e;
    if (e->ty->kind == TY_ARRAY) {
        Node *n = new_node(N_ADDR, e->tok);
        n->l = e;
        n->ty = ptr_to(e->ty->base);
        if (e->kind == N_VAR)
            e->var->addrtaken = 1;
        return n;
    }
    if (e->ty->kind == TY_FUNC) {
        Node *n = new_node(N_ADDR, e->tok);
        n->l = e;
        n->ty = ptr_to(e->ty);
        return n;
    }
    return e;
}
static Node *promote(Node *e) {
    e = rval(e);
    if (is_integer(e->ty) && (rank(e->ty) < 4 || e->ty->kind == TY_ENUM))
        return new_cast(e, promoted(e->ty));
    return e;
}

static Var *new_lvar(Name *name, Type *ty, Tok *t);
static Var *new_gvar(char *asmname, Type *ty, Tok *t);

/* ---------- attributes ---------- */
typedef struct {
    int packed;
    int align;
    int noreturn;
    char *asmname;
    char *section;
    int used;
    int msabi;
    int nosp; /* no_stack_protector */
} Attr;
/* ms_abi on a declaration: on its function type, also behind pointers */
static Type *apply_msabi(Type *ty, Attr *a) {
    if (!a || !a->msabi)
        return ty;
    if (ty->kind == TY_FUNC) {
        if (ty->msabi)
            return ty;
        Type *t = fe_alloc(sizeof(Type));
        *t = *ty;
        t->msabi = 1;
        return t;
    }
    if (ty->kind == TY_PTR) {
        Type *b = apply_msabi(ty->base, a);
        if (b == ty->base)
            return ty;
        Type *t = fe_alloc(sizeof(Type));
        *t = *ty;
        t->base = b;
        return t;
    }
    return ty;
}

static i64 const_expr(void);
static Node *assign(void);
static Node *cond_expr(void);
static Node *expr(void);

static void attribute(Attr *a) {
    for (;;) {
        if (acceptkw(K_ATTRIBUTE)) {
            expect('(');
            expect('(');
            while (!is(')')) {
                if (tok->kind == T_IDENT) {
                    char *w = tok->name->s;
                    int n = tok->len;
                    /* __packed__ and packed alike */
                    if (n > 4 && w[0] == '_' && w[1] == '_' && w[n - 1] == '_' && w[n - 2] == '_')
                        w += 2, n -= 4;
                    next();
                    if (n == 6 && !strncmp(w, "packed", 6)) {
                        if (a)
                            a->packed = 1;
                    } else if (n == 7 && !strncmp(w, "aligned", 7)) {
                        int al = 16;
                        if (accept('(')) {
                            al = (int)const_expr();
                            expect(')');
                        }
                        if (a && al > a->align)
                            a->align = al;
                    } else if (n == 8 && !strncmp(w, "noreturn", 8)) {
                        if (a)
                            a->noreturn = 1;
                    } else if (n == 18 && !strncmp(w, "no_stack_protector", 18)) {
                        if (a)
                            a->nosp = 1;
                    } else if (n == 4 && !strncmp(w, "used", 4)) {
                        if (a)
                            a->used = 1;
                    } else if (n == 6 && !strncmp(w, "ms_abi", 6)) {
                        if (a)
                            a->msabi = 1;
                    } else if (n == 7 && !strncmp(w, "section", 7)) {
                        expect('(');
                        Buf sb = {0};
                        while (tok->kind == T_STR) {
                            buf_put(&sb, tok->s + 1, tok->len - 2);
                            next();
                        }
                        buf_putc(&sb, 0);
                        expect(')');
                        if (a)
                            a->section = fe_strdup(sb.s);
                        free(sb.s);
                    } else if (accept('(')) {
                        int d = 1;
                        while (d) {
                            if (tok->kind == T_EOF)
                                fe_error(tok, TR("')' fehlt", "missing ')'"));
                            if (is('('))
                                d++;
                            else if (is(')'))
                                d--;
                            next();
                        }
                    }
                } else if (tok->kind == T_EOF) {
                    fe_error(tok, TR("')' fehlt", "missing ')'"));
                } else
                    next();
                accept(',');
            }
            expect(')');
            expect(')');
            continue;
        }
        if (iskw(K_ASM) && a) {
            /* int x __asm__("name"); */
            next();
            expect('(');
            Buf b = {0};
            while (tok->kind == T_STR) {
                buf_put(&b, tok->s + 1, tok->len - 2);
                next();
            }
            expect(')');
            buf_putc(&b, 0);
            a->asmname = fe_strdup(b.s);
            free(b.s);
            continue;
        }
        if (acceptkw(K_EXTENSION))
            continue;
        return;
    }
}

/* ---------- declaration specifiers ---------- */
typedef struct {
    int isTypedef, isStatic, isExtern, isInline, isThread;
    int align;
    Attr attr;
} Spec;

static Type *struct_decl(int kind);
static Type *enum_decl(void);
static Type *declarator(Type *ty, Name **name, Tok **ntok);
static Type *abstract_declarator(Type *ty);
static Type *typeof_type(void);

static int is_typename(Tok *t) {
    if (t->kind != T_IDENT)
        return 0;
    switch (t->name->kw) {
    case K_VOID: case K_BOOL: case K_CHAR: case K_SHORT: case K_INT: case K_LONG: case K_FLOAT:
    case K_DOUBLE: case K_SIGNED: case K_UNSIGNED: case K_STRUCT: case K_UNION: case K_ENUM:
    case K_TYPEDEF: case K_STATIC: case K_EXTERN: case K_AUTO: case K_REGISTER: case K_INLINE:
    case K_CONST: case K_VOLATILE: case K_RESTRICT: case K_NORETURN: case K_ALIGNAS:
    case K_ATOMIC: case K_THREAD: case K_TYPEOF: case K_ATTRIBUTE: case K_EXTENSION:
    case K_COMPLEX: case K_INT128: case K_BUILTIN_VA_LIST: case K_AUTO_TYPE:
        return 1;
    case 0:
        return t->name->sym && t->name->sym->kind == S_TYPEDEF;
    }
    return 0;
}

int is_const_expr(Node *n);
static Type *va_list_type;
static Type *get_va_list(void) {
    if (!va_list_type) {
        /* struct { unsigned gp_offset, fp_offset; void *overflow_arg_area, *reg_save_area; }[1] */
        Type *s = struct_type(TY_STRUCT);
        static const char *nm[] = {"gp_offset", "fp_offset", "overflow_arg_area",
                                   "reg_save_area"};
        Member *head = NULL, **pp = &head;
        int off[] = {0, 4, 8, 16};
        for (int i = 0; i < 4; i++) {
            Member *m = fe_alloc(sizeof(Member));
            m->name = intern(nm[i], (int)strlen(nm[i]));
            m->ty = i < 2 ? ty_uint : ptr_to(ty_void);
            m->offset = off[i];
            *pp = m;
            pp = &m->next;
        }
        s->mem = head;
        s->size = 24;
        s->align = 8;
        s->complete = 1;
        va_list_type = array_of(s, 1);
    }
    return va_list_type;
}

static Type *declspec(Spec *sp) {
    enum {
        VOID = 1 << 0, BOOL = 1 << 2, CHAR = 1 << 4, SHORT = 1 << 6, INT = 1 << 8,
        LONG = 1 << 10, FLOAT = 1 << 12, DOUBLE = 1 << 14, OTHER = 1 << 16, SIGNED = 1 << 17,
        UNSIGNED = 1 << 18
    };
    Type *ty = ty_int;
    int counter = 0, cnst = 0, vol = 0;
    for (;;) {
        if (tok->kind != T_IDENT)
            break;
        int k = tok->name->kw;
        if (k == K_ATTRIBUTE || k == K_EXTENSION) {
            attribute(sp ? &sp->attr : NULL);
            continue;
        }
        if (k == K_TYPEDEF || k == K_STATIC || k == K_EXTERN || k == K_INLINE || k == K_THREAD ||
            k == K_AUTO || k == K_REGISTER || k == K_NORETURN) {
            if (!sp)
                fe_error(tok, TR("Speicherklasse hier nicht erlaubt",
                                 "storage class not allowed here"));
            if (k == K_TYPEDEF)
                sp->isTypedef = 1;
            else if (k == K_STATIC)
                sp->isStatic = 1;
            else if (k == K_EXTERN)
                sp->isExtern = 1;
            else if (k == K_INLINE)
                sp->isInline = 1;
            else if (k == K_THREAD)
                sp->isThread = 1;
            next();
            continue;
        }
        if (k == K_CONST) {
            cnst = 1;
            next();
            continue;
        }
        if (k == K_VOLATILE) {
            vol = 1;
            next();
            continue;
        }
        if (k == K_RESTRICT || k == K_COMPLEX) {
            next();
            continue;
        }
        if (k == K_ATOMIC) {
            next();
            if (accept('(')) {
                ty = abstract_declarator(declspec(NULL));
                expect(')');
                counter += OTHER;
            }
            continue;
        }
        if (k == K_ALIGNAS) {
            next();
            expect('(');
            int al;
            if (is_typename(tok))
                al = abstract_declarator(declspec(NULL))->align;
            else
                al = (int)const_expr();
            expect(')');
            if (sp && al > sp->align)
                sp->align = al;
            continue;
        }
        /* a typedef name counts only where no other type was given */
        Sym *s = tok->name->sym;
        if (!k && !(s && s->kind == S_TYPEDEF))
            break;
        if (!k && counter)
            break;
        if (k == K_AUTO_TYPE) {
            if (counter)
                break;
            next();
            ty = &tv_autotype;
            counter += OTHER;
            continue;
        }
        if (k == K_STRUCT || k == K_UNION || k == K_ENUM || k == K_TYPEOF || !k ||
            k == K_BUILTIN_VA_LIST) {
            if (counter)
                break;
            if (k == K_STRUCT || k == K_UNION) {
                next();
                ty = struct_decl(k == K_STRUCT ? TY_STRUCT : TY_UNION);
            } else if (k == K_ENUM) {
                next();
                ty = enum_decl();
            } else if (k == K_TYPEOF) {
                next();
                ty = typeof_type();
            } else if (k == K_BUILTIN_VA_LIST) {
                next();
                ty = get_va_list();
            } else {
                ty = s->ty;
                next();
            }
            counter += OTHER;
            continue;
        }
        switch (k) {
        case K_VOID: counter += VOID; break;
        case K_BOOL: counter += BOOL; break;
        case K_CHAR: counter += CHAR; break;
        case K_SHORT: counter += SHORT; break;
        case K_INT: counter += INT; break;
        case K_LONG: counter += LONG; break;
        case K_FLOAT: counter += FLOAT; break;
        case K_DOUBLE: counter += DOUBLE; break;
        case K_SIGNED: counter |= SIGNED; break;
        case K_UNSIGNED: counter |= UNSIGNED; break;
        case K_INT128: counter += LONG * 2; break;
        default: goto done;
        }
        switch (counter) {
        case VOID: ty = ty_void; break;
        case BOOL: ty = ty_bool; break;
        case CHAR: ty = ty_char; break;
        case SIGNED + CHAR: ty = ty_schar; break;
        case UNSIGNED + CHAR: ty = ty_uchar; break;
        case SHORT: case SHORT + INT: case SIGNED + SHORT: case SIGNED + SHORT + INT:
            ty = ty_short;
            break;
        case UNSIGNED + SHORT: case UNSIGNED + SHORT + INT: ty = ty_ushort; break;
        case INT: case SIGNED: case SIGNED + INT: ty = ty_int; break;
        case UNSIGNED: case UNSIGNED + INT: ty = ty_uint; break;
        case LONG: case LONG + INT: case LONG + LONG: case LONG + LONG + INT: case SIGNED + LONG:
        case SIGNED + LONG + INT: case SIGNED + LONG + LONG: case SIGNED + LONG + LONG + INT:
            ty = ty_long;
            break;
        case UNSIGNED + LONG: case UNSIGNED + LONG + INT: case UNSIGNED + LONG + LONG:
        case UNSIGNED + LONG + LONG + INT:
            ty = ty_ulong;
            break;
        case FLOAT: ty = ty_float; break;
        case DOUBLE: ty = ty_double; break;
        case LONG + DOUBLE: ty = ty_ldouble; break;
        default:
            fe_error(tok, TR("ungültige Typangabe", "invalid type"));
        }
        next();
    }
done:
    if (sp && sp->attr.align && sp->attr.align > sp->align)
        sp->align = sp->attr.align;
    return qualified(ty, cnst, vol);
}

static Type *typeof_type(void) {
    expect('(');
    Type *ty;
    if (is_typename(tok))
        ty = abstract_declarator(declspec(NULL));
    else
        ty = expr()->ty;
    expect(')');
    return ty;
}

/* ---------- declarators ---------- */
static Type *func_params(Type *ret);
static Type *array_dims(Type *ty);

static Type *pointers(Type *ty) {
    while (accept('*')) {
        int cnst = 0, vol = 0;
        ty = ptr_to(ty);
        for (;;) {
            if (acceptkw(K_CONST))
                cnst = 1;
            else if (acceptkw(K_VOLATILE))
                vol = 1;
            else if (acceptkw(K_RESTRICT) || acceptkw(K_ATOMIC))
                ;
            else if (iskw(K_ATTRIBUTE))
                attribute(NULL);
            else
                break;
        }
        ty = qualified(ty, cnst, vol);
    }
    return ty;
}
/* what follows the name: () or [] */
static Type *suffix(Type *ty) {
    if (is('('))
        return func_params(ty);
    if (is('['))
        return array_dims(ty);
    return ty;
}
static Type *array_dims(Type *ty) {
    expect('[');
    while (acceptkw(K_STATIC) || acceptkw(K_CONST) || acceptkw(K_RESTRICT) ||
           acceptkw(K_VOLATILE))
        ;
    if (accept(']')) {
        ty = suffix(ty);
        return array_of(ty, -1);
    }
    if (is('*') && tok->next->kind == T_PUNCT && tok->next->punct == ']') {
        next();
        next();
        ty = suffix(ty);
        return array_of(ty, -1);
    }
    Node *len = cond_expr();
    expect(']');
    ty = suffix(ty);
    if (len->kind == N_NUM || ty->kind != TY_ARRAY || !ty->vlalen) {
        /* a constant length? */
        extern int is_const_expr(Node * n);
        if (is_const_expr(len) && !ty->vlalen) {
            i64 n = const_eval(len);
            if (n < 0)
                fe_error(len->tok, TR("negative Feldgröße", "negative array size"));
            return array_of(ty, (int)n);
        }
    }
    /* a variable-length array */
    Type *t = array_of(ty, -1);
    t->vlalen = len;
    return t;
}

/* the parameters of a function type */
static Type *func_params(Type *ret) {
    expect('(');
    Type *t = func_type(ret);
    if (accept(')')) {
        t->oldstyle = 1;
        return t;
    }
    if (iskw(K_VOID) && tok->next->kind == T_PUNCT && tok->next->punct == ')') {
        next();
        next();
        return t;
    }
    Param head, *cur = &head;
    head.next = NULL;
    /* K&R: f(a, b) - names only */
    if (tok->kind == T_IDENT && !is_typename(tok)) {
        t->oldstyle = 1;
        while (!is(')')) {
            Param *p = fe_alloc(sizeof(Param));
            p->name = ident();
            p->ty = ty_int;
            cur = cur->next = p;
            if (!accept(','))
                break;
        }
        expect(')');
        t->params = head.next;
        return t;
    }
    while (!is(')')) {
        if (accept(P_ELLIPSIS)) {
            t->variadic = 1;
            break;
        }
        Spec sp = {0};
        Type *pt = declspec(&sp);
        Name *pn = NULL;
        Tok *ntok;
        pt = apply_msabi(declarator(pt, &pn, &ntok), &sp.attr);
        attribute(NULL);
        /* arrays and functions as parameters are pointers */
        if (pt->kind == TY_ARRAY) {
            Type *q = ptr_to(pt->base);
            q->vlalen = NULL;
            pt = q;
        } else if (pt->kind == TY_FUNC)
            pt = ptr_to(pt);
        Param *p = fe_alloc(sizeof(Param));
        p->name = pn;
        p->ty = pt;
        cur = cur->next = p;
        if (!accept(','))
            break;
    }
    expect(')');
    t->params = head.next;
    return t;
}

/* a declarator: the type around a name (or without a name) */
static Type *declarator(Type *ty, Name **name, Tok **ntok) {
    ty = pointers(ty);
    attribute(NULL);
    if (is('(') && !is_typename(tok->next) &&
        !(tok->next->kind == T_PUNCT && tok->next->punct == ')')) {
        /* ( declarator ) suffix: the inner one applies last */
        Tok *start = tok;
        Type dummy;
        memset(&dummy, 0, sizeof dummy);
        next();
        declarator(&dummy, name, ntok);
        expect(')');
        ty = suffix(ty);
        Tok *after = tok;
        tok = start->next;
        ty = declarator(ty, name, ntok);
        expect(')');
        tok = after;
        return ty;
    }
    if (ntok)
        *ntok = tok;
    if (tok->kind == T_IDENT && !tok->name->kw) {
        *name = tok->name;
        next();
    } else if (name)
        *name = NULL;
    attribute(NULL);
    return suffix(ty);
}
static Type *abstract_declarator(Type *ty) {
    Name *n = NULL;
    return declarator(ty, &n, NULL);
}
static Type *typename_(void) {
    return abstract_declarator(declspec(NULL));
}

/* ---------- struct, union, enum ---------- */
static Member *find_member(Type *ty, Name *n, int *off) {
    for (Member *m = ty->mem; m; m = m->next) {
        if (m->name == n) {
            *off = m->offset;
            return m;
        }
        if (!m->name && is_agg(m->ty)) {
            int o;
            Member *x = find_member(m->ty, n, &o);
            if (x) {
                *off = m->offset + o;
                return x;
            }
        }
    }
    return NULL;
}

static int align_to(int n, int a) {
    return a <= 1 ? n : (n + a - 1) / a * a;
}

static void layout(Type *t, int packed) {
    int bits = 0, maxal = 1;
    if (t->kind == TY_UNION) {
        int size = 0;
        for (Member *m = t->mem; m; m = m->next) {
            int al = packed ? 1 : m->ty->align;
            if (m->bitw >= 0 && al > maxal)
                maxal = al;
            m->offset = 0;
            m->bitoff = 0;
            int sz = m->bitw > 0 ? (m->bitw + 7) / 8 : m->ty->size;
            if (sz > size)
                size = sz;
        }
        t->align = maxal;
        t->size = align_to(size, maxal);
        return;
    }
    for (Member *m = t->mem; m; m = m->next) {
        int al = packed ? 1 : m->ty->align;
        if (m->bitw > 0) {
            int unit = m->ty->size * 8;
            /* where it does not fit in the unit it would begin in, the next unit */
            if (!packed && bits / unit != (bits + m->bitw - 1) / unit)
                bits = align_to(bits, unit);
            m->offset = bits / unit * m->ty->size;
            m->bitoff = bits - m->offset * 8;
            if (packed) {
                m->offset = bits / 8;
                m->bitoff = bits % 8;
            }
            bits += m->bitw;
            if (al > maxal)
                maxal = al;
            continue;
        }
        if (m->bitw == 0 && m->name == NULL && m->tok && m->ty && 0)
            ;
        if (m->bitw < 0) { /* int : 0 - to the next unit */
            bits = align_to(bits, m->ty->size * 8);
            continue;
        }
        bits = align_to(bits, al * 8);
        m->offset = bits / 8;
        if (m->ty->kind == TY_ARRAY && m->ty->len < 0) { /* the flexible array at the end */
            t->flexible = 1;
            if (al > maxal)
                maxal = al;
            continue;
        }
        bits += m->ty->size * 8;
        if (al > maxal)
            maxal = al;
    }
    t->align = maxal;
    t->size = align_to((bits + 7) / 8, maxal);
}

static Type *struct_decl(int kind) {
    Attr a = {0};
    attribute(&a);
    Name *tag = NULL;
    Tok *tagtok = tok;
    if (tok->kind == T_IDENT && !tok->name->kw)
        tag = ident();
    if (tag && !is('{')) {
        /* a reference: the type known, or a new incomplete one */
        Sym *s = tag->tag;
        if (s && s->ty->kind == kind)
            return s->ty;
        Type *t = struct_type(kind);
        t->tag = tag;
        declare(tag, S_TAG)->ty = t;
        return t;
    }
    expect('{');
    Type *t;
    if (tag && tag->tag && in_this_scope(tag->tag) && tag->tag->ty->kind == kind &&
        !tag->tag->ty->complete)
        t = tag->tag->ty; /* struct x; ... struct x { ... } */
    else {
        if (tag && tag->tag && in_this_scope(tag->tag) && tag->tag->ty->complete)
            fe_error(tagtok, TR("%s ist schon definiert", "redefinition of %s"), tag->s);
        t = struct_type(kind);
        t->tag = tag;
        if (tag)
            declare(tag, S_TAG)->ty = t;
    }
    Member head, *cur = &head;
    head.next = NULL;
    while (!accept('}')) {
        if (iskw(K_STATIC_ASSERT)) {
            next();
            expect('(');
            i64 v = const_expr();
            if (accept(','))
                while (tok->kind == T_STR)
                    next();
            expect(')');
            expect(';');
            if (!v)
                fe_error(tok, TR("static_assert schlägt fehl", "static assertion failed"));
            continue;
        }
        Spec sp = {0};
        Type *base = declspec(&sp);
        if (accept(';')) {
            /* an anonymous struct or union inside */
            if (is_agg(base)) {
                Member *m = fe_alloc(sizeof(Member));
                m->ty = base;
                cur = cur->next = m;
            }
            continue;
        }
        for (int first = 1; !accept(';'); first = 0) {
            if (!first)
                expect(',');
            Member *m = fe_alloc(sizeof(Member));
            m->tok = tok;
            if (is(':')) {
                m->ty = base;
                m->name = NULL;
            } else
                m->ty = apply_msabi(declarator(base, &m->name, NULL), &sp.attr);
            if (accept(':')) {
                int w = (int)const_expr();
                m->bitw = w ? w : -1;
                if (!w)
                    m->name = NULL;
            }
            attribute(&sp.attr);
            if (sp.align) {
                Type *q = fe_alloc(sizeof(Type));
                *q = *m->ty;
                q->align = sp.align;
                q->origin = m->ty->origin ? m->ty->origin : m->ty;
                m->ty = q;
            }
            cur = cur->next = m;
        }
    }
    attribute(&a);
    t->mem = head.next;
    layout(t, a.packed);
    if (a.align > t->align) {
        t->align = a.align;
        t->size = align_to(t->size, t->align);
    }
    t->complete = 1;
    t->packed = a.packed;
    complete_quals(t);
    return t;
}

static Type *enum_decl(void) {
    attribute(NULL);
    Name *tag = NULL;
    if (tok->kind == T_IDENT && !tok->name->kw)
        tag = ident();
    Type *fixed = NULL;
    if (accept(':'))
        fixed = typename_();
    if (tag && !is('{')) {
        Sym *s = tag->tag;
        if (s && s->ty->kind == TY_ENUM)
            return s->ty;
        Type *t = enum_type();
        declare(tag, S_TAG)->ty = t;
        return t;
    }
    expect('{');
    Type *t = enum_type();
    if (tag)
        declare(tag, S_TAG)->ty = t;
    i64 v = 0, minv = 0, maxv = 0;
    while (!accept('}')) {
        Name *n = ident();
        attribute(NULL);
        if (accept('='))
            v = const_expr();
        Sym *s = declare(n, S_ENUMC);
        s->ty = t;
        s->val = v;
        if (v < minv)
            minv = v;
        if (v > maxv)
            maxv = v;
        v++;
        if (!accept(','))
            {
                expect('}');
                break;
            }
    }
    attribute(NULL);
    if (fixed) {
        t->size = fixed->size;
        t->align = fixed->align;
        t->uns = fixed->uns;
    } else if (maxv > 0x7fffffff || minv < -0x80000000ll) {
        t->size = t->align = 8;
        t->kind = TY_LONG;
    } else if (maxv > 0x7fffffff) {
        t->uns = 1;
    }
    t->complete = 1;
    complete_quals(t);
    return t;
}

/* ---------- variables ---------- */
static Var *new_lvar(Name *name, Type *ty, Tok *t) {
    Var *v = fe_alloc(sizeof(Var));
    v->name = name;
    v->ty = ty;
    v->tok = t;
    v->local = 1;
    v->align = ty->align;
    v->vol = ty->vol;
    if (name)
        declare(name, S_VAR)->var = v;
    if (cfn) {
        v->next = cfn->locals;
        cfn->locals = v;
    }
    return v;
}
static Var *new_gvar(char *asmname, Type *ty, Tok *t) {
    Var *v = fe_alloc(sizeof(Var));
    v->asmname = asmname;
    v->ty = ty;
    v->tok = t;
    v->align = ty->align;
    add_global(v);
    return v;
}
/* a hidden local, for a value that needs a place */
static Var *tmp_lvar(Type *ty, Tok *t) {
    return new_lvar(NULL, ty, t);
}
static Var *string_var(char *bytes, int len, Type *ty, Tok *t) {
    Var *v = new_gvar(fe_format(".Ls%d", nstr++), ty, t);
    v->isstatic = 1;
    v->isdef = 1;
    v->isstr = 1;
    v->data = fe_alloc(ty->size + 1);
    memcpy(v->data, bytes, len < ty->size ? len : ty->size);
    return v;
}

/* ---------- initializers ---------- */
typedef struct Init {
    Type *ty;
    Tok *tok;
    Node *expr;
    struct Init *kids, *last, *next;
    i64 idx;     /* array: the index; struct: the place of the member */
    Member *mem;
    int moff;    /* the offset of the member (anonymous members inside included) */
} Init;

static Init *new_init(Type *ty, Tok *t) {
    Init *i = fe_alloc(sizeof(Init));
    i->ty = ty;
    i->tok = t;
    return i;
}
/* the child at idx (made if needed); later ones replace earlier */
static Init *child(Init *in, i64 idx, Type *ty, Member *m, int moff) {
    if (!in->last || in->last->idx < idx) {
        Init *c = new_init(ty, tok);
        c->idx = idx;
        c->mem = m;
        c->moff = moff;
        if (in->last)
            in->last->next = c;
        else
            in->kids = c;
        in->last = c;
        return c;
    }
    Init **pp = &in->kids;
    while (*pp && (*pp)->idx < idx)
        pp = &(*pp)->next;
    if (*pp && (*pp)->idx == idx) {
        Init *c = new_init(ty, tok);
        c->idx = idx;
        c->mem = m;
        c->moff = moff;
        c->next = (*pp)->next;
        if (in->last == *pp)
            in->last = c;
        *pp = c;
        return c;
    }
    Init *c = new_init(ty, tok);
    c->idx = idx;
    c->mem = m;
    c->moff = moff;
    c->next = *pp;
    *pp = c;
    return c;
}
/* a union keeps one */
static Init *union_child(Init *in, Member *m, int moff) {
    Init *c = new_init(m->ty, tok);
    c->mem = m;
    c->moff = moff;
    in->kids = in->last = c;
    return c;
}

/* the members of a struct in order, the unnamed ones that are not structs left out */
static Member *nth_member(Type *ty, int n) {
    int i = 0;
    for (Member *m = ty->mem; m; m = m->next) {
        if (!m->name && !is_agg(m->ty))
            continue;
        if (i++ == n)
            return m;
    }
    return NULL;
}
static int member_index(Type *ty, Member *want) {
    int i = 0;
    for (Member *m = ty->mem; m; m = m->next) {
        if (!m->name && !is_agg(m->ty))
            continue;
        if (m == want)
            return i;
        i++;
    }
    return -1;
}

static Node *pending; /* an expression read already, for the first scalar of a list */

static int is_string_init(Type *ty, Node *e) {
    if (ty->kind != TY_ARRAY || !e || e->kind != N_VAR || !e->var->isstr)
        return 0;
    Type *b = ty->base;
    return is_integer(b) && b->size == e->ty->base->size;
}
static int is_str_tok(void) {
    return tok->kind == T_STR;
}

static void init_list(Init *in, int braced);
static void init_value(Init *in);

/* a designator inside a braced list: .name or [index], maybe more of them */
static Init *designate(Init *in, i64 *pos) {
    Init *cur = in;
    Init *first = NULL;
    for (;;) {
        Type *ty = cur->ty;
        if (accept('[')) {
            if (ty->kind != TY_ARRAY)
                fe_error(tok, TR("[ ] nur bei Feldern", "array designator for a non-array"));
            i64 lo = const_expr(), hi = lo;
            if (accept(P_ELLIPSIS))
                hi = const_expr();
            expect(']');
            if (ty->len >= 0 && hi >= ty->len)
                fe_error(tok, TR("Index außerhalb des Feldes", "array index out of range"));
            Init *c = NULL;
            if (lo != hi) {
                /* [lo ... hi] = value: the value for each */
                Tok *start = tok;
                for (i64 k = lo; k <= hi; k++) {
                    tok = start;
                    c = child(cur, k, ty->base, NULL, 0);
                    if (is('[') || is('.')) {
                        Init *d = designate(c, NULL);
                        (void)d;
                    } else {
                        accept('=');
                        init_value(c);
                    }
                }
                if (!first && pos)
                    *pos = hi;
                return NULL;
            }
            c = child(cur, lo, ty->base, NULL, 0);
            if (!first) {
                first = c;
                if (pos)
                    *pos = lo;
            }
            cur = c;
        } else if (accept('.')) {
            if (!is_agg(ty))
                fe_error(tok, TR(". nur bei struct/union", "member designator for a non-struct"));
            Name *n = ident();
            /* the member, maybe in an anonymous struct inside */
            Member *m = NULL;
            for (Member *x = ty->mem; x; x = x->next)
                if (x->name == n)
                    m = x;
            Init *c;
            if (!m) {
                int off;
                Member *deep = find_member(ty, n, &off);
                if (!deep)
                    fe_error(tok, TR("kein Element %s", "no member %s"), n->s);
                /* go through the anonymous member that holds it */
                for (Member *x = ty->mem; x; x = x->next)
                    if (!x->name && is_agg(x->ty)) {
                        int o;
                        if (find_member(x->ty, n, &o)) {
                            m = x;
                            break;
                        }
                    }
                c = ty->kind == TY_UNION ? union_child(cur, m, 0)
                                         : child(cur, member_index(ty, m), m->ty, m, m->offset);
                if (!first) {
                    first = c;
                    if (pos)
                        *pos = ty->kind == TY_UNION ? 0 : member_index(ty, m);
                }
                /* as if .anon.name */
                cur = c;
                {
                    /* find n in cur->ty */
                    Member *mm = NULL;
                    for (Member *x = cur->ty->mem; x; x = x->next)
                        if (x->name == n)
                            mm = x;
                    if (mm) {
                        c = cur->ty->kind == TY_UNION
                                ? union_child(cur, mm, mm->offset)
                                : child(cur, member_index(cur->ty, mm), mm->ty, mm, mm->offset);
                        cur = c;
                    } else {
                        /* deeper still: rare; take the first anonymous level only */
                        fe_error(tok, TR("Bezeichner zu tief verschachtelt",
                                         "designator nested too deeply"));
                    }
                }
                continue;
            }
            c = ty->kind == TY_UNION ? union_child(cur, m, m->offset)
                                     : child(cur, member_index(ty, m), m->ty, m, m->offset);
            if (!first) {
                first = c;
                if (pos)
                    *pos = ty->kind == TY_UNION ? 0 : member_index(ty, m);
            }
            cur = c;
        } else
            break;
    }
    accept('=');
    init_value(cur);
    return first;
}

/* the value of one element: braced, a string, an expression or a list without braces */
static void init_value(Init *in) {
    Type *ty = in->ty;
    if (is('{') && !pending) {
        next();
        if (!is_agg(ty) && ty->kind != TY_ARRAY) {
            /* { x } for a scalar */
            if (is('}')) {
                next();
                in->expr = new_num(0, ty_int, tok);
                return;
            }
            init_value(in);
            accept(',');
            while (!accept('}'))
                next();
            return;
        }
        init_list(in, 1);
        expect('}');
        return;
    }
    if (ty->kind == TY_ARRAY || is_agg(ty)) {
        Node *e = pending;
        if (!e && !(ty->kind == TY_ARRAY && !is_str_tok()))
            e = assign();
        if (e && is_string_init(ty, e)) {
            pending = NULL;
            in->expr = e;
            return;
        }
        if (e && is_agg(ty) && is_agg(e->ty) && same_type(unqual(e->ty), unqual(ty))) {
            pending = NULL;
            in->expr = e;
            return;
        }
        /* braces left out: the elements come from the list around */
        pending = e;
        init_list(in, 0);
        return;
    }
    Node *e = pending ? pending : assign();
    pending = NULL;
    in->expr = e;
}

/* the elements of an array, struct or union */
static void init_list(Init *in, int braced) {
    Type *ty = in->ty;
    i64 pos = 0;
    int isarr = ty->kind == TY_ARRAY;
    for (int first = 1;; first = 0) {
        if (braced && is('}'))
            break;
        if (!first && !pending) {
            /* the comma between elements; without braces the list around decides */
            if (!braced) {
                if (!is(','))
                    break;
                Tok *t2 = tok->next;
                if (t2->kind == T_PUNCT && (t2->punct == '}' || t2->punct == '.' ||
                                            t2->punct == '['))
                    break;
                if (isarr && ty->len >= 0 && pos >= ty->len)
                    break;
                if (!isarr && ty->kind == TY_UNION)
                    break;
                if (!isarr && !nth_member(ty, (int)pos))
                    break;
                next();
            } else {
                if (!accept(','))
                    break;
                if (is('}'))
                    break;
            }
        }
        if (braced && !pending && (is('[') || is('.'))) {
            designate(in, &pos);
            pos++;
            continue;
        }
        if (isarr) {
            if (ty->len >= 0 && pos >= ty->len) {
                if (!braced)
                    break;
                /* too many: read and drop */
                Init dummy;
                memset(&dummy, 0, sizeof dummy);
                dummy.ty = ty->base;
                init_value(&dummy);
                fe_warn(tok, TR("zu viele Werte für das Feld", "excess elements in array"));
                pos++;
                continue;
            }
            Init *c = child(in, pos, ty->base, NULL, 0);
            init_value(c);
            pos++;
            continue;
        }
        Member *m = ty->kind == TY_UNION ? (pos == 0 ? nth_member(ty, 0) : NULL)
                                         : nth_member(ty, (int)pos);
        if (!m) {
            if (!braced)
                break;
            Init dummy;
            memset(&dummy, 0, sizeof dummy);
            dummy.ty = ty_int;
            init_value(&dummy);
            fe_warn(tok, TR("zu viele Werte", "excess elements in initializer"));
            pos++;
            continue;
        }
        Init *c = ty->kind == TY_UNION ? union_child(in, m, m->offset)
                                       : child(in, pos, m->ty, m, m->offset);
        init_value(c);
        pos++;
        if (!braced && ty->kind == TY_UNION)
            break;
    }
}

/* the whole initializer of an object; an array of unknown size gets its size */
static Init *initializer(Type **pty) {
    Type *ty = *pty;
    Init *in = new_init(ty, tok);
    pending = NULL;
    init_value(in);
    if (ty->kind == TY_ARRAY && ty->len < 0) {
        i64 n = 0;
        if (in->expr && is_string_init(ty, in->expr))
            n = in->expr->ty->len;
        else
            for (Init *c = in->kids; c; c = c->next)
                if (c->idx + 1 > n)
                    n = c->idx + 1;
        Type *t = array_of(ty->base, (int)n);
        in->ty = t;
        *pty = t;
    }
    return in;
}

/* ---------- initializers of locals: statements ---------- */
static Node *new_binary(int kind, Node *l, Node *r, Tok *t);
static Node *new_assign(Node *l, Node *r, Tok *t);
static Node *ptr_add(Node *p, Node *i, Tok *t);
static Node *member_node(Node *base, Member *m, int off, Tok *t);
static Node *deref(Node *p, Tok *t);

static Node *stmts_head, *stmts_last;
static void add_stmt(Node *n) {
    Node *s = new_node(N_EXPR, n->tok);
    s->l = n;
    if (stmts_last)
        stmts_last->next = s;
    else
        stmts_head = s;
    stmts_last = s;
}
static void local_init(Node *lv, Init *in) {
    Type *ty = in->ty;
    if (in->expr) {
        if (ty->kind == TY_ARRAY && is_string_init(ty, in->expr)) {
            /* a string into a char array: a copy of it with the size of the array (padded) */
            Var *s = in->expr->var;
            if (s->ty->size != ty->size) {
                Var *p = string_var(s->data, s->ty->size, ty, in->tok);
                s = p;
            }
            add_stmt(new_assign(lv, new_var(s, in->tok), in->tok));
            return;
        }
        add_stmt(new_assign(lv, in->expr, in->tok));
        return;
    }
    for (Init *c = in->kids; c; c = c->next) {
        Node *e;
        if (ty->kind == TY_ARRAY)
            e = deref(ptr_add(rval(lv), new_num(c->idx, ty_long, c->tok), c->tok), c->tok);
        else
            e = member_node(lv, c->mem, c->mem->offset, c->tok);
        local_init(e, c);
    }
}
/* is the initializer all of the object, so it need not be zeroed first? only simple cases */
static int covers(Init *in) {
    if (in->expr)
        return 1;
    Type *ty = in->ty;
    if (ty->kind == TY_ARRAY) {
        i64 n = 0;
        for (Init *c = in->kids; c; c = c->next) {
            if (c->idx != n || !covers(c))
                return 0;
            n++;
        }
        return n == ty->len;
    }
    if (ty->kind == TY_UNION)
        return in->kids && in->kids->mem->ty->size == ty->size && !in->kids->mem->bitw &&
               covers(in->kids);
    int end = 0;
    Init *c = in->kids;
    for (Member *m = ty->mem; m; m = m->next) {
        if (!m->name && !is_agg(m->ty))
            return 0;
        if (m->bitw || m->offset != end || !c || c->mem != m || !covers(c))
            return 0;
        end = m->offset + m->ty->size;
        c = c->next;
    }
    return end == ty->size;
}
static Node *lower_local_init(Var *v, Init *in, Tok *t) {
    stmts_head = stmts_last = NULL;
    Node *lv = new_var(v, t);
    if (!is_scalar(in->ty) && !covers(in)) {
        Node *z = new_node(N_MEMZERO, t);
        z->var = v;
        z->ty = ty_void;
        add_stmt(z);
    }
    local_init(lv, in);
    Node *b = new_node(N_BLOCK, t);
    b->body = stmts_head;
    return b;
}

/* ---------- initializers of globals: bytes and relocations ---------- */
static i64 eval_reloc(Node *n, char **sym);
static double feval(Node *n);
static Reloc *rel_head, *rel_last;

static void write_int(char *buf, int size, i64 v) {
    for (int i = 0; i < size; i++)
        buf[i] = (char)(v >> (8 * i));
}
static void global_init(char *buf, int off, Init *in, Member *bitm) {
    Type *ty = in->ty;
    if (in->expr) {
        Node *e = in->expr;
        if (ty->kind == TY_ARRAY && is_string_init(ty, e)) {
            int n = e->ty->size < ty->size ? e->ty->size : ty->size;
            memcpy(buf + off, e->var->data, n);
            return;
        }
        if (is_agg(ty) || ty->kind == TY_ARRAY) {
            /* a struct from a compound literal or a constant variable */
            if (e->kind == N_VAR && e->var->data && !e->var->local) {
                memcpy(buf + off, e->var->data, ty->size);
                for (Reloc *r = e->var->rel; r; r = r->next) {
                    Reloc *x = fe_alloc(sizeof(Reloc));
                    *x = *r;
                    x->offset += off;
                    x->next = NULL;
                    if (rel_last)
                        rel_last->next = x;
                    else
                        rel_head = x;
                    rel_last = x;
                }
                return;
            }
            fe_error(e->tok, TR("Startwert ist keine Konstante", "initializer is not constant"));
        }
        if (is_flonum(ty)) {
            double d = feval(e);
            if (ty->kind == TY_FLOAT) {
                float f = (float)d;
                memcpy(buf + off, &f, 4);
            } else
                memcpy(buf + off, &d, 8);
            return;
        }
        char *sym = NULL;
        i64 v = eval_reloc(e, &sym);
        if (bitm) {
            u64 mask = bitm->bitw >= 64 ? ~0ull : ((1ull << bitm->bitw) - 1);
            u64 unit = 0;
            int us = bitm->ty->size;
            memcpy(&unit, buf + off, us);
            unit |= ((u64)v & mask) << bitm->bitoff;
            memcpy(buf + off, &unit, us);
            return;
        }
        if (sym) {
            if (ty->size != 8)
                fe_error(e->tok, TR("Adresse passt nicht in %d Bytes", "address does not fit in %d bytes"),
                         ty->size);
            Reloc *r = fe_alloc(sizeof(Reloc));
            r->offset = off;
            r->sym = sym;
            r->addend = v;
            if (rel_last)
                rel_last->next = r;
            else
                rel_head = r;
            rel_last = r;
            return;
        }
        if (ty->kind == TY_BOOL)
            v = v != 0;
        write_int(buf + off, ty->size, v);
        return;
    }
    for (Init *c = in->kids; c; c = c->next) {
        if (ty->kind == TY_ARRAY)
            global_init(buf, off + (int)c->idx * ty->base->size, c, NULL);
        else
            global_init(buf, off + c->mem->offset, c, c->mem->bitw > 0 ? c->mem : NULL);
    }
}
static void gvar_init(Var *v, Init *in) {
    int size = v->ty->size;
    /* a flexible array at the end of a struct takes what it is given */
    if (v->ty->kind == TY_STRUCT && v->ty->flexible && in->last) {
        Member *m = in->last->mem;
        if (m && m->ty->kind == TY_ARRAY && m->ty->len < 0) {
            i64 n = 0;
            for (Init *c = in->last->kids; c; c = c->next)
                if (c->idx + 1 > n)
                    n = c->idx + 1;
            if (in->last->expr && is_string_init(m->ty, in->last->expr))
                n = in->last->expr->ty->len;
            int need = m->offset + (int)n * m->ty->base->size;
            if (need > size)
                size = need;
            Type *t = fe_alloc(sizeof(Type));
            *t = *v->ty;
            t->size = size;
            t->origin = v->ty->origin ? v->ty->origin : v->ty;
            v->ty = t;
        }
    }
    v->data = fe_alloc(size + 8);
    rel_head = rel_last = NULL;
    global_init(v->data, 0, in, NULL);
    v->rel = rel_head;
}

/* ---------- building expressions ---------- */
static Node *new_binary(int kind, Node *l, Node *r, Tok *t) {
    Node *n = new_node(kind, t);
    n->l = l;
    n->r = r;
    return n;
}
static int is_lvalue(Node *n) {
    switch (n->kind) {
    case N_VAR: case N_DEREF: case N_MEMBER:
        return 1;
    case N_COMMA:
        return n->r && is_lvalue(n->r) && n->r->kind == N_VAR && !n->r->var->name;
    }
    return 0;
}
static void need_lvalue(Node *n) {
    if (!is_lvalue(n))
        fe_error(n->tok, TR("kein L-Wert (nicht zuweisbar)", "not an lvalue"));
}
static Node *arith(int kind, Node *l, Node *r, Tok *t) {
    l = rval(l);
    r = rval(r);
    if (!is_arith(l->ty) || !is_arith(r->ty))
        fe_error(t, TR("ungültige Operanden", "invalid operands"));
    if ((kind == N_MOD || kind == N_AND || kind == N_OR || kind == N_XOR) &&
        (!is_integer(l->ty) || !is_integer(r->ty)))
        fe_error(t, TR("ganze Zahlen erwartet", "integer operands expected"));
    Type *ty = common(l->ty, r->ty);
    Node *n = new_binary(kind, new_cast(l, ty), new_cast(r, ty), t);
    n->ty = ty;
    return n;
}
static Node *shift(int kind, Node *l, Node *r, Tok *t) {
    l = promote(l);
    r = promote(r);
    if (!is_integer(l->ty) || !is_integer(r->ty))
        fe_error(t, TR("ganze Zahlen erwartet", "integer operands expected"));
    Node *n = new_binary(kind, l, r, t);
    n->ty = l->ty;
    return n;
}
/* the size of what a pointer points to, as an expression (variable for a VLA) */
static Node *elem_size(Type *base, Tok *t) {
    if (base->kind == TY_ARRAY && base->vlasize) {
        Node *n = new_var(base->vlasize, t);
        return n;
    }
    int sz = base->kind == TY_VOID || base->kind == TY_FUNC ? 1 : base->size;
    return new_num(sz, ty_long, t);
}
static Node *ptr_add(Node *p, Node *i, Tok *t) {
    p = rval(p);
    i = new_cast(promote(i), ty_long);
    Node *sz = elem_size(p->ty->base, t);
    Node *off = i;
    if (!(sz->kind == N_NUM && sz->ival == 1)) {
        off = new_binary(N_MUL, i, sz, t);
        off->ty = ty_long;
    }
    Node *n = new_binary(N_ADD, p, off, t);
    n->ty = p->ty;
    return n;
}
static Node *add(Node *l, Node *r, Tok *t) {
    l = rval(l);
    r = rval(r);
    if (is_arith(l->ty) && is_arith(r->ty))
        return arith(N_ADD, l, r, t);
    if (l->ty->kind == TY_PTR && is_integer(r->ty))
        return ptr_add(l, r, t);
    if (r->ty->kind == TY_PTR && is_integer(l->ty))
        return ptr_add(r, l, t);
    fe_error(t, TR("ungültige Operanden für +", "invalid operands to +"));
    return NULL;
}
static Node *sub(Node *l, Node *r, Tok *t) {
    l = rval(l);
    r = rval(r);
    if (is_arith(l->ty) && is_arith(r->ty))
        return arith(N_SUB, l, r, t);
    if (l->ty->kind == TY_PTR && is_integer(r->ty)) {
        Node *neg = new_binary(N_NEG, new_cast(promote(r), ty_long), NULL, t);
        neg->ty = ty_long;
        return ptr_add(l, neg, t);
    }
    if (l->ty->kind == TY_PTR && r->ty->kind == TY_PTR) {
        Node *d = new_binary(N_SUB, new_cast(l, ty_long), new_cast(r, ty_long), t);
        d->ty = ty_long;
        Node *sz = elem_size(l->ty->base, t);
        if (sz->kind == N_NUM && sz->ival == 1)
            return d;
        Node *n = new_binary(N_DIV, d, sz, t);
        n->ty = ty_long;
        return n;
    }
    fe_error(t, TR("ungültige Operanden für -", "invalid operands to -"));
    return NULL;
}
static Node *compare(int kind, Node *l, Node *r, Tok *t) {
    l = rval(l);
    r = rval(r);
    if (is_arith(l->ty) && is_arith(r->ty)) {
        Type *ty = common(l->ty, r->ty);
        l = new_cast(l, ty);
        r = new_cast(r, ty);
    } else {
        /* pointers, and pointers with 0 */
        if (!is_scalar(l->ty) || !is_scalar(r->ty))
            fe_error(t, TR("ungültige Operanden für den Vergleich", "invalid operands to comparison"));
        l = new_cast(l, ty_ulong);
        r = new_cast(r, ty_ulong);
    }
    Node *n = new_binary(kind, l, r, t);
    n->ty = ty_int;
    return n;
}
static Node *to_bool_operand(Node *n) {
    n = rval(n);
    if (!is_scalar(n->ty))
        fe_error(n->tok, TR("Wert ohne Wahrheitswert (Skalar erwartet)", "scalar expected"));
    return n;
}
static Node *new_assign(Node *l, Node *r, Tok *t) {
    r = rval(r);
    if (l->ty->kind == TY_ARRAY && r->kind == N_ADDR && r->l->ty->kind == TY_ARRAY)
        r = r->l; /* arrays: only as the copy of a string into a char array */
    Node *n = new_binary(N_ASSIGN, l, NULL, t);
    if (is_agg(l->ty) || l->ty->kind == TY_ARRAY) {
        if (!(is_agg(r->ty) || r->ty->kind == TY_ARRAY) || r->ty->size != l->ty->size &&
                                                              !(l->ty->kind == TY_ARRAY))
            fe_error(t, TR("unverträgliche Typen bei der Zuweisung", "incompatible types in assignment"));
        n->r = r;
    } else {
        if (is_agg(r->ty))
            fe_error(t, TR("unverträgliche Typen bei der Zuweisung", "incompatible types in assignment"));
        n->r = new_cast(r, l->ty);
    }
    n->ty = l->ty;
    return n;
}
static Node *deref(Node *p, Tok *t) {
    p = rval(p);
    if (p->ty->kind != TY_PTR)
        fe_error(t, TR("* braucht einen Zeiger", "dereferencing a non-pointer"));
    if (p->ty->base->kind == TY_VOID)
        fe_error(t, TR("void * kann nicht gelesen werden", "dereferencing a void pointer"));
    if (p->kind == N_ADDR && p->l->ty->kind == TY_FUNC)
        return p->l;
    Node *n = new_binary(N_DEREF, p, NULL, t);
    n->ty = p->ty->base;
    return n;
}
static Node *addr_of(Node *e, Tok *t) {
    if (e->ty->kind == TY_FUNC) {
        Node *n = new_binary(N_ADDR, e, NULL, t);
        n->ty = ptr_to(e->ty);
        return n;
    }
    if (e->kind == N_MEMBER && e->mem->bitw > 0)
        fe_error(t, TR("& bei einem Bitfeld", "address of a bit field"));
    if (e->kind == N_DEREF)
        return new_cast(e->l, ptr_to(e->ty));
    need_lvalue(e);
    if (e->kind == N_VAR)
        e->var->addrtaken = 1;
    Node *n = new_binary(N_ADDR, e, NULL, t);
    n->ty = ptr_to(e->ty);
    return n;
}
static Node *member_node(Node *base, Member *m, int off, Tok *t) {
    Node *n = new_binary(N_MEMBER, base, NULL, t);
    n->mem = m;
    n->ival = off;
    n->ty = qualified(m->ty, base->ty->cnst, base->ty->vol);
    if (base->kind == N_VAR && base->var)
        ; /* a member of a local struct: the struct stays in memory anyway */
    return n;
}
static Node *member_of(Node *base, Name *n, Tok *t) {
    if (!is_agg(base->ty))
        fe_error(t, TR("kein struct/union", "not a struct or union"));
    if (!base->ty->complete)
        fe_error(t, TR("unvollständiger Typ", "incomplete type"));
    int off;
    Member *m = find_member(base->ty, n, &off);
    if (!m)
        fe_error(t, TR("kein Element namens %s", "no member named %s"), n->s);
    return member_node(base, m, off, t);
}

/* ---------- literals ---------- */
static Node *number(Tok *t) {
    char *s = t->s, *e = s + t->len;
    /* an integer? */
    int isfloat = 0;
    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
        for (char *p = s + 2; p < e; p++)
            if (*p == '.' || *p == 'p' || *p == 'P')
                isfloat = 1;
    } else {
        for (char *p = s; p < e; p++)
            if (*p == '.' || *p == 'e' || *p == 'E')
                isfloat = 1;
    }
    if (isfloat) {
        char *buf = fe_strndup(s, t->len);
        char *end;
        double v = strtod(buf, &end);
        Type *ty = ty_double;
        for (; *end; end++) {
            if (*end == 'f' || *end == 'F')
                ty = ty_float;
            else if (*end == 'l' || *end == 'L')
                ty = ty_ldouble;
            else
                fe_error(t, TR("ungültige Zahl", "invalid number"));
        }
        Node *n = new_node(N_FNUM, t);
        n->fval = ty == ty_float ? (double)(float)v : v;
        n->ty = ty;
        return n;
    }
    int base = 10;
    char *p = s;
    if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X'))
        base = 16, p += 2;
    else if (p[0] == '0' && (p[1] == 'b' || p[1] == 'B'))
        base = 2, p += 2;
    else if (p[0] == '0')
        base = 8;
    u64 v = 0;
    int digits = 0;
    for (; p < e; p++) {
        int c = *p, d;
        if (c == '\'')
            continue;
        if (c >= '0' && c <= '9')
            d = c - '0';
        else if (c >= 'a' && c <= 'f')
            d = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F')
            d = c - 'A' + 10;
        else
            break;
        if (d >= base)
            break;
        v = v * base + d;
        digits++;
    }
    int u = 0, l = 0;
    for (; p < e; p++) {
        if (*p == 'u' || *p == 'U')
            u = 1;
        else if (*p == 'l' || *p == 'L')
            l++;
        else
            fe_error(t, TR("ungültige Zahl", "invalid number"));
    }
    if (!digits && base != 8)
        fe_error(t, TR("ungültige Zahl", "invalid number"));
    Type *ty;
    if (base == 10) {
        if (u)
            ty = !l && v <= 0xffffffffull ? ty_uint : ty_ulong;
        else if (!l && v <= 0x7fffffff)
            ty = ty_int;
        else if (v <= 0x7fffffffffffffffull)
            ty = ty_long;
        else
            ty = ty_ulong;
    } else {
        if (u)
            ty = !l && v <= 0xffffffffull ? ty_uint : ty_ulong;
        else if (!l && v <= 0x7fffffff)
            ty = ty_int;
        else if (!l && v <= 0xffffffffull)
            ty = ty_uint;
        else if (v <= 0x7fffffffffffffffull)
            ty = ty_long;
        else
            ty = ty_ulong;
    }
    return new_num((i64)v, ty, t);
}

static Node *string_lit(void) {
    Tok *start = tok;
    /* the encoding: the widest prefix of the pieces */
    int enc = 0; /* 0 char, 'L' wchar (int), 'u' char16, 'U' char32 */
    for (Tok *t = tok; t->kind == T_STR; t = t->next) {
        if (t->s[0] == 'L' || t->s[0] == 'U' || t->s[0] == 'u' && t->s[1] != '8')
            enc = t->s[0];
    }
    Buf b = {0};
    int n = 0;
    int unit = enc == 0 ? 1 : enc == 'u' ? 2 : 4;
    while (tok->kind == T_STR) {
        char *p = tok->s;
        while (*p != '"')
            p++;
        p++;
        char *e = tok->s + tok->len - 1;
        while (p < e) {
            if (!enc) {
                unsigned c = fe_escape(&p, 0, tok);
                buf_putc(&b, (int)c);
                n++;
            } else {
                unsigned c = fe_escape(&p, 1, tok);
                if (unit == 2 && c > 0xffff) { /* a surrogate pair */
                    c -= 0x10000;
                    unsigned short h = (unsigned short)(0xD800 + (c >> 10)),
                                   lo = (unsigned short)(0xDC00 + (c & 0x3ff));
                    buf_put(&b, (char *)&h, 2);
                    buf_put(&b, (char *)&lo, 2);
                    n += 2;
                } else {
                    buf_put(&b, (char *)&c, unit);
                    n++;
                }
            }
        }
        next();
    }
    int zero = 0;
    buf_put(&b, (char *)&zero, unit);
    n++;
    Type *et = enc == 0 ? ty_char : enc == 'u' ? ty_ushort : enc == 'U' ? ty_uint : ty_int;
    Type *ty = array_of(et, n);
    Var *v = string_var(b.s, (int)b.n, ty, start);
    free(b.s);
    return new_var(v, start);
}

/* ---------- expressions ---------- */
static Node *cast_expr(void);
static Node *unary(void);
static Node *postfix(Node *n);
static Node *compound_stmt(void);
static Node *funcall(Node *fn, Tok *t);
static Init *initializer(Type **pty);
static Node *declaration_stmt(Type *base, Spec *sp);

static Node *comma_expr(Node *l, Node *r, Tok *t) {
    Node *n = new_binary(N_COMMA, l, r, t);
    n->ty = r->ty;
    return n;
}

/* (type){ ... }: a compound literal */
static Node *compound_literal(Type *ty, Tok *t) {
    if (!cfn || depth == 0) {
        Var *v = new_gvar(fe_format(".Lc%d", nstatic++), ty, t);
        v->isstatic = 1;
        v->isdef = 1;
        Init *in = initializer(&v->ty);
        gvar_init(v, in);
        return new_var(v, t);
    }
    Var *v = tmp_lvar(ty, t);
    Init *in = initializer(&v->ty);
    v->align = v->ty->align;
    Node *init = lower_local_init(v, in, t);
    Node *se = new_node(N_STMTEXPR, t);
    se->body = init;
    se->ty = ty_void;
    return comma_expr(se, new_var(v, t), t);
}

static Node *primary(void);

static Node *cast_expr(void) {
    if (is('(') && is_typename(tok->next)) {
        Tok *t = tok;
        next();
        Type *ty = typename_();
        expect(')');
        if (is('{'))
            return postfix(compound_literal(ty, t));
        Node *e = cast_expr();
        e = rval(e);
        if (ty->kind == TY_VOID) {
            Node *n = new_binary(N_CAST, e, NULL, t);
            n->ty = ty_void;
            return n;
        }
        if (is_agg(ty)) {
            if (is_agg(e->ty) && same_type(unqual(e->ty), unqual(ty)))
                return e;
            fe_error(t, TR("ungültige Umwandlung", "invalid cast"));
        }
        if (!is_scalar(e->ty))
            fe_error(t, TR("ungültige Umwandlung", "invalid cast"));
        Node *n = new_binary(N_CAST, e, NULL, t);
        n->ty = unqual(ty);
        return n;
    }
    return unary();
}

static Node *incdec(Node *e, int pre, int d, Tok *t) {
    need_lvalue(e);
    if (!is_scalar(e->ty))
        fe_error(t, TR("++/-- braucht eine Zahl oder einen Zeiger", "++/-- needs a number or a pointer"));
    Node *n = new_binary(pre ? N_PREINC : N_POSTINC, e, NULL, t);
    n->op = d;
    n->ty = e->ty;
    if (e->ty->kind == TY_PTR)
        n->r = elem_size(e->ty->base, t);
    return n;
}

static Node *sizeof_node(Type *ty, Tok *t) {
    if (ty->kind == TY_ARRAY && ty->vlasize)
        return new_var(ty->vlasize, t);
    if (ty->kind == TY_ARRAY && ty->vlalen)
        fe_error(t, TR("sizeof eines variablen Feldes hier nicht möglich", "sizeof of a variable-length array not possible here"));
    if ((is_agg(ty) || ty->kind == TY_ENUM) && !ty->complete && ty->size == 0)
        fe_error(t, TR("sizeof eines unvollständigen Typs", "sizeof of an incomplete type"));
    if (ty->kind == TY_ARRAY && ty->len < 0)
        fe_error(t, TR("sizeof eines Feldes ohne Größe", "sizeof of an array without a size"));
    return new_num(ty->kind == TY_VOID || ty->kind == TY_FUNC ? 1 : ty->size, ty_ulong, t);
}

static Node *unary(void) {
    Tok *t = tok;
    if (accept('+'))
        return promote(cast_expr());
    if (accept('-')) {
        Node *e = promote(cast_expr());
        if (!is_arith(e->ty))
            fe_error(t, TR("- braucht eine Zahl", "unary - needs a number"));
        Node *n = new_binary(N_NEG, e, NULL, t);
        n->ty = e->ty;
        return n;
    }
    if (accept('!')) {
        Node *e = to_bool_operand(cast_expr());
        Node *n = new_binary(N_NOT, e, NULL, t);
        n->ty = ty_int;
        return n;
    }
    if (accept('~')) {
        Node *e = promote(cast_expr());
        if (!is_integer(e->ty))
            fe_error(t, TR("~ braucht eine ganze Zahl", "~ needs an integer"));
        Node *n = new_binary(N_BITNOT, e, NULL, t);
        n->ty = e->ty;
        return n;
    }
    if (accept('*')) {
        Node *e = cast_expr();
        if (e->ty->kind == TY_FUNC)
            return e;
        return deref(e, t);
    }
    if (accept('&'))
        return addr_of(cast_expr(), t);
    if (accept(P_INC))
        return incdec(unary(), 1, 1, t);
    if (accept(P_DEC))
        return incdec(unary(), 1, -1, t);
    if (accept(P_AND)) {
        /* &&label: labels as values are not supported */
        fe_error(t, TR("&&Marke wird nicht unterstützt", "&&label is not supported"));
    }
    if (acceptkw(K_SIZEOF)) {
        if (is('(') && is_typename(tok->next)) {
            next();
            Type *ty = typename_();
            expect(')');
            if (is('{')) {
                Node *e = postfix(compound_literal(ty, t));
                return sizeof_node(e->ty, t);
            }
            return sizeof_node(ty, t);
        }
        Node *e = unary();
        if (e->kind == N_VAR && e->var->ty->kind == TY_ARRAY && e->var->ty->vlasize)
            return new_var(e->var->ty->vlasize, t);
        return sizeof_node(e->ty, t);
    }
    if (acceptkw(K_ALIGNOF)) {
        Type *ty;
        if (is('(') && is_typename(tok->next)) {
            next();
            ty = typename_();
            expect(')');
        } else
            ty = unary()->ty;
        return new_num(ty->align, ty_ulong, t);
    }
    if (acceptkw(K_EXTENSION))
        return cast_expr();
    return postfix(primary());
}

static Node *postfix(Node *n) {
    for (;;) {
        Tok *t = tok;
        if (accept('[')) {
            Node *i = expr();
            expect(']');
            n = deref(add(n, i, t), t);
            continue;
        }
        if (accept('(')) {
            n = funcall(n, t);
            continue;
        }
        if (accept('.')) {
            n = member_of(n, ident(), t);
            continue;
        }
        if (accept(P_ARROW)) {
            n = member_of(deref(n, t), ident(), t);
            continue;
        }
        if (accept(P_INC)) {
            n = incdec(n, 0, 1, t);
            continue;
        }
        if (accept(P_DEC)) {
            n = incdec(n, 0, -1, t);
            continue;
        }
        return n;
    }
}

/* default argument promotions: float becomes double, small integers int */
static Node *default_promote(Node *e) {
    e = rval(e);
    if (e->ty->kind == TY_FLOAT)
        return new_cast(e, ty_double);
    if (is_integer(e->ty))
        return promote(e);
    return e;
}

static Node *funcall(Node *fn, Tok *t) {
    fn = rval(fn);
    if (fn->ty->kind != TY_PTR || fn->ty->base->kind != TY_FUNC)
        fe_error(t, TR("keine Funktion", "not a function"));
    Type *fty = fn->ty->base;
    Node head, *cur = &head;
    head.next = NULL;
    Param *p = fty->params;
    while (!is(')')) {
        if (cur != &head)
            expect(',');
        Node *a = assign();
        if (p && !fty->oldstyle) {
            a = rval(a);
            if (is_agg(p->ty)) {
                if (!is_agg(a->ty))
                    fe_error(a->tok, TR("Argument passt nicht", "argument type mismatch"));
            } else {
                if (is_agg(a->ty))
                    fe_error(a->tok, TR("Argument passt nicht", "argument type mismatch"));
                a = new_cast(a, p->ty);
            }
            p = p->next;
        } else {
            if (!fty->variadic && !fty->oldstyle && !p && fty->params)
                fe_error(a->tok, TR("zu viele Argumente", "too many arguments"));
            a = default_promote(a);
        }
        cur = cur->next = a;
    }
    expect(')');
    if (p && !fty->oldstyle)
        fe_error(t, TR("zu wenige Argumente", "too few arguments"));
    Node *n = new_node(N_CALL, t);
    n->l = fn;
    n->next = NULL;
    n->body = head.next; /* the arguments */
    n->fty = fty;
    n->ty = fty->ret;
    if (is_agg(n->ty))
        n->tmp = tmp_lvar(n->ty, t); /* the place of the returned struct */
    return n;
}

static Node *binop(int minp);
static int binprec(Tok *t, int *kind) {
    if (t->kind != T_PUNCT)
        return -1;
    switch (t->punct) {
    case '*': *kind = N_MUL; return 10;
    case '/': *kind = N_DIV; return 10;
    case '%': *kind = N_MOD; return 10;
    case '+': *kind = N_ADD; return 9;
    case '-': *kind = N_SUB; return 9;
    case P_SHL: *kind = N_SHL; return 8;
    case P_SHR: *kind = N_SHR; return 8;
    case '<': *kind = N_LT; return 7;
    case '>': *kind = -N_LT; return 7;
    case P_LE: *kind = N_LE; return 7;
    case P_GE: *kind = -N_LE; return 7;
    case P_EQ: *kind = N_EQ; return 6;
    case P_NE: *kind = N_NE; return 6;
    case '&': *kind = N_AND; return 5;
    case '^': *kind = N_XOR; return 4;
    case '|': *kind = N_OR; return 3;
    case P_AND: *kind = N_LOGAND; return 2;
    case P_OR: *kind = N_LOGOR; return 1;
    }
    return -1;
}
static Node *make_binary(int kind, Node *l, Node *r, Tok *t) {
    switch (kind) {
    case N_ADD: return add(l, r, t);
    case N_SUB: return sub(l, r, t);
    case N_MUL: case N_DIV: case N_MOD: case N_AND: case N_OR: case N_XOR:
        return arith(kind, l, r, t);
    case N_SHL: case N_SHR: return shift(kind, l, r, t);
    case N_LT: case N_LE: case N_EQ: case N_NE: return compare(kind, l, r, t);
    case -N_LT: return compare(N_LT, r, l, t);
    case -N_LE: return compare(N_LE, r, l, t);
    case N_LOGAND: case N_LOGOR: {
        Node *n = new_binary(kind, to_bool_operand(l), to_bool_operand(r), t);
        n->ty = ty_int;
        return n;
    }
    }
    return NULL;
}
static Node *binop(int minp) {
    Node *l = cast_expr();
    for (;;) {
        int kind;
        int p = binprec(tok, &kind);
        if (p < minp)
            return l;
        Tok *t = tok;
        next();
        Node *r = binop(p + 1);
        l = make_binary(kind, l, r, t);
    }
}

static Type *cond_type(Node *a, Node *b, Tok *t) {
    Type *x = a->ty, *y = b->ty;
    if (is_arith(x) && is_arith(y))
        return common(x, y);
    if (x->kind == TY_VOID || y->kind == TY_VOID)
        return ty_void;
    if (is_agg(x) && is_agg(y))
        return x;
    if (x->kind == TY_PTR && y->kind == TY_PTR) {
        if (x->base->kind == TY_VOID)
            return y->base->kind == TY_VOID ? x : x;
        return x;
    }
    if (x->kind == TY_PTR)
        return x;
    if (y->kind == TY_PTR)
        return y;
    fe_error(t, TR("unverträgliche Typen in ?:", "incompatible types in ?:"));
    return NULL;
}

static Node *cond_expr(void) {
    Node *c = binop(1);
    if (!is('?'))
        return c;
    Tok *t = tok;
    next();
    c = to_bool_operand(c);
    Node *a;
    if (is(':')) /* GNU: c ?: b */
        a = NULL;
    else
        a = rval(expr());
    expect(':');
    Node *b = rval(cond_expr());
    if (!a) {
        /* c ?: b: c once */
        Var *v = tmp_lvar(c->ty, t);
        Node *set = new_assign(new_var(v, t), c, t);
        Node *n = new_node(N_COND, t);
        n->cond = new_var(v, t);
        Type *ty = cond_type(c, b, t);
        n->then = new_cast(new_var(v, t), ty);
        n->els = new_cast(b, ty);
        n->ty = ty;
        return comma_expr(set, n, t);
    }
    Type *ty = cond_type(a, b, t);
    Node *n = new_node(N_COND, t);
    n->cond = c;
    n->then = ty->kind == TY_VOID || is_agg(ty) ? a : new_cast(a, ty);
    n->els = ty->kind == TY_VOID || is_agg(ty) ? b : new_cast(b, ty);
    n->ty = ty;
    return n;
}

static Node *assign(void) {
    Node *l = cond_expr();
    Tok *t = tok;
    if (accept('=')) {
        need_lvalue(l);
        return new_assign(l, assign(), t);
    }
    int op = 0;
    if (t->kind == T_PUNCT) {
        switch (t->punct) {
        case P_ADDEQ: op = N_ADD; break;
        case P_SUBEQ: op = N_SUB; break;
        case P_MULEQ: op = N_MUL; break;
        case P_DIVEQ: op = N_DIV; break;
        case P_MODEQ: op = N_MOD; break;
        case P_ANDEQ: op = N_AND; break;
        case P_OREQ: op = N_OR; break;
        case P_XOREQ: op = N_XOR; break;
        case P_SHLEQ: op = N_SHL; break;
        case P_SHREQ: op = N_SHR; break;
        }
    }
    if (!op)
        return l;
    next();
    need_lvalue(l);
    Node *r = rval(assign());
    Node *n = new_binary(N_OPASSIGN, l, NULL, t);
    n->op = op;
    n->ty = l->ty;
    if (l->ty->kind == TY_PTR) {
        if ((op != N_ADD && op != N_SUB) || !is_integer(r->ty))
            fe_error(t, TR("ungültige Operanden", "invalid operands"));
        Node *i = new_cast(promote(r), ty_long);
        Node *sz = elem_size(l->ty->base, t);
        if (!(sz->kind == N_NUM && sz->ival == 1)) {
            i = new_binary(N_MUL, i, sz, t);
            i->ty = ty_long;
        }
        n->r = i;
        n->fty = ty_long;
        return n;
    }
    if (!is_arith(l->ty) || !is_arith(r->ty))
        fe_error(t, TR("ungültige Operanden", "invalid operands"));
    if (op == N_SHL || op == N_SHR) {
        n->fty = promoted(l->ty);
        n->r = promote(r);
    } else {
        n->fty = common(l->ty, r->ty);
        n->r = new_cast(r, n->fty);
    }
    return n;
}

static Node *expr(void) {
    Node *n = assign();
    while (is(',')) {
        Tok *t = tok;
        next();
        n = comma_expr(n, assign(), t);
    }
    return n;
}

/* ---------- builtins ---------- */
static Node *builtin_node(int op, Node *a, Type *ty, Tok *t) {
    Node *n = new_node(N_BUILTIN, t);
    n->op = op;
    n->l = a;
    n->ty = ty;
    return n;
}
enum { BI_BSWAP16 = 1, BI_BSWAP32, BI_BSWAP64, BI_CLZ, BI_CLZL, BI_CTZ, BI_CTZL, BI_POPCOUNT,
       BI_POPCOUNTL, BI_TRAP, BI_UNREACHABLE };

static Node *call_named(char *name, Node *args, Type *ret, Tok *t);

static Node *builtin_call(Name *nm, Tok *t) {
    char *s = nm->s;
    if (strncmp(s, "__builtin_", 10))
        return NULL;
    char *b = s + 10;
    if (!strcmp(b, "va_start")) {
        expect('(');
        Node *ap = assign();
        if (accept(','))
            assign();
        expect(')');
        if (!cfn || !cfn->ty->variadic)
            fe_error(t, TR("va_start außerhalb einer variadischen Funktion", "va_start outside a variadic function"));
        Node *n = new_node(N_VASTART, t);
        n->l = rval(ap);
        n->ty = ty_void;
        return n;
    }
    if (!strcmp(b, "va_end")) {
        expect('(');
        Node *ap = assign();
        expect(')');
        Node *n = new_binary(N_CAST, rval(ap), NULL, t);
        n->ty = ty_void;
        return n;
    }
    if (!strcmp(b, "va_copy")) {
        expect('(');
        Node *d = rval(assign());
        expect(',');
        Node *s2 = rval(assign());
        expect(')');
        Type *st = get_va_list()->base;
        return new_assign(deref(new_cast(d, ptr_to(st)), t), deref(new_cast(s2, ptr_to(st)), t), t);
    }
    if (!strcmp(b, "va_arg")) {
        expect('(');
        Node *ap = rval(assign());
        expect(',');
        Type *ty = typename_();
        expect(')');
        Node *n = new_node(N_VAARG, t);
        n->l = ap;
        n->ty = ty;
        if (is_agg(ty))
            n->tmp = tmp_lvar(ty, t);
        return n;
    }
    if (!strcmp(b, "offsetof")) {
        expect('(');
        Type *ty = typename_();
        expect(',');
        i64 off = 0;
        Type *cur = ty;
        for (int first = 1;; first = 0) {
            if (first || accept('.')) {
                Name *n = ident();
                int o;
                if (!is_agg(cur))
                    fe_error(t, TR("kein struct", "not a struct"));
                Member *m = find_member(cur, n, &o);
                if (!m)
                    fe_error(t, TR("kein Element %s", "no member %s"), n->s);
                off += o;
                cur = m->ty;
            } else if (accept('[')) {
                i64 i = const_expr();
                expect(']');
                if (cur->kind != TY_ARRAY)
                    fe_error(t, TR("kein Feld", "not an array"));
                off += i * cur->base->size;
                cur = cur->base;
            } else
                break;
        }
        expect(')');
        return new_num(off, ty_ulong, t);
    }
    if (!strcmp(b, "types_compatible_p")) {
        expect('(');
        Type *x = typename_();
        expect(',');
        Type *y = typename_();
        expect(')');
        return new_num(same_type(unqual(x), unqual(y)), ty_int, t);
    }
    if (!strcmp(b, "expect") || !strcmp(b, "expect_with_probability") ||
        !strcmp(b, "assume_aligned")) {
        expect('(');
        Node *e = assign();
        while (accept(','))
            assign();
        expect(')');
        return e;
    }
    if (!strcmp(b, "constant_p")) {
        expect('(');
        Node *e = assign();
        expect(')');
        extern int is_const_expr(Node * n);
        return new_num(is_const_expr(e), ty_int, t);
    }
    if (!strcmp(b, "alloca")) {
        expect('(');
        Node *e = new_cast(rval(assign()), ty_ulong);
        expect(')');
        Node *n = new_node(N_ALLOCA, t);
        n->l = e;
        n->ty = ptr_to(ty_void);
        return n;
    }
    if (!strcmp(b, "huge_val") || !strcmp(b, "inf") || !strcmp(b, "huge_valf") ||
        !strcmp(b, "inff") || !strcmp(b, "nan") || !strcmp(b, "nanf")) {
        expect('(');
        if (!is(')'))
            assign();
        expect(')');
        Node *n = new_node(N_FNUM, t);
        n->fval = b[0] == 'n' ? 0.0 / 0.0 : 1.0 / 0.0;
        n->ty = b[strlen(b) - 1] == 'f' ? ty_float : ty_double;
        return n;
    }
    static const struct {
        const char *n;
        int op;
        Type **arg, **ret;
    } ops[] = {
        {"bswap16", BI_BSWAP16, &ty_ushort, &ty_ushort}, {"bswap32", BI_BSWAP32, &ty_uint, &ty_uint},
        {"bswap64", BI_BSWAP64, &ty_ulong, &ty_ulong}, {"clz", BI_CLZ, &ty_uint, &ty_int},
        {"clzl", BI_CLZL, &ty_ulong, &ty_int}, {"clzll", BI_CLZL, &ty_ulong, &ty_int},
        {"ctz", BI_CTZ, &ty_uint, &ty_int}, {"ctzl", BI_CTZL, &ty_ulong, &ty_int},
        {"ctzll", BI_CTZL, &ty_ulong, &ty_int}, {"popcount", BI_POPCOUNT, &ty_uint, &ty_int},
        {"popcountl", BI_POPCOUNTL, &ty_ulong, &ty_int},
        {"popcountll", BI_POPCOUNTL, &ty_ulong, &ty_int},
    };
    for (unsigned i = 0; i < sizeof ops / sizeof ops[0]; i++)
        if (!strcmp(b, ops[i].n)) {
            expect('(');
            Node *e = new_cast(rval(assign()), *ops[i].arg);
            expect(')');
            return builtin_node(ops[i].op, e, *ops[i].ret, t);
        }
    if (!strcmp(b, "trap") || !strcmp(b, "unreachable")) {
        expect('(');
        expect(')');
        return builtin_node(!strcmp(b, "trap") ? BI_TRAP : BI_UNREACHABLE, NULL, ty_void, t);
    }
    if (!strcmp(b, "add_overflow") || !strcmp(b, "sub_overflow") || !strcmp(b, "mul_overflow")) {
        /* the result as wide as possible, then: does it fit where it goes? */
        expect('(');
        Node *x = promote(assign());
        expect(',');
        Node *y = promote(assign());
        expect(',');
        Node *res = rval(assign());
        expect(')');
        if (res->ty->kind != TY_PTR || !is_integer(res->ty->base))
            fe_error(t, TR("Zeiger auf ganze Zahl erwartet", "pointer to integer expected"));
        Type *rt = res->ty->base;
        Var *pv = tmp_lvar(res->ty, t);
        Node *setp = new_assign(new_var(pv, t), res, t);
        Node *call = call_named(b[0] == 'a' ? "__vx_add_ovf" : b[0] == 's' ? "__vx_sub_ovf" : "__vx_mul_ovf",
                                NULL, ty_int, t);
        /* __vx_*_ovf(long x, int xuns, long y, int yuns, void *res, int size, int uns) */
        Node *a[7];
        a[0] = new_cast(x, ty_long);
        a[1] = new_num(x->ty->uns, ty_int, t);
        a[2] = new_cast(y, ty_long);
        a[3] = new_num(y->ty->uns, ty_int, t);
        a[4] = new_cast(new_var(pv, t), ptr_to(ty_void));
        a[5] = new_num(rt->size, ty_int, t);
        a[6] = new_num(rt->uns || rt->kind == TY_BOOL, ty_int, t);
        for (int i = 0; i < 6; i++)
            a[i]->next = a[i + 1];
        call->body = a[0];
        return comma_expr(setp, call, t);
    }
    return NULL;
}

static Var *declare_func(Name *name, Type *ty, Spec *sp, Tok *t);

/* a call of a function by its name, as if declared int name() */
static Node *call_named(char *name, Node *args, Type *ret, Tok *t) {
    Name *n = intern(name, (int)strlen(name));
    Var *v;
    if (n->sym && n->sym->kind == S_VAR)
        v = n->sym->var;
    else {
        Type *ft = func_type(ret);
        ft->oldstyle = 1;
        Spec sp = {0};
        sp.isExtern = 1;
        Scope *save = scope;
        while (scope->up)
            scope = scope->up;
        v = declare_func(n, ft, &sp, t);
        scope = save;
    }
    Node *c = new_node(N_CALL, t);
    c->l = rval(new_var(v, t));
    c->body = args;
    c->fty = v->ty;
    c->ty = ret;
    return c;
}

static Node *generic_sel(Tok *t) {
    expect('(');
    Node *ctrl = rval(assign());
    Type *ct = unqual(ctrl->ty);
    if (ct->kind == TY_FLOAT || ct->kind == TY_DOUBLE || is_integer(ct) || ct->kind == TY_PTR)
        ;
    Node *res = NULL, *dflt = NULL;
    while (accept(',')) {
        if (acceptkw(K_DEFAULT)) {
            expect(':');
            dflt = assign();
            continue;
        }
        Type *ty = typename_();
        expect(':');
        Node *e = assign();
        if (!res && same_type(unqual(ty), ct) && unqual(ty)->uns == ct->uns &&
            unqual(ty)->ld == ct->ld)
            res = e;
    }
    expect(')');
    if (!res)
        res = dflt;
    if (!res)
        fe_error(t, TR("_Generic: kein passender Typ", "_Generic: no matching type"));
    return res;
}

static Node *primary(void) {
    Tok *t = tok;
    if (is('(') && tok->next->kind == T_PUNCT && tok->next->punct == '{') {
        /* ({ ... }): a statement expression */
        next();
        Node *body = compound_stmt();
        expect(')');
        Node *n = new_node(N_STMTEXPR, t);
        n->body = body;
        n->ty = ty_void;
        Node *last = body->body;
        while (last && last->next)
            last = last->next;
        if (last && last->kind == N_EXPR)
            n->ty = last->l->ty;
        return n;
    }
    if (accept('(')) {
        Node *e = expr();
        expect(')');
        return e;
    }
    if (t->kind == T_NUM) {
        next();
        return number(t);
    }
    if (t->kind == T_CHAR) {
        next();
        int uns;
        i64 v = fe_char_value(t, &uns);
        Type *ty = ty_int;
        if (t->s[0] == 'u' && t->s[1] == '\'')
            ty = ty_ushort, v &= 0xffff;
        else if (t->s[0] == 'U')
            ty = ty_uint, v &= 0xffffffff;
        return new_num(v, ty, t);
    }
    if (t->kind == T_STR)
        return string_lit();
    if (iskw(K_GENERIC)) {
        next();
        return generic_sel(t);
    }
    if (t->kind == T_IDENT && !t->name->kw) {
        Name *n = t->name;
        next();
        Node *bi = builtin_call(n, t);
        if (bi)
            return bi;
        Sym *s = n->sym;
        if (s && s->kind == S_VAR)
            return new_var(s->var, t);
        if (s && s->kind == S_ENUMC)
            return new_num(s->val, ty_int, t);
        if (!strcmp(n->s, "__func__") || !strcmp(n->s, "__FUNCTION__") ||
            !strcmp(n->s, "__PRETTY_FUNCTION__")) {
            if (!cfn)
                fe_error(t, TR("__func__ außerhalb einer Funktion", "__func__ outside a function"));
            char *fn = cfn->name->s;
            Var *v = string_var(fn, (int)strlen(fn), array_of(ty_char, (int)strlen(fn) + 1), t);
            return new_var(v, t);
        }
        int lib = 0; /* __builtin_setjmp and __builtin_longjmp: those of the C library */
        if (!strncmp(n->s, "__builtin_", 10) && is('(')) {
            /* __builtin_foo: foo */
            Name *plain = intern(n->s + 10, n->len - 10);
            if (plain->sym && plain->sym->kind == S_VAR)
                return new_var(plain->sym->var, t);
            n = plain;
            lib = !strcmp(n->s, "setjmp") || !strcmp(n->s, "longjmp");
        }
        if (is('(')) {
            /* not declared: int name() (C89) */
            if (lib)
                ;
            else if (strcmp(n->s, "alloca"))
                fe_warn(t, TR("Funktion %s nicht deklariert", "implicit declaration of function %s"),
                        n->s);
            else {
                next();
                Node *e = new_cast(rval(assign()), ty_ulong);
                expect(')');
                Node *a = new_node(N_ALLOCA, t);
                a->l = e;
                a->ty = ptr_to(ty_void);
                return a;
            }
            Type *ft = func_type(ty_int);
            ft->oldstyle = 1;
            Spec sp = {0};
            sp.isExtern = 1;
            Scope *save = scope;
            while (scope->up)
                scope = scope->up;
            Var *v = declare_func(n, ft, &sp, t);
            scope = save;
            return new_var(v, t);
        }
        fe_error(t, TR("%s ist nicht deklariert", "%s undeclared"), n->s);
    }
    fe_error(t, TR("Ausdruck erwartet", "expression expected"));
    return NULL;
}

/* ---------- declarations of globals and functions ---------- */
static Var *declare_func(Name *name, Type *ty, Spec *sp, Tok *t) {
    Var *v = name->global;
    if (v && v->ty->kind == TY_FUNC) {
        /* declared before: the prototype wins over f() */
        if (v->ty->oldstyle && !ty->oldstyle)
            v->ty = ty;
        if (sp && sp->isStatic)
            v->isstatic = 1;
        if (sp && sp->isInline)
            v->isinline = 1;
    } else {
        if (v)
            fe_error(t, TR("%s ist schon als Variable deklariert", "%s redeclared as a function"),
                     name->s);
        v = new_gvar(sp && sp->attr.asmname ? sp->attr.asmname : name->s, ty, t);
        v->name = name;
        v->isstatic = sp && sp->isStatic;
        v->isinline = sp && sp->isInline;
        name->global = v;
    }
    if (sp && sp->attr.nosp)
        v->nosp = 1;
    if (sp && sp->attr.used)
        v->used = 1;
    Sym *s = name->sym;
    if (!s || !in_this_scope(s) || s->kind != S_VAR || s->var != v)
        declare(name, S_VAR)->var = v;
    return v;
}

static Var *declare_gvar(Name *name, Type *ty, Spec *sp, Tok *t) {
    Var *v = name->global;
    if (v) {
        if (v->ty->kind == TY_FUNC)
            fe_error(t, TR("%s ist schon als Funktion deklariert", "%s redeclared as a variable"),
                     name->s);
        /* int a[]; int a[10]; - the complete type */
        if (v->ty->kind == TY_ARRAY && v->ty->len < 0 && ty->kind == TY_ARRAY && ty->len >= 0)
            v->ty = ty;
        if (sp->isStatic)
            v->isstatic = 1;
    } else {
        v = new_gvar(sp->attr.asmname ? sp->attr.asmname : name->s, ty, t);
        v->name = name;
        v->isstatic = sp->isStatic;
        name->global = v;
    }
    if (sp->align > v->align)
        v->align = sp->align;
    if (sp->attr.section)
        v->section = sp->attr.section;
    if (sp->attr.used)
        v->used = 1;
    if (!sp->isExtern) {
        v->istentative = 1;
        v->isextern = 0;
    } else if (!v->istentative)
        v->isextern = 1;
    Sym *s = name->sym;
    if (!s || !in_this_scope(s) || s->var != v)
        declare(name, S_VAR)->var = v;
    return v;
}

/* ---------- statements ---------- */
static Node *stmt(void);

static Node *null_stmt(Tok *t) {
    return new_node(N_NULL, t);
}

/* a variable-length array: the sizes of its levels, computed where it is declared */
static Type *vla_type(Type *ty, Node **code, Tok *t) {
    if (ty->kind != TY_ARRAY)
        return ty;
    Type *base = vla_type(ty->base, code, t);
    if (!ty->vlalen && base == ty->base)
        return ty;
    Type *c = fe_alloc(sizeof(Type));
    *c = *ty;
    c->base = base;
    c->origin = NULL;
    Var *sz = tmp_lvar(ty_ulong, t);
    Node *len = ty->vlalen ? new_cast(rval(ty->vlalen), ty_ulong) : new_num(ty->len, ty_ulong, t);
    Node *esz = base->vlasize ? new_var(base->vlasize, t) : new_num(base->size, ty_ulong, t);
    Node *mul = new_binary(N_MUL, len, esz, t);
    mul->ty = ty_ulong;
    Node *a = new_assign(new_var(sz, t), mul, t);
    *code = *code ? comma_expr(*code, a, t) : a;
    c->vlasize = sz;
    c->size = 8;
    c->align = 8;
    return c;
}

static Node *local_declaration(void) {
    Tok *t0 = tok;
    Spec sp = {0};
    Type *base = declspec(&sp);
    Node head, *cur = &head;
    head.next = NULL;
    if (accept(';'))
        return null_stmt(t0);
    for (int first = 1; !accept(';'); first = 0) {
        if (!first)
            expect(',');
        Name *name;
        Tok *nt;
        Type *ty = declarator(base, &name, &nt);
        attribute(&sp.attr);
        ty = apply_msabi(ty, &sp.attr);
        if (!name)
            fe_error(nt, TR("Name erwartet", "identifier expected"));
        if (sp.isTypedef) {
            Node *code = NULL;
            if (ty->kind == TY_ARRAY && (ty->vlalen || ty->base->kind == TY_ARRAY))
                ty = vla_type(ty, &code, nt);
            declare(name, S_TYPEDEF)->ty = ty;
            if (code) {
                Node *s = new_node(N_EXPR, nt);
                s->l = code;
                cur = cur->next = s;
            }
            continue;
        }
        if (ty->kind == TY_FUNC) {
            Spec fs = sp;
            fs.isExtern = 1;
            declare_func(name, ty, &fs, nt);
            continue;
        }
        if (sp.isExtern) {
            Var *g = declare_gvar(name, ty, &sp, nt);
            (void)g;
            continue;
        }
        if (sp.isStatic) {
            Var *v = new_gvar(fe_format("%s.%d", name->s, nstatic++), ty, nt);
            v->name = name;
            v->isstatic = 1;
            v->isdef = 1;
            if (sp.align > v->align)
                v->align = sp.align;
            declare(name, S_VAR)->var = v;
            if (accept('=')) {
                Init *in = initializer(&v->ty);
                gvar_init(v, in);
            }
            continue;
        }
        /* a variable-length array */
        if (ty->kind == TY_ARRAY && (ty->vlalen || ty->base->kind == TY_ARRAY && ty->base->vlasize ||
                                     ty->vlasize)) {
            Node *code = NULL;
            Type *vt = ty->vlasize ? ty : vla_type(ty, &code, nt);
            Var *p = tmp_lvar(ptr_to(vt->base), nt);
            Var *v = new_lvar(name, vt, nt);
            v->vlaptr = p;
            Node *al = new_node(N_ALLOCA, nt);
            al->l = new_var(vt->vlasize, nt);
            al->ty = ptr_to(ty_void);
            Node *set = new_assign(new_var(p, nt), al, nt);
            code = code ? comma_expr(code, set, nt) : set;
            Node *s = new_node(N_EXPR, nt);
            s->l = code;
            cur = cur->next = s;
            if (is('='))
                fe_error(tok, TR("variables Feld mit Startwert", "variable-length array with an initializer"));
            continue;
        }
        if (unqual(ty) == &tv_autotype) {
            /* __auto_type x = e; */
            expect('=');
            Node *e = rval(assign());
            Type *at = qualified(unqual(e->ty), ty->cnst, ty->vol);
            Var *v = new_lvar(name, at, nt);
            Node *s = new_node(N_EXPR, nt);
            s->l = new_assign(new_var(v, nt), e, nt);
            cur = cur->next = s;
            continue;
        }
        if (ty->kind == TY_VOID)
            fe_error(nt, TR("Variable vom Typ void", "variable of type void"));
        Var *v = new_lvar(name, ty, nt);
        if (sp.align > v->align)
            v->align = sp.align;
        if (accept('=')) {
            Init *in = initializer(&v->ty);
            if (v->ty->align > v->align)
                v->align = v->ty->align;
            Node *b = lower_local_init(v, in, nt);
            cur = cur->next = b;
        } else if (ty->kind == TY_ARRAY && ty->len < 0)
            fe_error(nt, TR("Feld ohne Größe", "array without a size"));
        else if (is_agg(ty) && !ty->complete)
            fe_error(nt, TR("unvollständiger Typ", "incomplete type"));
    }
    Node *b = new_node(N_BLOCK, t0);
    b->body = head.next;
    return b;
}

static int is_label(void) {
    return tok->kind == T_IDENT && !tok->name->kw && tok->next->kind == T_PUNCT &&
           tok->next->punct == ':';
}

static Node *compound_stmt(void) {
    Tok *t = tok;
    expect('{');
    enter();
    Node head, *cur = &head;
    head.next = NULL;
    while (!accept('}')) {
        if (tok->kind == T_EOF)
            fe_error(t, TR("'}' fehlt", "missing '}'"));
        Node *s;
        if (iskw(K_STATIC_ASSERT)) {
            next();
            expect('(');
            i64 v = const_expr();
            if (accept(','))
                while (tok->kind == T_STR)
                    next();
            expect(')');
            expect(';');
            if (!v)
                fe_error(t, TR("static_assert schlägt fehl", "static assertion failed"));
            continue;
        }
        if (is_typename(tok) && !is_label() &&
            !(iskw(K_EXTENSION) && 0))
            s = local_declaration();
        else
            s = stmt();
        cur = cur->next = s;
    }
    leave();
    Node *b = new_node(N_BLOCK, t);
    b->body = head.next;
    return b;
}

static Node *expr_stmt(void) {
    Tok *t = tok;
    Node *e = expr();
    expect(';');
    Node *n = new_node(N_EXPR, t);
    n->l = e;
    return n;
}

/* the bytes of string literals in a row (an asm template, a constraint) */
static char *asm_string(void) {
    Buf b = {0};
    if (tok->kind != T_STR)
        fe_error(tok, TR("Zeichenkette erwartet", "string expected"));
    while (tok->kind == T_STR) {
        char *q = tok->s;
        while (*q != '"')
            q++;
        q++;
        char *e = tok->s + tok->len - 1;
        while (q < e)
            buf_putc(&b, (int)fe_escape(&q, 0, tok));
        next();
    }
    buf_putc(&b, 0);
    char *r = fe_strdup(b.s);
    free(b.s);
    return r;
}
/* the assembly written outside functions (asm("...") at file level), for the data */
Buf fe_topasm;
/* asm [volatile] ("template" [: outputs [: inputs [: clobbers]]]); the form of gcc, without
 * goto and named operands. top: at file level, only the template. */
static Node *asm_stmt(Tok *t, int top) {
    while (acceptkw(K_VOLATILE) || acceptkw(K_INLINE))
        ;
    if (iskw(K_GOTO))
        fe_error(t, TR("asm goto wird nicht unterstützt", "asm goto is not supported"));
    expect('(');
    Asm *a = fe_alloc(sizeof(Asm));
    a->tmpl = asm_string();
    Node *n = new_node(N_ASM, t);
    n->asmi = a;
    n->ty = ty_void;
    Node head = {0}, *cur = &head;
    for (int part = 0; part < 3 && accept(':'); part++) {
        if (part == 2) {
            /* the clobbers */
            int len = 0;
            while (tok->kind == T_STR) {
                char *c = asm_string();
                int l = (int)strlen(c);
                if (len + l + 2 < (int)sizeof a->clob) {
                    if (len)
                        a->clob[len++] = ',';
                    memcpy(a->clob + len, c, l);
                    len += l;
                    a->clob[len] = 0;
                }
                if (!accept(','))
                    break;
            }
            continue;
        }
        while (tok->kind == T_STR || is('[')) {
            if (is('['))
                fe_error(tok, TR("benannte asm-Operanden werden nicht unterstützt",
                                 "named asm operands are not supported"));
            if (a->nout + a->nin >= ASM_MAXOP)
                fe_error(tok, TR("zu viele asm-Operanden", "too many asm operands"));
            AsmOp *o = &a->op[a->nout + a->nin];
            Tok *ct = tok;
            char *c = asm_string();
            if (strlen(c) >= sizeof o->cons)
                fe_error(ct, TR("asm-Bedingung zu lang", "asm constraint too long"));
            strcpy(o->cons, c);
            expect('(');
            Node *e = expr();
            expect(')');
            if (part == 0) {
                if (c[0] != '=' && c[0] != '+')
                    fe_error(ct, TR("eine asm-Ausgabe braucht = oder +", "an asm output needs = or +"));
                need_lvalue(e);
                a->nout++;
            } else {
                if (strchr(c, '=') || strchr(c, '+'))
                    fe_error(ct, TR("= oder + bei einer asm-Eingabe", "= or + in an asm input"));
                if (!strchr(c, 'm'))
                    e = rval(e);
                a->nin++;
            }
            o->e = e;
            cur = cur->next = e; /* so that the walkers of the tree see it */
            if (!accept(','))
                break;
        }
    }
    expect(')');
    expect(';');
    n->body = head.next;
    if (top) {
        if (a->nout || a->nin)
            fe_error(t, TR("asm außerhalb von Funktionen ohne Operanden",
                           "asm outside functions takes no operands"));
        buf_puts(&fe_topasm, a->tmpl);
        buf_putc(&fe_topasm, '\n');
    }
    return n;
}

static Node *stmt(void) {
    Tok *t = tok;
    if (is('{'))
        return compound_stmt();
    if (accept(';'))
        return null_stmt(t);
    if (is_label()) {
        Node *n = new_node(N_LABEL, t);
        n->label = ident();
        next(); /* : */
        attribute(NULL);
        if (is('}'))
            n->body = null_stmt(tok);
        else if (is_typename(tok) && !is_label())
            n->body = local_declaration();
        else
            n->body = stmt();
        return n;
    }
    switch (kw(tok)) {
    case K_IF: {
        next();
        Node *n = new_node(N_IF, t);
        expect('(');
        n->cond = to_bool_operand(expr());
        expect(')');
        n->then = stmt();
        if (acceptkw(K_ELSE))
            n->els = stmt();
        return n;
    }
    case K_WHILE: {
        next();
        Node *n = new_node(N_WHILE, t);
        expect('(');
        n->cond = to_bool_operand(expr());
        expect(')');
        int b = breakok, c = contok;
        breakok = contok = 1;
        n->body = stmt();
        breakok = b, contok = c;
        return n;
    }
    case K_DO: {
        next();
        Node *n = new_node(N_DO, t);
        int b = breakok, c = contok;
        breakok = contok = 1;
        n->body = stmt();
        breakok = b, contok = c;
        if (!acceptkw(K_WHILE))
            fe_error(tok, TR("while erwartet", "'while' expected"));
        expect('(');
        n->cond = to_bool_operand(expr());
        expect(')');
        expect(';');
        return n;
    }
    case K_FOR: {
        next();
        Node *n = new_node(N_FOR, t);
        expect('(');
        enter();
        if (is_typename(tok))
            n->init = local_declaration();
        else if (!accept(';'))
            n->init = expr_stmt();
        if (!is(';'))
            n->cond = to_bool_operand(expr());
        expect(';');
        if (!is(')'))
            n->inc = expr();
        expect(')');
        int b = breakok, c = contok;
        breakok = contok = 1;
        n->body = stmt();
        breakok = b, contok = c;
        leave();
        return n;
    }
    case K_SWITCH: {
        next();
        Node *n = new_node(N_SWITCH, t);
        expect('(');
        Node *c = promote(expr());
        if (!is_integer(c->ty))
            fe_error(t, TR("switch braucht eine ganze Zahl", "switch needs an integer"));
        n->cond = c;
        expect(')');
        Node *sw = cur_switch;
        cur_switch = n;
        int b = breakok;
        breakok = 1;
        n->body = stmt();
        breakok = b;
        cur_switch = sw;
        return n;
    }
    case K_CASE: {
        next();
        if (!cur_switch)
            fe_error(t, TR("case außerhalb von switch", "case outside switch"));
        Node *n = new_node(N_CASE, t);
        i64 lo = const_expr(), hi = lo;
        if (accept(P_ELLIPSIS))
            hi = const_expr();
        expect(':');
        /* the value as the type of the switch */
        Type *ct = cur_switch->cond->ty;
        if (ct->size == 4) {
            lo = ct->uns ? (i64)(uint32_t)lo : (i64)(int32_t)lo;
            hi = ct->uns ? (i64)(uint32_t)hi : (i64)(int32_t)hi;
        }
        n->lo = lo;
        n->hi = hi;
        n->cases = cur_switch->cases;
        cur_switch->cases = n;
        if (is('}'))
            n->body = null_stmt(tok);
        else
            n->body = stmt();
        return n;
    }
    case K_DEFAULT: {
        next();
        expect(':');
        if (!cur_switch)
            fe_error(t, TR("default außerhalb von switch", "default outside switch"));
        Node *n = new_node(N_CASE, t);
        n->id = -1;
        cur_switch->dflt = n;
        if (is('}'))
            n->body = null_stmt(tok);
        else
            n->body = stmt();
        return n;
    }
    case K_BREAK:
        next();
        if (!breakok)
            fe_error(t, TR("break außerhalb einer Schleife", "break outside a loop or switch"));
        expect(';');
        return new_node(N_BREAK, t);
    case K_CONTINUE:
        next();
        if (!contok)
            fe_error(t, TR("continue außerhalb einer Schleife", "continue outside a loop"));
        expect(';');
        return new_node(N_CONTINUE, t);
    case K_GOTO: {
        next();
        if (is('*'))
            fe_error(t, TR("goto * wird nicht unterstützt", "computed goto is not supported"));
        Node *n = new_node(N_GOTO, t);
        n->label = ident();
        expect(';');
        return n;
    }
    case K_RETURN: {
        next();
        Node *n = new_node(N_RETURN, t);
        Type *rt = cfn->ty->ret;
        if (!accept(';')) {
            Node *e = rval(expr());
            expect(';');
            if (rt->kind == TY_VOID) {
                n->l = e; /* evaluated anyway */
                n->ty = ty_void;
            } else if (is_agg(rt)) {
                if (!is_agg(e->ty))
                    fe_error(t, TR("falscher Typ für return", "wrong type for return"));
                n->l = e;
            } else
                n->l = new_cast(e, rt);
        }
        return n;
    }
    case K_ASM:
        next();
        return asm_stmt(t, 0);
    }
    return expr_stmt();
}

/* ---------- functions and the whole file ---------- */
static void check_labels(Node *n, Name **names, int *nn, int pass) {
    for (; n; n = n->next) {
        if (n->kind == N_LABEL && pass == 0) {
            for (int i = 0; i < *nn; i++)
                if (names[i] == n->label)
                    fe_error(n->tok, TR("Marke %s doppelt", "duplicate label %s"), n->label->s);
            if (*nn < 4096)
                names[(*nn)++] = n->label;
        }
        if (n->kind == N_GOTO && pass == 1) {
            int ok = 0;
            for (int i = 0; i < *nn; i++)
                if (names[i] == n->label)
                    ok = 1;
            if (!ok)
                fe_error(n->tok, TR("Marke %s gibt es nicht", "label %s not defined"), n->label->s);
        }
        Node *kids[] = {n->body, n->then, n->els, n->init, n->cond};
        for (int i = 0; i < 5; i++)
            if (kids[i] && (kids[i]->kind >= N_BLOCK || kids[i]->kind == N_STMTEXPR))
                check_labels(kids[i], names, nn, pass);
        if (n->l && n->l->kind == N_STMTEXPR)
            check_labels(n->l, names, nn, pass);
    }
}

static void function(Var *fn, Type *ty, Tok *t) {
    if (fn->isdef)
        fe_error(t, TR("%s ist schon definiert", "redefinition of %s"), fn->name->s);
    fn->ty = ty; /* the definition decides */
    fn->isdef = 1;
    cfn = fn;
    fn->locals = NULL;
    enter();
    /* K&R: the types of the parameters come before the body */
    if (ty->oldstyle && ty->params) {
        while (!is('{')) {
            Spec sp = {0};
            Type *base = declspec(&sp);
            for (int first = 1; !accept(';'); first = 0) {
                if (!first)
                    expect(',');
                Name *pn;
                Type *pt = declarator(base, &pn, NULL);
                if (pt->kind == TY_ARRAY)
                    pt = ptr_to(pt->base);
                for (Param *p = ty->params; p; p = p->next)
                    if (p->name == pn)
                        p->ty = pt;
            }
        }
        /* promoted as an old call passes them */
        for (Param *p = ty->params; p; p = p->next)
            ;
    }
    Var *plast = NULL;
    for (Param *p = ty->params; p; p = p->next) {
        Type *pt = p->ty;
        Var *v = new_lvar(p->name, pt, t);
        if (plast)
            plast->pnext = v;
        else
            fn->params = v;
        plast = v;
    }
    fn->body = compound_stmt();
    leave();
    Name *labels[4096];
    int nl = 0;
    check_labels(fn->body->body, labels, &nl, 0);
    check_labels(fn->body->body, labels, &nl, 1);
    cfn = NULL;
}

Var *fe_parse(Tok *t) {
    tok = t;
    globals = globals_last = NULL;
    va_list_type = NULL;
    enter();
    while (tok->kind != T_EOF) {
        if (accept(';'))
            continue;
        if (iskw(K_STATIC_ASSERT)) {
            Tok *s = tok;
            next();
            expect('(');
            i64 v = const_expr();
            if (accept(','))
                while (tok->kind == T_STR)
                    next();
            expect(')');
            expect(';');
            if (!v)
                fe_error(s, TR("static_assert schlägt fehl", "static assertion failed"));
            continue;
        }
        if (iskw(K_ASM)) {
            Tok *s = tok;
            next();
            asm_stmt(s, 1);
            continue;
        }
        Tok *t0 = tok;
        Spec sp = {0};
        Type *base = declspec(&sp);
        if (accept(';'))
            continue;
        for (int first = 1;; first = 0) {
            Name *name;
            Tok *nt;
            Type *ty = declarator(base, &name, &nt);
            attribute(&sp.attr);
            ty = apply_msabi(ty, &sp.attr);
            if (!name)
                fe_error(nt, TR("Name erwartet", "identifier expected"));
            if (sp.isTypedef) {
                declare(name, S_TYPEDEF)->ty = ty;
            } else if (ty->kind == TY_FUNC) {
                Var *f = declare_func(name, ty, &sp, nt);
                if (first && (is('{') || ty->oldstyle && ty->params && is_typename(tok))) {
                    function(f, ty, nt);
                    break;
                }
            } else {
                Var *v = declare_gvar(name, ty, &sp, nt);
                if (accept('=')) {
                    if (v->isdef && v->data)
                        fe_error(nt, TR("%s ist schon definiert", "redefinition of %s"), name->s);
                    v->isdef = 1;
                    v->isextern = 0;
                    Type *vt = v->ty->kind == TY_ARRAY && v->ty->len < 0 ? v->ty : ty;
                    Init *in = initializer(&vt);
                    v->ty = vt;
                    gvar_init(v, in);
                }
            }
            if (accept(';'))
                break;
            expect(',');
        }
        (void)t0;
    }
    /* tentative definitions are definitions with zeros; arrays without size get one element */
    for (Var *v = globals; v; v = v->next) {
        if (v->ty->kind == TY_FUNC)
            continue;
        if (v->istentative && !v->isdef) {
            v->isdef = 1;
            if (v->ty->kind == TY_ARRAY && v->ty->len < 0)
                v->ty = array_of(v->ty->base, 1);
        }
        if (v->isdef && is_agg(v->ty) && !v->ty->complete)
            fe_error(v->tok, TR("unvollständiger Typ", "incomplete type"));
    }
    return globals;
}

/* ---------- constant expressions ---------- */
static int ce_ok;
static int ce_soft; /* just trying: no error, ce_ok = 0 */

static void ce_fail(Node *n) {
    if (ce_soft) {
        ce_ok = 0;
        return;
    }
    fe_error(n->tok, TR("kein konstanter Ausdruck", "not a constant expression"));
}

static i64 eval2(Node *n, char **sym);
static double feval2(Node *n);

static i64 trunc_to(i64 v, Type *ty) {
    switch (ty->kind) {
    case TY_BOOL: return v != 0;
    case TY_CHAR: return ty->uns ? (i64)(uint8_t)v : (i64)(int8_t)v;
    case TY_SHORT: return ty->uns ? (i64)(uint16_t)v : (i64)(int16_t)v;
    case TY_INT: case TY_ENUM: return ty->uns ? (i64)(uint32_t)v : (i64)(int32_t)v;
    }
    return v;
}

/* the address of an lvalue: symbol + offset */
static i64 eval_lval(Node *n, char **sym) {
    switch (n->kind) {
    case N_VAR:
        if (n->var->local || !sym) {
            ce_fail(n);
            return 0;
        }
        *sym = n->var->asmname;
        return 0;
    case N_DEREF:
        return eval2(n->l, sym);
    case N_MEMBER:
        return eval_lval(n->l, sym) + n->ival;
    case N_COMMA:
        if (n->r->kind == N_VAR)
            return eval_lval(n->r, sym);
    }
    ce_fail(n);
    return 0;
}

static i64 eval2(Node *n, char **sym) {
    if (!ce_ok)
        return 0;
    Type *ty = n->ty;
    switch (n->kind) {
    case N_NUM:
        return n->ival;
    case N_FNUM:
        return (i64)n->fval;
    case N_ADDR:
        return eval_lval(n->l, sym);
    case N_VAR:
        if (n->var->ty->kind == TY_ARRAY || n->var->ty->kind == TY_FUNC)
            return eval_lval(n, sym);
        ce_fail(n);
        return 0;
    case N_CAST: {
        if (is_flonum(n->l->ty)) {
            double d = feval2(n->l);
            if (ty->kind == TY_BOOL)
                return d != 0;
            if (ty->uns && ty->size == 8)
                return d >= 9223372036854775808.0 ? (i64)(u64)d : (i64)d;
            return trunc_to((i64)d, ty);
        }
        i64 v = eval2(n->l, sym);
        if (sym && *sym) {
            if (ty->size != 8 && ty->kind != TY_BOOL)
                ce_fail(n);
            return v;
        }
        if (ty->kind == TY_VOID)
            return 0;
        return trunc_to(v, ty);
    }
    case N_ADD: {
        i64 a = eval2(n->l, sym), b = eval2(n->r, sym);
        return trunc_to((i64)((u64)a + (u64)b), ty);
    }
    case N_SUB: {
        char *s2 = NULL;
        i64 a = eval2(n->l, sym);
        i64 b = eval2(n->r, sym && *sym ? &s2 : sym);
        if (s2) {
            ce_fail(n);
            return 0;
        }
        return trunc_to((i64)((u64)a - (u64)b), ty);
    }
    case N_MUL: return trunc_to((i64)((u64)eval2(n->l, NULL) * (u64)eval2(n->r, NULL)), ty);
    case N_DIV:
    case N_MOD: {
        i64 a = eval2(n->l, NULL), b = eval2(n->r, NULL);
        if (!b) {
            ce_fail(n);
            return 0;
        }
        if (ty->uns)
            return trunc_to(n->kind == N_DIV ? (i64)((u64)a / (u64)b) : (i64)((u64)a % (u64)b), ty);
        if (b == -1)
            return trunc_to(n->kind == N_DIV ? (i64)(0 - (u64)a) : 0, ty);
        return trunc_to(n->kind == N_DIV ? a / b : a % b, ty);
    }
    case N_AND: return eval2(n->l, NULL) & eval2(n->r, NULL);
    case N_OR: return eval2(n->l, NULL) | eval2(n->r, NULL);
    case N_XOR: return eval2(n->l, NULL) ^ eval2(n->r, NULL);
    case N_SHL: return trunc_to((i64)((u64)eval2(n->l, NULL) << (eval2(n->r, NULL) & 63)), ty);
    case N_SHR: {
        i64 a = eval2(n->l, NULL), b = eval2(n->r, NULL) & 63;
        if (ty->uns)
            return trunc_to((i64)((ty->size == 4 ? (u64)(uint32_t)a : (u64)a) >> b), ty);
        return a >> b;
    }
    case N_EQ: case N_NE: case N_LT: case N_LE: {
        if (is_flonum(n->l->ty)) {
            double a = feval2(n->l), b = feval2(n->r);
            return n->kind == N_EQ ? a == b : n->kind == N_NE ? a != b : n->kind == N_LT ? a < b : a <= b;
        }
        i64 a = eval2(n->l, NULL), b = eval2(n->r, NULL);
        if (n->l->ty->uns) {
            u64 x = (u64)a, y = (u64)b;
            return n->kind == N_EQ ? x == y : n->kind == N_NE ? x != y : n->kind == N_LT ? x < y : x <= y;
        }
        return n->kind == N_EQ ? a == b : n->kind == N_NE ? a != b : n->kind == N_LT ? a < b : a <= b;
    }
    case N_NEG:
        if (is_flonum(n->l->ty))
            return (i64)-feval2(n->l);
        return trunc_to((i64)(0 - (u64)eval2(n->l, NULL)), ty);
    case N_NOT:
        if (is_flonum(n->l->ty))
            return !feval2(n->l);
        return !eval2(n->l, NULL);
    case N_BITNOT: return trunc_to(~eval2(n->l, NULL), ty);
    case N_LOGAND: return eval2(n->l, NULL) && eval2(n->r, NULL);
    case N_LOGOR: return eval2(n->l, NULL) || eval2(n->r, NULL);
    case N_COND: {
        i64 c = is_flonum(n->cond->ty) ? feval2(n->cond) != 0 : eval2(n->cond, NULL);
        return c ? eval2(n->then, sym) : eval2(n->els, sym);
    }
    case N_COMMA:
        eval2(n->l, NULL);
        return eval2(n->r, sym);
    case N_MEMBER:
    case N_DEREF:
        ce_fail(n);
        return 0;
    }
    ce_fail(n);
    return 0;
}
static double feval2(Node *n) {
    if (!ce_ok)
        return 0;
    if (is_integer(n->ty) || n->ty->kind == TY_PTR) {
        i64 v = eval2(n, NULL);
        return n->ty->uns ? (double)(u64)v : (double)v;
    }
    switch (n->kind) {
    case N_FNUM: return n->fval;
    case N_CAST: {
        double d;
        if (is_flonum(n->l->ty))
            d = feval2(n->l);
        else {
            i64 v = eval2(n->l, NULL);
            d = n->l->ty->uns ? (double)(u64)v : (double)v;
        }
        return n->ty->kind == TY_FLOAT ? (double)(float)d : d;
    }
    case N_ADD: return feval2(n->l) + feval2(n->r);
    case N_SUB: return feval2(n->l) - feval2(n->r);
    case N_MUL: return feval2(n->l) * feval2(n->r);
    case N_DIV: return feval2(n->l) / feval2(n->r);
    case N_NEG: return -feval2(n->l);
    case N_COND: return eval2(n->cond, NULL) ? feval2(n->then) : feval2(n->els);
    case N_COMMA: return feval2(n->r);
    }
    ce_fail(n);
    return 0;
}

int is_const_expr(Node *n) {
    ce_ok = 1;
    ce_soft = 1;
    if (is_flonum(n->ty))
        feval2(n);
    else
        eval2(n, NULL);
    ce_soft = 0;
    int ok = ce_ok;
    ce_ok = 1;
    return ok;
}
i64 const_eval(Node *n) {
    ce_ok = 1;
    ce_soft = 0;
    if (is_flonum(n->ty))
        return (i64)feval2(n);
    return eval2(n, NULL);
}
static i64 eval_reloc(Node *n, char **sym) {
    ce_ok = 1;
    ce_soft = 0;
    *sym = NULL;
    return eval2(n, sym);
}
static double feval(Node *n) {
    ce_ok = 1;
    ce_soft = 0;
    return feval2(n);
}
static i64 const_expr(void) {
    return const_eval(cond_expr());
}
