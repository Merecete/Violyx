/* Host test of the BASIC compiler (system/cc/basic.c): basc PROGRAM.bas OUT.s [ENTRY]
 * writes the assembly vbe makes of the program (entry function ENTRY, default main), for
 * tools/basictest.c -DBASC. BSD-3-Clause, (c) 2026-2027 Merecete */
#include "../system/cc/basic.c"
void vbe_compile_mem(char *il, size_t len, FILE *out);
int main(int argc, char **argv) {
    if (argc < 3)
        return 2;
    FILE *f = fopen(argv[1], "rb");
    if (!f)
        return 2;
    static char src[4 << 20];
    long n = (long)fread(src, 1, sizeof src - 1, f);
    fclose(f);
    bprog *p;
    const char *msg;
    int e = bc_program(src, n, getenv("EN") != 0, argc > 3 ? argv[3] : "main", &p, &msg);
    if (e) {
        printf("ERR %d\t%s\n", e, msg);
        return 1;
    }
    if (getenv("BASC_IL")) {
        FILE *d = fopen(getenv("BASC_IL"), "w");
        fwrite(bc_il.s, 1, bc_il.n, d);
        fclose(d);
    }
    FILE *o = fopen(argv[2], "w");
    vbe_compile_mem(bc_il.s, bc_il.n, o);
    fwrite(bc_data.s, 1, bc_data.n, o);
    fclose(o);
    return 0;
}
