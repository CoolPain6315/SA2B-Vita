#!/bin/bash
# Audio redesign milestone A/B on the Vita (docs/AUDIO_REDESIGN.md "(e) Rollback and milestones"). LEAD ONLY: helpers
# never touch the Vita. This script does not deploy or launch anything by itself except through `run` (which calls the
# existing tools/vita_ab.sh, one run at a time, refusing while the user plays); `plan` prints the procedure and
# `report` summarises finished runs.
#   tools/audio/milestone.sh plan
#   tools/audio/milestone.sh run EBOOT LABEL [SECONDS=125]       # ABBA: audio_native=0, N, N, 0 with the car route
#   tools/audio/milestone.sh report evidence/ab-LABEL/1 evidence/ab-LABEL/2 ...
# Env: MODE=1|2 (candidate audio_native, default 1).
#
# The eboot: a diagnostic build (cmake -DSA2V_AUD2_TRACE=ON, not -DSA2V_LOCK_PROFILE / -DSA2V_SND_PROFILE: they wrap the
# same functions) of the branch HEAD; both paths are in one eboot (run.cfg audio_native). The trace costs a few clock
# reads per block and per lock call: compare runs of the SAME eboot only, never against a production build's numbers.
cd "$(dirname "$0")/../.."
MODE=${MODE:-1}
plan() { cat <<EOF
Milestone A/B (one eboot, ABBA, City Escape boot_stage=13, car route = bench_route=1: stick forward + a jump every 4 s;
125 s per run, steady window bench_from=30 .. exit):
  1. Build the diagnostic eboot: SA2V_AUD2_TRACE=ON (tools/vita_build.sh with the option; ~60-130 s).
  2. tools/audio/milestone.sh run build/<dir>/eboot.bin aud2m$MODE 125
       = BENCH_ROUTE=1 tools/vita_ab.sh EBOOT aud2m$MODE 125 "audio_native=0" "audio_native=$MODE" "audio_native=$MODE" "audio_native=0"
     (~10 min of Vita time; the 5-minute rule applies to the whole chain: it is 4 runs, not one).
  3. Stage transition + a voice-line scene (not covered by the route): one manual-free run each way with the scripted
     boot: boot_stage=13 then the stage clear / next stage via the route's end (or tools/vita_to_city.sh) - read the same
     lines; listen on the device speaker for missing / late / doubled effects and the Omochao / character voice lines.
  4. tools/audio/milestone.sh report evidence/ab-aud2m$MODE/{1,2,3,4}
Log lines to read in each evidence/<run>/log.txt:
  BENCH steady ...  fps= mean= low1= p99=    mean fps, 1 % low (the target: lows), frame time
  BENCH ticks=5 / BENCH worst1%              catch-up frames (5-tick frames) and what the worst 1 % have in common
  AUD2T sec ...                              per second: render avg/max/duty, voices, main audio wait ms/s + worst
                                             frame, onset avg/max, fx49 underruns (+new), aud2 pending
  AUD2T sum ... (3 lines, at exit)           render p50/p99/max + duty (audio-thread CPU), main lock wait total + per
                                             frame mean/p99/max, post/post_wait time, onset n/avg/p50/p95/p99/max, lost,
                                             starts/stops/servers direct vs posted, fx49 underruns
  AUDIO underruns / AUDIO streams            the backend's own counters (stream 49 = effects)
Pass (all, vs the audio_native=0 runs of the same eboot): 1 % low up (both pairs agree), mean not worse by > 0.3 ms,
main audio wait per frame p99 down, render duty not up by > 10 %, onset p95 not up by > 12 ms (one block), fx49
underruns not up, no AUD2T lost growth, no TRAP; and by ear: no missing / late / doubled effects.
EOF
}
report() {
  printf "%-28s %6s %6s %6s %6s | %6s %6s %6s | %8s %6s %6s | %6s %6s %6s | %5s\n" run mode fps mean low1 rend p99r duty \
         lockms fw_p99 fw_max on_avg on_p95 on_max fx49
  for d in "$@"; do
    L=$d/log.txt; [ -f "$L" ] || { echo "$d: no log.txt"; continue; }
    b=$(grep "BENCH steady" "$L" | tail -1)
    kv() { echo "$b" | grep -o " $1=[^ ]*" | head -1 | cut -d= -f2; }
    s1=$(grep "AUD2T sum mode=" "$L" | tail -1); s2=$(grep "AUD2T sum main lock wait" "$L" | tail -1); s3=$(grep "AUD2T sum onset" "$L" | tail -1)
    mode=$(echo "$s1" | grep -o "mode=[-0-9]*" | cut -d= -f2)
    rend=$(echo "$s1" | grep -o "render avg [0-9.]*" | awk '{print $3}'); p99r=$(echo "$s1" | grep -o "p99 [0-9.]*" | head -1 | awk '{print $2}')
    duty=$(echo "$s1" | grep -o "duty [0-9.]*" | awk '{print $2}')
    lockms=$(echo "$s2" | grep -o "lock wait [0-9.]*" | awk '{print $3}')
    fw=$(echo "$s2" | sed 's/.*main audio wait per//'); fwp=$(echo "$fw" | grep -o "p99 [0-9.]*" | awk '{print $2}'); fwm=$(echo "$fw" | grep -o "max [0-9.]*" | awk '{print $2}')
    oa=$(echo "$s3" | grep -o "avg [0-9.]*" | head -1 | awk '{print $2}'); op=$(echo "$s3" | grep -o "p95 [0-9.]*" | awk '{print $2}')
    om=$(echo "$s3" | grep -o "max [0-9.]*" | head -1 | awk '{print $2}'); fx=$(echo "$s3" | grep -o "fx49 underruns [0-9]*" | awk '{print $3}')
    printf "%-28s %6s %6s %6s %6s | %6s %6s %6s | %8s %6s %6s | %6s %6s %6s | %5s\n" "$d" "${mode:--}" "$(kv fps)" "$(kv mean)" "$(kv low1)" \
           "${rend:--}" "${p99r:--}" "${duty:--}" "${lockms:--}" "${fwp:--}" "${fwm:--}" "${oa:--}" "${op:--}" "${om:--}" "${fx:--}"
    grep -c "TRAP" "$L" | awk -v d="$d" '$1 > 0 {print "  " d ": " $1 " TRAP lines"}'
  done
}
case "$1" in
  plan) plan ;;
  run)  [ -n "$2" ] && [ -n "$3" ] || { echo "usage: $0 run EBOOT LABEL [SECONDS]"; exit 2; }
        BENCH_ROUTE=1 tools/vita_ab.sh "$2" "$3" "${4:-125}" "audio_native=0" "audio_native=$MODE" "audio_native=$MODE" "audio_native=0"
        report evidence/ab-$3/1 evidence/ab-$3/2 evidence/ab-$3/3 evidence/ab-$3/4 ;;
  report) shift; report "$@" ;;
  *) echo "usage: $0 plan | run EBOOT LABEL [SECONDS] | report RUNDIR..."; exit 2 ;;
esac
