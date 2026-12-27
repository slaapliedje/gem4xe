#!/usr/bin/env python3
"""b6asm.py -- cc6502's generated assembly, read for a call made with an
argument register still holding the compiler's own scratch (docs/6502.md,
step 4e).

Calypsi cc6502 (5.18, and 5.19 still) passes a function's first arguments in _Zp, _Zp+2 ...
and puts the address of a local on the C stack with

        ldx  #_Zp+k          ; where _LoadVspEA leaves the address
        lda  #offset
        jsr  _LoadVspEA
        ...
        lda  zp:_Zp+k        ; spilled to the C stack
        sta  (_Vsp),y

using an argument register as the scratch -- right when that register is
loaded with its argument afterwards, as _Zp+6 is in every ob_sst call but
one.  In src/aes/objc.c's ob_change the arguments are ob_change's own
first two parameters, forwarded in the same registers, and the compiler
took them to be there still: _Zp was the scratch, and ob_sst was called
with the last address spilled as its tree.  It read a junk object and,
whenever the junk's flags said INDIRECT, followed a junk spec into a bank
that does not exist (src/sys6502/farmem6502.c's far_bad stops there now).

So: a call reached while an argument register (_Zp .. _Zp+7) last held a
_LoadVspEA scratch address that went to the C stack, with no store to the
register in between, is reported.

THE SECOND FORM (5.19, GemARC's arc_add -> arc_list(archive, list, max,
&n)): the address goes to the C stack as its high byte twice --

        jsr  _LoadVspEA      ; ldx #_Zp: &n in _Zp, _Zp+1
        ldy  #1
        lda  zp:_Zp+1
        sta  (_Vsp),y
        dey
        sta  (_Vsp),y        ; the low byte never loaded

-- so the callee gets a pointer to nowhere it meant.  Two spills of one
byte of a scratch address with no load between are reported too, at the
call they precede, whatever happens to the register afterwards.  The assembly is the build's own
(--assembly-source, every banked unit: build/b6502/asm/), so `make b6asm`
builds the 6502 programs first.

    python3 tools/bsp6502/b6asm.py [FILE.s ...]   (default: build/b6502/asm)
    python3 tools/bsp6502/b6asm.py --self-test
"""
import glob
import os
import re
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
ARGREGS = 8                     # _Zp .. _Zp+7: the argument registers
HELPERS = ("_LoadVspEA", "_DecVsp", "_IncVsp")

LABEL = re.compile(r"^([A-Za-z_]\w*):")
LDX = re.compile(r"ldx\s+#_Zp(?:\+(\d+))?\s*$")
LDA = re.compile(r"lda\s+zp:_Zp(?:\+(\d+))?\s*$")
SPILL = re.compile(r"sta\s+\(_Vsp\),y\s*$")
STORE = re.compile(r"(?:sta|stx|sty)\s+zp:_Zp(?:\+(\d+))?\s*$")
JSR = re.compile(r"jsr\s+(?:\.sameBank\s+)?(\S+)")   # 5.19: jsr .sameBank f
END = re.compile(r"(?:rts|rti|jmp)\b")
# anything else that changes A: what a spill after it stores is not the
# byte the last lda zp:_Zp+k read
SETS_A = re.compile(r"(?:lda|pla|txa|tya|adc|sbc|and|ora|eor|inc\s+a|dec\s+a|asl\s*a?$|lsr\s*a?$|rol\s*a?$|ror\s*a?$)\b")


def scan_lines(lines, name="?"):
    """[(line, function, callee, [registers])] for every bad call."""
    out = []
    func = None
    scratch = {}                # register -> 'ea' (written) or 'spilled'
    pend = None                 # the ldx #_Zp+k waiting for _LoadVspEA
    last = None                 # the register the last lda zp:_Zp+k read
    fresh = False               # no spill since that lda
    half = set()                # scratch registers spilled as one byte twice
    for i, ln in enumerate(lines):
        s = ln.split(";", 1)[0].strip()
        m = LABEL.match(ln)
        if m and not ln[:1].isspace():
            func, scratch, pend, last, half = m.group(1), {}, None, None, set()
            continue
        m = LDX.match(s)
        if m:
            pend = int(m.group(1) or 0)
            continue
        m = JSR.match(s)
        if m and m.group(1) == "_LoadVspEA" and pend is not None:
            scratch[pend] = "ea"
            continue
        m = LDA.match(s)
        if m:
            last = int(m.group(1) or 0)
            fresh = True
            continue
        if SETS_A.match(s):
            last = None
            continue
        if SPILL.match(s) and last is not None:
            for k in scratch:
                if scratch[k] in ("ea", "spilled") and last in (k, k + 1):
                    if not fresh:
                        half.add(k)         # the same byte stored again
                    scratch[k] = "spilled"
            fresh = False
            continue
        m = STORE.match(s)
        if m:
            k = int(m.group(1) or 0)
            for r in list(scratch):
                if k in (r, r + 1):
                    del scratch[r]
            continue
        m = JSR.match(s)
        if m and m.group(1) not in HELPERS:
            bad = sorted(set(k for k, v in scratch.items() if v == "spilled" and k < ARGREGS)
                         | half)
            if bad:
                out.append((i + 1, func, m.group(1), bad))
            scratch, pend, half = {}, None, set()
            continue
        if END.match(s):
            scratch, pend, half = {}, None, set()
    return out


# -- the self-test: ob_change's call as cc6502 5.18 wrote it, and as the
# workaround makes it --------------------------------------------------------
BAD = """\
ob_change:  ldx     #60
            ldy     #15
            jsr     _AllocStackSave
            lda     zp:_Zp
            sta     zp:_Zp+24
            lda     #-10
            jsr     _DecVsp
            ldx     #_Zp
            lda     #68
            jsr     _LoadVspEA
            ldy     #9
            lda     zp:_Zp+1
            sta     (_Vsp),y
            dey
            lda     zp:_Zp
            sta     (_Vsp),y
            ldx     #_Zp+6
            lda     #28
            jsr     _LoadVspEA
            jsr     ob_sst
            rts
"""
GOOD = BAD.replace("""            jsr     ob_sst
""", """            lda     zp:_Zp+24
            sta     zp:_Zp
            lda     zp:_Zp+25
            sta     zp:_Zp+1
            jsr     ob_sst
""")
# scratch in _Zp+6, then _Zp+6 loaded with its own argument: right
# 5.19 writes a call to a C function `jsr .sameBank f` (its banking
# check, a no-op for scattered banks): the same call, which must be found
BAD519 = BAD.replace("jsr     ob_sst", "jsr     .sameBank ob_sst")
ARG6 = BAD.replace("ldx     #_Zp\n", "ldx     #_Zp+6\n").replace(
    "lda     zp:_Zp+1\n            sta     (_Vsp),y\n            dey\n            lda     zp:_Zp\n",
    "lda     zp:_Zp+7\n            sta     (_Vsp),y\n            dey\n            lda     zp:_Zp+6\n")

# the second form, arc_add's call as 5.19 wrote it: &n spilled as its high
# byte twice, _Zp then loaded with its argument -- still wrong
HALF = """\
arc_add:    ldx     #0
            lda     #-2
            jsr     _DecVsp
            ldx     #_Zp
            lda     #22
            jsr     _LoadVspEA
            ldy     #1
            lda     zp:_Zp+1
            sta     (_Vsp),y
            dey
            sta     (_Vsp),y
            lda     zp:_Zp+34
            sta     zp:_Zp
            lda     zp:_Zp+35
            sta     zp:_Zp+1
            jsr     .sameBank arc_list
            rts
"""
WHOLE = HALF.replace("""            dey
            sta     (_Vsp),y
            lda     zp:_Zp+34""", """            dey
            lda     zp:_Zp
            sta     (_Vsp),y
            lda     zp:_Zp+34""")


def self_test():
    fails = 0
    for name, text, want in (("bad", BAD, [(20, "ob_change", "ob_sst", [0])]),
                             ("bad, as 5.19 writes it", BAD519,
                              [(20, "ob_change", "ob_sst", [0])]),
                             ("reloaded", GOOD, []), ("arg6", ARG6, []),
                             ("half an address", HALF, [(16, "arc_add", "arc_list", [0])]),
                             ("the whole address", WHOLE, [])):
        got = scan_lines(text.splitlines(), name)
        ok = got == want
        print(f"  {'ok' if ok else 'FAIL'}: {name}: {got}")
        fails += not ok
    print(f"b6asm self-test: {'PASS' if not fails else 'FAIL'}")
    return 1 if fails else 0


def main(argv):
    if "--self-test" in argv:
        return self_test()
    # the system's banked units, and every program of several banks'
    # (step 5c-1): each one's build/b6502/NAME/asm, whatever its name
    files = argv[1:] or sorted(f for d in (("asm",), ("*", "asm"))
                               for f in glob.glob(os.path.join(ROOT, "build", "b6502", *d, "*.s"))
                               if not f.endswith(".b.s"))
    if not files:
        print("b6asm: no assembly: build the 6502 programs first")
        return 1
    found = 0
    for f in files:
        for line, func, callee, regs in scan_lines(open(f, errors="replace").read().splitlines(), f):
            regs = ", ".join("_Zp" + (f"+{k}" if k else "") for k in regs)
            print(f"{os.path.relpath(f, ROOT)}:{line}: {func} calls {callee} with {regs} "
                  f"still the compiler's scratch, spilled -- not its argument")
            found += 1
    st = self_test() if found == 0 else 0
    print(f"b6asm: {len(files)} files, {found} call(s) with a scratch argument")
    return 1 if found or st else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
