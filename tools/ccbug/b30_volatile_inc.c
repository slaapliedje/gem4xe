/* B30 -- `++` of a volatile byte is an internal compiler error in 5.18.6
 * and 5.19 (5.18.4 compiles it), so this file is compiled on its own
 * and the outcome read from the compiler:
 *
 *   internal error: Translator/Target/WDC65816/Compiler/CGHelpers.hs:
 *   (849,11)-(853,25): Non-exhaustive patterns in case
 *
 * Every -O level, small data model (the large one compiles); `++vc`,
 * `vc--`, `vc = vc + 1` and `(*p)++` through a volatile byte pointer the
 * same.  A plain byte or a volatile int compiles.  What compiles: the
 * byte read into a local, the local plus one stored back (src/a6_evt.c,
 * the programs-started count; bugs.c's B16 helper).  cc6502 has it too,
 * as C11 (b6/c11_volatile_inc.c). */
volatile unsigned char b30_vc;

void b30(void) { b30_vc++; }
