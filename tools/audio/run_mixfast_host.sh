#!/bin/bash
# One host City Escape run (boot_stage 13, same script as capture_host.sh) of the mixfast harness (build_mixfast_host.sh).
# Usage: tools/audio/run_mixfast_host.sh OUT_PREFIX FAST(0|1|2) [FRAMES] [MAX_S]
#   env: SA2V_AUDIO_NATIVE (default 2), extra SA2V_* keys pass through. Writes OUT_PREFIX.log; the shadow summary is the
#   AUD2M_SHADOW line (FAST=2). SA2V_SND_HASH=file records a per-block output hash (used for the two-run comparison).
set -e
cd "$(dirname "$0")/../.."
OUT=$(cd "$(dirname "$1")" && pwd)/$(basename "$1"); FAST=${2:-0}; N=${3:-1800}; MAXS=${4:-240}
O=${O:-build/aud-mf}; [ -x $O/prof_glue ] || { echo "build first: tools/audio/build_mixfast_host.sh"; exit 2; }
MAIN="/Users/jamal/Sonic Adventure 2 PS Vita"
W=$O/w$FAST; mkdir -p $W/build/glue-saves/Config; ln -sfn "$PWD/game-files" $W/game-files
[ -f $W/build/glue-saves/Config/UserConfig.cfg ] || cp "$MAIN/build/widescreen/w/build/glue-saves/Config/UserConfig.cfg" $W/build/glue-saves/Config/
find $W/build/glue-saves/resource -type f -delete 2>/dev/null || true
GAME="5-300:SUP"; for t in $(seq 8 4 200); do GAME="$GAME,$t-$t.3:A"; done
export SA2V_BOOT_STAGE=13 SA2V_PROF_NULLGFX=1
PROFOUT=$(pwd)/$W.prof.bin
cd $W
SA2V_AUDIO_NATIVE=${SA2V_AUDIO_NATIVE:-2} SA2V_AUD2M_FAST=$FAST SA2V_AUD2_LOG=1 \
SA2V_INPUT="" SA2V_GP_INPUT="$GAME" SA2V_PROF_GP=1 SA2V_PROF_POS=1 SA2V_MAX_SECONDS=$MAXS SA2V_UNPACED=${SA2V_UNPACED-1} \
SA2V_REC=/dev/null SA2V_PROF="$PROFOUT" SA2V_PROF_FROM=0 SA2V_PROF_TO=$N SA2V_PROF_US=100000 \
SA2V_PROF_EXIT=1 ../prof_glue game-files/steam/sonic2app.exe.unpacked.exe pe > "$OUT.log" 2>&1 || true
rm -f "$PROFOUT" "$PROFOUT.dylsyms"
grep -E "AUD2M|AUD2_SHADOW|PROF gameplay|TIME LIMIT|trap|fatal|Abort" "$OUT.log" | tail -8
