# Violyx: the 64-bit entry and the interrupt stubs. Boot-Cat hands over in long mode.
# AT&T syntax, for vas (Violyx's own assembler) and for the GNU assembler alike.
# SPDX-License-Identifier: BSD-3-Clause
.text
.globl _start, gdt_load, proc_enter, proc_back
_start:
    leaq stack_top(%rip), %rsp
    cld
    call kmain
1:  cli
    hlt
    jmp 1b

gdt_load:                   # rdi = the GDTR
    lgdt (%rdi)
    movl $0x10, %eax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %ss
    xorl %eax, %eax
    movw %ax, %fs
    movw %ax, %gs
    popq %rdi
    pushq $0x08
    pushq %rdi
    lretq

# one stub per vector: an error code of 0 where the processor gives none, then the number
isr0:
    pushq $0
    pushq $0
    jmp isr_common
isr1:
    pushq $0
    pushq $1
    jmp isr_common
isr2:
    pushq $0
    pushq $2
    jmp isr_common
isr3:
    pushq $0
    pushq $3
    jmp isr_common
isr4:
    pushq $0
    pushq $4
    jmp isr_common
isr5:
    pushq $0
    pushq $5
    jmp isr_common
isr6:
    pushq $0
    pushq $6
    jmp isr_common
isr7:
    pushq $0
    pushq $7
    jmp isr_common
isr8:
    pushq $8
    jmp isr_common
isr9:
    pushq $0
    pushq $9
    jmp isr_common
isr10:
    pushq $10
    jmp isr_common
isr11:
    pushq $11
    jmp isr_common
isr12:
    pushq $12
    jmp isr_common
isr13:
    pushq $13
    jmp isr_common
isr14:
    pushq $14
    jmp isr_common
isr15:
    pushq $0
    pushq $15
    jmp isr_common
isr16:
    pushq $0
    pushq $16
    jmp isr_common
isr17:
    pushq $17
    jmp isr_common
isr18:
    pushq $0
    pushq $18
    jmp isr_common
isr19:
    pushq $0
    pushq $19
    jmp isr_common
isr20:
    pushq $0
    pushq $20
    jmp isr_common
isr21:
    pushq $21
    jmp isr_common
isr22:
    pushq $0
    pushq $22
    jmp isr_common
isr23:
    pushq $0
    pushq $23
    jmp isr_common
isr24:
    pushq $0
    pushq $24
    jmp isr_common
isr25:
    pushq $0
    pushq $25
    jmp isr_common
isr26:
    pushq $0
    pushq $26
    jmp isr_common
isr27:
    pushq $0
    pushq $27
    jmp isr_common
isr28:
    pushq $0
    pushq $28
    jmp isr_common
isr29:
    pushq $29
    jmp isr_common
isr30:
    pushq $30
    jmp isr_common
isr31:
    pushq $0
    pushq $31
    jmp isr_common
isr32:
    pushq $0
    pushq $32
    jmp isr_common
isr33:
    pushq $0
    pushq $33
    jmp isr_common
isr34:
    pushq $0
    pushq $34
    jmp isr_common
isr35:
    pushq $0
    pushq $35
    jmp isr_common
isr36:
    pushq $0
    pushq $36
    jmp isr_common
isr37:
    pushq $0
    pushq $37
    jmp isr_common
isr38:
    pushq $0
    pushq $38
    jmp isr_common
isr39:
    pushq $0
    pushq $39
    jmp isr_common
isr40:
    pushq $0
    pushq $40
    jmp isr_common
isr41:
    pushq $0
    pushq $41
    jmp isr_common
isr42:
    pushq $0
    pushq $42
    jmp isr_common
isr43:
    pushq $0
    pushq $43
    jmp isr_common
isr44:
    pushq $0
    pushq $44
    jmp isr_common
isr45:
    pushq $0
    pushq $45
    jmp isr_common
isr46:
    pushq $0
    pushq $46
    jmp isr_common
isr47:
    pushq $0
    pushq $47
    jmp isr_common
isr48:
    pushq $0
    pushq $48
    jmp isr_common
isr_common:
    pushq %rax
    pushq %rcx
    pushq %rdx
    pushq %rbx
    pushq %rbp
    pushq %rsi
    pushq %rdi
    pushq %r8
    pushq %r9
    pushq %r10
    pushq %r11
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15
    movq %rsp, %rdi
    movq %rsp, %rbp
    andq $-16, %rsp
    cld
    call isr_handler
    movq %rbp, %rsp
isr_pop:
    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %r11
    popq %r10
    popq %r9
    popq %r8
    popq %rdi
    popq %rsi
    popq %rbp
    popq %rbx
    popq %rdx
    popq %rcx
    popq %rax
    addq $16, %rsp
    iretq

proc_enter:                 # rdi = the frame to return to, rsi = where the kernel stack is kept
    pushq %rbx
    pushq %rbp
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15
    movq %rsp, (%rsi)
    movq %rdi, %rsp
    jmp isr_pop
proc_back:                  # rdi = the kernel stack kept
    movq %rdi, %rsp
    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %rbp
    popq %rbx
    ret

.section .rodata
.globl isr_table
.balign 8
isr_table:
    .quad isr0
    .quad isr1
    .quad isr2
    .quad isr3
    .quad isr4
    .quad isr5
    .quad isr6
    .quad isr7
    .quad isr8
    .quad isr9
    .quad isr10
    .quad isr11
    .quad isr12
    .quad isr13
    .quad isr14
    .quad isr15
    .quad isr16
    .quad isr17
    .quad isr18
    .quad isr19
    .quad isr20
    .quad isr21
    .quad isr22
    .quad isr23
    .quad isr24
    .quad isr25
    .quad isr26
    .quad isr27
    .quad isr28
    .quad isr29
    .quad isr30
    .quad isr31
    .quad isr32
    .quad isr33
    .quad isr34
    .quad isr35
    .quad isr36
    .quad isr37
    .quad isr38
    .quad isr39
    .quad isr40
    .quad isr41
    .quad isr42
    .quad isr43
    .quad isr44
    .quad isr45
    .quad isr46
    .quad isr47
    .quad isr48

.bss
.balign 16
    .skip 524288
stack_top:
.section .note.GNU-stack,"",@progbits
