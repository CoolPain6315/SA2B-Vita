/* Native GXM backend for the D3D9 front end (runtime/d3d9/sa2v_d3d9.h: sa2v_gfx_backend). Design and open items: gxm/README.md.
 * On the Vita (__vita__) this drives the GPU; on the Mac the same API is a counting no-op so the runtime still builds and tests. */
#ifndef SA2V_GFX_GXM_H
#define SA2V_GFX_GXM_H
#include "sa2v_d3d9.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const char *cache_dir;          /* shader cache, default "ux0:data/sa2v/shaders" */
    const char *log_path;           /* default "ux0:data/sa2v/gxm.log" */
    uint32_t pool_mb;               /* CDRAM pool for textures / vertex / index buffers (default 40) */
    uint32_t param_buffer_kb;       /* GXM parameter buffer (LPDDR); 0 = SCE_GXM_DEFAULT_PARAMETER_BUFFER_SIZE */
    uint32_t ring_kb;               /* per-frame UP vertex ring slice (default 1024) */
    int      finish_each_frame;     /* 1 (default, proven in poc/gxm-replay): sceGxmFinish at Present, so rings and freed memory are safe to reuse */
    int      compile_on_device;     /* 1 (default): compile .cg to .gxp with vitaShaRK when no cached .gxp exists */
    int      debug_white_tex;       /* diagnostics: every texture is the 8x8 white dummy (is the texture path at fault?) */
    int      draw_points;           /* 1 = draw D3DPT_POINTLIST as GXM points (drew big orange squares on the Vita); 0 (default) = skip them */
    int      rt_finish;             /* 1 = sceGxmFinish after every render-target scene (the old, proven-safe behaviour); 0 (default) = rely on GXM scene order */
    int      no_defer_clear;        /* 1 = never defer a back-buffer Clear to the next back-buffer scene (old behaviour) */
    int      log_draws;             /* 1 = log every refused draw reason up to 8 times each (default 1); 2 = also a line per scene */
    int      log_ui_draws;          /* temporary: log each distinct small bottom-right sprite / line draw once */
    /* per-draw CPU savings (2026-10-23, all on by default; 1 = back to the old code path, for A/B tests and as fallbacks) */
    int      no_fast_pipe;          /* 1 = validate shaders/state/layout/programs/target on every draw (no "same pipeline as the last draw" reuse) */
    int      no_uniform_memcpy;     /* 1 = always sceGxmSetUniformDataF (no memcpy into the reserved buffer, even where the layout self-check passed) */
    int      no_incr_consts;        /* 1 = refresh a program's constants by comparing every register it reads (no dirty-register update) */
    int      no_tex_cache;          /* 1 = rebuild the sampled texture descriptor (4-5 GXM setters) on every bind */
    uint32_t stat_every;            /* frames between GXMSTAT log lines (per-frame draw/upload/texture counts); 0 = never (default 600) */
    /* GPUSTAT (2026-10-23): where Present waits, GPU time per frame, scenes/targets/draws, texture creation and uploads.
     * Three "GPUSTAT" lines every gpustat_every presents or 10 s, whichever comes first; 0 = never (default 120). Always on:
     * a few clock reads per scene and per Present, counters elsewhere (no per-draw syscalls). */
    uint32_t gpustat_every;
    void (*gpustat_sink)(const char *line);   /* optional: each GPUSTAT line also goes here (e.g. the app's log.txt) */
    /* speed switches (2026-10-23, all off = the behaviour before) */
    int      rt_prebuild; int rt_tiled;   /* rt_prebuild (ce60 12-09): free render-target slots built at the first 512x512 target, 0 = off. rt_tiled: 1 = render-target textures (sides multiple of 32) are TILED colour surfaces sampled as tiled textures (faster texture cache use than linear) */
    int      scene_merge;           /* 1 = a D3D EndScene does not end the GXM scene: fewer scenes (each back-buffer scene loads/stores the whole 960x544 surface) */
    int      depth_keep;            /* 1 = the back buffer's depth survives a scene split inside one frame: every back-buffer scene stores its
                                     * depth and the second and later ones of a frame load it (otherwise each scene starts at depth 1.0, so
                                     * effects drawn after a split are no longer hidden by the scenery: candidate cause of the faint white
                                     * flicker on results screens, 2026-10-27 graphics helper, UNVERIFIED). Costs about one 960x544 depth
                                     * store per scene (ESTIMATE 0.3-0.6 ms GPU/frame), so off by default; run.cfg depth_keep=1 */
    uint32_t main_scenes_per_frame; /* scenesPerFrame of the back-buffer render target (0 = 4) */
    uint32_t rt_scenes_per_frame;   /* scenesPerFrame of render-target textures (0 = 1) */
    int      diag_half_res;         /* diagnostic: draw the game at half size (top-left quarter of the screen): fps up a lot = fragment-bound GPU */
    /* shadow-mask cost (2026-10-27 helper, off = the behaviour before; docs/GFX_PERF_LOG.md "Cheaper shadows") */
    uint32_t mask_res;              /* 32..480 (multiple of 32): every 512x512 render-target texture (SA2's projected-shadow masks) gets an
                                     * N x N GXM surface; the game keeps its 512x512 view (viewport, scissor and clear rects are scaled), the
                                     * receivers sample normalised coordinates, so the projection is unchanged. 256 = 1/4 of the mask
                                     * clear/store/sampling bandwidth, softer mask edges (ESTIMATE); 0 = off */
    int      mask_fmt8;             /* 1 = those surfaces are 8-bit single channel (U8_R, sampled as U8_R111): the mask shader writes 1.0 and
                                     * every receiver reads .x only (VERIFIED in the .cg), so exact; 4x less bandwidth than A8B8G8R8 */
    int      ps_nopow;              /* 1 = the stage pixel programs' final pow(colour, 1/1.1) (3 log2 + 3 exp2 per pixel) is removed from the
                                     * Cg at load time (rewrite_nopow): mid-tones ~6 % darker, 6 complex ops less per shaded pixel (visual
                                     * compromise, docs/FPS_BRIEF_20261027.md) */
    int      shark_opt;             /* -1 (default) = shark_compile_shader as before; 0..4 = SHARK_OPT_SLOW..UNSAFE through
                                     * shark_compile_shader_extended (2026-12-03 GPU study). Any value >= 0 also changes the GXP cache key,
                                     * so programs compiled one way are never read back the other way. */
    int      ld_after_vfs;          /* 1 = the variant loader thread starts its jobs after the boot VFS index listing (2026-12-03) */
    int      shark_fast;            /* with shark_opt >= 0: bit 0 fastmath, bit 1 fastprecision, bit 2 fastint (default 0) */
    /* (2026-10-23 evening, off = the behaviour before) */
    int      pipe_any_prim;         /* 1 = the "same pipeline" fast path also holds when only the primitive type, UP-ness or indexed-ness
                                     * changed (phases 1-3 read none of them): host replay of Metal Harbor, fast-path hits 58 % -> 95 % */
    /* linked shader specialisation (2026-10-24, off = the behaviour before; cache files from make_shader_cache.py, README) */
    int      ps_ivar;               /* 1 = pixel programs with J lanes (inputs the vertex program sets to a draw constant, e.g. the stage
                                     * shaders' shadow-mask count) use <ps>.jN variants with those lanes folded and the dead texture
                                     * fetches removed; tuples without a variant go to wanted_ivariants.txt (exact; G1) */
    int      vs_prune;              /* 1 = a vertex program is replaced by <vs>.o<mask> without the outputs its pixel program never reads;
                                     * missing ones go to wanted_vskeep.txt (exact; G6) */
    /* GPU diagnostics (2026-10-24, TEST ONLY: wrong images; G7: where do the ~22 ms of GPU time that do not scale with pixels go?) */
    int      diag_frag;             /* 1 = every game draw uses a 1-instruction fragment program (constant grey, no textures, no alpha
                                     * test; blending kept): removes texture fetches and fragment ALU */
    int      diag_noraster;         /* 1 = every game draw is region-clipped away (vertex processing and tiling stay, no pixels) */
    int      diag_nodraw;           /* 1 = game draws are validated but not submitted (scenes, clears, tile loads/stores stay) */
    /* GPU pixel study P3 (2026-10-28, off = the behaviour before; HYPOTHESIS under test, docs/GPU_PIXEL_STUDY.md section 7) */
    int      bb_alpha;              /* 1 = back-buffer draws with colour mask R|G|B (7) also write alpha (mask 15), so the fragment program
                                     * needs no read-modify-write mask (possibly what keeps SGX from deferring "opaque" pixels). Picture-exact
                                     * while the back buffer's alpha is never read: no StretchRect/GetRenderTargetData/GetFrontBufferData in
                                     * this port, display and screenshots ignore alpha. A back-buffer draw that blends with a destination-
                                     * alpha factor (7, 8, 11) switches it off for the rest of the session and logs "bb_alpha off". */
    /* shader-variant stall fixes (2026-10-28, off = the behaviour before; work/gpuvar/RESULT.md) */
    int      var_preload;           /* bits: 1 = load every K variant of <stem>.var when the shader is created (boot), 2 = the same for
                                     * the linked variants of <stem>.ivar, 4 = also their alpha-test sibling GREATER 64 (.at5_64, the only
                                     * one City Escape uses), 8 = the .at5_64 sibling of every base pixel program, 16 = every pruned
                                     * vertex program <vs>.o<mask> the cache directory holds (vs_prune), 32 = with var_async, bits 1/2/16
                                     * are queued on the loader thread at boot instead of read on the render thread (boot stays short;
                                     * a variant's .at5_64 is queued the moment the variant arrives). Same programs as the lazy first-use
                                     * path (which then finds them loaded or pending), so exact; moves the 3 card reads per variant and
                                     * any first-run compile out of gameplay. Install set (docs/SHADERB_INSTALL.md): 63. */
    int      var_async;             /* 1 = K variants, linked variants and pruned vertex programs not loaded yet are read (and compiled
                                     * if needed) by a low-priority loader thread; draws use the exact fallback (dynamic base, plain
                                     * program, unpruned vertex program) until they are ready. Alpha-test siblings have no exact fallback:
                                     * they stay synchronous (preload them with var_preload 4/8). Logs GXMIO per GPUSTAT window. */
    int      var_compile_max;       /* > 0: at most N on-device compiles during var_preload (boot); the rest are logged "boot compile
                                     * of X skipped", left for first use and, with var_async, compiled and cached by the loader thread */
    int      io_async;              /* 1 = informational gxm.log lines and the wanted_*.txt appends go through the low-priority writer
                                     * thread (as GPUSTAT does); error/setup/refusal lines stay synchronous. A line that does not fit in
                                     * the 16 KB ring is dropped and counted (never blocks the GXM thread on a slow card). */
    int      shd_prefetch;          /* 1 = shader-cache files listed in <cache>/shd_prefetch.txt (render-thread reads after the first
                                     * Present of earlier boots, learned through the io_async writer) are read into RAM at device
                                     * creation by a low-priority thread on cores 1-2; read_file serves them (same bytes) or falls back
                                     * to the synchronous read. Logs SHDPF per GPUSTAT window. */
} sa2v_gxm_config;
void sa2v_gxm_config_default(sa2v_gxm_config *c);

/* Returns the backend by value (like sa2v_rec_backend). c may be NULL (defaults). */
sa2v_gfx_backend sa2v_gfx_gxm_backend(const sa2v_gxm_config *c);

typedef struct {
    uint32_t scenes, draws, draws_up, clears, presents, finishes;
    uint32_t refused_draws, refused_clears;     /* nothing was submitted for these: every refusal is also in the log with its reason */
    uint32_t gxm_errors, setup_errors;          /* failed GXM calls / failed resource setup */
    uint32_t vprogs, fprogs, shaders_loaded, shaders_compiled, shaders_missing, variant_hits, variant_misses;
    uint32_t tex_created, tex_unusable, tex_fallback_draws, buf_created, rt_created, renames, ring_overflows, pool_failures;
    uint32_t rt_reused, rt_freed, point_draws, points_skipped;
    uint32_t clears_deferred, clears_free_depth;   /* back-buffer Clears deferred to the next back-buffer scene; depth clears skipped (fresh scene) */  /* render-target slots served again / destroyed; point-list draws drawn / skipped */
    /* per-draw work counters (GXMSTAT log line) */
    uint32_t fast_pipe_hits;                    /* draws that reused the last draw's validated pipeline */
    uint32_t vs_uploads, ps_uploads, uniform_bytes, uniform_memcpy;   /* default-uniform-buffer uploads; bytes; of them by memcpy */
    uint32_t consts_incr, consts_full;          /* constant refreshes by dirty registers / by full compare */
    uint32_t tex_binds, tex_desc_hits;          /* sceGxmSetFragmentTexture calls; descriptors reused from the per-texture cache */
    uint32_t ub_layout_ok, ub_layout_bad;       /* programs whose uniform layout self-check allowed / refused memcpy uploads */
    uint32_t ivar_hits, ivar_misses;            /* ps_ivar: pipeline builds that found / missed a linked pixel variant */
    uint32_t prune_hits, prune_misses;          /* vs_prune: pipeline builds that used / lacked a pruned vertex program */
    uint32_t d3dx_copies, d3dx_copy_refused;    /* D3DXLoadSurfaceFromSurface back buffer -> texture copies done / ignored (logged) */
} sa2v_gxm_stats;
const sa2v_gxm_stats *sa2v_gxm_stats_get(void);

/* Sticky status for the front end: 0 = no problem since the last call to sa2v_gxm_status_clear; otherwise the number of refused
 * draws/clears + failed GXM calls + setup errors, and *msg (may be NULL) is the most recent reason. A GXM call that fails is also
 * logged; the backend never draws with a resource it could not validate. */
uint32_t sa2v_gxm_status(const char **msg);
void sa2v_gxm_status_clear(void);

#ifdef __cplusplus
}
#endif
void sa2v_gxm_request_shot(const char *path);   /* next Present saves the back buffer as a BMP */
/* pt1205j S3d (native/sa2v_veil.h): a character picker opened: capture the frame of the next Present into the picker veil's texture (blurred, tinted; one job on
 * the screenshot writer thread, no per-frame cost). sa2v_gxm_veil_ready() = 1 once the texture holds that capture (0 again after the next request, or when the
 * texture is destroyed / absent: the picker then keeps its flat dim). Any thread. */
void sa2v_gxm_veil_request(void);
int  sa2v_gxm_veil_ready(void);
extern int sa2v_gxm_veil_grab_alpha, sa2v_gxm_veil_grab_gain;   /* the grab's tint alpha (0..256) and brightness gain (256 = x1) */
int  sa2v_gxm_veil_grab_front(void);              /* pt1205j cw_veil_hold=2: build the veil from the last presented frame now (1 = done) */
int  sa2v_gxm_veil_waiting(void);                 /* pt1205j: 1 = a capture was asked and no frame has been taken yet */
/* pt1205j shd_stage (run.cfg shd_stage=1, default 0; sa2v_shd_stage.h): the per-level shader list read during the level's load.
 * hook: called by native/sa2v_menu.c at each entry (enter 1) / exit (enter 0) of the stage load loop 0x428740 with the level and GameMode. */
extern int sa2v_gxm_shd_stage;
void sa2v_gxm_shd_stage_hook(int enter, int level, uint32_t mode);
extern int sa2v_gxm_veil_min_draws;               /* pt1205j: frames with fewer draws are not captured (0 = any; run.cfg cw_veil_hold=1 -> 3) */
void sa2v_gxm_set_ivar_live(int on);           /* ps_ivar_live: 0 = linked variants ignored (plain programs), 1 = normal; any thread, latched at the next draw */
/* where the backend writes its profiler phases (0xFD00xx): NULL = sa2v_cur_fn (default). With the GXM submission thread
 * (gxm/sa2v_gfx_thread.h) pass &sa2v_gfx_thread_fn so the worker's phases do not overwrite the main thread's marker. */
void sa2v_gxm_phase_sink(volatile uint32_t *p);
/* frametrace: cumulative display-queue callback counters (GPU-done frames, GPU us, vblank-wait us, submit->done latency us); host stub: zeros */
void sa2v_gxm_cb_snapshot(uint32_t out[4]);
#endif
