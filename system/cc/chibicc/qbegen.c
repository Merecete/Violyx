// Violyx: the functions of a program as QBE intermediate language, for the optimizing backend
// (third_party/qbe). codegen.c asks qbe_can() for each function; the ones QBE cannot take (inline
// assembly, labels as values, long double, variable-length arrays, alloca, atomics, setjmp,
// thread-local variables) it still makes itself. QBE keeps the local variables in registers
// wherever their address is not taken, and optimizes the rest (constants, common expressions,
// loops); the code it makes follows the same calling convention, so both kinds of functions
// call each other freely.
//
// Copyright (c) 2026, Merecete. SPDX-License-Identifier: BSD-3-Clause

#include "chibicc.h"

static FILE *out;      // the function being made (its body)
static FILE *startout; // its first block: the slots of the variables, the parameters
static FILE *tyout;    // the aggregate types, written before all functions
static int ntmp, nlbl;
static int ended;      // the last instruction was a jump: the next one needs a label
static Obj *cur_fn;

__attribute__((format(printf, 1, 2)))
static void P(char *fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  vfprintf(out, fmt, ap);
  va_end(ap);
  fputc('\n', out);
}

// an instruction: after a jump, QBE wants a new block first
__attribute__((format(printf, 1, 2)))
static void I(char *fmt, ...) {
  if (ended) {
    fprintf(out, "@q%d\n", ++nlbl);
    ended = 0;
  }
  fputc('\t', out);
  va_list ap;
  va_start(ap, fmt);
  vfprintf(out, fmt, ap);
  va_end(ap);
  fputc('\n', out);
}

static void label(int l) {
  fprintf(out, "@q%d\n", l);
  ended = 0;
}

// A label of the program, or of chibicc (".L..5"). A function put inline gets its labels once for
// every place it is put: "inst" tells them apart.
static int inst;
static void ulabel(char *name) {
  fprintf(out, "@u%s.%d\n", name, inst);
  ended = 0;
}
static void ujmp(char *name) {
  I("jmp @u%s.%d", name, inst);
  ended = 1;
}

static void jmp(int l) {
  I("jmp @q%d", l);
  ended = 1;
}

static void jnz(int t, int yes, int no) {
  I("jnz %%t%d, @q%d, @q%d", t, yes, no);
  ended = 1;
}

static int tmp(void) { return ++ntmp; }

// ---------- types ----------

// the class of a value of this type in QBE: w, l, s or d
static char cls(Type *ty) {
  switch (ty->kind) {
  case TY_BOOL:
  case TY_CHAR:
  case TY_SHORT:
  case TY_INT:
  case TY_ENUM:
    return 'w';
  case TY_FLOAT:
    return 's';
  case TY_DOUBLE:
    return 'd';
  default:
    return 'l'; // long, pointer, and the address of an array, struct, union or function
  }
}

static bool is_agg(Type *ty) {
  return ty->kind == TY_STRUCT || ty->kind == TY_UNION;
}

// same as in codegen.c: only floating-point members in the byte range [lo, hi)
static bool flo(Type *ty, int lo, int hi, int offset) {
  if (is_agg(ty)) {
    for (Member *mem = ty->members; mem; mem = mem->next)
      if (!flo(mem->ty, lo, hi, offset + mem->offset))
        return false;
    return true;
  }
  if (ty->kind == TY_ARRAY) {
    for (int i = 0; i < ty->array_len; i++)
      if (!flo(ty->base, lo, hi, offset + ty->base->size * i))
        return false;
    return true;
  }
  return offset < lo || hi <= offset || ty->kind == TY_FLOAT || ty->kind == TY_DOUBLE;
}

// The aggregate types: QBE only needs to know how the ABI passes them, eight bytes at a time
// (floating point or integer), and their size and alignment.
static Type **agg_ty;
static int nagg, cagg;

static int agg_id(Type *ty) {
  for (int i = 0; i < nagg; i++)
    if (agg_ty[i] == ty || (agg_ty[i]->size == ty->size && agg_ty[i]->align == ty->align &&
                            ty->size > 16))
      return i;
  if (nagg == cagg) {
    cagg = cagg ? cagg * 2 : 32;
    agg_ty = realloc(agg_ty, sizeof(Type *) * cagg);
  }
  agg_ty[nagg] = ty;
  int al = ty->align < 1 ? 1 : ty->align;
  fprintf(tyout, "type :a%d = align %d {", nagg, al);
  if (ty->size > 16 || ty->size == 0) {
    fprintf(tyout, " b %d }\n", ty->size ? ty->size : 1);
  } else {
    for (int lo = 0; lo < ty->size; lo += 8) {
      int n = ty->size - lo < 8 ? ty->size - lo : 8;
      if (lo)
        fputc(',', tyout);
      if (flo(ty, lo, lo + 8, 0) && (n == 4 || n == 8))
        fprintf(tyout, " %s", n == 4 ? "s" : "d");
      else if (n == 8)
        fprintf(tyout, " l");
      else if (n == 4)
        fprintf(tyout, " w");
      else
        fprintf(tyout, " b %d", n);
    }
    fprintf(tyout, " }\n");
  }
  return nagg++;
}

// the type of a parameter, an argument or a return value, as the ABI passes it
static char abibuf[4][16];
static int abin;
static char *abity(Type *ty) {
  char *b = abibuf[abin++ & 3];
  switch (ty->kind) {
  case TY_BOOL:
    return "ub";
  case TY_CHAR:
    return ty->is_unsigned ? "ub" : "sb";
  case TY_SHORT:
    return ty->is_unsigned ? "uh" : "sh";
  case TY_STRUCT:
  case TY_UNION:
    snprintf(b, 16, ":a%d", agg_id(ty));
    return b;
  default:
    b[0] = cls(ty);
    b[1] = 0;
    return b;
  }
}

// a value that came in with a sub-word type: its upper bits are not set
static int widen(Type *ty, int t) {
  int r;
  switch (ty->kind) {
  case TY_BOOL:
    r = tmp();
    I("%%t%d =w extub %%t%d", r, t);
    return r;
  case TY_CHAR:
    r = tmp();
    I("%%t%d =w ext%sb %%t%d", r, ty->is_unsigned ? "u" : "s", t);
    return r;
  case TY_SHORT:
    r = tmp();
    I("%%t%d =w ext%sh %%t%d", r, ty->is_unsigned ? "u" : "s", t);
    return r;
  }
  return t;
}

// ---------- can QBE make this function? ----------

static bool bad;

static void scan_ty(Type *ty) {
  if (!ty)
    return;
  if (ty->kind == TY_LDOUBLE || ty->kind == TY_VLA)
    bad = true;
}

static void scan(Node *n) {
  for (; n && !bad; n = n->next) {
    scan_ty(n->ty);
    switch (n->kind) {
    case ND_ASM:
    case ND_GOTO_EXPR:
    case ND_LABEL_VAL:
    case ND_CAS:
    case ND_EXCH:
    case ND_VLA_PTR:
      bad = true;
      return;
    case ND_VAR:
      scan_ty(n->var->ty);
      if (n->var->is_tls)
        bad = true;
      break;
    case ND_FUNCALL:
      if (n->lhs->kind == ND_VAR) {
        char *f = n->lhs->var->name;
        if (!strcmp(f, "alloca") || !strcmp(f, "setjmp") || !strcmp(f, "_setjmp") ||
            !strcmp(f, "__builtin_setjmp") || !strcmp(f, "sigsetjmp"))
          bad = true;
      }
      if (n->func_ty)
        scan_ty(n->func_ty->return_ty);
      break;
    }
    // the parts of the node; "next" is followed by the loop
    Node *kids[] = {n->lhs, n->rhs, n->cond, n->then, n->els, n->init, n->inc, n->body,
                    n->args, n->cas_addr, n->cas_old, n->cas_new, n->atomic_expr};
    for (int i = 0; i < (int)(sizeof(kids) / sizeof(kids[0])); i++)
      if (kids[i] && kids[i] != n)
        scan(kids[i]);
  }
}

bool qbe_can(Obj *fn) {
  bad = false;
  scan_ty(fn->ty->return_ty);
  for (Obj *v = fn->locals; v && !bad; v = v->next)
    scan_ty(v->ty);
  if (!bad)
    scan(fn->body);
  return !bad;
}

// does the function call setjmp? (codegen.c then saves the callee-saved registers in it)
static bool sj;
static void scan_sj(Node *n) {
  for (; n && !sj; n = n->next) {
    if (n->kind == ND_FUNCALL && n->lhs->kind == ND_VAR) {
      char *f = n->lhs->var->name;
      if (!strcmp(f, "setjmp") || !strcmp(f, "_setjmp") || !strcmp(f, "__builtin_setjmp") ||
          !strcmp(f, "sigsetjmp"))
        sj = true;
    }
    Node *kids[] = {n->lhs, n->rhs, n->cond, n->then, n->els, n->init, n->inc, n->body,
                    n->args, n->cas_addr, n->cas_old, n->cas_new, n->atomic_expr};
    for (int i = 0; i < (int)(sizeof(kids) / sizeof(kids[0])); i++)
      if (kids[i] && kids[i] != n)
        scan_sj(kids[i]);
  }
}
bool qbe_calls_setjmp(Obj *fn) {
  sj = false;
  scan_sj(fn->body);
  return sj;
}

// ---------- values ----------

static int gen_expr(Node *node);
static void gen_stmt(Node *node);

static int con_l(long v) {
  int t = tmp();
  I("%%t%d =l copy %ld", t, v);
  return t;
}

static int load(Type *ty, int addr) {
  int t;
  switch (ty->kind) {
  case TY_ARRAY:
  case TY_STRUCT:
  case TY_UNION:
  case TY_FUNC:
    return addr; // its address stands for it
  case TY_FLOAT:
    t = tmp();
    I("%%t%d =s loads %%t%d", t, addr);
    return t;
  case TY_DOUBLE:
    t = tmp();
    I("%%t%d =d loadd %%t%d", t, addr);
    return t;
  case TY_BOOL:
    t = tmp();
    I("%%t%d =w loadub %%t%d", t, addr);
    return t;
  case TY_CHAR:
    t = tmp();
    I("%%t%d =w load%sb %%t%d", t, ty->is_unsigned ? "u" : "s", addr);
    return t;
  case TY_SHORT:
    t = tmp();
    I("%%t%d =w load%sh %%t%d", t, ty->is_unsigned ? "u" : "s", addr);
    return t;
  case TY_INT:
  case TY_ENUM:
    t = tmp();
    I("%%t%d =w loadw %%t%d", t, addr);
    return t;
  default:
    t = tmp();
    I("%%t%d =l loadl %%t%d", t, addr);
    return t;
  }
}

static void store(Type *ty, int val, int addr) {
  switch (ty->kind) {
  case TY_STRUCT:
  case TY_UNION:
    if (ty->size)
      I("blit %%t%d, %%t%d, %d", val, addr, ty->size);
    return;
  case TY_FLOAT:
    I("stores %%t%d, %%t%d", val, addr);
    return;
  case TY_DOUBLE:
    I("stored %%t%d, %%t%d", val, addr);
    return;
  case TY_ARRAY: // an array initialised from a string literal is copied by chibicc byte by byte
    I("blit %%t%d, %%t%d, %d", val, addr, ty->size);
    return;
  }
  switch (ty->size) {
  case 1:
    I("storeb %%t%d, %%t%d", val, addr);
    return;
  case 2:
    I("storeh %%t%d, %%t%d", val, addr);
    return;
  case 4:
    I("storew %%t%d, %%t%d", val, addr);
    return;
  default:
    I("storel %%t%d, %%t%d", val, addr);
  }
}

// a value as a truth value: a word that is 0 or not
static int truth(Type *ty, int t) {
  int r;
  switch (cls(ty)) {
  case 'w':
    return t;
  case 'l':
    r = tmp();
    I("%%t%d =w cnel %%t%d, 0", r, t);
    return r;
  case 's':
    r = tmp();
    I("%%t%d =w cnes %%t%d, s_0", r, t);
    return r;
  default:
    r = tmp();
    I("%%t%d =w cned %%t%d, d_0", r, t);
    return r;
  }
}

// jump on a condition
static void cond_jump(Node *c, int yes, int no) {
  if (c->kind == ND_LOGAND) {
    int mid = ++nlbl;
    cond_jump(c->lhs, mid, no);
    label(mid);
    cond_jump(c->rhs, yes, no);
    return;
  }
  if (c->kind == ND_LOGOR) {
    int mid = ++nlbl;
    cond_jump(c->lhs, yes, mid);
    label(mid);
    cond_jump(c->rhs, yes, no);
    return;
  }
  if (c->kind == ND_NOT) {
    cond_jump(c->lhs, no, yes);
    return;
  }
  int t = truth(c->ty, gen_expr(c));
  jnz(t, yes, no);
}

static int gen_addr(Node *node) {
  int t;
  switch (node->kind) {
  case ND_VAR:
    if (node->var->is_local)
      return node->var->qslot;
    t = tmp();
    I("%%t%d =l copy $%s", t, node->var->name);
    return t;
  case ND_DEREF:
    return gen_expr(node->lhs);
  case ND_COMMA:
    gen_expr(node->lhs);
    return gen_addr(node->rhs);
  case ND_MEMBER: {
    int b = gen_addr(node->lhs);
    if (!node->member->offset)
      return b;
    t = tmp();
    I("%%t%d =l add %%t%d, %d", t, b, node->member->offset);
    return t;
  }
  case ND_FUNCALL:
  case ND_ASSIGN:
  case ND_COND:
  case ND_STMT_EXPR:
    if (is_agg(node->ty))
      return gen_expr(node);
    break;
  }
  error_tok(node->tok, "not an lvalue");
}

// ---------- casts ----------

static int cast(int v, Type *from, Type *to) {
  if (to->kind == TY_VOID)
    return 0;
  char cf = cls(from), ct = cls(to);
  int t;
  if (to->kind == TY_BOOL) {
    if (from->kind == TY_BOOL)
      return v;
    t = tmp();
    switch (cf) {
    case 'w': I("%%t%d =w cnew %%t%d, 0", t, v); break;
    case 'l': I("%%t%d =w cnel %%t%d, 0", t, v); break;
    case 's': I("%%t%d =w cnes %%t%d, s_0", t, v); break;
    default: I("%%t%d =w cned %%t%d, d_0", t, v); break;
    }
    return t;
  }
  bool fi = cf == 's' || cf == 'd', ti = ct == 's' || ct == 'd';
  if (fi && ti) {
    if (cf == ct)
      return v;
    t = tmp();
    I("%%t%d =%c %s %%t%d", t, ct, cf == 's' ? "exts" : "truncd", v);
    return t;
  }
  if (fi) { // floating point to integer
    t = tmp();
    // to unsigned int: through a long, as chibicc does (cvttsd2siq)
    char rc = (to->size == 8 || (to->size == 4 && to->is_unsigned)) ? 'l' : 'w';
    I("%%t%d =%c %cto%ci %%t%d", t, rc, cf, (to->size == 8 && to->is_unsigned) ? 'u' : 's', v);
    if (rc == 'l' && ct == 'w') {
      int u = tmp();
      I("%%t%d =w copy %%t%d", u, t);
      t = u;
    }
    if (to->size < 4) {
      int u = tmp();
      I("%%t%d =w ext%s%c %%t%d", u, to->is_unsigned ? "u" : "s", to->size == 1 ? 'b' : 'h', t);
      t = u;
    }
    return t;
  }
  if (ti) { // integer to floating point
    t = tmp();
    if (cf == 'w')
      I("%%t%d =%c %swtof %%t%d", t, ct, (from->is_unsigned && from->size == 4) ? "u" : "s", v);
    else
      I("%%t%d =%c %sltof %%t%d", t, ct, from->is_unsigned ? "u" : "s", v);
    return t;
  }
  // integer to integer (pointers are integers here)
  if (to->size == 1 || to->size == 2) {
    if (from->size == to->size && from->is_unsigned == to->is_unsigned && cf == 'w')
      return v;
    t = tmp();
    I("%%t%d =w ext%s%c %%t%d", t, to->is_unsigned ? "u" : "s", to->size == 1 ? 'b' : 'h', v);
    return t;
  }
  if (ct == 'w') {
    if (cf == 'w')
      return v;
    t = tmp();
    I("%%t%d =w copy %%t%d", t, v);
    return t;
  }
  // to a long or a pointer
  if (cf == 'l')
    return v;
  t = tmp();
  I("%%t%d =l ext%sw %%t%d", t, (from->is_unsigned && from->size == 4) ? "u" : "s", v);
  return t;
}

// ---------- inlining ----------
// A small function the program defines itself is put in place of its call: no call, and QBE can
// optimize it together with the code around it (gcc does the same). Also a static function
// called only once, however big.

typedef struct {
  Obj *fn;
  int end, ret;
  Type *rty;
} Inl;
static Inl inl[6];
static int ninl, inst_next, inl_budget;

static int nodes;
static void count(Node *n) {
  for (; n && nodes < 100000; n = n->next) {
    nodes++;
    Node *kids[] = {n->lhs, n->rhs, n->cond, n->then, n->els, n->init, n->inc, n->body, n->args};
    for (int i = 0; i < (int)(sizeof(kids) / sizeof(kids[0])); i++)
      if (kids[i] && kids[i] != n)
        count(kids[i]);
  }
}

static void count_calls(Node *n) {
  for (; n; n = n->next) {
    if (n->kind == ND_FUNCALL && n->lhs->kind == ND_VAR && n->lhs->var->is_function)
      n->lhs->var->qcalls++;
    else if (n->kind == ND_VAR && n->var->is_function) // its address is taken: it stays
      n->var->qcalls += 1000;
    Node *kids[] = {n->lhs, n->rhs, n->cond, n->then, n->els, n->init, n->inc, n->body, n->args};
    for (int i = 0; i < (int)(sizeof(kids) / sizeof(kids[0])); i++)
      if (kids[i] && kids[i] != n)
        count_calls(kids[i]);
  }
}

// before the functions of a C file: how often each one is called
void qbe_prepare(Obj *prog) {
  for (Obj *fn = prog; fn; fn = fn->next)
    if (fn->is_function)
      fn->qcalls = 0;
  for (Obj *fn = prog; fn; fn = fn->next)
    if (fn->is_function && fn->is_definition && fn->body)
      count_calls(fn->body);
}

static bool can_inline(Node *node) {
  if (node->lhs->kind != ND_VAR)
    return false;
  Obj *f = node->lhs->var;
  if (!f->is_function || !f->is_definition || !f->body || f == cur_fn || ninl >= 6)
    return false;
  if (f->ty->is_variadic || f->va_area)
    return false;
  for (int i = 0; i < ninl; i++)
    if (inl[i].fn == f)
      return false;
  // the arguments must match the parameters
  Obj *params = f->params;
  Type *rty = f->ty->return_ty;
  if (is_agg(rty) && rty->size > 16)
    params = params ? params->next : NULL;
  int np = 0, na = 0;
  for (Obj *p = params; p; p = p->next)
    np++;
  for (Node *a = node->args; a; a = a->next)
    na++;
  if (np != na)
    return false;
  nodes = 0;
  count(f->body);
  int limit = f->is_inline ? 300 : 160;
  if (f->is_static && f->qcalls == 1)
    limit = 1500;
  if (nodes > limit || inl_budget + nodes > 12000)
    return false;
  if (!qbe_can(f))
    return false;
  inl_budget += nodes;
  return true;
}

static int gen_inline(Node *node) {
  Obj *f = node->lhs->var;
  Type *rty = f->ty->return_ty;
  Obj *params = f->params;
  if (is_agg(rty) && rty->size > 16)
    params = params->next;
  int nargs = 0;
  for (Node *a = node->args; a; a = a->next)
    nargs++;
  int *av = calloc(nargs + 1, sizeof(int));
  int i = 0;
  for (Node *a = node->args; a; a = a->next)
    av[i++] = gen_expr(a);

  int saved_inst = inst;
  inst = ++inst_next;
  // slots for its variables, in the first block
  for (Obj *v = f->locals; v; v = v->next) {
    if (v->ty->kind == TY_FUNC)
      continue;
    v->qslot = tmp();
    int al = v->align < 4 ? 4 : v->align > 8 ? 16 : v->align;
    if (v->ty->kind == TY_ARRAY && v->ty->size >= 16)
      al = 16;
    fprintf(startout, "\t%%t%d =l alloc%d %d\n", v->qslot, al, v->ty->size ? v->ty->size : 1);
  }
  i = 0;
  for (Obj *p = params; p; p = p->next, i++)
    store(p->ty, av[i], p->qslot);
  free(av);

  Inl *c = &inl[ninl++];
  c->fn = f;
  c->rty = rty;
  c->end = ++nlbl;
  c->ret = 0;
  if (is_agg(rty)) {
    c->ret = tmp();
    fprintf(startout, "\t%%t%d =l alloc%d %d\n", c->ret, rty->align > 8 ? 16 : rty->align < 4 ? 4 : rty->align,
            rty->size ? rty->size : 1);
  } else if (rty->kind != TY_VOID) {
    c->ret = tmp();
    switch (cls(rty)) {
    case 's': I("%%t%d =s copy s_0", c->ret); break;
    case 'd': I("%%t%d =d copy d_0", c->ret); break;
    default: I("%%t%d =%c copy 0", c->ret, cls(rty));
    }
  }
  gen_stmt(f->body);
  jmp(c->end);
  label(c->end);
  int r = c->ret;
  ninl--;
  inst = saved_inst;
  return r;
}

// ---------- calls ----------

// sqrt, sqrtf, fabs, fabsf of the C library as instructions instead of calls (as gcc does): no
// call, and the floating-point values around it stay in their registers
static int builtin_math(Node *node) {
  if (node->lhs->kind != ND_VAR || node->lhs->var->body || !node->args || node->args->next)
    return -1;
  char *f = node->lhs->var->name;
  Type *at = node->args->ty;
  char c = cls(at);
  if (c != 's' && c != 'd' || cls(node->ty) != c)
    return -1;
  bool d = c == 'd';
  if (strcmp(f, d ? "sqrt" : "sqrtf") && strcmp(f, d ? "fabs" : "fabsf") &&
      strcmp(f, d ? "__builtin_sqrt" : "__builtin_sqrtf") &&
      strcmp(f, d ? "__builtin_fabs" : "__builtin_fabsf"))
    return -1;
  int a = gen_expr(node->args), r = tmp();
  if (strstr(f, "sqrt")) {
    I("%%t%d =%c sqrt %%t%d", r, c, a);
    return r;
  }
  int b = tmp(), m = tmp(); // fabs: the sign bit off
  I("%%t%d =%c cast %%t%d", b, d ? 'l' : 'w', a);
  if (d)
    I("%%t%d =l and %%t%d, 9223372036854775807", m, b);
  else
    I("%%t%d =w and %%t%d, 2147483647", m, b);
  I("%%t%d =%c cast %%t%d", r, c, m);
  return r;
}

static int gen_call(Node *node) {
  int bm = builtin_math(node);
  if (bm >= 0)
    return bm;
  if (can_inline(node))
    return gen_inline(node);
  Type *fty = node->func_ty;
  // the arguments first, in order
  int nargs = 0;
  for (Node *a = node->args; a; a = a->next)
    nargs++;
  int *av = calloc(nargs + 1, sizeof(int));
  int i = 0;
  for (Node *a = node->args; a; a = a->next)
    av[i++] = gen_expr(a);

  char callee[256];
  if (node->lhs->kind == ND_VAR && !node->lhs->var->is_local && node->lhs->var->ty->kind == TY_FUNC)
    snprintf(callee, sizeof(callee), "$%s", node->lhs->var->name);
  else
    snprintf(callee, sizeof(callee), "%%t%d", gen_expr(node->lhs));

  // the line of the call
  char *buf = NULL;
  size_t len = 0;
  FILE *f = open_memstream(&buf, &len);
  Type *rty = node->ty;
  int r = 0;
  if (rty->kind != TY_VOID) {
    r = tmp();
    fprintf(f, "%%t%d =%s ", r, abity(rty));
  }
  fprintf(f, "call %s(", callee);
  int nparams = 0;
  for (Type *p = fty ? fty->params : NULL; p; p = p->next)
    nparams++;
  i = 0;
  for (Node *a = node->args; a; a = a->next, i++) {
    if (i)
      fputs(", ", f);
    if (fty && fty->is_variadic && i == nparams)
      fputs("..., ", f);
    fprintf(f, "%s %%t%d", abity(a->ty), av[i]);
  }
  if (fty && fty->is_variadic && i == nparams)
    fputs(i ? ", ..." : "...", f);
  fputc(')', f);
  fclose(f);
  I("%s", buf);
  free(buf);
  free(av);
  if (!r)
    return 0;
  return widen(rty, r);
}

// ---------- expressions ----------

static int arith(Node *node) {
  Type *ty = node->lhs->ty;
  char c = cls(ty);
  bool f = c == 's' || c == 'd';
  bool u = ty->is_unsigned || ty->base; // pointers compare unsigned
  int b = gen_expr(node->rhs);
  int a = gen_expr(node->lhs);
  // chibicc keeps both sides of the same class, except for shifts (the amount)
  int t = tmp();
  char *op = NULL;
  switch (node->kind) {
  case ND_ADD: op = "add"; break;
  case ND_SUB: op = "sub"; break;
  case ND_MUL: op = "mul"; break;
  case ND_DIV: op = f ? "div" : node->ty->is_unsigned ? "udiv" : "div"; break;
  case ND_MOD: op = node->ty->is_unsigned ? "urem" : "rem"; break;
  case ND_BITAND: op = "and"; break;
  case ND_BITOR: op = "or"; break;
  case ND_BITXOR: op = "xor"; break;
  case ND_SHL:
  case ND_SHR: {
    // the amount as a word
    int s = b;
    if (cls(node->rhs->ty) != 'w') {
      s = tmp();
      I("%%t%d =w copy %%t%d", s, b);
    }
    char *o = node->kind == ND_SHL ? "shl" : ty->is_unsigned ? "shr" : "sar";
    I("%%t%d =%c %s %%t%d, %%t%d", t, c, o, a, s);
    return t;
  }
  case ND_EQ: op = "ceq"; break;
  case ND_NE: op = "cne"; break;
  case ND_LT: op = f ? "clt" : u ? "cult" : "cslt"; break;
  case ND_LE: op = f ? "cle" : u ? "cule" : "csle"; break;
  default:
    error_tok(node->tok, "invalid expression");
  }
  if (node->kind == ND_EQ || node->kind == ND_NE || node->kind == ND_LT || node->kind == ND_LE) {
    I("%%t%d =w %s%c %%t%d, %%t%d", t, op, c, a, b);
    return t;
  }
  // the result: the class of the operation's type (chibicc: of the left side)
  I("%%t%d =%c %s %%t%d, %%t%d", t, c, op, a, b);
  return t;
}

// a bitfield: the whole unit is loaded and the bits cut out
static int bf_read(Member *mem, int addr) {
  Type *ty = mem->ty;
  int v = tmp();
  if (ty->size == 8)
    I("%%t%d =l loadl %%t%d", v, addr);
  else
    I("%%t%d =l load%s%c %%t%d", v, ty->is_unsigned ? "u" : "s",
      ty->size == 1 ? 'b' : ty->size == 2 ? 'h' : 'w', addr);
  int s1 = tmp(), s2 = tmp();
  I("%%t%d =l shl %%t%d, %d", s1, v, 64 - mem->bit_width - mem->bit_offset);
  I("%%t%d =l %s %%t%d, %d", s2, ty->is_unsigned ? "shr" : "sar", s1, 64 - mem->bit_width);
  if (cls(ty) == 'w') {
    int w = tmp();
    I("%%t%d =w copy %%t%d", w, s2);
    return w;
  }
  return s2;
}

static void bf_write(Member *mem, int addr, int val) {
  Type *ty = mem->ty;
  int v = val;
  if (cls(ty) == 'w') {
    v = tmp();
    I("%%t%d =l extuw %%t%d", v, val);
  }
  long mask = ((1L << mem->bit_width) - 1) << mem->bit_offset;
  if (mem->bit_width == 64)
    mask = -1;
  int a = tmp(), b = tmp(), old = tmp(), c = tmp(), d = tmp();
  I("%%t%d =l and %%t%d, %ld", a, v, (1L << mem->bit_width) - 1);
  I("%%t%d =l shl %%t%d, %d", b, a, mem->bit_offset);
  if (ty->size == 8)
    I("%%t%d =l loadl %%t%d", old, addr);
  else
    I("%%t%d =l loadu%c %%t%d", old, ty->size == 1 ? 'b' : ty->size == 2 ? 'h' : 'w', addr);
  I("%%t%d =l and %%t%d, %ld", c, old, ~mask);
  I("%%t%d =l or %%t%d, %%t%d", d, c, b);
  switch (ty->size) {
  case 1: I("storeb %%t%d, %%t%d", d, addr); break;
  case 2: I("storeh %%t%d, %%t%d", d, addr); break;
  case 4: I("storew %%t%d, %%t%d", d, addr); break;
  default: I("storel %%t%d, %%t%d", d, addr);
  }
}

static int gen_expr(Node *node) {
  int t;
  switch (node->kind) {
  case ND_NULL_EXPR:
    return 0;
  case ND_NUM: {
    t = tmp();
    switch (node->ty->kind) {
    case TY_FLOAT: {
      union { float f; uint32_t u; } u = {node->fval};
      int b = tmp();
      I("%%t%d =w copy %u", b, u.u);
      I("%%t%d =s cast %%t%d", t, b);
      return t;
    }
    case TY_DOUBLE: {
      union { double f; uint64_t u; } u = {node->fval};
      int b = tmp();
      I("%%t%d =l copy %lu", b, (unsigned long)u.u);
      I("%%t%d =d cast %%t%d", t, b);
      return t;
    }
    }
    if (cls(node->ty) == 'w')
      I("%%t%d =w copy %d", t, (int)node->val);
    else
      I("%%t%d =l copy %ld", t, (long)node->val);
    return t;
  }
  case ND_NEG: {
    int a = gen_expr(node->lhs);
    t = tmp();
    I("%%t%d =%c neg %%t%d", t, cls(node->ty), a);
    return t;
  }
  case ND_VAR:
    return load(node->ty, gen_addr(node));
  case ND_MEMBER: {
    int addr = gen_addr(node);
    if (node->member->is_bitfield)
      return bf_read(node->member, addr);
    return load(node->ty, addr);
  }
  case ND_DEREF:
    return load(node->ty, gen_expr(node->lhs));
  case ND_ADDR:
    return gen_addr(node->lhs);
  case ND_ASSIGN: {
    int addr = gen_addr(node->lhs);
    int v = gen_expr(node->rhs);
    if (node->lhs->kind == ND_MEMBER && node->lhs->member->is_bitfield) {
      bf_write(node->lhs->member, addr, v);
      return v; // chibicc gives the value assigned, not cut to the width
    }
    store(node->ty, v, addr);
    return is_agg(node->ty) ? addr : v;
  }
  case ND_STMT_EXPR: {
    Node *n = node->body;
    if (!n)
      return 0;
    for (; n->next; n = n->next)
      gen_stmt(n);
    if (n->kind == ND_EXPR_STMT)
      return gen_expr(n->lhs);
    gen_stmt(n);
    return 0;
  }
  case ND_COMMA:
    gen_expr(node->lhs);
    return gen_expr(node->rhs);
  case ND_CAST: {
    int v = gen_expr(node->lhs);
    return cast(v, node->lhs->ty, node->ty);
  }
  case ND_MEMZERO: {
    int a = node->var->qslot, sz = node->var->ty->size;
    if (sz > 256) {
      I("call $memset(l %%t%d, w 0, l %d)", a, sz);
      return 0;
    }
    // a scalar with its own width, so QBE can keep it in a register
    Type *ty = node->var->ty;
    if (!is_agg(ty) && ty->kind != TY_ARRAY) {
      int z = tmp();
      switch (cls(ty)) {
      case 's': I("%%t%d =s copy s_0", z); break;
      case 'd': I("%%t%d =d copy d_0", z); break;
      case 'l': I("%%t%d =l copy 0", z); break;
      default: I("%%t%d =w copy 0", z); break;
      }
      store(ty, z, a);
      return 0;
    }
    int z = tmp();
    I("%%t%d =l copy 0", z);
    for (int off = 0; off < sz;) {
      int p = a;
      if (off) {
        p = tmp();
        I("%%t%d =l add %%t%d, %d", p, a, off);
      }
      if (sz - off >= 8) {
        I("storel %%t%d, %%t%d", z, p);
        off += 8;
      } else if (sz - off >= 4) {
        I("storew %%t%d, %%t%d", z, p);
        off += 4;
      } else if (sz - off >= 2) {
        I("storeh %%t%d, %%t%d", z, p);
        off += 2;
      } else {
        I("storeb %%t%d, %%t%d", z, p);
        off += 1;
      }
    }
    return 0;
  }
  case ND_COND: {
    int yes = ++nlbl, no = ++nlbl, end = ++nlbl;
    bool val = node->ty->kind != TY_VOID;
    char c = cls(node->ty);
    int r = val ? tmp() : 0;
    cond_jump(node->cond, yes, no);
    label(yes);
    int a = gen_expr(node->then);
    if (val)
      I("%%t%d =%c copy %%t%d", r, c, a);
    jmp(end);
    label(no);
    int b = gen_expr(node->els);
    if (val)
      I("%%t%d =%c copy %%t%d", r, c, b);
    jmp(end);
    label(end);
    return r;
  }
  case ND_NOT: {
    int v = gen_expr(node->lhs);
    t = tmp();
    switch (cls(node->lhs->ty)) {
    case 'w': I("%%t%d =w ceqw %%t%d, 0", t, v); break;
    case 'l': I("%%t%d =w ceql %%t%d, 0", t, v); break;
    case 's': I("%%t%d =w ceqs %%t%d, s_0", t, v); break;
    default: I("%%t%d =w ceqd %%t%d, d_0", t, v); break;
    }
    return t;
  }
  case ND_BITNOT: {
    int v = gen_expr(node->lhs);
    t = tmp();
    I("%%t%d =%c xor %%t%d, -1", t, cls(node->ty), v);
    return t;
  }
  case ND_LOGAND:
  case ND_LOGOR: {
    int yes = ++nlbl, no = ++nlbl, end = ++nlbl;
    int r = tmp();
    cond_jump(node, yes, no);
    label(yes);
    I("%%t%d =w copy 1", r);
    jmp(end);
    label(no);
    I("%%t%d =w copy 0", r);
    jmp(end);
    label(end);
    return r;
  }
  case ND_FUNCALL:
    return gen_call(node);
  }
  return arith(node);
}

// ---------- unrolling ----------
// A loop with a small fixed number of rounds, like "for (int s = 0; s <= 16; s += 8)" over the
// parts of a colour, is written out round by round (gcc does the same): no jumps, and the counter
// becomes a constant in each round.

static Node *strip(Node *n) {
  while (n && n->kind == ND_CAST && is_integer(n->ty))
    n = n->lhs;
  return n;
}
static bool constv(Node *n, long *v) {
  n = strip(n);
  if (n && n->kind == ND_NUM && is_integer(n->ty)) {
    *v = n->val;
    return true;
  }
  return false;
}
static bool is_var(Node *n, Obj *v) {
  n = strip(n);
  return n && n->kind == ND_VAR && n->var == v;
}
static bool find_init(Node *n, Obj *v, long *c, int *found) {
  for (; n; n = n->next) {
    switch (n->kind) {
    case ND_BLOCK:
      if (!find_init(n->body, v, c, found))
        return false;
      break;
    case ND_EXPR_STMT:
      if (!find_init(n->lhs, v, c, found))
        return false;
      break;
    case ND_COMMA:
      if (!find_init(n->lhs, v, c, found) || !find_init(n->rhs, v, c, found))
        return false;
      break;
    case ND_MEMZERO:
      break;
    case ND_ASSIGN:
      if (is_var(n->lhs, v)) {
        if (!constv(n->rhs, c))
          return false;
        (*found)++;
      }
      break;
    default:
      break;
    }
    if (n->kind == ND_COMMA || n->kind == ND_ASSIGN || n->kind == ND_MEMZERO)
      return true; // an expression, not a list
  }
  return true;
}
static bool unroll_bad;
static void unroll_scan(Node *n, Obj *v) {
  for (; n && !unroll_bad; n = n->next) {
    switch (n->kind) {
    case ND_GOTO:
    case ND_GOTO_EXPR:
    case ND_LABEL:
    case ND_SWITCH:
    case ND_CASE:
    case ND_ASM:
      unroll_bad = true;
      return;
    case ND_ASSIGN:
      if (is_var(n->lhs, v))
        unroll_bad = true;
      break;
    case ND_ADDR:
      if (is_var(n->lhs, v))
        unroll_bad = true;
      break;
    }
    Node *kids[] = {n->lhs, n->rhs, n->cond, n->then, n->els, n->init, n->inc, n->body, n->args};
    for (int i = 0; i < (int)(sizeof(kids) / sizeof(kids[0])); i++)
      if (kids[i] && kids[i] != n)
        unroll_scan(kids[i], v);
  }
}
// how many rounds, or 0 if the loop is not one to write out
static int unroll_count(Node *node) {
  Node *c = node->cond, *inc = node->inc;
  if (!c || !inc || !node->init || (c->kind != ND_LT && c->kind != ND_LE))
    return 0;
  Node *lv = strip(c->lhs);
  if (!lv || lv->kind != ND_VAR || !lv->var->is_local || !is_integer(lv->var->ty))
    return 0;
  Obj *v = lv->var;
  long lim, c0, step;
  if (!constv(c->rhs, &lim))
    return 0;
  int found = 0;
  if (!find_init(node->init, v, &c0, &found) || found != 1)
    return 0;
  // the step: v = v + k, also as left by v++ ("(v = v + 1) - 1")
  Node *x = strip(inc);
  if (x->kind == ND_ADD && strip(x->lhs)->kind == ND_ASSIGN)
    x = strip(x->lhs);
  if (x->kind != ND_ASSIGN || !is_var(x->lhs, v))
    return 0;
  Node *r = strip(x->rhs);
  if (r->kind != ND_ADD || !is_var(r->lhs, v) || !constv(r->rhs, &step) || step <= 0)
    return 0;
  int n = 0;
  for (long i = c0; c->kind == ND_LT ? i < lim : i <= lim; i += step)
    if (++n > 8)
      return 0;
  if (n < 2)
    return 0;
  unroll_bad = false;
  unroll_scan(node->then, v);
  if (unroll_bad)
    return 0;
  nodes = 0;
  count(node->then);
  if (nodes * n > 600)
    return 0;
  return n;
}

// ---------- statements ----------

static void gen_stmt(Node *node) {
  switch (node->kind) {
  case ND_IF: {
    int yes = ++nlbl, no = ++nlbl, end = ++nlbl;
    cond_jump(node->cond, yes, no);
    label(yes);
    gen_stmt(node->then);
    jmp(end);
    label(no);
    if (node->els)
      gen_stmt(node->els);
    jmp(end);
    label(end);
    return;
  }
  case ND_FOR: {
    int rounds = unroll_count(node);
    if (rounds) {
      gen_stmt(node->init);
      int saved = inst;
      for (int k = 0; k < rounds; k++) {
        inst = ++inst_next; // labels of loops inside, once for each round
        gen_stmt(node->then);
        gen_expr(node->inc);
      }
      inst = saved;
      return;
    }
    int top = ++nlbl, body = ++nlbl;
    if (node->init)
      gen_stmt(node->init);
    jmp(top);
    label(top);
    if (node->cond) {
      int brk = ++nlbl;
      cond_jump(node->cond, body, brk);
      label(brk);
      ujmp(node->brk_label);
    }
    label(body);
    gen_stmt(node->then);
    ujmp(node->cont_label);
    ulabel(node->cont_label);
    if (node->inc)
      gen_expr(node->inc);
    jmp(top);
    ulabel(node->brk_label);
    return;
  }
  case ND_DO: {
    int top = ++nlbl;
    jmp(top);
    label(top);
    gen_stmt(node->then);
    ujmp(node->cont_label);
    ulabel(node->cont_label);
    int brk = ++nlbl;
    cond_jump(node->cond, top, brk);
    label(brk);
    ujmp(node->brk_label);
    ulabel(node->brk_label);
    return;
  }
  case ND_SWITCH: {
    int v = gen_expr(node->cond);
    char c = cls(node->cond->ty);
    for (Node *n = node->case_next; n; n = n->case_next) {
      int next = ++nlbl, hit = ++nlbl, t = tmp();
      if (n->begin == n->end) {
        I("%%t%d =w ceq%c %%t%d, %ld", t, c, v, n->begin);
      } else { // [GNU] case ranges
        int d = tmp();
        I("%%t%d =%c sub %%t%d, %ld", d, c, v, n->begin);
        I("%%t%d =w cule%c %%t%d, %ld", t, c, d, n->end - n->begin);
      }
      jnz(t, hit, next);
      label(hit);
      ujmp(n->label);
      label(next);
    }
    if (node->default_case)
      ujmp(node->default_case->label);
    else
      ujmp(node->brk_label);
    gen_stmt(node->then);
    ujmp(node->brk_label);
    ulabel(node->brk_label);
    return;
  }
  case ND_CASE:
    ujmp(node->label);
    ulabel(node->label);
    gen_stmt(node->lhs);
    return;
  case ND_BLOCK:
    for (Node *n = node->body; n; n = n->next)
      gen_stmt(n);
    return;
  case ND_GOTO:
    ujmp(node->unique_label);
    return;
  case ND_LABEL:
    ujmp(node->unique_label);
    ulabel(node->unique_label);
    gen_stmt(node->lhs);
    return;
  case ND_RETURN: {
    if (ninl) { // in a function put inline: the value, then to its end
      Inl *c = &inl[ninl - 1];
      if (node->lhs) {
        int v = gen_expr(node->lhs);
        if (is_agg(c->rty))
          store(c->rty, v, c->ret);
        else if (c->rty->kind != TY_VOID)
          I("%%t%d =%c copy %%t%d", c->ret, cls(c->rty), v);
      }
      jmp(c->end);
      return;
    }
    if (!node->lhs) {
      I("ret");
      ended = 1;
      return;
    }
    int v = gen_expr(node->lhs);
    if (cur_fn->ty->return_ty->kind == TY_VOID) {
      I("ret");
    } else {
      I("ret %%t%d", v);
    }
    ended = 1;
    return;
  }
  case ND_EXPR_STMT:
    gen_expr(node->lhs);
    return;
  }
  error_tok(node->tok, "invalid statement");
}

// ---------- functions ----------

void qbe_function(Obj *fn, FILE *o, FILE *types) {
  char *sbuf = NULL, *bbuf = NULL;
  size_t slen = 0, blen = 0;
  startout = open_memstream(&sbuf, &slen);
  FILE *bodyf = open_memstream(&bbuf, &blen);
  out = startout; // the slots and parameters first
  tyout = types;
  cur_fn = fn;
  ntmp = 0;
  ended = 0;
  ninl = 0;
  inst = 0;
  inl_budget = 0;
  Type *rty = fn->ty->return_ty;
  Obj *params = fn->params;
  if (is_agg(rty) && rty->size > 16)
    params = params->next; // the hidden pointer to the buffer: QBE passes it itself

  // the head: linkage, return type, parameters
  char *buf = NULL;
  size_t len = 0;
  FILE *f = open_memstream(&buf, &len);
  fprintf(f, "%sfunction %s $%s(", fn->is_static ? "" : "export ",
          rty->kind == TY_VOID ? "" : abity(rty), fn->name);
  int i = 0;
  for (Obj *p = params; p; p = p->next, i++)
    fprintf(f, "%s%s %%p%d", i ? ", " : "", abity(p->ty), i);
  if (fn->ty->is_variadic)
    fprintf(f, "%s...", i ? ", " : "");
  fprintf(f, ") {");
  fclose(f);
  fprintf(o, "%s\n@start\n", buf);
  free(buf);

  // every local variable gets a slot on the stack; QBE takes those whose address is not taken
  // into registers
  for (Obj *v = fn->locals; v; v = v->next) {
    if (v->ty->kind == TY_FUNC)
      continue;
    bool is_param = false;
    i = 0;
    for (Obj *p = params; p; p = p->next, i++)
      if (p == v) {
        is_param = true;
        break;
      }
    v->qslot = tmp();
    if (is_param && is_agg(v->ty)) { // QBE gives the address of its copy
      I("%%t%d =l copy %%p%d", v->qslot, i);
      continue;
    }
    int al = v->align < 4 ? 4 : v->align > 8 ? 16 : v->align;
    if (v->ty->kind == TY_ARRAY && v->ty->size >= 16)
      al = 16;
    I("%%t%d =l alloc%d %d", v->qslot, al, v->ty->size ? v->ty->size : 1);
    if (is_param) {
      int pv = tmp();
      I("%%t%d =%c copy %%p%d", pv, cls(v->ty), i);
      store(v->ty, widen(v->ty, pv), v->qslot);
    }
  }
  if (fn->va_area)
    I("vastart %%t%d", fn->va_area->qslot);

  out = bodyf;
  gen_stmt(fn->body);

  // the end of the body: main gives 0, other functions what is there
  if (rty->kind == TY_VOID)
    I("ret");
  else if (!strcmp(fn->name, "main"))
    I("ret 0");
  else if (is_agg(rty))
    I("hlt");
  else
    switch (cls(rty)) {
    case 's': I("ret s_0"); break;
    case 'd': I("ret d_0"); break;
    default: I("ret 0");
    }
  P("}");
  fclose(startout);
  fclose(bodyf);
  fwrite(sbuf, 1, slen, o);
  fwrite(bbuf, 1, blen, o);
  free(sbuf);
  free(bbuf);
  out = o;
}

// after each C file (on Violyx the compiler's memory goes back then)
void qbe_reset(void) {
  nagg = cagg = 0;
  agg_ty = NULL;
}
