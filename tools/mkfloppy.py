#!/usr/bin/env python3
"""The gem4xe floppies: SDFS disks with no DOS on them.

The two floppies `make dist` builds each boot a DOS that is not gem4xe's
to give away (fixtures.toml.example), so the public release had none of
its own until these.  Each is a double-sided double-density disk (1440
sectors of 256 bytes, 360 KB) formatted SDFS, with NO boot code beyond
the stub every blank SDFS disk has.

  gem-sys.atr   THE SYSTEM: \\GEM\\ as the card holds it -- GEM.COM, the
                desktop and its resources, LANG.RSC, GEM4XE.CFG, 816.COM
                -- the card's AUTOEXEC.BAT, and INSTALL.BAT.  It boots
                under SpartaDOS X, which lives in the machine rather than
                on the disk: from a cartridge or from Ultimate 1MB flash,
                SDX comes up, changes to the disk in D1: and runs its
                AUTOEXEC.BAT, and that is GEM.
  gem-apps.atr  THE APPLICATIONS: \\APPS\\, the desk accessories and the
                control panel extension in \\GEM\\, and an INSTALL.BAT
                of its own.  Not a boot disk: it goes
                in another drive beside the system, and the desktop opens
                it there.
  gem-qed.atr   QED, the text editor, in \\APPS\\ with its notices, and
                the applications' INSTALL.BAT.  720 KB: QED does not fit
                a 360 KB floppy, so this one is an image for what reads
                images, not a disk for a drive.
  --app PROGRAM AN APPLIANCE: the system without the desktop, and PROGRAM
                as \\GEM\\DESKTOP.PRG, so the disk boots straight into
                that one program and goes back to it when it quits;
                --add its own files (docs/g4dos-plan.md).

A floppy is where gem4xe starts, not where it lives (docs/media.md).
Each disk's INSTALL.BAT copies what that disk holds onto a drive the
user names -- `-INSTALL D2:` at the SpartaDOS X prompt -- and the
system's leaves the drive an AUTOEXEC.BAT when it has none.  One batch a
disk, because SpartaDOS X warns against changing the disk a batch file is
running from.  The accessory is on the applications disk rather than the
system's because the rest of GEMDOS took the DOS 2 floppy under its floor
of free sectors (docs/phase42.md), and every floppy is the system and
nothing else since.

Both stay double-sided, which the system alone no longer needs, so that
the pair is one geometry: the XF551, every SIO emulator and every FAT
loader read it, and SDX mounts it.

  python3 tools/mkfloppy.py <out.atr> [--apps | --qed | --g6502 | --g6502-apps] [--add FILE PATH]...
  python3 tools/mkfloppy.py --batch system|apps <out.bat>

The file tables and the batch files are tools/mkcf.py's own, so the pair
IS the card's system partition in two halves rather than lists that
could drift from it.
"""
import argparse
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import mkcf                                      # noqa: E402
import mkxex                                     # noqa: E402
from atr import ATRImage, Sdfs                   # noqa: E402

SECTOR = 256
SECTORS = 1440                                   # DSDD, as an XF551 writes


# What the applications' and QED's disks say when the machine boots them
# with no SpartaDOS X: they carry no DOS, and the blank stub's answer to
# that was BOOT ERROR repeated, which told a tester in AltirraSDL nothing
# (atr.py say_no_dos).  The system disk boots its own (fdos=True).
NO_DOS = ["gem4xe: this disk has no DOS on it.",
          "Boot the system disk, gem-sys.atr,",   # the editor shows 38 columns
          "or boot this one with SpartaDOS X",
          "(a cartridge, or U1MB flash)."]


def fdos_parts(root):
    """G4DOS and its boot code, out of their links
    (src/fdos.s, src/fdboot.s, src/fdos.scm): G4DOS.SYS from $0700 to
    fd_image_end, and the boot code for sector 1's tail and sectors 2-3."""
    dos_segs, syms = mkxex.read_elf(os.path.join(root, "build", "fdos.elf"))
    code = [d for a, d in dos_segs if a == Sdfs.FDOS_AT]
    if len(code) != 1:
        raise SystemExit("build/fdos.elf: no segment at $0700 -- fd_base "
                         "must be there to the byte (src/fdos.scm)")
    dos = code[0][:syms["fd_image_end"] - Sdfs.FDOS_AT]
    boot = dict(mkxex.read_elf(os.path.join(root, "build", "fdboot.elf"))[0])
    if set(boot) != {0x3030, 0x3080}:
        raise SystemExit(f"build/fdboot.elf: segments at "
                         f"{sorted(hex(a) for a in boot)}, not $3030 and $3080")
    return boot[0x3030], boot[0x3080], dos


# G4DOS's shell (src/shell/shell.c): beside G4DOS.SYS in the root, where
# G4DOS's loader looks for it -- what a program that is done, or GEM when
# it quits, comes back to.  The system floppy has it; an appliance has not,
# so that leaving the program starts it again (docs/g4dos-plan.md, step 4).
SHELL = ("build/shell.sys", "SHELL.SYS")


def build(out, adds=(), boot=mkcf.BOOT, root=None, table=None, install=None,
          dirs=("GEM",), volname="GEM4XE", sectors=SECTORS, fdos=True,
          shell=True):
    """The system floppy by default; build_apps() for the other."""
    root = root or os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    table = mkcf.SYSTEM if table is None else table
    install = mkcf.INSTALL_SYSTEM if install is None else install
    img = ATRImage(SECTOR, sectors)
    fs = Sdfs.format(img, volname)
    for d in dirs:
        fs.mkdir(d)
    extra = [SHELL] if fdos and shell else []
    for path, name in list(table) + extra + list(adds):
        with open(os.path.join(root, path), "rb") as f:
            data = f.read()
        fs.add_file(name, data)
        print(f"{out}: {name} <- {path} ({len(data)} bytes)")
    if fdos:
        b1, b23, dos = fdos_parts(root)
        fs.boot_gem4xe(b1, b23, dos)
        print(f"{out}: boots {Sdfs.FDOS_NAME} ({len(dos)} bytes) "
              f"without SpartaDOS X")
    else:
        fs.say_no_dos(NO_DOS)
    if boot:
        fs.add_file("AUTOEXEC.BAT", mkcf.batch(boot))
    if install:
        fs.add_file("INSTALL.BAT", mkcf.batch(install))
    img.save(out)
    free = fs.free_count()
    print(f"{out}: {img!r}, {fs.volname}, {"its own DOS, G4DOS" if fdos else "no DOS"}; {free} sectors free, "
          f"{free * (SECTOR - 2) // 1024} KB")
    return out


# The desktop's own files, which an appliance disk leaves out.
DESKTOP_ONLY = {"GEM>DESKTOP.PRG", "GEM>DESKTOP.RSC", "GEM>PREFS.RSC",
                "GEM>DESKICON.RSC"}


def build_app(out, program, adds=(), root=None, volname=None):
    """An appliance: a disk that boots straight into one program
    (docs/g4dos-plan.md, step 1).  The system without the desktop, and
    PROGRAM as \\GEM\\DESKTOP.PRG, so the shell runs it where it would
    run the desktop -- and again when it quits.  Its own files are `adds`;
    GEM>NAME beside it is found by a bare name under G4DOS and under
    SpartaDOS X alike (AUTOEXEC.BAT puts SpartaDOS X there).  No
    INSTALL.BAT: an appliance is not installed.  And no SHELL.SYS: when
    the program quits, G4DOS's loader finds no shell and starts the
    program again."""
    table = [(p, n) for p, n in mkcf.SYSTEM if n not in DESKTOP_ONLY]
    table.append((program, "GEM>DESKTOP.PRG"))
    if volname is None:
        volname = os.path.splitext(os.path.basename(program))[0].upper()[:8]
    return build(out, adds, table=table, install=[], volname=volname,
                 shell=False)


# THE 6502 FLOPPY: G4DOS, and the 6502 system as GEM.COM -- A6 with its
# go and the desktop in one more load segment (build/a6auto.xex,
# tools/bsp6502/rules.mk) -- beside the desktop, the Control Panel and
# their resources, all in the root, where A6 looks on D1: first.  One
# disk: SDFS's 1440 sectors take what took two MyDOS floppies, and the
# MyDOS that booted those is not gem4xe's to give away.
G6502 = [("build/a6auto.xex", "GEM.COM"),
         ("build/desktop.rsc", "DESKTOP.RSC"),
         ("build/deskicon.rsc", "DESKICON.RSC"),
         ("build/prefs.rsc", "PREFS.RSC"),
         ("build/desk6.g6a", "P6PROG.G6A"),
         ("build/p6mprog.g6a", "P6M.G6A"),
         ("build/cpanel6.g6a", "CPANEL.G6A"),
         ("build/cpanel.rsc", "CPANEL.RSC"),
         ("build/general.rsc", "GENERAL.RSC"),
         ("build/color.rsc", "COLOR.RSC"),
         ("build/fujinet6.g6a", "FUJINET.G6A"),
         ("build/fujinet.rsc", "FUJINET.RSC"),
         ("build/calc6.g6a", "CALC.G6A"),
         ("build/calc.rsc", "CALC.RSC"),
         ("build/clock6.g6a", "CLOCK.G6A"),
         ("build/clock.rsc", "CLOCK.RSC"),
         ("build/mines6.g6a", "MINES.G6A"),
         ("build/mines.rsc", "MINES.RSC"),
         ("build/g4bench6.g6a", "G4BENCH.G6A"),
         ("build/diskutil6.g6a", "DISKUTIL.G6A"),
         ("build/diskutil.rsc", "DISKUTIL.RSC"),
         ("build/dup6.g6a", "DUP.G6A"),
         ("build/dup.rsc", "DUP.RSC"),
         ("build/edit6.g6a", "EDIT.G6A"),
         ("build/edit.rsc", "EDIT.RSC")]


def build_6502(out, root=None):
    return build(out, (), None, root, G6502, [], (), "GEM6502", shell=False)


# THE 6502 APPLICATIONS FLOPPY: what no longer fits beside the system on
# the first (it is the 6502 cartridge's ROM disk too, tools/mkcar.py) --
# not a boot disk, read in D2: or any drive, each program with its
# resource beside it, where rsrc_load finds it (test-d6 runs CPANEL.G6A
# from D2: that way).
G6502_APPS = [("build/gemarc6.g6a", "GEMARC.G6A"),
              ("build/gemarc.rsc", "GEMARC.RSC")]


def build_6502_apps(out, root=None):
    return build(out, (), None, root, G6502_APPS, [], (), "GEM6502A", fdos=False)


def build_apps(out, root=None):
    return build(out, (), None, root, mkcf.APPS, mkcf.INSTALL_APPS,
                 mkcf.DIRS, "GEMAPPS", fdos=False)


# QED is 361 KB with its resource, and a double-sided double-density
# floppy holds 360: so its image is twice that, 720 KB -- an IMAGE rather
# than a floppy, for what reads one (an SIO emulator, a FujiNet, a
# SIDE3's loader, SDX mounting it), not a drive.
QED_SECTORS = 2 * SECTORS


def build_qed(out, root=None):
    """QED's own image (mkcf.QED), with the applications' INSTALL.BAT."""
    return build(out, (), None, root, mkcf.QED, mkcf.INSTALL_APPS,
                 mkcf.DIRS, "GEMQED", QED_SECTORS, fdos=False)


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("out")
    ap.add_argument("--apps", action="store_true",
                    help="the applications floppy rather than the system's")
    ap.add_argument("--g6502", action="store_true",
                    help="the 6502 floppy (G6502): G4DOS and the 6502 system")
    ap.add_argument("--g6502-apps", action="store_true",
                    help="the 6502 applications floppy (G6502_APPS)")
    ap.add_argument("--qed", action="store_true",
                    help="QED's floppy (mkcf.QED)")
    ap.add_argument("--app", metavar="PROGRAM",
                    help="an appliance: the system with PROGRAM in the "
                         "desktop's place, and no desktop")
    ap.add_argument("--batch", choices=("system", "apps"),
                    help="write that disk's INSTALL.BAT to OUT, and nothing else")
    ap.add_argument("--add", nargs=2, action="append", default=[],
                    metavar=("FILE", "PATH"))
    a = ap.parse_args(argv)
    if a.batch:
        with open(a.out, "wb") as f:
            f.write(mkcf.batch(mkcf.INSTALL_SYSTEM if a.batch == "system"
                               else mkcf.INSTALL_APPS))
        return 0
    if a.app:
        build_app(a.out, a.app, a.add)
    elif a.g6502:
        build_6502(a.out)
    elif a.g6502_apps:
        build_6502_apps(a.out)
    elif a.qed:
        build_qed(a.out)
    elif a.apps:
        build_apps(a.out)
    else:
        build(a.out, a.add)
    return 0


if __name__ == "__main__":
    sys.exit(main())
