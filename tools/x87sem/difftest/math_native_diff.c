/* Differential test: the natives of runtime/native/sa2v_native_math.c (built as native_*) against the translated guest
 * functions (build/x87sem/lift/boot_<va>.sa2v.host.o) on random inputs, with the game executable's sections loaded (constants,
 * tables, initial globals), at the control words the game uses (0x7F PC24 main thread, 0x27F PC53; 0x37F informational).
 * Compared after every case: the guest memory regions each case names, all eight registers, the control word, the x87
 * TOP, the live x87 registers (ST0 for the ST-out functions, the caller's values left below them), the host rounding
 * mode, and a log of every faked call (registers, 8 stack dwords, a hash of what the stack arguments point to, ST0).
 * Label coverage: every generated label must be reached (except the ones listed as unreachable, with the reason).
 * _CIsqrt 0x8290A0 also runs under unusual control words (precision exception unmasked, directed rounding) and with
 * NaN / infinite / negative / denormal arguments, which take the guest's own path through the translated CRT helpers.
 * Run: tools/x87sem/difftest/math_native_diff.sh [cases per function and control word]
 * MATH_ONLY=n: one function; MATH_MUTANT=1: expect every function to differ (mutation check build). */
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
FN(41ae60) FN(42db70) FN(42ac30) FN(77fbd0) FN(8290a0)
volatile uint8_t sa2v_preempt_flag;
volatile uint32_t sa2v_cur_fn;
void sa2v_preempt(void *s) { (void)s; }
void *__remill_function_return(void *s, uint32_t pc, void *m) { (void)s; (void)pc; return m; }
static unsigned jumps;
void *__remill_jump(void *s, uint32_t pc, void *m) { (void)s; fprintf(stderr, "unexpected jump to %08x\n", pc); jumps++; return m; }
void *__remill_missing_block(void *s, uint32_t pc, void *m) { (void)s; fprintf(stderr, "missing block %08x\n", pc); jumps++; return m; }
void *__remill_error(void *s, uint32_t pc, void *m) { (void)s; fprintf(stderr, "remill error %08x\n", pc); jumps++; return m; }

/* x87 runtime pieces the lifted code needs (host versions, as in misc_native_diff.c) */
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
static int fe_from_x86(int x) { return (x & 1 ? FE_INVALID : 0) | (x & 4 ? FE_DIVBYZERO : 0) | (x & 8 ? FE_OVERFLOW : 0) | (x & 16 ? FE_UNDERFLOW : 0) | (x & 32 ? FE_INEXACT : 0); }
static int fe_to_x86(int f) { return (f & FE_INVALID ? 1 : 0) | (f & FE_DIVBYZERO ? 4 : 0) | (f & FE_OVERFLOW ? 8 : 0) | (f & FE_UNDERFLOW ? 16 : 0) | (f & FE_INEXACT ? 32 : 0); }
int sa2_x87_fetestexcept(int x86) { return fe_to_x86(fetestexcept(fe_from_x86(x86))); }
int sa2_x87_feraiseexcept(int x86) { return feraiseexcept(fe_from_x86(x86)); }
void *__remill_read_memory_f80_dbl(void *m, uint32_t a, uint8_t *out) {
    long double ld = 0; memcpy(&ld, (uint8_t *)m + a, 10);
    double d = (double)ld; memset(out, 0, 16); memcpy(out, &d, 8); return m;
}

#define NF 5
#define MEM 0x02800000u   /* the image ends at 0x2775000 */

typedef struct { uint32_t va, r[8], st[8], argmem; uint64_t st0; } call_rec;
static call_rec logv[2][512]; static unsigned nlog[2]; static int side;
static uint32_t greg(const uint8_t *s, unsigned o) { uint32_t v; memcpy(&v, s + o, 4); return v; }
static void sreg(uint8_t *s, unsigned o, uint32_t v) { memcpy(s + o, &v, 4); }
static int isnanf32(uint32_t u) { return (u & 0x7F800000u) == 0x7F800000u && (u & 0x007FFFFFu); }
static uint32_t canon(uint32_t u) { return isnanf32(u) ? 0x7FC00000u : u; }
static unsigned x87_top(const uint8_t *s) { uint16_t w; memcpy(&w, s + HOST_FPU_SW, 2); return (w >> 11) & 7; }
static uint32_t fake_common(void *state, uint32_t va, uint8_t *g) {
    uint8_t *s = state;
    const unsigned o[8] = {HOST_EAX, HOST_ECX, HOST_EDX, HOST_EBX, HOST_EBP, HOST_ESI, HOST_EDI, HOST_ESP};
    uint32_t h = va;
    if (nlog[side] < 512) {
        call_rec *c = &logv[side][nlog[side]++];
        memset(c, 0, sizeof *c);
        c->va = va;
        for (int i = 0; i < 8; i++) { c->r[i] = greg(s, o[i]); h = h * 31 + c->r[i]; }
        for (int i = 0; i < 8; i++) { memcpy(&c->st[i], g + c->r[7] + 4 * i, 4); c->st[i] = canon(c->st[i]); h = h * 17 + c->st[i]; }
        for (int a = 1; a < 8; a++) if (c->st[a] < MEM - 0x100) for (int i = 0; i < 0x40; i += 4) { uint32_t u; memcpy(&u, g + c->st[a] + i, 4); c->argmem = c->argmem * 31 + canon(u); }
        double d; memcpy(&d, s + HOST_ST0 + HOST_ST_STRIDE * x87_top(s), 8); if (d != d) d = NAN;
        memcpy(&c->st0, &d, 8); h ^= (uint32_t)(c->st0 ^ (c->st0 >> 32));
    }
    sreg(s, HOST_ESP, greg(s, HOST_ESP) + 4);
    sreg(s, HOST_EAX, h ^ 0x1234); sreg(s, HOST_ECX, h * 3); sreg(s, HOST_EDX, h * 5);
    return h;
}
void *__remill_function_call(void *s, uint32_t pc, void *m) { fake_common(s, pc, m); return m; }
#define FAKE(va) void *sub_##va(void *s, uint32_t pc, void *m) { (void)pc; fake_common(s, 0x##va, m); return m; }
#ifndef REAL_ERR
FAKE(82c1b7)   /* the CRT's math error handler (_87except path): net x87 effect 0, logged with its ST0 */
#else
/* REAL_ERR: 0x82C1B7 -> 0x82E49B (_umatherr-like) -> _handle_exc 0x7BD6FC / _set_statfp 0x7BDCA0 / _ctrlfp 0x7BDC77 /
 * errno 0x7BD8DE / cookie check 0x7A597F are the translated ones; what the inexact (EAX = 8) path never reaches is
 * faked and logged: _raise_exc 0x7BD6D9, matherr 0x7B7846, _errno 0x7A917C, __report_gsfailure 0x7AC061 */
FAKE(7bd6d9) FAKE(7b7846) FAKE(7ac061) FAKE(7b4a97) FAKE(7bdb9d)
/* _errno: logged; returns a fixed scratch slot (the caller stores 21h / 22h through it: domain / range errors) */
void *sub_7a917c(void *s, uint32_t pc, void *m) { (void)pc; fake_common(s, 0x7a917c, m); sreg(s, HOST_EAX, 0x00D00000u); return m; }
extern int sa2v_sqrt_pe;
/* the double-mode shims 0x7BDCA0's FISTP / FRNDINT paths link against (sa2v_fenv_shims.c; RC from the host) */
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
static unsigned host_rc(void) { switch (fegetround()) { case FE_DOWNWARD: return 1; case FE_UPWARD: return 2; case FE_TOWARDZERO: return 3; default: return 0; } }
int32_t sa2_df80_to_i32(double v) { double r = d_rint_rc(v, host_rc()); if (!(r >= -2147483648.0 && r < 2147483648.0)) return INT32_MIN; return (int32_t)r; }
double sa2_df80_rint(double v) { return d_rint_rc(v, host_rc()); }
#endif
/* label coverage of the generated natives (COVX hook; the list comes from the generated file) */
static const uint32_t cov_labels[] = {
#include "math_cov.h"
};
#define NCOV (sizeof cov_labels / sizeof cov_labels[0])
static uint8_t cov_map[0x1000000];
void math_cov(uint32_t a) { cov_map[a & 0xFFFFFF] = 1; }

static uint8_t *g1, *g2;
static uint8_t s1[4096], s2[4096];
static uint32_t rng = 4242;
static uint32_t rnd(void) { rng = rng * 1664525u + 1013904223u; return rng >> 8; }
static uint32_t rnd32(void) { return (rnd() << 16) ^ rnd(); }
static float fr(float lo, float hi) { return lo + (hi - lo) * (float)(rnd() & 0xFFFFF) / 1048575.0f; }
static void put32(uint32_t a, uint32_t v) { memcpy(g1 + a, &v, 4); memcpy(g2 + a, &v, 4); }
static void put16(uint32_t a, uint16_t v) { memcpy(g1 + a, &v, 2); memcpy(g2 + a, &v, 2); }
static void put8(uint32_t a, uint8_t v) { g1[a] = g2[a] = v; }
static void putf(uint32_t a, float v) { uint32_t u; memcpy(&u, &v, 4); put32(a, u); }
static void reg(unsigned off, uint32_t v) { memcpy(s1 + off, &v, 4); }
static struct { uint32_t a, n; } rg[48]; static int nrg;
static void region(uint32_t a, uint32_t n) { if (nrg < 48) { rg[nrg].a = a; rg[nrg].n = n; nrg++; } }
static uint8_t snap[48][0x4000];

static uint32_t E = 0x00F00000u;   /* REAL_ERR: varied per case (the CRT handler aligns its frame to 16 bytes) */
static const uint32_t POOL = 0x00A00000u, OUT = 0x00C00000u;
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
static int oddcase;   /* this case may hold odd floats */
static float rf(float lo, float hi) { return oddcase && rnd() % 8 == 0 ? odd_float() : fr(lo, hi); }
static void fill_floats(uint32_t a, uint32_t n, float lo, float hi) { for (uint32_t i = 0; i < n; i += 4) putf(a + i, rf(lo, hi)); }
static void rand_matrix(uint32_t a) {
    for (int i = 0; i < 12; i++) putf(a + 4 * i, fr(-2.0f, 2.0f) * (i % 4 == 3 ? 50.0f : 1.0f));
    if (oddcase && rnd() % 4 == 0) putf(a + 4 * (rnd() % 12), odd_float());
}
static uint32_t angle(void) { switch (rnd() % 5) { case 0: return 0; case 1: return rnd() % 64; case 2: return (rnd() % 0x1000) << 4; default: return rnd32(); } }

static int ref_slots;   /* x87 values the caller keeps below (compared after the call) */
static uint32_t setup(int f) {
    nrg = 0; oddcase = rnd() % 5 == 0;
#ifdef REAL_ERR
    E = 0x00F00000u - 4u * (rnd() % 8);
#endif
    memset(s1, 0, sizeof s1);
    reg(HOST_ESP, E); put32(E, 0x401000);
    reg(HOST_EAX, rnd32()); reg(HOST_EBX, rnd32()); reg(HOST_EBP, rnd32()); reg(HOST_ESI, rnd32()); reg(HOST_EDI, rnd32());
    reg(HOST_EDX, rnd32()); reg(HOST_ECX, rnd32());
    reg(HOST_DSBASE - 16, 0x00B00000u);
    fill_random(E - 0x400, 0x400); fill_random(E + 4, 0x40);
    region(E - 0x400, 0x440);
    /* x87: a random TOP with random values in every slot; the caller may keep up to 2 values */
    {
        const unsigned top = rnd() % 8; ref_slots = rnd() % 3;
        uint16_t sw = (uint16_t)((rnd() & 0x47FF & ~0x3800) | top << 11); memcpy(s1 + HOST_FPU_SW, &sw, 2);
        for (int i = 0; i < 20; i++) s1[HOST_FPU_CW - 32 + i] = (uint8_t)(rnd() % 4 == 0);   /* FNSTSW's source flags */
#ifdef REAL_ERR
        s1[HOST_FPU_CW - 32 + 9] = (uint8_t)(rnd() % 4 != 0);                                     /* PE mostly set */
#else
        if (rnd() % 8) s1[HOST_FPU_CW - 32 + 9] = 0;                                              /* PE mostly clear */
#endif
        s1[HOST_EAX - 145] = (uint8_t)(rnd() & 1);                                                /* ZF */
        for (int i = 0; i < 8; i++) { const double d = fr(-1000.0f, 1000.0f) * (1.0 + 0x1p-40 * (rnd() & 0xFF)); memcpy(s1 + HOST_ST0 + HOST_ST_STRIDE * i, &d, 8); }
    }
    switch (f) {
    case 0: {   /* 0x41AE60: ARGB dword at [ESP+4] -> 4 floats (/255) at EAX */
        put32(E + 4, rnd() % 4 ? rnd32() : rnd() % 2 ? 0xFFFFFFFFu : 0);
        reg(HOST_EAX, OUT); fill_random(OUT, 16); region(OUT, 16);
        return 0x41ae60;
    }
    case 1: {   /* 0x42DB70: 4 bytes at ECX -> 4 floats at EAX */
        put32(POOL, rnd() % 4 ? rnd32() : rnd() % 2 ? 0xFFFFFFFFu : 0);
        reg(HOST_ECX, POOL); reg(HOST_EAX, OUT); fill_random(OUT, 16); region(OUT, 16);
        return 0x42db70;
    }
    case 2:     /* 0x42AC30 njCos(ECX = angle) -> ST0 */
        reg(HOST_ECX, angle());
        return 0x42ac30;
    case 3: {   /* 0x77FBD0 CheckDistance(ECX, EAX) -> ST0 */
        fill_floats(POOL, 0x20, -1.0f, 1.0f);
        if (rnd() % 3) for (int i = 0; i < 3; i++) putf(POOL + 0x10 + 4 * i, fr(-0.2f, 0.2f));
        if (rnd() % 8 == 0) for (int i = 0; i < 3; i++) put32(POOL + 0x10 + 4 * i, rnd() % 2 ? 0 : 0x80000000u);
        /* no NaN or infinity: the sign of a NaN from arithmetic on NaNs is not fixed in C (operands commute), and it
         * steers _CIsqrt into its error path or not, so such cases differ in the call log for no fault of the native;
         * game positions are finite. Denormals, huge values and zeros stay. */
        for (int i = 0; i < 8; i++) { uint32_t u; memcpy(&u, g1 + POOL + 4 * i, 4); if ((u & 0x7F800000u) == 0x7F800000u) put32(POOL + 4 * i, u & 0x80000000u); }
        reg(HOST_ECX, POOL); reg(HOST_EAX, POOL + 0x10);
        region(POOL, 0x20);
        return 0x77fbd0;
    }
    default: {  /* 0x8290A0 _CIsqrt(ST0) */
        double v; uint64_t b;
        switch (rnd() % 12) {
        case 0: v = 0.0; break;
        case 1: v = -0.0; break;
        case 2: b = (uint64_t)rnd32() << 32 | rnd32(); memcpy(&v, &b, 8); break;   /* anything: NaN, inf, negative, denormal */
        case 3: v = -fr(0.0f, 100.0f); break;
        case 4: v = rnd() % 2 ? INFINITY : -INFINITY; break;
        case 5: b = 0x7FF8000000000000ull | rnd32(); if (rnd() % 2) b ^= 0x0008000000000000ull | 1; memcpy(&v, &b, 8); break;
        case 6: b = (uint64_t)(rnd() & 0xFFFFF) << 32 | rnd32(); memcpy(&v, &b, 8); break;     /* positive denormal */
        case 7: v = (double)fr(0.0f, 1.0f) * 0x1p-140; break;
        case 8: v = (double)fr(0.0f, 1.0f) * 0x1p200; break;
        default: v = (double)fr(0.0f, 100.0f) * (rnd() % 2 ? 1.0 : 1.0 + 0x1p-30 * (rnd() & 0xFFFF)); break;
        }
        memcpy(s1 + HOST_ST0 + HOST_ST_STRIDE * x87_top(s1), &v, 8);
        put32(0x17517f8, rnd() % 3 ? 0 : 1);
        return 0x8290a0;
    }
    }
}

static void load_exe(const char *exe) {
    FILE *fx = fopen(exe, "rb"); if (!fx) { fprintf(stderr, "cannot open %s\n", exe); exit(2); }
    fseek(fx, 0, SEEK_END); const long n = ftell(fx); fseek(fx, 0, SEEK_SET);
    uint8_t *b = malloc((size_t)n); if (fread(b, 1, (size_t)n, fx) != (size_t)n) exit(2); fclose(fx);
    uint32_t pe, base; uint16_t ns, opt; memcpy(&pe, b + 0x3C, 4); memcpy(&ns, b + pe + 6, 2); memcpy(&opt, b + pe + 20, 2); memcpy(&base, b + pe + 52, 4);
    for (unsigned i = 0; i < ns; i++) {
        const uint8_t *o = b + pe + 24 + opt + 40 * i; uint32_t vs, va, rs, ro;
        memcpy(&vs, o + 8, 4); memcpy(&va, o + 12, 4); memcpy(&rs, o + 16, 4); memcpy(&ro, o + 20, 4);
        const uint32_t len = rs < vs ? rs : vs;
        if (base + va + len <= MEM) { memcpy(g1 + base + va, b + ro, len); memcpy(g2 + base + va, b + ro, len); }
    }
    free(b);
}

int main(int argc, char **argv) {
    const unsigned cases = argc > 1 ? (unsigned)atoi(argv[1]) : 3000;
    setvbuf(stdout, NULL, _IONBF, 0);
    g1 = calloc(1, MEM); g2 = calloc(1, MEM);
    load_exe(argc > 2 ? argv[2] : "game-files/steam/sonic2app.exe.unpacked.exe");
    const uint16_t cws[3] = {0x007F, 0x027F, 0x037F};
    static const char *names[NF] = {"0x41AE60 ARGB dword to floats", "0x42DB70 ARGB bytes to floats", "0x42AC30 njCos (ST0 out)",
        "0x77FBD0 CheckDistance (ST0 out)", "0x8290A0 _CIsqrt (ST0 in/out)"};
    static const int dout[NF] = {0, 0, 1, 1, 1};
    fn_t *tr[NF] = {sub_41ae60, sub_42db70, sub_42ac30, sub_77fbd0, sub_8290a0};
    fn_t *na[NF] = {native_41ae60, native_42db70, native_42ac30, native_77fbd0, native_8290a0};
    int fail = 0;
    const int only = getenv("MATH_ONLY") ? atoi(getenv("MATH_ONLY")) : -1;
    const int mutant = getenv("MATH_MUTANT") != NULL;
#ifdef REAL_ERR
    sa2v_sqrt_pe = 1; printf("REAL_ERR: the CRT error chain is translated code; native sqrt_pe=1\n");
#endif
    unsigned sqrt_slow = 0, sqrt_fast = 0;
    for (int f = 0; f < NF; f++) {
        if (only >= 0 && f != only) continue;
        double ns_tr = 0, ns_na = 0;
        unsigned bad[3] = {0, 0, 0}, runs[3] = {0, 0, 0}, wrote = 0, calls = 0, nanonly = 0, badmark = 0, stale_cc = 0;
        for (unsigned c = 0; c < 3 * cases; c++) {
            const int ci = c % 3; uint16_t cw = cws[ci];
            const uint32_t pc = setup(f);
            if (f == 4 && ci == 2) {   /* _CIsqrt: also unusual control words (exceptions unmasked, directed rounding) */
                static const uint16_t odd[8] = {0x037F, 0x005F, 0x025F, 0x047F, 0x087F, 0x0C7F, 0x017F, 0x107F};
                cw = odd[rnd() % 8];
            }
            memcpy(s1 + HOST_FPU_CW, &cw, 2);
            memcpy(s2, s1, sizeof s1);
            for (int r = 0; r < nrg; r++) { memcpy(g2 + rg[r].a, g1 + rg[r].a, rg[r].n); memcpy(snap[r], g1 + rg[r].a, rg[r].n); }
            nlog[0] = nlog[1] = 0;
            const unsigned top_in = x87_top(s1);
            uint32_t in_eax = greg(s1, HOST_EAX), in_edx = greg(s1, HOST_EDX); uint16_t in_sw; memcpy(&in_sw, s1 + HOST_FPU_SW, 2);
            double in_st0; memcpy(&in_st0, s1 + HOST_ST0 + HOST_ST_STRIDE * top_in, 8);
            const uint8_t *inf = s1 + HOST_FPU_CW - 32;   /* the input x87 flag bytes (c0 at 1, c2 at 5, c3 at 7) */
            const uint16_t in_cc = (uint16_t)((inf[1] & 1u) << 8 | (inf[5] & 1u) << 10 | (inf[7] & 1u) << 14);
            struct timespec q0, q1, q2;
            clock_gettime(CLOCK_MONOTONIC, &q0);
            sa2_x87_fesetround(cw & 0xC00);   /* the host rounding mode follows the CW's RC (FLDCW), as in the game */
            side = 0; tr[f](s1, pc, g1);
            clock_gettime(CLOCK_MONOTONIC, &q1);
            const int rm1 = fegetround();
            sa2_x87_fesetround(cw & 0xC00);
            side = 1; sa2v_cur_fn = 0; na[f](s2, pc, g2);
            clock_gettime(CLOCK_MONOTONIC, &q2);
            const int rm2 = fegetround(); fesetround(FE_TONEAREST);
            ns_tr += (q1.tv_sec - q0.tv_sec) * 1e9 + (q1.tv_nsec - q0.tv_nsec); ns_na += (q2.tv_sec - q1.tv_sec) * 1e9 + (q2.tv_nsec - q1.tv_nsec);
            if (sa2v_cur_fn != pc) badmark++;
            int diff = 0, w = 0;
            for (int r = 0; r < nrg; r++) {
                if (memcmp(g1 + rg[r].a, g2 + rg[r].a, rg[r].n)) {
                    for (uint32_t o = 0; o + 4 <= rg[r].n; o += 4) {
                        uint32_t a, b; memcpy(&a, g1 + rg[r].a + o, 4); memcpy(&b, g2 + rg[r].a + o, 4);
                        if (a == b) continue;
                        if (isnanf32(a) && isnanf32(b)) nanonly++;
                        else diff = 1;
                    }
                }
                if (r > 0 && memcmp(g1 + rg[r].a, snap[r], rg[r].n)) w = 1;
            }
            const unsigned regs[8] = {HOST_EAX, HOST_ECX, HOST_EDX, HOST_EBX, HOST_ESP, HOST_EBP, HOST_ESI, HOST_EDI};
            for (int i = 0; i < 8; i++) if (memcmp(s1 + regs[i], s2 + regs[i], 4)) diff = 1;
            if (memcmp(s1 + HOST_FPU_CW, s2 + HOST_FPU_CW, 2)) diff = 1;
            {
                uint16_t w1, w2; memcpy(&w1, s1 + HOST_FPU_SW, 2); memcpy(&w2, s2 + HOST_FPU_SW, 2);
                /* Known translator deviation (CheckDistance only, report 2026-10-24): flags_local keeps the x87
                 * condition-code bytes C0/C2/C3 function-local and, since flags stopped being written back at calls,
                 * does not store FCOM's results before CALL 0x8290A0; under a CW other than 027Fh _CIsqrt's FNSTSW
                 * (0x82C2AB) then builds the status word from the stale input bytes. x86 (and the native): FCOM's
                 * C-bits, which on this path (JP taken: C0 = C2 = 0) are 0 or C3. Accepted only with exactly that
                 * signature, counted apart; everything else in the status word must still match. */
                if (w1 != w2 && f == 3 && !((w1 ^ w2) & ~0x4500u) && (w1 & 0x4500u) == in_cc && !(w2 & 0x0500u)) stale_cc++;
                else if (w1 != w2) diff = 1;   /* the whole status word: TOP, condition codes, flags */
                /* the state's x87 flags: C1 and the exception flags (C0/C2/C3 are written as UUndefined8 by FADD/FMUL...
                 * in the semantics, so the translated code leaves them unspecified there; FCOM's are checked through
                 * every FNSTSW image, which lands in EAX and the status word) */
                if (s1[HOST_FPU_CW - 32 + 3] != s2[HOST_FPU_CW - 32 + 3] || memcmp(s1 + HOST_FPU_CW - 32 + 9, s2 + HOST_FPU_CW - 32 + 9, 11)) diff = 1;
                const unsigned t1 = (w1 >> 11) & 7;
                /* live registers: the result (ST-out) and the caller's values below where the stack started */
                const unsigned live = (unsigned)dout[f] + (unsigned)ref_slots;
                if (t1 != ((top_in - (f == 4 ? 0u : (unsigned)dout[f])) & 7u)) diff = 1;
                for (unsigned i = 0; i < live; i++) {
                    double a, b; const unsigned sl = (t1 + i) & 7u;
                    memcpy(&a, s1 + HOST_ST0 + HOST_ST_STRIDE * sl, 8); memcpy(&b, s2 + HOST_ST0 + HOST_ST_STRIDE * sl, 8);
                    if (memcmp(&a, &b, 8)) { if (a != a && b != b) nanonly++; else diff = 1; }
                }
                if (f == 4) w = 1;   /* its output is ST0 */
                if (dout[f]) w = 1;
            }
            if (nlog[0] != nlog[1] || memcmp(logv[0], logv[1], nlog[0] * sizeof(call_rec))) {
                diff = 1;
                if (ci < 2 && bad[ci] < 3 && !mutant) {
                    fprintf(stderr, "call logs differ (%u/%u calls)\n", nlog[0], nlog[1]);
                    for (unsigned q = 0; q < nlog[0] && q < nlog[1]; q++) if (memcmp(&logv[0][q], &logv[1][q], sizeof(call_rec))) {
                        for (int sd = 0; sd < 2; sd++) { const call_rec *k = &logv[sd][q]; fprintf(stderr, "  #%u va %06x eax %08x ecx %08x edx %08x ebx %08x ebp %08x esi %08x edi %08x esp %08x st %08x %08x %08x %08x am %08x st0 %016llx\n", q, k->va, k->r[0], k->r[1], k->r[2], k->r[3], k->r[4], k->r[5], k->r[6], k->r[7], k->st[0], k->st[1], k->st[2], k->st[3], k->argmem, (unsigned long long)k->st0); }
                        break;
                    }
                }
            }
            if (f == 4) { for (unsigned q = 0; q < nlog[0]; q++) if (logv[0][q].va == 0x82c1b7) sqrt_slow++; }
            calls += nlog[0];
            if (rm1 != rm2) diff = 1;   /* the host rounding mode each side leaves (FLDCW) */
            if (nlog[0]) w = 1;
            runs[ci]++; wrote += w;
            if (diff && bad[ci]++ < 3 && ci < 2 && !mutant) {
                fprintf(stderr, "%s cw %04x case %u differs (in: eax %08x edx %08x sw %04x st0 %a):", names[f], cw, c, in_eax, in_edx, in_sw, in_st0);
                for (int i = 0; i < 8; i++) { uint32_t a, b; memcpy(&a, s1 + regs[i], 4); memcpy(&b, s2 + regs[i], 4); if (a != b) fprintf(stderr, " reg%d %08x/%08x", i, a, b); }
                { uint16_t a, b; memcpy(&a, s1 + HOST_FPU_SW, 2); memcpy(&b, s2 + HOST_FPU_SW, 2); fprintf(stderr, " sw %04x/%04x", a, b);
                  double x, y; memcpy(&x, s1 + HOST_ST0 + HOST_ST_STRIDE * ((a >> 11) & 7), 8); memcpy(&y, s2 + HOST_ST0 + HOST_ST_STRIDE * ((a >> 11) & 7), 8); fprintf(stderr, " st0 %a/%a", x, y); }
                if (f == 4) for (uint32_t o = 0x18; o >= 0x4; o -= 4) fprintf(stderr, " [E-%x] %08x/%08x", o, greg(g1, E - o), greg(g2, E - o));
                for (int r = 0; r < nrg; r++) for (uint32_t o = 0; o < rg[r].n; o += 4)
                    if (memcmp(g1 + rg[r].a + o, g2 + rg[r].a + o, 4)) { uint32_t a, b; memcpy(&a, g1 + rg[r].a + o, 4); memcpy(&b, g2 + rg[r].a + o, 4); fprintf(stderr, " [%08x] %08x/%08x", rg[r].a + o, a, b); break; }
                fprintf(stderr, "\n");
            }
            if (f == 4 && !nlog[0]) sqrt_fast++;
        }
        printf("%s: PC24 %u cases, %u differ; PC53 %u cases, %u differ; %s %u cases, %u differ; "
               "output written in %u cases, %u faked calls; NaN-only differences %u; sa2v_cur_fn wrong after %u\n",
               names[f], runs[0], bad[0], runs[1], bad[1], f == 4 ? "other CWs" : "PC64 (informational)", runs[2], bad[2], wrote, calls, nanonly, badmark);
        if (stale_cc) printf("  KNOWN TRANSLATOR DEVIATION: %u cases where the translated code's status word carries stale C0/C2/C3 "
                             "after the _CIsqrt call (not written back before the call); the native follows x86\n", stale_cc);
        if (getenv("MATH_BENCH")) printf("  host time per call: translated %.0f ns, native %.0f ns\n", ns_tr / (3 * cases), ns_na / (3 * cases));
        if (mutant) { if (!(bad[0] + bad[1] + bad[2])) { printf("  MUTANT NOT CAUGHT\n"); fail = 1; } continue; }
        if (bad[0] || bad[1] || (f == 4 && bad[2]) || !wrote || badmark) fail = 1;
    }
    if (only < 0 || only == 4) printf("_CIsqrt: %u cases without any guest call (direct path), %u reached the CRT error handler 0x82C1B7\n", sqrt_fast, sqrt_slow);
#ifdef REAL_ERR
    { extern uint32_t sa2v_sqrt_pe_calls; printf("_CIsqrt: native PE path (cis_pe_path) taken %u times\n", sa2v_sqrt_pe_calls); if (!sa2v_sqrt_pe_calls) fail = 1; }
#endif
    if (mutant) { printf(fail ? "FAIL (a mutant survived)\n" : "PASS (every mutant caught)\n"); return fail; }
    /* unreachable label: 0x42AD89 adds 2^32 after FILD of a value that is never negative (ECX AND 0Fh) */
    static const uint32_t known[] = {0x42ad89};
    unsigned miss = 0, kn = 0;
    for (unsigned i = 0; i < NCOV; i++) {
        if (cov_map[cov_labels[i] & 0xFFFFFF]) continue;
        int k = 0; for (unsigned j = 0; j < sizeof known / 4; j++) if (cov_labels[i] == known[j]) k = 1;
        if (k) { kn++; continue; }
        if (miss++ < 200) fprintf(stderr, "label 0x%x never reached\n", cov_labels[i]);
    }
    printf("label coverage: %u of %u generated labels reached (%u known unreachable, listed in the source)\n", (unsigned)(NCOV - miss - kn), (unsigned)NCOV, kn);
    if ((miss && only < 0) || jumps) fail = 1;
    printf(fail ? "FAIL\n" : "PASS\n");
    return fail;
}
