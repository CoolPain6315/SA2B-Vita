#!/bin/bash
# dlobj copy (2026-10-31) of tools/objdraw/run_tree.sh (unchanged).
# hunter helper: one host run of build/hm/prof_glue (tools/hunter/build_tree.sh) on a boot_stage stage, standing (no pad
# input, as the census "standing" route), null graphics, unpaced. Usage: run_tree.sh LOG STAGE [FRAMES=2100] [MAX_S=400]
# Env HM_START / HM_N: the probe window (root 0 calls). Work dir build/hm/w-STAGE (this worktree); the sampler file goes to
# $HM_TMP (default the session scratchpad). Nothing is deleted.
set -e
cd "$(dirname "$0")/../.."
LOG=$(cd "$(dirname "$1")" && pwd)/$(basename "$1"); STAGE=$2; N=${3:-2100}; MAXS=${4:-400}
R="/Users/jamal/Sonic Adventure 2 PS Vita"
W=${DL_O:-build/dl}/w-$STAGE; mkdir -p $W/build/glue-saves/Config; ln -sfn "$R/game-files" $W/game-files
[ -f $W/build/glue-saves/Config/UserConfig.cfg ] || cp "$R/build/widescreen/w/build/glue-saves/Config/UserConfig.cfg" $W/build/glue-saves/Config/
T=${HM_TMP:-/private/tmp/claude-501/-Users-jamal-Sonic-Adventure-2-PS-Vita/fd786eca-190a-4223-a039-4da0c6bc1653/scratchpad}; mkdir -p "$T"
cd $W
SA2V_BOOT_STAGE=$STAGE SA2V_INPUT="" SA2V_GP_INPUT="" SA2V_PROF_GP=1 SA2V_PROF_POS=1 SA2V_MAX_SECONDS=$MAXS SA2V_UNPACED=1 \
SA2V_REC=/dev/null SA2V_PROF="$T/hm-prof-$STAGE.bin" SA2V_PROF_FROM=0 SA2V_PROF_TO=$N SA2V_PROF_US=${HM_PROF_US:-100000} SA2V_PROF_EXIT=1 \
SA2V_PROF_NULLGFX=1 ${PG:-../prof_glue} game-files/steam/sonic2app.exe.unpacked.exe pe > "$LOG" 2>&1 || true
grep -E "BOOTSTAGE|PROF window|TREE (window|root)|trap|fatal|Abort" "$LOG" | head -20
