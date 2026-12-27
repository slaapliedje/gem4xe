/* keep6502.h -- what the 6502's shell keeps in far memory between
 * programs (src/sys6502/keep6502.c).  ONE ENTRY for all of it: each
 * function called across a bank costs six resident bytes, and there are
 * hardly any. */
#ifndef KEEP6502_H
#define KEEP6502_H

#include <stdint.h>

#define KEEP_HDR    0   /* a program's header is in p6_buf, a bytes */
#define KEEP_NEW    1   /* it is read, its name in p6_buf; a: the desktop */
#define KEEP_FIND   2   /* the name in p6_buf: 1 if it is ready to run */
#define KEEP_END    3   /* the program ended; a: it was the desktop */
#define KEEP_RSC    4   /* a: a resource's CIO name; its copy, or 0 */
#define KEEP_RSCEND 5   /* a: that copy has been read */
#define KEEP_FLUSH  6   /* something is about to be written to a disk */
#define KEEP_PURGED 7   /* a: a block far_purge_hook names */

#define KEEP_RSCLEN 32  /* in a resource's copy: its length, a WORD */
#define KEEP_RSCAT  36  /* ...and its bytes */

uint32_t keep6(uint8_t op, uint32_t a);

#endif
