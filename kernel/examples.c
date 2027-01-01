/* The examples for programming in /home/Examples: BASIC and C programs to open in Write and start
 * with F8, with a few icons and a read-me. Violyx puts them there once (also after an update from
 * an older version); a folder deleted by the user stays deleted. The texts are in the language
 * of Violyx: when it changes in the settings, the examples nobody has changed are swapped for
 * the ones in the other language, changed ones stay as they are.
 *
 * Copyright (c) 2026-2027, Merecete
 * SPDX-License-Identifier: BSD-3-Clause */
#include "os.h"
#include "examples.h"

#define EXDIR "/home/Examples"

static int is_lang(int i, int lang) { /* lang: 0 German, 1 English */
    return !examples[i].lang[0] || !strcmp(examples[i].lang, lang ? "en" : "de");
}
static void path_of(int i, char *p) {
    ksnprintf(p, VFS_PATH, EXDIR "/%s", examples[i].path);
}
/* writes the examples of a language that are missing; folders only when `dirs` */
static void ex_put(int lang, int dirs) {
    u32 now = fs_now();
    if (dirs) {
        fsx_mkdir(EXDIR, now);
        fsx_mkdir(EXDIR "/BASIC", now);
        fsx_mkdir(EXDIR "/C", now);
    }
    for (int i = 0; i < NEXAMPLES; i++) {
        if (!is_lang(i, lang))
            continue;
        char p[VFS_PATH], d[VFS_PATH];
        path_of(i, p);
        strlcpy_(d, p, VFS_PATH);
        char *sl = strrchr(d, '/');
        vfs_ent e;
        if (sl)
            *sl = 0;
        if (fsx_stat(d, &e) || !e.dir || !fsx_stat(p, &e)) /* its folder is gone, or it is there */
            continue;
        fsx_write(p, examples[i].data, examples[i].len, now);
    }
}
/* 1 when the file is still exactly the example */
static int unchanged(int i, const char *p) {
    vfs_ent e;
    if (fsx_stat(p, &e) || e.dir || e.size != examples[i].len)
        return 0;
    u8 *b = kmalloc(examples[i].len + 1);
    if (!b)
        return 0;
    int same = fsx_read(p, b, examples[i].len) == (int64_t)examples[i].len &&
               !memcmp(b, examples[i].data, examples[i].len);
    kfree(b);
    return same;
}
void examples_seed(void) {
    if (fs_ok())
        ex_put(cfg_lang, 1);
}
void examples_lang(int from) {
    vfs_ent e;
    if (!fs_ok() || fsx_stat(EXDIR, &e) || !e.dir)
        return;
    int to = !from;
    for (int i = 0; i < NEXAMPLES; i++) {
        if (!examples[i].lang[0] || is_lang(i, to)) /* for both languages: stays */
            continue;
        char p[VFS_PATH];
        path_of(i, p);
        if (unchanged(i, p)) /* a changed one stays, even when the other language has its name */
            fsx_remove(p);
    }
    ex_put(to, 0);
}
