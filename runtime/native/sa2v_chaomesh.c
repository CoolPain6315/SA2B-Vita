/* sa2v_chaomesh.c: native Chao mesh strip drawers + a direct GX_End (chao-draw, 2026-11-05; run.cfg chao_mesh= / chao_mesh_gx=, default 0).
 *
 * What it replaces (VERIFIED by disassembly of the unpacked Steam exe, tools: scratchpad dis.py; DTIME evidence/chaodtime-1105-2201, geometry
 * trace evidence 2026-11-05): a Chao body is drawn by 0x56E1E0 -> 0x56DDD0 -> 0x56D7C0 (chunk list interpreter; 0x56D9F0 is the same walk for the
 * [0x1AED2CC] pass), which hands every strip chunk to one of seven strip drawers by the model's vertex-chunk type (word [0x56D7C0 arg 2]):
 *   0x5A4E20 (0x23, no UV) pos + colour 16 B | 0x5A5050 (0x29) pos + normal 24 B | 0x5A52A0 (0x2A) pos + normal + colour 28 B |
 *   0x5A5530 (0x23, UV) pos + colour + uv 24 B | 0x5A57C0 (0x29, UV) pos + normal + uv 32 B | 0x5A5B10 (0x2A, UV) pos + normal + colour + uv 36 B |
 *   0x5A5DE0 (0x56D9F0 pass) pos + normal 24 B (u, v skipped)
 * Each: store the vertex-element tables 0x174F5D0.., call 0x41BAD0 (declaration), then per strip {int16 length (negative = reversed winding), n x
 * (index [, u, v])}: pick the cull value from the table 0x174BBD8 (key 0 when the flag argument is set, else 2 for a reversed and 1 for a normal
 * strip) and call the wrapper's SetState (0x869070, state 2) through the device wrapper vtable +5Ch, write the strip's vertices into the UP
 * buffer [0x1933EF8] + [0x1933F0C] (positions / normals copied as dwords through the x87 (quiet NaNs), the colour rotated right 8, u and v
 * as float(int16 * (float)1/255)), then call 0x41C070 (GX_End: DrawPrimitiveUP through the wrapper 0x867D60, SetStreamSource(0, NULL)).
 * On the Vita, per strip ~7 vertices x a lifted loop + 5.7 us of GX_End (three COM dispatch hops + the front end) + the SetState wrapper.
 *
 * chao_mesh = 1: the drawers 0x5A5530 / 0x5A57C0 / 0x5A5DE0 (the three the gardens call; the other four run translated) as C: the same guest
 * stores (tables, buffer bytes, [0x1933F0C]), the same order of effects (0x41BAD0, state calls, draw per strip), with
 *   - the SetState wrapper's cache-hit exit taken in C (no effect: cache enabled [w+374h], no force flag [w+35Ch+state], value equal),
 *     misses perform the wrapper's state-2 body (cache update, SetRenderState through the COM table) directly, in the wrapper's order;
 *   - GX_End done directly (below) instead of a guest call per strip.
 * chao_mesh = 2: verify (see the end of this file). chao_mesh_gx = 1: the same direct GX_End also answers every other guest call of 0x41C070
 * (sa2v_dw_41c070 entry), 2 = verify of the argument derivation.
 * Direct GX_End (cm_gx_end): derives exactly what 0x41C070 + 0x867D60 derive from the pending-primitive globals (prim kind table, count,
 * start, decl struct, stride; wrapper cache fields [w+60h] [w+64h] [w+374h]) and calls the same three COM methods (SetVertexDeclaration unless
 * the wrapper cache says it is set, DrawPrimitiveUP, SetStreamSource(0,0,0,0)) straight through the resolved front-end method of the device
 * object, under exactly the conditions of sa2v_chunkdraw.c com_fast (no trace / trap / glue clock, own-core mode only for unlocked methods, no
 * `after` hook, live object with its vtable entry unchanged); anything else runs the guest's 0x41C070 chain unchanged.
 * Not reproduced (dead): the guest stack below ESP, flags, EAX / ECX / EDX after the return (callers of the drawers reload them: 0x56D7C0
 * returns through add esp / pop without reading them), x87 exception flags; the x87 stack is unchanged (the drawers push and pop). The native
 * requires the x87 rounding control = nearest (the u, v conversion is the single rounding of an exact product in every precision mode); else
 * the translated body runs. Not taken for a strip count of 0 (the translated loop would run 2^16 / 2^32 times).
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sa2v_com.h"
#include "sa2v_rt.h"
#include "sa2v_d3d9.h"
#include "sa2v_gfx_fill.h"
#include "sa2v_chaosmerge.h"
#include "sa2v_stripprof.h"   /* chao-dwalk: section timers (SA2V_STRIP_PROF builds, run.cfg strip_prof=1) */
#if defined(__arm__)
#include "sa2v_plat.h"
#endif
sa2v_d3d9 *sa2v_d3d9_of(sa2v_rt *rt);

#if defined(__arm__)
#  include "offsets_vita.h"
#  define N_EAX VITA_EAX
#  define N_ECX VITA_ECX
#  define N_EDX VITA_EDX
#  define N_EBX VITA_EBX
#  define N_EBP VITA_EBP
#  define N_ESI VITA_ESI
#  define N_EDI VITA_EDI
#  define N_ESP VITA_ESP
#  define N_CW  VITA_FPU_CW
#else
#  include "offsets_host.h"
#  define N_EAX HOST_EAX
#  define N_ECX HOST_ECX
#  define N_EDX HOST_EDX
#  define N_EBX HOST_EBX
#  define N_EBP HOST_EBP
#  define N_ESI HOST_ESI
#  define N_EDI HOST_EDI
#  define N_ESP HOST_ESP
#  define N_CW  HOST_FPU_CW
#endif
#if defined(__arm__)
extern void (*sa2v_d3d9_diag_log)(const char *) __attribute__((weak));
#define NATLOG(...) do { char nl_[400]; snprintf(nl_, sizeof nl_, __VA_ARGS__); if (sa2v_d3d9_diag_log) sa2v_d3d9_diag_log(nl_); } while (0)
#else
#define NATLOG(...) do { fprintf(stderr, __VA_ARGS__); fputc(10, stderr); } while (0)
#endif

#define CM_SB 4096u   /* the guest state block (tools/x87sem/glue/sa2v_glue.h SA2V_GLUE_STATE_BYTES) */
typedef uint8_t u8;
typedef void *gfn(void *, uint32_t, void *);
typedef uint32_t __attribute__((may_alias, aligned(1))) u32u;
typedef uint16_t __attribute__((may_alias, aligned(1))) u16u;
static inline uint32_t rd32(const u8 *p) { return *(const u32u *)p; }
static inline void wr32(u8 *p, uint32_t v) { *(u32u *)p = v; }
static inline uint32_t rd16z(const u8 *p) { return *(const u16u *)p; }
static inline int32_t rd16s(const u8 *p) { return (int16_t)*(const u16u *)p; }
/* a float copied through the x87 (FLD / FSTP dword): the bits, a signalling NaN comes out quiet (neon8: 3-insn ARM immediate) */
static inline uint32_t quiet(uint32_t u) { return ((u << 1) > 0xFF000000u) ? (u | 0x00400000u) : u; }

extern volatile uint32_t sa2v_cur_fn;
#define MARK(va) (sa2v_cur_fn = (va))

int sa2v_chao_mesh;      /* run.cfg chao_mesh=: 0 translated (default), 1 native drawers, 2 verify */
int sa2v_chao_mesh_gx;   /* run.cfg chao_mesh_gx=: 0 guest 0x41C070 (default), 1 direct GX_End for every caller, 2 verify */

gfn tsx_5a57c0, tsx_5a5de0, tsx_5a5530;
gfn cmt_5a57c0, cmt_5a5de0, cmt_5a5530;   /* verify copies: the translated bodies with their callees renamed cmc_X and indirect calls to __remill_function_cmic */
gfn sub_41bad0, sub_42c170, sub_42c0a0, sub_869070, sub_41c070;
void *sa2v_dw_41c070(void *, uint32_t, void *);
static int cm_dry;                       /* verify: 1 = the native runs with faked callees (log 0), 2 = the translated copy (log 1) */
static uint32_t cm_dry_stride;
#if !defined(__arm__)
static int cm_mut;                       /* host mutants (env SA2V_CM_MUT): 1 u/v swapped, 2 cull key flipped, 3 vertex count - 1, 4 colour not rotated, 5 normal from the position array, 8 verify scratch allocation fails */
#define CM_MUT(k) (cm_mut == (k))
#else
#define CM_MUT(k) 0
#endif

/* ------------------------------------------------------------------------------------------------ statistics */
static struct {
    uint64_t calls[3], strips, verts, cull_hit, cull_miss, cull_com, gx_direct, gx_guest, gx_nocom, bail_cw, bail_zero, bail_other;
    uint64_t gxs_calls, gxs_direct, gxs_guest;   /* shared GX_End (chao_mesh_gx) */
    uint64_t v_runs, v_bad, v_skip, gv_calls, gv_bad, gv_nogx;
    uint64_t v_skip_big, v_skip_ev, v_skip_alloc;
} st;

#if !defined(__arm__)
static void sa2v_chaomesh_dump_host(void);
#endif
/* ------------------------------------------------------------------------------------------------ direct COM calls (sa2v_chunkdraw.c com_fast, copied conditions) */
extern uint64_t (*sa2v_glue_clock)(void);
void sa2v_glue_fatal(const char *msg);
extern sa2v_rt *g_rtp __attribute__((weak));
static struct cm_dc { uint32_t self, target; sa2v_com_obj *o; struct sa2v_com_fast *f; uint8_t type, slot; } cm_dcs[SA2V_COM_SLOTS];
static sa2v_rt *cm_rt;
static int cm_dc_resolve(u8 *g, uint32_t self, uint32_t vo, unsigned n) {
    sa2v_rt *rt = sa2v_rt_current();
#if !defined(__arm__)
    if (!rt && &g_rtp) rt = g_rtp;
#endif
    sa2v_com *c = rt ? (sa2v_com *)rt->com : NULL;
    if (!c || (vo >> 2) >= SA2V_COM_SLOTS || (vo & 3u)) return 0;
    const uint32_t target = rd32(g + rd32(g + self) + vo), idx = target - SA2V_COM_BASE;
    if (idx >= SA2V_COM_END - SA2V_COM_BASE || (idx & (SA2V_COM_STRIDE - 1u))) return 0;
    struct sa2v_com_fast *f = &c->fast[0][0] + idx / SA2V_COM_STRIDE;
    const unsigned type = idx / SA2V_COM_STRIDE / SA2V_COM_SLOTS, slot = idx / SA2V_COM_STRIDE % SA2V_COM_SLOTS;
    if (!f->fn || f->argoff != 8u || f->argc != n || f->ret64) return 0;
    const uint32_t off = self - c->obj_base, oi = off / SA2V_COM_OBJ_STRIDE;
    if ((off & (SA2V_COM_OBJ_STRIDE - 1u)) || oi >= c->nobjs) return 0;
    sa2v_com_obj *o = &c->objs[oi];
    if (!o->live || o->type != type || rd32(g + self + 4u) != SA2V_COM_TAG) return 0;
    struct cm_dc *e = &cm_dcs[vo >> 2];
    e->self = self; e->target = target; e->o = o; e->f = f; e->type = (uint8_t)type; e->slot = (uint8_t)slot;
    cm_rt = rt;
    return 1;
}
/* 1 when cm_com(vo) would be taken now (no side effect) */
static int cm_com_ready(u8 *g, uint32_t self, uint32_t vo, unsigned n) {
    struct cm_dc *e = &cm_dcs[vo >> 2];
    if (e->self != self && !cm_dc_resolve(g, self, vo, n)) return 0;
    sa2v_rt *rt = cm_rt;
    sa2v_com *c = (sa2v_com *)rt->com;
    sa2v_com_obj *o = e->o;
    if (!o->live || rd32(g + self + 4u) != SA2V_COM_TAG || rd32(g + rd32(g + self) + vo) != e->target) { e->self = 0; return 0; }
    if ((rt->trapped | rt->trace) || sa2v_glue_clock) return 0;
    const int own = rt->hooks.rt_enter != NULL;
    if (own && (!e->f->unlocked || sa2v_com_unlocked_off || c->after[e->type])) return 0;
    return 1;
}
/* the call (cm_com_ready must have said yes in the same call chain); ret = the guest return address the call would have (diagnostics) */
static uint32_t cm_com(u8 *s, u8 *g, uint32_t self, uint32_t vo, const uint32_t *a, uint32_t ret) {
    struct cm_dc *e = &cm_dcs[vo >> 2];
    sa2v_rt *rt = cm_rt;
    sa2v_com *c = (sa2v_com *)rt->com;
    sa2v_com_obj *o = e->o;
    const int own = rt->hooks.rt_enter != NULL;
    uint32_t res;
    sa2v_cur_fn = e->target;
    if (own) {
        res = e->f->fn(rt, o, a);
    } else {
        rt->mem = g; rt->cur_slot = e->target;
        void *saved = rt->state; rt->state = s; rt->cur_caller = ret;
        c->calls++; e->f->n++; c->ret_hi = 0;
        res = e->f->fn(rt, o, a);
        if (c->after[e->type] && !rt->trapped) c->after[e->type](c, o, e->slot, c->mcache[e->type][e->slot], a, res);
        rt->state = saved;
    }
    if (rt->trapped) sa2v_glue_fatal(rt->trap_msg);
    return res;
}

/* ------------------------------------------------------------------------------------------------ guest calls */
#define W_ADDR   0x01A557C0u   /* [w] = the device wrapper object (this of 0x867D60 / 0x869070) */
/* a guest `call va` at guest ESP sp0 (return address slot at sp0 - 4), the wrapper object in ECX when ecx != 0; callee-saved registers keep the state's values */
static void gcall0(u8 *s, u8 *g, uint32_t sp0, uint32_t ret, gfn *f, uint32_t va, uint32_t ecx) {
    wr32(g + sp0 - 4, ret);
    if (ecx) wr32(s + N_ECX, ecx);
    wr32(s + N_ESP, sp0 - 4);
    f(s, va, g);
}

/* ------------------------------------------------------------------------------------------------ direct GX_End (0x41C070 + 0x867D60) */
typedef struct { uint32_t prim3d, count, ptr, stride, vd, decl, w, dev, setdecl; } gx_args;
/* derive the call (no effect); 0 = not a case the direct path handles (the guest chain runs instead) */
static int cm_gx_args(u8 *g, gx_args *a) {
    const uint32_t cnt = rd32(g + 0x1933F04u);
    uint32_t kind = 0;
    for (unsigned i = 0; i < 7; i++) if (rd32(g + 0x174BB60u + 8u * i) == rd32(g + 0x1933EFCu)) { kind = rd32(g + 0x174BB64u + 8u * i); break; }
    uint32_t n = 0;
    if (kind <= 5u) {
        switch (kind) {
        case 0: n = cnt; break;
        case 1: n = (uint32_t)(((int32_t)cnt - ((int32_t)cnt >> 31)) >> 1); break;
        case 2: n = cnt - 1u; break;
        case 3: n = (uint32_t)(int32_t)((int64_t)(int32_t)cnt / 3); break;
        default: n = cnt - 2u; break;
        }
    }
    const uint32_t decl = rd32(g + 0x174F7E8u);
    if (decl < 0x10000u) return 0;
    const uint32_t w = rd32(g + W_ADDR);
    if (w < 0x10000u) return 0;
    if (rd32(g + rd32(g + w) + 0x54u) != 0x867D60u) return 0;   /* the call goes elsewhere: the guest chain */
    const uint32_t dev = rd32(g + w + 0x38u);
    if (dev < 0x10000u) return 0;
    const uint32_t tbl = rd32(g + 0x174C1D4u);
    if (tbl < 0x10000u) return 0;
    a->count = n + (CM_MUT(6) ? 1u : 0u); a->ptr = rd32(g + 0x1933F08u) + rd32(g + 0x1933EF8u); a->stride = rd32(g + decl + 0x24u);
    a->prim3d = rd32(g + tbl + 8u * kind + 4u); a->decl = decl; a->w = w; a->dev = dev;
    a->vd = rd32(g + decl + 0x1Cu);
    a->setdecl = !(g[w + 0x374u] && rd32(g + w + 0x60u) == a->vd);
    if (CM_MUT(7)) a->setdecl = !a->setdecl;
    return 1;
}
static void gx_zero(u8 *g) {
    wr32(g + 0x1933EFCu, 0); wr32(g + 0x1933F00u, 0); wr32(g + 0x1933F04u, 0); wr32(g + 0x1933F08u, 0); wr32(g + 0x1933F10u, 0); wr32(g + 0x1933F14u, 0);
}
/* returns 1 = done (the guest's GX_End has run its effects), 0 = nothing done */
static uint64_t dw_dp, dw_ss; static int dw_have;   /* chao-dwalk timers: the last direct GX_End's DrawPrimitiveUP and SetStreamSource times */
/* Wave 53: batched Chao text renderer (0x536be0 -> 0x558be0 -> 0x558ca0).
 * Wave 54/59: scoped Chao UI quad batcher + cross-frame res_gen snapshots + native 0x77d0b0 (njDrawSprite2D). */
typedef struct { uint16_t idx; float u0, v0, u1, v1; } s536_gl;
#define S536_SNAP_N 8u
typedef struct {
    uint32_t gen, vpk, vd, blend, depth, a7a4;
    int32_t fov;
    uint8_t valid;
} s536_snap_t;
static struct {
    int armed, fired;
    uint32_t ndraw, idx0, rr;
    float step_ratio, exp_xL0, exp_xR0, exp_yT, exp_yB, exp_z;
    s536_snap_t sn[S536_SNAP_N];   /* D3D9 snap slots 14..21 */
    s536_gl g[128];
    uint64_t calls, fast_calls, glyphs, fb;
} s536;
static float s536_vbuf[128u * 6u * 5u];

#define CUI_MAX 64u
#define CUI_SNAP_N 12u
typedef struct {
    uint32_t gen, vpk, vd, param[8], blend, depth, a7a4;
    int32_t fov;
    uint8_t valid;
} cui_snap_t;
static struct {
    int scope, armed, fired, primed;
    uint32_t n, rr;
    uint32_t param[9], color, blend, depth, a7a4;
    uint32_t last_param[9], last_color, last_blend, last_depth, last_a7a4, last_draws, last_vd;
    cui_snap_t sn[CUI_SNAP_N];   /* D3D9 snap slots 0..11 */
    uint32_t q_param[CUI_MAX][9], q_args[CUI_MAX][7];
    float q0_v[20];
    int32_t fov_key;
    float fov_tan;
    uint64_t quads, batches, fast_batches, snap_batches, fb;
    int bad_i; float bad_got, bad_exp;
} cui;
static float cui_vbuf[CUI_MAX * 6u * 5u];

/* Wave 55/57/59: scoped Chao UI untextured stat-bar quad batcher (0x559720, stride 16 {pos3f, argb}) */
#define CUI97_MAX 32u
typedef struct {
    uint32_t gen, vpk, vd, blend, opaque;
    int32_t fov;
    uint8_t valid;
} cui97_snap_t;
static struct {
    int armed, fired;
    uint32_t n, rr, blend, opaque;
    cui97_snap_t sn[2];   /* D3D9 snap slots 12..13 */
    uint32_t q_args[CUI97_MAX][6];
    uint32_t q0_v[16];
    uint64_t quads, batches, fast_batches, fb;
    int bad_i; uint32_t bad_got, bad_exp;
} cui97;
static uint32_t cui97_vbuf[CUI97_MAX * 6u * 4u];

/* Wave 59/60: 48-slot cross-frame snapshot fast path + scoped quad batching for 0x77d0b0 (njDrawSprite2D, stride 24 {pos3f, argb, u, v}). */
#define SP2D_SNAP_N 48u
#define SP2D_MAX   128u
typedef struct {
    uint32_t gen, vpk, vd, tex_obj, tex_gbix, gx_blend, scr_wh, zmode;
    uint8_t attr60, fog, zlock, valid;
} sp2d_snap_t;
static struct {
    int armed, scope, last_slot, hint_slot, bat_slot;
    uint32_t rr, last_gen, last_draws, n, bat_gen, bat_vd, bat_saved_79c, bat_draws;
    uint8_t bat_zlock;
    uint32_t cur_tex_obj, cur_tex_gbix, cur_gx_blend, cur_scr_wh, cur_zmode;
    uint8_t cur_attr60, cur_fog, cur_zlock;
    uint32_t exp_v[24];
    sp2d_snap_t sn[SP2D_SNAP_N];   /* D3D9 snap slots 22..69 */
    uint64_t primed, fast, consec, batched, batches, fb;
} sp2d = { .last_slot = -1, .hint_slot = -1, .bat_slot = -1 };
static uint32_t sp2d_vbuf[SP2D_MAX * 36u];
#if defined(__vita__)
static void sp2d_flush(void *state, void *memory);
#endif

static int cm_gx_end(u8 *s, u8 *g) {
#if defined(__vita__)
    if (__builtin_expect(sp2d.n != 0u, 0)) {
        /* Save live D3D9 state into free scratch slot 70 so a late sp2d_flush never clobbers an in-progress draw's bound texture/shader. */
        extern int sa2v_d3d9_cui_snap_save(int slot, uint32_t *gen_out) __attribute__((weak));
        extern int sa2v_d3d9_cui_snap_restore(int slot, uint32_t gen, uint8_t *g, uint32_t col, int set_col) __attribute__((weak));
        uint32_t sv_gen = 0;
        const int saved = (&sa2v_d3d9_cui_snap_save && &sa2v_d3d9_cui_snap_restore) ? sa2v_d3d9_cui_snap_save(70, &sv_gen) : 0;
        sp2d_flush(s, g);
        if (saved) sa2v_d3d9_cui_snap_restore(70, sv_gen, g, 0u, 0);
    }
#endif
    if (rd32(g + 0x1933F04u) == 0) return 1;   /* 0x41C070: count 0 -> ret, nothing reset */
    gx_args a;
    if (!cm_gx_args(g, &a)) return 0;
    if (__builtin_expect(cui.armed, 0) && !cm_dry && sa2v_chao_mesh != 2 &&
        a.stride == 20u && rd32(g + 0x1933F04u) == 4u && rd32(g + 0x1933EFCu) == 0xA0u &&
        a.ptr >= 0x10000u && cui.n >= 1u) {
        extern int sa2v_d3d9_up_trilist(const uint8_t *vtx, uint32_t ntris, uint32_t stride, uint32_t decl_addr) __attribute__((weak));
        extern uint32_t sa2v_d3d9_nce_draw_count(void) __attribute__((weak));
        if (&sa2v_d3d9_up_trilist && &sa2v_d3d9_nce_draw_count) {
            float v0[20]; memcpy(v0, g + a.ptr, 80);
            int ok = 1, bad_i = -1;
            for (int i = 0; i < 20; i++) {
                const float df = v0[i] - cui.q0_v[i];
                if (df > 2e-3f || df < -2e-3f) { ok = 0; bad_i = i; break; }
            }
            if (!ok && !cui.fb) { cui.bad_i = bad_i; cui.bad_got = v0[bad_i]; cui.bad_exp = cui.q0_v[bad_i]; }
            if (ok && sa2v_d3d9_up_trilist((const uint8_t *)cui_vbuf, cui.n * 2u, 20u, a.vd)) {
                extern int sa2v_d3d9_cui_snap_save(int slot, uint32_t *gen_out) __attribute__((weak));
                extern uint32_t sa2v_d3d9_cui_epoch(void) __attribute__((weak));
                extern uint32_t sa2v_d3d9_cui_vpkey(void) __attribute__((weak));
                if (&sa2v_d3d9_cui_snap_save && &sa2v_d3d9_cui_epoch && &sa2v_d3d9_cui_vpkey) {
                    const uint32_t cur_gen = sa2v_d3d9_cui_epoch(), cur_vpk = sa2v_d3d9_cui_vpkey();
                    int sl = -1;
                    for (int k = 0; k < (int)CUI_SNAP_N; k++) {
                        if (cui.sn[k].valid && cui.sn[k].gen == cur_gen && cui.sn[k].vpk == cur_vpk && cui.sn[k].fov == cui.fov_key &&
                            memcmp(cui.sn[k].param, &cui.param[1], 32) == 0 &&
                            cui.sn[k].blend == cui.blend && cui.sn[k].depth == cui.depth && cui.sn[k].a7a4 == cui.a7a4) { sl = k; break; }
                    }
                    if (sl < 0) {
                        for (int k = 0; k < (int)CUI_SNAP_N; k++) {
                            if (!cui.sn[k].valid || cui.sn[k].gen != cur_gen) { sl = k; break; }
                        }
                        if (sl < 0) sl = (int)(cui.rr++ % CUI_SNAP_N);
                    }
                    uint32_t sv_gen = 0u;
                    if (sa2v_d3d9_cui_snap_save(sl, &sv_gen)) {
                        cui.sn[sl].valid = 1u; cui.sn[sl].gen = sv_gen; cui.sn[sl].vpk = cur_vpk; cui.sn[sl].vd = a.vd; cui.sn[sl].fov = cui.fov_key;
                        memcpy(cui.sn[sl].param, &cui.param[1], 32);
                        cui.sn[sl].blend = cui.blend; cui.sn[sl].depth = cui.depth; cui.sn[sl].a7a4 = cui.a7a4;
                    }
                }
                wr32(g + a.w + 0x60u, a.vd);
                wr32(g + a.w + 0x64u, 0);
                gx_zero(g);
                cui.fired = 1;
                cui.armed = 0;
                cui.primed = 1;
                cui.last_draws = sa2v_d3d9_nce_draw_count();
                cui.last_vd = a.vd;
                cui.last_color = cui.color;
                cui.last_blend = cui.blend;
                cui.last_depth = cui.depth;
                cui.last_a7a4 = cui.a7a4;
                memcpy(cui.last_param, cui.param, sizeof cui.last_param);
                cui.batches++;
                cui.quads += cui.n;
                st.gx_direct++;
                return 1;
            }
        }
        cui.armed = 0;
        cui.primed = 0;
        cui.fb++;
    }
    if (__builtin_expect(cui97.armed, 0) && !cm_dry && sa2v_chao_mesh != 2 &&
        a.stride == 16u && rd32(g + 0x1933F04u) == 4u && rd32(g + 0x1933EFCu) == 0xA0u &&
        a.ptr >= 0x10000u && cui97.n >= 1u) {
        extern int sa2v_d3d9_up_trilist(const uint8_t *vtx, uint32_t ntris, uint32_t stride, uint32_t decl_addr) __attribute__((weak));
        if (&sa2v_d3d9_up_trilist) {
            uint32_t v0[16]; memcpy(v0, g + a.ptr, 64);
            int ok = 1, bad_i = -1;
            for (int i = 0; i < 16; i++) {
                if ((i & 3) == 3) {
                    if (v0[i] != cui97.q0_v[i]) { ok = 0; bad_i = i; break; }
                } else {
                    float a0, b0; memcpy(&a0, &v0[i], 4); memcpy(&b0, &cui97.q0_v[i], 4);
                    const float df = a0 - b0;
                    if (df > 2e-3f || df < -2e-3f) { ok = 0; bad_i = i; break; }
                }
            }
            if (!ok && !cui97.fb) { cui97.bad_i = bad_i; cui97.bad_got = v0[bad_i]; cui97.bad_exp = cui97.q0_v[bad_i]; }
            if (ok && sa2v_d3d9_up_trilist((const uint8_t *)cui97_vbuf, cui97.n * 2u, 16u, a.vd)) {
                extern int sa2v_d3d9_cui_snap_save(int slot, uint32_t *gen_out) __attribute__((weak));
                extern uint32_t sa2v_d3d9_cui_epoch(void) __attribute__((weak));
                extern uint32_t sa2v_d3d9_cui_vpkey(void) __attribute__((weak));
                if (&sa2v_d3d9_cui_snap_save && &sa2v_d3d9_cui_epoch && &sa2v_d3d9_cui_vpkey) {
                    const uint32_t cur_gen = sa2v_d3d9_cui_epoch(), cur_vpk = sa2v_d3d9_cui_vpkey();
                    int sl = -1;
                    for (int k = 0; k < 2; k++) {
                        if (cui97.sn[k].valid && cui97.sn[k].gen == cur_gen && cui97.sn[k].vpk == cur_vpk && cui97.sn[k].fov == cui.fov_key &&
                            cui97.sn[k].blend == cui97.blend && cui97.sn[k].opaque == cui97.opaque) { sl = k; break; }
                    }
                    if (sl < 0) {
                        for (int k = 0; k < 2; k++) if (!cui97.sn[k].valid || cui97.sn[k].gen != cur_gen) { sl = k; break; }
                        if (sl < 0) sl = (int)(cui97.rr++ & 1u);
                    }
                    uint32_t sv_gen = 0u;
                    if (sa2v_d3d9_cui_snap_save(12 + sl, &sv_gen)) {
                        cui97.sn[sl].valid = 1u; cui97.sn[sl].gen = sv_gen; cui97.sn[sl].vpk = cur_vpk; cui97.sn[sl].vd = a.vd; cui97.sn[sl].fov = cui.fov_key;
                        cui97.sn[sl].blend = cui97.blend; cui97.sn[sl].opaque = cui97.opaque;
                    }
                }
                wr32(g + a.w + 0x60u, a.vd);
                wr32(g + a.w + 0x64u, 0);
                gx_zero(g);
                cui97.fired = 1;
                cui97.armed = 0;
                cui97.batches++;
                cui97.quads += cui97.n;
                st.gx_direct++;
                return 1;
            }
        }
        cui97.armed = 0;
        cui97.fb++;
    }
    if (__builtin_expect(s536.armed, 0) && !cm_dry && sa2v_chao_mesh != 2 &&
        a.stride == 20u && rd32(g + 0x1933F04u) == 4u && rd32(g + 0x1933EFCu) == 0xA0u &&
        a.ptr >= 0x10000u && s536.ndraw >= 1u) {
        extern int sa2v_d3d9_up_trilist(const uint8_t *vtx, uint32_t ntris, uint32_t stride, uint32_t decl_addr) __attribute__((weak));
        if (&sa2v_d3d9_up_trilist) {
            float v0[20]; memcpy(v0, g + a.ptr, 80);
            /* Live UV self-check against SA2's own glyph-0 quad (V0=TL, V1=TR, V2=BR, V3=BL) */
            if (fabsf(v0[3] - s536.g[0].u0) < 1e-3f && fabsf(v0[4] - s536.g[0].v0) < 1e-3f &&
                fabsf(v0[8] - s536.g[0].u1) < 1e-3f && fabsf(v0[14] - s536.g[0].v1) < 1e-3f) {
                const float xL0 = v0[0], yT = v0[1], z = v0[2], xR0 = v0[5], yB = v0[11];
                const float step_x = (xR0 - xL0) * s536.step_ratio;
                float *o = s536_vbuf;
                for (uint32_t k = 0; k < s536.ndraw; k++) {
                    const float dx = (float)(s536.g[k].idx - s536.idx0) * step_x;
                    const float xL = xL0 + dx, xR = xR0 + dx;
                    const float u0 = s536.g[k].u0, vT = s536.g[k].v0, u1 = s536.g[k].u1, vB = s536.g[k].v1;
                    o[ 0] = xL; o[ 1] = yT; o[ 2] = z; o[ 3] = u0; o[ 4] = vT;
                    o[ 5] = xR; o[ 6] = yT; o[ 7] = z; o[ 8] = u1; o[ 9] = vT;
                    o[10] = xR; o[11] = yB; o[12] = z; o[13] = u1; o[14] = vB;
                    o[15] = xL; o[16] = yT; o[17] = z; o[18] = u0; o[19] = vT;
                    o[20] = xR; o[21] = yB; o[22] = z; o[23] = u1; o[24] = vB;
                    o[25] = xL; o[26] = yB; o[27] = z; o[28] = u0; o[29] = vB;
                    o += 30;
                }
                if (sa2v_d3d9_up_trilist((const uint8_t *)s536_vbuf, s536.ndraw * 2u, 20u, a.vd)) {
                    extern int sa2v_d3d9_cui_snap_save(int slot, uint32_t *gen_out) __attribute__((weak));
                    extern uint32_t sa2v_d3d9_cui_epoch(void) __attribute__((weak));
                    extern uint32_t sa2v_d3d9_cui_vpkey(void) __attribute__((weak));
                    if (&sa2v_d3d9_cui_snap_save && &sa2v_d3d9_cui_epoch && &sa2v_d3d9_cui_vpkey &&
                        fabsf(xL0 - s536.exp_xL0) < 2e-3f && fabsf(xR0 - s536.exp_xR0) < 2e-3f &&
                        fabsf(yT - s536.exp_yT) < 2e-3f && fabsf(yB - s536.exp_yB) < 2e-3f &&
                        fabsf(z - s536.exp_z) < 2e-3f) {
                        const uint32_t cur_gen = sa2v_d3d9_cui_epoch(), cur_vpk = sa2v_d3d9_cui_vpkey();
                        const uint32_t sb = rd32(g + 0x01AED260u), sd = rd32(g + 0x01A5579Cu), sa = rd32(g + 0x01A557A4u);
                        int sl = -1;
                        for (int k = 0; k < (int)S536_SNAP_N; k++) {
                            if (s536.sn[k].valid && s536.sn[k].gen == cur_gen && s536.sn[k].vpk == cur_vpk && s536.sn[k].blend == sb &&
                                s536.sn[k].depth == sd && s536.sn[k].a7a4 == sa && s536.sn[k].fov == cui.fov_key) { sl = k; break; }
                        }
                        if (sl < 0) {
                            for (int k = 0; k < (int)S536_SNAP_N; k++) if (!s536.sn[k].valid || s536.sn[k].gen != cur_gen) { sl = k; break; }
                            if (sl < 0) sl = (int)(s536.rr++ & (S536_SNAP_N - 1u));
                        }
                        uint32_t sv_gen = 0u;
                        if (sa2v_d3d9_cui_snap_save(14 + sl, &sv_gen)) {
                            s536.sn[sl].valid = 1u; s536.sn[sl].gen = sv_gen; s536.sn[sl].vpk = cur_vpk; s536.sn[sl].vd = a.vd;
                            s536.sn[sl].blend = sb; s536.sn[sl].depth = sd; s536.sn[sl].a7a4 = sa; s536.sn[sl].fov = cui.fov_key;
                        }
                    }
                    wr32(g + a.w + 0x60u, a.vd);
                    wr32(g + a.w + 0x64u, 0);
                    gx_zero(g);
                    s536.fired = 1;
                    s536.armed = 0;
                    s536.calls++;
                    s536.glyphs += s536.ndraw;
                    st.gx_direct++;
                    return 1;
                }
            }
        }
        s536.armed = 0;
        s536.fb++;
    }
    if (__builtin_expect(sp2d.armed, 0) && !cm_dry && sa2v_chao_mesh != 2 &&
        a.stride == 24u && rd32(g + 0x1933F04u) == 4u && rd32(g + 0x1933EFCu) == 0x98u &&
        a.ptr >= 0x10000u) {
        extern int sa2v_d3d9_cui_snap_save(int slot, uint32_t *gen_out) __attribute__((weak));
        extern uint32_t sa2v_d3d9_cui_epoch(void) __attribute__((weak));
        extern uint32_t sa2v_d3d9_cui_vpkey(void) __attribute__((weak));
        uint32_t v0[24]; memcpy(v0, g + a.ptr, 96);
        int ok = 1;
        for (int i = 0; i < 24; i++) {
            if ((i % 6) == 3) {
                if (v0[i] != sp2d.exp_v[i]) { ok = 0; break; }
            } else {
                float a0, b0; memcpy(&a0, &v0[i], 4); memcpy(&b0, &sp2d.exp_v[i], 4);
                const float df = a0 - b0;
                if (df > 2e-3f || df < -2e-3f) { ok = 0; break; }
            }
        }
        if (ok && &sa2v_d3d9_cui_snap_save && &sa2v_d3d9_cui_epoch && &sa2v_d3d9_cui_vpkey) {
            const uint32_t cur_gen = sa2v_d3d9_cui_epoch(), cur_vpk = sa2v_d3d9_cui_vpkey();
            int sl = -1;
            for (int k = 0; k < (int)SP2D_SNAP_N; k++) {
                if (sp2d.sn[k].valid && sp2d.sn[k].gen == cur_gen && sp2d.sn[k].vpk == cur_vpk &&
                    sp2d.sn[k].tex_obj == sp2d.cur_tex_obj && sp2d.sn[k].tex_gbix == sp2d.cur_tex_gbix &&
                    sp2d.sn[k].gx_blend == sp2d.cur_gx_blend && sp2d.sn[k].attr60 == sp2d.cur_attr60 &&
                    sp2d.sn[k].fog == sp2d.cur_fog && sp2d.sn[k].zlock == sp2d.cur_zlock &&
                    sp2d.sn[k].zmode == sp2d.cur_zmode && sp2d.sn[k].scr_wh == sp2d.cur_scr_wh) { sl = k; break; }
            }
            if (sl < 0) {
                for (int k = 0; k < (int)SP2D_SNAP_N; k++) if (!sp2d.sn[k].valid || sp2d.sn[k].gen != cur_gen) { sl = k; break; }
                if (sl < 0) sl = (int)(sp2d.rr++ % SP2D_SNAP_N);
            }
            uint32_t sv_gen = 0u;
            if (sa2v_d3d9_cui_snap_save(22 + sl, &sv_gen)) {
                sp2d.sn[sl].valid = 1u; sp2d.sn[sl].gen = sv_gen; sp2d.sn[sl].vpk = cur_vpk; sp2d.sn[sl].vd = a.vd;
                sp2d.sn[sl].tex_obj = sp2d.cur_tex_obj; sp2d.sn[sl].tex_gbix = sp2d.cur_tex_gbix;
                sp2d.sn[sl].gx_blend = sp2d.cur_gx_blend; sp2d.sn[sl].attr60 = sp2d.cur_attr60;
                sp2d.sn[sl].fog = sp2d.cur_fog; sp2d.sn[sl].zlock = sp2d.cur_zlock;
                sp2d.sn[sl].zmode = sp2d.cur_zmode; sp2d.sn[sl].scr_wh = sp2d.cur_scr_wh;
                sp2d.primed++;
            }
        } else if (!ok) {
            sp2d.fb++;
        }
        sp2d.armed = 0;
    }
    /* neon14: direct 3D GX_End draw via sa2v_d3d9_gx_draw_up (bypasses 3x cm_com + m_DrawPrimitiveUP for ~414k calls/run in Neutral Garden!).
     * Chao Race name glyphs (5 stride-20 TRIANGLEFAN quads/frame in area 4) fall through to m_DrawPrimitiveUP so sa2v_hud_chao_race_block aligns them above stamina. */
    extern int sa2v_d3d9_gx_draw_up(uint32_t decl_addr, int set_decl, uint32_t prim3d, uint32_t prim_count, uint32_t guest_ptr, uint32_t stride) __attribute__((weak));
    const int race_name_quad = (a.stride == 20u && a.prim3d == 6u && a.count == 2u &&
                                rd16s(g + 0x01934B70u) == 90 && rd32(g + 0x0134046Cu) == 4u);
    if (&sa2v_d3d9_gx_draw_up && !cm_dry && sa2v_chao_mesh != 2 && !race_name_quad &&
        sa2v_d3d9_gx_draw_up(a.vd, (int)a.setdecl, a.prim3d, a.count, a.ptr, a.stride)) {
        wr32(g + a.w + 0x60u, a.vd);
        wr32(g + a.w + 0x64u, 0);
        gx_zero(g);
        st.gx_direct++;
        return 1;
    }
    if ((a.setdecl && !cm_com_ready(g, a.dev, 0x15Cu, 1)) || !cm_com_ready(g, a.dev, 0x14Cu, 4) || !cm_com_ready(g, a.dev, 0x190u, 4)) { st.gx_nocom++; return 0; }
    uint32_t args[4];
    if (a.setdecl) { args[0] = a.vd; cm_com(s, g, a.dev, 0x15Cu, args, 0x867D8Cu); }
    wr32(g + a.w + 0x60u, a.vd);
    args[0] = a.prim3d; args[1] = a.count; args[2] = a.ptr; args[3] = a.stride;
    const uint64_t dw_a = SPR_NOW();
    cm_com(s, g, a.dev, 0x14Cu, args, 0x867DD4u);
    const uint64_t dw_b = SPR_NOW();
    args[0] = 0; args[1] = 0; args[2] = 0; args[3] = 0;
    cm_com(s, g, a.dev, 0x190u, args, 0x867DEAu);
    { const uint64_t dw_c = SPR_NOW(); dw_dp = dw_b - dw_a; dw_ss = dw_c - dw_b; dw_have = 1; }
    wr32(g + a.w + 0x64u, 0);
    gx_zero(g);
    st.gx_direct++;
    return 1;
}

/* the shared entry: sa2v_drawwrap.c's sa2v_dw_41c070 calls this first when chao_mesh_gx is set (a guest call of 0x41C070 at ESP: [ESP] = return) */
int sa2v_chaomesh_gx_entry(void *state, void *memory) {
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    st.gxs_calls++;
    if (!cm_gx_end(s, g)) { st.gxs_guest++; return 0; }
    st.gxs_direct++;
    wr32(s + N_EAX, 0);                                    /* the guest leaves EAX = 0 (xor eax, eax before the stores) */
    wr32(s + N_ESP, rd32(s + N_ESP) + 4u);                 /* ret */
    return 1;
}

/* ------------------------------------------------------------------------------------------------ the SetState wrapper (0x869070, state 2) */
/* the effect of the guest's `call [w.vtbl+5Ch](2, value)` (0x869070, state 2); sp0 = guest ESP of the frame area (below the live stack) */
static void cm_ev_cull(uint32_t state, uint32_t value, uint32_t w);
static uint64_t dw_cull; static int dw_cullhave;
static void cm_cull(u8 *s, u8 *g, uint32_t sp0, uint32_t value) {
    const uint32_t w = rd32(g + W_ADDR);
    if (cm_dry) { cm_ev_cull(2u, value, w); return; }
    const int cache_on = g[w + 0x374u] != 0, force = cache_on && g[w + 0x35Cu + 2u] != 0;
    if (cache_on && !force && rd32(g + w + 0x300u + 8u) == value) { st.cull_hit++; return; }   /* the wrapper's early exit: no effect */
    st.cull_miss++;
    /* the wrapper's case 2 (0x869134): esi = [[0x174C1E4] + 8*2 + 4]; eax = [[0x174C1EC] + 8*value + 4]; SetRenderState(dev, esi, eax) */
    const uint32_t t1 = rd32(g + 0x174C1E4u), t2 = rd32(g + 0x174C1ECu), dev = rd32(g + w + 0x38u);
    if (t1 >= 0x10000u && t2 >= 0x10000u && dev >= 0x10000u && cm_com_ready(g, dev, 0xE4u, 2)) {
        if (cache_on) { wr32(g + w + 0x300u + 8u, value); g[w + 0x35Cu + 2u] = 0; }
        uint32_t a[2]; a[0] = rd32(g + t1 + 8u * 2u + 4u); a[1] = rd32(g + t2 + 8u * value + 4u);
        const uint64_t dw_t = SPR_NOW();
        extern sa2v_d3d9 *sa2v_d3d9_nce_dev __attribute__((weak));
        sa2v_d3d9 *d_ = &sa2v_d3d9_nce_dev ? sa2v_d3d9_nce_dev : NULL;
        if (d_ && cm_rt && cm_rt->hooks.rt_enter != NULL) {
            if (a[0] < SA2V_GFX_RS && d_->st.rs[a[0]] == a[1]) {
                /* already set in front end */
            } else {
                sa2v_d3d9_fe_set_rs(d_, a[0], a[1]);
            }
        } else {
            cm_com(s, g, dev, 0xE4u, a, 0x86914Eu);
        }
        dw_cull = SPR_NOW() - dw_t; dw_cullhave = 1;
        st.cull_com++;
        return;
    }
    wr32(g + sp0, 2u); wr32(g + sp0 + 4u, value);   /* the guest wrapper does the whole miss itself */
    gcall0(s, g, sp0, 0x5A57D9u, sub_869070, 0x869070u, w);
}


/* ------------------------------------------------------------------------------------------------ the device wrapper's redundant calls (chao_mesh_wr)
 * 71 % of the D3D9 setters of a Neutral frame are redundant (evidence/chaodtime-1105-2201 STOP line: 5,956,106 setters, 4,253,878 redundant). The
 * wrapper methods the guest calls for them cost a guest call (lifted code) + a COM dispatch hop + the front end's compare on the Vita:
 *   0x866DE0 / 0x866E30 / 0x866E80 (Set{Vertex,Pixel}ShaderConstantF of 4 / 1 / n registers, kind 0 / 1): when every uploaded register already holds
 *   the front end's value (and no dl_obj upload is pending for it) the COM method would change nothing: the call is not issued (EAX = 0 = D3D_OK
 *   as the method's answer for a valid range; the arguments are popped). Same rule as sa2v_chunkdraw.c cdw_const_same (CDW_CSKIP) for its own calls.
 *   0x869070 (SetState, cached): the wrapper's own early exit (cache enabled [w+374h], no force flag [w+35Ch+state], [w+300h+4*state] == value) is
 *   taken in C: `ret 8`, no effect.
 * chao_mesh_wr = 1: on; 2: verify (the real call always runs; for every call the native would have skipped, the front end's constants / the
 * wrapper's cache fields and the setter count must be unchanged by it: CHAOMESH WR mismatches). Everything else runs the translated body (tsx_X). */
int sa2v_chao_mesh_wr;
gfn tsx_866e30, tsx_866e80, tsx_869070;
gfn d3w_866e30, d3w_866e80, d3w_869070;   /* sa2v_d3dw.c (run.cfg ne_d3dw=): the translated body (key 0) or the exact x86c native (1) / verify (2); what runs where this file would run tsx_X */
void sa2v_d3dw_dump(void (*out)(const char *));
extern int sa2v_ne_d3dw;   /* sa2v_d3dw.c: 0 translated, 1 natives, 2 verify (+ 4: the natives instead of the chao_mesh_wr skip / direct shortcuts) */
static struct { uint64_t calls[4], skipped[4], direct[3], v_ok, v_bad; } wr;
#if !defined(__arm__)
static void cm_dump_tick(void);
#else
#define cm_dump_tick() ((void)0)
#endif
static sa2v_rt *cm_rt_of(void) {
    sa2v_rt *rt = sa2v_rt_current();
#if !defined(__arm__)
    if (!rt && &g_rtp) rt = g_rtp;
#endif
    return rt;
}
/* uploading n registers from guest address `data` leaves the front end's constants as they are */
static int cm_const_same(const u8 *g, uint32_t kind, uint32_t reg, uint32_t data, uint32_t n) {
    sa2v_rt *rt = cm_rt_of();
    if (!rt || rt->trace || rt->trapped || !rt->com) return 0;
    sa2v_d3d9 *d = sa2v_d3d9_of(rt);
    const uint32_t lim = kind ? SA2V_GFX_PS_F : SA2V_GFX_VS_F;
    if (!d || !n || reg >= lim || n > lim - reg) return 0;
    if (data < rt->lo || data >= rt->hi || 16u * n > rt->hi - data) return 0;
    SA2V_DLO_FLUSH_OV((int)kind, reg, n, __LINE__);
    const float (*regs)[4] = kind ? d->st.psf : d->st.vsf;
    const u8 *pa = g + data, *pb = (const u8 *)regs[reg];
    for (uint32_t i = 0; i < n; i++) {
        uint64_t a0, a1, b0, b1;
        memcpy(&a0, pa + 16u * i, 8); memcpy(&a1, pa + 16u * i + 8u, 8); memcpy(&b0, pb + 16u * i, 8); memcpy(&b1, pb + 16u * i + 8u, 8);
        if ((a0 ^ b0) | (a1 ^ b1)) return 0;
    }
    return 1;
}
/* one entry: k = 0 866DE0, 1 866E30, 2 866E80, 3 869070; returns 1 = answered (ESP / EAX set), 0 = run the translated body */
static int cm_wr_try(int k, u8 *s, u8 *g, int *same_out) {
    const uint32_t E = rd32(s + N_ESP);
    *same_out = 0;
    if (k == 3) {
        const uint32_t w = rd32(s + N_ECX), state = rd32(g + E + 4u), value = rd32(g + E + 8u);
        if (state >= 0x20u || w < 0x10000u) return 0;
        if (!(g[w + 0x374u] && !g[w + 0x35Cu + state] && rd32(g + w + 0x300u + 4u * state) == value)) return 0;
        *same_out = 1; return 1;
    }
    const uint32_t kind = rd32(g + E + 4u), reg = rd32(g + E + 8u), data = rd32(g + E + 12u);
    uint32_t n = k == 0 ? 4u : 1u;
    if (k == 2) { const int32_t nf = (int32_t)rd32(g + E + 16u); if (nf < 1 || nf > 1024) return 0; n = (uint32_t)(nf / 4 + (nf % 4 != 0)); }
    if (kind > 1u || !cm_const_same(g, kind, reg, data, n)) return 0;
    *same_out = 1; return 1;
}
static void cm_wr_pop(int k, u8 *s) {
    const uint32_t E = rd32(s + N_ESP), pop = k == 3 ? 8u : k == 2 ? 0x10u : 0xCu;
    if (k != 3) wr32(s + N_EAX, 0);   /* the COM method's answer for a valid range */
    wr32(s + N_ESP, E + 4u + pop);
}
/* neon27d: the direct path stands in for the COM method only once the inner device's +178h / +1B4h are known to resolve to the front end's
 * Set{Vertex,Pixel}ShaderConstantF (dl_obj's dlo_ready rule, incl. own-core unlocked eligibility). The COM fast table fills lazily on the first
 * slow-path call, so until then the stock route runs (and fills it); dl_obj's precondition then holds as before (neon27b: RF(17) on every call). */
int sa2v_d3d9_is_consts_fn(sa2v_com_fn fn, int ps);
int sa2v_cm_fe_primed(const u8 *g, const sa2v_d3d9 *d) {
    static uint32_t k_inner, k_ivt, k_t0, k_t1; static int k_ok;
    const sa2v_rt *rt = d->rt; sa2v_com *c = d->com;
    if (!rt || !c) return 0;
    const uint32_t inner = d->post_dev;
    if (inner < rt->lo || inner + 8u > rt->hi || rd32(g + inner + 4u) != SA2V_COM_TAG) return 0;
    const uint32_t ivt = rd32(g + inner);
    if (ivt < rt->lo || ivt + 0x1B8u > rt->hi) return 0;
    const uint32_t t0 = rd32(g + ivt + 0x178u), t1 = rd32(g + ivt + 0x1B4u);
    if (k_ok && k_inner == inner && k_ivt == ivt && k_t0 == t0 && k_t1 == t1) return 1;
    k_ok = 0;
    const uint32_t i0 = t0 - SA2V_COM_BASE, i1 = t1 - SA2V_COM_BASE;
    if (i0 >= SA2V_COM_END - SA2V_COM_BASE || i1 >= SA2V_COM_END - SA2V_COM_BASE || ((i0 | i1) & (SA2V_COM_STRIDE - 1u))) return 0;
    const struct sa2v_com_fast *f0 = &c->fast[0][0] + i0 / SA2V_COM_STRIDE, *f1 = &c->fast[0][0] + i1 / SA2V_COM_STRIDE;
    if (!sa2v_d3d9_is_consts_fn(f0->fn, 0) || !sa2v_d3d9_is_consts_fn(f1->fn, 1)) return 0;
    if (rt->hooks.rt_enter && (!f0->unlocked || !f1->unlocked)) return 0;
    k_inner = inner; k_ivt = ivt; k_t0 = t0; k_t1 = t1; k_ok = 1;
    return 1;
}
/* neon27: direct-to-frontend 0x866DE0 / 0x866E30 / 0x866E80, no TLS lookup, no COM dispatch.
 * neon27f (Vita profile neon27e-ng-prof: the all-calls direct route cost 2.12 ms/f on core 0 vs 1.17 ms/f for the old skip + COM route):
 * an upload that changes nothing (~73 % of them in the Neutral garden) is answered by the old verified skip rule (cm_const_same: dl_obj
 * overlap flush, then the register compare; no front-end call); only an upload that changes a register goes to the front end directly. */
static int cm_wr_direct(int k, u8 *s, u8 *g) {
    sa2v_d3d9 *const d = sa2v_d3d9_nce_dev;
    if (!d || !d->post_dev || sa2v_glue_clock || sa2v_com_unlocked_off) return 0;
    const sa2v_rt *const rt = d->rt;
    if (!rt || (rt->trapped | rt->trace) || !rt->com || d->be.on_call) return 0;
    const uint32_t E = rd32(s + N_ESP);
    const uint32_t kind = rd32(g + E + 4u), reg = rd32(g + E + 8u), data = rd32(g + E + 12u);
    if (kind > 1u) return 0;
    uint32_t n = k == 0 ? 4u : 1u;
    if (k == 2) {
        const int32_t nf = (int32_t)rd32(g + E + 16u);
        if (nf < 1 || nf > 1024) return 0;
        n = (uint32_t)(nf / 4 + (nf % 4 != 0));
    }
    const uint32_t lim = kind ? SA2V_GFX_PS_F : SA2V_GFX_VS_F;
    if (!n || reg >= lim || n > lim - reg) return 0;
    if (data < rt->lo || data >= rt->hi || 16u * n > rt->hi - data) return 0;
    /* the skip: exactly cm_const_same's rule with the device known (no sa2v_rt_current) */
    SA2V_DLO_FLUSH_OV((int)kind, reg, n, __LINE__);
    {
        const u8 *pa = g + data, *pb = (const u8 *)(kind ? d->st.psf : d->st.vsf)[reg];
        uint64_t diff = 0;
        for (uint32_t i = 0; i < n; i++) {
            uint64_t a0, a1, b0, b1;
            memcpy(&a0, pa + 16u * i, 8); memcpy(&a1, pa + 16u * i + 8u, 8); memcpy(&b0, pb + 16u * i, 8); memcpy(&b1, pb + 16u * i + 8u, 8);
            diff |= (a0 ^ b0) | (a1 ^ b1);
            if (diff) break;
        }
        if (!diff) { wr.skipped[k]++; cm_wr_pop(k, s); return 1; }
    }
    /* a changing upload: straight to the front end when the COM constant methods are resolved there (else the stock route) */
    if (kind && (reg >= 224u || n > 224u - reg)) return 0;   /* the front end's ps_3_0 limit: its failure path stays the stock route's */
    const uint32_t w = rd32(s + N_ECX);
    if (w < rt->lo || w + 0x3Cu > rt->hi || rd32(g + w + 0x38u) != d->post_dev) return 0;
    if (!sa2v_cm_fe_primed(g, d)) return 0;
    if (sa2v_d3d9_fe_set_consts_host(d, (int)kind, reg, g + data, n) != 0) return 0;
    wr.direct[k]++;
    cm_wr_pop(k, s);
    return 1;
}
/* verify: snapshot what the call could change */
typedef struct { uint8_t c[0x180]; uint32_t sets, draws; float v[16][4]; float p[16][4]; } wr_snap;
static void cm_wr_snap(int k, u8 *s, u8 *g, wr_snap *o) {
    sa2v_rt *rt = cm_rt_of(); sa2v_d3d9 *d = rt && rt->com ? sa2v_d3d9_of(rt) : NULL;
    memset(o, 0, sizeof *o);
    if (k == 3) { const uint32_t w = rd32(s + N_ECX); if (w >= 0x10000u) memcpy(o->c, g + w + 0x300u, sizeof o->c); }
    if (d) { o->draws = d->stats.draws; memcpy(o->v, d->st.vsf, sizeof o->v); memcpy(o->p, d->st.psf, sizeof o->p); }
}
#ifdef SA2V_NO_D3DW   /* Vita default (CMake SA2V_D3DW=OFF, 12-10 BUILD_REGRESSION): the pre-p1-d3dw wrappers (PGO profile matches) */
#define d3w_866e30 tsx_866e30
#define d3w_866e80 tsx_866e80
#define d3w_869070 tsx_869070
#define WR_D3DW_SKIP 0
#define sa2v_d3dw_dump(o) ((void)(o))
#else
#define WR_D3DW_SKIP (sa2v_ne_d3dw & 6)
#endif
static int cm_wr_direct_rs(u8 *s, u8 *g) {
    const uint32_t E = rd32(s + N_ESP), w = rd32(s + N_ECX);
    const uint32_t state = rd32(g + E + 4u), value = rd32(g + E + 8u);
    if (state >= 0x20u || w < 0x10000u) return 0;
    const int cache_on = g[w + 0x374u] != 0;
    if (cache_on && !g[w + 0x35Cu + state] && rd32(g + w + 0x300u + 4u * state) == value) {
        wr.skipped[3]++; cm_wr_pop(3, s); return 1;
    }
    if (state > 0x16u) return 0;
    sa2v_d3d9 *const d = sa2v_d3d9_nce_dev;
    if (!d || !d->post_dev || sa2v_glue_clock || sa2v_com_unlocked_off) return 0;
    const sa2v_rt *const rt = d->rt;
    if (!rt || (rt->trapped | rt->trace) || !rt->com || d->be.on_call) return 0;
    if (w < rt->lo || w + 0x380u > rt->hi) return 0;
    const uint32_t dev = rd32(g + w + 0x38u);
    if (dev != d->post_dev || !cm_com_ready(g, dev, 0xE4u, 2)) return 0;
    const uint32_t t_rs = rd32(g + 0x174C1E4u);
    if (t_rs < rt->lo || t_rs + 8u * state + 8u > rt->hi) return 0;
    const uint32_t rs = rd32(g + t_rs + 8u * state + 4u);
    if (rs >= SA2V_GFX_RS) return 0;
    const uint8_t kind = g[0x00869274u + state];
    uint32_t val = 0u, tbl_ptr = 0u;
    switch (kind) {
    case 0: tbl_ptr = 0x174C1B8u; break;
    case 1: tbl_ptr = 0x174C1E8u; break;
    case 2: tbl_ptr = 0x174C1ECu; break;
    case 3: val = value != 0u ? 1u : 0u; break;
    case 4: tbl_ptr = 0x174C1F0u; break;
    case 5: tbl_ptr = 0x174C1D0u; break;
    case 6: val = value; break;
    case 7: tbl_ptr = 0x174C204u; break;
    case 8: val = value & 0xFu; break;
    case 9: { const float fv = (float)value; memcpy(&val, &fv, 4); break; }
    default: return 0;
    }
    if (tbl_ptr) {
        const uint32_t tbl = rd32(g + tbl_ptr);
        if (tbl < rt->lo || value > 0x1000u || tbl + 8u * value + 8u > rt->hi) return 0;
        val = rd32(g + tbl + 8u * value + 4u);
    }
    if (cache_on) {
        wr32(g + w + 0x300u + 4u * state, value);
        g[w + 0x35Cu + state] = 0u;
    }
    sa2v_d3d9_fe_set_rs(d, rs, val);
    wr32(s + N_EAX, 0u);
    wr32(s + N_ESP, E + 12u);
    return 1;
}
#define WR_ENTRY(x, k) \
    void *sub_##x(void *state, uint32_t pc, void *memory) { \
        if (!sa2v_chao_mesh_wr || pc != 0x##x##u || WR_D3DW_SKIP) return d3w_##x(state, pc, memory);   /* ne_d3dw=2 / 4: no chao_mesh_wr shortcut, every call reaches the natives */ \
        u8 *s = (u8 *)state, *g = (u8 *)memory; int same; \
        wr.calls[k]++; if (!(wr.calls[k] & 0x7FFFFu)) cm_dump_tick(); \
        if ((k) < 3 && sa2v_chao_mesh_wr == 1 && cm_wr_direct((k), s, g)) return memory; \
        if ((k) == 3 && sa2v_chao_mesh_wr == 1 && cm_wr_direct_rs(s, g)) return memory; \
        if (!cm_wr_try(k, s, g, &same)) return d3w_##x(state, pc, memory); \
        if (sa2v_chao_mesh_wr == 2) { \
            static wr_snap a, b; cm_wr_snap(k, s, g, &a); void *r_ = d3w_##x(state, pc, memory); cm_wr_snap(k, s, g, &b); \
            if (memcmp(&a, &b, sizeof a)) { wr.v_bad++; if (wr.v_bad <= 8) NATLOG("CHAOMESH WR MISMATCH k %d draws %u/%u", k, a.draws, b.draws); } else wr.v_ok++; \
            return r_; } \
        wr.skipped[k]++; cm_wr_pop(k, s); return memory; \
    }
WR_ENTRY(866e30, 1)
WR_ENTRY(866e80, 2)
WR_ENTRY(869070, 3)
/* hooked from the head of sa2v_native_logic.c's sub_866de0 (the x86c native): 1 = answered */
int sa2v_chaomesh_wr_866de0(void *state, void *memory) {
    if (!sa2v_chao_mesh_wr) return 0;
    u8 *s = (u8 *)state, *g = (u8 *)memory; int same;
    wr.calls[0]++;
    if (sa2v_chao_mesh_wr == 1 && cm_wr_direct(0, s, g)) return 1;
    if (!cm_wr_try(0, s, g, &same)) return 0;
    if (sa2v_chao_mesh_wr == 2) return 0;   /* verify: the native runs for real; the check of the other three is the same rule */
    wr.skipped[0]++; cm_wr_pop(0, s); return 1;
}

/* ------------------------------------------------------------------------------------------------ the drawers */
typedef struct {
    uint32_t va;
    uint8_t nrm, col, uv, listw;   /* vertex pieces after the position; list words per vertex */
    uint8_t args_b;                /* 0: EAX = list, [esp+4] = count, [esp+8] = flag; 1: [esp+4] list, [esp+8] count, [esp+0xC] flag, 2-pass logic of 0x5A57C0 */
    uint32_t w5d0, w5d4, w5d8, w5e0;
    uint32_t stride;
} cm_var;
static const cm_var V_5A57C0 = { 0x5A57C0u, 1, 0, 1, 3, 1, 3, 3, 0, 1, 32 };
static const cm_var V_5A5DE0 = { 0x5A5DE0u, 1, 0, 0, 3, 0, 3, 3, 0, 0, 24 };
static const cm_var V_5A5530 = { 0x5A5530u, 0, 1, 1, 3, 0, 3, 0, 3, 1, 24 };

static inline __attribute__((always_inline)) void cm_copy3(u8 *dst, const u8 *src) {
    wr32(dst, quiet(rd32(src)));
    wr32(dst + 4, quiet(rd32(src + 4)));
    wr32(dst + 8, quiet(rd32(src + 8)));
}
#if defined(__ARM_NEON)
#include <arm_neon.h>
static inline __attribute__((always_inline)) uint32x4_t cm_quiet4(uint32x4_t v, uint32x4_t vff, uint32x4_t vqbit) {
    const uint32x4_t nan = vcgtq_u32(vshlq_n_u32(v, 1), vff);
    return vorrq_u32(v, vandq_u32(nan, vqbit));
}
static inline __attribute__((always_inline)) uint32x2_t cm_quiet2(uint32x2_t v, uint32x2_t vff, uint32x2_t vqbit) {
    const uint32x2_t nan = vcgt_u32(vshl_n_u32(v, 1), vff);
    return vorr_u32(v, vand_u32(nan, vqbit));
}
#endif
/* one strip's vertices; returns the bytes written (neon13: NEON 2-vertex batching for 5A57C0/5A5DE0/5A5530, interleaved & arbitrary stride, exact kf) */
static uint32_t cm_verts(const cm_var *v, u8 *g, const u8 *lp, uint32_t n, u8 *dst, uint32_t F18, uint32_t F1C, uint32_t F24, uint32_t F28, uint32_t F30, uint32_t F34, double k) {
    u8 *d0 = dst;
    const float kf = (float)k;
    const int kf_ok = ((double)kf == k) && (kf == 0.0f || (kf >= 1e-30f && kf <= 1e30f) || (kf <= -1e-30f && kf >= -1e30f));
    if (v->nrm && !v->col && v->uv && v->listw == 3u && !CM_MUT(1) && !CM_MUT(5) && kf_ok) {
        const u8 *pb = g + F18, *nb = g + F24;
        uint32_t i = 0;
        if (F24 == F18 + 12u && F1C == F28) {
#if defined(__ARM_NEON)
            const uint32x4_t vff4 = vdupq_n_u32(0xFF000000u), vq4 = vdupq_n_u32(0x00400000u);
            const uint32x2_t vff2 = vdup_n_u32(0xFF000000u), vq2 = vdup_n_u32(0x00400000u);
            const float32x4_t vkf = vdupq_n_f32(kf);
            for (; i + 2u <= n; i += 2u, lp += 12, dst += 64) {
                if (i + 4u <= n) {
                    __builtin_prefetch(pb + rd16z(lp + 12) * F1C, 0, 1);
                    __builtin_prefetch(pb + rd16z(lp + 18) * F1C, 0, 1);
                }
                const u8 *p0 = pb + rd16z(lp) * F1C, *p1 = pb + rd16z(lp + 6) * F1C;
                uint32x4_t qa = cm_quiet4(vld1q_u32((const uint32_t *)p0), vff4, vq4);
                uint32x2_t qa2 = cm_quiet2(vld1_u32((const uint32_t *)(p0 + 16)), vff2, vq2);
                uint32x4_t qb = cm_quiet4(vld1q_u32((const uint32_t *)p1), vff4, vq4);
                uint32x2_t qb2 = cm_quiet2(vld1_u32((const uint32_t *)(p1 + 16)), vff2, vq2);
                uint32x2_t uvraw = vset_lane_u32(rd32(lp + 8), vdup_n_u32(rd32(lp + 2)), 1);
                uint32x4_t uvu = vreinterpretq_u32_f32(vmulq_f32(vcvtq_f32_s32(vmovl_s16(vreinterpret_s16_u32(uvraw))), vkf));
                vst1q_u32((uint32_t *)dst, qa);
                vst1q_u32((uint32_t *)(dst + 16), vcombine_u32(qa2, vget_low_u32(uvu)));
                vst1q_u32((uint32_t *)(dst + 32), qb);
                vst1q_u32((uint32_t *)(dst + 48), vcombine_u32(qb2, vget_high_u32(uvu)));
            }
#endif
            for (; i < n; i++, lp += 6, dst += 32) {
                const u8 *p0 = pb + rd16z(lp) * F1C;
                cm_copy3(dst, p0);
                cm_copy3(dst + 12, p0 + 12);
                const float fu = (float)rd16s(lp + 2) * kf, fv = (float)rd16s(lp + 4) * kf;
                memcpy(dst + 24, &fu, 4); memcpy(dst + 28, &fv, 4);
            }
            return (uint32_t)(dst - d0);
        }
#if defined(__ARM_NEON)
        const uint32x4_t vff4 = vdupq_n_u32(0xFF000000u), vq4 = vdupq_n_u32(0x00400000u);
        const uint32x2_t vff2 = vdup_n_u32(0xFF000000u), vq2 = vdup_n_u32(0x00400000u);
        const float32x4_t vkf = vdupq_n_f32(kf);
        for (; i + 2u <= n; i += 2u, lp += 12, dst += 64) {
            if (i + 4u <= n) {
                const uint32_t pi0 = rd16z(lp + 12), pi1 = rd16z(lp + 18);
                __builtin_prefetch(pb + pi0 * F1C, 0, 1); __builtin_prefetch(nb + pi0 * F28, 0, 1);
                __builtin_prefetch(pb + pi1 * F1C, 0, 1); __builtin_prefetch(nb + pi1 * F28, 0, 1);
            }
            const uint32_t i0 = rd16z(lp), i1 = rd16z(lp + 6);
            const u8 *p0 = pb + i0 * F1C, *n0 = nb + i0 * F28, *p1 = pb + i1 * F1C, *n1 = nb + i1 * F28;
            uint32x2_t a0 = vld1_u32((const uint32_t *)p0);
            uint32x2_t a1 = vset_lane_u32(rd32(n0), vdup_n_u32(rd32(p0 + 8)), 1);
            uint32x2_t a2 = vld1_u32((const uint32_t *)(n0 + 4));
            uint32x4_t qa = cm_quiet4(vcombine_u32(a0, a1), vff4, vq4);
            uint32x2_t qa2 = cm_quiet2(a2, vff2, vq2);
            uint32x2_t b0 = vld1_u32((const uint32_t *)p1);
            uint32x2_t b1 = vset_lane_u32(rd32(n1), vdup_n_u32(rd32(p1 + 8)), 1);
            uint32x2_t b2 = vld1_u32((const uint32_t *)(n1 + 4));
            uint32x4_t qb = cm_quiet4(vcombine_u32(b0, b1), vff4, vq4);
            uint32x2_t qb2 = cm_quiet2(b2, vff2, vq2);
            uint32x2_t uvraw = vset_lane_u32(rd32(lp + 8), vdup_n_u32(rd32(lp + 2)), 1);
            uint32x4_t uvu = vreinterpretq_u32_f32(vmulq_f32(vcvtq_f32_s32(vmovl_s16(vreinterpret_s16_u32(uvraw))), vkf));
            vst1q_u32((uint32_t *)dst, qa);
            vst1q_u32((uint32_t *)(dst + 16), vcombine_u32(qa2, vget_low_u32(uvu)));
            vst1q_u32((uint32_t *)(dst + 32), qb);
            vst1q_u32((uint32_t *)(dst + 48), vcombine_u32(qb2, vget_high_u32(uvu)));
        }
#endif
        for (; i < n; i++, lp += 6, dst += 32) {
            const uint32_t idx = rd16z(lp);
            cm_copy3(dst, pb + idx * F1C);
            cm_copy3(dst + 12, nb + idx * F28);
            const float fu = (float)rd16s(lp + 2) * kf, fv = (float)rd16s(lp + 4) * kf;
            memcpy(dst + 24, &fu, 4); memcpy(dst + 28, &fv, 4);
        }
        return (uint32_t)(dst - d0);
    }
    if (v->nrm && !v->col && !v->uv && v->listw == 3u && !CM_MUT(5)) {
        const u8 *pb = g + F18, *nb = g + F24;
        uint32_t i = 0;
        if (F24 == F18 + 12u && F1C == F28) {
#if defined(__ARM_NEON)
            const uint32x4_t vff4 = vdupq_n_u32(0xFF000000u), vq4 = vdupq_n_u32(0x00400000u);
            const uint32x2_t vff2 = vdup_n_u32(0xFF000000u), vq2 = vdup_n_u32(0x00400000u);
            for (; i + 2u <= n; i += 2u, lp += 12, dst += 48) {
                if (i + 4u <= n) {
                    __builtin_prefetch(pb + rd16z(lp + 12) * F1C, 0, 1);
                    __builtin_prefetch(pb + rd16z(lp + 18) * F1C, 0, 1);
                }
                const u8 *p0 = pb + rd16z(lp) * F1C, *p1 = pb + rd16z(lp + 6) * F1C;
                uint32x4_t qa = cm_quiet4(vld1q_u32((const uint32_t *)p0), vff4, vq4);
                uint32x2_t qa2 = cm_quiet2(vld1_u32((const uint32_t *)(p0 + 16)), vff2, vq2);
                uint32x4_t qb = cm_quiet4(vld1q_u32((const uint32_t *)p1), vff4, vq4);
                uint32x2_t qb2 = cm_quiet2(vld1_u32((const uint32_t *)(p1 + 16)), vff2, vq2);
                vst1q_u32((uint32_t *)dst, qa);
                vst1q_u32((uint32_t *)(dst + 16), vcombine_u32(qa2, vget_low_u32(qb)));
                vst1q_u32((uint32_t *)(dst + 32), vcombine_u32(vget_high_u32(qb), qb2));
            }
#endif
            for (; i < n; i++, lp += 6, dst += 24) {
                const u8 *p0 = pb + rd16z(lp) * F1C;
                cm_copy3(dst, p0);
                cm_copy3(dst + 12, p0 + 12);
            }
            return (uint32_t)(dst - d0);
        }
#if defined(__ARM_NEON)
        const uint32x4_t vff4 = vdupq_n_u32(0xFF000000u), vq4 = vdupq_n_u32(0x00400000u);
        const uint32x2_t vff2 = vdup_n_u32(0xFF000000u), vq2 = vdup_n_u32(0x00400000u);
        for (; i + 2u <= n; i += 2u, lp += 12, dst += 48) {
            if (i + 4u <= n) {
                const uint32_t pi0 = rd16z(lp + 12), pi1 = rd16z(lp + 18);
                __builtin_prefetch(pb + pi0 * F1C, 0, 1); __builtin_prefetch(nb + pi0 * F28, 0, 1);
                __builtin_prefetch(pb + pi1 * F1C, 0, 1); __builtin_prefetch(nb + pi1 * F28, 0, 1);
            }
            const uint32_t i0 = rd16z(lp), i1 = rd16z(lp + 6);
            const u8 *p0 = pb + i0 * F1C, *n0 = nb + i0 * F28, *p1 = pb + i1 * F1C, *n1 = nb + i1 * F28;
            uint32x2_t a0 = vld1_u32((const uint32_t *)p0);
            uint32x2_t a1 = vset_lane_u32(rd32(n0), vdup_n_u32(rd32(p0 + 8)), 1);
            uint32x2_t a2 = vld1_u32((const uint32_t *)(n0 + 4));
            uint32x4_t qa = cm_quiet4(vcombine_u32(a0, a1), vff4, vq4);
            uint32x2_t qa2 = cm_quiet2(a2, vff2, vq2);
            uint32x2_t b0 = vld1_u32((const uint32_t *)p1);
            uint32x2_t b1 = vset_lane_u32(rd32(n1), vdup_n_u32(rd32(p1 + 8)), 1);
            uint32x2_t b2 = vld1_u32((const uint32_t *)(n1 + 4));
            uint32x4_t qb = cm_quiet4(vcombine_u32(b0, b1), vff4, vq4);
            uint32x2_t qb2 = cm_quiet2(b2, vff2, vq2);
            vst1q_u32((uint32_t *)dst, qa);
            vst1q_u32((uint32_t *)(dst + 16), vcombine_u32(qa2, vget_low_u32(qb)));
            vst1q_u32((uint32_t *)(dst + 32), vcombine_u32(vget_high_u32(qb), qb2));
        }
#endif
        for (; i < n; i++, lp += 6, dst += 24) {
            const uint32_t idx = rd16z(lp);
            cm_copy3(dst, pb + idx * F1C);
            cm_copy3(dst + 12, nb + idx * F28);
        }
        return (uint32_t)(dst - d0);
    }
    if (!v->nrm && v->col && v->uv && v->listw == 3u && !CM_MUT(1) && !CM_MUT(4) && kf_ok) {
        const u8 *pb = g + F18, *cb = g + F30;
        uint32_t i = 0;
#if defined(__ARM_NEON)
        const uint32x4_t vff4 = vdupq_n_u32(0xFF000000u), vq4 = vdupq_n_u32(0x00400000u);
        const float32x4_t vkf = vdupq_n_f32(kf);
        for (; i + 2u <= n; i += 2u, lp += 12, dst += 48) {
            const uint32_t i0 = rd16z(lp), i1 = rd16z(lp + 6);
            const u8 *p0 = pb + i0 * F1C, *p1 = pb + i1 * F1C;
            const uint32_t c0 = rd32(cb + i0 * F34), c1 = rd32(cb + i1 * F34);
            uint32x2_t a0 = vld1_u32((const uint32_t *)p0);
            uint32x2_t a1 = vset_lane_u32(0u, vdup_n_u32(rd32(p0 + 8)), 1);
            uint32x4_t qa = cm_quiet4(vcombine_u32(a0, a1), vff4, vq4);
            qa = vsetq_lane_u32((c0 >> 8) | (c0 << 24), qa, 3);
            uint32x2_t b0 = vld1_u32((const uint32_t *)p1);
            uint32x2_t b1 = vset_lane_u32(0u, vdup_n_u32(rd32(p1 + 8)), 1);
            uint32x4_t qb = cm_quiet4(vcombine_u32(b0, b1), vff4, vq4);
            qb = vsetq_lane_u32((c1 >> 8) | (c1 << 24), qb, 3);
            uint32x2_t uvraw = vset_lane_u32(rd32(lp + 8), vdup_n_u32(rd32(lp + 2)), 1);
            uint32x4_t uvu = vreinterpretq_u32_f32(vmulq_f32(vcvtq_f32_s32(vmovl_s16(vreinterpret_s16_u32(uvraw))), vkf));
            vst1q_u32((uint32_t *)dst, qa);
            vst1q_u32((uint32_t *)(dst + 16), vcombine_u32(vget_low_u32(uvu), vget_low_u32(qb)));
            vst1q_u32((uint32_t *)(dst + 32), vcombine_u32(vget_high_u32(qb), vget_high_u32(uvu)));
        }
#endif
        for (; i < n; i++, lp += 6, dst += 24) {
            const uint32_t idx = rd16z(lp);
            cm_copy3(dst, pb + idx * F1C);
            const uint32_t c = rd32(cb + idx * F34);
            wr32(dst + 12, (c >> 8) | (c << 24));
            const float fu = (float)rd16s(lp + 2) * kf, fv = (float)rd16s(lp + 4) * kf;
            memcpy(dst + 16, &fu, 4); memcpy(dst + 20, &fv, 4);
        }
        return (uint32_t)(dst - d0);
    }
    for (uint32_t i = 0; i < n; i++) {
        const uint32_t idx = rd16z(lp);
        cm_copy3(dst, g + (uint32_t)(F18 + idx * F1C)); dst += 12;
        if (v->nrm) { cm_copy3(dst, g + (uint32_t)((CM_MUT(5) ? F18 : F24) + idx * (CM_MUT(5) ? F1C : F28))); dst += 12; }
        if (v->col) { const uint32_t c = rd32(g + (uint32_t)(F30 + idx * F34)); wr32(dst, CM_MUT(4) ? c : (c >> 8) | (c << 24)); dst += 4; }
        if (v->uv) {
            const float fu = (float)((double)rd16s(lp + 2) * k), fv = (float)((double)rd16s(lp + 4) * k);
            uint32_t bu, bv; memcpy(&bu, &fu, 4); memcpy(&bv, &fv, 4);
            if (CM_MUT(1)) { wr32(dst, quiet(bv)); wr32(dst + 4, quiet(bu)); } else { wr32(dst, quiet(bu)); wr32(dst + 4, quiet(bv)); } dst += 8;
        }
        lp += 2u * v->listw;
    }
    return (uint32_t)(dst - d0);
}

static void cm_header(const cm_var *v, u8 *g) {
    for (unsigned i = 0; i < 12; i++) wr32(g + 0x174F5D0u + 4u * i, 0);
    wr32(g + 0x174F5D0u, v->w5d0); wr32(g + 0x174F5D4u, v->w5d4); wr32(g + 0x174F5D8u, v->w5d8); wr32(g + 0x174F5E0u, v->w5e0);
    g[0x174F818u] = 1;
}

/* a strip's GX_End: direct, else the guest's with the globals set as the strip code leaves them */
static void cm_ev_gx(u8 *g);
static int cm_gx_verify_end(u8 *s, u8 *g, uint32_t sp0, uint32_t ret);
static void cm_draw_strip(u8 *s, u8 *g, uint32_t sp0, uint32_t n, uint32_t start, uint32_t ret) {
    wr32(g + 0x1933EFCu, 0x98u); wr32(g + 0x1933F00u, 0); wr32(g + 0x1933F04u, n); wr32(g + 0x1933F08u, start); wr32(g + 0x1933F10u, 0); wr32(g + 0x1933F14u, 0);
    if (cm_dry) { cm_ev_gx(g); return; }
    if (sa2v_chao_mesh == 2) { cm_gx_verify_end(s, g, sp0, ret); return; }   /* verify: the original chain draws, the direct derivation is checked against what the front end received */
    if (cm_gx_end(s, g)) return;
    st.gx_guest++;
    gcall0(s, g, sp0, ret, sub_41c070, 0x41C070u, 0);
}

/* the drawer: E = guest ESP at entry ([E] = return address); returns 0 when it must not run natively (nothing done) */
static void cm_ev_plain(uint32_t kind);
static int cm_elig(const u8 *s, uint32_t cnt) {   /* rounding control = nearest (the u, v product is one rounding in every precision mode); a count of 0 would loop in the translated body */
    uint16_t cw; memcpy(&cw, s + N_CW, 2);
    if (cw & 0x0C00u) { st.bail_cw++; return 0; }
    if (!cnt) { st.bail_zero++; return 0; }
    return 1;
}

#if !defined(__arm__)
/* chao-dwalk host census (chao_smerge analysis): per drawer call and pass, the strip list as the drawer walks it. key = the cull key (0 none, 1 normal, 2 reversed). */
static struct { uint64_t groups, strips, runs, verts, flips, odd_join, joins_all, joins_run, hist[12], rhist[12], bykey[3], single_groups, by_drawer_groups[3], by_drawer_strips[3], by_drawer_runs[3]; } cen;
static struct { uint32_t strips, runs, verts, lastkey, first; uint32_t nlast, flips; uint64_t extra_all, extra_run; uint32_t cum_all, cum_run; } cg;
static void cen_begin(void) { memset(&cg, 0, sizeof cg); cg.first = 1; }
static void cen_strip(uint32_t key, uint32_t n) {
    cen.bykey[key < 3 ? key : 2]++;
    if (!cg.first) {
        /* joins with the pmerge scheme: the last vertex repeated once (twice for an odd vertex count so far), then the next first vertex once more */
        const uint32_t cnt = cg.cum_all; const uint32_t k = (cnt & 1u) ? 1u : 2u;   /* pmerge: k = (count odd) ? 2 : 1 with its own convention; the bridge is k+1 vertices */
        (void)k;
        uint32_t bridge = 3u - (cnt & 1u);   /* 2 copies when the count is even... counted as k+1 below: even count -> k=1 -> 2 vertices, odd -> k=2 -> 3 */
        bridge = (cnt & 1u) ? 3u : 2u;
        cg.extra_all += bridge; cg.cum_all += bridge;
        if (key != cg.lastkey) { cg.flips++; cg.extra_all += 1; cg.cum_all += 1; cg.runs++; }   /* a cull change needs the parity flipped: one more copy */
        else { /* same key: run join */ }
        if (key == cg.lastkey) { const uint32_t c2 = cg.cum_run; const uint32_t br2 = (c2 & 1u) ? 3u : 2u; cg.extra_run += br2; cg.cum_run += br2; }
        else { cg.cum_run = 0; }
    } else { cg.runs = 1; cg.cum_run = 0; }
    cg.first = 0; cg.lastkey = key; cg.strips++; cg.verts += n; cg.cum_all += n; cg.cum_run += n;
}
static void cen_end(int idx) {
    if (!cg.strips) return;
    cen.groups++; cen.strips += cg.strips; cen.runs += cg.runs; cen.verts += cg.verts; cen.flips += cg.flips;
    cen.joins_all += cg.strips - 1; cen.joins_run += cg.strips - cg.runs;
    cen.hist[cg.strips < 11 ? cg.strips : 11]++; cen.rhist[cg.runs < 11 ? cg.runs : 11]++;
    if (cg.strips == 1) cen.single_groups++;
    cen.by_drawer_groups[idx]++; cen.by_drawer_strips[idx] += cg.strips; cen.by_drawer_runs[idx] += cg.runs;
    cen.odd_join += cg.extra_all; cen.joins_run += 0; (void)cg.extra_run;
    cen.hist[0] += cg.extra_run;   /* hist[0] reused: extra vertices of the run-only scheme */
}
#define CEN_BEGIN() cen_begin()
#define CEN_STRIP(k, n) cen_strip((k), (n))
#define CEN_END(i) cen_end(i)
#else
#define CEN_BEGIN() ((void)0)
#define CEN_STRIP(k, n) ((void)0)
#define CEN_END(i) ((void)0)
#endif

/* ------------------------------------------------------------------------------------------------ chao_smerge (strip merging inside the drawers; sa2v_chaosmerge.h)
 * run.cfg chao_smerge=: 0 off (default), 1 S2 (a whole drawer call-pass = one draw; strips whose cull mode differs are placed at the opposite triangle parity),
 * 2 verify (the original draws; the merged stream is built in scratch and its surviving triangles are compared with the original strips' in order, vertex bytes
 * included, plus the cull mode left behind), 3 S1 (runs of equal cull mode only: the bridges of particle_merge, no flips).
 * Refused (the original loop runs, counted): a strip under 3 vertices, more than SM_MAXS strips, a cull table that is not NONE / CW / CCW with opposite CW and
 * CCW, stencil enabled when flips are needed, no room in the UP buffer. The guest-visible globals left behind equal the original's ([0x1933F0C] advances by the
 * original strips' bytes; the merged bytes are scratch beyond it, consumed by the draw before anything else writes there). */
int sa2v_chao_smerge;
/* run.cfg chao_smerge_at=S:V,S:V,...: from S seconds after start the key becomes V (the frame-pair pixel test; with diag_freeze and shots=N) */
static struct { uint32_t t[8]; int v[8]; unsigned n; } sm_sched;
uint64_t sa2v_plat_mono_us(void);
void sa2v_chao_smerge_sched(const char *spec) {
    sm_sched.n = 0;
    while (*spec && sm_sched.n < 8) { char *e; unsigned long t = strtoul(spec, &e, 10); if (*e != ':') break; long v = strtol(e + 1, &e, 10); sm_sched.t[sm_sched.n] = (uint32_t)t; sm_sched.v[sm_sched.n++] = (int)v; if (*e == ',') e++; spec = e; }
}
static inline void sm_tick_sched(void) {
    if (__builtin_expect(sm_sched.n != 0, 0)) { const uint32_t sec = (uint32_t)(sa2v_plat_mono_us() / 1000000ull); for (unsigned i = sm_sched.n; i--;) if (sec >= sm_sched.t[i]) { sa2v_chao_smerge = sm_sched.v[i]; break; } }
}
#define SM_MAXS 2048u
enum { SMR_SHORT, SMR_BIG, SMR_TABLE, SMR_STENCIL, SMR_CAP, SMR_KEYS, SMR_VBIG, SMR_N };
static struct { uint64_t passes, groups, strips, absorbed, flips, extra_verts, ref[SMR_N], v_runs, v_bad, v_tris; } sm;
static sm_strip sm_st[SM_MAXS]; static sm_group sm_gp[SM_MAXS]; static uint32_t sm_lp[SM_MAXS];
typedef struct { const cm_var *v; u8 *g; double k; uint32_t F18, F1C, F24, F28, F30, F34; } sm_wctx;
static void sm_writer(void *c, uint32_t i, uint8_t *dst) {
    const sm_wctx *w = (const sm_wctx *)c;
    cm_verts(w->v, w->g, w->g + sm_lp[i], sm_st[i].n, dst, w->F18, w->F1C, w->F24, w->F28, w->F30, w->F34, w->k);
}
static void sm_writer1(void *c, uint32_t i, uint32_t vi, uint8_t *dst) {
    const sm_wctx *w = (const sm_wctx *)c;
    cm_verts(w->v, w->g, w->g + sm_lp[i] + 2u * w->v->listw * vi, 1u, dst, w->F18, w->F1C, w->F24, w->F28, w->F30, w->F34, w->k);
}

/* neon18: async Core 1 worker (sa2v_cmfill) for Chao sm_build_wc + cm_verts directly into GPU UP ring (R_DRAW_UPO).
 * Read-only inputs during display: F18/F24/F30 (persistent Chao node vertex chunks) and lp (persistent strip lists).
 * Synced before any Chao pose write (sub_56fc20) and before any guest heap free (CJ_HEAP_JOIN). */
volatile uint32_t sa2v_cmfill_inflight;
#if defined(__arm__)
#define CMF_QSIZE 512u
#define CMF_SRING 8192u
typedef struct {
    sm_wctx wc;
    uint8_t *dst;
    uint32_t s_off, s_count, stride, gkey;
} cmf_job_t;
static cmf_job_t cmf_q[CMF_QSIZE];
static sm_strip cmf_st[CMF_SRING];
static uint32_t cmf_lp[CMF_SRING];
static volatile uint32_t cmf_head = 1u, cmf_tail = 1u, cmf_sleeping;
static uint32_t cmf_spos;
static int cmf_up;
static sa2v_plat_sem cmf_wsem, cmf_rsem;
static void cmf_writer(void *c, uint32_t i, uint8_t *dst) {
    const sm_wctx *w = (const sm_wctx *)c;
    cm_verts(w->v, w->g, w->g + cmf_lp[i], cmf_st[i].n, dst, w->F18, w->F1C, w->F24, w->F28, w->F30, w->F34, w->k);
}
static void cmf_writer1(void *c, uint32_t i, uint32_t vi, uint8_t *dst) {
    const sm_wctx *w = (const sm_wctx *)c;
    cm_verts(w->v, w->g, w->g + cmf_lp[i] + 2u * w->v->listw * vi, 1u, dst, w->F18, w->F1C, w->F24, w->F28, w->F30, w->F34, w->k);
}
static void cmf_worker(void *arg) {
    (void)arg;
    sa2v_plat_set_affinity(2u);   /* Core 1 */
    sa2v_plat_set_prio(157);      /* below sa2v_audio/96 and snd_pin_prio/155, above vtxjob/159 */
    sa2v_plat_sem_post(&cmf_rsem);
    for (;;) {
        uint32_t t = __atomic_load_n(&cmf_tail, __ATOMIC_RELAXED);
        uint32_t h = __atomic_load_n(&cmf_head, __ATOMIC_ACQUIRE);
        if (t == h) {
            /* neon20: spin briefly before sleeping so consecutive Chao limb draws avoid ~100 sceKernelSignalSema syscalls/frame on Core 0 */
            int woke = 0;
            for (unsigned sp = 0; sp < 400u; sp++) {
                __asm__ volatile("yield" ::: "memory");
                if (__atomic_load_n(&cmf_head, __ATOMIC_ACQUIRE) != t) { woke = 1; break; }
            }
            if (woke) continue;
            __atomic_store_n(&cmf_sleeping, 1u, __ATOMIC_SEQ_CST);
            if (__atomic_load_n(&cmf_head, __ATOMIC_SEQ_CST) != t) {
                __atomic_store_n(&cmf_sleeping, 0u, __ATOMIC_RELAXED);
                continue;
            }
            sa2v_plat_sem_wait_us(&cmf_wsem, 100000);
            __atomic_store_n(&cmf_sleeping, 0u, __ATOMIC_RELAXED);
            continue;
        }
        while (t != h) {
            const cmf_job_t *j = &cmf_q[t & (CMF_QSIZE - 1u)];
            if (j->s_count == 1u) {
                const uint32_t idx = j->s_off;
                cm_verts(j->wc.v, j->wc.g, j->wc.g + cmf_lp[idx], cmf_st[idx].n, j->dst,
                         j->wc.F18, j->wc.F1C, j->wc.F24, j->wc.F28, j->wc.F30, j->wc.F34, j->wc.k);
            } else {
                const sm_group gp = { j->s_off, j->s_count, j->gkey };
                sm_build_wc(cmf_st, &gp, j->stride, j->dst, cmf_writer, cmf_writer1, (void *)&j->wc);
            }
            __asm__ volatile("dsb" ::: "memory");
            t++;
            __atomic_store_n(&cmf_tail, t, __ATOMIC_RELEASE);
            h = __atomic_load_n(&cmf_head, __ATOMIC_ACQUIRE);
        }
    }
}
static void cmf_ensure(void) {
    if (__builtin_expect(cmf_up != 0, 1)) return;
    if (sa2v_plat_sem_init(&cmf_wsem) || sa2v_plat_sem_init(&cmf_rsem)) { cmf_up = -1; return; }
    if (sa2v_plat_thread_create(cmf_worker, NULL, 32u << 10, "sa2v_cmfill")) { cmf_up = -1; return; }
    sa2v_plat_sem_wait(&cmf_rsem);
    cmf_up = 1;
}
void sa2v_cmfill_sync(void) {
    if (!__atomic_load_n(&sa2v_cmfill_inflight, __ATOMIC_RELAXED)) return;
    const uint32_t h = __atomic_load_n(&cmf_head, __ATOMIC_RELAXED);
    if (__atomic_load_n(&cmf_sleeping, __ATOMIC_RELAXED) && __atomic_exchange_n(&cmf_sleeping, 0u, __ATOMIC_SEQ_CST))
        sa2v_plat_sem_post(&cmf_wsem);
    while (__atomic_load_n(&cmf_tail, __ATOMIC_ACQUIRE) != h)
        __asm__ volatile("yield" ::: "memory");
    cmf_spos = 0u;
    __atomic_store_n(&sa2v_cmfill_inflight, 0u, __ATOMIC_RELEASE);
}
static void cmf_wait(uint32_t ticket) {
    const uint32_t target = ticket & 0x7FFFFFFFu;
    unsigned spins = 0u;
    while ((int32_t)((__atomic_load_n(&cmf_tail, __ATOMIC_ACQUIRE) - target) << 1) < 0) {
        if ((spins++ & 4095u) == 0u) {
            if (__atomic_load_n(&cmf_sleeping, __ATOMIC_RELAXED) && __atomic_exchange_n(&cmf_sleeping, 0u, __ATOMIC_SEQ_CST))
                sa2v_plat_sem_post(&cmf_wsem);
        }
        __asm__ volatile("yield" ::: "memory");
    }
}
typedef struct {
    const sm_wctx *wc;
    const sm_strip *st_src;
    const uint32_t *lp_src;
    uint32_t first, count, stride, gkey;
} cmf_req_t;
static uint32_t cmf_post(const sa2v_gfx_fill *f, void *dst) {
    const cmf_req_t *rq = (const cmf_req_t *)f->arg;
    const uint32_t h = __atomic_load_n(&cmf_head, __ATOMIC_RELAXED);
    if ((h - __atomic_load_n(&cmf_tail, __ATOMIC_ACQUIRE) >= CMF_QSIZE - 2u) || (cmf_spos + rq->count > CMF_SRING))
        sa2v_cmfill_sync();
    const uint32_t off = cmf_spos;
    memcpy(cmf_st + off, rq->st_src + rq->first, rq->count * sizeof(sm_strip));
    memcpy(cmf_lp + off, rq->lp_src + rq->first, rq->count * sizeof(uint32_t));
    cmf_spos = off + rq->count;
    cmf_job_t *j = &cmf_q[h & (CMF_QSIZE - 1u)];
    j->wc = *rq->wc;
    j->dst = (uint8_t *)dst;
    j->s_off = off;
    j->s_count = rq->count;
    j->stride = rq->stride;
    j->gkey = rq->gkey;
    __atomic_store_n(&sa2v_cmfill_inflight, 1u, __ATOMIC_RELAXED);
    const uint32_t nh = h + 1u;
    __atomic_store_n(&cmf_head, nh, __ATOMIC_RELEASE);
    if (__atomic_load_n(&cmf_sleeping, __ATOMIC_SEQ_CST) && __atomic_exchange_n(&cmf_sleeping, 0u, __ATOMIC_SEQ_CST))
        sa2v_plat_sem_post(&cmf_wsem);
    return (nh & 0x7FFFFFFFu) | 0x80000000u;
}
static inline int cmf_addr_ok(uint32_t a) { return a == 0u || a < 0x1DBD000u || a >= 0x1DC0000u; }
#else
void sa2v_cmfill_sync(void) { }
#endif
static uint32_t cm_cullval(const u8 *g, uint32_t key) {
    for (unsigned i = 0; i < 3; i++) if (rd32(g + 0x174BBD8u + 8u * i) == key) return rd32(g + 0x174BBDCu + 8u * i);
    return 0;
}
#define SM_SCR (1u << 18)
static uint8_t sm_vo[SM_SCR], sm_vm[SM_SCR];
typedef struct { const uint8_t *a, *b, *c; } sm_t3;
#define SM_TRI 8192u
static sm_t3 sm_tris[SM_TRI]; static uint32_t sm_ntri, sm_pos, sm_bad; static uint32_t sm_stride;
static void sm_cb_collect(void *c, const uint8_t *a, const uint8_t *b, const uint8_t *cc) { (void)c; if (sm_ntri < SM_TRI) { sm_tris[sm_ntri].a = a; sm_tris[sm_ntri].b = b; sm_tris[sm_ntri].c = cc; } sm_ntri++; }
static void sm_cb_compare(void *c, const uint8_t *a, const uint8_t *b, const uint8_t *cc) {
    (void)c;
    if (sm_pos >= sm_ntri) { sm_bad++; sm_pos++; return; }
    const sm_t3 *t = &sm_tris[sm_pos++];
    if (memcmp(t->a, a, sm_stride) || memcmp(t->b, b, sm_stride) || memcmp(t->c, cc, sm_stride)) sm_bad++;
}
/* returns 1 = the pass was drawn merged (mode 1 / 3), 0 = the caller runs the original per-strip loop */
static int cm_smerge_pass(const cm_var *v, u8 *s, u8 *g, uint32_t sp0, uint32_t list, uint32_t cnt, int argsb, int pass, uint32_t flag, uint32_t flag2, double k, uint32_t ret, int mode) {
    if (cnt < 2u) return 0;
    if (cnt > SM_MAXS) { sm.ref[SMR_BIG]++; return 0; }
    uint32_t lp = list, total = 0, nk[3] = { 0, 0, 0 };
    for (uint32_t i = 0; i < cnt; i++) {
        const int16_t len = (int16_t)rd16z(g + lp); lp += 2u;
        const int neg = len < 0; const uint32_t n = neg ? (uint32_t)(-(int32_t)len) & 0xFFFFu : (uint32_t)len;
        if (n < 3u) { sm.ref[SMR_SHORT]++; return 0; }
        uint32_t key;
        if (argsb) { if (flag && !flag2) key = 0u; else if (neg) key = (pass == 1) ? 2u : 1u; else key = (pass == 1) ? 1u : 2u; }
        else key = flag ? 0u : (neg ? 2u : 1u);
        sm_st[i].n = n; sm_st[i].key = key; sm_lp[i] = lp; nk[key]++; total += n;
        lp += 2u * v->listw * n;
    }
    uint32_t dcull[3] = { 1, 2, 3 }, val[3];
    for (unsigned q = 0; q < 3; q++) val[q] = cm_cullval(g, q);
    if (mode != 3) {
        const uint32_t t2 = rd32(g + 0x174C1ECu);
        if (nk[0] && (nk[1] || nk[2])) { sm.ref[SMR_KEYS]++; return 0; }
        if (nk[1] && nk[2]) {
            if (t2 < 0x10000u) { sm.ref[SMR_TABLE]++; return 0; }
            dcull[1] = rd32(g + t2 + 8u * val[1] + 4u); dcull[2] = rd32(g + t2 + 8u * val[2] + 4u);
            if (!((dcull[1] == 2u && dcull[2] == 3u) || (dcull[1] == 3u && dcull[2] == 2u))) { sm.ref[SMR_TABLE]++; return 0; }
            extern sa2v_d3d9 *sa2v_d3d9_nce_dev __attribute__((weak));
            sa2v_d3d9 *d = &sa2v_d3d9_nce_dev ? sa2v_d3d9_nce_dev : NULL;
            if (!d) { sa2v_rt *rt = cm_rt_of(); d = rt && rt->com ? sa2v_d3d9_of(rt) : NULL; }
            if (d && d->st.rs[52]) { sm.ref[SMR_STENCIL]++; return 0; }   /* RS_STENCIL: a face-dependent state would make the winding flip visible */
        }
    }
    const uint32_t stride = v->stride, F0C0 = rd32(g + 0x1933F0Cu), base = rd32(g + 0x1933EF8u);
    const uint64_t worst = ((uint64_t)total + 4u * (uint64_t)cnt + 4u) * stride;
    if ((uint64_t)F0C0 + worst > 0x13F0000u) { sm.ref[SMR_CAP]++; return 0; }
    const uint32_t ng = sm_plan(sm_st, cnt, mode == 3 ? 3 : 1, sm_gp, SM_MAXS);
    if (!ng) { sm.ref[SMR_BIG]++; return 0; }
    sm_wctx wc = { v, g, k, rd32(g + 0x1933F18u), rd32(g + 0x1933F1Cu), rd32(g + 0x1933F24u), rd32(g + 0x1933F28u), rd32(g + 0x1933F30u), rd32(g + 0x1933F34u) };
    if (mode == 2) {   /* verify: build in scratch, compare, leave the drawing to the original loop */
        if (worst > SM_SCR / 2u || (uint64_t)total * stride > SM_SCR) { sm.ref[SMR_VBIG]++; return 0; }
        const uint32_t m1 = 1;   /* merged grouping under test: S2 */
        sm.v_runs++;
        uint32_t off = 0; sm_ntri = 0; sm_stride = stride;
        for (uint32_t i = 0; i < cnt; i++) { sm_writer(&wc, i, sm_vo + off); sm_expand(sm_vo + off, sm_st[i].n, stride, dcull[sm_st[i].key], 0, sm_cb_collect, NULL); off += sm_st[i].n * stride; }
        if (sm_ntri > SM_TRI) { sm.ref[SMR_VBIG]++; return 0; }
        uint32_t moff = 0; (void)m1; sm_bad = 0;
        for (int variant = 0; variant < 2; variant++) {   /* 0: S2 (one group), compared by triangle + orientation; 1: S1 (runs), compared by exact vertex order */
            const int strict = variant;
            if (strict) {   /* collect the originals again in strict form */
                off = 0; sm_ntri = 0;
                for (uint32_t i = 0; i < cnt; i++) { sm_expand(sm_vo + off, sm_st[i].n, stride, dcull[sm_st[i].key], 1, sm_cb_collect, NULL); off += sm_st[i].n * stride; }
            }
            const uint32_t ngx = sm_plan(sm_st, cnt, strict ? 3 : 1, sm_gp, SM_MAXS); sm_pos = 0; moff = 0;
            for (uint32_t gi = 0; gi < ngx; gi++) {
                const uint32_t nv = sm_build(sm_st, &sm_gp[gi], stride, sm_vm + moff, sm_writer, &wc);
                if (variant == 0) {
                    static uint8_t sm_vwc[65536];
                    const uint32_t nv_est = sm_count(sm_st, &sm_gp[gi]);
                    if (nv_est != nv) sm_bad++;
                    else if ((uint64_t)nv * stride <= sizeof sm_vwc) {
                        const uint32_t nv2 = sm_build_wc(sm_st, &sm_gp[gi], stride, sm_vwc, sm_writer, sm_writer1, &wc);
                        if (nv2 != nv || memcmp(sm_vwc, sm_vm + moff, (size_t)nv * stride) != 0) sm_bad++;
                    }
                }
                sm_expand(sm_vm + moff, nv, stride, dcull[sm_gp[gi].gkey], strict, sm_cb_compare, NULL); moff += nv * stride;
            }
            if (sm_pos != sm_ntri) sm_bad++;
            if (dcull[sm_st[cnt - 1u].key] != dcull[sm_gp[ngx - 1u].gkey]) sm_bad++;
        }
        sm.v_tris += sm_ntri;
        if (sm_bad) { sm.v_bad++; if (sm.v_bad <= 12) NATLOG("CHAOSM MISMATCH pass: %u strips, %u triangle diffs", cnt, sm_bad); }
        return 0;
    }
    uint32_t F = F0C0;
    /* neon7/16/18: async Core 1 cm_fill (R_DRAW_UPO + Core 2 dl_obj offload), with UPINPLACE and sm_hot fallbacks */
    extern int sa2v_d3d9_chao_draw_up_fill(uint32_t decl_addr, int set_decl, uint32_t prim3d, uint32_t prim_count, uint32_t nv, uint32_t stride, uint32_t bytes, const sa2v_gfx_fill *fill) __attribute__((weak));
    extern int sa2v_d3d9_chao_draw_up(uint32_t decl_addr, int set_decl, uint32_t prim3d, uint32_t prim_count, uint32_t nv, uint32_t stride, const void *src, uint32_t bytes) __attribute__((weak));
    extern uint8_t *sa2v_d3d9_chao_up_alloc(uint32_t prim3d, uint32_t stride, uint32_t bytes) __attribute__((weak));
    extern int sa2v_d3d9_chao_draw_up_inplace(uint32_t decl_addr, int set_decl, uint32_t prim3d, uint32_t prim_count, uint32_t nv, uint32_t stride, const void *src, uint32_t bytes) __attribute__((weak));
    static uint8_t sm_hot[65536] __attribute__((aligned(32)));
    int hot_ok = 0;
    uint32_t h_decl = 0, h_w = 0, h_vd = 0, h_prim3d = 0;
    if (&sa2v_d3d9_chao_draw_up && !cm_dry && sa2v_chao_mesh != 2 && worst <= sizeof sm_hot) {
        h_decl = rd32(g + 0x174F7E8u); h_w = rd32(g + W_ADDR);
        const uint32_t tbl = rd32(g + 0x174C1D4u);
        if (h_decl >= 0x10000u && h_w >= 0x10000u && tbl >= 0x10000u &&
            rd32(g + rd32(g + h_w) + 0x54u) == 0x867D60u && rd32(g + h_decl + 0x24u) == stride) {
            uint32_t kind = 0;
            for (unsigned q = 0; q < 7u; q++) if (rd32(g + 0x174BB60u + 8u * q) == 0x98u) { kind = rd32(g + 0x174BB64u + 8u * q); break; }
            if (kind == 4u || kind == 5u) {
                h_prim3d = rd32(g + tbl + 8u * kind + 4u);
                h_vd = rd32(g + h_decl + 0x1Cu);
                hot_ok = 1;
            }
        }
    }
    for (uint32_t gi = 0; gi < ng; gi++) {
        const sm_group *gp = &sm_gp[gi];
        uint32_t ob;
        if (ng == 1u) { ob = total * stride; }
        else { ob = 0; for (uint32_t q = 0; q < gp->count; q++) ob += sm_st[gp->first + q].n * stride; }
        cm_cull(s, g, sp0, val[gp->gkey]);
        if (hot_ok) {
            const uint32_t nv_est = sm_count(sm_st, gp);
            const uint32_t bytes_est = nv_est * stride;
#if defined(__arm__)
            if (nv_est >= 3u && bytes_est <= 65536u && &sa2v_d3d9_chao_draw_up_fill &&
                cmf_addr_ok(wc.F18) && cmf_addr_ok(wc.F24) && cmf_addr_ok(wc.F30)) {
                cmf_ensure();
                if (cmf_up > 0) {
                    const cmf_req_t rq = { &wc, sm_st, sm_lp, gp->first, gp->count, stride, gp->gkey };
                    const sa2v_gfx_fill fl = { cmf_post, cmf_wait, &rq };
                    const int setdecl = !(g[h_w + 0x374u] && rd32(g + h_w + 0x60u) == h_vd);
                    if (sa2v_d3d9_chao_draw_up_fill(h_vd, setdecl, h_prim3d, nv_est - 2u, nv_est, stride, bytes_est, &fl)) {
                        wr32(g + 0x1933F0Cu, F + ob);
                        wr32(g + h_w + 0x60u, h_vd);
                        wr32(g + h_w + 0x64u, 0);
                        gx_zero(g);
                        st.gx_direct++;
                        F += ob;
                        sm.groups++; sm.absorbed += gp->count - 1u; sm.extra_verts += nv_est - (ob / stride);
                        if (ng == 1u) { sm.flips += (gp->gkey == 1u ? nk[2] : gp->gkey == 2u ? nk[1] : 0u); }
                        else { for (uint32_t q = 1; q < gp->count; q++) if (sm_st[gp->first + q].key != gp->gkey) sm.flips++; }
                        continue;
                    }
                }
            }
#endif
            uint8_t *up_dst = (nv_est >= 3u && &sa2v_d3d9_chao_up_alloc && &sa2v_d3d9_chao_draw_up_inplace)
                              ? sa2v_d3d9_chao_up_alloc(h_prim3d, stride, bytes_est) : NULL;
            if (up_dst) {
                const uint32_t nv = sm_build_wc(sm_st, gp, stride, up_dst, sm_writer, sm_writer1, &wc);
                const int setdecl = !(g[h_w + 0x374u] && rd32(g + h_w + 0x60u) == h_vd);
                wr32(g + 0x1933F0Cu, F + ob);
                if (sa2v_d3d9_chao_draw_up_inplace(h_vd, setdecl, h_prim3d, nv - 2u, nv, stride, up_dst, nv * stride)) {
                    wr32(g + h_w + 0x60u, h_vd);
                    wr32(g + h_w + 0x64u, 0);
                    gx_zero(g);
                    st.gx_direct++;
                    F += ob;
                    sm.groups++; sm.absorbed += gp->count - 1u; sm.extra_verts += nv - (ob / stride);
                    for (uint32_t q = 1; q < gp->count; q++) if (sm_st[gp->first + q].key != gp->gkey) sm.flips++;
                    continue;
                }
            }
            const uint32_t nv = sm_build(sm_st, gp, stride, sm_hot, sm_writer, &wc);
            const uint32_t bytes = nv * stride;
            const int setdecl = !(g[h_w + 0x374u] && rd32(g + h_w + 0x60u) == h_vd);
            wr32(g + 0x1933F0Cu, F + ob);
            if (nv >= 3u && sa2v_d3d9_chao_draw_up(h_vd, setdecl, h_prim3d, nv - 2u, nv, stride, sm_hot, bytes)) {
                wr32(g + h_w + 0x60u, h_vd);
                wr32(g + h_w + 0x64u, 0);
                gx_zero(g);
                st.gx_direct++;
            } else {
                memcpy(g + base + F, sm_hot, bytes);
                cm_draw_strip(s, g, sp0, nv, F, ret);
            }
            F += ob;
            sm.groups++; sm.absorbed += gp->count - 1u; sm.extra_verts += nv - (ob / stride);
            for (uint32_t q = 1; q < gp->count; q++) if (sm_st[gp->first + q].key != gp->gkey) sm.flips++;
            continue;
        }
        const uint32_t nv = sm_build(sm_st, gp, stride, g + base + F, sm_writer, &wc);
        wr32(g + 0x1933F0Cu, F + ob);
        cm_draw_strip(s, g, sp0, nv, F, ret);
        F += ob;
        sm.groups++; sm.absorbed += gp->count - 1u; sm.extra_verts += nv - (ob / stride);
        for (uint32_t q = 1; q < gp->count; q++) if (sm_st[gp->first + q].key != gp->gkey) sm.flips++;
    }
    sm.passes++; sm.strips += cnt; st.strips += cnt; st.verts += total;
    return 1;
}

/* ------------------------------------------------------------------------------------------------ CHAOVC: static indexed GPU VB+IB cache for CHAOMESH
 * Chao body meshes are static after spawn/morph (morph_verts runs ~51 times total at spawn, 0 times per frame), yet cm_smerge_pass re-expands
 * ~50,000+ unindexed vertices/frame (~3 MB/f UP ring) with degenerate bridges on every frame.
 * CHAOVC deduplicates each part's (slot_idx, u, v) vertices into a static indexed D3DPT_TRIANGLELIST VB+IB in on-demand GPU blocks (cm_blk[0..3],
 * 0 bytes allocated on non-Chao stages), verifies 8 live probe words per draw (+ periodic full hash), and emits ONE R_DRAW_INST static indexed draw
 * with Core 2 dl_obj matrix offload. 100% bit-exact vertex bytes (built via cm_verts) and exact triangle winding. */
#define CMVC_TAB    1024u
#define CMVC_WAYS   4u
#define CMVC_NBLK   8u
#define CMVC_VBYTES (256u * 1024u)
#define CMVC_IBYTES (128u * 1024u)
#define CMVC_MAXV   2048u
#define CMVC_MAXI   16384u
#define CMVC_NPROBE 8u
enum { CMVC_EMPTY = 0, CMVC_PROB = 1, CMVC_READY = 2, CMVC_DYN = 3 };
typedef struct {
    uint32_t va, list, cnt, flag, flag2, pass;
    uint32_t F18, F1C, F24, F28, F30, F34;
    uint64_t kbits;
    uint32_t hash, stamp, hstamp, pstamp, ob, orig_verts;
    uint16_t nv, ntri, vb_base;
    uint32_t ib_start;
    uint8_t  blk, gkey, has_flip, state, stable, fails, npr;
    struct { uint32_t a, w; } pr[CMVC_NPROBE];
} cmvc_ent;
static cmvc_ent cmvc_tab[CMVC_TAB];
static uint8_t  cmvc_rr[CMVC_TAB / CMVC_WAYS];
static uint32_t cmvc_scene = 0xFFFFFFFFu;
static struct { uint32_t vused, iused; uint8_t made; } cmvc_blk[CMVC_NBLK];
static uint32_t cmvc_cur;
static struct { uint64_t calls, served, built, ready, dyn, prob, fail_probe, fail_hash, fail_arena, fail_draw, vtx_tot, tri_tot, resets, skip_42c, skip_41b; } cmvc_st;
static uint32_t cm_hdr_w, cm_hdr_decl[3], cm_hdr_cnt[3];
static inline uint32_t cmvc_mix(uint32_t h, uint32_t w) { h = (h + w) * 0x9E3779B1u; return h ^ (h >> 13); }
static void cmvc_reset(void) {
    memset(cmvc_tab, 0, sizeof cmvc_tab);
    memset(cmvc_rr, 0, sizeof cmvc_rr);
    for (unsigned i = 0; i < CMVC_NBLK; i++) { cmvc_blk[i].vused = 0; cmvc_blk[i].iused = 0; }
    cmvc_cur = 0;
    cmvc_st.resets++;
    cm_hdr_w = 0; cm_hdr_decl[0] = cm_hdr_decl[1] = cm_hdr_decl[2] = 0;
}
static int cmvc_hash_and_scan(const cm_var *v, const u8 *g, uint32_t list, uint32_t cnt, int argsb, int pass, uint32_t flag, uint32_t flag2,
                              uint32_t F18, uint32_t F1C, uint32_t F24, uint32_t F28, uint32_t F30, uint32_t F34,
                              uint32_t *hash_out, uint32_t *nk_out, uint32_t *tot_out, uint32_t *gkey_out) {
    if (!cnt || cnt > SM_MAXS) return 0;
    uint32_t lp = list, tot = 0, h = 0x51A0C3u, last_key = 0;
    nk_out[0] = nk_out[1] = nk_out[2] = 0;
    uint32_t min_idx = 0xFFFFFFFFu, max_idx = 0;
    for (uint32_t i = 0; i < cnt; i++) {
        const int16_t len = (int16_t)rd16z(g + lp);
        h = cmvc_mix(h, (uint32_t)(uint16_t)len);
        lp += 2u;
        const int neg = len < 0;
        const uint32_t n = neg ? (uint32_t)(-(int32_t)len) & 0xFFFFu : (uint32_t)len;
        if (n < 3u || tot + n > 65536u) return 0;
        uint32_t key;
        if (argsb) { if (flag && !flag2) key = 0u; else if (neg) key = (pass == 1) ? 2u : 1u; else key = (pass == 1) ? 1u : 2u; }
        else key = flag ? 0u : (neg ? 2u : 1u);
        nk_out[key]++; last_key = key;
        sm_st[i].n = n; sm_st[i].key = key; sm_lp[i] = lp;
        const u8 *p = g + lp;
        for (uint32_t j = 0; j < n; j++, p += 2u * v->listw) {
            const uint32_t idx = rd16z(p);
            if (idx < min_idx) min_idx = idx;
            if (idx > max_idx) max_idx = idx;
            if (v->listw == 3u) {
                h = cmvc_mix(h, rd32(p));
                h = cmvc_mix(h, rd16z(p + 4u));
            } else {
                h = cmvc_mix(h, idx);
            }
        }
        tot += n;
        lp += 2u * v->listw * n;
    }
    if (nk_out[0] && (nk_out[1] || nk_out[2])) return 0;
    if (min_idx > max_idx || max_idx - min_idx > 4096u) return 0;
    for (uint32_t idx = min_idx; idx <= max_idx; idx++) {
        const u8 *pp = g + F18 + idx * F1C;
        h = cmvc_mix(cmvc_mix(cmvc_mix(h, rd32(pp)), rd32(pp + 4u)), rd32(pp + 8u));
        if (v->nrm) {
            const u8 *np = g + F24 + idx * F28;
            h = cmvc_mix(cmvc_mix(cmvc_mix(h, rd32(np)), rd32(np + 4u)), rd32(np + 8u));
        }
        if (v->col) h = cmvc_mix(h, rd32(g + F30 + idx * F34));
    }
    *hash_out = h | 1u;
    *tot_out = tot;
    *gkey_out = (nk_out[0] == 0u) ? 1u : last_key;
    return 1;
}
static int cmvc_alloc(uint32_t nv, uint32_t ni, uint32_t stride, uint32_t *b_out, uint32_t *vb_out, uint32_t *ib_out) {
    if (!nv || !ni || nv * stride > CMVC_VBYTES || ni * 2u > CMVC_IBYTES) return 0;
    for (;;) {
        if (cmvc_cur >= CMVC_NBLK) return 0;
        const uint32_t v0 = (cmvc_blk[cmvc_cur].vused + stride - 1u) / stride;
        if ((v0 + nv) * stride <= CMVC_VBYTES && cmvc_blk[cmvc_cur].iused + ni * 2u <= CMVC_IBYTES) {
            *b_out = cmvc_cur;
            *vb_out = v0;
            *ib_out = cmvc_blk[cmvc_cur].iused >> 1;
            cmvc_blk[cmvc_cur].vused = (v0 + nv) * stride;
            cmvc_blk[cmvc_cur].iused += ni * 2u;
            return 1;
        }
        cmvc_cur++;
    }
}
static int cmvc_try(const cm_var *v, u8 *s, u8 *g, uint32_t sp0, uint32_t list, uint32_t cnt, int argsb, int pass, uint32_t flag, uint32_t flag2, double k) {
    extern int sa2v_d3d9_chao_block(uint32_t k, uint32_t vb_bytes, uint32_t ib_bytes) __attribute__((weak));
    extern void sa2v_d3d9_chao_put(uint32_t k, int is_ib, uint32_t off, const void *data, uint32_t n) __attribute__((weak));
    extern int sa2v_d3d9_chao_draw_static(uint32_t k, uint32_t vb_base, uint32_t ib_start, uint32_t nv, uint32_t prim_count, uint32_t stride, uint32_t decl_addr, int set_decl) __attribute__((weak));
    if (!&sa2v_d3d9_chao_draw_static || !&sa2v_d3d9_chao_block || !&sa2v_d3d9_chao_put) return 0;
    if (cm_dry || sa2v_chao_mesh != 1 || sa2v_chao_smerge != 1 || !cnt || cnt > SM_MAXS) return 0;
    cmvc_st.calls++;
    const uint32_t sc = rd32(g + 0x0174B040u) ^ ((uint32_t)rd16z(g + 0x01934BE0u) << 16) ^ (rd32(g + 0x0134046Cu) << 8) ^ 0x5A000000u;
    if (sc != cmvc_scene) { cmvc_reset(); cmvc_scene = sc; }
    const uint32_t F18 = rd32(g + 0x1933F18u), F1C = rd32(g + 0x1933F1Cu);
    const uint32_t F24 = rd32(g + 0x1933F24u), F28 = rd32(g + 0x1933F28u);
    const uint32_t F30 = rd32(g + 0x1933F30u), F34 = rd32(g + 0x1933F34u);
    if (!F18 || (F18 >= 0x1DBD000u && F18 < 0x1DC0000u)) return 0;
    uint64_t kbits; memcpy(&kbits, &k, 8);
    uint32_t kh = cmvc_mix(cmvc_mix(cmvc_mix(v->va ^ list, cnt | (flag << 16) | (pass << 24)), F18 ^ F24), F30 ^ (uint32_t)kbits);
    const uint32_t set = kh & ((CMVC_TAB / CMVC_WAYS) - 1u);
    cmvc_ent *w0 = &cmvc_tab[set * CMVC_WAYS], *e = NULL;
    for (unsigned i = 0; i < CMVC_WAYS; i++) {
        cmvc_ent *c = &w0[i];
        if (c->state != CMVC_EMPTY && c->va == v->va && c->list == list && c->cnt == cnt && c->flag == flag && c->flag2 == flag2 && c->pass == (uint32_t)pass &&
            c->F18 == F18 && c->F1C == F1C && (!v->nrm || (c->F24 == F24 && c->F28 == F28)) && (!v->col || (c->F30 == F30 && c->F34 == F34)) && c->kbits == kbits) {
            e = c; break;
        }
    }
    if (!e) {
        for (unsigned i = 0; i < CMVC_WAYS; i++) if (w0[i].state == CMVC_EMPTY) { e = &w0[i]; break; }
        if (!e) e = &w0[cmvc_rr[set]++ & (CMVC_WAYS - 1u)];
        memset(e, 0, sizeof *e);
        e->va = v->va; e->list = list; e->cnt = cnt; e->flag = flag; e->flag2 = flag2; e->pass = (uint32_t)pass;
        e->F18 = F18; e->F1C = F1C; e->F24 = F24; e->F28 = F28; e->F30 = F30; e->F34 = F34; e->kbits = kbits;
    }
    if (e->state == CMVC_DYN) { cmvc_st.dyn++; return 0; }
    const uint32_t stamp = rd32(g + 0x0174B03Cu);
    if (e->state == CMVC_READY) {
        int ok = 1;
        for (unsigned i = 0; i < e->npr; i++) if (rd32(g + e->pr[i].a) != e->pr[i].w) { ok = 0; cmvc_st.fail_probe++; break; }
        if (ok && (stamp - e->hstamp) >= 120u) {
            uint32_t h2 = 0, nk2[3], tot2 = 0, gk2 = 0;
            if (!cmvc_hash_and_scan(v, g, list, cnt, argsb, pass, flag, flag2, F18, F1C, F24, F28, F30, F34, &h2, nk2, &tot2, &gk2) || h2 != e->hash) {
                ok = 0; cmvc_st.fail_hash++;
            } else e->hstamp = stamp;
        }
        if (!ok) {
            if (++e->fails >= 2u) e->state = CMVC_DYN;
            else { e->state = CMVC_EMPTY; }
            return 0;
        }
        const uint32_t h_decl = rd32(g + 0x174F7E8u), h_w = rd32(g + W_ADDR), stride = v->stride;
        if (h_decl < 0x10000u || h_w < 0x10000u || rd32(g + rd32(g + h_w) + 0x54u) != 0x867D60u || rd32(g + h_decl + 0x24u) != stride) return 0;
        const uint32_t F0C0 = rd32(g + 0x1933F0Cu);
        if ((uint64_t)F0C0 + e->ob > 0x13F0000u) return 0;
        if (e->has_flip) {
            const uint32_t t2 = rd32(g + 0x174C1ECu);
            if (t2 < 0x10000u) return 0;
            const uint32_t v1 = cm_cullval(g, 1u), v2 = cm_cullval(g, 2u);
            const uint32_t d1 = rd32(g + t2 + 8u * v1 + 4u), d2 = rd32(g + t2 + 8u * v2 + 4u);
            if (!((d1 == 2u && d2 == 3u) || (d1 == 3u && d2 == 2u))) return 0;
            extern sa2v_d3d9 *sa2v_d3d9_nce_dev __attribute__((weak));
            sa2v_d3d9 *d = &sa2v_d3d9_nce_dev ? sa2v_d3d9_nce_dev : NULL;
            if (d && d->st.rs[52]) return 0;
        }
        const uint32_t h_vd = rd32(g + h_decl + 0x1Cu);
        const int setdecl = !(g[h_w + 0x374u] && rd32(g + h_w + 0x60u) == h_vd);
        cm_cull(s, g, sp0, cm_cullval(g, e->gkey));
        if (!sa2v_d3d9_chao_draw_static(e->blk, e->vb_base, e->ib_start, e->nv, e->ntri, stride, h_vd, setdecl)) { cmvc_st.fail_draw++; return 0; }
        wr32(g + 0x1933F0Cu, F0C0 + e->ob);
        wr32(g + h_w + 0x60u, h_vd);
        wr32(g + h_w + 0x64u, 0);
        gx_zero(g);
        st.gx_direct++; st.strips += cnt; st.verts += e->orig_verts;
        cmvc_st.served++;
        return 1;
    }
    /* Learning / probation */
    uint32_t h = 0, nk[3], tot = 0, gkey = 0;
    if (!cmvc_hash_and_scan(v, g, list, cnt, argsb, pass, flag, flag2, F18, F1C, F24, F28, F30, F34, &h, nk, &tot, &gkey)) { e->state = CMVC_DYN; return 0; }
    if (e->state == CMVC_EMPTY) {
        e->hash = h; e->stamp = stamp; e->stable = 0; e->state = CMVC_PROB; cmvc_st.prob++;
        return 0;
    }
    if (h != e->hash) {
        if (++e->fails >= 2u) e->state = CMVC_DYN;
        else { e->hash = h; e->stamp = stamp; e->stable = 0; }
        return 0;
    }
    if (e->stamp == stamp) return 0;
    e->stamp = stamp;
    if (++e->stable < 2u) { cmvc_st.prob++; return 0; }
    /* Check cull flip validity before building */
    const int has_flip = (nk[0] == 0u && nk[2] != 0u);
    if (has_flip) {
        const uint32_t t2 = rd32(g + 0x174C1ECu);
        if (t2 < 0x10000u) return 0;
        const uint32_t v1 = cm_cullval(g, 1u), v2 = cm_cullval(g, 2u);
        const uint32_t d1 = rd32(g + t2 + 8u * v1 + 4u), d2 = rd32(g + t2 + 8u * v2 + 4u);
        if (!((d1 == 2u && d2 == 3u) || (d1 == 3u && d2 == 2u))) return 0;
    }
    /* Deduplicate corners into indexed D3DPT_TRIANGLELIST */
    static uint8_t  vc_tv[CMVC_MAXV * 36u] __attribute__((aligned(16)));
    static uint16_t vc_ti[CMVC_MAXI];
    static uint64_t vc_dk[4096u];
    static uint16_t vc_dv[4096u];
    static uint16_t vc_sv[1024u];
    memset(vc_dv, 0xFF, sizeof vc_dv);
    uint32_t nv = 0, ni = 0, min_idx = 0xFFFFFFFFu, max_idx = 0;
    const uint32_t stride = v->stride;
    for (uint32_t i = 0; i < cnt; i++) {
        const uint32_t n = sm_st[i].n;
        if (n > 1024u) { e->state = CMVC_DYN; return 0; }
        const u8 *lp = g + sm_lp[i];
        for (uint32_t j = 0; j < n; j++, lp += 2u * v->listw) {
            const uint32_t idx = rd16z(lp);
            if (idx < min_idx) min_idx = idx;
            if (idx > max_idx) max_idx = idx;
            const uint32_t uv = (v->uv && v->listw == 3u) ? rd32(lp + 2u) : 0u;
            const uint64_t key = ((uint64_t)idx << 32) | (uint64_t)uv;
            uint32_t slot = ((idx * 2654435761u) ^ (uv * 2246822519u)) & 4095u;
            uint16_t vi = 0xFFFFu;
            for (unsigned p = 0; p < 64u; p++, slot = (slot + 1u) & 4095u) {
                if (vc_dv[slot] == 0xFFFFu) {
                    if (nv >= CMVC_MAXV) { e->state = CMVC_DYN; return 0; }
                    cm_verts(v, g, lp, 1u, vc_tv + nv * stride, F18, F1C, F24, F28, F30, F34, k);
                    vc_dk[slot] = key; vc_dv[slot] = (uint16_t)nv; vi = (uint16_t)nv++;
                    break;
                }
                if (vc_dk[slot] == key) { vi = vc_dv[slot]; break; }
            }
            if (vi == 0xFFFFu) { e->state = CMVC_DYN; return 0; }
            vc_sv[j] = vi;
        }
        const int flip_s = (sm_st[i].key != gkey) ? 1 : 0;
        if (n < 3u) continue;
        if (ni == 0u) {
            if (flip_s) {
                if (ni + 1u + n > CMVC_MAXI) { e->state = CMVC_DYN; return 0; }
                vc_ti[ni++] = vc_sv[0];
            } else {
                if (ni + n > CMVC_MAXI) { e->state = CMVC_DYN; return 0; }
            }
        } else {
            const uint32_t extra = 2u + (((ni & 1u) != (uint32_t)flip_s) ? 1u : 0u);
            if (ni + extra + n > CMVC_MAXI) { e->state = CMVC_DYN; return 0; }
            vc_ti[ni] = vc_ti[ni - 1u]; ni++;
            vc_ti[ni++] = vc_sv[0];
            if ((ni & 1u) != (uint32_t)flip_s) vc_ti[ni++] = vc_sv[0];
        }
        for (uint32_t j = 0; j < n; j++) vc_ti[ni++] = vc_sv[j];
    }
    if (!nv || ni < 3u) { e->state = CMVC_DYN; return 0; }
    uint32_t blk = 0, vb_base = 0, ib_start = 0;
    if (!cmvc_alloc(nv, ni, stride, &blk, &vb_base, &ib_start)) { cmvc_st.fail_arena++; e->state = CMVC_DYN; return 0; }
    if (!cmvc_blk[blk].made) {
        if (sa2v_d3d9_chao_block(blk, CMVC_VBYTES, CMVC_IBYTES) != 0) { cmvc_st.fail_arena++; e->state = CMVC_DYN; return 0; }
        cmvc_blk[blk].made = 1;
    }
    const uint32_t vbytes = nv * stride, ibytes = ni * 2u;
    for (uint32_t o = 0; o < vbytes; o += 8192u) { const uint32_t n = vbytes - o < 8192u ? vbytes - o : 8192u; sa2v_d3d9_chao_put(blk, 0, vb_base * stride + o, vc_tv + o, n); }
    for (uint32_t o = 0; o < ibytes; o += 8192u) { const uint32_t n = ibytes - o < 8192u ? ibytes - o : 8192u; sa2v_d3d9_chao_put(blk, 1, ib_start * 2u + o, (const u8 *)vc_ti + o, n); }
    /* Pick 8 live probe words across list + F18 + F24/F30 */
    e->npr = 0;
    const uint32_t mid_idx = (min_idx + max_idx) >> 1;
    uint32_t pa[8] = {
        list, sm_lp[cnt >> 1], sm_lp[cnt - 1u],
        F18 + min_idx * F1C, F18 + mid_idx * F1C, F18 + max_idx * F1C,
        v->nrm ? (F24 + mid_idx * F28) : (v->col ? (F30 + mid_idx * F34) : (F18 + min_idx * F1C + 4u)),
        v->nrm ? (F24 + max_idx * F28) : (v->col ? (F30 + max_idx * F34) : (F18 + max_idx * F1C + 4u))
    };
    for (unsigned i = 0; i < CMVC_NPROBE; i++) { e->pr[e->npr].a = pa[i]; e->pr[e->npr].w = rd32(g + pa[i]); e->npr++; }
    e->blk = (uint8_t)blk; e->vb_base = (uint16_t)vb_base; e->ib_start = ib_start;
    e->nv = (uint16_t)nv; e->ntri = (uint16_t)(ni - 2u); e->gkey = (uint8_t)gkey; e->has_flip = (uint8_t)has_flip;
    e->ob = tot * stride; e->orig_verts = tot; e->hstamp = stamp + (e->hash & 63u); e->state = CMVC_READY;
    cmvc_st.built++; cmvc_st.ready++; cmvc_st.vtx_tot += nv; cmvc_st.tri_tot += ni - 2u;
    return 0;   /* draw this build frame normally so GPU resource_update is cleanly committed before first serve */
}


/* always-visible merge accounting for the pixel test (a STEP line when the key changes, a LIVE line every 5 s while a nonzero key or a schedule is active) */
static struct { int key; uint64_t passes, groups, strips, absorbed, flips, extra, ref, cstrips; uint32_t last_sec; } sm_prev; static unsigned sm_ctr;
static void sm_step_log(void) {
    if (!sa2v_chao_smerge && !sm_sched.n && !sm_prev.key) return;
    const int key = sa2v_chao_smerge, chg = key != sm_prev.key;
    if (!chg && (++sm_ctr & 2047u) != 0) return;
    const uint32_t sec = (uint32_t)(sa2v_plat_mono_us() / 1000000ull);
    if (!chg && sec < sm_prev.last_sec + 5u) return;
    uint64_t ref = 0; for (int i = 0; i < SMR_N; i++) ref += sm.ref[i];
    NATLOG("CHAOSM %s t=%us key %d%s%d: merged passes +%llu groups +%llu strips +%llu absorbed +%llu parity flips +%llu extra stitch vertices +%llu refused +%llu | chaomesh strips drawn +%llu",
           chg ? "STEP" : "LIVE", sec, sm_prev.key, chg ? " -> " : " = ", key, (unsigned long long)(sm.passes - sm_prev.passes), (unsigned long long)(sm.groups - sm_prev.groups), (unsigned long long)(sm.strips - sm_prev.strips),
           (unsigned long long)(sm.absorbed - sm_prev.absorbed), (unsigned long long)(sm.flips - sm_prev.flips), (unsigned long long)(sm.extra_verts - sm_prev.extra), (unsigned long long)(ref - sm_prev.ref),
           (unsigned long long)(st.strips - sm_prev.cstrips));
    sm_prev.key = key; sm_prev.passes = sm.passes; sm_prev.groups = sm.groups; sm_prev.strips = sm.strips; sm_prev.absorbed = sm.absorbed; sm_prev.flips = sm.flips; sm_prev.extra = sm.extra_verts; sm_prev.ref = ref;
    sm_prev.cstrips = st.strips; sm_prev.last_sec = sec;
}

/* per strip: 1 state (key lookup + cull wrapper), 2 cull SetRenderState COM call (misses only), 3 vertex write, 4 draw (cm_draw_strip), 5 DrawPrimitiveUP, 6 SetStreamSource */
#define DW_STRIP() do { const uint64_t dw_t3 = SPR_NOW(); \
    SPR_ADD(dw_base + 1, dw_t1 - dw_t0); if (dw_cullhave) SPR_ADD(dw_base + 2, dw_cull); \
    SPR_ADD(dw_base + 3, dw_t2 - dw_t1); SPR_ADD(dw_base + 4, dw_t3 - dw_t2); \
    if (dw_have) { SPR_ADD(dw_base + 5, dw_dp); SPR_ADD(dw_base + 6, dw_ss); } } while (0)
/* neon12/16: direct 1-strip Chao draw via zero-copy UPINPLACE with sm_hot fallback */
static int cm_try_hot_strip(const cm_var *v, u8 *g, const u8 *lp, uint32_t n, uint32_t F0C, double k) {
    extern int sa2v_d3d9_chao_draw_up(uint32_t decl_addr, int set_decl, uint32_t prim3d, uint32_t prim_count, uint32_t nv, uint32_t stride, const void *src, uint32_t bytes) __attribute__((weak));
    extern uint8_t *sa2v_d3d9_chao_up_alloc(uint32_t prim3d, uint32_t stride, uint32_t bytes) __attribute__((weak));
    extern int sa2v_d3d9_chao_draw_up_inplace(uint32_t decl_addr, int set_decl, uint32_t prim3d, uint32_t prim_count, uint32_t nv, uint32_t stride, const void *src, uint32_t bytes) __attribute__((weak));
    static uint8_t s1_hot[32768] __attribute__((aligned(32)));
    const uint32_t stride = v->stride, worst = n * stride;
    if (!&sa2v_d3d9_chao_draw_up || cm_dry || sa2v_chao_mesh == 2 || n < 3u || worst > sizeof s1_hot) return 0;
    const uint32_t h_decl = rd32(g + 0x174F7E8u), h_w = rd32(g + W_ADDR), tbl = rd32(g + 0x174C1D4u);
    if (h_decl < 0x10000u || h_w < 0x10000u || tbl < 0x10000u ||
        rd32(g + rd32(g + h_w) + 0x54u) != 0x867D60u || rd32(g + h_decl + 0x24u) != stride) return 0;
    uint32_t kind = 0;
    for (unsigned q = 0; q < 7u; q++) if (rd32(g + 0x174BB60u + 8u * q) == 0x98u) { kind = rd32(g + 0x174BB64u + 8u * q); break; }
    if (kind != 4u && kind != 5u) return 0;
    const uint32_t h_prim3d = rd32(g + tbl + 8u * kind + 4u), h_vd = rd32(g + h_decl + 0x1Cu);
    const int setdecl = !(g[h_w + 0x374u] && rd32(g + h_w + 0x60u) == h_vd);
#if defined(__arm__)
    extern int sa2v_d3d9_chao_draw_up_fill(uint32_t decl_addr, int set_decl, uint32_t prim3d, uint32_t prim_count, uint32_t nv, uint32_t stride, uint32_t bytes, const sa2v_gfx_fill *fill) __attribute__((weak));
    if (&sa2v_d3d9_chao_draw_up_fill) {
        const uint32_t F18 = rd32(g + 0x1933F18u), F24 = rd32(g + 0x1933F24u), F30 = rd32(g + 0x1933F30u);
        if (cmf_addr_ok(F18) && cmf_addr_ok(F24) && cmf_addr_ok(F30)) {
            cmf_ensure();
            if (cmf_up > 0) {
                const sm_wctx wc1 = { v, g, k, F18, rd32(g + 0x1933F1Cu), F24, rd32(g + 0x1933F28u), F30, rd32(g + 0x1933F34u) };
                const sm_strip s1 = { n, 0u };
                const uint32_t lp1 = (uint32_t)(lp - g);
                const cmf_req_t rq = { &wc1, &s1, &lp1, 0u, 1u, stride, 0u };
                const sa2v_gfx_fill fl = { cmf_post, cmf_wait, &rq };
                if (sa2v_d3d9_chao_draw_up_fill(h_vd, setdecl, h_prim3d, n - 2u, n, stride, worst, &fl)) {
                    wr32(g + 0x1933F0Cu, F0C + worst);
                    wr32(g + h_w + 0x60u, h_vd);
                    wr32(g + h_w + 0x64u, 0);
                    gx_zero(g);
                    st.gx_direct++;
                    return 1;
                }
            }
        }
    }
#endif
    uint8_t *up_dst = (&sa2v_d3d9_chao_up_alloc && &sa2v_d3d9_chao_draw_up_inplace)
                      ? sa2v_d3d9_chao_up_alloc(h_prim3d, stride, worst) : NULL;
    if (up_dst) {
        const uint32_t bytes = cm_verts(v, g, lp, n, up_dst, rd32(g + 0x1933F18u), rd32(g + 0x1933F1Cu), rd32(g + 0x1933F24u), rd32(g + 0x1933F28u), rd32(g + 0x1933F30u), rd32(g + 0x1933F34u), k);
        if (sa2v_d3d9_chao_draw_up_inplace(h_vd, setdecl, h_prim3d, n - 2u, n, stride, up_dst, bytes)) {
            wr32(g + 0x1933F0Cu, F0C + bytes);
            wr32(g + h_w + 0x60u, h_vd);
            wr32(g + h_w + 0x64u, 0);
            gx_zero(g);
            st.gx_direct++;
            return 1;
        }
    }
    const uint32_t bytes = cm_verts(v, g, lp, n, s1_hot, rd32(g + 0x1933F18u), rd32(g + 0x1933F1Cu), rd32(g + 0x1933F24u), rd32(g + 0x1933F28u), rd32(g + 0x1933F30u), rd32(g + 0x1933F34u), k);
    if (!sa2v_d3d9_chao_draw_up(h_vd, setdecl, h_prim3d, n - 2u, n, stride, s1_hot, bytes)) return 0;
    wr32(g + 0x1933F0Cu, F0C + bytes);
    wr32(g + h_w + 0x60u, h_vd);
    wr32(g + h_w + 0x64u, 0);
    gx_zero(g);
    st.gx_direct++;
    return 1;
}
static int cm_run(const cm_var *v, u8 *s, u8 *g, uint32_t E, int idx) {
    sm_tick_sched(); sm_step_log();
    uint32_t list, cnt, flag;
    if (v->args_b) { list = rd32(g + E + 4u); cnt = rd32(g + E + 8u) & 0x3FFFu; flag = rd32(g + E + 12u); }
    else { list = rd32(s + N_EAX); cnt = rd32(g + E + 4u) & 0x3FFFu; flag = rd32(g + E + 8u); }
    if (!cm_elig(s, cnt)) return 0;
    const uint64_t dw_s0 = SPR_NOW(); const int dw_base = 64 + 8 * idx;
    const uint32_t sp0 = E - 0x40u;   /* frames of the guest calls: below the live stack, 16-byte spaced from E */
    double k; memcpy(&k, g + 0x9057C0u, 8);
    if (v->args_b) {
        const int pass2 = rd32(g + 0x1DBE564u) != 0;
        if (cm_dry) cm_ev_plain(pass2 ? 1u : 2u);
        else if (sa2v_chao_mesh == 1 && (g[0x1A55831u] == 1u || rd32(g + 0x25EFE50u) == (pass2 ? 2u : 1u))) cmvc_st.skip_42c++;
        else if (pass2) gcall0(s, g, sp0, 0x5A57DEu, sub_42c170, 0x42C170u, 0);
        else gcall0(s, g, sp0, 0x5A57EEu, sub_42c0a0, 0x42C0A0u, 0);
        const uint32_t cw = rd32(g + W_ADDR);
        int skip_41b = 0;
        if (!cm_dry && sa2v_chao_mesh == 1 && !g[0x174F818u] && cw == cm_hdr_w && cm_hdr_decl[idx] && rd32(g + 0x174F7E8u) == cm_hdr_decl[idx] && rd32(g + 0x174F7E4u) == cm_hdr_cnt[idx] &&
            rd32(g + 0x174F5D0u) == v->w5d0 && rd32(g + 0x174F5D4u) == v->w5d4 && rd32(g + 0x174F5D8u) == v->w5d8 && rd32(g + 0x174F5DCu) == 0u && rd32(g + 0x174F5E0u) == v->w5e0 &&
            !rd32(g + 0x174F5E4u) && !rd32(g + 0x174F5E8u) && !rd32(g + 0x174F5ECu) && !rd32(g + 0x174F5F0u) && !rd32(g + 0x174F5F4u) && !rd32(g + 0x174F5F8u) && !rd32(g + 0x174F5FCu)) {
            skip_41b = 1; cmvc_st.skip_41b++;
        } else {
            cm_header(v, g);
            if (cm_dry) cm_ev_plain(3u); else { gcall0(s, g, sp0, 0x5A585Au, sub_41bad0, 0x41BAD0u, 0); if (cw >= 0x10000u) { if (cw != cm_hdr_w) { cm_hdr_w = cw; cm_hdr_decl[0] = cm_hdr_decl[1] = cm_hdr_decl[2] = 0; } cm_hdr_decl[idx] = rd32(g + 0x174F7E8u); cm_hdr_cnt[idx] = rd32(g + 0x174F7E4u); } }
        }
        (void)skip_41b;
        SPR_ADD(dw_base, SPR_NOW() - dw_s0);
        for (uint32_t pass = pass2 ? 2u : 1u; pass >= 1u; pass--) {
            const uint32_t flag2 = rd32(g + 0x1DBE564u);   /* re-read: the guest reads it for every strip */
            if (cmvc_try(v, s, g, sp0, list, cnt, 1, (int)pass, flag, flag2, k)) continue;
            if (sa2v_chao_smerge && !cm_dry && sa2v_chao_mesh != 2 && cm_smerge_pass(v, s, g, sp0, list, cnt, 1, (int)pass, flag, flag2, k, 0x5A5A3Au, sa2v_chao_smerge) && sa2v_chao_smerge != 2) continue;
            uint32_t lp = list; CEN_BEGIN();
            for (uint32_t c = cnt; c; c--) {
                const int16_t len = (int16_t)rd16z(g + lp); lp += 2u;
                const int neg = len < 0; const uint32_t n = neg ? (uint32_t)(-(int32_t)len) & 0xFFFFu : (uint32_t)len;
                uint32_t key;
                if (flag && !flag2) key = 0u; else if (neg) key = (pass == 1u) ? 2u : 1u; else key = (pass == 1u) ? 1u : 2u;
                if (CM_MUT(2)) key = key ? 3u - key : 0u;
                CEN_STRIP(key, n);
                uint32_t val = 0; for (unsigned i = 0; i < 3; i++) if (rd32(g + 0x174BBD8u + 8u * i) == key) { val = rd32(g + 0x174BBDCu + 8u * i); break; }
                dw_cullhave = 0; const uint64_t dw_t0 = SPR_NOW();
                cm_cull(s, g, sp0, val);
                const uint64_t dw_t1 = SPR_NOW();
                const uint32_t F0C = rd32(g + 0x1933F0Cu), base = rd32(g + 0x1933EF8u);
                if (cm_try_hot_strip(v, g, g + lp, n, F0C, k)) {
                    lp += 2u * v->listw * n;
                    st.strips++; st.verts += n;
                    continue;
                }
                const uint32_t bytes = cm_verts(v, g, g + lp, n, g + base + F0C, rd32(g + 0x1933F18u), rd32(g + 0x1933F1Cu), rd32(g + 0x1933F24u), rd32(g + 0x1933F28u), rd32(g + 0x1933F30u), rd32(g + 0x1933F34u), k);
                wr32(g + 0x1933F0Cu, F0C + bytes); lp += 2u * v->listw * n;
                st.strips++; st.verts += n;
                const uint64_t dw_t2 = SPR_NOW(); dw_have = 0;
                cm_draw_strip(s, g, sp0, n, F0C, 0x5A5A3Au);
                DW_STRIP();
            }
            CEN_END(idx);
        }
        (void)idx;
    } else {
        const uint32_t cw = rd32(g + W_ADDR);
        if (!cm_dry && sa2v_chao_mesh == 1 && !g[0x174F818u] && cw == cm_hdr_w && cm_hdr_decl[idx] && rd32(g + 0x174F7E8u) == cm_hdr_decl[idx] && rd32(g + 0x174F7E4u) == cm_hdr_cnt[idx] &&
            rd32(g + 0x174F5D0u) == v->w5d0 && rd32(g + 0x174F5D4u) == v->w5d4 && rd32(g + 0x174F5D8u) == v->w5d8 && rd32(g + 0x174F5DCu) == 0u && rd32(g + 0x174F5E0u) == v->w5e0 &&
            !rd32(g + 0x174F5E4u) && !rd32(g + 0x174F5E8u) && !rd32(g + 0x174F5ECu) && !rd32(g + 0x174F5F0u) && !rd32(g + 0x174F5F4u) && !rd32(g + 0x174F5F8u) && !rd32(g + 0x174F5FCu)) {
            cmvc_st.skip_41b++;
        } else {
            cm_header(v, g);
            if (cm_dry) cm_ev_plain(3u); else { gcall0(s, g, sp0, 0x5A55AAu, sub_41bad0, 0x41BAD0u, 0); if (cw >= 0x10000u) { if (cw != cm_hdr_w) { cm_hdr_w = cw; cm_hdr_decl[0] = cm_hdr_decl[1] = cm_hdr_decl[2] = 0; } cm_hdr_decl[idx] = rd32(g + 0x174F7E8u); cm_hdr_cnt[idx] = rd32(g + 0x174F7E4u); } }
        }
        SPR_ADD(dw_base, SPR_NOW() - dw_s0);
        uint32_t lp = list; CEN_BEGIN();
        const int smerged = cmvc_try(v, s, g, sp0, list, cnt, 0, 0, flag, 0, k) ||
            (sa2v_chao_smerge && !cm_dry && sa2v_chao_mesh != 2 && cm_smerge_pass(v, s, g, sp0, list, cnt, 0, 0, flag, 0, k, v->va == 0x5A5530u ? 0x5A5746u : 0x5A5FB2u, sa2v_chao_smerge) && sa2v_chao_smerge != 2);
        if (!smerged) for (uint32_t c = cnt; c; c--) {
            const int16_t len = (int16_t)rd16z(g + lp); lp += 2u;
            const int neg = len < 0; const uint32_t n = neg ? (uint32_t)(-(int32_t)len) & 0xFFFFu : (uint32_t)len;
            const uint32_t key = flag ? 0u : (neg ? 2u : 1u);
            CEN_STRIP(key, n);
            uint32_t val = 0; for (unsigned i = 0; i < 3; i++) if (rd32(g + 0x174BBD8u + 8u * i) == key) { val = rd32(g + 0x174BBDCu + 8u * i); break; }
            dw_cullhave = 0; const uint64_t dw_t0 = SPR_NOW();
            cm_cull(s, g, sp0, val);
            const uint64_t dw_t1 = SPR_NOW();
            const uint32_t F0C = rd32(g + 0x1933F0Cu), base = rd32(g + 0x1933EF8u);
            if (cm_try_hot_strip(v, g, g + lp, n, F0C, k)) {
                lp += 2u * v->listw * n;
                st.strips++; st.verts += n;
                continue;
            }
            const uint32_t bytes = cm_verts(v, g, g + lp, n, g + base + F0C, rd32(g + 0x1933F18u), rd32(g + 0x1933F1Cu), rd32(g + 0x1933F24u), rd32(g + 0x1933F28u), rd32(g + 0x1933F30u), rd32(g + 0x1933F34u), k);
            wr32(g + 0x1933F0Cu, F0C + bytes); lp += 2u * v->listw * n;
            st.strips++; st.verts += n;
            const uint64_t dw_t2 = SPR_NOW(); dw_have = 0;
            cm_draw_strip(s, g, sp0, n, F0C, v->va == 0x5A5530u ? 0x5A5746u : 0x5A5FB2u);
            DW_STRIP();
        }
        CEN_END(idx);
    }
    st.calls[idx]++;
#if !defined(__arm__)
    if ((st.calls[0] & 0x3FFFu) == 0x3FFFu && idx == 0) sa2v_chaomesh_dump_host();
#endif
    MARK(v->va);
    wr32(s + N_ESP, E + 4u);   /* plain ret: the arguments stay for the caller's add esp */
    return 1;
}

int sa2v_cmvc_try_direct(void *state, void *memory, uint32_t sp0, int idx,
                         uint32_t list, uint32_t cnt_raw, uint32_t flag) {
    extern int sa2v_d3d9_chao_draw_static(uint32_t k, uint32_t vb_base, uint32_t ib_start,
                                          uint32_t nv, uint32_t prim_count, uint32_t stride,
                                          uint32_t decl_addr, int set_decl) __attribute__((weak));
    if (!&sa2v_d3d9_chao_draw_static || cm_dry || sa2v_chao_mesh != 1 || sa2v_chao_smerge != 1) return 0;
    if ((unsigned)idx >= 3u) return 0;
    sm_tick_sched();
    if (sa2v_chao_smerge != 1) return 0;
    static const cm_var *const cm_vars[3] = { &V_5A57C0, &V_5A5DE0, &V_5A5530 };
    const cm_var *const v = cm_vars[idx];
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t cnt = cnt_raw & 0x3FFFu;
    if (!cm_elig(s, cnt) || cnt > SM_MAXS) return 0;

    if (v->args_b) {
        if (rd32(g + 0x1DBE564u) != 0u) return 0;
        if (!(g[0x1A55831u] == 1u || rd32(g + 0x25EFE50u) == 1u)) return 0;
    }

    const uint32_t cw = rd32(g + W_ADDR);
    if (g[0x174F818u] || cw != cm_hdr_w || !cm_hdr_decl[idx] ||
        rd32(g + 0x174F7E8u) != cm_hdr_decl[idx] || rd32(g + 0x174F7E4u) != cm_hdr_cnt[idx] ||
        rd32(g + 0x174F5D0u) != v->w5d0 || rd32(g + 0x174F5D4u) != v->w5d4 ||
        rd32(g + 0x174F5D8u) != v->w5d8 || rd32(g + 0x174F5DCu) != 0u ||
        rd32(g + 0x174F5E0u) != v->w5e0 ||
        rd32(g + 0x174F5E4u) || rd32(g + 0x174F5E8u) || rd32(g + 0x174F5ECu) ||
        rd32(g + 0x174F5F0u) || rd32(g + 0x174F5F4u) || rd32(g + 0x174F5F8u) || rd32(g + 0x174F5FCu))
        return 0;

    const uint32_t sc = rd32(g + 0x0174B040u) ^ ((uint32_t)rd16z(g + 0x01934BE0u) << 16) ^ (rd32(g + 0x0134046Cu) << 8) ^ 0x5A000000u;
    if (sc != cmvc_scene) return 0;

    const uint32_t F18 = rd32(g + 0x1933F18u), F1C = rd32(g + 0x1933F1Cu);
    const uint32_t F24 = rd32(g + 0x1933F24u), F28 = rd32(g + 0x1933F28u);
    const uint32_t F30 = rd32(g + 0x1933F30u), F34 = rd32(g + 0x1933F34u);
    if (!F18 || (F18 >= 0x1DBD000u && F18 < 0x1DC0000u)) return 0;

    double k; memcpy(&k, g + 0x9057C0u, 8);
    uint64_t kbits; memcpy(&kbits, &k, 8);
    const uint32_t pass = v->args_b ? 1u : 0u;
    const uint32_t kh = cmvc_mix(cmvc_mix(cmvc_mix(v->va ^ list, cnt | (flag << 16) | (pass << 24)), F18 ^ F24), F30 ^ (uint32_t)kbits);
    const uint32_t set = kh & ((CMVC_TAB / CMVC_WAYS) - 1u);
    cmvc_ent *w0 = &cmvc_tab[set * CMVC_WAYS], *e = NULL;
    for (unsigned i = 0; i < CMVC_WAYS; i++) {
        cmvc_ent *c = &w0[i];
        if (c->state == CMVC_READY && c->va == v->va && c->list == list && c->cnt == cnt &&
            c->flag == flag && c->flag2 == 0u && c->pass == pass &&
            c->F18 == F18 && c->F1C == F1C &&
            (!v->nrm || (c->F24 == F24 && c->F28 == F28)) &&
            (!v->col || (c->F30 == F30 && c->F34 == F34)) &&
            c->kbits == kbits) {
            e = c; break;
        }
    }
    if (!e) return 0;

    const uint32_t stamp = rd32(g + 0x0174B03Cu);
    int ok = 1;
    if (__builtin_expect(e->pstamp != stamp, 0)) {
        for (unsigned i = 0; i < e->npr; i++) {
            if (rd32(g + e->pr[i].a) != e->pr[i].w) { ok = 0; cmvc_st.fail_probe++; break; }
        }
        if (ok) e->pstamp = stamp;
    }
    if (ok && (stamp - e->hstamp) >= 120u) {
        uint32_t h2 = 0, nk2[3], tot2 = 0, gk2 = 0;
        if (!cmvc_hash_and_scan(v, g, list, cnt, v->args_b, (int)pass, flag, 0u,
                                F18, F1C, F24, F28, F30, F34, &h2, nk2, &tot2, &gk2) || h2 != e->hash) {
            ok = 0; cmvc_st.fail_hash++;
        } else {
            e->hstamp = stamp;
        }
    }
    if (!ok) {
        if (++e->fails >= 2u) e->state = CMVC_DYN;
        else e->state = CMVC_EMPTY;
        return 0;
    }

    const uint32_t h_decl = cm_hdr_decl[idx], stride = v->stride;
    if (h_decl < 0x10000u || cw < 0x10000u || rd32(g + rd32(g + cw) + 0x54u) != 0x867D60u || rd32(g + h_decl + 0x24u) != stride)
        return 0;
    const uint32_t F0C0 = rd32(g + 0x1933F0Cu);
    if ((uint64_t)F0C0 + e->ob > 0x13F0000u) return 0;
    if (e->has_flip) {
        const uint32_t t2 = rd32(g + 0x174C1ECu);
        if (t2 < 0x10000u) return 0;
        const uint32_t v1 = cm_cullval(g, 1u), v2 = cm_cullval(g, 2u);
        const uint32_t d1 = rd32(g + t2 + 8u * v1 + 4u), d2 = rd32(g + t2 + 8u * v2 + 4u);
        if (!((d1 == 2u && d2 == 3u) || (d1 == 3u && d2 == 2u))) return 0;
        extern sa2v_d3d9 *sa2v_d3d9_nce_dev __attribute__((weak));
        sa2v_d3d9 *d = &sa2v_d3d9_nce_dev ? sa2v_d3d9_nce_dev : NULL;
        if (d && d->st.rs[52]) return 0;
    }
    const uint32_t h_vd = rd32(g + h_decl + 0x1Cu);
    const int setdecl = !(g[cw + 0x374u] && rd32(g + cw + 0x60u) == h_vd);
    cm_cull(s, g, sp0, cm_cullval(g, e->gkey));
    if (!sa2v_d3d9_chao_draw_static(e->blk, e->vb_base, e->ib_start, e->nv, e->ntri, stride, h_vd, setdecl)) {
        cmvc_st.fail_draw++;
        return 0;
    }
    wr32(g + 0x1933F0Cu, F0C0 + e->ob);
    wr32(g + cw + 0x60u, h_vd);
    wr32(g + cw + 0x64u, 0u);
    gx_zero(g);
    if (v->args_b) cmvc_st.skip_42c++;
    cmvc_st.skip_41b++; cmvc_st.calls++; cmvc_st.served++;
    st.gx_direct++; st.strips += cnt; st.verts += e->orig_verts; st.calls[idx]++;
    sm_step_log();
    return 1;
}

/* ------------------------------------------------------------------------------------------------ verify (chao_mesh=2)
 * Per drawer call, on the live data: (1) the native runs with its callees faked (0x41BAD0, 0x42C170 / 0x42C0A0, the SetState wrapper, GX_End are
 * RECORDED, not executed; GX_End's effect (the six globals zeroed) is applied), (2) the guest state is put back and the translated copy
 * (cmt_X: the translated body with its callees renamed cmc_X and its indirect calls routed to __remill_function_cmic) runs against the same fakes,
 * (3) the two event logs (callee, arguments, the pending-primitive globals, a hash of the vertex bytes at every GX_End), the UP buffer bytes, the
 * globals and tables the drawer writes, the callee-saved registers and ESP are compared, (4) the state is put back once more and the native runs
 * for real, its GX_End done by the ORIGINAL chain with the direct derivation checked against what the front end received (cm_gx_verify_end).
 * The game continues with the native's result either way. CHAOMESH counts: runs, mismatches (first causes are logged), skipped. */
enum { EV_C170 = 1, EV_C0A0 = 2, EV_BAD = 3, EV_CULL = 4, EV_GX = 5 };
typedef struct { uint32_t k, a, b, c, d, e, f, h; } cm_ev;
#define CM_EVN 1024
static cm_ev cm_evs[2][CM_EVN]; static unsigned cm_evn[2], cm_ev_over;
#define CM_UPMAX 0x10000u   /* verify: largest UP-buffer span of one drawer call that is copied and checked (3 copies; Vita heap is small) */
static u8 *cm_gg;   /* the guest memory of the verify in flight */
static uint32_t cm_fnv(const u8 *p, uint32_t n) { uint32_t h = 2166136261u; for (uint32_t i = 0; i < n; i++) { h ^= p[i]; h *= 16777619u; } return h; }
static void cm_ev_add(uint32_t k, uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t e, uint32_t f, uint32_t h) {
    const int L = cm_dry - 1;
    if (cm_evn[L] >= CM_EVN) { cm_ev_over++; return; }
    cm_ev *x = &cm_evs[L][cm_evn[L]++]; x->k = k; x->a = a; x->b = b; x->c = c; x->d = d; x->e = e; x->f = f; x->h = h;
}
static void cm_ev_plain(uint32_t kind) { cm_ev_add(kind, 0, 0, 0, 0, 0, 0, kind == EV_BAD ? cm_fnv(cm_gg + 0x174F5D0u, 0x30u) : 0u); }
static void cm_ev_cull(uint32_t state, uint32_t value, uint32_t w) { cm_ev_add(EV_CULL, state, value, w, 0, 0, 0, 0); }
static void cm_ev_gx(u8 *g) {
    const uint32_t n = rd32(g + 0x1933F04u);
    const uint32_t len = n * cm_dry_stride, off = rd32(g + 0x1933F08u);
    cm_ev_add(EV_GX, rd32(g + 0x1933EFCu), n, off, rd32(g + 0x1933F10u), rd32(g + 0x1933F14u), rd32(g + 0x1933F0Cu),
              (n && len < 0x100000u) ? cm_fnv(g + rd32(g + 0x1933EF8u) + off, len) : 0u);
    if (n) gx_zero(g);   /* the effect of the real GX_End */
}
/* the fakes the translated copy calls */
void *cmc_41bad0(void *s, uint32_t pc, void *g) { (void)pc; cm_ev_plain(EV_BAD); wr32((u8 *)s + N_ESP, rd32((u8 *)s + N_ESP) + 4u); return g; }
void *cmc_42c170(void *s, uint32_t pc, void *g) { (void)pc; cm_ev_plain(EV_C170); wr32((u8 *)s + N_ESP, rd32((u8 *)s + N_ESP) + 4u); return g; }
void *cmc_42c0a0(void *s, uint32_t pc, void *g) { (void)pc; cm_ev_plain(EV_C0A0); wr32((u8 *)s + N_ESP, rd32((u8 *)s + N_ESP) + 4u); return g; }
void *cmc_41c070(void *s, uint32_t pc, void *g) { (void)pc; cm_ev_gx((u8 *)g); wr32((u8 *)s + N_ESP, rd32((u8 *)s + N_ESP) + 4u); return g; }
static uint32_t cm_bad_icall;
void *__remill_function_call(void *, uint32_t, void *);
void *__remill_function_cmic(void *s, uint32_t pc, void *g) {
    u8 *st_ = (u8 *)s, *gg = (u8 *)g; const uint32_t esp = rd32(st_ + N_ESP);
    if (pc == 0x869070u) { cm_ev_cull(rd32(gg + esp + 4u), rd32(gg + esp + 8u), rd32(st_ + N_ECX)); wr32(st_ + N_ESP, esp + 12u); return g; }
    cm_bad_icall++;   /* an indirect call the drawers do not make: recorded as a mismatch, not executed */
    wr32(st_ + N_ESP, esp + 4u);
    return g;
}
/* snapshot windows */
typedef struct { uint32_t addr, len; } cm_win;
#define CM_STACK_BELOW 0x400u
#define CM_STK (CM_STACK_BELOW + 0x20u)   /* the window [E - 0x400, E + 0x20): the drawers count down in their own argument slots */
static void cm_fault_note(const char *what, uint32_t a, uint32_t b) { if (st.v_bad <= 12) NATLOG("CHAOMESH MISMATCH %s %08x %08x", what, a, b); }
/* total vertex bytes of a strip list (bounded), 0 = not verifiable */
static uint32_t cm_list_bytes(const cm_var *v, const u8 *g, uint32_t lp, uint32_t cnt) {
    uint32_t total = 0;
    for (uint32_t c = 0; c < cnt; c++) {
        const int16_t len = (int16_t)rd16z(g + lp); lp += 2u;
        const uint32_t n = len < 0 ? (uint32_t)(-(int32_t)len) & 0xFFFFu : (uint32_t)len;
        total += n * v->stride; lp += 2u * v->listw * n;
        if (total > 0x40000u) return 0;
    }
    return total;
}
static int cm_verify_entry(const cm_var *v, gfn *cmt, u8 *s, u8 *g, uint32_t E, int idx) {
    uint32_t list, cnt;
    if (v->args_b) { list = rd32(g + E + 4u); cnt = rd32(g + E + 8u) & 0x3FFFu; }
    else { list = rd32(s + N_EAX); cnt = rd32(g + E + 4u) & 0x3FFFu; }
    if (!cm_elig(s, cnt)) return 0;
    const uint32_t ubase = rd32(g + 0x1933EF8u) + rd32(g + 0x1933F0Cu), ubytes = cm_list_bytes(v, g, list, cnt) * (v->args_b && rd32(g + 0x1DBE564u) ? 2u : 1u);
    if (!ubytes || ubytes > CM_UPMAX) { st.v_skip++; st.v_skip_big++; return -1; }   /* only whole drawer calls are checked: a call that does not fit is not checked at all */
    if (2u + 2u * cnt * (v->args_b && rd32(g + 0x1DBE564u) ? 2u : 1u) > CM_EVN) { st.v_skip++; st.v_skip_ev++; return -1; }   /* its event log would not fit */
    static u8 S0[CM_SB], S1[CM_SB], S2[CM_SB];
    static u8 *stk0, *stk1, *stk2, *up0, *up1, *up2;
    static int vbuf_failed;
    /* ONE allocation for all six scratch buffers, tried once. The Vita's newlib heap is 4 MB in total (main.c _newlib_heap_size_user) and ~2.5 MB of it is
     * in use, so the old 3 x 512 KB UP copies (1.5 MB) failed there; the failure left stk0 set and up0 NULL, and the NEXT call copied into NULL (crash in
     * memcpy, evidence/chaomesh-1106-0021). Now a failed allocation is remembered and every later call skips cleanly (counted). */
    if (vbuf_failed) { st.v_skip++; st.v_skip_alloc++; return -1; }
    if (!up0) {
        u8 *blk = CM_MUT(8) ? NULL : malloc((size_t)CM_STK * 3u + (size_t)CM_UPMAX * 3u);   /* host mutant 8: the allocation fails (the Vita case) */
        if (!blk) { vbuf_failed = 1; st.v_skip++; st.v_skip_alloc++; NATLOG("CHAOMESH verify: scratch allocation of %u bytes failed, verify skips every call", (unsigned)(CM_STK * 3u + CM_UPMAX * 3u)); return -1; }
        stk0 = blk; stk1 = stk0 + CM_STK; stk2 = stk1 + CM_STK; up0 = stk2 + CM_STK; up1 = up0 + CM_UPMAX; up2 = up1 + CM_UPMAX;
    }
    static const cm_win GW[] = { { 0x1933EF8u, 0x60u }, { 0x174F5D0u, 0x30u }, { 0x174F818u, 4u }, { 0x1DBE564u, 4u } };
    static u8 gl0[sizeof GW / sizeof GW[0]][0x60], gl1[sizeof GW / sizeof GW[0]][0x60], gl2[sizeof GW / sizeof GW[0]][0x60];
    const unsigned NGW = sizeof GW / sizeof GW[0];
    cm_gg = g; cm_dry_stride = v->stride;
    memcpy(S0, s, CM_SB); memcpy(stk0, g + E - CM_STACK_BELOW, CM_STK); memcpy(up0, g + ubase, ubytes);
    for (unsigned i = 0; i < NGW; i++) memcpy(gl0[i], g + GW[i].addr, GW[i].len);
    st.v_runs++;
    /* phase 1: the native, fake callees */
    cm_ev_over = 0;
    cm_dry = 1; cm_evn[0] = 0; cm_run(v, s, g, E, idx); cm_dry = 0;
    memcpy(S1, s, CM_SB); memcpy(stk1, g + E - CM_STACK_BELOW, CM_STK); memcpy(up1, g + ubase, ubytes);
    for (unsigned i = 0; i < NGW; i++) memcpy(gl1[i], g + GW[i].addr, GW[i].len);
    memcpy(s, S0, CM_SB); memcpy(g + E - CM_STACK_BELOW, stk0, CM_STK); memcpy(g + ubase, up0, ubytes);
    for (unsigned i = 0; i < NGW; i++) memcpy(g + GW[i].addr, gl0[i], GW[i].len);
    /* phase 2: the translated copy against the same fakes */
    cm_dry = 2; cm_evn[1] = 0; cm_bad_icall = 0; cmt(s, v->va, g); cm_dry = 0;
    memcpy(S2, s, CM_SB); memcpy(stk2, g + E - CM_STACK_BELOW, CM_STK); memcpy(up2, g + ubase, ubytes);
    for (unsigned i = 0; i < NGW; i++) memcpy(gl2[i], g + GW[i].addr, GW[i].len);
    (void)stk1; (void)stk2;
    int bad = 0;
    if (cm_ev_over) { bad = 1; st.v_bad++; cm_fault_note("event log overflow", (uint32_t)cm_ev_over, 0); cm_ev_over = 0; }
    else if (cm_evn[0] != cm_evn[1] || cm_bad_icall) { bad = 1; st.v_bad++; cm_fault_note("event count", cm_evn[0], cm_evn[1]); }
    else for (unsigned i = 0; i < cm_evn[0] && !bad; i++) if (memcmp(&cm_evs[0][i], &cm_evs[1][i], sizeof(cm_ev))) {
        bad = 1; st.v_bad++; cm_fault_note("event", i, cm_evs[0][i].k); cm_fault_note("  native", cm_evs[0][i].a ^ cm_evs[0][i].b, cm_evs[0][i].h); cm_fault_note("  trans ", cm_evs[1][i].a ^ cm_evs[1][i].b, cm_evs[1][i].h);
    }
    if (!bad && memcmp(up1, up2, ubytes)) { bad = 1; st.v_bad++; uint32_t o = 0; while (up1[o] == up2[o]) o++; cm_fault_note("vertex bytes", o, ubytes); }
    for (unsigned i = 0; i < NGW && !bad; i++) if (memcmp(gl1[i], gl2[i], GW[i].len)) { bad = 1; st.v_bad++; cm_fault_note("global", GW[i].addr, 0); }
    if (!bad) {
        static const unsigned RG[] = { N_EBX, N_EBP, N_ESI, N_EDI, N_ESP };
        for (unsigned i = 0; i < sizeof RG / sizeof RG[0]; i++) if (rd32(S1 + RG[i]) != rd32(S2 + RG[i])) { bad = 1; st.v_bad++; cm_fault_note("register", RG[i], rd32(S2 + RG[i])); }
    }
    /* the real run: state back, native with the original GX_End chain checked */
    memcpy(s, S0, CM_SB); memcpy(g + E - CM_STACK_BELOW, stk0, CM_STK); memcpy(g + ubase, up0, ubytes);
    for (unsigned i = 0; i < NGW; i++) memcpy(g + GW[i].addr, gl0[i], GW[i].len);
    return cm_run(v, s, g, E, idx);
}
/* V2: the direct GX_End derivation against the original chain: the arguments the front end received, the wrapper fields, the globals */
static int cm_gx_verify_end(u8 *s, u8 *g, uint32_t sp0, uint32_t ret) {
    gx_args a; const int ok = rd32(g + 0x1933F04u) != 0 && cm_gx_args(g, &a);
    memset((void *)&sa2v_fe_cap, 0, sizeof sa2v_fe_cap); sa2v_fe_cap.on = 1;
    gcall0(s, g, sp0, ret, sub_41c070, 0x41C070u, 0);
    sa2v_fe_cap.on = 0;
    st.gv_calls++;
    if (!ok) { if (rd32(g + 0x1933F04u) != 0) st.gv_nogx++; return 1; }
    int bad = 0;
    if (sa2v_fe_cap.n_dp != 1 || sa2v_fe_cap.dp[0] != a.prim3d || sa2v_fe_cap.dp[1] != a.count || sa2v_fe_cap.dp[2] != a.ptr || sa2v_fe_cap.dp[3] != a.stride) bad |= 1;
    if (a.setdecl ? (sa2v_fe_cap.n_vd != 1 || sa2v_fe_cap.vd != a.vd) : sa2v_fe_cap.n_vd != 0) bad |= 2;
    if (sa2v_fe_cap.n_sv != 1 || sa2v_fe_cap.sv[0] | sa2v_fe_cap.sv[1] | sa2v_fe_cap.sv[2] | sa2v_fe_cap.sv[3]) bad |= 4;
    if (rd32(g + a.w + 0x60u) != a.vd || rd32(g + a.w + 0x64u) != 0) bad |= 8;
    if (rd32(g + 0x1933EFCu) | rd32(g + 0x1933F00u) | rd32(g + 0x1933F04u) | rd32(g + 0x1933F08u) | rd32(g + 0x1933F10u) | rd32(g + 0x1933F14u)) bad |= 16;
    if (bad) { st.gv_bad++; if (st.gv_bad <= 8) NATLOG("CHAOMESH GX MISMATCH mask %x dp %u %u %x %u (derived %u %u %x %u) vd %u/%x (derived %d %x)", bad, sa2v_fe_cap.dp[0], sa2v_fe_cap.dp[1], sa2v_fe_cap.dp[2], sa2v_fe_cap.dp[3], a.prim3d, a.count, a.ptr, a.stride, sa2v_fe_cap.n_vd, sa2v_fe_cap.vd, (int)a.setdecl, a.vd); }
    return 1;
}
/* chao_mesh_gx=2: the shared entry, same check (the original chain draws) */
int sa2v_chaomesh_gx_verify(void *state, void *memory, gfn *orig) {
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    gx_args a; const int ok = rd32(g + 0x1933F04u) != 0 && cm_gx_args(g, &a);
    memset((void *)&sa2v_fe_cap, 0, sizeof sa2v_fe_cap); sa2v_fe_cap.on = 1;
    orig(state, 0x41C070u, memory);
    sa2v_fe_cap.on = 0;
    st.gv_calls++;
#if !defined(__arm__)
    if ((st.gv_calls & 0x3FFFFu) == 0) sa2v_chaomesh_dump_host();
#endif
    if (!ok) { if (rd32(g + 0x1933F04u) != 0) st.gv_nogx++; return 1; }
    int bad = 0;
    if (sa2v_fe_cap.n_dp != 1 || sa2v_fe_cap.dp[0] != a.prim3d || sa2v_fe_cap.dp[1] != a.count || sa2v_fe_cap.dp[2] != a.ptr || sa2v_fe_cap.dp[3] != a.stride) bad |= 1;
    if (a.setdecl ? (sa2v_fe_cap.n_vd != 1 || sa2v_fe_cap.vd != a.vd) : sa2v_fe_cap.n_vd != 0) bad |= 2;
    if (sa2v_fe_cap.n_sv != 1 || sa2v_fe_cap.sv[0] | sa2v_fe_cap.sv[1] | sa2v_fe_cap.sv[2] | sa2v_fe_cap.sv[3]) bad |= 4;
    if (rd32(g + a.w + 0x60u) != a.vd || rd32(g + a.w + 0x64u) != 0) bad |= 8;
    if (bad) { st.gv_bad++; if (st.gv_bad <= 8) NATLOG("CHAOMESH GX MISMATCH (shared) mask %x", bad); }
    (void)s; return 1;
}

#define CM_ENTRY(x, V, I) \
    void *sub_##x(void *state, uint32_t pc, void *memory) { \
        if (!sa2v_chao_mesh || pc != 0x##x##u) return tsx_##x(state, pc, memory); \
        u8 *s = (u8 *)state, *g = (u8 *)memory; MARK(0x##x##u); \
        if (sa2v_chao_mesh == 2) { const int r_ = cm_verify_entry(&V, cmt_##x, s, g, rd32(s + N_ESP), I); if (r_ > 0) return memory; return tsx_##x(state, pc, memory); } \
        if (cm_run(&V, s, g, rd32(s + N_ESP), I)) return memory; \
        return tsx_##x(state, pc, memory); \
    }
CM_ENTRY(5a57c0, V_5A57C0, 0)
CM_ENTRY(5a5de0, V_5A5DE0, 1)
CM_ENTRY(5a5530, V_5A5530, 2)

void sa2v_chaomesh_dump(void (*out)(const char *));
#if !defined(__arm__)
static void cm_out(const char *l);
static void sa2v_chaomesh_dump_host(void) { sa2v_chaomesh_dump(cm_out); }
static void cm_dump_tick(void) { sa2v_chaomesh_dump_host(); }
#endif
void sa2v_chaomesh_dump(void (*out)(const char *)) {
    sa2v_d3dw_dump(out);   /* NE d3dw line (run.cfg ne_d3dw=1|2; sa2v_d3dw.c) */
    if (sa2v_chao_smerge) { char l_[420];
        snprintf(l_, sizeof l_, "CHAOSM key %d: merged passes %llu groups %llu strips %llu absorbed %llu parity flips %llu extra stitch vertices %llu | refused short %llu big %llu table %llu stencil %llu cap %llu keys %llu vscratch %llu | verify passes %llu triangles %llu mismatches %llu",
            sa2v_chao_smerge, (unsigned long long)sm.passes, (unsigned long long)sm.groups, (unsigned long long)sm.strips, (unsigned long long)sm.absorbed, (unsigned long long)sm.flips, (unsigned long long)sm.extra_verts,
            (unsigned long long)sm.ref[SMR_SHORT], (unsigned long long)sm.ref[SMR_BIG], (unsigned long long)sm.ref[SMR_TABLE], (unsigned long long)sm.ref[SMR_STENCIL], (unsigned long long)sm.ref[SMR_CAP], (unsigned long long)sm.ref[SMR_KEYS], (unsigned long long)sm.ref[SMR_VBIG],
            (unsigned long long)sm.v_runs, (unsigned long long)sm.v_tris, (unsigned long long)sm.v_bad); out(l_); }
    if (cmvc_st.calls) { char l_[420];
        snprintf(l_, sizeof l_, "CHAOVC calls %llu served %llu built %llu dyn %llu prob %llu | fail probe %llu hash %llu arena %llu draw %llu | vtx %llu tri %llu blks %u resets %llu | skip 42c0a0 %llu 41bad0 %llu",
            (unsigned long long)cmvc_st.calls, (unsigned long long)cmvc_st.served, (unsigned long long)cmvc_st.built, (unsigned long long)cmvc_st.dyn, (unsigned long long)cmvc_st.prob,
            (unsigned long long)cmvc_st.fail_probe, (unsigned long long)cmvc_st.fail_hash, (unsigned long long)cmvc_st.fail_arena, (unsigned long long)cmvc_st.fail_draw,
            (unsigned long long)cmvc_st.vtx_tot, (unsigned long long)cmvc_st.tri_tot, cmvc_cur + (cmvc_blk[cmvc_cur < CMVC_NBLK ? cmvc_cur : CMVC_NBLK - 1u].made ? 1u : 0u),
            (unsigned long long)cmvc_st.resets, (unsigned long long)cmvc_st.skip_42c, (unsigned long long)cmvc_st.skip_41b); out(l_); }
#if !defined(__arm__)
    if (cen.groups) { char l_[480];
        snprintf(l_, sizeof l_, "CHAOCEN groups(call x pass) %llu strips %llu runs(same-cull) %llu vertices %llu flips %llu single-strip groups %llu | per drawer 57c0/5de0/5530: groups %llu/%llu/%llu strips %llu/%llu/%llu runs %llu/%llu/%llu",
            (unsigned long long)cen.groups, (unsigned long long)cen.strips, (unsigned long long)cen.runs, (unsigned long long)cen.verts, (unsigned long long)cen.flips, (unsigned long long)cen.single_groups,
            (unsigned long long)cen.by_drawer_groups[0], (unsigned long long)cen.by_drawer_groups[1], (unsigned long long)cen.by_drawer_groups[2], (unsigned long long)cen.by_drawer_strips[0], (unsigned long long)cen.by_drawer_strips[1], (unsigned long long)cen.by_drawer_strips[2],
            (unsigned long long)cen.by_drawer_runs[0], (unsigned long long)cen.by_drawer_runs[1], (unsigned long long)cen.by_drawer_runs[2]); out(l_);
        snprintf(l_, sizeof l_, "CHAOCEN keys none/normal/reversed %llu/%llu/%llu | extra vertices: whole-call merge %llu, same-cull-runs merge %llu | strips-per-group hist(1..11+): %llu %llu %llu %llu %llu %llu %llu %llu %llu %llu %llu | runs-per-group hist: %llu %llu %llu %llu %llu %llu",
            (unsigned long long)cen.bykey[0], (unsigned long long)cen.bykey[1], (unsigned long long)cen.bykey[2], (unsigned long long)cen.odd_join, (unsigned long long)cen.hist[0],
            (unsigned long long)cen.hist[1], (unsigned long long)cen.hist[2], (unsigned long long)cen.hist[3], (unsigned long long)cen.hist[4], (unsigned long long)cen.hist[5], (unsigned long long)cen.hist[6], (unsigned long long)cen.hist[7], (unsigned long long)cen.hist[8], (unsigned long long)cen.hist[9], (unsigned long long)cen.hist[10], (unsigned long long)cen.hist[11],
            (unsigned long long)cen.rhist[1], (unsigned long long)cen.rhist[2], (unsigned long long)cen.rhist[3], (unsigned long long)cen.rhist[4], (unsigned long long)cen.rhist[5], (unsigned long long)cen.rhist[6]); out(l_); }
#endif
    if (!sa2v_chao_mesh && !sa2v_chao_mesh_gx && !sa2v_chao_mesh_wr) return;
    char b[480];
    snprintf(b, sizeof b, "CHAOMESH mode %d gx %d: calls 57c0 %llu 5de0 %llu 5530 %llu, strips %llu verts %llu, cull hit %llu miss %llu (direct COM %llu), GX_End direct %llu guest %llu (no COM %llu), "
             "bail cw %llu zero %llu | shared GX_End calls %llu direct %llu guest %llu | verify runs %llu mismatches %llu skipped %llu, gx checks %llu mismatches %llu (not derivable %llu)", sa2v_chao_mesh, sa2v_chao_mesh_gx,
             (unsigned long long)st.calls[0], (unsigned long long)st.calls[1], (unsigned long long)st.calls[2], (unsigned long long)st.strips, (unsigned long long)st.verts,
             (unsigned long long)st.cull_hit, (unsigned long long)st.cull_miss, (unsigned long long)st.cull_com, (unsigned long long)st.gx_direct, (unsigned long long)st.gx_guest,
             (unsigned long long)st.gx_nocom, (unsigned long long)st.bail_cw, (unsigned long long)st.bail_zero, (unsigned long long)st.gxs_calls, (unsigned long long)st.gxs_direct, (unsigned long long)st.gxs_guest,
             (unsigned long long)st.v_runs, (unsigned long long)st.v_bad, (unsigned long long)st.v_skip, (unsigned long long)st.gv_calls, (unsigned long long)st.gv_bad, (unsigned long long)st.gv_nogx);
    out(b);
    if (sa2v_chao_mesh == 2) {
        snprintf(b, sizeof b, "CHAOMESH verify skips (calls not checked): too big for the scratch %llu, event log too small %llu, scratch allocation failed %llu (of %llu skipped in all)",
                 (unsigned long long)st.v_skip_big, (unsigned long long)st.v_skip_ev, (unsigned long long)st.v_skip_alloc, (unsigned long long)st.v_skip);
        out(b);
    }
    if (sa2v_chao_mesh_wr) {
        snprintf(b, sizeof b, "CHAOMESH WR mode %d: 866de0 %llu/%llu(d%llu) 866e30 %llu/%llu(d%llu) 866e80 %llu/%llu(d%llu) 869070 %llu/%llu (skipped/calls); verify ok %llu mismatches %llu", sa2v_chao_mesh_wr,
                 (unsigned long long)wr.skipped[0], (unsigned long long)wr.calls[0], (unsigned long long)wr.direct[0],
                 (unsigned long long)wr.skipped[1], (unsigned long long)wr.calls[1], (unsigned long long)wr.direct[1],
                 (unsigned long long)wr.skipped[2], (unsigned long long)wr.calls[2], (unsigned long long)wr.direct[2],
                 (unsigned long long)wr.skipped[3], (unsigned long long)wr.calls[3], (unsigned long long)wr.v_ok, (unsigned long long)wr.v_bad);
        out(b);
    }
    if (s536.calls || s536.fast_calls || s536.fb || cui.batches || cui.fast_batches || cui.snap_batches || cui.fb || cui97.batches || cui97.fast_batches || cui97.fb || sp2d.primed || sp2d.fast || sp2d.fb) {
        snprintf(b, sizeof b, "CHAOTEXT 536be0: %llu primed + %llu fast (%llu glyphs) fb %llu | CHAOUI 558ca0: %llu quads in %llu primed + %llu fast + %llu snap (fb %llu) | 559720: %llu quads in %llu primed + %llu fast (fb %llu) | SP2D 77d0b0: %llu primed + %llu fast (%llu consec, %llu in %llu batches) fb %llu",
                 (unsigned long long)s536.calls, (unsigned long long)s536.fast_calls, (unsigned long long)s536.glyphs, (unsigned long long)s536.fb,
                 (unsigned long long)cui.quads, (unsigned long long)cui.batches, (unsigned long long)cui.fast_batches, (unsigned long long)cui.snap_batches, (unsigned long long)cui.fb,
                 (unsigned long long)cui97.quads, (unsigned long long)cui97.batches, (unsigned long long)cui97.fast_batches, (unsigned long long)cui97.fb,
                 (unsigned long long)sp2d.primed, (unsigned long long)sp2d.fast, (unsigned long long)sp2d.consec, (unsigned long long)sp2d.batched, (unsigned long long)sp2d.batches, (unsigned long long)sp2d.fb);
        out(b);
    }
}
#if defined(__vita__)
void *__real_sub_536be0(void *state, uint32_t pc, void *memory);
void *__real_sub_558ca0(void *state, uint32_t pc, void *memory);
void *__real_sub_559720(void *state, uint32_t pc, void *memory);
void *__real_sub_5928a0(void *state, uint32_t pc, void *memory);
void *__real_sub_591880(void *state, uint32_t pc, void *memory);
void *__real_sub_77d0b0(void *state, uint32_t pc, void *memory);
void *__real_sub_572450(void *state, uint32_t pc, void *memory);
void *__real_sub_571fd0(void *state, uint32_t pc, void *memory);
void *__real_sub_570450(void *state, uint32_t pc, void *memory);
void *__real_sub_572ff0(void *state, uint32_t pc, void *memory);
void *__real_sub_56fd90(void *state, uint32_t pc, void *memory);
void *__real_sub_56fed0(void *state, uint32_t pc, void *memory);
void *__real_sub_5980e0(void *state, uint32_t pc, void *memory);
void *__real_sub_597570(void *state, uint32_t pc, void *memory);
void *sub_41b1f0(void *state, uint32_t pc, void *memory);

static inline double cui_ldd(const u8 *p) { double v; memcpy(&v, p, 8); return v; }
static inline float  cui_ldf(const u8 *p) { float  v; memcpy(&v, p, 4); return v; }

static inline void cui_mark_w_dirty(u8 *g, uint32_t vd) {
    (void)vd;
    const uint32_t w = rd32(g + W_ADDR);
    if (w >= 0x10000u && w < 0x0BF00000u) {
        wr32(g + w + 0x60u, 0u);
        wr32(g + w + 0x64u, 0u);
        wr32(g + w + 0xF8u, 0xFFFFFFFFu);   /* force next SetTexture(0) (0x868354) */
        wr32(g + w + 0x2F8u, 0u);           /* force next SetVertexShader / SetPixelShader (0x86708d..0x867194) */
        wr32(g + w + 0x2FCu, 0u);
        const uint32_t sh = rd32(g + w + 0x5Cu);
        if (sh >= 0x10000u && sh < 0x0BF00000u) {
            wr32(g + sh + 0x00u, 0u);
            wr32(g + sh + 0x04u, 0u);
        }
        if (g[w + 0x374u]) memset(g + w + 0x35Cu, 1, 24);
    }
}
static void cui97_flush(void *state, void *memory) {
    if (!cui97.n) return;
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t n = cui97.n;
    extern int sa2v_d3d9_cui_snap_restore(int slot, uint32_t gen, uint8_t *g, uint32_t col, int set_col) __attribute__((weak));
    extern int sa2v_d3d9_up_trilist(const uint8_t *vtx, uint32_t ntris, uint32_t stride, uint32_t decl_addr) __attribute__((weak));
    extern uint32_t sa2v_d3d9_cui_epoch(void) __attribute__((weak));
    extern uint32_t sa2v_d3d9_cui_vpkey(void) __attribute__((weak));
    /* Jast 2026-12-22 item 14 (Chao Race stamina bar empty): in Chao Race (level 90, area 4) route 2D HUD through
     * m_DrawPrimitiveUP -> sa2v_hud_chao instead of up_trilist so frame, text and stamina fill align together. */
    const int race_hud = (rd32(g + 0x0174B040u) == 5u && rd16s(g + 0x01934B70u) == 90 && rd32(g + 0x0134046Cu) == 4u);
    if (!race_hud && &sa2v_d3d9_cui_snap_restore && &sa2v_d3d9_up_trilist && &sa2v_d3d9_cui_epoch && &sa2v_d3d9_cui_vpkey) {
        const uint32_t cur_gen = sa2v_d3d9_cui_epoch(), cur_vpk = sa2v_d3d9_cui_vpkey();
        for (int k = 0; k < 2; k++) {
            if (cui97.sn[k].valid && cui97.sn[k].gen == cur_gen && cui97.sn[k].vpk == cur_vpk && cui97.sn[k].fov == cui.fov_key &&
                cui97.sn[k].blend == cui97.blend && cui97.sn[k].opaque == cui97.opaque) {
                if (sa2v_d3d9_cui_snap_restore(12 + k, cur_gen, g, 0u, 0) &&
                    sa2v_d3d9_up_trilist((const uint8_t *)cui97_vbuf, n * 2u, 16u, cui97.sn[k].vd)) {
                    cui_mark_w_dirty(g, cui97.sn[k].vd);
                    cui97.fast_batches++;
                    cui97.quads += n;
                    cui97.n = 0u;
                    return;
                }
                cui97.sn[k].valid = 0u;
                break;
            }
        }
    }
    const uint32_t sv_esp = rd32(s + N_ESP), sv_eax = rd32(s + N_EAX), sv_ecx = rd32(s + N_ECX), sv_edx = rd32(s + N_EDX);
    const uint32_t sv_bld = rd32(g + 0x01AED260u);
    wr32(g + 0x01AED260u, cui97.blend);
    const uint32_t sp1 = sv_esp - 0x40u;
    wr32(g + sp1, 0x00536930u);
    memcpy(g + sp1 + 4u, cui97.q_args[0], 24);
    cui97.fired = 0;
    cui97.armed = 1;
    wr32(s + N_ESP, sp1);
    __real_sub_559720(state, 0x00559720u, memory);
    cui97.armed = 0;
    if (!cui97.fired) {
        for (uint32_t k = 1u; k < n; k++) {
            wr32(g + sp1, 0x00536930u);
            memcpy(g + sp1 + 4u, cui97.q_args[k], 24);
            wr32(s + N_ESP, sp1);
            __real_sub_559720(state, 0x00559720u, memory);
        }
    }
    wr32(g + 0x01AED260u, sv_bld);
    wr32(s + N_ESP, sv_esp); wr32(s + N_EAX, sv_eax); wr32(s + N_ECX, sv_ecx); wr32(s + N_EDX, sv_edx);
    cui97.n = 0u;
}
static void cui_flush(void *state, void *memory) {
    if (cui97.n) cui97_flush(state, memory);
    if (!cui.n) return;
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t n = cui.n;
    extern int sa2v_d3d9_up_trilist(const uint8_t *vtx, uint32_t ntris, uint32_t stride, uint32_t decl_addr) __attribute__((weak));
    extern int sa2v_d3d9_cui_color(uint8_t *g, uint32_t col) __attribute__((weak));
    extern int sa2v_d3d9_cui_snap_restore(int slot, uint32_t gen, uint8_t *g, uint32_t col, int set_col) __attribute__((weak));
    extern uint32_t sa2v_d3d9_nce_draw_count(void) __attribute__((weak));
    extern uint32_t sa2v_d3d9_cui_epoch(void) __attribute__((weak));
    extern uint32_t sa2v_d3d9_cui_vpkey(void) __attribute__((weak));
    /* Zero-guest-call fast path (consecutive color-only or 12-slot cross-frame targeted-invalidation snapshot restore) */
    const int race_hud = (rd32(g + 0x0174B040u) == 5u && rd16s(g + 0x01934B70u) == 90 && rd32(g + 0x0134046Cu) == 4u);
    if (!race_hud && &sa2v_d3d9_up_trilist && &sa2v_d3d9_cui_color && &sa2v_d3d9_nce_draw_count) {
        if (cui.primed && memcmp(&cui.param[1], &cui.last_param[1], 32) == 0 &&
            cui.blend == cui.last_blend && cui.depth == cui.last_depth && cui.a7a4 == cui.last_a7a4 &&
            sa2v_d3d9_nce_draw_count() == cui.last_draws) {
            if (cui.color == cui.last_color || sa2v_d3d9_cui_color(g, cui.color)) {
                if (sa2v_d3d9_up_trilist((const uint8_t *)cui_vbuf, n * 2u, 20u, cui.last_vd)) {
                    cui.last_draws = sa2v_d3d9_nce_draw_count();
                    cui.last_color = cui.color;
                    cui.fast_batches++;
                    cui.quads += n;
                    cui.n = 0u;
                    return;
                }
            }
            cui.primed = 0;
        } else if (&sa2v_d3d9_cui_snap_restore && &sa2v_d3d9_cui_epoch && &sa2v_d3d9_cui_vpkey) {
            const uint32_t cur_gen = sa2v_d3d9_cui_epoch(), cur_vpk = sa2v_d3d9_cui_vpkey();
            for (int k = 0; k < (int)CUI_SNAP_N; k++) {
                if (cui.sn[k].valid && cui.sn[k].gen == cur_gen && cui.sn[k].vpk == cur_vpk && cui.sn[k].fov == cui.fov_key &&
                    memcmp(cui.sn[k].param, &cui.param[1], 32) == 0 &&
                    cui.sn[k].blend == cui.blend && cui.sn[k].depth == cui.depth && cui.sn[k].a7a4 == cui.a7a4) {
                    if (sa2v_d3d9_cui_snap_restore(k, cur_gen, g, cui.color, 1) &&
                        sa2v_d3d9_up_trilist((const uint8_t *)cui_vbuf, n * 2u, 20u, cui.sn[k].vd)) {
                        cui_mark_w_dirty(g, cui.sn[k].vd);
                        cui.primed = 1;
                        cui.last_draws = sa2v_d3d9_nce_draw_count();
                        cui.last_vd = cui.sn[k].vd;
                        cui.last_color = cui.color;
                        cui.last_blend = cui.blend;
                        cui.last_depth = cui.depth;
                        cui.last_a7a4 = cui.a7a4;
                        memcpy(cui.last_param, cui.param, sizeof cui.last_param);
                        cui.snap_batches++;
                        cui.quads += n;
                        cui.n = 0u;
                        return;
                    }
                    cui.sn[k].valid = 0u;
                    break;
                }
            }
        }
    }
    /* Primed path: execute quad 0 through real 0x558ca0 (sets exact tex/sampler/blend/VS/PS/decl), cm_gx_end verifies quad 0 & emits all n quads */
    const uint32_t sv_esp = rd32(s + N_ESP), sv_eax = rd32(s + N_EAX), sv_ecx = rd32(s + N_ECX), sv_edx = rd32(s + N_EDX);
    const uint32_t sv_col = rd32(g + 0x012D27A4u), sv_bld = rd32(g + 0x01AED260u), sv_dep = rd32(g + 0x01A5579Cu);
    wr32(g + 0x012D27A4u, cui.color);
    wr32(g + 0x01AED260u, cui.blend);
    wr32(g + 0x01A5579Cu, cui.depth);
    const uint32_t pbuf = sv_esp - 0x40u;
    const uint32_t sp1  = sv_esp - 0x60u;
    memcpy(g + pbuf, cui.q_param[0], 36);
    wr32(g + sp1, 0x00558C85u);
    memcpy(g + sp1 + 4u, cui.q_args[0], 28);
    cui.fired = 0;
    cui.armed = 1;
    wr32(s + N_EAX, pbuf);
    wr32(s + N_ESP, sp1);
    __real_sub_558ca0(state, 0x00558CA0u, memory);
    cui.armed = 0;
    if (!cui.fired) {
        /* Safe fallback: quad 0 already drew via stock; replay quads 1..n-1 individually */
        for (uint32_t k = 1u; k < n; k++) {
            memcpy(g + pbuf, cui.q_param[k], 36);
            wr32(g + sp1, 0x00558C85u);
            memcpy(g + sp1 + 4u, cui.q_args[k], 28);
            wr32(s + N_EAX, pbuf);
            wr32(s + N_ESP, sp1);
            __real_sub_558ca0(state, 0x00558CA0u, memory);
        }
    }
    wr32(g + 0x012D27A4u, sv_col);
    wr32(g + 0x01AED260u, sv_bld);
    wr32(g + 0x01A5579Cu, sv_dep);
    wr32(s + N_ESP, sv_esp); wr32(s + N_EAX, sv_eax); wr32(s + N_ECX, sv_ecx); wr32(s + N_EDX, sv_edx);
    cui.n = 0u;
}

void *__wrap_sub_558ca0(void *state, uint32_t pc, void *memory) {
    if (sp2d.n) sp2d_flush(state, memory);
    if (cui97.n && !cui97.armed) cui97_flush(state, memory);
    if (!cui.scope || cui.armed || s536.armed || sa2v_chao_mesh_gx != 1 || cm_dry || sa2v_chao_mesh == 2 ||
        (rd16s((const u8 *)memory + 0x01934B70u) == 90 && rd32((const u8 *)memory + 0x0134046Cu) == 4u)) {
        if (cui.n && !cui.armed) cui_flush(state, memory);
        return __real_sub_558ca0(state, pc, memory);
    }
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E0 = rd32(s + N_ESP);
    const uint32_t pva = rd32(s + N_EAX);
    if (pva < 0x10000u || pva >= 0x0BF00000u) { cui_flush(state, memory); return __real_sub_558ca0(state, pc, memory); }
    uint32_t prm[9]; memcpy(prm, g + pva, 36);
    const uint32_t hud = prm[0];
    if (hud < 0x10000u || hud >= 0x0BF00000u) { cui_flush(state, memory); return __real_sub_558ca0(state, pc, memory); }
    const uint32_t col = rd32(g + 0x012D27A4u), bld = rd32(g + 0x01AED260u), dep = rd32(g + 0x01A5579Cu), a7a4 = rd32(g + 0x01A557A4u);
    if (cui.n && (cui.n >= CUI_MAX || memcmp(&prm[1], &cui.param[1], 32) != 0 || col != cui.color || bld != cui.blend || dep != cui.depth || a7a4 != cui.a7a4)) {
        cui_flush(state, memory);
    }
    const float x = cui_ldf(g + E0 + 0x04u), y = cui_ldf(g + E0 + 0x08u), z = cui_ldf(g + E0 + 0x0Cu);
    const float sx = cui_ldf(g + E0 + 0x10u), sy = cui_ldf(g + E0 + 0x14u);
    int16_t ax, ay; memcpy(&ax, g + E0 + 0x18u, 2); memcpy(&ay, g + E0 + 0x1Cu, 2);
    const float w = cui_ldf(g + hud + 0x04u) * sx;
    const float h = cui_ldf(g + hud + 0x08u) * sy;
    float u0, v0, u1, v1;
    if (rd32(g + hud) != 0u) {
        u0 = cui_ldf(g + hud + 0x0Cu); v0 = cui_ldf(g + hud + 0x10u);
        u1 = cui_ldf(g + hud + 0x14u); v1 = cui_ldf(g + hud + 0x18u);
    } else {
        const double inv256 = cui_ldd(g + 0x00905250u);
        u0 = (float)((double)cui_ldf(g + hud + 0x0Cu) * inv256);
        v0 = (float)((double)cui_ldf(g + hud + 0x10u) * inv256);
        u1 = (float)((double)cui_ldf(g + hud + 0x14u) * inv256);
        v1 = (float)((double)cui_ldf(g + hud + 0x18u) * inv256);
    }
    const float z_ndc = (z >= 0.0f)
        ? (float)(cui_ldd(g + 0x00904DD0u) - cui_ldd(g + 0x00906290u) / ((double)z + cui_ldd(g + 0x00904DC0u)))
        : (float)((double)z - cui_ldd(g + 0x009056F0u));
    const double half = cui_ldd(g + 0x00904E98u);
    const float xL = (ax == 0) ? (float)((double)x - (double)w * half) : (ax == 1) ? (x - w) : x;
    const float xR = xL + w;
    const float yT = (ay == 0) ? (float)((double)y - (double)h * half) : (ay == 1) ? (y - h) : y;
    const float yB = yT + h;
    const int32_t fov_half = (int32_t)rd32(g + 0x025EFEE8u) / 2;
    if (fov_half != cui.fov_key || cui.fov_tan == 0.0f) {
        cui.fov_key = fov_half;
        cui.fov_tan = tanf((float)((double)fov_half * cui_ldd(g + 0x009057A0u)));
    }
    const double c320 = cui_ldd(g + 0x00905080u), c240 = cui_ldd(g + 0x00905378u);
    const float scale = (float)(((double)cui.fov_tan * ((double)z_ndc * cui_ldd(g + 0x00904DD0u))) / c320);
    const float vxL = (float)(((double)xL - c320) * (double)scale);
    const float vxR = (float)(((double)xR - c320) * (double)scale);
    const float vyT = (float)((c240 - (double)yT) * (double)scale);
    const float vyB = (float)((c240 - (double)yB) * (double)scale);
    const uint32_t idx = cui.n;
    if (idx == 0u) {
        memcpy(cui.param, prm, 36);
        cui.color = col; cui.blend = bld; cui.depth = dep; cui.a7a4 = a7a4;
        /* 0x558ca0 emits 0xA0 (TRIANGLEFAN) order: V0=TL, V1=TR, V2=BR, V3=BL */
        float *q0 = cui.q0_v;
        q0[ 0] = vxL; q0[ 1] = vyT; q0[ 2] = z_ndc; q0[ 3] = u0; q0[ 4] = v0;
        q0[ 5] = vxR; q0[ 6] = vyT; q0[ 7] = z_ndc; q0[ 8] = u1; q0[ 9] = v0;
        q0[10] = vxR; q0[11] = vyB; q0[12] = z_ndc; q0[13] = u1; q0[14] = v1;
        q0[15] = vxL; q0[16] = vyB; q0[17] = z_ndc; q0[18] = u0; q0[19] = v1;
    }
    memcpy(cui.q_param[idx], prm, 36);
    memcpy(cui.q_args[idx], g + E0 + 4u, 28);
    /* TRIANGLELIST matching TRIANGLEFAN (V0,V1,V2) + (V0,V2,V3) exact winding */
    float *o = cui_vbuf + idx * 30u;
    o[ 0] = vxL; o[ 1] = vyT; o[ 2] = z_ndc; o[ 3] = u0; o[ 4] = v0;
    o[ 5] = vxR; o[ 6] = vyT; o[ 7] = z_ndc; o[ 8] = u1; o[ 9] = v0;
    o[10] = vxR; o[11] = vyB; o[12] = z_ndc; o[13] = u1; o[14] = v1;
    o[15] = vxL; o[16] = vyT; o[17] = z_ndc; o[18] = u0; o[19] = v0;
    o[20] = vxR; o[21] = vyB; o[22] = z_ndc; o[23] = u1; o[24] = v1;
    o[25] = vxL; o[26] = vyB; o[27] = z_ndc; o[28] = u0; o[29] = v1;
    cui.n = idx + 1u;
    wr32(s + N_ESP, E0 + 4u);
    return memory;
}

void *__wrap_sub_5928a0(void *state, uint32_t pc, void *memory) {
    cui.scope++; sp2d.scope++;
    void *r = __real_sub_5928a0(state, pc, memory);
    if (sp2d.n) sp2d_flush(state, memory);
    cui_flush(state, memory);
    sp2d.scope--; cui.scope--;
    return r;
}
void *__wrap_sub_591880(void *state, uint32_t pc, void *memory) {
    cui.scope++; sp2d.scope++;
    void *r = __real_sub_591880(state, pc, memory);
    if (sp2d.n) sp2d_flush(state, memory);
    cui_flush(state, memory);
    sp2d.scope--; cui.scope--;
    return r;
}
void sa2v_chaoui_flush(void *state, void *memory) {
    if (sp2d.n) sp2d_flush(state, memory);
    if (cui.n || cui97.n) cui_flush(state, memory);
}
void *__wrap_sub_559720(void *state, uint32_t pc, void *memory) {
    if (sp2d.n) sp2d_flush(state, memory);
    if (cui.n) cui_flush(state, memory);
    if (!cui.scope || cui97.armed || cui.armed || s536.armed || sa2v_chao_mesh_gx != 1 || cm_dry || sa2v_chao_mesh == 2 ||
        (rd16s((const u8 *)memory + 0x01934B70u) == 90 && rd32((const u8 *)memory + 0x0134046Cu) == 4u)) {
        if (cui97.n && !cui97.armed) cui97_flush(state, memory);
        return __real_sub_559720(state, pc, memory);
    }
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E0 = rd32(s + N_ESP);
    const uint32_t col = rd32(g + E0 + 0x04u);
    const uint32_t bld = rd32(g + 0x01AED260u);
    const uint32_t opq = ((col >> 24) == 0xFFu) ? 1u : 0u;
    if (cui97.n && (cui97.n >= CUI97_MAX || bld != cui97.blend || opq != cui97.opaque)) {
        cui97_flush(state, memory);
    }
    const float xL = cui_ldf(g + E0 + 0x08u), yT = cui_ldf(g + E0 + 0x0Cu);
    const float xR = cui_ldf(g + E0 + 0x10u), yB = cui_ldf(g + E0 + 0x14u);
    const float z  = cui_ldf(g + E0 + 0x18u);
    const float z_ndc = (z >= 0.0f)
        ? (float)(cui_ldd(g + 0x00904DD0u) - cui_ldd(g + 0x00906290u) / ((double)z + cui_ldd(g + 0x00904DC0u)))
        : (float)((double)z - cui_ldd(g + 0x009056F0u));
    const int32_t fov_half = (int32_t)rd32(g + 0x025EFEE8u) / 2;
    if (fov_half != cui.fov_key || cui.fov_tan == 0.0f) {
        cui.fov_key = fov_half;
        cui.fov_tan = tanf((float)((double)fov_half * cui_ldd(g + 0x009057A0u)));
    }
    const double c320 = cui_ldd(g + 0x00905080u), c240 = cui_ldd(g + 0x00905378u);
    const float scale = (float)(((double)cui.fov_tan * ((double)z_ndc * cui_ldd(g + 0x00904DD0u))) / c320);
    const float vxL = (float)(((double)xL - c320) * (double)scale);
    const float vxR = (float)(((double)xR - c320) * (double)scale);
    const float vyT = (float)((c240 - (double)yT) * (double)scale);
    const float vyB = (float)((c240 - (double)yB) * (double)scale);
    const uint32_t argb = (col & 0xFF00FF00u) | ((col & 0xFFu) << 16) | ((col >> 16) & 0xFFu);
    uint32_t uxL, uxR, uyT, uyB, uz;
    memcpy(&uxL, &vxL, 4); memcpy(&uxR, &vxR, 4); memcpy(&uyT, &vyT, 4); memcpy(&uyB, &vyB, 4); memcpy(&uz, &z_ndc, 4);
    const uint32_t idx = cui97.n;
    if (idx == 0u) {
        cui97.blend = bld; cui97.opaque = opq;
        uint32_t *q0 = cui97.q0_v;
        q0[ 0] = uxL; q0[ 1] = uyT; q0[ 2] = uz; q0[ 3] = argb;
        q0[ 4] = uxR; q0[ 5] = uyT; q0[ 6] = uz; q0[ 7] = argb;
        q0[ 8] = uxR; q0[ 9] = uyB; q0[10] = uz; q0[11] = argb;
        q0[12] = uxL; q0[13] = uyB; q0[14] = uz; q0[15] = argb;
    }
    memcpy(cui97.q_args[idx], g + E0 + 4u, 24);
    uint32_t *o = cui97_vbuf + idx * 24u;
    o[ 0] = uxL; o[ 1] = uyT; o[ 2] = uz; o[ 3] = argb;
    o[ 4] = uxR; o[ 5] = uyT; o[ 6] = uz; o[ 7] = argb;
    o[ 8] = uxR; o[ 9] = uyB; o[10] = uz; o[11] = argb;
    o[12] = uxL; o[13] = uyT; o[14] = uz; o[15] = argb;
    o[16] = uxR; o[17] = uyB; o[18] = uz; o[19] = argb;
    o[20] = uxL; o[21] = uyB; o[22] = uz; o[23] = argb;
    cui97.n = idx + 1u;
    wr32(s + N_ESP, E0 + 4u);
    return memory;
}

void *__wrap_sub_536be0(void *state, uint32_t pc, void *memory) {
    if (sp2d.n) sp2d_flush(state, memory);
    if (cui.n || cui97.n) cui_flush(state, memory);
    if (sa2v_chao_mesh_gx != 1 || cm_dry || sa2v_chao_mesh == 2 || s536.armed ||
        (rd16s((const u8 *)memory + 0x01934B70u) == 90 && rd32((const u8 *)memory + 0x0134046Cu) == 4u)) {
        return __real_sub_536be0(state, pc, memory);
    }
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E0 = rd32(s + N_ESP);
    const int32_t anchor = (int32_t)rd32(s + N_ECX);
    if (anchor < -1 || anchor > 1) return __real_sub_536be0(state, pc, memory);
    const uint32_t str_va = rd32(g + E0 + 0x04u);
    if (str_va < 0x10000u || str_va >= 0x0BF00000u) return __real_sub_536be0(state, pc, memory);
    float x, y, xs, ys;
    memcpy(&x,  g + E0 + 0x08u, 4);
    memcpy(&y,  g + E0 + 0x0Cu, 4);
    memcpy(&xs, g + E0 + 0x10u, 4);
    memcpy(&ys, g + E0 + 0x14u, 4);
    const uint32_t argb = rd32(g + E0 + 0x18u);
    const uint32_t unlim = rd32(g + E0 + 0x1Cu);
    if (!(xs > 0.0f) || !(ys > 0.0f)) return __real_sub_536be0(state, pc, memory);
    const uint32_t max_len = unlim ? 128u : 7u;
    uint32_t len = 0u, ndraw = 0u;
    uint8_t c0 = 0u;
    while (len < max_len) {
        const uint8_t c = g[str_va + len];
        if (!c) break;
        if (c != 0x5Fu && c != 0xFFu) {
            if (ndraw >= 128u) return __real_sub_536be0(state, pc, memory);
            if (ndraw == 0u) c0 = c;
            const uint32_t ch = (c < 0x5Fu) ? (uint32_t)(c - 1u) : (uint32_t)(c - 2u);
            const double col22 = (double)((ch % 23u) * 22u);
            const double row22 = (double)((ch / 23u) * 22u);
            s536.g[ndraw].idx = (uint16_t)len;
            s536.g[ndraw].u0 = (float)((col22 + 0.10000000149011612) * 0.001953125);
            s536.g[ndraw].v0 = (float)((row22 + 0.10000000149011612) * 0.00390625);
            s536.g[ndraw].u1 = (float)((col22 + 22.0 - 0.10000000149011612) * 0.001953125);
            s536.g[ndraw].v1 = (float)((row22 + 22.0 - 0.5) * 0.00390625);
            ndraw++;
        }
        len++;
    }
    if (ndraw < 1u || (unlim && len == 128u && g[str_va + 128u] != 0u)) {
        return __real_sub_536be0(state, pc, memory);
    }
    const double step = (double)xs - 1.0;
    const float tot_w = (float)(step * (double)len);
    const float x0 = (anchor == 0) ? (float)((double)x - (double)tot_w * 0.5)
                   : (anchor == 1) ? (x - tot_w) : x;
    const float x_first = (float)((double)x0 + (double)s536.g[0].idx * step);
    const float z536 = cui_ldf(g + 0x00906A74u);
    const float z_ndc = (z536 >= 0.0f)
        ? (float)(cui_ldd(g + 0x00904DD0u) - cui_ldd(g + 0x00906290u) / ((double)z536 + cui_ldd(g + 0x00904DC0u)))
        : (float)((double)z536 - cui_ldd(g + 0x009056F0u));
    const int32_t fov_half = (int32_t)rd32(g + 0x025EFEE8u) / 2;
    if (fov_half != cui.fov_key || cui.fov_tan == 0.0f) {
        cui.fov_key = fov_half;
        cui.fov_tan = tanf((float)((double)fov_half * cui_ldd(g + 0x009057A0u)));
    }
    const double c320 = cui_ldd(g + 0x00905080u), c240 = cui_ldd(g + 0x00905378u);
    const float scale = (float)(((double)cui.fov_tan * ((double)z_ndc * cui_ldd(g + 0x00904DD0u))) / c320);
    /* 0x536be0 sets hud->w = xs, hud->h = ys and sx = xs / 22.0, sy = ys / 22.0 (0x906888 = 22.0) -> drawn glyph size is xs*(xs/22) x ys*(ys/22) */
    const double d22 = cui_ldd(g + 0x00906888u);
    const double gw = (double)xs * ((double)xs / d22);
    const double gh = (double)ys * ((double)ys / d22);
    const float exp_xL0 = (float)(((double)x_first - c320) * (double)scale);
    const float exp_xR0 = (float)(((double)x_first + gw - c320) * (double)scale);
    const float exp_yT  = (float)((c240 - (double)y) * (double)scale);
    const float exp_yB  = (float)((c240 - ((double)y + gh)) * (double)scale);
    const uint32_t bld = rd32(g + 0x01AED260u), dep = rd32(g + 0x01A5579Cu), a7a4 = rd32(g + 0x01A557A4u);
    extern int sa2v_d3d9_cui_snap_restore(int slot, uint32_t gen, uint8_t *g, uint32_t col, int set_col) __attribute__((weak));
    extern int sa2v_d3d9_up_trilist(const uint8_t *vtx, uint32_t ntris, uint32_t stride, uint32_t decl_addr) __attribute__((weak));
    extern uint32_t sa2v_d3d9_cui_epoch(void) __attribute__((weak));
    extern uint32_t sa2v_d3d9_cui_vpkey(void) __attribute__((weak));
    const int race_hud = (rd32(g + 0x0174B040u) == 5u && rd16s(g + 0x01934B70u) == 90 && rd32(g + 0x0134046Cu) == 4u);
    if (!race_hud && &sa2v_d3d9_cui_snap_restore && &sa2v_d3d9_up_trilist && &sa2v_d3d9_cui_epoch && &sa2v_d3d9_cui_vpkey) {
        const uint32_t cur_gen = sa2v_d3d9_cui_epoch(), cur_vpk = sa2v_d3d9_cui_vpkey();
        for (int k = 0; k < (int)S536_SNAP_N; k++) {
            if (s536.sn[k].valid && s536.sn[k].gen == cur_gen && s536.sn[k].vpk == cur_vpk && s536.sn[k].depth == dep &&
                s536.sn[k].blend == bld && s536.sn[k].a7a4 == a7a4 && s536.sn[k].fov == fov_half) {
                const float step_x = (float)(step * (double)scale);
                float *o = s536_vbuf;
                for (uint32_t j = 0; j < ndraw; j++) {
                    const float dx = (float)(s536.g[j].idx - s536.g[0].idx) * step_x;
                    const float xL = exp_xL0 + dx, xR = exp_xR0 + dx;
                    const float u0 = s536.g[j].u0, vT = s536.g[j].v0, u1 = s536.g[j].u1, vB = s536.g[j].v1;
                    o[ 0] = xL; o[ 1] = exp_yT; o[ 2] = z_ndc; o[ 3] = u0; o[ 4] = vT;
                    o[ 5] = xR; o[ 6] = exp_yT; o[ 7] = z_ndc; o[ 8] = u1; o[ 9] = vT;
                    o[10] = xR; o[11] = exp_yB; o[12] = z_ndc; o[13] = u1; o[14] = vB;
                    o[15] = xL; o[16] = exp_yT; o[17] = z_ndc; o[18] = u0; o[19] = vT;
                    o[20] = xR; o[21] = exp_yB; o[22] = z_ndc; o[23] = u1; o[24] = vB;
                    o[25] = xL; o[26] = exp_yB; o[27] = z_ndc; o[28] = u0; o[29] = vB;
                    o += 30;
                }
                if (sa2v_d3d9_cui_snap_restore(14 + k, cur_gen, g, argb, 1) &&
                    sa2v_d3d9_up_trilist((const uint8_t *)s536_vbuf, ndraw * 2u, 20u, s536.sn[k].vd)) {
                    wr32(g + 0x012D27A4u, argb);
                    cui_mark_w_dirty(g, s536.sn[k].vd);
                    s536.fast_calls++;
                    s536.glyphs += ndraw;
                    wr32(s + N_ESP, E0 + 4u);
                    return memory;
                }
                s536.sn[k].valid = 0u;
                break;
            }
        }
    }
    const uint32_t str1 = E0 - 0x40u;
    const uint32_t sp1  = E0 - 0x60u;
    g[str1] = c0; g[str1 + 1u] = 0u;
    wr32(g + sp1 + 0x00u, 0x00536E74u);
    wr32(g + sp1 + 0x04u, str1);
    memcpy(g + sp1 + 0x08u, &x_first, 4);
    memcpy(g + sp1 + 0x0Cu, &y, 4);
    memcpy(g + sp1 + 0x10u, &xs, 4);
    memcpy(g + sp1 + 0x14u, &ys, 4);
    wr32(g + sp1 + 0x18u, argb);
    wr32(g + sp1 + 0x1Cu, 0u);
    s536.ndraw = ndraw;
    s536.idx0 = s536.g[0].idx;
    s536.step_ratio = (float)(step / gw);
    s536.exp_xL0 = exp_xL0; s536.exp_xR0 = exp_xR0;
    s536.exp_yT = exp_yT; s536.exp_yB = exp_yB; s536.exp_z = z_ndc;
    s536.fired = 0;
    s536.armed = 1;
    wr32(s + N_ECX, 0xFFFFFFFFu);
    wr32(s + N_ESP, sp1);
    __real_sub_536be0(state, 0x00536BE0u, memory);
    s536.armed = 0;
    if (!s536.fired) {
        /* Fallback: glyph 0 already drew; draw remaining glyphs individually via stock 1-char calls */
        for (uint32_t k = 1u; k < ndraw; k++) {
            const float xk = (float)((double)x0 + (double)s536.g[k].idx * step);
            g[str1] = g[str_va + s536.g[k].idx]; g[str1 + 1u] = 0u;
            wr32(g + sp1 + 0x00u, 0x00536E74u);
            wr32(g + sp1 + 0x04u, str1);
            memcpy(g + sp1 + 0x08u, &xk, 4);
            wr32(s + N_ECX, 0xFFFFFFFFu);
            wr32(s + N_ESP, sp1);
            __real_sub_536be0(state, 0x00536BE0u, memory);
        }
    }
    wr32(s + N_ESP, E0 + 4u);
    return memory;
}

/* Wave 59/60: 48-slot cross-frame snapshot fast path + scoped quad batching for 0x77d0b0 (njDrawSprite2D).
 * Collapses Chao Karate Podium tiled/stat sprite loops (572450/571fd0/570450/572ff0) from ~1,400 draws/f into ~15 batched draws/f. */
static void sp2d_flush(void *state, void *memory) {
    const uint32_t n = sp2d.n;
    if (!n) return;
    sp2d.n = 0u;
    const int sl = sp2d.bat_slot;
    sp2d.bat_slot = -1;
    if (sl < 0 || sl >= (int)SP2D_SNAP_N) return;
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    extern int sa2v_d3d9_cui_snap_restore(int slot, uint32_t gen, uint8_t *g, uint32_t col, int set_col) __attribute__((weak));
    extern int sa2v_d3d9_up_trilist(const uint8_t *vtx, uint32_t ntris, uint32_t stride, uint32_t decl_addr) __attribute__((weak));
    extern uint32_t sa2v_d3d9_nce_draw_count(void) __attribute__((weak));
    if (&sa2v_d3d9_cui_snap_restore && &sa2v_d3d9_up_trilist && &sa2v_d3d9_nce_draw_count) {
        const int consec = (sp2d.last_slot == sl && sp2d.last_gen == sp2d.bat_gen && sa2v_d3d9_nce_draw_count() == sp2d.last_draws);
        if ((consec || sa2v_d3d9_cui_snap_restore(22 + sl, sp2d.bat_gen, g, 0u, 0)) &&
            sa2v_d3d9_up_trilist((const uint8_t *)sp2d_vbuf, n * 2u, 24u, sp2d.bat_vd)) {
            cui_mark_w_dirty(g, sp2d.bat_vd);
            sp2d.batched += n;
            sp2d.batches++;
            if (consec) sp2d.consec++;
            if (!sp2d.bat_zlock && sp2d.bat_saved_79c != 0u) {
                const uint32_t sv_esp = rd32(s + N_ESP), sv_eax = rd32(s + N_EAX), sv_ecx = rd32(s + N_ECX), sv_edx = rd32(s + N_EDX);
                const uint32_t sp1 = sv_esp - 0x40u;
                wr32(g + sp1, 0x0077D686u);
                wr32(s + N_ESP, sp1);
                wr32(s + N_EAX, sp2d.bat_saved_79c);
                sub_41b1f0(state, 0x0041B1F0u, memory);
                wr32(s + N_ESP, sv_esp); wr32(s + N_EAX, sv_eax); wr32(s + N_ECX, sv_ecx); wr32(s + N_EDX, sv_edx);
                sp2d.last_slot = -1;
            } else {
                sp2d.last_slot = sl;
                sp2d.last_gen = sp2d.bat_gen;
                sp2d.last_draws = sa2v_d3d9_nce_draw_count();
            }
            return;
        }
        sp2d.sn[sl].valid = 0u;
        sp2d.last_slot = -1;
    }
}
void *__wrap_sub_572450(void *state, uint32_t pc, void *memory) {
    sp2d.scope++;
    void *r = __real_sub_572450(state, pc, memory);
    if (sp2d.n) sp2d_flush(state, memory);
    sp2d.scope--;
    return r;
}
void *__wrap_sub_571fd0(void *state, uint32_t pc, void *memory) {
    sp2d.scope++;
    void *r = __real_sub_571fd0(state, pc, memory);
    if (sp2d.n) sp2d_flush(state, memory);
    sp2d.scope--;
    return r;
}
void *__wrap_sub_570450(void *state, uint32_t pc, void *memory) {
    sp2d.scope++;
    void *r = __real_sub_570450(state, pc, memory);
    if (sp2d.n) sp2d_flush(state, memory);
    sp2d.scope--;
    return r;
}
void *__wrap_sub_572ff0(void *state, uint32_t pc, void *memory) {
    sp2d.scope++;
    void *r = __real_sub_572ff0(state, pc, memory);
    if (sp2d.n) sp2d_flush(state, memory);
    sp2d.scope--;
    return r;
}
void *__wrap_sub_56fd90(void *state, uint32_t pc, void *memory) {
    sp2d.scope++;
    void *r = __real_sub_56fd90(state, pc, memory);
    if (sp2d.n) sp2d_flush(state, memory);
    sp2d.scope--;
    return r;
}
void *__wrap_sub_56fed0(void *state, uint32_t pc, void *memory) {
    sp2d.scope++;
    void *r = __real_sub_56fed0(state, pc, memory);
    if (sp2d.n) sp2d_flush(state, memory);
    sp2d.scope--;
    return r;
}
void *__wrap_sub_5980e0(void *state, uint32_t pc, void *memory) {
    sp2d.scope++;
    void *r = __real_sub_5980e0(state, pc, memory);
    if (sp2d.n) sp2d_flush(state, memory);
    sp2d.scope--;
    return r;
}
void *__wrap_sub_597570(void *state, uint32_t pc, void *memory) {
    sp2d.scope++;
    void *r = __real_sub_597570(state, pc, memory);
    if (sp2d.n) sp2d_flush(state, memory);
    sp2d.scope--;
    return r;
}

#define SP2D_SCOPE_WRAP(fn) \
    void *__real_sub_##fn(void *state, uint32_t pc, void *memory); \
    void *__wrap_sub_##fn(void *state, uint32_t pc, void *memory) { \
        sp2d.scope++; \
        void *r = __real_sub_##fn(state, pc, memory); \
        if (sp2d.n) sp2d_flush(state, memory); \
        sp2d.scope--; \
        return r; \
    }
void sa2v_sp2d_flush(void *state, void *memory) {
    if (sp2d.n) sp2d_flush(state, memory);
}
SP2D_SCOPE_WRAP(66f010)
SP2D_SCOPE_WRAP(56ffe0)
SP2D_SCOPE_WRAP(570860)
SP2D_SCOPE_WRAP(570df0)
SP2D_SCOPE_WRAP(5715b0)
SP2D_SCOPE_WRAP(5716f0)
SP2D_SCOPE_WRAP(571ac0)
SP2D_SCOPE_WRAP(571c40)
SP2D_SCOPE_WRAP(572d70)
SP2D_SCOPE_WRAP(574060)
SP2D_SCOPE_WRAP(552db0)
SP2D_SCOPE_WRAP(554cb0)
SP2D_SCOPE_WRAP(555190)
SP2D_SCOPE_WRAP(5561e0)
SP2D_SCOPE_WRAP(5566f0)
SP2D_SCOPE_WRAP(556c50)
SP2D_SCOPE_WRAP(557340)
SP2D_SCOPE_WRAP(5575f0)
SP2D_SCOPE_WRAP(557960)
SP2D_SCOPE_WRAP(587b00)
SP2D_SCOPE_WRAP(5880a0)
SP2D_SCOPE_WRAP(5934d0)
SP2D_SCOPE_WRAP(593990)
SP2D_SCOPE_WRAP(593f30)
SP2D_SCOPE_WRAP(5947f0)
SP2D_SCOPE_WRAP(594bd0)
SP2D_SCOPE_WRAP(5952d0)
SP2D_SCOPE_WRAP(596fe0)
SP2D_SCOPE_WRAP(597140)
SP2D_SCOPE_WRAP(5a8a30)
SP2D_SCOPE_WRAP(5a8de0)
SP2D_SCOPE_WRAP(5a9440)
SP2D_SCOPE_WRAP(5a9be0)

void *__wrap_sub_77d0b0(void *state, uint32_t pc, void *memory) {
    if (cui.n || cui97.n) cui_flush(state, memory);
    if (sa2v_chao_mesh_gx != 1 || cm_dry || sa2v_chao_mesh == 2 || sp2d.armed || cui.armed || cui97.armed || s536.armed) {
        if (sp2d.n) sp2d_flush(state, memory);
        return __real_sub_77d0b0(state, pc, memory);
    }
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    /* Stage gameplay HUD (GameMode 5, level != 90) and Chao Race HUD (level == 90, area == 4): route through
     * __real_sub_77d0b0 -> m_DrawPrimitiveUP so sa2v_hud_adjust_state / sa2v_hud_chao align sprites into 16:9 corners
     * (fixes Chao Race empty stamina bar where stride-16 fill shifted without its frame, Jast 2026-12-22 item 14). */
    if ((rd32(g + 0x0174B040u) == 5u && rd16s(g + 0x01934B70u) == 90 && rd32(g + 0x0134046Cu) == 4u) ||
        (!sp2d.scope && rd32(g + 0x0174B040u) == 5u && rd16s(g + 0x01934B70u) != 90)) {
        if (sp2d.n) sp2d_flush(state, memory);
        return __real_sub_77d0b0(state, pc, memory);
    }
    const uint32_t E0 = rd32(s + N_ESP);
    const int32_t n = (int32_t)rd32(s + N_EAX);
    const uint32_t p = rd32(g + E0 + 4u);
    const float pri = cui_ldf(g + E0 + 8u);
    const uint32_t attr = rd32(g + E0 + 12u);
    if (n < 0 || n >= 4096 || p < 0x10000u || p >= 0x0BF00000u) { if (sp2d.n) sp2d_flush(state, memory); return __real_sub_77d0b0(state, pc, memory); }
    const int32_t ang = (int32_t)rd32(g + p + 0x14u);
    if ((attr & 1u) && ang != 0) { if (sp2d.n) sp2d_flush(state, memory); return __real_sub_77d0b0(state, pc, memory); }
    const uint32_t tlist = rd32(g + p + 0x18u);
    const uint32_t tanim = rd32(g + p + 0x1Cu);
    const uint32_t gx = rd32(g + 0x02670544u);
    const uint32_t scr = rd32(g + 0x025EFFC0u);
    if (tlist < 0x10000u || tlist >= 0x0BF00000u || tanim < 0x10000u || tanim >= 0x0BF00000u ||
        gx < 0x10000u || gx >= 0x0BF00000u || scr < 0x10000u || scr >= 0x0BF00000u) {
        if (sp2d.n) sp2d_flush(state, memory);
        return __real_sub_77d0b0(state, pc, memory);
    }
    const uint32_t tex_arr = rd32(g + tlist);
    const uint32_t ta = tanim + (uint32_t)n * 20u;
    if (tex_arr < 0x10000u || tex_arr >= 0x0BF00000u || ta >= 0x0BF00000u) { if (sp2d.n) sp2d_flush(state, memory); return __real_sub_77d0b0(state, pc, memory); }
    int16_t tw, th, cx, cy, u1_i, v1_i, u2_i, v2_i, texid;
    memcpy(&tw, g + ta + 0u, 2); memcpy(&th, g + ta + 2u, 2);
    memcpy(&cx, g + ta + 4u, 2); memcpy(&cy, g + ta + 6u, 2);
    memcpy(&u1_i, g + ta + 8u, 2); memcpy(&v1_i, g + ta + 10u, 2);
    memcpy(&u2_i, g + ta + 12u, 2); memcpy(&v2_i, g + ta + 14u, 2);
    memcpy(&texid, g + ta + 16u, 2);
    if (texid < 0 || texid >= 4096) { if (sp2d.n) sp2d_flush(state, memory); return __real_sub_77d0b0(state, pc, memory); }
    const uint32_t tex_ent = rd32(g + tex_arr + (uint32_t)texid * 12u + 8u);
    if (tex_ent < 0x10000u || tex_ent >= 0x0BF00000u) { if (sp2d.n) sp2d_flush(state, memory); return __real_sub_77d0b0(state, pc, memory); }
    const uint32_t tex_obj = rd32(g + tex_ent + 12u);
    if (tex_obj < 0x10000u || tex_obj >= 0x0BF00000u) { if (sp2d.n) sp2d_flush(state, memory); return __real_sub_77d0b0(state, pc, memory); }
    const uint32_t tex_gbix = rd32(g + tex_obj);
    uint32_t argb = 0xFFFFFFFFu;
    if (attr & 2u) {
        const double sc = cui_ldd(g + 0x00905028u);   /* 255.0 */
        const uint32_t ia = (uint32_t)(int32_t)((double)cui_ldf(g + 0x025EFFD0u) * sc);
        const uint32_t ir = (uint32_t)(int32_t)((double)cui_ldf(g + 0x025EFFD4u) * sc);
        const uint32_t ig = (uint32_t)(int32_t)((double)cui_ldf(g + 0x025EFFD8u) * sc);
        const uint32_t ib = (uint32_t)(int32_t)((double)cui_ldf(g + 0x025EFFDCu) * sc);
        const uint32_t esi = (((((ir << 8) | ig) << 8) | ib) << 8) | ia;
        argb = (esi >> 8) | (esi << 24);
    }
    const float zmin = cui_ldf(g + 0x00B087CCu);   /* -1.0f */
    const float z = (pri < zmin) ? pri : zmin;
    const double inv256 = cui_ldd(g + 0x00905250u);
    float u0 = (float)((double)u1_i * inv256), v0 = (float)((double)v1_i * inv256);
    float u1 = (float)((double)u2_i * inv256), v1 = (float)((double)v2_i * inv256);
    if (attr & 4u) { const float t = u0; u0 = u1; u1 = t; }
    if (attr & 8u) { const float t = v0; v0 = v1; v1 = t; }
    const float px = cui_ldf(g + p + 0x00u), py = cui_ldf(g + p + 0x04u);
    const float psx = cui_ldf(g + p + 0x0Cu), psy = cui_ldf(g + p + 0x10u);
    const float scx = cui_ldf(g + 0x0267031Cu), scy = cui_ldf(g + 0x02670320u);
    const float xL = (px + (float)(-cx) * psx * scx) * z;
    const float xR = (px + (float)(tw - cx) * psx * scx) * z;
    const float yT = (py + (float)(-cy) * psy * scy) * z;
    const float yB = (py + (float)(th - cy) * psy * scy) * z;
    uint32_t uxL, uxR, uyT, uyB, uz, uu0, uv0, uu1, uv1;
    memcpy(&uxL, &xL, 4); memcpy(&uxR, &xR, 4); memcpy(&uyT, &yT, 4); memcpy(&uyB, &yB, 4); memcpy(&uz, &z, 4);
    memcpy(&uu0, &u0, 4); memcpy(&uv0, &v0, 4); memcpy(&uu1, &u1, 4); memcpy(&uv1, &v1, 4);
    uint32_t v4[24] = {
        uxL, uyT, uz, argb, uu0, uv0,
        uxL, uyB, uz, argb, uu0, uv1,
        uxR, uyT, uz, argb, uu1, uv0,
        uxR, uyB, uz, argb, uu1, uv1
    };
    /* 0x429170 / 0x4293b0 only read bits 26..31 of [gx+0x0C], and 0x4291b0 only reads bit 16 (0xFC010000). */
    const uint32_t gx_blend = rd32(g + gx + 0x0Cu) & 0xFC010000u;
    const uint8_t attr60 = (attr & 0x60u) ? 1u : 0u;
    const uint8_t fog = g[0x025EFFCCu];
    const uint8_t zlock = g[0x01A55709u];
    const uint32_t saved_79c = rd32(g + 0x01A5579Cu);
    const uint32_t zmode = zlock ? saved_79c : 0u;
    const uint32_t scr_wh = rd32(g + scr + 4u) ^ (rd32(g + scr + 8u) << 16);
    extern int sa2v_d3d9_cui_snap_restore(int slot, uint32_t gen, uint8_t *g, uint32_t col, int set_col) __attribute__((weak));
    extern int sa2v_d3d9_up_trilist(const uint8_t *vtx, uint32_t ntris, uint32_t stride, uint32_t decl_addr) __attribute__((weak));
    extern uint32_t sa2v_d3d9_cui_epoch(void) __attribute__((weak));
    extern uint32_t sa2v_d3d9_cui_vpkey(void) __attribute__((weak));
    extern uint32_t sa2v_d3d9_nce_draw_count(void) __attribute__((weak));
    if (&sa2v_d3d9_cui_snap_restore && &sa2v_d3d9_up_trilist && &sa2v_d3d9_cui_epoch && &sa2v_d3d9_cui_vpkey && &sa2v_d3d9_nce_draw_count) {
        const uint32_t cur_gen = sa2v_d3d9_cui_epoch(), cur_vpk = sa2v_d3d9_cui_vpkey();
        int hit = -1;
        const int h = sp2d.hint_slot;
        if (h >= 0 && h < (int)SP2D_SNAP_N && sp2d.sn[h].valid && sp2d.sn[h].gen == cur_gen && sp2d.sn[h].vpk == cur_vpk &&
            sp2d.sn[h].tex_obj == tex_obj && sp2d.sn[h].tex_gbix == tex_gbix &&
            sp2d.sn[h].gx_blend == gx_blend && sp2d.sn[h].attr60 == attr60 &&
            sp2d.sn[h].fog == fog && sp2d.sn[h].zlock == zlock &&
            sp2d.sn[h].zmode == zmode && sp2d.sn[h].scr_wh == scr_wh) {
            hit = h;
        } else {
            for (int k = 0; k < (int)SP2D_SNAP_N; k++) {
                if (sp2d.sn[k].valid && sp2d.sn[k].gen == cur_gen && sp2d.sn[k].vpk == cur_vpk &&
                    sp2d.sn[k].tex_obj == tex_obj && sp2d.sn[k].tex_gbix == tex_gbix &&
                    sp2d.sn[k].gx_blend == gx_blend && sp2d.sn[k].attr60 == attr60 &&
                    sp2d.sn[k].fog == fog && sp2d.sn[k].zlock == zlock &&
                    sp2d.sn[k].zmode == zmode && sp2d.sn[k].scr_wh == scr_wh) { hit = k; break; }
            }
        }
        if (hit >= 0) {
            sp2d.hint_slot = hit;
            if (sp2d.scope > 0) {
                const uint32_t dc = sa2v_d3d9_nce_draw_count();
                if (sp2d.n && (sp2d.n >= SP2D_MAX || sp2d.bat_slot != hit || sp2d.bat_gen != cur_gen ||
                               sp2d.bat_draws != dc || sp2d.bat_zlock != zlock || sp2d.bat_saved_79c != saved_79c)) {
                    sp2d_flush(state, memory);
                }
                if (sp2d.n == 0u) {
                    sp2d.bat_slot = hit;
                    sp2d.bat_gen = cur_gen;
                    sp2d.bat_vd = sp2d.sn[hit].vd;
                    sp2d.bat_zlock = zlock;
                    sp2d.bat_saved_79c = saved_79c;
                    sp2d.bat_draws = sa2v_d3d9_nce_draw_count();
                }
                uint32_t *o = sp2d_vbuf + sp2d.n * 36u;
                memcpy(&o[ 0], &v4[ 0], 24); memcpy(&o[ 6], &v4[ 6], 24); memcpy(&o[12], &v4[12], 24);
                memcpy(&o[18], &v4[12], 24); memcpy(&o[24], &v4[ 6], 24); memcpy(&o[30], &v4[18], 24);
                sp2d.n++;
                wr32(g + gx + 0x20u, tlist);
                wr32(g + gx + 0x08u, tex_obj + 4u);
                wr32(g + gx + 0x28u, (uint32_t)(int32_t)texid);
                wr32(g + gx + 0x14u, tex_gbix);
                wr32(g + 0x01A557A4u, 0u);
                wr32(g + 0x01A557A8u, 0u); wr32(g + 0x01A557ACu, 0u);
                wr32(g + 0x01A557B0u, 0u); wr32(g + 0x01A557B4u, 0u);
                sp2d.fast++;
                wr32(s + N_EAX, 0u);
                wr32(s + N_ESP, E0 + 4u);
                return memory;
            }
            if (sp2d.n) sp2d_flush(state, memory);
            uint32_t v6[36];
            memcpy(&v6[ 0], &v4[ 0], 24); memcpy(&v6[ 6], &v4[ 6], 24); memcpy(&v6[12], &v4[12], 24);
            memcpy(&v6[18], &v4[12], 24); memcpy(&v6[24], &v4[ 6], 24); memcpy(&v6[30], &v4[18], 24);
            const int consec = (sp2d.last_slot == hit && sp2d.last_gen == cur_gen && sa2v_d3d9_nce_draw_count() == sp2d.last_draws);
            if ((consec || sa2v_d3d9_cui_snap_restore(22 + hit, cur_gen, g, 0u, 0)) &&
                sa2v_d3d9_up_trilist((const uint8_t *)v6, 2u, 24u, sp2d.sn[hit].vd)) {
                wr32(g + gx + 0x20u, tlist);
                wr32(g + gx + 0x08u, tex_obj + 4u);
                wr32(g + gx + 0x28u, (uint32_t)(int32_t)texid);
                wr32(g + gx + 0x14u, tex_gbix);
                wr32(g + 0x01A557A4u, 0u);
                wr32(g + 0x01A557A8u, 0u); wr32(g + 0x01A557ACu, 0u);
                wr32(g + 0x01A557B0u, 0u); wr32(g + 0x01A557B4u, 0u);
                cui_mark_w_dirty(g, sp2d.sn[hit].vd);
                sp2d.fast++;
                if (consec) sp2d.consec++;
                if (!zlock && saved_79c != 0u) {
                    sp2d.last_slot = -1;
                    wr32(s + N_EAX, saved_79c);
                    return sub_41b1f0(state, 0x0041B1F0u, memory);
                }
                sp2d.last_slot = hit;
                sp2d.last_gen = cur_gen;
                sp2d.last_draws = sa2v_d3d9_nce_draw_count();
                wr32(s + N_EAX, 0u);
                wr32(s + N_ESP, E0 + 4u);
                return memory;
            }
            sp2d.sn[hit].valid = 0u;
            sp2d.last_slot = -1;
        }
    }
    if (sp2d.n) sp2d_flush(state, memory);
    memcpy(sp2d.exp_v, v4, 96);
    sp2d.cur_tex_obj = tex_obj; sp2d.cur_tex_gbix = tex_gbix; sp2d.cur_gx_blend = gx_blend;
    sp2d.cur_attr60 = attr60; sp2d.cur_fog = fog; sp2d.cur_zlock = zlock;
    sp2d.cur_zmode = zmode; sp2d.cur_scr_wh = scr_wh;
    sp2d.armed = 1;
    sp2d.last_slot = -1;
    void *rv = __real_sub_77d0b0(state, pc, memory);
    sp2d.armed = 0;
    return rv;
}
#endif
#if !defined(__arm__)
static void cm_out(const char *l) { printf("%s\n", l); fflush(stdout); }
__attribute__((constructor)) static void cm_env(void) {
    const char *e = getenv("SA2V_CHAO_MESH"); if (e) sa2v_chao_mesh = atoi(e);
    e = getenv("SA2V_CHAO_MESH_GX"); if (e) sa2v_chao_mesh_gx = atoi(e);
    e = getenv("SA2V_CHAO_SMERGE"); if (e) sa2v_chao_smerge = atoi(e);
    e = getenv("SA2V_CM_MUT"); if (e) cm_mut = atoi(e);
    e = getenv("SA2V_CHAO_MESH_WR"); if (e) sa2v_chao_mesh_wr = atoi(e);
}
__attribute__((destructor)) static void cm_stats(void) { sa2v_chaomesh_dump(cm_out); }
#endif
