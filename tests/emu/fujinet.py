#!/usr/bin/env python3
"""FUJINET on the Atari (docs/fujinet-plan.md, step 4): the FujiNet's
hosts browsed, a disk put in a drive and taken out again, on the 65C816
(make test-fuji) and on a stock 6502 (make test-fuji6, --6502).

A VBXE machine at 1088K with Altirra's NetSIO device on its bus, and a
FujiNet-PC behind it that this gate starts itself (tests/emu/fujirig.py)
on a fresh copy of the fixture folder.

  - the 65C816: build/fuji-test.atr, an appliance floppy -- G4DOS
    starting FUJINET.G4A in the desktop's place.  Its variables are
    read by symbol (build/fujinet.sym) against where the loader put
    them, and the folder's entries out of its far block;
  - the 6502: build/a6d-fboot.atr in D1: (MyDOS, the system and
    FUJINET.RSC, where the first program looks) and
    build/a6d-fuji.atr in D2:, FUJINET.G6A as the program the system
    loads at the go, as test-d6 loads the desktop.  Its variables are
    under the ROM, read by build/fujinet6.map; the entries are far in
    a 6502 bank, so there the listing is checked on the screen alone.

What it draws is read off the screen (find_text); what the FujiNet did
is read from the FujiNet's own config file, which it saves at every
mount and every eject.

  - up: the window, the hosts view, Host 1 "SD";
  - Host 1 opened (a click, then Return): its root, each entry as the
    host's folder has it -- name, folder or not, size;
  - GAMES/ opened with a double-click, DEMOS/ with Return, Backspace
    back up to GAMES/;
  - the keys as an Atari sends them, arrows with CONTROL: going up
    selects the folder left, the arrows move a line and with SHIFT a
    page, a letter goes to the next name beginning with it, left goes
    up and right goes in, and Esc reads the folder again -- a file put
    on the host since is listed;
  - calc2.atr mounted from the Mount dialog, read only, in the drive
    it picks: the first the system does not already have (never D1:,
    the system's; not a drive in the system's drive map, which the
    FujiNet does not hold); the FujiNet's config then names it, and so
    does the program's own copy of the drives;
  - the Drives view (^D): the drive shown with it; Eject (^E) and its
    alert take it out, and the config no longer has it;
  - Options > Hosts (^K): Host 1 shown in its field, a name typed into
    slot 2 and saved -- in the FujiNet's config, and in the hosts view;
  - Options > Wi-Fi (^W): the network the FujiNet is on, the firmware,
    the networks FujiNet-PC's stand-in scan finds; a password typed and
    Connect: the FujiNet's config has the network and the password, and
    the program's memory holds the password nowhere after.

    python3 tests/emu/fujinet.py [--6502]
"""
import os
import re
import shutil
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.join(HERE, "..", "..")
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(ROOT, "tools"))
sys.path.insert(0, os.path.join(ROOT, "build"))
from a8test.launcher import launch            # noqa: E402
import symfile                                # noqa: E402
from sdx816 import find_text                  # noqa: E402
from m7_form import poke16, apply_step, F, DCLICK   # noqa: E402
from m17_desktop import g4a                   # noqa: E402
from demo_aes import path as mouse_path       # noqa: E402
from fujirig import FujiRig                   # noqa: E402

BUILD = os.path.abspath(os.path.join(ROOT, "build"))
OUT = os.path.join(BUILD, "shots", "fujinet")
V_HOSTS, V_DIR, V_DRIVES = 0, 1, 2
ENT_LEN, ENT_NAME = 56, 5                     # src/apps/fujinet.c
DEV_LEN = 38
PTR_NONE = 0
STATUS = 0x0600

problems = []


def check(ok, what):
    print(f"  {'ok' if ok else 'FAIL'}: {what}")
    if not ok:
        problems.append(what)
    return ok


def listing(folder):
    """The folder as the FujiNet lists it: [(name, '/' on a folder: size
    or None)], folders first, then by name without case (its order)."""
    out = []
    for n in os.listdir(folder):
        p = os.path.join(folder, n)
        out.append((n + "/", None) if os.path.isdir(p) else (n, os.path.getsize(p)))
    return sorted(out, key=lambda e: (not e[0].endswith("/"), e[0].lower()))


class M816:
    """FUJINET.G4A on G4DOS, the 65C816."""
    tag = "fujinet"
    what = "the 65C816"

    def __init__(self, rig, work):
        self.syms = symfile.load(os.path.join(BUILD, "gem.sym"))
        self.fsym = symfile.load(os.path.join(BUILD, "fujinet.sym"))
        self.h = g4a(os.path.join(BUILD, "fujinet.g4a"))
        disk = os.path.join(work, "fuji.atr")
        shutil.copy(os.path.join(BUILD, "fuji-test.atr"), disk)
        self.emu = launch(tag=self.tag, memsize="1088K", vbxe=True,
                          extra_args=["--disk", disk] + rig.altirra_args())
        self.b = self.emu.bridge
        self.ptr = self.syms["ptr_state"]

    def started(self):
        return bool(self.b.peek16(self.syms["app_vars"]))

    def at(self, name):
        d = self.b.memdump(self.syms["app_vars"], 3)
        base = d[0] | (d[1] << 8) | (d[2] << 16)
        return base + (self.fsym[name] - (self.h["vars_link"] << 16))

    def mem(self, name, size):
        return bytes(self.b.memdump(self.at(name), size))

    def variables(self):
        """All the program's variables, near and far, as they stand."""
        d = self.b.memdump(self.syms["app_vars"], 3)
        base = d[0] | (d[1] << 8) | (d[2] << 16)
        near = self.b.peek16(self.syms["app_near"])
        return (bytes(self.b.memdump(base, self.h["vars_size"]))
                + bytes(self.b.memdump(near, self.h["near_size"])))

    def entries(self, n):
        d = self.mem("ents", 4)
        base = d[0] | (d[1] << 8) | (d[2] << 16)
        out = []
        for i in range(n):
            e = bytes(self.b.memdump(base + i * ENT_LEN, ENT_LEN))
            name = e[ENT_NAME:].split(b"\0")[0].decode("latin-1")
            size = e[1] | (e[2] << 8) | (e[3] << 16) | (e[4] << 24)
            out.append((name, None if e[0] & 1 else size))
        return out

    def settle(self, limit=3000):
        """Until the program has made no AES or VDI call for 30 frames --
        listing a folder is a frame a line over SIO, so idle is the end."""
        calls = self.syms["app_calls"]
        last, still = self.b.peek16(calls), 0
        for _ in range(0, limit, 10):
            self.b.frames(10)
            now = self.b.peek16(calls)
            still = still + 1 if now == last else 0
            last = now
            if still >= 3:
                return True
        print("  (still busy)")
        return False


class M6502:
    """FUJINET.G6A on a stock 6502: the system's first program."""
    tag = "fujinet6"
    what = "a stock 6502"

    def __init__(self, rig, work):
        self.amap = open(os.path.join(BUILD, "a6.map")).read()
        self.fmap = open(os.path.join(BUILD, "fujinet6.map")).read()
        boot = os.path.join(work, "boot.atr")
        prog = os.path.join(work, "fuji.atr")
        shutil.copy(os.path.join(BUILD, "a6d-fboot.atr"), boot)
        shutil.copy(os.path.join(BUILD, "a6d-fuji.atr"), prog)
        self.emu = launch(tag=self.tag, memsize="1088K", vbxe=True, rapidus=False,
                          extra_args=["--disk", boot] + rig.altirra_args())
        self.b = self.emu.bridge
        b = self.b
        b.frames(500)
        for _ in range(0, 9000, 50):
            b.frames(50)
            if bytes(b.memdump(STATUS, 3)) == b"A6K" or b.peek(STATUS + 4):
                break
        b.mount(1, prog)
        b.poke(STATUS + 12, 2)              # the program in D2:, at the go
        b.poke(STATUS + 6, 1)
        self.ptr = self.sym("ptr_state", self.amap)

    @staticmethod
    def sym(n, text):
        return int(re.search(rf"^\s+{n} = ([0-9a-f]+)\s*$", text, re.M).group(1), 16)

    def rom_out(self):
        """The RAM under the ROM reads as RAM only with the ROM out
        (tests/emu/d6_desk.py): between frames until PORTB says so."""
        for _ in range(50):
            if not self.b.peek(0xD301) & 1:
                return
            self.b.frames(1)

    def started(self):
        stuck = self.b.peek(STATUS + 4)
        if stuck:
            raise RuntimeError(f"the system stopped: ${STATUS + 4:04X} = {chr(stuck)!r}")
        return self.b.peek(STATUS + 12) == ord("R")

    def at(self, name):
        return self.sym(name, self.fmap)

    def mem(self, name, size):
        self.rom_out()
        return bytes(self.b.memdump(self.at(name), size))

    def entries(self, n):
        return None                         # far, in a 6502 bank

    def variables(self):
        """A program's RAM under the ROM, all of it (gemappm6502.scm)."""
        self.rom_out()
        return bytes(self.b.memdump(0xC020, 0x1000 - 0x20)) + bytes(self.b.memdump(0xD800, 0x2600))

    def settle(self, limit=3000):
        """Until two screenshots 30 frames apart are the same."""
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
        print("  (still busy)")
        return False


def run(rig, m):
    print(f"fujinet on {m.what}, the VBXE")
    b = m.b
    ptr = m.ptr
    n = [0]

    def w(name):
        d = m.mem(name, 2)
        v = d[0] | (d[1] << 8)
        return v - 0x10000 if v & 0x8000 else v

    def text(name, size=256):
        return m.mem(name, size).split(b"\0")[0].decode("latin-1")

    def until(cond, what, limit=6000):
        for _ in range(0, limit, 30):
            if cond():
                return True
            b.frames(30)
        return check(cond(), f"{what}, within {limit} frames")

    def shot(name):
        n[0] += 1
        p = os.path.join(OUT, f"{m.tag}-{n[0]:02d}-{name}.png")
        b.screenshot(p)
        return p

    def here():
        return (b.peek16(ptr), b.peek16(ptr + 2))

    def go(xy):
        for st in [F(2)] + mouse_path(here(), xy) + [F(4)]:
            apply_step(b, ptr, st)

    def row_xy(i):
        return (w("wx") + 40, w("wy") + i * w("hchar") + w("hchar") // 2)

    def click_row(i):
        go(row_xy(i))
        b.frames(4)
        poke16(b, ptr + 4, 1)
        b.frames(3)
        poke16(b, ptr + 4, 0)
        b.frames(30)
        m.settle()

    def dclick_row(i):
        go(row_xy(i))
        for st in DCLICK(row_xy(i)):
            apply_step(b, ptr, st)
        m.settle()

    def park():
        go((600, 230))
        b.frames(4)

    def key(name, **kw):
        b.key(name, **kw)
        b.frames(10)
        m.settle()

    def typed(word):
        for c in word:
            b.key(c.upper())
            b.frames(4)
        m.settle()

    def see(p, words, what):
        for t in words:
            check(find_text(p, t) is not None, f"{what}: '{t}' on the screen ({p})")

    def see_soon(name, words, what, tries=20):
        """see(), polled: the program sets its view before it redraws, so
        one shot taken when the view changes can beat the drawing (a
        loaded suite run caught the Drives screen half done)."""
        for _ in range(tries):
            p = shot(name)
            if all(find_text(p, t) is not None for t in words):
                break
            b.frames(50)
        see(p, words, what)

    def folder(sub, what):
        """The folder on the host against the program's listing: its
        entries out of the far block where the gate can reach them, and
        every name on the screen, one line each, in the FujiNet's order."""
        want = listing(os.path.join(rig.sd, sub))
        check(w("nrows") == len(want), f"{what}: {w('nrows')} lines, the host has {len(want)}")
        got = m.entries(w("nrows"))
        if got is not None:
            check(got == want, f"{what}: each entry's name, folder flag and size as the "
                               f"host's: {got}; want {want}")
        park()
        p = shot(what)
        ys = [find_text(p, nm[:30]) for nm, _ in want]
        check(all(ys) and [y[1] for y in ys] == sorted(y[1] for y in ys),
              f"{what}: every name on the screen, in order: {list(zip([e[0] for e in want], ys))}")
        return [e[0] for e in want], p

    try:
        # UP: the window and the hosts
        ok = until(lambda: m.started() and w("wh") > 0 and w("nrows") == 8,
                   "the window up with eight hosts", 40000)
        poke16(b, ptr + 6, PTR_NONE)
        m.settle()
        if not ok:
            shot("not-up")
            return
        check(w("view") == V_HOSTS, f"the hosts view ({w('view')})")
        check(m.mem("hosts", 32).split(b"\0")[0] == b"SD", "Host 1 is SD, read from the FujiNet")
        park()
        p = shot("hosts")
        see(p, ["FujiNet", "1  SD", "Hosts: open one"], "the hosts")

        # HOST 1: a click selects it, Return opens it
        click_row(0)
        check(w("sel") == 0, f"a click selected Host 1 ({w('sel')})")
        key("RETURN")
        until(lambda: w("view") == V_DIR, "Host 1 opened")
        check(text("path") == "/", f"the root: {text('path')!r}")
        names, p = folder("", "root")
        see(p, [f"SD:/  ({len(names)} items)"], "the root's information line")

        # GAMES/ with a double-click, DEMOS/ with Return, Backspace back up
        dclick_row(names.index("GAMES/"))
        until(lambda: text("path") == "/GAMES/", "GAMES/ opened with a double-click")
        names, _ = folder("GAMES", "GAMES")
        click_row(names.index("DEMOS/"))
        key("RETURN")
        until(lambda: text("path") == "/GAMES/DEMOS/", "DEMOS/ opened with Return")
        folder("GAMES/DEMOS", "DEMOS")
        key("BACKSPACE")
        until(lambda: text("path") == "/GAMES/", "Backspace went back up to GAMES/")

        # THE KEYS AS AN ATARI SENDS THEM: an arrow is CONTROL and - = + *
        # on this keyboard, and FUJINET took it for a Control-letter and
        # dropped it -- the arrows never moved the selection on a real
        # one (a 800XL, 2026-12-01).  Up selects the folder left.
        nn = len(names)
        demos = names.index("DEMOS/")
        until(lambda: w("sel") == demos, "going up selected the folder left")
        check(w("sel") == demos, f"going up selected the folder left, DEMOS/, line {demos} ({w('sel')})")
        key("EQUALS", ctrl=True)
        until(lambda: w("sel") == min(demos + 1, nn - 1), "the down arrow moved the selection")
        check(w("sel") == min(demos + 1, nn - 1), f"the down arrow: line {demos} -> {w('sel')}")
        key("MINUS", ctrl=True)
        until(lambda: w("sel") == demos, "the up arrow moved the selection")
        check(w("sel") == demos, f"the up arrow: back to line {demos} ({w('sel')})")

        def after(c, s):
            return next(((s + k) % nn for k in range(1, nn + 1)
                         if names[(s + k) % nn][0].upper() == c), None)
        want = after("C", demos)
        key("C")
        until(lambda: w("sel") == want, "C moved the selection")
        check(want is not None and w("sel") == want,
              f"C: the next name beginning with it, line {want} ({w('sel')})")
        key("PLUS", ctrl=True)
        until(lambda: text("path") == "/", "the left arrow went up to the root")
        until(lambda: w("sel") >= 0, "...with the folder left selected")
        check(text("path") == "/" and w("sel") >= 0,
              f"the left arrow: up to the root ({text('path')!r}), GAMES/ selected ({w('sel')})")
        key("ASTERISK", ctrl=True)
        until(lambda: text("path") == "/GAMES/", "the right arrow went into GAMES/ again")
        check(text("path") == "/GAMES/", f"the right arrow: into GAMES/ again ({text('path')!r})")

        # ESC reads the folder again: files put on the host since show --
        # thirty, more than the window holds, so that SHIFT and an arrow
        # are seen to move a page and not a line
        extras = [os.path.join(rig.sd, "GAMES", f"zz{k:02d}.atr") for k in range(30)]
        try:
            for x in extras:
                with open(x, "wb") as f:
                    f.write(bytes(16) + bytes(128 * 720))
            key("ESC")
            until(lambda: w("nrows") == nn + 30, "Esc read GAMES/ again")
            check(w("nrows") == nn + 30,
                  f"Esc read GAMES/ again: {w('nrows')} lines, {nn + 30} with the new files")
            got = m.entries(w("nrows"))
            if got is not None:
                check(got == listing(os.path.join(rig.sd, "GAMES")),
                      "...each entry as the host has it, the new ones too")
            # the SIO reads leave the screen still while they last, so a
            # still screen is not an idle 6502: wait on what it sets
            m.settle()
            page = w("whh") // w("hchar")
            key("MINUS", ctrl=True)             # nothing selected: the first
            until(lambda: w("sel") == 0, "the up arrow selected the first line")
            key("EQUALS", shift=True, ctrl=True)
            until(lambda: w("sel") == page, "SHIFT and the down arrow moved a page")
            check(1 < page < nn + 30 and w("sel") == page,
                  f"SHIFT and the down arrow: a page, line 0 -> {w('sel')} "
                  f"(the window shows {page})")
            key("MINUS", shift=True, ctrl=True)
            until(lambda: w("sel") == 0, "SHIFT and the up arrow moved a page back")
            check(w("sel") == 0, f"SHIFT and the up arrow: a page back, line {w('sel')}")
        finally:
            for x in extras:
                os.remove(x)
        key("ESC")
        until(lambda: w("nrows") == nn, "Esc again, the files gone")
        m.settle()
        names, _ = folder("GAMES", "GAMES-again")

        # MOUNT calc2.atr, read only, in the drive the dialog picks
        click_row(names.index("calc2.atr"))
        key("M", ctrl=True)
        park()
        p = shot("mount")
        dmap = w("dmap") & 0xFFFF
        dv = next((d for d in range(1, 8) if not (dmap >> d) & 1), None)
        print(f"  (the drive map ${dmap:02X}: D{dv + 1 if dv is not None else '-'}: is the pick)")
        check(dmap & 1, f"the drive map ${dmap:02X} has D1:")
        if not check(dv is not None and dv < 7, "a drive left to pick, and one after it"):
            return
        D, other = f"D{dv + 1}", f"D{dv + 2}"
        see(p, ["Put a disk in a drive", "calc2.atr", other, "Read-write"], "the Mount dialog")
        # the picks are drawn SELECTED, light on dark, so not found dark on light
        check(find_text(p, D) is None and find_text(p, "Read only") is None,
              f"{D}: and Read only picked: the first drive the system has not")
        key("RETURN")
        b.frames(60)
        m.settle()
        park()
        see(shot("mounted"), [f"is in {D}:."], "the alert")
        key("RETURN")
        cfg = rig.config()
        devs = m.mem("devs", 8 * DEV_LEN)
        dd = devs[dv * DEV_LEN:(dv + 1) * DEV_LEN]
        # Read device slots names the image without its folder, and sets
        # bit 6 of the mode when it is in (fujicmd.h)
        check(dd[0] == 0 and dd[1] == 0x41 and dd[2:].split(b"\0")[0] == b"calc2.atr",
              f"the program's drives: {D}: host {dd[0]}, mode ${dd[1]:02X}, "
              f"{dd[2:].split(b'\\0')[0]!r}; want 0, $41, calc2.atr")
        check("/GAMES/calc2.atr" in cfg, "the FujiNet's config names /GAMES/calc2.atr")

        # THE DRIVES, and Eject
        key("D", ctrl=True)
        until(lambda: w("view") == V_DRIVES, "^D: the drives")
        park()
        see_soon("drives", [f"{D}:  SD:calc2.atr  (read only)", "D1:  (empty)"], "the drives")
        click_row(dv)
        key("E", ctrl=True)
        park()
        see(shot("eject"), [f"Take the disk out of {D}:?"], "Eject's alert")
        key("RETURN")
        until(lambda: m.mem("devs", 8 * DEV_LEN)[dv * DEV_LEN] == 0xFF, f"{D}: emptied")
        check("/GAMES/calc2.atr" not in rig.config(), "the FujiNet's config no longer names it")
        key("D", ctrl=True)             # again: nothing selected, so not inverted
        park()
        see_soon("ejected", [f"{D}:  (empty)"], "the drives after")

        # OPTIONS > HOSTS: a name typed into slot 2 and saved
        key("K", ctrl=True)
        park()
        see(shot("hosts-dialog"), ["The FujiNet's hosts", "1: SD"], "the Hosts dialog")
        key("TAB")                      # to slot 2
        typed("test")
        key("RETURN")                   # Save
        until(lambda: m.mem("hosts", 64)[32:36].lower() == b"test", "slot 2 saved")
        h2 = m.mem("hosts", 64)[32:64].split(b"\0")[0].decode("latin-1")
        cfg = rig.config()
        check(re.search(r"\[Host2\][^\[]*name=" + re.escape(h2), cfg) is not None,
              f"the FujiNet's config: [Host2] name={h2}")
        key("H", ctrl=True)
        park()
        see(shot("hosts-after"), [f"2  {h2}"], "the hosts view after")

        # OPTIONS > WI-FI: a network picked, a password typed and sent once
        key("W", ctrl=True)
        b.frames(120)
        m.settle()
        park()
        see(shot("wifi"), ["Network: Dummy Cafe", "Firmware:", "Networks found: 8",
                           "Dummy Cafe 1", "Dummy Cafe 7", "Password:"], "the Wi-Fi dialog")
        pw = "zebraqx"                  # made up: FujiNet-PC's config takes it
        typed(pw)
        key("RETURN")                   # Connect
        b.frames(60)
        m.settle()
        park()
        see(shot("joined"), ["The FujiNet is joining"], "Connect's alert")
        key("RETURN")
        cfg = rig.config()
        wf = cfg.split("[WiFi]", 1)[1].split("\n[", 1)[0] if "[WiFi]" in cfg else ""
        check(re.search(r"^SSID=Dummy Cafe 0$", wf, re.M) and re.search(r"^passphrase=" + pw + "$", wf, re.M | re.I),
              f"the FujiNet's config has Dummy Cafe 0 and the password: "
              f"{[ln for ln in wf.splitlines() if ln.startswith('SSID')]}")
        mem = m.variables()
        check(pw.encode() not in mem.lower(),
              f"the password is nowhere in the program's {len(mem)} bytes of variables")
        check(not any(m.mem("netcfg", 97)), "Set SSID's frame wiped")
    finally:
        m.emu.stop()


def main(argv):
    os.makedirs(OUT, exist_ok=True)
    work = tempfile.mkdtemp(prefix="fuji-")
    try:
        with FujiRig() as rig:
            m = (M6502 if "--6502" in argv else M816)(rig, work)
            run(rig, m)
    finally:
        shutil.rmtree(work, ignore_errors=True)
    print("fujinet: " + ("OK" if not problems else f"{len(problems)} FAILED"))
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
