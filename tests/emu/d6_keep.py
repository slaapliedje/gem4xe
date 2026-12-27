#!/usr/bin/env python3
"""d6_keep.py -- make test-d6keep: programs kept in far memory between runs
on a stock 6502 (docs/6502.md, "Kept programs"; src/sys6502/keep6502.c).

The 6502 floppy, build/gem6502.atr, boots by itself into the desktop with
REAL SERIAL TIMING (--nosiopatch): what is kept is worth the seconds it
saves, and under --siopatch there are none.  Then, naming what A6 runs
next (g6_run) and ending what runs:

  - the calculator is read, and the desktop comes back from its kept
    banks, no reading, in a fraction of the first start's time;
  - the calculator again: compared with the file, not read;
  - THE DISK CHANGED while it runs, for one with nothing on it: the
    desktop comes back all the same;
  - a disk whose CALC.G6A is another program: that one runs, not the kept;
  - THE HEAP FILLED (src/a6_evt.c, host_fill): what was kept is purged,
    and the next run reads the file again.

    python3 tests/emu/d6_keep.py [--time]     (--time: the timings only)
"""
import os
import re
import sys
import tempfile

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import a8test.launcher as L                 # noqa: E402
import atr                                  # noqa: E402
import mkfloppy                             # noqa: E402

BUILD = os.path.join(ROOT, "build")
STATUS = 0x0600
SHARED = (0xD800, 0x2600)


def main(argv):
    timing = "--time" in argv
    fails = []

    def check(cond, msg):
        print(f"  {'ok' if cond else 'FAIL'}: {msg}")
        if not cond:
            fails.append(msg)
        return cond

    amap = open(os.path.join(BUILD, "a6.map")).read()

    def sym(n):
        m = (re.search(rf"^{n} in section '\w+'\s+placed at address ([0-9a-f]+)", amap, re.M)
             or re.search(rf"^\s+{n} = ([0-9a-f]+)\s*$", amap, re.M))
        return int(m.group(1), 16) if m else None

    print("gem4xe-d6keep: programs kept between runs, on a stock 6502, real SIO")
    L.BASE_ARGS = ["--nosiopatch" if a == "--siopatch" else a for a in L.BASE_ARGS]
    work = tempfile.mkdtemp(prefix="d6keep")
    disk = os.path.join(BUILD, "gem6502.atr")
    blank = os.path.join(work, "blank.atr")
    atr.ATRImage(256, 1440).save(blank)
    other = os.path.join(work, "other.atr")
    os.chdir(ROOT)
    mkfloppy.build(other, (), None, None,
                   [("build/clock6.g6a", n) if n == "CALC.G6A" else (p, n)
                    for p, n in mkfloppy.G6502], [], (), "GEM6502", shell=False)
    emu = L.launch(tag="d6keep", memsize="1088K", vbxe=True, rapidus=False,
                   extra_args=["--disk", disk])
    b = emu.bridge
    ptr = sym("ptr_state")
    hits_at = sym("keep6_hits")

    def hits():
        return b.peek(hits_at) if hits_at else 0

    def shared():
        for _ in range(50):
            if not b.peek(0xD301) & 1:
                break
            b.frames(1)
        return bytes(b.memdump(*SHARED))

    def click(x, y):                    # as tests/emu/apps6.py's
        raw = bytes([x & 0xFF, x >> 8, y & 0xFF, y >> 8])
        seen = sym("ptr_seen")
        b.memload(ptr, raw)
        for k in range(400):
            b.frames(5)
            if (b.peek16(seen), b.peek16(seen + 2)) == (x, y):
                break
            if k % 20 == 19:
                b.memload(ptr, raw)
        b.joy(1, "centre", True)
        b.frames(6)
        b.joy(1, "centre", False)

    def name_next(n):
        b.memload(sym("g6_run"), n.encode() + b"\0")

    def turn(end, what, limit=9000):
        """end() ends what runs; frames until the next one waits, or None."""
        n0 = b.peek(STATUS + 0x3E)
        b.poke(STATUS + 12, 0)              # its 'R' is the last one's until then
        end()
        t = 0
        for _ in range(limit // 5):
            b.frames(5)
            t += 5
            if b.peek(STATUS + 0x3E) != n0 and b.peek(STATUS + 12) == ord("R"):
                break
        else:
            b.screenshot(os.path.join(BUILD, "d6keep.png"))
            raise RuntimeError(f"{what}: nothing after {t} frames (stop "
                               f"{b.peek(STATUS + 4)}, slot {b.peek(STATUS + 12)})")
        b.frames(400)
        return t / 50

    def quit_desk():
        b.key("Q", ctrl=True)

    def quit_calc():
        click(*CALC_QUIT)

    def run_calc(what):
        name_next("D1:CALC.G6A")
        return turn(quit_desk, what)

    try:
        t = 0
        while b.peek(STATUS + 12) != ord("R") and t < 12000:
            b.frames(20)
            t += 20
        print(f"  (the boot, to the desktop's first wait: {t / 50:.1f} s)")
        b.frames(1500)
        t1 = run_calc("the calculator, first")
        d1 = turn(quit_calc, "the desktop, back")
        h1 = hits()
        t2 = run_calc("the calculator, again")
        h2 = hits()
        d2 = turn(quit_calc, "the desktop, back again")
        print(f"  the calculator: {t1:.1f} s, again {t2:.1f} s; "
              f"back to the desktop: {d1:.1f} s, again {d2:.1f} s")
        name_next("D1:DUP.G6A")             # a bigger one, 16 KB
        u1 = turn(quit_desk, "DUP, first")
        turn(quit_desk, "the desktop, after DUP")
        name_next("D1:DUP.G6A")
        u2 = turn(quit_desk, "DUP, again")
        turn(quit_desk, "the desktop, after DUP again")
        print(f"  DUP: {u1:.1f} s, again {u2:.1f} s")
        if timing:
            return 0
        h3 = hits()
        check(h3 == 6, f"DUP too: {h3} kept starts; want 6")
        check(h1 == 1 and h2 == 2, f"kept: the desktop's return, then the calculator "
                                   f"({h1}, {h2} programs started without a read; want 1, 2)")
        # without the kept programs, 2026-12-27: 16.2 s back to the desktop,
        # DUP 13.1 s both times, the calculator 5.2 and 5.3
        check(d1 < 8 and t2 < t1 and u2 < u1 - 2.5,
              f"...the desktop in {d1:.1f} s, want under 8; the calculator sooner; "
              f"DUP in {u2:.1f} s of {u1:.1f}, want 2.5 less")
        check(b"DISK D1:" in shared(), "the desktop built its desk again")
        run_calc("the calculator, before the change")
        b.mount(0, blank)
        d3 = turn(quit_calc, "the desktop, with another disk in D1:")
        check(b"DISK D1:" in shared() and hits() == h3 + 2,
              f"the disk changed for an empty one: the desktop back in {d3:.1f} s, its desk "
              f"up ({hits()} kept starts; want {h3 + 2})")
        b.mount(0, other)
        h = hits()
        run_calc("another CALC.G6A")
        new = shared()
        check(hits() == h and b"CLOCK.RSC" in bytes(b.memdump(0xC000, 0x1000)) + new,
              f"a disk with another program as CALC.G6A: that one runs, not the kept "
              f"({hits() - h} kept; want 0)")
        turn(lambda: click(*CLOCK_QUIT), "the desktop, after the clock")
        b.poke(STATUS + 0x3C, ord("F"))
        for _ in range(200):
            b.frames(50)
            if b.peek(STATUS + 0x3C) == ord("f"):
                break
        purged = b.peek(STATUS + 0x3A)
        h = hits()
        b.mount(0, disk)
        run_calc("the calculator, after the purge")
        check(purged >= 4 and hits() == h,
              f"the heap filled: {purged} blocks purged, and the calculator read again "
              f"({hits() - h} kept; want 0)")
        d4 = turn(quit_calc, "the desktop, after the purge")
        check(b"DISK D1:" in shared(), f"...and the desktop after it ({d4:.1f} s)")
        check(not b.peek(STATUS + 4) and not b.peek(sym("gem_bad")),
              "nothing stopped, no call refused")
    finally:
        emu.stop()
    print(f"gem4xe-d6keep: {'PASS' if not fails else 'FAIL'} -- {len(fails)} problem(s)")
    return 1 if fails else 0


sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from apps6 import CALC_KEYS, CLOCK_QUIT     # noqa: E402
CALC_QUIT = CALC_KEYS["QUIT"]

if __name__ == "__main__":
    sys.exit(main(sys.argv))
