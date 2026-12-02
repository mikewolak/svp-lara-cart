# Makefile -- SVP Lara cartridge.  Project svp-lara-cart, Mike Wolak, EPROM Foundry Inc.
# SPDX-License-Identifier: GPL-3.0-only
#   make            gen/svp-lara.bin from cart/ and the committed figure data data/, and the host tools in gen/
#   make verify     rebuilds gen/svp-lara.bin and compares it with the committed release rom/svp-lara.bin (SHA-1)
#   make check      verify, then ssp16sim frames 1-64 and 65520-65535 against the reference model (gen/check.log)
#   make extract LARA_PHD=FILE
#                   regenerates the figure data from a Tomb Raider (1996) PC level file (LEVEL1.PHD) into
#                   gen/extract/ and compares it with data/ byte for byte
#   make wrap       gen/svp-lara-fff0.bin: the 68000's frame counter starts at 0xFFF0 (wrap test of the counter)
#   make shots      Genesis Plus GX through lrshot: 37 captures against the reference model (gen/shots.log)
#   make clean      removes gen/
VERSION   = 1.0.0
# External tools (README section 9): the SSP1601 assembler, the m68k-elf cross compiler prefix, the Genesis Plus GX
# libretro core (make shots only).  SSP16AS defaults to ../ssp16as/ssp16as when that file exists (a clone of
# github.com/mikewolak/ssp16as next to this repository, built with make), otherwise to ssp16as on the PATH.
SSP16AS  ?= $(firstword $(wildcard ../ssp16as/ssp16as) ssp16as)
M68K     ?= m68k-elf-
CORE     ?= genesis_plus_gx_libretro.dylib
LARA_PHD ?=
M68KFLAGS = -m68000 -O2 -ffreestanding -fno-builtin -nostdlib -Wall -Wextra -std=c99
CC        = cc
CFLAGS    = -std=c99 -O2 -Wall -Wextra -pedantic -DPROG_VERSION='"$(VERSION)"'
# mkmesh: IEEE double operations rounded one by one, no fused multiply-add
MKMESH_CFLAGS = $(CFLAGS) -ffp-contract=off
B         = gen
T         = tools
DATA      = data
ROM       = rom/svp-lara.bin

# make shots: emulator frames captured (lrshot) out of SHOT_RUN
SHOT_FRAMES = $(shell seq 121 4 265)
SHOT_RUN    = 266

TOOLS = $(B)/mkmesh $(B)/mkrom $(B)/meshref $(B)/fbcmp $(B)/ssp16sim $(B)/lrshot

all: $(B)/svp-lara.bin $(TOOLS)

$(B)/mkmesh: $(T)/mkmesh.c $(T)/phd.c $(T)/phd.h $(T)/polyfill.c $(T)/polyfill.h $(T)/cli.c $(T)/cli.h
	@mkdir -p $(B)
	$(CC) $(MKMESH_CFLAGS) -o $@ $(T)/mkmesh.c $(T)/phd.c $(T)/polyfill.c $(T)/cli.c -lm
$(B)/meshref: $(T)/meshref.c $(T)/model.c $(T)/model.h $(T)/cli.c $(T)/cli.h
	@mkdir -p $(B)
	$(CC) $(CFLAGS) -o $@ $(T)/meshref.c $(T)/model.c $(T)/cli.c
$(B)/fbcmp: $(T)/fbcmp.c $(T)/model.c $(T)/model.h $(T)/cli.c $(T)/cli.h
	@mkdir -p $(B)
	$(CC) $(CFLAGS) -o $@ $(T)/fbcmp.c $(T)/model.c $(T)/cli.c
$(B)/mkrom: $(T)/mkrom.c $(T)/cli.c $(T)/cli.h
	@mkdir -p $(B)
	$(CC) $(CFLAGS) -o $@ $(T)/mkrom.c $(T)/cli.c
$(B)/ssp16sim: $(T)/ssp16sim.c $(T)/cli.c $(T)/cli.h
	@mkdir -p $(B)
	$(CC) $(CFLAGS) -o $@ $(T)/ssp16sim.c $(T)/cli.c
$(B)/lrshot: $(T)/lrshot.c $(T)/cli.c $(T)/cli.h $(T)/include/libretro.h
	@mkdir -p $(B)
	$(CC) $(CFLAGS) -I$(T)/include -o $@ $(T)/lrshot.c $(T)/cli.c

# 68000 program: crt0.s (vectors, header), main.c (palette 0 from data/palette.h)
$(B)/crt0.o: cart/crt0.s
	@mkdir -p $(B)
	$(M68K)gcc -m68000 -c -x assembler-with-cpp -DHDR_SERIAL='"MK-1229 "' -o $@ cart/crt0.s
$(B)/main.o: cart/main.c $(DATA)/palette.h
	@mkdir -p $(B)
	$(M68K)gcc $(M68KFLAGS) -I$(DATA) -c -o $@ cart/main.c
$(B)/m68k.bin: $(B)/crt0.o $(B)/main.o cart/cart.ld
	$(M68K)gcc -m68000 -nostdlib -T cart/cart.ld -o $(B)/m68k.elf $(B)/crt0.o $(B)/main.o -lgcc
	$(M68K)objcopy -O binary $(B)/m68k.elf $@
# SSP program (cart/mesh.s, data/tables.inc) assembled over the 68000 binary, then padded and checksummed
$(B)/cart.raw: $(B)/m68k.bin cart/mesh.s $(DATA)/tables.inc
	$(SSP16AS) asm -I $(DATA) -b $(B)/m68k.bin -l $(B)/mesh.lst -o $@ cart/mesh.s
$(B)/svp-lara.bin: $(B)/cart.raw $(B)/mkrom
	$(B)/mkrom $(B)/cart.raw $@

verify: $(B)/svp-lara.bin
	@set -e; a=$$(shasum -a 1 $(B)/svp-lara.bin | cut -d' ' -f1); r=$$(cut -d' ' -f1 rom/SHA1SUMS); \
	echo "$(B)/svp-lara.bin: SHA-1 $$a"; echo "$(ROM): SHA-1 $$r (rom/SHA1SUMS)"; \
	cmp $(B)/svp-lara.bin $(ROM) && [ "$$a" = "$$r" ] && echo "verify: the rebuilt image equals the release image"

$(B)/wrap/svp-lara-fff0.bin: $(B)/crt0.o cart/main.c cart/cart.ld cart/mesh.s $(DATA)/palette.h $(DATA)/tables.inc $(B)/mkrom
	@mkdir -p $(B)/wrap
	$(M68K)gcc $(M68KFLAGS) -DSVP_K_START=0xFFF0u -I$(DATA) -c -o $(B)/wrap/main.o cart/main.c
	$(M68K)gcc -m68000 -nostdlib -T cart/cart.ld -o $(B)/wrap/m68k.elf $(B)/crt0.o $(B)/wrap/main.o -lgcc
	$(M68K)objcopy -O binary $(B)/wrap/m68k.elf $(B)/wrap/m68k.bin
	$(SSP16AS) asm -I $(DATA) -b $(B)/wrap/m68k.bin -o $(B)/wrap/cart.raw cart/mesh.s
	$(B)/mkrom $(B)/wrap/cart.raw $@
wrap: $(B)/wrap/svp-lara-fff0.bin
	cp $< $(B)/svp-lara-fff0.bin

$(B)/ref.bin: $(B)/meshref $(DATA)/tables.inc
	$(B)/meshref -q -n 65 -o $@ $(DATA)/tables.inc
$(B)/refwrap.bin: $(B)/meshref $(DATA)/tables.inc
	$(B)/meshref -q -f 65520 -n 16 -o $@ $(DATA)/tables.inc
$(B)/ref704.bin: $(B)/meshref $(DATA)/tables.inc
	$(B)/meshref -q -n 704 -o $@ $(DATA)/tables.inc

check: verify $(TOOLS) $(B)/ref.bin $(B)/refwrap.bin
	@set -e; log=$(B)/check.log; : > $$log; \
	for k in $$(seq 1 64); do \
	  $(B)/ssp16sim -o $(B)/sim.dram $(B)/svp-lara.bin $$k | tee -a $$log; \
	  $(B)/fbcmp $(B)/ref.bin $$k $(B)/sim.dram | tee -a $$log; \
	done; \
	for k in $$(seq 65520 65535); do \
	  $(B)/ssp16sim -o $(B)/sim.dram $(B)/svp-lara.bin $$k | tee -a $$log; \
	  $(B)/fbcmp -f 65520 $(B)/refwrap.bin $$k $(B)/sim.dram | tee -a $$log; \
	done; \
	awk '/^command [0-9]+:/ { k = $$2 + 0; if (k > 64) next; n++; c = $$3; s += c; if (n == 1 || c < lo) lo = c; \
	                          if (c > hi) hi = c; y = $$10; ys += y; if (y > yh) yh = y } \
	     / 0 of 49152 pixels differ, other buffer zero/ { eq++ } /^frame [0-9]+:/ { nf++ } \
	     END { printf "frames 1-64: instructions min %d max %d mean %.0f; cycles mean %.0f max %d, %.2f ms at 26.85 MIPS\n", \
	                  lo, hi, s / n, ys / n, yh, yh / 26850.0; \
	           printf "bit-exact: %d of %d frames (1-64, 65520-65535)\n", eq, nf; if (eq != nf) exit 1 }' $$log | tee -a $$log

extract: $(B)/mkmesh
	@test -n "$(LARA_PHD)" || { echo "make extract: LARA_PHD=FILE (Tomb Raider PC DATA/LEVEL1.PHD) required" >&2; exit 1; }
	@mkdir -p $(B)/extract
	@echo "$(LARA_PHD): SHA-1 $$(shasum -a 1 "$(LARA_PHD)" | cut -d' ' -f1) (README section 7.1: 80615675d774f027f97f5248fda25671e652294f)"
	$(B)/mkmesh -o $(B)/extract "$(LARA_PHD)"
	cmp $(B)/extract/tables.inc $(DATA)/tables.inc
	cmp $(B)/extract/palette.h $(DATA)/palette.h
	@echo "extract: gen/extract/tables.inc and gen/extract/palette.h equal data/ byte for byte"

shots: $(B)/svp-lara.bin $(B)/lrshot $(B)/fbcmp $(B)/ref704.bin
	@set -e; log=$(B)/shots.log; s=$(B)/shots; mkdir -p $$s; : > $$log; \
	$(B)/lrshot $(CORE) $(B)/svp-lara.bin $(SHOT_RUN) $$s/gpgx $(SHOT_FRAMES) | tee -a $$log; \
	for f in $(SHOT_FRAMES); do n=$$(printf '%04d' $$f); \
	  sips -s format png $$s/gpgx_$$n.ppm --out $$s/gpgx_$$n.png >/dev/null 2>&1 || true; done; \
	$(B)/fbcmp -g -p $(DATA)/palette.h $(B)/ref704.bin $$(for f in $(SHOT_FRAMES); do printf '%s/gpgx_%04d ' $$s $$f; done) \
	  | tee -a $$log

clean:
	rm -rf $(B)

.PHONY: all verify wrap check extract shots clean
