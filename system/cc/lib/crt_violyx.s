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

# setjmp and longjmp, also as GCC's __builtin_setjmp/__builtin_longjmp (buffer void *[8]): the
# callee-saved registers, the stack pointer after the return and the return address.
  .globl __builtin_setjmp, setjmp, _setjmp
__builtin_setjmp:
setjmp:
_setjmp:
  mov %rbx, (%rdi)
  mov %rbp, 8(%rdi)
  mov %r12, 16(%rdi)
  mov %r13, 24(%rdi)
  mov %r14, 32(%rdi)
  mov %r15, 40(%rdi)
  lea 8(%rsp), %rdx
  mov %rdx, 48(%rdi)
  mov (%rsp), %rdx
  mov %rdx, 56(%rdi)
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
  mov (%rdi), %rbx
  mov 8(%rdi), %rbp
  mov 16(%rdi), %r12
  mov 24(%rdi), %r13
  mov 32(%rdi), %r14
  mov 40(%rdi), %r15
  mov 48(%rdi), %rsp
  jmp *56(%rdi)
