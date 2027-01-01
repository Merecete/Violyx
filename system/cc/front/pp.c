/* pp.c: the preprocessor. Tokens go through as a list; an #include puts the tokens of the file in
 * front of the rest, a macro its replacement. Each token carries the set of macros that made it
 * (the "hide set"): those are not expanded in it again (Prosser's algorithm).
 * BSD-3-Clause, (c) 2026-2027 Merecete */
#include "fe.h"

typedef struct Macro {
    Name *name;
    int fn;          /* function-like */
    int nparams;
    Name **params;
    int va;          /* variadic: the last parameter takes the rest */
    Tok *body;
    int builtin;     /* __FILE__, __LINE__, ... */
} Macro;

enum { B_NONE, B_FILE, B_LINE, B_COUNTER, B_DATE, B_TIME, B_BASEFILE, B_TIMESTAMP };
/* __FILE__ without fe_file_prefix (the builder: relative to the source folder, as make has it) */
char *fe_file_prefix;
static char *file_rel(char *n) {
    size_t l = fe_file_prefix ? strlen(fe_file_prefix) : 0;
    return l && !strncmp(n, fe_file_prefix, l) ? n + l : n;
}

char *fe_base_file;
static char *incdirs[64];
static int nincdirs;
static int counter;

void pp_include_dir(char *dir) {
    if (nincdirs < 64)
        incdirs[nincdirs++] = dir;
}
void pp_set_include_dir(int i, char *dir) {
    if (i < nincdirs)
        incdirs[i] = dir;
}
int pp_ninclude(void) {
    return nincdirs;
}

/* ---------- hide sets ---------- */
static int hs_has(Hide *h, Name *n) {
    for (; h; h = h->next)
        if (h->name == n)
            return 1;
    return 0;
}
static Hide *hs_add(Hide *h, Name *n) {
    if (hs_has(h, n))
        return h;
    Hide *x = fe_alloc(sizeof(Hide));
    x->name = n;
    x->next = h;
    return x;
}
static Hide *hs_union(Hide *a, Hide *b) {
    for (; b; b = b->next)
        a = hs_add(a, b->name);
    return a;
}
static Hide *hs_inter(Hide *a, Hide *b) {
    Hide *r = NULL;
    for (; a; a = a->next)
        if (hs_has(b, a->name))
            r = hs_add(r, a->name);
    return r;
}

/* ---------- small helpers ---------- */
static Tok *new_eof(Tok *like) {
    Tok *t = fe_alloc(sizeof(Tok));
    t->kind = T_EOF;
    if (like) {
        t->file = like->file;
        t->line = like->line;
        t->s = like->s;
    }
    return t;
}
static Tok *skip_line(Tok *t) {
    while (!t->bol && t->kind != T_EOF)
        t = t->next;
    return t;
}
/* the tokens of the rest of the directive line, as their own list */
static Tok *line_tokens(Tok *t, Tok **rest) {
    Tok head, *cur = &head;
    head.next = NULL;
    while (!t->bol && t->kind != T_EOF) {
        cur = cur->next = tok_copy(t);
        t = t->next;
    }
    cur->next = new_eof(t);
    *rest = t;
    return head.next;
}
static Tok *tok_num(i64 v, Tok *like) {
    Tok *t = tok_copy(like);
    t->kind = T_NUM;
    t->s = fe_format("%lld", (long long)v);
    t->len = (int)strlen(t->s);
    t->name = NULL;
    t->hide = NULL;
    return t;
}
static Tok *tok_str(char *s, Tok *like) {
    Buf b = {0};
    buf_putc(&b, '"');
    for (char *p = s; *p; p++) {
        if (*p == '"' || *p == '\\')
            buf_putc(&b, '\\');
        buf_putc(&b, *p);
    }
    buf_putc(&b, '"');
    Tok *t = tok_copy(like);
    t->kind = T_STR;
    t->s = fe_strndup(b.s, b.n);
    t->len = (int)b.n;
    t->name = NULL;
    free(b.s);
    return t;
}

/* ---------- macros ---------- */
static Macro *new_macro(Name *n) {
    Macro *m = fe_alloc(sizeof(Macro));
    m->name = n;
    n->macro = m;
    return m;
}
void pp_define(char *name, char *val) {
    char *text = fe_format("%s\n", val);
    File *f = fe_alloc(sizeof(File));
    f->name = "<built-in>";
    f->text = text;
    Tok *body = fe_tokenize(f);
    Macro *m = new_macro(intern(name, (int)strlen(name)));
    m->body = body;
}
void pp_undef(char *name) {
    intern(name, (int)strlen(name))->macro = NULL;
}
static void builtin(char *name, int kind) {
    Macro *m = new_macro(intern(name, (int)strlen(name)));
    m->builtin = kind;
}

void pp_init(void) {
    static const char *defs[][2] = {
        {"__STDC__", "1"}, {"__STDC_VERSION__", "201112L"}, {"__STDC_HOSTED__", "1"},
        {"__STDC_NO_COMPLEX__", "1"}, {"__STDC_NO_THREADS__", "1"}, {"__STDC_NO_VLA__", "0"},
        {"__STDC_UTF_16__", "1"}, {"__STDC_UTF_32__", "1"},
        {"__x86_64__", "1"}, {"__x86_64", "1"}, {"__amd64__", "1"}, {"__amd64", "1"},
        {"__LP64__", "1"}, {"_LP64", "1"}, {"__ELF__", "1"}, {"__CHAR_BIT__", "8"},
        {"__SIZEOF_SHORT__", "2"}, {"__SIZEOF_INT__", "4"}, {"__SIZEOF_LONG__", "8"},
        {"__SIZEOF_LONG_LONG__", "8"}, {"__SIZEOF_POINTER__", "8"}, {"__SIZEOF_FLOAT__", "4"},
        {"__SIZEOF_DOUBLE__", "8"}, {"__SIZEOF_LONG_DOUBLE__", "8"}, {"__SIZEOF_SIZE_T__", "8"},
        {"__SIZEOF_PTRDIFF_T__", "8"}, {"__SIZEOF_WCHAR_T__", "4"},
        {"__SIZE_TYPE__", "unsigned long"}, {"__PTRDIFF_TYPE__", "long"},
        {"__WCHAR_TYPE__", "int"}, {"__INTMAX_TYPE__", "long"},
        {"__UINTMAX_TYPE__", "unsigned long"}, {"__INTPTR_TYPE__", "long"},
        {"__UINTPTR_TYPE__", "unsigned long"}, {"__CHAR16_TYPE__", "unsigned short"},
        {"__CHAR32_TYPE__", "unsigned int"},
        {"__ORDER_LITTLE_ENDIAN__", "1234"}, {"__ORDER_BIG_ENDIAN__", "4321"},
        {"__BYTE_ORDER__", "1234"}, {"__USER_LABEL_PREFIX__", ""},
        {"__INT_MAX__", "2147483647"}, {"__LONG_MAX__", "9223372036854775807L"},
        {"__LONG_LONG_MAX__", "9223372036854775807LL"}, {"__SCHAR_MAX__", "127"},
        {"__SHRT_MAX__", "32767"},
        {"__alignof__", "_Alignof"}, {"__const__", "const"}, {"__const", "const"},
        {"__inline__", "inline"}, {"__inline", "inline"}, {"__signed__", "signed"},
        {"__signed", "signed"}, {"__typeof__", "typeof"}, {"__typeof", "typeof"},
        {"__volatile__", "volatile"}, {"__volatile", "volatile"},
        {"__restrict", "restrict"}, {"__restrict__", "restrict"},
        {"__violyx__", "1"}, {"VX_LIBC", "1"},
    };
    for (unsigned i = 0; i < sizeof defs / sizeof defs[0]; i++)
        pp_define((char *)defs[i][0], (char *)defs[i][1]);
    builtin("__FILE__", B_FILE);
    builtin("__LINE__", B_LINE);
    builtin("__COUNTER__", B_COUNTER);
    builtin("__DATE__", B_DATE);
    builtin("__TIME__", B_TIME);
    builtin("__BASE_FILE__", B_BASEFILE);
    builtin("__TIMESTAMP__", B_TIMESTAMP);
}

/* ---------- the files that need not be read again ---------- */
typedef struct Guard {
    struct Guard *next;
    char *path;
    Name *macro; /* the whole file is #ifndef macro ... #endif */
    int once;    /* #pragma once */
} Guard;
static Guard *guards;
static Guard *guard_of(char *path, int make) {
    for (Guard *g = guards; g; g = g->next)
        if (!strcmp(g->path, path))
            return g;
    if (!make)
        return NULL;
    Guard *g = fe_alloc(sizeof(Guard));
    g->path = fe_strdup(path);
    g->next = guards;
    guards = g;
    return g;
}

void pp_reset(void) {
    guards = NULL;
    counter = 0;
    nincdirs = 0;
}

/* ---------- conditional compilation ---------- */
typedef struct Cond {
    struct Cond *next;
    int taken;    /* a branch was taken already */
    int inelse;
    Tok *tok;
    Name *guard;  /* this #ifndef might be the guard of its file */
    File *file;
} Cond;
static Cond *conds;

/* skip to the next #elif, #else or #endif of this level */
static Tok *skip_cond(Tok *t) {
    int depth = 0;
    while (t->kind != T_EOF || t->next) {
        if (t->kind == T_EOF) { /* the end of an included file inside a skipped part */
            t = t->next;
            continue;
        }
        if (t->bol && tok_is(t, '#') && !t->next->bol) {
            Tok *d = t->next;
            if (tok_word(d, "if") || tok_word(d, "ifdef") || tok_word(d, "ifndef")) {
                depth++;
            } else if (tok_word(d, "endif")) {
                if (!depth)
                    return t;
                depth--;
            } else if (!depth && (tok_word(d, "elif") || tok_word(d, "else"))) {
                return t;
            }
            t = skip_line(d);
            continue;
        }
        t = t->next;
    }
    return t;
}

/* ---------- reading a file ---------- */
static Tok *read_tokens(char *path, File **out) {
    File *f = fe_read_file(path);
    if (!f)
        return NULL;
    if (out)
        *out = f;
    return fe_tokenize(f);
}
static char *dirname_of(char *path) {
    char *s = strrchr(path, '/');
    if (!s)
        return ".";
    if (s == path)
        return "/";
    return fe_strndup(path, s - path);
}
static int exists(char *p) {
    return fe_exists(p);
}
/* where an included file is: "name" next to the file first, <name> only in the folders */
static char *find_include(char *name, int quoted, Tok *where, int after, int *found_at) {
    if (name[0] == '/')
        return exists(name) ? name : NULL;
    if (quoted && after < 0) {
        char *p = fe_format("%s/%s", dirname_of(where->file->name), name);
        if (exists(p)) {
            *found_at = -1;
            return p;
        }
    }
    for (int i = after < 0 ? 0 : after + 1; i < nincdirs; i++) {
        char *p = fe_format("%s/%s", incdirs[i], name);
        if (exists(p)) {
            *found_at = i;
            return p;
        }
    }
    return NULL;
}
/* the folder index each file was found in, for #include_next */
typedef struct Found {
    struct Found *next;
    File *f;
    int at;
} Found;
static Found *founds;

/* ---------- macro expansion ---------- */
static Tok *expand_list(Tok *t);

typedef struct Arg {
    Tok *toks;     /* as written, ending in an EOF */
    Tok *expanded; /* fully expanded, made when needed */
} Arg;

static Tok *copy_list(Tok *t, Tok **last) {
    Tok head, *cur = &head;
    head.next = NULL;
    for (; t && t->kind != T_EOF; t = t->next)
        cur = cur->next = tok_copy(t);
    if (last)
        *last = cur == &head ? NULL : cur;
    return head.next;
}

static Tok *stringize(Tok *t, Tok *like) {
    Buf b = {0};
    for (Tok *x = t; x && x->kind != T_EOF; x = x->next) {
        if (x != t && x->space)
            buf_putc(&b, ' ');
        buf_put(&b, x->s, x->len);
    }
    buf_putc(&b, 0);
    Tok *r = tok_str(b.s, like);
    free(b.s);
    return r;
}

/* two tokens made one */
static Tok *paste(Tok *a, Tok *b) {
    char *s = fe_format("%.*s%.*s\n", a->len, a->s, b->len, b->s);
    File *f = fe_alloc(sizeof(File));
    f->name = a->file ? a->file->name : "<paste>";
    f->text = s;
    Tok *t = fe_tokenize(f);
    if (t->next->kind != T_EOF)
        fe_error(a, TR("## ergibt kein Token: %s", "## does not make a token: %s"), s);
    t->file = a->file;
    t->line = a->line;
    t->space = a->space;
    t->bol = 0;
    t->next = NULL;
    t->hide = a->hide;
    return t;
}

static int param_index(Macro *m, Tok *t) {
    if (t->kind != T_IDENT)
        return -1;
    for (int i = 0; i < m->nparams; i++)
        if (m->params[i] == t->name)
            return i;
    return -1;
}

/* the body of a function-like macro with its arguments in it */
static Tok *subst(Macro *m, Arg *args, int nargs, Tok *use) {
    Tok head, *cur = &head;
    head.next = NULL;
    for (Tok *t = m->body; t && t->kind != T_EOF; t = t->next) {
        /* # parameter */
        if (tok_is(t, '#')) {
            int i = param_index(m, t->next);
            if (i < 0)
                fe_error(t, TR("nach # muss ein Parameter stehen",
                               "'#' must be followed by a parameter"));
            Tok *s = stringize(args[i].toks, t);
            s->space = t->space;
            cur = cur->next = s;
            t = t->next;
            continue;
        }
        /* __VA_OPT__(x): x if there are variadic arguments */
        if (t->kind == T_IDENT && tok_word(t, "__VA_OPT__") && tok_is(t->next, '(')) {
            int depth = 0;
            Tok *x = t->next->next, *st = x;
            for (; x->kind != T_EOF; x = x->next) {
                if (tok_is(x, '('))
                    depth++;
                else if (tok_is(x, ')')) {
                    if (!depth)
                        break;
                    depth--;
                }
            }
            int has = m->va && nargs == m->nparams && args[m->nparams - 1].toks->kind != T_EOF;
            if (has) {
                /* the part inside, with its parameters, as a small macro of its own */
                Macro sub = *m;
                Tok h2, *c2 = &h2;
                h2.next = NULL;
                for (Tok *y = st; y != x; y = y->next)
                    c2 = c2->next = tok_copy(y);
                c2->next = new_eof(x);
                sub.body = h2.next;
                Tok *r = subst(&sub, args, nargs, use);
                for (; r; r = r->next)
                    cur = cur->next = r;
            }
            t = x;
            continue;
        }
        int i = param_index(m, t);
        /* x ## y */
        if (tok_is(t->next, P_HASHHASH) || i >= 0 && tok_is(t->next, P_HASHHASH)) {
            /* the left side as written */
            Tok *lhs = NULL;
            if (i >= 0) {
                Tok *last;
                Tok *c = copy_list(args[i].toks, &last);
                if (c) {
                    c->space = t->space;
                    cur->next = c;
                    cur = last;
                    lhs = last;
                } else
                    lhs = NULL;
            } else {
                cur = cur->next = tok_copy(t);
                lhs = cur;
            }
            /* chains of ## */
            while (tok_is(t->next, P_HASHHASH)) {
                Tok *rt = t->next->next;
                if (!rt || rt->kind == T_EOF)
                    fe_error(t->next, TR("## am Ende eines Makros", "'##' at the end of a macro"));
                int j = param_index(m, rt);
                Tok *rhs;
                if (j >= 0)
                    rhs = copy_list(args[j].toks, NULL);
                else
                    rhs = tok_copy(rt);
                /* , ## __VA_ARGS__ with nothing variadic: the comma goes */
                if (j >= 0 && m->va && j == m->nparams - 1 && lhs && tok_is(lhs, ',') && !rhs) {
                    /* remove lhs (the last token) */
                    Tok *p = &head;
                    while (p->next != lhs)
                        p = p->next;
                    p->next = NULL;
                    cur = p;
                    lhs = NULL;
                    t = rt;
                    continue;
                }
                if (j >= 0 && m->va && j == m->nparams - 1 && lhs && tok_is(lhs, ',')) {
                    /* GNU: , ## __VA_ARGS__ keeps the comma and the arguments unpasted */
                    for (Tok *x = rhs; x; x = x->next) {
                        cur = cur->next = x;
                        lhs = x;
                    }
                    t = rt;
                    continue;
                }
                if (!lhs) {
                    for (Tok *x = rhs; x; x = x->next) {
                        cur = cur->next = x;
                        lhs = x;
                    }
                } else if (rhs) {
                    Tok *p = &head;
                    while (p->next != lhs)
                        p = p->next;
                    Tok *pt = paste(lhs, rhs);
                    p->next = pt;
                    cur = pt;
                    for (Tok *x = rhs->next; x; x = x->next)
                        cur = cur->next = x;
                    lhs = cur;
                }
                t = rt;
            }
            continue;
        }
        if (i >= 0) {
            /* a parameter: its argument, expanded */
            if (!args[i].expanded) {
                Tok *c = copy_list(args[i].toks, NULL);
                Tok *last = c;
                if (c) {
                    while (last->next)
                        last = last->next;
                    last->next = new_eof(use);
                } else
                    c = new_eof(use);
                args[i].expanded = expand_list(c);
            }
            Tok *x = args[i].expanded;
            int first = 1;
            for (; x && x->kind != T_EOF; x = x->next) {
                Tok *c = tok_copy(x);
                if (first)
                    c->space = t->space;
                first = 0;
                cur = cur->next = c;
            }
            continue;
        }
        cur = cur->next = tok_copy(t);
    }
    return head.next;
}

static Tok *calltok;
/* the arguments of a call of a function-like macro; t is at the '(' */
static Arg *read_args(Macro *m, Tok *t, int *nargs, Tok **rparen) {
    int cap = m->nparams > 4 ? m->nparams + 1 : 5, n = 0;
    Arg *args = fe_alloc(sizeof(Arg) * cap);
    t = t->next;
    if (m->nparams == 0) {
        if (!tok_is(t, ')'))
            fe_error(t, TR("zu viele Argumente für %s", "too many arguments for %s"), m->name->s);
        *nargs = 0;
        *rparen = t;
        return args;
    }
    for (;;) {
        Tok head, *cur = &head;
        head.next = NULL;
        int depth = 0;
        int rest = m->va && n == m->nparams - 1; /* the variadic one takes the commas too */
        for (;;) {
            if (t->kind == T_EOF && !t->next)
                fe_error(calltok, TR("Makro %s: ) fehlt", "macro %s: missing ')'"), m->name->s);
            if (t->kind == T_EOF) { /* the end of an included file */
                t = t->next;
                continue;
            }
            if (!depth && (tok_is(t, ')') || tok_is(t, ',') && !rest))
                break;
            if (tok_is(t, '('))
                depth++;
            else if (tok_is(t, ')'))
                depth--;
            Tok *c = tok_copy(t);
            if (c->bol) {
                c->bol = 0;
                c->space = 1;
            }
            cur = cur->next = c;
            t = t->next;
        }
        cur->next = new_eof(t);
        if (n >= cap) {
            Arg *na = fe_alloc(sizeof(Arg) * cap * 2);
            memcpy(na, args, sizeof(Arg) * cap);
            args = na;
            cap *= 2;
        }
        args[n].toks = head.next;
        args[n].expanded = NULL;
        n++;
        if (tok_is(t, ')'))
            break;
        t = t->next; /* the comma */
    }
    if (n < m->nparams) {
        if (m->va && n == m->nparams - 1) {
            args[n].toks = new_eof(t);
            args[n].expanded = NULL;
            n++;
        } else
            fe_error(t, TR("zu wenige Argumente für %s", "too few arguments for %s"), m->name->s);
    }
    if (n > m->nparams)
        fe_error(t, TR("zu viele Argumente für %s", "too many arguments for %s"), m->name->s);
    *nargs = n;
    *rparen = t;
    return args;
}

static const char *months[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                               "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};

/* the token t is a macro that may be expanded: the list from it on, with the expansion in front;
 * NULL if it is not expanded after all */
static Tok *expand(Tok *t) {
    if (t->kind != T_IDENT || !t->name->macro || t->noexp)
        return NULL;
    Macro *m = t->name->macro;
    if (hs_has(t->hide, t->name)) {
        t->noexp = 1;
        return NULL;
    }
    if (m->builtin) {
        Tok *r;
        switch (m->builtin) {
        case B_FILE: r = tok_str(t->file ? file_rel(t->file->name) : "", t); break;
        case B_LINE: r = tok_num(t->line, t); break;
        case B_COUNTER: r = tok_num(counter++, t); break;
        case B_BASEFILE: r = tok_str(fe_base_file ? file_rel(fe_base_file) : "", t); break;
        case B_DATE: r = tok_str("Jan  1 2027", t); break;
        case B_TIME: r = tok_str("00:00:00", t); break;
        default: r = tok_str("Fri Jan  1 00:00:00 2027", t); break;
        }
        (void)months;
        r->space = t->space;
        r->bol = t->bol;
        r->next = t->next;
        return r;
    }
    Tok *rest;
    Tok *body;
    Hide *hs;
    if (!m->fn) {
        hs = hs_add(t->hide, t->name);
        Tok head, *cur = &head;
        head.next = NULL;
        for (Tok *b = m->body; b->kind != T_EOF; b = b->next)
            cur = cur->next = tok_copy(b);
        body = head.next;
        /* ## in an object-like macro */
        for (Tok *p = &head; p->next;) {
            Tok *x = p->next;
            if (x->next && tok_is(x->next, P_HASHHASH) && x->next->next) {
                Tok *pt = paste(x, x->next->next);
                pt->next = x->next->next->next;
                p->next = pt;
                continue;
            }
            p = x;
        }
        body = head.next;
        rest = t->next;
    } else {
        /* a function-like macro without ( after it is no call */
        Tok *n = t->next;
        while (n->kind == T_EOF && n->next)
            n = n->next;
        if (!tok_is(n, '('))
            return NULL;
        int nargs;
        Tok *rp;
        calltok = t;
        Arg *args = read_args(m, n, &nargs, &rp);
        hs = hs_add(hs_inter(t->hide, rp->hide), t->name);
        body = subst(m, args, nargs, t);
        rest = rp->next;
    }
    /* the expansion takes the place (and line) of the macro name */
    Tok *last = NULL;
    for (Tok *x = body; x; x = x->next) {
        x->hide = hs_union(x->hide, hs);
        x->file = t->file;
        x->line = t->line;
        x->bol = 0;
        last = x;
    }
    if (body) {
        body->space = t->space;
        body->bol = t->bol;
    }
    if (!last) {
        /* nothing: the token after takes the place */
        if (rest && rest->kind != T_EOF && t->bol) {
            Tok *c = tok_copy(rest);
            c->next = rest->next;
            c->bol = 1;
            return c;
        }
        return rest;
    }
    last->next = rest;
    return body;
}

/* all macros in a list expanded (an argument), no directives */
static Tok *expand_list(Tok *t) {
    Tok head, *cur = &head;
    head.next = NULL;
    while (t->kind != T_EOF) {
        Tok *e = expand(t);
        if (e) {
            t = e;
            continue;
        }
        cur = cur->next = t;
        t = t->next;
    }
    cur->next = t;
    return head.next;
}

/* ---------- #if ---------- */
static Tok *ce;
static Tok *ce_tok;

typedef struct {
    i64 v;
    int uns;
} CV;

static i64 char_value(Tok *t, int *uns);
static CV ce_cond(void);

static int ce_punct(int p) {
    if (tok_is(ce, p)) {
        ce = ce->next;
        return 1;
    }
    return 0;
}
static CV ce_primary(void) {
    CV r = {0, 0};
    if (ce_punct('(')) {
        r = ce_cond();
        if (!ce_punct(')'))
            fe_error(ce, TR(") fehlt in #if", "missing ')' in #if"));
        return r;
    }
    if (ce->kind == T_NUM) {
        char *s = ce->s, *e;
        u64 v;
        if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X'))
            v = strtoull(s + 2, &e, 16);
        else if (s[0] == '0' && (s[1] == 'b' || s[1] == 'B'))
            v = strtoull(s + 2, &e, 2);
        else if (s[0] == '0')
            v = strtoull(s, &e, 8);
        else
            v = strtoull(s, &e, 10);
        for (; e < s + ce->len; e++)
            if (*e == 'u' || *e == 'U')
                r.uns = 1;
        r.v = (i64)v;
        if (v > 0x7fffffffffffffffull)
            r.uns = 1;
        ce = ce->next;
        return r;
    }
    if (ce->kind == T_CHAR) {
        r.v = char_value(ce, &r.uns);
        ce = ce->next;
        return r;
    }
    if (ce->kind == T_IDENT) { /* what is left: 0 */
        ce = ce->next;
        return r;
    }
    fe_error(ce, TR("Ausdruck in #if erwartet", "expression expected in #if"));
    return r;
}
static CV ce_unary(void) {
    CV r;
    if (ce_punct('-')) {
        r = ce_unary();
        r.v = (i64)(0 - (u64)r.v);
        return r;
    }
    if (ce_punct('+'))
        return ce_unary();
    if (ce_punct('~')) {
        r = ce_unary();
        r.v = ~r.v;
        return r;
    }
    if (ce_punct('!')) {
        r = ce_unary();
        r.v = !r.v;
        r.uns = 0;
        return r;
    }
    return ce_primary();
}
static int prec(Tok *t) {
    if (t->kind != T_PUNCT)
        return -1;
    switch (t->punct) {
    case '*': case '/': case '%': return 10;
    case '+': case '-': return 9;
    case P_SHL: case P_SHR: return 8;
    case '<': case '>': case P_LE: case P_GE: return 7;
    case P_EQ: case P_NE: return 6;
    case '&': return 5;
    case '^': return 4;
    case '|': return 3;
    case P_AND: return 2;
    case P_OR: return 1;
    }
    return -1;
}
static CV ce_bin(int minp) {
    CV l = ce_unary();
    for (;;) {
        int p = prec(ce);
        if (p < minp)
            return l;
        int op = ce->punct;
        Tok *opt = ce;
        ce = ce->next;
        CV r = ce_bin(p + 1);
        int u = l.uns || r.uns;
        u64 a = (u64)l.v, b = (u64)r.v;
        CV x = {0, u};
        switch (op) {
        case '*': x.v = (i64)(a * b); break;
        case '/':
        case '%':
            if (!b)
                fe_error(opt, TR("Division durch 0 in #if", "division by zero in #if"));
            if (u)
                x.v = (i64)(op == '/' ? a / b : a % b);
            else
                x.v = op == '/' ? l.v / r.v : l.v % r.v;
            break;
        case '+': x.v = (i64)(a + b); break;
        case '-': x.v = (i64)(a - b); break;
        case P_SHL: x.v = (i64)(a << (b & 63)); x.uns = l.uns; break;
        case P_SHR: x.v = l.uns ? (i64)(a >> (b & 63)) : l.v >> (b & 63); x.uns = l.uns; break;
        case '<': x.v = u ? a < b : l.v < r.v; x.uns = 0; break;
        case '>': x.v = u ? a > b : l.v > r.v; x.uns = 0; break;
        case P_LE: x.v = u ? a <= b : l.v <= r.v; x.uns = 0; break;
        case P_GE: x.v = u ? a >= b : l.v >= r.v; x.uns = 0; break;
        case P_EQ: x.v = a == b; x.uns = 0; break;
        case P_NE: x.v = a != b; x.uns = 0; break;
        case '&': x.v = (i64)(a & b); break;
        case '^': x.v = (i64)(a ^ b); break;
        case '|': x.v = (i64)(a | b); break;
        case P_AND: x.v = l.v && r.v; x.uns = 0; break;
        case P_OR: x.v = l.v || r.v; x.uns = 0; break;
        }
        l = x;
    }
}
static CV ce_cond(void) {
    CV c = ce_bin(1);
    if (!ce_punct('?'))
        return c;
    CV a = ce_cond();
    if (!ce_punct(':'))
        fe_error(ce, TR(": fehlt in #if", "missing ':' in #if"));
    CV b = ce_cond();
    CV r = c.v ? a : b;
    r.uns = a.uns || b.uns;
    return r;
}

static int has_include(Tok **pt, Tok *where) {
    Tok *t = *pt;
    if (!tok_is(t, '('))
        fe_error(t, TR("( erwartet", "'(' expected"));
    t = t->next;
    char *name;
    int quoted;
    if (t->kind == T_STR) {
        name = fe_strndup(t->s + 1, t->len - 2);
        quoted = 1;
        t = t->next;
    } else if (tok_is(t, '<')) {
        Buf b = {0};
        t = t->next;
        while (!tok_is(t, '>') && t->kind != T_EOF) {
            if (t->space && b.n)
                buf_putc(&b, ' ');
            buf_put(&b, t->s, t->len);
            t = t->next;
        }
        buf_putc(&b, 0);
        name = fe_strdup(b.s);
        free(b.s);
        quoted = 0;
        t = t->next;
    } else {
        fe_error(t, TR("Dateiname erwartet", "file name expected"));
        return 0;
    }
    if (!tok_is(t, ')'))
        fe_error(t, TR(") erwartet", "')' expected"));
    *pt = t->next;
    int at;
    return find_include(name, quoted, where, -1, &at) != NULL;
}

static int eval_if(Tok *t, Tok **rest) {
    Tok *line = line_tokens(t, rest);
    /* defined X, __has_include(...) first, then the macros */
    Tok head, *cur = &head;
    head.next = NULL;
    for (Tok *x = line; x->kind != T_EOF;) {
        if (tok_word(x, "defined")) {
            Tok *s = x;
            x = x->next;
            int paren = tok_is(x, '(');
            if (paren)
                x = x->next;
            if (x->kind != T_IDENT)
                fe_error(x, TR("Name nach defined erwartet", "name expected after defined"));
            int d = x->name->macro != NULL;
            x = x->next;
            if (paren) {
                if (!tok_is(x, ')'))
                    fe_error(x, TR(") erwartet", "')' expected"));
                x = x->next;
            }
            cur = cur->next = tok_num(d, s);
            continue;
        }
        if (tok_word(x, "__has_include") || tok_word(x, "__has_include_next")) {
            Tok *s = x;
            x = x->next;
            int h = has_include(&x, s);
            cur = cur->next = tok_num(h, s);
            continue;
        }
        if (tok_word(x, "__has_builtin") || tok_word(x, "__has_attribute") ||
            tok_word(x, "__has_feature") || tok_word(x, "__has_extension") ||
            tok_word(x, "__has_cpp_attribute") || tok_word(x, "__has_c_attribute")) {
            Tok *s = x;
            int known = 0;
            x = x->next;
            if (tok_is(x, '(')) {
                x = x->next;
                if (tok_word(s, "__has_builtin") && x->kind == T_IDENT) {
                    static const char *b[] = {
                        "__builtin_va_start", "__builtin_va_arg", "__builtin_va_end",
                        "__builtin_va_copy", "__builtin_alloca", "__builtin_expect",
                        "__builtin_offsetof", "__builtin_bswap16", "__builtin_bswap32",
                        "__builtin_bswap64", "__builtin_clz", "__builtin_clzl",
                        "__builtin_clzll", "__builtin_ctz", "__builtin_ctzl", "__builtin_ctzll",
                        "__builtin_popcount", "__builtin_popcountl", "__builtin_popcountll",
                        "__builtin_unreachable", "__builtin_trap", "__builtin_constant_p",
                        "__builtin_memcpy", "__builtin_memset", "__builtin_types_compatible_p",
                        NULL};
                    for (int i = 0; b[i]; i++)
                        if (tok_word(x, b[i]))
                            known = 1;
                }
                int depth = 0;
                while (x->kind != T_EOF) {
                    if (tok_is(x, '('))
                        depth++;
                    if (tok_is(x, ')') && !depth--)
                        break;
                    x = x->next;
                }
                x = x->next;
            }
            cur = cur->next = tok_num(known, s);
            continue;
        }
        cur = cur->next = x;
        x = x->next;
    }
    cur->next = new_eof(t);
    Tok *e = expand_list(head.next);
    ce = e;
    ce_tok = t;
    if (e->kind == T_EOF)
        fe_error(t, TR("#if ohne Ausdruck", "#if without an expression"));
    CV v = ce_cond();
    if (ce->kind != T_EOF)
        fe_error(ce, TR("zu viel in #if", "extra tokens in #if"));
    return v.v != 0;
}

/* ---------- character literals (also for parse.c) ---------- */
static int hexval(int c) {
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}
/* one character of a literal, an escape or a UTF-8 sequence read as a code point (wide) */
unsigned fe_escape(char **pp, int wide, Tok *t) {
    char *p = *pp;
    unsigned c;
    if (*p == '\\') {
        p++;
        switch (*p) {
        case 'a': c = 7, p++; break;
        case 'b': c = 8, p++; break;
        case 't': c = 9, p++; break;
        case 'n': c = 10, p++; break;
        case 'v': c = 11, p++; break;
        case 'f': c = 12, p++; break;
        case 'r': c = 13, p++; break;
        case 'e': c = 27, p++; break;
        case 'x': {
            p++;
            if (hexval(*p) < 0)
                fe_error(t, TR("\\x ohne Ziffern", "\\x without digits"));
            c = 0;
            while (hexval(*p) >= 0)
                c = c * 16 + hexval(*p++);
            break;
        }
        case 'u':
        case 'U': {
            int n = *p == 'u' ? 4 : 8;
            p++;
            c = 0;
            for (int i = 0; i < n && hexval(*p) >= 0; i++)
                c = c * 16 + hexval(*p++);
            break;
        }
        default:
            if (*p >= '0' && *p <= '7') {
                c = 0;
                for (int i = 0; i < 3 && *p >= '0' && *p <= '7'; i++)
                    c = c * 8 + (*p++ - '0');
            } else
                c = (unsigned char)*p++;
        }
        *pp = p;
        return c;
    }
    c = (unsigned char)*p++;
    if (wide && c >= 0x80) { /* UTF-8 to a code point */
        int n = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
        c &= n == 3 ? 7 : n == 2 ? 15 : n == 1 ? 31 : 127;
        for (int i = 0; i < n && (*p & 0xC0) == 0x80; i++)
            c = c << 6 | (*p++ & 63);
    }
    *pp = p;
    return c;
}
static i64 char_value(Tok *t, int *uns) {
    char *p = t->s;
    int wide = 0;
    if (*p == 'u' && p[1] == '8')
        p += 2;
    else if (*p == 'u' || *p == 'U' || *p == 'L')
        wide = *p++;
    p++; /* ' */
    i64 v = 0;
    int n = 0;
    while (*p != '\'') {
        unsigned c = fe_escape(&p, wide, t);
        v = n ? (v << 8) | (c & 255) : (i64)c;
        n++;
    }
    if (!wide && n == 1)
        v = (signed char)v;
    *uns = wide == 'u' || wide == 'U';
    return v;
}
i64 fe_char_value(Tok *t, int *uns) {
    return char_value(t, uns);
}

/* ---------- the directives ---------- */
static Tok *include_file(char *path, Tok *where, Tok *rest, int at) {
    Guard *g = guard_of(path, 0);
    if (g && (g->once || g->macro && g->macro->macro))
        return rest;
    File *f;
    Tok *t = read_tokens(path, &f);
    if (!t)
        fe_error(where, TR("%s: Datei nicht lesbar", "%s: cannot read file"), path);
    Found *fd = fe_alloc(sizeof(Found));
    fd->f = f;
    fd->at = at;
    fd->next = founds;
    founds = fd;
    /* the EOF of the file stays as a marker of its end, and leads to the rest */
    Tok *x = t;
    while (x->kind != T_EOF)
        x = x->next;
    x->next = rest;
    x->bol = 1;
    return t;
}

static Tok *directive(Tok *hash, Tok **out_last);

static Macro *define(Tok *t, Tok **rest) {
    if (t->kind != T_IDENT)
        fe_error(t, TR("Makroname erwartet", "macro name expected"));
    Name *name = t->name;
    Macro *m = fe_alloc(sizeof(Macro));
    m->name = name;
    Tok *n = t->next;
    if (tok_is(n, '(') && !n->space && !n->bol) {
        m->fn = 1;
        Name *ps[128];
        int np = 0;
        n = n->next;
        while (!tok_is(n, ')')) {
            if (n->bol || n->kind == T_EOF)
                fe_error(n, TR(") fehlt", "missing ')'"));
            if (np && !tok_is(n, ','))
                fe_error(n, TR(", erwartet", "',' expected"));
            if (np)
                n = n->next;
            if (tok_is(n, P_ELLIPSIS)) {
                m->va = 1;
                ps[np++] = intern("__VA_ARGS__", 11);
                n = n->next;
                break;
            }
            if (n->kind != T_IDENT)
                fe_error(n, TR("Parametername erwartet", "parameter name expected"));
            if (np >= 128)
                fe_error(n, TR("zu viele Parameter", "too many parameters"));
            ps[np++] = n->name;
            n = n->next;
            if (tok_is(n, P_ELLIPSIS)) { /* GNU: name... */
                m->va = 1;
                n = n->next;
                break;
            }
        }
        if (!tok_is(n, ')'))
            fe_error(n, TR(") erwartet", "')' expected"));
        n = n->next;
        m->nparams = np;
        m->params = fe_alloc(sizeof(Name *) * (np + 1));
        memcpy(m->params, ps, sizeof(Name *) * np);
    }
    m->body = line_tokens(n, rest);
    if (m->body->kind != T_EOF)
        m->body->space = 0;
    name->macro = m;
    return m;
}

static Tok *start_cond(Tok *at, int taken, Name *guard) {
    Cond *c = fe_alloc(sizeof(Cond));
    c->taken = taken;
    c->tok = at;
    c->guard = guard;
    c->file = at->file;
    c->next = conds;
    conds = c;
    return NULL;
}

/* the first token of each file: for the guard of a file */
static File *fresh_file;

/* a directive; returns the token to go on with */
static Tok *directive(Tok *hash, Tok **unused) {
    (void)unused;
    Tok *t = hash->next;
    Tok *rest;
    if (t->bol || t->kind == T_EOF) /* # alone */
        return t;
    int first_in_file = fresh_file == hash->file;
    fresh_file = NULL;
    if (tok_word(t, "include") || tok_word(t, "include_next")) {
        int next = tok_word(t, "include_next");
        Tok *line = line_tokens(t->next, &rest);
        char *name;
        int quoted;
        if (line->kind != T_STR && !tok_is(line, '<'))
            line = expand_list(line);
        if (line->kind == T_STR) {
            name = fe_strndup(line->s + 1, line->len - 2);
            quoted = 1;
        } else if (tok_is(line, '<')) {
            Buf b = {0};
            Tok *x = line->next;
            while (!tok_is(x, '>')) {
                if (x->kind == T_EOF)
                    fe_error(line, TR("> fehlt", "missing '>'"));
                if (x->space && b.n)
                    buf_putc(&b, ' ');
                buf_put(&b, x->s, x->len);
                x = x->next;
            }
            buf_putc(&b, 0);
            name = fe_strdup(b.s);
            free(b.s);
            quoted = 0;
        } else {
            fe_error(t, TR("Dateiname erwartet", "file name expected"));
            return rest;
        }
        int after = -1;
        if (next) {
            after = -2;
            for (Found *f = founds; f; f = f->next)
                if (f->f == hash->file) {
                    after = f->at;
                    break;
                }
            if (after == -2)
                after = -1;
            quoted = 0;
            if (after < 0)
                after = -1;
        }
        int at = -1;
        char *path = find_include(name, quoted, hash, next ? after : -1, &at);
        if (next && !path)
            path = find_include(name, 0, hash, -1, &at);
        if (!path)
            fe_error(t, TR("%s: Datei nicht gefunden", "%s: file not found"), name);
        fresh_file = NULL;
        Tok *r = include_file(path, t, rest, at);
        if (r != rest)
            fresh_file = r->file;
        return r;
    }
    if (tok_word(t, "define")) {
        define(t->next, &rest);
        return rest;
    }
    if (tok_word(t, "undef")) {
        Tok *n = t->next;
        if (n->kind != T_IDENT)
            fe_error(n, TR("Makroname erwartet", "macro name expected"));
        n->name->macro = NULL;
        return skip_line(n->next);
    }
    if (tok_word(t, "if")) {
        int v = eval_if(t->next, &rest);
        start_cond(t, v, NULL);
        if (!v)
            return skip_cond(rest);
        return rest;
    }
    if (tok_word(t, "ifdef") || tok_word(t, "ifndef")) {
        Tok *n = t->next;
        if (n->kind != T_IDENT)
            fe_error(n, TR("Makroname erwartet", "macro name expected"));
        int v = n->name->macro != NULL;
        if (tok_word(t, "ifndef"))
            v = !v;
        start_cond(t, v, first_in_file && tok_word(t, "ifndef") ? n->name : NULL);
        rest = skip_line(n->next);
        if (!v)
            return skip_cond(rest);
        return rest;
    }
    if (tok_word(t, "elif")) {
        if (!conds || conds->inelse)
            fe_error(t, TR("#elif ohne #if", "#elif without #if"));
        conds->guard = NULL;
        if (conds->taken) {
            rest = skip_line(t->next);
            return skip_cond(rest);
        }
        int v = eval_if(t->next, &rest);
        conds->taken = v;
        if (!v)
            return skip_cond(rest);
        return rest;
    }
    if (tok_word(t, "else")) {
        if (!conds || conds->inelse)
            fe_error(t, TR("#else ohne #if", "#else without #if"));
        conds->inelse = 1;
        conds->guard = NULL;
        rest = skip_line(t->next);
        if (conds->taken)
            return skip_cond(rest);
        conds->taken = 1;
        return rest;
    }
    if (tok_word(t, "endif")) {
        if (!conds)
            fe_error(t, TR("#endif ohne #if", "#endif without #if"));
        rest = skip_line(t->next);
        /* #ifndef X ... #endif around the whole file: it need not be read again */
        if (conds->guard && rest->kind == T_EOF && rest->file == t->file && rest->next) {
            Guard *g = guard_of(t->file->name, 1);
            g->macro = conds->guard;
        }
        conds = conds->next;
        return rest;
    }
    if (tok_word(t, "error")) {
        Tok *line = line_tokens(t->next, &rest);
        Buf b = {0};
        for (Tok *x = line; x->kind != T_EOF; x = x->next) {
            if (b.n && x->space)
                buf_putc(&b, ' ');
            buf_put(&b, x->s, x->len);
        }
        buf_putc(&b, 0);
        fe_error(t, "#error %s", b.s);
    }
    if (tok_word(t, "warning")) {
        Tok *line = line_tokens(t->next, &rest);
        Buf b = {0};
        for (Tok *x = line; x->kind != T_EOF; x = x->next) {
            if (b.n && x->space)
                buf_putc(&b, ' ');
            buf_put(&b, x->s, x->len);
        }
        buf_putc(&b, 0);
        fe_warn(t, "#warning %s", b.s);
        free(b.s);
        return rest;
    }
    if (tok_word(t, "pragma")) {
        if (tok_word(t->next, "once"))
            guard_of(t->file->name, 1)->once = 1;
        return skip_line(t->next);
    }
    if (tok_word(t, "line") || t->kind == T_NUM || tok_word(t, "ident") || tok_word(t, "sccs") ||
        tok_word(t, "assert") || tok_word(t, "unassert"))
        return skip_line(t->next);
    fe_error(t, TR("unbekannte Anweisung: #%.*s", "unknown directive: #%.*s"), t->len, t->s);
    return NULL;
}

/* _Pragma("...") goes away */
static Tok *pragma_op(Tok *t) {
    Tok *n = t->next;
    if (!tok_is(n, '(') || n->next->kind != T_STR || !tok_is(n->next->next, ')'))
        fe_error(t, TR("_Pragma(\"...\") erwartet", "_Pragma(\"...\") expected"));
    return n->next->next->next;
}

Tok *pp_file(char *path) {
    File *f;
    Tok *t = read_tokens(path, &f);
    if (!t)
        return NULL;
    conds = NULL;
    founds = NULL;
    fresh_file = f;
    Tok head, *cur = &head;
    head.next = NULL;
    for (;;) {
        if (t->kind == T_EOF) {
            if (!t->next)
                break;
            t = t->next; /* the end of an included file */
            continue;
        }
        if (t->bol && tok_is(t, '#')) {
            t = directive(t, NULL);
            continue;
        }
        if (fresh_file && fresh_file != t->file)
            ;
        fresh_file = NULL;
        if (t->kind == T_IDENT && t->name->macro && !t->noexp) {
            Tok *e = expand(t);
            if (e) {
                t = e;
                continue;
            }
        }
        if (tok_word(t, "_Pragma") && !t->name->macro) {
            t = pragma_op(t);
            continue;
        }
        cur = cur->next = t;
        t = t->next;
    }
    if (conds)
        fe_error(conds->tok, TR("#if ohne #endif", "#if without #endif"));
    cur->next = t;
    return head.next;
}
