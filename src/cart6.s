;;; ---------------------------------------------------------------------------
;;; cart6.s -- gem4xe for the 6502 on an AtariMax 1 MB cartridge
;;; (docs/cart6502-plan.md).  tools/mkcar.py --g6502 packs it.
;;;
;;; A ROM DISK.  The cartridge carries the 6502 system floppy -- a G4DOS
;;; disk, tools/mkfloppy.py's -- sector for sector, and answers SIO for
;;; D1: from it.  Everything above the sector is the floppy's: G4DOS boots
;;; off it and loads GEM.COM, and gem4xe's SDFS engine reads it.
;;;
;;; WHY NOT THE 65C816 CARTRIDGE'S WAY (src/cart.s, src/cartd.s): that one
;;; stays mapped while gem4xe runs, because the 65C816 system never uses
;;; $A000-$BFFF.  The 6502 system LIVES there -- code, bss, the C stack --
;;; so this cartridge is OFF while it runs, and on only for the instant a
;;; byte is read from it, by code in page 4 with interrupts off.
;;;
;;; THE PIECES, all in bank 127 (the bank the mapper starts on):
;;;
;;;   $A000  the bootstrap below, run once from the cartridge
;;;   $A400  G4DOS.SYS, its SIO call already pointed at $0403 (mkcar)
;;;   $B800  the RAM image, copied to $0400-$05FF:
;;;            $0400  cd6_sig 'C','D','6' -- gem4xe looks for it
;;;                   (src/sys6502/bank6502.s, b6_probe) and sends its
;;;                   own SIO here too (cio6502.s, sio_go)
;;;            $0403  cd6_sio, in front of the OS's SIOV: D1: from the
;;;                   cartridge, every other device handed on.  RESIDENT:
;;;                   $0400-$047F is the cassette buffer, which nothing of
;;;                   gem4xe or G4DOS uses
;;;            $0480  cd6_go, the boot's tail: the cartridge off, the screen
;;;                   where a disk boot has it, G4DOS started.  Used once;
;;;                   gem4xe's page 5 goes over it later
;;;
;;; THE ROM DISK: sector n is 256 bytes at bank n/32, offset (n%32)*256
;;; (slot 0 unused); the three boot sectors are 128 of those 256.  Banks
;;; 0..126, so sectors up to 4,063 (mkcar refuses a bigger disk).
;;;
;;; NEVER READ $D5xx: real AtariMax hardware switches bank on a read
;;; (src/cart.s says more).  `sta $D500,x` does read $D500+x first on a
;;; 6502 -- the same bank it then writes, so harmless -- but the copy loop
;;; uses absolute stores with the address patched in.
;;; ---------------------------------------------------------------------------

              .rtmodel version, "1"
              .rtmodel cpu, "*"

              .public cart6_run, cart6_init, cd6_sig, cd6_sio, cd6_go

;;; The OS's
DOSVEC:       .equ    0x000a
DOSINI:       .equ    0x000c
BOOTQ:        .equ    0x0009          ; bit 0: a disk booted (RESET -> DOSINI)
RTCLOK:       .equ    0x0014          ; the VBI's count, its low byte
CRITIC:       .equ    0x0042          ; the VBI leaves the shadows alone
RAMTOP:       .equ    0x006a
SDLSTL:       .equ    0x0230
PRNBUF:       .equ    0x03c0          ; the OS's printer buffer, 40 bytes
BASICF:       .equ    0x03f8
GINTLK:       .equ    0x03fa          ; TRIG3 as the OS last saw it
TRIG3:        .equ    0xd013
PORTB:        .equ    0xd301
NMIEN:        .equ    0xd40e
SIOV:         .equ    0xe459
CIOV:         .equ    0xe456
ICCOM:        .equ    0x0342
ICBAL:        .equ    0x0344
ICBAH:        .equ    0x0345
ICBLL:        .equ    0x0348
ICBLH:        .equ    0x0349
ICAX1:        .equ    0x034a
ICAX2:        .equ    0x034b

DDEVIC:       .equ    0x0300
DUNIT:        .equ    0x0301
DCOMND:       .equ    0x0302
DSTATS:       .equ    0x0303
DBUFLO:       .equ    0x0304
DBUFHI:       .equ    0x0305
DBYTLO:       .equ    0x0308
DAUX1:        .equ    0x030a
DAUX2:        .equ    0x030b

CCTL:         .equ    0xd500          ; +n selects bank n; $D580 = off
CCTL_OFF:     .equ    0xd580

G4DOS:        .equ    0x0700
G4DOS_ROM:    .equ    0xa400          ; tools/mkcar.py puts it here
G4DOS_PAGES:  .equ    20              ; $A400-$B7FF: mkcar checks the fit
RAMIMG_ROM:   .equ    0xb800          ; ...and the RAM image here
RAMIMG:       .equ    0x0400
RAMIMG_PAGES: .equ    2

;;; A gate reads these (tests/emu/cart6.py), as src/cart.s's
CARTSIG:      .equ    0x0600          ; 'G','6' when the bootstrap ran
CARTSTEP:     .equ    0x0602

;;; ---------------------------------------------------------------------------
;;; The bootstrap: run from the cartridge, once.
;;; ---------------------------------------------------------------------------
              .section cart6code, root
cart6_init:   rts                     ; nothing before the OS is up

cart6_run:    lda     #'G'
              sta     CARTSIG
              lda     #'6'
              sta     CARTSIG+1
              lda     #1
              sta     CARTSTEP
;;; BASIC out for good: the cartridge goes off below, and $A000-$BFFF must
;;; then be RAM, not BASIC (G4DOS's fd_install does the same again).
              lda     PORTB
              ora     #0x02
              sta     PORTB
              lda     #1
              sta     BASICF
;;; The RAM image and G4DOS, out of this bank.  Two copies with the page
;;; counts fixed, through zero page the OS is not using yet (FR0).
              lda     #.byte1 RAMIMG_ROM
              ldx     #.byte1 RAMIMG
              ldy     #RAMIMG_PAGES
              jsr     pages
              lda     #.byte1 G4DOS_ROM
              ldx     #.byte1 G4DOS
              ldy     #G4DOS_PAGES
              jsr     pages
              lda     #2
              sta     CARTSTEP
;;; What the OS's disk boot would have left: DOSINI is G4DOS's, and BOOT?
;;; says a disk booted, so that RESET calls it again.
              lda     #.byte0 G4DOS
              sta     DOSINI
              lda     #.byte1 G4DOS
              sta     DOSINI+1
              lda     BOOTQ
              ora     #1
              sta     BOOTQ
              jmp     cd6_go          ; in RAM: this bank goes away there

;;; Y pages from A*256 to X*256, through FR0 (the OS is not using it).
pages:        sta     0xd5
              stx     0xd7
              sty     0xd8
              ldy     #0
              sty     0xd4
              sty     0xd6
1$:           lda     (0xd4),y
              sta     (0xd6),y
              iny
              bne     1$
              inc     0xd5
              inc     0xd7
              dec     0xd8
              bne     1$
              rts

;;; ---------------------------------------------------------------------------
;;; The resident part, at $0400.
;;; ---------------------------------------------------------------------------
;;; 126 of the cassette buffer's 128 bytes (src/cart6.scm stops it there).
;;; ONLY A READ IS ANSWERED; every other command for D1: is 144, as an
;;; 810's PERCOM is: gem4xe takes a drive that cannot say its geometry by
;;; its superblock (src/sys/sdcio.c, sd_devsec; gemdos.c, gd_geometry), a
;;; status that is not a timeout says the drive is there (gd_dprobe), and a
;;; write is refused as a write-protected disk's.
              .section cd6res, root
cd6_sig:      .byte   'C', 'D', '6'
cd6_sio:      lda     DDEVIC
              cmp     #0x31
              bne     cd6_os
              lda     DUNIT
              cmp     #1
              bne     cd6_os
              lda     DCOMND
              cmp     #0x52           ; 'R' read
              bne     cd6_wp
;;; Sector s is the 256 bytes at bank s/32, page s%32 (slot 0 unused, so
;;; no subtraction): the page from the low byte, the bank as
;;; (DAUX2 << 3) | (DAUX1 >> 5), shifted through cd6_t.
              lda     DAUX1
              tax
              and     #31
              ora     #0xa0
              sta     51$+2
              lda     DAUX2
              sta     cd6_t
              txa
              asl     a
              rol     cd6_t
              asl     a
              rol     cd6_t
              asl     a
              rol     cd6_t
              lda     cd6_t
              sta     50$+1           ; $D500 + bank
              lda     DBUFLO
              sta     52$+1
              lda     DBUFHI
              sta     52$+2
              lda     DBYTLO          ; 0 = 256, $80 = a boot sector
              sta     53$+1
              php
              sei
              lda     #0
              sta     NMIEN
              nop                     ; an NMI ANTIC raised just before
              tay
;;; A byte at a time, the cartridge on only around the read: the buffer
;;; may be anywhere, $A000-$BFFF included, and the window is RAM again by
;;; the time the byte is stored.  ~25 cycles a byte.
50$:          sta     CCTL            ; (+ bank)
51$:          lda     0xa000,y        ; (the page)
              sta     CCTL_OFF
52$:          sta     0xffff,y        ; (the buffer)
              iny
53$:          cpy     #0
              bne     50$
              lda     #0x40           ; the VBI, as gem4xe and the OS run
              sta     NMIEN
              plp
              ldy     #1
              sty     DSTATS
              rts
cd6_wp:       ldy     #144
              sty     DSTATS
              rts
cd6_os:       jmp     SIOV
cd6_t:        .byte   0

;;; ---------------------------------------------------------------------------
;;; The boot's tail, at $0480: used once.
;;; ---------------------------------------------------------------------------
              .section cd6boot, root
cd6_go:       sta     CCTL_OFF        ; the cartridge off: RAM at $A000
              lda     TRIG3
              sta     GINTLK          ; or the OS's VBI stops the machine
              lda     #3
              sta     CARTSTEP
;;; The screen where a disk boot puts it, $BC40 under RAMTOP $C0.  The OS
;;; put it under $A000, the cartridge's, and the 6502 system unpacks its
;;; load through $8000-$9EFF (src/sys6502/g6z6502.s, B6_STAGE): G4DOS's
;;; dots printed there would land in the middle of it.
              lda     #0xc0
              sta     RAMTOP
              ldx     #0
              lda     #12             ; CLOSE #0
              sta     ICCOM,x
              jsr     CIOV
              ldx     #0
              lda     #3              ; OPEN #0, 12, 0, "E:"
              sta     ICCOM,x
              lda     #.byte0 nm_e
              sta     ICBAL,x
              lda     #.byte1 nm_e
              sta     ICBAH,x
              lda     #12
              sta     ICAX1,x
              lda     #0
              sta     ICAX2,x
              jsr     CIOV
;;; ITS DISPLAY LIST NOT THERE.  E: puts it at $BC20, inside the window the
;;; cartridge is switched into for every byte read: an ANTIC fetch in that
;;; instant is the cartridge's bytes, and a display list read from those
;;; goes anywhere -- $D5xx too, where any access switches the cartridge's
;;; bank under cd6_sio's loop.  The core on a MiSTer read damaged sectors
;;; within seconds (2026-12-30); an AtariMax switches on reads as well.
;;; So a copy runs from the printer's buffer, 40 bytes nothing here uses.
;;; The characters may stay: a wrong one is a flicker, not an address.
              lda     SDLSTL
              sta     0xd4            ; FR0, as in the bootstrap
              lda     SDLSTL+1
              sta     0xd5
              ldy     #31             ; 32 bytes: 3 blanks, LMS, 23, JVB
2$:           lda     (0xd4),y
              sta     PRNBUF,y
              dey
              bpl     2$
              ldx     #.byte0 PRNBUF
              ldy     #.byte1 PRNBUF
              stx     PRNBUF+30       ; JVB, to itself
              sty     PRNBUF+31
              lda     #1              ; no half of an address for the VBI
              sta     CRITIC
              stx     SDLSTL
              sty     SDLSTL+1
              lda     #0
              sta     CRITIC
              lda     RTCLOK          ; and ANTIC on it before a sector is
3$:           cmp     RTCLOK          ; read: two VBIs, one to give ANTIC
              beq     3$              ; the address and a whole frame
              lda     RTCLOK
4$:           cmp     RTCLOK
              beq     4$
              lda     #4
              sta     CARTSTEP
              jsr     G4DOS           ; DOSINI: fd_install, DOSVEC its loader
              jmp     (DOSVEC)
nm_e:         .byte   'E', ':', 0x9b

;;; ---------------------------------------------------------------------------
              .section carthdr, root
              .word   cart6_run       ; $BFFA CARTRUN
              .byte   0               ; $BFFC a cartridge is here
              .byte   0x04            ; $BFFD run it; no disk boot first
              .word   cart6_init      ; $BFFE CARTINI
