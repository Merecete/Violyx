#include "violyx.h"
/* Without the C library of the Violyx compiler (cc): the start, the system call and the few
 * C functions the SDK needs itself. With it (VX_LIBC), these come from there. */
#ifndef VX_LIBC
__asm__(
    ".text\n.globl _start\n_start:\n  and $-16,%rsp\n  call __vx_guard\n  call main\n  xor %edi,%edi\n  xor %eax,%eax\n  int $48\n1: jmp 1b\n"
    "vx_sys:\n .globl vx_sys\n  mov %rdi,%rax\n  mov %rsi,%rdi\n  mov %rdx,%rsi\n  mov %rcx,%rdx\n  int $48\n  ret\n");
/* The stack guard (gcc -fstack-protector-strong): a random value, set before main */
unsigned long __stack_chk_guard = 0x5f3759df0badc0deul;
__attribute__((no_stack_protector, used)) void __vx_guard(void) {
    unsigned a = 1, b, c = 0, d, lo, hi;
    __asm__ volatile("cpuid" : "+a"(a), "=b"(b), "+c"(c), "=d"(d));
    unsigned long g = 0;
    unsigned char ok = 0;
    if (c >> 30 & 1)
        for (int i = 0; i < 32 && !ok; i++)
            __asm__ volatile("rdrand %0; setc %1" : "=r"(g), "=qm"(ok));
    __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi));
    g ^= ((unsigned long)hi << 32 | lo) * 0x9E3779B97F4A7C15ul;
    __stack_chk_guard = g & ~0xFFul;
}
/* a function wrote past its array: the program ends at once instead of running on damaged */
__attribute__((noreturn, used)) void __stack_chk_fail(void) {
    for (;;)
        __asm__ volatile("int $48" ::"a"(0), "D"(134));
}
void *memcpy(void *d, const void *s, size_t n) {
    void *r = d;
    __asm__ volatile("rep movsb" : "+D"(d), "+S"(s), "+c"(n)::"memory");
    return r;
}
void *memset(void *d, int c, size_t n) {
    void *r = d;
    __asm__ volatile("rep stosb" : "+D"(d), "+c"(n) : "a"(c) : "memory");
    return r;
}
void *memmove(void *d, const void *s, size_t n) {
    char *a = d;
    const char *b = s;
    if (a < b)
        while (n--)
            *a++ = *b++;
    else
        while (n--)
            a[n] = b[n];
    return d;
}
size_t strlen(const char *s) {
    size_t n = 0;
    while (s[n])
        n++;
    return n;
}
int memcmp(const void *x, const void *y, size_t n) {
    const unsigned char *a = x, *b = y;
    for (size_t i = 0; i < n; i++)
        if (a[i] != b[i])
            return a[i] - b[i];
    return 0;
}
int strcmp(const char *a, const char *b) {
    while (*a && *a == *b) {
        a++;
        b++;
    }
    return (unsigned char)*a - (unsigned char)*b;
}
int strncmp(const char *a, const char *b, size_t n) {
    for (size_t i = 0; i < n; i++) {
        if (a[i] != b[i] || !a[i])
            return (unsigned char)a[i] - (unsigned char)b[i];
    }
    return 0;
}
#endif
static uint32_t cells[240 * 100];
static int W, H;
static void dims(void) {
    long v = vx_sys(4, 0, 0, 0);
    W = (int)(v >> 16);
    H = (int)(v & 0xFFFF);
}
int vx_cols(void) {
    dims();
    return W;
}
int vx_rows(void) {
    dims();
    return H;
}
void vx_clear(uint8_t a) {
    dims();
    for (int i = 0; i < W * H; i++)
        cells[i] = (uint32_t)' ' | (uint32_t)(a & 15) << 8 | (uint32_t)(a >> 4) << 16;
}
void vx_put(int x, int y, char c, uint8_t a) {
    vx_paint(x, y, c, a & 15, a >> 4);
}
void vx_paint(int x, int y, char c, uint8_t fg, uint8_t bg) {
    if (!W)
        dims();
    if (x >= 0 && x < W && y >= 0 && y < H)
        cells[y * W + x] = (uint32_t)(uint8_t)c | (uint32_t)fg << 8 | (uint32_t)bg << 16;
}
uint8_t vx_rgb(int r, int g, int b) {
    int q = (r + g + b) / 3;
    if (r / 10 == q / 10 && g / 10 == q / 10 && b / 10 == q / 10)
        return (uint8_t)(232 + (q * 23) / 255);
    return (uint8_t)(16 + 36 * (r * 5 / 255) + 6 * (g * 5 / 255) + b * 5 / 255);
}
void vx_text(int x, int y, const char *s, uint8_t a) {
    for (; *s; s++)
        vx_put(x++, y, *s, a);
}
void vx_number(int x, int y, long v, uint8_t a) {
    char b[24];
    int n = 0;
    if (v < 0) {
        vx_put(x++, y, '-', a);
        v = -v;
    }
    do {
        b[n++] = (char)('0' + v % 10);
        v /= 10;
    } while (v);
    while (n)
        vx_put(x++, y, b[--n], a);
}
void vx_pixcell(int x, int y, int ix, int iy) {
    if (!W)
        dims();
    if (x >= 0 && x < W && y >= 0 && y < H && ix >= 0 && ix < 240 && iy >= 0 && iy < 100)
        cells[y * W + x] = 0x80000000u | (uint32_t)ix << 8 | (uint32_t)iy << 16;
}
void vx_pixcell_slot(int x, int y, int slot, int ix, int iy) {
    if (!W)
        dims();
    if (x >= 0 && x < W && y >= 0 && y < H && ix >= 0 && ix < 240 && iy >= 0 && iy < 100)
        cells[y * W + x] =
            0x80000000u | (uint32_t)ix << 8 | (uint32_t)iy << 16 | (uint32_t)(slot & 31) << 23;
}
int vx_resolve(const char *name, uint32_t *ip) {
    long r = vx_sys(29, 1, (long)name, 0);
    if (r < 0)
        return (int)r;
    long end = vx_ms() + 25000; /* the kernel asks up to three times */
    while (!(r = vx_sys(29, 2, 0, (long)ip))) {
        if (vx_ms() > end)
            return VX_NOTFOUND;
        vx_wait(10);
    }
    return r == 1 ? 0 : VX_NOTFOUND;
}
int vx_connect(uint32_t ip, int port) {
    long r = vx_sys(29, 3, ip, port);
    if (r < 0)
        return (int)r;
    long end = vx_ms() + 15000;
    while (!(r = vx_sys(29, 4, 0, 0))) {
        if (vx_ms() > end) {
            vx_disconnect();
            return VX_IOERR;
        }
        vx_wait(10);
    }
    return r == 1 ? 0 : VX_IOERR;
}
void vx_show(void) {
    vx_sys(18, (long)cells, W, H);
}
void vx_title(const char *s) {
    vx_sys(5, (long)s, 0, 0);
}
void *vx_alloc(size_t n) {
    long p = vx_sys(8, (long)n, 0, 0);
    return p == -1 ? 0 : (void *)p;
}
int vx_random(int n) {
    static uint32_t r;
    if (!r)
        r = (uint32_t)vx_ms() * 2654435761u + vx_time();
    r = r * 1103515245u + 12345u;
    return (int)((r >> 16) % (uint32_t)n);
}
