/* test_fefast.c: exactness of the front end's fe_fast path (run.cfg d3d_fe_fast=, runtime/d3d9/sa2v_d3d9.c, docs/FE_PERDRAW.md)
 * on the REAL D3D9 front end. A deterministic synthetic COM stream (through the thunk dispatcher, fast and unlocked paths)
 * shaped like the land table (per draw: texture / sampler / constant / stream / declaration setters, then DrawPrimitive)
 * plus resource churn: textures, VBs and declarations released while bound (deferred destroys), slots reused by objects of
 * another kind, stale handles (a released texture's address now holding a VB), level surfaces (parent != 0) passed to
 * SetTexture, misaligned / outside / NULL handles, AddRef / Release / GetTexture, Reset-free device lifetime.
 * Each defer_release setting (0, 1) runs fe_fast 0, 1 and 2; within a setting the gfx-tap files (every backend call, i.e.
 * what the GXM thread records) must be byte-identical and the front-end snapshots (state, dirty masks, refcounts, zombies,
 * stats) equal; mode 2 must count 0 mismatches. Usage: test_fefast [FRAMES=200] [SEED=1]; make -C runtime test-fefast. */
#include "sa2v_rt.h"
#include "sa2v_state.h"
#include "sa2v_com.h"
#include "sa2v_d3d9.h"
#include "sa2v_gfx_tap.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int sa2v_chunkdraw_mode;
int sa2v_vj_active(void) { return 0; }

#define WIN_LO 0x200000u
#define WIN_HI 0x1200000u
#define STACK_TOP 0x300000u
#define COMBASE 0x1100000u
#define DT 0x1180000u
#define D9 "d3d9.dll"
static uint8_t *g_mem; static sa2v_rt g_rt; static sa2v_com g_com; static sa2v_d3d9 g_d3; static uint8_t g_state[4096];
static int g_fail;
#define CHECK(c) do { if (!(c)) { g_fail++; printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)

static uint32_t callv(const char *dll, const char *name, unsigned n, const uint32_t *args) {
    int slot = sa2v_find_import(dll, name);
    if (slot < 0) { printf("  no such import %s!%s\n", dll, name); g_fail++; return 0; }
    uint32_t esp0 = sa2v_state_get(g_state, SA2V_OFF_ESP), esp = esp0 - 4u * n - 4u;
    for (unsigned i = 0; i < n; i++) sa2v_wr32(&g_rt, esp + 4u + 4u * i, args[i]);
    sa2v_wr32(&g_rt, esp, 0xDEAD0001u);
    sa2v_state_set(g_state, SA2V_OFF_ESP, esp);
    sa2v_import_call(g_state, g_mem, (uint32_t)slot);
    sa2v_state_set(g_state, SA2V_OFF_ESP, esp0);
    return sa2v_state_get(g_state, SA2V_OFF_EAX);
}
#define CALL(dll, name, ...) ({ uint32_t _a[] = {0, ##__VA_ARGS__}; callv(dll, name, (unsigned)(sizeof _a / 4 - 1), _a + 1); })
static unsigned g_calls;
static uint64_t g_eax_sum;                       /* every return value folded in: refusals must match too */
static uint32_t scallv(uint32_t obj, unsigned slot, unsigned n, const uint32_t *args) {
    uint32_t vt = sa2v_rd32(&g_rt, obj), target = sa2v_rd32(&g_rt, vt + 4 * slot);
    uint32_t esp0 = sa2v_state_get(g_state, SA2V_OFF_ESP), esp = esp0 - 4u * n - 8u;
    sa2v_wr32(&g_rt, esp, 0xBEEF0000u + slot); sa2v_wr32(&g_rt, esp + 4, obj);
    for (unsigned i = 0; i < n; i++) sa2v_wr32(&g_rt, esp + 8 + 4 * i, args[i]);
    sa2v_state_set(g_state, SA2V_OFF_ESP, esp); sa2v_state_set(g_state, SA2V_OFF_EAX, 0x11223344u);
    if (!((++g_calls & 1u) && sa2v_com_call_unlocked(&g_rt, g_state, g_mem, target))) sa2v_thunk_dispatch(g_state, g_mem, target);
    uint32_t eax = sa2v_state_get(g_state, SA2V_OFF_EAX);
    sa2v_state_set(g_state, SA2V_OFF_ESP, esp0);
    g_eax_sum = g_eax_sum * 1000003u + eax;
    return eax;
}
#define SCALL(obj, slot, ...) ({ uint32_t _a[] = {0, ##__VA_ARGS__}; scallv(obj, slot, (unsigned)(sizeof _a / 4 - 1), _a + 1); })

static void put_decl(uint32_t at, uint32_t stride) {
    uint8_t b[24] = {0};
    b[4] = 2; b[10] = 12; b[12] = 1; b[14] = 5; b[16] = 0xFF; b[20] = 17;
    (void)stride;
    sa2v_wr(&g_rt, at, b, 24);
}
static uint32_t put_shader(uint32_t at) {
    uint32_t p = at;
    sa2v_wr32(&g_rt, p, 0xFFFE0300u); p += 4;
    sa2v_wr32(&g_rt, p, 0x0200001Fu); p += 4; sa2v_wr32(&g_rt, p, 0x80000000u); p += 4; sa2v_wr32(&g_rt, p, 0x900F0000u); p += 4;
    sa2v_wr32(&g_rt, p, 0x0000FFFFu); p += 4;
    return p - at;
}

static uint64_t rs;
static uint32_t rnd(void) { rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return (uint32_t)(rs >> 11); }
static uint32_t rn(uint32_t n) { return rnd() % n; }
enum { NTEX = 48, NVB = 64, NDECL = 3, NSTALE = 16 };
static uint32_t dev, d3d, tex[NTEX], vb[NVB], decl[NDECL], vs, ps, surf[8], stale[NSTALE], nstale;
static uint32_t new_tex(void) { uint32_t r = SCALL(dev, 23, 32, 32, 1 + rn(3), 0, 21, 1, DT + 0x200, 0); return r ? 0 : sa2v_rd32(&g_rt, DT + 0x200); }
static uint32_t new_vb(void) { uint32_t r = SCALL(dev, 26, 1024 + 64 * rn(16), 8, 0, 0, DT + 0x204, 0); return r ? 0 : sa2v_rd32(&g_rt, DT + 0x204); }
static uint32_t new_decl(void) { put_decl(DT + 0x600, 20); uint32_t r = SCALL(dev, 86, DT + 0x600, DT + 0x20C); return r ? 0 : sa2v_rd32(&g_rt, DT + 0x20C); }
static void make_scene(void) {
    d3d = CALL(D9, "Direct3DCreate9", 32);
    uint32_t pp = DT + 0x100;
    sa2v_fill(&g_rt, pp, 0, 56);
    sa2v_wr32(&g_rt, pp, 960); sa2v_wr32(&g_rt, pp + 4, 544); sa2v_wr32(&g_rt, pp + 8, 22); sa2v_wr32(&g_rt, pp + 12, 1);
    sa2v_wr32(&g_rt, pp + 24, 1); sa2v_wr32(&g_rt, pp + 32, 1); sa2v_wr32(&g_rt, pp + 36, 1); sa2v_wr32(&g_rt, pp + 40, 75);
    CHECK(SCALL(d3d, 16, 0, 1, 0, 0x40, pp, DT + 0x40) == 0);
    dev = sa2v_rd32(&g_rt, DT + 0x40);
    for (int i = 0; i < NTEX; i++) { tex[i] = new_tex(); CHECK(tex[i] != 0); }
    for (int i = 0; i < NVB; i++) { vb[i] = new_vb(); CHECK(vb[i] != 0); }
    for (int i = 0; i < NDECL; i++) { decl[i] = new_decl(); CHECK(decl[i] != 0); }
    put_shader(DT + 0x400);
    CHECK(SCALL(dev, 91, DT + 0x400, DT + 0x210) == 0); vs = sa2v_rd32(&g_rt, DT + 0x210);
    CHECK(SCALL(dev, 106, DT + 0x400, DT + 0x214) == 0); ps = sa2v_rd32(&g_rt, DT + 0x214);
    for (int i = 0; i < 8; i++) { CHECK(SCALL(tex[i], 18, 0, DT + 0x21C) == 0); surf[i] = sa2v_rd32(&g_rt, DT + 0x21C); }   /* level surfaces: parent != 0 */
    nstale = 0;
}
static uint32_t pick_tex_handle(void) {          /* mostly hot textures (reuse), some odd handles */
    switch (rn(40)) {
    case 0: return 0;
    case 1: return surf[rn(8)];                                    /* a level surface: INVALIDCALL */
    case 2: return vb[rn(NVB)];                                    /* wrong kind */
    case 3: return tex[rn(NTEX)] + 4u;                             /* misaligned */
    case 4: return COMBASE - 16u;                                  /* below the pool */
    case 5: return nstale ? stale[rn(nstale)] : 0;                 /* released: dead or another object now */
    default: return tex[rn(4) == 0 ? rn(NTEX) : rn(6)];
    }
}
static uint32_t pick_vb_handle(void) {
    switch (rn(40)) {
    case 0: return 0;
    case 1: return tex[rn(NTEX)];
    case 2: return vb[rn(NVB)] + 8u;
    case 3: return nstale ? stale[rn(nstale)] : 0;
    default: return vb[rn(NVB)];
    }
}
static uint32_t pick_decl_handle(void) {
    switch (rn(30)) {
    case 0: return 0;
    case 1: return vb[rn(NVB)];
    case 2: return nstale ? stale[rn(nstale)] : 0;
    default: return decl[rn(4) == 0 ? rn(NDECL) : 0];
    }
}
static void consts(int pixel, uint32_t start, uint32_t count) {
    uint32_t at = DT + 0x1000 + rn(8) * 0x1100;
    for (uint32_t i = 0; i < count * 4; i++) sa2v_wr32(&g_rt, at + 4 * i, rn(3) ? 0x3F800000u : rnd());
    SCALL(dev, pixel ? 109 : 94, start, at, count);
}
static void draw_setters(void) {                 /* one land-table draw's setters, in the native's order */
    SCALL(dev, 65, 0, pick_tex_handle());
    if (rn(3) == 0) SCALL(dev, 65, 1 + rn(3), pick_tex_handle());
    if (rn(2)) SCALL(dev, 69, 0, 1 + rn(13), rn(3));
    consts(0, rn(4) * 4, 4);
    if (rn(2)) consts(1, rn(8), 1 + rn(2));
    SCALL(dev, 100, rn(8) == 0 ? 1 : 0, pick_vb_handle(), rn(3) * 20, 20);
    SCALL(dev, 87, pick_decl_handle());
    if (rn(6) == 0) SCALL(dev, 57, 1 + rn(200), rn(4));
}
static void retire(uint32_t h) { if (nstale < NSTALE) stale[nstale++] = h; else stale[rn(NSTALE)] = h; }
static void churn(void) {                        /* release some objects (often while bound) and make new ones */
    switch (rn(8)) {
    case 0: case 1: { int k = 8 + (int)rn(NTEX - 8); uint32_t h = tex[k]; SCALL(h, 2); retire(h);   /* surf[] keep tex[0..7] */
                      if (rn(2)) { uint32_t v = new_vb(); if (v) { retire(v); SCALL(v, 2); } }       /* a VB may take the slot */
                      tex[k] = new_tex(); if (!tex[k]) tex[k] = tex[0]; break; }
    case 2: case 3: { int k = (int)rn(NVB); uint32_t h = vb[k]; SCALL(h, 2); retire(h); vb[k] = new_vb(); if (!vb[k]) vb[k] = vb[0]; break; }
    case 4: { int k = (int)rn(NDECL); uint32_t h = decl[k]; SCALL(h, 2); retire(h); decl[k] = new_decl(); if (!decl[k]) decl[k] = decl[0]; break; }
    case 5: { uint32_t t = tex[rn(NTEX)]; SCALL(t, 1); SCALL(t, 2); break; }                      /* AddRef / Release */
    case 6: { SCALL(dev, 64, rn(4), DT + 0x800); uint32_t t = sa2v_rd32(&g_rt, DT + 0x800); if (t) SCALL(t, 2); break; }   /* GetTexture + Release */
    default: { SCALL(dev, 101, 0, DT + 0x800, DT + 0x804, DT + 0x808); uint32_t v = sa2v_rd32(&g_rt, DT + 0x800); if (v) SCALL(v, 2); break; }   /* GetStreamSource + Release */
    }
}
static void frame(uint32_t f) {
    SCALL(dev, 41);                                                                    /* BeginScene (drains zombies) */
    SCALL(dev, 43, 0, 0, 3, 0xFF4040FFu, 0x3F800000u, 0);
    SCALL(dev, 92, vs); SCALL(dev, 107, ps);
    const int draws = 150 + (int)rn(150);
    for (int i = 0; i < draws; i++) {
        draw_setters();
        SCALL(dev, 81, 4 + rn(2), rn(64), 1 + rn(40));                                /* DrawPrimitive */
        if (rn(60) == 0) churn();
    }
    if (f % 5u == 2u) { SCALL(dev, 65, rn(4), 0); SCALL(dev, 100, 0, 0, 0, 0); SCALL(dev, 87, 0); }   /* unbind all kinds */
    SCALL(dev, 42);                                                                    /* EndScene */
    SCALL(dev, 17, 0, 0, 0, 0);                                                        /* Present */
}

static FILE *run(int fast, int defer, uint32_t frames, uint64_t seed, sa2v_fe_snap *snap, uint64_t *eax) {
    free(g_mem); g_mem = calloc(WIN_HI, 1);
    sa2v_rt_init(&g_rt, g_mem, WIN_LO, WIN_HI, 0x400000, 0x500000, 0x600000, 0x1000000);
    sa2v_rt_set_current(&g_rt);
    memset(g_state, 0, sizeof g_state); sa2v_state_set(g_state, SA2V_OFF_ESP, STACK_TOP);
    sa2v_com_attach(&g_com, &g_rt, COMBASE);
    FILE *tap = tmpfile();
    sa2v_gfx_backend inner = sa2v_gfx_null_backend;
    sa2v_gfx_backend be = sa2v_gfx_tap_backend(&inner, tap, 1u << 30);
    CHECK(sa2v_d3d9_attach(&g_d3, &g_com, &be) == 0);
    sa2v_d3d9_defer_release = defer; if (defer) sa2v_d3d9_enable_unlocked_binds(&g_d3);
    sa2v_d3d9_fe_fast = fast; memset(sa2v_d3d9_fe_fast_n, 0, sizeof sa2v_d3d9_fe_fast_n);
    rs = seed * 0x9E3779B97F4A7C15ull + 777u; g_calls = 0; g_eax_sum = 0;
    make_scene();
    for (uint32_t f = 0; f < frames; f++) frame(f);
    sa2v_fe_snap_take(&g_d3, snap, NULL, 0);
    *eax = g_eax_sum;
    /* teardown the same way in every run so the tap files end alike */
    for (int i = 0; i < 8; i++) SCALL(surf[i], 2);
    for (int i = 0; i < NTEX; i++) SCALL(tex[i], 2);
    for (int i = 0; i < NVB; i++) SCALL(vb[i], 2);
    for (int i = 0; i < NDECL; i++) SCALL(decl[i], 2);
    SCALL(vs, 2); SCALL(ps, 2); SCALL(dev, 2); SCALL(d3d, 2);
    fflush(tap);
    sa2v_d3d9_fe_fast = 0;
    return tap;
}
static long fsize(FILE *f) { fseek(f, 0, SEEK_END); return ftell(f); }
static int same_file(FILE *a, FILE *b, long *at) {
    long na = fsize(a), nb = fsize(b);
    rewind(a); rewind(b);
    long i = 0; int ca, cb;
    while ((ca = fgetc(a)) != EOF && (cb = fgetc(b)) != EOF) { if (ca != cb) { *at = i; return 0; } i++; }
    *at = i;
    return na == nb;
}

int main(int argc, char **argv) {
    uint32_t frames = argc > 1 ? (uint32_t)atoi(argv[1]) : 200; uint64_t seed = argc > 2 ? (uint64_t)atoll(argv[2]) : 1;
    static sa2v_fe_snap snap[3];
    printf("fefast: %u frames, seed %llu: fe_fast 0 / 1 / 2 on the real front end through the COM dispatcher\n", frames, (unsigned long long)seed);
    for (int defer = 0; defer < 2; defer++) {
        FILE *tap[3]; uint64_t eax[3]; uint32_t n[3][6];
        for (int m = 0; m < 3; m++) {
            tap[m] = run(m, defer, frames, seed, &snap[m], &eax[m]);
            memcpy(n[m], sa2v_d3d9_fe_fast_n, sizeof n[m]);
            char line[256]; int fast = sa2v_d3d9_fe_fast; sa2v_d3d9_fe_fast = m; sa2v_d3d9_fe_fast_line(line, sizeof line); sa2v_d3d9_fe_fast = fast;
            printf("  defer %d fe_fast %d: tap %ld bytes, %u calls, %u draws, %u sets (%u redundant), %u refused, deferred destroys %u\n    %s\n",
                   defer, m, fsize(tap[m]), g_calls, snap[m].stats.draws, snap[m].stats.sets, snap[m].stats.sets_redundant,
                   snap[m].stats.refused, snap[m].stats.deferred_destroys, line);
            if (m) {
                long at; int same = same_file(tap[0], tap[m], &at);
                CHECK(same); if (!same) printf("    tap differs from fe_fast 0 at byte %ld\n", at);
                char why[256]; int sc = sa2v_fe_snap_cmp(&snap[0], &snap[m], NULL, 0, why, sizeof why);
                CHECK(sc == 0); if (sc) printf("    front-end snapshot differs: %s\n", why);
                CHECK(eax[0] == eax[m]);
                CHECK(n[m][0] > 0);                         /* the bitmap answered */
                CHECK(n[m][3] > 0);                         /* and was cleared by destroys */
                if (defer) CHECK(n[m][2] > 0);              /* short binds (only with deferred release) */
                else CHECK(n[m][2] == 0);
            }
        }
        CHECK(n[2][4] > 0 && n[2][5] == 0);                 /* check mode compared and found nothing */
        CHECK(snap[0].stats.refused > 0 && snap[0].stats.deferred_destroys + (defer ? 0u : 1u) > 0);
        for (int m = 0; m < 3; m++) fclose(tap[m]);
    }
    printf("fefast: %s (%d failures)\n", g_fail ? "FAIL" : "PASS", g_fail);
    return g_fail ? 1 : 0;
}
