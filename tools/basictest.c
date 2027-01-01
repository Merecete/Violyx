/* Host test for Violyx-BASIC (sdk/examples/basic.c): runs a .bas program without Violyx.
 *   basictest PROGRAM.bas [KEYS]
 * KEYS are typed one after the other: \n is Enter, ~L ~R ~U ~D the arrows, ~W waits 1 s, ~M1 to
 * ~M9 an item of the program's menu.
 * When the program waits for a key and none is left, the test ends. The screen is printed at
 * the end, then the result line Write would get. Time runs virtually. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#define main basic_main
#include "violyx.h"
#undef main
static int GW = 60, GH = 18;
static unsigned char grid[100][250];
static const char *keys = "";
static long now_ms;
static char arg[600], resfile[300];
static void dump(void) {
    for (int y = 0; y < GH; y++) {
        int e = GW;
        while (e > 0 && (grid[y][e - 1] == ' ' || !grid[y][e - 1]))
            e--;
        for (int x = 0; x < e; x++) {
            unsigned c = grid[y][x];
            putchar(c >= 32 && c < 127 ? (int)c : c == 0 ? ' ' : c == 0xE1 ? 'S' : c >= 0x80 ? '#' : '.');
        }
        putchar('\n');
    }
    if (resfile[0]) {
        FILE *f = fopen(resfile, "r");
        char b[300] = "";
        if (f) {
            if (!fgets(b, sizeof b, f))
                b[0] = 0;
            fclose(f);
        }
        printf("RESULT: %s", b);
    }
}
static const char *map(const char *p) { /* /home/... lies in ./home */
    static char b[400];
    snprintf(b, sizeof b, "%s%s", p[0] == '/' ? "." : "", p);
    return b;
}
static int next_key(void) {
    if (!*keys)
        return 0;
    if (keys[0] == '\\' && keys[1] == 'n') {
        keys += 2;
        return VK_ENTER;
    }
    if (*keys == '\n') {
        keys++;
        return VK_ENTER;
    }
    if (keys[0] == '~' && keys[1] == 'M' && keys[2] >= '1' && keys[2] <= '9') { /* ~M1: menu item 1 */
        int n = keys[2] - '1';
        keys += 3;
        return VK_MENU + n;
    }
    if (keys[0] == '~' && keys[1]) {
        char c = keys[1];
        keys += 2;
        return c == 'L' ? VK_LEFT : c == 'R' ? VK_RIGHT : c == 'U' ? VK_UP : c == 'D' ? VK_DOWN : c == 'B' ? VK_BS : (now_ms += 1000, next_key());
    }
    return (unsigned char)*keys++;
}
static int pending;
long vx_sys(long n, long a, long b, long c) {
    switch (n) {
        case 0:
            dump();
            exit(0);
        case 2: /* wait */
            if (a < 0) {
                if (!pending && !*keys) {
                    dump();
                    printf("(waits for a key)\n");
                    exit(0);
                }
                return 0;
            }
            now_ms += a;
            if (now_ms > 600000) {
                dump();
                printf("(time is up)\n");
                exit(0);
            }
            return 0;
        case 3: {
            int k = next_key();
            return k;
        }
        case 5:
            fprintf(stderr, "[title %s]\n", (const char *)a);
            return 0;
        case 6:
            return 1765700000 + now_ms / 1000;
        case 7:
            return ++now_ms;
        case 9:
            return 0;
        case 10:
            return getenv("EN") != 0;
        case 11: {
            FILE *f = fopen(map((const char *)a), "rb");
            if (!f)
                return -2;
            long r = (long)fread((void *)b, 1, (size_t)c, f);
            fclose(f);
            return r;
        }
        case 12:
        case 31: {
            const char *p = map((const char *)a);
            if (n == 12 && !strcmp((const char *)a, resfile)) { /* the result file */
                FILE *f = fopen(resfile, "w");
                fwrite((void *)b, 1, (size_t)c, f);
                fclose(f);
                return c;
            }
            FILE *f = fopen(p, n == 12 ? "wb" : "ab");
            if (!f)
                return -2;
            fwrite((void *)b, 1, (size_t)c, f);
            fclose(f);
            return c;
        }
        case 13: {
            struct stat s;
            if (stat(map((const char *)a), &s))
                return -2;
            vx_stat_t *o = (vx_stat_t *)b;
            memset(o, 0, sizeof *o);
            o->size = (unsigned long)s.st_size;
            o->dir = S_ISDIR(s.st_mode);
            return 0;
        }
        case 14:
            mkdir(map((const char *)a), 0755);
            return 0;
        case 21:
            return 0;
        case 23:
            if (a == 12) {
                GW = (int)b, GH = (int)c;
                return 0;
            }
            if (a == 9 && b)
                fprintf(stderr, "[footer %s]\n", (const char *)b);
            return 0;
        case 30:
            if (a == 1) {
                long *q = (long *)b;
                strncpy((char *)q[0], arg, (size_t)q[1]);
                return 0;
            }
            if (a == 0) {
                fprintf(stderr, "[open %s %s]\n", (const char *)b, (const char *)c);
                return 0;
            }
            return 0;
    }
    return 0;
}
int vx_cols(void) { return GW; }
int vx_rows(void) { return GH; }
void vx_paint(int x, int y, char ch, uint8_t f, uint8_t g) {
    (void)f, (void)g;
    if (x >= 0 && y >= 0 && x < GW && y < GH)
        grid[y][x] = (unsigned char)ch;
}
uint8_t vx_rgb(int r, int g, int b) { return (uint8_t)(16 + 36 * (r * 5 / 255) + 6 * (g * 5 / 255) + b * 5 / 255); }
void vx_show(void) {}
void vx_title(const char *s) { (void)s; }
void *vx_alloc(size_t n) { return calloc(1, n); }
void vx_pixcell(int x, int y, int ix, int iy) {
    if (x >= 0 && y >= 0 && x < GW && y < GH)
        grid[y][x] = 0xDB; /* a block: the picture is there */
    (void)ix, (void)iy;
}
int vx_resolve(const char *name, uint32_t *ip) { (void)name, (void)ip; return -1; }
int vx_connect(uint32_t ip, int port) { (void)ip, (void)port; return -1; }
int vx_random(int n) { return rand() % n; }
#ifdef BASC /* a program compiled by tools/basc_host.c: the runtime alone */
#include "../sdk/examples/basic_rt.h"
int basic_main(void);
#else
#define main basic_main
#include "../sdk/examples/basic.c"
#undef main
#endif
int main(int argc, char **argv) {
    if (argc < 2)
        return 2;
    snprintf(resfile, sizeof resfile, "/tmp/basictest.result");
    remove(resfile);
    snprintf(arg, sizeof arg, "\"%s\" -E %s", argv[1], resfile);
    if (!strcmp(argv[1], "-"))
        arg[0] = 0;
    if (argc > 2)
        keys = argv[2];
    srand(7);
    memset(grid, ' ', sizeof grid);
    return basic_main();
}
