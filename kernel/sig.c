#include "os.h"
#include "../system/update_key.h"
#include "mbedtls/ecdsa.h"
#include "mbedtls/sha256.h"
/* The signature of an update, checked by the kernel itself: the update program checks it as well,
 * but whatever a program hands over could come from a program that was taken over, so the kernel
 * only takes files signed with the key of Violyx (system/update_key.h, P-256, SHA-256). */
void *k_calloc(size_t n, size_t s) {
    if (s && n > (size_t)-1 / s)
        return 0;
    void *p = kmalloc(n * s ? n * s : 1);
    if (p)
        memset(p, 0, n * s);
    return p;
}
int k_noprintf(const char *f, ...) {
    (void)f;
    return 0;
}
int k_nofprintf(void *s, const char *f, ...) {
    (void)s;
    (void)f;
    return 0;
}
void k_exit(int c) {
    (void)c;
    for (;;)
        __asm__("hlt");
}
long long k_time(long long *t) {
    long long v = fs_now();
    if (t)
        *t = v;
    return v;
}
int upd_sig_ok(const u8 *msg, u64 n, const u8 *sig) {
    u8 h[32];
    if (mbedtls_sha256(msg, n, h, 0))
        return 0;
    mbedtls_ecp_group g;
    mbedtls_ecp_point q;
    mbedtls_mpi r, s;
    mbedtls_ecp_group_init(&g);
    mbedtls_ecp_point_init(&q);
    mbedtls_mpi_init(&r);
    mbedtls_mpi_init(&s);
    int ok = !mbedtls_ecp_group_load(&g, MBEDTLS_ECP_DP_SECP256R1) &&
             !mbedtls_ecp_point_read_binary(&g, &q, update_pub, sizeof update_pub) &&
             !mbedtls_mpi_read_binary(&r, sig, 32) && !mbedtls_mpi_read_binary(&s, sig + 32, 32) &&
             !mbedtls_ecdsa_verify(&g, h, 32, &q, &r, &s);
    mbedtls_mpi_free(&r);
    mbedtls_mpi_free(&s);
    mbedtls_ecp_point_free(&q);
    mbedtls_ecp_group_free(&g);
    return ok;
}
