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
from sdx816 import find_text                  # noqa: E402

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
    def __init__(self, name, work, more=(), files=()):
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
        if files:                           # (NAME.EXT, bytes) onto D1:'s copy
            img = atr.ATRImage.load(boot)
            fs = atr.Dos2(img)
            for fname, data in files:
                fs.add_file(fname, data)
            img.save(boot)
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
        edit_commands(m)
        m.b.key("S", ctrl=True)
        m.until(lambda: m.mem("ed", 14)[13] == 0, "^S: saved (the buffer clean)", limit=3000)
        m.settle()

        # New, and an untitled text saved under a name it is asked for
        m.press("N", lambda: m.byte("path") == 0, ctrl=True)
        check(edit_text(m) == b"" and m.byte("path") == 0, "^N: an empty, untitled text")
        typed("X", shift=True)
        burst(m)
        m.b.key("S", ctrl=True)
        m.b.frames(200)
        m.settle()
        m.shot("save-as")
        for k in "TWO.TXT":
            m.b.key({".": "PERIOD"}.get(k, k))
            m.b.frames(12)
        m.b.key("RETURN")
        m.until(lambda: m.mem("ed", 14)[13] == 0, "^S on it asks for a name and saves", limit=3000)
        check(m.mem("path", 16).split(b"\0")[0] == b"A:\\TWO.TXT", "...which is then its path")
        n0 = m.started_count()
        k = m.press("Q", lambda: m.ended(n0), ctrl=True)
        check(m.ended(n0), f"^Q: EDIT returned ({k} tries)")
    finally:
        m.stop()
    with open(os.path.join(work, "after.atr"), "wb") as f:
        f.write(m.written(0))
    fs = atr.open_fs(atr.ATRImage.load(os.path.join(work, "after.atr")))
    names = {n.filename.upper() for n in fs.entries("")}
    for name, want in (("NEW.TXT", EDIT_WANT), ("TWO.TXT", BURST_WANT)):
        got = fs.read(name) if name in names else None
        check(got == want, f"{name} on the disk: {got!r}, wanted {want!r}")


# HELLO / WORLD, put through edit_commands
EDIT_WANT = b"HELLO\x9bMOONHELLO\x9bMOONHELLO\x9bMOON"


# X, then burst()'s keys
BURST = "ABCDEFGHIJKLMNOPQRSTUVWXYZABCDEFGHIJKLMN"
BURST_WANT = b"X" + BURST.lower().encode()[:-5] + b"q" + BURST.lower().encode()[-5:]


def burst(m):
    """Typing at ten keys a second, faster than EDIT can draw: every key
    kept (a MiSTer lost two in three, 2026-12-30), and the row, which is
    drawn from the column that changed, the same as drawn whole."""
    b, c0 = m.b, m.word("cur")
    for k in BURST:
        b.key_tap(k, hold=3, gap=3)
    m.settle()
    check(m.word("cur") - c0 == len(BURST),
          f"typed at ten keys a second: {m.word('cur') - c0} of {len(BURST)} kept")
    for want in range(4, -1, -1):           # five to the left, one put in
        m.press("PLUS", lambda: m.word("cur") == c0 + len(BURST) - 5 + want, ctrl=True)
    m.press("Q", lambda: m.word("cur") == c0 + len(BURST) - 4)
    b.key_tap("Z", hold=3, gap=3)
    b.key_tap("BACKSPACE", hold=3, gap=3)
    b.frames(120)
    m.settle()
    part = open(m.shot("burst"), "rb").read()
    n = m.word("cur")
    m.press("B", lambda: m.word("marking") == 1, ctrl=True)
    m.press("PLUS", lambda: m.word("cur") == n - 1, ctrl=True)
    m.press("ASTERISK", lambda: m.word("cur") == n, ctrl=True)
    m.press("ESC", lambda: m.word("marking") == 0)      # a selection let go: all drawn
    m.settle()
    whole = open(m.shot("burst-whole"), "rb").read()
    check(m.word("cur") == n and part == whole,
          "...and the row drawn from the changed column is the row drawn whole")


def edit_text(m):
    """EDIT's text, out of its gap buffer in far memory: only the length
    and the line count are near, so the length it has (edbuf.h)."""
    e = m.mem("ed", 14)
    cap, gs, ge = (int.from_bytes(e[k:k + 2], "little") for k in (4, 6, 8))
    return b"?" * (cap - (ge - gs))


def edit_commands(m):
    """The Edit and Search menus by their keys, on HELLO / WORLD with the
    cursor at its end; what the keys must make is worked out here, and the
    text itself is read off the disk at the end."""
    up, right = "MINUS", "ASTERISK"

    def at(what, cur, line, mark=None):
        m.settle()
        got = (m.word("cur"), m.word("curline"), m.word("mark"))
        want = (cur, line, -1 if mark is None else mark)
        check(got == want, f"{what}: cursor, line and mark {got}, want {want}")

    m.press("A", lambda: m.word("mark") == 0, ctrl=True)
    at("^A selects it all", 11, 1, 0)
    m.shot("select-all")
    m.press("C", lambda: m.mem("clip", 6)[4:6] == b"\x0b\0", ctrl=True)
    check(m.mem("clip", 6)[4:6] == b"\x0b\0", "^C: eleven bytes on the clipboard")
    m.press(right, lambda: m.word("mark") == -1, ctrl=True)
    at("an arrow lets the selection go", 11, 1)
    m.press("V", lambda: m.word("cur") == 22, ctrl=True)
    at("^V puts them in", 22, 2)
    m.press("B", lambda: m.word("marking") == 1, ctrl=True)
    m.press(up, lambda: m.word("cur") == 11, ctrl=True)
    at("^B and up: a selection back to the line above", 11, 1, 22)
    m.shot("select-line")
    m.press("X", lambda: m.word("mark") == -1, ctrl=True)
    at("^X cuts it", 11, 1)
    check(len(edit_text(m)) == 11, f"...leaving eleven bytes: {len(edit_text(m))}")
    for k in (22, 33):
        m.press("V", lambda: m.word("cur") == k, ctrl=True)
    at("^V twice", 33, 3)

    def fields(first, second=None):
        for c in first:
            m.b.key(c)
            m.b.frames(12)
        if second:
            m.b.key("TAB")
            m.b.frames(30)
            for c in second:
                m.b.key(c, shift=True)
                m.b.frames(12)
        m.settle()

    m.b.key("F", ctrl=True)
    m.b.frames(200)
    m.settle()
    fields("WORLD", "MOON")
    m.shot("find")
    m.b.key("RETURN")
    m.until(lambda: m.word("mark") == 6, "^F world: found from the top, past the end", limit=3000)
    at("...in any case, and selected", 11, 1, 6)
    m.shot("found")
    m.press("R", lambda: m.word("cur") == 21, ctrl=True)
    at("^R replaces it and finds the next", 21, 2, 16)
    m.b.key("F", ctrl=True)
    m.b.frames(200)
    m.settle()
    p = m.shot("find-again")
    xy = find_text(p, "Replace all")
    if check(xy is not None, f"the dialog offers Replace all ({p})"):
        m.click((xy[0] + 40, xy[1] + 4))
        said = None
        for _ in range(40):                 # polled: the 6502 redraws first
            m.b.screenshot(os.path.join(OUT, "poll.png"))
            said = find_text(os.path.join(OUT, "poll.png"), "Replaced: 2")
            if said:
                break
            m.b.frames(30)
        m.settle()
        check(said is not None, f"...and says it replaced 2 ({m.shot('replaced')})")
        m.b.key("RETURN")
        m.b.frames(60)
    at("Replace all: the cursor after the last", 30, 3)
    m.b.key("L", ctrl=True)
    m.b.frames(200)
    m.settle()
    fields("2")
    m.b.key("RETURN")
    m.until(lambda: m.word("curline") == 1, "^L 2 goes to line 2", limit=3000)
    at("...and its start", 6, 1)
    # undo: typing in one, Replace all in one, and back again
    n = len(edit_text(m))
    for c in "ab":
        c0 = m.word("cur")
        m.press(c.upper(), lambda: m.word("cur") != c0)
    check(len(edit_text(m)) == n + 2, "two letters typed")
    m.press("Z", lambda: len(edit_text(m)) == n, ctrl=True)
    at("^Z takes both back", 6, 1)
    m.press("Z", lambda: len(edit_text(m)) == n + 2, ctrl=True)
    at("^Z again: Replace all undone, both WORLDs back", 21, 2)
    m.shot("undone")
    m.press("Y", lambda: len(edit_text(m)) == n, ctrl=True)
    at("^Y does it again", 30, 3)
    m.press("L", lambda: m.settle(), ctrl=True)
    fields("2")
    m.b.key("RETURN")
    m.until(lambda: m.word("curline") == 1, "back to line 2", limit=3000)
    # a drag across two rows, from the cursor's cell to the row below
    wx, wy = m.word("wx"), m.word("wy")
    m.move((wx + 4 + 8 + 3, wy + 3))
    m.b.joy(1, "centre", True)
    m.until(lambda: m.word("cur") == 1, "the button down: the cursor there", limit=1500)
    m.b.frames(40)                          # and EDIT is following the pointer
    m.move((wx + 4 + 16 + 3, wy + 8 + 3))
    m.until(lambda: m.word("cur") == 8, "...and dragged to the row below", limit=1500)
    m.b.joy(1, "centre", False)
    at("a drag selects", 8, 1, 1)
    m.shot("dragged")
    m.press("ESC", lambda: m.word("mark") == -1)
    at("Esc lets it go, and EDIT stays", 8, 1)


def gemarc(work):
    print("GemARC, on a stock 6502 with a VBXE: an archive opened, taken out, put in")
    import random
    import subprocess
    host = os.path.join(BUILD, "arc_host")
    src = os.path.join(work, "src")
    os.makedirs(src)
    words = b"GEM ON THE ATARI EIGHT BIT, BANKED ON A 6502. ".split()
    rnd = random.Random(6502)
    text = b" ".join(rnd.choice(words) for _ in range(700)) + b"\x9b"
    one = bytes(rnd.randrange(256) for _ in range(300))
    for n, d in (("TEXT.TXT", text), ("ONE.DAT", one)):
        open(os.path.join(src, n), "wb").write(d)
    arc = os.path.join(work, "TEST.ARC")
    subprocess.run([host, "a", arc, os.path.join(work, "t.tmp"), src + "/", "TEXT.TXT", "ONE.DAT"],
                   check=True, capture_output=True)
    made = [l.split()[:2] for l in
            subprocess.run([host, "l", arc], capture_output=True, text=True).stdout.splitlines()]
    check(made == [["ONE.DAT", "2"], ["TEXT.TXT", "8"]],
          f"the host made TEST.ARC: ONE.DAT stored (2), TEXT.TXT crunched (8): {made}")
    m = start("gemarc", work, files=[("TEST.ARC", open(arc, "rb").read())])

    def info():
        return m.mem("info", 40).split(b"\0")[0]

    def typed(s):
        for k in s:
            m.b.key({".": "PERIOD"}.get(k, k))
            m.b.frames(12)
        m.b.key("RETURN")

    def until_info(pred, what, limit):
        return m.until(lambda: pred(info()), what, limit=limit)

    # THE STACK'S LOW-WATER MARK: its bottom KB filled once GemARC waits,
    # read at the end -- Add files' calls are its deepest (a 6502 program's
    # 2 KB, src/app/gemappm6502.scm; DUP's 1 KB ran over)
    cst = re.search(r"Section 'cstack'\s+placed at address ([0-9a-f]+)-([0-9a-f]+)", m.pmap)
    cst_lo = int(cst.group(1), 16)
    try:
        m.until(lambda: m.word("wh") >= 0, "GemARC's window", limit=1500)
        m.settle()
        m.rom_out()
        m.b.memload(cst_lo, b"\xA5" * 1024)
        check(info().startswith(b"No archive"), f"no archive yet: {info()!r}")
        # OPEN: ^O, the file selector in A:\, TEST.ARC typed
        m.b.key("O", ctrl=True)
        m.b.frames(600)
        m.shot("selector")
        typed("TEST.ARC")
        until_info(lambda s: s.startswith(b"2 files"), "^O, TEST.ARC: listed", 4000)
        m.settle()
        check(m.word("nlist") == 2, f"two members listed (nlist {m.word('nlist')}); info {info()!r}")
        m.shot("listed")
        # EXTRACT: ^A selects both, ^E, the selector's OK on A:\ as it is
        m.b.key("A", ctrl=True)
        m.settle()
        m.b.key("E", ctrl=True)
        m.b.frames(600)
        m.b.key("RETURN")
        until_info(lambda s: s.startswith(b"Taking out"), "^E: taking out", 3000)
        until_info(lambda s: s.startswith(b"2 files"), "...and done", 20000)
        m.settle()
        m.shot("extracted")
        m.b.key("RETURN")                   # the "2 files taken out" alert
        m.settle()
        # ADD: ^I, TEXT.TXT typed (just taken out): put in again, replacing
        m.b.key("I", ctrl=True)
        m.b.frames(600)
        typed("TEXT.TXT")
        until_info(lambda s: s.startswith(b"Putting in"), "^I, TEXT.TXT: putting in", 3000)
        until_info(lambda s: s.startswith(b"2 files"), "...and listed again", 40000)
        m.settle()
        check(m.word("nlist") == 2, f"still two members (nlist {m.word('nlist')})")
        m.shot("added")
        m.b.key("RETURN")                   # "1 files put in"
        m.settle()
        low = m.mem("info", 1) and (m.rom_out() or bytes(m.b.memdump(cst_lo, 1024)))
        free = len(low) - len(low.lstrip(b"\xA5"))
        check(free >= 128, f"the stack kept {free} bytes of its 2 KB unused (want 128 or more)")
        n0 = m.started_count()
        k = m.press("Q", lambda: m.ended(n0), ctrl=True)
        check(m.ended(n0), f"^Q: GemARC returned ({k} tries)")
    finally:
        m.stop()
    img = atr.ATRImage.load(m.state[m.disks[0]]) if os.path.exists(m.state[m.disks[0]]) else None
    if not check(img is not None, "D1: was written"):
        return
    fs = atr.Dos2(img)
    for n, d in (("TEXT.TXT", text), ("ONE.DAT", one)):
        try:
            got = fs.read(n)
        except atr.ATRError:
            got = None
        check(got == d, f"{n} taken out byte for byte ({len(got) if got else None} of {len(d)})")
    back = os.path.join(work, "BACK.ARC")
    open(back, "wb").write(fs.read("TEST.ARC"))
    lst = subprocess.run([host, "l", back], capture_output=True, text=True).stdout.split("\n")
    check(len([l for l in lst if l]) == 2 and lst[0].split()[:2] == ["ONE.DAT", "2"]
          and lst[1].split()[:2] == ["TEXT.TXT", "8"],
          f"TEST.ARC as the 6502 wrote it lists ONE.DAT stored, TEXT.TXT crunched: {lst[:2]}")
    out = os.path.join(work, "out")
    os.makedirs(out)
    x = subprocess.run([host, "x", back, out], capture_output=True, text=True)
    check(x.returncode == 0 and open(os.path.join(out, "TEXT.TXT"), "rb").read() == text,
          f"...and the host takes TEXT.TXT out of it as it was: {x.stdout.split()}")
    check(not any("GEMARC" in str(n) and "TMP" in str(n) for n in fs.list()),
          f"no GEMARC.TMP left behind: {fs.list()}")


GATES = {"calc": calc, "clock": clock, "mines": mines,
         "g4bench": g4bench, "diskutil": diskutil, "dup": dup, "edit": edit,
         "gemarc": gemarc}


def start(name, work, more=(), files=()):
    m = Machine(name, work, more, files)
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
