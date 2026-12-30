/* vas on the build computer, for tests: vas_host [-l] [-k] [-b BASE] [-e ENTRY] -o OUT file.s ...
 * -k builds a kernel (see vas_opts.kernel), -g leaves out what nothing uses (vas_opts.gc),
 * -pe builds a UEFI program (vas_opts.pe, entry efi_main).
 * -l writes the listing (bytes per line) instead of a program. */
#include "../system/cc/vas.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static char *slurp(const char *n) {
    FILE *f = fopen(n, "rb");
    if (!f)
        return 0;
    fseek(f, 0, SEEK_END);
    long l = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *b = malloc(l + 1);
    if (fread(b, 1, l, f) != (size_t)l)
        l = 0;
    b[l] = 0;
    fclose(f);
    return b;
}
static int rf(const char *name, unsigned char **d, size_t *l, void *ctx) {
    (void)ctx;
    FILE *f = fopen(name, "rb");
    if (!f)
        return -1;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    *d = malloc(n ? n : 1);
    *l = fread(*d, 1, n, f);
    fclose(f);
    return 0;
}
static void ff(unsigned char *d, void *ctx) {
    (void)ctx;
    free(d);
}
int main(int c, char **v) {
    vas_opts o = {0x640000400000ull, "_start", 0};
    o.readfile = rf;
    o.freefile = ff;
    const char *out = "a.out";
    static vas_file fs[4096];
    int n = 0;
    for (int i = 1; i < c; i++) {
        if (!strcmp(v[i], "-l"))
            o.listing = 1;
        else if (!strcmp(v[i], "-k")) {
            o.kernel = 1;
            o.base = 0xffffffff80000000ull;
        }
        else if (!strcmp(v[i], "-g"))
            o.gc = 1;
        else if (!strcmp(v[i], "-pe")) {
            o.pe = 1;
            o.base = 0x10000000ull;
            o.entry = "efi_main";
        }
        else if (!strcmp(v[i], "-b"))
            o.base = strtoull(v[++i], 0, 0);
        else if (!strcmp(v[i], "-e"))
            o.entry = v[++i];
        else if (!strcmp(v[i], "-o"))
            out = v[++i];
        else if (n < 4096) {
            fs[n].name = v[i];
            fs[n].text = slurp(v[i]);
            if (!fs[n].text) {
                fprintf(stderr, "cannot read %s\n", v[i]);
                return 1;
            }
            n++;
        }
    }
    vas_result r;
    int e = vas_build(fs, n, &o, &r);
    if (e) {
        fprintf(stderr, "%s\n", r.err);
        return 1;
    }
    FILE *f = fopen(out, "wb");
    if (o.listing)
        fwrite(r.list, 1, r.list_len, f);
    else
        fwrite(r.elf, 1, r.elf_len, f);
    fclose(f);
    fprintf(stderr, "text %llu data %llu bss %llu\n", (unsigned long long)r.text_size,
            (unsigned long long)r.data_size, (unsigned long long)r.bss_size);
    if (o.gc)
        fprintf(stderr, "pieces kept %d, left out %d\n", r.gc_kept, r.gc_dropped);
    return 0;
}
