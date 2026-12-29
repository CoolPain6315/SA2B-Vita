#!/bin/bash
# Renamed copies of translated guest objects for the Phase 2 natives (as tools/vita_fsk_obj.sh does for the others).
# Re-run after any of these Vita objects (build/sa2v-vita/obj/sub_X.o) is rebuilt, before tools/vita_build_head.sh
# (which copies build/sa2v-vita/{...,shn,xlu,...}/*.o into the build worktree; CMake links a native only when its
# renamed objects exist, see poc/sa2v-vita/CMakeLists.txt).
#   shn/tsx_42ef90.o, shn/tsx_42e370.o  shadow-pass natives sa2v_shadownat.c (run.cfg shadow_nat bits 1, 2)
#   shn/tsx_42f640.o                    0x42F640 native sa2v_shadownat2.c (shadow_nat bit 4; Phase 2 stage 2e, H-F)
#   xlu/tsx_493a90.o                    draw-queue flush 0x493A90 native sa2v_xlu_flush.c (run.cfg xlu_flush=1; stage 2b, H-F)
#   walk/tsx_470010.o                   display-list walk 0x470010 native sa2v_walknat.c (chunkdraw bit 262144; stage 2f)
# Stage 2c (chunkdraw bit 131072) needs no object here: 0x42E1E0 is a native (sa2v_native_ninja2.c, renamed in source).
# Optional $1 = output root instead of build/sa2v-vita, env SA2V_VITA_OBJ = input dir (a check run that must not touch the build tree).
set -e
cd "$(dirname "$0")/.."
OC=/usr/local/vitasdk/bin/arm-vita-eabi-objcopy; I=${SA2V_VITA_OBJ:-build/sa2v-vita/obj}; O=${1:-build/sa2v-vita}
mkdir -p "$O/shn" "$O/xlu" "$O/walk"
for f in 42ef90 42e370 42f640; do "$OC" --redefine-sym sub_$f=tsx_$f "$I/sub_$f.o" "$O/shn/tsx_$f.o"; done
"$OC" --redefine-sym sub_493a90=tsx_493a90 "$I/sub_493a90.o" "$O/xlu/tsx_493a90.o"
"$OC" --redefine-sym sub_470010=tsx_470010 "$I/sub_470010.o" "$O/walk/tsx_470010.o"
