# sa2v runtime: host unit tests (clang, Mac) and the Vita compile check (arm-vita-eabi-gcc).
#   make test      build and run runtime/tests on this machine (plain C, no dependencies)
#   make vita      compile every source for the Vita (-c only, proves it builds; nothing is linked or uploaded)
#   make gen       regenerate imports/sa2v_import_table.c from imports.tsv + OpenSA2's table
# Wrap long runs with tools/timed (see README).
CC     ?= clang
VCC    := /usr/local/vitasdk/bin/arm-vita-eabi-gcc
INC    := -Iimports -Icrt -Isched -Ifiles -Icom -Iwindow -Iinput -Iplatform -I../build/x87sem
WARN   := -std=c99 -Wall -Wextra -Wno-unused-function
SRCS   := imports/sa2v_import.c imports/sa2v_import_table.c crt/sa2v_heap.c crt/sa2v_core.c crt/sa2v_sync.c \
          crt/sa2v_time.c crt/sa2v_locale.c crt/sa2v_misc.c crt/opensa2/sa2_locale.c crt/opensa2/sa2_codepage.c \
          sched/sa2v_sched.c files/sa2v_vfs.c files/sa2v_dll.c files/sa2v_files.c \
          com/sa2v_com.c com/sa2v_steam.c window/sa2v_window.c window/sa2v_format.c input/sa2v_input.c \
          gxm/sa2v_gfx_gxm.c gxm/sa2v_gxm_util.c
BUILD  := build
# audio front end (DirectSound + XAudio2): runtime/audio
INC    += -Iaudio
SRCS   += audio/sa2v_audio.c audio/sa2v_dsound.c audio/sa2v_xaudio2.c audio/sa2v_mixer.c audio/sa2v_audio_wav.c
# D3D9 front end (state shadow, backends, d3dx): runtime/d3d9
INC    += -Id3d9 -Igxm
SRCS   += d3d9/sa2v_d3d9.c d3d9/sa2v_d3dx.c d3d9/sa2v_png.c d3d9/sa2v_dxtmip.c d3d9/sa2v_hud.c d3d9/sa2v_ws_overlay.c d3d9/sa2v_gfx_record.c d3d9/sa2v_gfx_tap.c gxm/sa2v_gfx_thread.c
# Phase 2 stage 2c (chunkdraw bit 131072): the compact chunk-strip draw is pure C (guest memory reads only); sa2v_d3d9.c's
# DrawPrimitiveUP takes its pending draw, so it is linked wherever the front end is. The 0x42E1E0 hook is in NATIVE.
INC    += -Inative
SRCS   += native/sa2v_chunkpkt.c
NATIVE := audio/sa2v_aud2.c native/sa2v_native_cri.c native/sa2v_native_ninja.c native/sa2v_native_ninja2.c native/sa2v_native_misc.c native/sa2v_native_snd.c native/sa2v_native_logic.c native/sa2v_native_logic2.c native/sa2v_native_logic3.c native/sa2v_native_logic4.c native/sa2v_native_logic5.c native/sa2v_native_chao.c native/sa2v_native_math.c native/sa2v_chunkdraw.c native/sa2v_loadwait.c native/sa2v_mbake.c # not in test_runtime (they call translated code); link_all.sh links them native/sa2v_packet.c
NATIVE += native/sa2v_chaodw.c        # chao-dwalk: native Chao display tree walker 0x53FCF0 (run.cfg chao_dw=)
NATIVE += native/sa2v_perdraw.c       # perdraw: device-wrapper calls of the natives without the dispatcher hop (run.cfg perdraw=, default 0)
NATIVE += native/sa2v_landfold.c      # land-elim: the land walk's matrix chain, native / folded (run.cfg land_fold=), hooked from sa2v_native_logic.c
NATIVE += native/sa2v_wq.c          # world-query service (run.cfg wq=; host census with -DSA2V_WQ_CENSUS)
NATIVE += native/sa2v_bfly.c        # native Dry Lagoon butterflies display 0x647B30 (run.cfg bfly_nat=, branch ov26-bfly)
NATIVE += native/sa2v_rpk.c         # ov26-packet: render packet groups (run.cfg rpk=; sa2v_rpk.h); sa2v_bfly.c mode 2 uses it
NATIVE += native/sa2v_objd.c        # native object display (run.cfg objd=, branch native-objdisp; docs/NATIVE_OBJDISP.md)
NATIVE += native/sa2v_cull.c         # Phase 2f exact frustum cull (chunkdraw bit 524288), called by sa2v_chunkdraw.c / sa2v_packet.c
NATIVE += native/sa2v_landbake.c native/sa2v_landmt.c native/sa2v_landcull.c   # (+ land_mt: run.cfg land_mt=, sa2v_landmt.h; the snapshot cull twin)   land pre-bake for the LandManager stages (run.cfg land_bake=, default 0; docs/LAND_BAKE.md)
NATIVE += native/sa2v_nltime.c   # native-land timer split (sa2v_nltime.h; hooks in sa2v_chunkdraw.c / sa2v_nland.c / sa2v_drawdist.c)
NATIVE += native/sa2v_rv2.c   # renderer v2 (docs/RENDERER_V2.md; run.cfg rv2=; sa2v_rv2.h)
NATIVE += native/sa2v_nce.c   # NCE: the native chunk engine (sa2v_nce.h; hooks in sa2v_native_ninja2.c / sa2v_chunkpkt_hook.c / sa2v_d3d9.c)
NATIVE += native/sa2v_ncx.c   # NCX: native path for the CPU-transformed chunk models (sa2v_ncx.h)
NATIVE += native/sa2v_animreplay.c   # anim replay class A: the walker of NCX-served calls as learnt programs (docs/ANIMREPLAY_DESIGN_20261205.md)
NATIVE += native/sa2v_animreplay_b.c   # anim replay class B: the walker of the unflagged calls NCX does not serve, between the strip calls
NATIVE += native/sa2v_chunkpkt_hook.c   # defines sub_42e1e0 (0x42E1E0's native body is cdx_42e1e0 in sa2v_native_ninja2.c)
NATIVE += native/sa2v_vtxjob.c         # deferred vertex jobs for 0x42D500 (run.cfg vtx_jobs=, default 0; native/sa2v_vtxjob.h)
NATIVE += native/sa2v_nskin.c   # ne_skin: NEON weighted vertex loops 0x42ED60 / 0x42EF90 (run.cfg ne_skin=, default 0; native/sa2v_nskin.h, branch native-char2)
NATIVE += native/sa2v_skinjob.c   # skin_job: the weighted vertex loops 0x42ED60 / 0x42EF90 split between main and the vertex worker (run.cfg skin_job=, default 0; native/sa2v_skinjob.h)
NATIVE += native/sa2v_cri_stopwait.c   # defines sub_7cdbb0: CRI ADX stop-and-wait with a yield per pass (run.cfg cri_stopwait=; work/livelock2/RESULT.md)
NATIVE += native/sa2v_packet_hoststub.c   # host stub of sa2v_pkt_42bed0 (the real native/sa2v_packet.c needs SA2V_HAVE_CDX_41C150; Vita CMake links it)
NATIVE += native/sa2v_randnat.c   # defines sub_7a89d8: exact native CRT rand (run.cfg rand_nat=, default 0); the translated body is linked renamed tsx_7a89d8 (host: host_tsx.sh)
NATIVE += native/sa2v_partnat.c   # defines sub_491be0 / sub_491bf0 / sub_491160 / sub_4911e0 (+ the tail wrappers sub_41c070 / sub_41b1f0): sprite-particle task natives (run.cfg particle_nat=, default 0); translated bodies renamed tsx_* (host: host_tsx.sh)
NATIVE += native/sa2v_objdraw.c   # objdraw: x86c natives of the shader-select chain 0x41B1F0 (run.cfg obj_draw=, default 0), entered from sa2v_partnat.c's sub_41b1f0
NATIVE += native/sa2v_drawwrap.c   # drawwrap: x86c natives of the per-draw wrappers 0x716520/0x42E6C0/0x42D340/0x421320 + glue 0x41C070/0x867D60 (run.cfg draw_wrap=, default 0)
NATIVE += native/sa2v_chunkfuse.c   # chunk_fuse: the constant-upload leaves 0x56E4D0 / 0x56E470 / 0x424480 on chunkdraw's direct route (run.cfg chunk_fuse=, default 0)
NATIVE += native/sa2v_chunkglue.c   # chunkglue: x86c natives of the chunk glue 0x41C620/0x42C4D0/0x42CA20 + the 0x41F620/0x4241E0 direct route (run.cfg chunk_glue=, default 0)
NATIVE += native/sa2v_nrq.c   # native render queue switches/counters (run.cfg rq_const=, rq_up=, rq_stat=; docs/NATIVE_RQ.md)
NATIVE += native/sa2v_x87w.c   # x87-twins: x87w key counters / X87W line
NATIVE += native/sa2v_lean.c   # fastr24 (native-int1: needed by sa2v_d3d9.c m_Present: sa2v_lean_frame)
NATIVE += native/sa2v_r24x_diag.c   # r24x self-test / diag / shadow fold (native-int1: the host harnesses link the transformed natives)
NATIVE += native/sa2v_dlobj.c   # dl_obj: deferred 0x424350 model-matrix uploads at the 0x42D340 / 0x42D500 sites (run.cfg dl_obj=, default 0)
NATIVE += native/sa2v_chaomesh.c   # chao_mesh: native Chao strip drawers 0x5A57C0 / 0x5A5DE0 / 0x5A5530 + direct GX_End (run.cfg chao_mesh=, chao_mesh_gx=, default 0); translated bodies tsx_X (host: host_tsx.sh)
NATIVE += native/sa2v_d3dw.c      # ne_d3dw: exact x86c natives of the device wrapper methods 0x866E30 / 0x866E80 / 0x869070 (run.cfg ne_d3dw=, default 0); translated bodies tsx_X, verify copies d3t_X (host: host_tsx.sh)
NATIVE += native/sa2v_aud2_vmsrv.c   # defines sub_83f9e0 (voice-manager server pass); the translated body is linked renamed tsx_83f9e0 (host: tools/x87sem/glue/host_tsx.sh)
NATIVE += native/sa2v_cutsweep.c   # run.cfg cut_sweep= (TEST ONLY story cutscene sweep, default off), driven from sa2v_bootstage.c

.PHONY: test-fadefix test-trophies test-jpstory test-engsub test-fpsauto test-nobattle vita-nobattle test-lightdash vita-lightdash test-shop test-fefast test-pmerge test vita gen clean bench-upload test-gfx-thread tsan-gfx-thread tsan-vtxjob tsan-logq test-optscreen vita-optscreen tsan-aud2 vita-aud2 test-packet test-shopui test-shop-game test-arank vita-arank test-hedgepanel vita-hedgepanel test-homing-de vita-homing-de test-homing-ret vita-homing-ret test-wallsmooth vita-wallsmooth test-xchar-upg vita-xchar-upg test-metalmoves vita-metalmoves test-shopnotify test-notifysnd test-progression test-extralevels vita-extralevels test-xlranks vita-xlranks test-grindfix vita-grindfix test-landblock vita-landblock test-super-extras vita-super test-emerald
.PHONY: test-alight test-hud-h1 test-cselui vita-cselui test-musiclat test-adx-prewarm
test: $(BUILD)/test_menu_loadwait $(BUILD)/test_runtime $(BUILD)/test_texslot $(BUILD)/test_optscreen $(BUILD)/test_better_radar $(BUILD)/test_newtricks $(BUILD)/test_nmtoggles $(BUILD)/test_afterimages $(BUILD)/test_mainmenu $(BUILD)/test_fastload $(BUILD)/test_wssky $(BUILD)/test_ws_overlay_fit $(BUILD)/test_aud2 $(BUILD)/test_pkt_engine $(BUILD)/test_chunkpkt $(BUILD)/test_hangrep $(BUILD)/test_cull $(BUILD)/test_corebusy $(BUILD)/test_vtxjob $(BUILD)/test_deformjob $(BUILD)/test_logq $(BUILD)/test_clockprobe $(BUILD)/test_padtick $(BUILD)/test_padring $(BUILD)/test_shop $(BUILD)/test_arank $(BUILD)/test_skins_preview $(BUILD)/test_super_extras
test: $(BUILD)/test_menu_loadwait $(BUILD)/test_runtime $(BUILD)/test_texslot $(BUILD)/test_optscreen $(BUILD)/test_better_radar $(BUILD)/test_mainmenu $(BUILD)/test_fastload $(BUILD)/test_aud2 $(BUILD)/test_pkt_engine $(BUILD)/test_chunkpkt $(BUILD)/test_hangrep $(BUILD)/test_cull $(BUILD)/test_corebusy $(BUILD)/test_vtxjob $(BUILD)/test_deformjob $(BUILD)/test_logq $(BUILD)/test_clockprobe $(BUILD)/test_padtick $(BUILD)/test_padring $(BUILD)/test_shop $(BUILD)/test_arank $(BUILD)/test_skins_preview $(BUILD)/test_super_extras
	$(BUILD)/test_padtick
	$(BUILD)/test_padring
	$(BUILD)/test_logq
	$(BUILD)/test_clockprobe
	$(BUILD)/test_hangrep
	$(BUILD)/test_corebusy
	$(BUILD)/test_vtxjob
	$(BUILD)/test_deformjob
	$(BUILD)/test_cull
	$(BUILD)/test_runtime
	$(BUILD)/test_optscreen
	$(BUILD)/test_better_radar
	$(BUILD)/test_newtricks
	$(BUILD)/test_nmtoggles
	$(BUILD)/test_super_extras   # R11 grind flame centre, G6 steep-ground top pose (pt28)
	$(BUILD)/test_afterimages
	$(BUILD)/test_mainmenu
	$(BUILD)/test_texslot
	$(BUILD)/test_menu_loadwait
	$(BUILD)/test_fastload
	$(BUILD)/test_wssky
	$(BUILD)/test_ws_overlay_fit
	$(BUILD)/test_pkt_engine
	$(BUILD)/test_chunkpkt
	$(BUILD)/test_aud2
	$(BUILD)/test_shop
	$(BUILD)/test_arank $(ARANK_EXE) $(ARANK_MSG)
	$(BUILD)/test_skins_preview

# pt1204 boot fix: the persisted game tree index (vfs_index_refresh time check, stale fallback): 12 scenarios over real host directories.
.PHONY: test-vfs-index
test-vfs-index:
	@mkdir -p $(BUILD)
	cc -std=gnu99 -O1 -Wall -Wno-unused-function $(INC) -o $(BUILD)/test_vfs_index tests/test_vfs_index.c files/sa2v_vfs.c platform/sa2v_fsb_posix.c platform/sa2v_plat_posix.c -lpthread
	bash tests/test_vfs_index.sh $(BUILD)/test_vfs_index

# The filesystem tests are independent of the audio and graphics host fixtures.
.PHONY: test-files
test-files: $(BUILD)/test_runtime
	$(BUILD)/test_runtime files

# Phase 2f exact frustum cull (native/sa2v_cull.c): program slices, refusals, caches, and every culled draw checked
# against a float32 evaluation of its vertices (all outside one clip plane)
$(BUILD)/test_cull: tests/test_cull.c native/sa2v_cull.c native/sa2v_cull.h d3d9/sa2v_d3d9.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined $(INC) -Inative tests/test_cull.c native/sa2v_cull.c -lm -o $@
# native audio redesign command channel (audio/sa2v_aud2.c): ordering, full ring, post_wait, cancel, seqlock (2 threads)
A2SRC  := tests/test_aud2.c audio/sa2v_aud2.c platform/sa2v_plat_posix.c
A2INC  := -Iaudio -Iplatform -I../build/x87sem
$(BUILD)/test_aud2: $(A2SRC) audio/sa2v_aud2.h platform/sa2v_plat.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined -pthread $(A2INC) $(A2SRC) -o $@
$(BUILD)/tsan_aud2: $(A2SRC) audio/sa2v_aud2.h platform/sa2v_plat.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=thread -pthread $(A2INC) $(A2SRC) -o $@
# AUD2SND diagnostic of the shim (SoundInfo id lists), synthetic guest image
$(BUILD)/test_aud2_sndlists: tests/test_aud2_sndlists.c native/sa2v_aud2_shim.c audio/sa2v_aud2.c platform/sa2v_plat_posix.c audio/sa2v_aud2.h
	@mkdir -p $(BUILD)
	$(CC) -std=gnu11 -Wall -Wextra -Wno-unused-function -g -O1 -fsanitize=address,undefined -pthread $(A2INC) -Inative tests/test_aud2_sndlists.c audio/sa2v_aud2.c platform/sa2v_plat_posix.c -o $@
.PHONY: test-aud2-sndlists
test-aud2-sndlists: $(BUILD)/test_aud2_sndlists
	$(BUILD)/test_aud2_sndlists
tsan-aud2: $(BUILD)/tsan_aud2
	TSAN_OPTIONS=halt_on_error=1 $(BUILD)/tsan_aud2
vita-aud2:
	@mkdir -p $(BUILD)/vita
	$(VCC) $(WARN) -O2 -mcpu=cortex-a9 -mfloat-abi=hard -mfpu=neon $(A2INC) -c audio/sa2v_aud2.c -o $(BUILD)/vita/sa2v_aud2.o

# diagnostic hang reporter (platform/sa2v_hangrep.c): formatter + frame-stall detector (the Vita thread is device-only)
$(BUILD)/test_hangrep: tests/test_hangrep.c platform/sa2v_hangrep.c platform/sa2v_hangrep.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined -pthread -Iplatform tests/test_hangrep.c platform/sa2v_hangrep.c -o $@

# pad sample per logic tick (input/sa2v_padtick.c, run.cfg pad_per_tick=1, docs/FIDELITY_TICK.md)
$(BUILD)/test_padtick: tests/test_padtick.c input/sa2v_padtick.c input/sa2v_padtick.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined $(INC) tests/test_padtick.c input/sa2v_padtick.c -o $@

# pad ring for pad_thread=1 (input/sa2v_padring.c; tsan_padring: the same test under ThreadSanitizer)
$(BUILD)/test_padring: tests/test_padring.c input/sa2v_padring.c input/sa2v_padring.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O2 -pthread $(INC) tests/test_padring.c input/sa2v_padring.c -o $@
$(BUILD)/tsan_padring: tests/test_padring.c input/sa2v_padring.c input/sa2v_padring.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -pthread -fsanitize=thread $(INC) tests/test_padring.c input/sa2v_padring.c -o $@

# async log queue (platform/sa2v_logq.h, run.cfg log_async=1): order, drops, a stalling sink, flush (4 producer threads)
$(BUILD)/test_logq: tests/test_logq.c platform/sa2v_logq.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined -pthread -Iplatform tests/test_logq.c -o $@
$(BUILD)/tsan_logq: tests/test_logq.c platform/sa2v_logq.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=thread -pthread -Iplatform tests/test_logq.c -o $@
tsan-logq: $(BUILD)/tsan_logq
	TSAN_OPTIONS=halt_on_error=1 $(BUILD)/tsan_logq

# per-core busy diagnostic (platform/sa2v_corebusy.c): the COREBUSY line (the Vita sampling + core-3 probe are device-only)
# read-only clock + memory-bandwidth probe (run.cfg clock_probe=, default 0; native/sa2v_clockprobe.c)
$(BUILD)/test_clockprobe: tests/test_clockprobe.c native/sa2v_clockprobe.c
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -std=gnu11 -g -O2 tests/test_clockprobe.c native/sa2v_clockprobe.c -o $@

$(BUILD)/test_corebusy: tests/test_corebusy.c platform/sa2v_corebusy.c platform/sa2v_corebusy.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined -Iplatform tests/test_corebusy.c platform/sa2v_corebusy.c -o $@

# LiveArea options screen (native/sa2v_optscreen.c): menu logic, save/load, drawing bounds; OPTSHOTS=dir also writes PNGs
OSSRC  := tests/test_optscreen.c native/sa2v_optscreen.c native/sa2v_options.c native/sa2v_font_data.c native/sa2v_optpack.c native/sa2v_credits.c
$(BUILD)/test_optscreen: $(OSSRC) native/sa2v_optscreen.h native/sa2v_optscreen_gs.h native/sa2v_options.h native/sa2v_font.h native/sa2v_optpack.h tests/optinc_common.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined -Inative -Itests $(OSSRC) -o $@

$(BUILD)/test_better_radar: tests/test_better_radar.c native/sa2v_better_radar.c native/sa2v_guestcall.h native/sa2v_options.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined -Inative -I../build/x87sem tests/test_better_radar.c native/sa2v_better_radar.c -o $@
# Sonic: New Tricks (native/sa2v_newtricks.c): the wrappers on a fake guest image with stubbed translated functions
$(BUILD)/test_newtricks: tests/test_newtricks.c native/sa2v_newtricks.c native/sa2v_newtricks.h native/sa2v_guestcall.h native/sa2v_options.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined -DSA2V_NT_WRAPNAMES -Inative -I../build/x87sem tests/test_newtricks.c native/sa2v_newtricks.c -o $@
# Better Rail Switching + Mania Drop Dash (native/sa2v_nmtoggles.c) on a fake guest image, composed with the New Tricks 0x719920 wrapper
$(BUILD)/test_nmtoggles: tests/test_nmtoggles.c native/sa2v_nmtoggles.c native/sa2v_nmtoggles.h native/sa2v_newtricks.c native/sa2v_guestcall.h native/sa2v_options.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined -DSA2V_NT_WRAPNAMES -DSA2V_NM_TESTHOOKS -Inative -I../build/x87sem tests/test_nmtoggles.c native/sa2v_nmtoggles.c native/sa2v_newtricks.c -lm -o $@
.PHONY: test-nmtoggles
test-nmtoggles: $(BUILD)/test_nmtoggles
	$(BUILD)/test_nmtoggles
.PHONY: test-newtricks vita-newtricks
test-newtricks: $(BUILD)/test_newtricks
	$(BUILD)/test_newtricks
vita-newtricks:
	@mkdir -p $(BUILD)/vita
	$(VCC) $(WARN) -O2 -mcpu=cortex-a9 -mfloat-abi=hard -mfpu=neon -include "$(X87INC)/offsets_vita.h" -Inative -I"$(X87INC)" -c native/sa2v_newtricks.c -o $(BUILD)/vita/sa2v_newtricks.o
# Reworked Afterimages (native/sa2v_afterimages.c): the draw plan and the three wrappers on a fake guest image
$(BUILD)/test_afterimages: tests/test_afterimages.c native/sa2v_afterimages.c native/sa2v_afterimages.h native/sa2v_guestcall.h native/sa2v_options.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined -DSA2V_AI_WRAPNAMES -Inative -I$(X87INC) tests/test_afterimages.c native/sa2v_afterimages.c -o $@
.PHONY: test-afterimages vita-afterimages
test-afterimages: $(BUILD)/test_afterimages
	$(BUILD)/test_afterimages
vita-afterimages:
	@mkdir -p $(BUILD)/vita
	$(VCC) $(WARN) -O2 -mcpu=cortex-a9 -mfloat-abi=hard -mfpu=neon -include "$(X87INC)/offsets_vita.h" -Inative -I"$(X87INC)" -c native/sa2v_afterimages.c -o $(BUILD)/vita/sa2v_afterimages.o
# street-light trails emptied after a HUD mini-event's camera-reset frame (native/sa2v_lighttrail.c, run.cfg light_trail_fix; Big Foot intro streak)
$(BUILD)/test_lighttrail: tests/test_lighttrail.c native/sa2v_lighttrail.c native/sa2v_guestcall.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined -DSA2V_LT_WRAPNAMES -Inative -I$(X87INC) tests/test_lighttrail.c native/sa2v_lighttrail.c -o $@
.PHONY: test-lighttrail vita-lighttrail
test-lighttrail: $(BUILD)/test_lighttrail
	$(BUILD)/test_lighttrail
vita-lighttrail:
	@mkdir -p $(BUILD)/vita
	$(VCC) $(WARN) -O2 -mcpu=cortex-a9 -mfloat-abi=hard -mfpu=neon -include "$(X87INC)/offsets_vita.h" -Inative -I"$(X87INC)" -c native/sa2v_lighttrail.c -o $(BUILD)/vita/sa2v_lighttrail.o
$(BUILD)/test_texslot: tests/test_texslot.c native/sa2v_texslot.c native/sa2v_texslot.h native/sa2v_guestcall.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined -Inative -Iimports -I../build/x87sem tests/test_texslot.c native/sa2v_texslot.c -o $@

$(BUILD)/test_mainmenu: tests/test_mainmenu.c native/sa2v_cwentry.c native/sa2v_cwentry.h native/sa2v_mainmenu.c native/sa2v_glowlife.c native/sa2v_mainmenu.h ../tools/x87sem/glue/sa2v_glue.h native/sa2v_shop_game.h native/sa2v_bosssel_game.h native/sa2v_guestcall.h native/sa2v_shopui.h native/sa2v_shop.h native/sa2v_options.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined -Inative -Iimports -I../build/x87sem tests/test_mainmenu.c native/sa2v_mainmenu.c native/sa2v_cwentry.c native/sa2v_glowlife.c -Wl,-U,_sa2v_cselui_before_bank_reset -Wl,-U,_sa2v_cselui_strip_x -Wl,-U,_sa2v_cselui_hides_game_row -Wl,-U,_sa2v_skinmenu_quiet_loads -Wl,-U,_sa2v_homingret_before_bank_reset -Wl,-U,_sa2v_emeraldhud_before_bank_reset -Wl,-U,_sa2v_ssbar_before_bank_reset -Wl,-U,_sa2v_emeraldhud_notice_active -Wl,-U,_sa2v_rewardpop_before_bank_reset -Wl,-U,_sa2v_title_de_before_bank_reset -Wl,-U,_sa2v_title_mural_draw -Wl,-U,_sa2v_chaoprize_text_preload -Wl,-U,_sa2v_blankhold_in_stage_loop -Wl,-U,_sa2v_blankhold_in_tail -Wl,-U,_sa2v_blankhold_title_tail -Wl,-U,_sa2v_d3dx_pngcache_drop -Wl,-U,_sa2v_gxm_memstat_snapshot -Wl,-U,_sa2v_gxm_pool_deferred_kb -Wl,-U,_sa2v_gfx_thread_fence_active -Wl,-U,_sa2v_gfx_thread_flush_deferred_active -Wl,-U,_sa2v_readcache_drop -Wl,-U,_sa2v_music_before_bank_reset -Wl,-U,_sa2v_music_main_menu -Wl,-U,_sa2v_music_menu_preload -Wl,-U,_sa2v_music_strip_shift -o $@   # weak refs (macOS needs -U)
$(BUILD)/test_fastload: tests/test_fastload.c native/sa2v_fastload.c native/sa2v_guestcall.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined -Inative -I../build/x87sem tests/test_fastload.c native/sa2v_fastload.c -o $@
# Movie stretch (d3d9/sa2v_ws_overlay.c sa2v_movie_stretch_adjust): 4:3 movie quad -> full 16:9 width, edge tolerance, decision log
test-movie-stretch: $(BUILD)/test_movie_stretch
	$(BUILD)/test_movie_stretch
$(BUILD)/test_movie_stretch: tests/test_movie_stretch.c d3d9/sa2v_ws_overlay.c d3d9/sa2v_d3d9.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined -Id3d9 -Icom -Iimports -Inative -I../build/x87sem tests/test_movie_stretch.c d3d9/sa2v_ws_overlay.c -lm -o $@
$(BUILD)/test_wssky: tests/test_wssky.c native/sa2v_wssky.c native/sa2v_guestcall.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined -Inative -I../build/x87sem tests/test_wssky.c native/sa2v_wssky.c -Wl,-U,_sa2v_chaostex_skip_draw -Wl,-U,_sa2v_relax_blob_active -Wl,-U,_sa2v_relax_blob_draw -lm -o $@   # weak refs (macOS needs -U)
# intro effect layer lines up with the Hor+ 3D (d3d9/sa2v_ws_overlay.c sa2v_ws_overlay_fit_quad)
$(BUILD)/test_ws_overlay_fit: tests/test_ws_overlay_fit.c d3d9/sa2v_ws_overlay.c d3d9/sa2v_d3d9.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined $(INC) tests/test_ws_overlay_fit.c d3d9/sa2v_ws_overlay.c -lm -o $@
# Light Dash on Triangle (native/sa2v_lightdash.c): decision logic on a fake guest memory image
$(BUILD)/test_lightdash: tests/test_lightdash.c native/sa2v_lightdash.c native/sa2v_lightdash.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined -DSA2V_LIGHTDASH_TEST -Inative tests/test_lightdash.c native/sa2v_lightdash.c -o $@
test-lightdash: $(BUILD)/test_lightdash
	$(BUILD)/test_lightdash
# Remapped-button hint text (native/sa2v_msgremap.c): rule engine on made-up strings; real files: tools/ui/check_msgremap.py
$(BUILD)/test_msgremap: tests/test_msgremap.c native/sa2v_msgremap.c native/sa2v_msgremap.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined -DSA2V_MSGREMAP_TEST -Inative tests/test_msgremap.c native/sa2v_msgremap.c -o $@
.PHONY: test-msgremap vita-msgremap
test-msgremap: $(BUILD)/test_msgremap
	$(BUILD)/test_msgremap
vita-msgremap:
	@mkdir -p $(BUILD)/vita
	$(VCC) $(WARN) -O2 -mcpu=cortex-a9 -mfloat-abi=hard -mfpu=neon -include "$(X87INC)/offsets_vita.h" -Inative -I"$(X87INC)" -c native/sa2v_msgremap.c -o $(BUILD)/vita/sa2v_msgremap.o
# Metal Sonic moves (native/sa2v_metalmoves.c): shield / spin decisions on a fake guest memory image + a frame model
$(BUILD)/test_metalmoves: tests/test_metalmoves.c native/sa2v_metalmoves.c native/sa2v_metalmoves.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined -DSA2V_METALMOVES_TEST -Inative tests/test_metalmoves.c native/sa2v_metalmoves.c -o $@
test-metalmoves: $(BUILD)/test_metalmoves
	$(BUILD)/test_metalmoves
# Modern Grinding + No Low Enemy Bounces (native/sa2v_hedgepanel.c): decisions on a fake guest memory image + frame models
$(BUILD)/test_hedgepanel: tests/test_hedgepanel.c native/sa2v_hedgepanel.c native/sa2v_hedgepanel.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined -DSA2V_HEDGEPANEL_TEST -Inative tests/test_hedgepanel.c native/sa2v_hedgepanel.c -o $@
test-hedgepanel: $(BUILD)/test_hedgepanel
	$(BUILD)/test_hedgepanel
# Shadow Teleport Homing (native/sa2v_homingtp.c): enemy rule + selection + teleport point on a synthetic guest memory image
$(BUILD)/test_homing_de: tests/test_homing_de.c native/sa2v_homingtp.c native/sa2v_homingtp.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined -DSA2V_HOMINGTP_TEST -Inative tests/test_homing_de.c native/sa2v_homingtp.c -lm -o $@
test-homing-de: $(BUILD)/test_homing_de
	$(BUILD)/test_homing_de
vita-homing-de:
	@mkdir -p $(BUILD)/vita
	$(VCC) $(WARN) -O2 -mcpu=cortex-a9 -mfloat-abi=hard -mfpu=neon -include "$(X87INC)/offsets_vita.h" -Inative -I"$(X87INC)" -c native/sa2v_homingtp.c -o $(BUILD)/vita/sa2v_homingtp.o
# Somersault Colour (native/sa2v_somersault.c, included by the test): make -C runtime test-somersault X87INC=<dir with offsets_host.h>
$(BUILD)/test_somersault: tests/test_somersault.c native/sa2v_somersault.c native/sa2v_somersault.h native/sa2v_options.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -std=gnu99 -g -O1 -fsanitize=address,undefined -Inative -I"$(X87INC)" tests/test_somersault.c -o $@
test-somersault: $(BUILD)/test_somersault
	$(BUILD)/test_somersault
# Ancient Light Colour (native/sa2v_alight.c, included by the test): make -C runtime test-alight X87INC=<dir with offsets_host.h>
$(BUILD)/test_alight: tests/test_alight.c native/sa2v_alight.c native/sa2v_alight.h native/sa2v_options.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -std=gnu99 -g -O1 -fsanitize=address,undefined -Inative -I"$(X87INC)" tests/test_alight.c -o $@
test-alight: $(BUILD)/test_alight
	$(BUILD)/test_alight
# Homing Reticle + teleport flash (native/sa2v_homingret.c, the file is included by the test with stubbed sprite calls); X87INC=<dir with offsets_host.h / offsets_vita.h>
$(BUILD)/test_homing_ret: tests/test_homing_ret.c native/sa2v_homingret.c native/sa2v_homingret.h native/sa2v_homingtp.c native/sa2v_homingtp.h native/sa2v_emerald.c
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -std=gnu99 -g -O1 -fsanitize=address,undefined -DSA2V_HOMINGTP_TEST -Inative -I"$(X87INC)" tests/test_homing_ret.c native/sa2v_homingtp.c native/sa2v_emerald.c -lm -o $@
test-homing-ret: $(BUILD)/test_homing_ret
	$(BUILD)/test_homing_ret
vita-homing-ret:
	@mkdir -p $(BUILD)/vita
	$(VCC) $(WARN) -O2 -mcpu=cortex-a9 -mfloat-abi=hard -mfpu=neon -include "$(X87INC)/offsets_vita.h" -Inative -I"$(X87INC)" -c native/sa2v_homingret.c -o $(BUILD)/vita/sa2v_homingret.o
	$(VCC) $(WARN) -O2 -mcpu=cortex-a9 -mfloat-abi=hard -mfpu=neon -include "$(X87INC)/offsets_vita.h" -Inative -I"$(X87INC)" -c native/sa2v_menu.c -o $(BUILD)/vita/sa2v_menu.o
vita-hedgepanel:
	@mkdir -p $(BUILD)/vita
	$(VCC) $(WARN) -O2 -mcpu=cortex-a9 -mfloat-abi=hard -mfpu=neon -DSA2V_HP_GRIND=1 -DSA2V_HP_BOUNCE=1 -include "$(X87INC)/offsets_vita.h" -Inative -I"$(X87INC)" -c native/sa2v_hedgepanel.c -o $(BUILD)/vita/sa2v_hedgepanel.o
# Frame Rate Auto (native/sa2v_fpsauto.c): scene class per GameMode / GameState / mini-event byte + the per-frame switch
$(BUILD)/test_fpsauto: tests/test_fpsauto.c native/sa2v_fpsauto.c native/sa2v_fpsauto.h native/sa2v_options.c native/sa2v_options.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined -Inative tests/test_fpsauto.c native/sa2v_fpsauto.c native/sa2v_options.c -o $@
test-trophies: $(BUILD)/test_trophies
	$(BUILD)/test_trophies
	python3 -I ../tools/trophies/test_make_trp.py
	python3 -I ../tools/trophies/make_trp.py --selfcheck-only ../build/trophies/SAVP00011_00/TROPHY.TRP > /dev/null 2>&1 || echo "(no built pack to re-check: run tools/trophies/make_trp.py)"
$(BUILD)/test_trophies: tests/test_trophies.c native/sa2v_trophies.c native/sa2v_trophies.h native/sa2v_trophy_id.h native/sa2v_options.c native/sa2v_options.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined -Inative tests/test_trophies.c native/sa2v_trophies.c native/sa2v_options.c -o $@
test-engsub: $(BUILD)/test_engsub
	$(BUILD)/test_engsub
$(BUILD)/test_engsub: tests/test_engsub.c native/sa2v_engsub.c native/sa2v_engsub.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined -Inative tests/test_engsub.c native/sa2v_engsub.c -o $@
test-jpstory: $(BUILD)/test_jpstory
	$(BUILD)/test_jpstory
$(BUILD)/test_jpstory: tests/test_jpstory.c native/sa2v_jpstory.c native/sa2v_jpstory.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined -Inative tests/test_jpstory.c native/sa2v_jpstory.c -o $@
test-fadefix: $(BUILD)/test_fadefix
	$(BUILD)/test_fadefix
$(BUILD)/test_fadefix: tests/test_fadefix.c native/sa2v_fadefix.c
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined -Inative tests/test_fadefix.c native/sa2v_fadefix.c -o $@
test-fpsauto: $(BUILD)/test_fpsauto
	$(BUILD)/test_fpsauto
# Event movies on the CRI clock (native/sa2v_fmvsync.h, task de26fmvsync): tick budget vs a reference model + mutants
$(BUILD)/test_fmvsync: tests/test_fmvsync.c native/sa2v_fmvsync.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined -Inative tests/test_fmvsync.c -o $@
test-fmvsync: $(BUILD)/test_fmvsync
	$(BUILD)/test_fmvsync
# Grind Input Fix (native/sa2v_grindfix.c): vanilla vs fixed stick stroke + the guest rewrite after a model of 0x441EF0
$(BUILD)/test_grindfix: tests/test_grindfix.c native/sa2v_grindfix.c native/sa2v_grindfix.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined -Inative tests/test_grindfix.c native/sa2v_grindfix.c -o $@
test-grindfix: $(BUILD)/test_grindfix
	$(BUILD)/test_grindfix
vita-grindfix:
	@mkdir -p $(BUILD)/vita
	$(VCC) $(WARN) -O2 -mcpu=cortex-a9 -mfloat-abi=hard -mfpu=neon -DSA2V_GF_WRAP=1 -Inative -c native/sa2v_grindfix.c -o $(BUILD)/vita/sa2v_grindfix.o
# Land block visibility union (native/sa2v_landblock.c, run.cfg land_block_union): block-map lookup vs a reference + union rules
$(BUILD)/test_landblock: tests/test_landblock.c native/sa2v_landblock.c native/sa2v_landblock.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined -DSA2V_LANDBLOCK_TEST -Inative tests/test_landblock.c native/sa2v_landblock.c -o $@
test-landblock: $(BUILD)/test_landblock
	$(BUILD)/test_landblock
# HUD toggle pop-ups (d3d9/sa2v_hud.c + native/sa2v_hudhide_game.c, Jast 2026-11-14): ARM compile check of the three files touched
vita-hudhide:
	@mkdir -p $(BUILD)/vita
	$(VCC) $(WARN) -O2 -mcpu=cortex-a9 -mfloat-abi=hard -mfpu=neon -include "$(X87INC)/offsets_vita.h" -Inative -I"$(X87INC)" -c native/sa2v_hudhide_game.c -o $(BUILD)/vita/sa2v_hudhide_game.o
	$(VCC) $(WARN) -std=gnu99 -O2 -mcpu=cortex-a9 -mfloat-abi=hard -mfpu=neon $(INC) -c d3d9/sa2v_hud.c -o $(BUILD)/vita/sa2v_hud.o
	$(VCC) $(WARN) -std=gnu99 -O2 -mcpu=cortex-a9 -mfloat-abi=hard -mfpu=neon -include "$(X87INC)/offsets_vita.h" $(INC) -c d3d9/sa2v_d3d9.c -o $(BUILD)/vita/sa2v_d3d9.o
# Chaos 0 costumes (native/sa2v_chaostex_game.c, as ChaosTextureFix.dll): ModelNum alias + second-pass draw filter
$(BUILD)/test_chaostex: tests/test_chaostex.c native/sa2v_chaostex_game.c
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined -DSA2V_CHAOSTEX_TEST -Inative tests/test_chaostex.c native/sa2v_chaostex_game.c -o $@
test-chaostex: $(BUILD)/test_chaostex
	$(BUILD)/test_chaostex
vita-chaostex:
	@mkdir -p $(BUILD)/vita
	$(VCC) $(WARN) -O2 -mcpu=cortex-a9 -mfloat-abi=hard -mfpu=neon -include "$(X87INC)/offsets_vita.h" -Inative -I"$(X87INC)" -c native/sa2v_chaostex_game.c -o $(BUILD)/vita/sa2v_chaostex_game.o
	$(VCC) $(WARN) -O2 -mcpu=cortex-a9 -mfloat-abi=hard -mfpu=neon -include "$(X87INC)/offsets_vita.h" -Inative -I"$(X87INC)" -c native/sa2v_wssky.c -o $(BUILD)/vita/sa2v_wssky.o
vita-landblock:
	@mkdir -p $(BUILD)/vita
	$(VCC) $(WARN) -O2 -mcpu=cortex-a9 -mfloat-abi=hard -mfpu=neon -include "$(X87INC)/offsets_vita.h" -Inative -I"$(X87INC)" -c native/sa2v_landblock.c -o $(BUILD)/vita/sa2v_landblock.o
# Upgrades follow the stage's hero (native/sa2v_xchar_upg.c): bit table for every player x owner x save x cheat + guest apply
$(BUILD)/test_xchar_upg: tests/test_xchar_upg.c native/sa2v_xchar_upg.c native/sa2v_xchar_upg.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined -DSA2V_XCHAR_UPG_TEST -Inative tests/test_xchar_upg.c native/sa2v_xchar_upg.c -o $@
test-xchar-upg: $(BUILD)/test_xchar_upg
	$(BUILD)/test_xchar_upg
vita-xchar-upg:
	@mkdir -p $(BUILD)/vita
	$(VCC) $(WARN) -O2 -mcpu=cortex-a9 -mfloat-abi=hard -mfpu=neon -include "$(X87INC)/offsets_vita.h" -Inative -I"$(X87INC)" -c native/sa2v_xchar_upg.c -o $(BUILD)/vita/sa2v_xchar_upg.o
# Game version "Sonic Adventure 2" = Battle DLC off (native/sa2v_nobattle.c): exe bytes + guest flag clear
$(BUILD)/test_nobattle: tests/test_nobattle.c native/sa2v_nobattle.c native/sa2v_nobattle.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined -DSA2V_NOBATTLE_TEST -Inative tests/test_nobattle.c native/sa2v_nobattle.c -o $@
test-nobattle: $(BUILD)/test_nobattle
	$(BUILD)/test_nobattle
vita-nobattle:
	@mkdir -p $(BUILD)/vita
	$(VCC) $(WARN) -O2 -mcpu=cortex-a9 -mfloat-abi=hard -mfpu=neon -Inative -c native/sa2v_nobattle.c -o $(BUILD)/vita/sa2v_nobattle.o
# Smoother Wall Collisions (native/sa2v_wallsmooth.c): velocity maths + guest-memory decision (glancing / head-on / off)
$(BUILD)/test_wallsmooth: tests/test_wallsmooth.c native/sa2v_wallsmooth.c native/sa2v_wallsmooth.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined -DSA2V_WALLSMOOTH_TEST -Inative tests/test_wallsmooth.c native/sa2v_wallsmooth.c -lm -o $@
test-wallsmooth: $(BUILD)/test_wallsmooth
	$(BUILD)/test_wallsmooth
vita-wallsmooth:
	@mkdir -p $(BUILD)/vita
	$(VCC) $(WARN) -O2 -mcpu=cortex-a9 -mfloat-abi=hard -mfpu=neon -DSA2V_WS_WRAP=1 -include "$(X87INC)/offsets_vita.h" -Inative -I"$(X87INC)" -c native/sa2v_wallsmooth.c -o $(BUILD)/vita/sa2v_wallsmooth.o
# Audio page volumes (native/sa2v_volume.c, GameBanana 381193 behaviour): gain / centibel maths, guest float scaling, voice-global store
.PHONY: test-volume vita-volume
$(BUILD)/test_volume: tests/test_volume.c native/sa2v_volume.c native/sa2v_volume.h native/sa2v_options.c native/sa2v_options.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined -Inative tests/test_volume.c native/sa2v_volume.c native/sa2v_options.c -lz -lm -o $@
test-volume: $(BUILD)/test_volume
	$(BUILD)/test_volume
# compile check of the guest wrappers sub_860460 / sub_82f8e0 (SA2V_VOLUME_HOOKS) for the Vita; linking needs the renamed bodies (CMake)
vita-volume:
	@mkdir -p $(BUILD)/vita
	$(VCC) $(WARN) -O2 -mcpu=cortex-a9 -mfloat-abi=hard -mfpu=neon -DSA2V_VOLUME_HOOKS=1 -Inative -I"$(X87INC)" -c native/sa2v_volume.c -o $(BUILD)/vita/sa2v_volume.o
# Show A-Rank Requirement (native/sa2v_arank.c): threshold lookup vs the exe's tables (read at test time) + formatting
ARANK_EXE ?= "/Users/jamal/Sonic Adventure 2 PS Vita/game-files/steam/sonic2app.exe.unpacked.exe"
ARANK_MSG ?= "/Users/jamal/Sonic Adventure 2 PS Vita/game-files/zip/Sonic Adventure 2/resource/gd_PC/Message/missione.prs"
$(BUILD)/test_arank: tests/test_arank.c native/sa2v_arank.c native/sa2v_arank.h native/sa2v_guestcall.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined -Inative -I../build/x87sem tests/test_arank.c native/sa2v_arank.c -o $@
$(BUILD)/test_musicqueue: tests/test_musicqueue.c native/sa2v_musicqueue.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined -Inative tests/test_musicqueue.c -o $@
test-musiclat: $(BUILD)/test_musiclat
	$(BUILD)/test_musiclat
$(BUILD)/test_musiclat: tests/test_musiclat.c native/sa2v_musiclat.c native/sa2v_musiclat.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined -DSA2V_MUSICLAT_NO_GLUE -Inative tests/test_musiclat.c native/sa2v_musiclat.c -o $@
test-adx-prewarm:
	@mkdir -p $(BUILD) $(BUILD)/adx_prewarm_tmp
	cc -std=gnu99 -O1 -g -Wall -Wno-unused-function -fsanitize=address,undefined $(INC) -o $(BUILD)/test_adx_prewarm tests/test_adx_prewarm.c files/sa2v_vfs.c platform/sa2v_fsb_posix.c platform/sa2v_plat_posix.c -lpthread
	$(BUILD)/test_adx_prewarm $(BUILD)/adx_prewarm_tmp
test-musicqueue: $(BUILD)/test_musicqueue
	$(BUILD)/test_musicqueue $(ARANK_EXE)
$(BUILD)/test_musicpick: tests/test_musicpick.c native/sa2v_musicpick.c native/sa2v_musicpick.h native/sa2v_musiclist.inc
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined -Inative tests/test_musicpick.c native/sa2v_musicpick.c native/sa2v_menutheme.c -o $@
$(BUILD)/test_cselui: tests/test_cselui.c native/sa2v_cselui.c native/sa2v_cselui.h native/sa2v_cselpack.h native/sa2v_boardpick.c native/sa2v_boardpick.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined -Inative tests/test_cselui.c native/sa2v_cselui.c native/sa2v_boardpick.c -lm -o $@
$(BUILD)/test_charpop: tests/test_charpop.c native/sa2v_charpop.c native/sa2v_charpop.h native/sa2v_cselui.c native/sa2v_cselui.h native/sa2v_boardpick.c native/sa2v_boardpick.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined -Inative tests/test_charpop.c native/sa2v_charpop.c native/sa2v_cselui.c native/sa2v_boardpick.c -lm -o $@
.PHONY: test-charpop
test-charpop: $(BUILD)/test_charpop
	SA2V_CSELUI_REG=../build/cselui/sa2v_cselui.reg SA2V_CHARPOP_REG=../build/charpop/sa2v_charpop.reg $(BUILD)/test_charpop
test-cselui: $(BUILD)/test_cselui
	SA2V_CSELUI_REG=../build/cselui/sa2v_cselui.reg $(BUILD)/test_cselui
# pt1205j S3d: the picker veil's pure parts (blur + tint, the PAK bytes, the capture cost); the PAK is compared with tools/ui/make_veil_pak.py's
# pt1205j shd_stage: the per-level shader list (gxm/sa2v_shd_stage.h) + the RAM table it fills (gxm/sa2v_shd_prefetch.h)
.PHONY: test-shd-stage
$(BUILD)/test_shd_stage: gxm/test_shd_stage.c gxm/sa2v_shd_stage.h gxm/sa2v_shd_prefetch.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -std=c11 -g -O1 -fsanitize=address,undefined -Igxm gxm/test_shd_stage.c -o $@
test-shd-stage: $(BUILD)/test_shd_stage
	@mkdir -p $(BUILD)/shd_stage_tmp && $(BUILD)/test_shd_stage $(BUILD)/shd_stage_tmp
$(BUILD)/test_veil: tests/test_veil.c native/sa2v_veil.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -D_POSIX_C_SOURCE=200809L -g -O1 -fsanitize=address,undefined -Inative tests/test_veil.c -o $@
.PHONY: test-veil
test-veil: $(BUILD)/test_veil
	python3 -I ../tools/ui/make_veil_pak.py --out $(BUILD)/py_veil.pak
	$(BUILD)/test_veil $(BUILD)/py_veil.pak
vita-cselui:
	@mkdir -p $(BUILD)/vita
	@set -e; for f in native/sa2v_cselui.c native/sa2v_cselui_game.c native/sa2v_charsel.c native/sa2v_boardpick.c native/sa2v_boardpick_game.c native/sa2v_raceboard.c native/sa2v_charpop.c native/sa2v_charpop_game.c; do echo "arm-vita-eabi-gcc -c $$f"; \
	  $(VCC) $(WARN) -O2 -mcpu=cortex-a9 -mfloat-abi=hard -mfpu=neon -include "$(X87INC)/offsets_vita.h" -Inative -I"$(X87INC)" -c $$f -o $(BUILD)/vita/csu_$$(basename $$f .c).o; done

$(BUILD)/test_musicui: tests/test_musicui.c native/sa2v_musicui.c native/sa2v_musicui.h native/sa2v_musicpack.h native/sa2v_musicpick.c native/sa2v_musicpick.h native/sa2v_musiclist.inc
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined -Inative tests/test_musicui.c native/sa2v_musicui.c native/sa2v_musicpick.c native/sa2v_menutheme.c -o $@
test-musicui: $(BUILD)/test_musicui
	SA2V_MUSICUI_REG=../build/musicui/sa2v_music.reg $(BUILD)/test_musicui
$(BUILD)/test_uizone: tests/test_uizone.c native/sa2v_uizone.c native/sa2v_uizone.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined -Inative tests/test_uizone.c native/sa2v_uizone.c -o $@
test-uizone: $(BUILD)/test_uizone
	$(BUILD)/test_uizone
test-musicpick: $(BUILD)/test_musicpick
	$(BUILD)/test_musicpick
$(BUILD)/test_menutheme: tests/test_menutheme.c native/sa2v_menutheme.c native/sa2v_menutheme.h native/sa2v_menutheme_list.inc
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined -Inative tests/test_menutheme.c native/sa2v_menutheme.c -o $@
test-menutheme: $(BUILD)/test_menutheme
	$(BUILD)/test_menutheme
$(BUILD)/test_music_shop: tests/test_music_shop.c native/sa2v_music_shop.c native/sa2v_musicpick.c native/sa2v_menutheme.c native/sa2v_music_shop.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined -DSA2V_MSHOP_HOST_TEST -Inative tests/test_music_shop.c native/sa2v_music_shop.c native/sa2v_musicpick.c native/sa2v_menutheme.c -o $@
test-music-shop: $(BUILD)/test_music_shop
	$(BUILD)/test_music_shop
test-arank: $(BUILD)/test_arank
	$(BUILD)/test_arank $(ARANK_EXE) $(ARANK_MSG)
vita-arank:
	@mkdir -p $(BUILD)/vita
	$(VCC) $(WARN) -O2 -mcpu=cortex-a9 -mfloat-abi=hard -mfpu=neon -Inative -I../build/x87sem -c native/sa2v_arank.c -o $(BUILD)/vita/sa2v_arank.o
# Boss special attack (native/sa2v_bossatk.c, docs/features/BOSS_SPECIAL_ATTACK.md): cast / cooldown / hit-window state logic
.PHONY: test-bossatk
$(BUILD)/test_bossatk: tests/test_bossatk.c native/sa2v_bossatk.c native/sa2v_bossatk.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined -DSA2V_BOSSATK_TEST -Inative tests/test_bossatk.c native/sa2v_bossatk.c -o $@
test-bossatk: $(BUILD)/test_bossatk
	$(BUILD)/test_bossatk
# Boss Select (native/sa2v_bosssel.c, docs/features/BOSS_SELECT_PLAN.md): list vs the exe's Boss Attack tables, selection state
.PHONY: test-bosssel vita-bosssel
$(BUILD)/test_bosssel: tests/test_bosssel.c native/sa2v_bosssel.c native/sa2v_bosssel.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined -Inative tests/test_bosssel.c native/sa2v_bosssel.c -o $@
test-bosssel: $(BUILD)/test_bosssel
	$(BUILD)/test_bosssel $(ARANK_EXE)
vita-bosssel:
	@mkdir -p $(BUILD)/vita
	$(VCC) $(WARN) -O2 -mcpu=cortex-a9 -mfloat-abi=hard -mfpu=neon -Inative -c native/sa2v_bosssel.c -o $(BUILD)/vita/sa2v_bosssel.o
	$(VCC) $(WARN) -O2 -mcpu=cortex-a9 -mfloat-abi=hard -mfpu=neon -include ../build/x87sem/offsets_vita.h -Inative -I../build/x87sem \
	  -c native/sa2v_bosssel_game.c -o $(BUILD)/vita/sa2v_bosssel_game.o
# Chao prizes (native/sa2v_chaoprize.c, docs/features/CHAO_PRIZES.md): table lookups vs rewards.py, consolation, ring clamp, Drive Power
.PHONY: test-chaoprize
$(BUILD)/test_chaoprize: tests/test_chaoprize.c native/sa2v_chaoprize.c native/sa2v_chaoprize.h native/sa2v_chaoprize_table.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined -Inative tests/test_chaoprize.c native/sa2v_chaoprize.c -o $@
test-chaoprize: $(BUILD)/test_chaoprize
	$(BUILD)/test_chaoprize
# Stage-entry / mini-event frame capture (native/sa2v_stageshot.c): trigger, skip / shots / log window, STAGESHOT line
.PHONY: test-stageshot
$(BUILD)/test_stageshot: tests/test_stageshot.c native/sa2v_stageshot.c native/sa2v_stageshot.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined -Inative tests/test_stageshot.c native/sa2v_stageshot.c -o $@
test-stageshot: $(BUILD)/test_stageshot
	$(BUILD)/test_stageshot
.PHONY: vita-stageshot
vita-stageshot:   # ARM compile check of the capture module and the GXM Present side (burst + frame hold)
	@mkdir -p $(BUILD)/vita
	$(VCC) $(WARN) -std=gnu99 -O2 -mcpu=cortex-a9 -mfloat-abi=hard -mfpu=neon -Inative -c native/sa2v_stageshot.c -o $(BUILD)/vita/sa2v_stageshot.o
	$(VCC) $(WARN) -std=gnu99 -Werror=format -O2 -mcpu=cortex-a9 -mfloat-abi=hard -mfpu=neon $(INC) -c gxm/sa2v_gfx_gxm.c -o $(BUILD)/vita/sa2v_gfx_gxm_ss.o

# Stage HUD life-icon guard (native/sa2v_lifeicon.c / .h): the Egg Golem data abort check on the icon's texture table entries
.PHONY: test-lifeicon
$(BUILD)/test_lifeicon: tests/test_lifeicon.c native/sa2v_lifeicon.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined -Inative tests/test_lifeicon.c -o $@
test-lifeicon: $(BUILD)/test_lifeicon
	$(BUILD)/test_lifeicon
# In-stage item row guard (native/sa2v_carryrow.c): non-finite slide floats repaired, stuck row logged once
.PHONY: test-carryrow
$(BUILD)/test_carryrow: tests/test_carryrow.c native/sa2v_carryrow.c native/sa2v_carryrow.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined -Inative tests/test_carryrow.c native/sa2v_carryrow.c -o $@
test-carryrow: $(BUILD)/test_carryrow
	$(BUILD)/test_carryrow
# PRIZE window layout (native/sa2v_prizeui.c): reg parse + layout on a synthetic region table
.PHONY: test-prizeui test-rewardui
$(BUILD)/test_prizeui: tests/test_prizeui.c native/sa2v_prizeui.c native/sa2v_prizeui.h native/sa2v_chaoprize.c native/sa2v_chaoprize.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined -Inative tests/test_prizeui.c native/sa2v_prizeui.c native/sa2v_chaoprize.c -lm -o $@
test-prizeui: $(BUILD)/test_prizeui
	$(BUILD)/test_prizeui
# special-costume shine (native/sa2v_shine.h, header only): timing, crop, ripple
.PHONY: test-shine
$(BUILD)/test_shine: tests/test_shine.c native/sa2v_shine.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -std=gnu99 -g -O1 -fsanitize=address,undefined -Inative tests/test_shine.c -lm -o $@
test-shine: $(BUILD)/test_shine
	$(BUILD)/test_shine
# UI reskin 2026-12-15 groundwork (native/sa2v_reskin.h, header only): geometry, A Slam stamp curve, sound-on-landing (docs/features/UI_RESKIN_1215.md)
.PHONY: test-reskin
$(BUILD)/test_reskin: tests/test_reskin.c native/sa2v_reskin.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -std=gnu99 -g -O1 -fsanitize=address,undefined -Inative tests/test_reskin.c -lm -o $@
test-reskin: $(BUILD)/test_reskin
	$(BUILD)/test_reskin
# music player CD spin groundwork (native/sa2v_discspin.h, header only; docs/features/MUSIC_REWARDS_1215.md)
.PHONY: test-discspin
$(BUILD)/test_discspin: tests/test_discspin.c native/sa2v_discspin.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -std=gnu99 -g -O1 -fsanitize=address,undefined -Inative tests/test_discspin.c -lm -o $@
test-discspin: $(BUILD)/test_discspin
	$(BUILD)/test_discspin
# Stage Select card vs the highlighted tile (native/sa2v_cardclear.h, header only; pt121 item 4)
.PHONY: test-cardclear
$(BUILD)/test_cardclear: tests/test_cardclear.c native/sa2v_cardclear.h native/sa2v_emerald.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -std=gnu99 -g -O1 -fsanitize=address,undefined -Inative tests/test_cardclear.c -lm -o $@
test-cardclear: $(BUILD)/test_cardclear
	$(BUILD)/test_cardclear
# Stage Select mission REWARD window layout (native/sa2v_rewardui.c)
$(BUILD)/test_rewardui: tests/test_rewardui.c native/sa2v_rewardui.c native/sa2v_rewardui.h native/sa2v_prizeui.c native/sa2v_chaoprize.c native/sa2v_shopui.c native/sa2v_shop.c native/sa2v_options.c native/sa2v_musicpick.c
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -std=gnu99 -g -O1 -fsanitize=address,undefined -Inative tests/test_rewardui.c native/sa2v_rewardui.c native/sa2v_prizeui.c native/sa2v_chaoprize.c native/sa2v_shopui.c native/sa2v_shop.c native/sa2v_options.c native/sa2v_musicpick.c -lz -lm -o $@
test-rewardui: $(BUILD)/test_rewardui
	$(BUILD)/test_rewardui
# Boss Attack select reward window layout + gate (native/sa2v_bossatkreward.c; Jast task 9, 2026-11-27)
.PHONY: test-bossatkreward
$(BUILD)/test_bossatkreward: tests/test_bossatkreward.c native/sa2v_bossatkreward.c native/sa2v_bossatkreward.h native/sa2v_rewardui.c native/sa2v_rewardui.h native/sa2v_prizeui.c native/sa2v_chaoprize.c native/sa2v_shopui.c native/sa2v_shop.c native/sa2v_options.c native/sa2v_options.h native/sa2v_musicpick.c
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -std=gnu99 -g -O1 -fsanitize=address,undefined -Inative tests/test_bossatkreward.c native/sa2v_bossatkreward.c native/sa2v_rewardui.c native/sa2v_prizeui.c native/sa2v_chaoprize.c native/sa2v_shopui.c native/sa2v_shop.c native/sa2v_options.c native/sa2v_musicpick.c -lz -lm -o $@
test-bossatkreward: $(BUILD)/test_bossatkreward
	$(BUILD)/test_bossatkreward
# Kart Race course-list reward window (native/sa2v_kartreward.c; pt28 T53)
.PHONY: test-kartreward
$(BUILD)/test_kartreward: tests/test_kartreward.c native/sa2v_kartreward.c native/sa2v_kartreward.h native/sa2v_bossatkreward.c native/sa2v_bossatkreward.h native/sa2v_rewardui.c native/sa2v_rewardui.h native/sa2v_prizeui.c native/sa2v_chaoprize.c native/sa2v_shopui.c native/sa2v_shop.c native/sa2v_options.c native/sa2v_options.h native/sa2v_musicpick.c
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -std=gnu99 -g -O1 -fsanitize=address,undefined -Inative tests/test_kartreward.c native/sa2v_kartreward.c native/sa2v_bossatkreward.c native/sa2v_rewardui.c native/sa2v_prizeui.c native/sa2v_chaoprize.c native/sa2v_shopui.c native/sa2v_shop.c native/sa2v_options.c native/sa2v_musicpick.c -lz -lm -o $@
test-kartreward: $(BUILD)/test_kartreward
	$(BUILD)/test_kartreward
# every costume / skin name fits its box at the menu's one fixed size (native/sa2v_skin_labels.h is the short-label table); baked shop labels: tools/shop/test_names.py
.PHONY: test-names
$(BUILD)/skin_names.txt: ../tools/skins/skin_table.py
	@mkdir -p $(BUILD)
	python3 -I -c "import sys; sys.path.insert(0, '../tools/skins'); import skin_table as t; [print(v['name']) for v in t.SKINS.values() if isinstance(v, dict)]; [print(v['name']) for k, v in t.all_stock()]" > $@
$(BUILD)/test_names: tests/test_names.c native/sa2v_skin_labels.h native/sa2v_costumeui.c native/sa2v_rewardui.c native/sa2v_prizeui.c native/sa2v_chaoprize.c native/sa2v_shop_game.c native/sa2v_shopui.c native/sa2v_shop.c native/sa2v_options.c native/sa2v_musicpick.c
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -std=gnu99 -g -O1 -fsanitize=address,undefined -DSA2V_SHOP_GAME_PURE_ONLY -Inative -I../build/x87sem tests/test_names.c native/sa2v_costumeui.c native/sa2v_rewardui.c native/sa2v_prizeui.c native/sa2v_chaoprize.c native/sa2v_shop_game.c native/sa2v_shopui.c native/sa2v_shop.c native/sa2v_options.c native/sa2v_musicpick.c -lz -lm -o $@
test-names: $(BUILD)/test_names $(BUILD)/skin_names.txt
	$(BUILD)/test_names
# vanilla gate (docs/VANILLA_AUDIT_20261127.md): sa2v_is_definitive() and the reviewed classic-version option defaults
.PHONY: test-vanilla-gate
$(BUILD)/test_vanilla_gate: tests/test_vanilla_gate.c native/sa2v_options.c native/sa2v_options.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -std=gnu99 -g -O1 -fsanitize=address,undefined -Inative tests/test_vanilla_gate.c native/sa2v_options.c -lm -o $@
test-vanilla-gate: $(BUILD)/test_vanilla_gate
	$(BUILD)/test_vanilla_gate
# title screen DEFINITIVE EDITION wording (native/sa2v_title_de.c): DE-only load/draw/free rules, logo call match; TITLE_DE_ANIM= checks the baked rectangle
.PHONY: test-title-de
TITLE_DE_ANIM ?= ../build/title-de-pt1205j/title_de_anim.h
$(BUILD)/test_title_de: tests/test_title_de.c native/sa2v_title_de.c native/sa2v_title_de.h native/sa2v_options.c native/sa2v_options.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -std=gnu99 -g -O1 -fsanitize=address,undefined -Inative -I$(X87INC) -DSA2V_TITLE_DE_TEST=1 tests/test_title_de.c native/sa2v_title_de.c native/sa2v_options.c -lm -o $@
test-title-de: $(BUILD)/test_title_de
	$(BUILD)/test_title_de $(TITLE_DE_ANIM)
# restyled GAME SETTINGS (native/sa2v_optscreen_gs.h): controls, scroll, incremental = full redraw. GSUI=path/gsui.pak also draws, GSSHOTS=dir writes pictures
.PHONY: test-optscreen-gs
test-optscreen-gs:
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -std=gnu99 -g -O2 -fsanitize=address,undefined -Inative -Itests tests/test_optscreen_gs.c native/sa2v_optscreen.c native/sa2v_optpack.c native/sa2v_options.c native/sa2v_credits.c native/sa2v_font_data.c -lm -o $(BUILD)/test_optscreen_gs
	$(BUILD)/test_optscreen_gs $(if $(strip $(GSUI)),"$(GSUI)") $(if $(strip $(GSSHOTS)),"$(GSSHOTS)")
# first-boot version picker (native/sa2v_firstboot.c): state machine, persistence rule, same preset as Game Settings; PNG renders with OUTDIR + art packs
.PHONY: test-firstboot
$(BUILD)/test_firstboot: tests/test_firstboot.c native/sa2v_firstboot.c native/sa2v_firstboot.h native/sa2v_optscreen.c native/sa2v_optscreen_gs.h native/sa2v_optpack.c native/sa2v_options.c native/sa2v_credits.c native/sa2v_font_data.c
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -std=gnu99 -g -O1 -fsanitize=address,undefined -Inative tests/test_firstboot.c native/sa2v_firstboot.c native/sa2v_optscreen.c native/sa2v_optpack.c native/sa2v_options.c native/sa2v_credits.c native/sa2v_font_data.c -lz -lm -o $@
test-firstboot: $(BUILD)/test_firstboot
	$(BUILD)/test_firstboot $(if $(strip $(FBSHOTS)),"$(FBSHOTS)")
# Extra Levels (native/sa2v_extralevels.c + _game.c, docs/features/EXTRA_LEVELS_PLAN.md): list, Green Hill shop gate,
# stage-select decisions, page; the glue on a fake guest memory; exe re-checks of every address it relies on
.PHONY: test-extralevels vita-extralevels
$(BUILD)/test_extralevels: tests/test_extralevels.c native/sa2v_extralevels.c native/sa2v_extralevels.h native/sa2v_extralevels_game.c native/sa2v_charpop.c native/sa2v_charpop_game.c native/sa2v_cselui.c native/sa2v_boardpick.c native/sa2v_extralevels_game.h native/sa2v_shop.c native/sa2v_shop.h native/sa2v_options.c native/sa2v_options.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -std=gnu99 -g -O1 -fsanitize=address,undefined -Inative -I$(X87INC) tests/test_extralevels.c native/sa2v_extralevels.c \
	  native/sa2v_extralevels_game.c native/sa2v_boardpick.c native/sa2v_shop.c native/sa2v_options.c native/sa2v_charpop.c native/sa2v_charpop_game.c native/sa2v_cselui.c -o $@
test-extralevels: $(BUILD)/test_extralevels
	$(BUILD)/test_extralevels $(ARANK_EXE)
vita-extralevels:
	@mkdir -p $(BUILD)/vita
	$(VCC) $(WARN) -O2 -mcpu=cortex-a9 -mfloat-abi=hard -mfpu=neon -Inative -c native/sa2v_extralevels.c -o $(BUILD)/vita/sa2v_extralevels.o
	$(VCC) $(WARN) -std=gnu99 -O2 -mcpu=cortex-a9 -mfloat-abi=hard -mfpu=neon -include $(X87INC)/offsets_vita.h -Inative -I$(X87INC) \
	  -c native/sa2v_extralevels_game.c -o $(BUILD)/vita/sa2v_extralevels_game.o
# Extra Stages ranks (native/sa2v_xlranks.c + _game.c): Downtown / Grind Race time ranks, last rank per save + character,
# the rank badges on the Extra Stages page; the glue on a fake guest memory
# best times on the Extra Stages / Boss Select pages (native/sa2v_besttime*.c, Jast 2026-12-03)
.PHONY: test-besttime
$(BUILD)/test_besttime: tests/test_besttime.c native/sa2v_besttime.c native/sa2v_besttime.h native/sa2v_besttime_game.c native/sa2v_besttime_game.h native/sa2v_extralevels.c
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -std=gnu99 -g -O1 -fsanitize=address,undefined -Inative -I$(X87INC) tests/test_besttime.c native/sa2v_besttime.c \
	  native/sa2v_besttime_game.c native/sa2v_extralevels.c -o $@
test-besttime: $(BUILD)/test_besttime
	$(BUILD)/test_besttime
.PHONY: test-xlranks vita-xlranks
$(BUILD)/test_xlranks: tests/test_xlranks.c native/sa2v_xlranks.c native/sa2v_xlranks.h native/sa2v_xlranks_game.c native/sa2v_xlranks_game.h native/sa2v_extralevels.c native/sa2v_extralevels.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -std=gnu99 -g -O1 -fsanitize=address,undefined -Inative -I$(X87INC) tests/test_xlranks.c native/sa2v_xlranks.c \
	  native/sa2v_xlranks_game.c native/sa2v_extralevels.c -o $@
test-xlranks: $(BUILD)/test_xlranks
	$(BUILD)/test_xlranks
vita-xlranks:
	@mkdir -p $(BUILD)/vita
	$(VCC) $(WARN) -O2 -mcpu=cortex-a9 -mfloat-abi=hard -mfpu=neon -Inative -c native/sa2v_xlranks.c -o $(BUILD)/vita/sa2v_xlranks.o
	$(VCC) $(WARN) -std=gnu99 -O2 -mcpu=cortex-a9 -mfloat-abi=hard -mfpu=neon -include $(X87INC)/offsets_vita.h -Inative -I$(X87INC) \
	  -c native/sa2v_xlranks_game.c -o $(BUILD)/vita/sa2v_xlranks_game.o
# Custom stage loader (native/sa2v_stageload.c, docs/features/CUSTOM_STAGES.md): synthetic blob + the blobs made by
# tools/stages/make_stage_blob.py (game-derived, under build/stages/<id>, never in git; missing ones are skipped)
STAGE_BLOBS ?= ../build/stages/148604 ../build/stages/148628
.PHONY: test-stageload vita-stageload
$(BUILD)/test_stageload: tests/test_stageload.c native/sa2v_stageload.c native/sa2v_stageload.h native/sa2v_guestcall.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -std=gnu99 -g -O1 -fsanitize=address,undefined -Inative -I$(X87INC) tests/test_stageload.c native/sa2v_stageload.c -o $@
test-stageload: $(BUILD)/test_stageload
	$(BUILD)/test_stageload $(STAGE_BLOBS)
vita-stageload:
	@mkdir -p $(BUILD)/vita
	$(VCC) $(WARN) -std=gnu99 -O2 -mcpu=cortex-a9 -mfloat-abi=hard -mfpu=neon -Inative -I$(X87INC) -c native/sa2v_stageload.c -o $(BUILD)/vita/sa2v_stageload.o
# Chunk custom land (native/sa2v_cnkland.c, CUSTOM_STAGES.md section 8): pure parts + the glue on the Emerald Coast
# chunk blob (build/stages/148604-cnk, make_stage_blob.py --keep-chunk --cnk; skipped when missing)
CNK_BLOB ?= ../build/stages/148604-cnk ../build/stages/304650-cnk ../build/stages/48934-cnk card=../build/stages-card/304650 card=../build/stages-card/48934
.PHONY: test-cnkland vita-cnkland
$(BUILD)/test_cnkland: tests/test_cnkland.c native/sa2v_cnkland.c native/sa2v_cnkland.h native/sa2v_stageload.c native/sa2v_stageload.h native/sa2v_guestcall.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -std=gnu99 -g -O1 -fsanitize=address,undefined -Inative -I$(X87INC) tests/test_cnkland.c native/sa2v_cnkland.c native/sa2v_stageload.c -lm -o $@
test-cnkland: $(BUILD)/test_cnkland
	$(BUILD)/test_cnkland $(CNK_BLOB)
vita-cnkland:
	@mkdir -p $(BUILD)/vita
	$(VCC) $(WARN) -std=gnu99 -O2 -mcpu=cortex-a9 -mfloat-abi=hard -mfpu=neon -Inative -I$(X87INC) -c native/sa2v_cnkland.c -o $(BUILD)/vita/sa2v_cnkland.o
# Upgrade models shown / hidden (native/sa2v_upgradevis.c, Definitive feature 5): masks, begin/end, toggle, upgvis.* keys
.PHONY: test-upgradevis vita-upgradevis
$(BUILD)/test_upgradevis: tests/test_upgradevis.c native/sa2v_upgradevis.c native/sa2v_upgradevis.h native/sa2v_options.c native/sa2v_options.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined -DSA2V_UPGRADEVIS_TEST -Inative tests/test_upgradevis.c native/sa2v_upgradevis.c native/sa2v_options.c -o $@
test-upgradevis: $(BUILD)/test_upgradevis
	$(BUILD)/test_upgradevis
vita-upgradevis:
	@mkdir -p $(BUILD)/vita
	@set -e; for f in native/sa2v_upgradevis.c native/sa2v_options.c native/sa2v_skinmenu.c; do echo "arm-vita-eabi-gcc -c $$f"; \
	  $(VCC) $(WARN) -O2 -mcpu=cortex-a9 -mfloat-abi=hard -mfpu=neon -DSA2V_UPV_WRAPPERS -include "$(X87INC)/offsets_vita.h" -Inative -I"$(X87INC)" -c $$f -o $(BUILD)/vita/upv_$$(basename $$f .c).o; done
# X87INC=<dir with offsets_vita.h> when the worktree has no build/x87sem/offsets_vita.h
X87INC ?= ../build/x87sem
# Skins: voice-bank redirect rules + live-swap reload gate (native/sa2v_skins.c, docs/SKINS.md "Voice banks"); dead_strip drops
# the translated-code references (as tools/test_native_menus.sh does for the texture-overlay test)
.PHONY: test-skins-voice test-skins-preview vita-skins
$(BUILD)/test_skins_voice: tests/test_skins_voice.c native/sa2v_skins.c native/sa2v_skins.h tests/stub_skins_link.c
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -ffunction-sections -fdata-sections -fsanitize=address,undefined -Inative -I"$(X87INC)" -Wl,-dead_strip \
	  tests/test_skins_voice.c native/sa2v_skins.c tests/stub_skins_link.c -o $@
test-skins-voice: $(BUILD)/test_skins_voice
	$(BUILD)/test_skins_voice
$(BUILD)/test_skins_preview: tests/test_skins_preview.c native/sa2v_skins.c native/sa2v_skins.h tests/stub_skins_link.c
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -ffunction-sections -fdata-sections -fsanitize=address,undefined -Inative -I"$(X87INC)" -Wl,-dead_strip \
	  tests/test_skins_preview.c native/sa2v_skins.c tests/stub_skins_link.c -o $@
test-skins-preview: $(BUILD)/test_skins_preview
	$(BUILD)/test_skins_preview
.PHONY: test-skins-event
$(BUILD)/test_skins_event: tests/test_skins_event.c native/sa2v_skins.c native/sa2v_skins.h tests/stub_skins_link.c
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -ffunction-sections -fdata-sections -fsanitize=address,undefined -Inative -I"$(X87INC)" -Wl,-dead_strip \
	  tests/test_skins_event.c native/sa2v_skins.c tests/stub_skins_link.c -o $@
test-skins-event: $(BUILD)/test_skins_event
	$(BUILD)/test_skins_event
.PHONY: test-skins-costume
$(BUILD)/test_skins_costume: tests/test_skins_costume.c native/sa2v_skins.c native/sa2v_skins.h tests/stub_skins_link.c
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -ffunction-sections -fdata-sections -fsanitize=address,undefined -Inative -I"$(X87INC)" -Wl,-dead_strip \
	  tests/test_skins_costume.c native/sa2v_skins.c tests/stub_skins_link.c -o $@
test-skins-costume: $(BUILD)/test_skins_costume
	$(BUILD)/test_skins_costume
.PHONY: test-skins-voiceover
$(BUILD)/test_voiceover: tests/test_voiceover.c native/sa2v_voiceover.c native/sa2v_voiceover.h files/sa2v_vfs.c files/sa2v_vfs.h platform/sa2v_fsb_posix.c
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined -pthread -Inative -Ifiles -Iimports -I"$(X87INC)" -Wl,-dead_strip \
	  tests/test_voiceover.c native/sa2v_voiceover.c files/sa2v_vfs.c platform/sa2v_fsb_posix.c -o $@
test-skins-voiceover: $(BUILD)/test_voiceover
	cd .. && python3 -I tools/skins/test_afs_overlay.py runtime/$(BUILD)/voiceover_test
	$(BUILD)/test_voiceover $(BUILD)/voiceover_test
.PHONY: test-skins-metal-efftex
$(BUILD)/test_skins_metal_efftex: tests/test_skins_metal_efftex.c native/sa2v_skins.c native/sa2v_skins.h tests/stub_skins_link.c
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -ffunction-sections -fdata-sections -fsanitize=address,undefined -Inative -I"$(X87INC)" -Wl,-dead_strip \
	  tests/test_skins_metal_efftex.c native/sa2v_skins.c tests/stub_skins_link.c -o $@
test-skins-metal-efftex: $(BUILD)/test_skins_metal_efftex
	$(BUILD)/test_skins_metal_efftex
.PHONY: test-glow-load
$(BUILD)/test_glow_load: tests/test_glow_load.c native/sa2v_skins.c native/sa2v_skins.h tests/stub_skins_link.c
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -ffunction-sections -fdata-sections -fsanitize=address,undefined -Inative -I"$(X87INC)" -Wl,-dead_strip \
	  tests/test_glow_load.c native/sa2v_skins.c tests/stub_skins_link.c -o $@
test-glow-load: $(BUILD)/test_glow_load
	$(BUILD)/test_glow_load
vita-skins:
	@mkdir -p $(BUILD)/vita
	@set -e; for f in native/sa2v_skins.c native/sa2v_skinmenu.c native/sa2v_voiceover.c; do echo "arm-vita-eabi-gcc -c $$f"; \
	  $(VCC) $(WARN) -O2 -mcpu=cortex-a9 -mfloat-abi=hard -mfpu=neon -include "$(X87INC)/offsets_vita.h" -Inative -Iimports -Ifiles -I"$(X87INC)" -c $$f -o $(BUILD)/vita/skins_$$(basename $$f .c).o; done
# SA2 presentation packs: registration order, option filter, narrow banned() exemption (native/sa2v_presentation.c + sa2v_skins.c)
.PHONY: test-presentation vita-presentation
$(BUILD)/test_presentation: tests/test_presentation.c native/sa2v_presentation.c native/sa2v_presentation.h native/sa2v_skins.c native/sa2v_skins.h tests/stub_skins_link.c
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -ffunction-sections -fdata-sections -fsanitize=address,undefined -Inative -I"$(X87INC)" -Wl,-dead_strip \
	  tests/test_presentation.c native/sa2v_presentation.c native/sa2v_skins.c tests/stub_skins_link.c -o $@
test-presentation: $(BUILD)/test_presentation
	$(BUILD)/test_presentation
vita-presentation:
	@mkdir -p $(BUILD)/vita
	@set -e; for f in native/sa2v_presentation.c native/sa2v_skins.c native/sa2v_mods.c; do echo "arm-vita-eabi-gcc -c $$f"; \
	  $(VCC) $(WARN) -O2 -mcpu=cortex-a9 -mfloat-abi=hard -mfpu=neon -include "$(X87INC)/offsets_vita.h" -Inative -I"$(X87INC)" -c $$f -o $(BUILD)/vita/pres_$$(basename $$f .c).o; done
# Super form extras (native/sa2v_super.c "extras": flight, boost, Chaos Control, water running): pure state logic
$(BUILD)/test_super_extras: tests/test_super_extras.c native/sa2v_super.c native/sa2v_super.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined -DSA2V_SUPER_TEST -Inative tests/test_super_extras.c native/sa2v_super.c -o $@
test-super-extras: $(BUILD)/test_super_extras $(BUILD)/test_super_feet
	$(BUILD)/test_super_extras
	$(BUILD)/test_super_feet --self
$(BUILD)/test_super_feet: tests/test_super_feet.c native/sa2v_super.c native/sa2v_super.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined -DSA2V_SUPER_TEST -Inative tests/test_super_feet.c native/sa2v_super.c -o $@ -lm
vita-super:
	@mkdir -p $(BUILD)/vita
	$(VCC) $(WARN) -O2 -mcpu=cortex-a9 -mfloat-abi=hard -mfpu=neon -include "$(X87INC)/offsets_vita.h" -Inative -I"$(X87INC)" -c native/sa2v_super.c -o $(BUILD)/vita/sa2v_super.o
vita-lightdash:
	@mkdir -p $(BUILD)/vita
	$(VCC) $(WARN) -O2 -mcpu=cortex-a9 -mfloat-abi=hard -mfpu=neon -include "$(X87INC)/offsets_vita.h" -Inative -I"$(X87INC)" -c native/sa2v_lightdash.c -o $(BUILD)/vita/sa2v_lightdash.o
vita-metalmoves:
	@mkdir -p $(BUILD)/vita
	$(VCC) $(WARN) -O2 -mcpu=cortex-a9 -mfloat-abi=hard -mfpu=neon -include "$(X87INC)/offsets_vita.h" -Inative -I"$(X87INC)" -c native/sa2v_metalmoves.c -o $(BUILD)/vita/sa2v_metalmoves.o
# Emblem Shop foundation (native/sa2v_shop.c): wallet, purchases, save copies, interrupted writes
$(BUILD)/test_shop: tests/test_shop.c native/sa2v_shop.c native/sa2v_options.c native/sa2v_shop.h native/sa2v_options.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -std=gnu99 -g -O1 -fsanitize=address,undefined -Inative tests/test_shop.c native/sa2v_shop.c native/sa2v_options.c -o $@
test-shop: $(BUILD)/test_shop
	$(BUILD)/test_shop
# Costume selector (native/sa2v_costumeui.c state machine + draw list; native/sa2v_skinmenu.c adapter, end to end on a fake guest)
.PHONY: test-costumeui vita-costumeui
$(BUILD)/test_costumeui: tests/test_costumeui.c native/sa2v_costumeui.c native/sa2v_costumeui.h native/sa2v_costume_atlas.h native/sa2v_shop_game.c native/sa2v_shopui.c native/sa2v_shop.c native/sa2v_options.c
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -std=gnu99 -g -O1 -fsanitize=address,undefined -DSA2V_SHOP_GAME_PURE_ONLY -Inative -I../build/x87sem tests/test_costumeui.c native/sa2v_costumeui.c native/sa2v_shop_game.c native/sa2v_shopui.c native/sa2v_shop.c native/sa2v_options.c -lz -lm -o $@
$(BUILD)/test_native_costume: tests/test_native_costume.c native/sa2v_costumeui.c native/sa2v_skinmenu.c native/sa2v_costume_atlas.h native/sa2v_shop_game.c native/sa2v_shopui.c native/sa2v_shop.c native/sa2v_options.c
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -std=gnu99 -g -O1 -fsanitize=address,undefined -DSA2V_SHOP_GAME_PURE_ONLY -Inative -I../build/x87sem tests/test_native_costume.c native/sa2v_shop_game.c native/sa2v_shopui.c native/sa2v_shop.c native/sa2v_options.c -lz -lm -o $@
test-costumeui: $(BUILD)/test_costumeui $(BUILD)/test_native_costume
	$(BUILD)/test_costumeui
	$(BUILD)/test_native_costume
vita-costumeui:
	@mkdir -p $(BUILD)/vita
	@set -e; for f in native/sa2v_costumeui.c native/sa2v_skinmenu.c native/sa2v_shop_game.c; do echo "arm-vita-eabi-gcc -c $$f"; \
	  $(VCC) $(WARN) -O2 -mcpu=cortex-a9 -mfloat-abi=hard -mfpu=neon -include "$(X87INC)/offsets_vita.h" -Inative -I"$(X87INC)" -c $$f -o $(BUILD)/vita/cui_$$(basename $$f .c).o; done
# Emblem Shop screen (native/sa2v_shopui.c): state machine + draw list; renders build/shopui/shopui_*.png from the
# baked pack (python3 -I tools/shop/make_shop_pak.py) when it exists. SHOPUI_PACK = another pack dir.
$(BUILD)/test_shopui: tests/test_shopui.c native/sa2v_shopui.c native/sa2v_shop.c native/sa2v_options.c native/sa2v_shopui.h native/sa2v_shop.h native/sa2v_options.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -std=gnu99 -g -O1 -fsanitize=address,undefined -Inative tests/test_shopui.c native/sa2v_shopui.c native/sa2v_shop.c native/sa2v_options.c -lz -o $@
test-shopui: $(BUILD)/test_shopui
	$(BUILD)/test_shopui $(if $(strip $(SHOPUI_PACK)),"$(SHOPUI_PACK)",../build/shopui)
# Emblem Shop game adapter, pure parts (native/sa2v_shop_game.c with SA2V_SHOP_GAME_PURE_ONLY): mapping, cap, slot
$(BUILD)/test_shop_game: tests/test_shop_game.c native/sa2v_shop_game.c native/sa2v_shopui.c native/sa2v_shop.c native/sa2v_options.c native/sa2v_shop_game.h native/sa2v_shopui.h native/sa2v_shop.h native/sa2v_options.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -std=gnu99 -g -O1 -fsanitize=address,undefined -DSA2V_SHOP_GAME_PURE_ONLY -Inative -I../build/x87sem tests/test_shop_game.c native/sa2v_shop_game.c native/sa2v_shopui.c native/sa2v_shop.c native/sa2v_options.c -lz -lm -o $@
test-shop-game: $(BUILD)/test_shop_game
	$(BUILD)/test_shop_game $(if $(strip $(SHOPUI_PACK)),"$(SHOPUI_PACK)",../build/shopui)
# Emblem Shop unlock notifications, pure parts (native/sa2v_shopnotify.c with SA2V_SHOPNOTIFY_PURE_ONLY): once per
# milestone, persisted, nothing when the switch is off, shown only on an idle main menu
$(BUILD)/test_shopnotify: tests/test_shopnotify.c native/sa2v_shopnotify.c native/sa2v_shop.c native/sa2v_options.c native/sa2v_shopnotify.h native/sa2v_shop.h native/sa2v_options.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -std=gnu99 -g -O1 -fsanitize=address,undefined -DSA2V_SHOPNOTIFY_PURE_ONLY -Inative tests/test_shopnotify.c native/sa2v_shopnotify.c native/sa2v_shop.c native/sa2v_options.c -o $@
test-shopnotify: $(BUILD)/test_shopnotify
	$(BUILD)/test_shopnotify
# shared emblem cue for every notification: pure debounce (native/sa2v_notifysnd.c)
$(BUILD)/test_notifysnd: tests/test_notifysnd.c native/sa2v_notifysnd.c native/sa2v_notifysnd.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -std=gnu99 -g -O1 -fsanitize=address,undefined -DSA2V_NOTIFYSND_PURE_ONLY -Inative tests/test_notifysnd.c native/sa2v_notifysnd.c -o $@
test-notifysnd: $(BUILD)/test_notifysnd
	$(BUILD)/test_notifysnd
# host timing of one GAME SETTINGS redraw with the real art pack (tests/bench_optscreen.c); OPTSHOTS=dir writes PNGs
bench-optscreen:
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -O2 -Inative -Itests tests/bench_optscreen.c native/sa2v_optscreen.c native/sa2v_options.c native/sa2v_font_data.c native/sa2v_optpack.c native/sa2v_credits.c -lm -o $(BUILD)/bench_optscreen
	$(BUILD)/bench_optscreen "$(or $(OPTPACK),../build/optpack/optscreen.pak)" $(OPTSHOTS)
test-optscreen: $(BUILD)/test_optscreen
	$(BUILD)/test_optscreen $(if $(strip $(OPTSHOTS)),"$(OPTSHOTS)")

# run.cfg skin_cycle helpers (costume order, per-segment frame statistics).
$(BUILD)/test_skincycle: tests/test_skincycle.c native/sa2v_skincycle.h native/sa2v_options.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -std=gnu99 -g -O1 -fsanitize=address,undefined $(INC) tests/test_skincycle.c -lm -o $@
test-skincycle: $(BUILD)/test_skincycle
	$(BUILD)/test_skincycle

# Isolated H1 mech-gauge placement regression, independent of the broad runtime/audio suite.
$(BUILD)/test_hud_h1: tests/test_hud_h1.c d3d9/sa2v_hud.c d3d9/sa2v_d3d9.h com/sa2v_com.h native/sa2v_packet.h d3d9/sa2v_gfx_fill.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -std=gnu99 -g -O1 -fsanitize=address,undefined $(INC) tests/test_hud_h1.c d3d9/sa2v_hud.c -lm -Wl,-U,_sa2v_hud_hide_life_digits -o $@   # weak ref (macOS needs -U)
test-hud-h1: $(BUILD)/test_hud_h1
	$(BUILD)/test_hud_h1

# Compact pause menu regressions, including Help & Options text and K11 subtitle suppression.
.PHONY: test-native-pause
$(BUILD)/test_native_pause: tests/test_native_pause.c native/sa2v_skinmenu.c native/sa2v_skinmenu.h native/sa2v_costumeui.c native/sa2v_costumeui.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -std=gnu99 -g -O1 -ffunction-sections -fdata-sections -Wl,-dead_strip -fsanitize=address,undefined -Inative -I$(X87INC) tests/test_native_pause.c -o $@
test-native-pause: $(BUILD)/test_native_pause
	$(BUILD)/test_native_pause
vita-optscreen:
	@mkdir -p $(BUILD)/vita
	@set -e; for f in native/sa2v_optscreen.c native/sa2v_font_data.c native/sa2v_optpack.c native/sa2v_credits.c native/sa2v_optaudio.c; do echo "arm-vita-eabi-gcc -c $$f"; \
	  $(VCC) $(WARN) -O2 -mcpu=cortex-a9 -mfloat-abi=hard -mfpu=neon -Inative -c $$f -o $(BUILD)/vita/$$(basename $$f .c).o; done
# pre-boot screen sounds (native/sa2v_optaudio.c core: ADX decoder vs a float reference, loop, mixer, fade). With the
# baked pack (tools/ui/make_optscreen_audio.py ... build/optaudio) also checks the real advsng_3 decode and loop jump.
.PHONY: test-optaudio
OPTAUDIO_DIR ?= ../build/optaudio
$(BUILD)/test_optaudio: tests/test_optaudio.c native/sa2v_optaudio.c native/sa2v_optaudio.h native/sa2v_optscreen.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -std=gnu99 -g -O1 -fsanitize=address,undefined -Inative tests/test_optaudio.c native/sa2v_optaudio.c -lm -o $@
test-optaudio: $(BUILD)/test_optaudio
	$(BUILD)/test_optaudio "$(OPTAUDIO_DIR)/optscreen_audio.bin" "$(OPTAUDIO_DIR)/music_ref.pcm"

HOSTP  := tests/host_int1_stubs.c platform/sa2v_clock_posix.c platform/sa2v_plat_posix.c platform/sa2v_fsb_posix.c platform/sa2v_pad_posix.c
VITAP  := platform/sa2v_clock_vita.c platform/sa2v_plat_vita.c platform/sa2v_fsb_vita.c platform/sa2v_pad_vita.c
TESTS  := tests/test_runtime.c
TESTINC := tests/test_sched.inc tests/test_files.inc tests/test_ui.inc tests/test_audio.inc tests/test_d3d9.inc d3d9/sa2v_d3d9.h d3d9/sa2v_d3d9_int.h d3d9/sa2v_rec_rules.inc
TESTINC += d3d9/sa2v_upload_cache.h d3d9/sa2v_d3d9_int.h
VITAP  += audio/sa2v_audio_vita.c
$(BUILD)/test_runtime: $(SRCS) $(HOSTP) $(TESTS) $(TESTINC) imports/sa2v_rt.h sched/sa2v_sched.h files/sa2v_vfs.h com/sa2v_com.h window/sa2v_window.h input/sa2v_input.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined -pthread $(INC) $(SRCS) $(HOSTP) $(TESTS) -Wl,-U,_sa2v_hud_hidden -Wl,-U,_sa2v_movie_native_active -Wl,-U,_sa2v_skinmenu_open -Wl,-U,_sa2v_skinmenu_drawing -Wl,-U,_sa2v_relax_shadow_res -Wl,-U,_sa2v_relax_shadow_res_n -Wl,-U,_sa2v_ncx_poison_hit -Wl,-U,_sa2v_ncx_poison_word -Wl,-U,_sa2v_s2_frame -Wl,-U,_sa2v_d1_wlog -Wl,-U,_sa2v_d1_wsrc -Wl,-U,_sa2v_d1_wv -Wl,-undefined,dynamic_lookup -o $@   # weak refs (macOS needs -U); dynamic_lookup (ce60-offload 2026-12-05): the suite no longer linked (sa2v_cmfill_*, sa2v_files_log, sa2v_rv2_* ... from newer files)

# ThreadSanitizer build of the same suite (own-core mode, rl_fast): expect 0 warnings
$(BUILD)/tsan_runtime: $(SRCS) $(HOSTP) $(TESTS) $(TESTINC) imports/sa2v_rt.h sched/sa2v_sched.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=thread -pthread $(INC) $(SRCS) $(HOSTP) $(TESTS) -o $@
tsan-runtime: $(BUILD)/tsan_runtime
	TSAN_OPTIONS=halt_on_error=0 $(BUILD)/tsan_runtime

vita:
	@mkdir -p $(BUILD)/vita
	@set -e; for f in $(SRCS) $(VITAP); do \
	  echo "arm-vita-eabi-gcc -c $$f"; \
	  $(VCC) $(WARN) -O2 -mcpu=cortex-a9 -mfloat-abi=hard -mfpu=neon $(INC) -c $$f -o $(BUILD)/vita/$$(basename $$f .c).o; \
	done; echo "VITA COMPILE OK: $$(echo $(SRCS) $(VITAP) | wc -w | tr -d ' ') files"

# GXM submission thread (gxm/sa2v_gfx_thread.c): direct vs threaded call digests; GT_TRACE=file.btrace.gz adds a recorded game trace
GTSRC  := tests/test_gfx_thread.c gxm/sa2v_gfx_thread.c d3d9/sa2v_gfx_tap.c gxm/sa2v_gfx_gxm.c platform/sa2v_plat_posix.c tests/nce_hostt_stub.c
GTDEP  := $(GTSRC) gxm/sa2v_gfx_thread.h d3d9/sa2v_gfx_tap.h d3d9/sa2v_d3d9.h
$(BUILD)/test_gfx_thread: $(GTDEP)
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined -pthread $(INC) $(GTSRC) -o $@
$(BUILD)/tsan_gfx_thread: $(GTDEP)
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=thread -pthread $(INC) $(GTSRC) -o $@
test-gfx-thread: $(BUILD)/test_gfx_thread
	$(BUILD)/test_gfx_thread $(GT_TRACE)
tsan-gfx-thread: $(BUILD)/tsan_gfx_thread
	TSAN_OPTIONS=halt_on_error=1 $(BUILD)/tsan_gfx_thread $(GT_TRACE)

# Phase 2 Stage 2a verification (H-C): table V flip tests F1-F17 + C1-C5 coherence verify on the real front end with the
# resolved-state hash backend (d3d9/sa2v_gfx_record.c); work/phase2/hc/RESULT.md
PKSRC  := tests/test_packet.c
$(BUILD)/test_packet: $(SRCS) $(HOSTP) $(PKSRC) d3d9/sa2v_gfx_tap.h d3d9/sa2v_d3d9.h native/sa2v_packet.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined -pthread $(INC) -Inative $(SRCS) $(HOSTP) $(PKSRC) -Wl,-U,_sa2v_hud_hidden -Wl,-U,_sa2v_movie_native_active -Wl,-U,_sa2v_skinmenu_open -Wl,-U,_sa2v_skinmenu_drawing -Wl,-U,_sa2v_relax_shadow_res -Wl,-U,_sa2v_relax_shadow_res_n -Wl,-U,_sa2v_ncx_poison_hit -Wl,-U,_sa2v_ncx_poison_word -Wl,-U,_sa2v_s2_frame -Wl,-U,_sa2v_d1_wlog -Wl,-U,_sa2v_d1_wsrc -Wl,-U,_sa2v_d1_wv -o $@
test-packet: $(BUILD)/test_packet
	$(BUILD)/test_packet
# Phase 2 packet engine unit checks (H-A): native/sa2v_packet_engine.h alone
$(BUILD)/test_pkt_engine: tests/test_pkt_engine.c native/sa2v_packet_engine.h native/sa2v_packet.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined -Inative tests/test_pkt_engine.c -o $@
test-pkt-engine: $(BUILD)/test_pkt_engine
	$(BUILD)/test_pkt_engine
# skin_job (native/sa2v_skinjob.c): the real natives sub_42ed60 / sub_42ef90 with skin_job 0 vs 1 (split with the real vtx worker) vs 2 (verify), bit for bit
SJSRC := tests/test_skinjob.c tests/vj_stubs.c native/sa2v_skinjob.c native/sa2v_vtxjob.c native/sa2v_chunkpkt.c gxm/sa2v_gfx_thread.c platform/sa2v_plat_posix.c
SJNAT := native/sa2v_native_ninja.c native/sa2v_native_ninja2.c native/sa2v_shadownat.c native/sa2v_skinjob.h
$(BUILD)/sj_nat.o: $(SJNAT)
	@mkdir -p $(BUILD)
	$(CC) -O1 -w -g $(INC) -Inative -c native/sa2v_native_ninja.c -o $@.n1.o
	$(CC) -O1 -w -g $(INC) -Inative -c native/sa2v_native_ninja2.c -o $@.n2.o
	$(CC) -O1 -w -g $(INC) -Inative -c native/sa2v_shadownat.c -o $@.n3.o
	ld -r $@.n1.o $@.n2.o $@.n3.o -o $@
	nm -u $@ | sed -n 's/^_\(sub_[0-9a-f]*\)$$/\1/p' | awk '{print "void *"$$1"(void *s, unsigned pc, void *m) { (void)pc; (void)m; __builtin_trap(); return s; }"}' > $@.stubs.c
	echo 'void *__remill_function_call(void *s, unsigned pc, void *m) { (void)pc; (void)m; __builtin_trap(); return s; }' >> $@.stubs.c
	echo 'int sa2v_perdraw; void *sa2v_pd_call(void *s, unsigned pc, void *m) { (void)pc; (void)m; __builtin_trap(); return s; }' >> $@.stubs.c
$(BUILD)/test_skinjob: $(SJSRC) $(BUILD)/sj_nat.o native/sa2v_skinjob.h native/sa2v_vtxjob.h
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined -pthread $(INC) -Inative -Id3d9 -Igxm $(SJSRC) $(BUILD)/sj_nat.o $(BUILD)/sj_nat.o.stubs.c -o $@
test-skinjob: $(BUILD)/test_skinjob
	$(BUILD)/test_skinjob
	T_VERIFY=1 $(BUILD)/test_skinjob
	T_VERIFY=1 SA2V_SKJ_MUTANT=1 $(BUILD)/test_skinjob; test $$? -ne 0
# deferred vertex jobs (native/sa2v_vtxjob.c): the real inline natives vs the job hooks + a worker + the GXM thread's
# draw_up_fill (registers, frame temporaries, vertex array, gathered bytes). The natives' guest callees are never called:
# trapping stubs (generated from nm -u) stand in for them. The natives are instrumented only for tsan (races on guest
# memory between them and the worker are what it must see); the ASan build compiles them plainly (much faster).
VJSRC  := tests/test_vtxjob.c tests/vj_stubs.c tests/host_int1_stubs.c native/sa2v_vtxjob.c native/sa2v_skinjob.c native/sa2v_chunkpkt.c gxm/sa2v_gfx_thread.c platform/sa2v_plat_posix.c
VJDEP  := $(VJSRC) native/sa2v_vtxjob.h native/sa2v_chunkpkt.h native/sa2v_native_ninja.c native/sa2v_native_ninja2.c d3d9/sa2v_gfx_fill.h gxm/sa2v_gfx_thread.h
VJNAT  := native/sa2v_native_ninja.c native/sa2v_native_ninja2.c native/sa2v_vtxjob.h
define VJNAT_RULE
	@mkdir -p $(BUILD)
	$(CC) -O1 -w -g $(1) -I../build/x87sem -Iplatform -Inative -c native/sa2v_native_ninja.c -o $@.n1.o
	$(CC) -O1 -w -g $(1) -I../build/x87sem -Iplatform -Inative -c native/sa2v_native_ninja2.c -o $@.n2.o
	ld -r $@.n1.o $@.n2.o -o $@
	nm -u $@ | sed -n 's/^_\(sub_[0-9a-f]*\)$$/\1/p' | awk '{print "void *"$$1"(void *s, unsigned pc, void *m) { (void)pc; (void)m; __builtin_trap(); return s; }"}' > $@.stubs.c
	echo 'void *__remill_function_call(void *s, unsigned pc, void *m) { (void)pc; (void)m; __builtin_trap(); return s; }' >> $@.stubs.c
	echo 'int sa2v_perdraw; void *sa2v_pd_call(void *s, unsigned pc, void *m) { (void)pc; (void)m; __builtin_trap(); return s; }' >> $@.stubs.c
endef
$(BUILD)/vj_nat_plain.o: $(VJNAT)
	$(call VJNAT_RULE,)
$(BUILD)/vj_nat_tsan.o: $(VJNAT)
	$(call VJNAT_RULE,-fsanitize=thread)
$(BUILD)/test_vtxjob: $(VJDEP) $(BUILD)/vj_nat_plain.o
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined -pthread $(INC) -Inative -Id3d9 -Igxm $(VJSRC) $(BUILD)/vj_nat_plain.o $(BUILD)/vj_nat_plain.o.stubs.c -o $@
$(BUILD)/tsan_vtxjob: $(VJDEP) $(BUILD)/vj_nat_tsan.o
	$(CC) $(WARN) -g -O1 -fsanitize=thread -pthread $(INC) -Inative -Id3d9 -Igxm $(VJSRC) $(BUILD)/vj_nat_tsan.o $(BUILD)/vj_nat_tsan.o.stubs.c -o $@
tsan-vtxjob: $(BUILD)/tsan_vtxjob
	TSAN_OPTIONS=halt_on_error=1 $(BUILD)/tsan_vtxjob
# vtx_pool (T_POOL = 0 single FIFO worker, 1 one scheduled worker, 2 two workers) x vtx_steal (0 off, 1, 3): every combination must match the inline natives bit for bit
test-vtxpool: $(BUILD)/test_vtxjob
	@for p in 0 1 2; do for s in 0 1 3; do T_POOL=$$p T_STEAL=$$s $(BUILD)/test_vtxjob > $(BUILD)/vtxpool.log 2>&1; rc=$$?; grep -E "^config|FAIL|VTXPOOL|^test_vtxjob" $(BUILD)/vtxpool.log; [ $$rc = 0 ] || exit 1; done; done
# vtx_big (T_BIG=1): ops over the 32 KB snapshot cap go to the worker through a second 128 KB ring segment; same bit-exact comparison as above
test-vtxbig: $(BUILD)/test_vtxjob
	@for p in 0 1 2; do for s in 0 1 3; do T_BIG=1 T_POOL=$$p T_STEAL=$$s $(BUILD)/test_vtxjob > $(BUILD)/vtxbig.log 2>&1; rc=$$?; grep -E "^config|FAIL|vtx_big|^test_vtxjob" $(BUILD)/vtxbig.log; [ $$rc = 0 ] || exit 1; done; done
tsan-vtxbig: $(BUILD)/tsan_vtxjob
	@for p in 0 2; do for s in 0 3; do T_BIG=1 T_POOL=$$p T_STEAL=$$s TSAN_OPTIONS=halt_on_error=1 $(BUILD)/tsan_vtxjob > $(BUILD)/vtxbig_tsan.log 2>&1; rc=$$?; grep -E "^config|FAIL|SUMMARY|^test_vtxjob" $(BUILD)/vtxbig_tsan.log; [ $$rc = 0 ] || exit 1; done; done
tsan-vtxpool: $(BUILD)/tsan_vtxjob
	@for p in 1 2; do for s in 0 3; do T_POOL=$$p T_STEAL=$$s TSAN_OPTIONS=halt_on_error=1 $(BUILD)/tsan_vtxjob > $(BUILD)/vtxpool_tsan.log 2>&1; rc=$$?; grep -E "^config|FAIL|SUMMARY|^test_vtxjob" $(BUILD)/vtxpool_tsan.log; [ $$rc = 0 ] || exit 1; done; done
# deform job (native/sa2v_deformnat.c, run.cfg deform_job=, docs/DEFORM_JOB.md): inline vs split (the real worker of
# sa2v_vtxjob.c) vs verify on synthetic records; the fallback reference is the body with exact r24 rounding (sed copy)
DJSRC := tests/test_deformjob.c tests/host_int1_stubs.c native/sa2v_vtxjob.c native/sa2v_chunkpkt.c platform/sa2v_plat_posix.c
DJDEP := $(DJSRC) tests/test_deformjob_ref.c native/sa2v_deformnat.c native/sa2v_deformnat_gen.h native/sa2v_deformnat2_gen.h native/sa2v_deformnat3_gen.h native/sa2v_deformjob_gen.h native/sa2v_deformjob2_gen.h native/sa2v_vtxjob.h
$(BUILD)/dfj_ref_gen.h: native/sa2v_deformnat_gen.h
	@mkdir -p $(BUILD)
	sed -e 's/^#define R(x) (p24 ? (double)(float)(x) : (x)).*/#define R(x) (p24 ? r24(x) : (x))/' -e 's/body_dfm12/body_ref12/g' $< > $@
$(BUILD)/test_deformjob: $(DJDEP) $(BUILD)/dfj_ref_gen.h
	$(CC) -O1 -w -g -I$(BUILD) -Inative -I../build/x87sem -c tests/test_deformjob_ref.c -o $(BUILD)/test_deformjob_ref.o
	$(CC) $(WARN) -Wno-unused-label -Wno-unused-variable -Wno-unused-but-set-variable -g -O1 -fsanitize=address,undefined -pthread $(INC) -Inative -Id3d9 -Igxm $(DJSRC) $(BUILD)/test_deformjob_ref.o -o $@
test-deformjob: $(BUILD)/test_deformjob
	$(BUILD)/test_deformjob
# fe_fast (run.cfg d3d_fe_fast=, docs/FE_PERDRAW.md): the real front end through the COM dispatcher with a synthetic land-like
# stream + resource churn, fe_fast 0 / 1 / 2: gfx-tap files byte for byte, front-end snapshots and return values equal
$(BUILD)/test_fefast: tests/test_fefast.c $(SRCS) $(HOSTP) d3d9/sa2v_d3d9.h d3d9/sa2v_gfx_tap.h com/sa2v_com.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined -pthread $(INC) tests/test_fefast.c $(SRCS) $(HOSTP) -o $@
test-fefast: $(BUILD)/test_fefast
	$(BUILD)/test_fefast
# particle_merge (run.cfg particle_merge=, docs/PMERGE.md): the real front end with synthetic UP strips / lists / state changes,
# modes 0 / 1 / 2: canonical backend streams (tools/pmerge/pm_canon.c), front-end snapshots and return values equal; mutants caught
$(BUILD)/test_pmerge: tests/test_pmerge.c ../tools/pmerge/pm_canon.c $(SRCS) $(HOSTP) d3d9/sa2v_d3d9.h d3d9/sa2v_gfx_tap.h com/sa2v_com.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined -pthread $(INC) tests/test_pmerge.c $(SRCS) $(HOSTP) -o $@
test-pmerge: $(BUILD)/test_pmerge
	$(BUILD)/test_pmerge
# Phase 2 stage 2c (H-D): compact strip build vs a byte-level port of 0x42E1E0, cache paths, flip tests T3-T9
$(BUILD)/test_chunkpkt: tests/test_chunkpkt.c native/sa2v_chunkpkt.c native/sa2v_chunkpkt.h
	@mkdir -p $(BUILD)
	$(CC) -O2 -Wall -Wextra -Inative -o $@ tests/test_chunkpkt.c native/sa2v_chunkpkt.c
# btrace (SA2V_GFX_TAP) -> resolved-state hash log (tools/packet/hash_cmp.py compares two)
$(BUILD)/btrace_hash: ../tools/packet/btrace_hash.c d3d9/sa2v_gfx_tap.c $(SRCS) $(HOSTP)
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -pthread $(INC) -Inative ../tools/packet/btrace_hash.c $(SRCS) $(HOSTP) -o $@

# hot ARGB texture uploads (Black Market): swizzle vs fingerprint vs ring copy, direct vs worker (host numbers)
$(BUILD)/bench_upload: tests/bench_upload.c d3d9/sa2v_upload_cache.h gxm/sa2v_gxm_util.c gxm/sa2v_gfx_thread.c platform/sa2v_plat_posix.c
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -O2 -pthread $(INC) tests/bench_upload.c gxm/sa2v_gxm_util.c gxm/sa2v_gfx_thread.c platform/sa2v_plat_posix.c -o $@
bench-upload: $(BUILD)/bench_upload
	$(BUILD)/bench_upload

# stage data pack redirect (native/sa2v_stagefix.c, option stage_fix; docs/features/RENDER_FIX_CUTSCENES.md "Stage data")
$(BUILD)/test_stagefix: tests/test_stagefix.c native/sa2v_stagefix.c native/sa2v_stagefix.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined -Inative tests/test_stagefix.c native/sa2v_stagefix.c -o $@
test-stagefix: $(BUILD)/test_stagefix
	$(BUILD)/test_stagefix $(BUILD)
	cd .. && python3 -I tools/stagefix/test_make_stage_pack.py
vita-stagefix:
	@mkdir -p $(BUILD)/vita
	$(VCC) $(WARN) -O2 -mcpu=cortex-a9 -mfloat-abi=hard -mfpu=neon -Inative -c native/sa2v_stagefix.c -o $(BUILD)/vita/sa2v_stagefix.o
.PHONY: test-stagefix vita-stagefix

gen:
	cd .. && python3 runtime/tools/gen_import_table.py

clean:
	rm -rf $(BUILD)

# GXM worker exact helpers (gxm/sa2v_gxm_fast.h): vs the original expressions + mutants
$(BUILD)/test_gxm_fast: tests/test_gxm_fast.c gxm/sa2v_gxm_fast.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -O2 -Igxm tests/test_gxm_fast.c -o $@
test-gxm-fast: $(BUILD)/test_gxm_fast
	$(BUILD)/test_gxm_fast
# Dreamcast board-trick animations (native/sa2v_boardanim.c): exe bytes + pure parts + the real Data_DLL and the blob made
# by tools/anim/make_board_anims.py (game-derived, build/anims/dcboard, never in git; missing inputs are skipped)
BOARD_BLOB ?= ../build/anims/dcboard/board.blob
BOARD_DLL  ?= /Users/jamal/Sonic Adventure 2 PS Vita/game-files/zip/Sonic Adventure 2/resource/gd_PC/DLL/Win32/Data_DLL.dll
BOARD_EXE  ?= /Users/jamal/Sonic Adventure 2 PS Vita/game-files/steam/sonic2app.exe.unpacked.exe
.PHONY: test-boardanim vita-boardanim
$(BUILD)/test_boardanim: tests/test_boardanim.c native/sa2v_boardanim.c native/sa2v_boardanim.h native/sa2v_guestcall.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -std=gnu99 -g -O1 -fsanitize=address,undefined -Inative -I$(X87INC) tests/test_boardanim.c native/sa2v_boardanim.c -o $@
test-boardanim: $(BUILD)/test_boardanim
	$(BUILD)/test_boardanim "$(BOARD_BLOB)" "$(BOARD_DLL)" "$(BOARD_EXE)"
vita-boardanim:
	@mkdir -p $(BUILD)/vita
	$(VCC) $(WARN) -std=gnu99 -O2 -mcpu=cortex-a9 -mfloat-abi=hard -mfpu=neon -Inative -I$(X87INC) -c native/sa2v_boardanim.c -o $(BUILD)/vita/sa2v_boardanim.o
# City Escape / Downtown Race 1P character boards (native/sa2v_raceboard.c): mapping, fallback, repair + log lines; exe constant re-checks
.PHONY: test-raceboard
# board picker rules (native/sa2v_boardpick.c, Jast 2026-12-04): default / lock / remembered pick / armed board / sound rule
.PHONY: test-boardpick
$(BUILD)/test_boardpick: tests/test_boardpick.c native/sa2v_boardpick.c native/sa2v_boardpick.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined -Inative tests/test_boardpick.c native/sa2v_boardpick.c -o $@
test-boardpick: $(BUILD)/test_boardpick
	$(BUILD)/test_boardpick
$(BUILD)/test_raceboard: tests/test_raceboard.c native/sa2v_raceboard.c native/sa2v_raceboard.h native/sa2v_guestcall.h native/sa2v_boardpick.c native/sa2v_boardpick.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -std=gnu99 -g -O1 -fsanitize=address,undefined -Inative -I$(X87INC) tests/test_raceboard.c native/sa2v_boardpick.c -o $@
test-raceboard: $(BUILD)/test_raceboard
	$(BUILD)/test_raceboard $(ARANK_EXE)

# Costume sound rules (native/sa2v_charsfx.c): hover-skin footstep skip, Mech Eggman line silence; exe byte re-checks
.PHONY: test-charsfx vita-charsfx
$(BUILD)/test_charsfx: tests/test_charsfx.c native/sa2v_charsfx.c native/sa2v_charsfx.h native/sa2v_guestcall.h native/sa2v_options.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -std=gnu99 -g -O1 -fsanitize=address,undefined -DSA2V_CS_WRAPNAMES -Inative -I$(X87INC) tests/test_charsfx.c native/sa2v_charsfx.c -Wl,-U,_sa2v_super_anim_update -o $@   # weak ref (macOS needs -U)
test-charsfx: $(BUILD)/test_charsfx
	$(BUILD)/test_charsfx $(ARANK_EXE)
vita-charsfx:
	@mkdir -p $(BUILD)/vita
	$(VCC) $(WARN) -std=gnu99 -O2 -mcpu=cortex-a9 -mfloat-abi=hard -mfpu=neon -include "$(X87INC)/offsets_vita.h" -Inative -I"$(X87INC)" -c native/sa2v_charsfx.c -o $(BUILD)/vita/sa2v_charsfx.o

# Character Sound Expansion (native/sa2v_cse.c + the native overlay of native/sa2v_voiceover.c; docs/features/CSE_VOICES.md): hooks, carriers, delivery
.PHONY: test-cse vita-cse
$(BUILD)/test_cse: tests/test_cse.c native/sa2v_cse.c native/sa2v_cse.h native/sa2v_voiceover.c native/sa2v_voiceover.h files/sa2v_vfs.c platform/sa2v_fsb_posix.c native/sa2v_guestcall.h native/sa2v_options.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined -pthread -DSA2V_CSE_OWN_RESULTS_WRAP=1 -Inative -Ifiles -Iimports -I"$(X87INC)" -Wl,-dead_strip \
	  tests/test_cse.c native/sa2v_cse.c native/sa2v_voiceover.c files/sa2v_vfs.c platform/sa2v_fsb_posix.c -o $@
test-cse: $(BUILD)/test_cse
	cd .. && python3 -I tools/mods/test_make_cse_ovl.py runtime/$(BUILD)/cse_test
	$(BUILD)/test_cse $(BUILD)/cse_test
vita-cse:
	@mkdir -p $(BUILD)/vita
	@set -e; for f in native/sa2v_cse.c native/sa2v_voiceover.c; do echo "arm-vita-eabi-gcc -c $$f"; \
	  $(VCC) $(WARN) -O2 -mcpu=cortex-a9 -mfloat-abi=hard -mfpu=neon -include "$(X87INC)/offsets_vita.h" -DSA2V_CSE_OWN_RESULTS_WRAP=1 -Inative -Iimports -Ifiles -I"$(X87INC)" -c $$f -o $(BUILD)/vita/cse_$$(basename $$f .c).o; done

# Stage Select first-entry slowdown (native/sa2v_sselwarm.h: costume check cache, test-hook throttle, warm budget, SSWARM line)
.PHONY: test-sselwarm
$(BUILD)/test_sselwarm: tests/test_sselwarm.c native/sa2v_sselwarm.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -std=gnu99 -g -O1 -fsanitize=address,undefined -Inative tests/test_sselwarm.c -o $@
test-sselwarm: $(BUILD)/test_sselwarm
	$(BUILD)/test_sselwarm
# Unlock progression (native/sa2v_shop.c played mask + costume gate, native/sa2v_charsel.c sa2v_charsel_unlocked)
.PHONY: test-progression
$(BUILD)/test_progression: tests/test_progression.c native/sa2v_charsel.c native/sa2v_charsel.h native/sa2v_menu.c native/sa2v_shop.c native/sa2v_shop.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -std=gnu99 -g -O1 -fsanitize=address,undefined -Inative -I$(X87INC) tests/test_progression.c native/sa2v_menu.c native/sa2v_shop.c native/sa2v_cwentry.c -o $@
test-progression: $(BUILD)/test_progression
	$(BUILD)/test_progression

# Chao World characters (native/sa2v_charsel.c, Chao World path): exe re-checks, motion fill-in on the real AnimationInfo
# lists + MTN files (game data read at test time, never copied), LoadCharacters / stage-select flows, Emblem Shop gate
CW_GD ?= "/Users/jamal/Sonic Adventure 2 PS Vita/game-files/zip/Sonic Adventure 2/resource/gd_PC"
.PHONY: test-cwchar vita-cwchar
$(BUILD)/test_cwchar: tests/test_cwchar.c native/sa2v_cwentry.c native/sa2v_cwentry.h native/sa2v_charsel.c native/sa2v_charsel.h native/sa2v_menu.c native/sa2v_shop.c native/sa2v_shop.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -std=gnu99 -g -O1 -fsanitize=address,undefined -Inative -I$(X87INC) tests/test_cwchar.c native/sa2v_menu.c native/sa2v_shop.c native/sa2v_cwentry.c -o $@
test-cwchar: $(BUILD)/test_cwchar
	$(BUILD)/test_cwchar $(ARANK_EXE) $(CW_GD)
vita-cwchar:
	@mkdir -p $(BUILD)/vita
	$(VCC) $(WARN) -std=gnu99 -O2 -mcpu=cortex-a9 -mfloat-abi=hard -mfpu=neon -Inative -I$(X87INC) -c native/sa2v_charsel.c -o $(BUILD)/vita/sa2v_charsel.o
	$(VCC) $(WARN) -O2 -mcpu=cortex-a9 -mfloat-abi=hard -mfpu=neon -include "$(X87INC)/offsets_vita.h" -Inative -I"$(X87INC)" -c native/sa2v_metalmoves.c -o $(BUILD)/vita/sa2v_metalmoves.o

.PHONY: test-menu-loadwait
test-menu-loadwait: $(BUILD)/test_menu_loadwait
	$(BUILD)/test_menu_loadwait
$(BUILD)/test_menu_loadwait: tests/test_menu_loadwait.c native/sa2v_menu.c native/sa2v_guestcall.h native/sa2v_menu.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined -Inative -I../build/x87sem tests/test_menu_loadwait.c native/sa2v_menu.c -o $@

.PHONY: test-blankhold
test-blankhold: $(BUILD)/test_blankhold
	$(BUILD)/test_blankhold
$(BUILD)/test_blankhold: tests/test_blankhold.c native/sa2v_blankhold.c native/sa2v_guestcall.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -std=gnu99 -g -O1 -fsanitize=address,undefined -Inative -I../build/x87sem tests/test_blankhold.c native/sa2v_blankhold.c -o $@

# scripted pad input (input/sa2v_padscript.c, run.cfg pad_script=)
$(BUILD)/test_padscript: tests/test_padscript.c input/sa2v_padscript.c input/sa2v_padscript.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined tests/test_padscript.c input/sa2v_padscript.c -o $@
test-padscript: $(BUILD)/test_padscript
	$(BUILD)/test_padscript

# G1: item-box shield hidden while Super (native/sa2v_shieldhide.c): wrappers on a fake guest image
$(BUILD)/test_shieldhide: tests/test_shieldhide.c native/sa2v_shieldhide.c native/sa2v_shieldhide.h native/sa2v_guestcall.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined -Inative -I../build/x87sem tests/test_shieldhide.c native/sa2v_shieldhide.c -o $@
.PHONY: test-shieldhide
test-shieldhide: $(BUILD)/test_shieldhide
	$(BUILD)/test_shieldhide

# 1/2/4-bit PNG decode (d3d9/sa2v_png.c): Heroes Egg Mobile body texture was 4-bit palette and drew black
$(BUILD)/test_png_subbyte: tests/test_png_subbyte.c d3d9/sa2v_png.c
	@mkdir -p $(BUILD)
	$(CC) -O1 -o $@ tests/test_png_subbyte.c d3d9/sa2v_png.c
test-png-subbyte: $(BUILD)/test_png_subbyte
	$<

# DXT mip generation (d3d9/sa2v_dxtmip.c): costume textures stored as 1-level DDS had no mips on the Vita (Uekawa Shadow muzzle line)
$(BUILD)/test_dxtmip: tests/test_dxtmip.c d3d9/sa2v_dxtmip.c
	@mkdir -p $(BUILD)
	$(CC) -O1 -o $@ tests/test_dxtmip.c d3d9/sa2v_dxtmip.c
test-dxtmip: $(BUILD)/test_dxtmip
	$<

# Stage Select stage-name strip (rel43): generated DXT mips + MIPFILTER NONE -> level 0 only (gxm/sa2v_gxm_util.h sa2v_gxm_mip_mode)
$(BUILD)/test_mipnone: tests/test_mipnone.c d3d9/sa2v_dxtmip.c gxm/sa2v_gxm_util.h
	@mkdir -p $(BUILD)
	$(CC) -O1 -Wall -o $@ tests/test_mipnone.c d3d9/sa2v_dxtmip.c
test-mipnone: $(BUILD)/test_mipnone
	$<

# Shadow masks sampled with BORDER (border colour 0) but CLAMP on GXM: edge-ring clear (run.cfg mask_border, gxm/sa2v_gxm_util.h)
$(BUILD)/test_maskborder: tests/test_maskborder.c gxm/sa2v_gxm_util.h
	@mkdir -p $(BUILD)
	$(CC) -O1 -Wall -o $@ tests/test_maskborder.c -lm
test-maskborder: $(BUILD)/test_maskborder
	$<

# Infinite Lives + test cheats (native/sa2v_cheats.c). test-cheats runs the full build and the release build (-DSA2V_NO_CHEATS).
$(BUILD)/test_cheats: tests/test_cheats.c native/sa2v_cheats.c native/sa2v_cheats.h native/sa2v_shop.c native/sa2v_options.c native/sa2v_guestcall.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -std=gnu99 -g -O1 -fsanitize=address,undefined -Inative -I../build/x87sem tests/test_cheats.c native/sa2v_cheats.c native/sa2v_shop.c native/sa2v_options.c -o $@
$(BUILD)/test_cheats_release: tests/test_cheats.c native/sa2v_cheats.c native/sa2v_cheats.h native/sa2v_shop.c native/sa2v_options.c native/sa2v_guestcall.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -std=gnu99 -g -O1 -DSA2V_NO_CHEATS -fsanitize=address,undefined -Inative -I../build/x87sem tests/test_cheats.c native/sa2v_cheats.c native/sa2v_shop.c native/sa2v_options.c -o $@
.PHONY: test-cheats
test-cheats: $(BUILD)/test_cheats $(BUILD)/test_cheats_release
	$(BUILD)/test_cheats
	$(BUILD)/test_cheats_release
# Stand-in rule for unusable textures (gxm/sa2v_gxm_standin.h, White Jungle ground 2026-11-16)
# idx_draw (gxm/sa2v_gxm_idx.h): dedup vs naive, cache rules, recorded vertex-buffer streams (IDXE=files from tools/gpu/idx_events.py)
.PHONY: test-gxm-idx
$(BUILD)/test_gxm_idx: tests/test_gxm_idx.c gxm/sa2v_gxm_idx.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined -Igxm tests/test_gxm_idx.c -o $@
test-gxm-idx: $(BUILD)/test_gxm_idx
	$(BUILD)/test_gxm_idx $(IDXE)
.PHONY: test-gxm-standin
$(BUILD)/test_gxm_standin: tests/test_gxm_standin.c gxm/sa2v_gxm_standin.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined -Igxm tests/test_gxm_standin.c -o $@
test-gxm-standin: $(BUILD)/test_gxm_standin
	$(BUILD)/test_gxm_standin

$(BUILD)/test_emerald: tests/test_emerald.c native/sa2v_emerald.c native/sa2v_emerald.h native/sa2v_shop.c native/sa2v_shop.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -std=gnu99 -g -O1 -fsanitize=address,undefined -Inative tests/test_emerald.c native/sa2v_emerald.c native/sa2v_shop.c -o $@
test-emerald: $(BUILD)/test_emerald
	$(BUILD)/test_emerald
# PT5c: the mixer's seamless looping voice (the Chaos Emerald hum)
$(BUILD)/test_mixer_loop: tests/test_mixer_loop.c audio/sa2v_mixer.c audio/sa2v_mixer.h audio/sa2v_audio.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -std=gnu99 -g -O1 -fsanitize=address,undefined $(INC) tests/test_mixer_loop.c audio/sa2v_mixer.c -lm -o $@
test-mixer-loop: $(BUILD)/test_mixer_loop
	$(BUILD)/test_mixer_loop

# Movie Subtitles (GameBanana 693561) script parsing / text / timing (2026-11-17)
$(BUILD)/test_moviesub: tests/test_moviesub.c native/sa2v_moviesub.c native/sa2v_moviesub.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -std=gnu99 -g -O1 -fsanitize=address,undefined -DSA2V_MOVIESUB_PURE -Inative tests/test_moviesub.c native/sa2v_moviesub.c -o $@
test-moviesub: $(BUILD)/test_moviesub
	SA2V_MOVIESUB_ROOT="../game-files/mods/dl-20261116/693561/Movie Subtitles/gd_PC/EVENT" $(BUILD)/test_moviesub "../game-files/mods/dl-20261116/693561/Movie Subtitles/gd_PC/EVENT/e0420_scr1.ini"
.PHONY: test-moviesub

# the emerald hunt's in-stage sprites vanish with the pause-list HUD toggle (native/sa2v_emeraldhud_game.c, sa2v_hud_hidden)
.PHONY: test-emeraldhud-hide test-emeraldgem test-optmigrate test-shtrace
$(BUILD)/test_shtrace: tests/test_shtrace.c native/sa2v_shtrace.c
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -std=gnu99 -g -O1 -fsanitize=address,undefined -Inative -I../build/x87sem -DSA2V_TR_WRAPNAMES tests/test_shtrace.c native/sa2v_shtrace.c -o $@
test-shtrace: $(BUILD)/test_shtrace
	$(BUILD)/test_shtrace
$(BUILD)/test_optmigrate: tests/test_optmigrate.c native/sa2v_options.c native/sa2v_options.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -std=gnu99 -g -O1 -fsanitize=address,undefined -Inative tests/test_optmigrate.c native/sa2v_options.c -o $@
test-optmigrate: $(BUILD)/test_optmigrate
	$(BUILD)/test_optmigrate
$(BUILD)/test_emeraldgem: tests/test_emeraldgem.c native/sa2v_emeraldgem.c native/sa2v_emeraldgem.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -std=gnu99 -g -O1 -fsanitize=address,undefined -Inative -I../build/x87sem -DSA2V_GEM_WRAPNAMES tests/test_emeraldgem.c native/sa2v_emeraldgem.c -o $@
test-emeraldgem: $(BUILD)/test_emeraldgem
	$(BUILD)/test_emeraldgem
$(BUILD)/test_emeraldhud_hide: tests/test_emeraldhud_hide.c native/sa2v_emeraldhud_game.c native/sa2v_emerald.c native/sa2v_emerald.h native/sa2v_shop.c
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -std=gnu99 -g -O1 -fsanitize=address,undefined -Inative -I../build/x87sem tests/test_emeraldhud_hide.c native/sa2v_emerald.c native/sa2v_emeraldgem.c native/sa2v_shop.c -DSA2V_GEM_WRAPNAMES -o $@
test-emeraldhud-hide: $(BUILD)/test_emeraldhud_hide
	$(BUILD)/test_emeraldhud_hide

# Chao Extras (sa2v_chaoext.c): host test of the pure parts
$(BUILD)/test_chaoext: tests/test_chaoext.c native/sa2v_chaoext.c native/sa2v_chaoext.h native/sa2v_options.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -g -O1 -fsanitize=address,undefined -DSA2V_CHAOEXT_NO_HOOKS -Inative tests/test_chaoext.c native/sa2v_chaoext.c native/sa2v_chaoext_he.c native/sa2v_chaoext_bm.c native/sa2v_chaoext_emo.c -o $@
test-chaoext: $(BUILD)/test_chaoext
	$(BUILD)/test_chaoext
# Black Market MUSIC tab preview on the Mac (redesign 2026-12-04): the real bm_draw with stubbed sprite calls -> DUMP lines; tools/music/preview_bm.py composites
$(BUILD)/preview_bm: tests/preview_bm.c native/sa2v_chaoext_bm.c native/sa2v_chaoext_art.c native/sa2v_chaoextpack.h native/sa2v_prizeui.c native/sa2v_music_shop.c native/sa2v_musicpick.c native/sa2v_menutheme.c native/sa2v_options.c
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -std=gnu11 -g -O1 -fsanitize=address,undefined -DSA2V_MSHOP_HOST_TEST -Inative -I../tools/x87sem/x87fx -include offsets_host.h tests/preview_bm.c native/sa2v_prizeui.c native/sa2v_music_shop.c native/sa2v_musicpick.c native/sa2v_menutheme.c native/sa2v_options.c -lm -o $@
preview-bm: $(BUILD)/preview_bm

# DE title mural (native/sa2v_title_mural.c, Jast 2026-12-21): the 3-panel loop placement
test-title-mural: $(BUILD)/test_title_mural
	$(BUILD)/test_title_mural
$(BUILD)/test_title_mural: tests/test_title_mural.c native/sa2v_title_mural.c native/sa2v_title_mural.h native/sa2v_options.c native/sa2v_options.h
	@mkdir -p $(BUILD)
	$(CC) $(WARN) -std=gnu99 -g -O1 -fsanitize=address,undefined -Inative -I$(X87INC) tests/test_title_mural.c native/sa2v_title_mural.c native/sa2v_options.c -Wl,-U,_sa2v_menu_pak_redirect_dir -Wl,-U,_sa2v_chaoprize_log -lm -o $@
