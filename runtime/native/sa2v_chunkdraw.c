/* sa2v_chunkdraw.c: the native GC-model draw (guest 0x42BED0 and the hot parts of its callees) plus, in the host
 * research build only, the display-pass instrumentation that measured it (helper work 2026-10-23/24; tools/chunkdraw/README.md).
 *
 * What the City Escape display pass draws (VERIFIED on the host, tools/chunkdraw/README.md): ~90 % of its D3D draws are
 * DrawPrimitive from vertex buffers made by the GC ("Ginja") model path, guest 0x42BED0 (per model: a list of opaque and
 * a list of translucent mesh sets {parameter list, count, GX display list, size}; per mesh set 0x42BDB0 applies the
 * parameter list through the render-state handlers at 0x174B334, 0x41BAD0 rebuilds the vertex declaration when flagged,
 * 0x41C9B0 looks the display list up in the converted-list cache (0x41C8A0, a std::map) and replays the cached
 * vertex-buffer draws with 0x41BE30). The vertices are model-space; the vertex shader transforms them (the matrices are
 * vertex-shader constants). The Ninja chunk path (0x42D500, CPU-transformed DrawPrimitiveUP strips) is ~10 % of draws.
 *
 * Game build (default): this file defines sub_42bed0; the x86c body in sa2v_native_logic.c is renamed cdx_42bed0
 * (integration step, tools/chunkdraw/README.md). sa2v_chunkdraw_mode (run.cfg chunkdraw=N, default 0): 0 = the x86c
 * body (unchanged game path), 1 = cdw_42bed0 below.
 * Host research build (-DCDW_RESEARCH, tools/chunkdraw/build.sh) adds, all default off:
 *   env SA2V_CHUNKDRAW=N         the mode
 *   env SA2V_CHUNKDRAW_STATS=1|2 inclusive times and counts, one CHUNKDRAW line per 300 guest frames on stderr
 *                                (1: display pass, GC models, chunk models; 2: also inner functions / handlers, which
 *                                costs ~0.1-0.3 ms per frame of timer calls); SA2V_CHUNKDRAW_CLOCK=cpu: thread CPU time
 *   env SA2V_CHUNKDRAW_SKIP=N    CHANGES THE IMAGE: bit 0 skips GC models, bit 1 chunk models (elimination upper bound)
 *   env SA2V_CHUNKDRAW_MEMHASH=N render-state memory hashes after every Nth display pass (tools/chunkdraw/verify*.sh)
 *   env SA2V_CHUNKDRAW_FAULT=N   corrupts the N-th native sampler state (tests the verification)
 *   env SA2V_CHUNKDRAW_STAGES=1|2 cycle costs per stage of the native's COM calls (dispatch / front end / backend record /
 *                                host recorder hook) and of its guest callees, one CHUNKDRAW STAGES block per 300 frames;
 *                                2: the backend goes through the GXM submission thread (null inner) so the record's
 *                                producer cost is measured as the Vita's main thread pays it
 *   wrappers of 0x4704B0, 0x42BDB0, 0x41C9B0, 0x41C8A0, 0x41BE30, 0x42D500 for the timings (their bodies renamed cdx_X). */
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#if defined(__ARM_NEON)
#include <arm_neon.h>
#endif
#include "sa2v_com.h"

#if defined(__arm__)
#  include "offsets_vita.h"
#  define N_EAX VITA_EAX
#  define N_ECX VITA_ECX
#  define N_EDX VITA_EDX
#  define N_EBX VITA_EBX
#  define N_ESI VITA_ESI
#  define N_EDI VITA_EDI
#  define N_EBP VITA_EBP
#  define N_ESP VITA_ESP
#  define N_CW  VITA_FPU_CW
#else
#  include "offsets_host.h"
#  define N_EAX HOST_EAX
#  define N_ECX HOST_ECX
#  define N_EDX HOST_EDX
#  define N_EBX HOST_EBX
#  define N_ESI HOST_ESI
#  define N_EDI HOST_EDI
#  define N_EBP HOST_EBP
#  define N_ESP HOST_ESP
#  define N_CW  HOST_FPU_CW
#endif
#include "sa2v_rt.h"
#include "sa2v_chunkdraw_amb.h"   /* round 9: the ambient colour leaves (difftested: tools/chunkdraw/amb_diff.sh) */
#include "sa2v_d3d9.h"       /* CDW_CSKIP reads the front end's shader-constant state; CDW_MERGE its vertex-buffer stores */
#include "sa2v_cull.h"       /* CDW_CULL 524288: the exact frustum cull of a mesh-set draw (Phase 2f) */
#include "sa2v_nrq.h"        /* native render queue: rq_const site memos + per-call-site counters (docs/NATIVE_RQ.md) */
sa2v_d3d9 *sa2v_d3d9_of(sa2v_rt *rt);
#if defined(CDW_RESEARCH)
#  include <time.h>
#  include "sa2v_gfx_thread.h"   /* STAGES=2 and the profiler's SA2V_CHUNKDRAW_PROF_THREAD option */
#endif

typedef uint8_t u8;
typedef uint32_t __attribute__((may_alias, aligned(1))) u32u;
typedef uint16_t __attribute__((may_alias, aligned(1))) u16u;
/* Guest memory is read and written ONLY through these five accessors (and the cdwa_* ones of sa2v_chunkdraw_amb.h): the
 * Phase 2 packet build (runtime/native/sa2v_packet.c, chunkdraw bit CDW_PACKET) compiles this same file a second time
 * with -DCDW_CAPTURE and its own recording accessors, so every guest read and write of a mesh set is seen there. A raw
 * `g[...]` or `memcpy(g + ...)` in the mesh-set path would escape that record (tools/chunkdraw/pkt_lint.sh checks). */
#if !defined(CDW_CAPTURE)
static inline uint32_t rd32(const u8 *p) { return *(const u32u *)p; }
static inline uint32_t rd16(const u8 *p) { return *(const u16u *)p; }
static inline uint8_t rd8(const u8 *p) { return *p; }   /* uint8_t like g[x] (a uint32_t changed GCC's code) */
static inline void wr32(u8 *p, uint32_t v) { *(u32u *)p = v; }
static inline void wr8(u8 *p, uint8_t v) { *p = v; }
/* the hooks of the capture build (empty here: the game's object code is unchanged) */
#define CDW_CAP_COM(g, self, vo, ret, esp, a, n) do { } while (0)
#define CDW_CAP_COM_END(r) do { } while (0)
#define CDW_CAP_GUEST() do { } while (0)
#define CDW_CAP_GUEST_VA(va) do { } while (0)
#define CDW_CAP_REFUSE(why) do { } while (0)
#define CDW_CAP_CW(cw) do { } while (0)
#define CDW_CAP_ND(nd, open) do { } while (0)
#define CDW_STAMP(g, node) wr32((g) + (node) + 0x2Cu, rd32((g) + CDW_FRAME_COUNTER))   /* 0x41C790's frame stamp of a node */
#define CDW_PK_SET_BEGIN(s, g, r, fb, ms, pass) do { } while (0)
#define CDW_PK_SET_END(s, g, r) do { } while (0)
#define CDW_GLOBAL                 /* definitions here; `extern` in the capture build */
#define CDW_COPY32(g, dst, src) wr32((g) + (dst), rd32((g) + (src)))   /* a pure copy (the capture build: a copy op) */
#define CDW_RDX32(p, dead) rd32(p)                                      /* a read whose value is dead when `dead` (capture: not an input then) */
#endif

CDW_GLOBAL int sa2v_chunkdraw_mode;     /* run.cfg chunkdraw=N, a bitmask (0 = the x86c body everywhere) */
#define CDW_GC    1   /* the native GC-model draw (0x42BED0 and its hot callees) */
#define CDW_DECL  2   /* + native vertex-declaration rebuild 0x41BAD0 (needs CDW_GC) */
#define CDW_MEMO  4   /* + display-list cache lookup memo (needs CDW_GC and the 0x41C150 clear hook) */
#define CDW_CHUNK 8   /* + native Ninja chunk-model path 0x42D500 */
#define CDW_MERGE 256 /* + one draw per two-element display-list node, opaque mesh sets (below) */
#define CDW_CSKIP 512 /* + unchanged shader-constant uploads not issued (below) */
#define CDW_MERGE_XLU 1024 /* + CDW_MERGE also for translucent mesh sets (the node's two elements keep their order and
                            * share the mesh set's blend state; off by default so an A/B can separate the two) */
/* 2048 CDW_NODETAB (round 11): the per-node side table, defined with the cache-hit path below (needs CDW_GC + the clear
 * hook; off by default). 8192 CDW_KEYTAB (round 14): the side table keyed by the display-list address, one probe per
 * hit instead of memo -> node -> table (needs 2048 and CDW_MEMO; off by default). 16384 CDW_TEXPF (round 14): predicted
 * prefetch of the state-8 texture chain (and with 8192 of the keyed entry); loads only (off by default) */
extern volatile uint32_t sa2v_cur_fn;
void *cdx_42bed0(void *state, uint32_t pc, void *memory);   /* the x86c body (sa2v_native_logic.c, renamed) */

#define CDW_FRAME_COUNTER 0x01A5578Cu   /* the frame counter 0x41C790 stamps into its cache nodes */
#define CDW_PASS_FLAGS    0x025EFEE0u   /* bit 0: draw opaque mesh sets, bit 1: translucent (0x42BED0) */
#define CDW_SELF          0x42BED0u     /* the sampler's "current guest function" while the native runs */

/* guest calls on a guest frame (as sa2v_native_ninja2.c's gcall/icall) */
typedef void *gfn(void *, uint32_t, void *);
void *__remill_function_call(void *, uint32_t, void *);
typedef struct { uint32_t eax, ecx, edx, ebx, ebp, esi, edi; } regs;
#if defined(CDW_RESEARCH)
/* SA2V_CHUNKDRAW_STAGES (host research, 2026-10-27): cycle costs of the stages of every COM call the native issues
 * (dispatch, front-end method, backend record, host recorder hook) and of its guest callees; see cdw_stages_report */
static int cdw_stages, sg_in_com;
static uint64_t sg_guest_calls, sg_guest_cyc;
#if defined(__x86_64__)
static inline uint64_t cyc(void) { return __builtin_ia32_rdtsc(); }
#else
static inline uint64_t cyc(void) { return clock_gettime_nsec_np(CLOCK_UPTIME_RAW); }
#endif
#define SG_GUEST_BEGIN() const uint64_t sgt0_ = (cdw_stages && !sg_in_com) ? cyc() : 0
#define SG_GUEST_END() do { if (sgt0_) { sg_guest_cyc += cyc() - sgt0_; sg_guest_calls++; } } while (0)
#else
#define SG_GUEST_BEGIN() do { } while (0)
#define SG_GUEST_END() do { } while (0)
#endif

/* ---- run.cfg chunkdraw_prof=N (2026-10-27, prof helper; tools/chunkdraw/README.md 12): where the native GC draw's time
 * goes per mesh set, on the Vita as on the host. N = 0 off (every timing point is one `if (pf_cur)` on a static that
 * stays 0: no timer reads, no counters), N >= 1 = time 1 in N mesh sets (xorshift choice, so no aliasing with the
 * mesh-set pattern) with exclusive phases: the display-list lookup (memo / map walk / element check), each class of
 * COM call the native issues (timed around the call from the native's side: dispatch + front end + backend record, and
 * on the Vita any wait for the GXM submission ring), the guest callees it still runs (translated or x86c, by target
 * address; their own COM calls are inside them), the merged-buffer build of bit 256 (inclusive), and the rest = the
 * native's own bookkeeping (state-list walk, texture chain, wrapper caches, memo put, merge-table lookup). Timer: the
 * Vita's sceKernelGetProcessTimeWide through sa2v_plat_mono_us (a syscall, 1 us resolution: averages over thousands of
 * calls are unbiased, single values are not; the platform has no user-mode cycle counter), the host's
 * clock_gettime_nsec_np. The timer's own cost per read is measured at the first mesh set and subtracted per read
 * (2 per sampled set + 2 per timed leaf). Counts come from the sampled sets and are scaled by sets/sampled. Report:
 * sa2v_chunkdraw_prof_dump (the Vita's main.c at exit through lg -> log.txt; the host research harness per 300-frame
 * window with SA2V_CHUNKDRAW_STATS and at exit); sa2v_chunkdraw_prof_reset (main.c at the prof_from reset) restarts
 * the counts at the next mesh set. */
CDW_GLOBAL int sa2v_chunkdraw_prof;      /* run.cfg chunkdraw_prof=N (read in every build; the timing code only with SA2V_CHUNKDRAW_PROF_BUILD) */
#if defined(SA2V_CHUNKDRAW_PROF_BUILD)
/* Round 10 (2026-10-27): the profiler is compile-time. Vita: CMake -DSA2V_CHUNKDRAW_PROF=ON (poc/sa2v-vita/CMakeLists.txt,
 * default OFF); host research harness: tools/chunkdraw/build.sh (CDW_NOPROF=1 leaves it out). Why: the Vita bisect
 * (lead, City Escape 110 s runs) put +0.3-0.5 ms/frame on the build that only added the profiler (with chunkdraw_prof=0),
 * HYPOTHESIS code growth in the per-set path (text 31.4 -> 39.8 KB at -O3; the A9's L1I is 32 KB, the GC loop runs
 * ~800 sets/frame). With the define absent every PF_/PS_ macro below is empty and no pf_ symbol exists. */
#if !defined(__arm__)
#  include <time.h>
#endif
uint64_t sa2v_plat_mono_us(void);
static sa2v_rt *cdw_rt_of(void);   /* defined with CDW_CSKIP below */
enum { PF_LOOKUP, PF_OWN, PF_TEX, PF_SAMP, PF_RS, PF_CONST, PF_STREAM, PF_DRAW, PF_COM_OTHER, PF_GUEST, PF_BUILD, PF_N };
static const char *const pf_name[PF_N] = {"lookup/memo", "own bookkeeping", "SetTexture", "SetSamplerState", "SetRenderState",
    "Set*ShaderConstF", "SetStream/VtxDecl", "DrawPrimitive", "COM other", "guest callees", "merge build (256)"};
static struct { uint64_t ns; uint32_t calls; } pf[PF_N];
static struct { uint32_t va, calls; uint64_t ns; } pf_guest[16];
static uint32_t pf_sets, pf_sampled, pf_models, pf_frames, pf_frame_last, pf_frame_first, pf_thresh, pf_timer_ns, pf_guest_lost, pf_since_reset;
static uint64_t pf_set_ns, pf_t0set;
static uint32_t pf_rng = 0x2545F491u;
static int pf_cur, pf_in_com, pf_in_build;
static volatile int pf_reset_req;
static inline uint64_t pf_now(void) {
#if defined(__arm__)
    return sa2v_plat_mono_us() * 1000u;
#else
    return clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
#endif
}
/* sub-phases of "own bookkeeping" (round 8): each sampled set times ONE region (rotating), so the reads per sampled set
 * grow by 2 only; a region's exclusive time = its inclusive time - the leaves timed inside it (every phase above is a
 * leaf) - the timer cost of those leaves' reads and its own. Reported scaled by sets / sets-where-chosen. */
enum { PS_STATELIST, PS_TEX, PS_CB10, PS_BLEND, PS_LCA, PS_DECL, PS_DRAW, PS_N };
static const char *const ps_name[PS_N] = {"state list 42BDB0 (all)", " st8 texture chain+caches", " st10 cb10 transpose", " st4 blend caches",
    " st2/9/5 light/cb9/amb", "decl rebuild 41BAD0", "draw replay+merge tbl"};
static struct { int64_t ns; uint32_t calls, sets; } ps[PS_N];
static struct { int64_t ns; uint32_t calls; } pf_model;     /* the per-model prologue (0x42BE10 + frame writes), 1 in N models */
static uint64_t pf_leaf_ns; static uint32_t pf_leaf_calls, pf_rot; static int pf_sub = -1;
static inline void pf_add(int k, uint64_t dt) { pf[k].ns += dt; pf[k].calls++; pf_leaf_ns += dt; pf_leaf_calls++; }
/* Addendum (round 11, user's request): inside each COM class, the time the installed backend spends (on the Vita with
 * gxm_thread=1 the GXM submission thread's producer: the record into its ring and any wait for ring space; with
 * gxm_thread=0 the GXM submission itself; on the host harness the recorder / null backend) versus the rest of the call
 * (dispatch + the D3D9 front end). Done as the host STAGES=2 did it: the front end's backend vtable (sa2v_d3d9->be) is
 * replaced at the first sampled set by shims that time the inner entry and attribute it to the COM class in flight
 * (pf_class). Only draws (and resource updates: Lock/Unlock, the merge build) reach the backend: the state setters
 * are shadowed in the front end and the backend sees the state at the draw, so SetTexture / SetSamplerState /
 * SetRenderState / Set*ShaderConstantF / SetStreamSource / SetVertexDeclaration are front-end-only by construction. */
static sa2v_gfx_backend pf_be_in; static int pf_be_on, pf_class = -1; static uint32_t pf_be_hits, pf_be_had_draw;
static struct { uint64_t ns; uint32_t calls; } pf_be[PF_N];
static uint32_t pf_dcom0[2];
extern uint32_t sa2v_chunkdraw_dcom[4];
#define PF_BE_SHIM(name, proto, call) static void pf_be_##name proto { (void)c; pf_be_hits++; const uint64_t t0 = pf_class >= 0 ? pf_now() : 0; \
        pf_be_in.name call; if (t0) { pf_be[pf_class].ns += pf_now() - t0; pf_be[pf_class].calls++; } }
PF_BE_SHIM(draw, (void *c, const sa2v_gfx_state *st, const sa2v_gfx_draw *d), (pf_be_in.ctx, st, d))
PF_BE_SHIM(draw_up, (void *c, const sa2v_gfx_state *st, const sa2v_gfx_draw *d, const void *v, uint32_t vb, const void *ix, uint32_t ib), (pf_be_in.ctx, st, d, v, vb, ix, ib))
PF_BE_SHIM(clear, (void *c, const sa2v_gfx_state *st, const sa2v_gfx_clear *k), (pf_be_in.ctx, st, k))
PF_BE_SHIM(draw_packet, (void *c, const sa2v_gfx_state *st, const sa2v_pkt_record *r, const void *dl, uint32_t db), (pf_be_in.ctx, st, r, dl, db))
PF_BE_SHIM(resource_create, (void *c, const sa2v_gfx_resource *r), (pf_be_in.ctx, r))
PF_BE_SHIM(resource_update, (void *c, const sa2v_gfx_resource *r, const sa2v_gfx_update *u), (pf_be_in.ctx, r, u))
PF_BE_SHIM(resource_destroy, (void *c, const sa2v_gfx_resource *r), (pf_be_in.ctx, r))
static uint32_t pf_be_resource_update_borrowed(void *c, const sa2v_gfx_resource *r, const sa2v_gfx_update *u) {
    (void)c; const uint64_t t0 = pf_class >= 0 ? pf_now() : 0;
    const uint32_t tk = pf_be_in.resource_update_borrowed(pf_be_in.ctx, r, u);
    if (t0) { pf_be[pf_class].ns += pf_now() - t0; pf_be[pf_class].calls++; }
    return tk;
}
#if defined(CDW_RESEARCH)
static void *pf_rec_ctx; static void (*pf_rec_on_call)(void *, const sa2v_gfx_call *); static void (*pf_rec_on_d3dx)(void *, const sa2v_gfx_d3dx *);
static void pf_be_on_call(void *c, const sa2v_gfx_call *k) { (void)c; if (pf_rec_on_call) pf_rec_on_call(pf_rec_ctx, k); }
static void pf_be_on_d3dx(void *c, const sa2v_gfx_d3dx *k) { (void)c; if (pf_rec_on_d3dx) pf_rec_on_d3dx(pf_rec_ctx, k); }
#endif
static void pf_be_install(void) {
    sa2v_rt *rt = cdw_rt_of(); sa2v_d3d9 *d = rt ? sa2v_d3d9_of(rt) : NULL;
    if (!d || pf_be_on) return;
    pf_be_in = d->be;
#if defined(CDW_RESEARCH)
    /* host: the recorder backend has no draw entry (it observes through on_call); SA2V_CHUNKDRAW_PROF_THREAD=1 puts the
     * GXM submission thread with a null inner backend under the shim, as STAGES=2 did, so the producer's record cost is
     * measured as the Vita's main thread pays it (the recorder's observers are kept) */
    if (!d->be.draw && getenv("SA2V_CHUNKDRAW_PROF_THREAD")) {
        sa2v_gfx_backend nul = sa2v_gfx_null_backend; sa2v_gfx_thread_cfg cfg; sa2v_gfx_thread_cfg_default(&cfg); cfg.core = -1;
        sa2v_gfx_thread *th = NULL;
        sa2v_gfx_backend inner = sa2v_gfx_thread_backend(&nul, &cfg, &th);
        if (th) { inner.on_call = d->be.on_call; inner.on_d3dx = d->be.on_d3dx; pf_be_in = inner; pf_be_in.ctx = inner.ctx; }
        /* the observers keep the recorder's ctx: route them explicitly */
        if (th) { pf_be_in.on_call = NULL; pf_be_in.on_d3dx = NULL; }
        if (th) fprintf(stderr, "CHUNKDRAW PROF: GXM submission thread (null inner) under the backend shim\n");
    }
#endif
    pf_be_had_draw = pf_be_in.draw != NULL;
    sa2v_gfx_backend sh = pf_be_in;
#if defined(CDW_RESEARCH)
    sh.on_call = d->be.on_call; sh.on_d3dx = d->be.on_d3dx;   /* with the thread option: the recorder's observers through their own entries */
    if (sh.on_call && sh.ctx != d->be.ctx) { pf_rec_ctx = d->be.ctx; pf_rec_on_call = d->be.on_call; pf_rec_on_d3dx = d->be.on_d3dx; sh.on_call = pf_be_on_call; sh.on_d3dx = pf_be_on_d3dx; }
#endif
    if (sh.draw) sh.draw = pf_be_draw;
    if (sh.draw_up) sh.draw_up = pf_be_draw_up;
    if (sh.clear) sh.clear = pf_be_clear;
    if (sh.draw_packet) sh.draw_packet = pf_be_draw_packet;   /* Phase 2 (H-B's entry): timed as the draws */
    if (sh.resource_create) sh.resource_create = pf_be_resource_create;
    if (sh.resource_update) sh.resource_update = pf_be_resource_update;
    if (sh.resource_destroy) sh.resource_destroy = pf_be_resource_destroy;
    if (sh.resource_update_borrowed) sh.resource_update_borrowed = pf_be_resource_update_borrowed;
    sa2v_d3d9_set_backend(d, &sh);   /* the other entries (present, scenes, on_call, upload_wait) keep the inner ctx and go straight through */
    pf_be_on = 1;
}
static inline int pf_class_of(uint32_t vo) {
    return vo == 0x104u ? PF_TEX : vo == 0x114u ? PF_SAMP : vo == 0xE4u ? PF_RS : (vo == 0x178u || vo == 0x1B4u) ? PF_CONST
         : (vo == 0x190u || vo == 0x15Cu) ? PF_STREAM : vo == 0x144u ? PF_DRAW : PF_COM_OTHER;
}
#define PS_BEGIN(k) const int psk_ = (k); const uint64_t pss0_ = pf_sub == psk_ ? pf_now() : 0, pssl_ = pf_leaf_ns; const uint32_t pssc_ = pf_leaf_calls
#define PS_END() do { if (pss0_) { ps[psk_].ns += (int64_t)(pf_now() - pss0_) - (int64_t)(pf_leaf_ns - pssl_) - (int64_t)pf_timer_ns * (int64_t)(pf_leaf_calls - pssc_ + 1u); ps[psk_].calls++; } } while (0)
static void pf_guest_add(uint32_t va, uint64_t dt) {
    pf_add(PF_GUEST, dt);
    for (unsigned i = 0; i < 16; i++) {
        if (pf_guest[i].va == va || !pf_guest[i].va) { pf_guest[i].va = va; pf_guest[i].ns += dt; pf_guest[i].calls++; return; }
    }
    pf_guest_lost++;
}
static void pf_clear(void) {
    memset(pf, 0, sizeof pf); memset(pf_guest, 0, sizeof pf_guest); memset(ps, 0, sizeof ps); memset(&pf_model, 0, sizeof pf_model);
    pf_sets = pf_sampled = pf_models = pf_frames = pf_frame_first = pf_guest_lost = 0; pf_set_ns = 0; pf_frame_last = 0xFFFFFFFFu;
    pf_leaf_ns = 0; pf_leaf_calls = 0; memset(pf_be, 0, sizeof pf_be);
    pf_dcom0[0] = sa2v_chunkdraw_dcom[0]; pf_dcom0[1] = sa2v_chunkdraw_dcom[1];
}
static void pf_init(void) {
    const uint32_t n = (uint32_t)sa2v_chunkdraw_prof;
    pf_thresh = n <= 1u ? 65536u : 65536u / n;
    if (!pf_thresh) pf_thresh = 1u;
    /* the timer's own cost per read: the best of 8 batches of 64 back-to-back reads (a mean over one batch picks up
     * interrupts and scheduling and then over-corrects the short host phases; round 9) */
    uint64_t best = ~(uint64_t)0;
    for (int b = 0; b < 8; b++) {
        const uint64_t t0 = pf_now();
        for (int i = 0; i < 63; i++) (void)pf_now();
        const uint64_t dt = (pf_now() - t0) / 64u;
        if (dt < best) best = dt;
    }
    pf_timer_ns = (uint32_t)best;
    pf_be_install();
    pf_clear();
}
/* the start of a mesh set: the sampling choice and the counters (one call per mesh set while the key is on) */
static void pf_set_begin(const u8 *g) {
    if (!pf_thresh) pf_init();
    if (pf_reset_req) { pf_reset_req = 0; pf_clear(); pf_since_reset = 1; }
    pf_sets++;
    const uint32_t f = rd32(g + CDW_FRAME_COUNTER);
    if (f != pf_frame_last) { if (!pf_frames) pf_frame_first = f; pf_frame_last = f; pf_frames++; }
    pf_rng ^= pf_rng << 13; pf_rng ^= pf_rng >> 17; pf_rng ^= pf_rng << 5;
    pf_cur = (pf_rng & 0xFFFFu) < pf_thresh;
    pf_sub = -1;
    if (pf_cur) { pf_sampled++; pf_sub = (int)pf_rot; if (++pf_rot >= (uint32_t)PS_N) pf_rot = 0; ps[pf_sub].sets++; pf_t0set = pf_now(); }
}
static void pf_set_end(void) { if (pf_cur) { pf_set_ns += pf_now() - pf_t0set; pf_cur = 0; pf_sub = -1; } }
/* the per-model prologue, 1 in N models (its own reads; a model is not a mesh set) */
static uint64_t pf_model_begin(void) {
    if (!pf_thresh) pf_init();
    pf_models++;
    pf_rng ^= pf_rng << 13; pf_rng ^= pf_rng >> 17; pf_rng ^= pf_rng << 5;
    return (pf_rng & 0xFFFFu) < pf_thresh ? pf_now() | 1u : 0;
}
static void pf_model_end(uint64_t t0) { if (t0) { pf_model.ns += (int64_t)(pf_now() - t0) - (int64_t)pf_timer_ns; pf_model.calls++; } }
#define PF_BEGIN() const uint64_t pft0_ = pf_cur ? pf_now() : 0
#define PF_COM_BEGIN(vo) const int pfk_ = (pf_cur && !pf_in_build) ? pf_class_of(vo) : -1; const uint64_t pfc0_ = pfk_ >= 0 ? pf_now() : 0; \
        if (pfc0_) { pf_in_com = 1; pf_class = pfk_; }
#define PF_COM_END(vo) do { if (pfc0_) { pf_in_com = 0; pf_class = -1; pf_add(pfk_, pf_now() - pfc0_); } } while (0)
#define PF_BUILD_BEGIN() PF_BEGIN(); pf_in_build = pf_cur
#define PF_BUILD_END() do { pf_in_build = 0; PF_END(PF_BUILD); } while (0)
#define PF_SET_BEGIN(g) do { if (sa2v_chunkdraw_prof) pf_set_begin(g); } while (0)
#define PF_SET_END() pf_set_end()
#define PF_MODEL_BEGIN() const uint64_t pfm0_ = sa2v_chunkdraw_prof ? pf_model_begin() : 0
#define PF_MODEL_END() pf_model_end(pfm0_)
#define PF_END(k) do { if (pft0_) pf_add(k, pf_now() - pft0_); } while (0)
#define PF_GUEST_BEGIN() const uint64_t pfg0_ = (pf_cur && !pf_in_com) ? pf_now() : 0
#define PF_GUEST_END(va) do { if (pfg0_) pf_guest_add(va, pf_now() - pfg0_); } while (0)
static uint64_t pf_be_calls_total(void) { uint64_t n = 0; for (int k = 0; k < PF_N; k++) n += pf_be[k].calls; return n; }
void sa2v_chunkdraw_prof_reset(void) { pf_reset_req = 1; }
void sa2v_chunkdraw_prof_dump(void (*sink)(const char *)) {
    if (!sa2v_chunkdraw_prof) return;
    char line[400];
    if (!pf_sampled || !pf_frames) {
        snprintf(line, sizeof line, "CHUNKDRAW PROF chunkdraw_prof=%d: no mesh sets sampled (chunkdraw=%d: bit 1, the native GC draw, is needed; %u sets seen)",
                 sa2v_chunkdraw_prof, sa2v_chunkdraw_mode, pf_sets);
        sink(line); return;
    }
    const double nf = (double)pf_frames, scale = (double)pf_sets / (double)pf_sampled, c = (double)pf_timer_ns;
    uint64_t leaf_ns = 0, leaf_calls = 0;
    for (int k = 0; k < PF_N; k++) if (k != PF_OWN) { leaf_ns += pf[k].ns; leaf_calls += pf[k].calls; }
    /* exclusive, timer cost removed: a leaf holds ~1 read, the set total holds 2 per leaf + 1 of its own */
    double ex[PF_N];
    for (int k = 0; k < PF_N; k++) ex[k] = k == PF_OWN ? 0.0 : (double)pf[k].ns - c * (double)pf[k].calls;
    ex[PF_OWN] = (double)pf_set_ns - (double)leaf_ns - c * (double)(leaf_calls + pf_sampled);
    if (ex[PF_OWN] < 0) ex[PF_OWN] = 0;
    double total = 0; for (int k = 0; k < PF_N; k++) total += ex[k];
    const double raw_total = (double)pf_set_ns;
    snprintf(line, sizeof line, "CHUNKDRAW PROF chunkdraw=%d prof 1/%d%s: frames %u (guest frames %u-%u with GC mesh sets), models %.1f/frame, mesh sets %.1f/frame (sampled %u = %.1f %%), timer %.2f us/read (%.1f reads per sampled set, subtracted): raw %.3f ms/frame, corrected %.3f ms/frame = %.2f us/set",
             sa2v_chunkdraw_mode, sa2v_chunkdraw_prof, pf_since_reset ? " since the prof_from reset" : "", pf_frames, pf_frame_first, pf_frame_last,
             pf_models / nf, pf_sets / nf, pf_sampled, 100.0 / scale, c / 1000.0, 2.0 + 2.0 * (double)(leaf_calls + pf_be_calls_total()) / (double)pf_sampled,
             raw_total * scale / nf / 1e6, total * scale / nf / 1e6, pf_sets ? total * scale / (double)pf_sets / 1000.0 : 0.0);
    sink(line);
    snprintf(line, sizeof line, "CHUNKDRAW PROF %-18s %9s %6s %12s %8s", "phase (exclusive)", "ms/frame", "%", "calls/frame", "us/call");
    sink(line);
    for (int k = 0; k < PF_N; k++) {
        const uint32_t calls = k == PF_OWN ? pf_sampled : pf[k].calls;
        if (!calls) continue;
        snprintf(line, sizeof line, "CHUNKDRAW PROF %-18s %9.3f %6.1f %12.1f %8.2f", pf_name[k], ex[k] * scale / nf / 1e6,
                 total > 0 ? 100.0 * ex[k] / total : 0.0, calls * scale / nf, ex[k] / calls / 1000.0);
        sink(line);
    }
    {   /* backend split per class (addendum): the backend's part, timer cost of its own reads removed, vs the rest */
        uint32_t be_calls_all = 0;
        for (int k = 0; k < PF_N; k++) if (pf_be[k].calls) {
            const double be = (double)pf_be[k].ns - c * (double)pf_be[k].calls, fe = ex[k] - be - c * (double)pf_be[k].calls;
            be_calls_all += pf_be[k].calls;
            snprintf(line, sizeof line, "CHUNKDRAW PROF   %-16s split: dispatch+front end %8.3f ms/frame (%5.2f us/call), %s %8.3f ms/frame (%5.2f us/call, %.1f backend calls/frame)",
                     pf_name[k], fe * scale / nf / 1e6, pf[k].calls ? fe / pf[k].calls / 1000.0 : 0.0, pf_be_on ? "backend record" : "backend (none)",
                     be * scale / nf / 1e6, be / pf_be[k].calls / 1000.0, pf_be[k].calls * scale / nf);
            sink(line);
        }
        snprintf(line, sizeof line, "CHUNKDRAW PROF   backend shim %s (draw entry %s, %u shim entries); the state setters (SetTexture, SetSamplerState, SetRenderState, Set*ShaderConstF, SetStream/VtxDecl) are front-end only: the state is shadowed and reaches the backend at the draw",
                 pf_be_on ? "installed" : "NOT installed (no front end)", pf_be_had_draw ? "present" : "NULL", pf_be_hits);
        sink(line);
        snprintf(line, sizeof line, "CHUNKDRAW PROF   COM calls direct %.1f/frame, through the dispatcher %.1f/frame (that route is the runtime's thunk, not guest code: translated code runs only in the guest-callee phase)",
                 (double)(sa2v_chunkdraw_dcom[0] - pf_dcom0[0]) / nf, (double)(sa2v_chunkdraw_dcom[1] - pf_dcom0[1]) / nf);
        sink(line);
        if (sa2v_chunkdraw_mode & 4096) {   /* CDW_FE (round 12): the counts since the start of the run */
            extern uint32_t sa2v_chunkdraw_fe[3];
            snprintf(line, sizeof line, "CHUNKDRAW PROF   bit 4096 direct front-end entries since start: %u calls, %u handle resolutions (id cache misses), %u refused (COM way)",
                     sa2v_chunkdraw_fe[0], sa2v_chunkdraw_fe[1], sa2v_chunkdraw_fe[2]);
            sink(line);
        }
        (void)be_calls_all;
    }
    uint32_t seen = 0;   /* guest callees by target, largest first (the table is left as it is) */
    for (unsigned rank = 0; rank < 12; rank++) {
        unsigned best = 16;
        for (unsigned i = 0; i < 16; i++) if (pf_guest[i].va && !(seen & (1u << i)) && (best == 16 || pf_guest[i].ns > pf_guest[best].ns)) best = i;
        if (best == 16) break;
        seen |= 1u << best;
        const double ns = (double)pf_guest[best].ns - c * (double)pf_guest[best].calls;
        snprintf(line, sizeof line, "CHUNKDRAW PROF   guest %#08x    %9.3f %6.1f %12.1f %8.2f", pf_guest[best].va, ns * scale / nf / 1e6,
                 total > 0 ? 100.0 * ns / total : 0.0, pf_guest[best].calls * scale / nf, ns / pf_guest[best].calls / 1000.0);
        sink(line);
    }
    if (pf_guest_lost) { snprintf(line, sizeof line, "CHUNKDRAW PROF   guest targets beyond the 16-entry table: %u calls", pf_guest_lost); sink(line); }
    /* the sub-phases of own bookkeeping (each timed in 1/PS_N of the sampled sets, exclusive of the leaves inside it) */
    double msf[PS_N], sum_sub = 0;
    const double own_msf = ex[PF_OWN] * scale / nf / 1e6;
    snprintf(line, sizeof line, "CHUNKDRAW PROF own bookkeeping split (each region timed in 1 of %d sampled sets; ms/frame, %% of own, calls/frame, us/call):", PS_N);
    sink(line);
    for (int k = 0; k < PS_N; k++) {
        const double sc = ps[k].sets ? (double)pf_sets / (double)ps[k].sets : 0.0;
        msf[k] = (double)ps[k].ns * sc / nf / 1e6;
        if (k != PS_TEX && k != PS_CB10 && k != PS_BLEND && k != PS_LCA) sum_sub += msf[k];
        if (!ps[k].calls) continue;
        snprintf(line, sizeof line, "CHUNKDRAW PROF   own: %-24s %9.3f %6.1f %12.1f %8.2f", ps_name[k], msf[k], own_msf > 0 ? 100.0 * msf[k] / own_msf : 0.0,
                 ps[k].calls * sc / nf, (double)ps[k].ns / ps[k].calls / 1000.0);
        sink(line);
    }
    {   /* derived: the state-list walk itself, the per-model prologue, and what is left (loop, mode early-outs, pf_set_begin) */
        const double walk = msf[PS_STATELIST] - msf[PS_TEX] - msf[PS_CB10] - msf[PS_BLEND] - msf[PS_LCA];
        const double msc = pf_model.calls ? (double)pf_models / (double)pf_model.calls : 0.0, model = (double)pf_model.ns * msc / nf / 1e6;
        snprintf(line, sizeof line, "CHUNKDRAW PROF   own: %-24s %9.3f %6.1f (42BDB0 minus its handlers' native parts)", " state-list walk only", walk, own_msf > 0 ? 100.0 * walk / own_msf : 0.0);
        sink(line);
        snprintf(line, sizeof line, "CHUNKDRAW PROF   own: %-24s %9.3f %6.1f %12.1f %8.2f", "model prologue 42BE10", model, own_msf > 0 ? 100.0 * model / own_msf : 0.0,
                 pf_models / nf, pf_model.calls ? (double)pf_model.ns / pf_model.calls / 1000.0 : 0.0);
        sink(line);
        snprintf(line, sizeof line, "CHUNKDRAW PROF   own: %-24s %9.3f %6.1f (own - state list - decl - draw replay - prologue; timer-perturbation error lands here)",
                 "loop/mode/remainder", own_msf - sum_sub - model, own_msf > 0 ? 100.0 * (own_msf - sum_sub - model) / own_msf : 0.0);
        sink(line);
    }
}

#else   /* the production build: no timing code, no counters; the run.cfg key only prints the hint */
#define PF_BEGIN() do { } while (0)
#define PF_END(k) do { } while (0)
#define PF_GUEST_BEGIN() do { } while (0)
#define PF_GUEST_END(va) do { } while (0)
#define PS_BEGIN(k) do { } while (0)
#define PS_END() do { } while (0)
#define PF_COM_BEGIN(vo) do { } while (0)
#define PF_COM_END(vo) do { } while (0)
#define PF_BUILD_BEGIN() do { } while (0)
#define PF_BUILD_END() do { } while (0)
#define PF_SET_BEGIN(g) do { } while (0)
#define PF_SET_END() do { } while (0)
#define PF_MODEL_BEGIN() do { } while (0)
#define PF_MODEL_END() do { } while (0)
#if !defined(CDW_CAPTURE)
void sa2v_chunkdraw_prof_reset(void) { }
void sa2v_chunkdraw_prof_dump(void (*sink)(const char *)) {
    if (sa2v_chunkdraw_prof) sink("CHUNKDRAW PROF chunkdraw_prof=N needs a build with -DSA2V_CHUNKDRAW_PROF=ON (poc/sa2v-vita CMake option): the profiler is compiled out of the production build (round 10)");
}
#endif
#endif

static void get_regs(const u8 *s, regs *r) {
    r->eax = rd32(s + N_EAX); r->ecx = rd32(s + N_ECX); r->edx = rd32(s + N_EDX); r->ebx = rd32(s + N_EBX);
    r->ebp = rd32(s + N_EBP); r->esi = rd32(s + N_ESI); r->edi = rd32(s + N_EDI);
}
static void put_regs(u8 *s, const regs *r) {
    wr32(s + N_EAX, r->eax); wr32(s + N_ECX, r->ecx); wr32(s + N_EDX, r->edx); wr32(s + N_EBX, r->ebx);
    wr32(s + N_EBP, r->ebp); wr32(s + N_ESI, r->esi); wr32(s + N_EDI, r->edi);
}
/* `call target` (indirect: through the runtime's dispatcher) with ESP = esp before the call; returns ESP after it */
#if defined(CDW_RESEARCH)
static int cz_evt, cz_model_evt, cdw_census;      /* the merge census (below): a guest call is a state event */
#define CZ_EVT_EARLY() (cz_evt = 1)
static int pkc_on, pkc_in_com;                    /* Phase 2 packet census (SA2V_PKT_CENSUS, below) */
static void pkc_guest(uint32_t va);
#define PKC_GUEST(va) do { if (pkc_on && !pkc_in_com) pkc_guest(va); } while (0)
#else
#define CZ_EVT_EARLY() do { } while (0)
#define PKC_GUEST(va) do { } while (0)
#endif
/* chunkdraw bit CDW_LP (land pre-resolve, 2026-10-28; full description at cdw_lp_try below). Declared here because the
 * guest calls and the device wrapper's cache helpers take part in a recording: while cdw_lp_rec is set, each helper notes
 * its COM call whether its cache lets it through or not (with the cache word and value: the gate), so the log holds every
 * front-end write the handler determines, and the gates replay the cache decisions at use. Zero outside a recording. */
#define CDW_LP 1048576
#if !defined(CDW_CAPTURE)
static int cdw_lp_rec;
static uint32_t cdw_gcalls;          /* guest calls made by the native (icall / dcall): a recording that made one is refused */
static void cdw_lp_log(uint32_t vo, const uint32_t *a, unsigned n);
static uint32_t cdw_lp_gk, cdw_lp_ga, cdw_lp_gv;   /* the device-wrapper cache gate of the next logged call (kind, word, value) */
#define CDW_LP_REC() cdw_lp_rec
#define CDW_LP_GCALL() (cdw_gcalls++)
static void cdw_lp_hit(uint32_t vo, const uint32_t *a, unsigned n, uint32_t gk, uint32_t ga, uint32_t gv);
static void cdw_lp_rshit(const u8 *g, uint32_t dev, uint32_t state, uint32_t value);
static void cdw_lp_note(uint32_t vo, uint32_t a0, uint32_t a1, uint32_t a2, uint32_t gk, uint32_t ga, uint32_t gv);
#define CDW_LP_NOTE(vo, a0, a1, a2, gk, ga, gv) cdw_lp_note(vo, a0, a1, a2, gk, ga, gv)
#define CDW_LP_RSHIT(g, dev, state, value) cdw_lp_rshit(g, dev, state, value)
#else
#define CDW_LP_REC() 0
#define CDW_LP_GCALL() do { } while (0)
#define CDW_LP_NOTE(vo, a0, a1, a2, gk, ga, gv) do { } while (0)
#define CDW_LP_RSHIT(g, dev, state, value) do { } while (0)
#endif
static uint32_t icall(u8 *s, u8 *g, regs *r, uint32_t esp, uint32_t ret, uint32_t target, uint32_t self) {
    CDW_LP_GCALL(); SG_GUEST_BEGIN(); CZ_EVT_EARLY(); PF_GUEST_BEGIN(); PKC_GUEST(target); CDW_CAP_GUEST(); CDW_CAP_GUEST_VA(target);
    wr32(g + esp - 4, ret);
    put_regs(s, r);
    wr32(s + N_ESP, esp - 4);
    __remill_function_call(s, target, g);
    sa2v_cur_fn = self;
    get_regs(s, r);
    SG_GUEST_END(); PF_GUEST_END(target);
    return rd32(s + N_ESP);
}

#define CDW_SKIPTREE 64   /* TEST ONLY, changes the image: the Ninja object trees 0x782420 (Sonic, his shadow-map pass,
                           * enemies) are not drawn: on the Vita, how much of the frame they cost (CPU and GPU) */
/* a cdecl function's plain `ret` (EAX unchanged: 0x782420's callers do not read it) */
static void *cdw_skip_ret(void *state, void *memory) {
    u8 *s = (u8 *)state;
    wr32(s + N_ESP, rd32(s + N_ESP) + 4u);
    return memory;
}
#if !defined(CDW_RESEARCH) && defined(SA2V_HAVE_CDX_782420) && !defined(CDW_CAPTURE)
/* the game build's wrapper of 0x782420 (needs the translated body renamed cdx_782420, as cdx_41c150) */
void *cdx_782420(void *state, uint32_t pc, void *memory);
static int cdw_tree_depth;
void *sub_782420(void *state, uint32_t pc, void *memory) {
    if ((sa2v_chunkdraw_mode & CDW_SKIPTREE) && !cdw_tree_depth) return cdw_skip_ret(state, memory);
    cdw_tree_depth++;
    void *r = cdx_782420(state, pc, memory);
    cdw_tree_depth--;
    return r;
}
#endif

/* ------------------------------------------------------------------------------------------- research (host only) */
#if defined(CDW_RESEARCH)
int sa2v_chunkdraw_stats, sa2v_chunkdraw_skip, sa2v_chunkdraw_memhash;
static uint32_t cdw_fault, cdw_memocheck, cdw_memo_bad, cdw_forceclear, cdw_ndcheck, cdw_nd_checked, cdw_nd_bad;
static uint32_t cdw_misslog;    /* research: SA2V_CHUNKDRAW_MISSLOG=1 one line per guest 0x41C9B0 run (README 21) */
static uint64_t dz_calls, dz_scanned, dz_vec;   /* research: the native 0x41BAD0's declaration-manager scan (calls, records compared, vector length) */
uint32_t sa2v_glue_call_on(void *state, uint32_t fn, unsigned nargs, const uint32_t *args);
static int cdw_cpu_clock;
void *cdx_42d500(void *state, uint32_t pc, void *memory);
void *cdx_42bdb0(void *state, uint32_t pc, void *memory);
void *cdx_41c9b0(void *state, uint32_t pc, void *memory);
void *cdx_4704b0(void *state, uint32_t pc, void *memory);
void *cdx_41c8a0(void *state, uint32_t pc, void *memory);
void *cdx_41be30(void *state, uint32_t pc, void *memory);
static int cdw_inited, cdw_nolight, cdw_noamb;   /* SA2V_CHUNKDRAW_NOLIGHT=1 / NOAMB=1: the round-7 paths (guest 0x41F620 / 0x42BA60 with [0x25F02D8] & 30h, guest 0x41F4E0) for the host A/B */
static void sg_install(void);
#if defined(SA2V_CHUNKDRAW_PROF_BUILD)
static void pf_host_sink(const char *l) { fprintf(stderr, "%s\n", l); }
static void pf_host_exit(void) { sa2v_chunkdraw_prof_dump(pf_host_sink); }   /* what the last window left (host, SA2V_CHUNKDRAW_PROF) */
#endif
static void lm_probe_host(const u8 *g);   /* land_mgr proof probe (below sub_4704b0) */
static void cdw_init(void) {
    cdw_inited = 1;
    if (getenv("SA2V_CHUNKDRAW")) sa2v_chunkdraw_mode = atoi(getenv("SA2V_CHUNKDRAW"));
#if !defined(CDW_CAPTURE)
    { extern int sa2v_land_nat3; if (getenv("SA2V_LAND_NAT3")) sa2v_land_nat3 = atoi(getenv("SA2V_LAND_NAT3")); }
    if (getenv("SA2V_LN3_OBJ")) sa2v_ln3_obj = atoi(getenv("SA2V_LN3_OBJ"));
    { extern int sa2v_land_fold; if (getenv("SA2V_LAND_FOLD")) sa2v_land_fold = atoi(getenv("SA2V_LAND_FOLD")); }   /* land-elim (sa2v_landfold.c) */
    { extern int sa2v_land_side; if (getenv("SA2V_LAND_SIDE")) sa2v_land_side = atoi(getenv("SA2V_LAND_SIDE")); }   /* land-elim: declaration memo */
    { extern int sa2v_land_mgr; if (getenv("SA2V_LAND_MGR")) sa2v_land_mgr = atoi(getenv("SA2V_LAND_MGR")); }   /* land_mgr: LandManager zero-set model chain skip (sa2v_landfold.c) */
    { extern void (*sa2v_lm_probe)(const u8 *); if (getenv("SA2V_LM_PROBE") && atoi(getenv("SA2V_LM_PROBE"))) sa2v_lm_probe = lm_probe_host; }   /* land_mgr proof probe */
#endif
    if (getenv("SA2V_CHUNKDRAW_STATS")) sa2v_chunkdraw_stats = atoi(getenv("SA2V_CHUNKDRAW_STATS"));
    if (getenv("SA2V_CHUNKDRAW_SKIP")) sa2v_chunkdraw_skip = atoi(getenv("SA2V_CHUNKDRAW_SKIP"));
    if (getenv("SA2V_CHUNKDRAW_MEMHASH")) sa2v_chunkdraw_memhash = atoi(getenv("SA2V_CHUNKDRAW_MEMHASH"));
    cdw_cpu_clock = getenv("SA2V_CHUNKDRAW_CLOCK") && !strcmp(getenv("SA2V_CHUNKDRAW_CLOCK"), "cpu");
    if (getenv("SA2V_CHUNKDRAW_FAULT")) cdw_fault = (uint32_t)atoi(getenv("SA2V_CHUNKDRAW_FAULT"));
    if (getenv("SA2V_CHUNKDRAW_FORCECLEAR")) cdw_forceclear = (uint32_t)atoi(getenv("SA2V_CHUNKDRAW_FORCECLEAR"));
    if (getenv("SA2V_CHUNKDRAW_MEMOCHECK")) cdw_memocheck = (uint32_t)atoi(getenv("SA2V_CHUNKDRAW_MEMOCHECK"));
    if (getenv("SA2V_CHUNKDRAW_NDCHECK")) cdw_ndcheck = (uint32_t)atoi(getenv("SA2V_CHUNKDRAW_NDCHECK"));
    if (getenv("SA2V_CHUNKDRAW_MISSLOG")) cdw_misslog = (uint32_t)atoi(getenv("SA2V_CHUNKDRAW_MISSLOG"));
    if (getenv("SA2V_CHUNKDRAW_STAGES")) { cdw_stages = atoi(getenv("SA2V_CHUNKDRAW_STAGES")); if (cdw_stages) sg_install(); }
    { void poc_install_fwd(void); if (getenv("SA2V_FE_POC") && atoi(getenv("SA2V_FE_POC"))) poc_install_fwd(); }   /* fe-hotpath PoC (sa2v_fe_poc.inc) */
    { void ln2_install_fwd(void); if (getenv("SA2V_LN2") && atoi(getenv("SA2V_LN2"))) ln2_install_fwd(); }   /* land-native2 (sa2v_ln2.inc) */
    if (getenv("SA2V_CHUNKDRAW_MERGE_CENSUS")) cdw_census = atoi(getenv("SA2V_CHUNKDRAW_MERGE_CENSUS"));
    if (getenv("SA2V_PKT_CENSUS")) pkc_on = atoi(getenv("SA2V_PKT_CENSUS"));
    { extern int sa2v_pkt_check; extern uint32_t sa2v_pkt_arena_kb;   /* Phase 2 packets (sa2v_packet.c) */
      if (getenv("SA2V_PKT_CHECK")) sa2v_pkt_check = atoi(getenv("SA2V_PKT_CHECK"));
      if (getenv("SA2V_PKT_ARENA_KB")) sa2v_pkt_arena_kb = (uint32_t)atoi(getenv("SA2V_PKT_ARENA_KB")); }
    if (getenv("SA2V_CHUNKDRAW_NOLIGHT")) cdw_nolight = atoi(getenv("SA2V_CHUNKDRAW_NOLIGHT"));
    if (getenv("SA2V_CHUNKDRAW_NOAMB")) cdw_noamb = atoi(getenv("SA2V_CHUNKDRAW_NOAMB"));
#if defined(SA2V_CHUNKDRAW_PROF_BUILD)
    if (getenv("SA2V_CHUNKDRAW_PROF")) { sa2v_chunkdraw_prof = atoi(getenv("SA2V_CHUNKDRAW_PROF")); if (sa2v_chunkdraw_prof) atexit(pf_host_exit); }   /* = run.cfg chunkdraw_prof=N */
#else
    if (getenv("SA2V_CHUNKDRAW_PROF")) fprintf(stderr, "CHUNKDRAW SA2V_CHUNKDRAW_PROF ignored: harness built with CDW_NOPROF=1 (profiler compiled out)\n");
#endif
    if (sa2v_chunkdraw_mode || sa2v_chunkdraw_stats || sa2v_chunkdraw_skip)
        fprintf(stderr, "CHUNKDRAW mode %d stats %d skip %d prof %d\n", sa2v_chunkdraw_mode, sa2v_chunkdraw_stats, sa2v_chunkdraw_skip, sa2v_chunkdraw_prof);
}
#define CDW_INIT() do { if (!cdw_inited) cdw_init(); } while (0)

enum { T_DISPLAY, T_GCMODEL, T_STATELIST, T_DLDRAW, T_LOOKUP, T_REPLAY, T_CHUNK, T_H0, T_NHIT = T_H0 + 11, T_NMISS,
       T_NDECL, T_NMODE, T_NLOOKUP, T_NJTREE, T_N };
static const char *const t_name[T_N] = {"display 4704B0", "gc-model 42BED0", "state-list 42BDB0", "dl-draw 41C9B0",
    "dl-lookup 41C8A0", "dl-replay 41BE30", "chunk 42D500", "h0 vtxfmt", "h1 idxattr", "h2 lighting", "h3 -", "h4 blend",
    "h5 ambient", "h6 c6", "h7 c7", "h8 texture", "h9 cb9", "h10 cb10", "native hit", "native miss->guest",
    "native decl 41BAD0", "native mode 42C030..", "native lookup", "ninja tree 782420"};
static uint64_t t_ns[T_N], t_calls[T_N], t_meshsets;
static uint32_t t_frame0, t_depth[T_N];
extern uint32_t sa2v_chunkdraw_counts[10];
/* the thread's CPU time (SA2V_CHUNKDRAW_CLOCK=cpu: robust to other load on the Mac) or wall time */
static inline uint64_t now_ns(void) { return clock_gettime_nsec_np(cdw_cpu_clock ? CLOCK_THREAD_CPUTIME_ID : CLOCK_UPTIME_RAW); }

/* ---- stage costs of the COM calls the native issues (SA2V_CHUNKDRAW_STAGES=1; =2 also puts the GXM submission thread,
 * with a null inner backend, between the front end and the recorder's observer, so the record's producer cost is
 * measured as the Vita's main thread pays it). Per method: total = dispatch (com() + com_direct's checks, or the whole
 * __remill_function_call route when not direct) + front-end method + backend call (the record) + the host recorder's
 * `after` hook (host only: the Vita has no observer). Timer reads cost ~sg_timer_cyc each (2-8 per call, not subtracted). */
#include "sa2v_gfx_thread.h"
extern sa2v_rt *g_rtp;                         /* the host harness (tools/profile/prof_glue.c) does not set current */
enum { SG_VSF, SG_PSF, SG_STREAM, SG_DECL, SG_DRAW, SG_TEX, SG_SS, SG_OTHER, SG_N };
static const char *const sg_name[SG_N] = {"SetVSConstF", "SetPSConstF", "SetStreamSrc", "SetVtxDecl", "DrawPrimitive", "SetTexture", "SetSamplerSt", "other"};
static struct { uint64_t calls, total, method, be, after, direct; } sg[SG_N];
static int sg_cur = SG_OTHER;
static uint64_t sg_cyc0, sg_ns0, sg_timer_cyc, sg_calls0, sg_sets0, sg_red0, sg_draws0;
static sa2v_gfx_backend sg_rec, sg_inner; static sa2v_gfx_thread *sg_thread;
static void sg_draw(void *c, const sa2v_gfx_state *st, const sa2v_gfx_draw *d) { (void)c; const uint64_t t0 = cyc(); if (sg_inner.draw) sg_inner.draw(sg_inner.ctx, st, d); sg[sg_cur].be += cyc() - t0; }
static void sg_draw_packet(void *c, const sa2v_gfx_state *st, const sa2v_pkt_record *r, const void *dl, uint32_t db) { (void)c; const uint64_t t0 = cyc(); if (sg_inner.draw_packet) sg_inner.draw_packet(sg_inner.ctx, st, r, dl, db); sg[sg_cur].be += cyc() - t0; }
static void sg_draw_up(void *c, const sa2v_gfx_state *st, const sa2v_gfx_draw *d, const void *v, uint32_t vb, const void *ix, uint32_t ib) { (void)c; const uint64_t t0 = cyc(); if (sg_inner.draw_up) sg_inner.draw_up(sg_inner.ctx, st, d, v, vb, ix, ib); sg[sg_cur].be += cyc() - t0; }
static void sg_draw_up_fill(void *c, const sa2v_gfx_state *st, const sa2v_gfx_draw *d, uint32_t vb, const void *ix, uint32_t ib, const sa2v_gfx_fill *f) {
    (void)c; const uint64_t t0 = cyc(); sg_inner.draw_up_fill(sg_inner.ctx, st, d, vb, ix, ib, f); sg[sg_cur].be += cyc() - t0; }
static void sg_clear(void *c, const sa2v_gfx_state *st, const sa2v_gfx_clear *k) { (void)c; if (sg_inner.clear) sg_inner.clear(sg_inner.ctx, st, k); }
static void sg_present(void *c, const sa2v_gfx_state *st) { (void)c; if (sg_inner.present) sg_inner.present(sg_inner.ctx, st); }
static void sg_begin(void *c) { (void)c; if (sg_inner.begin_scene) sg_inner.begin_scene(sg_inner.ctx); }
static void sg_end(void *c) { (void)c; if (sg_inner.end_scene) sg_inner.end_scene(sg_inner.ctx); }
static void sg_dev_create(void *c, const sa2v_gfx_device_desc *d) { (void)c; if (sg_inner.device_create) sg_inner.device_create(sg_inner.ctx, d); }
static void sg_dev_reset(void *c, const sa2v_gfx_device_desc *d) { (void)c; if (sg_inner.device_reset) sg_inner.device_reset(sg_inner.ctx, d); }
static void sg_dev_destroy(void *c) { (void)c; if (sg_inner.device_destroy) sg_inner.device_destroy(sg_inner.ctx); }
static void sg_res_create(void *c, const sa2v_gfx_resource *r) { (void)c; if (sg_inner.resource_create) sg_inner.resource_create(sg_inner.ctx, r); }
static void sg_res_update(void *c, const sa2v_gfx_resource *r, const sa2v_gfx_update *u) { (void)c; if (sg_inner.resource_update) sg_inner.resource_update(sg_inner.ctx, r, u); }
static void sg_res_destroy(void *c, const sa2v_gfx_resource *r) { (void)c; if (sg_inner.resource_destroy) sg_inner.resource_destroy(sg_inner.ctx, r); }
static void sg_on_call(void *c, const sa2v_gfx_call *k) { (void)c; if (sg_rec.on_call) sg_rec.on_call(sg_rec.ctx, k); }
static void sg_on_d3dx(void *c, const sa2v_gfx_d3dx *k) { (void)c; if (sg_rec.on_d3dx) sg_rec.on_d3dx(sg_rec.ctx, k); }
static void sg_install(void) {
    sa2v_d3d9 *d = g_rtp ? sa2v_d3d9_of(g_rtp) : NULL;
    if (!d) { fprintf(stderr, "CHUNKDRAW stages: no D3D9 front end\n"); cdw_stages = 0; return; }
    sg_rec = d->be;
    if (cdw_stages >= 2) {
        sa2v_gfx_backend nul = sa2v_gfx_null_backend; sa2v_gfx_thread_cfg cfg; sa2v_gfx_thread_cfg_default(&cfg); cfg.core = -1;
        sg_inner = sa2v_gfx_thread_backend(&nul, &cfg, &sg_thread);
        fprintf(stderr, "CHUNKDRAW stages: GXM submission thread %s\n", sg_thread ? "on (null inner backend)" : "FAILED (direct null backend)");
    } else sg_inner = sg_rec;
    sa2v_gfx_backend sh = sg_inner; sh.ctx = NULL;
    sh.device_create = sg_dev_create; sh.device_reset = sg_dev_reset; sh.device_destroy = sg_dev_destroy;
    sh.begin_scene = sg_begin; sh.end_scene = sg_end; sh.clear = sg_clear; sh.draw = sg_draw; sh.draw_up = sg_draw_up; sh.present = sg_present;
    sh.draw_packet = sg_inner.draw_packet ? sg_draw_packet : NULL;   /* ctx is NULL here: forward with the inner ctx (never the copied entry) */
    sh.resource_create = sg_res_create; sh.resource_update = sg_res_update; sh.resource_destroy = sg_res_destroy;
    sh.on_call = sg_on_call; sh.on_d3dx = sg_on_d3dx; sh.resource_update_borrowed = NULL; sh.upload_wait = NULL;
    sh.draw_up_fill = sg_inner.draw_up_fill ? sg_draw_up_fill : NULL;   /* (forwarded with the inner ctx, as draw_packet) */
    sa2v_d3d9_set_backend(d, &sh);
    { uint64_t t0 = cyc(); for (int i = 0; i < 1000; i++) (void)cyc(); sg_timer_cyc = (cyc() - t0) / 1001u; }
    sg_cyc0 = cyc(); sg_ns0 = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
    sg_calls0 = ((sa2v_com *)g_rtp->com)->calls; sg_sets0 = d->stats.sets; sg_red0 = d->stats.sets_redundant; sg_draws0 = d->stats.draws;
}
static void cdw_stages_report(double nf) {
    if (!cdw_stages || !g_rtp) return;
    sa2v_d3d9 *d = sa2v_d3d9_of(g_rtp); sa2v_com *c = (sa2v_com *)g_rtp->com;
    const double cpn = (double)(cyc() - sg_cyc0) / (double)(clock_gettime_nsec_np(CLOCK_UPTIME_RAW) - sg_ns0);   /* cycles per ns */
    uint64_t natv = 0, nat_cyc = 0;
    for (int k = 0; k < SG_N; k++) { natv += sg[k].calls; nat_cyc += sg[k].total; }
    fprintf(stderr, "CHUNKDRAW STAGES (%.0f frames, timer %.0f ns/read): COM calls/frame all %.0f, by the native %.0f (%.3f ms/frame); front-end "
            "register sets/frame %.0f (%.0f unchanged), draws %.0f | guest callees of the native %.1f/frame %.3f ms (%.0f ns each)%s\n",
            nf, sg_timer_cyc / cpn, (c->calls - sg_calls0) / nf, natv / nf, nat_cyc / cpn / 1e6 / nf,
            (d->stats.sets - sg_sets0) / nf, (d->stats.sets_redundant - sg_red0) / nf, (d->stats.draws - sg_draws0) / nf,
            sg_guest_calls / nf, sg_guest_cyc / cpn / 1e6 / nf, sg_guest_calls ? (double)sg_guest_cyc / sg_guest_calls / cpn : 0.0,
            sg_thread ? " [backend = GXM thread, null inner]" : "");
    for (int k = 0; k < SG_N; k++) {
        if (!sg[k].calls) continue;
        const double n = (double)sg[k].calls;
        fprintf(stderr, "CHUNKDRAW STAGE %-14s %7.1f/frame %6.3f ms/frame: per call %5.0f ns = dispatch %5.0f + front end %5.0f + backend %5.0f + recorder hook %5.0f (direct %.0f %%)\n",
                sg_name[k], n / nf, sg[k].total / cpn / 1e6 / nf, sg[k].total / n / cpn, (sg[k].total - sg[k].method - sg[k].after) / n / cpn,
                (sg[k].method - sg[k].be) / n / cpn, sg[k].be / n / cpn, sg[k].after / n / cpn, 100.0 * sg[k].direct / n);
    }
    if (sg_thread) { char line[400]; sa2v_gfx_thread_stats_line(sg_thread, line, sizeof line); fprintf(stderr, "CHUNKDRAW STAGE %s\n", line); }
    memset(sg, 0, sizeof sg); sg_guest_calls = sg_guest_cyc = 0;
    sg_cyc0 = cyc(); sg_ns0 = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
    sg_calls0 = c->calls; sg_sets0 = d->stats.sets; sg_red0 = d->stats.sets_redundant; sg_draws0 = d->stats.draws;
}
#include "sa2v_fe_poc.inc"   /* fe-hotpath 2026-10-28: go/no-go PoC of pre-resolved static land draws (host research only) */
void poc_install_fwd(void) { poc_install(); }
#include "sa2v_ln2.inc"      /* land-native2 2026-10-29: land converter + stock-path comparison (host research only, env SA2V_LN2) */
void ln2_install_fwd(void) { ln2_install(); }
void ln2_set_fwd(uint32_t ms, uint32_t pass) { ln2_set(ms, pass); }
void ln2_model_fwd(uint32_t model) { ln2_model(model); }
/* ---- SA2V_CHUNKDRAW_MERGE_CENSUS=1 (host research, 2026-10-27): how many of the native's cached draws could be one
 * draw. Per draw of the cache-hit path: the key (D3D primitive, stride, declaration); "in-node" = the element before it
 * in the same display-list node has the same key (no state call can come between: the state list ran before the
 * node); "cross-node" = the first element of a node whose key equals the previous node's last draw with no state call
 * (anything but SetStreamSource / SetVertexDeclaration / DrawPrimitive) and no guest call between them, same model;
 * "cross-model" = the same across a model boundary. Per method: the front end's (sets, sets_redundant) deltas around
 * the call = calls whose every register was already the front end's value (dropped there, dispatch still paid). */
static struct {
    uint64_t draws, in_node, cross_node, cross_model, in_node_other_prim, verts, join_verts, nodes, hist[17], prim[8], models;
    uint64_t calls[SG_N], redundant[SG_N], node_bytes, node_merged_bytes, multi_nodes, distinct, distinct2;
    uint32_t a1_seen[4];
} cz;
static int cz_elem_idx;
extern uint32_t sa2v_chunkdraw_merge[6], sa2v_chunkdraw_cskip, sa2v_chunkdraw_nd[2];
static uint32_t cz_key[4], cz_node_hits[8192];     /* node addresses seen (first sight: the node's bytes are counted once) */
static uint64_t cz_sets0, cz_red0;
static void cz_com_begin(void) {
    if (!cdw_census || !g_rtp) return;
    sa2v_d3d9 *d = sa2v_d3d9_of(g_rtp); cz_sets0 = d->stats.sets; cz_red0 = d->stats.sets_redundant;
}
static void cz_com_end(uint32_t vo) {
    if (!cdw_census || !g_rtp) return;
    sa2v_d3d9 *d = sa2v_d3d9_of(g_rtp);
    const uint64_t ds = d->stats.sets - cz_sets0, dr = d->stats.sets_redundant - cz_red0;
    const int k = vo == 0x178u ? SG_VSF : vo == 0x1B4u ? SG_PSF : vo == 0x190u ? SG_STREAM : vo == 0x15Cu ? SG_DECL
                : vo == 0x144u ? SG_DRAW : vo == 0x104u ? SG_TEX : vo == 0x114u ? SG_SS : SG_OTHER;
    cz.calls[k]++; if (ds && ds == dr) cz.redundant[k]++;
    if (vo != 0x190u && vo != 0x15Cu && vo != 0x144u) cz_evt = 1;
}
static void cz_draw(const u8 *g, uint32_t a1, uint32_t fmt, uint32_t prim, uint32_t stride, uint32_t nverts) {
    if (!cdw_census) return;
    const uint32_t key[4] = {prim, stride, a1 ? rd32(g + a1 + 0x1Cu) : 0u, a1};
    const int same = !memcmp(key, cz_key, sizeof key), joinable = prim == 4u || prim == 5u;
    cz.draws++; cz.verts += nverts; if (fmt < 8) cz.prim[fmt]++;
    for (int i = 0; i < 4; i++) { if (cz.a1_seen[i] == a1) break; if (!cz.a1_seen[i]) { cz.a1_seen[i] = a1; break; } }
    if (cz_elem_idx > 0) { if (same && joinable) { cz.in_node++; cz.join_verts += prim == 5u ? 3u : 0u; } else cz.in_node_other_prim++; }
    else if (!cz_evt && same && joinable) { if (cz_model_evt) cz.cross_model++; else cz.cross_node++; }
    cz_evt = 0; cz_model_evt = 0; cz_elem_idx++; memcpy(cz_key, key, sizeof key);
}
static void cz_node(const u8 *g, uint32_t lb, uint32_t lh) {
    if (!cdw_census) return;
    uint32_t n = 0, bytes = 0, mbytes = 0, pk[2] = {0, 0}, runs = 0, runlen = 0;
    for (uint32_t e = rd32(g + lh); e != lh; e = rd32(g + e)) {
        const uint32_t vb = rd32(g + e + 8u + 0x18u), fmt = rd32(g + vb + 0x4Cu), st = rd32(g + vb + 0x54u), nv = rd32(g + vb + 0x50u);
        const uint32_t k[2] = {fmt, st};
        bytes += st * nv;
        if (n && !memcmp(k, pk, sizeof k) && (fmt == 3u || fmt == 4u)) { runlen++; mbytes += st * (nv + 3u); }
        else { if (runlen > 1) runs++; runlen = 1; mbytes += st * nv; }
        memcpy(pk, k, sizeof k); n++;
    }
    if (runlen > 1) runs++;
    cz.nodes++; cz.hist[n > 16 ? 16 : n]++;
    cz_elem_idx = 0;
    const uint32_t i0 = (lb * 2654435761u) >> 19; uint32_t i = i0;      /* 13 bits */
    for (unsigned t = 0; t < 8192; t++, i = (i + 1u) & 8191u) {
        if (cz_node_hits[i] == lb) return;
        if (!cz_node_hits[i]) { cz_node_hits[i] = lb; cz.node_bytes += bytes; cz.distinct++; cz.distinct2 += n == 2; if (runs) { cz.node_merged_bytes += mbytes; cz.multi_nodes++; } return; }
    }
}
static void cz_report(double nf) {
    if (!cdw_census) return;
    fprintf(stderr, "CHUNKDRAW MERGE CENSUS (%.0f frames; cache-hit draws of the native): draws/frame %.1f (%.1f vertices each), models %.1f, "
            "nodes %.1f | mergeable with the previous draw: in-node %.1f (+%.1f degenerate vertices), cross-node same model %.1f, "
            "cross-model %.1f, in-node other prim/stride %.1f | prim fmt hist 0..7:", nf, cz.draws / nf, cz.draws ? (double)cz.verts / cz.draws : 0.0,
            cz.models / nf, cz.nodes / nf, cz.in_node / nf, cz.join_verts / nf, cz.cross_node / nf, cz.cross_model / nf, cz.in_node_other_prim / nf);
    for (int i = 0; i < 8; i++) fprintf(stderr, " %.1f", cz.prim[i] / nf);
    fprintf(stderr, " | elements per node hist 1..16+:");
    for (int i = 1; i < 17; i++) fprintf(stderr, " %.1f", cz.hist[i] / nf);
    fprintf(stderr, " | a1 seen %08x %08x %08x %08x | distinct nodes so far %llu (two elements %llu): VB bytes %llu, nodes with a same-prim run %llu, their merged bytes %llu | merge table: hits %u built %u refused %u full %u\n",
            cz.a1_seen[0], cz.a1_seen[1], cz.a1_seen[2], cz.a1_seen[3], (unsigned long long)cz.distinct, (unsigned long long)cz.distinct2,
            (unsigned long long)cz.node_bytes, (unsigned long long)cz.multi_nodes, (unsigned long long)cz.node_merged_bytes,
            sa2v_chunkdraw_merge[0], sa2v_chunkdraw_merge[1], sa2v_chunkdraw_merge[2], sa2v_chunkdraw_merge[3]);
    fprintf(stderr, "CHUNKDRAW MERGE CENSUS front-end redundancy of the native's calls (calls/frame, of which every register unchanged):");
    for (int k = 0; k < SG_N; k++) if (cz.calls[k]) fprintf(stderr, " %s %.1f/%.1f", sg_name[k], cz.calls[k] / nf, cz.redundant[k] / nf);
    fprintf(stderr, "\n");
    memset(&cz.draws, 0, (size_t)((char *)&cz.node_bytes - (char *)&cz.draws));
}
/* ---- Phase 2 Stage 2a packet census (helper H-A, 2026-10-28; host research only; work/phase2/ha/CENSUS.md).
 * env SA2V_PKT_CENSUS=1 (report: one CHUNKDRAW PKC block per 300-frame window, needs SA2V_CHUNKDRAW_STATS=1); =2 also
 * counts the dwords each mesh set changes in the render-state ranges and the stack window (write-log sizing). Per mesh
 * set (key: mesh-set address, pass, occurrence in the display pass) it records the state-list entries, the diff each
 * entry saw and whether its handler ran natively or through the guest, every COM call the native issued (method and
 * arguments; constant uploads as (kind, register, count) with a hash of their bytes and the state whose handler issued
 * them), every guest callee and the cache miss / declaration rebuild. The record is compared with the same key's record
 * of the previous display pass: identical (a packet would hit with every lane static), identical but for constant bytes
 * (which handler's lanes moved: FRAME / DRAW lanes), or different (which part: entries, diffs, calls, guest calls). */
#define PKC_MAXC 64
#define PKC_N 16384u
typedef struct { uint64_t s_ent, s_diff, s_call, s_guest, dsig; uint32_t key, occ, dpass; uint16_t nc; uint32_t chash[PKC_MAXC]; uint8_t csrc[PKC_MAXC]; } pkc_rec;
static pkc_rec pkc_tab[PKC_N], pkc_cur;
static struct { uint32_t ms, dpass, n; } pkc_occ[8192];
static uint32_t pkc_dpass, pkc_src = 31, pkc_active, pkc_ncalls, pkc_nconst, pkc_nss, pkc_nrs, pkc_nh, pkc_nent, pkc_guests, pkc_fb;
static uint32_t pkc_flag_miss, pkc_flag_decl;
static struct {
    uint64_t sets, same_all, same_struct, diff_struct, no_prev, d_ent, d_diff, d_call, d_guest, sets_guest, sets_miss, sets_decl;
    uint64_t ent, hrun_nat[16], hrun_guest[16], calls_vo[128], const_by_src[32], constreg_by_src[32], changed_by_src[32];
    uint64_t hist_calls[33], hist_const[33], hist_hrun[17], distinct;
    uint32_t max_ent, max_calls, max_const, max_ss, max_rs, max_hrun;
    uint64_t wr_sum[8], wr_max[8], wr_stack_lo;
    uint32_t guest_va[32]; uint64_t guest_n[32];
} pkc;
static uint32_t pkc_rs_seen[8], pkc_ss_seen[16 * 16 / 32 + 1], pkc_tex_seen;   /* unions over the window */
static uint64_t pkc_regs_vs[4], pkc_regs_ps[4];                                  /* constant registers written (bit per register, 0..255) */
static inline uint64_t pkc_mix(uint64_t h, uint64_t v) { h ^= v + 0x9E3779B97F4A7C15ull + (h << 6) + (h >> 2); return h * 0xFF51AFD7ED558CCDull; }
static uint8_t *pkc_snap; static uint32_t pkc_snap_lo[8], pkc_snap_n[8];
static void pkc_guest(uint32_t va) {
    if (!pkc_active) return;
    pkc_cur.s_guest = pkc_mix(pkc_cur.s_guest, va); pkc_guests++;
    for (int i = 0; i < 32; i++) { if (pkc.guest_va[i] == va) { pkc.guest_n[i]++; return; } if (!pkc.guest_va[i]) { pkc.guest_va[i] = va; pkc.guest_n[i] = 1; return; } }
}
static void pkc_set_begin(const u8 *g, uint32_t ms, int pass, uint32_t fb) {
    uint32_t i = ((ms >> 4) * 2654435761u) >> 19, occ = 0;
    for (unsigned t = 0; t < 8192; t++, i = (i + 1u) & 8191u) {
        if (pkc_occ[i].ms == ms || !pkc_occ[i].ms) {
            if (pkc_occ[i].ms != ms || pkc_occ[i].dpass != pkc_dpass) { pkc_occ[i].ms = ms; pkc_occ[i].dpass = pkc_dpass; pkc_occ[i].n = 0; }
            occ = pkc_occ[i].n++; break;
        }
    }
    memset(&pkc_cur, 0, sizeof pkc_cur);
    pkc_cur.key = ms | (uint32_t)pass; pkc_cur.occ = occ; pkc_cur.dpass = pkc_dpass;
    pkc_ncalls = pkc_nconst = pkc_nss = pkc_nrs = pkc_nh = pkc_nent = pkc_guests = 0; pkc_flag_miss = pkc_flag_decl = 0;
    pkc_active = 1; pkc_src = 31; pkc_fb = fb;
    if (pkc_on >= 2) {
        const uint32_t dev = rd32(g + 0x01A557C0u), rs = rd32(g + 0x01A557BCu);
        const uint32_t lo[8] = {0x01934600u, 0x0174F500u, 0x01A55700u, 0x01AF1900u, dev, rs, fb - 0x1000u, 0x01933EF0u};
        const uint32_t n[8] = {0x300u, 0x400u, 0x200u, 0x180u, 0x400u, 0x700u, 0x1040u, 0x50u};
        if (!pkc_snap) pkc_snap = malloc(0x4000u);
        uint32_t off = 0;
        for (int k = 0; k < 8; k++) { pkc_snap_lo[k] = lo[k]; pkc_snap_n[k] = n[k]; memcpy(pkc_snap + off, g + lo[k], n[k]); off += n[k]; }
    }
}
static void pkc_entry(uint32_t st, uint32_t v, uint32_t diff) {
    if (!pkc_active) return;
    pkc_cur.s_ent = pkc_mix(pkc_mix(pkc_cur.s_ent, st), v); pkc_cur.s_diff = pkc_mix(pkc_cur.s_diff, diff); pkc_nent++;
}
static void pkc_hdone(uint32_t st, int how) {   /* how: 1 native, 0 guest */
    if (!pkc_active) return;
    pkc_cur.s_diff = pkc_mix(pkc_cur.s_diff, 0x100u + (uint32_t)how);
    if (how) pkc.hrun_nat[st & 15]++; else pkc.hrun_guest[st & 15]++;
    pkc_nh++;
}
static void pkc_com(const u8 *g, uint32_t vo, const uint32_t *a, unsigned n) {
    if (!pkc_active) return;
    pkc_ncalls++; pkc.calls_vo[(vo >> 2) & 127u]++;
    pkc_cur.s_call = pkc_mix(pkc_cur.s_call, vo);
    if ((vo == 0x178u || vo == 0x1B4u) && n == 3) {   /* Set{Vertex,Pixel}ShaderConstantF(reg, data, count) */
        pkc_cur.s_call = pkc_mix(pkc_mix(pkc_cur.s_call, a[0]), a[2] | (pkc_src << 16));
        uint64_t h = 0; for (uint32_t i = 0; i < 4u * a[2] && i < 1024u; i++) h = pkc_mix(h, rd32(g + a[1] + 4u * i));
        if (pkc_cur.nc < PKC_MAXC) { pkc_cur.chash[pkc_cur.nc] = (uint32_t)(h ^ (h >> 32)); pkc_cur.csrc[pkc_cur.nc] = (uint8_t)pkc_src; pkc_cur.nc++; }
        pkc_cur.dsig = pkc_mix(pkc_cur.dsig, h);
        pkc_nconst++; pkc.const_by_src[pkc_src & 31]++; pkc.constreg_by_src[pkc_src & 31] += a[2];
        uint64_t *bits = vo == 0x178u ? pkc_regs_vs : pkc_regs_ps;
        for (uint32_t r = a[0]; r < a[0] + a[2] && r < 256u; r++) bits[r >> 6] |= 1ull << (r & 63);
        return;
    }
    for (unsigned i = 0; i < n; i++) pkc_cur.s_call = pkc_mix(pkc_cur.s_call, a[i]);
    if (vo == 0x114u && n == 3) { pkc_nss++; const uint32_t k = (a[0] & 15u) * 16u + (a[1] & 15u); pkc_ss_seen[k >> 5] |= 1u << (k & 31); }
    if (vo == 0xE4u && n == 2) { pkc_nrs++; pkc_rs_seen[(a[0] >> 5) & 7u] |= 1u << (a[0] & 31u); }
    if (vo == 0x104u && n == 2) pkc_tex_seen |= 1u << (a[0] < 16u ? a[0] : a[0] >= 0x101u && a[0] < 0x105u ? 16u + a[0] - 0x101u : 31u);
}
static void pkc_set_end(const u8 *g) {
    if (!pkc_active) return;
    pkc_active = 0;
    pkc.sets++; pkc.ent += pkc_nent;
    if (pkc_guests) pkc.sets_guest++;
    if (pkc_flag_miss) pkc.sets_miss++;
    if (pkc_flag_decl) pkc.sets_decl++;
    pkc_cur.s_guest = pkc_mix(pkc_cur.s_guest, pkc_flag_miss * 2u + pkc_flag_decl);
    if (pkc_nent > pkc.max_ent) pkc.max_ent = pkc_nent;
    if (pkc_ncalls > pkc.max_calls) pkc.max_calls = pkc_ncalls;
    if (pkc_nconst > pkc.max_const) pkc.max_const = pkc_nconst;
    if (pkc_nss > pkc.max_ss) pkc.max_ss = pkc_nss;
    if (pkc_nrs > pkc.max_rs) pkc.max_rs = pkc_nrs;
    if (pkc_nh > pkc.max_hrun) pkc.max_hrun = pkc_nh;
    pkc.hist_calls[pkc_ncalls > 32 ? 32 : pkc_ncalls]++; pkc.hist_const[pkc_nconst > 32 ? 32 : pkc_nconst]++; pkc.hist_hrun[pkc_nh > 16 ? 16 : pkc_nh]++;
    if (pkc_on >= 2 && pkc_snap) {
        uint32_t off = 0;
        for (int k = 0; k < 8; k++) {
            uint32_t ch = 0;
            for (uint32_t a = 0; a < pkc_snap_n[k]; a += 4) {
                uint32_t o; memcpy(&o, pkc_snap + off + a, 4);
                if (o != rd32(g + pkc_snap_lo[k] + a)) { ch++; if (k == 6) { const uint32_t below = pkc_fb - (pkc_snap_lo[k] + a); if ((int32_t)below > 0 && below > pkc.wr_stack_lo) pkc.wr_stack_lo = below; } }
            }
            pkc.wr_sum[k] += ch; if (ch > pkc.wr_max[k]) pkc.wr_max[k] = ch;
            off += pkc_snap_n[k];
        }
    }
    const uint32_t h = (uint32_t)(pkc_mix(pkc_cur.key, pkc_cur.occ) >> 18) & (PKC_N - 1u);
    uint32_t i = h; pkc_rec *e = NULL;
    for (unsigned t = 0; t < PKC_N; t++, i = (i + 1u) & (PKC_N - 1u)) {
        if (!pkc_tab[i].key || (pkc_tab[i].key == pkc_cur.key && pkc_tab[i].occ == pkc_cur.occ)) { e = &pkc_tab[i]; break; }
    }
    if (!e) return;
    if (!e->key) { pkc.distinct++; pkc.no_prev++; }
    else if (e->dpass + 1u != pkc_cur.dpass) pkc.no_prev++;
    else if (e->s_ent != pkc_cur.s_ent || e->s_diff != pkc_cur.s_diff || e->s_call != pkc_cur.s_call || e->s_guest != pkc_cur.s_guest) {
        pkc.diff_struct++;
        if (e->s_ent != pkc_cur.s_ent) pkc.d_ent++; else if (e->s_diff != pkc_cur.s_diff) pkc.d_diff++;
        else if (e->s_call != pkc_cur.s_call) pkc.d_call++; else pkc.d_guest++;
    } else if (e->dsig != pkc_cur.dsig) {
        pkc.same_struct++;
        for (unsigned k = 0; k < pkc_cur.nc && k < e->nc; k++) if (e->chash[k] != pkc_cur.chash[k]) pkc.changed_by_src[pkc_cur.csrc[k] & 31]++;
    } else pkc.same_all++;
    *e = pkc_cur;
}
static double pkc_mean(const uint64_t *h, int n, double S) { double m = 0; for (int k = 0; k < n; k++) m += (double)k * (double)h[k]; return m / S; }
static void pkc_report(double nf) {
    if (!pkc_on) return;
    const double S = pkc.sets ? (double)pkc.sets : 1.0;
    fprintf(stderr, "CHUNKDRAW PKC sets/frame %.1f (distinct keys new this window %llu) | vs the previous display pass: identical %.1f%% "
            "(%.1f/frame), same but constant bytes %.1f%%, different %.1f%% (entries %.1f%%, diffs/handler path %.1f%%, calls %.1f%%, guest/miss/decl %.1f%%), no previous %.1f%%\n",
            pkc.sets / nf, (unsigned long long)pkc.distinct, 100.0 * pkc.same_all / S, pkc.same_all / nf, 100.0 * pkc.same_struct / S,
            100.0 * pkc.diff_struct / S, 100.0 * pkc.d_ent / S, 100.0 * pkc.d_diff / S, 100.0 * pkc.d_call / S, 100.0 * pkc.d_guest / S, 100.0 * pkc.no_prev / S);
    fprintf(stderr, "CHUNKDRAW PKC per set: entries %.2f (max %u), handlers run %.2f (max %u), COM calls %.2f (max %u), constant uploads %.2f (max %u), "
            "sampler sets max %u, render-state sets max %u | sets with guest callees %.1f%%, cache misses %.2f%%, decl rebuild %.1f%%\n",
            pkc.ent / S, pkc.max_ent, pkc_mean(pkc.hist_hrun, 17, S), pkc.max_hrun, pkc_mean(pkc.hist_calls, 33, S), pkc.max_calls,
            pkc_mean(pkc.hist_const, 33, S), pkc.max_const, pkc.max_ss, pkc.max_rs,
            100.0 * pkc.sets_guest / S, 100.0 * pkc.sets_miss / S, 100.0 * pkc.sets_decl / S);
    fprintf(stderr, "CHUNKDRAW PKC handlers run per frame by state (native/guest):");
    for (int k = 0; k < 16; k++) if (pkc.hrun_nat[k] || pkc.hrun_guest[k]) fprintf(stderr, " st%d %.1f/%.1f", k, pkc.hrun_nat[k] / nf, pkc.hrun_guest[k] / nf);
    fprintf(stderr, "\nCHUNKDRAW PKC COM calls per frame by vtable offset:");
    for (int k = 0; k < 128; k++) if (pkc.calls_vo[k]) fprintf(stderr, " %03Xh %.1f", k * 4, pkc.calls_vo[k] / nf);
    fprintf(stderr, "\nCHUNKDRAW PKC constant uploads per frame by issuing state (31 = outside a handler): calls / registers / changed vs previous pass (same-structure sets):");
    for (int k = 0; k < 32; k++) if (pkc.const_by_src[k]) fprintf(stderr, " st%d %.1f/%.1f/%.1f", k, pkc.const_by_src[k] / nf, pkc.constreg_by_src[k] / nf, pkc.changed_by_src[k] / nf);
    fprintf(stderr, "\nCHUNKDRAW PKC histograms per set (0..): COM calls"); for (int k = 0; k <= 32; k++) if (pkc.hist_calls[k]) fprintf(stderr, " %d:%.1f", k, pkc.hist_calls[k] / nf);
    fprintf(stderr, " | constant uploads"); for (int k = 0; k <= 32; k++) if (pkc.hist_const[k]) fprintf(stderr, " %d:%.1f", k, pkc.hist_const[k] / nf);
    fprintf(stderr, " | handlers run"); for (int k = 0; k <= 16; k++) if (pkc.hist_hrun[k]) fprintf(stderr, " %d:%.1f", k, pkc.hist_hrun[k] / nf);
    fprintf(stderr, "\nCHUNKDRAW PKC guest callees per frame:");
    for (int k = 0; k < 32 && pkc.guest_va[k]; k++) fprintf(stderr, " %08x %.1f", pkc.guest_va[k], pkc.guest_n[k] / nf);
    fprintf(stderr, "\nCHUNKDRAW PKC seen (window union): texture stages mask %08x | render states", pkc_tex_seen);
    for (int k = 0; k < 256; k++) if (pkc_rs_seen[k >> 5] >> (k & 31) & 1u) fprintf(stderr, " %d", k);
    fprintf(stderr, " | sampler (stage,type)");
    for (int k = 0; k < 256; k++) if (pkc_ss_seen[k >> 5] >> (k & 31) & 1u) fprintf(stderr, " %d,%d", k >> 4, k & 15);
    fprintf(stderr, " | VS registers");
    for (int k = 0; k < 256; k++) if (pkc_regs_vs[k >> 6] >> (k & 63) & 1u) { int j = k; while (j + 1 < 256 && (pkc_regs_vs[(j + 1) >> 6] >> ((j + 1) & 63) & 1u)) j++; fprintf(stderr, " %d-%d", k, j); k = j; }
    fprintf(stderr, " | PS registers");
    for (int k = 0; k < 256; k++) if (pkc_regs_ps[k >> 6] >> (k & 63) & 1u) { int j = k; while (j + 1 < 256 && (pkc_regs_ps[(j + 1) >> 6] >> ((j + 1) & 63) & 1u)) j++; fprintf(stderr, " %d-%d", k, j); k = j; }
    fprintf(stderr, "\n");
    if (pkc_on >= 2) {
        static const char *const rn[8] = {"0x1934600", "0x174F500", "0x1A55700", "0x1AF1900", "dev", "rs", "stack", "0x1933EF0"};
        fprintf(stderr, "CHUNKDRAW PKC dwords changed per set (mean / max):");
        for (int k = 0; k < 8; k++) fprintf(stderr, " %s %.1f/%llu", rn[k], pkc.wr_sum[k] / S, (unsigned long long)pkc.wr_max[k]);
        fprintf(stderr, " | deepest stack write %llu bytes below the frame base\n", (unsigned long long)pkc.wr_stack_lo);
    }
    memset(&pkc, 0, sizeof pkc); memset(pkc_rs_seen, 0, sizeof pkc_rs_seen); memset(pkc_ss_seen, 0, sizeof pkc_ss_seen); pkc_tex_seen = 0;
    memset(pkc_regs_vs, 0, sizeof pkc_regs_vs); memset(pkc_regs_ps, 0, sizeof pkc_regs_ps);
}
#define PKC_SET_BEGIN(g, ms, pass, fb) do { if (pkc_on) pkc_set_begin(g, ms, pass, fb); } while (0)
#define PKC_SET_END(g) do { if (pkc_on) pkc_set_end(g); } while (0)
#define PKC_ENTRY(st, v, diff) do { if (pkc_on) pkc_entry(st, v, diff); } while (0)
#define PKC_SRC(st) (pkc_src = (st))
#define PKC_HDONE(st, how) do { if (pkc_on) pkc_hdone(st, how); } while (0)
#define PKC_COM(g, vo, a, n) do { if (pkc_on) pkc_com(g, vo, a, n); } while (0)
#define PKC_MISS() (pkc_flag_miss = 1)
#define PKC_DECL() (pkc_flag_decl = 1)
#define NT_BEGIN() const uint64_t nt0_ = sa2v_chunkdraw_stats >= 2 ? now_ns() : 0
#define NT_END(k) do { if (sa2v_chunkdraw_stats >= 2) { t_ns[k] += now_ns() - nt0_; t_calls[k]++; } } while (0)
#define TIMED(k, call) do { \
        if (!sa2v_chunkdraw_stats || (sa2v_chunkdraw_stats < 2 && (k) != T_DISPLAY && (k) != T_GCMODEL && (k) != T_CHUNK && (k) != T_NJTREE)) { call; break; } \
        const uint64_t t0_ = t_depth[k]++ ? 0 : now_ns(); \
        call; \
        if (!--t_depth[k]) t_ns[k] += now_ns() - t0_; \
        t_calls[k]++; \
    } while (0)

static void t_root_report(double nf);
static void cdw_line_sink(const char *l) { fprintf(stderr, "CHUNKDRAW %s\n", l); }
static void stats_frame(const u8 *g) {
    const uint32_t f = rd32(g + CDW_FRAME_COUNTER);
    if (!t_frame0) { t_frame0 = f; return; }
    if (f - t_frame0 < 300u) return;
    const double nf = (double)(f - t_frame0);
    fprintf(stderr, "CHUNKDRAW frames %u-%u:", t_frame0, f);
    for (int i = 0; i < T_N; i++)
        fprintf(stderr, " | %s %.1f calls %.3f ms", t_name[i], (double)t_calls[i] / nf, (double)t_ns[i] / nf / 1e6);
    fprintf(stderr, " | mesh sets %.1f per frame | native path per frame: models %.1f mesh sets %.1f cache hits %.1f "
            "misses %.1f native draws %.1f handlers guest %.1f native %.1f memo hits %.1f decl native %.1f guest %.1f "
            "(HOST-MEASURED, inclusive)\n", (double)t_meshsets / nf,
            (double)sa2v_chunkdraw_counts[0] / nf, (double)sa2v_chunkdraw_counts[1] / nf, (double)sa2v_chunkdraw_counts[2] / nf,
            (double)sa2v_chunkdraw_counts[3] / nf, (double)sa2v_chunkdraw_counts[4] / nf, (double)sa2v_chunkdraw_counts[6] / nf,
            (double)sa2v_chunkdraw_counts[7] / nf, (double)sa2v_chunkdraw_counts[5] / nf, (double)sa2v_chunkdraw_counts[8] / nf,
            (double)sa2v_chunkdraw_counts[9] / nf);
    { extern uint32_t sa2v_chunkdraw_dcom[4]; extern uint64_t (*sa2v_glue_clock)(void);
      fprintf(stderr, "CHUNKDRAW direct COM so far: taken %u (own-core unlocked %u), dispatched %u (own-core refusals %u); "
              "own-core mode %d glue clock %d\n", sa2v_chunkdraw_dcom[0], sa2v_chunkdraw_dcom[2], sa2v_chunkdraw_dcom[1],
              sa2v_chunkdraw_dcom[3], sa2v_rt_current() && sa2v_rt_current()->hooks.rt_enter != NULL, sa2v_glue_clock != NULL); }
    if (cdw_memocheck) fprintf(stderr, "CHUNKDRAW memo check: %u mismatches so far\n", cdw_memo_bad);
    if (sa2v_chunkdraw_mode & 1048576) { extern uint32_t sa2v_chunkdraw_lp[11];
        fprintf(stderr, "CHUNKDRAW LP so far: lookups %u applied %u recorded %u refused %u bit-4 transitions %u stale %u evictions %u | max ops %u max words %u | checks %u, mismatches %u\n",
                sa2v_chunkdraw_lp[8], sa2v_chunkdraw_lp[0], sa2v_chunkdraw_lp[1], sa2v_chunkdraw_lp[2], sa2v_chunkdraw_lp[3], sa2v_chunkdraw_lp[4], sa2v_chunkdraw_lp[5],
                sa2v_chunkdraw_lp[6], sa2v_chunkdraw_lp[7], sa2v_chunkdraw_lp[10], sa2v_chunkdraw_lp[9]); }
    if (sa2v_chunkdraw_mode & 4096) { extern uint32_t sa2v_chunkdraw_fe[3];
        fprintf(stderr, "CHUNKDRAW bit 4096 direct front-end entries so far: %u calls, %u id cache misses, %u refused\n", sa2v_chunkdraw_fe[0], sa2v_chunkdraw_fe[1], sa2v_chunkdraw_fe[2]); }
    if (dz_calls) { fprintf(stderr, "CHUNKDRAW decl scan: %.1f calls/frame, %.1f records compared per call, vector %.1f records\n", dz_calls / nf, (double)dz_scanned / dz_calls, (double)dz_vec / dz_calls); dz_calls = dz_scanned = dz_vec = 0; }
    if (cdw_ndcheck) fprintf(stderr, "CHUNKDRAW node table check: %u hits re-walked, %u mismatches so far\n", cdw_nd_checked, cdw_nd_bad);
    if (sa2v_chunkdraw_mode & (CDW_MERGE | 2048))
        fprintf(stderr, "CHUNKDRAW node table (bit 2048 %s): entries taken %u, filled %u since the last cache clear (2048 slots, 1536 usable)\n",
                (sa2v_chunkdraw_mode & 2048) ? "on" : "off", sa2v_chunkdraw_nd[1], sa2v_chunkdraw_nd[0]);
    if (sa2v_chunkdraw_mode & (CDW_MERGE | CDW_CSKIP))
        fprintf(stderr, "CHUNKDRAW merge: merged draws %.1f/frame opaque + %.1f translucent (nodes built %u = %u bytes, refused %u, table full %u so far) | constant uploads skipped %.1f/frame\n",
                (double)sa2v_chunkdraw_merge[0] / nf, (double)sa2v_chunkdraw_merge[5] / nf, sa2v_chunkdraw_merge[1], sa2v_chunkdraw_merge[4], sa2v_chunkdraw_merge[2], sa2v_chunkdraw_merge[3], (double)sa2v_chunkdraw_cskip / nf);
    sa2v_chunkdraw_merge[0] = sa2v_chunkdraw_merge[5] = 0; sa2v_chunkdraw_cskip = 0;
    memset(sa2v_chunkdraw_counts, 0, sizeof sa2v_chunkdraw_counts);
    t_root_report(nf);
    cdw_stages_report(nf);
    cz_report(nf);
    pkc_report(nf);
    if (sa2v_chunkdraw_mode & 65536) { void sa2v_pkt_report(void (*)(const char *)); sa2v_pkt_report(cdw_line_sink); }
#if defined(SA2V_CHUNKDRAW_PROF_BUILD)
    if (sa2v_chunkdraw_prof) { sa2v_chunkdraw_prof_dump(pf_host_sink); pf_clear(); }   /* the same 300-frame window as the line above */
#endif
    memset(t_ns, 0, sizeof t_ns); memset(t_calls, 0, sizeof t_calls); t_meshsets = 0; t_frame0 = f;
}

/* `ret` of a cdecl function returning EAX = 0: pop the return address */
static void *ret0(void *state, void *memory) {
    u8 *s = (u8 *)state;
    wr32(s + N_EAX, 0);
    wr32(s + N_ESP, rd32(s + N_ESP) + 4u);
    return memory;
}

/* hashes of the render-state memory after a display pass, to compare two runs (the host harness is deterministic: two
 * runs give the same D3D9 call stream, tools/chunkdraw/stream_cmp.py); r0/r1 (whole image / heap) differ between runs
 * (sound threads, timers), r2..r9 (the ranges the GC path writes) do not */
static uint64_t memhash(const u8 *g, uint32_t lo, uint32_t hi) {
    uint64_t h = 0x9E3779B97F4A7C15ull;
    for (uint32_t a = lo; a < hi; a += 8) { uint64_t v; memcpy(&v, g + a, 8); h = (h ^ v) * 0x100000001B3ull; h ^= h >> 29; }
    return h;
}
static void memhash_report(const u8 *g) {
    static uint32_t n;
    if (++n % (uint32_t)sa2v_chunkdraw_memhash) return;
    const uint32_t f = rd32(g + CDW_FRAME_COUNTER);
    const uint32_t dev = rd32(g + 0x01A557C0u), rs = rd32(g + 0x01A557BCu);
    const uint32_t rng[][2] = {{0x00401000u, SA2V_TSTACK_BASE}, {SA2V_HEAP_BASE, SA2V_HEAP_END},
        {0x01934600u, 0x01934800u}, {0x0174F500u, 0x0174F900u}, {0x01A55700u, 0x01A55900u}, {0x025EFE00u, 0x025F0400u},
        {dev, dev + 0x400u}, {rs, rs + 0x700u}, {0x01933EF0u, 0x01933F40u}, {0x0174B300u, 0x0174B440u},
        {0x01AF1100u, 0x01AF1A80u}, {0x0174F5C0u, 0x0174F820u}};   /* r10/r11 (land-native v3): matrices + bit-4 word, vertex-format tables */
    char line[640]; int k = snprintf(line, sizeof line, "CHUNKDRAW memhash pass %u frame %u", n, f);
    for (unsigned i = 0; i < sizeof rng / sizeof rng[0]; i++)
        k += snprintf(line + k, sizeof line - (size_t)k, " r%u %016llx", i, (unsigned long long)memhash(g, rng[i][0], rng[i][1]));
    fprintf(stderr, "%s\n", line);      /* one write: lines from other threads do not cut it */
    static int dump_pass = -1, dump_r = 4;
    if (dump_pass < 0) { dump_pass = getenv("SA2V_CHUNKDRAW_MEMDUMP") ? atoi(getenv("SA2V_CHUNKDRAW_MEMDUMP")) : 0;
                         if (getenv("SA2V_CHUNKDRAW_MEMDUMP_R")) dump_r = atoi(getenv("SA2V_CHUNKDRAW_MEMDUMP_R")) & 7; }
    if (dump_pass && n == (uint32_t)dump_pass) {   /* SA2V_CHUNKDRAW_MEMDUMP=P [_R=range, default 4]: the dwords of that range at pass P (to find a differing one) */
        static char big[8192]; int m = snprintf(big, sizeof big, "CHUNKDRAW memhash dump pass %u r%d base %08x", n, dump_r, rng[dump_r][0]);
        for (uint32_t a = rng[dump_r][0]; a < rng[dump_r][1] && m < (int)sizeof big - 12; a += 4) m += snprintf(big + m, sizeof big - (size_t)m, " %08x", rd32(g + a));
        fprintf(stderr, "%s\n", big);
    }
}

static void pf_host_sink_ln3(const char *l) { fprintf(stderr, "%s\n", l); }
static void lm_probe_host(const u8 *g) { lp_fehash(g); memhash_report(g); }   /* land_mgr: after the last entry of a LandManager pass */
/* guest 0x004704B0, the stage display pass (root of the timings) */
void *sub_4704b0(void *state, uint32_t pc, void *memory) {
    CDW_INIT();
    static uint32_t passes;
    if (cdw_forceclear && ++passes >= cdw_forceclear) {
        /* SA2V_CHUNKDRAW_FORCECLEAR=P (test of the memo; changes the run, use it in both runs of a comparison): the
         * game's display-list cache clear 0x41C150 (no arguments, plain ret) once, before the P-th display pass (the
         * pass count is deterministic; the guest frame counter also counts timing-dependent loading frames) */
        cdw_forceclear = 0;
        u8 *s = (u8 *)state;
        static const int rr[] = {N_EAX, N_ECX, N_EDX, N_EBX, N_ESI, N_EDI, N_EBP, N_ESP};
        uint32_t sv[8];
        for (int i = 0; i < 8; i++) sv[i] = rd32(s + rr[i]);
        wr32(s + N_ESP, (sv[7] - 0x80u) & ~0xFu);
        sa2v_glue_call_on(state, 0x0041C150u, 0, NULL);
        for (int i = 0; i < 8; i++) wr32(s + rr[i], sv[i]);
        fprintf(stderr, "CHUNKDRAW forced 0x41C150 at frame %u\n", rd32((const u8 *)memory + CDW_FRAME_COUNTER));
    }
    void *r;
    pkc_dpass++;
    TIMED(T_DISPLAY, r = cdx_4704b0(state, pc, memory));
    if (sa2v_chunkdraw_stats) stats_frame((const u8 *)memory);
    if (sa2v_chunkdraw_memhash) memhash_report((const u8 *)memory);
    { extern int sa2v_land_nat3; void sa2v_ln3_report(void (*)(const char *));
      static uint32_t np; if (sa2v_land_nat3 && ++np % 500u == 0u) sa2v_ln3_report(pf_host_sink_ln3); }   /* host: LN3 line every 500 display passes */
    { extern int sa2v_land_fold; void sa2v_lf_report(void (*)(const char *));
      extern int sa2v_land_side; extern int sa2v_land_mgr; static uint32_t nf; if ((sa2v_land_fold || sa2v_land_side || sa2v_land_mgr) && ++nf % 100u == 0u) sa2v_lf_report(pf_host_sink_ln3); }   /* host: LF line every 500 display passes */
    { static int fp = -1; if (fp < 0) fp = getenv("SA2V_LP_FEHASH_PASS") && atoi(getenv("SA2V_LP_FEHASH_PASS"));
      if (fp) lp_fehash((const u8 *)memory); }   /* land_mgr proof: the FE snapshot hash after every display pass (needs SA2V_LP_FEHASH=1) */
    return r;
}

/* guest 0x0042BDB0, render-state list apply (eax -> {entries, count}; plain `ret`); with stats >= 2, the semantics of
 * sa2v_native_ninja2.c with each handler call timed by state */
void *sub_42bdb0(void *state, uint32_t pc, void *memory) {
    if (sa2v_chunkdraw_stats < 2) return cdx_42bdb0(state, pc, memory);
    const uint64_t t0 = now_ns();
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP);
    regs r; get_regs(s, &r);
    wr32(g + E - 4, r.ebx); r.ebx = rd32(g + r.eax + 4);
    wr32(g + E - 8, r.esi); r.esi = rd32(g + r.eax);
    uint32_t sp = E - 8;
    if ((int32_t)r.ebx > 0) {
        wr32(g + E - 0x0C, r.edi); sp = E - 0x0C;
        do {
            r.eax = rd8(g + r.esi); r.ecx = rd32(g + r.esi + 4);
            r.edx = 0x019346E8u + 4 * r.eax; r.edi = 0x01934714u + 4 * r.eax;
            r.eax = (rd32(g + r.edx) ^ r.ecx) | rd32(g + r.edi);
            wr32(g + r.edx, r.ecx); wr32(g + r.edi, 0);
            if (r.eax) {
                const uint32_t st = rd8(g + r.esi);
                r.ecx = st; r.edx = rd32(g + r.esi + 4);
                wr32(g + sp - 4, r.eax);
                r.eax = rd32(g + 0x0174B334u + 4 * r.ecx);
                wr32(g + sp - 8, r.edx);
                const uint64_t h0 = now_ns();
                sp = icall(s, g, &r, sp - 8, 0x0042BDF5u, r.eax, 0x42BDB0u) + 8;
                if (st < 11) { t_ns[T_H0 + st] += now_ns() - h0; t_calls[T_H0 + st]++; }
            }
            r.ebx--; r.esi += 8;
        } while ((int32_t)r.ebx > 0);
        r.edi = rd32(g + sp); sp += 4;
    }
    r.esi = rd32(g + sp); r.ebx = rd32(g + sp + 4);
    put_regs(s, &r);
    wr32(s + N_ESP, sp + 8 + 4);
    t_ns[T_STATELIST] += now_ns() - t0; t_calls[T_STATELIST]++;
    return memory;
}
/* guest 0x0041C8A0 (display-list cache lookup + replay), 0x0041BE30 (one cached draw), 0x0041C9B0 (display-list draw),
 * 0x0042D500 (Ninja chunk model draw; SKIP bit 1 returns at once) */
void *sub_41c8a0(void *state, uint32_t pc, void *memory) { void *r; TIMED(T_LOOKUP, r = cdx_41c8a0(state, pc, memory)); return r; }
/* SA2V_SPIKE=1 (research, land-native2 2026-10-29): per presented frame with >= 10 land display-list cache builds, the
 * land pass time, the builds' time (guest 0x41C9B0 with the cache flag set, inside the land pass) and the part of it
 * spent in 0x41BE30 (vertex-buffer creation / fill / draw of each element); the rest is the decode, merge and map work */
int sa2v_spike_on = -1; static int sp_in; static uint32_t sp_frame, sp_miss; uint64_t sa2v_sp_land_ns; static uint64_t sp_miss_ns, sp_be_ns;
void sa2v_spike_frame(void) {
    extern unsigned g_frames_presented(void);
    if (sa2v_spike_on < 0) sa2v_spike_on = getenv("SA2V_SPIKE") && atoi(getenv("SA2V_SPIKE"));
    if (!sa2v_spike_on) return;
    const uint32_t f = g_frames_presented();
    if (f == sp_frame) return;
    if (sp_miss >= 10u) fprintf(stderr, "SPIKE frame %u land_us %.0f builds %u build_us %.0f in_41be30_us %.0f decode_merge_us %.0f\n", sp_frame,
                                sa2v_sp_land_ns / 1e3, sp_miss, sp_miss_ns / 1e3, sp_be_ns / 1e3, (sp_miss_ns - sp_be_ns) / 1e3);
    else if (sp_frame % 600u == 0u) fprintf(stderr, "SPIKE base frame %u land_us %.0f builds %u\n", sp_frame, sa2v_sp_land_ns / 1e3, sp_miss);
    sp_frame = f; sp_miss = 0; sp_miss_ns = sp_be_ns = 0; sa2v_sp_land_ns = 0;
}
void *sub_41be30(void *state, uint32_t pc, void *memory) {
    if (sp_in) { const uint64_t t0 = now_ns(); void *r = cdx_41be30(state, pc, memory); sp_be_ns += now_ns() - t0; return r; }
    static int once;
    if (sa2v_chunkdraw_stats && !once) {
        once = 1; const u8 *g = (const u8 *)memory;
        const uint32_t dev = rd32(g + 0x01A557C0u), vt = rd32(g + dev);
        fprintf(stderr, "CHUNKDRAW callbacks 1A5580C..1A5582C:");
        for (uint32_t a = 0x01A5580Cu; a <= 0x01A5582Cu; a += 4) fprintf(stderr, " %08x", rd32(g + a));
        fprintf(stderr, " | [25F02D8] %08x [174B360] %08x [26702E0] %08x\n", rd32(g + 0x025F02D8u), rd32(g + 0x0174B360u), rd32(g + 0x026702E0u));
        fprintf(stderr, "CHUNKDRAW device wrapper %08x vtable %08x:", dev, vt);
        for (uint32_t o = 0; o < 0x100; o += 4) fprintf(stderr, " +%02X=%06x", o, rd32(g + vt + o));
        fprintf(stderr, "\n");
    }
    void *r; TIMED(T_REPLAY, r = cdx_41be30(state, pc, memory)); return r;
}
void *sub_41c9b0(void *state, uint32_t pc, void *memory) {
    if (sa2v_spike_on > 0 && sa2v_cdw_land > 0 && rd8((const u8 *)memory + 0x0093BEB3u)) {
        const uint64_t t0 = now_ns(); sp_in = 1; void *r = cdx_41c9b0(state, pc, memory); sp_in = 0; sp_miss_ns += now_ns() - t0; sp_miss++; return r;
    }
    void *r; TIMED(T_DLDRAW, r = cdx_41c9b0(state, pc, memory)); return r;
}
void *cdx_782420(void *state, uint32_t pc, void *memory);
/* per top-level object tree (root NJS_OBJECT): calls and inclusive time, to find who costs what (stats >= 1) */
static struct { uint32_t root; uint64_t ns, calls, chunk_ns, chunks; } t_root[16];
static uint64_t t_chunk_in_tree_ns, t_chunks_in_tree;
static uint32_t t_cur_root = 0xFFFFFFFFu;
void *sub_782420(void *state, uint32_t pc, void *memory) {
    if ((sa2v_chunkdraw_mode & CDW_SKIPTREE) && !t_depth[T_NJTREE]) return cdw_skip_ret(state, memory);
    if (!sa2v_chunkdraw_stats || t_depth[T_NJTREE]) { void *r; TIMED(T_NJTREE, r = cdx_782420(state, pc, memory)); return r; }
    const uint32_t root = rd32((const u8 *)memory + rd32((const u8 *)state + N_ESP) + 4u);
    const uint64_t c0 = t_chunk_in_tree_ns, n0 = t_chunks_in_tree, t0 = now_ns();
    t_cur_root = root;
    void *r; TIMED(T_NJTREE, r = cdx_782420(state, pc, memory));
    t_cur_root = 0xFFFFFFFFu;
    const uint64_t dt = now_ns() - t0;
    unsigned i = 0; while (i < 16 && t_root[i].root != root && t_root[i].calls) i++;
    if (i < 16) { t_root[i].root = root; t_root[i].ns += dt; t_root[i].calls++; t_root[i].chunk_ns += t_chunk_in_tree_ns - c0; t_root[i].chunks += t_chunks_in_tree - n0; }
    return r;
}
static void t_root_report(double nf) {
    fprintf(stderr, "CHUNKDRAW object trees (root: calls/frame, ms/frame, chunk models/frame, their ms):");
    for (unsigned i = 0; i < 16 && t_root[i].calls; i++)
        fprintf(stderr, " %08x: %.2f %.3f %.1f %.3f |", t_root[i].root, t_root[i].calls / nf, t_root[i].ns / nf / 1e6, t_root[i].chunks / nf, t_root[i].chunk_ns / nf / 1e6);
    fprintf(stderr, "\n");
    memset(t_root, 0, sizeof t_root);
}
void *sub_42d500(void *state, uint32_t pc, void *memory) {
    CDW_INIT();
    if (sa2v_chunkdraw_skip & 2) return ret0(state, memory);
    const uint64_t t0 = (sa2v_chunkdraw_stats && t_cur_root != 0xFFFFFFFFu) ? now_ns() : 0;
    void *r; TIMED(T_CHUNK, r = cdx_42d500(state, pc, memory));
    if (t0) { t_chunk_in_tree_ns += now_ns() - t0; t_chunks_in_tree++; }
    return r;
}
#else   /* the game build: no instrumentation */
#define cdw_nolight 0
#define cdw_noamb 0
#define CDW_INIT() do { } while (0)
#define NT_BEGIN() do { } while (0)
#define NT_END(k) do { } while (0)
#define cz_com_begin() do { } while (0)
#define cz_com_end(vo) do { (void)(vo); } while (0)
#define cz_draw(g, a1, fmt, prim, stride, nv) do { (void)(a1); (void)(fmt); (void)(prim); (void)(stride); (void)(nv); } while (0)
#define cz_node(g, lb, lh) do { (void)(lb); (void)(lh); } while (0)
#define PKC_SET_BEGIN(g, ms, pass, fb) do { } while (0)
#define PKC_SET_END(g) do { } while (0)
#define PKC_ENTRY(st, v, diff) do { } while (0)
#define PKC_SRC(st) do { } while (0)
#define PKC_HDONE(st, how) do { } while (0)
#define PKC_COM(g, vo, a, n) do { } while (0)
#define PKC_MISS() do { } while (0)
#define PKC_DECL() do { } while (0)
#endif

static void cdw_42bed0(u8 *s, u8 *g);
#include "sa2v_nltime.h"   /* native-land timer split (nl_time) */
#include "sa2v_packet.h"   /* CDW_PACKET 65536 (32768 is CDW_DLNAT, below) */
#if !defined(CDW_CAPTURE)
void sa2v_pkt_42bed0(u8 *s, u8 *g);   /* runtime/native/sa2v_packet.c: this file's mesh-set loop with packets */
/* guest 0x0042BED0, GC model draw (cdecl (model), returns EAX = 0): the packet test is one branch in front of the
 * unchanged entry (cdw_sub_42bed0 keeps the exact object code sub_42bed0 had: the test inside it changed GCC's code for
 * the inlined mesh-set loop) */
static __attribute__((noinline)) void *cdw_sub_42bed0(void *state, uint32_t pc, void *memory);
int sa2v_mbk_rec; const void *sa2v_mbk_cap; const void *sa2v_pkt_whole_42bed0(u8 *s, u8 *g);   /* ce60-mbake (sa2v_mbake.c sets rec = 1; the record sets 2 + cap) */
extern int sa2v_mbake, sa2v_mbake_h2; int sa2v_mbake_h2_skip(void); void *sa2v_mbake_hook2(void *state, void *memory);   /* ce60-mbake second hook */
void *sub_42bed0(void *state, uint32_t pc, void *memory) {
    if (__builtin_expect(sa2v_mbake != 0, 0) && sa2v_mbake_h2 && pc == 0x0042BED0u && rd32((const u8 *)memory + rd32((const u8 *)state + N_ESP)) == 0x0042D9BAu
        && !sa2v_mbake_h2_skip())   /* a call from 0x42D8E0 (the batched 0x42D790 path): the model bake's second hook (sa2v_mbake.c) */
        return sa2v_mbake_hook2(state, memory);
    if (__builtin_expect(sa2v_mbk_rec == 1, 0) && (sa2v_chunkdraw_mode & CDW_GC) && pc == 0x0042BED0u) {   /* the model bake's whole-call record */
        CDW_INIT();
        sa2v_mbk_cap = sa2v_pkt_whole_42bed0((u8 *)state, (u8 *)memory);
        if (!sa2v_mbk_cap) { sa2v_mbk_rec = 0; return cdw_sub_42bed0(state, pc, memory); }   /* no packet build linked (host stub): the plain call */
        sa2v_mbk_rec = 2;
        return memory;
    }
    if ((sa2v_chunkdraw_mode & (CDW_GC | CDW_PACKET)) == (CDW_GC | CDW_PACKET) && pc == 0x0042BED0u) {
        CDW_INIT();
#if defined(CDW_RESEARCH)
        if (sa2v_chunkdraw_skip & 1) return ret0(state, memory);
        TIMED(T_GCMODEL, sa2v_pkt_42bed0((u8 *)state, (u8 *)memory));
#else
        sa2v_pkt_42bed0((u8 *)state, (u8 *)memory);
#endif
        return memory;
    }
    return cdw_sub_42bed0(state, pc, memory);
}
static __attribute__((noinline)) void *cdw_sub_42bed0(void *state, uint32_t pc, void *memory) {
    CDW_INIT();
#if defined(CDW_RESEARCH)
    const u8 *s = (const u8 *)state, *g = (const u8 *)memory;
    if (sa2v_chunkdraw_stats) {
        const uint32_t model = rd32(g + rd32(s + N_ESP) + 4u), fl = rd8(g + CDW_PASS_FLAGS);
        t_meshsets += ((fl & 1u) ? rd16(g + model + 0x10u) : 0u) + ((fl & 2u) ? rd16(g + model + 0x12u) : 0u);
    }
    if (sa2v_chunkdraw_skip & 1) return ret0(state, memory);
    void *r = memory;
    if (poc_on) { poc_note_call(rd32(g + rd32(s + N_ESP))); poc_in = 1; }
    if ((sa2v_chunkdraw_mode & CDW_GC) && pc == 0x0042BED0u) { NLT_T0(); TIMED(T_GCMODEL, cdw_42bed0((u8 *)state, (u8 *)memory)); NLT_T1(NLT_MODEL); }
    else TIMED(T_GCMODEL, r = cdx_42bed0(state, pc, memory));
    poc_in = 0;
    return r;
#else
    if ((sa2v_chunkdraw_mode & CDW_GC) && pc == 0x0042BED0u) { NLT_T0(); cdw_42bed0((u8 *)state, (u8 *)memory); NLT_T1(NLT_MODEL); return memory; }
    return cdx_42bed0(state, pc, memory);
#endif
}
#endif

/* =========================================================================================== native GC model draw
 * sa2v_chunkdraw_mode = 1: sub_42bed0 runs cdw_42bed0 below instead of the x86c body (cdx_42bed0). Semantic C of the
 * guest's 0x42BED0 and of the hot parts of what it calls; every other callee runs as the guest's own (translated or
 * x86c native) code on a guest frame, with the registers the guest code would hand it. Guest memory effects are the
 * guest's, in the guest's order; the D3D9 calls are the same methods with the same arguments in the same order (the
 * proof: tools/chunkdraw/verify.sh compares the recorded D3D9 streams and the render-state memory of a run with and
 * without the switch). Not reproduced (dead): the guest stack below ESP, flags, the x87 state of natively replaced
 * leaves (they use none), ECX/EDX after the return (0x42BED0's only caller 0x42B5A0 returns through pop/mov esp/ret
 * without reading them) and the SEH/cookie stack frames of 0x41BE30 (fs:[0] ends where it started).
 *
 * Native pieces (guest functions): 0x42BED0 (model loop), 0x42BE10 (vertex attribute table), 0x42BDB0 (state-list
 * diff) with handlers 0 0x42BBE0, 1 0x42B700, 6 0x42BB50, 7 0x42BB80 (memory only), the early-outs of 0x42C030 /
 * 0x42C0A0 / 0x42C170 / 0x41BAD0, and the display-list cache hit of 0x41C9B0 (0x41C8A0 + 0x421240 lookup, 0x41BE30 per
 * cached draw, the device wrapper's 0x867FB0 = stream source / declaration caches + DrawPrimitive). */
gfn sub_42c030, sub_42c0a0, sub_42c170, sub_41bad0, sub_41c9b0, sub_41be30, sub_42b7e0, sub_42bbb0, sub_42ba60, sub_42bc40,
    sub_42bc70, sub_42bd50, sub_42bbe0, sub_42b700, sub_42bb50, sub_42bb80;

CDW_GLOBAL uint32_t sa2v_chunkdraw_counts[10];  /* 0 models, 1 mesh sets, 2 cache hits, 3 cache misses (guest 0x41C9B0), 4 native
                                      * draws, 5 lookup-memo hits, 6 handler calls via the guest, 7 handler calls native,
                                      * 8 declarations found natively, 9 declarations via the guest's 0x85F9E0 */

/* `call va` (a direct call in the guest) with ESP = esp before the call; returns ESP after it */
static uint32_t dcall(u8 *s, u8 *g, regs *r, uint32_t esp, uint32_t ret, gfn *f, uint32_t va) {
    CDW_LP_GCALL(); SG_GUEST_BEGIN(); CZ_EVT_EARLY(); PF_GUEST_BEGIN(); PKC_GUEST(va); CDW_CAP_GUEST(); CDW_CAP_GUEST_VA(va);
    wr32(g + esp - 4, ret);
    put_regs(s, r);
    wr32(s + N_ESP, esp - 4);
    f(s, va, g);
    sa2v_cur_fn = CDW_SELF;
    get_regs(s, r);
    SG_GUEST_END(); PF_GUEST_END(va);
    return rd32(s + N_ESP);
}
/* an indirect call to a guest address: the known handlers by symbol, anything else through the dispatcher */
static uint32_t vcall(u8 *s, u8 *g, regs *r, uint32_t esp, uint32_t ret, uint32_t va) {
    gfn *f = NULL;
    switch (va) {
    case 0x42B7E0u: f = sub_42b7e0; break;  case 0x42BBB0u: f = sub_42bbb0; break;
    case 0x42BA60u: f = sub_42ba60; break;  case 0x42BC40u: f = sub_42bc40; break;
    case 0x42BC70u: f = sub_42bc70; break;  case 0x42BD50u: f = sub_42bd50; break;
    case 0x42BBE0u: f = sub_42bbe0; break;  case 0x42B700u: f = sub_42b700; break;
    case 0x42BB50u: f = sub_42bb50; break;  case 0x42BB80u: f = sub_42bb80; break;
    default: break;
    }
    return f ? dcall(s, g, r, esp, ret, f, va) : icall(s, g, r, esp, ret, va, CDW_SELF);
}
/* a COM method (stdcall, `this` first) of the object `self`: vtable slot at byte offset vo; args pushed right to left */
/* chunkdraw bit CDW_DCOM: a COM method straight into the runtime's method table instead of through the dispatcher
 * (__remill_function_call -> dispatch -> thunk -> sa2v_com_call_rt / sa2v_com_call_unlocked). What runs is exactly what
 * that path runs for a call from this (baton) thread: in own-core mode (rt->hooks.rt_enter set) only an unlocked-
 * eligible method (fast[].unlocked, no `after` hook, no trace, sa2v_com_unlocked_off clear: sa2v_com_call_unlocked's
 * conditions) runs here, without the lock, as there; otherwise (no own-core mode) sa2v_com_call_rt's fast path: rt->mem,
 * cur_slot, state, cur_caller, the counters, the method, the `after` hook (the host's recorder), EAX/EDX. Anything else
 * (trap, trace, glue timing, an object or method the fast path would not take) returns 0 and the caller dispatches as
 * before. The guest stack still gets the call's return address, `this` and arguments, as the guest writes them. */
#define CDW_DCOM 16
#define CDW_PREF 32   /* prefetch the next mesh set's state list, display-list node and texture entry (no semantic effect) */
#define PF(p) __builtin_prefetch((const void *)(p))
extern int sa2v_com_unlocked_off;
extern uint64_t (*sa2v_glue_clock)(void);
void sa2v_glue_fatal(const char *msg);
CDW_GLOBAL uint32_t sa2v_chunkdraw_dcom[4];   /* direct COM: 0 taken, 1 refused (dispatched), 2 own-core unlocked, 3 locked/after refusals */
static int com_direct(u8 *s, u8 *g, regs *r, uint32_t esp, uint32_t ret, uint32_t self, uint32_t target, const uint32_t *a, unsigned n) {
    sa2v_chunkdraw_dcom[1]++;
    sa2v_rt *rt = sa2v_rt_current();
#if defined(CDW_RESEARCH) || defined(CDW_CAPTURE_HOSTRT)
    extern sa2v_rt *g_rtp;                         /* the host harness (tools/profile/prof_glue.c) does not set current */
    if (!rt) rt = g_rtp;
#endif
    sa2v_com *c = rt ? (sa2v_com *)rt->com : NULL;
    const uint32_t idx = target - SA2V_COM_BASE;
    if (!c || idx >= SA2V_COM_END - SA2V_COM_BASE || (idx & (SA2V_COM_STRIDE - 1u)) || rt->trapped || rt->trace || sa2v_glue_clock)
        return 0;
    struct sa2v_com_fast *f = &c->fast[0][0] + idx / SA2V_COM_STRIDE;
    const unsigned type = idx / SA2V_COM_STRIDE / SA2V_COM_SLOTS, slot = idx / SA2V_COM_STRIDE % SA2V_COM_SLOTS;
    if (!f->fn || f->argoff != 8u || f->argc != n) return 0;
    const int own = rt->hooks.rt_enter != NULL;
    if (own && (!f->unlocked || sa2v_com_unlocked_off || c->after[type])) { sa2v_chunkdraw_dcom[3]++; return 0; }
    if (esp < rt->lo || esp >= rt->hi || f->span > rt->hi - esp) return 0;
    const uint32_t off = self - c->obj_base, oi = off / SA2V_COM_OBJ_STRIDE;           /* sa2v_com.c's fast_obj */
    if ((off & (SA2V_COM_OBJ_STRIDE - 1u)) || oi >= c->nobjs) return 0;
    sa2v_com_obj *o = &c->objs[oi];
    if (!o->live || o->type != type || rd32(g + self + 4u) != SA2V_COM_TAG) return 0;
    uint32_t res;
    sa2v_cur_fn = target;
#if defined(CDW_RESEARCH)
    const uint64_t sgm0 = cdw_stages ? cyc() : 0;
#endif
    if (own) {
        res = f->fn(rt, o, a);
    } else {
        rt->mem = g; rt->cur_slot = target;
        void *saved = rt->state; rt->state = s; rt->cur_caller = ret;
        c->calls++; f->n++; c->ret_hi = 0;
        res = f->fn(rt, o, a);
#if defined(CDW_RESEARCH)
        if (sgm0) sg[sg_cur].method += cyc() - sgm0;
        const uint64_t sga0 = cdw_stages ? cyc() : 0;
#endif
        if (c->after[type] && !rt->trapped) c->after[type](c, o, slot, c->mcache[type][slot], a, res);
#if defined(CDW_RESEARCH)
        if (sga0) sg[sg_cur].after += cyc() - sga0;
#endif
        rt->state = saved;
        if (f->ret64) r->edx = c->ret_hi;
    }
#if defined(CDW_RESEARCH)
    if (own && sgm0) sg[sg_cur].method += cyc() - sgm0;
#endif
    if (rt->trapped) sa2v_glue_fatal(rt->trap_msg);
    sa2v_cur_fn = CDW_SELF;
    r->eax = res;
    sa2v_chunkdraw_dcom[0]++; sa2v_chunkdraw_dcom[1]--; sa2v_chunkdraw_dcom[2] += own;
    return 1;
}
/* chunkdraw bit CDW_DIRECT (128, needs CDW_GC; host stage costs 2026-10-27, tools/chunkdraw/README.md 10): the native's
 * own COM calls go straight to the front-end method (com->fast[type][slot].fn) through a per-vtable-slot cache of the
 * resolved (device object, method) pair: no guest-stack frame (the method reads its dwords from `a`; the frame is dead
 * below ESP), no thunk index arithmetic or object lookup per call. Same conditions as com_direct (own-core mode:
 * unlocked-eligible methods only, no `after` hook; no trace, glue clock or trap; otherwise sa2v_com_call_rt's fast path
 * with its counters and the host recorder's `after` hook, so the recorded stream is unchanged); anything else goes the
 * old way. Also native with it: 0x420480 (blend render states through the wrapper's SetState 0x869070) and 0x424480
 * (cb10's matrix upload), both of which issued their COM calls through the full dispatcher. */
#define CDW_DIRECT 128
static struct cdw_dc { uint32_t self, target; sa2v_com_obj *o; struct sa2v_com_fast *f; uint8_t type, slot; } cdw_dc[SA2V_COM_SLOTS];
static sa2v_rt *cdw_rt;
static int cdw_dc_resolve(u8 *g, uint32_t self, uint32_t vo, unsigned n) {
    sa2v_rt *rt = sa2v_rt_current();
#if defined(CDW_RESEARCH) || defined(CDW_CAPTURE_HOSTRT)   /* CAPTURE_HOSTRT: the packet build inside the host research harness */
    extern sa2v_rt *g_rtp;
    if (!rt) rt = g_rtp;
#endif
    sa2v_com *c = rt ? (sa2v_com *)rt->com : NULL;
    if (!c || (vo >> 2) >= SA2V_COM_SLOTS || (vo & 3u)) return 0;
    const uint32_t target = rd32(g + rd32(g + self) + vo), idx = target - SA2V_COM_BASE;
    if (idx >= SA2V_COM_END - SA2V_COM_BASE || (idx & (SA2V_COM_STRIDE - 1u))) return 0;
    struct sa2v_com_fast *f = &c->fast[0][0] + idx / SA2V_COM_STRIDE;
    const unsigned type = idx / SA2V_COM_STRIDE / SA2V_COM_SLOTS, slot = idx / SA2V_COM_STRIDE % SA2V_COM_SLOTS;
    if (!f->fn || f->argoff != 8u || f->argc != n || f->ret64) return 0;      /* resolved by the slow path's first call */
    const uint32_t off = self - c->obj_base, oi = off / SA2V_COM_OBJ_STRIDE;
    if ((off & (SA2V_COM_OBJ_STRIDE - 1u)) || oi >= c->nobjs) return 0;
    sa2v_com_obj *o = &c->objs[oi];
    if (!o->live || o->type != type || rd32(g + self + 4u) != SA2V_COM_TAG) return 0;
    struct cdw_dc *e = &cdw_dc[vo >> 2];
    e->self = self; e->target = target; e->o = o; e->f = f; e->type = (uint8_t)type; e->slot = (uint8_t)slot;
    cdw_rt = rt;
    return 1;
}
/* the direct call (EAX -> r->eax); 0 = not taken */
static int com_fast(u8 *s, u8 *g, regs *r, uint32_t ret, uint32_t self, uint32_t vo, const uint32_t *a, unsigned n) {
    struct cdw_dc *e = &cdw_dc[vo >> 2];
    if (e->self != self && !cdw_dc_resolve(g, self, vo, n)) return 0;
    sa2v_rt *rt = cdw_rt;
    sa2v_com *c = (sa2v_com *)rt->com;
    sa2v_com_obj *o = e->o;
    if (!o->live || rd32(g + self + 4u) != SA2V_COM_TAG || rd32(g + rd32(g + self) + vo) != e->target) { e->self = 0; return 0; }
    if ((rt->trapped | rt->trace) || sa2v_glue_clock) return 0;
    const int own = rt->hooks.rt_enter != NULL;
    if (own && (!e->f->unlocked || sa2v_com_unlocked_off || c->after[e->type])) return 0;
    uint32_t res;
    sa2v_cur_fn = e->target;
#if defined(CDW_RESEARCH)
    const uint64_t sgm0 = cdw_stages ? cyc() : 0;
#endif
    if (own) {
        res = e->f->fn(rt, o, a);
    } else {
        rt->mem = g; rt->cur_slot = e->target;
        void *saved = rt->state; rt->state = s; rt->cur_caller = ret;
        c->calls++; e->f->n++; c->ret_hi = 0;
        res = e->f->fn(rt, o, a);
#if defined(CDW_RESEARCH)
        if (sgm0) sg[sg_cur].method += cyc() - sgm0;
        const uint64_t sga0 = cdw_stages ? cyc() : 0;
#endif
        if (c->after[e->type] && !rt->trapped) c->after[e->type](c, o, e->slot, c->mcache[e->type][e->slot], a, res);
#if defined(CDW_RESEARCH)
        if (sga0) sg[sg_cur].after += cyc() - sga0;
#endif
        rt->state = saved;
    }
#if defined(CDW_RESEARCH)
    if (own && sgm0) sg[sg_cur].method += cyc() - sgm0;
#endif
    if (rt->trapped) sa2v_glue_fatal(rt->trap_msg);
    sa2v_cur_fn = CDW_SELF;
    r->eax = res;
    sa2v_chunkdraw_dcom[0]++; sa2v_chunkdraw_dcom[2] += (uint32_t)own;
    return 1;
}
/* ---- chunkdraw bit CDW_FE 4096 (round 12, 2026-10-27; needs CDW_DIRECT 128, off by default): the native's hot COM calls
 * go straight into the D3D9 front end's method bodies (runtime/d3d9/sa2v_d3d9.c sa2v_d3d9_fe_*: the COM methods call
 * the same functions, so the state shadow, dirty tracking, refcounts and backend calls are those of the COM path).
 * Taken under exactly com_fast's conditions (the device object and method resolved once per slot, the object live and
 * its vtable entry unchanged, no trap/trace/glue clock; own-core mode: the method unlocked-eligible and no `after`
 * hook; otherwise the runtime bookkeeping com_fast does and the `after` hook, so the host recorder sees the call).
 * Saved per call: the method-table indirection and its argument re-decoding, and for SetTexture / SetVertexDeclaration
 * the handle -> front-end id resolution (COM pool + resource record: two lines; SetStreamSource resolves as the method
 * does: every element has its own vertex buffer, ~1,000 a frame, which would only thrash the cache), cached here by
 * guest address and valid while the front end's resource generation (d->res_gen, bumped when a texture, VB or vertex
 * declaration is destroyed; a create cannot change the object at an address that is live) holds.
 * A call the body would refuse (an invalid handle, stage or stream) goes the COM way, so failures count the same. */
#define CDW_FE 4096
CDW_GLOBAL uint32_t sa2v_chunkdraw_fe[3];     /* 0 calls taken, 1 id cache misses (resolved), 2 refused (went the COM way) */
static struct { uint32_t key, id, gen; } cdw_fe_ids[256];   /* key = guest address + kind (addresses are 16-aligned) */
static inline int64_t cdw_fe_id(sa2v_d3d9 *d, uint32_t addr, uint32_t kind) {
    if (!addr) return 0;
    const uint32_t key = addr + kind, i = ((addr >> 4) * 2654435761u) >> 24;
    if (cdw_fe_ids[i].key == key && cdw_fe_ids[i].gen == d->res_gen) return cdw_fe_ids[i].id;
    sa2v_chunkdraw_fe[1]++;
    const int64_t id = kind == 1u ? sa2v_d3d9_fe_tex_id(d, addr) : kind == 2u ? sa2v_d3d9_fe_vb_id(d, addr) : sa2v_d3d9_fe_decl_id(d, addr);
    if (id > 0) { cdw_fe_ids[i].key = key; cdw_fe_ids[i].id = (uint32_t)id; cdw_fe_ids[i].gen = d->res_gen; }
    return id;
}
/* 0 = not taken (the caller goes the old way; nothing was done) */
static int cdw_fe_call(u8 *s, u8 *g, regs *r, uint32_t ret, uint32_t self, uint32_t vo, const uint32_t *a, unsigned n) {
    if (vo != 0x104u && vo != 0x114u && vo != 0xE4u && vo != 0x190u && vo != 0x15Cu && vo != 0x178u && vo != 0x1B4u && vo != 0x144u) return 0;
    struct cdw_dc *e = &cdw_dc[vo >> 2];
    if (e->self != self && !cdw_dc_resolve(g, self, vo, n)) return 0;
    sa2v_rt *rt = cdw_rt;
    sa2v_com *c = (sa2v_com *)rt->com;
    sa2v_com_obj *o = e->o;
    if (!o->live || rd32(g + self + 4u) != SA2V_COM_TAG || rd32(g + rd32(g + self) + vo) != e->target) { e->self = 0; return 0; }
    if ((rt->trapped | rt->trace) || sa2v_glue_clock) return 0;
    const int own = rt->hooks.rt_enter != NULL;
    if (own && (!e->f->unlocked || sa2v_com_unlocked_off || c->after[e->type])) return 0;
    sa2v_d3d9 *d = (sa2v_d3d9 *)c->d3d9;
    if (!d) return 0;
    /* the handle-taking calls: resolve first (a refused call goes the COM way, before any side effect) */
    int64_t id = 0;
    if (vo == 0x104u) { if (a[0] >= SA2V_GFX_SAMPLERS || (id = cdw_fe_id(d, a[1], 1u)) < 0) { sa2v_chunkdraw_fe[2]++; return 0; } }
    else if (vo == 0x190u) { if (a[0] >= SA2V_GFX_STREAMS || (id = sa2v_d3d9_fe_vb_id(d, a[1])) < 0) { sa2v_chunkdraw_fe[2]++; return 0; } }   /* ~1,000 distinct VBs per frame: not cached */
    else if (vo == 0x15Cu) { if ((id = cdw_fe_id(d, a[0], 3u)) < 0) { sa2v_chunkdraw_fe[2]++; return 0; } }
    void *saved = NULL;
    sa2v_cur_fn = e->target;
    if (!own) {
        rt->mem = g; rt->cur_slot = e->target;
        saved = rt->state; rt->state = s; rt->cur_caller = ret;
        c->calls++; e->f->n++; c->ret_hi = 0;
    }
    uint32_t res = 0;
    switch (vo) {
    case 0x104u: sa2v_d3d9_fe_set_texture_id(d, a[0], (uint32_t)id); break;
    case 0x190u: sa2v_d3d9_fe_set_stream_id(d, a[0], (uint32_t)id, a[2], a[3]); break;
    case 0x15Cu: sa2v_d3d9_fe_set_decl_id(d, (uint32_t)id); break;
    case 0x114u: res = sa2v_d3d9_fe_set_sampler(d, a[0], a[1], a[2]); break;
    case 0xE4u:  res = sa2v_d3d9_fe_set_rs(d, a[0], a[1]); break;
    case 0x178u: res = sa2v_d3d9_fe_set_consts(rt, d, 0, a); break;
    case 0x1B4u: res = sa2v_d3d9_fe_set_consts(rt, d, 1, a); break;
    default:     res = sa2v_d3d9_fe_draw(rt, d, a[0], a[1], a[2]); break;     /* 0x144 */
    }
    if (!own) {
        if (c->after[e->type] && !rt->trapped) c->after[e->type](c, o, e->slot, c->mcache[e->type][e->slot], a, res);
        rt->state = saved;
    }
    if (rt->trapped) sa2v_glue_fatal(rt->trap_msg);
    sa2v_cur_fn = CDW_SELF;
    r->eax = res;
    sa2v_chunkdraw_fe[0]++; sa2v_chunkdraw_dcom[0]++; sa2v_chunkdraw_dcom[2] += (uint32_t)own;   /* also a direct call for the profiler's count */
    return 1;
}
/* chunkdraw bits 256 and 512 (2026-10-27, merge helper; census in tools/chunkdraw/README.md 11):
 *   CDW_MERGE 256: one TRIANGLELIST draw per two-element display-list node (the list + the strip of a GX display list
 *                  in one vertex buffer; needs CDW_GC and the 0x41C150 clear hook of CDW_MEMO, else ignored);
 *   CDW_CSKIP 512: a vertex/pixel-shader constant upload whose registers already hold the front end's values is not
 *                  issued (the front end would compare and drop every register: the dispatch is the only cost).
 * Both change the D3D9 call stream (fewer calls), not the image: verified by the software render of a recorded frame. */
#define CDW_MERGE 256
#define CDW_CSKIP 512
CDW_GLOBAL uint32_t sa2v_chunkdraw_nd[2];      /* the node table: 0 entries filled, 1 entries taken (both since the last 0x41C150 clear) */
CDW_GLOBAL uint32_t sa2v_chunkdraw_merge[6];   /* 0 merged draws (opaque), 1 nodes merged (buffers built), 2 refused (other prim/stride/decl, create or lock failed), 3 table full, 4 bytes of merged buffers, 5 merged draws (translucent) */
static int cdw_pass;                /* the mesh-set list being drawn: 0 opaque, 1 translucent */
CDW_GLOBAL uint32_t sa2v_chunkdraw_cskip;      /* constant uploads skipped */
#if !defined(__arm__) && !defined(CDW_RESEARCH) && !defined(CDW_CAPTURE_HOSTRT)
extern sa2v_rt *g_rtp __attribute__((weak));
static int cdw_hostrt = -1;   /* host env SA2V_CG_HOSTRT=1 (chunkglue): the harness's runtime outside COM calls, so the
                               * constant skip (bit 512) runs on the host as on the Vita */
#endif
static sa2v_rt *cdw_rt_of(void) {
    sa2v_rt *rt = sa2v_rt_current();
#if !defined(__arm__) && !defined(CDW_RESEARCH) && !defined(CDW_CAPTURE_HOSTRT)
    if (cdw_hostrt < 0) cdw_hostrt = getenv("SA2V_CG_HOSTRT") && atoi(getenv("SA2V_CG_HOSTRT"));
    if (!rt && cdw_hostrt && &g_rtp) rt = g_rtp;
#endif
#if defined(CDW_RESEARCH) || defined(CDW_CAPTURE_HOSTRT)   /* CAPTURE_HOSTRT: the packet build inside the host research harness */
    extern sa2v_rt *g_rtp;
    if (!rt) rt = g_rtp;
#endif
    return rt;
}
/* CDW_CSKIP: uploading n registers from guest address `data` would leave the front end's constant state as it is (the
 * front end compares every register bitwise, as two 64-bit words, and drops the equal ones). Not while tracing or
 * trapped, and only for a source inside the guest window (what the front end's own fast path accepts). */
static int cdw_const_same(const u8 *g, uint32_t kind, uint32_t reg, uint32_t data, uint32_t n) {
    sa2v_rt *rt = cdw_rt_of();
    if (!rt || rt->trace || rt->trapped || !rt->com) return 0;
    sa2v_d3d9 *d = sa2v_d3d9_of(rt);
    const uint32_t lim = kind ? SA2V_GFX_PS_F : SA2V_GFX_VS_F;
    if (!d || !n || reg >= lim || n > lim - reg) return 0;
    if (data < rt->lo || data >= rt->hi || 16u * n > rt->hi - data) return 0;
    SA2V_DLO_FLUSH_OV((int)kind, reg, n, __LINE__);   /* dl_obj: a pending upload of these registers first */
    const float (*regs)[4] = kind ? d->st.psf : d->st.vsf;
    {   /* inline: n x 16 bytes as two 64-bit words per register (newlib's memcmp is a library call and a word loop; the front
         * end's own compare, set_consts_f, does the same); equal bytes <=> equal words, so the answer is memcmp's == 0 */
        const u8 *pa = g + data, *pb = (const u8 *)regs[reg];
        for (uint32_t i = 0; i < n; i++) {
            uint64_t a0, a1, b0, b1;
            memcpy(&a0, pa + 16u * i, 8); memcpy(&a1, pa + 16u * i + 8u, 8); memcpy(&b0, pb + 16u * i, 8); memcpy(&b1, pb + 16u * i + 8u, 8);
            if ((a0 ^ b0) | (a1 ^ b1)) return 0;
        }
    }
    sa2v_chunkdraw_cskip++;
    return 1;
}
static void com(u8 *s, u8 *g, regs *r, uint32_t esp, uint32_t ret, uint32_t self, uint32_t vo, const uint32_t *a, unsigned n) {
#if defined(CDW_RESEARCH)
    const uint64_t sgt0 = cdw_stages ? cyc() : 0;
    const int sgk = !cdw_stages ? SG_OTHER : vo == 0x178u ? SG_VSF : vo == 0x1B4u ? SG_PSF : vo == 0x190u ? SG_STREAM : vo == 0x15Cu ? SG_DECL
                  : vo == 0x144u ? SG_DRAW : vo == 0x104u ? SG_TEX : vo == 0x114u ? SG_SS : SG_OTHER;
    sg_cur = sgk; sg_in_com = 1;
#endif
    int direct = 0;
    CDW_CAP_COM(g, self, vo, ret, esp, a, n);
    cz_com_begin();
    PKC_COM(g, vo, a, n);
#if defined(CDW_RESEARCH)
    pkc_in_com = 1;
#endif
    PF_COM_BEGIN(vo);   /* chunkdraw_prof: the whole call, whichever route */
    if ((sa2v_chunkdraw_mode & CDW_FE) && (sa2v_chunkdraw_mode & CDW_DIRECT) && cdw_fe_call(s, g, r, ret, self, vo, a, n)) direct = 2;
    else if ((sa2v_chunkdraw_mode & CDW_DIRECT) && com_fast(s, g, r, ret, self, vo, a, n)) direct = 2;
    else {
        esp -= 4u * (n + 1u);
        wr32(g + esp, self);
        for (unsigned i = 0; i < n; i++) wr32(g + esp + 4u + 4u * i, a[i]);
        const uint32_t target = rd32(g + rd32(g + self) + vo);
        if (sa2v_chunkdraw_mode & CDW_DCOM) {
            wr32(g + esp - 4u, ret);
            direct = com_direct(s, g, r, esp - 4u, ret, self, target, a, n);
        }
        if (!direct) icall(s, g, r, esp, ret, target, CDW_SELF);
    }
    PF_COM_END(vo);
    cz_com_end(vo);
    CDW_CAP_COM_END(r);
#if defined(CDW_RESEARCH)
    pkc_in_com = 0;
    sg_in_com = 0;
    if (sgt0) { sg[sgk].calls++; sg[sgk].total += cyc() - sgt0; sg[sgk].direct += (uint64_t)direct; }
#endif
}

/* guest 0x0042BE10 (eax -> the model's vertex attribute list, entries of 16 bytes ending with type FFh; plain `ret`):
 * [0x1A55830] = 0; per entry: slot = [0x174B368 + 4 * type], k = (3 * slot - 1Bh) * 4: [0x1933F18 + k] = data,
 * [+1C] = byte format, [+20] = word count; for type 3 (colour?) the flags word [entry+4] is checked and updated
 * (bit 100h: scanned; bit 200h: some colour byte [+3 of each 4-byte entry] is not FFh -> [0x1A55830] = 1).
 * Registers: EAX/ECX/EDX/ESI/EDI as the guest leaves them are not needed by 0x42BED0 (it reloads them). */
static void cdw_42be10(u8 *g, uint32_t eax) {
    wr8(g + 0x01A55830u, 0);
    if (rd8(g + eax) == 0xFFu) return;
    eax += 4;
    do {
        const uint32_t slot = rd32(g + 0x0174B368u + 4u * rd8(g + eax - 4));
        const uint32_t k = (3u * slot - 0x1Bu) * 4u;
        const uint32_t dl = rd8(g + eax - 3), si = rd16(g + eax - 2), di = rd32(g + eax + 4);
        wr32(g + 0x01933F18u + k, di);
        wr32(g + 0x01933F1Cu + k, dl);
        wr32(g + 0x01933F20u + k, si);
        if (rd8(g + eax - 4) == 3) {
            uint32_t fl = rd32(g + eax);
            if (fl & 0x100u) {
                if (fl & 0x200u) wr8(g + 0x01A55830u, 1);
            } else {
                uint8_t cl = (uint8_t)(rd16(g + eax - 2) >> 2);
                uint32_t p = rd32(g + eax + 4);
                if (cl) {
                    p += 3;
                    for (;;) {
                        if (rd8(g + p) != 0xFFu) { fl |= 0x200u; wr32(g + eax, fl); wr8(g + 0x01A55830u, 1); break; }
                        p += 4;
                        if (!--cl) break;
                    }
                }
                wr32(g + eax, rd32(g + eax) | 0x100u);
            }
        }
        eax += 0x10u;
    } while (rd8(g + eax - 4) != 0xFFu);
}

/* the memory-only handlers of 0x42BDB0's table (cdecl (value, diff); they read only [esp+4]) */
static int cdw_handler_native(u8 *g, uint32_t st, uint32_t v) {
    switch (st) {
    case 0: {   /* 0x42BBE0 */
        const uint32_t idx = rd32(g + 0x0174B368u + 4u * ((v >> 16) & 0xFFu));
        const uint32_t k = (idx * 5u - 0x2Du) * 2u * 2u;     /* lea eax,[edx+edx*4-2Dh]; add eax,eax; then [eax+eax+..] / add eax,eax */
        wr32(g + 0x0174F608u + k, idx);
        wr32(g + 0x0174F60Cu + k, rd32(g + 0x0174B3E8u + 4u * ((v >> 12) & 0xFu)));
        wr32(g + 0x0174F604u + k, 0);
        wr32(g + 0x0174F610u + k, rd32(g + 0x0174B40Cu + 4u * ((v >> 8) & 0xFu)));
        wr8(g + 0x0174F614u + k, (uint8_t)v);
        return 1;
    }
    case 1:     /* 0x42B700 */
        for (uint32_t a = 0x0174F5D0u; a <= 0x0174F5FCu; a += 4) wr32(g + a, 0);
        wr32(g + 0x0174F5D0u, (v >> 2) & 3u); wr32(g + 0x0174F5D4u, (v >> 4) & 3u);
        wr32(g + 0x0174F5D8u, (v >> 6) & 3u); wr32(g + 0x0174F5E0u, (v >> 10) & 3u);
        wr8(g + 0x0174F818u, 1);
        return 1;
    case 6:     /* 0x42BB50 */
        wr8(g + 0x01934744u, (uint8_t)(v >> 24)); wr8(g + 0x01934745u, (uint8_t)(v >> 16));
        wr8(g + 0x01934746u, (uint8_t)(v >> 8)); wr8(g + 0x01934747u, (uint8_t)v);
        return 1;
    case 7:     /* 0x42BB80 */
        wr8(g + 0x01934748u, (uint8_t)(v >> 24)); wr8(g + 0x01934749u, (uint8_t)(v >> 16));
        wr8(g + 0x0193474Au, (uint8_t)(v >> 8)); wr8(g + 0x0193474Bu, (uint8_t)v);
        return 1;
    default: return 0;
    }
}
static const uint32_t cdw_handler_va[4] = {0x42BBE0u, 0x42B700u, 0x42BB50u, 0x42BB80u};

gfn sub_41b1f0;
/* the device wrapper's 0x868310 (SetTexture with the cache [dev + 4*stage + F8h], vertex samplers >= 101h at
 * [dev + 4*stage - 38Ch]); tex != 0 */
static void cdw_868310(u8 *s, u8 *g, regs *r, uint32_t esp, uint32_t dev, uint32_t stage, uint32_t tex) {
    const uint32_t p = rd32(g + tex + 0x0Cu);
    const uint32_t ca = dev + 4u * stage + (stage >= 0x101u ? 0xFFFFFC74u : 0xF8u);
    if (!(rd8(g + dev + 0x374u) && rd32(g + ca) == p)) {
        const uint32_t a[2] = {stage, p};
        com(s, g, r, esp, stage >= 0x101u ? 0x00868342u : 0x0086836Du, rd32(g + dev + 0x38u), 0x104u, a, 2);
    }
    if (__builtin_expect(CDW_LP_REC(), 0)) CDW_LP_NOTE(0x104u, stage, 0, p, 1u, ca, p);   /* recording: the call, made or not */
    wr32(g + ca, p);
}
/* the device wrapper's 0x868280 (SetSamplerState(stage, {6,5,7,1,2,3,4}[i], v) with the cache
 * [dev + (7*stage + i)*4 + 138h]) */
static void cdw_868280(u8 *s, u8 *g, regs *r, uint32_t esp, uint32_t dev, uint32_t stage, uint32_t i, uint32_t v) {
    static const uint32_t type[7] = {6, 5, 7, 1, 2, 3, 4};
#if defined(CDW_RESEARCH)
    if (cdw_fault && !--cdw_fault) v ^= 1u;
#endif
    const uint32_t ca = dev + (7u * stage + i) * 4u + 0x138u;
    if (!(rd8(g + dev + 0x374u) && rd32(g + ca) == v)) {
        const uint32_t a[3] = {stage, type[i], v};
        com(s, g, r, esp, 0x008682F2u, rd32(g + dev + 0x38u), 0x114u, a, 3);
    }
    if (__builtin_expect(CDW_LP_REC(), 0)) CDW_LP_NOTE(0x114u, stage, type[i], v, 1u, ca, v);
    wr32(g + ca, v);
}
/* the device wrapper's 0x867540 (thiscall (pixel, stage, tex, states[7]), ret 10h): texture + 7 sampler states */
static void cdw_867540(u8 *s, u8 *g, regs *r, uint32_t esp, uint32_t dev, uint32_t a1, uint32_t a2, uint32_t tex, uint32_t st) {
    const uint32_t stage = a1 ? a2 : a2 + 0x101u;
    if (!tex) {
        const uint32_t a[2] = {stage, 0};
        com(s, g, r, esp, 0x00867603u, rd32(g + dev + 0x38u), 0x104u, a, 2);
        if (__builtin_expect(CDW_LP_REC(), 0)) CDW_LP_NOTE(0x104u, stage, 0, 0, 3u, dev + 4u * stage + (stage >= 0x101u ? 0xFFFFFC74u : 0xF8u), 0);
        wr32(g + dev + 4u * stage + (stage >= 0x101u ? 0xFFFFFC74u : 0xF8u), 0);
        return;
    }
    cdw_868310(s, g, r, esp, dev, stage, tex);
    const uint32_t t1 = rd32(g + 0x0174C1CCu), t2 = rd32(g + 0x0174C1C0u);
    cdw_868280(s, g, r, esp, dev, stage, 0, rd32(g + t1 + 8u * rd32(g + st) + 4u));
    cdw_868280(s, g, r, esp, dev, stage, 1, rd32(g + t1 + 8u * rd32(g + st + 4u) + 4u));
    cdw_868280(s, g, r, esp, dev, stage, 2, rd32(g + t1 + 8u * rd32(g + st + 8u) + 4u));
    cdw_868280(s, g, r, esp, dev, stage, 3, rd32(g + t2 + 8u * rd32(g + st + 0x0Cu) + 4u));
    cdw_868280(s, g, r, esp, dev, stage, 4, rd32(g + t2 + 8u * rd32(g + st + 0x10u) + 4u));
    cdw_868280(s, g, r, esp, dev, stage, 5, rd32(g + t2 + 8u * rd32(g + st + 0x14u) + 4u));
    cdw_868280(s, g, r, esp, dev, stage, 6, rd32(g + st + 0x18u));
}
/* the device wrapper's method +ECh: natively when it is 0x867540, else through the guest (callee pops 4 args) */
static void cdw_set_texture(u8 *s, u8 *g, regs *r, uint32_t esp, uint32_t ret, uint32_t a1, uint32_t a2, uint32_t tex, uint32_t st) {
    const uint32_t dev = rd32(g + 0x01A557C0u), m = rd32(g + rd32(g + dev) + 0xECu);
    if (m == 0x00867540u) { cdw_867540(s, g, r, esp - 0x40u, dev, a1, a2, tex, st); return; }
    esp -= 16; wr32(g + esp, a1); wr32(g + esp + 4, a2); wr32(g + esp + 8, tex); wr32(g + esp + 12, st);
    r->ecx = dev;
    icall(s, g, r, esp, ret, m, CDW_SELF);
}
/* guest 0x004243F0 (edx = texture wrapper or 0; [0x1A5579C] read at entry) */
static void cdw_4243f0(u8 *s, u8 *g, regs *r, uint32_t esp, uint32_t tex, uint32_t caller_ret) {
    const uint32_t old79c = rd32(g + 0x01A5579Cu);
    uint32_t v = rd32(g + 0x01AF1960u);
    const uint32_t before = v;
    if (tex) {
        const uint32_t loc = esp - 0x40u;                 /* the guest's 7 sampler-state locals */
        for (int i = 0; i < 6; i++) wr32(g + loc + 4u * i, 2);
        wr32(g + loc + 24u, 0);
        cdw_set_texture(s, g, r, loc, 0x0042443Eu, 1, 1, tex, loc);
        v = rd32(g + 0x01AF1960u) | 4u;
    } else v &= ~4u;
    wr32(g + 0x01AF1960u, v);
    if (before == v) return;
    r->eax = old79c; dcall(s, g, r, esp - 0x60u, caller_ret, sub_41b1f0, 0x41B1F0u);   /* rv1215e: single 0x41B1F0(old79c) skips dead intermediate shader 1 bind */
}
/* guest 0x0041FA60 (edi -> material {tex, 4 blend/filter keys, ?, tex index at +18h}; cdecl (arg)) */
static void cdw_41fa60(u8 *s, u8 *g, regs *r, uint32_t esp, uint32_t mat, uint32_t arg) {
    const uint8_t ov = rd8(g + 0x01A557A4u);
    const uint32_t ebx = rd32(g + mat);
    const uint32_t k1 = (ov & 1) ? rd32(g + 0x01A557A8u) : rd32(g + mat + 4u);
    const uint32_t k2 = (ov & 2) ? rd32(g + 0x01A557ACu) : rd32(g + mat + 8u);
    const uint32_t k3 = (ov & 4) ? rd32(g + 0x01A557B0u) : rd32(g + mat + 0x0Cu);
    const uint32_t k4 = (ov & 8) ? rd32(g + 0x01A557B4u) : rd32(g + mat + 0x10u);
    const uint32_t rs = rd32(g + 0x01A557BCu);
    uint32_t v;
    if ((int32_t)arg > 1) {
        wr32(g + rs + 0x62Cu, 3); wr32(g + rs + 0x638u, 0); v = 3;
    } else {
        v = 0; for (uint32_t i = 0; i < 3; i++) if (rd32(g + 0x0174BC40u + 8u * i) == k1) { v = rd32(g + 0x0174BC44u + 8u * i); break; }
        wr32(g + rs + 0x62Cu, v);
        v = 0; for (uint32_t i = 0; i < 3; i++) if (rd32(g + 0x0174BC40u + 8u * i) == k2) { v = rd32(g + 0x0174BC44u + 8u * i); break; }
    }
    wr32(g + rs + 0x630u, v);
    v = 0; for (uint32_t i = 0; i < 6; i++) if (rd32(g + 0x0174BC58u + 8u * i) == k3) { v = rd32(g + 0x0174BC5Cu + 8u * i); break; }
    wr32(g + rs + 0x620u, v);
    v = 0; for (uint32_t i = 0; i < 6; i++) if (rd32(g + 0x0174BC58u + 8u * i) == k4) { v = rd32(g + 0x0174BC5Cu + 8u * i); break; }
    wr32(g + rs + 0x624u, v);
    wr32(g + rs + 0x63Cu, ebx);
    cdw_set_texture(s, g, r, esp, 0x0041FB66u, 1, arg, ebx, rs + 0x620u);
    const uint32_t ti = rd32(g + mat + 0x18u);
    if (ti == 0xFFFFFFFFu) {
        const uint32_t old79c = rd32(g + 0x01A5579Cu), o = rd32(g + 0x01AF1960u), n = o & ~4u;
        wr32(g + 0x01AF1960u, n);
        if (o != n) {
            r->eax = 1;      dcall(s, g, r, esp - 0x20u, 0x0041FBE5u, sub_41b1f0, 0x41B1F0u);
            r->eax = old79c; dcall(s, g, r, esp - 0x20u, 0x0041FBECu, sub_41b1f0, 0x41B1F0u);
        }
        return;
    }
    const uint32_t tl = rd32(g + 0x01A55790u);
    cdw_4243f0(s, g, r, esp - 0x20u, tl ? rd32(g + tl + 4u * ti) : 0, tl ? 0x0041FB82u : 0x0041FBBDu);
}
/* ---- chunkdraw bit CDW_TEXPF 16384 (round 14, 2026-10-28; loads and prefetches only, no semantic effect): the state-8
 * texture chain entry -> tex -> tx -> w (+ the second texture tl[ti] -> tex2) is four to six DEPENDENT loads into heap
 * objects, each a cold line on the Vita (the chain phase is ~2 us per state-8 change there, README 13). Bit 32's
 * look-ahead walked the next set's chain step by step (still dependent, five out-of-line calls per set: +0.3 ms). This bit
 * predicts instead: a 16 KB table keyed by the entry address remembers the addresses the chain reached last time, and on
 * the next state-8 change of that entry all of those lines are prefetched at once (independent, so the misses overlap),
 * then the unchanged code walks the chain as before. A stale prediction only prefetches a useless line. With bit 8192 it
 * also prefetches the mesh set's keyed side-table entry before the state-list walk (its address is known from the key). */
#define CDW_TEXPF 16384
static struct cdw_tp { uint32_t ent, tex, tx, w, t2a, tex2, pad[2]; } cdw_tp[512] __attribute__((aligned(32)));   /* 32 B x 512 = 16 KB */
static inline uint32_t cdw_tp_slot(uint32_t ent) { return ((ent >> 2) * 2654435761u) >> 23; }   /* 9 bits */
static __attribute__((noinline)) void cdw_tp_pf(const u8 *g, uint32_t ent) {
    const struct cdw_tp *e = &cdw_tp[cdw_tp_slot(ent)];
    if (e->ent != ent) return;
    PF(g + e->tex + 8u); PF(g + e->tx + 0x1Cu); PF(g + e->tx + 0x20u); PF(g + e->w + 0x0Cu);
    if (e->t2a) { PF(g + e->t2a); PF(g + e->tex2 + 0x0Cu); }
}
static __attribute__((noinline)) void cdw_tp_put(const u8 *g, uint32_t ent, uint32_t tex, uint32_t tx, uint32_t f) {   /* after the chain: its lines are in the cache */
    struct cdw_tp *e = &cdw_tp[cdw_tp_slot(ent)];
    e->ent = ent; e->tex = tex; e->tx = tx; e->w = rd32(g + tx + 0x20u); e->t2a = 0; e->tex2 = 0;
    const uint32_t tl = rd32(g + 0x01A55790u), ti = (f & 0x8000u) ? rd32(g + tex + 8u) : 0xFFFFFFFFu;
    if (tl && ti != 0xFFFFFFFFu) { e->t2a = tl + 4u * ti; e->tex2 = rd32(g + e->t2a); }
}
/* state 8, guest 0x0042BC40 -> 0x0042D6D0 (the texture of a GC mesh set) */
static void cdw_texture(u8 *s, u8 *g, regs *r, uint32_t esp, uint32_t v) {
    const uint32_t a = (v >> 13) & 3u, edi = (v >> 16) & 3u, ebx = (v >> 18) & 3u, idx = v & 0x1FFFu;
    const uint32_t ent = rd32(g + rd32(g + rd32(g + 0x02670544u) + 0x20u)) + 12u * idx;
    const int tpf = (sa2v_chunkdraw_mode & CDW_TEXPF) != 0;
    if (tpf) cdw_tp_pf(g, ent);
    const uint32_t tex = rd32(g + ent + 8u);
    const uint32_t tx = rd32(g + tex + 0x0Cu), f = rd32(g + tx + 0x1Cu);
    wr32(g + 0x01A55840u, tx + 4u);
    wr32(g + 0x01934880u, (f & 0x8000u) ? rd32(g + tex + 8u) : 0xFFFFFFFFu);
    wr32(g + 0x01934874u, 1); wr32(g + 0x01934878u, 1);
    wr32(g + 0x01934868u, rd32(g + tx + 0x20u));
    wr32(g + 0x01934870u, edi);
    wr32(g + 0x0193486Cu, ebx);
    wr32(g + 0x0193487Cu, (f >> 31) ? 1u : 0u);
    cdw_41fa60(s, g, r, esp, 0x01934868u, rd32(g + 0x0174B310u + 4u * a));
    if (tpf) cdw_tp_put(g, ent, tex, tx, f);
}

gfn sub_41f620, sub_420480, sub_424480;
/* the device wrapper's 0x866E80 (thiscall (kind, reg, data, nfloats), ret 10h; tail-jumps into the COM method, so the
 * COM call returns to 0x866E80's caller): kind 0 SetVertexShaderConstantF, 1 SetPixelShaderConstantF, nfloats rounded
 * up to whole registers; other kinds nothing */
static int cdw_route_in;   /* chunkglue route (sa2v_cdw_route_*) in progress */
#if !defined(CDW_CAPTURE) && !defined(CDW_RESEARCH) && !defined(CDW_CAPTURE_HOSTRT)
#  define RQ_ON 1
/* the front end when cdw_const_same's own preconditions hold (what the skip tests, so a memo only stands in where the old path would have skipped) */
static inline sa2v_d3d9 *rq_fe(void) {
    sa2v_rt *rt = cdw_rt_of();
    if (!rt || rt->trace || rt->trapped || !rt->com) return NULL;
    return sa2v_d3d9_of(rt);
}
/* rq_stat: per-call-site counters of one upload (key = the guest return address it was issued for, or 0xD00000 + reg for 0x866DE0's) */
typedef struct { sa2v_rq_site *site; sa2v_d3d9 *d; uint32_t rep0; } rq_ctx;
static inline void rq_pre(rq_ctx *c, uint32_t key, uint32_t kind, uint32_t n) {
    c->site = NULL; c->d = NULL; c->rep0 = 0;
    if (__builtin_expect(sa2v_rq_stat, 0)) { c->site = sa2v_rq_site_at(key, kind); if (c->site) { c->site->calls++; c->site->regs += n; } RQ_N(RQN_CS_CALLS); }
}
static inline void rq_skipped(rq_ctx *c) { if (c->site) { c->site->skip++; RQ_N(RQN_CS_SAME); } }
static inline void rq_pass0(rq_ctx *c) {
    if (!c->site) return;
    c->site->pass++; sa2v_rt *rt = cdw_rt_of(); c->d = rt ? sa2v_d3d9_of(rt) : NULL; c->rep0 = c->d ? c->d->stats.setk[5][1] : 0;
}
static inline void rq_pass1(rq_ctx *c) { if (c->site && c->d && c->d->stats.setk[5][1] != c->rep0) c->site->repeat++; }
#else
#  define RQ_ON 0
#endif
int sa2v_cm_fe_primed(const u8 *g, const sa2v_d3d9 *d);   /* sa2v_chaomesh.c (neon27d): the COM constant methods resolved, own-core eligible */
static unsigned cdw_cc_last;   /* chunkglue: the condition codes of the last 0x4241E0 FCOMP (C0 0100h = less, C3 4000h, C2 0400h) */
#if RQ_ON
/* neon27f: a CHANGING constant upload of the wrapper calls goes straight to the front end (after CDW_CSKIP's skip, in place of the COM
 * call): the same conditions as sa2v_chaomesh.c cm_wr_direct (front-end methods resolved and own-core eligible, no trace / trap / clock / after
 * hook, ps_3_0 range). 1 = done (EAX = D3D_OK as the method answers), 0 = take the COM route. */
static inline sa2v_d3d9 *cdw_fe_ready_dev(const u8 *g, uint32_t dev) {
    if ((sa2v_chunkdraw_mode & CDW_DIRECT) == 0 || sa2v_rq_stat) return NULL;
    sa2v_d3d9 *const d_ = sa2v_d3d9_nce_dev;
    if (!d_ || !d_->post_dev || sa2v_glue_clock || sa2v_com_unlocked_off) return NULL;
    const sa2v_rt *const rt_ = d_->rt;
    if (!rt_ || (rt_->trapped | rt_->trace) || d_->be.on_call) return NULL;
    if (dev < rt_->lo || dev + 0x40u > rt_->hi || rd32(g + dev + 0x38u) != d_->post_dev) return NULL;
    if (!sa2v_cm_fe_primed(g, d_)) return NULL;
    return d_;
}
static inline void cdw_vs1_fast(sa2v_d3d9 *d_, uint32_t reg, const uint32_t *src4) {
#if defined(__ARM_NEON)
    const uint32x4_t diff = veorq_u32(vld1q_u32(src4), vld1q_u32((const uint32_t *)(const void *)d_->st.vsf[reg]));
    const uint32x2_t o = vorr_u32(vget_low_u32(diff), vget_high_u32(diff));
    if (__builtin_expect((vget_lane_u32(o, 0) | vget_lane_u32(o, 1)) == 0u, 1)) return;
#else
    if (__builtin_expect(memcmp(d_->st.vsf[reg], src4, 16u) == 0, 1)) return;
#endif
    sa2v_d3d9_fe_set_consts_host(d_, 0, reg, src4, 1u);
}
static inline void cdw_4241e0_fast(u8 *g, sa2v_d3d9 *d_, uint32_t rs, uint32_t slot,
                                   uint32_t a1, uint32_t a2, uint32_t a3, uint32_t a5, uint32_t a6, const uint32_t vec[4]) {
    wr32(g + rs + 0x258u + 4u * slot, a3);
    wr32(g + rs + 0x288u + 4u * slot, a1);
    cdw_vs1_fast(d_, slot + 0x28u, (const uint32_t *)(const void *)(g + rs + 0x258u + 4u * slot));
    cdw_vs1_fast(d_, slot + 0x34u, (const uint32_t *)(const void *)(g + rs + 0x288u + 4u * slot));
    float x, y; uint32_t xb = rd32(g + 0x0165DFD4u); memcpy(&x, &xb, 4); memcpy(&y, &a1, 4);
    cdw_cc_last = __builtin_isunordered(x, y) ? 0x4500u : x < y ? 0x0100u : x > y ? 0u : 0x4000u;
    if (!(x < y)) return;
    wr32(g + rs + 0x268u + 4u * slot, a2);
    wr32(g + rs + 0x278u + 4u * slot, a5);
    wr32(g + rs + 0x298u + 4u * slot, a6);
    for (uint32_t k = 0; k < 4u; k++) wr32(g + rs + 0x2A8u + 16u * slot + 4u * k, vec[k]);
    cdw_vs1_fast(d_, slot + 0x2Cu, (const uint32_t *)(const void *)(g + rs + 0x268u + 4u * slot));
    cdw_vs1_fast(d_, slot + 0x30u, (const uint32_t *)(const void *)(g + rs + 0x278u + 4u * slot));
    cdw_vs1_fast(d_, slot + 0x38u, (const uint32_t *)(const void *)(g + rs + 0x298u + 4u * slot));
    for (uint32_t k = 0; k < 4u; k++)
        cdw_vs1_fast(d_, 4u * slot + 0x46u + k, (const uint32_t *)(const void *)(g + rs + 0x2A8u + 16u * slot + 4u * k));
}
static inline int cdw_fe_direct(u8 *g, uint32_t dev, uint32_t kind, uint32_t reg, uint32_t data, uint32_t n) {
    if ((sa2v_chunkdraw_mode & CDW_DIRECT) == 0 || sa2v_rq_stat) return 0;
    sa2v_d3d9 *const d_ = sa2v_d3d9_nce_dev;
    if (!d_ || !d_->post_dev || sa2v_glue_clock || sa2v_com_unlocked_off) return 0;
    const sa2v_rt *const rt_ = d_->rt;
    const uint32_t lim_ = kind ? 224u : SA2V_GFX_VS_F;
    if (!rt_ || (rt_->trapped | rt_->trace) || d_->be.on_call) return 0;
    if (dev < rt_->lo || dev + 0x40u > rt_->hi || rd32(g + dev + 0x38u) != d_->post_dev) return 0;
    if (!n || reg >= lim_ || n > lim_ - reg || data < rt_->lo || data >= rt_->hi || 16u * n > rt_->hi - data) return 0;
    if (!sa2v_cm_fe_primed(g, d_)) return 0;
    return sa2v_d3d9_fe_set_consts_host(d_, (int)kind, reg, g + data, n) == 0;
}
#endif
static void cdw_866e80(u8 *s, u8 *g, regs *r, uint32_t esp, uint32_t ret, uint32_t dev, uint32_t kind, uint32_t reg,
                       uint32_t data, int32_t nf) {
    if (kind > 1) return;
    const int32_t n = nf / 4 + (nf % 4 != 0);    /* the guest's: (nf + bias) >> 2, + 1 when nf % 4 != 0 */
    { extern uint32_t sa2v_d3d9_l7c_cap __attribute__((weak)); void sa2v_d3d9_l7c_note(int ps, uint32_t start, uint32_t count) __attribute__((weak));   /* NCE l730 cache: every upload of a recorded leaf execution, made or skipped */
      if (__builtin_expect(&sa2v_d3d9_l7c_cap && sa2v_d3d9_l7c_cap != 0, 0)) sa2v_d3d9_l7c_note((int)kind, reg, (uint32_t)n); }
    /* a skipped upload: in the route EAX is what the call would have returned, D3D_OK (the front end's answer for a valid
     * register range, which cdw_const_same checks); without this a 0x4241E0 whose uploads were all skipped left EAX = the
     * slot (Vita verify job 21056: 861 of 353594, host with SA2V_CG_HOSTRT=1: 1618 of 595292) */
#if RQ_ON
    rq_ctx qc; rq_pre(&qc, ret, kind, (uint32_t)n);
#endif
    if ((sa2v_chunkdraw_mode & CDW_CSKIP) && cdw_const_same(g, kind, reg, data, (uint32_t)n)) {
#if RQ_ON
        rq_skipped(&qc);
#endif
        if (cdw_route_in) r->eax = 0; return; }
#if RQ_ON
    if (cdw_fe_direct(g, dev, kind, reg, data, (uint32_t)n)) { r->eax = 0; return; }
#endif
    const uint32_t a[3] = {reg, data, (uint32_t)n};
#if RQ_ON
    rq_pass0(&qc);
#endif
    com(s, g, r, esp, ret, rd32(g + dev + 0x38u), kind ? 0x1B4u : 0x178u, a, 3);
#if RQ_ON
    rq_pass1(&qc);
#endif
}
/* the device wrapper's 0x866DE0 (thiscall (kind, reg, data), ret 0Ch): 4 registers, kind 0 VS / 1 PS */
static void cdw_866de0(u8 *s, u8 *g, regs *r, uint32_t esp, uint32_t dev, uint32_t kind, uint32_t reg, uint32_t data) {
    if (kind > 1) return;
#if RQ_ON
    rq_ctx qc; rq_pre(&qc, 0xD00000u + reg, kind, 4u);
#endif
    if ((sa2v_chunkdraw_mode & CDW_CSKIP) && cdw_const_same(g, kind, reg, data, 4u)) {
#if RQ_ON
        rq_skipped(&qc);
#endif
        return; }
#if RQ_ON
    if (cdw_fe_direct(g, dev, kind, reg, data, 4u)) { r->eax = 0; return; }
#endif
    const uint32_t a[3] = {reg, data, 4};
#if RQ_ON
    rq_pass0(&qc);
#endif
    com(s, g, r, esp, kind ? 0x00866E24u : 0x00866E02u, rd32(g + dev + 0x38u), kind ? 0x1B4u : 0x178u, a, 3);
#if RQ_ON
    rq_pass1(&qc);
#endif
}
#if !defined(CDW_CAPTURE)
/* land-elim (sa2v_landfold.c): the wrapper's 4-register constant call and the FE constant read for its verify mode */
void sa2v_lf_consts4(u8 *s, u8 *g, uint32_t esp, uint32_t kind, uint32_t reg, uint32_t data) {
    regs r; get_regs(s, &r);
    cdw_866de0(s, g, &r, esp, rd32(g + 0x01A557C0u), kind, reg, data);
    put_regs(s, &r);
}
/* nl_chain (sa2v_landfold.c): the front end when sa2v_lf_consts4's three calls would all go straight to the front end's constant
 * methods: com_fast's conditions (CDW_DIRECT; the inner device's +178h / +1B4h resolved to m_SetVertex/PixelShaderConstantF, the
 * object live, its vtable entries unchanged, no trap / trace / glue clock, own-core: unlocked-eligible) and no `after` hook (the host
 * harness's recorder has one: host env SA2V_NLC_AFTER=1 accepts it, as dl_obj's SA2V_DL_OBJ_AFTER). The front end compares every
 * register, so CSKIP's skip is implied. NULL = use sa2v_lf_consts4. The uploads then come from host memory (sa2v_d3d9_fe_set_consts_host,
 * as dl_obj's flush). */
int sa2v_d3d9_is_consts_fn(sa2v_com_fn fn, int ps);
uint32_t sa2v_lf_fe_why[8];   /* nl_chain direct-route refusals: 0 mode, 1 no rt/com, 2 vtable/slot, 3 not the constant method, 4 object, 5 trap/trace/clock, 6 after hook, 7 own-core lock */
void *sa2v_lf_fe_direct(u8 *g) {
    if (!(sa2v_chunkdraw_mode & CDW_DIRECT)) { sa2v_lf_fe_why[0]++; return NULL; }
#if !defined(__arm__)
    static int after_ok = -1; if (after_ok < 0) after_ok = getenv("SA2V_NLC_AFTER") && atoi(getenv("SA2V_NLC_AFTER"));
#else
    enum { after_ok = 0 };
#endif
    static struct { uint32_t pass, dev, self; sa2v_rt *rt; sa2v_d3d9 *d; } PC;
    const uint32_t pass = rd32(g + 0x0174B03Cu), dev = rd32(g + 0x01A557C0u);
    if (__builtin_expect(PC.d && PC.pass == pass && PC.dev == dev &&
        !(PC.rt->trapped | PC.rt->trace) && !sa2v_glue_clock && !sa2v_com_unlocked_off &&
        rd32(g + dev + 0x38u) == PC.self && rd32(g + PC.self + 4u) == SA2V_COM_TAG, 1)) {
        return PC.d;
    }
    sa2v_rt *rt = cdw_rt_of();   /* (host: the harness runtime with SA2V_CG_HOSTRT=1, as CDW_CSKIP) */
    sa2v_com *c = rt ? (sa2v_com *)rt->com : NULL;
    if (!c) { sa2v_lf_fe_why[1]++; return NULL; }
    if ((rt->trapped | rt->trace) || sa2v_glue_clock) { sa2v_lf_fe_why[5]++; return NULL; }
    if (dev < rt->lo || dev + 0x40u > rt->hi) { sa2v_lf_fe_why[2]++; return NULL; }
    const uint32_t self = rd32(g + dev + 0x38u);
    if (self < rt->lo || self + 8u > rt->hi) { sa2v_lf_fe_why[2]++; return NULL; }
    const uint32_t vt = rd32(g + self);
    if (vt < rt->lo || vt + 0x1B8u > rt->hi) { sa2v_lf_fe_why[2]++; return NULL; }
    static struct { uint32_t self, vt, t0, t1; sa2v_com_obj *o; struct sa2v_com_fast *f0, *f1; } K;   /* resolved once per (object, vtable, entries) */
    const uint32_t t0 = rd32(g + vt + 0x178u), t1 = rd32(g + vt + 0x1B4u);
    if (!(K.o && K.self == self && K.vt == vt && K.t0 == t0 && K.t1 == t1)) {
        K.o = NULL;
        const uint32_t i0 = t0 - SA2V_COM_BASE, i1 = t1 - SA2V_COM_BASE;
        if (i0 >= SA2V_COM_END - SA2V_COM_BASE || i1 >= SA2V_COM_END - SA2V_COM_BASE || ((i0 | i1) & (SA2V_COM_STRIDE - 1u))) { sa2v_lf_fe_why[2]++; return NULL; }
        const unsigned ty0 = i0 / SA2V_COM_STRIDE / SA2V_COM_SLOTS, ty1 = i1 / SA2V_COM_STRIDE / SA2V_COM_SLOTS;
        struct sa2v_com_fast *f0 = &c->fast[0][0] + i0 / SA2V_COM_STRIDE, *f1 = &c->fast[0][0] + i1 / SA2V_COM_STRIDE;
        if (ty0 != ty1 || !sa2v_d3d9_is_consts_fn(f0->fn, 0) || !sa2v_d3d9_is_consts_fn(f1->fn, 1)) { sa2v_lf_fe_why[3]++; return NULL; }
        const uint32_t off = self - c->obj_base, oi = off / SA2V_COM_OBJ_STRIDE;
        if ((off & (SA2V_COM_OBJ_STRIDE - 1u)) || oi >= c->nobjs || c->objs[oi].type != ty0) { sa2v_lf_fe_why[4]++; return NULL; }
        K.self = self; K.vt = vt; K.t0 = t0; K.t1 = t1; K.o = &c->objs[oi]; K.f0 = f0; K.f1 = f1;
    }
    if (!K.o->live || rd32(g + self + 4u) != SA2V_COM_TAG) { sa2v_lf_fe_why[4]++; return NULL; }
    if (c->after[K.o->type] && !after_ok) { sa2v_lf_fe_why[6]++; return NULL; }
    if (rt->hooks.rt_enter != NULL && (!K.f0->unlocked || !K.f1->unlocked || sa2v_com_unlocked_off)) { sa2v_lf_fe_why[7]++; return NULL; }
    sa2v_d3d9 *d = sa2v_d3d9_of(rt);
    if (d && !c->after[K.o->type]) { PC.pass = pass; PC.dev = dev; PC.self = self; PC.rt = rt; PC.d = d; }
    return d;   /* the device the methods use (DEV) */
}
void sa2v_lf_fe_set3(void *dv, const float *A, const float *B) {
    extern void sa2v_dlo_drop(void) __attribute__((weak));
    if (&sa2v_dlo_drop) sa2v_dlo_drop();
    sa2v_d3d9 *d = (sa2v_d3d9 *)dv;
    sa2v_d3d9_fe_set_consts_host(d, 0, 0, A, 4);        /* VS c0-3 */
    sa2v_d3d9_fe_set_consts_host(d, 1, 0x64u, A, 4);    /* PS c100-103 */
    sa2v_d3d9_fe_set_consts_host(d, 0, 0x0Cu, B, 4);    /* VS c12-15 */
}
int sa2v_lf_fe_consts(int ps, uint32_t reg, float out[16]) {
    sa2v_rt *rt = cdw_rt_of(); sa2v_d3d9 *d = rt ? sa2v_d3d9_of(rt) : NULL;
    if (!d || reg + 4u > (ps ? (uint32_t)SA2V_GFX_PS_F : (uint32_t)SA2V_GFX_VS_F)) return 0;
    SA2V_DLO_FLUSH(__LINE__);
    memcpy(out, ps ? d->st.psf[reg] : d->st.vsf[reg], 64);
    return 1;
}
/* land_mgr (sa2v_landfold.c): front-end draw count (vertex-buffer + UP draws) for its no-draw-in-between check */
uint32_t sa2v_lm_draws_now(void) {
    sa2v_rt *rt = cdw_rt_of(); sa2v_d3d9 *d = rt ? sa2v_d3d9_of(rt) : NULL;
    return d ? d->stats.draws + d->stats.draws_up : 0u;
}
#endif
static int cdw_dev_is(const u8 *g, uint32_t vo, uint32_t va) {
    const uint32_t dev = rd32(g + 0x01A557C0u);
    return rd32(g + rd32(g + dev) + vo) == va;
}

/* CDW_DIRECT (round 8, 2026-10-27): guest 0x0041F620 (per-light constants; cdecl (a1, a2, a3, a4 -> 4 floats, a5),
 * eax = light slot, edx = [0x174B360], cl = the low byte of a4) and its callee 0x004241E0 (stdcall, 6 args, eax = slot),
 * disassembled 2026-10-27: nothing but float copies (fld/fst of 1.0, [0x8AF004], [0x165DFD4], the four floats at a4,
 * and the frame's own slots) into 0x41F620's frame F = E - 18h and the render-state struct rs = [0x1A557BC], and
 * one-register SetVertexShaderConstantF uploads through the wrapper's +F8h (0x866E80, kind 0, 1 float = 1 register
 * whose other lanes are the neighbouring rs floats), in this order per 0x4241E0(slot s): rs[258h+4s] = a3,
 * rs[288h+4s] = a1, upload(c[s+28h] <- rs+258h+4s), upload(c[s+34h] <- rs+288h+4s); then only when [0x165DFD4] < a1
 * (fcomp ordered less; equal, greater or unordered skip): rs[268h+4s] = a2, rs[278h+4s] = a5, rs[298h+4s] = a6,
 * rs[2A8h+16s .. 2B4h+16s] = the four floats a4 points to, upload(c[s+2Ch] <- rs+268h+4s), (c[s+30h] <- rs+278h+4s),
 * (c[s+38h] <- rs+298h+4s), then c[4s+46h+k] <- rs+2A8h+16s+4k for k = 0..3. 0x41F620 calls it once with eax = the
 * slot (0..3), or twice: eax 4 -> slots 0 and 2, eax 5 -> slots 1 and 3; both calls get the same six arguments
 * (F+4, F+0, F+20h, F+8 (a pointer into the frame), F+1Ch, F+28h). A float copy through the x87 is the identity but
 * for a signalling NaN (quieted: cdw_x87_quiet). The frame slots are written as the guest writes them; 0x4241E0's
 * argument area is written once (both calls write the same values; the pushes below it are dead). Registers after:
 * eax = the last slot (the guest's `mov eax, 2/3` or the entry eax), ecx = dev, edx = the +F8h method, as the guest
 * leaves them; EBX/ESI/EDI/EBP are callee-saved (restored by 0x4241E0). Not taken (0 = run the guest's) when +F8h
 * is not 0x866E80. Why: on the Vita this leaf cost 3.1 us x 307 calls per frame (chunkdraw_prof, evidence/cdwprof-391),
 * almost all of it the two to nine uploads through the full dispatcher; with bit 128 they take the direct route and
 * with bit 512 the unchanged ones are not issued at all. */
static inline uint32_t cdw_x87_quiet(uint32_t b);   /* defined with cdw_424480 below */
/* cdw_cc_last moved above cdw_4241e0_fast */
#if RQ_ON
/* rq_const bit 1 (docs/NATIVE_RQ.md): memo of a GROUP of constant uploads. What cdw_const_same asks per upload is "do the register's four
 * words already equal the data?". A group memo remembers the data words of its uploads and the front end's write generation of each
 * register as they were after the group's last full run; while the data words are equal (read from guest memory at the group's
 * addresses, so the neighbouring-lane dependence of 0x4241E0's one-float uploads is covered) and no writer changed any of the
 * registers (per-register generations), every upload would be skipped by cdw_const_same: none is issued, with one pass over the
 * data instead of one cdw_const_same call each. 0x4241E0: group A = its two always-made uploads, group B = the seven extra ones. */
typedef struct { uint32_t epoch, n; uint32_t w[28]; uint32_t gen[7]; } rq_grp;
static rq_grp rq_ga[4], rq_gb[4];
static inline int rq_grp_hit(const rq_grp *m, const u8 *g, const sa2v_d3d9 *d, unsigned n, const uint32_t *reg, const uint32_t *addr) {
    if (m->epoch != sa2v_rq_epoch || m->n != n) return 0;
    for (unsigned i = 0; i < n; i++) {
        if (m->gen[i] != d->cgen[0][reg[i]]) return 0;
        uint64_t a0, a1, b0, b1; memcpy(&a0, g + addr[i], 8); memcpy(&a1, g + addr[i] + 8u, 8); memcpy(&b0, &m->w[4 * i], 8); memcpy(&b1, &m->w[4 * i + 2], 8);
        if ((a0 ^ b0) | (a1 ^ b1)) return 0;
    }
    return 1;
}
static inline void rq_grp_set(rq_grp *m, const u8 *g, const sa2v_d3d9 *d, unsigned n, const uint32_t *reg, const uint32_t *addr) {
    for (unsigned i = 0; i < n; i++) { memcpy(&m->w[4 * i], g + addr[i], 16); m->gen[i] = d->cgen[0][reg[i]]; }
    m->n = n; m->epoch = sa2v_rq_epoch;
}
/* the group's check and bookkeeping around its uploads; returns 1 when the uploads are not to be issued */
static inline int rq_grp_begin(rq_grp *m, const u8 *g, sa2v_d3d9 *d, unsigned n, const uint32_t *reg, const uint32_t *addr, int *verify) {
    *verify = 0;
    if (!rq_grp_hit(m, g, d, n, reg, addr)) { RQ_N(RQN_M4_MISS); return 0; }
    RQ_N(RQN_M4_HIT);
    if (sa2v_rq_const & RQC_VERIFY) { *verify = 1; return 0; }
    return 1;
}
static inline void rq_grp_end(rq_grp *m, const u8 *g, sa2v_d3d9 *d, unsigned n, const uint32_t *reg, const uint32_t *addr, int hit, int verify, int eax_ok) {
    if (hit) return;
    if (verify) {   /* the old path ran: nothing in the group may have changed */
        int bad = !eax_ok; for (unsigned i = 0; i < n; i++) if (m->gen[i] != d->cgen[0][reg[i]]) bad = 1;
        if (!bad) return;
        RQ_N(RQN_M4_BAD);
    }
    rq_grp_set(m, g, d, n, reg, addr);
}
#endif
#if !defined(__arm__) && !defined(__vita__)
static int cdw_l7c_mut5(void) { static int v = -1; if (v < 0) { const char *e = getenv("SA2V_L7C_MUT"); v = e && atoi(e) == 5; } return v; }   /* host mutant 5: the group-level report left out (the bug) */
#define CDW_L7C_MUT5() cdw_l7c_mut5()
#else
#define CDW_L7C_MUT5() 0
#endif
static void cdw_4241e0(u8 *s, u8 *g, regs *r, uint32_t E2, uint32_t dev, uint32_t slot, uint32_t F) {
    const uint32_t rs = rd32(g + 0x01A557BCu);
    /* the six stdcall arguments at E2 + 4 .. E2 + 18h (chunkglue 2026-10-30: read from the argument area, as the guest does,
     * so the translated callers of 0x4241E0 can take this route too; in the 0x41F620 route the area holds F+4, F+0, F+20h,
     * &F+8, F+1Ch, F+28h, so F below is the pointer argument minus 8, the same values as before) */
    const uint32_t a1 = rd32(g + E2 + 4u), a2 = rd32(g + E2 + 8u), a3 = rd32(g + E2 + 0x0Cu), a5 = rd32(g + E2 + 0x14u), a6 = rd32(g + E2 + 0x18u);
    (void)F; F = rd32(g + E2 + 0x10u) - 8u;
    const uint32_t sp = E2 - 0x14u;     /* push ebx; push ebp; push esi; push edi; push 1: the COM frames go below */
    wr32(g + E2 - 4u, r->ebx); wr32(g + E2 - 8u, r->ebp); wr32(g + E2 - 0x0Cu, r->esi); wr32(g + E2 - 0x10u, r->edi);
#if RQ_ON
    sa2v_d3d9 *qd = ((sa2v_rq_const & RQC_SITES) && slot < 4u && (sa2v_chunkdraw_mode & CDW_CSKIP)) ? rq_fe() : NULL;
    uint32_t qreg[7], qaddr[7]; int qhit = 0, qver = 0; const uint32_t qeax0 = r->eax;
#endif
    wr32(g + rs + 0x258u + 4u * slot, cdw_x87_quiet(a3));
    wr32(g + rs + 0x288u + 4u * slot, cdw_x87_quiet(a1));
    r->ebx = rs + 0x288u + 4u * slot; r->esi = slot; r->edi = rs; r->ebp = F + 8u; r->ecx = dev;
    /* NCE l730 cache (sa2v_nce.c): the registers this call uploads are reported HERE, before the group memo below and cdw_866e80's own same-value skip: with rq_const on, a group hit makes no
     * cdw_866e80 call at all, and a recording that only saw those calls kept an upload set that depended on the values (Vita int2-dl-all-verify: 2,426 verify mismatches, NCELD "not-uploaded reg changed") */
    { extern uint32_t sa2v_d3d9_l7c_cap __attribute__((weak)); void sa2v_d3d9_l7c_note(int ps, uint32_t start, uint32_t count) __attribute__((weak));
      if (__builtin_expect(&sa2v_d3d9_l7c_cap && sa2v_d3d9_l7c_cap != 0, 0) && !CDW_L7C_MUT5()) { sa2v_d3d9_l7c_note(0, slot + 0x28u, 1); sa2v_d3d9_l7c_note(0, slot + 0x34u, 1); } }
#if RQ_ON
    if (qd) {
        qreg[0] = slot + 0x28u; qaddr[0] = rs + 0x258u + 4u * slot; qreg[1] = slot + 0x34u; qaddr[1] = rs + 0x288u + 4u * slot;
        qhit = rq_grp_begin(&rq_ga[slot], g, qd, 2, qreg, qaddr, &qver);
    }
    if (qhit) { if (cdw_route_in) r->eax = 0; }
    else {
#endif
    cdw_866e80(s, g, r, sp, 0x0042422Du, dev, 0, slot + 0x28u, rs + 0x258u + 4u * slot, 1);
    cdw_866e80(s, g, r, sp, 0x00424246u, dev, 0, slot + 0x34u, rs + 0x288u + 4u * slot, 1);
#if RQ_ON
    }
    if (qd) rq_grp_end(&rq_ga[slot], g, qd, 2, qreg, qaddr, qhit, qver, r->eax == (cdw_route_in ? 0u : qeax0));
#endif
    {   /* fld [165DFD4h]; fcomp a1; the extra uploads only for an ordered "less" */
        float x, y; uint32_t xb = rd32(g + 0x0165DFD4u); memcpy(&x, &xb, 4); memcpy(&y, &a1, 4);
        cdw_cc_last = __builtin_isunordered(x, y) ? 0x4500u : x < y ? 0x0100u : x > y ? 0u : 0x4000u;
        if (!(x < y)) goto done;
    }
    wr32(g + rs + 0x268u + 4u * slot, cdw_x87_quiet(a2));
    wr32(g + rs + 0x278u + 4u * slot, cdw_x87_quiet(a5));
    wr32(g + rs + 0x298u + 4u * slot, cdw_x87_quiet(a6));
    for (uint32_t k = 0; k < 4; k++) wr32(g + rs + 0x2A8u + 16u * slot + 4u * k, cdw_x87_quiet(rd32(g + F + 8u + 4u * k)));
    { extern uint32_t sa2v_d3d9_l7c_cap __attribute__((weak)); void sa2v_d3d9_l7c_note(int ps, uint32_t start, uint32_t count) __attribute__((weak));
      if (__builtin_expect(&sa2v_d3d9_l7c_cap && sa2v_d3d9_l7c_cap != 0, 0) && !CDW_L7C_MUT5()) { sa2v_d3d9_l7c_note(0, slot + 0x2Cu, 1); sa2v_d3d9_l7c_note(0, slot + 0x30u, 1); sa2v_d3d9_l7c_note(0, slot + 0x38u, 1); sa2v_d3d9_l7c_note(0, 4u * slot + 0x46u, 4); } }
#if RQ_ON
    qhit = qver = 0;
    const uint32_t qeaxb = r->eax;
    if (qd) {
        qreg[0] = slot + 0x2Cu; qaddr[0] = rs + 0x268u + 4u * slot; qreg[1] = slot + 0x30u; qaddr[1] = rs + 0x278u + 4u * slot;
        qreg[2] = slot + 0x38u; qaddr[2] = rs + 0x298u + 4u * slot;
        for (uint32_t k = 0; k < 4; k++) { qreg[3 + k] = 4u * slot + 0x46u + k; qaddr[3 + k] = rs + 0x2A8u + 16u * slot + 4u * k; }
        qhit = rq_grp_begin(&rq_gb[slot], g, qd, 7, qreg, qaddr, &qver);
    }
    if (qhit) { if (cdw_route_in) r->eax = 0; }
    else {
#endif
    cdw_866e80(s, g, r, sp, 0x004242C8u, dev, 0, slot + 0x2Cu, rs + 0x268u + 4u * slot, 1);
    cdw_866e80(s, g, r, sp, 0x004242E8u, dev, 0, slot + 0x30u, rs + 0x278u + 4u * slot, 1);
    cdw_866e80(s, g, r, sp, 0x00424308u, dev, 0, slot + 0x38u, rs + 0x298u + 4u * slot, 1);
    for (uint32_t k = 0; k < 4; k++) cdw_866e80(s, g, r, sp, 0x00424336u, dev, 0, 4u * slot + 0x46u + k, rs + 0x2A8u + 16u * slot + 4u * k, 1);
#if RQ_ON
    }
    if (qd) rq_grp_end(&rq_gb[slot], g, qd, 7, qreg, qaddr, qhit, qver, r->eax == (cdw_route_in ? 0u : qeaxb));
#endif
done:
    r->ebx = rd32(g + E2 - 4u); r->ebp = rd32(g + E2 - 8u); r->esi = rd32(g + E2 - 0x0Cu); r->edi = rd32(g + E2 - 0x10u);
    r->ecx = dev; r->edx = rd32(g + rd32(g + dev) + 0xF8u);
}
static int cdw_41f620(u8 *s, u8 *g, regs *r, uint32_t E, uint32_t ret) {
    const uint32_t dev = rd32(g + 0x01A557C0u);
    if (rd32(g + rd32(g + dev) + 0xF8u) != 0x00866E80u) return 0;
    wr32(g + E, ret);
    const uint32_t F = E - 0x18u, eax = r->eax, edx = r->edx;
    const uint32_t a1 = rd32(g + E + 4u), a2 = rd32(g + E + 8u), a3 = rd32(g + E + 0x0Cu), a4 = rd32(g + E + 0x10u), a5 = rd32(g + E + 0x14u);
    const uint32_t Z = cdw_x87_quiet(rd32(g + 0x008AF004u)), ONE = 0x3F800000u;
    const uint8_t cl = (uint8_t)a4;
    wr32(g + F + 4u, a1 == 1u ? ONE : Z);
    wr32(g + F, a2 == 0u ? ONE : Z);
    wr32(g + F + 0x20u, a3 == 0u ? ONE : Z);
    wr32(g + F + 0x1Cu, a5 == 0u ? Z : ONE);
    /* the a5 block above leaves the x87 pair swapped (its equal branch has no second fxch, its other branch ends with
     * one): st0 = Z, st1 = ONE for the next two selections; the cl & 1 block swaps it back (found by the pass-260 rs
     * dump of verify_long, 2026-10-27: rs+298h/2A8h) */
    wr32(g + F + 0x28u, edx == 0u ? Z : edx == 1u ? cdw_x87_quiet(rd32(g + 0x0165DFD4u)) : ONE);
    wr32(g + F + 8u, (cl & 1u) ? ONE : Z);
    wr32(g + F + 0x0Cu, (cl & 2u) ? ONE : Z);
    wr32(g + F + 0x10u, (cl & 4u) ? ONE : Z);
    wr32(g + F + 0x14u, (cl & 8u) ? ONE : Z);
    /* 0x4241E0's argument area (the same for both calls): F-18h..F-4 = F+4, F+0, F+20h, &F+8, F+1Ch, F+28h; ret at F-1Ch */
    wr32(g + F - 0x18u, rd32(g + F + 4u)); wr32(g + F - 0x14u, rd32(g + F)); wr32(g + F - 0x10u, rd32(g + F + 0x20u));
    wr32(g + F - 0x0Cu, F + 8u); wr32(g + F - 8u, rd32(g + F + 0x1Cu)); wr32(g + F - 4u, rd32(g + F + 0x28u));
    const uint32_t E2 = F - 0x1Cu;     /* EAX after = the last COM call's result (com() leaves it in r->eax) */
    if (eax == 4u || eax == 5u) {
        wr32(g + E2, eax == 4u ? 0x0041F729u : 0x0041F7A8u);
        cdw_4241e0(s, g, r, E2, dev, eax - 4u, F);
        wr32(g + E2, 0x0041F764u);
        cdw_4241e0(s, g, r, E2, dev, eax - 2u, F);
    } else {
        wr32(g + E2, 0x0041F764u);
        cdw_4241e0(s, g, r, E2, dev, eax, F);
    }
    return 1;
}

#if !defined(CDW_CAPTURE)
/* chunkglue (2026-10-30; sa2v_chunkglue.c, run.cfg chunk_glue=): the translated callers of 0x41F620 (0x42C730, 0x42B780 when
 * the chunkdraw lighting path is not taken) and of 0x4241E0 (0x42C730 x4, 0x41EA60, 0x429330) entered at the guest entry
 * (ESP -> the return address) through the direct route above. 0 = not taken (chunkdraw bit 128 off, NOLIGHT, or the
 * wrapper's +F8h is not 0x866E80): the caller runs its reference native. Registers out as the guest leaves them (see
 * cdw_41f620 / cdw_4241e0; ECX / EDX after the COM call are the host thunk's, dead in every caller); ESP after the plain
 * `ret` (0x41F620) or `ret 18h` (0x4241E0); the status word as the reference natives leave it after 0x4241E0's FCOMP:
 * C0 / C2 / C3 cleared (sa2v_native_logic.c's x86c SW convention; no call site reads them before its next compare). */
#if defined(__arm__)
#  define CG_N_SW VITA_FPU_SW
#else
#  define CG_N_SW HOST_FPU_SW
#endif
static void cg_sw_fcomp(u8 *s) { uint16_t sw; memcpy(&sw, s + CG_N_SW, 2); sw &= (uint16_t)~0x4500u; memcpy(s + CG_N_SW, &sw, 2); }
/* the guest's FNSTSW AX in 0x4241E0: when the compare is not "less" it jumps to the end with AX = the status word image
 * (the reference: B / C1 / exception bits and TOP of the entry word, C0 / C2 / C3 of the compare); after the extra uploads
 * EAX is the last COM call's result */
static void cg_ax_fcomp(const u8 *s, regs *r) {
    if (cdw_cc_last == 0x0100u) return;
    uint16_t sw; memcpy(&sw, s + CG_N_SW, 2);
    r->eax = (r->eax & 0xFFFF0000u) | ((sw & ~0x7D00u) | cdw_cc_last | (sw & 0x3800u));
}
int sa2v_cdw_route_41f620(void *state, void *memory) {
    if (!(sa2v_chunkdraw_mode & CDW_DIRECT) || cdw_nolight) return 0;
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP);
    regs r; get_regs(s, &r);
    cdw_route_in = 1;
    const int ok = cdw_41f620(s, g, &r, E, rd32(g + E));
    cdw_route_in = 0;
    if (!ok) return 0;
    cg_ax_fcomp(s, &r);
    put_regs(s, &r);
    wr32(s + N_ESP, E + 4u);
    cg_sw_fcomp(s);
    return 1;
}
int sa2v_cdw_route_4241e0(void *state, void *memory) {
    if (!(sa2v_chunkdraw_mode & CDW_DIRECT) || cdw_nolight) return 0;
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t dev = rd32(g + 0x01A557C0u);
    if (rd32(g + rd32(g + dev) + 0xF8u) != 0x00866E80u) return 0;
    const uint32_t E2 = rd32(s + N_ESP);
    regs r; get_regs(s, &r);
    cdw_route_in = 1;
    cdw_4241e0(s, g, &r, E2, dev, r.eax, 0);
    cdw_route_in = 0;
    cg_ax_fcomp(s, &r);
    put_regs(s, &r);
    wr32(s + N_ESP, E2 + 0x1Cu);
    cg_sw_fcomp(s);
    return 1;
}
/* chunkglue verify: the front end's vertex-shader constant registers [reg, reg + n) (put = 0 read into buf, 1 write back) */
extern sa2v_rt *g_rtp __attribute__((weak));   /* host harness only */
int sa2v_cg_fe_vsf(int put, uint32_t reg, uint32_t n, float (*buf)[4]) {
    sa2v_rt *rt = cdw_rt_of();
    if (!rt && &g_rtp) rt = g_rtp;   /* (the host harness has no current runtime outside a COM call) */
    sa2v_d3d9 *d = rt ? sa2v_d3d9_of(rt) : NULL;
    if (!d || reg + n > (uint32_t)SA2V_GFX_VS_F) return 0;
    SA2V_DLO_FLUSH(__LINE__);   /* dl_obj: resolve a pending upload before reading the FE registers */
    if (put) memcpy(d->st.vsf[reg], buf, 16u * n); else memcpy(buf, d->st.vsf[reg], 16u * n);
    return 1;
}
/* chunk_fuse (sa2v_chunkfuse.c, 2026-11-06): the front end's constant registers of either kind (ps 0 = vertex, 1 = pixel; put = 0 read, 1 write back),
 * the direct-route precondition of the three wrapper methods, and the two wrapper uploads as direct calls (bit 512's skip inside) */
int sa2v_cf_fe_consts(int put, int ps, uint32_t reg, uint32_t n, float (*buf)[4]) {
    sa2v_rt *rt = cdw_rt_of();
    if (!rt && &g_rtp) rt = g_rtp;
    sa2v_d3d9 *d = rt ? sa2v_d3d9_of(rt) : NULL;
    if (!d || reg + n > (ps ? (uint32_t)SA2V_GFX_PS_F : (uint32_t)SA2V_GFX_VS_F)) return 0;
    SA2V_DLO_FLUSH(__LINE__);
    float (*regs_)[4] = ps ? d->st.psf : d->st.vsf;
    if (put) { memcpy(regs_[reg], buf, 16u * n); for (uint32_t k = 0; k < n; k++) d->cgen[ps ? 1 : 0][reg + k] += 0x100u; } else memcpy(buf, regs_[reg], 16u * n);
    return 1;
}
int sa2v_cf_direct_ok(const void *memory) {
    const u8 *g = (const u8 *)memory;
    return (sa2v_chunkdraw_mode & CDW_DIRECT) && cdw_dev_is(g, 0xF0u, 0x00866DE0u) && cdw_dev_is(g, 0xF8u, 0x00866E80u);
}
void sa2v_cf_866e80(void *state, void *memory, void *regs_, uint32_t esp, uint32_t ret, uint32_t dev, uint32_t kind, uint32_t reg, uint32_t data, int32_t nf) {
    cdw_866e80((u8 *)state, (u8 *)memory, (regs *)regs_, esp, ret, dev, kind, reg, data, nf);
}
void sa2v_cf_866de0(void *state, void *memory, void *regs_, uint32_t esp, uint32_t dev, uint32_t kind, uint32_t reg, uint32_t data) {
    cdw_866de0((u8 *)state, (u8 *)memory, (regs *)regs_, esp, dev, kind, reg, data);
}
static void cdw_869070(u8 *s, u8 *g, regs *r, uint32_t sp, uint32_t dev, uint32_t state, uint32_t value);
static int cdw_41f4e0(u8 *s, u8 *g, regs *r, uint32_t E, uint32_t ret);
int sa2v_cf_direct_okf4(const void *memory) {   /* 0x42C3F0's route: the wrapper's +F4h is 0x866E30 */
    return (sa2v_chunkdraw_mode & CDW_DIRECT) && cdw_dev_is((const u8 *)memory, 0xF4u, 0x00866E30u);
}
int sa2v_cf_41f4e0(void *state, void *memory, void *regs_, uint32_t E, uint32_t ret) { return cdw_41f4e0((u8 *)state, (u8 *)memory, (regs *)regs_, E, ret); }
int sa2v_cf_direct_okec(const void *memory) {   /* 0x41FA60's route: the wrapper's +ECh is 0x867540 (texture + 7 sampler states) */
    return (sa2v_chunkdraw_mode & CDW_DIRECT) && cdw_dev_is((const u8 *)memory, 0xECu, 0x00867540u);
}
void sa2v_cf_41fa60(void *state, void *memory, void *regs_, uint32_t esp, uint32_t mat, uint32_t arg) { cdw_41fa60((u8 *)state, (u8 *)memory, (regs *)regs_, esp, mat, arg); }
int sa2v_cf_direct_ok5c(const void *memory) {   /* 0x420480's route: the wrapper's +5Ch is 0x869070 */
    return (sa2v_chunkdraw_mode & CDW_DIRECT) && cdw_dev_is((const u8 *)memory, 0x5Cu, 0x00869070u);
}
void sa2v_cf_869070(void *state, void *memory, void *regs_, uint32_t sp, uint32_t dev, uint32_t st, uint32_t value) {
    cdw_869070((u8 *)state, (u8 *)memory, (regs *)regs_, sp, dev, st, value);
}
#endif

/* state 2, guest 0x0042B7E0 (lights) when [0x25F02D8] & 80000h is clear (else 0 = run the guest's). ESP0 = the
 * handler's entry ESP (its return address 0x42BDF5 is there, v at ESP0+4, diff at ESP0+8). Per light i < (v & 3) (only
 * when diff & 1903h): 0x42B780(eax = v, ebx = i) = 0x41F620 twice (native). diff & F0h: vertex constant c155 = float
 * ((v >> 4) & 15) through the wrapper's +F8h, [0x193473C] = -1. diff & F0000h: [0x1934738] = -1. */
static int cdw_lighting(u8 *s, u8 *g, regs *r, uint32_t ESP0, uint32_t v, uint32_t diff) {
    if (rd32(g + 0x025F02D8u) & 0x80000u) return 0;
    if ((diff & 0xF0u) && !cdw_dev_is(g, 0xF8u, 0x00866E80u)) return 0;
    const uint32_t in_ebx = r->ebx, in_esi = r->esi, in_edi = r->edi;
    wr32(g + ESP0 - 0x14u, in_ebx); wr32(g + ESP0 - 0x18u, in_esi); wr32(g + ESP0 - 0x1Cu, in_edi);
    if (diff & 0x1903u) {
        const uint32_t cnt = v & 3u;
        wr32(g + ESP0 - 0x10u, cnt);
        for (uint32_t i = 0; i < cnt; i++) {
            /* 0x42B780 on ESP = ESP0 - 1Ch (return address 0x42B8C7 at ESP0 - 20h) */
            const uint32_t F = ESP0 - 0x20u;
            wr32(g + F, 0x0042B8C7u);
            wr32(g + F - 4u, v); wr32(g + F - 8u, in_edi);          /* 0x42B780: push esi (= v); push edi */
            const uint32_t c26 = rd32(g + 0x026702E0u), b360 = rd32(g + 0x0174B360u);
            const uint32_t e11 = (v >> 11) & 1u, e12 = (v >> 12) & 1u, n8 = (~(v >> 8)) & 1u;
            uint32_t sp = F - 8u;
            wr32(g + sp - 4u, 2); wr32(g + sp - 8u, c26); wr32(g + sp - 0x0Cu, e11); wr32(g + sp - 0x10u, e12);
            wr32(g + sp - 0x14u, n8); sp -= 0x14u;
            r->eax = i; r->ebx = i; r->ecx = c26; r->edx = b360; r->esi = e12; r->edi = e11; /* as 0x42B780 has them */
            if (!((sa2v_chunkdraw_mode & CDW_DIRECT) && !cdw_nolight && cdw_41f620(s, g, r, sp - 4u, 0x0042B7B3u)))
                dcall(s, g, r, sp, 0x0042B7B3u, sub_41f620, 0x41F620u);
            const uint32_t c26b = rd32(g + 0x026702E0u);
            wr32(g + sp - 4u, 2); wr32(g + sp - 8u, c26b); wr32(g + sp - 0x0Cu, e11); wr32(g + sp - 0x10u, e12);
            wr32(g + sp - 0x14u, 0); sp -= 0x14u;
            r->edx = rd32(g + 0x0174B360u); r->eax = i + 2u; r->ebx = i; r->esi = e12; r->edi = e11;
            if (!((sa2v_chunkdraw_mode & CDW_DIRECT) && !cdw_nolight && cdw_41f620(s, g, r, sp - 4u, 0x0042B7CEu)))
                dcall(s, g, r, sp, 0x0042B7CEu, sub_41f620, 0x41F620u);
        }
    }
    if (diff & 0xF0u) {
        const uint32_t bl = (v >> 4) & 0x0Fu;
        const float f = (float)(int32_t)bl;
        uint32_t fb; memcpy(&fb, &f, 4);
        wr32(g + ESP0 - 0x20u, 1);
        wr32(g + ESP0 - 4u, fb);
        r->ebx = bl; r->esi = v; r->edi = 0xFFFFFFFFu; r->ecx = rd32(g + 0x01A557C0u);
        /* push eax; push 9Bh; push 0; call [+F8h]: the tail-jumped COM call's frame is that call's (this at ESP0-2Ch) */
        cdw_866e80(s, g, r, ESP0 - 0x1Cu, 0x0042B9ACu, rd32(g + 0x01A557C0u), 0, 0x9Bu, ESP0 - 4u, 1);
        wr32(g + 0x0193473Cu, 0xFFFFFFFFu);
    }
    if (diff & 0xF0000u) wr32(g + 0x01934738u, 0xFFFFFFFFu);
    return 1;
}

/* state 9, guest 0x0042BC70 when [0x25F02D8] & 80000h is clear: pixel constant c[(v >> 12) & 15].x = the float at
 * 0x104DD30 (table [0x174B3C4 + 4 * ((v >> 4) & 15)] == FFh) or at 0x8AF004 through the wrapper's +F8h; then, unless
 * k = [0x174B3A0 + 4 * ((v >> 8) & 15)] == FFh: [rs + 4*reg + 5E8h] = k and vertex constants 4*reg + A0h.. (4) =
 * the matrix rs + 3E8h + 40h*k through +F0h. The constant source on the stack is the guest's slot (ESP0+4 = v's slot,
 * or ESP0-4 = the pushed ECX), with the guest's neighbouring stack dwords. */
static int cdw_cb9(u8 *s, u8 *g, regs *r, uint32_t ESP0, uint32_t v) {
    if (rd32(g + 0x025F02D8u) & 0x80000u) return 0;
    if (!cdw_dev_is(g, 0xF8u, 0x00866E80u) || !cdw_dev_is(g, 0xF0u, 0x00866DE0u)) return 0;
    const uint32_t dev = rd32(g + 0x01A557C0u);
    wr32(g + ESP0 - 4u, r->ecx); wr32(g + ESP0 - 8u, r->esi); wr32(g + ESP0 - 0x0Cu, r->edi); wr32(g + ESP0 - 0x10u, 1);
    const uint32_t reg = (v >> 12) & 0x0Fu, k = rd32(g + 0x0174B3A0u + 4u * ((v >> 8) & 0x0Fu));
    const int ff = rd32(g + 0x0174B3C4u + 4u * ((v >> 4) & 0x0Fu)) == 0xFFu;
    const uint32_t slot = ff ? ESP0 + 4u : ESP0 - 4u;
    wr32(g + slot, rd32(g + (ff ? 0x0104DD30u : 0x008AF004u)));     /* fld/fstp of a float constant (not a NaN) */
    r->esi = reg; r->edi = k; r->ecx = dev;
    cdw_866e80(s, g, r, ESP0 - 0x0Cu, ff ? 0x0042BCEDu : 0x0042BD0Bu, dev, 1, reg, slot, 1);
    if (k != 0xFFu) {
        const uint32_t rs = rd32(g + 0x01A557BCu);
        wr32(g + rs + 4u * reg + 0x5E8u, k);
        const uint32_t data = rs + (k << 6) + 0x3E8u;
        wr32(g + ESP0 - 0x10u, data); wr32(g + ESP0 - 0x14u, 4u * reg + 0xA0u); wr32(g + ESP0 - 0x18u, 0);
        wr32(g + ESP0 - 0x1Cu, 0x0042BD44u);
        cdw_866de0(s, g, r, ESP0 - 0x1Cu, dev, 0, 4u * reg + 0xA0u, data);
    }
    return 1;
}

static inline uint32_t cdw_x87_quiet(uint32_t b) {   /* fld/fstp of a float: a signalling NaN comes out quiet */
    return ((b & 0x7F800000u) == 0x7F800000u && (b & 0x007FFFFFu) && !(b & 0x00400000u)) ? b | 0x00400000u : b;
}
/* CDW_DIRECT: the device wrapper's 0x869070 (thiscall (state, value), ret 8) for states 7..9: with the cache byte
 * [dev+374h], a set force byte [dev+35Ch+state] re-sends once (cache [dev+300h+4*state] = value, force = 0), an equal
 * cached value returns, else the cache takes the value; then SetRenderState([[0x174C1E4]+8*state+4], value != 0 for
 * state 7 / [[0x174C1D0]+8*value+4] for 8 and 9) through the device's +E4h (disassembly 0x869070..0x869246, 2026-10-27).
 * sp = the wrapper's ESP after its three pushes (the fallback COM frame goes below it). */
static void cdw_869070(u8 *s, u8 *g, regs *r, uint32_t sp, uint32_t dev, uint32_t state, uint32_t value) {
    if (rd8(g + dev + 0x374u)) {
        if (rd8(g + dev + 0x35Cu + state)) { wr32(g + dev + 0x300u + 4u * state, value); wr8(g + dev + 0x35Cu + state, 0); }
        else if (rd32(g + dev + 0x300u + 4u * state) == value) {
            if (__builtin_expect(CDW_LP_REC(), 0)) CDW_LP_RSHIT(g, dev, state, value);   /* recording: the cache hit (no call, as always) */
            return;
        }
        else wr32(g + dev + 0x300u + 4u * state, value);
    }
    const uint32_t a[2] = {rd32(g + rd32(g + 0x0174C1E4u) + 8u * state + 4u),
                           state == 7u ? (value != 0u) : rd32(g + rd32(g + 0x0174C1D0u) + 8u * value + 4u)};
    com(s, g, r, sp, state == 7u ? 0x0086916Bu : 0x0086910Eu, rd32(g + dev + 0x38u), 0xE4u, a, 2);
    if (__builtin_expect(CDW_LP_REC(), 0)) CDW_LP_RSHIT(g, dev, state, value);
}
/* CDW_DIRECT: guest 0x00420480 (cdecl (x); esi/edi = blend keys; as sa2v_native_ninja2.c's x86c native): wrapper
 * SetState(7, x == 1), (8, the value paired with esi in the table 0x174BBF0 or 0), (9, the same for edi) on the wrapper
 * [0x1A557C0], natively when its +5Ch is 0x869070 (else 0 = call the native). E = the entry ESP (return address at E). */
static inline uint32_t cdw_map_bbf0(const u8 *g, uint32_t key) {
    /* Wave 34B: O(1) self-verifying lookup into 0x0174BBF0 table before linear scan */
    if (__builtin_expect(key < 10u && rd32(g + 0x0174BBF0u + 8u * key) == key, 1))
        return rd32(g + 0x0174BBF4u + 8u * key);
    for (uint32_t i = 0; i < 10u; i++) if (rd32(g + 0x0174BBF0u + 8u * i) == key) return rd32(g + 0x0174BBF4u + 8u * i);
    return 0u;
}
static int cdw_420480(u8 *s, u8 *g, regs *r, uint32_t E, uint32_t x, uint32_t esi, uint32_t edi) {
    const uint32_t dev = rd32(g + 0x01A557C0u);
    if (rd32(g + rd32(g + dev) + 0x5Cu) != 0x00869070u) return 0;
    cdw_869070(s, g, r, E - 24u, dev, 7, x == 1u);
    cdw_869070(s, g, r, E - 24u, dev, 8, cdw_map_bbf0(g, esi));
    cdw_869070(s, g, r, E - 24u, dev, 9, cdw_map_bbf0(g, edi));
    return 1;
}
/* CDW_DIRECT: guest 0x00424480 (stdcall (arg); ebx = slot, edx -> a 4x4 matrix; as the x86c native): 0x424FB0 transposes
 * the matrix into the frame F+10h (fld/fstp copies), 16 dwords of it go to [0x1A557BC] + 3E8h + 40h*slot, the wrapper's
 * +F0h (0x866DE0) uploads it as kind 0 then kind 1 (register 4*slot + A0h, 4 registers), (float)(arg + 0.5) is stored
 * at F+0Ch (arg is 0..2 here: exact at PC24 too) and, for slot 0, +F8h (0x866E80) sends register 8Ch from F+0Ch (lanes
 * y..w = the transposed matrix's first row: the frame is written as the guest's). E = the entry ESP. */
static int cdw_424480(u8 *s, u8 *g, regs *r, uint32_t E, uint32_t arg, uint32_t slot, uint32_t mtx) {
    const uint32_t dev = rd32(g + 0x01A557C0u);
    if (!cdw_dev_is(g, 0xF0u, 0x00866DE0u) || !cdw_dev_is(g, 0xF8u, 0x00866E80u) || arg > 2u) return 0;
    const uint32_t F = E - 0x50u;          /* push esi; push edi; sub esp,48h */
    wr32(g + E - 4u, r->esi); wr32(g + E - 8u, r->edi);
    for (uint32_t k = 0; k < 4; k++)
        for (uint32_t j = 0; j < 4; j++) wr32(g + F + 0x10u + 16u * k + 4u * j, cdw_x87_quiet(rd32(g + mtx + 16u * j + 4u * k)));
    const uint32_t dst = rd32(g + 0x01A557BCu) + 0x3E8u + (slot << 6);
    for (uint32_t i = 0; i < 64u; i += 4u) wr32(g + dst + i, rd32(g + F + 0x10u + i));
    cdw_866de0(s, g, r, F - 0x10u, dev, 0, 4u * slot + 0xA0u, F + 0x10u);
    cdw_866de0(s, g, r, F - 0x10u, dev, 1, 4u * slot + 0xA0u, F + 0x10u);
    const float f = (float)((double)(int32_t)arg + 0.5);
    uint32_t fb; memcpy(&fb, &f, 4); wr32(g + F + 0x0Cu, fb);
    if (slot == 0) cdw_866e80(s, g, r, F - 0x14u, 0x00424511u, dev, 0, 0x8Cu, F + 0x0Cu, 1);
    return 1;
}

/* state 10, guest 0x0042BD50 -> 0x0041FC30 when [0x25F02D8] & 80000h is clear: a 4x4 matrix to the vertex-shader
 * slot k = [0x174B3A0 + 4 * ((v >> 16) & 15)] via 0x424480 (native; stdcall (arg), ebx = slot, edx = matrix):
 * kind (v >> 4) & FFh = 4 with source [0x174B438 + 4 * (v & 15)] == 3Ch: the matrix at 0x1AF1A10, arg 2; kinds 4/1/0:
 * the matrix 0x1AF1160 + 40h * (source / 3) copied to the frame, arg 2/1/0; other kinds nothing. */
static int cdw_cb10(u8 *s, u8 *g, regs *r, uint32_t ESP0, uint32_t v) {
    if (rd32(g + 0x025F02D8u) & 0x80000u) return 0;
    const uint32_t slot = rd32(g + 0x0174B3A0u + 4u * ((v >> 16) & 0x0Fu));
    const uint32_t src = rd32(g + 0x0174B438u + 4u * (v & 0x0Fu));
    const uint32_t kind = (v >> 4) & 0xFFu;
    /* 0x41FC30's frame: push ebp; mov ebp,esp; and esp,-8; sub esp,44h; push ebx; push esi; push edi */
    const uint32_t ebp = ESP0 - 4u, B = (ebp & ~7u) - 0x44u;
    wr32(g + ESP0 - 4u, r->ebp);
    wr32(g + B - 4u, r->ebx); wr32(g + B - 8u, r->esi); wr32(g + B - 0x0Cu, r->edi);
    r->ebx = slot; r->ebp = ebp;
    uint32_t arg;
    if (kind == 4) arg = 2; else if (kind == 1) arg = 1; else if (kind == 0) arg = 0; else return 1;
    wr32(g + B - 0x10u, arg);
    if (kind == 4 && src == 0x3Cu) {
        r->eax = 4; r->ecx = 0x3Cu; r->edx = 0x01AF1A10u;
        if ((sa2v_chunkdraw_mode & CDW_DIRECT) && cdw_424480(s, g, r, B - 0x14u, arg, slot, 0x01AF1A10u)) return 1;
        dcall(s, g, r, B - 0x10u, 0x0041FC54u, sub_424480, 0x424480u);
        return 1;
    }
    const uint64_t prod = (uint64_t)src * 0xAAAAAAABu;
    const uint32_t from = ((uint32_t)(prod >> 33) << 6) + 0x01AF1160u, loc = B + 4u;
    for (uint32_t i = 0; i < 64; i += 4) wr32(g + loc + i, rd32(g + from + i));
    r->eax = (uint32_t)prod; r->ecx = 0; r->esi = from + 64u; r->edi = loc + 64u; r->edx = loc;
    if ((sa2v_chunkdraw_mode & CDW_DIRECT) && cdw_424480(s, g, r, B - 0x14u, arg, slot, loc)) return 1;
    dcall(s, g, r, B - 0x10u, 0x0041FC8Eu, sub_424480, 0x424480u);
    return 1;
}

gfn sub_41f4e0;
/* round 9 (2026-10-27): the ambient handler fully native under CDW_DIRECT. Guest 0x0042BA60 (state 5; its x86c body is
 * sa2v_native_logic2.c's) writes the colour bytes [0x1934740..43] from v, then by the byte [0x25F02D8]: bit 10h:
 * 0x42DA00(ecx = 0x25EFFD0, edx = &bytes) clamps the four floats at 0x25EFFD0 in place and packs them to the frame's
 * bytes; else bit 20h: 0x42DB70(eax = &floats, ecx = 0x1934740) unpacks the colour bytes to four floats, each gets the
 * float at 0x25EFFD0 + 4i added (x87, PC24 rounds the sum), 0x42DA00 clamps/packs them; else the colour dword itself;
 * then 0x41F4E0(eax = 4, (dword)) (translated): 0x41AE60 unpacks the dword to four floats, which go to the render-state
 * struct [0x1A557BC] + 308h (slot 0; eax == 1 would be slot 1 at 318h) and uploaded as ONE vertex-shader register
 * c[42h + slot] through the wrapper's +F4h (0x866E30 = 0x866DE0's one-register twin, kind 0; disassembled 2026-10-27). The leaves are cdwa_* (sa2v_chunkdraw_amb.h,
 * difftested against the translated code: tools/chunkdraw/amb_diff.sh, 0 of 300 cases per control word differ); the
 * upload goes through cdw_866de0 (direct route, bit 512's skip). The frames are written as the guest writes them
 * (return addresses, saved registers, locals, arguments; the leaves' own scratch dwords are dead and not written, as
 * 0x41F620's); registers after = the guest's (EAX = the COM result, ECX = the device
 * wrapper, EDX = the +F4h method, EBX/ESI/EDI/EBP as on entry). 0 = run the guest's 0x42BA60: +F4h is not 0x866E30,
 * or the round-7 path is wanted (no CDW_DIRECT, SA2V_CHUNKDRAW_NOAMB). Why: on the Vita 176 calls x 4.5 us per frame
 * (chunkdraw_prof, evidence/cdwprof-391): three x86c CALL round trips, two dispatches (0x41AE60, the COM call). */
static inline int cdw_pc24(const u8 *s) { uint16_t cw; memcpy(&cw, s + N_CW, 2); CDW_CAP_CW(cw); return (cw & 0x300u) == 0; }
static int cdw_41f4e0(u8 *s, u8 *g, regs *r, uint32_t E, uint32_t ret) {
    const uint32_t dev = rd32(g + 0x01A557C0u), vt = rd32(g + dev);
    if (rd32(g + vt + 0xF4u) != 0x00866E30u) return 0;
    const uint32_t rs = rd32(g + 0x01A557BCu), c = rd32(g + E + 4u), slot_in = r->eax, sh = slot_in << 4;
    const uint32_t ebp2 = E - 4u, A = (ebp2 & ~7u) - 0x24u, S = A - 0x0Cu;
    wr32(g + E, ret); wr32(g + E - 4u, r->ebp);
    wr32(g + A - 4u, r->ebx); wr32(g + A - 8u, r->esi); wr32(g + A - 0x0Cu, r->edi);
    /* the old colour of the slot goes to the frame (dead residue the guest leaves; the packet build records these as
     * copies re-read at replay, not as inputs: CDW_COPY32 / CDW_RDX32) */
    CDW_COPY32(g, S + 0x10u, rs + 0x308u + sh); CDW_COPY32(g, S + 0x18u, rs + 0x30Cu + sh); CDW_COPY32(g, S + 0x1Cu, rs + 0x310u + sh);
    uint32_t esi = CDW_RDX32(g + rs + 0x314u + sh, slot_in != 1u), ebx, ecx;   /* dead unless slot 1 (overwritten below) */
    wr32(g + S - 8u, 0x0041F52Bu);
    wr32(g + S - 4u, cdwa_unpack_dword(g, S + 0x20u, c, cdw_pc24(s)));          /* 0x41AE60: floats at S+20h, the argument slot ends as c >> 24 */
    uint32_t edx;
    if (slot_in == 1u) {
        wr32(g + S + 0x10u, cdw_x87_quiet(rd32(g + S + 0x20u))); wr32(g + S + 0x14u, cdw_x87_quiet(rd32(g + S + 0x24u)));
        ebx = rd32(g + S + 0x14u); wr32(g + S + 0x18u, cdw_x87_quiet(rd32(g + S + 0x28u))); ecx = rd32(g + S + 0x18u);
        edx = 1u;
    } else {
        wr32(g + S + 0x10u, rd32(g + S + 0x20u)); ebx = rd32(g + S + 0x24u); esi = rd32(g + S + 0x2Cu); ecx = rd32(g + S + 0x28u);
        edx = 0u;
    }
    const uint32_t data = rs + 0x308u + (edx << 4);
    wr32(g + data, rd32(g + S + 0x10u)); wr32(g + data + 4u, ebx); wr32(g + data + 8u, ecx); wr32(g + data + 0x0Cu, esi);
    wr32(g + S - 4u, data); wr32(g + S - 8u, edx + 0x42u); wr32(g + S - 0x0Cu, 0); wr32(g + S - 0x10u, 0x0041F5AAu);
    r->ecx = dev;
    cdw_866e80(s, g, r, S - 0x10u, 0x00866E52u, dev, 0, edx + 0x42u, data, 1);   /* 0x866E30: as 0x866DE0 with one register (its kind-0 return) */
    r->ebx = rd32(g + A - 4u); r->esi = rd32(g + A - 8u); r->edi = rd32(g + A - 0x0Cu); r->ebp = rd32(g + E - 4u);
    r->ecx = dev; r->edx = 0x00866E30u;
    return 1;
}
/* the round-7 ambient handler: native only when byte [0x25F02D8] has neither 10h nor 20h, 0x41F4E0 as the guest's */
static int cdw_ambient_r7(u8 *s, u8 *g, regs *r, uint32_t ESP0, uint32_t v) {
    if (rd8(g + 0x025F02D8u) & 0x30u) return 0;
    wr32(g + ESP0 - 4u, r->ebp);
    wr8(g + 0x01934740u, (uint8_t)(v >> 24)); wr8(g + 0x01934743u, (uint8_t)v);
    wr8(g + 0x01934741u, (uint8_t)(v >> 16)); wr8(g + 0x01934742u, (uint8_t)(v >> 8));
    const uint32_t ebp = ESP0 - 4u, B = (ebp & ~7u) - 0x18u, c = rd32(g + 0x01934740u);
    wr32(g + B - 4u, c);
    r->eax = 4; r->ecx = c; r->edx = v >> 16; r->ebp = ebp;
    dcall(s, g, r, B - 4u, 0x0042BB3Bu, sub_41f4e0, 0x41F4E0u);
    return 1;
}
static __attribute__((noinline)) int cdw_ambient(u8 *s, u8 *g, regs *r, uint32_t ESP0, uint32_t v) {   /* noinline: 4 KB, keeps the hot loop's text small (round 11) */
    if (!(sa2v_chunkdraw_mode & CDW_DIRECT) || cdw_noamb) return cdw_ambient_r7(s, g, r, ESP0, v);
    const uint32_t dev = rd32(g + 0x01A557C0u);
    if (rd32(g + rd32(g + dev) + 0xF4u) != 0x00866E30u) return 0;
    const uint32_t in_ebp = r->ebp, in_ebx = r->ebx, in_esi = r->esi, in_edi = r->edi;
    wr32(g + ESP0 - 4u, in_ebp);
    wr8(g + 0x01934740u, (uint8_t)(v >> 24)); wr8(g + 0x01934743u, (uint8_t)v);
    const uint8_t al = rd8(g + 0x025F02D8u);
    wr8(g + 0x01934741u, (uint8_t)(v >> 16)); wr8(g + 0x01934742u, (uint8_t)(v >> 8));
    const uint32_t ebp = ESP0 - 4u, B = (ebp & ~7u) - 0x18u;
    const int p24 = cdw_pc24(s);
    uint32_t arg, ret;
    if (al & 0x10u) {
        wr32(g + B - 4u, 0x0042BAA9u);
        cdwa_pack(g, 0x025EFFD0u, B + 4u, p24);                                  /* 0x42DA00 */
        arg = rd32(g + B + 4u); ret = 0x0042BAB8u;
    } else if (al & 0x20u) {
        wr32(g + B - 4u, 0x0042BAD1u);
        uint32_t edx; (void)cdwa_unpack_bytes(g, 0x01934740u, B + 8u, B - 4u, p24, &edx);   /* 0x42DB70 */
        for (uint32_t k = 0; k < 4; k++) {                                         /* fld [0x25EFFD0+4k]; fadd [B+8+4k]; fstp */
            const double sum = (double)cdwa_ldf(g + 0x025EFFD0u + 4u * k) + (double)cdwa_ldf(g + B + 8u + 4u * k);
            cdwa_stf(g + B + 8u + 4u * k, (float)(p24 ? cdwa_r24(sum) : sum));
        }
        wr32(g + B - 4u, 0x0042BB14u);
        cdwa_pack(g, B + 8u, B + 4u, p24);                                        /* 0x42DA00 */
        arg = rd32(g + B + 4u); ret = 0x0042BB23u;
    } else {
        arg = rd32(g + 0x01934740u); ret = 0x0042BB3Bu;
    }
    wr32(g + B - 4u, arg);
    r->eax = 4; r->ebp = ebp;
    if (!cdw_41f4e0(s, g, r, B - 8u, ret)) {                                      /* +F4h changed under us: the guest's 0x41F4E0 */
        r->ecx = arg; r->edx = v >> 16;
        dcall(s, g, r, B - 4u, ret, sub_41f4e0, 0x41F4E0u);
    }
    r->ebp = in_ebp; r->ebx = in_ebx; r->esi = in_esi; r->edi = in_edi;
    return 1;
}

/* state 4, guest 0x0042BBB0: [0x19346D8] = v, then 0x420480 (native; cdecl ((v >> 14) & 3), esi = (v >> 11) & 7,
 * edi = (v >> 8) & 7) */
static void cdw_blend(u8 *s, u8 *g, regs *r, uint32_t ESP0, uint32_t v) {
    wr32(g + ESP0 - 4u, r->esi); wr32(g + ESP0 - 8u, r->edi);
    wr32(g + 0x019346D8u, v);
    wr32(g + ESP0 - 0x0Cu, (v >> 14) & 3u);
    r->eax = (v >> 14) & 3u; r->esi = (v >> 11) & 7u; r->edi = (v >> 8) & 7u;
    if ((sa2v_chunkdraw_mode & CDW_DIRECT) && cdw_420480(s, g, r, ESP0 - 0x10u, r->eax, r->esi, r->edi)) return;
    dcall(s, g, r, ESP0 - 0x0Cu, 0x0042BBD7u, sub_420480, 0x420480u);
}

/* ---- chunkdraw bit CDW_LP 1048576 (land pre-resolve, 2026-10-28, branch land-preres; off by default). Inside the land
 * table display 0x492970 (sa2v_cdw_land, set by its wrapper), for the OPAQUE mesh sets of 0x42BED0, the two handlers of
 * the parameter-list walk whose result is a pure function of their value and of state that changes only at known events
 * are not run when they fire: state 8 (0x42BC40, the texture: the four-to-six dependent loads of the texture chain, the
 * material keys, SetTexture + 7 SetSamplerState per stage through the device wrapper's caches, for one or two stages)
 * and state 4 (0x42BBB0, blend: three SetRenderState through the wrapper's caches). Instead a table entry keyed by
 * (state, value, current texlist [[0x2670544]+20h]) holds what the handler leaves behind:
 *   - the front-end writes it determines, as resolved ops (texture id per stage, sampler states, render states), applied
 *     with the front end's own setters when the shadow differs (the same body the COM methods run: state, dirty masks,
 *     refcounts; the setters' "sets" statistics count only the changed ones, see below);
 *   - every guest word it writes (the material block 0x1934868.., [0x1A55840], the render-state block [0x1A557BC] +
 *     620h.., the device wrapper's texture / sampler / render-state caches and force bytes, its stack frame words), so
 *     the guest-visible memory after the set is the normal path's word for word;
 *   - the registers it returns with.
 * What the walk itself does (read the live parameter list, compare the value cache 0x19346E8 / force flags 0x1934714,
 * write them, the other handlers incl. the per-model lighting / matrix / ambient constants, the declaration, the draw)
 * is unchanged, so the entry state of every handler is the normal path's and an entry is used exactly when the normal
 * path would run the handler. Validity, all compares, no guest re-read per use: the front end's res_gen (any destroy) and
 * its texture-creation count (every texture load creates its D3D texture through the front end: the "texlist
 * generation"), the texlist pointer (key), and a per-model context hash of the globals the handlers read (override
 * flags / keys 0x1A557A4.., the render-state block and device wrapper pointers, the wrapper's vtable entries +ECh / +5Ch
 * and cache flag +374h, the second texlist 0x1A55790, the sampler / render-state value tables, the texlist root and its
 * entry array, the stage table 0x174B310); state 8 additionally only while the second-texture bit 4 of [0x1AF1960]
 * equals the recorded one (a change runs the guest's 0x41B1F0 pair: the handler runs normally then).
 * Recording (first sight, stale entry): the handler runs normally with cdw_lp_rec set: com() logs the calls (so the
 * device wrapper's caches are bypassed while recording: every write the handler determines is logged; a bypassed call
 * changes nothing in the front end but its statistics), the stack window below the handler's frame is filled with a
 * per-word poison first and every word that no longer holds its poison afterwards was written (the others are put
 * back), the guest words are read from the handler's fixed address set (given the stage, texture and second-texture
 * presence it recorded). Refused (the handler simply runs every time): a guest call during the handler, a COM call that
 * is not SetTexture / SetSamplerState / SetRenderState or does not resolve, more ops / words than an entry holds.
 * Not replicated (diagnostic only): the COM layer's call counters, the front end's stats.sets / sets_redundant for
 * redundant calls, the host recorder's `after` hook (the D3D9 call stream has fewer calls by design: compare the backend
 * hash, SA2V_GFX_HASH, and the render-state memory, tools/chunkdraw/lp_verify.sh). Research: SA2V_LP_CHECK=1 runs, for
 * every use, the apply and the real handler from the same snapshot (front end C1-C5 and the guest ranges) and counts
 * differences. */
#if !defined(CDW_CAPTURE)
CDW_GLOBAL int sa2v_cdw_land;              /* > 0 while the land table display 0x492970 runs (its wrapper: sa2v_drawdist.c on the Vita, sa2v_fe_poc.inc on the host) */
#if !defined(__arm__)
uint32_t sa2v_nl_ndhist[8], sa2v_nl_ndfmt[8][8], sa2v_nl_ndmix[4], sa2v_nl_fillhist[8], sa2v_nl_nodes, sa2v_nl_bytes, sa2v_nl_verts;   /* native-land sizing (host only; tools/nland/nl_prof.c prints them) */
#endif
CDW_GLOBAL uint32_t sa2v_chunkdraw_lp[11];  /* 0 applied, 1 recorded, 2 refused recordings, 3 bit-4 transitions (normal run), 4 stale entries
                                             * re-recorded, 5 slot evictions, 6 max ops, 7 max guest + stack words, 8 lookups, 9 check mismatches */
#define LP_SETS 512u      /* 2-way: 1,024 entries */
#define LP_OPS  12u
#define LP_GW   16u
#define LP_SW   8u
#define LP_WIN  0x200u     /* stack bytes below the handler's frame top (ESP0 - 8) that a recording watches */
typedef struct { uint8_t kind, stage, type, gk; uint32_t val, ga, gv; } cdw_lp_op;   /* kind 1 texture id, 2 sampler state, 3 render state;
                                                                         * gk the device wrapper's gate (cdw_lp_apply), ga / gv its cache word and value */
struct cdw_lpe {
    uint32_t v, tl, ctx, res_gen, texgen;
    uint8_t st, ok, nops, ngw, nsw, bit2, rmask, pad;
    uint32_t reg[7];                       /* eax ecx edx (always) ebx esi edi ebp (when rmask bit 0..3) */
    cdw_lp_op op[LP_OPS];
    struct { uint32_t addr, val; } gw[LP_GW];      /* addr bit 31: a byte store */
    struct { uint16_t off, pad; uint32_t val; } sw[LP_SW];   /* off: word index in the window */
};
static struct cdw_lpe cdw_lpm[LP_SETS][2];
static cdw_lp_op cdw_lp_logb[LP_OPS];
static unsigned cdw_lp_nlog, cdw_lp_bad;
static sa2v_d3d9 *cdw_lp_d;
static uint32_t cdw_lp_seq, cdw_lp_ctx_seq, cdw_lp_ctx, cdw_lp_tl;
static void cdw_lp_log(uint32_t vo, const uint32_t *a, unsigned n) {
    (void)n;
    if (cdw_lp_nlog >= LP_OPS || !cdw_lp_d) { cdw_lp_bad = 1; return; }
    cdw_lp_op *o = &cdw_lp_logb[cdw_lp_nlog++];
    o->gk = (uint8_t)cdw_lp_gk; o->ga = cdw_lp_ga; o->gv = cdw_lp_gv; cdw_lp_gk = 0;
    switch (vo) {
    case 0x104u: {     /* SetTexture(stage, texture) */
        const int64_t id = a[0] < SA2V_GFX_SAMPLERS ? sa2v_d3d9_fe_tex_id(cdw_lp_d, a[1]) : -1;
        if (id < 0) { cdw_lp_bad = 1; return; }
        o->kind = 1; o->stage = (uint8_t)a[0]; o->type = 0; o->val = (uint32_t)id; return; }
    case 0x114u:       /* SetSamplerState(stage, type, value) */
        if (a[0] >= SA2V_GFX_SAMPLERS || a[1] == 0 || a[1] >= SA2V_GFX_SS_TYPES) { cdw_lp_bad = 1; return; }
        o->kind = 2; o->stage = (uint8_t)a[0]; o->type = (uint8_t)a[1]; o->val = a[2]; return;
    case 0xE4u:        /* SetRenderState(state, value) */
        if (a[0] >= SA2V_GFX_RS) { cdw_lp_bad = 1; return; }
        o->kind = 3; o->stage = 0; o->type = (uint8_t)a[0]; o->val = a[1]; return;
    default: cdw_lp_bad = 1; return;
    }
}
/* recording only: a call the device wrapper's cache would skip, logged with its gate but not made (out of line) */
static __attribute__((noinline, cold)) void cdw_lp_hit(uint32_t vo, const uint32_t *a, unsigned n, uint32_t gk, uint32_t ga, uint32_t gv) {
    cdw_lp_gk = gk; cdw_lp_ga = ga; cdw_lp_gv = gv; cdw_lp_log(vo, a, n);
}
static __attribute__((noinline, cold)) void cdw_lp_note(uint32_t vo, uint32_t a0, uint32_t a1, uint32_t a2, uint32_t gk, uint32_t ga, uint32_t gv) {
    const uint32_t a[3] = {a0, vo == 0x104u ? a2 : a1, a2};    /* SetTexture (stage, tex) / SetSamplerState (stage, type, value) */
    cdw_lp_hit(vo, a, vo == 0x104u ? 2u : 3u, gk, ga, gv);
}
static __attribute__((noinline, cold)) void cdw_lp_rshit(const u8 *g, uint32_t dev, uint32_t state, uint32_t value) {   /* 0x869070's */
    const uint32_t a[2] = {rd32(g + rd32(g + 0x0174C1E4u) + 8u * state + 4u),
                           state == 7u ? (value != 0u) : rd32(g + rd32(g + 0x0174C1D0u) + 8u * value + 4u)};
    cdw_lp_hit(0xE4u, a, 2u, 2u, dev + 0x300u + 4u * state, value);
}
static inline uint32_t cdw_lp_mix(uint32_t h, uint32_t w) { h ^= w; h *= 0x01000193u; return h ^ (h >> 15); }
static __attribute__((noinline)) void cdw_lp_ctx_compute(const u8 *g) {
    const uint32_t dev = rd32(g + 0x01A557C0u), vt = dev ? rd32(g + dev) : 0, root = rd32(g + 0x02670544u);
    const uint32_t tl = root ? rd32(g + root + 0x20u) : 0;
    uint32_t h = 0x811C9DC5u;
    for (uint32_t a = 0x01A557A4u; a <= 0x01A557C0u; a += 4) h = cdw_lp_mix(h, rd32(g + a));   /* ov flags, keys, B8, rs, dev */
    h = cdw_lp_mix(h, vt);
    if (vt) { h = cdw_lp_mix(h, rd32(g + vt + 0xECu)); h = cdw_lp_mix(h, rd32(g + vt + 0x5Cu)); }
    if (dev) h = cdw_lp_mix(h, rd8(g + dev + 0x374u));
    h = cdw_lp_mix(h, rd32(g + 0x01A55790u));
    h = cdw_lp_mix(h, rd32(g + 0x0174C1CCu)); h = cdw_lp_mix(h, rd32(g + 0x0174C1C0u));
    h = cdw_lp_mix(h, rd32(g + 0x0174C1E4u)); h = cdw_lp_mix(h, rd32(g + 0x0174C1D0u));
    for (uint32_t a = 0x0174B310u; a < 0x0174B320u; a += 4) h = cdw_lp_mix(h, rd32(g + a));
    h = cdw_lp_mix(h, root); h = cdw_lp_mix(h, tl);
    if (tl) h = cdw_lp_mix(h, rd32(g + tl));
    cdw_lp_ctx = h; cdw_lp_tl = tl;
}
static inline uint32_t cdw_lp_texgen(const sa2v_d3d9 *d) {
    return d->stats.created[SA2V_T_TEXTURE] + d->stats.created[SA2V_T_CUBETEX] + d->stats.created[SA2V_T_VOLTEX] + d->stats.d3dx_calls;
}
/* the guest words the handler wrote (its fixed address set; the post-run memory gives the stage and the textures) */
static unsigned cdw_lp_words(const u8 *g, uint32_t st, uint32_t v, struct cdw_lpe *e) {
    uint32_t ad[64]; unsigned n = 0;
    const uint32_t dev = rd32(g + 0x01A557C0u);
    if (st == 8) {
        static const uint32_t fx[8] = {0x01A55840u, 0x01934880u, 0x01934874u, 0x01934878u, 0x01934868u, 0x01934870u, 0x0193486Cu, 0x0193487Cu};
        for (unsigned k = 0; k < 8; k++) ad[n++] = fx[k];
        const uint32_t rs = rd32(g + 0x01A557BCu), arg = rd32(g + 0x0174B310u + 4u * ((v >> 13) & 3u));
        ad[n++] = rs + 0x62Cu; ad[n++] = rs + 0x630u; ad[n++] = rs + 0x620u; ad[n++] = rs + 0x624u; ad[n++] = rs + 0x63Cu;
        if ((int32_t)arg > 1) ad[n++] = rs + 0x638u;
        if (arg >= SA2V_GFX_SAMPLERS) return 99;           /* 0x867540's stage = arg (a1 = 1): a pixel sampler 0..15 */
        (void)dev;   /* the wrapper's texture / sampler cache words: written by the gates of the ops */
    } else {
        ad[n++] = 0x019346D8u;   /* the wrapper's render-state caches and force bytes: the gates */
        (void)dev;
    }
    if (n > LP_GW) return 99;
    for (unsigned i = 0; i < n; i++) {
        e->gw[i].addr = ad[i];
        e->gw[i].val = (ad[i] & 0x80000000u) ? rd8(g + (ad[i] & 0x7FFFFFFFu)) : rd32(g + ad[i]);
    }
    return n;
}
/* an op runs exactly when the normal path's device wrapper would make its COM call (gk 1: 0x868310 / 0x868280's cache,
 * gk 2: 0x869070's cache and force byte, gk 3 / 0: always), through the front-end body the COM method runs (state, dirty
 * masks, refcounts, statistics), and leaves the wrapper's cache words as the wrapper does. EAX: the last COM call's
 * result (0) when one was made, else what the handler leaves without a call (texture: unchanged; blend: (v >> 14) & 3). */
static void cdw_lp_apply(u8 *g, regs *r, const struct cdw_lpe *e, uint32_t B, sa2v_d3d9 *d) {
    const uint32_t dev = rd32(g + 0x01A557C0u);
    const int cache = rd8(g + dev + 0x374u) != 0;
    int called = 0;
    for (unsigned i = 0; i < e->nops; i++) {
        const cdw_lp_op *o = &e->op[i];
        if (o->gk == 1u) {
            const int hit = cache && rd32(g + o->ga) == o->gv;
            wr32(g + o->ga, o->gv);
            if (hit) continue;
        } else if (o->gk == 2u && cache) {
            const uint32_t fb = dev + 0x35Cu + ((o->ga - dev - 0x300u) >> 2);
            if (rd8(g + fb)) { wr32(g + o->ga, o->gv); wr8(g + fb, 0); }
            else if (rd32(g + o->ga) == o->gv) continue;
            else wr32(g + o->ga, o->gv);
        }
        called = 1;
        if (o->kind == 1) sa2v_d3d9_fe_set_texture_id(d, o->stage, o->val);
        else if (o->kind == 2) (void)sa2v_d3d9_fe_set_sampler(d, o->stage, o->type, o->val);
        else (void)sa2v_d3d9_fe_set_rs(d, o->type, o->val);
        if (o->gk == 3u) wr32(g + o->ga, o->gv);
    }
    for (unsigned i = 0; i < e->ngw; i++) {
        const uint32_t a = e->gw[i].addr;
        if (a & 0x80000000u) wr8(g + (a & 0x7FFFFFFFu), (uint8_t)e->gw[i].val); else wr32(g + a, e->gw[i].val);
    }
    const uint32_t W = B - LP_WIN;
    for (unsigned i = 0; i < e->nsw; i++) wr32(g + W + 4u * e->sw[i].off, e->sw[i].val);
    r->eax = called ? 0u : e->st == 4 ? (e->v >> 14) & 3u : r->eax;
    r->ecx = e->reg[1]; r->edx = e->reg[2];
    if (e->rmask & 1) r->ebx = e->reg[3];
    if (e->rmask & 2) r->esi = e->reg[4];
    if (e->rmask & 4) r->edi = e->reg[5];
    if (e->rmask & 8) r->ebp = e->reg[6];
}
static inline uint32_t cdw_lp_poison(uint32_t i) { return 0x5A17C0DEu ^ (i * 0x9E3779B1u); }
#if defined(CDW_RESEARCH)
static int cdw_lp_check(u8 *g, regs *r, uint32_t ESP0, uint32_t st, uint32_t v, const struct cdw_lpe *e, sa2v_d3d9 *d);
static void cdw_lp_check_end(u8 *g, regs *r, uint32_t ESP0);
static int cdw_lp_checking;
#endif
static int cdw_lp_rec_begin(u8 *g, regs *r, uint32_t ESP0, uint32_t st, uint32_t v, struct cdw_lpe *e, uint32_t texgen);
/* returns 1 when the handler's work is done (applied, or run while recording), 0 = the caller runs it normally */
static __attribute__((noinline)) int cdw_lp_try(u8 *s, u8 *g, regs *r, uint32_t ESP0, uint32_t st, uint32_t v) {
    sa2v_d3d9 *d = cdw_lp_d;
    if (!d) return 0;
    if (cdw_lp_ctx_seq != cdw_lp_seq) { cdw_lp_ctx_compute(g); cdw_lp_ctx_seq = cdw_lp_seq; }
    const uint32_t texgen = cdw_lp_texgen(d), B = ESP0 - 8u;
    struct cdw_lpe *set = cdw_lpm[((v * 2654435761u) ^ (cdw_lp_tl >> 4) ^ (st << 9)) * 2246822519u >> 23];
    sa2v_chunkdraw_lp[8]++;
#define LP_SAME(x) ((x)->v == v && (x)->st == st && (x)->tl == cdw_lp_tl && (x)->ctx == cdw_lp_ctx)
    unsigned w = LP_SAME(&set[0]) ? 0u : LP_SAME(&set[1]) ? 1u : 2u;
    const int same = w < 2u;
    if (!same) w = !set[0].ok ? 0u : !set[1].ok ? 1u : 1u - set[0].pad;     /* a free way, else the least recently used */
    set[0].pad = (uint8_t)w;                                                 /* set[0].pad: the most recently used way */
    struct cdw_lpe *e = &set[w];
    if (same && e->ok && e->res_gen == d->res_gen && e->texgen == texgen) {
        if (st == 8 && (rd32(g + 0x01AF1960u) & 4u) != e->bit2) { sa2v_chunkdraw_lp[3]++; return 0; }
        if (st == 4) { wr32(g + ESP0 - 4u, r->esi); wr32(g + ESP0 - 8u, r->edi); }   /* cdw_blend's pushes (set-dependent values) */
#if defined(CDW_RESEARCH)
        if (cdw_lp_checking) return cdw_lp_check(g, r, ESP0, st, v, e, d);   /* 3: the walk runs the handler, then cdw_lp_end compares */
#endif
        cdw_lp_apply(g, r, e, B, d);
        sa2v_chunkdraw_lp[0]++;
        return 1;
    }
    if (same && !e->ok && e->res_gen == d->res_gen && e->texgen == texgen) return 0;   /* refused before: the handler runs */
    if (same && e->ok) sa2v_chunkdraw_lp[4]++;
    else if (e->ok && !same) sa2v_chunkdraw_lp[5]++;
    return cdw_lp_rec_begin(g, r, ESP0, st, v, e, texgen);
}
/* a recording, around the walk's own run of the handler (cdw_lp_try returned 2; one copy of the handler code, inlined in
 * the walk as without the bit): begin poisons the stack window and arms the log, cdw_lp_end reads what the run left */
static struct { struct cdw_lpe *e; uint32_t st, v, texgen, b2, gc0; regs r0; uint32_t save[LP_WIN / 4u]; } cdw_lpr;
static __attribute__((noinline)) int cdw_lp_rec_begin(u8 *g, regs *r, uint32_t ESP0, uint32_t st, uint32_t v, struct cdw_lpe *e, uint32_t texgen) {
    const uint32_t W = ESP0 - 8u - LP_WIN;
    for (uint32_t i = 0; i < LP_WIN / 4u; i++) { cdw_lpr.save[i] = rd32(g + W + 4u * i); wr32(g + W + 4u * i, cdw_lp_poison(i)); }
    cdw_lpr.e = e; cdw_lpr.st = st; cdw_lpr.v = v; cdw_lpr.texgen = texgen;
    cdw_lpr.b2 = rd32(g + 0x01AF1960u) & 4u; cdw_lpr.gc0 = cdw_gcalls; cdw_lpr.r0 = *r;
    cdw_lp_nlog = 0; cdw_lp_bad = 0;
    cdw_lp_rec = 1;
    return 2;
}
static __attribute__((noinline)) void cdw_lp_end(u8 *g, regs *r, uint32_t ESP0, int k) {
#if defined(CDW_RESEARCH)
    if (k == 3) { cdw_lp_check_end(g, r, ESP0); return; }
#else
    (void)k;
#endif
    cdw_lp_rec = 0;
    struct cdw_lpe *e = cdw_lpr.e; sa2v_d3d9 *d = cdw_lp_d;
    const uint32_t st = cdw_lpr.st, v = cdw_lpr.v, W = ESP0 - 8u - LP_WIN;
    int ok = !cdw_lp_bad && cdw_gcalls == cdw_lpr.gc0 && (rd32(g + 0x01AF1960u) & 4u) == cdw_lpr.b2;
    unsigned nsw = 0;
    for (uint32_t i = 0; i < LP_WIN / 4u; i++) {
        const uint32_t x = rd32(g + W + 4u * i);
        if (x == cdw_lp_poison(i)) { wr32(g + W + 4u * i, cdw_lpr.save[i]); continue; }
        if (nsw < LP_SW) { e->sw[nsw].off = (uint16_t)i; e->sw[nsw].pad = 0; e->sw[nsw].val = x; nsw++; } else ok = 0;
    }
    const unsigned ngw = ok ? cdw_lp_words(g, st, v, e) : 0;
    if (ngw > LP_GW) ok = 0;
    e->v = v; e->st = (uint8_t)st; e->tl = cdw_lp_tl; e->ctx = cdw_lp_ctx; e->res_gen = d->res_gen; e->texgen = cdw_lpr.texgen;
    e->ok = (uint8_t)ok;
    if (!ok) { sa2v_chunkdraw_lp[2]++; return; }
    e->nops = (uint8_t)cdw_lp_nlog; memcpy(e->op, cdw_lp_logb, sizeof(cdw_lp_op) * cdw_lp_nlog);
    e->ngw = (uint8_t)ngw; e->nsw = (uint8_t)nsw; e->bit2 = (uint8_t)cdw_lpr.b2;
    e->reg[0] = r->eax; e->reg[1] = r->ecx; e->reg[2] = r->edx;
    e->reg[3] = r->ebx; e->reg[4] = r->esi; e->reg[5] = r->edi; e->reg[6] = r->ebp;
    const regs *r0 = &cdw_lpr.r0;
    e->rmask = (uint8_t)((r->ebx != r0->ebx) | (r->esi != r0->esi) << 1 | (r->edi != r0->edi) << 2 | (r->ebp != r0->ebp) << 3);
    sa2v_chunkdraw_lp[1]++;
    if (cdw_lp_nlog > sa2v_chunkdraw_lp[6]) sa2v_chunkdraw_lp[6] = cdw_lp_nlog;
    if (ngw + nsw > sa2v_chunkdraw_lp[7]) sa2v_chunkdraw_lp[7] = ngw + nsw;
}
#if defined(CDW_RESEARCH)
#include "sa2v_gfx_tap.h"
/* SA2V_LP_CHECK=1: the apply and the real handler from the same state, compared (front end C1-C3 / C5, statistics
 * separately; guest ranges = the memhash ranges r2-r9 + 0x1934800..900 + the stack below the frame; registers). The
 * run continues with the real handler's result. */
static sa2v_fe_snap *lpk_s0, *lpk_a, *lpk_b;
static uint8_t *lpk_g0, *lpk_ga;
static uint32_t lpk_n, lpk_bad_fe, lpk_bad_stats, lpk_bad_mem, lpk_bad_reg;
static unsigned lpk_ranges(const u8 *g, uint32_t ESP0, uint32_t (*rg)[2]) {
    const uint32_t dev = rd32(g + 0x01A557C0u), rs = rd32(g + 0x01A557BCu);
    const uint32_t t[][2] = {{0x01934600u, 0x01934900u}, {0x0174F500u, 0x0174F900u}, {0x01A55700u, 0x01A55900u}, {0x025EFE00u, 0x025F0400u},
        {dev, dev + 0x400u}, {rs, rs + 0x700u}, {0x01933EF0u, 0x01933F40u}, {0x0174B300u, 0x0174B440u}, {0x01AF1940u, 0x01AF1980u},
        {ESP0 - 0x400u, ESP0 + 0x10u}};
    memcpy(rg, t, sizeof t); return sizeof t / sizeof t[0];
}
static void lpk_save(const u8 *g, uint32_t (*rg)[2], unsigned n, uint8_t *o) { for (unsigned i = 0; i < n; i++) { memcpy(o, g + rg[i][0], rg[i][1] - rg[i][0]); o += rg[i][1] - rg[i][0]; } }
static void lpk_load(u8 *g, uint32_t (*rg)[2], unsigned n, const uint8_t *o) { for (unsigned i = 0; i < n; i++) { memcpy(g + rg[i][0], o, rg[i][1] - rg[i][0]); o += rg[i][1] - rg[i][0]; } }
static struct { uint32_t st, v, nr; uint32_t rg[16][2]; regs ra; } lpk;
static int cdw_lp_check(u8 *g, regs *r, uint32_t ESP0, uint32_t st, uint32_t v, const struct cdw_lpe *e, sa2v_d3d9 *d) {
    if (!lpk_s0) { lpk_s0 = calloc(1, sizeof *lpk_s0); lpk_a = calloc(1, sizeof *lpk_a); lpk_b = calloc(1, sizeof *lpk_b); lpk_g0 = malloc(1u << 16); lpk_ga = malloc(1u << 16); }
    lpk.nr = lpk_ranges(g, ESP0, lpk.rg); lpk.st = st; lpk.v = v;
    sa2v_fe_snap_take(d, lpk_s0, NULL, 0); lpk_save(g, lpk.rg, lpk.nr, lpk_g0);
    const regs r0 = *r;
    cdw_lp_apply(g, r, e, ESP0 - 8u, d);
    lpk.ra = *r;
    sa2v_fe_snap_take(d, lpk_a, NULL, 0); lpk_save(g, lpk.rg, lpk.nr, lpk_ga);
    if (sa2v_fe_snap_restore(d, lpk_s0, NULL, 0)) { fprintf(stderr, "CHUNKDRAW LP CHECK: snapshot restore failed\n"); exit(3); }
    lpk_load(g, lpk.rg, lpk.nr, lpk_g0); *r = r0;
    return 3;
}
static void cdw_lp_check_end(u8 *g, regs *r, uint32_t ESP0) {
    (void)ESP0;
    sa2v_d3d9 *d = cdw_lp_d; const uint32_t st = lpk.st, v = lpk.v; const regs ra = lpk.ra;
    sa2v_fe_snap_take(d, lpk_b, NULL, 0);
    lpk_n++;
    char why[192]; int c = sa2v_fe_snap_cmp(lpk_b, lpk_a, NULL, 0, why, sizeof why);
    if (c) { if (lpk_bad_fe++ < 10) fprintf(stderr, "CHUNKDRAW LP CHECK FE C%d st %u v %08x: %s\n", c, st, v, why); }
    { uint8_t *p = lpk_ga; for (unsigned i = 0; i < lpk.nr; i++) {
        for (uint32_t a = lpk.rg[i][0]; a < lpk.rg[i][1]; a += 4, p += 4) {
            uint32_t x; memcpy(&x, p, 4);
            if (x != rd32(g + a)) { if (lpk_bad_mem++ < 20) fprintf(stderr, "CHUNKDRAW LP CHECK MEM st %u v %08x range %u addr %08x apply %08x real %08x\n", st, v, i, a, x, rd32(g + a)); }
        } } }
    if (ra.eax != r->eax || ra.ecx != r->ecx || ra.edx != r->edx || ra.ebx != r->ebx || ra.esi != r->esi || ra.edi != r->edi || ra.ebp != r->ebp) {
        if (lpk_bad_reg++ < 10) fprintf(stderr, "CHUNKDRAW LP CHECK REGS st %u v %08x apply/real eax %x/%x ecx %x/%x edx %x/%x ebx %x/%x esi %x/%x edi %x/%x ebp %x/%x\n", st, v,
            ra.eax, r->eax, ra.ecx, r->ecx, ra.edx, r->edx, ra.ebx, r->ebx, ra.esi, r->esi, ra.edi, r->edi, ra.ebp, r->ebp); }
    sa2v_chunkdraw_lp[9] = lpk_bad_fe + lpk_bad_mem + lpk_bad_reg;
    sa2v_chunkdraw_lp[10] = lpk_n;
}
#endif
/* per 0x42BED0 call inside the land pass: a new model (the context hash is recomputed at its first handler) */
static inline int cdw_lp_model(void) {
    if (__builtin_expect(!cdw_lp_d, 0)) {
        sa2v_rt *rt = cdw_rt_of();
        cdw_lp_d = rt ? sa2v_d3d9_of(rt) : NULL;
#if defined(CDW_RESEARCH)
        cdw_lp_checking = getenv("SA2V_LP_CHECK") && atoi(getenv("SA2V_LP_CHECK"));
#endif
    }
    cdw_lp_seq++;
    return cdw_lp_d != NULL;
}
#define CDW_LP_ON() ((sa2v_chunkdraw_mode & CDW_LP) && sa2v_cdw_land > 0 && cdw_lp_model())
/* the Vita log line at exit (poc/sa2v-vita main.c, next to the PKT line; zeros when the bit is off) */
void sa2v_lp_report(void (*sink)(const char *)) {
    char l[320];
    snprintf(l, sizeof l, "LP (chunkdraw bit 1048576): lookups %u applied %u recorded %u refused %u bit-4 transitions %u stale %u evictions %u "
             "max ops %u max words %u table %u bytes", sa2v_chunkdraw_lp[8], sa2v_chunkdraw_lp[0], sa2v_chunkdraw_lp[1], sa2v_chunkdraw_lp[2],
             sa2v_chunkdraw_lp[3], sa2v_chunkdraw_lp[4], sa2v_chunkdraw_lp[5], sa2v_chunkdraw_lp[6], sa2v_chunkdraw_lp[7], (unsigned)sizeof cdw_lpm);
    sink(l);
}
#else
#define CDW_LP_ON() 0
static inline int cdw_lp_try(u8 *s, u8 *g, regs *r, uint32_t ESP0, uint32_t st, uint32_t v) { (void)s; (void)g; (void)r; (void)ESP0; (void)st; (void)v; return 0; }
static inline void cdw_lp_end(u8 *g, regs *r, uint32_t ESP0, int k) { (void)g; (void)r; (void)ESP0; (void)k; }
#endif

/* guest 0x0042BDB0 (eax -> {entries, count}), called with ESP = esp (the return address goes to esp - 4). The guest's
 * frame is written as the guest writes it (return address, saved EBX/ESI/EDI, handler arguments): handlers read
 * stack neighbours of their locals as constant data (unset lanes of a register). */
CDW_GLOBAL uint32_t sa2v_cdw_st8_addr;   /* Wave 66B: guest addr of state-8 texture param for land_bake dynamic stage-0 textures */
static void cdw_42bdb0(u8 *s, u8 *g, regs *r, uint32_t esp, uint32_t list, uint32_t ret, int lp) {
    uint32_t ents = rd32(g + list), cnt = rd32(g + list + 4);
    wr32(g + esp - 4u, ret); wr32(g + esp - 8u, r->ebx); wr32(g + esp - 0x0Cu, r->esi);
    if ((int32_t)cnt > 0) wr32(g + esp - 0x10u, r->edi);
    const uint32_t sp = esp - 4 - 12;      /* below the return address and the saved EBX, ESI, EDI */
    for (; (int32_t)cnt > 0; cnt--, ents += 8) {
        const uint32_t st = rd8(g + ents), v = rd32(g + ents + 4);
        if (st == 8u && (((v >> 13) & 3u) == 0u)) sa2v_cdw_st8_addr = ents + 4u;
        const uint32_t ca = 0x019346E8u + 4u * st, fa = 0x01934714u + 4u * st;
        const uint32_t diff = (rd32(g + ca) ^ v) | rd32(g + fa);
        wr32(g + ca, v); wr32(g + fa, 0);
        PKC_ENTRY(st, v, diff);
        if (!diff) continue;
        const uint32_t h = rd32(g + 0x0174B334u + 4u * st);
        if (st < 8 && (st <= 1 || st >= 6) && h == cdw_handler_va[st <= 1 ? st : st - 4] && cdw_handler_native(g, st, v)) {
            sa2v_chunkdraw_counts[7]++;
            PKC_HDONE(st, 1);
            continue;
        }
        PKC_SRC(st);
        /* the guest's registers at `call eax` (0x42BDF3): eax = handler, ecx = state, edx = value, ebx = entries left,
         * esi = the entry, edi = the force flag's address; EBP is 0x42BED0's */
        r->eax = h; r->ecx = st; r->edx = v; r->ebx = cnt; r->esi = ents; r->edi = fa;
        wr32(g + sp - 4, diff); wr32(g + sp - 8, v);
        const uint32_t ESP0 = sp - 12u;    /* the handler's entry ESP */
        wr32(g + ESP0, 0x0042BDF5u);
        NT_BEGIN();
        int done = 0;
        PS_BEGIN(st == 8 ? PS_TEX : st == 10 ? PS_CB10 : st == 4 ? PS_BLEND : PS_LCA);
        if ((sa2v_chunkdraw_mode & CDW_GC)) {
            if (st == 8 && h == 0x0042BC40u) {
                wr32(g + ESP0 - 4u, cnt);                       /* 0x42BC40: push ebx; push ecx (the argument) */
                wr32(g + ESP0 - 8u, (v >> 13) & 3u);
                const int k = lp ? cdw_lp_try(s, g, r, ESP0, 8, v) : 0;
                if (k != 1) { cdw_texture(s, g, r, ESP0 - 8u, v); if (k) cdw_lp_end(g, r, ESP0, k); }
                done = 1;
            } else if (st == 2 && h == 0x0042B7E0u) done = cdw_lighting(s, g, r, ESP0, v, diff);
            else if (st == 9 && h == 0x0042BC70u) done = cdw_cb9(s, g, r, ESP0, v);
            else if (st == 10 && h == 0x0042BD50u) done = cdw_cb10(s, g, r, ESP0, v);
            else if (st == 4 && h == 0x0042BBB0u) {
                const int k = lp ? cdw_lp_try(s, g, r, ESP0, 4, v) : 0;
                if (k != 1) { cdw_blend(s, g, r, ESP0, v); if (k) cdw_lp_end(g, r, ESP0, k); }
                done = 1;
            }
            else if (st == 5 && h == 0x0042BA60u) done = cdw_ambient(s, g, r, ESP0, v);
        }
        PS_END();
        if (!done) { vcall(s, g, r, sp - 8, 0x0042BDF5u, h); sa2v_chunkdraw_counts[6]++; }
        else sa2v_chunkdraw_counts[7]++;
        PKC_HDONE(st, done); PKC_SRC(31);
        if (st < 11) NT_END(T_H0 + st);
    }
}

/* the device wrapper's 0x867FB0 (thiscall; dev, 7 args) for the non-indexed case a5 == 0: stream source 0 (cache
 * [dev+64h] when [dev+374h]), declaration (cache [dev+60h]), DrawPrimitive. COM calls at the guest's return addresses. */
#if !defined(CDW_CAPTURE)
static int l3_direct, l3_vdraw;   /* land-native v3 M4 (sa2v_ln3.inc): 1 while a land model runs land_nat3=3 / 2 */
static int l3_draw_vb(u8 *g, uint32_t dev, uint32_t a1, uint32_t fmt, uint32_t vbp, uint32_t stride, int32_t pc, uint32_t a3);
static void l3_draw_check(u8 *g, uint32_t a1, uint32_t vbp, uint32_t stride);
#endif
static __attribute__((noinline)) void cdw_draw_vb_b(u8 *s, u8 *g, regs *r, uint32_t esp, uint32_t dev, uint32_t a1, uint32_t fmt, uint32_t vbp, uint32_t stride,
                        int32_t n, uint32_t a3);
#if !defined(CDW_CAPTURE)
#include "sa2v_nltime.h"
#endif
/* the element draw; nl_time: timed as NLT_FEDRAW (stream / declaration / DrawPrimitive incl. the backend record) */
static inline __attribute__((always_inline)) void cdw_draw_vb(u8 *s, u8 *g, regs *r, uint32_t esp, uint32_t dev, uint32_t a1, uint32_t fmt, uint32_t vbp, uint32_t stride,
                        int32_t n, uint32_t a3) {
#if !defined(CDW_CAPTURE)
    if (__builtin_expect(sa2v_nlt_on, 0)) { NLT_T0(); cdw_draw_vb_b(s, g, r, esp, dev, a1, fmt, vbp, stride, n, a3); NLT_T1(NLT_FEDRAW); return; }
#endif
    cdw_draw_vb_b(s, g, r, esp, dev, a1, fmt, vbp, stride, n, a3);
}
static __attribute__((noinline)) void cdw_draw_vb_b(u8 *s, u8 *g, regs *r, uint32_t esp, uint32_t dev, uint32_t a1, uint32_t fmt, uint32_t vbp, uint32_t stride,
                        int32_t n, uint32_t a3) {   /* noinline: one copy (three call sites in the hot loop; round 11 I-cache) */
    int32_t pc = 0;     /* 0x85E770(edx = fmt, ecx = a7, esi = a4) */
    switch (fmt) {
    case 0: pc = n; break;
    case 1: pc = n >= 0 ? (n >> 1) : (n / 2); break;
    case 2: pc = n - 1; break;
    case 3: pc = n >= 0 ? (int32_t)((uint32_t)n / 3u) : (n / 3); break;
    case 4: case 5: pc = n - 2; break;
    default: pc = 0; break;
    }
#if !defined(CDW_CAPTURE)
    if (__builtin_expect(l3_direct, 1) && l3_draw_vb(g, dev, a1, fmt, vbp, stride, pc, a3)) return;   /* M4: straight into the FE bodies */
#endif
    const uint32_t d3d = rd32(g + dev + 0x38u), cache = rd8(g + dev + 0x374u);
    if (!(cache && rd32(g + dev + 0x64u) == vbp)) {                       /* 0x868400(ecx = vb, esi = dev, edi = 0, 0) */
        const uint32_t a[4] = {0, vbp, 0, stride};
        com(s, g, r, esp, 0x00868430u, d3d, 0x190u, a, 4);
    }
    wr32(g + dev + 0x64u, vbp);
    if (a1) {
        const uint32_t decl = rd32(g + a1 + 0x1Cu);
        if (!(cache && rd32(g + dev + 0x60u) == decl)) com(s, g, r, esp, 0x00868005u, d3d, 0x15Cu, &decl, 1);
        wr32(g + dev + 0x60u, decl);
    } else {
        const uint32_t z = 0;
        com(s, g, r, esp, 0x0086801Au, d3d, 0x15Cu, &z, 1);
        wr32(g + dev + 0x60u, 0);
    }
    const uint32_t a[3] = {rd32(g + rd32(g + 0x0174C1D4u) + 8u * fmt + 4u), a3, (uint32_t)pc};
    cz_draw(g, a1, fmt, a[0], stride, (uint32_t)n);
    /* CDW_CULL (Phase 2f, sa2v_cull.h): a draw proved to produce no pixel is issued exactly as always (same route, guest
     * stack words, counters, return value) with the front end armed to skip its body (backend draw, stats, dirty clear) */
    extern void (*sa2v_d3d9_lbk_tap)(int, const sa2v_gfx_state *, const sa2v_gfx_draw *) __attribute__((weak));
    sa2v_d3d9 *cd = NULL; int cdt = -1; uint64_t cdt0 = 0;
    if ((sa2v_chunkdraw_mode & CDW_CULL) && !(&sa2v_d3d9_lbk_tap && sa2v_d3d9_lbk_tap)) {
        sa2v_rt *crt = cdw_rt_of();
        cd = crt ? sa2v_d3d9_of(crt) : NULL;
        if (cd && !cd->cull_req) { cdt = sa2v_cull_test(cd, a[0], a[1], a[2]); cdt0 = sa2v_cull_clock(); }
        if (cdt == 1) cd->cull_req = 1u; else cd = NULL;
    }
    com(s, g, r, esp, 0x0086808Bu, d3d, 0x144u, a, 3);
    if (cd) cd->cull_req = 0;
    if (cdt >= 0) sa2v_cull_site(0, cdt, cdt0);
#if !defined(CDW_CAPTURE)
    if (__builtin_expect(l3_vdraw, 0)) l3_draw_check(g, a1, vbp, stride);
#endif
}
static void cdw_867fb0(u8 *s, u8 *g, regs *r, uint32_t esp, uint32_t dev, uint32_t a1, uint32_t vb, uint32_t a3, uint32_t a4,
                       uint32_t a7) {
    cdw_draw_vb(s, g, r, esp, dev, a1, rd32(g + vb + 0x4Cu), rd32(g + vb + 0x0Cu), rd32(g + vb + 0x54u),
                (int32_t)a7 > 0 ? (int32_t)a7 : (int32_t)a4, a3);
}

/* guest 0x0041BE30(elem, 1) for an element that has its vertex buffer ([e+18h] != 0); returns 0 when the guest must run */
static int cdw_41be30(u8 *s, u8 *g, regs *r, uint32_t esp, uint32_t e) {
    const uint32_t vb = rd32(g + e + 0x18u);
    if (!vb) return 0;
    const uint32_t dev = rd32(g + 0x01A557C0u);
    const uint32_t m = rd32(g + rd32(g + dev) + 0x40u);
    if (m != 0x00867FB0u) return 0;
    cdw_867fb0(s, g, r, esp, dev, rd32(g + e), vb, 0, rd32(g + vb + 0x50u), 0);
    return 1;
}

/* ---- the display-list cache lookup memo (chunkdraw bit CDW_MEMO). The std::map at 0x1AF10C4 gains nodes only
 * (0x4210A0 insert from 0x41C9B0) and loses them only in 0x41C150, which clears it (and the chunk map 0x1AF1860): the
 * only code referring to the map besides 0x41C8A0's lookup and the static constructor/destructor (VERIFIED by every
 * reference to 0x1AF10C4 in the image). So a node found for a key stays the lookup's answer (keys are unique) until
 * the next 0x41C150; the wrapper of 0x41C150 below bumps cdw_map_epoch, which invalidates every memo entry. A hit is
 * also checked against the node itself (key, not the nil node). Needs the renamed body cdx_41c150 (Vita:
 * objcopy --redefine-sym sub_41c150=cdx_41c150, SA2V_HAVE_CDX_41C150); without it the bit is ignored. */
#if defined(SA2V_HAVE_CDX_41C150) || defined(CDW_RESEARCH)
#define CDW_HAVE_MEMO 1
#if defined(CDW_CAPTURE)
extern uint32_t cdw_map_epoch;                 /* the packet build shares the epoch (sa2v_packet.c) */
#else
uint32_t cdw_map_epoch = 1;                    /* not static: shared with the packet build (sa2v_packet.c, CDW_CAPTURE) */
static void cdw_nd_release_all(u8 *s, u8 *g);
void *cdx_41c150(void *state, uint32_t pc, void *memory);
void *sub_41c150(void *state, uint32_t pc, void *memory) {
    sa2v_rt *rt = cdw_rt_of();
    sa2v_d3d9 *d = rt ? sa2v_d3d9_of(rt) : NULL;
    sa2v_d3d9_comlive_event(d, "stage-cache-before");
#if defined(CDW_RESEARCH)
    if (sa2v_chunkdraw_stats) fprintf(stderr, "CHUNKDRAW 0x41C150 (cache clear) at guest frame %u, epoch %u\n",
                                      rd32((const u8 *)memory + CDW_FRAME_COUNTER), cdw_map_epoch);
#endif
    cdw_nd_release_all((u8 *)state, (u8 *)memory);    /* the per-node side table and bit 256's merged buffers go with the nodes */
    /* audit 1219: the port also calls 0x41C150 mid-stage (costume swap, Super on/off: gc_call pushes the glue sentinel
     * 0xFFFFFFF0 as the return address). Only the game's own callers (0x439C85, 0x43D628) are a stage unload, so only
     * they drop the land/object/anim-replay pools; a mid-stage call keeps them (no rebake hitch). */
    if (rd32((const u8 *)memory + rd32((const u8 *)state + N_ESP)) != 0xFFFFFFF0u) {
        extern void sa2v_lbk_release_pools(void) __attribute__((weak));
        extern void sa2v_ow_release_pools(void) __attribute__((weak));
        extern void sa2v_ar_release_level(void) __attribute__((weak));
        extern void sa2v_arb_release_level(void) __attribute__((weak));
        extern void sa2v_gfx_thread_fence_active(void) __attribute__((weak));
        extern void sa2v_gfx_thread_flush_deferred_active(void) __attribute__((weak));
        extern void sa2v_stage_exit_mark_unload(void) __attribute__((weak));
        if (&sa2v_stage_exit_mark_unload) sa2v_stage_exit_mark_unload();
        if (&sa2v_lbk_release_pools) sa2v_lbk_release_pools();
        if (&sa2v_ow_release_pools) sa2v_ow_release_pools();
        if (&sa2v_ar_release_level) sa2v_ar_release_level();
        if (&sa2v_arb_release_level) sa2v_arb_release_level();
        /* Drain queued R_RES_DESTROY records AND immediately reclaim deferred CDRAM frees so menu preload starts with a clean pool. */
        if (&sa2v_gfx_thread_flush_deferred_active) sa2v_gfx_thread_flush_deferred_active();
        else if (&sa2v_gfx_thread_fence_active) sa2v_gfx_thread_fence_active();
    }
    cdw_map_epoch++;
    void *r = cdx_41c150(state, pc, memory);
    cdw_map_epoch++;
    sa2v_d3d9_comlive_event(d, "stage-cache-after");
    return r;
}

/* 2026-12-29 Chao Jewel Cup CDRAM/COM leak & stale-key fix:
 * Moving between Chao Garden <-> Race Lobby <-> Race Courses stays in CurrentLevel == 90, so SA2 never calls
 * sub_41c150 (full stage exit). Each race frees its LandTable (0x52CE10) and loads a new ChaoSetRace*.bin into
 * guest heap [0x1A5AF24], leaking 0x1AF10C4 display-list VBs, cdw_nd merged VBs, LB.pool (16 MB), OW.pool (16 MB),
 * and anim-replay pools until CDRAM exhausts (yellow/grey stand-in rectangles) and COM/LPDDR freezes.
 * Wrapping RaceStageUnload (0x52CE10) and ChaoAreaChange (0x52B030) runs the full cache/pool cleanup cleanly. */
static void cdw_chao_area_cleanup(void *state, void *memory) {
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    sa2v_rt *rt = cdw_rt_of();
    sa2v_d3d9 *d = rt ? sa2v_d3d9_of(rt) : NULL;
    sa2v_d3d9_comlive_event(d, "chao-area-before");
    cdw_nd_release_all(s, g);
    {
        extern void sa2v_lbk_release_pools(void) __attribute__((weak));
        extern void sa2v_ow_release_pools(void) __attribute__((weak));
        extern void sa2v_ar_release_level(void) __attribute__((weak));
        extern void sa2v_arb_release_level(void) __attribute__((weak));
        extern void sa2v_gfx_thread_fence_active(void) __attribute__((weak));
        extern void sa2v_gfx_thread_flush_deferred_active(void) __attribute__((weak));
        if (&sa2v_lbk_release_pools) sa2v_lbk_release_pools();
        if (&sa2v_ow_release_pools) sa2v_ow_release_pools();
        if (&sa2v_ar_release_level) sa2v_ar_release_level();
        if (&sa2v_arb_release_level) sa2v_arb_release_level();
        if (&sa2v_gfx_thread_flush_deferred_active) sa2v_gfx_thread_flush_deferred_active();
        else if (&sa2v_gfx_thread_fence_active) sa2v_gfx_thread_fence_active();
    }
    /* Clear GC display-list VB map 0x1AF10C4 (0-arg __cdecl): preserve guest registers and push sentinel ret addr. */
    cdw_map_epoch++;
    const uint32_t eax0 = rd32(s + N_EAX), ecx0 = rd32(s + N_ECX), edx0 = rd32(s + N_EDX), esp0 = rd32(s + N_ESP);
    wr32(s + N_ESP, esp0 - 4u);
    wr32(g + (esp0 - 4u), 0xFFFFFFF0u);
    (void)cdx_41c150(state, 0x0041C150u, memory);
    wr32(s + N_ESP, esp0); wr32(s + N_EAX, eax0); wr32(s + N_ECX, ecx0); wr32(s + N_EDX, edx0);
    cdw_map_epoch++;
    {
        extern void sa2v_gfx_thread_fence_active(void) __attribute__((weak));
        extern void sa2v_gfx_thread_flush_deferred_active(void) __attribute__((weak));
        if (&sa2v_gfx_thread_flush_deferred_active) sa2v_gfx_thread_flush_deferred_active();
        else if (&sa2v_gfx_thread_fence_active) sa2v_gfx_thread_fence_active();
    }
    sa2v_d3d9_comlive_event(d, "chao-area-after");
}
void *__real_sub_52ce10(void *state, uint32_t pc, void *memory);
void *__wrap_sub_52ce10(void *state, uint32_t pc, void *memory) {
    void *r = __real_sub_52ce10(state, pc, memory);
    cdw_chao_area_cleanup(state, memory);
    return r;
}
void *__real_sub_52b030(void *state, uint32_t pc, void *memory);
void *__wrap_sub_52b030(void *state, uint32_t pc, void *memory) {
    void *r = __real_sub_52b030(state, pc, memory);
    cdw_chao_area_cleanup(state, memory);
    return r;
}
#endif
#endif
#if defined(CDW_HAVE_MEMO)
#define CDW_MEMO_N 1024u    /* sets of 2 (key, node) entries: 16 KB (fits the L1 data cache with room to spare) */
static struct { uint32_t key, node; } cdw_memo[CDW_MEMO_N][2];
static uint32_t cdw_memo_epoch;    /* the map epoch the table holds; another one empties it */
static inline uint32_t cdw_memo_slot(uint32_t key) { return ((key >> 2) * 2654435761u) >> 22; }   /* 10 bits */
#endif
static uint32_t cdw_memo_get(const u8 *g, uint32_t key) {
#if defined(CDW_HAVE_MEMO)
    if (!(sa2v_chunkdraw_mode & CDW_MEMO)) return 0;
    if (cdw_memo_epoch != cdw_map_epoch) { memset(cdw_memo, 0, sizeof cdw_memo); cdw_memo_epoch = cdw_map_epoch; return 0; }
    const uint32_t i = cdw_memo_slot(key);
    const unsigned w = cdw_memo[i][1].key == key;
    if (cdw_memo[i][w].key != key || !key) return 0;
    const uint32_t n = cdw_memo[i][w].node;
    if (rd32(g + n + 0x0Cu) != key || rd8(g + n + 0x31u)) return 0;
    sa2v_chunkdraw_counts[5]++;
    return n;
#else
    (void)g; (void)key; return 0;
#endif
}
static void cdw_memo_put(uint32_t key, uint32_t node) {
#if defined(CDW_HAVE_MEMO)
    if (!(sa2v_chunkdraw_mode & CDW_MEMO) || cdw_memo_epoch != cdw_map_epoch) return;
    const uint32_t i = cdw_memo_slot(key);
    if (cdw_memo[i][0].key != key) cdw_memo[i][1] = cdw_memo[i][0];   /* way 0 = the most recent */
    cdw_memo[i][0].key = key; cdw_memo[i][0].node = node;
#else
    (void)key; (void)node;
#endif
}

/* ---- chunkdraw bit CDW_MERGE (256): one draw per two-element display-list node. The host census (tools/chunkdraw/README.md
 * 11): a cached node has one or two elements, and the second is always the other primitive type (a GX display list
 * converts to one triangle list + one triangle strip), so same-type concatenation would merge nothing. Instead the
 * strip's triangles are written as list triangles (even t: t,t+1,t+2; odd t: t+1,t,t+2 = the strip's facing; a
 * triangle with two byte-identical vertices has zero area and is dropped) next to the list's vertices, in the node's
 * element order, in ONE vertex buffer drawn as one TRIANGLELIST: the same triangles in the same order, so the z order
 * inside the node is unchanged; nothing is merged across nodes or models (a state call may come between them). Built
 * once per node through the same COM path as the guest's own calls (CreateVertexBuffer with the first element's
 * usage/FVF/pool, Lock, Unlock), read from the elements' buffer stores, remembered by node address until the next
 * 0x41C150 (cache clear), where the buffers are released. Without bit 2048 every hit re-checks the node's two elements'
 * words (the round-6 re-check), a changed node is rebuilt; every merged draw checks that both declarations agree.
 * Needs CDW_HAVE_MEMO (the clear hook). */
#define CDW_NODETAB 2048
struct cdw_nd_elem { uint32_t vbp, fmt_st, count, a1; };    /* D3D vertex buffer, primitive | stride << 16, vertex count, decl object */
struct cdw_nd;                                               /* below; only with CDW_HAVE_MEMO (builds without the clear hook walk every hit) */
#if defined(CDW_HAVE_MEMO)
/* ---- the per-node side table (round 11, 2026-10-27; chunkdraw bit CDW_NODETAB 2048, needs CDW_GC + the clear hook; also the
 * home of bit 256's merged buffers). What the hit path otherwise chases per mesh set after the memo gave it the node: the
 * list proxy and its target (two dependent lines, the checked-iterator sanity test), then per element the list node (its
 * record at +8: the decl object at +0, the VB wrapper at +18h) and the VB wrapper (+0Ch the D3D buffer, +4Ch primitive,
 * +50h count, +54h stride) = two more lines per element, 1.3 elements per node (census, README 11). With the bit, the
 * table entry (keyed by the node address, one 64-byte line) holds those words from the first replay of the node in a
 * map epoch and the hit reads it instead. Why that is exact (disassembly 2026-10-27, tools/chunkdraw/README.md 17):
 * - 0x41C8A0 (the lookup) returns 1 for every key it finds and replays the node's elements with 0x41BE30(e, 1); so
 *   0x41C9B0's miss path runs only for an absent key, and it splices its local list (at most one TRIANGLELIST element
 *   and one TRIANGLESTRIP element, each given its vertex buffer by 0x41BE30(e, 1) BEFORE 0x422590 copies it into a list
 *   node) into the map node that 0x4210A0 creates for that key: a node's elements are fixed at its creation.
 * - 0x41BE30(e, 1) with [e+18h] != 0 only reads (the draw through the wrapper's +40h); it writes the element only when
 *   [e+18h] == 0 (the creation branch), which the native never lets through (every element must have its buffer).
 * - The VB wrapper (vtable 0x900488, 5Ch bytes) is constructed only at 0x41BEF1 and filled only at 0x41BF15 (0x85EC90:
 *   +4Ch/+50h/+54h once, +0Ch through the device holder's +124h, whose only caller is 0x85EC90), both in that creation
 *   branch (VERIFIED by a scan of every call/jmp rel32 and every load of [r+124h] in .text); it has no lost-device
 *   method (its vtable: deleting destructor, size, IsCreated), and the port's TestCooperativeLevel always returns D3D_OK
 *   and Reset keeps every resource (runtime/d3d9/sa2v_d3d9.c).
 * - The map 0x1AF10C4 is referenced only by 0x41C150 (clear: destroys every node, element and VB wrapper), 0x41C8A0,
 *   0x41C9B0 and the static constructor/destructor; 0x41C150 is hooked (cdw_nd_release_all, the epoch).
 * The decl object at [e] is a pointer the table keeps; its D3D declaration [a1+1Ch] is still read at each draw. Without
 * the bit, the walk and bit 256's re-check of a held entry run on every hit, as in rounds 6-10. */
#define CDW_ND_N 2048u
struct cdw_nd {
    uint32_t node, epoch, n;                   /* n: elements held, 1 or 2 (0 = not held: more than two, or not filled yet) */
    uint32_t mg_state, mg_vbp, mg_nv, mg_stride;        /* bit 256: 0 untried / 1 built / 2 refused; the merged buffer, its vertices, stride */
    uint32_t key;                              /* bit 8192: the display-list address (0x41C8A0's map key) whose node this is; 0 = keyed by node */
    struct cdw_nd_elem e[2];
} __attribute__((aligned(64)));              /* one 64-byte line (two on the A9's 32-byte lines, adjacent) */
/* not static: shared with the packet build (sa2v_packet.c compiles this file again with CDW_CAPTURE) */
#if defined(CDW_CAPTURE)
extern struct cdw_nd cdw_nd[CDW_ND_N];
extern uint32_t cdw_nd_used;
#else
struct cdw_nd cdw_nd[CDW_ND_N];               /* 64 B x 2048 = 128 KB */
uint32_t cdw_nd_used;
uint32_t sa2v_cdw_mg_last_f, sa2v_cdw_mg_cnt_f;   /* the lazy-merge budget (<= 2 builds per frame), shared with the packet build */
#endif
/* ce60-mbake: the held entry's whole state as one word (a model bake replays the draws one held entry gave: the entry is an input) */
static inline uint32_t cdw_nd_sig(const struct cdw_nd *nd) {
    const uint32_t *w = (const uint32_t *)(const void *)nd; uint32_t h = 2166136261u;
    for (uint32_t i = 0; i < (8u + 2u * sizeof(struct cdw_nd_elem) / 4u); i++) h = (h ^ w[i]) * 16777619u;
    return h;
}
#if defined(CDW_CAPTURE)   /* (defined in the packet build: the one build that always has the table when the memo is on) */
uint32_t sa2v_cdw_nd_sig_at(uint32_t i);
uint32_t sa2v_cdw_nd_sig_at(uint32_t i) { return i < CDW_ND_N ? cdw_nd_sig(&cdw_nd[i]) : 0u; }
#endif
static inline uint32_t cdw_nd_slot(uint32_t node) { return ((node >> 3) * 2654435761u) >> 21; }   /* 11 bits */
static struct cdw_nd *cdw_nd_find(uint32_t node) {
    uint32_t i = cdw_nd_slot(node);
    for (unsigned t = 0; t < 16; t++, i = (i + 1u) & (CDW_ND_N - 1u)) {
        struct cdw_nd *e = &cdw_nd[i];
        if (e->node == node) return e;
        if (!e->node) { if (cdw_nd_used >= CDW_ND_N * 3u / 4u) return NULL; cdw_nd_used++; sa2v_chunkdraw_nd[1]++; e->node = node; return e; }
    }
    return NULL;
}
/* ---- chunkdraw bit CDW_KEYTAB 8192 (round 14, 2026-10-28; needs CDW_NODETAB 2048 and CDW_MEMO 4): the same table, but
 * slotted and matched by the display-list address (the key 0x41C8A0 looks up), with the node address in the entry. The
 * hit with 2048 alone chases three dependent lines before its first draw: the memo slot (key -> node), the node itself
 * (+0Ch key, +31h nil flag: the memo's belt-and-braces check) and then the table entry found by the node's address.
 * With 8192 the key alone gives the entry: one probe, the words of the draws in the same 64 bytes; the node line is only
 * written (the frame stamp +2Ch, as before). Why skipping the node's key / nil check is exact: within a map epoch the
 * key -> node answer cannot change (the map gains nodes only by 0x4210A0 inserts of absent keys from 0x41C9B0's miss
 * path, std::map nodes never move, and nodes are destroyed only in 0x41C150, which is hooked: cdw_nd_release_all zeroes
 * the table and the epoch moves; tools/chunkdraw/README.md 17); the entry is filled only after the lower_bound walk or
 * the memo (itself checked against the node) gave that node for that key in this epoch. Research check:
 * SA2V_CHUNKDRAW_MEMOCHECK=1 re-walks the map on every keyed hit and counts a different node as a memo mismatch. */
#define CDW_KEYTAB 8192
static inline uint32_t cdw_nk_slot(uint32_t key) { return ((key >> 2) * 2654435761u) >> 21; }   /* 11 bits */
static __attribute__((noinline)) struct cdw_nd *cdw_nk_probe(uint32_t key) {   /* the entry for this key past its home slot */
    uint32_t i = cdw_nk_slot(key);
    for (unsigned t = 1; t < 16; t++) {
        i = (i + 1u) & (CDW_ND_N - 1u);
        struct cdw_nd *e = &cdw_nd[i];
        if (e->key == key) return e;
        if (!e->node) return NULL;
    }
    return NULL;
}
static inline struct cdw_nd *cdw_nk_get(uint32_t key) {      /* the hit: a held entry for this key, else NULL (no insert) */
    struct cdw_nd *e = &cdw_nd[cdw_nk_slot(key)];             /* the home slot (the table is ~1/3 full: most keys are there) */
    if (e->key != key) e = e->node ? cdw_nk_probe(key) : NULL;
    return e && e->n && e->epoch == cdw_map_epoch ? e : NULL;
}
static __attribute__((noinline)) struct cdw_nd *cdw_nk_find(uint32_t key, uint32_t node) {   /* the slow path: the entry for (key, node), taken if absent */
    uint32_t i = cdw_nk_slot(key);
    for (unsigned t = 0; t < 16; t++, i = (i + 1u) & (CDW_ND_N - 1u)) {
        struct cdw_nd *e = &cdw_nd[i];
        if (e->key == key) return e->node == node ? e : NULL;    /* another node for the key in one epoch: impossible (above); not used */
        if (!e->node) { if (cdw_nd_used >= CDW_ND_N * 3u / 4u) return NULL; cdw_nd_used++; sa2v_chunkdraw_nd[1]++; e->node = node; e->key = key; return e; }
    }
    return NULL;
}
#if !defined(__arm__) && !defined(CDW_CAPTURE)   /* (host sizing: not in the packet capture build) */
/* distinct opaque land nodes seen, their vertex bytes / vertices (what a static copy would hold): sa2v_nl_nodes / bytes / verts */
static uint32_t nl_seen[8192];
static void nl_node_seen(uint32_t lb, const struct cdw_nd *nd) {
    uint32_t h = (lb * 2654435761u) >> 19;
    for (uint32_t t = 0; t < 8192u; t++, h = (h + 1u) & 8191u) {
        if (nl_seen[h] == lb) return;
        if (!nl_seen[h]) {
            nl_seen[h] = lb; sa2v_nl_nodes++;
            for (uint32_t k = 0; k < nd->n && k < 2u; k++) { sa2v_nl_bytes += nd->e[k].count * (nd->e[k].fmt_st >> 16); sa2v_nl_verts += nd->e[k].count; }
            return;
        }
    }
}
#endif
/* the front end's record of the D3D vertex-buffer object vbp: its store (guest heap) holds the vertices */
static const sa2v_d3d_res *cdw_vb_res(uint32_t vbp) {
    sa2v_rt *rt = cdw_rt_of();
    if (!rt || !rt->com) return NULL;
    sa2v_com *c = (sa2v_com *)rt->com; sa2v_d3d9 *d = sa2v_d3d9_of(rt);
    sa2v_com_obj *o = sa2v_com_lookup(c, vbp);
    if (!d || !o) return NULL;
    const sa2v_d3d_res *res = &d->res[o - c->objs];
    return res->live && res->kind == SA2V_T_VB && res->store && !res->locked ? res : NULL;
}
/* the strip's triangles as list triangles into dst (NULL = count only); returns the triangle count */
static uint32_t cdw_strip_tris(const u8 *src, uint32_t n, uint32_t stride, u8 *dst) {
    uint32_t tris = 0;
    for (uint32_t t = 0; t + 2u < n; t++) {
        const uint32_t i0 = (t & 1u) ? t + 1u : t, i1 = (t & 1u) ? t : t + 1u, i2 = t + 2u;
        const u8 *v0 = src + i0 * stride, *v1 = src + i1 * stride, *v2 = src + i2 * stride;
        if (!memcmp(v0, v1, stride) || !memcmp(v1, v2, stride) || !memcmp(v0, v2, stride)) continue;   /* zero area */
        if (dst) { memcpy(dst, v0, stride); memcpy(dst + stride, v1, stride); memcpy(dst + 2u * stride, v2, stride); dst += 3u * stride; }
        tris++;
    }
    return tris;
}
/* bit 256: builds the node's merged buffer from its two held elements; 0 = not mergeable. esp: a dead stack area for the
 * COM frames and the two out-pointer scratch dwords. */
static __attribute__((noinline)) int cdw_mg_build(u8 *s, u8 *g, regs *r, uint32_t esp, struct cdw_nd *e, uint32_t dev) {
    CDW_CAP_REFUSE(PKR_MERGE);       /* creates a buffer and copies vertices through raw pointers: never in a packet */
    uint32_t fmt[2], n[2], stride = 0, total = 0;
    const sa2v_d3d_res *res[2];
    const uint32_t tab = rd32(g + 0x0174C1D4u);
    if (rd32(g + tab + 8u * 3u + 4u) != 4u || rd32(g + tab + 8u * 4u + 4u) != 5u) return 0;   /* fmt 3 = TRIANGLELIST, 4 = TRIANGLESTRIP */
    if (rd32(g + e->e[0].a1 + 0x1Cu) != rd32(g + e->e[1].a1 + 0x1Cu)) return 0;              /* one declaration */
    for (int k = 0; k < 2; k++) {
        fmt[k] = e->e[k].fmt_st & 0xFFFFu; n[k] = e->e[k].count;
        const uint32_t st = e->e[k].fmt_st >> 16;
        if ((fmt[k] != 3u && fmt[k] != 4u) || !st || st > 256u || (k && st != stride) || n[k] < 3u || n[k] > 65536u) return 0;
        stride = st;
        res[k] = cdw_vb_res(e->e[k].vbp);
        if (!res[k] || res[k]->store_bytes < n[k] * st) return 0;
        total += fmt[k] == 3u ? (n[k] / 3u) * 3u : 3u * cdw_strip_tris(g + res[k]->store, n[k], st, NULL);
    }
    if (!total || total > 16384u) return 0;      /* the GXM backend's non-indexed draw limit (SEQ_MAX) */
    const uint32_t d3d = rd32(g + dev + 0x38u), out = esp - 0x10u, F = esp - 0x40u;
    wr32(g + out, 0);
    { const uint32_t a[6] = {total * stride, res[0]->usage, res[0]->fmt, res[0]->pool, out, 0};
      com(s, g, r, F, CDW_SELF, d3d, 0x68u, a, 6); }                                           /* CreateVertexBuffer */
    const uint32_t nvb = rd32(g + out);
    if (r->eax != 0 || !nvb) return 0;
    wr32(g + out, 0);
    { const uint32_t a[4] = {0, 0, out, 0}; com(s, g, r, F, CDW_SELF, nvb, 0x2Cu, a, 4); }     /* Lock(0, 0, &p, 0) */
    const uint32_t ptr = rd32(g + out);
    if (r->eax != 0 || !ptr) { com(s, g, r, F, CDW_SELF, nvb, 0x08u, NULL, 0); return 0; }      /* Release */
    u8 *dst = g + ptr;
    for (int k = 0; k < 2; k++) {
        const u8 *src = g + res[k]->store;
        if (fmt[k] == 3u) { const uint32_t b = (n[k] / 3u) * 3u * stride; memcpy(dst, src, b); dst += b; }
        else dst += 3u * stride * cdw_strip_tris(src, n[k], stride, dst);
    }
    com(s, g, r, F, CDW_SELF, nvb, 0x30u, NULL, 0);                                             /* Unlock */
    e->mg_vbp = nvb; e->mg_nv = total; e->mg_stride = stride; sa2v_chunkdraw_merge[4] += total * stride;
    return 1;
}
static void cdw_nd_release_all(u8 *s, u8 *g) {
    if (!cdw_nd_used) return;
    static const int rr[] = {N_EAX, N_ECX, N_EDX, N_EBX, N_ESI, N_EDI, N_EBP, N_ESP};
    uint32_t sv[8];
    for (int i = 0; i < 8; i++) sv[i] = rd32(s + rr[i]);
    regs r; get_regs(s, &r);
    const uint32_t esp = (sv[7] - 0x100u) & ~0xFu;
    for (uint32_t i = 0; i < CDW_ND_N; i++)
        if (cdw_nd[i].mg_vbp) com(s, g, &r, esp, CDW_SELF, cdw_nd[i].mg_vbp, 0x08u, NULL, 0);        /* Release */
    for (int i = 0; i < 8; i++) wr32(s + rr[i], sv[i]);
    memset(cdw_nd, 0, sizeof cdw_nd); cdw_nd_used = 0; sa2v_chunkdraw_nd[0] = sa2v_chunkdraw_nd[1] = 0;
}
#else
static void cdw_nd_release_all(u8 *s, u8 *g) { (void)s; (void)g; }
#endif

/* guest 0x0041C9B0(list, size): the cache-hit path (0x41C8A0 finds the list in the map at 0x1AF10C4); returns 0 when
 * the guest must run it (cache off, miss, or an element without a vertex buffer yet) */
#define PF_RET0() do { PF_END(PF_LOOKUP); return 0; } while (0)   /* chunkdraw_prof: a miss ends the lookup phase too */
/* the slow path of the hit, out of line (the hot loop keeps the table read and the draws): the list iterator checks
 * (never fail), every element must have its vertex buffer (else the guest runs it all), the element words. With a table
 * entry (*pnd: bit 2048 passes the entry it found; without the bit one is looked up here only for a two-element node
 * that bit 256 merges, as rounds 6-10 did) the words go into it, after the round-6 re-check of a held entry (a changed
 * node: never seen, see README 17); else a node of one or two elements is drawn from the words read, a longer one by the
 * element walk. Returns 0 = the guest must run 0x41C9B0, 1 = drawn here, 2 = *pnd holds the elements (the caller draws). */
static __attribute__((noinline)) int cdw_nd_fill(u8 *s, u8 *g, regs *r, uint32_t esp, uint32_t dev, uint32_t lb, struct cdw_nd **pnd) {
    const uint32_t lh = rd32(g + lb + 0x24u), lproxy = rd32(g + lb + 0x10u);
    if (!lproxy || rd32(g + rd32(g + lproxy) + 0x14u) != lh) return 0;
    struct cdw_nd_elem el[2]; uint32_t cnt = 0, wide = 0;
    for (uint32_t n = rd32(g + lh); n != lh; n = rd32(g + n)) {
        const uint32_t e = n + 8u, vb = rd32(g + e + 0x18u);
        if (!vb) return 0;
        if (cnt < 2u) {
            const uint32_t fmt = rd32(g + vb + 0x4Cu), st = rd32(g + vb + 0x54u);
            wide |= (fmt | st) >> 16;                                       /* packed below as fmt | stride << 16 */
            el[cnt].vbp = rd32(g + vb + 0x0Cu); el[cnt].fmt_st = fmt | (st << 16); el[cnt].count = rd32(g + vb + 0x50u); el[cnt].a1 = rd32(g + e);
        }
        cnt++;
    }
    cz_node(g, lb, lh);
    const int fits = cnt >= 1u && cnt <= 2u && !wide;
#if !defined(__arm__) && !defined(CDW_CAPTURE)   /* (host sizing: not in the packet capture build) */
    { extern uint32_t sa2v_nl_fillhist[8]; if (sa2v_cdw_land > 0 && !cdw_pass) sa2v_nl_fillhist[cnt < 7u ? cnt : 7u]++; }   /* native-land sizing: element walks by count */
#endif
#if defined(CDW_HAVE_MEMO)
    struct cdw_nd *nd = pnd ? *pnd : NULL;
    if (pnd && !nd && cnt == 2u && fits && !(sa2v_chunkdraw_mode & CDW_NODETAB) && (sa2v_chunkdraw_mode & CDW_MERGE)
        && (!cdw_pass || (sa2v_chunkdraw_mode & CDW_MERGE_XLU))) {
        nd = cdw_nd_find(lb);
        if (!nd) sa2v_chunkdraw_merge[3]++;
        else if (nd->epoch != cdw_map_epoch) { nd->epoch = cdw_map_epoch; nd->n = 0; nd->mg_vbp = 0; nd->mg_state = 0; }
        *pnd = nd;
    }
    if (nd) {
        if (nd->n && (nd->n != cnt || !fits || memcmp(el, nd->e, cnt * sizeof el[0]))) {   /* a changed node (never seen; the round-6 re-check kept) */
            if (nd->mg_vbp) com(s, g, r, esp - 0x340u, CDW_SELF, nd->mg_vbp, 0x08u, NULL, 0);
            nd->n = 0; nd->mg_vbp = 0; nd->mg_state = 0;
        }
        if (!nd->n && fits) { nd->n = cnt; nd->e[0] = el[0]; if (cnt == 2u) nd->e[1] = el[1]; sa2v_chunkdraw_nd[0]++; }
        if (nd->n) return 2;
    }
#else
    (void)pnd;
#endif
    if (fits) {          /* one or two elements: the words just read are what 0x41BE30(e, 1) -> 0x867FB0 reads */
        for (uint32_t k = 0; k < cnt; k++) {
            cdw_draw_vb(s, g, r, esp - 0x200u, dev, el[k].a1, el[k].fmt_st & 0xFFFFu, el[k].vbp, el[k].fmt_st >> 16, (int32_t)el[k].count, 0);
            sa2v_chunkdraw_counts[4]++;
        }
    } else {
        for (uint32_t n = rd32(g + lh); n != rd32(g + lb + 0x24u); n = rd32(g + n)) {
            cdw_41be30(s, g, r, esp - 0x200u, n + 8u);
            sa2v_chunkdraw_counts[4]++;
        }
    }
    CDW_STAMP(g, lb);
    return 1;
}
#if defined(CDW_RESEARCH)
static int cdw_miss_in_map(const u8 *g, uint32_t list) {   /* research: is the key in the map 0x1AF10C4 (the lower_bound walk) */
    const uint32_t head = rd32(g + 0x01AF10C4u + 0x18u); uint32_t x = rd32(g + head + 4u), lb = head;
    while (!rd8(g + x + 0x31u)) { if (rd32(g + x + 0x0Cu) < list) x = rd32(g + x + 8u); else { lb = x; x = rd32(g + x); } }
    return lb != head && rd32(g + lb + 0x0Cu) == list;
}
#endif
static int cdw_41c9b0_hit(u8 *s, u8 *g, regs *r, uint32_t esp, uint32_t list) {
    if (!rd8(g + 0x0093BEB3u)) return 0;
    NT_BEGIN(); PF_BEGIN();
    const uint32_t map = 0x01AF10C4u, head = rd32(g + map + 0x18u);
    if (!rd32(g + map)) PF_RET0();                     /* the checked-iterator proxy (always set) */
#if defined(CDW_HAVE_MEMO)
    struct cdw_nd *nd = NULL;
    const int keyed = (sa2v_chunkdraw_mode & (CDW_KEYTAB | CDW_NODETAB | CDW_MEMO)) == (CDW_KEYTAB | CDW_NODETAB | CDW_MEMO) && list;
    uint32_t lb = 0;
    if (keyed && (nd = cdw_nk_get(list)) != NULL) {     /* bit 8192: one probe gives the node and its words */
        lb = nd->node; sa2v_chunkdraw_counts[5]++;
#if defined(CDW_RESEARCH)
        if (cdw_memocheck) {   /* SA2V_CHUNKDRAW_MEMOCHECK=1: the map walk as well; a different node is counted */
            uint32_t x = rd32(g + head + 4u), w = head;
            while (!rd8(g + x + 0x31u)) { if (rd32(g + x + 0x0Cu) < list) x = rd32(g + x + 8u); else { w = x; x = rd32(g + x); } }
            if (w != lb) { cdw_memo_bad++; fprintf(stderr, "CHUNKDRAW KEYTAB MISMATCH key %08x table %08x walk %08x\n", list, lb, w); }
        }
#endif
    } else lb = cdw_memo_get(g, list);
#else
    uint32_t lb = cdw_memo_get(g, list);
#endif
#if defined(CDW_RESEARCH)
    if (lb && cdw_memocheck) {   /* SA2V_CHUNKDRAW_MEMOCHECK=1: the walk as well; a different answer is counted */
        uint32_t x = rd32(g + head + 4u), w = head;
        while (!rd8(g + x + 0x31u)) { if (rd32(g + x + 0x0Cu) < list) x = rd32(g + x + 8u); else { w = x; x = rd32(g + x); } }
        if (w != lb) { cdw_memo_bad++; fprintf(stderr, "CHUNKDRAW MEMO MISMATCH key %08x memo %08x walk %08x\n", list, lb, w); }
    }
#endif
    if (!lb) {
        uint32_t x = rd32(g + head + 4u); lb = head;   /* 0x421240: lower_bound */
        while (!rd8(g + x + 0x31u)) {
            if (rd32(g + x + 0x0Cu) < list) x = rd32(g + x + 8u);
            else { lb = x; x = rd32(g + x); }
        }
        if (lb == head || list < rd32(g + lb + 0x0Cu)) PF_RET0();
        cdw_memo_put(list, lb);
    }
    const uint32_t dev = rd32(g + 0x01A557C0u);
#if !defined(CDW_CAPTURE)
    if (__builtin_expect(!l3_direct, 0) && rd32(g + rd32(g + dev) + 0x40u) != 0x00867FB0u) PF_RET0();
#else
    if (rd32(g + rd32(g + dev) + 0x40u) != 0x00867FB0u) PF_RET0();
#endif
#if defined(CDW_HAVE_MEMO)
    if (nd) { }                                          /* bit 8192's hit: held, current epoch */
    else if (keyed) {
        nd = cdw_nk_find(list, lb);
        if (nd && nd->epoch != cdw_map_epoch) { nd->epoch = cdw_map_epoch; nd->n = 0; nd->mg_vbp = 0; nd->mg_state = 0; }
    } else if (sa2v_chunkdraw_mode & CDW_NODETAB) {
        nd = cdw_nd_find(lb);
        if (nd && nd->epoch != cdw_map_epoch) { nd->epoch = cdw_map_epoch; nd->n = 0; nd->mg_vbp = 0; nd->mg_state = 0; }   /* (the clear zeroes the table; belt and braces) */
    }
#if defined(CDW_RESEARCH)
    if (nd && nd->n && cdw_ndcheck) {   /* SA2V_CHUNKDRAW_NDCHECK=1: a table hit re-walks the node and compares (README 17) */
        const uint32_t lh = rd32(g + lb + 0x24u), lproxy = rd32(g + lb + 0x10u); uint32_t cnt = 0, bad = !lproxy || rd32(g + rd32(g + lproxy) + 0x14u) != lh;
        for (uint32_t n = rd32(g + lh); n != lh && !bad; n = rd32(g + n), cnt++) {
            const uint32_t e = n + 8u, vb = rd32(g + e + 0x18u);
            if (!vb || cnt >= 2u) { bad = 1; break; }
            const struct cdw_nd_elem w = { rd32(g + vb + 0x0Cu), rd32(g + vb + 0x4Cu) | (rd32(g + vb + 0x54u) << 16), rd32(g + vb + 0x50u), rd32(g + e) };
            bad = memcmp(&w, &nd->e[cnt], sizeof w) != 0;
        }
        if (!bad && cnt != nd->n) bad = 1;
        cdw_nd_checked++;
        if (bad && cdw_nd_bad++ < 8) fprintf(stderr, "CHUNKDRAW NODE TABLE MISMATCH node %08x (held %u elements)\n", lb, nd->n);
    }
#endif
    if (!(nd && nd->n)) {
        const int w = cdw_nd_fill(s, g, r, esp, dev, lb, &nd);   /* the checks and element walk (out of line), filling nd */
        if (w < 2) { if (w == 0) PF_RET0(); NT_END(T_NLOOKUP); PF_END(PF_LOOKUP); return 1; }
    }
    NT_END(T_NLOOKUP); PF_END(PF_LOOKUP);
    /* the draws from the held elements */
#if !defined(__arm__) && !defined(CDW_CAPTURE)   /* (host sizing: not in the packet capture build) */
    {   /* native-land sizing (host only, tools/nland/nl_prof.c prints it): opaque land-pass nodes by element count, primitive formats, merge state */
        if (sa2v_cdw_land > 0 && !cdw_pass) {
            nl_node_seen(lb, nd);
            sa2v_nl_ndhist[nd->n < 7u ? nd->n : 7u]++;
            for (uint32_t k = 0; k < nd->n && k < 2u; k++) sa2v_nl_ndfmt[nd->n < 7u ? nd->n : 7u][(nd->e[k].fmt_st & 0xFFFFu) & 7u]++;
            if (nd->n == 2u) sa2v_nl_ndmix[nd->mg_state & 3u]++;
        }
    }
#endif
#if !defined(__arm__)   /* host: SA2V_NDDBG=index traces one node-table entry's merge decision (capture and stock builds) */
    { static int dbg = -2; if (dbg == -2) { const char *e = getenv("SA2V_NDDBG"); dbg = e ? atoi(e) : -1; }
      static unsigned nshow; if (dbg >= 0 && (uint32_t)dbg == (uint32_t)(nd - cdw_nd) && nshow++ < 40u)
        fprintf(stderr, "NDDBG %s nd %d f %u pass %d mode %x n %u mg %u vbp %x d0 %x d1 %x lb %x\n",
#if defined(CDW_CAPTURE)
                "cap",
#else
                "stock",
#endif
                dbg, rd32(g + CDW_FRAME_COUNTER), cdw_pass, (unsigned)sa2v_chunkdraw_mode, nd->n, nd->mg_state, nd->mg_vbp,
                rd32(g + nd->e[0].a1 + 0x1Cu), nd->n == 2u ? rd32(g + nd->e[1].a1 + 0x1Cu) : 0u, lb); }
#endif
    CDW_CAP_ND(nd, (sa2v_chunkdraw_mode & CDW_MERGE) && nd->n == 2u && (!cdw_pass || (sa2v_chunkdraw_mode & CDW_MERGE_XLU)) && !nd->mg_state);
    if ((sa2v_chunkdraw_mode & CDW_MERGE) && nd->n == 2u && (!cdw_pass || (sa2v_chunkdraw_mode & CDW_MERGE_XLU))) {
        if (!nd->mg_state) {
            /* neon16: amortize lazy VB merges (<= 2 per frame) so LANDBLK widening never builds 30-50 merged VBs on a single frame */
            extern uint32_t sa2v_d3d9_frame_count(void) __attribute__((weak));
            extern uint32_t sa2v_cdw_mg_last_f, sa2v_cdw_mg_cnt_f;   /* one budget for this build and the packet build's copy (ce60-mbake: two statics let a sampled call build a merge the budget had refused) */
            /* Wave 50: bypass 2/frame merge cap during dry-run pre-bake or non-ingame fade-in so LBKPRE never suffers 44-141 GEOM restarts */
            extern int sa2v_d3d9_lbk_dryrun __attribute__((weak));
            const int16_t gs_mg = (int16_t)(uint16_t)(g[0x01934BE0u] | ((uint32_t)g[0x01934BE1u] << 8));
            const int mg_unbounded = ((&sa2v_d3d9_lbk_dryrun && sa2v_d3d9_lbk_dryrun) || gs_mg != 16);
            int allow_mg = 1;
            if (!mg_unbounded && &sa2v_d3d9_frame_count) {
                const uint32_t cur_f = sa2v_d3d9_frame_count();
                if (cur_f != sa2v_cdw_mg_last_f) { sa2v_cdw_mg_last_f = cur_f; sa2v_cdw_mg_cnt_f = 0u; }
                if (sa2v_cdw_mg_cnt_f >= 2u) allow_mg = 0; else sa2v_cdw_mg_cnt_f++;
            }
#if !defined(__arm__)
            { static int dbg = -1; if (dbg < 0) dbg = getenv("SA2V_MGDBG") != NULL; if (dbg) fprintf(stderr, "MGDBG f %u nd %u allow %d gfc %u\n", &sa2v_d3d9_frame_count ? sa2v_d3d9_frame_count() : 0u, (unsigned)(nd - cdw_nd), allow_mg, rd32(g + CDW_FRAME_COUNTER)); }
#endif
            if (allow_mg) {
                PF_BUILD_BEGIN();    /* chunkdraw_prof: the build inclusive of its CreateVertexBuffer/Lock/Unlock */
                if (cdw_mg_build(s, g, r, esp - 0x300u, nd, dev)) { nd->mg_state = 1; sa2v_chunkdraw_merge[1]++; } else { nd->mg_state = 2; sa2v_chunkdraw_merge[2]++; }
                PF_BUILD_END();
            }
        }
        if (nd->mg_state == 1u && rd32(g + nd->e[0].a1 + 0x1Cu) == rd32(g + nd->e[1].a1 + 0x1Cu)) {
            cdw_draw_vb(s, g, r, esp - 0x200u, dev, nd->e[0].a1, 3u, nd->mg_vbp, nd->mg_stride, (int32_t)nd->mg_nv, 0);
            sa2v_chunkdraw_merge[cdw_pass ? 5 : 0]++; sa2v_chunkdraw_counts[4]++;
            CDW_STAMP(g, lb);
            return 1;
        }
    }
    for (uint32_t k = 0; k < nd->n; k++) {
        const struct cdw_nd_elem *e = &nd->e[k];
        cdw_draw_vb(s, g, r, esp - 0x200u, dev, e->a1, e->fmt_st & 0xFFFFu, e->vbp, e->fmt_st >> 16, (int32_t)e->count, 0);
        sa2v_chunkdraw_counts[4]++;
    }
    CDW_STAMP(g, lb);
    return 1;
#else
    const int w = cdw_nd_fill(s, g, r, esp, dev, lb, NULL);
    if (w == 0) PF_RET0();
    NT_END(T_NLOOKUP); PF_END(PF_LOOKUP);
    return 1;
#endif
}

/* ---- chunkdraw bit CDW_DLNAT 32768 (round 15, 2026-10-28, dlmiss helper): guest 0x0041C9B0 with the cache flag
 * [0x93BEB3] = 0, native. Why the misses recur (host census, tools/chunkdraw/README.md 21): the queued deformed-model
 * draws 0x494890 / 0x494980 (and 0x56AF60) point a model's vertex chunk at per-draw vertices in a ring buffer and clear
 * the flag around 0x42B5A0, so 0x41C9B0 decodes the GX display list and draws it with DrawPrimitiveUP every frame,
 * caching nothing (the vertices change, so a cache would be wrong). Host: 80 % of that path is the translated decode
 * loop (x87 copies) and the per-vertex texture-coordinate leaf 0x41BC60. This is that code for flag 0, step for step
 * (disassembly 0x41C9B0-0x41D0E9, 0x41BC60, 2026-10-28):
 * - lookup 0x41C8A0(list) (returns 0 for flag 0), list ctor 0x421030(&frame+2Ch), per opcode at list[i]: 0 = pad (i++),
 *   0x90 / 0x98 = triangles / strip with a big-endian u16 count: [1933F04] = count, [1933F00] = [1933F10] = [1933F14] = 0,
 *   [1933F08] = [1933F0C], [1933EFC] = op, frame+18h += count (0x90) or frame+1Ch += count + 3 (0x98); per vertex (an
 *   index is one byte when its size word [174F5D0/5D4/5D8/5E0] is 2, else a big-endian u16):
 *   [174F7E4] >= 1: position (3 floats from [1933F18] + idx * [1933F1C], fld/fstp = copy with a signalling NaN quieted)
 *   to [1933EF8] + [1933F0C], += 12; >= 2: [174F70C] = 0Ah normal (arrays 1933F24/28, += 12) or 0Bh colour (1933F30/34,
 *   the dword rotated right 8, += 4), other values read nothing; >= 3: texture coordinates, scale 1.0f or
 *   1 / (1 << ((u8 [174F664] - 8) & 31)) (exact powers of two), 0x41BC60: (s, t) s16 at [1933F48] + idx * [1933F4C],
 *   each truncated (ftol) of value * scale to 16 bits, stored as float(i16 * [0x9057C0] double) (exact product, one
 *   rounding), += 8; after a primitive with count > 0 the guest's 0x41C070 (the DrawPrimitiveUP, unchanged); at the end
 *   the list's destructor (the guest's free 0x7A5974 for each node, the head, the proxy).
 * - Guest-visible state matches the guest's: every global and staging-buffer word, the heap (the same guest calls in the
 *   same order), the frame words the translated code leaves (saved registers, the five locals, the temps at +14h / +24h),
 *   the registers at return (the last free's EAX/ECX/EDX, the callee-saved ones). The stack below the frame: the last
 *   0x41BC60 frame of a primitive is overwritten by the 0x41C070 call that follows it (its ret, four pushes, six
 *   arguments cover frame-4..-30h), so it is not written here. Refused (the guest runs, nothing written): an opcode
 *   other than 0 / 90h / 98h (the guest loops forever there), the x87 ftol path ([1D19BA4] = 0, never seen). */
#define CDW_DLNAT 32768
gfn sub_41c8a0, sub_421030, sub_41c070, sub_7a5974;
gfn sub_422590, sub_4225d0, sub_421240, sub_7a4b64, sub_7a613f, sub_4210a0, sub_70a520, sub_423920, sub_7a7e65;
CDW_GLOBAL uint32_t sa2v_chunkdraw_dlnat[2];   /* 0 calls done natively, 1 refused (guest) */
CDW_GLOBAL uint32_t sa2v_chunkdraw_dlbudget;         /* neon18: flag-1 cache builds per frame in the DLNAT native (the rest are drawn at once without caching: changes WHEN VBs are created); 0 = no budget (every build as the guest does it). env SA2V_DL_BUDGET / run.cfg dl_budget= */
__attribute__((constructor)) static void cdw_dlbudget_env(void) { const char *e = getenv("SA2V_DL_BUDGET"); if (e) sa2v_chunkdraw_dlbudget = (uint32_t)atoi(e); }
static inline uint32_t cdw_dl_idx(const u8 *g, uint32_t p, int one) { return one ? rd8(g + p) : ((uint32_t)rd8(g + p) << 8 | rd8(g + p + 1u)); }
static inline void cdw_dl_list_push(u8 *s, u8 *g, regs *r, uint32_t B, uint32_t item, uint32_t ret1, uint32_t ret2) {
    const uint32_t lh = rd32(g + B + 0x40u), lprev = rd32(g + lh + 4u);
    wr32(g + B - 4u, item); wr32(g + B - 8u, lprev); wr32(g + B - 0x0Cu, lh);
    r->eax = lh; r->edx = lprev; r->ebx = lh + 4u; r->ecx = item;
    dcall(s, g, r, B - 0x0Cu, ret1, sub_422590, 0x422590u);
    const uint32_t nn = r->eax;
    r->ecx = B + 0x2Cu; r->ebp = nn;
    dcall(s, g, r, B, ret2, sub_4225d0, 0x4225D0u);
    wr32(g + lh + 4u, nn);
    wr32(g + rd32(g + nn + 4u), nn);
}
/* Wave 45/47: shared VB display-list cache build budget across cdw_41c9b0_nc & sa2v_41c9b0.c so teleport/arrival/pre-bake frames never spike 33-93 ms */
#ifndef CDW_CAPTURE
int sa2v_dl_budget_take(const uint8_t *g) {
    extern uint32_t sa2v_d3d9_frame_count(void) __attribute__((weak));
    extern int sa2v_cdw_land __attribute__((weak));
    extern int sa2v_d3d9_lbk_dryrun __attribute__((weak));
    extern uint64_t sa2v_frame_start_us __attribute__((weak));
    extern uint64_t sa2v_plat_mono_us(void) __attribute__((weak));
    static uint32_t dl_bf, dl_bc, dl_lvl = 0xFFFFFFFFu;
    static int dl_seen_ctrl;
    if (!&sa2v_d3d9_frame_count) return 1;
    const int in_land = (&sa2v_cdw_land && sa2v_cdw_land > 0);
    const int ctrl_on = (g[0x0174AFFFu] == 1u);
    const uint32_t fc = rd32(g + 0x0174B03Cu);
    const uint32_t lvl = (uint32_t)(uint16_t)(g[0x01934B70u] | ((uint32_t)g[0x01934B71u] << 8));
    const int16_t gs = (int16_t)(uint16_t)(g[0x01934BE0u] | ((uint32_t)g[0x01934BE1u] << 8));
    if (lvl != dl_lvl || gs == 0 || gs == 1) { dl_lvl = lvl; dl_seen_ctrl = 0; }
    if (ctrl_on) dl_seen_ctrl = 1;
    const int dry = (&sa2v_d3d9_lbk_dryrun && sa2v_d3d9_lbk_dryrun);
    /* Wave 50: bypass budget during initial stage load AND during GameState!=16 fade-in dry-run pre-bake! */
    if (dry && gs != 16) return 1;
    if (!dl_seen_ctrl && !ctrl_on && fc < 40u && (in_land || dry)) return 1;
    const uint32_t cf = sa2v_d3d9_frame_count();
    if (cf != dl_bf) { dl_bf = cf; dl_bc = 0u; }
    /* Wave 50: allow up to 12 non-land VBs unconditionally before wall-clock cutoff (14.5 ms) so teleport SET objects cache in 1-2 frames instead of spiraling 6-28 frames on stock GX decode! */
    const uint32_t min_uncond = (!in_land && !dry) ? 12u : 1u;
    if (dl_bc >= min_uncond && &sa2v_frame_start_us && sa2v_frame_start_us && &sa2v_plat_mono_us) {
        if (sa2v_plat_mono_us() - sa2v_frame_start_us >= 14500u) return 0;
    }
    const uint32_t base_lim = sa2v_chunkdraw_dlbudget ? sa2v_chunkdraw_dlbudget : 16u;
    const uint32_t lim = (in_land && !dry) ? (base_lim + 1u) : base_lim;
    if (dl_bc < lim) { dl_bc++; return 1; }
    return 0;
}
#else
extern int sa2v_dl_budget_take(const uint8_t *g);
#endif

static __attribute__((noinline)) int cdw_41c9b0_nc(u8 *s, u8 *g, regs *r, uint32_t E, uint32_t ret) {
    const uint32_t list = rd32(g + E + 4u), size = rd32(g + E + 8u);
    if (!rd32(g + 0x01D19BA4u)) { sa2v_chunkdraw_dlnat[1]++; return 0; }
    const int32_t na = (int32_t)rd32(g + 0x0174F7E4u);
    const uint32_t at2 = rd32(g + 0x0174F70Cu);
    const int o_p = rd32(g + 0x0174F5D0u) == 2u, o_n = rd32(g + 0x0174F5D4u) == 2u, o_c = rd32(g + 0x0174F5D8u) == 2u,
              o_t = rd32(g + 0x0174F5E0u) == 2u;
    {   /* pre-scan: opcodes only (the per-vertex byte count is fixed for the call: nothing in the loop writes those words) */
        const uint32_t vb = (na >= 1 ? (o_p ? 1u : 2u) : 0u) + (na >= 2 && at2 == 0x0Au ? (o_n ? 1u : 2u) : 0u)
                          + (na >= 2 && at2 == 0x0Bu ? (o_c ? 1u : 2u) : 0u) + (na >= 3 ? (o_t ? 1u : 2u) : 0u);
        for (uint32_t i = 0; i < size; ) {
            const uint8_t op = rd8(g + list + i);
            if (op == 0) { i++; continue; }
            if (op != 0x90u && op != 0x98u) { sa2v_chunkdraw_dlnat[1]++; return 0; }
            i += 3u + vb * ((uint32_t)rd8(g + list + i + 1u) << 8 | rd8(g + list + i + 2u));
        }
    }
    sa2v_chunkdraw_dlnat[0]++;
    const regs in = *r;
    const uint32_t B = E - 0x84u;
    wr32(g + E, ret);
    wr32(g + B + 0x0Cu, in.ebx); wr32(g + B + 8u, in.ebp); wr32(g + B + 4u, in.esi); wr32(g + B, in.edi);
    r->edi = list;
    wr32(g + B - 4u, list);
    dcall(s, g, r, B - 4u, 0x0041C9C4u, sub_41c8a0, 0x41C8A0u);          /* push edi; call 0x41C8A0 */
    if (r->eax != 0u) {                                                   /* 0x41C9C9: already in map -> epilogue */
        r->ebx = in.ebx; r->ebp = in.ebp; r->esi = in.esi; r->edi = in.edi;
        put_regs(s, r);
        wr32(s + N_ESP, E + 4u);
        return 1;
    }
    /* neon18: budget new flag-1 VB cache builds to <= 6/frame so LANDBLK widening (~160 new display lists on 1 frame)
     * draws excess misses immediately via sub_41c070 (100% pixel-identical, 0 heap allocs/VB locks) and caches 6/frame
     * over the next few frames, eliminating 50-73 ms spikes in City Escape! */
    int do_cache = (rd8(g + 0x0093BEB3u) != 0u) && sa2v_dl_budget_take(g);
    {   /* 0x41C9CF: the local list is constructed on every miss, flag 0 too (its heap allocations and frees are guest-visible) */
        r->eax = B + 0x2Cu; wr32(g + B - 4u, B + 0x2Cu);
        dcall(s, g, r, B - 4u, 0x0041C9D9u, sub_421030, 0x421030u);       /* the local list (stdcall, ret 4) */
    }
    uint32_t sum90 = 0, sum98 = 0, left = rd32(g + B + 0x20u), t14 = rd32(g + B + 0x14u), t24 = rd32(g + B + 0x24u), i = 0;
    const uint32_t eb = 0x01933EF8u, wo = 0x01933F0Cu;
    wr32(g + B + 0x18u, 0); wr32(g + B + 0x1Cu, 0);
    while (i < size) {
        const uint8_t op = rd8(g + list + i);
        if (op == 0) { i++; continue; }
        const uint32_t cnt = (uint32_t)rd8(g + list + i + 1u) << 8 | rd8(g + list + i + 2u);
        i += 3u;
        wr32(g + 0x01933F04u, cnt); wr32(g + 0x01933F00u, 0); wr32(g + 0x01933F10u, 0); wr32(g + 0x01933F14u, 0);
        wr32(g + 0x01933F08u, rd32(g + wo));
        if (op == 0x98u) { sum98 += cnt + 3u; wr32(g + 0x01933EFCu, 0x98u); } else { sum90 += cnt; wr32(g + 0x01933EFCu, 0x90u); }
        if (cnt) {
            const uint32_t p_base = rd32(g + 0x01933F18u), p_str = rd32(g + 0x01933F1Cu);
            const uint32_t n_base = rd32(g + 0x01933F24u), n_str = rd32(g + 0x01933F28u);
            const uint32_t c_base = rd32(g + 0x01933F30u), c_str = rd32(g + 0x01933F34u);
            const uint32_t t_base = rd32(g + 0x01933F48u), t_str = rd32(g + 0x01933F4Cu);
            u8 *const dst_base = g + rd32(g + eb);
            uint32_t o = rd32(g + wo);
            const uint8_t sh = na >= 3 ? rd8(g + 0x0174F664u) : 0u;
            uint32_t uv_e = 0u, uv_t14 = 0x3F800000u;
            double uv_sc = 1.0, uv_C = 0.0;
            if (na >= 3) {
                memcpy(&uv_C, g + 0x009057C0u, 8);
                if (sh) {
                    uv_e = 1u << ((uint32_t)(sh - 8) & 31u);
                    const float scf = (float)(1.0 / (double)(int32_t)uv_e);
                    uv_sc = (double)scf;
                    memcpy(&uv_t14, &scf, 4);
                }
            }
            left = cnt;
            for (; left; left--) {
                if (na >= 1) {
                    const uint32_t k = cdw_dl_idx(g, list + i, o_p); i += o_p ? 1u : 2u;
                    const u8 *const src = g + p_base + k * p_str;
                    const uint32_t p0 = cdw_x87_quiet(rd32(src)), p1 = cdw_x87_quiet(rd32(src + 4u)), p2 = cdw_x87_quiet(rd32(src + 8u));
                    if (o_p) { t14 = p1; t24 = p2; } else { t24 = p1; t14 = p2; }
                    wr32(dst_base + o, p0); wr32(dst_base + o + 4u, p1); wr32(dst_base + o + 8u, p2);
                    o += 12u;
                }
                if (na >= 2) {
                    if (at2 == 0x0Au) {
                        const uint32_t k = cdw_dl_idx(g, list + i, o_n); i += o_n ? 1u : 2u;
                        const u8 *const src = g + n_base + k * n_str;
                        const uint32_t n0 = cdw_x87_quiet(rd32(src)), n1 = cdw_x87_quiet(rd32(src + 4u)), n2 = cdw_x87_quiet(rd32(src + 8u));
                        t24 = n1; t14 = n2;
                        wr32(dst_base + o, n0); wr32(dst_base + o + 4u, n1); wr32(dst_base + o + 8u, n2);
                        o += 12u;
                    } else if (at2 == 0x0Bu) {
                        const uint32_t k = cdw_dl_idx(g, list + i, o_c); i += o_c ? 1u : 2u;
                        const uint32_t c = rd32(g + c_base + k * c_str);
                        wr32(dst_base + o, c >> 8 | c << 24);
                        o += 4u;
                    }
                }
                if (na >= 3) {
                    t14 = uv_t14; if (sh) t24 = uv_e;
                    const uint32_t k = (cdw_dl_idx(g, list + i, o_t)) & 0xFFFFu; i += o_t ? 1u : 2u;
                    const u8 *const src = g + t_base + k * t_str;
                    const int32_t tv = (int16_t)rd16(src + 2u), sv = (int16_t)rd16(src);
                    const int16_t ti = sh ? (int16_t)(int32_t)((double)tv * uv_sc) : (int16_t)tv;
                    const int16_t si = sh ? (int16_t)(int32_t)((double)sv * uv_sc) : (int16_t)sv;
                    const float fs = (float)((double)si * uv_C), ft = (float)((double)ti * uv_C);
                    uint32_t bs, bt; memcpy(&bs, &fs, 4); memcpy(&bt, &ft, 4);
                    wr32(dst_base + o, bs); wr32(dst_base + o + 4u, bt);
                    o += 8u;
                }
            }
            wr32(g + wo, o);
        }
        if (!do_cache) {
            r->ebx = 2u; r->ebp = 0; r->esi = i; r->edi = list;
            dcall(s, g, r, B, 0x0041CD2Fu, sub_41c070, 0x41C070u);       /* flag 0 or budgeted miss: DrawPrimitiveUP */
        } else {
            /* flag 1 (0x41CCCE..0x41CD28): stage primitive copy via 0x41BE30(&desc, 0) and append to local list */
            for (uint32_t q = 0; q < 7u; q++) wr32(g + B + 0x64u + 4u * q, 0);
            wr32(g + B - 4u, 0); wr32(g + B - 8u, B + 0x64u);
            r->eax = B + 0x64u; r->ebx = 2u; r->ebp = 0; r->esi = i; r->edi = list;
            dcall(s, g, r, B - 8u, 0x0041CCFB, sub_41be30, 0x41BE30u);
            cdw_dl_list_push(s, g, r, B, B + 0x64u, 0x0041CD14u, 0x0041CD1Fu);
        }
    }
    wr32(g + B + 0x14u, t14); wr32(g + B + 0x18u, sum90); wr32(g + B + 0x1Cu, sum98); wr32(g + B + 0x20u, left); wr32(g + B + 0x24u, t24);
    if (do_cache) {
        /* neon17: flag 1 (0x41CD4D..0x41D097) — merge primitives into <=2 VBs and insert into map 0x1AF10C4 */
        const uint32_t map_head = rd32(g + 0x01AF10C4u);
        wr32(g + B - 4u, E + 4u); wr32(g + B - 8u, B + 0x24u);
        r->esi = map_head; r->ecx = E + 4u; r->edx = B + 0x24u; r->edi = 0x01AF10C4u; r->ebp = 0;
        dcall(s, g, r, B - 8u, 0x0041CD6Au, sub_421240, 0x421240u);
        {
            const uint32_t it_c = rd32(g + r->eax);
            if (!it_c || it_c != map_head) dcall(s, g, r, B, 0x0041CD79u, sub_7a7e65, 0x7A7E65u);
        }
        uint32_t decl = rd32(g + 0x0174F7E8u), str = rd32(g + decl + 0x24u);
        wr32(g + B + 0x64u, decl); wr32(g + B + 0x68u, 3u); wr32(g + B + 0x6Cu, 0); wr32(g + B + 0x70u, 0);
        wr32(g + B + 0x74u, str); wr32(g + B + 0x7Cu, 0);
        uint32_t tri_buf = 0;
        if (sum90) {
            wr32(g + B - 4u, str * sum90);
            dcall(s, g, r, B - 4u, 0x0041CDAAu, sub_7a4b64, 0x7A4B64u);
            tri_buf = r->eax;
            decl = rd32(g + 0x0174F7E8u);
        }
        wr32(g + B + 0x78u, tri_buf); wr32(g + B + 0x20u, tri_buf);
        str = rd32(g + decl + 0x24u);
        wr32(g + B + 0x48u, decl); wr32(g + B + 0x4Cu, 4u); wr32(g + B + 0x50u, 0); wr32(g + B + 0x54u, 0);
        wr32(g + B + 0x58u, str); wr32(g + B + 0x60u, 0);
        uint32_t strip_buf = 0;
        if (sum98) {
            wr32(g + B - 4u, str * sum98);
            dcall(s, g, r, B - 4u, 0x0041CDF4u, sub_7a4b64, 0x7A4B64u);
            strip_buf = r->eax;
        }
        wr32(g + B + 0x5Cu, strip_buf);
        uint32_t tri_dst = tri_buf, strip_dst = strip_buf, strip_pc = 0;
        uint32_t head = rd32(g + B + 0x40u), n = rd32(g + head);
        wr32(g + B + 0x24u, rd32(g + B + 0x2Cu));
        while (n != head) {
            const uint32_t prim = rd32(g + n + 0x0Cu);
            const uint32_t psrc = rd32(g + n + 0x1Cu);
            if (prim == 3u) {
                const uint32_t ppc = rd32(g + n + 0x10u), pnv = rd32(g + n + 0x14u), pstr = rd32(g + n + 0x18u);
                const uint32_t nb = pstr * pnv;
                wr32(g + B + 0x6Cu, rd32(g + B + 0x6Cu) + ppc);
                wr32(g + B + 0x70u, rd32(g + B + 0x70u) + pnv);
                if (nb) memcpy(g + tri_dst, g + psrc, nb);
                tri_dst += nb;
                wr32(g + B + 0x20u, tri_dst);
            } else if (prim == 4u) {
                const uint32_t pstr = rd32(g + n + 0x18u);
                if ((int32_t)strip_pc > 0) {
                    if ((strip_pc & 1u) == 0u) {
                        memcpy(g + strip_dst, g + strip_dst - pstr, pstr); strip_dst += pstr;
                        memcpy(g + strip_dst, g + psrc, pstr);             strip_dst += pstr;
                        wr32(g + B + 0x54u, rd32(g + B + 0x54u) + 2u);
                        strip_pc += 4u;
                    } else {
                        memcpy(g + strip_dst, g + strip_dst - pstr, pstr); strip_dst += pstr;
                        memcpy(g + strip_dst, g + psrc, pstr);             strip_dst += pstr;
                        memcpy(g + strip_dst, g + psrc, pstr);             strip_dst += pstr;
                        wr32(g + B + 0x54u, rd32(g + B + 0x54u) + 3u);
                        strip_pc += 5u;
                    }
                }
                const uint32_t ppc = rd32(g + n + 0x10u), pnv = rd32(g + n + 0x14u);
                const uint32_t nb = pstr * pnv;
                strip_pc += ppc;
                wr32(g + B + 0x54u, rd32(g + B + 0x54u) + pnv);
                if (nb) memcpy(g + strip_dst, g + psrc, nb);
                strip_dst += nb;
            }
            const uint32_t nx = rd32(g + n);
            wr32(g + B - 4u, psrc); r->ecx = psrc;
            dcall(s, g, r, B - 4u, 0x0041CF50u, sub_7a613f, 0x7A613Fu);
            n = nx;
        }
        /* 0x41CF7F..0x41CFB1: clear temp list nodes */
        head = rd32(g + B + 0x40u); n = rd32(g + head);
        wr32(g + head, head); wr32(g + head + 4u, head);
        wr32(g + B + 0x50u, strip_pc); wr32(g + B + 0x44u, 0);
        while (n != head) {
            const uint32_t nx = rd32(g + n);
            wr32(g + B - 4u, n);
            dcall(s, g, r, B - 4u, 0x0041CFA8u, sub_7a5974, 0x7A5974u);
            n = nx; head = rd32(g + B + 0x40u);
        }
        /* 0x41CFB3..0x41D02F: create VBs via 0x41BE30(&merged, 1) and push onto local list */
        if (rd32(g + B + 0x78u)) {
            wr32(g + B - 4u, 1u); wr32(g + B - 8u, B + 0x64u);
            r->edx = B + 0x64u;
            dcall(s, g, r, B - 8u, 0x0041CFC6u, sub_41be30, 0x41BE30u);
            cdw_dl_list_push(s, g, r, B, B + 0x64u, 0x0041CFDFu, 0x0041CFEAu);
        }
        if (rd32(g + B + 0x5Cu)) {
            wr32(g + B - 4u, 1u); wr32(g + B - 8u, B + 0x48u);
            r->ecx = B + 0x48u;
            dcall(s, g, r, B - 8u, 0x0041D004u, sub_41be30, 0x41BE30u);
            cdw_dl_list_push(s, g, r, B, B + 0x48u, 0x0041D01Du, 0x0041D028u);
        }
        /* 0x41D02F..0x41D097: insert list into map[list] */
        wr32(g + B - 4u, E + 4u); r->eax = E + 4u; r->ecx = 0x01AF10C4u;
        dcall(s, g, r, B - 4u, 0x0041D041u, sub_4210a0, 0x4210A0u);
        const uint32_t mlist = r->eax;
        if (mlist != B + 0x2Cu) {
            const uint32_t lh = rd32(g + B + 0x40u), lprx = rd32(g + B + 0x2Cu), lfirst = rd32(g + lh);
            wr32(g + B + 0x24u, lprx);
            r->esi = mlist; r->eax = lh; r->ecx = lprx; r->ebx = lfirst; r->edi = lh; r->ebp = lprx;
            dcall(s, g, r, B, 0x0041D062u, sub_70a520, 0x70A520u);
            const uint32_t mh = rd32(g + mlist + 0x14u), mfirst = rd32(g + mh), mprx = rd32(g + mlist);
            wr32(g + B - 0x04u, lh);     wr32(g + B - 0x08u, lprx);
            wr32(g + B - 0x0Cu, lfirst); wr32(g + B - 0x10u, lprx);
            wr32(g + B - 0x14u, mfirst); wr32(g + B - 0x18u, mprx);
            wr32(g + B - 0x1Cu, lprx);   wr32(g + B - 0x20u, mlist);
            r->esi = mlist; r->edx = lprx; r->ecx = mprx; r->eax = lprx; r->ebx = lfirst; r->edi = lh; r->ebp = lprx;
            dcall(s, g, r, B - 0x20u, 0x0041D07Cu, sub_423920, 0x423920u);
        }
        wr32(g + B - 4u, E + 4u); r->ecx = 0x01AF10C4u;
        dcall(s, g, r, B - 4u, 0x0041D08Eu, sub_4210a0, 0x4210A0u);
        r->edx = rd32(g + 0x01A5578Cu); wr32(g + r->eax + 0x1Cu, r->edx);      /* 0x41D08E: mov edx, [1A5578C] (EDX stays live through the destructor's calls: the guest returns it) */
    }
    {   /* 0x41D099: the list's destructor (flag 0 jumps here too) */
        r->ebx = sum90; r->ebp = 0; r->esi = i; r->edi = list;
        uint32_t head2 = rd32(g + B + 0x40u), n2 = rd32(g + head2);
        wr32(g + head2, head2); wr32(g + head2 + 4u, head2);
        wr32(g + B + 0x44u, 0);
        r->ecx = head2; r->eax = n2;
        while (n2 != head2) {
            r->esi = rd32(g + n2);
            wr32(g + B - 4u, n2); r->eax = n2;
            dcall(s, g, r, B - 4u, 0x0041D0BCu, sub_7a5974, 0x7A5974u);
            r->ecx = rd32(g + B + 0x40u); r->eax = r->esi; n2 = r->esi;
            head2 = r->ecx;
        }
        wr32(g + B - 4u, head2);
        dcall(s, g, r, B - 4u, 0x0041D0CFu, sub_7a5974, 0x7A5974u);
        r->eax = rd32(g + B + 0x2Cu);
        wr32(g + B - 4u, r->eax);
        wr32(g + B + 0x40u, 0);
        dcall(s, g, r, B - 4u, 0x0041D0E0u, sub_7a5974, 0x7A5974u);
    }
    r->ebx = in.ebx; r->ebp = in.ebp; r->esi = in.esi; r->edi = in.edi;
    put_regs(s, r);
    wr32(s + N_ESP, E + 4u);
    return 1;
}

/* the cache-miss call of the hot loop, out of line (keeps the loop's code as before): bit 32768 for flag 0 and flag 1 */
#if !defined(__arm__)
/* host research (CE60 landfix): SA2V_DL_TRACE=1 prints one line per 0x41C9B0 call from here: the registers, ESP and a hash of the guest words the function leaves
 * (render-state / staging range 1933EF8..1933F60, the size words 174F5D0.., the cache flag, the map 1AF10C4.., the frame above ESP). Diff the logs of a native run (chunkdraw
 * bit 32768) and a guest run to find the first call whose result differs. */
static uint64_t dlt_fnv(uint64_t h, const u8 *p, uint32_t n) { for (uint32_t o = 0; o < n; o++) { h ^= p[o]; h *= 1099511628211ull; } return h; }
static void dlt_print(const u8 *g, const regs *r, uint32_t esp, unsigned n, uint32_t flag, int nat) {
    uint64_t hr = 1469598103934665603ull, hg = hr, hs = hr, hm = hr;
    const uint32_t w[] = {r->eax, r->ecx, r->edx, r->ebx, r->ebp, r->esi, r->edi, esp};
    hr = dlt_fnv(hr, (const u8 *)w, sizeof w);
    hg = dlt_fnv(hg, g + 0x01933EF8u, 0x68u); hg = dlt_fnv(hg, g + 0x0174F5D0u, 0x20u); hg = dlt_fnv(hg, g + 0x0174F7E4u, 8u); hg = dlt_fnv(hg, g + 0x0093BEB3u, 4u);
    hm = dlt_fnv(hm, g + 0x01AF10C0u, 0x10u);
    hs = dlt_fnv(hs, g + esp, 0x90u);
    fprintf(stderr, "DLT %u flag %u nat %d regs %016llx glob %016llx map %016llx stk %016llx | eax %08x ecx %08x edx %08x esp %08x\n", n, flag, nat, (unsigned long long)hr, (unsigned long long)hg, (unsigned long long)hm, (unsigned long long)hs, r->eax, r->ecx, r->edx, esp);
}
static int dlt_on = -1; static unsigned dlt_n;
#endif
static __attribute__((noinline)) void cdw_miss_call(u8 *s, u8 *g, regs *r, uint32_t esp, uint32_t ret) {
#if !defined(__arm__)
    if (dlt_on < 0) dlt_on = getenv("SA2V_DL_TRACE") != NULL;
    const uint32_t flag = dlt_on ? rd8(g + 0x0093BEB3u) : 0u;
    int nat = 0;
    static int tm = -1; static double t_us[2][2]; static unsigned long t_n[2][2];
    if (tm < 0) tm = getenv("SA2V_DL_TIME") != NULL;
    struct timespec t0, t1; if (tm) clock_gettime(CLOCK_MONOTONIC, &t0);
    const uint32_t fl = tm ? rd8(g + 0x0093BEB3u) : 0u;
    if ((sa2v_chunkdraw_mode & CDW_DLNAT) && cdw_41c9b0_nc(s, g, r, esp - 4u, ret)) nat = 1;
    else dcall(s, g, r, esp, ret, sub_41c9b0, 0x41C9B0u);
    if (tm) {
        clock_gettime(CLOCK_MONOTONIC, &t1);
        const unsigned f = fl ? 1u : 0u; t_us[f][nat] += (t1.tv_sec - t0.tv_sec) * 1e6 + (t1.tv_nsec - t0.tv_nsec) / 1e3; t_n[f][nat]++;
        static unsigned long calls; if ((++calls & 4095u) == 0) fprintf(stderr, "DLTIME flag0 guest %lu %.1fus flag0 nat %lu %.1fus flag1 guest %lu %.1fus flag1 nat %lu %.1fus (us per call)\n",
            t_n[0][0], t_n[0][0] ? t_us[0][0] / t_n[0][0] : 0.0, t_n[0][1], t_n[0][1] ? t_us[0][1] / t_n[0][1] : 0.0,
            t_n[1][0], t_n[1][0] ? t_us[1][0] / t_n[1][0] : 0.0, t_n[1][1], t_n[1][1] ? t_us[1][1] / t_n[1][1] : 0.0);
    }
    if (dlt_on) dlt_print(g, r, rd32(s + N_ESP), dlt_n++, flag, nat);
    return;
#endif
    if ((sa2v_chunkdraw_mode & CDW_DLNAT) && cdw_41c9b0_nc(s, g, r, esp - 4u, ret)) return;
    dcall(s, g, r, esp, ret, sub_41c9b0, 0x41C9B0u);
}

/* ---- the vertex-declaration rebuild (chunkdraw bit CDW_DECL): guest 0x0041BAD0 when [0x174F818] is set, as the
 * x86c native in sa2v_native_ninja2.c does it (frame 30Ch, elements on the stack), with 0x41B930 native and the device
 * wrapper's +9Ch = 0x85F9E0 -> 0x85D7E0 found natively: a linear scan of the declaration manager's vector (records of
 * 608h bytes: count, 24-byte elements, decl at +604h) comparing 0x85D5B0's packed element key; not found: the guest's
 * 0x85F9E0 (creates the declaration). Returns 0 when the guest's 0x41BAD0 must run. */
static uint32_t cdw_elem_key(const u8 *g, uint32_t e) {
    uint32_t k = (rd32(g + e) << 10) + rd32(g + e + 4u);
    k = (k << 5) + rd32(g + e + 8u); k = (k << 5) + rd32(g + e + 0x0Cu);
    k = (k << 5) + rd32(g + e + 0x10u); k = (k << 5) + rd32(g + e + 0x14u);
    return k;
}
/* land-elim (run.cfg land_side bit 1, verify 3): memo of the rebuild's found-declaration result. Inputs: the 12 format words
 * 0x174F5D0.., the 12 attribute records 0x174F604.. (20 B each), the manager's vector bounds (mgr, first, last). While they
 * are unchanged the scan finds the same record, so the live outputs (0x174F7E4, the copied records at 0x174F6F4.., 0x174F7E8,
 * 0x174F818) are rewritten from the memo and the element build + vector scan are skipped (the dead stack frames are not
 * written). A creation (not found) is never memoised. Direct-mapped, 32 entries. */
extern int sa2v_land_side; extern uint32_t sa2v_lf_side_n[8]; extern int sa2v_cdw_land;
#define DM_N 32u
static struct { uint32_t nkey, key[75]; uint32_t cnt, decl, rec[12 * 5]; int valid; } cdw_dm[DM_N];
static uint32_t cdw_dm_key(const u8 *g, uint32_t dev, uint32_t *key, uint32_t *out_n) {   /* Wave 17: active-only key (usually 25-30 dwords vs 75) */
    const uint32_t mgr = rd32(g + dev + 0x0Cu);
    key[0] = mgr; key[1] = rd32(g + mgr + 0x10u); key[2] = rd32(g + mgr + 0x14u);
    uint32_t n = 15u;
    for (uint32_t j = 0; j < 12u; j++) {
        const uint32_t f = rd32(g + 0x0174F5D0u + 4u * j);
        key[3u + j] = f;
        if (f) {
            const uint32_t base = 0x0174F604u + 20u * j;
            key[n]     = rd32(g + base);
            key[n + 1] = rd32(g + base + 4u);
            key[n + 2] = rd32(g + base + 8u);
            key[n + 3] = rd32(g + base + 12u);
            key[n + 4] = rd32(g + base + 16u);
            n += 5u;
        }
    }
    *out_n = n;
    uint32_t h = 2166136261u;
    for (uint32_t j = 0; j < n; j++) { h ^= key[j]; h *= 16777619u; }
    return (h >> 16) & (DM_N - 1u);
}
static int cdw_41bad0(u8 *s, u8 *g, regs *r, uint32_t E, uint32_t ret) {
    const uint32_t dev = rd32(g + 0x01A557C0u);
    if (rd32(g + rd32(g + dev) + 0x9Cu) != 0x0085F9E0u) return 0;
    uint32_t dmk[75], dms = 0, dmn = 0; int dm_hit = 0;
    const int dm_on = __builtin_expect(sa2v_land_side != 0, 1) && (sa2v_cdw_land > 0 || (sa2v_land_side & 4));
    if (dm_on) {
        dms = cdw_dm_key(g, dev, dmk, &dmn);
        sa2v_lf_side_n[0]++;
        dm_hit = cdw_dm[dms].valid && cdw_dm[dms].nkey == dmn && !memcmp(cdw_dm[dms].key, dmk, dmn * 4u);
        if (dm_hit && !(sa2v_land_side & 2)) {   /* live hit: the outputs from the memo */
            const uint32_t cnt = cdw_dm[dms].cnt;
            wr32(g + 0x0174F7E4u, cnt);
            for (uint32_t j = 0; j < 5u * cnt; j++) wr32(g + 0x0174F6F4u + 4u * j, cdw_dm[dms].rec[j]);
            wr32(g + 0x0174F7E8u, cdw_dm[dms].decl);
            wr8(g + 0x0174F818u, 0);
            sa2v_chunkdraw_counts[8]++; sa2v_lf_side_n[1]++;
            return 1;
        }
    }
    const uint32_t S0 = E - 0x30Cu;
    wr32(g + E, ret);
    wr32(g + S0, r->ebx);
    /* 0x41B930 (called with its return address 0x41BAEA at S0 - 4) */
    wr32(g + S0 - 4u, 0x0041BAEAu); wr32(g + S0 - 8u, r->esi);
    uint32_t cnt = 0;
    wr32(g + 0x0174F7E4u, 0);
    for (uint32_t j = 0; j < 12; j++) {
        if (!rd32(g + 0x0174F5D0u + 4u * j)) continue;
        for (uint32_t k = 0; k < 20; k += 4) wr32(g + 0x0174F6F4u + 20u * cnt + k, rd32(g + 0x0174F604u + 20u * j + k));
        wr32(g + 0x0174F7E4u, ++cnt);
    }
    /* the elements (sa2v_native_ninja2.c's 0x41BAD0, registers as locals) */
    uint32_t edx = cnt;
    wr32(g + S0 + 4, 0);
    if ((int32_t)edx > 0) {
        const uint32_t S1 = S0 - 0x0C;
        wr32(g + S0 - 4, r->ebp); wr32(g + S0 - 8, r->esi); wr32(g + S0 - 0x0C, r->edi);
        uint32_t ecx = S1 + 0x28, edi = 0x0174F6F8u;
        wr32(g + S1 + 0x14, edx);
        do {
            uint32_t eax = rd32(g + S1 + 0x10);
            const uint32_t esi = rd32(g + edi + 4);
            wr32(g + ecx - 0x0C, eax);
            eax = rd32(g + edi);
            uint32_t d = 0;
            wr32(g + ecx - 0x10, 0);
            if (eax == 9) { d = esi == 1 ? 2 : esi == 0 ? 1 : 0; }
            else if (eax == 0x0A) d = 2;
            else if (eax - 0x0D <= 7) { d = esi == 0 ? 0 : esi == 1 ? 1 : 0; }
            else if (eax - 0x0B <= 1) { if (esi == 1) d = 4; }
            wr32(g + ecx - 8, d); wr32(g + ecx - 4, 0); wr32(g + ecx + 4, 0);
            if (eax == 9) wr32(g + ecx, 0);
            else if (eax == 0x0A) wr32(g + ecx, 3);
            else if (eax == 0x0B || eax == 0x0C) { wr32(g + ecx, 9); wr32(g + ecx + 4, eax - 0x0B); }
            else if ((int32_t)eax >= 0x0D && (int32_t)eax <= 0x14) { wr32(g + ecx, 5); wr32(g + ecx + 4, eax - 0x0D); }
            const uint32_t sz = (d == 0 || d == 4) ? 4 : d == 1 ? 8 : d == 2 ? 0x0C : d == 3 ? 0x10 : 0;
            wr32(g + S1 + 0x10, rd32(g + S1 + 0x10) + sz);
            edi += 0x14; ecx += 0x18;
            wr32(g + S1 + 0x14, rd32(g + S1 + 0x14) - 1);
        } while (rd32(g + S1 + 0x14) != 0);
        edx = rd32(g + 0x0174F7E4u);
    }
    const uint32_t te = edx * 24;
    wr32(g + S0 + te + 0x0C, 0xFF); wr32(g + S0 + te + 0x10, 0); wr32(g + S0 + te + 0x14, 0);
    wr32(g + S0 + te + 0x18, 0); wr32(g + S0 + te + 0x1C, 0); wr32(g + S0 + te + 0x20, 0);
    const uint32_t n = edx + 1, elems = S0 + 0x0C;
    wr32(g + S0 - 4, n); wr32(g + S0 - 8, elems);
    /* 0x85F9E0 -> 0x85D7E0(mgr, elems; ecx = n): scan [mgr+10h] .. [mgr+14h] */
    const uint32_t mgr = rd32(g + dev + 0x0Cu), first = rd32(g + mgr + 0x10u), last = rd32(g + mgr + 0x14u);
    uint32_t found = 0;
    if (first <= last && !((last - first) % 0x608u) && rd32(g + mgr + 4u)) {
#if defined(CDW_RESEARCH)
        dz_calls++; dz_vec += (last - first) / 0x608u;
#endif
        for (uint32_t it = first; it != last; it += 0x608u) {
#if defined(CDW_RESEARCH)
            dz_scanned++;
#endif
            if (rd32(g + it) != n) continue;
            uint32_t i = 0;
            for (; i < n; i++) if (cdw_elem_key(g, it + 4u + 24u * i) != cdw_elem_key(g, elems + 24u * i)) break;
            if (i == n) { found = it; break; }
        }
    }
    uint32_t decl;
    if (found) {
        /* the guest's stack traffic of 0x85F9E0 / 0x85D7E0 (its 0xC20-byte frame holds the copy it compares) */
        const uint32_t F9 = S0 - 0x0Cu, F = F9 - 0x0Cu, A = (F - 4u) & ~7u, loc = A - 0xC20u;
        wr32(g + F9, 0x0041BC42u); wr32(g + F9 - 4u, elems); wr32(g + F9 - 8u, mgr); wr32(g + F, 0x0085F9F2u);
        wr32(g + F - 4u, r->ebp); wr32(g + A - 4u, 0xFFFFFFFFu); wr32(g + A - 8u, 0x0086E329u);
        wr32(g + loc, n);
        for (uint32_t k = 0; k < 24u * n; k += 4) wr32(g + loc + 4u + k, rd32(g + elems + k));
        wr32(g + loc - 4u, found);
        decl = rd32(g + found + 0x604u);
        sa2v_chunkdraw_counts[8]++;
    } else {
        r->ecx = dev; r->edx = elems; r->ebx = 0; r->eax = rd32(g + rd32(g + dev) + 0x9Cu);
        sa2v_chunkdraw_counts[9]++;
        icall(s, g, r, S0 - 8, 0x0041BC42u, rd32(g + rd32(g + dev) + 0x9Cu), CDW_SELF);
        decl = r->eax;
    }
    wr32(g + 0x0174F7E8u, decl);
    wr8(g + 0x0174F818u, 0);
    if (dm_on) {
        const uint32_t cnt = rd32(g + 0x0174F7E4u);
        if (dm_hit) {   /* verify (bit 2): the memo's prediction vs the full path */
            sa2v_lf_side_n[2]++;
            if (cdw_dm[dms].decl != decl || cdw_dm[dms].cnt != cnt || memcmp(cdw_dm[dms].rec, g + 0x0174F6F4u, 20u * cnt) != 0) sa2v_lf_side_n[3]++;
        } else if (found && cnt <= 12u) {
            cdw_dm[dms].nkey = dmn; memcpy(cdw_dm[dms].key, dmk, dmn * 4u); cdw_dm[dms].cnt = cnt; cdw_dm[dms].decl = decl;
            memcpy(cdw_dm[dms].rec, g + 0x0174F6F4u, 20u * cnt); cdw_dm[dms].valid = 1; sa2v_lf_side_n[4]++;
        }
    }
    return 1;
}

/* the mode early-outs of 0x42C030 / 0x42C0A0 / 0x42C170: nothing to do when [0x1A55831] == 1 or the mode cache
 * [0x25EFE50] already holds the mode */
static void cdw_mode(u8 *s, u8 *g, regs *r, uint32_t esp, gfn *f, uint32_t va, uint32_t ret, uint32_t mode) {
    if (rd8(g + 0x01A55831u) == 1 || rd32(g + 0x025EFE50u) == mode) return;
    NT_BEGIN();
    dcall(s, g, r, esp, ret, f, va);
    NT_END(T_NMODE);
}

#if !defined(CDW_CAPTURE)
/* Direct native routes for 0x42C730 (chunk lighting decode) and 0x42CA20 (chunk blend/mode), called from
 * sub_42cad0 / nce_walk_twin (sa2v_native_ninja2.c): bypasses translated x86 + gcall marshal on every strip. */
int sa2v_cdw_route_42c730(void *state, void *memory, uint32_t ebx, uint32_t S) {
    if (!(sa2v_chunkdraw_mode & CDW_DIRECT) || cdw_nolight) return 0;
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if ((rd32(g + 0x025F02D8u) & 0x80000u) && rd32(g + 0x01A5580Cu) != 0) return 0;
    const uint32_t dev = rd32(g + 0x01A557C0u);
    if (rd32(g + rd32(g + dev) + 0xF8u) != 0x00866E80u) return 0;
    const uint32_t Z = cdw_x87_quiet(rd32(g + 0x008AF004u)), ONE = 0x3F800000u;
    const uint8_t c6dc = rd8(g + 0x019346DCu);
    const uint32_t a1_0 = (c6dc & 1u) ? 0u : ((~ebx) & 1u);
    const uint32_t esi_f = (c6dc >> 1) & 1u;
    const uint8_t al = rd8(g + 0x026702E0u);
    const uint32_t edx_0 = rd32(g + 0x0174B360u);
    const uint32_t v8 = esi_f ? Z : ONE;
    const uint32_t v4 = edx_0 == 0u ? Z : edx_0 == 1u ? cdw_x87_quiet(rd32(g + 0x0165DFD4u)) : ONE;
    const uint32_t vec4[4] = { (al & 1u) ? ONE : Z, (al & 2u) ? ONE : Z, (al & 4u) ? ONE : Z, (al & 8u) ? ONE : Z };
#if RQ_ON
    {
        extern uint32_t sa2v_d3d9_l7c_cap __attribute__((weak));
        sa2v_d3d9 *const d_ = ((sa2v_chunkdraw_mode & CDW_CSKIP) && !(&sa2v_d3d9_l7c_cap && sa2v_d3d9_l7c_cap != 0u)) ? cdw_fe_ready_dev(g, dev) : NULL;
        if (__builtin_expect(d_ != NULL, 1)) {
            const uint32_t rs = rd32(g + 0x01A557BCu);
            cdw_4241e0_fast(g, d_, rs, 0u, a1_0 == 1u ? ONE : Z, ONE, v8, ONE, v4, vec4);
            cdw_4241e0_fast(g, d_, rs, 2u, Z, ONE, v8, ONE, v4, vec4);
            if (ebx & 2u) {
                cdw_4241e0_fast(g, d_, rs, 1u, Z, ONE, ONE, Z, ONE, vec4);
            } else {
                cdw_4241e0_fast(g, d_, rs, 1u, ONE, ONE, v8, Z, Z, vec4);
                cdw_4241e0_fast(g, d_, rs, 3u, Z, ONE, v8, Z, Z, vec4);
            }
            return 1;
        }
    }
#endif
    const uint32_t vec = S - 0x18u, E2 = S - 0x38u;
    wr32(g + vec,       vec4[0]);
    wr32(g + vec + 4u,  vec4[1]);
    wr32(g + vec + 8u,  vec4[2]);
    wr32(g + vec + 12u, vec4[3]);
    const uint32_t esp0 = rd32(s + N_ESP), cur0 = sa2v_cur_fn;
    regs r; get_regs(s, &r);
    cdw_route_in = 1;
    wr32(g + E2, 0x0041F764u);
    wr32(g + E2 + 4u, a1_0 == 1u ? ONE : Z); wr32(g + E2 + 8u, ONE); wr32(g + E2 + 0x0Cu, v8);
    wr32(g + E2 + 0x10u, vec); wr32(g + E2 + 0x14u, ONE); wr32(g + E2 + 0x18u, v4);
    cdw_4241e0(s, g, &r, E2, dev, 0u, 0u);
    wr32(g + E2, 0x0042C84Du);
    wr32(g + E2 + 4u, Z); wr32(g + E2 + 8u, ONE); wr32(g + E2 + 0x0Cu, v8);
    wr32(g + E2 + 0x10u, vec); wr32(g + E2 + 0x14u, ONE); wr32(g + E2 + 0x18u, v4);
    cdw_4241e0(s, g, &r, E2, dev, 2u, 0u);
    if (ebx & 2u) {
        wr32(g + E2, 0x0042CA17u);
        wr32(g + E2 + 4u, Z); wr32(g + E2 + 8u, ONE); wr32(g + E2 + 0x0Cu, ONE);
        wr32(g + E2 + 0x10u, vec); wr32(g + E2 + 0x14u, Z); wr32(g + E2 + 0x18u, ONE);
        cdw_4241e0(s, g, &r, E2, dev, 1u, 0u);
    } else {
        wr32(g + E2, 0x0042C8F0u);
        wr32(g + E2 + 4u, ONE); wr32(g + E2 + 8u, ONE); wr32(g + E2 + 0x0Cu, v8);
        wr32(g + E2 + 0x10u, vec); wr32(g + E2 + 0x14u, Z); wr32(g + E2 + 0x18u, Z);
        cdw_4241e0(s, g, &r, E2, dev, 1u, 0u);
        wr32(g + E2, 0x0042C98Cu);
        wr32(g + E2 + 4u, Z); wr32(g + E2 + 8u, ONE); wr32(g + E2 + 0x0Cu, v8);
        wr32(g + E2 + 0x10u, vec); wr32(g + E2 + 0x14u, Z); wr32(g + E2 + 0x18u, Z);
        cdw_4241e0(s, g, &r, E2, dev, 3u, 0u);
    }
    cdw_route_in = 0;
    wr32(s + N_ESP, esp0);
    sa2v_cur_fn = cur0;
    return 1;
}
int sa2v_cdw_route_42ca20(void *state, void *memory, uint32_t ebx, uint32_t S) {
    if (!(sa2v_chunkdraw_mode & CDW_DIRECT)) return 0;
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t dev = rd32(g + 0x01A557C0u);
    if (rd32(g + rd32(g + dev) + 0x5Cu) != 0x00869070u) return 0;
    const uint32_t ebp = rd8(g + 0x01A55832u) ? 1u : ((ebx & 0x88u) != 0u ? 1u : 0u);
    const uint32_t v264 = rd32(g + 0x025F0264u);
    const uint32_t esi = (v264 >> 11) & 7u;
    const uint32_t edi = rd8(g + 0x01A55833u) == 1u ? 3u : ((v264 >> 8) & 7u);
    /* Wave 34B: zero-get_regs fast early-out when all 3 blend states + shader mode already match device cache! */
    const uint32_t v8 = cdw_map_bbf0(g, esi), v9 = cdw_map_bbf0(g, edi);
    uint32_t want_mode = 0u;
    if (ebp == 1u) {
        if ((ebx & 0x80u) || (v264 & 0x3800u) == 0x800u || (v264 & 0x700u) == 0x100u) want_mode = 2u;
        else { const uint32_t p840 = rd32(g + 0x01A55840u); want_mode = (p840 && rd32(g + p840) == 0x0Eu) ? 1u : 2u; }
    }
    if (__builtin_expect(!CDW_LP_REC() && rd8(g + dev + 0x374u) &&
        !rd8(g + dev + 0x35Cu + 7u) && !rd8(g + dev + 0x35Cu + 8u) && !rd8(g + dev + 0x35Cu + 9u) &&
        rd32(g + dev + 0x300u + 28u) == (ebp == 1u ? 1u : 0u) &&
        rd32(g + dev + 0x300u + 32u) == v8 &&
        rd32(g + dev + 0x300u + 36u) == v9 &&
        (rd8(g + 0x01A55831u) == 1u || rd32(g + 0x025EFE50u) == want_mode), 1)) {
        return 1;
    }
    const uint32_t esp0 = rd32(s + N_ESP), cur0 = sa2v_cur_fn;
    regs r; get_regs(s, &r);
    cdw_869070(s, g, &r, S - 28u, dev, 7, ebp == 1u);
    cdw_869070(s, g, &r, S - 28u, dev, 8, v8);
    cdw_869070(s, g, &r, S - 28u, dev, 9, v9);
    if (want_mode == 2u)      cdw_mode(s, g, &r, S - 4u, sub_42c170, 0x42C170u, 0x0042CCAAu, 2u);
    else if (want_mode == 1u) cdw_mode(s, g, &r, S - 4u, sub_42c0a0, 0x42C0A0u, 0x0042CCAAu, 1u);
    else                      cdw_mode(s, g, &r, S - 4u, sub_42c030, 0x42C030u, 0x0042CCAAu, 0u);
    wr32(s + N_ESP, esp0);
    sa2v_cur_fn = cur0;
    return 1;
}
#endif

/* chunkdraw bit CDW_PREF: memory hints for the mesh set after this one (reads that the native does anyway, issued one
 * mesh set early so the misses overlap with this mesh set's work; prefetches never change memory or results) */
static void cdw_prefetch_next(const u8 *g, uint32_t ms1) {
    const uint32_t ents = rd32(g + ms1), n = rd32(g + ms1 + 4u), list = rd32(g + ms1 + 8u);
    PF(g + ents); if (n > 8) PF(g + ents + 64u);
#if defined(CDW_HAVE_MEMO)
    if ((sa2v_chunkdraw_mode & CDW_MEMO) && cdw_memo_epoch == cdw_map_epoch) {
        const uint32_t i = cdw_memo_slot(list);
        const unsigned w = cdw_memo[i][1].key == list;
        if (cdw_memo[i][w].key == list && list) { const uint32_t nd = cdw_memo[i][w].node; PF(g + nd); PF(g + nd + 0x24u); }
    }
#else
    (void)list;
#endif
    /* the texture entry of a state-8 word, if the entries are already in the cache (they were usually prefetched one
     * mesh set earlier still) */
    for (uint32_t k = 0; k < n && k < 12u; k++) {
        if (rd8(g + ents + 8u * k) != 8) continue;
        const uint32_t v = rd32(g + ents + 8u * k + 4u);
        PF(g + rd32(g + rd32(g + rd32(g + 0x02670544u) + 0x20u)) + 12u * (v & 0x1FFFu) + 8u);
        break;
    }
}

/* ---- round 11: the texture-chain look-ahead (an extension of bit CDW_PREF 32). The state-8 handler of a mesh set chases
 * [[[0x2670544]+20h]] + 12*idx + 8 -> tex -> [tex+0Ch] = tx -> [tx+1Ch] / [tx+20h] = w -> [w+0Ch] = the D3D texture, four
 * dependent cold lines on the Vita (the texture objects live anywhere on the heap), plus [tex+8] -> [[0x1A55790]+4*ti] ->
 * tex2 -> [tex2+0Ch] for the second texture. A cache of the result cannot be validated without re-reading the chain
 * (the texture list is rewritten by texture loads with no hook here), so instead the chain of the NEXT mesh set is
 * walked one step at a time between this set's work: each step loads the pointer the previous step prefetched and
 * prefetches the next line. Loads only, results discarded: no memory or call changes, exact by construction. */
static struct { uint32_t stage, entry, tex, tx; } cdw_la;
/* bit 32's per-set entry, out of line (the hot loop's text; bit 32 is off in play): the round-4 prefetch of the next
 * mesh set, then its state-8 word -> its texture-table entry */
static __attribute__((noinline)) void cdw_la_begin(const u8 *g, uint32_t ms, int32_t cnt) {
    cdw_la.stage = 0;
    if (cnt <= 1) return;
    const uint32_t ms1 = ms + 0x10u;
    cdw_prefetch_next(g, ms1);
    const uint32_t ents = rd32(g + ms1), n = rd32(g + ms1 + 4u);
    for (uint32_t k = 0; k < n && k < 12u; k++) {
        if (rd8(g + ents + 8u * k) != 8) continue;
        const uint32_t v = rd32(g + ents + 8u * k + 4u), root = rd32(g + 0x02670544u);
        if (!root) return;
        const uint32_t lst = rd32(g + rd32(g + root + 0x20u));
        cdw_la.entry = lst + 12u * (v & 0x1FFFu); PF(g + cdw_la.entry + 8u); cdw_la.stage = 1;
        return;
    }
}
static __attribute__((noinline)) void cdw_la_step(const u8 *g) {
    switch (cdw_la.stage) {
    case 1: cdw_la.tex = rd32(g + cdw_la.entry + 8u); if (cdw_la.tex) { PF(g + cdw_la.tex + 8u); cdw_la.stage = 2; } else cdw_la.stage = 0; break;
    case 2: cdw_la.tx = rd32(g + cdw_la.tex + 0x0Cu); if (cdw_la.tx) { PF(g + cdw_la.tx + 0x1Cu); PF(g + cdw_la.tx + 0x20u); cdw_la.stage = 3; } else cdw_la.stage = 0; break;
    case 3: { const uint32_t w = rd32(g + cdw_la.tx + 0x20u); if (w) PF(g + w + 0x0Cu);
              const uint32_t tl = rd32(g + 0x01A55790u), ti = rd32(g + cdw_la.tex + 8u);   /* the second texture, when the entry names one */
              if (tl && ti != 0xFFFFFFFFu && (rd32(g + cdw_la.tx + 0x1Cu) & 0x8000u)) { cdw_la.entry = tl + 4u * ti; PF(g + cdw_la.entry); cdw_la.stage = 4; } else cdw_la.stage = 0; break; }
    case 4: { const uint32_t t2 = rd32(g + cdw_la.entry); if (t2) PF(g + t2 + 0x0Cu); cdw_la.stage = 0; break; }
    default: break;
    }
}

#if !defined(CDW_CAPTURE)
#include "sa2v_ln3.inc"      /* land-native v3 M2: the native state-list apply for land models (run.cfg land_nat3) */
CDW_GLOBAL int sa2v_ln3_obj; CDW_GLOBAL uint32_t sa2v_ln3_objn[2];   /* run.cfg ln3_obj= (host SA2V_LN3_OBJ): land_nat3 for GC models outside the land passes; [0] such models seen */
#include "sa2v_pkland.inc"   /* hybrid render packet, first test: land piece capture cost (run.cfg pk_land) */
#include "sa2v_lstfa.inc"    /* native-lst: lst_fa (the game's 0x41FA60 by land_nat3's state-8 tail) + lst_dev (the shader-select chain's device call direct) */
/* Direct native route for 0x42C4D0 (chunk texture-ID bind) called from sub_42cad0 / nce_walk_twin (rv1214v):
 * bypasses translated Remill x86 0x42C4D0 + gcall marshal on every texture chunk across all stages. */
int sa2v_cdw_route_42c4d0(void *state, void *memory, uint32_t tid_word, uint32_t cx_word, uint32_t S) {
    (void)S;
    if (sa2v_lst_fa != 1 || sa2v_nl_time) return 0;
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t p544 = rd32(g + 0x02670544u);
    const uint32_t esi = rd32(g + p544 + 0x20u);
    const uint32_t edx = rd32(g + esi);
    const uint32_t idx = tid_word & 0x1FFFu;
    const uint32_t tex = rd32(g + edx + 12u * idx + 8u);
    const uint32_t tx = rd32(g + tex + 0x0Cu);
    const uint32_t flg = rd32(g + tx + 0x1Cu);
    const uint32_t ti = (flg & 0x8000u) ? rd32(g + tex + 8u) : 0xFFFFFFFFu;
    const uint32_t tl = rd32(g + 0x01A55790u);
    if (__builtin_expect(sa2v_self_tp() != sa2v_lfa_owner || L3.why != 0u || !L3.d || !L3.rt, 0)) return 0;
    if (__builtin_expect((L3.rt->trapped | L3.rt->trace) || sa2v_glue_clock || !cdw_dev_is(g, 0xECu, 0x00867540u), 0)) return 0;
    if (__builtin_expect((ti != 0xFFFFFFFFu && tl && rd32(g + tl + 4u * ti)) || (rd32(g + 0x01AF1960u) & 4u), 0)) return 0;
    const uint32_t w = rd32(g + tx + 0x20u);
    const uint32_t ebx = (cx_word & 0x2000u) ? 0u : ((cx_word & 0x8000u) ? 2u : 1u);
    const uint32_t edi = (cx_word & 0x1000u) ? 0u : ((cx_word & 0x4000u) ? 2u : 1u);
    wr32(g + 0x01A55840u, tx + 4u);
    wr32(g + 0x01934768u, w);
    wr32(g + 0x0193476Cu, ebx);
    wr32(g + 0x01934770u, edi);
    wr32(g + 0x01934774u, 1u);
    wr32(g + 0x01934778u, 1u);
    wr32(g + 0x0193477Cu, flg >> 31);
    wr32(g + 0x01934780u, ti);
    sa2v_lfa_n[LFA_CALLS]++; sa2v_lfa_n[LFA_LEAN]++;
    const int live0 = L3.live; u8 *const g0 = L3.g; const u8 *const s0 = L3.s;
    const uint32_t tf0 = sa2v_ln3_n[L3N_TEXFAIL];
    L3.g = g; L3.s = s; L3.live = 1;
    uint32_t old79c;
    (void)l3_fa(w, ebx, edi, 1u, 1u, ti, 0u, &old79c);
    sa2v_lfa_n[LFA_TEXFAIL] += sa2v_ln3_n[L3N_TEXFAIL] - tf0;
    L3.g = g0; L3.s = s0; L3.live = live0;
    return 1;
}
int sa2v_lst_fa_direct(void *state, void *memory, uint32_t fp,
                       uint32_t w, uint32_t k1m, uint32_t k2m,
                       uint32_t k3m, uint32_t k4m, uint32_t ti, uint32_t arg) {
    if (sa2v_lst_fa != 1 || sa2v_nl_time) return 0;
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (__builtin_expect(sa2v_self_tp() != sa2v_lfa_owner || L3.why != 0u || !L3.d || !L3.rt, 0)) return 0;
    if (__builtin_expect((L3.rt->trapped | L3.rt->trace) || sa2v_glue_clock || !cdw_dev_is(g, 0xECu, 0x00867540u), 0)) return 0;
    sa2v_lfa_n[LFA_CALLS]++;
    const int live0 = L3.live; u8 *const g0 = L3.g; const u8 *const s0 = L3.s;
    const uint32_t tf0 = sa2v_ln3_n[L3N_TEXFAIL];
    L3.g = g; L3.s = s; L3.live = 1;
    uint32_t old79c;
    const uint32_t ret2 = l3_fa(w, k1m, k2m, k3m, k4m, ti, arg, &old79c);
    sa2v_lfa_n[LFA_TEXFAIL] += sa2v_ln3_n[L3N_TEXFAIL] - tf0;
    if (__builtin_expect(ret2 != 0u, 0)) {
        regs r; get_regs(s, &r);
        const uint32_t eax0 = r.eax, edx0 = r.edx;
        sa2v_lfa_n[LFA_PAIR]++;
        r.eax = old79c; dcall(s, g, &r, fp - 0x30u, ret2, sub_41b1f0, 0x41B1F0u);
        r.eax = eax0; r.edx = edx0;
        put_regs(s, &r);
    }
    L3.g = g0; L3.s = s0; L3.live = live0;
    sa2v_lfa_n[LFA_LEAN]++;
    return 1;
}
#endif
static void cdw_42bed0(u8 *s, u8 *g) {
    PF_MODEL_BEGIN();
    const uint32_t E = rd32(s + N_ESP);
    regs r; get_regs(s, &r);
    const regs in = r;
    const uint32_t model = rd32(g + E + 4u);
    /* push ebp; mov ebp,esp; and esp,-8; push ecx; push ebx; push esi; push edi */
    const uint32_t ebp = E - 4u, fb = ((E - 4u) & ~7u) - 16u;
    wr32(g + E - 4u, in.ebp);
    uint32_t eax = rd32(g + 0x025F02D8u);
    if ((eax ^ rd32(g + 0x0193474Cu)) & 0x80000u) {
        wr32(g + 0x0193471Cu, rd32(g + 0x0193471Cu) | 0x0F00F3u);
        wr32(g + 0x0193474Cu, eax);
        wr32(g + 0x01934738u, 0xFFFFFFFFu); wr32(g + 0x0193473Cu, 0xFFFFFFFFu);
    }
#if defined(CDW_RESEARCH)
    { void ln2_model_fwd(uint32_t); ln2_model_fwd(model); }   /* land-native2 M1b: per-instance inputs (sa2v_ln2.inc) */
#endif
#if !defined(CDW_CAPTURE)
    if (__builtin_expect(sa2v_pk_land != 0, 0) && sa2v_pk_land < 3 && sa2v_cdw_land > 0) { if (!pkl_open) { pkl_open = 1; pkl_pass_begin(g); } pkl_model(g, model); }   /* ov26-packet: capture only (sa2v_pkland.inc) */
#endif
    if (rd32(g + model)) cdw_42be10(g, rd32(g + model));
    /* land-native v3 (sa2v_ln3.inc): 1 = the native state-list apply, 2 = verify against the stock one */
    int l3m = 0;
#if !defined(CDW_CAPTURE)
    if (__builtin_expect(sa2v_land_nat3 != 0, 0) && (sa2v_cdw_land > 0 || sa2v_ln3_obj)) {   /* ln3_obj: the same native state list + direct draws for GC models drawn OUTSIDE a land pass (object draws through 0x42B5A0) */
        if (sa2v_cdw_land <= 0) sa2v_ln3_objn[0]++;
        sa2v_ln3_n[L3N_MODELS]++;
        if (l3_model_ok(g)) {
            l3m = sa2v_land_nat3 == 2 ? 2 : 1;               /* 1 and 3: native list; 3 also: native draw calls (M4) */
            l3_model_begin(s, g, model, l3m == 1);
            if (l3m == 1) sa2v_ln3_n[L3N_NATIVE]++;
            l3_direct = sa2v_land_nat3 == 3;   /* CDW_CULL: tested inside l3_draw_vb (mdraw 12-12) */
            l3_vdraw = l3m == 2;
        }
        else sa2v_ln3_n[L3N_REFUSED]++;
    }
#else
    (void)l3m;
#endif
    sa2v_chunkdraw_counts[0]++;
    PF_MODEL_END();
#if defined(CDW_RESEARCH)
    if (cdw_census) { cz.models++; cz_model_evt = 1; }
#endif
    r.ebp = ebp; r.ebx = model;
    const int lp = CDW_LP_ON();
    for (int pass = 0; pass < 2; pass++) {
        if (!(rd8(g + CDW_PASS_FLAGS) & (1u << pass))) continue;
        cdw_pass = pass;
        int32_t cnt = (int32_t)rd16(g + model + 0x10u + 2u * pass);
        uint32_t ms = rd32(g + model + 8u + 4u * pass);
#if !defined(CDW_CAPTURE)
        if (__builtin_expect(l3m != 0, 1)) { L3.ms0 = ms; L3.nms = (uint32_t)cnt; L3.r = &r; L3.esp = fb - 0x200u; }
#endif
        for (; cnt > 0; cnt--, ms += 0x10u) {
            sa2v_chunkdraw_counts[1]++;
#if defined(CDW_RESEARCH)
            { void ln2_set_fwd(uint32_t, uint32_t); ln2_set_fwd(ms, (uint32_t)pass); }   /* land-native2 comparison (sa2v_ln2.inc) */
#endif
            PF_SET_BEGIN(g);     /* chunkdraw_prof (SA2V_CHUNKDRAW_PROF_BUILD only) */
            PKC_SET_BEGIN(g, ms, pass, fb);   /* packet census (research only) */
            const int la = (sa2v_chunkdraw_mode & CDW_PREF) != 0;
            if (la) cdw_la_begin(g, ms, cnt);
#if defined(CDW_HAVE_MEMO)
            if ((sa2v_chunkdraw_mode & (CDW_TEXPF | CDW_KEYTAB)) == (CDW_TEXPF | CDW_KEYTAB)) {   /* bit 16384 + 8192: the keyed entry's two lines */
                const u8 *pe = (const u8 *)&cdw_nd[cdw_nk_slot(rd32(g + ms + 8u))]; PF(pe); PF(pe + 32);
            }
#endif
            r.esi = ms; r.edi = (uint32_t)cnt;
            CDW_PK_SET_BEGIN(s, g, &r, fb, ms, pass);   /* the packet build only (sa2v_packet.c): a valid packet replays the set and `continue`s */
            { PS_BEGIN(PS_STATELIST); NLT_T0();
#if !defined(CDW_CAPTURE)
              if (__builtin_expect(l3m == 1, 1)) {
                  l3_list_live(ms); sa2v_ln3_n[L3N_SETS]++;
              } else if (__builtin_expect(l3m == 2, 0)) {
                  const int ok = l3_set_ok(ms);
                  if (ok) l3_list(ms);
                  else sa2v_ln3_n[L3N_SETS_STOCK]++;
                  cdw_42bdb0(s, g, &r, fb, ms, pass ? 0x0042BF77u : 0x0042BF37u, lp && !pass);
                  if (!ok) l3_model_begin(s, g, model, 0);   /* resync the prediction to the stock state */
              } else
#endif
              cdw_42bdb0(s, g, &r, fb, ms, pass ? 0x0042BF77u : 0x0042BF37u, lp && !pass);
              NLT_T1(NLT_STATE); PS_END(); }
            if (la) cdw_la_step(g);
            r.esi = ms; r.edi = (uint32_t)cnt; r.ebx = model; r.ebp = ebp;
#if !defined(CDW_CAPTURE)
            if (__builtin_expect(l3m == 2, 0)) l3_mode_pre();
#endif
            if (!pass) {
                cdw_mode(s, g, &r, fb, sub_42c030, 0x42C030u, 0x0042BF3Cu, 0);
            } else {
                const uint32_t a = rd32(g + 0x019346D8u), m = rd32(g + 0x01A55840u);
                if ((a & 0x3800u) != 0x800u && (a & 0x700u) != 0x100u && m && rd8(g + m) == 0x0Eu)
                    cdw_mode(s, g, &r, fb, sub_42c0a0, 0x42C0A0u, 0x0042BFABu, 1);
                else
                    cdw_mode(s, g, &r, fb, sub_42c170, 0x42C170u, 0x0042BFB2u, 2);
            }
#if !defined(CDW_CAPTURE)
            if (__builtin_expect(l3m == 2, 0)) l3_mode_post();
#endif
            if (rd8(g + 0x0174F818u)) {
                PKC_DECL();
                NT_BEGIN(); PS_BEGIN(PS_DECL);
                if (!((sa2v_chunkdraw_mode & CDW_DECL) && cdw_41bad0(s, g, &r, fb - 4u, pass ? 0x0042BFB7u : 0x0042BF41u)))
                    dcall(s, g, &r, fb, pass ? 0x0042BFB7u : 0x0042BF41u, sub_41bad0, 0x41BAD0u);
                PS_END(); NT_END(T_NDECL);
            }
            if (la) cdw_la_step(g);
#if !defined(CDW_CAPTURE)
            if (__builtin_expect(l3m == 2, 0)) l3_verify_draw();   /* after the stock set, mode and declaration */
#endif
            const uint32_t list = rd32(g + ms + 8u), size = rd32(g + ms + 0x0Cu);
            wr32(g + fb - 4u, size); wr32(g + fb - 8u, list);
#if !defined(CDW_CAPTURE)
            { extern int sa2v_rv2n_gc, sa2v_d3d9_gc_arm; sa2v_d3d9_gc_arm = !pass && sa2v_rv2n_gc && l3m != 2; }   /* rv2n_gc (stagec-pr1, sa2v_d3d9.c gc_draw): this set's cached draws */
#endif
            { NT_BEGIN(); PS_BEGIN(PS_DRAW); NLT_T0();
              const int hit = cdw_41c9b0_hit(s, g, &r, fb - 8u - 4u - 0x84u, list);
#if !defined(CDW_CAPTURE)
              { extern int sa2v_d3d9_gc_arm; sa2v_d3d9_gc_arm = 0; }
#endif
              PS_END();
              if (hit) { NT_END(T_NHIT); sa2v_chunkdraw_counts[2]++; }
              else {
                  sa2v_chunkdraw_counts[3]++;
                  PKC_MISS();
                  NT_BEGIN();
                  r.esi = ms; r.edi = (uint32_t)cnt; r.ebx = model; r.ebp = ebp; r.eax = list; r.edx = size;
#if defined(CDW_RESEARCH)
                  const int mb = cdw_misslog ? cdw_miss_in_map(g, list) : 0;
#endif
                  cdw_miss_call(s, g, &r, fb - 8u, pass ? 0x0042BFC4u : 0x0042BF4Eu);
                  NT_END(T_NMISS);
#if defined(CDW_RESEARCH)
                  if (cdw_misslog) { extern unsigned g_frames_presented(void);
                                     fprintf(stderr, "CHUNKDRAW MISS frame %u key %08x size %u pass %d flag %u model %08x before %d after %d dlnat %u/%u presented %u land %d\n",
                                           rd32(g + CDW_FRAME_COUNTER), list, size, pass, rd8(g + 0x0093BEB3u), model, mb, cdw_miss_in_map(g, list),
                                           sa2v_chunkdraw_dlnat[0], sa2v_chunkdraw_dlnat[1], g_frames_presented(), sa2v_cdw_land > 0); }
#endif
              } NLT_T1(NLT_DRAW); }
            if (la) { cdw_la_step(g); cdw_la_step(g); }
            CDW_PK_SET_END(s, g, &r);
            PKC_SET_END(g);
            PF_SET_END();
        }
    }
#if !defined(CDW_CAPTURE)
    l3_direct = 0; l3_vdraw = 0;
#endif
    r.eax = 0; r.ebx = in.ebx; r.esi = in.esi; r.edi = in.edi; r.ebp = in.ebp;
    put_regs(s, &r);
    wr32(s + N_ESP, E + 4u);
}
#if !defined(CDW_CAPTURE) && defined(__arm__)
/* Wave 67F: one-time exact stock GC material + Identity WV/Proj setup for Tier 2 CPU-skinned flock batching (nat_6f6590).
 * Runs 0x42BFF0 + Identity 0x424350 + 0x42BE10 + 0x42BDB0(opq[0]) + 0x42C030 + 0x41BAD0; returns guest decl COM addr (0 on fail). */
uint32_t sa2v_cdw_setup_gc_mat(void *state, uint8_t *g, uint32_t model) {
    extern void *sub_42bff0(void *, uint32_t, void *);
    extern void *sub_424350(void *, uint32_t, void *);
    u8 *s = (u8 *)state;
    const uint32_t E = rd32(s + N_ESP);
    regs in, r; get_regs(s, &in); r = in;
    const uint32_t fb = E - 0x40u;
    const uint32_t ms = rd32(g + model + 8u);
    if (!ms || !rd16(g + model + 0x10u)) return 0u;
    /* 1. 0x42BFF0(): reset GC force flags & bind GC shader */
    dcall(s, g, &r, fb, 0x0042D940u, sub_42bff0, 0x0042BFF0u);
    /* 2. Upload Identity WorldView (0x01AF1160) -> WVP = Proj via 0x424350(eax=0x01AF1160, [esp]=[0x01A557BC]) */
    static const float id4[16] = { 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1 };
    memcpy(g + 0x01AF1160u, id4, 64u);
    wr32(g + fb - 4u, rd32(g + 0x01A557BCu));
    r.eax = 0x01AF1160u;
    dcall(s, g, &r, fb - 4u, 0x0042D960u, sub_424350, 0x00424350u);
    /* 3. Force all GC state slots dirty + apply vertex desc, opq[0] state list, opaque mode, and vertex declaration */
    for (unsigned k = 0u; k < 11u; k++) wr32(g + 0x01934714u + 4u * k, 1u);
    if (rd32(g + model)) cdw_42be10(g, rd32(g + model));
    cdw_42bdb0(s, g, &r, fb, ms, 0x0042BF37u, 0);
    cdw_mode(s, g, &r, fb, sub_42c030, 0x42C030u, 0x0042BF3Cu, 0);
    wr8(g + 0x0174F818u, 1u);
    if (!((sa2v_chunkdraw_mode & CDW_DECL) && cdw_41bad0(s, g, &r, fb - 4u, 0x0042BF41u)))
        dcall(s, g, &r, fb, 0x0042BF41u, sub_41bad0, 0x41BAD0u);
    put_regs(s, &in);
    wr32(s + N_ESP, E);
    const uint32_t fmt = rd32(g + 0x0174F7E8u);
    if (fmt < 0x10000u || rd32(g + fmt + 0x24u) != 24u) return 0u;
    return rd32(g + fmt + 0x1Cu);
}
#endif
