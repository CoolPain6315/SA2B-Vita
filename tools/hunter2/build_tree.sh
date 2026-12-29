#!/bin/bash
# hunt2 (2026-10-31): copy of tools/hunter/build_tree.sh with (a) HUT2=1: the h2t_ verify copies of tools/hunter2/callees.sh
# (___remill_jump -> ___remill_h2jp as well), (b) a root that a native defines (0x728D70 under sa2v_hunt2.c) is still timed:
# the native object's sub_ROOT is renamed osp_ROOT (a patched copy in $O/nat) and wrapped as root 0; the tree below it is
# seeded from the root's lifted object. Original header:
# hunt (2026-10-31): the rc29 dlobj build_tree (dw + cg verify copies) with the hunter root 0x728D70, output build/hm.
# chunkglue copy (2026-10-30) of tools/drawwrap/build_tree.sh: the verify copies cgt_X of the chunkglue set (host lifted objects
# with same-length symbol renames: sub_X -> cgt_X inside the set, cgc_X outside, ___remill_function_call -> ___remill_function_cgic,
# ___remill_jump -> ___remill_cgjp; tools/chunkglue/callees.sh lists them) in place of the drawwrap ones (sa2v_drawwrap.c links
# its dwt_X copies: built here too). Original header:
# hunter helper (2026-10-30): HOST-ONLY call-tree probe of the hunting-stage hot roots (0x728D70 hunter main, display
# callbacks 0x72EF20 / 0x730970, or ROOTS=...). Copy of tools/profile/build_mods.sh (rc22) with paths to the main repo's
# read-only build/x87sem (symlink build/x87sem_main) and build/link-all-host (symlink build/lah), plus:
#   every translated function reachable from ROOTS by direct calls (depth DEPTH, default 8; natives the runtime defines and
#   the mod wraps skipped) is linked renamed osp_X with a generated sub_X that times it (rdtsc) while a root is on the stack:
#   tools/hunter/tree_probe.c (+ HM_DELTA x87 deltas) keeps a per-thread stack, so self = inclusive - timed children. Output TREE lines at exit.
# Output: build/hm/prof_glue (this worktree). Nothing outside this worktree is written.
set -e
cd "$(dirname "$0")/../.."
R="/Users/jamal/Sonic Adventure 2 PS Vita"
X8=build/x87sem_main; L=build/lah; O=${DL_O:-build/hm}; G=tools/x87sem/glue; mkdir -p $O/rt22 $O/split
ROOTS=${ROOTS:-"728d70"}; DEPTH=${DEPTH:-8}
WRAPS="bst:434160 bst:4436a0 bst:426760 ${EXTRA_WRAPS:-}"   # (2026-11-19, ng-hunt2: the dljob / part_job recipe: bootstage only, stubs, tsx_ copies from host_tsx.sh)
# (2026-11-19, ng-hunt2) the mainline runtime also needs the tsx_ copies of tools/x87sem/glue/host_tsx.sh: those are linked from $O/tsx and dropped from WRAPS
HT=$(bash tools/x87sem/glue/host_tsx.sh $O/tsx | grep -v -E "/(dwt|cgt)_" || true)
W2=""; for w in $WRAPS; do case $w in tsx:*) [ -f $O/tsx/tsx_${w#tsx:}.o ] && continue ;; esac; W2="$W2 $w"; done; WRAPS=$W2
python3 -I - $O $X8 $WRAPS <<'PY'
import sys, os
o, x8 = sys.argv[1], sys.argv[2]
for w in sys.argv[3:]:
    p, va = w.split(":")
    d = open("%s/lift/boot_%s.sa2v.host.o" % (x8, va), "rb").read()
    a, b = b"\0_sub_%s\0" % va.encode(), b"\0_%s_%s\0" % (p.encode(), va.encode())
    assert d.count(a) == 1, (va, d.count(a))
    open("%s/%s_%s.o" % (o, p, va), "wb").write(d.replace(a, b))
PY
for K in dw cg ${HUT:+hu} ${HUT2:+h2}; do   # (hunt: HUT=1 adds the hut_ verify copies of tools/hunter/callees.sh)
  case $K in dw) C=tools/drawwrap/callees.sh; CS=set ;; cg) C=tools/chunkglue/callees.sh; CS=copies ;; hu) C=tools/hunter/callees.sh; CS=set ;; h2) C=tools/hunter2/callees.sh; CS=set ;; esac
  python3 -I - $O $X8 "$(bash $C $CS)" "$(bash $C ext)" $K <<'PY2'
import sys
o, x8, SET, EXT, K = sys.argv[1], sys.argv[2], sys.argv[3].split(), sys.argv[4].split(), sys.argv[5]
for va in SET:
    d = open("%s/lift/boot_%s.sa2v.host.o" % (x8, va), "rb").read()
    ren = [(b"_sub_" + y.encode(), ("_%st_" % K).encode() + y.encode()) for y in SET] + [(b"_sub_" + y.encode(), ("_%sc_" % K).encode() + y.encode()) for y in EXT]
    ren.append((b"___remill_function_call", ("___remill_function_%sic" % K).encode()))
    if K == "cg": ren.append((b"___remill_jump", b"___remill_cgjp"))
    if K == "h2": ren.append((b"___remill_jump", b"___remill_h2jp"))
    if K in ("hu", "h2"): ren.append((b"_sa2v_preempt_flag", ("_%s_nopreempt_flag" % K).encode()))   # (hunt: phase 2 never yields, as sa2v_hunt.c says)
    for a, b in ren:
        assert len(a) == len(b)
        d = d.replace(b"\0" + a + b"\0", b"\0" + b + b"\0")
    assert b"\0_sub_%s\0" % va.encode() not in d, va
    open("%s/%st_%s.o" % (o, K, va), "wb").write(d)
PY2
done
DWO=""; for va in $(bash tools/drawwrap/callees.sh set); do DWO="$DWO $O/dwt_$va.o"; done
for va in $(bash tools/chunkglue/callees.sh copies); do DWO="$DWO $O/cgt_$va.o"; done
[ -n "$HUT" ] && for va in $(bash tools/hunter/callees.sh set); do DWO="$DWO $O/hut_$va.o"; done
[ -n "$HUT2" ] && for va in $(bash tools/hunter2/callees.sh set); do DWO="$DWO $O/h2t_$va.o"; done
INC=$(find runtime -type d -not -path '*/build*' -not -path '*/tests*' | sed 's/^/-I/' | tr '\n' ' ')
FLAGS="-O1 -w -include $X8/offsets_host.h -I$X8 -I$G $INC"
RT_SRCS=$(python3 -I - <<'PY'
import re
mk = open("runtime/Makefile").read().replace("\\\n", " ")
out = []
for var in ("SRCS", "HOSTP", "NATIVE"):
    for m in re.finditer(r"^" + var + r"\s*[:+]=\s*(.*)$", mk, flags=re.M):
        out += ["runtime/" + f for f in m.group(1).split("#")[0].split() if f.endswith(".c")]
print(" ".join(out))
PY
)

STATIC="$G/sa2v_glue.c research/OpenSA2/tools/s8/f80_shims_double.c tools/x87sem/runtime/sa2v_x87_rt.c tools/x87sem/difftest/rt_mem.c tools/x87sem/runtime/sa2v_f80_soft.c"
NEWH=$(ls -t $(find runtime $G tools/x87sem/runtime -name '*.h' -not -path '*/tests/*') | head -1)
for S in $RT_SRCS $STATIC; do B=$O/rt22/$(echo $S | tr '/' '_').o; [ -f $B ] && [ $B -nt $S ] && [ $B -nt "$NEWH" ] || echo "$S $B"; done | \
  xargs -P${HJ:-2} -n2 sh -c 'clang '"$FLAGS"' -fno-omit-frame-pointer -c -o "$1" "$0"'
RTO=""; for S in $RT_SRCS $STATIC; do RTO="$RTO $O/rt22/$(echo $S | tr '/' '_').o"; done
MODS="sa2v_bootstage"
for m in $MODS; do [ $O/$m.o -nt runtime/native/$m.c ] || echo "runtime/native/$m.c $O/$m.o"; done | xargs -P${HJ:-2} -n2 sh -c 'clang '"$FLAGS"' -Wall -Wno-unused-function -c -o "$1" "$0"'
clang $FLAGS -DPROF_BOOTSTAGE_PAD -c -o $O/prof_glue.o tools/profile/prof_glue.c
clang $FLAGS -c -o $O/stubs.o tools/partjob/stubs.c; clang $FLAGS -c -o $O/stubs2.o tools/hunter2/stubs2.c; clang $FLAGS -c -o $O/wssky_stub.o tools/profile/host_wssky_stub.c
clang -O1 -w -c -o $O/sa2v_prof.o tools/profile/sa2v_prof.c
WO=""; for w in $WRAPS; do WO="$WO $O/${w%%:*}_${w##*:}.o"; done
MO=""; for m in $MODS; do MO="$MO $O/$m.o"; done
EX=""; for e in ${EXTRA_SRC:-}; do clang $FLAGS -O2 -Wall -Wno-unused-function -c -o $O/$(basename $e .c).o $e; EX="$EX $O/$(basename $e .c).o"; done
nm -g $RTO $MO $EX 2>/dev/null | awk '$2 == "T" && $3 ~ /^_sub_/ {print substr($3, 6)}' | sort -u > $O/defined.txt
mkdir -p $O/nat
python3 -I - $O $X8 "$ROOTS" "$WRAPS" $DEPTH "${NATWRAP:-1}" $RTO $MO $EX <<'PY'
import os, subprocess, sys
o, x8, roots, wraps, depth, natwrap = sys.argv[1], sys.argv[2], sys.argv[3].split(), sys.argv[4].split(), int(sys.argv[5]), int(sys.argv[6])
objs = sys.argv[7:]
skip = {w.split(":")[1] for w in wraps} | set(open(o + "/defined.txt").read().split())
lift = lambda va: "%s/lift/boot_%s.sa2v.host.o" % (x8, va)
order, seen, front = [], set(), list(roots) + os.environ.get("EXTRA_FN", "").split()
# (hunt2) roots a native defines: timed through its object (renamed osp_ROOT below), the tree seeded from the lifted root
natroots = [r for r in roots if r in skip and r in set(open(o + "/defined.txt").read().split())]
for r in natroots:
    for l in subprocess.run(["nm", lift(r)], capture_output=True, text=True).stdout.splitlines():
        f = l.split()
        if len(f) == 2 and f[0] == "U" and f[1].startswith("_sub_"): front.append(f[1][5:])
for lvl in range(depth + 1):
    nxt = []
    for va in front:
        if va in seen or va in skip or not os.path.exists(lift(va)): continue
        seen.add(va); order.append(va)
        for l in subprocess.run(["nm", lift(va)], capture_output=True, text=True).stdout.splitlines():
            f = l.split()
            if len(f) == 2 and f[0] == "U" and f[1].startswith("_sub_"): nxt.append(f[1][5:])
    front = nxt
for va in order:
    d = open(lift(va), "rb").read()
    a, b = b"\0_sub_%s\0" % va.encode(), b"\0_osp_%s\0" % va.encode()
    assert d.count(a) == 1, (va, d.count(a))
    p = "%s/split/osp_%s.o" % (o, va)
    if not os.path.exists(p) or open(p, "rb").read() != d.replace(a, b): open(p, "wb").write(d.replace(a, b))
# NATWRAP=1: every native sub_X the runtime / mod objects define is wrapped too (patched object copies in $O/nat, the
# link uses them in place of the originals: $O/nat/subst.txt); calls inside one native file stay direct (not timed)
nat, subst = [], []
for r in natroots:   # (hunt2) the native root's object, sub_ROOT -> osp_ROOT
    for ob in objs:
        if not ("runtime_native_" in ob or "/sa2v_" in ob): continue
        d = open(ob, "rb").read(); a, b = b"\0_sub_%s\0" % r.encode(), b"\0_osp_%s\0" % r.encode()
        if d.count(a) != 1 or b"T _sub_" + r.encode() not in subprocess.run(["nm", "-g", ob], capture_output=True).stdout: continue
        q = "%s/nat/%s" % (o, os.path.basename(ob)); open(q, "wb").write(d.replace(a, b)); subst.append((ob, q)); nat.append(r)
    assert r in nat, ("native root not found", r)
assert not (natroots and natwrap), "a native root needs NATWRAP=0 (both would patch the same object)"
if natwrap:
    for ob in objs:
        if not ("runtime_native_" in ob or "runtime_audio_sa2v_aud2" in ob or "/sa2v_" in ob): continue
        names = [l.split()[2][5:] for l in subprocess.run(["nm", "-g", ob], capture_output=True, text=True).stdout.splitlines()
                 if len(l.split()) == 3 and l.split()[1] == "T" and l.split()[2].startswith("_sub_")]
        names = [n for n in names if n not in seen and n not in nat]
        if not names: continue
        d = open(ob, "rb").read(); ok = []
        for n in names:   # (a name whose string is shared as another symbol's tail stays unwrapped)
            a, b = b"\0_sub_%s\0" % n.encode(), b"\0_osp_%s\0" % n.encode()
            if d.count(a) == 1: d = d.replace(a, b); ok.append(n)
            else: print("not wrapped: native sub_%s in %s" % (n, os.path.basename(ob)))
        names = ok
        if not names: continue
        q = "%s/nat/%s" % (o, os.path.basename(ob))
        if not os.path.exists(q) or open(q, "rb").read() != d: open(q, "wb").write(d)
        subst.append((ob, q)); nat += names
open(o + "/nat/subst.txt", "w").write("".join("%s %s\n" % x for x in subst))
if natroots:   # (hunt2) native roots first (hm_tree: idx < hm_nroot = a root); the translated tree after them
    assert not order or all(r in natroots for r in roots), "mixed native / translated roots"
    isnat = [1] * len(natroots) + [0] * len(order) + [1] * (len(nat) - len(natroots)); order = natroots + order + nat[len(natroots):]
else:
    isnat = [0] * len(order) + [1] * len(nat); order = order + nat
w = ["#include <stdint.h>", "const uint8_t hm_nat[] = {%s};" % ", ".join(map(str, isnat)), "typedef void *(*osp_fn)(void *, uint32_t, void *);",
     "void *hm_tree(int idx, osp_fn fn, void *s, uint32_t pc, void *g);",
     "const int hm_nfn = %d; const int hm_nroot = %d;" % (len(order), len(roots)),
     "const uint32_t hm_va[] = {%s};" % ", ".join("0x%su" % v for v in order)]
for k, va in enumerate(order):
    w.append("void *osp_%s(void *, uint32_t, void *); void *sub_%s(void *s, uint32_t pc, void *g) { return hm_tree(%d, osp_%s, s, pc, g); }" % (va, va, k, va))
open(o + "/split/wrappers.c", "w").write("\n".join(w) + "\n")
open(o + "/split/list.txt", "w").write(" ".join(order) + "\n")
open(o + "/split/tlist.txt", "w").write(" ".join(order[len(natroots):len(order) - len(nat) + len(natroots)]) + "\n")   # (drawwrap: translated only; stale osp_X.o of a now-native X stay out)
print("tree probe: %d translated functions under %s (depth %d) + %d natives" % (len(order) - len(nat), " ".join(roots), depth, len(nat)))
PY
SO=""; for va in $(cat $O/split/tlist.txt); do [ -f $O/split/osp_$va.o ] && SO="$SO $O/split/osp_$va.o"; done
while read a b; do RTO=$(echo " $RTO " | sed "s# $a # $b #"); MO=$(echo " $MO " | sed "s# $a # $b #"); EX=$(echo " $EX " | sed "s# $a # $b #"); done < $O/nat/subst.txt
clang -O1 -c -o $O/split/wrappers.o $O/split/wrappers.c
clang -O2 -Wall -include $X8/offsets_host.h -c -o $O/tree_probe.o tools/hunter/tree_probe.c
"$R"/tools/timed link "hunt tree probe link" -- clang -Wl,-U,_sa2v_aud2_vmsrv_poll -Wl,-U,_sa2v_aud2_vmsrv_release -o $O/prof_glue $RTO $O/prof_glue.o $O/sa2v_prof.o $MO $WO $EX $SO $O/split/wrappers.o $O/tree_probe.o $O/stubs.o $O/stubs2.o $O/wssky_stub.o $DWO $HT $L/table.o $L/libsa2v_lifted.a
echo "built $O/prof_glue"
