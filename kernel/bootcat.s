# Boot-Cat, the boot loader of Violyx (boot/bootcat.c), carried inside the kernel so that an update
# brings the current one onto the boot partition (update.c, upd_loader)
# SPDX-License-Identifier: BSD-3-Clause
.section .rodata
.balign 16
.globl bootcat_efi, bootcat_efi_end
bootcat_efi:
    .incbin "build/boot/BOOTX64.EFI"
bootcat_efi_end:
.section .note.GNU-stack,"",@progbits
