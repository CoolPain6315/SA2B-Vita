#!/bin/bash
# tools/n41c9b0/run.sh TAG [FRAMES=1800] [STAGE=13] [CHAR=0] [ENV=VAL ...]: one host run of build/n41/host/n41_glue with the play keys of
# tools/nce/playkeys.env and every worker job off (tools/crinat/run.sh's settings). Stage 13 (City Escape) uses the CE route 3 (SA2V_ROUTE=3);
# any other stage runs INPUT=abs (stick up + a jump every 4 s). Keys: SA2V_NE_41C9B0=0|1|2. Log build/n41/runs/TAG.log: NE 41c9b0 (every
# 1024 calls on the host), ROUTE / BENCH, NEH / draw-hash lines (SA2V_NEH=2 SA2V_DRAW_HASH=2 for the on/off hash compare).
cd "$(dirname "$0")/../.."
TAG=$1 N=${2:-1800} ST=${3:-13} CH=${4:-0}; shift; shift; shift; shift
mkdir -p build/n41/runs
set -a; . tools/nce/playkeys.env; set +a
R="SA2V_ROUTE=3"; IN=""; [ "$ST" = 13 ] || { R="SA2V_NOROUTE=1"; IN=abs; }
env NOHASH=${NOHASH:-1} INPUT=$IN SA2V_VTXJOB=0 SA2V_COLL_JOB=0 SA2V_DL_JOB=0 SA2V_PART_JOB=0 SA2V_DEFORM_JOB=0 $R BIN=build/n41/host/n41_glue WDIR=build/n41/runs/w_$TAG MAXS=${MAXS:-1500} "$@" \
  tools/timed focused-test "n41 host $TAG ($N frames, stage $ST)" -- bash tools/native/run.sh $PWD/build/n41/runs/$TAG.log $N $ST $CH > build/n41/runs/$TAG.out 2>&1
tail -1 build/n41/runs/$TAG.out
grep -a -E "^NE 41c9b0|^ROUTE|^BENCH" build/n41/runs/$TAG.log | tail -4 | cut -c1-400
