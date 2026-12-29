#!/usr/bin/env python3
"""sse_trig_gen.py OUT.h: C bodies of the MSVC runtime's SSE2 acos / asin cores (0x86CB2E / 0x86C15E, main range only)
for runtime/native/sa2v_trignat.c (traffic-camera helper 2026-10-29). Each instruction becomes one C statement on
128-bit register images (lo/hi uint64), in the guest's order, so the double arithmetic is the same IEEE operations
the translated code makes (scalar ops keep the upper half, as SSE2 does). The listing is disassembled from the game
executable (read only). The first `jae` (the range test) leaves the body with 0 (the caller then runs the translated
code); the body ends at the result store `movlpd [esp+4], xmm0`."""
import re, subprocess, sys

EXE = "game-files/steam/sonic2app.exe.unpacked.exe"
FUNCS = {"acos": (0x86CB2E, 0x86CC56), "asin": (0x86C15E, 0x86C27E)}


def listing(a, b):
    out = subprocess.run(["objdump", "-d", "--x86-asm-syntax=intel", "--no-show-raw-insn",
                          "--start-address=0x%x" % a, "--stop-address=0x%x" % b, EXE],
                         capture_output=True, text=True, check=True).stdout.splitlines()
    ins = []
    for l in out:
        m = re.match(r"\s*([0-9a-f]+):\s+(\S+)\s*(.*)$", l)
        if not m:
            continue
        ops = re.sub(r"\s*#.*$", "", re.sub(r"<[^>]*>", "", m.group(3))).strip()
        ins.append((int(m.group(1), 16), m.group(2), [o.strip() for o in ops.split(",")] if ops else []))
    return ins


def mem(op):
    m = re.match(r"(qword|xmmword) ptr \[(.*)\]$", op)
    assert m, op
    e = m.group(2).replace(" ", "")
    m2 = re.match(r"^(?:(\d)\*(e[a-z]{2})\+)?0x([0-9a-f]+)$", e)
    assert m2, e
    if m2.group(1):
        return "(uint32_t)(%s * %su + 0x%sU)" % (m2.group(2), m2.group(1), m2.group(3))
    return "0x%sU" % m2.group(3)


def X(r):
    assert re.match(r"^xmm[0-7]$", r), r
    return "x%s" % r[3]


def gen(name, a, b):
    L = ["static inline __attribute__((always_inline)) int sse_%s_core(u8 *g, xr x0, xr out[8], uint32_t *peax, uint32_t *pecx, uint32_t *pedx, double *res) {" % name,
         "    xr x1 = {0, 0}, x2 = {0, 0}, x3 = {0, 0}, x4 = {0, 0}, x5 = {0, 0}, x6 = {0, 0}, x7 = {0, 0};",
         "    uint32_t eax = *peax, ecx = *pecx, edx = *pedx; int below = 0;",
         "    x1 = out[1]; x2 = out[2]; x3 = out[3]; x4 = out[4]; x5 = out[5]; x6 = out[6]; x7 = out[7];"]
    for va, mn, ops in listing(a, b):
        c = None
        if mn == "movlpd" and ops[0].startswith("xmm"):
            c = "%s.l = rq(g + %s);" % (X(ops[0]), mem(ops[1]))
        elif mn == "movlpd" and ops[1] == "xmm0" and ops[0] == "qword ptr [esp + 0x4]":
            L.append("    /* %x movlpd [esp+4], xmm0: the result */" % va)
            L.append("    *res = dq(x0.l); goto done;")
            break
        elif mn == "movapd":
            c = "%s.l = rq(g + %s); %s.h = rq(g + %s + 8u);" % (X(ops[0]), mem(ops[1]), X(ops[0]), mem(ops[1]))
        elif mn == "movsd":
            c = "%s.l = %s.l;" % (X(ops[0]), X(ops[1]))
        elif mn in ("xorpd", "andpd", "orpd"):
            o = {"xorpd": "^", "andpd": "&", "orpd": "|"}[mn]
            c = "%s.l %s= %s.l; %s.h %s= %s.h;" % (X(ops[0]), o, X(ops[1]), X(ops[0]), o, X(ops[1]))
        elif mn in ("psrlq", "psllq"):
            n = int(ops[1], 0); o = ">>" if mn == "psrlq" else "<<"
            c = ("%s.l = 0; %s.h = 0;" % (X(ops[0]), X(ops[0])) if n > 63 else
                 "%s.l %s= %d; %s.h %s= %d;" % (X(ops[0]), o, n, X(ops[0]), o, n))
        elif mn == "movd" and ops[0].startswith("e"):
            c = "%s = (uint32_t)%s.l;" % (ops[0], X(ops[1]))
        elif mn == "pinsrw":
            k = int(ops[2], 0); half = "l" if k < 4 else "h"; sh = 16 * (k % 4)
            c = "%s.%s = (%s.%s & ~(UINT64_C(0xFFFF) << %d)) | ((uint64_t)(%s & 0xFFFFu) << %d);" % (X(ops[0]), half, X(ops[0]), half, sh, ops[1], sh)
        elif mn == "pshufd":
            c = "%s = pshufd(%s, 0x%x);" % (X(ops[0]), X(ops[1]), int(ops[2], 0))
        elif mn in ("mulsd", "addsd", "subsd", "divsd"):
            o = {"mulsd": "*", "addsd": "+", "subsd": "-", "divsd": "/"}[mn]
            src = "dq(%s.l)" % X(ops[1]) if ops[1].startswith("xmm") else "dq(rq(g + %s))" % mem(ops[1])
            c = "%s.l = qd(dq(%s.l) %s %s);" % (X(ops[0]), X(ops[0]), o, src)
        elif mn == "sqrtsd":
            c = "%s.l = qd(__builtin_sqrt(dq(%s.l)));" % (X(ops[0]), X(ops[1]))
        elif mn == "subpd":
            m0 = mem(ops[1])
            c = "%s.l = qd(dq(%s.l) - dq(rq(g + %s))); %s.h = qd(dq(%s.h) - dq(rq(g + %s + 8u)));" % (X(ops[0]), X(ops[0]), m0, X(ops[0]), X(ops[0]), m0)
        elif mn == "mov" and ops[0].startswith("e"):
            c = "%s = %su;" % (ops[0], ops[1])
        elif mn == "and" and ops[0].startswith("e"):
            c = "%s &= %s;" % (ops[0], ops[1] if ops[1].startswith("e") else "(uint32_t)%s" % ops[1])
        elif mn == "sub" and ops[0].startswith("e") and ops[0] != "esp":
            c = "%s -= %su;" % (ops[0], ops[1])
        elif mn == "cmp" and ops[0] == "eax":
            c = "below = eax < %su;" % ops[1]
        elif mn == "jae":
            c = "if (!below) return 0;   /* the other ranges: translated */"
        elif mn == "sub" and ops[0] == "esp":
            c = "/* sub esp, 10h */"
        else:
            sys.exit("unhandled %x %s %s" % (va, mn, ops))
        L.append("    %s   /* %x %s %s */" % (c, va, mn, ", ".join(ops)))
    L += ["done:",
          "    out[0] = x0; out[1] = x1; out[2] = x2; out[3] = x3; out[4] = x4; out[5] = x5; out[6] = x6; out[7] = x7;",
          "    *peax = eax; *pecx = ecx; *pedx = edx;",
          "    return 1;", "}"]
    return "\n".join(L)


hdr = ['/* generated by tools/x87sem/difftest/sse_trig_gen.py: do not edit (SSE2 acos/asin cores, sa2v_trignat.c) */',
       '#ifndef SA2V_TRIGNAT_SSE_H', '#define SA2V_TRIGNAT_SSE_H']
for n, (a, b) in FUNCS.items():
    hdr.append(gen(n, a, b))
hdr.append("#endif")
open(sys.argv[1], "w").write("\n".join(hdr) + "\n")
print("wrote", sys.argv[1])
