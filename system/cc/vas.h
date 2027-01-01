#pragma once
/* vas: the assembler of Violyx. It reads the assembly that the C compiler writes (AT&T syntax, the
 * x86-64 subset the compiler writes plus what hand-written runtime code needs) and builds the finished
 * program right away: all files together, symbols resolved across them, no object files and no
 * linker. The result is a static ELF executable at a fixed address. */
#include <stddef.h>
#include <stdint.h>

typedef struct {
    const char *name; /* for messages */
    const char *text; /* NUL-terminated assembly */
} vas_file;

typedef struct {
    uint64_t base;     /* address of the first segment (Violyx: 0x640000400000) */
    const char *entry; /* symbol the program starts at, e.g. "_start" */
    int listing;       /* test mode: undefined symbols are 0, a list of bytes per line is made */
    int kernel;        /* the kernel: .vxboot, .text, .rodata and .data in segments of their own,
                        * as kernel/link.ld (base 0xffffffff80000000) */
    /* .incbin: the bytes of a file (0 when read); freefile, if set, gives them back */
    int (*readfile)(const char *name, unsigned char **data, size_t *len, void *ctx);
    void (*freefile)(unsigned char *data, void *ctx);
    void *ctx;
    int gc;            /* leave out functions and data that nothing reaches from the entry point */
    int pe;            /* a UEFI program (PE32+, as BOOTX64.EFI) instead of ELF: base is the image
                        * base, the firmware may move it (base relocations for every address) */
} vas_opts;

typedef struct {
    uint8_t *elf; /* the executable (malloc), 0 on error */
    size_t elf_len;
    char err[256]; /* first error, "file:line: message" */
    char *list;    /* listing mode: "file:line: bytes" lines (malloc) */
    size_t list_len;
    uint64_t text_size, data_size, bss_size;
    int gc_kept, gc_dropped; /* pieces kept and left out (with gc) */
} vas_result;

int vas_build(const vas_file *files, int n, const vas_opts *o, vas_result *r);
/* the unused pieces of the files blanked out, as the gc of vas_build does (see vas.c) */
char **vas_gc_text(const vas_file *files, int nf, const char *entry, vas_result *r);
/* the kept lines of files[from..] as one text without blank lines (bundles carried by cc) */
char *vas_gc_bundle(const vas_file *files, int nf, int from, const char *entry, vas_result *r);
