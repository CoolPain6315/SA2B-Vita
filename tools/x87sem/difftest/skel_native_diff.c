/* Differential test: the native Ninja tree walk of runtime/native/sa2v_skelnat.c (skn_782420, run.cfg skel_nat=1) against
 * the translated guest walk 0x782420 (host object boot_782420.sa2v.host.o) and its translated callees (the node matrix
 * 0x781A20 / 0x781B10 / 0x784B50 / 0x427750, the samplers 0x7827F0 / 0x782890 / 0x7828E0 / 0x405220 and interpolators
 * 0x42DDF0 / 0x42E020 / 0x42DE70 / 0x42DF60 / 0x42DEF0 / 0x42DD90, key search 0x42C2C0, the matrix leaves, njSin / njCos,
 * _ftol), on structured random trees with the game executable's sections loaded.
 *
 * Inputs per case: a random object tree (1..60 nodes, random flags incl. 8 / 20h / 40h / 400h, models, positions, angles,
 * scales, quaternion words), a sampling context at 0x25EFE60 whose sampler and interpolator pointers follow 0x7819A0 /
 * 0x42C240 for a random type word (or, rarely, an unknown pointer that reaches the recording fake), per-node channel blocks
 * with random key arrays (sorted, equal, unsorted frames; float or integer values), a random frame time (rarely negative,
 * huge or NaN), a random matrix stack position with random overflow ceiling [0x2670588] and floor [0x267053C], the
 * callback [0x1A55834] (a recording fake, or none) and the draw [0x1D19C0C] (a recording fake), the SSE2 flag [0x1D19BA4],
 * random registers, x87 TOP and slots; CW 0x7F (PC24, 7 of 8 cases) or 0x27F. In 1 of 4 cases values are "odd": tiny
 * (products below float's normal range), huge (overflowing float), infinities, NaNs, -0: the native's FP-flag fallback.
 * The fakes record every register, 4 stack dwords, the matrix stack pointer and a hash of the current matrix; the callback
 * fake sometimes rewrites one current-matrix element and the node's draw-skip flag (the walk must read both afterwards).
 * Compared after each walk: all eight registers, x87 TOP (and, reported separately, the whole status word), the arena
 * (nodes, motion data, matrix stack), the first 64 KB (reset per case: small random integers and a null matrix stack
 * pointer reach it; without the reset a NaN-payload-only difference there leaked into later cases), every writable section of the image (globals, the context), the stack from ESP at
 * entry upwards, the host rounding mode and the fake call logs. Not compared (the native does not reproduce it, see
 * sa2v_skelnat.c): the stack below the entry ESP; its differing dwords are counted (informational).
 * Run: tools/x87sem/difftest/skel_native_diff.sh [CASES] */
#include <fenv.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/mman.h>
#include "offsets_host.h"

typedef void *fn_t(void *, uint32_t, void *);
fn_t sub_782420, skn_782420;
fn_t sub_781a20, sub_781b10, sub_784b50, sub_427750, sub_426e40, sub_427470, sub_4275b0, sub_4274e0, sub_427680;
fn_t sub_7827f0, sub_782840, sub_782890, sub_7828e0, sub_405220, sub_42ddf0, sub_42e020, sub_42de70, sub_42df60, sub_42def0, sub_42dd90;
fn_t sub_42c2c0, sub_42aab0, sub_42ac30, sub_8287c0;
extern int sa2v_skel_nat;
extern uint64_t sa2v_skel_cnt[8];

volatile uint8_t sa2v_preempt_flag;
volatile uint32_t sa2v_cur_fn;
void sa2v_preempt(void *s) { (void)s; }
static unsigned jumps;
void *__remill_function_return(void *s, uint32_t pc, void *m) { (void)s; (void)pc; return m; }
void *__remill_missing_block(void *s, uint32_t pc, void *m) { (void)s; fprintf(stderr, "unexpected missing block %08x\n", pc); jumps++; return m; }
void *__remill_jump(void *s, uint32_t pc, void *m) { return __remill_missing_block(s, pc, m); }
void *__remill_error(void *s, uint32_t pc, void *m) { (void)s; fprintf(stderr, "unexpected error at %08x\n", pc); jumps++; return m; }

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
double sa2_df80_rint(double v) { return d_rint_rc(v, host_rc()); }
static int fe_from_x86(int x) { return (x & 1 ? FE_INVALID : 0) | (x & 4 ? FE_DIVBYZERO : 0) | (x & 8 ? FE_OVERFLOW : 0) | (x & 16 ? FE_UNDERFLOW : 0) | (x & 32 ? FE_INEXACT : 0); }
static int fe_to_x86(int f) { return (f & FE_INVALID ? 1 : 0) | (f & FE_DIVBYZERO ? 4 : 0) | (f & FE_OVERFLOW ? 8 : 0) | (f & FE_UNDERFLOW ? 16 : 0) | (f & FE_INEXACT ? 32 : 0); }
int sa2_x87_fetestexcept(int x86) { return fe_to_x86(fetestexcept(fe_from_x86(x86))); }
int sa2_x87_feraiseexcept(int x86) { return feraiseexcept(fe_from_x86(x86)); }
void *__remill_read_memory_f80_dbl(void *m, uint32_t a, uint8_t *out) {
    long double ld = 0; memcpy(&ld, (uint8_t *)m + a, 10);
    double d = (double)ld; memset(out, 0, 16); memcpy(out, &d, 8); return m;
}

#define MEM ((size_t)1 << 32)
#define GUARD ((size_t)16 << 20)
static uint8_t *g1, *g2, *gc;   /* gc: the guest memory of the side that runs (the fakes) */
static uint8_t s1[4096], s2[4096];
static int side;
static uint32_t rng = 4242;
static uint32_t rnd(void) { rng = rng * 1664525u + 1013904223u; return rng >> 8; }
static uint32_t rnd32(void) { return (rnd() << 16) ^ rnd(); }
static float fr(float lo, float hi) { return lo + (hi - lo) * (float)(rnd() & 0xFFFFF) / 1048575.0f; }
static void put32(uint32_t a, uint32_t v) { memcpy(g1 + a, &v, 4); memcpy(g2 + a, &v, 4); }
static uint32_t get32(const uint8_t *g, uint32_t a) { uint32_t v; memcpy(&v, g + a, 4); return v; }
static uint32_t greg(const uint8_t *s, unsigned o) { uint32_t v; memcpy(&v, s + o, 4); return v; }
static void sreg(uint8_t *s, unsigned o, uint32_t v) { memcpy(s + o, &v, 4); }
static unsigned x87_top(const uint8_t *s) { uint16_t w; memcpy(&w, s + HOST_FPU_SW, 2); return (w >> 11) & 7; }
static const unsigned RO[8] = {HOST_EAX, HOST_ECX, HOST_EDX, HOST_EBX, HOST_EBP, HOST_ESI, HOST_EDI, HOST_ESP};
static int odd;
static uint32_t odd_bits(void) {
    switch (rnd() % 7) {
    case 0: return 0x7FC00000u | (rnd() & 1) << 31;                          /* NaN */
    case 1: return rnd() & 1 ? 0x7F800000u : 0xFF800000u;                    /* infinities */
    case 2: return (rnd() % 0x00800000u) | (rnd() & 1) << 31;                /* subnormal */
    case 3: return 0x80000000u;                                              /* -0 */
    case 4: return (0x00800000u + rnd() % 0x04000000u) | (rnd() & 1) << 31;  /* tiny normal: products underflow */
    default: return (0x7E000000u + rnd() % 0x00FFFFFFu) | (rnd() & 1) << 31; /* huge: products overflow */
    }
}
static uint32_t fbits(float lo, float hi) { if (odd && rnd() % 6 == 0) return odd_bits(); float f = fr(lo, hi); uint32_t u; memcpy(&u, &f, 4); return u; }

/* guest layout (outside the image's sections) */
#define ARENA 0x20000000u
#define ASIZE 0x00200000u
#define MSTK  0x20180000u   /* matrix stack (inside the arena) */
#define STK   0x30000000u
#define SLO   (STK - 0x10000u)
#define FAKE_CB   0x00DEAD10u
#define FAKE_DRAW 0x00DEAD20u
#define FAKE_ODD  0x00DEAD30u
static uint32_t abump;
static uint32_t aalloc(uint32_t n) { const uint32_t a = abump; abump += (n + 15u) & ~15u; return a < MSTK - 0x1000u ? a : 0; }

/* fake call log */
#define NLOG 512
typedef struct { uint32_t va, r[8], st[4], top, mtop, mh, swtop; } call_rec;
static call_rec logv[2][NLOG]; static unsigned nlog[2];
static int isnan32(uint32_t u) { return (u & 0x7FFFFFFFu) > 0x7F800000u; }
/* NaNs canonicalised: a NaN payload / sign that differs only by the host's NaN propagation (operand order) must not make
 * the fakes diverge; such dwords are counted apart (NaN-only, as player_native_diff.c) */
static uint32_t hash48(const uint8_t *p) { uint32_t h = 2166136261u; for (int i = 0; i < 48; i += 4) { uint32_t u; memcpy(&u, p + i, 4); if (isnan32(u)) u = 0x7FC00000u; h = (h ^ u) * 16777619u; } return h; }
static int cb_mutate;
static void *fake(void *state, uint32_t va) {
    uint8_t *s = state, *g = gc;
    uint32_t h = va;
    const uint32_t E = greg(s, HOST_ESP), mt = get32(g, 0x01A557FCu);
    if (nlog[side] < NLOG) {
        call_rec *c = &logv[side][nlog[side]];
        memset(c, 0, sizeof *c);
        c->va = va;
        for (int i = 0; i < 8; i++) { c->r[i] = greg(s, RO[i]); h = h * 31 + c->r[i]; }
        for (int i = 0; i < 4; i++) { c->st[i] = get32(g, E + 4 * i); h = h * 17 + c->st[i]; }
        c->mtop = mt; c->mh = mt >= ARENA && mt < ARENA + ASIZE - 64 ? hash48(g + mt) : 0; c->swtop = x87_top(s);
        h ^= c->mh;
    }
    nlog[side]++;
    h ^= h >> 13; h *= 0x5bd1e995u; h ^= h >> 15;
    if (va == FAKE_CB && cb_mutate && mt >= ARENA && mt < ARENA + ASIZE - 64) {   /* the callback edits the current matrix and the node */
        if (h % 3 == 0) { const float f = (float)(h % 1000) * 0.001f; memcpy(g + mt + 4 * (h % 12), &f, 4); }
        const uint32_t node = get32(g, E + 4);
        if (h % 5 == 0 && node >= ARENA && node < MSTK) g[node] ^= 8;
    }
    sreg(s, HOST_ESP, E + 4);
    sreg(s, HOST_EAX, h ^ 0x1234); sreg(s, HOST_ECX, h * 3); sreg(s, HOST_EDX, h * 5);
    return g;
}
void *__remill_function_call(void *s, uint32_t pc, void *m) {
    switch (pc) {
    case 0x7827f0: return sub_7827f0(s, pc, m);
    case 0x782840: return sub_782840(s, pc, m);
    case 0x782890: return sub_782890(s, pc, m);
    case 0x7828e0: return sub_7828e0(s, pc, m);
    case 0x405220: return sub_405220(s, pc, m);
    case 0x42ddf0: return sub_42ddf0(s, pc, m);
    case 0x42e020: return sub_42e020(s, pc, m);
    case 0x42de70: return sub_42de70(s, pc, m);
    case 0x42df60: return sub_42df60(s, pc, m);
    case 0x42def0: return sub_42def0(s, pc, m);
    case 0x42dd90: return sub_42dd90(s, pc, m);
    default: return fake(s, pc);
    }
}
#define FAKE(va) void *sub_##va(void *s, uint32_t pc, void *m) { (void)pc; (void)m; return fake(s, 0x##va); }
FAKE(82c1b7)

/* ---- the structured generator ---- */
static uint32_t nnodes;
static uint32_t gen_list(int depth) {
    uint32_t first = 0, prev = 0;
    const unsigned k = 1 + rnd() % (depth == 0 ? 3 : 4);
    for (unsigned i = 0; i < k && nnodes < 60; i++) {
        const uint32_t n = aalloc(0x38);
        if (!n) break;
        nnodes++;
        uint32_t fl = rnd32() & ~0x0468u;
        if (rnd() % 5 == 0) fl |= 8;
        if (rnd() % 2) fl |= 0x20;
        if (rnd() % 5 == 0) fl |= 0x40;
        if (rnd() % 10 == 0) fl |= 0x400;
        put32(n, fl);
        put32(n + 4, rnd() % 2 ? ARENA + 16u * (rnd() % 0x1000u) : 0);
        for (int j = 0; j < 3; j++) put32(n + 8 + 4 * j, fbits(-50.0f, 50.0f));
        for (int j = 0; j < 3; j++) {
            uint32_t a;
            switch (rnd() % 5) { case 0: case 1: a = 0; break; case 2: a = (rnd() % 0x8000u) - 0x4000u; break; case 3: a = rnd() & 0xFFFFu; break; default: a = rnd32(); }
            put32(n + 0x14 + 4 * j, a);
        }
        for (int j = 0; j < 3; j++) put32(n + 0x20 + 4 * j, fbits(0.25f, 2.0f));
        put32(n + 0x34, fbits(-1.0f, 1.0f));
        put32(n + 0x2C, 0); put32(n + 0x30, 0);
        if (prev) put32(prev + 0x30, n); else first = n;
        prev = n;
        if (depth < 7 && rnd() % (2 + depth) == 0) put32(n + 0x2C, gen_list(depth + 1));
    }
    return first;
}
static uint32_t gen_keys(uint32_t n, uint32_t *maxf, int ty) {   /* ty 0: float values, 1: angles, 2: either per key */
    const uint32_t a = aalloc(0x10u * (n ? n : 1) + 0x10u);
    if (!a) return 0;
    uint32_t f = rnd() % 4 == 0 ? rnd() % 100 : 0;
    const int mode = rnd() % 8;   /* 0: unsorted, 1: equal frames, else ascending */
    for (uint32_t i = 0; i < n + 1; i++) {
        put32(a + 0x10u * i, mode == 0 ? rnd() % 64 : f);
        if (mode != 1) f += rnd() % 12;
        const int ints = ty == 2 ? (int)(rnd() % 2) : ty;
        for (int j = 0; j < 3; j++) put32(a + 0x10u * i + 4 + 4 * j, ints ? (rnd() % 4 ? rnd() & 0xFFFFu : rnd32()) : fbits(-100.0f, 100.0f));
    }
    if (rnd() % 16 == 0) put32(a, 0x80000000u + rnd() % 100);   /* a key frame >= 2^31 */
    if (f > *maxf) *maxf = f;
    return a;
}
static uint32_t E0;
static void setup(void) {
    odd = rnd() % 4 == 0;
    cb_mutate = rnd() % 2;
    memset(g1 + ARENA, 0, ASIZE); memset(g2 + ARENA, 0, ASIZE);
    memset(g1, 0, 0x10000); memset(g2, 0, 0x10000);   /* page 0..64 KB: small integers used as pointers (a null matrix stack: [0x1A557FC] = 0) */
    for (uint32_t a = SLO; a < STK + 0x100u; a += 4) put32(a, rnd32());
    abump = ARENA + 0x10000u;
    for (uint32_t a = ARENA; a < ARENA + 0x10000u; a += 4) put32(a, rnd32());   /* model / garbage area */
    nnodes = 0;
    const uint32_t root = gen_list(0);
    /* the sampling context (0x7819A0 / 0x42C240 for a random type word) */
    const uint32_t ctx = rnd() % 32 ? 0x025EFE60u : aalloc(0x40);
    put32(0x025EFE54u, ctx);
    const uint32_t cl = rnd() & 0x2007u, nch = 1 + rnd() % 4, sz = 4 * nch;
    static const uint32_t ipos[3] = {0x42ddf0, 0x42de70, 0x42de70};   /* (0x42E020: its host object has unlifted blocks) */
    const uint32_t kk = rnd() % 4;
    put32(ctx + 0x24, kk == 3 || rnd() % 4 ? 0x42ddf0u : ipos[rnd() % 3]);
    put32(ctx + 0x28, kk == 3 ? 0x42def0u : 0x42df60u);
    put32(ctx + 0x2C, 0x42def0u);
    put32(ctx + 0x30, cl & 1 ? 0x7827f0u : 0x405220u);
    if (cl & 2) { put32(ctx + 0x34, 0x782890u); put32(ctx + 0x3C, 0); }
    else if (cl & 0x2000) { put32(ctx + 0x34, 0); put32(ctx + 0x3C, 0x7828e0u); }
    else { put32(ctx + 0x34, 0x405220u); put32(ctx + 0x3C, 0); }
    put32(ctx + 0x38, cl & 4 ? 0x7827f0u : 0x405220u);
    if (rnd() % 24 == 0) put32(ctx + 0x30 + 4 * (rnd() % 3), FAKE_ODD);
    const uint32_t base = aalloc(2 * sz * (nnodes + 2));
    uint32_t maxf = 1;
    for (uint32_t b = 0; base && b < nnodes + 2; b++)
        for (uint32_t c = 0; c < nch; c++) {
            const uint32_t n = rnd() % 8 == 0 ? rnd() % 2 : 1 + rnd() % 6;
            /* the channel order the samplers read (0x405220 takes none): position, angles, scale */
            int ty = 2, ci = 0;
            if (cl & 1) { if (ci++ == (int)c) ty = 0; }
            if (cl & 6 & 2) { if (ci++ == (int)c && ty == 2) ty = 1; } else if (cl & 0x2000) { if (ci++ == (int)c && ty == 2) ty = 2; }
            if (cl & 4) { if (ci++ == (int)c && ty == 2) ty = 0; }
            if (rnd() % 10 == 0) ty = 2;
            put32(base + 2 * sz * b + 4 * c, rnd() % 6 ? gen_keys(n, &maxf, ty) : 0);
            put32(base + 2 * sz * b + sz + 4 * c, n);
        }
    put32(ctx, base); put32(ctx + 4, sz); put32(ctx + 8, 2 * sz); put32(ctx + 0x0C, base); put32(ctx + 0x10, base + sz);
    put32(ctx + 0x1C, rnd() % 8 ? 0 : rnd() % 3);
    {
        float t = fr(-0.5f, (float)maxf + 2.0f); uint32_t u; memcpy(&u, &t, 4);
        if (rnd() % 24 == 0) u = odd_bits();
        if (rnd() % 24 == 0) { t = fr(-1e10f, 1e10f); memcpy(&u, &t, 4); }
        if (rnd() % 4 == 0) { t = (float)(rnd() % (maxf + 2)); memcpy(&u, &t, 4); }
        put32(ctx + 0x14, u);
    }
    /* matrix stack */
    const uint32_t j = 1 + rnd() % 3;
    for (uint32_t a = MSTK; a < MSTK + 0x30u * 64; a += 4) put32(a, fbits(-2.0f, 2.0f));
    put32(0x01A557FCu, rnd() % 64 ? MSTK + 0x30u * j : 0);
    put32(0x02670588u, MSTK + 0x30u * (rnd() % 4 ? 63 : 2 + rnd() % 6));
    put32(0x0267053Cu, MSTK + 0x30u * (rnd() % 3 ? 0 : 1 + rnd() % 3));
    put32(0x01A55834u, rnd() % 4 ? FAKE_CB : 0);
    put32(0x01D19C0Cu, FAKE_DRAW);
    put32(0x01D19BA4u, rnd() % 12 ? 1 : 0);
    /* CPU */
    memset(s1, 0, sizeof s1);
    E0 = STK - 4u * (rnd() % 4);
    put32(E0, 0x401000u); put32(E0 + 4, root);
    for (int i = 0; i < 7; i++) sreg(s1, RO[i], rnd32());
    sreg(s1, HOST_ESP, E0);
    const unsigned top = rnd() % 8;
    uint16_t sw = (uint16_t)((rnd() & 0x47FF & ~0x3800) | top << 11); memcpy(s1 + HOST_FPU_SW, &sw, 2);
    for (int i = 0; i < 8; i++) { const double d = fr(-1000.0f, 1000.0f); memcpy(s1 + HOST_ST0 + HOST_ST_STRIDE * i, &d, 8); }
    const uint16_t cw = rnd() % 8 ? 0x007F : 0x027F; memcpy(s1 + HOST_FPU_CW, &cw, 2);
    memcpy(s2, s1, sizeof s1);
}

typedef struct { uint32_t a, n; } range_t;
static range_t rg[16]; static int nrg;
int main(int argc, char **argv) {
    const unsigned cases = argc > 1 ? (unsigned)atoi(argv[1]) : 2000;
    setvbuf(stdout, NULL, _IONBF, 0);
    alarm(900);
    g1 = mmap(NULL, MEM + 2 * GUARD, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_NORESERVE, -1, 0);
    g2 = mmap(NULL, MEM + 2 * GUARD, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_NORESERVE, -1, 0);
    if (g1 == MAP_FAILED || g2 == MAP_FAILED) { fprintf(stderr, "mmap failed\n"); return 2; }
    g1 += GUARD; g2 += GUARD;
    rg[nrg].a = ARENA; rg[nrg++].n = ASIZE;
    rg[nrg].a = 0; rg[nrg++].n = 0x10000;
    {
        const char *exe = argc > 2 ? argv[2] : "game-files/steam/sonic2app.exe.unpacked.exe";
        FILE *fx = fopen(exe, "rb"); if (!fx) { fprintf(stderr, "cannot open %s\n", exe); return 2; }
        fseek(fx, 0, SEEK_END); const long n = ftell(fx); fseek(fx, 0, SEEK_SET);
        uint8_t *b = malloc((size_t)n); if (fread(b, 1, (size_t)n, fx) != (size_t)n) return 2; fclose(fx);
        uint32_t pe, base; uint16_t ns, opt; memcpy(&pe, b + 0x3C, 4); memcpy(&ns, b + pe + 6, 2); memcpy(&opt, b + pe + 20, 2); memcpy(&base, b + pe + 52, 4);
        for (unsigned i = 0; i < ns; i++) {
            const uint8_t *o = b + pe + 24 + opt + 40 * i; uint32_t vs, va, rs, ro, ch;
            memcpy(&vs, o + 8, 4); memcpy(&va, o + 12, 4); memcpy(&rs, o + 16, 4); memcpy(&ro, o + 20, 4); memcpy(&ch, o + 36, 4);
            const uint32_t len = rs < vs ? rs : vs;
            memcpy(g1 + base + va, b + ro, len); memcpy(g2 + base + va, b + ro, len);
            if ((ch & 0x80000000u) && nrg < 16) { rg[nrg].a = base + va; rg[nrg++].n = (vs + 0xFFFu) & ~0xFFFu; }
        }
        free(b);
    }
    sa2v_skel_nat = 1;
    const int dump = getenv("SKEL_DT_DUMP") ? atoi(getenv("SKEL_DT_DUMP")) : -1;
    const int refref = getenv("SKEL_DT_REFREF") != NULL;
    const int from = getenv("SKEL_DT_FROM") ? atoi(getenv("SKEL_DT_FROM")) : 0;   /* control: the translated walk on both sides */
    unsigned nanonly = 0, bad = 0, swdiff = 0, below = 0, runs24 = 0, nodes = 0, calls = 0, overflow = 0;
    for (unsigned c = 0; c < cases; c++) {
        setup();
        if ((int)c < from) continue;   /* SKEL_DT_FROM=N: cases before N only generated (state carry-over check) */
        const int p24 = (greg(s1, HOST_FPU_CW) & 0x300u) == 0; runs24 += p24;
        nodes += nnodes;
        nlog[0] = nlog[1] = 0;
        if (dump == (int)c) {   /* SKEL_DT_DUMP=N: the inputs of case N */
            const uint32_t root = get32(g1, E0 + 4), M = get32(g1, 0x01A557FCu), ctx = get32(g1, 0x025EFE54u);
            fprintf(stderr, "DUMP case %u root %08x M %08x cb %08x ctx %08x:", c, root, M, get32(g1, 0x01A55834u), ctx);
            for (uint32_t o = 0; o < 0x40; o += 4) fprintf(stderr, " %08x", get32(g1, ctx + o));
            fprintf(stderr, "\n node:"); for (uint32_t o = 0; o < 0x38; o += 4) fprintf(stderr, " %08x", get32(g1, root + o));
            fprintf(stderr, "\n M:"); for (uint32_t o = 0; o < 0x30; o += 4) fprintf(stderr, " %08x", get32(g1, M + o));
            fprintf(stderr, "\n");
        }
        fesetround(FE_TONEAREST); feclearexcept(FE_ALL_EXCEPT);   /* the host flags are the translated code's x87 exception flags */
        side = 0; gc = g1; sub_782420(s1, 0x782420, g1);
        const int rm1 = fegetround(); fesetround(FE_TONEAREST); feclearexcept(FE_ALL_EXCEPT);
        side = 1; gc = g2; if (refref) sub_782420(s2, 0x782420, g2); else skn_782420(s2, 0x782420, g2);
        const int rm2 = fegetround(); fesetround(FE_TONEAREST);
        int diff = 0; uint32_t first = 0, fa = 0, fb = 0;
        for (int r = 0; r < nrg; r++) if (memcmp(g1 + rg[r].a, g2 + rg[r].a, rg[r].n))
            for (uint32_t o = 0; o + 4 <= rg[r].n; o += 4) {
                const uint32_t a = get32(g1, rg[r].a + o), b = get32(g2, rg[r].a + o);
                if (a == b) continue;
                if (isnan32(a) && isnan32(b)) { nanonly++; continue; }
                if (!diff) { first = rg[r].a + o; fa = a; fb = b; }
                diff = 1;
            }
        if (memcmp(g1 + E0, g2 + E0, STK + 0x100u - E0)) { diff = 1; if (!first) first = E0; }
        for (uint32_t a = SLO; a < E0; a += 4) if (get32(g1, a) != get32(g2, a)) below++;
        for (int i = 0; i < 8; i++) if (greg(s1, RO[i]) != greg(s2, RO[i])) diff = 1;
        if (x87_top(s1) != x87_top(s2)) diff = 1;
        { uint16_t w1, w2; memcpy(&w1, s1 + HOST_FPU_SW, 2); memcpy(&w2, s2 + HOST_FPU_SW, 2); if (w1 != w2) swdiff++; }
        if (rm1 != rm2) diff = 1;
        if (nlog[0] != nlog[1] || memcmp(logv[0], logv[1], (nlog[0] < NLOG ? nlog[0] : NLOG) * sizeof(call_rec))) {
            diff = 1;
            if (bad < 3) {
                fprintf(stderr, "case %u: call logs differ (%u/%u calls)\n", c, nlog[0], nlog[1]);
                for (unsigned q = 0; q < nlog[0] && q < nlog[1] && q < NLOG; q++) if (memcmp(&logv[0][q], &logv[1][q], sizeof(call_rec))) {
                    for (int sd = 0; sd < 2; sd++) { const call_rec *k = &logv[sd][q]; fprintf(stderr, "  #%u va %06x eax %08x ecx %08x edx %08x ebx %08x ebp %08x esi %08x edi %08x esp %08x st %08x %08x mtop %08x mh %08x\n", q, k->va, k->r[0], k->r[1], k->r[2], k->r[3], k->r[4], k->r[5], k->r[6], k->r[7], k->st[0], k->st[1], k->mtop, k->mh); }
                    break;
                }
            }
        }
        if (nlog[0] > NLOG) overflow++;
        calls += nlog[0];
        if (dump == (int)c) {
            const uint32_t M = get32(g1, 0x01A557FCu);
            fprintf(stderr, "DUMP after: M1"); for (uint32_t o = 0; o < 0x60; o += 4) fprintf(stderr, " %08x", get32(g1, M + o));
            fprintf(stderr, "\nDUMP after: M2"); for (uint32_t o = 0; o < 0x60; o += 4) fprintf(stderr, " %08x", get32(g2, M + o));
            fprintf(stderr, "\n");
        }
        if (diff) {
            if (bad < 5) {
                fprintf(stderr, "case %u (cw %s, %u nodes, odd %d) differs:", c, p24 ? "PC24" : "PC53", nnodes, odd);
                for (int i = 0; i < 8; i++) { const uint32_t a = greg(s1, RO[i]), b = greg(s2, RO[i]); if (a != b) fprintf(stderr, " reg%d %08x/%08x", i, a, b); }
                if (first) fprintf(stderr, " [%08x] %08x/%08x", first, fa, fb);
                fprintf(stderr, "\n");
            }
            bad++;
            for (int r = 0; r < nrg; r++) memcpy(g2 + rg[r].a, g1 + rg[r].a, rg[r].n);
        }
    }
    printf("skel walk 0x782420: %u cases (%u PC24), %u nodes, %u fake calls (%u cases over the log): %u differ; status word differs in %u (informational); "
           "below-ESP dwords differing %u (informational); NaN-only dwords %u\n", cases, runs24, nodes, calls, overflow, bad, swdiff, below, nanonly);
    printf("native paths: fast %llu fast40 %llu guest %llu flag-fallback %llu native walks %llu\n", (unsigned long long)sa2v_skel_cnt[0],
           (unsigned long long)sa2v_skel_cnt[1], (unsigned long long)sa2v_skel_cnt[2], (unsigned long long)sa2v_skel_cnt[3], (unsigned long long)sa2v_skel_cnt[5]);
    const int fail = bad || jumps;
    printf(fail ? "FAIL\n" : "PASS\n");
    return fail;
}
