/* fe.c: the front end as a whole, for driver.c.
 * BSD-3-Clause, (c) 2026-2027 Merecete */
#include "fe.h"

void fe_init(void) {
    parse_init();
}

/* a new C file: nothing of the one before */
void fe_reset(void) {
    fe_free_all();
    parse_reset();
    pp_reset();
    pp_init();
}

char *fe_compile(char *path, size_t *len) {
    fe_base_file = path;
    Tok *t = pp_file(path);
    if (!t)
        return NULL;
    Var *prog = fe_parse(t);
    Buf il = {0}, data = {0};
    fe_gen(prog, &il, &data);
    if (getenv("CC_IL")) {
        FILE *d = fopen(getenv("CC_IL"), "w");
        if (d) {
            if (il.s)
                fwrite(il.s, 1, il.n, d);
            fclose(d);
        }
    }
    char *out = NULL;
    size_t n = 0;
    FILE *m = open_memstream(&out, &n);
    if (il.n)
        vbe_compile_mem(il.s, il.n, m);
    if (data.n)
        fwrite(data.s, 1, data.n, m);
    fclose(m);
    free(il.s);
    free(data.s);
    if (len)
        *len = n;
    return out;
}
