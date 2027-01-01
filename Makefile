FONT   ?= fonts/vx-16-cp437.bdf
CC      = gcc
CFLAGS  = -U__linux__ -U__unix__ -U__unix -Ulinux -Uunix -nostdinc -isystem $(shell gcc -print-file-name=include) -m64 -ffreestanding -fno-pic -fno-pie -fstack-protector-strong -mstack-protector-guard=global -fno-builtin -mno-red-zone \
          -mcmodel=kernel -mgeneral-regs-only -O2 -Wall -Wextra -Wno-unused-parameter -Wno-misleading-indentation -Wno-missing-field-initializers -std=gnu11 $(EXTRA)
QEMU   ?= qemu-system-x86_64
LW      = third_party/lwip/src
LWSRC   = $(wildcard $(LW)/core/*.c $(LW)/core/ipv4/*.c) $(LW)/netif/ethernet.c
LWOBJ   = $(patsubst $(LW)/%.c,build/lw/%.o,$(LWSRC))
MB      = third_party/mbedtls
MBSRC   = $(wildcard $(MB)/library/*.c)
MBOBJ   = $(patsubst $(MB)/library/%.c,build/mb/%.o,$(MBSRC))
CACERTS ?= third_party/cacert/cacert.pem
INC     = -Ikernel/lwip_port -Ikernel/libc -I$(LW)/include -I$(MB)/include -Ikernel/mbed_port -DMBEDTLS_CONFIG_FILE='"violyx_tls_config.h"'
# the parts of Mbed TLS the kernel needs to check the signature of an update (kernel/sig.c)
KMB     = sha256 bignum bignum_core ecp ecp_curves ecdsa platform platform_util constant_time asn1parse asn1write
KMBOBJ  = $(patsubst %,build/mb/%.o,$(KMB))
OBJ     = build/entry.o build/intro.o build/main.o build/kbd.o build/lib.o build/str.o build/disk.o build/ui.o build/apps.o build/pci.o build/ahci.o build/nvme.o build/xhci.o build/acpi.o build/net.o build/sound.o build/install.o build/viofs.o build/vfsname.o build/fat.o build/exfat.o build/format.o build/drives.o build/iso9660.o build/cdda.o build/cdrom.o build/clock.o build/saver.o build/prog.o build/rge.o build/wall.o build/efi.o build/bootold.o build/bootcat.o build/shot.o build/rec.o build/usb2.o build/update.o build/parts.o build/resize.o build/sig.o build/examples.o build/apps_bin.o $(LWOBJ) $(KMBOBJ)
all: build/violyx.img build/violyx.iso build/violyx.vdi
build/font.h: tools/mkfont.py $(FONT)
	@mkdir -p build
	python3 tools/mkfont.py $(FONT) $@
build/ui.o: build/font.h
build/appicons.h: tools/mkicons.py
	@mkdir -p build
	python3 tools/mkicons.py $@ build/icons
build/apps.o: build/appicons.h
build/ca_der.h: tools/mkca.py $(CACERTS)
	@mkdir -p build
	python3 tools/mkca.py $@ $(CACERTS)
APPSRC=$(wildcard sdk/examples/*.c sdk/examples/*.h sdk/examples/basic/* sdk/helpers/*.c sdk/helpers/*.h sdk/*.h sdk/icons/*.png) sdk/violyx.c sdk/violyx.h sdk/link.ld sdk/mkvpk.py sdk/Makefile
# the help of Violyx BASIC (built into it) and the examples for /home/Examples (built into the kernel)
sdk/examples/basic_help.h kernel/examples.h &: $(wildcard sdk/examples/basic/* sdk/examples/home/*) sdk/icons/snake.png sdk/icons/hello.png tools/mkbasex.py
	python3 tools/mkbasex.py
build/apps/sdk.stamp: $(APPSRC) sdk/examples/basic_help.h
	$(MAKE) -C sdk apps OUT=../build/apps
	touch $@

# ---------- System programs in ring 3 (system/): built like SDK programs, embedded in the kernel ----------
U3      = -U__linux__ -U__unix__ -U__unix -Ulinux -Uunix -O2 -ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fpie -fno-asynchronous-unwind-tables -nostdinc -isystem $(shell gcc -print-file-name=include) -m64 -march=x86-64 -fno-tree-loop-distribute-patterns -DRING3 -Isystem -Isystem/web -Ikernel -Ibuild \
          -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -Wno-sign-compare -Wno-misleading-indentation -std=gnu11
UMB     = -Ikernel/libc -I$(MB)/include -Ikernel/mbed_port -DMBEDTLS_CONFIG_FILE='"violyx_tls_config.h"'
UHDR    = system/os.h system/common.h kernel/str.h kernel/viofs.h kernel/version.h
UMBOBJ  = $(patsubst $(MB)/library/%.c,build/umb/%.o,$(MBSRC))
URT     = build/u/rt.o build/u/str.o build/u/vfsname.o
WEBPSRC = $(wildcard third_party/libwebp/src/dec/*.c third_party/libwebp/src/dsp/*.c third_party/libwebp/src/utils/*.c)
WEBPOBJ = $(patsubst third_party/libwebp/src/%.c,build/uwebp/%.o,$(WEBPSRC))
UDEC    = build/u/decode.o build/uwebp/libwebp.a
UWEB    = build/u/web/http.o build/u/web/tls.o build/u/web/cookies.o build/u/web/html.o $(UDEC) build/umb/libmbed.a
ULD     = ld -m elf_x86_64 -static -nostdlib --no-relax -z max-page-size=0x1000 -z noexecstack -T sdk/link.ld
build/u/%.o: system/%.c $(UHDR)
	@mkdir -p $(dir $@)
	$(CC) $(U3) -c $< -o $@
build/u/str.o: kernel/str.c kernel/str.h
	@mkdir -p build/u
	$(CC) $(U3) -c $< -o $@
build/u/vfsname.o: kernel/vfsname.c kernel/viofs.h
	@mkdir -p build/u
	$(CC) $(U3) -c $< -o $@
build/u/decode.o: system/decode.c sdk/helpers/vxdec.c sdk/helpers/vximage.h sdk/helpers/vxinflate.h $(UHDR)
	@mkdir -p build/u
	$(CC) $(U3) -Isdk/helpers/inc -Ithird_party/libwebp -w -c $< -o $@
build/uwebp/libwebp.a: $(WEBPOBJ)
	rm -f $@
	ar rcs $@ $^
build/uwebp/%.o: third_party/libwebp/src/%.c
	@mkdir -p $(dir $@)
	$(CC) $(U3) -DHAVE_CONFIG_H -Isdk/helpers/inc -Ithird_party/libwebp -Dmalloc=vxw_malloc -Dcalloc=vxw_calloc -Dfree=vxw_free -w -Werror=implicit-function-declaration -Werror=int-conversion -c $< -o $@
build/u/web/%.o: system/web/%.c system/web/web.h system/web/html.h $(UHDR)
	@mkdir -p build/u/web
	$(CC) $(U3) $(UMB) -c $< -o $@
build/u/web/tls.o: build/ca_der.h
build/u/web/html.o: kernel/cp437.h
build/umb/libmbed.a: $(UMBOBJ)
	rm -f $@
	ar rcs $@ $^
build/umb/%.o: $(MB)/library/%.c kernel/mbed_port/violyx_tls_config.h
	@mkdir -p build/umb
	$(CC) $(U3) -w $(UMB) -c $< -o $@
build/u/games_%.o: system/games.c $(UHDR)
	@mkdir -p build/u
	$(CC) $(U3) -DGAME=app_$* -c $< -o $@
build/u/clock.o: kernel/clockface.h kernel/sintab.h
build/u/commands.o: system/web/web.h
build/u/update.o: system/update.c system/update_key.h system/web/web.h $(UHDR)
	@mkdir -p $(dir $@)
	$(CC) $(U3) $(UMB) -c $< -o $@
build/sys/update.elf: build/u/update.o $(UWEB) $(URT)
# name, title, columns and rows of each program
VPK_calc     = --name calc --title Rechner --cols 40 --rows 10
VPK_calendar = --name calendar --title Kalender --cols 64 --rows 17
VPK_clock    = --name clock --title Uhr --cols 30 --rows 16
VPK_voice    = --name voice --title Sprachnotizen --cols 60 --rows 16
VPK_write    = --name write --title Schreiben --cols 60 --rows 15
VPK_view     = --name view --title Bildbetrachter --cols 42 --rows 7
VPK_paint    = --name paint --title Malen --cols 60 --rows 18
VPK_files    = --name files --title Dateien --cols 62 --rows 16
VPK_commands = --name commands --title Konsole --cols 62 --rows 13
VPK_web      = --name web --title "Violyx Browser" --cols 76 --rows 20
VPK_pong     = --name pong --title Pong --cols 64 --rows 18
VPK_invaders = --name invaders --title Invaders --cols 64 --rows 20
VPK_chomp    = --name chomp --title "Byte-Runner" --cols 42 --rows 20
VPK_mines    = --name mines --title Mines --cols 50 --rows 17
VPK_cc       = --name cc --title C-Compiler --cols 76 --rows 20
VPK_update   = --name update --title Aktualisieren --cols 68 --rows 20
SYSPROG = calc calendar clock voice write view paint files commands web pong invaders chomp mines cc update
build/sys/calc.elf: build/u/calc.o $(URT)
build/sys/calendar.elf: build/u/calendar.o $(URT)
build/sys/clock.elf: build/u/clock.o $(URT)
build/sys/voice.elf: build/u/voice.o $(URT)
build/sys/write.elf: build/u/write.o $(UDEC) $(URT)
build/sys/view.elf: build/u/viewer.o $(UDEC) $(URT)
build/sys/paint.elf: build/u/paint.o $(UDEC) $(URT)
build/sys/files.elf: build/u/files.o $(URT)
build/sys/commands.elf: build/u/commands.o $(UWEB) $(URT)
build/sys/web.elf: build/u/web/browser.o $(UWEB) $(URT)
build/sys/pong.elf: build/u/pong.o $(URT)
build/sys/invaders.elf: build/u/games_invaders.o $(URT)
build/sys/chomp.elf: build/u/games_chomp.o $(URT)
build/sys/mines.elf: build/u/games_mines.o $(URT)
# ---------- The C compiler (system/cc): front end, vbe, vas + the C library, built with gcc ------
# All of it is Violyx's own: the front end (system/cc/front) reads C, vbe optimizes and writes the
# assembly, vas assembles and links. The C library for the programs the compiler makes is built by
# the compiler itself (build/host/cc1 on this computer) into assembly and carried inside the
# compiler together with the headers.
CCDIR   = system/cc
CCHOST  = build/host/cc1
CCLIB   = string stdlib stdio ctype math misc builtins vx
CCFE    = lex pp parse gen fe
CCU     = -O2 -ffreestanding -fno-stack-protector -fpie -fno-asynchronous-unwind-tables -nostdinc -Isystem/cc/include -Isystem/cc/include-free -isystem $(shell gcc -print-file-name=include) -m64 -march=x86-64 -fno-tree-loop-distribute-patterns -DVIOLYX -DVX_LIBC -Isdk -I$(CCDIR) -I$(CCDIR)/lib -Ibuild/cc -std=gnu11 -w
# build.c: Violyx from its source code (cc FOLDER), with Mbed TLS for the signature (Boot-Cat's parts)
CCMB    = sha256 bignum bignum_core ecp ecp_curves ecdsa platform platform_util constant_time asn1parse asn1write
CCOBJ   = $(patsubst %,build/cc/f_%.o,$(CCFE)) build/cc/driver.o build/cc/build.o $(patsubst %,build/cc/mb_%.o,$(CCMB)) build/cc/icon.o build/cc/basic.o build/cc/ccbasic.o build/cc/vas.o $(patsubst %,build/cc/l_%.o,$(CCLIB)) build/cc/sdk.o build/cc/crt.o build/cc/fpu.o build/cc/vbe.o
CCHDR   = $(wildcard $(CCDIR)/include/*.h $(CCDIR)/include-cc/*.h $(CCDIR)/include-free/*.h) sdk/violyx.h sdk/chip.h
$(CCHOST): $(patsubst %,$(CCDIR)/front/%.c,$(CCFE) host) $(CCDIR)/front/fe.h $(CCDIR)/vbe.c
	@mkdir -p build/host
	gcc -O2 -std=gnu11 -w -o $@ $(patsubst %,$(CCDIR)/front/%.c,$(CCFE) host) $(CCDIR)/vbe.c
# the builder of Violyx on this computer, for tests: build/host/vxbuild -o /tmp/out .
build/host/vxbuild: $(patsubst %,$(CCDIR)/front/%.c,$(CCFE)) $(CCDIR)/front/fe.h $(CCDIR)/vbe.c $(CCDIR)/vas.c $(CCDIR)/vas.h $(CCDIR)/build.c $(CCDIR)/build_host.c $(CCDIR)/icon.c
	@mkdir -p build/host
	gcc -O2 -std=gnu11 -w -Iboot -I$(MB)/include -DMBEDTLS_CONFIG_FILE='"bc_mbed_config.h"' -I$(CCDIR) -o $@ $(patsubst %,$(CCDIR)/front/%.c,$(CCFE)) $(CCDIR)/vbe.c $(CCDIR)/vas.c $(CCDIR)/build.c $(CCDIR)/build_host.c $(CCDIR)/icon.c $(patsubst %,$(MB)/library/%.c,$(CCMB))
# the C library for programs, one assembly file per source (static names stay apart)
CCLS    = $(patsubst %,build/cc/lib/%.s,$(CCLIB) violyx)
build/cc/lib/violyx.s: sdk/violyx.c sdk/violyx.h $(CCHOST) $(CCHDR)
	@mkdir -p build/cc/lib
	$(CCHOST) -DVX_LIBC -I$(CCDIR)/include -I$(CCDIR)/include-cc -I$(CCDIR)/include-free -Isdk -I$(CCDIR)/lib -S -o $@ $<
build/cc/lib/%.s: $(CCDIR)/lib/%.c $(CCDIR)/lib/sys.h $(CCHOST) $(CCHDR)
	@mkdir -p build/cc/lib
	$(CCHOST) -DVX_LIBC -I$(CCDIR)/include -I$(CCDIR)/include-cc -I$(CCDIR)/include-free -Isdk -I$(CCDIR)/lib -S -o $@ $<
# Violyx-BASIC for cc spiel.bas: its runtime, and its network part (vxhttps with as much of Mbed TLS
# as vxh_request needs, cut out by the gc of vas; build.c makes the same in Violyx)
CCBI    = -DVX_LIBC -I$(CCDIR)/include -I$(CCDIR)/include-cc -I$(CCDIR)/include-free -Isdk -I$(CCDIR)/lib -Isdk/helpers
BASRTH  = sdk/examples/basic_rt.h $(wildcard sdk/helpers/*.h)
build/cc/basic_rt.s: $(BASRTH) $(CCHOST) $(CCHDR)
	@mkdir -p build/cc
	$(CCHOST) $(CCBI) -DBAS_HTTPS -S -o $@ $<
CCBN    = $(CCBI) -I$(MB)/include -Ikernel/mbed_port -Ibuild -DMBEDTLS_CONFIG_FILE='"violyx_tls_config.h"'
BNETS   = $(patsubst $(MB)/library/%.c,build/cc/net/%.s,$(sort $(wildcard $(MB)/library/*.c)))
build/cc/net/%.s: $(MB)/library/%.c kernel/mbed_port/violyx_tls_config.h $(CCHOST)
	@mkdir -p build/cc/net
	$(CCHOST) $(CCBN) -S -o $@ $<
build/cc/net/vxhttps.s: sdk/helpers/vxhttps.c sdk/helpers/vxhttps.h build/ca_der.h $(CCHOST)
	@mkdir -p build/cc/net
	$(CCHOST) $(CCBN) -S -o $@ $<
build/host/mkbasnet: tools/mkbasnet.c $(CCDIR)/vas.c $(CCDIR)/vas.h sdk/examples/basic_net.h
	@mkdir -p build/host
	gcc -O2 -std=gnu11 -w -I$(CCDIR) -o $@ tools/mkbasnet.c $(CCDIR)/vas.c
build/cc/net/vxogg.s: sdk/helpers/vxogg.c sdk/helpers/vxogg.h $(CCHOST)
	@mkdir -p build/cc/net
	$(CCHOST) $(CCBN) -S -o $@ $<
build/cc/basic_net.s: build/host/mkbasnet build/cc/net/vxhttps.s build/cc/net/vxogg.s $(BNETS)
	build/host/mkbasnet $@ build/cc/net/vxhttps.s build/cc/net/vxogg.s $(BNETS)
build/cc/ccdata.h: $(CCLS) $(CCDIR)/lib/crt_violyx.s $(CCDIR)/lib/fpu.s $(CCHDR) tools/mkccdata.py
	python3 tools/mkccdata.py $@ $(foreach h,$(wildcard $(CCDIR)/include/*.h $(CCDIR)/include-cc/*.h $(CCDIR)/include-free/*.h) sdk/violyx.h sdk/chip.h,/cc/include/$(notdir $(h))=$(h)) /cc/lib/crt.s=$(CCDIR)/lib/crt_violyx.s /cc/lib/fpu.s=$(CCDIR)/lib/fpu.s $(foreach f,$(CCLS),/cc/lib/$(notdir $(f))=$(f))
build/cc/f_%.o: $(CCDIR)/front/%.c $(CCDIR)/front/fe.h
	@mkdir -p build/cc
	$(CC) $(CCU) -c $< -o $@
build/cc/driver.o: $(CCDIR)/driver.c build/cc/ccdata.h $(CCDIR)/front/fe.h $(CCDIR)/vas.h $(CCDIR)/basic.h
	@mkdir -p build/cc
	$(CC) $(CCU) -c $< -o $@
build/cc/basic_rt.txt: build/cc/basic_rt.s tools/mkccdata.py
	python3 tools/mkccdata.py --strip $< $@
build/cc/basic_net.txt: build/cc/basic_net.s tools/mkccdata.py
	python3 tools/mkccdata.py --strip $< $@
build/cc/ccbasic.o: $(CCDIR)/ccbasic.s build/cc/basic_rt.txt build/cc/basic_net.txt
	@mkdir -p build/cc
	$(CC) -c $< -o $@
build/cc/basic.o: $(CCDIR)/basic.c $(CCDIR)/basic.h sdk/examples/basic_front.h
	@mkdir -p build/cc
	$(CC) $(CCU) -c $< -o $@
build/cc/build.o: $(CCDIR)/build.c $(CCDIR)/front/fe.h $(CCDIR)/vas.h kernel/cp437.h boot/bc_mbed_config.h
	@mkdir -p build/cc
	$(CC) $(CCU) -Iboot -I$(MB)/include -DMBEDTLS_CONFIG_FILE='"bc_mbed_config.h"' -c $< -o $@
build/cc/mb_%.o: $(MB)/library/%.c boot/bc_mbed_config.h
	@mkdir -p build/cc
	$(CC) $(CCU) -Iboot -I$(MB)/include -DMBEDTLS_CONFIG_FILE='"bc_mbed_config.h"' -c $< -o $@
build/cc/icon.o: $(CCDIR)/icon.c sdk/helpers/vximage.h sdk/helpers/vxinflate.h
	@mkdir -p build/cc
	$(CC) $(CCU) -c $< -o $@
# vbe, the backend of cc: the intermediate language of the front end in, assembly out
build/cc/vbe.o: $(CCDIR)/vbe.c
	@mkdir -p build/cc
	$(CC) $(CCU) -c $< -o $@
build/cc/vas.o: $(CCDIR)/vas.c $(CCDIR)/vas.h
	@mkdir -p build/cc
	$(CC) $(CCU) -c $< -o $@
build/cc/l_%.o: $(CCDIR)/lib/%.c $(CCDIR)/lib/sys.h
	@mkdir -p build/cc
	$(CC) $(CCU) -c $< -o $@
build/cc/sdk.o: sdk/violyx.c sdk/violyx.h
	@mkdir -p build/cc
	$(CC) $(CCU) -c $< -o $@
build/cc/%.o: $(CCDIR)/lib/%.s
	@mkdir -p build/cc
	$(CC) -c $< -o $@
build/cc/crt.o: $(CCDIR)/lib/crt_violyx.s
	@mkdir -p build/cc
	$(CC) -c $< -o $@
build/sys/cc.elf: $(CCOBJ)
	@mkdir -p build/sys
	$(ULD) -o $@ $(CCOBJ)
build/sys/%.elf: sdk/link.ld
	@mkdir -p build/sys
	$(ULD) -o $@ $(filter %.o,$^) $(filter %.a,$^)
build/sys/%.vpk: build/sys/%.elf sdk/mkvpk.py kernel/version.h
	python3 sdk/mkvpk.py $< $@ $(VPK_$*) --author Merecete --version $(shell sed -n 's/.*"\(.*\)".*/\1/p' kernel/version.h)
build/apps.h build/apps.s &: build/apps/sdk.stamp $(patsubst %,build/sys/%.vpk,$(SYSPROG)) tools/mkapps.py
	python3 tools/mkapps.py build/apps.h build/apps.s basic=build/apps/basic.vpk snake=build/apps/snake.vpk bricks=build/apps/bricks.vpk novastrike=build/apps/novastrike.vpk xzn=build/apps/xzn.vpk $(foreach p,$(SYSPROG),$(p)=build/sys/$(p).vpk)
build/prog.o: build/apps.h
build/apps_bin.o: build/apps.s
	$(CC) -c $< -o $@
# two fixed tables from the Unicode data of Python, kept in the source: make tables renews them
tables:
	python3 tools/mkcp437.py kernel/cp437.h
	python3 tools/mkupcase.py kernel/upcase.h
.PHONY: tables
build/fat.o: kernel/cp437.h kernel/fat.h kernel/viofs.h
build/iso9660.o: kernel/cp437.h kernel/iso9660.h kernel/viofs.h
build/cdda.o: kernel/cp437.h kernel/cdda.h kernel/viofs.h
# the licence texts, shown under System > About Violyx > L
LICFILES = LICENSE THIRD-PARTY-NOTICES.txt third_party/lwip/COPYING third_party/mbedtls/LICENSE third_party/cacert/LICENSE-certifi.txt third_party/rge/LICENSE third_party/vorbis/COPYING third_party/libwebp/COPYING third_party/libwebp/PATENTS
build/licdata.h: $(LICFILES) tools/mkccdata.py
	@mkdir -p build
	python3 tools/mkccdata.py $@ --name=lic 'Violyx: BSD-3-Clause=LICENSE' 'Third-party components=THIRD-PARTY-NOTICES.txt' 'lwIP=third_party/lwip/COPYING' 'Mbed TLS=third_party/mbedtls/LICENSE' 'Root certificates (certifi)=third_party/cacert/LICENSE-certifi.txt' 'Realtek driver (OpenBSD rge)=third_party/rge/LICENSE' 'libvorbis=third_party/vorbis/COPYING' 'libwebp=third_party/libwebp/COPYING' 'libwebp: patent grant=third_party/libwebp/PATENTS'
build/ui.o: build/licdata.h
build/drives.o: kernel/iso9660.h
build/exfat.o: kernel/cp437.h kernel/exfat.h kernel/viofs.h
build/format.o: kernel/cp437.h kernel/upcase.h kernel/format.h kernel/viofs.h
build/drives.o: kernel/fat.h kernel/exfat.h kernel/format.h kernel/viofs.h
build/clock.o: kernel/clockface.h kernel/sintab.h
build/%.o: kernel/%.c $(wildcard kernel/*.h)
	@mkdir -p build
	$(CC) $(CFLAGS) -Ibuild $(INC) -c $< -o $@
build/mb/%.o: $(MB)/library/%.c kernel/mbed_port/violyx_tls_config.h
	@mkdir -p build/mb
	$(CC) $(CFLAGS) -w $(INC) -c $< -o $@
build/lw/%.o: $(LW)/%.c kernel/lwip_port/lwipopts.h
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -w $(INC) -c $< -o $@
# the parts in assembly (AT&T syntax, which vas in Violyx reads as well)
build/entry.o: kernel/entry.s
	@mkdir -p build
	$(CC) -c $< -o $@
build/bootcat.o: kernel/bootcat.s build/boot/BOOTX64.EFI
	@mkdir -p build
	$(CC) -c $< -o $@
build/intro.o: kernel/intro.s system/sounds/intro.raw
	@mkdir -p build
	$(CC) -c $< -o $@
build/kernel.elf: $(OBJ) kernel/link.ld
	ld -m elf_x86_64 -nostdlib -static -z max-page-size=0x1000 -T kernel/link.ld -o $@ $(OBJ)
# KEY=/safe/place/violyx-update.key signs the kernel (72 bytes at its end) and builds Boot-Cat so
# that it checks the signature before it starts a kernel. Without KEY (your own build) the kernel
# stays unsigned and Boot-Cat starts it as before. Changing between the two rebuilds both.
build/keymode: FORCE
	@mkdir -p build
	@echo "$(if $(KEY),signed,unsigned)" | cmp -s - $@ || echo "$(if $(KEY),signed,unsigned)" > $@
FORCE:
build/violyx.elf: build/kernel.elf build/keymode tools/vupsign.py
	$(if $(KEY),python3 tools/vupsign.py kernel $(KEY) build/kernel.elf $@,cp build/kernel.elf $@)
# Boot-Cat, the boot loader of Violyx (UEFI, see boot/README.md)
BCC = clang -target x86_64-unknown-windows -ffreestanding -fno-stack-protector -fshort-wchar \
      -mno-red-zone -mgeneral-regs-only -mno-stack-arg-probe -O2 -Wall -Wno-unused-function -Ibuild -Iboot
# with KEY: Mbed TLS (SHA-256, ECDSA P-256) for the signature check of the kernel
BCMB    = sha256 bignum bignum_core ecp ecp_curves ecdsa platform platform_util constant_time asn1parse asn1write
BCMBOBJ = $(patsubst %,build/boot/mb/%.o,$(BCMB))
BCMBF   = -U_WIN32 -U_WIN64 -U_MSC_VER -nostdinc -isystem $(shell clang -print-resource-dir)/include -Ikernel/libc -I$(MB)/include -DMBEDTLS_CONFIG_FILE='"bc_mbed_config.h"' -w
build/boot/mb/%.o: $(MB)/library/%.c boot/bc_mbed_config.h
	@mkdir -p build/boot/mb
	$(BCC) $(BCMBF) -c $< -o $@
build/boot/BOOTX64.EFI: boot/bootcat.c boot/efi.h kernel/vxboot.h kernel/viofs.c kernel/viofs.h build/font.h build/keymode system/update_key.h boot/bc_mbed_config.h $(if $(KEY),$(BCMBOBJ))
	@mkdir -p build/boot
	$(BCC) $(if $(KEY),-DBC_SIGNED -Isystem $(BCMBF:-w=)) -c boot/bootcat.c -o build/boot/bootcat.o
	$(BCC) -c kernel/viofs.c -o build/boot/viofs.o
	lld-link -subsystem:efi_application -entry:efi_main -nodefaultlib -out:$@ build/boot/bootcat.o build/boot/viofs.o $(if $(KEY),$(BCMBOBJ))
build/boot/efi.img: build/boot/BOOTX64.EFI tools/mkefiimg.py
	python3 tools/mkefiimg.py $< $@
build/base.img: build/violyx.elf build/boot/BOOTX64.EFI tools/mkimage.py
	python3 tools/mkimage.py build/violyx.elf build/boot/BOOTX64.EFI $@
build/install.bin: build/base.img tools/mksparse.py
	python3 tools/mksparse.py $< $@
build/violyx.img: build/violyx.elf build/install.bin build/boot/BOOTX64.EFI tools/mkimage.py
	python3 tools/mkimage.py build/violyx.elf build/boot/BOOTX64.EFI $@ build/install.bin
build/violyx.iso: build/violyx.elf build/install.bin build/boot/efi.img tools/mkiso.py
	python3 tools/mkiso.py build/violyx.elf build/boot/efi.img build/boot/BOOTX64.EFI $@ build/install.bin
build/violyx.vdi: build/violyx.img tools/mkvdi.py
	python3 tools/mkvdi.py $< $@
OVMF ?= /usr/share/OVMF/OVMF_CODE_4M.fd
run: all
	$(QEMU) -drive if=pflash,format=raw,readonly=on,file=$(OVMF) -drive file=build/violyx.img,format=raw -m 512
clean:
	rm -rf build
.PHONY: all run clean

# An update for merecete.org/violyx/update/ and as file for computers without internet:
#   make update KEY=/safe/place/violyx-update.key NOTES=release-notes-X.txt
update: build/violyx.elf build/install.bin
	@test -n "$(KEY)" || (echo "KEY=... (the secret update key) is missing"; false)
	python3 tools/vupsign.py pack $(KEY) build/update $(NOTES)
.PHONY: update
