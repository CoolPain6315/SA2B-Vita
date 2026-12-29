#!/bin/bash
# particle_nat exactness proof on the host (helper particle-native, 2026-10-30): a boot_stage level, standing with no input
# (the census start; default Aquatic Mine stage 7, Knuckles), rc22 keys the harness has (chunkdraw 142215, land_nat3 3,
# land_fold 1, rand_nat 1): run.cfg particle_nat A vs B at once, compared by tools/landelim/compare.py on the backend
# resolved-state hash of every draw, the FE hash after every land pass and the render-state memory r2-r9 after every display
# pass; plus each run's last PARTNAT line (mode 2: per-call compares of the inlined callback and the quad builder, mism 0).
# Usage: tools/partnat/verify.sh [FRAMES] [A] [B] [STAGE] [CHAR]   (default 1800 0 2 7 4). env MUT_B=N: SA2V_PART_MUT=N in run B;
# INPUT=abs: the absolute-time City Escape input script of tools/chunkdraw/run_prof.sh (board spray particles) in both runs.
# Outputs stay in build/partnat/ (nothing is deleted: RULES R1). Needs build/chunkdraw/prof_glue (tools/chunkdraw/build.sh).
cd "$(dirname "$0")/../.."
N=${1:-1800}; A=${2:-0}; B=${3:-2}; ST=${4:-7}; CH=${5:-4}; O=build/partnat; H=build/chunkdraw; T=$(date +%H%M%S)
IN=""; if [ "${INPUT:-}" = abs ]; then IN="5.5-300.5:SUP"; for t in $(seq 8 4 200); do IN="$IN,$t.5-$t.8:A"; done; fi
run_one() {
  local m=$1 tag=$2 mut=$3
  env WDIR=$O/w$tag-$T SA2V_INPUT="$IN" SA2V_CHUNKDRAW=${CDW:-142215} SA2V_LAND_NAT3=${LN3:-3} SA2V_LAND_FOLD=${LF:-1} SA2V_RAND_NAT=${RN:-1} \
    SA2V_PARTICLE_NAT=$m SA2V_PART_MUT=$mut SA2V_PROF_US=100000 MAXS=600 \
    SA2V_GFX_HASH=$PWD/$O/h$tag-$T.bin SA2V_GFX_HASH_FROM=1 SA2V_GFX_HASH_TO=0 SA2V_LP_FEHASH=1 SA2V_CHUNKDRAW_MEMHASH=1 SA2V_CHUNKDRAW_STATS=1 \
    HP_GREP="memhash|LPFE|PARTNAT|trap|fatal|Abort|BOOTSTAGE boot_stage|PROF gameplay|PROF off" \
    $O/hostprof.sh $O/v$tag-$T.bin $ST $CH 0 $N $H/prof_glue > $O/v$tag-$T.log 2>&1
}
run_one $A a 0 & run_one $B b ${MUT_B:-0} & wait
echo "particle_nat verify tag $T: stage $ST char $CH frames $N, A particle_nat=$A, B particle_nat=$B${MUT_B:+ (B MUTANT $MUT_B)}${IN:+ (input script)}"
python3 -I tools/landelim/compare.py $O/ha-$T.bin $O/hb-$T.bin $O/va-$T.log $O/vb-$T.log; rc=$?
for t in a b; do echo "$t: $(grep -a PARTNAT $O/v$t-$T.log | tail -1)"; grep -a -E "trap|fatal|Abort" $O/v$t-$T.log | head -2; done
exit $rc
