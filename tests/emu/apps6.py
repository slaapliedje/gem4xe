#!/usr/bin/env python3
"""The calculator, the clock and Mines as 6502 programs (make test-apps6).

Each is the 65C816's own source built for a stock 6502
(tools/bsp6502/rules.mk, app6): build/a6d-aboot.atr in D1: holds the
system and the programs' resources, and the program alone on
build/a6d-app-NAME.atr in D2:, which the system starts at the go as
FUJINET's gate does (tests/emu/fujinet.py --6502).

The program's own variables are read by name from its map, in the RAM
under the ROM (src/app/gemappm6502.scm); the screen positions clicked
were taken from this gate's own screenshots, and each click is checked
by what the program then holds, not by the picture.

    python3 tests/emu/apps6.py [--probe NAME]
"""
import os
import re
import hashlib
import shutil
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.join(HERE, "..", "..")
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(ROOT, "tools"))
from a8test.launcher import launch, config_dir_for  # noqa: E402
import atr                                    # noqa: E402

BUILD = os.path.abspath(os.path.join(ROOT, "build"))
OUT = os.path.join(BUILD, "shots", "apps6")
STATUS = 0x0600

problems = []


def check(ok, what):
    print(("  ok   " if ok else "  FAIL ") + what)
    if not ok:
        problems.append(what)
    return ok


def sym(n, text):
    m = re.search(rf"^{n} in section '\w+'\s+placed at address ([0-9a-f]+)", text, re.M)
    if m:
        return int(m.group(1), 16)
    return int(re.search(rf"^\s+{n} = ([0-9a-f]+)\s*$", text, re.M).group(1), 16)


class Machine:
    def __init__(self, name, work, more=()):
        """D1: the system, D2: the program, D3: on, `more` (paths).  Every
        disk is attached at launch and writable: what the program writes
        lands in the emulator's disk_state, which written() reads."""
        self.name = name
        self.amap = open(os.path.join(BUILD, "a6.map")).read()
        self.pmap = open(os.path.join(BUILD, f"{name}6.map")).read()
        boot = os.path.join(work, "boot.atr")
        prog = os.path.join(work, "prog.atr")
        shutil.copy(os.path.join(BUILD, "a6d-aboot.atr"), boot)
        shutil.copy(os.path.join(BUILD, f"a6d-app-{name}.atr"), prog)
        tag = f"apps6-{name}"
        self.disks = [boot, prog] + list(more)
        self.state = {}
        args = ["--bootrw"]
        for d in self.disks:
            sha = hashlib.sha256(open(d, "rb").read()).hexdigest()
            self.state[d] = os.path.join(config_dir_for(tag), "disk_state", sha, "disk.atr")
            shutil.rmtree(os.path.dirname(self.state[d]), ignore_errors=True)
            args += ["--disk", d]
        self.emu = launch(tag=tag, memsize="1088K", vbxe=True, rapidus=False,
                          extra_args=args)
        b = self.b = self.emu.bridge
        b.frames(500)
        for _ in range(0, 9000, 50):
            b.frames(50)
            if bytes(b.memdump(STATUS, 3)) == b"A6K" or b.peek(STATUS + 4):
                break
        b.poke(STATUS + 12, 2)              # the program in D2:, at the go
        b.poke(STATUS + 6, 1)
        self.ptr = sym("ptr_state", self.amap)
        self.n = 0

    def written(self, k):
        """Drive k+1's image as the program left it (after stop())."""
        p = self.state[self.disks[k]]
        with open(p if os.path.exists(p) else self.disks[k], "rb") as f:
            return f.read()

    def rom_out(self):
        for _ in range(50):
            if not self.b.peek(0xD301) & 1:
                return
            self.b.frames(1)

    def started(self):
        stuck = self.b.peek(STATUS + 4)
        if stuck:
            raise RuntimeError(f"the system stopped: ${STATUS + 4:04X} = {chr(stuck)!r}")
        return self.b.peek(STATUS + 12) == ord("R")

    def mem(self, n, size):
        self.rom_out()
        return bytes(self.b.memdump(sym(n, self.pmap), size))

    def word(self, n):
        v = int.from_bytes(self.mem(n, 2), "little")
        return v - 0x10000 if v & 0x8000 else v

    def long(self, n):
        v = int.from_bytes(self.mem(n, 4), "little")
        return v - 0x100000000 if v & 0x80000000 else v

    def settle(self, limit=3000):
        p0 = os.path.join(OUT, "settle.png")
        last = None
        for _ in range(0, limit, 30):
            self.b.frames(30)
            self.b.screenshot(p0)
            with open(p0, "rb") as f:
                now = f.read()
            if now == last:
                return True
            last = now
        return False

    def shot(self, what):
        self.n += 1
        p = os.path.join(OUT, f"{self.name}-{self.n:02d}-{what}.png")
        self.b.screenshot(p)
        return p

    def here(self):
        return (self.b.peek16(self.ptr), self.b.peek16(self.ptr + 2))

    def move(self, xy):
        """The pointer to xy, written whole and written again until the
        system has drawn it there (tests/emu/n6_menu.py: the mouse's poll
        adds its counts to ptr_state every pass and can lose a write)."""
        b = self.b
        seen = sym("ptr_seen", self.amap)
        raw = bytes([xy[0] & 0xFF, xy[0] >> 8, xy[1] & 0xFF, xy[1] >> 8])
        b.memload(self.ptr, raw)
        for k in range(400):
            b.frames(5)
            if (b.peek16(seen), b.peek16(seen + 2)) == tuple(xy):
                return
            if k % 20 == 19:
                b.memload(self.ptr, raw)
        raise RuntimeError(f"the pointer never reached {xy}")

    def click(self, xy):
        """The left button: the ST mouse's, port 2's trigger -- the
        pointer's button word is the poll's to write, not the harness's."""
        self.move(xy)
        self.b.frames(10)
        self.b.joy(1, "centre", True)
        self.b.frames(6)
        self.b.joy(1, "centre", False)
        self.b.frames(6)
        self.settle()

    def press(self, key, done, ctrl=False, tries=3, shift=False):
        """A key, until done() says it was acted on, polled: a 6502 busy
        drawing an alert or a field may not have asked for it yet when it
        comes (tests/emu/n6_menu.py's three tries).  How many it took."""
        for k in range(1, tries + 1):
            self.b.key(key, ctrl=ctrl, shift=shift)
            for _ in range(100):
                self.b.frames(30)
                if done():
                    self.settle()
                    return k
        return 0

    def byte(self, n):
        return self.mem(n, 1)[0]

    def started_count(self):
        return self.b.peek(STATUS + 0x3E)

    def ended(self, n0):
        """The program returned.  Started at the go it stands in the
        desktop's place, so its end is GEM's: $060C 'Q' (src/a6_evt.c,
        host_next) -- or, were there a next, another start counted."""
        return self.b.peek(STATUS + 12) == ord("Q") or self.started_count() != n0

    def until(self, cond, what, limit=6000):
        for _ in range(0, limit, 30):
            if cond():
                return True
            self.b.frames(30)
        return check(cond(), f"{what}, within {limit} frames")

    def stop(self):
        self.emu.stop()

# Screen positions, from this gate's screenshots (a VBXE frame is 672
# wide with the screen from column 16): the panels are form_center'd.
CALC_KEYS = {"7": (260, 93), "6": (340, 116), "*": (380, 116),
             "=": (280, 188), "C": (340, 164), "QUIT": (364, 188)}
CLOCK_QUIT = (320, 144)
MF_MINE, MF_OPEN = 0x10, 0x20
FRESH, PLAYING, WON, LOST = 0, 1, 2, 3


def calc(work):
    print("the calculator, on a stock 6502 with a VBXE")
    m = start("calc", work)
    try:
        m.shot("up")
        check(m.long("shown") == 0, f"up, showing {m.long('shown')}")
        for k in ("7", "*", "6", "="):
            m.click(CALC_KEYS[k])
        m.shot("42")
        check(m.long("shown") == 42, f"7 x 6 = {m.long('shown')}")
        m.click(CALC_KEYS["C"])
        check(m.long("shown") == 0, f"C: {m.long('shown')}")
        n0 = m.started_count()
        m.click(CALC_KEYS["QUIT"])
        m.until(lambda: m.ended(n0), "Quit: the program returned")
    finally:
        m.stop()


def clock(work):
    print("the clock, on a stock 6502 with a VBXE")
    m = start("clock", work)
    try:
        m.shot("up")
        s0 = m.word("second")
        m.b.frames(50 * 6)
        s1 = m.word("second")
        ran = (s1 - s0) % 60
        check(5 <= ran <= 7, f"it ticked: {s0} -> {s1} in 6 seconds of frames")
        m.settle()
        m.shot("ticked")
        n0 = m.started_count()
        m.click(CLOCK_QUIT)
        m.until(lambda: m.ended(n0), "Quit: the program returned")
    finally:
        m.stop()


def mines(work):
    print("Mines, on a stock 6502 with a VBXE")
    m = start("mines", work)
    try:
        def field():
            fw, fh = m.byte("mf_w"), m.byte("mf_h")
            return fw, fh, m.mem("mf_cell", fw * fh)

        def square(c, r):
            fx, fy, cw, ch = m.word("fx"), m.word("fy"), m.word("cw"), m.word("chh")
            m.click((fx + c * cw + cw // 2, fy + r * ch + ch // 2))

        m.shot("up")
        fw, fh, _ = field()
        check(fw == 9 and fh == 9 and m.word("mf_mines") == 10 and m.byte("mf_state") == FRESH,
              f"up: a {fw} x {fh} field, {m.word('mf_mines')} mines, state {m.byte('mf_state')}")
        square(4, 4)
        fw, fh, cells = field()
        mines_at = [i for i, c in enumerate(cells) if c & MF_MINE]
        check(m.byte("mf_state") == PLAYING and cells[40] & MF_OPEN and len(mines_at) == 10,
              f"the first click opened the middle: state {m.byte('mf_state')}, "
              f"{len(mines_at)} mines laid")
        m.shot("first")
        for _ in range(81):
            _, _, cells = field()
            todo = [i for i, c in enumerate(cells) if not c & (MF_MINE | MF_OPEN)]
            if not todo or m.byte("mf_state") != PLAYING:
                break
            square(todo[0] % 9, todo[0] // 9)
        m.shot("won")
        check(m.byte("mf_state") == WON, f"every safe square open: state {m.byte('mf_state')}")
        k = m.press("RETURN", lambda: m.byte("mf_state") == FRESH)
        check(m.byte("mf_state") == FRESH and m.word("mf_opened") == 0,
              f"Return chose New game: state {m.byte('mf_state')} ({k} tries)")
        square(0, 0)
        _, _, cells = field()
        mine = next(i for i, c in enumerate(cells) if c & MF_MINE)
        square(mine % 9, mine // 9)
        m.shot("lost")
        check(m.byte("mf_state") == LOST and m.word("mf_boom") == mine,
              f"a mine clicked: state {m.byte('mf_state')}, boom {m.word('mf_boom')}")
        k = m.press("RETURN", lambda: m.byte("mf_state") == FRESH)
        check(m.byte("mf_state") == FRESH, f"Return after the loss: a new game ({k} tries)")
        n0 = m.started_count()
        k = m.press("Q", lambda: m.ended(n0), ctrl=True)
        check(m.ended(n0), f"^Q: the program returned ({k} tries)")
    finally:
        m.stop()


G4B_TESTS = 18                              # src/apps/g4bench.c, NTESTS
DISK_FORMAT, DISK_ALERT_FORMAT, DISK_EXIT = (389, 196), (282, 144), (266, 196)
DISK_TO3 = (289, 100)


def g4bench(work):
    print("G4BENCH, on a stock 6502 with a VBXE")
    m = Machine("g4bench", work)            # its first turn is the whole run
    try:
        m.until(lambda: m.word("g4b_done") == 1, "every test run (g4b_done)", limit=90000)
        us = m.mem("g4b_us", 4 * G4B_TESTS)
        us = [int.from_bytes(us[4 * k:4 * k + 4], "little") for k in range(G4B_TESTS)]
        check(all(0 < u < 600_000_000 for u in us),
              f"each of the {G4B_TESTS} tests took some time: {min(us)} to {max(us)} us")
        m.settle()
        m.shot("report")
        n0 = m.started_count()
        k = m.press("SPACE", lambda: m.ended(n0))
        check(m.ended(n0), f"a key: the program returned ({k} tries)")
    finally:
        m.stop()
    where = [f"D{k + 1}:" for k in range(2) if b"G4BENCH TXT" in m.written(k)]
    check(where, f"G4BENCH.TXT written ({', '.join(where) or 'on neither disk'})")


def diskutil(work):
    print("DISKUTIL, on a stock 6502 with a VBXE: a blank D3: formatted as G4DOS")
    blank = os.path.join(work, "blank.atr")
    atr.ATRImage(128, 720).save(blank)
    m = start("diskutil", work, more=[blank])
    try:
        m.click(DISK_TO3)
        m.shot("up")
        m.click(DISK_FORMAT)
        m.shot("asked")
        m.click(DISK_ALERT_FORMAT)
        m.until(lambda: m.mem("stat", 40).startswith(b"D3: formatted, "),
                "the status line says D3: is formatted", limit=30000)
        line = m.mem("stat", 40).split(b"\0")[0].decode("latin-1").rstrip()
        check(line.endswith("bytes free"), f"the status line: {line!r}")
        m.shot("formatted")
        n0 = m.started_count()
        m.click(DISK_EXIT)
        m.until(lambda: m.ended(n0), "Exit: the program returned")
    finally:
        m.stop()
    disk = m.written(2)
    check(disk[16 + 7] == 0x80, f"D3: is an SDFS disk now (sector 1 byte 7 ${disk[16 + 7]:02X})")


def dup(work):
    print("DUP, on a stock 6502 with a VBXE: D1:'s directory")
    m = start("dup", work)
    try:
        def screen():
            d = m.mem("scr", 24 * 41)
            return [d[r * 41:(r + 1) * 41].split(b"\0")[0].decode("latin-1") for r in range(24)]

        m.b.key("A")
        m.until(lambda: m.word("mode") == 1, "A: DUP asks for the search spec")
        m.press("RETURN", lambda: any("FREE SECTORS" in r for r in screen()))
        rows = screen()
        m.shot("dir")
        listed = [r for r in rows if r[:1] in ("*", " ") and len(r) > 13 and r[13:16].isdigit()]
        check(any(r.startswith(" AUTORUN SYS") for r in listed)
              and any(r.startswith("*DOS     SYS") for r in listed),
              f"the listing has AUTORUN.SYS and the locked DOS.SYS ({len(listed)} files)")
        check(all(c.isprintable() for r in rows for c in r),
              "every row of the window is text (its stack stays out of it)")
        n0 = m.started_count()
        k = m.press("Q", lambda: m.ended(n0), ctrl=True)
        check(m.ended(n0), f"^Q: the program returned ({k} tries)")
    finally:
        m.stop()


def edit(work):
    print("EDIT, on a stock 6502 with a VBXE: a new file named in the file selector")
    m = start("edit", work)
    try:
        m.until(lambda: m.word("wh") < 0 and m.started(), "EDIT asks for a file", limit=600)
        m.shot("selector")
        for k in "NEW.TXT":
            m.b.key({".": "PERIOD"}.get(k, k))
            m.b.frames(12)
        m.b.key("RETURN")
        m.until(lambda: m.word("wh") >= 0, "the file selector's OK: EDIT's window", limit=3000)
        m.settle()
        check(m.mem("path", 16).split(b"\0")[0] == b"A:\\NEW.TXT",
              f"its path: {m.mem('path', 16).split(chr(0).encode())[0]!r}")
        def typed(key, **kw):               # each key seen: the cursor moves
            c0 = m.word("cur")
            m.press(key, lambda: m.word("cur") != c0, **kw)

        for k in "HELLO":
            typed(k, shift=True)
        typed("RETURN")
        for k in "WORLD":
            typed(k, shift=True)
        m.settle()
        check(m.word("cur") == 11 and m.word("curline") == 1,
              f"typed: the cursor at {m.word('cur')}, line {m.word('curline')}; want 11, 1")
        m.shot("typed")
        m.b.key("S", ctrl=True)
        m.until(lambda: m.mem("ed", 14)[13] == 0, "^S: saved (the buffer clean)", limit=3000)
        n0 = m.started_count()
        k = m.press("Q", lambda: m.ended(n0), ctrl=True)
        check(m.ended(n0), f"^Q: EDIT returned ({k} tries)")
    finally:
        m.stop()
    disk = m.written(0)
    check(b"NEW     TXT" in disk, "NEW.TXT is on D1:")
    check(b"HELLO\x9bWORLD" in disk, "...holding HELLO, an Atari line end, WORLD")


GATES = {"calc": calc, "clock": clock, "mines": mines,
         "g4bench": g4bench, "diskutil": diskutil, "dup": dup, "edit": edit}


def start(name, work, more=()):
    m = Machine(name, work, more)
    m.until(m.started, f"{name}: the system started the program")
    m.settle()
    return m


def probe(name):
    with tempfile.TemporaryDirectory() as work:
        m = start(name, work)
        print(m.shot("probe"))
        m.stop()


def main(argv):
    os.makedirs(OUT, exist_ok=True)
    if len(argv) > 2 and argv[1] == "--probe":
        probe(argv[2])
        return 0
    for name in argv[1:] or list(GATES):
        with tempfile.TemporaryDirectory() as work:
            try:
                GATES[name](work)
            except RuntimeError as e:
                check(False, f"{name}: {e}")
    print(f"apps6: {len(problems)} problem(s)")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
