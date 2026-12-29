/* Phase 2 Stage 2a verification (H-C): the 17 flip tests F1-F17 of docs/PHASE2_2A_CONTRACT.md table V, the front-end
 * coherence checks C1-C5 (sa2v_fe_verify_draw) and their negative controls, on the REAL D3D9 front end (sa2v_d3d9.c, COM
 * thunks, refcounts, dirty bits) with the resolved-state hash backend (sa2v_gfx_record.c hash mode).
 *
 * Every test runs a scenario twice from a fresh runtime: COM path only (log A) and with packets (log B), and compares the
 * resolved-state hash of every draw (A[i] == B[i] in all 16 fields, no CONSIST bits); validity rows also assert that the
 * packet was rebuilt by exactly the expected validity field (sa2v_pkt_stats.rebuilt[k]) and reused afterwards; content
 * rows (no validity field) assert it was NOT rebuilt and still drew what the COM path draws. A third and fourth run push
 * every packet use through sa2v_fe_verify_draw (order 0 and 1): front end byte-identical to the COM path's (C1-C5).
 * Then each test is run again with ITS check mutated (the validity field ignored, or the live source replaced by a value
 * cached at build): it must FAIL. A test that passes mutated is reported "DOES NOT BITE" and fails the suite.
 *
 * H-A adapter: H-A's packet code (runtime/native/sa2v_packet.c, sa2v_chunkdraw.c) does not exist yet, so the packet
 * build / validity / use / front-end post-state write below is a REFERENCE STUB written against sa2v_packet.h, and the
 * game-side sources (parameter list, handler globals, texture lists, light / matrix sources, node table, cache epoch,
 * rt_epoch) are a simulated "world". Each stub function is marked [H-A] with the function that replaces it; tests that
 * depend on front-end behaviour H-A has not added yet (res_gen bump for IB / VS / PS, rt_epoch) are marked PENDING H-A
 * and are expected to fail against today's sa2v_d3d9.c (they are reported, not counted, until H-A lands).
 * Build/run: make -C runtime test-packet (tools/timed focused-test). */
#include "sa2v_rt.h"
#include "sa2v_state.h"
#include "sa2v_com.h"
#include "sa2v_d3d9.h"
#include "sa2v_gfx_tap.h"
#include "sa2v_packet.h"
#define SA2V_PKT_HAVE_RT_EPOCH 1   /* H-A: sa2v_d3d9.rt_epoch exists (identity of the bound targets, P-C1) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------------------------------------ runtime harness */
#define WIN_LO 0x200000u
#define WIN_HI 0x1200000u
#define STACK_TOP 0x300000u
#define SCRATCH 0x1000000u
#define COMBASE 0x1100000u
#define DT (SCRATCH + 0x8000u)
static uint8_t *g_mem; static sa2v_rt g_rt; static uint8_t g_state[4096]; static sa2v_com g_com; static sa2v_d3d9 g_d3;
static int g_traps;
static void on_trap(sa2v_rt *rt) { (void)rt; g_traps++; }
static uint32_t callv(const char *dll, const char *name, unsigned n, const uint32_t *args) {
    int slot = sa2v_find_import(dll, name);
    if (slot < 0) { printf("  no import %s!%s\n", dll, name); g_traps++; return 0; }
    uint32_t esp0 = sa2v_state_get(g_state, SA2V_OFF_ESP), esp = esp0 - 4u * n - 4u;
    for (unsigned i = 0; i < n; i++) sa2v_wr32(&g_rt, esp + 4u + 4u * i, args[i]);
    sa2v_wr32(&g_rt, esp, 0xDEAD0001u);
    sa2v_state_set(g_state, SA2V_OFF_ESP, esp);
    sa2v_import_call(g_state, g_mem, (uint32_t)slot);
    sa2v_state_set(g_state, SA2V_OFF_ESP, esp0);
    return sa2v_state_get(g_state, SA2V_OFF_EAX);
}
static uint32_t com_callv(uint32_t obj, unsigned slot, unsigned n, const uint32_t *args) {     /* stdcall COM method */
    uint32_t vt = sa2v_rd32(&g_rt, obj), target = sa2v_rd32(&g_rt, vt + 4 * slot);
    uint32_t esp0 = sa2v_state_get(g_state, SA2V_OFF_ESP), esp = esp0 - 4u * n - 8u, p = esp;
    sa2v_wr32(&g_rt, p, 0xBEEF0002u); p += 4; sa2v_wr32(&g_rt, p, obj); p += 4;
    for (unsigned i = 0; i < n; i++) sa2v_wr32(&g_rt, p + 4 * i, args[i]);
    sa2v_state_set(g_state, SA2V_OFF_ESP, esp); sa2v_state_set(g_state, SA2V_OFF_ECX, 0x5555u);
    sa2v_thunk_dispatch(g_state, g_mem, target);
    uint32_t eax = sa2v_state_get(g_state, SA2V_OFF_EAX);
    sa2v_state_set(g_state, SA2V_OFF_ESP, esp0);
    return eax;
}
#define SCALL(obj, slot, ...) ({ uint32_t _a[] = {0, ##__VA_ARGS__}; com_callv(obj, slot, (unsigned)(sizeof _a / 4 - 1), _a + 1); })
enum { S_Release = 2, S_Reset = 16, S_Present = 17, S_GetBackBuffer = 18, S_CreateTexture = 23, S_CreateVolume = 24, S_CreateCube = 25,
       S_CreateVB = 26, S_CreateIB = 27, S_SetRT = 37, S_BeginScene = 41, S_EndScene = 42, S_SetRS = 57, S_SetTexture = 65, S_SetSS = 69,
       S_DrawPrim = 81, S_CreateDecl = 86, S_SetDecl = 87, S_CreateVS = 91, S_SetVS = 92, S_SetVSF = 94, S_SetStream = 100,
       S_CreatePS = 106, S_SetPS = 107, S_SetPSF = 109, S_TexLockRect = 19, S_TexUnlockRect = 20, S_GetSurfaceLevel = 18,
       S_BufLock = 11, S_BufUnlock = 12 };

/* ------------------------------------------------------------------------------------------------ hash log */
#define MAXREC 64
typedef struct { sa2v_hash_rec r[MAXREC]; uint32_t n, overflow; } hlog;
static FILE *g_dump;                                        /* --dump DIR: also write the records (SA2V_GFX_HASH format) */
static int hlog_sink(void *ctx, const void *p, uint32_t n) {
    hlog *l = (hlog *)ctx; const sa2v_hash_rec *r = (const sa2v_hash_rec *)p;
    if (g_dump && fwrite(p, 1, n, g_dump) != n) return -1;
    if (r->tag != SA2V_HASH_TAG_DRAW) return 0;
    if (l->n < MAXREC) l->r[l->n++] = *r; else l->overflow++;
    return 0;
}
static sa2v_gfx_hash *g_hash;

/* ------------------------------------------------------------------------------------------------ the simulated world */
/* parameter-list entry kinds of the mesh set (0x42BDB0 reads these bytes): F1 flips one byte of each */
enum { PL_DIFFUSE = 0, PL_BLEND_SRC = 4, PL_BLEND_DST = 5, PL_ALPHA_REF = 6, PL_CULL = 7, PL_TEXIDX = 8, PL_ADDRU = 9, PL_LEN = 10 };
/* global words the handlers read (H-A's census replaces this list): F2 flips each */
enum { G_ALPHATEST = 0, G_ZWRITE, G_MATSCALE, G_TEXLIST, G_N };
/* constant lanes (VS registers) */
enum { R_MODEL = 0, R_UV = 4, R_MORPH = 6, R_LIGHT = 8, R_FOG = 11, R_MAT = 12, R_GAME = 40, P_MAT = 1 };
typedef struct {
    uint32_t dev, bb;                       /* device, back buffer surface */
    uint8_t  plist[PL_LEN];
    uint32_t glob[G_N];
    uint32_t texlist[2][4];                 /* texture COM addresses */
    uint32_t texlist_addr[2];               /* guest "addresses" of the two lists (V4 hashes the pointer) */
    uint32_t anim;
    float    light[3][4], fog[4];           /* FRAME sources */
    float    model[4][4], uv[2][4], morph[4];   /* DRAW sources */
    uint32_t light_mode, tier;              /* shader selection (V6) */
    uint32_t node_key, node_stamp, map_epoch, rt_epoch;   /* stub sources of V7 / V2 / V5 [H-A] */
    uint32_t vb, vb_off, node_start, node_count, decl, vs[4], ps[4];
    uint32_t extra_ib, extra_cube, extra_vol, mask_rt;
} world;
static world W;

static uint32_t put_shader(uint32_t at, uint32_t version, uint32_t salt) {
    uint32_t p = at;
    sa2v_wr32(&g_rt, p, version); p += 4;
    sa2v_wr32(&g_rt, p, 0x0200001Fu); p += 4; sa2v_wr32(&g_rt, p, 0x80000000u | salt); p += 4; sa2v_wr32(&g_rt, p, 0x900F0000u); p += 4;
    sa2v_wr32(&g_rt, p, 0x0000FFFFu); p += 4;
    return at;
}
static void put_decl(uint32_t at) {
    uint8_t b[24] = {0};
    b[4] = 2; b[10] = 12; b[12] = 1; b[14] = 5; b[16] = 0xFF; b[20] = 17;
    sa2v_wr(&g_rt, at, b, 24);
}
static uint32_t mk_tex(uint32_t w) { SCALL(W.dev, S_CreateTexture, w, w, 1, 0, 21, 1, DT + 0x20, 0); return sa2v_rd32(&g_rt, DT + 0x20); }
static uint32_t mk_vb(void) { SCALL(W.dev, S_CreateVB, 24u * 600u, 8, 0, 0, DT + 0x20, 0); return sa2v_rd32(&g_rt, DT + 0x20); }
static uint32_t mk_decl(void) { put_decl(DT + 0x600); SCALL(W.dev, S_CreateDecl, DT + 0x600, DT + 0x20); return sa2v_rd32(&g_rt, DT + 0x20); }
static uint32_t mk_vs(uint32_t salt) { put_shader(DT + 0x700, 0xFFFE0300u, salt); SCALL(W.dev, S_CreateVS, DT + 0x700, DT + 0x20); return sa2v_rd32(&g_rt, DT + 0x20); }
static uint32_t mk_ps(uint32_t salt) { put_shader(DT + 0x700, 0xFFFF0300u, salt); SCALL(W.dev, S_CreatePS, DT + 0x700, DT + 0x20); return sa2v_rd32(&g_rt, DT + 0x20); }
static uint32_t mk_ib(void) { SCALL(W.dev, S_CreateIB, 600, 8, 101, 0, DT + 0x20, 0); return sa2v_rd32(&g_rt, DT + 0x20); }
static uint32_t mk_cube(void) { SCALL(W.dev, S_CreateCube, 8, 1, 0, 21, 1, DT + 0x20, 0); return sa2v_rd32(&g_rt, DT + 0x20); }
static uint32_t mk_vol(void) { SCALL(W.dev, S_CreateVolume, 4, 4, 4, 1, 0, 21, 1, DT + 0x20, 0); return sa2v_rd32(&g_rt, DT + 0x20); }
static uint32_t fe_id(uint32_t addr) { return addr ? sa2v_d3d9_idx(&g_d3, addr) : 0u; }   /* object index + 1 */

/* the test's own scene / target calls: the stub rt_epoch follows the contract (SetRenderTarget / SetDepthStencilSurface /
 * Reset / BeginScene bump it) [H-A: sa2v_d3d9.rt_epoch, bumped by the front end itself] */
static void begin_scene(void) { SCALL(W.dev, S_BeginScene); W.rt_epoch++; }
static void end_scene(void) { SCALL(W.dev, S_EndScene); }
static void set_rt(uint32_t surf) { SCALL(W.dev, S_SetRT, 0, surf); W.rt_epoch++; }

static const sa2v_gfx_backend *g_setup_be;                 /* NULL = the hash backend g_hash */
static void world_setup(void) {
    free(g_mem); g_mem = (uint8_t *)calloc(WIN_HI, 1);
    sa2v_rt_init(&g_rt, g_mem, WIN_LO, WIN_HI, 0x400000, 0x500000, 0x600000, 0x1000000);
    sa2v_rt_set_current(&g_rt);
    memset(g_state, 0, sizeof g_state); sa2v_state_set(g_state, SA2V_OFF_ESP, STACK_TOP);
    memset(&g_com, 0, sizeof g_com);
    sa2v_com_attach(&g_com, &g_rt, COMBASE);
    g_rt.on_trap = on_trap;
    sa2v_gfx_backend hb = sa2v_gfx_hash_backend(g_hash);
    sa2v_d3d9_attach(&g_d3, &g_com, g_setup_be ? g_setup_be : &hb);
    memset(&W, 0, sizeof W);
    uint32_t d3d = callv("d3d9.dll", "Direct3DCreate9", 1, (const uint32_t[]){32});
    uint32_t pp = DT + 0x100;
    sa2v_fill(&g_rt, pp, 0, 56);
    sa2v_wr32(&g_rt, pp, 960); sa2v_wr32(&g_rt, pp + 4, 544); sa2v_wr32(&g_rt, pp + 8, 22); sa2v_wr32(&g_rt, pp + 12, 1);
    sa2v_wr32(&g_rt, pp + 24, 1); sa2v_wr32(&g_rt, pp + 32, 1); sa2v_wr32(&g_rt, pp + 36, 1); sa2v_wr32(&g_rt, pp + 40, 75);
    SCALL(d3d, 16, 0, 1, 0, 0x40, pp, DT + 0x40);
    W.dev = sa2v_rd32(&g_rt, DT + 0x40);
    SCALL(W.dev, S_GetBackBuffer, 0, 0, 0, DT + 0x44); W.bb = sa2v_rd32(&g_rt, DT + 0x44);
    for (int l = 0; l < 2; l++) for (int i = 0; i < 4; i++) W.texlist[l][i] = mk_tex(8u << (i & 1));
    W.texlist_addr[0] = 0x1AF0000u; W.texlist_addr[1] = 0x1AF0100u;
    W.vb = mk_vb(); W.decl = mk_decl();
    for (uint32_t i = 0; i < 4; i++) { W.vs[i] = mk_vs(i); W.ps[i] = mk_ps(i); }
    W.extra_ib = mk_ib(); W.extra_cube = mk_cube(); W.extra_vol = mk_vol();
    SCALL(W.dev, S_CreateTexture, 64, 64, 1, 1, 21, 0, DT + 0x24, 0);              /* render-target texture (shadow mask) */
    SCALL(sa2v_rd32(&g_rt, DT + 0x24), S_GetSurfaceLevel, 0, DT + 0x28); W.mask_rt = sa2v_rd32(&g_rt, DT + 0x28);
    static const uint8_t pl[PL_LEN] = {200, 150, 100, 255, 5, 6, 0x40, 3, 1, 1};
    memcpy(W.plist, pl, PL_LEN);
    W.glob[G_ALPHATEST] = 1; W.glob[G_ZWRITE] = 1; W.glob[G_MATSCALE] = 2; W.glob[G_TEXLIST] = 0;
    for (int i = 0; i < 3; i++) for (int j = 0; j < 4; j++) W.light[i][j] = 0.1f * (float)(i * 4 + j + 1);
    for (int j = 0; j < 4; j++) { W.fog[j] = 0.5f + (float)j; W.morph[j] = 0.25f * (float)j; W.uv[0][j] = (float)j; W.uv[1][j] = -(float)j; }
    for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) W.model[i][j] = i == j ? 1.0f : 0.0f;
    W.node_key = 0x2E00000u; W.node_stamp = 1; W.map_epoch = 1;
    W.vb_off = 0; W.node_start = 0; W.node_count = 40;
}

/* the COM path of one mesh set: what 0x42BDB0 (parameter list) + 0x41BAD0 (declaration) + 0x41BE30 (replay) issue */
static uint32_t set_tex(void) { return W.texlist[W.glob[G_TEXLIST] & 1][(W.plist[PL_TEXIDX] + W.anim) & 3]; }
static uint32_t set_si(void) { return (W.light_mode & 1) | (W.tier & 1) << 1; }
static void set_mat(float *m) { for (int j = 0; j < 4; j++) m[j] = (float)W.plist[PL_DIFFUSE + j] / 255.0f * (float)W.glob[G_MATSCALE]; }
typedef struct { uint16_t state; uint32_t value; } rsv;
static unsigned set_rs(rsv *o) {
    unsigned n = 0;
    o[n].state = 27; o[n++].value = W.plist[PL_BLEND_SRC] != 1;     /* ALPHABLENDENABLE */
    o[n].state = 19; o[n++].value = W.plist[PL_BLEND_SRC];          /* SRCBLEND */
    o[n].state = 20; o[n++].value = W.plist[PL_BLEND_DST];          /* DESTBLEND */
    o[n].state = 15; o[n++].value = W.glob[G_ALPHATEST];            /* ALPHATESTENABLE */
    o[n].state = 24; o[n++].value = W.plist[PL_ALPHA_REF];          /* ALPHAREF */
    o[n].state = 14; o[n++].value = W.glob[G_ZWRITE];               /* ZWRITEENABLE */
    o[n].state = 22; o[n++].value = W.plist[PL_CULL];               /* CULLMODE */
    return n;
}
static void put_consts(uint32_t slot, uint32_t reg, const float *v, uint32_t n) {
    sa2v_wr(&g_rt, DT + 0x1000, v, 16u * n); SCALL(W.dev, slot, reg, DT + 0x1000, n);
}
static void com_set(void *ctx) {
    (void)ctx;
    SCALL(W.dev, S_SetDecl, W.decl);
    SCALL(W.dev, S_SetStream, 0, W.vb, W.vb_off, 24);
    SCALL(W.dev, S_SetVS, W.vs[set_si()]); SCALL(W.dev, S_SetPS, W.ps[set_si()]);
    SCALL(W.dev, S_SetTexture, 0, set_tex());
    SCALL(W.dev, S_SetSS, 0, 1, W.plist[PL_ADDRU]); SCALL(W.dev, S_SetSS, 0, 5, 2);
    rsv rs[16]; unsigned n = set_rs(rs);
    for (unsigned i = 0; i < n; i++) SCALL(W.dev, S_SetRS, rs[i].state, rs[i].value);
    float m[4]; set_mat(m); put_consts(S_SetVSF, R_MAT, m, 1); put_consts(S_SetPSF, P_MAT, m, 1);
    put_consts(S_SetVSF, R_LIGHT, &W.light[0][0], 3); put_consts(S_SetVSF, R_FOG, W.fog, 1);
    put_consts(S_SetVSF, R_MODEL, &W.model[0][0], 4); put_consts(S_SetVSF, R_UV, &W.uv[0][0], 2); put_consts(S_SetVSF, R_MORPH, W.morph, 1);
    SCALL(W.dev, S_DrawPrim, 4, W.node_start, W.node_count);
}

/* ================================================================================================ H-A adapter (stub)
 * Everything from here to "end H-A adapter" is replaced by H-A's sa2v_packet.c / sa2v_chunkdraw.c functions. */
#ifndef SA2V_PKT_HAVE_HA
sa2v_pkt_stats sa2v_pkt_stats_g;
#endif
static uint32_t fnv(uint32_t h, const void *p, uint32_t n) { const uint8_t *b = (const uint8_t *)p; for (uint32_t i = 0; i < n; i++) h = (h ^ b[i]) * 16777619u; return h; }
/* [H-A] live validity of the set: H-A reads res_gen / cdw_map_epoch / rt_epoch from the runtime and hashes the guest bytes */
static void pk_live(sa2v_pkt_valid *v) {
    memset(v, 0, sizeof *v);
    v->res_gen = g_d3.res_gen;                                               /* V1: the real front end's */
    v->map_epoch = W.map_epoch;                                              /* V2 [H-A cdw_map_epoch] */
    v->plist_hash = fnv(fnv(2166136261u, W.plist, PL_LEN), W.glob, sizeof W.glob);   /* V3 [H-A: parameter list + census globals] */
    const uint32_t sel = W.glob[G_TEXLIST] & 1;
    uint32_t t = fnv(2166136261u, &W.texlist_addr[sel], 4); t = fnv(t, W.texlist[sel], sizeof W.texlist[sel]);
    v->tex_bind_gen = fnv(t, &W.anim, 4);                                    /* V4 [H-A] */
#ifdef SA2V_PKT_HAVE_RT_EPOCH
    v->rt_epoch = g_d3.rt_epoch;                                             /* V5 (H-A adds the field) */
#else
    v->rt_epoch = W.rt_epoch;                                                /* V5 stub: PENDING H-A */
#endif
    uint32_t s[4] = {W.light_mode, W.tier, W.vs[set_si()], W.ps[set_si()]};
    v->shader_gen = fnv(2166136261u, s, sizeof s);                          /* V6 [H-A] */
    v->node_stamp = W.node_stamp;                                            /* V7 [H-A 0x41C790 stamp] */
    v->key_dl = W.node_key;
}
/* [H-A] first mismatching validity field (1..7 = V1..V7), 0 = valid */
static int pk_check(const sa2v_pkt_valid *have, const sa2v_pkt_valid *live) {
    const uint32_t *a = (const uint32_t *)(const void *)have, *b = (const uint32_t *)(const void *)live;
    for (int k = 0; k < 7; k++) if (a[k] != b[k]) return k + 1;
    return 0;
}
/* lane sources (H-A's source table: index -> how the COM path computed the value) */
enum { SRC_LIGHT = 0, SRC_FOG, SRC_MODEL, SRC_UV, SRC_MORPH };
static const float *pk_src(uint16_t i) {
    switch (i) { case SRC_LIGHT: return &W.light[0][0]; case SRC_FOG: return W.fog; case SRC_MODEL: return &W.model[0][0];
                 case SRC_UV: return &W.uv[0][0]; default: return W.morph; }
}
static sa2v_pkt g_pkt; static int g_have_pkt;
static float g_built_lanes[SA2V_PKT_LANES][4][4];          /* lane values at build: what a broken packet would reuse */
static uint32_t g_built_gen[SA2V_COM_MAX_OBJ + 2u];         /* hash generations at build (mutations M_TEXSTORE / M_VBSTORE) */
static int g_mut;                                           /* the active mutation (0 = none) */
enum { M_NONE = 0, M_V1 = 1, M_V2, M_V3, M_V4, M_V5, M_V6, M_V7, M_V1V5 = 9,
       M_TEXSTORE = 10, M_VBSTORE, M_FRAMELANE, M_DRAWLANE, M_DELTA_DROP_LANE,
       M_C1_SKIP_RS = 20, M_C2_NO_DIRTY, M_C3_NO_ADDREF, M_C4_NO_STAT, M_C5_SKIP_LANE, M_REC_COUNT };
/* [H-A] build the packet for the set from what the COM path sets (the stub computes it from the same sources) */
static void pk_build(const sa2v_pkt_valid *live) {
    sa2v_pkt *p = &g_pkt; memset(p, 0, sizeof *p);
    p->v = *live;
    p->decl_id = fe_id(W.decl); p->vb_id = fe_id(W.vb); p->vb_offset = W.vb_off; p->vb_stride = 24;
    p->vs_id = fe_id(W.vs[set_si()]); p->ps_id = fe_id(W.ps[set_si()]);
    p->prim = 4; p->start = W.node_start; p->count = W.node_count;
    p->ntex = 1; p->tex[0].stage = 0; p->tex[0].sampler_key = (uint16_t)(W.plist[PL_ADDRU] | 2u << 8); p->tex[0].tex_id = fe_id(set_tex());
    rsv rs[16]; unsigned n = set_rs(rs);
    for (unsigned i = 0; i < n; i++) { p->rs_post[i].state = rs[i].state; p->rs_post[i].value = rs[i].value; }
    p->nrs = (uint8_t)n;
    p->ss_post[0].stage = 0; p->ss_post[0].type = 1; p->ss_post[0].value = W.plist[PL_ADDRU];
    p->ss_post[1].stage = 0; p->ss_post[1].type = 5; p->ss_post[1].value = 2; p->nss = 2;
    p->pipe_key = rs[1].value | rs[2].value << 4 | rs[3].value << 8 | rs[4].value << 12 | rs[6].value << 20;
    set_mat(p->static_f[0]);
    static const struct { uint8_t ps, kind; uint16_t reg, count, src; } L[] = {
        {0, SA2V_LANE_STATIC, R_MAT, 1, 0}, {1, SA2V_LANE_STATIC, P_MAT, 1, 0},
        {0, SA2V_LANE_FRAME, R_LIGHT, 3, SRC_LIGHT}, {0, SA2V_LANE_FRAME, R_FOG, 1, SRC_FOG},
        {0, SA2V_LANE_DRAW, R_MODEL, 4, SRC_MODEL}, {0, SA2V_LANE_DRAW, R_UV, 2, SRC_UV}, {0, SA2V_LANE_DRAW, R_MORPH, 1, SRC_MORPH} };
    p->nlanes = (uint8_t)(sizeof L / sizeof L[0]);
    for (unsigned i = 0; i < p->nlanes; i++) {
        p->lane[i].ps = L[i].ps; p->lane[i].src_kind = L[i].kind; p->lane[i].reg = L[i].reg; p->lane[i].count = L[i].count; p->lane[i].src_off = L[i].src;
        if (L[i].kind != SA2V_LANE_STATIC) memcpy(g_built_lanes[i], pk_src(L[i].src), 16u * L[i].count);
    }
    memcpy(g_built_gen, g_hash->gen, sizeof g_built_gen);
    g_have_pkt = 1;
}
/* [H-A + H-B] the packet draw: front-end post-state write (C1-C5: through the front end's own setter bodies, so refcounts,
 * dirty bits and stats are the COM path's) + one draw_packet record with the delta lanes (H-B's backend entry) */
static void fe_clear_dirty(sa2v_gfx_state *s) {             /* = sa2v_d3d9.c clear_dirty (static there) */
    const uint32_t c = s->dirty; if (!c) return; s->dirty = 0;
    if (c & SA2V_DIRTY_RS) memset(s->rs_dirty, 0, sizeof s->rs_dirty);
    if (c & SA2V_DIRTY_SAMPLERS) memset(s->ss_dirty, 0, sizeof s->ss_dirty);
    if (c & SA2V_DIRTY_TEXTURES) s->tex_dirty = 0;
    if (c & SA2V_DIRTY_STREAMS) s->stream_dirty = 0;
    if (c & SA2V_DIRTY_VSF) memset(s->vsf_dirty, 0, sizeof s->vsf_dirty);
    if (c & SA2V_DIRTY_PSF) memset(s->psf_dirty, 0, sizeof s->psf_dirty);
    if (c & SA2V_DIRTY_INTBOOL) s->vsi_dirty = s->psi_dirty = s->vsb_dirty = s->psb_dirty = 0;
}
static uint32_t delta_runs(uint8_t *out, uint32_t cap, int ps, uint8_t *nruns, const sa2v_pkt *p) {
    const sa2v_gfx_state *st = &g_d3.st; const uint32_t *dm = ps ? st->psf_dirty : st->vsf_dirty;
    float (*regs)[4] = ps ? g_d3.st.psf : g_d3.st.vsf;
    uint32_t at = 0; *nruns = 0;
    const uint32_t lim = ps ? 224u : SA2V_GFX_VS_F;
    for (uint32_t r = 0; r < lim;) {
        int dirty = (st->dirty & (ps ? SA2V_DIRTY_PSF : SA2V_DIRTY_VSF)) && (dm[r >> 5] >> (r & 31u) & 1u);
        if (!dirty) { r++; continue; }
        uint32_t e = r; while (e < lim && (dm[e >> 5] >> (e & 31u) & 1u)) e++;
        uint16_t reg = (uint16_t)r, cnt = (uint16_t)(e - r);
        if (at + 4u + 16u * cnt > cap) break;
        memcpy(out + at, &reg, 2); memcpy(out + at + 2, &cnt, 2); memcpy(out + at + 4, regs[r], 16u * cnt);
        at += 4u + 16u * cnt; (*nruns)++; r = e;
    }
    return at;
}
/* mutant bookkeeping: what the real setter counts (COUNT_SET + the DISPSTAT per-kind counters setk[k], added by 2c8e0df2 2026-11-05; the C4 byte compare
 * covers the whole stats struct, so a mutant that only touched sets / sets_redundant differed in setk[] and was reported as C4 instead of its own class) */
static void mut_count(sa2v_d3d9 *d, unsigned k, int changed) {
    d->stats.sets++; if (!changed) d->stats.sets_redundant++;
    d->stats.setk[k][0]++; if (!changed) d->stats.setk[k][1]++;
}
/* the same for a constant-register set (set_consts_src: sets += count, setk[4] += count, setk[5] per call) */
static void mut_count_consts(sa2v_d3d9 *d, unsigned count, int changed) {
    d->stats.sets += count ? count : 1u; d->stats.sets_redundant += changed ? 0u : count;
    d->stats.setk[4][0] += count; d->stats.setk[4][1] += changed ? 0u : count; d->stats.setk[5][0]++; if (!changed) d->stats.setk[5][1]++;
}
static void pk_draw(void *ctx) {
    (void)ctx;
    const sa2v_pkt *p = &g_pkt; sa2v_d3d9 *d = &g_d3;
    sa2v_d3d9_fe_set_decl_id(d, p->decl_id);
    sa2v_d3d9_fe_set_stream_id(d, 0, p->vb_id, p->vb_offset, p->vb_stride);
    SCALL(W.dev, S_SetVS, g_com.objs[p->vs_id - 1u].addr); SCALL(W.dev, S_SetPS, g_com.objs[p->ps_id - 1u].addr);
    for (unsigned i = 0; i < p->ntex; i++) {
        if (g_mut == M_C3_NO_ADDREF) { if (d->st.tex[p->tex[i].stage] != p->tex[i].tex_id) { d->st.tex[p->tex[i].stage] = p->tex[i].tex_id; d->st.tex_dirty |= 1u; d->st.dirty |= SA2V_DIRTY_TEXTURES; mut_count(d, 2, 1); } else mut_count(d, 2, 0); }
        else sa2v_d3d9_fe_set_texture_id(d, p->tex[i].stage, p->tex[i].tex_id);
    }
    for (unsigned i = 0; i < p->nss; i++) sa2v_d3d9_fe_set_sampler(d, p->ss_post[i].stage, p->ss_post[i].type, p->ss_post[i].value);
    for (unsigned i = 0; i < p->nrs; i++) {
        if (g_mut == M_C1_SKIP_RS && i == 6) { mut_count(d, 0, 0); continue; }
        sa2v_d3d9_fe_set_rs(d, p->rs_post[i].state, p->rs_post[i].value);
    }
    for (unsigned i = 0; i < p->nlanes; i++) {
        const sa2v_pkt_lane *L = &p->lane[i];
        const float *v = L->src_kind == SA2V_LANE_STATIC ? p->static_f[L->src_off] : pk_src(L->src_off);
        if ((g_mut == M_FRAMELANE && L->src_kind == SA2V_LANE_FRAME) || (g_mut == M_DRAWLANE && L->src_kind == SA2V_LANE_DRAW)) v = &g_built_lanes[i][0][0];
        if (g_mut == M_C5_SKIP_LANE && L->src_kind == SA2V_LANE_DRAW && L->reg == R_MORPH) { mut_count_consts(d, L->count, 0); continue; }
        if (g_mut == M_DELTA_DROP_LANE && L->reg == R_MORPH && !L->ps) {   /* R5 done wrong: into st without a dirty bit AND no delta run */
            int ch = memcmp(d->st.vsf[R_MORPH], v, 16) != 0;
            memcpy(d->st.vsf[R_MORPH], v, 16); mut_count_consts(d, 1, ch);
            continue;
        }
        sa2v_wr(&g_rt, DT + 0x1000, v, 16u * L->count);
        const uint32_t a[3] = {L->reg, DT + 0x1000, L->count};
        sa2v_d3d9_fe_set_consts(&g_rt, d, L->ps, a);
    }
    /* the ring record + delta (H-B), handed to the backend's draw_packet */
    sa2v_pkt_record r; memset(&r, 0, sizeof r);
    r.vs_id = p->vs_id; r.ps_id = p->ps_id; r.decl_id = p->decl_id; r.vb_id = p->vb_id; r.vb_offset = p->vb_offset; r.vb_stride = p->vb_stride;
    r.pipe_key = p->pipe_key; r.prim = p->prim; r.start = p->start; r.count = p->count + (g_mut == M_REC_COUNT); r.ntex = p->ntex;
    memcpy(r.tex, p->tex, sizeof r.tex);
    static uint8_t delta[16u * 4096u];
    uint32_t n = delta_runs(delta, sizeof delta, 0, &r.ndelta_vs, p);
    n += delta_runs(delta + n, sizeof delta - n, 1, &r.ndelta_ps, p);
    if (g_mut != M_C4_NO_STAT) d->stats.draws++;
    r.pipe_cache = 1;
    if (d->be.draw_packet) d->be.draw_packet(d->be.ctx, &d->st, &r, n ? delta : NULL, n);   /* H-B rule R4: the use path checks it */
    else g_traps++;
    if (g_mut != M_C2_NO_DIRTY) fe_clear_dirty(&d->st);
}
/* storage generation the "backend" resolves for a packet draw: at apply time (correct) or cached at build (mutations) */
static uint32_t pk_gen_of(void *ctx, int packet, uint32_t id, uint32_t own) {
    (void)ctx;
    if (!packet || !id || id > SA2V_COM_MAX_OBJ + 1u || !g_have_pkt) return own;
    if (g_mut == M_TEXSTORE && id == g_pkt.tex[0].tex_id) return g_built_gen[id];
    if (g_mut == M_VBSTORE && id == g_pkt.vb_id) return g_built_gen[id];
    return own;
}
/* ------------------------------------------------------------------------- end H-A adapter */

/* one use of the set by "chunkdraw": packet if valid, else the COM path (the rebuild draw IS the COM draw) + build */
static int g_use_packets, g_verify_order = -1, g_verify_bad, g_verify_runs, g_verify_code; static char g_verify_why[200];
static void use_set(void) {
    if (!g_use_packets || !g_d3.be.draw_packet) { com_set(NULL); return; }        /* R4 */
    sa2v_pkt_valid live; pk_live(&live);
    if (!g_have_pkt || g_pkt.v.key_dl != live.key_dl) { com_set(NULL); pk_build(&live); sa2v_pkt_stats_g.built++; sa2v_pkt_stats_g.rebuilt[0]++; return; }
    sa2v_pkt_valid chk = live;
    const uint32_t *hv = (const uint32_t *)(const void *)&g_pkt.v; uint32_t *cv = (uint32_t *)(void *)&chk;
    if (g_mut >= M_V1 && g_mut <= M_V7) cv[g_mut - 1] = hv[g_mut - 1];               /* the mutated check ignores its field */
    if (g_mut == M_V1V5) { cv[0] = hv[0]; cv[4] = hv[4]; }
    int k = pk_check(&g_pkt.v, &chk);
    if (k) { sa2v_pkt_stats_g.rebuilt[k]++; sa2v_pkt_stats_g.built++; com_set(NULL); pk_build(&live); return; }
    sa2v_pkt_stats_g.used++;
    if (g_verify_order >= 0) {
        sa2v_fe_verify_out o;
        int r = sa2v_fe_verify_draw(&g_d3, com_set, pk_draw, NULL, g_verify_order, NULL, 0, &o);
        g_verify_runs++; sa2v_pkt_stats_g.coherence_checks++;
        if (r) { if (!g_verify_bad++) { snprintf(g_verify_why, sizeof g_verify_why, "%s", o.why); g_verify_code = r; } sa2v_pkt_stats_g.coherence_bad++; }
    } else pk_draw(NULL);
}

/* ------------------------------------------------------------------------------------------------ scenarios */
typedef struct { const char *name; void (*flip)(int sub); int nsub; int expect_k; int expect_k2; int mut; const char *pending; } ftest;
typedef struct { hlog log; sa2v_pkt_stats before, after; int traps; } run_out;
static hlog g_log;
static void run_scenario(const ftest *t, int sub, int packets, int verify_order, run_out *o) {
    memset(&g_log, 0, sizeof g_log);
    sa2v_gfx_hash_init(g_hash, NULL, hlog_sink, &g_log);
    g_hash->gen_of = pk_gen_of;
    g_traps = 0; g_have_pkt = 0; memset(&sa2v_pkt_stats_g, 0, sizeof sa2v_pkt_stats_g);
    g_use_packets = packets; g_verify_order = verify_order;
    world_setup();
    begin_scene();
    use_set(); use_set();
    o->before = sa2v_pkt_stats_g;
    t->flip(sub);
    use_set(); use_set();
    end_scene();
    SCALL(W.dev, S_Present, 0, 0, 0, 0);
    o->after = sa2v_pkt_stats_g; o->log = g_log; o->traps = g_traps;
    g_verify_order = -1;
}
/* returns the number of failed checks; why = the first */
static int check_test(const ftest *t, int sub, int verify, char *why, unsigned whyn) {
    static run_out a, b;
    int fails = 0; why[0] = 0;
#define FAILF(...) do { if (!fails++) snprintf(why, whyn, __VA_ARGS__); } while (0)
    run_scenario(t, sub, 0, -1, &a);
    run_scenario(t, sub, 1, -1, &b);
    if (a.traps || b.traps) FAILF("trap: %s", g_rt.trap_msg);
    if (a.log.n != b.log.n || a.log.overflow || b.log.overflow) FAILF("draws: com %u packet %u", a.log.n, b.log.n);
    for (uint32_t i = 0; i < a.log.n && i < b.log.n; i++) {
        uint32_t m = sa2v_gfx_hash_cmp(&a.log.r[i], &b.log.r[i]);
        if (m) { char f[96]; FAILF("draw %u: resolved state differs in %s", i, sa2v_gfx_hash_fields(m, f, sizeof f)); break; }
        if (b.log.r[i].f[SA2V_HF_CONSIST]) { FAILF("draw %u: CONSIST %#x", i, b.log.r[i].f[SA2V_HF_CONSIST]); break; }
    }
    uint32_t dk[8]; uint32_t others = 0;
    for (int k = 0; k < 8; k++) dk[k] = b.after.rebuilt[k] - b.before.rebuilt[k];
    const uint32_t used = b.after.used - b.before.used;
    if (t->expect_k) {
        const int got = dk[t->expect_k] ? t->expect_k : (t->expect_k2 && dk[t->expect_k2]) ? t->expect_k2 : 0;
        for (int k = 1; k < 8; k++) if (k != got) others += dk[k];
        if (!got || dk[got] != 1) FAILF("expected one rebuild by V%d%s, got rebuilt[1..7] = %u %u %u %u %u %u %u", t->expect_k,
                                        t->expect_k2 ? " (or V5)" : "", dk[1], dk[2], dk[3], dk[4], dk[5], dk[6], dk[7]);
        else if (others) FAILF("unexpected extra rebuilds (%u)", others);
        else if (used != 1) FAILF("packet not reused after the rebuild (used %u)", used);
    } else {
        for (int k = 1; k < 8; k++) others += dk[k];
        if (others) FAILF("content change rebuilt the packet (rebuilt[1..7] = %u %u %u %u %u %u %u): it must not need invalidation",
                          dk[1], dk[2], dk[3], dk[4], dk[5], dk[6], dk[7]);
        else if (used != 2) FAILF("packet not used after the change (used %u)", used);
    }
    if (verify) for (int order = 0; order < 2; order++) {
        static run_out v;
        g_verify_bad = 0; g_verify_runs = 0; g_verify_why[0] = 0;
        run_scenario(t, sub, 1, order, &v);
        if (!g_verify_runs) FAILF("verify order %d: no packet use was verified", order);
        if (g_verify_bad) FAILF("verify order %d: %d of %d packet draws incoherent: %s", order, g_verify_bad, g_verify_runs, g_verify_why);
    }
    return fails;
#undef FAILF
}

/* ------------------------------------------------------------------------------------------------ the flips */
static const uint8_t k_pl_kinds[] = {PL_DIFFUSE, PL_DIFFUSE + 3, PL_BLEND_SRC, PL_BLEND_DST, PL_ALPHA_REF, PL_CULL, PL_TEXIDX, PL_ADDRU};
static void f1(int s) { W.plist[k_pl_kinds[s]] ^= 1u; }                                   /* one byte of each entry kind */
static void f2(int s) { W.glob[s] ^= 1u; }                                                 /* each handler global */
static void f3(int s) { (void)s; uint32_t sel = W.glob[G_TEXLIST] & 1, i = (W.plist[PL_TEXIDX] + W.anim) & 3;
                        uint32_t t = W.texlist[sel][i]; W.texlist[sel][i] = W.texlist[sel][(i + 1) & 3]; W.texlist[sel][(i + 1) & 3] = t; }
static void f4(int s) { (void)s; W.anim++; }
static void f5(int s) {                                                                    /* re-upload the bound texture */
    (void)s; uint32_t t = set_tex();
    SCALL(t, S_TexLockRect, 0, DT + 0x80, 0, 0);
    uint32_t bits = sa2v_rd32(&g_rt, DT + 0x84);
    if (bits) sa2v_fill(&g_rt, bits, 0x5A, 16);
    SCALL(t, S_TexUnlockRect, 0);
}
static void f6(int s) {                                                                    /* lock + write the VB */
    (void)s; SCALL(W.vb, S_BufLock, 0, 0, DT + 0x88, 0);
    uint32_t p = sa2v_rd32(&g_rt, DT + 0x88);
    if (p) sa2v_fill(&g_rt, p + 24u * W.node_start, 0x33, 24u * 8u);
    SCALL(W.vb, S_BufUnlock);
}
static void f7(int s) { if (s < 3) W.light[s][1] += 0.5f; else W.fog[2] -= 0.25f; }        /* each light / ambient / fog constant */
static void f8(int s) { (void)s; W.light_mode ^= 1u; }
static void f9(int s) { (void)s; W.tier ^= 1u; }
static void f10(int s) { (void)s; W.model[3][0] += 10.0f; W.model[3][2] -= 3.0f; }
static void f11(int s) { (void)s; W.uv[0][3] += 0.125f; }
static void f12(int s) { (void)s; W.morph[1] = 0.75f; }
/* F13: destroy + recreate at the same COM index, per kind (texture, cube, volume, VB, IB, decl, VS, PS) */
static int g_f13_same_index;
static void f13(int s) {
    uint32_t old = 0, neu = 0;
    switch (s) {
    case 0: old = set_tex(); SCALL(W.dev, S_SetTexture, 0, 0); SCALL(old, S_Release); neu = mk_tex(8u << (((W.plist[PL_TEXIDX] + W.anim) & 3) & 1)); break;
    case 1: old = W.extra_cube; SCALL(old, S_Release); neu = W.extra_cube = mk_cube(); break;
    case 2: old = W.extra_vol; SCALL(old, S_Release); neu = W.extra_vol = mk_vol(); break;
    case 3: old = W.vb; SCALL(W.dev, S_SetStream, 0, 0, 0, 0); SCALL(old, S_Release); neu = W.vb = mk_vb(); break;
    case 4: old = W.extra_ib; SCALL(old, S_Release); neu = W.extra_ib = mk_ib(); break;
    case 5: old = W.decl; SCALL(W.dev, S_SetDecl, 0); SCALL(old, S_Release); neu = W.decl = mk_decl(); break;
    case 6: old = W.vs[set_si()]; SCALL(W.dev, S_SetVS, 0); SCALL(old, S_Release); neu = W.vs[set_si()] = mk_vs(set_si()); break;
    default: old = W.ps[set_si()]; SCALL(W.dev, S_SetPS, 0); SCALL(old, S_Release); neu = W.ps[set_si()] = mk_ps(set_si()); break;
    }
    g_f13_same_index = old == neu;
}
static void f14(int s) { (void)s; W.map_epoch++; W.vb_off += 24u * 60u; }                 /* 0x41C150 clear: the lists move */
static void f15(int s) { (void)s; W.node_stamp++; W.node_count = 33; W.node_start = 6; }  /* node rebuilt at the same address */
static void f16(int s) { (void)s; set_rt(W.mask_rt); }                                   /* shadow / mask scene target */
static void f17(int s) { (void)s; end_scene(); SCALL(W.dev, S_Reset, DT + 0x100); W.rt_epoch++; begin_scene(); }
/* X1 (H-B rules R2 / R5, not in table V): between two uses the game writes a constant OUTSIDE the packet's lanes (COM call,
 * dirty bit) and a DRAW lane changes; every changed register must reach the backend through st's dirty masks or a delta run.
 * Mutation: the packet writes a lane into st without its dirty bit and without a delta run (R5 done wrong) */
static void x1(int s) { (void)s; float v[4] = {1, 2, 3, 4}; put_consts(S_SetVSF, R_GAME, v, 1); W.morph[3] += 2.0f; }

static const char *const k_f1_names[] = {"diffuse.r", "diffuse.a", "blend src", "blend dst", "alpha ref", "cull", "texture index", "sampler addressU"};
static const char *const k_f2_names[] = {"alpha-test global", "z-write global", "material scale global", "texture-list selection global"};
static const char *const k_f7_names[] = {"light direction", "light colour", "ambient", "fog colour"};
static const char *const k_f13_names[] = {"texture", "cube", "volume", "VB", "IB", "decl", "VS", "PS"};

static const ftest k_tests[] = {
    {"F1 parameter-list byte", f1, 8, 3, 0, M_V3, "[H-A] parameter-list layout"},
    {"F2 handler global", f2, G_N, 3, 0, M_V3, "[H-A] census of handler reads"},
    {"F3 texlist entry swap", f3, 1, 4, 0, M_V4, NULL},
    {"F4 texture animation index", f4, 1, 4, 0, M_V4, NULL},
    {"F5 texture re-upload", f5, 1, 0, 0, M_TEXSTORE, NULL},
    {"F6 VB lock + write", f6, 1, 0, 0, M_VBSTORE, NULL},
    {"F7 light / ambient / fog", f7, 4, 0, 0, M_FRAMELANE, NULL},
    {"F8 light-mode global", f8, 1, 6, 0, M_V6, NULL},
    {"F9 renderer tier", f9, 1, 6, 0, M_V6, NULL},
    {"F10 model matrix", f10, 1, 0, 0, M_DRAWLANE, NULL},
    {"F11 UV scroll step", f11, 1, 0, 0, M_DRAWLANE, NULL},
    {"F12 morph weight", f12, 1, 0, 0, M_DRAWLANE, NULL},
    {"F13 destroy + recreate", f13, 8, 1, 0, M_V1, NULL},
    {"F14 0x41C150 cache clear", f14, 1, 2, 0, M_V2, "[H-A] cdw_map_epoch + SA2V_CHUNKDRAW_FORCECLEAR"},
    {"F15 node rebuilt at same address", f15, 1, 7, 0, M_V7, "[H-A] 0x41C790 node stamp"},
    {"F16 render-target switch", f16, 1, 5, 0, M_V5, "[H-A] sa2v_d3d9.rt_epoch"},
    {"F17 device Reset", f17, 1, 1, 5, M_V1V5, "[H-A] rt_epoch / res_gen bump in Reset"},
    {"X1 game constant + lane, R2/R5", x1, 1, 0, 0, M_DELTA_DROP_LANE, NULL},
};
/* sub-cases that need front-end changes H-A has not made yet: expected to fail today */
static int pending_ha(const ftest *t, int sub) {
    (void)t; (void)sub;   /* none since H-A's front-end change (2026-10-28): res_gen is bumped for IB / VS / PS too */
    return 0;
}
static const char *sub_name(const ftest *t, int s) {
    if (t->flip == f1) return k_f1_names[s];
    if (t->flip == f2) return k_f2_names[s];
    if (t->flip == f7) return k_f7_names[s];
    if (t->flip == f13) return k_f13_names[s];
    return "";
}

/* negative controls of the coherence verify mode: each broken post-state write must be caught with its C class */
typedef struct { const char *name; int mut; int expect; int x1flip; } nctl;
static const nctl k_nctl[] = {
    {"C1 one render state not written", M_C1_SKIP_RS, 1}, {"C2 dirty masks not cleared after the packet draw", M_C2_NO_DIRTY, 2},
    {"C3 texture bound without AddRef / Release", M_C3_NO_ADDREF, 3}, {"C4 stats.draws not advanced", M_C4_NO_STAT, 4},
    {"C5 one constant lane not written", M_C5_SKIP_LANE, 5},
    {"record count != the COM draw (front end equal)", M_REC_COUNT, 7},
    {"lane in st without dirty bit or delta run (CONSIST)", M_DELTA_DROP_LANE, 8, 1},
};
/* between the two uses the game changes state OUTSIDE the packet (another object's draw state), so a post-state write the
 * packet skips is visible: cull and blend enable, the stage-0 texture, the morph / model lanes */
static void flip_c(int s) {
    (void)s;
    SCALL(W.dev, S_SetRS, 22, 1); SCALL(W.dev, S_SetRS, 27, (uint32_t)(W.plist[PL_BLEND_SRC] == 1));
    SCALL(W.dev, S_SetTexture, 0, W.texlist[1][3]);
    W.model[3][1] += 1.0f; W.morph[2] += 1.0f;
}

int main(int argc, char **argv) {
    g_hash = (sa2v_gfx_hash *)calloc(1, sizeof *g_hash);
    if (argc == 3 && !strcmp(argv[1], "--dump")) {      /* hash logs for tools/packet/hash_cmp.py: F10 COM / packets / mutated */
        static const char *const nm[3] = {"com.hash", "packet.hash", "packet_mutated.hash"};
        for (int i = 0; i < 3; i++) {
            char path[1024]; snprintf(path, sizeof path, "%s/%s", argv[2], nm[i]);
            g_dump = fopen(path, "wb"); if (!g_dump) { perror(path); return 2; }
            static run_out o; g_mut = i == 2 ? M_DRAWLANE : M_NONE;
            run_scenario(&k_tests[9], 0, i > 0, -1, &o);
            fclose(g_dump); g_dump = NULL; g_mut = M_NONE;
            printf("wrote %s (%u draw records)\n", path, o.log.n);
        }
        free(g_hash); free(g_mem); return 0;
    }
    int suite_fail = 0, npass = 0, nbite = 0, npend = 0, nsub = 0;
    char why[256], why2[256];
    printf("test_packet: table V flip tests (A = COM path, B = packets; resolved-state hash per draw; C1-C5 verify both orders)\n");
    for (unsigned ti = 0; ti < sizeof k_tests / sizeof k_tests[0]; ti++) {
        const ftest *t = &k_tests[ti];
        for (int s = 0; s < t->nsub; s++) {
            nsub++;
            g_mut = M_NONE; g_f13_same_index = 1;
            int f = check_test(t, s, 1, why, sizeof why);
            int same = g_f13_same_index;
            g_mut = t->mut;
            int fm = check_test(t, s, 0, why2, sizeof why2);
            g_mut = M_NONE;
            const int pend = pending_ha(t, s);
            const char *sn = sub_name(t, s);
            if (t->flip == f13 && !same) { printf("  %-34s %-28s INVALID: recreated object did not reuse the index\n", t->name, sn); suite_fail++; continue; }
            if (pend) {
                npend++;
                printf("  %-34s %-28s %s (PENDING H-A: %s)%s%s\n", t->name, sn, f ? "fails" : "PASSES NOW: drop the pending flag",
                       "res_gen bump for IB/VS/PS", f ? ": " : "", f ? why : "");
                continue;
            }
            if (f) { suite_fail++; printf("  %-34s %-28s FAIL: %s\n", t->name, sn, why); continue; }
            npass++;
            if (!fm) { suite_fail++; printf("  %-34s %-28s pass, but DOES NOT BITE (passes with its check mutated)\n", t->name, sn); continue; }
            nbite++;
            printf("  %-34s %-28s pass; mutated -> fails (%s)%s%s\n", t->name, sn, why2, t->pending ? "  stub: " : "", t->pending ? t->pending : "");
        }
    }
    printf("coherence verify negative controls (sa2v_fe_verify_draw must name the class)\n");
    {
        ftest t = {"ctl", flip_c, 1, 0, 0, 0, NULL}; static run_out v; int bad = 0;
        for (int order = 0; order < 2; order++) { g_mut = M_NONE; g_verify_bad = 0; g_verify_runs = 0; run_scenario(&t, 0, 1, order, &v); bad += g_verify_bad || !g_verify_runs; }
        if (bad) suite_fail++;
        printf("  %-48s %s\n", "unmutated control scenario", bad ? "INCOHERENT (bad control)" : "coherent in both orders");
    }
    for (unsigned i = 0; i < sizeof k_nctl / sizeof k_nctl[0]; i++) {
        const nctl *c = &k_nctl[i];
        ftest t = {"ctl", c->x1flip ? x1 : flip_c, 1, 0, 0, 0, NULL};
        int got[2] = {0, 0}; char w[2][200] = {"", ""};
        for (int order = 0; order < 2; order++) {
            static run_out v;
            g_mut = c->mut; g_verify_bad = 0; g_verify_runs = 0; g_verify_why[0] = 0; g_verify_code = 0;
            run_scenario(&t, 0, 1, order, &v);
            got[order] = g_verify_bad ? g_verify_code : 0;
            snprintf(w[order], sizeof w[order], "%s", g_verify_why);
        }
        g_mut = M_NONE;
        const int ok = got[0] == c->expect && got[1] == c->expect;
        if (!ok) suite_fail++;
        printf("  %-48s %s (order 0: %s | order 1: %s)\n", c->name, ok ? "caught" : "NOT CAUGHT AS EXPECTED", w[0][0] ? w[0] : "-", w[1][0] ? w[1] : "-");
    }
    /* contract finding: BeginScene bumps rt_epoch (V5), so a packet cannot survive into the next frame */
    {
        memset(&g_log, 0, sizeof g_log); sa2v_gfx_hash_init(g_hash, NULL, hlog_sink, &g_log);
        memset(&sa2v_pkt_stats_g, 0, sizeof sa2v_pkt_stats_g); g_have_pkt = 0; g_use_packets = 1; g_verify_order = -1;
        world_setup();
        for (int fr = 0; fr < 4; fr++) { begin_scene(); use_set(); use_set(); end_scene(); SCALL(W.dev, S_Present, 0, 0, 0, 0); }
        printf("contract note (P2/V5 as written): 4 frames x 2 uses: built %u, used %u, rebuilt by V5 %u -> a BeginScene bump makes every frame's first use a rebuild (HEADER_PROPOSALS P-2)\n",
               sa2v_pkt_stats_g.built, sa2v_pkt_stats_g.used, sa2v_pkt_stats_g.rebuilt[5]);
    }
    /* btrace path (tools/packet/btrace_hash.c): a scenario recorded through the tap (in front of the hash backend from the
     * device's creation on) and replayed into a second hash backend gives identical draw records, so traces of game runs
     * (SA2V_GFX_TAP) can be hashed offline; the re-upload must move TEX in the replayed records too */
    {
        FILE *tf = tmpfile();
        static hlog direct, replayed; memset(&direct, 0, sizeof direct); memset(&replayed, 0, sizeof replayed);
        sa2v_gfx_hash_init(g_hash, NULL, hlog_sink, &direct);
        sa2v_gfx_backend hb = sa2v_gfx_hash_backend(g_hash);
        sa2v_gfx_backend tb = sa2v_gfx_tap_backend(&hb, tf, 0);
        g_traps = 0; g_have_pkt = 0; g_use_packets = 1; g_verify_order = -1; g_mut = M_NONE;
        memset(&sa2v_pkt_stats_g, 0, sizeof sa2v_pkt_stats_g);
        g_setup_be = &tb; world_setup(); g_setup_be = NULL;
        begin_scene(); use_set(); use_set(); f5(0); use_set(); f13(0); use_set(); end_scene(); SCALL(W.dev, S_Present, 0, 0, 0, 0);
        g_use_packets = 0;
        fflush(tf); rewind(tf);
        sa2v_gfx_hash *h2 = (sa2v_gfx_hash *)calloc(1, sizeof *h2);
        sa2v_gfx_hash_init(h2, NULL, hlog_sink, &replayed);
        sa2v_gfx_backend b2 = sa2v_gfx_hash_backend(h2);
        sa2v_tap_replay_stats rs; int rr = sa2v_gfx_tap_replay(tf, &b2, 0, &rs);
        int same = rr == 0 && direct.n == 4 && replayed.n == direct.n && !g_traps && h2->packets == 2 && rs.by_kind[SA2V_TAP_DRAW_PACKET] == 2;
        for (uint32_t i = 0; same && i < direct.n; i++) if (sa2v_gfx_hash_cmp(&direct.r[i], &replayed.r[i])) same = 0;
        const int tex_moved = replayed.n == 4 && replayed.r[1].f[SA2V_HF_TEX] != replayed.r[2].f[SA2V_HF_TEX];
        if (!same || !tex_moved) suite_fail++;
        printf("tap round trip: %u direct / %u replayed draw records (%u packet draws recorded, %llu backend calls), %s; re-upload moves TEX: %s\n",
               direct.n, replayed.n, rs.by_kind[SA2V_TAP_DRAW_PACKET], (unsigned long long)rs.calls, same ? "all 16 fields identical" : "DIFFERENT",
               tex_moved ? "yes" : "NO");
        free(h2); fclose(tf);
        /* wrapper rule (lead, 2026-10-28): a table-copying wrapper offers draw_packet only when its inner can take one, and
         * forwards it with the INNER ctx; the recorder has none */
        sa2v_gfx_hash *hi = (sa2v_gfx_hash *)calloc(1, sizeof *hi); sa2v_gfx_hash_init(hi, NULL, NULL, NULL);
        sa2v_gfx_backend inner = sa2v_gfx_hash_backend(hi);                 /* has draw_packet, ctx = hi */
        sa2v_gfx_backend tp = sa2v_gfx_tap_backend(&inner, NULL, 0);
        sa2v_gfx_backend tn = sa2v_gfx_tap_backend(&sa2v_gfx_null_backend, NULL, 0);
        sa2v_gfx_hash *hw = (sa2v_gfx_hash *)calloc(1, sizeof *hw); sa2v_gfx_hash_init(hw, &sa2v_gfx_null_backend, NULL, NULL);
        sa2v_gfx_backend hn = sa2v_gfx_hash_backend(hw);
        sa2v_gfx_hash_init(hw, &inner, NULL, NULL); sa2v_gfx_backend hf = sa2v_gfx_hash_backend(hw);
        sa2v_rec rec; sa2v_rec_init(&rec, sa2v_rec_mem_sink, NULL); sa2v_gfx_backend rb = sa2v_rec_backend(&rec, &g_d3);
        sa2v_pkt_record pr; memset(&pr, 0, sizeof pr); pr.prim = 4; pr.count = 1;
        if (tp.draw_packet) tp.draw_packet(tp.ctx, &g_d3.st, &pr, NULL, 0);
        if (hf.draw_packet) hf.draw_packet(hf.ctx, &g_d3.st, &pr, NULL, 0);
        const int rule = tp.draw_packet && !tn.draw_packet && !hn.draw_packet && hf.draw_packet && !rb.draw_packet && hi->packets == 2;
        if (!rule) suite_fail++;
        printf("draw_packet wrapper rule: tap(inner with)=%s tap(null)=%s hash(null)=%s hash(inner with)=%s recorder=%s, inner ctx received %u of 2: %s\n",
               tp.draw_packet ? "fwd" : "-", tn.draw_packet ? "fwd" : "-", hn.draw_packet ? "fwd" : "-", hf.draw_packet ? "fwd" : "-",
               rb.draw_packet ? "fwd" : "-", hi->packets, rule ? "OK" : "WRONG");
        free(hi); free(hw);
    }
    printf("test_packet: %d sub-tests, %d pass and bite, %d PENDING H-A, %s\n", nsub, nbite, npend,
           suite_fail ? "FAILED" : "OK");
    (void)npass;
    free(g_hash); free(g_mem);
    return suite_fail ? 1 : 0;
}
