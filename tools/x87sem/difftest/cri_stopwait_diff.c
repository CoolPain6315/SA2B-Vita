/* Differential test: runtime/native/sa2v_cri_stopwait.c (built as native_7cdbb0) against the translated guest function
 * 0x7CDBB0 (build/x87sem/lift/boot_7cdbb0.sa2v.host.o) on random handles and random callee behaviour.
 * The five callees (0x7CC9D0 lock, 0x7CC9F0 unlock, 0x7F4700, 0x7D0CB0 ADX server pass, 0x7C3010 second server pass) are
 * logging fakes: each records all eight registers, the return address it was called with, the handle's five state bytes
 * and a hash of the stack window, then (scripted per case) changes the handle (the server ends the stop after k passes,
 * clears the read count, writes other bytes) and clobbers EAX/ECX/EDX (sometimes BL, which the loop re-reads) and
 * sometimes raises the preemption flag.
 * Both sides run the same script from the same seed; the logs, the final registers, the handle and the stack window
 * must be identical. Native modes run: 0 (spin), 100 (host sleep per pass, stubbed), -1 (scheduler Sleep, stubbed),
 * and spin=2. Run: tools/x87sem/difftest/cri_stopwait_diff.sh [CASES]. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "offsets_host.h"

void *sub_7cdbb0(void *, uint32_t, void *);      /* translated */
void *native_7cdbb0(void *, uint32_t, void *);   /* runtime/native/sa2v_cri_stopwait.c */
extern int sa2v_cri_stopwait_mode; extern unsigned sa2v_cri_stopwait_spin;

volatile uint8_t sa2v_preempt_flag;
volatile uint32_t sa2v_cur_fn;
static uint32_t n_preempt, n_sleep_us, n_glue_sleep;
void sa2v_preempt(void *s) { (void)s; n_preempt++; sa2v_preempt_flag = 0; }
void *__remill_function_return(void *s, uint32_t pc, void *m) { (void)s; (void)pc; return m; }
void sa2v_plat_sleep_us(uint64_t us) { n_sleep_us += (uint32_t)us; }
uint64_t sa2v_plat_mono_us(void) { static uint64_t t; return t += 3; }
void sa2v_glue_sleep_ms(void *s, unsigned ms, uint32_t caller) { (void)s; (void)ms; (void)caller; n_glue_sleep++; }
static void *g_main_state;
void *sa2v_glue_thread_state(unsigned t) { return t == 0 ? g_main_state : NULL; }

#define MEM 0x01000000u
static uint8_t *G;
static uint8_t S[4096] __attribute__((aligned(16)));
static const unsigned REGS[8] = {HOST_EAX, HOST_ECX, HOST_EDX, HOST_EBX, HOST_ESI, HOST_EDI, HOST_EBP, HOST_ESP};
static uint32_t rd(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static void wr(uint8_t *p, uint32_t v) { memcpy(p, &v, 4); }

/* per-case script (same for both sides) */
static uint32_t srng;
static uint32_t srnd(void) { srng = srng * 1664525u + 1013904223u; return srng >> 8; }
static uint32_t h_addr, esp_top;
static int end_after, clear28_after, passes_seen, max_calls;
static uint32_t rec[2][4096][14]; static unsigned nrec[2], side;
static uint32_t win_hash(void) {
    uint32_t h = 2166136261u; const uint32_t esp = rd(S + HOST_ESP);
    for (uint32_t a = esp - 0x40u; a < esp_top + 0x20u; a++) h = (h ^ G[a]) * 16777619u;
    return h;
}
static void logcall(uint32_t id) {
    if (nrec[side] >= 4096 || (int)nrec[side] > max_calls) { fprintf(stderr, "runaway loop\n"); exit(4); }
    uint32_t *r = rec[side][nrec[side]++];
    r[0] = id;
    for (int i = 0; i < 8; i++) r[1 + i] = rd(S + REGS[i]);
    r[9] = rd(G + rd(S + HOST_ESP));                                  /* the return address */
    const uint32_t h = rd(S + HOST_ESI) < MEM - 0x100u ? rd(S + HOST_ESI) : h_addr;
    r[10] = G[h + 1] | G[h + 2] << 8 | G[h + 0x4B] << 16 | (uint32_t)G[h + 0x4C] << 24;
    r[11] = rd(G + h + 0x28); r[12] = win_hash(); r[13] = sa2v_preempt_flag;
}
static void *ret_(void *m) { wr(S + HOST_ESP, rd(S + HOST_ESP) + 4u); return m; }   /* the callee's ret */
static void clobber(void) {
    if (srnd() & 1) wr(S + HOST_EAX, srnd() ^ srnd() << 8);
    if (srnd() & 1) wr(S + HOST_ECX, srnd() ^ srnd() << 8);
    if (srnd() & 1) wr(S + HOST_EDX, srnd() ^ srnd() << 8);
    if (srnd() % 61 == 0) wr(S + HOST_EBX, (rd(S + HOST_EBX) & ~0xFFu) | (srnd() & 3u));   /* BL (callee-saved, re-read) */
    if (srnd() % 97 == 0) sa2v_preempt_flag = 1;
}
void *sub_7cc9d0(void *s, uint32_t pc, void *m) { (void)s; (void)pc; logcall(1); clobber(); return ret_(m); }
void *sub_7cc9f0(void *s, uint32_t pc, void *m) { (void)s; (void)pc; logcall(2); clobber(); return ret_(m); }
void *sub_7f4700(void *s, uint32_t pc, void *m) { (void)s; (void)pc; logcall(3); return ret_(m); }
static void server(uint32_t id) {
    logcall(id);
    const uint32_t h = h_addr;
    if (id == 4) {
        passes_seen++;
        if (passes_seen == clear28_after) wr(G + h + 0x28, 0);
        if (passes_seen == end_after) G[h + 1] = 1;
        if (srnd() % 7 == 0) G[h + 1] = (uint8_t)(srnd() & 3u);       /* state flips the loop must follow */
        if (passes_seen > end_after + 3) { G[h + 1] = 1; wr(G + h + 0x28, 0); }   /* always ends */
    } else {
        if (srnd() % 5 == 0) G[h + 0x4B] = (uint8_t)srnd();
        if (srnd() % 9 == 0) wr(G + h + 0x28, srnd() % 3u);
        if (passes_seen > end_after + 3) { G[h + 1] = 1; wr(G + h + 0x28, 0); }
    }
    clobber();
}
void *sub_7d0cb0(void *s, uint32_t pc, void *m) { (void)s; (void)pc; server(4); return ret_(m); }
void *sub_7c3010(void *s, uint32_t pc, void *m) { (void)s; (void)pc; server(5); return ret_(m); }
/* callees of the other two native wait loops in the same file (0x7C4230 / 0x7CDD00, tested by cri_waits_diff): never called here */
static void *unused_(void *m) { fprintf(stderr, "unexpected callee\n"); exit(5); return m; }
void *sub_7cd130(void *s, uint32_t pc, void *m) { (void)s; (void)pc; return unused_(m); }
void *sub_7cd160(void *s, uint32_t pc, void *m) { (void)s; (void)pc; return unused_(m); }
void *sub_7c6dd0(void *s, uint32_t pc, void *m) { (void)s; (void)pc; return unused_(m); }
void *sub_7cdc60(void *s, uint32_t pc, void *m) { (void)s; (void)pc; return unused_(m); }
void *sub_7cd6f0(void *s, uint32_t pc, void *m) { (void)s; (void)pc; return unused_(m); }

static uint8_t init_mem[0x200], fin_h[2][0x80], fin_stack[2][0x100]; static uint32_t fin_regs[2][8];
static void run_side(int which, void *(*fn)(void *, uint32_t, void *), uint32_t seed, const uint32_t *regs0) {
    side = (unsigned)which; nrec[side] = 0; srng = seed ^ 0x5bd1e995u; passes_seen = 0;
    memcpy(G + h_addr - 0x40u, init_mem, 0x100); memset(G + esp_top - 0x100u, 0xCD, 0x100);
    memcpy(G + esp_top - 0x100u + 0x80u, init_mem + 0x100, 0x84);
    memset(S, 0, sizeof S);
    for (int i = 0; i < 8; i++) wr(S + REGS[i], regs0[i]);
    sa2v_preempt_flag = (uint8_t)(seed % 11 == 0);
    fn(S, 0x7cdbb0u, G);
    memcpy(fin_h[side], G + h_addr - 0x10u, 0x80);
    memcpy(fin_stack[side], G + esp_top - 0x100u + 0x60u, 0xA0);
    for (int i = 0; i < 8; i++) fin_regs[side][i] = rd(S + REGS[i]);
}

int main(int argc, char **argv) {
    const unsigned cases = argc > 1 ? (unsigned)atoi(argv[1]) : 20000;
    G = calloc(1, MEM); g_main_state = S;
    static const struct { int mode; unsigned spin; } modes[] = {{0, 0}, {100, 0}, {-1, 0}, {100, 2}};
    unsigned fails = 0; uint64_t total_passes = 0; uint32_t rngc = 12345;
    unsigned hist[5] = {0};
    for (unsigned m = 0; m < sizeof modes / sizeof modes[0]; m++) {
        sa2v_cri_stopwait_mode = modes[m].mode; sa2v_cri_stopwait_spin = modes[m].spin;
        n_sleep_us = n_glue_sleep = 0;
        for (unsigned c = 0; c < cases; c++) {
            rngc = rngc * 1103515245u + 12345u; const uint32_t seed = rngc;
            uint32_t r = seed;
#define NX() (r = r * 1664525u + 1013904223u, r >> 8)
            h_addr = 0x00200000u + (NX() % 0x00800000u & ~3u); esp_top = 0x00F00000u - (NX() % 0x1000u & ~3u);
            for (unsigned i = 0; i < sizeof init_mem; i++) init_mem[i] = (uint8_t)NX();
            /* the handle's state bytes: the interesting values often */
            init_mem[0x40 + 1] = (uint8_t)(NX() % 4u); init_mem[0x40 + 2] = (uint8_t)(NX() % 3u);
            init_mem[0x40 + 0x4B] = (uint8_t)(NX() % 3u); init_mem[0x40 + 0x4C] = (uint8_t)(NX() % 3u);
            { uint32_t v = NX() % 4u ? 0u : NX(); memcpy(init_mem + 0x40 + 0x28, &v, 4); }
            end_after = (int)(NX() % 4u == 0 ? 0 : NX() % 40u); clear28_after = (int)(NX() % 45u); max_calls = 4000;
            uint32_t regs0[8];
            for (int i = 0; i < 8; i++) { const uint32_t lo = NX(); regs0[i] = lo ^ NX() << 8; }
            regs0[4] = h_addr; regs0[7] = esp_top - 0x100u + 0x80u;             /* ESI = handle, ESP -> return address */
            wr(init_mem + 0x100, 0x7cdd88u);
            run_side(0, sub_7cdbb0, seed, regs0);
            const uint32_t pre0 = n_preempt; n_preempt = 0;
            run_side(1, native_7cdbb0, seed, regs0);
            const uint32_t pre1 = n_preempt; n_preempt = 0;
            int bad = nrec[0] != nrec[1] || memcmp(rec[0], rec[1], sizeof rec[0][0] * nrec[0]) ||
                      memcmp(fin_h[0], fin_h[1], sizeof fin_h[0]) || memcmp(fin_stack[0], fin_stack[1], sizeof fin_stack[0]) ||
                      memcmp(fin_regs[0], fin_regs[1], sizeof fin_regs[0]) || pre0 != pre1;
            if (bad) {
                if (fails++ < 5) {
                    fprintf(stderr, "MISMATCH mode %d case %u seed %#x: calls %u vs %u, preempt %u vs %u\n", modes[m].mode, c, seed,
                            nrec[0], nrec[1], pre0, pre1);
                    for (unsigned i = 0; i < nrec[0] && i < nrec[1]; i++) if (memcmp(rec[0][i], rec[1][i], sizeof rec[0][i])) {
                        fprintf(stderr, "  first differing call %u:", i);
                        for (int k = 0; k < 14; k++) fprintf(stderr, " %x/%x", rec[0][i][k], rec[1][i][k]);
                        fprintf(stderr, "\n"); break;
                    }
                    for (int i = 0; i < 8; i++) if (fin_regs[0][i] != fin_regs[1][i]) fprintf(stderr, "  reg %d: %#x vs %#x\n", i, fin_regs[0][i], fin_regs[1][i]);
                }
            }
            unsigned p = 0; for (unsigned i = 0; i < nrec[0]; i++) p += rec[0][i][0] == 4;
            total_passes += p; hist[p == 0 ? 0 : p < 4 ? 1 : p < 16 ? 2 : p < 41 ? 3 : 4]++;
        }
        printf("mode %4d spin %u: %u cases, host sleeps %u us total, scheduler sleeps %u\n", modes[m].mode, modes[m].spin, cases,
               n_sleep_us, n_glue_sleep);
    }
    printf("passes per case: 0: %u, 1-3: %u, 4-15: %u, 16-40: %u, >40: %u (all modes; %llu passes)\n", hist[0], hist[1], hist[2], hist[3],
           hist[4], (unsigned long long)total_passes);
    printf("%s: %u mismatches\n", fails ? "FAIL" : "PASS", fails);
    return fails != 0;
}
