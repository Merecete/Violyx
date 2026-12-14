/* Host test: gcc -g -fsanitize=address,undefined -DHOST -Ikernel tools/vfsmulti.c kernel/viofs.c
 *   kernel/vfsname.c -o vfsmulti && ./vfsmulti
 * Two VioFS file systems at once (the system's and one under /drives): each keeps its own files,
 * blocks and cache while the calls switch between them with vfs_use. */
#include "viofs.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define N (64 * 2048) /* 64 MB each */
static unsigned char *disk[2];
static int cur;
static int rd(uint64_t s, void *b) {
    if (s >= N)
        return -1;
    memcpy(b, disk[cur] + s * 512, 512);
    return 0;
}
static int wr(uint64_t s, const void *b) {
    if (s >= N)
        return -1;
    memcpy(disk[cur] + s * 512, b, 512);
    return 0;
}
static int fl(void) {
    return 0;
}
#define CHECK(c)                                                                                   \
    do {                                                                                           \
        if (!(c)) {                                                                                \
            printf("FAIL line %d: %s\n", __LINE__, #c);                                            \
            return 1;                                                                              \
        }                                                                                          \
    } while (0)
int main(void) {
    disk[0] = calloc(N, 512);
    disk[1] = calloc(N, 512);
    vfs_dev d = {rd, wr, fl, 0, N, 0, 0};
    cur = 0;
    CHECK(!vfs_format(&d, 1));
    CHECK(!vfs_mount(&d));
    vfs_vol *v = vfs_vol_new();
    CHECK(v);
    cur = 1;
    CHECK(vfs_use(v) == 0);
    CHECK(!vfs_mounted());
    CHECK(!vfs_format(&d, 1));
    CHECK(!vfs_mount(&d));
    static char big[300000], back[300000];
    for (int round = 0; round < 200; round++) {
        int w = round & 1;
        cur = w;
        vfs_use(w ? v : 0);
        char p[64];
        snprintf(p, 64, "/f%d", round % 37);
        for (size_t i = 0; i < sizeof big; i++)
            big[i] = (char)(i * 31 + round * 7 + w);
        size_t l = (size_t)(round * 7919) % sizeof big;
        CHECK(!vfs_write(p, big, l, 5));
        CHECK(vfs_read(p, back, sizeof back) == (int64_t)l && !memcmp(big, back, l));
    }
    /* each sees only its own: the last write of a name decides its content */
    for (int w = 0; w < 2; w++) {
        cur = w;
        vfs_use(w ? v : 0);
        for (int k = 0; k < 37; k++) {
            int last = -1;
            for (int r = 0; r < 200; r++)
                if ((r & 1) == w && r % 37 == k)
                    last = r;
            char p[64];
            snprintf(p, 64, "/f%d", k);
            vfs_ent e;
            if (last < 0) {
                CHECK(vfs_stat(p, &e) == VE_NOENT);
                continue;
            }
            size_t l = (size_t)(last * 7919) % sizeof big;
            for (size_t i = 0; i < l; i++)
                big[i] = (char)(i * 31 + last * 7 + w);
            CHECK(vfs_read(p, back, sizeof back) == (int64_t)l && !memcmp(big, back, l));
        }
    }
    /* mounted again from the disk alone: nothing lived only in a cache */
    cur = 1;
    vfs_use(v);
    vfs_unmount();
    CHECK(!vfs_mount(&d));
    uint64_t t, f;
    uint32_t files;
    vfs_usage(&t, &f, &files);
    CHECK(files >= 18);
    vfs_use(0);
    vfs_vol_free(v);
    cur = 0;
    vfs_ent e;
    CHECK(!vfs_stat("/f0", &e)); /* the system's file system still answers */
    puts("vfsmulti: all passed");
    return 0;
}
