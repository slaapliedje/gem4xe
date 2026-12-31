#!/usr/bin/env python3
"""The desktop shows every file of a folder, or a slider that reaches it.

An item in a window is an object of the desktop's one screen tree, and
the tree holds NUM_ITEMS of them (src/desk/desk.h).  There were sixteen:
a window over the whole screen showed the first thirteen files of a
folder, its slider full, and nothing on the screen said there were more.

The G4DOS system floppy with two folders of the gate's own:

  1  MANY24, 24 files, its window full: all 24 are in it at once.
  2  MANY60, 60 files, its window full: the down arrow, pressed until the
     view stops, has shown all 60.
  3  the same with the free items cut to eight, as other windows would
     take them: fewer rows, and the arrow still reaches all 60.

    make test-m72
"""
import atexit
import os
import shutil
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(ROOT, "tools"))
from a8test.launcher import launch            # noqa: E402
import symfile, atr                           # noqa: E402
from shots import (Tour, boot, poke16, children, obj, cstring,   # noqa: E402
                   PTR_NONE, SYMS)
from aesref import W_FULLER, W_UPARROW, W_DNARROW, W_CLOSER, OBJ_SIZE   # noqa: E402
from deskref import g_offset, WNODE_SIZE, WOBS_START         # noqa: E402

BUILD = os.path.join(ROOT, "build")
OUT = os.path.join(BUILD, "shots", "m72")
SCARCE = 8
problems = []


def check(ok, what):
    print(f"  {'ok' if ok else 'FAIL'}: {what}")
    if not ok:
        problems.append(what)
    return ok


def main():
    os.makedirs(OUT, exist_ok=True)
    syms = symfile.load(SYMS)
    work = tempfile.mkdtemp(prefix="m72-")
    atexit.register(shutil.rmtree, work, True)
    disk = os.path.join(work, "m72.atr")
    shutil.copy(os.path.join(BUILD, "gem-sys.atr"), disk)
    img = atr.ATRImage.load(disk)
    fs = atr.open_fs(img)
    want = {}
    for n in (24, 60):
        fs.mkdir(f"MANY{n}")
        want[n] = {f"F{i:02d}.TXT" for i in range(n)}
        for f in sorted(want[n]):
            fs.add_file(f"MANY{n}>{f}", b"x\x9b")
    img.save(disk)

    emu = launch(tag="m72", memsize="1088K", extra_args=["--disk", disk])
    b = emu.bridge
    try:
        boot(b, syms, OUT)
        poke16(b, syms["ptr_state"] + 6, PTR_NONE)
        t = Tour(b, syms, OUT)
        b.frames(10)

        def wnode():
            """The one open window: its box, first row, rows shown, rows."""
            base = t.G() + g_offset("g_wlist")
            for i in range(4):
                w = base + i * WNODE_SIZE
                if b.peek16(w) not in (0, 0xFFFF):
                    return tuple(b.peek16(w + o) for o in (2, 4, 10, 12))
            raise RuntimeError("no window is open")

        def names():
            tree = t.g_screen()
            return {cstring(b, obj(b, tree, i)["spec"] + 34).strip()
                    for i in children(b, tree, wnode()[0])}

        def step(arrow):
            """The arrow pressed until the view moves: a press that lands
            while the window is still being drawn is not seen, so the end
            of the listing is three that change nothing."""
            top = wnode()[1]
            for _ in range(3):
                t.click(t.gadget(arrow))
                if wnode()[1] != top:
                    return True
            return False

        def all_seen():
            """Every name the window shows from its top to its end."""
            while step(W_UPARROW):
                pass
            seen = names()
            while step(W_DNARROW):
                seen |= names()
            return seen

        def cut_free(n):
            """The free chain ended after n items (deskobj.c obj_ialloc)."""
            tree, i = t.g_screen(), b.peek16(t.G() + g_offset("g_screenfree"))
            for _ in range(n - 1):
                i = b.peek16(tree + i * OBJ_SIZE)
                assert WOBS_START <= i < 0x8000, "the chain is shorter already"
            poke16(b, tree + i * OBJ_SIZE, 0xFFFF)

        t.dclick(t.desk_icon("DISK D1:"))
        t.dclick(t.item("MANY24"))
        t.click(t.gadget(W_FULLER))
        t.shot("24")
        got = names()
        check(got == want[24], f"24 files, a full window: {len(got)} of them in it")

        t.click(t.gadget(W_CLOSER))             # up to the root again
        t.dclick(t.item("MANY60"))
        t.shot("60")
        got = all_seen()
        check(got == want[60], f"60 files: the down arrow showed {len(got)}")
        t.shot("60-end")

        t.click(t.gadget(W_FULLER))             # small, then few items left
        cut_free(SCARCE)
        t.click(t.gadget(W_FULLER))
        t.shot("scarce")
        _, _, rows, vrows = wnode()
        check(rows < vrows, f"items short: {rows} rows counted as shown, of {vrows}")
        got = all_seen()
        check(got == want[60], f"items short: the down arrow showed {len(got)} of 60")
        t.shot("scarce-end")
    finally:
        emu.stop()
    print(f"gem4xe-m72: {'FAIL' if problems else 'PASS'} -- every file of a "
          f"folder, {len(problems)} problem(s)")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
