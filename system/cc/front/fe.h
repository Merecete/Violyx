/* The front end of cc, Violyx's own: it reads C (C11 with the common GNU additions), and writes
 * the intermediate language for the backend (vbe.c) and the data of the program as assembly.
 *
 *   lex.c    memory, files, names, tokens
 *   pp.c     the preprocessor
 *   parse.c  types, declarations, statements, expressions, constants
 *   gen.c    the intermediate language and the data
 *
 * BSD-3-Clause, (c) 2026-2027 Merecete */
#ifndef FE_H
#define FE_H
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef int64_t i64;
typedef uint64_t u64;

/* ---------- memory: all of it goes at the end of each C file ---------- */
void *fe_alloc(size_t n); /* zeroed */
char *fe_strndup(const char *s, size_t n);
char *fe_strdup(const char *s);
char *fe_format(const char *fmt, ...);
void fe_free_all(void);

/* a growing buffer of text */
typedef struct {
    char *s;
    size_t n, cap;
} Buf;
void buf_put(Buf *b, const char *s, size_t n);
void buf_puts(Buf *b, const char *s);
void buf_putc(Buf *b, int c);
void buf_printf(Buf *b, const char *fmt, ...);

/* ---------- names: every identifier once ---------- */
struct Macro;
struct Sym;
typedef struct Name {
    struct Name *next; /* in the hash table */
    char *s;
    int len;
    int kw;              /* a keyword: its number */
    struct Macro *macro; /* defined as a macro */
    struct Sym *sym;     /* what it means now: variable, typedef, enum constant */
    struct Sym *tag;     /* struct, union, enum tag */
    int permanent;       /* made before the first file: stays */
    struct Var *global;  /* the variable or function of that name at file scope */
} Name;
Name *intern(const char *s, int len);

/* ---------- files and tokens ---------- */
typedef struct File {
    char *name;
    char *text;
    int id;
} File;

enum { T_EOF, T_IDENT, T_PUNCT, T_NUM, T_STR, T_CHAR };
enum {
    P_ARROW = 256, P_INC, P_DEC, P_SHL, P_SHR, P_LE, P_GE, P_EQ, P_NE, P_AND, P_OR, P_MULEQ,
    P_DIVEQ, P_MODEQ, P_ADDEQ, P_SUBEQ, P_SHLEQ, P_SHREQ, P_ANDEQ, P_XOREQ, P_OREQ, P_HASHHASH,
    P_ELLIPSIS
};

typedef struct Hide {
    struct Hide *next;
    Name *name;
} Hide;

typedef struct Tok {
    struct Tok *next;
    short kind;
    short punct;
    char bol;   /* first on its line */
    char space; /* space before it */
    char noexp; /* not to be expanded (a macro name that was blocked) */
    Name *name;
    char *s; /* its text */
    int len;
    File *file;
    int line;
    Hide *hide;
} Tok;

extern File *fe_files[1024];
extern int fe_nfiles;
File *fe_read_file(char *path);
Tok *fe_tokenize(File *f);
Tok *tok_copy(Tok *t);
void fe_permanent(int on);
unsigned fe_escape(char **pp, int wide, Tok *t);
i64 fe_char_value(Tok *t, int *uns);
void fe_error(Tok *t, const char *fmt, ...);
void fe_warn(Tok *t, const char *fmt, ...);
int tok_is(Tok *t, int punct);
int tok_word(Tok *t, const char *w);
char *tok_text(Tok *t);

/* ---------- the preprocessor ---------- */
void pp_init(void);                /* the predefined macros (again after pp_reset) */
void pp_reset(void);               /* all macros of a file away */
void pp_define(char *name, char *val);
void pp_undef(char *name);
void pp_include_dir(char *dir);
void pp_set_include_dir(int i, char *dir);
int pp_ninclude(void);
Tok *pp_file(char *path); /* the tokens of the file, preprocessed; NULL: not found */
extern char *fe_base_file;
extern char *fe_file_prefix; /* taken away from the front of __FILE__ (build.c: the source folder) */

/* ---------- keywords ---------- */
enum {
    K_NONE, K_VOID, K_BOOL, K_CHAR, K_SHORT, K_INT, K_LONG, K_FLOAT, K_DOUBLE, K_SIGNED,
    K_UNSIGNED, K_STRUCT, K_UNION, K_ENUM, K_TYPEDEF, K_STATIC, K_EXTERN, K_AUTO, K_REGISTER,
    K_INLINE, K_CONST, K_VOLATILE, K_RESTRICT, K_NORETURN, K_ALIGNAS, K_ALIGNOF, K_ATOMIC,
    K_THREAD, K_SIZEOF, K_TYPEOF, K_IF, K_ELSE, K_WHILE, K_DO, K_FOR, K_SWITCH, K_CASE,
    K_DEFAULT, K_BREAK, K_CONTINUE, K_GOTO, K_RETURN, K_STATIC_ASSERT, K_GENERIC, K_ASM,
    K_ATTRIBUTE, K_EXTENSION, K_COMPLEX, K_INT128, K_BUILTIN_VA_LIST, K_AUTO_TYPE
};

/* ---------- types ---------- */
enum {
    TY_VOID, TY_BOOL, TY_CHAR, TY_SHORT, TY_INT, TY_LONG, TY_FLOAT, TY_DOUBLE, TY_ENUM, TY_PTR,
    TY_ARRAY, TY_FUNC, TY_STRUCT, TY_UNION
};

struct Node;
struct Var;
typedef struct Type Type;

typedef struct Member {
    struct Member *next;
    Name *name;
    Type *ty;
    int offset;
    int bitw;   /* a bit field: its width (0 = not one) */
    int bitoff; /* its first bit in the unit at offset */
    Tok *tok;
} Member;

typedef struct Param {
    struct Param *next;
    Name *name;
    Type *ty;
} Param;

struct Type {
    int kind;
    int size, align;
    char uns;   /* unsigned */
    char cnst;  /* const */
    char vol;   /* volatile */
    char ld;    /* long double (the same as double here) */
    Type *base; /* pointer, array */
    int len;    /* array: the number of elements, -1 not known */
    struct Node *vlalen; /* a variable-length array: the expression of its length */
    struct Var *vlasize; /* ... and the variable that holds its size in bytes */
    Member *mem;  /* struct, union */
    int complete; /* struct, union, enum */
    int flexible; /* a struct with a flexible array at its end */
    int packed;
    Name *tag;
    Type *ret; /* function */
    Param *params;
    int variadic;
    int oldstyle; /* f() without a prototype */
    int msabi;    /* a function of the Microsoft x64 convention (__attribute__((ms_abi)), UEFI) */
    Type *origin; /* a qualified copy: the type it came from */
    Type *quals;  /* the qualified copies of a struct, union or enum made while it was incomplete
                   * (on a copy: the next one); they are completed with it */
    int aggid;    /* the number of the aggregate type in the IL (+1) */
};

extern Type *ty_void, *ty_bool, *ty_char, *ty_schar, *ty_uchar, *ty_short, *ty_ushort, *ty_int,
    *ty_uint, *ty_long, *ty_ulong, *ty_float, *ty_double, *ty_ldouble;

Type *ptr_to(Type *base);
Type *array_of(Type *base, int len);
Type *func_type(Type *ret);
Type *qualified(Type *t, int cnst, int vol);
Type *unqual(Type *t);
int is_integer(Type *t);
int is_flonum(Type *t);
int is_arith(Type *t);
int is_scalar(Type *t);
int is_ptr(Type *t); /* pointer or array */
int is_agg(Type *t);
int same_type(Type *a, Type *b);

/* ---------- the tree ---------- */
enum {
    N_NUM, N_FNUM, N_STR, N_VAR, N_FUNCNAME, N_ADDR, N_DEREF, N_MEMBER, N_CAST, N_NEG, N_NOT,
    N_BITNOT, N_ADD, N_SUB, N_MUL, N_DIV, N_MOD, N_AND, N_OR, N_XOR, N_SHL, N_SHR, N_EQ, N_NE,
    N_LT, N_LE, N_LOGAND, N_LOGOR, N_ASSIGN, N_OPASSIGN, N_PREINC, N_POSTINC, N_COND, N_COMMA,
    N_CALL, N_STMTEXPR, N_INIT, N_VASTART, N_VAARG, N_ALLOCA, N_BUILTIN, N_MEMZERO, N_VLASIZE,
    N_LABELADDR,
    /* statements */
    N_BLOCK, N_EXPR, N_IF, N_WHILE, N_DO, N_FOR, N_SWITCH, N_CASE, N_BREAK, N_CONTINUE, N_GOTO,
    N_LABEL, N_RETURN, N_NULL, N_DECL, N_GOTOEXPR, N_ASM
};

/* inline assembly: asm volatile("tmpl" : outputs : inputs : clobbers) */
#define ASM_MAXOP 30
typedef struct AsmOp {
    char cons[16];     /* the constraint as written, e.g. "=r", "+a", "Nd" */
    struct Node *e;    /* the lvalue (outputs) or the value (inputs) */
} AsmOp;
typedef struct Asm {
    char *tmpl;        /* the template, escapes resolved */
    int nout, nin;     /* the operands: the outputs first */
    AsmOp op[ASM_MAXOP];
    char clob[256];    /* the clobbers, separated by commas */
} Asm;

typedef struct Node {
    int kind;
    Type *ty;
    Tok *tok;
    struct Node *l, *r;
    struct Node *cond, *then, *els, *init, *inc, *body;
    struct Node *next; /* statements of a block, arguments of a call */
    struct Var *var;
    Member *mem;
    i64 ival;
    double fval;
    int op;        /* N_OPASSIGN: the operation; N_PREINC, N_POSTINC: +1 or -1; N_BUILTIN */
    int id;        /* labels, cases */
    i64 lo, hi;    /* case lo ... hi */
    struct Node *cases; /* a switch: its cases */
    struct Node *dflt;
    Name *label;
    char *str;     /* N_STR: the bytes */
    int strlen_;
    int brk, cont; /* the labels of break and continue */
    Type *fty;     /* N_CALL: the type of the function */
    struct Var *tmp; /* a hidden variable (a struct returned, a compound literal) */
    Asm *asmi;     /* N_ASM; its operand expressions are also chained in body */
} Node;

/* variables and functions */
typedef struct Var {
    struct Var *next;
    Name *name;
    char *asmname;
    char *section; /* __attribute__((section("name"))) */
    int nosp;      /* a function without the stack guard (no_stack_protector) */
    Type *ty;
    Tok *tok;
    int local;
    int isstatic;
    int isextern;
    int isdef; /* defined here (a global with storage, a function with a body) */
    int isinline;
    int istentative;
    int align;
    int addrtaken;
    int vol;
    int used;
    int slot;            /* gen: the temporary of its slot */
    int id;
    struct Node *body;   /* a function */
    struct Var *params;  /* a function: its parameters (locals) */
    struct Var *locals;  /* a function: all its local variables */
    struct Var *vaarea;  /* a variadic function: the va_list of va_start */
    int nlabels;
    int ncalls;  /* gen: how often it is called (+1000 if its address is taken) */
    int nnodes;  /* gen: the size of its body, -1 not counted yet; -2 cannot be put inline */
    int rec;     /* gen: part of a cycle of calls (recursive): not put inline */
    int sccidx, scclow, onstk; /* gen: for finding the cycles */
    /* a global with an initializer: the bytes and where addresses go */
    char *data;
    struct Reloc *rel;
    int isstr; /* a string literal */
    struct Var *pnext;  /* the next parameter */
    struct Var *vlaptr; /* a variable-length array: the variable holding its address */
    int nosetjmp;       /* gen: the function calls setjmp */
} Var;

typedef struct Reloc {
    struct Reloc *next;
    int offset;
    char *sym;
    i64 addend;
} Reloc;

/* ---------- parse.c ---------- */
Var *fe_parse(Tok *t); /* the list of all globals and functions */
i64 const_eval(Node *n);
int is_const_expr(Node *n);
void parse_init(void);  /* the keywords, once */
void parse_reset(void); /* the names of a file away */

/* ---------- gen.c ---------- */
void fe_gen(Var *prog, Buf *il, Buf *data);
extern int vbe_noxmm, vbe_stackprot; /* vbe: no xmm registers; stack guard */
extern Buf fe_topasm; /* asm("...") outside functions, given out with the data */
int fe_aggid(Type *t);

/* ---------- the whole thing, for driver.c ---------- */
char *fe_compile(char *path, size_t *len); /* the assembly; NULL: could not be read */
void fe_init(void);
void fe_reset(void);

/* given by the program around it (driver.c, or the test driver) */
char *cc_embedded(char *path);
int fe_exists(char *path);
void cc_report_error(char *filename, int line_no, char *fmt, va_list ap);
int fe_english(void);
#define TR(de, en) (fe_english() ? (en) : (de))
void vbe_compile(FILE *in, FILE *out);
void vbe_compile_mem(char *il, size_t len, FILE *out);

#endif
