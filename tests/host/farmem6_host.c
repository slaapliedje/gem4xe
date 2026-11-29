/* farmem6_host.c -- src/sys/farmem.c's 6502 build on the host: the table
 * reached through far_get and far_put (FBE_*, fb_shift) over 16 MB of
 * host memory.  tests/host/test_farmem6.py feeds it requests, one a line
 * ("alloc N 0", "free ADDR 0", "fown OWNER 0", ...), and reads back the
 * answer and the whole table after each, to hold against tools/farref.py.
 *
 *     farmem6_host FIRST_BANK LAST_BANK < requests */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "portab.h"
#include "sys/farmem.h"
static uint8_t *mem;
void far_get(uint8_t *d, uint32_t s, uint16_t n) { memcpy(d, mem + s, n); }
void far_put(uint32_t d, const uint8_t *s, uint16_t n) { memcpy(mem + d, s, n); }
void far_copy(uint32_t d, uint32_t s, uint16_t n) { memmove(mem + d, mem + s, n); }
int main(int argc, char **argv)
{
    char op[16]; unsigned long a, b2;
    mem = calloc(1, 16u << 20);
    farmem.first_bank = (uint8_t)atoi(argv[1]); farmem.last_bank = (uint8_t)atoi(argv[2]);
    farmem.banks = farmem.last_bank - farmem.first_bank + 1;
    far_heap_init();
    while (scanf("%15s %lu %lu", op, &a, &b2) == 3) {
        unsigned long r = 0;
        if (!strcmp(op, "alloc")) r = far_alloc(a);
        else if (!strcmp(op, "span")) r = far_alloc_span(a);
        else if (!strcmp(op, "page")) r = far_alloc_page(a, b2);
        else if (!strcmp(op, "top")) r = far_alloc_top(a);
        else if (!strcmp(op, "banks")) r = far_alloc_banks((uint16_t)a);
        else if (!strcmp(op, "free")) r = far_free(a);
        else if (!strcmp(op, "fown")) { far_free_owner((uint8_t)a); r = 0; }
        else if (!strcmp(op, "fsub")) { far_free_sub((uint8_t)a, (uint8_t)b2); r = 0; }
        else if (!strcmp(op, "owner")) { far_owner = (uint8_t)a; far_tag = (uint8_t)b2; }
        printf("%lu", r);
        {   unsigned i; uint32_t t = far_table;
            for (i = 0; i < far_blocks; i++) {
                uint32_t x[2]; memcpy(x, mem + t + i * 8, 8);
                printf(" %lx:%lx", (unsigned long)x[0], (unsigned long)x[1]);
            }
        }
        printf("\n"); fflush(stdout);
    }
    return 0;
}
