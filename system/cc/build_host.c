/* build_host.c: the builder of Violyx (build.c) on Linux, for tests:
 *   build/host/vxbuild [-k KEYFILE] [-n NOTES] [-o OUT] [-q] SOURCE
 * BSD-3-Clause, (c) 2026-2027 Merecete */
#include "front/fe.h"
#include <unistd.h>

int vx_build(int argc, char **argv);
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
    return vx_build(argc, argv);
}
