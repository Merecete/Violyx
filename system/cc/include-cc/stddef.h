/* stddef.h of the Violyx C compiler. SPDX-License-Identifier: BSD-3-Clause */
#ifndef _STDDEF_H
#define _STDDEF_H
#ifndef NULL
#define NULL ((void *)0)
#endif
typedef unsigned long size_t;
typedef long ptrdiff_t;
typedef unsigned int wchar_t;
typedef struct { long __a; double __b; } max_align_t;
#define offsetof(type, member) __builtin_offsetof(type, member)
#endif
