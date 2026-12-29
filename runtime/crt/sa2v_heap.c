/* Guest heap: a segregated-fit allocator with boundary tags, living inside the guest window.
 *
 * All Win32 heaps (GetProcessHeap, HeapCreate) are views of this one arena, tagged by handle so a block
 * freed on the wrong heap is caught (as OpenSA2 does). Block layout (16-byte aligned, 16-byte header):
 *   +0  total block size (multiple of 16) | 1 if used
 *   +4  total size of the physically previous block (0 for the first)
 *   +8  requested size (used blocks)
 *   +12 heap tag (used) / 0xF4EE0000 magic (free)
 *   free blocks: +16 next free, +20 prev free (guest addresses, 0 = none)
 * No pages are touched until used: the arena starts as ONE free block (one header written), which
 * matters on the Vita where untouched address space costs no RAM.
 * Bins: exact 16-byte classes up to 1 KiB, then 4 sub-bins per power of two.
 */
#include "sa2v_rt.h"
#include "sa2v_hc.h"
#include <string.h>
#if !defined(__arm__)
#include <stdio.h>
#include <stdlib.h>
#endif

#define HDR 16u
#define MINBLK 32u
#define FREE_MAGIC 0xF4EE0000u

static inline uint8_t *P(sa2v_rt *rt, uint32_t a) { return rt->mem + a; }
static inline uint32_t R(sa2v_rt *rt, uint32_t a) { uint32_t v; memcpy(&v, P(rt, a), 4); return v; }
static inline void W(sa2v_rt *rt, uint32_t a, uint32_t v) { memcpy(P(rt, a), &v, 4); }

static unsigned bin_of(uint32_t size) {
    if (size <= 1024u) return size >> 4;
    unsigned l = 31;
    while (!((size >> l) & 1u)) l--;
    return 65u + (l - 10u) * 4u + ((size >> (l - 2u)) & 3u);
}

static void bin_push(sa2v_rt *rt, uint32_t b, uint32_t size) {
    unsigned k = bin_of(size);
    uint32_t head = rt->heap.bin[k];
    W(rt, b, size);                       /* free */
    W(rt, b + 12, FREE_MAGIC);
    W(rt, b + 16, head);
    W(rt, b + 20, 0);
    if (head) W(rt, head + 20, b);
    rt->heap.bin[k] = b;
}
static void bin_remove(sa2v_rt *rt, uint32_t b) {
    uint32_t size = R(rt, b) & ~1u, n = R(rt, b + 16), p = R(rt, b + 20);
    if (p) W(rt, p + 16, n); else rt->heap.bin[bin_of(size)] = n;
    if (n) W(rt, n + 20, p);
}

void sa2v_heap_setup(sa2v_rt *rt) {
    sa2v_heapstate *h = &rt->heap;
    h->base = (h->base + 15u) & ~15u;
    h->end &= ~15u;
    memset(h->bin, 0, sizeof h->bin);
    h->init = 0;
}

static int heap_ready(sa2v_rt *rt) {
    sa2v_heapstate *h = &rt->heap;
    if (h->init) return 1;
    if (h->end <= h->base || h->end - h->base < 2 * MINBLK || h->base < rt->lo || h->end > rt->hi) {
        sa2v_trap(rt, "heap arena %#x..%#x is not inside the guest window %#x..%#x", h->base, h->end, rt->lo, rt->hi);
        return 0;
    }
    W(rt, h->base + 4, 0);
    W(rt, h->base + 8, 0);
    bin_push(rt, h->base, h->end - h->base);
    h->init = 1;
    return 1;
}

static uint32_t need_of(uint32_t bytes) {
    uint32_t n = (bytes + HDR + 15u) & ~15u;
    return n < MINBLK ? MINBLK : n;
}

/* part_job (runtime/native/sa2v_partjob.inc): a posted particle job's MemMan Deallocate calls are guest heap ops; on the main thread
 * they are made before any other heap op (J_HEAP), so the heap sees the original order. sa2v_partjob.inc sets the hook while a job
 * is pending (NULL otherwise: one load and a not-taken branch per heap op; a pointer, not a weak symbol, so host links need nothing). */
void (*volatile sa2v_heap_pj_hook)(void);
/* dfj_hunt (runtime/native/sa2v_deformnat.c): a posted hunter deform job writes the copy model's vertices; freeing a block that holds them must wait for it.
 * Called from sa2v_heap_free (and so from realloc's move) with the payload range [lo, hi) of the block about to be freed; NULL while no job is pending
 * (a second hook so part_job and the deform job can be pending together; allocations cannot hit the job's memory, so only frees call it). */
void (*volatile sa2v_heap_dfj_hook)(uint32_t lo, uint32_t hi);
/* cpk_cache (native/sa2v_chunkpkt.c sa2v_cpk_wr_range): the freed user area may be reused, so sealed strip-list topology entries inside it die
 * here. Set while cpk_cache != 0 (NULL otherwise: one load per free). */
void (*volatile sa2v_heap_cpk_hook)(uint32_t lo, uint32_t hi);
/* mbake_split (native/sa2v_mbake.c sa2v_mbake_ms_range): words of the shared input table inside the freed user area become per-call words
 * (the memory may be reused). Set while run.cfg mbake_split != 0 (NULL otherwise: one load per free). */
void (*volatile sa2v_heap_mbk_hook)(uint32_t lo, uint32_t hi);
#ifdef SA2V_HEAPCOST
#define PJ_HEAP_JOIN() do { void (*h_)(void) = sa2v_heap_pj_hook; if (__builtin_expect(h_ != 0, 0)) { HC_T0(t_); h_(); HC_T1(t_, HC_PJ, 0); } } while (0)
#else
#define PJ_HEAP_JOIN() do { void (*h_)(void) = sa2v_heap_pj_hook; if (__builtin_expect(h_ != 0, 0)) h_(); } while (0)
#endif
/* coll_job (runtime/native/sa2v_colljob.c): a pending collision job reads task / record memory; a free (or realloc) on the main thread in its window
 * may recycle that memory, so the job is joined first (J_HEAP). Set while a job is pending (NULL otherwise: one load per free). */
void (*volatile sa2v_heap_cj_hook)(void);
extern volatile uint32_t sa2v_nchao_inflight __attribute__((weak));
extern void sa2v_nchao_sync(void) __attribute__((weak));
extern volatile uint32_t sa2v_cmfill_inflight __attribute__((weak));
extern void sa2v_cmfill_sync(void) __attribute__((weak));
#ifdef SA2V_HEAPCOST
#define CJ_HEAP_JOIN() do { void (*h_)(void) = sa2v_heap_cj_hook; if (__builtin_expect(h_ != 0, 0)) { HC_T0(t_); h_(); HC_T1(t_, HC_CJ, 0); } \
    if (&sa2v_nchao_inflight && __builtin_expect(sa2v_nchao_inflight != 0u, 0) && &sa2v_nchao_sync) { HC_T0(t2_); sa2v_nchao_sync(); HC_T1(t2_, HC_NCHAO, 0); } \
    if (&sa2v_cmfill_inflight && __builtin_expect(sa2v_cmfill_inflight != 0u, 0) && &sa2v_cmfill_sync) { HC_T0(t3_); sa2v_cmfill_sync(); HC_T1(t3_, HC_CMFILL, 0); } } while (0)
#else
#define CJ_HEAP_JOIN() do { void (*h_)(void) = sa2v_heap_cj_hook; if (__builtin_expect(h_ != 0, 0)) h_(); if (&sa2v_nchao_inflight && __builtin_expect(sa2v_nchao_inflight != 0u, 0) && &sa2v_nchao_sync) sa2v_nchao_sync(); if (&sa2v_cmfill_inflight && __builtin_expect(sa2v_cmfill_inflight != 0u, 0) && &sa2v_cmfill_sync) sa2v_cmfill_sync(); } while (0)
#endif

#ifdef SA2V_HEAPCOST
static uint32_t hc_hw;   /* heap high-water mark (end of the highest block ever handed out) */
static uint32_t heap_alloc_body(sa2v_rt *rt, uint32_t tag, uint32_t bytes, int zero);
uint32_t sa2v_heap_alloc(sa2v_rt *rt, uint32_t tag, uint32_t bytes, int zero) { HC_T0(t_); uint32_t r = heap_alloc_body(rt, tag, bytes, zero); HC_T1(t_, HC_ALLOC, bytes); return r; }
static uint32_t heap_alloc_body(sa2v_rt *rt, uint32_t tag, uint32_t bytes, int zero) {
#else
uint32_t sa2v_heap_alloc(sa2v_rt *rt, uint32_t tag, uint32_t bytes, int zero) {
#endif
    PJ_HEAP_JOIN();
    sa2v_heapstate *h = &rt->heap;
    if (!heap_ready(rt)) return 0;
    if (bytes > 0x7FFF0000u) { h->failed++; h->fail_bytes = bytes; h->fail_largest = 0; return 0; }
#if !defined(__arm__)
    { static int on = -1; if (on < 0) on = getenv("SA2V_HEAP_TRACE") != NULL;   /* host diag (CE60 landfix) */
      if (on && rt->lo <= 0x0174B03Cu && 0x0174B03Cu + 4u <= rt->hi) { uint32_t tk; memcpy(&tk, P(rt, 0x0174B03Cu), 4); fprintf(stderr, "HPA tick %u bytes %u tag %u\n", tk, bytes, tag); } }
#endif
    const uint32_t need = need_of(bytes);
    uint32_t b = 0;
    unsigned k = bin_of(need);
    for (uint32_t p = h->bin[k]; p; p = R(rt, p + 16))      /* own bin: first fit */
        if ((R(rt, p) & ~1u) >= need) { b = p; break; }
    for (k++; !b && k < SA2V_HEAP_BINS; k++)                /* any higher bin: every block fits */
        if (h->bin[k]) b = h->bin[k];
    if (!b) {
        h->failed++; h->fail_bytes = bytes; h->fail_largest = 0;       /* evidence for a bad_alloc: garbage size or fragmentation? */
        for (unsigned j = 0; j < SA2V_HEAP_BINS; j++)
            for (uint32_t p = h->bin[j]; p; p = R(rt, p + 16)) if ((R(rt, p) & ~1u) > h->fail_largest) h->fail_largest = R(rt, p) & ~1u;
        return 0;
    }
    bin_remove(rt, b);
    uint32_t size = R(rt, b) & ~1u;
    if (size - need >= MINBLK) {                            /* split */
        uint32_t r = b + need, rsize = size - need;
        W(rt, r + 4, need);
        bin_push(rt, r, rsize);
        uint32_t nn = r + rsize;
        if (nn < h->end) W(rt, nn + 4, rsize);
        size = need;
    }
#ifdef SA2V_HEAPCOST
    if (b + size > hc_hw) { sa2v_hc_newbytes(b + size - (hc_hw > b ? hc_hw : b)); hc_hw = b + size; }
#endif
    W(rt, b, size | 1u);
    W(rt, b + 8, bytes);
    W(rt, b + 12, tag);
    if (zero) memset(P(rt, b + HDR), 0, size - HDR);
    h->live_bytes += bytes; h->live_blocks++; h->allocs++;
    if (h->live_bytes > h->peak_bytes) h->peak_bytes = h->live_bytes;
    return b + HDR;
}

static uint32_t block_of(sa2v_rt *rt, uint32_t tag, uint32_t addr) {
    sa2v_heapstate *h = &rt->heap;
    if (!h->init || (addr & 15u) || addr < h->base + HDR || addr >= h->end) return 0;
    uint32_t b = addr - HDR;
    if (!(R(rt, b) & 1u) || R(rt, b + 12) != tag) return 0;
    return b;
}

#ifdef SA2V_HEAPCOST
static int heap_free_body(sa2v_rt *rt, uint32_t tag, uint32_t addr);
int sa2v_heap_free(sa2v_rt *rt, uint32_t tag, uint32_t addr) { HC_T0(t_); int r = heap_free_body(rt, tag, addr); HC_T1(t_, HC_FREE, 0); return r; }
static int heap_free_body(sa2v_rt *rt, uint32_t tag, uint32_t addr) {
#else
int sa2v_heap_free(sa2v_rt *rt, uint32_t tag, uint32_t addr) {
#endif
    PJ_HEAP_JOIN(); CJ_HEAP_JOIN();
    sa2v_heapstate *h = &rt->heap;
    uint32_t b = block_of(rt, tag, addr);
    if (!b) return 0;
    { void (*dh)(uint32_t, uint32_t) = sa2v_heap_dfj_hook; if (__builtin_expect(dh != 0, 0)) dh(addr, addr + (R(rt, b) & ~1u) - HDR); }
    { void (*ch)(uint32_t, uint32_t) = sa2v_heap_cpk_hook; if (__builtin_expect(ch != 0, 0)) ch(addr, addr + (R(rt, b) & ~1u) - HDR); }
    { void (*mh)(uint32_t, uint32_t) = sa2v_heap_mbk_hook; if (__builtin_expect(mh != 0, 0)) mh(addr, addr + (R(rt, b) & ~1u) - HDR); }
    uint32_t size = R(rt, b) & ~1u;
    h->live_bytes -= R(rt, b + 8); h->live_blocks--; h->frees++;
    uint32_t nx = b + size;
    if (nx < h->end && !(R(rt, nx) & 1u)) {                 /* merge next */
        uint32_t ns = R(rt, nx) & ~1u;
        bin_remove(rt, nx);
        size += ns;
    }
    uint32_t ps = R(rt, b + 4);
    if (ps) {                                               /* merge prev */
        uint32_t pb = b - ps;
        if (!(R(rt, pb) & 1u)) {
            bin_remove(rt, pb);
            size += ps;
            b = pb;
        }
    }
    bin_push(rt, b, size);
    if (b + size < h->end) W(rt, b + size + 4, size);
    return 1;
}

uint32_t sa2v_heap_size(sa2v_rt *rt, uint32_t tag, uint32_t addr) {
    uint32_t b = block_of(rt, tag, addr);
    return b ? R(rt, b + 8) : 0xFFFFFFFFu;
}

uint32_t sa2v_heap_realloc(sa2v_rt *rt, uint32_t tag, uint32_t addr, uint32_t bytes, int zero) {
    PJ_HEAP_JOIN(); CJ_HEAP_JOIN();
    sa2v_heapstate *h = &rt->heap;
    if (!addr) return sa2v_heap_alloc(rt, tag, bytes, zero);
    uint32_t b = block_of(rt, tag, addr);
    if (!b) return 0;
    uint32_t had = R(rt, b + 8), size = R(rt, b) & ~1u, need = need_of(bytes);
    if (need <= size) {                                     /* fits where it is (no shrink-split: keeps it simple) */
        W(rt, b + 8, bytes);
        h->live_bytes += bytes - had;
        if (h->live_bytes > h->peak_bytes) h->peak_bytes = h->live_bytes;
        if (zero && bytes > had) memset(P(rt, addr + had), 0, bytes - had);
        return addr;
    }
    uint32_t p = sa2v_heap_alloc(rt, tag, bytes, 0);
    if (!p) return 0;
    memcpy(P(rt, p), P(rt, addr), had < bytes ? had : bytes);
    if (zero && bytes > had) memset(P(rt, p + had), 0, bytes - had);
    sa2v_heap_free(rt, tag, addr);
    return p;
}

/* Walk every block and the free lists: 0 when consistent. */
uint32_t sa2v_heap_check(sa2v_rt *rt) {
    sa2v_heapstate *h = &rt->heap;
    if (!h->init) return 0;
    uint32_t b = h->base, prev = 0, nfree = 0, used = 0;
    while (b < h->end) {
        uint32_t sz = R(rt, b) & ~1u;
        if (sz < MINBLK || (sz & 15u) || b + sz > h->end) return 1;
        if (R(rt, b + 4) != prev) return 2;
        if (!(R(rt, b) & 1u)) { nfree++; if (prev && !(R(rt, b - prev) & 1u)) return 3; /* two free neighbours */ }
        else used++;
        prev = sz; b += sz;
    }
    if (b != h->end) return 4;
    uint32_t infree = 0;
    for (unsigned k = 0; k < SA2V_HEAP_BINS; k++)
        for (uint32_t p = h->bin[k]; p; p = R(rt, p + 16)) {
            infree++;
            if (R(rt, p) & 1u) return 5;
            if (bin_of(R(rt, p) & ~1u) != k) return 6;
        }
    if (infree != nfree) return 7;
    if (used != h->live_blocks) return 8;
    return 0;
}

/* Fragmentation snapshot (2026-11-17, Galaxy-port review: does heap fragmentation explain the Chao garden 20 -> 17 fps drift?).
 * Walks every free bin: total free bytes, block count, largest block. Guest context only (the heap has no lock). */
void sa2v_heap_frag(sa2v_rt *rt, uint32_t *free_bytes, uint32_t *nfree, uint32_t *largest) {
    uint32_t f = 0, n = 0, l = 0;
    for (unsigned j = 0; j < SA2V_HEAP_BINS; j++)
        for (uint32_t p = rt->heap.bin[j]; p; p = R(rt, p + 16)) { const uint32_t s = R(rt, p) & ~1u; f += s; n++; if (s > l) l = s; }
    *free_bytes = f; *nfree = n; *largest = l;
}

#ifdef SA2V_HEAPCOST
/* ---- HEAPCOST (diagnostic builds only, see sa2v_hc.h) */
#include <stdio.h>
#include "../platform/sa2v_tp.h"
uint32_t sa2v_hc_on;
uintptr_t sa2v_hc_main_tp;
uintptr_t sa2v_self_tp_hc(void) { return sa2v_self_tp(); }
typedef struct { uint64_t n, us, waited, bytes; } hc_ctr;
static hc_ctr hc_cur[HC_N], hc_tot[2][HC_N];
static uint64_t hc_newb_cur, hc_newb[2], hc_newb_max[2], hc_frames[2];
static uint32_t hc_cu;   /* cost of one clock read, subtracted from every measurement */
void sa2v_hc_enable(int on) { sa2v_hc_on = on ? 1u : 0u; }
void sa2v_hc_add(unsigned id, uint64_t us, uint64_t bytes) {
    us = us > hc_cu ? us - hc_cu : 0;
    hc_cur[id].n++; hc_cur[id].us += us; hc_cur[id].bytes += bytes;
    if (us >= HC_WAIT_US) hc_cur[id].waited++;
}
void sa2v_hc_newbytes(uint32_t b) { if (sa2v_hc_on && sa2v_self_tp() == sa2v_hc_main_tp) hc_newb_cur += b; }
void sa2v_hc_frame(int slow) {
    if (!sa2v_hc_main_tp) { sa2v_hc_main_tp = sa2v_self_tp(); const uint64_t c0 = sa2v_plat_mono_us(); for (int i = 0; i < 400; i++) (void)sa2v_plat_mono_us(); hc_cu = (uint32_t)((sa2v_plat_mono_us() - c0 + 200u) / 401u); }
    const int w = slow ? 1 : 0;
    if (sa2v_hc_on) {
        for (unsigned i = 0; i < HC_N; i++) { hc_tot[w][i].n += hc_cur[i].n; hc_tot[w][i].us += hc_cur[i].us; hc_tot[w][i].waited += hc_cur[i].waited; hc_tot[w][i].bytes += hc_cur[i].bytes; }
        hc_newb[w] += hc_newb_cur; if (hc_newb_cur > hc_newb_max[w]) hc_newb_max[w] = hc_newb_cur;
        hc_frames[w]++;
    }
    memset(hc_cur, 0, sizeof hc_cur); hc_newb_cur = 0;
}
void sa2v_hc_report(void (*sink)(const char *), const char *tag) {
    static const char *const nm[HC_N] = {"heapalloc", "heapfree", "join_pj", "join_cj", "join_nchao", "join_cmfill", "createVB", "createIB", "pool_page(any thr)", "pool_page(main)", "new_obj(all)", "  com_new(in it)", "announce(backend)"};
    char line[400];
    for (int w = 1; w >= 0; w--) {
        const double fr = hc_frames[w] ? (double)hc_frames[w] : 1.0;
        snprintf(line, sizeof line, "HEAPCOST %s %s frames %u: clock read %u us subtracted per measurement; new heap above high-water %.0f bytes/frame (max %u in one frame); "
                 "'waited' = a call or join of >= %u us; heapalloc/heapfree include the joins inside them; createVB includes pool_page when the backend runs on the main thread",
                 tag, w ? "slow" : "normal", (unsigned)hc_frames[w], hc_cu, hc_newb[w] / fr, (unsigned)hc_newb_max[w], HC_WAIT_US); sink(line);
        for (unsigned i = 0; i < HC_N; i++) {
            const hc_ctr *c = &hc_tot[w][i];
            if (!c->n) continue;
            snprintf(line, sizeof line, "HEAPCOST %s %s %-18s %8.2f calls/frame %8.3f ms/frame %7.2f us/call, waited %.3f/frame (%.1f%%), bytes %.0f/frame",
                     tag, w ? "slow" : "normal", nm[i], c->n / fr, c->us / 1000.0 / fr, (double)c->us / c->n, c->waited / fr, 100.0 * c->waited / c->n, c->bytes / fr); sink(line);
        }
    }
}
#endif
