# Builds a program: make APP=examples/snake NAME=snake TITLE=Snake  (Linux or WSL with gcc, binutils, python3)
APP ?= examples/hello
NAME ?= $(notdir $(APP))
TITLE ?=
OUT ?= build
BASE = -O2 -ffreestanding -fstack-protector-strong -mstack-protector-guard=global -fpie -fno-asynchronous-unwind-tables -nostdinc -isystem $(shell gcc -print-file-name=include) -m64 -march=x86-64 -I. -fno-tree-loop-distribute-patterns
CFLAGS = $(BASE) $(EXTRA) -I$(dir $(APP))lib -Ihelpers/inc
# LIBSRC: more C files (a library) built with LIBFLAGS and linked in, LIBOBJ their objects
LIBSRC ?=
# the more C files the source names itself (#pragma vpk source "lib/x.c", as for cc in Violyx)
PSRC := $(addprefix $(dir $(APP)),$(shell sed -n 's/^[ \t]*\#[ \t]*pragma[ \t][ \t]*vpk[ \t][ \t]*source[ \t]//p' $(APP).c 2>/dev/null | tr -d '"'))
override LIBSRC += $(PSRC)
LIBOBJ = $(foreach f,$(LIBSRC),$(OUT)/lib-$(NAME)/$(notdir $(f:.c=.o)))
.DEFAULT_GOAL := $(OUT)/$(NAME).vpk
# HTTPS=1: helpers/vxhttps.c with Mbed TLS and the root certificates (see helpers/vxhttps.h)
MB = ../third_party/mbedtls
MBSRC = $(wildcard $(MB)/library/*.c)
MBINC = -U__linux__ -U__unix__ -U__unix -Ulinux -Uunix -I../kernel/libc -I$(MB)/include -I../kernel/mbed_port -DMBEDTLS_CONFIG_FILE='"violyx_tls_config.h"'
ifeq ($(HTTPS),1)
override LIBSRC += helpers/vxhttps.c
override LIBFLAGS += $(MBINC) -I$(OUT)
LIBA = $(OUT)/mbed/libmbed.a
LIBDEP = $(LIBA) $(OUT)/ca_der.h
endif
$(OUT)/mbed/libmbed.a: $(MBSRC) ../kernel/mbed_port/violyx_tls_config.h
	@mkdir -p $(OUT)/mbed
	$(foreach f,$(MBSRC),gcc $(BASE) -w $(MBINC) -c $(f) -o $(OUT)/mbed/$(notdir $(f:.c=.o)) &&) true
	rm -f $@
	ar rcs $@ $(OUT)/mbed/*.o
CACERTS ?= ../third_party/cacert/cacert.pem
$(OUT)/ca_der.h: ../tools/mkca.py $(CACERTS)
	@mkdir -p $(OUT)
	python3 ../tools/mkca.py $@ $(CACERTS)
$(OUT)/$(NAME).vpk: $(APP).c $(wildcard examples/*.h $(dir $(APP))*.h) violyx.c violyx.h link.ld mkvpk.py $(LIBSRC) $(LIBDEP)
	@mkdir -p $(OUT) $(if $(LIBSRC),$(OUT)/lib-$(NAME))
	gcc $(CFLAGS) -c $(APP).c -o $(OUT)/$(NAME).o
	gcc $(CFLAGS) -c violyx.c -o $(OUT)/violyx.o
	$(foreach f,$(LIBSRC),gcc $(CFLAGS) $(LIBFLAGS) -I$(dir $(f)) -c $(f) -o $(OUT)/lib-$(NAME)/$(notdir $(f:.c=.o)) &&) true
	ld -m elf_x86_64 -static -nostdlib --no-relax -z max-page-size=0x1000 -z noexecstack -T link.ld -o $(OUT)/$(NAME).elf $(OUT)/$(NAME).o $(OUT)/violyx.o $(LIBOBJ) $(LIBA)
	python3 mkvpk.py $(OUT)/$(NAME).elf $@ --name $(NAME) --src $(APP).c $(if $(TITLE),--title "$(TITLE)") $(VPKFLAGS)

# The Vorbis encoder of Xiph.org for XZN's OGG rips (decoding stays with stb_vorbis)
VB = ../third_party/vorbis/lib
VORBIS = helpers/vxogg.c ../third_party/ogg/src/bitwise.c ../third_party/ogg/src/framing.c $(addprefix $(VB)/,analysis.c bitrate.c block.c codebook.c envelope.c floor0.c floor1.c info.c lpc.c lsp.c mapping0.c mdct.c psy.c registry.c res0.c sharedbook.c smallft.c vorbisenc.c window.c synthesis.c)
# Builds all examples into build/
apps:
	$(MAKE) APP=examples/basic NAME=basic TITLE=BASIC EXTRA='-Ihelpers/inc' VPKFLAGS='--cols 70 --rows 20 --author Merecete --icon "┌────┐|│ 10 │|└────┘" --icon-png icons/basic.png'
	$(MAKE) APP=examples/hello NAME=hello TITLE=Hello VPKFLAGS='--cols 60 --rows 12 --author Merecete --icon "      | Hi!  |      " --icon-png icons/hello.png'
	$(MAKE) APP=examples/snake NAME=snake TITLE=Snake VPKFLAGS='--cols 60 --rows 19 --version 1.1 --author Merecete --icon " ~~~~ |  ~~@ |      " --icon-png icons/snake.png'
	$(MAKE) APP=examples/bricks NAME=bricks TITLE=Bricks VPKFLAGS='--cols 60 --rows 19 --version 1.1 --author Merecete --icon "##  ##|  ##  |  O   " --icon-png icons/bricks.png'
	$(MAKE) APP=examples/novastrike NAME=novastrike TITLE=Laser-Defence VPKFLAGS='--cols 60 --rows 19 --author Merecete --icon "  V   |  :   | /A\\ " --icon-png icons/novastrike.png'
	$(MAKE) APP=examples/gemfall NAME=gemfall TITLE=Gemfall VPKFLAGS='--cols 60 --rows 19 --author Merecete --icon " <> o |  # <>| o## # " --icon-png icons/gemfall.png'
	$(MAKE) APP=examples/vioisland NAME=vioisland TITLE=Vio-Island EXTRA='-Ihelpers/inc' VPKFLAGS='--cols 76 --rows 20 --author Merecete --icon " \\|/  |  |~~~|~~|~~~" --icon-png icons/vioisland.png'
	$(MAKE) APP=examples/fetch NAME=fetch TITLE=Fetch VPKFLAGS='--cols 70 --rows 18 --author Merecete --icon " .--. |( () )| '"'"'--'"'"' " --icon-png icons/fetch.png'
	$(MAKE) APP=helpers/vxdec NAME=vxdec TITLE=vxdec EXTRA='-Ihelpers/inc -I../third_party/stb'
	$(MAKE) APP=examples/xzn NAME=xzn TITLE=XZN HTTPS=1 EXTRA='-Ihelpers/inc -Ihelpers -I../third_party/stb -I../third_party/minimp3 -I../third_party/dr_flac -I../third_party/ogg/include -I../third_party/vorbis/include' LIBSRC='$(VORBIS)' LIBFLAGS='-w -I../third_party/vorbis/lib -include helpers/vxogg.h' VPKFLAGS='--cols 76 --rows 20 --author Merecete --version 1.4 --icon "\\\\/ ~~ |/\\\\ ~~~|  ~~  " --icon-png icons/xzn.png'
	$(MAKE) APP=examples/vioaudio NAME=vioaudio TITLE=Vio-Audio EXTRA='-Ihelpers/inc -I../third_party/stb -I../third_party/minimp3 -I../third_party/dr_flac -I../third_party/ogg/include -I../third_party/vorbis/include' LIBSRC='$(VORBIS)' LIBFLAGS='-w -I../third_party/vorbis/lib -include helpers/vxogg.h' VPKFLAGS='--cols 76 --rows 20 --author Merecete --icon " ▐▀▀▀▌| ▐   ▌|██ ██▌" --icon-png icons/vioaudio.png'
