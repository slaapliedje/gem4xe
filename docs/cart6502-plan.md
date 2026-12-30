# A cartridge for the 6502

The 65C816 cartridge (`build/gem4xe-sys.car`, docs/cartridge.md) says
"no Rapidus" on a stock machine and stops.  This plan is the 6502's own:
an AtariMax 1 MB image that boots a stock XL/XE with 256 KB or more
(PORTB or Axlon) straight into the 6502 desktop.

## Why the 65C816's design does not carry over

The 65C816 system never touches `$A000-$BFFF`, so its cartridge stays
mapped the whole time: the read-only `D1:` handler (src/cartd.s) runs
from ROM, bank 127, while gem4xe runs around it.

The 6502 system LIVES there.  build/a6.map:

    HiText   a000-b4df   100.0%   resident code
    HiRam    b4e0-bfff    99.0%   bss, the C stack, intin/ptsin
    Low      2000-34ff    98.1%   (102 bytes free)
    LowRam   3500-3fff    99.7%
    Page5    0480-05ff    99.2%

So the cartridge must be OFF while gem4xe runs, and on only for the
instant a byte is read from it -- by code that is not in `$A000-$BFFF`,
into a buffer that is not either, with interrupts off, because the
system's own code and stack disappear while the cartridge is on.

## The shape: a ROM disk, not a ROM directory

The cartridge holds a **G4DOS disk image**, sector for sector, and
answers sector reads for one drive from it.  Everything above the
sector -- G4DOS, the SDFS engine in GEMDOS, folders, the desktop's
windows -- is unchanged, because it already reads a G4DOS disk through
two choke points:

- **G4DOS** reads sectors in one place (src/fdos.s, its `jsr SIOV`);
- **gem4xe** reads them in one place too: `dsk_call` (src/sys6502/
  cio6502.s), which every SIO frame from src/sys/cio.c goes through.

Both get the same small routine in front of SIOV: if the frame is a
read ($52) of the ROM drive, copy the sector out of the cartridge;
otherwise SIOV as now.  A write to the ROM drive answers 144 (write
protected).

Gains over the 65C816's ROM directory: no 32-file limit (one image up to
the cartridge's ~1 MB holds the system floppy AND the applications,
FUJINET included), folders, and the disk is the one test-g6 already
proves -- built by the same tools/mkfloppy.py.

## The sector copier

About 30 bytes, outside `$A000-$BFFF`:

    sei, NMIEN off
    sta $D500+bank            the cartridge on, at the sector's bank
    copy 256 bytes  $A000+off -> the caller's buffer
    sta $D580                 the cartridge off: RAM back at $A000
    GINTLK = TRIG3            or the OS's VBI locks up (TRIG3 changed)
    NMIEN back, cli

Rules it must keep (docs/cartridge.md's, and this port's):

- **never read `$D5xx`** -- real AtariMax switches bank on a read.
  (`sta $D500,x` reads `$D500+x` first on a 6502: the same bank, so
  harmless, but use absolute stores where the bank is known.)
- the buffer must be outside `$A000-$BFFF` and outside the PORTB window
  -- cio.c's DCB buffers already obey the second; check the first, and
  bounce through ScreenTail (`$9F00`) if one does not.
- 32 sectors of 256 bytes to an 8 KB bank: sector n is bank n/32,
  offset (n%32)*256.  Bank 127 stays the bootstrap's.

gem4xe's copy goes in Low (102 bytes free).  G4DOS has 1 byte free, so
its copy is placed by the bootstrap and its `jsr SIOV` patched to it
(the address from fdos.elf's symbols, as mkfloppy already reads them).

## The boot

1. **Bootstrap** (bank 127, src/cart.s's 6502 path): no Rapidus found
   -> instead of stopping, the 6502 path.  It does what the OS's disk
   boot would: reads the image's boot sectors with the copier, runs
   G4DOS's boot, with G4DOS's sector call patched to the copier.
2. **G4DOS** loads GEM.COM (the 6502 system) from the ROM drive.  Its
   segments go into `$A000-$BFFF` freely, because the cartridge is off
   between sectors.
3. **The system** finds the ROM drive (a signature the bootstrap leaves,
   e.g. in page 6 beside the cartridge's existing flags) and its
   `dsk_call` serves that unit from the cartridge.

Which drive: D1: -- the system's drive is D1: everywhere else.  A real
D1: (the SUBCart's own SIO drive, a FujiNet slot) is then shadowed;
D2: and up are the real ones.  Saving goes to the cartridge's own
flash: step 5.

## Steps

1. **The copier and the 6502 boot path**, gated: an image whose ROM
   disk holds a test pattern; the gate reads sectors back through
   `dsk_call` and checks every byte, on PORTB 1088K and 64K+Axlon 4096K.
   Break-run: a wrong bank or offset fails.
2. **G4DOS from the cartridge**: boots and lists the ROM drive (fdswap.s
   style program as GEM.COM).
3. **The desktop**: tools/mkcar.py builds `gem4xe-6502.car` from
   mkfloppy's G6502 image plus the applications; test-g6's checks on
   the cartridge (desktop up, unaided, ANTIC/VBXE/Axlon).
4. **Shipping**: Makefile, mkdist's list, release notes, docs/guide.md.
5. **Saving, in the cartridge's own flash.**  An AtariMax is flash, and
   flash is written in place: the chip's program and erase commands,
   sent through the bank window (that is how the AtariMax flasher works).
   Altirra emulates it -- two Am29F040B chips, 64 KB erase sectors, the
   image marked dirty when written (cartridge.cpp) -- so it can be gated.

   Two 64 KB erase sectors at the top of the payload (not bank 127's)
   hold a **sector journal** for the ROM drive: a write to D1: appends
   (sector number, 256 bytes); a read takes the newest copy from the
   journal, else the image.  When one erase sector fills, its live
   records are copied to the other and it is erased -- two, so a power
   cut during the erase never loses the only copy.  Every write is then
   a write: DESKTOP.INF, the control panel's settings, a small file.

   Questions: how the journal is found fast (a bitmap of overridden
   sectors, ~1 bit a sector, in a far bank -- resident RAM is full);
   flash wear (100,000 erases a sector: years of saving settings); and
   whether the SUBCart keeps flash writes when it is switched off.

## Open questions for real hardware

- Does the SUBCart's AtariMax mode coexist with its Axlon RAM (user:
  yes, both were on for AR) -- and with its own SIO drive answering D1:?
- The OS's TRIG3/GINTLK check on a real cartridge switching off and on
  at every sector.
- RESET: the cartridge is off when RESET comes; the OS sees no cartridge
  and boots from disk.  Probably acceptable; say so in the guide.

## Progress

**Steps 1-3 BUILT (2026-12-01), gated by `make test-cart6`.**  One gate
covers the three: the desktop coming up from the cartridge alone needs
the sector copy, G4DOS from the cartridge and the system off it.

- src/cart6.s: the bootstrap, the resident drive (126 of the cassette
  buffer's 128 bytes) and the boot's tail; tools/mkcar.py --g6502.
- Only a READ is answered.  Status, PERCOM and writes for D1: are 144,
  as an 810's PERCOM is -- the resident part would not fit otherwise,
  and gem4xe already handles a drive that cannot say its geometry.
- The copy is a byte at a time with the cartridge on only around each
  read (~25 cycles a byte, NMIs off for the sector), so a buffer may be
  anywhere, $A000-$BFFF included.
- src/fdos.s: fd_siojsr, a label on G4DOS's one JSR SIOV; mkcar points
  the cartridge's copy of G4DOS at $0403.  gem4xe's own raw frames go
  through sio_go (src/sys6502/bank6502.s, which every 6502 link has),
  which b6_probe points at $0403 when 'C','D','6' is at $0400.
- FOUND: the 6502 system's "BASIC off" stub was loaded at $0400 and ran
  over the drive (PORTB $02, the OS ROM out, a hang at the first sector
  after GEM.COM's first segment).  It is at $8000 now, the staging
  buffer, written over once it has run (tools/bsp6502/mkxex6502.py) --
  and $0400 was MyDOS's code as well: its RESET re-install (it puts D:
  back in HATABS), which every 6502 boot under MyDOS ran over.
- Moving the stub shifted timing and showed two RACES IN THE GATES, not
  in the system: test-n6/n6v took their picture while the arrow had not
  yet been redrawn at the harness's new position (91 and 138 pixels: the
  arrow), and test-e6n's move read the trak-ball's last counts.  Both
  gates now wait until the system has taken the position (ptr_seen,
  xrat/yrat).

**Step 4 BUILT (2026-12-01).**  `make release` attaches the 6502 floppy
and cartridge as `gem4xe-<version>-6502.atr` / `-6502.car`, in the
checksum file too; the archives carry `disks/gem6502.atr` and
`gem4xe-6502.car`.  mkdist's page lists the cartridge's files out of its
ROM disk (mkcar.read_car6; tests/host/test_dist.py unpacks it a second
way).  "AtariMax 1 Mbit" was wrong everywhere: type 42 is 8 Mbit, 1 MB.

**Real timing (2026-12-30, a MiSTer's Atari800 core).**  The cartridge
as built above never reached the desktop there: "SYSTEM FILE DAMAGED", at
a different place each time, in 3 boots of 3.  E:'s display list was at
$BC20, inside the window the cartridge is switched into for each byte, so
ANTIC now and then fetched its list from the cartridge and followed it
anywhere, $D5xx included, where any access switches the bank under the
copy.  cd6_go now runs a copy of the list from the printer's buffer
($03C0); 3 boots of 3 reach the desktop.  The characters stay at $BC40: a
wrong one is a flicker, not an address.  Altirra does not show the damage,
so test-cart6 checks where the list is while the cartridge is read.

Next: step 5, saving to the cartridge's flash.
