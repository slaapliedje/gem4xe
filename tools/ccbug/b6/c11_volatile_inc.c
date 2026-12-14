/* C11: `++` of a volatile byte: internal error, any -O, 5.18.6 and 5.19
 * (5.18.4 compiles it); B30 on cc65816.  Read it into a local first. */
volatile unsigned char c11_vc;
void c11(void) { c11_vc++; }
