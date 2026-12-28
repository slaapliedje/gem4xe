#!/usr/bin/env python3
"""EDIT's text engine on the host: src/apps/edbuf.c, the code the Atari
runs, through tests/host/ed_host.c.

Three kinds of check, none of which asks edbuf.c to judge itself:

  BY HAND: short files and keys, with the bytes that must come out
  written down here from the rules in edbuf.h -- each kind of line end,
  a CR LF stepped over whole, a lone CR in a CR LF file, a $9B in an ST
  file, ATASCII graphics and inverse video kept.

  UNTOUCHED: every kind of file, loaded and written with no key pressed,
  comes back byte for byte.

  AT RANDOM: thousands of keys on awkward files, against a model in
  Python written from the same rules; the text, the cursor and the line
  count must agree after every run.

    python3 tests/host/test_edit.py
"""
import os
import random
import subprocess
import sys
import tempfile

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
# ED_HOST=build/ed_host6: the same cases through the 6502's far buffer
HOST = os.path.abspath(os.environ.get("ED_HOST", os.path.join(ROOT, "build", "ed_host")))
CAP = 4096

problems = []


def check(ok, what):
    if not ok:
        problems.append(what)
        print(f"  FAIL: {what}")
    return ok


def run(data, keys, cap=CAP, undo=40000):
    with tempfile.TemporaryDirectory(prefix="edit-") as d:
        src, out = os.path.join(d, "in"), os.path.join(d, "out")
        open(src, "wb").write(data)
        # bytes, not str: a str argument goes out as UTF-8, and $9B
        # would arrive as two bytes
        r = subprocess.run([HOST, src, out, str(cap)]
                           + [k.encode("latin-1") for k in keys],
                           capture_output=True, env={**os.environ, "ED_UNDO": str(undo)})
        if r.returncode:
            return None, r.stdout.decode("latin-1").strip()
        st = r.stdout.decode().split()
        info = {st[i]: int(st[i + 1]) for i in range(0, len(st), 2)}
        return open(out, "rb").read(), info


def t(text):
    """A typing key: the bytes as one argument (no NUL in an argv)."""
    return "t:" + text.decode("latin-1")


ATARI, CRLF, LF, CR = 0, 1, 2, 3
EOLS = {ATARI: b"\x9b", CRLF: b"\r\n", LF: b"\n", CR: b"\r"}


# -- the model ----------------------------------------------------------------
def kind_of(data):
    """The first $9B, CR or LF decides; none at all is an Atari file."""
    for i, c in enumerate(data):
        if c == 0x9B:
            return ATARI
        if c == 0x0A:
            return LF
        if c == 0x0D:
            return CRLF if data[i + 1:i + 2] == b"\n" else CR
    return ATARI


class Model:
    """A list of bytes and a cursor, written from edbuf.h's rules."""

    def __init__(self, data):
        self.t = bytearray(data)
        self.kind = kind_of(data)
        self.eol = EOLS[self.kind]
        self.cur = 0
        self.goal = 0
        self.clip = (ATARI, b"")
        self.past, self.future = [], []     # (text before, after, where)
        self.mark = 0                       # how many steps when last saved
        self.dirty = 0

    def eol_at(self, p):
        e = self.eol
        return len(e) if self.t[p:p + len(e)] == e else 0

    def eol_before(self, p):
        e = self.eol
        return len(e) if p >= len(e) and self.t[p - len(e):p] == e else 0

    def lines(self):
        n, p = 0, 0
        while p < len(self.t):
            k = self.eol_at(p)
            n += 1 if k else 0
            p += k or 1
        return n + 1

    @staticmethod
    def lines_in(data, eol):
        return bytes(data).count(eol)

    def bol(self, p):
        while p > 0 and not self.eol_before(p):
            p -= 1
        return p

    def eolpos(self, p):
        while p < len(self.t) and not self.eol_at(p):
            p += 1
        return p

    def width(self, c, col):
        if c == 9 and self.kind != ATARI:
            return 8 - col % 8
        return 1

    def col(self, bol, p):
        c = 0
        for q in range(bol, p):
            c += self.width(self.t[q], c)
        return c

    def atcol(self, bol, goal):
        c, q = 0, bol
        while q < len(self.t) and not self.eol_at(q):
            w = self.width(self.t[q], c)
            if c + w > goal:
                break
            c += w
            q += 1
        return q

    def find(self, p, want, fold):
        def f(c):
            if self.kind == ATARI and c != 0x9B:
                c &= 0x7F
            return c - 32 if 97 <= c <= 122 else c
        text = [f(c) for c in self.t] if fold else list(self.t)
        want = [f(c) for c in want] if fold else list(want)
        for q in range(p, len(text) - len(want) + 1):
            if text[q:q + len(want)] == want:
                return q
        return None

    def key(self, k):
        """One key, and what undo must make of it: a step holds the whole
        text before and after, which edundo.c's journal does not."""
        if k in ("U", "R"):
            a, b = (self.past, self.future) if k == "U" else (self.future, self.past)
            if a:
                st = a.pop()
                b.append(st)
                before, after, i, curs = st
                was, now = (after, before) if k == "U" else (before, after)
                self.t = bytearray(now)
                # after the bytes put back, or where those taken out were
                self.cur = i + max(0, len(now) - len(was))
                if curs:
                    self.cur = curs[k == "R"]
                self.dirty = int(self.mark is None or len(self.past) != self.mark)
            self.goal = self.col(self.bol(self.cur), self.cur)
            return
        if k == "S":
            self.mark = len(self.past)
            self.dirty = 0
            return
        before, p0 = bytes(self.t), self.cur
        curs = None
        if k.startswith("a:"):
            old, new = (x.encode("latin-1") for x in k[2:].split("/"))
            q = before.find(old)
            if q >= 0:
                self.t = bytearray(before.replace(old, new))
                self.cur = len(before[:before.rfind(old)].replace(old, new)) + len(new)
                # rfind can land inside a run bytes.replace split otherwise
                assert len(set(old)) == len(old)
                curs = (q + len(old), self.cur)
            self.goal = self.col(self.bol(self.cur), self.cur)
        else:
            self.edit(k)
        if curs or bytes(self.t) != before:
            if self.mark is not None and self.mark > len(self.past):
                self.mark = None
            self.past.append((before, bytes(self.t), min(p0, self.cur), curs))
            self.future = []
            self.dirty = 1

    def edit(self, k):
        keep = False
        p = self.cur
        if k.startswith("t:"):
            for ch in k[2:].encode("latin-1"):
                self.t[p:p] = bytes([ch])
                p += 1
        elif k == "n":
            self.t[p:p] = self.eol
            p += len(self.eol)
        elif k == "b":
            if p:
                n = self.eol_before(p) or 1
                del self.t[p - n:p]
                p -= n
        elif k == "x":
            if p < len(self.t):
                n = self.eol_at(p) or 1
                del self.t[p:p + n]
        elif k == "l":
            if p:
                p -= self.eol_before(p) or 1
        elif k == "r":
            if p < len(self.t):
                p += self.eol_at(p) or 1
        elif k == "u":
            keep = True
            b = self.bol(p)
            if b:
                p = self.atcol(self.bol(b - len(self.eol)), self.goal)
        elif k == "d":
            keep = True
            q = self.eolpos(p)
            if self.eol_at(q):
                p = self.atcol(q + len(self.eol), self.goal)
        elif k[:2] in ("f:", "F:"):
            q = self.find(p, k[2:].encode("latin-1"), k[0] == "F")
            p = p if q is None else q
        elif k.startswith("L:"):
            starts = [0]
            q = 0
            while q < len(self.t):
                j = self.eol_at(q)
                q += j or 1
                if j:
                    starts.append(q)
            p = starts[min(int(k[2:]), len(starts) - 1)]
        elif k.startswith("z:"):
            del self.t[p:p + int(k[2:])]
        elif k.startswith("c:"):
            self.clip = (self.kind, bytes(self.t[p:p + int(k[2:])]))
        elif k == "v" or k.startswith("p:"):
            if k != "v":
                self.clip = (int(k[2]), k[4:].encode("latin-1"))
            kind, data = self.clip
            data = self.eol.join(data.split(EOLS[kind]))
            self.t[p:p] = data
            p += len(data)
        elif k == "h":
            p = self.bol(p)
        elif k == "e":
            p = self.eolpos(p)
        self.cur = p
        if not keep:
            self.goal = self.col(self.bol(p), p)


# -- by hand ------------------------------------------------------------------
HAND = [
    # (what, file, keys, the bytes that must come out, lines)
    ("type at the start of an Atari file",
     b"ONE\x9bTWO\x9b", [t(b"XY")], b"XYONE\x9bTWO\x9b", 3),
    ("Return in an Atari file puts in $9B",
     b"ONE\x9bTWO\x9b", ["r", "n"], b"O\x9bNE\x9bTWO\x9b", 4),
    ("Return in a CR LF file puts in CR LF",
     b"ONE\r\nTWO\r\n", ["d", "r", "n"], b"ONE\r\nT\r\nWO\r\n", 4),
    ("Return in an LF file puts in LF",
     b"ONE\nTWO\n", ["e", "n"], b"ONE\n\nTWO\n", 4),
    ("Return in a CR file puts in CR",
     b"ONE\rTWO\r", ["e", "n"], b"ONE\r\rTWO\r", 4),
    ("a new, empty file is an Atari one",
     b"", [t(b"HI"), "n", t(b"THERE")], b"HI\x9bTHERE", 2),
    ("right steps over CR LF whole, and Backspace takes both",
     b"AB\r\nCD", ["e", "r", "b"], b"ABCD", 1),
    ("Delete at a line's end joins the lines",
     b"AB\x9bCD\x9b", ["e", "x"], b"ABCD\x9b", 2),
    ("a lone CR in a CR LF file is a character",
     b"X\r\nA\rB\r\nC", ["d", "r", "r", "x"], b"X\r\nA\r\r\nC", 3),
    ("...and deleting what parts it from an LF makes a line end",
     b"X\r\nA\rB\nC\r\n", ["d", "r", "r", "x"], b"X\r\nA\r\nC\r\n", 4),
    ("typing between a lone CR and an LF keeps the count",
     b"X\r\n", ["r", t(b"Q")], b"XQ\r\n", 2),
    ("$9B in an ST file is a character, not a line end",
     b"FIRST\r\nPRICE 5\x9b\r\nNEXT\r\n", ["d", "e", "b"],
     b"FIRST\r\nPRICE 5\r\nNEXT\r\n", 4),
    ("a CR in an Atari file is a character",
     b"ONE\x9bA\rB\x9bC", ["d", "d", t(b"Z")], b"ONE\x9bA\rB\x9bZC", 3),
    ("...the first $9B, CR or LF decides, so a $9B first is Atari",
     b"A\x9bB\r\nC", ["e", "x"], b"AB\r\nC", 1),
    ("ATASCII graphics and inverse video stay as they were",
     bytes([0x11, 0x12, 0x05, 0x9b, 0xC1, 0xE2, 0x7F, 0x60, 0x9b]),
     ["d", "r", "x", t(b"z")],
     bytes([0x11, 0x12, 0x05, 0x9b, 0xC1, 0x7A, 0x7F, 0x60, 0x9b]), 3),
    ("up and down keep the column through a short line",
     b"ABCDEF\x9bX\x9bABCDEF\x9b", ["e", "d", "d", t(b"!")],
     b"ABCDEF\x9bX\x9bABCDEF!\x9b", 4),
    ("a tab is eight columns in an ST file, so down lands under it",
     b"\tA\r\n12345678B\r\n", ["r", "d", t(b"!")],
     b"\tA\r\n12345678!B\r\n", 3),
    ("...and one column in an Atari file, where $7F is the tab",
     b"\tA\x9b12345678B\x9b", ["r", "d", t(b"!")],
     b"\tA\x9b1!2345678B\x9b", 3),
    ("Backspace at the very start and Delete at the end do nothing",
     b"AB", ["b", "e", "x"], b"AB", 1),
    ("find: the next one, and the cursor stays when there is none",
     b"CAT cat\x9bcat\x9b", ["f:cat", "r", "f:cat", t(b"1"), "f:dog", t(b"2")],
     b"CAT cat\x9b12cat\x9b", 3),
    ("...in any case, and in inverse video in an Atari file",
     b"-\x9b\xc3\xe1T\x9b", ["F:cat", t(b"!")], b"-\x9b!\xc3\xe1T\x9b", 3),
    ("...but bit 7 is another character in an ST file",
     b"-\n\xc3AT cat\n", ["F:cat", t(b"!")], b"-\n\xc3AT !cat\n", 3),
    ("...and $1B is not a $9B line end",
     b"A\x9bB\x1b", ["F:\x1b", t(b"!")], b"A\x9bB!\x1b", 2),
    ("find at the very end of the text, and a false start before it",
     b"aaab", ["f:aab", t(b"!")], b"a!aab", 1),
    ("go to line, and past the last one goes to the last",
     b"A\r\nB\r\nC", ["L:1", t(b"1"), "L:9", t(b"9")], b"A\r\n1B\r\n9C", 3),
    ("copy and paste within a file",
     b"AB\x9bCD\x9b", ["c:3", "L:2", "v", t(b"!")], b"AB\x9bCD\x9bAB\x9b!", 4),
    ("ST lines pasted into an Atari file end in $9B, a lone CR kept",
     b"X\x9b", ["p:1:A\r\nB\rC\r\n"], b"A\x9bB\rC\x9bX\x9b", 4),
    ("Atari lines pasted into an ST file end in CR LF",
     b"X\r\n", ["r", "p:0:A\x9bB\x9b"], b"XA\r\nB\r\n\r\n", 4),
    ("undo takes back what was typed, then the delete before it",
     b"ABC\x9b", ["x", t(b"xyz"), "U", "U"], b"ABC\x9b", 2),
    ("redo does them again, and a new change ends redoing",
     b"ABC\x9b", ["x", t(b"xyz"), "U", "U", "R", t(b"!"), "R"], b"!BC\x9b", 2),
    ("Replace all is one step",
     b"a-a-a\x9b", ["a:a/xyz", "U", t(b"!")], b"a!-a-a\x9b", 2),
    ("a CR LF taken out comes back whole",
     b"A\r\nB", ["e", "x", "U"], b"A\r\nB", 2),
]


def by_hand():
    for what, data, keys, want, lines in HAND:
        got, info = run(data, keys)
        if not check(got is not None, f"{what}: ed_host failed ({info})"):
            continue
        check(got == want, f"{what}: {got!r}, wanted {want!r}")
        check(info["lines"] == lines,
              f"{what}: {info['lines']} lines, wanted {lines}")


# -- untouched ----------------------------------------------------------------
def untouched():
    rnd = random.Random(14)
    files = [b"", b"\x9b", b"\r\n", b"\r", b"\n", b"\r\r\n\n\r",
             bytes(range(256)), bytes(range(256)) * 15,
             bytes(rnd.randrange(256) for _ in range(4000)),
             b"no line end at all"]
    for i, data in enumerate(files):
        got, info = run(data, ["d", "d", "e", "l", "u", "h", "r"])
        check(got == data, f"untouched file {i} ({len(data)} bytes) came back "
              f"{'as it was' if got == data else 'changed'}")
        if got is not None:
            check(info["lines"] == Model(data).lines(),
                  f"untouched file {i}: {info['lines']} lines, the model "
                  f"counts {Model(data).lines()}")
    got, info = run(b"x" * 100, [], cap=99)
    check(got is None and info == "too big",
          f"a file bigger than the buffer is refused: {info!r}")
    got, info = run(b"x" * 98, [t(b"ab"), t(b"c")], cap=99)
    check(got == b"a" + b"x" * 98, f"a full buffer takes no more: {len(got or b'')} bytes")
    # pasted lines that grow: 30 of them, 60 bytes, are 90 in a CR LF file
    clip = "p:0:" + "a\x9b" * 30
    for cap, fits in ((94, True), (93, False)):
        got, info = run(b"X\r\nY", [clip], cap=cap)
        want = b"a\r\n" * 30 + b"X\r\nY" if fits else b"X\r\nY"
        check(got == want, f"30 lines pasted with {cap - 4} bytes of room: "
              f"{len(got or b'')} bytes, wanted {len(want)}")
    # A buffer all but full: the gap is 4 bytes, and putting it at the start
    # moves 1,996 bytes up by 4 and back -- an overlapping move longer than
    # the 6502's 256-byte page, which must go from the back going up and
    # from the front coming down (edbuf.c, move).
    data = bytes(0x10 + (i * 7 + i // 256) % 0x70 for i in range(1996))    # no $9B, CR, LF
    want = b"A" + data[1:] + b"Z"      # no line ends: g:N is plain (the model has no g)
    got, info = run(data, ["g:0", t(b"A"), "g:1997", t(b"Z"), "g:1", "x"], cap=2000)
    check(got == want, f"a full buffer, the gap moved across it and back: "
          f"{'right' if got == want else f'{len(got or b"")} bytes, not as typed'}")


# -- at random ----------------------------------------------------------------
KEYS = ["l", "r", "u", "d", "h", "e", "b", "x", "n"]
ALPHABET = [b"a", b"\r", b"\n", b"\x9b", b"\t", b"\xc1", b"\x7f"]


UNDO = [
    # (what, file, keys, the bytes, changed since saved)
    ("typing on is one step", b"X", [t(b"a"), "T:b", "T:c", "U"], b"X", 0),
    ("...but not across a save", b"X", [t(b"a"), "S", "T:b", "U"], b"aX", 0),
    ("undo past a save: the text is not the file's", b"X", [t(b"a"), "S", "U"], b"X", 1),
    ("...redo, and it is", b"X", [t(b"a"), "S", "U", "R"], b"aX", 0),
    ("...another change as long in its place, and it is not",
     b"X", [t(b"a"), "S", "U", t(b"b"), "U", "R"], b"bX", 1),
    ("two places in one step", b"abc", ["r", "r", "w", "U"], b"abc", 0),
    ("...and done again", b"abc", ["r", "r", "w", "U", "R"], b"<ab>c", 1),
]


def undo_hand():
    for what, data, keys, want, dirty in UNDO:
        got, info = run(data, keys)
        check(got == want and info["dirty"] == dirty,
              f"{what}: {got!r}, changed {info['dirty']}; wanted {want!r}, {dirty}")
    # a small journal that has dropped steps still knows the saved text
    keys = [t(b"abcdef")] * 12
    for n, dirty in ((0, 0), (1, 1)):
        got, info = run(b"X", keys + ["S", t(b"z"), "U"] + ["U"] * n, undo=100)
        check(info["dirty"] == dirty, f"saved, with old steps dropped: {n} back, "
              f"changed {info['dirty']}, wanted {dirty}")


def undo_small():
    """A journal too small for it all.  How far back it goes is its own
    affair; but every undo must land on a text that was, in order, and
    redo must come back up the same way to the last one."""
    rnd = random.Random(26)
    most = 0
    for run_no in range(40):
        data = b"ONEe\neTWOe\n"
        m, keys = Model(data), []
        for _ in range(60):
            keys.append(rnd.choice(["n", "b", "x", "l", "r", "u", "d", "z:9", "v", "c:20",
                                    "a:e/EE", "a:e/EE", "t:" + "abcdefgh"[:rnd.randrange(1, 9)], "p:2:some\nlines\n"]))
            m.key(keys[-1])
        steps = [bytes(data)] + [st[1] for st in m.past]
        cap, at = rnd.choice((60, 100, 300)), len(steps) - 1
        for n in range(1, len(steps) + 2):
            got, _ = run(data, keys + ["U"] * n, undo=cap)
            if at and got == steps[at - 1]:
                at -= 1
            elif not check(got == steps[at], f"small journal {run_no} ({cap}): undo {n} "
                           f"gave {got!r}, not a text there was"):
                return
            else:
                break
        most = max(most, len(steps) - 1 - at)
        got, info = run(data, keys + ["U"] * 99 + ["R"] * 99, undo=cap)
        check(got == steps[-1], f"small journal {run_no} ({cap}): redone to the end: {got!r}")
    check(most >= 5, f"a small journal still takes back several steps ({most})")
    # a step bigger than the journal: not undone, and nothing before it
    got, _ = run(b"X", [t(b"ab"), t(b"c" * 200), "U"], undo=100)
    check(got == b"ab" + b"c" * 200 + b"X", f"a step that did not fit is left alone: {got[:20]!r}")
    got, _ = run(b"X", [t(b"c" * 200), t(b"d"), "U", "U"], undo=100)
    check(got == b"c" * 200 + b"X", f"...and one after it is undone: {got[-20:]!r}")


def block_key(rnd):
    """Find, go to line, cut, copy or paste.  Copies are cut to 40 bytes
    and few enough to paste that a run stays inside CAP."""
    k = rnd.randrange(7)
    if k == 6:
        return "a:" + rnd.choice(["a", "B", "aB"]) + "/" + rnd.choice(["", "x", "aa", "xyz"])
    if k == 0:
        return rnd.choice("fF") + ":" + "".join(
            rnd.choice("aA\xc1\t\x7f") for _ in range(rnd.randrange(1, 4)))
    if k == 1:
        return f"L:{rnd.randrange(10)}"
    if k == 2:
        return f"z:{rnd.randrange(12)}"
    if k == 3:
        return f"c:{rnd.randrange(40)}"
    if k == 4:
        kind = rnd.randrange(4)
        return f"p:{kind}:" + "".join(rnd.choice("aB\r\n\x9b") for _ in range(rnd.randrange(90)))
    return "v"


def at_random():
    rnd = random.Random(1987)
    runs = 0
    for kind in (ATARI, CRLF, LF, CR):
        for _ in range(60):
            e = EOLS[kind]
            lines = []
            for _ in range(rnd.randrange(1, 8)):
                lines.append(b"".join(rnd.choice(ALPHABET[:1] * 6 + ALPHABET)
                                      for _ in range(rnd.randrange(0, 12))))
            data = e + e.join(lines)        # starts with the end: kind is known
            if kind_of(data) != kind:
                continue
            keys = []
            for _ in range(rnd.randrange(1, 60)):
                r = rnd.random()
                if r < 0.15:
                    keys.append(rnd.choice("UUURRS"))
                elif r < 0.3:
                    keys.append(block_key(rnd))
                elif r < 0.5:
                    keys.append("t:" + rnd.choice(ALPHABET).decode("latin-1"))
                else:
                    keys.append(rnd.choice(KEYS))
            m = Model(data)
            for k in keys:
                m.key(k)
            got, info = run(data, keys)
            runs += 1
            if not check(got == bytes(m.t), f"random run {runs} ({kind}): "
                         f"{got!r} vs the model's {bytes(m.t)!r}, keys {keys}"):
                continue
            check(info["cur"] == m.cur, f"random run {runs}: cursor "
                  f"{info['cur']}, the model's {m.cur}, keys {keys}")
            line = m.t[:m.cur]
            check(info["dirty"] == m.dirty, f"random run {runs}: changed since "
                  f"saved: {info['dirty']}, the model's {m.dirty}, keys {keys}")
            check(info["line"] == Model.lines_in(line, m.eol), f"random run "
                  f"{runs}: on line {info['line']}, keys {keys}")
            check(info["lines"] == m.lines(), f"random run {runs}: "
                  f"{info['lines']} lines, the model counts {m.lines()}")
    return runs


def main():
    print(f"edit-host: EDIT's text engine ({os.path.basename(HOST)})")
    by_hand()
    untouched()
    undo_hand()
    undo_small()
    n = at_random()
    print(f"edit-host: {'FAIL' if problems else 'PASS'} -- {len(HAND)} cases by "
          f"hand, untouched files, {n} random runs; {len(problems)} problem(s)")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
