#!/bin/bash
# hunt2 copy (2026-10-31) of tools/hunter/run_tree.sh: the pad script $GP (SA2V_GP_INPUT syntax, seconds of stage gameplay;
# default the hunt2 moving route below) in place of standing still.
# hunter helper: one host run of build/hm/prof_glue (tools/hunter/build_tree.sh) on a boot_stage stage, standing (no pad
# input, as the census "standing" route), null graphics, unpaced. Usage: run_tree.sh LOG STAGE [FRAMES=2100] [MAX_S=400]
# Env HM_START / HM_N: the probe window (root 0 calls). Work dir build/hm/w-STAGE (this worktree); the sampler file goes to
# $HM_TMP (default the session scratchpad). Nothing is deleted.
set -e
GP=${GP:-"1-5:SUP,2:A,2.2-3:A,3-4:B,5-9:SRIGHT,6:A,6.3-7.5:A,8:B,8.5:X,9-13:SLEFT,10:A,10.2-11.5:A,12:Y,13-17:SDOWN,14:A,15:B,15.5-16.5:B,16:X,17-22:SUP,18:A,18.2-20:A,21:B,22-26:SRIGHT,23:A,24:Y,25:B,26-30:SUP,27:A,27.3-29:A"}
cd "$(dirname "$0")/../.."
LOG=$(cd "$(dirname "$1")" && pwd)/$(basename "$1"); STAGE=$2; N=${3:-2100}; MAXS=${4:-400}
R="/Users/jamal/Sonic Adventure 2 PS Vita"
W=${DL_O:-build/dl}/w-$STAGE; mkdir -p $W/build/glue-saves/Config; ln -sfn "$R/game-files" $W/game-files
[ -f $W/build/glue-saves/Config/UserConfig.cfg ] || cp "$R/build/widescreen/w/build/glue-saves/Config/UserConfig.cfg" $W/build/glue-saves/Config/
T=${HM_TMP:-/private/tmp/claude-501/-Users-jamal-Sonic-Adventure-2-PS-Vita/fd786eca-190a-4223-a039-4da0c6bc1653/scratchpad}; mkdir -p "$T"
cd $W
SA2V_BOOT_STAGE=$STAGE SA2V_INPUT="" SA2V_GP_INPUT="$GP" SA2V_PROF_GP=1 SA2V_PROF_POS=1 SA2V_MAX_SECONDS=$MAXS SA2V_UNPACED=1 \
SA2V_REC=/dev/null SA2V_PROF="$T/hm-prof-$STAGE.bin" SA2V_PROF_FROM=0 SA2V_PROF_TO=$N SA2V_PROF_US=${HM_PROF_US:-100000} SA2V_PROF_EXIT=1 \
SA2V_PROF_NULLGFX=1 ${PG:-../prof_glue} game-files/steam/sonic2app.exe.unpacked.exe pe > "$LOG" 2>&1 || true
grep -E "BOOTSTAGE|PROF window|TREE (window|root)|trap|fatal|Abort" "$LOG" | head -20
