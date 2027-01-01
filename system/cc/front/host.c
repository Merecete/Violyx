/* host.c: the compiler on the build computer (gcc builds it), for the C library of the programs:
 *   cc1 [-I folder] [-D NAME[=VALUE]] -S -o out.s in.c
 * BSD-3-Clause, (c) 2026-2027 Merecete */
#include "fe.h"
#include <unistd.h>

char *cc_embedded(char *path) {
    (void)path;
    return NULL;
}
int fe_exists(char *p) {
    return access(p, R_OK) == 0;
}
void cc_report_error(char *f, int l, char *fmt, va_list ap) {
    (void)f, (void)l, (void)fmt, (void)ap;
}
int fe_english(void) {
    return 1;
}
int main(int argc, char **argv) {
    char *in = 0, *out = 0, *defs[64], *incs[64];
    int nd = 0, ni = 0;
    for (int i = 1; i < argc; i++) {
        char *a = argv[i];
        if (!strcmp(a, "-o") && i + 1 < argc)
            out = argv[++i];
        else if (!strncmp(a, "-I", 2) && ni < 64)
            incs[ni++] = a[2] ? a + 2 : argv[++i];
        else if (!strncmp(a, "-D", 2) && nd < 64)
            defs[nd++] = a[2] ? a + 2 : argv[++i];
        else if (!strcmp(a, "-mgeneral-regs-only"))
            vbe_noxmm = 1;
        else if (!strncmp(a, "-fstack-protector", 17))
            vbe_stackprot = 1;
        else if (a[0] == '-')
            ; /* -S and the like */
        else
            in = a;
    }
    if (!in) {
        fprintf(stderr, "usage: cc1 [-I dir] [-D name[=value]] -S -o out.s in.c\n");
        return 1;
    }
    fe_init();
    fe_reset();
    for (int i = 0; i < ni; i++)
        pp_include_dir(incs[i]);
    for (int i = 0; i < nd; i++) {
        char *eq = strchr(defs[i], '=');
        if (eq) {
            *eq = 0;
            pp_define(defs[i], eq + 1);
        } else
            pp_define(defs[i], "1");
    }
    size_t n;
    char *s = fe_compile(in, &n);
    if (!s) {
        fprintf(stderr, "%s: not found\n", in);
        return 1;
    }
    FILE *f = out ? fopen(out, "w") : stdout;
    if (!f) {
        fprintf(stderr, "%s: cannot write\n", out);
        return 1;
    }
    fwrite(s, 1, n, f);
    if (out)
        fclose(f);
    return 0;
}
