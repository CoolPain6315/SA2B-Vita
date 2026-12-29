#!/bin/bash
# golemcoll helper: real game calls of 0x48B9F0 on the host. Links a private copy of the collision harness (main repo
# build/coll-host objects, read only) with tools/golemcoll/real_probe.c and runtime/native/sa2v_golemcoll.c through
# tools/collresp2/build_probe.sh (read only, unchanged), then boots each stage (SA2V_BOOT_STAGE) standing for FRAMES frames
# with SA2V_GOLEM_COLL=2 (verify: every call runs native + translated, compared) and prints the GOLEMCOLL lines.
# Usage: real.sh [FRAMES, default 1600] [stages..., default "5 8 25 26 64 67"]. Host census logs (build/census-h3/c5) show
# 10-80 calls per 1536 ticks on 5 / 8 / 25 / 26 (VERIFIED); 64 / 67 (Egg Golem) boot on the host only if SA2V_BOOT_STAGE
# reaches boss stages there (the Vita needs the census-routes build; UNVERIFIED on the host). No file is deleted: work dirs
# under $GC_W (default the session scratchpad), one per stage; ~60 KB profile each; the probe binary is ~100 MB (c5probe precedent): over the 40 MB helper budget of 2026-10-30, so not run then.
set -e
REPO="/Users/jamal/Sonic Adventure 2 PS Vita"; WT="$(cd "$(dirname "$0")/../.." && pwd)"
N=${1:-1600}; shift || true; STAGES=${*:-5 8 25 26 64 67}
GC_W=${GC_W:-/private/tmp/claude-501/-Users-jamal-Sonic-Adventure-2-PS-Vita/fd786eca-190a-4223-a039-4da0c6bc1653/scratchpad/golemcoll-real}
[ "$(df -m / | awk 'NR==2{print $4}')" -ge 3900 ] || { echo "disk under 3900 MB: no link (helper brief)"; exit 3; }
mkdir -p "$GC_W"
[ -x "$GC_W/prof_glue" ] || OUT="$GC_W" PROBE=../golemcoll/real_probe.c EXTRA_SRC="$WT/runtime/native/sa2v_golemcoll.c" "$WT/tools/collresp2/build_probe.sh"
for st in $STAGES; do
  W="$GC_W/w-$st-$(date +%H%M%S)"; mkdir -p "$W/build/glue-saves/Config"; ln -sfn "$REPO/game-files" "$W/game-files"
  cp "$REPO/build/widescreen/w/build/glue-saves/Config/UserConfig.cfg" "$W/build/glue-saves/Config/"
  GAME="300-301:SUP"; for t in $(seq 8 4 400); do GAME="$GAME,$t-$t.3:A"; done
  ( cd "$W" && SA2V_GOLEM_COLL=${MODE:-2} SA2V_BOOT_STAGE=$st SA2V_INPUT="" SA2V_GP_INPUT="$GAME" SA2V_PROF_GP=1 SA2V_PROF_POS=1 \
    SA2V_MAX_SECONDS=${MAXS:-400} SA2V_UNPACED=1 SA2V_REC=/dev/null SA2V_PROF="$W/prof.bin" SA2V_PROF_FROM=0 SA2V_PROF_TO=$N \
    SA2V_PROF_US=100000 SA2V_PROF_EXIT=1 SA2V_PROF_NULLGFX=1 "$GC_W/prof_glue" game-files/steam/sonic2app.exe.unpacked.exe pe > "$W/log.txt" 2>&1 ) || true
  echo "stage $st: $(grep -E '^GOLEMCOLL' "$W/log.txt" | tail -1) $(grep -c 'GCVERIFY FAIL' "$W/log.txt") FAIL lines; log $W/log.txt"
done
