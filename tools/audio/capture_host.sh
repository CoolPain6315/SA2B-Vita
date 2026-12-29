#!/bin/bash
# Host audio capture (Helper 4): one game run of the trace harness (tools/audio/build_host.sh) that writes the effects
# stream capture SA2V_AUD2_CAP (per block RMS / peak, voice start / stop / onset events with block indices) and the
# AUD2T per-second + cumulative lines. Same game script as tools/profile/run_mods.sh: City Escape (boot_stage 13),
# left stick forward from 5 s, a jump every 4 s from 8 s (the "car route" down the first street).
# Usage: tools/timed gameplay-test "aud2 capture" -- tools/audio/capture_host.sh OUT_PREFIX [FRAMES] [MAX_S]
#   writes OUT_PREFIX.cap (capture), OUT_PREFIX.log (full harness log); env SA2V_AUDIO_NATIVE=0|1|2 (the path under test;
#   the harness reads run.cfg-like env through the natives: sa2v_audio_native is set from it here), SA2V_AUD2_RAW=file.
#   Compare two captures: python3 -I tools/audio/aud2cap.py A.cap B.cap
# Build dir O=build/aud-h4 (its w/ is the work dir; saves are fresh each run). Host runs are NOT deterministic
# (sndqueue/RESULT.md): compare event order / counts / onset distributions, not samples, between separate runs.
set -e
cd "$(dirname "$0")/../.."
OUT=$(cd "$(dirname "$1")" && pwd)/$(basename "$1"); N=${2:-1800}; MAXS=${3:-240}
O=${O:-build/aud-h4}; [ -x $O/prof_glue ] || { echo "build first: tools/audio/build_host.sh"; exit 2; }
MAIN="/Users/jamal/Sonic Adventure 2 PS Vita"
W=$O/w; mkdir -p $W/build/glue-saves/Config; ln -sfn "$PWD/game-files" $W/game-files
[ -f $W/build/glue-saves/Config/UserConfig.cfg ] || cp "$MAIN/build/widescreen/w/build/glue-saves/Config/UserConfig.cfg" $W/build/glue-saves/Config/
find $W/build/glue-saves/resource -type f -delete 2>/dev/null || true
GAME="5-300:SUP"; for t in $(seq 8 4 200); do GAME="$GAME,$t-$t.3:A"; done
export SA2V_BOOT_STAGE=13 SA2V_PROF_NULLGFX=1
PROFOUT=$(pwd)/$W.prof.bin
rm -f "$OUT.cap"
cd $W
SA2V_AUD2_CAP="$OUT.cap" SA2V_AUDIO_NATIVE=${SA2V_AUDIO_NATIVE:-0} \
SA2V_INPUT="" SA2V_GP_INPUT="$GAME" SA2V_PROF_GP=1 SA2V_PROF_POS=1 SA2V_MAX_SECONDS=$MAXS SA2V_UNPACED=${SA2V_UNPACED-1} \
SA2V_REC=/dev/null SA2V_PROF="$PROFOUT" SA2V_PROF_FROM=0 SA2V_PROF_TO=$N SA2V_PROF_US=100000 \
SA2V_PROF_EXIT=1 ../prof_glue game-files/steam/sonic2app.exe.unpacked.exe pe 2>&1 | \
  python3 -Iu -c 'import sys,time
t0=time.time()
for l in sys.stdin: sys.stdout.write("[%6.1f] %s" % (time.time()-t0, l))' > "$OUT.log" || true
rm -f "$PROFOUT" "$PROFOUT.dylsyms"
grep -E "PROF gameplay|AUD2T sum|TIME LIMIT|trap|fatal|Abort" "$OUT.log" | tail -8
echo "capture: $OUT.cap ($(grep -c '^B ' "$OUT.cap" 2>/dev/null || echo 0) blocks)"
