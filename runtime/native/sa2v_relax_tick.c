/* sa2v_relax_tick.c: relax_tick=N (docs/RELAX_OPTIONS.md). Wrappers (ld --wrap=sub_XXXXXX, generated from sa2v_relax_tick_list.h) of the MainSubs the Vita census
 * (tools/relax/census_classify.py) found to be decorative: position, no player / event / global-store reference (static, depth 2 incl. action tables).
 * A call is skipped (cdecl `ret`: task at [ESP+4]) only when ALL hold: relax_tick >= 2; the task's Data1 (+0x34) exists, is not a player and has NO CollisionInfo
 * (Data1+0x2C == 0, VERIFIED by disassembly of 0x47E960); the object is off-view (> ~70 degrees from the camera direction; camera 0x1DCFF0C, target 0x1DCFF30) or farther than
 * relax_tick_far units from the camera (0 = no distance test); and the tick is not this object's Nth (stage frame counter [0x174B03C] + task hash, so objects are
 * staggered). Everything else runs normally. The exclusion list is the explicit RELAX_TICK_LIST (logged at boot). */
#include "sa2v_relax.h"
#include "sa2v_guestcall.h"
#include <math.h>
#include <stdio.h>
#include "sa2v_relax_tick_list.h"

int sa2v_relax_tick, sa2v_relax_tick_far;
#define RT_N (sizeof rt_addr / sizeof rt_addr[0])
#define X(a) 0x##a##u,
static const uint32_t rt_addr[] = { RELAX_TICK_LIST(X) };
#undef X
static uint32_t rt_seen[64], rt_skip[64]; static uint64_t rt_tot_seen, rt_tot_skip;
static inline uint32_t rtr32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static inline float rtrf(const uint8_t *p) { float v; memcpy(&v, p, 4); return v; }
static inline int rt_ok(uint32_t a) { return a >= 0x10000u && a < 0x0C000000u; }

int sa2v_relax_tick_skip(void *state, const uint8_t *g, uint32_t addr) {
    unsigned idx = 0; while (idx < RT_N - 1 && rt_addr[idx] != addr) idx++;
    const uint32_t task = rtr32(g + rtr32((const uint8_t *)state + GC_ESP) + 4u);
    if (!rt_ok(task)) return 0;
    const uint32_t twp = rtr32(g + task + 0x34);
    if (!rt_ok(twp)) return 0;
    if (twp == rtr32(g + 0x01DEA6C0u) || twp == rtr32(g + 0x01DEA6C4u)) return 0;
    if (rtr32(g + twp + 0x2Cu) != 0) return 0;   /* has CollisionInfo: never */
    rt_seen[idx]++; rt_tot_seen++;
    const float cx = rtrf(g + 0x1DCFF0Cu), cy = rtrf(g + 0x1DCFF10u), cz = rtrf(g + 0x1DCFF14u);
    const float px = rtrf(g + twp + 0x14) - cx, py = rtrf(g + twp + 0x18) - cy, pz = rtrf(g + twp + 0x1C) - cz;
    const float fx = rtrf(g + 0x1DCFF30u) - cx, fy = rtrf(g + 0x1DCFF34u) - cy, fz = rtrf(g + 0x1DCFF38u) - cz;
    const float pl2 = px * px + py * py + pz * pz, fl2 = fx * fx + fy * fy + fz * fz;
    if (!(pl2 < 1.0e12f) || !(fl2 > 1.0f)) return 0;
    if (pl2 == 0.0f) return 0;
    const int off = pl2 > 100.0f && (px * fx + py * fy + pz * fz) < 0.34f * sqrtf(pl2 * fl2);
    const int far = sa2v_relax_tick_far > 0 && pl2 > (float)sa2v_relax_tick_far * (float)sa2v_relax_tick_far;
    if (!off && !far) return 0;
    if (((rtr32(g + 0x0174B03Cu) + (task >> 6)) % (uint32_t)sa2v_relax_tick) == 0) return 0;
    rt_skip[idx]++; rt_tot_skip++;
    return 1;
}

#define X(a) void *__real_sub_##a(void *, uint32_t, void *); \
    void *__wrap_sub_##a(void *s, uint32_t pc, void *g) { \
        if (__builtin_expect(sa2v_relax_tick > 1, 0) && sa2v_relax_tick_skip(s, (const uint8_t *)g, 0x##a##u)) { \
            gc_wr32((uint8_t *)s + GC_ESP, gc_rd32((const uint8_t *)s + GC_ESP) + 4u); return g; } \
        return __real_sub_##a(s, pc, g); }
RELAX_TICK_LIST(X)
#undef X

void sa2v_relax_tick_boot_log(void (*sink)(const char *)) {
    char b[400]; int k = snprintf(b, sizeof b, "RELAX tick list (%u MainSubs, explicit):", (unsigned)RT_N);
    for (unsigned i = 0; i < RT_N && k < (int)sizeof b - 12; i++) k += snprintf(b + k, sizeof b - (size_t)k, " %06x", rt_addr[i]);
    sink(b);
}
void sa2v_relax_tick_report(void (*sink)(const char *), double frames) {
    if (!rt_tot_seen && !sa2v_relax_tick) return;
    char b[300];
    snprintf(b, sizeof b, "RELAX tick=%d far=%d: eligible calls %llu skipped %llu (%.2f/frame)", sa2v_relax_tick, sa2v_relax_tick_far, (unsigned long long)rt_tot_seen,
             (unsigned long long)rt_tot_skip, rt_tot_skip / (frames > 0 ? frames : 1.0));
    sink(b);
    for (unsigned i = 0; i < RT_N; i++) if (rt_seen[i]) {
        snprintf(b, sizeof b, "RELAX tick main %06x: eligible %u skipped %u", rt_addr[i], rt_seen[i], rt_skip[i]);
        sink(b);
    }
}
