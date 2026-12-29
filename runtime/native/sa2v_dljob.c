/* sa2v_dljob.c: dl_job, the Dry Lagoon swarm objects' children update as a vertex-worker job (branch dljob, 2026-11-15;
 * the part_job mechanism of sa2v_partjob.inc: sa2v_vj_aux_post, FP environment copied, verify / window modes, joins).
 *
 * What the task does (VERIFIED by disassembly, build/dljob/*.s via tools/dljob/dis.sh): 0x647AE0 is the MainSub of two
 * swarm parents (init 0x647A10: display 0x647B30, delete 0x647A80; init 0x4E66E0: display 0x4E67B0, delete 0x4E6750). It
 *   1. calls the clip check 0x488C80 (EDX = task, the radius [[task+30h]+0Ch] or [905BA0h]): players / camera distance;
 *      far: [task+10h] = 0x46F720 (delete next tick), return;
 *   2. for each child c of the list [task+40h] (linked by +34h; children are 0x184-byte blocks, not tasks) calls 0x4E69B0:
 *      ph = [c+4] + [174B03Ch]; a0 = _ftol(njSin([c+28h] ph) * (float)(int)[tw+8]), a1 = the same with [c+2Ch],
 *      y = njSin([c+24h] ph) * [tw+20h] * [905880h] + [tw+20h] * [9061E8h] (tw = [[c+38h]+34h], the parent's data);
 *      a matrix pushed on the Ninja matrix stack [1A557FCh] (copy, memset, identity), njTranslate (tw+14h..1Ch), rotate Y
 *      a1, rotate X a0, njCalcPoint ((z0, y, z0), z0 = [8AF004h]) -> c+8..c+10h, pop; then 0x7962B0 on the motion
 *      (new - old position): yaw -> [c+18h], pitch -> [c+14h] (two x87 atan2 0x859B6A, njSin / njCos, two _ftol).
 *   Callees, all pure: njSin 0x42AAB0 / njCos 0x42AC30 (tables), _ftol 0x8287C0 (SSE2 path), memset 0x7ACDE0, the leaves
 *   0x427470 / 0x4275B0 / 0x4274E0 / 0x426CC0, atan2 0x859B6A. No allocator, rand, sound, collision or task-list change in
 *   the children update; the only shared state it writes besides the child is the matrix stack's scratch slot above the
 *   top (48 bytes, rewritten whole by every child) and the guest stack below ESP (dead).
 * The job: children 0..n-2 of a parent as plain C with the arithmetic of the translated / native callees (R = PC24
 * rounding as the x86c bodies of sa2v_stagenat.c, the leaves as sa2v_leafdirect.h, the tables as sa2v_native_trig.h,
 * atan2 as sa2v_trignat.c's atan2_direct value path), a private matrix (no matrix stack, no guest stack). Main makes the
 * clip check, posts the job, then runs the LAST child itself through the guest (0x4E69B0): its push / pop leaves the
 * matrix scratch slot exactly as the original order does. A child whose atan2 the value path does not cover (an
 * argument denormal / inf / NaN, or a result exponent 0 / 7FFh) stops the job before anything of it is written; main
 * runs the rest at the join through the guest with the frame counter of the post and the matrix stack bytes restored.
 * Children are independent (each reads only its own record, the parent data, the frame counter and constants).
 * Why it may overlap (HOST-VERIFIED, tools/dljob/census.c trap, Dry Lagoon standing, 8,334 parent calls, 16 children each):
 * nothing but the parent itself and the display pass reads or writes the job's words (children +4..+3Bh, the parent data
 * +8 / +14h..+23h) between a parent call and the same parent's next call; the readers are the display walks 0x647B30 /
 * 0x647CA0 (and a display at 0x63DF9F reading the parent data). The six parents run back to back near the end of task
 * list 2 (the rest of the list after the last one: ~2 % of their time), so joining at the next task list would leave
 * nothing to overlap; the job is joined BEFORE:
 *   J_TASK the next call of a parent whose job is pending (the next tick, its children's next update),
 *   J_DISP the display passes 0x4704B0 / 0x470840 (sa2v_cpu_sections.c),
 *   J_DEL  the swarm delete subs 0x647A80 / 0x4E6750 (--wrap below: they free the children),
 *   J_SYNC live A/B switch / shutdown / more than DJ_RING jobs pending.
 * Registers: the runner call sites 0x46F8E6 / 0x46F941 (`add esp,4; cmp [esi+0Ch],0`) leave EAX / ECX / EDX, the x87 SW
 * and the flags dead (part_job, VERIFIED); 0x647AE0 is reached only as a MainSub (the exe holds its address only at
 * 0x4E6719 / 0x647A49, the two inits' `mov [edi+10h], 647AE0h`).
 * Not posted (the original runs, counted): not PC24 / RC nearest / PM, [1D19BA4h] == 0 (_ftol x87 path), the atan2 CRT
 * globals ([938B7Eh] == 5, [17517F8h] != 0, the pi/2 constant at 922EEAh), no worker, matrix stack at its limits, more
 * than DJ_MAXCH children. Fewer than 2 children: the original (nothing to overlap).
 * Keys: run.cfg dl_job= (host env SA2V_DL_JOB), 0 off (default), 1 the job, 2 verify at the slot (dj_verify: the kernel on
 * all children and dl_job=1's whole main path with an immediate join, each against the original from the same snapshot:
 * every child record byte, the task record, the matrix stack pointer and scratch bytes; the original's result is kept), 3 the job + window check at the join (the inputs unchanged since the post, every child record
 * unchanged since the worker finished). DLJOB line at stop. Host mutants SA2V_DJ_MUT: 1 one bit of one child's x,
 * 2 rotations swapped for one child, 3 the last child not run; SA2V_DJ_STOPAT=k: every job stops at its k-th child
 * (exercises the resume path). */
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#if defined(__arm__)
#  include "offsets_vita.h"
#  define N_ESP VITA_ESP
#  define N_CW  VITA_FPU_CW
#else
#  include "offsets_host.h"
#  define N_ESP HOST_ESP
#  define N_CW  HOST_FPU_CW
#endif
#include "sa2v_vtxjob.h"
#include "sa2v_guestcall.h"
#pragma STDC FP_CONTRACT OFF
#if defined(__clang__)
#pragma clang fp contract(off)
#endif
typedef uint8_t u8;
typedef void *gfn(void *, uint32_t, void *);
uint64_t sa2v_plat_mono_us(void);
typedef float __attribute__((may_alias, aligned(4))) f32a;
typedef uint32_t __attribute__((may_alias, aligned(1))) u32u;
static inline uint32_t rd32(const u8 *p) { return *(const u32u *)p; }
static inline void wr32(u8 *p, uint32_t v) { *(u32u *)p = v; }
static inline float ldf(const u8 *p) { return *(const f32a *)p; }
static inline double ldd(const u8 *p) { double v; memcpy(&v, p, 8); return v; }
static inline uint32_t fbits(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }
/* a float store from the x87 (stf of the x86c bodies): a NaN stored is quiet */
static inline float qf(double v) {
    float f = (float)v; uint32_t u; memcpy(&u, &f, 4);
    if ((u & 0x7F800000u) == 0x7F800000u && (u & 0x007FFFFFu)) { u |= 0x00400000u; memcpy(&f, &u, 4); }
    return f;
}
/* PC24 rounding as the translated code does it (sa2v_stagenat.c r24 / r24_wide, copied) */
static __attribute__((noinline, cold)) double r24_wide(double v) {
    double a = v < 0 ? -v : v;
    if (!(a - a == 0) || a == 0) return v;
    double scale = 1;
    for (int i = 0; i < 9 && a >= 0x1p126; i++) { v *= 0x1p-128; a *= 0x1p-128; scale *= 0x1p128; }
    for (int i = 0; i < 9 && a < 0x1p-125; i++) { v *= 0x1p128; a *= 0x1p128; scale *= 0x1p-128; }
    if (!(a >= 0x1p-125 && a < 0x1p126)) return v * scale;
    return (double)(float)v * scale;
}
static inline __attribute__((always_inline)) double r24(double v) {
    uint64_t b; memcpy(&b, &v, 8);
    if (((uint32_t)(b >> 52) & 2047u) - 898u < 251u) return (double)(float)v;
    if ((b & UINT64_C(0x7fffffffffffffff)) == 0) return v;
    return r24_wide(v);
}
#define R(x) r24(x)
static inline unsigned cmpcc(double a, double b) {
    if (__builtin_isunordered(a, b)) return 0x4500u;
    return a < b ? 0x0100u : a > b ? 0u : 0x4000u;
}
#include "sa2v_native_trig.h"   /* trig_lerp / trig_quiet (njSin / njCos arithmetic) */

int sa2v_dl_job = 1;   /* default on (Vita: +10.9 % DL, verify 0 bad); run.cfg dl_job=0 turns it off */
volatile uint32_t sa2v_dj_ticket;   /* the last posted ticket (FIFO: done(last) = all done); 0 = nothing pending */
enum { DJ_J_TASK, DJ_J_DISP, DJ_J_DEL, DJ_J_SYNC, DJ_NJ };
static const char *const dj_jn[DJ_NJ] = { "task", "disp", "del", "sync" };
#define DJ_MAXCH 256u      /* children one job takes (Dry Lagoon: see DLJOB line) */
#define DJ_RING 16u        /* jobs pending at once (6 parents a tick in Dry Lagoon); more: joined first */
typedef struct {
    u8 *g; uint32_t csr;
    uint32_t task, fc; float z0;                  /* frame counter and [8AF004h] as at the post */
    uint32_t n, ch[DJ_MAXCH];
    uint32_t ndone; int stopped;                  /* children written; stopped: ch[ndone] onward left for main */
    uint32_t us;
} dj_job_t;
static dj_job_t DJ[DJ_RING];
static uint32_t dj_lo, dj_hi;   /* pending jobs [dj_lo, dj_hi) (ring indices mod DJ_RING) */
/* Wave 33C: single-job per-frame batch for sa2v_dl_job == 1 (Core 1 walks child lists -> 1 post/frame instead of 15!) */
#define DJ_BMAX 32u
typedef struct {
    u8 *g; uint32_t csr, fc; float z0;
    uint32_t ntasks, tasks[DJ_BMAX];
    uint32_t kids_done, nstop, stop_c[DJ_BMAX];
    uint32_t us;
} dj_bjob_t;
static dj_bjob_t dj_bjob;
static uint32_t dj_b_tasks[DJ_BMAX], dj_b_n;
static uint32_t dj_last_tasks[DJ_BMAX], dj_last_n;
volatile uint32_t sa2v_dj_batch_pending;
static int dj_bjob_active;
static struct { uint32_t calls, posts, inl[8], clipped, kids, kids_job, kids_main, joins[DJ_NJ], waits[DJ_NJ], resumed, kids_resumed, stop_why[3],
                v_ok, v_bad, v_kbad, v_pbad, v_kids, v_stop, w_ok, w_bad, w_in, w_out; uint64_t wait_us, job_us, post_us, main_us, win_first_us, win_last_us; } DS;
static uint64_t dj_t_first, dj_t_last;   /* the first / last post of the pending batch (window lengths, DLJOB line) */
static const char *const dj_inn[8] = { "fp", "ftol", "atan2g", "worker", "mstack", "many", "few", "verify" };
static void *dj_state; static u8 *dj_mem;
#if !defined(__arm__)
static int dj_mut, dj_stopat;
#endif

#if defined(__arm__)
static inline uint32_t dj_csr(void) { uint32_t f; __asm__ volatile("vmrs %0, fpscr" : "=r"(f) :: "memory"); return f; }
static inline void dj_setcsr(uint32_t f) { __asm__ volatile("vmsr fpscr, %0" :: "r"(f) : "memory"); }
#define DJ_RC_NEAREST(f) ((f) & ~(3u << 22))   /* FPSCR RMode = 00 */
#else
#include <xmmintrin.h>
static inline uint32_t dj_csr(void) { __asm__ volatile("" ::: "memory"); const uint32_t f = _mm_getcsr(); __asm__ volatile("" ::: "memory"); return f; }
static inline void dj_setcsr(uint32_t f) { __asm__ volatile("" ::: "memory"); _mm_setcsr(f); __asm__ volatile("" ::: "memory"); }
#define DJ_RC_NEAREST(f) ((f) & ~(3u << 13))   /* MXCSR RC = 00 */
#endif

/* ---- the arithmetic (PC24, RC nearest) ---- */
/* njSin / njCos 0x42AAB0 / 0x42AC30 values (sa2v_native_trig.h trig_sin / trig_cos without the frame writes) */
static inline float dj_sin(const u8 *g, uint32_t ang) {
    const uint32_t idx = ((uint32_t)((int32_t)ang >> 4)) & 0xFFFu, q = idx & 0xC00u, fr = ang & 0xFu;
    float a, b;
    if (fr == 0) {
        switch (q) {
        case 0x000: a = ldf(g + 0x008ACF88u + 4 * idx); break;
        case 0x400: a = ldf(g + 0x008AEF88u - 4 * idx); break;
        case 0x800: a = -ldf(g + 0x008AAF88u + 4 * idx); break;
        default: a = -ldf(g + 0x008B0F88u - 4 * idx); break;
        }
        return trig_quiet(a);
    }
    switch (q) {
    case 0x000: a = ldf(g + 0x008ACF88u + 4 * idx); b = ldf(g + 0x008ACF8Cu + 4 * idx); break;
    case 0x400: a = ldf(g + 0x008AEF88u - 4 * idx); b = ldf(g + 0x008AEF88u - (4 * idx + 4)); break;
    case 0x800: a = -ldf(g + 0x008AAF88u + 4 * idx); b = -ldf(g + 0x008AAF8Cu + 4 * idx); break;
    default: a = -ldf(g + 0x008B0F88u - 4 * idx); b = -ldf(g + 0x008B0F88u - (4 * idx + 4)); break;
    }
    return trig_quiet(trig_lerp(a, b - a, fr, 1));
}
static inline float dj_cos(const u8 *g, uint32_t ang) {
    const uint32_t idx = ((uint32_t)((int32_t)ang >> 4)) & 0xFFFu, q = idx & 0xC00u, fr = ang & 0xFu;
    float a, b;
    if (fr == 0) {
        switch (q) {
        case 0x000: a = ldf(g + 0x008ADF88u - 4 * idx); break;
        case 0x400: a = -ldf(g + 0x008ABF88u + 4 * idx); break;
        case 0x800: a = -ldf(g + 0x008AFF88u - 4 * idx); break;
        default: a = ldf(g + 0x008A9F88u + 4 * idx); break;
        }
        return trig_quiet(a);
    }
    switch (q) {
    case 0x000: a = ldf(g + 0x008ADF88u - 4 * idx); b = ldf(g + 0x008ADF88u - (4 * idx + 4)); break;
    case 0x400: a = -ldf(g + 0x008ABF88u + 4 * idx); b = -ldf(g + 0x008ABF8Cu + 4 * idx); break;
    case 0x800: a = -ldf(g + 0x008AFF88u - 4 * idx); b = -ldf(g + 0x008AFF88u - (4 * idx + 4)); break;
    default: a = ldf(g + 0x008A9F88u + 4 * idx); b = ldf(g + 0x008A9F8Cu + 4 * idx); break;
    }
    return trig_quiet(trig_lerp(a, b - a, fr, 1));
}
/* _ftol 0x8287C0, SSE2 path (cvttsd2si; [1D19BA4h] != 0 checked at the post) */
static inline uint32_t dj_ftol(double t) { return (t > -2147483649.0 && t < 2147483648.0) ? (uint32_t)(int32_t)t : 0x80000000u; }
/* atan2 0x859B6A on ST0 = x, ST1 = y (sa2v_trignat.c atan2_direct's value path; its globals / CW checked at the post):
 * 1 = *r set, 0 = not covered (the guest runs it) */
static inline int dj_isz(double v) { uint64_t b; memcpy(&b, &v, 8); return (b << 1) == 0; }
static inline int dj_norm(double v) { uint64_t b; memcpy(&b, &v, 8); const uint32_t e = (uint32_t)(b >> 52) & 2047u; return e != 0 && e != 2047u; }
static inline int dj_atan2(double y, double x, double *r) {
    const int zx = dj_isz(x), zy = dj_isz(y);
    if (!dj_norm(y) && !zy) return 0;
    if (!dj_norm(x) && !zx) return 0;
    const double pi = 3.141592653589793115997963468544185161590576171875;
    const int sx = !zx && __builtin_signbit(x) != 0, sy = !zy && __builtin_signbit(y) != 0;
    double v;
    if (zx && !zy) { v = 1.5707963267948965579989817342720925807952880859375; if (sy) v = -v; }
    else if (!zy) {
        v = atan2(sy ? -y : y, sx ? -x : x);
        if (sx) v = pi - v;
        if (sy) v = -v;
        uint64_t rb; memcpy(&rb, &v, 8);
        const uint32_t ex = (uint32_t)(rb >> 48) & 0x7FF0u;
        if (ex == 0 || ex == 0x7FF0u) return 0;
    } else v = sx ? pi : 0.0;
    *r = v; return 1;
}
/* the rotations on a private matrix (sa2v_leafdirect.h lfd_rot, kind 0 = 0x4274E0 X, 1 = 0x4275B0 Y; ang != 0) */
static inline void dj_rot(const u8 *g, float *m, int kind, uint32_t ang) {
    float C[12]; memcpy(C, m, sizeof C);
    const double sn = dj_sin(g, ang), cn = dj_cos(g, ang), ns = qf(-sn);
#define MC(i) ((double)C[i])
    if (kind == 0) {
        m[1] = qf(R(R(MC(2) * sn) + R(MC(1) * cn)));
        m[2] = qf(R(R(MC(2) * cn) + R(MC(1) * ns)));
        m[5] = qf(R(R(MC(5) * cn) + R(MC(6) * sn)));
        m[6] = qf(R(R(MC(5) * ns) + R(MC(6) * cn)));
        m[9] = qf(R(R(sn * MC(10)) + R(MC(9) * cn)));
        m[10] = qf(R(R(ns * MC(9)) + R(MC(10) * cn)));
    } else {
        m[0] = qf(R(R(MC(0) * cn) + R(ns * MC(2))));
        m[2] = qf(R(R(MC(2) * cn) + R(MC(0) * sn)));
        m[4] = qf(R(R(ns * MC(6)) + R(MC(4) * cn)));
        m[6] = qf(R(R(MC(4) * sn) + R(MC(6) * cn)));
        m[8] = qf(R(R(ns * MC(10)) + R(MC(8) * cn)));
        m[10] = qf(R(R(sn * MC(8)) + R(cn * MC(10))));
    }
#undef MC
}
/* one child (0x4E69B0 + 0x7962B0): 1 = written, 0 = not covered (nothing written). k: index in the job (mutants) */
extern int sa2v_r24x __attribute__((weak));
static inline float dj_sin_f(const u8 *g, uint32_t ang) {
    const uint32_t idx = ((uint32_t)((int32_t)ang >> 4)) & 0xFFFu, q = idx & 0xC00u, fr = ang & 0xFu;
    float a, b;
    switch (q) {
    case 0x000: a = ldf(g + 0x008ACF88u + 4 * idx); b = ldf(g + 0x008ACF8Cu + 4 * idx); break;
    case 0x400: a = ldf(g + 0x008AEF88u - 4 * idx); b = ldf(g + 0x008AEF84u - 4 * idx); break;
    case 0x800: a = -ldf(g + 0x008AAF88u + 4 * idx); b = -ldf(g + 0x008AAF8Cu + 4 * idx); break;
    default: a = -ldf(g + 0x008B0F88u - 4 * idx); b = -ldf(g + 0x008B0F84u - 4 * idx); break;
    }
    return fr ? (b - a) * ((float)fr * 0.0625f) + a : a;
}
static inline float dj_cos_f(const u8 *g, uint32_t ang) {
    const uint32_t idx = ((uint32_t)((int32_t)ang >> 4)) & 0xFFFu, q = idx & 0xC00u, fr = ang & 0xFu;
    float a, b;
    switch (q) {
    case 0x000: a = ldf(g + 0x008ADF88u - 4 * idx); b = ldf(g + 0x008ADF84u - 4 * idx); break;
    case 0x400: a = -ldf(g + 0x008ABF88u + 4 * idx); b = -ldf(g + 0x008ABF8Cu + 4 * idx); break;
    case 0x800: a = -ldf(g + 0x008AFF88u - 4 * idx); b = -ldf(g + 0x008AFF84u - 4 * idx); break;
    default: a = ldf(g + 0x008A9F88u + 4 * idx); b = ldf(g + 0x008A9F8Cu + 4 * idx); break;
    }
    return fr ? (b - a) * ((float)fr * 0.0625f) + a : a;
}
static int dj_child_m(const dj_job_t *J, u8 *g, uint32_t c, uint32_t k, float *mout) {
    const uint32_t tw = rd32(g + rd32(g + c + 0x38u) + 0x34u);
    const uint32_t ph = rd32(g + c + 4u) + J->fc;
    if (__builtin_expect(sa2v_dl_job == 1 && !mout && &sa2v_r24x && sa2v_r24x >= 1 && J->z0 == 0.0f, 1)) {
        const float f30 = (float)(int32_t)rd32(g + tw + 8u);
        const uint32_t a0 = (uint32_t)(int32_t)(dj_sin_f(g, rd32(g + c + 0x28u) * ph) * f30);
        const uint32_t a1 = (uint32_t)(int32_t)(dj_sin_f(g, rd32(g + c + 0x2Cu) * ph) * f30);
        const float tw20 = ldf(g + tw + 0x20u);
        const float yv = (dj_sin_f(g, rd32(g + c + 0x24u) * ph) * tw20) * (float)ldd(g + 0x905880u) + tw20 * (float)ldd(g + 0x9061E8u);
        const float tx = ldf(g + tw + 0x14u), ty = ldf(g + tw + 0x18u), tz = ldf(g + tw + 0x1Cu);
        const float sx = a0 ? dj_sin_f(g, a0) : 0.0f, cx = a0 ? dj_cos_f(g, a0) : 1.0f;
        const float sy = a1 ? dj_sin_f(g, a1) : 0.0f, cy = a1 ? dj_cos_f(g, a1) : 1.0f;
        const float nx = (sy * sx) * yv + tx;
        const float ny = cx * yv + ty;
        const float nz = (cy * sx) * yv + tz;
        const float ox = ldf(g + c + 8u), oy = ldf(g + c + 0xCu), oz = ldf(g + c + 0x10u);
        const float dx = nx - ox, dy = ny - oy, dz = nz - oz;
        const float K = (float)ldd(g + 0x904DB8u);
        const uint32_t yaw = (uint32_t)(int32_t)(atan2f(dx, dz) * K);
        float sc, r2;
        if ((yaw + 0x2000u) & 0x4000u) { sc = dj_sin_f(g, yaw); r2 = atan2f(-dy * sc, dx); }
        else { sc = dj_cos_f(g, yaw); r2 = atan2f(-dy * sc, dz); }
        uint32_t pitch = (uint32_t)(int32_t)(r2 * K);
        if (0.0f > sc) pitch = (uint32_t)(int32_t)(int16_t)((pitch + 0xFFFF8000u) & 0xFFFFu);
        memcpy(g + c + 8u, &nx, 4); memcpy(g + c + 0xCu, &ny, 4); memcpy(g + c + 0x10u, &nz, 4);
        wr32(g + c + 0x18u, yaw); wr32(g + c + 0x14u, pitch);
        return 1;
    }
    const float f30 = qf((double)(int32_t)rd32(g + tw + 8u));
    const uint32_t a0 = dj_ftol(R((double)dj_sin(g, rd32(g + c + 0x28u) * ph) * (double)f30));
    const uint32_t a1 = dj_ftol(R((double)dj_sin(g, rd32(g + c + 0x2Cu) * ph) * (double)f30));
    const float z0 = qf((double)J->z0);
    const double tw20 = ldf(g + tw + 0x20u);
    const double t15 = R(R((double)dj_sin(g, rd32(g + c + 0x24u) * ph) * tw20) * ldd(g + 0x905880u));
    const float yv = qf(R(t15 + R(tw20 * ldd(g + 0x9061E8u))));
    const float ox = ldf(g + c + 8u), oy = ldf(g + c + 0xCu), oz = ldf(g + c + 0x10u);
    /* the matrix: identity, njTranslate (lfd_427470), rotate Y a1, rotate X a0 */
    float m[12] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0 };
    {
        const double x = qf(ldf(g + tw + 0x14u)), y = qf(ldf(g + tw + 0x18u)), z = qf(ldf(g + tw + 0x1Cu));
        m[3] = qf(R(R(R((double)m[2] * z) + R(R((double)m[0] * x) + R((double)m[1] * y))) + (double)m[3]));
        m[7] = qf(R(R(R(R((double)m[4] * x) + R((double)m[5] * y)) + R((double)m[6] * z)) + (double)m[7]));
        m[11] = qf(R(R(R((double)m[10] * z) + R(R(y * (double)m[9]) + R(x * (double)m[8]))) + (double)m[11]));
    }
#if !defined(__arm__)
    if (dj_mut == 2 && k == 1) { if (a0) dj_rot(g, m, 0, a0); if (a1) dj_rot(g, m, 1, a1); } else
#endif
    { if (a1) dj_rot(g, m, 1, a1); if (a0) dj_rot(g, m, 0, a0); }
    /* njCalcPoint (lfd_426cc0, PC24, point) of (z0, y, z0) */
    const float v0 = z0, v1 = yv, v2 = z0;
    float nx = m[1] * v1 + m[0] * v0; nx = nx + m[2] * v2;
    float ny = m[4] * v0 + m[5] * v1; ny = ny + m[6] * v2;
    float nz = m[8] * v0 + m[9] * v1; nz = nz + m[10] * v2;
    nx = m[3] + nx; ny = m[7] + ny; nz = m[11] + nz;
#if !defined(__arm__)
    if (dj_mut == 1 && k == 2) { uint32_t u = fbits(nx) ^ 1u; memcpy(&nx, &u, 4); }
#endif
    /* 0x7962B0 on the motion */
    const float dz = qf(R((double)nz - (double)oz)), dy = qf(R((double)ny - (double)oy)), dx = qf(R((double)nx - (double)ox));
    const double K = ldd(g + 0x904DB8u);
    double r;
    if (!dj_atan2(dx, dz, &r)) return 0;
    const uint32_t yaw = dj_ftol(R((double)qf(r) * K));
    float sc; double r2;
    if ((yaw + 0x2000u) & 0x4000u) { sc = dj_sin(g, yaw); if (!dj_atan2(R(-(double)dy * (double)sc), dx, &r2)) return 0; }
    else { sc = dj_cos(g, yaw); if (!dj_atan2(R(-(double)dy * (double)sc), dz, &r2)) return 0; }
    uint32_t pitch = dj_ftol(R((double)qf(r2) * K));
    if (!((cmpcc((double)J->z0, (double)sc) >> 8) & 0x41u)) pitch = (uint32_t)(int32_t)(int16_t)((pitch + 0xFFFF8000u) & 0xFFFFu);
    /* commit */
    if (mout) memcpy(mout, m, 48);
    memcpy(g + c + 8u, &nx, 4); memcpy(g + c + 0xCu, &ny, 4); memcpy(g + c + 0x10u, &nz, 4);
    wr32(g + c + 0x18u, yaw); wr32(g + c + 0x14u, pitch);
    return 1;
}
static inline int dj_child(const dj_job_t *J, u8 *g, uint32_t c, uint32_t k) { return dj_child_m(J, g, c, k, NULL); }
static void dj_run(void *arg) {   /* the worker */
    dj_job_t *j = (dj_job_t *)arg;
    const uint64_t t0 = sa2v_dl_job > 1 ? sa2v_plat_mono_us() : 0;
    const uint32_t csr0 = dj_csr();
    const int chg = ((csr0 ^ j->csr) & 0x03C00000u) != 0;
    if (chg) dj_setcsr(j->csr);
    uint32_t i = 0;
    for (; i < j->n; i++) {
#if !defined(__arm__)
        if (dj_stopat && i + 1 == (uint32_t)dj_stopat) break;
#endif
        if (!dj_child(j, j->g, j->ch[i], i)) break;
    }
    j->ndone = i; j->stopped = i < j->n;
    if (chg) dj_setcsr(csr0);
    if (t0) j->us = (uint32_t)(sa2v_plat_mono_us() - t0);
}
static void dj_run_batch(void *arg) {
    dj_bjob_t *B = (dj_bjob_t *)arg;
    u8 *const g = B->g;
    const uint32_t csr0 = dj_csr();
    const int chg = ((csr0 ^ B->csr) & 0x03C00000u) != 0;
    if (chg) dj_setcsr(B->csr);
    dj_job_t jt;
    jt.g = g; jt.csr = B->csr; jt.fc = B->fc; jt.z0 = B->z0;
    uint32_t done = 0u, nstop = 0u;
    for (uint32_t ti = 0; ti < B->ntasks; ti++) {
        const uint32_t task = B->tasks[ti];
        uint32_t k = 0u;
        for (uint32_t c = rd32(g + task + 0x40u); c; ) {
            const uint32_t nxt = rd32(g + c + 0x34u);
            if (nxt) __builtin_prefetch(g + nxt, 0, 0);
            if (++k > DJ_MAXCH || !dj_child(&jt, g, c, k - 1u)) {
                if (nstop < DJ_BMAX) B->stop_c[nstop++] = c;
                break;
            }
            done++;
            c = nxt;
        }
    }
    B->kids_done = done;
    B->nstop = nstop;
    if (chg) dj_setcsr(csr0);
}
/* Wave 33C: inline ClipObject (0x488C80, PC24) matching sa2v_ne_obj.c::ne_clip_object bit-for-bit */
static inline int dj_within_f(const u8 *g, uint32_t p, float x, float y, float z, float range) {
    const uint32_t pp = p + 0x14u;
    const float dx = x - ldf(g + pp), dx2 = dx * dx;
    if (range < dx2) return 0;
    const float dy = y - ldf(g + pp + 4u), sum = dx2 + dy * dy;
    if (sum > range) return 0;
    const float dz = z - ldf(g + pp + 8u), sum2 = sum + dz * dz;
    return !(sum2 > range);
}
static inline int dj_clip_fast(u8 *g, uint32_t task, float range) {
    const uint32_t ocp = rd32(g + task + 0x30u);
    if (ocp && (g[ocp + 2u] & 8u)) return 0;
    if (range == 0.0f) return 0;
    const uint32_t d1 = rd32(g + task + 0x34u);
    const float x = ldf(g + d1 + 0x14u), y = ldf(g + d1 + 0x18u), z = ldf(g + d1 + 0x1Cu);
    if (g[0x0174AFC0u] == 0u) {
        const uint32_t cam = rd32(g + 0x01A5A784u);
        if (cam && dj_within_f(g, cam, x, y, z, range)) return 0;
    }
    const uint32_t p0 = rd32(g + 0x01DEA6C0u);
    if (p0 && dj_within_f(g, p0, x, y, z, range)) return 0;
    const uint32_t p1 = rd32(g + 0x01DEA6C4u);
    if (p1 && dj_within_f(g, p1, x, y, z, range)) return 0;
    wr32(g + task + 0x10u, 0x0046F720u);
    return 1;
}

/* ---- main thread ---- */
#if defined(__arm__)
#define DJ_REAL(va) __real_sub_##va
#define DJ_WRAP(va) __wrap_sub_##va
#elif defined(SA2V_DJ_NE_HOST)   /* the native-engine host harness (tools/native/build_host.sh NTICK_MODS=sa2v_dljob NTICK_TSX="647ae0 647a80 4e6750" NTICK_DEFS=-DSA2V_DJ_NE_HOST): verify mode only (no join hooks there) */
#define DJ_REAL(va) tsx_##va
#define DJ_WRAP(va) sub_##va
#else   /* host harness (tools/dljob/build_host.sh): the lifted originals renamed djx_*, the wrappers dje_* */
#define DJ_REAL(va) djx_##va
#define DJ_WRAP(va) dje_##va
#endif
gfn DJ_REAL(647ae0), DJ_REAL(647a80), DJ_REAL(4e6750);
/* the children ch[from..to) through the guest 0x4E69B0 at a join: the frame counter of the post, the matrix stack pointer
 * and the 0x60 bytes from its top restored afterwards (the original wrote them at the slot; later code has rewritten them) */
static void dj_guest_kids(void *s, u8 *g, const dj_job_t *J, uint32_t from, uint32_t to) {
    const uint32_t fc = rd32(g + 0x174B03Cu), top = rd32(g + 0x1A557FCu);
    u8 sv[0x60]; memcpy(sv, g + top, sizeof sv);
    wr32(g + 0x174B03Cu, J->fc);
    for (uint32_t i = from; i < to; i++) gc_call1(s, 0x4E69B0u, J->ch[i]);
    wr32(g + 0x174B03Cu, fc); wr32(g + 0x1A557FCu, top); memcpy(g + top, sv, sizeof sv);
}
/* window check (dl_job=3) */
#define DJ_WMAX 512u    /* window-check children per batch (6 parents x 15 in Dry Lagoon) */
static uint32_t dw_n, dw_a[DJ_WMAX]; static u8 dw_in[DJ_WMAX][0x40], dw_out[DJ_WMAX][0x40];
static uint32_t dwt_n, dwt_a[DJ_RING]; static u8 dwt_in[DJ_RING][0x24];

extern void sa2v_bfly_precomp_join(void) __attribute__((weak));
extern void sa2v_bfly_precomp_invalidate(void) __attribute__((weak));
void sa2v_dj_join(void *state, void *memory, int why);

static uint32_t dj_live_tasks[DJ_BMAX], dj_live_n, dj_live_lvl = 0xFFFFFFFFu;
static inline void dj_live_add(const u8 *g, uint32_t task) {
    const uint32_t lvl = rd32(g + 0x1934B70u) & 0xFFFFu;
    if (lvl != dj_live_lvl) { dj_live_n = 0u; dj_live_lvl = lvl; }
    for (uint32_t i = 0; i < dj_live_n; i++) if (dj_live_tasks[i] == task) return;
    if (dj_live_n < DJ_BMAX) dj_live_tasks[dj_live_n++] = task;
}
static inline void dj_live_del(uint32_t task) {
    for (uint32_t i = 0; i < dj_live_n; i++) {
        if (dj_live_tasks[i] == task) { dj_live_tasks[i] = dj_live_tasks[--dj_live_n]; return; }
    }
}
uint32_t sa2v_dj_get_tasks(const u8 *g, uint32_t *out, uint32_t max_n) {
    if (!g) return 0u;
    const uint32_t lvl = rd32(g + 0x1934B70u) & 0xFFFFu;
    if (lvl != dj_live_lvl) { dj_live_n = 0u; dj_live_lvl = lvl; return 0u; }
    uint32_t w = 0u;
    for (uint32_t i = 0; i < dj_live_n; i++) {
        const uint32_t t = dj_live_tasks[i];
        if (t >= 0x10000u && t < 0x0C000000u &&
            rd32(g + t + 0x10u) == 0x647AE0u && rd32(g + t + 0x20u) == 0x647B30u && rd32(g + t + 0x40u) != 0u) {
            dj_live_tasks[w] = t;
            if (out && w < max_n) out[w] = t;
            w++;
        }
    }
    dj_live_n = w;
    return w < max_n ? w : max_n;
}
static void dj_join_only(void *state, void *memory, int why);
void sa2v_dj_flush_batch(void *state, void *memory) {
    if (!dj_b_n) return;
    if (sa2v_dj_ticket) dj_join_only(state, memory, DJ_J_SYNC);
    u8 *g = memory ? (u8 *)memory : dj_mem;
    void *s = state ? state : dj_state;
    const uint32_t n = dj_b_n;
    dj_b_n = 0;
    __atomic_store_n(&sa2v_dj_batch_pending, 0u, __ATOMIC_RELEASE);
    dj_bjob.g = g;
    dj_bjob.csr = DJ_RC_NEAREST(dj_csr());
    dj_bjob.fc = rd32(g + 0x174B03Cu);
    dj_bjob.z0 = ldf(g + 0x8AF004u);
    dj_bjob.ntasks = n;
    memcpy(dj_bjob.tasks, dj_b_tasks, n * sizeof(uint32_t));
    memcpy(dj_last_tasks, dj_b_tasks, n * sizeof(uint32_t));
    dj_last_n = n;
    dj_bjob.kids_done = 0u; dj_bjob.nstop = 0u; dj_bjob.us = 0u;
    dj_state = s; dj_mem = g;
    const uint32_t t = sa2v_vj_aux_post(dj_run_batch, &dj_bjob);
    if (t) {
        dj_bjob_active = 1;
        __atomic_store_n(&sa2v_dj_ticket, t, __ATOMIC_RELEASE);
        DS.posts++;
    } else {
        DS.inl[3]++;
        for (uint32_t ti = 0; ti < n; ti++) {
            for (uint32_t c = rd32(g + dj_bjob.tasks[ti] + 0x40u); c; c = rd32(g + c + 0x34u))
                gc_call1(s, 0x4E69B0u, c);
        }
    }
}
void sa2v_dj_join(void *state, void *memory, int why) {
    if (dj_b_n) sa2v_dj_flush_batch(state, memory);
    dj_join_only(state, memory, why);
}
static void dj_join_only(void *state, void *memory, int why) {
    if (&sa2v_bfly_precomp_join && (why == DJ_J_DEL || why == DJ_J_SYNC || why == DJ_J_TASK)) {
        sa2v_bfly_precomp_join();
        if (&sa2v_bfly_precomp_invalidate) sa2v_bfly_precomp_invalidate();
    }
    if (why == DJ_J_DEL || why == DJ_J_SYNC) { dj_last_n = 0; if (why == DJ_J_SYNC) dj_live_n = 0; }
    const uint32_t t = sa2v_dj_ticket;
    if (!t) return;
    if ((unsigned)why >= DJ_NJ) why = DJ_J_SYNC;
    if (sa2v_dl_job > 1) { const uint64_t now = sa2v_plat_mono_us(); DS.win_first_us += now - dj_t_first; DS.win_last_us += now - dj_t_last; }
    if (!sa2v_vj_aux_done(t)) DS.waits[why]++;
    DS.wait_us += sa2v_vj_aux_wait(t);
    DS.joins[why]++;
    __atomic_store_n(&sa2v_dj_ticket, 0u, __ATOMIC_RELEASE);
    u8 *g = memory ? (u8 *)memory : dj_mem; void *s = state ? state : dj_state;
    if (dj_bjob_active) {
        dj_bjob_active = 0;
        DS.kids += dj_bjob.kids_done;
        DS.kids_job += dj_bjob.kids_done;
        if (__builtin_expect(dj_bjob.nstop != 0u, 0)) {
            const uint32_t fc = rd32(g + 0x174B03Cu), top = rd32(g + 0x1A557FCu);
            u8 sv[0x60]; memcpy(sv, g + top, sizeof sv);
            wr32(g + 0x174B03Cu, dj_bjob.fc);
            for (uint32_t si = 0; si < dj_bjob.nstop; si++) {
                DS.resumed++;
                for (uint32_t c = dj_bjob.stop_c[si]; c; c = rd32(g + c + 0x34u)) {
                    DS.kids_resumed++;
                    gc_call1(s, 0x4E69B0u, c);
                }
            }
            wr32(g + 0x174B03Cu, fc); wr32(g + 0x1A557FCu, top); memcpy(g + top, sv, sizeof sv);
        }
    }
    if (sa2v_dl_job == 3) {
        int bi = 0, bo = 0;
        for (uint32_t i = 0; i < dw_n; i++) {
            const u8 *p = g + dw_a[i];
            if (memcmp(dw_in[i] + 4, p + 4, 4) || memcmp(dw_in[i] + 0x24, p + 0x24, 0x18)) bi = 1;   /* +4, +24h..+3Bh (rates, link, parent) */
            if (memcmp(dw_out[i], p, 0x40)) bo = 1;
        }
        for (uint32_t i = 0; i < dwt_n; i++) {
            const u8 *p = g + dwt_a[i];
            if (memcmp(dwt_in[i], p + 8, 4) || memcmp(dwt_in[i] + 4, p + 0x14, 0x10)) bi = 1;
        }
        DS.w_in += (uint32_t)bi; DS.w_out += (uint32_t)bo;
        if (bi | bo) DS.w_bad++; else DS.w_ok++;
        dw_n = dwt_n = 0;
    }
    for (; dj_lo != dj_hi; dj_lo++) {
        dj_job_t *J = &DJ[dj_lo % DJ_RING];
        DS.job_us += J->us; DS.kids_job += J->ndone;
        if (J->stopped) { DS.resumed++; DS.kids_resumed += J->n - J->ndone; dj_guest_kids(s, g, J, J->ndone, J->n); }
    }
}
void sa2v_dj_sync(void) { if (sa2v_dj_ticket || sa2v_dj_batch_pending || dj_last_n) sa2v_dj_join(dj_state, dj_mem, DJ_J_SYNC); }

static int dj_eligible(const u8 *s, const u8 *g) {
    uint16_t cw; memcpy(&cw, s + N_CW, 2);
    int why = -1;
    if ((cw & 0xF20u) != 0x20u) why = 0;                                  /* PC24, RC nearest, PM */
    else if (rd32(g + 0x1D19BA4u) == 0) why = 1;
    else if (g[0x938B7Eu] == 5 || rd32(g + 0x17517F8u) != 0 || memcmp(g + 0x922EEAu, "\x35\xc2\x68\x21\xa2\xda\x0f\xc9\xff\x3f", 10)) why = 2;
    else if (!sa2v_vj_worker_alive()) why = 3;
    else { const uint32_t top = rd32(g + 0x1A557FCu); if (!top || top + 0x30u > rd32(g + 0x2670588u) || top < rd32(g + 0x267053Cu)) why = 4; }
    if (why >= 0) { DS.inl[why]++; return 0; }
    return 1;
}
/* dj_kid (run.cfg dj_kid=0|1, host SA2V_DJ_KID; Vita m121: the last child through the guest cost 15.8 us a parent call on main against 5.8 us a child in the
 * kernel): the last child with the kernel on main, then the matrix scratch slot written as the guest's push / translate / rotate / pop leaves it: the 48 bytes
 * above the stack top = the child's final matrix (the kernel's m). A child the kernel does not cover goes through the guest as before. dl_job=2's path P uses
 * the same code, so the verify compares it (children, task, stack pointer, 60h bytes from the top) with the original. Host mutant SA2V_DJ_MUT=4: scratch not written. */
int sa2v_dj_kid;
static uint32_t dj_kid_nat, dj_kid_fb;
static void dj_main_kid(void *state, u8 *g, dj_job_t *J, uint32_t c, uint32_t k) {
    if (sa2v_dj_kid) {
        float m[12]; const uint32_t csr0 = dj_csr();
        const int chg = ((csr0 ^ J->csr) & 0x03C00000u) != 0;
        if (chg) dj_setcsr(J->csr);
        const int ok = dj_child_m(J, g, c, k, m);
        if (chg) dj_setcsr(csr0);
        if (ok) {
#if !defined(__arm__)
            if (dj_mut != 4)
#endif
            memcpy(g + rd32(g + 0x1A557FCu) + 0x30u, m, 48);
            dj_kid_nat++; return;
        }
        dj_kid_fb++;
    }
    gc_call1(state, 0x4E69B0u, c);
}
static void dj_prep(dj_job_t *J, u8 *g, uint32_t task) {
    J->g = g; J->csr = DJ_RC_NEAREST(dj_csr()); J->task = task; J->fc = rd32(g + 0x174B03Cu); J->z0 = ldf(g + 0x8AF004u);
    J->ndone = 0; J->stopped = 0; J->us = 0;
}

/* verify (dl_job=2), from one snapshot S0 (every child record [c, c+40h), the task [task, task+50h), the matrix stack pointer
 * and the 60h bytes from its top):
 *   K  the job on ALL children (posted, waited)                       -> the kernel's children
 *   O  the original 0x647AE0 (registers restored after it)            -> S1, the reference
 *   P  dl_job=1's main path with the join at once: the clip check, the job on children 0..n-2, the last child through
 *      the guest, then the resume of a stopped job                    -> S2
 * compared: K's written children vs S1 (kernel), S2 vs S1 byte for byte (path, including the matrix scratch slot). S1 is
 * kept (written back if P differs). */
static u8 dv0[DJ_MAXCH][0x40], dvk[DJ_MAXCH][0x40], dv1[DJ_MAXCH][0x40];
static u8 dvt0[0x50], dvt1[0x50], dvm0[0x60], dvm1[0x60];
static void dv_restore(u8 *g, const dj_job_t *J, uint32_t n, u8 (*rec)[0x40], const u8 *t, uint32_t mp, const u8 *mb) {
    for (uint32_t i = 0; i < n; i++) memcpy(g + J->ch[i], rec[i], 0x40);
    memcpy(g + J->task, t, 0x50); wr32(g + 0x1A557FCu, mp); memcpy(g + mp, mb, 0x60);
}
static void dj_verify(void *state, uint32_t pc, u8 *g, dj_job_t *J) {
    u8 *s = (u8 *)state;
    const uint32_t n = J->n, mp0 = rd32(g + 0x1A557FCu);
    for (uint32_t i = 0; i < n; i++) memcpy(dv0[i], g + J->ch[i], 0x40);
    memcpy(dvt0, g + J->task, 0x50); memcpy(dvm0, g + mp0, 0x60);
    /* K */
    uint32_t t = sa2v_vj_aux_post(dj_run, J);
    if (!t) { DS.inl[3]++; DJ_REAL(647ae0)(state, pc, g); return; }
    DS.wait_us += sa2v_vj_aux_wait(t);
    const uint32_t kdone = J->ndone; const int kstop = J->stopped;
    DS.v_kids += kdone; DS.v_stop += (uint32_t)kstop; DS.job_us += J->us; DS.posts++;
    for (uint32_t i = 0; i < n; i++) memcpy(dvk[i], g + J->ch[i], 0x40);
    dv_restore(g, J, n, dv0, dvt0, mp0, dvm0);
    /* O */
    static const int regs[8] = { GC_EAX, GC_ECX, GC_EDX, GC_EBX, GC_ESI, GC_EDI, GC_EBP, GC_ESP };
    uint32_t r0[8]; for (int i = 0; i < 8; i++) r0[i] = rd32(s + regs[i]);
    DJ_REAL(647ae0)(state, pc, g);
    const uint32_t mp1 = rd32(g + 0x1A557FCu);
    for (uint32_t i = 0; i < n; i++) memcpy(dv1[i], g + J->ch[i], 0x40);
    memcpy(dvt1, g + J->task, 0x50); memcpy(dvm1, g + mp1, 0x60);
    for (int i = 0; i < 8; i++) wr32(s + regs[i], r0[i]);
    int bk = 0;
    for (uint32_t i = 0; i < kdone; i++) if (memcmp(dvk[i], dv1[i], 0x40)) bk = 1;
    dv_restore(g, J, n, dv0, dvt0, mp0, dvm0);
    /* P */
    int bp = 0;
    {
        const uint32_t sd = rd32(g + J->task + 0x30u);
        const uint32_t rb = fbits(qf((double)ldf(g + (sd ? sd + 0xCu : 0x905BA0u))));
        gc_regs rg = { GC_SET_EDX, 0, 0, J->task, 0, 0, 0 };
        if (gc_call(state, 0x488C80u, &rg, 1, &rb)) bp = 2;   /* cannot be: the original's clip check said 0 */
        else if (n) {
            J->n = n - 1; J->ndone = 0; J->stopped = 0;
            t = sa2v_vj_aux_post(dj_run, J);
            if (t) DS.wait_us += sa2v_vj_aux_wait(t); else J->ndone = 0, J->stopped = 1;
#if !defined(__arm__)
            if (dj_mut != 3)
#endif
            dj_main_kid(state, g, J, J->ch[n - 1], n - 1);
            if (J->stopped) { DS.resumed++; DS.kids_resumed += J->n - J->ndone; dj_guest_kids(state, g, J, J->ndone, J->n); }
            J->n = n;
        }
    }
    if (rd32(g + 0x1A557FCu) != mp1 || memcmp(dvm1, g + mp1, 0x60) || memcmp(dvt1, g + J->task, 0x50)) bp |= 1;
    for (uint32_t i = 0; i < n; i++) if (memcmp(dv1[i], g + J->ch[i], 0x40)) bp |= 1;
    if (bp) dv_restore(g, J, n, dv1, dvt1, mp1, dvm1);   /* keep the original's result */
    DS.v_kbad += (uint32_t)bk; DS.v_pbad += (uint32_t)(bp != 0);
    if (bk | bp) DS.v_bad++; else DS.v_ok++;
    gc_return(state, g, 0);
}

void *DJ_WRAP(647ae0)(void *state, uint32_t pc, void *memory) {
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t task = rd32(g + rd32(s + N_ESP) + 4u);
    if (__builtin_expect(sa2v_dj_ticket != 0, 0)) {   /* J_TASK: a parent whose job is pending (the next tick's call) */
        if (dj_bjob_active) {
            for (uint32_t i = 0; i < dj_bjob.ntasks; i++) if (dj_bjob.tasks[i] == task) { sa2v_dj_join(state, memory, DJ_J_TASK); break; }
        } else {
            for (uint32_t i = dj_lo; i != dj_hi; i++) if (DJ[i % DJ_RING].task == task) { sa2v_dj_join(state, memory, DJ_J_TASK); break; }
        }
    }
    if (!sa2v_dl_job) return DJ_REAL(647ae0)(state, pc, memory);
    DS.calls++;
#if defined(SA2V_DJ_NE_HOST)
    { void sa2v_dljob_dump(void (*)(const char *)); extern int puts(const char *); if (!(DS.calls & 0xFFFu)) sa2v_dljob_dump((void (*)(const char *))puts); }   /* (the harness leaves with _exit) */
#endif
    if (!dj_eligible(s, g)) return DJ_REAL(647ae0)(state, pc, memory);
    if (__builtin_expect(sa2v_dl_job == 1, 1)) {
        /* Wave 33C: inline ClipObject + defer linked-list walk & update to ONE batched Core 1 job per tick! */
        const uint32_t sd = rd32(g + task + 0x30u);
        const float rng = qf((double)ldf(g + (sd ? sd + 0xCu : 0x905BA0u)));
        if (dj_clip_fast(g, task, rng)) { dj_live_del(task); DS.clipped++; return gc_return(state, memory, 1); }
        if (!rd32(g + task + 0x40u)) { dj_live_del(task); return gc_return(state, memory, 0); }
        dj_live_add(g, task);
        if (dj_b_n >= DJ_BMAX) sa2v_dj_flush_batch(state, memory);
        dj_b_tasks[dj_b_n++] = task;
        dj_state = state; dj_mem = g;
        __atomic_store_n(&sa2v_dj_batch_pending, 1u, __ATOMIC_RELEASE);
        return gc_return(state, memory, 0);
    }
    const uint64_t t0 = sa2v_dl_job > 1 ? sa2v_plat_mono_us() : 0;
    if (dj_hi - dj_lo >= DJ_RING) sa2v_dj_join(state, memory, DJ_J_SYNC);
    dj_job_t *J = &DJ[dj_hi % DJ_RING];
    uint32_t n = 0;
    for (uint32_t c = rd32(g + task + 0x40u); c; ) {
        if (n >= DJ_MAXCH) { DS.inl[5]++; return DJ_REAL(647ae0)(state, pc, memory); }
        const uint32_t nxt = rd32(g + c + 0x34u);
        if (nxt) __builtin_prefetch(g + nxt, 0, 0);
        J->ch[n++] = c;
        c = nxt;
    }
    if (n < 2 && sa2v_dl_job != 2) { DS.inl[6]++; return DJ_REAL(647ae0)(state, pc, memory); }
    /* 1. the clip check, as the original: EDX = task, the radius float (FLD / FSTP: a NaN quiet) */
    const uint32_t sd = rd32(g + task + 0x30u);
    const uint32_t rb = fbits(qf((double)ldf(g + (sd ? sd + 0xCu : 0x905BA0u))));
    gc_regs rg = { GC_SET_EDX, 0, 0, task, 0, 0, 0 };
    const uint32_t clip = gc_call(state, 0x488C80u, &rg, 1, &rb);
    if (clip) { DS.clipped++; return gc_return(state, memory, clip); }
    DS.kids += n;
    dj_prep(J, g, task);
    dj_state = state; dj_mem = g;
    if (sa2v_dl_job == 2) {   /* verify: the original redoes the clip check: undo nothing (it wrote nothing: clip == 0) */
        J->n = n;
        dj_verify(state, pc, g, J);
        return memory;   /* dj_verify popped the return address */
    }
    const int offload_all = (sa2v_dl_job == 1);
    J->n = offload_all ? n : (n - 1);
    if (sa2v_dl_job == 3) {
        for (uint32_t i = 0; i < J->n && dw_n < DJ_WMAX; i++) { dw_a[dw_n] = J->ch[i]; memcpy(dw_in[dw_n++], g + J->ch[i], 0x40); }
        const uint32_t tw = rd32(g + rd32(g + J->ch[0] + 0x38u) + 0x34u);
        if (dwt_n < DJ_RING) { dwt_a[dwt_n] = tw; memcpy(dwt_in[dwt_n], g + tw + 8u, 4); memcpy(dwt_in[dwt_n++] + 4, g + tw + 0x14u, 0x10); }
    }
    const uint32_t t = sa2v_vj_aux_post(dj_run, J);
    if (!t) { DS.inl[3]++; dw_n = dwt_n = 0; goto all_inline; }
    if (t0) {
        if (!sa2v_dj_ticket) dj_t_first = t0;
        dj_t_last = sa2v_plat_mono_us();
        DS.post_us += dj_t_last - t0;
    }
    dj_hi++;
    __atomic_store_n(&sa2v_dj_ticket, t, __ATOMIC_RELEASE);
    DS.posts++;
    if (sa2v_dl_job == 3) {   /* the outputs as the worker leaves them (a wait: test mode) */
        DS.wait_us += sa2v_vj_aux_wait(t);
        for (uint32_t i = dw_n - (J->n < dw_n ? J->n : dw_n); i < dw_n; i++) memcpy(dw_out[i], g + dw_a[i], 0x40);
    }
    if (!offload_all) {
        /* 3. the last child on main (verify/window mode only: leaves the dead matrix scratch slot identical) */
        const uint64_t t1 = t0 ? sa2v_plat_mono_us() : 0;
#if !defined(__arm__)
        if (dj_mut != 3)
#endif
        dj_main_kid(state, g, J, J->ch[n - 1], n - 1);
        DS.kids_main++;
        if (t1) DS.main_us += sa2v_plat_mono_us() - t1;
    }
    return gc_return(state, memory, 0);
all_inline:
    for (uint32_t i = 0; i < n; i++) gc_call1(state, 0x4E69B0u, J->ch[i]);
    return gc_return(state, memory, 0);
}
/* J_DEL: the swarm delete subs free the children */
void *DJ_WRAP(647a80)(void *s, uint32_t pc, void *g) { const uint32_t t = rd32((const u8 *)g + rd32((const u8 *)s + N_ESP) + 4u); dj_live_del(t); if (sa2v_dj_ticket || sa2v_dj_batch_pending || dj_last_n) sa2v_dj_join(s, g, DJ_J_DEL); return DJ_REAL(647a80)(s, pc, g); }
void *DJ_WRAP(4e6750)(void *s, uint32_t pc, void *g) { const uint32_t t = rd32((const u8 *)g + rd32((const u8 *)s + N_ESP) + 4u); dj_live_del(t); if (sa2v_dj_ticket || sa2v_dj_batch_pending || dj_last_n) sa2v_dj_join(s, g, DJ_J_DEL); return DJ_REAL(4e6750)(s, pc, g); }

void sa2v_dljob_dump(void (*out)(const char *)) {
    if (!sa2v_dl_job && !DS.calls) return;
    char b[800]; int k = 0;
    k += snprintf(b + k, sizeof b - k, "DLJOB mode %d calls %u posts %u clipped %u inline", sa2v_dl_job, DS.calls, DS.posts, DS.clipped);
    for (int i = 0; i < 8; i++) k += snprintf(b + k, sizeof b - k, " %s %u", dj_inn[i], DS.inl[i]);
    k += snprintf(b + k, sizeof b - k, " | joins");
    for (int i = 0; i < DJ_NJ; i++) k += snprintf(b + k, sizeof b - k, " %s %u/%u", dj_jn[i], DS.joins[i], DS.waits[i]);
    k += snprintf(b + k, sizeof b - k, " (joined/waited) wait %.3f ms post %.3f ms job %.3f ms main-kid %.3f ms window first-post %.3f last-post %.3f ms | kids %u job %u main %u resumed %u (%u jobs) | verify ok %u bad %u (kernel %u path %u; kids %u stopped %u) | window ok %u bad %u (in %u out %u)",
                  (double)DS.wait_us / 1000.0, (double)DS.post_us / 1000.0, (double)DS.job_us / 1000.0, (double)DS.main_us / 1000.0, (double)DS.win_first_us / 1000.0, (double)DS.win_last_us / 1000.0,
                  DS.kids, DS.kids_job, DS.kids_main, DS.kids_resumed, DS.resumed, DS.v_ok, DS.v_bad, DS.v_kbad, DS.v_pbad, DS.v_kids, DS.v_stop, DS.w_ok, DS.w_bad, DS.w_in, DS.w_out);
    out(b);
    if (sa2v_dj_kid || dj_kid_nat) { snprintf(b, sizeof b, "DJKID dj_kid %d: last child by the kernel on main %u, through the guest (not covered) %u", sa2v_dj_kid, dj_kid_nat, dj_kid_fb); out(b); }
}
#if !defined(__arm__)
__attribute__((constructor)) static void dj_env(void) {
    { const char *e2 = getenv("SA2V_DJ_KID"); if (e2) sa2v_dj_kid = atoi(e2); }
    const char *e = getenv("SA2V_DL_JOB"); if (e) sa2v_dl_job = atoi(e);
    e = getenv("SA2V_DJ_MUT"); if (e) dj_mut = atoi(e);
    e = getenv("SA2V_DJ_STOPAT"); if (e) dj_stopat = atoi(e);
}
#endif
