#!/usr/bin/env python3
"""The 6502 cartridge: a stock 6502 boots into the desktop from it alone.

    make test-cart6

build/gem4xe-6502.car (tools/mkcar.py --g6502, src/cart6.s) carries
build/gem6502.atr -- the 6502 floppy test-g6 boots -- as a ROM disk, D1:,
with G4DOS in its boot bank.  NOTHING IS POKED and no disk is booted.

Booted as test-g6 boots the floppy -- ANTIC and VBXE at 1088K, and a 64K
XL with a 4 MB Axlon (a 600XL with a SUBCart) -- each must reach the
desktop's first turn, the arrow up, and D1:'s window open on a double
click; and

  - the cartridge OFF while the desktop runs: the 6502 system lives in
    $A000-$BFFF, under it (docs/cart6502-plan.md);
  - gem4xe's own SIO pointed at the cartridge's drive (cio6502.s's
    sio_go, $0403), so that its raw frames for D1: are answered there too;
  - on the Axlon run, a different disk in the emulator's real drive 1 --
    the SUBCart's own SIO drive, or a FujiNet's slot -- and the desktop
    still the cartridge's: the ROM drive is D1: whatever else answers.
"""
import os
import re
import sys
import tempfile
import shutil

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")
sys.path.insert(0, os.path.join(ROOT, "tools"))
from a8test.launcher import launch          # noqa: E402
import atr                                  # noqa: E402

CAR = os.path.abspath(os.path.join(ROOT, "build", "gem4xe-6502.car"))
MAP = os.path.abspath(os.path.join(ROOT, "build", "a6.map"))
STATUS = 0x0600
SHARED = (0xD800, 0x2600)           # a program's RAM under the ROM
ARROW_DATA1 = 0x4000
NBANKS = 8
D1_ICON = {"antic": (34, 28), "vbxe": (48, 30)}
CD6_SIO = 0x0403
RUNS = [("1088K", "antic", None), ("1088K", "vbxe", None), ("64K", "antic", "4096K")]


def other_disk(path):
    """Not the cartridge's: an SDFS disk with one file and no G4DOS."""
    img = atr.ATRImage(256, 720)
    fs = atr.Sdfs.format(img, "OTHER")
    fs.add_file("NOTCART.TXT", b"not the cartridge's D1:\n")
    img.save(path)


def main(argv):
    text = open(MAP).read()

    def sym(n):
        return int(re.search(rf"^\s+{n} = ([0-9a-f]+)\s*$", text, re.M).group(1), 16)

    def static(n):
        return int(re.search(rf"^{n} in section 'zdata'  placed at address "
                             rf"([0-9a-f]+)-", text, re.M).group(1), 16)
    fails = []

    def check(cond, msg):
        print(f"  {'ok' if cond else 'FAIL'}: {msg}")
        if not cond:
            fails.append(msg)
        return cond

    work = tempfile.mkdtemp(prefix="cart6-")
    other = os.path.join(work, "other.atr")
    other_disk(other)
    print("gem4xe-cart6: the 6502 cartridge, booted with nothing poked")
    try:
        for mem, scr, axlon in RUNS:
            what = f"{mem} {scr.upper()}" + (f" + Axlon {axlon}" if axlon else "")
            args = ["--cart", CAR]
            if axlon:
                args += ["--axlonmemsize", axlon, "--disk", other]
            emu = launch(tag="cart6" + scr[0] + ("x" if axlon else ""), memsize=mem,
                         vbxe=(scr == "vbxe"), rapidus=False, extra_args=args)
            b = emu.bridge

            def w16(a):
                return b.peek(a) | (b.peek(a + 1) << 8)

            def poke16(a, v):
                b.memload(a, bytes([v & 0xFF, (v >> 8) & 0xFF]))   # one command (m7_form.poke16)

            def shared():
                for _ in range(50):
                    if not b.peek(0xD301) & 1:
                        break
                    b.frames(1)
                return bytes(b.memdump(*SHARED))
            try:
                # THE DISPLAY LIST NEVER WHERE THE CARTRIDGE GOES, while it is
                # read: ANTIC would fetch the cartridge's bytes and wander to
                # $D5xx, which switches the bank under the copy.  Altirra
                # does not show the damage (a MiSTer did, 2026-12-30), so
                # the place is checked.  E:'s own list is there for a frame
                # or two at the start, before cd6_go moves it: two samples
                # running are not that.
                inside = seen = longest = 0
                for i in range(900):
                    b.frames(10)
                    if b.peek(0x0400) == ord("C") and b.peek(0x0602) == 4:
                        seen += 1
                        inside = inside + 1 if 0xA000 <= w16(0x0230) < 0xC000 else 0
                        longest = max(longest, inside)
                    if b.peek(STATUS + 12) == ord("R") or b.peek(STATUS + 4):
                        break
                check(seen > 5 and longest < 2,
                      f"{what}: the display list outside $A000-$BFFF while the cartridge is "
                      f"read ({seen} looks, {longest} running inside)")
                i = i // 10
                for i in range(i, 300):
                    if b.peek(STATUS + 12) == ord("R") or b.peek(STATUS + 4):
                        break
                    b.frames(100)
                b.frames(3000)
                stuck, slot = b.peek(STATUS + 4), b.peek(STATUS + 12)
                nb = b.peek(sym("p6_nbanks"))
                if not check(not stuck and slot == ord("R") and nb == NBANKS,
                             f"{what}: the desktop read into {nb} banks and its first turn "
                             f"ended ('{chr(slot) if slot > 31 else slot}', stop "
                             f"{chr(stuck) if stuck else 'none'}) after {i * 100} frames; "
                             f"want {NBANKS}, 'R', none"):
                    b.screenshot(os.path.join(ROOT, "build", f"cart6-{mem}-{scr}.png"))
                    continue
                got = chr(b.peek(STATUS + 5) or 32)
                check(got == ("V" if scr == "vbxe" else "A"),
                      f"{what}: the screen A6 chose is {got!r}")
                if axlon:
                    check(b.peek(sym("b6_kind")) == ord("A"),
                          f"{what}: on the Axlon's banks ({chr(b.peek(sym('b6_kind')))!r})")
                bank = b.cmd("CART_INFO").get("bank")
                check(bank == -1, f"{what}: the cartridge is off while the desktop "
                                  f"runs (bank {bank})")
                go = w16(sym("sio_go") + 1)
                check(b.peek(sym("sio_go")) == 0x4C and go == CD6_SIO,
                      f"{what}: gem4xe's SIO goes to the cartridge's drive "
                      f"(JMP ${go:04X}; want ${CD6_SIO:04X})")
                pin, ptab = w16(sym("proc_input")), w16(sym("proc_tab"))
                check(pin != ptab, f"{what}: the desktop's process holds the input")
                hot = (w16(static("cur_xhot")), w16(static("cur_yhot")))
                row1 = w16(static("cur_data") + 2)
                check(hot == (0, 0) and row1 == ARROW_DATA1,
                      f"{what}: the arrow is up (hot spot {hot}, row 1 ${row1:04X})")
                ptr = sym("ptr_state")
                poke16(ptr + 6, 0)
                poke16(ptr, D1_ICON[scr][0])
                poke16(ptr + 2, D1_ICON[scr][1])
                b.frames(20)
                for v in (1, 0, 1, 0):
                    poke16(ptr + 4, v)
                    b.frames(4)
                b.frames(5000)
                sh = shared()
                check(b" D1:\\*.* " in sh, f"{what}: D1:'s window opened")
                if axlon:
                    # whichever of the cartridge's programs the window
                    # has room for: ANTIC's shows the first few by name
                    ours = [n for n in (b"CALC.G6A", b"CLOCK.G6A", b"CPANEL.G6A") if n in sh]
                    check(ours and b"NOTCART" not in sh,
                          f"{what}: D1: is the cartridge's ({b', '.join(ours).decode()} listed), not "
                          f"the disk in drive 1 (NOTCART.TXT)")
            finally:
                emu.stop()
    finally:
        shutil.rmtree(work, ignore_errors=True)
    print(f"gem4xe-cart6: {'PASS' if not fails else 'FAIL'} -- the 6502 cartridge on "
          f"three machines, {len(fails)} problem(s)")
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
