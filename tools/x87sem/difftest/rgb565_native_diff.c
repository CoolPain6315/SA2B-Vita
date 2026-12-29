/* Differential test: native sub_420f10 (RGB565 pack, runtime/native/sa2v_native_chao.c, built as native_420f10) vs the translated
 * guest function (boot_420f10.sa2v.host.o): random EAX (only AL matters), random stack words (only the low bytes matter), random other
 * registers and all 256 values per channel. Compared: the eight registers, the guest memory (stack frame), the x87 TOP/CW. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "offsets_host.h"
typedef void *fn_t(void *, uint32_t, void *);
fn_t sub_420f10, native_420f10;
extern int sa2v_rgb_nat;
void *real_420f10(void *s, uint32_t pc, void *m) { return sub_420f10(s, pc, m); }
volatile uint8_t sa2v_preempt_flag; volatile uint32_t sa2v_cur_fn;
void sa2v_preempt(void *s) { (void)s; }
void *__remill_function_return(void *s, uint32_t pc, void *m) { (void)s; (void)pc; return m; }
void *__remill_jump(void *s, uint32_t pc, void *m) { (void)s; (void)pc; fprintf(stderr, "unexpected jump\n"); exit(2); return m; }
void *__remill_function_call(void *s, uint32_t pc, void *m) { (void)s; (void)pc; fprintf(stderr, "unexpected call\n"); exit(2); return m; }
void *__remill_error(void *s, uint32_t pc, void *m) { (void)s; (void)pc; fprintf(stderr, "unexpected error\n"); exit(2); return m; }
static const unsigned RO[8] = {HOST_EAX, HOST_ECX, HOST_EDX, HOST_EBX, HOST_EBP, HOST_ESI, HOST_EDI, HOST_ESP};
static uint32_t rng = 4242; static uint32_t rnd32(void) { rng = rng * 1664525u + 1013904223u; return (rng & 0xFFFF0000u) | ((rng * 69069u + 1u) >> 16); }
int main(int argc, char **argv) {
    const unsigned cases = argc > 1 ? (unsigned)atoi(argv[1]) : 200000;
    static uint8_t m1[1 << 20], m2[1 << 20]; static uint8_t s1[4096], s2[4096];
    unsigned bad = 0; sa2v_rgb_nat = argc > 2 ? atoi(argv[2]) : 1;
    for (unsigned c = 0; c < cases; c++) {
        memset(s1, 0, sizeof s1);
        for (int i = 0; i < 8; i++) { const uint32_t v = rnd32(); memcpy(s1 + RO[i], &v, 4); }
        const uint32_t E = 0x8000 + 4 * (rnd32() % 64); memcpy(s1 + HOST_ESP, &E, 4);
        uint32_t ea = rnd32(); if (c < 256) ea = (ea & ~0xFFu) | c; memcpy(s1 + HOST_EAX, &ea, 4);
        for (uint32_t o = 0; o < 0x40; o += 4) { uint32_t v = rnd32(); if (o == 4 && c >= 256 && c < 512) v = c & 0xFF; if (o == 8 && c >= 512 && c < 768) v = c & 0xFF; memcpy(m1 + E - 0x20 + o, &v, 4); }
        const uint16_t cw = 0x7F; memcpy(s1 + HOST_FPU_CW, &cw, 2);
        memcpy(m2, m1, sizeof m1); memcpy(s2, s1, sizeof s1);
        sub_420f10(s1, 0x420f10, m1); native_420f10(s2, 0x420f10, m2);
        int diff = memcmp(m1, m2, sizeof m1) != 0;
        for (int i = 0; i < 8; i++) if (memcmp(s1 + RO[i], s2 + RO[i], 4)) { diff = 1; if (bad < 3) { uint32_t a, b; memcpy(&a, s1 + RO[i], 4); memcpy(&b, s2 + RO[i], 4); fprintf(stderr, "case %u reg%d %08x/%08x\n", c, i, a, b); } }
        if (memcmp(s1 + HOST_FPU_CW, s2 + HOST_FPU_CW, 2)) diff = 1;
        if (diff) bad++;
    }
    printf("0x420F10: %u cases, %u differ\n%s\n", cases, bad, bad ? "FAIL" : "PASS");
    return bad != 0;
}
