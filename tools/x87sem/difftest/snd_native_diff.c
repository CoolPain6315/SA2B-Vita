/* Differential test: the sound-thread natives (runtime/native/sa2v_native_snd.c, built as native_*) against the
 * translated guest functions (build/x87sem/lift/boot_<va>.sa2v.host.o) on random inputs, x87 CW 0x27F and 0x7F.
 * Both sides call the same translated callees (memset, the CRI mixers, the channel-set init, __chkstk); the
 * callbacks/hooks/imports are logging fakes at 0x5015xx, so every call is compared with its registers, arguments
 * and (where it reads them) the data it sees. The game image's sections are loaded into guest memory (the natives
 * read constants from .rdata). Run: tools/x87sem/difftest/snd_native_diff.sh [CASES]. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <fenv.h>
#include <time.h>
#include "offsets_host.h"

typedef void *(*fn_t)(void *, uint32_t, void *);
void *native_7845c0(void *, uint32_t, void *); void *native_7d0a70(void *, uint32_t, void *);
void *native_841d90(void *, uint32_t, void *); void *native_84bda0(void *, uint32_t, void *);
#define PARTS(X) X(7845c0) X(7d0a70) X(841d90) X(84bda0) X(7acde0) X(841970) X(832da0) X(8418b0) X(84ba80) X(7bdee0) \
    X(7a597f) X(852198) X(7b4a97) X(501510) X(501520) X(501530) X(501540) X(501550)
#define DECL(v) void *sub_##v(void *, uint32_t, void *);
PARTS(DECL)
static const struct { uint32_t pc; fn_t f; } parts[] = {
#define ENT(v) {0x##v, sub_##v},
    PARTS(ENT)
};

volatile uint8_t sa2v_preempt_flag;
volatile uint32_t sa2v_cur_fn;
uint64_t __remill_undefined_64(void) { return 0; }
struct f80_undef { uint64_t m; uint16_t e; };
struct f80_undef __remill_undefined_f80(void) { struct f80_undef r = {0, 0}; return r; }
void sa2v_preempt(void *s) { (void)s; }
void *__remill_function_return(void *s, uint32_t pc, void *m) { (void)s; (void)pc; return m; }
static void *dispatch(void *s, uint32_t pc, void *m, const char *what) {
    for (unsigned i = 0; i < sizeof parts / sizeof parts[0]; i++) if (parts[i].pc == pc) return parts[i].f(s, pc, m);
    fprintf(stderr, "unexpected %s to 0x%08x\n", what, pc);
    exit(3);
}
void *__remill_jump(void *s, uint32_t pc, void *m) { return dispatch(s, pc, m, "jump"); }
void *__remill_function_call(void *s, uint32_t pc, void *m) { return dispatch(s, pc, m, "call"); }
void *__remill_missing_block(void *s, uint32_t pc, void *m) { return dispatch(s, pc, m, "missing block"); }
void *__remill_error(void *s, uint32_t pc, void *m) { (void)s; (void)m; fprintf(stderr, "remill error at 0x%08x\n", pc); exit(3); }

/* x87 runtime pieces the translated code needs (as misc_native_diff.c) */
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

#define MEM 0x02800000u
static uint32_t rng = 777;
static uint32_t rnd(void) { rng = rng * 1664525u + 1013904223u; return rng >> 8; }
static void put32(uint8_t *g, uint32_t a, uint32_t v) { memcpy(g + a, &v, 4); }
static uint32_t get32(const uint8_t *g, uint32_t a) { uint32_t v; memcpy(&v, g + a, 4); return v; }
static float fr(float lo, float hi) { return lo + (hi - lo) * (float)(rnd() & 0xFFFFF) / 1048575.0f; }
static void putf(uint8_t *g, uint32_t a, float f) { memcpy(g + a, &f, 4); }

static void load_image(uint8_t *g, const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) { perror(path); exit(2); }
    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *d = malloc((size_t)sz);
    if (fread(d, 1, (size_t)sz, f) != (size_t)sz) { perror("read"); exit(2); }
    fclose(f);
    uint32_t pe, ib; uint16_t ns, osz;
    memcpy(&pe, d + 0x3C, 4); memcpy(&ns, d + pe + 6, 2); memcpy(&osz, d + pe + 20, 2); memcpy(&ib, d + pe + 52, 4);
    for (unsigned i = 0; i < ns; i++) {
        const uint8_t *h = d + pe + 24 + osz + 40 * i;
        uint32_t vs, va, rs, ra;
        memcpy(&vs, h + 8, 4); memcpy(&va, h + 12, 4); memcpy(&rs, h + 16, 4); memcpy(&ra, h + 20, 4);
        uint32_t n = rs < vs ? rs : vs;
        if (ib + va + n <= MEM) memcpy(g + ib + va, d + ra, n);
    }
    free(d);
}

static const unsigned REGS[8] = {HOST_EAX, HOST_ECX, HOST_EDX, HOST_EBX, HOST_ESI, HOST_EDI, HOST_EBP, HOST_ESP};

/* call log: each fake hashes the registers (all eight), its arguments, the x87 TOP and the data it reads */
static uint32_t clog[2][4096], nlog, run;
static uint32_t mix(uint32_t h, uint32_t v) { h ^= v; h *= 16777619u; return h ^ (h >> 15); }
/* Signalling NaNs in the producer's FLD/FSTP copies: the x87 (and the native) store them quieted (bit 22 set); the
 * translated code does not quiet them by design (tools/x87sem/make_sa2v_x87.py step 3, "fld_quiet_dropped") and, since
 * the host compiler folds the float -> double -> float pair (objects rebuilt 2026-10-24; earlier ones kept the
 * conversions and so quieted), copies the bits unchanged. A NaN payload difference only, counted apart: the submit fake
 * hashes samples in their quiet form and the block compare accepts a quiet-bit-only difference on a signalling NaN. */
static int is_snan32(uint32_t v) { return (v & 0x7FC00000u) == 0x7F800000u && (v & 0x003FFFFFu); }
static unsigned snan_blk[2];   /* signalling NaN samples seen by the submit fake, per side */
static uint32_t snan_q(uint32_t v, unsigned side) { if (is_snan32(v)) { snan_blk[side]++; return v | 0x00400000u; } return v; }
/* memcmp, but a dword that is a signalling NaN on one side and the same NaN quieted on the other counts in *q */
static int cmp_snan(const uint8_t *a, const uint8_t *b, uint32_t n, unsigned *q) {
    if (!memcmp(a, b, n)) return 0;
    for (uint32_t i = 0; i + 4 <= n; i += 4) {
        uint32_t x, y; memcpy(&x, a + i, 4); memcpy(&y, b + i, 4);
        if (x == y) continue;
        if ((x ^ y) == 0x00400000u && (is_snan32(x) || is_snan32(y))) { (*q)++; continue; }
        return 1;
    }
    return memcmp(a + (n & ~3u), b + (n & ~3u), n & 3u) != 0;
}
static uint32_t log_call(uint8_t *s, uint8_t *g, uint32_t pc, int nargs) {
    uint32_t h = 2166136261u ^ pc, esp = get32(s, HOST_ESP);
    for (int i = 0; i < 8; i++) h = mix(h, get32(s, REGS[i]));
    for (int i = 0; i < nargs; i++) h = mix(h, get32(g, esp + 4 + 4 * i));
    uint16_t sw; memcpy(&sw, s + HOST_FPU_SW, 2); h = mix(h, sw & 0x3800u);
    { const uint32_t fsb = get32(s, HOST_DSBASE - 16); h = mix(h, get32(g, fsb)); }
    return h;
}
static void log_put(uint32_t h) { if (nlog < 4096) clog[run][nlog++] = h; }
static void fake_ret(uint8_t *s, uint32_t h, uint32_t pop) {
    put32(s, HOST_EAX, h); put32(s, HOST_ECX, h * 3); put32(s, HOST_EDX, h * 5);
    put32(s, HOST_ESP, get32(s, HOST_ESP) + 4 + pop);
}

/* ---- 0x7845C0 fakes: EnterCriticalSection / LeaveCriticalSection (stdcall 1), the render callback (cdecl (ctx,
 * 6, ch, 200h): fills the six buffers, returns n), SourceVoice::SubmitSourceBuffer (stdcall 3: logs the block) */
static uint32_t cb_n;
void *sub_501530(void *st, uint32_t pc, void *m) { (void)pc; uint8_t *s = st, *g = m; uint32_t h = log_call(s, g, 0x501530, 1); log_put(h); fake_ret(s, h, 4); return m; }
void *sub_501540(void *st, uint32_t pc, void *m) { (void)pc; uint8_t *s = st, *g = m; uint32_t h = log_call(s, g, 0x501540, 1); log_put(h); fake_ret(s, h, 4); return m; }
void *sub_501510(void *st, uint32_t pc, void *m) {
    (void)pc; uint8_t *s = st, *g = m;
    const uint32_t h = log_call(s, g, 0x501510, 4), ch = get32(g, get32(s, HOST_ESP) + 12);
    log_put(h);
    for (uint32_t k = 0; k < 6; k++) {
        const uint32_t b = get32(g, ch + 4 * k);
        for (uint32_t i = 0; i < 0x200; i++) {
            const uint32_t r = mix(h, k * 4096 + i);
            uint32_t v;
            if (r % 97 == 0) v = 0x7F800001u | (r & 0x3FFF00u);       /* signalling NaN */
            else if (r % 89 == 0) v = 0x7FC00000u | (r & 0xFFu);      /* quiet NaN */
            else { float f = (float)((int32_t)(r % 20001u) - 10000) * 1e-4f; memcpy(&v, &f, 4); }
            put32(g, b + 4 * i, v);
        }
    }
    put32(s, HOST_EAX, cb_n); put32(s, HOST_ECX, h * 3); put32(s, HOST_EDX, h * 5);
    put32(s, HOST_ESP, get32(s, HOST_ESP) + 4);
    return m;
}
void *sub_501520(void *st, uint32_t pc, void *m) {
    (void)pc; uint8_t *s = st, *g = m;
    uint32_t h = log_call(s, g, 0x501520, 3);
    const uint32_t buf = get32(g, get32(s, HOST_ESP) + 8);
    for (uint32_t i = 0; i < 9; i++) h = mix(h, get32(g, buf + 4 * i));
    const uint32_t blk = get32(g, buf + 8), n = get32(g, buf + 4);
    for (uint32_t i = 0; i < n && i < 0xC000; i += 4) h = mix(h, snan_q(get32(g, blk + i), run));
    log_put(h); fake_ret(s, h, 12); return m;
}

/* ---- CRI hooks (thiscall (&set), ret 4): fill the set's channel count, n, flags and samples */
static uint32_t hk_nch, hk_n, hk_flags;
void *sub_501550(void *st, uint32_t pc, void *m) {
    (void)pc; uint8_t *s = st, *g = m;
    const uint32_t L = get32(g, get32(s, HOST_ESP) + 4);
    const uint32_t h = log_call(s, g, 0x501550, 1);
    log_put(h);
    put32(g, L + 0x44, hk_nch); put32(g, L + 0x48, hk_n);
    for (uint32_t i = 0; i < 8; i++) {
        g[L + 0x50 + i] = (uint8_t)(hk_flags >> (2 * i) & 3) == 3 ? 2 : (uint8_t)((hk_flags >> (2 * i)) & 1);
        const uint32_t b = get32(g, L + 4 * i);
        for (uint32_t k = 0; k < 0x81 && b; k++) putf(g, b + 4 * k, (float)((int32_t)(mix(h, i * 977 + k) % 20001u) - 10000) * 1e-4f);
    }
    fake_ret(s, h, 4);
    return m;
}
/* the CRI error reporter 0x852198 (0x84BA80 calls it when B's count is not 8): logging fake, cdecl */
void *sub_852198(void *st, uint32_t pc, void *m) { (void)pc; uint8_t *s = st, *g = m; uint32_t h = log_call(s, g, 0x852198, 3); log_put(h); fake_ret(s, h, 0); return m; }
void *sub_7b4a97(void *st, uint32_t pc, void *m) { (void)st; (void)m; fprintf(stderr, "cookie check failed (0x%x)\n", pc); exit(3); }

static int regs_differ(uint8_t *s1, uint8_t *s2) {
    for (int i = 0; i < 8; i++) if (memcmp(s1 + REGS[i], s2 + REGS[i], 4)) return 1;
    if (memcmp(s1 + HOST_FPU_SW, s2 + HOST_FPU_SW, 2)) return 1;
    if (memcmp(s1 + HOST_DSBASE - 16, s2 + HOST_DSBASE - 16, 4)) return 1;
    return 0;
}
static void report(const char *what, unsigned c, uint8_t *s1, uint8_t *s2, uint8_t *g1, uint8_t *g2, uint32_t lo, uint32_t n, unsigned n0, unsigned n1) {
    uint16_t w1, w2; memcpy(&w1, s1 + HOST_FPU_SW, 2); memcpy(&w2, s2 + HOST_FPU_SW, 2);
    fprintf(stderr, "%s differs (case %u, SW %04x/%04x, calls %u/%u):", what, c, w1, w2, n0, n1);
    for (int i = 0; i < 8; i++) { uint32_t a = get32(s1, REGS[i]), b = get32(s2, REGS[i]); if (a != b) fprintf(stderr, " r%d %x/%x", i, a, b); }
    for (uint32_t i = 0; i < n; i += 4) if (get32(g1, lo + i) != get32(g2, lo + i)) { fprintf(stderr, " mem %x %08x/%08x", lo + i, get32(g1, lo + i), get32(g2, lo + i)); break; }
    if (n0 == n1) for (unsigned i = 0; i < n0; i++) if (clog[0][i] != clog[1][i]) { fprintf(stderr, " call #%u differs", i); break; }
    fprintf(stderr, "\n");
}
static void setup_state(uint8_t *s1, uint32_t E, uint16_t cw, uint32_t TIB) {
    memset(s1, 0, 4096);
    for (int i = 0; i < 7; i++) put32(s1, REGS[i], rnd());
    put32(s1, HOST_ESP, E); put32(s1, HOST_DSBASE - 16, TIB);
    memcpy(s1 + HOST_FPU_CW, &cw, 2);
    const uint16_t sw = (uint16_t)(((rnd() & 7) << 11) | (rnd() & 0x4500u));
    memcpy(s1 + HOST_FPU_SW, &sw, 2);
}
/* host time spent in each side (informational: x86-64 host, includes the callees both sides share) */
static double t_lifted, t_native;
static double now_s(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + 1e-9 * (double)t.tv_nsec; }
static void times(const char *what) {
    printf("  host time %s: translated %.1f ms, native %.1f ms (%.1fx)\n", what, 1e3 * t_lifted, 1e3 * t_native, t_lifted / t_native);
    t_lifted = t_native = 0;
}
static unsigned run_pair(fn_t lifted, fn_t native, uint32_t pc, uint8_t *s1, uint8_t *s2, uint8_t *g1, uint8_t *g2) {
    memcpy(s2, s1, 4096);
    run = 0; nlog = 0; memset(clog, 0, sizeof clog);
    double t0 = now_s();
    lifted(s1, pc, g1);
    t_lifted += now_s() - t0;
    const unsigned n0 = nlog; run = 1; nlog = 0;
    t0 = now_s();
    native(s2, pc, g2);
    t_native += now_s() - t0;
    return n0;
}

/* ---- 0x7845C0: callback present/absent/O->[4] != 1, n 0..200h (and some over), block index 0..3, channel maps
 * (permutations, repeats, out-of-range entries), SNaN/QNaN samples */
static void test_producer(uint8_t *g1, uint8_t *g2, unsigned cases) {
    const uint32_t O = 0x00200000u, OSZ = 0x34000u, E = 0x001F0000u, VOICE = 0x00100000u, TIB = 0x00100100u;
    unsigned bad = 0, submits = 0, hoisted_off = 0, snan_only = 0;
    snan_blk[0] = snan_blk[1] = 0;
    for (unsigned c = 0; c < cases; c++) {
        const uint16_t cw = c % 4 == 3 ? 0x007F : 0x027F;
        for (uint32_t i = 0; i < 0x40; i += 4) put32(g1, O + i, rnd());
        const uint32_t mode = rnd() % 6;
        put32(g1, O + 8, mode == 0 ? 0 : 0x501510u); put32(g1, O + 4, mode == 1 ? 2 : 1);
        put32(g1, O + 0x10, VOICE); put32(g1, VOICE, VOICE + 0x40); put32(g1, VOICE + 0x40 + 0x54, 0x501520u);
        put32(g1, O + 0x33014u, rnd() % 4);
        cb_n = rnd() % 8 == 0 ? 0 : rnd() % 4 == 0 ? 0x200 : rnd() % 0x201;
        /* the channel map */
        uint32_t map[6] = {0, 1, 2, 3, 4, 5};
        for (int i = 5; i > 0; i--) { int j = (int)(rnd() % (unsigned)(i + 1)); uint32_t t = map[i]; map[i] = map[j]; map[j] = t; }
        if (rnd() % 4 == 0) map[rnd() % 6] = map[rnd() % 6];
        for (int k = 0; k < 6; k++) put32(g1, 0x01751500u + 4 * k, map[k]);
        /* the block area: random old contents */
        for (uint32_t i = 0x3014; i < 0x33014; i += 0x400) put32(g1, O + i, rnd());
        for (uint32_t i = E - 0x80; i < E + 8; i += 4) put32(g1, i, rnd());
        put32(g1, E, 0x7847A5u);
        put32(g1, TIB, 0x12345678u);
        put32(g1, 0x008731ECu, 0x501530u); put32(g1, 0x00873120u, 0x501540u);
        memcpy(g2 + O, g1 + O, OSZ); memcpy(g2 + VOICE, g1 + VOICE, 0x200); memcpy(g2 + E - 0x80, g1 + E - 0x80, 0x88);
        memcpy(g2 + 0x01751500u, g1 + 0x01751500u, 0x18); memcpy(g2 + 0x008731ECu, g1 + 0x008731ECu, 4); memcpy(g2 + 0x00873120u, g1 + 0x00873120u, 4);
        uint8_t s1[4096], s2[4096];
        setup_state(s1, E, cw, TIB);
        put32(s1, HOST_ESI, O);
        const unsigned n0 = run_pair(sub_7845c0, native_7845c0, 0x7845c0, s1, s2, g1, g2);
        int diff = n0 != nlog || memcmp(clog[0], clog[1], sizeof clog[0]) != 0;
        diff |= cmp_snan(g1 + O, g2 + O, OSZ, &snan_only);
        diff |= memcmp(g1 + E - 0x58, g2 + E - 0x58, 0x60) != 0;      /* the frame (the guest's stores) and above */
        diff |= regs_differ(s1, s2);
        if (mode >= 2 ? cb_n : 1) submits++;
        if (diff && bad < 5) report("block producer 0x7845C0", c, s1, s2, g1, g2, O, OSZ, n0, nlog);
        bad += diff;
    }
    (void)hoisted_off;
    printf("block producer 0x7845C0: %u cases, %u differ (blocks submitted: %u); signalling NaN quiet-bit-only dwords %u "
           "(submitted signalling NaN samples: translated %u, native %u)\n", cases, bad, submits, snan_only, snan_blk[0], snan_blk[1]);
    times("0x7845C0");
    if (bad) exit(1);
}

/* ---- 0x7D0A70: stereo and mono, lengths (0, odd, negative), bad scales (L or R), random keys/coefficients */
static void test_adx(uint8_t *g1, uint8_t *g2, unsigned cases) {
    const uint32_t W = 0x00100000u, WSZ = 0x6000u, E = 0x001F0000u, IN = W, OL = W + 0x1000, OR = W + 0x2800, H0 = W + 0x4000, H1 = W + 0x4010, KEY = W + 0x4020;
    unsigned bad = 0, early = 0, monos = 0, frames = 0;
    for (unsigned c = 0; c < cases; c++) {
        const uint16_t cw = c % 4 == 3 ? 0x007F : 0x027F;
        for (uint32_t i = 0; i < WSZ; i += 4) put32(g1, W + i, rnd() ^ (rnd() << 12));
        const uint32_t pairs = rnd() % 12;
        for (uint32_t f = 0; f < 2 * pairs + 2; f++) g1[IN + 18 * f] = (uint8_t)(rnd() % 50 == 0 ? 0x80 | (rnd() & 0x7F) : rnd() & 0x1F);
        const uint32_t mono = rnd() & 1; monos += mono;
        put32(g1, 0x01763C14u, mono ? 1 + rnd() % 3 : 0); put32(g2, 0x01763C14u, get32(g1, 0x01763C14u));
        int32_t len = (int32_t)(pairs * 2 + (rnd() & 1));
        if (rnd() % 16 == 0) len = -(int32_t)(rnd() % 9);
        const int big = rnd() % 4 == 0;
        const int16_t c1 = (int16_t)(big ? rnd() : rnd() % 0x2000), c2 = (int16_t)(big ? rnd() : -(int)(rnd() % 0x1000));
        put32(g1, E, 0x7D0E00u); put32(g1, E + 4, IN); put32(g1, E + 8, (uint32_t)len); put32(g1, E + 0x0C, OL); put32(g1, E + 0x10, H0);
        put32(g1, E + 0x14, OR); put32(g1, E + 0x18, H1); put32(g1, E + 0x1C, (uint16_t)c1 | (rnd() << 16)); put32(g1, E + 0x20, (uint16_t)c2 | (rnd() << 16));
        put32(g1, E + 0x24, KEY); put32(g1, E + 0x28, rnd() % 4 ? rnd() & 0x7FFF : rnd()); put32(g1, E + 0x2C, rnd() % 4 ? rnd() & 0x7FFF : rnd());
        for (uint32_t i = E - 0x60; i < E; i += 4) put32(g1, i, rnd());
        memcpy(g2 + W, g1 + W, WSZ); memcpy(g2 + E - 0x60, g1 + E - 0x60, 0x90);
        uint8_t s1[4096], s2[4096];
        setup_state(s1, E, cw, 0x00300000u);
        const unsigned n0 = run_pair(sub_7d0a70, native_7d0a70, 0x7d0a70, s1, s2, g1, g2);
        int diff = memcmp(g1 + W, g2 + W, WSZ) != 0 || memcmp(g1 + E, g2 + E, 0x30) != 0 || regs_differ(s1, s2);
        if ((int32_t)get32(s1, HOST_EAX) != len) early++; else if (len > 0) frames += (uint32_t)len / 2;
        if (diff && bad < 5) report(mono ? "ADX mono 0x7D0A70" : "ADX stereo 0x7D0A70", c, s1, s2, g1, g2, W, WSZ, n0, nlog);
        bad += diff;
    }
    printf("ADX block decoder 0x7D0A70: %u cases, %u differ (mono: %u; stopped by a bad scale: %u; frame pairs: %u)\n",
           cases, bad, monos, early, frames);
    times("0x7D0A70");
    if (bad) exit(1);
}

/* gains for the CRI tests: ordinary, equal pairs, exactly 1, silence (|g| < 2^-15), zero, NaN */
static float gain_pick(void) {
    const uint32_t r = rnd() % 10;
    return r == 0 ? 1.0f : r == 1 ? 0.0f : r == 2 ? fr(-2e-5f, 2e-5f) : r == 3 ? __builtin_nanf("") : r == 4 ? -fr(0.0f, 1.0f) : fr(0.0f, 2.0f);
}

/* ---- 0x841D90: matrix mixer */
static void test_matrix(uint8_t *g1, uint8_t *g2, unsigned cases) {
    const uint32_t W = 0x00100000u, WSZ = 0x8000u, Ehi = 0x001F0000u, M = W, HOOKO = W + 0x400, Bs = W + 0x500, TIB = W + 0x600, OB = W + 0x1000;
    unsigned bad = 0, mixed = 0;
    for (unsigned c = 0; c < cases; c++) {
        const uint32_t E = (c & 1) ? Ehi : 0x00004000u;               /* low stack: L lies below B (32-bit wrap) */
        const uint16_t cw = c % 4 == 3 ? 0x007F : 0x027F;
        for (uint32_t i = 0; i < WSZ; i += 4) putf(g1, W + i, fr(-1.0f, 1.0f));
        put32(g1, M, HOOKO); put32(g1, HOOKO, HOOKO + 8); put32(g1, HOOKO + 8, 0x501550u);
        for (uint32_t i = 0; i < 72; i++) {
            const float nw = gain_pick();
            const float od = rnd() % 3 == 0 ? gain_pick() : nw;
            putf(g1, M + 4 + 4 * i, nw); putf(g1, M + 0x124 + 4 * i, od);
        }
        for (uint32_t i = 0; i < 8; i++) if (rnd() % 3 == 0) putf(g1, M + 0x224 + 4 * i, fr(-1e-5f, 1e-5f));
        const uint32_t bn = rnd() % 17;
        put32(g1, Bs + 0x40, bn); put32(g1, Bs + 0x48, rnd() % 0x81);
        for (uint32_t i = 0; i < 16; i++) { put32(g1, Bs + 4 * i, rnd() % 8 ? OB + 0x400 * (i & 7) : 0); g1[Bs + 0x50 + i] = (uint8_t)(rnd() & 1); }
        hk_nch = rnd() % 4 == 0 ? 0 : 1 + rnd() % 8; hk_n = rnd() % 4 ? 0x80 : rnd() % 0x81; hk_flags = rnd();
        put32(g1, TIB, 0x12345678u);
        put32(g1, E, 0x841A00u); put32(g1, E + 4, Bs); put32(g1, E + 8, M);
        for (uint32_t i = E - 0x1200; i < E; i += 4) put32(g1, i, rnd());
        put32(g1, 0x00917300u, 0x5C4E1A2Bu ^ c); put32(g2, 0x00917300u, get32(g1, 0x00917300u));
        memcpy(g2 + W, g1 + W, WSZ); memcpy(g2 + E - 0x1200, g1 + E - 0x1200, 0x1220);
        uint8_t s1[4096], s2[4096];
        setup_state(s1, E, cw, TIB);
        const unsigned n0 = run_pair(sub_841d90, native_841d90, 0x841d90, s1, s2, g1, g2);
        int diff = n0 != nlog || memcmp(clog[0], clog[1], sizeof clog[0]) != 0;
        diff |= memcmp(g1 + W, g2 + W, WSZ) != 0;
        diff |= memcmp(g1 + E - 0x18, g2 + E - 0x18, 0x24) != 0;    /* SEH record, cookie, args */
        const uint32_t L = E - 0x10BC + 0x24;
        diff |= memcmp(g1 + L, g2 + L, 0x60 + 0x204 * 8) != 0;
        diff |= regs_differ(s1, s2);
        for (uint32_t i = 0; i < 16; i++) mixed += g1[Bs + 0x50 + i];
        if (diff && bad < 5) report("matrix mixer 0x841D90", c, s1, s2, g1, g2, W, WSZ, n0, nlog);
        bad += diff;
    }
    printf("matrix mixer 0x841D90: %u cases, %u differ (output flags set: %u)\n", cases, bad, mixed);
    times("0x841D90");
    if (bad) exit(1);
}

/* ---- 0x84BDA0: gain stage (constant, 1, 0, ramp incl. NaN) */
static void test_gain(uint8_t *g1, uint8_t *g2, unsigned cases) {
    const uint32_t W = 0x00100000u, WSZ = 0x8000u, Ehi = 0x001F0000u, U = W, HOOKO = W + 0x400, Bs = W + 0x500, TIB = W + 0x600, OB = W + 0x1000;
    unsigned bad = 0, kinds[4] = {0, 0, 0, 0};
    for (unsigned c = 0; c < cases; c++) {
        const uint32_t E = (c & 1) ? Ehi : 0x00004000u;
        const uint16_t cw = c % 4 == 3 ? 0x007F : 0x027F;
        for (uint32_t i = 0; i < WSZ; i += 4) putf(g1, W + i, fr(-1.0f, 1.0f));
        put32(g1, U + 8, rnd() % 8 ? HOOKO : HOOKO + 0x40); put32(g1, HOOKO, HOOKO + 8); put32(g1, HOOKO + 8, HOOKO + 0x10);
        put32(g1, HOOKO + 0x10, 0x501550u); put32(g1, HOOKO + 0x40, 0);
        const uint32_t k = rnd() % 4;
        float cur = gain_pick(), prev = k == 3 ? gain_pick() : cur, a2 = rnd() % 3 ? 1.0f : fr(0.0f, 2.0f);
        if (k == 1) { cur = prev = 1.0f; a2 = 1.0f; }
        if (k == 2) { cur = prev = 0.0f; }
        putf(g1, U + 0x104, cur); putf(g1, U + 0x108, prev);
        const uint32_t bn = rnd() % 10 == 0 ? rnd() % 17 : 8;
        put32(g1, Bs + 0x40, bn); put32(g1, Bs + 0x48, rnd() % 0x81); putf(g1, Bs + 0x4C, fr(0.0f, 48000.0f)); put32(g1, Bs + 0x44, rnd() % 17);
        for (uint32_t i = 0; i < 16; i++) { put32(g1, Bs + 4 * i, rnd() % 8 ? OB + 0x400 * (i & 7) : 0); g1[Bs + 0x50 + i] = (uint8_t)(rnd() & 1); }
        hk_nch = rnd() % 4 == 0 ? 0 : 1 + rnd() % 8; hk_n = rnd() % 4 ? 0x80 : rnd() % 0x81; hk_flags = rnd();
        put32(g1, TIB, 0x12345678u);
        put32(g1, E, 0x84C400u); put32(g1, E + 4, Bs); putf(g1, E + 8, a2);
        for (uint32_t i = E - 0x1200; i < E; i += 4) put32(g1, i, rnd());
        put32(g1, 0x00917300u, 0x3A1C9E77u ^ c); put32(g2, 0x00917300u, get32(g1, 0x00917300u));
        memcpy(g2 + W, g1 + W, WSZ); memcpy(g2 + E - 0x1200, g1 + E - 0x1200, 0x1220);
        uint8_t s1[4096], s2[4096];
        setup_state(s1, E, cw, TIB);
        put32(s1, HOST_ECX, U);
        const unsigned n0 = run_pair(sub_84bda0, native_84bda0, 0x84bda0, s1, s2, g1, g2);
        int diff = n0 != nlog || memcmp(clog[0], clog[1], sizeof clog[0]) != 0;
        diff |= memcmp(g1 + W, g2 + W, WSZ) != 0;
        diff |= memcmp(g1 + E - 0x18, g2 + E - 0x18, 0x24) != 0;
        const uint32_t L = E - 0x10D0 + 0x40;
        diff |= memcmp(g1 + L, g2 + L, 0x60 + 0x204 * 8) != 0;
        diff |= regs_differ(s1, s2);
        kinds[k]++;
        if (diff && bad < 5) report("gain stage 0x84BDA0", c, s1, s2, g1, g2, W, WSZ, n0, nlog);
        bad += diff;
    }
    printf("gain stage 0x84BDA0: %u cases, %u differ (random %u, g=1 %u, g=0 %u, ramp %u)\n", cases, bad, kinds[0], kinds[1], kinds[2], kinds[3]);
    times("0x84BDA0");
    if (bad) exit(1);
}

int main(int argc, char **argv) {
    const unsigned cases = argc > 1 ? (unsigned)atoi(argv[1]) : 3000;
    const char *img = argc > 2 ? argv[2] : "game-files/steam/sonic2app.exe.unpacked.exe";
    uint8_t *g1 = calloc(1, MEM), *g2 = calloc(1, MEM);
    load_image(g1, img); memcpy(g2, g1, MEM);
    test_adx(g1, g2, cases);
    test_producer(g1, g2, cases);
    test_gain(g1, g2, cases);
    test_matrix(g1, g2, cases);
    return 0;
}
