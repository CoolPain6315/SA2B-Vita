/* Native GXM backend for the D3D9 front end (sa2v_gfx_backend). See gxm/README.md for the design, the shader cache and what is untested.
 *
 * Reuses the pieces proven by poc/gxm-replay/src/main2.c (stage 2 replay of a Metal Harbor frame): display buffers, contexts, shader
 * patcher, DXT/ARGB -> swizzled textures (y in the even Morton bits), per-draw-state shader variants, constant upload through register
 * maps, the UP vertex ring, render-target passes ended with sceGxmFinish.
 *
 * SAFETY RULES (a GPU crash powers the Vita off):
 *   - every GXM/patcher/shark return value is checked; a failure is logged, counted (sa2v_gxm_status) and never ignored;
 *   - a draw is validated completely (shaders, layout, samplers, textures, vertex/index ranges, ring space) BEFORE the first GXM call
 *     that depends on it; any failure refuses the draw (nothing submitted) and logs the reason;
 *   - every sampler of the bound fragment program has a texture (a dummy 8x8 when the game bound none); every vertex attribute has a stream;
 *   - no resource is released while the GPU may still read it (frees are deferred until after the frame's sceGxmFinish);
 *   - no exit(): a broken device refuses everything and the runtime keeps running.
 */
#include "../crt/sa2v_hc.h"
#include "sa2v_gfx_gxm.h"
#include "sa2v_gxm_standin.h"
extern unsigned sa2v_cs_texfb, sa2v_cs_poolx;   /* cut_sweep counters, defined below (shot section) */
#include "sa2v_gxm_util.h"
#include "sa2v_pkt_apply.h"
#include "sa2v_gxm_fast.h"
#include "sa2v_gxm_idx.h"
#include "sa2v_gxm_fogskip.h"
#include "sa2v_gxm_bcull.h"   /* hunt-sh gxm_bcull: per-draw box frustum cull (merge point: hook after fog_skip in draw_core) */
#include "sa2v_gxm_atoff.h"
#include "sa2v_pace.h"
#include "../d3d9/sa2v_upload_cache.h"
#include "../native/sa2v_veil.h"
#include <stdarg.h>
#include <stdio.h>
#if defined(__ARM_NEON)
#include <arm_neon.h>
#endif
#include <stdlib.h>
#include <string.h>

#define GXM_VERSION_TAG "sa2v-gxm-1"

void sa2v_gxm_config_default(sa2v_gxm_config *c) {
    memset(c, 0, sizeof *c);
    c->cache_dir = "ux0:data/sa2v/shaders";
    c->log_path = "ux0:data/sa2v/gxm.log";
    c->pool_mb = 40;
    c->param_buffer_kb = 0;
    c->ring_kb = 1024;
    c->finish_each_frame = 1;
    c->compile_on_device = 1;
    c->shark_opt = -1;
    c->log_draws = 1;
    c->stat_every = 600;
    c->gpustat_every = 120;
}

static sa2v_gxm_stats g_stats;
static uint32_t g_status_count;
static char g_status_msg[260];
const sa2v_gxm_stats *sa2v_gxm_stats_get(void) { return &g_stats; }
uint32_t sa2v_gxm_status(const char **msg) { if (msg) *msg = g_status_msg[0] ? g_status_msg : NULL; return g_status_count; }
void sa2v_gxm_status_clear(void) { g_status_count = 0; g_status_msg[0] = 0; }

#ifndef __vita__
/* ======================================================================================== host stub
 * Counts calls and draws nothing, so the runtime links and its tests run on the Mac. */
static void h_device(void *c, const sa2v_gfx_device_desc *d) { (void)c; (void)d; }
static void h_void(void *c) { (void)c; }
static void h_scene(void *c) { (void)c; g_stats.scenes++; }
static void h_clear(void *c, const sa2v_gfx_state *s, const sa2v_gfx_clear *k) { (void)c; (void)s; (void)k; g_stats.clears++; }
static void h_draw(void *c, const sa2v_gfx_state *s, const sa2v_gfx_draw *d) { (void)c; (void)s; (void)d; g_stats.draws++; }
static void h_draw_up(void *c, const sa2v_gfx_state *s, const sa2v_gfx_draw *d, const void *v, uint32_t vb, const void *i, uint32_t ib) {
    (void)c; (void)s; (void)d; (void)v; (void)vb; (void)i; (void)ib; g_stats.draws_up++;
}
static void h_present(void *c, const sa2v_gfx_state *s) { (void)c; (void)s; g_stats.presents++; }
static void h_draw_packet(void *c, const sa2v_gfx_state *s, const sa2v_pkt_record *r, const void *dl, uint32_t db) {
    (void)c; (void)s; (void)dl; if (!sa2v_pkt_delta_check(r, dl, db)) g_stats.draws++;
}
static void h_res(void *c, const sa2v_gfx_resource *r) { (void)c; (void)r; }
static void h_upd(void *c, const sa2v_gfx_resource *r, const sa2v_gfx_update *u) { (void)c; (void)r; (void)u; }

void sa2v_gxm_phase_sink(volatile uint32_t *p) { (void)p; }
void sa2v_gxm_cb_snapshot(uint32_t out[4]) { out[0] = out[1] = out[2] = out[3] = 0; }
sa2v_gfx_backend sa2v_gfx_gxm_backend(const sa2v_gxm_config *cfg) {
    (void)cfg;
    sa2v_gfx_backend b;
    memset(&b, 0, sizeof b);
    b.name = "gxm (host stub: counts only)";
    b.device_create = h_device; b.device_reset = h_device; b.device_destroy = h_void;
    b.begin_scene = h_void; b.end_scene = h_scene;
    b.clear = h_clear; b.draw = h_draw; b.draw_up = h_draw_up; b.present = h_present;
    b.resource_create = h_res; b.resource_update = h_upd; b.resource_destroy = h_res;
    b.draw_packet = h_draw_packet;
    return b;
}

#else
/* ======================================================================================== Vita implementation */
#include <psp2/display.h>
#include <psp2/gxm.h>
#include <psp2/io/dirent.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/shacccg.h>
#include <malloc.h>
#include <vitashark.h>
#include "sa2v_shd_prefetch.h"
#include "sa2v_shd_stage.h"
#ifdef SA2V_RAZOR
#include "razor/sa2v_razor.h"   /* Sony Razor GPU recorder, test builds only (cmake -DSA2V_RAZOR=ON, run.cfg razor=) */
#endif
#include <psp2/kernel/clib.h>

#define W 960
#define H 544
extern uint32_t sa2v_rq_up_n[16];   /* sa2v_gfx_thread.c: native render queue UP-data byte counters */
extern uint32_t sa2v_rq_t[32]; extern volatile int sa2v_rq_time;   /* sa2v_gfx_thread.c: per-core timing (rq_time=1) */
extern int sa2v_rq_up;              /* sa2v_nrq.c: rq_up at boot decides the ring layout (4 slices) */
#define NBUF 3
#define SEQ_MAX 16384u              /* largest non-indexed draw (vertices): the sequential index list and the zero stream cover it */
#define MAX_MAXRT 40              /* render-target texture slots; freed slots are reused (Wave 44: 40 slots with rt_prebuild=24 so Chao/CE never stall) */
#define MAX_RTDEPTH 4             /* shared depth buffers, one per render-target size */
#define MAX_VPROG 512
#define MAX_FPROG 1024
#define MAX_DEFER 4096
#define MAX_AT 4
#define MAX_PR 24                    /* pruned siblings per vertex program: the linked cache ships 22 .o<mask> files per base VS (var_preload 16 loads them all) */
#define ALIGN(x, a) (((x) + ((a) - 1)) & ~((a) - 1))
/* AI1: a helper of the draw path with one caller in the COM path (draw_common) and a second one in the Stage 2a packet path
 * (be_draw_packet, the same inlined draw_core): forced inline so the COM path's code stays what GCC generated while it was
 * called once (checked with arm-vita-eabi-nm / objdump: work/phase2/hb/RESULT.md) */
#define AI1 inline __attribute__((always_inline))

/* D3D render state numbers (D3DRENDERSTATETYPE) */
enum { RS_ZENABLE = 7, RS_FILLMODE = 8, RS_ZWRITE = 14, RS_ALPHATEST = 15, RS_SRCBLEND = 19, RS_DESTBLEND = 20, RS_CULL = 22, RS_ZFUNC = 23,
       RS_ALPHAREF = 24, RS_ALPHAFUNC = 25, RS_ALPHABLEND = 27, RS_STENCIL = 52, RS_COLORWRITE = 168, RS_BLENDOP = 171, RS_SCISSOR = 174,
       RS_SEPALPHA = 206 };
enum { RS_POINTSIZE = 154 };
enum { SS_ADDRU = 1, SS_ADDRV = 2, SS_MAG = 5, SS_MIN = 6, SS_MIP = 7 };

/* ---------------------------------------------------------------------------------------- types */
typedef struct {                     /* the constant/sampler/input interface of a program (shared by its alpha-test siblings) */
    sa2v_gxm_map map;
    float *stage;                    /* nconst float4 staging copy of the uC array */
    uint8_t isdef[256];              /* array slots holding def constants (never overwritten by D3D registers) */
    int has_def;
    uint32_t gen;                    /* bumped when stage changes: forces a re-upload for the program in use */
    uint32_t synced;                 /* register-file generation this stage was last refreshed from */
    int16_t slot_of[256];            /* D3D register -> array slot (-1 unread, -2 read twice or a def slot: no incremental refresh) */
    int incr_ok;                     /* every read register has exactly one slot: dirty-register refresh is exact */
} Core;

typedef struct Prog {
    char name[96];                   /* cache stem, e.g. 5507882cdba5.vs, ...vs.k3, ...ps.at5_64 */
    int is_vs, state;                /* state: 0 unloaded, 1 ready, 2 failed */
    Core *core; int owns_core;
    SceGxmProgram *gxp; SceGxmShaderPatcherId pid; int registered;
    const SceGxmProgramParameter *ucp;
    int ub_fast; unsigned ub_off;    /* uniform layout self-check passed: uC is nconst float4 at byte ub_off of the default buffer */
    int nlive, live_reg[SA2V_GXM_MAXSMP], live_unit[SA2V_GXM_MAXSMP];      /* samplers the compiled program really reads */
    const SceGxmProgramParameter *inp[SA2V_GXM_MAXIN];
    char cgstem[96];                 /* the .cg this program derives from (alpha-test variants inject into it) */
    struct { int func, ref; struct Prog *p; int job; } at[MAX_AT]; int nat;   /* job: var_async load pending (ljob index + 1) */
    struct { uint32_t mask; struct Prog *p; int job; } pr[MAX_PR]; int npr;   /* vs_prune: <name>.o<mask> siblings (p NULL = not in the cache; job: var_async load pending, ljob index + 1) */
    struct Prog *inst; int inst_tried;   /* rv2i: the instanced sibling <name>.ri (prog_inst; NULL = unusable) */
    struct Prog *nc; int nc_tried;       /* near_clip=2: the near-plane-clipped sibling <name>.nc (prog_nc; NULL = unusable) */
    struct Prog *ch[3]; uint8_t ch_tried, is_cheap;   /* ps_cheap: siblings <name>.c1/.c2/.c3 (prog_cheap; NULL = none), this program is one */
} Prog;

#define MAXVAR 48
typedef struct {                     /* one D3D shader object */
    char hash[13]; int is_vs, usable;
    Prog *base;
    int nvar; struct { uint32_t key[SA2V_GXM_MAXSEL]; Prog *p; char name[96]; int tried, job; } var[MAXVAR];   /* job: var_async load pending (ljob index + 1) */
    uint32_t last_key[SA2V_GXM_MAXSEL]; Prog *last_prog; int last_valid;
    int nwanted; uint32_t wanted[64][SA2V_GXM_MAXSEL];
    /* ps_ivar: linked variants <hash>.ps.jN keyed by K lanes + J lanes (README "Linked specialisation") */
    int nivar; struct { uint32_t key[SA2V_GXM_MAXSEL + SA2V_GXM_MAXJ]; Prog *p; char name[96]; int tried, job; } ivar[MAXVAR];
    uint32_t ilast_key[SA2V_GXM_MAXSEL + SA2V_GXM_MAXJ]; int ilast_n; Prog *ilast_prog; int ilast_valid;
    int niwanted; uint32_t iwanted[32][SA2V_GXM_MAXSEL + SA2V_GXM_MAXJ];
    struct VFold *vf;                /* vs_fold: <stem>.fold rows and their programs (NULL = no file, or vs_fold absent from run.cfg) */
    int8_t fogk;                     /* fog_skip: 0 not checked yet, 1 a fog-alpha stage program (ps 80f3 / 0a3d, vs 5507), 2 not */
    int8_t mkr;                      /* mk_diag: 0 not checked, 1 receiver program (vs 5507 / ps 98fa, 0a3d), 2 not */
    int8_t atk;                      /* at_off: 0 not checked yet, 1 a program sa2v_gxm_atoff.h reasons about (ps 04e3 / 98fa, vs 5507), 2 not */
} Shd;

typedef struct {
    int idx; SceGxmColorSurface surf; SceGxmDepthStencilSurface ds;
    void *cmem; SceUID cuid; SceGxmRenderTarget *rt; SceGxmSyncObject *sync;
    uint32_t w, h, tex_res;
    int live;                        /* 1 while a D3D texture owns the slot; 0 = free for a texture of the same size */
    int tiled;                       /* colour surface (and its texture view) is TILED (config rt_tiled) */
    int fmt8;                        /* colour surface is U8_R, sampled as U8_R111 (config mask_fmt8; w/h may differ from the D3D size: mask_res) */
    uint32_t wr_frame, wr_draws;     /* shadow-mask check: frame + 1 of the last scene on it, and that scene's clear quads + draws (1 = only the clear) */
    uint32_t last_use;               /* frame + 1 of the last scene on it or draw sampling it (0 = never): reuse waits for the GPU */
    int border0;                     /* a draw sampled it with D3DTADDRESS_BORDER (shadow masks): mask_border keeps its edge ring at 0 */
} RtObj;

typedef struct {
    uint8_t kind, live, usable, is_rt;
    uint32_t used_frame;
    uint32_t w, h, levels, fmt, usage, parent, level, face;
    /* texture */
    SceGxmTexture tex; uint8_t *mem; uint32_t mem_bytes; SceUID own_uid; /* > 0: own memblock (pool fragmented) */ uint32_t gen; int gx_levels, linear, bs; uint32_t pw, ph; int rtidx;
    uint32_t uploaded;   /* bit n: mip level n has received data (D3DX loads a 1-level DDS into an 11-level texture) */
    uint8_t at_lv[16];   /* at_off: per level, a lower bound of every texel's alpha (0 until a whole-level upload proves more; tex_update) */
    uint8_t at_amin;     /* at_off: the minimum of at_lv over the levels GXM can sample (atoff_tex_refresh); 0 = no bound */
    uint8_t veil;        /* pt1205j S3d: the picker veil's texture (its first upload carried sa2v_veil.h's marker): sampled bilinear + clamped, filled by veil_apply */
    /* the last sampled descriptor built from `tex` (tex_with_sampler): reused while tex and the sampler key are unchanged */
    SceGxmTexture smp_tex, smp_base; uint32_t smp_key; uint8_t smp_valid;
    sa2v_upload_cache upl_cache; /* neon18: Core 2 NEON content dedup for hot full-level ARGB uploads (Black Market!) */
    /* buffers: mem / mem_bytes, ibits (index format) */
    uint32_t ibits;
    sa2v_idx_buf ib;     /* idx_draw: vertex-buffer generation for the index-list cache (sa2v_gxm_idx.h) */
    sa2v_idx_buf fb;     /* fog_skip: the same generation rules for the position-AABB cache (sa2v_gxm_fogskip.h; ihi = highest byte an entry covers) */
    /* declaration / shader */
    sa2v_gxm_layout *lay; Shd *shd;
} Res;

typedef struct { uint8_t *p; uint32_t bytes; uint32_t stamp; SceUID uid; } Defer;   /* uid > 0: own memblock */
typedef struct { Prog *vs; uint32_t lay_key; uint32_t stride; SceGxmVertexProgram *prog; int nstreams, dead, zs; } VProg;   /* zs: stream index of the zero stream (0 = none); an instanced program's per-instance attributes are stream 1 */
typedef struct { Prog *vs, *ps; uint32_t key; SceGxmFragmentProgram *prog; } FProg;
typedef struct { int is_rt; int rtidx; uint32_t w, h; float sx, sy; } Tgt;

typedef struct { uint8_t *base; uint32_t pages; uint8_t *bm; uint32_t hint; } Pool;

/* "same pipeline as the last draw" (Gxm.pc, see there) and the Stage 2a packet slots (PktSlot) */
typedef struct {
    int valid; uint32_t epoch, prim, stride; uint8_t up, indexed;
    Shd *vshd, *pshd; Prog *vpick, *ppick, *vp, *pp; VProg *vpr; FProg *fpr; Tgt t;
    const sa2v_gxm_layout *lay; uint32_t bkey; int zf, zw;
    int nc;                          /* near_clip=2: the clipped vertex program was in use (event scene) */
    int cf;                          /* ps_cheap: the sibling flags this pipeline was picked with (cheap_flags) */
    int vfrow, vfused;               /* vs_fold: the .fold row of the vertex constants this pipeline was picked with (-1 none / off); a folded program is in use */
    int tex_valid; Res *tres[SA2V_GXM_MAXSMP];
    uint32_t tid[SA2V_GXM_MAXSMP];   /* packet slots only: the texture id each live sampler was resolved from */
    int bck; int bpos;               /* gxm_bcull (hunt-sh): VS 5507 + FLOAT3 POSITION0 on stream 0, not instanced; bpos = its byte offset */
    int fogk; int fpos;              /* fog_skip: this pipeline can be proven dead per draw (sa2v_gxm_fogskip.h; RS / shaders / layout are part of the pipeline key); position offset */
    int ao;                          /* at_off: this pipeline was built WITHOUT the alpha-test program (a per-draw proof: a draw whose proof differs misses) */
} PipeCache;

typedef struct {
    int ready, broken;
    sa2v_gxm_config cfg;
    SceUID log_fd;
    SceGxmContext *ctx; SceGxmShaderPatcher *patcher;
    uint32_t dw, dh; float sx, sy;               /* the game's back buffer size and scale to 960x544 */
    float sx0, sy0;                              /* res_*: the full-size scale (sx/sy = sx0/sy0 x 0.75 while a frame renders at 720x408) */
    uint32_t backbuffer_id, depth_id;
    SceGxmRenderTarget *rt_main; void *color[NBUF]; SceGxmColorSurface surf[NBUF]; SceGxmSyncObject *sync[NBUF];
    SceGxmDepthStencilSurface ds_main; void *depth_mem;
    int back; uint32_t frame; int back_scenes;  /* back_scenes: GXM scenes opened on the back buffer this frame */
    /* memory */
    Pool pool; uint8_t *ring; uint32_t ring_slice, ring_pos, ring_ns, up_split;
    uint16_t *seq_idx; float *zero_stream; uint8_t *scratch; uint32_t scratch_bytes;
    Defer defer[MAX_DEFER]; int ndefer;
    /* resources */
    Res **res; uint32_t nres;   /* resource table in RES_PAGE-entry pages (2026-11-16: one big realloc failed at id 0xB01 with user RAM near 0 -> missing City Escape geometry) */
    RtObj rts[MAX_MAXRT]; int nrt; int rt_prebuilt;   /* rt_prebuilt: config rt_prebuild done (ce60 12-09) */
    struct { uint32_t w, h; void *mem; SceUID uid; } rtdepth[MAX_RTDEPTH]; int nrtdepth;
    unsigned cur_plw;                /* point/line width set on the context (0 = unknown) */
    int cur_poly;                    /* 1 = point polygon mode set on the context */
    int cur_cull;                    /* D3D cull mode currently set on the context; -1 = unknown */
    SceGxmTexture dummy_tex, white_tex, fb_tex;   /* fb_tex: mid-grey stand-in for a texture that could not be allocated (draw stays visible) */
    int fb_ready;
    sa2v_gxm_layout fvf_lay[8]; uint32_t fvf_key[8]; int nfvf;
    VProg vprogs[MAX_VPROG]; int nvprog;
    FProg fprogs[MAX_FPROG]; int nfprog;
    /* clear programs */
    Prog *clear_vs, *clear_fs; SceGxmVertexProgram *clear_vp; SceGxmFragmentProgram *clear_fp_rgba, *clear_fp_none;
    Prog *diag_fs; int diag_fs_tried;            /* diag_frag: the constant-grey fragment program */
    /* scene + state tracking (valid while a scene is open) */
    int scene_open; Tgt scene_tgt; uint32_t scene_rt_id;
    int scene_fresh;                 /* the open scene has had no draw or clear quad yet: its depth is still the background (1.0) */
    int pend_clear, pend_c, pend_z; uint32_t pend_color; float pend_zv;   /* a deferred full Clear of the back buffer */
    int d3d_scene;
    const SceGxmVertexProgram *cur_vp; const SceGxmFragmentProgram *cur_fp;
    Prog *cur_vprog, *cur_pprog; uint32_t cur_vgen, cur_pgen;
    uint64_t bound[8];
    Prog *bound_prog; uint32_t bound_epoch; int bound_has_rt;
    uint32_t vp_tw, vp_th, clip_tw, clip_th; int clip_set;
    int cur_zf, cur_zw, vp_set, cur_clip, ccx0, ccy0, ccx1, ccy1;
    int cur_vpx, cur_vpy, cur_vpw, cur_vph; float cur_zmin, cur_zmax;
    int force_consts;
    /* "same pipeline as the last draw": everything phases 1-3 derived from the D3D state, kept while no state they read
     * changed (front-end dirty bits VS/PS/RS/DECL/TARGETS, the draw's primitive/stride/kind) and no resource was created,
     * destroyed or reset (res_epoch). Any refusal in phases 1-3 clears it. Phases 1-3 never read the primitive type, UP or
     * indexed (the primitive is decoded before, polygon mode and point size after): config pipe_any_prim drops them from
     * the test (Metal Harbor replay: 87 % of the misses were strip <-> list changes only). */
    uint32_t res_epoch;
    PipeCache pc;
    PipeCache pci;          /* rv2i: the fast pipe of instanced group draws (valid only between consecutive group draws: every other draw drops it) */
    int shark_live;
    int shark_broken;       /* a compile failed: libshacccg is never used, released or unloaded again (see compile_cg) */
    int preloading;         /* inside var_preload (boot): var_compile_max applies */
    int boot_compiles, boot_skipped, compile_skipped;   /* var_compile_max: compiles done / skipped at boot; the last get_gxp skipped one */
    char refuse_logged[48]; /* per reason: how many were logged */
    int bb_alpha_off;       /* bb_alpha: a back-buffer draw read destination alpha, the mask is left as the game set it from then on */
} Gxm;
static Gxm g;
static SceGxmTexture diag_submitted_texture[8];
static uint32_t diag_submitted_mask;

/* ---------------------------------------------------------------------------------------- GPUSTAT
 * Counters for one window of frames (reset after each GPUSTAT output). Times in microseconds from the process clock
 * (low 32 bits: differences are wrap-safe). Written by the game's thread only, except cb_* (display-queue thread). */
static inline uint32_t now32(void) { return (uint32_t)sceKernelGetProcessTimeWide(); }
typedef struct {
    uint32_t frames, t0;
    uint32_t present_us, end_us, end_max, begin_us, begin_max, queue_us, queue_max, finish_us, finish_n;
    uint32_t scenes_bb, scenes_rt, tiny, max_bb, max_sc, rt_distinct, draws, max_draws, clear_quads, clear_full, no_bb;
    uint32_t texc_n, texc_rt, texc_bytes, texc_us, texc_max_w, texc_max_h, blk_n, blk_us;
    uint32_t upl_n, upl_bytes, upl_us, upl_dxt, upl_swz, upl_lin, upl_part, upl_max;
    uint32_t buf_n, buf_bytes, ren_n, ren_bytes, ren_us, destroys;
    uint32_t bind_dxt, bind_swz, bind_lin, bind_rt, bind_dummy, bind_mip, bind_big_nomip, bind_mipnone, bind_trilin;
    uint32_t rt_border, ring_clr, edge_chk, edge_hit, edge_max, edge_tiled;   /* mask_border: draws sampling a render target with BORDER; edge rings cleared; mask_border=2 readback: masks checked / with shadow on the edge / most edge texels / tiled (not read) */
    uint32_t rt_samp, rt_stale, rt_empty, rt_flip, rt_cnt[4];   /* shadow masks: draws sampling a render target / one last written in an earlier frame (stale) / one whose last scene was only its clear; frames whose render-target scene count differs from the previous frame; frames by RT scene count 0,1,2,3+ */
    uint32_t lg_n, lg_us, ring_peak;
    uint32_t shots, shot_us, shot_wait_us, shot_sync, print_us;   /* screenshots: requests served, game-thread ms, waits for the writer; GPUSTAT printing */
    uint32_t ref[24], ref_frame, sb_grey, sb_rt, sb_unknown;   /* DROPS: refused draws by reason (R_*), the first refusal's frame; stand-in draws
                                                    * (grey: allocation failed; rt: a render target that could not be made; unknown: no such texture) */
    char ref_msg[160];                             /* the window's first refusal, for the app log */
    uint32_t idx_draws, idx_build_us;            /* idx_draw: draws given a cached index list; CPU time building lists */
    uint32_t ao_cand, ao_pass, ao_verts, ao_px, ao_tex, ao_col, ao_vs, ao_scan, ao_scanv, ao_hit, ao_budget, ao_bad, ao_flip;   /* at_off: candidates, proven (drawn without the test, or counted at 2), their vertices, refused by the bound / texture / colour / VS flags, colour scans (vertices), cache hits, over budget, unusable range, pipeline misses forced by a changed proof */
    uint32_t mk_draws, mk_taps, mk_dead, mk_anydead, mk_alldead, mk_keep_w, mk_nobox, mk_budget; uint32_t mk_n[8];   /* mk_diag (CE 12-09): receiver draws (vs 5507 + ps 98fa/0a3d, n >= 3), car-mask taps, provably dead taps */
    uint32_t bc_cand, bc_cull, bc_verts, bc_vpref, bc_idx, bc_scan, bc_scanv, bc_hit, bc_budget, bc_bad, bc_vchk, bc_vbad, bc_vfail;   /* gxm_bcull */
    uint32_t fs_cand, fs_skip, fs_verts, fs_scan, fs_scanv, fs_hit, fs_budget, fs_bad;   /* fog_skip: candidate draws, proven dead (skipped, or counted at 2), their vertices, AABB scans (vertices), cache hits, over budget, unusable range */
    uint32_t verts, vary, vary_unknown;            /* game draws: vertices (index count) and vertices x vertex-program output vectors (POSITION included;
                                                    * maps without Q lines are counted in vary_unknown) */
} GpuWin;
static GpuWin gw;
static uint32_t g_queued;                     /* display-queue entries added (cb_n reaches it once the GPU finished them) */
static uint32_t gw_print_us;                  /* time the previous GPUSTAT output took (lg + sink): reported in the next window */
static uint32_t gf_rtn, gf_rtn_prev = 0xFFFFFFFFu;
static uint32_t gf_bb, gf_sc, gf_rtmask, gf_first_end, gf_have_first, gs_draws;   /* this frame / this scene */
static uint32_t gf_tris, gf_verts;            /* this frame: triangles (prim_count of triangle draws) and vertices submitted (stage-entry capture, sa2v_stageshot.c) */
static uint32_t gw_compiles0, gw_fe_us0, gw_yield_us0;
/* display-queue thread (display_cb): GPU-done time of each displayed frame */
static volatile uint32_t cb_n, cb_gpu_us, cb_gpu_max, cb_tail_us, cb_lat_us, cb_vbl_us, cb_last_done, cb_have_prev;
static uint32_t gw_cb_n0, gw_cb_gpu0, gw_cb_tail0, gw_cb_lat0, gw_cb_vbl0;
typedef struct { void *addr; uint32_t first_end, submit; uint32_t pace_n, pace_ticks, pace_start; uint16_t fbw, fbh; } DispData;   /* fbw/fbh: the displayed size (res_*: 720x408 when the frame rendered smaller; the hardware scaler fills the screen) */   /* pace_*: sa2v_pace.h (0 = not a stage frame) */
/* front end (runtime/d3d9/sa2v_d3d9.c): time in the whole IDirect3DDevice9::Present and in its yield to other threads */
extern volatile uint32_t sa2v_d3d9_present_us __attribute__((weak)), sa2v_d3d9_yield_us __attribute__((weak));

/* ---------------------------------------------------------------------------------------- logging, errors */
/* One formatter at a time across threads: newlib's float formatting (_dtoa_r) faulted twice on the Vita when two threads
 * logged at once (25 Oct, 27 Oct). Shared with the app's lg() in poc/sa2v-vita/src/main.c. */
volatile int sa2v_fmt_lock;
static void fmt_lock(void) { while (__sync_lock_test_and_set(&sa2v_fmt_lock, 1)) sceKernelDelayThread(50); }
static void fmt_unlock(void) { __sync_lock_release(&sa2v_fmt_lock); }
/* io_async (config): the writer-thread ring (lq_*, defined with the screenshot writer below). lq_try: 1 queued, 0 no writer
 * thread / line too long (write it synchronously), -1 ring full (io_async: drop it and count it in lq_dropped). */
static int lq_try(const char *text, uint32_t n, int flags);
static uint32_t lq_dropped;
static const char *const wanted_name[6] = {"", "wanted_variants.txt", "wanted_ivariants.txt", "wanted_vskeep.txt", "shd_prefetch.txt", "wanted_vfold.txt"};   /* 4: shd_prefetch learning, 5: vs_fold misses */
/* GXMIO (var_async / io_async): card I/O the backend does on the render thread after the first Present. The writer
 * (screenshots, queued log lines) and loader threads are not counted: their I/O never blocks rendering. */
static volatile SceUID io_skip_thid[2] = {-1, -1};   /* [0] writer thread, [1] variant loader */
static struct { uint32_t reads, writes, us; } gio, gio_total;
static int io_watch(void) {
    if (!g.frame) return 0;
    const SceUID t = sceKernelGetThreadId();
    return t != io_skip_thid[0] && t != io_skip_thid[1];
}
static void io_note(int watched, int write, uint32_t t0) {
    if (!watched) return;
    const uint32_t d = now32() - t0;
    if (write) { gio.writes++; gio_total.writes++; } else { gio.reads++; gio_total.reads++; }
    gio.us += d; gio_total.us += d;
}
static void lg_v(int may_queue, const char *fmt, va_list ap) {
    char buf[600];
    uint32_t t0 = now32();
    fmt_lock();
    int n = vsnprintf(buf, sizeof buf - 1, fmt, ap);
    fmt_unlock();
    if (n < 0) return;
    if (n > (int)sizeof buf - 2) n = (int)sizeof buf - 2;
    buf[n++] = '\n';
    if (may_queue && g.cfg.io_async) {           /* never a card write on this thread: queue, or drop + count when the ring is full */
        const int q = lq_try(buf, (uint32_t)n, 0);
        if (q > 0 || (q < 0 && g.frame)) { if (q < 0) lq_dropped++; gw.lg_n++; gw.lg_us += now32() - t0; return; }
        /* q < 0 before the first Present (boot, e.g. var_preload's lines): write it; q == 0: no writer thread */
    }
    const int w = io_watch();
    if (g.log_fd >= 0) sceIoWrite(g.log_fd, buf, (SceSize)n);
    io_note(w, 1, t0);
    gw.lg_n++; gw.lg_us += now32() - t0;           /* a synchronous ux0 write per line: GPUSTAT shows what logging costs */
}
static void lg(const char *fmt, ...) __attribute__((format(printf, 1, 2)));   /* -Wall checks the calls */
static void lg(const char *fmt, ...) { va_list ap; va_start(ap, fmt); lg_v(1, fmt, ap); va_end(ap); }
/* always synchronous (errors, setup failures, refusals: they must reach the card before a crash) */
static void lg_now(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void lg_now(const char *fmt, ...) { va_list ap; va_start(ap, fmt); lg_v(0, fmt, ap); va_end(ap); }
static void set_status(const char *what) { g_status_count++; snprintf(g_status_msg, sizeof g_status_msg, "%s", what); }
/* A GXM call failed: log (first 40), count, remember. */
static void gxm_fail(const char *call, int code, int line) {
    g_stats.gxm_errors++;
    if (g_stats.gxm_errors <= 40) lg_now("GXM ERROR %s = 0x%08X (gxm.c:%d, frame %u)", call, (unsigned)code, line, g.frame);
    set_status(call);
}
#define GCHK(x) do { int _r = (x); if (_r < 0) gxm_fail(#x, _r, __LINE__); } while (0)
#define GTRY(x) ({ int _r = (x); if (_r < 0) gxm_fail(#x, _r, __LINE__); _r; })
/* Setup failure: logged and counted; the caller returns without using the object. */
/* Only the first 40 are written synchronously (they must reach the card before a crash); the rest are counted. 2026-10-29
 * shaderB first boot: an exhausted C heap made every resource create fail and 1228 synchronous lines (~6 ms each) were
 * written on the render thread, 17.7 s in total (evidence/v2-shaderB/boot2/gxm.log). */
static unsigned setup_fail_n;
static void setup_fail(const char *what, int code) {
    g_stats.setup_errors++;
    const unsigned n = ++setup_fail_n;
    if (n <= 40 && g.cfg.io_async && g.frame) lg("SETUP FAILED: %s (0x%08X)", what, (unsigned)code);   /* writer thread: never a card write while rendering */
    else if (n <= 40) lg_now("SETUP FAILED: %s (0x%08X)", what, (unsigned)code);
    else if (n == 41) lg("SETUP FAILED: %s (0x%08X); further setup failures are counted, not logged (exit line)", what, (unsigned)code);
    set_status(what);
}
/* A draw/clear that was refused (nothing submitted). `reason` ids keep the log readable: 8 lines per reason. */
enum { R_DEVICE, R_TARGET, R_SCENE, R_VS, R_PS, R_STATE, R_LAYOUT, R_VPROG, R_FPROG, R_SAMPLER, R_TEXTURE, R_PRIM, R_VBUF, R_IBUF, R_RING, R_ALPHA, R_UNIFORM, R_CLEAR, R_NR };
static const char *const rname[R_NR] = {"device", "target", "scene", "vertex shader", "pixel shader", "render state", "vertex layout", "vertex program",
    "fragment program", "sampler", "texture", "primitive", "vertex buffer", "index buffer", "UP ring", "alpha test", "uniforms", "clear"};
_Static_assert(R_NR <= 24, "GpuWin.ref holds every refusal reason");
static int refuse(int reason, const char *fmt, ...) {
    g_stats.refused_draws++;
    char msg[200];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    /* GPUSTAT DROPS (app log): until 2026-11-16 a refusal reached gxm.log only (8 lines per reason per boot), so a tester's log.txt
     * could not show dropped ground (White Jungle, Playtest 3) */
    if (!gw.ref[reason]++ && !gw.ref_frame) { gw.ref_frame = g.frame | 0x80000000u; snprintf(gw.ref_msg, sizeof gw.ref_msg, "%s: %.120s", rname[reason], msg); }
    if (g.refuse_logged[reason] < 8 && g.cfg.log_draws) { g.refuse_logged[reason]++; if (g.cfg.io_async && g.frame) lg("REFUSED (%s): %s [frame %u]", rname[reason], msg, g.frame); else lg_now("REFUSED (%s): %s [frame %u]", rname[reason], msg, g.frame); }
    char sm[260]; snprintf(sm, sizeof sm, "refused %s: %s", rname[reason], msg);
    set_status(sm);
    return -1;
}

/* ---------------------------------------------------------------------------------------- memory */
/* Memory accounting (MEMSTAT/MEMINIT lines, memory work 2026-10-23): GXM memblocks by kind, CDRAM pool pages in use. */
static struct { uint32_t user_bytes, cdram_bytes, pool_busy, pool_peak, ring_peak, vusse, fusse, pbuf, pb_kb;
               uint32_t own_n, own_bytes, own_user_n, own_user_bytes, own_made, own_freed, own_leaked; } mst;   /* own = per-texture memblocks outside the pool (tex_alloc_own_block); user = the ones in ordinary user RAM */
typedef struct { uint32_t user, cdram, phycont; } FreeKB;
static FreeKB free_kb(void) {
    SceKernelFreeMemorySizeInfo mi; memset(&mi, 0, sizeof mi); mi.size = sizeof mi;
    FreeKB f = {0, 0, 0};
    if (sceKernelGetFreeMemorySize(&mi) >= 0) { f.user = (uint32_t)mi.size_user >> 10; f.cdram = (uint32_t)mi.size_cdram >> 10; f.phycont = (uint32_t)mi.size_phycont >> 10; }
    return f;
}
static void *gpu_alloc_uid(SceKernelMemBlockType type, unsigned size, unsigned attribs, SceUID *uid_out) {
    size = ALIGN(size, type == SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW ? 256u * 1024u : 4u * 1024u);
    uint32_t t0 = now32();
    gw.blk_n++;
    SceUID uid = sceKernelAllocMemBlock("sa2v_gxm", type, size, NULL);
    if (uid_out) *uid_out = uid;
    if (uid < 0) { setup_fail("sceKernelAllocMemBlock", uid); return NULL; }
    void *p;
    int r = sceKernelGetMemBlockBase(uid, &p);
    if (r < 0) { setup_fail("sceKernelGetMemBlockBase", r); return NULL; }
    r = sceGxmMapMemory(p, size, attribs);
    if (r < 0) { setup_fail("sceGxmMapMemory", r); return NULL; }
#ifdef SA2V_RAZOR
    sa2v_razor_register(p, size);   /* razor capture=: every GPU-mapped buffer goes into the snapshot */
#endif
    if (type == SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW) mst.cdram_bytes += size; else mst.user_bytes += size;
    memset(p, 0, size);
    gw.blk_us += now32() - t0;
    return p;
}
static void *gpu_alloc(SceKernelMemBlockType type, unsigned size, unsigned attribs) { return gpu_alloc_uid(type, size, attribs, NULL); }
/* Only for memory the GPU no longer uses (after a sceGxmFinish). */
static void gpu_free(void *p, SceUID uid) {
    if (!p || uid < 0) return;
    { SceKernelMemBlockInfo bi; memset(&bi, 0, sizeof bi); bi.size = sizeof bi;
      if (sceKernelGetMemBlockInfoByAddr(p, &bi) >= 0) {
          if (bi.type == SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW) mst.cdram_bytes -= bi.mappedSize; else mst.user_bytes -= bi.mappedSize; } }
#ifdef SA2V_RAZOR
    sa2v_razor_unregister(p);
#endif
    int r = sceGxmUnmapMemory(p);
    if (r < 0) gxm_fail("sceGxmUnmapMemory", r, __LINE__);
    r = sceKernelFreeMemBlock(uid);
    if (r < 0) gxm_fail("sceKernelFreeMemBlock", r, __LINE__);
}
static void *usse_alloc(unsigned size, unsigned *offset, int fragment) {
    size = ALIGN(size, 4096u);
    SceUID uid = sceKernelAllocMemBlock("sa2v_usse", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, size, NULL);
    if (uid < 0) { setup_fail("usse alloc", uid); return NULL; }
    void *p;
    int r = sceKernelGetMemBlockBase(uid, &p);
    if (r < 0) { setup_fail("usse base", r); return NULL; }
    r = fragment ? sceGxmMapFragmentUsseMemory(p, size, offset) : sceGxmMapVertexUsseMemory(p, size, offset);
    if (r < 0) { setup_fail("usse map", r); return NULL; }
    mst.user_bytes += size;
    return p;
}
static void *patcher_alloc(void *u, unsigned size) { (void)u; return malloc(size); }
static void patcher_free(void *u, void *mem) { (void)u; free(mem); }

/* 4 KB page pool inside one CDRAM block (textures, vertex and index buffers). First fit from a rotating hint. */
static int pool_init(uint32_t mb) {
    uint32_t want = mb;
    while (want >= 8) {
        uint8_t *p = gpu_alloc(SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, want << 20, SCE_GXM_MEMORY_ATTRIB_RW);
        if (p) {
            g.pool.base = p; g.pool.pages = (want << 20) >> 12; g.pool.bm = calloc(g.pool.pages / 8 + 1, 1);
            lg("CDRAM pool: %u MB", want);
            return g.pool.bm ? 0 : -1;
        }
        g_stats.setup_errors--;                    /* a smaller block is tried: not an error unless all fail */
        /* pt28 R1: step down by 8 MB to the old 40 MB default before halving (a 48-64 MB request that does not fit used to fall straight to 24-32 MB,
         * half the pool the menus' parked lists need: stutter again). */
        if (want > 40u) { lg("CDRAM pool: %u MB did not fit, trying %u MB", want, want - 8u >= 40u ? want - 8u : 40u); want = want - 8u >= 40u ? want - 8u : 40u; }
        else want /= 2;
    }
    setup_fail("CDRAM pool", 0);
    return -1;
}
static int pg_get(uint32_t i) { return (g.pool.bm[i >> 3] >> (i & 7)) & 1; }
static void pg_set(uint32_t i, int v) { if (v) g.pool.bm[i >> 3] |= (uint8_t)(1u << (i & 7)); else g.pool.bm[i >> 3] &= (uint8_t)~(1u << (i & 7)); }
static uint8_t *pool_alloc_z(uint32_t bytes, int zero);
static uint8_t *pool_alloc(uint32_t bytes) { return pool_alloc_z(bytes, 1); }
/* zero = 0: the caller overwrites the block (copy-on-write rename): no 1 MB memset of CDRAM first */
static uint8_t *pool_alloc_z(uint32_t bytes, int zero) {
    uint32_t n = (bytes + 4095u) >> 12;
    if (!n || n > g.pool.pages) return NULL;
    for (int pass = 0; pass < 2; pass++) {
        uint32_t start = pass ? 0 : g.pool.hint, end = pass ? g.pool.hint + n : g.pool.pages, run = 0;
        if (end > g.pool.pages) end = g.pool.pages;
        for (uint32_t i = start; i < end; i++) {
            if (pg_get(i)) { run = 0; continue; }
            if (++run == n) {
                uint32_t s = i + 1 - n;
                for (uint32_t k = s; k <= i; k++) pg_set(k, 1);
                mst.pool_busy += n; if (mst.pool_busy > mst.pool_peak) mst.pool_peak = mst.pool_busy;
                g.pool.hint = i + 1 >= g.pool.pages ? 0 : i + 1;
                if (zero) memset(g.pool.base + ((size_t)s << 12), 0, (size_t)n << 12);
                return g.pool.base + ((size_t)s << 12);
            }
        }
    }
    g_stats.pool_failures++;
    return NULL;
}
/* pool full: the deferred frees (memory released in the last frames, kept until the GPU is done with it) may hold the
 * space. End the scene, wait for the GPU, free them all and try again (stage select map 1024x1024 stayed black on the
 * first visit after boot: "1 failed allocs, 48 deferred frees", Vita log 2026-10-24). Same wait as the D3DX copy. */
static void scene_end(void);
static void gpu_finish(void);
static void release_deferred(int force_all);
static uint8_t *pool_alloc_flush(uint32_t bytes) {
    uint8_t *p = pool_alloc(bytes);
    if (p || !g.ndefer || !g.ready) return p;
    scene_end(); gpu_finish(); release_deferred(1);
    p = pool_alloc(bytes);
    if (p) { g_stats.pool_failures--; lg("pool full: freed deferred memory and retried (%u bytes): ok", bytes); }
    else g_stats.pool_failures--;   /* one request, one failure: the retry's miss counted the same request twice, so MEMSTAT "failed allocs"
                                     * also counted textures that then got their own block (Playtest 3 log: 7 "failed", 2 of them fine) */
    return p;
}
static void pool_free_now(uint8_t *p, uint32_t bytes) {
    uint32_t s = (uint32_t)((p - g.pool.base) >> 12), n = (bytes + 4095u) >> 12;
    for (uint32_t k = 0; k < n && s + k < g.pool.pages; k++) if (pg_get(s + k)) { pg_set(s + k, 0); mst.pool_busy--; }
}
/* The GPU may still read memory used by draws recorded this frame: free it after the frame's Finish. */
static void pool_free_deferred(uint8_t *p, uint32_t bytes) {
    if (!p) return;
    if (g.ndefer >= MAX_DEFER) {
        if (g.ready) { scene_end(); gpu_finish(); }
        release_deferred(1);
    }
    if (g.ndefer >= MAX_DEFER) { lg("deferred-free list full: %u bytes leaked", bytes); return; }
    g.defer[g.ndefer].p = p; g.defer[g.ndefer].bytes = bytes; g.defer[g.ndefer].stamp = g.frame; g.defer[g.ndefer].uid = 0; g.ndefer++;
}
/* Stage-unload hook (called on the GXM worker via R_FLUSH_DEFERRED): wait for in-flight GPU draws and immediately
 * reclaim all deferred CDRAM pool & own-block frees so menu/Stage Select preload sees the full free pool right away. */
void sa2v_gxm_flush_deferred_worker(void) {
    if (!g.ready || !g.ndefer) return;
    scene_end();
    gpu_finish();
    release_deferred(1);
}
static void release_deferred(int force_all) {
    uint32_t delay = g.cfg.finish_each_frame ? 0u : 3u;
    int w = 0;
    for (int i = 0; i < g.ndefer; i++) {
        if (force_all || g.frame >= g.defer[i].stamp + delay) { if (g.defer[i].uid > 0) {
            SceKernelMemBlockInfo bi; memset(&bi, 0, sizeof bi); bi.size = sizeof bi;
            const int user = sceKernelGetMemBlockInfoByAddr(g.defer[i].p, &bi) >= 0 && bi.type != SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW;
            if (mst.own_n) { mst.own_n--; mst.own_freed++; mst.own_bytes -= g.defer[i].bytes < mst.own_bytes ? g.defer[i].bytes : mst.own_bytes; }
            if (user && mst.own_user_n) { mst.own_user_n--; mst.own_user_bytes -= g.defer[i].bytes < mst.own_user_bytes ? g.defer[i].bytes : mst.own_user_bytes; }
            gpu_free(g.defer[i].p, g.defer[i].uid); } else pool_free_now(g.defer[i].p, g.defer[i].bytes); }
        else g.defer[w++] = g.defer[i];
    }
    g.ndefer = w;
}
/* KB of pool memory held only by deferred (not yet released) frees: pool entries (uid <= 0). Read by the main-menu list preload
 * (sa2v_mainmenu.c, weak reference) so a bank reset right after a stage does not count the last stage's pending frees as busy. */
uint32_t sa2v_gxm_pool_deferred_kb(void) {
    const int n = g.ndefer;
    uint32_t kb = 0;
    for (int i = 0; i < n && i < MAX_DEFER; i++)
        if (g.defer[i].uid <= 0) kb += (g.defer[i].bytes + 4095u) >> 12 << 2;
    return kb;
}
static uint8_t *scratch(uint32_t bytes) {
    if (bytes > g.scratch_bytes) {
        free(g.scratch);
        g.scratch = memalign(16, bytes);
        g.scratch_bytes = g.scratch ? bytes : 0;
    }
    return g.scratch;
}

/* the bytes of a file (16-aligned, one extra 0 byte), no GXMIO accounting: read_file and the shd_prefetch thread */
static uint8_t *read_file_raw(const char *path, unsigned *size) {
    uint8_t *b = NULL;
    SceUID fd = sceIoOpen(path, SCE_O_RDONLY, 0);
    if (fd < 0) return NULL;
    int n = (int)sceIoLseek(fd, 0, SCE_SEEK_END);
    sceIoLseek(fd, 0, SCE_SEEK_SET);
    if (n >= 0) b = memalign(16, (size_t)n + 1);
    if (b) {
        int got = 0;
        while (got < n) { int r = sceIoRead(fd, b + got, (SceSize)(n - got)); if (r <= 0) break; got += r; }
        b[got] = 0;
        if (size) *size = (unsigned)got;
    }
    sceIoClose(fd);
    return b;
}
/* shd_prefetch (config, default 0): the files the render thread read after the first Present in an earlier boot
 * (<cache>/shd_prefetch.txt, learned through the io_async writer) are read into RAM at device creation by a low-priority
 * thread on cores 1-2 (sa2v_shd_prefetch.h); read_file serves them from RAM (same bytes), else reads as before. */
static spf_tab spf;
static volatile uint32_t spf_learned, spf_learn_drop;
/* shd_bundle (sa2v_shd_prefetch.h): <cache>/shd_bundle.bin. spb_on_card = the bundle file exists and matches the files (1 after a
 * read or a write by the prefetch thread); write_file of a listed path removes it (rebuilt by the next boot's prefetch thread). */
static volatile int spb_on_card;
static void spb_path(char *p, size_t n) { snprintf(p, n, "%s/shd_bundle.bin", g.cfg.cache_dir); }
static void spf_bundle_drop(const char *path) {
    if (!spf.published || !spf_find(&spf, path)) return;
    __sync_fetch_and_add(&spf_inval_seq, 1);
    __sync_synchronize();
    if (spb_on_card) { spb_on_card = 0; char p[200]; spb_path(p, sizeof p); sceIoRemove(p); }
}
/* shd_stage (run.cfg shd_stage=1, default 0; sa2v_shd_stage.h): the level's list of render-thread shader reads, read into sst_tab during the
 * level's next load. sst_lock orders the render thread's lookups / learning against the game thread's rebuild at a stage load. */
int sa2v_gxm_shd_stage;
static spf_tab sst_tab;
static sst_learn sst_l, sst_pick;
static volatile int sst_lock, sst_playing, sst_level = -1, sst_filling;
static volatile uint32_t sst_hits, sst_miss, sst_miss_ms_x10;
static char *sst_txt; static unsigned sst_txt_n; static int sst_txt_read;
static uint32_t sst_t_build, sst_waited_us; static int sst_logged;
static void sst_acquire(void) { while (__sync_lock_test_and_set(&sst_lock, 1)) sceKernelDelayThread(20); }
static void sst_release(void) { __sync_lock_release(&sst_lock); }
static int sst_take(const char *path, uint8_t **out, unsigned *size, int w) {
    if (!sa2v_gxm_shd_stage || !sst_tab.published) return 0;
    sst_acquire();
    int listed = 0; const int r = sst_tab.published && spf_take(&sst_tab, path, out, size, &listed);
    if (r && w && sst_playing) sst_hits++;
    sst_release();
    return r;
}
static void sst_note_miss(const char *path, int w, uint32_t t0) {   /* render-thread OR var_async loader reads during play: learned for the level's next load */
    if (!sa2v_gxm_shd_stage || !sst_playing) return;
    if (!w && sceKernelGetThreadId() != io_skip_thid[1]) return;
    const size_t L = strlen(g.cfg.cache_dir);
    if (strncmp(path, g.cfg.cache_dir, L) || path[L] != '/' || strchr(path + L + 1, '/')) return;
    sst_acquire();
    if (w) { sst_miss++; sst_miss_ms_x10 += (now32() - t0) / 100u; }
    sst_learn_add(&sst_l, path + L + 1);
    sst_release();
}
static uint8_t *read_file(const char *path, unsigned *size) {
    const uint32_t t0 = now32(); const int w = io_watch();
    { uint8_t *hit = NULL; if (sst_take(path, &hit, size, w)) return hit; }
    if (g.cfg.shd_prefetch) {
        uint8_t *hit = NULL; int listed = 0;
        if (spf_take(&spf, path, &hit, size, &listed)) { if (w) spf.hit_us += now32() - t0; return hit; }
        const size_t L = strlen(g.cfg.cache_dir);
        if (w && !listed && spf.published && !strncmp(path, g.cfg.cache_dir, L) && path[L] == '/' && !strchr(path + L + 1, '/')) {
            char line[SPF_PATH + 2]; const int n = snprintf(line, sizeof line, "%s\n", path + L + 1);   /* learn: read before the list next boot */
            if (n > 1 && n < (int)sizeof line && lq_try(line, (uint32_t)n, 4 << 1) > 0) spf_learned++; else spf_learn_drop++;
        }
    }
    uint8_t *b = read_file_raw(path, size);
    io_note(w, 0, t0);
    sst_note_miss(path, w, t0);
    {   /* pt1205j X1: name every render-thread read after the first Present (which shader files a stage still opens mid-play), 400 lines max, queued */
        static unsigned gior_n;
        if (w && gior_n < 400u) { gior_n++; const char *nm = strrchr(path, '/'); lg("GXMIOR frame %u: %s %u B %.1f ms", g.frame, nm ? nm + 1 : path, b && size ? *size : 0u, (now32() - t0) / 1000.0); }
    }
    return b;
}
static AI1 int write_file(const char *path, const void *p, unsigned n, int append) {
    const uint32_t t0 = now32(); const int w = io_watch();
    if (g.cfg.shd_prefetch) spf_bundle_drop(path);         /* a listed file changes: the bundle on the card is stale from now on */
    if (g.cfg.shd_prefetch) spf_invalidate(&spf, path);   /* never serve the old bytes of a file that changes */
    if (sa2v_gxm_shd_stage && sst_tab.published) { sst_acquire(); spf_invalidate(&sst_tab, path); sst_release(); }
    SceUID fd = sceIoOpen(path, SCE_O_WRONLY | SCE_O_CREAT | (append ? SCE_O_APPEND : SCE_O_TRUNC), 0777);
    if (fd < 0) { io_note(w, 1, t0); return -1; }
    int r = sceIoWrite(fd, p, n);
    sceIoClose(fd);
    io_note(w, 1, t0);
    return r == (int)n ? 0 : -1;
}
static uint32_t fnv(const void *p, unsigned n) {
    const uint8_t *b = p; uint32_t h = 2166136261u;
    for (unsigned i = 0; i < n; i++) { h ^= b[i]; h *= 16777619u; }
    return h;
}

/* ---------------------------------------------------------------------------------------- resources table */
#define RES_PAGE 256u
static Res *res_get(uint32_t id) {
    if (!id || id > g.nres) return NULL;
    Res *r = &g.res[(id - 1) / RES_PAGE][(id - 1) % RES_PAGE];
    return r->live ? r : NULL;
}

/* pages are never moved or freed: growing needs one small page plus (rarely) the pointer array, never a copy of the table */
static Res *res_slot(uint32_t id) {
    if (!id || id > (1u << 16)) return NULL;
    while (id > g.nres) {
        const uint32_t np = g.nres / RES_PAGE;
        if ((np & 63u) == 0) {                     /* pointer array grows 64 pages (16384 ids) at a time: 256 bytes */
            Res **pp = realloc(g.res, (np + 64u) * sizeof *pp);
            if (!pp) return NULL;
            g.res = pp;
        }
        Res *page = calloc(RES_PAGE, sizeof(Res));
        if (!page) return NULL;
        g.res[np] = page; g.nres += RES_PAGE;
    }
    return &g.res[(id - 1) / RES_PAGE][(id - 1) % RES_PAGE];
}

/* ---------------------------------------------------------------------------------------- shader programs */
static const char CLEAR_VS[] = "void main(float3 aPosition, float4 out vPos : POSITION) { vPos = float4(aPosition, 1.0); }\n";
static const char CLEAR_FS[] = "float4 main(uniform float4 uColor) : COLOR { return uColor; }\n";

/* Failure quarantine (2026-10-28, work/audio-quit/RESULT.md): on the Vita a compile that failed with "fatal internal error"
 * (5507882cdba5.vs.o00b9 in the attract demo) was followed by the GXM thread never finishing the frame: main froze in Present
 * with libshacccg still loaded and the C heap growing ~1 MB per 0.5 s, and the system hung when the app was then quit. So after
 * the first failed compile the compiler is left exactly as it is: no further compiles (every later miss falls back as a failed
 * compile does: base / plain program, or the draw is refused), no sceShaccCgReleaseCompiler, no module unload (~3 MB of user
 * memory stays mapped for the session). */
/* Compiler memory (2026-10-29, evidence/v2-shaderB2): after the failed compile of 98fa0c8c166e.ps.jf1.at5_64 the C heap went
 * 2.75 -> 4.08 MB of 4 MB within ~2 s (TICK lines) and stayed full (the quarantine never releases the compiler): every later
 * resource create failed (851 setup failures, 623,639 refused draws in boot 2). libshacccg now allocates from its own mspace
 * in a 2 MB user memblock, created at the first compile only (a fully cached card never maps it): a broken or leaking
 * compiler can exhaust only that block (its mallocs then fail, the compile fails, the fallback is used). */
#define SHK_ARENA (2u * 1024u * 1024u)
static SceClibMspace shk_ms;
static int shk_ms_tried;
static void *shk_malloc(size_t n) { return shk_ms ? sceClibMspaceMalloc(shk_ms, (SceSize)n) : malloc(n); }
static void shk_free(void *q) { if (!q) return; if (shk_ms) sceClibMspaceFree(shk_ms, q); else free(q); }
static void shark_up(void) {
    if (g.shark_live || g.shark_broken) return;
    if (!shk_ms_tried) {
        shk_ms_tried = 1;
        const SceUID u = sceKernelAllocMemBlock("sa2v_shacc", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, SHK_ARENA, NULL);
        void *base = NULL;
        if (u >= 0 && sceKernelGetMemBlockBase(u, &base) >= 0 && base) shk_ms = sceClibMspaceCreate(base, SHK_ARENA);
        lg("shader compiler memory: %s", shk_ms ? "own 2 MB memblock (mspace)" : "C heap (memblock unavailable)");
    }
    shark_set_allocators(shk_malloc, shk_free);
    if (shark_init(NULL) < 0) { setup_fail("shark_init (is libshacccg.suprx installed?)", 0); return; }
    g.shark_live = 1;
}
static void shark_down(void) { if (g.shark_live && !g.shark_broken) { shark_end(); g.shark_live = 0; } }

/* var_async: the loader thread compiles too, so libshacccg (shark_up / compile / shark_down) is used under this lock.
 * Present's per-frame shark_down only takes it when free (never waits behind a background compile). */
static volatile int shk_lock;
static void shk_take(void) { while (__sync_lock_test_and_set(&shk_lock, 1)) sceKernelDelayThread(1000); }
static void shk_give(void) { __sync_lock_release(&shk_lock); }
static SceGxmProgram *compile_cg_locked(const char *src, int is_vs, const char *label);
/* Compile Cg source to a malloc'd copy of the GXP, or NULL (logged). */
static SceGxmProgram *compile_cg(const char *src, int is_vs, const char *label) {
    shk_take();
    SceGxmProgram *r = compile_cg_locked(src, is_vs, label);
    shk_give();
    return r;
}
/* C heap guard (2026-10-29): libshacccg allocates from the app's 4 MB newlib heap (shark_set_allocators(malloc, free)). In
 * the shaderB first boot the heap was full (TICK "C heap used" 3992-4066 KB of 4096) when 5507882cdba5/ecaefd6a57a1 pruned
 * programs were compiled, a compile ended in "fatal internal error" and the session lost its compiler (HYPOTHESIS: the fatal
 * error is the compiler running out of memory). Below COMPILE_HEAP_MIN free the compile is skipped (the caller's exact
 * fallback is used, the compiler stays usable for later when memory is back); counted in compile_heap_skips. */
extern int _newlib_heap_size_user __attribute__((weak));
#define COMPILE_HEAP_MIN (1024u * 1024u)       /* ESTIMATE: compiles ran at ~1.7 MB used (2.3 MB free); o0008 failed at ~3.0-3.5 MB used */
static unsigned compile_heap_skips;
static int heap_free_bytes(void) {
    if (!&_newlib_heap_size_user) return 1 << 30;
    struct mallinfo m = mallinfo();
    return _newlib_heap_size_user - (int)m.uordblks;
}
static SceGxmProgram *compile_cg_locked(const char *src, int is_vs, const char *label) {
    if (g.shark_broken) { lg("on-device compile of %s skipped: the compiler is disabled after a failed compile", label); return NULL; }
    {
        const int fr = heap_free_bytes();
        if (fr < (int)COMPILE_HEAP_MIN) {
            if (++compile_heap_skips <= 16) lg("on-device compile of %s skipped: C heap %d KB free (< %u KB); the fallback is used", label, fr >> 10, COMPILE_HEAP_MIN >> 10);
            return NULL;
        }
    }
    shark_up();
    if (!g.shark_live) return NULL;
    SceUInt64 t0 = sceKernelGetProcessTimeWide();
    uint32_t size = (uint32_t)strlen(src);
    const shark_type sty = is_vs ? SHARK_VERTEX_SHADER : SHARK_FRAGMENT_SHADER;
    SceGxmProgram *out = g.cfg.shark_opt < 0 ? shark_compile_shader(src, &size, sty)
        : shark_compile_shader_extended(src, &size, sty, (shark_opt)g.cfg.shark_opt, g.cfg.shark_fast & 1, (g.cfg.shark_fast >> 1) & 1, (g.cfg.shark_fast >> 2) & 1);
    if (!out) {
        const SceShaccCgCompileOutput *o = shark_get_internal_compile_output();
        lg_now("shader compile FAILED (%s): %d diagnostics", label, o ? (int)o->diagnosticCount : -1);
        for (int k = 0; o && k < (int)o->diagnosticCount && k < 6; k++) lg("  diag: %s", o->diagnostics[k].message);
        shark_clear_output();
        setup_fail("shader compile", 0);
        g.shark_broken = 1;
        lg("on-device shader compiler disabled for this session (left loaded, never released): later cache misses fall back");
        return NULL;
    }
    SceGxmProgram *copy = memalign(16, size);
    if (copy) memcpy(copy, out, size);
    shark_clear_output();
    if (!copy) { setup_fail("gxp copy alloc", 0); return NULL; }
    if (sceGxmProgramCheck(copy) != 0) { lg("compiled program %s fails sceGxmProgramCheck", label); free(copy); setup_fail("gxp check", 0); return NULL; }
    g_stats.shaders_compiled++;
    lg("compiled %s: %u bytes, %.1f ms%s", label, (unsigned)size, (double)(sceKernelGetProcessTimeWide() - t0) / 1000.0,
       sceKernelGetThreadId() == io_skip_thid[1] ? " (loader thread)" : "");   /* the tag proves no render-thread compile */
    return copy;
}

/* alpha-test source: clip() inserted before the last "return oC0;" (proven in main2.c). func: D3DCMP_*, ref 0..255. Returns malloc'd text or NULL. */
static char *inject_alpha_test(const char *src, int func, int ref) {
    const char *last = NULL, *q = src;
    while ((q = strstr(q, "return oC0;"))) { last = q; q++; }
    if (!last) return NULL;
    char ins[96];
    float r = (float)ref;
    switch (func) {
    case 5: snprintf(ins, sizeof ins, "clip(oC0.w - %.7f);\n  ", (r + 0.5f) / 255.0f); break;     /* GREATER */
    case 7: snprintf(ins, sizeof ins, "clip(oC0.w - %.7f);\n  ", (r - 0.5f) / 255.0f); break;     /* GREATEREQUAL */
    case 2: snprintf(ins, sizeof ins, "clip(%.7f - oC0.w);\n  ", (r - 0.5f) / 255.0f); break;     /* LESS */
    case 4: snprintf(ins, sizeof ins, "clip(%.7f - oC0.w);\n  ", (r + 0.5f) / 255.0f); break;     /* LESSEQUAL */
    default: return NULL;
    }
    size_t n = strlen(src), li = strlen(ins);
    char *o = malloc(n + li + 1);
    if (!o) return NULL;
    memcpy(o, src, (size_t)(last - src));
    memcpy(o + (last - src), ins, li);
    strcpy(o + (last - src) + li, last);
    return o;
}

/* config ps_nopow (2026-10-27, visual compromise for GPU time): the stage pixel programs end with pow(colour, 1/1.1) written as
 * 3 log2(abs()) + a multiply by 0.9090909 + 3 exp2 per pixel (10 of the 13 programs; 6 "complex" USSE ops per shaded pixel). This
 * rewrites the source so that block becomes the identity: `log2(abs(x))` -> `(abs(x))`, the literal 0.9090909361839294 -> 1.0 and
 * the exp2() calls AFTER the last log2 (the gamma ones; the exp fog's exp2 calls come before) -> plain parentheses. Only applied when
 * the text has exactly 3 log2 and exactly 3 exp2 after them (else the program is left as it is). Result: mid-tones ~6 % darker
 * (0.5 -> 0.5 instead of 0.533), nothing else changes. In place: the cached GXP key is the fnv of the rewritten text. */
static char *rewrite_nopow(char *src) {
    const char *LG = "log2(abs(", *EX = "exp2(", *KK = "0.9090909361839294";
    const char *last = NULL, *q = src; int nl = 0;
    while ((q = strstr(q, LG))) { last = q; nl++; q++; }
    if (nl != 3 || !strstr(src, KK)) return src;
    int ne = 0; for (q = last; (q = strstr(q, EX)); q++) ne++;
    if (ne != 3) return src;
    size_t cap = strlen(src) + 16;
    char *o = malloc(cap); if (!o) return src;
    const char *p = src; char *w = o; const char *k = strstr(src, KK);
    while (*p) {
        if (!strncmp(p, LG, 9)) { memcpy(w, "(abs(", 5); w += 5; p += 9; }
        else if (p == k) { memcpy(w, "1.0", 3); w += 3; p += strlen(KK); }
        else if (p > last && !strncmp(p, EX, 5)) { *w++ = '('; p += 5; }
        else *w++ = *p++;
    }
    *w = 0;
    free(src);
    return o;
}
/* config ps_nopow=3 (2026-12-03, audit item 5 "--gamma-poly", exact to 0.64/255): the same final pow(colour, 1/1.1) block as
 * ps_nopow=1, but kept: the three per-lane `R.c = log2(abs(S.c));` lines become one vector call R.xyz = sa2v_gp3(S.xyz), the 1/1.1
 * literal becomes 1.0 and the three exp2 after it become plain parentheses, so R * 1.0 copied through gives pow(|S|, 1/1.1).
 * sa2v_gp3: |x| <= 1: x(1.3227916 + x(-0.974019 + x(1.1484355 - 0.4996997 x))) (Lawson minimax, max error 0.635/255, 0 at 0);
 * x > 1: x * (x^(-1/11) on [1,4], cubic, max error 0.0027 absolute up to 4). Unlike the tool's --gamma-poly it does NOT saturate:
 * 92 of 93 programs multiply the result by a colour, so values above 1 matter (PERFORMANCE.md 2026-10-28 ps_powpoly).
 * Applied only to the exact 3-line log2 pattern (else the program is left alone). Fits: tools/shaders/powfit notes in PERFORMANCE.md. */
static const char GP3_FN[] =
    "float3 sa2v_gp3(float3 x) {\n"
    "  x = abs(x);\n"
    "  float3 a = x * (1.3227916 + x * (-0.974019 + x * (1.1484355 + x * (-0.4996997))));\n"
    "  float3 m = min(x, 4.0);\n"
    "  float3 b = x * (1.1060569 + m * (-0.1357758 + m * (0.0321087 + m * (-0.0030589))));\n"
    "  return lerp(a, b, (float3)(x > 1.0));\n"
    "}\n";
static char *rewrite_gp3(char *src) {
    const char *LG = "log2(abs(", *EX = "exp2(", *KK = "0.9090909361839294";
    const char *last = NULL, *first = NULL, *q = src; int nl = 0;
    while ((q = strstr(q, LG))) { if (!first) first = q; last = q; nl++; q++; }
    if (nl != 3 || !strstr(src, KK)) return src;
    int ne = 0; for (q = last; (q = strstr(q, EX)); q++) ne++;
    if (ne != 3) return src;
    /* the three lines: "  R.x = log2(abs(S.x));\n  R.y = log2(abs(S.y));\n  R.z = log2(abs(S.z));\n" */
    const char *ls = first; while (ls > src && ls[-1] != '\n') ls--;
    char R[16], S[16], c0, c1;
    if (sscanf(ls, " %15[a-zA-Z0-9_].%c = log2(abs(%15[a-zA-Z0-9_].%c));", R, &c0, S, &c1) != 4 || c0 != 'x' || c1 != 'x') return src;
    char want[200];
    snprintf(want, sizeof want, "  %s.x = log2(abs(%s.x));\n  %s.y = log2(abs(%s.y));\n  %s.z = log2(abs(%s.z));\n", R, S, R, S, R, S);
    if (strncmp(ls, want, strlen(want))) return src;
    const char *mn = strstr(src, "float4 main(");
    if (!mn) mn = strstr(src, "void main(");
    if (!mn || mn > ls) return src;
    char repl[96]; snprintf(repl, sizeof repl, "  %s.xyz = sa2v_gp3(%s.xyz);\n", R, S);
    const size_t cap = strlen(src) + sizeof GP3_FN + strlen(repl) + 16;
    char *o = malloc(cap); if (!o) return src;
    char *w = o; const char *p = src, *k = strstr(src, KK), *le = ls + strlen(want);
    while (*p) {
        if (p == mn) { memcpy(w, GP3_FN, sizeof GP3_FN - 1); w += sizeof GP3_FN - 1; }
        if (p == ls) { size_t n = strlen(repl); memcpy(w, repl, n); w += n; p = le; continue; }
        if (p == k) { memcpy(w, "1.0", 3); w += 3; p += strlen(KK); continue; }
        if (p > last && !strncmp(p, EX, 5)) { *w++ = '('; p += 5; continue; }
        *w++ = *p++;
    }
    *w = 0;
    free(src);
    return o;
}
/* Load the GXP for `fullname`: <cache>/<fullname>.<fnv of source>.gxp, else compile <cgstem>.cg (with an optional alpha-test injection)
 * and cache it. Without a .cg a plain <fullname>.gxp (shipped precompiled) is accepted. */
/* Shadow-mask caster vertex shader (every mask render-target scene: game VS 4d21c49ddd99 = position x two matrices, no varyings, POSITION
 * output only). The Vita's shader compiler turns the generated text (build/shader-cache-vita/4d21c49ddd99.vs.cg: `v0.xyzx * c4.xxxy + c4.yyyx`
 * for (x,y,z,1), partial writes of a zero-initialised o0) into a program that rasterises nothing (gfx-boomboo jobs 3-6, 2026-11-05: every
 * caster draw left 0 pixels in every shadow mask, so no shadow was visible anywhere; the same dot chain written plainly draws). This is the
 * plain form with the same parameter names, so the register map (uC[8], a_v0) still binds. Our own text, no game data. run.cfg
 * mask_vs_fix=0 uses the cache's text again. */
int sa2v_mask_vs_fix = 1;
static const char MASK_VS_TEXT[] =
    "void main(float3 a_v0, uniform float4 uC[8], float4 out out_o0 : POSITION) {\n"
    "  float4 p = float4(a_v0, 1.0);\n"
    "  float4 r = float4(dot(p, uC[0]), dot(p, uC[1]), dot(p, uC[2]), dot(p, uC[3]));\n"
    "  out_o0 = float4(dot(r, uC[4]), dot(r, uC[5]), dot(r, uC[6]), dot(r, uC[7]));\n"
    "}\n";
/* near_clip (pt121 2026-11-21, scoped pt28 2026-11-28): D3D9's near-plane clip (user clip distance CLP0 = position z, sa2v_gxm_near_clip_vs). Without it
 * geometry between the eye and the near plane is drawn hugely magnified with its depth clamped in front of everything (the black slab over the subtitles
 * of the hangar scene after the rocket movie, Hero story event 21; the solid green Biolizard). VERIFIED on the Vita (pt28 A/B, rel9c2, boot_story=hero
 * boot_story_pos=29): near_clip=0 slab, near_clip=1 clean. The GLOBAL clip (1) also removed legitimate draws in the stages (the life icon, City Escape
 * posters, Aquatic Mine water: pt122), so the default is the SCOPED one:
 *   run.cfg near_clip=2 (DEFAULT, SA2V_NEAR_CLIP_DEFAULT in sa2v_gxm_util.h; a host test fails if it goes back to 0): the clipped sibling <stem>.nc of the
 *   vertex program is used only while an event scene is up (GameMode 7 / 8, sa2v_near_clip_scene, set once per frame by sa2v_moviesub_frame); gameplay,
 *   HUD and menus never see it. 1 = every vertex program clipped (old, A/B only), 0 = off.
 * The GXP cache key is the rewritten text, so <stem>.nc reuses the files a near_clip=1 run already cached (same name + text = same file); a first use
 * compiles once (on the device when no .gxp is cached). The default lives in code, not in run.cfg: the cfg-only switch was lost once (PT5c). */
int sa2v_near_clip = SA2V_NEAR_CLIP_DEFAULT;
volatile int sa2v_near_clip_scene __attribute__((weak)) = 0;   /* 1 while GameMode 7 / 8 (event scene); same weak definition in sa2v_moviesub.c */
static unsigned near_clip_n;
typedef struct { const sa2v_gxm_map *m; int out[SA2V_GXM_MAXIN], n; char why[96]; } InstX;   /* rv2i: the instancing rewrite of a vertex program (prog_inst) */
static const int RV2I_REGS[9] = {0, 1, 2, 3, 12, 13, 14, 15, 66};
/* ps_cheap (run.cfg ps_cheap=0..3, default 0; live A/B key ps_cheap; branch ps-cheap 2026-12-03): per-draw sibling pixel programs that compute
 * the same colour with fewer USSE instructions (sa2v_gxm_cheap_ps in sa2v_gxm_util.h has the rewrites and the exactness argument).
 *   bit 1 (C70): draws whose D3D c70.xyz is exactly (1,1,1) (the colour multiplier; 1.0 on every recorded draw) use <program>.c1 / .c3: the
 *         per-pixel multiply by c70 moves into the gamma exponent multiply, which the compiler evaluates once per draw (-2 instructions
 *         per pixel in every stage program: receivers 0a3d / 98fa / c941 / ce8a and the plain stage programs 04e3 / 80f3 / 0058 / 63bd).
 *   bit 2 (SEL): the receivers' shadow factor lerp(1.0, 0.25, step) becomes a select (-1 instruction per receiver pixel, ESTIMATE).
 * A sibling is compiled on the device on first use (render thread, ~0.35 s each, then cached as <program>.cN.<fnv>.gxp); a program the
 * rewrite does not fit, or whose sibling fails to build, keeps its plain program (exact). Written by the game thread (cfg parse, ab_live),
 * latched by the render thread at the next draw (cheap_latch: a change drops every cached pipeline through res_epoch). */
int sa2v_gfx_ps_cheap;
static int g_cheap;
static unsigned cheap_logn;
static uint32_t cheap_built, cheap_failed;
static struct { uint32_t draws, used, c70_off, none; } gch;   /* per GPUSTAT window */
static int g_vfold_warming;   /* vs_fold_warm in progress: a .bad marker from an earlier (memory-starved) warm compile is retried */
static int clist_unique_gxp(const char *full, char *out, size_t cap);
static SceGxmProgram *get_gxp_nc(const char *cgstem, const char *fullname, int is_vs, int at_func, int at_ref, int nc_ok, int *nc_used, InstX *ix, int cheap, const sa2v_gxm_map *cmap) {
    char path[200];
    unsigned n = 0;
    if (!cheap && !ix && !at_func && !(is_vs && nc_ok) && !(is_vs && sa2v_mask_vs_fix && !strcmp(cgstem, "4d21c49ddd99.vs")) && !(!is_vs && g.cfg.ps_nopow)) {
        char ugp[64];
        if (clist_unique_gxp(fullname, ugp, sizeof ugp)) {
            char gp[220];
            snprintf(gp, sizeof gp, "%s/%s", g.cfg.cache_dir, ugp);
            unsigned sz;
            uint8_t *b = read_file(gp, &sz);
            if (b && sz > 64 && sceGxmProgramCheck((const SceGxmProgram *)b) == 0) return (SceGxmProgram *)b;
            free(b);
        }
    }
    snprintf(path, sizeof path, "%s/%s.cg", g.cfg.cache_dir, cgstem);
    char *src = (char *)read_file(path, &n);
    if (src && !is_vs && g.cfg.ps_nopow == 3) src = rewrite_gp3(src);
    else if (src && !is_vs && g.cfg.ps_nopow) src = rewrite_nopow(src);
    if (cheap) {   /* ps_cheap sibling (prog_cheap): the rewritten text or no program (the caller keeps the plain one) */
        if (!src || is_vs || !cmap) { free(src); return NULL; }
        int done = 0; char why[96];
        char *t = sa2v_gxm_cheap_ps(src, cmap, cheap, &done, why, sizeof why);
        free(src);
        if (!t || done != cheap) { if (cheap_logn++ < 48u) lg("ps_cheap: %s has no sibling for flags %d (applied %d%s%s)", fullname, cheap, done, why[0] ? ": " : "", why); free(t); return NULL; }
        src = t;
    }
    if (src && is_vs && !at_func && sa2v_mask_vs_fix && !strcmp(cgstem, "4d21c49ddd99.vs")) {   /* the mask caster VS: see MASK_VS_TEXT */
        char *fixed = strdup(MASK_VS_TEXT);
        if (fixed) { free(src); src = fixed; }
    }
    if (ix) {   /* rv2i: c0-3 / c12-15 / c66 as per-instance attributes (the text check refuses a program whose relative reads could reach them) */
        if (!src || !is_vs) return NULL;
        char *t = sa2v_gxm_inst_vs(src, ix->m, RV2I_REGS, 9, SA2V_GXM_MAXIN, ix->out, &ix->n, ix->why, sizeof ix->why);
        free(src); src = t;
        if (!src) { lg("rv2i: %s has no instanced program: %s", cgstem, ix->why); return NULL; }
    }
    if (src && is_vs && nc_ok) {
        char *nc = sa2v_gxm_near_clip_vs(src);
        if (nc) { free(src); src = nc; *nc_used = 1; if (near_clip_n++ < 64u) lg("near_clip: %s gets the D3D near-plane clip (CLP0) [%u]", cgstem, near_clip_n); }
    }
    if (src && at_func) {
        char *inj = inject_alpha_test(src, at_func, at_ref);
        free(src);
        src = inj;
        if (!src) { lg("alpha test (func %d) cannot be injected into %s", at_func, cgstem); return NULL; }
    }
    SceGxmProgram *prog = NULL;
    if (src) {
        char gp[220];
        const unsigned okey = g.cfg.shark_opt < 0 ? 0u : (0x5A000000u | ((unsigned)g.cfg.shark_opt << 8) | ((unsigned)g.cfg.shark_fast & 0xFFu));
        snprintf(gp, sizeof gp, "%s/%s.%08x.gxp", g.cfg.cache_dir, fullname, (unsigned)fnv(src, (unsigned)strlen(src)) ^ okey);
        unsigned sz;
        uint8_t *b = read_file(gp, &sz);
        if (b && sz > 64 && sceGxmProgramCheck((const SceGxmProgram *)b) == 0) prog = (SceGxmProgram *)b;
        else {
            free(b);
            const int boot = g.preloading && sceKernelGetThreadId() != io_skip_thid[1];   /* the loader thread is never capped */
            if (g.cfg.compile_on_device && boot && g.cfg.var_compile_max > 0 && g.boot_compiles >= g.cfg.var_compile_max) {
                g.compile_skipped = 1; g.boot_skipped++;   /* var_compile_max: left for later (loader thread or first use) */
                lg("boot compile of %s skipped (var_compile_max %d reached)", fullname, g.cfg.var_compile_max);
            } else if (g.cfg.compile_on_device) {
                /* <fullname>.<fnv>.bad: this exact source failed to compile before (libshacccg "fatal internal error" is
                 * deterministic: 98fa0c8c166e.ps.jf1.at5_64 failed in both boots of v2-shaderB2): never try it again, a failed
                 * compile costs the session its compiler */
                char bp[224]; snprintf(bp, sizeof bp, "%.*s.bad", (int)(strlen(gp) - 4), gp);
                SceIoStat bst;
                if (!g_vfold_warming && sceIoGetstat(bp, &bst) >= 0) { lg("on-device compile of %s skipped: %s marks a failed compile", fullname, bp); free(src); return NULL; }
                if (boot) g.boot_compiles++;
                const int was_broken = g.shark_broken;
                prog = compile_cg(src, is_vs, fullname);
                if (prog) {
                    if (write_file(gp, prog, sceGxmProgramGetSize(prog), 0)) lg("cannot write %s (cache not saved)", gp);
                } else if (!was_broken && g.shark_broken) {
                    if (write_file(bp, "failed\n", 7, 0) == 0) lg("wrote %s: this source is never compiled again", bp);
                }
            } else lg("no cached GXP for %s and compile_on_device is off", fullname);
        }
        free(src);
        return prog;
    }
    snprintf(path, sizeof path, "%s/%s.gxp", g.cfg.cache_dir, fullname);
    unsigned sz;
    uint8_t *b = read_file(path, &sz);
    if (b && sz > 64 && sceGxmProgramCheck((const SceGxmProgram *)b) == 0) return (SceGxmProgram *)b;
    free(b);
    return NULL;
}
static SceGxmProgram *get_gxp_x(const char *cgstem, const char *fullname, int is_vs, int at_func, int at_ref, InstX *ix) {
    int nc_used = 0;
    SceGxmProgram *p = get_gxp_nc(cgstem, fullname, is_vs, at_func, at_ref, is_vs && sa2v_near_clip == 1, &nc_used, ix, 0, NULL);
    if (!p && nc_used) {   /* the clipped text did not compile (or is marked .bad): the unclipped program, never no program */
        lg("near_clip: %s has no clipped program, the unclipped one is used", fullname);
        p = get_gxp_nc(cgstem, fullname, is_vs, at_func, at_ref, 0, &nc_used, ix, 0, NULL);
    }
    return p;
}
static SceGxmProgram *get_gxp(const char *cgstem, const char *fullname, int is_vs, int at_func, int at_ref) { return get_gxp_x(cgstem, fullname, is_vs, at_func, at_ref, NULL); }

/* Uniform upload by memcpy, proven per program: sceGxmSetUniformDataF writes a known pattern into a scratch buffer, and
 * memcpy is used for this program only if the pattern landed as one contiguous block of nconst float4 and nothing else
 * changed. Otherwise (or config no_uniform_memcpy) uploads keep going through sceGxmSetUniformDataF. */
static void ub_layout_check(Prog *p) {
    p->ub_fast = 0;
    unsigned n = (unsigned)p->core->map.nconst;
    if (!n || !p->ucp) return;
    unsigned off_words = sceGxmProgramParameterGetResourceIndex(p->ucp);
    unsigned ubsz = sceGxmProgramGetDefaultUniformBufferSize(p->gxp);       /* bytes or words: the scratch covers both */
    unsigned bytes = 4u * (ubsz > off_words + 4u * n ? ubsz : off_words + 4u * n) + 64u;
    uint8_t *buf = malloc(bytes);
    float *pat = malloc(16u * n);
    if (!buf || !pat) { free(buf); free(pat); return; }
    memset(buf, 0xA5, bytes);
    for (unsigned i = 0; i < 4u * n; i++) { uint32_t v = 0x3F800000u + 977u * (i + 1u); memcpy(&pat[i], &v, 4); }
    int ok = sceGxmProgramParameterGetCategory(p->ucp) == SCE_GXM_PARAMETER_CATEGORY_UNIFORM &&
             sceGxmProgramParameterGetType(p->ucp) == SCE_GXM_PARAMETER_TYPE_F32 &&
             sceGxmProgramParameterGetComponentCount(p->ucp) == 4 &&
             sceGxmSetUniformDataF(buf, p->ucp, 0, 4u * n, pat) >= 0 &&
             !memcmp(buf + 4u * off_words, pat, 16u * n);
    for (unsigned i = 0; ok && i < bytes; i++)
        if ((i < 4u * off_words || i >= 4u * off_words + 16u * n) && buf[i] != 0xA5) ok = 0;
    free(buf); free(pat);
    p->ub_fast = ok; p->ub_off = 4u * off_words;
    if (ok) g_stats.ub_layout_ok++; else g_stats.ub_layout_bad++;
    if (!ok) lg("%s: uniform layout self-check failed (resource index %u, %u float4): uploads use sceGxmSetUniformDataF", p->name, off_words, n);
}

/* Prepare `p` (state 0 -> 1/2): its GXP is registered with the patcher and checked against the register map. map_from: parse
 * <stem>.map (NULL = the core is already set). */
static int prog_setup(Prog *p, const char *uname, int expect_unique_consts) {
    (void)expect_unique_consts;
    p->state = 2;
    Core *c = p->core;
    if (!p->gxp) return -1;
    int r = sceGxmShaderPatcherRegisterProgram(g.patcher, p->gxp, &p->pid);
    if (r < 0) { gxm_fail("sceGxmShaderPatcherRegisterProgram", r, __LINE__); return -1; }
    p->registered = 1;
    if (c->map.nconst) {
        p->ucp = sceGxmProgramFindParameterByName(p->gxp, uname);
        if (!p->ucp) { lg("%s: uniform array %s missing in the compiled program", p->name, uname); return -1; }
        if ((int)sceGxmProgramParameterGetArraySize(p->ucp) != c->map.nconst) {
            lg("%s: uC size %u != map %d", p->name, sceGxmProgramParameterGetArraySize(p->ucp), c->map.nconst); return -1;
        }
        ub_layout_check(p);
    }
    p->nlive = 0;
    unsigned np = sceGxmProgramGetParameterCount(p->gxp);
    for (unsigned k = 0; k < np; k++) {
        const SceGxmProgramParameter *pp = sceGxmProgramGetParameter(p->gxp, k);
        const char *nm = sceGxmProgramParameterGetName(pp);
        int cat = sceGxmProgramParameterGetCategory(pp);
        if (cat == SCE_GXM_PARAMETER_CATEGORY_SAMPLER) {
            if (p->is_vs) { lg("%s: vertex-stage sampler %s is not supported", p->name, nm); return -1; }
            int reg = nm[0] == 's' ? atoi(nm + 1) : -1, found = 0;
            for (int q = 0; q < c->map.nsamp; q++) if (c->map.samp_reg[q] == reg) found = 1;
            if (!found) { lg("%s: sampler %s is not in the register map", p->name, nm); return -1; }
            p->live_reg[p->nlive] = reg; p->live_unit[p->nlive] = (int)sceGxmProgramParameterGetResourceIndex(pp); p->nlive++;
        } else if (cat == SCE_GXM_PARAMETER_CATEGORY_ATTRIBUTE) {
            int ok = 0;
            for (int q = 0; q < c->map.nin; q++) if (!strcmp(c->map.in[q].name, nm)) { p->inp[q] = pp; ok = 1; }
            if (!ok) { lg("%s: attribute %s is not in the register map", p->name, nm); return -1; }
        }
    }
    if (p->is_vs) for (int q = 0; q < c->map.nin; q++) if (!p->inp[q]) { lg("%s: map input %s is not in the program", p->name, c->map.in[q].name); return -1; }
    p->state = 1;
    return 0;
}

static Core *core_load(const char *stem) {
    char path[200];
    snprintf(path, sizeof path, "%s/%s.map", g.cfg.cache_dir, stem);
    char *txt = (char *)read_file(path, NULL);
    if (!txt) return NULL;
    Core *c = calloc(1, sizeof *c);
    if (!c) { free(txt); return NULL; }
    if (sa2v_gxm_map_parse(&c->map, txt)) { lg("map %s: %s", path, c->map.err); free(txt); free(c); return NULL; }
    free(txt);
    c->stage = calloc((size_t)(c->map.nconst ? c->map.nconst : 1) * 4, sizeof(float));
    if (!c->stage) { free(c); return NULL; }
    for (int i = 0; i < c->map.ndef; i++) { memcpy(c->stage + 4 * c->map.def[i].idx, c->map.def[i].v, 16); c->isdef[c->map.def[i].idx] = 1; c->has_def = 1; }
    c->gen = 1;
    c->synced = 0xFFFFFFFFu;         /* never synced: the first sync compares every register */
    /* reverse map for the dirty-register refresh (refresh_dirty): exact only when no register feeds two slots */
    memset(c->slot_of, 0xFF, sizeof c->slot_of);
    c->incr_ok = 1;
    for (int i = 0; i < c->map.nrange && c->incr_ok; i++)
        for (int k = 0; k < c->map.rng[i][1]; k++) {
            int reg = c->map.rng[i][0] + k, at = c->map.rng[i][2] + k;
            if (reg < 0 || reg >= 256 || at < 0 || at >= 256 || at >= c->map.nconst || c->slot_of[reg] != -1) { c->incr_ok = 0; break; }
            c->slot_of[reg] = (int16_t)(c->isdef[at] ? -2 : at);
        }
    return c;
}

/* near_clip=2: the near-plane-clipped sibling of a vertex program (same core, own GXP: the .cg text + CLP0). The GXP file name is the base's own, so a
 * near_clip=1 run's cached .gxp is found. NULL result = the unclipped base (never no program); a failed build is retried twice more (heap / compile limits). */
static Prog *prog_nc(Prog *base) {
    if (!base->is_vs || base->state != 1) return base;
    if (base->nc && base->nc->state == 1) return base->nc;
    if (base->nc_tried >= 3 || base->nc) return base;
    base->nc_tried++;
    Prog *p = calloc(1, sizeof *p);
    if (!p) return base;
    snprintf(p->name, sizeof p->name, "%.88s.nc", base->name);
    snprintf(p->cgstem, sizeof p->cgstem, "%s", base->cgstem);
    p->is_vs = 1; p->core = base->core; p->owns_core = 0;
    int used = 0;
    p->gxp = get_gxp_nc(base->cgstem, base->name, 1, 0, 0, 1, &used, NULL, 0, NULL);
    if (p->gxp && used && prog_setup(p, "uC", 0) == 0) { base->nc = p; lg("near_clip=2: %s clipped sibling ready (event scene)", base->name); return p; }
    if (p->gxp && !used) base->nc_tried = 3;   /* the rewrite declined (screen-space program, pt1204): final, no retries */
    lg("near_clip=2: %s has no clipped sibling (attempt %d), the unclipped program is used", base->name, base->nc_tried);
    if (base->nc_tried >= 3) { p->state = 2; base->nc = p; } else { free(p); }
    return base;
}

/* Load a complete program from the cache: map + GXP. Tries <stem>, then <stem>.u (the unrolled fallback of looping vertex shaders). */
static Prog *prog_load(const char *stem, int is_vs) {
    static const char *const suffix[2] = {"", ".u"};
    for (int s = 0; s < 2; s++) {
        char nm[96];
        snprintf(nm, sizeof nm, "%s%s", stem, suffix[s]);
        Core *c = core_load(nm);
        if (!c) { if (!s) return NULL; continue; }
        Prog *p = calloc(1, sizeof *p);
        if (!p) { free(c->stage); free(c); return NULL; }
        snprintf(p->name, sizeof p->name, "%s", nm);
        snprintf(p->cgstem, sizeof p->cgstem, "%s", nm);
        p->is_vs = is_vs; p->core = c; p->owns_core = 1;
        p->gxp = get_gxp(nm, nm, is_vs, 0, 0);
        if (p->gxp && prog_setup(p, "uC", 1) == 0) { g_stats.shaders_loaded++; return p; }
        if (!g.compile_skipped) lg("program %s unusable", nm);
        free(c->stage); free(c); free(p);
    }
    return NULL;
}

static Prog *ld_take(int *job, int *pending);
/* alpha-test sibling of a pixel program (compiled on first use, then cached on ux0) */
static AI1 Prog *prog_at(Prog *base, int func, int ref) {
    int slot = -1;
    for (int i = 0; i < base->nat; i++) if (base->at[i].func == func && base->at[i].ref == ref) {
        if (base->at[i].job) {
            int pend = 0; Prog *q = NULL;
            for (int w = 0; w < 5000; w++) {
                pend = 0; q = ld_take(&base->at[i].job, &pend);
                if (!pend) break;
                sceKernelDelayThread(1000);
            }
            if (q) q->state = 1;
            base->at[i].p = q;
        }
        if (base->at[i].p) return base->at[i].p;
        slot = i;
        break;
    }
    if (slot < 0) {
        if (base->nat >= MAX_AT) return NULL;
        slot = base->nat++;
    }
    Prog *p = calloc(1, sizeof *p);
    if (!p) return NULL;
    snprintf(p->name, sizeof p->name, "%.70s.at%d_%d", base->name, func, ref);
    snprintf(p->cgstem, sizeof p->cgstem, "%s", base->cgstem);
    p->is_vs = 0; p->core = base->core; p->owns_core = 0;
    p->gxp = get_gxp(base->cgstem, p->name, 0, func, ref);
    if (!(p->gxp && prog_setup(p, "uC", 0) == 0)) { lg("alpha-test program %s unusable", p->name); p->state = 2; }
    base->at[slot].func = func; base->at[slot].ref = ref; base->at[slot].p = p; base->at[slot].job = 0;
    return p;
}

/* ps_cheap: the sibling of pixel program `base` for flags f (1..3), compiled on first use from the base's .cg (+ its alpha-test injection when
 * `base` is an alpha-test sibling <x>.at<func>_<ref>). Shares the base's core: the rewrite keeps every uC read (same array, same slots).
 * NULL = no sibling (the rewrite does not apply, or the compile / patcher registration failed): the caller draws with `base`. */
static Prog *prog_cheap(Prog *base, int f) {
    if (f < 1 || f > 3 || base->is_vs || base->state != 1 || base->is_cheap) return NULL;
    Prog *c = base->ch[f - 1];
    if (c) return c->state == 1 ? c : NULL;
    if (base->ch_tried & (1u << f)) return NULL;
    base->ch_tried |= (uint8_t)(1u << f);
    int af = 0, ar = 0;
    const char *at = strstr(base->name, ".at");
    if (at && sscanf(at, ".at%d_%d", &af, &ar) != 2) { af = ar = 0; }
    Prog *p = calloc(1, sizeof *p);
    if (!p) return NULL;
    snprintf(p->name, sizeof p->name, "%.88s.c%d", base->name, f);
    snprintf(p->cgstem, sizeof p->cgstem, "%s", base->cgstem);
    p->is_vs = 0; p->core = base->core; p->owns_core = 0; p->is_cheap = 1;
    int nc_unused = 0;
    p->gxp = get_gxp_nc(base->cgstem, p->name, 0, af, ar, 0, &nc_unused, NULL, f, &base->core->map);
    if (p->gxp && prog_setup(p, "uC", 0) == 0 && p->nlive == base->nlive) {
        base->ch[f - 1] = p; cheap_built++;
        if (cheap_logn++ < 48u) lg("ps_cheap: sibling %s ready", p->name);
        return p;
    }
    if (p->gxp) { if (cheap_logn++ < 48u) lg("ps_cheap: sibling %s unusable (setup / %d vs %d samplers): the plain program is used", p->name, p->nlive, base->nlive); cheap_failed++; }
    p->state = 2; base->ch[f - 1] = p;   /* kept: answers NULL from now on */
    return NULL;
}
static AI1 int cheap_flags(const sa2v_gfx_state *st) {   /* the sibling flags of this draw (0 = plain programs) */
    int f = g_cheap & SA2V_PSCHEAP_SEL;
    if (g_cheap & SA2V_PSCHEAP_C70) {
        uint32_t u[3]; memcpy(u, st->psf[70], 12);
        if ((u[0] == 0x3F800000u) & (u[1] == 0x3F800000u) & (u[2] == 0x3F800000u)) f |= SA2V_PSCHEAP_C70;
    }
    return f;
}
static inline void cheap_latch(void) {
    int r = __atomic_load_n(&sa2v_gfx_ps_cheap, __ATOMIC_ACQUIRE) & 3;
    if (r != g_cheap) { g_cheap = r; g.res_epoch++; lg("ps_cheap %d (pipeline cache dropped)", r); }
}
/* tex_bilin (run.cfg tex_bilin=0|1, default 0; live A/B key tex_bilin; branch gpu-trims 2026-12-04): nearest-mip instead of trilinear for
 * MIPFILTER POINT/LINEAR draws (sa2v_gxm_mip_bilin in sa2v_gxm_util.h has the visual note). Written by the game thread (cfg parse, ab_live),
 * latched by the render thread at the next draw: a change forgets the bound textures so every unit gets the new descriptor. */
int sa2v_gfx_tex_bilin = 1;
static int g_tex_bilin = 1;
static inline void tex_bilin_latch(void) {
    int r = __atomic_load_n(&sa2v_gfx_tex_bilin, __ATOMIC_ACQUIRE) ? 1 : 0;
    if (r != g_tex_bilin) { g_tex_bilin = r; memset(g.bound, 0, sizeof g.bound); g.bound_prog = NULL; lg("tex_bilin %d (bound textures dropped)", r); }
}

/* rv2i (docs/RV2_STAGE1.md "rv2i"): the instanced sibling of a vertex program, <name>.ri: the same text with VS c0-3 / c12-15 / c66 read from
 * per-instance attributes i_c<reg> (sa2v_gxm_inst_vs), compiled on first use (cached .gxp keyed by the rewritten text). Own core: the map's inputs
 * + one input per instanced register (usage 100 + reg: get_vprog binds them to stream 1, INSTANCE_16BIT). NULL = no such program (the caller
 * draws the group as single draws). */
extern uint32_t sa2v_rv2i_gx[8];   /* (sa2v_nce.c, RV2I line) 0 programs made, 1 refused, 2 group draws, 3 instances drawn, 4 refused group draws (expanded by the caller), 5 list indices written */
#define rv2i_n sa2v_rv2i_gx
static Prog *prog_inst(Prog *base) {
    if (base->inst_tried) return base->inst && base->inst->state == 1 ? base->inst : NULL;
    base->inst_tried = 1;
    if (!base->is_vs || base->state != 1) return NULL;
    Core *c = calloc(1, sizeof *c); Prog *p = calloc(1, sizeof *p);
    float *stg = calloc((size_t)(base->core->map.nconst ? base->core->map.nconst : 1) * 4, sizeof(float));
    if (!c || !p || !stg) { free(c); free(p); free(stg); rv2i_n[1]++; return NULL; }
    *c = *base->core; c->stage = stg; memcpy(stg, base->core->stage, (size_t)(c->map.nconst ? c->map.nconst : 1) * 16u);
    c->gen = 1; c->synced = 0xFFFFFFFFu;
    snprintf(p->name, sizeof p->name, "%.80s.ri", base->name);
    snprintf(p->cgstem, sizeof p->cgstem, "%s", base->cgstem);
    p->is_vs = 1; p->core = c; p->owns_core = 1;
    InstX ix; memset(&ix, 0, sizeof ix); ix.m = &base->core->map;
    p->gxp = get_gxp_x(base->cgstem, p->name, 1, 0, 0, &ix);
    if (p->gxp && ix.n > 0 && c->map.nin + ix.n <= SA2V_GXM_MAXIN) {
        for (int k = 0; k < ix.n; k++) { int q = c->map.nin++; c->map.in[q].usage = 100 + ix.out[k]; c->map.in[q].index = 0; snprintf(c->map.in[q].name, sizeof c->map.in[q].name, "i_c%d", ix.out[k]); }
        if (prog_setup(p, "uC", 1) == 0) { base->inst = p; rv2i_n[0]++; lg("rv2i: instanced program %s (%d per-instance registers)", p->name, ix.n); return p; }
    }
    lg("rv2i: instanced program %s unusable", p->name);
    rv2i_n[1]++; p->state = 2; base->inst = p;   /* (kept: inst_tried answers from now on) */
    return NULL;
}

/* ---------------------------------------------------------------------------------------- var_async loader */
/* var_async (config): the optional programs (K variants, linked variants, pruned vertex programs) are read, and compiled when
 * no .gxp is cached, by a low-priority loader thread; the render thread keeps drawing with the exact fallback (dynamic base,
 * plain pixel program, unpruned vertex program) until the program is ready, then registers it with the patcher (no I/O).
 * Warm jobs (boot compiles that var_compile_max skipped, incl. alpha-test siblings) only compile and cache the .gxp.
 * Job states: 0 free, -1 being filled, 1 queued, 2 loading, 3 done (result in `out`, taken by the render thread). */
typedef struct { volatile int st; int kind, is_vs, func, ref; uint8_t urg; char name[96], cgstem[96]; Core *core; Prog *out; } LJob;   /* kind 0 program, 1 warm, 2 alpha-test sibling (core = the base's); urg 1 = live draw demand */
#define NLJOB 512                  /* var_preload 32 queues every cached variant and pruned program at boot (~160 for the linked cache + package B) */
static LJob ljob[NLJOB];
static SceUID ld_thid = -1; static int ld_failed;
static uint32_t ld_loaded, ld_warmed, ld_full;
/* the I/O half of prog_load: map + GXP read (or compiled), not registered with the patcher (that stays on the render thread) */
static Prog *prog_load_io(const char *stem, int is_vs) {
    static const char *const suffix[2] = {"", ".u"};
    for (int s = 0; s < 2; s++) {
        char nm[96];
        snprintf(nm, sizeof nm, "%s%s", stem, suffix[s]);
        Core *c = core_load(nm);
        if (!c) { if (!s) return NULL; continue; }
        Prog *p = calloc(1, sizeof *p);
        if (!p) { free(c->stage); free(c); return NULL; }
        snprintf(p->name, sizeof p->name, "%s", nm);
        snprintf(p->cgstem, sizeof p->cgstem, "%s", nm);
        p->is_vs = is_vs; p->core = c; p->owns_core = 1;
        p->gxp = get_gxp(nm, nm, is_vs, 0, 0);
        if (p->gxp) return p;
        free(c->stage); free(c); free(p);
    }
    return NULL;
}
/* the render-thread half: register + interface checks (no I/O). NULL = unusable (the caller keeps its fallback). */
static Prog *prog_finish(Prog *p) {
    if (!p) return NULL;
    if (prog_setup(p, "uC", 1) == 0) { g_stats.shaders_loaded++; return p; }
    lg("program %s unusable", p->name);
    if (p->owns_core) { free(p->core->stage); free(p->core); }
    free(p);
    return NULL;
}
static int ld_busy(void) {
    for (int i = 0; i < NLJOB; i++) if (ljob[i].st == 1 || ljob[i].st == 2 || ljob[i].st == -1) return 1;
    return 0;
}
extern volatile int sa2v_vfs_index_busy __attribute__((weak));
static unsigned ld_vfs_wait_ms;
static int clist_has_gxp(const char *full);
static volatile int nclist = -1;
static void clist_load(void);
static int clist_has_ext(const char *full, const char *ext);
static int ld_job_cached(const LJob *j) {
    if (j->kind == 1) return 0;
    return __atomic_load_n(&nclist, __ATOMIC_ACQUIRE) > 0 ? clist_has_gxp(j->name) : 1;
}
static int ld_thread(SceSize a, void *arg) {
    (void)a; (void)arg;
    io_skip_thid[1] = sceKernelGetThreadId();
    /* ld_after_vfs (2026-12-03): the boot listing of the game tree (sa2v_vfsidx, ~11 s of card listing) and this thread's variant
     * reads slow each other down, and the game then waits for its files (CE: +10..+25 s before the stage). Wait for the listing
     * first (at most 60 s); draws use the exact fallbacks meanwhile, as for any job not yet done. */
    if (g.cfg.ld_after_vfs && &sa2v_vfs_index_busy)
        while (sa2v_vfs_index_busy && ld_vfs_wait_ms < 60000u) { sceKernelDelayThread(20000); ld_vfs_wait_ms += 20u; }
    if (ld_vfs_wait_ms) lg("variant loader waited %u ms for the VFS index listing", ld_vfs_wait_ms);
    /* Wave 45b: do NOT call clist_load() at boot (sceIoDread over shaders/ took 0.5-11s on ux0: during load); shd_stage + ld_submit_hi handles hot shaders */
    for (;;) {
        int pick = -1;
        /* Priority: 0 = urg>=2 cached (vs_fold/vs_prune/ps_ivar), 1 = urg==1 cached (K-var/at), 2 = preload cached, 3 = uncached live, 4 = warm */
        for (int prio = 0; prio < 5 && pick < 0; prio++) {
            for (int i = 0; i < NLJOB; i++) {
                if (ljob[i].st != 1) continue;
                const int is_warm = (ljob[i].kind == 1);
                if (prio == 0 && (is_warm || ljob[i].urg < 2 || !ld_job_cached(&ljob[i]))) continue;
                if (prio == 1 && (is_warm || ljob[i].urg != 1 || !ld_job_cached(&ljob[i]))) continue;
                if (prio == 2 && (is_warm || !ld_job_cached(&ljob[i]))) continue;
                if (prio == 3 && is_warm) continue;
                pick = i;
                break;
            }
        }
        if (pick < 0) { sceKernelDelayThread(2000); continue; }
        __sync_synchronize();
        LJob *j = &ljob[pick]; j->st = 2;
        if (j->kind == 0) { j->out = prog_load_io(j->name, j->is_vs); ld_loaded++; __sync_synchronize(); j->st = 3; }
        else if (j->kind == 2) {               /* alpha-test sibling: the base's interface, the injected source's GXP */
            Prog *q = calloc(1, sizeof *q);
            if (q) {
                snprintf(q->name, sizeof q->name, "%s", j->name); snprintf(q->cgstem, sizeof q->cgstem, "%s", j->cgstem);
                q->is_vs = 0; q->core = j->core; q->owns_core = 0;
                q->gxp = get_gxp(j->cgstem, j->name, 0, j->func, j->ref);
                if (!q->gxp) { free(q); q = NULL; }
            }
            j->out = q; ld_loaded++; __sync_synchronize(); j->st = 3;
        }
        else { SceGxmProgram *x = get_gxp(j->cgstem, j->name, j->is_vs, j->func, j->ref); free(x); ld_warmed++; __sync_synchronize(); j->st = 0; }
    }
    return 0;
}
static int ld_up(void) {
    if (ld_thid >= 0) return 0;
    if (ld_failed) return -1;
    ld_thid = sceKernelCreateThread("sa2v_varld", ld_thread, 162, 0x80000, 0, 0x60000, NULL);   /* Wave 45b: prio 162 (below CRI 161 so shader reads never starve boot/stage loads); cores 1-2, 512 KB stack */
    if (ld_thid < 0 || sceKernelStartThread(ld_thid, 0, NULL) < 0) {
        const unsigned code = (unsigned)ld_thid;
        ld_thid = -1; ld_failed = 1;
        lg_now("variant loader thread unavailable (0x%08X): var_async loads stay synchronous", code);
        return -1;
    }
    return 0;
}
/* queue a job; returns its index + 1, or 0 (no thread / table full: the caller loads synchronously or keeps its fallback) */
static int ld_submit_core_u(int kind, const char *name, const char *cgstem, int is_vs, int func, int ref, Core *core, int urg) {
    if (ld_up() < 0) return 0;
    for (int i = 0; i < NLJOB; i++) {
        if (!__sync_bool_compare_and_swap(&ljob[i].st, 0, -1)) continue;
        LJob *j = &ljob[i];
        j->kind = kind; j->is_vs = is_vs; j->func = func; j->ref = ref; j->urg = (uint8_t)urg; j->core = core; j->out = NULL;
        snprintf(j->name, sizeof j->name, "%s", name); snprintf(j->cgstem, sizeof j->cgstem, "%s", cgstem ? cgstem : name);
        __sync_synchronize();
        j->st = 1;
        return i + 1;
    }
    ld_full++;
    return 0;
}
static int ld_submit_core(int kind, const char *name, const char *cgstem, int is_vs, int func, int ref, Core *core) { return ld_submit_core_u(kind, name, cgstem, is_vs, func, ref, core, 0); }
static int ld_submit(int kind, const char *name, const char *cgstem, int is_vs, int func, int ref) { return ld_submit_core_u(kind, name, cgstem, is_vs, func, ref, NULL, 0); }
static int ld_submit_urg(int kind, const char *name, const char *cgstem, int is_vs, int func, int ref) { return ld_submit_core_u(kind, name, cgstem, is_vs, func, ref, NULL, 1); }
static int ld_submit_hi(int kind, const char *name, const char *cgstem, int is_vs, int func, int ref) { return ld_submit_core_u(kind, name, cgstem, is_vs, func, ref, NULL, 2); }
/* a finished load job (render thread): *job (index + 1) is cleared and the registered program returned; *pending = 1 while it runs */
static Prog *ld_take(int *job, int *pending) {
    LJob *j = &ljob[*job - 1];
    if (j->st != 3) { *pending = 1; return NULL; }
    __sync_synchronize();
    Prog *p = j->out; j->out = NULL;
    __sync_synchronize();
    j->st = 0; *job = 0;
    return prog_finish(p);
}

/* var_async: the alpha-test sibling of a VARIANT, loaded by the loader thread. NULL with *pending = 1 while it loads: the
 * caller then uses the base program's sibling (the dynamic base computes the same values: exact). */
/* package B's folded linked variants (<hash>.ps.jfN) get no alpha-test sibling of their own: 98fa0c8c166e.ps.jf1.at5_64 hits
 * libshacccg's "fatal internal error" (v2-shaderB2 boot 1 and 2), jf0 cannot be injected at all, and none is cached. Their
 * alpha-tested draws use the base program's sibling (exact: the same fallback as while a sibling loads). The production linked
 * variants (.ps.jN) keep their cached siblings. */
static int is_linked_variant(const Prog *b) { const char *q = strstr(b->name, ".ps.jf"); return q && q[6] >= '0' && q[6] <= '9'; }
static Prog *prog_at_async(Prog *b, int func, int ref, int *pending) {
    if (is_linked_variant(b)) return NULL;
    for (int i = 0; i < b->nat; i++)
        if (b->at[i].func == func && b->at[i].ref == ref) {
            if (b->at[i].job) {
                Prog *q = ld_take(&b->at[i].job, pending);
                if (*pending) return NULL;
                if (q) q->state = 1; else lg("alpha-test program %.70s.at%d_%d unusable: the base program's sibling is used", b->name, func, ref);
                b->at[i].p = q;
            }
            return b->at[i].p;
        }
    if (b->nat >= MAX_AT) return NULL;
    char nm[96]; snprintf(nm, sizeof nm, "%.70s.at%d_%d", b->name, func, ref);
    const int job = ld_submit_core(2, nm, b->cgstem, 0, func, ref, b->core);
    if (!job) return prog_at(b, func, ref);
    b->at[b->nat].func = func; b->at[b->nat].ref = ref; b->at[b->nat].p = NULL; b->at[b->nat].job = job; b->nat++;
    *pending = 1;
    return NULL;
}

/* var_preload (config): load the variants now (shader creation = boot) instead of on their first draw. Same calls as the lazy
 * paths in shd_pick / shd_pick_linked / prog_at, which then find `tried` set and the same program: the pick is unchanged. */
/* one boot load for var_preload; a compile that var_compile_max skipped leaves the entry for later (`*tried` reset; with
 * var_async a warm job compiles and caches it in the background) and counts in *skipped */
static Prog *preload_one(const char *name, int is_vs, int *tried, int *skipped) {
    g.compile_skipped = 0;
    Prog *p = prog_load(name, is_vs);
    if (!p && g.compile_skipped) { *tried = 0; (*skipped)++; if (g.cfg.var_async) ld_submit(1, name, name, is_vs, 0, 0); }
    g.compile_skipped = 0;
    return p;
}
/* alpha-test sibling GREATER 64 at boot; a skipped compile removes the failed entry so first use tries again */
static int preload_at(Prog *b, int *skipped) {
    g.compile_skipped = 0;
    Prog *a = prog_at(b, 5, 64);
    int ok = a && a->state == 1;
    if (g.compile_skipped && b->nat && b->at[b->nat - 1].p == a && a && a->state != 1) {
        b->nat--; free(a); (*skipped)++;
        if (g.cfg.var_async) { char nm[96]; snprintf(nm, sizeof nm, "%.70s.at5_64", b->name); ld_submit(1, nm, b->cgstem, 0, 5, 64); }
    }
    g.compile_skipped = 0;
    return ok;
}
/* var_preload 16: the cache directory listing, read once (thread-safe publish between render thread & sa2v_varld) */
static char (*clist)[48]; static volatile int clist_busy;
static void clist_load(void) {
    if (__atomic_load_n(&nclist, __ATOMIC_ACQUIRE) >= 0) return;
    while (__sync_lock_test_and_set(&clist_busy, 1)) sceKernelDelayThread(1000);
    if (__atomic_load_n(&nclist, __ATOMIC_ACQUIRE) >= 0) { __sync_lock_release(&clist_busy); return; }
    int n = 0, cap = 0;
    char (*arr)[48] = NULL;
    const SceUID d = sceIoDopen(g.cfg.cache_dir);
    if (d < 0) lg("cache listing: sceIoDopen %s failed (0x%08X)", g.cfg.cache_dir, (unsigned)d);
    else {
        for (;;) {
            SceIoDirent e; memset(&e, 0, sizeof e);
            if (sceIoDread(d, &e) <= 0) break;
            if (n == cap) { cap = cap ? cap * 2 : 512; void *p = realloc(arr, (size_t)cap * sizeof *arr); if (!p) break; arr = p; }
            snprintf(arr[n++], sizeof *arr, "%.47s", e.d_name);   /* cache names are <= 41 chars; longer ones never match a program */
        }
        sceIoDclose(d);
    }
    clist = arr;
    __atomic_store_n(&nclist, n, __ATOMIC_RELEASE);
    __sync_lock_release(&clist_busy);
}
/* a pruned program must share the base's constant / range / input layout (the same test as the lazy path in prog_pruned) */
static Prog *pruned_check(Prog *p, const Prog *vp, const char *nm) {
    if (p && (p->core->map.nconst != vp->core->map.nconst || p->core->map.nrange != vp->core->map.nrange || p->core->map.nin != vp->core->map.nin)) {
        lg("pruned program %s: register map differs from %s, not used", nm, vp->name); return NULL;
    }
    return p;
}
/* var_preload 16: every <vs>.o<mask>.map of the listing becomes a pr[] entry of the base vertex program: queued on the loader
 * (via) or loaded now. prog_pruned then finds the entry (ready, pending or unusable) instead of reading the card mid-game. */
/* 2026-10-29 fix: only masks with a cached .gxp in the listing (an uncached one would be compiled at boot: 43 pruned programs
 * of ecaefd6a57a1 / 096c211863ef had no .gxp on Vita 2, and those compiles filled the C heap), and only for the FIRST shader
 * object of a base name (the game creates 5507882cdba5.vs 8 times: 8 x 22 private copies). Other copies keep the lazy path
 * (var_async: queued on the loader at first use, the unpruned program until then: exact, no render-thread I/O). */
static char (*pr_done)[40]; static int npr_done, cap_pr_done;
static int clist_has_gxp(const char *full) {
    const int nc = __atomic_load_n(&nclist, __ATOMIC_ACQUIRE);
    const size_t n = strlen(full);
    for (int i = 0; i < nc; i++) {
        const char *c = clist[i];
        if (!strncmp(c, full, n) && c[n] == '.' && strlen(c + n) == 13 && !strcmp(c + n + 9, ".gxp")) return 1;   /* <full>.<8 hex>.gxp */
    }
    return 0;
}
static int clist_has_ext(const char *full, const char *ext) {
    const int nc = __atomic_load_n(&nclist, __ATOMIC_ACQUIRE);
    const size_t n = strlen(full), le = strlen(ext);
    for (int i = 0; i < nc; i++) {
        const char *c = clist[i];
        if (!strncmp(c, full, n) && !strcmp(c + n, ext) && strlen(c) == n + le) return 1;
    }
    return 0;
}
static int clist_unique_gxp(const char *full, char *out, size_t cap) {
    const int nc = __atomic_load_n(&nclist, __ATOMIC_ACQUIRE);
    if (nc <= 0) return 0;
    const size_t n = strlen(full);
    int hit = -1;
    for (int i = 0; i < nc; i++) {
        const char *c = clist[i];
        if (!strncmp(c, full, n) && c[n] == '.' && strlen(c + n) == 13 && !strcmp(c + n + 9, ".gxp")) {
            if (hit >= 0) return 0;   /* ambiguous: multiple cached hashes, fall back to .cg FNV */
            hit = i;
        }
    }
    if (hit < 0) return 0;
    snprintf(out, cap, "%s", clist[hit]);
    return 1;
}
static void preload_pruned(Prog *vp, int via, int *nq, int *nl, int *bad) {
    clist_load();
    for (int i = 0; i < npr_done; i++) if (!strcmp(pr_done[i], vp->name)) return;
    if (npr_done == cap_pr_done) { int c = cap_pr_done ? cap_pr_done * 2 : 16; void *n = realloc(pr_done, (size_t)c * sizeof *pr_done); if (!n) return; pr_done = n; cap_pr_done = c; }
    snprintf(pr_done[npr_done++], sizeof *pr_done, "%.39s", vp->name);
    const size_t ln = strlen(vp->name);
    for (int i = 0; i < nclist && vp->npr < MAX_PR; i++) {
        const char *nm = clist[i];
        if (strncmp(nm, vp->name, ln) || strncmp(nm + ln, ".o", 2)) continue;
        char *e; const unsigned long m = strtoul(nm + ln + 2, &e, 16);
        if (e != nm + ln + 6 || strcmp(e, ".map")) continue;
        int dup = 0;
        for (int k = 0; k < vp->npr; k++) if (vp->pr[k].mask == (uint32_t)m) dup = 1;
        if (dup) continue;
        char full[96]; snprintf(full, sizeof full, "%.80s.o%04x", vp->name, (unsigned)m);
        if (!clist_has_gxp(full)) continue;        /* not cached: never compiled at boot (the lazy path handles a real use) */
        if (via) {
            const int job = ld_submit(0, full, NULL, 1, 0, 0);
            if (job) { vp->pr[vp->npr].mask = (uint32_t)m; vp->pr[vp->npr].p = NULL; vp->pr[vp->npr].job = job; vp->npr++; (*nq)++; continue; }
        }
        Prog *p = pruned_check(prog_load(full, 1), vp, full);
        vp->pr[vp->npr].mask = (uint32_t)m; vp->pr[vp->npr].p = p; vp->pr[vp->npr].job = 0; vp->npr++;
        if (p) (*nl)++; else { (*bad)++; lg("pruned vertex program %s unusable: the unpruned program is used", full); }
    }
}
/* var_preload 4 with the loader (32): the .at5_64 sibling of a variant that just arrived is queued at once (kind 2 job), so the
 * first alpha-tested draw usually finds it ready; until then the draw uses the base's sibling (exact). Never loads synchronously. */
static void at_prefetch(Prog *b) {
    if (!(g.cfg.var_preload & 4) || !b || b->is_vs || b->nat >= MAX_AT || is_linked_variant(b)) return;
    for (int i = 0; i < b->nat; i++) if (b->at[i].func == 5 && b->at[i].ref == 64) return;
    char nm[96]; snprintf(nm, sizeof nm, "%.70s.at5_64", b->name);
    const int job = ld_submit_core(2, nm, b->cgstem, 0, 5, 64, b->core);
    if (job) { b->at[b->nat].func = 5; b->at[b->nat].ref = 64; b->at[b->nat].p = NULL; b->at[b->nat].job = job; b->nat++; }
}
/* vs_fold (run.cfg vs_fold=0|1, live A/B key vs_fold; branch vs-fold 2026-12-04; key absent = -1: no .fold file is ever read, the
 * draw path is the one before). <stem>.fold (sa2v_gxm_fold_parse, tools/gpu2/vsfold_pkg.py) maps the draw's fold lanes (VS 5507: the ten
 * K lanes + the light flags c70-73.x / c78-81.x) to a folded program <variant>; the draw uses <variant>.o<mask> (mask = the vs_prune mask
 * for the bound pixel program) when that file exists, else exactly the program it used before (K variant / pruned base). The folded text
 * is the base program with the loop unrolled and those lanes as literals (the compiler drops the light loop and its branches); every
 * data operation is the base's (tools/gpu2/vsfold_exact.py: bit-identical outputs under four lerp lowerings). Written by the game thread,
 * latched by the render thread at the next draw (a change drops every cached pipeline through res_epoch). Misses -> wanted_vfold.txt
 * "<stem> <mask> <bits...>" (vsfold_pkg.py --tuples). */
int sa2v_gfx_vs_fold = 1;   /* default ON since 12-13 (Jast 02:01: promote if City Escape is clean; Vita 2 CE 4 runs: no extra stutter, GPU -2.3 ms; WB GPU 17.3 -> 9.8). Without the shader package on the card it does nothing. */
static void wanted_append(int kind, const char *line, unsigned n);
static int g_vs_fold;
static struct { uint32_t draws, folded, plain, no_row, no_prog, loaded, unusable; } gvf;   /* GPUSTAT VSFOLD (draws: of shaders with a .fold) */
#define VF_MASKS 12
typedef struct VFold {
    sa2v_gxm_fold f;
    uint32_t reg_mask[8];
    struct { struct { uint32_t mask; Prog *p; int job, tried; } m[VF_MASKS]; int n; } prog[SA2V_GXM_FOLD_ROWS];
    uint32_t last_key[SA2V_GXM_FOLD_LANES]; int last_row, last_valid;
    int nwanted; uint32_t wanted[32][SA2V_GXM_FOLD_LANES + 1];
} VFold;
static inline int vfold_dirty(const VFold *v, const uint32_t m[8]) {
    return ((v->reg_mask[0] & m[0]) | (v->reg_mask[1] & m[1]) | (v->reg_mask[2] & m[2]) | (v->reg_mask[3] & m[3]) |
            (v->reg_mask[4] & m[4]) | (v->reg_mask[5] & m[5]) | (v->reg_mask[6] & m[6]) | (v->reg_mask[7] & m[7])) != 0u;
}
static inline void vfold_latch(void) {
    const int r = __atomic_load_n(&sa2v_gfx_vs_fold, __ATOMIC_ACQUIRE) > 0 ? 1 : 0;
    if (r != g_vs_fold) { g_vs_fold = r; g.res_epoch++; lg("vs_fold %d (pipeline cache dropped)", r); }
}
/* vs_fold_warm (run.cfg vs_fold_warm=1, default 0; a one-off install step): every program named in <stem>.fold.warm (one per line, the
 * folded programs of the package: tools/gpu2/vsfold_pkg.py) is compiled now, on this thread, and cached as its .gxp, so no draw ever
 * compiles one later (first use on the render thread costs ~1.2 s each: the 2026-12-04 SH A/B stalled ~20 s). Once per stem per boot. */
int sa2v_gfx_vs_fold_warm;
static void vfold_warm(const char *stem) {
    static char done[4][48]; static int ndone;
    for (int i = 0; i < ndone; i++) if (!strcmp(done[i], stem)) return;
    if (ndone < 4) snprintf(done[ndone++], sizeof done[0], "%s", stem);
    char path[200]; snprintf(path, sizeof path, "%s/%s.fold.warm", g.cfg.cache_dir, stem);
    char *txt = (char *)read_file(path, NULL);
    if (!txt) { lg("vs_fold_warm: no %s", path); return; }
    const SceUInt64 t0 = sceKernelGetProcessTimeWide();
    int n = 0, ok = 0;
    for (char *l = txt, *e; *l; l = e) {
        e = l + strcspn(l, "\r\n");
        const char c = *e; *e = 0;
        if (*l && *l != '#' && strlen(l) < 90) {
            g_vfold_warming = 1;
            SceGxmProgram *gp = get_gxp(l, l, 1, 0, 0);
            g_vfold_warming = 0;
            shk_take(); shark_down(); shk_give();   /* release the compiler after each program, as Present does every frame: back to back, libshacccg
                             * exhausted its 2 MB arena after ~15-22 compiles ("fatal internal error", 2026-12-04 warm runs) */
            n++; if (gp) { ok++; free(gp); }
        }
        if (c) e++;
        while (*e == '\r' || *e == '\n') e++;
    }
    free(txt);
    lg("vs_fold_warm: %s: %d of %d programs cached or compiled in %.1f s", stem, ok, n, (double)(sceKernelGetProcessTimeWide() - t0) / 1e6);
}
static struct { char stem[40]; VFold *v; } vf_cache[8]; static int nvf_cache;
static void vfold_load(Shd *s, const char *stem) {
    for (int i = 0; i < nvf_cache; i++) if (!strcmp(vf_cache[i].stem, stem)) { s->vf = vf_cache[i].v; return; }
    char path[200]; snprintf(path, sizeof path, "%s/%s.fold", g.cfg.cache_dir, stem);
    char *txt = (char *)read_file(path, NULL);
    if (!txt) return;
    VFold *v = calloc(1, sizeof *v);
    const int n = v ? sa2v_gxm_fold_parse(&v->f, txt) : -1;
    free(txt);
    if (n <= 0) { lg("vs_fold: %s unusable (%d rows)", path, n); free(v); return; }
    for (int i = 0; i < v->f.nl; i++) v->reg_mask[v->f.reg[i] >> 5] |= 1u << (v->f.reg[i] & 31u);
    s->vf = v;
    if (nvf_cache < 8) { snprintf(vf_cache[nvf_cache].stem, sizeof vf_cache[0].stem, "%.39s", stem); vf_cache[nvf_cache].v = v; nvf_cache++; }
    lg("vs_fold: %s: %d rows over %d lanes", path, n, v->f.nl);
    if (sa2v_gfx_vs_fold_warm) vfold_warm(stem);
}
/* the .fold row of the current vertex constants (-1: none, vs_fold off, or no .fold for this shader) */
static AI1 int vfold_row(Shd *s, const float (*regs)[4]) {
    VFold *v = s->vf;
    if (!v || !g_vs_fold) return -1;
    uint32_t key[SA2V_GXM_FOLD_LANES];
    sa2v_gxm_fold_key(&v->f, regs, key);
    if (v->last_valid && sa2v_w32_eq(key, v->last_key, (unsigned)v->f.nl)) return v->last_row;
    memcpy(v->last_key, key, (size_t)v->f.nl * 4); v->last_valid = 1;
    return v->last_row = sa2v_gxm_fold_match(&v->f, key);
}
static void vfold_wanted(VFold *v, const char *stem, uint32_t mask) {
    uint32_t k[SA2V_GXM_FOLD_LANES + 1];
    memcpy(k, v->last_key, (size_t)v->f.nl * 4); k[v->f.nl] = mask;
    for (int i = 0; i < v->nwanted; i++) if (!memcmp(v->wanted[i], k, (size_t)(v->f.nl + 1) * 4)) return;
    if (v->nwanted >= 32) return;
    memcpy(v->wanted[v->nwanted++], k, sizeof k);
    char line[400]; int n = snprintf(line, sizeof line, "%s %04x", stem, (unsigned)mask);
    for (int i = 0; i < v->f.nl && n < (int)sizeof line - 12; i++) n += snprintf(line + n, sizeof line - (size_t)n, " %08x", (unsigned)k[i]);
    line[n++] = '\n';
    wanted_append(5, line, (unsigned)n);
}
/* the folded program for row `row` and the pixel program `ps` (NULL = draw as before). `base` = the shader's base program, loaded. */
static Prog *prog_fold(Shd *s, int row, Prog *base, const Prog *ps) {
    VFold *v = s->vf;
    uint32_t keep;
    if (!sa2v_gxm_prune_mask(&base->core->map, &ps->core->map, &keep)) keep = base->core->map.out_mask;
    if (row < 0) { gvf.no_row++; vfold_wanted(v, base->name, keep); return NULL; }
    __typeof__(v->prog[0]) *pr = &v->prog[row];
    int i = 0;
    for (; i < pr->n && pr->m[i].mask != keep; i++) {}
    if (i == pr->n) {
        if (pr->n >= VF_MASKS) { gvf.no_prog++; return NULL; }
        pr->m[i].mask = keep; pr->m[i].p = NULL; pr->m[i].job = 0; pr->m[i].tried = 0; pr->n++;
    }
    __typeof__(pr->m[0]) *m = &pr->m[i];
    if (__builtin_expect(!m->tried || m->job != 0, 0)) {
        char nm[96];
        if (keep == base->core->map.out_mask) snprintf(nm, sizeof nm, "%.80s", v->f.row[row].name);
        else snprintf(nm, sizeof nm, "%.80s.o%04x", v->f.row[row].name, (unsigned)keep);
        if (!m->tried) {
            m->tried = 1;
            if (__atomic_load_n(&nclist, __ATOMIC_ACQUIRE) > 0 && !clist_has_gxp(nm) && !clist_has_ext(nm, ".cg")) {
                m->p = NULL; m->job = 0; gvf.unusable++; vfold_wanted(v, base->name, keep); return NULL;
            }
            if (!g.cfg.var_async || !(m->job = ld_submit_hi(0, nm, NULL, 1, 0, 0))) { m->p = prog_load(nm, 1); m->job = -1; }
        }
        if (m->job) {                                  /* var_async: the program used before (exact) until the loader is done */
            int pending = 0;
            if (m->job > 0) { m->p = ld_take(&m->job, &pending); if (pending) { gvf.no_prog++; return NULL; } }
            m->job = 0;
            if (m->p && m->p->core->map.nin != base->core->map.nin) { lg("vs_fold: %s has other vertex inputs than %s, not used", nm, base->name); m->p = NULL; }
            if (m->p) { gvf.loaded++; lg("vs_fold: folded vertex program %s loaded", nm); }
            else { gvf.unusable++; vfold_wanted(v, base->name, keep); }
        }
    }
    if (!m->p) { gvf.no_prog++; return NULL; }
    return m->p;
}

static char (*vf_done)[40]; static int nvf_done, cap_vf_done;
static void preload_vfold(Shd *s, int via, int *nq) {
    if (!s->vf || !s->base || !via) return;
    clist_load();
    for (int i = 0; i < nvf_done; i++) if (!strcmp(vf_done[i], s->base->name)) return;
    if (nvf_done == cap_vf_done) { int c = cap_vf_done ? cap_vf_done * 2 : 8; void *n = realloc(vf_done, (size_t)c * sizeof *vf_done); if (!n) return; vf_done = n; cap_vf_done = c; }
    snprintf(vf_done[nvf_done++], sizeof *vf_done, "%.39s", s->base->name);
    VFold *v = s->vf;
    const uint32_t out_mask = s->base->core->map.out_mask;
    for (int row = 0; row < v->f.nrow; row++) {
        const char *rn = v->f.row[row].name;
        const size_t ln = strlen(rn);
        __typeof__(v->prog[0]) *pr = &v->prog[row];
        for (int i = 0; i < nclist && pr->n < VF_MASKS; i++) {
            const char *c = clist[i];
            if (strncmp(c, rn, ln)) continue;
            uint32_t mask = 0;
            char full[96];
            if (c[ln] == '.' && strlen(c + ln) == 13 && !strcmp(c + ln + 9, ".gxp")) {
                mask = out_mask;
                snprintf(full, sizeof full, "%.80s", rn);
            } else if (!strncmp(c + ln, ".o", 2) && strlen(c + ln) == 19 && c[ln + 6] == '.' && !strcmp(c + ln + 15, ".gxp")) {
                char *e; const unsigned long m = strtoul(c + ln + 2, &e, 16);
                if (e != c + ln + 6) continue;
                mask = (uint32_t)m;
                snprintf(full, sizeof full, "%.80s.o%04x", rn, (unsigned)mask);
            } else continue;
            int dup = 0;
            for (int k = 0; k < pr->n; k++) if (pr->m[k].mask == mask) { dup = 1; break; }
            if (dup) continue;
            const int job = ld_submit_hi(0, full, NULL, 1, 0, 0);
            if (!job) continue;
            pr->m[pr->n].mask = mask; pr->m[pr->n].p = NULL; pr->m[pr->n].job = job; pr->m[pr->n].tried = 1; pr->n++;
            (*nq)++;
        }
    }
}
static void var_preload(Shd *s, const char *stem) {
    const uint32_t t0 = now32();
    int nk = 0, nl = 0, bad = 0, nat = 0, skipped = 0, nq = 0, npr = 0;
    const int via = g.cfg.var_async && (g.cfg.var_preload & 32);   /* 32: queue on the loader thread instead of reading now (boot stays short) */
    const int at = (g.cfg.var_preload & 4) && !s->is_vs;
    if (via) clist_load();
    g.preloading = 1;
    if (s->is_vs && s->vf && sa2v_gfx_vs_fold > 0) preload_vfold(s, via, &nq);
    if (g.cfg.var_preload & 2)
        for (int v = 0; v < s->nivar; v++) {
            if (s->ivar[v].tried) continue;
            if (via && !clist_has_gxp(s->ivar[v].name)) continue;   /* Wave 45: only preload cached GXPs, never compile at boot */
            s->ivar[v].tried = 1;
            if (via && (s->ivar[v].job = ld_submit_hi(0, s->ivar[v].name, NULL, 0, 0, 0))) { nq++; continue; }
            const int sk0 = skipped;
            s->ivar[v].p = preload_one(s->ivar[v].name, 0, &s->ivar[v].tried, &skipped);
            if (!s->ivar[v].p) { if (skipped == sk0) { bad++; lg("linked variant %s unusable: using the plain program", s->ivar[v].name); } continue; }
            nl++;
            lg("linked variant %s loaded (%d samplers live)", s->ivar[v].name, s->ivar[v].p->nlive);
            if (at && !is_linked_variant(s->ivar[v].p)) nat += preload_at(s->ivar[v].p, &skipped);
        }
    if (g.cfg.var_preload & 1)
        for (int v = 0; v < s->nvar; v++) {
            if (s->var[v].tried) continue;
            s->var[v].tried = 1;
            if (via && (s->var[v].job = ld_submit(0, s->var[v].name, NULL, s->is_vs, 0, 0))) { nq++; continue; }
            const int sk0 = skipped;
            s->var[v].p = preload_one(s->var[v].name, s->is_vs, &s->var[v].tried, &skipped);
            if (!s->var[v].p) { if (skipped == sk0) { bad++; lg("variant %s unusable: using the dynamic base program", s->var[v].name); } continue; }
            nk++;
            if (at) nat += preload_at(s->var[v].p, &skipped);
        }
    if ((g.cfg.var_preload & 8) && !s->is_vs) nat += preload_at(s->base, &skipped);
    if ((g.cfg.var_preload & 16) && s->is_vs && g.cfg.vs_prune) preload_pruned(s->base, via, &nq, &npr, &bad);
    g.preloading = 0;
    lg("variant preload %s: %d K + %d linked variants loaded, %d alpha-test siblings, %d pruned, %d queued on the loader, %d unusable, %d compiles skipped (boot total %d compiled, %d skipped), %.1f ms",
       stem, nk, nl, nat, npr, nq, bad, skipped, g.boot_compiles, g.boot_skipped, (now32() - t0) / 1000.0);
}

static void shd_create(Res *r, const sa2v_gfx_resource *d) {
    Shd *s = calloc(1, sizeof *s);
    if (!s) { setup_fail("shader object alloc", 0); return; }
    r->shd = s; s->is_vs = d->kind == SA2V_RES_VS;
    sa2v_gxm_sha12(d->code, d->code_bytes, s->hash);
    char stem[40];
    snprintf(stem, sizeof stem, "%s.%s", s->hash, s->is_vs ? "vs" : "ps");
    s->base = prog_load(stem, s->is_vs);
    if (!s->base) {
        g_stats.shaders_missing++;
        lg("shader %s: no usable cache entry. Dumping the tokens to %s/new/ for make_shader_cache.py", stem, g.cfg.cache_dir);
        char dir[160], path[220];
        snprintf(dir, sizeof dir, "%s/new", g.cfg.cache_dir);
        sceIoMkdir(dir, 0777);
        snprintf(path, sizeof path, "%s/%s.bin", dir, stem);
        write_file(path, d->code, d->code_bytes, 0);
        return;
    }
    /* variants */
    char path[200];
    snprintf(path, sizeof path, "%s/%s.var", g.cfg.cache_dir, stem);
    char *txt = (char *)read_file(path, NULL);
    int nsel = s->base->core->map.nsel;
    if (txt && nsel) {
        for (char *line = txt; *line && s->nvar < MAXVAR;) {
            char *eol = strchr(line, '\n'); if (eol) *eol = 0;
            char name[96]; int off = 0;
            if (sscanf(line, "%95s%n", name, &off) == 1) {
                uint32_t key[SA2V_GXM_MAXSEL]; int k = 0; char *q = line + off;
                for (; k < nsel; k++) { char *e; unsigned long v = strtoul(q, &e, 16); if (e == q) break; key[k] = (uint32_t)v; q = e; }
                if (k == nsel) { memcpy(s->var[s->nvar].key, key, sizeof key); snprintf(s->var[s->nvar].name, sizeof s->var[0].name, "%s", name); s->nvar++; }
            }
            if (!eol) break;
            line = eol + 1;
        }
    }
    free(txt);
    const int nj = s->base->core->map.nj, nkey = nsel + nj;
    if (g.cfg.ps_ivar && !s->is_vs && nj) {        /* <stem>.ivar: "<variant> <K bits...> <J bits...>" */
        snprintf(path, sizeof path, "%s/%s.ivar", g.cfg.cache_dir, stem);
        txt = (char *)read_file(path, NULL);
        for (char *line = txt; line && *line && s->nivar < MAXVAR;) {
            char *eol = strchr(line, '\n'); if (eol) *eol = 0;
            char name[96]; int off = 0;
            if (sscanf(line, "%95s%n", name, &off) == 1) {
                uint32_t key[SA2V_GXM_MAXSEL + SA2V_GXM_MAXJ]; int k = 0; char *q = line + off;
                for (; k < nkey; k++) { char *e; unsigned long v = strtoul(q, &e, 16); if (e == q) break; key[k] = (uint32_t)v; q = e; }
                if (k == nkey) { memcpy(s->ivar[s->nivar].key, key, sizeof key); snprintf(s->ivar[s->nivar].name, sizeof s->ivar[0].name, "%s", name); s->nivar++; }
            }
            if (!eol) break;
            line = eol + 1;
        }
        free(txt);
    }
    if (s->is_vs && sa2v_gfx_vs_fold >= 0) vfold_load(s, stem);   /* vs_fold key present in run.cfg (0 or 1): rows loaded, used while 1 */
    s->usable = 1;
    lg("shader %s ready (%d consts, %d selector lanes, %d variants, %d input selector lanes, %d linked variants)", stem, s->base->core->map.nconst, nsel, s->nvar, nj, s->nivar);
    if (g.cfg.var_preload && (s->nvar || s->nivar || s->vf || ((g.cfg.var_preload & 8) && !s->is_vs) || ((g.cfg.var_preload & 16) && s->is_vs && g.cfg.vs_prune))) var_preload(s, stem);
    /* Wave 38: always async-preload base pixel shader .at5_64 siblings at boot when var_async=1 so first alpha-tested
     * sight mid-stage (Dry Lagoon f=379/1147, Sand Ocean f=249) never pays 162-446 ms GXMIOR on the GXM submit thread! */
    if (g.cfg.var_async && !s->is_vs && s->base && s->base->state == 1) { int pend = 0; (void)prog_at_async(s->base, 5, 64, &pend); }
    /* Wave 46: async-preload the 19 hot vs_fold + 9 hot ps_ivar programs on sa2v_varld (prio 162, after VFS) without clist_load()
     * so Security Hall / Sand Ocean / Aquatic Mine start with 100% folded VS + linked PS on Frame 1 with 0 ms boot delay! */
    if (g.cfg.var_async && s->is_vs && s->vf && sa2v_gfx_vs_fold > 0 && s->base && !strcmp(stem, "5507882cdba5.vs")) {
        static int vf_hot_done;
        if (!vf_hot_done) {
            vf_hot_done = 1;
            static const struct { const char *r; uint32_t m; } vfh[] = {
                {"5507882cdba5.vs.f0", 0x0088u}, {"5507882cdba5.vs.f0", 0x0089u},
                {"5507882cdba5.vs.f0", 0x00f8u}, {"5507882cdba5.vs.f0", 0x0098u},
                {"5507882cdba5.vs.f0", 0x00f9u}, {"5507882cdba5.vs.f0", 0x0099u},
                {"5507882cdba5.vs.f0", 0x00b9u}, {"5507882cdba5.vs.f0", 0x00b8u},
                {"5507882cdba5.vs.f1", 0x0088u}, {"5507882cdba5.vs.f1", 0x0089u},
                {"5507882cdba5.vs.f1", 0x0098u}, {"5507882cdba5.vs.f1", 0x00f8u},
                {"5507882cdba5.vs.f2", 0x0088u}, {"5507882cdba5.vs.f2", 0x0089u},
                {"5507882cdba5.vs.f3", 0x0088u}, {"5507882cdba5.vs.f3", 0x0089u},
                {"5507882cdba5.vs.f6", 0x0088u}, {"5507882cdba5.vs.f6", 0x0089u},
                {"5507882cdba5.vs.f10", 0x0089u},
            };
            VFold *v = s->vf;
            const uint32_t out_mask = s->base->core->map.out_mask;
            int nq = 0;
            for (unsigned h = 0; h < (unsigned)(sizeof vfh / sizeof vfh[0]); h++) {
                int row = -1;
                for (int r = 0; r < v->f.nrow; r++) if (!strcmp(v->f.row[r].name, vfh[h].r)) { row = r; break; }
                if (row < 0) continue;
                __typeof__(v->prog[0]) *pr = &v->prog[row];
                int dup = 0;
                for (int k = 0; k < pr->n; k++) if (pr->m[k].mask == vfh[h].m) { dup = 1; break; }
                if (dup || pr->n >= VF_MASKS) continue;
                char nm[96];
                if (vfh[h].m == out_mask) snprintf(nm, sizeof nm, "%.80s", vfh[h].r);
                else snprintf(nm, sizeof nm, "%.80s.o%04x", vfh[h].r, (unsigned)vfh[h].m);
                const int jid = ld_submit_hi(0, nm, NULL, 1, 0, 0);
                if (jid) { pr->m[pr->n].mask = vfh[h].m; pr->m[pr->n].p = NULL; pr->m[pr->n].job = jid; pr->m[pr->n].tried = 1; pr->n++; nq++; }
            }
            lg("vs_fold: queued %d hot folded programs async on sa2v_varld", nq);
        }
    }
    if (g.cfg.var_async && !s->is_vs && s->nivar) {
        static const char *const ivh[] = {
            "98fa0c8c166e.ps.j0", "98fa0c8c166e.ps.j1", "98fa0c8c166e.ps.j6",
            "0a3d6906a759.ps.j2", "0a3d6906a759.ps.j3", "0a3d6906a759.ps.j22",
            "0a3d6906a759.ps.j23", "0a3d6906a759.ps.j24", "0a3d6906a759.ps.j25",
        };
        for (int vi = 0; vi < s->nivar; vi++) {
            if (s->ivar[vi].tried) continue;
            for (unsigned h = 0; h < (unsigned)(sizeof ivh / sizeof ivh[0]); h++) {
                if (!strcmp(s->ivar[vi].name, ivh[h])) {
                    const int jid = ld_submit_hi(0, s->ivar[vi].name, NULL, 0, 0, 0);
                    if (jid) { s->ivar[vi].tried = 1; s->ivar[vi].job = jid; }
                    break;
                }
            }
        }
    }
}

/* A tuple without a cache file: one line for make_shader_cache.py (kind 1 wanted_variants, 2 wanted_ivariants, 3 wanted_vskeep).
 * io_async: through the writer thread (a full ring drops the line and counts it), never a card write on the GXM thread. */
static void wanted_append(int kind, const char *line, unsigned n) {
    if (g.cfg.io_async) {
        const int q = lq_try(line, n, kind << 1);
        if (q) { if (q < 0) lq_dropped++; return; }
    }
    char path[200]; snprintf(path, sizeof path, "%s/%s", g.cfg.cache_dir, wanted_name[kind]);
    write_file(path, line, n, 1);
}

/* kvar_live (run.cfg kvar_live=0|1, default 1 = as before; live A/B key kvar_live; branch ps-cheap 2026-12-03): 0 = the K variants of
 * the .var files are ignored (every shader draws with its dynamic base program, exactly what a cache without .var rows does), 1 = normal.
 * Lets one boot compare a K-variant package (e.g. work/pscheap/kpack) against the base programs. Written by the game thread, latched by
 * the render thread at the next draw (a change drops every cached pipeline through res_epoch). */
int sa2v_gfx_kvar_live = 1;
static int g_kvar_live = 1;
static inline void kvar_latch(void) {
    int r = __atomic_load_n(&sa2v_gfx_kvar_live, __ATOMIC_ACQUIRE) ? 1 : 0;
    if (r != g_kvar_live) { g_kvar_live = r; g.res_epoch++; lg("kvar_live %d (pipeline cache dropped)", r); }
}
/* Which program of this shader fits the current constants? (draw-state specialisation) */
static Prog *shd_pick(Shd *s, const float (*regs)[4]) {
    Prog *base = s->base;
    int nsel = base->core->map.nsel;
    if (!nsel || !g_kvar_live || !s->nvar) return base;
    uint32_t key[SA2V_GXM_MAXSEL];
    for (int i = 0; i < nsel; i++) memcpy(&key[i], &regs[base->core->map.sel_reg[i]][base->core->map.sel_lane[i]], 4);
    if (s->last_valid && sa2v_w32_eq(key, s->last_key, (unsigned)nsel)) return s->last_prog;
    Prog *pick = base;
    int found = 0, pending = 0;
    for (int v = 0; v < s->nvar; v++) {
        if (memcmp(s->var[v].key, key, (size_t)nsel * 4)) continue;
        found = 1;
        if (!s->var[v].tried) {
            s->var[v].tried = 1;
            if (!g.cfg.var_async || !(s->var[v].job = ld_submit_urg(0, s->var[v].name, NULL, s->is_vs, 0, 0))) {
                s->var[v].p = prog_load(s->var[v].name, s->is_vs);
                if (!s->var[v].p) lg("variant %s unusable: using the dynamic base program", s->var[v].name);
            }
        }
        if (s->var[v].job) {                       /* var_async: the base program (exact) until the loader is done */
            s->var[v].p = ld_take(&s->var[v].job, &pending);
            if (!pending && !s->var[v].p) lg("variant %s unusable: using the dynamic base program", s->var[v].name);
            if (!pending && !s->is_vs) at_prefetch(s->var[v].p);
        }
        if (s->var[v].p) pick = s->var[v].p;
        break;
    }
    if (found) g_stats.variant_hits++;
    else {
        g_stats.variant_misses++;
        int seen = 0;
        for (int i = 0; i < s->nwanted; i++) if (!memcmp(s->wanted[i], key, (size_t)nsel * 4)) seen = 1;
        if (!seen && s->nwanted < 64) {
            memcpy(s->wanted[s->nwanted++], key, sizeof key);
            char line[300]; int n = snprintf(line, sizeof line, "%s.%s", s->hash, s->is_vs ? "vs" : "ps");
            for (int i = 0; i < nsel && n < (int)sizeof line - 12; i++) n += snprintf(line + n, sizeof line - (size_t)n, " %08x", (unsigned)key[i]);
            line[n++] = '\n';
            wanted_append(1, line, (unsigned)n);
        }
    }
    s->last_valid = !pending; memcpy(s->last_key, key, (size_t)nsel * 4); s->last_prog = pick;   /* pending: look again next time */
    return pick;
}

/* ps_ivar: the pixel program for the current constants of both stages. J lanes are pixel inputs that the vertex program sets to
 * a vertex constant (map O lines); a linked variant <hash>.ps.jN has them (and the K lanes) folded, with the texture fetches and
 * inputs they disable removed. Falls back to shd_pick (K variants / base) when no J lane is a draw constant or no variant exists. */
/* ps_ivar_live (run.cfg ps_ivar_live=0|1, live A/B key; wj-gpu 2026-10-30): with ps_ivar=1, 0 = behave as if no linked variant
 * existed (every pick falls back to shd_pick = the plain program, exactly what a cache without the row does), 1 = normal. Written by
 * the game thread (sa2v_gxm_set_ivar_live), latched by the render thread at the next draw (ivar_latch: drops every cached pipeline
 * and packet slot through res_epoch so no program picked under the other value survives). Lets one boot compare a cache row set. */
static volatile int g_ivar_live_req = 1;
static int g_ivar_live = 1;
void sa2v_gxm_set_ivar_live(int on) { __atomic_store_n(&g_ivar_live_req, on ? 1 : 0, __ATOMIC_RELEASE); }
static inline void ivar_latch(void) {
    int r = __atomic_load_n(&g_ivar_live_req, __ATOMIC_ACQUIRE);
    if (r != g_ivar_live) { g_ivar_live = r; g.res_epoch++; lg("ps_ivar_live %d (pipeline cache dropped)", r); }
}
static Prog *shd_pick_linked(Shd *ps, const float (*psf)[4], Shd *vs, const float (*vsf)[4]) {
    if (!g.cfg.ps_ivar || !g_ivar_live || !ps->base->core->map.nj || !vs) return shd_pick(ps, psf);
    uint32_t key[SA2V_GXM_MAXSEL + SA2V_GXM_MAXJ];
    int n = sa2v_gxm_ivar_key(&ps->base->core->map, psf, &vs->base->core->map, vsf, key);
    if (n < 0) return shd_pick(ps, psf);
    if (ps->ilast_valid && ps->ilast_n == n && sa2v_w32_eq(key, ps->ilast_key, (unsigned)n)) return ps->ilast_prog ? ps->ilast_prog : shd_pick(ps, psf);
    Prog *pick = NULL;
    int found = 0, pending = 0;
    for (int v = 0; v < ps->nivar; v++) {
        if (memcmp(ps->ivar[v].key, key, (size_t)n * 4)) continue;
        found = 1;
        int now_loaded = 0;
        if (!ps->ivar[v].tried) {
            ps->ivar[v].tried = 1;
            if (!g.cfg.var_async || !(ps->ivar[v].job = ld_submit_hi(0, ps->ivar[v].name, NULL, 0, 0, 0))) { ps->ivar[v].p = prog_load(ps->ivar[v].name, 0); now_loaded = 1; }
        }
        if (ps->ivar[v].job) { ps->ivar[v].p = ld_take(&ps->ivar[v].job, &pending); now_loaded = !pending; if (now_loaded) at_prefetch(ps->ivar[v].p); }   /* var_async: plain program until ready */
        if (now_loaded) {
            if (!ps->ivar[v].p) lg("linked variant %s unusable: using the plain program", ps->ivar[v].name);
            else lg("linked variant %s loaded (%d samplers live)", ps->ivar[v].name, ps->ivar[v].p->nlive);
        }
        pick = ps->ivar[v].p;
        break;
    }
    if (pending) {                                 /* not cached and not a miss: the plain program (exact) for now */
        ps->ilast_valid = 0;
        return shd_pick(ps, psf);
    }
    if (found && pick) g_stats.ivar_hits++;
    else {
        g_stats.ivar_misses++;
        int seen = !found ? 0 : 1;
        for (int i = 0; i < ps->niwanted && !seen; i++) if (!memcmp(ps->iwanted[i], key, (size_t)n * 4)) seen = 1;
        if (!seen && ps->niwanted < 32) {
            memcpy(ps->iwanted[ps->niwanted++], key, (size_t)n * 4);
            char line[300]; int m = snprintf(line, sizeof line, "%s.ps", ps->hash);
            for (int i = 0; i < n && m < (int)sizeof line - 12; i++) m += snprintf(line + m, sizeof line - (size_t)m, " %08x", (unsigned)key[i]);
            line[m++] = '\n';
            wanted_append(2, line, (unsigned)m);
        }
    }
    ps->ilast_valid = 1; ps->ilast_n = n; memcpy(ps->ilast_key, key, (size_t)n * 4); ps->ilast_prog = pick;
    return pick ? pick : shd_pick(ps, psf);
}

/* vs_prune: the vertex program without the outputs `ps` never reads (<name>.o<mask>, generated by make_shader_cache.py
 * --wanted-vskeep from wanted_vskeep.txt). Same code for the kept outputs, so exact; fewer varyings per vertex to write. */
static AI1 Prog *prog_pruned(Prog *vp, const Prog *ps) {
    uint32_t keep;
    if (!g.cfg.vs_prune || !sa2v_gxm_prune_mask(&vp->core->map, &ps->core->map, &keep)) return vp;
    char nm[96];
    for (int i = 0; i < vp->npr; i++)
        if (vp->pr[i].mask == keep) {
            if (vp->pr[i].job) {                   /* var_async: the unpruned program (exact) until the loader is done */
                int pending = 0;
                Prog *p = ld_take(&vp->pr[i].job, &pending);
                if (pending) { g_stats.prune_misses++; return vp; }
                snprintf(nm, sizeof nm, "%.80s.o%04x", vp->name, (unsigned)keep);
                if (p && (p->core->map.nconst != vp->core->map.nconst || p->core->map.nrange != vp->core->map.nrange || p->core->map.nin != vp->core->map.nin)) {
                    lg("pruned program %s: register map differs from %s, not used", nm, vp->name); p = NULL;
                }
                vp->pr[i].p = p;
                if (p) lg("pruned vertex program %s loaded", nm);
                else { char line[140]; int m = snprintf(line, sizeof line, "%s %04x\n", vp->name, (unsigned)keep); wanted_append(3, line, (unsigned)m); }
            }
            if (vp->pr[i].p) {
                g_stats.prune_hits++;
                Prog *p = vp->pr[i].p;
                if (i) { const __typeof__(vp->pr[0]) t = vp->pr[0]; vp->pr[0] = vp->pr[i]; vp->pr[i] = t; }   /* move to front: up to MAX_PR entries are scanned per draw */
                return p;
            }
            g_stats.prune_misses++; return vp;
        }
    if (vp->npr >= MAX_PR) { g_stats.prune_misses++; return vp; }
    snprintf(nm, sizeof nm, "%.80s.o%04x", vp->name, (unsigned)keep);
    if (__atomic_load_n(&nclist, __ATOMIC_ACQUIRE) > 0 && !clist_has_gxp(nm) && !clist_has_ext(nm, ".cg")) {
        vp->pr[vp->npr].mask = keep; vp->pr[vp->npr].p = NULL; vp->pr[vp->npr].job = 0; vp->npr++;
        g_stats.prune_misses++; return vp;
    }
    if (g.cfg.var_async) {
        const int job = ld_submit_hi(0, nm, NULL, 1, 0, 0);
        if (job) { vp->pr[vp->npr].mask = keep; vp->pr[vp->npr].p = NULL; vp->pr[vp->npr].job = job; vp->npr++; g_stats.prune_misses++; return vp; }
    }
    Prog *p = prog_load(nm, 1);
    if (p && (p->core->map.nconst != vp->core->map.nconst || p->core->map.nrange != vp->core->map.nrange || p->core->map.nin != vp->core->map.nin)) {
        lg("pruned program %s: register map differs from %s, not used", nm, vp->name); p = NULL;
    }
    vp->pr[vp->npr].mask = keep; vp->pr[vp->npr].p = p; vp->pr[vp->npr].job = 0; vp->npr++;
    if (p) { g_stats.prune_hits++; lg("pruned vertex program %s loaded", nm); return p; }
    g_stats.prune_misses++;
    char line[140]; int m = snprintf(line, sizeof line, "%s %04x\n", vp->name, (unsigned)keep);
    wanted_append(3, line, (unsigned)m);
    return vp;
}

/* diag_frag: one constant-grey fragment program (no inputs, samplers or constants) for every game draw */
static Prog *internal_prog(const char *name, const char *src, int is_vs, const char *uname, const char *attr);
static AI1 Prog *diag_fs(void) {
    if (!g.diag_fs_tried) {
        g.diag_fs_tried = 1;
        g.diag_fs = internal_prog("sa2v_diag_grey.ps", "float4 main() : COLOR { return float4(0.5, 0.5, 0.5, 1.0); }\n", 0, NULL, NULL);
        lg("diag_frag: constant fragment program %s", g.diag_fs ? "ready" : "UNUSABLE (diagnostic off)");
    }
    return g.diag_fs;
}

/* ---------------------------------------------------------------------------------------- vertex / fragment programs */
static AI1 int attr_format(int t, int *comps) {
    switch (t) {
    case 0: *comps = 1; return SCE_GXM_ATTRIBUTE_FORMAT_F32;
    case 1: *comps = 2; return SCE_GXM_ATTRIBUTE_FORMAT_F32;
    case 2: *comps = 3; return SCE_GXM_ATTRIBUTE_FORMAT_F32;
    case 3: *comps = 4; return SCE_GXM_ATTRIBUTE_FORMAT_F32;
    case 4: *comps = 4; return SCE_GXM_ATTRIBUTE_FORMAT_U8N;      /* D3DCOLOR (B,G,R,A bytes); the generated VS swizzles .zyxw */
    case 5: *comps = 4; return SCE_GXM_ATTRIBUTE_FORMAT_U8;
    case 6: *comps = 2; return SCE_GXM_ATTRIBUTE_FORMAT_S16;
    case 7: *comps = 4; return SCE_GXM_ATTRIBUTE_FORMAT_S16;
    case 8: *comps = 4; return SCE_GXM_ATTRIBUTE_FORMAT_U8N;
    case 9: *comps = 2; return SCE_GXM_ATTRIBUTE_FORMAT_S16N;
    case 10: *comps = 4; return SCE_GXM_ATTRIBUTE_FORMAT_S16N;
    }
    return -1;
}

static AI1 VProg *get_vprog(Prog *vs, const sa2v_gxm_layout *l, uint32_t lay_key, uint32_t stride, int *err) {
    *err = 0;
    for (int i = 0; i < g.nvprog; i++)
        if (g.vprogs[i].vs == vs && g.vprogs[i].lay_key == lay_key && g.vprogs[i].stride == stride && !g.vprogs[i].dead) return &g.vprogs[i];
    if (g.nvprog >= MAX_VPROG) { *err = 1; refuse(R_VPROG, "vertex program table full (%d)", MAX_VPROG); return NULL; }
    if (l->n < 0 || stride < (uint32_t)l->end || stride > 255 || (stride & 3)) {
        *err = 1; refuse(R_LAYOUT, "layout invalid for %s: %s, end %d stride %u", vs->name, l->n < 0 ? l->why : "ok", l->end, stride); return NULL;
    }
    Core *c = vs->core;
    SceGxmVertexAttribute at[SA2V_GXM_MAXIN];
    int uses_default = 0, ninst = 0;
    for (int k = 0; k < c->map.nin; k++) if (c->map.in[k].usage >= 100) ninst++;   /* rv2i: per-instance attributes, stream 1 */
    const unsigned short zsi = ninst ? 2 : 1;
    for (int k = 0, ik = 0; k < c->map.nin; k++) {
        if (c->map.in[k].usage >= 100) {
            at[k].streamIndex = 1; at[k].offset = (unsigned short)(16 * ik++); at[k].format = SCE_GXM_ATTRIBUTE_FORMAT_F32; at[k].componentCount = 4;
            at[k].regIndex = (unsigned short)sceGxmProgramParameterGetResourceIndex(vs->inp[k]);
            continue;
        }
        int found = -1;
        for (int e = 0; e < l->n; e++) if (l->el[e].usage == c->map.in[k].usage && l->el[e].index == c->map.in[k].index) found = e;
        unsigned reg = sceGxmProgramParameterGetResourceIndex(vs->inp[k]);
        if (found >= 0) {
            int is_col = c->map.in[k].usage == 10, t = l->el[found].type;
            if ((is_col && t != 4) || (!is_col && t == 4)) { *err = 1; refuse(R_LAYOUT, "%s input %s: element type %d does not fit its usage", vs->name, c->map.in[k].name, t); return NULL; }
            int comps, fmt = attr_format(t, &comps);
            if (fmt < 0) { *err = 1; refuse(R_LAYOUT, "element type %d", t); return NULL; }
            at[k].streamIndex = 0; at[k].offset = (unsigned short)l->el[found].off; at[k].format = (unsigned char)fmt;
            at[k].componentCount = (unsigned char)comps; at[k].regIndex = (unsigned short)reg;
        } else {                                  /* D3D reads (0,0,0,1) for a missing element: a second stream of such vectors */
            at[k].streamIndex = zsi; at[k].offset = 0; at[k].format = SCE_GXM_ATTRIBUTE_FORMAT_F32; at[k].componentCount = 4; at[k].regIndex = (unsigned short)reg;
            uses_default = 1;
        }
    }
    SceGxmVertexStream st[3] = {{(unsigned short)stride, SCE_GXM_INDEX_SOURCE_INDEX_16BIT}, {16, SCE_GXM_INDEX_SOURCE_INDEX_16BIT}, {16, SCE_GXM_INDEX_SOURCE_INDEX_16BIT}};
    if (ninst) { st[1].stride = (unsigned short)(16 * ninst); st[1].indexSource = SCE_GXM_INDEX_SOURCE_INSTANCE_16BIT; }
    VProg *v = &g.vprogs[g.nvprog];
    memset(v, 0, sizeof *v);
    v->vs = vs; v->lay_key = lay_key; v->stride = stride; v->nstreams = 1 + (ninst ? 1 : 0) + uses_default; v->zs = uses_default ? zsi : 0;
    int r = sceGxmShaderPatcherCreateVertexProgram(g.patcher, vs->pid, at, (unsigned)c->map.nin, st, (unsigned)v->nstreams, &v->prog);
    if (r < 0) { *err = 1; gxm_fail("sceGxmShaderPatcherCreateVertexProgram", r, __LINE__); refuse(R_VPROG, "%s", vs->name); return NULL; }
    g.nvprog++; g_stats.vprogs++;
    lg("vprog %s layout 0x%x stride %u: %d attributes, %d stream(s)", vs->name, lay_key, stride, c->map.nin, v->nstreams);
    return v;
}

static int blend_factor(uint32_t d3d) {
    static const int m[] = {0, SCE_GXM_BLEND_FACTOR_ZERO, SCE_GXM_BLEND_FACTOR_ONE, SCE_GXM_BLEND_FACTOR_SRC_COLOR,
        SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_COLOR, SCE_GXM_BLEND_FACTOR_SRC_ALPHA, SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
        SCE_GXM_BLEND_FACTOR_DST_ALPHA, SCE_GXM_BLEND_FACTOR_ONE_MINUS_DST_ALPHA, SCE_GXM_BLEND_FACTOR_DST_COLOR,
        SCE_GXM_BLEND_FACTOR_ONE_MINUS_DST_COLOR, SCE_GXM_BLEND_FACTOR_SRC_ALPHA_SATURATE};
    return d3d >= 1 && d3d <= 11 ? m[d3d] : -1;
}
/* bb_alpha (GPU study P3): on the back buffer, colour mask R|G|B -> R|G|B|A (the back buffer's alpha is never observed, see the
 * config). Destination-alpha blend factors (DESTALPHA 7, INVDESTALPHA 8, SRCALPHASAT 11) read it: then the mask stays the game's. */
static AI1 uint32_t bb_alpha_key(uint32_t bkey, const uint32_t *rs, const Tgt *t) {
    if (!g.cfg.bb_alpha || g.bb_alpha_off || t->is_rt) return bkey;
    if (rs[RS_ALPHABLEND]) {
        const uint32_t sb = rs[RS_SRCBLEND], db = rs[RS_DESTBLEND];
        if (sb == 7 || sb == 8 || sb == 11 || db == 7 || db == 8 || db == 11) {
            g.bb_alpha_off = 1; g.res_epoch++;         /* drops cached pipelines (and packet slots) built with the widened mask */
            lg("bb_alpha off: frame %u, a back-buffer draw blends with destination alpha (src %u dst %u); colour masks are the game's from now on", g.frame, sb, db);
            return bkey;
        }
    }
    return ((bkey >> 11) & 15u) == 7u ? bkey | (8u << 11) : bkey;
}

/* key: bit0 blend, bits 1..5 src, 6..10 dst, 11..14 colour mask */
static AI1 FProg *get_fprog(Prog *vs, Prog *ps, uint32_t key) {
    for (int i = 0; i < g.nfprog; i++) if (g.fprogs[i].vs == vs && g.fprogs[i].ps == ps && g.fprogs[i].key == key) return &g.fprogs[i];
    if (g.nfprog >= MAX_FPROG) { refuse(R_FPROG, "fragment program table full"); return NULL; }
    int bl = key & 1, src = (key >> 1) & 31, dst = (key >> 6) & 31, mask = (key >> 11) & 15;
    SceGxmBlendInfo bi;
    memset(&bi, 0, sizeof bi);
    bi.colorMask = (unsigned char)(((mask & 1) ? SCE_GXM_COLOR_MASK_R : 0) | ((mask & 2) ? SCE_GXM_COLOR_MASK_G : 0) |
                                   ((mask & 4) ? SCE_GXM_COLOR_MASK_B : 0) | ((mask & 8) ? SCE_GXM_COLOR_MASK_A : 0));
    if (bl) {
        int fs = blend_factor((uint32_t)src), fd = blend_factor((uint32_t)dst);
        if (fs < 0 || fd < 0) { refuse(R_FPROG, "blend factors %d/%d", src, dst); return NULL; }
        bi.colorFunc = SCE_GXM_BLEND_FUNC_ADD; bi.alphaFunc = SCE_GXM_BLEND_FUNC_ADD;
        bi.colorSrc = (unsigned char)fs; bi.colorDst = (unsigned char)fd; bi.alphaSrc = (unsigned char)fs; bi.alphaDst = (unsigned char)fd;
    } else { bi.colorFunc = SCE_GXM_BLEND_FUNC_NONE; bi.alphaFunc = SCE_GXM_BLEND_FUNC_NONE; }
    int need_bi = bl || mask != 15;
    FProg *f = &g.fprogs[g.nfprog];
    f->vs = vs; f->ps = ps; f->key = key; f->prog = NULL;
    int r = sceGxmShaderPatcherCreateFragmentProgram(g.patcher, ps->pid, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, SCE_GXM_MULTISAMPLE_NONE,
                                                     need_bi ? &bi : NULL, vs->gxp, &f->prog);
    if (r < 0) { gxm_fail("sceGxmShaderPatcherCreateFragmentProgram", r, __LINE__); refuse(R_FPROG, "%s + %s", vs->name, ps->name); return NULL; }
    g.nfprog++; g_stats.fprogs++;
    lg("fprog %s + %s: blend %s %d/%d mask %d", vs->name, ps->name, bl ? "on" : "off", src, dst, mask);
    return f;
}

/* ---------------------------------------------------------------------------------------- textures */
static int is_pow2(uint32_t v) { return v && !(v & (v - 1)); }
static uint32_t dxt_chain_bytes(uint32_t w, uint32_t h, uint32_t n, uint32_t bs) {
    uint32_t sum = 0;
    for (uint32_t l = 0; l < n; l++) { uint32_t lw = w >> l ? w >> l : 1, lh = h >> l ? h >> l : 1; sum += ((lw + 3) / 4) * ((lh + 3) / 4) * bs; }
    return sum;
}
static uint32_t dxt_level_offset(uint32_t w, uint32_t h, uint32_t level, uint32_t bs) { return dxt_chain_bytes(w, h, level, bs); }

static void tex_release_mem(Res *r) {
    if (r->mem && !r->is_rt && r->own_uid > 0) {
        if (g.ndefer >= MAX_DEFER) {
            if (g.ready) { scene_end(); gpu_finish(); }
            release_deferred(1);
        }
        if (g.ndefer < MAX_DEFER) { g.defer[g.ndefer].p = r->mem; g.defer[g.ndefer].bytes = r->mem_bytes; g.defer[g.ndefer].stamp = g.frame; g.defer[g.ndefer].uid = r->own_uid; g.ndefer++; }
        else { mst.own_leaked++; lg("deferred-free list full: own block leaked"); }
    } else if (r->mem && !r->is_rt) pool_free_deferred(r->mem, r->mem_bytes);
    r->mem = NULL; r->mem_bytes = 0; r->own_uid = 0;
}

/* ---- render-target textures: slots are recycled. The game releases and re-creates its 512x512 render targets (16 at a
 * time in menus, then the stage's shadow maps); slots were never freed before, so the 17th creation failed and every draw
 * sampling the stage's shadow maps (s5/s6) was refused: the missing road and building surfaces in City Escape. */
static void scene_end(void);
/* CPU waits for the GPU: the profiler sees phase 0xFD0014 while it waits */
extern volatile uint32_t sa2v_cur_fn;
/* profiler phases go to sa2v_cur_fn (the main thread's marker) unless sa2v_gxm_phase_sink moved them (GXM submission thread:
 * the backend runs on the worker, whose marker is sa2v_gfx_thread_fn) */
static volatile uint32_t *g_phase = &sa2v_cur_fn;
void sa2v_gxm_phase_sink(volatile uint32_t *p) { g_phase = p ? p : &sa2v_cur_fn; }
void sa2v_gxm_cb_snapshot(uint32_t out[4]) { out[0] = cb_n; out[1] = cb_gpu_us; out[2] = cb_vbl_us; out[3] = cb_lat_us; }
#define sa2v_cur_fn (*g_phase)
static void gpu_finish(void) {
    uint32_t save = sa2v_cur_fn;
    sa2v_cur_fn = 0xFD0014u;
    uint32_t t0 = now32();
    sceGxmFinish(g.ctx);
    gw.finish_us += now32() - t0; gw.finish_n++;
    g_stats.finishes++;
    sa2v_cur_fn = save;
}
static int rt_reusable(const RtObj *o) {          /* the GPU has finished every frame that used the slot */
    uint32_t delay = g.cfg.finish_each_frame ? 0u : 3u;
    return !o->last_use || g.frame >= o->last_use + delay;
}
static void rt_gpu_idle(void) {                    /* end the open scene and wait: every free slot becomes reusable */
    scene_end();
    gpu_finish();
    for (int i = 0; i < g.nrt; i++) if (!g.rts[i].live) g.rts[i].last_use = 0;
}
/* Depth/stencil memory shared by every render target of one size: the GPU processes the fragment work of scenes in
 * submission order (one at a time), and a render target's depth is neither loaded nor kept between scenes. */
static void *rt_depth(uint32_t w, uint32_t h) {
    for (int i = 0; i < g.nrtdepth; i++) if (g.rtdepth[i].w == w && g.rtdepth[i].h == h) return g.rtdepth[i].mem;
    if (g.nrtdepth >= MAX_RTDEPTH) { setup_fail("too many render-target sizes (depth buffers)", g.nrtdepth); return NULL; }
    unsigned dw = ALIGN(w, SCE_GXM_TILE_SIZEX), dh = ALIGN(h, SCE_GXM_TILE_SIZEY);
    SceUID uid;
    void *m = gpu_alloc_uid(SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, 4u * dw * dh, SCE_GXM_MEMORY_ATTRIB_RW, &uid);
    if (!m) return NULL;
    g.rtdepth[g.nrtdepth].w = w; g.rtdepth[g.nrtdepth].h = h; g.rtdepth[g.nrtdepth].mem = m; g.rtdepth[g.nrtdepth].uid = uid; g.nrtdepth++;
    return m;
}
static void rt_destroy_slot(RtObj *o) {            /* caller made sure the GPU is idle (rt_gpu_idle) */
    if (o->sync) { int x = sceGxmSyncObjectDestroy(o->sync); if (x < 0) gxm_fail("sceGxmSyncObjectDestroy (texture)", x, __LINE__); }
    if (o->rt) { int x = sceGxmDestroyRenderTarget(o->rt); if (x < 0) gxm_fail("sceGxmDestroyRenderTarget (texture)", x, __LINE__); }
    gpu_free(o->cmem, o->cuid);
    o->sync = NULL; o->rt = NULL; o->cmem = NULL; o->cuid = -1; o->w = o->h = 0; o->live = 0; o->last_use = 0;
    g_stats.rt_freed++;
}
/* Shadow-mask cost switches (config mask_res / mask_fmt8, 2026-10-27): SA2's projected-shadow masks are the game's 512x512
 * render-target textures (PS 0750 writes 1.0 into them; the stage receivers sample .x through normalised projective coordinates,
 * VERIFIED in the .cg of 98fa/0a3d/c941/ce8a). The GXM surface may therefore be smaller (mask_res, a multiple of 32) and single
 * channel (mask_fmt8: U8_R sampled as U8_R111) while the game keeps its 512x512 view: the D3D texture size stays 512 (viewport
 * and scissor reset by the front end, clear rects) and the target's sx/sy scale maps them onto the GXM surface. */
__attribute__((weak)) volatile int sa2v_gxm_chao_full_mask = 0;   /* 1 in Chao World (level 90): keep stock 512x512 Chao shadow mask (Jast 2026-12-22 item 13) */
static void rt_dims(const Res *r, uint32_t *w, uint32_t *h, int *fmt8) {
    *w = r->w; *h = r->h; *fmt8 = 0;
    if (r->w != 512 || r->h != 512) return;
    if (g.cfg.mask_res >= 32 && g.cfg.mask_res < 512 && !sa2v_gxm_chao_full_mask) { *w = *h = g.cfg.mask_res & ~31u; }
    *fmt8 = g.cfg.mask_fmt8 != 0;
}
/* Build the GXM objects of slot o for a w x h target; -1 (logged) leaves the slot empty. */
static int rt_build(RtObj *o, uint32_t w, uint32_t h, int fmt8) {
    memset(o, 0, sizeof *o);
    o->cuid = -1;
    void *dmem = rt_depth(w, h);
    if (!dmem) return -1;
    o->cmem = gpu_alloc_uid(SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, (fmt8 ? 1u : 4u) * w * h, SCE_GXM_MEMORY_ATTRIB_RW, &o->cuid);
    if (!o->cmem) { o->cuid = -1; return -1; }
    o->w = w; o->h = h; o->fmt8 = fmt8;
    unsigned dw = ALIGN(w, SCE_GXM_TILE_SIZEX);
    SceGxmRenderTargetParams rp;
    memset(&rp, 0, sizeof rp);
    rp.width = (unsigned short)w; rp.height = (unsigned short)h; rp.scenesPerFrame = (unsigned short)(g.cfg.rt_scenes_per_frame ? g.cfg.rt_scenes_per_frame : 1u);
    rp.multisampleMode = SCE_GXM_MULTISAMPLE_NONE; rp.driverMemBlock = -1;
    int x;
    if ((x = sceGxmCreateRenderTarget(&rp, &o->rt)) < 0) { o->rt = NULL; setup_fail("sceGxmCreateRenderTarget (texture)", x); rt_destroy_slot(o); return -1; }
    /* config rt_tiled: GXM tiles are 32x32 pixels, so only targets whose sides are multiples of 32 */
    o->tiled = g.cfg.rt_tiled && !(w & 31u) && !(h & 31u);
    if ((x = sceGxmColorSurfaceInit(&o->surf, fmt8 ? SCE_GXM_COLOR_FORMAT_U8_R : SCE_GXM_COLOR_FORMAT_A8B8G8R8, o->tiled ? SCE_GXM_COLOR_SURFACE_TILED : SCE_GXM_COLOR_SURFACE_LINEAR, SCE_GXM_COLOR_SURFACE_SCALE_NONE,
                                    SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, w, h, w, o->cmem)) < 0) { setup_fail("sceGxmColorSurfaceInit (texture)", x); rt_destroy_slot(o); return -1; }
    if ((x = sceGxmDepthStencilSurfaceInit(&o->ds, SCE_GXM_DEPTH_STENCIL_FORMAT_S8D24, SCE_GXM_DEPTH_STENCIL_SURFACE_TILED, dw, dmem, NULL)) < 0) {
        setup_fail("sceGxmDepthStencilSurfaceInit (texture)", x); rt_destroy_slot(o); return -1; }
    sceGxmDepthStencilSurfaceSetBackgroundDepth(&o->ds, 1.0f);
    sceGxmDepthStencilSurfaceSetForceLoadMode(&o->ds, SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_DISABLED);
    sceGxmDepthStencilSurfaceSetForceStoreMode(&o->ds, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_DISABLED);
    if ((x = sceGxmSyncObjectCreate(&o->sync)) < 0) { o->sync = NULL; setup_fail("sceGxmSyncObjectCreate (texture)", x); rt_destroy_slot(o); return -1; }
    g_stats.rt_created++;
    return 0;
}   /* config rt_prebuild=N (ce60 12-09): at the first 512x512 (shadow mask) target, build free slots up to N at once (stage load), so play never allocates a slot memblock (~4 ms each) nor waits for the GPU on a slot still in flight */ static void rt_prebuild_slots(uint32_t gw, uint32_t gh, int fmt8) { g.rt_prebuilt = 1; int n = g.cfg.rt_prebuild > MAX_MAXRT - 4 ? MAX_MAXRT - 4 : g.cfg.rt_prebuild; while (g.nrt < n && rt_build(&g.rts[g.nrt], gw, gh, fmt8) == 0) g.nrt++; lg("rt_prebuild %d: %d render-target slots of %ux%u", g.cfg.rt_prebuild, g.nrt, gw, gh); }
static int rt_create(Res *r, uint32_t id) {
    int idx = -1, pend = -1, other = -1, how = 0;
    uint32_t gw, gh; int fmt8;                                                      /* the GXM surface (rt_dims: may be smaller / 8-bit) */
    rt_dims(r, &gw, &gh, &fmt8); if (g.cfg.rt_prebuild > 0 && !g.rt_prebuilt && r->w == 512u && r->h == 512u && !sa2v_gxm_chao_full_mask) rt_prebuild_slots(gw, gh, fmt8);
    uint32_t best_use = 0xFFFFFFFFu;
    for (int i = 0; i < g.nrt; i++) {
        RtObj *o = &g.rts[i];
        if (o->live) continue;
        if (o->w == gw && o->h == gh && o->fmt8 == fmt8 && o->rt) {
            if (rt_reusable(o)) {
                if (idx < 0 || o->last_use < best_use) { idx = i; best_use = o->last_use; }
            } else if (pend < 0) pend = i;
        } else if (other < 0) other = i;
    }
    if (idx >= 0) how = 1;
    else {
        if (g.nrt < MAX_MAXRT) {
            idx = g.nrt;
            if (rt_build(&g.rts[idx], gw, gh, fmt8) == 0) { g.nrt++; how = 2; }
            else idx = -1;
        }
        if (idx < 0 && pend >= 0) { rt_gpu_idle(); idx = pend; how = 1; }          /* only wait on in-flight slot if table/memory is full */
        if (idx < 0 && other >= 0) {                                                /* table or memory full: replace a free slot of another size */
            rt_gpu_idle();
            for (int i = 0; i < g.nrt && idx < 0; i++) {
                RtObj *o = &g.rts[i];
                if (o->live) continue;
                if (o->rt) rt_destroy_slot(o);
                if (rt_build(o, gw, gh, fmt8) == 0) { idx = i; how = 3; }
            }
        }
        if (idx < 0) {
            int live = 0; for (int i = 0; i < g.nrt; i++) live += g.rts[i].live;
            setup_fail(g.nrt >= MAX_MAXRT ? "too many render-target textures" : "render-target texture memory", live);
            return -1;
        }
    }
    RtObj *o = &g.rts[idx];
    int x;
    /* sampled as a linear A8B8G8R8 texture (MIRROR/BORDER are rejected on linear textures: sampler setup falls back to CLAMP),
     * or as a tiled one when the slot's surface is tiled (config rt_tiled; the CLAMP fallback is kept). The texture view has
     * the GXM surface's size and format (mask_res / mask_fmt8: U8_R111 = .x is the stored byte, as every receiver reads it). */
    SceGxmTextureFormat tf = o->fmt8 ? SCE_GXM_TEXTURE_FORMAT_U8_RRRR : SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR;
    if (o->tiled) {
        if ((x = sceGxmTextureInitTiled(&r->tex, o->cmem, tf, o->w, o->h, 0)) < 0) { setup_fail("sceGxmTextureInitTiled (render target)", x); return -1; }
    } else if ((x = sceGxmTextureInitLinear(&r->tex, o->cmem, tf, o->w, o->h, 0)) < 0) { setup_fail("sceGxmTextureInitLinear (render target)", x); return -1; }
    o->idx = idx; o->tex_res = id; o->live = 1; o->last_use = 0; o->border0 = 0;
    r->mem = o->cmem; r->rtidx = idx; r->is_rt = 1;
    if (how == 1) g_stats.rt_reused++;
    {   /* one synchronous ux0 write each: the first 64 are logged, then every 256th (GPUSTAT counts them all) */
        static uint32_t nlog;
        if (nlog < 4 || nlog % 256 == 0)   /* each line is a synchronous ux0 write (22-32 ms): 64 lines stalled the City Escape car section */
            lg("render-target texture %u: %ux%u (slot %d, %s, %s %ux%u %s; %d slots; creation %u)", id, r->w, r->h, idx, how == 1 ? "reused" : how == 2 ? "new" : "rebuilt",
               o->tiled ? "tiled" : "linear", o->w, o->h, o->fmt8 ? "U8_R" : "ABGR8", g.nrt, nlog + 1);
        nlog++;
    }
    return 0;
}
/* The D3D texture is gone: its slot waits until the GPU has finished every frame that used it, then serves the next one. */
static void rt_release(Res *r) {
    if (!r->is_rt || r->rtidx < 0 || r->rtidx >= g.nrt) return;
    RtObj *o = &g.rts[r->rtidx];
    if (o->tex_res && o->live) { o->live = 0; o->tex_res = 0; }
    r->mem = NULL; r->rtidx = -1;
}

/* A large upload can miss the shared pool while its only free pages are still referenced by the GPU.
 * Try a dedicated block before pool_alloc_flush waits for the whole GPU queue. The texture release path
 * already defers freeing this block until the last frame that sampled it has completed. */
static uint8_t *tex_alloc_own_block(uint32_t bytes, SceUID *uid_out) {
    SceUID uid = -1;
    uint8_t *p = gpu_alloc_uid(SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW,
                               ALIGN(bytes, 256u << 10), SCE_GXM_MEMORY_ATTRIB_READ, &uid);
    if (!p) {
        g_stats.setup_errors--;
        p = gpu_alloc_uid(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
                          ALIGN(bytes, 4096u), SCE_GXM_MEMORY_ATTRIB_READ, &uid);
    }
    if (!p) { g_stats.setup_errors--; return NULL; }
    *uid_out = uid;
    { SceKernelMemBlockInfo bi; memset(&bi, 0, sizeof bi); bi.size = sizeof bi;
      const int user = sceKernelGetMemBlockInfoByAddr(p, &bi) >= 0 && bi.type != SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW;
      mst.own_n++; mst.own_made++; mst.own_bytes += bytes; if (user) { mst.own_user_n++; mst.own_user_bytes += bytes; } }
    return p;
}

static uint32_t tex_exhausted_n;   /* textures left without memory (pool, own CDRAM block and user RAM all failed): GPUSTAT DROPS */
/* run.cfg tex_standin (2026-11-16): 1 (default) = a draw whose texture is unusable is drawn with a stand-in instead of being dropped:
 * grey for a texture whose memory failed (TEXFALLBACK, 2026-11-15), and (new) D3D's unbound-sampler value (0,0,0,1) for a render
 * target that could not be made (a shadow mask: 0 = no shadow, the receiving ground stays) or a texture id the backend never got;
 * 0 = drop those draws, as before. Nothing changes while every texture is usable (the stock image). */
int sa2v_gfx_tex_standin = 1;
static Res g_fb_res;   /* kind TEXTURE, usable, tex = g.fb_tex (set in tex_with_sampler): never freed, never uploaded */
static void tex_create(Res *r, uint32_t id) {
    r->usable = 0; r->rtidx = -1;
    memset(r->at_lv, 0, sizeof r->at_lv); r->at_amin = 0;   /* at_off: no alpha bound until an upload proves one */
    memset(&r->upl_cache, 0, sizeof r->upl_cache);
    uint32_t w = r->w, h = r->h;
    g_stats.tex_created++;
    if (r->usage & 1) { r->usable = rt_create(r, id) == 0; if (!r->usable) g_stats.tex_unusable++; return; }
    uint32_t bytes = 0;
    int x;
    if (r->fmt == 21 || r->fmt == 22 || r->fmt == 23 || r->fmt == 28) {
        r->bs = 0;
        /* GXM's packed formats are not reliable for these game assets on Vita. Expand
         * RGB565 and A8 to the same ARGB storage used by the existing 32-bit path. */
        if (is_pow2(w) && is_pow2(h)) {
            r->pw = w < 8 ? 8 : w; r->ph = h < 8 ? 8 : h; r->linear = 0; bytes = r->pw * r->ph * 4;
        } else if (w >= 1 && h >= 1 && w <= 4096 && h <= 4096) { r->pw = w; r->ph = h; r->linear = 1; bytes = w * h * 4; }
        else { lg("texture %u: %ux%u ARGB unsupported", id, w, h); g_stats.tex_unusable++; return; }
        r->gx_levels = 1;
    } else if (r->fmt == 0x31545844 || r->fmt == 0x33545844 || r->fmt == 0x35545844) {   /* DXT1 / DXT3 / DXT5 */
        r->bs = r->fmt == 0x31545844 ? 8 : 16;
        if (!is_pow2(w) || !is_pow2(h) || w < 4 || h < 4) { lg("texture %u: DXT %ux%u needs power-of-two sides >= 4", id, w, h); g_stats.tex_unusable++; return; }
        uint32_t full = 1; while ((w >> full) && (h >> full)) full++;
        uint32_t n = r->levels ? r->levels : 1; if (n > full) n = full;
        r->gx_levels = (int)n; r->pw = w; r->ph = h; r->linear = 0;
        bytes = dxt_chain_bytes(w, h, n, (uint32_t)r->bs) + 16u;
    } else { lg("texture %u: format 0x%X is not supported by the GXM backend", id, r->fmt); g_stats.tex_unusable++; return; }
    r->own_uid = 0;
    int tried_own_block = 0;
    if (bytes >= (256u << 10)) {
        r->mem = pool_alloc(bytes);
        /* In the observed stage-select stall, a 4 MiB request had enough total free pages but
         * needed the deferred-free flush to get a contiguous run. A standalone block can keep
         * the queued GPU work running instead of synchronously waiting for it. */
        if (!r->mem && g.ndefer && g.ready) {
            tried_own_block = 1;
            SceUID u = -1;
            r->mem = tex_alloc_own_block(bytes, &u);
            if (r->mem) {
                r->own_uid = u; g_stats.pool_failures--; memset(r->mem, 0, bytes);
                lg("texture %u: deferred pool pressure, own block (%u bytes)", id, bytes);
            } else {
                /* Treat the next pool_alloc_flush as a retry of this request, not another failure. */
                g_stats.pool_failures--;
                r->mem = pool_alloc_flush(bytes);
            }
        } else if (!r->mem) r->mem = pool_alloc_flush(bytes);
    } else {
        r->mem = pool_alloc_flush(bytes);
    }
    if (!r->mem && bytes >= (256u << 10) && !tried_own_block) { /* pool fragmented: CDRAM then LPDDR */
        SceUID u = -1;
        r->mem = tex_alloc_own_block(bytes, &u);
        if (r->mem) { r->own_uid = u; g_stats.pool_failures--; memset(r->mem, 0, bytes); lg("texture %u: pool fragmented, own block (%u bytes)", id, bytes); }
    }
    if (!r->mem && bytes < (256u << 10)) {
        /* A SMALL texture (ground tiles, signs: 8-200 KB) that finds the 40 MB pool full used to become unusable for good, so every draw
         * with it was dropped: floor / wall pieces vanished until the stage was left (texture-bug thread, 2026-11-15: the pool is full
         * (menu_resident keeps ~38 MB) while the next stage loads, 3-6 small textures failed per stage entry, 32 KB each). A dedicated
         * 4 KB-granular block in ordinary user RAM costs about the texture's size: ~200 KB for a whole session. Counted in OWNBLK. */
        SceUID u = -1;
        uint8_t *p = gpu_alloc_uid(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, ALIGN(bytes, 4096u), SCE_GXM_MEMORY_ATTRIB_READ, &u);
        if (!p) g_stats.setup_errors--;
        else {
            r->mem = p; r->own_uid = u; g_stats.pool_failures--; memset(p, 0, bytes);
            mst.own_n++; mst.own_made++; mst.own_bytes += bytes; mst.own_user_n++; mst.own_user_bytes += bytes;
            static unsigned small_logged; if (small_logged++ < 32u) lg("texture %u: pool full, small own block in user RAM (%u bytes) [frame %u]", id, bytes, g.frame);
        }
    }
    if (!r->mem) { lg("texture %u: pool exhausted (%u bytes)", id, bytes); g_stats.tex_unusable++; tex_exhausted_n++; sa2v_cs_poolx++; return; }
    r->mem_bytes = bytes;
    if (r->fmt == 21 || r->fmt == 22 || r->fmt == 23 || r->fmt == 28) {
        x = r->linear ? sceGxmTextureInitLinear(&r->tex, r->mem, SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ARGB, r->pw, r->ph, 0)
                      : sceGxmTextureInitSwizzled(&r->tex, r->mem, SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ARGB, r->pw, r->ph, 0);
    } else {
        int f = r->fmt == 0x31545844 ? SCE_GXM_TEXTURE_FORMAT_UBC1_ABGR : r->fmt == 0x33545844 ? SCE_GXM_TEXTURE_FORMAT_UBC2_ABGR : SCE_GXM_TEXTURE_FORMAT_UBC3_ABGR;
        x = sceGxmTextureInitSwizzled(&r->tex, r->mem, f, r->pw, r->ph, r->gx_levels > 1 ? (unsigned)r->gx_levels : 0);
    }
    if (x < 0) { setup_fail("sceGxmTextureInit*", x); tex_release_mem(r); g_stats.tex_unusable++; return; }
    r->usable = 1;
}

/* Copy-on-write: a texture/buffer that a draw of this frame already references must not be rewritten in place (the GPU reads it later). */
/* keep = 0: the caller rewrites every byte of the storage, so the old contents are not copied over (a whole-level ARGB
 * update: a menu texture relocked every frame copied 1 MB of CDRAM per unlock for nothing) */
static int rename_storage_keep(Res *r, int keep);
static int rename_storage(Res *r) { return rename_storage_keep(r, 1); }
static int rename_storage_keep(Res *r, int keep) {
    /* in use = referenced by a draw of this frame, or (finish=0) of the last 2 frames the GPU may still be processing:
     * the display queue holds at most 2 pending frames (render-target scenes no longer end with sceGxmFinish) */
    uint32_t lag = g.cfg.finish_each_frame ? 0u : 2u;
    if (!r->used_frame || g.frame + 1u - r->used_frame > lag || !r->mem || r->own_uid > 0) return 0;
    /* A big texture rewritten every frame (Black Market shop: six 1 MB textures) renames 6 MB a frame and the old blocks
     * stay busy for 3 frames: at 60 fps that would fill the pool and push every later texture/buffer allocation into
     * pool_alloc_flush's GPU wait. Big renames therefore leave RENAME_RESERVE free; otherwise the update is applied in
     * place (the GPU may still read the old bytes this frame: at worst a one-frame mix, as on pool exhaustion before). */
    static uint32_t n_inplace;
    const uint32_t need = (r->mem_bytes + 4095u) >> 12, RENAME_RESERVE = 1024u;   /* pages: 4 MB */
    if (need >= 64u && g.pool.pages - mst.pool_busy < need + RENAME_RESERVE) {
        if (n_inplace++ < 4u || !(n_inplace % 1000u)) lg("rename: %u bytes would leave the pool under 4 MB free: update %u applied in place", r->mem_bytes, n_inplace);
        return 0;
    }
    uint32_t t0 = now32(), save_fn = sa2v_cur_fn;
    sa2v_cur_fn = 0xFD001Au;
    uint8_t *n = pool_alloc_z(r->mem_bytes, 0);      /* every byte is copied or rewritten by the caller */
    if (!n) { sa2v_cur_fn = save_fn; if (n_inplace++ < 4u || !(n_inplace % 1000u)) lg("rename: pool exhausted (%u bytes): update %u applied in place", r->mem_bytes, n_inplace); return 0; }
    if (keep) {
        memcpy(n, r->mem, r->mem_bytes);             /* reads CDRAM with the CPU (slow): GPUSTAT copy-on-write KB/ms */
        gw.ren_n++; gw.ren_bytes += r->mem_bytes; gw.ren_us += now32() - t0;
    }
    sa2v_cur_fn = save_fn;
    pool_free_deferred(r->mem, r->mem_bytes);
    r->mem = n; r->gen++; r->used_frame = 0;
    if (r->kind == SA2V_RES_TEXTURE) sceGxmTextureSetData(&r->tex, n);
    g_stats.renames++;
    return 1;
}

/* at_off (run.cfg at_off=0|1|2, default 0; live A/B key at_off; sa2v_gxm_atoff.h): 1 = an alpha-tested opaque stage draw whose every
 * fragment provably passes the alpha test is drawn with the base program (no discard: the SGX can defer it again); 2 = the same proof,
 * counted in GPUSTAT ATOFF, the draw keeps the test. sa2v_gfx_at_off_track: texture alpha bounds are computed at upload (set by any
 * run.cfg at_off= line or the live key; a texture uploaded before has no bound and keeps its test). Written by the game thread,
 * latched by the render thread at the next draw. */
int sa2v_gfx_at_off = 1, sa2v_gfx_at_off_track = 1;
static int g_atoff = 1;
/* at_off: the minimum of at_lv over the levels GXM can be told to sample (tex_with_sampler: the contiguous uploaded prefix, at most
 * gx_levels; level 0 only for the uncompressed formats). Conservative: with MIPFILTER NONE only level 0 is sampled. */
static void atoff_tex_refresh(Res *r) {
    int n = 1;
    if (r->bs) { n = 0; while (n < r->gx_levels && n < 16 && (r->uploaded >> n & 1u)) n++; }
    uint8_t m = n ? 255 : 0;
    for (int i = 0; i < n; i++) if (r->at_lv[i] < m) m = r->at_lv[i];
    r->at_amin = m;
}
static int tex_update_core(Res *r, const sa2v_gfx_update *u);
static int tex_update(Res *r, const sa2v_gfx_update *u) {
    const int did = tex_update_core(r, u);
    if (did) atoff_tex_refresh(r);
    return did;
}
static int tex_update_core(Res *r, const sa2v_gfx_update *u) {
    if (!r->usable || r->is_rt || !u->data) return 0;
    uint32_t lw = u->level < 16 ? (r->w >> u->level ? r->w >> u->level : 1) : 0, lh = u->level < 16 ? (r->h >> u->level ? r->h >> u->level : 1) : 0;
    if (!lw) return 0;
    if (r->bs == 0) {                                  /* uncompressed color: level 0 only */
        if (u->level != 0) return 0;
        int whole = u->x == 0 && u->y == 0 && u->w >= lw && u->h >= lh;
        uint32_t src_bpp = r->fmt == 23 ? 2u : r->fmt == 28 ? 1u : 4u;
        if ((uint64_t)u->pitch * (lh - 1) + (uint64_t)lw * src_bpp > u->bytes) { lg("texture update: %u bytes at pitch %u cannot hold %ux%u", u->bytes, u->pitch, lw, lh); return 0; }
        /* neon18: Core 2 NEON content dedup for hot full-level ARGB uploads (Black Market re-uploads 6x 1MB textures/frame).
         * Runs on Core 2 in parallel with Core 0, skipping rename_storage_keep + Morton swizzle + CDRAM pool churn! */
        if (whole && (r->fmt == 21 || r->fmt == 22) && r->pw == lw && r->ph == lh && u->pitch == lw * 4u && (uint64_t)lw * lh * 4u >= 65536u) {
            uint32_t scanned = 0;
            if (sa2v_upload_unchanged(&r->upl_cache, u->data, lw * lh * 4u, &scanned)) return 0;
        } else {
            sa2v_upload_forget(&r->upl_cache);
        }
        /* at_off: the alpha bound of level 0 after this update.
         * Every branch below writes the whole level except the partial rectangle (the old texels stay: min with the old bound) and the
         * ignored rectangle on a padded tiny texture (nothing written). ARGB linear writes all lw x lh from the source; padding replicates. */
        if (sa2v_gfx_at_off_track) {
            const int lin = (r->fmt == 21 || r->fmt == 22) && r->linear;
            const int wl = whole || lin || ((r->fmt == 23 || r->fmt == 28) && whole);
            uint32_t x0 = 0, x1 = lw, y0 = 0, y1 = lh;
            if (!wl) { x0 = u->x; y0 = u->y; x1 = u->x + u->w; y1 = u->y + u->h; if (x1 > lw) x1 = lw; if (y1 > lh) y1 = lh; }
            const int writes = wl || (r->pw == lw && r->ph == lh);
            if (writes && x0 < x1 && y0 < y1) {
                const uint8_t a = (r->fmt == 22 || r->fmt == 23) ? 255 : r->fmt == 28 ? sa2v_atoff_a8_amin(u->data, u->pitch, x0, x1, y0, y1)
                                  : sa2v_atoff_argb_amin(u->data, u->pitch, x0, x1, y0, y1);
                r->at_lv[0] = wl ? a : (a < r->at_lv[0] ? a : r->at_lv[0]);
            }
        } else r->at_lv[0] = 0;   /* bounds are kept only once run.cfg / ab_live named at_off (no upload-time cost otherwise); 0 = no bound */
        /* every branch below except the partial rectangle writes all pw x ph texels (one level: gx_levels 1) */
        rename_storage_keep(r, !(whole || ((r->fmt == 21 || r->fmt == 22) && r->linear)));
        if ((r->fmt == 21 || r->fmt == 22) && r->linear) {
            for (uint32_t y = 0; y < lh; y++) memcpy(r->mem + (size_t)y * lw * 4, u->data + (size_t)y * u->pitch, (size_t)lw * 4);
            if (r->fmt == 22) for (uint32_t i = 0; i < lw * lh; i++) r->mem[4 * i + 3] = 255;
        } else if ((r->fmt == 21 || r->fmt == 22) && whole) {
            sa2v_gxm_swizzle_argb(r->mem, r->pw, r->ph, u->data, lw, lh, u->pitch, r->fmt == 22);   /* in place: no big temporary (C heap is 8 MB) */
        } else if ((r->fmt == 23 || r->fmt == 28) && whole) {
            for (uint32_t y = 0; y < r->ph; y++)
                for (uint32_t x = 0; x < r->pw; x++) {
                    const uint8_t *s = u->data + (size_t)(y % lh) * u->pitch + (size_t)(x % lw) * src_bpp;
                    uint8_t *d = r->mem + 4u * (r->linear ? (y * r->pw + x) : sa2v_gxm_morton(x, y, r->pw, r->ph));
                    if (r->fmt == 23) {
                        uint16_t p; memcpy(&p, s, sizeof p);
                        uint8_t rr = (uint8_t)((p >> 11) & 31), gg = (uint8_t)((p >> 5) & 63), bb = (uint8_t)(p & 31);
                        d[0] = (uint8_t)((bb << 3) | (bb >> 2)); d[1] = (uint8_t)((gg << 2) | (gg >> 4));
                        d[2] = (uint8_t)((rr << 3) | (rr >> 2)); d[3] = 255;
                    } else { d[0] = d[1] = d[2] = 0; d[3] = *s; }
                }
        } else if (r->pw == lw && r->ph == lh) {         /* converted formats and partial rectangles */
            uint32_t x1 = u->x + u->w, y1 = u->y + u->h;
            if (x1 > lw) x1 = lw;
            if (y1 > lh) y1 = lh;
            for (uint32_t y = u->y; y < y1; y++)
                for (uint32_t x = u->x; x < x1; x++) {
                    const uint8_t *s = u->data + (size_t)y * u->pitch + (size_t)x * src_bpp;
                    uint8_t *d = r->mem + 4u * (r->linear ? (y * lw + x) : sa2v_gxm_morton(x, y, lw, lh));
                    if (r->fmt == 23) {
                        uint16_t p; memcpy(&p, s, sizeof p);
                        uint8_t rr = (uint8_t)((p >> 11) & 31), gg = (uint8_t)((p >> 5) & 63), bb = (uint8_t)(p & 31);
                        d[0] = (uint8_t)((bb << 3) | (bb >> 2)); d[1] = (uint8_t)((gg << 2) | (gg >> 4));
                        d[2] = (uint8_t)((rr << 3) | (rr >> 2)); d[3] = 255;
                    } else if (r->fmt == 28) { d[0] = d[1] = d[2] = 0; d[3] = *s; }
                    else { d[0] = s[0]; d[1] = s[1]; d[2] = s[2]; d[3] = r->fmt == 22 ? 255 : s[3]; }
                }
        } else lg("texture update: partial rectangle on a padded tiny texture ignored");
        return 1;
    }
    if ((int)u->level >= r->gx_levels) return 0;          /* levels beyond the chain GXM was told about */
    /* a level whose data is all zero bytes was never filled (the front end's store starts zeroed; D3DX makes no
     * mips for DXT): leave it out of the uploaded set so it is not sampled (dark/black textures otherwise) */
    {
        int any = 0;
        for (uint32_t i = 0; i < u->bytes && !any; i += 4) { uint32_t q; memcpy(&q, u->data + i, 4); any = q != 0; }
        if (u->level < 32) { if (any) r->uploaded |= 1u << u->level; else r->uploaded &= ~(1u << u->level); }
    }
    uint32_t bw = (lw + 3) / 4, bh = (lh + 3) / 4, bs = (uint32_t)r->bs;
    uint32_t bx0 = u->x / 4, by0 = u->y / 4, bx1 = (u->x + (u->w ? u->w : lw) + 3) / 4, by1 = (u->y + (u->h ? u->h : lh) + 3) / 4;
    if (bx1 > bw) bx1 = bw;
    if (by1 > bh) by1 = bh;
    if (bx0 >= bx1 || by0 >= by1) return 0;
    if ((uint64_t)(by1 - 1) * u->pitch + (uint64_t)bx1 * bs > u->bytes) { lg("texture update: DXT level %u data too small (%u bytes, pitch %u)", u->level, u->bytes, u->pitch); return 0; }
    if (u->level < 16) {   /* at_off: alpha bound of this level (a partial rectangle keeps the old texels: min with the old bound) */
        if (sa2v_gfx_at_off_track) {
            const int kind = r->fmt == 0x31545844 ? 1 : r->fmt == 0x33545844 ? 3 : 5;
            const uint8_t a = sa2v_atoff_dxt_rect_amin(u->data, u->pitch, bs, kind, bx0, bx1, by0, by1);
            const int wl = bx0 == 0 && by0 == 0 && bx1 == bw && by1 == bh;
            r->at_lv[u->level] = wl ? a : (a < r->at_lv[u->level] ? a : r->at_lv[u->level]);
        } else r->at_lv[u->level] = 0;
    }
    rename_storage(r);
    uint8_t *lvl = r->mem + dxt_level_offset(r->w, r->h, u->level, bs);
    /* blocks go straight to their Morton position: a full-level temporary (1 MB for a 1024x1024 DXT5) came from the
     * 8 MB C heap and failed, leaving big textures empty: the dark SEGA logo and the black cutscene */
    {
        for (uint32_t by = by0; by < by1; by++)
            for (uint32_t bx = bx0; bx < bx1; bx++)
                memcpy(lvl + (size_t)bs * sa2v_gxm_morton(bx, by, bw, bh), u->data + (size_t)by * u->pitch + (size_t)bx * bs, bs);
    }
    return 1;
}

static AI1 int tex_addr(uint32_t d3d, int linear) {
    switch (d3d) {
    case 1: return SCE_GXM_TEXTURE_ADDR_REPEAT;
    case 2: return linear ? SCE_GXM_TEXTURE_ADDR_CLAMP : SCE_GXM_TEXTURE_ADDR_MIRROR;     /* linear textures reject MIRROR (LESSONS_LEARNED) */
    case 3: return SCE_GXM_TEXTURE_ADDR_CLAMP;
    case 4: return SCE_GXM_TEXTURE_ADDR_CLAMP;      /* BORDER: the GXM border modes are rejected by the setters (0x805B0009) */
    case 5: return linear ? SCE_GXM_TEXTURE_ADDR_CLAMP : SCE_GXM_TEXTURE_ADDR_MIRROR_CLAMP;
    }
    return -1;
}

/* run.cfg mip_none= (see tex_with_sampler): 1 = MIPFILTER NONE samples level 0 only (D3D), 0 = old nearest-mip, 2 = trilinear */
int sa2v_gfx_mip_none = 1;
/* Build the texture for (resource, sampler state); NULL on failure (logged by the caller as a refusal). */
static AI1 int tex_with_sampler(const Res *r, const uint32_t *ss, SceGxmTexture *out) {
    int linear = r ? r->linear || r->is_rt : 0;
    int u = tex_addr(ss[SS_ADDRU], linear), v = tex_addr(ss[SS_ADDRV], linear);
    if (r && r->veil) u = v = SCE_GXM_TEXTURE_ADDR_CLAMP;   /* pt1205j S3d: the veil is a 4x-upscaled picture: clamped at its edge */
    if (u < 0 || v < 0) return -1;
    if (r && r->gx_levels > 1 && !r->linear && (r->uploaded & 1u)) {
        const uint32_t full_m = r->gx_levels < 32 ? ((1u << (unsigned)r->gx_levels) - 1u) : 0xFFFFFFFFu;
        if (__builtin_expect((r->uploaded & full_m) != full_m, 0)) {
            int have = 0; while (have < r->gx_levels && (r->uploaded >> have & 1u)) have++;
            if (have < r->gx_levels) {
                Res *w = (Res *)r;
                SceGxmTextureFormat f = sceGxmTextureGetFormat(&w->tex);
                if (sceGxmTextureInitSwizzled(&w->tex, w->mem, f, w->pw, w->ph, have > 1 ? (unsigned)have : 0u) >= 0) w->gx_levels = have;
            }
        }
    }
    int mag = ss[SS_MAG] >= 2 ? SCE_GXM_TEXTURE_FILTER_LINEAR : SCE_GXM_TEXTURE_FILTER_POINT;
    int mn = ss[SS_MIN] >= 2 ? SCE_GXM_TEXTURE_FILTER_LINEAR : SCE_GXM_TEXTURE_FILTER_POINT;
    if (r && r->veil) mag = mn = SCE_GXM_TEXTURE_FILTER_LINEAR;   /* whatever the sprite path asked for: blocky 4 x 4 steps would show in the blur */
    /* D3DSAMP_MIPFILTER NONE (0, also the D3D9 default) on a texture with a mip chain: D3D samples level 0 only. A GXM
     * descriptor with several levels and the mip filter DISABLED does NEAREST-mip selection instead (vitaGL maps
     * GL_*_MIPMAP_NEAREST to exactly that and plain GL_LINEAR/GL_NEAREST to mip count 0), so the drawn level jumped
     * as the camera distance changed: on a mipmapped atlas (Chao Karate's GVR walls: the CHAO sign, the painted
     * backdrops) each jump swaps in a blurrier, neighbour-bled image = a flash while the camera pans in.
     * sa2v_gfx_mip_none (run.cfg mip_none=): 1 (default) = level 0 only, as D3D; 0 = the old nearest-mip behaviour;
     * 2 = trilinear instead (experiment: smooth, but not the PC image). */
    int mipnone = 0;
    int mip = r ? sa2v_gxm_mip_mode(r->gx_levels, ss[SS_MIP], sa2v_gfx_mip_none, &mipnone) : 0;
    const int bilin = r && !mipnone && sa2v_gxm_mip_bilin(mip, r->gx_levels, ss[SS_MIP], g_tex_bilin) != mip;   /* tex_bilin: nearest-mip */
    if (bilin) mip = 0;
    /* descriptor cache: the same texture (unchanged descriptor) with the same address/filter choice -> the same result (bit 3: tex_bilin) */
    uint32_t skey = 0x80000000u | ((uint32_t)u << 16) | ((uint32_t)v << 8) | ((uint32_t)mag << 4) | ((uint32_t)bilin << 3) | ((uint32_t)mipnone << 2) | ((uint32_t)mn << 1) | (uint32_t)mip;
    Res *w = (Res *)r;
    int cacheable = r && !g.cfg.debug_white_tex && !g.cfg.no_tex_cache;
    if (cacheable && w->smp_valid && w->smp_key == skey && sa2v_w32_eq(&w->smp_base, &w->tex, (unsigned)(sizeof w->tex / 4))) {
        *out = w->smp_tex; g_stats.tex_desc_hits++; return 0;
    }
    *out = g.cfg.debug_white_tex ? g.white_tex : r == &g_fb_res ? g.fb_tex : r ? r->tex : g.dummy_tex;
    int r1 = sceGxmTextureSetUAddrMode(out, (unsigned)u), r2 = sceGxmTextureSetVAddrMode(out, (unsigned)v);
    int r3 = sceGxmTextureSetMagFilter(out, (unsigned)mag), r4 = sceGxmTextureSetMinFilter(out, (unsigned)mn);
    if (r1 < 0 || r2 < 0 || r3 < 0 || r4 < 0) {
        lg("texture setters rejected: U%u=0x%08X V%u=0x%08X mag=0x%08X min=0x%08X", ss[SS_ADDRU], (unsigned)r1, ss[SS_ADDRV], (unsigned)r2, (unsigned)r3, (unsigned)r4);
        return -1;
    }
    /* sample only the levels that hold data: a texture whose lower levels never got pixels (the game's 1-level DDS
     * files in 11-level textures, no D3DX mip generation for DXT) read black from them: the SEGA logo came out dark */
    if (mip && sceGxmTextureSetMipFilter(out, SCE_GXM_TEXTURE_MIP_FILTER_ENABLED) < 0) return -1;
    if (mipnone) {      /* level 0 only on this sampled copy; the resource's own descriptor keeps its levels for MIPFILTER POINT/LINEAR */
        const int rc = sceGxmTextureSetMipmapCount(out, 0);
        if (rc < 0) {   /* never refuse the draw over this: log once, fall back to the old behaviour for the rest of the run */
            lg("mip_none: sceGxmTextureSetMipmapCount rejected (0x%08X): mip_none=0 from now on", (unsigned)rc);
            sa2v_gfx_mip_none = 0;
            *out = g.cfg.debug_white_tex ? g.white_tex : r->tex;
            if (sceGxmTextureSetUAddrMode(out, (unsigned)u) < 0 || sceGxmTextureSetVAddrMode(out, (unsigned)v) < 0 ||
                sceGxmTextureSetMagFilter(out, (unsigned)mag) < 0 || sceGxmTextureSetMinFilter(out, (unsigned)mn) < 0) return -1;
            skey &= ~4u;
        }
    }
    /* MIPSEL (descriptor-cache misses only, first 16 per kind): a mip-chain texture sampled with MIPFILTER NONE. "NEAREST-MIP" = GXM picks
     * a level by LOD (mip_none=0, the rel43 Stage Select stage-name strip: a 1-level DDS given a chain by sa2v_dxtmip.c drew a tiny level);
     * "level0" = cut to level 0 as D3D does (mip_none=1). Strongly non-square textures (>= 4:1, the name strips) are the ones to look for. */
    if (r && r->gx_levels > 1 && ss[SS_MIP] == 0 && !mip) {
        static unsigned n_lv0, n_near;
        unsigned *n = (skey & 4u) ? &n_lv0 : &n_near;
        if (*n < 16u) { (*n)++; lg("MIPSEL %s: tex %ux%u fmt %08x levels %d (uploaded %x) MIPFILTER NONE, mip_none=%d", (skey & 4u) ? "level0" : "NEAREST-MIP",
                                     r->w, r->h, r->fmt, r->gx_levels, r->uploaded, sa2v_gfx_mip_none); }
    }
    if (cacheable) { w->smp_tex = *out; w->smp_base = w->tex; w->smp_key = skey; w->smp_valid = 1; }
    return 0;
}

/* ---------------------------------------------------------------------------------------- device */
/* Runs on GXM's display-queue thread once the GPU has finished every scene carrying this buffer's sync object (the
 * frame's back-buffer scenes, and before them everything submitted earlier: one context runs in order). Its entry time is
 * the frame's GPU-done time (late by at most the previous callback's vblank wait). Two bounds on the frame's GPU work:
 *   upper = done - max(previous done, first scene of the frame ended)   (includes GPU idle while the CPU built later scenes)
 *   lower = done - max(previous done, Present)                          (only the work still left when Present queued it)
 * lower close to the wall time per frame = GPU-bound; lower near 0 = the GPU keeps up (CPU-bound). */
/* Frame Rate Mode (Game Settings "30 FPS", sa2v_mods.c): flips at least this many vblanks apart (1 = unlocked, 2 = 30 fps
 * cap). Game speed stays right through frameskip=auto (60 logic ticks per second whatever the drawn rate). */
int sa2v_gfx_min_vblanks = 1;
/* run.cfg dq_cores= (perf-20261112 E1, default 0 = leave it): CPU mask (bit 0 = core 0 ... bit 2 = core 2) for the SceGxm display-queue
 * thread that runs display_cb. DTrace (evidence/ov-20261112/r01): that thread ran on core 0 only, ~1 % of the core (sceDisplaySetFrameBuf +
 * vblank wait in the kernel), preempting the game's main thread. The thread applies a changed mask to itself at its next callback, so the
 * key is live-switchable; the callback's work and order are unchanged. sa2v_gfx_dq_applied / _err are for the log. */
/* ---- Resolution option (options.cfg resolution=, Game Settings > Graphics; Jast 2026-12-04 "make 1 a toggle option"):
 * 0 Full: 960x544. 2 Lower: the 3D frame renders into the top-left 720x408 of the back buffer (the back-buffer scale sx/sy x 0.75) and the
 * display shows 720x408 with pitch 960, so the Vita's display scaler stretches it to the screen: 56 % of the pixels, no extra copy.
 * 1 Dynamic: full size until the GPU is the limit (its time per frame ~ the frame time and the frame misses 60), then 720x408 until the GPU,
 * scaled back up (x1.4: about half of the GPU time scales with pixels, docs/GPU_DIAG.md), would no longer be the limit. The size only
 * changes between frames (right after a frame is queued), with at least RES_DWELL frames between changes. Render targets (shadow masks)
 * are untouched. While the system trophy dialog draws into the buffer the frame stays full size.
 * run.cfg res_mode=0/1/2 overrides the option (test key; -1 = the option); live (ab_live key res_mode). */
extern volatile int sa2v_trophy_dialog_active __attribute__((weak));
int sa2v_res_option(void) __attribute__((weak));
int sa2v_gfx_res_force = -1, sa2v_gfx_res_cur;
volatile uint32_t sa2v_gfx_res_gpu_us;            /* the display callback's GPU time of the last shown frame */
static struct { float gpu, frame; uint32_t last_t, since, low_frames, full_frames, switches; int have; } rs;
#define RES_DWELL 90u
static void res_set(int low) {
    if (low == sa2v_gfx_res_cur) return;
    sa2v_gfx_res_cur = low; rs.since = 0; rs.switches++;
    g.sx = g.sx0 * (low ? 0.75f : 1.0f); g.sy = g.sy0 * (low ? 0.75f : 1.0f);
    if (rs.switches <= 64u || rs.switches % 64u == 0u)
        lg("RES switch %u -> %s at frame %u (gpu %.1f ms, frame %.1f ms)", rs.switches, low ? "720x408" : "960x544", g.frame, rs.gpu, rs.frame);
}
static void res_frame_end(uint32_t t, int dialog) {
    int mode = sa2v_gfx_res_force >= 0 ? sa2v_gfx_res_force : (&sa2v_res_option ? sa2v_res_option() : 0);
    if (dialog) mode = 0;
    const float gpu = (float)sa2v_gfx_res_gpu_us * 0.001f, fr = rs.have ? (float)(uint32_t)(t - rs.last_t) * 0.001f : 0.0f;
    rs.last_t = t; rs.since++;
    if (sa2v_gfx_res_cur) rs.low_frames++; else rs.full_frames++;
    if (rs.have && fr > 0.0f && fr < 200.0f) { rs.gpu += (gpu - rs.gpu) * 0.1f; rs.frame += (fr - rs.frame) * 0.1f; }
    else if (!rs.have) { rs.gpu = gpu; rs.frame = 16.7f; }
    rs.have = 1;
    if (mode == 0) { res_set(0); return; }
    if (mode == 2) { res_set(1); return; }
    if (rs.since < RES_DWELL) return;
    if (!sa2v_gfx_res_cur) { if (rs.frame > 17.5f && rs.gpu > 0.92f * rs.frame) res_set(1); }
    else { const float full = rs.gpu * 1.4f; if (full < 0.85f * rs.frame || (rs.frame < 17.5f && full < 16.0f)) res_set(0); }
}
volatile int sa2v_gfx_dq_cores, sa2v_gfx_dq_applied, sa2v_gfx_dq_err;
static uint32_t cb_flip_vc;
static void display_cb(const void *data) {
    const DispData *dd = data;
    { const int want = sa2v_gfx_dq_cores & 7;
      if (want != sa2v_gfx_dq_applied) {
          static int orig_mask, have_orig;                   /* the thread's own mask before the first change: dq_cores=0 restores exactly it */
          const SceUID self = sceKernelGetThreadId();
          if (!have_orig) { orig_mask = sceKernelGetThreadCpuAffinityMask(self); have_orig = 1; }
          const int r = sceKernelChangeThreadCpuAffinityMask(self, want ? want << 16 : orig_mask);
          if (r < 0) sa2v_gfx_dq_err = r;
          sa2v_gfx_dq_applied = want;
          lg("DQCORES display-queue thread 0x%x: mask %d applied (original affinity 0x%x, result 0x%x, now 0x%x)", (unsigned)self, want, (unsigned)orig_mask, (unsigned)r, (unsigned)sceKernelGetThreadCpuAffinityMask(self));
      } }
    uint32_t done = now32(), start = dd->first_end, tail0 = dd->submit;
    if (cb_have_prev && (int32_t)(cb_last_done - start) > 0) start = cb_last_done;
    if (cb_have_prev && (int32_t)(cb_last_done - tail0) > 0) tail0 = cb_last_done;
    uint32_t gpu = done - start;
    cb_gpu_us += gpu; if (gpu > cb_gpu_max) cb_gpu_max = gpu;
    cb_tail_us += done - tail0;
    cb_lat_us += done - dd->submit;
    /* frame pacing (sa2v_pace.h): with the policy live (sa2v_pace_on) a stage frame is shown no sooner than pace_n vblanks after the
     * previous flip (the frame ran pace_n ticks); in every mode the flip spacing of stage frames is accounted (PACE log line) */
    static uint32_t pc_flip_vc; static int pc_have;
    if (dd->pace_n > 1u && sa2v_pace_on && pc_have) {
        const uint32_t target = pc_flip_vc + dd->pace_n;
        for (int guard = 0; guard < 8 && (int32_t)((uint32_t)sceDisplayGetVcount() + 1u - target) < 0; guard++) sceDisplayWaitVblankStart();
    }
    SceDisplayFrameBuf fb = {sizeof fb, dd->addr, W, SCE_DISPLAY_PIXELFORMAT_A8B8G8R8, dd->fbw ? dd->fbw : W, dd->fbh ? dd->fbh : H};   /* pitch stays W: a 720x408 frame is the top-left of the buffer */
    uint32_t v0 = now32();
    if (sa2v_gfx_min_vblanks > 1 && cb_have_prev)    /* set the buffer no earlier than 1 vblank before its slot */
        while ((int32_t)((uint32_t)sceDisplayGetVcount() - cb_flip_vc) < sa2v_gfx_min_vblanks - 1) sceDisplayWaitVblankStart();
    sceDisplaySetFrameBuf(&fb, SCE_DISPLAY_SETBUF_NEXTFRAME);
    sceDisplayWaitVblankStart();
    cb_flip_vc = (uint32_t)sceDisplayGetVcount();
    cb_vbl_us += now32() - v0;
    { const uint32_t vc = (uint32_t)sceDisplayGetVcount();
      if (dd->pace_ticks) {
          const uint32_t spacing = pc_have ? vc - pc_flip_vc : dd->pace_ticks;
          pace_flipped(&sa2v_pace_st, (int)dd->pace_ticks, (int)(dd->pace_n ? dd->pace_n : dd->pace_ticks), spacing, (double)(uint32_t)(done - dd->pace_start));
      }
      pc_flip_vc = vc; pc_have = 1; }
    cb_last_done = done; cb_have_prev = 1;
    sa2v_gfx_res_gpu_us = gpu;
    cb_n++;
}

static Prog *internal_prog(const char *name, const char *src, int is_vs, const char *uname, const char *attr) {
    Prog *p = calloc(1, sizeof *p);
    Core *c = calloc(1, sizeof *c);
    if (!p || !c) { free(p); free(c); return NULL; }
    snprintf(p->name, sizeof p->name, "%s", name);
    p->is_vs = is_vs; p->core = c; p->owns_core = 1;
    if (uname) { c->map.nconst = 1; c->stage = calloc(4, sizeof(float)); }
    if (attr) { c->map.nin = 1; c->map.in[0].usage = 0; snprintf(c->map.in[0].name, sizeof c->map.in[0].name, "%s", attr); }
    char cg[200], path[200];
    snprintf(cg, sizeof cg, "%s/%s.cg", g.cfg.cache_dir, name);
    sceIoMkdir(g.cfg.cache_dir, 0777);
    write_file(cg, src, (unsigned)strlen(src), 0);        /* get_gxp reads the source back: keeps one code path */
    (void)path;
    p->gxp = get_gxp(name, name, is_vs, 0, 0);
    if (!p->gxp || prog_setup(p, uname ? uname : "uC", 0) < 0) { lg("internal program %s unusable", name); return NULL; }
    return p;
}

static void device_dims(const sa2v_gfx_device_desc *d) {
    g.dw = d->width ? d->width : W; g.dh = d->height ? d->height : H;
    g.sx = (float)W / (float)g.dw; g.sy = (float)H / (float)g.dh;
    if (g.cfg.diag_half_res) { g.sx *= 0.5f; g.sy *= 0.5f; }   /* diagnostic: a quarter of the pixels (top-left of the screen) */
    g.sx0 = g.sx; g.sy0 = g.sy; if (sa2v_gfx_res_cur) { g.sx *= 0.75f; g.sy *= 0.75f; }
    g.backbuffer_id = d->backbuffer_id; g.depth_id = d->depth_id;
}
static void device_init(const sa2v_gfx_device_desc *d) {
    device_dims(d);
    if (g.ready || g.broken) return;
    sceIoMkdir("ux0:data/sa2v", 0777);
    if (g.log_fd < 0) g.log_fd = sceIoOpen(g.cfg.log_path, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0777);
    lg("%s: device_create %ux%u (physical %dx%d, scale %.3f,%.3f)", GXM_VERSION_TAG, g.dw, g.dh, W, H, g.sx, g.sy);

    SceGxmInitializeParams ip;
    memset(&ip, 0, sizeof ip);
    ip.displayQueueMaxPendingCount = NBUF - 1;
    ip.displayQueueCallback = display_cb;
    ip.displayQueueCallbackDataSize = sizeof(DispData);
    ip.parameterBufferSize = g.cfg.param_buffer_kb ? g.cfg.param_buffer_kb * 1024u : SCE_GXM_DEFAULT_PARAMETER_BUFFER_SIZE;
#ifdef SA2V_RAZOR
    if (sa2v_razor_opts[0]) lg("razor: %s (status lines: ux0:data/sa2v/razor.log)", sa2v_razor_opts);
    sa2v_razor_init();   /* before sceGxmInitialize (loads the capture module for capture=) */
#endif
    const FreeKB fk0 = free_kb();
    int r = sceGxmInitialize(&ip);
    if (r < 0) { setup_fail("sceGxmInitialize", r); g.broken = 1; return; }
    const FreeKB fk1 = free_kb(); mst.pb_kb = ip.parameterBufferSize >> 10;

    void *vdm = gpu_alloc(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, SCE_GXM_DEFAULT_VDM_RING_BUFFER_SIZE, SCE_GXM_MEMORY_ATTRIB_READ);
    void *vtx = gpu_alloc(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, SCE_GXM_DEFAULT_VERTEX_RING_BUFFER_SIZE, SCE_GXM_MEMORY_ATTRIB_READ);
    void *frag = gpu_alloc(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, SCE_GXM_DEFAULT_FRAGMENT_RING_BUFFER_SIZE, SCE_GXM_MEMORY_ATTRIB_READ);
    unsigned frag_usse_off;
    void *frag_usse = usse_alloc(SCE_GXM_DEFAULT_FRAGMENT_USSE_RING_BUFFER_SIZE, &frag_usse_off, 1);
    if (!vdm || !vtx || !frag || !frag_usse) { g.broken = 1; return; }
    SceGxmContextParams cp;
    memset(&cp, 0, sizeof cp);
    cp.hostMem = malloc(SCE_GXM_MINIMUM_CONTEXT_HOST_MEM_SIZE);
    cp.hostMemSize = SCE_GXM_MINIMUM_CONTEXT_HOST_MEM_SIZE;
    cp.vdmRingBufferMem = vdm; cp.vdmRingBufferMemSize = SCE_GXM_DEFAULT_VDM_RING_BUFFER_SIZE;
    cp.vertexRingBufferMem = vtx; cp.vertexRingBufferMemSize = SCE_GXM_DEFAULT_VERTEX_RING_BUFFER_SIZE;
    cp.fragmentRingBufferMem = frag; cp.fragmentRingBufferMemSize = SCE_GXM_DEFAULT_FRAGMENT_RING_BUFFER_SIZE;
    cp.fragmentUsseRingBufferMem = frag_usse; cp.fragmentUsseRingBufferMemSize = SCE_GXM_DEFAULT_FRAGMENT_USSE_RING_BUFFER_SIZE;
    cp.fragmentUsseRingBufferOffset = frag_usse_off;
    if (!cp.hostMem) { setup_fail("context host memory", 0); g.broken = 1; return; }
    r = sceGxmCreateContext(&cp, &g.ctx);
    if (r < 0) { setup_fail("sceGxmCreateContext", r); g.broken = 1; return; }

    SceGxmRenderTargetParams rp;
    memset(&rp, 0, sizeof rp);
    rp.width = W; rp.height = H; rp.scenesPerFrame = (unsigned short)(g.cfg.main_scenes_per_frame ? g.cfg.main_scenes_per_frame : 4u); rp.multisampleMode = SCE_GXM_MULTISAMPLE_NONE; rp.driverMemBlock = -1;
    r = sceGxmCreateRenderTarget(&rp, &g.rt_main);
    if (r < 0) { setup_fail("sceGxmCreateRenderTarget (main)", r); g.broken = 1; return; }
    for (int i = 0; i < NBUF; i++) {
        g.color[i] = gpu_alloc(SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, 4u * W * H, SCE_GXM_MEMORY_ATTRIB_RW);
        if (!g.color[i]) { g.broken = 1; return; }
        r = sceGxmColorSurfaceInit(&g.surf[i], SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR, SCE_GXM_COLOR_SURFACE_SCALE_NONE,
                                   SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, W, H, W, g.color[i]);
        if (r < 0) { setup_fail("sceGxmColorSurfaceInit", r); g.broken = 1; return; }
        r = sceGxmSyncObjectCreate(&g.sync[i]);
        if (r < 0) { setup_fail("sceGxmSyncObjectCreate", r); g.broken = 1; return; }
    }
    unsigned dw = ALIGN(W, SCE_GXM_TILE_SIZEX), dh = ALIGN(H, SCE_GXM_TILE_SIZEY);
    g.depth_mem = gpu_alloc(SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, 4u * dw * dh, SCE_GXM_MEMORY_ATTRIB_RW);
    if (!g.depth_mem) { g.broken = 1; return; }
    r = sceGxmDepthStencilSurfaceInit(&g.ds_main, SCE_GXM_DEPTH_STENCIL_FORMAT_S8D24, SCE_GXM_DEPTH_STENCIL_SURFACE_TILED, dw, g.depth_mem, NULL);
    if (r < 0) { setup_fail("sceGxmDepthStencilSurfaceInit", r); g.broken = 1; return; }
    sceGxmDepthStencilSurfaceSetBackgroundDepth(&g.ds_main, 1.0f);
    sceGxmDepthStencilSurfaceSetForceLoadMode(&g.ds_main, SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_DISABLED);
    sceGxmDepthStencilSurfaceSetForceStoreMode(&g.ds_main, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_DISABLED);

    unsigned buf_size = 1024 * 1024, vusse_size = 1024 * 1024, fusse_size = 1024 * 1024, vusse_off, fusse_off;
    mst.pbuf = buf_size; mst.vusse = vusse_size; mst.fusse = fusse_size;
    void *pbuf = gpu_alloc(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, buf_size, SCE_GXM_MEMORY_ATTRIB_READ);
    void *pvusse = usse_alloc(vusse_size, &vusse_off, 0);
    void *pfusse = usse_alloc(fusse_size, &fusse_off, 1);
    if (!pbuf || !pvusse || !pfusse) { g.broken = 1; return; }
    SceGxmShaderPatcherParams pp;
    memset(&pp, 0, sizeof pp);
    pp.hostAllocCallback = patcher_alloc; pp.hostFreeCallback = patcher_free;
    pp.bufferMem = pbuf; pp.bufferMemSize = buf_size;
    pp.vertexUsseMem = pvusse; pp.vertexUsseMemSize = vusse_size; pp.vertexUsseOffset = vusse_off;
    pp.fragmentUsseMem = pfusse; pp.fragmentUsseMemSize = fusse_size; pp.fragmentUsseOffset = fusse_off;
    r = sceGxmShaderPatcherCreate(&pp, &g.patcher);
    if (r < 0) { setup_fail("sceGxmShaderPatcherCreate", r); g.broken = 1; return; }

    if (pool_init(g.cfg.pool_mb ? g.cfg.pool_mb : 40) < 0) { g.broken = 1; return; }
    g.ring_slice = ALIGN(g.cfg.ring_kb ? g.cfg.ring_kb * 1024u : 1024u * 1024u, 4096u);
    g.ring_ns = NBUF;
    if (sa2v_rq_up) { g.ring_ns = NBUF + 1u; g.ring_slice = ALIGN(g.ring_slice * 2u, 4096u); }   /* neon1: 3072 KB still refused 123 UP draws in Eternal Engine (log.txt frame 22598); slice x2 (2048 -> 4096 KB, +4 MB of ~70 MB free) */
    /* rq_up: one more slice (the producer records a frame ahead of the worker); the slice keeps its size, the total grows by one slice (the old "same total memory" shrink turned 2048 KB slices into 1536 KB and refused UP draws in Dry Lagoon) */
    g.ring = gpu_alloc(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, g.ring_slice * g.ring_ns, SCE_GXM_MEMORY_ATTRIB_READ);
    g.seq_idx = gpu_alloc(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, SEQ_MAX * 2u, SCE_GXM_MEMORY_ATTRIB_READ);
    g.zero_stream = gpu_alloc(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, SEQ_MAX * 16u, SCE_GXM_MEMORY_ATTRIB_READ);
    uint32_t *dummy = (uint32_t *)pool_alloc(256);
    if (!g.ring || !g.seq_idx || !g.zero_stream || !dummy) { g.broken = 1; return; }
    /* gpu_alloc zeroes this block; D3D9's missing vertex inputs are (0,0,0,1). */
    for (uint32_t i = 0; i < SEQ_MAX; i++) { g.seq_idx[i] = (uint16_t)i; g.zero_stream[i * 4 + 3] = 1.0f; }
    for (int i = 0; i < 64; i++) dummy[i] = 0xFF000000u;           /* D3D reads (0,0,0,1) from an unbound sampler */
    r = sceGxmTextureInitSwizzled(&g.dummy_tex, dummy, SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ARGB, 8, 8, 0);
    if (r < 0) { setup_fail("dummy texture", r); g.broken = 1; return; }
    {   /* stand-in for a texture whose allocation failed: opaque mid-grey, so the geometry stays visible (lit, unpatterned) instead of vanishing */
        uint32_t *fb = (uint32_t *)pool_alloc(256);
        if (fb) { for (int i = 0; i < 64; i++) fb[i] = 0xFF808080u; g.fb_ready = sceGxmTextureInitSwizzled(&g.fb_tex, fb, SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ARGB, 8, 8, 0) >= 0; g_fb_res.kind = SA2V_RES_TEXTURE; g_fb_res.live = 1; g_fb_res.usable = 1; g_fb_res.w = g_fb_res.h = 8; g_fb_res.pw = g_fb_res.ph = 8; g_fb_res.gen = 0xFFFFF0u; }
    }
    if (g.cfg.debug_white_tex) {
        uint32_t *white = (uint32_t *)pool_alloc(256);
        if (white) { for (int i = 0; i < 64; i++) white[i] = 0xFFFFFFFFu; sceGxmTextureInitSwizzled(&g.white_tex, white, SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ARGB, 8, 8, 0); }
    }

    /* clear programs (compiled once on the device, then cached like every other program) */
    g.clear_vs = internal_prog("sa2v_clear.vs", CLEAR_VS, 1, NULL, "aPosition");
    g.clear_fs = internal_prog("sa2v_clear.ps", CLEAR_FS, 0, "uColor", NULL);
    if (g.clear_vs && g.clear_fs) {
        SceGxmVertexAttribute ca = {0, 0, SCE_GXM_ATTRIBUTE_FORMAT_F32, 3, (unsigned short)sceGxmProgramParameterGetResourceIndex(g.clear_vs->inp[0])};
        SceGxmVertexStream cs = {12, SCE_GXM_INDEX_SOURCE_INDEX_16BIT};
        SceGxmBlendInfo none;
        memset(&none, 0, sizeof none);
        none.colorMask = SCE_GXM_COLOR_MASK_NONE; none.colorFunc = SCE_GXM_BLEND_FUNC_NONE; none.alphaFunc = SCE_GXM_BLEND_FUNC_NONE;
        if (GTRY(sceGxmShaderPatcherCreateVertexProgram(g.patcher, g.clear_vs->pid, &ca, 1, &cs, 1, &g.clear_vp)) < 0 ||
            GTRY(sceGxmShaderPatcherCreateFragmentProgram(g.patcher, g.clear_fs->pid, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, SCE_GXM_MULTISAMPLE_NONE, NULL, g.clear_vs->gxp, &g.clear_fp_rgba)) < 0 ||
            GTRY(sceGxmShaderPatcherCreateFragmentProgram(g.patcher, g.clear_fs->pid, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, SCE_GXM_MULTISAMPLE_NONE, &none, g.clear_vs->gxp, &g.clear_fp_none)) < 0)
            g.clear_vp = NULL;
    }
    if (!g.clear_vp) lg("clear programs unavailable: Clear() will be refused (copy sa2v_clear.* is generated into the cache on first run; needs libshacccg)");
    shk_take(); shark_down(); shk_give();
    g.ready = 1;
    lg("device ready: %d vertex programs reserved, ring %u KB x %u, pool %u pages", MAX_VPROG, g.ring_slice / 1024, g.ring_ns, g.pool.pages);
    {   /* MEMINIT (once, synchronous, also in the app's log): what GXM setup took from each memory kind */
        const FreeKB fk2 = free_kb(); char mb[400];
        snprintf(mb, sizeof mb, "MEMINIT GXM setup, free KB user/CDRAM/phycont: before %u/%u/%u, after sceGxmInitialize (parameter buffer %u KB) %u/%u/%u, "
                 "after all GXM buffers %u/%u/%u; GXM memblocks user %u KB (rings, UP ring %u KB x %d, patcher %u+%u+%u KB), CDRAM %u KB (pool %u KB, display+depth)",
                 fk0.user, fk0.cdram, fk0.phycont, mst.pb_kb, fk1.user, fk1.cdram, fk1.phycont, fk2.user, fk2.cdram, fk2.phycont,
                 mst.user_bytes >> 10, g.ring_slice >> 10, NBUF, mst.pbuf >> 10, mst.vusse >> 10, mst.fusse >> 10, mst.cdram_bytes >> 10, (g.pool.pages * 4096u) >> 10);
        lg("%s", mb);
        if (g.cfg.gpustat_sink) g.cfg.gpustat_sink(mb);
    }
    lg("switches: ps_cheap %d, gpustat_every %u, rt_tiled %d, scene_merge %d, depth_keep %d, main_scenes_per_frame %u, rt_scenes_per_frame %u, diag_half_res %d, finish %d, rt_finish %d, pipe_any_prim %d, mask_res %u, mask_fmt8 %d, ps_nopow %d, shark_opt %d/%d, bb_alpha %d, var_preload %d, io_async %d, var_async %d, var_compile_max %d, shd_prefetch %d",
       sa2v_gfx_ps_cheap, g.cfg.gpustat_every, g.cfg.rt_tiled, g.cfg.scene_merge, g.cfg.depth_keep, g.cfg.main_scenes_per_frame ? g.cfg.main_scenes_per_frame : 4u,
       g.cfg.rt_scenes_per_frame ? g.cfg.rt_scenes_per_frame : 1u, g.cfg.diag_half_res, g.cfg.finish_each_frame, g.cfg.rt_finish, g.cfg.pipe_any_prim,
       g.cfg.mask_res, g.cfg.mask_fmt8, g.cfg.ps_nopow, g.cfg.shark_opt, g.cfg.shark_fast, g.cfg.bb_alpha, g.cfg.var_preload, g.cfg.io_async, g.cfg.var_async, g.cfg.var_compile_max, g.cfg.shd_prefetch);
}

extern int sa2v_diag_quads;     /* the D3D9 front end's QUADDIAG (runtime/d3d9/sa2v_d3d9.c) follows log_ui_draws */
static uint32_t spf_now(void) { return now32(); }
/* the prefetch waits while the game reads or opens files (sa2v_files.c counters): it must never slow the game's own loads */
extern volatile uint32_t sa2v_game_io_seq __attribute__((weak));
extern volatile int32_t sa2v_game_io_busy __attribute__((weak));
static uint32_t spf_gate_waits;
/* final-menuret r6 (Vita final1205i): while the reward UI runs, its song streams from the card on the CRI file thread and every
 * prefetch read sits in the same card queue: the song's 16 KB reads took 80-165 ms (READT slow #193-#205, 150-158 s) until the
 * prefetch thread finished (~159 s, after which they are back under 20 ms), and the shop close's descriptor close waited 114.9 ms
 * behind them (CLOSESLOW 156.130). 1205e passed (18.4 ms) because its prefetch had just finished (SHDPF "thread done" at 155.319,
 * the close at 155.972). The prefetch now waits while the shop is open. */
extern int sa2v_shop_game_is_open __attribute__((weak));
static uint32_t spf_hold_waits;
static void spf_gate(void) {
    while (&sa2v_shop_game_is_open && sa2v_shop_game_is_open) { spf_hold_waits++; sceKernelDelayThread(50000); }
    if (!&sa2v_game_io_seq || !&sa2v_game_io_busy) return;
    /* read only in a quiet window: no game open / stat / list / read in flight and none started for 100 ms. At most ~10 s per
     * file, then read it anyway (a file not read yet is still read on demand by read_file, as with shd_prefetch=0) */
    uint32_t s0 = sa2v_game_io_seq; int quiet = 0;
    for (int i = 0; i < 500 && quiet < 5; i++) {
        sceKernelDelayThread(20000);
        const uint32_t s1 = sa2v_game_io_seq;
        if (sa2v_game_io_busy == 0 && s1 == s0) quiet++; else { quiet = 0; spf_gate_waits++; }
        s0 = s1;
    }
}
static int spf_thread(SceSize a, void *arg) {
    (void)a; (void)arg;
    spf_fill_gate = spf_gate;
    char path[200]; snprintf(path, sizeof path, "%s/shd_prefetch.txt", g.cfg.cache_dir);
    char *txt = (char *)read_file_raw(path, NULL);
    int nl = 0; for (const char *q = txt; q && *q; q++) nl += *q == '\n';
    if (spf_init(&spf, nl + 1) == 0 && txt) spf_add_list(&spf, g.cfg.cache_dir, txt);
    free(txt);
    spf_publish(&spf);                              /* lookups start (an empty table when there is no list yet: learning only) */
    /* shd_bundle: one ~1 MB read serves every file it holds (no gate: one read at boot instead of ~590 opens) */
    char bp[200]; spb_path(bp, sizeof bp);
    const uint32_t b0 = spf_now(); unsigned bn = 0;
    uint8_t *bb = spf.n ? read_file_raw(bp, &bn) : NULL;   /* kept for the whole run: ready entries point into it */
    const int applied = bb ? spf_bundle_apply(&spf, g.cfg.cache_dir, bb, bn) : 0;
    if (bb && applied >= 0) spb_on_card = 1;
    const uint32_t bus = spf_now() - b0;
    spf_fill(&spf, read_file_raw, spf_now);
    lg("shd_prefetch: %d files listed, %u read (%u KB), %u absent in %.1f ms on the prefetch thread (%u waits for game file I/O, %u x 50 ms held while the shop was open)", spf.n, spf.ready, spf.bytes >> 10, spf.absent, spf.us / 1000.0, spf_gate_waits, spf_hold_waits);
    lg("shd_bundle: %s (%u KB) applied %d of %d listed files in %.1f ms", bb ? (applied >= 0 ? "read" : "BAD, ignored") : "none", bn >> 10, applied, spf.n, bus / 1000.0);
    if (applied < 0) { free(bb); bb = NULL; }
    /* every listed file served (or known absent): if some were read one by one, write a new bundle (tmp + rename), then drop it again
     * if a listed file was rewritten while we built it */
    if ((int)(spf.ready + spf.absent) > (applied > 0 ? applied : 0)) {
        const uint32_t seq0 = spf_inval_seq; __sync_synchronize();
        unsigned len = 0; uint8_t *nb = spf_bundle_build(&spf, g.cfg.cache_dir, &len);
        if (nb) {
            if (spf_fill_gate) spf_fill_gate();
            char tp[200]; snprintf(tp, sizeof tp, "%s/shd_bundle.tmp", g.cfg.cache_dir);
            const uint32_t w0 = spf_now();
            SceUID fd = sceIoOpen(tp, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0777);
            int ok = 0;
            if (fd >= 0) { ok = sceIoWrite(fd, nb, len) == (int)len; sceIoClose(fd); }
            if (ok) { spb_on_card = 0; sceIoRemove(bp); ok = sceIoRename(tp, bp) >= 0; }
            if (ok) { spb_on_card = 1; __sync_synchronize(); if (spf_inval_seq != seq0) { spb_on_card = 0; sceIoRemove(bp); ok = 2; } }
            lg("shd_bundle: wrote %u KB (%s) in %.1f ms", len >> 10, ok == 1 ? "ok" : ok == 2 ? "dropped: a listed file changed meanwhile" : "FAILED", (spf_now() - w0) / 1000.0);
            free(nb);
        }
    }
    sceKernelExitDeleteThread(0);
    return 0;
}
static void spf_start(void) {
    static int started;
    if (!g.cfg.shd_prefetch || started) return;
    started = 1;
    const SceUID t = sceKernelCreateThread("sa2v_shdpf", spf_thread, 190, 0x4000, 0, 0x60000, NULL);   /* low priority, cores 1-2 only (never core 0) */
    if (t < 0 || sceKernelStartThread(t, 0, NULL) < 0) { lg_now("shd_prefetch: thread unavailable (0x%08X): synchronous reads", (unsigned)t); spf_publish(&spf); }
}
/* ---- shd_stage: the game thread's stage-load hook (native/sa2v_menu.c, the stage load loop 0x428740; main.c wires it with shd_stage=1).
 * enter (each loop entry): play ends; in a stage load (GameMode 4) of a new level: append the last level's learned names to
 * <cache>/shd_stage.txt (one write), build the table of the new level's names and start one fill thread (cores 1-2).
 * leave (each loop exit): wait for the fill (<= 4 s: the loading screen is still up), then play counts hits / misses / learning. */
static int sst_fill_thread(SceSize a, void *arg) {
    (void)a; (void)arg;
    spf_fill(&sst_tab, read_file_raw, spf_now);
    __sync_synchronize(); sst_filling = 0;
    return sceKernelExitDeleteThread(0);
}
static void sst_flush(void) {   /* game thread, inside a stage load */
    if (sst_l.level < 0 || sst_l.flushed >= sst_l.n) return;
    static char buf[SST_MAX_LEARN * (SST_NAME + 8)];
    sst_acquire();
    const unsigned n = sst_flush_lines(&sst_l, sst_txt, sst_txt_n, buf, sizeof buf);
    sst_release();
    if (!n) return;
    char path[200]; snprintf(path, sizeof path, "%s/shd_stage.txt", g.cfg.cache_dir);
    const uint32_t t0 = now32();
    SceUID fd = sceIoOpen(path, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_APPEND, 0777);
    int ok = 0;
    if (fd >= 0) { ok = sceIoWrite(fd, buf, n) == (int)n; sceIoClose(fd); }
    char *nt = realloc(sst_txt, sst_txt_n + n + 1);   /* the RAM copy follows the file */
    if (nt) { memcpy(nt + sst_txt_n, buf, n); sst_txt_n += n; nt[sst_txt_n] = 0; sst_txt = nt; }
    lg("SHDSTAGE level %d: %u B of new names appended to shd_stage.txt in %.1f ms (%s)", sst_l.level, n, (now32() - t0) / 1000.0, ok ? "ok" : "FAILED");
}
static void sst_free_table(void) {
    if (sst_tab.e) for (int i = 0; i < sst_tab.cap; i++) free(sst_tab.e[i].data);
    free(sst_tab.e); free(sst_tab.order);
    memset(&sst_tab, 0, sizeof sst_tab);
}
void sa2v_gxm_shd_stage_hook(int enter, int level, uint32_t mode) {
    if (!sa2v_gxm_shd_stage || !g.ready) return;
    if (enter) {
        if (sst_playing) {
            sst_playing = 0;
            if (sst_hits || sst_miss) lg("SHDSTAGE level %d play: %u hits, %u misses (%.1f ms of render-thread reads), %d names learned (%u did not fit)",
               sst_level, sst_hits, sst_miss, sst_miss_ms_x10 / 10.0, sst_l.n, sst_l.dropped);
        }
        if ((mode != 4u && mode != 5u) || level < 0) return;   /* stage loads run in GameMode 4 and 5 (LOADING "stage loop 1" lines, pt1205j logs) */
        if (level == sst_level && sst_tab.published) { sst_flush(); return; }   /* the same level again (restart): the table is still in RAM */
        const uint32_t t0 = now32();
        sst_flush();
        if (!sst_txt_read) {   /* once per boot, inside the first stage load */
            char path[200]; snprintf(path, sizeof path, "%s/shd_stage.txt", g.cfg.cache_dir);
            unsigned n = 0; uint8_t *b = read_file_raw(path, &n);
            sst_txt_n = 0; sst_txt_read = 1;
            if (b && (sst_txt = malloc(n + 1)) != NULL) { memcpy(sst_txt, b, n + 1); sst_txt_n = n; }   /* malloc'd: sst_flush reallocs it */
            free(b);
        }
        for (int k = 0; sst_filling && k < 4000; k++) sceKernelDelayThread(1000);   /* the previous level's fill (only if a load was cut short) */
        sst_acquire();
        sst_free_table();
        sst_names_for(sst_txt, sst_txt_n, level, &sst_pick);
        if (sst_pick.n && spf_init(&sst_tab, sst_pick.n) == 0) {
            /* Wave 46: prioritize vs_fold (.vs.f) & ps_ivar (.ps.j) first inside shd_stage */
            for (int pass = 0; pass < 2; pass++) {
                for (int i = 0; i < sst_pick.n; i++) {
                    const int is_hot = (strstr(sst_pick.name[i], ".vs.f") != NULL || strstr(sst_pick.name[i], ".ps.j") != NULL);
                    if ((pass == 0) != is_hot) continue;
                    char p[SPF_PATH + 8]; snprintf(p, sizeof p, "%s/%s", g.cfg.cache_dir, sst_pick.name[i]); spf_add(&sst_tab, p);
                }
            }
            spf_publish(&sst_tab);
        }
        sst_learn_reset(&sst_l, level);
        sst_level = level; sst_hits = sst_miss = sst_miss_ms_x10 = 0; sst_logged = 0; sst_waited_us = 0;
        sst_release();
        sst_t_build = now32();
        if (sst_tab.published) {
            sst_filling = 1; __sync_synchronize();
            const SceUID t = sceKernelCreateThread("sa2v_shdstage", sst_fill_thread, 162, 0x4000, 0, 0x60000, NULL);   /* Wave 46: prio 162 (below CRI 161), cores 1-2 */
            if (t < 0 || sceKernelStartThread(t, 0, NULL) < 0) { sst_filling = 0; lg("SHDSTAGE: fill thread unavailable (0x%08X): misses read as before", (unsigned)t); }
        }
        lg("SHDSTAGE level %d load: %d files listed (list %u B), setup %.1f ms", level, sst_pick.n, sst_txt_n, (now32() - t0) / 1000.0);
        return;
    }
    if (level != sst_level || (mode != 4u && mode != 5u)) return;
    const uint32_t w0 = now32();
    for (int k = 0; sst_filling && k < 500; k++) sceKernelDelayThread(1000);   /* Wave 46: cap load-end wait to 0.5 s (hot vs_fold/ps_ivar preloaded async) */
    sst_waited_us += now32() - w0;
    sst_playing = 1;
    if (!sst_logged && sst_tab.published && sst_tab.done) {
        sst_logged = 1;
        lg("SHDSTAGE level %d ready: %u files read (%u KB), %u absent, %.1f ms reading inside the load, %.1f ms waited at the load end",
           level, sst_tab.ready, sst_tab.bytes >> 10, sst_tab.absent, sst_tab.us / 1000.0, sst_waited_us / 1000.0);
    } else if (!sst_logged && sst_filling) lg("SHDSTAGE level %d: fill still running after the load (%.0f ms waited): late files read as before", level, sst_waited_us / 1000.0);
}
static void be_device_create(void *c, const sa2v_gfx_device_desc *d) { (void)c; g.res_epoch++; if (g.cfg.log_ui_draws) sa2v_diag_quads = 1; device_init(d); spf_start(); }   /* after device_init: gxm.log is open */
static void be_device_reset(void *c, const sa2v_gfx_device_desc *d);

/* ---------------------------------------------------------------------------------------- targets and scenes */
/* run.cfg mask_border= (sa2v_gxm_util.h "shadow-mask BORDER emulation"): 1 (default) = a render target that draws sample with
 * D3DTADDRESS_BORDER (the projected-shadow masks) gets its outermost texel ring cleared to 0 at the end of each of its scenes, so
 * the CLAMP the backend has to use returns 0 (= border colour 0, no shadow) outside [0,1] as D3D does; 0 = old behaviour (edge
 * texel smeared over every receiver beyond it); 2 = old behaviour + MASKEDGE readback: each such mask's edge ring is read back
 * before the slot is drawn again (its previous contents) and the GPUSTAT SHADOWMASK line counts masks with shadow on the edge. */
int sa2v_gfx_mask_border = 1;
static int emit_clear(const Tgt *t, int want_c, int want_z, uint32_t color, float z, uint32_t nrects, const sa2v_gfx_rect *rects);
static void mask_ring_clear(void) {
    if (sa2v_gfx_mask_border != 1 || gs_draws == 0 || !g.scene_tgt.is_rt || g.scene_tgt.rtidx < 0 || g.scene_tgt.rtidx >= g.nrt || !g.rts[g.scene_tgt.rtidx].border0 || !g.clear_vp) return;
    Tgt t = g.scene_tgt; t.sx = t.sy = 1.0f;       /* rects in GXM surface pixels: exactly one texel also on a mask_res surface */
    sa2v_gxm_irect q[4]; sa2v_gfx_rect rc[4];
    if (!sa2v_gxm_border_ring(t.w, t.h, q)) return;
    for (int i = 0; i < 4; i++) { rc[i].left = q[i].left; rc[i].top = q[i].top; rc[i].right = q[i].right; rc[i].bottom = q[i].bottom; }
    const uint32_t keep = gs_draws;                /* the EMPTY check counts the game's clear + draws only */
    if (emit_clear(&t, 1, 0, 0x00000000u, 1.0f, 4, rc) == 0) gw.ring_clr++;
    gs_draws = keep;
}
/* mask_border=2: shadow texels on the edge ring of slot o's previous contents (linear surfaces only; GPU may still be one frame
 * behind, so this is the newest finished-or-pending mask: a statistic, never used for rendering) */
static void mask_edge_check(const RtObj *o) {
    if (sa2v_gfx_mask_border != 2 || !o->border0 || !o->cmem) return;
    if (o->tiled) { gw.edge_tiled++; return; }
    const uint32_t n = sa2v_gxm_edge_count((const uint8_t *)o->cmem, o->w, o->h, o->w, o->fmt8 ? 1u : 4u);
    gw.edge_chk++;
    if (n) { gw.edge_hit++; if (n > gw.edge_max) gw.edge_max = n; }
}
/* GPUTIMER (run.cfg gpu_timer=1, default 0 = off, nothing below runs): exact GPU time per scene from GXM fragment notifications.
 * Each scene's sceGxmEndScene carries a notification (a word of the notification region, value = sequence number); the sa2v_gputime
 * thread waits on them in submission order (one context runs in order) and timestamps each on wake. A scene's GPU time =
 * done - max(previous scene done, this scene's EndScene return): fragment work of a scene cannot start before its EndScene.
 * Wake latency (thread priority 64, cores 1-2) makes a "done" late by a few us; consecutive scenes cancel it out. Split: render-target
 * scenes (the shadow masks) vs back-buffer scenes; plus the GPU idle between scenes. One GPUSTAT GPUTIMER line per window. */
int sa2v_gfx_gpu_timer;
#define GT_N 64u
#define GT_BASE 256u                               /* notification-region words GT_BASE.. (512 words; nothing else here uses the region) */
static struct { uint32_t end_us; uint32_t kind; } gt_q[GT_N];
static volatile uint32_t gt_head, gt_tail;         /* head: render thread only; tail: sa2v_gputime only */
static volatile unsigned int *gt_reg;
static SceUID gt_sema = -1;
static volatile uint32_t gt_busy[2], gt_n[2], gt_idle, gt_drop, gt_late;   /* cumulative: [0] back buffer, [1] render target; us */
static int gt_thread(SceSize a, void *b) {
    (void)a; (void)b;
    uint32_t prev = 0; int have = 0;
    for (;;) {
        if (sceKernelWaitSema(gt_sema, 1, NULL) < 0) return 0;
        const uint32_t i = gt_tail, s = i % GT_N;
        SceGxmNotification n = { (volatile unsigned int *)&gt_reg[GT_BASE + s], i + 1u };
        sceGxmNotificationWait(&n);
        const uint32_t done = now32(), e = gt_q[s].end_us, k = gt_q[s].kind & 1u;
        uint32_t st = e;
        if (have && (int32_t)(prev - e) > 0) st = prev;
        else if (have) { gt_idle += e - prev; }
        if ((int32_t)(done - st) >= 0) { gt_busy[k] += done - st; gt_n[k]++; } else gt_late++;
        prev = done; have = 1;
        __sync_synchronize();
        gt_tail = i + 1u;
    }
}
uint32_t sa2v_gfx_gpu_busy_us(void) { return gt_busy[0] + gt_busy[1]; }   /* cumulative exact GPU busy us (gpu_timer=1; else 0): run.cfg tele_tour (main.c) */
/* ---- GPU switch-off profile (run.cfg gpuprof=1, needs gpu_timer=1; Jast 2026-12-04 "let's properly investigate the gpu"). Retail Vitas have no
 * per-draw GPU timing, so this measures the GPU cost of each of the busiest shaders by leaving its draws out: during gpuprof_learn frames before
 * gpuprof_start it counts draws per pixel shader (gpuprof_vs=1: per vertex shader), takes the GP_K busiest, then cycles segments of gpuprof_seg
 * frames: baseline, skip #1, baseline-free skip #2, ... (gpuprof_rounds times), timing each segment with the exact GPU timer (first GP_SETTLE
 * frames of a segment not counted). Skipping a draw also removes its depth writes, so later draws behind it may cost more: the delta is that
 * shader's cost including what it hides. The picture on screen is wrong while it runs (test runs only). One GPUPROF table at the end. */
int sa2v_gfx_gpuprof, sa2v_gfx_gpuprof_vs, sa2v_gfx_gpuprof_start = 2400, sa2v_gfx_gpuprof_seg = 90, sa2v_gfx_gpuprof_rounds = 3, sa2v_gfx_gpuprof_learn = 300;
#define GP_K 10
#define GP_SETTLE 15u
static struct { int state; const void *skip; uint32_t seg_i, seg_f0, b0, f0;
    struct { const void *s; char hash[13]; uint32_t d; } tab[192]; int ntab;
    struct { const void *s; char hash[13]; uint32_t d, skipped; double us; uint32_t frames; } c[GP_K + 1]; int nc; } gp;
static inline int gp_draw(const void *k, const char *hash) {   /* 1 = leave this draw out */
    if (gp.state == 1) {
        for (int i = 0; i < gp.ntab; i++) if (gp.tab[i].s == k) { gp.tab[i].d++; return 0; }
        if (gp.ntab < 192) { gp.tab[gp.ntab].s = k; snprintf(gp.tab[gp.ntab].hash, 13, "%s", hash); gp.tab[gp.ntab++].d = 1; }
        return 0;
    }
    if (gp.state == 2 && gp.skip && k == gp.skip) { gp.c[gp.seg_i % (uint32_t)gp.nc].skipped++; return 1; }
    return 0;
}
static void gp_frame(void) {
    if (!sa2v_gfx_gpuprof || gp.state == 3) return;
    const uint32_t f = g.frame, st = (uint32_t)sa2v_gfx_gpuprof_start, seg = sa2v_gfx_gpuprof_seg > 30 ? (uint32_t)sa2v_gfx_gpuprof_seg : 30u;
    if (gp.state == 0) { if (f + (uint32_t)sa2v_gfx_gpuprof_learn >= st) { gp.state = 1; lg("GPUPROF learning draws per %s shader from frame %u", sa2v_gfx_gpuprof_vs ? "vertex" : "pixel", f); } return; }
    if (gp.state == 1) {
        if (f < st) return;
        gp.nc = 1; gp.c[0].s = NULL; snprintf(gp.c[0].hash, 13, "baseline");
        for (int k = 0; k < GP_K; k++) {   /* the busiest remaining entry */
            int bi = -1; for (int i = 0; i < gp.ntab; i++) if (gp.tab[i].s && (bi < 0 || gp.tab[i].d > gp.tab[bi].d)) bi = i;
            if (bi < 0) break;
            gp.c[gp.nc].s = gp.tab[bi].s; memcpy(gp.c[gp.nc].hash, gp.tab[bi].hash, 13); gp.c[gp.nc].d = gp.tab[bi].d; gp.nc++; gp.tab[bi].s = NULL;
        }
        gp.state = 2; gp.seg_i = 0; gp.seg_f0 = f; gp.skip = NULL;
        lg("GPUPROF start frame %u: %d shaders, segments of %u frames x %d rounds", f, gp.nc - 1, seg, sa2v_gfx_gpuprof_rounds);
        return;
    }
    const uint32_t in = f - gp.seg_f0;
    if (in == GP_SETTLE) { gp.b0 = gt_busy[0] + gt_busy[1]; gp.f0 = f; }
    if (in < seg) return;
    { const uint32_t k = gp.seg_i % (uint32_t)gp.nc; gp.c[k].us += (double)(uint32_t)(gt_busy[0] + gt_busy[1] - gp.b0); gp.c[k].frames += f - gp.f0; }
    gp.seg_i++; gp.seg_f0 = f;
    if (gp.seg_i >= (uint32_t)gp.nc * (uint32_t)(sa2v_gfx_gpuprof_rounds > 0 ? sa2v_gfx_gpuprof_rounds : 1)) {
        gp.state = 3; gp.skip = NULL;
        const double base = gp.c[0].frames ? gp.c[0].us / gp.c[0].frames / 1000.0 : 0.0;
        const uint32_t lf = (uint32_t)(sa2v_gfx_gpuprof_learn > 0 ? sa2v_gfx_gpuprof_learn : 1);
        lg("GPUPROF result (%s shaders; GPU busy ms per frame with that shader's draws left out; saving = baseline - that):", sa2v_gfx_gpuprof_vs ? "vertex" : "pixel");
        for (int k = 0; k < gp.nc; k++) {
            const double ms = gp.c[k].frames ? gp.c[k].us / gp.c[k].frames / 1000.0 : 0.0;
            lg("GPUPROF %2d %-12s draws/frame %6.1f  gpu %6.2f ms  saving %+6.2f ms (%5.1f %%)  frames %u", k, gp.c[k].hash, (double)gp.c[k].d / lf, ms, k ? base - ms : 0.0, k && base > 0 ? 100.0 * (base - ms) / base : 0.0, gp.c[k].frames);
        }
        return;
    }
    gp.skip = gp.c[gp.seg_i % (uint32_t)gp.nc].s;
}
static const SceGxmNotification *gt_begin(SceGxmNotification *n) {
    if (!sa2v_gfx_gpu_timer) return NULL;
    if (gt_sema < 0) {
        static int tried;
        if (tried) return NULL;
        tried = 1;
        gt_reg = sceGxmGetNotificationRegion();
        gt_sema = sceKernelCreateSema("sa2v_gputime", 0, 0, (int)GT_N, NULL);
        const SceUID th = gt_sema >= 0 && gt_reg ? sceKernelCreateThread("sa2v_gputime", gt_thread, 64, 0x2000, 0, 0x60000, NULL) : -1;
        if (th < 0 || sceKernelStartThread(th, 0, NULL) < 0) { lg_now("GPUTIMER unavailable (sema 0x%x thread 0x%x)", (unsigned)gt_sema, (unsigned)th); gt_sema = -1; return NULL; }
        lg_now("GPUTIMER on: notification words %u..%u", GT_BASE, GT_BASE + GT_N - 1u);
    }
    const uint32_t h = gt_head;
    if (h - gt_tail >= GT_N) { gt_drop++; return NULL; }
    const uint32_t s = h % GT_N;
    gt_reg[GT_BASE + s] = 0;
    n->address = (volatile unsigned int *)&gt_reg[GT_BASE + s]; n->value = h + 1u;
    return n;
}
static void gt_queued(uint32_t end_us, int rt) {
    const uint32_t h = gt_head, s = h % GT_N;
    gt_q[s].end_us = end_us; gt_q[s].kind = rt ? 1u : 0u;
    __sync_synchronize();
    gt_head = h + 1u;
    sceKernelSignalSema(gt_sema, 1);
}
static void scene_end(void) {
    if (!g.scene_open) return;
    mask_ring_clear();
    uint32_t save_fn = sa2v_cur_fn;
    sa2v_cur_fn = 0xFD0015u;                       /* profiler: inside sceGxmEndScene (blocks when GXM's rings are full: GPU behind) */
    uint32_t t0 = now32();
    SceGxmNotification gtn; const SceGxmNotification *gtp = gt_begin(&gtn);
    GCHK(sceGxmEndScene(g.ctx, NULL, gtp));
    uint32_t t1 = now32(), dt = t1 - t0;
    if (gtp) gt_queued(t1, g.scene_tgt.is_rt);
    sa2v_cur_fn = save_fn;
    gw.end_us += dt; if (dt > gw.end_max) gw.end_max = dt;
    if (!gf_have_first) { gf_first_end = t1; gf_have_first = 1; }
    if (gs_draws <= 2) gw.tiny++;
    if (gs_draws > gw.max_draws) gw.max_draws = gs_draws;
    if (g.scene_tgt.is_rt && g.scene_tgt.rtidx >= 0 && g.scene_tgt.rtidx < g.nrt) { g.rts[g.scene_tgt.rtidx].wr_draws = gs_draws; }
    g.scene_open = 0;
    /* A render-target scene used to end with sceGxmFinish (the CPU waited for the GPU, twice per City Escape frame for the
     * shadow maps: most of Clear's 7 % in the stage profile). Not needed for correctness: scenes of one context are processed
     * in submission order and the backend samples textures only in fragment programs, so a later scene reads the finished
     * target (vitaGL renders to texture the same way). CPU-side reuse of the memory has its own frame delays (rt_reusable,
     * deferred frees). Config rt_finish=1 restores the wait. */
    if (g.scene_tgt.is_rt && g.cfg.rt_finish) gpu_finish();
}


/* st->rt[0] -> target description; 0 ok, -1 refused */
static int resolve_target(const sa2v_gfx_state *st, Tgt *t) {
    Res *r = res_get(st->rt[0]);
    if (!r || r->kind != SA2V_RES_SURFACE) return refuse(R_TARGET, "render target id %u is not a live surface", st->rt[0]);
    memset(t, 0, sizeof *t);
    if (st->rt[0] == g.backbuffer_id) { t->is_rt = 0; t->rtidx = -1; t->w = W; t->h = H; t->sx = g.sx; t->sy = g.sy; return 0; }
    Res *p = res_get(r->parent);
    if (p && p->kind == SA2V_RES_TEXTURE && p->is_rt && p->usable && p->rtidx >= 0 && r->level == 0) {
        /* the GXM surface may be smaller than the D3D texture (mask_res): viewport, scissor and clear rects scale by sx/sy */
        const RtObj *o = &g.rts[p->rtidx];
        t->is_rt = 1; t->rtidx = p->rtidx; t->w = o->w; t->h = o->h;
        t->sx = (float)o->w / (float)p->w; t->sy = (float)o->h / (float)p->h; return 0;
    }
    return refuse(R_TARGET, "surface %u is neither the back buffer nor level 0 of a usable render-target texture", st->rt[0]);
}

static void reset_tracking(void) {
    g.cur_vp = NULL; g.cur_fp = NULL; g.cur_vprog = g.cur_pprog = NULL; g.cur_vgen = g.cur_pgen = 0;
    memset(g.bound, 0, sizeof g.bound); g.bound_prog = NULL; g.bound_has_rt = 0;
    g.cur_zf = g.cur_zw = g.cur_cull = -1; g.vp_set = 0; g.clip_set = 0; g.cur_clip = 0;
    g.force_consts = 1;
}



static int emit_clear(const Tgt *t, int want_c, int want_z, uint32_t color, float z, uint32_t nrects, const sa2v_gfx_rect *rects);
static void shot_wait_buffer(int buf);
/* Open (or switch to) the GXM scene for target t. A D3D scene maps to several GXM scenes: one per target change. */
static int ensure_scene(const Tgt *t) {
    if (g.scene_open) {
        if (g.scene_tgt.is_rt == t->is_rt && g.scene_tgt.rtidx == t->rtidx) return 0;
        scene_end();
    }
    uint32_t save_fn = sa2v_cur_fn;
    sa2v_cur_fn = 0xFD0011u;
    SceGxmRenderTarget *rt; SceGxmColorSurface *cs; SceGxmDepthStencilSurface *ds; SceGxmSyncObject *fs;
    if (t->is_rt) { RtObj *o = &g.rts[t->rtidx]; mask_edge_check(o); rt = o->rt; cs = &o->surf; ds = &o->ds; fs = o->sync; o->last_use = g.frame + 1u; o->wr_frame = g.frame + 1u; o->wr_draws = 0; gf_rtn++; }
    /* every back-buffer scene of the frame carries the buffer's sync object. It used to be only the first one: the display
     * queue entry then waited for that first scene only (often just the Clear before the shadow-map passes), so with
     * finish=0 the buffer could be shown before the scene holding the real drawing had finished: late draws (title card,
     * lens flare, HUD, effects) flashed. The sync object also orders the scenes on this buffer. */
    else { shot_wait_buffer(g.back); rt = g.rt_main; cs = &g.surf[g.back]; ds = &g.ds_main; fs = g.sync[g.back]; }
    /* depth_keep: the frame's second and later back-buffer scenes continue with the depth the previous one stored */
    int depth_loaded = 0;
    if (!t->is_rt && g.cfg.depth_keep) {
        depth_loaded = g.back_scenes > 0;
        sceGxmDepthStencilSurfaceSetForceLoadMode(&g.ds_main, depth_loaded ? SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_ENABLED : SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_DISABLED);
        sceGxmDepthStencilSurfaceSetForceStoreMode(&g.ds_main, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
    }
    uint32_t t0 = now32();
    int r = sceGxmBeginScene(g.ctx, 0, rt, NULL, NULL, fs, cs, ds);
    { uint32_t dt = now32() - t0; gw.begin_us += dt; if (dt > gw.begin_max) gw.begin_max = dt; }
    if (r < 0) { sa2v_cur_fn = save_fn; gxm_fail("sceGxmBeginScene", r, __LINE__); return refuse(R_SCENE, "sceGxmBeginScene failed (0x%08X)", (unsigned)r); }
    g.scene_open = 1; g.scene_tgt = *t;
    if (!t->is_rt) { g.back_scenes++; gw.scenes_bb++; } else { gw.scenes_rt++; gf_rtmask |= 1u << (t->rtidx & 31); }
    gf_sc++; gs_draws = 0;
    g_stats.scenes++;
    if (g.cfg.log_draws > 1) lg("scene %u: %s %ux%u", g_stats.scenes, t->is_rt ? "render-target texture" : "back buffer", t->w, t->h);
    sceGxmSetCullMode(g.ctx, SCE_GXM_CULL_NONE);
    sceGxmSetFrontPolygonMode(g.ctx, SCE_GXM_POLYGON_MODE_TRIANGLE_FILL);
    sceGxmSetBackPolygonMode(g.ctx, SCE_GXM_POLYGON_MODE_TRIANGLE_FILL);
    g.cur_poly = 0; g.cur_plw = 0;
    sceGxmSetViewportEnable(g.ctx, SCE_GXM_VIEWPORT_ENABLED);
    sceGxmSetViewport(g.ctx, t->w * 0.5f, t->w * 0.5f, t->h * 0.5f, -(float)t->h * 0.5f, 0.0f, 1.0f);
    sceGxmSetRegionClip(g.ctx, SCE_GXM_REGION_CLIP_NONE, 0, 0, t->w - 1, t->h - 1);
    reset_tracking();
    g.scene_fresh = !depth_loaded;                 /* a loaded depth buffer is not at 1.0: a depth clear in it is not free */
    if (!t->is_rt && g.pend_clear) {               /* the back buffer's deferred Clear runs first in its scene */
        g.pend_clear = 0;
        emit_clear(t, g.pend_c, g.pend_z, g.pend_color, g.pend_zv, 0, NULL);
    }
    sa2v_cur_fn = save_fn;
    return 0;
}

static uint8_t *ring_alloc(uint32_t bytes) {
    uint32_t pos = ALIGN(g.ring_pos, 16u);
    if (pos + bytes > g.ring_slice) { g_stats.ring_overflows++; return NULL; }
    g.ring_pos = pos + bytes;
    return g.ring + (size_t)(g.frame % g.ring_ns) * g.ring_slice + pos;
}

static uint32_t vsf_gen = 1, psf_gen = 1;     /* register-file generations: bumped whenever a draw/clear sees VSF/PSF dirty bits */
static uint32_t vsf_hist[16][8], psf_hist[16][8];
static uint32_t vsf_hmin = 1, psf_hmin = 1;   /* Wave 8: earliest synced gen eligible for multi-gen ring OR */
static void be_begin_scene(void *c) { (void)c; g.d3d_scene = 1; g.force_consts = 1; }
static void be_end_scene(void *c) { (void)c; g.d3d_scene = 0; if (!g.cfg.scene_merge) scene_end(); }   /* scene_merge: the GXM scene stays open until a target change or Present */

/* Opt-in collector trace. The pickup strip can be submitted through either D3D's UP path or
 * its persistent vertex buffers; tracing only be_draw_up missed the latter. Inspect the already
 * validated source vertices before submission and log only small right-side HUD quads. */
static AI1 void trace_pickup_geometry(const sa2v_gfx_state *st, const sa2v_gfx_draw *d,
                                  const uint8_t *vertices, uint32_t stride,
                                  const void *indices, uint32_t index_format,
                                  uint32_t index_count, uint32_t vertex_limit, int indexed) {
    if (g.cfg.log_ui_draws < 2 || !vertices || stride < 12 || index_count > 64) return;
    float umin = 1.0e30f, vmin = 1.0e30f, umax = -1.0e30f, vmax = -1.0e30f;
    float zmin = 1.0e30f, zmax = -1.0e30f;
    const uint16_t *ix16 = index_format == SCE_GXM_INDEX_FORMAT_U16 ? (const uint16_t *)indices : NULL;
    const uint32_t *ix32 = index_format == SCE_GXM_INDEX_FORMAT_U32 ? (const uint32_t *)indices : NULL;
    if (indexed && !ix16 && !ix32) return;
    for (uint32_t i = 0; i < index_count; i++) {
        uint32_t vi = indexed ? (ix32 ? ix32[i] : ix16[i]) : i;
        if (vi >= vertex_limit) return;
        const uint8_t *p = vertices + (size_t)vi * stride;
        float x, y, z;
        memcpy(&x, p, 4); memcpy(&y, p + 4, 4); memcpy(&z, p + 8, 4);
        /* HUD sprites often sit at z ~= -11.8 in this game's x/z screen-space
         * encoding. Keep a finite range, but include those deeper collector
         * quads so the opt-in trace can identify the white item-slot texture. */
        if (!(z < -0.5f && z > -64.0f) || x != x || y != y || z != z) return;
        float u = x / z, v = y / z;
        if (u != u || v != v || u < 500.0f || u > 1000.0f || v < 370.0f || v > 545.0f) return;
        if (u < umin) umin = u;
        if (u > umax) umax = u;
        if (v < vmin) vmin = v;
        if (v > vmax) vmax = v;
        if (z < zmin) zmin = z;
        if (z > zmax) zmax = z;
    }
    if (umax - umin > 120.0f || vmax - vmin > 120.0f) return;
    static uint64_t seen[64]; static unsigned nseen;
    uint64_t key = ((uint64_t)st->tex[0] << 32) ^ ((uint64_t)(uint16_t)(umin * 2.0f) << 16) ^ (uint16_t)(vmin * 2.0f);
    unsigned i; for (i = 0; i < nseen && seen[i] != key; i++) {}
    if (i != nseen || nseen == 64) return;
    seen[nseen++] = key;
    Res *tr = res_get(st->tex[0]);
    lg("PICKUPDRAW frame %u fn %08x prim %u count %u path %s stride %u tex %u/%u/%u/%u/%u/%u/%u/%u tex0 %ux%u fmt %08x bounds %.1f,%.1f..%.1f,%.1f z %.3f..%.3f blend %u/%u/%u alpha %u/%u/%u depth %u/%u/%u cull %u",
       g.frame, sa2v_cur_fn, d->prim, d->prim_count, d->up ? "UP" : "VB", stride,
       st->tex[0], st->tex[1], st->tex[2], st->tex[3], st->tex[4], st->tex[5], st->tex[6], st->tex[7],
       tr ? tr->w : 0, tr ? tr->h : 0, tr ? tr->fmt : 0,
       umin, vmin, umax, vmax, zmin, zmax,
       st->rs[RS_ALPHABLEND], st->rs[RS_SRCBLEND], st->rs[RS_DESTBLEND],
       st->rs[RS_ALPHATEST], st->rs[RS_ALPHAFUNC], st->rs[RS_ALPHAREF],
       st->rs[RS_ZENABLE], st->rs[RS_ZWRITE], st->rs[RS_ZFUNC], st->rs[RS_CULL]);
}

/* ---------------------------------------------------------------------------------------- clear */
/* Draw the clear quad(s) into the open scene for t. A depth clear to 1.0 as the first thing in a scene is free: the depth
 * buffer is never loaded, every scene starts at the background depth 1.0. Returns -1 when something failed (counted). */
static int emit_clear(const Tgt *t, int want_c, int want_z, uint32_t color, float zin, uint32_t nrects_in, const sa2v_gfx_rect *rects) {
    float z = zin < 0.0f ? 0.0f : zin > 1.0f ? 1.0f : zin;
    if (want_z && g.scene_fresh && z == 1.0f && !(nrects_in && rects)) { want_z = 0; g_stats.clears_free_depth++; }
    if (!want_c && !want_z) return 0;
    uint32_t save_fn = sa2v_cur_fn;
    sa2v_cur_fn = 0xFD0012u;
    uint32_t nrects = nrects_in && rects ? nrects_in : 1;
    float col[4] = {((color >> 16) & 255) / 255.0f, ((color >> 8) & 255) / 255.0f, (color & 255) / 255.0f, ((color >> 24) & 255) / 255.0f};
    sceGxmSetViewport(g.ctx, t->w * 0.5f, t->w * 0.5f, t->h * 0.5f, -(float)t->h * 0.5f, 0.0f, 1.0f);
    sceGxmSetRegionClip(g.ctx, SCE_GXM_REGION_CLIP_NONE, 0, 0, t->w - 1, t->h - 1);
    sceGxmSetFrontDepthFunc(g.ctx, SCE_GXM_DEPTH_FUNC_ALWAYS); sceGxmSetBackDepthFunc(g.ctx, SCE_GXM_DEPTH_FUNC_ALWAYS);
    SceGxmDepthWriteMode wm = want_z ? SCE_GXM_DEPTH_WRITE_ENABLED : SCE_GXM_DEPTH_WRITE_DISABLED;
    sceGxmSetFrontDepthWriteEnable(g.ctx, wm); sceGxmSetBackDepthWriteEnable(g.ctx, wm);
    if (g.cur_poly) {   /* the clear quad is a filled fan */
        sceGxmSetFrontPolygonMode(g.ctx, SCE_GXM_POLYGON_MODE_TRIANGLE_FILL); sceGxmSetBackPolygonMode(g.ctx, SCE_GXM_POLYGON_MODE_TRIANGLE_FILL); g.cur_poly = 0;
    }
    sceGxmSetVertexProgram(g.ctx, g.clear_vp);
    sceGxmSetFragmentProgram(g.ctx, want_c ? g.clear_fp_rgba : g.clear_fp_none);
    int rc = 0;
    void *ub;
    int r = sceGxmReserveFragmentDefaultUniformBuffer(g.ctx, &ub);
    if (r < 0) { gxm_fail("sceGxmReserveFragmentDefaultUniformBuffer (clear)", r, __LINE__); rc = -1; }
    else if (GTRY(sceGxmSetUniformDataF(ub, g.clear_fs->ucp, 0, 4, col)) < 0) rc = -1;
    for (uint32_t i = 0; i < nrects && rc == 0; i++) {
        /* rects are in the game's pixels: the D3D size (GXM size / sx for a scaled mask surface, g.dw/g.dh for the back buffer) */
        float fw = t->is_rt ? (float)t->w / t->sx : (float)g.dw, fh = t->is_rt ? (float)t->h / t->sy : (float)g.dh;
        float x0 = 0, y0 = 0, x1 = fw, y1 = fh;
        if (nrects_in && rects) { x0 = (float)rects[i].left; y0 = (float)rects[i].top; x1 = (float)rects[i].right; y1 = (float)rects[i].bottom; }
        float nx0 = x0 / fw * 2.0f - 1.0f, nx1 = x1 / fw * 2.0f - 1.0f, ny0 = 1.0f - y0 / fh * 2.0f, ny1 = 1.0f - y1 / fh * 2.0f;
        float *q = (float *)ring_alloc(48);
        if (!q) { refuse(R_RING, "Clear quad"); rc = -1; break; }
        q[0] = nx0; q[1] = ny0; q[2] = z; q[3] = nx1; q[4] = ny0; q[5] = z; q[6] = nx1; q[7] = ny1; q[8] = z; q[9] = nx0; q[10] = ny1; q[11] = z;
        if (GTRY(sceGxmSetVertexStream(g.ctx, 0, q)) < 0) { rc = -1; break; }
        if (GTRY(sceGxmDraw(g.ctx, SCE_GXM_PRIMITIVE_TRIANGLE_FAN, SCE_GXM_INDEX_FORMAT_U16, g.seq_idx, 4)) < 0) { rc = -1; break; }
        gw.clear_quads++; gs_draws++; if (!(nrects_in && rects)) gw.clear_full++;
    }
    if (rc < 0) g_stats.refused_clears++;
    g.scene_fresh = 0;
    reset_tracking();
    sa2v_cur_fn = save_fn;
    return rc;
}

/* Clear. Profiler phases: 0xFD0010 Clear itself, 0xFD0011 opening a scene, 0xFD0012 clear quad, 0xFD0014 waiting for the GPU.
 * A full Clear of the back buffer while no back-buffer scene is open is deferred until that scene opens (or Present): a
 * frame that clears the back buffer and then renders shadow maps no longer opens a back-buffer scene just for the Clear. */
static void be_clear(void *c, const sa2v_gfx_state *st, const sa2v_gfx_clear *k) {
    (void)c;
    sa2v_cur_fn = 0xFD0010u;
    if (st->dirty) g.pc.valid = 0;                          /* the front end clears dirty after a Clear: the next draw cannot see these changes */
    g.pci.valid = 0;
    if (st->dirty & SA2V_DIRTY_VSF) { vsf_gen++; memcpy(vsf_hist[vsf_gen & 15u], st->vsf_dirty, 32); }
    if (st->dirty & SA2V_DIRTY_PSF) { psf_gen++; memcpy(psf_hist[psf_gen & 15u], st->psf_dirty, 32); }
    int want_c = (k->flags & 1u) != 0, want_z = (k->flags & 2u) != 0 && st->ds != 0;
    if (!want_c && !want_z) return;                         /* stencil-only clears have no effect here (no stencil) */
    if (!g.ready || g.broken) { g_stats.refused_clears++; refuse(R_DEVICE, "Clear: device not ready"); return; }
    if (!g.clear_vp) { g_stats.refused_clears++; refuse(R_CLEAR, "clear programs unavailable"); return; }
    Tgt t;
    if (resolve_target(st, &t) < 0) { g_stats.refused_clears++; return; }
    int full = !(k->nrects && k->rects);
    if (!t.is_rt && full && !g.cfg.no_defer_clear && !(g.scene_open && !g.scene_tgt.is_rt)) {
        if (!g.pend_clear) { g.pend_clear = 1; g.pend_c = 0; g.pend_z = 0; }
        if (want_c) { g.pend_c = 1; g.pend_color = k->color; }
        if (want_z) { g.pend_z = 1; g.pend_zv = k->z; }
        g_stats.clears++; g_stats.clears_deferred++;
        return;
    }
    if (ensure_scene(&t) < 0) { g_stats.refused_clears++; return; }
    if (emit_clear(&t, want_c, want_z, k->color, k->z, k->nrects, k->rects) == 0) g_stats.clears++;
}

/* ---------------------------------------------------------------------------------------- draws */
static int depth_func(uint32_t c) {
    switch (c) {
    case 1: return SCE_GXM_DEPTH_FUNC_NEVER; case 2: return SCE_GXM_DEPTH_FUNC_LESS; case 3: return SCE_GXM_DEPTH_FUNC_EQUAL;
    case 4: return SCE_GXM_DEPTH_FUNC_LESS_EQUAL; case 5: return SCE_GXM_DEPTH_FUNC_GREATER; case 6: return SCE_GXM_DEPTH_FUNC_NOT_EQUAL;
    case 7: return SCE_GXM_DEPTH_FUNC_GREATER_EQUAL; case 8: return SCE_GXM_DEPTH_FUNC_ALWAYS;
    }
    return -1;
}

/* Copy the D3D constant registers a program reads into its staging array. Returns 1 when anything changed. */
static int refresh_consts(Core *c, const float (*regs)[4]) {
    int changed = 0;
    for (int i = 0; i < c->map.nrange; i++) {
        int first = c->map.rng[i][0], cnt = c->map.rng[i][1], at = c->map.rng[i][2];
        if (!c->has_def) {
            const uint32_t *sa = (const uint32_t *)(const void *)(c->stage + 4 * at);
            const uint32_t *sb = (const uint32_t *)(const void *)regs[first];
            const unsigned nw = (unsigned)cnt * 4u;
            int diff = 0;
            for (unsigned q = 0; q < nw; q++) if (sa[q] != sb[q]) { diff = 1; break; }
            if (diff) { memcpy(c->stage + 4 * at, regs[first], (size_t)cnt * 16); changed = 1; }
        } else {
            for (int k = 0; k < cnt; k++) {
                if (c->isdef[at + k]) continue;
                if (!sa2v_w32_eq(c->stage + 4 * (at + k), regs[first + k], 4)) { memcpy(c->stage + 4 * (at + k), regs[first + k], 16); changed = 1; }
            }
        }
    }
    if (changed) c->gen++;
    return changed;
}

/* Only the registers the front end marked dirty in this draw (exact when the core was synced at the previous register
 * generation: every change since then is in these bits). Same result as refresh_consts, a few registers instead of all. */
static int refresh_dirty(Core *c, const float (*regs)[4], const uint32_t *dirty) {
    int changed = 0;
    for (int w = 0; w < 8; w++) {
        uint32_t bits = dirty[w];
        while (bits) {
            int b = __builtin_ctz(bits); bits &= bits - 1u;
            int reg = w * 32 + b, at = c->slot_of[reg];
            if (at < 0) continue;                                   /* unread here, or a def slot (never overwritten) */
            uint32_t *s = (uint32_t *)(c->stage + 4 * at), v[4];
            memcpy(v, regs[reg], 16);
            if ((s[0] ^ v[0]) | (s[1] ^ v[1]) | (s[2] ^ v[2]) | (s[3] ^ v[3])) { s[0] = v[0]; s[1] = v[1]; s[2] = v[2]; s[3] = v[3]; changed = 1; }
        }
    }
    if (changed) c->gen++;
    return changed;
}
/* Bring a program's staging copy up to the register file of generation `gen`. */
static void sync_consts(Core *c, const float (*regs)[4], const uint32_t *dirty, int dirty_now, uint32_t gen, const uint32_t (*hist)[8], uint32_t hmin) {
    if (c->synced == gen && !g.force_consts) return;
    if (!g.force_consts && c->incr_ok && !g.cfg.no_incr_consts) {
        if (dirty_now && c->synced + 1u == gen) { refresh_dirty(c, regs, dirty); g_stats.consts_incr++; c->synced = gen; return; }
        const uint32_t gap = gen - c->synced;
        if (gap > 0u && gap <= 16u && c->synced >= hmin) {
            uint32_t comb[8] = {0, 0, 0, 0, 0, 0, 0, 0};
            for (uint32_t k = c->synced + 1u; k != gen + 1u; k++) {
                const uint32_t *h = hist[k & 15u];
                for (int w = 0; w < 8; w++) comb[w] |= h[w];
            }
            refresh_dirty(c, regs, comb); g_stats.consts_incr++; c->synced = gen; return;
        }
    }
    refresh_consts(c, regs); g_stats.consts_full++;
    c->synced = gen;
}

static int upload_uniforms(Prog *p, int vertex) {
    void *ub;
    int r = vertex ? sceGxmReserveVertexDefaultUniformBuffer(g.ctx, &ub) : sceGxmReserveFragmentDefaultUniformBuffer(g.ctx, &ub);
    if (r < 0) { gxm_fail("sceGxmReserve*DefaultUniformBuffer", r, __LINE__); return -1; }
    unsigned n = (unsigned)p->core->map.nconst;
    if (p->ub_fast && !g.cfg.no_uniform_memcpy) { memcpy((uint8_t *)ub + p->ub_off, p->core->stage, 16u * n); g_stats.uniform_memcpy++; }
    else {
        r = sceGxmSetUniformDataF(ub, p->ucp, 0, n * 4u, p->core->stage);
        if (r < 0) { gxm_fail("sceGxmSetUniformDataF", r, __LINE__); return -1; }
    }
    if (vertex) g_stats.vs_uploads++; else g_stats.ps_uploads++;
    g_stats.uniform_bytes += 16u * n;
    return 0;
}

static AI1 const sa2v_gxm_layout *layout_for(const sa2v_gfx_state *st, uint32_t *key) {
    if (st->decl) {
        Res *d = res_get(st->decl);
        if (d && d->kind == SA2V_RES_DECL && d->lay) { *key = st->decl; return d->lay; }
        refuse(R_LAYOUT, "vertex declaration %u is not a live declaration", st->decl);
        return NULL;
    }
    if (!st->fvf) { refuse(R_LAYOUT, "neither a vertex declaration nor an FVF is set"); return NULL; }
    for (int i = 0; i < g.nfvf; i++) if (g.fvf_key[i] == st->fvf) { *key = 0x80000000u | (uint32_t)i; return &g.fvf_lay[i]; }
    if (g.nfvf >= 8) { refuse(R_LAYOUT, "FVF table full"); return NULL; }
    sa2v_gxm_layout_from_fvf(&g.fvf_lay[g.nfvf], st->fvf);
    g.fvf_key[g.nfvf] = st->fvf;
    *key = 0x80000000u | (uint32_t)g.nfvf;
    return &g.fvf_lay[g.nfvf++];
}

/* profiling: the function sampler (poc/sa2v-vita, prof_from) reads sa2v_cur_fn; the draw path marks its phases as
 * 0xFD000N so the samples inside a draw split by phase (defined by the glue; weak default in runtime/com/sa2v_com.c) */
extern volatile uint32_t sa2v_cur_fn;
#define PHASE(n) do { sa2v_cur_fn = 0xFD0000u + (n); } while (0)
static const uint8_t *g_last_upv; static uint32_t g_last_upvb;   /* the last UP draw's vertex copy in the GPU ring (POSTERDIAG) */
static int dc_last_hit;     /* PIPECHECK: whether the last draw_common took the fast pipe */
/* Stage 2a packet draw inputs (be_draw_packet): the constant registers changed since the previous draw (front-end dirty
 * masks | the packet's delta runs) and whether the slot's pipeline key matched */
static uint32_t pk_vmask[SA2V_GFX_VS_F / 32u], pk_pmask[SA2V_GFX_PS_F / 32u];
static int pk_vnow, pk_pnow, pk_hit;
static int pk_tex_same(const PipeCache *pcs, const Prog *pp, const sa2v_gfx_state *st) {
    for (int i = 0; i < pp->nlive; i++) if (st->tex[pp->live_reg[i]] != pcs->tid[i]) return 0;
    return 1;
}
/* A non-indexed draw longer than SEQ_MAX vertices (e.g. the Knuckles OVA-hat head shadow: one 17820-vertex strip): drawn as several
 * sceGxmDraw calls over the same sequential index list, the vertex stream moved to each chunk (sa2v_gxm_seq_chunk: whole primitives;
 * strips overlap by two vertices and start at even offsets, so the winding and the triangles are exactly those of one draw).
 * Stream 0 was set to the first vertex by the caller; stream 1 (zero stream) is per-index and needs no move. Cost: one
 * SetVertexStream + Draw (~2-3 us of CPU, ESTIMATE) per extra chunk and two re-shaded vertices per strip join; no extra memory. */
static int draw_split(unsigned gprim, uint32_t prim, const uint8_t *vptr, uint32_t stride, uint32_t total) {
    uint32_t first, n;
    for (uint32_t k = 0; (n = sa2v_gxm_seq_chunk(prim, total, SEQ_MAX, k, &first)) != 0; k++) {
        if (k && GTRY(sceGxmSetVertexStream(g.ctx, 0, vptr + (size_t)first * stride)) < 0) return -1;
        if (GTRY(sceGxmDraw(g.ctx, gprim, SCE_GXM_INDEX_FORMAT_U16, g.seq_idx, n)) < 0) return -1;
    }
    return 0;
}
/* idx_draw (run.cfg idx_draw=0|1, default 0; live A/B key idx_draw; branch gpu-indexed 2026-12-04): a non-indexed triangle draw from a
 * vertex buffer gets a cached index list in which every vertex points to the first byte-identical vertex of the draw, so the GPU shades
 * each distinct vertex once instead of once per occurrence (City Escape host stream: 30 % of vertex-buffer vertices are repeats). Exact:
 * every corner reads identical attribute bytes, the primitive type / count / order are unchanged (sa2v_gxm_idx.h has the argument and the
 * cache rules; runtime/tests/test_gxm_idx.c replays recorded streams). Lists live in 256 KB CDRAM pool chunks (<= 2 MB), retired through
 * the deferred free; builds are budgeted (IDX_BUDGET vertices per frame, one bulk CPU read of the draw's bytes each). Written by the game
 * thread (cfg parse, ab_live), latched by the render thread at the next draw. GPUSTAT IDXDRAW line. */
int sa2v_gfx_idx_draw;
/* fog_skip (run.cfg fog_skip=0|1|2, default 0; live A/B key fog_skip; sa2v_gxm_fogskip.h): 1 = an alpha-tested fog-alpha stage draw whose
 * every fragment provably fails the alpha test is not submitted; 2 = the same proof, counted in GPUSTAT FOGSKIP, the draw still submitted.
 * The proof uses the draw's constants and its vertices' position box (cached per vertex buffer generation / range): latched per draw. */
int sa2v_gfx_fog_skip;
static int g_fogskip;
static sa2v_fogskip_ent *g_fs_tab; static int g_fs_tab_failed;
static uint32_t g_fs_frame = 0xFFFFFFFFu, g_fs_left;
#define FOGSKIP_BUDGET 32768u                 /* vertices that may be scanned for a box per frame (cache misses; the land VBs are static) */
static inline void fogskip_latch(void) {
    const int r = __atomic_load_n(&sa2v_gfx_fog_skip, __ATOMIC_ACQUIRE);
    const int v = r == 1 || r == 2 ? r : 0;
    if (v != g_fogskip) { g_fogskip = v; lg("fog_skip %d", v); }
}
static int shd_fogk(Shd *s) {               /* fog-alpha stage programs (docs/SRGPU_20261205.md): proven by reading their generated source */
    if (!s) return 0;
    if (!s->fogk) s->fogk = (s->is_vs ? !strcmp(s->hash, "5507882cdba5") : (!strcmp(s->hash, "80f3b2c396aa") || !strcmp(s->hash, "0a3d6906a759"))) ? 1 : 2;
    return s->fogk == 1;
}
/* mk_diag (run.cfg mk_diag=1, CE 12-09, docs/CE_STATIC_BATCHING_PLAN.md): for each shadow receiver draw (VS 5507 + PS 98fa / 0a3d),
 * test the draw's position box against each car-mask projection (VS c159 + 3k .. c161 + 3k, k < n - 1 with n = c155.x): a mask
 * whose projected box lies wholly outside [0,1] on one side (all w > 0) samples only the cleared edge ring (CLAMP, mask_border) and
 * multiplies the shadow product by 1: a tap that could be dropped. Counts only; nothing changes. */
int sa2v_gfx_mk_diag;
static uint32_t g_mk_frame = 0xFFFFFFFFu, g_mk_left;
static int shd_mkr(Shd *s) {
    if (!s) return 0;
    if (!s->mkr) s->mkr = (s->is_vs ? !strcmp(s->hash, "5507882cdba5") : (!strcmp(s->hash, "98fa0c8c166e") || !strcmp(s->hash, "0a3d6906a759"))) ? 1 : 2;
    return s->mkr == 1;
}
static void mk_diag(const sa2v_gfx_state *st, const PipeCache *pcs, const sa2v_gfx_draw *d, const void *upv, uint32_t upvb, uint32_t stride, uint32_t nv) {
    if (!shd_mkr(pcs->vshd) || !shd_mkr(pcs->pshd)) return;
    const float (*c)[4] = (const float (*)[4])st->vsf;
    const float nf = c[155][0];
    if (!(nf >= 2.5f && nf < 7.5f)) return;
    const int m = (int)(nf + 0.5f) - 1;           /* masks the PS uses: k < n - 1 (thresholds n > k + 1.2) */
    const int mm = m > 5 ? 5 : m;
    gw.mk_draws++; gw.mk_n[(int)(nf + 0.5f) & 7]++; gw.mk_taps += (uint32_t)mm;
    const sa2v_gxm_layout *lay = pcs->lay; int pos = -1;
    if (lay) for (int i = 0; i < lay->n; i++) if (lay->el[i].usage == 0 && lay->el[i].index == 0 && lay->el[i].type == 2) pos = lay->el[i].off;
    const uint8_t *v = NULL;
    if (d->up) { if (upv && stride && (uint64_t)nv * stride <= upvb) v = (const uint8_t *)upv; }
    else { const sa2v_gfx_stream *s0 = &st->stream[0]; Res *b = res_get(s0->vb);
        if (b && b->kind == SA2V_RES_VB && b->mem && stride && (uint64_t)s0->offset + ((uint64_t)d->start_vertex + nv) * stride <= b->mem_bytes) v = b->mem + s0->offset + d->start_vertex * stride; }
    if (pos < 0 || !v || (uint32_t)pos + 12u > stride) { gw.mk_nobox++; return; }
    if (g.frame != g_mk_frame) { g_mk_frame = g.frame; g_mk_left = 65536u; }
    if (nv > g_mk_left) { gw.mk_budget++; return; }
    g_mk_left -= nv;
    float mn[3], mx[3];
    if (!sa2v_fogskip_aabb(v, stride, (uint32_t)pos, nv, mn, mx)) { gw.mk_nobox++; return; }
    int dead = 0;
    for (int k = 0; k < mm; k++) {
        const float *R0 = c[159 + 3 * k], *R1 = c[160 + 3 * k], *R2 = c[161 + 3 * k];
        int lo_u = 1, hi_u = 1, lo_v = 1, hi_v = 1, ok = 1;
        for (int q = 0; q < 8 && ok; q++) {
            const float x = (q & 1) ? mx[0] : mn[0], y = (q & 2) ? mx[1] : mn[1], z = (q & 4) ? mx[2] : mn[2];
            const float w = R2[0] * x + R2[1] * y + R2[2] * z + R2[3];
            if (!(w > 1e-6f)) { ok = 0; break; }
            const float u = (R0[0] * x + R0[1] * y + R0[2] * z + R0[3]) / w, vv = (R1[0] * x + R1[1] * y + R1[2] * z + R1[3]) / w;
            if (!(u < -1e-3f)) lo_u = 0; if (!(u > 1.001f)) hi_u = 0; if (!(vv < -1e-3f)) lo_v = 0; if (!(vv > 1.001f)) hi_v = 0;
        }
        if (ok && (lo_u || hi_u || lo_v || hi_v)) dead++;
    }
    gw.mk_dead += (uint32_t)dead; if (dead) gw.mk_anydead++; if (dead == mm) gw.mk_alldead++;
}
/* pipeline part (miss path): position = FLOAT3 POSITION0 on stream 0; colour (if any) a D3DCOLOR (unorm) so the VS alpha is <= 1 */
static int fogskip_pipe(const uint32_t *rs, Shd *vs, Shd *ps, const sa2v_gxm_layout *lay, int diagf, int inst, int *fpos) {
    if (diagf || inst || !rs[RS_ALPHATEST] || (rs[RS_ALPHAFUNC] != 5u && rs[RS_ALPHAFUNC] != 7u) || rs[RS_ALPHABLEND]) return 0;
    if (!shd_fogk(vs) || !shd_fogk(ps) || !lay || lay->n <= 0) return 0;
    int pos = -1;
    for (int i = 0; i < lay->n; i++) {
        if (lay->el[i].usage == 0 && lay->el[i].index == 0) { if (lay->el[i].type != 2) return 0; pos = lay->el[i].off; }
        if (lay->el[i].usage == 10 && lay->el[i].index == 0 && lay->el[i].type != 4) return 0;
    }
    if (pos < 0) return 0;
    *fpos = pos;
    return 1;
}
/* per draw: 1 = proven dead. v = the first vertex the draw can read, n vertices; vbr != NULL: cache by the buffer's generation */
static int fogskip_draw(const sa2v_gfx_state *st, Res *vbr, uint32_t off, const uint8_t *v, uint32_t stride, uint32_t n, int fpos) {
    gw.fs_cand++;
    if ((uint32_t)fpos + 12u > stride) { gw.fs_bad++; return 0; }
    float mn[3], mx[3]; int ok = 0, have = 0;
    if (g.frame != g_fs_frame) { g_fs_frame = g.frame; g_fs_left = FOGSKIP_BUDGET; }
    sa2v_fogskip_ent *e = NULL;
    const uint32_t sp = stride << 8 | (uint32_t)fpos;
    if (vbr) {
        if (!g_fs_tab && !g_fs_tab_failed) { g_fs_tab = calloc(SA2V_FOGSKIP_TAB, sizeof *g_fs_tab); if (!g_fs_tab) { g_fs_tab_failed = 1; lg("fog_skip: no memory for the box cache"); } }
        if (g_fs_tab) {
            sa2v_fogskip_ent *hit_e = sa2v_fogskip_lookup(g_fs_tab, vbr->fb.igen, off, n, sp, &e);
            if (hit_e) { ok = hit_e->ok; memcpy(mn, hit_e->mn, 12); memcpy(mx, hit_e->mx, 12); have = 1; gw.fs_hit++; }
        }
    }
    if (!have) {
        if (n > g_fs_left) { gw.fs_budget++; return 0; }
        g_fs_left -= n; gw.fs_scan++; gw.fs_scanv += n;
        ok = sa2v_fogskip_aabb(v, stride, (uint32_t)fpos, n, mn, mx);
        if (e) {
            e->gen = vbr->fb.igen; e->off = off; e->n = n; e->stride_pos = sp; e->ok = (uint8_t)ok; memcpy(e->mn, mn, 12); memcpy(e->mx, mx, 12);
            const uint32_t end = off + n * stride;
            if (end > vbr->fb.ihi) vbr->fb.ihi = end;     /* a later NOOVERWRITE append below this byte drops the entry (new generation) */
        }
    }
    if (!ok) return 0;
    if (!sa2v_fogskip_fail((const float (*)[4])st->vsf, (const float (*)[4])st->psf, st->rs[RS_ALPHAFUNC], st->rs[RS_ALPHAREF] & 255u, mn, mx)) return 0;
    gw.fs_skip++; gw.fs_verts += n;
    return 1;
}
/* ---- gxm_bcull (hunt-sh 2026-12-10; run.cfg gxm_bcull=0|1|2, default 0; live A/B key gxm_bcull; sa2v_gxm_bcull.h) ----
 * 1 = a VS 5507 draw whose position box lies wholly beyond one x / y clip plane (viewport = the whole target, no region clip) is not
 * submitted: no fragment can land in the target. 2 = the same proof, counted in GPUSTAT BCULL, every vertex of a predicted draw checked
 * against the plane in float (as the VS), the draw still submitted. Separate from fog_skip (own key, counters, budget); shares its box cache. */
int sa2v_gfx_bcull;
static int g_bcull;
static uint32_t g_bc_frame = 0xFFFFFFFFu, g_bc_left;
#define BCULL_BUDGET 32768u
static inline void bcull_latch(void) {
    const int r = __atomic_load_n(&sa2v_gfx_bcull, __ATOMIC_ACQUIRE);
    const int v = r == 1 || r == 2 ? r : 0;
    if (v != g_bcull) { g_bcull = v; lg("gxm_bcull %d", v); }
}
static int bcull_pipe(Shd *vs, const sa2v_gxm_layout *lay, int inst, int *bpos) {
    if (inst || !lay || lay->n <= 0) return 0;
    if (!vs || !vs->is_vs || !shd_fogk(vs)) return 0;              /* VS 5507882cdba5 (fogk of a VS = that hash) */
    int pos = -1;
    for (int i = 0; i < lay->n; i++) if (lay->el[i].usage == 0 && lay->el[i].index == 0) { if (lay->el[i].type != 2) return 0; pos = lay->el[i].off; }
    if (pos < 0) return 0;
    *bpos = pos;
    return 1;
}
/* 0 = keep; else the plane mask (sa2v_gxm_bcull.h). Box from the shared fog_skip cache (same key: buffer generation, offset, count, stride / pos). */
static unsigned bcull_draw(const sa2v_gfx_state *st, Res *vbr, uint32_t off, const uint8_t *v, uint32_t stride, uint32_t n, int bpos) {
    gw.bc_cand++;
    if ((uint32_t)bpos + 12u > stride) { gw.bc_bad++; return 0u; }
    float mn[3], mx[3]; int ok = 0, have = 0;
    if (g.frame != g_bc_frame) { g_bc_frame = g.frame; g_bc_left = BCULL_BUDGET; }
    sa2v_fogskip_ent *e = NULL;
    const uint32_t sp = stride << 8 | (uint32_t)bpos;
    if (vbr) {
        if (!g_fs_tab && !g_fs_tab_failed) { g_fs_tab = calloc(SA2V_FOGSKIP_TAB, sizeof *g_fs_tab); if (!g_fs_tab) { g_fs_tab_failed = 1; lg("gxm_bcull: no memory for the box cache"); } }
        if (g_fs_tab) {
            sa2v_fogskip_ent *hit_e = sa2v_fogskip_lookup(g_fs_tab, vbr->fb.igen, off, n, sp, &e);
            if (hit_e) { ok = hit_e->ok; memcpy(mn, hit_e->mn, 12); memcpy(mx, hit_e->mx, 12); have = 1; gw.bc_hit++; }
        }
    }
    if (!have) {
        if (n > g_bc_left) { gw.bc_budget++; return 0u; }
        g_bc_left -= n; gw.bc_scan++; gw.bc_scanv += n;
        ok = sa2v_fogskip_aabb(v, stride, (uint32_t)bpos, n, mn, mx);
        if (e) {
            e->gen = vbr->fb.igen; e->off = off; e->n = n; e->stride_pos = sp; e->ok = (uint8_t)ok; memcpy(e->mn, mn, 12); memcpy(e->mx, mx, 12);
            const uint32_t end = off + n * stride;
            if (end > vbr->fb.ihi) vbr->fb.ihi = end;
        }
    }
    if (!ok) return 0u;
    const unsigned pl = sa2v_bcull_planes((const float (*)[4])st->vsf, mn, mx);
    if (!pl) return 0u;
    gw.bc_cull++; gw.bc_verts += n;
    if (g_bcull == 2) {                                            /* verify: every real vertex beyond the plane too (float, as the VS) */
        const unsigned one = pl & (0u - pl);
        uint32_t bad = 0;
        for (uint32_t i = 0; i < n; i++) { float pp[3]; memcpy(pp, v + (size_t)i * stride + (uint32_t)bpos, 12); if (!sa2v_bcull_vertex_beyond((const float (*)[4])st->vsf, pp, one)) bad++; }
        gw.bc_vchk += n; gw.bc_vbad += bad; if (bad) gw.bc_vfail++;
    }
    return pl;
}
/* the clamped GXM viewport (as draw_core sets it) covers the whole target and no region clip applies */
static inline int bcull_fullview(const sa2v_gfx_state *st, unsigned tw, unsigned th, float sx, float sy) {
    const float fx = st->vp.x * sx, fy = st->vp.y * sy, fw = st->vp.w * sx, fh = st->vp.h * sy;
    int x = (int)(fx + 0.5f), y = (int)(fy + 0.5f), w = (int)(fw + 0.5f), h = (int)(fh + 0.5f);
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > (int)tw) w = (int)tw - x;
    if (y + h > (int)th) h = (int)th - y;
    if (x != 0 || y != 0 || w != (int)tw || h != (int)th) return 0;
    if (st->rs[RS_SCISSOR]) {
        int l = (int)(st->scissor.left * sx + 0.5f), tp = (int)(st->scissor.top * sy + 0.5f), r = (int)(st->scissor.right * sx + 0.5f), b = (int)(st->scissor.bottom * sy + 0.5f);
        if (l > 0 || tp > 0 || r < (int)tw || b < (int)th) return 0;
    }
    return !g.cfg.diag_noraster;
}
/* ---- at_off (sa2v_gxm_atoff.h): draw an alpha-tested opaque stage draw without the test when every fragment provably passes ---- */
static sa2v_atoff_ent *g_ao_tab; static int g_ao_tab_failed;
static uint32_t g_ao_frame = 0xFFFFFFFFu, g_ao_left;
#define ATOFF_BUDGET 65536u                   /* colour-alpha scan vertices per frame (cache misses; the land VBs are static) */
static inline void atoff_latch(void) {
    const int r = __atomic_load_n(&sa2v_gfx_at_off, __ATOMIC_ACQUIRE);
    const int v = r == 1 || r == 2 ? r : 0;
    if (v != g_atoff) { g_atoff = v; lg("at_off %d", v); }
}
static int shd_atk(Shd *s) {                 /* 1 = non-fog (04e3/98fa/5507), 3 = fogged (80f3/0a3d), 2 = unsupported */
    if (!s) return 0;
    if (!s->atk) {
        if (s->is_vs) s->atk = !strcmp(s->hash, "5507882cdba5") ? 1 : 2;
        else if (!strcmp(s->hash, "04e3f495412a") || !strcmp(s->hash, "98fa0c8c166e")) s->atk = 1;
        else if (!strcmp(s->hash, "80f3b2c396aa") || !strcmp(s->hash, "0a3d6906a759")) s->atk = 3;
        else s->atk = 2;
    }
    return s->atk == 1 ? 1 : (s->atk == 3 ? 3 : 0);
}
/* Per draw, before the fast-pipe test: 1 = every fragment passes the alpha test (sa2v_atoff_pass / sa2v_fog_atoff_*). Only non-indexed,
 * non-split, non-instanced triangle draws (the vertex range is the draw's own). Counts into gw.ao_*. */
static int atoff_draw(const sa2v_gfx_state *st, const sa2v_gfx_draw *d, const void *upv, uint32_t upvb, uint32_t stride, uint32_t n) {
    const uint32_t *rs = st->rs;
    Res *vr = res_get(st->vs), *pr = res_get(st->ps);
    const int pk = (vr && pr && shd_atk(vr->shd) == 1) ? shd_atk(pr->shd) : 0;
    if (!pk) return 0;
    gw.ao_cand++;
    /* stage-0 texture: one of the backend's own textures with an upload-time alpha bound */
    Res *tr = st->tex[0] ? res_get(st->tex[0]) : NULL;
    if (!tr || tr->kind != SA2V_RES_TEXTURE || !tr->usable || tr->is_rt || !tr->mem) { gw.ao_tex++; return 0; }
    const int tamin = tr->at_amin;
    /* VS flags (sa2v_gxm_atoff.h): c54.x selects the light term for r5.w (no bound); c42.x picks c66.w over the vertex colour */
    const float (*vsf)[4] = (const float (*)[4])st->vsf;
    if (!(vsf[54][0] <= 0.5f)) { gw.ao_vs++; return 0; }
    Res *dres = st->decl ? res_get(st->decl) : NULL;
    const sa2v_gxm_layout *lay = dres && dres->kind == SA2V_RES_DECL ? dres->lay : NULL;
    const uint8_t *v = NULL; Res *vbr = NULL; uint32_t off = 0;
    int camin = -1;
    if (!(0.5f < vsf[42][0])) {
        /* the vertex colour alpha: COLOR0 must be a D3DCOLOR on stream 0 */
        int coff = -1;
        if (lay && lay->n > 0) for (int i = 0; i < lay->n; i++) if (lay->el[i].usage == 10 && lay->el[i].index == 0) coff = lay->el[i].type == 4 ? lay->el[i].off : -2;
        if (coff < 0 || (uint32_t)coff + 4u > stride) { gw.ao_col++; return 0; }
        if (d->up) { if (upv && stride && !sa2v_udiv_lt(upvb, stride, n)) v = (const uint8_t *)upv; }
        else {
            const sa2v_gfx_stream *s0 = &st->stream[0];
            Res *b = res_get(s0->vb);
            if (b && b->kind == SA2V_RES_VB && b->mem && stride && (uint64_t)s0->offset + ((uint64_t)d->start_vertex + n) * stride <= b->mem_bytes) {
                off = s0->offset + d->start_vertex * stride; v = b->mem + off; vbr = b;
            }
        }
        if (!v) { gw.ao_bad++; return 0; }
        if (g.frame != g_ao_frame) { g_ao_frame = g.frame; g_ao_left = ATOFF_BUDGET; }
        sa2v_atoff_ent *e = NULL;
        const uint32_t sc = stride << 8 | (uint32_t)coff;
        if (vbr) {
            if (!g_ao_tab && !g_ao_tab_failed) { g_ao_tab = calloc(SA2V_ATOFF_TAB, sizeof *g_ao_tab); if (!g_ao_tab) { g_ao_tab_failed = 1; lg("at_off: no memory for the colour cache"); } }
            if (g_ao_tab) {
                e = &g_ao_tab[sa2v_atoff_slot(vbr->fb.igen, off, n, sc)];
                if (e->used && e->gen == vbr->fb.igen && e->off == off && e->n == n && e->sc == sc) { camin = e->amin; gw.ao_hit++; }
            }
        }
        if (camin < 0) {
            if (n > g_ao_left) { gw.ao_budget++; return 0; }
            g_ao_left -= n; gw.ao_scan++; gw.ao_scanv += n;
            camin = sa2v_atoff_col_amin(v, stride, (uint32_t)coff, n);
            if (e) {
                e->gen = vbr->fb.igen; e->off = off; e->n = n; e->sc = sc; e->amin = (uint8_t)camin; e->used = 1;
                const uint32_t end = off + n * stride;
                if (end > vbr->fb.ihi) vbr->fb.ihi = end;     /* a later NOOVERWRITE append below this byte drops the entry (new generation) */
            }
        }
    }
    if (pk == 1) {
        if (!sa2v_atoff_pass(vsf, (const float (*)[4])st->psf, rs[RS_ALPHAFUNC], rs[RS_ALPHAREF] & 255u, tamin, camin)) { gw.ao_px++; return 0; }
    } else {
        double base_lo = 0.0;
        const int fk = sa2v_fog_atoff_fast(vsf, (const float (*)[4])st->psf, rs[RS_ALPHAFUNC], rs[RS_ALPHAREF] & 255u, tamin, camin, &base_lo);
        if (!fk) { gw.ao_px++; return 0; }
        if (fk == 1) {
            int fpos = -1;
            if (lay && lay->n > 0) for (int i = 0; i < lay->n; i++) if (lay->el[i].usage == 0 && lay->el[i].index == 0) fpos = lay->el[i].type == 2 ? lay->el[i].off : -2;
            if (fpos < 0 || (uint32_t)fpos + 12u > stride) { gw.ao_bad++; return 0; }
            if (!v) {
                if (d->up) { if (upv && stride && !sa2v_udiv_lt(upvb, stride, n)) v = (const uint8_t *)upv; }
                else {
                    const sa2v_gfx_stream *s0 = &st->stream[0];
                    Res *b = res_get(s0->vb);
                    if (b && b->kind == SA2V_RES_VB && b->mem && stride && (uint64_t)s0->offset + ((uint64_t)d->start_vertex + n) * stride <= b->mem_bytes) {
                        off = s0->offset + d->start_vertex * stride; v = b->mem + off; vbr = b;
                    }
                }
                if (!v) { gw.ao_bad++; return 0; }
            }
            float mn[3], mx[3]; int ok = 0, have = 0;
            if (g.frame != g_fs_frame) { g_fs_frame = g.frame; g_fs_left = FOGSKIP_BUDGET; }
            sa2v_fogskip_ent *fe = NULL;
            const uint32_t sp = stride << 8 | (uint32_t)fpos;
            if (vbr) {
                if (!g_fs_tab && !g_fs_tab_failed) { g_fs_tab = calloc(SA2V_FOGSKIP_TAB, sizeof *g_fs_tab); if (!g_fs_tab) g_fs_tab_failed = 1; }
                if (g_fs_tab) {
                    sa2v_fogskip_ent *hit_e = sa2v_fogskip_lookup(g_fs_tab, vbr->fb.igen, off, n, sp, &fe);
                    if (hit_e) { ok = hit_e->ok; memcpy(mn, hit_e->mn, 12); memcpy(mx, hit_e->mx, 12); have = 1; }
                }
            }
            if (!have) {
                if (n > g_fs_left) { gw.ao_budget++; return 0; }
                g_fs_left -= n;
                ok = sa2v_fogskip_aabb(v, stride, (uint32_t)fpos, n, mn, mx);
                if (fe) {
                    fe->gen = vbr->fb.igen; fe->off = off; fe->n = n; fe->stride_pos = sp; fe->ok = (uint8_t)ok; memcpy(fe->mn, mn, 12); memcpy(fe->mx, mx, 12);
                    const uint32_t end = off + n * stride;
                    if (end > vbr->fb.ihi) vbr->fb.ihi = end;
                }
            }
            if (!ok || !sa2v_fog_atoff_box(vsf, (const float (*)[4])st->psf, rs[RS_ALPHAFUNC], rs[RS_ALPHAREF] & 255u, base_lo, mn, mx)) { gw.ao_px++; return 0; }
        }
    }
    gw.ao_pass++; gw.ao_verts += n;
    return 1;
}
uint32_t sa2v_idx_serial;
static int g_idx;
static sa2v_idx_cache g_ic;
static uint32_t ic_frame = 0xFFFFFFFFu;
#define IDX_BUDGET 4096u
static void *ic_alloc(void *u, uint32_t bytes) { (void)u; uint8_t *p = pool_alloc_z(bytes, 0); if (!p) g_stats.pool_failures--; return p; }   /* a miss is not a pool failure: the draw stays sequential */
static void ic_retire(void *u, void *p, uint32_t bytes) { (void)u; pool_free_deferred((uint8_t *)p, bytes); }
static inline void idx_latch(void) {
    const int r = __atomic_load_n(&sa2v_gfx_idx_draw, __ATOMIC_ACQUIRE) ? 1 : 0;
    if (r != g_idx) { g_idx = r; lg("idx_draw %d", r); }
    fogskip_latch();
    atoff_latch();
    bcull_latch();
}
static inline const uint16_t *idx_list(Res *vbr, uint32_t off, uint32_t stride, uint32_t n, const uint8_t *vptr) {
    if (!g_ic.alloc) { g_ic.alloc = ic_alloc; g_ic.retire = ic_retire; }
    if (ic_frame != g.frame) { ic_frame = g.frame; g_ic.budget = IDX_BUDGET; }
    const uint32_t t0 = g_ic.st.builds;
    const uint32_t c0 = now32();
    const uint16_t *ix = sa2v_idx_get_buf(&g_ic, &vbr->ib, off, stride, n, vptr);
    if (g_ic.st.builds != t0) gw.idx_build_us += now32() - c0;
    return ix;
}
static struct { int on; uint32_t mx; } g_pl;   /* rq_up: the UP draw in progress has its data placed by the producer (be_draw_up_placed) */
/* One draw. pkt = 0 (draw / draw_up: `pcs` is &g.pc, the fast pipe keyed on the front end's dirty bits) or 1 (draw_packet:
 * `pcs` is the packet's slot, already checked against its key by the caller: pk_hit; constants changed = pk_vmask / pk_pmask).
 * Always inlined with a constant `pkt`, so the draw / draw_up code is what it was before the packet path existed. */
/* rv2i: the instanced group draw in progress (be_draw_group; draw_core's `inst` = 1): n instances of `stride` bytes at `data` (core-local memory) */
static struct { uint32_t n, stride; const void *data; } g_in;
int sa2v_gxm_inst_rep;   /* rv2i fallback (run.cfg rv2i_rep=1): the list indices written n times (if sceGxmDrawInstanced reads indexCount indices instead of wrapping) */
static inline __attribute__((always_inline)) int draw_core(const sa2v_gfx_state *st, const sa2v_gfx_draw *d, const void *upv, uint32_t upvb,
                                                           const void *upi, uint32_t upib, PipeCache *pcs, const int pkt, const int inst) {
    PHASE(1);
    if (!inst) g.pci.valid = 0;   /* rv2i: the group fast pipe holds only between consecutive group draws (dirty bits are relative to the last draw of any kind) */
    const int placed = !pkt && d->up && g_pl.on;   /* rq_up: be_draw_up_placed */
    g_last_upv = NULL; g_last_upvb = 0;
    dc_last_hit = 0;
    if (pkt ? pk_vnow : (st->dirty & SA2V_DIRTY_VSF) != 0) { vsf_gen++; memcpy(vsf_hist[vsf_gen & 15u], pkt ? pk_vmask : st->vsf_dirty, 32); }
    if (pkt ? pk_pnow : (st->dirty & SA2V_DIRTY_PSF) != 0) { psf_gen++; memcpy(psf_hist[psf_gen & 15u], pkt ? pk_pmask : st->psf_dirty, 32); }
    /* A draw that leaves before the fast-path test below (skipped point list, unsupported or empty primitive, device not
     * ready) never folds its state changes into g.pc, while the next draw's dirty bits hold only the changes made after
     * this one (the front end clears dirty after every draw): that draw would hit the fast pipe with the blend, shaders,
     * layout and textures of the draw before this one. Drop g.pc as be_clear does (2026-10-27; a latent hazard: no case
     * in the host recordings of City Escape / Radical Highway, see PROJECT_STATUS). */
#define DC_EARLY(rv) do { if (!pkt && st->dirty) pcs->valid = 0; return (rv); } while (0)
    if (!g.ready || g.broken) DC_EARLY(refuse(R_DEVICE, "GXM device is not ready"));
    const uint32_t *rs = st->rs;
    /* ---- primitive ---- */
    unsigned gprim;
    const int line_strip = d->prim == 3;
    switch (d->prim) {
    case 1:                                                /* D3DPT_POINTLIST: square points, RS_POINTSIZE wide (no sprites) */
        /* skipped by default (not a refusal): on the Vita GXM drew them as big flashing orange squares; on the PC they are
         * RS_POINTSIZE (3 px of 1280x720) dots with no sprite texture coordinates, so skipping loses ~2 px specks */
        if (!g.cfg.draw_points) {
            if (!g_stats.points_skipped++ && g.cfg.log_draws) lg("point-list draws are skipped (config draw_points=0) [frame %u]", g.frame);
            DC_EARLY(1);
        }
        gprim = SCE_GXM_PRIMITIVE_POINTS; break;
    case 2: case 3: gprim = SCE_GXM_PRIMITIVE_LINES; break;  /* line strips are expanded to line-list pairs below */
    case 4: gprim = SCE_GXM_PRIMITIVE_TRIANGLES; break;
    case 5: gprim = SCE_GXM_PRIMITIVE_TRIANGLE_STRIP; break;
    case 6: gprim = SCE_GXM_PRIMITIVE_TRIANGLE_FAN; break;
    default: DC_EARLY(refuse(R_PRIM, "primitive type %u is not supported", d->prim));
    }
    const uint32_t source_count = sa2v_gxm_index_count(d->prim, d->prim_count);
    uint32_t icount = line_strip ? (d->prim_count <= UINT32_MAX / 2u ? d->prim_count * 2u : 0u) : source_count;
    if (!source_count || !icount) DC_EARLY(refuse(R_PRIM, "empty or oversized draw"));
    if (line_strip && icount > UINT32_MAX / 4u) DC_EARLY(refuse(R_PRIM, "line-strip expansion is too large"));
    int indexed = d->indexed != 0;
    /* a non-indexed draw longer than the sequential index list is drawn in chunks (draw_split); fans and line strips cannot be */
    const int split = !indexed && source_count > SEQ_MAX;
    if (split) {
        uint32_t f0;
        if (!sa2v_gxm_seq_chunk(d->prim, source_count, SEQ_MAX, 0, &f0)) DC_EARLY(refuse(R_PRIM, "non-indexed draw of %u vertices (limit %u; primitive %u cannot be split)", source_count, SEQ_MAX, d->prim));
    }
#undef DC_EARLY

    uint32_t dirty = st->dirty;
    uint32_t stride = d->up ? d->stride : st->stream[0].stride;
    Prog *vp, *pp; VProg *vpr; FProg *fpr; Tgt t; const sa2v_gxm_layout *lay; int zf, zw;
    Res *tres[SA2V_GXM_MAXSMP];
    /* ---- fast path: nothing phases 1-3 read has changed since the last draw that passed them ---- */
    /* (packet draws: the caller compared the slot with every state word phases 1-3 read: sa2v_pkt_pipe_key) */
    const int ncs = sa2v_near_clip == 2 && sa2v_near_clip_scene && !inst;   /* near_clip=2: event scenes only (preserves 2D UI & 3D translucent strips/shadows) */
    const int cf = g_cheap ? cheap_flags(st) : 0;                             /* ps_cheap: sibling flags of this draw (c70 == 1 is a constant test) */
    const int rs_cull_only = (dirty & SA2V_DIRTY_RS) &&
        st->rs_dirty[0] == (1u << RS_CULL) &&
        !(st->rs_dirty[1] | st->rs_dirty[2] | st->rs_dirty[3] |
          st->rs_dirty[4] | st->rs_dirty[5] | st->rs_dirty[6] | st->rs_dirty[7]) &&
        rs[RS_CULL] >= 1u && rs[RS_CULL] <= 3u;
    const uint32_t pipe_dirty = rs_cull_only ? (dirty & ~SA2V_DIRTY_RS) : dirty;
    int hit = pkt ? pk_hit :
              !g.cfg.no_fast_pipe && pcs->valid && pcs->epoch == g.res_epoch &&
              !(pipe_dirty & (SA2V_DIRTY_VS | SA2V_DIRTY_PS | SA2V_DIRTY_RS | SA2V_DIRTY_DECL | SA2V_DIRTY_TARGETS)) &&
              pcs->stride == stride &&
              (g.cfg.pipe_any_prim || (pcs->prim == d->prim && pcs->up == (d->up != 0) && pcs->indexed == indexed));
    /* selector lanes (shader variants) are constants: a changed register file may pick another program (packet draws: always
     * re-checked, the dirty bits do not say what changed since the slot was filled) */
    if (hit && pcs->nc != ncs) hit = 0;   /* the scene flag changed since this pipeline was picked */
    /* at_off: the proof is per draw (constants, texture, vertex colours): a pipeline built with the other choice is not this draw's */
    int ao = 0;
    if (g_atoff && !inst && !indexed && !line_strip && !split && d->prim >= 4 && rs[RS_ALPHATEST] && !rs[RS_ALPHABLEND] &&
        (rs[RS_ALPHAFUNC] == 5u || rs[RS_ALPHAFUNC] == 7u) && !(g.cfg.diag_frag && diag_fs()))
        ao = atoff_draw(st, d, upv, upvb, stride, source_count) && g_atoff == 1;
    if (hit && pcs->ao != ao) { hit = 0; gw.ao_flip++; }
    if (hit && pcs->cf != cf) hit = 0;    /* ps_cheap: c70 became / stopped being 1 (or the switch changed: res_epoch drops it anyway) */
    if (hit && g_vs_fold && pcs->vshd->vf && (pkt || ((dirty & SA2V_DIRTY_VSF) && vfold_dirty(pcs->vshd->vf, st->vsf_dirty))) && vfold_row(pcs->vshd, st->vsf) != pcs->vfrow) hit = 0;   /* vs_fold: other folded program */
    if (hit && (pkt || (dirty & SA2V_DIRTY_VSF)) && pcs->vshd->nvar && pcs->vshd->base->core->map.nsel && shd_pick(pcs->vshd, st->vsf) != pcs->vpick) hit = 0;
    if (hit && (((pkt || (dirty & SA2V_DIRTY_PSF)) && pcs->pshd->base->core->map.nsel) ||
                (g.cfg.ps_ivar && pcs->pshd->base->core->map.nj && (pkt || (dirty & (SA2V_DIRTY_PSF | SA2V_DIRTY_VSF))))) &&
        shd_pick_linked(pcs->pshd, st->psf, pcs->vshd, st->vsf) != pcs->ppick) hit = 0;
    if (hit) {
        vp = pcs->vp; pp = pcs->pp; vpr = pcs->vpr; fpr = pcs->fpr; t = pcs->t; lay = pcs->lay; zf = pcs->zf; zw = pcs->zw;
        if (!pkt) g_stats.fast_pipe_hits++;
        dc_last_hit = 1;
    } else {
    pcs->valid = 0;

    /* ---- shaders ---- */
    Res *vr = res_get(st->vs), *pr = res_get(st->ps);
    if (!vr || !vr->shd || !vr->shd->usable || !vr->shd->is_vs) return refuse(R_VS, "vertex shader %u has no usable cache entry", st->vs);
    if (!pr || !pr->shd || !pr->shd->usable || pr->shd->is_vs) return refuse(R_PS, "pixel shader %u has no usable cache entry", st->ps);
    vp = shd_pick(vr->shd, st->vsf); pp = shd_pick_linked(pr->shd, st->psf, vr->shd, st->vsf);
    Prog *ppick = pp, *vpick = vp;
    const int vfrow = vfold_row(vr->shd, st->vsf);   /* vs_fold: -1 unless on and this shader has a .fold */
    int vfused = 0;
    if (__builtin_expect(gp.state == 1 || gp.state == 2, 0) && gp_draw(sa2v_gfx_gpuprof_vs ? (const void *)vr->shd : (const void *)pr->shd, sa2v_gfx_gpuprof_vs ? vr->shd->hash : pr->shd->hash)) return 0;
    const int diagf = g.cfg.diag_frag && diag_fs();

    /* ---- fixed render state ---- */
    if (rs[RS_CULL] < 1 || rs[RS_CULL] > 3) return refuse(R_STATE, "invalid cull mode %u", rs[RS_CULL]);
    if (rs[RS_STENCIL]) return refuse(R_STATE, "stencil is not implemented");
    if (rs[RS_FILLMODE] != 3) return refuse(R_STATE, "fill mode %u (only SOLID)", rs[RS_FILLMODE]);
    uint32_t bkey = ((rs[RS_COLORWRITE] & 15u) << 11);
    if (rs[RS_ALPHABLEND]) {
        if (rs[RS_BLENDOP] != 1 || rs[RS_SEPALPHA]) return refuse(R_STATE, "blend op %u / separate alpha %u (only ADD, shared factors)", rs[RS_BLENDOP], rs[RS_SEPALPHA]);
        if (blend_factor(rs[RS_SRCBLEND]) < 0 || blend_factor(rs[RS_DESTBLEND]) < 0) return refuse(R_STATE, "blend factors %u/%u", rs[RS_SRCBLEND], rs[RS_DESTBLEND]);
        bkey |= 1u | (rs[RS_SRCBLEND] << 1) | (rs[RS_DESTBLEND] << 6);
    }
    int zon = st->ds != 0 && rs[RS_ZENABLE] != 0;
    zf = zon ? depth_func(rs[RS_ZFUNC]) : SCE_GXM_DEPTH_FUNC_ALWAYS; zw = zon && rs[RS_ZWRITE] ? 1 : 0;
    if (zf < 0) return refuse(R_STATE, "depth func %u", rs[RS_ZFUNC]);
    if (rs[RS_ALPHATEST] && !diagf && !ao) {   /* at_off: ao = every fragment passes: the base program, no discard */
        uint32_t f = rs[RS_ALPHAFUNC], ref = rs[RS_ALPHAREF] & 255u;
        if (f == 8) { /* ALWAYS: no test */ }
        else {
            if (f != 2 && f != 4 && f != 5 && f != 7) return refuse(R_ALPHA, "alpha func %u is not implemented (LESS, LESSEQUAL, GREATER, GREATEREQUAL are)", f);
            if (g.cfg.var_async && pp != pr->shd->base) {   /* a variant's sibling: loader thread, the base's sibling until then */
                int pend = 0;
                Prog *a = prog_at_async(pp, (int)f, (int)ref, &pend);
                pp = (a && a->state == 1) ? a : prog_at(pr->shd->base, (int)f, (int)ref);
            } else {
                Prog *const var = pp;
                pp = prog_at(var, (int)f, (int)ref);
                /* a variant's sibling that could not be built (pt118 2026-11-19: "on-device compile of 0a3d6906a759.ps.j25.at5_64
                 * skipped: C heap 793 KB free", right after the Uekawa Rouge swap) refused every draw needing it for good (8 per
                 * frame from that swap on: Security Hall geometry missing = black); the base program's sibling is the exact
                 * fallback var_async already uses */
                if ((!pp || pp->state != 1) && var != pr->shd->base) pp = prog_at(pr->shd->base, (int)f, (int)ref);
            }
            if (!pp || pp->state != 1) return refuse(R_ALPHA, "alpha-test program func %u ref %u unavailable", f, ref);
        }
    }
    if (cf && !diagf && pp->state == 1) { Prog *q = prog_cheap(pp, cf); if (q) pp = q; }   /* ps_cheap: same colour, fewer instructions */
    if (diagf) pp = g.diag_fs;
    else if (vp->state == 1 && pp->state == 1) {
        Prog *fv = (g_vs_fold && !ncs && vr->shd->vf && vp == vr->shd->base) ? prog_fold(vr->shd, vfrow, vp, pp) : NULL;   /* vs_fold */
        if (fv) { vp = fv; vfused = 1; } else vp = prog_pruned(vp, pp);
    }
    if (ncs && vp->state == 1) vp = prog_nc(vp);   /* near_clip=2: event scenes only */
    if (vp->state != 1 || pp->state != 1) return refuse(R_VS, "program %s / %s not ready", vp->name, pp->name);
    if (inst) { Prog *iv = prog_inst(vp); if (!iv) return -2; vp = iv; }   /* rv2i: -2 = no instanced program (the caller draws the group as single draws) */

    /* ---- target ---- */
    if (resolve_target(st, &t) < 0) return -1;
    bkey = bb_alpha_key(bkey, rs, &t);

    PHASE(2);
    /* ---- layout, stride, vertex program, fragment program ---- */
    uint32_t lay_key;
    lay = layout_for(st, &lay_key);
    if (!lay) return -1;
    int err;
    vpr = get_vprog(vp, lay, lay_key, stride, &err);
    if (!vpr) return -1;
    fpr = get_fprog(vp, pp, bkey);
    if (!fpr) return -1;
    pcs->nc = ncs; pcs->cf = cf; pcs->vfrow = vfrow; pcs->vfused = vfused; pcs->valid = 1; pcs->epoch = g.res_epoch; pcs->prim = d->prim; pcs->stride = stride; pcs->up = d->up != 0; pcs->indexed = (uint8_t)indexed;
    pcs->vshd = vr->shd; pcs->pshd = pr->shd; pcs->vpick = vpick; pcs->ppick = ppick; pcs->vp = vp; pcs->pp = pp; pcs->vpr = vpr; pcs->fpr = fpr;
    pcs->t = t; pcs->lay = lay; pcs->bkey = bkey; pcs->zf = zf; pcs->zw = zw; pcs->tex_valid = 0;
    pcs->fogk = fogskip_pipe(rs, vr->shd, pr->shd, lay, diagf, inst, &pcs->fpos);
    pcs->bck = bcull_pipe(vr->shd, lay, inst, &pcs->bpos);
    pcs->ao = ao;
    }
    PHASE(3);
    if (g_vs_fold && pcs->vshd->vf) { gvf.draws++; if (pcs->vfused) gvf.folded++; else gvf.plain++; }
    if (g_cheap) { gch.draws++; if (pp->is_cheap) gch.used++; else gch.none++; if ((g_cheap & SA2V_PSCHEAP_C70) && !(cf & SA2V_PSCHEAP_C70)) gch.c70_off++; }
    /* Wave 46: run fog_skip & gxm_bcull BEFORE Phase 3 sampler resolution; skip uncached d->up & tiny <12v draws; drop sync_consts & conditional invalidation */
    if (g_fogskip && pcs->fogk && !inst && !indexed && !line_strip && !split) {
        const uint8_t *fv = NULL; Res *fvb = NULL; uint32_t foff = 0;
        if (d->up) { if (upv && stride && !sa2v_udiv_lt(upvb, stride, source_count)) fv = (const uint8_t *)upv; }
        else {
            const sa2v_gfx_stream *s0 = &st->stream[0];
            Res *b = res_get(s0->vb);
            if (b && b->kind == SA2V_RES_VB && b->mem && stride && (uint64_t)s0->offset + ((uint64_t)d->start_vertex + source_count) * stride <= b->mem_bytes) {
                foff = s0->offset + d->start_vertex * stride; fv = b->mem + foff; fvb = b;
            }
        }
        if (!fv) gw.fs_bad++;
        else if (fogskip_draw(st, fvb, foff, fv, stride, source_count, pcs->fpos) && g_fogskip == 1) {
            if (dirty & SA2V_DIRTY_TEXTURES) pcs->tex_valid = 0;
            if (dirty & (SA2V_DIRTY_TEXTURES | SA2V_DIRTY_SAMPLERS)) g.bound_prog = NULL;
            if (dirty & SA2V_DIRTY_VIEWPORT) g.vp_set = 0;
            if ((dirty & SA2V_DIRTY_SCISSOR) || ((dirty & SA2V_DIRTY_RS) && (st->rs_dirty[RS_SCISSOR >> 5] & (1u << (RS_SCISSOR & 31u))))) g.clip_set = 0;
            return 0;
        }
    }
    if (g_bcull && pcs->bck && !d->up && !indexed && !inst && !line_strip && !split) {
        if (indexed && !d->vertices) gw.bc_idx++;
        else {
            const uint32_t bcnt = indexed ? d->vertices : source_count;
            if (bcnt >= 12u) {
                const int sc_rs_d = (dirty & SA2V_DIRTY_RS) && ((st->rs_dirty[RS_SCISSOR >> 5] & (1u << (RS_SCISSOR & 31u))) != 0u);
                int fv_ok;
                if (g.vp_set && !(dirty & SA2V_DIRTY_VIEWPORT) && g.vp_tw == t.w && g.vp_th == t.h &&
                    g.clip_set && !(dirty & SA2V_DIRTY_SCISSOR) && !sc_rs_d && g.clip_tw == t.w && g.clip_th == t.h) {
                    fv_ok = (g.cur_vpx == 0 && g.cur_vpy == 0 && g.cur_vpw == (int)t.w && g.cur_vph == (int)t.h && g.cur_clip == 0 && !g.cfg.diag_noraster);
                } else {
                    fv_ok = bcull_fullview(st, t.w, t.h, t.sx, t.sy);
                }
                if (!fv_ok) gw.bc_vpref++;
                else {
                    const sa2v_gfx_stream *s0 = &st->stream[0];
                    Res *b = res_get(s0->vb);
                    const int64_t fv0 = indexed ? ((int64_t)d->base_vertex + (int64_t)d->min_vertex) : (int64_t)d->start_vertex;
                    const uint8_t *bv = NULL; Res *bvb = NULL; uint32_t boff = 0;
                    if (b && b->kind == SA2V_RES_VB && b->mem && stride && fv0 >= 0 &&
                        (uint64_t)s0->offset + ((uint64_t)fv0 + bcnt) * stride <= b->mem_bytes) {
                        boff = s0->offset + (uint32_t)fv0 * stride; bv = b->mem + boff; bvb = b;
                    }
                    if (!bv) gw.bc_bad++;
                    else if (bcull_draw(st, bvb, boff, bv, stride, bcnt, pcs->bpos) && g_bcull == 1) {
                        if (dirty & SA2V_DIRTY_TEXTURES) pcs->tex_valid = 0;
                        if (dirty & (SA2V_DIRTY_TEXTURES | SA2V_DIRTY_SAMPLERS)) g.bound_prog = NULL;
                        if (dirty & SA2V_DIRTY_VIEWPORT) g.vp_set = 0;
                        if ((dirty & SA2V_DIRTY_SCISSOR) || sc_rs_d) g.clip_set = 0;
                        return 0;
                    }
                }
            }
        }
    }
    /* ---- samplers (the textures of the last draw are kept while no texture binding or resource changed) ---- */
    if (hit && pcs->tex_valid && (pkt ? pk_tex_same(pcs, pp, st) : !(dirty & SA2V_DIRTY_TEXTURES))) memcpy(tres, pcs->tres, sizeof tres);
    else {
        pcs->tex_valid = 0; int fb_used = 0;
        for (int i = 0; i < pp->nlive; i++) {
            uint32_t id = st->tex[pp->live_reg[i]];
            tres[i] = NULL;
            if (pkt) pcs->tid[i] = id;
            if (!id) continue;
            Res *tr = res_get(id);
            const int sb = sa2v_gxm_standin(tr != NULL, tr && tr->kind == SA2V_RES_TEXTURE, tr && tr->usable, tr && (tr->usage & 1), g.fb_ready, sa2v_gfx_tex_standin);
            if (sb == SB_GREY) {
                /* the texture exists but could not be allocated (pool exhausted / unsupported): draw with the grey stand-in instead of
                 * dropping the draw (Jast 2026-11-15: floor / wall geometry vanished). Logged once per texture id (bounded); not cached
                 * so the real texture is used as soon as it becomes usable. */
                static uint32_t fb_logged[32]; static unsigned nfb;
                int seen = 0; for (unsigned k = 0; k < nfb && k < 32u; k++) if (fb_logged[k] == id) seen = 1;
                if (!seen && nfb < 32u) { fb_logged[nfb++] = id; lg("TEXFALLBACK texture %u (%ux%u fmt 0x%X levels %u mem %u bytes): not usable, grey stand-in drawn [frame %u]", id, tr->w, tr->h, tr->fmt, tr->levels, tr->mem_bytes, g.frame); }
                g_stats.tex_fallback_draws++; gw.sb_grey++; sa2v_cs_texfb++;
                fb_used = 1; tres[i] = &g_fb_res; continue;
            }
            if (sb == SB_UNBOUND) {
                /* no such texture, or a render target that could not be made: D3D's unbound sampler (0,0,0,1) instead of a dropped draw */
                static unsigned nsb; if (nsb++ < 16u) lg("TEXSTANDIN sampler s%d: texture %u %s: unbound-sampler stand-in drawn [frame %u]", pp->live_reg[i], id, tr ? "is a render target that could not be made" : "is unknown", g.frame);
                g_stats.tex_fallback_draws++; sa2v_cs_texfb++; if (tr) gw.sb_rt++; else gw.sb_unknown++;
                fb_used = 1; tres[i] = NULL; continue;
            }
            if (!tr || tr->kind != SA2V_RES_TEXTURE || !tr->usable) return refuse(R_TEXTURE, "sampler s%d: texture %u is missing or unsupported (format/size)", pp->live_reg[i], id);
            if (tr->is_rt && t.is_rt && tr->rtidx == t.rtidx) return refuse(R_TEXTURE, "sampler s%d samples the render target it renders to", pp->live_reg[i]);
            tres[i] = tr;
        }
        memcpy(pcs->tres, tres, sizeof tres); pcs->tex_valid = !fb_used;
    }

    if (__builtin_expect(sa2v_gfx_mk_diag, 0) && !inst && !indexed && !line_strip && !split) mk_diag(st, pcs, d, upv, upvb, stride, source_count);
    PHASE(8);
    /* ---- geometry ---- */
    const uint8_t *vptr; const void *iptr; unsigned ifmt = SCE_GXM_INDEX_FORMAT_U16;
    uint8_t *ringv = NULL;
    Res *vbr = NULL, *ibr = NULL;
    if (d->up) {
        const uint32_t rqt0 = sa2v_rq_time ? now32() : 0u;
        uint32_t line_isz = indexed ? (d->index_format == 102 ? 4u : 2u) : 2u;
        uint32_t line_ibytes = line_strip ? icount * line_isz : 0u;
        uint32_t need = ALIGN(upvb, 16u) + (indexed && !line_strip ? ALIGN(upib, 16u) : 0u) +
                        (line_strip ? ALIGN(line_ibytes, 16u) : 0u) + 32u;
        if (!upv || !upvb || stride < 4 || (stride & 3)) return refuse(R_VBUF, "UP draw: bad vertex data (%u bytes, stride %u)", upvb, stride);
        if (indexed) {
            if (!upi || !upib) return refuse(R_IBUF, "indexed UP draw without indices");
            uint32_t mx = 0;
            const uint32_t nsrc = line_strip ? source_count : icount;
            if (d->index_format == 101) { const uint16_t *ix = upi; if (upib / 2 < nsrc) return refuse(R_IBUF, "UP indices: %u bytes for %u source indices", upib, nsrc); if (placed) mx = g_pl.mx; else for (uint32_t i = 0; i < nsrc; i++) if (ix[i] > mx) mx = ix[i]; }
            else if (d->index_format == 102) { const uint32_t *ix = upi; if (upib / 4 < nsrc) return refuse(R_IBUF, "UP indices: %u bytes for %u source indices", upib, nsrc); if (placed) mx = g_pl.mx; else for (uint32_t i = 0; i < nsrc; i++) if (ix[i] > mx) mx = ix[i]; }
            else return refuse(R_IBUF, "UP index format %u", d->index_format);
            if (sa2v_udiv_le(upvb, stride, mx)) return refuse(R_IBUF, "UP index %u beyond the %u vertices supplied", mx, upvb / stride);
        } else if (sa2v_udiv_lt(upvb, stride, source_count)) return refuse(R_VBUF, "UP has %u vertices for a %u-vertex draw", upvb / stride, source_count);
        if (stride < (uint32_t)lay->end) return refuse(R_LAYOUT, "UP stride %u smaller than the layout (%d)", stride, lay->end);
        if (placed) {   /* rq_up: the producer wrote the data into this frame's slice already: only check where it is */
            const uint8_t *sb = g.ring + (size_t)(g.frame % g.ring_ns) * g.ring_slice, *pv = (const uint8_t *)upv;
            const uint32_t used = ALIGN(upvb, 16u) + (indexed ? ALIGN(upib, 16u) : 0u);
            if (line_strip || pv < sb || used > g.ring_slice || (size_t)(pv - sb) > g.ring_slice - used || (indexed && (const uint8_t *)upi != pv + ALIGN(upvb, 16u))) {
                sa2v_rq_up_n[10]++; return refuse(R_RING, "placed UP data of %u bytes is not in this frame's ring slice", used);
            }
            ringv = (uint8_t *)upv;
        } else {
            ringv = ring_alloc(need);
            if (!ringv) return refuse(R_RING, "UP data of %u bytes does not fit the %u KB frame ring", need, g.ring_slice / 1024);
            memcpy(ringv, upv, upvb);
        }
        sa2v_rq_up_n[5]++; if (!placed) { sa2v_rq_up_n[6] += upvb + (indexed && !line_strip ? upib : 0u); sa2v_rq_up_n[7] += indexed ? icount : 0u; } else { sa2v_rq_up_n[8]++; sa2v_rq_up_n[9] += upvb + (indexed ? upib : 0u); }   /* RQ sizing */
        vptr = ringv;
        g_last_upv = ringv; g_last_upvb = upvb;              /* POSTERDIAG reads the bytes GXM fetches back from here */
        if (line_strip) {
            uint8_t *ri = ringv + ALIGN(upvb, 16u);
            const void *src = indexed ? upi : NULL;
            if (sa2v_gxm_expand_line_strip(ri, line_ibytes, src, source_count, line_isz) != icount)
                return refuse(R_IBUF, "UP line-strip expansion failed (%u source indices)", source_count);
            iptr = ri; ifmt = line_isz == 4 ? SCE_GXM_INDEX_FORMAT_U32 : SCE_GXM_INDEX_FORMAT_U16;
        } else if (indexed) {
            uint8_t *ri = ringv + ALIGN(upvb, 16u);
            if (!placed) memcpy(ri, upi, upib);
            iptr = ri; ifmt = d->index_format == 102 ? SCE_GXM_INDEX_FORMAT_U32 : SCE_GXM_INDEX_FORMAT_U16;
        } else iptr = g.seq_idx;
        if (rqt0) { const uint32_t k = placed ? 25u : 23u; sa2v_rq_t[k]++; sa2v_rq_t[k + 1] += now32() - rqt0; }   /* rq_time: the copy path's scan + alloc + memcpy / the placed check */
    } else {
        const sa2v_gfx_stream *s0 = &st->stream[0];
        vbr = res_get(s0->vb);
        if (!vbr || vbr->kind != SA2V_RES_VB || !vbr->mem) return refuse(R_VBUF, "stream 0 has no usable vertex buffer (id %u)", s0->vb);
        if (stride < 4 || (stride & 3) || (s0->offset & 3) || stride < (uint32_t)lay->end) return refuse(R_VBUF, "stride %u / offset %u not valid for the layout (%d bytes)", stride, s0->offset, lay->end);
        uint64_t first_vertex, nverts;
        if (indexed) {
            ibr = res_get(st->indices);
            if (!ibr || ibr->kind != SA2V_RES_IB || !ibr->mem) return refuse(R_IBUF, "no usable index buffer (id %u)", st->indices);
            uint32_t isz = ibr->ibits == 102 ? 4u : 2u;
            uint32_t source_indices = line_strip ? source_count : icount;
            if (((uint64_t)d->start_index + source_indices) * isz > ibr->mem_bytes) return refuse(R_IBUF, "indices [%u,+%u) exceed the %u-byte index buffer", d->start_index, source_indices, ibr->mem_bytes);
            first_vertex = (uint64_t)d->base_vertex + d->min_vertex; nverts = d->vertices;
            if (line_strip) {
                uint32_t ibytes = icount * isz;
                uint8_t *ri = ring_alloc(ibytes);
                if (!ri) return refuse(R_RING, "line-strip indices of %u bytes do not fit the frame ring", ibytes);
                const void *src = ibr->mem + (size_t)d->start_index * isz;
                if (sa2v_gxm_expand_line_strip(ri, ibytes, src, source_count, isz) != icount)
                    return refuse(R_IBUF, "index-buffer line-strip expansion failed (%u source indices)", source_count);
                iptr = ri;
            } else iptr = ibr->mem + (size_t)d->start_index * isz;
            ifmt = isz == 4 ? SCE_GXM_INDEX_FORMAT_U32 : SCE_GXM_INDEX_FORMAT_U16;
            /* the GPU indexes relative to base_vertex: the stream pointer carries it */
            if ((uint64_t)s0->offset + ((uint64_t)d->base_vertex + d->min_vertex + nverts) * stride > vbr->mem_bytes)
                return refuse(R_VBUF, "vertices [%llu,+%llu) x %u exceed the %u-byte vertex buffer", (unsigned long long)first_vertex, (unsigned long long)nverts, stride, vbr->mem_bytes);
            vptr = vbr->mem + s0->offset + (size_t)d->base_vertex * stride;
        } else {
            first_vertex = d->start_vertex; nverts = source_count;
            if ((uint64_t)s0->offset + (first_vertex + nverts) * stride > vbr->mem_bytes)
                return refuse(R_VBUF, "vertices [%llu,+%llu) x %u exceed the %u-byte vertex buffer", (unsigned long long)first_vertex, (unsigned long long)nverts, stride, vbr->mem_bytes);
            vptr = vbr->mem + s0->offset + (size_t)d->start_vertex * stride;
            if (line_strip) {
                const uint32_t ibytes = icount * 2u;
                uint8_t *ri = ring_alloc(ibytes);
                if (!ri) return refuse(R_RING, "sequential line-strip indices of %u bytes do not fit the frame ring", ibytes);
                if (sa2v_gxm_expand_line_strip(ri, ibytes, NULL, source_count, 2) != icount)
                    return refuse(R_IBUF, "sequential line-strip expansion failed (%u vertices)", source_count);
                iptr = ri;
            } else {
                iptr = g.seq_idx;
                if (g_idx && !inst && !split && d->prim >= 4u) {   /* idx_draw: triangle list / strip / fan, <= SA2V_IDX_MAXV vertices */
                    const uint16_t *ix = idx_list(vbr, s0->offset + d->start_vertex * stride, stride, source_count, vptr);
                    if (ix) { iptr = ix; gw.idx_draws++; }
                }
            }
        }
    }

    /* trace_pickup_geometry returns at once unless log_ui_draws >= 2: the vertex limit (a divide for UP draws) is only needed then */
    if (g.cfg.log_ui_draws >= 2) {
        uint32_t trace_vertex_limit = source_count;
        if (indexed) {
            uint64_t limit = d->up ? (stride ? upvb / stride : 0u) : (uint64_t)d->min_vertex + d->vertices;
            if (limit > UINT32_MAX) limit = UINT32_MAX;
            trace_vertex_limit = (uint32_t)limit;
        }
        trace_pickup_geometry(st, d, vptr, stride, iptr, ifmt, icount, trace_vertex_limit, indexed);
    }

    PHASE(4);
    /* ---- everything validated: scene, then state ---- */
    if (ensure_scene(&t) < 0) return -1;
    int new_vp = vpr->prog != g.cur_vp, new_fp = fpr->prog != g.cur_fp;
    /* D3D9 cull values 1/2/3 are NONE/CW/CCW. The viewport uses the same Y inversion
     * as D3D9, so preserve the winding names when selecting the GXM hardware mode. */
    if (rs[RS_CULL] != (uint32_t)g.cur_cull) {
        SceGxmCullMode cm = rs[RS_CULL] == 1 ? SCE_GXM_CULL_NONE : rs[RS_CULL] == 2 ? SCE_GXM_CULL_CW : SCE_GXM_CULL_CCW;
        sceGxmSetCullMode(g.ctx, cm); g.cur_cull = (int)rs[RS_CULL];
    }
    if (new_vp) { sceGxmSetVertexProgram(g.ctx, vpr->prog); g.cur_vp = vpr->prog; }
    if (new_fp) { sceGxmSetFragmentProgram(g.ctx, fpr->prog); g.cur_fp = fpr->prog; memset(g.bound, 0, sizeof g.bound); }
    if (zf != g.cur_zf) { sceGxmSetFrontDepthFunc(g.ctx, (SceGxmDepthFunc)zf); sceGxmSetBackDepthFunc(g.ctx, (SceGxmDepthFunc)zf); g.cur_zf = zf; }
    if (zw != g.cur_zw) {
        SceGxmDepthWriteMode wm = zw ? SCE_GXM_DEPTH_WRITE_ENABLED : SCE_GXM_DEPTH_WRITE_DISABLED;
        sceGxmSetFrontDepthWriteEnable(g.ctx, wm); sceGxmSetBackDepthWriteEnable(g.ctx, wm); g.cur_zw = zw;
    }
    /* viewport (target pixels): neon2 skip float math when viewport and target are unchanged */
    if ((dirty & SA2V_DIRTY_VIEWPORT) || !g.vp_set || g.vp_tw != t.w || g.vp_th != t.h) {
        float fx = st->vp.x * t.sx, fy = st->vp.y * t.sy, fw = st->vp.w * t.sx, fh = st->vp.h * t.sy;
        int x = (int)(fx + 0.5f), y = (int)(fy + 0.5f), w = (int)(fw + 0.5f), h = (int)(fh + 0.5f);
        if (x < 0) { w += x; x = 0; }
        if (y < 0) { h += y; y = 0; }
        if (x + w > (int)t.w) w = (int)t.w - x;
        if (y + h > (int)t.h) h = (int)t.h - y;
        if (w < 1 || h < 1) { reset_tracking(); return refuse(R_STATE, "viewport %u,%u %ux%u is empty or outside the %ux%u target", st->vp.x, st->vp.y, st->vp.w, st->vp.h, t.w, t.h); }
        if (!g.vp_set || x != g.cur_vpx || y != g.cur_vpy || w != g.cur_vpw || h != g.cur_vph || st->vp.minz != g.cur_zmin || st->vp.maxz != g.cur_zmax) {
            sceGxmSetViewport(g.ctx, x + w * 0.5f, w * 0.5f, y + h * 0.5f, -h * 0.5f, st->vp.minz, st->vp.maxz - st->vp.minz);
            g.cur_vpx = x; g.cur_vpy = y; g.cur_vpw = w; g.cur_vph = h; g.cur_zmin = st->vp.minz; g.cur_zmax = st->vp.maxz; g.vp_set = 1;
        }
        g.vp_tw = t.w; g.vp_th = t.h;
    }
    /* scissor: rv1215d skip math unless SCISSOR rect or RS_SCISSOR (174) changed (RS_CULL does not affect scissor) */
    const int sc_rs_dirty = (dirty & SA2V_DIRTY_RS) &&
        ((st->rs_dirty[RS_SCISSOR >> 5] & (1u << (RS_SCISSOR & 31u))) != 0u);
    if ((dirty & SA2V_DIRTY_SCISSOR) || sc_rs_dirty || !g.clip_set || g.clip_tw != t.w || g.clip_th != t.h) {
        int mode = 0, l = 0, tp = 0, r = (int)t.w, b = (int)t.h;
        if (rs[RS_SCISSOR]) {
            l = (int)(st->scissor.left * t.sx + 0.5f); tp = (int)(st->scissor.top * t.sy + 0.5f);
            r = (int)(st->scissor.right * t.sx + 0.5f); b = (int)(st->scissor.bottom * t.sy + 0.5f);
            if (l < 0) l = 0;
            if (tp < 0) tp = 0;
            if (r > (int)t.w) r = (int)t.w;
            if (b > (int)t.h) b = (int)t.h;
            if (r <= l || b <= tp) { reset_tracking(); return refuse(R_STATE, "empty scissor rectangle"); }
            if (l != 0 || tp != 0 || r != (int)t.w || b != (int)t.h) mode = 1;
        }
        if (g.cfg.diag_noraster) {                 /* diagnostic: every pixel clipped (the tiler still bins nothing; vertices are still shaded) */
            if (g.cur_clip != 2) { sceGxmSetRegionClip(g.ctx, SCE_GXM_REGION_CLIP_ALL, 0, 0, t.w - 1, t.h - 1); g.cur_clip = 2; }
        } else if (mode != g.cur_clip || (mode && (l != g.ccx0 || tp != g.ccy0 || r - 1 != g.ccx1 || b - 1 != g.ccy1))) {
            if (mode) sceGxmSetRegionClip(g.ctx, SCE_GXM_REGION_CLIP_OUTSIDE, (unsigned)l, (unsigned)tp, (unsigned)(r - 1), (unsigned)(b - 1));
            else sceGxmSetRegionClip(g.ctx, SCE_GXM_REGION_CLIP_NONE, 0, 0, t.w - 1, t.h - 1);
            g.cur_clip = mode; g.ccx0 = l; g.ccy0 = tp; g.ccx1 = r - 1; g.ccy1 = b - 1;
        }
        g.clip_set = 1; g.clip_tw = t.w; g.clip_th = t.h;
    }
    PHASE(5);
    /* constants: refresh the staging arrays when the register file changed since they were last synced */
    Core *vc = vp->core, *pc = pp->core;
    sync_consts(vc, st->vsf, pkt ? pk_vmask : st->vsf_dirty, pkt ? pk_vnow : (dirty & SA2V_DIRTY_VSF) != 0, vsf_gen, vsf_hist, vsf_hmin);
    sync_consts(pc, st->psf, pkt ? pk_pmask : st->psf_dirty, pkt ? pk_pnow : (dirty & SA2V_DIRTY_PSF) != 0, psf_gen, psf_hist, psf_hmin);
    g.force_consts = 0;
    if (vc->map.nconst && (new_vp || g.cur_vprog != vp || vc->gen != g.cur_vgen)) {
        if (upload_uniforms(vp, 1) < 0) { reset_tracking(); return refuse(R_UNIFORM, "vertex uniforms of %s", vp->name); }
        g.cur_vprog = vp; g.cur_vgen = vc->gen;
    }
    if (pc->map.nconst && (new_fp || g.cur_pprog != pp || pc->gen != g.cur_pgen)) {
        if (upload_uniforms(pp, 0) < 0) { reset_tracking(); return refuse(R_UNIFORM, "pixel uniforms of %s", pp->name); }
        g.cur_pprog = pp; g.cur_pgen = pc->gen;
    }
    PHASE(6);
    /* textures: every sampler the program reads gets a texture (the dummy when the game bound none).
     * neon2: skip 64-bit key rebuild loop when FP, textures, samplers, and res_epoch are unchanged and no RT is bound. */
    if (new_fp || (dirty & (SA2V_DIRTY_TEXTURES | SA2V_DIRTY_SAMPLERS)) || g.bound_prog != pp || g.bound_epoch != g.res_epoch || g.bound_has_rt) {
        int has_rt = 0;
        for (int i = 0; i < pp->nlive; i++) {
            unsigned unit = (unsigned)pp->live_unit[i];
            const uint32_t *ss = st->ss[pp->live_reg[i]];
            Res *tr = tres[i];
            uint64_t key = (1ull << 63) | ((uint64_t)(tr ? st->tex[pp->live_reg[i]] : 0) << 40) | ((uint64_t)((tr ? tr->gen : 0) & 0xFFFFFF) << 16) |
                           ((uint64_t)(ss[SS_ADDRU] & 7) << 12) | ((uint64_t)(ss[SS_ADDRV] & 7) << 9) | ((uint64_t)(ss[SS_MAG] & 3) << 7) |
                           ((uint64_t)(ss[SS_MIN] & 3) << 5) | ((uint64_t)(ss[SS_MIP] & 3) << 3);
            if (unit >= 8) { reset_tracking(); return refuse(R_SAMPLER, "sampler unit %u", unit); }
            if (tr && tr->is_rt && tr->rtidx >= 0 && tr->rtidx < g.nrt) {   /* shadow-mask check, every draw (before the bound-texture shortcut) */
                has_rt = 1;
                RtObj *mo = &g.rts[tr->rtidx]; gw.rt_samp++;
                if (mo->wr_frame != g.frame + 1u) gw.rt_stale++; else if (mo->wr_draws <= 1) gw.rt_empty++;
                if (ss[SS_ADDRU] == 4 || ss[SS_ADDRV] == 4) { gw.rt_border++; mo->border0 = 1; }   /* BORDER (sampled as CLAMP): mask_border */
            }
            if (g.bound[unit] == key) continue;
            SceGxmTexture tx;
            if (tex_with_sampler(tr, ss, &tx) < 0) { reset_tracking(); return refuse(R_SAMPLER, "s%d: address mode %u/%u or filters rejected", pp->live_reg[i], ss[SS_ADDRU], ss[SS_ADDRV]); }
            if (GTRY(sceGxmSetFragmentTexture(g.ctx, unit, &tx)) < 0) { reset_tracking(); return refuse(R_SAMPLER, "sceGxmSetFragmentTexture unit %u", unit); }
            if (g.cfg.log_ui_draws) { diag_submitted_texture[unit] = tx; diag_submitted_mask |= 1u << unit; }
            g.bound[unit] = key; g_stats.tex_binds++;
            if (!tr) gw.bind_dummy++;
            else {
                if (tr->is_rt) gw.bind_rt++; else if (tr->bs) gw.bind_dxt++; else if (tr->linear) gw.bind_lin++; else gw.bind_swz++;
                if (tr->gx_levels > 1) { gw.bind_mip++; if (ss[SS_MIP] == 0) gw.bind_mipnone++; else gw.bind_trilin++; }
                else if (!tr->is_rt && (tr->w >= 256 || tr->h >= 256)) gw.bind_big_nomip++;
            }
        }
        g.bound_prog = pp; g.bound_epoch = g.res_epoch; g.bound_has_rt = has_rt;
    }
    PHASE(7);
    /* points: GXM point polygon mode and the D3D point size (render state, back-buffer pixels) as the point width.
     * Point sprites (POINTSPRITEENABLE) and a vertex-shader PSIZE output are not modelled (City Escape uses neither). */
    {
        int want_pt = gprim == SCE_GXM_PRIMITIVE_POINTS;
        if (want_pt != g.cur_poly) {
            SceGxmPolygonMode pm = want_pt ? SCE_GXM_POLYGON_MODE_POINT : SCE_GXM_POLYGON_MODE_TRIANGLE_FILL;
            sceGxmSetFrontPolygonMode(g.ctx, pm); sceGxmSetBackPolygonMode(g.ctx, pm); g.cur_poly = want_pt;
        }
        if (want_pt || gprim == SCE_GXM_PRIMITIVE_LINES) {
            /* One-pixel GXM lines disappear on the Vita for thin world-space features
             * such as grind rails and mech lock-on beams. D3D line lists and expanded
             * strips use the same two-pixel width so both primitive paths stay visible. */
            unsigned wpx = 2u;
            if (want_pt) {
                float ps; memcpy(&ps, &rs[RS_POINTSIZE], 4);
                float px = ps * t.sx;
                wpx = !(px >= 1.0f) ? 1u : px > 16.0f ? 16u : (unsigned)(px + 0.5f);
                g_stats.point_draws++;
            }
            if (wpx != g.cur_plw) { sceGxmSetFrontPointLineWidth(g.ctx, wpx); sceGxmSetBackPointLineWidth(g.ctx, wpx); g.cur_plw = wpx; }
        }
    }
    /* geometry */
    if (GTRY(sceGxmSetVertexStream(g.ctx, 0, vptr)) < 0) return refuse(R_VBUF, "sceGxmSetVertexStream 0");
    if (vpr->zs && GTRY(sceGxmSetVertexStream(g.ctx, (unsigned)vpr->zs, g.zero_stream)) < 0) return refuse(R_VBUF, "sceGxmSetVertexStream %d", vpr->zs);
    if (inst) {   /* rv2i: the strip as a triangle list (instances must not join into one strip) + the instance stream, one sceGxmDrawInstanced */
        if (!indexed || (d->prim != 5 && d->prim != 4) || split || line_strip) return refuse(R_PRIM, "rv2i group draw of primitive %u (indexed %d)", d->prim, indexed);
        const uint32_t isz = ifmt == SCE_GXM_INDEX_FORMAT_U32 ? 4u : 2u, ntri = d->prim == 5 ? (icount >= 3u ? icount - 2u : 0u) : icount / 3u;
        const uint32_t reps = sa2v_gxm_inst_rep ? g_in.n : 1u;
        uint8_t *li = ring_alloc(ntri * 3u * isz * reps), *ib = ring_alloc(g_in.n * g_in.stride);
        if (!li || !ib || !ntri) return refuse(R_RING, "rv2i group of %u instances (%u triangles) does not fit the frame ring", g_in.n, ntri);
        uint32_t nl = 0;
        for (uint32_t k = 0; k < ntri; k++) {
            uint32_t a, b, c;
            const uint32_t o = d->prim == 5 ? k : 3u * k;
            if (isz == 2u) { const uint16_t *q = (const uint16_t *)iptr; a = q[o]; b = q[o + 1u]; c = q[o + 2u]; } else { const uint32_t *q = (const uint32_t *)iptr; a = q[o]; b = q[o + 1u]; c = q[o + 2u]; }
            if (d->prim == 5) { if (a == b || b == c || a == c) continue; if (k & 1u) { const uint32_t t0 = a; a = b; b = t0; } }   /* D3D strip: odd triangles (k+1, k, k+2); degenerate ones dropped (never rasterised) */
            if (isz == 2u) { uint16_t *w = (uint16_t *)li + nl; w[0] = (uint16_t)a; w[1] = (uint16_t)b; w[2] = (uint16_t)c; } else { uint32_t *w = (uint32_t *)li + nl; w[0] = a; w[1] = b; w[2] = c; }
            nl += 3u;
        }
        if (!nl) return 0;   /* only degenerate triangles: nothing to rasterise */
        for (uint32_t r = 1; r < reps; r++) memcpy(li + (size_t)r * nl * isz, li, (size_t)nl * isz);
        memcpy(ib, g_in.data, (size_t)g_in.n * g_in.stride);
        if (GTRY(sceGxmSetVertexStream(g.ctx, 1, ib)) < 0) return refuse(R_VBUF, "sceGxmSetVertexStream 1 (instances)");
        if (!g.cfg.diag_nodraw && GTRY(sceGxmDrawInstanced(g.ctx, SCE_GXM_PRIMITIVE_TRIANGLES, (SceGxmIndexFormat)ifmt, li, nl * g_in.n, nl)) < 0) return refuse(R_PRIM, "sceGxmDrawInstanced");
        rv2i_n[2]++; rv2i_n[3] += g_in.n; rv2i_n[5] += nl * reps;
        icount = nl * g_in.n;
    } else
    if (__builtin_expect(split, 0)) {
        if (!g.cfg.diag_nodraw && draw_split(gprim, d->prim, vptr, stride, source_count) < 0) return refuse(R_PRIM, "sceGxmDraw (split draw of %u vertices)", source_count);
        icount = source_count;                               /* statistics: the vertices submitted (the strip overlap is not counted) */
    } else
    if (!g.cfg.diag_nodraw && GTRY(sceGxmDraw(g.ctx, gprim, ifmt, iptr, icount)) < 0) return refuse(R_PRIM, "sceGxmDraw");
    g.scene_fresh = 0;
    gs_draws++;
    gw.verts += icount;
    gf_verts += icount; if (d->prim >= 4u) gf_tris += d->prim_count;   /* D3DPT_TRIANGLELIST / STRIP / FAN: prim_count = triangles */
    if (vp->core->map.linked) gw.vary += icount * (1u + (uint32_t)__builtin_popcount(vp->core->map.out_mask)); else gw.vary_unknown += icount;
    uint32_t mark = g.frame + 1u;
    if (vbr) vbr->used_frame = mark;
    if (ibr) ibr->used_frame = mark;
    for (int i = 0; i < pp->nlive; i++) if (tres[i]) { tres[i]->used_frame = mark; if (tres[i]->is_rt && tres[i]->rtidx >= 0) g.rts[tres[i]->rtidx].last_use = mark; }
    return 0;
}

static uint32_t g_latch_frame = 0xFFFFFFFFu;
static inline void ab_latch_once(void) {
    if (__builtin_expect(g_latch_frame != g.frame, 0)) {
        g_latch_frame = g.frame;
        ivar_latch(); cheap_latch(); kvar_latch(); tex_bilin_latch(); idx_latch(); vfold_latch();
    }
}
static int draw_common(const sa2v_gfx_state *st, const sa2v_gfx_draw *d, const void *upv, uint32_t upvb, const void *upi, uint32_t upib) {
    ab_latch_once();
    return draw_core(st, d, upv, upvb, upi, upib, &g.pc, 0, 0);
}

/* PIPECHECK (log_ui_draws, off by default; 2026-10-27, Chaos Drive "square glow" and black pickup square): after a draw
 * that reached the GPU, compare what the pipeline actually used (g.pc: blend key, depth, programs, textures) with what the
 * D3D state asks for. GLOWDIAG / SQUAREDIAG print the state (st->rs), not the pipeline, so a stale fast-pipe hit would
 * look right there. A mismatch is logged (24 lines max) with the draw's shape; none expected. */
static void pipecheck(const sa2v_gfx_state *st, const sa2v_gfx_draw *d, int rc, const void *v, uint32_t vb) {
    static unsigned nlog; static uint32_t nchecked;
    if (rc != 0 || !g.pc.valid || nlog >= 24) return;
    const uint32_t *rs = st->rs;
    nchecked++;
    uint32_t bkey = (rs[RS_COLORWRITE] & 15u) << 11;
    if (rs[RS_ALPHABLEND]) bkey |= 1u | (rs[RS_SRCBLEND] << 1) | (rs[RS_DESTBLEND] << 6);
    if (g.cfg.bb_alpha && !g.bb_alpha_off && !g.pc.t.is_rt && ((bkey >> 11) & 15u) == 7u) bkey |= 8u << 11;   /* as bb_alpha_key */
    const int zon = st->ds != 0 && rs[RS_ZENABLE] != 0;
    const int zf = zon ? depth_func(rs[RS_ZFUNC]) : SCE_GXM_DEPTH_FUNC_ALWAYS, zw = zon && rs[RS_ZWRITE] ? 1 : 0;
    Res *vr = res_get(st->vs), *pr = res_get(st->ps);
    const int shd_ok = vr && pr && vr->shd == g.pc.vshd && pr->shd == g.pc.pshd;
    int tex_bad = -1;
    if (g.pc.tex_valid && g.pc.pp)
        for (int i = 0; i < g.pc.pp->nlive && tex_bad < 0; i++) {
            uint32_t id = st->tex[g.pc.pp->live_reg[i]];
            Res *want = id ? res_get(id) : NULL;
            if (want && (want->kind != SA2V_RES_TEXTURE || !want->usable)) want = NULL;
            if (want != g.pc.tres[i]) tex_bad = g.pc.pp->live_reg[i];
        }
    /* shader variants are picked by constant lanes (PS c0.x = colour/texture mode, VS c140.x = texcoord source) */
    const int var_ok = !shd_ok || (shd_pick(g.pc.vshd, st->vsf) == g.pc.vpick && shd_pick_linked(g.pc.pshd, st->psf, g.pc.vshd, st->vsf) == g.pc.ppick);
    if (bkey == g.pc.bkey && zf == g.pc.zf && zw == g.pc.zw && shd_ok && var_ok && tex_bad < 0 && g.pc.stride == (d->up ? d->stride : st->stream[0].stride)) return;
    nlog++;
    float p0[3] = {0, 0, 0};
    if (v && vb >= 12u) memcpy(p0, v, 12);
    lg("PIPECHECK frame %u (%u checked) hit %d prim %u count %u up %u stride %u | state bkey %x z %d/%d | used bkey %x z %d/%d | c0.x %g c140.x %g variant %s (used %s / %s) | shaders %s (state %s/%s, used %s/%s) | texture %s s%d (state %u) | v0 %g,%g,%g",
       g.frame, nchecked, dc_last_hit, d->prim, d->prim_count, d->up, d->stride, bkey, zf, zw, g.pc.bkey, g.pc.zf, g.pc.zw,
       st->psf[0][0], st->vsf[140][0], var_ok ? "ok" : "STALE", g.pc.vp ? g.pc.vp->name : "-", g.pc.pp ? g.pc.pp->name : "-",
       shd_ok ? "ok" : "STALE", vr && vr->shd ? vr->shd->hash : "-", pr && pr->shd ? pr->shd->hash : "-",
       g.pc.vshd ? g.pc.vshd->hash : "-", g.pc.pshd ? g.pc.pshd->hash : "-",
       tex_bad < 0 ? "ok" : "STALE", tex_bad, tex_bad >= 0 ? st->tex[tex_bad] : 0u, p0[0], p0[1], p0[2]);
}

static void be_draw(void *c, const sa2v_gfx_state *st, const sa2v_gfx_draw *d) {
    (void)c;
    if (g.cfg.log_ui_draws && (d->prim == 2 || d->prim == 3)) {
        static uint64_t seen[64]; static unsigned nseen;
        uint64_t key = ((uint64_t)d->prim << 56) | ((uint64_t)d->prim_count << 24) | st->tex[0];
        unsigned i; for (i = 0; i < nseen && seen[i] != key; i++) {}
        if (i == nseen && nseen < 12) { seen[nseen++] = key; lg("DRAWDIAG line frame %u prim %u count %u texture0 %u", g.frame, d->prim, d->prim_count, st->tex[0]); }
    }
    int rc = draw_common(st, d, NULL, 0, NULL, 0);
    if (g.cfg.log_ui_draws) pipecheck(st, d, rc, NULL, 0);
    /* GLOWDIAG-VB (log_ui_draws): a 4- or 6-vertex quad from a vertex buffer sampling a 64x64 DXT1 texture (the light
     * module's sikake_24_64 disc never appeared in the UP trace of the 27 Oct run: this says whether it is a VB draw) */
    if (g.cfg.log_ui_draws && d->prim_count == 2 && (d->prim == 4 || d->prim == 5)) {
        static uint32_t seen[12]; static unsigned nseen;
        Res *tr = res_get(st->tex[0]);
        if (tr && tr->kind == SA2V_RES_TEXTURE && tr->usable && !tr->is_rt && tr->bs == 8 && tr->w == 64 && tr->h == 64) {
            unsigned i; for (i = 0; i < nseen && seen[i] != st->tex[0]; i++) {}
            if (i == nseen && nseen < 12) {
                seen[nseen++] = st->tex[0];
                const int pv = g.pc.valid && g.pc.vp && g.pc.pp;
                lg("GLOWDIAG-VB frame %u rc %d prim %u tex %u levels %u gx %d | vs %s ps %s | blend %u %u/%u alpha %u/%u/%u z %u/%u/%u | c0.x %g c140.x %g c160 %g,%g,%g,%g c161 %g,%g,%g,%g c162 %g,%g,%g,%g",
                   g.frame, rc, d->prim, st->tex[0], tr->levels, tr->gx_levels, pv ? g.pc.vp->name : "?", pv ? g.pc.pp->name : "?",
                   st->rs[RS_ALPHABLEND], st->rs[RS_SRCBLEND], st->rs[RS_DESTBLEND], st->rs[RS_ALPHATEST], st->rs[RS_ALPHAFUNC], st->rs[RS_ALPHAREF],
                   st->rs[RS_ZENABLE], st->rs[RS_ZWRITE], st->rs[RS_ZFUNC], st->psf[0][0], st->vsf[140][0], st->vsf[160][0], st->vsf[160][1], st->vsf[160][2], st->vsf[160][3], st->vsf[161][0], st->vsf[161][1], st->vsf[161][2], st->vsf[161][3], st->vsf[162][0], st->vsf[162][1], st->vsf[162][2], st->vsf[162][3]);
            }
        }
    }
    if (rc == 0) g_stats.draws++;
}
/* rv2i (docs/RV2_STAGE1.md "rv2i"): one indexed strip / list drawn n times with per-instance VS c0-3 / c12-15 / c66 (inst: n x 8 float4 = 128 B:
 * c0 c1 c2 c3 c12 c13 c14 c66 rows; only the rows the program reads are fetched). 0 = drawn; < 0 = nothing drawn (no instanced program or refused):
 * the caller draws the instances as single draws. */
/* rv2n (sa2v_gfx_backend.v2_reset): switching between &t->ws and t->v2s does NOT change GXM hardware state;
 * drop only CPU-side derived caches (fast pipe, constant sync gen, bound_prog, scissor check) while keeping actual GXM hardware trackers intact. */
static void be_v2_reset(void *c) {
    (void)c;
    g.pc.valid = 0; g.pci.valid = 0;
    vsf_gen++; psf_gen++; vsf_hmin = vsf_gen; psf_hmin = psf_gen;
    g.bound_prog = NULL;
    g.clip_set = 0;
    g.vp_set = 0;
}
static int be_draw_group(void *c, const sa2v_gfx_state *st, const sa2v_gfx_draw *d, const float *inst, uint32_t n) {
    (void)c;
    if (!n || !inst || n > 65535u) return -1;
    g.pc.valid = 0;   /* C2: dirty bits are cleared after this group draw, so the COM fast pipe must not reuse pre-group state */
    g_in.n = n; g_in.stride = 128u; g_in.data = inst;
    ab_latch_once();
    const int rc = draw_core(st, d, NULL, 0, NULL, 0, &g.pci, 0, 1);
    g_in.n = 0;
    if (rc == 0) g_stats.draws++; else rv2i_n[4]++;
    return rc;
}

/* ---------------------------------------------------------------------------------------- Stage 2a packet draws
 * draw_packet (runtime/native/sa2v_packet.h, contract docs/PHASE2_2A_CONTRACT.md, notes work/phase2/hb/RESULT.md): one
 * non-indexed DrawPrimitive of a compiled mesh set. `st` holds the packet's post-state (C1; through the submission thread the
 * worker's copy, with the record's fields written by sa2v_pkt_apply_state). What the packet saves here is phases 1-3 of the
 * draw (shader / variant pick, fixed state, target, layout, the vertex / fragment program lookups) and the texture lookups:
 * kept per packet in a slot (record pipe_cache & (PKT_SLOTS - 1); 0 = no slot, resolved every time) keyed on every state
 * word those phases read (sa2v_pkt_pipe_key) + the resource epoch; shader variants and textures are re-checked per use.
 * Everything else is resolved AT APPLY TIME exactly as for draw(): the vertex buffer's current storage (a DISCARD lock or a
 * re-upload between two uses is drawn with its new bytes, no invalidation needed), the textures' current descriptors (the
 * binding key carries the texture generation), viewport, scissor, cull, depth, samplers. Constants: the registers changed
 * since the previous draw are the front end's dirty masks OR the delta runs (pk_vmask / pk_pmask): the programs' staging
 * copies are refreshed from st exactly as after a COM draw (incrementally when the generation follows), then uploaded to
 * the default uniform buffer as draw() does (GXM: a fresh buffer per change, so the upload is the program's whole array).
 * Afterwards g.pc (the COM fast pipe) is invalid (C2): the next draw resolves fully against st. */
#define PKT_SLOTS 1024u
typedef struct { uint32_t key[SA2V_PKT_PIPE_KEYW]; PipeCache pc; } PktSlot;
static PktSlot *pk_slots; static int pk_slots_failed;          /* allocated at the first packet draw (none when 2a is off) */
static PktSlot pk_scratch;                                    /* pipe_cache 0 / no slot memory: resolved every time */
static struct { uint32_t draws, hits, misses, refused, incoherent, bad_delta; } pks;
static void be_draw_packet(void *c, const sa2v_gfx_state *st, const sa2v_pkt_record *r, const void *delta, uint32_t db) {
    (void)c;
    g.pc.valid = 0;                                           /* C2, first: every exit below leaves the fast pipe invalid */
    pks.draws++;
    if (!delta) db = 0;
    if (sa2v_pkt_delta_check(r, delta, db)) {                 /* unknown registers changed: every program refreshes fully */
        vsf_gen++; psf_gen++; vsf_hmin = vsf_gen; psf_hmin = psf_gen; g.force_consts = 1; pks.bad_delta++;
        refuse(R_UNIFORM, "packet: malformed constant delta (%u runs, %u bytes)", (unsigned)(r->ndelta_vs + r->ndelta_ps), db);
        return;
    }
    if (!sa2v_pkt_state_matches(st, r, delta, db) && pks.incoherent++ < 8u)
        lg("PKT incoherent: state vs packet (vs %u/%u ps %u/%u decl %u/%u vb %u/%u off %u/%u stride %u/%u) [frame %u]", st->vs, r->vs_id,
           st->ps, r->ps_id, st->decl, r->decl_id, st->stream[0].vb, r->vb_id, st->stream[0].offset, r->vb_offset, st->stream[0].stride, r->vb_stride, g.frame);
    if (st->dirty & SA2V_DIRTY_VSF) memcpy(pk_vmask, st->vsf_dirty, sizeof pk_vmask); else memset(pk_vmask, 0, sizeof pk_vmask);
    if (st->dirty & SA2V_DIRTY_PSF) memcpy(pk_pmask, st->psf_dirty, sizeof pk_pmask); else memset(pk_pmask, 0, sizeof pk_pmask);
    sa2v_pkt_delta_masks(r, delta, db, pk_vmask, pk_pmask);
    { uint32_t v = 0, q = 0; for (unsigned w = 0; w < SA2V_GFX_VS_F / 32u; w++) { v |= pk_vmask[w]; q |= pk_pmask[w]; } pk_vnow = v != 0; pk_pnow = q != 0; }
    PktSlot *sl = &pk_scratch;
    if (r->pipe_cache) {
        if (!pk_slots && !pk_slots_failed) {
            pk_slots = (PktSlot *)calloc(PKT_SLOTS, sizeof *pk_slots);
            if (!pk_slots) pk_slots_failed = 1;
            lg("PKT slots: %u x %u B %s", PKT_SLOTS, (unsigned)sizeof *pk_slots, pk_slots ? "allocated" : "FAILED (packets resolve every draw)");
        }
        if (pk_slots) sl = &pk_slots[r->pipe_cache & (PKT_SLOTS - 1u)];
    }
    uint32_t key[SA2V_PKT_PIPE_KEYW];
    sa2v_pkt_pipe_key(st, r, !g.cfg.pipe_any_prim, key);
    if (sl == &pk_scratch) sl->pc.valid = 0;
    ab_latch_once();
    {
        int keq = 0;
        if (!g.cfg.no_fast_pipe && sl->pc.valid && sl->pc.epoch == g.res_epoch) {
            const uint32_t *ka = (const uint32_t *)(const void *)sl->key, *kb = (const uint32_t *)(const void *)key;
            keq = 1;
            for (unsigned q = 0; q < sizeof key / 4u; q++) if (ka[q] != kb[q]) { keq = 0; break; }
        }
        pk_hit = keq;
    }
    if (!pk_hit) memcpy(sl->key, key, sizeof key);
    sa2v_gfx_draw d; memset(&d, 0, sizeof d);
    d.prim = r->prim; d.start_vertex = r->start; d.prim_count = r->count; d.vertices = sa2v_gxm_index_count(r->prim, r->count);
    const int rc = draw_core(st, &d, NULL, 0, NULL, 0, &sl->pc, 1, 0);
    if (rc == 0) { g_stats.draws++; if (dc_last_hit) pks.hits++; else pks.misses++; } else pks.refused++;
    g.pc.valid = 0;
}

/* POSTERDIAG (log_ui_draws, off by default). City Escape wall posters (POSTERM, 0x5EB7F0) are 4-vertex stride-24 UP quads
 * (+-w, +-h, z -0.5; colour; uv) whose modelview rows c0-c2 the game uploads right before each draw (0x424350). The Vita
 * draws some of them rotated 90 deg about Y at the right position; the host (same lifted code) draws them right
 * (build/set-host/draws_cdw0_f439.txt). For each such quad log what this backend used: the register file's c0-c3, the
 * vertex program's staged copy after the draw (stage_ok 0 = the staged c0-c2 differ from the register file = stale
 * constants), whether the default uniform buffer was uploaded for this draw (vsup) or was already current (cur), the
 * refresh kind (incr/full), fast-pipe hit, program, layout and the geometry. The two UP draws after a logged fast-pipe
 * hit get a short NEXT line (a stale upload shows there). Budget: 24 posters + 8 fast-pipe hits + 8 mismatches + tails. */
typedef struct { uint32_t hits, incr, full, vsup, gen, dirty0, vdirty; } PdPre;
static unsigned pd_lines, pd_posters, pd_hits, pd_bad, pd_tail;
/* signature: 4-vertex stride-24 UP quad, the four z equal and within +-4 (posters -0.5; their companion quads in the host
 * list sit at 0.05 / 2.25), not the 2D program (the HUD's z -1.x sprites) */
static int poster_sig(const sa2v_gfx_state *st, const sa2v_gfx_draw *d, const void *v, uint32_t vb) {
    if (!v || d->stride != 24u || d->vertices != 4u || vb < 96u || d->indexed) return 0;
    const uint8_t *p = (const uint8_t *)v; float z0;
    memcpy(&z0, p + 8u, 4);
    if (!(z0 >= -4.0f && z0 <= 4.0f)) return 0;
    for (unsigned n = 1; n < 4; n++) { float z; memcpy(&z, p + n * 24u + 8u, 4); if (z != z0) return 0; }
    Res *vr = res_get(st->vs);
    if (vr && vr->shd && !strcmp(vr->shd->hash, "67664a33293a")) return 0;
    return z0 == -0.5f ? 2 : 1;                       /* 2 = the POSTERM form (local z -0.5), 1 = another equal-z quad */
}
/* per frame: quads of the signature / of the POSTERM form; frames reported (be_present). The 27 Oct 13:40 run spent the whole
 * budget on two 17x15 z=0 quads at frames 2031-2040 (never a -0.5 one) long before the user reached the posters, so the
 * POSTERM form now has its own budget and the other form a small one. */
static unsigned pd_frame_quads, pd_frame_pm, pd_frames, pd_other;
static void posterdiag_pre(const sa2v_gfx_state *st, PdPre *pre) {
    pre->hits = g_stats.fast_pipe_hits; pre->incr = g_stats.consts_incr; pre->full = g_stats.consts_full; pre->vsup = g_stats.vs_uploads;
    pre->gen = vsf_gen; pre->dirty0 = st->vsf_dirty[0] & 15u; pre->vdirty = (st->dirty & SA2V_DIRTY_VSF) != 0;
}
static void posterdiag(const sa2v_gfx_state *st, const sa2v_gfx_draw *d, const void *v, int rc, const PdPre *pre, int poster) {
    if (pd_lines >= 220) return;
    const int hit = g_stats.fast_pipe_hits != pre->hits, incr = g_stats.consts_incr != pre->incr, full = g_stats.consts_full != pre->full,
              vsup = g_stats.vs_uploads != pre->vsup;
    Prog *vp = g.pc.valid ? g.pc.vp : NULL;
    int stage_ok = -1;                                   /* -1 unknown (no program / c0-c2 not read by it) */
    if (vp && vp->core) {
        Core *c = vp->core; stage_ok = 1;
        for (int r = 0; r < 3; r++) { int at = c->slot_of[r]; if (at < 0) { stage_ok = -1; break; } if (memcmp(c->stage + 4 * at, st->vsf[r], 16)) stage_ok = 0; }
    }
    const int cur = vp && vp->core && g.cur_vprog == vp && g.cur_vgen == vp->core->gen;
    const uint8_t *p = (const uint8_t *)v;
    if (!poster) {
        if (!pd_tail) return;
        pd_tail--; pd_lines++;
        float q0[3] = {0, 0, 0}; if (p && d->stride >= 12u) memcpy(q0, p, 12);
        lg("POSTERDIAG-NEXT frame %u rc %d hit %d refresh %s vsup %d cur %d stage_ok %d vs %s stride %u prim %u n %u dirty0 %x vdirty %u gen %u->%u | c0 %.3f,%.3f,%.3f,%.2f c1 %.3f,%.3f,%.3f,%.2f c2 %.3f,%.3f,%.3f,%.2f | v0 %g,%g,%g",
           g.frame, rc, hit, incr ? "incr" : full ? "full" : "none", vsup, cur, stage_ok, vp ? vp->name : "?", d->stride, d->prim, d->vertices, pre->dirty0, pre->vdirty, pre->gen, vsf_gen,
           st->vsf[0][0], st->vsf[0][1], st->vsf[0][2], st->vsf[0][3], st->vsf[1][0], st->vsf[1][1], st->vsf[1][2], st->vsf[1][3],
           st->vsf[2][0], st->vsf[2][1], st->vsf[2][2], st->vsf[2][3], q0[0], q0[1], q0[2]);
        return;
    }
    const int pm = poster == 2;                           /* the POSTERM form gets the real budget, other equal-z quads 8 lines */
    const int want = pm ? (pd_posters < 40 || (hit && pd_hits < 8) || (stage_ok == 0 && pd_bad < 8) || (rc == 0 && !cur && pd_bad < 8)) : pd_other < 8;
    if (!want) return;
    if (pm) { pd_posters++; if (hit) pd_hits++; if (stage_ok == 0 || (rc == 0 && !cur)) pd_bad++; if (hit) pd_tail = 2; } else pd_other++;
    static uint32_t hdr_decl[4]; static unsigned nhdr;    /* one header per declaration used by these quads (4 max) */
    unsigned hd; for (hd = 0; hd < nhdr && hdr_decl[hd] != st->decl; hd++) {}
    if (hd == nhdr && nhdr < 4) {                         /* per declaration: the rows the poster upload never touches, the layout */
        hdr_decl[nhdr++] = st->decl; pd_lines++;
        const sa2v_gxm_layout *lay = g.pc.valid ? g.pc.lay : NULL;
        char el[160]; int m = 0; el[0] = 0;
        for (int e = 0; lay && e < lay->n && m < (int)sizeof el - 20; e++) m += snprintf(el + m, sizeof el - (size_t)m, " u%d.%d/t%d@%d", lay->el[e].usage, lay->el[e].index, lay->el[e].type, lay->el[e].off);
        lg("POSTERDIAG-HDR frame %u vs %u/%s ps %u/%s decl %u fvf %08x layout n %d end %d:%s | c3 %g,%g,%g,%g c8 %.4f,%.4f,%.4f,%.4f c9 %.4f,%.4f,%.4f,%.4f c10 %.4f,%.4f,%.4f,%.4f c11 %.4f,%.4f,%.4f,%.4f | vs_prune %d pipe_any_prim %d",
           g.frame, st->vs, vp ? vp->name : "?", st->ps, g.pc.valid && g.pc.pp ? g.pc.pp->name : "?", st->decl, st->fvf, lay ? lay->n : -1, lay ? lay->end : -1, el,
           st->vsf[3][0], st->vsf[3][1], st->vsf[3][2], st->vsf[3][3],
           st->vsf[8][0], st->vsf[8][1], st->vsf[8][2], st->vsf[8][3], st->vsf[9][0], st->vsf[9][1], st->vsf[9][2], st->vsf[9][3],
           st->vsf[10][0], st->vsf[10][1], st->vsf[10][2], st->vsf[10][3], st->vsf[11][0], st->vsf[11][1], st->vsf[11][2], st->vsf[11][3],
           g.cfg.vs_prune, g.cfg.pipe_any_prim);
    }
    float q[4][3], uv[4][2]; uint32_t col[4];
    for (unsigned n = 0; n < 4; n++) { memcpy(q[n], p + n * 24u, 12); memcpy(&col[n], p + n * 24u + 12, 4); memcpy(uv[n], p + n * 24u + 16, 8); }
    /* the copy GXM fetches: the bytes in the frame ring after draw_common (same as `v` unless the copy went wrong) */
    float rq[4][3] = {{0, 0, 0}, {0, 0, 0}, {0, 0, 0}, {0, 0, 0}}; int ring_same = -1;
    if (rc == 0 && g_last_upv && g_last_upvb >= 96u) { ring_same = memcmp(g_last_upv, p, 96) == 0; for (unsigned n = 0; n < 4; n++) memcpy(rq[n], g_last_upv + n * 24u, 12); }
    pd_lines += 3;
    lg("POSTERDIAG-RING #%u same %d stride %u (GXM stream 0 stride %u) ring %g,%g,%g | %g,%g,%g | %g,%g,%g | %g,%g,%g", pd_posters, ring_same, d->stride,
       g.pc.valid && g.pc.vpr ? g.pc.vpr->stride : 0u, rq[0][0], rq[0][1], rq[0][2], rq[1][0], rq[1][1], rq[1][2], rq[2][0], rq[2][1], rq[2][2], rq[3][0], rq[3][1], rq[3][2]);
    lg("POSTERDIAG frame %u #%u rc %d hit %d refresh %s vsup %d cur %d stage_ok %d dirty0 %x vdirty %u gen %u->%u vs %s decl %u tex %u c140.x %g vp %u,%u %ux%u sc %u:%d,%d..%d,%d tgt %s | c0 %.3f,%.3f,%.3f,%.2f c1 %.3f,%.3f,%.3f,%.2f c2 %.3f,%.3f,%.3f,%.2f c3 %g,%g,%g,%g",
       g.frame, pd_posters, rc, hit, incr ? "incr" : full ? "full" : "none", vsup, cur, stage_ok, pre->dirty0, pre->vdirty, pre->gen, vsf_gen, vp ? vp->name : "?", st->decl, st->tex[0], st->vsf[140][0],
       st->vp.x, st->vp.y, st->vp.w, st->vp.h, st->rs[RS_SCISSOR], st->scissor.left, st->scissor.top, st->scissor.right, st->scissor.bottom, g.scene_open ? (g.scene_tgt.is_rt ? "rt" : "bb") : "none",
       st->vsf[0][0], st->vsf[0][1], st->vsf[0][2], st->vsf[0][3], st->vsf[1][0], st->vsf[1][1], st->vsf[1][2], st->vsf[1][3],
       st->vsf[2][0], st->vsf[2][1], st->vsf[2][2], st->vsf[2][3], st->vsf[3][0], st->vsf[3][1], st->vsf[3][2], st->vsf[3][3]);
    lg("POSTERDIAG-GEO #%u prim %u blend %u %u/%u z %u/%u/%u cull %u quad %g,%g,%g | %g,%g,%g | %g,%g,%g | %g,%g,%g col %08x %08x %08x %08x uv %g,%g %g,%g %g,%g %g,%g",
       pd_posters, d->prim, st->rs[RS_ALPHABLEND], st->rs[RS_SRCBLEND], st->rs[RS_DESTBLEND], st->rs[RS_ZENABLE], st->rs[RS_ZWRITE], st->rs[RS_ZFUNC], st->rs[RS_CULL], q[0][0], q[0][1], q[0][2], q[1][0], q[1][1], q[1][2], q[2][0], q[2][1], q[2][2], q[3][0], q[3][1], q[3][2],
       col[0], col[1], col[2], col[3], uv[0][0], uv[0][1], uv[1][0], uv[1][1], uv[2][0], uv[2][1], uv[3][0], uv[3][1]);
}

/* Diagnostic-only capture of the actual GPU texture allocation for an additive
 * full-UV 2D glow. The frontend's transient store is normally gone by this draw.
 * Linearize DXT blocks into a standard DDS; texture memory is only read here.
 * One capture per resource generation, at most eight per process. */
static void glow_gpu_capture(const sa2v_gfx_state *st, const sa2v_gfx_draw *d, const void *v, uint32_t vb) {
    if (!g.cfg.log_ui_draws || !v || d->stride != 24u || d->prim != 5u || d->vertices != 4u || vb < 96u ||
        !st->rs[RS_ALPHABLEND] || st->rs[RS_SRCBLEND] != 5u || st->rs[RS_DESTBLEND] != 2u || st->psf[0][0] != 0.0f) return;
    Res *pr = res_get(st->ps), *tr = res_get(st->tex[0]);
    if (!pr || !pr->shd || strcmp(pr->shd->hash, "01e8e2a2fc22") || !tr || tr->is_rt || !tr->mem || tr->bs != 8 ||
        tr->w > 128u || tr->h > 128u || tr->w < 32u || tr->h < 32u) return;
    static const float uv[4][2] = {{0,0},{0,1},{1,0},{1,1}};
    for (unsigned i = 0; i < 4; i++) if (memcmp((const uint8_t *)v + i * 24u + 16u, uv[i], 8)) return;
    static uint64_t seen[8]; static unsigned count;
    const uint64_t key = ((uint64_t)st->tex[0] << 32) | tr->gen;
    for (unsigned i = 0; i < count; i++) if (seen[i] == key) return;
    if (count >= 8u) return;
    seen[count++] = key;
    char path[112], shot[112];
    snprintf(path, sizeof path, "ux0:data/sa2v/glow-gpu-%u-%u.dds", st->tex[0], tr->gen);
    snprintf(shot, sizeof shot, "ux0:data/sa2v/glow-gpu-%u-%u.bmp", st->tex[0], tr->gen);
    uint32_t hdr[32] = {0};
    hdr[0] = 0x20534444u; hdr[1] = 124u; hdr[2] = 0x000A1007u;
    hdr[3] = tr->h; hdr[4] = tr->w; hdr[5] = ((tr->w + 3u) / 4u) * ((tr->h + 3u) / 4u) * 8u;
    hdr[7] = (uint32_t)tr->gx_levels; hdr[19] = 32u; hdr[20] = 4u; hdr[21] = 0x31545844u;
    hdr[27] = tr->gx_levels > 1 ? 0x00401008u : 0x1000u;
    FILE *f = fopen(path, "wb");
    int ok = f && fwrite(hdr, 1, sizeof hdr, f) == sizeof hdr;
    for (unsigned level = 0; ok && level < (unsigned)tr->gx_levels; level++) {
        const uint32_t w = (tr->w >> level) ? tr->w >> level : 1u, h = (tr->h >> level) ? tr->h >> level : 1u;
        const uint32_t bw = (w + 3u) / 4u, bh = (h + 3u) / 4u, off = dxt_level_offset(tr->w, tr->h, level, 8u);
        if ((uint64_t)off + (uint64_t)bw * bh * 8u > tr->mem_bytes) { ok = 0; break; }
        for (unsigned y = 0; ok && y < bh; y++) for (unsigned x = 0; ok && x < bw; x++)
            ok = fwrite(tr->mem + off + 8u * sa2v_gxm_morton(x, y, bw, bh), 1, 8, f) == 8u;
    }
    if (f && fclose(f)) ok = 0;
    int unit = -1;
    for (int i = 0; g.pc.valid && g.pc.pp && i < g.pc.pp->nlive; i++)
        if (g.pc.pp->live_reg[i] == 0) unit = g.pc.pp->live_unit[i];
    const void *submitted = unit >= 0 && unit < 8 && (diag_submitted_mask & (1u << unit)) ?
                            sceGxmTextureGetData(&diag_submitted_texture[unit]) : NULL;
    lg("GLOWGPU frame %u tex %u gen %u %ux%u levels %d uploaded %x mem %p descriptor %p submitted %p unit %d pointer_match %d bytes %u dds %s ok %d shot %s",
       g.frame, st->tex[0], tr->gen, tr->w, tr->h, tr->gx_levels, tr->uploaded, tr->mem,
       sceGxmTextureGetData(&tr->tex), submitted, unit, submitted == tr->mem, tr->mem_bytes, path, ok, shot);
    static uint32_t shot_frame = UINT32_MAX;
    if (ok && shot_frame != g.frame) { shot_frame = g.frame; sa2v_gxm_request_shot(shot); }
}

static void be_draw_up(void *c, const sa2v_gfx_state *st, const sa2v_gfx_draw *d, const void *v, uint32_t vb, const void *ix, uint32_t ib);
/* rq_up (docs/NATIVE_RQ.md): the producer wrote the vertices / indices into the frame ring itself */
static int be_up_ring(void *c, uint8_t **base, uint32_t *slice, uint32_t *ns) {
    (void)c; if (!g.ring || !g.ring_slice || !g.ring_ns || g.broken) return 0;
    *base = g.ring; *slice = g.ring_slice; *ns = g.ring_ns; return 1;
}
static void be_up_split(void *c, uint32_t split) { (void)c; g.up_split = split; g.ring_pos = split; }   /* (after Present: the next frame's allocations start here) */
static void be_draw_up_placed(void *c, const sa2v_gfx_state *st, const sa2v_gfx_draw *d, uint32_t voff, uint32_t vb, uint32_t ioff, uint32_t ib, uint32_t mx) {
    if (!g.ring || (uint64_t)voff + vb > (uint64_t)g.ring_slice * g.ring_ns || (uint64_t)ioff + ib > (uint64_t)g.ring_slice * g.ring_ns) { sa2v_rq_up_n[10]++; return; }
    g_pl.on = 1; g_pl.mx = mx;
    be_draw_up(c, st, d, g.ring + voff, vb, ib ? g.ring + ioff : NULL, ib);
    g_pl.on = 0;
}
static void be_draw_up(void *c, const sa2v_gfx_state *st, const sa2v_gfx_draw *d, const void *v, uint32_t vb, const void *ix, uint32_t ib) {
    (void)c;
    int line_diag = 0;
    if (g.cfg.log_ui_draws && (d->prim == 2 || d->prim == 3)) {
        static uint64_t seen[64]; static unsigned nseen;
        uint64_t key = ((uint64_t)d->prim << 56) | ((uint64_t)d->prim_count << 24) | st->tex[0];
        unsigned i; for (i = 0; i < nseen && seen[i] != key; i++) {}
        if (i == nseen && nseen < 12) {
            seen[nseen++] = key;
            line_diag = 1;
            Res *tr = res_get(st->tex[0]);
            if (v && d->stride >= 16u && d->vertices >= 2u && vb >= 2u * d->stride) {
                const uint8_t *p = (const uint8_t *)v; float a[3], b[3]; uint32_t ca, cb;
                Res *vr = res_get(st->vs), *pr = res_get(st->ps);
                memcpy(a, p, 12); memcpy(&ca, p + 12, 4);
                memcpy(b, p + d->stride, 12); memcpy(&cb, p + d->stride + 12, 4);
                lg("DRAWDIAG line-UP frame %u prim %u count %u vs %u/%s ps %u/%s tex %u %ux%u fmt %08x stride %u decl %u fvf %08x v0 %.2f,%.2f,%.2f/%08x v1 %.2f,%.2f,%.2f/%08x blend %u src %u dst %u z %u/%u func %u vp %u,%u %ux%u %.2f..%.2f sc %d,%d..%d,%d cull %u alpha %u/%u/%u cwrite %u vsC0 %.3f,%.3f,%.3f,%.3f C1 %.3f,%.3f,%.3f,%.3f C2 %.3f,%.3f,%.3f,%.3f C3 %.3f,%.3f,%.3f,%.3f C4 %.3f,%.3f,%.3f,%.3f C5 %.3f,%.3f,%.3f,%.3f C6 %.3f,%.3f,%.3f,%.3f C7 %.3f,%.3f,%.3f,%.3f",
                   g.frame, d->prim, d->prim_count, st->vs, vr && vr->shd ? vr->shd->hash : "-", st->ps, pr && pr->shd ? pr->shd->hash : "-",
                   st->tex[0], tr ? tr->w : 0, tr ? tr->h : 0,
                   tr ? tr->fmt : 0, d->stride, st->decl, st->fvf,
                   a[0], a[1], a[2], ca, b[0], b[1], b[2], cb,
                   st->rs[27], st->rs[19], st->rs[20], st->rs[7], st->rs[14], st->rs[23],
                   st->vp.x, st->vp.y, st->vp.w, st->vp.h, st->vp.minz, st->vp.maxz,
                   st->scissor.left, st->scissor.top, st->scissor.right, st->scissor.bottom,
                   st->rs[RS_CULL], st->rs[RS_ALPHATEST], st->rs[RS_ALPHAFUNC], st->rs[RS_ALPHAREF], st->rs[RS_COLORWRITE],
                   st->vsf[0][0], st->vsf[0][1], st->vsf[0][2], st->vsf[0][3],
                   st->vsf[1][0], st->vsf[1][1], st->vsf[1][2], st->vsf[1][3],
                   st->vsf[2][0], st->vsf[2][1], st->vsf[2][2], st->vsf[2][3],
                   st->vsf[3][0], st->vsf[3][1], st->vsf[3][2], st->vsf[3][3],
                   st->vsf[4][0], st->vsf[4][1], st->vsf[4][2], st->vsf[4][3],
                   st->vsf[5][0], st->vsf[5][1], st->vsf[5][2], st->vsf[5][3],
                   st->vsf[6][0], st->vsf[6][1], st->vsf[6][2], st->vsf[6][3],
                   st->vsf[7][0], st->vsf[7][1], st->vsf[7][2], st->vsf[7][3]);
                lg("DRAWDIAG projection c8 %.3f,%.3f,%.3f,%.3f c9 %.3f,%.3f,%.3f,%.3f c10 %.3f,%.3f,%.3f,%.3f c11 %.3f,%.3f,%.3f,%.3f",
                   st->vsf[8][0], st->vsf[8][1], st->vsf[8][2], st->vsf[8][3],
                   st->vsf[9][0], st->vsf[9][1], st->vsf[9][2], st->vsf[9][3],
                   st->vsf[10][0], st->vsf[10][1], st->vsf[10][2], st->vsf[10][3],
                   st->vsf[11][0], st->vsf[11][1], st->vsf[11][2], st->vsf[11][3]);
                lg("DRAWDIAG line-UP uvpath c0.x %g c140.x %g c160 %g,%g,%g,%g c161 %g,%g,%g,%g c162 %g,%g,%g,%g", st->psf[0][0], st->vsf[140][0], st->vsf[160][0], st->vsf[160][1], st->vsf[160][2], st->vsf[160][3], st->vsf[161][0], st->vsf[161][1], st->vsf[161][2], st->vsf[161][3], st->vsf[162][0], st->vsf[162][1], st->vsf[162][2], st->vsf[162][3]);
                if (vr && pr && vr->shd && pr->shd && !strcmp(vr->shd->hash, "5507882cdba5") &&
                    !strcmp(pr->shd->hash, "04e3f495412a"))
                    lg("DRAWDIAG mech constants c40 %.3g,%.3g,%.3g,%.3g c42 %.3g,%.3g,%.3g,%.3g c44 %.3g,%.3g,%.3g,%.3g c46 %.3g,%.3g,%.3g,%.3g c66 %.3g,%.3g,%.3g,%.3g c68 %.3g,%.3g,%.3g,%.3g",
                       st->vsf[40][0], st->vsf[40][1], st->vsf[40][2], st->vsf[40][3],
                       st->vsf[42][0], st->vsf[42][1], st->vsf[42][2], st->vsf[42][3],
                       st->vsf[44][0], st->vsf[44][1], st->vsf[44][2], st->vsf[44][3],
                       st->vsf[46][0], st->vsf[46][1], st->vsf[46][2], st->vsf[46][3],
                       st->vsf[66][0], st->vsf[66][1], st->vsf[66][2], st->vsf[66][3],
                       st->vsf[68][0], st->vsf[68][1], st->vsf[68][2], st->vsf[68][3]);
            } else lg("DRAWDIAG line-UP frame %u prim %u count %u tex %u stride %u decl %u fvf %08x", g.frame, d->prim, d->prim_count, st->tex[0], d->stride, st->decl, st->fvf);
        }
    }
    if (g.cfg.log_ui_draws && v && d->stride == 24 && d->vertices == 4 && vb >= 96) {
        static uint64_t seen[32]; static unsigned nseen;
        const uint8_t *p = (const uint8_t *)v;
        float z0; memcpy(&z0, p + 8, 4);
        float umin = 1e30f, umax = -1e30f, vmin = 1e30f, vmax = -1e30f;
        if (z0 != 0.0f) for (unsigned n = 0; n < 4; n++) {
            float q[3]; memcpy(q, p + n * 24u, 12);
            if (q[2] != z0) { umin = 1e30f; break; }
            float u = q[0] / z0, vv = q[1] / z0;
            if (u < umin) umin = u;
            if (u > umax) umax = u;
            if (vv < vmin) vmin = vv;
            if (vv > vmax) vmax = vv;
        }
        /* log_ui_draws=1 traces the original left half; =2 additionally covers the far-right
         * pickup slots where the player sees white placeholders. Keep the larger capture opt-in. */
        const int pickup_right = g.cfg.log_ui_draws >= 2;
        const int in_pickup_strip = pickup_right
            ? (umin > 600.0f && umax < 960.0f && vmin > 400.0f && vmax < 530.0f)
            : (umin > 350.0f && umax < 700.0f && vmin > 350.0f && vmax < 490.0f);
        if (nseen < 32 && in_pickup_strip && umax - umin < 100.0f && vmax - vmin < 100.0f) {
            uint64_t key = ((uint64_t)st->tex[0] << 32) ^ ((uint64_t)(uint16_t)(umin * 2.0f) << 16) ^ (uint16_t)(vmin * 2.0f);
            unsigned i; for (i = 0; i < nseen && seen[i] != key; i++) {}
            if (i == nseen && nseen < 32) {
                seen[nseen++] = key; uint32_t color; memcpy(&color, p + 12, 4);
                lg("DRAWDIAG sprite frame %u prim %u tex0 %u bounds %.1f,%.1f..%.1f,%.1f z %.3f color %08x stride %u", g.frame, d->prim, st->tex[0], umin, vmin, umax, vmax, z0, color, d->stride);
                { Res *vr = res_get(st->vs), *pr = res_get(st->ps); float uv0[2]; memcpy(uv0, p + 16, 8);
                  lg("DRAWDIAG sprite uvpath vs %u/%s ps %u/%s c0.x %g c140.x %g c160 %g,%g,%g,%g c161 %g,%g,%g,%g c162 %g,%g,%g,%g uv0 %g,%g blend %u %u/%u alpha %u/%u/%u z %u/%u/%u",
                     st->vs, vr && vr->shd ? vr->shd->hash : "-", st->ps, pr && pr->shd ? pr->shd->hash : "-", st->psf[0][0], st->vsf[140][0], st->vsf[160][0], st->vsf[160][1], st->vsf[160][2], st->vsf[160][3], st->vsf[161][0], st->vsf[161][1], st->vsf[161][2], st->vsf[161][3], st->vsf[162][0], st->vsf[162][1], st->vsf[162][2], st->vsf[162][3], uv0[0], uv0[1],
                     st->rs[RS_ALPHABLEND], st->rs[RS_SRCBLEND], st->rs[RS_DESTBLEND], st->rs[RS_ALPHATEST], st->rs[RS_ALPHAFUNC], st->rs[RS_ALPHAREF],
                     st->rs[RS_ZENABLE], st->rs[RS_ZWRITE], st->rs[RS_ZFUNC]); }
                for (unsigned s = 0; s < 8; s++) if (st->tex[s]) {
                    Res *r = res_get(st->tex[s]);
                    lg("DRAWDIAG tex%u id %u %ux%u fmt %u levels %u", s, st->tex[s], r ? r->w : 0, r ? r->h : 0, r ? r->fmt : 0, r ? r->levels : 0);
                }
            }
        }
    }
    /* SQUAREDIAG (log_ui_draws, off by default): the misplaced white square above the collector icons is a stride-16
     * (position + colour, no UV) 4-vertex UP quad drawn through the model vertex program 5507882cdba5 with a texture
     * bound (Vita PICKUPDRAW/DRAWDIAG, 27 Oct). Its UV can only come from the texture-matrix path (c140.x mode,
     * c160..162 applied to the (0,0,0,1) default input), so log that state, the colours and the sampled texture's
     * identity; 2D-program (67664a33293a) quads are the ordinary HUD and are skipped. One line per texture, 8 max. */
    if (g.cfg.log_ui_draws && v && d->stride == 16u && d->vertices == 4u && vb >= 64u && st->tex[0]) {
        static uint32_t seen[8]; static unsigned nseen;
        Res *vr = res_get(st->vs);
        unsigned i; for (i = 0; i < nseen && seen[i] != st->tex[0]; i++) {}
        if (i == nseen && nseen < 8 && vr && vr->shd && strcmp(vr->shd->hash, "67664a33293a")) {
            seen[nseen++] = st->tex[0];
            const uint8_t *p = (const uint8_t *)v; float q[4][3]; uint32_t col[4];
            for (unsigned n = 0; n < 4; n++) { memcpy(q[n], p + n * 16u, 12); memcpy(&col[n], p + n * 16u + 12, 4); }
            Res *tr = res_get(st->tex[0]), *pr = res_get(st->ps);
            lg("SQUAREDIAG frame %u tex %u %ux%u fmt %08x levels %u gx %d uploaded %x | vs %u/%s ps %u/%s | blend %u %u/%u alpha %u/%u/%u z %u/%u/%u cull %u | "
               "c0.x %g c140.x %g c160 %g,%g,%g,%g c161 %g,%g,%g,%g c162 %g,%g,%g,%g | smp addr %u/%u mag %u min %u | v %g,%g,%g %g,%g,%g %g,%g,%g %g,%g,%g col %08x %08x %08x %08x",
               g.frame, st->tex[0], tr ? tr->w : 0, tr ? tr->h : 0, tr ? tr->fmt : 0, tr ? tr->levels : 0, tr ? tr->gx_levels : 0, tr ? tr->uploaded : 0,
               st->vs, vr->shd->hash, st->ps, pr && pr->shd ? pr->shd->hash : "-",
               st->rs[RS_ALPHABLEND], st->rs[RS_SRCBLEND], st->rs[RS_DESTBLEND], st->rs[RS_ALPHATEST], st->rs[RS_ALPHAFUNC], st->rs[RS_ALPHAREF],
               st->rs[RS_ZENABLE], st->rs[RS_ZWRITE], st->rs[RS_ZFUNC], st->rs[RS_CULL], st->psf[0][0], st->vsf[140][0], st->vsf[160][0], st->vsf[160][1], st->vsf[160][2], st->vsf[160][3], st->vsf[161][0], st->vsf[161][1], st->vsf[161][2], st->vsf[161][3], st->vsf[162][0], st->vsf[162][1], st->vsf[162][2], st->vsf[162][3],
               st->ss[0][SS_ADDRU], st->ss[0][SS_ADDRV], st->ss[0][SS_MAG], st->ss[0][SS_MIN],
               q[0][0], q[0][1], q[0][2], q[1][0], q[1][1], q[1][2], q[2][0], q[2][1], q[2][2], q[3][0], q[3][1], q[3][2], col[0], col[1], col[2], col[3]);
        }
    }
    if (g.cfg.debug_white_tex && (g.frame % 20) == 0 && v && vb >= 24) {   /* diagnostics: constants and the first vertex */
        const uint8_t *p = (const uint8_t *)v; float pos[3]; memcpy(pos, p, 12);
        lg("dbg frame %u: c0.x %g c70 %g %g %g %g c74.x %g | v0 pos %g %g %g colour bytes %02x %02x %02x %02x uv %g",
           g.frame, st->psf[0][0], st->psf[70][0], st->psf[70][1], st->psf[70][2], st->psf[70][3], st->psf[74][0],
           pos[0], pos[1], pos[2], p[12], p[13], p[14], p[15], *(const float *)(p + 16));
    }
    const int pd_sig = g.cfg.log_ui_draws ? poster_sig(st, d, v, vb) : 0;
    const int pd_on = g.cfg.log_ui_draws && (pd_tail || pd_sig) && pd_lines < 80;
    if (pd_sig) { pd_frame_quads++; if (pd_sig == 2) pd_frame_pm++; }
    PdPre pd_pre = {0, 0, 0, 0, 0, 0, 0}; if (pd_on) posterdiag_pre(st, &pd_pre);
    int rc = draw_common(st, d, v, vb, ix, ib);
    if (g.cfg.log_ui_draws) { pipecheck(st, d, rc, v, vb); if (rc == 0) glow_gpu_capture(st, d, v, vb); }
    if (pd_on) posterdiag(st, d, v, rc, &pd_pre, pd_sig);
    /* GLOWDIAG (log_ui_draws, off by default): the Chaos Drive's round glow is a 4-vertex UP quad textured with
     * objtex_common's 64x64 DXT1 `sikake_24_64`, a disc whose corners are DXT1 punch-through transparent (block (0,0):
     * c0 0x0000, c1 0x0001, every index 3) drawn SRC_ALPHA/INV_SRC_ALPHA by the game's shared light module (0x6BC450).
     * The Vita draws it as a hard square. Log the first draws binding any such transparent-corner 64x64 DXT1 texture
     * with the programs, constants, states and vertices this backend used, so the device run says what differs. */
    if (g.cfg.log_ui_draws && v && d->vertices == 4 && (d->stride == 24 || d->stride == 32) && vb >= 4u * d->stride) {
        static uint32_t seen_id[16]; static uint8_t seen_n[16]; static unsigned nseen, nlines;   /* any 64x64 DXT1 quad since 27 Oct 13:00 */
        Res *tr = res_get(st->tex[0]);
        if (nlines < 40 && tr && tr->kind == SA2V_RES_TEXTURE && tr->usable && !tr->is_rt && tr->mem && tr->bs == 8 && tr->w == 64 && tr->h == 64) {
            uint8_t b0[8]; memcpy(b0, tr->mem, 8);                /* block (0,0) sits at Morton index 0 */
            uint32_t c0 = b0[0] | (uint32_t)b0[1] << 8, c1 = b0[2] | (uint32_t)b0[3] << 8;
            int corner = c0 <= c1 && b0[4] == 0xFF && b0[5] == 0xFF && b0[6] == 0xFF && b0[7] == 0xFF;
            unsigned i; for (i = 0; i < nseen && seen_id[i] != st->tex[0]; i++) {}
            /* only blended quads or transparent-corner discs: the 27 Oct 13:40 run spent the 40 lines on opaque road and
             * wall strips (uv 0..20, blend off), which the lead then read as the glow with blending lost */
            if ((corner || st->rs[RS_ALPHABLEND]) && (i < nseen ? seen_n[i] < 3 : nseen < 16)) {
                if (i == nseen) { seen_id[nseen] = st->tex[0]; seen_n[nseen] = 0; nseen++; }
                seen_n[i]++; nlines++;
                const uint8_t *p = (const uint8_t *)v; const uint32_t s = d->stride;
                float q[4][3], uv[4][2]; uint32_t col[4];
                for (unsigned n = 0; n < 4; n++) { memcpy(q[n], p + n * s, 12); memcpy(&col[n], p + n * s + 12, 4); memcpy(uv[n], p + n * s + s - 8, 8); }
                const int pv = g.pc.valid && g.pc.vp && g.pc.pp;
                lg("GLOWDIAG frame %u rc %d tex %u 64x64 DXT1 levels %u gx %d uploaded %x block0 %02x%02x%02x%02x%02x%02x%02x%02x | vs %s ps %s | "
                   "blend %u %u/%u alpha %u/%u/%u z %u/%u/%u cull %u | c0.x %g c140.x %g | smp addr %u/%u mag %u min %u mip %u | stride %u "
                   "v0 %g,%g,%g v1 %g,%g,%g v2 %g,%g,%g v3 %g,%g,%g d12 %08x %08x %08x %08x uv %g,%g %g,%g %g,%g %g,%g | corner %d c160 %g,%g,%g,%g c161 %g,%g,%g,%g c162 %g,%g,%g,%g",
                   g.frame, rc, st->tex[0], tr->levels, tr->gx_levels, tr->uploaded, b0[0], b0[1], b0[2], b0[3], b0[4], b0[5], b0[6], b0[7],
                   pv ? g.pc.vp->name : "?", pv ? g.pc.pp->name : "?",
                   st->rs[RS_ALPHABLEND], st->rs[RS_SRCBLEND], st->rs[RS_DESTBLEND], st->rs[RS_ALPHATEST], st->rs[RS_ALPHAFUNC], st->rs[RS_ALPHAREF],
                   st->rs[RS_ZENABLE], st->rs[RS_ZWRITE], st->rs[RS_ZFUNC], st->rs[RS_CULL], st->psf[0][0], st->vsf[140][0],
                   st->ss[0][SS_ADDRU], st->ss[0][SS_ADDRV], st->ss[0][SS_MAG], st->ss[0][SS_MIN], st->ss[0][SS_MIP], s,
                   q[0][0], q[0][1], q[0][2], q[1][0], q[1][1], q[1][2], q[2][0], q[2][1], q[2][2], q[3][0], q[3][1], q[3][2],
                   col[0], col[1], col[2], col[3], uv[0][0], uv[0][1], uv[1][0], uv[1][1], uv[2][0], uv[2][1], uv[3][0], uv[3][1], corner, st->vsf[160][0], st->vsf[160][1], st->vsf[160][2], st->vsf[160][3], st->vsf[161][0], st->vsf[161][1], st->vsf[161][2], st->vsf[161][3], st->vsf[162][0], st->vsf[162][1], st->vsf[162][2], st->vsf[162][3]);
            }
        }
    }
    if (line_diag) {
        lg("DRAWDIAG line-UP target frame %u backbuffer %u rt %d id %u %ux%u",
           g.frame, g.scene_tgt.is_rt ? 0u : 1u, g.scene_tgt.rtidx, g.scene_rt_id,
           g.scene_tgt.w, g.scene_tgt.h);
        lg("DRAWDIAG line-UP result %d frame %u", rc, g.frame);
    }
    if (rc == 0) { g_stats.draws++; g_stats.draws_up++; }
}

/* ---------------------------------------------------------------------------------------- screenshots */
/* sa2v_gxm_request_shot(path): the frame of the next Present is written to `path` as a 24-bit BMP.
 * GPUSTAT (gpu1 run, 2026-10-23) showed each shot costing the game thread ~0.7-1.5 s inside Present (sceGxmFinish, 2 MB of
 * uncached CDRAM reads, a 1.5 MB ux0 write): with shots=3 that was ~100 ms per frame of a 3 fps cutscene. Now a low-priority
 * writer thread does it: Present only hands over the buffer; the writer waits until the display callback has seen that frame
 * (GPU finished), then converts and writes. The game waits only if it wants to render into that buffer again (NBUF-1 frames
 * later) before the writer is done (GPUSTAT "shot wait"). If the thread cannot be created, the old synchronous path runs. */
static char g_shot[128];
void sa2v_gxm_request_shot(const char *path) { snprintf(g_shot, sizeof g_shot, "%s", path); }
#define SHOT_ROWS 32
static void write_shot(const uint32_t *fb, const char *path) {
    static uint32_t in[W * SHOT_ROWS];
    static uint8_t out[W * 3 * SHOT_ROWS];
    uint8_t hdr[54] = {'B', 'M'}; uint32_t v = 54 + W * H * 3;
    memcpy(hdr + 2, &v, 4); v = 54; memcpy(hdr + 10, &v, 4); v = 40; memcpy(hdr + 14, &v, 4);
    int32_t ww = W, hh = H; memcpy(hdr + 18, &ww, 4); memcpy(hdr + 22, &hh, 4);
    uint16_t planes = 1, bpp = 24; memcpy(hdr + 26, &planes, 2); memcpy(hdr + 28, &bpp, 2);
    SceUID fd = sceIoOpen(path, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0777);
    if (fd < 0) return;
    sceIoWrite(fd, hdr, 54);
    for (int y0 = 0; y0 < H; y0 += SHOT_ROWS) {   /* BMP rows go bottom-up: file rows y0.. = framebuffer rows H-1-y0 down */
        const int n = H - y0 < SHOT_ROWS ? H - y0 : SHOT_ROWS;
        const int top = H - y0 - n;                  /* first framebuffer row of this block */
        memcpy(in, fb + (size_t)top * W, (size_t)n * W * 4);
        for (int r = 0; r < n; r++) {
            const uint32_t *src = in + (size_t)(n - 1 - r) * W; uint8_t *row = out + (size_t)r * W * 3;
            for (int x = 0; x < W; x++) { uint32_t p = src[x]; row[3 * x] = (p >> 16) & 0xFF; row[3 * x + 1] = (p >> 8) & 0xFF; row[3 * x + 2] = p & 0xFF; }
        }
        sceIoWrite(fd, out, (SceSize)n * W * 3);
    }
    sceIoClose(fd);
}
/* ---- pt1205j S3d: the picker veil (runtime/native/sa2v_veil.h). sa2v_gxm_veil_request() (game thread, when a picker opens) asks for the frame of the next Present;
 * shot_take hands that frame to the screenshot writer thread (low priority, any core) as a job of kind 1: it waits for the GPU, reads a sparse sample of the colour
 * surface, blurs and tints (sa2v_veil_build) into g_veil_img. The next Present (this thread) copies the image into the veil texture (veil_apply) and only then
 * sa2v_gxm_veil_ready() turns 1. Nothing here runs per frame; a request while the writer is busy waits for a later Present. A new request invalidates a job
 * still running for the old one (g_veil_seq). */
static volatile int g_veil_req;
static volatile int g_veil_ready;
static volatile int g_veil_done;
static volatile uint32_t g_veil_seq;
static volatile uint32_t g_veil_id;               /* resource id of the veil texture (0 = none) */
static uint32_t g_veil_img[SA2V_VEIL_W * SA2V_VEIL_H], g_veil_tmp[SA2V_VEIL_W * SA2V_VEIL_H];
static volatile int shot_kind;                    /* 0 = a BMP screenshot, 1 = a veil capture */
static volatile uint32_t shot_veil_seq;
static uint32_t g_veil_frame_draws;               /* draws of the frame being presented (be_present) */
int sa2v_gxm_veil_min_draws;                      /* run.cfg cw_veil_hold=1 sets 3: never capture a loader-loop frame (clear + the hidden loading display's <= 2 sprites) */
static uint32_t shot_veil_frame, shot_veil_draws, shot_veil_scenes;   /* the captured frame (VEIL capture line) */
/* pt1205j CW veil grab (run.cfg cw_veil_hold=2): the main menu stops drawing on the very frame the Chao World picker opens (its costume chips load
 * in loader loops that Present black frames), so a capture on any later Present is black (Vita pt1205jn x2: VEIL capture frames 4088 / 4090
 * mean rgb 1 1 0). The grab reads the LAST PRESENTED buffer instead, on the game thread before the picker opens: it is a menu frame, nothing
 * renders into it (g.back is a different buffer) and the GPU is waited for. The picture is built here (one ~10-45 ms step at the open) and
 * written into the texture on the next Present (veil_apply); the picker's own request that follows inside the open is swallowed once. */
static volatile int shot_state;                /* (defined with the screenshot writer below) */
int sa2v_gxm_veil_grab_alpha = 102, sa2v_gxm_veil_grab_gain = 461;   /* option C (lighter tint 0.40, lights x1.8); run.cfg cw_veil_tint=A,G */
static volatile int g_veil_grab_lock;             /* 1 = ignore the next request (the picker's own, inside the open) */
static volatile uint32_t g_veil_grab_q;
static uint32_t g_veil_grab_tmp[SA2V_VEIL_W * SA2V_VEIL_H];
void sa2v_gxm_veil_request(void) {
    if (g_veil_grab_lock) {
        g_veil_grab_lock = 0;
        if (g_queued - g_veil_grab_q < 120u) { lg("VEIL request swallowed: the grabbed frame is used"); return; }
    }
    g_veil_seq++; g_veil_ready = 0; g_veil_done = 0; __sync_synchronize(); g_veil_req = 1;
}
int sa2v_gxm_veil_grab_front(void) {
    if (!g_queued || !g.color[0]) return 0;
    if (shot_state && shot_kind == 1) { lg("VEIL grab skipped: a capture is being built"); return 0; }
    const int b = (g.back + NBUF - 1) % NBUF;
    const uint32_t q = g_queued, t0 = now32();
    for (int k = 0; k < 200 && (int32_t)(cb_n - q) < 0; k++) sceKernelDelayThread(500);   /* <= 100 ms for the GPU to finish that frame */
    if ((int32_t)(cb_n - q) < 0) { lg("VEIL grab skipped: frame %u not finished by the GPU", q); return 0; }
    const uint32_t *fb = (const uint32_t *)g.color[b];
    g_veil_seq++; g_veil_req = 0; g_veil_ready = 0; g_veil_done = 0;
    sa2v_veil_sample(fb, W, g_veil_img);
    uint32_t sr = 0, sgg = 0, sb = 0, lit = 0;
    for (uint32_t i = 0; i < SA2V_VEIL_W * SA2V_VEIL_H; i += 25) {
        const uint32_t p = g_veil_img[i], r = p >> 16 & 255u, gg = p >> 8 & 255u, bb = p & 255u;
        sr += r; sgg += gg; sb += bb; if (((r * 77u + gg * 150u + bb * 29u) >> 8) > 8u) lit++;
    }
    const uint32_t n = (SA2V_VEIL_W * SA2V_VEIL_H + 24u) / 25u;
    sa2v_veil_finish_k(g_veil_img, g_veil_grab_tmp, (uint32_t)sa2v_gxm_veil_grab_alpha, (uint32_t)sa2v_gxm_veil_grab_gain);
    g_veil_grab_q = g_queued; g_veil_grab_lock = 1;
    __sync_synchronize(); g_veil_done = 1;
    lg("VEIL grab: buffer %d (queued frame %u, frame %u) | mean rgb %u %u %u, lit %u of %u | %u us", b, q, g.frame, sr / n, sgg / n, sb / n, lit, n, now32() - t0);
    return 1;
}
int  sa2v_gxm_veil_ready(void) { return g_veil_ready; }
int  sa2v_gxm_veil_waiting(void) { return g_veil_req; }   /* 1 = asked, no frame taken yet */
static void veil_apply(void) {                    /* backend thread, once per Present */
    if (!g_veil_done) return;
    Res *r = res_get(g_veil_id);
    if (!r || !r->usable || !r->veil || r->is_rt || r->bs || !r->mem || r->w != SA2V_VEIL_W || r->h != SA2V_VEIL_H || (r->fmt != 21 && r->fmt != 22)) {
        static unsigned nlog; if (nlog++ < 4) lg("VEIL capture dropped: texture %u is not a usable veil texture", g_veil_id);
        g_veil_done = 0; return;
    }
    const uint32_t t0 = now32();
    for (uint32_t y = 0; y < SA2V_VEIL_H; y++)
        for (uint32_t x = 0; x < SA2V_VEIL_W; x++) {
            const uint32_t off = r->linear ? y * r->pw + x : sa2v_gxm_morton(x, y, r->pw, r->ph), v = g_veil_img[y * SA2V_VEIL_W + x];
            memcpy(r->mem + 4u * off, &v, 4);
        }
    sa2v_upload_forget(&r->upl_cache);
    r->at_lv[0] = 0; r->at_amin = 0;
    g_veil_done = 0; __sync_synchronize(); g_veil_ready = 1;
    static unsigned nlog; if (nlog++ < 16) lg("VEIL texture %u written in %u us (frame %u)", g_veil_id, now32() - t0, g.frame);
}
static volatile int shot_state;               /* 0 idle, 1 handed over (writer waits for the GPU), 2 writing */
static volatile int shot_buf = -1;
static char shot_path[128];
static const uint32_t *volatile shot_fb;
static volatile uint32_t shot_target;         /* cb_n value at which the shot's frame has been finished by the GPU */
static SceUID shot_thid = -1; static int shot_thread_failed;
/* Periodic statistics lines (GPUSTAT, GXMSTAT, MEMSTAT) are written by the same low-priority thread: each ux0 write took
 * ~15 ms on the game thread (log.txt is opened, appended and closed per line), 80-200 ms per GPUSTAT window every ~10 s
 * (evidence/sa2v-vita-03/prof2: "previous GPUSTAT output" 81-203 ms; most of the 1.1 % "Present bookkeeping" samples, in
 * 82-153-sample bursts every 10 s). The game thread only copies the line into a ring; error and setup lines stay
 * synchronous (they must reach the card before a crash). Single producer (the game thread inside Present), single
 * consumer (the writer). A line that does not fit (writer far behind) is written synchronously as before. */
#define LQ_BYTES 32768u
static char lq_buf[LQ_BYTES];
static volatile uint32_t lq_head, lq_tail;    /* byte counters (mod 2^32); entries: [len lo][len hi][flags] text */
static uint32_t lq_sync, lq_async;             /* lines written synchronously / handed to the writer */
static int shot_thread_up(void);
static void lq_put_bytes(uint32_t at, const void *src, uint32_t n) {
    for (uint32_t i = 0; i < n; i++) lq_buf[(at + i) % LQ_BYTES] = ((const char *)src)[i];
}
/* queue `n` bytes of text (ending in '\n') for gxm.log, and for the app's sink when flags bit 0 (without the '\n'); flags bits 1-2
 * = 1..3: append to <cache>/wanted_{variants,ivariants,vskeep}.txt instead of gxm.log (io_async). lq_try returns 1 (queued), 0 (no
 * writer thread or line too long) or -1 (ring full); lq_push returns 0 when the writer cannot take it (the caller writes it
 * synchronously). Producers: Present (GPUSTAT) and, with io_async, any thread that logs, so a spin lock orders them (the single
 * consumer needs none). */
static volatile int lq_lock;
static int lq_try(const char *text, uint32_t n, int flags) {
    if (n > 1024u || shot_thread_up() < 0) return 0;
    while (__sync_lock_test_and_set(&lq_lock, 1)) sceKernelDelayThread(20);
    const uint32_t head = lq_head, tail = lq_tail;
    if (LQ_BYTES - (head - tail) < n + 3u) { __sync_lock_release(&lq_lock); return -1; }
    const uint8_t hdr[3] = {(uint8_t)n, (uint8_t)(n >> 8), (uint8_t)(flags & 15)};
    lq_put_bytes(head, hdr, 3); lq_put_bytes(head + 3u, text, n);
    __sync_synchronize();
    lq_head = head + 3u + n;
    lq_async++;
    __sync_lock_release(&lq_lock);
    return 1;
}
static int lq_push(const char *text, uint32_t n, int flags) { return lq_try(text, n, flags) > 0; }
static void lq_drain(void) {                   /* writer thread */
    static char line[1032];
    while (lq_tail != lq_head) {
        __sync_synchronize();
        const uint32_t t = lq_tail;
        const uint32_t n = (uint8_t)lq_buf[t % LQ_BYTES] | (uint32_t)(uint8_t)lq_buf[(t + 1u) % LQ_BYTES] << 8;
        const int sink = lq_buf[(t + 2u) % LQ_BYTES] & 1, file = (lq_buf[(t + 2u) % LQ_BYTES] >> 1) & 7;
        for (uint32_t i = 0; i < n && i < sizeof line - 1; i++) line[i] = lq_buf[(t + 3u + i) % LQ_BYTES];
        __sync_synchronize();
        lq_tail = t + 3u + n;
        if (file) { char path[200]; snprintf(path, sizeof path, "%s/%s", g.cfg.cache_dir, wanted_name[file]); write_file(path, line, n, 1); continue; }
        if (g.log_fd >= 0) sceIoWrite(g.log_fd, line, (SceSize)n);
        if (sink && g.cfg.gpustat_sink && n) { line[n - 1] = 0; g.cfg.gpustat_sink(line); }
    }
}
static int shot_thread(SceSize a, void *p) {
    (void)a; (void)p;
    io_skip_thid[0] = sceKernelGetThreadId();      /* GXMIO: the writer's I/O does not block rendering */
    for (;;) {
        if (lq_tail != lq_head) lq_drain();
        if (shot_state != 1) { sceKernelDelayThread(10000); continue; }
        __sync_synchronize();
        for (int k = 0; k < 3000 && (int32_t)(cb_n - shot_target) < 0; k++) sceKernelDelayThread(1000);   /* <= 3 s for the GPU */
        shot_state = 2;
        if (shot_kind == 1) {
            {   /* pt1205j CW veil diagnostic: what the captured buffer holds (48 x 27 grid; the Chao World veil was exactly the tint of black) */
                static unsigned ndiag;
                if (ndiag++ < 16) {
                    uint32_t sr = 0, sg = 0, sb = 0, mx = 0, lit = 0, n = 0;
                    for (uint32_t y = 10; y < (uint32_t)H; y += 20)
                        for (uint32_t x = 10; x < (uint32_t)W; x += 20) {
                            const uint32_t p = shot_fb[y * W + x], r = p & 255u, gg = p >> 8 & 255u, b = p >> 16 & 255u, l = (r * 77u + gg * 150u + b * 29u) >> 8;
                            sr += r; sg += gg; sb += b; n++; if (l > mx) mx = l; if (l > 8u) lit++;
                        }
                    lg("VEIL capture frame %u buffer %d fb %p draws %u scenes %u | grid %u: mean rgb %u %u %u, max luma %u, lit %u | px(480,272) %08X px(120,80) %08X px(840,80) %08X px(480,450) %08X",
                       shot_veil_frame, shot_buf, (const void *)shot_fb, shot_veil_draws, shot_veil_scenes, n, sr / n, sg / n, sb / n, mx, lit,
                       shot_fb[272 * W + 480], shot_fb[80 * W + 120], shot_fb[80 * W + 840], shot_fb[450 * W + 480]);
                }
            }
            const uint32_t t0 = now32();
            sa2v_veil_build(shot_fb, W, g_veil_img, g_veil_tmp);
            if (shot_veil_seq == g_veil_seq) { __sync_synchronize(); g_veil_done = 1; }
            static unsigned nlog; if (nlog++ < 16) lg("VEIL built in %u us (frame buffer %d)", now32() - t0, shot_buf);
        } else write_shot(shot_fb, shot_path);
        __sync_synchronize();
        shot_state = 0;
    }
    return 0;
}
static int shot_thread_up(void) {
    if (shot_thid >= 0) return 0;
    if (shot_thread_failed) return -1;
    shot_thid = sceKernelCreateThread("sa2v_shot", shot_thread, 185, 0x4000, 0, 0x60000, NULL);    /* Wave 37: prio 185 (below GXM submit 160 / audio) on cores 1-2 */
    if (shot_thid < 0 || sceKernelStartThread(shot_thid, 0, NULL) < 0) {
        const unsigned code = (unsigned)shot_thid;
        shot_thid = -1; shot_thread_failed = 1;    /* first: lg -> lq_try -> shot_thread_up must not try again */
        lg_now("screenshot writer thread unavailable (0x%08X): screenshots stay synchronous", code);
        return -1;
    }
    return 0;
}
/* the game is about to render into back buffer `buf`: the writer must be done reading it (bounded wait, 5 s) */
static void shot_wait_buffer(int buf) {
    if (!shot_state || shot_buf != buf) return;
    uint32_t t0 = now32(), save_fn = sa2v_cur_fn;
    sa2v_cur_fn = 0xFD001Cu;                       /* profiler: waiting for the screenshot writer */
    while (shot_state && now32() - t0 < 5000000u) sceKernelDelayThread(1000);
    sa2v_cur_fn = save_fn;
    gw.shot_wait_us += now32() - t0;
}
/* Present: take a pending screenshot request (called before this frame's display-queue entry is added) */
unsigned sa2v_cs_texfb, sa2v_cs_poolx;   /* run.cfg cut_sweep (sa2v_cutsweep.c): TEXFALLBACK draws, "pool exhausted" events; per-scene deltas */
int sa2v_gxm_shot_burst;          /* test aid (shot_burst=N, sa2v_mainmenu.c arms it): the next N presented frames are saved as burst_NN.bmp, one per Present;
                                   * Present waits for the writer, so no frame is skipped (the game stalls ~1 s per frame while it runs) */
static unsigned burst_n;          /* the next burst file's number (shared by every burst of the run) */
/* Stage-entry capture (native/sa2v_stageshot.c, run.cfg shot_burst_stage / shot_burst_skip / shot_burst_on / shot_burst_log): called at every
 * Present with this frame's draw / triangle / vertex counts and back-buffer scenes, before shot_take; logs one line per frame of its window and
 * returns 1 when THIS frame is to be saved (as burst_<burst_next>.bmp). Weak: absent = no capture. */
int sa2v_stageshot_present(uint32_t gfx_frame, uint32_t draws, uint32_t tris, uint32_t verts, uint32_t bb_scenes, uint32_t scenes, int held, unsigned burst_next) __attribute__((weak));
/* native/sa2v_skins.c: 1 = do not display this frame (the display keeps the previous one): the frame a HUD mini-event ended in, before the
 * costume restore (default camera + stock stand-in, held on screen through the ~100 ms restore otherwise; rel67 Big Foot flash). Weak. */
int sa2v_present_hold(void) __attribute__((weak));
static void shot_take(void) {
    if (sa2v_gxm_shot_burst > 0 && !g_shot[0] && g.back_scenes) {
        const uint32_t w0 = now32();
        while (shot_state && now32() - w0 < 5000000u) sceKernelDelayThread(1000);
        snprintf(g_shot, sizeof g_shot, "ux0:data/sa2v/burst_%02u.bmp", burst_n++);
        sa2v_gxm_shot_burst--;
    }
    veil_apply();
    if (g_veil_req && g.back_scenes && g_veil_frame_draws >= (uint32_t)sa2v_gxm_veil_min_draws) {   /* pt1205j S3d: a picker opened: capture this frame (the page; the picker is still invisible in its first frame) */
        if (shot_thread_up() < 0) g_veil_req = 0;      /* no writer thread: no veil, the picker keeps its flat dim */
        else if (!shot_state) {
            g_veil_req = 0; shot_kind = 1; shot_veil_seq = g_veil_seq;
            shot_veil_frame = g.frame; shot_veil_draws = g_veil_frame_draws; shot_veil_scenes = (uint32_t)g.back_scenes;
            shot_fb = (const uint32_t *)g.color[g.back]; shot_buf = g.back; shot_target = g_queued + 1u;
            __sync_synchronize();
            shot_state = 1;
            return;
        }
    }
    if (!g_shot[0] || !g.back_scenes) return;
    uint32_t t0 = now32();
    if (g.cfg.finish_each_frame || shot_thread_up() < 0) {           /* the frame is finished (finish=1) or no thread: old path */
        if (!g.cfg.finish_each_frame) sceGxmFinish(g.ctx);
        write_shot((const uint32_t *)g.color[g.back], g_shot);
        gw.shot_sync++;
    } else {
        if (shot_state) return;                    /* the writer is still busy: the request waits for a later frame */
        snprintf(shot_path, sizeof shot_path, "%s", g_shot);
        shot_kind = 0;
        shot_fb = (const uint32_t *)g.color[g.back]; shot_buf = g.back; shot_target = g_queued + 1u;
        __sync_synchronize();
        shot_state = 1;
    }
    g_shot[0] = 0;
    gw.shots++; gw.shot_us += now32() - t0;
}

/* ---------------------------------------------------------------------------------------- present */
/* GPUSTAT: three lines per window (see sa2v_gfx_gxm.h, gpustat_every). Per-frame averages unless "max". */
static void gpustat_out(const char *fmt, ...) __attribute__((format(printf, 1, 2)));   /* -Wall checks the calls */
static void gpustat_out(const char *fmt, ...) {
    char buf[1024];   /* 600 truncated the "work per frame" line since bb_alpha was added: a NUL reached log.txt (2026-10-28) */
    va_list ap;
    va_start(ap, fmt);
    fmt_lock();
    int n = vsnprintf(buf, sizeof buf, fmt, ap);
    fmt_unlock();
    va_end(ap);
    if (n < 0) return;
    uint32_t t0 = now32();
    if (n > (int)sizeof buf - 2) n = (int)sizeof buf - 2;
    buf[n] = '\n';
    if (lq_push(buf, (uint32_t)n + 1u, 1)) { gw_print_us += now32() - t0; return; }   /* the writer thread writes it */
    if (g.frame > 0) { gw_print_us += now32() - t0; return; }   /* Wave 37: never sync-write gxm.log/log.txt on sa2v_gxm_submit mid-play */
    lq_sync++;
    buf[n] = 0;
    lg("%s", buf);
    if (g.cfg.gpustat_sink) g.cfg.gpustat_sink(buf);    /* the app's log: open + append + close on ux0 per line */
    gw_print_us += now32() - t0;
}
/* run.cfg skin_cycle (TEST ONLY, sa2v_skincycle.h): the MEMSTAT numbers of a costume segment, read by the game thread. 0 = no allocator yet. */
int sa2v_gxm_memstat_snapshot(uint32_t out[6]) {
    if (!g.patcher) return 0;
    const FreeKB fk = free_kb();
    out[0] = fk.user; out[1] = fk.cdram; out[2] = fk.phycont;
    out[3] = mst.pool_busy * 4u; out[4] = g.pool.pages * 4u; out[5] = mst.pool_peak * 4u;   /* pool pages are 4 KB (256 per MB) */
    return 1;
}
/* a periodic statistics line for gxm.log only (GXMSTAT, MEMSTAT): through the writer thread when it runs */
static void lg_stat(const char *fmt, ...) __attribute__((format(printf, 1, 2)));   /* -Wall checks the calls */
static void lg_stat(const char *fmt, ...) {
    char buf[600];
    va_list ap;
    va_start(ap, fmt);
    fmt_lock();
    int n = vsnprintf(buf, sizeof buf - 1, fmt, ap);
    fmt_unlock();
    va_end(ap);
    if (n < 0) return;
    if (n > (int)sizeof buf - 2) n = (int)sizeof buf - 2;
    buf[n] = '\n';
    if (lq_push(buf, (uint32_t)n + 1u, 0)) return;
    lq_sync++;
    buf[n] = 0;
    lg("%s", buf);
}
static void gpustat_window(uint32_t now) {
    const double nf = gw.frames ? (double)gw.frames : 1.0, secs = (double)(now - gw.t0) / 1e6;
    const uint32_t fe = &sa2v_d3d9_present_us ? sa2v_d3d9_present_us : 0, yl = &sa2v_d3d9_yield_us ? sa2v_d3d9_yield_us : 0;
    const uint32_t cn = cb_n - gw_cb_n0, cgpu = cb_gpu_us - gw_cb_gpu0, ctail = cb_tail_us - gw_cb_tail0, clat = cb_lat_us - gw_cb_lat0, cvbl = cb_vbl_us - gw_cb_vbl0, cmax = cb_gpu_max;
    const double dn = cn ? (double)cn : 1.0;
    const double blocked = (double)gw.end_us + gw.begin_us + gw.queue_us + gw.finish_us + (double)(yl - gw_yield_us0);
    gpustat_out("GPUSTAT frame %u: %u frames in %.1f s = %.2f fps | ms per frame: wall %.1f, Present %.1f (backend %.1f: EndScene %.1f, display-queue add %.1f, finish %.1f [%u], screenshots %.1f [%u, %u sync], rest %.1f; yield %.1f; shot wait %.1f) "
                "BeginScene %.1f, CPU blocked in GXM+yield %.1f | GPU per displayed frame: upper %.1f (max %.1f), lower %.1f (%u frames), Present->GPU done %.1f, vblank wait %.1f | max ms: EndScene %.1f BeginScene %.1f queue-add %.1f",
                g.frame, gw.frames, secs, secs > 0 ? gw.frames / secs : 0.0, secs * 1000.0 / nf, (fe - gw_fe_us0) / 1000.0 / nf, gw.present_us / 1000.0 / nf,
                gw.end_us / 1000.0 / nf, gw.queue_us / 1000.0 / nf, gw.finish_us / 1000.0 / nf, gw.finish_n, gw.shot_us / 1000.0 / nf, gw.shots, gw.shot_sync,
                ((double)gw.present_us - gw.end_us - gw.queue_us - gw.finish_us - gw.shot_us) / 1000.0 / nf, (yl - gw_yield_us0) / 1000.0 / nf, gw.shot_wait_us / 1000.0 / nf,
                gw.begin_us / 1000.0 / nf, blocked / 1000.0 / nf, cgpu / 1000.0 / dn, cmax / 1000.0, ctail / 1000.0 / dn, cn, clat / 1000.0 / dn, cvbl / 1000.0 / dn,
                gw.end_max / 1000.0, gw.begin_max / 1000.0, gw.queue_max / 1000.0);
    gpustat_out("GPUSTAT work per frame: scenes %.2f (back buffer %.2f, max %u in a frame; render-target %.2f, distinct targets %.2f; <=2 draws %.2f), max scenes in a frame %u, "
                "draws %.1f (max %u in one scene), clear quads %.2f (full-target %.2f), frames with no back-buffer scene %u, UP ring peak %u KB, log lines %u (%.1f ms), previous GPUSTAT output %.1f ms, shaders compiled %u | "
                "vertices %.0f (x VS output vec4s %.0f, + %.0f vertices of programs without output info) | linked: pixel variants %u/%u hit/miss, pruned VS %u/%u | diag frag %d noraster %d nodraw %d | K variants %u/%u hit/miss, bb_alpha %d",
                (gw.scenes_bb + gw.scenes_rt) / nf, gw.scenes_bb / nf, gw.max_bb, gw.scenes_rt / nf, gw.rt_distinct / nf, gw.tiny / nf, gw.max_sc,
                gw.draws / nf, gw.max_draws, gw.clear_quads / nf, gw.clear_full / nf, gw.no_bb, gw.ring_peak >> 10, gw.lg_n, gw.lg_us / 1000.0,
                gw.print_us / 1000.0, g_stats.shaders_compiled - gw_compiles0,
                gw.verts / nf, gw.vary / nf, gw.vary_unknown / nf, g_stats.ivar_hits, g_stats.ivar_misses, g_stats.prune_hits, g_stats.prune_misses,
                g.cfg.diag_frag, g.cfg.diag_noraster, g.cfg.diag_nodraw, g_stats.variant_hits, g_stats.variant_misses,
                g.cfg.bb_alpha && !g.bb_alpha_off);
    gpustat_out("GPUSTAT SHADOWMASK per frame: render-target scenes (shadow masks) %.2f; frames with 0/1/2/3+ of them %u/%u/%u/%u, frames whose count differs from the previous frame %u | draws sampling a render target %.2f, of them STALE (target last written in an earlier frame) %u, EMPTY (its last scene was only the clear) %u"
                " | BORDER-sampled %.2f, mask_border=%d: edge rings cleared %u; edge check %u masks, %u with shadow on the edge (max %u texels), %u tiled not read",
                gw.scenes_rt / nf, gw.rt_cnt[0], gw.rt_cnt[1], gw.rt_cnt[2], gw.rt_cnt[3], gw.rt_flip, gw.rt_samp / nf, gw.rt_stale, gw.rt_empty,
                gw.rt_border / nf, sa2v_gfx_mask_border, gw.ring_clr, gw.edge_chk, gw.edge_hit, gw.edge_max, gw.edge_tiled);
    if (sa2v_gfx_mk_diag) gpustat_out("GPUSTAT MKDIAG per frame: receiver draws with n>=3 %.1f (n3 %.1f n4 %.1f n5 %.1f n6 %.1f n7 %.1f), car-mask taps %.1f, provably dead %.1f (draws with any %.1f, all %.1f), no box %u, over budget %u",
                gw.mk_draws / nf, gw.mk_n[3] / nf, gw.mk_n[4] / nf, gw.mk_n[5] / nf, gw.mk_n[6] / nf, gw.mk_n[7] / nf, gw.mk_taps / nf, gw.mk_dead / nf, gw.mk_anydead / nf, gw.mk_alldead / nf, gw.mk_nobox, gw.mk_budget);
    if (sa2v_gfx_vs_fold >= 0) {   /* vs_fold (run.cfg key present): draws of vertex shaders with a .fold file */
        gpustat_out("GPUSTAT VSFOLD per frame: vs_fold %d | draws %.1f, on a folded program %.1f, as before %.1f | pipeline picks without a row %u, row without its program (yet) %u | programs loaded %u, unusable %u (window)",
                    g_vs_fold, gvf.draws / nf, gvf.folded / nf, gvf.plain / nf, gvf.no_row, gvf.no_prog, gvf.loaded, gvf.unusable);
        memset(&gvf, 0, sizeof gvf);
    }
    if (g_idx || gw.idx_draws) {   /* idx_draw: verts / uniq = vertices of indexed draws and their distinct vertices (the GPU shades at most uniq) */
        static sa2v_idx_stats s0;
        const sa2v_idx_stats *a = &g_ic.st;
        gpustat_out("GPUSTAT IDXDRAW per frame: idx_draw %d | indexed draws %.1f, vertices %.0f -> distinct %.0f | lookups %.1f hits %.1f | builds %u (%u vertices, %.1f ms), no gain %u, over budget %u, flushes %u, no memory %u | arena %u KB, entries %u (window)",
                    g_idx, gw.idx_draws / nf, (a->verts - s0.verts) / nf, (a->verts_uniq - s0.verts_uniq) / nf, (a->lookups - s0.lookups) / nf, (a->hits - s0.hits) / nf,
                    a->builds - s0.builds, a->built_verts - s0.built_verts, gw.idx_build_us / 1000.0, a->nogain - s0.nogain, a->budget_skip - s0.budget_skip,
                    a->flushes - s0.flushes, a->alloc_fail - s0.alloc_fail, g_ic.nch * (SA2V_IDX_CHUNK >> 10), g_ic.used);
        s0 = *a;
    }
    if (g_atoff || gw.ao_cand) {     /* at_off: per frame */
        gpustat_out("GPUSTAT ATOFF per frame: at_off %d | candidates %.1f, proven %.1f (%.0f vertices)%s | refused: bound %.1f, texture %.1f, colour %.1f, vs light %.1f | colour scans %.1f (%.0f vertices), cache hits %.1f, over budget %u, unusable range %u, pipeline flips %.1f (window)",
                    g_atoff, gw.ao_cand / nf, gw.ao_pass / nf, gw.ao_verts / nf, g_atoff == 2 ? " counted only" : " drawn without the alpha test",
                    gw.ao_px / nf, gw.ao_tex / nf, gw.ao_col / nf, gw.ao_vs / nf, gw.ao_scan / nf, gw.ao_scanv / nf, gw.ao_hit / nf, gw.ao_budget, gw.ao_bad, gw.ao_flip / nf);
    }
    if (g_bcull || gw.bc_cand) {   /* gxm_bcull: per frame */
        gpustat_out("GPUSTAT BCULL per frame: gxm_bcull %d | candidates %.1f, culled %.1f (%.0f vertices)%s | refused: indexed %.1f, viewport %.1f, unusable %u | box scans %.1f (%.0f v), cache hits %.1f, over budget %u | verify: vertices %.0f, BAD vertices %u in %u draws (must be 0) (window)",
                    g_bcull, gw.bc_cand / nf, gw.bc_cull / nf, gw.bc_verts / nf, g_bcull == 2 ? " counted only" : " not submitted",
                    gw.bc_idx / nf, gw.bc_vpref / nf, gw.bc_bad, gw.bc_scan / nf, gw.bc_scanv / nf, gw.bc_hit / nf, gw.bc_budget, gw.bc_vchk / nf, gw.bc_vbad, gw.bc_vfail);
    }
    if (g_fogskip || gw.fs_cand) {   /* fog_skip: per frame */
        gpustat_out("GPUSTAT FOGSKIP per frame: fog_skip %d | candidates %.1f, proven dead %.1f (%.0f vertices)%s | box scans %.1f (%.0f vertices), cache hits %.1f, over budget %u, unusable range %u (window)",
                    g_fogskip, gw.fs_cand / nf, gw.fs_skip / nf, gw.fs_verts / nf, g_fogskip == 2 ? " counted only" : " not submitted",
                    gw.fs_scan / nf, gw.fs_scanv / nf, gw.fs_hit / nf, gw.fs_budget, gw.fs_bad);
    }
    if (g_cheap || gch.draws) {
        gpustat_out("GPUSTAT PSCHEAP per frame: ps_cheap %d | draws %.1f, with a cheap sibling %.1f, plain %.1f (of them c70 != 1: %.1f) | siblings built %u, unusable %u (total)",
                    g_cheap, gch.draws / nf, gch.used / nf, gch.none / nf, gch.c70_off / nf, cheap_built, cheap_failed);
        memset(&gch, 0, sizeof gch);
    }
    if (sa2v_gfx_gpu_timer && gt_sema >= 0) {
        static uint32_t b0[2], n0[2], i0, d0, l0;
        const uint32_t bb = gt_busy[0] - b0[0], br = gt_busy[1] - b0[1], nb = gt_n[0] - n0[0], nr = gt_n[1] - n0[1], id = gt_idle - i0;
        gpustat_out("GPUSTAT GPUTIMER per frame (exact, fragment notifications): GPU busy %.2f ms = back-buffer scenes %.2f ms (%.2f scenes) + render-target/shadow-mask scenes %.2f ms (%.2f scenes) | GPU idle between scenes %.2f ms | dropped %u, late %u",
                    (bb + br) / 1000.0 / nf, bb / 1000.0 / nf, nb / nf, br / 1000.0 / nf, nr / nf, id / 1000.0 / nf, gt_drop - d0, gt_late - l0);
        b0[0] = gt_busy[0]; b0[1] = gt_busy[1]; n0[0] = gt_n[0]; n0[1] = gt_n[1]; i0 = gt_idle; d0 = gt_drop; l0 = gt_late;
    }
    gpustat_out("GPUSTAT textures per frame: created %.2f (render targets %.2f; %.1f KB; %.2f ms; largest %ux%u), memblock allocs %u (%.1f ms total), destroyed %.2f | "
                "uploads %.2f (%.1f KB, %.2f ms; dxt %u argb-swizzled %u argb-linear %u partial %u; largest %u KB), buffer updates %.1f (%.1f KB), copy-on-write %.2f (%.1f KB, %.2f ms) | "
                "binds dxt %.1f argb-swizzled %.1f argb-linear %.1f render-target %.1f dummy %.1f; with mips %.1f (of them MIPFILTER NONE %.1f, mip_none=%d; POINT/LINEAR %.1f: %s, tex_bilin=%d), >=256 px without mips %.1f",
                gw.texc_n / nf, gw.texc_rt / nf, gw.texc_bytes / 1024.0 / nf, gw.texc_us / 1000.0 / nf, gw.texc_max_w, gw.texc_max_h, gw.blk_n, gw.blk_us / 1000.0, gw.destroys / nf,
                gw.upl_n / nf, gw.upl_bytes / 1024.0 / nf, gw.upl_us / 1000.0 / nf, gw.upl_dxt, gw.upl_swz, gw.upl_lin, gw.upl_part, gw.upl_max >> 10,
                gw.buf_n / nf, gw.buf_bytes / 1024.0 / nf, gw.ren_n / nf, gw.ren_bytes / 1024.0 / nf, gw.ren_us / 1000.0 / nf,
                gw.bind_dxt / nf, gw.bind_swz / nf, gw.bind_lin / nf, gw.bind_rt / nf, gw.bind_dummy / nf, gw.bind_mip / nf, gw.bind_mipnone / nf, sa2v_gfx_mip_none, gw.bind_trilin / nf, g_tex_bilin ? "nearest-mip" : "trilinear", g_tex_bilin, gw.bind_big_nomip / nf);
    if (g.patcher) {   /* MEMSTAT: one line per window (a syscall and 4 patcher queries: microseconds) */
        const FreeKB fk = free_kb();
        gpustat_out("MEMSTAT frame %u: CDRAM pool %.1f of %.1f MB in use (peak %.1f MB, %u failed allocs, %d deferred frees); GXM memblocks user %u KB, CDRAM %u KB; "
                    "UP ring peak %u KB of the %u KB slice; patcher buffer %u/%u KB, vertex USSE %u/%u KB, fragment USSE %u/%u KB, host %u KB; free now KB user %u CDRAM %u phycont %u; OWNBLK live %u (%u KB, of which user RAM %u = %u KB) made %u freed %u leaked %u",
                    g.frame, mst.pool_busy / 256.0, g.pool.pages / 256.0, mst.pool_peak / 256.0, g_stats.pool_failures, g.ndefer, mst.user_bytes >> 10, mst.cdram_bytes >> 10,
                    mst.ring_peak >> 10, g.ring_slice >> 10, sceGxmShaderPatcherGetBufferMemAllocated(g.patcher) >> 10, mst.pbuf >> 10,
                    sceGxmShaderPatcherGetVertexUsseMemAllocated(g.patcher) >> 10, mst.vusse >> 10,
                    sceGxmShaderPatcherGetFragmentUsseMemAllocated(g.patcher) >> 10, mst.fusse >> 10,
                    sceGxmShaderPatcherGetHostMemAllocated(g.patcher) >> 10, fk.user, fk.cdram, fk.phycont,
                    mst.own_n, mst.own_bytes >> 10, mst.own_user_n, mst.own_user_bytes >> 10, mst.own_made, mst.own_freed, mst.own_leaked);
    {   /* GPUSTAT DROPS (app log, only when something was dropped or stood in; one cumulative line at the first window) */
        static uint32_t unus0, exh0, sfail0, said;
        uint32_t nref = 0; for (int i = 0; i < R_NR; i++) nref += gw.ref[i];
        const uint32_t unus = g_stats.tex_unusable - unus0, exh = tex_exhausted_n - exh0, sfail = setup_fail_n - sfail0;
        if (nref || gw.sb_grey || gw.sb_rt || gw.sb_unknown || unus || sfail || !said) {
            said = 1;
            gpustat_out("GPUSTAT DROPS frame %u: draws refused %u (texture %u, sampler %u, vertex buffer %u, index buffer %u, UP ring %u, vertex program %u, fragment program %u, layout %u, other %u)%s%s%s [frame %u]; "
                        "stand-in draws: grey %u, render target %u, unknown texture %u (tex_standin=%d); textures made unusable %u (no memory %u); setup failures %u; since boot: refused %u, stand-ins %u, unusable %u",
                        g.frame, nref, gw.ref[R_TEXTURE], gw.ref[R_SAMPLER], gw.ref[R_VBUF], gw.ref[R_IBUF], gw.ref[R_RING], gw.ref[R_VPROG], gw.ref[R_FPROG], gw.ref[R_LAYOUT],
                        nref - gw.ref[R_TEXTURE] - gw.ref[R_SAMPLER] - gw.ref[R_VBUF] - gw.ref[R_IBUF] - gw.ref[R_RING] - gw.ref[R_VPROG] - gw.ref[R_FPROG] - gw.ref[R_LAYOUT],
                        nref ? ", first: \"" : "", nref ? gw.ref_msg : "", nref ? "\"" : "", gw.ref_frame & 0x7FFFFFFFu,
                        gw.sb_grey, gw.sb_rt, gw.sb_unknown, sa2v_gfx_tex_standin, unus, exh, sfail, g_stats.refused_draws, g_stats.tex_fallback_draws, g_stats.tex_unusable);
        }
        unus0 = g_stats.tex_unusable; exh0 = tex_exhausted_n; sfail0 = setup_fail_n;
    }
    }
    if (g.cfg.var_async || g.cfg.io_async || g.cfg.shd_prefetch) {   /* the proof line: card I/O on the render thread (target 0 in gameplay) */
        gpustat_out("GXMIO frame %u: gxm io: %u reads, %u writes, %.1f ms on the render thread this window; since frame 1: %u reads, %u writes, %.1f ms | "
                    "loader: %u loaded, %u warmed, %s, table full %u; log ring dropped %u",
                    g.frame, gio.reads, gio.writes, gio.us / 1000.0, gio_total.reads, gio_total.writes, gio_total.us / 1000.0,
                    ld_loaded, ld_warmed, ld_busy() ? "busy" : "idle", ld_full, lq_dropped);
        if (g.cfg.shd_prefetch)
            gpustat_out("SHDPF frame %u: %d listed, %u ready, %u absent, %u KB, thread %s %.1f ms | since boot: %u hits, %u absent hits, %.2f ms on watched threads; "
                        "misses %u unlisted, %u late, %u stale, %u early; learned %u, learn dropped %u",
                        g.frame, spf.n, spf.ready, spf.absent, spf.bytes >> 10, spf.done ? "done" : "busy", spf.us / 1000.0, spf.hits, spf.hit_absent,
                        spf.hit_us / 1000.0, spf.unlisted, spf.late, spf.stale, spf.early, spf_learned, spf_learn_drop);
        memset(&gio, 0, sizeof gio);
    }
}
/* per-frame bookkeeping at Present; a window ends every gpustat_every frames or 10 s */
static void gpustat_frame(uint32_t present_t0) {
    static uint32_t draws0;
    uint32_t now = now32();
    gw.present_us += now - present_t0;
    if (gf_bb > gw.max_bb) gw.max_bb = gf_bb;
    if (gf_sc > gw.max_sc) gw.max_sc = gf_sc;
    gw.rt_distinct += (uint32_t)__builtin_popcount(gf_rtmask);
    if (!gf_bb) gw.no_bb++;
    if (g.ring_pos > gw.ring_peak) gw.ring_peak = g.ring_pos;
    if (gf_rtn_prev != 0xFFFFFFFFu && gf_rtn != gf_rtn_prev) gw.rt_flip++;
    gw.rt_cnt[gf_rtn > 3 ? 3 : gf_rtn]++; gf_rtn_prev = gf_rtn; gf_rtn = 0;
    gf_bb = gf_sc = gf_rtmask = 0; gf_have_first = 0;
    gw.frames++;
    if (!g.cfg.gpustat_every) return;
    if (!gw.t0) {                                  /* the first window starts here (device setup and loading not counted) */
        memset(&gw, 0, sizeof gw); gw.t0 = now | 1u; draws0 = g_stats.draws; gw_compiles0 = g_stats.shaders_compiled;
        gw_fe_us0 = &sa2v_d3d9_present_us ? sa2v_d3d9_present_us : 0; gw_yield_us0 = &sa2v_d3d9_yield_us ? sa2v_d3d9_yield_us : 0;
        gw_cb_n0 = cb_n; gw_cb_gpu0 = cb_gpu_us; gw_cb_tail0 = cb_tail_us; gw_cb_lat0 = cb_lat_us; gw_cb_vbl0 = cb_vbl_us; cb_gpu_max = 0;
        return;
    }
    if (gw.frames < g.cfg.gpustat_every && now - gw.t0 < 10000000u) return;
    gw.draws = g_stats.draws - draws0;
    gw_print_us = 0;
    gpustat_window(now);
    memset(&gw, 0, sizeof gw);
    gw.print_us = gw_print_us;                     /* shown in the next window (inside Present: the front end's time, not the backend's) */
    gw.t0 = now32() | 1u; draws0 = g_stats.draws;
    gw_compiles0 = g_stats.shaders_compiled;
    gw_fe_us0 = &sa2v_d3d9_present_us ? sa2v_d3d9_present_us : 0; gw_yield_us0 = &sa2v_d3d9_yield_us ? sa2v_d3d9_yield_us : 0;
    gw_cb_n0 = cb_n; gw_cb_gpu0 = cb_gpu_us; gw_cb_tail0 = cb_tail_us; gw_cb_lat0 = cb_lat_us; gw_cb_vbl0 = cb_vbl_us; cb_gpu_max = 0;
}

static uint32_t titletrace_gpu_until, titletrace_gpu_lines;
int sa2v_blankhold_present(int clear_only, int empty, uint32_t draws, int have_shown) __attribute__((weak));   /* native/sa2v_blankhold.c */
static void be_present(void *c, const sa2v_gfx_state *st) {
    (void)c; (void)st;
    if (!g.ready || g.broken) return;
    if (pd_frame_quads) {                           /* POSTERDIAG: quads of the signature this frame (a record drawn twice doubles the POSTERM count) */
        if (pd_frame_pm && pd_frames < 16) { pd_frames++; lg("POSTERDIAG-FRAME frame %u quads %u posterm %u", g.frame, pd_frame_quads, pd_frame_pm); }
        pd_frame_quads = 0; pd_frame_pm = 0;
    }
    const uint32_t pt0 = now32(), save_fn = sa2v_cur_fn;
    {   /* native/sa2v_blankhold.c: during the stock loader loop (title -> main menu) a clear-only frame would be DISPLAYED as black: drop its
         * pending Clear instead, so the display keeps the last good frame (the same thing a Present with no scene already does) */
        static uint32_t bh_draws_prev;
        const uint32_t bh_draws = g_stats.draws - bh_draws_prev; bh_draws_prev = g_stats.draws;
        g_veil_frame_draws = bh_draws;
        if (&sa2v_blankhold_present &&
            sa2v_blankhold_present(g.pend_clear && !g.back_scenes, !g.pend_clear && !g.back_scenes, bh_draws, g_queued != 0)) g.pend_clear = 0;
    }
    if (g.pend_clear) {                            /* a cleared frame with no back-buffer drawing: run the Clear now */
        Tgt t; memset(&t, 0, sizeof t); t.rtidx = -1; t.w = W; t.h = H; t.sx = g.sx; t.sy = g.sy;
        if (ensure_scene(&t) < 0) g.pend_clear = 0;
    }
    scene_end();
    if (g.cfg.log_ui_draws && titletrace_gpu_until && g.frame <= titletrace_gpu_until && titletrace_gpu_lines++ < 1000u)
        lg("TITLEGPU frame %u buffer %d scenes %u clear_total %u draw_total %u", g.frame, g.back, (unsigned)g.back_scenes, g_stats.clears, g_stats.draws);
    sa2v_cur_fn = 0xFD0017u;                       /* profiler: Present bookkeeping in the backend */
    if (g.cfg.finish_each_frame) gpu_finish();
    const int held = g.back_scenes && &sa2v_present_hold && sa2v_present_hold() > 0;   /* drawn but not displayed (see sa2v_present_hold) */
    {   /* stage-entry capture: this frame's counts; a wanted frame is saved by shot_take right below (the burst mechanism) */
        static uint32_t ss_draws0;
        const uint32_t fd = g_stats.draws - ss_draws0; ss_draws0 = g_stats.draws;
        if (&sa2v_stageshot_present && sa2v_stageshot_present(g.frame, fd, gf_tris, gf_verts, (uint32_t)g.back_scenes, gf_sc, held, burst_n) > 0 &&
            g.back_scenes && sa2v_gxm_shot_burst <= 0) sa2v_gxm_shot_burst = 1;
        gf_tris = gf_verts = 0;
    }
    shot_take();
    release_deferred(0);
    gf_bb = (uint32_t)g.back_scenes;
    if (held) {
        /* not queued: the display keeps the previous frame and the next frame renders into the same back buffer (as after a Present with no
         * back-buffer scene; consecutive scenes on one target and sync object are the normal multi-scene case). shot_wait_buffer still guards a
         * screenshot of this buffer before it is drawn over. */
        static uint32_t nheld;
        if (nheld++ < 16u) lg("frame %u: drawn but held (not displayed): sa2v_present_hold", g.frame);
    } else if (g.back_scenes) {
        GCHK(sceGxmPadHeartbeat(&g.surf[g.back], g.sync[g.back]));
#ifdef SA2V_RAZOR
        sa2v_razor_frame();   /* counts presented frames for start= / capture-frame=, collects the live window */
#endif
        {   /* PS Vita trophies: the system's one-time "set up trophies" dialog is drawn into this buffer while it runs (sa2v_trophies.c) */
            extern volatile int sa2v_trophy_dialog_active __attribute__((weak));
            extern void sa2v_trophy_dialog_update(void *, void *, void *, unsigned, unsigned, unsigned) __attribute__((weak));
            if (&sa2v_trophy_dialog_active && sa2v_trophy_dialog_active && sa2v_trophy_dialog_update)
                sa2v_trophy_dialog_update(g.color[g.back], g.depth_mem, g.sync[g.back], W, H, W);
        }
        DispData dd;
        uint32_t qt0 = now32();
        dd.addr = g.color[g.back]; dd.submit = qt0; dd.first_end = gf_have_first ? gf_first_end : qt0;
        dd.pace_n = sa2v_pace_cur_n; dd.pace_ticks = sa2v_pace_cur_ticks; dd.pace_start = sa2v_pace_cur_start;
        dd.fbw = sa2v_gfx_res_cur ? (uint16_t)(W * 3u / 4u) : (uint16_t)W; dd.fbh = sa2v_gfx_res_cur ? (uint16_t)(H * 3u / 4u) : (uint16_t)H;
        sa2v_cur_fn = 0xFD0016u;                   /* profiler: sceGxmDisplayQueueAddEntry (blocks while 2 frames wait for the GPU/display) */
        GCHK(sceGxmDisplayQueueAddEntry(g.sync[(g.back + NBUF - 1) % NBUF], g.sync[g.back], &dd));
        g_queued++;
        sa2v_cur_fn = 0xFD0017u;
        { uint32_t dt = now32() - qt0; gw.queue_us += dt; if (dt > gw.queue_max) gw.queue_max = dt; }
        g.back = (g.back + 1) % NBUF;
        res_frame_end(pt0, &sa2v_trophy_dialog_active && sa2v_trophy_dialog_active);
        gp_frame();
    } else if (g.cfg.log_draws) {
        static uint32_t nlog;                      /* a synchronous ux0 write each: the first 32 only (GPUSTAT counts them all) */
        if (nlog++ < 32) lg("frame %u: Present without any back-buffer drawing: nothing displayed", g.frame);
    }
    if (g.ring_pos > mst.ring_peak) mst.ring_peak = g.ring_pos;   /* MEMSTAT (memory patch 04): printed with each GPUSTAT window */
    if (g.cfg.stat_every && g.frame && g.frame % g.cfg.stat_every == 0) {
        /* per-frame averages since the last GXMSTAT line: what the CPU issued to GXM (A/B evidence for the per-draw switches) */
        static sa2v_gxm_stats prev; static uint32_t prev_frame;
        const sa2v_gxm_stats *s = &g_stats; uint32_t nf = g.frame - prev_frame ? g.frame - prev_frame : 1;
        lg_stat("GXMSTAT frame %u (%u frames): per frame draws %u, fast-pipe %u, VS uploads %u, PS uploads %u, uniform KB %u (memcpy %u), "
           "consts incr %u full %u, texture binds %u (descriptor hits %u), scenes %u; uniform layout ok %u bad %u; switches pipe %d memcpy %d incr %d texcache %d",
           g.frame, nf, (s->draws - prev.draws) / nf, (s->fast_pipe_hits - prev.fast_pipe_hits) / nf,
           (s->vs_uploads - prev.vs_uploads) / nf,
           (s->ps_uploads - prev.ps_uploads) / nf, (s->uniform_bytes - prev.uniform_bytes) / nf / 1024u, (s->uniform_memcpy - prev.uniform_memcpy) / nf,
           (s->consts_incr - prev.consts_incr) / nf, (s->consts_full - prev.consts_full) / nf, (s->tex_binds - prev.tex_binds) / nf,
           (s->tex_desc_hits - prev.tex_desc_hits) / nf, (s->scenes - prev.scenes) / nf, s->ub_layout_ok, s->ub_layout_bad,
           !g.cfg.no_fast_pipe, !g.cfg.no_uniform_memcpy, !g.cfg.no_incr_consts, !g.cfg.no_tex_cache);
        prev = *s; prev_frame = g.frame;
        static uint32_t pk_prev_draws, pk_prev_hits, pk_prev_misses, pk_prev_refused;
        if (pks.draws != pk_prev_draws)
            lg_stat("GXMPKT frame %u: per frame packet draws %u, slot hits %u, misses %u, refused %u | total incoherent %u, bad delta %u",
                    g.frame, (pks.draws - pk_prev_draws) / nf, (pks.hits - pk_prev_hits) / nf, (pks.misses - pk_prev_misses) / nf,
                    (pks.refused - pk_prev_refused) / nf, pks.incoherent, pks.bad_delta);
        pk_prev_draws = pks.draws; pk_prev_hits = pks.hits; pk_prev_misses = pks.misses; pk_prev_refused = pks.refused;
    }
    if (g.shark_live && !__sync_lock_test_and_set(&shk_lock, 1)) { if (!ld_busy()) shark_down(); shk_give(); }   /* never waits for the loader */
    gpustat_frame(pt0);
    g.frame++; g.ring_pos = 0; g.back_scenes = 0; g.force_consts = 1;
    vsf_gen++; psf_gen++; vsf_hmin = vsf_gen; psf_hmin = psf_gen;
    g.pc.valid = 0; g.pci.valid = 0;
    g_stats.presents++;
    sa2v_cur_fn = save_fn;
}

static void be_device_reset(void *c, const sa2v_gfx_device_desc *d) {
    (void)c;
    if (g.ready) { scene_end(); sceGxmFinish(g.ctx); release_deferred(0); }
    device_dims(d);
    g.res_epoch++;
    lg("device_reset %ux%u scale %.3f,%.3f", g.dw, g.dh, g.sx, g.sy);
}
static void be_device_destroy(void *c) {
    (void)c;
    if (!g.ready) return;
    scene_end();
    sceGxmFinish(g.ctx);
    sceGxmDisplayQueueFinish();
#ifdef SA2V_RAZOR
    sa2v_razor_stop();   /* writes a live window that is still open (GXM is never terminated, so no razor::terminate) */
#endif
    release_deferred(1);
    if (g.cfg.io_async) {                          /* let the writer finish the queued lines (bounded: 3 s) */
        const uint32_t t0 = now32();
        while (lq_tail != lq_head && shot_thid >= 0 && now32() - t0 < 3000000u) sceKernelDelayThread(2000);
        lg_now("io_async: %u lines queued, %u dropped (ring full), %u bytes still pending after %.1f ms", lq_async, lq_dropped, lq_head - lq_tail, (now32() - t0) / 1000.0);
    }
    if (g.cfg.var_async || g.cfg.io_async)
        lg_now("gxm io: %u reads, %u writes, %.1f ms on the render thread since frame 1; loader %u loaded, %u warmed; boot compiles %d, skipped %d (var_compile_max %d)",
               gio_total.reads, gio_total.writes, gio_total.us / 1000.0, ld_loaded, ld_warmed, g.boot_compiles, g.boot_skipped, g.cfg.var_compile_max);
    lg_now("device_destroy: GXM stays initialised (it cannot be re-created in one process); frames %u, draws %u, refused %u, setup failures %u, compiles skipped for C heap %u",
           g.frame, g_stats.draws, g_stats.refused_draws, setup_fail_n, compile_heap_skips);
}

/* ---------------------------------------------------------------------------------------- resources */
static uint32_t gen_counter;
/* Bounded source trace for the user's square Chaos Drive glow and white pickup
 * quads. The draw trace records texture IDs; this ties small DXT resources back
 * to the guest routine that created them without logging every texture/frame. */
static uint32_t tex_origin_logged;

static void be_res_create(void *c, const sa2v_gfx_resource *d) {
    (void)c;
    if (!g.ready || g.broken) return;
    g.res_epoch++;                                 /* drops the "same pipeline" cache (Res pointers, layouts, programs) */
    Res *r = res_slot(d->id);
    if (!r) { setup_fail("resource table", (int)d->id); return; }
    memset(r, 0, sizeof *r);
    r->kind = d->kind; r->live = 1; r->w = d->width; r->h = d->height; r->levels = d->levels; r->fmt = d->format; r->usage = d->usage;
    r->parent = d->parent_id; r->level = d->level; r->gen = ++gen_counter; r->rtidx = -1;
    if (d->kind == SA2V_RES_TEXTURE && d->width <= 128 && d->height <= 128 &&
        (d->format == 0x31545844 || d->format == 0x33545844 || d->format == 0x35545844) &&
        tex_origin_logged < 32) {
        extern volatile uint32_t sa2v_cur_fn;
        lg("TEXORIGIN id %u %ux%u fmt %08x levels %u usage %u parent %u level %u caller %08x",
           d->id, d->width, d->height, d->format, d->levels, d->usage, d->parent_id, d->level,
           sa2v_cur_fn);
        tex_origin_logged++;
    }
    switch (d->kind) {
    case SA2V_RES_TEXTURE: {
        uint32_t t0 = now32(), save_fn = sa2v_cur_fn;
        sa2v_cur_fn = 0xFD0018u;                   /* profiler: backend texture creation (pool / CDRAM block / render target) */
        tex_create(r, d->id);
        sa2v_cur_fn = save_fn;
        gw.texc_us += now32() - t0; gw.texc_n++;
        if (r->is_rt) { gw.texc_rt++; uint32_t bw, bh; int f8; rt_dims(r, &bw, &bh, &f8); gw.texc_bytes += (f8 ? 1u : 4u) * bw * bh; } else gw.texc_bytes += r->mem_bytes;
        if ((uint64_t)r->w * r->h > (uint64_t)gw.texc_max_w * gw.texc_max_h) { gw.texc_max_w = r->w; gw.texc_max_h = r->h; }
        break;
    }
    case SA2V_RES_CUBE: case SA2V_RES_VOLUME: lg("resource %u: cube/volume textures are not supported (kind %u)", d->id, d->kind); break;
    case SA2V_RES_SURFACE: r->usable = 1; break;
    case SA2V_RES_VB: case SA2V_RES_IB:
        g_stats.buf_created++;
        r->own_uid = 0;
        r->mem_bytes = ALIGN(d->width ? d->width : 16u, 16u) + 16u;
        { HC_T0_ANY(tp_); HC_T0(tm_); r->mem = pool_alloc_flush(r->mem_bytes); HC_T1(tp_, HC_POOL, r->mem_bytes); HC_T1(tm_, HC_POOLM, r->mem_bytes); }
        if (!r->mem && r->mem_bytes >= (256u << 10)) {
            SceUID u = -1;
            r->mem = tex_alloc_own_block(r->mem_bytes, &u);
            if (r->mem) { r->own_uid = u; g_stats.pool_failures--; memset(r->mem, 0, r->mem_bytes); lg("buffer %u: pool full, own block (%u bytes)", d->id, r->mem_bytes); }
        } else if (!r->mem) {
            SceUID u = -1;
            uint8_t *p = gpu_alloc_uid(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, ALIGN(r->mem_bytes, 4096u), SCE_GXM_MEMORY_ATTRIB_READ, &u);
            if (!p) g_stats.setup_errors--;
            else { r->mem = p; r->own_uid = u; g_stats.pool_failures--; memset(p, 0, r->mem_bytes); mst.own_n++; mst.own_made++; mst.own_bytes += r->mem_bytes; mst.own_user_n++; mst.own_user_bytes += r->mem_bytes; lg("buffer %u: pool full, small own block (%u bytes)", d->id, r->mem_bytes); }
        }
        r->ibits = d->kind == SA2V_RES_IB ? d->format : 0;
        sa2v_idx_buf_create(&r->ib); sa2v_idx_buf_create(&r->fb);
        r->usable = r->mem != NULL;
        if (!r->mem) { r->mem_bytes = 0; sa2v_cs_poolx++; lg("buffer %u (%u bytes): pool exhausted", d->id, d->width); }
        break;
    case SA2V_RES_DECL:
        r->lay = malloc(sizeof *r->lay);
        if (r->lay) { if (sa2v_gxm_layout_from_decl(r->lay, d->code, d->code_bytes)) lg("declaration %u unusable: %s", d->id, r->lay->why); r->usable = r->lay->n >= 0; }
        if (r->lay && r->usable && g.cfg.log_ui_draws) {       /* POSTERDIAG: what each declaration id means (usage.index/type@offset) */
            char el[200]; int m = 0; el[0] = 0;
            for (int e = 0; e < r->lay->n && m < (int)sizeof el - 24; e++) m += snprintf(el + m, sizeof el - (size_t)m, " u%d.%d/t%d@%d", r->lay->el[e].usage, r->lay->el[e].index, r->lay->el[e].type, r->lay->el[e].off);
            lg("DECLDIAG declaration %u (layout 0x%x): %d elements end %d:%s", d->id, d->id, r->lay->n, r->lay->end, el);
        }
        break;
    case SA2V_RES_VS: case SA2V_RES_PS: shd_create(r, d); r->usable = r->shd && r->shd->usable; break;
    default: break;
    }
}

static void be_res_update(void *c, const sa2v_gfx_resource *d, const sa2v_gfx_update *u) {
    (void)c;
    Res *r = res_get(d->id);
    if (!r || !r->usable) return;
    if (r->kind == SA2V_RES_TEXTURE && u->level == 0 && !u->x && !u->y && !r->is_rt && !r->bs && r->w == SA2V_VEIL_W && r->h == SA2V_VEIL_H && (r->fmt == 21 || r->fmt == 22) &&
        sa2v_veil_is_marker(u->data, u->bytes)) {   /* the veil pak's placeholder upload: this texture is the picker veil */
        r->veil = 1; g_veil_id = d->id; g_veil_ready = 0; g_veil_done = 0;
        lg("VEIL texture %u (%ux%u fmt %u, %s): marker seen", d->id, r->w, r->h, r->fmt, r->linear ? "linear" : "swizzled");
    }
    if (r->kind == SA2V_RES_TEXTURE) {
        uint32_t t0 = now32(), save_fn = sa2v_cur_fn;
        sa2v_cur_fn = 0xFD0019u;                   /* profiler: texture upload (swizzle / Morton copy into GPU memory) */
        const int did = tex_update(r, u);
        sa2v_cur_fn = save_fn;
        if (did && !r->is_rt) {
            uint32_t lw = u->level < 16 && (r->w >> u->level) ? r->w >> u->level : 1, lh = u->level < 16 && (r->h >> u->level) ? r->h >> u->level : 1;
            gw.upl_n++; gw.upl_bytes += u->bytes; gw.upl_us += now32() - t0; if (u->bytes > gw.upl_max) gw.upl_max = u->bytes;
            if (r->bs) gw.upl_dxt++; else if (r->linear) gw.upl_lin++; else gw.upl_swz++;
            if (u->x || u->y || (u->w && u->w < lw) || (u->h && u->h < lh)) gw.upl_part++;
        }
        return;
    }
    if (r->kind == SA2V_RES_VB || r->kind == SA2V_RES_IB) {
        uint32_t n = u->bytes ? u->bytes : u->w;
        if (!u->data || (uint64_t)u->x + n > r->mem_bytes) { lg("buffer %u update [%u,+%u) outside %u bytes", d->id, u->x, n, r->mem_bytes); return; }
        if (!u->y) rename_storage(r);   /* u->y==1: NOOVERWRITE append-only into untouched tail (land_bake pool VB) — never rename/read CDRAM */
        memcpy(r->mem + u->x, u->data, n);
        if (r->kind == SA2V_RES_VB) { sa2v_idx_buf_update(&r->ib, u->x, u->y == 1); sa2v_idx_buf_update(&r->fb, u->x, u->y == 1); }   /* idx_draw lists / fog_skip boxes built from these bytes are dropped */
        gw.buf_n++; gw.buf_bytes += n;
    }
}

static void be_res_destroy(void *c, const sa2v_gfx_resource *d) {
    (void)c;
    Res *r = res_get(d->id);
    if (!r) return;
    g.res_epoch++;
    gw.destroys++;
    if (r->veil && g_veil_id == d->id) { g_veil_id = 0; g_veil_ready = 0; g_veil_done = 0; }
    if (r->kind == SA2V_RES_TEXTURE && r->is_rt && g.scene_open && g.scene_tgt.is_rt && g.scene_tgt.rtidx == r->rtidx) scene_end();
    if (r->kind == SA2V_RES_TEXTURE && r->is_rt) rt_release(r);
    if (r->kind == SA2V_RES_TEXTURE || r->kind == SA2V_RES_VB || r->kind == SA2V_RES_IB) tex_release_mem(r);
    if (r->kind == SA2V_RES_DECL) {
        for (int i = 0; i < g.nvprog; i++) if (g.vprogs[i].lay_key == d->id) g.vprogs[i].dead = 1;
        free(r->lay);
    }
    memset(r, 0, sizeof *r);                       /* Shd/Prog objects stay allocated (referenced by cached GXM programs) */
}

/* ---------------------------------------------------------------------------------------- D3DX surface copy
 * D3DXLoadSurfaceFromSurface(dst, -, dstRect, src, -, srcRect, filter, key) with the back buffer as the source: the game
 * copies the finished card into a 960x544 X8R8G8B8 texture when a stage load starts, and the loading screen then draws
 * that texture full screen behind "Now Loading" (also its pause screen background). Without this copy the texture stayed
 * black: the stage title card vanished during the load and came back when the stage was loaded (user report 2026-10-24;
 * host recording build/tc-host: frame 150 copies, frames 151-182 draw only texture + ring + text).
 * CPU copy: end the open scene, wait for the GPU (sceGxmFinish), read the A8B8G8R8 back buffer, write ARGB texels (nearest
 * scaling for rectangles of another size). The GPU is idle afterwards, so the texture is written in place. Rare (once per
 * load / pause): one GPU wait and a ~2 MB CDRAM read. Only ARGB textures (level 0, not render targets) as destination. */
static void be_on_d3dx(void *c, const sa2v_gfx_d3dx *k) {
    (void)c;
    if (k->entry != SA2V_D3DX_LOAD_SURFACE || !g.ready || g.broken) return;
    static uint32_t nlog;
    Res *ds = res_get(k->dst_id), *ss = res_get(k->src_id);
    Res *dt = ds && ds->kind == SA2V_RES_SURFACE ? res_get(ds->parent) : NULL;
    const char *why = NULL;
    if (!ss || k->src_id != g.backbuffer_id) why = "source is not the back buffer";
    else if (!dt || dt->kind != SA2V_RES_TEXTURE || ds->level != 0) why = "destination is not level 0 of a texture";
    else if (!dt->usable || dt->is_rt || dt->bs != 0 || !dt->mem || (dt->fmt != 21 && dt->fmt != 22)) why = "destination is not an ARGB texture the backend owns";
    if (why) { g_stats.d3dx_copy_refused++; if (nlog++ < 8) lg("D3DXLoadSurfaceFromSurface %u -> %u ignored: %s", k->src_id, k->dst_id, why); return; }
    dt->at_lv[0] = 0; dt->at_amin = 0;             /* at_off: back-buffer pixels written outside tex_update: no alpha bound */
    /* rectangles: guest RECTs (left, top, right, bottom); NULL = the whole surface. Source in game back-buffer pixels. */
    int32_t sr[4] = {0, 0, (int32_t)g.dw, (int32_t)g.dh}, dr[4] = {0, 0, (int32_t)dt->w, (int32_t)dt->h};
    if (k->argc >= 6 && k->args[5]) memcpy(sr, k->rt->mem + k->args[5], 16);
    if (k->argc >= 3 && k->args[2]) memcpy(dr, k->rt->mem + k->args[2], 16);
    if (dr[0] < 0) dr[0] = 0;
    if (dr[1] < 0) dr[1] = 0;
    if (dr[2] > (int32_t)dt->w) dr[2] = (int32_t)dt->w;
    if (dr[3] > (int32_t)dt->h) dr[3] = (int32_t)dt->h;
    if (sr[2] <= sr[0] || sr[3] <= sr[1] || dr[2] <= dr[0] || dr[3] <= dr[1]) { g_stats.d3dx_copy_refused++; return; }
    const uint32_t t0 = now32(), save_fn = sa2v_cur_fn;
    if (g.pend_clear) {                            /* a Clear with no drawing yet: run it so the copy sees it */
        Tgt t; memset(&t, 0, sizeof t); t.rtidx = -1; t.w = W; t.h = H; t.sx = g.sx; t.sy = g.sy;
        if (ensure_scene(&t) < 0) g.pend_clear = 0;
    }
    scene_end();
    gpu_finish();
    sa2v_cur_fn = 0xFD001Au;                       /* profiler: counted with copy-on-write (CPU copy of GPU memory) */
    const uint32_t *fb = (const uint32_t *)g.color[g.back];
    /* One bounded diagnostic per title-card capture. This runs after the existing GPU fence,
     * so it measures copied image pixels without adding a per-frame readback or wait. */
    uint32_t card_snapshot = 0;
    if (k->rt && k->rt->mem && k->rt->lo <= 0x01A5A284u && k->rt->hi >= 0x01A5A288u)
        memcpy(&card_snapshot, k->rt->mem + 0x01A5A284u, sizeof card_snapshot);
    if (card_snapshot && g.cfg.log_ui_draws) {
        titletrace_gpu_until = g.frame + 450u;
        static uint32_t card_logs;
        if (card_logs++ < 32) {
            unsigned blue = 0;
            for (unsigned y = 32; y < H; y += 32) {
                uint32_t p = fb[(size_t)y * W + 40u];
                unsigned r = p & 255u, gr = (p >> 8) & 255u, b = (p >> 16) & 255u;
                if (b > r + 40u && b > gr + 40u) ++blue;
            }
            lg("TITLECAP frame %u buffer %d scenes %u: blue strip samples %u/%u", g.frame, g.back,
               (unsigned)g.back_scenes, blue, (unsigned)((H - 1) / 32));
        }
    }
    const float fx = g.sx * (float)(sr[2] - sr[0]) / (float)(dr[2] - dr[0]), fy = g.sy * (float)(sr[3] - sr[1]) / (float)(dr[3] - dr[1]);
    const uint32_t amask = dt->fmt == 22 ? 0xFF000000u : 0u;
    const uint32_t cw = (uint32_t)(dr[2] - dr[0]), ch = (uint32_t)(dr[3] - dr[1]);
    /* The common 960x544 pause/title-card capture used to recompute ceil-log2 dimensions and interleave both
     * coordinates for every pixel. Cache source X and Morton X/Y terms once; the inner loop now does only the
     * source read, channel swap and one address add. Allocation failure keeps the exact reference path. */
    int32_t *srcx = (int32_t *)malloc((size_t)cw * sizeof *srcx);
    uint32_t *xoff = (uint32_t *)malloc((size_t)cw * sizeof *xoff);
    uint32_t *yoff = (uint32_t *)malloc((size_t)ch * sizeof *yoff);
    if (srcx && xoff && yoff) {
        if (!dt->linear) sa2v_gxm_morton_axes(xoff, (uint32_t)dr[0], cw, yoff, (uint32_t)dr[1], ch, dt->pw, dt->ph);
        else {
            for (uint32_t x = 0; x < cw; x++) xoff[x] = (uint32_t)dr[0] + x;
            for (uint32_t y = 0; y < ch; y++) yoff[y] = (uint32_t)dr[1] + y;
        }
        for (uint32_t x = 0; x < cw; x++) {
            int32_t px = (int32_t)(g.sx * (float)sr[0] + fx * ((float)x + 0.5f));
            if (px < 0) px = 0;
            if (px >= W) px = W - 1;
            srcx[x] = px;
        }
        /* Wave 34B: burst-read uncached CDRAM framebuffer into cached LPDDR rows & write 64B NEON bursts (kills ~210 ms pause/load hitch!) */
        uint32_t *rbuf = (uint32_t *)malloc(4u * (size_t)cw * sizeof(uint32_t));
        uint32_t *srow = (uint32_t *)malloc((size_t)W * sizeof(uint32_t));
        int is_1to1 = (cw == (uint32_t)W);
        if (is_1to1) { for (uint32_t x = 0; x < cw; x++) if (srcx[x] != (int32_t)x) { is_1to1 = 0; break; } }
        const int can_morton4 = !dt->linear && dt->pw >= 4u && dt->ph >= 4u && ((dr[0] & 3) == 0) && ((dr[1] & 3) == 0);
        if (rbuf && srow) {
            int32_t cached_py = -1;
            uint32_t y = 0;
            for (; y < ch; ) {
                const uint32_t nblk = (can_morton4 && (y + 4u <= ch)) ? 4u : 1u;
                for (uint32_t r = 0; r < nblk; r++) {
                    int32_t py = (int32_t)(g.sy * (float)sr[1] + fy * ((float)(y + r) + 0.5f));
                    if (py < 0) py = 0;
                    if (py >= H) py = H - 1;
                    if (py != cached_py) {
                        const uint8_t *src_b = (const uint8_t *)(fb + (size_t)py * W);
                        uint8_t *dst_b = (uint8_t *)srow;
                        uint32_t nb = (uint32_t)W * 4u, o = 0;
#if defined(__ARM_NEON)
                        for (; o + 64u <= nb; o += 64u) {
                            uint8x16_t q0 = vld1q_u8(src_b + o), q1 = vld1q_u8(src_b + o + 16u);
                            uint8x16_t q2 = vld1q_u8(src_b + o + 32u), q3 = vld1q_u8(src_b + o + 48u);
                            vst1q_u8(dst_b + o, q0); vst1q_u8(dst_b + o + 16u, q1);
                            vst1q_u8(dst_b + o + 32u, q2); vst1q_u8(dst_b + o + 48u, q3);
                        }
#endif
                        if (o < nb) memcpy(dst_b + o, src_b + o, nb - o);
                        cached_py = py;
                    }
                    uint32_t *out_r = rbuf + (size_t)r * cw;
                    if (is_1to1) {
                        uint32_t x = 0;
#if defined(__ARM_NEON)
                        const uint8x16_t v_am = vdupq_n_u8(amask ? 0xFFu : 0x00u);
                        for (; x + 16u <= cw; x += 16u) {
                            uint8x16x4_t p = vld4q_u8((const uint8_t *)(srow + x));
                            uint8x16_t tmp = p.val[0]; p.val[0] = p.val[2]; p.val[2] = tmp;
                            if (amask) p.val[3] = vorrq_u8(p.val[3], v_am);
                            vst4q_u8((uint8_t *)(out_r + x), p);
                        }
#endif
                        for (; x < cw; x++) {
                            uint32_t v = srow[x];
                            out_r[x] = (v & 0xFF00FF00u) | ((v & 0xFFu) << 16) | ((v >> 16) & 0xFFu) | amask;
                        }
                    } else {
                        for (uint32_t x = 0; x < cw; x++) {
                            uint32_t v = srow[srcx[x]];
                            out_r[x] = (v & 0xFF00FF00u) | ((v & 0xFFu) << 16) | ((v >> 16) & 0xFFu) | amask;
                        }
                    }
                }
                if (dt->linear) {
                    const uint32_t dy = (uint32_t)(dr[1] + (int32_t)y);
                    uint8_t *dst_b = dt->mem + 4u * (dy * dt->pw + (uint32_t)dr[0]);
                    const uint8_t *src_b = (const uint8_t *)rbuf;
                    uint32_t nb = cw * 4u, o = 0;
#if defined(__ARM_NEON)
                    for (; o + 64u <= nb; o += 64u) {
                        uint8x16_t q0 = vld1q_u8(src_b + o), q1 = vld1q_u8(src_b + o + 16u);
                        uint8x16_t q2 = vld1q_u8(src_b + o + 32u), q3 = vld1q_u8(src_b + o + 48u);
                        vst1q_u8(dst_b + o, q0); vst1q_u8(dst_b + o + 16u, q1);
                        vst1q_u8(dst_b + o + 32u, q2); vst1q_u8(dst_b + o + 48u, q3);
                    }
#endif
                    if (o < nb) memcpy(dst_b + o, src_b + o, nb - o);
                } else if (nblk == 4u) {
                    const uint32_t *r0 = rbuf, *r1 = rbuf + cw, *r2 = rbuf + 2u * cw, *r3 = rbuf + 3u * cw;
                    const uint32_t yo0 = yoff[y];
                    uint32_t x = 0;
                    for (; x + 4u <= cw; x += 4u) {
                        uint32_t tile[16];
                        tile[0]  = r0[x + 0]; tile[1]  = r0[x + 1]; tile[2]  = r1[x + 0]; tile[3]  = r1[x + 1];
                        tile[4]  = r0[x + 2]; tile[5]  = r0[x + 3]; tile[6]  = r1[x + 2]; tile[7]  = r1[x + 3];
                        tile[8]  = r2[x + 0]; tile[9]  = r2[x + 1]; tile[10] = r3[x + 0]; tile[11] = r3[x + 1];
                        tile[12] = r2[x + 2]; tile[13] = r2[x + 3]; tile[14] = r3[x + 2]; tile[15] = r3[x + 3];
                        uint8_t *dst_b = dt->mem + 4u * (xoff[x] | yo0);
#if defined(__ARM_NEON)
                        const uint8_t *tb = (const uint8_t *)tile;
                        uint8x16_t q0 = vld1q_u8(tb), q1 = vld1q_u8(tb + 16u), q2 = vld1q_u8(tb + 32u), q3 = vld1q_u8(tb + 48u);
                        vst1q_u8(dst_b, q0); vst1q_u8(dst_b + 16u, q1); vst1q_u8(dst_b + 32u, q2); vst1q_u8(dst_b + 48u, q3);
#else
                        memcpy(dst_b, tile, 64u);
#endif
                    }
                    for (; x < cw; x++) {
                        for (uint32_t r = 0; r < 4u; r++) {
                            const uint32_t v = (rbuf + (size_t)r * cw)[x];
                            memcpy(dt->mem + 4u * (xoff[x] | yoff[y + r]), &v, 4u);
                        }
                    }
                } else {
                    const uint32_t yo = yoff[y];
                    for (uint32_t x = 0; x < cw; x++) {
                        const uint32_t v = rbuf[x];
                        memcpy(dt->mem + 4u * (xoff[x] | yo), &v, 4u);
                    }
                }
                y += nblk;
            }
            free(rbuf); free(srow);
        } else {
            free(rbuf); free(srow);
            for (uint32_t y = 0; y < ch; y++) {
                const int32_t dy = dr[1] + (int32_t)y;
                int32_t py = (int32_t)(g.sy * (float)sr[1] + fy * ((float)y + 0.5f));
                if (py < 0) py = 0;
                if (py >= H) py = H - 1;
                const uint32_t *row = fb + (size_t)py * W;
                for (uint32_t x = 0; x < cw; x++) {
                    uint32_t v = row[srcx[x]];          /* A8B8G8R8 surface: 0xAABBGGRR -> ARGB texel 0xAARRGGBB */
                    v = (v & 0xFF00FF00u) | ((v & 0xFFu) << 16) | ((v >> 16) & 0xFFu) | amask;
                    const uint32_t off = dt->linear ? (uint32_t)dy * dt->pw + xoff[x] : xoff[x] | yoff[y];
                    memcpy(dt->mem + 4u * off, &v, 4);
                }
            }
        }
    } else {
        for (int32_t y = dr[1]; y < dr[3]; y++) {
            int32_t py = (int32_t)(g.sy * (float)sr[1] + fy * ((float)(y - dr[1]) + 0.5f));
            if (py < 0) py = 0;
            if (py >= H) py = H - 1;
            const uint32_t *row = fb + (size_t)py * W;
            for (int32_t x = dr[0]; x < dr[2]; x++) {
                int32_t px = (int32_t)(g.sx * (float)sr[0] + fx * ((float)(x - dr[0]) + 0.5f));
                if (px < 0) px = 0;
                if (px >= W) px = W - 1;
                uint32_t v = row[px];
                v = (v & 0xFF00FF00u) | ((v & 0xFFu) << 16) | ((v >> 16) & 0xFFu) | amask;
                uint32_t off = dt->linear ? (uint32_t)y * dt->pw + (uint32_t)x : sa2v_gxm_morton((uint32_t)x, (uint32_t)y, dt->pw, dt->ph);
                memcpy(dt->mem + 4u * off, &v, 4);
            }
        }
    }
    free(srcx); free(xoff); free(yoff);
    sa2v_upload_forget(&dt->upl_cache);
    sa2v_cur_fn = save_fn;
    g_stats.d3dx_copies++;
    gw.ren_n++; gw.ren_bytes += 4u * (uint32_t)(dr[2] - dr[0]) * (uint32_t)(dr[3] - dr[1]); gw.ren_us += now32() - t0;
    if (nlog++ < 32) lg("D3DXLoadSurfaceFromSurface frame %u buffer %d caller %08x src %u dst %u (%ux%u) card %08x in %u us", g.frame, g.back, k->rt ? k->rt->cur_caller : 0, k->src_id, ds->parent, dt->w, dt->h, card_snapshot, now32() - t0);
}

sa2v_gfx_backend sa2v_gfx_gxm_backend(const sa2v_gxm_config *cfg) {
    if (cfg) g.cfg = *cfg; else sa2v_gxm_config_default(&g.cfg);
    if (!g.cfg.cache_dir) g.cfg.cache_dir = "ux0:data/sa2v/shaders";
    if (!g.cfg.log_path) g.cfg.log_path = "ux0:data/sa2v/gxm.log";
    g.log_fd = -1;
    sa2v_gfx_backend b;
    memset(&b, 0, sizeof b);
    b.name = "gxm (native Vita GPU)";
    b.device_create = be_device_create; b.device_reset = be_device_reset; b.device_destroy = be_device_destroy;
    b.begin_scene = be_begin_scene; b.end_scene = be_end_scene;
    b.clear = be_clear; b.draw = be_draw; b.draw_up = be_draw_up; b.present = be_present;
    b.resource_create = be_res_create; b.resource_update = be_res_update; b.resource_destroy = be_res_destroy;
    b.on_d3dx = be_on_d3dx;
    b.draw_packet = be_draw_packet;
    b.up_ring = be_up_ring; b.up_split = be_up_split; b.draw_up_placed = be_draw_up_placed;
    b.draw_group = be_draw_group;
    b.v2_reset = be_v2_reset;
    return b;
}
#endif /* __vita__ */
