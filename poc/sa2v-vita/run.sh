#!/bin/bash
# poc/sa2v-vita/run.sh GFX SECONDS OUTDIR [TRACE]   launch SAVP00011, poll its log until EXIT/FATAL or timeout (never force-quits)
cd "$(dirname "$0")/../.."
V="python3 tools/vita.py"; GFX=${1:-null}; SEC=${2:-30}; OUT=${3:-evidence/sa2v-vita-01/run}; TR=${4:-1}; mkdir -p "$OUT"
# never start a test while the user is playing (lesson 2026-10-23: launches and deploys closed their game twice)
tools/vita_busy.sh && { echo "Vita busy (user playing): not launching"; exit 2; }
# keep the log of a session the user played by hand (play config = seconds=3600) before this run replaces it
T=$(mktemp -d); $V get ux0:/data/sa2v/run.cfg $T/cfg >/dev/null 2>&1
if grep -q '^seconds=3600' $T/cfg 2>/dev/null && $V get ux0:/data/sa2v/log.txt $T/log >/dev/null 2>&1; then
  mkdir -p evidence/user-sessions; cp $T/log evidence/user-sessions/$(date +%Y%m%d-%H%M%S).log.txt; fi
rm -rf $T
printf "gfx=$GFX\nseconds=$SEC\ntrace=$TR\ntrace_from=${5:-0}\naudio=${SA2V_AUDIO:-1}\ncrash_at=${SA2V_CRASH_AT:-0}\nnoguest=${SA2V_NOGUEST:-0}\nshots=${SA2V_SHOTS:-0}\nnative=${SA2V_NATIVE:-1}\nwhite_tex=${SA2V_WHITE_TEX:-0}\nprof_from=${SA2V_PROF_FROM:-0}\nthunk_prof=${SA2V_THUNK_PROF:-0}\nfinish=${SA2V_FINISH:-0}\nparallel=${SA2V_PARALLEL:-0}\nsnd_core=${SA2V_SND_CORE:-0}\nframeskip=${SA2V_FRAMESKIP:-0}\n" > "$OUT/run.cfg"
[ -n "$SA2V_EXTRA_CFG" ] && printf '%s\n' $SA2V_EXTRA_CFG >> "$OUT/run.cfg"   # extra key=value pairs (space separated) for A/B runs
$V put "$OUT/run.cfg" ux0:/data/sa2v/run.cfg >/dev/null
# the previous session's log must not be mistaken for this run's (2026-10-27: a DELE that did not take made the loop
# see the old EXIT after 2 s, exit, and restore play.cfg before the game had read run.cfg -> a 3600 s run on the play
# config, and stale A/B lines): remember the stale log's checksum and ignore any fetch that still matches it
STALE=$($V get ux0:/data/sa2v/log.txt "$OUT/stale_log.txt" >/dev/null 2>&1 && md5 -q "$OUT/stale_log.txt" || echo none)
curl -s -Q "DELE ux0:/data/sa2v/log.txt" ftp://192.168.0.11:1337/ >/dev/null 2>&1
rm -f "$OUT/stale_log.txt" "$OUT/log.txt"
$V launch SAVP00011
for i in $(seq 1 $((SEC / 2 + 40))); do
  sleep 2
  $V get ux0:/data/sa2v/log.txt "$OUT/log.txt" >/dev/null 2>&1 || continue
  [ "$(md5 -q "$OUT/log.txt" 2>/dev/null)" = "$STALE" ] && continue
  if grep -qE "\] (EXIT|FATAL)" "$OUT/log.txt" 2>/dev/null; then echo "finished after ~$((i*2)) s"; break; fi
done
[ "$TR" = 1 ] && $V get ux0:/data/sa2v/trace.txt "$OUT/trace.txt" >/dev/null 2>&1
tail -25 "$OUT/log.txt"
# leave the play config so a hand launch from the LiveArea plays normally
$V put tools/vita/play.cfg ux0:/data/sa2v/run.cfg >/dev/null 2>&1
