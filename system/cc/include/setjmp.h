/* setjmp and longjmp for programs made by the Violyx C compiler (system/cc/lib/crt_violyx.s).
   Use them in simple places: if (setjmp(b)), if (setjmp(b) == 0) or r = setjmp(b).
   SPDX-License-Identifier: BSD-3-Clause */
#ifndef _SETJMP_H
#define _SETJMP_H
typedef void *jmp_buf[5];
int setjmp(jmp_buf env);
void longjmp(jmp_buf env, int val);
#define _setjmp  setjmp
#define _longjmp longjmp
#endif
