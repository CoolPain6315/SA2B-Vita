#!/bin/bash
# A/B on one stage with boot-family matching (tools/colljob/cmp.py): runs config A and config B R times each (in parallel, at most 6
# processes), then compares the first A/B pair of the same boot family (host heap addresses depend on boot thread timing, 2026-11-15).
# Usage: tools/colljob/ab.sh TAG FRAMES STAGE CHAR "ENV_A" "ENV_B" [R]   e.g. ab.sh am 1500 7 4 "SA2V_COLL_JOB=0" "SA2V_COLL_JOB=1"
set -e
cd "$(dirname "$0")/../.."
TAG=$1; N=$2; ST=$3; CH=$4; EA=$5; EB=$6; R=${7:-3}; L=build/colljob/logs
for r in $(seq 1 $R); do
  env $EA WDIR=build/colljob/w_${TAG}_A$r bash tools/colljob/run.sh $L/${TAG}_A$r.log $N $ST $CH >/dev/null 2>&1 &
  env $EB WDIR=build/colljob/w_${TAG}_B$r bash tools/colljob/run.sh $L/${TAG}_B$r.log $N $ST $CH >/dev/null 2>&1 &
done
wait
for a in $(seq 1 $R); do for b in $(seq 1 $R); do
  if python3 -I tools/colljob/cmp.py $L/${TAG}_A$a.log $L/${TAG}_B$b.log > $L/${TAG}_cmp.txt; then rc=0; else rc=$?; fi
  [ $rc = 2 ] && continue
  echo "$TAG A$a vs B$b: $(cat $L/${TAG}_cmp.txt)"
  grep -a COLLJOB $L/${TAG}_B$b.log | tail -1 | cut -c1-400
  exit $rc
done; done
echo "$TAG: no same-family pair in $R x $R runs"; exit 3
