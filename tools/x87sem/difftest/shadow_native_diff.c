/* shadow_native_diff.c: difftest of the shadow-pass natives (Phase 2 2e, helper H-F 2026-10-28) vs the translated code:
 * runtime/native/sa2v_shadownat.c (0x42EF90, 0x42E370; display helper's harness work/fps-helpers-20261028/display,
 * brought into the tree unchanged for those two) and runtime/native/sa2v_shadownat2.c (0x42F640, x86c). Driver:
 * shadow_native_diff.sh (also runs the mutants, each of which must FAIL). Infrastructure copied from
 * tools/x87sem/difftest/ninja2_native_diff.c (fakes, rng, regions). Exit 0 = every function 0 differences at PC24 and
 * PC53, output written, the sampler mark right and (0x42F640) every branch label reached. */
#include <fenv.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "offsets_host.h"
#include <time.h>
static uint64_t ns_now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000000000u + (uint64_t)t.tv_nsec; }
static uint64_t t_tr, t_na;   /* host time of each side (fakes included; informational) */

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
fn_t sub_42ef90, native_42ef90, sub_42e370, native_42e370, sub_42f640, native_42f640;
/* label coverage of the generated 0x42F640 (COVX hook, -DCOVX(a)=shn_cov(a)) */
#include "shn_cov.h"
static unsigned covd[sizeof cov_labels / sizeof cov_labels[0]];
void shn_cov(unsigned a) { for (unsigned i = 0; i < sizeof cov_labels / sizeof cov_labels[0]; i++) if (cov_labels[i] == a) { covd[i]++; return; } }
extern int sa2v_shadow_nat;
static uint32_t rd_esp(void) { uint32_t v; memcpy(&v, s1 + HOST_ESP, 4); return v; }
static uint32_t setup(int f) {
    nrg = 0;
    memset(s1, 0, sizeof s1);
    reg(HOST_ESP, E); put32(E, 0x401000);
    reg(HOST_EBX, rnd32()); reg(HOST_EBP, rnd32()); reg(HOST_ESI, rnd32()); reg(HOST_EDI, rnd32());
    reg(HOST_EDX, rnd32()); reg(HOST_ECX, rnd32());
    fill_floats(E - 0x40, 0x40, -100.0f, 100.0f);
    fill_random(E + 4, 0x20);
    if (f == 0) {   /* 0x42EF90 */
        const uint32_t n = rnd() % 41 - (rnd() % 8 == 0);          /* -1 .. 40 */
        rand_matrix(MAT); put32(0x01A557FCu, MAT);
        for (uint32_t i = 0; i < 40; i++) {
            fill_floats(SRC + 0x1C * i, 0x18, -100.0f, 100.0f);
            if (rnd() % 64 == 0) put32(SRC + 0x1C * i + 4 * (rnd() % 3), rnd() & 1 ? 0x7F800001u + (rnd() % 0x3FFFFF) : rnd() % 0x00800000u);   /* sNaN / denormal */
            const uint32_t w = rnd() % 4 ? rnd() % 256 : rnd() & 0xFFFF;
            put32(SRC + 0x1C * i + 0x18, w << 16 | (rnd() % 40));
        }
        fill_floats(DST, 41 * 32, -100.0f, 100.0f);
        put32(ST, DST); put32(ST + 4, SRC); put32(ST + 8, n);
        reg(HOST_EAX, ST); reg(HOST_EDI, rnd() % 4); put32(E + 4, rnd() & 1);
        if (rnd() % 4 == 0) for (int i = 1; i <= 4; i++) put32(E - 4 * i, rnd() & 1 ? rnd() % 0x00800000u : 0x00A00000u + rnd() % 0x1000);   /* denormal garbage */
        region(DST, 41 * 32); region(E - 0x1C, 0x24);
        return 0x42ef90;
    }
    if (f == 2) {   /* 0x42F640: ESI = obj (centre +8, radius +14h), the matrix [0x1A557FC], clip globals */
        const uint32_t OBJ = SRC;
        rand_matrix(MAT); put32(0x01A557FCu, MAT);
        fill_floats(OBJ, 0x20, -100.0f, 100.0f);
        putf(OBJ + 0x14, rnd() % 8 ? fr(0.0f, 60.0f) : fr(-5.0f, 5.0f));
        /* clip globals: near / far (A = [2670564h], B = [2670560h]), side scales C / F ([2670300h] / [2670304h]),
         * plane slopes D / Ei / G / H ([2670568h..2670574h]): ranges that send each test both ways */
        putf(0x02670564u, fr(-900.0f, 50.0f)); putf(0x02670560u, fr(-50.0f, 900.0f));
        putf(0x02670300u, fr(0.25f, 2.0f)); putf(0x02670304u, fr(0.25f, 2.0f));
        const int wide = rnd() % 4 == 0;   /* plane slopes of a real frustum (D, G > 0; Ei, H < 0) 3 times in 4 */
        for (int i = 0; i < 4; i++) putf(0x02670568u + 4 * i, wide ? fr(-3.0f, 3.0f) : (i & 1 ? -1.0f : 1.0f) * fr(0.3f, 3.0f));
        const unsigned k = rnd() % 16;
        if (k == 0) {   /* ties: unit scales, identity rotation, so the side tests compare equal values */
            for (int i = 0; i < 12; i++) putf(MAT + 4 * i, i % 5 == 0 ? 1.0f : 0.0f);
            putf(0x02670300u, 1.0f); putf(0x02670304u, 1.0f);
            for (int i = 0; i < 4; i++) putf(0x02670568u + 4 * i, rnd() & 1 ? 1.0f : -1.0f);
            putf(OBJ + 8, 0); putf(OBJ + 12, 0); putf(OBJ + 16, rnd() & 1 ? 0.0f : -2.0f); putf(OBJ + 0x14, 1.0f);
        } else if (k == 1) {   /* a NaN / infinity / signalling NaN somewhere (unordered compares) */
            const uint32_t sp[4] = {0x7FC00000u, 0x7F800000u, 0xFF800000u, 0x7F800001u + (rnd() % 0x3FFFFF)};
            const uint32_t at[6] = {OBJ + 8, OBJ + 12, OBJ + 16, OBJ + 0x14, 0x02670564u + 4 * (rnd() % 5), 0x02670300u + 4 * (rnd() & 1)};
            put32(at[rnd() % 6], sp[rnd() % 4]);
        } else if (k == 2) {   /* huge / tiny magnitudes: products leave float's range (PC24 wide exponent, overflow) */
            putf(OBJ + 0x14, rnd() & 1 ? 3e38f : 1e-30f);
            putf(0x02670300u + 4 * (rnd() & 1), rnd() & 1 ? 1e30f : 1e-30f);
            putf(0x02670568u + 4 * (rnd() % 4), rnd() & 1 ? 2e38f : -1e-38f);
        } else if (k == 3) {   /* denormals */
            put32(OBJ + 8 + 4 * (rnd() % 4), rnd() % 0x00800000u);
            put32(0x02670568u + 4 * (rnd() % 4), rnd() % 0x00800000u);
        }
        reg(HOST_ESI, OBJ); reg(HOST_EAX, rnd32());
        if (rnd() % 2) reg(HOST_ESP, E - 4 * (rnd() % 4));
        const uint32_t e = rd_esp();
        {   /* mtx_direct (SA2V_MTX_DIRECT bit 2): the direct njCalcPoint writes no leaf frame; compared: the body's own frame [e - 0x18, e + 8) (sub esp, 0x14 + the pushed flag) */
            extern int sa2v_mtx_direct;
            if (sa2v_mtx_direct & 2) region(e - 0x18, 0x20); else region(e - 0x30, 0x38);
        }
        region(0x01A557FCu, 4); region(OBJ, 0x20);
        return 0x42f640;
    }
    /* 0x42E370 */
    const uint32_t VB = DST, BUF = 0x01000000u, FMT = 0x00B10000u;
    fill_floats(VB, 40 * 32, -100.0f, 100.0f);
    if (rnd() % 8 == 0) put32(VB + 32 * (rnd() % 40) + 4 * (rnd() % 3), 0x7F800001u + (rnd() % 0x3FFFFF));   /* a signalling NaN */
    fill_random(BUF - 0x400, 0x4800);
    const uint32_t ns = 1 + rnd() % 5;
    uint32_t a = SRC;
    for (uint32_t i = 0; i < ns; i++) {
        const int32_t c = (int32_t)(1 + rnd() % 12) * (rnd() & 1 ? -1 : 1);
        put32(a, (uint32_t)c & 0xFFFF); a += 2;
        for (int32_t k = 0; k < (c < 0 ? -c : c); k++) { put32(a, (rnd() % 40) | rnd32() << 16); put32(a + 4, rnd32()); a += 6; }
    }
    put32(E + 4, ns | (rnd32() << 14));
    put32(FMT + 0x24, rnd() & 1 ? 0x0C * (1 + rnd() % 8) : 0x20);
    put32(0x0174F7E8u, FMT);
    put32(0x01933EF8u, BUF); put32(0x01933F0Cu, 0x100 + 4 * (rnd() % 16)); put32(0x01933F04u, rnd() % 6);
    put32(0x01933F10u, rnd() % 3 ? 0x80 + 4 * (rnd() % 16) : 0);
    g1[0x01A5570Au] = g2[0x01A5570Au] = rnd() % 4 != 0;
    reg(HOST_EAX, SRC); reg(HOST_EBX, VB);
    region(BUF - 0x400, 0x4800); region(0x01933EF8u, 0x20); region(0x0174F7E8u, 4); region(E - 0x1C, 0x28);
    return 0x42e370;
}
int main(int argc, char **argv) {
    const unsigned cases = argc > 1 ? (unsigned)atoi(argv[1]) : 3000;
    sa2v_shadow_nat = 7;
    g1 = calloc(1, MEM); g2 = calloc(1, MEM);
    const uint64_t k255 = 0x3F70101020000000ull; memcpy(g1 + 0x9057C0, &k255, 8); memcpy(g2 + 0x9057C0, &k255, 8);
    put32(0x904DF8, 0x4F800000u);
    const uint16_t cws[3] = {0x007F, 0x027F, 0x037F};
    static const char *names[3] = {"0x42EF90 weighted position loop", "0x42E370 position strip expansion", "0x42F640 sphere frustum test"};
    fn_t *tr[3] = {sub_42ef90, sub_42e370, sub_42f640}, *na[3] = {native_42ef90, native_42e370, native_42f640};
    int fail = 0;
    const int only = getenv("SHN_ONLY") ? atoi(getenv("SHN_ONLY")) : -1;   /* mutant runs: one function */
    unsigned culled[2] = {0, 0};
    for (int f = 0; f < 3; f++) {
        if (only >= 0 && f != only) continue;
        unsigned bad[3] = {0, 0, 0}, runs[3] = {0, 0, 0}, wrote = 0, calls = 0, nanonly = 0, badmark = 0, snan_only = 0;
        for (unsigned c = 0; c < 3 * cases; c++) {
            const int ci = c % 3; const uint16_t cw = cws[ci];
            const uint32_t pc = setup(f);
            memcpy(s1 + HOST_FPU_CW, &cw, 2);
            memcpy(s2, s1, sizeof s1);
            for (int r = 0; r < nrg; r++) { memcpy(g2 + rg[r].a, g1 + rg[r].a, rg[r].n); memcpy(snap[r], g1 + rg[r].a, rg[r].n); }
            nlog[0] = nlog[1] = 0;
            { const uint64_t t0_ = ns_now(); side = 0; tr[f](s1, pc, g1); t_tr += ns_now() - t0_; }
            { const uint64_t t0_ = ns_now(); side = 1; sa2v_cur_fn = 0; na[f](s2, pc, g2); t_na += ns_now() - t0_; }
            if (sa2v_cur_fn != pc) badmark++;
            int diff = 0, w = 0;
            for (int r = 0; r < nrg; r++) {
                if (memcmp(g1 + rg[r].a, g2 + rg[r].a, rg[r].n))
                    for (uint32_t o = 0; o + 4 <= rg[r].n; o += 4) {
                        uint32_t x, y; memcpy(&x, g1 + rg[r].a + o, 4); memcpy(&y, g2 + rg[r].a + o, 4);
                        if (x == y) continue;
                        if ((x & 0x7FC00000u) == 0x7FC00000u && (y & 0x7FC00000u) == 0x7FC00000u) nanonly++;
                        else if ((x ^ y) == 0x00400000u && (is_snan32(x) || is_snan32(y))) snan_only++;
                        else diff = 1;
                    }
                if (memcmp(g1 + rg[r].a, snap[r], rg[r].n)) w = 1;
            }
            const unsigned regs[8] = {HOST_ESP, HOST_EAX, HOST_ECX, HOST_EDX, HOST_EBX, HOST_ESI, HOST_EDI, HOST_EBP};
            for (int i = 0; i < 8; i++) {
                uint32_t x, y; memcpy(&x, s1 + regs[i], 4); memcpy(&y, s2 + regs[i], 4);
                if (x != y && !((x ^ y) == 0x00400000u && (is_snan32(x) || is_snan32(y)))) diff = 1;
            }
            { uint16_t w1, w2; memcpy(&w1, s1 + HOST_FPU_SW, 2); memcpy(&w2, s2 + HOST_FPU_SW, 2); if ((w1 ^ w2) & 0x3800) diff = 1; }
            if (nlog[0] != nlog[1] || memcmp(logv[0], logv[1], nlog[0] * sizeof(call_rec))) diff = 1;
            calls += nlog[0];
            if (f == 2) { uint32_t a; memcpy(&a, s1 + HOST_EAX, 4); culled[a != 0]++; }
            runs[ci]++; wrote += w;
            if (diff && bad[ci]++ < 3 && ci < 2) {
                fprintf(stderr, "%s cw %04x case %u differs:", names[f], cw, c);
                for (int i = 0; i < 8; i++) { uint32_t x, y; memcpy(&x, s1 + regs[i], 4); memcpy(&y, s2 + regs[i], 4); if (x != y) fprintf(stderr, " reg%d %08x/%08x", i, x, y); }
                for (int r = 0; r < nrg; r++) for (uint32_t o = 0; o < rg[r].n; o += 4)
                    if (memcmp(g1 + rg[r].a + o, g2 + rg[r].a + o, 4)) { uint32_t x, y; memcpy(&x, g1 + rg[r].a + o, 4); memcpy(&y, g2 + rg[r].a + o, 4); fprintf(stderr, " [%08x] %08x/%08x", rg[r].a + o, x, y); break; }
                fprintf(stderr, "\n");
            }
        }
        printf("%s host time (informational): translated %.3f us, native %.3f us per call\n", names[f], t_tr / 1e3 / (3.0 * cases), t_na / 1e3 / (3.0 * cases)); t_tr = t_na = 0;
        printf("%s: PC24 %u cases, %u differ; PC53 %u cases, %u differ; PC64 %u cases, %u differ (informational); wrote output in %u cases, %u guest calls; NaN-payload-only dwords %u; sNaN quiet-bit-only dwords %u; sa2v_cur_fn wrong after %u\n",
               names[f], runs[0], bad[0], runs[1], bad[1], runs[2], bad[2], wrote, calls, nanonly, snan_only, badmark);
        if (bad[0] || bad[1] || !wrote || badmark) fail = 1;
    }
    if (only < 0 || only == 2) {
        unsigned miss = 0;
        for (unsigned i = 0; i < sizeof cov_labels / sizeof cov_labels[0]; i++) if (!covd[i]) { if (miss++ < 8) fprintf(stderr, "0x42F640 label %#x never reached\n", cov_labels[i]); }
        printf("0x42F640 label hits:"); for (unsigned i = 0; i < sizeof cov_labels / sizeof cov_labels[0]; i++) printf(" %x:%u", cov_labels[i], covd[i]); printf("\n");
        printf("0x42F640: %u visible, %u culled; labels reached %u of %u\n", culled[0], culled[1],
               (unsigned)(sizeof cov_labels / sizeof cov_labels[0]) - miss, (unsigned)(sizeof cov_labels / sizeof cov_labels[0]));
        if (miss) fail = 1;
    }
    return fail;
}
