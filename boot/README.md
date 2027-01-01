# Boot-Cat

Boot-Cat is the boot loader of Violyx (UEFI, x86-64). Kernel and Boot-Cat speak the Violyx boot
protocol, `kernel/vxboot.h`: the kernel carries one request, Boot-Cat answers it with one block
of information. Up to 0.5.1 they used the requests of the Limine boot protocol instead; for the
change both still understand that older form once (`kernel/bootold.c`: the first start after an
update comes from the old Boot-Cat; `old_answer` in `bootcat.c`: the previous version kept after
an update). That part can go when no update from 0.5.1 or older is offered any more.

- **Where the system comes from:** on an installed Violyx from VioFS, `/system/boot` with
  `violyx.elf`, `violyx-alt.elf`, `install.bin` and `boot.conf`. Boot-Cat reads VioFS with the
  same code as the kernel (`kernel/viofs.c`), only reading. On a live medium (and as fallback)
  from the FAT partition it was started from (`/boot`), or from the ISO 9660 file system of a CD.
- **Configuration:** `boot.conf` (the form of the `limine.conf` of Violyx 0.4, which is still
  read): entries with `path:` and `module_path:`, and `timeout:`. After an update it holds the
  new and the previous version; Boot-Cat shows them for 5 seconds in a Violyx window.
- **Boot manager:** other systems come from the firmware's start entries (Windows and Linux add
  theirs when installed) and from a look onto every EFI partition for the Windows Boot Manager.
  When there is one, Boot-Cat lists the systems centred on black, each in its own colour,
  Violyx in violet. The one started last is chosen (the EFI variable `BootCatLast`; the Violyx
  installer clears it, so the first start after an installation is Violyx). After 5 seconds it
  starts; an arrow key stops the countdown, Enter starts.
- **For the kernel:** framebuffer (the monitor's own resolution from its EDID when the firmware
  offers it), memory map, the direct map of physical memory, RSDP, kernel file with its disk and
  partition IDs, modules, EFI system table and EFI memory map.

**Updates:** the kernel carries Boot-Cat (`kernel/bootcat.s`) and keeps the one on the boot
partition current (`kernel/update.c`, `upd_loader`). There, a Violyx 0.4 that Limine started
moves its system into VioFS and gets Boot-Cat in place of Limine.

**Signature:** a release is built with `make KEY=...` (the secret update key). Then the kernel
carries its signature (72 bytes at the end of `violyx.elf`: ECDSA P-256 over SHA-256, then
`VXKSIG01`, the same key as for updates, `system/update_key.h`), and Boot-Cat checks it before it
starts a kernel (Mbed TLS, only SHA-256 and ECDSA). A changed or damaged kernel is replaced by
the previous version if that one is right; otherwise Boot-Cat warns and starts it only after
START is typed. Without `KEY` the kernel stays unsigned and Boot-Cat checks nothing.

**Build:** part of `make`; Boot-Cat itself is `build/boot/BOOTX64.EFI`, the image a firmware
starts from a CD `build/boot/efi.img`. On Linux it needs `clang` and `lld-link`. In Violyx, cc
builds it as part of the whole system (`build` in the Console, `system/cc/build.c`): vas writes
UEFI programs (PE32+ with base relocations), and `efi_main` takes the Microsoft calling
convention through `__attribute__((ms_abi))`.

Files: `bootcat.c` (the loader), `efi.h` (the parts of UEFI it uses). The font is VX-16, the
system font of Violyx (fonts/vx-16-cp437.bdf).

Copyright (c) 2026-2027, Merecete. BSD-3-Clause.
