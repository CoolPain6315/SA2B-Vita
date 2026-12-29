#!/usr/bin/env python3
"""PGO match check (2026-12-10, docs/BUILD_REGRESSION_20261210.md).

ov_build.sh compiles with -Wno-coverage-mismatch -Wno-missing-profile, so "pgo warnings: 0" says nothing about whether a
function kept its profile. This recompiles PGO sources with the build's own command line (from <build>/CMakeFiles/sa2v_game.dir/
build.make), the warnings switched ON and the object written to a scratch tree that mirrors the object path (so GCC looks up
the same .gcda), and prints per-file counts of functions whose profile GCC drops (control-flow checksum / counter mismatch) or
only flags (source lines moved).

usage: pgo_match.py BUILD_DIR SCRATCH [--src ROOT] [--jobs N] [FILE_SUBSTR ...]
  BUILD_DIR  e.g. build/ov-pgo1206ic (its build.make gives the commands; nothing in it is written)
  --src ROOT compile the sources from ROOT instead of the worktree (e.g. a `git archive` of another commit; ROOT/build -> worktree build)
"""
import os, re, subprocess, sys, shlex
from concurrent.futures import ThreadPoolExecutor

WT = "/Users/jamal/sa2v-ov26-tick1"
a = sys.argv[1:]
src = None; jobs = 4
if "--src" in a: i = a.index("--src"); src = a[i + 1]; del a[i:i + 2]
if "--jobs" in a: i = a.index("--jobs"); jobs = int(a[i + 1]); del a[i:i + 2]
bdir, scratch, filt = os.path.realpath(a[0]), os.path.realpath(a[1]), a[2:]
fm = open(os.path.join(bdir, "CMakeFiles/sa2v_game.dir/flags.make")).read()
var = {k: v for k, v in re.findall(r"^(C_DEFINES|C_INCLUDES|C_FLAGS) = (.*)$", fm, re.M)}
cmds = []
for l in open(os.path.join(bdir, "CMakeFiles/sa2v_game.dir/build.make")):
    if "-fprofile-use=" not in l or " -c " not in l: continue
    l = l.strip()
    for k, v in var.items(): l = l.replace("$(%s)" % k, v)
    t = shlex.split(l)
    if t[0].endswith("ccache"): t = t[1:]
    f = t[-1]
    if filt and not any(s in f for s in filt): continue
    o = t[t.index("-o") + 1]
    n = []; skip = 0
    for x in t[:-2]:
        if skip: skip -= 1; continue
        if x in ("-MD",): continue
        if x in ("-MT", "-MF", "-o"): skip = 1; continue
        if x in ("-Wno-coverage-mismatch", "-Wno-missing-profile"): continue
        if x.startswith("-fprofile-prefix-path="): x = "-fprofile-prefix-path=" + scratch
        if src and x.startswith("-I") or src and x.startswith("/") and x != t[0] or src and x.startswith("-include"):
            x = x.replace(WT + "/", src + "/")
        n.append(x)
    if src: n = [x.replace(WT + "/", src + "/") if x.startswith(WT) else x for x in n]
    ob = os.path.join(scratch, o)
    cf = f.replace(WT + "/", src + "/") if src else f
    n += os.environ.get("PM_EXTRA", "").split()   # e.g. PM_EXTRA=-DSA2V_NO_D3DW=1: a define the next configure adds
    n += ["-Wcoverage-mismatch", "-Wno-error=coverage-mismatch", "-Wmissing-profile", "-o", o, "-c", cf]   # relative -o, cwd = scratch: GCC mangles it as in the build
    cmds.append((f.replace(WT + "/", ""), ob, n))

def run(c):
    f, ob, n = c
    if src:   # a copy beside the source with #line naming the worktree path: GCC's profile id of a static function hashes the file name
        cf = n[-1]; lf = cf + ".pm.c"
        open(lf, "w").write('#line 1 "%s"\n' % cf.replace(src + "/", WT + "/") + open(cf, errors="surrogateescape").read())
        n = n[:-1] + [lf]
    os.makedirs(os.path.dirname(ob), exist_ok=True)
    r = subprocess.run(n, cwd=scratch, capture_output=True, text=True)
    e = r.stderr
    dropped = []; moved = []; noprof = []; missing = "profile count data file not found" in e
    for line in e.splitlines():
        m = re.search(r"function '([^']+)'", line); fn = m.group(1) if m else "?"
        if "number of counters" in line or "control flow checksum" in line: dropped.append(fn)   # GCC ignores this function's profile
        elif "not found in profile data" in line: noprof.append(fn)   # new function: no counts
        elif "source locations for function" in line: moved.append(fn)   # lines moved: profile still used
    dropped = sorted(set(dropped)); moved = sorted(set(moved)); dropped += ["(new)" + x for x in sorted(set(noprof))]
    return f, r.returncode, missing, sorted(set(dropped)), sorted(set(moved)), e

with ThreadPoolExecutor(jobs) as ex:
    res = list(ex.map(run, cmds))
tot_d = 0
for f, rc, missing, dropped, moved, e in sorted(res):
    tot_d += len(dropped)
    if rc or missing or dropped or moved:
        print("%s rc=%d%s dropped=%d %s moved=%d" % (f, rc, " NO-GCDA" if missing else "", len(dropped), ",".join(dropped[:40]), len(moved)))
        if rc: print("   ", e.strip().splitlines()[-1][:300])
if os.environ.get("PM_RAW"): [print(r[5]) for r in res]
print("files %d, functions with profile dropped %d" % (len(res), tot_d))
