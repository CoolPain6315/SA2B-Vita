#!/bin/bash
# part_batch exactness proof on the host (helper partbatch, 2026-10-30; as tools/partnat/verify.sh): a boot_stage level,
# standing with no input (the census start), rc26 keys the harness has (chunkdraw 142215, land_nat3 3, land_fold 1,
# rand_nat 1, particle_nat 1, particle_merge 1, obj_draw 1, draw_wrap 1): SA2V_PART_BATCH A vs B at once, compared by
# tools/landelim/compare.py on the backend resolved-state hash of every draw, the FE hash after every land pass and the
# render-state memory r2-r11 after every display pass; plus each run's last PARTBATCH line (mode 2: per-skip compares of the
# front-end state, the guest ranges and the returned registers, all *_bad 0). The guest D3D9 CALL stream is not compared:
# mode 1 makes fewer calls by design (docs: the part_batch block in runtime/native/sa2v_partnat.c).
# Usage: tools/partnat/pb_verify.sh [FRAMES] [A] [B] [STAGE] [CHAR]   (default 700 0 1 7 4). env MUT_B=N: SA2V_PB_MUT=N in run B.
# part_batch 3 (transition replay, 2026-10-31): A=1 B=3 is the stream compare; mode 4 = its verify (sa2v_partnat.c block "part_batch 3 / 4"); mutants 5 / 6.
# Outputs stay in build/partnat/ (nothing is deleted: RULES R1). Needs build/chunkdraw/prof_glue (tools/chunkdraw/build.sh).
cd "$(dirname "$0")/../.."
N=${1:-700}; A=${2:-0}; B=${3:-1}; ST=${4:-7}; CH=${5:-4}; O=build/partnat; H=build/chunkdraw; T=pb$(date +%H%M%S)-$ST-$A$B${MUT_B:+m$MUT_B}
run_one() {
  local m=$1 tag=$2 mut=$3
  env WDIR=$O/w$tag-$T SA2V_INPUT="" SA2V_CHUNKDRAW=${CDW:-142215} SA2V_LAND_NAT3=${LN3:-3} SA2V_LAND_FOLD=${LF:-1} SA2V_RAND_NAT=${RN:-1} \
    SA2V_PARTICLE_NAT=${PN:-1} SA2V_PMERGE=${PM:-1} SA2V_OBJ_DRAW=${OD:-1} SA2V_DRAW_WRAP=${DW:-1} SA2V_PART_BATCH=$m SA2V_PB_MUT=$mut SA2V_PROF_US=100000 MAXS=600 \
    SA2V_GFX_HASH=$PWD/$O/h$tag-$T.bin SA2V_GFX_HASH_FROM=1 SA2V_GFX_HASH_TO=0 SA2V_LP_FEHASH=1 SA2V_CHUNKDRAW_MEMHASH=1 SA2V_CHUNKDRAW_STATS=1 \
    HP_GREP="memhash|LPFE|PARTNAT|PARTBATCH|PMERGE|trap|fatal|Abort|BOOTSTAGE boot_stage|PROF gameplay|PROF off" \
    $O/hostprof.sh $O/v$tag-$T.bin $ST $CH 0 $N $H/prof_glue > $O/v$tag-$T.log 2>&1
}
run_one $A a 0 & run_one $B b ${MUT_B:-0} & wait
echo "part_batch verify tag $T: stage $ST char $CH frames $N, A part_batch=$A, B part_batch=$B${MUT_B:+ (B MUTANT $MUT_B)}"
python3 -I tools/landelim/compare.py $O/ha-$T.bin $O/hb-$T.bin $O/va-$T.log $O/vb-$T.log; rc=$?
for t in a b; do echo "$t: $(grep -a PARTBATCH $O/v$t-$T.log | tail -1)"; echo "$t: $(grep -a 'PARTNAT mode' $O/v$t-$T.log | tail -1 | cut -c1-120)"; grep -a -E "trap|fatal|Abort" $O/v$t-$T.log | head -2; done
exit $rc
