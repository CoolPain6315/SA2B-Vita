/* ftol_diff.c: host difftest of the sprite-particle callback 0x6C9F90 with part_ftol (helper perf-ftol, 2026-11-12).
 * Three implementations of the same call, on identical random guest state:
 *   R   the translated (lifted) 0x6C9F90, which calls the translated (lifted) _ftol 0x8287C0 for real (build/x87sem/lift)
 *   N0  the x86c callback text tools/partnat/gen.sh inlines into the particle task (build/partnat/x86c/6c9f90_cb.c), part_ftol = 0
 *       (both _ftol calls through the CALL protocol into the shipping native sub_8287c0 of sa2v_native_misc.c)
 *   N1  the same text with part_ftol = 1 (PN_FTOL: both calls done in place)
 * Compared after the call: the eight registers, the x87 TOP, the control word, the stack window [E-100h, E+20h) (return address,
 * callee frame, saved registers, the scratch slots, the ftol frame), the particle (80h bytes) and the group (80h bytes).
 * Inputs: ordinary, around integers and halves, huge, negative, NaN, infinities, zeros, denormals, the 2^31 edge; control words
 * 007Fh (PC24), 027Fh (PC53) and the other rounding modes (the host rounding mode follows the CW, as the runtime keeps it);
 * the stack pointer at all 4-byte alignments. Mutants (SA2V_PART_MUT=4..9, see sa2v_partnat.c) must make N1 differ from R.
 * Usage: tools/partnat/ftol_diff.sh [CASES] [MUT]. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <fenv.h>
#include <time.h>
#include "offsets_host.h"

volatile uint8_t sa2v_preempt_flag;
volatile uint32_t sa2v_cur_fn;
int sa2v_perdraw;
void *sa2v_pd_call(void *s, uint32_t pc, void *m);
uint64_t __remill_undefined_64(void) { return 0; }
struct f80_undef { uint64_t m; uint16_t e; };
struct f80_undef __remill_undefined_f80(void) { struct f80_undef r = {0, 0}; return r; }
void sa2v_preempt(void *s) { (void)s; }
void *__remill_function_return(void *s, uint32_t pc, void *m) { (void)s; (void)pc; return m; }
void *sub_6c9f90(void *, uint32_t, void *);   /* lifted */
void *sub_8287c0(void *, uint32_t, void *);   /* lifted */
void *nat_cb(void *state, uint32_t pc, void *memory, int ft);
void nat_set_mut(int m);
void nat_counts(uint32_t *in, uint32_t *x87);
void *nat_cb_v(void *state, uint32_t pc, void *memory, int ft);
void nat_vcounts(uint32_t *n, uint32_t *bad);
static void *dispatch(void *s, uint32_t pc, void *m, const char *what) {
    if (pc == 0x8287c0) return sub_8287c0(s, pc, m);
    if (pc == 0x6c9f90) return sub_6c9f90(s, pc, m);   /* the verify mode's translated callback */
    fprintf(stderr, "unexpected %s to 0x%08x\n", what, pc);
    exit(3);
}
void *__remill_jump(void *s, uint32_t pc, void *m) { return dispatch(s, pc, m, "jump"); }
void *__remill_function_call(void *s, uint32_t pc, void *m) { return dispatch(s, pc, m, "call"); }
void *__remill_missing_block(void *s, uint32_t pc, void *m) { return dispatch(s, pc, m, "missing block"); }
void *__remill_error(void *s, uint32_t pc, void *m) { (void)s; (void)m; fprintf(stderr, "remill error at 0x%08x\n", pc); exit(3); }
void *sa2v_pd_call(void *s, uint32_t pc, void *m) { return __remill_function_call(s, pc, m); }

/* x87 runtime pieces the lifted code needs (as tools/x87sem/difftest/misc_native_diff.c) */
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

/* a float bit pattern: ordinary, near integers and halves, huge, negative, NaN (quiet and signalling), infinities, zeros,
 * denormals, the 2^31 edge */
static uint32_t fbits(void) {
    float f;
    switch (rnd() % 12) {
    case 0: f = (float)((double)(rnd() & 0xFFFFF) / 1048575.0 * 200.0 - 100.0); break;
    case 1: { const int k = (int)(rnd() % 4001) - 2000; const float h[] = {0.0f, 0.5f, 0.25f, 0.75f, 0.999f, 0.001f, -0.5f, -0.001f}; f = (float)k + h[rnd() % 8]; break; }
    case 2: f = (float)((double)(rnd() & 0xFFFFF) / 1048575.0 * 2.0 - 1.0) * 1e10f; break;
    case 3: f = (float)((double)(rnd() & 0xFFFFF) / 1048575.0 * 2.0 - 1.0) * 1e19f; break;
    case 4: { const uint32_t sp[] = {0x7F800000u, 0xFF800000u, 0x7FC00000u, 0xFFC00000u, 0x7F800001u, 0xFF800001u, 0x7FFFFFFFu, 0x7F7FFFFFu, 0xFF7FFFFFu};
              return sp[rnd() % 9]; }
    case 5: { const float z[] = {0.0f, -0.0f}; f = z[rnd() & 1]; break; }
    case 6: return (rnd() & 0x7FFFFF) | ((rnd() & 1) ? 0x80000000u : 0);                       /* denormal */
    case 7: { const float e[] = {2147483648.0f, -2147483648.0f, 2147483520.0f, -2147483904.0f, 2147483904.0f, 4294967296.0f, 65536.0f, 32768.0f, -32769.0f, 32767.5f, -32768.5f, 65535.5f};
              f = e[rnd() % 12]; break; }
    case 8: f = (float)((double)(rnd() & 0xFFFFF) / 1048575.0 * 70000.0 - 35000.0); break;     /* the cwde range */
    case 9: return rnd() ^ (rnd() << 16);                                                        /* any bit pattern */
    default: f = (float)((double)(rnd() & 0xFFFFF) / 1048575.0 * 20.0 - 10.0); break;
    }
    uint32_t u; memcpy(&u, &f, 4); return u;
}

/* no NaN: with two NaN operands in one x87 operation the x87 picks the larger significand and the host (and the x86c natives,
 * all of them, unrelated to part_ftol) the first operand, so a payload can differ; one NaN per case propagates identically */
static uint32_t fbits_nn(void) { uint32_t u; do { u = fbits(); } while ((u & 0x7F800000u) == 0x7F800000u && (u & 0x007FFFFFu)); return u; }

static const unsigned REGS[8] = {HOST_EAX, HOST_ECX, HOST_EDX, HOST_EBX, HOST_ESI, HOST_EDI, HOST_EBP, HOST_ESP};
static const char *RN[8] = {"eax", "ecx", "edx", "ebx", "esi", "edi", "ebp", "esp"};

int main(int argc, char **argv) {
    const unsigned cases = argc > 1 ? (unsigned)atoi(argv[1]) : 100000;
    const int mut = argc > 2 ? atoi(argv[2]) : 0;
    const char *img = argc > 3 ? argv[3] : "game-files/steam/sonic2app.exe.unpacked.exe";
    nat_set_mut(mut);
    if (getenv("BENCH")) {   /* host-time per callback, part_ftol 0 vs 1 (ESTIMATE for the Vita: different CPU and compiler): BENCH=iterations */
        const unsigned it = (unsigned)atoi(getenv("BENCH"));
        uint8_t *g = calloc(MEM, 1), tpl[0x100]; load_image(g, argc > 3 ? argv[3] : "game-files/steam/sonic2app.exe.unpacked.exe");
        const uint32_t E = 0x001F0000u, G = 0x00100000u, P = 0x00110000u;
        put32(g, 0x01D19BA4u, 1); put32(g, E, 0x4922D6u); put32(g, E + 4, G); put32(g, E + 8, P);
        memset(g + G, 0, 0x80); memset(g + P, 0, 0x80);
        put32(g, G + 0x0C, 200);
        const struct { uint32_t o; float v; } gf[] = {{0x10, 1.25f}, {0x14, 0.98f}, {0x18, 0.01f}, {0x1C, 0.5f}},
            pf[] = {{0x04, 3.0f}, {0x08, 4.0f}, {0x0C, 5.0f}, {0x10, 6.0f}, {0x18, 7.3f}, {0x20, 0.1f}, {0x24, 0.2f}, {0x28, 0.3f}, {0x38, 2.7f}};
        for (unsigned i = 0; i < 4; i++) memcpy(g + G + gf[i].o, &gf[i].v, 4);
        for (unsigned i = 0; i < 9; i++) memcpy(g + P + pf[i].o, &pf[i].v, 4);
        put32(g, P + 0x2C, 1);
        memcpy(tpl, g + P, 0x80);
        uint8_t st[4096]; memset(st, 0, sizeof st); put32(st, HOST_ESP, E); { const uint16_t cw = 0x007F; memcpy(st + HOST_FPU_CW, &cw, 2); }
        for (int ft = 0; ft < 2; ft++) for (int rep = 0; rep < 3; rep++) {
            struct timespec a, b; clock_gettime(CLOCK_MONOTONIC, &a);
            for (unsigned i = 0; i < it; i++) { memcpy(g + P, tpl, 0x80); put32(st, HOST_ESP, E); nat_cb(st, 0x6c9f90, g, ft); put32(g, E, 0x4922D6u); put32(g, E + 4, G); put32(g, E + 8, P); }
            clock_gettime(CLOCK_MONOTONIC, &b);
            printf("BENCH part_ftol %d: %.2f ns per callback (%u calls, incl. a 0x80-byte particle reset)\n", ft, ((b.tv_sec - a.tv_sec) * 1e9 + (b.tv_nsec - a.tv_nsec)) / it, it);
        }
        return 0;
    }
    uint8_t *gr = calloc(MEM, 1), *g0 = calloc(MEM, 1), *g1 = calloc(MEM, 1), *g2 = calloc(MEM, 1);
    if (!gr || !g0 || !g1 || !g2) { fprintf(stderr, "alloc\n"); return 2; }
    load_image(gr, img);
    memcpy(g0, gr, MEM); memcpy(g1, gr, MEM); memcpy(g2, gr, MEM);
    static const uint16_t cws[] = {0x007F, 0x027F, 0x007F, 0x027F, 0x047F, 0x087F, 0x0C7F, 0x067F, 0x0A7F, 0x007F};
    static const int modes[] = {FE_TONEAREST, FE_DOWNWARD, FE_UPWARD, FE_TOWARDZERO};
    unsigned bad[3] = {0, 0, 0}, sw_flag_diff[3] = {0, 0, 0}, sse_off = 0, lt = 0, ge = 0;   /* bad: N0 vs R, N1 vs R, N1 vs N0 */
    unsigned fields[3][32], shown = 0, nan_cases = 0, cv_nan = 0, cv_big = 0, cv_frac = 0, cv_int = 0, cv_w16 = 0; memset(fields, 0, sizeof fields);
    for (unsigned c = 0; c < cases; c++) {
        const uint16_t cw = cws[c % (sizeof cws / sizeof cws[0])];
        const int rc = (cw >> 10) & 3;
        const uint32_t E = 0x001F0000u - 4u * (rnd() & 15), G = 0x00100000u + 0x100u * (rnd() & 63), P = 0x00110000u + 0x100u * (rnd() & 63);
        const uint32_t sse = (c % 97 == 96) ? 0u : 1u;   /* 0x1D19BA4: the x87 path now and then (N1 falls back to the CALL there) */
        sse_off += !sse;
        /* the shared random guest state, written to all three memories */
        for (uint32_t i = E - 0x100; i < E + 0x20; i += 4) put32(gr, i, rnd() ^ (rnd() << 12));
        for (uint32_t i = 0; i < 0x80; i += 4) { put32(gr, G + i, fbits_nn()); put32(gr, P + i, fbits_nn()); }
        if (rnd() % 3 == 0) {   /* exactly one NaN among the float fields the callback reads (4 payload / sign shapes) */
            static const uint32_t pf[] = {0x04, 0x08, 0x0C, 0x10, 0x18, 0x20, 0x24, 0x28, 0x38}, gf[] = {0x10, 0x14, 0x18, 0x1C};
            static const uint32_t nb[] = {0x7FC00000u, 0xFFC00000u, 0x7F800001u, 0xFF800123u, 0x7FFFFFFFu, 0xFFFFFFFFu};
            const uint32_t k = rnd() % 13;
            put32(gr, k < 9 ? P + pf[k] : G + gf[k - 9], nb[rnd() % 6]);
            nan_cases++;
        }
        put32(gr, P + 0x00, rnd());                                       /* [esi]: added to [esi+2Ch] */
        put32(gr, P + 0x2C, rnd() % 8 ? rnd() % 4000 : rnd());
        put32(gr, G + 0x0C, rnd() % 4 ? rnd() % 70 : (rnd() % 4 ? 0u : rnd()));   /* the unsigned limit EDI */
        put32(gr, 0x01D19BA4u, sse);
        put32(gr, E, 0x4922D6u); put32(gr, E + 4, G); put32(gr, E + 8, P);   /* ret, group, particle */
        memcpy(g0 + E - 0x100, gr + E - 0x100, 0x120); memcpy(g1 + E - 0x100, gr + E - 0x100, 0x120); memcpy(g2 + E - 0x100, gr + E - 0x100, 0x120);
        memcpy(g0 + G, gr + G, 0x80); memcpy(g1 + G, gr + G, 0x80); memcpy(g0 + P, gr + P, 0x80); memcpy(g1 + P, gr + P, 0x80);
        memcpy(g2 + G, gr + G, 0x80); memcpy(g2 + P, gr + P, 0x80);
        put32(g0, 0x01D19BA4u, sse); put32(g1, 0x01D19BA4u, sse); put32(g2, 0x01D19BA4u, sse);
        uint8_t sr[4096], s0[4096], s1[4096], s2[4096]; memset(sr, 0, sizeof sr);
        for (int i = 0; i < 7; i++) put32(sr, REGS[i], rnd() ^ (rnd() << 12));
        put32(sr, HOST_ESP, E);
        memcpy(sr + HOST_FPU_CW, &cw, 2);
        const unsigned top = rnd() & 7;
        const uint16_t sw = (uint16_t)((top << 11) | (rnd() & 0x47FFu & ~0x3800u));   /* TOP random, the flag bits random too */
        memcpy(sr + HOST_FPU_SW, &sw, 2);
        memcpy(s0, sr, sizeof sr); memcpy(s1, sr, sizeof sr); memcpy(s2, sr, sizeof sr); put32(s2, HOST_ESP, E + 4);   /* verify run: the call site's ESP */
        /* R: translated */
        fesetround(modes[rc]); sub_6c9f90(sr, 0x6c9f90, gr);
        fesetround(modes[rc]); nat_cb(s0, 0x6c9f90, g0, 0);
        fesetround(modes[rc]); nat_cb(s1, 0x6c9f90, g1, 1);
        fesetround(modes[rc]); nat_cb_v(s2, 0x491be0, g2, 1);   /* particle_nat=2 + part_ftol=1 as the main runs it */
        fesetround(FE_TONEAREST);
        /* compare */
        const uint8_t *ss[3] = {s0, s1, s1}, *sx[3] = {sr, sr, s0};
        const uint8_t *gg[3] = {g0, g1, g1}, *gx[3] = {gr, gr, g0};
        for (int k = 0; k < 3; k++) {
            int d = 0;
            for (int i = 0; i < 8; i++) if (memcmp(ss[k] + REGS[i], sx[k] + REGS[i], 4)) { d = 1; fields[k][i]++; }
            uint16_t wa, wb; memcpy(&wa, ss[k] + HOST_FPU_SW, 2); memcpy(&wb, sx[k] + HOST_FPU_SW, 2);
            if ((wa ^ wb) & 0x3800u) { d = 1; fields[k][8]++; }
            if ((wa ^ wb) & ~0x3800u) sw_flag_diff[k]++;     /* informational: the flag bits C0-C3 / exceptions (the runtime's verify uses its local swbase) */
            uint16_t ca, cb2; memcpy(&ca, ss[k] + HOST_FPU_CW, 2); memcpy(&cb2, sx[k] + HOST_FPU_CW, 2);
            if (ca != cb2) { d = 1; fields[k][9]++; }
            if (memcmp(gg[k] + E - 0x100, gx[k] + E - 0x100, 0x120)) { d = 1; fields[k][10]++; }
            if (memcmp(gg[k] + G, gx[k] + G, 0x80)) { d = 1; fields[k][11]++; }
            if (memcmp(gg[k] + P, gx[k] + P, 0x80)) { d = 1; fields[k][12]++; }
            if (d && k == (getenv("DBGK") ? 1 : 0) && shown < 6) {   /* first differences, for the log */
                shown++;
                printf("  diff case %u cw %04x sse %u E %x: ", c, cw, sse, E);
                for (uint32_t i = 0; i < 0x120; i++) if (gg[k][E - 0x100 + i] != gx[k][E - 0x100 + i]) { printf("stack E%+d (%02x/%02x) ", (int)i - 0x100, gg[k][E - 0x100 + i], gx[k][E - 0x100 + i]); break; }
                for (uint32_t i = 0; i < 0x80; i++) if (gg[k][P + i] != gx[k][P + i]) { printf("particle +%x (%02x/%02x; in %08x %08x) ", i, gg[k][P + i], gx[k][P + i], get32(gr, P + (i & ~3u)), 0u); break; }
                printf("ecx R %08x N0 %08x N1 %08x eax R %08x N1 %08x\n", get32(sr, HOST_ECX), get32(s0, HOST_ECX), get32(s1, HOST_ECX), get32(sr, HOST_EAX), get32(s1, HOST_EAX));
            }
            bad[k] += (unsigned)d;
        }
        { const uint32_t a = get32(sr, HOST_EAX); if (a == 0) lt++; else ge++;   /* EAX 0: the callback returned 0 (particle stays); 1: the limit branch */
          float xf; memcpy(&xf, gr + P + 0x18, 4);   /* the second _ftol's argument as the callback leaves it (clamped when the limit was hit) */
          if (xf != xf) cv_nan++; else if (fabsf(xf) >= 2147483648.0f) cv_big++; else if (xf != truncf(xf)) cv_frac++; else cv_int++;
          if (xf >= 32768.0f || xf < -32768.0f) cv_w16++; }
    }
    uint32_t in, x87, vn, vbad; nat_counts(&in, &x87); nat_vcounts(&vn, &vbad);
    printf("cases %u (one NaN operand in %u, x87 _ftol path in %u, result EAX==0 in %u): N0 (part_ftol 0) vs translated: %u differ; N1 (part_ftol 1) vs translated: %u differ; N1 vs N0: %u differ\n",
           cases, nan_cases, sse_off, lt, bad[0], bad[1], bad[2]);
    printf("  N1 ran %u _ftol calls in place, %u through the CALL protocol (x87 path); SW flag-bit-only differences (informational): N0 %u, N1 %u\n", in, x87, sw_flag_diff[0], sw_flag_diff[1]);
    printf("  verify mode (particle_nat=2, part_ftol=1, the shipping PN_CB_BEGIN / PN_CB_END): verify cb %u mism %u\n", vn, vbad);
    static const char *fn[13] = {"eax", "ecx", "edx", "ebx", "esi", "edi", "ebp", "esp", "TOP", "CW", "stack", "group", "particle"};
    for (int k = 0; k < 3; k++) {
        if (!bad[k]) continue;
        printf("  %s differing fields:", k == 0 ? "N0 vs R" : k == 1 ? "N1 vs R" : "N1 vs N0");
        for (int i = 0; i < 13; i++) if (fields[k][i]) printf(" %s=%u", fn[i], fields[k][i]);
        printf("\n");
    }
    printf("  coverage (second _ftol argument as left): NaN %u, |x| >= 2^31 %u, fractional %u, integral %u, outside the 16-bit cwde range %u; callback returned 0 in %u, 1 in %u\n", cv_nan, cv_big, cv_frac, cv_int, cv_w16, lt, ge);
    (void)RN;
    if (mut) { printf("MUTANT %d: %s; verify mode: %s\n", mut, bad[1] ? "CAUGHT by the difftest (N1 differs from the translated code)" : "NOT CAUGHT by the difftest", vbad ? "CAUGHT (mism > 0)" : "NOT CAUGHT"); return (bad[1] && vbad) ? 0 : 1; }
    return (bad[0] || bad[1] || bad[2] || vbad || vn != cases) ? 1 : 0;
}
