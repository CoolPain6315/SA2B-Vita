#!/bin/bash
# tools/crinat/run_cripost.sh TAG [FRAMES=700] [STAGE=13] [CHAR=0] [ENV=VAL ...]: one host run of build/crinat/cp/cp_glue (build_cripost.sh) with the
# play keys of tools/nce/playkeys.env, every worker job off, audio_native=2 (SA2V_AUDIO_NATIVE) and the CE route (SA2V_ROUTE=3, stage 13 only).
# Keys: SA2V_CRI_POST=0|1|2|3. The audio thread 0x784760 and the CRI servers 0x7C5910 / 0x7C53F0 run in own-core mode (SA2V_OWN; prof_glue.c), else main blocks it in post_wait (baton). Log build/crinat/runs/TAG.log; prints the last CRIPOST / CRIPOST2 lines.
cd "$(dirname "$0")/../.."
TAG=$1 N=${2:-700} ST=${3:-13} CH=${4:-0}; shift; shift; shift; shift
mkdir -p build/crinat/runs
set -a; . tools/nce/playkeys.env; set +a
RT=""; [ "$ST" = 13 ] && RT="SA2V_ROUTE=3"
env NOHASH=1 SA2V_VTXJOB=0 SA2V_COLL_JOB=0 SA2V_DL_JOB=0 SA2V_PART_JOB=0 SA2V_DEFORM_JOB=0 SA2V_AUDIO_NATIVE=2 SA2V_AUD2_LOG=1 SA2V_OWN=${OWN-0x784760,0x7c5910,0x7c53f0} $RT BIN=build/crinat/cp/cp_glue WDIR=build/crinat/runs/w_$TAG MAXS=${MAXS:-1500} "$@" \
  tools/timed focused-test "cripost host $TAG ($N frames, stage $ST)" -- bash tools/native/run.sh $PWD/build/crinat/runs/$TAG.log $N $ST $CH > build/crinat/runs/$TAG.out 2>&1
tail -1 build/crinat/runs/$TAG.out
grep -a -E "^CRIPOST" build/crinat/runs/$TAG.log | tail -2 | cut -c1-700
grep -a -E "^AUD2 |^AUD2NF" build/crinat/runs/$TAG.log | tail -1 | cut -c1-300
