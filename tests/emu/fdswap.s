;;; ---------------------------------------------------------------------------
;;; fdswap.s -- G4DOS with the disk in a drive changed under it: a plain
;;; 6502 program G4DOS's loader runs in place of GEM.COM
;;; (tests/emu/fdos_swap.py builds the disks and does the swapping).
;;;
;;; A HANDSHAKE, because memory holds anything at power-on (once 'A', the
;;; very byte the gate waits for): it puts 'W' in RES and waits for the
;;; gate's $11 in RES+1; lists D3: (a wildcard opened is the directory, a
;;; record a line) into LISTA, puts 'A' in RES and waits for $22, while the
;;; gate changes D3:'s disk; then lists D3: again into LISTB and puts 'B'
;;; in RES.  Each list ends with a zero byte.
;;; ---------------------------------------------------------------------------

              .rtmodel version, "1"
              .rtmodel cpu, "*"

              .public t_start

CIOV:         .equ    0xe456
ICCOM:        .equ    0x0342
ICSTA:        .equ    0x0343
ICBAL:        .equ    0x0344
ICBAH:        .equ    0x0345
ICBLL:        .equ    0x0348
ICBLH:        .equ    0x0349
ICAX1:        .equ    0x034a
ICAX2:        .equ    0x034b
IOCB1:        .equ    0x10
EOL:          .equ    0x9b

RES:          .equ    0x0600          ; what the gate reads and writes
LISTA:        .equ    0x4000
LISTB:        .equ    0x6000

Q:            .equ    0xd0            ; where the next record goes

C_OPEN:       .equ    3
C_GETR:       .equ    5
C_CLOSE:      .equ    12

              .section tcode, root
t_start:      lda     #0
              sta     RES+1
              lda     #'W'
              sta     RES
5$:           lda     RES+1
              cmp     #0x11
              bne     5$
              lda     #.byte0 LISTA
              sta     Q
              lda     #.byte1 LISTA
              sta     Q+1
              jsr     t_list
              lda     #'A'
              sta     RES
10$:          lda     RES+1
              cmp     #0x22
              bne     10$
              lda     #.byte0 LISTB
              sta     Q
              lda     #.byte1 LISTB
              sta     Q+1
              jsr     t_list
              lda     #'B'
              sta     RES
20$:          jmp     20$

;;; D3:'s directory, a record at a time, at Q on; a zero byte after.
t_list:       ldx     #IOCB1
              lda     #C_CLOSE
              sta     ICCOM,x
              jsr     CIOV
              ldx     #IOCB1
              lda     #C_OPEN
              sta     ICCOM,x
              lda     #.byte0 nm_dir
              sta     ICBAL,x
              lda     #.byte1 nm_dir
              sta     ICBAH,x
              lda     #4
              sta     ICAX1,x
              lda     #0
              sta     ICAX2,x
              jsr     CIOV
              bmi     90$
10$:          ldx     #IOCB1
              lda     #C_GETR
              sta     ICCOM,x
              lda     Q
              sta     ICBAL,x
              lda     Q+1
              sta     ICBAH,x
              lda     #40
              sta     ICBLL,x
              lda     #0
              sta     ICBLH,x
              jsr     CIOV
              bmi     90$
              ldx     #IOCB1
              clc
              lda     Q
              adc     ICBLL,x
              sta     Q
              lda     Q+1
              adc     ICBLH,x
              sta     Q+1
              jmp     10$
90$:          ldx     #IOCB1
              lda     #C_CLOSE
              sta     ICCOM,x
              jsr     CIOV
              lda     #0
              tay
              sta     (Q),y
              rts

nm_dir:       .byte   "D3:*.*", EOL
