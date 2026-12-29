/* sa2v_perdraw.c: the device-wrapper hop of the per-draw path without the dispatcher (perdraw helper, 2026-10-31, branch
 * perdraw from rc31 2129da7; measurement tools/perdraw/, PERFORMANCE.md "perdraw").
 *
 * Why (host per-draw breakdown, tools/perdraw/tree_probe.c, rc31 keys): on the mech walker display 0x7444F0 (stage 21) the
 * natives of the chunk path call the render device wrapper's methods ~1,240 times per frame for 115 draws, every one through
 * the natives' register-indirect call -> __remill_function_call -> dispatch() -> sa2v_glue_lookup -> the method:
 *   0x869070 SetState (cached SetRenderState: 415 calls, only 60 reach the front end), 0x866E80 / 0x866DE0 / 0x866E30
 *   (Set{V,P}ShaderConstantF of n / 4 / 1 registers: 344 / 342 / 32), 0x867540 (texture + 7 sampler states: 105).
 * The hunter displays 0x730970 / 0x72EF20 show the same targets (~250 / 150 per frame). The lookup hops are 15-17 % of
 * those roots' host time with the probe's own overhead included (0.053-0.066 us/hop).
 *
 * What: SA2V_PD_CALL (sa2v_perdraw.h) at the natives' indirect call sites (sa2v_native_ninja2.c icall_f, sa2v_native_logic.c
 * ICALL_REG, the x86c call helpers of sa2v_chunkglue.c / sa2v_drawwrap.c / sa2v_partnat.c / sa2v_objdraw.c). perdraw=1: a
 * target among those five addresses calls sub_X directly; every other target, and perdraw=0, the dispatcher as before.
 * Exact: sub_X is the function the dispatcher's lookup returns for that address (the lifted table names the same symbol:
 * the native where one exists, else the translated function); dispatch() does nothing else for a translated target of a
 * baton thread (profiler marks, counters, the debug shadow stack and the hit tracker of a lean-link run aside), and these
 * methods are D3D9 calls, which only baton threads make (the glue stops an own-core thread that calls D3D9 COM).
 * perdraw=2 (verify): every direct call first asks sa2v_glue_lookup for the address and compares the function pointer;
 * a mismatch counts and takes the dispatcher. PERDRAW line: mode, direct calls per target, verified, mismatches. */
#include "sa2v_perdraw.h"
#include <stdio.h>
#if defined(__arm__)
#  include "offsets_vita.h"
#  define PD_ESP_OFF VITA_ESP
#else
#  include "offsets_host.h"
#  define PD_ESP_OFF HOST_ESP
#endif

typedef void *pd_fn(void *, uint32_t, void *);
pd_fn sub_869070, sub_866e80, sub_866de0, sub_866e30, sub_867540;
typedef void *(*sa2v_lifted_fn)(void *, uint32_t, void *);
sa2v_lifted_fn sa2v_glue_lookup(uint32_t va);

int sa2v_perdraw;
static uint32_t pd_n[5], pd_ver, pd_mism;
#if !defined(__arm__)
/* host difftest mutants (env SA2V_PD_MUT, tools/perdraw/diff.sh): 1 = 0x869070 not called (its `ret 8` applied: the render
 * states it sets are lost), 2 = 0x866DE0 runs the one-register 0x866E30 (same convention, 1 register uploaded instead of 4) */
static int pd_mut;
#define PD_MUT(k) (pd_mut == (k))
#else
#define PD_MUT(k) 0
#endif

void *sa2v_pd_call(void *s, uint32_t pc, void *g) {
    pd_fn *f; unsigned k;
    switch (pc) {
    case 0x00869070u: f = sub_869070; k = 0; break;
    case 0x00866E80u: f = sub_866e80; k = 1; break;
    case 0x00866DE0u: f = sub_866de0; k = 2; break;
    case 0x00866E30u: f = sub_866e30; k = 3; break;
    case 0x00867540u: f = sub_867540; k = 4; break;
    default: return __remill_function_call(s, pc, g);
    }
    if (sa2v_perdraw == 2) {
        pd_ver++;
        if ((void *)sa2v_glue_lookup(pc) != (void *)f) { pd_mism++; return __remill_function_call(s, pc, g); }
    }
    pd_n[k]++;
    if (PD_MUT(1) && k == 0) { uint32_t e; __builtin_memcpy(&e, (uint8_t *)s + PD_ESP_OFF, 4); e += 4u + 8u; __builtin_memcpy((uint8_t *)s + PD_ESP_OFF, &e, 4); return g; }
    if (PD_MUT(2) && k == 2) f = sub_866e30;
    return f(s, pc, g);
}

void sa2v_perdraw_dump(void (*out)(const char *)) {
    if (!sa2v_perdraw) return;
    char b[256];
    snprintf(b, sizeof b, "PERDRAW mode %d: direct 869070 %u 866e80 %u 866de0 %u 866e30 %u 867540 %u; verify %u mism %u%s",
             sa2v_perdraw, pd_n[0], pd_n[1], pd_n[2], pd_n[3], pd_n[4], pd_ver, pd_mism,
             sa2v_perdraw == 2 ? (pd_mism == 0 && pd_ver > 0 ? " PASS" : " FAIL") : "");
    out(b);
}
#if !defined(__arm__)
#include <stdlib.h>
static void pd_out(const char *l) { printf("%s\n", l); fflush(stdout); }
__attribute__((constructor)) static void perdraw_env(void) {
    const char *e = getenv("SA2V_PERDRAW"); if (e) sa2v_perdraw = atoi(e);
    e = getenv("SA2V_PD_MUT"); if (e) pd_mut = atoi(e);
}
__attribute__((destructor)) static void perdraw_stats(void) { sa2v_perdraw_dump(pd_out); }
#endif
