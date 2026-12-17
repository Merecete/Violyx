# Start of a C program on Violyx, the system call and the helpers that need the processor directly.
  .text
  .globl _start
_start:
  and $-16, %rsp
  call __libc_start
1:
  jmp 1b

# long vx_sys(long n, long a, long b, long c)
  .globl vx_sys
vx_sys:
  mov %rdi, %rax
  mov %rsi, %rdi
  mov %rdx, %rsi
  mov %rcx, %rdx
  int $48
  ret

# setjmp and longjmp, also as GCC's __builtin_setjmp/__builtin_longjmp (buffer void *[5]).
# Code made by chibicc keeps nothing in the callee-saved registers but rbp and rsp, so the
# buffer holds rbp, rsp after the return, the return address and the two stack words above it:
# a value the caller pushed before the call (the 0 of "setjmp(b) == 0", the address of
# "r = setjmp(b)") is overwritten later and comes back from here on longjmp.
  .globl __builtin_setjmp, setjmp, _setjmp
__builtin_setjmp:
setjmp:
_setjmp:
  mov %rbp, (%rdi)
  lea 8(%rsp), %rax
  mov %rax, 8(%rdi)
  mov (%rsp), %rdx
  mov %rdx, 16(%rdi)
  mov 8(%rsp), %rdx
  mov %rdx, 24(%rdi)
  mov 16(%rsp), %rdx
  mov %rdx, 32(%rdi)
  xor %eax, %eax
  ret

  .globl __builtin_longjmp, longjmp, _longjmp
__builtin_longjmp:
longjmp:
_longjmp:
  mov %esi, %eax
  test %eax, %eax
  jnz 1f
  mov $1, %eax
1:
  mov (%rdi), %rbp
  mov 8(%rdi), %rsp
  mov 24(%rdi), %rdx
  mov %rdx, (%rsp)
  mov 32(%rdi), %rdx
  mov %rdx, 8(%rsp)
  jmp *16(%rdi)
