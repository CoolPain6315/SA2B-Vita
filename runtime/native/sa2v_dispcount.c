/* sa2v_dispcount.c: DSAMP / DTIME companion (diagnostic build only: cmake -DSA2V_CPU_DISPLAY_PROFILE=ON; run.cfg dsamp=1).
 *
 * Why timers as well as the sampler (2026-11-05, Vita logs evidence/chaodsamp-1105-2134): the sampler's function marker is
 * written at a function's entry and by the thunks; time after a native or a COM thunk returns is charged to that marker until the
 * next one is written, so the sampler's rows for natives and COM thunks (0x420f10, 0x216b90 ...) absorb the callers' straight-line
 * code. DTIME measures instead: the timed functions below are wrapped (ld --wrap) and, while the main thread is in the display pass,
 * each call is timed with the Vita process clock (1 us resolution; the cost of one clock read is calibrated and subtracted per call,
 * as sa2v_obj_prof.c does), inclusive and exclusive (timed children excluded), per display callback root. Counted-only functions
 * (very frequent leaves) get one increment per call. Lists: sa2v_dispcount.lst (CMake generates the --wrap list and the header
 * dispcount_list.h from it). Only calls through the translated sub_X symbols are seen: native-to-native calls inside natives
 * (draw_wrap / chunkdraw bodies) and leaf_inline-inlined functions are not.
 * Main thread only: the first timed call made while the display pass runs fixes the thread (TPIDRURO); other threads pass through. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "sa2v_plat.h"
#include "../platform/sa2v_tp.h"
#include "dispcount_list.h"
#include "sa2v_guestcall.h"
#include "../crt/sa2v_hc.h"

extern volatile unsigned sa2v_disp_ph;
extern volatile uint32_t sa2v_disp_root;
unsigned sa2v_cpu_display_nph(void);
int sa2v_cpu_display_root(unsigned i, uint32_t *target, const char **slot, uint32_t *main_sub);
int sa2v_cpu_display_root_time(unsigned i, uint32_t *calls, uint32_t *us);
int sa2v_dc_on;   /* run.cfg dsamp=1 */
int sa2v_dc_prims;   /* run.cfg dtime_prims=1: also time the matrix primitives 0x427470 ... 0x426E40 and 0x4273B0 (6 hot leaves; ~1 us of clock reads each call). 0 = counted only */

enum {
#define E(va) DC_##va,
    DISPTIME_LIST(E)
#undef E
    DC_NT,
#define E(va) DC_##va,
    DISPCOUNT_LIST(E)
#undef E
    DC_N };
static const uint32_t dc_va[DC_N] = {
#define V(va) 0x##va##u,
    DISPTIME_LIST(V)
    DISPCOUNT_LIST(V)
#undef V
};
/* DC_NT sits between the two lists in the enum: the array above has no hole, so index = enum value for the timed list and enum - 1 for the counted one */
#define DC_IDX(id) ((id) < DC_NT ? (id) : (id) - 1)
#define DC_ROOTS 65u
#define NFN (DC_N - 1)
static uint32_t cnt_root[DC_ROOTS][NFN];             /* calls per [root (0 = no callback in flight)][function] */
static uint32_t cnt_ph[16][NFN];
static uint64_t excl_root[DC_ROOTS][NFN], incl_root[DC_ROOTS][NFN];   /* us, timed functions only */
static uint32_t max_us[NFN];
static uintptr_t main_tp; static uint32_t cu;        /* the display thread; one clock read in whole us */
static uint64_t child_us[64]; static int depth;
static uint64_t t_first, t_last;

typedef void *(*lifted_fn)(void *, uint32_t, void *);
static inline void counted_call(unsigned idx);
static inline int active(void) { return __builtin_expect(sa2v_dc_on, 0) && sa2v_disp_ph < 16u && sa2v_disp_ph < sa2v_cpu_display_nph(); }
/* BCALL (2026-12-04, CE60 first-turn dip): outermost 0x42B5A0 calls by (guest caller, model), per frame, merged at the frame end
 * (sa2v_dc_frame, from main.c spk_commit) into the slow-frame table or the normal one. */
#define BC_FR 1024u
#define BC_TAB 512u
typedef struct { uint32_t caller, model, n; uint64_t us; } bc_ent;
static struct { uint32_t caller, model, us; } bc_fr[BC_FR]; static unsigned bc_nfr;
static bc_ent bc_t[2][BC_TAB]; static uint32_t bc_frames[2], bc_lost;
static void bc_add(bc_ent *t, uint32_t c, uint32_t m, uint32_t us) {
    uint32_t h = ((c * 2654435761u) ^ (m * 40503u)) & (BC_TAB - 1u);
    for (unsigned k = 0; k < BC_TAB; k++, h = (h + 1u) & (BC_TAB - 1u)) {
        if (t[h].n && t[h].caller == c && t[h].model == m) { t[h].n++; t[h].us += us; return; }
        if (!t[h].n) { t[h].caller = c; t[h].model = m; t[h].n = 1; t[h].us = us; return; }
    }
    bc_lost++;
}
void sa2v_dc_frame(int slow) {
#ifdef SA2V_HEAPCOST
    sa2v_hc_enable(sa2v_dc_on); sa2v_hc_frame(slow);
#endif
    if (!sa2v_dc_on) { bc_nfr = 0; return; }
    bc_ent *t = bc_t[slow ? 1 : 0]; bc_frames[slow ? 1 : 0]++;
    for (unsigned i = 0; i < bc_nfr; i++) bc_add(t, bc_fr[i].caller, bc_fr[i].model, bc_fr[i].us);
    bc_nfr = 0;
}
static void *timed_call(lifted_fn real, unsigned idx, void *s, uint32_t pc, void *g) {
    const uintptr_t me = sa2v_self_tp();
    if (!main_tp) { main_tp = me; const uint64_t c0 = sa2v_plat_mono_us(); for (int i = 0; i < 400; i++) (void)sa2v_plat_mono_us(); cu = (uint32_t)((sa2v_plat_mono_us() - c0 + 200u) / 401u); }
    if (me != main_tp || depth >= 62) return real(s, pc, g);
    if (!sa2v_dc_prims) { const uint32_t va_ = dc_va[idx]; if (va_ == 0x4275B0u || va_ == 0x427470u || va_ == 0x4274E0u || va_ == 0x427680u || va_ == 0x4273B0u || va_ == 0x426E40u) { counted_call(idx); return real(s, pc, g); } }
    const unsigned ph = sa2v_disp_ph; uint32_t r_ = sa2v_disp_root; const unsigned root = r_ < DC_ROOTS ? r_ : DC_ROOTS - 1u;
    cnt_ph[ph][idx]++; cnt_root[root][idx]++;
    const uint64_t t0 = sa2v_plat_mono_us();
    if (!t_first) t_first = t0;
    child_us[++depth] = 0;
    uint32_t bc_c = 0, bc_m = 0; static int bc_in; const int bc = dc_va[idx] == 0x42B5A0u && !bc_in; if (bc) bc_in = 1;
    if (bc) { const uint32_t esp = gc_rd32((uint8_t *)s + GC_ESP); bc_c = gc_rd32((uint8_t *)g + esp); bc_m = gc_rd32((uint8_t *)g + esp + 4u);
        if (bc_c == 0x494938u) bc_m = gc_rd32((uint8_t *)s + GC_EBX); }   /* (landfix: 0x494890's 0x42B5A0 call passes the object in EBX; the stack word [esp+4] there is a constant leftover (0x2c50924), so name the object instead) */
    void *r = real(s, pc, g);
    const uint64_t dtr = sa2v_plat_mono_us() - t0;
    const uint64_t dt = dtr > cu ? dtr - cu : 0, ch = child_us[depth--];
    child_us[depth] += dtr + cu;
    excl_root[root][idx] += dt > ch ? dt - ch : 0; incl_root[root][idx] += dt;
    if (dt > max_us[idx]) max_us[idx] = (uint32_t)dt;
    if (bc) bc_in = 0;
    if (bc && bc_nfr < BC_FR) { bc_fr[bc_nfr].caller = bc_c; bc_fr[bc_nfr].model = bc_m; bc_fr[bc_nfr].us = (uint32_t)dt; bc_nfr++; }
    t_last = t0 + dt;
    return r;
}
static inline void counted_call(unsigned idx) {
    const unsigned ph = sa2v_disp_ph; const uint32_t r = sa2v_disp_root;
    cnt_ph[ph][idx]++; cnt_root[r < DC_ROOTS ? r : DC_ROOTS - 1u][idx]++;
}
#define WT(va) void *__real_sub_##va(void *, uint32_t, void *); \
    void *__wrap_sub_##va(void *s, uint32_t pc, void *g) { \
        if (active()) return timed_call(__real_sub_##va, DC_IDX(DC_##va), s, pc, g); \
        return __real_sub_##va(s, pc, g); }
#define WC(va) void *__real_sub_##va(void *, uint32_t, void *); \
    void *__wrap_sub_##va(void *s, uint32_t pc, void *g) { \
        if (active()) counted_call(DC_IDX(DC_##va)); \
        return __real_sub_##va(s, pc, g); }
DISPTIME_LIST(WT)
DISPCOUNT_LIST(WC)
#undef WT
#undef WC

unsigned sa2v_dc_n(void) { return NFN; }
uint32_t sa2v_dc_va(unsigned i) { return i < NFN ? dc_va[i] : 0u; }
uint32_t sa2v_dc_root_count(unsigned root, unsigned fn) { return root < DC_ROOTS && fn < NFN ? cnt_root[root][fn] : 0u; }
uint32_t sa2v_dc_phase_count(unsigned ph, unsigned fn) { return ph < 16u && fn < NFN ? cnt_ph[ph][fn] : 0u; }
int sa2v_dc_index(uint32_t va) { for (unsigned i = 0; i < NFN; i++) if (dc_va[i] == va) return (int)i; return -1; }
void sa2v_dc_reset(void) {
    memset(cnt_root, 0, sizeof cnt_root); memset(cnt_ph, 0, sizeof cnt_ph); memset(excl_root, 0, sizeof excl_root); memset(incl_root, 0, sizeof incl_root);
    memset(max_us, 0, sizeof max_us); t_first = t_last = 0;
}

/* DTIME report: timed functions ranked by exclusive time (all roots), then per root (top 10 by root inclusive time) the top 10 functions.
 * Static scratch only (the exit thread has a 16 KB stack). ms per frame = us / frames. */
static uint64_t sum_x[NFN], sum_i[NFN]; static uint32_t sum_c[NFN]; static unsigned ord[NFN], rord[DC_ROOTS];
void sa2v_dc_report(void (*sink)(const char *), double frames, const char *tag) {
    char line[900];
    if (frames < 1.0) frames = 1.0;
    memset(sum_x, 0, sizeof sum_x); memset(sum_i, 0, sizeof sum_i); memset(sum_c, 0, sizeof sum_c);
    for (unsigned r = 0; r < DC_ROOTS; r++) for (unsigned f = 0; f < NFN; f++) { sum_x[f] += excl_root[r][f]; sum_i[f] += incl_root[r][f]; sum_c[f] += cnt_root[r][f]; }
    unsigned n = 0; uint64_t tot = 0;
    for (unsigned f = 0; f < NFN; f++) { if (sum_c[f]) ord[n++] = f; tot += sum_x[f]; }
    for (unsigned a = 0; a < n; a++) for (unsigned b = a + 1; b < n; b++) if (sum_x[ord[b]] > sum_x[ord[a]] || (sum_x[ord[b]] == sum_x[ord[a]] && sum_c[ord[b]] > sum_c[ord[a]])) { unsigned t = ord[a]; ord[a] = ord[b]; ord[b] = t; }
    snprintf(line, sizeof line, "DTIME %s: timer read %u us subtracted per call; %.2f ms/frame in timed functions (exclusive sum); per function: excl ms/frame, incl ms/frame, calls/frame, excl us/call, max us (timed = '*'); counted-only functions show calls only", tag, cu, tot / 1000.0 / frames);
    sink(line);
    for (int w = 1; w >= 0; w--) {   /* BCALL: the 0x42B5A0 callers by time, slow frames then normal frames */
        static bc_ent o[BC_TAB]; unsigned m = 0; uint64_t tt = 0;
        for (unsigned i = 0; i < BC_TAB; i++) if (bc_t[w][i].n) { o[m++] = bc_t[w][i]; tt += bc_t[w][i].us; }
        for (unsigned x = 0; x < m; x++) for (unsigned y = x + 1; y < m; y++) if (o[y].us > o[x].us) { bc_ent q = o[x]; o[x] = o[y]; o[y] = q; }
        const double fr = bc_frames[w] ? bc_frames[w] : 1.0;
        snprintf(line, sizeof line, "BCALL %s %s frames %u: 0x42B5A0 outermost %.3f ms/frame, %u (caller, model) pairs, lost %u", tag, w ? "slow" : "normal", bc_frames[w], tt / 1000.0 / fr, m, bc_lost); sink(line);
        for (unsigned x = 0; x < m && x < 30u; x++) { snprintf(line, sizeof line, "BCALL %s %s caller %#08x model %#08x: %.3f ms/frame, %.2f calls/frame, %.1f us/call", tag, w ? "slow" : "normal", o[x].caller, o[x].model, o[x].us / 1000.0 / fr, o[x].n / fr, (double)o[x].us / o[x].n); sink(line); }
    }
#ifdef SA2V_HEAPCOST
    sa2v_hc_report(sink, tag);
#endif
    for (unsigned a = 0; a < n; a++) {
        const unsigned f = ord[a]; const int timed = f < DC_NT;
        snprintf(line, sizeof line, "DTIME fn %#08x%s excl %7.3f incl %7.3f ms/frame calls %8.1f excl %6.2f us/call max %5u us", dc_va[f], timed ? "*" : " ", sum_x[f] / 1000.0 / frames, sum_i[f] / 1000.0 / frames, sum_c[f] / frames,
                 sum_c[f] ? (double)sum_x[f] / sum_c[f] : 0.0, max_us[f]);
        sink(line);
    }
    /* roots by total exclusive time of the timed functions called under them (their callback's inclusive time comes from the DSAMP root table) */
    unsigned nr = 0;
    for (unsigned r = 0; r < DC_ROOTS; r++) { uint64_t t = 0; for (unsigned f = 0; f < NFN; f++) t += excl_root[r][f]; sum_x[r] = t; if (t) rord[nr++] = r; }   /* (sum_x reused: only the root totals matter from here) */
    for (unsigned a = 0; a < nr; a++) for (unsigned b = a + 1; b < nr; b++) if (sum_x[rord[b]] > sum_x[rord[a]]) { unsigned t = rord[a]; rord[a] = rord[b]; rord[b] = t; }
    for (unsigned a = 0; a < nr && a < 10; a++) {
        const unsigned r = rord[a]; uint32_t tg = 0, mn = 0, rc = 0, ru = 0; const char *sl = "-";
        if (r) { if (!sa2v_cpu_display_root(r, &tg, &sl, &mn)) { tg = 0; sl = "?"; } sa2v_cpu_display_root_time(r, &rc, &ru); }
        unsigned m = 0;
        for (unsigned f = 0; f < NFN; f++) if (excl_root[r][f] || cnt_root[r][f]) ord[m++] = f;
        for (unsigned x = 0; x < m && x < 12; x++) for (unsigned y = x + 1; y < m; y++) if (excl_root[r][ord[y]] > excl_root[r][ord[x]]) { unsigned t = ord[x]; ord[x] = ord[y]; ord[y] = t; }
        int o = snprintf(line, sizeof line, "DTIME root %u (%#x %s main %#x) callback inclusive %.3f ms/frame, calls %.2f/frame; timed exclusive %.3f ms/frame; top excl ms/frame [calls/frame]:", r, tg, sl, mn, ru / 1000.0 / frames, rc / frames, sum_x[r] / 1000.0 / frames);
        for (unsigned x = 0; x < m && x < 12 && o > 0 && o < (int)sizeof line - 60; x++) {
            const unsigned f = ord[x];
            o += snprintf(line + o, sizeof line - (size_t)o, " %#x%s %.3f [%.1f]", dc_va[f], f < DC_NT ? "*" : "", excl_root[r][f] / 1000.0 / frames, cnt_root[r][f] / frames);
        }
        sink(line);
    }
    snprintf(line, sizeof line, "DTIME %s end", tag); sink(line);
}
