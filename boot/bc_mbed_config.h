#pragma once
/* Mbed TLS for Boot-Cat: only what checking the signature of the kernel needs
   (SHA-256 and ECDSA with P-256) */
#define MBEDTLS_HAVE_ASM
#define MBEDTLS_NO_UDBL_DIVISION
#define MBEDTLS_PLATFORM_C
#define MBEDTLS_PLATFORM_MEMORY
#define MBEDTLS_PLATFORM_NO_STD_FUNCTIONS
#define MBEDTLS_PLATFORM_CALLOC_MACRO bc_calloc
#define MBEDTLS_PLATFORM_FREE_MACRO   kfree
#define MBEDTLS_PLATFORM_SNPRINTF_MACRO bc_nosnprintf
#define MBEDTLS_PLATFORM_PRINTF_MACRO   bc_noprintf
#define MBEDTLS_PLATFORM_FPRINTF_MACRO  bc_nofprintf
#define MBEDTLS_PLATFORM_EXIT_MACRO     bc_exit
#define MBEDTLS_SHA256_C
#define MBEDTLS_BIGNUM_C
#define MBEDTLS_ECP_C
#define MBEDTLS_ECDSA_C
#define MBEDTLS_ASN1_PARSE_C
#define MBEDTLS_ASN1_WRITE_C
#define MBEDTLS_ECP_DP_SECP256R1_ENABLED
#include <stddef.h>
void *bc_calloc(size_t, size_t);
void kfree(void *);
int bc_nosnprintf(char *, size_t, const char *, ...);
int bc_noprintf(const char *, ...);
int bc_nofprintf(void *, const char *, ...);
void bc_exit(int);
