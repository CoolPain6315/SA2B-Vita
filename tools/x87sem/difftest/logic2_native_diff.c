/* Differential test: the natives of runtime/native/sa2v_native_logic2.c (built as native_*) against the translated guest
 * functions (build/x87sem/lift/boot_<va>.sa2v.host.o) on random inputs, with the game executable's sections loaded, at
 * the control words the game uses (0x7F PC24, 0x27F PC53; 0x37F informational). Compared: the guest memory regions each
 * case names, all eight registers, the x87 TOP and ST0, the rounding mode, and a log of every faked call (registers, 8
 * stack dwords, a hash of the memory the stack arguments point to, the x87 arguments of the math fakes). Real translated
 * callees (0x48AF70, 0x77F3A0, 0x8287C0, 0x42DA00, 0x42DB70) are shared by both sides. (Setup cases 0, 2, 7, 9, 10 are
 * for 0x84D750, 0x845650, 0x5E3D90, 0x839FC0, 0x774340: written, not delivered - CRI natives on hold, 0x5E3D90 can loop.) Label coverage: every generated label must be reached.
 * Run: tools/x87sem/difftest/logic2_native_diff.sh [cases per function] */
#include <fenv.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "offsets_host.h"

typedef void *fn_t(void *, uint32_t, void *);
#define FN(v) fn_t sub_##v, native_##v;
FN(426d50) FN(48c5e0) FN(4f0000) FN(47ea90) FN(4273b0) FN(42ba60)
volatile uint8_t sa2v_preempt_flag;
volatile uint32_t sa2v_cur_fn;
void sa2v_preempt(void *s) { (void)s; }
void *__remill_function_return(void *s, uint32_t pc, void *m) { (void)s; (void)pc; return m; }
static unsigned jumps;
void *__remill_jump(void *s, uint32_t pc, void *m) { (void)s; fprintf(stderr, "unexpected jump to %08x\n", pc); jumps++; return m; }
double __sa2v_round24_wide(double v) {
    double a = v < 0 ? -v : v;
    if (!(a - a == 0) || a == 0) return v;
    double scale = 1;
    for (int i = 0; i < 9 && a >= 0x1p126; i++) { v *= 0x1p-128; a *= 0x1p-128; scale *= 0x1p128; }
    for (int i = 0; i < 9 && a < 0x1p-125; i++) { v *= 0x1p128; a *= 0x1p128; scale *= 0x1p-128; }
    if (!(a >= 0x1p-125 && a < 0x1p126)) return v * scale;
    return (double)(float)v * scale;
}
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

#define NF 6
#define MEM (48u << 20)   /* the guest globals reach 0x2670588 */

typedef struct { uint32_t va, r[8], st[8], argmem; uint64_t x87[2]; } call_rec;
static call_rec logv[2][256]; static unsigned nlog[2]; static int side;
static uint32_t greg(uint8_t *s, unsigned o) { uint32_t v; memcpy(&v, s + o, 4); return v; }
static void sreg(uint8_t *s, unsigned o, uint32_t v) { memcpy(s + o, &v, 4); }
static int isnanf32(uint32_t u) { return (u & 0x7F800000u) == 0x7F800000u && (u & 0x007FFFFFu); }
static uint32_t canon(uint32_t u) { return isnanf32(u) ? 0x7FC00000u : u; }
static uint32_t fake_common(void *state, uint32_t va, uint8_t *g) {
    uint8_t *s = state;
    const unsigned o[8] = {HOST_EAX, HOST_ECX, HOST_EDX, HOST_EBX, HOST_EBP, HOST_ESI, HOST_EDI, HOST_ESP};
    uint32_t h = va;
    if (nlog[side] < 256) {
        call_rec *c = &logv[side][nlog[side]++];
        memset(c, 0, sizeof *c);
        c->va = va;
        for (int i = 0; i < 8; i++) { c->r[i] = greg(s, o[i]); h = h * 31 + c->r[i]; }
        for (int i = 0; i < 8; i++) { memcpy(&c->st[i], g + c->r[7] + 4 * i, 4); c->st[i] = canon(c->st[i]); h = h * 17 + c->st[i]; }
        for (int a = 1; a < 8; a++) if (c->st[a] < MEM - 0x100) for (int i = 0; i < 0x40; i += 4) { uint32_t u; memcpy(&u, g + c->st[a] + i, 4); c->argmem = c->argmem * 31 + canon(u); }
    }
    sreg(s, HOST_ESP, greg(s, HOST_ESP) + 4);
    sreg(s, HOST_EAX, h ^ 0x1234); sreg(s, HOST_ECX, h * 3); sreg(s, HOST_EDX, h * 5);
    return h;
}
void *__remill_function_call(void *s, uint32_t pc, void *m) {
    fake_common(s, pc, m);
    if ((pc & 0xFFFFFF0Fu) == 0x00E00000u) sreg(s, HOST_ESP, greg(s, HOST_ESP) + 4 * ((pc >> 4) & 15));
    return m;
}
#define FAKE(va) void *sub_##va(void *s, uint32_t pc, void *m) { (void)pc; fake_common(s, 0x##va, m); return m; }
FAKE(47e960) FAKE(41f4e0)
/* x87-taking CRT math fakes: they log ST0/ST1, pop what the real routine pops and push a deterministic result */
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

/* label coverage of the generated natives (COVX hook; the list comes from the generated file) */
static const uint32_t cov_labels[] = {
#include "logic2_cov.h"
};
#define NCOV (sizeof cov_labels / sizeof cov_labels[0])
static uint8_t cov_hit[NCOV];
static uint8_t cov_map[0x1000000];
void logic_cov(uint32_t a) { cov_map[a & 0xFFFFFF] = 1; }

static uint8_t *g1, *g2;
static uint8_t s1[4096], s2[4096];
static uint32_t rng = 777;
static uint32_t rnd(void) { rng = rng * 1664525u + 1013904223u; return rng >> 8; }
static uint32_t rnd32(void) { return (rnd() << 16) ^ rnd(); }
static float fr(float lo, float hi) { return lo + (hi - lo) * (float)(rnd() & 0xFFFFF) / 1048575.0f; }
static void put32(uint32_t a, uint32_t v) { memcpy(g1 + a, &v, 4); memcpy(g2 + a, &v, 4); }
static void put16(uint32_t a, uint16_t v) { memcpy(g1 + a, &v, 2); memcpy(g2 + a, &v, 2); }
static void put8(uint32_t a, uint8_t v) { g1[a] = g2[a] = v; }
static void putf(uint32_t a, float v) { uint32_t u; memcpy(&u, &v, 4); put32(a, u); }
static float getf(uint32_t a) { float v; memcpy(&v, g1 + a, 4); return v; }
static void reg(unsigned off, uint32_t v) { memcpy(s1 + off, &v, 4); memcpy(s2 + off, &v, 4); }
static struct { uint32_t a, n; } rg[12]; static int nrg;
static void region(uint32_t a, uint32_t n) { rg[nrg].a = a; rg[nrg].n = n; nrg++; }
static uint8_t snap[12][0x3000];

static const uint32_t MAT = 0x00800000u, TAB = 0x00870000u, OUT = 0x00C00000u, OBJ = 0x00860000u, E = 0x00F00000u;
static void fill_random(uint32_t a, uint32_t n) { for (uint32_t i = 0; i < n; i += 4) put32(a + i, rnd32()); }
static float odd_float(void) {
    uint32_t u;
    switch (rnd() % 6) {
    case 0: u = 0x7F800001u | (rnd() & 0x3FFFFF); break;
    case 1: u = 0xFFC00000u | rnd(); break;
    case 2: u = rnd() & 1 ? 0x7F800000u : 0xFF800000u; break;
    case 3: u = rnd() % 0x00800000u | (rnd() & 1) << 31; break;
    case 4: u = (rnd() & 1) << 31; break;
    default: u = rnd() & 1 ? 0x7E000000u + rnd() % 0x01000000u : 0x01000000u + rnd() % 0x00800000u; break;
    }
    float f; memcpy(&f, &u, 4); return f;
}
static void fill_floats(uint32_t a, uint32_t n, float lo, float hi) {
    const int odd = rnd() % 6 == 0;
    for (uint32_t i = 0; i < n; i += 4) putf(a + i, odd && rnd() % 6 == 0 ? odd_float() : fr(lo, hi));
}
static void rand_matrix(uint32_t a) {
    for (int i = 0; i < 16; i++) putf(a + 4 * i, fr(-2.0f, 2.0f) * (i % 4 == 3 ? 50.0f : 1.0f));
    if (rnd() % 8 == 0) putf(a + 4 * (rnd() % 16), odd_float());
}

/* 0x48C5E0 triangle-skip statistics (F48_STAT in the native: 1-3 skip levels, 0 not classified, 4-6 runs) */
static unsigned long f48_st[8];
void f48_stat(int k) { f48_st[k & 7]++; }
static float edge_coord(void) {   /* the limits of f48_ok and values beyond them */
    static const uint32_t e[] = {0x00000000u, 0x2B800000u, 0x2B7FFFFFu, 0x2B800001u, 0x5E7FFFFFu, 0x5E800000u, 0x00000001u, 0x00654321u,
                                 0x7F800000u, 0x7FC00000u, 0x3F800000u, 0x42000000u};
    uint32_t u = e[rnd() % 12] | (rnd() & 1) << 31; float f; memcpy(&f, &u, 4); return f;
}
static float step_ulps(float v, int k) { uint32_t u; memcpy(&u, &v, 4); if (v != 0) u += (uint32_t)k; memcpy(&v, &u, 4); return v; }
/* 0x48C5E0 with garden-like meshes (2026-10-27, triangle skip): up to 200 triangles (node stride +-40h), most within 220
 * of the probe (candidates), some far, v0 on the 220 sphere to a few ulps, triangles around the probe (hits), the probe on
 * an edge or vertex of a projection, grid coordinates (exact zeros), coordinates at and beyond the f48_ok limits, another
 * threshold at [0x905B90] in some cases, and a node on the frame slots in some */
static uint32_t setup_mesh(void) {
    const uint32_t P = 0x00BE0000u, N = 0x00BE1000u, PL = 0x00BE2000u;
    fill_random(P, 0x100);
    float p[3];
    const int grid = rnd() % 4 == 0;
    for (int c = 0; c < 3; c++) { p[c] = rnd() % 16 ? fr(-300.0f, 300.0f) : edge_coord(); if (grid && rnd() % 2) p[c] = (float)(int)p[c]; putf(P + 4 * c, p[c]); }
    const uint32_t id = rnd() % 4;
    reg(HOST_EDI, P); reg(HOST_EDX, id);
    const uint32_t nn = 1 + rnd() % 3;
    put32(0x01A5A400u, N);
    for (uint32_t i = 0; i < nn; i++) { put32(N + 0x40 * i, i + 1 < nn ? N + 0x40 * (i + 1) : 0); put32(N + 0x40 * i + 8, i + 1 == nn || rnd() % 3 == 0 ? id : id + 1); put32(N + 0x40 * i + 0x0C, rnd32()); put32(N + 0x40 * i + 0x10, PL); }
    const uint32_t np = 1 + rnd() % (rnd() % 4 ? 200 : 8);
    const int down = rnd() % 2;
    const float T = rnd() % 12 ? 48400.0f : rnd() % 3 ? fr(0.0f, 1e5f) : edge_coord();
    putf(0x00905B90u, T);
    const float R = sqrtf(48400.0f);
    /* sometimes the whole scene scaled to tiny (products below float's normal range) or huge (near overflow) values,
     * outside the f48_ok limits: the exact path must run */
    const float scale = rnd() % 24 ? 1.0f : rnd() % 2 ? 0x1p-72f : 0x1p54f;
    if (scale != 1.0f) for (int c = 0; c < 3; c++) putf(P + 4 * c, p[c] * scale);
    uint32_t prev = 0;
    for (uint32_t i = 0; i < np; i++) {
        const uint32_t q = down ? PL + 0x40 * (np - 1 - i) : PL + 0x40 * i;
        fill_random(q, 0x40);
        if (prev) put32(prev, q);
        put32(q, 0); prev = q;
        float v[9];
        const unsigned k = rnd() % 16;
        const float sp = k >= 14 ? 30.0f : k >= 7 && k <= 8 ? 2000.0f : 200.0f;
        for (int c = 0; c < 9; c++) v[c] = p[c % 3] + fr(-sp, sp);
        if (k == 9) {   /* around the probe in every projection: d2 = -(a d0 + b d1) */
            float d0[3], d1[3]; const float a = fr(0.2f, 3.0f), b = fr(0.2f, 3.0f), s = rnd() % 2 ? 1.0f : 8.0f;
            for (int c = 0; c < 3; c++) { d0[c] = fr(-20.0f, 20.0f) * s; d1[c] = fr(-20.0f, 20.0f) * s; }
            for (int c = 0; c < 3; c++) { v[c] = p[c] + d0[c]; v[3 + c] = p[c] + d1[c]; v[6 + c] = p[c] - (a * d0[c] + b * d1[c]); }
        } else if (k == 10) {   /* v0 on the threshold sphere (x; x and z; x, z and y), a few ulps either side */
            const int m = rnd() % 3; float d[3] = {0, 0, 0};
            if (m == 0) d[0] = R;
            else if (m == 1) { d[0] = fr(0.0f, R); d[2] = sqrtf(48400.0f - d[0] * d[0]); }
            else { d[0] = fr(0.0f, 150.0f); d[2] = fr(0.0f, sqrtf(48400.0f - d[0] * d[0])); d[1] = sqrtf(48400.0f - d[0] * d[0] - d[2] * d[2]); }
            for (int c = 0; c < 3; c++) { v[c] = p[c] + (rnd() % 2 ? d[c] : -d[c]); if (d[c] != 0) v[c] = step_ulps(v[c], (int)(rnd() % 7) - 3); }
        } else if (k == 11) {   /* the probe on a vertex or edge line of a projection, or a degenerate triangle */
            switch (rnd() % 4) {
            case 0: for (int c = 0; c < 3; c++) if (rnd() % 2) v[3 * (rnd() % 3) + c] = p[c]; break;
            case 1: { const int a = rnd() % 3, b = (a + 1 + rnd() % 2) % 3; for (int c = 0; c < 3; c++) v[3 * b + c] = 2.0f * p[c] - v[3 * a + c]; break; }
            case 2: for (int c = 0; c < 3; c++) v[3 + c] = v[c]; break;
            default: { const int c = rnd() % 3; v[c] = v[3 + c] = v[6 + c] = p[c]; break; }
            }
        } else if (k == 12) {   /* coordinates at the guard limits */
            for (unsigned j = 1 + rnd() % 3; j; j--) v[rnd() % 9] = edge_coord();
        } else if (k == 13 || grid) {
            for (int c = 0; c < 9; c++) v[c] = (float)(int)v[c];
        }
        for (int c = 0; c < 9; c++) putf(q + 0x18 + 4 * c, v[c] * scale);
    }
    uint32_t PR = P;
    switch (rnd() % 40) {   /* the frame slots [esp+8 .. esp+24h) (ESP = E - 50h in the loop) under a node or the probe */
    case 0: {   /* a last node at [esp+10h]: its next pointer is the result flag (0, or 1 after a hit) */
        const uint32_t q = E - 0x40;
        for (int c = 0; c < 9; c++) putf(q + 0x18 + 4 * c, p[c % 3] + fr(-100.0f, 100.0f));
        if (prev) put32(prev, q);
        if (getenv("LOGIC_TRACE")) fprintf(stderr, "  node on the frame slots at %x\n", q);
        break;
    }
    case 1:     /* the probe on the slots: the original's slot stores move it */
        PR = E - 0x48 + 4 * (rnd() % 6);
        for (int c = 0; c < 3; c++) putf(PR + 4 * c, p[c]);
        reg(HOST_EDI, PR);
        if (getenv("LOGIC_TRACE")) fprintf(stderr, "  probe on the frame slots at %x\n", PR);
        break;
    default: break;
    }
    for (int k = 0; k < 6; k++) if (rnd() % 3 == 0) { put32(PR + 0x0C + 0x20 * k, rnd() % 2); putf(PR + 0x1C + 0x20 * k, p[k / 2] + fr(-30.0f, 30.0f)); }
    put32(0x01D19BA4u, rnd() & 1);
    if (getenv("LOGIC_TRACE")) fprintf(stderr, "  mesh: %u triangles, T %g, probe %g %g %g\n", np, (double)T, (double)p[0], (double)p[1], (double)p[2]);
    region(P, 0x100); region(E - 0x60, 0x68); if (PR != P) region(PR, 0x100);
    return 0x48c5e0;
}

static uint32_t setup(int f) {
    nrg = 0;
    memset(s1, 0, sizeof s1);
    reg(HOST_ESP, E); put32(E, 0x401000);
    reg(HOST_EAX, rnd32()); reg(HOST_EBX, rnd32()); reg(HOST_EBP, rnd32()); reg(HOST_ESI, rnd32()); reg(HOST_EDI, rnd32());
    reg(HOST_EDX, rnd32()); reg(HOST_ECX, rnd32());
    fill_random(E - 0x200, 0x200);     /* stale frame */
    fill_random(E + 4, 0x40);
    switch (f) {
    case 0: {   /* 0x84D750 CRI synthesis loop (cdecl): [E+4] input (33 floats), [E+8] coefficient table, [E+0Ch] output */
        const uint32_t IN = TAB, CO = TAB + 0x400, O = OUT;
        const float sc = rnd() % 2 ? 1.0f : 32768.0f;
        fill_floats(IN, 0x100, -sc, sc); fill_floats(CO, 0x2000, -1.0f, 1.0f); fill_random(O, 0x200);
        put32(E + 4, IN); put32(E + 8, CO); put32(E + 0xc, O);
        region(O, 0x200); region(E - 0x40, 0x60);
        return 0x84d750;
    }
    case 1: case 6: {   /* 0x426D50: [0x1A557FC] matrix x ecx vector -> edx; 0x4273B0 njCalcVector: ecx matrix, eax vector, edx out */
        rand_matrix(MAT); fill_floats(TAB, 16, -100.0f, 100.0f); fill_random(OUT, 0x20);
        if (f == 1) { put32(0x01A557FCu, MAT); reg(HOST_ECX, TAB); reg(HOST_EDX, rnd() % 8 ? OUT : TAB); }
        else { reg(HOST_ECX, MAT); reg(HOST_EAX, TAB); reg(HOST_EDX, rnd() % 8 ? OUT : TAB); }
        region(OUT, 0x20); region(TAB, 0x20); region(E - 0x40, 0x60);
        return f == 1 ? 0x426d50 : 0x4273b0;
    }
    case 2: {   /* 0x845650 CRI voice smoothing: ecx voice (ebp = ecx + 28h the mixer-side copy); flag words and bytes */
        const uint32_t V = OBJ;
        fill_floats(V, 0x800, -2.0f, 2.0f);
        for (int i = 0; i < 16; i++) put32(V + 4 * (rnd() % 0x200), rnd32());          /* some integer fields */
        put8(V + 0x389, rnd() % 2 ? 0 : (uint8_t)rnd());
        put32(V + 0x28 + 0x398, rnd() % 4 ? rnd() & 7 : rnd32());
        put32(V + 0x28 + 0x39c, rnd() % 2 ? 0 : rnd32());
        put32(V + 0x28 + 0x3a4, rnd() % 4 ? rnd() & 0x7F : rnd32());
        for (int i = 0; i < 8; i++) put8(V + 0x28 + 0x3a8 + i, rnd() % 2 ? 0 : (uint8_t)rnd());
        put32(V + 0x470, rnd32()); put32(V + 0x28 + 0x98, rnd32());
        reg(HOST_ECX, V);
        region(V, 0x800); region(E - 0x40, 0x60);
        return 0x845650;
    }
    case 3:
        if (rnd() % 2) return setup_mesh();
        /* fall through */
    case 33: {   /* 0x48C5E0 ground collision: edi probe {position, six side records}, edx id; polygon list at [0x1A5A400] */
        const uint32_t P = 0x00BE0000u, N = 0x00BE1000u, PL = 0x00BE2000u;
        putf(0x00905B90u, 48400.0f);   /* the threshold (setup_mesh varies it) */
        fill_random(P, 0x100); fill_floats(P, 12, -100.0f, 100.0f);
        const uint32_t id = rnd() % 4;
        reg(HOST_EDI, P); reg(HOST_EDX, id);
        const uint32_t nn = rnd() % 4;
        put32(0x01A5A400u, nn ? N : 0);
        for (uint32_t i = 0; i < nn; i++) { put32(N + 0x40 * i, i + 1 < nn ? N + 0x40 * (i + 1) : 0); put32(N + 0x40 * i + 8, rnd() % 4 ? id : rnd() % 4); put32(N + 0x40 * i + 0x0C, rnd32()); put32(N + 0x40 * i + 0x10, rnd() % 6 ? PL : 0); }
        const uint32_t np = 1 + rnd() % 6;
        float p[3]; for (int c = 0; c < 3; c++) p[c] = getf(P + 4 * c);
        for (uint32_t i = 0; i < np; i++) {
            const uint32_t q = PL + 0x40 * i;
            fill_random(q, 0x40);
            put32(q, i + 1 < np ? q + 0x40 : 0);
            float v[9];
            if (rnd() % 3) {   /* a triangle around the probe in every projection: d2 = -(a d0 + b d1) */
                float d0[3], d1[3]; const float a = fr(0.2f, 3.0f), b = fr(0.2f, 3.0f), s = rnd() % 2 ? 1.0f : 8.0f;
                for (int c = 0; c < 3; c++) { d0[c] = fr(-20.0f, 20.0f) * s; d1[c] = fr(-20.0f, 20.0f) * s; }
                for (int c = 0; c < 3; c++) { v[c] = p[c] + d0[c]; v[3 + c] = p[c] + d1[c]; v[6 + c] = p[c] - (a * d0[c] + b * d1[c]); }
                if (rnd() % 2) for (int c = 0; c < 3; c++) { const float t = v[3 + c]; v[3 + c] = v[6 + c]; v[6 + c] = t; }
            } else for (int c = 0; c < 9; c++) v[c] = p[c % 3] + fr(-260.0f, 260.0f) * (rnd() % 3 ? 1.0f : 0.3f);
            switch (rnd() % 8) {   /* flat in one axis, degenerate */
            case 1: v[1] = v[4] = v[7]; break;
            case 2: v[0] = v[3] = v[6]; break;
            case 3: v[2] = v[5] = v[8]; break;
            case 4: v[3] = v[0]; v[4] = v[1]; v[5] = v[2]; break;
            default: break;
            }
            for (int c = 0; c < 9; c++) putf(q + 0x18 + 4 * c, v[c]);
        }
        for (int k = 0; k < 6; k++) if (rnd() % 3 == 0) { put32(P + 0x0C + 0x20 * k, rnd() % 2); putf(P + 0x1C + 0x20 * k, getf(P + 4 * (k / 2)) + fr(-30.0f, 30.0f)); }
        put32(0x01D19BA4u, rnd() & 1);
        region(P, 0x100); region(E - 0x60, 0x68);
        return 0x48c5e0;
    }
    case 4: {   /* 0x4F0000 range test: edx -> {A position, B (+8 range), -, C -> position} */
        const uint32_t S = TAB, A = TAB + 0x40, B = TAB + 0x80, C = TAB + 0xC0;
        fill_floats(A, 12, -50.0f, 50.0f); fill_floats(C, 12, -50.0f, 50.0f); fill_random(B, 0x10);
        float d2 = 0; for (int c = 0; c < 3; c++) { const float d = getf(C + 4 * c) - getf(A + 4 * c); d2 += d * d; }
        putf(B + 8, rnd() % 4 == 0 ? d2 : rnd() % 8 == 0 ? odd_float() : d2 * fr(0.5f, 1.5f));
        put32(S, A); put32(S + 4, B); put32(S + 8, rnd32()); put32(S + 0xc, C);
        reg(HOST_EDX, S);
        region(E - 0x40, 0x60);
        return 0x4f0000;
    }
    case 5: {   /* 0x47EA90 sphere overlap: eax / edx objects (+34h -> record {+14h position, +2Ch -> +8 radius}), calls 0x47E960 */
        const uint32_t O1 = TAB, O2 = TAB + 0x40, R1 = TAB + 0x80, R2 = TAB + 0x100, X1 = TAB + 0x180, X2 = TAB + 0x1C0;
        fill_random(TAB, 0x200);
        put32(O1 + 0x34, R1); put32(O2 + 0x34, R2); put32(R1 + 0x2c, X1); put32(R2 + 0x2c, X2);
        fill_floats(R1 + 0x14, 12, -30.0f, 30.0f); fill_floats(R2 + 0x14, 12, -30.0f, 30.0f);
        putf(X1 + 8, rnd() % 8 ? fr(0.0f, 30.0f) : odd_float()); putf(X2 + 8, fr(0.0f, 30.0f));
        reg(HOST_EAX, O1); reg(HOST_EDX, O2);
        region(E - 0x40, 0x60);
        return 0x47ea90;
    }
    case 7: {   /* 0x5E3D90 path follower: eax -> {word flag, word count, +8 points}, [E+4] -> index, [E+8] -> t,
                 * [E+0Ch] distance, [E+10h] -> output position; 0x774340 point lookup, 0x77FBD0 distance (real) */
        const uint32_t H = TAB, PT = TAB + 0x100, IX = OUT, TT = OUT + 0x10, OV = OUT + 0x20;
        const uint32_t cnt = 2 + rnd() % 8;
        fill_random(H, 0x10); put16(H, rnd() % 8 ? 0 : (uint16_t)rnd()); put16(H + 2, (uint16_t)cnt); put32(H + 8, PT);
        float q[3] = {fr(-100.0f, 100.0f), fr(-100.0f, 100.0f), fr(-100.0f, 100.0f)};
        for (uint32_t i = 0; i < cnt + 2; i++) {
            for (int c = 0; c < 3; c++) { putf(PT + 12 * i + 4 * c, q[c]); q[c] += (rnd() % 2 ? 1.0f : -1.0f) * fr(1.0f, 40.0f); }
        }
        put32(IX, (uint32_t)((int32_t)(rnd() % (cnt + 3)) - 1)); putf(TT, rnd() % 6 ? fr(0.0f, 0.999f) : 0.0f);   /* t = 1 past the end can loop forever at PC64 (both sides) */
        fill_random(OV, 0x10);
        putf(E + 0xc, rnd() % 8 == 0 ? 0.0f : fr(-120.0f, 120.0f));
        put32(E + 4, IX); put32(E + 8, TT); put32(E + 0x10, OV);
        reg(HOST_EAX, H);
        if (getenv("LOGIC_TRACE")) { fprintf(stderr, "  cnt %u idx %d t %g dist %g flag %04x pts", cnt, (int)greg(g1, IX), getf(TT), getf(E + 0xc), (unsigned)(g1[H] | g1[H + 1] << 8)); for (uint32_t i = 0; i < 3 * (cnt + 2); i++) fprintf(stderr, " %g", getf(PT + 4 * i)); fprintf(stderr, "\n"); }
        region(OUT, 0x40); region(E - 0x60, 0x80);
        return 0x5e3d90;
    }
    case 8: {   /* 0x42BA60 colour setter: [E+4] ARGB; [0x25F02D8] bits 10h/20h pick the path; colour at 0x25EFFD0 */
        put32(E + 4, rnd32());
        put8(0x025F02D8u, (uint8_t)(rnd() & ~0x30u) | (uint8_t)((rnd() % 3) << 4));
        fill_floats(0x025EFFD0u, 16, -0.5f, 1.5f);
        fill_random(0x01934740u, 4);
        region(0x01934740u, 4); region(0x025EFFD0u, 16); region(E - 0x40, 0x60);
        return 0x42ba60;
    }
    case 9: {   /* 0x839FC0 filter step (thiscall, ret 8): ecx state (+B0h sums, +D0h gains), [E+4] -> 8 inputs, [E+8] -> 8 decays */
        fill_floats(OBJ, 0x100, -2.0f, 2.0f); fill_floats(TAB, 0x20, -2.0f, 2.0f); fill_floats(TAB + 0x40, 0x20, 0.0f, 1.0f);
        reg(HOST_ECX, OBJ); put32(E + 4, TAB); put32(E + 8, TAB + 0x40);
        region(OBJ, 0x100); region(E - 0x40, 0x60);
        return 0x839fc0;
    }
    case 10: {  /* 0x774340 path point: eax index, ecx count, edx points, esi output (extrapolates before 0 / after count-1) */
        const uint32_t cnt = 2 + rnd() % 8, PT = TAB, OV = OUT;
        fill_floats(PT, 12 * (cnt + 1), -100.0f, 100.0f); fill_random(OV, 0x10);
        if (rnd() % 8 == 0) for (int c = 0; c < 3; c++) putf(PT + 4 * c, getf(PT + 0x18 + 4 * c));   /* zero-length end segment */
        reg(HOST_EAX, (uint32_t)((int32_t)(rnd() % (cnt + 6)) - 3)); reg(HOST_ECX, cnt); reg(HOST_EDX, PT); reg(HOST_ESI, OV);
        region(OV, 0x10); region(E - 0x60, 0x80);
        return 0x774340;
    }
    }
    return 0;
}

int main(int argc, char **argv) {
    const unsigned cases = argc > 1 ? (unsigned)atoi(argv[1]) : 3000;
    setvbuf(stdout, NULL, _IONBF, 0);
    g1 = calloc(1, MEM); g2 = calloc(1, MEM);
    { extern int sa2v_f48_mode; const char *e48 = getenv("F48_MODE"); if (e48) { sa2v_f48_mode = atoi(e48); fprintf(stderr, "F48_MODE %d\n", sa2v_f48_mode); } }
    {   /* the game executable's sections (constants, tables, initial globals): sonic2app.exe, read only */
        const char *exe = argc > 2 ? argv[2] : "game-files/steam/sonic2app.exe.unpacked.exe";
        FILE *fx = fopen(exe, "rb"); if (!fx) { fprintf(stderr, "cannot open %s\n", exe); return 2; }
        fseek(fx, 0, SEEK_END); const long n = ftell(fx); fseek(fx, 0, SEEK_SET);
        uint8_t *b = malloc((size_t)n); if (fread(b, 1, (size_t)n, fx) != (size_t)n) return 2; fclose(fx);
        uint32_t pe, base; uint16_t ns, opt; memcpy(&pe, b + 0x3C, 4); memcpy(&ns, b + pe + 6, 2); memcpy(&opt, b + pe + 20, 2); memcpy(&base, b + pe + 52, 4);
        for (unsigned i = 0; i < ns; i++) {
            const uint8_t *o = b + pe + 24 + opt + 40 * i; uint32_t vs, va, rs, ro;
            memcpy(&vs, o + 8, 4); memcpy(&va, o + 12, 4); memcpy(&rs, o + 16, 4); memcpy(&ro, o + 20, 4);
            const uint32_t len = rs < vs ? rs : vs;
            if (base + va + len <= MEM) { memcpy(g1 + base + va, b + ro, len); memcpy(g2 + base + va, b + ro, len); }
        }
        free(b);
    }
    const uint16_t cws[3] = {0x007F, 0x027F, 0x037F};
    static const char *names[NF] = {"0x426D50 vector x current matrix", "0x48C5E0 ground collision response", "0x4F0000 range test",
        "0x47EA90 sphere overlap", "0x4273B0 njCalcVector", "0x42BA60 colour setter"};
    static const int cs[NF] = {1, 3, 4, 5, 6, 8};   /* setup() case of each */
    fn_t *tr[NF] = {sub_426d50, sub_48c5e0, sub_4f0000, sub_47ea90, sub_4273b0, sub_42ba60};
    fn_t *na[NF] = {native_426d50, native_48c5e0, native_4f0000, native_47ea90, native_4273b0, native_42ba60};
    int fail = 0; const int trace = getenv("LOGIC_TRACE") != NULL;
    const int only = getenv("LOGIC_ONLY") ? atoi(getenv("LOGIC_ONLY")) : -1;
    for (int f = 0; f < NF; f++) {
        if (only >= 0 && f != only) continue;
        double ns_tr = 0, ns_na = 0;
        unsigned bad[3] = {0, 0, 0}, runs[3] = {0, 0, 0}, wrote = 0, calls = 0, nanonly = 0, badmark = 0;
        for (unsigned c = 0; c < 3 * cases; c++) {
            const int ci = c % 3; const uint16_t cw = cws[ci];
            const uint32_t pc = setup(cs[f]);
            memcpy(s1 + HOST_FPU_CW, &cw, 2);
            memcpy(s2, s1, sizeof s1);
            for (int r = 0; r < nrg; r++) { memcpy(g2 + rg[r].a, g1 + rg[r].a, rg[r].n); memcpy(snap[r], g1 + rg[r].a, rg[r].n); }
            nlog[0] = nlog[1] = 0;
            if (trace) fprintf(stderr, "case %d/%u pc %x cw %x\n", f, c, pc, cw);
            struct timespec q0, q1, q2;
            clock_gettime(CLOCK_MONOTONIC, &q0);
            side = 0; tr[f](s1, pc, g1);
            clock_gettime(CLOCK_MONOTONIC, &q1);
            side = 1; sa2v_cur_fn = 0; na[f](s2, pc, g2);
            clock_gettime(CLOCK_MONOTONIC, &q2);
            ns_tr += (q1.tv_sec - q0.tv_sec) * 1e9 + (q1.tv_nsec - q0.tv_nsec); ns_na += (q2.tv_sec - q1.tv_sec) * 1e9 + (q2.tv_nsec - q1.tv_nsec);
            if (sa2v_cur_fn != pc) badmark++;
            int diff = 0, w = 0;
            for (int r = 0; r < nrg; r++) {
                if (memcmp(g1 + rg[r].a, g2 + rg[r].a, rg[r].n)) {
                    for (uint32_t o = 0; o < rg[r].n; o += 4) {
                        uint32_t a = 0, b = 0; const uint32_t k = rg[r].n - o < 4 ? rg[r].n - o : 4;
                        memcpy(&a, g1 + rg[r].a + o, k); memcpy(&b, g2 + rg[r].a + o, k);
                        if (a == b) continue;
                        if (k == 4 && isnanf32(a) && isnanf32(b)) nanonly++;
                        else diff = 1;
                    }
                }
                if (memcmp(g1 + rg[r].a, snap[r], rg[r].n)) w = 1;
            }
            const unsigned regs[8] = {HOST_EAX, HOST_ECX, HOST_EDX, HOST_EBX, HOST_ESP, HOST_EBP, HOST_ESI, HOST_EDI};
            for (int i = 0; i < 8; i++) if (memcmp(s1 + regs[i], s2 + regs[i], 4)) {
                /* a register reloaded from a frame slot that held a float NaN (EBP popped from a slot the probe-on-the-frame
                 * case overwrote): the NaN-only allowance of the memory compare */
                uint32_t a, b; memcpy(&a, s1 + regs[i], 4); memcpy(&b, s2 + regs[i], 4);
                if (isnanf32(a) && isnanf32(b)) nanonly++; else diff = 1;
            }
            if (memcmp(s1 + HOST_FPU_CW, s2 + HOST_FPU_CW, 2)) diff = 1;
            {
                uint16_t w1, w2; memcpy(&w1, s1 + HOST_FPU_SW, 2); memcpy(&w2, s2 + HOST_FPU_SW, 2);
                if ((w1 ^ w2) & 0x3800) diff = 1;
                const unsigned t1 = (w1 >> 11) & 7;
                if ((t1 != 0 || ((w2 >> 11) & 7) != 0) && memcmp(s1 + HOST_ST0 + HOST_ST_STRIDE * t1, s2 + HOST_ST0 + HOST_ST_STRIDE * t1, 8)) diff = 1;
            }
            if (nlog[0] != nlog[1] || memcmp(logv[0], logv[1], nlog[0] * sizeof(call_rec))) {
                diff = 1;
                if (ci < 2 && bad[ci] < 3) {
                    fprintf(stderr, "call logs differ (%u/%u calls)\n", nlog[0], nlog[1]);
                    for (unsigned q = 0; q < nlog[0] && q < nlog[1]; q++) if (memcmp(&logv[0][q], &logv[1][q], sizeof(call_rec))) {
                        for (int sd = 0; sd < 2; sd++) { const call_rec *k = &logv[sd][q]; fprintf(stderr, "  #%u va %06x eax %08x ecx %08x edx %08x ebx %08x ebp %08x esi %08x edi %08x esp %08x st %08x %08x %08x %08x am %08x\n", q, k->va, k->r[0], k->r[1], k->r[2], k->r[3], k->r[4], k->r[5], k->r[6], k->r[7], k->st[0], k->st[1], k->st[2], k->st[3], k->argmem); }
                        break;
                    }
                }
            }
            calls += nlog[0];
            if (fegetround() != FE_TONEAREST) { diff = 1; fesetround(FE_TONEAREST); }
            if (nlog[0]) w = 1;
            if (cs[f] == 4 || cs[f] == 5) w = 1;   /* result in EAX only (checked with the registers) */
            runs[ci]++; wrote += w;
            if (diff && bad[ci]++ < 3 && ci < 2) {
                fprintf(stderr, "%s cw %04x case %u differs:", names[f], cw, c);
                for (int i = 0; i < 8; i++) { uint32_t a, b; memcpy(&a, s1 + regs[i], 4); memcpy(&b, s2 + regs[i], 4); if (a != b) fprintf(stderr, " reg%d %08x/%08x", i, a, b); }
                for (int r = 0; r < nrg; r++) for (uint32_t o = 0; o + 4 <= rg[r].n; o += 4)
                    if (memcmp(g1 + rg[r].a + o, g2 + rg[r].a + o, 4)) { uint32_t a, b; memcpy(&a, g1 + rg[r].a + o, 4); memcpy(&b, g2 + rg[r].a + o, 4); fprintf(stderr, " [%08x] %08x/%08x", rg[r].a + o, a, b); break; }
                fprintf(stderr, "\n");
            }
        }
        printf("%s: PC24 %u cases, %u differ; PC53 %u cases, %u differ; PC64 %u cases, %u differ (informational); "
               "output written in %u cases, %u faked calls; NaN-only (payload/kind) dwords %u; sa2v_cur_fn wrong after %u\n",
               names[f], runs[0], bad[0], runs[1], bad[1], runs[2], bad[2], wrote, calls, nanonly, badmark);
        if (cs[f] == 3) printf("  0x48C5E0 skip: classified level 1 %lu, 2 %lu, 3 %lu, not classified %lu; runs: none %lu, replay from the first %lu, from a later triangle %lu\n",
                               f48_st[1], f48_st[2], f48_st[3], f48_st[0], f48_st[4], f48_st[5], f48_st[6]);
        if (getenv("LOGIC_BENCH")) printf("  host time per call (callees included): translated %.0f ns, native %.0f ns\n", ns_tr / (3 * cases), ns_na / (3 * cases));
        if (bad[0] || bad[1] || !wrote || badmark) fail = 1;
    }
    static const uint32_t known[] = {0};
    for (unsigned i = 0; i < NCOV; i++) cov_hit[i] = cov_map[cov_labels[i] & 0xFFFFFF];
    unsigned miss = 0;
    for (unsigned i = 0; i < NCOV; i++) if (!cov_hit[i]) { if (miss++ < 200) fprintf(stderr, "label 0x%x never reached\n", cov_labels[i]); }
    (void)known;
    printf("label coverage: %u of %u generated labels reached\n", (unsigned)(NCOV - miss), (unsigned)NCOV);
    if ((miss && only < 0) || jumps) fail = 1;
    { extern uint64_t sa2v_f48_stat[8]; extern int sa2v_f48_mode; if (sa2v_f48_mode == 2 || sa2v_f48_mode == 5) { printf("F48 verify (mode %d, batched or integer vs scalar classification): calls %llu mismatches %llu\n", sa2v_f48_mode, (unsigned long long)sa2v_f48_stat[0], (unsigned long long)sa2v_f48_stat[1]); if (sa2v_f48_stat[1]) fail = 1; } }
    printf(fail ? "FAIL\n" : "PASS\n");
    return fail;
}
