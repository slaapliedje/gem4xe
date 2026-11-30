#!/usr/bin/env python3
"""FUJINET.RSC: the FujiNet program's resource, built on the host.

    tools/fujirsc.py build/fujinet.rsc build/fujirsc.h

Five trees -- the menu bar, the About box, the Mount dialog, the Hosts
dialog and the Wi-Fi dialog -- and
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
from aesref import (G_BOX, G_IBOX, G_STRING, G_BUTTON, G_TITLE, G_FTEXT,  # noqa: E402
                    NONE, NORMAL, SELECTABLE, DEFAULT, EXIT, DISABLED, EDITABLE,
                    RBUTTON, OUTLINED, LASTOB)

ADMENU, ADABOUT, ADMOUNT, ADHOSTS, ADWIFI = 0, 1, 2, 3, 4


def keyed(label, key, width):
    """An item with its CONTROL shortcut at the right, TOS-style."""
    return "  " + label.ljust(width - 5) + "^" + key + " "


FILE_W, VIEW_W, OPTS_W = 19, 15, 16
MENU = [
    (" Desk ", 2, 20, ["  About FujiNet...", "-", "1", "2", "3", "4", "5", "6"]),
    (" File ", 8, FILE_W, [keyed("Open", "O", FILE_W),
                           keyed("Up a level", "U", FILE_W), "-",
                           keyed("Mount...", "M", FILE_W),
                           keyed("Eject", "E", FILE_W), "-",
                           keyed("Quit", "Q", FILE_W)]),
    (" View ", 14, VIEW_W, [keyed("Hosts", "H", VIEW_W),
                            keyed("Drives", "D", VIEW_W)]),
    (" Options ", 20, OPTS_W, [keyed("Hosts...", "K", OPTS_W),
                               keyed("Wi-Fi...", "W", OPTS_W)]),
]
TITLE_X = [0, 6, 12, 18]
ACTIVE_W = 27                               # " Desk " to " Options "

ROOT, THEBAR, THEACTIVE = 0, 1, 2
DESKMENU, FILEMENU, VIEWMENU, OPTSMENU = 3, 4, 5, 6
THEDROPS = 7
DESKBOX, ABOUITEM = 8, 9                    # 10 separator, 11..16 accessories
FILEBOX, OPENITEM, UPITEM = 17, 18, 19      # 20 separator
MOUNTITEM, EJECTITEM = 21, 22               # 23 separator
QUITITEM = 24
VIEWBOX, HOSTSITEM, DRIVESITEM = 25, 26, 27
OPTSBOX, EHOSTITEM, WIFIITEM = 28, 29, 30
NOBS_MENU = 31


def menu_tree(r):
    objs = [
        (NIL, THEBAR, THEDROPS, G_IBOX, NONE, NORMAL, 0, ch(0), ch(0), ch(80), ch(30)),
        (THEDROPS, THEACTIVE, THEACTIVE, G_BOX, NONE, NORMAL, 0x00001100,
         ch(0), ch(0), ch(80), ch(1, 2)),
        (THEBAR, DESKMENU, OPTSMENU, G_IBOX, NONE, NORMAL, 0,
         ch(2), ch(0), ch(ACTIVE_W), ch(1, 3)),
    ]
    for i, (title, _, _, _) in enumerate(MENU):
        nxt = THEACTIVE if i == len(MENU) - 1 else DESKMENU + i + 1
        objs.append((nxt, NIL, NIL, G_TITLE, NONE, NORMAL, r.string(title),
                     ch(TITLE_X[i]), ch(0), ch(len(title)), ch(1, 3)))
    objs.append((ROOT, DESKBOX, OPTSBOX, G_IBOX, NONE, NORMAL, 0,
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
    assert objs[EHOSTITEM][6].s.startswith("  Hosts...")
    assert objs[WIFIITEM][6].s.startswith("  Wi-Fi")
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


# The Hosts dialog: the eight slots, each an editable field of
# FN_HOST_LEN - 1 places (the frame keeps a NUL), any character.
HOSTS_W, HOSTS_H = 42, 14
HO_PLACES = 31
HOTITLE, HO1 = 1, 2                         # HO1..HO1 + 7: the slots
HOOK, HOCANCEL = 10, 11
NOBS_HOSTS = 12
HO_TITLE = "The FujiNet's hosts"


def hosts_tree(r):
    objs = [(NIL, HOTITLE, HOCANCEL, G_BOX, NONE, OUTLINED, 0x00021100,
             ch(0), ch(0), ch(HOSTS_W), ch(HOSTS_H)),
            (HO1, NIL, NIL, G_STRING, NONE, NORMAL, r.string(HO_TITLE),
             ch(_mid(HO_TITLE, HOSTS_W)), ch(1), ch(len(HO_TITLE)), ch(1))]
    for i in range(8):
        tmpl = f"{i + 1}: " + "_" * HO_PLACES
        objs.append((HO1 + i + 1, NIL, NIL, G_FTEXT, EDITABLE, NORMAL,
                     r.ted(" " * HO_PLACES, tmpl, "X"),
                     ch(4), ch(3 + i), ch(len(tmpl)), ch(1)))
    objs += [(HOCANCEL, NIL, NIL, G_BUTTON, SELECTABLE | DEFAULT | EXIT, NORMAL,
              r.string("Save"), ch(9), ch(HOSTS_H - 2), ch(10), ch(1)),
             (ROOT, NIL, NIL, G_BUTTON, SELECTABLE | EXIT | LASTOB, NORMAL,
              r.string("Cancel"), ch(23), ch(HOSTS_H - 2), ch(10), ch(1))]
    assert len(objs) == NOBS_HOSTS
    return r.tree(objs)


# The Wi-Fi dialog.  WFLINE1/2 are the program's (the network, its
# address, the firmware), and WFFOUND (how many a scan found); the eight network buttons' labels are the
# program's too, from a scan; the password is typed, up to WF_PLACES.
WIFI_W, WIFI_H = 50, 20
WF_LABELW = 22
WF_PLACES = 36
WFTITLE, WFLINE1, WFLINE2, WFFOUND, WFNBOX = 1, 2, 3, 4, 5
WFNET1 = 6                                  # ..WFNET1 + 7
WFPASS, WFOK, WFSCAN, WFCANCEL = 14, 15, 16, 17
NOBS_WIFI = 18
WF_TITLE = "Wi-Fi"


def wifi_tree(r):
    objs = [(NIL, WFTITLE, WFCANCEL, G_BOX, NONE, OUTLINED, 0x00021100,
             ch(0), ch(0), ch(WIFI_W), ch(WIFI_H)),
            (WFLINE1, NIL, NIL, G_STRING, NONE, NORMAL, r.string(WF_TITLE),
             ch(_mid(WF_TITLE, WIFI_W)), ch(1), ch(len(WF_TITLE)), ch(1)),
            (WFLINE2, NIL, NIL, G_STRING, NONE, NORMAL, r.string(" " * 46),
             ch(2), ch(3), ch(46), ch(1)),
            (WFFOUND, NIL, NIL, G_STRING, NONE, NORMAL, r.string(" " * 46),
             ch(2), ch(4), ch(46), ch(1)),
            (WFNBOX, NIL, NIL, G_STRING, NONE, NORMAL, r.string(" " * 30),
             ch(2), ch(6), ch(30), ch(1)),
            # a button's frame is outside its cell: a row between them
            (WFPASS, WFNET1, WFNET1 + 7, G_IBOX, NONE, NORMAL, 0,
             ch(2), ch(8), ch(46), ch(7))]
    for i in range(8):
        nxt = WFNBOX if i == 7 else WFNET1 + i + 1
        objs.append((nxt, NIL, NIL, G_BUTTON, SELECTABLE | RBUTTON, NORMAL,
                     r.string(" " * WF_LABELW), ch((i % 2) * 24), ch((i // 2) * 2),
                     ch(WF_LABELW), ch(1)))
    tmpl = "Password: " + "_" * WF_PLACES
    objs += [(WFOK, NIL, NIL, G_FTEXT, EDITABLE, NORMAL,
              r.ted(" " * WF_PLACES, tmpl, "X"),
              ch(2), ch(16), ch(len(tmpl)), ch(1)),
             (WFSCAN, NIL, NIL, G_BUTTON, SELECTABLE | DEFAULT | EXIT, NORMAL,
              r.string("Connect"), ch(4), ch(WIFI_H - 2), ch(11), ch(1)),
             (WFCANCEL, NIL, NIL, G_BUTTON, SELECTABLE | EXIT, NORMAL,
              r.string("Scan again"), ch(18), ch(WIFI_H - 2), ch(12), ch(1)),
             (ROOT, NIL, NIL, G_BUTTON, SELECTABLE | EXIT | LASTOB, NORMAL,
              r.string("Cancel"), ch(34), ch(WIFI_H - 2), ch(11), ch(1))]
    assert len(objs) == NOBS_WIFI, len(objs)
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
    ("ST_NOSAVE", "[3][The FujiNet would not take|the hosts.][ OK ]"),
    ("ST_WNET", "Network: "),
    ("ST_WUP", "  (connected)"),
    ("ST_WDOWN", "  (not connected)"),
    ("ST_WADDR", "Address: "),
    ("ST_WVER", "   Firmware: "),
    ("ST_WFOUND", "Networks found: #"),
    ("ST_WJOIN", "[1][The FujiNet is joining|@.][ OK ]"),
    ("ST_WNOJOIN", "[3][The FujiNet could not|join @.][ OK ]"),
    ("ST_WNONE", "[1][Pick a network first.][ OK ]"),
    ("ST_BUSY", "[1][A file is open on D#:.|Close it, then try again.][ OK ]"),
]


def build():
    r = rsc.Rsc()
    assert menu_tree(r) == ADMENU
    assert about_tree(r) == ADABOUT
    assert mount_tree(r) == ADMOUNT
    assert hosts_tree(r) == ADHOSTS
    assert wifi_tree(r) == ADWIFI
    for i, (name, text) in enumerate(STRINGS):
        assert r.free_string(text) == i, (name, i)
    return r


INDICES = [("ADMENU", ADMENU), ("ADABOUT", ADABOUT), ("ADMOUNT", ADMOUNT),
           ("ADHOSTS", ADHOSTS), ("ADWIFI", ADWIFI),
           ("DESKMENU", DESKMENU), ("FILEMENU", FILEMENU), ("VIEWMENU", VIEWMENU),
           ("OPTSMENU", OPTSMENU), ("EHOSTITEM", EHOSTITEM), ("WIFIITEM", WIFIITEM),
           ("HO1", HO1), ("HO_PLACES", HO_PLACES), ("HOOK", HOOK),
           ("WFLINE1", WFLINE1), ("WFLINE2", WFLINE2), ("WFFOUND", WFFOUND),
           ("WFNET1", WFNET1), ("WF_LABELW", WF_LABELW), ("WFPASS", WFPASS),
           ("WF_PLACES", WF_PLACES), ("WFOK", WFOK), ("WFSCAN", WFSCAN),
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
