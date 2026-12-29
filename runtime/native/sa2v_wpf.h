/* sa2v_wpf.h: wpf = software prefetch for the chunk strip / vertex loops (branch cost-lever, 2026-11-16). Exact by construction (a prefetch changes no
 * architectural state; the draw hash of a run is the same with the key on or off).
 *
 * Why (Vita PC samples, Metal Knuckles, Aquatic Mine, evidence/fps-20261116/prof-am-mk, tools/ov/ov_prof_insn.py): the strip loops that copy slots / positions into the
 * guest vertex buffer ([0x1933EF8] + [0x1933F0C]) stall on a handful of instructions: s2b0_drawer 23 % on the entry load + 28 % on the stores, tsx_42f0b0 53 % on the last two
 * stores of the 6-store vertex copy, e370_fused 40 % on the stores / the slot load, tsx_42e570 similar. The offset [0x1933F0C] only grows through the whole display pass
 * (host trace: 0x121ED8 .. 0x19D5E0 and beyond in one pass, ~1.7 MB written per Metal Knuckles frame), so every destination line is cold: a write-allocate miss per 32 bytes,
 * the A9's small store buffer fills after a few misses and the loop waits one DRAM round trip per line. The model's strip lists are read once per frame (cold, 6 bytes per
 * vertex) and the slot array was written by another core. Replacing translated code by C (strip_env, shadow_nat 8 / 16: fewer instructions) cannot help a loop that waits for
 * memory (strip_env A/B on the Vita: no change although its fast loops ran 2.4 M times).
 *
 * What: at the start of each strip's copy loop, issue PLD for (1) the destination bytes this strip will write plus WPF_AHEAD more (a frontier: each 32-byte line once),
 * (2) the strip list bytes of this strip plus WPF_LIST_AHEAD more (frontier), (3) the vertex slots the strip's entries index (the slot array).
 * Bits of run.cfg wpf=: 1 destination, 2 strip list, 4 slots, 8 weighted-vertex source stream (0x42ED60 / 0x42EF90); 15 = all PLD;
 * +16 (bits 1 / 2 only) = demand loads instead of PLD for those two streams (23 = destination + list + slots, loads for the first two).  Default 0 = off (one load + branch per strip).
 * PLD only (never PLDW: the instruction needs the MP extension; PLD is in the 994 uses of the shipped build). */
#ifndef SA2V_WPF_H
#define SA2V_WPF_H
#include <stdint.h>
extern int sa2v_wpf;
extern unsigned sa2v_wpf_cnt[6];     /* 0 strips, 1 destination lines, 2 list lines, 3 slot prefetches, 4 weighted calls, 5 frontier resets */
extern uint32_t sa2v_wpf_hi[2];
extern volatile uint32_t sa2v_wpf_sink;   /* keeps the demand loads of wpf bit 16 alive */      /* the destination / list frontier (guest addresses of the next line to fetch); main thread only, hints so races are harmless */
#define WPF_AHEAD 384u
#define WPF_LIST_AHEAD 256u
static inline void wpf_front(const unsigned char *g, int w, uint32_t cur, uint32_t end, unsigned ahead, unsigned cidx) {
    const uint32_t target = end + ahead, line0 = cur & ~31u;
    uint32_t p = sa2v_wpf_hi[w];
    if (p < line0 || p > target + 4096u) { p = line0; sa2v_wpf_cnt[5]++; }   /* new region (list change, buffer restart) */
    unsigned n = 0;
    if (sa2v_wpf & 16) {   /* demand-load variant (in case PLD is a no-op on this core: four earlier PLD A/Bs on the Vita were flat): up to 4 loads in flight, one xor after them */
        uint32_t a = 0;
        while (p < target) {
            uint32_t v0 = *(const volatile uint32_t *)(g + p), v1 = 0, v2 = 0, v3 = 0;
            p += 32u; n++;
            if (p < target) { v1 = *(const volatile uint32_t *)(g + p); p += 32u; n++; }
            if (p < target) { v2 = *(const volatile uint32_t *)(g + p); p += 32u; n++; }
            if (p < target) { v3 = *(const volatile uint32_t *)(g + p); p += 32u; n++; }
            a ^= v0 ^ v1 ^ v2 ^ v3;
        }
        sa2v_wpf_sink ^= a;
    } else
    for (; p < target; p += 32u, n++) __builtin_prefetch(g + p, 0, 3);
    sa2v_wpf_hi[w] = p; sa2v_wpf_cnt[cidx] += n;
}
/* one strip's copy loop is about to run: n entries of `step` bytes at list address lst (index word first; the slot is vb + (index << 5)), destination dst0, dbytes bytes */
static inline void wpf_strip(const unsigned char *g, uint32_t dst0, uint32_t dbytes, uint32_t lst, uint32_t step, uint32_t vb, uint32_t n) {
    const int f = sa2v_wpf;
    if (__builtin_expect(!f, 1)) return;
    sa2v_wpf_cnt[0]++;
    if (f & 1) wpf_front(g, 0, dst0, dst0 + dbytes, WPF_AHEAD, 1);
    if (f & 2) wpf_front(g, 1, lst, lst + n * step, WPF_LIST_AHEAD, 2);
    if (f & 4) {
        for (uint32_t k = 0; k < n; k++) {
            int16_t ix; __builtin_memcpy(&ix, g + lst + k * step, 2);
            __builtin_prefetch(g + (uint32_t)(vb + ((uint32_t)(int32_t)ix << 5)), 0, 3);
        }
        sa2v_wpf_cnt[3] += n;
    }
}
#endif
