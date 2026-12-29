/* Differential test: native reverb network (runtime/native/sa2v_native_cri.c, built here as native_843460) against
 * the translated guest code (build/x87sem/lift/boot_{843460,843400,842500}.sa2v.host.o), on random reverb objects,
 * rings and inputs, many calls in a row so the filters' state carries over.
 * Build and run: tools/x87sem/difftest/cri_native_diff.sh  (prints the largest output and state differences) */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "offsets_host.h"

void *sub_843460(void *state, uint32_t pc, void *memory);
void *native_843460(void *state, uint32_t pc, void *memory);
static uint32_t rng;
void *sub_832d40(void *state, uint32_t pc, void *memory);
void *native_832d40(void *state, uint32_t pc, void *memory);

/* the channel-buffer clear (0x832D40): random channel counts, lengths and buffer contents; whole memory compared */
static int test_clear(uint8_t *g1, uint8_t *g2, uint16_t cw) {
    unsigned bad = 0;
    for (int t = 0; t < 300; t++) {
        const uint32_t o = 0x00D00000u, nch = rng % 20, n = (rng >> 8) % 700;
        rng = rng * 1664525u + 1013904223u;
        memset(g1 + o, 0xAB, 0x100);
        memcpy(g1 + o + 0x40, &nch, 4); memcpy(g1 + o + 0x48, &n, 4);
        for (uint32_t i = 0; i < 16; i++) { uint32_t b = 0x00D10000u + i * 0x1000u; memcpy(g1 + o + 4 * i, &b, 4); memset(g1 + b, (int)(i + 1), 0x1000); }
        float k = 1e-20f * (float)(t + 1); memcpy(g1 + 0x008971F4u, &k, 4);
        memcpy(g2 + o, g1 + o, 0x100); memcpy(g2 + 0x00D10000u, g1 + 0x00D10000u, 0x10000); memcpy(g2 + 0x008971F4u, &k, 4);
        uint8_t s1[4096], s2[4096]; memset(s1, 0, sizeof s1); memcpy(s1 + HOST_FPU_CW, &cw, 2);
        uint32_t esp = 0x00F00000u, ecx = o; memcpy(s1 + HOST_ESP, &esp, 4); memcpy(s1 + HOST_ECX, &ecx, 4);
        memcpy(s2, s1, sizeof s1);
        sub_832d40(s1, 0x832d40, g1); native_832d40(s2, 0x832d40, g2);
        if (memcmp(g1 + o, g2 + o, 0x100) || memcmp(g1 + 0x00D10000u, g2 + 0x00D10000u, 0x10000)) bad++;
        const unsigned regs[4] = {HOST_ESP, HOST_EAX, HOST_ECX, HOST_EDX};
        for (int i = 0; i < 4; i++) if (memcmp(s1 + regs[i], s2 + regs[i], 4)) bad++;
    }
    printf("channel clear 0x832D40, CW %#x: %u mismatches in 300 random cases\n", cw, bad);
    return bad != 0;
}
volatile uint8_t sa2v_preempt_flag;
volatile uint32_t sa2v_cur_fn;
void sa2v_preempt(void *s) { (void)s; }
void *__remill_function_return(void *s, uint32_t pc, void *m) { (void)s; (void)pc; return m; }
double __sa2v_round24_wide(double v) { return (double)(float)v; }   /* not reached at 53-bit precision */

#define MEM (32u << 20)
#define OBJ 0x00A00000u
#define RINGS 0x00B00000u
#define OUTS 0x00C00000u
#define STK 0x00F00000u
static uint32_t rng;
static uint32_t rnd(void) { rng = rng * 1664525u + 1013904223u; return rng >> 8; }
static float frnd(float lo, float hi) { return lo + (hi - lo) * (float)(rnd() & 0xFFFF) / 65535.0f; }
static void put32(uint8_t *g, uint32_t a, uint32_t v) { memcpy(g + a, &v, 4); }
static void putf(uint8_t *g, uint32_t a, float v) { memcpy(g + a, &v, 4); }
static void putd(uint8_t *g, uint32_t a, double v) { memcpy(g + a, &v, 8); }
static float getf(const uint8_t *g, uint32_t a) { float v; memcpy(&v, g + a, 4); return v; }

static uint32_t next_ring = RINGS;
static void ring(uint8_t *g, uint32_t o, uint32_t fw, uint32_t fm, uint32_t fr, uint32_t fd) {
    const uint32_t mask = 0x3FF;
    put32(g, o + fm, mask); put32(g, o + fr, next_ring); put32(g, o + fd, 1 + rnd() % 900); put32(g, o + fw, rnd() & mask);
    for (uint32_t i = 0; i <= mask; i++) putf(g, next_ring + 4 * i, frnd(-0.5f, 0.5f));
    next_ring += 4 * (mask + 1);
}

int main(int argc, char **argv) {
    const unsigned calls = argc > 1 ? (unsigned)atoi(argv[1]) : 20000;
    rng = 12345;
    const uint16_t cw = argc > 2 ? (uint16_t)strtoul(argv[2], NULL, 16) : 0x27F;
    uint8_t *g1 = calloc(1, MEM), *g2 = calloc(1, MEM);
    /* image constants */
    const uint32_t kd[8] = {0x905240, 0x905D88, 0x899278, 0x899270, 0x905738, 0x899268, 0x905748, 0x899260};
    for (int i = 0; i < 8; i++) putd(g1, kd[i], frnd(-0.6f, 0.6f));
    putf(g1, 0x93290C, 0.5f);
    /* the reverb object */
    putf(g1, OBJ + 0x744, frnd(0.2f, 1.0f));
    ring(g1, OBJ, 0x734, 0x738, 0x728, 0x730);
    const uint32_t st[5][6] = {{0x680, 0x684, 0x674, 0x67C, 0x68C, 0x690}, {0x6A4, 0x6A8, 0x698, 0x6A0, 0x6B0, 0x6B4},
                               {0x6C8, 0x6CC, 0x6BC, 0x6C4, 0x6D4, 0x6D8}, {0x6EC, 0x6F0, 0x6E0, 0x6E8, 0x6F8, 0x6FC},
                               {0x710, 0x714, 0x704, 0x70C, 0x71C, 0x720}};
    for (int k = 0; k < 5; k++) {
        ring(g1, OBJ, st[k][0], st[k][1], st[k][2], st[k][3]);
        putf(g1, OBJ + st[k][4], frnd(-0.7f, 0.7f)); putf(g1, OBJ + st[k][5], frnd(0.5f, 1.0f));
    }
    for (int k = 0; k < 9; k++) {
        const uint32_t c = OBJ + 0x1C + 0xB4 * k;
        ring(g1, c, 0x10, 0x14, 0x04, 0x0C);
        putf(g1, c + 0x1C, frnd(0.3f, 0.8f));
        const uint32_t b = c + 0x20;
        putf(g1, b + 0x08, frnd(0.5f, 1.0f)); putf(g1, b + 0x14, frnd(-0.3f, 0.3f)); putf(g1, b + 0x18, frnd(-0.2f, 0.2f));
        putf(g1, b + 0x54, frnd(0.2f, 0.6f)); putf(g1, b + 0x58, frnd(0.1f, 0.3f)); putf(g1, b + 0x5C, frnd(0.0f, 0.2f));
        for (uint32_t f = 0x34; f <= 0x38; f += 4) putf(g1, b + f, frnd(-0.1f, 0.1f));
        for (uint32_t f = 0x78; f <= 0x7C; f += 4) putf(g1, b + f, frnd(-0.1f, 0.1f));
    }
    memcpy(g2, g1, MEM);
    uint8_t s1[4096], s2[4096];
    memset(s1, 0, sizeof s1);
    memcpy(s1 + HOST_FPU_CW, &cw, 2);
    double worst_out = 0, worst_rel = 0; unsigned reg_bad = 0;
    for (unsigned n = 0; n < calls; n++) {
        const float in = frnd(-1.0f, 1.0f);
        const uint32_t E = STK, outs[4] = {OUTS, OUTS + 16, OUTS + 32, OUTS + 48};
        for (int m = 0; m < 2; m++) {
            uint8_t *g = m ? g2 : g1;
            put32(g, E, 0x00401000); put32(g, E + 4, OBJ); putf(g, E + 8, in);
            for (int i = 0; i < 4; i++) put32(g, E + 12 + 4 * i, outs[i]);
        }
        put32(s1, HOST_ESP, E);
        memcpy(s2, s1, sizeof s1);
        sub_843460(s1, 0x843460, g1);
        native_843460(s2, 0x843460, g2);
        for (int i = 0; i < 4; i++) {
            const double a = getf(g1, outs[i]), b = getf(g2, outs[i]), d = fabs(a - b);
            if (d > worst_out) worst_out = d;
            if (fabs(a) > 1e-3 && d / fabs(a) > worst_rel) worst_rel = d / fabs(a);
        }
        const unsigned regs[4] = {HOST_ESP, HOST_EAX, HOST_ECX, HOST_EDX};
        for (int i = 0; i < 4; i++) if (memcmp(s1 + regs[i], s2 + regs[i], 4)) reg_bad++;
        memcpy(s1, s2, 0);   /* states stay independent */
    }
    /* the whole reverb object and every ring after all calls */
    double worst_state = 0; unsigned idx_bad = 0;
    for (uint32_t a = OBJ; a < OBJ + 0x748; a += 4) {
        uint32_t u1, u2; memcpy(&u1, g1 + a, 4); memcpy(&u2, g2 + a, 4);
        if (u1 == u2) continue;
        const float f1 = getf(g1, a), f2 = getf(g2, a);
        if (fabsf(f1) < 1e6f && fabsf(f2) < 1e6f && isfinite(f1) && isfinite(f2)) { if (fabs(f1 - f2) > worst_state) worst_state = fabs(f1 - f2); }
        else idx_bad++;
    }
    for (uint32_t a = RINGS; a < next_ring; a += 4) { const double d = fabs(getf(g1, a) - getf(g2, a)); if (d > worst_state) worst_state = d; }
    printf("%u calls, CW %#x: largest output difference %.3g (relative %.3g), largest state difference %.3g, "
           "integer fields differing %u, register mismatches %u, sample output %f vs %f\n",
           calls, cw, worst_out, worst_rel, worst_state, idx_bad, reg_bad, getf(g1, OUTS), getf(g2, OUTS));
    const int clear_bad = test_clear(g1, g2, cw);
    return (worst_rel < 1e-4 && idx_bad == 0 && reg_bad == 0 && !clear_bad) ? 0 : 1;
}
