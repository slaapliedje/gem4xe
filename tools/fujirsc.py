#!/usr/bin/env python3
"""FUJINET.RSC: the FujiNet program's resource, built on the host.

    tools/fujirsc.py build/fujinet.rsc build/fujirsc.h

Three trees -- the menu bar, the About box and the Mount dialog -- and
the free strings: every alert, the window's title and the words of its
information line.  None of them is in the C (docs/shipping.md).  A '#'
in a string is a number the program puts there, an '@' a name.

The menu is laid out as RCS lays one out, the way tools/gemarcrsc.py's
is: titles packed on the bar, a drop-down per title at the title's
column, the Desk box with eight children for the AES to put accessories
in.  The Mount dialog's drives and its two modes are each a row of
radio buttons in a box of their own, because RBUTTON is exclusive among
siblings.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import rsc                                  # noqa: E402
from rsc import ch, NIL                     # noqa: E402
from aesref import (G_BOX, G_IBOX, G_STRING, G_BUTTON, G_TITLE,  # noqa: E402
                    NONE, NORMAL, SELECTABLE, DEFAULT, EXIT, DISABLED,
                    RBUTTON, OUTLINED, LASTOB)

ADMENU, ADABOUT, ADMOUNT = 0, 1, 2


def keyed(label, key, width):
    """An item with its CONTROL shortcut at the right, TOS-style."""
    return "  " + label.ljust(width - 5) + "^" + key + " "


FILE_W, VIEW_W = 19, 15
MENU = [
    (" Desk ", 2, 20, ["  About FujiNet...", "-", "1", "2", "3", "4", "5", "6"]),
    (" File ", 8, FILE_W, [keyed("Open", "O", FILE_W),
                           keyed("Up a level", "U", FILE_W), "-",
                           keyed("Mount...", "M", FILE_W),
                           keyed("Eject", "E", FILE_W), "-",
                           keyed("Quit", "Q", FILE_W)]),
    (" View ", 14, VIEW_W, [keyed("Hosts", "H", VIEW_W),
                            keyed("Drives", "D", VIEW_W)]),
]
TITLE_X = [0, 6, 12]
ACTIVE_W = 18                               # " Desk " to " View "

ROOT, THEBAR, THEACTIVE = 0, 1, 2
DESKMENU, FILEMENU, VIEWMENU = 3, 4, 5
THEDROPS = 6
DESKBOX, ABOUITEM = 7, 8                    # 9 separator, 10..15 accessories
FILEBOX, OPENITEM, UPITEM = 16, 17, 18      # 19 separator
MOUNTITEM, EJECTITEM = 20, 21               # 22 separator
QUITITEM = 23
VIEWBOX, HOSTSITEM, DRIVESITEM = 24, 25, 26
NOBS_MENU = 27


def menu_tree(r):
    objs = [
        (NIL, THEBAR, THEDROPS, G_IBOX, NONE, NORMAL, 0, ch(0), ch(0), ch(80), ch(30)),
        (THEDROPS, THEACTIVE, THEACTIVE, G_BOX, NONE, NORMAL, 0x00001100,
         ch(0), ch(0), ch(80), ch(1, 2)),
        (THEBAR, DESKMENU, VIEWMENU, G_IBOX, NONE, NORMAL, 0,
         ch(2), ch(0), ch(ACTIVE_W), ch(1, 3)),
    ]
    for i, (title, _, _, _) in enumerate(MENU):
        nxt = THEACTIVE if i == len(MENU) - 1 else DESKMENU + i + 1
        objs.append((nxt, NIL, NIL, G_TITLE, NONE, NORMAL, r.string(title),
                     ch(TITLE_X[i]), ch(0), ch(len(title)), ch(1, 3)))
    objs.append((ROOT, DESKBOX, VIEWBOX, G_IBOX, NONE, NORMAL, 0,
                 ch(0), ch(1, 3), ch(80), ch(30 - 1)))
    box = THEDROPS + 1
    for i, (_, x, w, items) in enumerate(MENU):
        first, last = box + 1, box + len(items)
        nxt = THEDROPS if i == len(MENU) - 1 else last + 1
        objs.append((nxt, first, last, G_BOX, NONE, NORMAL, 0x00FF1100,
                     ch(x), ch(0), ch(w), ch(len(items))))
        for j, item in enumerate(items):
            state = NORMAL
            if item == "-":
                item, state = "-" * w, DISABLED
            flags = LASTOB if i == len(MENU) - 1 and j == len(items) - 1 else NONE
            nxt = box if j == len(items) - 1 else first + j + 1
            objs.append((nxt, NIL, NIL, G_STRING, flags, state, r.string(item),
                         ch(0), ch(j), ch(w), ch(1)))
        box = last + 1
    assert len(objs) == NOBS_MENU, (len(objs), NOBS_MENU)
    assert objs[ABOUITEM][6].s.startswith("  About")
    assert objs[OPENITEM][6].s.startswith("  Open")
    assert objs[UPITEM][6].s.startswith("  Up a level")
    assert objs[MOUNTITEM][6].s.startswith("  Mount")
    assert objs[EJECTITEM][6].s.startswith("  Eject")
    assert objs[QUITITEM][6].s.startswith("  Quit")
    assert objs[HOSTSITEM][6].s.startswith("  Hosts")
    assert objs[DRIVESITEM][6].s.startswith("  Drives")
    assert objs[DESKBOX][2] - objs[DESKBOX][1] == 7    # eight children
    return r.tree(objs)


def _version():
    here = os.path.dirname(os.path.abspath(__file__))
    with open(os.path.join(here, "..", "VERSION")) as f:
        return f.read().strip()


ABOUT_W, ABOUT_H = 36, 11


def _mid(text, w=ABOUT_W):
    return (w - len(text)) // 2


ABOUT_LINES = [
    ("FujiNet", 1),
    ("The FujiNet's hosts and drives", 3),
    ("from gem4xe " + _version(), 4),
    ("Open a host to see its disks;", 6),
    ("open a disk to put it in a drive.", 7),
]
ABOUT = [(t, _mid(t), y) for t, y in ABOUT_LINES]
NOBS_ABOUT = len(ABOUT) + 2
ABOK = NOBS_ABOUT - 1


def about_tree(r):
    objs = [(NIL, 1, ABOK, G_BOX, NONE, OUTLINED, 0x00021100,
             ch(0), ch(0), ch(ABOUT_W), ch(ABOUT_H))]
    for i, (text, x, y) in enumerate(ABOUT):
        objs.append((i + 2, NIL, NIL, G_STRING, NONE, NORMAL, r.string(text),
                     ch(x), ch(y), ch(len(text)), ch(1)))
    objs.append((ROOT, NIL, NIL, G_BUTTON, SELECTABLE | DEFAULT | EXIT | LASTOB,
                 NORMAL, r.string("OK"), ch((ABOUT_W - 8) // 2), ch(ABOUT_H - 2),
                 ch(8), ch(1)))
    assert len(objs) == NOBS_ABOUT
    return r.tree(objs)


# The Mount dialog.  MTNAME's text is the program's (the image's name,
# up to MT_NAMEW characters): the resource gives it a blank one of that
# width.
MOUNT_W, MOUNT_H = 42, 12
MT_NAMEW = 36
MTTITLE, MTNAME, MTDLABEL, MTDBOX = 1, 2, 3, 4
MTD1 = 5                                    # ..MTD1 + 7: D1: to D8:
MTMLABEL, MTMBOX, MTREAD, MTWRITE = 13, 14, 15, 16
MTOK, MTCANCEL = 17, 18
NOBS_MOUNT = 19
MT_TITLE = "Put a disk in a drive"


def mount_tree(r):
    objs = [(NIL, MTTITLE, MTCANCEL, G_BOX, NONE, OUTLINED, 0x00021100,
             ch(0), ch(0), ch(MOUNT_W), ch(MOUNT_H)),
            (MTNAME, NIL, NIL, G_STRING, NONE, NORMAL, r.string(MT_TITLE),
             ch(_mid(MT_TITLE, MOUNT_W)), ch(1), ch(len(MT_TITLE)), ch(1)),
            (MTDLABEL, NIL, NIL, G_STRING, NONE, NORMAL, r.string(" " * MT_NAMEW),
             ch(2), ch(3), ch(MT_NAMEW), ch(1)),
            (MTDBOX, NIL, NIL, G_STRING, NONE, NORMAL, r.string("Drive"),
             ch(2), ch(5), ch(5), ch(1)),
            (MTMLABEL, MTD1, MTD1 + 7, G_IBOX, NONE, NORMAL, 0,
             ch(9), ch(5), ch(31), ch(1))]   # D8 ends at 40, the frame at 42
    for i in range(8):
        nxt = MTDBOX if i == 7 else MTD1 + i + 1
        objs.append((nxt, NIL, NIL, G_BUTTON, SELECTABLE | RBUTTON, NORMAL,
                     r.string(f"D{i + 1}"), ch(i * 4), ch(0), ch(3), ch(1)))
    objs += [(MTMBOX, NIL, NIL, G_STRING, NONE, NORMAL, r.string("Use"),
              ch(2), ch(7), ch(3), ch(1)),
             (MTOK, MTREAD, MTWRITE, G_IBOX, NONE, NORMAL, 0,
              ch(9), ch(7), ch(27), ch(1)),
             (MTWRITE, NIL, NIL, G_BUTTON, SELECTABLE | RBUTTON, NORMAL,
              r.string("Read only"), ch(0), ch(0), ch(12), ch(1)),
             (MTMBOX, NIL, NIL, G_BUTTON, SELECTABLE | RBUTTON, NORMAL,
              r.string("Read-write"), ch(14), ch(0), ch(12), ch(1)),
             (MTCANCEL, NIL, NIL, G_BUTTON, SELECTABLE | DEFAULT | EXIT, NORMAL,
              r.string("Mount"), ch(9), ch(MOUNT_H - 2), ch(10), ch(1)),
             (ROOT, NIL, NIL, G_BUTTON, SELECTABLE | EXIT | LASTOB, NORMAL,
              r.string("Cancel"), ch(23), ch(MOUNT_H - 2), ch(10), ch(1))]
    assert len(objs) == NOBS_MOUNT, len(objs)
    assert objs[MTD1 + 7][6].s == "D8"
    assert objs[MTREAD][6].s == "Read only" and objs[MTOK][6].s == "Mount"
    return r.tree(objs)


# The free strings, in order: (index name, text).
STRINGS = [
    ("ST_TITLE", " FujiNet "),
    ("ST_HOSTS", "Hosts: open one to see its disks"),
    ("ST_DRIVES", "Drives D1: to D8:"),
    ("ST_FOLDER", "@  (# items)"),
    ("ST_EMPTY", "(empty)"),
    ("ST_RO", "read only"),
    ("ST_RW", "read-write"),
    ("ST_NOFUJI", "[3][No FujiNet answered.|Is it on the serial bus|and switched on?][Retry| Quit ]"),
    ("ST_NOMEM", "[3][There is not enough memory|for FujiNet.][ Quit ]"),
    ("ST_NOHOST", "[3][The host did not answer.][ OK ]"),
    ("ST_NODIR", "[3][That folder would not open.][ OK ]"),
    ("ST_FULL", "[1][The folder has more than|# entries.  The first #|are shown.][ OK ]"),
    ("ST_LONG", "[1][That name is too long for|the FujiNet to mount.][ OK ]"),
    ("ST_MOUNTED", "[1][@|is in D#:.][ OK ]"),
    ("ST_NOMOUNT", "[3][The disk would not go in|D#:.  The FujiNet said no.][ OK ]"),
    ("ST_EJECT", "[2][Take the disk out of D#:?][Eject|Cancel]"),
    ("ST_NOEJECT", "[3][The disk would not come|out of D#:.][ OK ]"),
    ("ST_BOOTDRV", "[1][D#: holds the running|system, so its disk|stays.][ OK ]"),
    ("ST_NODRIVE", "[1][Every drive is the system's|or another device's.][ OK ]"),
]


def build():
    r = rsc.Rsc()
    assert menu_tree(r) == ADMENU
    assert about_tree(r) == ADABOUT
    assert mount_tree(r) == ADMOUNT
    for i, (name, text) in enumerate(STRINGS):
        assert r.free_string(text) == i, (name, i)
    return r


INDICES = [("ADMENU", ADMENU), ("ADABOUT", ADABOUT), ("ADMOUNT", ADMOUNT),
           ("DESKMENU", DESKMENU), ("FILEMENU", FILEMENU), ("VIEWMENU", VIEWMENU),
           ("ABOUITEM", ABOUITEM), ("OPENITEM", OPENITEM), ("UPITEM", UPITEM),
           ("MOUNTITEM", MOUNTITEM), ("EJECTITEM", EJECTITEM),
           ("QUITITEM", QUITITEM), ("HOSTSITEM", HOSTSITEM),
           ("DRIVESITEM", DRIVESITEM), ("ABOK", ABOK),
           ("MTNAME", MTNAME), ("MT_NAMEW", MT_NAMEW), ("MTD1", MTD1),
           ("MTREAD", MTREAD), ("MTWRITE", MTWRITE), ("MTOK", MTOK),
           ("MTCANCEL", MTCANCEL),
           *[(name, i) for i, (name, _) in enumerate(STRINGS)]]


def c_header(data):
    lines = [f"/* {os.path.basename(sys.argv[0])}: FUJINET.RSC's indices "
             f"(the file is {len(data)} bytes).  Generated -- do not edit. */",
             "#ifndef FUJI_RSC_H", "#define FUJI_RSC_H"]
    lines += [f"#define {name:<12s} {value}" for name, value in INDICES]
    lines.append("#endif")
    return "\n".join(lines) + "\n"


def main(argv):
    if len(argv) != 3:
        print(__doc__)
        return 2
    data = build().file()
    with open(argv[1], "wb") as f:
        f.write(data)
    with open(argv[2], "w") as f:
        f.write(c_header(data))
    print(f"{argv[1]}: {len(data)} bytes; {argv[2]}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
