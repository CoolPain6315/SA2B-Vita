/* Differential test: native_780280 (runtime/native/sa2v_native_chao.c, chao_nat3 bit 1) vs the translated guest function (boot_780280.sa2v.host.o,
 * whose callee 0x426CC0 is the hand native of sa2v_native_ninja.c) on random vertex arrays / matrices at CW 0x7F and 0x27F, n = 0..40, source and
 * destination sometimes overlapping, odd floats mixed in. Compared: the destination, the stack words below ESP, eight registers, x87 TOP/CW.
 * Mode 2 (verify through the file's own wrapper): MISMATCH lines through NATLOG (stderr). Usage: chao3_native_diff.sh [cases per CW] [1|2] */
#include <fenv.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "offsets_host.h"
typedef void *fn_t(void *, uint32_t, void *);
fn_t sub_780280, native_780280;
extern int sa2v_chao_nat3;
void *real_780280(void *s, uint32_t pc, void *m) { return sub_780280(s, pc, m); }
void *real_56f180(void *s, uint32_t pc, void *m) { (void)s; (void)pc; (void)m; abort(); }
void *real_56ea30(void *s, uint32_t pc, void *m) { (void)s; (void)pc; (void)m; abort(); }
void *sub_42aab0(void *s, uint32_t pc, void *m) { (void)s; (void)pc; (void)m; abort(); }
void *sub_4273b0(void *s, uint32_t pc, void *m) { (void)s; (void)pc; (void)m; abort(); }
void *sub_427470(void *s, uint32_t pc, void *m) { (void)s; (void)pc; (void)m; abort(); }
volatile uint8_t sa2v_preempt_flag; volatile uint32_t sa2v_cur_fn;
void sa2v_preempt(void *s) { (void)s; }
void *__remill_function_return(void *s, uint32_t pc, void *m) { (void)s; (void)pc; return m; }
void *__remill_jump(void *s, uint32_t pc, void *m) { (void)s; fprintf(stderr, "unexpected jump %x\n", pc); exit(2); return m; }
void *__remill_function_call(void *s, uint32_t pc, void *m) { (void)s; fprintf(stderr, "unexpected indirect call %x\n", pc); exit(2); return m; }
void *__remill_error(void *s, uint32_t pc, void *m) { (void)s; fprintf(stderr, "unexpected error %x\n", pc); exit(2); return m; }
double __sa2v_round24_wide(double v) { return v; }
int sa2_x87_fesetround(int x86) { switch (x86) { case 0x000: return fesetround(FE_TONEAREST); case 0x400: return fesetround(FE_DOWNWARD); case 0x800: return fesetround(FE_UPWARD); case 0xC00: return fesetround(FE_TOWARDZERO); default: return -1; } }
static const unsigned RO[8] = {HOST_EAX, HOST_ECX, HOST_EDX, HOST_EBX, HOST_EBP, HOST_ESI, HOST_EDI, HOST_ESP};
static uint32_t greg(uint8_t *s, unsigned o) { uint32_t v; memcpy(&v, s + o, 4); return v; }
static void sreg(uint8_t *s, unsigned o, uint32_t v) { memcpy(s + o, &v, 4); }
#define MEM (48u << 20)
static uint32_t rng = 31337; static uint32_t rnd(void) { rng = rng * 1664525u + 1013904223u; return rng >> 8; }
static uint32_t rnd32(void) { return (rnd() << 16) ^ rnd(); }
static uint8_t *g1, *g2; static uint8_t s1[4096], s2[4096];
static void put32(uint32_t a, uint32_t v) { memcpy(g1 + a, &v, 4); memcpy(g2 + a, &v, 4); }
static void putf(uint32_t a, float f) { uint32_t u; memcpy(&u, &f, 4); put32(a, u); }
static float fr(float lo, float hi) { return lo + (hi - lo) * (float)(rnd() & 0xFFFFF) / 1048575.0f; }
static float odd(void) { uint32_t u; switch (rnd() % 5) { case 0: u = 0x7F800001u; break; case 1: u = 0xFFC00000u; break; case 2: u = rnd() & 1 ? 0x7F800000u : 0xFF800000u; break; case 3: u = rnd() % 0x00800000u; break; default: u = (rnd() & 1) << 31; } float f; memcpy(&f, &u, 4); return f; }
static float mo(float v) { return rnd() % 40 == 0 ? odd() : v; }
static unsigned vmis;
int main(int argc, char **argv) {
    const unsigned cases = argc > 1 ? (unsigned)atoi(argv[1]) : 3000;
    sa2v_chao_nat3 = argc > 2 && atoi(argv[2]) == 2 ? 5 : 1;
    g1 = calloc(1, MEM); g2 = calloc(1, MEM);
    const uint16_t cws[2] = {0x007F, 0x027F};
    unsigned bad[2] = {0, 0};
    for (unsigned c = 0; c < 2 * cases; c++) {
        const int ci = c % 2; const uint16_t cw = cws[ci];
        memset(s1, 0, sizeof s1);
        const uint32_t E = 0x00F00000u + 4 * (rnd() % 4);
        for (uint32_t o = 0; o < 0x80; o += 4) put32(E - 0x60 + o, rnd32());
        const uint32_t M = 0x00890000u;
        for (int i = 0; i < 12; i++) putf(M + 4 * i, mo(fr(-3.f, 3.f)));
        put32(0x1A557FCu, M);
        const uint32_t n = rnd() % 8 == 0 ? 0 : 1 + rnd() % 40;
        const uint32_t src = 0x00860000u + 4 * (rnd() % 8), dst = rnd() % 6 == 0 ? src + 4 * (rnd() % 30) : 0x00870000u + 4 * (rnd() % 8);
        for (uint32_t i = 0; i < 3 * (n + 40); i++) { putf(src + 4 * i, mo(fr(-100.f, 100.f))); }
        for (uint32_t i = 0; i < 3 * (n + 40); i++) if (dst != src && dst + 4 * i < src || dst >= src + 0x400) putf(dst + 4 * i, mo(fr(-100.f, 100.f)));
        sreg(s1, HOST_ESP, E); sreg(s1, HOST_EAX, n); sreg(s1, HOST_ECX, src); sreg(s1, HOST_EDX, dst);
        for (int i = 0; i < 8; i++) if (RO[i] != HOST_ESP && RO[i] != HOST_EAX && RO[i] != HOST_ECX && RO[i] != HOST_EDX) sreg(s1, RO[i], rnd32());
        memcpy(s1 + HOST_FPU_CW, &cw, 2); { const uint16_t sw = (uint16_t)((rnd() % 8) << 11); memcpy(s1 + HOST_FPU_SW, &sw, 2); }
        put32(E, 0x401000);
        memcpy(s2, s1, sizeof s1);
        sub_780280(s1, 0x780280, g1);
        native_780280(s2, 0x780280, g2);
        int diff = 0;
        for (int i = 0; i < 8; i++) if (greg(s1, RO[i]) != greg(s2, RO[i])) diff = 1;
        for (uint32_t o = 0; o < 0x80; o += 4) { uint32_t a = greg(g1, E - 0x60 + o), b = greg(g2, E - 0x60 + o); if (a != b) diff = 1; }
        for (uint32_t o = 0; o < 0x400; o += 4) { uint32_t a = greg(g1, dst + o), b = greg(g2, dst + o); if (a != b && !(((a & 0x7F800000u) == 0x7F800000u && (a & 0x7FFFFFu)) && ((b & 0x7F800000u) == 0x7F800000u && (b & 0x7FFFFFu)))) diff = 1; }
        { uint16_t w1, w2; memcpy(&w1, s1 + HOST_FPU_SW, 2); memcpy(&w2, s2 + HOST_FPU_SW, 2); if ((w1 ^ w2) & 0x3800) diff = 1; }
        if (memcmp(s1 + HOST_FPU_CW, s2 + HOST_FPU_CW, 2)) diff = 1;
        if (fegetround() != FE_TONEAREST) { diff = 1; fesetround(FE_TONEAREST); }
        if (diff && bad[ci]++ < 3) fprintf(stderr, "cw %04x case %u differs (n=%u src %x dst %x)\n", cw, c, n, src, dst);
        /* the next case must start from equal memory */
        memcpy(g2 + 0x00860000u, g1 + 0x00860000u, 0x20000); memcpy(g2 + E - 0x60, g1 + E - 0x60, 0x80);
        (void)vmis;
    }
    printf("0x780280: PC24 %u cases %u differ; PC53 %u cases %u differ (chao_nat3=%d)\n%s\n", cases, bad[0], cases, bad[1], sa2v_chao_nat3, bad[0] || bad[1] ? "FAIL" : "PASS");
    return bad[0] || bad[1];
}
