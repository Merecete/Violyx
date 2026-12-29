/* stdatomic.h of the Violyx C compiler. A Violyx program runs as one thread, so the operations
   are plain reads and writes. SPDX-License-Identifier: BSD-3-Clause */
#ifndef _STDATOMIC_H
#define _STDATOMIC_H
typedef enum {
    memory_order_relaxed, memory_order_consume, memory_order_acquire, memory_order_release,
    memory_order_acq_rel, memory_order_seq_cst
} memory_order;
#define ATOMIC_BOOL_LOCK_FREE 2
#define ATOMIC_CHAR_LOCK_FREE 2
#define ATOMIC_SHORT_LOCK_FREE 2
#define ATOMIC_INT_LOCK_FREE 2
#define ATOMIC_LONG_LOCK_FREE 2
#define ATOMIC_LLONG_LOCK_FREE 2
#define ATOMIC_POINTER_LOCK_FREE 2
#define ATOMIC_VAR_INIT(v) (v)
#define ATOMIC_FLAG_INIT {0}
typedef struct { _Bool v; } atomic_flag;
typedef _Bool atomic_bool;
typedef char atomic_char;
typedef signed char atomic_schar;
typedef unsigned char atomic_uchar;
typedef short atomic_short;
typedef unsigned short atomic_ushort;
typedef int atomic_int;
typedef unsigned int atomic_uint;
typedef long atomic_long;
typedef unsigned long atomic_ulong;
typedef long long atomic_llong;
typedef unsigned long long atomic_ullong;
typedef long atomic_intptr_t;
typedef unsigned long atomic_uintptr_t;
typedef unsigned long atomic_size_t;
#define atomic_init(p, v) (*(p) = (v))
#define kill_dependency(x) (x)
#define atomic_thread_fence(o) ((void)0)
#define atomic_signal_fence(o) ((void)0)
#define atomic_is_lock_free(p) 1
#define atomic_load(p) (*(p))
#define atomic_load_explicit(p, o) (*(p))
#define atomic_store(p, v) ((void)(*(p) = (v)))
#define atomic_store_explicit(p, v, o) ((void)(*(p) = (v)))
#define atomic_exchange(p, v) ({ __typeof__(*(p)) __o = *(p); *(p) = (v); __o; })
#define atomic_exchange_explicit(p, v, o) atomic_exchange(p, v)
#define atomic_compare_exchange_strong(p, e, d) \
    ({ int __r = *(p) == *(e); if (__r) *(p) = (d); else *(e) = *(p); __r; })
#define atomic_compare_exchange_weak(p, e, d) atomic_compare_exchange_strong(p, e, d)
#define atomic_compare_exchange_strong_explicit(p, e, d, s, f) atomic_compare_exchange_strong(p, e, d)
#define atomic_compare_exchange_weak_explicit(p, e, d, s, f) atomic_compare_exchange_strong(p, e, d)
#define atomic_fetch_add(p, v) ({ __typeof__(*(p)) __o = *(p); *(p) += (v); __o; })
#define atomic_fetch_sub(p, v) ({ __typeof__(*(p)) __o = *(p); *(p) -= (v); __o; })
#define atomic_fetch_or(p, v) ({ __typeof__(*(p)) __o = *(p); *(p) |= (v); __o; })
#define atomic_fetch_xor(p, v) ({ __typeof__(*(p)) __o = *(p); *(p) ^= (v); __o; })
#define atomic_fetch_and(p, v) ({ __typeof__(*(p)) __o = *(p); *(p) &= (v); __o; })
#define atomic_fetch_add_explicit(p, v, o) atomic_fetch_add(p, v)
#define atomic_fetch_sub_explicit(p, v, o) atomic_fetch_sub(p, v)
#define atomic_fetch_or_explicit(p, v, o) atomic_fetch_or(p, v)
#define atomic_fetch_xor_explicit(p, v, o) atomic_fetch_xor(p, v)
#define atomic_fetch_and_explicit(p, v, o) atomic_fetch_and(p, v)
#define atomic_flag_test_and_set(f) ({ _Bool __o = (f)->v; (f)->v = 1; __o; })
#define atomic_flag_test_and_set_explicit(f, o) atomic_flag_test_and_set(f)
#define atomic_flag_clear(f) ((void)((f)->v = 0))
#define atomic_flag_clear_explicit(f, o) atomic_flag_clear(f)
#endif
