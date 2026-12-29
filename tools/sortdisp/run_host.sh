#!/bin/bash
# sortdisp helper: one host run of build/sortdisp/host/prof_glue (tools/sortdisp/build_probe.sh) on a boot_stage stage,
# standing (no pad input), null graphics, unpaced, sort_disp=2 (verify on every real call) and the capture for
# tools/sortdisp/diff.sh. Usage: run_host.sh LOG STAGE [FRAMES=2400] [MAX_S=400]. Work dir build/sortdisp/w-STAGE,
# capture build/sortdisp/cap-STAGE.bin (this worktree). Nothing is deleted.
set -e
cd "$(dirname "$0")/../.."
LOG=$(cd "$(dirname "$1")" && pwd)/$(basename "$1"); STAGE=$2; N=${3:-2400}; MAXS=${4:-400}
R="/Users/jamal/Sonic Adventure 2 PS Vita"; D=$(pwd)/build/sortdisp
W=$D/w-$STAGE; mkdir -p $W/build/glue-saves/Config; ln -sfn "$R/game-files" $W/game-files
[ -f $W/build/glue-saves/Config/UserConfig.cfg ] || cp "$R/build/widescreen/w/build/glue-saves/Config/UserConfig.cfg" $W/build/glue-saves/Config/
cd $W
SA2V_SORT_DISP=${SORT_DISP:-2} SA2V_SORTDISP_CAP=$D/cap-$STAGE.bin \
SA2V_BOOT_STAGE=$STAGE SA2V_INPUT="" SA2V_GP_INPUT="" SA2V_PROF_GP=1 SA2V_PROF_POS=1 SA2V_MAX_SECONDS=$MAXS SA2V_UNPACED=1 \
SA2V_REC=/dev/null SA2V_PROF=$D/prof-$STAGE.bin SA2V_PROF_FROM=0 SA2V_PROF_TO=$N SA2V_PROF_US=100000 SA2V_PROF_EXIT=1 \
SA2V_PROF_NULLGFX=1 $D/host/prof_glue game-files/steam/sonic2app.exe.unpacked.exe pe > "$LOG" 2>&1 || true
grep -E "BOOTSTAGE|SORTDISP|SDVERIFY|trap|fatal|Abort" "$LOG" | tail -6
