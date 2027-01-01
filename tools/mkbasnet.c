/* mkbasnet OUT.s vxhttps.s mbed1.s mbed2.s ...: the network part of Violyx-BASIC for programs the
 * C compiler makes (cc spiel.bas with HOLE$/SENDE$): vxhttps and Mbed TLS with only what
 * vxh_request needs, as build.c makes it in Violyx (vas_gc_bundle). BSD-3-Clause, (c) 2026-2027 Merecete */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "vas.h"
#include "../sdk/examples/basic_net.h"
static char *rd(const char *p) {
    FILE *f = fopen(p, "rb");
    if (!f) {
        fprintf(stderr, "%s: not found\n", p);
        exit(1);
    }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    rewind(f);
    char *b = malloc((size_t)n + 1);
    if (fread(b, 1, (size_t)n, f) != (size_t)n)
        exit(1);
    b[n] = 0;
    fclose(f);
    return b;
}
int main(int argc, char **argv) {
    if (argc < 3)
        return 2;
    vas_file *fs = calloc((size_t)argc, sizeof *fs);
    int n = 0;
    fs[n].name = "root.s";
    fs[n++].text = BAS_NETROOT;
    for (int i = 2; i < argc; i++) {
        fs[n].name = argv[i];
        fs[n++].text = rd(argv[i]);
    }
    vas_result r;
    memset(&r, 0, sizeof r);
    char *b = vas_gc_bundle(fs, n, 1, "bas_netroot", &r);
    if (!b) {
        fprintf(stderr, "mkbasnet: %s\n", r.err ? r.err : "failed");
        return 1;
    }
    FILE *o = fopen(argv[1], "w");
    fputs(b, o);
    fclose(o);
    return 0;
}
