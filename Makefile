# gem4xe -- GEM for the Atari 8-bit (VBXE + Rapidus + U1MB)
#
#   make            build/hello.xex and the bootable test disk
#   make test-emu   Phase 0 hardware gate (VBXE / Rapidus / MEMAC / CPU switch)
#   make test-m1    Milestone 1: Calypsi C running on the 65C816
#   make test-m6    the far code really is in, and running from, bank $01
#   make test-m7    evnt_* and form_do under host-driven input
#   make test-m8    the window manager: rectangle lists, moves, WM_REDRAW
#   make test-m9    menus: the bar, drop-downs, MN_SELECTED under host input
#   make test-m10   native-mode interrupts: the ROM shadow, VBI, timer, keys,
#                   a trak-ball counted in the handler, and the way back to DOS
#   make test-m11   the application ABI: a separately linked program loaded,
#                   relocated and run, calling GEM through COP
#   make test-m26   one binary, two screens: GEM.COM with a VBXE, without
#                   one, and in safe mode from GEM4XE.CFG
#   make check-cc   the compiler bugs we work around, in the vendor's simulator
#   make bench      GEMBench's tests on this machine, in milliseconds (docs/bench.md)
#   make test       all of them
#   make emu-stop   kill leftover emulators (never use pkill -f: it kills the shell)

# Calypsi 5.19 or later: the workarounds for what 5.19 fixed are gone
# (tools/ccbug/README.md), so a 5.18 is refused below.  Exported, with
# the 6502's (tools/bsp6502/rules.mk), so every tool make starts uses
# the same compilers.
CALYPSI  ?= $(HOME)/dev/toolchains/calypsi-65816-5.19
export CALYPSI
EMUTOS   ?= $(HOME)/dev/emutos
# The compiler, through tools/ccdep.sh, which records what each object
# really depends on into build/*.d and is included below.  The hand-written
# header lists on the rules stay: they are what makes the first build after
# a clean correct.  See the top of that script for what a missing one cost.
CC65816   = $(CALYPSI)/bin/cc65816
export CC65816
ifneq ($(filter 5.18%,$(lastword $(shell $(CC65816) --version 2>/dev/null))),)
$(error $(CC65816) is Calypsi 5.18: gem4xe needs 5.19 or later (docs/developing.md))
endif
CC        = tools/ccdep.sh
AS        = $(CALYPSI)/bin/as65816
LD        = $(CALYPSI)/bin/ln65816
LIB       = clib-lc-sd.a

# Large code puts every C function in `farcode`, which src/gem4xe.scm places
# in banks $01 upwards -- one linker memory per bank, filled in order, so no
# function straddles a bank -- and src/farload.s copies up as DOS loads the
# file.  Data stays small -- globals and constants are addressed through the
# data bank register, so they have to remain in bank $00 (see the linker
# script).
CFLAGS    = --code-model=large --data-model=small -O2 -I src
# --override lets src/sys/div16.o replace the library's _Div16/_Mod16, which
# leave the wrong flags for the compiler's own `beq` (see that file).
LDFLAGS   = --rtattr exit=simplified --override _Div16 --override _Mod16

# What the compiler said each object opened, last time it was compiled.
# The FIRST target make sees is its default goal, and an included file's
# targets count -- so once build/*.d exist, the first of them (build/abi.o
# and its header list) became the goal of a bare `make`, which then built
# one object and stopped, silently and successfully.  `all` is named here
# rather than moving the include, so the answer does not depend on where
# in this file the include happens to sit.
.DEFAULT_GOAL := all
-include $(wildcard build/*.d)

SRC_DOS  ?= $(shell python3 -c "import tomllib;print(tomllib.load(open('fixtures.toml','rb'))['dos']['sd_dos2'])" 2>/dev/null)
# A double-density DOS 2 disk, [dos].dd_dos2: 720 x 256 is where the DOS 2
# product disk lives, because 707 sectors of 253 bytes hold GEM, the desktop,
# the DOS's own shell and applications besides -- and because that DOS runs
# AUTORUN.SYS, which is how the disk comes up in the desktop.
SRC_DD   ?= $(shell python3 -c "import tomllib;print(tomllib.load(open('fixtures.toml','rb'))['dos']['dd_dos2'])" 2>/dev/null)
SRC_MYDOS ?= $(shell python3 -c "import tomllib;print(tomllib.load(open('fixtures.toml','rb'))['dos']['mydos'])" 2>/dev/null)
# SpartaDOS 3.2 boot disk and the SpartaDOS X cartridge, [spartados] in
# fixtures.toml -- the SpartaGEM gate (docs/phase13.md) boots the one and
# then the other, with the same program.
SRC_SP32 ?= $(shell python3 -c "import tomllib;print(tomllib.load(open('fixtures.toml','rb'))['spartados']['disk_32'])" 2>/dev/null)
SRC_SDX  ?= $(shell python3 -c "import tomllib;print(tomllib.load(open('fixtures.toml','rb'))['spartados']['sdx_cart'])" 2>/dev/null)
# An Ultimate 1MB flash image carrying SpartaDOS X (test-m14u, test-m15u):
# needs the patched emulator's --u1mbrom (tools/altirra/), ALTIRRASDL=...
SRC_U1MB ?= $(shell python3 -c "import tomllib;print(tomllib.load(open('fixtures.toml','rb'))['u1mb']['flash'])" 2>/dev/null)

HELLO_OBJS = build/crt_atari.o build/farload.o build/div16.o build/clib.o build/hello.o
M2_OBJS    = build/crt_atari.o build/farload.o build/div16.o build/clib.o build/m2_vbxe.o build/vbxe.o
# The context switch on its own: farmem for the parked extents, app_run
# out of abi.s for the way a context enters its program, and the runner's
# own stubs for the engine that is deliberately not linked.
M27_OBJS   = build/crt_atari.o build/farload.o build/div16.o build/clib.o build/m27_ctx.o \
             build/ctx.o build/ctxs.o build/farmem.o build/blkmove.o build/hiprobe.o build/abis.o build/seis.o
# The ANTIC surface milestone: no VBXE object at all, which is the point
M24_OBJS   = build/crt_atari.o build/farload.o build/div16.o build/clib.o build/m24_antic.o build/antic.o build/anpack.o build/font8x8.o
# The VDI on the ANTIC device: the same vdi.c, compiled for the other
# side of the seam and linked against dev_antic.o.
M25_OBJS   = build/crt_atari.o build/farload.o build/div16.o build/muldiv.o build/clib.o build/m25_antic_vdi.o \
             build/vdi.o build/dev_antic.o build/dev_print.o build/emit.o build/antic.o build/anpack.o build/pointer.o \
             build/font8x8.o build/font6x6.o build/fillpat.o build/sintbl.o build/font.o \
             build/farmem.o build/blkmove.o build/hiprobe.o build/irq.o build/irqs.o build/seis.o build/rapidus.o \
             build/cio.o build/cios.o build/dos.o build/m25_stub.o \
             build/graf.o build/objc.o build/grlib.o build/event.o \
             build/proc.o build/appl.o build/ctx.o build/ctxs.o \
             build/wind.o build/ctrl.o build/menu.o build/form.o \
             build/alert.o build/gemdata.o build/lang.o build/lang_rsc.o \
             build/rsrc.o build/apppool.o
# The VDI on the PRINTER: the same vdi.c again, on the third device --
# a page in far memory rather than a screen -- plus the emitters, which
# are the only reason this milestone needs CIO.  No AES: nothing draws an
# object tree onto paper here, so the stub answers for the call gate.
M30_OBJS   = build/crt_atari.o build/farload.o build/div16.o build/muldiv.o build/clib.o build/m30_print.o \
             build/vdi.o build/dev_print.o build/emit.o build/pointer.o \
             build/font8x8.o build/fillpat.o build/sintbl.o build/font.o \
             build/farmem.o build/blkmove.o build/hiprobe.o build/irq.o build/irqs.o build/seis.o build/rapidus.o \
             build/cio.o build/cios.o build/dos.o build/m25_stub.o \
             build/graf.o build/objc.o build/grlib.o build/event.o \
             build/proc.o build/appl.o build/ctx.o build/ctxs.o \
             build/wind.o build/ctrl.o build/menu.o build/form.o \
             build/alert.o build/gemdata.o build/lang.o build/lang_rsc.o \
             build/rsrc.o build/apppool.o
M3_OBJS    = build/crt_atari.o build/farload.o build/div16.o build/muldiv.o build/nibs.o build/g4z.o build/blkmove.o build/clib.o build/m3_vdi.o build/vdi.o build/dev_vbxe.o build/pointer.o build/dev_print.o build/emit.o build/objc.o build/graf.o build/event.o build/proc.o build/appl.o build/ctx.o build/ctxs.o build/grlib.o build/form.o build/alert.o build/wind.o build/ctrl.o build/menu.o build/farmem.o build/hiprobe.o build/rapidus.o build/irq.o build/irqs.o build/seis.o build/abi.o build/abis.o build/app.o build/pool.o build/apppool.o build/cio.o build/cios.o build/dos.o build/gemdos.o build/sdcio.o build/sdfs.o build/doscmd.o build/rsrc.o build/shel.o build/run8sdx.o build/scrap.o build/app_blob.o build/font8x8.o build/fillpat.o build/sintbl.o build/vbxe.o build/antic.o build/anpack.o build/fsel.o build/fsel_rsc.o build/gemdata.o build/lang.o build/lang_rsc.o build/font.o build/clock.o build/con.o build/config.o

# GEM.COM, the product (src/gem.c): the runner's objects with the runner
# itself and its compiled-in test application taken out, linked on the
# same rules with the application pool given the whole of $4000-$7FFF
# (src/gem4xe.scm, `layout`).
# GEM.COM links BOTH devices and chooses at start-up, so the ANTIC
# surface, its driver and its face come in on top of the runner's set.
GEM_OBJS   = $(filter-out build/m3_vdi.o build/app_blob.o,$(M3_OBJS)) \
             build/dev_antic.o build/font6x6.o \
             build/bootinfo.o build/gem.o

# A gem4xe application: its own C startup and bindings (src/app), linked
# against nothing of gem4xe's, on the application's own linker rules.
APP_OBJS   = build/app/crt_gemapp.o build/app/gemabi.o build/app/gemlib.o build/app/m11_app.o \
             build/app/m11_cop.o
# Its near budget (src/app/gemapp.scm): the stack and data, then the
# constants; and the stack's share of the first.  Decimal, because a `#`
# in a make variable starts a comment.
APP_BSS    = 2048
APP_BITS   = 256
APP_STACK  = 256
# The STAND-IN desktop's own share of the constants (src/m16_desk.c).  It
# learned shel_rdef and shel_wdef and with them five more string literals
# -- two paths and three names -- and the link failed with "Failed to
# place 4 section fragment(s), total 0f".  RAISED FOR THAT ONE PROGRAM and
# not for every application: APP_BITS comes out of the same near budget as
# the data, and 320 everywhere made test-m32's Pexec answer -39 for want
# of memory to put a child in.
#
# ITS OWN NAME, not DESK_BITS, which the real desktop also used: the two
# went opposite ways on 2026-09-19 -- the real one down to 128 because its
# constants are far now, this one still needing 320 because it is a
# small-data program -- and sharing the name made `make test-m16` fail to
# link the moment the other shrank.
M16_BITS   = 320

# Everything a gate boots, and the product: a plain `make` leaves no disk
# behind its sources (a gate run by hand, rather than through its test-m*
# target, otherwise boots a stale image and compares it against a fresh
# linker map).
all: build/hello-boot.atr build/m2-boot.atr build/m3-boot.atr build/m6split-boot.atr \
     build/m12-d2.atr build/m14-boot.atr build/m17-boot.atr \
     build/gem-sys.atr build/gem-apps.atr build/gem-cf.img

build/%.o: src/%.s
	@mkdir -p build
	$(AS) -o $@ $<

build/%.o: src/%.c
	@mkdir -p build
	$(CC) $(CFLAGS) -I src -o $@ $<

# The two device files.  GEM4XE_DEV_IMPL says "this is one device's own
# translation unit", so vdidev.h gives it compile-time geometry instead
# of the pointer, and GEM4XE_DEV_PREFIX stamps its functions -- which is
# what lets BOTH be linked into one binary without a rename by hand.
build/dev_vbxe.o: src/vdi/dev_vbxe.c src/vdi/vdidev.h src/vdi/vdi.h src/vbxe/vbxe.h
	@mkdir -p build
	$(CC) $(CFLAGS) -DGEM4XE_DEV_IMPL -DGEM4XE_DEV_PREFIX=vbd_ \
	      -I src -I src/vdi -o $@ $<

build/font6x6.o: src/vdi/font6x6.c
	@mkdir -p build
	$(CC) $(CFLAGS) -I src/vdi -o $@ $<

src/vdi/font6x6.c: tools/fontconv6.py
	python3 tools/fontconv6.py "$(EMUTOS)/bios/fnt_st_6x6.c" $@

# The page (src/vdi/dev_print.c): the third device behind the same seam,
# 640x800 at 1bpp in far memory.  docs/printing.md has the geometry.
build/dev_print.o: src/vdi/dev_print.c src/vdi/vdidev.h src/vdi/vdi.h src/vdi/print.h
	@mkdir -p build
	$(CC) $(CFLAGS) -DGEM4XE_DEV_IMPL -DGEM4XE_DEV_PREFIX=prd_ \
	      -DGEM4XE_DEV_PRINT -I src -I src/vdi -o $@ $<

# The page, off the machine (src/vdi/emit.c): PCL 5 and PostScript, and
# where they go.  Above the device seam -- it reads the page, it does not
# draw on it -- so no device macros.
build/emit.o: src/vdi/emit.c src/vdi/print.h src/vdi/vdi.h src/sys/cio.h
	@mkdir -p build
	$(CC) $(CFLAGS) -I src -I src/vdi -o $@ $<

build/dev_antic.o: src/vdi/dev_antic.c src/vdi/vdidev.h src/vdi/vdi.h src/antic/antic.h
	@mkdir -p build
	$(CC) $(CFLAGS) -DGEM4XE_DEV_IMPL -DGEM4XE_DEV_PREFIX=and_ \
	      -DGEM4XE_DEV_ANTIC -I src -I src/vdi -o $@ $<

# There is no second copy of the device-INdependent halves any more.
# build/vdi.o, build/pointer.o and build/font.o serve both screens: that
# is what the vtable bought, and it is checkable rather than claimed --
# test-m3 and test-m25 link the same vdi.o.
build/bench_antic.o: src/bench_antic.c src/vdi/vdi.h src/vdi/vdidev.h
	@mkdir -p build
	$(CC) $(CFLAGS) -I src -I src/vdi -o $@ $<

build/m25_antic_vdi.o: src/m25_antic_vdi.c src/vdi/vdi.h src/vdi/vdidev.h
	@mkdir -p build
	$(CC) $(CFLAGS) -I src -I src/vdi -o $@ $<

build/m30_print.o: src/m30_print.c src/vdi/vdi.h src/vdi/vdidev.h src/vdi/print.h
	@mkdir -p build
	$(CC) $(CFLAGS) -DGEM4XE_DEV_PRINT -I src -I src/vdi -o $@ $<

build/vbxe.o: src/vbxe/vbxe.c src/vbxe/vbxe.h
	@mkdir -p build
	$(CC) $(CFLAGS) -I src/vbxe -o $@ $<

build/antic.o: src/antic/antic.c src/antic/antic.h src/vdi/vdi.h
	@mkdir -p build
	$(CC) $(CFLAGS) -I src/antic -I src -o $@ $<

build/m24_antic.o: src/m24_antic.c src/antic/antic.h
	@mkdir -p build
	$(CC) $(CFLAGS) -I src -o $@ $<

build/m2_vbxe.o: src/m2_vbxe.c src/vbxe/vbxe.h
build/m3_vdi.o:  src/m3_vdi.c  src/vbxe/vbxe.h src/antic/antic.h src/vdi/vdi.h src/vdi/vdidev.h src/sys/irq.h src/sys/abi.h src/sys/app.h src/sys/cio.h src/sys/dos.h

build/vdi.o: src/vdi/vdi.c src/vdi/vdi.h src/vdi/vdidev.h src/vdi/pointer.h src/sys/irq.h
	@mkdir -p build
	$(CC) $(CFLAGS) -I src -o $@ $<

build/pointer.o: src/vdi/pointer.c src/vdi/pointer.h src/vdi/vdi.h src/vdi/vdidev.h src/sys/irq.h
	@mkdir -p build
	$(CC) $(CFLAGS) -I src -o $@ $<

build/objc.o: src/aes/objc.c src/aes/aes.h src/vdi/vdi.h
	@mkdir -p build
	$(CC) $(CFLAGS) -I src -o $@ $<

build/graf.o: src/aes/graf.c src/aes/aes.h src/vdi/vdi.h build/gemdata.h
	@mkdir -p build
	$(CC) $(CFLAGS) -I src -I build -o $@ $<

build/proc.o: src/aes/proc.c src/aes/proc.h src/aes/aes.h src/sys/ctx.h src/sys/app.h
	@mkdir -p build
	$(CC) $(CFLAGS) -I src -o $@ $<

build/appl.o: src/aes/appl.c src/aes/aes.h src/aes/proc.h src/vdi/font.h
	@mkdir -p build
	$(CC) $(CFLAGS) -I src -o $@ $<

build/event.o: src/aes/event.c src/aes/aes.h src/aes/proc.h src/vdi/vdi.h
	@mkdir -p build
	$(CC) $(CFLAGS) -I src -o $@ $<

build/grlib.o: src/aes/grlib.c src/aes/aes.h src/vdi/vdi.h build/gemdata.h
	@mkdir -p build
	$(CC) $(CFLAGS) -I src -I build -o $@ $<

build/alert.o: src/aes/alert.c src/aes/aes.h src/sys/app.h build/gemdata.h build/lang_rsc.h
	@mkdir -p build
	$(CC) $(CFLAGS) -I src -I build -o $@ $<

build/form.o: src/aes/form.c src/aes/aes.h src/vdi/vdi.h
	@mkdir -p build
	$(CC) $(CFLAGS) -I src -o $@ $<

build/wind.o: src/aes/wind.c src/aes/aes.h src/vdi/vdi.h
	@mkdir -p build
	$(CC) $(CFLAGS) -I src -o $@ $<

build/ctrl.o: src/aes/ctrl.c src/aes/aes.h src/vdi/vdi.h
	@mkdir -p build
	$(CC) $(CFLAGS) -I src -o $@ $<

build/menu.o: src/aes/menu.c src/aes/aes.h src/vdi/vdi.h
	@mkdir -p build
	$(CC) $(CFLAGS) -I src -o $@ $<

build/div16.o: src/sys/div16.s
	@mkdir -p build
	$(AS) -o $@ $<

build/g4z.o: src/sys/g4z.s
	@mkdir -p build
	$(AS) -o $@ $<

build/muldiv.o: src/sys/muldiv.s
	@mkdir -p build
	$(AS) -o $@ $<

build/nibs.o: src/vdi/nibs.s
	@mkdir -p build
	$(AS) -o $@ $<

build/anpack.o: src/antic/anpack.s
	@mkdir -p build
	$(AS) -o $@ $<

build/mul32.o: src/sys/mul32.s
	@mkdir -p build
	$(AS) -o $@ $<

# Our own memcpy/memset/str* so that no Apache-2.0 object from the
# vendor's C library is linked into a GPLv2 binary (src/sys/clib.c has
# the argument, and docs/licence.md what is still outstanding).
build/clib.o: src/sys/clib.c
	@mkdir -p build
	$(CC) $(CFLAGS) -I src -o $@ $<

build/farmem.o: src/sys/farmem.c src/sys/farmem.h
	@mkdir -p build
	$(CC) $(CFLAGS) -I src -o $@ $<

build/hiprobe.o: src/sys/hiprobe.c src/sys/hiprobe.h src/sys/farmem.h
	@mkdir -p build
	$(CC) $(CFLAGS) -I src -o $@ $<

build/rapidus.o: src/sys/rapidus.c src/sys/rapidus.h src/vbxe/vbxe.h
	@mkdir -p build
	$(CC) $(CFLAGS) -I src -o $@ $<

# The interrupt regime: the C side installs and removes it, the assembly
# side is the handlers and the bank-$00 stubs the vectors point at.
build/irq.o: src/sys/irq.c src/sys/irqclock.inc src/sys/irq.h src/sys/rapidus.h
	@mkdir -p build
	$(CC) $(CFLAGS) -I src -o $@ $<

build/irqs.o: src/sys/irq.s
	@mkdir -p build
	$(AS) -o $@ $<

# The application ABI: the COP handler and the far-call trampoline in
# assembly, the parameter-block copy-in/out and the AES's crysbind in C,
# then the loader and the linker-reported bounds of its bank-$00 pool.
build/abi.o: src/sys/abi.c src/sys/abi.h src/vdi/vdi.h src/aes/aes.h src/sys/gemdos.h
	@mkdir -p build
	$(CC) $(CFLAGS) -I src -o $@ $<

build/abis.o: src/sys/abi.s
	@mkdir -p build
	$(AS) -o $@ $<

# Interrupts off without an SEI (src/sys/sei.s): in every program that has
# interrupts on, beside irq.s, abi.s or both.
build/seis.o: src/sys/sei.s
	@mkdir -p build
	$(AS) -o $@ $<

# The context switch: the bookkeeping in C, the three instructions C
# cannot write in assembly (src/sys/ctx.h).
build/ctx.o: src/sys/ctx.c src/sys/ctx.h src/sys/abi.h src/sys/farmem.h
	@mkdir -p build
	$(CC) $(CFLAGS) -I src -o $@ $<

build/ctxs.o: src/sys/ctx.s
	@mkdir -p build
	$(AS) -o $@ $<

# MVN, the block move, for the measurement docs/multitasking.md turns on.
build/blkmove.o: src/sys/blkmove.s
	@mkdir -p build
	$(AS) -o $@ $<

build/m27_ctx.o: src/m27_ctx.c src/sys/ctx.h src/sys/farmem.h
	@mkdir -p build
	$(CC) $(CFLAGS) -I src -o $@ $<

build/app.o: src/sys/app.c src/sys/app.h src/sys/pool.h src/sys/abi.h src/sys/cio.h src/sys/dos.h src/sys/farmem.h src/sys/gemdos.h
	@mkdir -p build
	$(CC) $(CFLAGS) -I src -o $@ $<

build/pool.o: src/sys/pool.c src/sys/pool.h src/sys/farmem.h src/sys/zwin.h
	@mkdir -p build
	$(CC) $(CFLAGS) -I src -o $@ $<

build/apppool.o: src/sys/apppool.s
	@mkdir -p build
	$(AS) -o $@ $<

# The file layer's floor: CIO through the OS, the IOCB side in C and the
# round trip into emulation mode in assembly.
build/cio.o: src/sys/cio.c src/sys/cio.h src/sys/irq.h src/sys/sdcio.h
	@mkdir -p build
	$(CC) $(CFLAGS) -I src -o $@ $<

build/cios.o: src/sys/cio.s
	@mkdir -p build
	$(AS) -o $@ $<

# G4DOS's disks with folders: CIO's D: from GEMDOS's own SDFS engine
# (docs/sdfs-plan.md), the engine being the same sdfs.c test-sdfs runs.
build/sdcio.o: src/sys/sdcio.c src/sys/sdcio.h src/sys/sdfs.h src/sys/doscmd.h src/sys/cio.h src/sys/dos.h src/sys/clock.h
	@mkdir -p build
	$(CC) $(CFLAGS) -I src -o $@ $<

build/sdfs.o: src/sys/sdfs.c src/sys/sdfs.h
	@mkdir -p build
	$(CC) $(CFLAGS) -I src -o $@ $<

# The DOS's commands -- ls, cd, cp ... -- over the same engine: G4DOS's
# command line, and File -> DOS command where the DOS is G4DOS
# (docs/g4dos-plan.md step 4); test-doscmd runs the same file on the host.
build/doscmd.o: src/sys/doscmd.c src/sys/doscmd.h src/sys/sdfs.h
	@mkdir -p build
	$(CC) $(CFLAGS) -I src -o $@ $<

# The DOS seam: which DOS booted, its path syntax, its listing's marks.
build/dos.o: src/sys/dos.c src/sys/dos.h src/sys/cio.h src/sys/sdcio.h
	@mkdir -p build
	$(CC) $(CFLAGS) -I src -o $@ $<

# GEM.COM itself: it names both devices and the config, so it has to be
# rebuilt when the seam moves.
build/gem.o: src/gem.c src/vdi/vdi.h src/vdi/vdidev.h src/vdi/pointer.h \
             src/vdi/font.h src/vdi/print.h src/aes/aes.h src/sys/config.h \
             src/sys/bootinfo.h src/sys/clock.h src/vbxe/vbxe.h src/antic/antic.h \
             build/lang_rsc.h
	@mkdir -p build
	$(CC) $(CFLAGS) -I src -I build -o $@ $<

# GEM4XE.CFG: what the machine should be told before it has a screen.
build/config.o: src/sys/config.c src/sys/config.h src/sys/cio.h src/vdi/pointer.h src/sys/rapidus.h
	@mkdir -p build
	$(CC) $(CFLAGS) -I src -o $@ $<

# The boot screen: what was found, on E:, before the GEM screen comes up.
# It says the version, which is the one place the C sees VERSION.
build/version.h: VERSION
	@mkdir -p build
	printf '#define GEM4XE_VERSION "%s"\n' "$$(cat VERSION)" > $@
	v="$$(cat VERSION)"; printf '#define GEM4XE_VERSION_NUM 0x%02X%02XL\n' "$${v%%.*}" "$$(echo $${v#*.} | cut -d. -f1)" >> $@
build/bootinfo.o: src/sys/bootinfo.c src/sys/bootinfo.h src/sys/cio.h src/sys/irq.h \
             src/sys/rapidus.h src/sys/farmem.h src/sys/dos.h src/sys/config.h \
             src/sys/clock.h src/vbxe/vbxe.h src/vdi/pointer.h src/aes/aes.h \
             build/lang_rsc.h build/version.h
	@mkdir -p build
	$(CC) $(CFLAGS) -I src -I build -o $@ $<

# GEMDOS for the applications: the ST's trap #1 on CIO, through the seam.
build/gemdos.o: src/sys/gemdos.c src/sys/clock.h src/sys/gemdos.h src/sys/dos.h src/sys/cio.h src/sys/farmem.h src/sys/app.h \
             src/sys/abi.h src/sys/con.h src/sys/config.h src/aes/proc.h src/sys/ctx.h src/vdi/vdi.h build/version.h
	@mkdir -p build
	$(CC) $(CFLAGS) -I src -I build -o $@ $<

# The console GEMDOS's character calls reach: a VT-52 on GEM's screen,
# drawn through the AES (src/sys/con.h).  The runner links it and the
# printer's settings with GEMDOS, so config.o is in M3_OBJS now too.
build/con.o: src/sys/con.c src/sys/con.h src/sys/farmem.h src/aes/aes.h src/vdi/vdi.h
	@mkdir -p build
	$(CC) $(CFLAGS) -I src -o $@ $<

# The file layer proper: the resource loader and the shell library.
build/rsrc.o: src/aes/rsrc.c src/aes/aes.h src/sys/app.h src/sys/cio.h
	@mkdir -p build
	$(CC) $(CFLAGS) -I src -o $@ $<

# The AES's own artwork -- eight mouse forms, three alert icons -- from the
# one script the reference reads them from too.
build/gemdata.c build/gemdata.h: tools/gemdata.py
	@mkdir -p build
	python3 tools/gemdata.py build/gemdata.c build/gemdata.h
build/gemdata.o: build/gemdata.c src/aes/aes.h
	$(CC) $(CFLAGS) -I src -o $@ $<

# LANG.RSC: what the system says.  One description makes three things --
# the file a translator replaces, the same bytes as the far fallback, and
# the indices the C uses (tools/langrsc.py).
build/lang.rsc build/lang_rsc.c build/lang_rsc.h: tools/langrsc.py tools/rsc.py
	@mkdir -p build
	python3 tools/langrsc.py build/lang.rsc build/lang_rsc.c build/lang_rsc.h
# ...and its translations (phase 96), one LANG.RSC a language, which the
# release carries under system/LANG/ for a person to copy over the one
# beside GEM.COM.  Polish needs the Latin-2 font beside it as SYSTEM.FNT.
LANGS = de fr es pl
LANG_FILES = $(foreach l,$(LANGS),build/lang/$(l)/LANG.RSC)
build/lang/%/LANG.RSC: tools/langrsc.py tools/rsc.py
	@mkdir -p $(dir $@)
	python3 tools/langrsc.py --lang $* $@
langs: $(LANG_FILES)
build/lang_rsc.o: build/lang_rsc.c
	@mkdir -p build
	$(CC) $(CFLAGS) -o $@ $<
build/clock.o: src/sys/clock.c src/sys/clock.h src/sys/cio.h src/sys/dos.h
	@mkdir -p build
	$(CC) $(CFLAGS) -I src -o $@ $<

build/font.o: src/vdi/font.c src/vdi/font.h src/vdi/vdi.h src/vdi/vdidev.h src/sys/cio.h src/sys/farmem.h
	@mkdir -p build
	$(CC) $(CFLAGS) -I src -o $@ $<

# The character sets a translation can ship as SYSTEM.FNT, written out of
# an EmuTOS checkout in the format the VDI reads (tools/mkfnt.py).  Not
# built by `all`: the product's font is the one linked in, and these are
# for whoever is translating.  `make fonts` writes them.
FONTS = build/l2.fnt build/ru.fnt build/gr.fnt build/tr.fnt
fonts: $(FONTS)
build/l2.fnt: tools/mkfnt.py ; @mkdir -p build && python3 tools/mkfnt.py $(EMUTOS)/bios/fnt_l2_8x8.c $@
build/ru.fnt: tools/mkfnt.py ; @mkdir -p build && python3 tools/mkfnt.py $(EMUTOS)/bios/fnt_ru_8x8.c $@
build/gr.fnt: tools/mkfnt.py ; @mkdir -p build && python3 tools/mkfnt.py $(EMUTOS)/bios/fnt_gr_8x8.c $@
build/tr.fnt: tools/mkfnt.py ; @mkdir -p build && python3 tools/mkfnt.py $(EMUTOS)/bios/fnt_tr_8x8.c $@

# The system font as a file, and the same font inverted: what test-m21
# loads, built from the strip that is checked in so the gate needs no
# EmuTOS checkout.
build/st.fnt: tools/mkfnt.py src/vdi/font8x8.c
	@mkdir -p build
	python3 tools/mkfnt.py --from-strip src/vdi/font8x8.c $@
build/inv.fnt: tools/mkfnt.py build/st.fnt
	python3 tools/mkfnt.py --invert build/st.fnt $@

build/lang.o: src/aes/lang.c src/aes/aes.h src/sys/cio.h src/sys/farmem.h src/vdi/font.h build/lang_rsc.h
	@mkdir -p build
	$(CC) $(CFLAGS) -I src -I build -o $@ $<

build/fsel_rsc.c build/fsel_rsc.h: tools/fselrsc.py tools/rsc.py tools/aesref.py
	@mkdir -p build
	python3 tools/fselrsc.py build/fsel_rsc.c build/fsel_rsc.h
build/fsel_rsc.o: build/fsel_rsc.c
	$(CC) $(CFLAGS) -o $@ $<
build/fsel.o: src/aes/fsel.c src/aes/aes.h src/sys/app.h src/sys/cio.h src/sys/dos.h src/sys/farmem.h build/fsel_rsc.h
	@mkdir -p build
	$(CC) $(CFLAGS) -I src -I build -o $@ $<
build/shel.o: src/aes/shel.c src/sys/abi.h src/aes/aes.h src/sys/app.h src/sys/cio.h src/sys/dos.h src/sys/farmem.h build/lang_rsc.h src/sys/runnote.h build/run8_stub.h
	@mkdir -p build
	$(CC) $(CFLAGS) -I src -I build -o $@ $<
build/run8sdx.o: src/aes/run8sdx.c src/aes/aes.h src/sys/app.h src/sys/cio.h src/sys/dos.h
	@mkdir -p build
	$(CC) $(CFLAGS) -I src -o $@ $<
build/scrap.o: src/aes/scrap.c src/aes/aes.h src/sys/farmem.h
	@mkdir -p build
	$(CC) $(CFLAGS) -I src -I build -o $@ $<

# A .G4A program (src/app/*: the startup and the bindings, plus its own
# body) is linked three times -- at its placeholder addresses, with the
# near region up a page, with the far region up a bank -- so that
# tools/mkg4a.py can find every byte that depends on where it is loaded.
# $(call g4a,name,objects,near bss,near bits,stack,more mkg4a args,more targets)
# The stack is part of the near bss (src/app/gemapp.scm); its size is the
# linker's --stack-size, so the map shows what each application asked for.
# build/app/clib.o is src/sys/clib.c -- the same eight ISO C functions the
# engine uses, for the same reason: Calypsi's are Apache-2.0 and this is a
# GPLv2 tree (docs/licence.md).  It is part of the LIBRARY and not of a
# program, so the kit ships it and anybody's application gets it.  So is
# build/mul32.o, the library's _Mul32 replaced (--override, below) by a
# faster one, which makes its table in the program's far variables
# (src/sys/mul32.s; the system links the library's).
G4A_LIB = build/app/crt_gemapp.o build/app/gemabi.o build/app/gemlib.o \
          build/app/gemstat.o build/app/gemtime.o build/app/gemcompat.o \
          build/app/gemstub.o build/app/clib.o build/mul32.o

# ...and the same three for an application compiled --data-model=large.
# The linker refuses to mix runtime models, so a large-data program needs
# a large-data library beside it and Calypsi's own clib-lc-ld.a rather
# than clib-lc-sd.a.  The SOURCES are the same files: only the model
# differs (docs/gacs.md).
G4A_LIB_LD = build/appld/crt_gemapp.o build/appld/gemabi.o build/appld/gemlib.o \
             build/appld/gemstat.o build/appld/gemtime.o \
             build/appld/gemcompat.o build/appld/gemstub.o build/appld/clib.o \
             build/mul32.o
LIB_LD     = clib-lc-ld.a

build/app/clib.o: src/sys/clib.c
	@mkdir -p build/app
	$(CC) $(CFLAGS) -o $@ $<

build/appld/clib.o: src/sys/clib.c
	@mkdir -p build/appld
	$(CC) --code-model=large --data-model=large -O2 -I src -o $@ $<

build/appld/%.o: src/app/%.s
	@mkdir -p build/appld
	$(AS) -o $@ $<

build/appld/%.o: src/app/%.c src/app/gem.h
	@mkdir -p build/appld
	$(CC) --code-model=large --data-model=large -O2 -I src -I src/app -o $@ $<
# The bindings without interprocedural cross-jumping.  At -O2 in the large
# model the compiler shares one identical tail across the GEMDOS bindings
# and parks it inside one function's section, so a program that calls
# Fread links clock, Tgettimeofday and Psystem it never calls -- 352 bytes,
# and one more binding every time one is added (tools/ccbug/README.md,
# "Reading the map").  Without the sharing each binding is its own
# section and costs a program 3-13 bytes more per binding it CALLS;
# tools/ccbug/objchain.py then finds nothing that brings clock in.
build/appld/gemlib.o: src/app/gemlib.c src/app/gem.h
	@mkdir -p build/appld
	$(CC) --code-model=large --data-model=large -O2 --no-interprocedural-cross-jump \
	    -I src -I src/app -o $@ $<
build/appld/gemstub.o: src/app/gemstub.c src/app/gem.h
	@mkdir -p build/appld
	$(CC) --code-model=large --data-model=large -O2 --no-interprocedural-cross-jump \
	    -I src -I src/app -o $@ $<
# The kit's calendar, AT -O0, and this is measured rather than cautious.
# At -O1 and above the compiler mangles civil_from_days (src/app/gemtime.c
# says which two shapes and what they produced): the month came back 0, a
# comparison used as a number added 255 instead of 1, and a plain 32-bit
# store through a pointer wrote 0.  The same source compiled by gcc agrees
# with Python on every case tests/host/test_gemtime.py checks, and -O0
# agrees too, so it is the optimiser.  The price is 589 bytes -- 3,932
# against 3,343 -- on a file that formats a date, and a wrong date is not
# worth 589 bytes.  tests/host/test_gemtime.py checks that this line still
# says -O0, so it cannot be "tidied" back without the gate saying so.
build/appld/gemtime.o: src/app/gemtime.c src/app/gem.h src/app/time.h
	@mkdir -p build/appld
	$(CC) --code-model=large --data-model=large -O0 -I src -I src/app -o $@ $<
build/app/gemtime.o: src/app/gemtime.c src/app/gem.h src/app/time.h
	@mkdir -p build/app
	$(CC) --code-model=large --data-model=small -O0 -I src -I src/app -o $@ $<
# $(8), when given, is the runtime library: a --data-model=large program
# needs clib-lc-ld.a and the large-data half of the application library,
# because the linker refuses to mix runtime models.
#
# $(9) and $(10) are how many banks of CODE and of far VARIABLES the
# program wants, both one unless said otherwise -- which is every program
# here but m31_huge, and GACS's shell in the other repository, whose
# 102 KB of farcode and 119 KB of zfar are what made them parameters
# (src/app/gemapp.scm).
define g4a
build/$(1).elf: $(2) src/app/gemapp.scm
	$$(LD) src/app/gemapp.scm $(2) $(if $(8),$(8),$$(LIB)) --rtattr exit=simplified --override _Mul32 --cstartup gemapp -o $$@ \
	    --list-file build/$(1).map --stack-size $(5) \
	    --memories-expression "(app-layout-n$(if $(11),s) #x1000 #x020000 $(3) $(4) $(if $(9),$(9),1) $(if $(10),$(10),1)$(if $(11), $(5)))"
build/$(1)-near.elf: $(2) src/app/gemapp.scm
	$$(LD) src/app/gemapp.scm $(2) $(if $(8),$(8),$$(LIB)) --rtattr exit=simplified --override _Mul32 --cstartup gemapp -o $$@ \
	    --stack-size $(5) --memories-expression "(app-layout-n$(if $(11),s) #x1100 #x020000 $(3) $(4) $(if $(9),$(9),1) $(if $(10),$(10),1)$(if $(11), $(5)))"
build/$(1)-far.elf: $(2) src/app/gemapp.scm
	$$(LD) src/app/gemapp.scm $(2) $(if $(8),$(8),$$(LIB)) --rtattr exit=simplified --override _Mul32 --cstartup gemapp -o $$@ \
	    --stack-size $(5) --memories-expression "(app-layout-n$(if $(11),s) #x1000 #x030000 $(3) $(4) $(if $(9),$(9),1) $(if $(10),$(10),1)$(if $(11), $(5)))"
# ...and three more, for a program small enough to be PACKED (phase 80):
# the code moved down a bank and up a page, and the far variables up a
# page, each with the other left where it was -- so that mkg4a can tell a
# reference to the code from one to the variables, and the loader can put
# each at any page of any bank (.G4A format 5).  A program that does not
# fit is written as format 3 or 4, whole banks, as before.
build/$(1)-cdown.elf: $(2) src/app/gemapp.scm
	$$(LD) src/app/gemapp.scm $(2) $(if $(8),$(8),$$(LIB)) --rtattr exit=simplified --override _Mul32 --cstartup gemapp -o $$@ \
	    --stack-size $(5) --memories-expression "(app-layout-v$(if $(11),s) #x1000 #x010000 (+ #x020000 (* $(if $(9),$(9),1) #x10000)) $(3) $(4) $(if $(9),$(9),1) $(if $(10),$(10),1)$(if $(11), $(5)))"
build/$(1)-cpage.elf: $(2) src/app/gemapp.scm
	$$(LD) src/app/gemapp.scm $(2) $(if $(8),$(8),$$(LIB)) --rtattr exit=simplified --override _Mul32 --cstartup gemapp -o $$@ \
	    --stack-size $(5) --memories-expression "(app-layout-v$(if $(11),s) #x1000 #x020100 (+ #x020000 (* $(if $(9),$(9),1) #x10000)) $(3) $(4) $(if $(9),$(9),1) $(if $(10),$(10),1)$(if $(11), $(5)))"
build/$(1)-vpage.elf: $(2) src/app/gemapp.scm
	$$(LD) src/app/gemapp.scm $(2) $(if $(8),$(8),$$(LIB)) --rtattr exit=simplified --override _Mul32 --cstartup gemapp -o $$@ \
	    --stack-size $(5) --memories-expression "(app-layout-v$(if $(11),s) #x1000 #x020000 (+ #x020100 (* $(if $(9),$(9),1) #x10000)) $(3) $(4) $(if $(9),$(9),1) $(if $(10),$(10),1)$(if $(11), $(5)))"
# ...and one more that nothing builds but tests/host/test_pack.py: the
# program linked where a loader might PUT it, code and variables apart at
# odd pages, for the format 5 fixups to be checked against byte for byte.
build/$(1)-at.elf: $(2) src/app/gemapp.scm
	$$(LD) src/app/gemapp.scm $(2) $(if $(8),$(8),$$(LIB)) --rtattr exit=simplified --override _Mul32 --cstartup gemapp -o $$@ \
	    --stack-size $(5) --memories-expression "(app-layout-v$(if $(11),s) #x1300 #x050300 #x0a0600 $(3) $(4) $(if $(9),$(9),1) $(if $(10),$(10),1)$(if $(11), $(5)))"
build/$(1).g4a build/$(1).sym $(7): build/$(1).elf build/$(1)-near.elf build/$(1)-far.elf \
	    build/$(1)-cdown.elf build/$(1)-cpage.elf build/$(1)-vpage.elf tools/mkg4a.py
	python3 tools/mkg4a.py build/$(1).elf build/$(1)-near.elf build/$(1)-far.elf \
	        build/$(1).g4a --syms build/$(1).sym \
	        --pack build/$(1)-cdown.elf build/$(1)-cpage.elf build/$(1)-vpage.elf $(6) \
	        $(if $(11),--stack $(5):$(11))
endef

build/app/%.o: src/app/%.s
	@mkdir -p build/app
	$(AS) -o $@ $<

build/app/%.o: src/app/%.c src/app/gem.h
	@mkdir -p build/app
	$(CC) $(CFLAGS) -I src/app -o $@ $<
# The bindings in the small model take the same flag as the large
# (build/appld/gemlib.o below says why), not for a saving -- the small
# model shares no tail -- but so that the kit, whose Makefile gives
# gemlib.c the flag in every model, rebuilds the gate application byte
# for byte (tests/host/test_sdk.py).
build/app/gemlib.o: src/app/gemlib.c src/app/gem.h
	@mkdir -p build/app
	$(CC) $(CFLAGS) --no-interprocedural-cross-jump -I src/app -o $@ $<
# gemstub.c is nine functions that end the same way (`r < 0 ? -errno : 0`),
# which is the shape the compiler shares a tail across -- and a program
# that calls printf would then link the six it does not use.
build/app/gemstub.o: src/app/gemstub.c src/app/gem.h
	@mkdir -p build/app
	$(CC) $(CFLAGS) --no-interprocedural-cross-jump -I src/app -o $@ $<

build/app/%.o: src/%.c src/app/gem.h
	@mkdir -p build/app
	$(CC) $(CFLAGS) -I src/app -o $@ $<

# The gate application's one COP that is not gem4xe's (tests/emu/m11_abi.py).
build/app/m11_cop.o: src/m11_cop.s
	@mkdir -p build/app
	$(AS) -o $@ $<

# The gate application (src/m11_app.c).  The .g4a is what a loader reads
# from disk; the C array is the same bytes for the runner to load from
# the image, there being no file layer yet.
$(eval $(call g4a,m11_app,$(APP_OBJS),$(APP_BSS),$(APP_BITS),$(APP_STACK),--c-array build/app_blob.c app_blob,build/app_blob.c))

build/app_blob.o: build/app_blob.c
	$(CC) $(CFLAGS) -o $@ $<

# The gate accessory (src/m28_acc.c): a .G4A like any other program, on
# the disk with the extension the AES looks for.  Its near region is the
# smallest of anything here -- it draws nothing and owns no window -- so
# what test-m28 measures is close to the floor an accessory costs.
ACC_OBJS   = $(G4A_LIB) build/app/m28_acc.o
# 160 bits, not 128: the two eight-character names it hands appl_find are
# near constants, and 128 left six bytes free.
$(eval $(call g4a,m28_acc,$(ACC_OBJS),1152,160,384,,))

# The stack gate's two programs (test-m47): a parent run as the desktop,
# and a child with a 384-byte stack that runs it out of its own memory.
M47P_OBJS = $(G4A_LIB) build/app/m47_parent.o
M47C_OBJS = $(G4A_LIB) build/app/m47_child.o
$(eval $(call g4a,m47_parent,$(M47P_OBJS),1152,160,384,,))
$(eval $(call g4a,m47_child,$(M47C_OBJS),1152,160,384,,))
# ...and two more children (phase 121), the same source at a depth that
# fits or does not, linked with the stack LAST (the g4a's eleventh
# argument, src/app/gemapp.scm app-layout-ns): BIG.PRG is linked with 384
# bytes and asks for 4096, and its twelve levels need about 2.8 KB; SMALL
# is linked with 1024 and asks for 256, and its three need about 700.
build/app/m47_big.o: src/m47_child.c src/app/gem.h
	@mkdir -p build/app
	$(CC) $(CFLAGS) -DM47_LEVELS=12 -I src/app -o $@ $<
build/app/m47_small.o: src/m47_child.c src/app/gem.h
	@mkdir -p build/app
	$(CC) $(CFLAGS) -DM47_LEVELS=3 -I src/app -o $@ $<
M47B_OBJS = $(G4A_LIB) build/app/m47_big.o
M47S_OBJS = $(G4A_LIB) build/app/m47_small.o
$(eval $(call g4a,m47_big,$(M47B_OBJS),1152,160,384,,,,,,4096))
$(eval $(call g4a,m47_small,$(M47S_OBJS),1152,160,1024,,,,,,256))

# The window gate accessory (src/m45_acc.c, test-m45): seven copies of it
# on one disk, so it is as small as an accessory can be built.
ACC45_OBJS = $(G4A_LIB) build/app/m45_acc.o
$(eval $(call g4a,m45_acc,$(ACC45_OBJS),768,160,384,,))

# The shutdown gate's pair (test-m50, phase 123): an accessory that asks
# for AES 4's shutdown, and one program put on the disk four times, its
# name saying how it answers AP_TERM.  shel_read's two buffers are on the
# program's stack, so it gets more of one than the accessory.
M50A_OBJS = $(G4A_LIB) build/app/m50_acc.o
$(eval $(call g4a,m50_acc,$(M50A_OBJS),768,160,384,,))
M50P_OBJS = $(G4A_LIB) build/app/m50_app.o
$(eval $(call g4a,m50_app,$(M50P_OBJS),1536,160,768,,))

# The AES 4.0 gate's program (test-m51, phase 124): every call a program
# makes on seeing 4.0, answered into globals.  Two resource files' bytes
# are in its near data (src/m51_app.c), hence the room.
M51P_OBJS = $(G4A_LIB) build/app/m51_app.o
$(eval $(call g4a,m51_app,$(M51P_OBJS),4608,160,768,,))

# The window-message gate's program (test-m52, phase 125): two windows
# and a log of what it is told about the top.
M52P_OBJS = $(G4A_LIB) build/app/m52_app.o
$(eval $(call g4a,m52_app,$(M52P_OBJS),1536,160,768,,))

# The put-aside gate's program (test-m53, phase 127): one window, a file
# kept open, a count in its near data, and shel_write(SWM_G4SUSPEND) when
# the gate asks.
M53P_OBJS = $(G4A_LIB) build/app/m53_app.o
$(eval $(call g4a,m53_app,$(M53P_OBJS),2048,224,768,,))

# The shipped applications (src/apps): the first programs written to the
# application ABI that are not tests.  Each is one C file, one resource
# built on the host, and the same three-way link every .g4a takes.
build/apps/%.o: src/apps/%.c src/app/gem.h build/calcrsc.h build/clockrsc.h \
                build/cpanelrsc.h
	@mkdir -p build/apps
	$(CC) $(CFLAGS) -I src/app -I build -o $@ $<

build/calc.rsc build/calcrsc.h: tools/calcrsc.py tools/rsc.py tools/aesref.py
	@mkdir -p build
	python3 tools/calcrsc.py build/calc.rsc build/calcrsc.h

build/clock.rsc build/clockrsc.h: tools/clockrsc.py tools/rsc.py tools/aesref.py
	@mkdir -p build
	python3 tools/clockrsc.py build/clock.rsc build/clockrsc.h

# MINES (src/apps/mines.c): the mine game, a window on the desktop.  The
# field and its rules are src/apps/minefld.c, portable C that
# tests/host/test_mines.py runs on the host against a model of its own.
build/mines.rsc build/minesrsc.h: tools/minesrsc.py tools/rsc.py tools/aesref.py VERSION
	@mkdir -p build
	python3 tools/minesrsc.py build/mines.rsc build/minesrsc.h

build/mines_host: src/apps/minefld.c src/apps/minefld.h tests/host/mines_host.c
	@mkdir -p build
	gcc -O1 -Wall -Wextra -I src/apps -o $@ src/apps/minefld.c tests/host/mines_host.c

build/apps/mines.o build/apps/minefld.o: src/apps/minefld.h build/minesrsc.h
MINES_OBJS = $(G4A_LIB) build/apps/mines.o build/apps/minefld.o
$(eval $(call g4a,mines,$(MINES_OBJS),4608,256,1024,,))

CALC_OBJS  = $(G4A_LIB) build/apps/calc.o build/apps/calcapp.o
CLOCK_OBJS = $(G4A_LIB) build/apps/clock.o build/apps/clockapp.o
$(eval $(call g4a,calc,$(CALC_OBJS),1536,256,512,,))
$(eval $(call g4a,clock,$(CLOCK_OBJS),1536,256,512,,))

# GSlayer (src/gslayer, docs/gslayer.md): Apple IIGS Toolbox programs
# run on gem4xe.  An ordinary program -- the IIGS program's bank $00 (its
# 4 KB direct page and stack, QuickDraw II's three pages) is an arena in
# its own near bss, so gem4xe sees one program whose stack is its own.
# It draws with gem4xe's 8x8 font, linked in far.
build/gslayer/%.o: src/gslayer/%.c src/gslayer/gs.h src/app/gem.h
	@mkdir -p build/gslayer
	$(CC) $(CFLAGS) -I src/app -o $@ $<

build/gslayer/%.o: src/gslayer/%.s
	@mkdir -p build/gslayer
	$(AS) -o $@ $<

build/gslayer/font8x8.o: src/vdi/font8x8.c
	@mkdir -p build/gslayer
	$(CC) $(CFLAGS) -o $@ $<

GSLAYER_OBJS = $(G4A_LIB) build/gslayer/gslayer.o build/gslayer/gstools.o \
               build/gslayer/gsqd.o build/gslayer/gsomf.o build/gslayer/gsabi.o \
               build/gslayer/font8x8.o
$(eval $(call g4a,gslayer,$(GSLAYER_OBJS),8960,512,1024,,))

# G4BENCH (src/apps/g4bench.c, docs/roadmap-0.9.md): no resource, a
# window, and a memory form of up to 1 KB for its blit test -- which a
# form must have in bank $$00, so it is near bss here.
G4BENCH_OBJS = $(G4A_LIB) build/apps/g4bench.o
$(eval $(call g4a,g4bench,$(G4BENCH_OBJS),3328,1024,768,,))

# The clock AS AN ACCESSORY (src/apps/clockacc.c): the same clock.o, a
# different main, and the extension the AES looks for in the system's own
# directory.  The reservations are what the map says it uses rather than
# round numbers, because an accessory is charged to the application pool
# for as long as the machine is on -- 14 KB for the desktop, its resource
# and everything resident beside it (docs/phase36.md).
CLOCKACC_OBJS = $(G4A_LIB) build/apps/clock.o build/apps/clockacc.o
$(eval $(call g4a,clockacc,$(CLOCKACC_OBJS),1152,128,384,,))

# The control panel (src/apps/cpanel.c), an accessory for the same reason
# the clock is one and a stronger one besides: the moment somebody wants
# the double-click rate changed is the moment one did not register, and
# the Desk menu is the only door open from inside a program.  It draws
# nothing itself -- since phase 135 a window of objects the AES draws --
# so it needs no workstation and less near memory than the clock.
build/cpanel.rsc build/cpanelrsc.h: tools/cpanelrsc.py tools/rsc.py tools/aesref.py
	@mkdir -p build
	python3 tools/cpanelrsc.py build/cpanel.rsc build/cpanelrsc.h

# COMPILED --data-model=large, which is what buys the pool back: a
# program that holds 32-bit pointers may be handed a resource in far
# memory, and since 2026-09-19 rs_load puts one there whenever it can
# rather than only when the pool is too small (src/aes/rsrc.c).  So
# CPANEL.RSC costs bank $00 nothing at all, and what is left is the
# queue and the near region.  The reservations are what the map says
# rather than round numbers, because an accessory is charged to the pool
# for as long as the machine is on.
build/appsld/%.o: src/apps/%.c src/app/gem.h build/calcrsc.h build/clockrsc.h \
                  build/cpanelrsc.h build/gemarcrsc.h build/editrsc.h build/diskrsc.h \
                  build/duprsc.h
	@mkdir -p build/appsld
	$(CC) --code-model=large --data-model=large -O2 -I src -I src/app -I build -o $@ $<

CPANEL_OBJS = $(G4A_LIB_LD) build/appsld/cpanel.o build/appsld/cpanelacc.o
$(eval $(call g4a,cpanelacc,$(CPANEL_OBJS),640,128,384,,,$(LIB_LD)))

# GemARC (src/apps/gemarc.c, docs/gemarc.md): ARC archives listed,
# taken out and made.  Large-data, so its resource and its 55 KB of
# tables are far; the engine (arccodec.c, arcfile.c) is portable C that
# tests/host/test_gemarc.py runs on the host as well.  The stack holds
# the file selector's buffers and the paths Add files builds.
build/gemarc.rsc build/gemarcrsc.h: tools/gemarcrsc.py tools/rsc.py tools/aesref.py VERSION
	@mkdir -p build
	python3 tools/gemarcrsc.py build/gemarc.rsc build/gemarcrsc.h

# The emulator gate's disk (tests/emu/gemarc.py): SpartaDOS 3.2 on a 1 MB
# image, GemARC as the desktop so the shell runs it at once, and a real
# archive to open ([gemarc].archive).
SRC_GEMARC ?= $(shell python3 -c "import tomllib;print(tomllib.load(open('fixtures.toml','rb'))['gemarc']['archive'])" 2>/dev/null)
build/gemarc-test.atr: build/gem.xex build/gemarc.g4a build/gemarc.rsc build/lang.rsc tools/mkspdisk.py
	@test -n "$(SRC_SP32)" || { echo "no SpartaDOS fixture: set [spartados].disk_32 in fixtures.toml"; exit 1; }
	@test -n "$(SRC_GEMARC)" || { echo "no archive: set [gemarc].archive in fixtures.toml"; exit 1; }
	python3 tools/mkspdisk.py "$(SRC_SP32)" build/gem.xex $@ \
	    --sectors 8192 --name GEM.COM --boot GEM \
	    --add build/gemarc.g4a DESKTOP.PRG --add build/gemarc.rsc GEMARC.RSC \
	    --add build/lang.rsc LANG.RSC --add "$(SRC_GEMARC)" TEST.ARC

test-edit: build/ed_host build/ed_host6 build/edit-test.atr build/desktop.sym
	python3 tests/host/test_edit.py
	ED_HOST=build/ed_host6 python3 tests/host/test_edit.py
	python3 tests/emu/edit.py

test-gemarc: build/gemarc-test.atr build/arc_host build/arc_host6
	python3 tests/host/test_gemarc.py
	ARC_HOST=build/arc_host6 python3 tests/host/test_gemarc.py
	python3 tests/emu/gemarc.py

build/arc_host: src/apps/arccodec.c src/apps/arcfile.c src/apps/arccodec.h src/apps/arcfile.h tests/host/arc_host.c
	@mkdir -p build
	gcc -O1 -Wall -Wextra -I src/apps -o $@ src/apps/arccodec.c src/apps/arcfile.c tests/host/arc_host.c

# the same, by the 6502's path: the tables and the list in a simulated far bank
build/arc_host6: src/apps/arccodec.c src/apps/arcfile.c src/apps/arccodec.h src/apps/arcfile.h tests/host/arc_host.c
	@mkdir -p build
	gcc -O1 -Wall -Wextra -D__CALYPSI_TARGET_6502__ -I src/apps -o $@ src/apps/arccodec.c src/apps/arcfile.c tests/host/arc_host.c

build/appsld/arccodec.o build/appsld/arcfile.o build/appsld/gemarc.o: \
    src/apps/arccodec.h src/apps/arcfile.h
GEMARC_OBJS = $(G4A_LIB_LD) build/appsld/gemarc.o build/appsld/arcfile.o \
              build/appsld/arccodec.o
$(eval $(call g4a,gemarc,$(GEMARC_OBJS),2560,256,2048,,,$(LIB_LD)))

# EDIT (src/apps/edit.c, docs/edit.md): a small text editor, opened
# from the desktop's Show with Return.  Large-data, so the text (40 KB)
# and the Atari's glyphs are far; the text engine (edbuf.c) is portable C
# that tests/host/test_edit.py runs on the host as well.
build/edit.rsc build/editrsc.h: tools/editrsc.py tools/rsc.py tools/aesref.py VERSION
	@mkdir -p build
	python3 tools/editrsc.py build/edit.rsc build/editrsc.h

build/ed_host: src/apps/edbuf.c src/apps/edundo.c src/apps/edbuf.h tests/host/ed_host.c
	@mkdir -p build
	gcc -O1 -Wall -Wextra -I src/apps -o $@ src/apps/edbuf.c src/apps/edundo.c tests/host/ed_host.c

# the same, the 6502's way: the buffer far, read a page at a time
build/ed_host6: src/apps/edbuf.c src/apps/edundo.c src/apps/edbuf.h tests/host/ed_host.c
	@mkdir -p build
	gcc -O1 -Wall -Wextra -D__CALYPSI_TARGET_6502__ -I src/apps -o $@ src/apps/edbuf.c src/apps/edundo.c tests/host/ed_host.c

build/appsld/edbuf.o build/appsld/edit.o build/appsld/edops.o build/appsld/edundo.o: src/apps/edbuf.h src/apps/edit.h
EDIT_OBJS = $(G4A_LIB_LD) build/appsld/edit.o build/appsld/edops.o build/appsld/edbuf.o build/appsld/edundo.o
$(eval $(call g4a,edit,$(EDIT_OBJS),2560,256,2048,,,$(LIB_LD)))

# DISKUTIL (src/apps/diskutil.c, docs/disk-plan.md step 3): a disk
# formatted or copied whole, as TOS's desktop's one dialog does both.
# Large-data, so the copy's buffer and the resource are far; the file
# systems it lays are src/apps/mkfs.c, which test-mkfs runs on the host.
build/diskutil.rsc build/diskrsc.h: tools/diskrsc.py tools/rsc.py tools/aesref.py VERSION
	@mkdir -p build
	python3 tools/diskrsc.py build/diskutil.rsc build/diskrsc.h

build/appsld/diskutil.o build/appsld/mkfs.o build/appsld/diskops.o: src/apps/mkfs.h src/apps/diskops.h
DISKUTIL_OBJS = $(G4A_LIB_LD) build/appsld/diskutil.o build/appsld/diskops.o build/appsld/mkfs.o
$(eval $(call g4a,diskutil,$(DISKUTIL_OBJS),2560,256,2048,,,$(LIB_LD)))

# DUP (src/apps/dup.c, docs/disk-plan.md part two): DOS 2's disk menu in
# a GEM window, done by gem4xe -- the letters A to P, their questions and
# answers in a 40-column text window, the whole-disk ones through
# diskops.c as DISKUTIL's are.
build/dup.rsc build/duprsc.h: tools/duprsc.py tools/rsc.py tools/aesref.py VERSION
	@mkdir -p build
	python3 tools/duprsc.py build/dup.rsc build/duprsc.h

build/appsld/dup.o: src/apps/diskops.h src/apps/mkfs.h
DUP_OBJS = $(G4A_LIB_LD) build/appsld/dup.o build/appsld/diskops.o build/appsld/mkfs.o
$(eval $(call g4a,dup,$(DUP_OBJS),2560,256,2048,,,$(LIB_LD)))

# FUJINET (src/apps/fujinet.c, docs/fujinet-plan.md step 4): the
# FujiNet's hosts browsed and its drives filled, every frame through
# src/apps/fujicmd.c and Dsio.  Large-data, so the resource and the
# folder's entries are far; one source for both CPUs.
build/fujinet.rsc build/fujirsc.h: tools/fujirsc.py tools/rsc.py tools/aesref.py VERSION
	@mkdir -p build
	python3 tools/fujirsc.py build/fujinet.rsc build/fujirsc.h

build/appsld/fujinet.o: build/fujirsc.h src/apps/fujicmd.h
build/appsld/fujicmd.o: src/apps/fujicmd.h
FUJINET_OBJS = $(G4A_LIB_LD) build/appsld/fujinet.o build/appsld/fujicmd.o
$(eval $(call g4a,fujinet,$(FUJINET_OBJS),2560,256,2048,,,$(LIB_LD)))

# The calculator AS AN ACCESSORY: the same calc.o, the other main().
# The ST shipped one, and it is what the Desk menu is FOR -- a thing you
# want while you are using something else.  Large-data like the control
# panel, so CALC.RSC costs bank $$00 nothing.
CALCACC_OBJS = $(G4A_LIB_LD) build/appsld/calc.o build/appsld/calcacc.o
# 512 and 128: the map answers 384 bytes of bss -- which IS the stack,
# its statics having gone to far bss with the large data model -- and 20
# of bits.  256 + 512 + 128 is 896, four pages.
$(eval $(call g4a,calcacc,$(CALCACC_OBJS),512,128,384,,,$(LIB_LD)))

# The desktop (src/desk): a bigger near region than the gate application's,
# for the object trees a desktop keeps in bank $00, and DESKTOP.RSC beside
# it on the disk (tools/deskrsc.py; the icons from EmuTOS desk/icons.c
# through tools/iconconv.py, checked in like the font).  The milestone-3
# desktop (src/m16_desk.c: a line of help, R/X/Q) stays as the stand-in
# test-m16 drives the shell loop with.
# The near region is 15 pages: the direct page, the bss, the constants.
# The bss holds the desktop's globals (GLOBES, src/desk/desk.h: the screen
# tree, the window nodes, the icon records, ~2 KB) and its stack, which
# is the gate application's 256 bytes and more: the folder window's open
# -- the button, do_open, do_dopen, do_wopen, a call to the AES on top --
# ran 256 bytes out (phase 14, milestone 5).
#
# 640 is the desktop's stack and the low-water mark says ~300 bytes of it
# are ever used; 2944 of bss is what the rest of it measures.  For a
# while the stack was 896 and the bss 3200, because the honest numbers
# crashed -- which was never the desktop's doing: it is the emulator's
# SEI-shadow IRQ storm (tools/altirra/, patch 1), which paints the whole
# of bank $00, hardware registers and all, and which a couple of hundred
# bytes of layout anywhere is enough to trip or untrip.  THAT IS WHY THE
# NUMBERS HERE ARE THE MEASURED ONES AND NOT A DODGE: a dodge lasts
# until the next thing that moves the code, which phase 27 demonstrated
# by moving the storm from m19 into m18.  The desktop gates run against
# a patched emulator -- ALTIRRASDL=<build> -- and say so when they find
# the storm (tests/emu/m7_form.py storm_check).  docs/phase26.md.
#
# The pool is shared with DESKTOP.RSC (6226 bytes) and with GEMDOS's
# work area (src/sys/gemdos.c), which is why the desktop gates run a
# runner whose staging leaves the pool the room GEM.COM leaves it
# (build/m3desk.xex, above).
# COMPILED --data-model=large.  The desktop's resource is the largest
# single thing in the pool -- 4862 bytes resident, 6398 while it loads --
# and a program that holds 32-bit pointers is handed it in far memory
# instead (src/aes/rsrc.c).  That is what makes room for a second
# accessory beside it, and for the six the Desk box has slots for.
DESK_OBJS  = $(G4A_LIB_LD) build/deskld/desktop.o build/deskld/deskobj.o \
             build/deskld/deskwin.o build/deskld/deskfun.o \
             build/deskld/deskcmd.o
# Small now that the globals are far: the map answers 639 bytes of bss --
# which is the 640-byte stack and almost nothing else, G having moved to
# far bss -- and 30 of bits.  256 + 768 + 128 is 1152, five pages.
DESK_BSS   = 768
DESK_BITS  = 128
# The near region is page-rounded (src/sys/app.c app_load): DP + bss + bits.
# The next byte costs a page (test-m28: tools/memreport.py).
DESK_STACK = 640
DESK_H     = src/app/gem.h src/desk/desk.h build/deskrsc.h

build/deskld/%.o: src/desk/%.c $(DESK_H)
	@mkdir -p build/deskld
	$(CC) --code-model=large --data-model=large -O2 -I src -I src/app -I build -o $@ $<

$(eval $(call g4a,desktop,$(DESK_OBJS),$(DESK_BSS),$(DESK_BITS),$(DESK_STACK),,,$(LIB_LD)))
$(eval $(call g4a,m16_desk,$(G4A_LIB) build/app/m16_desk.o,$(APP_BSS),$(M16_BITS),$(APP_STACK)))

# HELLO.PRG (src/hello_app.c): the desktop's hello-world demo, shipped in
# \APPS\ in place of the M11 gate app -- a real window a user can open and
# close, not a fixture that flashes and exits (tools/mkdist.py).
$(eval $(call g4a,hello_app,$(G4A_LIB) build/app/hello_app.o,$(APP_BSS),$(APP_BITS),$(APP_STACK)))

tools/deskicons.py: tools/iconconv.py
	python3 tools/iconconv.py $(EMUTOS)/desk/icons.c $@

# VERSION is a prerequisite because the About box says it: 0.1.1 shipped
# with a resource built for 0.1, and the desktop gates found it a phase
# later, when the model (which reads VERSION) had every tree two bytes
# from where the stale file put it (docs/phase38.md).
# The desktop's colour icons (phase 89): gem4xe's own, drawn in
# tools/a8icons.py.  Shipped as GEM>DESKICON.RSC where there is room --
# every disk but the DOS 2 floppy -- and replaceable by a Falcon's.
build/deskicon.rsc: tools/deskiconrsc.py tools/a8icons.py tools/rsc.py tools/aesref.py
	python3 tools/deskiconrsc.py $@

build/desktop.rsc build/deskrsc.h build/prefs.rsc: tools/deskrsc.py tools/rsc.py tools/aesref.py tools/deskicons.py VERSION
	@mkdir -p build
	python3 tools/deskrsc.py build/desktop.rsc build/deskrsc.h build/prefs.rsc

# The GEM 8x8 system font, extracted from EmuTOS (GPL v2+) by fontconv.py.
# Checked in so the host reference reads the same bytes the target links.
build/font8x8.o: src/vdi/font8x8.c
	@mkdir -p build
	$(CC) $(CFLAGS) -o $@ $<

src/vdi/font8x8.c:
	python3 tools/fontconv.py $(EMUTOS)/bios/fnt_st_8x8.c $@

# The standard fill patterns -- dithers, OEM patterns, hatches -- extracted
# from EmuTOS's vdi_fill.c by patconv.py, likewise checked in.
build/fillpat.o: src/vdi/fillpat.c src/vdi/vdi.h
	@mkdir -p build
	$(CC) $(CFLAGS) -I src -o $@ $<

src/vdi/fillpat.c:
	python3 tools/patconv.py $(EMUTOS)/vdi/vdi_fill.c $@

# The VDI's sine table, from EmuTOS's vdi_gdp.c by sinconv.py: the GDPs
# draw every curve out of it, and tools/vdiref.py reads the generated file
# so the reference and the driver cannot disagree about a circle.
build/sintbl.o: src/vdi/sintbl.c src/vdi/vdi.h
	@mkdir -p build
	$(CC) $(CFLAGS) -I src -o $@ $<

src/vdi/sintbl.c:
	python3 tools/sinconv.py $(EMUTOS)/vdi/vdi_gdp.c $@

build/hello.elf: $(HELLO_OBJS) src/gem4xe.scm
	$(LD) src/gem4xe.scm $(HELLO_OBJS) -o $@ $(LIB) $(LDFLAGS) --list-file build/hello.map

build/m2.elf: $(M2_OBJS) src/gem4xe.scm
	$(LD) src/gem4xe.scm $(M2_OBJS) -o $@ $(LIB) $(LDFLAGS) --list-file build/m2.map

# _atari_entry, not __program_start: the stub must disable NMI/IRQ in emulation
# mode before the library startup's `xce`.  See src/crt_atari.s.
build/hello.xex: build/hello.elf
	python3 tools/mkxex.py $< $@ --entry _atari_entry

build/m3.elf: $(M3_OBJS) src/gem4xe.scm
	$(LD) src/gem4xe.scm $(M3_OBJS) -o $@ $(LIB) $(LDFLAGS) --list-file build/m3.map

build/m2.xex: build/m2.elf
	python3 tools/mkxex.py $< $@ --entry _atari_entry

build/m25.elf: $(M25_OBJS) src/gem4xe.scm
	$(LD) src/gem4xe.scm $(M25_OBJS) -o $@ $(LIB) $(LDFLAGS) --list-file build/m25.map

build/m25.xex: build/m25.elf
	python3 tools/mkxex.py $< $@ --entry _atari_entry

# The ANTIC device's own bench (tests/emu/bench_antic.py): m25's objects,
# the product's vdi.o on vdev_antic, with a runner that draws what the
# host asks and lets it count the frames.  Not a gate.
BENCHA_OBJS = $(subst build/m25_antic_vdi.o,build/bench_antic.o,$(M25_OBJS))
build/bench_antic.elf: $(BENCHA_OBJS) src/gem4xe.scm
	$(LD) src/gem4xe.scm $(BENCHA_OBJS) -o $@ $(LIB) $(LDFLAGS) --list-file build/bench_antic.map

build/bench_antic.xex: build/bench_antic.elf
	python3 tools/mkxex.py $< $@ --entry _atari_entry --syms build/bench_antic.sym

build/bench-antic.atr: build/bench_antic.xex
	@test -n "$(SRC_DOS)" || { echo "no DOS fixture: set [dos].sd_dos2 in fixtures.toml"; exit 1; }
	@rm -f $@
	python3 tools/mkdisk.py "$(SRC_DOS)" $< $@ BENCHA.COM $(DISK_DENSITY)

# How long the product floppies take to boot, split into the DOS and the
# first pass, the load and unpack, and the desktop (docs/phase56.md).
# ARGS=--profile says where the load's time goes.  Not a gate.
# G4BENCH as the desktop of a MyDOS disk (a DOS 2 one until phase 165), so the shell runs it straight
# after the boot (tests/emu/g4bench.py, docs/roadmap-0.9.md).
build/g4bench-boot.atr: build/gem.xex build/g4bench.g4a build/lang.rsc build/816.com
	@test -n "$(SRC_MYDOS)" || { echo "no MyDOS fixture: set [dos].mydos in fixtures.toml"; exit 1; }
	@rm -f $@
	python3 tools/mkdisk.py "$(SRC_MYDOS)" $< $@ AUTORUN.SYS --sweep --compact \
	    --add build/g4bench.g4a DESKTOP.PRG --add build/lang.rsc LANG.RSC \
	    --add build/816.com 816.COM

g4bench: build/g4bench-boot.atr build/g4bench.sym
	python3 tests/emu/g4bench.py $(ARGS)

bench-boot: build/gem-mydos.atr build/gem-sys.atr build/gem4xe-sys.car
	python3 tests/emu/bench_boot.py --sdx="$(SRC_SDX)" $(ARGS)

bench-antic: build/bench-antic.atr
	python3 tests/emu/bench_antic.py $(ARGS)

build/m25-boot.atr: build/m25.xex
	@test -n "$(SRC_DOS)" || { echo "no DOS fixture: set [dos].sd_dos2 in fixtures.toml"; exit 1; }
	@rm -f $@
	python3 tools/mkdisk.py "$(SRC_DOS)" $< $@ M25.COM $(DISK_DENSITY)

build/m30.elf: $(M30_OBJS) src/gem4xe.scm
	$(LD) src/gem4xe.scm $(M30_OBJS) -o $@ $(LIB) $(LDFLAGS) --list-file build/m30.map

build/m30.xex: build/m30.elf
	python3 tools/mkxex.py $< $@ --entry _atari_entry

# The printer gate's disk (test-m30).  SpartaDOS, not the DOS 2 floppy
# the other VDI milestones boot from, for one reason: the milestone
# WRITES, and a page in PostScript is 129 KB -- more than a DOS 2.5
# enhanced-density disk holds in total.  320 KB of SpartaDOS is where the
# two files fit, and it is the medium the product ships on anyway.
build/m30-boot.atr: build/m30.xex tools/mkspdisk.py tools/atr.py
	@test -n "$(SRC_SP32)" || { echo "no SpartaDOS fixture: set [spartados].disk_32 in fixtures.toml"; exit 1; }
	@rm -f $@
	python3 tools/mkspdisk.py "$(SRC_SP32)" $< $@ --name M30.COM $(SP_SECTORS)

build/m27.elf: $(M27_OBJS) src/gem4xe.scm
	$(LD) src/gem4xe.scm $(M27_OBJS) -o $@ $(LIB) $(LDFLAGS) --list-file build/m27.map

build/m27.xex: build/m27.elf
	python3 tools/mkxex.py $< $@ --entry _atari_entry --syms build/m27.sym

build/m24.elf: $(M24_OBJS) src/gem4xe.scm
	$(LD) src/gem4xe.scm $(M24_OBJS) -o $@ $(LIB) $(LDFLAGS) --list-file build/m24.map

build/m24.xex: build/m24.elf
	python3 tools/mkxex.py $< $@ --entry _atari_entry

build/gem.elf: $(GEM_OBJS) src/gem4xe.scm
	$(LD) src/gem4xe.scm $(GEM_OBJS) -o $@ $(LIB) $(LDFLAGS) --list-file build/gem.map \
	      --memories-expression "(layout #x010000 #x7fff)"

build/gem.xex: build/gem.elf
	python3 tools/mkxex.py $< $@ --entry _atari_entry --syms build/gem.sym

# There was a second GEM.COM, gem-dos2.xex, for the floppy that booted a
# DOS 2 (gem-boot.atr): the product less G4DOS's half of GEMDOS, to fit 720
# sectors.  That floppy went in phase 165 -- nobody runs DOS 2, people use
# MyDOS or SpartaDOS X, and it was a gate's disk the release never carried
# -- and every gate that booted it boots the MyDOS one (gem-mydos.atr)
# with the one GEM.COM.  GEM still runs under DOS 2; no disk is made for it.

# GEMDIAG.COM: GEM.COM with a mark before every start-up step and the
# console keys bisecting the two things only Altirra has ever run
# (src/sys/diag.h) -- for a machine no emulator has been near.  The same
# objects on the same layout; src/gem.c compiled once more with the marks
# in.  Not part of any disk: it is copied next to GEM.COM by hand.
DIAG_OBJS  = $(filter-out build/gem.o,$(GEM_OBJS)) build/gem_diag.o build/diag.o

build/gem_diag.o: src/gem.c src/sys/diag.h build/lang_rsc.h
	@mkdir -p build
	$(CC) $(CFLAGS) -DGEM_DIAG -I src -I build -o $@ $<

build/diag.o: src/sys/diag.c src/sys/diag.h src/sys/rapidus.h
	@mkdir -p build
	$(CC) $(CFLAGS) -I src -o $@ $<

build/gemdiag.elf: $(DIAG_OBJS) src/gem4xe.scm
	$(LD) src/gem4xe.scm $(DIAG_OBJS) -o $@ $(LIB) $(LDFLAGS) --list-file build/gemdiag.map \
	      --memories-expression "(layout #x010000 #x7fff)"

build/gemdiag.com: build/gemdiag.elf
	python3 tools/mkxex.py $< $@ --entry _atari_entry --syms build/gemdiag.sym

diag: build/gemdiag.com

# --syms lets the conformance harness find vdi_script by name instead of
# hard-coding an address that moves on every rebuild.
build/m3.xex: build/m3.elf
	python3 tools/mkxex.py $< $@ --entry _atari_entry --syms build/m3.sym

# The desktop gates' runner: the same code with the staging buffers cut
# to the few calls they stage (the prelude, the shell op, the pool
# probes) and the pool run up to where that staging starts, so the
# desktop and DESKTOP.RSC are loaded into a pool the size GEM.COM gives
# them rather than the conformance runner's half of the window.  One
# object differs, so the link is the same list with it swapped in.
M3DESK_SIZES = -D SCRIPT_WORDS=128 -D SCRATCH_BYTES=512 -D MAX_RESULTS=24
M3DESK_OBJS  = $(patsubst build/m3_vdi.o,build/m3desk_vdi.o,$(M3_OBJS))

build/m3desk_vdi.o: src/m3_vdi.c src/vbxe/vbxe.h src/vdi/vdi.h src/sys/irq.h src/sys/abi.h src/sys/app.h src/sys/cio.h src/sys/dos.h
	@mkdir -p build
	$(CC) $(CFLAGS) $(M3DESK_SIZES) -I src -o $@ $<

build/m3desk.elf: $(M3DESK_OBJS) src/gem4xe.scm
	$(LD) src/gem4xe.scm $(M3DESK_OBJS) -o $@ $(LIB) $(LDFLAGS) \
	      --list-file build/m3desk.map \
	      --memories-expression "(layout #x010000 #x78ff)"

build/m3desk.xex: build/m3desk.elf
	python3 tools/mkxex.py $< $@ --entry _atari_entry --syms build/m3desk.sym

# VSTRESS: gem4xe's Rapidus, interrupt, VBXE and pointer code and nothing
# else, looping with a counter on the screen -- for a real machine that
# freezes on the VBXE, to tell the hardware from the AES and the desktop
# (src/vstress.c, docs/vstress.md).  One build per mode, a DOS 2 floppy each
# that runs it at boot; the modes are listed at the top of the source.  Not a
# gate: it is for a real machine, and the emulator never freezes.
VSTRESS_OBJS = $(patsubst build/vbxe.o,build/vbxe-wd.o,$(filter-out build/m3_vdi.o,$(M3_OBJS)))

VSTRESS_MODES = P D N B C I W R F L S M G H Q
$(VSTRESS_MODES:%=build/vstress-%.o): build/vstress-%.o: src/vstress.c src/vbxe/vbxe.h src/vdi/vdi.h src/vdi/pointer.h src/sys/irq.h
	@mkdir -p build
	$(CC) $(CFLAGS) -D VS_MODE_$*=1 -I src -o $@ $<

# The VBXE driver with the blitter watchdog (src/vbxe/vbxe.c), for VSTRESS
# only: GEM.COM never has it.
build/vbxe-wd.o: src/vbxe/vbxe.c src/vbxe/vbxe.h
	@mkdir -p build
	$(CC) $(CFLAGS) -D BLIT_WATCHDOG=1 -I src -o $@ $<

$(VSTRESS_MODES:%=build/vstress-%.elf): build/vstress-%.elf: build/vstress-%.o $(VSTRESS_OBJS) src/gem4xe.scm
	$(LD) src/gem4xe.scm $(VSTRESS_OBJS) $< -o $@ $(LIB) $(LDFLAGS) --list-file build/vstress-$*.map

$(VSTRESS_MODES:%=build/vstress-%.xex): build/vstress-%.xex: build/vstress-%.elf
	python3 tools/mkxex.py $< $@ --entry _atari_entry

$(VSTRESS_MODES:%=build/vstress-%.atr): build/vstress-%.atr: build/vstress-%.xex
	@test -n "$(SRC_DD)" || { echo "no double-density DOS fixture: set [dos].dd_dos2 in fixtures.toml"; exit 1; }
	@rm -f $@
	python3 tools/mkdisk.py "$(SRC_DD)" $< $@ AUTORUN.SYS --sweep

# ...and the same test on G4DOS (src/fdos.s) as the disk's AUTORUN.SYS, which
# G4DOS's loader runs when there is no GEM.COM: no DOS 2, no SpartaDOS X and
# nothing from the U1MB's PBI BIOS, for a machine with those switched off
# (docs/vstress.md).
$(VSTRESS_MODES:%=build/vstress-%-g4.atr): build/vstress-%-g4.atr: build/vstress-%.xex build/fdos.elf build/fdboot.elf tools/mkspdisk.py tools/atr.py
	@rm -f $@
	python3 tools/mkspdisk.py --g4dos - $< $@ --name AUTORUN.SYS

vstress: build/vstress-P.atr build/vstress-D.atr build/vstress-N.atr \
         build/vstress-B.atr build/vstress-C.atr build/vstress-I.atr \
         build/vstress-W.atr build/vstress-R.atr build/vstress-F.atr build/vstress-L.atr \
         build/vstress-S.atr build/vstress-M.atr \
         build/vstress-G.atr build/vstress-H.atr build/vstress-Q.atr \
         $(VSTRESS_MODES:%=build/vstress-%-g4.atr)

# The runner outgrew a single-density disk (620 free sectors; the .xex
# alone wants more), so the fixture is converted to DOS 2.5 enhanced density
# on the way (tools/atr.py enhance()), and the program goes into the upper
# half FIRST -- the sectors a DOS 2.0 cannot reach -- so that every boot
# proves the fixture DOS reads them.  The same disk build serves the small
# programs too: one disk format, not one that works until the file grows.
DISK_DENSITY = --enhanced --high

# The disk also carries what the file layer's gate reads back through CIO
# (tests/emu/m12_file.py): a text fixture and a resource file built on
# the host (tools/mkrsc.py), so rsrc_load has something to load.  OUT.TXT
# is on it because the gate WRITES that name: the emulator's disk changes
# under the run while the image on the host does not, and the selector's
# listing is predicted from the image.  A file that is already there is
# overwritten, so the directory the selector reads is the one the host
# read -- with the name on both sides rather than neither.
# NOT LANG.RSC.  The runner's disks are what test-m12's file selector
# lists and what its far-heap accounting counts, and a tenth file
# overflows the selector's nine lines while the language resource in far
# memory moves the heap cursor by its own size -- both of which that gate
# measures.  test-m20 makes its own copies of this disk with the file
# added, removed and translated, which is the point there; every other
# gate runs on the English linked into the image (src/aes/lang.c).
DISK_FILES = --add tests/fixtures/test.txt TEST.TXT --add build/test.rsc TEST.RSC \
             --add tests/fixtures/out.txt OUT.TXT

# The applications the shell loop runs (docs/phase14.md, milestone 3): the
# desktop, and the gate application as the program the desktop launches.
# On the runner's disks for test-m16, on the product's because that is the
# product.
SHELL_FILES = --add build/m16_desk.g4a DESKTOP.PRG --add build/m11_app.g4a M11.PRG
SHELL_DEPS  = build/m16_desk.g4a build/m11_app.g4a
DESK_FILES  = --add build/desktop.g4a DESKTOP.PRG --add build/desktop.rsc DESKTOP.RSC \
              --add build/m11_app.g4a M11.PRG
DESK_DEPS   = build/desktop.g4a build/desktop.rsc build/prefs.rsc build/m11_app.g4a
# ONE FILE PER EXECUTABLE EXTENSION, on the desktop gate's disk only.
#
# The desktop marks five extensions as programs (src/desk/deskwin.c,
# win_exts) and the model has to agree about all five.  Until these were
# here it could not be wrong about them: no gate disk carried a .APP, a
# .TOS or a .TTP, so tools/deskref.py went on calling them documents and
# every gate stayed green -- the model and the target quietly disagreeing,
# which is the failure this project keeps a note about.
#
# They are TEXT, and that is deliberate rather than lazy.  The EXTENSION
# is the role, and it is all the desktop looks at when it picks an icon;
# the FORMAT is the loader's business, and it reads the file's magic and
# turns away anything that is not gem4xe's (src/sys/app.c, APP_E_MAGIC).
# So a document named .TOS gets a program's icon and is refused if anyone
# opens it, which is exactly the split the two layers are supposed to
# have.  Not on the product media: there they would be three lies.
DESK_EXTS   = --add tests/fixtures/test.txt SAMPLE.APP \
              --add tests/fixtures/test.txt SAMPLE.TOS \
              --add tests/fixtures/test.txt SAMPLE.TTP
# The two accessories (src/apps), on the media with room for them: the
# SpartaDOS floppy, the CF card, and test-m22's own disk.  A prerequisite
# list is expanded where it is written, so these live above every rule
# that names them.
# In a FOLDER, as the product has them: an application and its resource
# live together in \APPS\, and finding the resource from there is the
# thing test-m22 now covers (docs/phase29.md).
APP_FILES = --mkdir APPS \
            --add build/calc.g4a "APPS>CALC.PRG" --add build/calc.rsc "APPS>CALC.RSC" \
            --add build/clock.g4a "APPS>CLOCK.PRG" --add build/clock.rsc "APPS>CLOCK.RSC"
APP_DEPS  = build/calc.g4a build/calc.rsc build/clock.g4a build/clock.rsc \
            build/gemarc.g4a build/gemarc.rsc build/edit.g4a build/edit.rsc \
            build/diskutil.g4a build/diskutil.rsc build/dup.g4a build/dup.rsc \
            build/mines.g4a build/mines.rsc build/fujinet.g4a build/fujinet.rsc
# The gate accessory (src/m28_acc.c), in the system's own directory with
# the extension the AES looks for there: an accessory is not in \APPS\
# with the programs, because it is not one -- it is loaded once at
# start-up and outlives every program (src/aes/shel.c).
ACC_FILES = --add build/m28_acc.g4a M28.ACC
ACC_DEPS  = build/m28_acc.g4a
# The accessory the PRODUCT ships: the clock, in the system's own
# directory rather than \APPS\, because an accessory is not a program the
# desktop launches -- the AES loads it once at start-up and it outlives
# every program (src/aes/shel.c).
ACCP_DEPS = build/general.cpx build/general.rsc \
            build/color.cpx build/color.rsc \
            build/clockacc.g4a build/clock.rsc \
            build/cpanelacc.g4a build/cpanel.rsc \
            build/calcacc.g4a build/calc.rsc

# The large-data gate application (src/m29_big.c): the ONE object in the
# tree compiled --data-model=large, which is the model GACS's engine and
# RetroWP's are written to (docs/gacs.md).  Its own rule rather than the
# pattern rule, because $(CFLAGS) says small.
build/appld/m29_big.o: src/m29_big.c src/app/gem.h
	@mkdir -p build/appld
	$(CC) --code-model=large --data-model=large -O2 -I src -I src/app -o $@ $<
BIG_OBJS = $(G4A_LIB_LD) build/appld/m29_big.o
$(eval $(call g4a,m29_big,$(BIG_OBJS),1024,256,384,,,$(LIB_LD)))

# The AUTO-folder gate application (src/m34_auto.c), built TWICE from one
# source: one build ends with Ptermres and the shell must keep it, the
# other returns and the shell must give its memory back.  Both are
# --data-model=small, because an AUTO program is the plainest thing there
# is and the gate should not need the large-data kit to say so.
build/app/m34_auto.o: src/m34_auto.c src/app/gem.h
	@mkdir -p build/app
	$(CC) $(CFLAGS) -I src/app -DM34_RESIDENT -o $@ $<
build/app/m34_go.o: src/m34_auto.c src/app/gem.h
	@mkdir -p build/app
	$(CC) $(CFLAGS) -I src/app -o $@ $<
AUTO_RES_OBJS = $(G4A_LIB) build/app/m34_auto.o
AUTO_GO_OBJS  = $(G4A_LIB) build/app/m34_go.o
$(eval $(call g4a,m34_auto,$(AUTO_RES_OBJS),512,128,384,,))
$(eval $(call g4a,m34_go,$(AUTO_GO_OBJS),512,128,384,,))

# GENERAL.CPX (src/apps/general.c): the first real module -- the two
# settings the panel used to own, and the clock.  --data-model=large, so
# rs_load puts its resource in far memory and it costs bank $00 nothing
# beyond its near region, which is what a module wants to be.
build/general.rsc build/generalrsc.h: tools/generalrsc.py tools/rsc.py tools/aesref.py
	python3 tools/generalrsc.py build/general.rsc build/generalrsc.h
build/appsld/general.o: src/apps/general.c src/app/cpx.h src/app/gem.h build/generalrsc.h
	@mkdir -p build/appsld
	$(CC) --code-model=large --data-model=large -O2 -I src -I src/app -I build -o $@ $<
build/appsld/cpxmain.o: src/app/cpxmain.c src/app/cpx.h src/app/gem.h
	@mkdir -p build/appsld
	$(CC) --code-model=large --data-model=large -O2 -I src -I src/app -o $@ $<
GENERAL_OBJS = $(G4A_LIB_LD) build/appsld/cpxmain.o build/appsld/general.o
# 512/128 with a 256-byte stack: what its map says it uses -- the stack
# was the whole of its 1,024 bytes of bss -- because a module's near
# region is taken from the application pool for good, and QED needs the
# room (docs/phase69.md).  The stack is only the module's own frames at
# load: cpx_call runs on the panel's, and the AES serves a call on its own.
$(eval $(call g4a,general,$(GENERAL_OBJS),512,128,256,,,$(LIB_LD)))

# COLOR.CPX (src/apps/color.c): the screen's pens, 0.9's item 6.  Built as
# GENERAL.CPX is, and as small.
build/color.rsc build/colorrsc.h: tools/colorrsc.py tools/rsc.py tools/aesref.py
	python3 tools/colorrsc.py build/color.rsc build/colorrsc.h
build/appsld/color.o: src/apps/color.c src/app/cpx.h src/app/gem.h build/colorrsc.h
	@mkdir -p build/appsld
	$(CC) --code-model=large --data-model=large -O2 -I src -I src/app -I build -o $@ $<
COLOR_OBJS = $(G4A_LIB_LD) build/appsld/cpxmain.o build/appsld/color.o
$(eval $(call g4a,color,$(COLOR_OBJS),512,128,256,,,$(LIB_LD)))

# The control panel extension gate (src/m35_cpx.c): a module, built with
# the kit's cpx glue (src/app/cpxmain.c) exactly as any CPX would be.
# --data-model=small, because a module's data must be initialised by its
# own crt and the small model is the plainest way to show that working.
# --data-model=LARGE, and that is a REQUIREMENT rather than a choice:
# a module's entries are called through a vtable by the panel, so the two
# must agree about how wide a pointer argument is.  The panel is
# large-data (a `const GRECT *` is 32 bits there); built small, this
# module read the rectangle it was handed as a 16-bit address and drew
# in the top-left corner of the screen.  src/app/cpx.h says so and
# tests/host/test_cpx.py holds the Makefile to it.
build/appsld/m35_cpx.o: src/m35_cpx.c src/app/cpx.h src/app/gem.h
	@mkdir -p build/appsld
	$(CC) --code-model=large --data-model=large -O2 -I src -I src/app -o $@ $<
CPX_OBJS = $(G4A_LIB_LD) build/appsld/cpxmain.o build/appsld/m35_cpx.o
$(eval $(call g4a,m35_cpx,$(CPX_OBJS),1024,256,512,,,$(LIB_LD)))

# A .CPX is its 512-byte header and then the module (phase 133): the
# header from the .cpxh beside the source (tools/mkcpx.py), so the panel
# lists a module without running it.  The gate module goes out under two
# headers -- one module, two files -- because only the header says
# whether it is loaded at boot.
build/general.cpx: tools/mkcpx.py src/apps/general.cpxh build/general.g4a
	python3 tools/mkcpx.py src/apps/general.cpxh build/general.g4a $@
build/color.cpx: tools/mkcpx.py src/apps/color.cpxh build/color.g4a
	python3 tools/mkcpx.py src/apps/color.cpxh build/color.g4a $@
build/m35_cpx.cpx: tools/mkcpx.py src/m35_cpx.cpxh build/m35_cpx.g4a
	python3 tools/mkcpx.py src/m35_cpx.cpxh build/m35_cpx.g4a $@
build/m35_boot.cpx: tools/mkcpx.py src/m35_boot.cpxh build/m35_cpx.g4a
	python3 tools/mkcpx.py src/m35_boot.cpxh build/m35_cpx.g4a $@
build/m35_form.cpx: tools/mkcpx.py src/m35_form.cpxh build/m35_cpx.g4a
	python3 tools/mkcpx.py src/m35_form.cpxh build/m35_cpx.g4a $@

# The far-resource gate application (src/m33_farrsc.c), built TWICE from
# one source: --data-model=large, whose kit asks for far addresses, and
# --data-model=small, whose kit does not.  FARRSC.RSC is 42 KB against a
# 14 KB pool (tools/farrsc.py), so the first loads it far and the second
# must be refused (docs/far-trees.md).
build/farrsc.rsc build/farrsc.h: tools/farrsc.py tools/rsc.py tools/aesref.py
	@mkdir -p build
	python3 tools/farrsc.py build/farrsc.rsc build/farrsc.h
build/appld/m33_farrsc.o: src/m33_farrsc.c src/app/gem.h build/farrsc.h
	@mkdir -p build/appld
	$(CC) --code-model=large --data-model=large -O2 -I src -I src/app -I build -o $@ $<
build/app/m33_farrsc.o: src/m33_farrsc.c src/app/gem.h build/farrsc.h
	@mkdir -p build/app
	$(CC) $(CFLAGS) -I src/app -I build -o $@ $<
FARRSC_OBJS  = $(G4A_LIB_LD) build/appld/m33_farrsc.o
FARRSCS_OBJS = $(G4A_LIB) build/app/m33_farrsc.o
$(eval $(call g4a,m33_farrsc,$(FARRSC_OBJS),1024,256,384,,,$(LIB_LD)))
$(eval $(call g4a,m33s_farrsc,$(FARRSCS_OBJS),1024,256,384))

# The console gate application (src/m32_con.c): GEMDOS's character calls,
# its standard handles and Pterm, run through the shell loop by
# tests/emu/m32_con.py.  A small-data program like the first one, so its
# page of VT-52 is near constants: 1 KB of them.
M32_OBJS = $(G4A_LIB) build/app/m32_con.o
$(eval $(call g4a,m32_con,$(M32_OBJS),1024,1024,384,,))
# ...and the child it runs with Pexec (src/m32_kid.c).
$(eval $(call g4a,m32_kid,$(G4A_LIB) build/app/m32_kid.o,1024,256,384,,))

# The application whose far IMAGE is bigger than a bank (src/m31_huge.c).
# Nothing in this tree had one until GACS's GEM shell was linked for this
# machine, so the .G4A's u16 far fixup offsets and app_load's 16-bit
# size_t both sat undisturbed -- and neither would have said so.  Format 2
# and a chunked copy answer them; this is what proves it here rather than
# in another repository.  Four blocks of far CONSTANTS, because only bytes
# that are in the file grow the image.
build/m31_data.c: tools/m31data.py
	@mkdir -p build
	python3 tools/m31data.py $@
build/app/m31_data.o: build/m31_data.c
	@mkdir -p build/app
	$(CC) --code-model=large --data-model=large -O2 -I src -o $@ $<
build/app/m31_huge.o: src/m31_huge.c src/app/gem.h
	@mkdir -p build/app
	$(CC) --code-model=large --data-model=large -O2 -I src -I src/app -o $@ $<
HUGE_OBJS = $(G4A_LIB_LD) build/app/m31_huge.o build/app/m31_data.o
$(eval $(call g4a,m31_huge,$(HUGE_OBJS),1024,256,384,,,$(LIB_LD),2,1))

build/test.rsc: tools/mkrsc.py tools/rsc.py tools/aesref.py
	@mkdir -p build
	python3 tools/mkrsc.py $@

# The selector's second drive: the fixture DOS disk with fifteen small
# files on it, D2: when test-m12 boots (tools/mkfsdisk.py).
build/m12-d2.atr: tools/mkfsdisk.py tools/atr.py
	@test -n "$(SRC_DOS)" || { echo "no DOS fixture: set [dos].sd_dos2 in fixtures.toml"; exit 1; }
	@rm -f $@
	python3 tools/mkfsdisk.py "$(SRC_DOS)" $@

# The runner's disk is DOUBLE density, and that is why the gates type an
# L before the name.  The single-density fixture's DOS boots to a command
# prompt (nicer to drive) but its 1040 enhanced sectors held the runner
# with nothing to spare -- 117 KB of program on a 128 KB disk -- and the
# boot code it carries cannot read a double-density disk at all: written
# onto one, it stops at BOOT ERROR.  The double-density fixture's DOS
# boots its own disk, gives the familiar DOS 2 menu, and leaves 190
# sectors free, so the runner has 48 KB to grow into.  L is that menu's
# BINARY LOAD, and the file is called M3 with no extension so that the
# three keys after it are the ones every gate already typed.
# The shell gate (test-m16) runs on the SpartaDOS disk, whose size is
# ours to choose (tools/mkspdisk.py --sectors).
build/m3-boot.atr: build/m3.xex tests/fixtures/test.txt tests/fixtures/out.txt build/test.rsc
	@test -n "$(SRC_DD)" || { echo "no double-density DOS fixture: set [dos].dd_dos2 in fixtures.toml"; exit 1; }
	@rm -f $@
	python3 tools/mkdisk.py "$(SRC_DD)" $< $@ M3 --sweep $(DISK_FILES)

# The product disks: the system with the desktop beside it, one per DOS,
# and both of them boot into it with nothing typed.
#
# The DOS 2 one is DOUBLE density.  Single density does not hold GEM.COM
# at all and enhanced holds it with three sectors to spare, which left no
# room for the DOS's own shell -- and a DOS with no shell to return to
# dies when GEM hands the machine back.  720 sectors of 253 bytes hold
# the system, DOS.SYS, DUP.SYS and the rest for applications, which is
# what makes the disk a place to keep them rather than one program.
# M11.PRG -- the demonstration program -- is NOT on this one: 180 KB is
# the tightest medium gem4xe ships on, and by the time the desktop could
# save a layout (phase 25) the demo was the difference between having
# room for somebody's own program and not.  The SpartaDOS floppy and the
# CF card both carry it.  The program
# is named AUTORUN.SYS because that is what the DOS runs at boot, and
# --sweep takes everything but the DOS off the fixture, which was
# somebody's magazine disk (docs/shipping.md, section 2).
# THE CARTRIDGE (docs/cartridge.md): the bootstrap, linked at $A000 as a
# raw 8 KB bank, and packed into an AtariMax 1 Mbit .car.  It is one bank
# today -- the thing that proves the format and the boot path before the
# CPU switch and the staging go on top of it.
build/cart.o: src/cart.s
	@mkdir -p build
	$(AS) -o $@ $<

build/cart.elf: build/cart.o src/cart.scm
	$(LD) src/cart.scm $< -o $@ --list-file build/cart.map \
	    --memories-expression "(cart-layout)"

# The Makefile is a prerequisite here because the payload is named on
# the COMMAND LINE: adding --test-banks changed the recipe and nothing
# else, so make had nothing to notice and the gate staged 16 KB of
# erased flash and called it a pass.
build/cartd.o: src/cartd.s
	@mkdir -p build
	$(AS) -o $@ $<

build/cartd.elf: build/cartd.o src/cartd.scm
	$(LD) src/cartd.scm $< -o $@ --list-file build/cartd.map \
	    --memories-expression "(cartd-layout)"

# The floppies' DOS, G4DOS (src/fdos.s, docs/fdos.md): G4DOS.SYS at
# $0700, and the boot sectors that load it (src/fdboot.s).
build/fdos.o: src/fdos.s
	@mkdir -p build
	$(AS) -o $@ $<
build/fdboot.o: src/fdboot.s
	@mkdir -p build
	$(AS) -o $@ $<
build/fdos.elf: build/fdos.o src/fdos.scm
	$(LD) src/fdos.scm $< -o $@ --list-file build/fdos.map \
	    --memories-expression "(fdos-layout)"
# G4DOS's shell, SHELL.SYS (src/shell, docs/g4dos-plan.md step 4): the
# DOS's commands at a prompt, what G4DOS runs when a disk has nothing else
# to boot and what DOSVEC comes back to.  A 65C816 program in bank $00
# alone, so the small code and data models -- and its own build of the
# engine and the commands, which GEM.COM has in the large code model.
SH_CFLAGS = --code-model=small --data-model=small -O2 -I src -I src/sys
SH_OBJS   = build/sh/shstart.o build/sh/shell.o build/sh/doscmd.o build/sh/sdfs.o

build/sh/shstart.o: src/shell/shstart.s
	@mkdir -p build/sh
	$(AS) --code-model=small --data-model=small -o $@ $<

build/sh/shell.o: src/shell/shell.c src/sys/doscmd.h src/sys/sdfs.h src/portab.h src/sys/runnote.h
	@mkdir -p build/sh
	$(CC) $(SH_CFLAGS) -o $@ $<

build/sh/doscmd.o: src/sys/doscmd.c src/sys/doscmd.h src/sys/sdfs.h src/portab.h
	@mkdir -p build/sh
	$(CC) $(SH_CFLAGS) -o $@ $<

build/sh/sdfs.o: src/sys/sdfs.c src/sys/sdfs.h src/portab.h
	@mkdir -p build/sh
	$(CC) $(SH_CFLAGS) -o $@ $<

build/shell.elf: $(SH_OBJS) src/shell/shell.scm
	$(LD) src/shell/shell.scm $(SH_OBJS) -o $@ clib-sc-sd.a --rtattr exit=simplified \
	    --cstartup g4sh --list-file build/shell.map

build/shell.sys: build/shell.elf tools/mkxex.py
	python3 tools/mkxex.py $< $@ --entry __program_start --syms build/shell.sym

build/fdboot.elf: build/fdboot.o src/fdos.scm
	$(LD) src/fdos.scm $< -o $@ --list-file build/fdboot.map \
	    --memories-expression "(fdboot-layout)"
# Phase 163: the stub that runs a plain Atari program after GEM on DOS 2
# and MyDOS (src/run8.s, docs/run8-plan.md step 2), linked at $0400 and
# carried by GEM.COM as a C array
build/run8.o: src/run8.s
	@mkdir -p build
	$(AS) -o $@ $<
build/run8.elf: build/run8.o src/run8.scm
	$(LD) src/run8.scm $< -o $@ --list-file build/run8.map \
	    --memories-expression "(run8-layout)"
build/run8_stub.h: build/run8.elf tools/run8stub.py tools/mkxex.py
	python3 tools/run8stub.py $< $@
# test-fdosw's program: CIO driven at G4DOS's write side (tests/emu/fdwtest.s)
build/fdwtest.o: tests/emu/fdwtest.s
	@mkdir -p build
	$(AS) -o $@ $<
build/fdwtest.elf: build/fdwtest.o src/fdos.scm
	$(LD) src/fdos.scm $< -o $@ --list-file build/fdwtest.map \
	    --memories-expression "(fdwtest-layout)"
# test-fdswap's (tests/emu/fdswap.s): D3: listed, its disk changed, listed
# again -- G4DOS must not answer from the other disk's map page.
build/fdswap.o: tests/emu/fdswap.s
	@mkdir -p build
	$(AS) -o $@ $<
build/fdswap.elf: build/fdswap.o src/fdos.scm
	$(LD) src/fdos.scm $< -o $@ --list-file build/fdswap.map \
	    --memories-expression "(fdwtest-layout)"

# The step-two image: a pattern in the payload banks, which is what the
# staging half of test-m37 checks.
build/gem4xe.car: build/cart.elf tools/mkcar.py tools/mkxex.py Makefile
	python3 tools/mkcar.py $< $@ --test-banks 2

# ...and the step-three one: a read-only D1: with files on it, which the
# CIO half of test-m37 opens and reads back.
build/gem4xe-d1.car: build/cart.elf build/cartd.elf tools/mkcar.py \
                     tests/fixtures/test.txt tools/mkxex.py Makefile
	python3 tools/mkcar.py build/cart.elf $@ --dev build/cartd.elf \
	    --file HELLO.TXT tests/fixtures/test.txt \
	    --file OUT.TXT tests/fixtures/out.txt

# ...and the step-four one, which is the product: the whole system on the
# cartridge's D1:, so that one file boots into the desktop with nothing
# typed and nothing else to find.  The file list is tools/mkdist.py's
# SYSTEM -- the release's own loose system/ folder -- and not a list of
# its own, because a second list of what ships is a bug this tree has
# already had four times (tools/mkcar.py, system()).
CART_FILES := $(shell python3 tools/mkcar.py --sources)
build/gem4xe-sys.car: build/cart.elf build/cartd.elf $(CART_FILES) \
                      tools/mkcar.py tools/mkdist.py tools/mkxex.py Makefile
	python3 tools/mkcar.py build/cart.elf $@ --dev build/cartd.elf --system

# The system on MyDOS 4.50, as AUTORUN.SYS beside the DOS's own files --
# not a product disk (MyDOS's licence has not been checked, so it stays
# home like the DOS 2 one) but the gate that keeps MyDOS working: it lost
# twelve bytes of the far image for as long as the product floppies have
# existed, and the cause was bank $01's first page (src/gem4xe.scm).
# --compact because the fixture's directory was full before the sweep.
build/gem-mydos.atr: build/gem.xex build/desktop.g4a build/desktop.rsc.sq build/lang.rsc.sq build/816.com
	@test -n "$(SRC_MYDOS)" || { echo "no MyDOS fixture: set [dos].mydos in fixtures.toml"; exit 1; }
	@rm -f $@
	python3 tools/mkdisk.py "$(SRC_MYDOS)" $< $@ AUTORUN.SYS --sweep --compact \
	    $(DOS2_FILES)

# A MyDOS floppy to put beside the cartridge: the DOS and nothing but a
# HELLO.TXT whose contents are NOT the ROM's, so that which one a read
# gets says which layer of the overlay won (tests/emu/m37_cart.py).
build/cart-floppy.atr: tests/fixtures/out.txt
	@test -n "$(SRC_MYDOS)" || { echo "no MyDOS fixture: set [dos].mydos in fixtures.toml"; exit 1; }
	@rm -f $@
	python3 tools/mkdisk.py "$(SRC_MYDOS)" $< $@ HELLO.TXT --sweep --compact

build/816.com: tools/mk816.py
	@mkdir -p build
	python3 tools/mk816.py $@

# The DOS 2 floppy carries the SYSTEM and the clock accessory, and no
# applications: a DOS 2 disk has no directories, so \APPS\ cannot exist
# on it, and the calculator and the clock live on the install disk and
# the card (docs/shipping.md section 1).  The system got a third smaller
# when its far image started travelling packed (tools/mkxex.py), which
# is what gave this disk its DOS shell back, the documented GEM4XE.CFG
# and the accessory, with a hundred-odd sectors left over --
# tests/emu/product_boot.py holds a floor of 80, so that the smallest
# disk is still somewhere a person can put a program of their own.
# GEM4XE.CFG as it ships: every setting commented out, so that finding
# the file is finding its documentation.  Translated to the Atari's EOL
# ($9B) on the way to the disk -- src/sys/config.c reads CR, LF and EOL
# alike, but a file that a DOS editor opens should already be in the
# form that editor writes.
build/gem4xe.cfg: dist/gem4xe.cfg
	@mkdir -p build
	python3 -c "import sys; \
	    open(sys.argv[2],'wb').write(open(sys.argv[1],'rb').read() \
	        .replace(b'\r\n', b'\n').replace(b'\n', b'\x9b'))" $< $@

# ...and the safe-mode one the ANTIC gate boots with, which is the same
# file with the one line uncommented.
# What a user writes at the DOS prompt when the VBXE's output is not
# something their monitor will show: the one line docs/guide.md gives.
# Until phase 144 it was the whole template with that line uncommented,
# eighteen sectors, and the shipped floppy has seventeen to spare -- a
# user could not have copied it there either.  The template must still
# name the key.
build/safe.cfg: dist/gem4xe.cfg
	@mkdir -p build
	python3 -c "import sys; \
	    assert b'# VIDEO=AUTO' in open(sys.argv[1],'rb').read(); \
	    open(sys.argv[2],'wb').write(b'VIDEO=ANTIC\x9b')" $< $@

# ...and the one test-cf-dosclock boots with: CLOCK=DOS, so that the
# SpartaDOS X kernel is the clock even on a machine that has the chip.
build/dosclock.cfg: dist/gem4xe.cfg
	@mkdir -p build
	python3 -c "import sys; \
	    open(sys.argv[2],'wb').write(open(sys.argv[1],'rb').read() \
	        .replace(b'# CLOCK=AUTO', b'CLOCK=DOS') \
	        .replace(b'\r\n', b'\n').replace(b'\n', b'\x9b'))" $< $@

# ...and the one test-cf-bankslow boots with: BANKWINDOW=SLOW, so that
# $4000-$7FFF is back on the motherboard bus while SpartaDOS X banks there.
build/bankslow.cfg: dist/gem4xe.cfg
	@mkdir -p build
	python3 -c "import sys; \
	    open(sys.argv[2],'wb').write(open(sys.argv[1],'rb').read() \
	        .replace(b'# BANKWINDOW=FAST', b'BANKWINDOW=SLOW') \
	        .replace(b'\r\n', b'\n').replace(b'\n', b'\x9b'))" $< $@

# The files a disk that boots MyDOS carries beside it, as AUTORUN.SYS's
# company: the system and nothing else.  The DOS's own DUP.SYS stays: it
# is what GEM returns to when it quits.  Squeezed resources, from the days
# of a 720-sector DOS 2 floppy (phases 152 and 163); they cost nothing.
DOS2_FILES = --add build/desktop.g4a DESKTOP.PRG --add build/desktop.rsc.sq DESKTOP.RSC \
	     --add build/lang.rsc.sq LANG.RSC --add build/816.com 816.COM
# DESKTOP.RSC squeezed, 28 sectors to 11, for the disks DOS2_FILES makes:
# the floppy that boots a DOS 2 had 1 sector left of its floor of 6 once
# the desktop could move by name (phase 152).  The AES unpacks it as it
# fills the desktop's resource cache (src/aes/rsrc.c, rc_fill).
build/desktop.rsc.sq: build/desktop.rsc tools/squeeze.py tools/mkg4a.py
	python3 tools/squeeze.py $< $@
# ...and LANG.RSC, 10 sectors to 5, when the plain-program stub took the
# floppy under its floor again (phase 163).  The AES unpacks it as it
# reads it (src/aes/lang.c, lang_unsqueeze).
build/lang.rsc.sq: build/lang.rsc tools/squeeze.py tools/mkg4a.py
	python3 tools/squeeze.py $< $@
# The MyDOS disk with a GEM4XE.CFG of the safe-mode line: what a user
# writes from the DOS prompt when the VBXE's output is not something
# their monitor will show (tests/emu/m26_fallback.py).  On the DOS 2
# floppy until phase 165.
build/gem-antic.atr: build/gem.xex build/desktop.g4a build/desktop.rsc.sq build/lang.rsc.sq build/816.com build/safe.cfg
	@test -n "$(SRC_MYDOS)" || { echo "no MyDOS fixture: set [dos].mydos in fixtures.toml"; exit 1; }
	@rm -f $@
	python3 tools/mkdisk.py "$(SRC_MYDOS)" $< $@ AUTORUN.SYS --sweep --compact \
	    $(DOS2_FILES) --add build/safe.cfg GEM4XE.CFG

# The pictures' disk (make shots): SpartaDOS 3.2 booting the card's layout,
# the system and the applications, so that \APPS\ and the Desk menu's Clock
# can be photographed.  It was the SpartaDOS 3.2 product floppy's layout
# too, until that floppy was retired after phase 42: the installer is
# SpartaDOS X's, and a machine with a drive to install onto has SpartaDOS X
# in its flash (docs/media.md).
SP_LAYOUT = --name "GEM>GEM.COM" --boot "CD >GEM|GEM" --mkdir GEM \
	    --add build/desktop.g4a "GEM>DESKTOP.PRG" \
	    --add build/desktop.rsc "GEM>DESKTOP.RSC" \
	    --add build/prefs.rsc "GEM>PREFS.RSC" \
	    --add build/deskicon.rsc "GEM>DESKICON.RSC" \
	    --add build/lang.rsc "GEM>LANG.RSC" \
	    --add build/816.com "GEM>816.COM" \
	    --add build/gem4xe.cfg "GEM>GEM4XE.CFG"
SP_APPS   = --mkdir APPS \
	    --add build/clockacc.g4a "GEM>CLOCK.ACC" \
	    --add build/clock.rsc "GEM>CLOCK.RSC" \
	    --add build/cpanelacc.g4a "GEM>CONTROL.ACC" \
	    --add build/cpanel.rsc "GEM>CPANEL.RSC" \
	    --add build/calcacc.g4a "GEM>CALC.ACC" \
	    --add build/calc.rsc "GEM>CALC.RSC" \
	    --add build/general.cpx "GEM>GENERAL.CPX" \
	    --add build/general.rsc "GEM>GENERAL.RSC" \
	    --add build/m35_cpx.cpx "GEM>TEST.CPX" \
	    --add build/color.cpx "GEM>COLOR.CPX" \
	    --add build/color.rsc "GEM>COLOR.RSC" \
	    --add build/m35_form.cpx "GEM>FORM.CPX" \
	    --add build/calc.g4a "APPS>CALC.PRG" --add build/calc.rsc "APPS>CALC.RSC" \
	    --add build/clock.g4a "APPS>CLOCK.PRG" --add build/clock.rsc "APPS>CLOCK.RSC"
SP_DEPS   = build/gem.xex build/deskicon.rsc build/lang.rsc build/816.com build/gem4xe.cfg $(DESK_DEPS) $(APP_DEPS) $(ACCP_DEPS) build/m35_cpx.cpx build/m35_form.cpx build/general.cpx build/general.rsc tools/mkspdisk.py tools/atr.py

build/gem-shots.atr: $(SP_DEPS)
	@test -n "$(SRC_SP32)" || { echo "no SpartaDOS fixture: set [spartados].disk_32 in fixtures.toml"; exit 1; }
	@rm -f $@
	python3 tools/mkspdisk.py "$(SRC_SP32)" $< $@ $(SP_SECTORS) $(SP_LAYOUT) $(SP_APPS)

# EDIT's gate disk (tests/emu/edit.py): the product SpartaDOS disk, as
# test-m41 tours it (below SP_DEPS: a prerequisite list is expanded
# where it is written), with EDIT in \APPS\; the gate adds the documents.
# 2816 sectors, not SP_SECTORS' 2560: the documents include BIG.TXT,
# 40,000 bytes to be over EDIT's 32 KB, and with GEM.COM and the desktop
# grown (phase 152) 2560 left it two sectors short.
build/edit-test.atr: $(SP_DEPS) build/edit.g4a build/edit.rsc
	@test -n "$(SRC_SP32)" || { echo "no SpartaDOS fixture: set [spartados].disk_32 in fixtures.toml"; exit 1; }
	@rm -f $@
	python3 tools/mkspdisk.py "$(SRC_SP32)" $< $@ --sectors 2816 $(SP_LAYOUT) $(SP_APPS) \
	    --add build/edit.g4a "APPS>EDIT.PRG" --add build/edit.rsc "APPS>EDIT.RSC"

# The accessory slots' and windows' gate's disk (test-m45): the product
# system and SEVEN copies of the window gate accessory, and nothing else
# in \GEM\ that is an accessory -- six slots, so the seventh must be
# turned away (docs/phase103.md).
ACC45_FILES = $(foreach n,1 2 3 4 5 6 7,--add build/m45_acc.g4a "GEM>A$(n).ACC")
build/m45-boot.atr: build/gem.xex build/deskicon.rsc build/lang.rsc build/816.com build/gem4xe.cfg $(DESK_DEPS) build/m45_acc.g4a tools/mkspdisk.py tools/atr.py
	@test -n "$(SRC_SP32)" || { echo "no SpartaDOS fixture: set [spartados].disk_32 in fixtures.toml"; exit 1; }
	@rm -f $@
	python3 tools/mkspdisk.py "$(SRC_SP32)" $< $@ $(SP_SECTORS) $(SP_LAYOUT) $(ACC45_FILES)

# The persistence gate's disk (test-m36): the product disk, plus a
# GENERAL.CFG that says what a person saved LAST time.  The bytes are the
# module's own (src/apps/general.c: a mark, the double-click rate, the
# sub-menu delay) and they are deliberately NOT the AES's defaults, so
# the gate cannot pass by a machine that restored nothing.
build/general.cfg: tools/mkgencfg.py
	python3 tools/mkgencfg.py $@
build/m36-boot.atr: $(SP_DEPS) build/general.cfg
	@test -n "$(SRC_SP32)" || { echo "no SpartaDOS fixture: set [spartados].disk_32 in fixtures.toml"; exit 1; }
	@rm -f $@
	python3 tools/mkspdisk.py "$(SRC_SP32)" $< $@ $(SP_SECTORS) $(SP_LAYOUT) $(SP_APPS) \
	    --add build/general.cfg "GEM>GENERAL.CFG"

# The CF card: an APT table and two SDFS partitions, with the system in
# \GEM\ and the demonstration application in \APPS\ -- the install
# layout of docs/shipping.md section 4, on the volume it was written for.
# It needs no fixture: unlike a floppy, a card carries no DOS of its own,
# because SpartaDOS X boots from U1MB flash and the U1MB's PBI BIOS --
# from the same flash -- reads the APT table and mounts the partitions as
# D1: and D2: before any DOS runs.  No SIDE.SYS, no driver on the card.
# tools/apt.py writes the table, tests/host/test_apt.py checks it against
# the rules Altirra's own parser applies, and test-cf boots it.
build/gem-cf.img: build/gem.xex build/desktop.g4a build/desktop.rsc build/prefs.rsc build/deskicon.rsc build/hello_app.g4a build/g4bench.g4a \
                  build/lang.rsc build/gem4xe.cfg build/816.com $(APP_DEPS) $(ACCP_DEPS) tools/mkcf.py tools/apt.py tools/atr.py \
                  $(QED_IF_BUILT)
	@rm -f $@
	python3 tools/mkcf.py $@

# The same card with CLOCK=DOS in its GEM4XE.CFG.  The emulated U1MB and
# SIDE 2 both carry the chip, so on the card above the DOS is never
# asked; this one makes src/sys/clock.c ask it, which is what a machine
# with neither -- an Antonia and an IDE Plus 2 -- does on its own.
build/gem-cf-dosclock.img: build/gem-cf.img build/dosclock.cfg
	@rm -f $@
	python3 tools/mkcf.py $@ --cfg build/dosclock.cfg

# The same card with BANKWINDOW=SLOW: the U1MB's SpartaDOS X, USE BANKED,
# switching its banks into $4000-$7FFF while the Rapidus leaves that
# window on the motherboard bus (src/sys/rapidus.c, rapidus_slow_bank).
build/gem-cf-bankslow.img: build/gem-cf.img build/bankslow.cfg
	@rm -f $@
	python3 tools/mkcf.py $@ --cfg build/bankslow.cfg

# The same card in the shape an SD card takes in a SubCart or an AVGCART:
# a 64 MB FAT32 partition first (the cart's own browser reads it), the
# APT table and the two partitions after it.  The cart's SIDE 2
# emulation hands the whole card to the U1MB's PBI BIOS, so the boot is
# test-cf's; test-sd runs it on this image.  Needs mkfs.fat (dosfstools),
# so it is `make sd`, not part of `all`.  GEMDIAG.COM rides along: the
# card is what goes to a real machine (docs/phase39.md).
sd: build/gem-sd.img
build/gem-sd.img: build/gem-cf.img build/gemdiag.com
	@rm -f $@
	python3 tools/mkcf.py $@ --fat 64 --add build/gemdiag.com "GEM>GEMDIAG.COM"

# The release floppy: the card's system partition on a double-sided
# double-density SDFS disk, and NO DOS -- it boots under the SpartaDOS X
# in a cartridge or in U1MB flash, which is the one DOS that lives in the
# machine rather than on the disk, so the disk is gem4xe's to give away
# where a DOS 2 or MyDOS one is not.  Needs no fixture to build; test-boot boots
# it when [spartados].sdx_cart names a cartridge.
build/gem-sys.atr: build/gem.xex build/desktop.g4a build/desktop.rsc build/prefs.rsc build/deskicon.rsc \
                   build/lang.rsc build/gem4xe.cfg build/816.com tools/mkfloppy.py tools/mkcf.py tools/atr.py \
                   build/fdos.elf build/fdboot.elf build/shell.sys
	@rm -f $@
	python3 tools/mkfloppy.py $@

# Control panel step 4's gate disk (test-m59): the system floppy -- G4DOS
# and no SpartaDOS, the DOS new gates use -- with the control panel,
# General (boot-initialised) and the gate's own module as TEST.CPX -- and
# as EXTRA.CPZ, a module deactivated, for Activate (phase 141).
CPX4_ADDS = --add build/cpanelacc.g4a 'GEM>CONTROL.ACC' --add build/cpanel.rsc 'GEM>CPANEL.RSC' \
            --add build/general.cpx 'GEM>GENERAL.CPX' --add build/general.rsc 'GEM>GENERAL.RSC' \
            --add build/m35_cpx.cpx 'GEM>TEST.CPX' --add build/m35_form.cpx 'GEM>EXTRA.CPZ'
build/cpx4.atr: build/gem.xex build/desktop.g4a build/desktop.rsc build/prefs.rsc build/deskicon.rsc \
                build/lang.rsc build/gem4xe.cfg build/816.com tools/mkfloppy.py tools/mkcf.py tools/atr.py \
                build/fdos.elf build/fdboot.elf build/shell.sys \
                build/cpanelacc.g4a build/cpanel.rsc build/general.cpx build/general.rsc build/m35_cpx.cpx \
                build/m35_form.cpx
	@rm -f $@
	python3 tools/mkfloppy.py $@ $(CPX4_ADDS)

# An appliance (docs/g4dos-plan.md, step 1): the system less the desktop,
# EDIT in its place -- the disk test-fdosapp boots straight into a program.
build/gem-appliance.atr: build/gem.xex build/edit.g4a build/edit.rsc build/lang.rsc build/gem4xe.cfg \
                         build/816.com tools/mkfloppy.py tools/mkcf.py tools/atr.py build/fdos.elf build/fdboot.elf
	@rm -f $@
	python3 tools/mkfloppy.py $@ --app build/edit.g4a --add build/edit.rsc 'GEM>EDIT.RSC'

# ...and its other half: the applications and the desk accessory, with an
# INSTALL.BAT of their own and no AUTOEXEC.BAT, because it is not a boot
# disk (tools/mkfloppy.py, docs/media.md).  No DOS, so it travels too.
build/gem-apps.atr: build/hello_app.g4a build/g4bench.g4a $(APP_DEPS) $(ACCP_DEPS) tools/mkfloppy.py tools/mkcf.py tools/atr.py
	@rm -f $@
	python3 tools/mkfloppy.py --apps $@

# QED, the ST's GEM text editor (0.9, item 5).  It is built in its own
# tree -- the port, slaapliedje/qed-gem4xe, whose QED sources are QED's
# and whose terms are QED's -- and taken from there: QED is the port's
# checkout (its gem4xe/ directory), built with `make` in it.  Its NOTICE
# travels as QED.TXT with the two licence texts it names (tools/mkcf.py,
# QED).  The card takes QED when it has been built and does without when
# it has not, so a tree with no port still builds and tests; the release
# wants it, and says how to get it.
QED ?= $(HOME)/dev/qed/gem4xe
QED_FILES = build/qed/QED.PRG build/qed/QED.RSC build/qed/QED.TXT \
            build/qed/QEDLGPL.TXT build/qed/QEDAPACH.TXT
QED_IF_BUILT = $(if $(wildcard $(QED)/build/QED.G4A),$(QED_FILES))

build/qed/QED.PRG: $(wildcard $(QED)/build/QED.G4A)
	@test -f $(QED)/build/QED.G4A || { echo "$(QED)/build/QED.G4A: not there -- build QED first: make -C $(QED) (the port, slaapliedje/qed-gem4xe), or set QED="; exit 1; }
	@mkdir -p build/qed
	cp $(QED)/build/QED.G4A $@
build/qed/QED.RSC: build/qed/QED.PRG
	cp $(QED)/build/QED.RSC $@
build/qed/QED.TXT: build/qed/QED.PRG
	cp $(QED)/NOTICE $@
build/qed/QEDAPACH.TXT: build/qed/QED.PRG
	cp $(QED)/LICENSE-APACHE-2.0 $@
build/qed/QEDLGPL.TXT: COPYING.LIB
	@mkdir -p build/qed
	cp COPYING.LIB $@

build/gem-qed.atr: $(QED_FILES) tools/mkfloppy.py tools/mkcf.py tools/atr.py
	@rm -f $@
	python3 tools/mkfloppy.py --qed $@

# The SpartaDOS disk: a fresh SDFS volume booting the 3.2 fixture's DOS,
# the same files as the DOS 2 disk, the shell's applications and a
# directory tree for the selector (tools/mkspdisk.py).  2048 sectors of
# 128: SpartaDOS loads M3.COM's 100 KB from anywhere, where DOS 2.5 could
# not go past sector 720 -- and 1040 no longer hold it with the desktop
# beside it.  The gates size everything from the image, not from here.
# 2560 sectors, which is bigger than a floppy on purpose: it leaves more
# than 999 free, and 999 is what a directory listing's three characters
# could say.  Dfree reads the file system's own count now (src/sys/gemdos.c),
# so test-m15 proves the old ceiling is gone rather than describing it.
SP_SECTORS = --sectors 2560
build/m14-boot.atr: build/m3.xex tests/fixtures/test.txt tests/fixtures/out.txt build/test.rsc $(SHELL_DEPS) tools/mkspdisk.py tools/atr.py
	@test -n "$(SRC_SP32)" || { echo "no SpartaDOS fixture: set [spartados].disk_32 in fixtures.toml"; exit 1; }
	@rm -f $@
	python3 tools/mkspdisk.py "$(SRC_SP32)" $< $@ $(SP_SECTORS) --tree $(DISK_FILES) $(SHELL_FILES)

# The same disk with G4DOS in place of SpartaDOS 3.2 and the runner as
# GEM.COM, which is what G4DOS loads: GEMDOS on gem4xe's own SDFS engine,
# held to the image as m15 holds the others (docs/sdfs-plan.md, step 3).
build/m15g-boot.atr: build/m3.xex tests/fixtures/test.txt tests/fixtures/out.txt build/test.rsc $(SHELL_DEPS) \
                     tools/mkspdisk.py tools/mkfloppy.py tools/atr.py build/fdos.elf build/fdboot.elf
	@rm -f $@
	python3 tools/mkspdisk.py --g4dos - $< $@ $(SP_SECTORS) --name GEM.COM --tree $(DISK_FILES) $(SHELL_FILES)

# The AUTO folder's disk (test-m34): test-m16's, with an AUTO directory
# holding the two builds of src/m34_auto.c.  A directory of its own
# rather than adding it to the shared disk, because every other gate
# boots that one and an AUTO folder changes what happens before the
# desktop -- which is exactly the thing this gate is measuring and the
# last thing the others want.
build/m34-boot.atr: build/m3.xex build/m34_auto.g4a build/m34_go.g4a \
                    tests/fixtures/test.txt tests/fixtures/out.txt \
                    build/test.rsc $(SHELL_DEPS) tools/mkspdisk.py tools/atr.py
	@test -n "$(SRC_SP32)" || { echo "no SpartaDOS fixture: set [spartados].disk_32 in fixtures.toml"; exit 1; }
	@rm -f $@
	python3 tools/mkspdisk.py "$(SRC_SP32)" $< $@ $(SP_SECTORS) --tree $(DISK_FILES) $(SHELL_FILES) \
	    --mkdir AUTO --add build/m34_auto.g4a "AUTO>M34RES.PRG" \
	    --add build/m34_go.g4a "AUTO>M34GO.PRG"

# The CPX gate's disk (test-m35): test-m16's, with modules in the system
# directory, which is where the shell scans for *.CPX: one that asks to
# be loaded at boot, seven that do not -- more than the six there used
# to be room for -- and a bare .G4A named .CPX, which has no header and
# must be refused.
build/m35-boot.atr: build/m3.xex build/m35_cpx.g4a build/m35_cpx.cpx build/m35_boot.cpx \
                    tests/fixtures/test.txt \
                    tests/fixtures/out.txt build/test.rsc $(SHELL_DEPS) \
                    tools/mkspdisk.py tools/atr.py
	@test -n "$(SRC_SP32)" || { echo "no SpartaDOS fixture: set [spartados].disk_32 in fixtures.toml"; exit 1; }
	@rm -f $@
	python3 tools/mkspdisk.py "$(SRC_SP32)" $< $@ $(SP_SECTORS) --tree $(DISK_FILES) $(SHELL_FILES) \
	    --add build/m35_boot.cpx M35B.CPX --add build/m35_cpx.cpx M35.CPX \
	    --add build/m35_cpx.cpx T1.CPX --add build/m35_cpx.cpx T2.CPX \
	    --add build/m35_cpx.cpx T3.CPX --add build/m35_cpx.cpx T4.CPX \
	    --add build/m35_cpx.cpx T5.CPX --add build/m35_cpx.cpx T6.CPX \
	    --add build/m35_cpx.g4a BAD.CPX

# The accessories' disk (test-m22): test-m16's, with the two programs
# and their resources added.  A disk of its own rather than SHELL_FILES,
# because the file layer's gates count what is in a directory -- the
# selector shows nine names and test-m12 predicts the listing -- and four
# more files there would be four more names.
build/m22-boot.atr: build/m3.xex tests/fixtures/test.txt tests/fixtures/out.txt build/test.rsc $(SHELL_DEPS) $(APP_DEPS) tools/mkspdisk.py tools/atr.py
	@test -n "$(SRC_SP32)" || { echo "no SpartaDOS fixture: set [spartados].disk_32 in fixtures.toml"; exit 1; }
	@rm -f $@
	python3 tools/mkspdisk.py "$(SRC_SP32)" $< $@ $(SP_SECTORS) --tree $(DISK_FILES) $(SHELL_FILES) $(APP_FILES)

# The large-data gate's disk (test-m29): test-m16's stand-in desktop and
# the one program in the tree compiled --data-model=large, in the root.
# A disk of its own rather than test-m22's, because adding a file to a
# fixture moves every pool and directory number the gates on it measure
# (docs/phase15.md).
build/m29-boot.atr: build/m3.xex tests/fixtures/test.txt tests/fixtures/out.txt build/test.rsc $(SHELL_DEPS) build/m29_big.g4a tools/mkspdisk.py tools/atr.py
	@test -n "$(SRC_SP32)" || { echo "no SpartaDOS fixture: set [spartados].disk_32 in fixtures.toml"; exit 1; }
	@rm -f $@
	python3 tools/mkspdisk.py "$(SRC_SP32)" $< $@ $(SP_SECTORS) --tree $(DISK_FILES) $(SHELL_FILES) \
	    --add build/m29_big.g4a M29.PRG

# The far-resource gate's disk (test-m33): the stand-in desktop, the two
# builds of the one program, and the resource neither could load before.
build/m33-boot.atr: build/m3.xex tests/fixtures/test.txt tests/fixtures/out.txt build/test.rsc $(SHELL_DEPS) build/m33_farrsc.g4a build/m33s_farrsc.g4a build/farrsc.rsc build/m32_kid.g4a tools/mkspdisk.py tools/atr.py
	@test -n "$(SRC_SP32)" || { echo "no SpartaDOS fixture: set [spartados].disk_32 in fixtures.toml"; exit 1; }
	@rm -f $@
	python3 tools/mkspdisk.py "$(SRC_SP32)" $< $@ $(SP_SECTORS) --tree $(DISK_FILES) $(SHELL_FILES) \
	    --add build/m33_farrsc.g4a M33.PRG --add build/m33s_farrsc.g4a M33S.PRG \
	    --add build/farrsc.rsc FARRSC.RSC --add build/m32_kid.g4a M32KID.PRG

# And the same again for the application whose far IMAGE crosses a bank
# (src/m31_huge.c).  Its own disk for the reason m29's is its own: a file
# added to a fixture moves every pool and directory number the gates on it
# measure.
build/m31-boot.atr: build/m3.xex tests/fixtures/test.txt tests/fixtures/out.txt build/test.rsc $(SHELL_DEPS) build/m31_huge.g4a tools/mkspdisk.py tools/atr.py
	@test -n "$(SRC_SP32)" || { echo "no SpartaDOS fixture: set [spartados].disk_32 in fixtures.toml"; exit 1; }
	@rm -f $@
	python3 tools/mkspdisk.py "$(SRC_SP32)" $< $@ $(SP_SECTORS) --tree $(DISK_FILES) $(SHELL_FILES) \
	    --add build/m31_huge.g4a M31.PRG

# The console gate's disk (test-m32), its own for the same reason: the
# stand-in desktop, and the program as M32.PRG in the root.
build/m32-boot.atr: build/m3.xex tests/fixtures/test.txt tests/fixtures/out.txt build/test.rsc $(SHELL_DEPS) build/m32_con.g4a build/m32_kid.g4a tools/mkspdisk.py tools/atr.py
	@test -n "$(SRC_SP32)" || { echo "no SpartaDOS fixture: set [spartados].disk_32 in fixtures.toml"; exit 1; }
	@rm -f $@
	python3 tools/mkspdisk.py "$(SRC_SP32)" $< $@ $(SP_SECTORS) --tree $(DISK_FILES) $(SHELL_FILES) \
	    --add build/m32_con.g4a M32.PRG --add build/m32_kid.g4a M32KID.PRG

# The desktop gate's disk (test-m17): the runner again, with the real
# desktop and its resource where test-m16's stand-in was.
build/m17-boot.atr: build/m3desk.xex tests/fixtures/test.txt tests/fixtures/out.txt build/test.rsc $(DESK_DEPS) tools/mkspdisk.py tools/atr.py
	@test -n "$(SRC_SP32)" || { echo "no SpartaDOS fixture: set [spartados].disk_32 in fixtures.toml"; exit 1; }
	@rm -f $@
	python3 tools/mkspdisk.py "$(SRC_SP32)" $< $@ $(SP_SECTORS) --tree $(DISK_FILES) $(DESK_FILES) $(DESK_EXTS)

# The desktop-and-accessory gate's disk (test-m23): test-m17's, with the
# two accessories in \APPS\ as the product media carries them.  This is
# the disk that reproduces the user's own layout -- the real desktop, a
# folder, and an application inside it that waits for the mouse.
# The accessories gate's disk (test-m28): test-m17's, with one accessory
# in the system's directory, which is where the AES looks for *.ACC.
build/m28-boot.atr: build/m3desk.xex tests/fixtures/test.txt tests/fixtures/out.txt build/test.rsc $(DESK_DEPS) $(ACC_DEPS) tools/mkspdisk.py tools/atr.py
	@test -n "$(SRC_SP32)" || { echo "no SpartaDOS fixture: set [spartados].disk_32 in fixtures.toml"; exit 1; }
	@rm -f $@
	python3 tools/mkspdisk.py "$(SRC_SP32)" $< $@ $(SP_SECTORS) --tree $(DISK_FILES) $(DESK_FILES) $(ACC_FILES)

build/m23-boot.atr: build/m3desk.xex tests/fixtures/test.txt tests/fixtures/out.txt build/test.rsc $(DESK_DEPS) $(APP_DEPS) tools/mkspdisk.py tools/atr.py
	@test -n "$(SRC_SP32)" || { echo "no SpartaDOS fixture: set [spartados].disk_32 in fixtures.toml"; exit 1; }
	@rm -f $@
	python3 tools/mkspdisk.py "$(SRC_SP32)" $< $@ $(SP_SECTORS) --tree $(DISK_FILES) $(DESK_FILES) $(APP_FILES)

# The same program linked with bank $01 cut down to its top 16 KB, so that
# the far image is forced to spill into bank $02 today rather than on the day
# the code grows past 64 KB.  test-m6 boots this one as well as the real
# build and requires both to copy up, run from the bank the linker chose, and
# start the far heap above it.  The layout function is in src/gem4xe.scm.
build/m6split.elf: $(M3_OBJS) src/gem4xe.scm
	$(LD) src/gem4xe.scm $(M3_OBJS) -o $@ $(LIB) $(LDFLAGS) --list-file build/m6split.map \
	      --memories-expression "(layout #x01c000 #x67ff)"

build/m6split.xex: build/m6split.elf
	python3 tools/mkxex.py $< $@ --entry _atari_entry --syms build/m6split.sym

# Same program, same disk shape as the runner's: double density, called
# M3, started from the DOS menu's BINARY LOAD.
build/m6split-boot.atr: build/m6split.xex
	@test -n "$(SRC_DD)" || { echo "no double-density DOS fixture: set [dos].dd_dos2 in fixtures.toml"; exit 1; }
	@rm -f $@
	python3 tools/mkdisk.py "$(SRC_DD)" $< $@ M3 --sweep

build/m2-boot.atr: build/m2.xex
	@test -n "$(SRC_DOS)" || { echo "no DOS fixture: set [dos].sd_dos2 in fixtures.toml"; exit 1; }
	@rm -f $@
	python3 tools/mkdisk.py "$(SRC_DOS)" $< $@ M2.COM $(DISK_DENSITY)

build/m27-boot.atr: build/m27.xex
	@test -n "$(SRC_DOS)" || { echo "no DOS fixture: set [dos].sd_dos2 in fixtures.toml"; exit 1; }
	@rm -f $@
	python3 tools/mkdisk.py "$(SRC_DOS)" $< $@ M27.COM $(DISK_DENSITY)

build/m24-boot.atr: build/m24.xex
	@test -n "$(SRC_DOS)" || { echo "no DOS fixture: set [dos].sd_dos2 in fixtures.toml"; exit 1; }
	@rm -f $@
	python3 tools/mkdisk.py "$(SRC_DOS)" $< $@ M24.COM $(DISK_DENSITY)

build/hello-boot.atr: build/hello.xex
	@test -n "$(SRC_DOS)" || { echo "no DOS fixture: set [dos].sd_dos2 in fixtures.toml"; exit 1; }
	@rm -f $@
	python3 tools/mkdisk.py "$(SRC_DOS)" $< $@ HELLO.COM $(DISK_DENSITY)

test: test-host check-cc mscan qscan farscan b6asm test-emu test-m1 test-m2 test-m3 test-m4 test-m5 test-m5p test-m6 test-m7 test-m8 test-m9 test-m10 test-m11 test-m12 test-m13 test-m14 test-m14x test-m15 test-m15x test-m15s test-m15d test-m15g test-m16 test-m17 test-m18 test-m19 test-m20 test-m21 test-m22 test-m23 test-m24 test-m25 test-m26 test-m27 test-m28 test-m29 test-m30 test-m31 test-m32 test-m32n test-m33 test-m34 test-m35 test-m36 test-m37 test-mydos test-m38 test-m39 test-m40 test-m41 test-m42 test-m43 test-m44 test-m45 test-m46 test-m47 test-m48 test-m49 test-m50 test-m51 test-m52 test-m53 test-m54 test-m55 test-m56 test-m57 test-m58 test-m59 test-m60 test-m61 test-m62 test-m63 test-m64 test-m65 test-m66 test-m67 test-m68 test-m69 test-m70 test-m71 test-m72 test-v6 test-f6 test-f6a test-a6 test-a6m test-a6v test-e6 test-e6n test-p6 test-p6a test-b6probe test-p6m test-p6ma test-d6 test-d6v test-d6a test-d6sio test-g6 test-d6keep test-cart6 test-n6 test-n6v test-c6 test-i6 test-gemarc test-edit test-mines test-boot test-fdos test-fdosw test-fdswap test-dsio test-fuji test-fuji6 test-apps6 test-fdosapp test-fdossh test-sdfs test-mkfs test-doscmd test-look test-install g4bench test-sdx816 test-kmem test-vbxefeat test-gs1

# GACS's engine on the 65816 -- the application gem4xe exists for, asked
# whether it still compiles, links and computes there (docs/gacs.md).
# Needs the GACS checkout (GACS=, default ~/dev/gacs) and Calypsi's own
# simulator, so it is not part of `make test`: it depends on another
# project, the way test-m14u depends on a flash image.
gacs-check:
	python3 tools/gacscheck.py

# The cc65816 code generation bugs gem4xe works around, run in the vendor's
# own simulator: fails only if a workaround shape has stopped compiling
# right; a bug that has gone away is reported so its workaround can go.
check-cc:
	python3 tools/ccbug/check.py --calypsi $(CALYPSI)

# B27 (tools/ccbug/README.md): a ?: of two far pointers that differ only
# in const or volatile comes out NEAR.  A source scan with the host's
# clang, since the generated code cannot tell it from a near pointer
# widened on purpose.  The headers a scanned source includes from build/
# are made first: after a clean, m33_farrsc.c could not be parsed.
qscan: build/farrsc.h
	python3 tools/ccbug/qscan.py

# The 6502 build's far pointers: every file it compiles, read by the
# host's clang with FAR made `noderef` and a tree opaque, so a far
# access the 6502 cannot make -- which cc6502 compiles silently -- is an
# error (tools/bsp6502/farscan.py, docs/6502.md step 4b).  Its self-test
# first: a scan that cannot see its shapes proves nothing.
farscan: build/run8_stub.h build/lang_rsc.h build/fsel_rsc.h build/gemdata.h build/version.h
	python3 tools/bsp6502/farscan.py --self-test
	python3 tools/bsp6502/farscan.py

# B17's scan: every source compiled alone at -O2, looking for a call the
# compiler reaches with an 8-bit accumulator.  Not part of `make test`,
# because it compiles the whole tree a second time; run it after a
# toolchain change, or when something dies inside a callee that is not
# at fault.
# Checks for cc65816 miscompiles (tools/ccbug/
# mscan.py): a named function CALLED with an 8-bit accumulator (B17), and
# an immediate REACHED in a width its encoding contradicts (B21, which
# broke antic_copy in 2026-09).  Over the build's OWN assembly, so every
# object is scanned with the flags and defines it is really built with:
# a rebuild with CC_ASM=1, which makes tools/ccdep.sh keep it.
mscan:
	$(MAKE) -B CC_ASM=1 all
	python3 tools/ccbug/mscan.py --build

# Calypsi #82's shape: a negative Y with LONG addressing, where the
# 65816 adds Y to a 24-bit base as unsigned 16 bits and the access
# lands one bank away.  Fixed in the 5.18 this tree requires, so this
# guards a shape rather than a live bug -- but the author who found it
# reports the compiler picks the bad form by register pressure, which
# testing cannot catch and only reading the output can.  check-cc
# asserts the fixture still reports both of its sites.
negyscan:
	python3 tools/ccbug/negyscan.py --tree

# The host tests want the gate application built, because the kit's own
# test rebuilds it out of the kit and compares the bytes: what test-m11
# proves about that binary is what the kit inherits.
# Built only when the Calypsi tool chain is here.  The host tests are the
# part of the suite that needs nothing but Python 3, and CI runs them on a
# machine that has no compiler (.github/workflows/host-tests.yml); every
# case that wants a built program skips itself when it is absent, but a
# prerequisite cannot, so these are asked for conditionally rather than
# always.  GEM.COM is here because tests/host/test_licence.py refuses to
# pass by skipping: it asserts build/gem.map exists, so the product must
# be linked before the host tests run.  `make test` puts test-host first
# and on a clean tree nothing had linked it -- the m11_app fixture alone
# makes *a* map, which lifts that file's "no maps" skip without making
# the one it actually checks.
test-host: $(if $(wildcard $(CC65816)),build/m11_app.g4a build/gem.xex)
	python3 -m unittest discover -s tests/host -t .

# The application kit (tools/mksdk.py, tools/sdk/): what somebody who is
# not this repository needs in order to build a program that runs on
# gem4xe -- the header, the bindings and the start-up as source, the
# linker's rules, the packer, and one whole example.  Its gate is in the
# host tests (tests/host/test_sdk.py), which builds it out of a copy of
# itself in a directory of its own.
# NOT A SECOND LIST.  tools/mksdk.py's MANIFEST says what the kit
# contains, and this asks it -- a hand-kept copy beside it had already
# drifted by six files, so editing one of them did not rebuild the kit.
SDK_FILES := $(shell python3 tools/mksdk.py --sources)

sdk: build/gem4xe-sdk.tar.gz
build/gem4xe-sdk.tar.gz: $(SDK_FILES)
	python3 tools/mksdk.py build/gem4xe-sdk --tar $@

# The distribution: what a tester is handed -- the bootable disks, the
# system's files loose for a disk of their own, the kit, and a page that
# says how to try it (tools/dist/README.md, filled in by tools/mkdist.py
# from the images and from the desktop's own menu, so the half of it
# that could go stale cannot).  DIST is the name it takes: the date and
# the commit unless you say otherwise.
DIST ?= build/gem4xe-$(shell date +%F)-$(shell git rev-parse --short HEAD 2>/dev/null || echo local)
DIST_DISKS = build/gem-mydos.atr build/gem-sys.atr build/gem-apps.atr build/gem-qed.atr build/gem-cf.img \
             build/gem4xe-sys.car build/gem6502.atr build/gem6502-apps.atr build/gem4xe-6502.car
DIST_SYS   = build/gem.xex build/desktop.g4a build/desktop.rsc \
             build/lang.rsc build/816.com build/hello_app.g4a build/gem4xe.cfg \
             build/prefs.rsc build/deskicon.rsc build/g4bench.g4a $(QED_FILES) \
             $(APP_DEPS) $(ACCP_DEPS) $(LANG_FILES) build/l2.fnt

dist: $(DIST_SYS) $(DIST_DISKS) build/gem4xe-sdk.tar.gz \
      tools/mkdist.py tools/dist/README.md tools/mksdk.py
	python3 tools/mkdist.py $(DIST) --tar $(DIST).tar.gz

# The release: the distribution for the public.  What differs is what it
# does NOT carry -- gem-mydos.atr boots a DOS that is not gem4xe's to give
# away (fixtures.toml.example), so it stays home and the page says so --
# and the name, which is the version in VERSION rather than the date.  It
# comes as a tarball and, for Windows, the same tree as a zip; the two
# DOS-less floppies and THE CARTRIDGE travel on their own as well, under
# the release's name, for whoever wants one thing and not the tree, and so
# do the 6502's floppy and cartridge (docs/cart6502-plan.md).  One
# checksum file covers them all, for the release page.  The first line
# asks the desktop's resource what version its About box says, because
# 0.1.1 went out saying 0.1 (phase38.md).
#
# THE .CAR IS THE ONE THAT NEEDS NOTHING ELSE: no DOS, no disk, nothing
# typed (docs/cartridge.md).  Everything else here wants something the
# downloader has to find first.
VERSION := $(shell cat VERSION)
RELEASE  = build/gem4xe-$(VERSION)

release: $(DIST_SYS) $(QED_FILES) $(LANG_FILES) build/l2.fnt build/gem-cf.img build/gem-sys.atr build/gem-apps.atr build/gem-qed.atr \
         build/gem4xe-sys.car build/gem6502.atr build/gem6502-apps.atr build/gem4xe-6502.car build/gem4xe-sdk.tar.gz \
         tools/mkdist.py tools/dist/README.md tools/mksdk.py
	@python3 -c 'import sys; sys.exit(b"version $(VERSION)\0" not in open("build/desktop.rsc","rb").read())' \
	    || { echo "build/desktop.rsc does not say version $(VERSION) (phase38.md)"; exit 1; }
	python3 tools/mkdist.py $(RELEASE) --public --tar $(RELEASE).tar.gz --zip $(RELEASE).zip
	cp build/gem-sys.atr $(RELEASE).atr
	cp build/gem-apps.atr $(RELEASE)-apps.atr
	cp build/gem-qed.atr $(RELEASE)-qed.atr
	cp build/gem4xe-sys.car $(RELEASE).car
	cp build/gem6502.atr $(RELEASE)-6502.atr
	cp build/gem6502-apps.atr $(RELEASE)-6502-apps.atr
	cp build/gem4xe-6502.car $(RELEASE)-6502.car
	cd build && sha256sum gem4xe-$(VERSION).tar.gz gem4xe-$(VERSION).zip gem4xe-$(VERSION).atr \
	    gem4xe-$(VERSION)-apps.atr gem4xe-$(VERSION)-qed.atr gem4xe-$(VERSION).car \
	    gem4xe-$(VERSION)-6502.atr gem4xe-$(VERSION)-6502-apps.atr gem4xe-$(VERSION)-6502.car > gem4xe-$(VERSION).sha256

test-emu: 
	python3 tests/emu/p0_probe.py

test-m1: build/hello-boot.atr
	python3 tests/emu/m1_toolchain.py

test-m2: build/m2-boot.atr
	python3 tests/emu/m2_vbxe.py

test-m3: build/m3-boot.atr
	python3 tests/emu/m3_vdi.py

test-m4: build/m3-boot.atr
	python3 tests/emu/m4_aes.py

# The same probe on a SECOND MACHINE: a bare 65C816 with high banks and
# no accelerator, which is what an Antonia is and what proves nothing here
# depends on the Rapidus.  Needs this tree's AltirraSDL fork for --cpu and
# --highbanks (tools/altirra/altirra-sdl-cpu-highbanks.patch).
test-m5p: build/m3-boot.atr
	python3 tests/emu/m5_farmem.py --plain816

test-m5: build/m3-boot.atr
	python3 tests/emu/m5_farmem.py

test-m6: build/m3-boot.atr build/m6split-boot.atr
	python3 tests/emu/m6_farcode.py

# The event and form layer driven from the host: keys through POKEY, the
# pointer through ptr_state, frames counted -- and the reference walks the
# same input plan.
test-m7: build/m3-boot.atr
	python3 tests/emu/m7_form.py

# The window manager: wind_* against the reference's model of the rectangle
# lists, with the redraw messages the application would get and the pixels
# of every uncover, move and slider change.
test-m8: build/m3-boot.atr
	python3 tests/emu/m8_wind.py

# The menu library: menu_bar and the calls that change a menu tree, then
# hovers and presses through the bar while the application waits, with
# screenshots taken inside the wait for the drop-downs themselves.
test-m9: build/m3-boot.atr
	python3 tests/emu/m9_menu.py

# Native-mode interrupts: the OS ROM shadowed under itself and the vectors
# filled, then each source counted against the emulator -- frames, the
# POKEY timer's rate, keys into the ring, a trak-ball's counts taken in
# the handler with nothing polling -- and finally the return to DOS.
test-m10: build/m3-boot.atr
	python3 tests/emu/m10_irq.py

# The application ABI: the gate application is loaded from the blob in the
# image, relocated into the pool and a far bank, and run; every word it
# got back through the ABI's copy-out is compared with the reference's,
# and the screen with the reference's screen.
test-m11: build/m3-boot.atr build/m11_app.sym
	python3 tests/emu/m11_abi.py

# The same gate with Rapidus OS as the machine's OS ([rapidus].os in
# fixtures.toml): the application's COP that is not gem4xe's must reach the
# OS and be answered, where test-m11 requires it refused.
SRC_RAPIDUS_OS ?= $(shell python3 -c "import tomllib;print(tomllib.load(open('fixtures.toml','rb'))['rapidus']['os'])" 2>/dev/null)
test-m11-os: build/m3-boot.atr build/m11_app.sym
	@test -n "$(SRC_RAPIDUS_OS)" || { echo "no Rapidus OS fixture: set [rapidus].os in fixtures.toml"; exit 1; }
	python3 tests/emu/m11_abi.py --os="$(SRC_RAPIDUS_OS)"

# The high RAM taken from Rapidus OS's allocator and given back (phase 112):
# the MyDOS floppy, which nothing frees after, run twice without a reboot.
test-kmem: build/gem-mydos.atr build/gem.sym
	@test -n "$(SRC_RAPIDUS_OS)" || { echo "no Rapidus OS fixture: set [rapidus].os in fixtures.toml"; exit 1; }
	python3 tests/emu/kmem.py --os="$(SRC_RAPIDUS_OS)"

# FX 1.27's FEATURE_CONTROL cleared for the desktop and given back on the
# way out (src/vbxe/vbxe.c): the emulated VBXE is 1.27 for this one alone,
# whatever GEM4XE_VBXE says, and needs Altirra 4.50 test26 or later.
test-vbxefeat: build/gem-mydos.atr build/gem.sym
	python3 tests/emu/vbxe_features.py

# GEM under Rapidus OS with SpartaDOS X's 65816.SYS loaded from CONFIG.SYS
# ([rapidus].os, [spartados].sdx_cart and .driver_65816): the desktop must
# come up, which it did not while a process record's resource slots were
# left as the pool had them (docs/phase41.md).
SRC_65816 ?= $(shell python3 -c "import tomllib;print(tomllib.load(open('fixtures.toml','rb'))['spartados']['driver_65816'])" 2>/dev/null)
test-sdx816: build/gem-sys.atr build/gem.sym build/desktop.sym
	@test -n "$(SRC_RAPIDUS_OS)" && test -n "$(SRC_SDX)" && test -n "$(SRC_65816)" || { echo "needs [rapidus].os, [spartados].sdx_cart and [spartados].driver_65816 in fixtures.toml"; exit 1; }
	python3 tests/emu/sdx816.py --os="$(SRC_RAPIDUS_OS)" --cart="$(SRC_SDX)" --driver="$(SRC_65816)"

# The file layer: CIO called through the OS from native mode, rsrc_load
# and rsrc_obfix against tools/rsc.py, the shell library's buffers, and
# the file selector driven over two disks -- its listings predicted from
# the images with tools/atr.py, its screens compared with the reference's.
test-m12: build/m3-boot.atr build/m12-d2.atr
	python3 tests/emu/m12_file.py

# Alerts and the pointer's shape: form_alert's parsing, layout and drawing
# against the reference, and each of graf_mouse's forms on the screen.
test-m13: build/m3-boot.atr
	python3 tests/emu/m13_alert.py

# SpartaGEM: the same program on a SpartaDOS disk, loaded by SpartaDOS
# 3.2g from it (test-m14) and by SpartaDOS X 4.50 from the vendor's
# emulator cartridge with the disk as D1: (test-m14x).  The DOS seam,
# CIO in the directory tree and the file selector walking it, against
# the image and the reference.
test-m14: build/m14-boot.atr
	python3 tests/emu/m14_sparta.py

test-m14x: build/m14-boot.atr
	@test -n "$(SRC_SDX)" || { echo "no SDX fixture: set [spartados].sdx_cart in fixtures.toml"; exit 1; }
	python3 tests/emu/m14_sparta.py --sdx="$(SRC_SDX)"

# ... and SpartaDOS X from an Ultimate 1MB flash image, U1MB switched on
# (test-m14u, test-m15u): the machine as it is actually built.  Not in
# `make test`: it needs the patched emulator and a saved BIOS profile.
test-m14u: build/m14-boot.atr
	@test -n "$(SRC_U1MB)" || { echo "no U1MB fixture: set [u1mb].flash in fixtures.toml"; exit 1; }
	python3 tests/emu/m14_sparta.py --u1mb="$(SRC_U1MB)"

# GEMDOS on CIO: the ST's trap #1 as a call block, answered from CIO and
# the DOS seam -- searches, paths, files, far memory, errors -- against the
# image, on SpartaDOS 3.2g (test-m15), SpartaDOS X (test-m15x) and DOS 2
# (test-m15d), whose flat directory answers the tree calls with EPTHNF.
test-m15: build/m14-boot.atr
	python3 tests/emu/m15_gdos.py

test-m15x: build/m14-boot.atr
	@test -n "$(SRC_SDX)" || { echo "no SDX fixture: set [spartados].sdx_cart in fixtures.toml"; exit 1; }
	python3 tests/emu/m15_gdos.py --sdx="$(SRC_SDX)"

test-m15u: build/m14-boot.atr
	@test -n "$(SRC_U1MB)" || { echo "no U1MB fixture: set [u1mb].flash in fixtures.toml"; exit 1; }
	python3 tests/emu/m15_gdos.py --u1mb="$(SRC_U1MB)"

# SpartaDOS 3.2 with its own directory in a folder, as the product disks
# leave it: where an open of a missing name finds the root's (phase 99)
test-m15s: build/m14-boot.atr
	python3 tests/emu/m15_gdos.py --from-sub

test-m15d: build/m3-boot.atr build/m12-d2.atr
	python3 tests/emu/m15_gdos.py --dos2

test-m15g: build/m15g-boot.atr
	python3 tests/emu/m15_gdos.py --g4dos

# MyDOS's folders through GEMDOS (phase 161): the MyDOS fixture with the
# runner on it, loaded from MyDOS's DUP as test-m15d loads it from DOS 2's.
build/m15m-boot.atr: build/m3.xex tests/fixtures/test.txt tests/fixtures/out.txt build/test.rsc tools/mkdisk.py
	@test -n "$(SRC_MYDOS)" || { echo "no MyDOS fixture: set [dos].mydos in fixtures.toml"; exit 1; }
	@rm -f $@
	python3 tools/mkdisk.py "$(SRC_MYDOS)" $< $@ M3 --sweep --compact $(DISK_FILES)

test-m66: build/m15m-boot.atr
	python3 tests/emu/m66_mydos.py

# Phase 162: a plain Atari program from the desktop on G4DOS -- GEM ends,
# the shell runs it from GEM's note, GEM comes back (docs/run8-plan.md)
test-m67: build/gem-sys.atr build/gem.sym build/shell.sys build/m53_app.g4a \
          build/m53_app.sym build/desktop.sym build/calc.sym
	python3 tests/emu/m67_run8.py

# Phase 163: the same on MyDOS 4.50 and DOS 2, through the stub GEM
# leaves at $0400 (src/run8.s)
test-m68: build/gem-mydos.atr build/gem.sym \
          build/desktop.sym build/calc.sym
	python3 tests/emu/m68_run8dos.py

# Phase 164: the same under SpartaDOS X, through a batch file SDX runs
# after GEM has ended (src/aes/run8sdx.c)
test-m69: build/gem-sys.atr build/gem.sym build/desktop.sym build/calc.sym \
          build/m53_app.g4a
	@test -n "$(SRC_SDX)" || { echo "no SDX fixture: set [spartados].sdx_cart in fixtures.toml"; exit 1; }
	python3 tests/emu/m69_run8sdx.py

# Phase 165: the cartridge's icon -- BASIC or CARTRIDGE -- on G4DOS (with a
# file dropped on it, which must not be deleted), MyDOS and SpartaDOS X;
# our own 8 KB test cartridge is made by the gate (docs/run8-plan.md step 4)
test-m70: build/gem-sys.atr build/gem-mydos.atr build/gem.sym build/desktop.sym \
          build/calc.sym
	python3 tests/emu/m70_cart.py

# The shell loop: sh_main runs DESKTOP.PRG, what it asks for, the desktop
# again, until it asks to shut down -- with the harness at the keyboard
# and the screen checked against the model at each stop.  On the SpartaDOS
# disk, the only runner disk with room for the programs.
test-m16: build/m14-boot.atr
	python3 tests/emu/m16_shell.py

# The AUTO folder: two programs run before the accessories, one of which
# ends with Ptermres and must be kept.
# The cartridge (docs/cartridge.md), step one: the format and the boot
# path, before the CPU switch or any staging goes on top of them.
# MyDOS 4.50 boots the system into the desktop: the far image arrives
# whole, the drive map is not read out of MyDOS's $070A, and the desk
# matches the model (docs/phase49.md).
test-mydos: build/gem-mydos.atr build/desktop.g4a build/desktop.sym build/gem.sym
	python3 tests/emu/mydos_boot.py

# The cartridge on Windows Altirra's 65C816, whose native-mode IRQ shadow
# bug AltirraSDL fixed (docs/phase82.md).  Needs an AltirraSDL built with
# tools/altirra/altirra-sdl-windows-irq-bug.patch, so it is not part of
# `make test`; with no such build it fails, it does not skip.
WINBUG ?= $(HOME)/dev/altirra-patched/AltirraSDL.winbug
test-winbug: build/gem4xe-sys.car build/gem.sym
	WINBUG=$(WINBUG) python3 tests/emu/winbug.py

test-m37: build/gem4xe.car build/gem4xe-d1.car build/gem4xe-sys.car build/cart-floppy.atr \
          build/desktop.g4a build/desktop.sym build/gem.sym
	python3 tests/emu/m37_cart.py

test-m34: build/m34-boot.atr
	python3 tests/emu/m34_auto.py

# Control panel extensions: listed from the headers in front of them,
# loaded at boot only when they ask (phase 133), and freed again.  The
# base disk is the same system with no module, which the gate boots to
# measure "nothing stayed" -- a dependency, or it is whatever the last
# test-m14 left.
test-m35: build/m35-boot.atr build/m14-boot.atr
	python3 tests/emu/m35_cpx.py

# A module's settings, saved and put back at the NEXT boot.
# gem-shots.atr is the CONTROL boot, read through build/gem.sym: without
# it here a stale control disk was read at the current build's addresses,
# and "the rate is 46080" was a different program's byte.
test-m36: build/m36-boot.atr build/gem-shots.atr
	python3 tests/emu/m36_cpxsave.py

# The desktop: DESKTOP.PRG under the shell, driven at the mouse and checked
# against tools/deskref.py -- the desktop itself transcribed against the AES
# model (phase 14, milestone 4).
test-m17: build/m17-boot.atr build/desktop.g4a build/desktop.sym
	python3 tests/emu/m17_desktop.py

# The two accessories (src/apps): the calculator driven at its keypad and
# the clock left to tick, both run through the shell loop and both checked
# against what the host AES makes of their own resources.
# Set preferences loads its resource (0.8.1): PREFS.RSC, refused on every
# disk with the control panel until then (src/aes/rsrc.c rs_hold).
test-m40: build/gem-shots.atr build/desktop.sym
	python3 tests/emu/m40_prefs.py
# The desktop from the keyboard (phase 60): the product disk, and only
# keys -- the TOS shortcuts, the digits for drives, the arrows.
test-m38: build/gem-shots.atr build/desktop.sym
	python3 tests/emu/m38_keys.py

# Install application, a document opening its program, a file dropped on
# a program (phase 61) -- and, being in PREFS.RSC, the gate for that file
# loading at all on the product disk.
test-m39: build/gem-shots.atr build/desktop.sym build/calc.sym
	python3 tests/emu/m39_install.py

# The small desktop items of 0.9's item 4, on the product disk (phases
# 63 on): Show info on a drive, and Set file mask.
test-m41: build/gem-shots.atr build/desktop.sym
	python3 tests/emu/m41_items.py

# The Color control panel extension (phase 69): a pen stepped live,
# Cancel putting it back, and OK's palette restored at the next boot.
test-m42: build/gem-shots.atr build/color.cpx build/cpanelacc.sym
	python3 tests/emu/m42_color.py

# Options -> Install icon (phase 74): a drive icon added, saved across a
# cold reset, and removed.
test-m43: build/gem-shots.atr
	python3 tests/emu/m43_icons.py
test-m44: build/gem-shots.atr build/cpanelacc.sym build/desktop.sym build/calc.sym
	python3 tests/emu/m44_cpanel.py

# The CPX toolkit (phase 137): the XCPB at cpx_init, the hook, Set_Evnt_Mask's
# rectangle and timer, the rectangle list, getcookie, MFsave, cpx_close's
# keep, and a form's CT_KEY -- counted by the gate's module into its own
# settings bytes in the AES's table, where the gate reads them.
test-m59: build/cpx4.atr build/desktop.sym build/cpanelacc.sym build/calc.sym
	python3 tests/emu/m59_options.py

# The desktop moves by name and renames a folder, where the drive can
# (phase 152): the G4DOS system floppy with a tree of the gate's own, two
# windows, SHIFT-drags and Show info, the disk read back afterwards.
test-m60: build/gem-sys.atr build/gem.sym build/desktop.sym
	python3 tests/emu/m60_move.py

# Every file of a folder is in its window or a scroll away: 24 at once in a
# full window, and 60 down the arrow, with items to spare and without.
test-m72: build/gem-sys.atr build/gem.sym build/desktop.sym
	python3 tests/emu/m72_manyfiles.py

# The kit's example module, built BY THE KIT from its own tarball as a
# person would build it, and loaded by the Control Panel (test-m61): it
# had stopped being a module anything could load, and nothing ran it.
build/kitcpx/cpx.cpx: build/gem4xe-sdk.tar.gz
	rm -rf build/kitcpx && mkdir -p build/kitcpx
	tar -xzf $< -C build/kitcpx --strip-components=1
	$(MAKE) -s -C build/kitcpx KIND=cpx APP=example/cpx.c CALYPSI=$(CALYPSI)

test-m61: build/gem-sys.atr build/gem.sym build/kitcpx/cpx.cpx build/cpanelacc.g4a \
          build/cpanel.rsc build/cpanelacc.sym
	python3 tests/emu/m61_kitcpx.py

# DISKUTIL driven as a person drives it (phase 157, docs/disk-plan.md step
# 3): an appliance floppy starting it in the desktop's place, and the gate
# makes five more disks to format and copy.  SHELL.SYS on it, which an
# appliance otherwise has not, so that it is the system disk a bootable
# format takes G4DOS from (phase 159).
build/diskutil-test.atr: build/gem.xex build/diskutil.g4a build/diskutil.rsc build/lang.rsc build/gem4xe.cfg \
                         build/816.com tools/mkfloppy.py tools/mkcf.py tools/atr.py build/fdos.elf build/fdboot.elf \
                         build/shell.sys
	@rm -f $@
	python3 tools/mkfloppy.py $@ --app build/diskutil.g4a --add build/diskutil.rsc 'GEM>DISKUTIL.RSC' \
	    --add build/shell.sys SHELL.SYS

test-m63: build/diskutil-test.atr build/gem.sym
	python3 tests/emu/m63_diskutil.py

# The desktop reaching DISKUTIL (phase 158, docs/disk-plan.md step 4):
# File -> Format... and a drive dropped on a drive, on the G4DOS floppy
# with the applications floppy in D2:; and the alert with none on a disk.
test-m64: build/gem-sys.atr build/gem-apps.atr build/gem.sym
	python3 tests/emu/m64_deskdisk.py

# DUP driven by its keys (phase 160, docs/disk-plan.md part two): an
# appliance floppy starting it, SHELL.SYS on it for H to write.
build/dup-test.atr: build/gem.xex build/dup.g4a build/dup.rsc build/lang.rsc build/gem4xe.cfg \
                    build/816.com tools/mkfloppy.py tools/mkcf.py tools/atr.py build/fdos.elf build/fdboot.elf \
                    build/shell.sys
	@rm -f $@
	python3 tools/mkfloppy.py $@ --app build/dup.g4a --add build/dup.rsc 'GEM>DUP.RSC' \
	    --add build/shell.sys SHELL.SYS

test-m65: build/dup-test.atr build/gem.sym
	python3 tests/emu/m65_dup.py

# MINES (src/apps/mines.c): the field's rules on the host, then the game
# on the Atari -- won, lost, every square drawn as the field says, on the
# VBXE and on ANTIC -- from an appliance floppy starting it.
build/mines-test.atr: build/gem.xex build/mines.g4a build/mines.rsc build/lang.rsc build/gem4xe.cfg \
                      build/816.com tools/mkfloppy.py tools/mkcf.py tools/atr.py build/fdos.elf build/fdboot.elf
	@rm -f $@
	python3 tools/mkfloppy.py $@ --app build/mines.g4a --add build/mines.rsc 'GEM>MINES.RSC'

test-mines: build/mines_host build/mines-test.atr build/gem.sym build/minesrsc.h
	python3 tests/host/test_mines.py
	python3 tests/emu/mines.py

# DUP's L and B (phase 166, docs/run8-plan.md step 5): a plain program and
# BASIC run from DUP's menu, and DUP back after each.
test-m71: build/dup-test.atr build/gem.sym
	python3 tests/emu/m71_dupload.py

# The drive itself (phase 155, docs/disk-plan.md step 1): Dgeom, Dformat
# and Drwsec through the runner on G4DOS, with the emulator's drive made an
# 810, a 1050 and a generic one in turn; a file left open across a format.
test-m62: build/m15g-boot.atr
	python3 tests/emu/m62_drive.py

# Dsio to a FujiNet (docs/fujinet-plan.md, steps 2 and 6): the gate starts
# a FujiNet-PC and the NetSIO hub itself (tests/emu/fujirig.py: FUJINET_BIN,
# NETSIO_HUB, NETSIO_DEV say where they are).
test-dsio: build/m15g-boot.atr
	python3 tests/emu/dsio_fuji.py

# FUJINET (docs/fujinet-plan.md, step 4): the program on an appliance
# floppy, G4DOS starting it in the desktop's place, against a FujiNet-PC
# and a NetSIO hub the gate starts itself (tests/emu/fujirig.py) on a
# fresh copy of the fixture folder.
build/fuji-test.atr: build/gem.xex build/fujinet.g4a build/fujinet.rsc build/lang.rsc build/gem4xe.cfg \
                     build/816.com tools/mkfloppy.py tools/mkcf.py tools/atr.py build/fdos.elf build/fdboot.elf
	@rm -f $@
	python3 tools/mkfloppy.py $@ --app build/fujinet.g4a --add build/fujinet.rsc 'GEM>FUJINET.RSC'
test-fuji: build/fuji-test.atr build/gem.sym build/fujirsc.h
	python3 tests/emu/fujinet.py

test-m58: build/gem-shots.atr build/cpanelacc.sym
	python3 tests/emu/m58_cpxkit.py
# Options -> Install devices: the drives asked (Dprobe), an icon for
# each that answers and none for one that does not, on MyDOS and on the
# SpartaDOS X cartridge with a disk mounted as D3: after boot; saved
# across a cold reset.  The SDX half needs [spartados].sdx_cart.
test-m46: build/gem-mydos.atr build/gem-shots.atr build/gem-sys.atr build/gem-apps.atr
	python3 tests/emu/m46_devices.py $(SRC_SDX)

test-m45: build/m45-boot.atr build/m45_acc.sym build/calc.sym build/desktop.sym
	python3 tests/emu/m45_accwin.py

# AES 4's shutdown (phase 123): asked for by an accessory, refused for a
# program that never registered, answered AP_TFAIL, aborted, and done --
# on the G4DOS system floppy, with the pair above added by the gate.
test-m50: build/gem-sys.atr build/gem.sym build/m50_acc.g4a build/m50_acc.sym \
          build/m50_app.g4a build/m50_app.sym
	python3 tests/emu/m50_shutdown.py

# AES 4.0 (phase 124): what a program that sees the number calls --
# appl_search, appl_find's forms, menu_register for an application and
# REG_NEWNAME, menu_bar's inquiry, rsrc_rcfix, WF_TOP's words, global[] --
# from inside a program, beside the phase 123 gate accessory.
test-m51: build/gem-sys.atr build/gem.sym build/m50_acc.g4a build/m50_acc.sym \
          build/m51_app.g4a build/m51_app.sym build/mines.rsc build/test.rsc
	python3 tests/emu/m51_aes4.py

# AES 4's window messages (phase 125): WM_UNTOPPED to the window that lost
# the top, WM_ONTOP to one that came to it unasked, WM_BOTTOMED for a
# Shift-click -- the gate holds the real Shift key -- and WF_NEWDESK read.
test-m52: build/gem-sys.atr build/gem.sym build/m50_acc.g4a build/m50_acc.sym \
          build/m52_app.g4a build/m52_app.sym
	python3 tests/emu/m52_winmsg.py

test-m53: build/gem-sys.atr build/gem.sym build/m53_app.g4a build/m53_app.sym \
          build/desktop.sym build/calc.sym
	python3 tests/emu/m53_suspend.py

# Three programs put aside and switched among with CONTROL-TAB (phase 129):
# the ring's order read out of far memory after every switch, the key
# dropped inside a dialog, and the far heap as it was once all have quit.
test-m54: build/gem-sys.atr build/gem.sym build/m53_app.g4a build/m53_app.sym \
          build/desktop.sym build/calc.sym
	python3 tests/emu/m54_switch.py

# The Desk menu's list of programs (phase 130): read out of far memory
# while it is down, chosen from in a program and on the desktop, About and
# an accessory still reaching their owners, and its block freed each time.
test-m55: build/gem-sys.atr build/gem.sym build/m53_app.g4a build/m53_app.sym \
          build/m50_acc.g4a build/m50_acc.sym build/edit.rsc build/desktop.sym \
          build/calc.sym
	python3 tests/emu/m55_desklist.py

# Closing a program from the Desk menu's list with SHIFT, and the
# desktop's Quit with programs aside (phase 131): asked, never forced.
test-m56: build/gem-sys.atr build/gem.sym build/m53_app.g4a build/m53_app.sym \
          build/edit.rsc build/desktop.sym build/calc.sym
	python3 tests/emu/m56_close.py

# What was short (phase 132), each case forced on its own machine: a
# seventh program, a pool place taken by a resource loaded at run time,
# no far memory to put a program aside, none to load the desktop again.
test-m57: build/gem-sys.atr build/gem.sym build/m53_app.g4a build/m53_app.sym \
          build/m50_acc.g4a build/m50_acc.sym build/edit.rsc build/desktop.sym \
          build/calc.sym
	python3 tests/emu/m57_short.py

# A program whose stack leaves its own memory is stopped at its next GEM
# call, and its parent carries on (src/sys/abi.c, docs/phase114.md).
build/m47-boot.atr: build/gem.xex build/m47_parent.g4a build/m47_child.g4a build/m47_big.g4a build/m47_small.g4a build/lang.rsc build/816.com
	@test -n "$(SRC_DD)" || { echo "no double-density DOS fixture: set [dos].dd_dos2 in fixtures.toml"; exit 1; }
	@rm -f $@
	python3 tools/mkdisk.py "$(SRC_DD)" $< $@ AUTORUN.SYS --sweep \
	    --add build/m47_parent.g4a DESKTOP.PRG --add build/m47_child.g4a CHILD.PRG \
	    --add build/m47_big.g4a BIG.PRG --add build/m47_small.g4a SMALL.PRG \
	    --add build/lang.rsc LANG.RSC --add build/816.com 816.COM
test-m47: build/m47-boot.atr build/m47_parent.sym
	python3 tests/emu/m47_stack.py

# Bank $00's pool frees in any order (docs/phase117.md): two programs
# loaded by the real loader, the LOWER one freed first, a third loaded
# into its hole, and every block and byte given back at the end.
test-m48: build/m3-boot.atr
	python3 tests/emu/m48_pool.py

# Purgeable far memory gives way (docs/phase120.md): the heap filled with
# 256 KB spans, four marked level 3 and four level 1, and a 512 KB request
# that only purging level 3 can satisfy.
test-m49: build/m3-boot.atr
	python3 tests/emu/m49_purge.py

# GSlayer's first gate (docs/gslayer.md): an Apple IIGS Toolbox program,
# built from tests/iigs/gshello.c with ORCA/C, run by GSLAYER.PRG on gem4xe
# and by Apple's own Toolbox on MAME's apple2gs, the two screens compared.
# HELLO.S16 carries ORCA/C's runtime, so it is built here (tools/orca.sh)
# and never committed; no Golden Gate, no MAME or no apple2gs ROM set is a
# SKIP, which the gate says.
build/iigs/HELLO.S16: tests/iigs/gshello.c tools/orca.sh
	@mkdir -p build/iigs
	tools/orca.sh $< $@ || { test $$? = 2 && rm -f $@ && echo "no ORCA/C: test-gs1 will skip"; }

build/gs1-boot.atr: build/gem.xex build/gslayer.g4a build/iigs/HELLO.S16 build/lang.rsc build/816.com
	@test -n "$(SRC_DD)" || { echo "no double-density DOS fixture: set [dos].dd_dos2 in fixtures.toml"; exit 1; }
	@rm -f $@
	python3 tools/mkdisk.py "$(SRC_DD)" $< $@ AUTORUN.SYS --sweep \
	    --add build/gslayer.g4a DESKTOP.PRG --add build/iigs/HELLO.S16 HELLO.S16 \
	    --add build/lang.rsc LANG.RSC --add build/816.com 816.COM

test-gs1: build/gs1-boot.atr build/gslayer.sym build/iigs/HELLO.S16
	python3 tests/emu/gs1_hello.py

test-m22: build/m22-boot.atr build/calc.sym build/clock.sym
	python3 tests/emu/m22_apps.py

# A program run from the desktop and the desktop's windows back after it
# (phase 14, milestone 6): two runs of the desktop against the model, with
# M11.PRG between them.
test-m18: build/m18-boot.atr build/desktop.g4a build/desktop.sym
	python3 tests/emu/m18_launch.py

# ...and its disk: test-m17's with DESKICON.RSC beside DESKTOP.RSC, so the
# second desktop takes the colour icons the first one kept (phase 89).
build/m18-boot.atr: build/m17-boot.atr build/deskicon.rsc tools/atr.py
	@rm -f $@
	python3 -c "import sys; sys.path.insert(0, 'tools'); import atr; \
	img = atr.ATRImage.load('build/m17-boot.atr'); fs = atr.open_fs(img); \
	fs.add_file('DESKICON.RSC', open('build/deskicon.rsc', 'rb').read()); \
	img.save('$@')"

# An accessory opened from a folder and used: the real desktop at the
# mouse, a folder, and a program that waits for the mouse itself.
test-m23: build/m23-boot.atr build/desktop.g4a build/desktop.sym build/calc.sym
	python3 tests/emu/m23_deskapp.py

# The ANTIC surface, on a machine with no VBXE in it at all.
test-m24: build/m24-boot.atr
	python3 tests/emu/m24_antic.py

test-m27: build/m27-boot.atr
	python3 tests/emu/m27_ctx.py

test-m28: build/m28-boot.atr
	python3 tests/emu/m28_acc.py

test-m29: build/m29-boot.atr
	python3 tests/emu/m29_big.py

# A resource in far memory, and the same file refused to a program that
# cannot hold a far address (docs/far-trees.md, step 2).
test-m33: build/m33-boot.atr
	python3 tests/emu/m33_farrsc.py

# GEMDOS's console, standard handles, memory calls and Pterm, from a
# program that never calls the AES (docs/phase42.md).
test-m32: build/m32-boot.atr build/m32_con.sym
	python3 tests/emu/m32_con.py

# The same program on an NTSC machine -- the only gate that runs one.  The
# frame is 16.7 ms there, and vex_timv says so (src/vdi/vdi.c); a tick of
# 20 ms assumed on it made every evnt_timer a fifth short, which the timer
# case's floor on evnt_timer(500) is placed to catch.  The screens are
# not compared: the models are laid out on a PAL frame.
test-m32n: build/m32-boot.atr build/m32_con.sym
	python3 tests/emu/m32_con.py --ntsc

# An application bigger than a bank, loaded and run.  tests/host/test_g4a.py
# proves the FILE -- that applying its fixups reproduces the linker's own
# shifted link, byte for byte -- and this proves the LOADER, which is the
# half a Python check cannot reach: format 2's three-byte fixup offsets and
# the chunked image copy that replaced a memcpy_far whose size_t is sixteen
# bits.  Both failures would have been quiet.
test-m31: build/m31-boot.atr
	python3 tests/emu/m31_huge.py

# The VDI on the printer, and the page off the machine: the third device
# through the seam, checked from the files it writes rather than from a
# screenshot, because paper is not photographable from here.
test-m30: build/m30-boot.atr
	python3 tests/emu/m30_print.py

# Where bank $00 has gone, and whether there is enough of it left.  Run it
# after a change that adds a table or a program; tests/host/test_memory.py
# runs it too, so make test says so without being asked.
memcheck: build/gem.xex build/m3desk.xex build/desktop.g4a build/desktop.rsc build/clockacc.g4a build/clock.rsc
	python3 tools/memreport.py

# ...and the VDI itself on it: the same vdi.c, the other side of the seam.
test-m25: build/m25-boot.atr
	python3 tests/emu/m25_antic_vdi.py

# ONE BINARY, TWO SCREENS: the shipped GEM.COM on a machine with a VBXE
# and on one without, and then the safe mode -- VIDEO=ANTIC in
# GEM4XE.CFG beating a VBXE that works.  Nothing is typed in any of the
# three; the disks start GEM themselves.
test-m26: build/gem-mydos.atr build/gem-antic.atr build/gem.sym
	python3 tests/emu/m26_fallback.py

# The desktop's writes to a disk (phase 14, milestone 7; phase 19): File
# -> New folder, File -> Delete, and File -> Show info -- which is also
# the rename -- driven at the mouse and the keyboard against the model,
# and the disk image read back when the run is over.
# The gate boots a copy of milestone 5's disk, made afresh every run --
# it is the first whose target rewrites the directory it booted from.
test-m19: build/m17-boot.atr build/desktop.g4a build/desktop.sym
	python3 tests/emu/m19_files.py

# What the system says, and where it says it from (docs/shipping.md,
# section 5): form_error on three disks -- the product's LANG.RSC, a
# translation of it, and no file at all -- each compared with the model
# given the strings that disk carries.
test-m20: build/m3-boot.atr build/lang.rsc
	python3 tests/emu/m20_lang.py

# A loadable font (docs/shipping.md, section 5): the system font as a
# file, inverted so every glyph differs, loaded at start-up off one disk
# and absent from another -- with vqt_name, vst_font and the GDOS pair
# either way.
test-m21: build/m3-boot.atr build/inv.fnt
	python3 tests/emu/m21_font.py

# The product disk booting into the desktop with nothing typed: the
# batch file the SpartaDOSes run, the loader's refusal on the 6502, the
# switch, and the desk against the model (docs/shipping.md, section 2).
# EVERY product disk: the gate reads them all, and naming only one here
# left the other stale whenever GEM.COM was rebuilt -- which looked exactly
# like the far image being mangled by the DOS, and cost an afternoon
# twice (docs/phase16.md).
# gem-sys.atr carries no DOS and boots under the SDX cartridge fixture;
# with none named it is read but not booted, and the gate says so rather
# than failing.  gem-apps.atr is not a boot disk and is only read
# (tests/emu/product_boot.py).
# GEM4XE.CFG's LOOK= on the product disk (tests/emu/look_cfg.py): 3D, an
# unknown value ignored, and none at all.
test-look: build/gem-shots.atr build/gem.sym
	python3 tests/emu/look_cfg.py

# The system floppy booted with no SpartaDOS X: its own DOS, G4DOS
# (src/fdos.s, docs/fdos.md), loads GEM, Save desktop writes, and the
# applications floppy in D2: lists and runs (tests/emu/fdos_boot.py).
test-fdos: build/gem-sys.atr build/gem-apps.atr build/gem.sym
	python3 tests/emu/fdos_boot.py

# GEMDOS's SDFS engine on the host (docs/sdfs-plan.md step 1): the same
# src/sys/sdfs.c the Atari will run, built by gcc and held to tools/atr.py.
build/sdfs_host: src/sys/sdfs.c src/sys/sdfs.h tests/host/sdfs_host.c
	@mkdir -p build
	gcc -O1 -Wall -Wextra -DSDFS_HOST -I src/sys -o $@ src/sys/sdfs.c tests/host/sdfs_host.c

test-sdfs: build/sdfs_host build/gem-sys.atr build/gem-apps.atr build/m14-boot.atr tools/atr.py
	python3 tests/host/test_sdfs.py

# DISKUTIL's file systems on the host (phase 156, docs/disk-plan.md step
# 2): src/apps/mkfs.c held against tools/atr.py's formatters, a disk real
# MyDOS formatted, and Altirra's InitNew read a third time.
build/mkfs_host: src/apps/mkfs.c src/apps/mkfs.h tests/host/mkfs_host.c
	@mkdir -p build
	gcc -O1 -Wall -Wextra -I src/apps -o $@ src/apps/mkfs.c tests/host/mkfs_host.c

test-mkfs: build/mkfs_host tools/atr.py
	python3 tests/host/test_mkfs.py

# The DOS's commands on the host, over three drives -- 256-, 128- and
# 512-byte sectors -- every line's printing written out, the disks read
# back by tools/atr.py (tests/host/test_doscmd.py).
build/doscmd_host: src/sys/doscmd.c src/sys/doscmd.h src/sys/sdfs.c src/sys/sdfs.h tests/host/doscmd_host.c
	@mkdir -p build
	gcc -O1 -Wall -Wextra -DSDFS_HOST -I src/sys -o $@ src/sys/sdfs.c src/sys/doscmd.c tests/host/doscmd_host.c

test-doscmd: build/doscmd_host tools/atr.py
	python3 tests/host/test_doscmd.py

# G4DOS's write side through CIO, and the disk read back by tools/atr.py
# (tests/emu/fdos_write.py, tests/emu/fdwtest.s).
# An appliance disk boots straight into its program, no desktop, no SDX
# (tests/emu/fdos_app.py, docs/g4dos-plan.md step 1).
# G4DOS's shell: booted, a session typed at it, a program run and come back
# from, RESET, AUTORUN.SYS before it, and GEM quitting to it
# (tests/emu/fdos_shell.py, docs/g4dos-plan.md step 4).
test-fdossh: build/shell.sys build/gem-sys.atr build/gem.sym build/fdos.elf build/fdboot.elf tools/mkfloppy.py tools/atr.py
	python3 tests/emu/fdos_shell.py

test-fdosapp: build/gem-appliance.atr build/gem.sym
	python3 tests/emu/fdos_app.py

test-fdosw: build/fdos.elf build/fdboot.elf build/fdwtest.elf tools/atr.py tools/mkfloppy.py
	python3 tests/emu/fdos_write.py

# A disk changed under G4DOS (docs/fujinet-plan.md, step 6): D3: listed,
# another disk put in, listed again -- the second listing is the second
# disk's, though its root directory's map page stands at the same sector.
test-fdswap: build/fdos.elf build/fdboot.elf build/fdswap.elf tools/atr.py tools/mkfloppy.py
	python3 tests/emu/fdos_swap.py

test-boot: build/gem-mydos.atr build/gem-sys.atr build/gem-apps.atr build/gem-cf.img build/desktop.g4a build/desktop.sym
	python3 tests/emu/product_boot.py --sdx="$(SRC_SDX)"

# The same boot off the product CF card, on the machine this project is
# for: the U1MB flash's SpartaDOS X and PBI BIOS, a SIDE 2 with the card
# on its IDE bus.  Outside `make test` for the same reason as test-m14u:
# it needs both the U1MB fixture and the patched emulator (ALTIRRASDL=).
# The installer (docs/media.md): SpartaDOS X runs each floppy's INSTALL.BAT
# onto a blank drive, the drive is listed, and the machine boots GEM from
# it -- the accessory from the applications disk loaded beside the desktop.
test-install: build/gem-sys.atr build/gem-apps.atr build/gem.sym
	@test -n "$(SRC_SDX)" || { echo "no SDX fixture: set [spartados].sdx_cart in fixtures.toml"; exit 1; }
	python3 tests/emu/install.py --sdx="$(SRC_SDX)"

test-cf: build/gem-cf.img build/desktop.g4a build/desktop.sym
	@test -n "$(SRC_U1MB)" || { echo "no U1MB fixture: set [u1mb].flash in fixtures.toml"; exit 1; }
	python3 tests/emu/cf_boot.py

test-sd: build/gem-sd.img build/desktop.g4a build/desktop.sym
	@test -n "$(SRC_U1MB)" || { echo "no U1MB fixture: set [u1mb].flash in fixtures.toml"; exit 1; }
	python3 tests/emu/cf_boot.py --card build/gem-sd.img

test-cf-dosclock: build/gem-cf-dosclock.img build/desktop.g4a build/desktop.sym
	@test -n "$(SRC_U1MB)" || { echo "no U1MB fixture: set [u1mb].flash in fixtures.toml"; exit 1; }
	python3 tests/emu/cf_boot.py --card build/gem-cf-dosclock.img

test-cf-bankslow: build/gem-cf-bankslow.img build/desktop.g4a build/desktop.sym
	@test -n "$(SRC_U1MB)" || { echo "no U1MB fixture: set [u1mb].flash in fixtures.toml"; exit 1; }
	python3 tests/emu/cf_boot.py --card build/gem-cf-bankslow.img

# The same card on every U1MB firmware release in [u1mb.firmware] (fixtures.toml,
# name = flash image).  The gate walks the BIOS setup by what its screen says, so
# one gate covers releases whose setup pages differ (docs/shipping.md); each
# release logs to build/cf-firmware/<name>.log, and any failure fails the run.
U1MB_FW ?= $(shell python3 -c "import tomllib;fw=tomllib.load(open('fixtures.toml','rb'))['u1mb'].get('firmware',{});print(' '.join(k+'='+v for k,v in fw.items()))" 2>/dev/null)
test-cf-firmware: build/gem-cf.img build/desktop.g4a build/desktop.sym
	@test -n "$(U1MB_FW)" || { echo "no firmware list: set [u1mb.firmware] in fixtures.toml"; exit 1; }
	@mkdir -p build/cf-firmware; bad=; \
	for t in $(U1MB_FW); do \
	  v=$${t%%=*}; rom=$${t#*=}; \
	  if python3 tests/emu/cf_boot.py --flash "$$rom" > build/cf-firmware/$$v.log 2>&1; \
	  then echo "U1MB $$v: PASS"; \
	  else echo "U1MB $$v: FAIL, build/cf-firmware/$$v.log"; bad="$$bad $$v"; fi; \
	done; \
	test -z "$$bad" || { echo "test-cf-firmware: failed on$$bad"; exit 1; }

# A GEM-style desktop drawn entirely through the 37 VDI opcodes, screenshotted
# and checked against the reference.  A demo that is also a regression test.
demo: build/m3-boot.atr
	python3 tests/emu/demo_desktop.py

# A session with the AES itself -- menu, dialog, a window opened, dragged,
# sized, fulled and closed -- driven through the emulator's input and
# captured a frame at a time into build/movie/gem4xe.mp4 and .gif.  Every
# result and screenshot is checked against the reference as the gates are.
# `--keep-frames` keeps the PNGs; `--dry` runs the model only.
movie: build/m3-boot.atr
	python3 tests/emu/demo_aes.py

# The product booted and used -- the desktop, its menus and dialogs, a
# folder, both views, the calculator, the clock accessory -- photographed
# into docs/shots/ as 640x480 PNGs for the README and the release page.
# Coordinates are read out of the running desktop's own object trees, so
# it is a tour, not a script of pixel positions; it is not a gate.
shots: build/gem-shots.atr build/desktop.sym build/calc.sym build/cpanelacc.sym
	python3 tests/emu/shots.py --disk build/gem-shots.atr

# README.md's facts, put back from the tree they describe: how many tests
# the host suite collects, and which version this is.  It writes NUMBERS
# AND NEVER PROSE -- a gate the table has never heard of is reported for
# a person to write a sentence about, because a wrong number looks wrong
# and an invented description does not.  tests/host/test_readme.py is the
# same tool asking rather than telling, so the page cannot drift again
# between releases the way it did between 0.4 and 0.6.
readme:
	python3 tools/readme.py --write

# What the system serves, opcode by opcode, read out of the AES's and the
# VDI's own dispatch tables and shipped in the kit.  Needs EmuTOS for the
# AES's names (tools/opcodes.py says why), so it is generated by hand and
# committed rather than built every time; tests/host/test_opcodes.py
# checks the VDI half against the dispatcher without needing it.
served:
	python3 tools/opcodes.py --md docs/api.md

# The user guide: the release page's template, filled from what needs no
# build (tools/mkdist.py guide).  Committed; tests/host/test_dist.py
# regenerates it and fails when it is stale.
guide:
	python3 tools/mkdist.py --guide docs/guide.md

# Every generated page at once, before a commit that changes what they say.
docs: served guide readme

# The desktop timed on each screen: open a window, move it, full it, put
# it back -- ms from the input to the desktop's last call, and with
# BENCH_PROFILE=1 where the time went, the idle loop taken off
# (tests/emu/bench_desk.py, docs/phase52.md).  Not a gate.
bench-desk: build/gem-shots.atr
	python3 tests/emu/bench_desk.py vbxe $(if $(BENCH_PROFILE),--profile)
	python3 tests/emu/bench_desk.py antic $(if $(BENCH_PROFILE),--profile)

# GEMBench's tests, shaped for this machine: the dialog, text, graphics,
# window, divide, float, RAM, ROM and blit rows timed to a VCOUNT tick
# and reported in milliseconds.  Not a gate; the baseline is docs/bench.md.
bench: build/m3-boot.atr
	python3 tests/emu/bench_gem.py

# NEVER `pkill -f AltirraSDL` here: the pattern matches this shell too and
# takes the session with it.  pgrep -x matches the process NAME only.
# An emulator halted at a debugger breakpoint ignores SIGTERM, so escalate
# rather than reporting a kill that did not happen.
emu-stop:
	@pgrep -x AltirraSDL | while read p; do kill $$p 2>/dev/null; done; true
	@sleep 1; pgrep -x AltirraSDL | while read p; do \
		kill -9 $$p 2>/dev/null && echo "emu-stop: SIGKILL $$p (was wedged)"; done; true
	@n=$$(pgrep -x AltirraSDL | wc -l); echo "emu-stop: $$n emulator(s) left"

clean:
	rm -rf build

.PHONY: all fonts sdk dist release diag readme served guide docs memcheck bench-desk bench-antic bench-boot g4bench test-m38 test-m39 gacs-check shots test test-host check-cc mscan qscan farscan negyscan test-emu test-m1 test-m2 test-m3 test-m4 test-m5 test-m5p test-m6 test-m7 test-m8 test-m9 test-m10 test-m11 test-m12 test-m13 test-m14 test-m14x test-m14u test-m15 test-m15x test-m15u test-m15s test-m15d test-m15g test-m16 test-m17 test-m18 test-m19 test-m20 test-m21 test-m22 test-m23 test-m24 test-m25 test-m26 test-m27 test-m28 test-m29 test-m30 test-m31 test-m32 test-m32n test-m33 test-m34 test-m35 test-m36 test-m37 test-winbug test-mydos test-m40 test-m41 test-m42 test-m43 test-m44 test-m45 test-m46 test-m47 test-m48 test-m49 test-m50 test-m51 test-m52 test-m53 test-m54 test-m55 test-m56 test-m57 test-m58 test-m59 test-m60 test-m61 test-m62 test-m63 test-m64 test-m65 test-m66 test-m67 test-m68 test-m69 test-m70 test-m71 test-m72 test-v6 test-f6 test-f6a test-a6 test-a6m test-a6v test-e6 test-e6n test-p6 test-p6a test-b6probe test-p6m test-p6ma test-d6 test-d6v test-d6a test-d6sio test-g6 test-d6keep test-cart6 test-n6 test-n6v test-c6 test-i6 test-gemarc test-edit test-mines test-boot test-fdos test-fdosw test-fdswap test-dsio test-fuji test-fuji6 test-apps6 test-fdosapp test-fdossh test-sdfs test-mkfs test-doscmd test-look test-install test-dsio test-cf test-sd test-cf-dosclock test-cf-bankslow test-cf-firmware test-m11-os test-sdx816 test-kmem test-vbxefeat test-gs1 vstress sd demo movie bench emu-stop clean

# The 6502 build (docs/6502.md)
include tools/bsp6502/rules.mk
