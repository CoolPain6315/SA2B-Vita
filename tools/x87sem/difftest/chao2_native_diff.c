/* Differential test: native_56ea30 (runtime/native/sa2v_native_chao.c, gated native) vs the translated guest function (boot_56ea30.sa2v.host.o)
 * on random keyframe tables / nodes at CW 0x7F (PC24) and 0x27F (PC53), with chao_nat2 = 1 (native) or 2 (verify through the file's own
 * wrapper against the translated body). The callee 0x427470 is a recording fake shared by both sides. Compared: guest memory windows, eight
 * registers, x87 TOP/CW, the host rounding mode, the call log. Usage: chao2_native_diff.sh [cases per CW] [nat2 1|2] */
#include <fenv.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "offsets_host.h"
typedef void *fn_t(void *, uint32_t, void *);
fn_t sub_56ea30, native_56ea30;
extern int sa2v_chao_nat2;
void *real_56ea30(void *s, uint32_t pc, void *m) { return sub_56ea30(s, pc, m); }
void *real_56f180(void *s, uint32_t pc, void *m) { (void)s; (void)pc; (void)m; abort(); }
void *real_780280(void *s, uint32_t pc, void *m) { (void)s; (void)pc; (void)m; abort(); }
void *sub_42aab0(void *s, uint32_t pc, void *m) { (void)s; (void)pc; (void)m; abort(); }
void *sub_4273b0(void *s, uint32_t pc, void *m) { (void)s; (void)pc; (void)m; abort(); }
volatile uint8_t sa2v_preempt_flag; volatile uint32_t sa2v_cur_fn;
void sa2v_preempt(void *s) { (void)s; }
void *__remill_function_return(void *s, uint32_t pc, void *m) { (void)s; (void)pc; return m; }
void *__remill_jump(void *s, uint32_t pc, void *m) { (void)s; fprintf(stderr, "unexpected jump %x\n", pc); exit(2); return m; }
void *__remill_function_call(void *s, uint32_t pc, void *m) { (void)s; fprintf(stderr, "unexpected indirect call %x\n", pc); exit(2); return m; }
void *__remill_error(void *s, uint32_t pc, void *m) { (void)s; fprintf(stderr, "unexpected error %x\n", pc); exit(2); return m; }
static unsigned vmis;
void sa2v_d3d9_diag_log(const char *l) { if (strstr(l, "MISMATCH")) { vmis++; if (vmis <= 3) fprintf(stderr, "%s\n", l); } }
#define MEM (48u << 20)
typedef struct { uint32_t r[8], st[8], mem; } call_rec;
static call_rec logv[2][64]; static unsigned nlog[2]; static int side;
static const unsigned RO[8] = {HOST_EAX, HOST_ECX, HOST_EDX, HOST_EBX, HOST_EBP, HOST_ESI, HOST_EDI, HOST_ESP};
static uint32_t greg(uint8_t *s, unsigned o) { uint32_t v; memcpy(&v, s + o, 4); return v; }
static void sreg(uint8_t *s, unsigned o, uint32_t v) { memcpy(s + o, &v, 4); }
static uint32_t canon(uint32_t u) { return (u & 0x7F800000u) == 0x7F800000u && (u & 0x007FFFFFu) ? 0x7FC00000u : u; }
void *sub_427470(void *state, uint32_t va, void *g_) {
    uint8_t *s = state, *g = g_; uint32_t h = va; call_rec c; memset(&c, 0, sizeof c);
    for (int i = 0; i < 8; i++) { c.r[i] = greg(s, RO[i]); h = h * 31 + c.r[i]; }
    for (int i = 0; i < 8; i++) { uint32_t u; memcpy(&u, g + c.r[7] + 4 * i, 4); c.st[i] = canon(u); h = h * 17 + c.st[i]; }
    for (int i = 0; i < 0x30; i += 4) { uint32_t u; memcpy(&u, g + c.r[0] + i, 4); c.mem = c.mem * 37 + canon(u); }
    { uint16_t sw; memcpy(&sw, s + HOST_FPU_SW, 2); c.mem = c.mem * 41 + ((sw >> 11) & 7); }
    if (nlog[side] < 64) logv[side][nlog[side]++] = c;
    h ^= h >> 13; h *= 0x5bd1e995u; h ^= h >> 15;
    sreg(s, HOST_EAX, h); sreg(s, HOST_ECX, h * 3); sreg(s, HOST_EDX, h * 7); sreg(s, HOST_ESP, greg(s, HOST_ESP) + 4);
    return g;
}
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
    switch (x86) { case 0x000: return fesetround(FE_TONEAREST); case 0x400: return fesetround(FE_DOWNWARD); case 0x800: return fesetround(FE_UPWARD); case 0xC00: return fesetround(FE_TOWARDZERO); default: return -1; }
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

static int fe_from_x86(int x) { return (x & 1 ? FE_INVALID : 0) | (x & 4 ? FE_DIVBYZERO : 0) | (x & 8 ? FE_OVERFLOW : 0) | (x & 16 ? FE_UNDERFLOW : 0) | (x & 32 ? FE_INEXACT : 0); }
static int fe_to_x86(int f) { return (f & FE_INVALID ? 1 : 0) | (f & FE_DIVBYZERO ? 4 : 0) | (f & FE_OVERFLOW ? 8 : 0) | (f & FE_UNDERFLOW ? 16 : 0) | (f & FE_INEXACT ? 32 : 0); }
int sa2_x87_fetestexcept(int x86) { return fe_to_x86(fetestexcept(fe_from_x86(x86))); }
int sa2_x87_feraiseexcept(int x86) { return feraiseexcept(fe_from_x86(x86)); }
void *__remill_read_memory_f80_dbl(void *m, uint32_t a, uint8_t *out) { long double ld = 0; memcpy(&ld, (uint8_t *)m + a, 10); double d = (double)ld; memset(out, 0, 16); memcpy(out, &d, 8); return m; }
uint32_t sa2v_native_chao_calls[4];
static uint32_t rng = 7777; static uint32_t rnd(void) { rng = rng * 1664525u + 1013904223u; return rng >> 8; }
static uint32_t rnd32(void) { return (rnd() << 16) ^ rnd(); }
static uint8_t *g1, *g2; static uint8_t s1[4096], s2[4096];
static void put32(uint32_t a, uint32_t v) { memcpy(g1 + a, &v, 4); memcpy(g2 + a, &v, 4); }
static void putf(uint32_t a, float f) { uint32_t u; memcpy(&u, &f, 4); put32(a, u); }
static float fr(float lo, float hi) { return lo + (hi - lo) * (float)(rnd() & 0xFFFFF) / 1048575.0f; }
static float odd(void) { uint32_t u; switch (rnd() % 5) { case 0: u = 0x7F800001u; break; case 1: u = 0xFFC00000u; break; case 2: u = rnd() & 1 ? 0x7F800000u : 0xFF800000u; break; case 3: u = rnd() % 0x00800000u; break; default: u = (rnd() & 1) << 31; } float f; memcpy(&f, &u, 4); return f; }
static float mo(float v) { return rnd() % 30 == 0 ? odd() : v; }
#define NODE 0x00860000u
#define TABA 0x00870000u
#define TABB 0x00880000u
#define STK  0x00F00000u
static void table(uint32_t base, uint32_t n, int sentinel) {
    uint32_t f = rnd() % 3;
    for (uint32_t i = 0; i < n + 2; i++) {
        put32(base + 16 * i, i < n ? f : 0xFFFFFFFFu); f += 1 + rnd() % 3;
        for (int j = 1; j < 4; j++) putf(base + 16 * i + 4 * j, mo(fr(-20.f, 20.f)));
    }
    (void)sentinel;
}
int main(int argc, char **argv) {
    const unsigned cases = argc > 1 ? (unsigned)atoi(argv[1]) : 2000;
    sa2v_chao_nat2 = argc > 2 ? atoi(argv[2]) : 1;
    g1 = calloc(1, MEM); g2 = calloc(1, MEM);
    const uint16_t cws[2] = {0x007F, 0x027F};
    unsigned bad[2] = {0, 0};
    for (unsigned c = 0; c < 2 * cases; c++) {
        const int ci = c % 2; const uint16_t cw = cws[ci];
        memset(s1, 0, sizeof s1);
        const uint32_t E = STK + 4 * (rnd() % 4);
        for (uint32_t o = 0; o < 0x400; o += 4) put32(E - 0x300 + o, rnd32());
        for (uint32_t o = 0; o < 0x100; o += 4) put32(NODE + o, rnd32());
        for (uint32_t o = 8; o < 0x14; o += 4) putf(NODE + o, mo(fr(-30.f, 30.f)));
        for (uint32_t o = 0x38; o < 0x44; o += 4) putf(NODE + o, mo(fr(-30.f, 30.f)));
        const uint32_t n1 = 1 + rnd() % 12, n2 = 1 + rnd() % 12;
        table(TABA, n1, 1); table(TABB, n2, 1);
        put32(0x1A276A8u, rnd() % 8 ? TABA : 0); put32(0x1A276B4u, rnd() % 8 ? TABB : 0);
        if (rnd() % 8 == 0) { uint32_t z = TABA + 0x1000; put32(z, 0); put32(0x1A276A8u, z); }   /* a table pointer to a pointer: [eax] == 0 path */
        { uint32_t pa = greg(g1, 0x1A276A8u) ? 0 : 0; (void)pa; }
        /* the tables are reached through pointers stored at the globals: [0x1A276A8] = address of a cell holding the table base */
        put32(TABA + 0x2000, TABA); put32(TABB + 0x2000, TABB);
        put32(0x1A276A8u, rnd() % 8 ? TABA + 0x2000 : TABA + 0x3000); put32(TABA + 0x3000, 0);
        put32(0x1A276B4u, rnd() % 8 ? TABB + 0x2000 : TABB + 0x3000); put32(TABB + 0x3000, 0);
        putf(0x1A276ACu, mo(fr(-2.f, (float)(3 * n1 + 4)))); putf(0x1A276B8u, mo(fr(-2.f, (float)(3 * n2 + 4))));
        put32(0x1A276B0u, 1 + n1 + rnd() % 3); put32(0x1A276BCu, 1 + n2 + rnd() % 3);
        putf(0x1A276C0u, mo(fr(-1.f, 2.f)));
        put32(0x1A557FCu, 0x00890000u);
        for (uint32_t o = 0; o < 0x60; o += 4) put32(0x00890000u + o, rnd32());
        sreg(s1, HOST_ESP, E); sreg(s1, HOST_ESI, NODE);
        for (int i = 0; i < 8; i++) if (RO[i] != HOST_ESP && RO[i] != HOST_ESI) sreg(s1, RO[i], rnd32());
        memcpy(s1 + HOST_FPU_CW, &cw, 2); { const uint16_t sw = (uint16_t)((rnd() % 8) << 11); memcpy(s1 + HOST_FPU_SW, &sw, 2); }
        put32(E, 0x401000);
        memcpy(s2, s1, sizeof s1);
        nlog[0] = nlog[1] = 0;
        side = 0; sub_56ea30(s1, 0x56ea30, g1);
        side = 1; native_56ea30(s2, 0x56ea30, g2);
        int diff = 0;
        for (int i = 0; i < 8; i++) if (greg(s1, RO[i]) != greg(s2, RO[i])) diff = 1;
        for (uint32_t o = 0; o < 0x400; o += 4) { uint32_t a = greg(g1, E - 0x300 + o), b = greg(g2, E - 0x300 + o); if (a != b && !((a & 0x7F800000u) == 0x7F800000u && (b & 0x7F800000u) == 0x7F800000u && canon(a) == canon(b))) diff = 1; }
        for (uint32_t o = 0; o < 0x60; o += 4) if (greg(g1, 0x00890000u + o) != greg(g2, 0x00890000u + o)) diff = 1;
        { uint16_t w1, w2; memcpy(&w1, s1 + HOST_FPU_SW, 2); memcpy(&w2, s2 + HOST_FPU_SW, 2); if ((w1 ^ w2) & 0x3800) diff = 1; }
        if (memcmp(s1 + HOST_FPU_CW, s2 + HOST_FPU_CW, 2)) diff = 1;
        if (fegetround() != FE_TONEAREST) { diff = 1; fesetround(FE_TONEAREST); }
        if (sa2v_chao_nat2 == 1 && (nlog[0] != nlog[1] || memcmp(logv[0], logv[1], nlog[0] * sizeof(call_rec)))) diff = 1;
        if (sa2v_chao_nat2 == 2 && nlog[1] != 2 * nlog[0]) diff = 1;
        if (diff && bad[ci]++ < 3) fprintf(stderr, "cw %04x case %u differs (calls %u/%u)\n", cw, c, nlog[0], nlog[1]);
    }
    if (sa2v_chao_nat2 == 2) { printf("verify-mode mismatches logged: %u\n", vmis); if (vmis) bad[0]++; }
    printf("0x56EA30: PC24 %u cases %u differ; PC53 %u cases %u differ (chao_nat2=%d)\n%s\n", cases, bad[0], cases, bad[1], sa2v_chao_nat2, bad[0] || bad[1] ? "FAIL" : "PASS");
    return bad[0] || bad[1];
}
