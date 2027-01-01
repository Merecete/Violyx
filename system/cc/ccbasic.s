# The runtime of Violyx-BASIC and its network part, as assembly text for cc spiel.bas (basic.c).
# Too big for ccdata.h (cc would need too much memory to compile them as C arrays), so they come
# in as they are. The files are made by the Makefile and by build.c (without .loc lines).
.section .rodata
.globl bas_rt_text
bas_rt_text:
    .incbin "build/cc/basic_rt.txt"
    .byte 0
.globl bas_net_text
bas_net_text:
    .incbin "build/cc/basic_net.txt"
    .byte 0
.section .note.GNU-stack,"",@progbits
