#!/bin/bash
# The coll_job host proof (2026-11-15): on AM (7/4), DL (18/5), SH (8/5), DC (25/4), 1,500 frames, boot-family matched A/B (tools/colljob/ab.sh):
#   1 coll_job=0 vs coll_job=1 (the real job: twins, completion rate in the COLLJOB line), standing and jumping (INPUT=abs);
#   2 coll_job=0 vs coll_job=1 with every job undone and run late (SA2V_CJ_FORCEABORT=1), at the default join and at coll_job_join=1;
#   3 verify mode 2 (job vs inline at the post, whole-memory page compare every 4th call), standing and jumping;
#   4 mutants 1-3 under verify (must all be caught).
# Usage: tools/colljob/proof.sh [OUT.txt]   (~4 min: two stages at a time, 2 x 2 runs of ~120 MB per A/B)
set -e
cd "$(dirname "$0")/../.."
OUT=${1:-build/colljob/logs/proof.txt}; L=build/colljob/logs; : > $OUT
stage() { set -- $1 $2 $3; F=$L/proof_$1.txt; : > $F
  bash tools/colljob/ab.sh q1$1 1500 $2 $3 "SA2V_COLL_JOB=0" "SA2V_COLL_JOB=1" 2 | head -1 | sed "s/^/job standing: /" >> $F || true
  grep -a "COLLJOB mode" $(ls -t $L/q1$1_B*.log | head -1) | tail -1 | grep -o "posts [0-9]*\|aborts [0-9]*\|run [0-9.]*\|wait [0-9.]*\|joins [^|]*" | tr '\n' ' ' | sed "s/^/  $1 /" >> $F; echo >> $F
  INPUT=abs bash tools/colljob/ab.sh q2$1 1500 $2 $3 "SA2V_COLL_JOB=0" "SA2V_COLL_JOB=1" 2 | head -1 | sed "s/^/job jumping: /" >> $F || true
  grep -a "COLLJOB mode" $(ls -t $L/q2$1_B*.log | head -1) | tail -1 | grep -o "posts [0-9]*\|aborts [0-9]*\|logged [0-9]*\|abort why[^|]*" | tr '\n' ' ' | sed "s/^/  $1 /" >> $F; echo >> $F
  bash tools/colljob/ab.sh q3$1 1500 $2 $3 "SA2V_COLL_JOB=0" "SA2V_COLL_JOB=1 SA2V_CJ_FORCEABORT=1" 2 | head -1 | sed "s/^/late join0: /" >> $F || true
  INPUT=abs bash tools/colljob/ab.sh q4$1 1500 $2 $3 "SA2V_COLL_JOB=0" "SA2V_COLL_JOB=1 SA2V_CJ_FORCEABORT=1 SA2V_CJ_JOINLIST=1" 2 | head -1 | sed "s/^/late join1 jumping: /" >> $F || true
}
stage "am 7 4" & stage "dl 18 5" & wait; stage "sh 8 5" & stage "dc 25 4" & wait
cat $L/proof_am.txt $L/proof_dl.txt $L/proof_sh.txt $L/proof_dc.txt >> $OUT
for s in "7 4" "18 5" "8 5" "25 4"; do set -- $s
  SA2V_COLL_JOB=2 SA2V_CJ_FULLEVERY=4 WDIR=build/colljob/wpv$1 bash tools/colljob/run.sh $L/q5_$1.log 1500 $1 $2 >/dev/null 2>&1 &
  INPUT=abs SA2V_COLL_JOB=2 SA2V_CJ_FULLEVERY=4 WDIR=build/colljob/wpj$1 bash tools/colljob/run.sh $L/q6_$1.log 1500 $1 $2 >/dev/null 2>&1 &
done; wait
for s in 7 18 8 25; do for k in 5 6; do echo "verify stage $s $([ $k = 6 ] && echo jumping || echo standing): $(grep -a 'COLLJOB mode' $L/q${k}_$s.log | tail -1 | grep -o 'posts [0-9]*\|verify ok [^|]*' | tr '\n' ' ')" >> $OUT; done; done
for m in 1 2 3; do SA2V_COLL_JOB=2 SA2V_CJ_MUT=$m SA2V_CJ_FULLEVERY=0 WDIR=build/colljob/wpm$m bash tools/colljob/run.sh $L/q7_$m.log 600 7 4 >/dev/null 2>&1 & done; wait
for m in 1 2 3; do echo "mutant $m: $(grep -a 'COLLJOB mode' $L/q7_$m.log | tail -1 | grep -o 'posts [0-9]*\|verify ok [^|]*' | tr '\n' ' ')" >> $OUT; done
cat $OUT
