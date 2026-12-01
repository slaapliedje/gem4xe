;;; ---------------------------------------------------------------------------
;;; cart6.scm -- the 6502 cartridge's boot bank (src/cart6.s).
;;;
;;; The bootstrap runs where it is, $A000-$A3FF; G4DOS ($A400) and the RAM
;;; image ($B800) are placed by tools/mkcar.py, which also copies the two
;;; RAM sections' bytes there.  The RAM sections are linked where they RUN:
;;; the resident part in the cassette buffer, $0400-$047F, which must stay
;;; within it (gem4xe's page 5 starts at $0480), and the boot's tail after.
;;; $BFFA-$BFFF is the header the OS reads (src/cart.scm says what).
;;; ---------------------------------------------------------------------------

(define (cart6-layout)
  (list
    (list 'memory 'CartCode
          '(address (#xa000 . #xa3ff))
          '(section cart6code))
    (list 'memory 'Res
          '(address (#x400 . #x47f))
          '(section cd6res))
    (list 'memory 'Boot
          '(address (#x480 . #x5ff))
          '(section cd6boot))
    (list 'memory 'CartHdr
          '(address (#xbffa . #xbfff))
          '(section carthdr))))
