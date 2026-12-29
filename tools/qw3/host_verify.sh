#!/bin/bash
# qw3 host whole-game verify (2026-12-12): per stage run the host harness build/native/ne_glue_qw3 with the natives + hardware verify on real game state and print the QW3 line
# (calls / verified / mismatches / fields / desync per function). Usage: host_verify.sh OUTDIR [KEY 0x80007FFF] [FRAMES 600] [STAGE:CHAR ...]  (default stages 8:5 7:5 25:4 18:5)
# SA2V_QW3_MUT=1|2 (env) = mutation check: the natives are made wrong on purpose, the verify must report mismatches.
set -e
cd "$(dirname "$0")/../.."
O=$1; KEY=${2:-0x80007FFF}; N=${3:-600}; shift 3 2>/dev/null || shift $#; mkdir -p $O
SP=${*:-"8:5 7:5 25:4 18:5"}
for sc in $SP; do
  st=${sc%%:*}; ch=${sc##*:}
  MAXS=${MAXS:-120} BIN=${BIN:-build/native/ne_glue_qw3} INPUT=${INPUT:-abs} SA2V_QW3=$KEY WDIR=build/native/w_qw3v${WTAG}_$st nice -n 10 bash tools/native/run.sh $O/s${st}c${ch}.log $N $st $ch > /dev/null 2>&1 || true
  echo "== stage $st char $ch key $KEY: $(grep -a -c 'NEH\|QW3' $O/s${st}c${ch}.log) lines"
  grep -a "^QW3" $O/s${st}c${ch}.log | tail -1 | cut -c1-2000
  grep -a "QW3 VERIFY FAIL\|HOST FAULT\|dyld\|Abort" $O/s${st}c${ch}.log | head -3 | cut -c1-200
done
