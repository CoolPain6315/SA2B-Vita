/* test_deformjob.c: the core-3 deform job of sa2v_deformnat.c (run.cfg deform_job=, docs/DEFORM_JOB.md) on the host.
 * The real fast native (deform_nat=1) inline vs the split call (vertices 0..n-2 on the real sa2v_vtxjob.c worker thread,
 * the last one on this thread, joined at the simulated object-pass end / the next call / Delete_Jiggle / the fallback),
 * and the verify mode, on synthetic type 0x12 records (no game data: constants, sine table and vertices are made up).
 * Compared per call: registers, x87 SW and slots, the record, the destination vertices, the 0x300 stack bytes below ESP.
 * The generated native (fallback when a sticky flag is raised) is the same body with exact r24 rounding
 * (test_deformjob_ref.c). Cases: tame (fast path), tiny values in the job's vertices (job redo), tiny values in the last
 * vertex (main fallback with a posted job), counts 0..700, PC53 (inline), not eligible (outside the pass / other caller),
 * two calls in a row (join at entry), main writing guest memory while the job runs. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
void (*volatile sa2v_heap_dfj_hook)(uint32_t, uint32_t);   /* crt/sa2v_heap.c defines it in the game; this test links no heap */
#include "../native/sa2v_deformnat.c"

volatile uint32_t sa2v_cur_fn;
const sa2v_vj_hooks *volatile sa2v_vj_hooks_p;                 /* (sa2v_native_ninja2.c in the game) */
int sa2v_chunkpkt_mode_now(void) { return 0; }
#define TRAP(va) void *sub_##va(void *s, uint32_t pc, void *m) { (void)s; (void)pc; (void)m; fprintf(stderr, "unexpected call %s\n", #va); abort(); }
TRAP(42aab0) TRAP(42ac30) TRAP(426bf0) TRAP(424ff0) TRAP(426ba0) TRAP(85e770) TRAP(868400) TRAP(8683b0) TRAP(868310)
TRAP(868280) TRAP(41fa60) TRAP(424fb0) TRAP(77fbd0) TRAP(41fde0) TRAP(426e40) TRAP(427090) TRAP(42b400) TRAP(42bed0)
TRAP(42bff0) TRAP(427040) TRAP(41b1f0) TRAP(426cc0) TRAP(7a62f0) TRAP(7acde0) TRAP(427470) TRAP(4274e0) TRAP(4275b0)
TRAP(427680) TRAP(41bad0) TRAP(41c9b0) TRAP(42bdb0) TRAP(42be10) TRAP(42c030) TRAP(42c0a0) TRAP(42c170) TRAP(4240a0)
TRAP(7a4b64) TRAP(7a5da1) TRAP(7a613f) TRAP(7ab860) TRAP(85ec90) TRAP(85eda0) TRAP(41bc60) TRAP(41be30) TRAP(41c070)
TRAP(41c8a0) TRAP(421030) TRAP(4210a0) TRAP(421240) TRAP(422590) TRAP(4225d0) TRAP(423920) TRAP(70a520) TRAP(7a5974)
TRAP(7a7e65) TRAP(44a220) TRAP(44a5b0) TRAP(44a650) TRAP(44a990) TRAP(7a89d8) TRAP(42e440) TRAP(42ed60)
void *__remill_function_call(void *s, uint32_t pc, void *m) { (void)s; (void)m; fprintf(stderr, "unexpected icall %08x\n", pc); abort(); }
/* the two CRT callees of case 0x12 (ST0 in): 0x86C060 leaves a value in ST0, _ftol 0x8287C0 pops it into EDX:EAX */
static unsigned top_of(const u8 *s) { uint16_t w; memcpy(&w, s + N_SW, 2); return (w >> 11) & 7u; }
static void set_top(u8 *s, unsigned t) { uint16_t w; memcpy(&w, s + N_SW, 2); w = (uint16_t)((w & ~0x3800u) | (t << 11)); memcpy(s + N_SW, &w, 2); }
void *sub_86c060(void *st, uint32_t pc, void *m) {
    (void)pc; u8 *s = st; double a; memcpy(&a, s + N_ST0 + N_STS * top_of(s), 8);
    const double r = a > -1 && a < 1 ? asin(a) : floor(a * 3.0) * 0.25; memcpy(s + N_ST0 + N_STS * top_of(s), &r, 8);
    wr32(s + N_ESP, rd32(s + N_ESP) + 4); return m;
}
void *sub_8287c0(void *st, uint32_t pc, void *m) {
    (void)pc; u8 *s = st; double a; memcpy(&a, s + N_ST0 + N_STS * top_of(s), 8);
    const int64_t v = (a > -9e18 && a < 9e18) ? (int64_t)a : INT64_MIN;
    wr32(s + N_EAX, (uint32_t)v); wr32(s + N_EDX, (uint32_t)((uint64_t)v >> 32));
    set_top(s, (top_of(s) + 1u) & 7u); wr32(s + N_ESP, rd32(s + N_ESP) + 4); return m;
}

#define MEM (32u << 20)
static u8 *g, st[4096];
static uint32_t rng = 12345;
static uint32_t rnd(void) { rng = rng * 1664525u + 1013904223u; return rng >> 8; }
static float frand(float lo, float hi) { return lo + (hi - lo) * (float)(rnd() & 0xFFFFF) / 1048575.0f; }
static void pf(uint32_t a, float v) { memcpy(g + a, &v, 4); }
static void pd(uint32_t a, double v) { memcpy(g + a, &v, 8); }
#define REC 0x00C00000u
#define SRCO 0x00C01000u
#define DSTO 0x00C40000u
#define SRCV 0x00C02008u
#define DSTV 0x00C41008u
#define ESP0 0x01F00000u
static const uint32_t F32[] = {0x116c6dcu, 0x8ae548u, 0x8af004u, 0x9055d0u, 0x905c38u, 0x905c50u, 0x905c80u, 0xb087ccu, 0xb5d144u};
static const uint32_t F64[] = {0x904db8u, 0x904dd0u, 0x904f80u, 0x905050u, 0x905240u, 0x905268u, 0x905730u, 0x905b70u, 0x905c30u,
                               0x905c40u, 0x905c48u, 0x905c58u, 0x905c60u, 0x905c68u, 0x905c70u, 0x905c78u, 0x905ce0u};
static void setup_memory(void) {
    g = calloc(1, MEM);
    for (int i = 0; i < 0x2000; i++) pf(0x008AAF88u + 4u * (uint32_t)i, (float)sin((double)(i & 0xFFF) * 6.283185307179586 / 16384.0) * (i & 0x1000 ? -1.0f : 1.0f));
    /* made-up constants of game-like size: weights in (0, 1), thresholds and coefficients of order 1 */
    for (unsigned i = 0; i < sizeof F32 / 4; i++) pf(F32[i], frand(-3.0f, 3.0f));
    for (unsigned i = 0; i < sizeof F64 / 4; i++) pd(F64[i], (double)frand(-3.0f, 3.0f));
    pf(0x8ae548u, 0.85f); pf(0xb5d144u, 0.15f); pd(0x905050u, 0.985); pf(0x116c6dcu, 0.002f); pf(0xb087ccu, -1.0f);
    /* record -> source / destination objects -> attach -> vertex list (+8) */
    wr32(g + REC + 0x14, SRCO); wr32(g + REC + 0x18, DSTO);
    wr32(g + SRCO + 4, SRCO + 0x100); wr32(g + SRCO + 0x100, SRCV - 8);
    wr32(g + DSTO + 4, DSTO + 0x100); wr32(g + DSTO + 0x100, DSTV - 8);
}
enum { TAME, TINY_JOB, TINY_LAST };
static void make_case(int n, int kind, int pc53, uint32_t ret) {
    g[REC] = 0x12; g[REC + 1] = 0; wr16(g + REC + 2, (uint32_t)(int16_t)n);
    pf(REC + 4, frand(-1.5f, 1.5f)); wr32(g + REC + 8, rnd() % 4 ? rnd() % 40 : 0); wr32(g + REC + 0xC, rnd() & 0xFFFFF);
    wr32(g + REC + 0x10, 0x400);
    const int m = n > 0 ? n : 0;
    for (int i = 0; i < m + 2; i++) for (int k = 0; k < 6; k++) {
        float v = k < 3 ? frand(-10.0f, 10.0f) : frand(-1.0f, 1.0f), w = frand(-12.0f, 12.0f);
        const int tiny = (kind == TINY_JOB && i < m - 1 && i % 7 == 3) || (kind == TINY_LAST && i == m - 1);
        if (tiny && k < 2) { v = frand(-3e-41f, 3e-41f); w = frand(-3e-41f, 3e-41f); }
        pf(SRCV + 0x18u * (uint32_t)i + 4u * (uint32_t)k, v); pf(DSTV + 0x18u * (uint32_t)i + 4u * (uint32_t)k, w);
    }
    memset(st, 0, sizeof st);
    wr32(st + N_EAX, REC); wr32(st + N_ESP, ESP0); wr32(g + ESP0, ret);
    wr32(st + N_EBX, 0x11111111u); wr32(st + N_ESI, 0x22222222u); wr32(st + N_EDI, 0x33333333u); wr32(st + N_EBP, 0x44444444u);
    const uint16_t cw = pc53 ? 0x027F : 0x007F; memcpy(st + N_CW, &cw, 2);
    for (int i = 0; i < 0x300; i += 4) wr32(g + ESP0 - 0x300 + (uint32_t)i, rnd());
}
/* the outputs: state, record, destination, stack window */
#define OUTSZ (sizeof st + 0x14 + 0x18 * 704 + 0x300)
static void capture(u8 *o, int n) {
    const uint32_t nb = 0x18u * (uint32_t)(n > 0 ? n : 0) + 0x30;
    memcpy(o, st, sizeof st); memcpy(o + sizeof st, g + REC, 0x14);
    memcpy(o + sizeof st + 0x14, g + DSTV, nb); memcpy(o + sizeof st + 0x14 + 0x18 * 704, g + ESP0 - 0x300, 0x300);
}
static void restore(const u8 *o, int n) {
    const uint32_t nb = 0x18u * (uint32_t)(n > 0 ? n : 0) + 0x30;
    memcpy(st, o, sizeof st); memcpy(g + REC, o + sizeof st, 0x14);
    memcpy(g + DSTV, o + sizeof st + 0x14, nb); memcpy(g + ESP0 - 0x300, o + sizeof st + 0x14 + 0x18 * 704, 0x300);
}
static u8 in0[OUTSZ], ref[OUTSZ], got[OUTSZ];
static unsigned fails;
static void check(const char *what, int n, int i) {
    capture(got, n);
    if (memcmp(ref, got, OUTSZ)) {
        if (fails++ < 10) {
            size_t k = 0; while (ref[k] == got[k]) k++;
            fprintf(stderr, "FAIL %s case %d n %d: first byte %zu differs\n", what, i, n, k);
        }
    }
}
/* main's work while the job runs: guest memory far from the job's data */
static void busy(void) { for (uint32_t a = 0x01000000u; a < 0x01010000u; a += 4) wr32(g + a, rd32(g + a) * 3u + 1u); }

int main(int argc, char **argv) {
    const int cases = argc > 1 ? atoi(argv[1]) : 3000;
    setup_memory();
    sa2v_vj_cfg c; sa2v_vj_cfg_default(&c); c.core = -1; c.prio = 0; c.spin = 2000;
    if (sa2v_vj_worker_start(&c) || !sa2v_vj_worker_alive()) { fprintf(stderr, "FAIL worker start\n"); return 1; }
    sa2v_deform_nat = 1;
    unsigned deferred0 = 0;
    for (int i = 0; i < cases; i++) {
        const int kind = i % 10 == 7 ? TINY_JOB : i % 10 == 9 ? TINY_LAST : TAME;
        const int n = i % 50 == 0 ? (int)(rnd() % 3) - 1 : i % 3 == 0 ? 509 : (int)(rnd() % 700);
        const int pc53 = i % 23 == 5;
        const uint32_t ret = i % 31 == 4 ? 0x0049B522u : (i & 1) ? 0x007195A9u : 0x007196C1u;
        make_case(n, kind, pc53, ret);
        capture(in0, n);
        /* reference: deform_job=0 */
        sa2v_deform_job = 0; sa2v_dfj_objdepth = 1;
        sub_4479e0(st, 0x4479E0u, g);
        capture(ref, n);
        /* split: the job posted, main continues, the object-pass end joins */
        restore(in0, n); sa2v_deform_job = 1;
        sub_4479e0(st, 0x4479E0u, g);
        busy();
        if (i % 4 == 1) { void *s2 = st; (void)s2; if (sa2v_dfj_ticket) dfj_join(DFJ_J_FREE); }   /* as __wrap_sub_447910 */
        sa2v_dfj_objdepth = 0; if (sa2v_dfj_ticket) sa2v_dfj_join_display(); sa2v_dfj_objdepth = 1;
        check("split", n, i);
        /* outside the object pass: inline */
        restore(in0, n); sa2v_dfj_objdepth = 0;
        sub_4479e0(st, 0x4479E0u, g);
        if (sa2v_dfj_ticket) { fprintf(stderr, "FAIL job posted outside the pass\n"); fails++; dfj_join(DFJ_J_DISPLAY); }
        check("outside", n, i); sa2v_dfj_objdepth = 1;
        /* verify mode */
        restore(in0, n); sa2v_deform_job = 2;
        sub_4479e0(st, 0x4479E0u, g);
        check("verify", n, i);
        /* two calls in a row (the second joins the first at entry) vs two inline calls */
        if (i % 5 == 2) {
            restore(in0, n); sa2v_deform_job = 0;
            sub_4479e0(st, 0x4479E0u, g); wr32(st + N_EAX, REC); wr32(st + N_ESP, ESP0); sub_4479e0(st, 0x4479E0u, g);
            capture(ref, n);
            restore(in0, n); sa2v_deform_job = 1;
            sub_4479e0(st, 0x4479E0u, g); busy(); wr32(st + N_EAX, REC); wr32(st + N_ESP, ESP0); sub_4479e0(st, 0x4479E0u, g);
            sa2v_dfj_join_display();
            check("twice", n, i);
        }
        if (i == cases / 2) deferred0 = DS.deferred;
    }
    char line[600]; sa2v_dfj_line(line, sizeof line); printf("%s\n", line);
    printf("slow (main fallback) %u\n", sa2v_deform_slow);
    if (DS.v_bad) { fprintf(stderr, "FAIL verify mismatches %u\n", DS.v_bad); fails++; }
    if (!DS.deferred || deferred0 == DS.deferred) { fprintf(stderr, "FAIL nothing deferred\n"); fails++; }
    if (!J.redo) { fprintf(stderr, "FAIL the job's exact redo never ran\n"); fails++; }
    if (!DS.joins[DFJ_J_FALLBACK]) { fprintf(stderr, "FAIL no fallback join\n"); fails++; }
    if (!DS.joins[DFJ_J_ENTRY] || !DS.joins[DFJ_J_DISPLAY] || !DS.joins[DFJ_J_FREE]) { fprintf(stderr, "FAIL a join point unused\n"); fails++; }
    if (!DS.outside || !DS.small) { fprintf(stderr, "FAIL inline paths unused\n"); fails++; }
    sa2v_vj_stop();
    printf("test_deformjob: %d cases, %u failures\n", cases, fails);
    return fails != 0;
}
