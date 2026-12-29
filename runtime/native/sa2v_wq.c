/* sa2v_wq.c: world-query service (branch world-query; docs/WORLD_QUERY.md). Keys: see sa2v_wq.h.
 * Lean ClipObject 0x488C80 and CheckDistance 0x77FBD0 (plain float C on the guest structures, with a verify mode), the WQ shutdown line, and
 * the host census (SA2V_WQ_CENSUS) the design decisions come from. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "sa2v_wq.h"

#if defined(__arm__)
#  include "offsets_vita.h"
#  define N_EAX VITA_EAX
#  define N_ECX VITA_ECX
#  define N_EDX VITA_EDX
#  define N_ESP VITA_ESP
#  define N_CW  VITA_FPU_CW
#  define N_SW  VITA_FPU_SW
#  define N_ST0 VITA_ST0
#  define N_STS VITA_ST_STRIDE
#else
#  include "offsets_host.h"
#  define N_EAX HOST_EAX
#  define N_ECX HOST_ECX
#  define N_EDX HOST_EDX
#  define N_ESP HOST_ESP
#  define N_CW  HOST_FPU_CW
#  define N_SW  HOST_FPU_SW
#  define N_ST0 HOST_ST0
#  define N_STS HOST_ST_STRIDE
#endif
#pragma STDC FP_CONTRACT OFF
#if defined(__clang__)
#pragma clang fp contract(off)
#endif

typedef uint8_t u8;
typedef float __attribute__((may_alias, aligned(4))) f32a;
typedef uint32_t __attribute__((may_alias, aligned(1))) u32u;
static inline uint32_t rd32(const u8 *p) { return *(const u32u *)p; }
static inline void wr32(u8 *p, uint32_t v) { *(u32u *)p = v; }
static inline float ldf(const u8 *p) { return *(const f32a *)p; }
static inline int pc24(const u8 *s) { uint16_t cw; memcpy(&cw, s + N_CW, 2); return (cw & 0x300u) == 0; }
extern volatile uint32_t sa2v_cur_fn;
#define MARK(va) (sa2v_cur_fn = (va))

int sa2v_wq;
/* counters: [0] clip lean calls, [1] clip fallbacks (not PC24 / guard), [2] clip verify calls, [3] verify mismatches (eax, ecx, esp, [task+10h]) in [3..6],
 * [7] clip verify skipped (fallback), [8] dist lean, [9] dist fallbacks, [10] dist verify, [11] dist verify bad, [12] dist verify skipped */
static uint32_t wq_n[16];
int sa2v_wq_line(char *b, int n);
#if !defined(__arm__)
static void wq_progress(void);
#define WQ_PROGRESS(c) do { if (((c) & 0x3FFFFu) == 0) wq_progress(); } while (0)
#else
#define WQ_PROGRESS(c) ((void)0)
#endif
static uint32_t wq_bad_log;

#if !defined(__arm__)
static int wq_mut;   /* host mutation test (SA2V_WQ_MUT=n): 1 = ClipObject does not test the camera object, 2 = player 1 not tested, 3 = CheckDistance sums dz twice; verify must flag each */
#define WQ_MUT(n) (wq_mut == (n))
#else
#define WQ_MUT(n) 0
#endif
/* guard: a float difference that is zero or has 2^-60 <= |d| < 2^60. Inside it every square and sum of the sphere / distance tests lies in float's
 * normal range, where the x87's PC24 arithmetic (24-bit rounding, wide exponent) and plain single-precision float arithmetic give the same value
 * (each op is one correctly rounded + - * of float operands; double rounding through the PC24 helper is innocuous: 53 >= 2 * 24 + 2). NaN / Inf fail. */
static inline int wq_dok(float d) { uint32_t b; memcpy(&b, &d, 4); b &= 0x7FFFFFFFu; return b == 0 || b - 0x21800000u < 0x3C000000u; }
/* 1 = the point (cx, cy, cz) is within r2 of the position at guest address P (0x488340's test; EAX of the guest), 0 = not, -1 = guard failed */
static inline int wq_sph(const u8 *g, uint32_t P, float cx, float cy, float cz, float r2) {
    const float d = cx - ldf(g + P);
    if (!wq_dok(d)) return -1;
    const float sq = d * d;
    if (r2 < sq) return 0;
    const float dd = cy - ldf(g + P + 4);
    if (!wq_dok(dd)) return -1;
    const float t = dd * dd + sq;
    if (t > r2) return 0;
    const float de = cz - ldf(g + P + 8);
    if (!wq_dok(de)) return -1;
    const float u = de * de + t;
    return !(u > r2);
}

/* ---- ClipObject 0x488C80 (usercall EDX = task, float range on the stack, plain ret; the caller pops the argument) ----
 * Returns 1 and sets [task+10h] = 0x46F720 (DeleteObject) when the object is within range of none of: the camera object ([1A5A784h], unless
 * [174AFC0h] != 0), player 0 ([1DEA6C0h]), player 1 ([1DEA6C4h]); else 0. The reference body writes only dead stack below ESP besides that.
 * clip_calc computes (EAX, ECX, delete) without writing: 1 = done, 0 = use the reference (not PC24 / guard failed / odd input). */
void *wq_real_488c80(void *, uint32_t, void *);
static inline int clip_calc(const u8 *s, const u8 *g, uint32_t *eax_o, uint32_t *ecx_o, int *del_o) {
    if (__builtin_expect(!pc24(s), 0)) return 0;
    const uint32_t esp = rd32(s + N_ESP), task = rd32(s + N_EDX);
    uint32_t ecx = rd32(s + N_ECX);
    const uint32_t ocp = rd32(g + task + 0x30);
    if (ocp && (g[ocp + 2] & 8u)) { *eax_o = 0; *ecx_o = ecx; *del_o = 0; return 1; }
    const float range = ldf(g + esp + 4);
    if (range == ldf(g + 0x8AF004u)) { *eax_o = 0; *ecx_o = ecx; *del_o = 0; return 1; }
    const uint32_t d1 = rd32(g + task + 0x34);
    const float cx = ldf(g + d1 + 0x14), cy = ldf(g + d1 + 0x18), cz = ldf(g + d1 + 0x1C);
    uint32_t ref[3]; unsigned n = 0;
    if (g[0x174AFC0u] == 0 && !WQ_MUT(1)) { const uint32_t c = rd32(g + 0x1A5A784u); if (c) ref[n++] = c; }
    { const uint32_t p = rd32(g + 0x1DEA6C0u); if (p) ref[n++] = p; }
    { const uint32_t p = WQ_MUT(2) ? 0 : rd32(g + 0x1DEA6C4u); if (p) ref[n++] = p; }
    for (unsigned i = 0; i < n; i++) {
        const int r = wq_sph(g, ref[i] + 0x14u, cx, cy, cz, range);
        if (r < 0) return 0;
        ecx = rd32(g + ref[i] + 0x14u);   /* the guest's `pop ecx` after the test: the reference position's x (finite here) */
        if (r) { *eax_o = 0; *ecx_o = ecx; *del_o = 0; return 1; }
    }
    *eax_o = 1; *ecx_o = ecx; *del_o = 1;
    return 1;
}
#ifdef SA2V_WQ_CENSUS
#define WQC_ENTER(id) wq_c_enter(id, (const u8 *)state, (const u8 *)memory)
#define WQC_LEAVE(id) wq_c_leave(id, (const u8 *)state, (const u8 *)memory)
#else
#define WQC_ENTER(id) ((void)0)
#define WQC_LEAVE(id) ((void)0)
#endif
static __attribute__((noinline)) void *clip_verify(void *state, uint32_t pc, void *memory) {
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    uint32_t e1 = 0, c1 = 0; int d1 = 0;
    const int ok = clip_calc(s, g, &e1, &c1, &d1);
    const uint32_t task = rd32(s + N_EDX), esp0 = rd32(s + N_ESP), old10 = rd32(g + task + 0x10);
    void *r = wq_real_488c80(state, pc, memory);
    if (!ok) { wq_n[7]++; return r; }
    wq_n[2]++; WQ_PROGRESS(wq_n[2]);
    const uint32_t e2 = rd32(s + N_EAX), c2 = rd32(s + N_ECX), esp2 = rd32(s + N_ESP), n10 = rd32(g + task + 0x10), x10 = d1 ? 0x46F720u : old10;
    const int bad_e = e1 != e2, bad_c = c1 != c2, bad_s = esp2 != esp0 + 4, bad_w = n10 != x10;
    if (bad_e | bad_c | bad_s | bad_w) {
        wq_n[3] += bad_e; wq_n[4] += bad_c; wq_n[5] += bad_s; wq_n[6] += bad_w;
        if (wq_bad_log++ < 8) { fprintf(stderr, "WQ clip MISMATCH task %08x eax %u/%u ecx %08x/%08x esp %08x/%08x w10 %08x/%08x\n", task, e1, e2, c1, c2, esp0 + 4, esp2, x10, n10); fflush(stderr); }
    }
    return r;
}
void *sub_488c80(void *state, uint32_t pc, void *memory) {
    const int m = sa2v_wq;
    if (__builtin_expect(!(m & WQ_CLIP), 1)) {
        WQC_ENTER(WQC_CLIP); void *r = wq_real_488c80(state, pc, memory); WQC_LEAVE(WQC_CLIP); return r;
    }
    if (__builtin_expect(m & WQ_VERIFY, 0)) return clip_verify(state, pc, memory);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    uint32_t e, c; int d;
    WQC_ENTER(WQC_CLIP);
    if (__builtin_expect(clip_calc(s, g, &e, &c, &d), 1)) {
        MARK(0x488C80U);
        const uint32_t task = rd32(s + N_EDX);
        if (d) wr32((u8 *)g + task + 0x10, 0x46F720u);
        wr32(s + N_EAX, e); wr32(s + N_ECX, c); wr32(s + N_ESP, rd32(s + N_ESP) + 4u);
        WQC_LEAVE(WQC_CLIP);
        wq_n[0]++;
        return memory;
    }
    wq_n[1]++;
    void *r = wq_real_488c80(state, pc, memory);
    WQC_LEAVE(WQC_CLIP);
    return r;
}

/* ---- CheckDistance 0x77FBD0 (EAX = point B, ECX = point A, result in ST0 = sqrt(dx^2 + dy^2 + dz^2), 0.0 when the sum is below the constant 0x904DE0) ---- */
void *wq_real_77fbd0(void *, uint32_t, void *);
static inline int dist_calc(const u8 *s, const u8 *g, float *res) {
    if (__builtin_expect(!pc24(s), 0)) return 0;
    const uint32_t a = rd32(s + N_EAX), c = rd32(s + N_ECX);
    const float dy = ldf(g + c + 4) - ldf(g + a + 4), dx = ldf(g + c) - ldf(g + a), dz = ldf(g + c + 8) - ldf(g + a + 8);
    if (!(wq_dok(dy) & wq_dok(dx) & wq_dok(dz))) return 0;
    const float dx2 = dx * dx, dy2 = dy * dy, dz2 = dz * dz;
    const float sum = WQ_MUT(3) ? (dy2 + dx2) + dz2 + dz2 : (dy2 + dx2) + dz2;
    double cst; memcpy(&cst, g + 0x904DE0u, 8);
    *res = ((double)sum < cst) ? ldf(g + 0x8AF004u) : sqrtf(sum);
    return 1;
}
static inline void dist_put(u8 *s, float r) {   /* ST0 = r (one value pushed), ESP + 4 */
    uint16_t sw; memcpy(&sw, s + N_SW, 2);
    const unsigned top = (((unsigned)sw >> 11) - 1u) & 7u;
    const double v = (double)r; memcpy(s + N_ST0 + N_STS * top, &v, 8);
    sw = (uint16_t)((sw & ~0x3800u) | (top << 11)); memcpy(s + N_SW, &sw, 2);
    wr32(s + N_ESP, rd32(s + N_ESP) + 4u);
}
static __attribute__((noinline)) void *dist_verify(void *state, uint32_t pc, void *memory) {
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    float r1 = 0; const int ok = dist_calc(s, g, &r1);
    const uint32_t esp0 = rd32(s + N_ESP); uint16_t sw0; memcpy(&sw0, s + N_SW, 2);
    void *r = wq_real_77fbd0(state, pc, memory);
    if (!ok) { wq_n[12]++; return r; }
    wq_n[10]++; WQ_PROGRESS(wq_n[10]);
    uint16_t sw2; memcpy(&sw2, s + N_SW, 2);
    const unsigned top = ((unsigned)sw2 >> 11) & 7u; double v; memcpy(&v, s + N_ST0 + N_STS * top, 8);
    uint64_t b1, b2; const double e = (double)r1; memcpy(&b1, &e, 8); memcpy(&b2, &v, 8);
    if (b1 != b2 || rd32(s + N_ESP) != esp0 + 4 || top != ((((unsigned)sw0 >> 11) - 1u) & 7u)) {
        wq_n[11]++;
        if (wq_bad_log++ < 8) { fprintf(stderr, "WQ dist MISMATCH lean %.9g real %.9g top %u/%u\n", (double)r1, v, top, (((unsigned)sw0 >> 11) - 1u) & 7u); fflush(stderr); }
    }
    return r;
}
void *sub_77fbd0(void *state, uint32_t pc, void *memory) {
    const int m = sa2v_wq;
    if (__builtin_expect(!(m & WQ_DIST), 1)) {
        WQC_ENTER(WQC_DIST); void *r = wq_real_77fbd0(state, pc, memory); WQC_LEAVE(WQC_DIST); return r;
    }
    if (__builtin_expect(m & WQ_VERIFY, 0)) return dist_verify(state, pc, memory);
    u8 *s = (u8 *)state; float r;
    WQC_ENTER(WQC_DIST);
    if (__builtin_expect(dist_calc(s, (const u8 *)memory, &r), 1)) {
        MARK(0x77FBD0U);
        dist_put(s, r);
        WQC_LEAVE(WQC_DIST);
        wq_n[8]++;
        return memory;
    }
    wq_n[9]++;
    void *rr = wq_real_77fbd0(state, pc, memory);
    WQC_LEAVE(WQC_DIST);
    return rr;
}

#if !defined(__arm__)
static void wq_progress(void) { char b[400]; if (sa2v_wq_line(b, sizeof b) > 0) { fprintf(stderr, "%s\n", b); fflush(stderr); } }
#endif
/* the shutdown / host exit line (main.c: STOP line); nothing when wq is 0 and nothing ran */
extern uint64_t sa2v_wq_mir_checks __attribute__((weak)), sa2v_wq_mir_mism __attribute__((weak));   /* sa2v_setnat.c: the SET mirror verify (wq bit 4 + 16) */
int sa2v_wq_line(char *b, int n) {
    if (!sa2v_wq && !wq_n[0] && !wq_n[8]) return 0;
    return snprintf(b, (size_t)n, "WQLINE wq %d clip lean %u fallback %u verify %u bad(eax %u ecx %u esp %u w10 %u) skipped %u | dist lean %u fallback %u verify %u bad %u skipped %u | setmir verify scans %llu mismatches %llu",
                    sa2v_wq, wq_n[0], wq_n[1], wq_n[2], wq_n[3], wq_n[4], wq_n[5], wq_n[6], wq_n[7], wq_n[8], wq_n[9], wq_n[10], wq_n[11], wq_n[12],
                    (unsigned long long)(&sa2v_wq_mir_checks ? sa2v_wq_mir_checks : 0), (unsigned long long)(&sa2v_wq_mir_mism ? sa2v_wq_mir_mism : 0));
}
__attribute__((constructor)) static void wq_env(void) {
#if !defined(__arm__)
    const char *e = getenv("SA2V_WQ"); if (e) sa2v_wq = atoi(e);
    e = getenv("SA2V_WQ_MUT"); if (e) wq_mut = atoi(e);
#endif
}

#ifdef SA2V_WQ_CENSUS
#include <time.h>
#include <pthread.h>
#define N_ESI HOST_ESI
#define N_EDI HOST_EDI

static uint64_t now_ns(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec; }
static const char *const fn_name[WQC_N] = { "ClipObject_488C80", "Sphere_488340", "CheckDistance_77FBD0", "LandQuery_48CE40", "SensorScan_48C290",
                                            "Poly_48BAF0", "Query_47CD60", "Gather_47D160", "MeshProbe_48C5E0", "SetSweep_488630" };
#define HS 16384u
#define NSITE 12
typedef struct {
    uint64_t calls, ns, rep_tick, rep_prev, prev_known, ret1, uniq_slot_calls;
    uint32_t tick_calls, tick_max, ticks_active;
    uint64_t tick_sum_sq;
    struct { uint32_t ret; uint64_t calls, rep_tick, rep_prev, ns; } site[NSITE];
    uint64_t set[HS]; uint32_t setstamp[HS];      /* keys seen in this tick */
    uint32_t slotkey_stamp[HS]; uint64_t slotkey[HS], slotid[HS];   /* last key of a slot (previous call of the same task / site) */
    uint32_t slotseen[HS], slotseen_tick[HS];     /* distinct slots per tick */
    uint64_t t0; uint64_t cur_key, cur_slot; uint32_t cur_ret; int cur_site;
    uint64_t uniq_slots_sum;
} fnstat;
static fnstat st[WQC_N];
static uint32_t gtick = 0xFFFFFFFFu; static uint64_t gticks;
static uint64_t extra[8];
static pthread_t main_t; static int main_set;
static uint64_t off_calls[WQC_N];   /* calls made by threads other than the main guest thread (the one that runs the SET sweep) */
static int dump_on, dump_every = 256;

static inline uint64_t fnv(uint64_t h, uint32_t v) { h ^= v; h *= 1099511628211ull; h ^= h >> 29; return h; }
static uint64_t hashmem(uint64_t h, const u8 *g, uint32_t a, uint32_t n) {
    if (a < 0x400000u || a + n > 0x0A000000u) return fnv(h, a);
    for (uint32_t i = 0; i < n; i += 4) h = fnv(h, rd32(g + a + i));
    return h;
}
static inline int isptr(uint32_t a) { return a >= 0x400000u && a < 0x0A000000u; }

extern uint64_t sa2v_set_skips, sa2v_set_lazy, sa2v_set_first, sa2v_set_second; extern uint32_t sa2v_set_idx_builds, sa2v_set_idx_stale, sa2v_set_idx_fail; extern int sa2v_set_nat;
static uint32_t set_listn_sum, set_listn_max;
static double timer_pair_ns(void) { const uint64_t t0 = now_ns(); volatile uint64_t sink = 0; for (int i = 0; i < 20000; i++) { const uint64_t a = now_ns(); const uint64_t b = now_ns(); sink += b - a; } return (double)(now_ns() - t0) / 20000.0; }
static void dump(void) {
    fprintf(stderr, "WQBEGIN ticks %llu timer_pair_ns %.1f (subtract from host_ns/call)\n", (unsigned long long)gticks, timer_pair_ns());
    for (int i = 0; i < WQC_N; i++) {
        fnstat *f = &st[i];
        if (!f->calls) continue;
        const double tk = gticks ? (double)gticks : 1.0;
        fprintf(stderr, "WQ %-22s calls/tick %7.2f max/tick %4u uniqslots/tick %7.2f  rep_same_tick %5.1f%%  rep_prev_call %5.1f%% (of %llu known)  ret1 %llu  host_ns/call %7.1f  host_us/tick %7.2f\n",
                fn_name[i], (double)f->calls / tk, f->tick_max, (double)f->uniq_slots_sum / tk, 100.0 * (double)f->rep_tick / (double)f->calls,
                f->prev_known ? 100.0 * (double)f->rep_prev / (double)f->prev_known : 0.0, (unsigned long long)f->prev_known, (unsigned long long)f->ret1,
                (double)f->ns / (double)f->calls, (double)f->ns / 1000.0 / tk);
        for (int k = 0; k < NSITE && f->site[k].calls; k++)
            fprintf(stderr, "WQ   site %06x calls/tick %7.2f rep_same_tick %5.1f%% rep_prev %5.1f%% ns/call %7.1f\n", f->site[k].ret, (double)f->site[k].calls / tk,
                    100.0 * (double)f->site[k].rep_tick / (double)f->site[k].calls, 100.0 * (double)f->site[k].rep_prev / (double)f->site[k].calls, (double)f->site[k].ns / (double)f->site[k].calls);
    }
    for (int i = 0; i < WQC_N; i++) if (off_calls[i]) fprintf(stderr, "WQOFF %s calls_off_main_thread %llu (%.2f/tick)\n", fn_name[i], (unsigned long long)off_calls[i], (double)off_calls[i] / (gticks ? (double)gticks : 1.0));
    for (int i = 0; i < 8; i++) if (extra[i]) fprintf(stderr, "WQX %d %llu\n", i, (unsigned long long)extra[i]);
    fprintf(stderr, "WQSET set_nat %d list_entries/tick avg %.1f max %u  tested_misses(skips)/tick %.1f  lazy_index_skips/tick %.1f  builds %u stale %u fail %u  scan: first-test-miss/tick %.1f full-test/tick %.1f\n", sa2v_set_nat,
            (double)set_listn_sum / (st[WQC_SETSWEEP].calls ? (double)st[WQC_SETSWEEP].calls : 1.0), set_listn_max, (double)sa2v_set_skips / (gticks ? (double)gticks : 1.0),
            (double)sa2v_set_lazy / (gticks ? (double)gticks : 1.0), sa2v_set_idx_builds, sa2v_set_idx_stale, sa2v_set_idx_fail, (double)sa2v_set_first / (gticks ? (double)gticks : 1.0), (double)sa2v_set_second / (gticks ? (double)gticks : 1.0));
    fprintf(stderr, "WQEND\n");
}
static void wq_atexit(void) { dump(); }
__attribute__((constructor)) static void wq_ctor(void) {
    const char *e;
    if (getenv("SA2V_WQ_CENSUS")) { dump_on = 1; atexit(wq_atexit); }
    e = getenv("SA2V_WQ_DUMP"); if (e) dump_every = atoi(e);
}

void wq_c_enter(int id, const u8 *s, const u8 *g) {
    if (!dump_on) return;
    if (!main_set) { main_t = pthread_self(); main_set = 1; }
    if (!main_set || !pthread_equal(pthread_self(), main_t)) { if (main_set) off_calls[id]++; st[id].cur_site = -1; return; }
    fnstat *f = &st[id];
    const uint32_t tick = rd32(g + 0x0174B03Cu);
    if (tick != gtick) {
        gtick = tick; gticks++;
        for (int i = 0; i < WQC_N; i++) { fnstat *q = &st[i]; if (q->tick_calls) { q->ticks_active++; if (q->tick_calls > q->tick_max) q->tick_max = q->tick_calls; } q->tick_calls = 0; }
        if (dump_every && gticks % (uint64_t)dump_every == 0) dump();
    }
    const uint32_t esp = rd32(s + N_ESP), ret = rd32(g + esp);
    const uint32_t eax = rd32(s + N_EAX), ecx = rd32(s + N_ECX), edx = rd32(s + N_EDX);
    uint64_t h = 1469598103934665603ull, slot;
    if (id == WQC_CLIP) {
        const uint32_t task = edx, rng = rd32(g + esp + 4), ocp = rd32(g + task + 0x30), d1 = rd32(g + task + 0x34);
        h = fnv(h, rng); h = fnv(h, ocp ? (uint32_t)g[ocp + 2] + 1u : 0u);
        h = hashmem(h, g, d1 + 0x14, 12);
        h = fnv(h, g[0x174afc0]);
        const uint32_t refs[3] = { rd32(g + 0x1a5a784u), rd32(g + 0x1dea6c0u), rd32(g + 0x1dea6c4u) };
        for (int i = 0; i < 3; i++) { h = fnv(h, refs[i]); if (refs[i]) h = hashmem(h, g, refs[i] + 0x14, 12); }
        slot = task;
    } else if (id == WQC_DIST) {
        h = hashmem(h, g, eax, 12); h = hashmem(h, g, ecx, 12); slot = ((uint64_t)ret << 32) ^ eax;
    } else {
        uint32_t cand[8] = { ecx, edx, eax, rd32(s + N_ESI), rd32(s + N_EDI), rd32(g + esp + 4), rd32(g + esp + 8), rd32(g + esp + 12) };
        h = fnv(h, ret); h = fnv(h, ecx); h = fnv(h, edx); h = fnv(h, eax);
        for (int i = 0; i < 8; i++) { h = fnv(h, cand[i]); if (isptr(cand[i]) && i != 5 + 0) h = hashmem(h, g, cand[i], 0x40); }
        slot = ((uint64_t)ret << 32) ^ (isptr(edx) ? edx : isptr(ecx) ? ecx : eax);
        if (id == WQC_SETSWEEP) { uint64_t k = 0; k = fnv(k, rd32(g + 0x1DEA6C0u)); h = fnv(h, (uint32_t)k); }
    }
    if (id == WQC_SETSWEEP) { const uint32_t n = (uint32_t)(int16_t)(g[0x1DDE270] | (g[0x1DDE271] << 8)); set_listn_sum += n; if (n > set_listn_max) set_listn_max = n; }
    f->cur_key = h; f->cur_slot = slot; f->cur_ret = ret;
    f->calls++; f->tick_calls++;
    /* same-tick repeat */
    uint32_t i = (uint32_t)(h & (HS - 1)); int rep = 0;
    for (uint32_t n = 0; n < 8; n++, i = (i + 1) & (HS - 1)) {
        if (f->setstamp[i] != gtick + 1u) { f->setstamp[i] = gtick + 1u; f->set[i] = h; break; }
        if (f->set[i] == h) { rep = 1; break; }
    }
    if (rep) f->rep_tick++;
    /* previous call of the same slot (any tick) */
    uint32_t j = (uint32_t)((slot * 0x9E3779B97F4A7C15ull) >> 40) & (HS - 1); int rp = 0, known = 0;
    if (f->slotkey_stamp[j] && f->slotid[j] == slot) { known = 1; rp = f->slotkey[j] == h; }
    f->slotkey_stamp[j] = 1; f->slotid[j] = slot; f->slotkey[j] = h;
    if (known) { f->prev_known++; if (rp) f->rep_prev++; }
    /* distinct slots per tick */
    if (f->slotseen_tick[j] != gtick + 1u || f->slotseen[j] != (uint32_t)slot) { f->slotseen_tick[j] = gtick + 1u; f->slotseen[j] = (uint32_t)slot; f->uniq_slots_sum++; }
    int k = 0; while (k < NSITE - 1 && f->site[k].calls && f->site[k].ret != ret) k++;
    f->site[k].ret = ret; f->site[k].calls++; if (rep) f->site[k].rep_tick++; if (rp) f->site[k].rep_prev++;
    f->cur_site = k; f->t0 = now_ns();
}
void wq_c_leave(int id, const u8 *s, const u8 *g) {
    (void)g;
    if (!dump_on || !main_set || !pthread_equal(pthread_self(), main_t)) return;
    fnstat *f = &st[id];
    const uint64_t dt = now_ns() - f->t0;
    f->ns += dt; f->site[f->cur_site].ns += dt;
    if (id == WQC_CLIP && rd32(s + N_EAX) == 1) f->ret1++;
}
#endif /* SA2V_WQ_CENSUS */
