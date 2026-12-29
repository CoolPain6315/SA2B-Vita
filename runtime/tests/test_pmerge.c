/* test_pmerge.c: exactness of particle_merge (run.cfg particle_merge=, runtime/d3d9/sa2v_d3d9.c, docs/PMERGE.md) on the REAL
 * D3D9 front end, through the COM dispatcher (fast and unlocked paths), with cases the game's particles do not cover:
 * strips of 3..9 vertices (odd batch lengths: the two-copy bridge), lists, genuinely degenerate original triangles, stride
 * changes (16 / 24 / 32), batches that fill up (PM_MAX_* closes), redundant setters between draws (as the particle code's
 * 16 constant sets per draw), real state changes (texture, render state, constant, sampler, viewport, shaders), VB uploads
 * (Lock / Unlock), DrawPrimitive, DrawIndexedPrimitiveUP, a bound stream 0 before an UP draw, Clear / scenes / Present.
 * particle_merge 0 / 1 / 2 on the same seed: the backend-call taps in canonical form (tools/pmerge/pm_canon.c: triangles,
 * order, full state, every other call) must be identical, the front-end snapshots (state, dirty masks, refcounts, stats) and
 * every return value too; 1 must issue fewer draw_up calls; 2 must count appends and 0 state / triangle mismatches.
 * Mutants (SA2V_PMERGE_MUTANT 1 = constant change does not close, 2 = strip parity inverted, 3 = texture change does not close)
 * must each be caught by the canonical comparison. Usage: test_pmerge [FRAMES=60] [SEED=1]; make -C runtime test-pmerge. */
#include "sa2v_rt.h"
#include "sa2v_state.h"
#include "sa2v_com.h"
#include "sa2v_d3d9.h"
#include "sa2v_gfx_tap.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define PM_CANON_NO_MAIN
#include "../../tools/pmerge/pm_canon.c"

int sa2v_chunkdraw_mode;
int sa2v_vj_active(void) { return 0; }

#define WIN_LO 0x200000u
#define WIN_HI 0x1200000u
#define STACK_TOP 0x300000u
#define COMBASE 0x1100000u
#define DT 0x1180000u
#define VD 0x1190000u                            /* UP vertex data (above DT, below the window end) */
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
static uint64_t g_eax_sum;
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
enum { NTEX = 6 };
static uint32_t dev, d3d, tex[NTEX], vb, vs, ps, vs2;
static void make_scene(void) {
    d3d = CALL(D9, "Direct3DCreate9", 32);
    uint32_t pp = DT + 0x100;
    sa2v_fill(&g_rt, pp, 0, 56);
    sa2v_wr32(&g_rt, pp, 960); sa2v_wr32(&g_rt, pp + 4, 544); sa2v_wr32(&g_rt, pp + 8, 22); sa2v_wr32(&g_rt, pp + 12, 1);
    sa2v_wr32(&g_rt, pp + 24, 1); sa2v_wr32(&g_rt, pp + 32, 1); sa2v_wr32(&g_rt, pp + 36, 1); sa2v_wr32(&g_rt, pp + 40, 75);
    CHECK(SCALL(d3d, 16, 0, 1, 0, 0x40, pp, DT + 0x40) == 0);
    dev = sa2v_rd32(&g_rt, DT + 0x40);
    for (int i = 0; i < NTEX; i++) { CHECK(SCALL(dev, 23, 32, 32, 1, 0, 21, 1, DT + 0x200, 0) == 0); tex[i] = sa2v_rd32(&g_rt, DT + 0x200); }
    CHECK(SCALL(dev, 26, 4096, 8, 0, 0, DT + 0x204, 0) == 0); vb = sa2v_rd32(&g_rt, DT + 0x204);
    put_shader(DT + 0x400);
    CHECK(SCALL(dev, 91, DT + 0x400, DT + 0x210) == 0); vs = sa2v_rd32(&g_rt, DT + 0x210);
    CHECK(SCALL(dev, 91, DT + 0x400, DT + 0x218) == 0); vs2 = sa2v_rd32(&g_rt, DT + 0x218);
    CHECK(SCALL(dev, 106, DT + 0x400, DT + 0x214) == 0); ps = sa2v_rd32(&g_rt, DT + 0x214);
    for (uint32_t i = 0; i < 64; i++) sa2v_wr32(&g_rt, DT + 0x3000 + 4 * i, 0x3F800000u + (i << 12));   /* the "identity" constants */
}
/* UP vertices: stride bytes each; some vertices repeat the previous one (genuinely degenerate original triangles) */
static uint32_t put_verts(uint32_t nv, uint32_t stride) {
    static uint32_t at = 0; at = (at + 0x4000u) & 0x3FFFFu;
    uint32_t base = VD + at;
    for (uint32_t v = 0; v < nv; v++) {
        if (v && rn(12) == 0) { for (uint32_t b = 0; b < stride; b += 4) sa2v_wr32(&g_rt, base + v * stride + b, sa2v_rd32(&g_rt, base + (v - 1) * stride + b)); continue; }
        for (uint32_t b = 0; b < stride; b += 4) sa2v_wr32(&g_rt, base + v * stride + b, rnd());
    }
    return base;
}
static void redundant_sets(void) {                /* as 0x491160 per particle: same values again (deduped, no close) */
    for (int k = 0; k < 4; k++) SCALL(dev, 94, 40 + k, DT + 0x3000 + 16 * k, 1);
    SCALL(dev, 109, 0, DT + 0x3000, 1);
    SCALL(dev, 100, 0, 0, 0, 0);                  /* SetStreamSource(0, NULL) after an UP draw: no change */
}
static void up_draw(uint32_t prim, uint32_t stride) {
    uint32_t count, nv;
    if (prim == 5) { nv = 3 + rn(7); count = nv - 2; } else { count = 1 + rn(3); nv = 3 * count; }
    if (rn(40) == 0) { nv = 2200; count = prim == 5 ? nv - 2 : nv / 3; if (prim == 4) nv = 3 * count; }   /* big: fills the batch */
    uint32_t v = put_verts(nv, stride);
    SCALL(dev, 83, prim, count, v, stride);
}
static void change(void) {                       /* one real state change or another backend call */
    switch (rn(12)) {
    case 0: SCALL(dev, 65, 0, tex[rn(NTEX)]); break;
    case 1: SCALL(dev, 57, 27, rn(2)); break;                                   /* alpha blend */
    case 2: { uint32_t at = DT + 0x2000 + 16 * rn(8); sa2v_wr32(&g_rt, at, rnd()); SCALL(dev, 94, 155, at, 1); break; }
    case 3: SCALL(dev, 69, 0, 5, 1 + rn(2)); break;                             /* sampler mag filter */
    case 4: SCALL(dev, 92, rn(2) ? vs : vs2); break;
    case 5: { sa2v_fill(&g_rt, DT + 0x900, 0, 24); sa2v_wr32(&g_rt, DT + 0x908, 480 + rn(2) * 480); sa2v_wr32(&g_rt, DT + 0x90C, 544);
              sa2v_wr32(&g_rt, DT + 0x914, 0x3F800000u); SCALL(dev, 47, DT + 0x900); break; }   /* SetViewport */
    case 6: { CHECK(SCALL(vb, 11, 0, 256, DT + 0x220, 0) == 0); uint32_t p = sa2v_rd32(&g_rt, DT + 0x220);   /* VB Lock / Unlock: an upload */
              for (int i = 0; i < 64; i++) sa2v_wr32(&g_rt, p + 4 * i, rnd()); SCALL(vb, 12); break; }
    case 7: SCALL(dev, 100, 0, vb, 0, 24); SCALL(dev, 81, 4, 0, 1 + rn(4)); break;   /* DrawPrimitive from the VB (stream 0 stays bound: the next UP unbinds it) */
    case 8: { uint32_t v = put_verts(4, 24), ix = DT + 0xA00; sa2v_wr32(&g_rt, ix, 0x00010000u); sa2v_wr32(&g_rt, ix + 4, 0x00030002u);   /* DrawIndexedPrimitiveUP */
              SCALL(dev, 84, 5, 0, 4, 2, ix, 101, v, 24); break; }
    case 9: SCALL(dev, 43, 0, 0, 2, 0, 0x3F800000u, 0); break;                  /* Clear (z) */
    case 10: SCALL(dev, 65, 1, rn(2) ? tex[rn(NTEX)] : 0); break;
    default: { uint32_t at = DT + 0x2400; sa2v_wr32(&g_rt, at, rnd()); SCALL(dev, 109, 3, at, 1); break; }   /* PS constant */
    }
}
static void tframe(void) {
    SCALL(dev, 41);
    SCALL(dev, 43, 0, 0, 3, 0xFF4040FFu, 0x3F800000u, 0);
    SCALL(dev, 92, vs); SCALL(dev, 107, ps); SCALL(dev, 65, 0, tex[0]);
    const int groups = 30 + (int)rn(30);
    for (int g = 0; g < groups; g++) {
        const uint32_t prim = rn(4) ? 5u : 4u, stride = rn(8) ? 24u : (rn(2) ? 16u : 32u);
        const int run = 1 + (int)rn(rn(4) ? 12 : 120);
        for (int i = 0; i < run; i++) {
            redundant_sets();
            if (rn(10) == 0) change();
            up_draw(rn(20) ? prim : 9u - prim, rn(25) ? stride : 24u);
        }
        change();
    }
    SCALL(dev, 42);
    SCALL(dev, 17, 0, 0, 0, 0);
}
static FILE *run(int mode, int mutant, uint32_t frames, uint64_t seed, sa2v_fe_snap *snap, uint64_t *eax) {
    free(g_mem); g_mem = calloc(WIN_HI, 1);
    sa2v_rt_init(&g_rt, g_mem, WIN_LO, WIN_HI, 0x400000, 0x500000, 0x600000, 0x1000000);
    sa2v_rt_set_current(&g_rt);
    memset(g_state, 0, sizeof g_state); sa2v_state_set(g_state, SA2V_OFF_ESP, STACK_TOP);
    sa2v_com_attach(&g_com, &g_rt, COMBASE);
    FILE *tap = tmpfile();
    sa2v_gfx_backend inner = sa2v_gfx_null_backend;
    sa2v_gfx_backend be = sa2v_gfx_tap_backend(&inner, tap, 1u << 30);
    char mv[8]; snprintf(mv, sizeof mv, "%d", mutant); setenv("SA2V_PMERGE_MUTANT", mv, 1);
    CHECK(sa2v_d3d9_attach(&g_d3, &g_com, &be) == 0);
    sa2v_d3d9_defer_release = 1; sa2v_d3d9_enable_unlocked_binds(&g_d3);
    sa2v_d3d9_pmerge = mode;
    rs = seed * 0x9E3779B97F4A7C15ull + 99u; g_calls = 0; g_eax_sum = 0;
    make_scene();
    for (uint32_t f = 0; f < frames; f++) tframe();
    sa2v_fe_snap_take(&g_d3, snap, NULL, 0);
    *eax = g_eax_sum;
    for (int i = 0; i < NTEX; i++) SCALL(tex[i], 2);
    SCALL(vb, 2); SCALL(vs, 2); SCALL(vs2, 2); SCALL(ps, 2); SCALL(dev, 2); SCALL(d3d, 2);
    fflush(tap); rewind(tap);
    sa2v_d3d9_pmerge = 0;
    return tap;
}
int main(int argc, char **argv) {
    uint32_t frames = argc > 1 ? (uint32_t)atoi(argv[1]) : 60; uint64_t seed = argc > 2 ? (uint64_t)atoll(argv[2]) : 1;
    static sa2v_fe_snap snap[3], ms;
    printf("pmerge: %u frames, seed %llu: particle_merge 0 / 1 / 2 on the real front end through the COM dispatcher\n", frames, (unsigned long long)seed);
    uint64_t dg[3], ups[3], tris[3], eax[3];
    for (int m = 0; m < 3; m++) {
        FILE *tap = run(m, 0, frames, seed, &snap[m], &eax[m]);
        char line[400]; int keep = sa2v_d3d9_pmerge; sa2v_d3d9_pmerge = m; sa2v_d3d9_pmerge_line(line, sizeof line); sa2v_d3d9_pmerge = keep;
        CHECK(pm_canon_run(tap, NULL, &dg[m], &ups[m], &tris[m]) == 0); fclose(tap);
        printf("  mode %d: canonical %016llx, draw_up calls %llu, triangles %llu, %u draws (%u UP)\n    %s\n", m, (unsigned long long)dg[m],
               (unsigned long long)ups[m], (unsigned long long)tris[m], snap[m].stats.draws, snap[m].stats.draws_up, line);
        if (m == 1) CHECK(strstr(line, "full 0 ") == NULL);           /* the big draws filled a batch at least once */
        if (m == 2) CHECK(strstr(line, "state_bad 0 ") && strstr(line, "tri_bad 0") && !strstr(line, "verify appends 0 "));
        if (m) {
            CHECK(dg[m] == dg[0]); CHECK(tris[m] == tris[0]); CHECK(eax[m] == eax[0]);
            char why[256]; int sc = sa2v_fe_snap_cmp(&snap[0], &snap[m], NULL, 0, why, sizeof why);
            CHECK(sc == 0); if (sc) printf("    front-end snapshot differs: %s\n", why);
        }
    }
    CHECK(ups[1] < ups[0] && ups[2] == ups[0]);
    for (int k = 1; k <= 3; k++) {                                  /* each mutant must be caught */
        uint64_t d, u, t, e; FILE *tap = run(1, k, frames, seed, &ms, &e);
        CHECK(pm_canon_run(tap, NULL, &d, &u, &t) == 0); fclose(tap);
        printf("  mutant %d (mode 1): canonical %016llx -> %s\n", k, (unsigned long long)d, d != dg[0] ? "caught" : "NOT CAUGHT");
        CHECK(d != dg[0]);
    }
    unsetenv("SA2V_PMERGE_MUTANT");
    printf("pmerge: %s (%d failures)\n", g_fail ? "FAIL" : "PASS", g_fail);
    return g_fail ? 1 : 0;
}
