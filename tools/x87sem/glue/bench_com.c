/* Micro-benchmark of the D3D9 COM call path on the host: translated code -> __remill_function_call -> glue dispatch
 * -> sa2v_thunk_dispatch_rt -> sa2v_com_call_rt -> IDirect3DDevice9::SetVertexShaderConstantF (slot 94) -> after hook.
 * Prints ns per call for a few argument shapes. Run: tools/x87sem/glue/bench_com.sh */
#include "sa2v_rt.h"
#include "sa2v_state.h"
#include "sa2v_com.h"
#include "sa2v_d3d9.h"
#include "sa2v_glue.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <pthread.h>
#include "sa2v_sched.h"
#if defined(SA2V_COM_STRIDE) && defined(BENCH_HAVE_UNLOCKED)
#define BENCH_UNLOCKED_ON 1
#else
#define BENCH_UNLOCKED_ON 0
#endif

void *__remill_function_call(void *state, uint32_t pc, void *memory);
volatile uint8_t sa2v_preempt_flag;

#define WIN_LO 0x200000u
#define WIN_HI 0x1200000u
#define STACK_TOP 0x300000u
#define DT 0x1008000u
static uint8_t *g_mem; static sa2v_rt g_rt; static sa2v_com g_com; static sa2v_d3d9 g_d3;
static uint8_t g_state[4096];

static uint32_t call_import(const char *dll, const char *name, unsigned n, const uint32_t *a) {
    int slot = sa2v_find_import(dll, name);
    uint32_t esp0 = sa2v_state_get(g_state, SA2V_OFF_ESP), esp = esp0 - 4u * n - 4u;
    for (unsigned i = 0; i < n; i++) sa2v_wr32(&g_rt, esp + 4u + 4u * i, a[i]);
    sa2v_wr32(&g_rt, esp, 0xDEAD0001u);
    sa2v_state_set(g_state, SA2V_OFF_ESP, esp);
    sa2v_import_call(g_state, g_mem, (uint32_t)slot);
    sa2v_state_set(g_state, SA2V_OFF_ESP, esp0);
    return sa2v_state_get(g_state, SA2V_OFF_EAX);
}
/* a stdcall COM call the way translated code makes it: push args, this, the return address; __remill_function_call
 * (the harness writes guest memory directly so that its own cost stays small) */
static inline void put(uint32_t a, uint32_t v) { memcpy(g_mem + a, &v, 4); }
static uint32_t com_target(uint32_t obj, unsigned slot) { return sa2v_rd32(&g_rt, sa2v_rd32(&g_rt, obj) + 4 * slot); }
static uint32_t com_call_t(uint32_t obj, uint32_t target, unsigned n, const uint32_t *a) {
    uint32_t esp0 = sa2v_state_get(g_state, SA2V_OFF_ESP), esp = esp0 - 4u * n - 8u;
    put(esp, 0x00401234u); put(esp + 4, obj);
    for (unsigned i = 0; i < n; i++) put(esp + 8 + 4 * i, a[i]);
    sa2v_state_set(g_state, SA2V_OFF_ESP, esp);
    __remill_function_call(g_state, target, g_mem);
    if (sa2v_state_get(g_state, SA2V_OFF_ESP) != esp0) { fprintf(stderr, "ESP drift\n"); exit(1); }
    return sa2v_state_get(g_state, SA2V_OFF_EAX);
}
static uint32_t com_call(uint32_t obj, unsigned slot, unsigned n, const uint32_t *a) { return com_call_t(obj, com_target(obj, slot), n, a); }
/* a near-empty COM type: isolates the dispatch cost from the method */
static uint32_t m_nop(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) { (void)rt; (void)o; return a ? 0 : 1; }
static const sa2v_com_method k_bench[] = { {3, 0, 0, "Nop0", m_nop}, {4, 3, 0, "Nop3", m_nop}, {5, 0, 0, "Nop0Locked", m_nop}, {0, 0, 0, NULL, NULL} };
/* own-core mode: the real scheduler's runtime lock; optionally a second thread that takes it like a sound thread does */
static sa2v_sched g_s; static volatile int g_stop; static volatile unsigned long g_other_n;
static void spin_ns(double ns);
static void *other_thread(void *p) {
    (void)p;
    while (!g_stop) {
        g_rt.hooks.rt_enter(&g_rt, 2); spin_ns(300); g_rt.hooks.rt_exit(&g_rt, 2);
        g_other_n++; spin_ns(20000);
    }
    return NULL;
}
static double now_ns(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e9 + t.tv_nsec; }
static void spin_ns(double ns) { double t = now_ns() + ns; while (now_ns() < t) {} }

int main(int argc, char **argv) {
    const unsigned N = argc > 1 ? (unsigned)atoi(argv[1]) : 2000000;
    g_mem = calloc(WIN_HI, 1);
    sa2v_rt_init(&g_rt, g_mem, WIN_LO, WIN_HI, 0x400000, 0x500000, 0x600000, 0x1000000);
    sa2v_rt_set_current(&g_rt);
    sa2v_state_set(g_state, SA2V_OFF_ESP, STACK_TOP);
    sa2v_com_attach(&g_com, &g_rt, 0x1000000u);
    if (sa2v_d3d9_attach(&g_d3, &g_com, NULL)) { fprintf(stderr, "d3d9 attach failed\n"); return 1; }
    sa2v_glue_init(&g_rt, g_mem, NULL, 0);
    uint32_t a32 = 32, d3d = call_import("d3d9.dll", "Direct3DCreate9", 1, &a32);
    uint32_t pp = DT + 0x100;
    sa2v_fill(&g_rt, pp, 0, 56);
    sa2v_wr32(&g_rt, pp, 960); sa2v_wr32(&g_rt, pp + 4, 544); sa2v_wr32(&g_rt, pp + 8, 22); sa2v_wr32(&g_rt, pp + 12, 1);
    sa2v_wr32(&g_rt, pp + 24, 1); sa2v_wr32(&g_rt, pp + 32, 1); sa2v_wr32(&g_rt, pp + 36, 1); sa2v_wr32(&g_rt, pp + 40, 75);
    const uint32_t cd[6] = {0, 1, 0, 0x40, pp, DT + 0x40};
    if (com_call(d3d, 16, 6, cd)) { fprintf(stderr, "CreateDevice failed\n"); return 1; }
    const uint32_t dev = sa2v_rd32(&g_rt, DT + 0x40);
    const uint32_t F = DT + 0x1000;                       /* 64 float4 of source data */
    for (unsigned i = 0; i < 256; i++) { float v = (float)i * 0.5f; sa2v_wr(&g_rt, F + 4 * i, &v, 4); }
    const int tb = sa2v_com_register(&g_com, &(sa2v_com_type){ .name = "IBench", .methods = k_bench, .conv = SA2V_COM_STDCALL, .iunknown = 1 });
    const uint32_t nop = sa2v_com_new(&g_com, tb, NULL)->addr, t_nop0 = com_target(nop, 3), t_nop3 = com_target(nop, 4), t_nopl = com_target(nop, 5);
    sa2v_glue_set_main_state(g_state);
    static const struct { const char *what; uint32_t count; int change; } cases[] = {
        {"SetVertexShaderConstantF, 4 regs, same values (redundant)", 4, 0},
        {"SetVertexShaderConstantF, 4 regs, new values every call  ", 4, 1},
        {"SetVertexShaderConstantF, 1 reg,  new values every call  ", 1, 1},
        {"empty method, 0 args (dispatch only)                     ", 0, 2},
        {"empty method, 3 args (dispatch only)                     ", 3, 3},
        {"empty method, 0 args, never unlocked (locked path)       ", 0, 4},
        {"DrawPrimitive (null backend)                             ", 0, 5},
        {"SetStreamSource, alternating 2 VBs                       ", 0, 6},
        {"SetStreamSource, same VB (redundant)                     ", 0, 7},
    };
    uint32_t vbs[2];
    for (int k = 0; k < 2; k++) { const uint32_t cv[6] = {4096, 0, 0, 1, DT + 0x60 + 4u * k, 0}; com_call(dev, 26, 6, cv); vbs[k] = sa2v_rd32(&g_rt, DT + 0x60 + 4u * k); }
    const uint32_t t81 = com_target(dev, 81), t100 = com_target(dev, 100);
#ifdef BENCH_HAVE_UNLOCKED
    { extern int sa2v_d3d9_defer_release; sa2v_d3d9_defer_release = 1; sa2v_d3d9_enable_unlocked_binds(&g_d3); }
#endif
    const uint32_t t94 = com_target(dev, 94);
    pthread_t th;
#ifdef BENCH_HAVE_UNLOCKED
    static const char *const nops[] = {"Nop0", "Nop3", NULL};
    sa2v_com_allow_unlocked(&g_com, tb, nops);
#endif
    for (int mode = 0; mode < 5; mode++) {
#ifdef BENCH_HAVE_UNLOCKED
        sa2v_com_unlocked_off = mode == 1 || mode == 3;
#else
        if (mode == 2 || mode == 4) continue;
#endif
        if (mode == 1) {   /* own-core mode: every thunk call takes the runtime lock (hooks.rt_enter/rt_exit) */
            sa2v_sched_cfg sc; sa2v_sched_cfg_default(&sc); sc.own_threads = 1; sc.own_spin = 2000;
            sa2v_sched_init(&g_s, &g_rt, &sc);
            if (!g_rt.hooks.rt_enter) { fprintf(stderr, "no runtime lock\n"); return 1; }
        }
        if (mode == 3) { g_stop = 0; g_other_n = 0; pthread_create(&th, NULL, other_thread, NULL); }
        static const char *const names[] = { "no runtime lock (snd_core=0)", "runtime lock, uncontended (snd_core=1), unlocked path off",
            "runtime lock, uncontended (snd_core=1), unlocked path on",
            "runtime lock + a thread taking it every ~20 us for ~0.3 us (snd_core=1, sound busy), unlocked path off",
            "runtime lock + a thread taking it every ~20 us for ~0.3 us (snd_core=1, sound busy), unlocked path on" };
        printf("--- %s\n", names[mode]);
        for (unsigned c = 0; c < sizeof cases / sizeof cases[0]; c++) {
            double best = 1e30;
            for (int rep = 0; rep < 5; rep++) {
                double t0 = now_ns();
                for (unsigned i = 0; i < N; i++) {
                    if (cases[c].change == 1) { float v = (float)i; memcpy(g_mem + F, &v, 4); }
                    const uint32_t a[3] = {8u + (i & 7u) * 4u, F, cases[c].count};
                    if (cases[c].change == 2) com_call_t(nop, t_nop0, 0, a);
                    else if (cases[c].change == 3) com_call_t(nop, t_nop3, 3, a);
                    else if (cases[c].change == 4) com_call_t(nop, t_nopl, 0, a);
                    else if (cases[c].change == 5) { const uint32_t dp[3] = {4, 0, 20}; com_call_t(dev, t81, 3, dp); }
                    else if (cases[c].change >= 6) { const uint32_t ss[4] = {0, vbs[cases[c].change == 6 ? (i & 1u) : 0], 0, 32}; com_call_t(dev, t100, 4, ss); }
                    else com_call_t(dev, t94, 3, a);
                }
                double ns = (now_ns() - t0) / N;
                if (ns < best) best = ns;
            }
            printf("%s: %.1f ns per call (best of 5 x %u)\n", cases[c].what, best, N);
        }
        if (mode == 4 || (mode == 3 && !BENCH_UNLOCKED_ON)) { g_stop = 1; pthread_join(th, NULL); printf("(other thread: %lu lock round trips; contended %u, slept %u)\n", g_other_n, g_s.rl_contended, g_s.rl_slept); }
    }
    if (g_rt.trapped) { fprintf(stderr, "trapped: %s\n", g_rt.trap_msg); return 1; }
    return 0;
}
