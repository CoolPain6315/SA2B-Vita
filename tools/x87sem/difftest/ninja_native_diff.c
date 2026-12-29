/* Differential test: native Ninja vertex code (runtime/native/sa2v_native_ninja.c, built as native_*) against the
 * translated guest functions (build/x87sem/lift/boot_{426cc0,42e440}.sa2v.host.o) on random matrices and vertices,
 * at the control words the game uses. Run: tools/x87sem/difftest/ninja_native_diff.sh */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "offsets_host.h"

void *sub_426cc0(void *, uint32_t, void *); void *native_426cc0(void *, uint32_t, void *);
void *sub_42e440(void *, uint32_t, void *); void *native_42e440(void *, uint32_t, void *);
volatile uint8_t sa2v_preempt_flag;
void sa2v_preempt(void *s) { (void)s; }
void *__remill_function_return(void *s, uint32_t pc, void *m) { (void)s; (void)pc; return m; }
double __sa2v_round24_wide(double v) { return (double)(float)v; }   /* values here stay in float's normal range */

#define MEM (32u << 20)
static uint32_t rng = 777;
static uint32_t rnd(void) { rng = rng * 1664525u + 1013904223u; return rng >> 8; }
static float fr(float lo, float hi) { return lo + (hi - lo) * (float)(rnd() & 0xFFFFF) / 1048575.0f; }
static void putf(uint8_t *g, uint32_t a, float v) { memcpy(g + a, &v, 4); }
static void put32(uint8_t *g, uint32_t a, uint32_t v) { memcpy(g + a, &v, 4); }

int main(int argc, char **argv) {
    const unsigned cases = argc > 1 ? (unsigned)atoi(argv[1]) : 2000;
    uint8_t *g1 = calloc(1, MEM), *g2 = calloc(1, MEM);
    const uint16_t cws[3] = {0x007F, 0x027F, 0x037F};
    unsigned bad[2] = {0, 0}, runs[2] = {0, 0}, bad64 = 0, wrote = 0;
    for (unsigned c = 0; c < cases; c++) {
        const uint16_t cw = cws[c % 3];
        const uint32_t MAT = 0x00800000u, SRC = 0x00900000u, DST = 0x00A00000u, ST = 0x00B00000u, E = 0x00F00000u;
        const uint32_t n = rnd() % 40;
        for (int i = 0; i < 12; i++) putf(g1, MAT + 4 * i, fr(-2.0f, 2.0f) * (i % 4 == 3 ? 50.0f : 1.0f));
        for (uint32_t i = 0; i < 6 * 40; i++) putf(g1, SRC + 4 * i, fr(-100.0f, 100.0f));
        for (uint32_t i = 0; i < 8 * 40; i++) put32(g1, DST + 4 * i, rnd());
        put32(g1, 0x01A557FCu, MAT);
        put32(g1, ST, DST); put32(g1, ST + 4, SRC); put32(g1, ST + 8, n);
        const int fn = c & 1;                     /* 0: njCalcPoint, 1: the vertex loop */
        put32(g1, E, 0x401000); put32(g1, E + 4, fn ? (rnd() & 1) : (rnd() & 1 ? 0 : 0x01));
        memcpy(g2, g1, MEM);
        static uint8_t before[32 * 40]; memcpy(before, g1 + DST, sizeof before);
        uint8_t s1[4096], s2[4096]; memset(s1, 0, sizeof s1);
        memcpy(s1 + HOST_FPU_CW, &cw, 2);
        put32(s1, HOST_ESP, E);
        if (fn) put32(s1, HOST_EAX, ST); else { put32(s1, HOST_EAX, MAT); put32(s1, HOST_ECX, SRC); put32(s1, HOST_EDX, DST); }
        memcpy(s2, s1, sizeof s1);
        if (fn) { sub_42e440(s1, 0x42e440, g1); native_42e440(s2, 0x42e440, g2); }
        else { sub_426cc0(s1, 0x426cc0, g1); native_426cc0(s2, 0x426cc0, g2); }
        int diff = memcmp(g1 + DST, g2 + DST, 32 * 40) != 0;
        const unsigned regs[4] = {HOST_ESP, HOST_EAX, HOST_ECX, HOST_EDX};
        for (int i = 0; i < 4; i++) if (memcmp(s1 + regs[i], s2 + regs[i], 4)) diff = 1;
        runs[fn]++;
        if (memcmp(before, g1 + DST, sizeof before)) wrote++;
        if (diff) { if (cw == 0x037F) bad64++; else bad[fn]++; }
    }
    printf("njCalcPoint 0x426CC0: %u cases, %u differ; vertex loop 0x42E440: %u cases, %u differ "
           "(PC24 and PC53 must be 0); PC64 cases differing: %u (double used for extended: allowed); "
           "cases where the translated code wrote output: %u\n", runs[0], bad[0], runs[1], bad[1], bad64, wrote);
    return bad[0] || bad[1];
}
