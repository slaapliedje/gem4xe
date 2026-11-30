#!/usr/bin/env python3
"""Dsio: a program's SIO frame to the FujiNet (docs/fujinet-plan.md, step 2).

The runner on G4DOS (build/m15g-boot.atr) makes the calls through its
sys op, as test-m62 makes Drwsec's.  The machine has Altirra's NetSIO
device on its bus, and through the NetSIO hub a FujiNet-PC answers as
device $70 -- the rig of the plan's step 1, which must be running:

    FUJINET_SD   the FujiNet-PC's SD folder (default ~/dev/fujinet-run/SD),
                 its Host 1, listed here on the host to know the answers
    NETSIO_DEV   Altirra's netsio.atdevice

What is checked, all through Dsio:

  - Read host slots: Host 1 is "SD".
  - Mount host 1; Open directory /GAMES/ (a write); Read directory
    entry with the extra details until $7F $7F; Close directory.  The
    names, the folder flags and the sizes must be the SD folder's.
  - The read into FAR memory (Malloc) as well as into bank $00: the
    bounce through the pool.
  - Open directory on a folder that is not there: ERROR or EDRVNR (the
    OS's retry of a refused write times out), and the FujiNet answering
    after it.
  - Read device slots: 304 bytes, more than a sector, in one frame;
    the rig mounts nothing, so all eight empty (host $FF).
  - The refusals: device $31 (a disk: never around G4DOS) EINVFN; 513
    bytes, a read of 0 bytes, a direction of 3 EBADRQ.
  - A DISK CHANGED UNDER GEMDOS (the plan, step 6): two SDFS images
    made alike -- the same size, root and bitmap, so the engine's own
    look at sector 1 takes them for one disk -- but for where the root
    directory's second sector is.  SWAPA.ATR mounted in D3: and listed
    through Fsfirst; with a file open on D3:, Set device full path,
    Mount image and Unmount image all EACCDN, while an eject of D5:,
    where nothing is open, goes through; the file closed, SWAPB.ATR mounted and D3: listed
    again: B's names, none of A's (the mount made the engine forget
    D3:, gd_dsio); then ejected.

The rig is started here (tests/emu/fujirig.py), on a copy of the
fixture folder with the two images added.
"""
import os
import struct
import sys

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")
sys.path.insert(0, os.path.join(ROOT, "tools"))
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from a8test.launcher import launch          # noqa: E402
import symfile                              # noqa: E402
from m7_form import SYMS                    # noqa: E402
from m12_file import Runner                 # noqa: E402
import m15_gdos as m15                      # noqa: E402
from m15_gdos import Gdos, W, L, BUF        # noqa: E402
from m62_drive import boot                  # noqa: E402
from fujirig import FujiRig                 # noqa: E402
import atr                                  # noqa: E402

m15.FN.update(Dsio=0x1FB)
ERROR, EDRVNR, EBADRQ, EINVFN, EACCDN = -1, -2, -5, -32, -36
DS_NONE, DS_READ, DS_WRITE = 0, 1, 2
FUJI = 0x70
F_READ_DEVS = 0xF2
F_READ_HOSTS, F_MOUNT_HOST, F_OPEN_DIR, F_READ_ENTRY, F_CLOSE_DIR = 0xF4, 0xF9, 0xF7, 0xF6, 0xF5
F_SET_PATH, F_MOUNT, F_EJECT = 0xE2, 0xF8, 0xE9
NSWAP = 14
ENTRY_LEN = 64
EXTRA = 0x80                                # AUX2: the 13 bytes of details first

G4DISK = os.path.abspath(os.path.join(ROOT, "build", "m15g-boot.atr"))
FOLDER = "GAMES"
SD = None                                   # the rig's copy, once it is up


def expected():
    """The folder as the host has it: {name: (is_dir, size)}."""
    out = {}
    for n in os.listdir(os.path.join(SD, FOLDER)):
        p = os.path.join(SD, FOLDER, n)
        out[n] = (os.path.isdir(p), 0 if os.path.isdir(p) else os.path.getsize(p))
    return out


def swap_disk(path, prefix, size):
    """An SDFS image of NSWAP files: small ones leave the root directory's
    second sector at one place, large ones at another (fdos_swap.py)."""
    img = atr.ATRImage(256, 720)
    fs = atr.Sdfs.format(img, "SWAP")
    for i in range(NSWAP):
        fs.add_file(f"{prefix}FILE{i:02d}.DAT", bytes([i]) * size)
    img.save(path)
    return fs


def main():
    global SD
    with FujiRig() as rig:
        SD = rig.sd
        fa = swap_disk(os.path.join(SD, "SWAPA.ATR"), "A", 100)
        fb = swap_disk(os.path.join(SD, "SWAPB.ATR"), "B", 3000)
        print(f"  (the swap images: root {fa.root_map}/{fb.root_map}, its sectors "
              f"{fa._data_sectors(fa.root_map)[:2]} and {fb._data_sectors(fb.root_map)[:2]})")
        return run(rig)


def run(rig):
    syms = symfile.load(SYMS)
    fails = []

    def check(cond, msg):
        print(f"  {'ok' if cond else 'FAIL'}: {msg}")
        if not cond:
            fails.append(msg)
        return cond

    print("gem4xe-dsio: a program's SIO frames to a FujiNet")
    emu = launch(tag="dsio", memsize="1088K",
                 extra_args=["--disk", G4DISK] + rig.altirra_args())
    b = emu.bridge
    try:
        if boot(b) is None:
            print("FAIL: the runner did not come up")
            return 1
        r = Runner(b, syms)
        g = Gdos(r, check)
        near = r.sc + BUF

        def dsio(cmd, aux, d, n, buf=near, dev=FUJI):
            ret, _ = g.call("Dsio", W(dev), W(cmd), W(aux - 0x10000 if aux > 0x7FFF else aux),
                            W(d), W(n), L(buf))
            return ret

        # -- the host slots ----------------------------------------------------
        r.stage(BUF, b"\xEE" * 256)
        ret = dsio(F_READ_HOSTS, 0, DS_READ, 256)
        if not check(ret == 0, f"Read host slots answered {ret}"
                     + (" -- is the NetSIO hub running?" if ret == EDRVNR else "")):
            return 1
        hosts = r.read(BUF, 256)
        names = [hosts[i * 32:(i + 1) * 32].split(b"\0")[0] for i in range(8)]
        check(names[0] == b"SD", f"Host 1 is {names[0]!r}, not 'SD'")

        far, _ = g.call("Malloc", L(512))
        check(far > 0xFFFF, f"Malloc(512) ${far:06X} is far")
        ret = dsio(F_READ_HOSTS, 0, DS_READ, 256, buf=far)
        sample = bytes(b.cmd(f"EVAL db(${far + i:06X})").get("value") for i in range(32))
        check(ret == 0 and sample == hosts[:32],
              f"Read host slots into far ${far:06X}: {ret}, {sample[:8]!r}")

        r.stage(BUF, b"\xEE" * 304)
        ret = dsio(F_READ_DEVS, 0, DS_READ, 304)
        devs = r.read(BUF, 304)
        hostbytes = [devs[i * 38] for i in range(8)]
        check(ret == 0 and hostbytes == [0xFF] * 8,
              f"Read device slots, 304 bytes: {ret}, the drives' hosts {hostbytes}")

        # -- a folder ----------------------------------------------------------
        check(dsio(F_MOUNT_HOST, 0, DS_NONE, 0) == 0, "Mount host 1")
        r.stage(BUF, f"/{FOLDER}/".encode().ljust(256, b"\0"))
        check(dsio(F_OPEN_DIR, 0, DS_WRITE, 256) == 0, f"Open directory /{FOLDER}/")
        got = {}
        for _ in range(64):
            r.stage(BUF, b"\xEE" * ENTRY_LEN)
            ret = dsio(F_READ_ENTRY, ENTRY_LEN | (EXTRA << 8), DS_READ, ENTRY_LEN)
            if not check(ret == 0, f"Read directory entry {len(got)}: {ret}"):
                break
            e = r.read(BUF, ENTRY_LEN)
            if e[:2] == b"\x7f\x7f":
                break
            name = e[13:].split(b"\0")[0].decode("latin-1")
            is_dir = bool(e[10])
            check(name.endswith("/") == is_dir, f"{name!r}: the slash and the folder flag agree")
            got[name.rstrip("/")] = (is_dir, 0 if is_dir else struct.unpack("<I", e[6:10])[0])
        check(dsio(F_CLOSE_DIR, 0, DS_NONE, 0) == 0, "Close directory")
        want = expected()
        check(got == want, f"/{FOLDER}/ listed {sorted(got.items())}, the SD folder has "
              f"{sorted(want.items())}")

        r.stage(BUF, b"/NOT-THERE/".ljust(256, b"\0"))
        # The FujiNet answers the first try with an error, the OS's SIO tries
        # the command once more, and that try's data frame is not taken:
        # the call ends in a timeout (seen 2026-11-27 over NetSIO, in the
        # FujiNet-PC's log).  So a failed open is ERROR or EDRVNR, and the
        # FujiNet must still answer after it: the browser asks again
        # before it says there is no FujiNet.
        ret = dsio(F_OPEN_DIR, 0, DS_WRITE, 256)
        check(ret in (ERROR, EDRVNR),
              f"Open directory on a folder that is not there: {ret}, want ERROR or EDRVNR")
        dsio(F_CLOSE_DIR, 0, DS_NONE, 0)
        check(dsio(F_READ_HOSTS, 0, DS_READ, 256) == 0,
              "the FujiNet still answers after the failed open")

        # -- the refusals ------------------------------------------------------
        check(dsio(0x53, 0, DS_READ, 4, dev=0x31) == EINVFN,
              "a disk drive (device $31) refused: EINVFN")
        check(dsio(F_READ_HOSTS, 0, DS_READ, 513) == EBADRQ, "513 bytes refused: EBADRQ")
        check(dsio(F_READ_HOSTS, 0, DS_READ, 0) == EBADRQ, "a read of nothing refused: EBADRQ")
        check(dsio(F_READ_HOSTS, 0, 3, 256) == EBADRQ, "direction 3 refused: EBADRQ")

        # -- a disk changed under GEMDOS (step 6) ------------------------------
        D3 = 2                                  # AUX1: the drive from 0
        g.call("Fsetdta", L(r.sc + m15.DTA))

        def put(name):
            r.stage(BUF, name.encode().ljust(256, b"\0"))
            return dsio(F_SET_PATH, D3 | ((0 << 4 | 1) << 8), DS_WRITE, 256)

        def listed():
            got, _ = g.listing("C:\\*.*", 0)
            return sorted(n.split(".")[0] for n in got)

        check(dsio(F_MOUNT_HOST, 0, DS_NONE, 0) == 0, "Mount host 1 again")
        check(put("/SWAPA.ATR") == 0 and dsio(F_MOUNT, D3 | (1 << 8), DS_NONE, 0) == 0,
              "SWAPA.ATR mounted in D3:")
        a = listed()
        check(a == [f"AFILE{i:02d}" for i in range(NSWAP)], f"D3: lists A's {NSWAP} files: {a}")
        h, _ = g.call("Fopen", L(g.string("C:\\AFILE00.DAT")), W(0))
        check(h >= 0, f"a file opened on D3: ({h})")
        check(put("/SWAPB.ATR") == EACCDN, "with it open: Set device full path EACCDN")
        check(dsio(F_MOUNT, D3 | (1 << 8), DS_NONE, 0) == EACCDN, "...Mount image EACCDN")
        check(dsio(F_EJECT, D3, DS_NONE, 0) == EACCDN, "...Unmount image EACCDN")
        check(dsio(F_EJECT, 4, DS_NONE, 0) == 0, "...but Unmount image of D5:, empty, goes through")
        g.call("Fclose", W(h))
        check(put("/SWAPB.ATR") == 0 and dsio(F_MOUNT, D3 | (1 << 8), DS_NONE, 0) == 0,
              "the file closed: SWAPB.ATR mounted in D3:")
        bl = listed()
        check(bl == [f"BFILE{i:02d}" for i in range(NSWAP)],
              f"D3: lists B's {NSWAP} files, none of A's: {bl}")
        check(dsio(F_EJECT, D3, DS_NONE, 0) == 0, "D3: ejected")
    finally:
        emu.stop()
    print(f"gem4xe-dsio: {'PASS' if not fails else 'FAIL'} -- Dsio to the FujiNet, "
          f"{len(fails)} problem(s)")
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
