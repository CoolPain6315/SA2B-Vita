/* sa2v_nshadow.c: ne_shadow=1, native Vita shadows (docs/NATIVE_SHADOWS.md). Default off.
 *
 * The game's shadow system (VERIFIED by disassembly, tools/relax/cdis.py): 0x46FBC0 walks the task lists and runs every task's
 * disp_shad ([task+0x2C]); each one renders its own 512x512 mask render-target scene (begin 0x6BD1E0 / 0x495A90, the caster drawn
 * again, end 0x6BD450) and registers it with 0x495D20 (ShadowMapCount++ , 32-byte entry at 0x019ED3F8). Every receiver object then runs
 * 0x495EB0 (distance filter over the registry), and EVERY receiver draw runs 0x495D80 (mask matrices, 0x424480 per active mask) and
 * 0x495E00 (sampler + constant COM calls per mask), with a shadow shader variant. On the Vita that is ~8 ms/frame in Security Hall.
 *
 * ne_shadow=1 replaces all of it with decals:
 *   - sa2v_gfxdiag.c's shadow walk does not run the callbacks. For each task with a disp_shad the caster table below gives its kind
 *     (player / grounded object / skipped) and radius; the position comes from the task work (+0x34 -> +0x14), the player's floor height
 *     and up vector from its CharObj2 (+0x40: +0x1B4 = floor Y under the player, +0x7C = unit up vector aligned to the surface; both
 *     VERIFIED on the host, tools/nshadow/ notes in the doc: floor == pos.y while grounded, below it in a jump; up . movement = 0.0005).
 *     ShadowMapCount stays 0, so no mask scene is created and the receivers run their plain non-shadow variants.
 *   - sa2v_xlu_flush.c's sub_493a90 (the draw-queue flush, called once per viewport after the opaque lists and before the translucent
 *     queue) calls sa2v_ne_shadow_draw(): ONE immediate-mode draw of all casters, a soft black disc each (12-gon fan, inner ring opaque,
 *     outer ring fading to 0 alpha, lying on the floor plane, tilted to the surface), built through the game's own sprite pipeline: sprite
 *     setup 0x491160 (identity world, sprite shader type, blend), the GX immediate buffer ([0x1933EF8] buffer, [0x1933F0C] cursor, header
 *     words [0x1933F00..F14], key 0x90 = triangle list, 24-byte vertices x y z ARGB u v in VIEW space, as the particle quad builder 0x4911E0
 *     writes them), then 0x41C070 (GX_End). View space = the matrix stack top [0x1A557FC] (the camera at this point; 3 rows x 4, row-major,
 *     translation in column 3, VERIFIED from 0x426CC0). The front end draws it with its own device state forced for that one draw
 *     (alpha blend src-alpha / inv-src-alpha, depth test less-equal, no depth write, no culling, no alpha test, no texture = the backend's
 *     (0,0,0,1) dummy, so the decal is black with the vertex alpha); the previous state is restored, the game's own state caches are not touched.
 * Not covered (counted): disp_shad functions that are not in the table (unknown), a missing floor, a bad matrix, the GX buffer busy.
 * Default off: with ne_shadow=0 nothing here runs (one load + branch in the shadow walk and the queue flush). */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "sa2v_nshadow.h"
#include "sa2v_guestcall.h"
#include "sa2v_com.h"
#include "sa2v_rt.h"
#include "sa2v_d3d9.h"

sa2v_d3d9 *sa2v_d3d9_of(sa2v_rt *rt);
extern sa2v_rt *g_rtp __attribute__((weak));
uint64_t sa2v_plat_mono_us(void);

int sa2v_ne_shadow;
int sa2v_ne_shadow_scale = 100;
int sa2v_ne_shadow_alpha = 170;
int sa2v_ne_shadow_lift = 6;
int sa2v_ne_shadow_auto = 1;
int sa2v_ne_shadow_every = 2;

typedef uint8_t u8;
#define NE_LO        0x00010000u
#define NE_HI        0x0C000000u
#define NE_PLAYER1   0x01DEA6C0u
#define NE_PLAYER2   0x01DEA6C4u
#define NE_MATRIX    0x01A557FCu    /* matrix stack top pointer */
#define NE_GX_BUF    0x01933EF8u
#define NE_GX_KEY    0x01933EFCu
#define NE_GX_F00    0x01933F00u
#define NE_GX_COUNT  0x01933F04u
#define NE_GX_START  0x01933F08u
#define NE_GX_CUR    0x01933F0Cu
#define NE_GX_F10    0x01933F10u
#define NE_GX_F14    0x01933F14u
#define NE_GX_SIZE   0x01400000u    /* the malloc at 0x42064C */
#define NE_SPRITE_SETUP 0x00491160u /* cdecl (mode): 0 = untextured variant (opaque state), 1 = textured / blended variant */
#define NE_GX_END    0x0041C070u
#define NE_MAX       8
#define NE_SEG       12
#define NE_VERTS_PER (NE_SEG * 9)   /* 36 triangles */

static inline int ne_ok(uint32_t a) { return a >= NE_LO && a < NE_HI; }
static inline float ne_f(const u8 *p) { float f; memcpy(&f, p, 4); return f; }
static inline void ne_wf(u8 *p, float f) { memcpy(p, &f, 4); }

enum { K_PLAYER = 1, K_GROUND, K_SKIP, K_BOARD, K_AUTO };   /* K_AUTO: grounded object sized from its collision radius */
static const struct { uint32_t fn; int kind; float r; const char *name; } ne_tab[] = {
    { 0x0071E520u, K_PLAYER, 5.5f,  "sonic/shadow/amy" },
    { 0x0072DCE0u, K_PLAYER, 6.5f,  "knuckles" },
    { 0x0072E390u, K_PLAYER, 5.5f,  "rouge" },
    { 0x0073E8B0u, K_PLAYER, 10.0f, "mech 73e8b0" },
    { 0x00745910u, K_PLAYER, 11.0f, "mech 745910" },
    { 0x0074FF20u, K_PLAYER, 11.0f, "mech 74ff20" },
    { 0x005E2930u, K_GROUND, 10.0f, "car" },
    { 0x005EBFC0u, K_BOARD,  9.0f,  "board (the player's decal grows to the board's size)" },
    { 0x006C0CE0u, K_AUTO,   0.0f,  "omochao / hint" },
    { 0x006DCBE0u, K_AUTO,   0.0f,  "6dcbe0" },
};
#define NE_NTAB ((unsigned)(sizeof ne_tab / sizeof ne_tab[0]))

typedef struct { float c[3], up[3], r; uint32_t fn; int player; } ne_caster;
static ne_caster ne_list[NE_MAX]; static int ne_n;
static int ne_active;               /* this pass is in decal mode */
static int ne_drawn;                /* this pass's decals are already drawn (flush hook or its fallback) */
static float ne_pass_m[12]; static int ne_pass_m_ok;
static int ne_board;                /* a board caster exists this pass */

/* counters */
static uint64_t c_dummyti, c_auto, c_flush, c_flush_list, c_late, c_passes, c_casters, c_draws, c_decals, c_verts, c_unknown, c_skip, c_nofloor, c_badm, c_mdiff, c_busy, c_clipped, c_over, c_nodev, c_nodraw, c_us;
static uint32_t c_unknown_fn[8]; static unsigned c_unknown_n;
static uint64_t c_kind[NE_NTAB];

static uint64_t ne_now_us(void) { return sa2v_plat_mono_us(); }

static int ne_read_matrix(const u8 *g, float m[12]) {
    const uint32_t mp = gc_rd32(g + NE_MATRIX);
    if (!ne_ok(mp) || mp + 48u > NE_HI || (mp & 3u)) return 0;
    for (int i = 0; i < 12; i++) m[i] = ne_f(g + mp + 4u * (unsigned)i);
    for (int i = 0; i < 12; i++) if (!(fabsf(m[i]) < 1.0e7f)) return 0;
    /* the rotation part must be a rotation (rows near unit length and mutually orthogonal): the camera view, not a model matrix */
    float l[3];
    for (int r = 0; r < 3; r++) { const float *p = m + 4 * r; l[r] = sqrtf(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]); if (l[r] < 0.5f || l[r] > 2.0f) return 0; }
    for (int a = 0; a < 3; a++) for (int b = a + 1; b < 3; b++) {
        const float *p = m + 4 * a, *q = m + 4 * b;
        if (fabsf(p[0] * q[0] + p[1] * q[1] + p[2] * q[2]) > 0.1f * l[a] * l[b]) return 0;
    }
    return 1;
}

#if !defined(__arm__)
static void ne_host_sink(const char *l) { fprintf(stderr, "%s\n", l); }
static void ne_host_report(void) { sa2v_ne_shadow_report(ne_host_sink, c_passes ? (double)c_passes : 1.0); }
#endif
#define NE_REG       0x019ED3F8u   /* shadow registry: 32-byte entries (0x495D20) */
#define NE_COUNT     0x01A5A3ECu   /* ShadowMapCount (i16) */
#define NE_LEVEL     0x01934B70u   /* i16 CurrentLevel */
static u8 ne_snap[64 * 32]; static int ne_snap_n = -1, ne_snap_level = -1; static uint32_t ne_snap_p1, ne_reuse_ctr;
static int ne_mode, ne_reuse;       /* this pass: mode 1/2, mode 2 reuse pass (players' callbacks skipped, registry restored afterwards) */
static uint64_t c_p_real, c_p_reuse, c_masks_sum, c_p2;   /* mode 2: passes with the players' mask rendered / reused, masks registered per pass */
int sa2v_ne_shadow_pass_begin(const u8 *g, int allowed, int essential_present) {
#if !defined(__arm__)
    static int env_done;   /* host: the run.cfg keys as environment variables */
    if (!env_done) {
        env_done = 1; const char *e;
        if ((e = getenv("SA2V_NE_SHADOW"))) sa2v_ne_shadow = atoi(e);
        if ((e = getenv("SA2V_NE_SHADOW_SCALE"))) sa2v_ne_shadow_scale = atoi(e);
        if ((e = getenv("SA2V_NE_SHADOW_ALPHA"))) sa2v_ne_shadow_alpha = atoi(e);
        if ((e = getenv("SA2V_NE_SHADOW_LIFT"))) sa2v_ne_shadow_lift = atoi(e);
        if ((e = getenv("SA2V_NE_SHADOW_AUTO"))) sa2v_ne_shadow_auto = atoi(e);
        if ((e = getenv("SA2V_NE_SHADOW_EVERY"))) sa2v_ne_shadow_every = atoi(e);
        atexit(ne_host_report);
    }
#endif
    ne_n = 0; ne_active = 0; ne_drawn = 0; ne_board = 0; ne_mode = 0; ne_reuse = 0;
    if (sa2v_ne_shadow <= 0 || !allowed) return 0;
    ne_mode = sa2v_ne_shadow > 2 ? 2 : sa2v_ne_shadow;
    ne_active = 1; c_passes++;
#if !defined(__arm__)
    if (c_passes % 300u == 0) ne_host_report();   /* host: no shutdown line hook, a report every 300 passes */
#endif
    ne_pass_m_ok = ne_read_matrix(g, ne_pass_m);
    if (ne_mode == 2) {
        const int16_t level = (int16_t)gc_rd16(g + NE_LEVEL); const uint32_t p1 = gc_rd32(g + NE_PLAYER1);
        const int every = sa2v_ne_shadow_every < 1 ? 1 : sa2v_ne_shadow_every > 4 ? 4 : sa2v_ne_shadow_every;
        const int ok = every > 1 && ne_snap_n >= 0 && level == ne_snap_level && p1 == ne_snap_p1 && !essential_present;
        if (ok && (++ne_reuse_ctr % (uint32_t)every) != 0) ne_reuse = 1;
        else if (!ok) ne_reuse_ctr = 0;
    }
    return ne_mode;
}
/* mode 2, after the real 0x46FBC0: a real pass snapshots the registry the players' casters wrote (ShadowMapCount + entries); a reuse pass (the players'
 * callbacks did not run, so the walk registered nothing) puts the last real pass's registry back: the receivers sample the same mask render targets as
 * before. Same idea and guards as relax_shadow_reuse (sa2v_gfxdiag.c sh_reuse_pass), but only the players' masks are involved: every other caster is a decal. */
void sa2v_ne_shadow_pass_end(u8 *g) {
    if (!ne_active || ne_mode != 2) return;
    if (ne_reuse) {
        gc_wr16(g + NE_COUNT, (uint16_t)ne_snap_n); memcpy(g + NE_REG, ne_snap, (size_t)ne_snap_n * 32u);
        c_p_reuse++; c_masks_sum += (uint64_t)ne_snap_n; return;
    }
    const int16_t n = (int16_t)gc_rd16(g + NE_COUNT);
    c_p_real++; if (n > 0) c_masks_sum += (uint64_t)n;
    if (n >= 0 && n <= 64 && ne_ok(gc_rd32(g + NE_PLAYER1))) {
        memcpy(ne_snap, g + NE_REG, (size_t)n * 32u); ne_snap_n = n; ne_snap_level = (int16_t)gc_rd16(g + NE_LEVEL); ne_snap_p1 = gc_rd32(g + NE_PLAYER1);
    } else ne_snap_n = -1;
}

int sa2v_ne_shadow_collect(const u8 *g, uint32_t tp, uint32_t fn) {
    if (!ne_active) return 0;
    unsigned k = 0;
    while (k < NE_NTAB && ne_tab[k].fn != fn) k++;
    int kind = k < NE_NTAB ? ne_tab[k].kind : K_AUTO;
    if (k == NE_NTAB) {   /* a caster the table does not know: counted, the first few listed in the report; drawn as an "auto" decal when ne_shadow_auto=1 */
        c_unknown++;
        unsigned i = 0; while (i < c_unknown_n && c_unknown_fn[i] != fn) i++;
        if (i == c_unknown_n && c_unknown_n < 8) c_unknown_fn[c_unknown_n++] = fn;
        if (!sa2v_ne_shadow_auto) return 1;
    } else c_kind[k]++;
#if !defined(__arm__)
    if (getenv("SA2V_NE_DUMP")) {   /* host diag: raw task work and collision info of every distinct caster fn (first 3 instances) */
        static uint32_t seen_fn[64]; static int seen_cnt[64]; static int nseen; int q = 0; while (q < nseen && seen_fn[q] != fn) q++;
        if (q == nseen && nseen < 64) { seen_fn[nseen++] = fn; seen_cnt[q] = 0; }
        if (q < 64 && seen_cnt[q]++ < 3) {
            const uint32_t tw = gc_rd32(g + tp + 0x34), ci = ne_ok(tw) ? gc_rd32(g + tw + 0x2C) : 0;
            fprintf(stderr, "NSDUMP fn %06x task %08x twp %08x ci %08x\n  twp:", fn, tp, tw, ci);
            if (ne_ok(tw)) for (int i = 0; i < 0x30; i += 4) fprintf(stderr, " %08x", gc_rd32(g + tw + i));
            fprintf(stderr, "\n  ci:");
            if (ne_ok(ci)) for (int i = 0; i < 0x60; i += 4) fprintf(stderr, " %08x", gc_rd32(g + ci + i));
            fprintf(stderr, "\n");
        }
    }
#endif
    if (kind == K_SKIP) { c_skip++; return 1; }
    if (ne_mode == 2 && kind == K_PLAYER) { if (ne_reuse) { c_p2++; return 1; } return 0; }   /* mode 2: the player's own caster renders its mask (real pass) or is skipped (reuse pass) */
    if (kind == K_BOARD) { if (ne_mode == 2) kind = K_GROUND; else { ne_board = 1; return 1; } }   /* mode 1: no decal of its own, the player's decal takes the board's size */
    const uint32_t twp = gc_rd32(g + tp + 0x34);
    if (!ne_ok(twp) || twp + 0x20u > NE_HI) { c_skip++; return 1; }
    ne_caster *c = NULL;
    float pos[3]; for (int i = 0; i < 3; i++) pos[i] = ne_f(g + twp + 0x14u + 4u * (unsigned)i);
    if (!(fabsf(pos[0]) < 1.0e6f && fabsf(pos[1]) < 1.0e6f && fabsf(pos[2]) < 1.0e6f)) { c_skip++; return 1; }
    float floor_y = pos[1], up[3] = { 0.0f, 1.0f, 0.0f };
    if (kind == K_PLAYER) {
        const uint32_t p1 = gc_rd32(g + NE_PLAYER1), p2 = gc_rd32(g + NE_PLAYER2), co2 = gc_rd32(g + tp + 0x40u);
        if ((twp != p1 && twp != p2) || !ne_ok(co2) || co2 + 0x1C0u > NE_HI) { c_skip++; return 1; }
        const float f = ne_f(g + co2 + 0x1B4u);
        if (!(f <= pos[1] + 2.0f && f >= pos[1] - 3000.0f)) { c_nofloor++; return 1; }   /* no floor under the player (a pit): no shadow, as the mask finds no receiver */
        floor_y = f;
        float u[3] = { ne_f(g + co2 + 0x7Cu), ne_f(g + co2 + 0x80u), ne_f(g + co2 + 0x84u) };
        const float l = sqrtf(u[0] * u[0] + u[1] * u[1] + u[2] * u[2]);
        if (l > 0.9f && l < 1.1f && u[1] / l > 0.2f) { up[0] = u[0] / l; up[1] = u[1] / l; up[2] = u[2] / l; }
    }
    if (ne_n >= NE_MAX) { c_over++; return 1; }
    c = &ne_list[ne_n++];
    c->c[0] = pos[0]; c->c[1] = floor_y; c->c[2] = pos[2];
    memcpy(c->up, up, sizeof up);
    float r = k < NE_NTAB ? ne_tab[k].r : 0.0f;
    if (kind == K_AUTO) {   /* sized from the collision info's bounding radius ([twp+0x2C] -> +8), 30 %, clamped */
        const uint32_t ci = gc_rd32(g + twp + 0x2Cu); r = 6.0f;
        if (ne_ok(ci) && ci + 16u < NE_HI) { const float cr = ne_f(g + ci + 8u); if (cr > 1.0f && cr < 5000.0f) r = 0.3f * cr; }
        if (r < 2.5f) r = 2.5f; if (r > 12.0f) r = 12.0f;
        c_auto++;
    }
    c->r = r; c->fn = fn; c->player = kind == K_PLAYER;
    c_casters++;
    return 1;
}

/* the front end's own states forced for the one decal draw */
static const struct { uint32_t rs, val; } ne_rs[] = {
    { 7, 1 },     /* ZENABLE */
    { 14, 0 },    /* ZWRITEENABLE */
    { 15, 0 },    /* ALPHATESTENABLE */
    { 19, 5 },    /* SRCBLEND = SRCALPHA */
    { 20, 6 },    /* DESTBLEND = INVSRCALPHA */
    { 22, 1 },    /* CULLMODE = NONE */
    { 23, 4 },    /* ZFUNC = LESSEQUAL */
    { 27, 1 },    /* ALPHABLENDENABLE */
    { 52, 0 },    /* STENCILENABLE */
    { 168, 15 },  /* COLORWRITEENABLE */
};
#define NE_NRS ((unsigned)(sizeof ne_rs / sizeof ne_rs[0]))

static sa2v_rt *ne_rt_of(void);
/* guest COM call on the device through the runtime's thunk dispatcher, as a guest `call [vtable + 4 * idx]` does (stdcall: this, a, b on the
 * guest stack below ESP, a return address first; all registers restored afterwards). idx: IDirect3DDevice9 method index (57 SetRenderState,
 * 65 SetTexture). The call is a real COM call, so the host stream recorder (and every `after` hook) sees it exactly like the game's own. */
static void ne_com(sa2v_rt *rt, void *state, u8 *g, sa2v_d3d9 *d, unsigned idx, uint32_t a, uint32_t b) {
    const uint32_t dev = d->device;
    if (!ne_ok(dev)) return;
    const uint32_t vt = gc_rd32(g + dev), fn = ne_ok(vt) ? gc_rd32(g + vt + 4u * idx) : 0;
    if (!fn) return;
    u8 *s = (u8 *)state;
    static const int regs[] = { GC_EAX, GC_ECX, GC_EDX, GC_EBX, GC_ESI, GC_EDI, GC_EBP, GC_ESP };
    uint32_t saved[8];
    for (int i = 0; i < 8; i++) saved[i] = gc_rd32(s + regs[i]);
    const uint32_t sp = ((saved[7] - 0x140u) & ~0xFu) - 16u;
    gc_wr32(g + sp, 0x00001000u); gc_wr32(g + sp + 4, dev); gc_wr32(g + sp + 8, a); gc_wr32(g + sp + 12, b);
    gc_wr32(s + GC_ESP, sp);
    sa2v_thunk_dispatch_rt(rt, state, g, fn);
    for (int i = 0; i < 8; i++) gc_wr32(s + regs[i], saved[i]);
}
static sa2v_rt *ne_rt_of(void) {
    sa2v_rt *rt = sa2v_rt_current();
#if !defined(__arm__)
    if (!rt && &g_rtp) rt = g_rtp;
#endif
    return rt;
}

void sa2v_ne_shadow_draw(void *state, u8 *g) {
    c_flush++;
    if (!ne_active || !sa2v_ne_shadow || ne_n <= 0 || ne_drawn) return;
    ne_drawn = 1; c_flush_list++;
    const uint64_t t0 = ne_now_us();
    float m[12];
    if (!ne_read_matrix(g, m)) { c_badm++; return; }
    if (ne_pass_m_ok) { for (int i = 0; i < 12; i++) if (fabsf(m[i] - ne_pass_m[i]) > 1.0e-3f * (1.0f + fabsf(m[i]))) { c_mdiff++; break; } }
    sa2v_rt *rt = ne_rt_of();
    sa2v_d3d9 *d = rt && rt->com ? sa2v_d3d9_of(rt) : NULL;
    if (!d) { c_nodev++; return; }
    const uint32_t base = gc_rd32(g + NE_GX_BUF), cur = gc_rd32(g + NE_GX_CUR);
    if (!ne_ok(base) || base + NE_GX_SIZE > NE_HI) { c_nodev++; return; }
    if (gc_rd32(g + NE_GX_COUNT) != 0) { c_busy++; return; }   /* a primitive is pending in the immediate buffer */
    const float scale = (float)sa2v_ne_shadow_scale * 0.01f, lift = (float)sa2v_ne_shadow_lift * 0.1f;
    int a = sa2v_ne_shadow_alpha; if (a < 0) a = 0; if (a > 255) a = 255;
    const uint32_t col_in = (uint32_t)a << 24, col_out = 0;
    if (cur > NE_GX_SIZE || NE_GX_SIZE - cur < 24u * NE_VERTS_PER * NE_MAX + 4096u) { c_over++; return; }   /* the 20 MB immediate buffer is nearly full: never write past it */
    u8 *vb = g + base + cur;
    uint32_t nv = 0;
    for (int ci = 0; ci < ne_n; ci++) {
        const ne_caster *c = &ne_list[ci];
        /* floor-plane basis from the up vector */
        const float *n = c->up;
        float t[3] = { 0.0f, 1.0f, 0.0f };
        if (fabsf(n[1]) > 0.9f) { t[0] = 1.0f; t[1] = 0.0f; }
        float u[3] = { t[1] * n[2] - t[2] * n[1], t[2] * n[0] - t[0] * n[2], t[0] * n[1] - t[1] * n[0] };
        { const float l = sqrtf(u[0] * u[0] + u[1] * u[1] + u[2] * u[2]); u[0] /= l; u[1] /= l; u[2] /= l; }
        const float w[3] = { n[1] * u[2] - n[2] * u[1], n[2] * u[0] - n[0] * u[2], n[0] * u[1] - n[1] * u[0] };
        const float R = (c->player && ne_board && c->r < 9.0f ? 9.0f : c->r) * scale, Ri = 0.55f * R;
        float ctr[3] = { c->c[0] + n[0] * lift, c->c[1] + n[1] * lift, c->c[2] + n[2] * lift };
        /* view-space points: centre, inner ring, outer ring */
        float pv[1 + 2 * NE_SEG][3]; int bad = 0;
        for (int k = 0; k < 1 + 2 * NE_SEG; k++) {
            float p[3] = { ctr[0], ctr[1], ctr[2] };
            if (k) {
                const int i = (k - 1) % NE_SEG, outer = (k - 1) >= NE_SEG;
                const float ang = 6.28318530718f * (float)i / (float)NE_SEG, rr = outer ? R : Ri;
                const float cs = cosf(ang) * rr, sn = sinf(ang) * rr;
                for (int j = 0; j < 3; j++) p[j] += u[j] * cs + w[j] * sn;
            }
            pv[k][0] = m[0] * p[0] + m[1] * p[1] + m[2] * p[2] + m[3];
            pv[k][1] = m[4] * p[0] + m[5] * p[1] + m[6] * p[2] + m[7];
            pv[k][2] = m[8] * p[0] + m[9] * p[1] + m[10] * p[2] + m[11];
            if (!(pv[k][2] < -1.0f && pv[k][2] > -4000.0f)) bad = 1;   /* the game's view space looks down -z (the sprite builder 0x4911E0 skips z > 0) */
        }
        if (bad) { c_clipped++; continue; }
#define NE_V(idx, col) do { u8 *o = vb + 24u * nv; ne_wf(o, pv[idx][0]); ne_wf(o + 4, pv[idx][1]); ne_wf(o + 8, pv[idx][2]); \
        memcpy(o + 12, &(col), 4); ne_wf(o + 16, 0.0f); ne_wf(o + 20, 0.0f); nv++; } while (0)
        for (int i = 0; i < NE_SEG; i++) {
            const int i0 = 1 + i, i1 = 1 + (i + 1) % NE_SEG, o0 = 1 + NE_SEG + i, o1 = 1 + NE_SEG + (i + 1) % NE_SEG;
            NE_V(0, col_in);  NE_V(i0, col_in);  NE_V(i1, col_in);        /* core */
            NE_V(i0, col_in); NE_V(o0, col_out); NE_V(o1, col_out);       /* soft edge, two triangles per segment */
            NE_V(i0, col_in); NE_V(o1, col_out); NE_V(i1, col_in);
        }
#undef NE_V
        c_decals++;
    }
    if (!nv) return;
    /* the particle path's order: sprite setup (state through the game's own caches), header words, vertices, GX_End. The forced device
     * states are real COM calls on the guest device (SetRenderState / SetTexture, only where the value differs) so the stream recorder of the
     * host harness sees them too; they are undone right after the draw, the game's own state caches never see them. */
    /* mode 2 (the game registered a mask this pass): the last receiver object leaves its per-draw shadow callbacks installed ([0x1A55828] = 0x495D80, [0x1A5582C] =
     * 0x495E00, active mask count [0x1A5A3F0], flag 0x80000 in [0x25F02D8], bytes [0x1934757/8], shadow-variant bit 0 of [0x1AF1960]); the sprite pipeline must not run
     * them (the host faulted in 0x429420). They are cleared for the decal draw and put back afterwards (the variant bit stays cleared, like the shader type it describes). */
    const uint16_t sv_act = gc_rd16(g + 0x01A5A3F0u); const uint32_t sv_cb1 = gc_rd32(g + 0x01A55828u), sv_cb2 = gc_rd32(g + 0x01A5582Cu), sv_fl = gc_rd32(g + 0x025F02D8u);
    const u8 sv_b7 = g[0x01934757u], sv_b8 = g[0x01934758u];
    gc_wr16(g + 0x01A5A3F0u, 0); gc_wr32(g + 0x01A55828u, 0); gc_wr32(g + 0x01A5582Cu, 0); gc_wr32(g + 0x025F02D8u, sv_fl & ~0x80000u);
    g[0x01934757u] = 0; g[0x01934758u] = 0; gc_wr32(g + 0x01AF1960u, gc_rd32(g + 0x01AF1960u) & ~1u);
    /* the sprite state 0x4291B0 reads [[0x2670544] + 8] (the current texture info: +0x18 flags, +0x1C) and faults when a mask scene left it null (host, mode 2):
     * substitute a zeroed block below the guest stack for the call */
    const uint32_t ctx = gc_rd32(g + 0x02670544u); uint32_t sv_ti = 0; int ti_set = 0;
    if (ne_ok(ctx)) {
        sv_ti = gc_rd32(g + ctx + 8u);
        if (!ne_ok(sv_ti)) {
            const uint32_t blk = (gc_rd32((u8 *)state + GC_ESP) - 0x400u) & ~0xFu;
            memset(g + blk, 0, 0x40); gc_wr32(g + ctx + 8u, blk); ti_set = 1; c_dummyti++;
        }
    }
    gc_call1(state, NE_SPRITE_SETUP, 1u);
    uint32_t saved_rs[NE_NRS]; int did_rs[NE_NRS];
    for (unsigned i = 0; i < NE_NRS; i++) {
        saved_rs[i] = d->st.rs[ne_rs[i].rs]; did_rs[i] = saved_rs[i] != ne_rs[i].val;
        if (did_rs[i]) ne_com(rt, state, g, d, 57u, ne_rs[i].rs, ne_rs[i].val);
    }
    uint32_t saved_tex_addr = 0;
    if (d->st.tex[0] && d->st.tex[0] <= d->com->nobjs) saved_tex_addr = d->com->objs[d->st.tex[0] - 1u].addr;
    if (d->st.tex[0]) ne_com(rt, state, g, d, 65u, 0, 0);
    gc_wr32(g + NE_GX_START, cur);
    gc_wr32(g + NE_GX_KEY, 0x90u); gc_wr32(g + NE_GX_F00, 0); gc_wr32(g + NE_GX_COUNT, nv); gc_wr32(g + NE_GX_F10, 0); gc_wr32(g + NE_GX_F14, 0);
    gc_wr32(g + NE_GX_CUR, cur + 24u * nv);
    gc_call(state, NE_GX_END, NULL, 0, NULL);
    if (ti_set) gc_wr32(g + ctx + 8u, sv_ti);
    gc_wr16(g + 0x01A5A3F0u, sv_act); gc_wr32(g + 0x01A55828u, sv_cb1); gc_wr32(g + 0x01A5582Cu, sv_cb2); gc_wr32(g + 0x025F02D8u, sv_fl);
    g[0x01934757u] = sv_b7; g[0x01934758u] = sv_b8;
    if (saved_tex_addr) ne_com(rt, state, g, d, 65u, 0, saved_tex_addr);
    for (unsigned i = 0; i < NE_NRS; i++) if (did_rs[i]) ne_com(rt, state, g, d, 57u, ne_rs[i].rs, saved_rs[i]);
    c_draws++; c_verts += nv;
    c_us += ne_now_us() - t0;
}

/* fallback for stages whose draw queue has no capacity ([0x1A5A3D0] == 0: Dry Lagoon; the flush 0x493A90 is never called there): the screen-fade call
 * 0x4785A0 of 0x470010 (call site 0x4702BB, return address 0x4702C0) comes after the Delayed1..3 lists (land overlays such as the grass included, which
 * the first version's hook at the second sorted-display call preceded: the Vita showed no decal in Dry Lagoon) and before the Delayed4..6 lists (HUD).
 * Hooked from sub_4785a0 (sa2v_fadefix.c on the Vita, tools/nshadow/host_hook.c on the host). */
void sa2v_ne_shadow_late(void *state, uint8_t *g) {
    if (!ne_active || ne_drawn || ne_n <= 0) return;
    const uint32_t esp = gc_rd32((u8 *)state + GC_ESP);
    if (!ne_ok(esp) || gc_rd32(g + esp) != 0x004702C0u) return;
    c_late++;
    sa2v_ne_shadow_draw(state, g);
}

void sa2v_ne_shadow_boot_log(void (*sink)(const char *)) {
    char b[240];
    snprintf(b, sizeof b, "NSHADOW boot: ne_shadow=%d scale=%d%% alpha=%d lift=%d/10 (0 = the game's mask shadows; needs shadows=2) auto=%d", sa2v_ne_shadow, sa2v_ne_shadow_scale, sa2v_ne_shadow_alpha, sa2v_ne_shadow_lift, sa2v_ne_shadow_auto);
    sink(b);
}
void sa2v_ne_shadow_report(void (*sink)(const char *), double nf) {
    if (!sa2v_ne_shadow && !c_passes) return;
    char b[480];
    snprintf(b, sizeof b, "NSHADOW ne_shadow=%d: flush hook calls %llu (with casters %llu) fade-hook fallback %llu passes %llu (%.2f/frame) casters %llu (%.2f/frame) decals %llu draws %llu (%.2f/frame) verts %llu | auto decals %llu | null texture info replaced %llu | not drawn: unknown(not in table) %llu skip %llu nofloor %llu "
             "clipped %llu over %llu busy %llu badmatrix %llu nodev %llu | view-matrix pass-vs-flush differ %llu | draw+state %.3f ms/frame (wall)",
             sa2v_ne_shadow, (unsigned long long)c_flush, (unsigned long long)c_flush_list, (unsigned long long)c_late, (unsigned long long)c_passes, c_passes / nf, (unsigned long long)c_casters, c_casters / nf, (unsigned long long)c_decals, (unsigned long long)c_draws,
             c_draws / nf, (unsigned long long)c_verts, (unsigned long long)c_auto, (unsigned long long)c_dummyti, (unsigned long long)c_unknown, (unsigned long long)c_skip, (unsigned long long)c_nofloor, (unsigned long long)c_clipped,
             (unsigned long long)c_over, (unsigned long long)c_busy, (unsigned long long)c_badm, (unsigned long long)c_nodev, (unsigned long long)c_mdiff, c_us / nf / 1000.0);
    sink(b);
    if (c_p_real || c_p_reuse) {
        snprintf(b, sizeof b, "NSHADOW mode 2 (players keep the mask, every %d): passes with the player masks rendered %llu reused %llu (player casters skipped %llu) | masks registered %.2f/pass (the game's render-target scenes per pass: the same number)",
                 sa2v_ne_shadow_every, (unsigned long long)c_p_real, (unsigned long long)c_p_reuse, (unsigned long long)c_p2, (c_p_real + c_p_reuse) ? c_masks_sum / (double)(c_p_real + c_p_reuse) : 0.0);
        sink(b);
    }
    if (c_unknown_n) {
        int k = snprintf(b, sizeof b, "NSHADOW unknown disp_shad functions (auto decal %s; add to ne_tab):", sa2v_ne_shadow_auto ? "on" : "off");
        for (unsigned i = 0; i < c_unknown_n; i++) k += snprintf(b + k, sizeof b - (size_t)k, " %08x", c_unknown_fn[i]);
        sink(b);
    }
    int k = snprintf(b, sizeof b, "NSHADOW casters seen by kind:");
    for (unsigned i = 0; i < NE_NTAB; i++) if (c_kind[i]) k += snprintf(b + k, sizeof b - (size_t)k, " %06x(%s)=%.2f/frame", ne_tab[i].fn, ne_tab[i].name, c_kind[i] / nf);
    sink(b);
}

/* Chaos Snap afterimage (sa2v_homingtp.c, Jast 12-08 10:44: "the spring and that floor object overlap it"): depth test ALWAYS + no depth write for one model
 * draw. The game's model draw sets its own depth states (snap1208i/j: forcing them once before the draw did nothing on the Vita), so the device holds them
 * (sa2v_d3d9_zforce) for the draw and records what the game asked for; afterwards the device is given those values, which is what the game's caches hold. */
extern int sa2v_d3d9_zforce;
extern uint32_t sa2v_d3d9_zreq[3];
static const uint32_t gz_rs[3] = { 7u, 14u, 23u }, gz_val[3] = { 1u, 0u, 8u };   /* ZENABLE on, ZWRITEENABLE off, ZFUNC ALWAYS */
static int gz_on;
int sa2v_ghost_zstate(void *state, uint8_t *g, int on) {
    sa2v_rt *rt = ne_rt_of();
    sa2v_d3d9 *d = rt && rt->com ? sa2v_d3d9_of(rt) : NULL;
    if (!d) { sa2v_d3d9_zforce = 0; gz_on = 0; return 0; }
    if (on) {
        sa2v_d3d9_zforce = 0;
        for (int i = 0; i < 3; i++) { sa2v_d3d9_zreq[i] = d->st.rs[gz_rs[i]]; if (sa2v_d3d9_zreq[i] != gz_val[i]) ne_com(rt, state, g, d, 57u, gz_rs[i], gz_val[i]); }
        sa2v_d3d9_zforce = 1; gz_on = 1;
        return 1;
    }
    if (!gz_on) return 0;
    sa2v_d3d9_zforce = 0; gz_on = 0;
    for (int i = 0; i < 3; i++) if (d->st.rs[gz_rs[i]] != sa2v_d3d9_zreq[i]) ne_com(rt, state, g, d, 57u, gz_rs[i], sa2v_d3d9_zreq[i]);
    return 1;
}
