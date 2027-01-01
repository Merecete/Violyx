/* lex.c: memory, names, files and tokens.
 * BSD-3-Clause, (c) 2026-2027 Merecete */
#include "fe.h"

/* ---------- memory ---------- */
typedef struct Chunk {
    struct Chunk *next;
    size_t used, size;
} Chunk;
static Chunk *chunks;
static int perm; /* names made now stay for all files */

static void oom(void) {
    fprintf(stderr, "%s", TR("cc: zu wenig Speicher\n", "cc: out of memory\n"));
    exit(1);
}
void *fe_alloc(size_t n) {
    n = (n + 15) & ~(size_t)15;
    if (perm) {
        void *p = calloc(1, n);
        if (!p)
            oom();
        return p;
    }
    if (!chunks || chunks->used + n > chunks->size) {
        size_t sz = n > (1 << 20) - 64 ? n + 64 : (1 << 20);
        Chunk *c = calloc(1, sizeof(Chunk) + 16 + sz);
        if (!c)
            oom();
        c->size = sz;
        c->next = chunks;
        chunks = c;
    }
    char *p = (char *)chunks + sizeof(Chunk) + 16 + chunks->used;
    chunks->used += n;
    return p;
}
char *fe_strndup(const char *s, size_t n) {
    char *d = fe_alloc(n + 1);
    memcpy(d, s, n);
    d[n] = 0;
    return d;
}
char *fe_strdup(const char *s) {
    return fe_strndup(s, strlen(s));
}
char *fe_format(const char *fmt, ...) {
    char tmp[512];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(tmp, sizeof tmp, fmt, ap);
    va_end(ap);
    if (n < (int)sizeof tmp)
        return fe_strndup(tmp, n);
    char *d = fe_alloc(n + 1);
    va_start(ap, fmt);
    vsnprintf(d, n + 1, fmt, ap);
    va_end(ap);
    return d;
}
static void reset_names(void);
void fe_free_all(void) {
    reset_names();
    while (chunks) {
        Chunk *n = chunks->next;
        free(chunks);
        chunks = n;
    }
    fe_nfiles = 0;
}

void buf_put(Buf *b, const char *s, size_t n) {
    if (b->n + n + 1 > b->cap) {
        size_t c = b->cap ? b->cap : 4096;
        while (c < b->n + n + 1)
            c *= 2;
        char *x = realloc(b->s, c);
        if (!x)
            oom();
        b->s = x;
        b->cap = c;
    }
    memcpy(b->s + b->n, s, n);
    b->n += n;
    b->s[b->n] = 0;
}
void buf_puts(Buf *b, const char *s) {
    buf_put(b, s, strlen(s));
}
void buf_putc(Buf *b, int c) {
    char ch = (char)c;
    buf_put(b, &ch, 1);
}
void buf_printf(Buf *b, const char *fmt, ...) {
    char tmp[256];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(tmp, sizeof tmp, fmt, ap);
    va_end(ap);
    if (n < (int)sizeof tmp) {
        buf_put(b, tmp, n);
        return;
    }
    char *d = malloc(n + 1);
    if (!d)
        oom();
    va_start(ap, fmt);
    vsnprintf(d, n + 1, fmt, ap);
    va_end(ap);
    buf_put(b, d, n);
    free(d);
}

/* ---------- names ---------- */
#define NHASH 8192
static Name *names[NHASH];
static unsigned hash(const char *s, int n) {
    unsigned h = 2166136261u;
    for (int i = 0; i < n; i++)
        h = (h ^ (unsigned char)s[i]) * 16777619u;
    return h;
}
Name *intern(const char *s, int len) {
    unsigned h = hash(s, len) & (NHASH - 1);
    for (Name *n = names[h]; n; n = n->next)
        if (n->len == len && !memcmp(n->s, s, len))
            return n;
    Name *n = fe_alloc(sizeof(Name));
    n->s = fe_strndup(s, len);
    n->len = len;
    n->permanent = perm;
    n->next = names[h];
    names[h] = n;
    return n;
}
static void reset_names(void) {
    for (int h = 0; h < NHASH; h++) {
        Name **pp = &names[h];
        while (*pp) {
            Name *n = *pp;
            if (!n->permanent) {
                *pp = n->next;
                continue;
            }
            n->macro = NULL;
            n->sym = NULL;
            n->tag = NULL;
            n->global = NULL;
            pp = &n->next;
        }
    }
}
void fe_permanent(int on) {
    perm = on;
}

/* ---------- errors ---------- */
static void show(Tok *t, const char *kind, const char *fmt, va_list ap) {
    if (t && t->file) {
        fprintf(stderr, "%s:%d: %s", t->file->name, t->line, kind);
        vfprintf(stderr, fmt, ap);
        fputc('\n', stderr);
        /* the line, and where in it */
        char *p = t->s, *b = t->s, *e = t->s;
        if (p && p >= t->file->text && p < t->file->text + strlen(t->file->text)) {
            while (b > t->file->text && b[-1] != '\n')
                b--;
            while (*e && *e != '\n')
                e++;
            fprintf(stderr, "  %.*s\n  ", (int)(e - b), b);
            for (char *q = b; q < p; q++)
                fputc(*q == '\t' ? '\t' : ' ', stderr);
            fprintf(stderr, "^\n");
        }
    } else {
        fprintf(stderr, "cc: %s", kind);
        vfprintf(stderr, fmt, ap);
        fputc('\n', stderr);
    }
}
void fe_error(Tok *t, const char *fmt, ...) {
    va_list ap, ap2;
    va_start(ap, fmt);
    va_copy(ap2, ap);
    cc_report_error(t && t->file ? t->file->name : NULL, t ? t->line : 0, (char *)fmt, ap2);
    va_end(ap2);
    show(t, TR("Fehler: ", "error: "), fmt, ap);
    va_end(ap);
    exit(1);
}
void fe_warn(Tok *t, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    show(t, TR("Warnung: ", "warning: "), fmt, ap);
    va_end(ap);
}

int tok_is(Tok *t, int punct) {
    return t->kind == T_PUNCT && t->punct == punct;
}
int tok_word(Tok *t, const char *w) {
    return t->kind == T_IDENT && t->len == (int)strlen(w) && !memcmp(t->s, w, t->len);
}
char *tok_text(Tok *t) {
    return fe_strndup(t->s, t->len);
}
Tok *tok_copy(Tok *t) {
    Tok *c = fe_alloc(sizeof(Tok));
    *c = *t;
    c->next = NULL;
    return c;
}

/* ---------- files ---------- */
File *fe_files[1024];
int fe_nfiles;

File *fe_read_file(char *path) {
    char *text = cc_embedded(path);
    if (!text) {
        FILE *f = fopen(path, "rb");
        if (!f)
            return NULL;
        Buf b = {0};
        char tmp[8192];
        for (;;) {
            size_t n = fread(tmp, 1, sizeof tmp, f);
            if (!n)
                break;
            buf_put(&b, tmp, n);
        }
        fclose(f);
        text = fe_strndup(b.s ? b.s : "", b.n);
        free(b.s);
    } else {
        char *t = fe_strdup(text);
        free(text);
        text = t;
    }
    File *fl = fe_alloc(sizeof(File));
    fl->name = fe_strdup(path);
    fl->text = text;
    fl->id = fe_nfiles;
    if (fe_nfiles < 1024)
        fe_files[fe_nfiles++] = fl;
    return fl;
}

/* ---------- tokens ---------- */
static int isid1(int c) {
    return c >= 'a' && c <= 'z' || c >= 'A' && c <= 'Z' || c == '_' || c == '$' || c >= 0x80;
}
static int isid(int c) {
    return isid1(c) || c >= '0' && c <= '9';
}

/* the splices (backslash, newline) out; the lines they took come back after the next newline so
 * the line numbers stay right */
static void splice(char *s) {
    char *r = s, *w = s;
    int pending = 0;
    while (*r) {
        if (r[0] == '\\' && r[1] == '\n') {
            r += 2;
            pending++;
        } else if (r[0] == '\\' && r[1] == '\r' && r[2] == '\n') {
            r += 3;
            pending++;
        } else if (*r == '\r' && r[1] == '\n') {
            r++;
        } else if (*r == '\n') {
            *w++ = *r++;
            for (; pending; pending--)
                *w++ = '\n';
        } else
            *w++ = *r++;
    }
    for (; pending; pending--)
        *w++ = '\n';
    *w = 0;
}

static const struct {
    const char *s;
    int p;
} puncts[] = {
    {"<<=", P_SHLEQ}, {">>=", P_SHREQ}, {"...", P_ELLIPSIS}, {"->", P_ARROW}, {"++", P_INC},
    {"--", P_DEC}, {"<<", P_SHL}, {">>", P_SHR}, {"<=", P_LE}, {">=", P_GE}, {"==", P_EQ},
    {"!=", P_NE}, {"&&", P_AND}, {"||", P_OR}, {"*=", P_MULEQ}, {"/=", P_DIVEQ},
    {"%=", P_MODEQ}, {"+=", P_ADDEQ}, {"-=", P_SUBEQ}, {"&=", P_ANDEQ}, {"^=", P_XOREQ},
    {"|=", P_OREQ}, {"##", P_HASHHASH}, {"<:", '['}, {":>", ']'}, {"<%", '{'}, {"%>", '}'},
    {"%:", '#'},
};

Tok *fe_tokenize(File *f) {
    splice(f->text);
    char *p = f->text;
    if ((unsigned char)p[0] == 0xEF && (unsigned char)p[1] == 0xBB && (unsigned char)p[2] == 0xBF)
        p += 3;
    Tok head, *cur = &head;
    head.next = NULL;
    int line = 1, bol = 1, space = 0;
    while (*p) {
        char c = *p;
        if (c == '\n') {
            p++;
            line++;
            bol = 1;
            space = 0;
            continue;
        }
        if (c == ' ' || c == '\t' || c == '\r' || c == '\f' || c == '\v') {
            p++;
            space = 1;
            continue;
        }
        if (c == '/' && p[1] == '/') {
            while (*p && *p != '\n')
                p++;
            space = 1;
            continue;
        }
        if (c == '/' && p[1] == '*') {
            char *e = strstr(p + 2, "*/");
            if (!e) {
                Tok t = {0};
                t.file = f, t.line = line, t.s = p, t.len = 2;
                fe_error(&t, TR("Kommentar ohne Ende", "unterminated comment"));
            }
            for (char *q = p; q < e; q++)
                if (*q == '\n')
                    line++;
            p = e + 2;
            space = 1;
            continue;
        }
        Tok *t = fe_alloc(sizeof(Tok));
        t->file = f;
        t->line = line;
        t->bol = (char)bol;
        t->space = (char)space;
        t->s = p;
        bol = space = 0;
        cur = cur->next = t;
        /* a number: pp-number */
        if (c >= '0' && c <= '9' || c == '.' && p[1] >= '0' && p[1] <= '9') {
            char *q = p + 1;
            for (;;) {
                if ((q[0] == 'e' || q[0] == 'E' || q[0] == 'p' || q[0] == 'P') &&
                    (q[1] == '+' || q[1] == '-'))
                    q += 2;
                else if (isid(*q) || *q == '.')
                    q++;
                else
                    break;
            }
            t->kind = T_NUM;
            t->len = (int)(q - p);
            p = q;
            continue;
        }
        /* strings and characters, with their prefixes */
        {
            int pre = 0;
            if (c == 'u' && p[1] == '8' && (p[2] == '"' || p[2] == '\''))
                pre = 2;
            else if ((c == 'u' || c == 'U' || c == 'L') && (p[1] == '"' || p[1] == '\''))
                pre = 1;
            char q = p[pre];
            if (q == '"' || q == '\'' ) {
                if (pre || c == '"' || c == '\'') {
                    char *e = p + pre + 1;
                    while (*e && *e != q) {
                        if (*e == '\n') {
                            fe_error(t, q == '"' ? TR("Zeichenkette ohne Ende",
                                                      "unterminated string")
                                                 : TR("Zeichen ohne Ende",
                                                      "unterminated character"));
                        }
                        if (*e == '\\' && e[1])
                            e++;
                        e++;
                    }
                    if (!*e)
                        fe_error(t, TR("Zeichenkette ohne Ende", "unterminated string"));
                    e++;
                    t->kind = q == '"' ? T_STR : T_CHAR;
                    t->len = (int)(e - p);
                    p = e;
                    continue;
                }
            }
        }
        if (isid1((unsigned char)c)) {
            char *q = p + 1;
            while (isid((unsigned char)*q))
                q++;
            t->kind = T_IDENT;
            t->len = (int)(q - p);
            t->name = intern(p, t->len);
            p = q;
            continue;
        }
        /* punctuation */
        t->kind = T_PUNCT;
        int done = 0;
        for (unsigned i = 0; i < sizeof puncts / sizeof puncts[0]; i++) {
            int n = (int)strlen(puncts[i].s);
            if (!strncmp(p, puncts[i].s, n)) {
                t->punct = (short)puncts[i].p;
                t->len = n;
                p += n;
                done = 1;
                break;
            }
        }
        if (done)
            continue;
        if (strchr("+-*/%&|^~!=<>?:;,.()[]{}#\\@`", c)) {
            t->punct = c;
            t->len = 1;
            p++;
            continue;
        }
        t->len = 1;
        fe_error(t, TR("unbekanntes Zeichen", "invalid character"));
    }
    Tok *e = fe_alloc(sizeof(Tok));
    e->kind = T_EOF;
    e->file = f;
    e->line = line;
    e->bol = 1;
    e->s = p;
    cur->next = e;
    return head.next;
}
