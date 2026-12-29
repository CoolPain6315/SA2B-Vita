/* Differential test (final-menuret r3): the native CRI wait loops 0x7C4230 (slot-reuse wait) and 0x7CDD00 (ADXT destroy tail wait) in
 * runtime/native/sa2v_cri_stopwait.c (built as native_7c4230 / native_7cdd00) against the translated guest functions
 * (build/x87sem/lift/boot_7c4230.sa2v.host.o, boot_7cdd00.sa2v.host.o) on random handles and random callee behaviour.
 * 0x7CDD00 calls 0x7CDBB0: both sides use the native sub_7cdbb0 (proven separately by cri_stopwait_diff).
 * Every callee is a logging fake: it records the eight registers, its return address, its first stack argument, the handle's state
 * bytes and a hash of the stack window, then (scripted per case, same script on both sides) returns a value / changes the handle
 * and clobbers EAX/ECX/EDX, sometimes raising the preemption flag. Logs, final registers, handle and stack window must match.
 * Native modes run: 0 (spin), 100 (host sleep, stubbed), -1 (scheduler sleep, stubbed), 100 with the scheduler block after 6 us
 * of (stubbed) clock. Run: tools/x87sem/difftest/cri_waits_diff.sh [CASES]. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "offsets_host.h"

void *sub_7c4230(void *, uint32_t, void *);      /* translated */
void *sub_7cdd00(void *, uint32_t, void *);      /* translated */
void *native_7c4230(void *, uint32_t, void *);   /* runtime/native/sa2v_cri_stopwait.c */
void *native_7cdd00(void *, uint32_t, void *);
extern int sa2v_cri_stopwait_mode; extern unsigned sa2v_cri_stopwait_spin; extern unsigned sa2v_cri_wait_block_us;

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

static uint32_t srng;
static uint32_t srnd(void) { srng = srng * 1664525u + 1013904223u; return srng >> 8; }
static uint32_t h_addr, slot_addr, esp_top;
static int end_after, passes_seen, which_fn;
static uint32_t rec[2][4096][16]; static unsigned nrec[2], side;
static uint32_t win_hash(void) {
    uint32_t h = 2166136261u; const uint32_t esp = rd(S + HOST_ESP);
    for (uint32_t a = esp - 0x40u; a < esp_top + 0x20u; a++) h = (h ^ G[a]) * 16777619u;
    return h;
}
static void logcall(uint32_t id) {
    if (nrec[side] >= 4000) { fprintf(stderr, "runaway loop\n"); exit(4); }
    uint32_t *r = rec[side][nrec[side]++];
    r[0] = id;
    for (int i = 0; i < 8; i++) r[1 + i] = rd(S + REGS[i]);
    const uint32_t esp = rd(S + HOST_ESP);
    r[9] = rd(G + esp); r[10] = rd(G + esp + 4u);                     /* return address, first stack argument */
    const uint32_t h = h_addr;
    r[11] = G[h + 1] | G[h + 2] << 8 | G[h + 0x4A] << 16 | (uint32_t)G[h + 0x4D] << 24;
    r[12] = rd(G + h + 0x28); r[13] = win_hash(); r[14] = sa2v_preempt_flag; r[15] = sa2v_cur_fn;
}
static void *ret_(void *m) { wr(S + HOST_ESP, rd(S + HOST_ESP) + 4u); return m; }
static void clobber(void) {
    if (srnd() & 1) wr(S + HOST_EAX, srnd() ^ srnd() << 8);
    if (srnd() & 1) wr(S + HOST_ECX, srnd() ^ srnd() << 8);
    if (srnd() & 1) wr(S + HOST_EDX, srnd() ^ srnd() << 8);
    if (srnd() % 97 == 0) sa2v_preempt_flag = 1;
}
static void server(uint32_t id) {
    logcall(id);
    const uint32_t h = h_addr;
    if (id == 4) passes_seen++;
    if (srnd() % 5 == 0) G[h + 0x4A] = (uint8_t)(srnd() % 3u);
    if (srnd() % 5 == 0) G[h + 0x4D] = (uint8_t)(srnd() % 3u);
    if (srnd() % 7 == 0) G[h + 1] = (uint8_t)(srnd() & 3u);
    if (srnd() % 9 == 0) wr(G + h + 0x28, srnd() % 3u);
    if (passes_seen >= end_after) { G[h + 1] = 1; wr(G + h + 0x28, 0); G[h + 0x4A] = 0; G[h + 0x4D] = 0; }   /* always ends */
    clobber();
}
void *sub_7cc9d0(void *s, uint32_t pc, void *m) { (void)s; (void)pc; logcall(1); clobber(); return ret_(m); }
void *sub_7cc9f0(void *s, uint32_t pc, void *m) { (void)s; (void)pc; logcall(2); clobber(); return ret_(m); }
void *sub_7f4700(void *s, uint32_t pc, void *m) { (void)s; (void)pc; logcall(3); return ret_(m); }
void *sub_7d0cb0(void *s, uint32_t pc, void *m) { (void)s; (void)pc; server(4); return ret_(m); }
void *sub_7c3010(void *s, uint32_t pc, void *m) { (void)s; (void)pc; server(5); return ret_(m); }
void *sub_7c6dd0(void *s, uint32_t pc, void *m) { (void)s; (void)pc; logcall(6); clobber(); return ret_(m); }
/* 0x7CD130 / 0x7CD160: the slot wait's two tests; EAX = 1 / 0 ends the wait (scripted, forced once the server ended it) */
void *sub_7cd130(void *s, uint32_t pc, void *m) {
    (void)s; (void)pc; logcall(7); clobber();
    wr(S + HOST_EAX, passes_seen >= end_after ? 1u : (srnd() % 13 == 0 ? 1u : srnd() % 3u == 0 ? 0u : 2u));
    return ret_(m);
}
void *sub_7cd160(void *s, uint32_t pc, void *m) {
    (void)s; (void)pc; logcall(8); clobber();
    wr(S + HOST_EAX, passes_seen >= end_after ? 0u : (srnd() % 11 == 0 ? 0u : 1u + srnd() % 5u));
    return ret_(m);
}
void *sub_7cdc60(void *s, uint32_t pc, void *m) { (void)s; (void)pc; logcall(9); clobber(); if (srnd() % 3 == 0) G[h_addr + 0x4D] = 1; return ret_(m); }
void *sub_7cd6f0(void *s, uint32_t pc, void *m) { (void)s; (void)pc; logcall(10); clobber(); if (srnd() % 3 == 0) G[h_addr + 0x4A] = 1; return ret_(m); }

static uint8_t init_mem[0x200], fin_h[2][0x80], fin_stack[2][0x100]; static uint32_t fin_regs[2][8];
static void run_side(int which, void *(*fn)(void *, uint32_t, void *), uint32_t va, uint32_t seed, const uint32_t *regs0) {
    side = (unsigned)which; nrec[side] = 0; srng = seed ^ 0x5bd1e995u; passes_seen = 0;
    memcpy(G + h_addr - 0x40u, init_mem, 0x100); memset(G + esp_top - 0x100u, 0xCD, 0x100);
    memcpy(G + esp_top - 0x100u + 0x80u, init_mem + 0x100, 0x84);
    wr(G + slot_addr + 4u, h_addr); G[slot_addr] = init_mem[0x180];
    memset(S, 0, sizeof S);
    for (int i = 0; i < 8; i++) wr(S + REGS[i], regs0[i]);
    sa2v_preempt_flag = (uint8_t)(seed % 11 == 0);
    sa2v_cur_fn = 0;
    fn(S, va, G);
    memcpy(fin_h[side], G + h_addr - 0x10u, 0x80);
    memcpy(fin_stack[side], G + esp_top - 0x100u + 0x60u, 0xA0);
    for (int i = 0; i < 8; i++) fin_regs[side][i] = rd(S + REGS[i]);
}

int main(int argc, char **argv) {
    const unsigned cases = argc > 1 ? (unsigned)atoi(argv[1]) : 20000;
    G = calloc(1, MEM); g_main_state = S;
    static const struct { int mode; unsigned spin, block; } modes[] = {{0, 0, 0}, {100, 0, 0}, {-1, 0, 0}, {100, 2, 0}, {100, 0, 6}};
    unsigned fails = 0; uint32_t rngc = 12345;
    for (which_fn = 0; which_fn < 2; which_fn++)
    for (unsigned m = 0; m < sizeof modes / sizeof modes[0]; m++) {
        sa2v_cri_stopwait_mode = modes[m].mode; sa2v_cri_stopwait_spin = modes[m].spin; sa2v_cri_wait_block_us = modes[m].block;
        n_sleep_us = n_glue_sleep = 0;
        uint64_t passes_total = 0;
        for (unsigned c = 0; c < cases; c++) {
            rngc = rngc * 1103515245u + 12345u; const uint32_t seed = rngc;
            uint32_t r = seed;
#define NX() (r = r * 1664525u + 1013904223u, r >> 8)
            h_addr = 0x00200000u + (NX() % 0x00400000u & ~3u); slot_addr = 0x00700000u + (NX() % 0x00100000u & ~3u);
            esp_top = 0x00F00000u - (NX() % 0x1000u & ~3u);
            for (unsigned i = 0; i < sizeof init_mem; i++) init_mem[i] = (uint8_t)NX();
            init_mem[0x40 + 1] = (uint8_t)(NX() % 4u); init_mem[0x40 + 2] = (uint8_t)(NX() % 3u);
            init_mem[0x40 + 0x4A] = (uint8_t)(NX() % 3u); init_mem[0x40 + 0x4D] = (uint8_t)(NX() % 3u);
            init_mem[0x40 + 0x4B] = (uint8_t)(NX() % 3u); init_mem[0x40 + 0x4C] = (uint8_t)(NX() % 3u);
            { uint32_t v = NX() % 4u ? 0u : NX(); memcpy(init_mem + 0x40 + 0x28, &v, 4); }
            end_after = (int)(NX() % 4u == 0 ? 0 : NX() % 40u);
            uint32_t regs0[8];
            for (int i = 0; i < 8; i++) { const uint32_t lo = NX(); regs0[i] = lo ^ NX() << 8; }
            regs0[7] = esp_top - 0x100u + 0x80u;                                   /* ESP -> return address */
            if (which_fn == 0) { regs0[4] = (NX() % 50u == 0) ? 0u : slot_addr; wr(init_mem + 0x100, 0x7c43d8u); }   /* ESI = slot (sometimes 0) */
            else { regs0[0] = h_addr; wr(init_mem + 0x100, 0x7cdd99u); }            /* EAX = ADXT */
            void *(*tr)(void *, uint32_t, void *) = which_fn ? sub_7cdd00 : sub_7c4230;
            void *(*na)(void *, uint32_t, void *) = which_fn ? native_7cdd00 : native_7c4230;
            const uint32_t va = which_fn ? 0x7cdd00u : 0x7c4230u;
            run_side(0, tr, va, seed, regs0);
            const uint32_t pre0 = n_preempt; n_preempt = 0;
            run_side(1, na, va, seed, regs0);
            const uint32_t pre1 = n_preempt; n_preempt = 0;
            int bad = nrec[0] != nrec[1] || memcmp(rec[0], rec[1], sizeof rec[0][0] * nrec[0]) ||
                      memcmp(fin_h[0], fin_h[1], sizeof fin_h[0]) || memcmp(fin_stack[0], fin_stack[1], sizeof fin_stack[0]) ||
                      memcmp(fin_regs[0], fin_regs[1], sizeof fin_regs[0]) || pre0 != pre1;
            if (bad && fails++ < 6) {
                fprintf(stderr, "MISMATCH fn %#x mode %d case %u seed %#x: calls %u vs %u, preempt %u vs %u\n", va, modes[m].mode, c, seed,
                        nrec[0], nrec[1], pre0, pre1);
                for (unsigned i = 0; i < nrec[0] && i < nrec[1]; i++) if (memcmp(rec[0][i], rec[1][i], sizeof rec[0][i])) {
                    fprintf(stderr, "  first differing call %u:", i);
                    for (int k = 0; k < 16; k++) fprintf(stderr, " %x/%x", rec[0][i][k], rec[1][i][k]);
                    fprintf(stderr, "\n"); break;
                }
                for (int i = 0; i < 8; i++) if (fin_regs[0][i] != fin_regs[1][i]) fprintf(stderr, "  reg %d: %#x vs %#x\n", i, fin_regs[0][i], fin_regs[1][i]);
                if (memcmp(fin_stack[0], fin_stack[1], sizeof fin_stack[0])) fprintf(stderr, "  stack differs\n");
                if (memcmp(fin_h[0], fin_h[1], sizeof fin_h[0])) fprintf(stderr, "  handle differs\n");
            }
            for (unsigned i = 0; i < nrec[0]; i++) passes_total += rec[0][i][0] == 4;
        }
        printf("fn %#x mode %4d spin %u block %u: %u cases, %llu server passes, host sleeps %u us, scheduler sleeps %u\n",
               which_fn ? 0x7cdd00u : 0x7c4230u, modes[m].mode, modes[m].spin, modes[m].block, cases, (unsigned long long)passes_total,
               n_sleep_us, n_glue_sleep);
    }
    printf("%s: %u mismatches\n", fails ? "FAIL" : "PASS", fails);
    return fails != 0;
}
