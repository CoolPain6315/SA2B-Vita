#!/bin/bash
# One host run of the coll_job harness (build/colljob/cj_glue): a boot_stage stage standing (or INPUT=abs: Sonic-style jumping), no
# graphics, unpaced. Usage: tools/colljob/run.sh LOG [FRAMES] [STAGE] [CHAR]; env SA2V_COLL_JOB / SA2V_CJ_MUT / SA2V_CJ_FULL ... pass
# through. The production collision keys are set here (coll_nat=3, coll_resp=1, coll_resp2=1 as play_candidate.cfg) unless the caller sets them.
set -e
cd "$(dirname "$0")/../.."
LOG=$(cd "$(dirname "$1")" && pwd)/$(basename "$1"); N=${2:-1500}; ST=${3:-18}; CH=${4:-5}
W=${WDIR:-build/colljob/w$$}; mkdir -p $W/build/glue-saves/Config; ln -sfn "$PWD/game-files" $W/game-files
[ -f $W/build/glue-saves/Config/UserConfig.cfg ] || cp tools/x87sem/glue/data/UserConfig.cfg $W/build/glue-saves/Config/
IN=""; if [ "${INPUT:-}" = abs ]; then IN="5.5-300.5:SUP"; for t in $(seq 8 4 400); do IN="$IN,$t.5-$t.8:A"; done; fi
BIN=$PWD/${BIN:-build/colljob/cj_glue}
cd $W
SA2V_COLL_NAT=${SA2V_COLL_NAT:-3} SA2V_COLL_RESP=${SA2V_COLL_RESP:-1} SA2V_COLL_RESP2=${SA2V_COLL_RESP2:-1} \
SA2V_BOOT_STAGE=$ST SA2V_BOOT_CHAR=$CH SA2V_INPUT="$IN" SA2V_PROF_GP=1 SA2V_MAX_SECONDS=${MAXS:-900} SA2V_UNPACED=1 SA2V_PROF_NULLGFX=${NULLGFX:-1} \
SA2V_REC=/dev/null SA2V_PROF=$PWD/prof.bin SA2V_PROF_FROM=1 SA2V_PROF_TO=$N SA2V_PROF_US=100000 SA2V_PROF_EXIT=1 \
  "$BIN" game-files/steam/sonic2app.exe.unpacked.exe pe > "$LOG" 2>&1 || true
grep -a -E "COLLJOB|BOOTSTAGE boot_stage|PROF off|fatal|Abort|HOST FAULT" "$LOG" | cut -c1-700 | tail -6
