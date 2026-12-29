#!/usr/bin/env python3
"""Job-safe twins of translated guest functions (branch colljob, 2026-11-15): the lifted IR of each function in a SET, rewritten so that
the same body can run on a job worker (a host thread that is not a guest thread) next to the main guest thread. Used by coll_job
(runtime/native/sa2v_colljob.c); meant to be reused by any later job (the object batch).

What the rewrite does (text level, on build/x87sem/lift/boot_X.sa2v.ll.gz, the IR every translated object is built from):
  1. names: sub_X -> PFX_X for X in the set (the twin calls twins), sub_Y -> PFXa_Y for every other callee (an abort stub: the worker
     cannot run it; the job is undone and runs inline at its join);
  2. Remill's escapes __remill_function_call / __remill_jump (only the targets the in-function switch does not know) /
     __remill_async_hyper_call / __remill_missing_block / __remill_error -> sa2v_jt_* abort stubs;
  3. every guest store (__remill_write_memory_N) is preceded by a call sa2v_jt_wst(memory, address, bytes): the job's undo log records the
     old bytes unless the address is in the worker's private block (sa2v_jobtwin.c); the memory pointer is passed so the optimiser keeps
     the call before the store;
  4. the absolute guest words in REMAP (default: the Ninja matrix stack pointer 0x1A557FC and its bounds 0x267053C / 0x2670588) are
     replaced by the worker's private copies (the constant only: these are absolute operands, `[disp32]`);
  5. no preemption point: tools/x87sem/pipeline.sh is run with SA2V_NO_PREEMPT=1 (tools/jobtwin/gen.sh).
Everything else is the lifted code unchanged, so a twin computes exactly what the translated function computes.
Usage: twin.py IN.ll.gz OUT.ll PFX SETFILE REMAP [OVERRIDES]   (REMAP: from=to,... hex; OVERRIDES: X=prefix,...)"""
import gzip, re, sys

src, out, pfx, setf, remap = sys.argv[1:6]
S = set(open(setf).read().split())
# optional 6th argument: callees routed elsewhere, X=prefix,... (e.g. 480c50=cjc: the C job copy of a native handler, tools/jobtwin/ctwin.py;
# 427470=cjn: a native leaf called through its private-pointer check, sa2v_jobtwin.c)
OV = dict(x.split("=") for x in sys.argv[6].split(",") if x) if len(sys.argv) > 6 else {}
t = gzip.open(src, "rt").read() if src.endswith(".gz") else open(src).read()

# 1 is done on the OBJECT (tools/jobtwin/gen.sh, a same-length symbol rename sub_X -> cjt_X / cjc_X / cjn_X / cja_X): the IR keeps the
# sub_X names so that the pipeline's own passes (tools/x87sem/top0_version.py: the empty-x87-stack fast clone) treat the twin exactly as
# they treat the translated function. NAMES (printed below, one per line: from to) is the rename list for the object.
OWN = set(re.findall(r"^define [^@\n]*@sub_([0-9a-f]+)\(", t, re.M))   # the module's own function keeps the twin prefix
def target(x):
    if x in OV and x not in OWN: return OV[x]
    return pfx if x in S else "cja"
names = sorted(set(re.findall(r"@sub_([0-9a-f]+)\b", t)))
open(out + ".names", "w").write("".join("sub_%s %s_%s\n" % (x, target(x), x) for x in names))
for n in ("__remill_function_call", "__remill_jump", "__remill_async_hyper_call", "__remill_missing_block", "__remill_error"):
    t = re.sub(r"@%s\b" % n, "@sa2v_jt%s" % n[len("__remill"):], t)

# 3: a log call before each guest store
SZ = {"8": 1, "16": 2, "32": 4, "64": 8, "f32": 4, "f64": 8, "f80": 10}
W = re.compile(r"^(\s*)(%[-\w.$]+ = )?(?:tail |musttail |notail )?call ptr @__remill_write_memory_(8|16|32|64|f32|f64|f80)\(ptr (?:noundef )?(%[-\w.$]+), i32 (?:noundef )?(%[-\w.$]+|-?\d+),", re.M)
n_w = [0]
def wst(m):
    n_w[0] += 1
    return "%scall void @sa2v_jt_wst(ptr %s, i32 %s, i32 %d)\n%s" % (m.group(1), m.group(4), m.group(5), SZ[m.group(3)], m.group(0))
t = W.sub(wst, t)
left = len(re.findall(r"call ptr @__remill_write_memory_", t)) - n_w[0]
if left: sys.exit("twin.py: %d guest stores not matched in %s" % (left, src))

# 4: the private words (constants in instructions only, not in metadata)
n_r = 0
for pair in remap.split(","):
    a, b = (int(x, 16) for x in pair.split("="))
    pat = re.compile(r"(?<![\w.!#$])%d(?![\w.])" % a)
    lines = t.split("\n")
    for i, l in enumerate(lines):
        if l.startswith("!") or "!dbg" in l and False: continue
        if pat.search(l):
            lines[i] = pat.sub(str(b), l); n_r += 1
    t = "\n".join(lines)
import os
plo = int(os.environ.get("SA2V_JT_PLO", "2980000"), 16); psz = int(os.environ.get("SA2V_JT_PSZ", "10000"), 16)
decls = ("declare void @sa2v_jt_wst_log(ptr, i32, i32)\n"
         "define internal void @sa2v_jt_wst(ptr %m, i32 %a, i32 %n) alwaysinline {\n"   # stores into the private block are not logged
         "  %d = sub i32 %a, " + str(plo) + "\n  %c = icmp ult i32 %d, " + str(psz) + "\n  br i1 %c, label %r, label %l\n"
         "l:\n  call void @sa2v_jt_wst_log(ptr %m, i32 %a, i32 %n)\n  br label %r\nr:\n  ret void\n}\n")
open(out, "w").write(t + "\n" + decls)
print("%s: stores %d, remapped lines %d" % (out, n_w[0], n_r))
