/* Land table draw-distance cap (fps work, 2026-10-27): run.cfg `landtable_dist=N` (0 = off, the game's own value), or the
 * GAME SETTINGS "Draw distance" row (options.cfg `draw_dist=` 0 full / 1 far 2000 / 2 near 1500; sa2v_drawdist.h maps it,
 * main.c applies it with the precedence force_landtable_dist > draw_dist > landtable_dist > 0).
 * The land table display callback 0x492970 (x86c native, sa2v_native_ninja2.c) walks every COL entry of the current
 * LandTable ([task+0x4C]) and skips entries whose view-space depth is beyond the table's draw distance (+0xC, City
 * Escape 3000) or outside the frustum (0x4926D0). Host measurement (tools/profile/run_dispprof.sh, first 600 City
 * Escape frames): 3000 -> 2000 draws 25 % fewer stage models/draws (117 -> 87 models, 752 -> 566 draws per frame),
 * 1500 -> 40 % fewer. Entries are clamped, never raised, and the original value is restored when the key is 0 or
 * lowered later (one remembered table). Wrapped with GNU --wrap on the Vita (CMake), by a renamed native copy on the
 * host (tools/profile/build_dispprof.sh, SA2V_LANDTABLE_DIST env). */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "sa2v_drawdist.h"
#include "sa2v_nltime.h"

int sa2v_landtable_dist;   /* units; 0 = off */
int sa2v_land_ceil;        /* TEST ONLY run.cfg land_ceil=1 (CE60 step 5 ceiling): 0x492970 skips bake-shaped opaque entries as if culled (no land drawn) */

#if defined(__arm__)
#define DD_ESP VITA_ESP
void *__real_sub_492970(void *, uint32_t, void *);
#define DD_REAL __real_sub_492970
#define DD_WRAP __wrap_sub_492970
#else
#define DD_ESP HOST_ESP
void *ddc_492970(void *, uint32_t, void *);
#define DD_REAL ddc_492970
#define DD_WRAP sub_492970
#endif

static uint32_t rd32(const void *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static float rdf(const void *p) { float v; memcpy(&v, p, 4); return v; }
static void wrf(void *p, float v) { memcpy(p, &v, 4); }
static uint32_t saved_table; static float saved_dist;
extern int sa2v_cdw_land;           /* defined in sa2v_chunkdraw.c */

void *DD_WRAP(void *s, uint32_t pc, void *g) {
#if !defined(__arm__)
    static int env_read; if (!env_read) { env_read = 1; if (getenv("SA2V_LANDTABLE_DIST")) sa2v_landtable_dist = atoi(getenv("SA2V_LANDTABLE_DIST")); }
#endif
    const uint32_t esp = rd32((uint8_t *)s + DD_ESP), task = rd32((uint8_t *)g + esp + 4u);
    const uint32_t lt = task ? rd32((uint8_t *)g + task + 0x4Cu) : 0u;
    if (lt) {
        uint8_t *dist = (uint8_t *)g + lt + 0xCu;
        if (saved_table && saved_table != lt) saved_table = 0;   /* another stage's table: its own value is the original */
        if (sa2v_landtable_dist > 0) {
            const float cap = (float)sa2v_landtable_dist, cur = rdf(dist);
            if (!saved_table) { saved_table = lt; saved_dist = cur; }
            const float want = saved_dist < cap ? saved_dist : cap;
            if (cur != want) wrf(dist, want);
        } else if (saved_table == lt && rdf(dist) != saved_dist) wrf(dist, saved_dist);
    }
    if (__builtin_expect(sa2v_nl_time > 0, 0)) {   /* nl_time: land timer split (sa2v_nltime.h) */
        sa2v_nlt_pass_begin(*(const uint32_t *)((const uint8_t *)g + 0x01A5578Cu)); void *r;
        { NLT_T0(); sa2v_cdw_land++; r = DD_REAL(s, pc, g); sa2v_cdw_land--; { extern void sa2v_pkl_pass_leave(const void *) __attribute__((weak)); if (sa2v_pkl_pass_leave && sa2v_cdw_land <= 0) sa2v_pkl_pass_leave(g); } NLT_T1(NLT_PASS); }
        sa2v_nlt_pass_end(); return r;
    }
    sa2v_cdw_land++;                  /* chunkdraw bit CDW_LP (sa2v_chunkdraw.c): the land pass marker */
    void *r = DD_REAL(s, pc, g);
    sa2v_cdw_land--; { extern void sa2v_pkl_pass_leave(const void *) __attribute__((weak)); if (sa2v_pkl_pass_leave && sa2v_cdw_land <= 0) sa2v_pkl_pass_leave(g); }
    return r;
}
