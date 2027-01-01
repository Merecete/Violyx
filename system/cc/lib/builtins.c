/* builtins.c: what the code of cc calls for some builtins (__builtin_clz, ctz, popcount and the
 * overflow checks). Without the C library, so that freestanding code (the kernel, the system
 * programs, Boot-Cat) can take it along as it is.
 * BSD-3-Clause, (c) 2026-2027 Merecete */
/* the bit builtins of the compiler (__builtin_clz, ctz, popcount) */
int __vx_clz(unsigned long x) {
    int n = 0;
    if (!x)
        return 64;
    while (!(x >> 63)) {
        x <<= 1;
        n++;
    }
    return n;
}
int __vx_ctz(unsigned long x) {
    int n = 0;
    if (!x)
        return 64;
    while (!(x & 1)) {
        x >>= 1;
        n++;
    }
    return n;
}
int __vx_popcount(unsigned long x) {
    x = x - ((x >> 1) & 0x5555555555555555ul);
    x = (x & 0x3333333333333333ul) + ((x >> 2) & 0x3333333333333333ul);
    x = (x + (x >> 4)) & 0x0f0f0f0f0f0f0f0ful;
    return (int)((x * 0x0101010101010101ul) >> 56);
}
/* __builtin_add/sub/mul_overflow: the exact result does not fit in *res (size bytes, uns) */
static int vx_fits(long hi, unsigned long lo, int size, int uns) {
    /* hi:lo is the exact result as a 128-bit number */
    if (uns) {
        if (hi)
            return 0;
        return size == 8 || lo < (1ul << (size * 8));
    }
    long v = (long)lo;
    if (hi != (v < 0 ? -1 : 0))
        return 0;
    if (size == 8)
        return 1;
    long lim = 1l << (size * 8 - 1);
    return v >= -lim && v < lim;
}
static void vx_put(void *res, unsigned long v, int size) {
    if (size == 1)
        *(unsigned char *)res = (unsigned char)v;
    else if (size == 2)
        *(unsigned short *)res = (unsigned short)v;
    else if (size == 4)
        *(unsigned *)res = (unsigned)v;
    else
        *(unsigned long *)res = v;
}
static void vx_wide(long x, int xu, long *hi, unsigned long *lo) {
    *lo = (unsigned long)x;
    *hi = xu ? 0 : (x < 0 ? -1 : 0);
}
static void vx_add128(long ah, unsigned long al, long bh, unsigned long bl, long *h, unsigned long *l) {
    *l = al + bl;
    *h = ah + bh + (*l < al);
}
int __vx_add_ovf(long x, int xu, long y, int yu, void *res, int size, int uns) {
    long ah, bh, h;
    unsigned long al, bl, l;
    vx_wide(x, xu, &ah, &al);
    vx_wide(y, yu, &bh, &bl);
    vx_add128(ah, al, bh, bl, &h, &l);
    vx_put(res, l, size);
    return !vx_fits(h, l, size, uns);
}
int __vx_sub_ovf(long x, int xu, long y, int yu, void *res, int size, int uns) {
    long ah, bh, h;
    unsigned long al, bl, l;
    vx_wide(x, xu, &ah, &al);
    vx_wide(y, yu, &bh, &bl);
    bh = ~bh;
    bl = ~bl;
    vx_add128(bh, bl, 0, 1, &bh, &bl); /* -b */
    vx_add128(ah, al, bh, bl, &h, &l);
    vx_put(res, l, size);
    return !vx_fits(h, l, size, uns);
}
int __vx_mul_ovf(long x, int xu, long y, int yu, void *res, int size, int uns) {
    /* the signs apart, the magnitudes multiplied in 32-bit pieces */
    int neg = 0;
    unsigned long a = (unsigned long)x, b = (unsigned long)y;
    if (!xu && x < 0)
        a = 0 - a, neg ^= 1;
    if (!yu && y < 0)
        b = 0 - b, neg ^= 1;
    unsigned long a0 = a & 0xffffffff, a1 = a >> 32, b0 = b & 0xffffffff, b1 = b >> 32;
    unsigned long p00 = a0 * b0, p01 = a0 * b1, p10 = a1 * b0, p11 = a1 * b1;
    unsigned long mid = (p00 >> 32) + (p01 & 0xffffffff) + (p10 & 0xffffffff);
    unsigned long lo = (p00 & 0xffffffff) | (mid << 32);
    unsigned long hi = p11 + (p01 >> 32) + (p10 >> 32) + (mid >> 32);
    long h;
    unsigned long l;
    if (neg) {
        vx_add128((long)~hi, ~lo, 0, 1, &h, &l);
    } else {
        h = (long)hi;
        l = lo;
    }
    vx_put(res, l, size);
    if (neg && !hi && !lo)
        h = 0;
    return !vx_fits(h, l, size, uns);
}
