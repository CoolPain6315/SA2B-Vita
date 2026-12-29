/* sa2v_chaowalk.c: unified native Chao pose walker (run.cfg chao_walker=0|1|2|3, v2 = 5|6|8 in sa2v_chaowalk2.inc; chao-fps branch, 2026-11-05).
 *
 * Replaces 0x56FC20 (the per-Chao pose root, called once per Chao per tick by 0x56CCF0) and, below it, the whole recursion 0x56F5C0 and its call chain
 * 0x56E9C0 / 0x56EF80 (0x56EA30 position keys, 0x56ED40 rotation keys, 0x54A900 / 0x54A770 angle lerp, njSin 0x42AAB0 / njCos 0x42AC30, njTranslate 0x427470,
 * njRotateZ / Y / X 0x427680 / 0x4275B0 / 0x4274E0, scale 0x426E40) / 0x56F180 (the ten joint cases, 0x429710 push, 0x429000 pop, 0x4273B0) by ONE C
 * function walking the node tree: no guest stack, no register file, no x87 emulation, the node matrix lives in a local float[12] and is written once
 * (to its slot of the guest matrix stack) per node.
 *
 * Exactness (what makes it identical to the original path):
 *  - PC24 + round-to-nearest only (the x87 control word is checked at entry; anything else runs the original). In that mode a float +, -, *, / of two floats
 *    gives the x87 result whenever the result is a normal float or an exact zero; every op here is the original's op in the original's order and association.
 *    Mixed double-constant ops (angle -> degrees, x 182.04, njSin's table interpolation) are done in double and rounded as the translated code does.
 *  - The checks are batched per node: the cumulative FP exception flags (VFP FPSCR / SSE MXCSR: invalid, divide-by-zero, overflow, underflow, plus input
 *    denormal on ARM) are cleared at walker entry and read once after each node's float work; the node's output words are summed and must give a finite
 *    sum (no NaN / Inf in any output). Either failing => NOTHING of this node was written yet (all writes are staged and committed after the checks) and
 *    the node runs through the original exact native 0x56F5C0 (child and sibling links patched out for the call), then the walker continues with its children.
 *  - Nodes whose vertex block would run (run.cfg stage: see ST_VERTEX) use the exact path too until the native vertex block exists.
 *  - Not reproduced (dead after the return, the same rule as the other natives): the guest stack words below ESP, FOP/FIP, the x87 tag word / status
 *    condition bits, EAX / ECX / EDX (0x56CCF0's three call sites ignore them).
 * Modes: 0 = off (the wrapper in sa2v_chaodcache.c calls the original), 1 = on, 2 = verify (walker first, memory restored, original runs, every window
 * compared, the ORIGINAL result is kept: logged as WALK lines with counts, the first mismatches and every 16k calls), 3 = time the original only (host/Vita A/B).
 * Link: called from the sub_56fc20 wrapper in sa2v_chaodcache.c. */
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include "sa2v_guestcall.h"
#include "sa2v_chaodc.h"

#if defined(__arm__)
#  include "offsets_vita.h"
#  define CW_CWOFF VITA_FPU_CW
#  define HOST_OR_VITA_SW VITA_FPU_SW
#else
#  include "offsets_host.h"
#  define CW_CWOFF HOST_FPU_CW
#  define HOST_OR_VITA_SW HOST_FPU_SW
#endif
#pragma STDC FP_CONTRACT OFF
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC optimize("no-tree-vectorize,fp-contract=off")   /* NEON float ops do not update the cumulative FPSCR flags the per-node check relies on */
#endif
#if defined(__clang__)
#pragma clang fp contract(off)
#endif
#if defined(__GNUC__)
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-variable"
#endif

#if defined(__arm__)
extern void (*sa2v_d3d9_diag_log)(const char *) __attribute__((weak));
#define WLOG(...) do { char nl_[1000]; snprintf(nl_, sizeof nl_, __VA_ARGS__); if (sa2v_d3d9_diag_log) sa2v_d3d9_diag_log(nl_); } while (0)
extern uint64_t sa2v_plat_mono_us(void);
static inline uint64_t w_now(void) { return sa2v_plat_mono_us() * 1000u; }
#else
#define WLOG(...) do { fprintf(stderr, __VA_ARGS__); fputc(10, stderr); } while (0)
#include <time.h>
static inline uint64_t w_now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000000000u + (uint64_t)t.tv_nsec; }
#endif

#ifndef CHAOWALK_EXACT_56F5C0
#define CHAOWALK_EXACT_56F5C0 sub_56f5c0
#endif
void *CHAOWALK_EXACT_56F5C0(void *, uint32_t, void *);

typedef uint8_t u8;
int sa2v_chao_walker;   /* run.cfg chao_walker: 0 off, 1 on, 2 verify, 3 time the original only; v2: 5 on, 6 verify, 8 on + phase timers; host fuzz: 4 (v1), 7 (v2) */

/* ---- FP exception flags (cumulative), per node ---- */
#if defined(__arm__)
#define FPC_BAD(x) ((x) & 0x8Fu)   /* IOC DZC OFC UFC + IDC (an input denormal when flush-to-zero is on) */
static inline void fpc_clear(void) { uint32_t v; __asm__ volatile("vmrs %0, fpscr\n\tbic %0, %0, #0x9f\n\tvmsr fpscr, %0" : "=&r"(v) : : "memory"); }
static inline uint32_t fpc_read(float dep) { uint32_t v; __asm__ volatile("vmrs %0, fpscr" : "=r"(v) : "t"(dep) : "memory"); return v; }
static inline uint32_t fpc_mode(void) { uint32_t v; __asm__ volatile("vmrs %0, fpscr" : "=r"(v) : : "memory"); return v & 0x00C00000u; }   /* RC bits: 0 = nearest */
#else
#define FPC_BAD(x) ((x) & 0x1Du)   /* IE ZE OE UE */
static inline void fpc_clear(void) { uint32_t m; __asm__ volatile("stmxcsr %0" : "=m"(m) : : "memory"); m &= ~0x3Fu; __asm__ volatile("ldmxcsr %0" : : "m"(m) : "memory"); }
static inline uint32_t fpc_read(float dep) { uint32_t m; __asm__ volatile("stmxcsr %0" : "=m"(m) : "x"(dep) : "memory"); return m; }
static inline uint32_t fpc_mode(void) { uint32_t m; __asm__ volatile("stmxcsr %0" : "=m"(m) : : "memory"); return (m & 0x6000u) | (m & 0x8040u); }   /* RC, FTZ, DAZ */
#endif

/* ---- guest memory ---- */
static inline uint32_t R32(const u8 *g, uint32_t a) { return gc_rd32(g + a); }
static inline uint32_t R16(const u8 *g, uint32_t a) { return gc_rd16(g + a); }
typedef float __attribute__((may_alias, aligned(4))) f32al;
static inline float RF(const u8 *g, uint32_t a) { return *(const f32al *)(g + a); }   /* guest floats are 4-byte aligned (vldr) */
static inline void W32(u8 *g, uint32_t a, uint32_t v) { gc_wr32(g + a, v); }
static inline void WF(u8 *g, uint32_t a, float f) { *(f32al *)(g + a) = f; }
static inline uint32_t fbits(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }
/* an x87 FLD / FSTP copy of a float: a signalling NaN comes out quiet, everything else is a bit copy */
static inline uint32_t cpf(uint32_t u) { return ((u & 0x7F800000u) == 0x7F800000u && (u & 0x007FFFFFu)) ? (u | 0x00400000u) : u; }

#define G_A8  0x01A276A8u
#define G_AC  0x01A276ACu
#define G_B0  0x01A276B0u
#define G_B4  0x01A276B4u
#define G_B8  0x01A276B8u
#define G_BC  0x01A276BCu
#define G_C0  0x01A276C0u
#define G_C4  0x01A276C4u
#define G_MSP 0x01A557FCu
#define G_ORD 0x01AED2D4u
#define G_LO  0x0267053Cu
#define G_HI  0x02670588u
#define G_SSE 0x01D19BA4u

/* host-only test aids: coverage counters (-DWALK_COV) and deliberate mutants (-DWALK_MUT=n, n >= 1; every mutant must make verify / fuzz report BAD) */
#ifndef WALK_MUT
#define WALK_MUT 0
#endif
#define MUT(n) (WALK_MUT == (n))
#ifdef WALK_COV
static uint64_t cov_n[64];
#define COV(i) (cov_n[i]++)
#else
#define COV(i) ((void)0)
#endif


/* ---- constants (read-only .rdata; checked once against the exact values the code needs) ---- */
static struct { int ok, tried; float k180, km180, k360, k001, k04, k01, k045, k00; double k182, k360d; } K;
static int k_init(const u8 *g) {
    if (K.tried) return K.ok;
    K.tried = 1;
    double d;
#define RD_D(a) (memcpy(&d, g + (a), 8), d)
#define RD_F(a) RF(g, (a))
    K.k180 = RD_F(0x8AF6A0u); K.km180 = RD_F(0x905530u); K.k00 = RD_F(0x8AF004u);
    K.k360 = (float)RD_D(0x905538u); K.k001 = (float)RD_D(0x9054B0u); K.k04 = (float)RD_D(0x904EB0u); K.k01 = (float)RD_D(0x905030u); K.k045 = (float)RD_D(0x9059A8u);
    K.k182 = RD_D(0x905528u); K.k360d = RD_D(0x905540u);
    K.ok = K.k180 == 180.0f && K.km180 == -180.0f && K.k00 == 0.0f && !(fbits(K.k00) >> 31) && (double)K.k360 == RD_D(0x905538u) && K.k360 == 360.0f &&
           (double)K.k001 == RD_D(0x9054B0u) && (double)K.k04 == RD_D(0x904EB0u) && (double)K.k01 == RD_D(0x905030u) && (double)K.k045 == RD_D(0x9059A8u) &&
           K.k360d == 0.0054931640625 && K.k182 == 182.04444885253906 && RD_D(0x9057A8u) == 0.0625;
    return K.ok;
}

/* PC24 rounding of a double result as the translated code does it (same as sa2v_native_chao.c) */
static __attribute__((noinline, cold)) double r24_wide(double v) {
    {   /* 2026-11-19: a normal double outside float's normal range (the Chao springs decay into it: walk2 retries grew 20x over a garden
         * session) rounds its 53-bit mantissa to 24 bits in place, round-to-nearest-even, the carry may step the exponent: the same result as
         * the scaled float conversion below (host check: 200,000,000 random doubles over every exponent, 0 differences), without the loops */
        uint64_t b; memcpy(&b, &v, 8);
        if (((uint32_t)(b >> 52) & 2047u) - 1u < 2044u) { b += UINT64_C(0x0FFFFFFF) + ((b >> 29) & 1u); b &= ~UINT64_C(0x1FFFFFFF); memcpy(&v, &b, 8); return v; }
    }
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

/* ---- njSin / njCos (0x42AAB0 / 0x42AC30): BAMS int angle -> float, 4096-entry quarter tables in the exe, linear interpolation of the low 4 bits ---- */
static inline float tab(const u8 *g, uint32_t a) { return RF(g, a); }
static inline float njsincos(const u8 *g, int32_t ang, int cosine) {
    const uint32_t k = ((uint32_t)(ang >> 4)) & 0xFFFu, fr = (uint32_t)ang & 0xFu, q = k & 0xC00u;
    float a, b = 0.0f;
    if (!cosine) {
        switch (q) {
        case 0x000: a = tab(g, 0x8ACF88u + 4 * k); if (fr) b = tab(g, 0x8ACF88u + 4 * k + 4); break;
        case 0x400: a = tab(g, 0x8AEF88u - 4 * k); if (fr) b = tab(g, 0x8AEF88u - 4 * k - 4); break;
        case 0x800: a = -tab(g, 0x8AAF88u + 4 * k); if (fr) b = -tab(g, 0x8AAF88u + 4 * k + 4); break;
        default:    a = -tab(g, 0x8B0F88u - 4 * k); if (fr) b = -tab(g, 0x8B0F88u - 4 * k - 4); break;
        }
    } else {
        switch (q) {
        case 0x000: a = tab(g, 0x8ADF88u - 4 * k); if (fr) b = tab(g, 0x8ADF88u - 4 * k - 4); break;
        case 0x400: a = -tab(g, 0x8ABF88u + 4 * k); if (fr) b = -tab(g, 0x8ABF88u + 4 * k + 4); break;
        case 0x800: a = -tab(g, 0x8AFF88u - 4 * k); if (fr) b = -tab(g, 0x8AFF88u - 4 * k - 4); break;
        default:    a = tab(g, 0x8A9F88u + 4 * k); if (fr) b = tab(g, 0x8A9F88u + 4 * k + 4); break;
        }
    }
    if (!fr) return a;
    COV(13);
    const float d = b - a, f = (float)fr * 0.0625f;
    return MUT(13) ? d * f + b : d * f + a;
}

/* combined sin+cos in one quadrant decode & one lerp branch (exact same loads & float arithmetic as two njsincos calls) */
static inline void njsincos2(const u8 *g, int32_t ang, float *so, float *co) {
    const uint32_t k = ((uint32_t)(ang >> 4)) & 0xFFFu, fr = (uint32_t)ang & 0xFu, q = k & 0xC00u;
    float sa, sb = 0.0f, ca, cb = 0.0f;
    switch (q) {
    case 0x000:
        sa = tab(g, 0x8ACF88u + 4 * k); ca = tab(g, 0x8ADF88u - 4 * k);
        if (fr) { sb = tab(g, 0x8ACF88u + 4 * k + 4); cb = tab(g, 0x8ADF88u - 4 * k - 4); }
        break;
    case 0x400:
        sa = tab(g, 0x8AEF88u - 4 * k); ca = -tab(g, 0x8ABF88u + 4 * k);
        if (fr) { sb = tab(g, 0x8AEF88u - 4 * k - 4); cb = -tab(g, 0x8ABF88u + 4 * k + 4); }
        break;
    case 0x800:
        sa = -tab(g, 0x8AAF88u + 4 * k); ca = -tab(g, 0x8AFF88u - 4 * k);
        if (fr) { sb = -tab(g, 0x8AAF88u + 4 * k + 4); cb = -tab(g, 0x8AFF88u - 4 * k - 4); }
        break;
    default:
        sa = -tab(g, 0x8B0F88u - 4 * k); ca = tab(g, 0x8A9F88u + 4 * k);
        if (fr) { sb = -tab(g, 0x8B0F88u - 4 * k - 4); cb = tab(g, 0x8A9F88u + 4 * k + 4); }
        break;
    }
    if (!fr) { *so = sa; *co = ca; return; }
    COV(13);
    const float f = (float)fr * 0.0625f;
    const float ds = sb - sa, dc = cb - ca;
    *so = MUT(13) ? ds * f + sb : ds * f + sa;
    *co = MUT(13) ? dc * f + cb : dc * f + ca;
}

/* ---- matrix primitives on a local 3x4 (row-major, translation in column 3), operand order and association as the guest functions ---- */
static inline void m_translate(float *m, float x, float y, float z) {   /* 0x427470 */
    m[3]  = MUT(1) ? ((m[0] * y + m[1] * x) + m[2] * z) + m[3] : ((m[0] * x + m[1] * y) + m[2] * z) + m[3];
    m[7]  = ((m[4] * x + m[5] * y) + m[6] * z) + m[7];
    m[11] = ((m[8] * x + m[9] * y) + m[10] * z) + m[11];
}
static inline void m_rotz(const u8 *g, float *m, int32_t ang) {   /* 0x427680 */
    float s, c; njsincos2(g, ang, &s, &c);
    const float ns = -s;
    const float a0 = m[0], b0 = m[1], a4 = m[4], b4 = m[5], a8 = m[8], b8 = m[9];
    m[0] = b0 * s + a0 * c; m[1] = MUT(2) ? b0 * c + a0 * s : b0 * c + a0 * ns;
    m[4] = b4 * s + a4 * c; m[5] = MUT(2) ? b4 * c + a4 * s : b4 * c + a4 * ns;
    m[8] = b8 * s + a8 * c; m[9] = MUT(2) ? b8 * c + a8 * s : b8 * c + a8 * ns;
}
static inline void m_roty(const u8 *g, float *m, int32_t ang) {   /* 0x4275B0 */
    float s, c; njsincos2(g, ang, &s, &c);
    const float ns = -s;
    const float a0 = m[0], b0 = m[2], a4 = m[4], b4 = m[6], a8 = m[8], b8 = m[10];
    m[0] = a0 * c + ns * b0; m[2]  = b0 * c + a0 * s;
    m[4] = a4 * c + ns * b4; m[6]  = b4 * c + a4 * s;
    m[8] = a8 * c + ns * b8; m[10] = b8 * c + a8 * s;
}
static inline void m_rotx(const u8 *g, float *m, int32_t ang) {   /* 0x4274E0 */
    float s, c; njsincos2(g, ang, &s, &c);
    const float ns = -s;
    const float a0 = m[1], b0 = m[2], a4 = m[5], b4 = m[6], a8 = m[9], b8 = m[10];
    m[1] = b0 * s + a0 * c; m[2]  = b0 * c + a0 * ns;
    m[5] = b4 * s + a4 * c; m[6]  = b4 * c + a4 * ns;
    m[9] = b8 * s + a8 * c; m[10] = b8 * c + a8 * ns;
}
/* cur = cur * diag(sx, sy, sz) as 0x426E40 does it with the full 3x4 product (zeros of the scale matrix included: the sign of a zero sum matters) */
static inline void m_scale(float *m, float sx, float sy, float sz) {
    for (int r = 0; r < 12; r += 4) {
        const float a0 = m[r], a1 = m[r + 1], a2 = m[r + 2], a3 = m[r + 3], z = 0.0f;
        m[r]     = (a1 * z + a0 * sx) + a2 * z;
        m[r + 1] = (a1 * sy + a0 * z) + a2 * z;
        m[r + 2] = (a1 * z + a0 * z) + a2 * (MUT(8) ? sy : sz);
        m[r + 3] = ((a1 * z + a0 * z) + a2 * z) + a3;
    }
}
/* 0x4273B0: o = rotation part of m * v */
static inline void m_mulv(const float *m, const float *v, float *o) {
    const float o1 = (m[4] * v[0] + m[5] * v[1]) + m[6] * v[2];
    const float o2 = (m[8] * v[0] + m[9] * v[1]) + m[10] * v[2];
    const float o0 = (m[1] * v[1] + m[0] * v[0]) + m[2] * v[2];
    o[0] = o0; o[1] = o1; o[2] = o2;
}

/* ---- keyframes ---- */
/* neon26: O(1) keyframe-index hint cache for kf_pos (16B stride) and kf_rot2 (8B stride), 100% bit-exact */
typedef struct { uint32_t base, off; } cw_kfh_t;
static cw_kfh_t cw_kfh_pos[1024], cw_kfh_rot[1024];
/* 0x56EA30 position track (16-byte keys: frame u32, x, y, z). t = the track time, cnt = key count; out = interpolated xyz. 0 = decline. */
static inline int kf_pos(const u8 *g, uint32_t base, float t, uint32_t cnt, float *out) {
    if (!(t > -2147483648.0f && t < 2147483648.0f)) return 0;
    const uint32_t e = (uint32_t)(int32_t)t;
    uint32_t a = base, c = base + 0x10u, guard = 0;
    uint32_t f0 = R32(g, a), fc = 0;
    int have_fc = 0;
    if (e > f0) {
        cw_kfh_t *hp = &cw_kfh_pos[((base >> 4) ^ (base >> 14)) & 1023u];
        if (!MUT(3) && hp->base == base && hp->off >= 0x10u && hp->off < 0x10000u) {
            const uint32_t ha = base + hp->off, hf = R32(g, ha);
            if (hf <= e && R32(g, ha - 0x10u) < e) {
                a = ha; c = ha + 0x10u; f0 = hf;
                if (!(e > f0)) goto kf_pos_done;
            }
        }
        for (;;) {
            fc = R32(g, c);
            if (MUT(3) ? e <= fc : e < fc) { have_fc = 1; break; }
            a = c; c += 0x10u; f0 = fc; COV(4);
            if (!(e > f0)) break;
            if (++guard > 4096u) return 0;
        }
        hp->base = base; hp->off = a - base;
    }
kf_pos_done:
    if (f0 > 0x1000000u) return 0;
    const float ff = (float)(int32_t)f0;
    float w; uint32_t nx;
    if (f0 == cnt - 1u) { w = t - ff; nx = base; COV(3); }
    else {
        const uint32_t dd = (have_fc ? fc : R32(g, c)) - f0;
        if (dd == 0 || dd > 0x1000000u) return 0;
        w = (t - ff) / (float)(int32_t)dd; nx = c;
    }
    for (int k = 0; k < 3; k++) {
        const float xi = RF(g, a + 4u + 4u * (uint32_t)k), nv = RF(g, nx + 4u + 4u * (uint32_t)k);
        out[k] = xi + (nv - xi) * w;
    }
    return 1;
}
static inline int32_t ftol_(double v) { return (v > -2147483649.0 && v < 2147483648.0) ? (int32_t)v : (int32_t)0x80000000u; }   /* _ftol2 with SSE2: cvttsd2si */
/* 0x54A900 / 0x54A770: lerp two angle triples (degrees as float) with the +-180 unwrap, scale by 182.044, truncate */
static inline int rot_lerp(const float *c, const float *n, float w, int32_t *out) {
    for (int k = 0; k < 3; k++) {
        float d = n[k] - c[k];
        unsigned guard = 0;
        while (d > 180.0f) { d = d - 360.0f; COV(8); if (++guard > 64u) return 0; }
        while (d < -180.0f) { d = d + 360.0f; COV(9); if (++guard > 64u) return 0; }
        const float t = c[k] + d * w;
        if (!MUT(9)) {
            /* K.k182 == 182.0444488525390625f is exact in float: float product of two floats == r24(double product), 0 double-rounding */
            const float pv = t * 182.0444488525390625f;
            out[k] = (pv > -2147483649.0f && pv < 2147483648.0f) ? (int32_t)pv : (int32_t)0x80000000u;
        } else { const double pv = r24((double)t * K.k182); out[k] = ftol_(pv + (pv < 0 ? -0.5 : 0.5)); }
    }
    return 1;
}
static inline float deg_u(uint32_t u) { return (float)((double)u * (MUT(14) ? K.k360d * 1.0000001 : K.k360d)); }
static inline float deg_i(int32_t i) { return (float)((double)i * K.k360d); }
/* 0x56ED40 rotation track (8-byte keys: frame u16, x u16, y u16, z u16) -> BAMS ints out[3] */
static inline int kf_rot(const u8 *g, uint32_t base, float t, uint32_t cnt, int32_t *out) {
    if (!(t > -2147483648.0f && t < 2147483648.0f)) return 0;
    const uint32_t e = (uint32_t)(int32_t)t;
    uint32_t a = base, c = base + 8u, guard = 0;
    if (e > R16(g, a)) {
        for (;;) {
            if (e < R16(g, c)) break;
            a += 8u; c += 8u;
            if (!(e > R16(g, a))) break;
            if (++guard > 4096u) return 0;
        }
    }
    const uint32_t f = R16(g, a);
    const float v = t - (float)(int32_t)f;
    float w; uint32_t nx;
    if (f == cnt - 1u) { w = v; nx = base; COV(7); }
    else {
        const int32_t dd = (int32_t)(R16(g, c) - f);
        if (dd == 0) return 0;
        w = v / (float)dd; nx = c;
    }
    float cd[3], nd[3];
    for (int k = 0; k < 3; k++) { cd[k] = deg_u(R16(g, a + 2u + 2u * (uint32_t)k)); nd[k] = deg_u(R16(g, nx + 2u + 2u * (uint32_t)k)); }
    return rot_lerp(cd, nd, w, out);
}

/* ---- statistics ---- */
static struct {
    uint64_t calls, walked, declined_entry, nodes_fast, nodes_exact_vertex, nodes_exact_flag, nodes_exact_decline, nodes_exact_stack;
    uint64_t v_ok, v_bad, v_stack_diff, t_walk_ns, t_exact_ns, t_verify_ns;
    uint64_t exact_calls, tp_fast_ns, tp_exact_ns, nodes_vertex, nodes_vertex_try;
    uint64_t vd[10];   /* vertex_stage decline reasons */
    uint32_t max_n;
    uint64_t tp_inv_ns, tp_vtx_ns, tp_inv_n;
} S;
static uint64_t tp_t0;
#ifdef WALK_PROF
#define TP_BEGIN() (tp_t0 = w_now())
#define TP_END(x) (S.x += w_now() - tp_t0)
#else
#define TP_BEGIN() ((void)0)
#define TP_END(x) ((void)0)
#endif
static int s_disabled;

typedef struct { u8 *g; void *state; uint32_t esp0, task, D, hi, ord, curA, curB; int rec; } WK;
/* display memo record of one node (filled by node_fast when chao_dcache wants it, handed to sa2v_chaodc_record after the node committed) */
typedef struct { dc_op op[DC_NOPS]; unsigned n, nk; uint32_t key[DC_MAXK], cur_before, b4_before; } RecOps;
enum { ST_OK = 0, ST_VERTEX, ST_DECLINE, ST_FLAG };

/* stage buffer: addresses and words written by one node, committed only after the node passed its checks */
typedef struct { uint32_t a, v, f; } wrec;   /* f = 1: the word is a float output (summed for the finite check) */
#define WL_MAX 48

/* ---- one node, fast path: computes everything, writes nothing to guest memory; the caller commits ---- */
static int node_fast(WK *w, uint32_t node, const float *P, float *M, uint32_t *nwl, wrec *wl, float *M2, int *useM2, float *accp, int *vtxp, RecOps *ro) {
    const u8 *g = w->g;
    const uint32_t D = w->D;
    const uint32_t t98 = R32(g, node + 0x98), t94 = R32(g, node + 0x94);
    int vtx = 0;
    *vtxp = 0;
    if (!t98 && !t94) {   /* the vertex part of 0x56F5C0: V1 (node[+90h] != 0: spring of the node origin) is not native yet (exact path); V2 (node[+8Ch] == 0) is vertex_stage() */
        const uint32_t fl = R32(g, D + 0xA0u);
        if ((fl & 0x20u) && R32(g, node + 4) && (fl & 0x1000u)) {
            if (R32(g, node + 0x90)) return ST_VERTEX;
            if (!R32(g, node + 0x8C)) vtx = 1;
        }
    }
    *vtxp = vtx;
    memcpy(M, P, 48);
    *useM2 = 0;
    if (w->rec) {   /* the memo key exactly as sa2v_chaodcache.c build_key() makes it (the motion globals live in w->curA / w->curB, the rest is still in memory) */
        unsigned n = 0; uint32_t *k = ro->key;
        k[n++] = w->curA; k[n++] = R32(g, G_AC); k[n++] = R32(g, G_B0); k[n++] = w->curB;
        if (w->curB) { k[n++] = R32(g, G_B8); k[n++] = R32(g, G_BC); k[n++] = R32(g, G_C0); }
        k[n++] = (uint32_t)gc_rd16((const u8 *)w->state + CW_CWOFF) & 0x300u; k[n++] = g[node];
        for (uint32_t o = 8; o <= 0x10; o += 4) k[n++] = R32(g, node + o);
        for (uint32_t o = 0x14; o <= 0x28; o += 4) k[n++] = R32(g, node + o);
        for (uint32_t o = 0x38; o <= 0x40; o += 4) k[n++] = R32(g, node + o);
        ro->nk = n; ro->n = 0; ro->cur_before = w->curA; ro->b4_before = w->curB;
    }
    /* ---- 0x56EF80: position ---- */
    const uint32_t curA = w->curA, curB = w->curB;
    float posA[3], posB[3], pos[3];
    {
        const uint32_t kp = R32(g, curA);
        const float bx = RF(g, node + 0x38), by = RF(g, node + 0x3C), bz = RF(g, node + 0x40);
        if (!kp) { posA[0] = RF(g, node + 8); posA[1] = RF(g, node + 0xC); posA[2] = RF(g, node + 0x10); }
        else {
            float o[3];
            if (!kf_pos(g, kp, RF(g, G_AC), R32(g, G_B0), o)) return ST_DECLINE;
            posA[0] = bx + o[0]; posA[1] = by + o[1]; posA[2] = bz + o[2];
        }
        if (curB) {
            const uint32_t kq = R32(g, curB);
            if (!kq) { posB[0] = RF(g, node + 8); posB[1] = RF(g, node + 0xC); posB[2] = RF(g, node + 0x10); }
            else {
                float o[3];
                if (!kf_pos(g, kq, RF(g, G_B8), R32(g, G_BC), o)) return ST_DECLINE;
                posB[0] = bx + o[0]; posB[1] = by + o[1]; posB[2] = bz + o[2];
            }
            const float wb = RF(g, G_C0), a = 1.0f - wb;
            for (int k = 0; k < 3; k++) pos[k] = MUT(12) ? wb * posA[k] + posB[k] * a : wb * posB[k] + posA[k] * a;
            COV(0);
        } else { pos[0] = posA[0]; pos[1] = posA[1]; pos[2] = posA[2]; }
    }
    m_translate(M, pos[0], pos[1], pos[2]);
    if (w->rec) { dc_op *o = &ro->op[ro->n++]; memset(o, 0, sizeof *o); o->id = 1; o->a[0] = fbits(pos[0]); o->a[1] = fbits(pos[1]); o->a[2] = fbits(pos[2]); }
    /* ---- 0x56ED40: rotation ---- */
    {
        int32_t ra[3], rb[3], rr[3];
        const uint32_t kp = R32(g, curA + 4);
        if (!kp) { ra[0] = (int32_t)R32(g, node + 0x14); ra[1] = (int32_t)R32(g, node + 0x18); ra[2] = (int32_t)R32(g, node + 0x1C); }
        else if (!kf_rot(g, kp, RF(g, G_AC), R32(g, G_B0), ra)) return ST_DECLINE;
        if (curB) {
            const uint32_t kq = R32(g, curB + 4);
            if (!kq) { rb[0] = (int32_t)R32(g, node + 0x14); rb[1] = (int32_t)R32(g, node + 0x18); rb[2] = (int32_t)R32(g, node + 0x1C); }
            else if (!kf_rot(g, kq, RF(g, G_B8), R32(g, G_BC), rb)) return ST_DECLINE;
            float cd[3] = { deg_i(ra[0]), deg_i(ra[1]), deg_i(ra[2]) }, nd[3] = { deg_i(rb[0]), deg_i(rb[1]), deg_i(rb[2]) };
            if (!rot_lerp(cd, nd, RF(g, G_C0), rr)) return ST_DECLINE;
        } else { rr[0] = ra[0]; rr[1] = ra[1]; rr[2] = ra[2]; }
        if (rr[2]) { m_rotz(g, M, rr[2]); COV(10); if (w->rec) { dc_op *o = &ro->op[ro->n++]; memset(o, 0, sizeof *o); o->id = 4; o->a[0] = (uint32_t)rr[2]; } }
        if (rr[1]) { m_roty(g, M, rr[1]); COV(11); if (w->rec) { dc_op *o = &ro->op[ro->n++]; memset(o, 0, sizeof *o); o->id = 3; o->a[0] = (uint32_t)rr[1]; } }
        if (rr[0]) { m_rotx(g, M, rr[0]); COV(12); if (w->rec) { dc_op *o = &ro->op[ro->n++]; memset(o, 0, sizeof *o); o->id = 2; o->a[0] = (uint32_t)rr[0]; } }
    }
    /* ---- scale ---- */
    if (!(g[node] & 4u)) COV(18);
    if (!(g[node] & 4u)) {
        const float sx = RF(g, node + 0x20), sy = RF(g, node + 0x24), sz = RF(g, node + 0x28);
        m_scale(M, sx, sy, sz);
        if (w->rec) { dc_op *o = &ro->op[ro->n++]; memset(o, 0, sizeof *o); o->id = 5; o->blk[0] = cpf(fbits(sx)); o->blk[5] = cpf(fbits(sy)); o->blk[10] = cpf(fbits(sz)); }   /* zeros elsewhere: the scale block the guest builds */
    }
    w->curA = curA + 0x10u; if (curB) w->curB = curB + 0x10u;   /* committed only on success (the caller restores them on failure) */
    /* ---- 0x56F180: the joint cases (node ordinal = the counter, case by the exe's byte table) ---- */
    uint32_t nw = 0;
#define WRF_(ad_, fv_) do { wl[nw].a = (ad_); wl[nw].v = fbits(fv_); wl[nw].f = 1; nw++; } while (0)
#define WRW_(ad_, uv_) do { wl[nw].a = (ad_); wl[nw].v = (uv_); wl[nw].f = 0; nw++; } while (0)
    {
        static const uint8_t cs[33] = { 0, 10, 10, 1, 10, 2, 10, 10, 10, 10, 3, 10, 4, 10, 5, 10, 6, 10, 10, 7, 10, 10, 10, 10, 10, 10, 10, 8, 10, 10, 10, 10, 9 };
        const uint32_t ix = w->ord - 1u;
        const unsigned cse = ix <= 0x20u ? cs[ix] : 10u;
        COV(19 + (int)cse);
        float m2[12], v3[3], o3[3];
        switch (cse) {
        case 0: WRF_(D + 0x5C0, M[3]); WRF_(D + 0x5C4, M[7]); WRF_(D + 0x5C8, M[11]);
                if (R32(g, D + 0x674) & 8u) { COV(38); WRF_(D + 0x5C4, RF(g, D + 0x18) + K.k001); }   /* the later entry wins at the commit */
                break;
        case 1: WRF_(D + 0x5D8, M[3]); WRF_(D + 0x5DC, M[7]); WRF_(D + 0x5E0, M[11]); break;
        case 3: WRF_(D + (MUT(4) ? 0x5E8u : 0x5E4u), M[3]); WRF_(D + 0x5E8, M[7]); WRF_(D + 0x5EC, M[11]); break;
        case 2: case 4: {
            memcpy(m2, M, 48);
            m_translate(m2, RF(g, 0xB5D144u), RF(g, 0x906288u), cse == 2 ? RF(g, 0x165DFD4u) : RF(g, 0xE9923Cu));
            const uint32_t b = cse == 2 ? 0x5F0u : 0x5FCu;
            WRF_(D + b, m2[3]); WRF_(D + b + 4, m2[7]); WRF_(D + b + 8, m2[11]);
            float y;
            if (R32(g, D + 0x674) & 8u) y = RF(g, D + 0x18) + K.k001; else y = m2[7] + K.k04;
            wl[nw - 2].v = fbits(y);
            memcpy(M2, m2, 48); *useM2 = 1; break; }
        case 5: {
            memcpy(m2, M, 48); m2[3] = 0.0f; m2[7] = 0.0f; m2[11] = 0.0f;
            v3[0] = 0.0f; v3[1] = 1.0f; v3[2] = 0.0f;
            m_mulv(m2, v3, o3);
            WRF_(D + 0x70C, o3[0]); WRF_(D + 0x710, o3[1]); WRF_(D + 0x714, o3[2]);
            memcpy(m2, M, 48);
            m_translate(m2, 0.0f, RF(g, 0x12848D4u), 0.0f);   /* args: x = 0.0, y = [0x12848D4] (a variable, 2.0), z = 0.0 */
            WRF_(D + 0x5CC, m2[3]); WRF_(D + 0x5D0, m2[7]); WRF_(D + 0x5D4, m2[11]);
            if (R32(g, D + 0x674) & 8u) wl[nw - 2].v = fbits(RF(g, D + 0x18) + K.k001);
            memcpy(M2, m2, 48); *useM2 = 1; break; }
        case 6: case 7: case 8: {
            const uint32_t Db = cse == 8 ? D + 0x510u : D;
            memcpy(m2, M, 48); m2[3] = 0.0f; m2[7] = 0.0f; m2[11] = 0.0f;
            if (cse == 6) { v3[0] = 1.0f; v3[1] = 0.0f; v3[2] = 0.0f; }
            else if (cse == 7) { v3[0] = RF(g, 0xB087CCu); v3[1] = 0.0f; v3[2] = 0.0f; }
            else { v3[0] = 0.0f; v3[1] = 0.0f; v3[2] = 1.0f; }
            m_mulv(m2, v3, o3);
            const uint32_t dst = cse == 6 ? Db + 0x62Cu : cse == 7 ? Db + 0x644u : Db + 0x104u, jb = cse == 6 ? Db + 0x620u : cse == 7 ? Db + 0x638u : Db + 0xF8u;
            WRF_(dst, o3[0]); WRF_(dst + 4, o3[1]); WRF_(dst + 8, o3[2]);
            WRF_(jb, M[3]); WRF_(jb + 4, M[7]); WRF_(jb + 8, M[11]);
            memcpy(M2, m2, 48); *useM2 = 1; break; }
        case 9: {
            const uint32_t d3 = D + 0x6ECu;
            WRF_(d3 + 0x2C, M[3]); WRF_(d3 + 0x30, M[7]); WRF_(d3 + 0x34, M[11]);
            const uint32_t ang = R32(g, d3 + 0x10);
            const float sr = njsincos(g, (int32_t)ang, 0) * K.k045;   /* x87: sin * (0.045 as a double constant) rounded to 24 bits = the float product */
            WRW_(d3 + 0x10, (ang + (MUT(15) ? 0x471u : 0x470u)) & 0xFFFFu);   /* the 32-bit store, then the 16-bit zero over [+12h] */
            WRF_(d3 + 0x30, sr + M[7]);
            break; }
        default: break;
        }
    }
    /* ---- timers (node[+98h] != 0) ---- */
    if (t98) {
        float v = RF(g, node + 0xA0), v2;
        if (R32(g, node + 0xA4)) {
            v2 = v + K.k01;
            WRF_(node + 0xA0, v2);
            COV(29);
            if (1.0f < v2) { WRF_(node + 0xA0, 1.0f); COV(31); }
        } else {
            v2 = v - K.k01; COV(30);
            WRF_(node + 0xA0, v2);
            if (MUT(5) ? K.k00 >= v2 : K.k00 > v2) { WRF_(node + 0xA0, K.k00); WRW_(node + 0x98, 0); COV(32); }
        }
    }
    /* ---- finite outputs ---- */
    float acc = 0.0f;
    for (int i = 0; i < 12; i++) acc += M[i];
    if (*useM2) for (int i = 0; i < 12; i++) acc += M2[i];
    for (uint32_t i = 0; i < nw; i++) if (wl[i].f) { float f; memcpy(&f, &wl[i].v, 4); acc += f; }
    *accp = acc - acc;
    *nwl = nw;
    return ST_OK;
}


/* ---- 0x56F5C0 vertex block V2 (node[+90h] == 0, node[+8Ch] == 0): the vertex spring of one node ---------------------------------------------------
 * guest sequence: push (slot+1 = M), scratch1 [0x1DBD920] = M, 782700: scratch1 -= C (C = node[+0C4h], 12 floats), 782760: C.t = 0, 7806F0: C = inverse
 * (0x427040 chain, the translated guest function, run here on a copy in the dead stack), push 0x25F02A0 (slot+2), top = top * C, top = top * scratch1,
 * 0x780280: workspace [0x1DBD960 + 12 i] = top * P[i] (point with translation), pop, pop, C := M, then the per-vertex loop (the float fast path of
 * sa2v_native_chao.c, same arithmetic). All staged; the commit writes scratch1, workspace, C, slot+1, slot+2 and the vertex / spring arrays. */
#define VNMAX 512u
typedef struct { float s1[12], top2[12], inv[12], pts[3 * VNMAX], vo[9 * VNMAX]; uint32_t n, Aa, Wa, Pa, Sa, C, cond; } VS;
static inline int ovl32(uint32_t a, uint32_t an, uint32_t b, uint32_t bn) { return (uint64_t)a < (uint64_t)b + bn && (uint64_t)b < (uint64_t)a + an; }
static inline void m_mul(const float *A, const float *B, float *O) {   /* 0x426E40: O = A * B (reads both completely first) */
    float t[12];
    for (int r = 0; r < 12; r += 4) {
        const float a0 = A[r], a1 = A[r + 1], a2 = A[r + 2], a3 = A[r + 3];
        t[r]     = (a1 * B[4] + a0 * B[0]) + a2 * B[8];
        t[r + 1] = (a1 * B[5] + a0 * B[1]) + a2 * B[9];
        t[r + 2] = (a1 * B[6] + a0 * B[2]) + a2 * B[10];
        t[r + 3] = MUT(10) ? ((a1 * B[7] + a0 * B[3]) + a2 * B[11]) : ((a1 * B[7] + a0 * B[3]) + a2 * B[11]) + a3;
    }
    memcpy(O, t, 48);
}
static inline void m_pt(const float *A, const float *p, float *o) {   /* 0x426CC0 with the translation flag clear */
    const float o0 = (A[1] * p[1] + A[0] * p[0]) + A[2] * p[2];
    const float o1 = (A[4] * p[0] + A[5] * p[1]) + A[6] * p[2];
    const float o2 = (A[8] * p[0] + A[9] * p[1]) + A[10] * p[2];
    o[0] = A[3] + o0; o[1] = A[7] + o1; o[2] = A[11] + o2;
}
extern void *sub_7806f0(void *, uint32_t, void *);
static int guest_inverse(WK *w, float *m) {
    u8 *g = w->g, *s = (u8 *)w->state;
    const uint32_t mp = (w->esp0 - 0x100u) & ~0xFu, esp = (w->esp0 - 0x200u) & ~0xFu;
    static const int rr[] = { GC_EBX, GC_ESI, GC_EDI, GC_EBP, GC_ESP };
    uint32_t sv[5];
    for (int i = 0; i < 5; i++) sv[i] = gc_rd32(s + rr[i]);
    memcpy(g + mp, m, 48);
    W32(g, esp, 0x7806F5u);
    gc_wr32(s + GC_ESP, esp); gc_wr32(s + GC_ECX, mp);
    sub_7806f0(w->state, 0x7806F0u, g);
    for (int i = 0; i < 5; i++) gc_wr32(s + rr[i], sv[i]);
    memcpy(m, g + mp, 48);
    return 1;
}
static int vertex_stage(WK *w, uint32_t node, const float *M, uint32_t slot, VS *v, float *chk) {
    const u8 *g = w->g;
    if (slot + 0x60u > w->hi) { S.vd[0]++; return ST_DECLINE; }
    const uint32_t mdl = R32(g, node + 4), n = R32(g, mdl + 0x24), C = R32(g, node + 0xC4);
    if (n > VNMAX) { S.vd[1]++; return ST_DECLINE; }
    const uint32_t Aa = R32(g, mdl + 0x28), Pa = R32(g, mdl + 0x2C), Sa = R32(g, mdl + 0x30), Wa = R32(g, mdl + 0x34);
    if (n > S.max_n) S.max_n = n;
    v->n = n; v->Aa = Aa; v->Wa = Wa; v->Pa = Pa; v->Sa = Sa; v->C = C;
    {   /* structure checks: the staged result equals the sequential guest result only when the written regions are disjoint from everything else read or written */
        const uint32_t n24 = 24u * n, n12 = 12u * n;
        if ((uint64_t)Aa + n24 > 0x100000000ull || (uint64_t)Wa + n24 > 0x100000000ull || (uint64_t)Pa + n12 > 0x100000000ull || (uint64_t)Sa + n12 > 0x100000000ull) { S.vd[2]++; return ST_DECLINE; }
        if (n) {   /* arrays vs everything the node's stage reads after / writes before its own array accesses (node struct and model block are only read before any array write) */
            const uint32_t fx[5][2] = { { C ? C : 0x1DBD920u, 0x30 }, { slot, 0x90 }, { w->D + 0x5C0u, 0x170 }, { 0x1DBD920u, 0x30 + 12u * n + 0x40 }, { 0x25F02A0u, 0x30 } };
            for (int i = 0; i < 5; i++) if (ovl32(Aa, n24, fx[i][0], fx[i][1]) || ovl32(Wa, n24, fx[i][0], fx[i][1]) || ovl32(Pa, n12, fx[i][0], fx[i][1]) || ovl32(Sa, n12, fx[i][0], fx[i][1])) { S.vd[3]++; return ST_DECLINE; }
            if (ovl32(Aa, n24, Wa, n24) || ovl32(Aa, n24, Pa, n12) || ovl32(Aa, n24, Sa, n12) || ovl32(Wa, n24, Pa, n12) || ovl32(Wa, n24, Sa, n12)) { S.vd[4]++; return ST_DECLINE; }
        }
        if (C && (ovl32(C, 0x30, slot, 0x90) || ovl32(C, 0x30, w->D + 0x5C0u, 0x170) || ovl32(C, 0x30, 0x1DBD920u, 0x30 + 12u * n + 0x40))) { S.vd[5]++; return ST_DECLINE; }
    }
    float Cz[12], Cold[12];
    if (C) for (int i = 0; i < 12; i++) Cold[i] = RF(g, C + 4u * (uint32_t)i);
    else memcpy(Cold, M, 48);   /* node[+0C4h] == 0: the guest functions take the matrix stack top (= the pushed copy of M) as C */
    memcpy(Cz, Cold, 48);
    Cz[3] = 0.0f; Cz[7] = 0.0f; Cz[11] = 0.0f;
#ifdef WALK_PROF
    const uint64_t ti0 = w_now();
#endif
    guest_inverse(w, Cz);   /* the guest's own inverse on a scratch copy; its FP flags / host mode are reset below */
#ifdef WALK_PROF
    S.tp_inv_ns += w_now() - ti0; S.tp_inv_n++;
#endif
    memcpy(v->inv, Cz, 48);
    fpc_clear();
    if (fpc_mode() != 0u) { S.vd[6]++; return ST_DECLINE; }
    float K[12], T1[12];
    for (int i = 0; i < 12; i++) K[i] = RF(g, 0x25F02A0u + 4u * (uint32_t)i);
    for (int i = 0; i < 12; i++) v->s1[i] = M[i] - Cold[i];
    if (C) m_mul(K, Cz, T1); else m_mul(K, K, T1);   /* C == 0: 0x426E40 gets the aliased top (K) as its second operand */
    m_mul(T1, v->s1, v->top2);
    for (uint32_t i = 0; i < n; i++) {
        float p[3] = { RF(g, Pa + 12u * i), RF(g, Pa + 12u * i + 4u), RF(g, Pa + 12u * i + 8u) };
        m_pt(v->top2, p, v->pts + 3u * i);
    }
    const float cA = RF(g, 0x8AF048u), cB = RF(g, 0x905750u);   /* clamp bounds (0.6, -0.6) */
    const uint32_t idx = (uint32_t)((int32_t)(int16_t)w->ord - 0x12), cond = (idx > 4u || idx == (MUT(11) ? 3u : 2u));
    v->cond = cond; if (cond) COV(35); if (!C) COV(33); if (!n) COV(34);
    for (uint32_t i = 0; i < n; i++) {
        const float *e = v->pts + 3u * i; float *o = v->vo + 9u * i;
        const uint32_t ca = Aa + 24u * i, wa = Wa + 24u * i;
        const float c0 = RF(g, ca), c1 = RF(g, ca + 4), c2 = RF(g, ca + 8);
        const float w0 = RF(g, wa), w1 = RF(g, wa + 4), w2 = RF(g, wa + 8), w3 = RF(g, wa + 12), w4 = RF(g, wa + 16), w5 = RF(g, wa + 20);
        const float p0 = RF(g, Pa + 12u * i), p1 = RF(g, Pa + 12u * i + 4), p2 = RF(g, Pa + 12u * i + 8);
        const float t0 = RF(g, Sa + 12u * i), t1 = RF(g, Sa + 12u * i + 4), t2 = RF(g, Sa + 12u * i + 8);
        const float d0r = w0 - e[0], d1r = w1 - e[1], d2r = w2 - e[2];
        const float cAm = MUT(6) ? cB : cA, cBm = MUT(6) ? cA : cB;
        const float d0 = d0r > cAm ? cAm : d0r < cBm ? cBm : d0r, d1 = d1r > cAm ? cAm : d1r < cBm ? cBm : d1r, d2 = d2r > cAm ? cAm : d2r < cBm ? cBm : d2r;
        if (d0r > cAm || d1r > cAm || d2r > cAm) COV(36);
        if (d0r < cBm || d1r < cBm || d2r < cBm) COV(37);
        const float v0 = (d0 * w3 + w0) + c0, v1 = (d1 * w3 + w1) + c1, v2 = (w3 * d2 + w2) + c2;
        const float q0 = v0 - p0, q1 = v1 - p1, q2 = v2 - p2;
        const float r0 = w0 - w4 * q0, r1 = w1 - w4 * q1, r2 = w2 - w4 * q2;
        o[0] = r0 * w5; o[1] = r1 * w5; o[2] = w5 * r2;     /* edx[0..2] */
        o[3] = v0; o[4] = v1; o[5] = v2;                    /* ecx[0..2] when cond */
        o[6] = t0 + q0; o[7] = t1 + q1; o[8] = q2 + t2;     /* ecx[3..5] */
    }
    float acc = 0.0f;
    for (int i = 0; i < 12; i++) acc += v->s1[i] + v->top2[i] + v->inv[i];
    for (uint32_t i = 0; i < 3u * n; i++) acc += v->pts[i];
    for (uint32_t i = 0; i < 9u * n; i++) acc += v->vo[i];
    const float c = acc - acc;
    const uint32_t f = fpc_read(c);
    *chk = c;
    return (FPC_BAD(f) || fbits(c) != 0u) ? ST_FLAG : ST_OK;
}

/* ---- the exact fallback for ONE node (child / sibling links patched out for the call, so 0x56F5C0 processes this node only) ---- */
static void exact_node(WK *w, uint32_t node, uint32_t pslot) {
    u8 *g = w->g, *s = (u8 *)w->state;
    W32(g, G_MSP, pslot); gc_wr16(g + G_ORD, (uint16_t)w->ord); W32(g, G_A8, w->curA); W32(g, G_B4, w->curB);
    const uint32_t ch = R32(g, node + 0x2C), sb = R32(g, node + 0x30);
    W32(g, node + 0x2C, 0); W32(g, node + 0x30, 0);
    static const int rr[] = { GC_EBX, GC_ESI, GC_EDI, GC_EBP, GC_ESP };
    uint32_t sv[5];
    for (int i = 0; i < 5; i++) sv[i] = gc_rd32(s + rr[i]);
    const uint32_t esp = (w->esp0 - 0x400u) & ~0xFu;
    W32(g, esp, 0x56FCBBu); W32(g, esp + 4, w->task); W32(g, esp + 8, node);
    gc_wr32(s + GC_ESP, esp);
    CHAOWALK_EXACT_56F5C0(w->state, 0x56F5C0u, g);
    for (int i = 0; i < 5; i++) gc_wr32(s + rr[i], sv[i]);
    W32(g, node + 0x2C, ch); W32(g, node + 0x30, sb);
    w->ord = R16(g, G_ORD); w->curA = R32(g, G_A8); w->curB = R32(g, G_B4);
    fpc_clear();
    S.exact_calls++;
}

static void walk(WK *w, uint32_t node, const float *P, uint32_t pslot) {
    u8 *g = w->g;
    float M[12], M2[12]; wrec wl[WL_MAX]; RecOps ro;
    static VS vs;   /* one at a time: a node's vertex stage is committed before its children run */
    while (node) {
        const uint32_t slot = pslot + 0x30u, sv_a = w->curA, sv_b = w->curB;
        uint32_t nwl = 0; int useM2 = 0, vtx = 0, st; float chk = 0.0f;
        TP_BEGIN();
        if (slot + 0x30u > w->hi) { st = ST_DECLINE; S.nodes_exact_stack++; }
        else {
            st = node_fast(w, node, P, M, &nwl, wl, M2, &useM2, &chk, &vtx, &ro);
            if (st == ST_OK) {
                const uint32_t f = fpc_read(chk);
                if (FPC_BAD(f) || fbits(chk) != 0u) st = ST_FLAG;
            }
            if (st == ST_OK && vtx) { float chk2; uint64_t tv = 0;
#ifdef WALK_PROF
                tv = w_now();
#endif
                st = vertex_stage(w, node, M, slot, &vs, &chk2); S.nodes_vertex_try++;
#ifdef WALK_PROF
                S.tp_vtx_ns += w_now() - tv;
#endif
                (void)tv; }
        }
        if (st == ST_OK) {
            memcpy(g + slot, M, 48);
            if (useM2) memcpy(g + slot + 0x30u, M2, 48);
            for (uint32_t i = 0; i < nwl; i++) W32(g, wl[i].a, wl[i].v);
            if (vtx) {
                memcpy(g + 0x1DBD920u, vs.s1, 48);
                memcpy(g + 0x1DBD960u, vs.pts, 12u * vs.n);
                if (vs.C) { memcpy(g + vs.C, M, 48); memcpy(g + slot + 0x30u, M, 48); } else memcpy(g + slot + 0x30u, vs.inv, 48);   /* C == 0: the inverse was computed in place in the pushed copy */
                memcpy(g + slot + 0x60u, vs.top2, 48);
                for (uint32_t i = 0; i < vs.n; i++) {
                    const float *o = vs.vo + 9u * i; const uint32_t ca = vs.Aa + 24u * i, wa = vs.Wa + 24u * i;
                    memcpy(g + wa, o, 12);
                    if (vs.cond) memcpy(g + ca, o + 3, 12);
                    memcpy(g + ca + 12u, o + 6, 12);
                }
                S.nodes_vertex++;
            }
            if (!(MUT(7) && (node & 0x40u))) w->ord++;
            S.nodes_fast++; TP_END(tp_fast_ns);
            if (w->rec) sa2v_chaodc_record(node, ro.key, ro.nk, ro.op, ro.n, ro.cur_before, ro.b4_before);
        } else {
            w->curA = sv_a; w->curB = sv_b;
            if (st == ST_VERTEX) S.nodes_exact_vertex++; else if (st == ST_FLAG) { S.nodes_exact_flag++; fpc_clear(); } else if (st == ST_DECLINE && slot + 0x30u <= w->hi) S.nodes_exact_decline++;
            exact_node(w, node, pslot);
            memcpy(M, g + slot, 48); TP_END(tp_exact_ns);
        }
        const uint32_t ch = R32(g, node + 0x2C);
        if (ch) walk(w, ch, M, slot);
        node = R32(g, node + 0x30);
    }
}

/* ---- verify windows ---- */
typedef struct { uint32_t a, n; const char *nm; } win_t;
#define MAXWIN 1600
static win_t wins[MAXWIN]; static unsigned nwins;
#define SNAPMAX (256u << 10)
/* native-int1 memory budget: the three 256 KB verify snapshots are allocated on the first verify / fuzz call (they were static: 768 KB of BSS in every run) */
static u8 *snap_blk;
static u8 *snap_blkp(void) { if (!snap_blk) snap_blk = (u8 *)calloc(3, SNAPMAX); return snap_blk; }
#define snap_pre (snap_blkp())
#define snap_w   (snap_blkp() + SNAPMAX)
#define snap_x   (snap_blkp() + 2u * SNAPMAX)
static void addwin(uint32_t a, uint32_t n, const char *nm) { if (nwins < MAXWIN && n) { wins[nwins].a = a; wins[nwins].n = n; wins[nwins].nm = nm; nwins++; } }
static void collect_windows(const u8 *g, uint32_t task, uint32_t D, uint32_t msp, uint32_t esp0) {
    nwins = 0;
    addwin(G_A8, 0x20, "cursors"); addwin(G_MSP, 4, "msp"); addwin(G_ORD, 4, "ord"); addwin(0x01DBD900u, 0x1000, "scratch");
    addwin(msp, 0x30u * 80u, "matstack"); addwin(D, 0x900, "D"); addwin(task, 0x40, "task");
    uint32_t stack[64]; unsigned sp = 0, seen = 0;
    const uint32_t root = R32(g, D + 0x510);
    if (root) stack[sp++] = root;
    while (sp && seen < 128) {
        uint32_t n = stack[--sp];
        while (n && seen < 128) {
            seen++;
            addwin(n, 0x100, "node");
            const uint32_t m = R32(g, n + 4);
            if (m) {
                addwin(m, 0x40, "model");
                const uint32_t cnt = R32(g, m + 0x24) > 64u ? 64u : R32(g, m + 0x24);
                addwin(R32(g, m + 0x28), cnt * 0x18u, "varr28"); addwin(R32(g, m + 0x2C), cnt * 0x18u, "varr2c");
                addwin(R32(g, m + 0x30), cnt * 0x18u, "varr30"); addwin(R32(g, m + 0x34), cnt * 0x18u, "varr34");
            }
            const uint32_t mc = R32(g, n + 0xC4);
            if (mc) addwin(mc, 0x30, "c4mat");
            const uint32_t c = R32(g, n + 0x2C);
            if (c && sp < 63) stack[sp++] = c;
            n = R32(g, n + 0x30);
        }
    }
    (void)esp0;
}
static uint32_t snap_take(const u8 *g, u8 *buf) { uint32_t o = 0; for (unsigned i = 0; i < nwins; i++) { if (o + wins[i].n > SNAPMAX) return 0; memcpy(buf + o, g + wins[i].a, wins[i].n); o += wins[i].n; } return o; }
static void snap_put(u8 *g, const u8 *buf) { uint32_t o = 0; for (unsigned i = 0; i < nwins; i++) { memcpy(g + wins[i].a, buf + o, wins[i].n); o += wins[i].n; } }

/* ---- the entry ---- */
static int entry_ok(const u8 *s, const u8 *g, uint32_t esp0, uint32_t *task, uint32_t *D, uint32_t *root, uint32_t *msp, uint32_t *hi) {
    if (s_disabled) return 0;
    if (!k_init(g)) { s_disabled = 1; WLOG("WALK disabled: a constant differs from the expected value"); return 0; }
    uint16_t cw = gc_rd16(s + CW_CWOFF);
    if (cw & 0xF00u) return 0;                 /* PC24 and round-to-nearest only */
    if (fpc_mode() != 0u) return 0;
    if (!R32(g, G_SSE)) return 0;
    *task = R32(g, esp0 + 4); if (!*task) return 0;
    *D = R32(g, *task + 0x34); if (!*D) return 0;
    *root = R32(g, *D + 0x510); if (!*root) return 0;
    *msp = R32(g, G_MSP); *hi = R32(g, G_HI);
    if (!*msp || *msp < R32(g, G_LO) || *msp + 0x30u > *hi) return 0;
    return 1;
}
/* the walker proper: returns 1 when it handled the call (memory written, ESP popped), 0 = declined before any write */
static int walker_run(void *state, u8 *g, uint32_t esp0, uint32_t task, uint32_t D, uint32_t root, uint32_t msp, uint32_t hi) {
    u8 *s = (u8 *)state;
    /* the root matrix (0x56FC20: identity, njTranslate(D+14h..), njRotateY(D+0Ch) when non-zero) */
    float M0[12] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0 };
    fpc_clear();
    m_translate(M0, RF(g, D + 0x14), RF(g, D + 0x18), RF(g, D + 0x1C));
    const int32_t rot = (int32_t)R32(g, D + 0xC);
    if (rot) { m_roty(g, M0, rot); COV(39); }
    float acc = 0.0f; for (int i = 0; i < 12; i++) acc += M0[i];
    const float chk = acc - acc;
    { const uint32_t f = fpc_read(chk); if (FPC_BAD(f) || fbits(chk) != 0u) { fpc_clear(); return 0; } }
    /* 0x56E9C0: the motion cursors */
    {
        const uint32_t tab = R32(g, D + 0xD8);
        W32(g, G_AC, cpf(R32(g, D + 0xC8)));
        W32(g, G_A8, R32(g, tab)); W32(g, G_B0, R32(g, tab + 4));
        const uint32_t e = D + 0xAC;
        if (g[e] & 2u) {
            COV(40);
            const uint32_t t2 = R32(g, e + 0x44);
            W32(g, G_B8, cpf(R32(g, e + 0x34)));
            W32(g, G_B4, R32(g, t2)); W32(g, G_BC, R32(g, t2 + 4));
            W32(g, G_C0, cpf(R32(g, e + 0x14)));
        } else W32(g, G_B4, 0);
    }
    gc_wr16(g + G_ORD, 0);
    const uint32_t slot0 = msp + 0x30u;
    memcpy(g + slot0, M0, 48);
    WK w; w.g = g; w.state = state; w.esp0 = esp0; w.task = task; w.D = D; w.hi = hi; w.rec = sa2v_chaodc_want_record(g); w.ord = 0; w.curA = R32(g, G_A8); w.curB = R32(g, G_B4);
    walk(&w, root, M0, slot0);
    W32(g, G_A8, w.curA); W32(g, G_C4, w.curA); W32(g, G_B4, w.curB);
    gc_wr16(g + G_ORD, (uint16_t)w.ord);
    W32(g, G_MSP, msp);
    gc_wr32(s + GC_ESP, esp0 + 4u);
    return 1;
}

#include "sa2v_chaowalk2.inc"   /* chao_walker v2 (modes 5, 6, 7 host fuzz, 8) */
int sa2v_nchao_line2(char *, int);
#include "sa2v_nchao.inc"       /* native Chao pose engine (ne_chao, docs/NATIVE_CHAO.md) */

int sa2v_chaowalk_line(char *b, int cap) {
    if (!S.calls && (!sa2v_chao_walker || sa2v_chao_walker == 5 || sa2v_chao_walker == 6 || sa2v_chao_walker == 8 || sa2v_chao_walker == 9)) return 0;
    const double n = (double)(S.nodes_fast + S.exact_calls);
    return snprintf(b, (size_t)cap,
        "WALK mode %d calls %llu walked %llu declined-entry %llu | nodes fast %llu (vertex block native %llu) exact %llu (V1 %llu, flag/finite %llu, decline %llu, stack %llu) = %.1f%% fast | verify ok %llu BAD %llu (dead-stack diffs %llu) | "
        "us/call walker %.2f original(mode 3) %.2f verify %.2f | prof us/call: fast nodes %.2f exact nodes %.2f | prof: vertex stage total %.2f inverse %.2f us/call | max vertices %u | vertex declines: stk %llu C0/n %llu wrap %llu ovl-fixed %llu ovl-arr %llu ovl-C %llu mode %llu",
        sa2v_chao_walker, (unsigned long long)S.calls, (unsigned long long)S.walked, (unsigned long long)S.declined_entry, (unsigned long long)S.nodes_fast, (unsigned long long)S.nodes_vertex, (unsigned long long)S.exact_calls,
        (unsigned long long)S.nodes_exact_vertex, (unsigned long long)S.nodes_exact_flag, (unsigned long long)S.nodes_exact_decline, (unsigned long long)S.nodes_exact_stack,
        n > 0 ? 100.0 * (double)S.nodes_fast / n : 0.0, (unsigned long long)S.v_ok, (unsigned long long)S.v_bad, (unsigned long long)S.v_stack_diff,
        S.walked ? (double)S.t_walk_ns / 1e3 / (double)S.walked : 0.0, S.exact_calls || S.t_exact_ns ? (double)S.t_exact_ns / 1e3 / (double)(S.calls - S.walked > 0 ? S.calls - S.walked : 1) : 0.0,
        S.v_ok + S.v_bad ? (double)S.t_verify_ns / 1e3 / (double)(S.v_ok + S.v_bad) : 0.0,
        S.walked ? (double)S.tp_fast_ns / 1e3 / (double)S.walked : 0.0, S.walked ? (double)S.tp_exact_ns / 1e3 / (double)S.walked : 0.0,
        S.walked ? (double)S.tp_vtx_ns / 1e3 / (double)S.walked : 0.0, S.walked ? (double)S.tp_inv_ns / 1e3 / (double)S.walked : 0.0,
        S.max_n, (unsigned long long)S.vd[0], (unsigned long long)S.vd[1], (unsigned long long)S.vd[2], (unsigned long long)S.vd[3], (unsigned long long)S.vd[4], (unsigned long long)S.vd[5], (unsigned long long)S.vd[6]);
}
#ifdef WALK_COV
static void cov_print(void) { char b[900]; int l = snprintf(b, sizeof b, "WALKCOV"); for (int i = 0; i < 41; i++) l += snprintf(b + l, sizeof b - (size_t)l, " %d:%llu", i, (unsigned long long)cov_n[i]); fprintf(stderr, "%s\n", b); }
#endif
int sa2v_walkstg_line(char *b, int cap, int part);
void sa2v_chaowalk_dump(void (*sink)(const char *)) { char b[900], b2[1500]; if (sink && sa2v_chaowalk_line(b, sizeof b)) sink(b); if (sink && sa2v_chaowalk2_line(b2, sizeof b2)) sink(b2); if (sink && sa2v_nchao_line(b2, sizeof b2)) sink(b2); if (sink && sa2v_nchao_line2(b2, sizeof b2)) sink(b2); for (int p = 0; sink && p < 2; p++) if (sa2v_walkstg_line(b, sizeof b, p)) sink(b); }


#if !defined(__arm__)
/* ---- host fuzz (run.cfg-free: SA2V_CHAO_WALKER=4): per real Chao call, FUZZ_N rounds of "mutate the guest state, walker vs original on the same state, compare" ---- */
static uint32_t fz_rng = 0x1234567u;
static uint32_t fz_r(void) { fz_rng = fz_rng * 1664525u + 1013904223u; return fz_rng >> 8; }
static float fz_float(unsigned kind) {
    static const float pick[] = { 0.0f, -0.0f, 1.0f, -1.0f, 0.5f, 180.0f, -180.0f, 360.0f, 1e-30f, -1e-30f, 1e30f, -1e30f, 1e-40f, 3.0e-39f, 0.6f, -0.6f, 0.999999f, 1.000001f };
    uint32_t u; float f;
    switch (fz_r() % 12) {
    case 0: return pick[fz_r() % (sizeof pick / sizeof pick[0])];
    case 1: u = 0x7FC00000u | (fz_r() & 0x3FFFFFu); memcpy(&f, &u, 4); return kind == 1 ? 0.0f : f;      /* NaN */
    case 2: u = (fz_r() & 1) ? 0x7F800000u : 0xFF800000u; memcpy(&f, &u, 4); return kind == 1 ? 1.0f : f;  /* Inf */
    case 3: u = fz_r() << 8 ^ fz_r(); memcpy(&f, &u, 4); return kind == 1 ? 0.5f : f;                       /* any pattern */
    case 4: return (float)((int)(fz_r() % 2001) - 1000) * 0.001f;
    case 5: if (kind == 2) { static const float tv[] = { 0.1f, 0.9f, 1.0f, 0.0f, 0.9f + 1e-7f, 0.1f + 1e-8f, 0.8999999f }; if (fz_r() & 1) return tv[fz_r() % (sizeof tv / sizeof tv[0])]; }
            return kind == 2 ? 0.95f + (float)(fz_r() % 100) * 0.001f : -0.05f + (float)(fz_r() % 100) * 0.001f;   /* near / exactly at the timer bounds */
    default: return ((float)(fz_r() & 0xFFFF) / 65536.0f - 0.5f) * (kind == 1 ? 600.0f : 6.0f);
    }
}
typedef struct { uint32_t a; uint8_t kind; } fz_t;   /* kind: 0 float, 1 time (finite, small), 2 timer value, 3 angle int, 4 flag word, 5 count, 6 byte flags, 7 zero-only pointer */
static int (*fz_run)(void *, u8 *, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t) = walker_run;   /* v1 (mode 4) or v2 (mode 7) */
static fz_t fz_tg[2048]; static unsigned fz_n; static uint32_t fz_nodes[128]; static unsigned fz_nn;
static void fz_add(uint32_t a, unsigned k) { if (fz_n < 2048) { fz_tg[fz_n].a = a; fz_tg[fz_n].kind = (uint8_t)k; fz_n++; } }
static void fz_targets(const u8 *g, uint32_t D) {
    fz_n = 0; fz_nn = 0;
    static const uint16_t nf[] = { 0x08, 0x0C, 0x10, 0x20, 0x24, 0x28, 0x38, 0x3C, 0x40, 0x50, 0x54, 0x58, 0x5C, 0x60, 0x64, 0x80, 0x84, 0x88 };
    uint32_t stack[64]; unsigned sp = 0, seen = 0; const uint32_t root = R32(g, D + 0x510);
    if (root) stack[sp++] = root;
    while (sp && seen < 128) {
        uint32_t n = stack[--sp];
        while (n && seen < 128) {
            seen++; if (fz_nn < 128) fz_nodes[fz_nn++] = n;
            for (unsigned i = 0; i < sizeof nf / sizeof nf[0]; i++) fz_add(n + nf[i], 0);
            fz_add(n + 0x14, 3); fz_add(n + 0x18, 3); fz_add(n + 0x1C, 3);
            if (fz_run != walker_run) { const uint32_t cm = R32(g, n + 0xC4); if (cm) for (uint32_t k = 0; k < 12; k++) fz_add(cm + 4 * k, 0); }   /* v2 (mode 7): the node's C matrix too (inverse of a degenerate matrix) */
            fz_add(n, 6); fz_add(n + 0x8C, 4); fz_add(n + 0x90, 4); fz_add(n + 0x94, 4); fz_add(n + 0x98, 4); fz_add(n + 0xA4, 4); fz_add(n + 0xA0, 2); fz_add(n + 0xC4, 7);
            const uint32_t m = R32(g, n + 4);
            if (m) { fz_add(m + 0x24, 5); const uint32_t cnt = R32(g, m + 0x24) > 64u ? 64u : R32(g, m + 0x24); const uint32_t bs[4] = { 0x28, 0x2C, 0x30, 0x34 };
                for (int b = 0; b < 4; b++) { const uint32_t base = R32(g, m + bs[b]); const uint32_t words = cnt * (b == 0 || b == 3 ? 6u : 3u); for (uint32_t k = 0; k < words; k++) fz_add(base + 4 * k, 0); } }
            const uint32_t c = R32(g, n + 0x2C);
            if (c && sp < 63) stack[sp++] = c;
            n = R32(g, n + 0x30);
        }
    }
    fz_add(D + 0x0C, 3); fz_add(D + 0x14, 0); fz_add(D + 0x18, 0); fz_add(D + 0x1C, 0); fz_add(D + 0xA0, 4); fz_add(D + 0x674, 4); fz_add(D + 0x6ECu + 0x10u, 3);
    if (fz_run != walker_run) for (uint32_t k = 0; k < 16; k++) fz_add(0x1AF1A50u + 4 * k, 0);
    fz_add(G_AC, 1); fz_add(G_B8, 1); fz_add(G_C0, 2); fz_add(G_B0, 5); fz_add(G_BC, 5);
}
static void fz_mutate(u8 *g) {
    if (fz_nn && fz_r() % 4 == 0) {   /* a node timer scenario: [+98h] != 0, direction [+A4h], value on or next to a bound */
        const uint32_t n = fz_nodes[fz_r() % fz_nn]; static const float tv[] = { 0.1f, 0.9f, 1.0f, 0.0f, 0.9f + 1e-7f, 0.1f + 1e-8f, 0.8999999f, 0.5f };
        const float f = tv[fz_r() % (sizeof tv / sizeof tv[0])]; uint32_t v; memcpy(&v, &f, 4);
        W32(g, n + 0x98, 1); W32(g, n + 0xA4, fz_r() & 1); W32(g, n + 0xA0, v);
    }
    if (fz_run != walker_run && fz_nn && fz_r() % 6 == 0) {   /* v2: a singular C matrix (a zero row, or all rotation words tiny): the inverse takes the identity path */
        const uint32_t cm = R32(g, fz_nodes[fz_r() % fz_nn] + 0xC4);
        if (cm) { const uint32_t row = fz_r() % 3, tiny = fz_r() % 3 == 0; for (uint32_t c = 0; c < 3; c++) { const float f = tiny ? 1e-20f : 0.0f; uint32_t v; memcpy(&v, &f, 4); W32(g, cm + 16u * row + 4u * c, v); } for (uint32_t q = 0; q < 16; q++) { const float f = (float)(fz_r() % 1000) * 0.01f - 5.0f; uint32_t v; memcpy(&v, &f, 4); W32(g, 0x1AF1A50u + 4u * q, v); } }
    }
    if (fz_run != walker_run && fz_nn && fz_r() % 3 == 0) {   /* v2: one vertex whose state words are all tiny / denormal (the denormal-exact loop must agree with the original) */
        const uint32_t m = R32(g, fz_nodes[fz_r() % fz_nn] + 4);
        if (m) {
            const uint32_t cnt = R32(g, m + 0x24);
            if (cnt && cnt <= 512) {
                const uint32_t i = fz_r() % cnt, Aa = R32(g, m + 0x28), Pa = R32(g, m + 0x2C), Sa = R32(g, m + 0x30), Wa = R32(g, m + 0x34);
                const unsigned mode = fz_r() % 4;
                for (unsigned q = 0; q < 6 + 9; q++) {
                    uint32_t u = (fz_r() % 5 == 0) ? 0u : (fz_r() & 0x7FFFFFu) | ((fz_r() % 9) << 23);   /* denormal .. 2^-120 */
                    if (mode == 1 && q < 6) u = (fz_r() % 2) ? u : 0x3F800000u - (fz_r() & 0xFFFFu);          /* some words normal, some tiny */
                    if (mode == 2 && (q == 0 || q == 3 || q == 4 || q == 5)) u = (fz_r() & 0x7FFFFFu) | (0x3Cu << 23);
                    if (fz_r() & 1) u |= 0x80000000u;
                    const uint32_t a = q < 6 ? Wa + 24 * i + 4 * q : q < 9 ? Aa + 24 * i + 4 * (q - 6) : q < 12 ? Pa + 12 * i + 4 * (q - 9) : Sa + 12 * i + 4 * (q - 12);
                    W32(g, a, u);
                }
            }
        }
    }
    const unsigned k = 1 + fz_r() % 8;
    for (unsigned i = 0; i < k && fz_n; i++) {
        const fz_t t = fz_tg[fz_r() % fz_n]; uint32_t v;
        switch (t.kind) {
        case 0: case 1: case 2: { float f = fz_float(t.kind); memcpy(&v, &f, 4); W32(g, t.a, v); break; }
        case 3: W32(g, t.a, (fz_r() % 3) ? ((fz_r() & 0x3FFFFu) << 4 | (fz_r() & 15u)) : (fz_r() << 8 ^ fz_r())); break;
        case 4: W32(g, t.a, t.a == (uint32_t)0 ? 0 : (fz_r() % 3 == 0 ? 0u : fz_r() % 2 ? 1u : (R32(g, t.a) ^ (1u << (fz_r() % 16))))); break;
        case 5: W32(g, t.a, fz_r() % 6); break;
        case 6: g[t.a] ^= (u8)(1u << (fz_r() % 8)); break;
        default: W32(g, t.a, 0); break;
        }
    }
}
#define FUZZ_N 6
static uint64_t fz_decl, fz_cmp, fz_bad;
static void *fuzz_call(void *state, uint32_t pc, void *memory, void *(*real)(void *, uint32_t, void *)) {
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t esp0 = gc_rd32(s + GC_ESP);
    uint32_t task, D, root, msp, hi;
    { uint16_t cw; memcpy(&cw, s + CW_CWOFF, 2); if (cw & 0xF00u) return real(state, pc, memory); }
    if (!entry_ok(s, g, esp0, &task, &D, &root, &msp, &hi)) return real(state, pc, memory);
    collect_windows(g, task, D, msp, esp0);
    if (fz_run != walker_run) addwin(0x1AF1A50u, 64, "ident");   /* v2: the game's identity matrix (the inverse of a singular matrix returns it) */
    fz_targets(g, D);
    static const int rr[] = { GC_EAX, GC_ECX, GC_EDX, GC_EBX, GC_ESI, GC_EDI, GC_EBP, GC_ESP };
    uint32_t regs0[8]; for (int i = 0; i < 8; i++) regs0[i] = gc_rd32(s + rr[i]);
    uint16_t cw0; memcpy(&cw0, s + CW_CWOFF, 2);
    if (!snap_take(g, snap_pre)) return real(state, pc, memory);
    static u8 mut_pre[16], pre_c[0x10];
    (void)mut_pre; (void)pre_c;
    for (int it = 0; it < FUZZ_N; it++) {
        snap_put(g, snap_pre);
        fz_mutate(g);
        uint16_t cw = cw0;
        const unsigned cwk = fz_r() % 8;   /* 0: PC53, 1: RC up, others: the game's PC24 */
        if (cwk == 0) cw = (uint16_t)(cw0 | 0x200u); else if (cwk == 1) cw = (uint16_t)(cw0 | 0x400u);
        memcpy(s + CW_CWOFF, &cw, 2);
        static u8 snap_m[SNAPMAX]; snap_take(g, snap_m);
        uint32_t t2, D2, r2, m2, h2;
        const int can = entry_ok(s, g, esp0, &t2, &D2, &r2, &m2, &h2);
        int ran = 0;
        if (can) ran = fz_run(state, g, esp0, task, D, root, msp, hi);
        if (!ran) { fz_decl++; snap_put(g, snap_m); for (int i = 0; i < 8; i++) gc_wr32(s + rr[i], regs0[i]); continue; }
        snap_take(g, snap_w);
        uint32_t rw[8]; for (int i = 0; i < 8; i++) rw[i] = gc_rd32(s + rr[i]);
        snap_put(g, snap_m); for (int i = 0; i < 8; i++) gc_wr32(s + rr[i], regs0[i]);
        real(state, pc, memory);
        snap_take(g, snap_x);
        fz_cmp++;
        int bad = 0; uint32_t o = 0;
        for (unsigned i = 0; i < nwins && !bad; i++) { if (memcmp(snap_w + o, snap_x + o, wins[i].n)) { for (uint32_t k = 0; k < wins[i].n; k++) if (snap_w[o + k] != snap_x[o + k]) {
                static unsigned shown; if (shown++ < 30) { uint32_t vw, vx; const uint32_t kk = k & ~3u; memcpy(&vw, snap_w + o + kk, 4); memcpy(&vx, snap_x + o + kk, 4); WLOG("WALKFUZZ MISMATCH window %s %08x+%x: walker %08x original %08x (cw %04x)", wins[i].nm, wins[i].a, kk, vw, vx, (unsigned)cw); }
                bad = 1; break; } } o += wins[i].n; }
        for (int i = 3; i < 8; i++) if (rw[i] != gc_rd32(s + rr[i])) bad = 1;
        if (bad) fz_bad++;
        for (int i = 0; i < 8; i++) gc_wr32(s + rr[i], regs0[i]);
        memcpy(s + CW_CWOFF, &cw0, 2);
    }
    snap_put(g, snap_pre); memcpy(s + CW_CWOFF, &cw0, 2); for (int i = 0; i < 8; i++) gc_wr32(s + rr[i], regs0[i]);
    if (fz_run != walker_run && (S.calls & 0xFFu) == 0u) { char b2[1500]; if (sa2v_chaowalk2_line(b2, sizeof b2)) WLOG("%s", b2); }
    if ((S.calls & 0xFFu) == 0u) WLOG("WALKFUZZ calls %llu compared %llu declined %llu BAD %llu", (unsigned long long)S.calls, (unsigned long long)fz_cmp, (unsigned long long)fz_decl, (unsigned long long)fz_bad);
#ifdef WALK_COV
    if ((S.calls & 0x3FFu) == 0u) cov_print();
#endif
    return real(state, pc, memory);
}
#endif

void *sa2v_chaowalk_56fc20(void *state, uint32_t pc, void *memory, void *(*real)(void *, uint32_t, void *)) {
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const int mode = sa2v_chao_walker;
    if (mode == 5 || mode == 6 || mode == 8 || mode == 9) return walk2_entry(state, pc, memory, real, mode);   /* v2 (sa2v_chaowalk2.inc) */
    S.calls++;
#if defined(__arm__)
#define WALK_LINE_MASK 0x3FFFu
#else
#define WALK_LINE_MASK 0x3FFu
#endif
    if ((S.calls & WALK_LINE_MASK) == 0u) { char b[900]; if (sa2v_chaowalk_line(b, sizeof b)) WLOG("%s", b);
#ifdef WALK_COV
        cov_print();
#endif
    }
#if !defined(__arm__)
    if (mode == 4) return fuzz_call(state, pc, memory, real);
    if (mode == 7) { fz_run = walker_run2; S2.calls++; return fuzz_call(state, pc, memory, real); }
#endif
    if (mode == 3) { const uint64_t t0 = w_now(); void *r = real(state, pc, memory); S.t_exact_ns += w_now() - t0; return r; }
    const uint32_t esp0 = gc_rd32(s + GC_ESP);
    uint32_t task, D, root, msp, hi;
    if (!entry_ok(s, g, esp0, &task, &D, &root, &msp, &hi)) { S.declined_entry++; return real(state, pc, memory); }
    if (mode == 1) {
        const uint64_t t0 = w_now();
        if (walker_run(state, g, esp0, task, D, root, msp, hi)) { S.walked++; S.t_walk_ns += w_now() - t0; return memory; }
        S.declined_entry++; return real(state, pc, memory);
    }
    /* mode 2: verify */
    const uint64_t tv0 = w_now();
    collect_windows(g, task, D, msp, esp0);
    static u8 stk_pre[0x800], stk_w[0x800]; static const int rr[] = { GC_EAX, GC_ECX, GC_EDX, GC_EBX, GC_ESI, GC_EDI, GC_EBP, GC_ESP };
    uint32_t regs0[8]; for (int i = 0; i < 8; i++) regs0[i] = gc_rd32(s + rr[i]);
    uint16_t sw0, cwv0; memcpy(&sw0, s + HOST_OR_VITA_SW, 2); memcpy(&cwv0, s + CW_CWOFF, 2);
    const uint32_t n0 = snap_take(g, snap_pre);
    memcpy(stk_pre, g + esp0 - 0x7F0u, 0x800);
    if (!n0) { S.declined_entry++; return real(state, pc, memory); }
    const int ran = walker_run(state, g, esp0, task, D, root, msp, hi);
    if (!ran) { S.declined_entry++; return real(state, pc, memory); }
    snap_take(g, snap_w); memcpy(stk_w, g + esp0 - 0x7F0u, 0x800);
    uint32_t regs_w[8]; for (int i = 0; i < 8; i++) regs_w[i] = gc_rd32(s + rr[i]);
    uint16_t sw_w, cw_w; memcpy(&sw_w, s + HOST_OR_VITA_SW, 2); memcpy(&cw_w, s + CW_CWOFF, 2);
    snap_put(g, snap_pre); memcpy(g + esp0 - 0x7F0u, stk_pre, 0x800);
    for (int i = 0; i < 8; i++) gc_wr32(s + rr[i], regs0[i]);
    void *r = real(state, pc, memory);
    snap_take(g, snap_x);
    int bad = 0; uint32_t o = 0;
    for (unsigned i = 0; i < nwins; i++) {
        if (memcmp(snap_w + o, snap_x + o, wins[i].n)) {
            for (uint32_t k = 0; k < wins[i].n; k += 1) if (snap_w[o + k] != snap_x[o + k]) {
                const uint32_t kk = k & ~3u;
                static unsigned shown; if (shown++ < 30) { uint32_t vw, vx, vp; memcpy(&vw, snap_w + o + kk, 4); memcpy(&vx, snap_x + o + kk, 4); memcpy(&vp, snap_pre + o + kk, 4);
                    WLOG("WALKMIS #%u window %s %08x+%x: walker %08x original %08x (before %08x) task %08x", shown, wins[i].nm, wins[i].a, kk, vw, vx, vp, task); }
                bad = 1; break;
            }
        }
        o += wins[i].n;
    }
    int regbad = 0;
    for (int i = 3; i < 8; i++) if (regs_w[i] != gc_rd32(s + rr[i])) regbad = 1;
    { uint16_t swx, cwx; memcpy(&swx, s + HOST_OR_VITA_SW, 2); memcpy(&cwx, s + CW_CWOFF, 2); if ((sw_w & 0x3800u) != (swx & 0x3800u) || cw_w != cwx) regbad = 1; }
    if (regbad) { static unsigned sh; if (sh++ < 10) WLOG("WALKMIS registers/x87: ebx %08x/%08x esi %08x/%08x edi %08x/%08x ebp %08x/%08x esp %08x/%08x", regs_w[3], gc_rd32(s + GC_EBX), regs_w[4], gc_rd32(s + GC_ESI), regs_w[5], gc_rd32(s + GC_EDI), regs_w[6], gc_rd32(s + GC_EBP), regs_w[7], gc_rd32(s + GC_ESP)); }
    if (memcmp(stk_w, g + esp0 - 0x7F0u, 0x800)) S.v_stack_diff++;
    if (bad || regbad) S.v_bad++; else S.v_ok++;
    S.t_verify_ns += w_now() - tv0;
    return r;
}

#if !defined(__arm__)
#include <stdlib.h>
static void walk_atexit(void) { char b[900], b2[1500]; if (sa2v_chaowalk_line(b, sizeof b)) fprintf(stderr, "%s\n", b); if (sa2v_chaowalk2_line(b2, sizeof b2)) fprintf(stderr, "%s\n", b2); if (sa2v_nchao_line(b2, sizeof b2)) fprintf(stderr, "%s\n", b2); if (sa2v_nchao_line2(b2, sizeof b2)) fprintf(stderr, "%s\n", b2); }
__attribute__((constructor)) static void walk_env(void) { const char *e = getenv("SA2V_CHAO_WALKER"); if (e) sa2v_chao_walker = atoi(e); e = getenv("SA2V_NE_CHAO"); if (e) sa2v_ne_chao = atoi(e); atexit(walk_atexit); }
#endif

/* ---- chao-dwalk: the display pose 0x56EF80 as C (sa2v_chaodw.c, chao_dw=3 / 4) ----
 * Exactly the position / rotation / scale part of node_fast() applied to the guest matrix stack top, then the cursor bookkeeping of 0x56EF80
 * ([0x1A276A8] += 0x10, [0x1A276C4] = it, [0x1A276B4] += 0x10 when non-zero). Same preconditions and per-call exception check as the tick walker; any
 * decline happens before a write and the caller runs the original. */
int sa2v_chaowalk_pose_disp(void *state, void *memory, uint32_t node) {
    u8 *g = (u8 *)memory; const u8 *s = (const u8 *)state;
    if (s_disabled) return 0;
    if (!k_init(g)) { s_disabled = 1; WLOG("WALK disabled: a constant differs from the expected value"); return 0; }
    if (gc_rd16(s + CW_CWOFF) & 0xF00u) return 0;
    const int relax = (sa2v_ne_chao & 1) && !(sa2v_ne_chao & 4) && sa2v_chao_walker != 6;
    if (!relax && fpc_mode() != 0u) return 0;
    if (!R32(g, G_SSE)) return 0;
    const uint32_t mat = R32(g, G_MSP);
    if (mat < 0x10000u) return 0;
    float M[12]; memcpy(M, g + mat, 48);
    const uint32_t curA = R32(g, G_A8), curB = R32(g, G_B4);
    if (curA < 0x10000u) return 0;
    if (!relax) fpc_clear();
    /* neon26: check exact pose+trig memo (skips kf_pos + kf_rot2 + rot_lerp + 6 cold sin/cos lookups on ~99% of display nodes!) */
    const cw_dmemo_t *dm = &cw_dmemo[cw_dmemo_idx(node)];
    const uint32_t tA = R32(g, G_AC), nA = R32(g, G_B0);
    const uint32_t tB = curB ? R32(g, G_B8) : 0u, nB = curB ? R32(g, G_BC) : 0u, wb = curB ? R32(g, G_C0) : 0u;
    if (__builtin_expect(dm->node == node && dm->curA == curA && dm->curB == curB &&
                         dm->tA == tA && dm->nA == nA && dm->tB == tB && dm->nB == nB &&
                         dm->wb == wb && dm->p0 == R32(g, node + 8) && dm->r0 == R32(g, node + 0x14), 1)) {
        m_translate(M, dm->pos[0], dm->pos[1], dm->pos[2]);
        if (dm->rr[2]) {
            const float s = dm->sc[0], c = dm->sc[1], ns = -s;
            const float a0 = M[0], b0 = M[1], a4 = M[4], b4 = M[5], a8 = M[8], b8 = M[9];
            M[0] = b0 * s + a0 * c; M[1] = b0 * c + a0 * ns;
            M[4] = b4 * s + a4 * c; M[5] = b4 * c + a4 * ns;
            M[8] = b8 * s + a8 * c; M[9] = b8 * c + a8 * ns;
        }
        if (dm->rr[1]) {
            const float s = dm->sc[2], c = dm->sc[3], ns = -s;
            const float a0 = M[0], c0 = M[2], a4 = M[4], c4 = M[6], a8 = M[8], c8 = M[10];
            M[0] = a0 * c + c0 * ns; M[2] = a0 * s + c0 * c;
            M[4] = a4 * c + c4 * ns; M[6] = a4 * s + c4 * c;
            M[8] = a8 * c + c8 * ns; M[10] = a8 * s + c8 * c;
        }
        if (dm->rr[0]) {
            const float s = dm->sc[4], c = dm->sc[5], ns = -s;
            const float b0 = M[1], c0 = M[2], b4 = M[5], c4 = M[6], b8 = M[9], c8 = M[10];
            M[1] = c0 * s + b0 * c; M[2] = c0 * c + b0 * ns;
            M[5] = c4 * s + b4 * c; M[6] = c4 * c + b4 * ns;
            M[9] = c8 * s + b8 * c; M[10] = c8 * c + b8 * ns;
        }
    } else {
        float pos[3], posA[3], posB[3]; int32_t rr[3];
        const uint32_t kp = R32(g, curA);
        const float bx = RF(g, node + 0x38), by = RF(g, node + 0x3C), bz = RF(g, node + 0x40);
        if (!kp) { posA[0] = RF(g, node + 8); posA[1] = RF(g, node + 0xC); posA[2] = RF(g, node + 0x10); }
        else {
            float o[3];
            if (!kf_pos(g, kp, RF(g, G_AC), nA, o)) { if (!relax) fpc_clear(); return 0; }
            posA[0] = bx + o[0]; posA[1] = by + o[1]; posA[2] = bz + o[2];
        }
        if (curB) {
            const uint32_t kq = R32(g, curB);
            if (!kq) { posB[0] = RF(g, node + 8); posB[1] = RF(g, node + 0xC); posB[2] = RF(g, node + 0x10); }
            else {
                float o[3];
                if (!kf_pos(g, kq, RF(g, G_B8), nB, o)) { if (!relax) fpc_clear(); return 0; }
                posB[0] = bx + o[0]; posB[1] = by + o[1]; posB[2] = bz + o[2];
            }
            const float wbf = RF(g, G_C0), a = 1.0f - wbf;
            for (int k = 0; k < 3; k++) pos[k] = wbf * posB[k] + posA[k] * a;
        } else { pos[0] = posA[0]; pos[1] = posA[1]; pos[2] = posA[2]; }
        int32_t ra[3], rb[3];
        const uint32_t kr = R32(g, curA + 4);
        if (!kr) { ra[0] = (int32_t)R32(g, node + 0x14); ra[1] = (int32_t)R32(g, node + 0x18); ra[2] = (int32_t)R32(g, node + 0x1C); }
        else if (!kf_rot2(g, kr, RF(g, G_AC), nA, ra)) { if (!relax) fpc_clear(); return 0; }
        if (curB) {
            const uint32_t kq = R32(g, curB + 4);
            if (!kq) { rb[0] = (int32_t)R32(g, node + 0x14); rb[1] = (int32_t)R32(g, node + 0x18); rb[2] = (int32_t)R32(g, node + 0x1C); }
            else if (!kf_rot2(g, kq, RF(g, G_B8), nB, rb)) { if (!relax) fpc_clear(); return 0; }
            float cd[3] = { deg_i2(ra[0]), deg_i2(ra[1]), deg_i2(ra[2]) }, nd[3] = { deg_i2(rb[0]), deg_i2(rb[1]), deg_i2(rb[2]) };
            if (!rot_lerp(cd, nd, RF(g, G_C0), rr)) { if (!relax) fpc_clear(); return 0; }
        } else { rr[0] = ra[0]; rr[1] = ra[1]; rr[2] = ra[2]; }
        m_translate(M, pos[0], pos[1], pos[2]);
        if (rr[2]) pf_sc(g, rr[2]);
        if (rr[1]) pf_sc(g, rr[1]);
        if (rr[0]) pf_sc(g, rr[0]);
        if (rr[2]) m_rotz(g, M, rr[2]);
        if (rr[1]) m_roty(g, M, rr[1]);
        if (rr[0]) m_rotx(g, M, rr[0]);
    }
    if (!(g[node] & 4u)) {
        const float sx = RF(g, node + 0x20), sy = RF(g, node + 0x24), sz = RF(g, node + 0x28);
        if (relax) {
            M[0] *= sx; M[1] *= sy; M[2] *= sz;
            M[4] *= sx; M[5] *= sy; M[6] *= sz;
            M[8] *= sx; M[9] *= sy; M[10] *= sz;
        } else {
            m_scale(M, sx, sy, sz);
        }
    }
    if (!relax) {
        float acc = 0.0f; for (int i = 0; i < 12; i++) acc += M[i];
        const float chk = acc - acc;
        const uint32_t f = fpc_read(chk);
        if (FPC_BAD(f) || fbits(chk) != 0u) { fpc_clear(); return 0; }
    }
    memcpy(g + mat, M, 48);
    W32(g, G_C4, curA + 0x10u); W32(g, G_A8, curA + 0x10u); if (curB) W32(g, G_B4, curB + 0x10u);
    return 1;
}
