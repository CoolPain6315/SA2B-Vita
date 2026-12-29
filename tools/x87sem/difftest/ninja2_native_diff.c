/* Differential test: native Ninja functions (runtime/native/sa2v_native_ninja2.c, built as native_*) against the
 * translated guest functions (build/x87sem/lift/boot_<va>.sa2v.host.o) on random realistic inputs, at the control
 * words the game uses. Run: tools/x87sem/difftest/ninja2_native_diff.sh [cases per function] */
#include <fenv.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "offsets_host.h"

typedef void *fn_t(void *, uint32_t, void *);
fn_t sub_42ed60, native_42ed60, sub_42ecd0, native_42ecd0, sub_42c2c0, native_42c2c0, sub_426e40, native_426e40;
fn_t sub_426cc0, sub_42e1e0, native_42e1e0, sub_424ff0, native_424ff0;
fn_t sub_42def0, native_42def0, sub_420480, native_420480, sub_424480, native_424480, sub_42aab0, native_42aab0;
fn_t sub_42da00, native_42da00, sub_41fa60, native_41fa60, sub_5fa060, native_5fa060;
fn_t sub_42cad0, native_42cad0;
fn_t sub_41c8a0, native_41c8a0, sub_421240, native_421240, sub_42bdb0, native_42bdb0, sub_41bad0, native_41bad0, sub_488340, native_488340;
fn_t sub_42b400, native_42b400, sub_4926d0, native_4926d0, sub_41f620, native_41f620;
fn_t sub_488630, native_488630;
fn_t sub_48c290, native_48c290;
fn_t sub_47d160, native_47d160;
fn_t sub_48ce40, native_48ce40;
fn_t sub_492970, native_492970;
fn_t sub_41c790, native_41c790, sub_42d500, native_42d500, sub_42e750, native_42e750, sub_41bcf0, native_41bcf0, sub_42d190, native_42d190, sub_42ddf0, native_42ddf0;
volatile uint8_t sa2v_preempt_flag;
volatile uint32_t sa2v_cur_fn;   /* the sampler marker the natives set (defined by the glue in the app) */
void sa2v_preempt(void *s) { (void)s; }
void *__remill_function_return(void *s, uint32_t pc, void *m) { (void)s; (void)pc; return m; }
/* the runtime's version (tools/x87sem/runtime/sa2v_x87_rt.c) */
double __sa2v_round24_wide(double v) {
    double a = v < 0 ? -v : v;
    if (!(a - a == 0) || a == 0) return v;
    double scale = 1;
    for (int i = 0; i < 9 && a >= 0x1p126; i++) { v *= 0x1p-128; a *= 0x1p-128; scale *= 0x1p128; }
    for (int i = 0; i < 9 && a < 0x1p-125; i++) { v *= 0x1p128; a *= 0x1p128; scale *= 0x1p-128; }
    if (!(a >= 0x1p-125 && a < 0x1p126)) return v * scale;
    return (double)(float)v * scale;
}
/* host versions of the fenv shims (tools/x87sem/runtime/sa2v_fenv_shims.c does them on the Vita's FPSCR) */
int sa2_x87_fesetround(int x86) {
    switch (x86) {
    case 0x000: return fesetround(FE_TONEAREST);
    case 0x400: return fesetround(FE_DOWNWARD);
    case 0x800: return fesetround(FE_UPWARD);
    case 0xC00: return fesetround(FE_TOWARDZERO);
    default: return -1;
    }
}
static unsigned host_rc(void) { switch (fegetround()) { case FE_DOWNWARD: return 1; case FE_UPWARD: return 2; case FE_TOWARDZERO: return 3; default: return 0; } }
static double d_rint_rc(double v, unsigned rc) {
    if (!(fabs(v) < 4503599627370496.0)) return v;
    const double t = trunc(v), frac = v - t;
    double r = t;
    if (frac != 0) {
        switch (rc) {
        case 0: { const double af = fabs(frac); if (af > 0.5 || (af == 0.5 && ((int64_t)t & 1))) r = v < 0 ? t - 1 : t + 1; break; }
        case 1: if (frac < 0) r = t - 1; break;
        case 2: if (frac > 0) r = t + 1; break;
        default: break;
        }
    }
    return r == 0 ? copysign(0.0, v) : r;
}
int64_t sa2_df80_to_i64(double v) { double r = d_rint_rc(v, 3); if (!(r >= -9223372036854775808.0 && r < 9223372036854775808.0)) return INT64_MIN; return (int64_t)r; }
int32_t sa2_df80_to_i32(double v) { double r = d_rint_rc(v, 3); if (!(r >= -2147483648.0 && r < 2147483648.0)) return INT32_MIN; return (int32_t)r; }
double sa2_df80_rint(double v) { return d_rint_rc(v, host_rc()); }

#define MEM (48u << 20)   /* the guest globals reach 0x2670588 */

/* 0x42E1E0's callees other than 0x41BCF0 (linked translated) are recording fakes shared by both sides: each logs the
 * CPU state and stack it is called with, does a cdecl `ret` and leaves EAX/ECX/EDX as a hash of its inputs (memcpy
 * 0x7AB860 also copies), so the native must call them exactly as the guest does. */
typedef struct { uint32_t va, r[8], st[4], argmem; uint64_t x87[2]; } call_rec;
/* Signalling NaNs: the x87 quiets one on FLD (FLD/FSTP copies store it with bit 22 set); the translated code does
 * not (tools/x87sem/make_sa2v_x87.py step 3, "fld_quiet_dropped": NaN payload bits only), but where the host
 * compiler keeps the float -> double -> float conversions it comes back quiet anyway, so which side quiets depends
 * on the optimiser (objects rebuilt 2026-10-24 copy it unchanged in 0x42E750; earlier ones quieted it). The natives
 * follow the x87. A dword that is a signalling NaN on one side and the same NaN quieted on the other is counted
 * apart (snan_only), not as a difference. */
static int is_snan32(uint32_t v) { return (v & 0x7FC00000u) == 0x7F800000u && (v & 0x003FFFFFu); }
static uint32_t snan_q(uint32_t v, unsigned *n) { if (is_snan32(v)) { (*n)++; return v | 0x00400000u; } return v; }
static unsigned snan_arg[2];   /* signalling NaNs met in hashed callee argument records, per side */
static call_rec logv[2][256]; static unsigned nlog[2]; static int side; 
static uint32_t greg(uint8_t *s, unsigned o) { uint32_t v; memcpy(&v, s + o, 4); return v; }
static void sreg(uint8_t *s, unsigned o, uint32_t v) { memcpy(s + o, &v, 4); }
static uint32_t fake_common(void *state, uint32_t va, uint8_t *g) {
    uint8_t *s = state;
    const unsigned o[8] = {HOST_EAX, HOST_ECX, HOST_EDX, HOST_EBX, HOST_EBP, HOST_ESI, HOST_EDI, HOST_ESP};
    uint32_t h = va;
    if (nlog[side] < 256) {
        call_rec *c = &logv[side][nlog[side]++];
        c->va = va;
        for (int i = 0; i < 8; i++) { c->r[i] = greg(s, o[i]); h = h * 31 + c->r[i]; }
        for (int i = 0; i < 4; i++) { memcpy(&c->st[i], g + c->r[7] + 4 * i, 4); h = h * 17 + c->st[i]; }
        c->argmem = 0;     /* a hash of the 100h bytes each stack argument points to (records built for the callee),
                            * dword-wise with signalling NaNs hashed as their quiet form (snan_q, see below) */
        for (int a = 1; a < 4; a++) if (c->st[a] < MEM - 0x100) for (int i = 0; i < 0x100; i += 4) {
            uint32_t v; memcpy(&v, g + c->st[a] + i, 4);
            c->argmem = c->argmem * 31 + snan_q(v, &snan_arg[side]);
        }
    }
    sreg(s, HOST_ESP, greg(s, HOST_ESP) + 4);
    sreg(s, HOST_EAX, h ^ 0x1234); sreg(s, HOST_ECX, h * 3); sreg(s, HOST_EDX, h * 5);
    return h;
}
static uint32_t ret740;
/* indirect calls (COM methods): targets 0x00E000n0 pop n argument dwords (callee-cleanup) */
void *__remill_function_call(void *s, uint32_t pc, void *m) {
    fake_common(s, pc, m);
    if ((pc & 0xFFFFFF0Fu) == 0x00E00000u) sreg(s, HOST_ESP, greg(s, HOST_ESP) + 4 * ((pc >> 4) & 15));
    return m;
}
#define FAKE(va) void *sub_##va(void *s, uint32_t pc, void *m) { (void)pc; fake_common(s, 0x##va, m); return m; }
FAKE(7a7e65) FAKE(420510) FAKE(42a870) FAKE(42b5a0) FAKE(495eb0) FAKE(495ff0) FAKE(496160) FAKE(496310) FAKE(41be30) FAKE(41b930) FAKE(4243f0) FAKE(41b1f0) FAKE(5f8fd0) FAKE(601f90) FAKE(42d270) FAKE(42cf30) FAKE(41c070)
#ifndef T42CAD0
FAKE(42cad0)
#endif
#ifdef T42CAD0
/* 0x42CAD0's callees (the strip drawers too: random chunk data would send the real ones through garbage) */
FAKE(42c4d0) FAKE(42c5b0) FAKE(42c3f0) FAKE(42c730) FAKE(42ca20) FAKE(56e4d0) FAKE(42f0b0) FAKE(42c660)
FAKE(41fc30) FAKE(42e910) FAKE(41fca0) FAKE(42f2b0) FAKE(56e470) FAKE(42f3c0) FAKE(42e750) FAKE(42e1e0)
void *sub_424480(void *s, uint32_t pc, void *m) { (void)pc; fake_common(s, 0x424480, m); sreg(s, HOST_ESP, greg(s, HOST_ESP) + 4); return m; }   /* ret 4 */
#endif
void *sub_41c740(void *s, uint32_t pc, void *m) { (void)pc; fake_common(s, 0x41c740, m); sreg(s, HOST_EAX, ret740); return m; }
void *sub_4241e0(void *s, uint32_t pc, void *m) { (void)pc; fake_common(s, 0x4241e0, m); sreg(s, HOST_ESP, greg(s, HOST_ESP) + 0x18); return m; }   /* stdcall, 6 dwords */
static uint32_t ret46f[2];   /* 0x46F610 fake: the object it returns, alternating between two choices */
void *sub_46f610(void *s, uint32_t pc, void *m) { (void)pc; fake_common(s, 0x46f610, m); sreg(s, HOST_EAX, ret46f[nlog[side] & 1]); return m; }
/* x87-taking CRT math fakes (0x42CAD0-free binary only): they log ST0/ST1, pop what the real routine pops and push a
 * deterministic result, so the native must hand over and take back the x87 values exactly as the guest does */
static unsigned x87_top(uint8_t *s) { uint16_t w; memcpy(&w, s + HOST_FPU_SW, 2); return (w >> 11) & 7; }
static double x87_get(uint8_t *s, unsigned i) { double v; memcpy(&v, s + HOST_ST0 + HOST_ST_STRIDE * ((x87_top(s) + i) & 7), 8); return v; }
static void x87_settop(uint8_t *s, unsigned t) { uint16_t w; memcpy(&w, s + HOST_FPU_SW, 2); w = (uint16_t)((w & ~0x3800u) | ((t & 7) << 11)); memcpy(s + HOST_FPU_SW, &w, 2); }
static void x87_fake(void *s, uint32_t va, void *m, unsigned in, unsigned outn, double (*f)(double, double)) {
    uint8_t *st = s; const double a = x87_get(st, 0), b = in > 1 ? x87_get(st, 1) : 0;
    fake_common(s, va, m);
    if (nlog[side] && nlog[side] <= 256) { call_rec *c = &logv[side][nlog[side] - 1]; memcpy(&c->x87[0], &a, 8); if (in > 1) memcpy(&c->x87[1], &b, 8); }
    unsigned t = (x87_top(st) + in) & 7;
    if (outn) { t = (t + 7) & 7; const double r = f(a, b); memcpy(st + HOST_ST0 + HOST_ST_STRIDE * t, &r, 8); }
    x87_settop(st, t);
}
static double f_sqrt(double a, double b) { (void)b; return sqrt(fabs(a)); }
static double f_atan2(double a, double b) { return atan2(b, a); }
static double f_asin(double a, double b) { (void)b; return asin(a < -1 ? -1 : a > 1 ? 1 : a); }
#ifdef REAL_CISQRT   /* _CIsqrt linked translated (0x8290A0 and its CRT helpers): the natives take its direct path
                      * inline (sa2v_native_sqrt.h), so both sides must run the real routine; only the CRT's error
                      * handler is a recording fake */
void *sub_82c1b7(void *s, uint32_t pc, void *m) { (void)pc; fake_common(s, 0x82c1b7, m); return m; }
/* the x87 runtime pieces the translated _CIsqrt helpers need (host versions, as in math_native_diff.c) */
static int fe_from_x86(int x) { return (x & 1 ? FE_INVALID : 0) | (x & 4 ? FE_DIVBYZERO : 0) | (x & 8 ? FE_OVERFLOW : 0) | (x & 16 ? FE_UNDERFLOW : 0) | (x & 32 ? FE_INEXACT : 0); }
static int fe_to_x86(int f) { return (f & FE_INVALID ? 1 : 0) | (f & FE_DIVBYZERO ? 4 : 0) | (f & FE_OVERFLOW ? 8 : 0) | (f & FE_UNDERFLOW ? 16 : 0) | (f & FE_INEXACT ? 32 : 0); }
int sa2_x87_fetestexcept(int x86) { return fe_to_x86(fetestexcept(fe_from_x86(x86))); }
int sa2_x87_feraiseexcept(int x86) { return feraiseexcept(fe_from_x86(x86)); }
void *__remill_read_memory_f80_dbl(void *m, uint32_t a, uint8_t *out) {
    long double ld = 0; memcpy(&ld, (uint8_t *)m + a, 10);
    double d = (double)ld; memset(out, 0, 16); memcpy(out, &d, 8); return m;
}
#else
void *sub_8290a0(void *s, uint32_t pc, void *m) { (void)pc; x87_fake(s, 0x8290a0, m, 1, 1, f_sqrt); return m; }
#endif
void *sub_859b6a(void *s, uint32_t pc, void *m) { (void)pc; x87_fake(s, 0x859b6a, m, 2, 1, f_atan2); return m; }
void *sub_86bc80(void *s, uint32_t pc, void *m) { (void)pc; x87_fake(s, 0x86bc80, m, 1, 1, f_asin); return m; }
void *sub_7acde0(void *s, uint32_t pc, void *m) {   /* memset (cdecl): the fake does the fill */
    (void)pc; uint8_t *g = m; const uint32_t esp = greg(s, HOST_ESP);
    uint32_t d, v, n; memcpy(&d, g + esp + 4, 4); memcpy(&v, g + esp + 8, 4); memcpy(&n, g + esp + 12, 4);
    fake_common(s, 0x7acde0, m);
    if (n <= 0x1000 && d < MEM - 0x1000) memset(g + d, (int)(v & 0xFF), n);
    sreg(s, HOST_EAX, d);
    return m;
}
static double f_acos(double a, double b) { (void)b; return acos(a < -1 ? -1 : a > 1 ? 1 : a); }
void *sub_86bf10(void *s, uint32_t pc, void *m) { (void)pc; x87_fake(s, 0x86bf10, m, 1, 1, f_acos); return m; }
void *sub_7a62f0(void *s, uint32_t pc, void *m) {   /* memcpy (cdecl): the fake does the copy */
    (void)pc; uint8_t *g = m; const uint32_t esp = greg(s, HOST_ESP);
    uint32_t d, a, n; memcpy(&d, g + esp + 4, 4); memcpy(&a, g + esp + 8, 4); memcpy(&n, g + esp + 12, 4);
    fake_common(s, 0x7a62f0, m);
    if (n <= 0x1000 && d < MEM - 0x1000 && a < MEM - 0x1000) memmove(g + d, g + a, n);
    sreg(s, HOST_EAX, d);
    return m;
}
void *sub_424350(void *s, uint32_t pc, void *m) { (void)pc; fake_common(s, 0x424350, m); sreg(s, HOST_ESP, greg(s, HOST_ESP) + 4); return m; }   /* stdcall, ret 4 */
void *sub_41c620(void *s, uint32_t pc, void *m) { (void)pc; fake_common(s, 0x41c620, m); return m; }
void *sub_7ab860(void *s, uint32_t pc, void *m) {
    (void)pc; uint8_t *g = m; const uint32_t esp = greg(s, HOST_ESP);
    uint32_t d, a, n; memcpy(&d, g + esp + 4, 4); memcpy(&a, g + esp + 8, 4); memcpy(&n, g + esp + 12, 4);
    fake_common(s, 0x7ab860, m);
    if (n <= 0x1000 && d < MEM - 0x1000 && a < MEM - 0x1000) memmove(g + d, g + a, n);
    sreg(s, HOST_EAX, d);
    return m;
}
static uint8_t *g1, *g2;
static uint8_t s1[4096], s2[4096];
static uint32_t rng = 777;
static uint32_t rnd(void) { rng = rng * 1664525u + 1013904223u; return rng >> 8; }
static uint32_t rnd32(void) { return (rnd() << 16) ^ rnd(); }
static float fr(float lo, float hi) { return lo + (hi - lo) * (float)(rnd() & 0xFFFFF) / 1048575.0f; }
/* write to both guest images */
static void put32(uint32_t a, uint32_t v) { memcpy(g1 + a, &v, 4); memcpy(g2 + a, &v, 4); }
static void putf(uint32_t a, float v) { uint32_t u; memcpy(&u, &v, 4); put32(a, u); }
static void reg(unsigned off, uint32_t v) { memcpy(s1 + off, &v, 4); memcpy(s2 + off, &v, 4); }

/* compared regions */
static struct { uint32_t a, n; } rg[12]; static int nrg;
static void region(uint32_t a, uint32_t n) { rg[nrg].a = a; rg[nrg].n = n; nrg++; }
static uint8_t snap[12][0x5000];

static const uint32_t MAT = 0x00800000u, MAT2 = 0x00810000u, MAT3 = 0x00820000u, SRC = 0x00900000u, DST = 0x00A00000u,
                      ST = 0x00B00000u, OUT = 0x00C00000u, E = 0x00F00000u;

static void rand_matrix(uint32_t a) { for (int i = 0; i < 12; i++) putf(a + 4 * i, fr(-2.0f, 2.0f) * (i % 4 == 3 ? 50.0f : 1.0f)); }
static void fill_random(uint32_t a, uint32_t n) { for (uint32_t i = 0; i < n; i += 4) put32(a + i, rnd32()); }
static void fill_floats(uint32_t a, uint32_t n, float lo, float hi) { for (uint32_t i = 0; i < n; i += 4) putf(a + i, fr(lo, hi)); }

/* the std::map at 0x1AF1860 that 0x41C790 searches: nodes {left, parent, right, key, list proxy (10h), list head
 * (24h), stamp (2Ch), nil byte (31h)}, each with a std::list of 0..4 nodes; sometimes broken so the checked-iterator
 * failure calls (0x7A7E65) happen too. Returns a key that is in the map (or 0). */
#define MAPR 0x00D00000u
static uint32_t g_map = 0x01AF1860u;      /* which map build_map fills */
static uint32_t build_map(uint32_t want) {
    const uint32_t H = MAPR, PROXY = MAPR + 0x100, n = rnd() % 12;
    fill_random(MAPR, 0x4000);
    put32(H, H); put32(H + 4, H); put32(H + 8, H); put32(H + 0x2C, rnd32()); put32(H + 0x30, 0x0100u << 8);  /* nil */
    g1[H + 0x31] = g2[H + 0x31] = 1;
    put32(g_map, PROXY); put32(PROXY, g_map); put32(PROXY + 4, MAPR + 0x180); put32(g_map + 0x18, H);
    put32(0x01A5578Cu, rnd32());
    uint32_t root = H, have = 0;
    for (uint32_t i = 0; i < n; i++) {
        const uint32_t N = MAPR + 0x200 + i * 0x200, key = (i == 0 && want) ? want : (rnd() & 1 ? 0x00900000u + 2 * (rnd() % 64) : rnd32());
        put32(N, H); put32(N + 8, H); put32(N + 0x0C, key); g1[N + 0x31] = g2[N + 0x31] = 0;
        const uint32_t LP = N + 0x40, LC = N + 0x50, LH = N + 0x80;
        put32(N + 0x10, LP); put32(LP, LC); put32(LP + 4, LC + 4); put32(LC + 0x14, LH); put32(N + 0x24, LH);
        const uint32_t ln = rnd() % 5;
        uint32_t prev = LH;
        for (uint32_t k = 0; k < ln; k++) { const uint32_t L = N + 0x100 + k * 0x20; put32(prev, L); prev = L; }
        put32(prev, LH);
        if (rnd() % 24 == 0) put32(N + 0x10, rnd() & 1 ? 0 : LP + 4);           /* broken list proxy */
        if (root == H) { root = N; put32(H + 4, N); put32(N + 4, H); }
        else {
            uint32_t p = root;
            for (;;) {
                uint32_t pk; memcpy(&pk, g1 + p + 0x0C, 4);
                const uint32_t side_off = key < pk ? 0 : 8;
                uint32_t c; memcpy(&c, g1 + p + side_off, 4);
                if (c == H) { put32(p + side_off, N); put32(N + 4, p); break; }
                p = c;
            }
        }
        if (i == 0) have = key;
    }
    if (rnd() % 24 == 0) put32(g_map, rnd() & 1 ? 0 : PROXY + 4);           /* broken map proxy */
    return have;
}

/* sets up one case of function f; returns the guest pc */
/* FN_STRESS=1 (fastnat, runtime/native/sa2v_fastnat.h): case 29 with up to 48 polygons and values aimed at the float scan's
 * conditions: exact zeros / -0, coordinates equal to the probe's, collinear and near-collinear edges (cross products 0 or
 * tiny), magnitudes at and beyond the 2^-30 / 2^30 window, denormals, NaN / inf, odd r, a probe inside the frame slots. */
static int fn_stress = -1;
static float fn_special(float base) {
    switch (rnd() % 16) {
    case 0: return 0.0f;
    case 1: return -0.0f;
    case 2: return base;                                      /* equal to the probe coordinate */
    case 3: return ldexpf(fr(0.5f, 1.0f), -30 - (int)(rnd() % 3));   /* around 2^-30 */
    case 4: return ldexpf(fr(-1.0f, 1.0f), 29 + (int)(rnd() % 3));   /* around 2^30 */
    case 5: { const uint32_t u = rnd() & 0x7FFFFF; float f; memcpy(&f, &u, 4); return f; }   /* denormal */
    case 6: return rnd() % 2 ? INFINITY : NAN;
    case 7: return base + ldexpf(1.0f, -20 - (int)(rnd() % 6));     /* a few ulps away */
    default: return base + fr(-30.0f, 30.0f) * (rnd() % 2 ? 1.0f : 0.05f);
    }
}
static uint32_t fn_stress_48c290(uint32_t P, uint32_t N, uint32_t PL) {
    (void)N;
    uint32_t PP = P;
    if (rnd() % 16 == 0) { PP = E - 0x48 + 4 * (rnd() % 12); reg(HOST_EDI, PP); for (int c = 0; c < 3; c++) putf(PP + 4 * c, fr(-50.0f, 50.0f)); }
    float pv[3];
    for (int c = 0; c < 3; c++) { if (rnd() % 8 == 0) putf(PP + 4 * c, fn_special(0.0f)); memcpy(&pv[c], g1 + PP + 4 * c, 4); }
    const uint32_t np = 1 + rnd() % 48;
    put32(0x01A5A400u, N); put32(N, 0); put32(N + 0x10, PL);
    { uint32_t id; memcpy(&id, s1 + HOST_ECX, 4); put32(N + 8, id); }
    for (uint32_t i = 0; i < np; i++) {
        const uint32_t q = PL + 0x40 * i;
        put32(q, i + 1 < np ? q + 0x40 : 0);
        const int mode = rnd() % 6;
        float v[9];
        for (int c = 0; c < 9; c++) v[c] = pv[c % 3] + fr(-20.0f, 20.0f);
        if (mode == 1) for (int c = 0; c < 9; c++) if (rnd() % 3 == 0) v[c] = fn_special(pv[c % 3]);
        if (mode == 2) { const float t = (float)(rnd() % 5) * 0.25f; for (int c = 0; c < 3; c++) v[3 + c] = v[c] + t * (v[6 + c] - v[c]); }   /* collinear */
        if (mode == 3) { for (int c = 0; c < 3; c++) v[3 + c] = v[c] + 0.5f * (v[6 + c] - v[c]) + ldexpf(1.0f, -18 - (int)(rnd() % 8)); }   /* near-collinear */
        if (mode == 4) { v[0] = pv[0]; v[2] = pv[2]; if (rnd() % 2) { v[3] = pv[0]; v[5] = pv[2]; } }   /* probe on a vertex / edge */
        if (mode == 5) for (int c = 0; c < 9; c++) v[c] = pv[c % 3] + fr(-1.0f, 1.0f) * ldexpf(1.0f, -(int)(rnd() % 24));
        for (int c = 0; c < 9; c++) putf(q + 0x18 + 4 * c, v[c]);
    }
    switch (rnd() % 12) {
    case 0: put32(0x905B90, 0); break;
    case 1: put32(0x905B90, 0x7F800000u); break;
    case 2: put32(0x905B90, 0x7FC00000u); break;
    case 3: putf(0x905B90, -1.0f); break;
    case 4: putf(0x905B90, ldexpf(1.0f, -40)); break;
    case 5: putf(0x905B90, fr(0.0f, 30.0f)); break;
    default: putf(0x905B90, fr(10.0f, 2000.0f)); break;
    }
    return PP;
}
static uint32_t setup(int f) {
    nrg = 0;
    memset(s1, 0, sizeof s1);
    reg(HOST_ESP, E); put32(E, 0x401000);
    reg(HOST_EBX, rnd32()); reg(HOST_EBP, rnd32()); reg(HOST_ESI, rnd32()); reg(HOST_EDI, rnd32());
    reg(HOST_EDX, rnd32()); reg(HOST_ECX, rnd32());
    fill_floats(E - 0x40, 0x40, -100.0f, 100.0f);     /* stale frame temporaries */
    fill_random(E + 4, 0x20);
    switch (f) {
    case 0: {   /* 0x42ED60 */
        const uint32_t n = rnd() % 41 - (rnd() % 8 == 0);          /* -1 .. 40 */
        rand_matrix(MAT); put32(0x01A557FCu, MAT);
        for (uint32_t i = 0; i < 40; i++) {
            fill_floats(SRC + 0x1C * i, 0x18, -100.0f, 100.0f);
            const uint32_t w = rnd() % 4 ? rnd() % 256 : rnd() & 0xFFFF;
            put32(SRC + 0x1C * i + 0x18, w << 16 | (rnd() % 40));
        }
        fill_floats(DST, 41 * 32, -100.0f, 100.0f);
        put32(ST, DST); put32(ST + 4, SRC); put32(ST + 8, n);
        reg(HOST_EAX, ST); reg(HOST_EBX, rnd() % 4); put32(E + 4, rnd() & 1);
        if (rnd() % 4 == 0) for (int i = 1; i <= 6; i++) put32(E - 4 * i, rnd() & 1 ? rnd() % 0x00800000u : 0x00A00000u + rnd() % 0x1000);   /* denormal garbage */
        region(DST, 41 * 32); region(E - 0x1C, 0x24);
        return 0x42ed60;
    }
    case 1: {   /* 0x42ECD0 */
        const uint32_t n = rnd() % 41 - (rnd() % 8 == 0);
        rand_matrix(MAT); put32(0x01A557FCu, MAT);
        fill_floats(SRC, 40 * 16, -100.0f, 100.0f);
        fill_random(DST, 41 * 32);
        put32(ST, DST); put32(ST + 4, SRC); put32(ST + 8, n);
        reg(HOST_EAX, ST); reg(HOST_EBX, rnd() & 1 ? 0 : rnd32() | 1);
        region(DST, 41 * 32); region(E, 0x24);
        return 0x42ecd0;
    }
    case 2: {   /* 0x42C2C0 */
        const uint32_t n = rnd() % 41, stride = 4 * (1 + rnd() % 6);
        const int big = rnd() % 4 == 0;                              /* keys at or above 2^31 */
        uint32_t k = big ? 0x80000000u - rnd() % 64 : rnd() % 20;
        const int flat = rnd() % 8 == 0;                             /* equal keys: zero spans */
        for (uint32_t i = 0; i < 41; i++) { fill_random(SRC + stride * i, stride); put32(SRC + stride * i, k); k += flat ? rnd() % 2 : 1 + rnd() % 50; }
        const uint32_t k0 = big ? 0x80000000u - 64 : 0;
        float t;
        switch (rnd() % 8) {
        case 0: t = fr(-50.0f, 0.0f); break;
        case 1: t = (float)(k0 + rnd() % 2200); break;                /* exact frames */
        case 2: t = fr(0, 1e-30f); break;
        case 3: t = rnd() & 1 ? 1e20f : -1e20f; break;
        case 4: t = (rnd() & 1 ? 1.0f : -1.0f) * fr(0, 1e-38f); break;
        default: t = (float)k0 + fr(0.0f, 2200.0f); break;
        }
        put32(E + 4, n); putf(E + 8, t); put32(E + 0x0C, OUT); put32(E + 0x10, OUT + 4); put32(E + 0x14, OUT + 8);
        fill_random(OUT, 16);
        reg(HOST_ESI, SRC); reg(HOST_EDI, stride); reg(HOST_EAX, rnd32());
        region(OUT, 16); region(E, 0x24);
        return 0x42c2c0;
    }
    case 4: {   /* 0x42E1E0 */
        const uint32_t VB = DST, BUF = 0x01000000u, FMT1 = 0x00B10000u, FMT2 = 0x00B20000u;
        fill_floats(VB, 40 * 32, -100.0f, 100.0f);
        fill_random(BUF - 0x400, 0x4800);
        const uint32_t ns = 1 + rnd() % 5;
        uint32_t a = SRC;
        for (uint32_t i = 0; i < ns; i++) {
            const int32_t c = (int32_t)(1 + rnd() % 12) * (rnd() & 1 ? -1 : 1);
            put32(a, (uint32_t)c & 0xFFFF); a += 2;
            for (int32_t k = 0; k < (c < 0 ? -c : c); k++) {
                const uint32_t uv = rnd32();
                put32(a, (rnd() % 40) | uv << 16); put32(a + 4, uv >> 16 | rnd() << 16); a += 6;
            }
        }
        put32(E + 4, VB); put32(E + 8, ns | (rnd32() << 14));
        put32(FMT1 + 0x24, 0x20); put32(FMT2 + 0x24, rnd() & 1 ? 0x20 : 0x18);
        put32(0x0174F80Cu, FMT1); put32(0x0174F810u, FMT2); put32(0x0174F7E8u, rnd32());
        put32(0x01933EF8u, BUF); put32(0x01933F0Cu, 0x100 + 4 * (rnd() % 16)); put32(0x01933F04u, rnd() % 6);
        put32(0x01933F10u, rnd() % 3 ? 0x80 + 4 * (rnd() % 16) : 0);
        for (uint32_t o = 0x01933EFCu; o < 0x01933F18u; o += 4) if (o != 0x01933F04u && o != 0x01933F0Cu && o != 0x01933F10u) put32(o, rnd32());
        g1[0x01A5570Au] = g2[0x01A5570Au] = rnd() % 4 != 0;
        build_map(rnd() % 3 == 0 ? SRC : 0);
        reg(HOST_EAX, SRC); reg(HOST_EBX, rnd() % 3 == 0 ? 0 : (rnd() & 1 ? 1 : rnd32()));
        region(BUF - 0x400, 0x4800); region(0x01933EF8u, 0x20); region(0x0174F7E8u, 4); region(MAPR, 0x4000); region(E, 0x10);
        return 0x42e1e0;
    }
    case 5: {   /* 0x424FF0 njInvertMatrix */
        const uint32_t IN = MAT, OUTM = rnd() % 4 == 0 ? MAT : MAT2;
        rand_matrix(IN); fill_random(MAT2, 64); fill_random(0x01AF1A50u, 64);
        switch (rnd() % 6) {
        case 0: fill_floats(IN + 48, 16, -2.0f, 2.0f); break;                        /* a full 4x4 */
        case 1: for (int i = 0; i < 4; i++) putf(IN + 4 * i, 0.0f); /* fall through: singular */
        case 2: for (int i = 0; i < 4; i++) putf(IN + 16 + 4 * i, 0.0f); putf(IN + 48, 0); putf(IN + 52, 0); putf(IN + 56, 0); putf(IN + 60, 1.0f); break;
        case 3: { const float k = fr(0.01f, 0.04f); for (int i = 0; i < 16; i++) putf(IN + 4 * i, fr(-1.0f, 1.0f) * k); break; }   /* det near 2^-23 */
        default: putf(IN + 48, 0); putf(IN + 52, 0); putf(IN + 56, 0); putf(IN + 60, 1.0f); break;
        }
        reg(HOST_ECX, IN); reg(HOST_EBX, OUTM);
        region(MAT2, 64); region(MAT, 64); region(E, 0x24);
        return 0x424ff0;
    }
    case 6: {   /* 0x42E750 */
        const uint32_t VB = DST, BUF = 0x01000000u, FMT1 = 0x00B10000u, FMT2 = 0x00B20000u;
        fill_floats(VB, 40 * 32, -100.0f, 100.0f);
        for (int i = 0; i < 40; i++) if (rnd() % 16 == 0) put32(VB + 32 * i + 4 * (rnd() % 3), rnd() & 1 ? 0x7F800001u | (rnd() & 0x3FFFFF) : 0xFFC00123u);   /* NaNs */
        fill_random(BUF - 0x400, 0x4800);
        const uint32_t ns = 1 + rnd() % 5, skip = rnd() % 4;
        uint32_t a = SRC;
        for (uint32_t i = 0; i < ns; i++) {
            const int32_t c = (int32_t)(1 + rnd() % 12) * (rnd() & 1 ? -1 : 1);
            put32(a, (uint32_t)c & 0xFFFF); a += 2;
            for (int32_t k = 0; k < (c < 0 ? -c : c); k++) {
                const uint32_t uv = rnd32();
                put32(a, (rnd() % 40) | uv << 16); put32(a + 4, uv >> 16 | rnd() << 16);
                for (uint32_t j = 0; j < skip; j++) put32(a + 6 + 2 * j, rnd32());
                a += 6 + 2 * skip;
            }
        }
        put32(E + 4, VB); put32(E + 8, ns | skip << 14 | (rnd32() << 16));
        put32(FMT1 + 0x24, 0x20); put32(FMT2 + 0x24, rnd() & 1 ? 0x20 : 0x18);
        put32(0x0174F800u, FMT1); put32(0x0174F804u, FMT2); put32(0x0174F7E8u, rnd32());
        put32(0x01933EF8u, BUF); put32(0x01933F0Cu, 0x100 + 4 * (rnd() % 16)); put32(0x01933F04u, rnd() % 6);
        put32(0x01933F10u, rnd() % 3 ? 0x80 + 4 * (rnd() % 16) : 0);
        for (uint32_t o = 0x01933EFCu; o < 0x01933F18u; o += 4) if (o != 0x01933F04u && o != 0x01933F0Cu && o != 0x01933F10u) put32(o, rnd32());
        g1[0x01A5570Au] = g2[0x01A5570Au] = rnd() % 4 != 0;
        build_map(rnd() % 3 == 0 ? SRC : 0);
        reg(HOST_ECX, SRC); reg(HOST_EBX, rnd() % 3 == 0 ? 0 : (rnd() & 1 ? 1 : rnd32()));
        region(BUF - 0x400, 0x4800); region(0x01933EF8u, 0x20); region(0x0174F7E8u, 4); region(MAPR, 0x4000); region(E, 0x10);
        return 0x42e750;
    }
    case 7: {   /* 0x41BCF0 */
        const uint32_t BUF = 0x01000000u, FMT = 0x00B10000u;
        fill_random(BUF - 0x400, 0x1000);
        put32(FMT + 0x24, rnd() & 1 ? 0x20 : 0x18); put32(0x0174F7E8u, FMT);
        put32(0x01933EF8u, BUF); put32(0x01933F0Cu, 0x100 + 4 * (rnd() % 64));
        put32(0x01933F04u, rnd() % 4 == 0 ? 0 : rnd() % 9);
        for (uint32_t o = 0x01933EFCu; o < 0x01933F18u; o += 4) if (o != 0x01933F04u && o != 0x01933F0Cu) put32(o, rnd32());
        const int32_t c = (int32_t)(rnd() % 30) - 15;
        reg(HOST_EAX, (rnd() & 1 ? rnd32() << 16 : 0) | ((uint32_t)c & 0xFFFF));
        region(BUF - 0x400, 0x1000); region(0x01933EF8u, 0x20); region(E, 0x10);
        return 0x41bcf0;
    }
    case 8: {   /* 0x42D190 */
        rand_matrix(MAT); put32(0x01A557FCu, MAT);
        fill_floats(DST, 64 * 32, -100.0f, 100.0f);
        put32(0x019346DCu, rnd32());
        uint32_t a = SRC;
        const uint32_t nch = rnd() % 5, flag = rnd() & 1 ? 0 : 1 + rnd() % 3;
        /* with flag 0, 0x42ED60 (type 2Ch) copies and then scales its frame temporaries, which hold whatever earlier
         * callees left in the dead stack below this frame (the guest's own undefined behaviour; natives do not
         * reproduce dead stack). That mode is tested on its own above; here it gets the transform flag only. */
        static const uint8_t types[6] = {0x29, 0x2C, 0x2A, 0x23, 0x10, 0x2C};
        for (uint32_t i = 0; i < nch; i++) {
            uint8_t t = types[rnd() % 6];
            if (t == 0x2C && flag == 0) t = 0x29;
            const uint32_t c = rnd() % 41 - (rnd() % 16 == 0), first = rnd() % 24, n = c > 40 ? 0 : c;
            const uint32_t stride = t == 0x29 ? 0x18 : t == 0x23 ? 0x10 : 0x1C;
            const uint32_t len = 1 + n * stride / 4;
            put32(a, t | (rnd() % 4) << 8 | (rnd() & 1) << 15 | len << 16); put32(a + 4, first | c << 16);
            for (uint32_t k = 0; k < n; k++) {
                const uint32_t d = a + 8 + k * stride;
                fill_floats(d, stride, -100.0f, 100.0f);
                if (t == 0x2C) put32(d + 0x18, (rnd() % 256) << 16 | (rnd() % 40));
                if (t == 0x2A) putf(d + 0x18, fr(-300.0f, 300.0f));
                if (t == 0x23) put32(d + 0x0C, rnd32());
            }
            a += 4 + 4 * len;
        }
        put32(a, 0xFFu | rnd32() << 8);
        fill_floats(E - 0x80, 0x80, -100.0f, 100.0f);
        reg(HOST_EAX, SRC); put32(E + 4, DST); put32(E + 8, flag);
        region(DST, 64 * 32 + 32); region(0x019346DCu, 4); region(E, 0x10);
        return 0x42d190;
    }
    case 9: {   /* 0x42DDF0 */
        const uint32_t n = rnd() % 41;
        uint32_t k = rnd() % 4 == 0 ? 0x80000000u - rnd() % 64 : rnd() % 20;
        const uint32_t k0 = k;
        for (uint32_t i = 0; i < 41; i++) { put32(SRC + 16 * i, k); fill_floats(SRC + 16 * i + 4, 12, -100.0f, 100.0f); k += rnd() % 8 == 0 ? 0 : 1 + rnd() % 50; }
        float t;
        switch (rnd() % 6) {
        case 0: t = fr(-50.0f, 0.0f); break;
        case 1: t = (float)(k0 + rnd() % 2200); break;
        case 2: t = 0x7F800001u == 0 ? 0 : 1e20f; break;
        default: t = (float)k0 + fr(0.0f, 2200.0f); break;
        }
        put32(E + 4, SRC); put32(E + 8, n); putf(E + 0x0C, t); put32(E + 0x10, OUT);
        if (rnd() % 16 == 0) put32(E + 0x0C, 0x7F800001u | (rnd() & 0x3FFFFF));     /* signalling NaN time */
        fill_random(OUT, 16);
        region(OUT, 16); region(E, 0x14);
        return 0x42ddf0;
    }
    case 12: {  /* 0x42DEF0 */
        const uint32_t n = rnd() % 41;
        uint32_t k = rnd() % 4 == 0 ? 0x80000000u - rnd() % 64 : rnd() % 20;
        const uint32_t k0 = k;
        for (uint32_t i = 0; i < 41; i++) { put32(SRC + 8 * i, k); put32(SRC + 8 * i + 4, rnd() & 1 ? (uint32_t)((int32_t)(rnd() % 60000) - 30000) : rnd32()); k += rnd() % 8 == 0 ? 0 : 1 + rnd() % 50; }
        float t;
        switch (rnd() % 6) {
        case 0: t = fr(-50.0f, 0.0f); break;
        case 1: t = (float)(k0 + rnd() % 2200); break;
        case 2: t = 1e20f; break;
        default: t = (float)k0 + fr(0.0f, 2200.0f); break;
        }
        put32(E + 4, SRC); put32(E + 8, n); putf(E + 0x0C, t); put32(E + 0x10, OUT);
        put32(0x01D19BA4u, rnd() & 1);
        fill_random(OUT, 16);
        region(OUT, 16); region(E, 0x14);
        return 0x42def0;
    }
    case 13: {  /* 0x420480 */
        const uint32_t OBJ = 0x00B60000u, VT = 0x00B60100u;
        put32(0x01A557C0u, OBJ); put32(OBJ, VT); put32(VT + 0x5C, 0x00E00020u);
        for (int i = 0; i < 10; i++) { put32(0x0174BBF0u + 8 * i, rnd() % 16); put32(0x0174BBF4u + 8 * i, rnd32()); }
        reg(HOST_ESI, rnd() % 24); reg(HOST_EDI, rnd() % 24);
        put32(E + 4, rnd() % 3);
        region(0x0174BBF0u, 80); region(E, 0x10);
        return 0x420480;
    }
    case 14: {  /* 0x424480 */
        const uint32_t OBJ = 0x00B60000u, VT = 0x00B60100u, BLK = 0x00B70000u;
        put32(0x01A557C0u, OBJ); put32(OBJ, VT); put32(VT + 0xF0, 0x00E00030u); put32(VT + 0xF8, 0x00E00040u);
        put32(0x01A557BCu, BLK); fill_random(BLK + 0x3E8, 0x200);
        fill_floats(MAT, 64, -100.0f, 100.0f);
        reg(HOST_EDX, MAT); reg(HOST_EBX, rnd() & 1 ? 0 : rnd() % 8);
        put32(E + 4, rnd() & 1 ? rnd32() : rnd() % 1000);
        region(BLK + 0x3E8, 0x200); region(E, 0x10);
        return 0x424480;
    }
    case 15: {  /* 0x42AAB0 */
        reg(HOST_ECX, rnd32());
        region(E, 4);
        return 0x42aab0;
    }
    case 16: {  /* 0x42DA00 */
        for (int i = 0; i < 4; i++) {
            const uint32_t k = rnd() % 10;
            const float v = k == 0 ? 1.0f : k == 1 ? 0.0f : k == 2 ? -0.0f : k < 6 ? (float)(rnd() % 256) / 255.0f : fr(-0.5f, 1.5f);
            putf(MAT + 4 * i, v);
            if (k == 3) put32(MAT + 4 * i, rnd() & 1 ? 0x7F800001u | (rnd() & 0x3FFFFF) : 0xFFC00000u | rnd() % 99);
            if (k == 5) { const float q = (float)(1 + rnd() % 255) / 255.0f; uint32_t b; memcpy(&b, &q, 4); put32(MAT + 4 * i, b - 1 - rnd() % 2); }   /* products just below an integer */
        }
        fill_random(OUT, 8);
        reg(HOST_ECX, MAT); reg(HOST_EDX, OUT + rnd() % 4);
        region(MAT, 16); region(OUT, 8); region(E, 4);
        return 0x42da00;
    }
    case 17: {  /* 0x41FA60 */
        const uint32_t OBJ = 0x00B60000u, VT = 0x00B60100u, BLK = 0x00B70000u, TEX = 0x00B80000u;
        put32(0x01A557C0u, OBJ); put32(OBJ, VT); put32(VT + 0xEC, 0x00E00040u);
        put32(0x01A557BCu, BLK); fill_random(BLK + 0x600, 0x60);
        for (int i = 0; i < 3; i++) { put32(0x0174BC40u + 8 * i, rnd() % 6); put32(0x0174BC44u + 8 * i, rnd32()); }
        for (int i = 0; i < 6; i++) { put32(0x0174BC58u + 8 * i, rnd() % 10); put32(0x0174BC5Cu + 8 * i, rnd32()); }
        for (int i = 0; i < 4; i++) put32(0x01A557A8u + 4 * i, rnd() % 10);
        g1[0x01A557A4u] = g2[0x01A557A4u] = (uint8_t)rnd();
        for (int i = 0; i < 5; i++) put32(MAT2 + 4 * i, rnd() % 10);
        put32(MAT2 + 0x18, rnd() % 3 ? rnd() % 8 : 0xFFFFFFFFu);
        fill_random(TEX, 32); put32(0x01A55790u, rnd() % 4 ? TEX : 0);
        put32(0x01AF1960u, rnd32()); put32(0x01A5579Cu, rnd32());
        reg(HOST_EDI, MAT2); put32(E + 4, rnd() % 4);
        region(BLK + 0x600, 0x60); region(0x01AF1960u, 4); region(E - 0x10, 0x18);
        return 0x41fa60;
    }
    case 18: {  /* 0x5FA060 */
        const uint32_t TBL = 0x00B90000u, ENT = 0x00B91000u, KEYS = 0x00B92000u;
        put32(0x01DB0FD4u, TBL); put32(0x0204FE34u, KEYS); putf(0x01DB0FC4u, fr(-10.0f, 10.0f));
        for (int i = 0; i < 4; i++) { put32(TBL + 0x20 * i, ENT + 0x200 * i); put32(TBL + 0x20 * i + 4, (int32_t)(rnd() % 6) - 1); }
        fill_random(ENT, 0x800);
        for (int i = 0; i < 4 * 8; i++) put32(ENT + 0x2C * (i % 8) + 0x200 * (i / 8), rnd() % 8);
        for (int i = 0; i < 64; i++) {
            put32(0x01DB0100u + 16 * i, rnd() % 3 == 0); put32(0x01DB0104u + 16 * i, rnd32());
            put32(0x01DB0108u + 16 * i, rnd() % 4); put32(0x01DB010Cu + 16 * i, rnd() % 4);
            put32(KEYS + 4 * i, rnd() % 8);
        }
        reg(HOST_EAX, rnd() % 4);
        region(0x01DB0100u, 0x400); region(E - 4, 8);
        return 0x5fa060;
    }
    case 19: {  /* 0x42CAD0 */
        /* a chunk stream: random chunks of every class, ending in FFh (or type 4); type 5 recurses into one of 8
         * short streams at [0x2670340 + 4k] (k < 8); type 4 stores into slots 8-15 (never recursed into) */
        const uint32_t ST0 = 0x00BA0000u, SUB = 0x00BB0000u;
        for (int k = 0; k < 8; k++) {
            uint32_t a = SUB + 0x100 * k;
            const int nc = rnd() % 3;
            for (int i = 0; i < nc; i++) { const uint32_t t = 8 + rnd() % 8; put32(a, t | (rnd() & 0xFF00) | rnd() << 16); a += 4; }
            put32(a, 0xFF | rnd() << 16);
            put32(0x02670340u + 4 * k, SUB + 0x100 * k);
        }
        for (int k = 8; k < 16; k++) put32(0x02670340u + 4 * k, rnd32());
        uint32_t a = ST0;
        const int nc = rnd() % 10;
        for (int i = 0; i < nc; i++) {
            const uint32_t r0 = rnd() % 16;
            uint32_t t;
            if (r0 < 3) t = rnd() % 8;                 /* 0..7 */
            else if (r0 < 5) t = 8 + rnd() % 8;
            else if (r0 < 7) t = 0x10 + rnd() % 0x30;
            else t = r0 < 14 ? 0x40 + rnd() % 3 : 0x43 + rnd() % 0xBC;
            if (t == 4 && i != nc - 1) t = 6;
            const uint32_t hi = (t == 5) ? (rnd() % 8) : (t == 4 ? 8 + rnd() % 8 : rnd() % 256);
            const uint16_t w = (uint16_t)(t | hi << 8);
            memcpy(g1 + a, &w, 2); memcpy(g2 + a, &w, 2); a += 2;
            if (t >= 8 && t < 0x10) { const uint16_t d = (uint16_t)rnd(); memcpy(g1 + a, &d, 2); memcpy(g2 + a, &d, 2); a += 2; }
            else if (t >= 0x10 && t < 0x40) {
                const uint16_t n = (uint16_t)(rnd() % 6); memcpy(g1 + a, &n, 2); memcpy(g2 + a, &n, 2); a += 2;
                for (int k = 0; k < n; k++) { const uint16_t d = (uint16_t)rnd(); memcpy(g1 + a, &d, 2); memcpy(g2 + a, &d, 2); a += 2; }
            } else if (t >= 0x40) {
                const uint16_t sz = (uint16_t)(1 + rnd() % 6), arg = (uint16_t)(rnd() % 3 ? rnd() % 0x4000 : 0x4000 | rnd() % 0x4000);
                memcpy(g1 + a, &sz, 2); memcpy(g2 + a, &sz, 2); a += 2;
                memcpy(g1 + a, &arg, 2); memcpy(g2 + a, &arg, 2); a += 2;
                for (int k = 0; k < sz - 1; k++) { const uint16_t d = (uint16_t)rnd(); memcpy(g1 + a, &d, 2); memcpy(g2 + a, &d, 2); a += 2; }
            }
        }
        { const uint16_t w = 0xFF; memcpy(g1 + a, &w, 2); memcpy(g2 + a, &w, 2); }
        put32(0x025F02D8u, rnd32()); put32(0x025F0268u, rnd32()); put32(0x025F02D4u, rnd32() & 0xFFFF);
        put32(0x01A55838u, rnd32()); put32(0x01A5583Cu, rnd32()); put32(0x025F0264u, rnd32()); put32(0x01A55840u, rnd32());
        put32(0x025F0108u, rnd32()); put32(0x019346DCu, rnd32()); put32(0x01AEDE08u, rnd() & 1); fill_random(0x01AF14E0u, 64);
        reg(HOST_ESP, E - 4 * (rnd() & 1)); { uint32_t esp; memcpy(&esp, s1 + HOST_ESP, 4); put32(esp, 0x401000); put32(esp + 4, ST0); put32(esp + 8, rnd32()); }
        region(0x02670340u, 0x40); region(0x025F0264u, 4); region(0x01A55838u, 8); region(0x01A55840u, 4); region(0x025F0108u, 4);
        region(E - 8, 0x14);
        return 0x42cad0;
    }
    case 20: case 21: {  /* 0x41C8A0 (the second cache) / 0x421240 standalone */
        g_map = 0x01AF10C4u;
        g1[0x0093BEB3u] = g2[0x0093BEB3u] = rnd() % 8 != 0;
        const uint32_t k = build_map(0);
        g_map = 0x01AF1860u;
        const uint32_t key = rnd() % 3 ? k : (rnd() & 1 ? rnd32() : 0x00900000u + 2 * (rnd() % 64));
        if (f == 20) { put32(E + 4, key); region(MAPR, 0x4000); region(E - 8, 0x10); return 0x41c8a0; }
        put32(E + 4, OUT); put32(E + 8, E + 0x10); put32(E + 0x10, key); fill_random(OUT, 8);
        reg(HOST_EDI, 0x01AF10C4u);
        region(OUT, 8); region(MAPR, 0x4000); region(E, 0x14);
        return 0x421240;
    }
    case 22: {  /* 0x42BDB0 */
        const uint32_t n = rnd() % 12 - (rnd() % 10 == 0);
        for (uint32_t i = 0; i < 12; i++) { put32(SRC + 8 * i, rnd() % 16 | rnd() << 8); put32(SRC + 8 * i + 4, rnd() % 4 ? rnd() % 3 : rnd32()); }
        for (uint32_t i = 0; i < 16; i++) { put32(0x019346E8u + 4 * i, rnd() % 3); put32(0x01934714u + 4 * i, rnd() % 4 == 0); put32(0x0174B334u + 4 * i, 0x00E00000u); }
        put32(ST, SRC); put32(ST + 4, n);
        reg(HOST_EAX, ST);
        region(0x019346E8u, 0x40); region(0x01934714u, 0x40); region(E, 4);
        return 0x42bdb0;
    }
    case 23: {  /* 0x41BAD0 */
        const uint32_t OBJ = 0x00B60000u, VT = 0x00B60100u;
        put32(0x01A557C0u, OBJ); put32(OBJ, VT); put32(VT + 0x9C, 0x00E00020u);
        g1[0x0174F818u] = g2[0x0174F818u] = rnd() % 6 != 0;
        put32(0x0174F7E4u, rnd() % 9);
        for (uint32_t i = 0; i < 8; i++) { put32(0x0174F6F8u + 0x14 * i, 8 + rnd() % 14); put32(0x0174F6FCu + 0x14 * i, rnd() % 3); }
        put32(0x0174F7E8u, rnd32());
        fill_random(E - 0x320, 0x300);
        region(0x0174F7E8u, 4); region(0x0174F818u, 4); region(E, 4);
        return 0x41bad0;
    }
    case 24: {  /* 0x488340 */
        const float sc = rnd() % 6 == 0 ? 1e-20f : 1.0f;      /* tiny coordinates: squares below float's normal range */
        for (int i = 0; i < 3; i++) putf(MAT + 4 * i, fr(-50.0f, 50.0f) * sc);
        for (int i = 0; i < 3; i++) { float c; memcpy(&c, g1 + MAT + 4 * i, 4); putf(E + 4 + 4 * i, c + fr(-10.0f, 10.0f) * sc); }
        putf(E + 0x10, fr(0.0f, 300.0f) * sc * sc);
        if (rnd() % 16 == 0) put32(E + 4 + 4 * (rnd() % 4), 0x7FC00000u);
        reg(HOST_ECX, MAT);
        region(E - 4, 0x18); region(E + 0x40, 4);
        return 0x488340;
    }
    case 25: case 26: {  /* 0x42B400 / 0x4926D0: sphere against the view volume */
        rand_matrix(MAT); put32(0x01A557FCu, MAT);
        const uint32_t OBJ = 0x00BC0000u;
        for (int i = 0; i < 3; i++) putf(OBJ + 0x14 + 4 * i, fr(-150.0f, 150.0f));
        const float rad = rnd() % 8 ? fr(0.0f, 60.0f) : fr(0.0f, 1e-20f);
        putf(OBJ + 0x20, rad);
        putf(0x02670560u, -fr(1.0f, 20.0f)); putf(0x02670564u, -fr(100.0f, 400.0f));
        putf(0x02670300u, fr(0.3f, 2.0f)); putf(0x02670304u, fr(0.3f, 2.0f));
        for (int i = 0; i < 4; i++) putf(0x02670568u + 4 * i, fr(-1.5f, 1.5f));
        if (rnd() % 16 == 0) put32(0x02670560u + 4 * (rnd() % 6), 0x7FC00000u);
        if (f == 25) { reg(HOST_ESI, OBJ); region(E - 0x18, 0x1C); region(E + 0x40, 4); return 0x42b400; }
        reg(HOST_ECX, OBJ + 0x14); reg(HOST_ESI, rnd() & 1 ? OUT : 0); putf(E + 4, rad); fill_random(OUT, 4);
        region(OUT, 4); region(E - 0x14, 0x1C); region(E + 0x40, 4);
        return 0x4926d0;
    }
    case 27: {  /* 0x41F620 */
        for (int i = 1; i <= 5; i++) put32(E + 4 * i, rnd() % 3 == 0 ? rnd32() : rnd() % 2);
        put32(0x0165DFD4u, rnd() % 8 ? 0x40400000u : 0x7F800001u);
        put32(0x008AF004u, rnd() % 8 ? 0 : 0x7F800002u);
        reg(HOST_EAX, 3 + rnd() % 4); reg(HOST_EDX, rnd() % 3);
        region(E + 4, 0x14); region(E - 0x30, 0x30);
        return 0x41f620;
    }
    case 28: {  /* 0x488630 */
        const uint32_t P = 0x00BD0000u, KT = 0x00BD1000u, ENT = 0x00BD2000u, BLK = 0x00BD3000u, OB = 0x00BD4000u, REC = 0x00BD5000u, AL = 0x00BD6000u;
        fill_floats(P, 0x40, -100.0f, 100.0f);
        put32(0x01DEA6C0u, rnd() % 3 ? P : 0); put32(0x01A5A784u, rnd() % 2 ? P : 0);
        const uint32_t n = rnd() % 7;
        { const uint16_t w = (uint16_t)n; memcpy(g1 + 0x01DDE270u, &w, 2); memcpy(g2 + 0x01DDE270u, &w, 2); }
        put32(0x01DDE268u, KT - 0x100); put32(KT - 0xFC, KT);
        for (int k = 0; k < 8; k++) {
            put32(KT + 16 * k, rnd32()); putf(KT + 16 * k + 4, fr(0.0f, 300.0f)); put32(KT + 16 * k + 8, rnd32()); put32(KT + 16 * k + 12, rnd32());
        }
        fill_random(0x01DDE280u, 0x70); fill_random(ENT, 0x400); fill_random(BLK - 0x10, 0x200); fill_floats(BLK, 0x40, -100.0f, 100.0f);
        for (uint32_t i = 0; i < 7; i++) {
            const uint32_t e = 0x01DDE280u + 16 * i, en = ENT + 0x40 * i;
            const uint16_t fl = (uint16_t)((rnd() % 4 ? 0x8000 : 0) | (rnd() % 4 == 0) | (rnd() & 2));
            memcpy(g1 + e + 2, &fl, 2); memcpy(g2 + e + 2, &fl, 2);
            put32(e + 8, en); put32(e + 12, BLK + 0x40 * (i % 2) + 4);
            const uint16_t kind = (uint16_t)(rnd() % 8 | (rnd() & 0x8000)); memcpy(g1 + en, &kind, 2); memcpy(g2 + en, &kind, 2);
            for (int c = 0; c < 3; c++) { float pv; memcpy(&pv, g1 + P + 0x14 + 4 * c, 4); putf(en + 8 + 4 * c, pv + fr(-12.0f, 12.0f)); }   /* near the player */
        }
        for (int b = 0; b < 2; b++) for (int c = 0; c < 3; c++) { float pv; memcpy(&pv, g1 + P + 0x14 + 4 * c, 4); putf(BLK + 0x40 * b + 4 + 0x0C + 4 * c, pv + fr(-12.0f, 12.0f)); }
        putf(0x0165E098u, fr(0.0f, 300.0f)); putf(0x01613D04u, fr(0.0f, 300.0f)); put32(0x01A5A33Cu, rnd() & 1);
        put32(0x01D19CACu, AL); put32(AL + 4, 0x00E00000u);
        fill_random(OB, 0x40); put32(OB + 0x34, rnd() % 4 ? REC : 0); fill_random(REC, 0x40);
        ret46f[0] = rnd() % 4 ? OB : 0; ret46f[1] = rnd() % 4 ? OB : 0;
        region(0x01DDE280u, 0x70); region(OB, 0x40); region(REC, 0x40); region(BLK - 0x10, 0x100); region(E - 0x24, 0x28);
        return 0x488630;
    }
    case 29: {  /* 0x48C290 */
        const uint32_t P = 0x00BE0000u, N = 0x00BE1000u, PL = 0x00BE2000u, REC = 0x00BE3000u;
        fill_random(P, 0x60); fill_floats(P, 12, -100.0f, 100.0f); fill_random(N, 0x200);
        const uint32_t id = rnd() % 4;
        reg(HOST_EDI, P); reg(HOST_ECX, id);
        if (rnd() % 3) put32(P + 0x0C, 0);
        if (rnd() % 3) put32(P + 0x2C, 0);
        const uint32_t nn = rnd() % 3;
        put32(0x01A5A400u, nn ? N : 0);
        for (uint32_t i = 0; i < nn; i++) { put32(N + 0x40 * i, i + 1 < nn ? N + 0x40 * (i + 1) : 0); put32(N + 0x40 * i + 8, rnd() % 4); put32(N + 0x40 * i + 0x0C, rnd32()); put32(N + 0x40 * i + 0x10, rnd() % 6 ? PL : 0); }
        const uint32_t np = 1 + rnd() % 6;
        for (uint32_t i = 0; i < np; i++) {
            const uint32_t q = PL + 0x40 * i;
            fill_random(q, 0x40);
            put32(q, i + 1 < np ? q + 0x40 : 0);
            for (int c = 0; c < 9; c++) { float pv; memcpy(&pv, g1 + P + 4 * (c % 3), 4); putf(q + 0x18 + 4 * c, pv + fr(-260.0f, 260.0f) * (rnd() % 3 ? 1.0f : 0.3f)); }
        }
        { const uint64_t a = 0x406B800000000000ull, b = 0x3F1A36E2E0000000ull, c = 0xC0C45F30B21788BBull, d = 0x40C45F30B21788BBull;
          memcpy(g1 + 0x905B98, &a, 8); memcpy(g2 + 0x905B98, &a, 8); memcpy(g1 + 0x904FF8, &b, 8); memcpy(g2 + 0x904FF8, &b, 8);
          memcpy(g1 + 0x905658, &c, 8); memcpy(g2 + 0x905658, &c, 8); memcpy(g1 + 0x904DB8, &d, 8); memcpy(g2 + 0x904DB8, &d, 8); }
        put32(0x905B90, 0x473D1000u);
        put32(0x01D19BA4u, rnd() & 1);
        (void)REC;
        uint32_t PP = P;
        if (fn_stress < 0) fn_stress = getenv("FN_STRESS") != NULL;
        if (fn_stress) PP = fn_stress_48c290(P, N, PL);   /* FN_STRESS=1: the fastnat scan's guard and edge cases */
        region(P, 0x60); region(E - 0x40, 0x48);
        if (PP != P) region(PP, 0x60);
        return 0x48c290;
    }
    case 30: {  /* 0x47D160 */
        const uint32_t PL1 = 0x00BF0000u, PL2 = 0x00BF0100u, DV = 0x00BF0200u, LST = 0x00BF1000u, T = 0x00BF2000u, O = 0x00BF3000u,
                       OUT1 = 0x00BF4000u, OUT2 = 0x00BF5000u, L2 = 0x00BF6000u, IT = 0x00BF7000u, OUT3 = 0x00BF8000u, MS = 0x00B40000u;
        fill_floats(PL1, 0x40, -50.0f, 50.0f); fill_floats(PL2, 0x40, -50.0f, 50.0f); fill_floats(DV, 12, -50.0f, 50.0f);
        put32(0x01DEA6C0u, rnd() % 4 ? PL1 : 0); put32(0x01DEA6C4u, rnd() % 2 ? PL2 : 0); put32(0x01DD92B0u, DV);
        fill_floats(MS, 0x200, -2.0f, 2.0f); put32(0x01A557FCu, MS + 0x30 * (rnd() % 3));
        put32(0x02670588u, rnd() % 6 ? MS + 0x180 : MS + 0x30); put32(0x0267053Cu, MS);
        const uint32_t n = rnd() % 7;
        { const uint16_t w = (uint16_t)n; memcpy(g1 + 0x019459D4u, &w, 2); memcpy(g2 + 0x019459D4u, &w, 2); }
        put32(0x01A5A2E0u, LST);
        for (uint32_t i = 0; i < 7; i++) {
            const uint32_t t = T + 0x80 * i, o = O + 0x80 * i, m = t + 0x40, f = o + 0x40;
            put32(LST + 12 * i, (rnd() % 3 == 0 ? 0x10000000u : 0) | (rnd() & 0xFFFF)); put32(LST + 12 * i + 4, t); put32(LST + 12 * i + 8, o);
            fill_random(t, 0x80); fill_random(o, 0x80);
            put32(t + 4, m); fill_floats(t + 8, 12, -40.0f, 40.0f);
            for (int k = 0; k < 3; k++) put32(t + 0x14 + 4 * k, rnd() % 2 ? 0 : rnd() & 0xFFFF);
            g1[t] = g2[t] = (uint8_t)rnd();
            fill_floats(m + 0x18, 12, -5.0f, 5.0f); putf(m + 0x24, fr(0.0f, 40.0f));
            put32(o + 0x10, rnd() % 6 ? 0x00401000u : 0x0046F720u); put32(o + 8, rnd() % 3 ? 0 : o + 0x20); put32(o + 0x30, rnd() % 6 ? 0 : 0x0046F720u);
            put32(o + 0x34, f); { const uint16_t w = (uint16_t)(rnd() % 4 ? 0x100 : 0); memcpy(g1 + f + 4, &w, 2); memcpy(g2 + f + 4, &w, 2); }
        }
        putf(0x0171CAA4u, fr(0.0f, 20.0f));
        put32(0x01A5A2D0u, OUT1); put32(0x01A5A2DCu, OUT2); put32(0x01A5A2D4u, OUT3);
        fill_random(OUT1, 0x200); fill_random(OUT2, 0x200); fill_random(OUT3, 0x400);
        put32(0x01A5A2C8u, rnd32()); put32(0x01A5A2CCu, rnd32()); put32(0x01DE9484u, rnd() % 8 ? 0 : 0x3FF);
        put32(0x0171CAACu, rnd() % 3 ? 1 : 0); put32(0x019459DCu, rnd() % 5 ? L2 : 0);
        { const int16_t cnt = (int16_t)(rnd() % 9), st = (int16_t)(rnd() % 3 ? rnd() % 4 : -1);
          memcpy(g1 + L2, &cnt, 2); memcpy(g2 + L2, &cnt, 2); memcpy(g1 + L2 + 2, &st, 2); memcpy(g2 + L2 + 2, &st, 2); }
        put32(L2 + 0x10, IT);
        for (uint32_t i = 0; i < 12; i++) {
            fill_random(IT + 0x20 * i, 0x20); fill_floats(IT + 0x20 * i, 12, -50.0f, 50.0f); putf(IT + 0x20 * i + 0x0C, fr(0.0f, 40.0f));
            put32(IT + 0x20 * i + 0x1C, rnd() & 0x2007);
        }
        region(OUT1, 0x200); region(OUT2, 0x200); region(OUT3, 0x400); region(0x01A5A2C8u, 8); region(0x01DE9484u, 4); region(MS, 0x200); region(0x01A557FCu, 4);
        return 0x47d160;
    }
    case 31: {  /* 0x48CE40 */
        const uint32_t PR = 0x00BE8000u, N = 0x00BE9000u, PA = 0x00BEA000u, PO = 0x00BEB000u, MS = 0x00B40000u;
        fill_random(PR, 0x100); fill_floats(PR, 0x90, -60.0f, 60.0f); putf(PR, fr(1.0f, 30.0f));
        fill_floats(MS, 0x200, -2.0f, 2.0f); put32(0x01A557FCu, MS + 0x30 * (rnd() % 3));
        put32(0x02670588u, rnd() % 5 ? MS + 0x180 : MS + 0x30); put32(0x0267053Cu, rnd() % 5 ? MS : MS + 0x60);
        const uint32_t id = rnd() % 3, np = rnd() % 7;
        put32(0x01A5A400u, rnd() % 5 ? N : 0); fill_random(N, 0x40);
        put32(N, 0); put32(N + 8, rnd() % 4 ? id : id + 1); put32(N + 0x1C, PA); put32(N + 0x24, np);
        for (uint32_t i = 0; i < 8; i++) {
            const uint32_t q = PO + 0x80 * i;
            put32(PA + 4 * i, q);
            fill_random(q, 0x80); fill_floats(q, 0x80, -2.0f, 2.0f);
            float v[9];
            for (int c = 0; c < 9; c++) { float pv; memcpy(&pv, g1 + PR + 4 + 4 * (c % 3), 4); v[c] = pv + fr(-40.0f, 40.0f); }
            switch (rnd() % 6) {                                  /* special polygons: flat, degenerate, vertical, almost flat */
            case 1: v[4] = v[7] = v[1]; break;
            case 2: v[3] = v[0]; v[4] = v[1]; v[5] = v[2]; break;
            case 3: v[3] = v[6] = v[0]; break;
            case 4: v[4] = v[1]; v[7] = v[1] + fr(-0.3f, 0.3f); break;
            case 5: v[5] = v[8] = v[2]; break;
            default: break;
            }
            for (int c = 0; c < 9; c++) putf(q + 0x18 + 4 * c, v[c]);
        }
        { const uint64_t k[] = {0x3FE0000000000000ull, 0xC0C45F30B21788BBull, 0x40C45F30B21788BBull, 0x3FD5554760000000ull,
                                0x3FEFFFAC20000000ull, 0xBFEFFFAC20000000ull, 0xBFF0000000000000ull};
          const uint32_t a[] = {0x904E98, 0x905658, 0x904DB8, 0x906318, 0x905768, 0x905760, 0x904DD0};
          for (int i = 0; i < 7; i++) { memcpy(g1 + a[i], &k[i], 8); memcpy(g2 + a[i], &k[i], 8); } }
        put32(0x015F706Cu, 0x3B03126Fu); put32(0x01D19BA4u, rnd() & 1);
        g1[0x0174AFC3u] = g2[0x0174AFC3u] = (uint8_t)(rnd() % 3 == 0);      /* the debug-draw branch */
        fill_random(0x019471B0u, 0x30); fill_random(0x01DD9470u, 0x30);
        reg(HOST_EAX, id); put32(E + 4, PR); put32(E + 8, rnd() & 1);   /* (probe, flag) */
        if (rnd() % 6 == 0) { put32(PR + 0x10, 0); put32(PR + 0x14, 0); put32(PR + 0x18, 0); }      /* zero motion */
        region(PR, 0x100); region(0x0194A1D0u, 0x5000); region(0x01DDB660u, 0x2C00); region(0x019471B0u, 0x30); region(0x01DD9470u, 0x30); region(0x01DDA460u, 0x100); region(MS, 0x200);
        return 0x48ce40;
    }
    case 32: {  /* 0x492970 (+ 0x4941C0 / 0x493E80) */
        const uint32_t OB = 0x00C10000u, MD = 0x00C10100u, SL = 0x00C11000u, L2 = 0x00C12000u, OBJ = 0x00C13000u, MT = 0x00C14000u,
                       SP = 0x00C15000u, DQ = 0x00C16000u, DQP = 0x00C18000u, MS = 0x00B40000u;
        fill_floats(MS, 0x200, -2.0f, 2.0f); put32(0x01A557FCu, MS + 0x30 * (rnd() % 3));
        put32(0x02670588u, rnd() % 5 ? MS + 0x180 : MS + 0x30); put32(0x0267053Cu, MS);
        fill_random(0x01DDA380u, 0x30);
        fill_random(OB, 0x100); put32(OB + 0x4C, rnd() % 6 ? MD : 0); put32(E + 4, OB);
        const uint32_t n = rnd() % 6;
        fill_random(MD, 0x40); { const uint16_t w = (uint16_t)n; memcpy(g1 + MD, &w, 2); memcpy(g2 + MD, &w, 2); }
        put32(MD + 0x10, L2);
        put32(0x01A5A3E4u, rnd() & 1 ? SL : 0); put32(0x01A5A3E8u, rnd() & 1);
        g1[0x0174AFFDu] = g2[0x0174AFFDu] = (uint8_t)(rnd() % 4); put32(0x01DD92A0u, rnd() % 3);
        put32(0x0174B068u, rnd() % 3 ? 0xFFFFFFFFu : rnd32()); put32(0x0174B06Cu, rnd() % 3 ? 0xFFFFFFFFu : rnd32());
        fill_random(SP, 0x100); put32(0x02670544u, SP);
        put32(0x01A5A3C4u, DQ); put32(0x01A5A3C8u, DQP); put32(0x01A5A3CCu, rnd() % 4); put32(0x01A5A3D0u, rnd() % 8);
        fill_random(DQ, 0x400); fill_random(DQP, 0x40);
        put32(0x025F02D8u, rnd32()); g1[0x025EFFCCu] = g2[0x025EFFCCu] = (uint8_t)(rnd() & 1); put32(0x025EFEE0u, rnd32());
        put32(0x01A55808u, rnd() & 1); put32(0x019341C0u, rnd32()); put32(0x0193411Cu, rnd32());
        putf(0x02670560u, -fr(1.0f, 20.0f)); putf(0x02670564u, -fr(100.0f, 400.0f));
        putf(0x02670300u, fr(0.3f, 2.0f)); putf(0x02670304u, fr(0.3f, 2.0f));
        for (int i = 0; i < 4; i++) putf(0x02670568u + 4 * i, fr(-1.5f, 1.5f));
        for (uint32_t i = 0; i < 6; i++) {
            const uint32_t e = SL + 0x54 * i, f = L2 + 0x20 * i, o = OBJ + 0x40 * i, m = MT + 0x20 * i;
            fill_random(e, 0x54); rand_matrix(e); fill_floats(e + 0x34, 12, -150.0f, 150.0f);
            put32(e + 0x30, o); put32(e + 0x44, rnd() % 3 ? 0 : rnd32()); put32(e + 0x48, (rnd() % 4 ? 0x80000000u : 0) | (rnd() & 0x00C08000u));
            fill_random(f, 0x20); fill_floats(f, 12, -150.0f, 150.0f); putf(f + 0x0C, fr(0.0f, 60.0f));
            put32(f + 0x10, o); put32(f + 0x18, rnd() % 3 ? 0 : rnd32()); put32(f + 0x1C, (rnd() % 4 ? 0x80000000u : 0) | (rnd() & 0x00C08000u));
            fill_random(o, 0x40); put32(o + 4, m); fill_floats(o + 8, 12, -50.0f, 50.0f);
            for (int k = 0; k < 3; k++) put32(o + 0x14 + 4 * k, rnd() % 2 ? 0 : rnd() & 0xFFFF);
            fill_random(m, 0x20); put32(m + 8, rnd() & 1); put32(m + 0x0C, rnd() & 1);
        }
        region(0x01A557FCu, 4); region(MS, 0x200); region(0x01DDA380u, 0x30); region(DQ, 0x400); region(DQP, 0x40); region(0x01A5A3CCu, 4);
        region(0x025F02D8u, 4); region(0x025EFFCCu, 4); region(SP, 0x40); region(E + 4, 4); region(0x025EFEE0u, 4);
        return 0x492970;
    }
    case 10: {  /* 0x41C790 */
        g1[0x01A5570Au] = g2[0x01A5570Au] = rnd() % 8 != 0;
        const uint32_t k = build_map(0);
        uint32_t key = rnd() % 3 ? k : (rnd() & 1 ? rnd32() : 0x00900000u + 2 * (rnd() % 64));
        put32(E + 4, key);
        region(MAPR, 0x4000); region(E - 8, 0x10);
        return 0x41c790;
    }
    case 11: {  /* 0x42D500 */
        const uint32_t esp = E - 4 * (rnd() & 1), MODEL = 0x00B30000u, MS = 0x00B40000u, BLK = 0x00B50000u;
        reg(HOST_ESP, esp); put32(esp, 0x401000);
        fill_floats(MS, 0x200, -2.0f, 2.0f); fill_random(BLK + 0x328, 0x40);   /* matrices: float-range values */
        const uint32_t sp = MS + 0x30 * (rnd() % 4);
        put32(0x01A557FCu, sp);
        put32(0x02670588u, rnd() % 4 ? MS + 0x180 : sp + 0x20 + 0x10 * (rnd() % 3));    /* limits on both sides and equal */
        put32(0x0267053Cu, rnd() % 4 ? MS : sp - 0x10 + 0x10 * (rnd() % 5));
        put32(0x01A55844u, rnd() & 1 ? 0 : rnd32() | 1); ret740 = rnd() % 3 == 0 ? rnd32() | 1 : 0;
        put32(0x01A55798u, rnd() & 1); put32(0x025EFE48u, DST); put32(0x01A557BCu, BLK);
        put32(0x0174F7ECu, rnd32()); put32(0x0174F7E8u, rnd32());
        rand_matrix(MAT); put32(0x01A557FCu, sp);
        /* vertex list for 0x42D190 (run for real): one type-23h chunk (0x42ECD0) or just the end marker */
        const uint32_t CH = SRC, c = rnd() % 6;
        put32(CH, 0x23 | (1 + c * 4) << 16); put32(CH + 4, (rnd() % 8) | c << 16);
        fill_floats(CH + 8, c * 16, -100.0f, 100.0f);
        put32(CH + 8 + c * 16, 0xFFu);
        if (rnd() & 1) put32(CH, 0xFFu);
        fill_random(DST, 0x200); put32(0x019346DCu, rnd32());
        put32(MODEL, rnd() % 4 ? CH : 0); put32(MODEL + 4, rnd() % 4 ? rnd32() | 1 : 0);
        put32(esp + 4, MODEL); put32(esp + 8, DST);
        region(MS, 0x200); region(DST, 0x200); region(0x01A557FCu, 4); region(0x0174F7E8u, 4); region(0x019346DCu, 4); region(esp, 0x10);
        return 0x42d500;
    }
    default: {  /* 0x426E40 */
        rand_matrix(MAT); rand_matrix(MAT2); rand_matrix(MAT3); fill_random(MAT3 + 48, 32);
        uint32_t A = MAT, B = MAT2, O = MAT3;
        switch (rnd() % 8) {
        case 0: O = A; break;
        case 1: O = B; break;
        case 2: A = B = O; break;
        case 3: B = A; break;
        case 4: O = A + 16; break;                                   /* partial overlap */
        case 5: O = B - 16; break;
        case 6: if (rnd() & 1) A = 0; else if (rnd() & 1) B = 0; else O = 0; break;
        default: break;
        }
        reg(HOST_EAX, A); reg(HOST_ECX, B); reg(HOST_EDX, O);
        region(MAT - 16, 80); region(MAT2 - 16, 80); region(MAT3, 80); region(E, 0x24);
        return 0x426e40;
    }
    }
}

int main(int argc, char **argv) {
    const unsigned cases = argc > 1 ? (unsigned)atoi(argv[1]) : 3000;
    g1 = calloc(1, MEM); g2 = calloc(1, MEM);
    /* the guest constants the functions read (values from sonic2app.exe): (double)(1/255.f) and 2^32 as a float */
    const uint64_t k255 = 0x3F70101020000000ull; memcpy(g1 + 0x9057C0, &k255, 8); memcpy(g2 + 0x9057C0, &k255, 8);
    put32(0x904DF8, 0x4F800000u);
    put32(0x89E8B4, 0x34000000u); put32(0x8AF004, 0);
    { const uint64_t c = 0x3FE0000000000000ull, d = 0x3FB0000000000000ull;    /* 0.5 at 0x904E98, 1/16 at 0x9057A8 */
      const uint64_t k100 = 0x4059000000000000ull; memcpy(g1 + 0x904E30, &k100, 8); memcpy(g2 + 0x904E30, &k100, 8);   /* 100.0 */
      const uint64_t k255d = 0x406FE00000000000ull; memcpy(g1 + 0x905028, &k255d, 8); memcpy(g2 + 0x905028, &k255d, 8);   /* 255.0 */
      memcpy(g1 + 0x904E98, &c, 8); memcpy(g2 + 0x904E98, &c, 8); memcpy(g1 + 0x9057A8, &d, 8); memcpy(g2 + 0x9057A8, &d, 8); }
    fill_floats(0x008AAF88u, 0x1008, -1.0f, 1.0f); fill_floats(0x008ACF88u, 0x2008, -1.0f, 1.0f);
    fill_floats(0x008AFF88u, 0x1008, -1.0f, 1.0f);                                /* the sine tables (0x42AAB0) */
    const uint16_t cws[3] = {0x007F, 0x027F, 0x037F};
    static const char *names[33] = {"0x42ED60 weighted vertex loop", "0x42ECD0 position loop", "0x42C2C0 key search",
                                   "0x426E40 njMultiMatrix", "0x42E1E0 strip expansion", "0x424FF0 njInvertMatrix", "0x42E750 strip expansion (positions)", "0x41BCF0 strip start", "0x42D190 vertex chunk walker", "0x42DDF0 keyframed vector", "0x41C790 display-list cache", "0x42D500 chunk model draw", "0x42DEF0 keyframed int", "0x420480 render states", "0x424480 matrix to device", "0x42AAB0 sine table", "0x42DA00 colour pack", "0x41FA60 material states", "0x5FA060 event slots", "0x42CAD0 polygon chunks", "0x41C8A0 display-list cache 2", "0x421240 map lower_bound", "0x42BDB0 render-state list", "0x41BAD0 vertex declaration", "0x488340 sphere test", "0x42B400 sphere cull", "0x4926D0 point cull", "0x41F620 blend records", "0x488630 item sweep", "0x48C290 polygon collision", "0x47D160 collision candidates", "0x48CE40 probe collision", "0x492970 display callback"};
#ifdef T42CAD0
    fn_t *tr[33] = {0}, *na[33] = {0}; tr[19] = sub_42cad0; na[19] = native_42cad0;
    const int f0 = 19, f1 = 20;
#else
    fn_t *tr[33] = {sub_42ed60, sub_42ecd0, sub_42c2c0, sub_426e40, sub_42e1e0, sub_424ff0, sub_42e750, sub_41bcf0, sub_42d190, sub_42ddf0, sub_41c790, sub_42d500, sub_42def0, sub_420480, sub_424480, sub_42aab0, sub_42da00, sub_41fa60, sub_5fa060, 0, sub_41c8a0, sub_421240, sub_42bdb0, sub_41bad0, sub_488340, sub_42b400, sub_4926d0, sub_41f620, sub_488630, sub_48c290, sub_47d160, sub_48ce40, sub_492970};
    fn_t *na[33] = {native_42ed60, native_42ecd0, native_42c2c0, native_426e40, native_42e1e0, native_424ff0, native_42e750, native_41bcf0, native_42d190, native_42ddf0, native_41c790, native_42d500, native_42def0, native_420480, native_424480, native_42aab0, native_42da00, native_41fa60, native_5fa060, 0, native_41c8a0, native_421240, native_42bdb0, native_41bad0, native_488340, native_42b400, native_4926d0, native_41f620, native_488630, native_48c290, native_47d160, native_48ce40, native_492970};
    const int f0 = 0, f1 = 33;
#endif
    int fail = 0;
    (void)names;
    for (int f = f0; f < f1; f++) {
        if (!tr[f]) continue;
        unsigned bad[3] = {0, 0, 0}, runs[3] = {0, 0, 0}, wrote = 0, calls = 0, nanonly = 0, badmark = 0, snan_only = 0;
        snan_arg[0] = snan_arg[1] = 0;
        for (unsigned c = 0; c < 3 * cases; c++) {
            const int ci = c % 3; const uint16_t cw = cws[ci];
            const uint32_t pc = setup(f);
            memcpy(s1 + HOST_FPU_CW, &cw, 2);
            memcpy(s2, s1, sizeof s1);
            for (int r = 0; r < nrg; r++) {   /* compared bytes the setup did not fill keep an earlier case's: sync them */
                memcpy(g2 + rg[r].a, g1 + rg[r].a, rg[r].n); memcpy(snap[r], g1 + rg[r].a, rg[r].n);
            }
            nlog[0] = nlog[1] = 0;
            side = 0; tr[f](s1, pc, g1);
            side = 1; sa2v_cur_fn = 0; na[f](s2, pc, g2);
            if (sa2v_cur_fn != pc) badmark++;        /* the native must leave the sampler marker on itself */
            int diff = 0, w = 0;
            for (int r = 0; r < nrg; r++) {
                if (memcmp(g1 + rg[r].a, g2 + rg[r].a, rg[r].n)) {
                    /* a dword that is a NaN on both sides with different payloads is counted apart: which NaN an
                     * operation on two NaNs returns is not fixed in C/LLVM (operands commute), so the translated
                     * code itself does not follow the x87 there */
                    for (uint32_t o = 0; o + 4 <= rg[r].n; o += 4) {
                        uint32_t a, b; memcpy(&a, g1 + rg[r].a + o, 4); memcpy(&b, g2 + rg[r].a + o, 4);
                        if (a == b) continue;
                        if ((a & 0x7FC00000u) == 0x7FC00000u && (b & 0x7FC00000u) == 0x7FC00000u) nanonly++;   /* both quiet NaNs */
                        else if ((a ^ b) == 0x00400000u && (is_snan32(a) || is_snan32(b))) snan_only++;   /* quiet bit only */
                        else diff = 1;
                    }
                }
                if (r < nrg - 1 && memcmp(g1 + rg[r].a, snap[r], rg[r].n)) w = 1;
            }
            const unsigned regs[8] = {HOST_ESP, HOST_EAX, HOST_ECX, HOST_EDX, HOST_EBX, HOST_ESI, HOST_EDI, HOST_EBP};
            for (int i = 0; i < 8; i++) if (memcmp(s1 + regs[i], s2 + regs[i], 4)) diff = 1;
            if (memcmp(s1 + HOST_FPU_CW, s2 + HOST_FPU_CW, 2)) diff = 1;
            {   /* x87 TOP and the value in ST0 */
                uint16_t w1, w2; memcpy(&w1, s1 + HOST_FPU_SW, 2); memcpy(&w2, s2 + HOST_FPU_SW, 2);
                if ((w1 ^ w2) & 0x3800) diff = 1;
                const unsigned t1 = (w1 >> 11) & 7;
                if ((t1 != 0 || ((w2 >> 11) & 7) != 0) && memcmp(s1 + HOST_ST0 + HOST_ST_STRIDE * t1, s2 + HOST_ST0 + HOST_ST_STRIDE * t1, 8)) diff = 1;
            }
            if (nlog[0] != nlog[1] || memcmp(logv[0], logv[1], nlog[0] * sizeof(call_rec))) { diff = 1; if (ci < 2 && bad[ci] < 3) { fprintf(stderr, "call logs differ (%u/%u calls)\n", nlog[0], nlog[1]);
                for (unsigned q = 0; q < nlog[0] && q < nlog[1]; q++) if (memcmp(&logv[0][q], &logv[1][q], sizeof(call_rec))) {
                    for (int sd = 0; sd < 2; sd++) { const call_rec *c = &logv[sd][q]; fprintf(stderr, "  #%u va %06x eax %08x ecx %08x edx %08x ebx %08x ebp %08x esi %08x edi %08x esp %08x st %08x %08x %08x %08x am %08x\n", q, c->va, c->r[0], c->r[1], c->r[2], c->r[3], c->r[4], c->r[5], c->r[6], c->r[7], c->st[0], c->st[1], c->st[2], c->st[3], c->argmem); }
                    break; } } }
            calls += nlog[0];
            if (fegetround() != FE_TONEAREST) { diff = 1; fesetround(FE_TONEAREST); }
            {   /* output also counts as a call made or a value left in ST0 */
                uint16_t w1; memcpy(&w1, s1 + HOST_FPU_SW, 2);
                if (nlog[0] || ((w1 >> 11) & 7)) w = 1;
            }
            runs[ci]++; wrote += w;
            if (diff) {
                if (bad[ci]++ < 3 && ci < 2) {
                    fprintf(stderr, "%s cw %04x case %u differs:", names[f], cw, c);
                    for (int i = 0; i < 4; i++) { uint32_t a, b; memcpy(&a, s1 + regs[i], 4); memcpy(&b, s2 + regs[i], 4); if (a != b) fprintf(stderr, " reg%d %08x/%08x", i, a, b); }
                    for (int r = 0; r < nrg; r++) for (uint32_t o = 0; o < rg[r].n; o += 4)
                        if (memcmp(g1 + rg[r].a + o, g2 + rg[r].a + o, 4)) { uint32_t a, b; memcpy(&a, g1 + rg[r].a + o, 4); memcpy(&b, g2 + rg[r].a + o, 4); fprintf(stderr, " [%08x] %08x/%08x", rg[r].a + o, a, b); break; }
                    fprintf(stderr, "\n");
                }
            }
        }
        printf("%s: PC24 %u cases, %u differ; PC53 %u cases, %u differ; PC64 %u cases, %u differ (informational); "
               "translated code wrote output in %u cases, made %u guest calls; NaN-payload-only dwords %u; signalling NaN "
               "quiet-bit-only dwords %u (callee records: signalling NaNs translated %u, native %u); sa2v_cur_fn wrong after %u\n",
               names[f], runs[0], bad[0], runs[1], bad[1], runs[2], bad[2], wrote, calls, nanonly, snan_only, snan_arg[0], snan_arg[1], badmark);
        if (bad[0] || bad[1] || !wrote || badmark) fail = 1;
    }
    return fail;
}
