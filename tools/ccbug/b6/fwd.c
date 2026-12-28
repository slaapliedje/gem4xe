/* C4's first caller found, which does not show it here, alone so that it is not inlined into main (which is C9):
 * its own first two parameters forwarded as the callee's first two,
 * beside the addresses of six locals */
#include <stdint.h>
typedef short WORD;
int c4_take(uint32_t tree, WORD obj, uint32_t *spec, WORD *state, WORD *type,
            WORD *flags, int *t, WORD *th);
int c4_bug(uint32_t tree, WORD obj, WORD new_state)
{
    WORD flags, type, th, state;
    uint32_t spec;
    int t[4];
    int r = c4_take(tree, obj, &spec, &state, &type, &flags, t, &th);
    return r && state != new_state;
}

/* C4 REPRODUCED (2026-12-27), -O2 only: _LoadVspEA writes the address of a
 * local into a register pair, and the compiler goes on as if the pair held
 * what it did before.  Here a was in it, and is not put back: c4_g gets the
 * address for a. */
void c4_g(int a, int b, int c, int d, int *p);
void c4_h(int a);
int c4_r(int a, int b, int c, int d, int *p);
int c4_lost_bug(int a)
{
    int n = 0;
    c4_g(a, 1, 2, 3, &n);
    c4_h(a);
    return n;
}
int c4_lost_fix(int a)
{
    int n = 0, *p = &n;
    c4_g(a, 1, 2, 3, p);
    c4_h(a);
    return n;
}
/* ...and here n's 0 was, both bytes alike, so the low byte of the address
 * is not loaded: &r goes out as its high byte twice */
int c4_half_bug(int a)
{
    int n = 0, r = c4_r(a, 1, 2, 3, &r);
    return r;
}
int c4_half_fix(int a)
{
    int n = 0, r, *p = &r;
    r = c4_r(a, 1, 2, 3, p);
    return r;
}
