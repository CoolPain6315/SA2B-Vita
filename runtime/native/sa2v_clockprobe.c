/* sa2v_clockprobe.c: READ-ONLY clock + memory-bandwidth probe (cpu-extract helper, 2026-10-28; run.cfg clock_probe=,
 * default 0 = nothing runs, nothing is allocated).
 *
 * Question it answers: is the main thread's memory-heavy work (chunkdraw state walks, vertex copies into the GPU's
 * uncached buffers, COM front-end shadows) limited by the bus / DRAM, and what clocks does the unit really run at?
 * Today's log only prints "CPU x MHz GPU y MHz" after the game's own setters; PSVshell overrides those, and the bus and
 * the GPU crossbar clocks are never read.
 *
 * It never sets a clock (no scePowerSet*, no PSVshell file access): only scePowerGet*.
 *   clock_probe=1  at boot (before the guest window exists, ~190 MB free): one CLKPROBE clocks line, then on the calling
 *                  (main) thread: cached USER_RW read / write / copy MB/s at 16 KB, 256 KB, 1 MB, 8 MB, dependent-load
 *                  latency (ns per load, random 64-byte cells) at the same sizes, and writes / copies into
 *                  USER_RW_UNCACHE and USER_CDRAM_RW (the memory types the GXM backend hands the GPU). ~1-2 s, once.
 *   clock_probe=2  as 1, plus a second pass at clock_probe_at= seconds (default 60: City Escape is running) on a thread
 *                  pinned to user core 3 (priority 200, numerically above every audio thread, so audio is never
 *                  preempted by it): clocks again (PSVshell may apply its profile after boot), then the same benchmarks
 *                  with smaller blocks (in-stage user memory is ~16 MB free; a failed allocation is logged and skipped).
 *                  This pass runs WHILE core 0 (main) and core 2 (gxm_submit) are busy: bandwidth under contention.
 *                  It disturbs the game for ~1 s at that moment: do not use clock_probe=2 in a timing run.
 * Lines: "CLKPROBE ..." through the caller's sink (main.c lg). */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#if defined(__vita__)
#include <psp2/power.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/cpu.h>
static uint64_t now_us(void) { return sceKernelGetProcessTimeWide(); }
#else
#include <time.h>
static uint64_t now_us(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000000u + (uint64_t)t.tv_nsec / 1000u; }
#endif

typedef void (*cp_sink)(const char *);
static volatile uint32_t cp_keep;   /* defeats dead-code elimination of the read loops */

/* ---- memory blocks: Vita memblocks by type; host malloc (type ignored) */
typedef struct { void *p; uint32_t size; int id; } cp_blk;
enum { CP_CACHED = 0, CP_UNCACHED = 1, CP_CDRAM = 2 };
static const char *const cp_type_name[3] = { "user_rw", "user_rw_uncache", "cdram_rw" };

static int cp_alloc(cp_blk *b, int type, uint32_t size) {
    memset(b, 0, sizeof *b);
#if defined(__vita__)
    uint32_t t = type == CP_CACHED ? SCE_KERNEL_MEMBLOCK_TYPE_USER_RW
               : type == CP_UNCACHED ? SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE : SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW;
    const uint32_t align = type == CP_CDRAM ? 256u * 1024u : 4096u;
    size = (size + align - 1) & ~(align - 1);
    SceUID id = sceKernelAllocMemBlock("sa2v_clkprobe", t, size, NULL);
    if (id < 0) return -1;
    void *p = NULL;
    if (sceKernelGetMemBlockBase(id, &p) < 0 || !p) { sceKernelFreeMemBlock(id); return -1; }
    b->p = p; b->size = size; b->id = id;
#else
    (void)type;
    b->p = malloc(size); if (!b->p) return -1;
    b->size = size; b->id = 1;
#endif
    return 0;
}
static void cp_free(cp_blk *b) {
    if (!b->id) return;
#if defined(__vita__)
    sceKernelFreeMemBlock(b->id);
#else
    free(b->p);
#endif
    memset(b, 0, sizeof *b);
}

/* ---- kernels */
static uint32_t cp_read(const void *p, uint32_t n) {   /* streaming read, 8 independent accumulators */
    const uint32_t *w = (const uint32_t *)p; uint32_t a0 = 0, a1 = 0, a2 = 0, a3 = 0, a4 = 0, a5 = 0, a6 = 0, a7 = 0;
    for (uint32_t i = 0, m = n / 4u; i + 8 <= m; i += 8) {
        a0 += w[i]; a1 += w[i + 1]; a2 += w[i + 2]; a3 += w[i + 3]; a4 += w[i + 4]; a5 += w[i + 5]; a6 += w[i + 6]; a7 += w[i + 7];
    }
    return a0 ^ a1 ^ a2 ^ a3 ^ a4 ^ a5 ^ a6 ^ a7;
}

/* MB/s (1 MB = 2^20 bytes) of op over n bytes, best of 3 passes; each pass repeats the op to move >= `target` bytes */
static uint32_t cp_mbs(int op, void *dst, const void *src, uint32_t n, uint32_t target) {
    uint32_t reps = target / n; if (reps < 1) reps = 1;
    uint64_t best = ~0ull;
    for (int pass = 0; pass < 4; pass++) {   /* pass 0 = warm-up (page faults, cache fill), not counted */
        const uint64_t t0 = now_us();
        for (uint32_t r = 0; r < reps; r++) {
            if (op == 0) cp_keep += cp_read(src, n);
            else if (op == 1) memset(dst, (int)(r & 0xFF), n);
            else memcpy(dst, src, n);
            __asm__ volatile("" : : "r"(dst) : "memory");   /* every pass's stores are observable: no store elimination */
        }
        const uint64_t dt = now_us() - t0;
        if (pass && dt < best) best = dt;
    }
    if (!best) best = 1;
    return (uint32_t)(((uint64_t)n * reps * 1000000ull / best) >> 20);
}

/* dependent-load latency: a random cyclic permutation of 64-byte cells (one load per cell); ns per load x 10 */
static uint32_t cp_latency_x10(void *p, uint32_t n) {
    const uint32_t cells = n / 64u; if (cells < 2) return 0;
    uint8_t *base = (uint8_t *)p;
    /* Sattolo's algorithm (one cycle through every cell) on word 1 of each cell, then word 0 = byte offset of the next cell
     * (offsets, not pointers: the same code runs on 64-bit hosts; the add is one cycle inside each dependent load) */
    for (uint32_t i = 0; i < cells; i++) ((uint32_t *)(base + (size_t)i * 64u))[1] = i;
    uint32_t s = 0x9E3779B9u;
    for (uint32_t i = cells - 1; i > 0; i--) {   /* Sattolo: a single cycle through all cells */
        s ^= s << 13; s ^= s >> 17; s ^= s << 5;
        const uint32_t j = s % i;
        uint32_t *a = (uint32_t *)(base + (size_t)i * 64u) + 1, *b = (uint32_t *)(base + (size_t)j * 64u) + 1;
        const uint32_t t = *a; *a = *b; *b = t;
    }
    for (uint32_t i = 0; i < cells; i++) {
        uint32_t *c = (uint32_t *)(base + (size_t)i * 64u);
        c[0] = c[1] * 64u;
    }
    const uint32_t loads = 2u * cells < 262144u ? 262144u : 2u * cells;
    uint64_t best = ~0ull; uint32_t q = 0;
    for (int pass = 0; pass < 3; pass++) {
        const uint64_t t0 = now_us();
        for (uint32_t i = 0; i < loads; i++) q = *(const uint32_t *)(base + q);
        const uint64_t dt = now_us() - t0;
        if (pass && dt < best) best = dt;
    }
    cp_keep += q;
    return (uint32_t)(best * 10000ull / loads);
}

/* exported for the host test: walks the chain and returns the number of distinct cells before it returns to the start
 * (== cells when the permutation is one cycle) */
uint32_t sa2v_clockprobe_chain_len(void *p, uint32_t n) {
    (void)cp_latency_x10(p, n);
    const uint8_t *base = (const uint8_t *)p; uint32_t q = *(const uint32_t *)base, len = 1;
    while (q != 0 && len <= n / 64u) { q = *(const uint32_t *)(base + q); len++; }
    return len;
}

static void cp_clocks(cp_sink sink, const char *when) {
    char b[200];
#if defined(__vita__)
    snprintf(b, sizeof b, "CLKPROBE clocks %s: arm %d MHz, bus %d MHz, gpu %d MHz, gpu_xbar %d MHz (read-only: scePowerGet*)", when,
             scePowerGetArmClockFrequency(), scePowerGetBusClockFrequency(), scePowerGetGpuClockFrequency(), scePowerGetGpuXbarClockFrequency());
#else
    snprintf(b, sizeof b, "CLKPROBE clocks %s: host build (no clocks)", when);
#endif
    sink(b);
}


/* ---- read / copy METHOD rows (lead 2026-10-28 21:40: is 125 MB/s at 8 MB the memory or the method?). VERIFIED from the
 * asm (arm-vita-eabi-gcc -O3, work/cpu-extract/clockprobe.s): cp_read above is vectorised to two vld1.32 {q} per 32 B,
 * no unroll beyond that, no PLD: on the in-order NEON load unit every L1 miss stalls, so it measures miss latency per
 * line, not bandwidth. The kernels below each say what they issue; dist = PLD distance in bytes (0 = no PLD). Every
 * kernel walks n bytes once, 64 B per iteration (n is a multiple of 512). */
typedef void (*cp_kern)(void *dst, const void *src, uint32_t n, uint32_t dist);
#if defined(__arm__)
static void k_ldm(void *dst, const void *src, uint32_t n, uint32_t dist) {   /* scalar: 4 x LDMIA {4 regs} per 64 B */
    (void)dst; const uint8_t *p = (const uint8_t *)src, *e = p + n;
    if (dist) __asm__ volatile("1: pld [%[p], %[d]]\n\t ldmia %[p]!, {r4, r5, r6, r8}\n\t ldmia %[p]!, {r4, r5, r6, r8}\n\t"
                               " ldmia %[p]!, {r4, r5, r6, r8}\n\t ldmia %[p]!, {r4, r5, r6, r8}\n\t cmp %[p], %[e]\n\t blo 1b"
                               : [p] "+r"(p) : [e] "r"(e), [d] "r"(dist) : "r4", "r5", "r6", "r8", "cc", "memory");
    else __asm__ volatile("1: ldmia %[p]!, {r4, r5, r6, r8}\n\t ldmia %[p]!, {r4, r5, r6, r8}\n\t"
                          " ldmia %[p]!, {r4, r5, r6, r8}\n\t ldmia %[p]!, {r4, r5, r6, r8}\n\t cmp %[p], %[e]\n\t blo 1b"
                          : [p] "+r"(p) : [e] "r"(e) : "r4", "r5", "r6", "r8", "cc", "memory");
}
static void k_neon(void *dst, const void *src, uint32_t n, uint32_t dist) {   /* NEON: 2 x VLD1.64 {d16-d19} :128 per 64 B */
    (void)dst; const uint8_t *p = (const uint8_t *)src, *e = p + n;
    if (dist) __asm__ volatile("1: pld [%[p], %[d]]\n\t vld1.64 {d16-d19}, [%[p] :128]!\n\t vld1.64 {d20-d23}, [%[p] :128]!\n\t"
                               " cmp %[p], %[e]\n\t blo 1b"
                               : [p] "+r"(p) : [e] "r"(e), [d] "r"(dist) : "d16", "d17", "d18", "d19", "d20", "d21", "d22", "d23", "cc", "memory");
    else __asm__ volatile("1: vld1.64 {d16-d19}, [%[p] :128]!\n\t vld1.64 {d20-d23}, [%[p] :128]!\n\t cmp %[p], %[e]\n\t blo 1b"
                          : [p] "+r"(p) : [e] "r"(e) : "d16", "d17", "d18", "d19", "d20", "d21", "d22", "d23", "cc", "memory");
}
static void k_touch(void *dst, const void *src, uint32_t n, uint32_t dist) {   /* one LDR per 64 B line, 8 independent lines per
                                                                                 * iteration: memory-level parallelism, no PLD */
    (void)dst; (void)dist; const uint8_t *p = (const uint8_t *)src, *e = p + n;
    __asm__ volatile("1: ldr r4, [%[p]]\n\t ldr r5, [%[p], #64]\n\t ldr r6, [%[p], #128]\n\t ldr r8, [%[p], #192]\n\t"
                     " ldr r4, [%[p], #256]\n\t ldr r5, [%[p], #320]\n\t ldr r6, [%[p], #384]\n\t ldr r8, [%[p], #448]\n\t"
                     " add %[p], %[p], #512\n\t cmp %[p], %[e]\n\t blo 1b"
                     : [p] "+r"(p) : [e] "r"(e) : "r4", "r5", "r6", "r8", "cc", "memory");
}
static void k_cpy_ldm(void *dst, const void *src, uint32_t n, uint32_t dist) {   /* LDMIA/STMIA {4 regs} x 4 per 64 B */
    const uint8_t *p = (const uint8_t *)src, *e = p + n; uint8_t *q = (uint8_t *)dst;
    if (dist) __asm__ volatile("1: pld [%[p], %[d]]\n\t"
                               " ldmia %[p]!, {r4, r5, r6, r8}\n\t stmia %[q]!, {r4, r5, r6, r8}\n\t ldmia %[p]!, {r4, r5, r6, r8}\n\t stmia %[q]!, {r4, r5, r6, r8}\n\t"
                               " ldmia %[p]!, {r4, r5, r6, r8}\n\t stmia %[q]!, {r4, r5, r6, r8}\n\t ldmia %[p]!, {r4, r5, r6, r8}\n\t stmia %[q]!, {r4, r5, r6, r8}\n\t"
                               " cmp %[p], %[e]\n\t blo 1b"
                               : [p] "+r"(p), [q] "+r"(q) : [e] "r"(e), [d] "r"(dist) : "r4", "r5", "r6", "r8", "cc", "memory");
    else __asm__ volatile("1: ldmia %[p]!, {r4, r5, r6, r8}\n\t stmia %[q]!, {r4, r5, r6, r8}\n\t ldmia %[p]!, {r4, r5, r6, r8}\n\t stmia %[q]!, {r4, r5, r6, r8}\n\t"
                          " ldmia %[p]!, {r4, r5, r6, r8}\n\t stmia %[q]!, {r4, r5, r6, r8}\n\t ldmia %[p]!, {r4, r5, r6, r8}\n\t stmia %[q]!, {r4, r5, r6, r8}\n\t"
                          " cmp %[p], %[e]\n\t blo 1b"
                          : [p] "+r"(p), [q] "+r"(q) : [e] "r"(e) : "r4", "r5", "r6", "r8", "cc", "memory");
}
static void k_cpy_neon(void *dst, const void *src, uint32_t n, uint32_t dist) {   /* VLD1/VST1.64 {d16-d19} x 2 per 64 B */
    const uint8_t *p = (const uint8_t *)src, *e = p + n; uint8_t *q = (uint8_t *)dst;
    if (dist) __asm__ volatile("1: pld [%[p], %[d]]\n\t vld1.64 {d16-d19}, [%[p] :128]!\n\t vld1.64 {d20-d23}, [%[p] :128]!\n\t"
                               " vst1.64 {d16-d19}, [%[q] :128]!\n\t vst1.64 {d20-d23}, [%[q] :128]!\n\t cmp %[p], %[e]\n\t blo 1b"
                               : [p] "+r"(p), [q] "+r"(q) : [e] "r"(e), [d] "r"(dist) : "d16", "d17", "d18", "d19", "d20", "d21", "d22", "d23", "cc", "memory");
    else __asm__ volatile("1: vld1.64 {d16-d19}, [%[p] :128]!\n\t vld1.64 {d20-d23}, [%[p] :128]!\n\t"
                          " vst1.64 {d16-d19}, [%[q] :128]!\n\t vst1.64 {d20-d23}, [%[q] :128]!\n\t cmp %[p], %[e]\n\t blo 1b"
                          : [p] "+r"(p), [q] "+r"(q) : [e] "r"(e) : "d16", "d17", "d18", "d19", "d20", "d21", "d22", "d23", "cc", "memory");
}
#else   /* host: plain C stand-ins (only the line format and the harness are tested here) */
static void k_ldm(void *dst, const void *src, uint32_t n, uint32_t dist) {
    (void)dst; const volatile uint32_t *w = (const volatile uint32_t *)src; uint32_t a = 0;
    for (uint32_t i = 0; i < n / 4u; i += 16) { if (dist) __builtin_prefetch((const char *)src + 4u * i + dist); for (int k = 0; k < 16; k++) a += w[i + k]; }
    cp_keep += a;
}
static void k_neon(void *dst, const void *src, uint32_t n, uint32_t dist) { k_ldm(dst, src, n, dist); }
static void k_touch(void *dst, const void *src, uint32_t n, uint32_t dist) {
    (void)dst; (void)dist; const volatile uint8_t *b = (const volatile uint8_t *)src; uint32_t a = 0;
    for (uint32_t i = 0; i < n; i += 64) a += b[i];
    cp_keep += a;
}
static void k_cpy_ldm(void *dst, const void *src, uint32_t n, uint32_t dist) {
    for (uint32_t i = 0; i < n; i += 64) { if (dist) __builtin_prefetch((const char *)src + i + dist); memcpy((char *)dst + i, (const char *)src + i, 64); }
    __asm__ volatile("" : : "r"(dst) : "memory");
}
static void k_cpy_neon(void *dst, const void *src, uint32_t n, uint32_t dist) { k_cpy_ldm(dst, src, n, dist); }
#endif

/* MB/s of a method kernel (best of 2 after a warm-up pass); PLD may read up to dist bytes past the end: the callers
 * leave >= 512 B of the same block after every measured range */
static uint32_t cp_kmbs(cp_kern k, void *dst, const void *src, uint32_t n, uint32_t dist, uint32_t target) {
    uint32_t reps = target / n; if (reps < 1) reps = 1;
    uint64_t best = ~0ull;
    for (int pass = 0; pass < 3; pass++) {
        const uint64_t t0 = now_us();
        for (uint32_t r = 0; r < reps; r++) k(dst, src, n, dist);
        const uint64_t dt = now_us() - t0;
        if (pass && dt < best) best = dt;
    }
    if (!best) best = 1;
    return (uint32_t)(((uint64_t)n * reps * 1000000ull / best) >> 20);
}

static void cp_blkinfo(cp_sink sink, const char *when, const char *name, const cp_blk *b) {
    char l[220];
#if defined(__vita__)
    SceKernelMemBlockInfo mi; memset(&mi, 0, sizeof mi); mi.size = sizeof mi;
    const int r = sceKernelGetMemBlockInfoByAddr(b->p, &mi);
    snprintf(l, sizeof l, "CLKPROBE %s block %s: base %p (mod 64 = %u, mod 4096 = %u), size %u KB; info r=0x%08X memoryType 0x%X "
             "(0xD0 = cached normal, 0x80 = normal non-cached) access 0x%X type 0x%08X mapped %p",
             when, name, b->p, (unsigned)((uintptr_t)b->p & 63u), (unsigned)((uintptr_t)b->p & 4095u), b->size >> 10, (unsigned)r,
             (unsigned)mi.memoryType, (unsigned)mi.access, (unsigned)mi.type, mi.mappedBase);
#else
    snprintf(l, sizeof l, "CLKPROBE %s block %s: base %p (mod 64 = %u, mod 4096 = %u), size %u KB; host malloc",
             when, name, b->p, (unsigned)((uintptr_t)b->p & 63u), (unsigned)((uintptr_t)b->p & 4095u), b->size >> 10);
#endif
    sink(l);
}

/* the method rows: one line per size (256 KB = L2, 1 MB, big = DRAM), measured range n = size - 512 (PLD headroom) */
static void cp_methods(cp_sink sink, const char *when, void *dst, const void *src, uint32_t big) {
    static const uint32_t sizes[3] = { 256u << 10, 1u << 20, 8u << 20 };
    char l[400];
    for (int i = 0; i < 3; i++) {
        uint32_t sz = sizes[i]; if (sz > big) sz = big;
        if (i && sz == sizes[i - 1]) break;
        const uint32_t n = sz - 512u, t = sz >= (1u << 20) ? 8u << 20 : 16u << 20;
        const uint32_t ldm0 = cp_kmbs(k_ldm, dst, src, n, 0, t), ldm128 = cp_kmbs(k_ldm, dst, src, n, 128, t),
                       ldm256 = cp_kmbs(k_ldm, dst, src, n, 256, t), ldm512 = cp_kmbs(k_ldm, dst, src, n, 512, t);
        const uint32_t nv0 = cp_kmbs(k_neon, dst, src, n, 0, t), nv256 = cp_kmbs(k_neon, dst, src, n, 256, t);
        const uint32_t touch = cp_kmbs(k_touch, dst, src, n, 0, t);
        const uint32_t cl0 = cp_kmbs(k_cpy_ldm, dst, src, n, 0, t), cl256 = cp_kmbs(k_cpy_ldm, dst, src, n, 256, t);
        const uint32_t cn0 = cp_kmbs(k_cpy_neon, dst, src, n, 0, t), cn256 = cp_kmbs(k_cpy_neon, dst, src, n, 256, t);
        snprintf(l, sizeof l, "CLKPROBE %s method %s %5u KB MB/s: read ldm pld0 %u pld128 %u pld256 %u pld512 %u | read neon pld0 %u pld256 %u | "
                 "line-touch (1 ldr/64 B, 8 in flight) %u | copy ldm/stm pld0 %u pld256 %u | copy neon pld0 %u pld256 %u",
                 when, cp_type_name[CP_CACHED], sz >> 10, ldm0, ldm128, ldm256, ldm512, nv0, nv256, touch, cl0, cl256, cn0, cn256);
        sink(l);
    }
}

/* one benchmark round; big = largest cached size; unc = size of the uncached / CDRAM blocks */
static void cp_bench(cp_sink sink, const char *when, uint32_t big, uint32_t unc) {
    char b[300];
    static const uint32_t sizes[4] = { 16u << 10, 256u << 10, 1u << 20, 8u << 20 };
    cp_blk src, dst;
    const uint64_t t_all = now_us();
    while (big >= (1u << 20) && cp_alloc(&src, CP_CACHED, big) < 0) big >>= 1;
    if (!src.id) { snprintf(b, sizeof b, "CLKPROBE %s: no cached block (>= 1 MB) available, bench skipped", when); sink(b); return; }
    if (cp_alloc(&dst, CP_CACHED, big) < 0) { snprintf(b, sizeof b, "CLKPROBE %s: second cached block of %u KB failed, bench skipped", when, big >> 10); sink(b); cp_free(&src); return; }
    memset(src.p, 0x5A, big); memset(dst.p, 0xA5, big);
    for (int i = 0; i < 4; i++) {
        const uint32_t n = sizes[i]; if (n > big) break;
        const uint32_t target = n >= (1u << 20) ? 16u << 20 : 32u << 20;
        const uint32_t rd = cp_mbs(0, NULL, src.p, n, target), wr = cp_mbs(1, dst.p, NULL, n, target), cpy = cp_mbs(2, dst.p, src.p, n, target);
        const uint32_t lat = cp_latency_x10(dst.p, n);
        snprintf(b, sizeof b, "CLKPROBE %s %s %5u KB: read %u MB/s, write(memset) %u MB/s, memcpy %u MB/s (bytes copied), dependent load %u.%u ns",
                 when, cp_type_name[CP_CACHED], n >> 10, rd, wr, cpy, lat / 10u, lat % 10u);
        sink(b);
    }
    cp_blkinfo(sink, when, "src", &src); cp_blkinfo(sink, when, "dst", &dst);
    cp_methods(sink, when, dst.p, src.p, big);
    for (int t = CP_UNCACHED; t <= CP_CDRAM; t++) {
        cp_blk u;
        if (cp_alloc(&u, t, unc) < 0) { snprintf(b, sizeof b, "CLKPROBE %s %s %u KB: alloc failed, skipped", when, cp_type_name[t], unc >> 10); sink(b); continue; }
        const uint32_t n = unc <= big ? unc : big;
        const uint32_t wr = cp_mbs(1, u.p, NULL, n, 16u << 20), cpy = cp_mbs(2, u.p, src.p, n, 16u << 20);
        const uint32_t rn = n < (256u << 10) ? n : (256u << 10);   /* reads of uncached memory are slow: small block */
        const uint32_t rd = cp_mbs(0, NULL, u.p, rn, 2u << 20);
        snprintf(b, sizeof b, "CLKPROBE %s %s %5u KB: write(memset) %u MB/s, memcpy from user_rw %u MB/s, read (%u KB) %u MB/s",
                 when, cp_type_name[t], n >> 10, wr, cpy, rn >> 10, rd);
        sink(b);
        cp_free(&u);
    }
    cp_free(&dst); cp_free(&src);
    snprintf(b, sizeof b, "CLKPROBE %s: done in %u ms (largest cached block %u KB)", when, (unsigned)((now_us() - t_all) / 1000u), big >> 10);
    sink(b);
}

#if defined(__vita__)
static cp_sink cp_late_sink; static int cp_late_at;
static int cp_late_thread(SceSize args, void *argp) {
    (void)args; (void)argp;
    sceKernelDelayThread((SceUInt)cp_late_at * 1000000u);
    char b[160];
    snprintf(b, sizeof b, "CLKPROBE in-game pass on core %d (thread prio 200; main + gxm_submit running)", sceKernelGetCpuId());
    cp_late_sink(b);
    cp_clocks(cp_late_sink, "in-game");
    cp_bench(cp_late_sink, "in-game", 4u << 20, 1u << 20);
    sceKernelExitDeleteThread(0);
    return 0;
}
#endif

/* main.c calls this once at boot (after the clock log lines, before the guest window). mode 0 returns at once. */
void sa2v_clockprobe_boot(int mode, int late_at_s, cp_sink sink) {
    if (mode <= 0 || !sink) return;
    cp_clocks(sink, "boot");
    cp_bench(sink, "boot", 8u << 20, 1u << 20);
#if defined(__vita__)
    if (mode >= 2) {
        cp_late_sink = sink; cp_late_at = late_at_s > 0 ? late_at_s : 60;
        SceUID th = sceKernelCreateThread("sa2v_clkprobe", cp_late_thread, 200, 0x4000, 0, 0x80000 /* user core 3 */, NULL);
        int r = th >= 0 ? sceKernelStartThread(th, 0, NULL) : th;
        char b[120]; snprintf(b, sizeof b, "CLKPROBE in-game pass scheduled at %d s on core 3: %s (0x%08X)", cp_late_at, r >= 0 ? "ok" : "FAILED", (unsigned)r);
        sink(b);
    }
#else
    (void)late_at_s;
#endif
}
