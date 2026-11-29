#!/usr/bin/env python3
"""The far allocator's 6502 build, on the host (src/sys/farmem.c, speed 9
in docs/6502.md).

On the 6502 the block table is not a far lvalue: each entry is fetched
and stored through far_get and far_put, the table moved by fb_shift four
entries at a time, and none of that is in test_farmem.py's simulator run,
which is the 65C816's build.  Here farmem.c is compiled by the host's cc
as the 6502's (__CALYPSI_TARGET_6502__), over 16 MB of host memory
(tests/host/farmem6_host.c), and random requests -- every kind of
allocation, frees, frees by owner and by sub-pool, owners and tags
changed -- go to it and to tools/farref.py: every answer, and the whole
table after every request, must be the model's.  Broken on purpose, a
move one entry short at the top of a chunk, it differs at the 67th.

    python3 -m unittest tests.host.test_farmem6
"""
import os
import random
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import farref  # noqa: E402

FIRST, LAST = 1, 15                     # the 6502's heap at 1088K
STEPS = 4000


def requests(rnd, h):
    """(line, the model's answer), the model told as it goes."""
    for _ in range(STEPS):
        k = rnd.random()
        if k < 0.40:
            n = rnd.choice([rnd.randint(1, 300), rnd.randint(300, 9000),
                            rnd.randint(9000, 40000)])
            kind = rnd.choice(["alloc", "alloc", "span", "page", "top"])
            if kind == "alloc":
                yield f"alloc {n} 0", h.alloc(n)
            elif kind == "span":
                yield f"span {n} 0", h.alloc_span(n)
            elif kind == "page":
                lim = rnd.choice([0xD500, 0x10000])
                yield f"page {n} {lim}", h.alloc_page(n, lim)
            else:
                yield f"top {n} 0", h.alloc_top(n)
        elif k < 0.45:
            kb = rnd.randint(1, 2)
            yield f"banks {kb} 0", h.alloc_banks(kb)
        elif k < 0.75 and len(h.blocks) > 1:
            a = rnd.choice(h.blocks[1:])[0]
            yield f"free {a} 0", h.free(a)
        elif k < 0.80:
            o = rnd.randint(1, 5)
            h.free_owner(o)
            yield f"fown {o} 0", 0
        elif k < 0.84:
            o, s = rnd.randint(1, 5), rnd.randint(1, 3)
            h.free_sub(o, s)
            yield f"fsub {o} {s}", 0
        else:
            o, t = rnd.randint(0, 5), rnd.randint(0, 3)
            h.owner, h.tag = o, t
            yield f"owner {o} {t}", 0


def table(h):
    """The model's blocks as farmem.c keeps them: owner and purge level in
    the address's word, the tag in the length's."""
    return [((i & 0xFF) << 24 | a | (i >> 16) & 3, ((i >> 8) & 0xFF) << 24 | n)
            for a, n, i in h.blocks]


@unittest.skipUnless(shutil.which("cc"), "no host cc")
class Farmem6502OnTheHost(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.dir = tempfile.mkdtemp(prefix="farmem6-")
        cls.exe = os.path.join(cls.dir, "farmem6_host")
        subprocess.run(["cc", "-std=gnu99", "-w", "-D__CALYPSI_TARGET_6502__",
                        "-I", os.path.join(ROOT, "src"),
                        os.path.join(ROOT, "tests", "host", "farmem6_host.c"),
                        os.path.join(ROOT, "src", "sys", "farmem.c"),
                        "-o", cls.exe], check=True)

    @classmethod
    def tearDownClass(cls):
        shutil.rmtree(cls.dir, ignore_errors=True)

    def run_seed(self, seed):
        rnd = random.Random(seed)
        h = farref.Heap(FIRST, LAST)
        p = subprocess.Popen([self.exe, str(FIRST), str(LAST)], text=True,
                             stdin=subprocess.PIPE, stdout=subprocess.PIPE)
        most = 0
        try:
            for step, (line, want) in enumerate(requests(rnd, h)):
                p.stdin.write(line + "\n")
                p.stdin.flush()
                got = p.stdout.readline().split()
                tab = [tuple(int(x, 16) for x in e.split(":")) for e in got[1:]]
                self.assertEqual(int(got[0]), want or 0, f"seed {seed}, step {step}: {line}")
                self.assertEqual(tab, table(h), f"seed {seed}, step {step}: {line}")
                most = max(most, len(tab))
        finally:
            p.stdin.close()
            p.wait()
        return most

    def test_every_answer_and_table_is_the_models(self):
        most = max(self.run_seed(s) for s in range(1, 6))
        # ...and the table grew past one chunk of fb_shift many times over
        self.assertGreater(most, 4 * 8)


if __name__ == "__main__":
    unittest.main()
