#!/bin/bash
# hunt2 helper (2026-10-31): exactness of runtime/native/sa2v_hunt2.c on REAL calls (host harness tools/hunter2/bt.sh): hunt2=2
# (verify, see sa2v_hunt2.c's header: native with logged stores / reads and recorded calls, then the translated copy h2t_*
# with the calls replayed and the native's read values planted) with hunt=1 (rc31) and the rc29 keys of tools/hunter/diff.sh
# on the standing boot_stage starts of the given stages; the first stage also with the page-dirty check (SA2V_HUNT2_PAGES=1).
# Then mutants (one change each, every copy of the text, in a copy of the source: H2_SRC); each must give mismatches (or
# stop the run). A mutant that is not caught is reported with its hit count (H2HIT: 0 = the route never runs that line).
# Usage: diff.sh [STAGES, default "8 7 18 25"] [FRAMES, default 1500]. Env NOMUT=1: no mutants; NOBUILD=1: reuse build/hm2;
# ONLY="k ...": these mutants; MUTST / MUTN: the mutants' stage / frames (default 25 / 2400, the moving route).
# Output build/hm2/logs/v<stage>.log, m<k>.log. Nothing is deleted.
set -e
cd "$(dirname "$0")/../.."
ST=${1:-"8 7 18 25"}; N=${2:-1500}
KEYS="$(grep -o '^KEYS="[^"]*"' tools/hunter/diff.sh | sed 's/^KEYS="//; s/"$//') SA2V_HUNT=1"
dfree() { df -m / | awk 'NR==2 {print $4}'; }
[ "$(dfree)" -ge 3000 ] || { echo "disk $(dfree) MB free < 3000: no link"; exit 3; }
bt() { /usr/bin/lockf -k /Users/jamal/.sa2v-build.lock bash tools/hunter2/bt.sh > build/hm2/bt.log 2>&1 || { tail -5 build/hm2/bt.log; exit 4; }; }
[ -n "$NOBUILD" ] || bt
mkdir -p build/hm2/logs
fail=0; first=${ST%% *}
chk() {   # chk LOG: 1 when the last HUNT2 line shows a pass (verified > 0, mism 0, desync 0, overflow 0, no extra) and no fault
  local l; l=$(grep -E "^HUNT2" $1 | tail -1)
  ! grep -q "HOST FAULT" $1 && echo "$l" | grep -qE " verify [1-9][0-9]* mism 0 fields 0x0 first -1\+0 desync 0 nested [0-9]+ overflow 0x0 extra 0 "
}
for s in $ST; do   # in parallel (each host run is one thread, ~0.5 GB; 4 stages within -j4)
  P=0; [ $s = $first ] && P=1
  env $KEYS SA2V_HUNT2=2 SA2V_HUNT2_PAGES=$P DL_O=build/hm2 PG=../prof_glue bash tools/hunter/run_tree.sh build/hm2/logs/v$s.log $s $N 400 > /dev/null &
done
wait
for s in $ST; do   # the moving route (tools/hunter2/run_route.sh: stick, jumps, glides, attacks; reaches ~3x the blocks)
  P=0; [ $s = $first ] && P=1
  env $KEYS SA2V_HUNT2=2 SA2V_HUNT2_PAGES=$P DL_O=build/hm2 PG=../prof_glue bash tools/hunter2/run_route.sh build/hm2/logs/r$s.log $s 2400 400 > /dev/null &
done
wait
for s in $ST; do
  echo "stage $s standing: $(grep -m1 -o 'level [0-9]* character [0-9]*' build/hm2/logs/v$s.log) | $(grep -E '^HUNT2' build/hm2/logs/v$s.log | tail -1)"
  chk build/hm2/logs/v$s.log || fail=1
  echo "stage $s route:    $(grep -E '^HUNT2' build/hm2/logs/r$s.log | tail -1)"
  chk build/hm2/logs/r$s.log || fail=1
done
[ -n "$NOMUT" ] && { [ $fail = 0 ] && echo "PASS (no mutants)" || echo FAIL; exit $fail; }
mut() {   # mut K: build the harness of mutant K of the table below (a copy, build/hm2/sa2v_hunt2_mut.c, with a hit counter on
  # the changed text) and keep it as build/hm2/prof_glue.mK (the runs come after all builds, 4 at a time: mrun)
  [ "$(dfree)" -ge 3000 ] || { echo "disk $(dfree) MB free < 3000: mutants stopped"; fail=1; return; }
  python3 -I - runtime/native/sa2v_hunt2.c build/hm2/sa2v_hunt2_mut.c $1 <<'PY'
import sys
s = open(sys.argv[1]).read(); k = int(sys.argv[3])
M = {
 1: ("        case 5u:\n        goto L_729083;", "        case 5u:\n        goto L_7290d8;"),                        # 0x728E90 two-level table entry
 2: ("        case 3u:\n        goto L_7359aa;", "        case 3u:\n        goto L_735992;"),                        # 0x73598B (index reg = table reg)
 3: ("        case 1u:\n        goto L_735a6f;", "        case 1u:\n        goto L_7359d1;"),                        # 0x7359CA two-level table entry
 4: ("if (!((int32_t)t1720 < 0)) {", "if (((int32_t)t1720 < 0)) {"),                                           # 0x72B2BF jns after sub al, 1
 5: ("ax_sw = X86C_FNSTSW(t82, 0u);", "ax_sw = X86C_FNSTSW(0x4000u, 0u);"),                                      # 0x729137 FCOMP code kept over add esp
 6: ("const uint32_t t826 = ((ax_sw >> 8) & 0x41u);", "const uint32_t t826 = ((ax_sw >> 8) & 0x40u);"),        # 0x72BDF3 test ah taken at the TEST
 7: ("stf((gp(g, eax) + 0x6c), (float)x[0]);", "stf((gp(g, eax) + 0x6c), (float)(x[0] + 1.0));"),              # 0x46106A the tail-jump target's store
 8: ("lwr8(g, g + (uint32_t)(ecx + esi + 0x4u), 0x2au);", "lwr8(g, g + (uint32_t)(ecx + esi + 0x4u), 0x2bu);"),  # 0x72A68B byte store
 9: ("VTAILJMPN(vnh_461060, 0x461060u);", "VTAILJMPN(vnh_461060, 0x461060u); ecx ^= 4u;"),                        # 0x72CAD4 tail jump's registers
}
a, b = M[k]
assert a in s, (k, a)
# the hit counter: a host-only global counted where the mutated text runs (H2HIT line at exit)
hit = "{ extern unsigned h2_mut_hits; if (!h2_mut_hits++) { printf(\"H2HIT 1\\n\"); fflush(stdout); } }"   # (the run ends by _exit: no destructor)
if "goto" in b: b = b.replace("\n        goto", "\n        " + hit + " goto", 1)
elif b.startswith("t"): b = b + " " + hit   # (inside a declaration line: after it)
else: b = hit + " " + b
s = s.replace(a, b)
s += "\nunsigned h2_mut_hits;\n"
open(sys.argv[2], "w").write(s)
PY
  H2_SRC=build/hm2/sa2v_hunt2_mut.c bt
  cp build/hm2/prof_glue build/hm2/prof_glue.s$(($1 % 2))   # two slots (100 MB each): mutant K+1 builds while K runs
}
mrun() {   # mrun K NAME: run mutant K's harness (slot K % 2, own work dir build/hm2/mK/w-STAGE) and judge it
  env $KEYS SA2V_HUNT2=2 SA2V_HUNT2_PAGES=${MUTP:-0} DL_O=build/hm2/m$1 PG=$PWD/build/hm2/prof_glue.s$(($1 % 2)) bash tools/hunter2/run_route.sh build/hm2/logs/m$1.log ${MUTST:-25} ${MUTN:-2400} 300 > /dev/null
  local l h; l=$(grep -E "^HUNT2" build/hm2/logs/m$1.log | tail -1); h=$(grep -oE "^H2HIT [0-9]+" build/hm2/logs/m$1.log | tail -1); [ -n "$h" ] || h="H2HIT 0"
  if grep -q "HOST FAULT" build/hm2/logs/m$1.log; then echo "mutant $1 $2: caught (the run faulted) $h"
  elif [ -z "$l" ]; then echo "mutant $1 $2: no HUNT2 line (run stopped?) $h; FAIL"
  elif chk build/hm2/logs/m$1.log; then echo "mutant $1 $2: NOT CAUGHT ($h; $l)$([ "$h" = "H2HIT 0" ] || echo '; FAIL')"
  else echo "mutant $1 $2: caught ($h; $(echo "$l" | grep -oE 'verify [0-9]+ mism [0-9]+ fields 0x[0-9a-f]+ first [-0-9+]+ desync [0-9]+'))"; fi
}
NAMES=("" "0x728E90 two-level jump-table entry" "0x73598B two-level table, index register = table register" "0x7359CA two-level jump-table entry" "0x72B2BF jns after the sized sub al, 1" "0x729137 FCOMP condition codes kept over add esp" "0x72BDF3 test ah value taken at the TEST (X86C_TESTAH_TMP)" "0x46106A store in the tail-jump target 0x461060" "0x72A68B byte store" "0x72CAD4 tail jump register hand-over")
# (2026-10-31 07:24: building all nine first, with a 100 MB harness copy each, took 608 s and took the disk under the 3 GB floor)
P0=; P1=; KS=${ONLY:-1 2 3 4 5 6 7 8 9}
for k in $KS; do
  sl=$((k % 2)); eval "pp=\$P$sl"; [ -n "$pp" ] && wait $pp   # the slot's previous run has finished
  mut $k; mrun $k "${NAMES[$k]}" > build/hm2/logs/m$k.res & eval "P$sl=$!"
done; wait
for k in $KS; do cat build/hm2/logs/m$k.res; grep -q 'FAIL' build/hm2/logs/m$k.res && fail=1; done
bt   # the clean harness back
[ $fail = 0 ] && echo PASS || echo FAIL
exit $fail
