/* setjmp and longjmp for programs made by the Violyx C compiler (system/cc/lib/crt_violyx.s).
   Local variables that change after setjmp and are read after longjmp should be volatile.
   SPDX-License-Identifier: BSD-3-Clause */
#ifndef _SETJMP_H
#define _SETJMP_H
typedef void *jmp_buf[8];
int setjmp(jmp_buf env);
void longjmp(jmp_buf env, int val);
#define _setjmp  setjmp
#define _longjmp longjmp
#endif
