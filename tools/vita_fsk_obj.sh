#!/bin/bash
# Renamed copy of the translated guest 0x441BA0 for the frameskip wrapper (runtime/native/sa2v_frameskip.c defines
# sub_441ba0 and calls the original as fsk_441ba0). Re-run after 0x441BA0's Vita object is rebuilt.
cd "$(dirname "$0")/.."
mkdir -p build/sa2v-vita/fsk
/usr/local/vitasdk/bin/arm-vita-eabi-objcopy --redefine-sym sub_441ba0=fsk_441ba0 build/sa2v-vita/obj/sub_441ba0.o build/sa2v-vita/fsk/fsk_441ba0.o
# run.cfg fmvsync= (runtime/native/sa2v_fmvsync.h): the same file wraps the CRI 60 Hz sleep 0x7C5820
/usr/local/vitasdk/bin/arm-vita-eabi-objcopy --redefine-sym sub_7c5820=fmv_7c5820 build/sa2v-vita/obj/sub_7c5820.o build/sa2v-vita/fsk/fmv_7c5820.o
# run.cfg pad_per_tick=1 (docs/FIDELITY_TICK.md): the same file wraps the pad update 0x77E780
/usr/local/vitasdk/bin/arm-vita-eabi-objcopy --redefine-sym sub_77e780=fsk_77e780 build/sa2v-vita/obj/sub_77e780.o build/sa2v-vita/fsk/fsk_77e780.o
# boot_stage test option (runtime/native/sa2v_bootstage.c) wraps the mode handler and two save functions
mkdir -p build/sa2v-vita/bst
for f in 434160 4436a0 426760; do /usr/local/vitasdk/bin/arm-vita-eabi-objcopy --redefine-sym sub_$f=bst_$f build/sa2v-vita/obj/sub_$f.o build/sa2v-vita/bst/bst_$f.o; done
# chunkdraw bit 4 (display-list cache memo) hooks the map clear 0x41C150
mkdir -p build/sa2v-vita/cdx
/usr/local/vitasdk/bin/arm-vita-eabi-objcopy --redefine-sym sub_41c150=cdx_41c150 build/sa2v-vita/obj/sub_41c150.o build/sa2v-vita/cdx/cdx_41c150.o
# native character select (runtime/native/sa2v_charsel.c, docs/MODS_RUNTIME.md) wraps LoadCharacters, the character
# sound banks and the start position; 0x676A60 / 0x676B70 = the stage card / mission panel draws (drawn below the emerald counter)
mkdir -p build/sa2v-vita/chs
for f in 43d630 438b00 459100 43d8e0 672760 676b70 676a60 531fc0; do /usr/local/vitasdk/bin/arm-vita-eabi-objcopy --redefine-sym sub_$f=chs_$f build/sa2v-vita/obj/sub_$f.o build/sa2v-vita/chs/chs_$f.o; done
# LoadTextureList: route title-card loads to the live selected character's correctly named archive.
/usr/local/vitasdk/bin/arm-vita-eabi-objcopy --redefine-sym sub_44c350=tcd_44c350 build/sa2v-vita/obj/sub_44c350.o build/sa2v-vita/chs/tcd_44c350.o
# in-stage skin menu (runtime/native/sa2v_skinmenu.c) draws after 0x44E9C0 (end of the stage display pass)
/usr/local/vitasdk/bin/arm-vita-eabi-objcopy --redefine-sym sub_44e9c0=skm_44e9c0 build/sa2v-vita/obj/sub_44e9c0.o build/sa2v-vita/chs/skm_44e9c0.o
# PauseMenu_Main (runtime/native/sa2v_skinmenu.c) inserts Costumes into the original pause flow.
/usr/local/vitasdk/bin/arm-vita-eabi-objcopy --redefine-sym sub_43d310=skm_43d310 build/sa2v-vita/obj/sub_43d310.o build/sa2v-vita/chs/skm_43d310.o
/usr/local/vitasdk/bin/arm-vita-eabi-objcopy --redefine-sym sub_440ad0=skm_440ad0 build/sa2v-vita/obj/sub_440ad0.o build/sa2v-vita/chs/skm_440ad0.o
# graphics brief C0: no_shadows wraps 0x46FBC0
mkdir -p build/sa2v-vita/nsh
/usr/local/vitasdk/bin/arm-vita-eabi-objcopy --redefine-sym sub_46fbc0=nsh_46fbc0 build/sa2v-vita/obj/sub_46fbc0.o build/sa2v-vita/nsh/nsh_46fbc0.o
# Super Sonic / Shadow (runtime/native/sa2v_super.c): Sonic_Main, Sonic_Display, Sonic_Delete, PResetAngle, PlayMusic,
# PlaySong_Queue
for f in 717840 720090 71e300 460260 442cf0 443530; do /usr/local/vitasdk/bin/arm-vita-eabi-objcopy --redefine-sym sub_$f=sup_$f build/sa2v-vita/obj/sub_$f.o build/sa2v-vita/chs/sup_$f.o; done
# PlayJingle 0x442EF0 (the stage clear jingle rndclear.adx; sa2v_music_game.c plays the Chaos Emerald jingle first, Jast pt98)
/usr/local/vitasdk/bin/arm-vita-eabi-objcopy --redefine-sym sub_442ef0=sup_442ef0 build/sa2v-vita/obj/sub_442ef0.o build/sa2v-vita/chs/sup_442ef0.o
# ResetMusic 0x442D90 (sa2v_music_game.c: a stage's music change the picker kept out must not restart the picked song, Jast 2026-12-05)
/usr/local/vitasdk/bin/arm-vita-eabi-objcopy --redefine-sym sub_442d90=sup_442d90 build/sa2v-vita/obj/sub_442d90.o build/sa2v-vita/chs/sup_442d90.o
# Boss special attack (runtime/native/sa2v_bossatk.c): the Chaos Spear effect task main 0x75BD80 is wrapped (sba_75bd80)
/usr/local/vitasdk/bin/arm-vita-eabi-objcopy --redefine-sym sub_75bd80=sba_75bd80 build/sa2v-vita/obj/sub_75bd80.o build/sa2v-vita/chs/sba_75bd80.o
# Sonic_Display's own njPushMatrix call before the upgrades goes through sa2v_super.c's sup_429710 (this object only: no cost for the game's other callers)
/usr/local/vitasdk/bin/arm-vita-eabi-objcopy --redefine-sym sub_429710=sup_429710 build/sa2v-vita/chs/sup_720090.o

# Paused scene display: suppress the second draw on native pause action transitions.
/usr/local/vitasdk/bin/arm-vita-eabi-objcopy --redefine-sym sub_43d240=skm_43d240 build/sa2v-vita/obj/sub_43d240.o build/sa2v-vita/chs/skm_43d240.o

# fast stage loading (runtime/native/sa2v_fastload.c, run.cfg fast_load=, default on) wraps the title-card creator 0x4728B0
mkdir -p build/sa2v-vita/fld
/usr/local/vitasdk/bin/arm-vita-eabi-objcopy --redefine-sym sub_4728b0=fld_4728b0 build/sa2v-vita/obj/sub_4728b0.o build/sa2v-vita/fld/fld_4728b0.o

# opening-event backdrop poster widened on 16:9 (runtime/native/sa2v_wssky.c, run.cfg widescreen=1) wraps the motion drawer 0x780870
mkdir -p build/sa2v-vita/wsk
/usr/local/vitasdk/bin/arm-vita-eabi-objcopy --redefine-sym sub_780870=wsk_780870 build/sa2v-vita/obj/sub_780870.o build/sa2v-vita/wsk/wsk_780870.o

# P4-A native tree walk (runtime/native/sa2v_skelnat.c, run.cfg skel_nat=, default 0) wraps the Ninja tree walk 0x782420
mkdir -p build/sa2v-vita/skelnat
/usr/local/vitasdk/bin/arm-vita-eabi-objcopy --redefine-sym sub_782420=tsx_782420 build/sa2v-vita/obj/sub_782420.o build/sa2v-vita/skelnat/tsx_782420.o
