#!/bin/bash
# tools/crinat/run.sh TAG [FRAMES=1800] [ENV=VAL ...]: one host run of build/crinat/census/cn_census on City Escape (stage 13, Sonic = char 0), CE route 3
# (SA2V_ROUTE=3), the play keys of tools/nce/playkeys.env with every worker job off (tools/carjob/run.sh's settings). Keys: SA2V_CRI_NAT=0|7|15.
# Log build/crinat/runs/TAG.log; lines CRINAT / CRICENSUS (every 16384 calls of 0x845250 and at exit), ROUTE / BENCH.
cd "$(dirname "$0")/../.."
export SA2V_CPOST=1
TAG=$1 N=${2:-1800}; shift; shift
mkdir -p build/crinat/runs
set -a; . tools/nce/playkeys.env; set +a
env NOHASH=1 SA2V_VTXJOB=0 SA2V_COLL_JOB=0 SA2V_DL_JOB=0 SA2V_PART_JOB=0 SA2V_DEFORM_JOB=0 SA2V_ROUTE=3 BIN=build/crinat/census/cn_census WDIR=build/crinat/runs/w_$TAG MAXS=${MAXS:-1500} "$@" \
  tools/timed focused-test "crinat host $TAG ($N frames)" -- bash tools/native/run.sh $PWD/build/crinat/runs/$TAG.log $N 13 0 > build/crinat/runs/$TAG.out 2>&1
tail -2 build/crinat/runs/$TAG.out
grep -a -E "^CPOST|^CRINAT|^CRICENSUS|^ROUTE|^BENCH" build/crinat/runs/$TAG.log | tail -5 | cut -c1-600
