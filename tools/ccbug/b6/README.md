# cc6502 bugs, run in Calypsi's own simulator

    python3 tools/ccbug/b6/check6.py --calypsi DIR [--calypsi DIR2]   # a Calypsi 6502 install

bugs6.c, other.c and fwd.c are built with `--core 6502` at -O0 and -O2,
linked `--semi-hosted` with linker.scm (Calypsi's example/minimal map with
the switch section printf needs), and run in db6502.  Each bug prints its
expected and actual value beside the shape gem4xe uses instead.  c8, c9,
c10 and c11 each crashed a compiler and are only compiled.

| | shape | 5.18 | 5.18.4 | 5.19 |
|---|---|---|---|---|
| C1 | `(uint8_t)(k + 1)` widened: high byte $FF | wrong | wrong | fixed |
| C2 | `(uint8_t)(a >> 16) == 0` tests bits 16-31 | wrong | wrong | fixed |
| C3 | `_Mul16to32`: low two bytes swapped (9 * 40 = $6801) | wrong | wrong | fixed |
| C4 | `g(a, 1, 2, 3, &n); h(a);`: g gets `&n` for a, -O2 | wrong | wrong | **wrong** |
| C5 | a uint32 forwarded as its hi, lo words: low twice | wrong | wrong | fixed |
| C6 | `(({ put(p) }), p += 1)`: put gets p + 1 | wrong | wrong | fixed |
| C7 | `a[3] = a[1] + 13` becomes `a[3] += 13` | wrong | fixed | fixed |
| C8 | `(unsigned)&s.b`: internal error | crash | crash | fixed |
| C9 | inlined `return take(&local)`: internal error, -O1/-O2 (cc65816 too) | crash | crash | fixed |
| C10 | `if ((x, -1) < 0)`, `--core 6502`: BIT #255 | crash | crash | fixed |
| C11 | `++` of a volatile byte: internal error (5.18.6 too; Calypsi #109) | ok | ok | **crash** |
| C12 | `le16(p) \| (uint32_t)le16(p + 2) << 16`: the first call's word twice | wrong | wrong | **wrong** |

C4 is `_LoadVspEA`: it writes a local's address into a register pair,
and at -O2 the compiler goes on as if the pair held what it did before.
Two shapes, both in fwd.c and both wrong from 5.18 to 5.19:

    int n = 0;  g(a, 1, 2, 3, &n);  h(a);     /* g gets &n for a */
    int n = 0, r = g(a, 1, 2, 3, &r);         /* &r, high byte twice */

It needs the address to go on the C stack (the ninth argument byte or
later).  The address in a pointer variable first, or a static, is right.
tools/bsp6502/b6asm.py reads the build's assembly for both, and test-e6
fails with objc.c's cure taken out.
`make b6asm` stays in `make test`.

C4'S SECOND SHAPE (found 2026-12-27): the `&local` itself reaches
the C stack as its high byte twice -- `lda zp:_Zp+1; sta (_Vsp),y; dey;
sta (_Vsp),y` after `_LoadVspEA` -- so the callee gets a pointer to
nowhere it meant.  GemARC's arc_add -> `arc_list(archive, list, max,
&n)` wrote its count into GemARC's data and dropped every old member
from the archive it rewrote; ctrl.c's slider page -> `ob_offset(...,
&elev_x, &elev_y)` wrote through a stray pointer in the system.  b6asm
reports this form too (its self-test's "half an address"); the cure is
the same, the address of a static.

C12 (GemARC's le32, 2026-12-27): two calls' 16-bit results joined with
`|` into a uint32_t come out as the first one twice (300 read as
$012C012C); four rd8 calls joined, or two joined with `^`, come out
right.  Written byte by byte in arcfile.c.  b6scan (C1, C2) and the multiply
that stood in for C3 are gone with 5.18.  C11's shape is written
`uint8_t n = v; v = n + 1;`.

The exit status counts the workaround shapes that came out wrong.
