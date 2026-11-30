#!/usr/bin/env python3
"""G4DOS with the disk in a drive changed under it (docs/fujinet-plan.md,
step 6): a FujiNet mount does exactly that, and so does a floppy swapped.

    make test-fdswap

D1: holds G4DOS and, as GEM.COM, tests/emu/fdswap.s, which G4DOS's loader
runs.  It lists D3: (disk A), waits while the gate puts disk B in D3:,
then lists D3: again.  Both disks are made here with tools/atr.py, alike
-- the same size, the root directory's map page at the same sector --
except where the root directory's SECOND sector is: A's fourteen small
files leave it at one place, B's fourteen large ones at another.  A DOS
that kept A's map page would read B's directory through it: its first
sector right, then a sector of B's file data, so B's last names missing.

  - the first listing is A's fourteen names;
  - the second is B's fourteen names, and none of A's.

Before the fix (src/fdos.s, fd_super: the map buffer forgotten at every
open, as the data buffer was), the second listing was B's first ten.
"""
import os
import re
import struct
import sys
import tempfile
import shutil

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(ROOT, "tools"))

from a8test.launcher import launch            # noqa: E402
import atr, mkxex, mkfloppy                   # noqa: E402

BUILD = os.path.join(ROOT, "build")
RES = 0x0600
LISTA, LISTB = 0x4000, 0x6000
N = 14

problems = []


def check(ok, what):
    print(f"  {'ok' if ok else 'FAIL'}: {what}")
    if not ok:
        problems.append(what)
    return ok


def program():
    segs, syms = mkxex.read_elf(os.path.join(BUILD, "fdswap.elf"))
    xex = b"\xff\xff"
    for addr, data in segs:
        xex += mkxex.seg(addr, data)
    return xex + mkxex.seg(mkxex.RUNAD, struct.pack("<H", syms["t_start"]))


def boot_disk(path):
    img = atr.ATRImage(256, 720)
    fs = atr.Sdfs.format(img, "G4SWAP")
    fs.add_file("GEM.COM", program())
    b1, b23, dos = mkfloppy.fdos_parts(ROOT)
    fs.boot_gem4xe(b1, b23, dos)
    img.save(path)


def data_disk(path, prefix, size):
    img = atr.ATRImage(256, 720)
    fs = atr.Sdfs.format(img, "SWAP")
    for i in range(N):
        fs.add_file(f"{prefix}FILE{i:02d}.DAT", bytes([i]) * size)
    img.save(path)
    return fs


def names(blob):
    text = blob.split(b"\0")[0].replace(b"\x9b", b"\n").decode("latin-1")
    return re.findall(r"\b([AB]FILE\d\d)\b", text), text


def main():
    print("G4DOS: D3:'s disk changed under it")
    work = tempfile.mkdtemp(prefix="fdswap-")
    try:
        boot, a, b_ = (os.path.join(work, n) for n in ("boot.atr", "a.atr", "b.atr"))
        boot_disk(boot)
        fa = data_disk(a, "A", 100)
        fb = data_disk(b_, "B", 3000)
        da, db = fa._data_sectors(fa.root_map)[:2], fb._data_sectors(fb.root_map)[:2]
        check(fa.root_map == fb.root_map and da[0] == db[0] and da[1] != db[1],
              f"the disks alike but for the root directory's second sector: map "
              f"{fa.root_map}/{fb.root_map}, sectors {da} and {db}")
        emu = launch(tag="fdswap", memsize="1088K", extra_args=["--disk", boot])
        b = emu.bridge

        def done(c):
            return b.peek(RES) == ord(c)
        try:
            b.mount(2, a)
            # THE HANDSHAKE (fdswap.s): 'W', then our $11 -- sent again for
            # as long as 'W' stands, so that a $11 the program cleared as it
            # started is not lost -- and only then is 'A' its own
            f, went = 0, False
            while f < 6000 and not (went and done("A")):
                if done("W"):
                    b.poke(RES + 1, 0x11)
                    went = True
                b.frames(50)
                f += 50
            if not check(went and done("A"), f"D3: listed the first time, by frame {f}"):
                return
            got, text = names(bytes(b.memdump(LISTA, 0x2000)))
            check(got == [f"AFILE{i:02d}" for i in range(N)], f"disk A's {N} names: {got}")
            b.mount(2, b_)
            b.poke(RES + 1, 0x22)
            f = 0
            while f < 6000 and not done("B"):
                b.frames(50)
                f += 50
            if not check(done("B"), f"D3: listed again, by frame {f}"):
                return
            got, text = names(bytes(b.memdump(LISTB, 0x2000)))
            check(got == [f"BFILE{i:02d}" for i in range(N)],
                  f"after the swap, disk B's {N} names and none of A's: {got}")
        finally:
            emu.stop()
    finally:
        shutil.rmtree(work, ignore_errors=True)
    print("fdswap: " + ("OK" if not problems else f"{len(problems)} FAILED"))
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
