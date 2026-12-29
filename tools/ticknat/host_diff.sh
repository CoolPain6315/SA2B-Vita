#!/bin/bash
# Host whole-run difftest of sa2v_ticknat.c on Dry Lagoon (stage 18, Rouge), build/native/ne_glue_tn (tools/ticknat/build_host.sh).
# Runs (two at a time): A = ring_nat/fish_nat 0 (translated), C1..Cn = A again (controls), B1..Bm = both natives. Each run records
#   SA2V_NEH=2            the task-state hash at every tick + the draw hash and task-state hash at every display pass (tools/native/cmp.py)
#   SA2V_TICKNAT_TRACE=1  a running hash of everything the two steps own, folded after EVERY call and printed every 64 calls (TNTR)
#   SA2V_NTICK_STATE      a 64-bit hash of each 64 KB guest chunk every EVERY ticks (tools/ntick/state_cmp.py; the controls give the
#                         nondeterministic chunk set: timers, audio, render buffers, two heap-layout classes per stage, docs/NATIVE_TICK.md s.3)
# Pass: every B vs A: NEH 0 differ, TNTR 0 differ, state_cmp 0 chunks outside the control set.
# STAGE / CHAR (18 / 5), BX = extra env for the B runs only (e.g. "SA2V_AM_NAT=15"). BRF=0 COLLB=1: the B runs with only coll_nat (0x47E750) native.
# Usage: host_diff.sh OUTDIR [FRAMES 900] [INPUT abs|none] [extra env for all runs] ; NCTRL (2) controls, NB (2) native runs, MUT=k: B runs as mutant k
set -e
cd "$(dirname "$0")/../.."
O=$1; N=${2:-900}; IN=${3:-abs}; X=${4:-}; mkdir -p $O; O=$(cd $O && pwd)
[ "$IN" = none ] && IN=""
NCTRL=${NCTRL:-2}; NB=${NB:-2}
run() {   # run TAG RING FISH [MUT]
  BXE=""; case $1 in B*) BXE="${BX:-}";; esac
  env $X $BXE BIN=build/native/ne_glue_tn INPUT=$IN SA2V_RING_NAT=$2 SA2V_FISH_NAT=$3 SA2V_ACL_NAT=${5:-0} ${4:+SA2V_TICKNAT_MUT=$4} SA2V_NEH=2 SA2V_TICKNAT_TRACE=1 \
    SA2V_NTICK_STATE=$O/$1.st SA2V_NTICK_EVERY=${EVERY:-5} WDIR=build/native/w_$1_$$ bash tools/native/run.sh $O/$1.log $N ${STAGE:-18} ${CHAR:-5} > /dev/null
}
JOBS="A:0:0"; for i in $(seq 1 $NCTRL); do JOBS="$JOBS C$i:0:0"; done; for i in $(seq 1 $NB); do JOBS="$JOBS B$i:${BRF:-1}:${BRF:-1}:${MUT:-}:${COLLB:-0}"; done
set -- $JOBS
while [ $# -gt 0 ]; do
  IFS=: read -r t r f m c <<< "$1"; run $t $r $f "$m" $c &
  if [ $# -gt 1 ]; then IFS=: read -r t r f m c <<< "$2"; run $t $r $f "$m" $c & shift; fi
  wait; shift
done
CT=""; for i in $(seq 1 $NCTRL); do CT="$CT $O/C$i.st"; done
for i in $(seq 1 $NB); do
  B=B$i; echo "== $B vs A: $(grep -ac 'NEH tick' $O/$B.log) / $(grep -ac 'NEH tick' $O/A.log) ticks; $(grep -a TICKNAT $O/$B.log | tail -1 | cut -c1-240)"
  python3 -I tools/ntick/state_cmp.py $O/A.st $O/$B.st $CT | grep -v "^controls" || true
  python3 -I tools/native/cmp.py $O/A.log $O/$B.log || true
  for k in ring fish coll; do
    grep -a "^TNTR $k " $O/A.log > $O/A.$k.tr || true; grep -a "^TNTR $k " $O/$B.log > $O/$B.$k.tr || true
    n=$(wc -l < $O/$B.$k.tr); m=$(wc -l < $O/A.$k.tr); c=$((n < m ? n : m))
    d=$(paste -d'|' <(head -$c $O/A.$k.tr) <(head -$c $O/$B.$k.tr) | awk -F'|' '$1 != $2' | wc -l | tr -d ' ')
    echo "trace $k: A $m B $n lines (x64 calls), common $c, differ $d"
  done
done
python3 -I tools/ntick/state_cmp.py $O/A.st $CT | grep "^controls" | cut -c1-80 || true
