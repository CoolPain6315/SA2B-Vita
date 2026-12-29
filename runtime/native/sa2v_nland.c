/* sa2v_nland.c: native land, step 1 (branch native-land, 2026-11-23; docs/NATIVE_LAND.md).
 *
 * WHAT: the LandManager land walk 0x47C2E0 (called only by the LandManager display 0x47C200 = opaque pass and the delayed
 * display 0x47C270 = translucent pass; VERIFIED by a call scan of the Steam exe: the only two E8 call sites are 0x47C24A and
 * 0x47C2BE) runs with the land-pass marker sa2v_cdw_land raised, exactly as the land table display 0x492970 does through
 * sa2v_drawdist.c. With the marker up, the GC land models of the hunting / LandManager stages (Dry Lagoon, Death Chamber,
 * Sand Ocean, Wild Canyon, ...: 10 stages that never call 0x492970) get the land-model natives that City Escape, Security
 * Hall and Aquatic Mine already have: land_nat3 (native state list + direct front-end draws, sa2v_ln3.inc) and land_fold
 * (native 0x42B5A0 matrix chain, sa2v_landfold.c). Both keep their own per-model preconditions, verify modes and counters;
 * nothing here changes what they do, only where they are allowed to run.
 *
 * WHY (sizing, docs/NATIVE_LAND.md): the land geometry is already GPU-resident (the game's display-list cache keeps one vertex
 * buffer per element; host: 0.01-0.56 cache misses per frame on DL / SH / AM, so no per-frame vertex conversion), and the land
 * natives were never active on the LandManager stages (PERFORMANCE.md 2026-10-30 09:15: "land_nat3/land_fold never trigger").
 *
 * run.cfg nland=0|1|2 (host env SA2V_NLAND): 1 = both LandManager passes, 2 = the opaque pass only ([0x25EFEE0] == 1: 0x47C200; the
 * delayed translucent pass 0x47C270 sets 2 and stays stock). Live-switchable at a frame boundary (ab_live key `nland`): no state is kept
 * between passes. The marker is restored on return, so a nested land table display (never seen) keeps its own count. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include "sa2v_nltime.h"
#include "sa2v_guestcall.h"
extern int sa2v_nl_walk; uint32_t sa2v_nlw_47c2e0(void *s, uint8_t *g);
extern int sa2v_land_bake;   /* sa2v_landbake.c */

int sa2v_nland;                 /* run.cfg nland= */
uint32_t sa2v_nland_n[2];       /* 0 LandManager walks run with the marker, 1 run without (nland 0) */
extern int sa2v_cdw_land;       /* sa2v_chunkdraw.c: > 0 inside a land pass */

#if defined(__arm__)
void *__real_sub_47c2e0(void *, uint32_t, void *);
#define NL_REAL __real_sub_47c2e0
#define NL_WRAP __wrap_sub_47c2e0
#else
void *nlx_47c2e0(void *, uint32_t, void *);   /* host: the lifted body renamed (tools/nland/build_host.sh) */
#define NL_REAL nlx_47c2e0
#define NL_WRAP sub_47c2e0
#endif
/* the walk: native (nl_walk >= 1, sa2v_nlwalk.c) or the translated body; the guest return is popped as a call would */
static void *nl_body(void *s, uint32_t pc, void *g) {
    if (__builtin_expect(sa2v_nl_walk > 0 || sa2v_land_bake > 0, 0)) {   /* (land_bake draws from the native walk's hooks) */ const uint32_t eax = sa2v_nlw_47c2e0(s, (uint8_t *)g); return gc_return(s, g, eax); }
    return NL_REAL(s, pc, g);
}

void *NL_WRAP(void *s, uint32_t pc, void *g) {
#if !defined(__arm__)
    static int env; if (!env) { env = 1; if (getenv("SA2V_NLAND")) sa2v_nland = atoi(getenv("SA2V_NLAND")); }
#endif
    { extern int sa2v_pk_land; if (__builtin_expect(sa2v_pk_land == 4, 0)) { sa2v_nland_n[1]++; return gc_return(s, g, 0); } }   /* ov26-packet BOUND probe (timing only, no land on screen, land_blocks not written): the whole LandManager walk skipped = the most a land packet could take off the main thread */
    const int mark = !(__builtin_expect(sa2v_nland == 0, 1) || (sa2v_nland == 2 && ((const uint8_t *)g)[0x025EFEE0u] != 1u));
    sa2v_nland_n[mark ? 0 : 1]++;
    if (__builtin_expect(sa2v_nl_time > 0, 0)) {   /* nl_time: the walk is a land pass for the timer split (sa2v_nltime.h) */
        sa2v_nlt_pass_begin(*(const uint32_t *)((const uint8_t *)g + 0x01A5578Cu));
        void *r;
        { NLT_T0(); if (mark) sa2v_cdw_land++; r = nl_body(s, pc, g); if (mark) sa2v_cdw_land--; { extern void sa2v_pkl_pass_leave(const void *) __attribute__((weak)); if (sa2v_pkl_pass_leave && sa2v_cdw_land <= 0) sa2v_pkl_pass_leave(g); } NLT_T1(NLT_PASS); }
        sa2v_nlt_pass_end();
        return r;
    }
    if (!mark) return nl_body(s, pc, g);
    sa2v_cdw_land++;
    void *r = nl_body(s, pc, g);
    sa2v_cdw_land--; { extern void sa2v_pkl_pass_leave(const void *) __attribute__((weak)); if (sa2v_pkl_pass_leave && sa2v_cdw_land <= 0) sa2v_pkl_pass_leave(g); }
    return r;
}

/* one line for the exit report / host windows */
int sa2v_nland_line(char *b, int n) {
    return snprintf(b, (size_t)n, "NLAND key %d: LandManager walks marked %u, unmarked %u", sa2v_nland, sa2v_nland_n[0], sa2v_nland_n[1]);
}
