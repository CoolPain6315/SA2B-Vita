# GXM backend (runtime/gxm)

`sa2v_gfx_gxm.c` implements `sa2v_gfx_backend` (runtime/d3d9/sa2v_d3d9.h) on native GXM. On the Vita (`__vita__`) it drives the GPU;
on the Mac the same file is a counting no-op stub (so the runtime builds and tests). `sa2v_gxm_util.c` is portable (SHA-256 shader names,
Morton swizzle, register-map and vertex-declaration parsing) and unit-tested on the host (`test_gxm_util.c`, 20 checks, evidence/runtime-07/).
Direct3D line strips are converted to equivalent indexed line-list pairs before GXM submission. The portable expansion helper
is covered for sequential and indexed 16/32-bit inputs, but the grind rail and mech beam reports still need a Vita check.
**Nothing here has run on the Vita.** Only the Vita compile and host util test are VERIFIED.

Wire-up (not done here, Makefile is not mine): add `gxm/sa2v_gfx_gxm.c gxm/sa2v_gxm_util.c` to `SRCS`, `-Igxm -Id3d9` to `INC`, and for the real
Vita link `-lvitashark -lSceShaccCg_stub -lSceGxm_stub -lSceDisplay_stub`. Use: `sa2v_gxm_config c; sa2v_gxm_config_default(&c); sa2v_gfx_gxm_backend(&c)`
then `sa2v_d3d9_attach(d, com, &be)`.

## Design (reuses poc/gxm-replay/src/main2.c; labels: P = proven by that replay, N = new/untested)
- Device (P): 960x544 display buffers x3 + display queue, S8D24 depth, context, shader patcher (1 MB buffers). The game's back buffer size only scales viewports/scissors/clears.
- Memory (N): one 40 MB CDRAM pool (4 KB pages, bitmap) for textures/VB/IB; render targets and display/depth buffers are their own CDRAM blocks (P). Per-frame UP ring 3 x 1 MB uncached. Frees are deferred until after the frame's `sceGxmFinish`.
- Textures: A8R8G8B8/X8R8G8B8 -> swizzled `U8U8U8U8_ARGB` (P; X8 forces alpha 255; <8 px sides replicated to 8x8; non-power-of-two -> linear). RGB565 and A8 expand to ARGB on upload (N; A8 keeps zero RGB and source alpha, matching D3D9 undefined-channel defaults; deployed for Chao verification after the Vita rejected D3D formats 0x17 and 0x1C). DXT1/3/5 -> swizzled UBC1/2/3 with Morton blocks, y in the even bits (P; DXT3 N). Mip chains only for DXT, levels packed contiguously (layout plausible in the replay but not pixel-checked). Uncompressed formats use level 0 only. Other formats, cube/volume, DXT with sides < 4: texture marked unusable; a draw that samples it is refused.
- D3DXLoadSurfaceFromSurface (back buffer -> ARGB texture; `be_on_d3dx`, 2026-10-24): the game copies the finished frame into a 960x544 texture at each stage-load start (title card behind "Now Loading") and for its pause screen. The backend ends the open scene, waits for the GPU (`sceGxmFinish`) and copies on the CPU (A8B8G8R8 -> ARGB, nearest scaling for rectangles); before, the call was ignored and the texture stayed black. The submission thread fences only for this d3dx entry.
- Render-target textures (P): own colour, depth memory shared per size, sampled as linear ABGR; the GXM scene on it no longer ends with `sceGxmFinish` (2026-10-23: GXM processes scenes in submission order and textures are only sampled by fragment programs; config `rt_finish=1` restores the wait). Slots (max 32) are recycled (N, 2026-10-23): a released RT texture frees its slot once the GPU finished the frames that used it; a new RT of the same size reuses it (else a new slot; else a free slot of another size is destroyed and rebuilt). Before this the 17th creation failed (the game creates 34 512x512 RTs by City Escape, <= 16 live) and every draw sampling the stage's shadow maps (PS 98fa0c8c166e: road, rails, pavements, near buildings) was refused. MIRROR/BORDER fall back to CLAMP for linear textures. A frame's D3D scene maps to several GXM scenes (one per target change); every back-buffer scene passes the buffer's fragment sync object (2026-10-23: only the first did, so with finish=0 the display could flip before the last scene finished: flashing title card/HUD/effects in City Escape).
- Samplers (P/N): a texture copy per draw with U/V mode and filters patched only when (texture, generation, state) differs from what is bound on that unit. Every sampler the compiled program reads gets a texture (8x8 opaque black when the game bound none).
- Draws (P/N): DrawPrimitive (sequential U16 list, <= 16384 vertices), DrawIndexedPrimitive (IB in CDRAM, U16/U32, range-checked against the buffers but indices are NOT scanned), UP draws (ring; indexed UP scans indices). Triangle list/strip/fan and line lists (P); line strips expand to equivalent line-list indices (N, host-tested only). Missing vertex elements read from a (0,0,0,1) second stream (P). Layout from the declaration, or FVF (XYZ/NORMAL/DIFFUSE/SPECULAR/TEX2 only).
- State (P/N): depth func/write, blend (4 factors tables, ADD only), colour mask via fragment-program key, scissor via region clip, viewport incl. z range, alpha test GREATER/GREATEREQUAL/LESS/LESSEQUAL as a pixel-shader variant (ref baked: variant `<ps>.at<func>_<ref>`, compiled on first use from the `.cg`). Cull NONE only; stencil, fill != solid, other blend ops/separate alpha are **refused**. Point lists are skipped by default (not refused; stat `points_skipped`): on the Vita GXM points drew big orange squares, on the PC they are 3 px dots (RS_POINTSIZE, no sprites, no PSIZE). Config `draw_points=1` draws them as `SCE_GXM_PRIMITIVE_POINTS`, polygon mode POINT, width RS_POINTSIZE x scale clamped 1..16 (size not honoured on the device).
- Constants (P/N): per-program staging array filled from the front end's register file through the map (`R` ranges), upload only when a register generation (front-end dirty bits seen by draws and clears) or the program changed. Def constants in relative windows are never overwritten.
- Clear (N): a full-target (or per-rect) quad drawn with ALWAYS depth func; colour-mask-none fragment program for depth-only clears; stencil ignored. A full back-buffer Clear while no back-buffer scene is open is deferred into the next back-buffer scene (or Present); a depth clear to 1.0 as the first thing in a scene is skipped (depth is never loaded: scenes start at background depth 1.0). Stats `clears_deferred`, `clears_free_depth`; config `no_defer_clear`. Profiler phases: 0xFD0010 Clear, 0xFD0011 scene open, 0xFD0012 clear quad, 0xFD0014 CPU waiting in sceGxmFinish (any caller). The 2 clear programs are compiled on the device on first start.
- Present (P/N): end scene, `sceGxmFinish` (config `finish_each_frame`, default on; frees the UP ring and deferred memory safely; costs CPU/GPU overlap, first optimisation target), PadHeartbeat, display queue. A frame with no back-buffer scene displays nothing (logged).
- Refusals: every failed GXM call is logged (`ux0:data/sa2v/gxm.log`, first 40) and counted; every refused draw/clear is validated BEFORE its first dependent GXM call, logged by reason (8 lines each), counted (`sa2v_gxm_stats_get`) and reported through `sa2v_gxm_status(&msg)` (sticky count + latest reason). Setup failures set `broken` and refuse everything; the backend never exits the process.

## Shader cache (offline step + on-device compile)
Directory `ux0:data/sa2v/shaders/` (config `cache_dir`). A D3D shader is named `<hash12>.<vs|ps>`, hash12 = first 12 hex of SHA-256 over the token bytes the front end passes (version token .. end token) = `build/shaders/tokens/*.bin` naming.
| File | Writer | Content |
|---|---|---|
| `<name>.cg`, `<name>.map` | `runtime/gxm/make_shader_cache.py OUTDIR tokens...` (imports tools/shaders/sm3_to_cg.py) | base program, all state dynamic; map lines `C n`, `R d3d_first count array_first`, `S reg`, `I usage index attr`, `D idx x y z w`, **`K reg lane`** (selector lanes, new) |
| `<name>.u.cg/.map` | same, loops only | fully unrolled fallback, tried when the rolled one fails to compile |
| `<name>.var` | same, from `--wanted` | one line per specialised variant: `<name>.kN <float32 bits hex per K line>` |
| `<name>.kN.cg/.map` | same | variant with selector lanes as literals, unread constants dropped |
| `<stem>.<fnv8>.gxp` | the Vita (vitaShaRK, `compile_on_device`) | compiled program; fnv8 = FNV-1a of the exact Cg text (stale GXPs are never reused). Alpha-test GXPs: `<name>.at<func>_<ref>.<fnv8>.gxp` |
| `new/<name>.bin` | the Vita | token dump of every shader with no cache entry (feed it back to the script) |
| `wanted_variants.txt` | the Vita | `<name> <bits...>` for each selector tuple that met no variant (the base program runs meanwhile) |
Loop: run the game -> copy `new/*.bin` out -> `make_shader_cache.py cache new/*.bin --wanted wanted_variants.txt` -> copy the directory back. The game-derived cache stays out of git. Tested: 20 real token streams -> 21 maps all parse; a variant was generated from a wanted line. Not tested: anything on the Vita (compile of every generated .cg, the first-start compile time ~0.35 s/program, `shark_init` on demand and `shark_end` each Present).
Not supported yet: vertex-output pruning (`--vs-keep`, ties a VS variant to a PS), unbound-sampler specialisation, variants of alpha-test shaders other than through the variant's own `.cg`.

- Near-plane clip (2026-11-21, pt121; HYPOTHESIS until a Vita check): D3D9 clips to 0 <= z <= w, GXM does not clip at z = 0, so geometry
  between the eye and the near plane is drawn huge with clamped depth (Biolizard solid green screen, black slab over the ARK cutscene
  subtitles). run.cfg `near_clip` (pt28: **2 = default, in code** = the clipped sibling `<stem>.nc` only while an event scene is up (GameMode 7 / 8); 1 = every program, which removes stage draws (pt122); 0 = off; VERIFIED on the Vita: the ARK hangar slab is gone with the clip) rewrites generated vertex programs (`near_clip=1`: every one, at load) (`sa2v_gxm_near_clip_vs`: `float out
  out_clp0[1] : CLP0` = POSITION.z, the vitaGL user-clip form); the GXP key is the rewritten text (first use recompiles once; a failed
  compile falls back to the unclipped program). Offline equivalents, byte-identical: `tools/shaders/sm3_to_cg.py --near-clip`,
  `tools/shaders/add_near_clip.py CACHE_DIR`. Host tests: test_gxm_util.c, tools/shaders/test_near_clip.py.
## Untested / open (HYPOTHESIS until a Vita run)
Everything on the device. Specifically: scenes reopened on the back buffer in one frame (`scenesPerFrame` = 4), `sceGxmFinish` returning void (no error check possible), texture copies passed to `sceGxmSetFragmentTexture` (assumed copied by value), on-device compile of generated Cg, ARGB mips, DXT3, line lists, pool fragmentation with 500+ textures, the 40 MB pool size, partial-rectangle texture updates, VB/IB/texture copy-on-write after use in the same frame, multiple render-target textures.
## Notes for the front end
- `draw`/`clear` return void; the backend exposes `sa2v_gxm_status()` to poll. A cleaner contract would be `int` returns (or an optional `status` hook) so the front end can trap on a refusal.
- The front end keeps guest-heap copies of every texture/buffer (lead's note). The backend copies everything it keeps during `resource_update`, so after the first upload the front end could free those copies for textures that are never locked read-only again (saves ~25 MB of guest heap); a D3DLOCK_READONLY or partial update on a freed store would need the backend to read back from CDRAM (not implemented).
- Needs `st->dirty` semantics as documented ("cleared after each draw/clear"): the backend counts VSF/PSF dirty in both.

## Per-draw CPU savings (2026-10-23, helper; HYPOTHESIS until a Vita A/B run)
Config switches (all 0 = new path on; 1 = old path): `no_fast_pipe` (reuse the last draw's validated shaders/state/layout/
programs/target/textures while dirty bits VS/PS/RS/DECL/TARGETS/TEXTURES and the resource epoch are unchanged),
`no_uniform_memcpy` (memcpy into the reserved default uniform buffer; enabled per program only after a self-check shows
sceGxmSetUniformDataF writes exactly one contiguous nconst x float4 block), `no_incr_consts` (refresh a program's constants
from the front end's dirty-register bits when it was synced at the previous register generation), `no_tex_cache` (reuse a
texture's last sampled descriptor while the descriptor and the address/filter key are unchanged). `stat_every` (default 600)
logs GXMSTAT lines with per-frame counts. Model counts: `tools/census/gxm_batch_sim.py` (evidence/gxm-batch-01).
Not done, measured not worth it yet: merging consecutive identical-state UP draws (-7..-11 % GXM draws in the streams).

## GPUSTAT and Present speed switches (2026-10-23, helper; HYPOTHESIS until a Vita run)
Every `gpustat_every` presents (default 120) or 10 s: three `GPUSTAT` lines in gxm.log (and `gpustat_sink`, e.g. log.txt).
Line 1, ms per frame: wall, front-end Present (backend part: sceGxmEndScene, sceGxmDisplayQueueAddEntry, sceGxmFinish; the
scheduler yield), sceGxmBeginScene, total CPU time blocked; GPU per displayed frame from the display-queue callback (upper =
done - max(previous done, first EndScene of the frame); lower = done - max(previous done, Present): lower ~ wall = GPU-bound,
lower ~ 0 = CPU-bound), Present->GPU-done latency, vblank wait; maxima. Line 2: scenes (back buffer / render target / distinct
targets / <=2 draws), draws, clear quads, ring peak, log lines and their ms, shader compiles. Line 3: texture creations
(count/KB/ms/largest), memblock allocs, uploads by kind (DXT / ARGB swizzled / ARGB linear / partial), buffer updates,
copy-on-write copies (CPU reads CDRAM), texture binds by kind, with mips, >=256 px without mips.
Profiler phases: 0xFD0015 EndScene, 0xFD0016 display-queue add, 0xFD0017 Present bookkeeping, 0xFD0018 texture create,
0xFD0019 texture upload, 0xFD001A copy-on-write, 0xFD001B Present yield (front end).
Switches (0 = old behaviour): `rt_tiled` (render-target textures with sides multiple of 32 as TILED surfaces/textures),
`scene_merge` (D3D EndScene keeps the GXM scene open), `main_scenes_per_frame` (0 = 4), `rt_scenes_per_frame` (0 = 1),
`diag_half_res` (diagnostic: quarter of the pixels; big fps gain = fragment-bound).
Screenshots (2026-10-23, after the gpu1 run): written by a low-priority thread (`sa2v_shot`) once the display callback has
seen the frame; Present only hands the buffer over. GPUSTAT line 1 splits the backend into EndScene / queue add / finish /
screenshots [served, synchronous fallbacks] / rest, plus "shot wait" (game waited to reuse the buffer being written,
phase 0xFD001C); line 2 adds "previous GPUSTAT output" (lg + sink time, which lands in the front-end Present).

## Fast path for primitive changes; front-end switches (2026-10-23 evening, helper; HYPOTHESIS until a Vita A/B run)
`pipe_any_prim` (0 = before): the "same pipeline" test no longer compares primitive type / UP / indexed, which phases 1-3
never read. Host replay (`gxm_batch_sim.py`, evidence/gxm-perdraw-01): Metal Harbor fast-path hits 176.7 -> 286.0 of 302.5
draws per frame (58 % -> 95 %); 35,043 of ~40k misses were strip <-> list changes only. Measured not worth doing (same replay):
a render-state mask for the fast path (+0 hits), skipping an unchanged stream-0 SetVertexStream (0.5 % of draws), merging UP
draws (-11 % / -18 % GXM draws on the two streams, under the 20 % bar); vitasdk's memcpy is already sceClibMemcpy.
Front end (runtime/d3d9/sa2v_d3d9.h): `sa2v_d3d9_lvl_cache` (GetSurfaceLevel via a hint table: host 1.74 -> 0.17 us per
GetSurfaceLevel+Release pair with 2.8k objects) and `sa2v_d3d9_defer_release` + `sa2v_d3d9_enable_unlocked_binds` (bind
methods and UP draws defer destroys to the next locked drain, so own-core mode can run them without the runtime lock).

## GXM submission thread (2026-10-24, helper; host-VERIFIED, Vita UNVERIFIED) — `sa2v_gfx_thread.c/.h`, run.cfg `gxm_thread=1` (default off)
A backend wrapper: the D3D9 front end calls it exactly like the GXM backend; every call becomes a record in a lock-free SPSC byte
ring (1 MB memblock, records never wrap: a WRAP marker skips the tail) and a worker thread (pinned to `core`, default 2) replays the
records in order into the GXM backend. Off = the wrapper is never created; nothing in the D3D9 front end or the GXM backend changes.
- State: a DELTA per draw/clear/present (only categories in `st->dirty`, only entries whose dirty bit is set, plus the masks); the
  worker keeps a full `sa2v_gfx_state` and applies it (clearing the previous record's masks first, as the front end's clear_dirty
  does), so the GXM backend sees the same bytes, dirty masks included. First record and every record after a device
  create/reset/destroy carry the whole state (11.4 KB). `verify=1` keeps a mirror on the producer and re-sends the whole state when a
  delta disagrees with the real state (counts `verify ... bad N`): the safety net for a front-end write that forgets its dirty bit.
- Copied into the ring: UP vertex/index bytes (the guest reuses its buffer at once), clear rects, resource-update bytes, shader tokens
  and declarations, all descriptors by value. A record whose payload exceeds half the ring (big texture uploads) is executed on the
  caller's thread after waiting until the worker is idle (`direct` count); so are on_call/on_d3dx (GXM has none).
- Synchronisation: ordering covers Lock/Unlock, resource create/destroy, render-target changes and Clear (the worker executes them
  between the same draws as before). Device create/reset/destroy wait for the worker (fence). Present is asynchronous; Present N waits
  until the worker finished Present N - `frames_ahead` (default 1). `sa2v_gfx_thread_fence()` before reading GXM stats exactly.
- Wake-ups: the worker polls `spin` times, then sleeps on a semaphore; the producer wakes it only every `batch` records (32) or at
  Present / a wait (Dekker handshake with seq_cst fences; a spare semaphore token only costs one extra loop).
- Profiler: the backend's 0xFD00xx phases go to `sa2v_gfx_thread_fn` after `sa2v_gxm_phase_sink(&sa2v_gfx_thread_fn)` (not the main
  thread's `sa2v_cur_fn`); worker 0xFD0030 sleeping, 0xFD0031 applying a state record, 0xFD0032 between records. Main thread
  (`main_phase`) 0xFD0020 waiting for ring space, 0xFD0021 fence, 0xFD0022 frames_ahead wait.
- Stats line `GXMTHREAD ...` (`sa2v_gfx_thread_stats_line`): records/KB, kicks, worker sleeps, wraps, ring peak, state full/delta/avg/max,
  direct calls, caller waits (count/ms per kind), presents done/sent, verify checks/bad.
Host evidence (`make -C runtime test-gfx-thread` / `tsan-gfx-thread`, tests/test_gfx_thread.c): an inner backend hashes every call
(kind, arguments, payload bytes and the whole state incl. dirty masks); direct vs threaded sequences IDENTICAL for 200k random codec
round trips, 3 synthetic streams x 5 configs (64 KB ring/batch 1/spin 0, slow inner + ring full, frames_ahead 0/1/3, verify), the
recorded Metal Harbor stream (build/renderer-stream-01/mh300: 101,352 backend calls, 351 frames) and the boot stream
(build/glue-boot.sa2s: 106,552 calls, 670 frames) through `tests/gfx_thread_ops.py STREAM | test_gfx_thread --ops -` (mini front
ends with sa2v_d3d9.c's setter rules in lockstep); ThreadSanitizer clean on synthetic + Metal Harbor. Negative control: a render-state
write without its dirty bit breaks the digest with verify=0 and is repaired (and reported) with verify=1.
Real front end: a host City Escape run (boot_stage 13, 950 frames) with `SA2V_GFX_TAP` recorded 753,552 backend calls from
sa2v_d3d9.c itself (717 DrawPrimitive/DrawIndexedPrimitive + 64 UP draws per frame); replayed direct vs threaded: IDENTICAL in all 4
configs, verify mode 746,687 state records checked, 0 bad (the front end sets every dirty bit it should), GXM host stub counts equal.
Measured: mean delta 87 B (City Escape) / 104 B (Metal Harbor) / 42 B (boot), max 680 B; ring traffic 247 KB per City Escape frame
incl. UP data; the 1 MB ring peaked at 0.9-1.0 MB (texture loading), 5 direct calls (uploads > 512 KB).
Host-only research hook: `SA2V_GFX_TAP=file[.gz]` makes sa2v_d3d9_attach record the exact backend call stream (d3d9/sa2v_gfx_tap.c),
replayable with `test_gfx_thread FILE` (direct vs threaded + the GXM host stub); not used on the Vita.

## Linked shader specialisation and GPU diagnostics (2026-10-24, helper; host-VERIFIED, Vita UNVERIFIED) — docs/GFX_PERF_LOG.md G1/G6/G7
Switches (run.cfg -> `sa2v_gxm_config`, all default 0 = the behaviour before; old caches keep working: their maps lack the new lines):
- `ps_ivar` (G1): pixel programs with **J lanes** (inputs that only select code paths, e.g. the stage shaders' shadow-mask count
  `v3.z` = TEXCOORD6.z) use `<hash>.ps.jN` when the bound vertex program copies a constant to that output (**O** line: 5507/ecae
  `o7.z = c155.x`). Key = K lanes (pixel constants) + J lanes (vertex constants); `<hash>.ps.ivar` lists `<variant> <bits...>`;
  misses go to `wanted_ivariants.txt` (bits `ffffffff` = lane not a draw constant). The variant folds K+J (`--fold`) and drops
  dead code, unread inputs and samplers (`--dce`): 98fa with n = 3 samples 3 textures instead of 6, n = 2: 2.
- `vs_prune` (G6): the vertex program is replaced by `<name>.o<mask>` (same Cg minus the outputs the pixel program does not read;
  mask bit i = TEXCOORDi, 8+i = COLORi, 10 = FOG; POSITION/PSIZE always kept); misses go to `wanted_vskeep.txt`. City Escape
  host stream: VS 5507 + PS 04e3 (85 % of draws) keeps POSITION, TEXCOORD3, TEXCOORD7 of 9 outputs.
- `mask_res` / `mask_fmt8` / `ps_nopow` (2026-10-27, docs/GFX_PERF_LOG.md "Cheaper shadows"): the game's 512x512 shadow masks get an
  N x N (multiple of 32) and/or 8-bit U8_R GXM surface while the game keeps its 512x512 view (target sx/sy scale the viewport, scissor
  and clear rects; the receivers sample normalised coordinates); `ps_nopow` rewrites the stage pixel programs' final pow(1/1.1)
  into the identity at load time (rewrite_nopow; the GXP cache key is the rewritten text). run.cfg `mask_res=256`, `mask_fmt=8`, `ps_nopow=1`.
- `diag_frag`, `diag_noraster`, `diag_nodraw` (G7, TEST ONLY, wrong images): every game draw uses a constant-grey fragment program
  (no textures/alpha test; blending kept) / is region-clipped (CLIP_ALL: vertices shaded, no pixels) / is not submitted.
- GPUSTAT "work" line: + `vertices` (index count of game draws), `x VS output vec4s` (vertices x outputs incl. POSITION, from Q lines),
  linked hit/miss counters, diag flags.
Map lines (make_shader_cache.py writes `L 1` plus): VS `Q usage index` (outputs), `O usage index lane reg rlane` (constant output
lanes); PS `P usage index` (inputs read), `J usage index lane`. Parsed by `sa2v_gxm_map_parse`; keys/masks by `sa2v_gxm_ivar_key`,
`sa2v_gxm_prune_mask` (portable, unit-tested in test_gxm_util.c).
Cache loop (all host, no Vita round trip needed): record a stream (`SA2V_PROF_NULLGFX=0 SA2V_REC=... tools/profile/run_gfxdiag.sh`),
`python3 -I tools/shaders/wanted_from_stream.py STREAM CACHE` (same picks as the backend) -> `make_shader_cache.py CACHE tokens...
--gen-flags=--no-half --wanted-ivar CACHE/wanted_ivariants.txt --wanted-vskeep CACHE/wanted_vskeep.txt`, repeat once (pruned programs
of the new pixel variants), copy `*.jN.*`, `*.o????.*`, `*.ivar` and the regenerated base `.map` files (`.cg` unchanged) to ux0:data/sa2v/shaders/.
Exact K / identity variants (gpu-variants branch, docs/GPU_PIXEL_STUDY.md P1/P2; generator options, default off, the default
output is byte-identical to before: all 344 files of build/shader-cache-linked regenerate unchanged): `--var-fold` builds pixel
K variants like the linked ones (selections with a known condition become copies), `--key-lanes FILE` adds identity lanes
(tools/gpu2/key_lanes_c70.txt: c70.xyz of 04e3 / 98fa) to a base map's K lines (base .cg unchanged; every .var/.ivar row of that
program then carries them), `--ident` drops `x * 1.0` in variants, `--tag T` names new variants `.k<T>n` / `.j<T>n`. Packages and
proofs: `tools/gpu2/build_variants.sh`, `tools/gpu2/variant_exact.py` (base vs variant under 4 lerp lowerings),
`tools/gpu2/addlanes.py` (old rows -> new key layout). Runtime unchanged: shd_pick / shd_pick_linked read the files as before.
Host evidence: `tools/shaders/test_linked_variants.py` (base vs variant Cg evaluated by tools/shaders/cg_eval.py; pruned VS = base
minus outputs, line by line). Not tested: vitaShaRK compile of the variants, GPU timing.

## ps_cheap and kvar_live (2026-12-03, branch ps-cheap; host-VERIFIED, Vita UNVERIFIED)
`ps_cheap` (run.cfg / ab_live key, values 0..3, default 0): pixel-program siblings `<name>.c<f>` made at first use by
`sa2v_gxm_cheap_ps` (sa2v_gxm_util.c) from the cached Cg text, then compiled like any other program (one ~0.35 s compile each, cached .gxp).
- bit 1 (C70): when the draw's D3D c70.xyz are exactly 1.0f (the colour multiplier; checked per draw by the backend, `cheap_flags`), the final
  `oC0.xyz = T.xyz * uC[k].xyz` becomes `oC0.xyz = T.xyz` and uC[k] moves into the gamma constant `cN.Q * uC[k].xyz` (uniform-only, which the
  compiler hoists to the secondary program). x * 1.0f == x for every float32 (build/test_ps_cheap --exhaustive), 0.90909094f * 1.0f is the same
  constant: bit-exact. 2 USSE instructions fewer per pixel on the stage programs (98fa j7 28 -> 26 in the Vita3K disassembly).
- bit 2 (SEL): `lerp(cA.a, cB.b, (float)(X >= 0.0))` becomes `((X >= 0.0) ? cB.b : cA.a)` when both are constants of the def table and the
  lerp is exact at weight 0 and 1 in float (fb - fa exact, fa + (fb - fa) == fb): the shadow-receiver threshold 1.0 / 0.25. ~1 instruction.
- Refused (program left alone): c70 read twice, no single gamma multiply, a def slot at c70. GPUSTAT PSCHEAP line: draws, draws on a sibling,
  plain draws (of them c70 != 1), siblings built / unusable. Proof: `tools/gpu2/cheap_exact.py CACHE build/test_ps_cheap` (every program of a
  cache, cg_eval float32, 4 lerp lowerings, random + full 8-bit texel sweep, negative control c70 = 0.5 must differ).

`kvar_live` (run.cfg / ab_live key, default 1): 0 makes shd_pick ignore every K variant (.var) so a package can be A/B-tested in one boot.
`tools/gpu2/build_kpack.sh` builds the K-variant package for the tuples the card logged in wanted_variants.txt (`--var-fold --tag k`);
`tools/gpu2/kpack_exact.py` checks it with draw-realistic constants (variant_exact.py's [-2, 2] constants make the base's unselected fog branch
overflow, which says nothing about the variant).

## vs_fold: folded stage vertex programs (2026-12-04, branch vs-fold; host-VERIFIED, Vita UNVERIFIED)
run.cfg `vs_fold=1` (live A/B key `vs_fold`, 0/1; needs the key in run.cfg at boot, `vs_fold=0` = rows loaded but unused; key absent
(default) = no `.fold` file is read and the draw path is the one before). For VS 5507 (stage land, ~85 % of draws) the GPU runs a
straight-line program instead of the 4-light loop with branches:
- `<stem>.fold` (tools/gpu2/vsfold_pkg.py): line `L c40.x ... c140.x` = the fold lanes (the ten K lanes + the per-light flags c70-73.x /
  c78-81.x, which the K lines leave out because the loop reads them through aL), then rows `<variant> <bits|*> ...` (`*` = proven
  don't-care: c70-73 when c52.x <= 0.5, c78-81 when c54.x <= 0.5; they only meet a multiply by that 0). A separate file: more K lines in
  the base map would make older eboots refuse it (SA2V_GXM_MAXSEL 16, "bad K line").
- Draw: row of the vertex constants (`vfold_row`, last-key cache, re-checked on the fast path when VSF is dirty) + the vs_prune mask of
  the bound pixel program -> `<variant>.o<mask>` (or `<variant>` when nothing is pruned), loaded/compiled on the loader thread
  (var_async); until it is ready, or when the row / file is missing, the draw uses exactly the program it used before (K variant or
  pruned base). Misses -> `wanted_vfold.txt` "<stem> <mask> <bits...>" (feed back with vsfold_pkg.py --tuples).
- Program text = make_shader_cache's vertex-variant path: loop unrolled, fold lanes as literals, `--vs-keep` for the mask; no
  generator-side folding (the compiler folds the literals). Every data operation is the base program's.
- GPUSTAT VSFOLD line: draws of shaders with a .fold, on a folded program / as before, picks without a row, rows without their program,
  programs loaded / unusable.
- Proof: tools/gpu2/vsfold_exact.py (cg_eval extended to vertex programs with for/if): base `.o<mask>` (rolled loop) vs folded program,
  bit-identical outputs under 4 lerp lowerings, '*' lanes randomised incl. NaN, a flipped lane must differ. Census of the draw tuples:
  tools/gpu2/vsfold_census.py (host streams). Instruction counts of pulled GXPs: tools/gpu2/gxp_count.py.
