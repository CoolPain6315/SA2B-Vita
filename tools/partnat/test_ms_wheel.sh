#!/bin/bash
# Regression test: Mission Street "pizza wheel" (playtest 2026-11-13, evidence/playtest-1113c/shots/2026-11-13-153239-10 in
# /Users/jamal/sa2v-cri-clean): a grey car-wheel wedge floating at the speed-limit sign. Cause (VERIFIED on the host, 2026-11-13):
# part_batch batched the one-sprite setups that object displays make OUTSIDE the particle walk (0x491C90 -> 0x491160; Mission Street
# street lamps / siren lights), so a lamp sprite was drawn with the previous object's matrix + texture (a police car wheel).
# Fixed by cc33e882 (pt-int merge d30c5154): setups outside the walk are always real. Host mutant SA2V_PB_MUT=8 = the old behaviour.
# The test: Mission Street (17), Tails mech, part_batch 2 (verify every skip against the real setup), 900 gameplay frames, twice at once:
#   fixed : state_bad / guest_bad / reg_bad all 0 and outwalk > 0 (the lamp setups ran for real)
#   mut 8 : state_bad > 0 (proves the route reaches the bug, i.e. the test can fail)
# Needs build/mods-host/prof_glue (tools/profile/build_mods_ss.sh). ~10 s. Exit 0 = pass. Logs: build/partnat/msw-*.log (kept, RULES R1).
cd "$(dirname "$0")/../.."
N=${1:-900}; O=build/partnat; mkdir -p $O; T=$(date +%H%M%S)
[ -x build/mods-host/prof_glue ] || { echo "FAIL: build/mods-host/prof_glue missing (run tools/profile/build_mods_ss.sh)"; exit 2; }
one() {
  local m=$1 W=build/mods-host/w-msw$1
  mkdir -p $W/build/glue-saves/Config
  [ -f $W/build/glue-saves/Config/UserConfig.cfg ] || cp build/mods-host/w/build/glue-saves/Config/UserConfig.cfg $W/build/glue-saves/Config/ 2>/dev/null
  SA2V_MODS_W=$W SA2V_BOOT_CHAR=mechtails SA2V_PARTICLE_NAT=1 SA2V_PART_BATCH=2 SA2V_PB_MUT=$m SA2V_RUN_GREP="PARTBATCH mode|trap|fatal" \
    tools/profile/run_mods.sh $O/msw-$T-m$m.log 17 $N 240 > /dev/null 2>&1
}
one 0 & one 8 & wait
field() { grep -a "PARTBATCH mode" "$1" | tail -1 | sed -n "s/.* $2 \([0-9]*\).*/\1/p"; }
fail=0
for m in 0 8; do L=$O/msw-$T-m$m.log
  grep -a -q "PROF gameplay" $L || { echo "FAIL mut $m: no gameplay ($L)"; fail=1; }
  grep -a -E "HOST FAULT|TRAP|fatal" $L | head -2
  echo "mut $m: $(grep -a 'PARTBATCH mode' $L | tail -1 | sed 's/.*| verify/verify/' | cut -c1-200)"
done
F=$O/msw-$T-m0.log; M=$O/msw-$T-m8.log
for k in state_bad guest_bad reg_bad; do v=$(field $F $k); [ "$v" = 0 ] || { echo "FAIL fixed: $k=$v"; fail=1; }; done
v=$(field $F outwalk); [ -n "$v" ] && [ "$v" -gt 0 ] || { echo "FAIL fixed: outwalk=$v (no out-of-walk setups seen: route does not reach the lamps)"; fail=1; }
v=$(field $M state_bad); [ -n "$v" ] && [ "$v" -gt 0 ] || { echo "FAIL mutant 8: state_bad=$v (the test no longer detects the old bug)"; fail=1; }
[ $fail = 0 ] && echo "PASS: Mission Street part_batch out-of-walk setups exact (fixed 0 bad; mutant 8 detected)"
exit $fail
