/* fselrsc6502.c -- the file selector's .RSC bytes on the 6502, and the
 * copy of them into its far block (src/aes/fsel.c, fs_input).
 *
 * In a bank of their own beside the code that copies them (bank 5,
 * tools/bsp6502/rules.mk): bank 8, the selector's, has no room for both.
 * The copy goes a near piece at a time, because far_put maps the far side
 * into the same $4000-$7FFF window these bytes are seen in. */
#include "portab.h"
#include <string.h>
#include "sys/farmem.h"
#include "fsel_rsc.h"
#include "fsel_rsc.c"

void fs_rsc_put(uint32_t dst)
{
    uint8_t piece[32];
    uint16_t k, n;

    for (k = 0; k < FS_RSC_SIZE; k = (uint16_t)(k + n)) {
        n = (uint16_t)(FS_RSC_SIZE - k);
        if (n > sizeof piece)
            n = sizeof piece;
        /* fs_rsc is declared FAR for the 65C816; here it is in this
         * function's own bank, mapped while it runs (farscan) */
        memcpy(piece, (const uint8_t *)fs_rsc + k, n);
        far_put(dst + k, piece, n);
    }
}
