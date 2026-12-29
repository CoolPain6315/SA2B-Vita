#!/bin/bash
# wjfly helper: real game calls of 0x630550 on the host (copy of tools/golemcoll/real.sh). Links a private copy of the collision harness (main repo
# build/coll-host objects, read only) with tools/golemcoll/real_probe.c, runtime/native/sa2v_golemcoll.c (golem_coll 0) and runtime/native/sa2v_wjfly.c through
# tools/collresp2/build_probe.sh (read only, unchanged; EXTRA_TSX=630550 renames the translated 0x630550 to tsx_630550), then boots each stage standing for FRAMES frames
# with SA2V_WJ_FLY=2 (verify: every call runs native + translated, compared, full state) and prints the WJFLY lines.
# Usage: real.sh [FRAMES, default 1500] [stages..., default 4]. Stage 4 = White Jungle (BOOTSTAGE picks character 1, Shadow).
# under $GC_W (default the session scratchpad), one per stage; the probe binary is ~100 MB.
set -e
REPO="/Users/jamal/Sonic Adventure 2 PS Vita"; WT="$(cd "$(dirname "$0")/../.." && pwd)"
N=${1:-1500}; shift || true; STAGES=${*:-4}
GC_W=${GC_W:-/private/tmp/claude-501/-Users-jamal-Sonic-Adventure-2-PS-Vita/fd786eca-190a-4223-a039-4da0c6bc1653/scratchpad/wjfly-real}
[ "$(df -m / | awk 'NR==2{print $4}')" -ge 3900 ] || { echo "disk under 3900 MB: no link (helper brief)"; exit 3; }
mkdir -p "$GC_W"
[ -x "$GC_W/prof_glue" ] || OUT="$GC_W" PROBE=../golemcoll/real_probe.c EXTRA_TSX=630550 EXTRA_SRC="$WT/runtime/native/sa2v_golemcoll.c $WT/runtime/native/sa2v_wjfly.c" "$WT/tools/collresp2/build_probe.sh"
for st in $STAGES; do
  W="$GC_W/w-$st-$(date +%H%M%S)"; mkdir -p "$W/build/glue-saves/Config"; ln -sfn "$REPO/game-files" "$W/game-files"
  cp "$REPO/build/widescreen/w/build/glue-saves/Config/UserConfig.cfg" "$W/build/glue-saves/Config/"
  GAME="300-301:SUP"; for t in $(seq 8 4 400); do GAME="$GAME,$t-$t.3:A"; done
  ( cd "$W" && SA2V_GOLEM_COLL=0 SA2V_WJ_FLY=${MODE:-2} SA2V_BOOT_STAGE=$st SA2V_INPUT="" SA2V_GP_INPUT="$GAME" SA2V_PROF_GP=1 SA2V_PROF_POS=1 \
    SA2V_MAX_SECONDS=${MAXS:-400} SA2V_UNPACED=1 SA2V_REC=/dev/null SA2V_PROF="$W/prof.bin" SA2V_PROF_FROM=0 SA2V_PROF_TO=$N \
    SA2V_PROF_US=100000 SA2V_PROF_EXIT=1 SA2V_PROF_NULLGFX=1 "$GC_W/prof_glue" game-files/steam/sonic2app.exe.unpacked.exe pe > "$W/log.txt" 2>&1 ) || true
  echo "stage $st: $(grep -E '^WJFLY' "$W/log.txt" | tail -1) $(grep -c 'WFVERIFY FAIL' "$W/log.txt") FAIL lines; log $W/log.txt"
done
