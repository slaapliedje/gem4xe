#!/usr/bin/env python3
"""n6_menu.py -- make test-n6: the desktop's MENUS on a stock 6502.

No gate chose a desktop menu item on the 6502 until a real 600XL did:
the drop-down opened, the click closed it, the title stayed selected and
nothing happened.  The AES sent MN_SELECTED to proc_app, its slot 0 --
on the 65C816 always the program whose bar it is, on the 6502 A6, which
runs the desktop as another process (src/aes/ctrl.c, hctl_rect).  The
gate holds the desktop, loaded as test-d6 loads it, to:

  - a drop-down's save and restore: File dropped, View in its place,
    and a click on the empty desk closing it leave every pixel of the
    screen as it was (src/vdi/dev_antic.c, save_rows);
  - every drop-down -- Desk, File, View, Options -- drawn by objc_draw
    and by the one ESC_MENU call (src/aes/objc.c, ob_items6) is the same
    screen, pixel for pixel;
  - ...and kept, then put back from what was kept (src/aes/menu.c,
    mk_keep/mk_show), the same again, with one more in mk_hits; on ANTIC
    each picture put back over a desk of noise is what drawing it there
    draws, so a picture carries nothing from under the menu;
  - the purge: A6 fills the far heap ($063C 'F', src/a6_evt.c's
    host_fill) until far_alloc refuses, so the kept pictures (purge
    level 3) must go and far_purge_hook must clear them from mk_at; then
    File's next drop is drawn, not put back, the same pixels, and kept;
  - Desk > About gem4xe...: the desktop's own message buffer (G.g_rmsg,
    in its RAM under the ROM) holds MN_SELECTED for DESKMENU/ABOUITEM;
    the About box is drawn over the desk, and says what the machine is:
    6502, ANTIC or VBXE, 1088K -- which this gate knows because it chose
    the machine, read out of the box's own strings in the desktop's far
    memory; Return closes it, and the desk
    and the Desk title are back as they were -- the title put back is
    the desktop's menu_tnormal, so it is the desktop having ACTED;
  - View > Show as text, then Show as icons: G.g_iview goes 0 -> 1 -> 0,
    a change only the desktop's own handler makes, and the View title is
    put back each time;
  - no call refused.

G's offsets are read from desk.h's layout and checked first: g_desk must
be the desk under the bar (0, hbox, the screen's width, the rest of its
height), so a moved field fails here by name, not as a silent miss.

With --vbxe (make test-n6v) the same on a VBXE machine, 640x240.

    python3 tests/emu/n6_menu.py [--vbxe] [--shot]
"""
import os
import re
import sys

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")
sys.path.insert(0, os.path.join(ROOT, "tools"))
from a8test.launcher import launch          # noqa: E402

DISK = os.path.abspath(os.path.join(ROOT, "build", "a6d-boot.atr"))
DESK = os.path.abspath(os.path.join(ROOT, "build", "a6d-desk.atr"))
MAP = os.path.abspath(os.path.join(ROOT, "build", "a6.map"))
DMAP = os.path.abspath(os.path.join(ROOT, "build", "desk6.map"))
RSCH = os.path.abspath(os.path.join(ROOT, "build", "deskrsc.h"))
STATUS = 0x0600
MN_SELECTED = 10
# desk.h's DESKTOP_GLOBALS on the 6502: six 4-byte tree/far pointers,
# then g_handle, g_wchar, g_hchar, g_wbox, g_hbox, g_desk ...
G_HBOX, G_DESK, G_IVIEW, G_RMSG = 0x20, 0x22, 0x2E, 0x4C
G_AINFO = 0x04                          # G.a_info, the About tree (far)
OBJ_SIZE, OB_SPEC = 24, 12              # an OBJECT on the 6502
# where the screen puts things (screen pixels; found from screenshots)
AT = dict(W=320, H=192, DESK_T=(14, 3), ABOUT=(30, 13), VIEW_T=(100, 3),
          ICONS=(110, 11), TEXT=(110, 17), PARK=(200, 120),
          TITLES=(0, 0, 180, 8), MIDDLE=(60, 60, 260, 140), OFF=(8, 24), SCREEN=(0, 0, 320, 192), OPTS_T=(140, 3),
          D1=(34, 26), D2=(114, 26), FILE_T=(52, 3), OPEN=(62, 13),
          T_BACK=(108, 38, 152, 43), T_FRONT=(108, 50, 152, 55), DIGIT=(6, 12))
VBXE_AT = dict(W=640, H=240, DESK_T=(30, 4), ABOUT=(50, 15), VIEW_T=(135, 4),
               ICONS=(150, 15), TEXT=(150, 23), PARK=(400, 150),
               TITLES=(0, 0, 360, 10), MIDDLE=(120, 70, 520, 170), OFF=(16, 0),
               SCREEN=(0, 0, 640, 240), FILE_T=(76, 4), OPTS_T=(190, 4))


def main(argv):
    vbxe = "--vbxe" in argv
    keep = "--shot" in argv
    at = VBXE_AT if vbxe else AT
    fails = []

    def check(cond, msg):
        print(f"  {'ok' if cond else 'FAIL'}: {msg}")
        if not cond:
            fails.append(msg)
        return cond

    what = "on a stock 6502" + (" with a VBXE" if vbxe else "")
    print(f"gem4xe-n6: the desktop's menus {what}")
    text = open(MAP).read()
    dtext = open(DMAP).read()
    rsch = open(RSCH).read()

    def sym(n, t=None):
        return int(re.search(rf"^\s+{n} = ([0-9a-f]+)\s*$", t or text, re.M).group(1), 16)

    def rsc(n):
        return int(re.search(rf"^#define {n}\s+(\d+)", rsch, re.M).group(1))
    G = sym("G", dtext)
    DESKMENU, VIEWMENU = rsc("DESKMENU"), rsc("VIEWMENU")
    ABOUITEM, ICONITEM, TEXTITEM = rsc("ABOUITEM"), rsc("ICONITEM"), rsc("TEXTITEM")
    DECPU, DEVIDEO, DEMEM = rsc("DECPU"), rsc("DEVIDEO"), rsc("DEMEM")
    shots = os.path.join(ROOT, "build", "n6v" if vbxe else "n6")
    os.makedirs(shots, exist_ok=True)

    emu = launch(tag="n6v" if vbxe else "n6", memsize="1088K", vbxe=vbxe, rapidus=False,
                 extra_args=["--disk", DISK])
    b = emu.bridge
    ptr = sym("ptr_state")
    seen = sym("ptr_seen")

    def w16(a):
        return b.peek(a) | (b.peek(a + 1) << 8)

    def rom_out():                      # RAM under the ROM reads as RAM
        for _ in range(50):             # only with the ROM out (d6_desk.py)
            if not b.peek(0xD301) & 1:
                return
            b.frames(1)

    def gw(off, n=1):
        rom_out()
        m = bytes(b.memdump(G + off, 2 * n))
        return [m[2 * k] | m[2 * k + 1] << 8 for k in range(n)]

    def far(a, n):
        """n bytes at far address a (src/sys6502/farmem6502.c): far bank
        k's piece p is PORTB bank b6_far_base + (k - 1) * 4 + p, read
        through the debugger by its PORTB value, whatever is mapped."""
        if a < 0x10000:
            rom_out()
            return bytes(b.memdump(a, n))
        base, table = b.peek(sym("b6_far_base")), sym("b6_portb")
        out = bytearray()
        for i in range(n):
            k, off = (a + i) >> 16, (a + i) & 0xFFFF
            pb = b.peek(table + base + (k - 1) * 4 + (off >> 14))
            # Altirra's PP'AAAA: bank by PORTB value; only $ on the first
            out.append(b.ok(f"EVAL db(${pb:02X}'{0x4000 + (off & 0x3FFF):04X})")["value"])
        return bytes(out)

    def cstr(a):
        s = far(a, 17)
        return s[:s.index(0)].decode("latin-1") if 0 in s else repr(s)

    def move(xy):
        # x and y in ONE command: as four POKEs, a VBI between them once
        # saw x's new low byte with its old high one -- 400 ($190) as 144,
        # over View's title, so View dropped where File was looked for
        b.memload(ptr, bytes([xy[0] & 0xFF, xy[0] >> 8, xy[1] & 0xFF, xy[1] >> 8]))
        b.frames(40)
        # ...and the system has TAKEN it: ptr_seen is where the arrow is
        # drawn (src/vdi/vdi.c), copied from ptr_state by the input loop.
        # A busy system took it late, the screen was still for two looks
        # with the arrow on the title, and a drop-down compared with one
        # whose arrow had gone differed by the arrow (91 pixels).
        # ...and WRITTEN AGAIN if it was lost: the mouse's poll adds its
        # counts to ptr_state.x and .y every pass, moved or not
        # (src/vdi/pointer.c, poll_relative), so a write landing inside
        # that add was overwritten by the old value -- x new, y old, the
        # arrow on the title row at the park's x, and every look after
        # it the same (warp suite, 3 runs in 4).  A real mouse never
        # writes ptr_state; only the harness races it.
        # A busy system polls late -- 200 frames once, under warp, with
        # ptr_state right -- so the patience is long and the write again
        # only every 100 frames.
        for k in range(400):
            if (b.peek16(seen), b.peek16(seen + 2)) == (xy[0], xy[1]):
                return
            if k % 20 == 19:
                b.memload(ptr, bytes([xy[0] & 0xFF, xy[0] >> 8, xy[1] & 0xFF, xy[1] >> 8]))
            b.frames(5)
        raise RuntimeError(f"the pointer never reached {xy}: ptr_seen is "
                           f"({b.peek16(seen)}, {b.peek16(seen + 2)})")

    def click():                        # the ST mouse's button: port 2's trigger
        b.joy(1, "centre", True)
        b.frames(6)
        b.joy(1, "centre", False)
        b.frames(6)

    tries = []

    def choose(title, item, done):
        """Into the bar over the title (the drop-down opens on arrival),
        down onto the item, a click; then the pointer off the bar -- until
        `done()` says the desktop acted, polled, never one fixed wait: a
        6502 drawing ANTIC's screen is slow, and how slow moves with every
        build.  Three tries; how many it took is reported."""
        for k in range(1, 4):
            move(title)
            b.frames(40)
            move((item[0], title[1] + 4))
            move(item)
            b.frames(60)
            click()
            for _ in range(30):
                b.frames(20)
                if done():
                    break
            move(at["PARK"])
            b.frames(300)
            if done():
                tries.append(k)
                return True
        tries.append(0)
        return False

    def region(name, tag):
        """The screen's pixels in a rectangle, from a screenshot."""
        from PIL import Image
        path = os.path.join(shots, f"{tag}.png")
        b.screenshot(path)
        x0, y0, x1, y1 = at[name]
        ox, oy = at["OFF"]
        return bytes(Image.open(path).convert("L").crop((x0 + ox, y0 + oy, x1 + ox, y1 + oy)).tobytes())

    def differ(a, c):
        return sum(1 for p, q in zip(a, c) if p != q)
    try:
        b.mount(1, DESK)
        b.frames(500)
        for _ in range(0, 9000, 50):
            b.frames(50)
            if bytes(b.memdump(STATUS, 3)) == b"A6K" or b.peek(STATUS + 4):
                break
        b.poke(STATUS + 12, 2)              # the desktop, at the go
        b.poke(STATUS + 6, 1)
        for _ in range(300):
            b.frames(100)
            if b.peek(STATUS + 12) == ord('R'):
                break
        b.frames(2000)
        if not check(b.peek(STATUS + 12) == ord('R') and b.peek(STATUS + 4) == 0,
                     f"the desktop is up (stage {b.peek(STATUS + 12):#x}, stop {b.peek(STATUS + 4)})"):
            return 1
        hbox = gw(G_HBOX)[0]
        desk = gw(G_DESK, 4)
        if not check(desk == [0, hbox, at["W"], at["H"] - hbox],
                     f"G's layout: g_desk {desk} is the desk under a {hbox}-line bar "
                     f"(0, {hbox}, {at['W']}, {at['H'] - hbox})"):
            return 1
        move(at["PARK"])
        b.frames(200)
        titles0 = region("TITLES", "0-titles")
        middle0 = region("MIDDLE", "0-middle")

        # WHAT A DROP-DOWN COVERS COMES BACK (src/vdi/dev_antic.c,
        # save_rows): File dropped, then View in its place -- File's box
        # put back -- then a click on the empty desk, which closes View
        # and puts its box back.  Every pixel of the screen as it was.
        screen0 = region("SCREEN", "0-screen")
        move(at["FILE_T"])
        b.frames(150)
        dropped = differ(region("SCREEN", "0-file"), screen0)
        move(at["VIEW_T"])
        b.frames(150)
        move(at["PARK"])
        click()
        b.frames(150)
        d = differ(region("SCREEN", "0-closed"), screen0)
        check(dropped > 1000 and d == 0,
              f"a menu dropped ({dropped} pixels) and closed puts back what it covered: "
              f"{d} pixels of the screen differ")

        # EVERY MENU THE SAME BOTH WAYS (src/aes/objc.c, ob_items6): each
        # drop-down drawn by objc_draw (ob_fast6 0) and then by the one
        # ESC_MENU call, and the screens compared whole -- Desk's line,
        # File's disabled items, View's checked one.
        # ...and KEPT (src/aes/menu.c, mk_keep/mk_show): ob_fast6 3 draws
        # it and keeps the picture, and the next drop copies the picture
        # back -- one more in mk_hits, and not one pixel different.
        fast = sym("ob_fast6")
        hits = sym("mk_hits")
        for name in ("DESK_T", "FILE_T", "VIEW_T", "OPTS_T"):
            shotz = []
            gained = []
            for on in (0, 1, 3, 3):
                b.poke(fast, on)
                b.poke(fast + 1, 0)
                h0 = w16(hits)
                move(at[name])
                # POLLED, not one look after a fixed wait: the drop is
                # down once the screen has changed and two looks agree
                # (the VBXE run once looked before the menu had come)
                last = None
                for _ in range(40):
                    b.frames(25)
                    now = region("SCREEN", f"0-{name}-poll")
                    if last is not None and now == last and differ(now, screen0) > 300:
                        break
                    last = now
                move(at["PARK"])        # off it: the menu stays down
                # ...and the screen still before the look: the pointer
                # once stood on the title still after a fixed 50 frames,
                # in a loaded suite (138 pixels, the arrow)
                shot, prev = None, None
                for _ in range(40):
                    b.frames(25)
                    shot = region("SCREEN", f"0-{name}-{on}-{len(shotz)}")
                    if shot == prev:
                        break
                    prev = shot
                shotz.append(shot)
                gained.append(w16(hits) - h0)
                click()
                b.frames(150)
            covered = differ(shotz[0], screen0)
            d = differ(shotz[0], shotz[1])
            check(covered > 300 and d == 0,
                  f"{name[:-2].title()}'s drop-down ({covered} pixels) drawn in one VDI call "
                  f"as objc_draw draws it: {d} pixels differ")
            d2, d3 = differ(shotz[0], shotz[2]), differ(shotz[0], shotz[3])
            # File and View were kept by the save check's drops above, so
            # their first drop at 3 may be put back too
            check(gained[:2] == [0, 0] and gained[3] == 1 and d2 == 0 and d3 == 0,
                  f"...drawn and kept ({d2} differ), then put back from what was kept "
                  f"({d3} differ; pictures put back each time: {gained}, "
                  f"want [0, 0, 0 or 1, 1])")
            if name == "FILE_T":
                file0 = shotz[0]
        b.poke(fast, 3)

        # A PICTURE IS ONLY WHAT THE DROP PAINTS: what lay under the menu
        # when it was kept must not come back with it.  ANTIC's desk (its
        # framebuffer is bank $00's, AN_SCREEN) filled with noise below the
        # bar; each menu drawn over it (ob_fast6 1) and put back over it
        # (3) is the same screen; and the desk as it was after.
        if not vbxe:
            scr, stride = 0x8100, at["W"] // 8
            before = b.memdump(scr, stride * at["H"])
            top = scr + stride * (hbox + 1)
            n = scr + stride * at["H"] - top
            b.memload(top, bytes((k * 113 + (k >> 5) * 29 + 7) & 0xFF for k in range(n)))
            # the pointer saved what was under it before the noise: off and
            # back, so the desk it puts back is part of the noise looked at
            move((at["PARK"][0] + 40, at["PARK"][1]))
            move(at["PARK"])
            b.frames(10)
            noise0 = region("SCREEN", "0-noise")
            for name in ("DESK_T", "FILE_T", "VIEW_T", "OPTS_T"):
                shotz, gained = [], []
                for on in (1, 3):
                    b.poke(fast, on)
                    h0 = w16(hits)
                    move(at[name])
                    last = None
                    for _ in range(40):
                        b.frames(25)
                        now = region("SCREEN", f"0-{name}-npoll")
                        if last is not None and now == last and differ(now, noise0) > 300:
                            break
                        last = now
                    move(at["PARK"])
                    shot, prev = None, None
                    for _ in range(40):         # still, as above
                        b.frames(25)
                        shot = region("SCREEN", f"0-{name}-noise{on}")
                        if shot == prev:
                            break
                        prev = shot
                    shotz.append(shot)
                    gained.append(w16(hits) - h0)
                    click()
                    b.frames(150)
                d = differ(shotz[0], shotz[1])
                check(gained == [0, 1] and d == 0,
                      f"{name[:-2].title()}'s picture over a desk of noise is what drawing "
                      f"it there draws: {d} pixels differ (put back {gained}, want [0, 1])")
            d = differ(region("SCREEN", "0-noise-end"), noise0)
            check(d == 0, f"...and the noise is all back after: {d} pixels differ")
            b.memload(scr, before)
            b.poke(fast, 3)
            b.frames(10)

        # UNDER PRESSURE (src/sys/farmem.c, PURGING): with every menu
        # kept, A6 fills the far heap until far_alloc refuses (src/a6_evt.c,
        # host_fill), so each picture -- purge level 3 -- has had to go,
        # and far_purge_hook must have told the cache (src/aes/menu.c,
        # mn_kept_purged): no block left in mk_at.  With the heap given
        # back, File's next drop is drawn, not put back -- a block freed
        # and still named would be copied from whatever took its place --
        # the same screen as before, and kept again: the drop after is.
        mk_at = sym("mk_at")

        def kept():
            m = bytes(b.memdump(mk_at, 24))
            return [k for k in range(0, 24, 4) if any(m[k:k + 4])]

        def drop_file(tag):
            h0 = w16(hits)
            move(at["FILE_T"])
            last = None
            for _ in range(40):
                b.frames(25)
                now = region("SCREEN", f"0-{tag}-poll")
                if last is not None and now == last and differ(now, screen0) > 300:
                    break
                last = now
            # parked, and the screen still: keeping the picture (four
            # times ANTIC's on the VBXE) changes nothing on it, so the
            # pointer once stood on the title still at a fixed wait
            move(at["PARK"])
            last = None
            for _ in range(40):
                b.frames(25)
                shot = region("SCREEN", f"0-{tag}")
                if shot == last:
                    break
                last = shot
            got = w16(hits) - h0
            click()
            b.frames(150)
            return shot, got

        k0 = kept()
        b.poke(STATUS + 0x3C, ord("F"))
        for _ in range(300):
            b.frames(10)
            if b.peek(STATUS + 0x3C) == ord("f"):
                break
        done = b.peek(STATUS + 0x3C) == ord("f")
        took = b.peek(STATUS + 0x38) | b.peek(STATUS + 0x39) << 8
        purged = b.peek(STATUS + 0x3A)
        k1 = kept()
        check(len(k0) >= 4 and done and took > 40 and purged >= len(k0) and not k1,
              f"the far heap filled ({'done' if done else 'NOT done'}, {took} blocks): "
              f"{len(k0)} kept pictures before, {purged} blocks purged, "
              f"{len(k1)} still named after (want 0)")
        s1, g1 = drop_file("purge1")
        s2, g2 = drop_file("purge2")
        d1, d2 = differ(s1, file0), differ(s2, file0)
        check(g1 == 0 and g2 == 1 and d1 == 0 and d2 == 0 and len(kept()) == 1,
              f"...and File after it drawn again ({d1} pixels differ), kept again, then "
              f"put back ({d2} differ; put back {[g1, g2]}, want [0, 1]; "
              f"{len(kept())} kept, want 1)")

        # Desk > About gem4xe...
        def about_chosen():
            m = gw(G_RMSG, 5)
            return m[0] == MN_SELECTED and m[3] == DESKMENU and m[4] == ABOUITEM
        choose(at["DESK_T"], at["ABOUT"], about_chosen)
        msg = gw(G_RMSG, 5)
        check(msg[0] == MN_SELECTED and msg[3] == DESKMENU and msg[4] == ABOUITEM,
              f"Desk > About: the desktop's message buffer holds MN_SELECTED "
              f"(words {msg}; want {MN_SELECTED}, -, -, {DESKMENU}, {ABOUITEM})")
        d = differ(region("MIDDLE", "1-about"), middle0)
        check(d > 2000, f"...and the About box is drawn over the desk ({d} pixels changed)")
        rom_out()
        info = bytes(b.memdump(G + G_AINFO, 4))
        info = info[0] | info[1] << 8 | info[2] << 16
        got = []
        for o in (DECPU, DEVIDEO, DEMEM):
            sp = far(info + o * OBJ_SIZE + OB_SPEC, 4)
            got.append(cstr(sp[0] | sp[1] << 8 | sp[2] << 16))
        want = ["6502", "VBXE" if vbxe else "ANTIC", "1088K"]
        check(got == want, f"...and says what the machine is: {got} (want {want})")
        b.key_tap("RETURN")
        b.frames(600)
        d = differ(region("MIDDLE", "2-closed"), middle0)
        check(d == 0, f"Return closes it: the desk is as it was ({d} pixels differ)")
        d = differ(region("TITLES", "2-titles"), titles0)
        check(d == 0, f"...and the Desk title is put back, by the desktop ({d} pixels differ)")

        # View > Show as text, then Show as icons
        v0 = gw(G_IVIEW)[0]
        choose(at["VIEW_T"], at["TEXT"], lambda: gw(G_IVIEW)[0] == 1)
        v1 = gw(G_IVIEW)[0]
        d = differ(region("TITLES", "3-titles"), titles0)
        check(v0 == 0 and v1 == 1 and d == 0,
              f"View > Show as text: g_iview {v0} -> {v1} (want 0 -> 1), the title back ({d} pixels differ)")
        choose(at["VIEW_T"], at["ICONS"], lambda: gw(G_IVIEW)[0] == 0)
        v2 = gw(G_IVIEW)[0]
        d = differ(region("TITLES", "4-titles"), titles0)
        check(v2 == 0 and d == 0,
              f"View > Show as icons: g_iview {v1} -> {v2} (want 0), the title back ({d} pixels differ)")

        # Two windows: D1's, then D2's in front of it
        for n, icon in enumerate((at["D1"], at["D2"]) if not vbxe else ()):
            move(icon)
            click()                     # selected, then File > Open
            b.frames(100)
            before = region("MIDDLE", f"5-before{n}")
            choose(at["FILE_T"], at["OPEN"],
                   lambda: differ(region("MIDDLE", "5-poll"), before) > 2000)
        if not vbxe:
            # The back window's title must be READABLE: its text the
            # same pixels as the front one's, but for the drive's digit.
            # Dimmed (DISABLED: every other pixel lost), ANTIC's 6x6 face
            # was noise -- seen first on a real 600XL.
            back, front = region("T_BACK", "5-windows"), region("T_FRONT", "5-windows")
            w = at["T_BACK"][2] - at["T_BACK"][0]
            lo, hi = at["DIGIT"]
            d = sum(1 for i, (p, q) in enumerate(zip(back, front))
                    if p != q and not lo <= i % w < hi)
            ink = sum(1 for p in back if p < 128)
            check(d == 0 and ink > 40,
                  f"two windows: the back one's title is drawn whole, like the front's "
                  f"({d} pixels differ outside the digit, {ink} dark)")

        print(f"  (clicks it took, per choice: {tries})")
        bad, op = w16(sym("gem_bad")), w16(sym("gem_badop"))
        check(bad == 0, f"no call refused (gem_bad {bad}, last opcode {op:#x})")
    finally:
        emu.stop()
        if not keep and not fails:
            for f in os.listdir(shots):
                os.remove(os.path.join(shots, f))
    word = "FAIL" if fails else "PASS"
    print(f"gem4xe-n6: {word} -- the desktop's menus {what}, {len(fails)} problem(s)")
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
