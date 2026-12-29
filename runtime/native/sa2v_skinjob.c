/* sa2v_skinjob.c: skin_job (design and exactness rules S1-S5: sa2v_skinjob.h). Branch skin-job, 2026-11-16. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sa2v_skinjob.h"
#include "sa2v_vtxjob.h"

#pragma STDC FP_CONTRACT OFF
#if defined(__clang__)
#pragma clang fp contract(off)
#endif

typedef uint8_t u8;
typedef float __attribute__((may_alias, aligned(4))) f32a;
typedef uint32_t __attribute__((may_alias, aligned(1))) u32u;
static inline uint32_t rd32(const u8 *p) { return *(const u32u *)p; }
static inline void wr32(u8 *p, uint32_t v) { *(u32u *)p = v; }
static inline float ldf(const u8 *p) { return *(const f32a *)p; }
static inline void stf(u8 *p, float v) { *(f32a *)p = v; }

int sa2v_skin_job;
int sa2v_skj_min = 512;
uint32_t (*sa2v_skj_post_hook)(void (*fn)(void *), void *arg);
int (*sa2v_skj_alive_hook)(void);
int (*sa2v_skj_done_hook)(uint32_t ticket);

#if !defined(__arm__) && !defined(__vita__)
__attribute__((constructor)) static void skj_env(void) {   /* host harness: no run.cfg */
    const char *e = getenv("SA2V_SKIN_JOB"); if (e) sa2v_skin_job = atoi(e);
    e = getenv("SA2V_SKJ_MIN"); if (e) sa2v_skj_min = atoi(e);
}
#endif

/* ============================================================================ kernels (rule S4: copies of the natives' arithmetic) */
static __attribute__((noinline, cold)) double r24_wide(double v) {
    double a = v < 0 ? -v : v;
    if (!(a - a == 0) || a == 0) return v;
    double scale = 1;
    for (int i = 0; i < 9 && a >= 0x1p126; i++) { v *= 0x1p-128; a *= 0x1p-128; scale *= 0x1p128; }
    for (int i = 0; i < 9 && a < 0x1p-125; i++) { v *= 0x1p128; a *= 0x1p128; scale *= 0x1p-128; }
    if (!(a >= 0x1p-125 && a < 0x1p126)) return v * scale;
    return (double)(float)v * scale;
}
static inline float mul24(float a, float b) {
    const double p = (double)a * b;
    const double m = p < 0 ? -p : p;
    return (m >= 0x1p-125 || m == 0) ? (float)p : (float)r24_wide(p);
}
static inline void calc_f(const u8 *m, const u8 *v, float out[3]) {
    float x = ldf(m + 0x04) * ldf(v + 4) + ldf(m + 0x00) * ldf(v + 0); x = x + ldf(m + 0x08) * ldf(v + 8);
    float y = ldf(m + 0x10) * ldf(v + 0) + ldf(m + 0x14) * ldf(v + 4); y = y + ldf(m + 0x18) * ldf(v + 8);
    float z = ldf(m + 0x20) * ldf(v + 0) + ldf(m + 0x24) * ldf(v + 4); z = z + ldf(m + 0x28) * ldf(v + 8);
    out[0] = ldf(m + 0x0C) + x; out[1] = ldf(m + 0x1C) + y; out[2] = ldf(m + 0x2C) + z;
}
static inline void calc_d(const u8 *m, const u8 *v, float out[3]) {
    double x = (double)ldf(m + 0x04) * ldf(v + 4) + (double)ldf(m + 0x00) * ldf(v + 0); x = x + (double)ldf(m + 0x08) * ldf(v + 8);
    double y = (double)ldf(m + 0x10) * ldf(v + 0) + (double)ldf(m + 0x14) * ldf(v + 4); y = y + (double)ldf(m + 0x18) * ldf(v + 8);
    double z = (double)ldf(m + 0x20) * ldf(v + 0) + (double)ldf(m + 0x24) * ldf(v + 4); z = z + (double)ldf(m + 0x28) * ldf(v + 8);
    const float fx = (float)x, fy = (float)y, fz = (float)z;
    out[0] = (float)((double)ldf(m + 0x0C) + fx); out[1] = (float)((double)ldf(m + 0x1C) + fy);
    out[2] = (float)((double)ldf(m + 0x2C) + fz);
}
static inline void norm_f(const u8 *m, const u8 *v, float out[3]) {
    const float n0 = ldf(v), n1 = ldf(v + 4), n2 = ldf(v + 8);
    float nx = ldf(m + 0x04) * n1 + ldf(m + 0x00) * n0; nx = nx + ldf(m + 0x08) * n2;
    float ny = ldf(m + 0x10) * n0 + ldf(m + 0x14) * n1; ny = ny + ldf(m + 0x18) * n2;
    float nz = ldf(m + 0x20) * n0 + ldf(m + 0x24) * n1; nz = nz + ldf(m + 0x28) * n2;
    out[0] = nx; out[1] = ny; out[2] = nz;
}
static inline void norm_d(const u8 *m, const u8 *v, float out[3]) {
    const double n0 = ldf(v), n1 = ldf(v + 4), n2 = ldf(v + 8);
    out[0] = (float)(((double)ldf(m + 0x04) * n1 + (double)ldf(m + 0x00) * n0) + (double)ldf(m + 0x08) * n2);
    out[1] = (float)(((double)ldf(m + 0x10) * n0 + (double)ldf(m + 0x14) * n1) + (double)ldf(m + 0x18) * n2);
    out[2] = (float)(((double)ldf(m + 0x20) * n0 + (double)ldf(m + 0x24) * n1) + (double)ldf(m + 0x28) * n2);
}
/* one entry's temporaries, scaled by its weight (xform mode): kind 0 t[0..2] normal, t[3..5] position; kind 1 t[0..2] position */
static inline uint32_t entry(int kind, const u8 *v, const u8 *m, int p24, float t[6], float *wout) {
    if (kind == 0) {
        if (p24) { calc_f(m, v, t + 3); norm_f(m, v + 0x0C, t); }
        else { calc_d(m, v, t + 3); norm_d(m, v + 0x0C, t); }
    } else {
        if (p24) calc_f(m, v, t); else calc_d(m, v, t);
    }
    const uint32_t word = rd32(v + 0x18);
    const float w = (float)(word >> 16) * (1.0f / 255.0f);
    const int nt = kind == 0 ? 6 : 3;
    if (p24) for (int k = 0; k < nt; k++) t[k] = mul24(t[k], w);
    else for (int k = 0; k < nt; k++) t[k] = t[k] * w;
    *wout = w;
    return word;
}
static inline void store(int kind, u8 *o, uint32_t mode, const float t[6]) {
    if (kind == 0) {
        if (mode == 0) {
            stf(o, t[3]); stf(o + 4, t[4]); stf(o + 8, t[5]);
            stf(o + 0x0C, t[0]); stf(o + 0x10, t[1]); stf(o + 0x14, t[2]);
        } else {
            stf(o, ldf(o) + t[3]); stf(o + 4, t[4] + ldf(o + 4)); stf(o + 8, ldf(o + 8) + t[5]);
            stf(o + 0x0C, t[0] + ldf(o + 0x0C)); stf(o + 0x10, ldf(o + 0x10) + t[1]); stf(o + 0x14, ldf(o + 0x14) + t[2]);
            if (mode == 2) wr32(o + 0x18, 0xFFFFFFFFu);
        }
    } else {
        if (mode == 0) { stf(o, t[0]); stf(o + 4, t[1]); stf(o + 8, t[2]); }
        else { stf(o, ldf(o) + t[0]); stf(o + 4, ldf(o + 4) + t[1]); stf(o + 8, ldf(o + 8) + t[2]); }
    }
}

/* ============================================================================ the engine */
#define CH 64u
typedef struct {
    u8 *g; const u8 *m;
    uint32_t src, n, dstb, mode, kind, p24, fpcsr, nch;
    volatile uint32_t done, hchunks;
} job_t;
static job_t J __attribute__((aligned(64)));
static volatile uint64_t ctl __attribute__((aligned(64)));    /* seq << 32 | nch << 16 | next chunk */
static uint32_t seq;
static uint32_t last_ticket;
static volatile int mutant = -1;

#if defined(__arm__)
static inline uint32_t csr(void) { uint32_t f; __asm__ volatile("vmrs %0, fpscr" : "=r"(f) :: "memory"); return f; }
static inline void setcsr(uint32_t f) { __asm__ volatile("vmsr fpscr, %0" :: "r"(f) : "memory"); }
#elif defined(__x86_64__) || defined(__i386__)
#include <xmmintrin.h>
static inline uint32_t csr(void) { __asm__ volatile("" ::: "memory"); const uint32_t f = _mm_getcsr(); __asm__ volatile("" ::: "memory"); return f; }
static inline void setcsr(uint32_t f) { __asm__ volatile("" ::: "memory"); _mm_setcsr(f); __asm__ volatile("" ::: "memory"); }
#else
static inline uint32_t csr(void) { return 0; }
static inline void setcsr(uint32_t f) { (void)f; }
#endif
static inline void relax(void) {
#if defined(__arm__) || defined(__aarch64__)
    __asm__ volatile("yield" ::: "memory");
#elif defined(__x86_64__) || defined(__i386__)
    __asm__ volatile("pause" ::: "memory");
#endif
}

static void do_chunk(uint32_t c) {
    const job_t *j = &J;
    const uint32_t b = c * CH, e = b + CH < j->n ? b + CH : j->n;
    const u8 *g = j->g, *m = j->m;
    const int kind = (int)j->kind, p24 = (int)j->p24;
    const uint32_t mode = j->mode, dstb = j->dstb;
    float t[6], w;
    for (uint32_t i = b; i < e; i++) {
        const uint32_t sa = j->src + 0x1Cu * i;
        const uint32_t word = entry(kind, g + sa, m, p24, t, &w);
        store(kind, (u8 *)g + dstb + ((word & 0xFFFFu) << 5), mode, t);
    }
    if (mutant > 0 && c == 1) { u8 *o = (u8 *)g + dstb + ((rd32(g + j->src + 0x1Cu * b + 0x18) & 0xFFFFu) << 5); wr32(o + 4, rd32(o + 4) ^ 0x100u); }   /* host mutant: verify must see it */
}
/* claim the next chunk of sequence sv: its index, or -1 (another sequence / exhausted) */
static inline int claim(uint32_t sv) {
    uint64_t v = __atomic_load_n(&ctl, __ATOMIC_ACQUIRE);
    for (;;) {
        if ((uint32_t)(v >> 32) != sv) return -1;
        const uint32_t next = (uint32_t)v & 0xFFFFu, nch = ((uint32_t)v >> 16) & 0xFFFFu;
        if (next >= nch) return -1;
        if (__atomic_compare_exchange_n(&ctl, &v, v + 1u, 1, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return (int)next;
    }
}
static void helper(void *arg) {
    const uint32_t sv = (uint32_t)(uintptr_t)arg;
    int c = claim(sv), set = 0; uint32_t old = 0;
    while (c >= 0) {
        if (!set) { old = csr(); setcsr(J.fpcsr); set = 1; }   /* main's FP environment (J is stable while a chunk of this sequence is unfinished) */
        do_chunk((uint32_t)c);
        __atomic_fetch_add(&J.hchunks, 1u, __ATOMIC_RELAXED);
        __atomic_fetch_add(&J.done, 1u, __ATOMIC_RELEASE);
        c = claim(sv);
    }
    if (set) setcsr(old);
}

/* ---- stats (main thread only) */
static struct {
    uint32_t calls[2], pc53, posts, nohelper, busy, unsorted, overlap, mainch, helpch;
    uint64_t ent[2];
    uint32_t v_ok, v_bad, v_out_bad, v_skip;
    uint64_t v_ent;
} S;

static int helper_alive(void) { return sa2v_skj_alive_hook ? sa2v_skj_alive_hook() : sa2v_vj_worker_alive(); }
static uint32_t post(void (*fn)(void *), void *arg) { return sa2v_skj_post_hook ? sa2v_skj_post_hook(fn, arg) : sa2v_vj_aux_post(fn, arg); }
static int posted_done(uint32_t t) { return sa2v_skj_done_hook ? sa2v_skj_done_hook(t) : sa2v_vj_aux_done(t); }

/* S2 / S3 checks: entries' slot indices strictly increasing, source / matrix / slots disjoint. 1 = ok */
static int prep(u8 *g, uint32_t src, int32_t n, uint32_t dstb, const u8 *m) {
    if (n <= 0 || n > 65536) return 0;
    const uint8_t *p = g + src + 0x18;
    uint32_t prev = rd32(p) & 0xFFFFu, first = prev;
    for (int32_t i = 1; i < n; i++) {
        p += 0x1C;
        const uint32_t ix = rd32(p) & 0xFFFFu;
        if (ix <= prev) { S.unsorted++; return 0; }
        prev = ix;
    }
    const uint32_t lo = dstb + (first << 5), hi = dstb + (prev << 5) + 0x20u;
    const uint32_t sl = src, sh = src + 0x1Cu * (uint32_t)n, ml = (uint32_t)(m - g), mh = ml + 0x30u;
    if ((sl < hi && sh > lo) || (ml < hi && mh > lo)) { S.overlap++; return 0; }
    return 1;
}

/* the split run; assumes prep() passed */
static void split(int kind, u8 *g, uint32_t src, int32_t n, uint32_t dstb, uint32_t mode, int p24, const u8 *m, sa2v_skj_out *out) {
    const sa2v_vj_hooks *vj = sa2v_vj_hooks_p;
    if (vj) vj->sync();                                    /* S5 (the inline paths waited already) */
    if (mutant < 0) { const char *e = getenv("SA2V_SKJ_MUTANT"); mutant = e ? atoi(e) : 0; }
    const uint32_t nch = ((uint32_t)n + CH - 1u) / CH;
    ++seq; if (!seq) seq = 1;
    J.g = g; J.m = m; J.src = src; J.n = (uint32_t)n; J.dstb = dstb; J.mode = mode; J.kind = (uint32_t)kind; J.p24 = (uint32_t)p24;
    J.fpcsr = csr(); J.nch = nch;
    __atomic_store_n(&J.done, 0u, __ATOMIC_RELAXED); __atomic_store_n(&J.hchunks, 0u, __ATOMIC_RELAXED);
    __atomic_store_n(&ctl, ((uint64_t)seq << 32) | ((uint64_t)nch << 16), __ATOMIC_RELEASE);
    if (!helper_alive()) S.nohelper++;
    else if (last_ticket && !posted_done(last_ticket)) S.busy++;     /* the worker is still behind an earlier job: main does it alone */
    else { const uint32_t t = post(helper, (void *)(uintptr_t)seq); if (t) { last_ticket = t; S.posts++; } else S.nohelper++; }
    uint32_t mine = 0;
    for (int c; (c = claim(seq)) >= 0; ) { do_chunk((uint32_t)c); mine++; __atomic_fetch_add(&J.done, 1u, __ATOMIC_RELEASE); }
    while (__atomic_load_n(&J.done, __ATOMIC_ACQUIRE) < nch) relax();
    S.mainch += mine; S.helpch += __atomic_load_n(&J.hchunks, __ATOMIC_RELAXED);
    S.calls[kind]++; S.ent[kind] += (uint64_t)n; if (!p24) S.pc53++;
#if !defined(__arm__) && !defined(__vita__)
    if (((S.calls[0] + S.calls[1]) & 1023u) == 0) sa2v_skj_dump(NULL);   /* host harness: no finish(): the last line wins */
#endif
    /* the registers' source: the last entry, read only */
    float w;
    out->word = entry(kind, g + src + 0x1Cu * (uint32_t)(n - 1), m, p24, out->t, &w);
    out->w = w;
}

int sa2v_skj_run(int kind, u8 *g, uint32_t src, int32_t n, uint32_t dstb, uint32_t mode, int p24, const u8 *m, sa2v_skj_out *out) {
    if (!helper_alive()) { S.nohelper++; return 0; }
    if (!prep(g, src, n, dstb, m)) return 0;
    split(kind, g, src, n, dstb, mode, p24, m, out);
    return 1;
}

/* ---- verify (skin_job=2) */
static u8 *vpre, *vref; static uint32_t *vidx; static uint32_t vcap, vn;
int sa2v_skj_vbegin(int kind, u8 *g, uint32_t src, int32_t n, uint32_t dstb, uint32_t mode) {
    (void)kind; (void)mode;
    vn = 0;
    if (!helper_alive()) { S.nohelper++; return 0; }
    /* (sortedness is tested below while the old bytes are saved; the source / matrix / slot overlap test runs in vend, where the matrix is known) */
    if (n <= 0 || n > 65536) return 0;
    if ((uint32_t)n > vcap) {
        free(vpre); free(vref); free(vidx);
        vcap = ((uint32_t)n + 1023u) & ~1023u;
        vpre = malloc((size_t)vcap * 32u); vref = malloc((size_t)vcap * 32u); vidx = malloc((size_t)vcap * 4u);
        if (!vpre || !vref || !vidx) { free(vpre); free(vref); free(vidx); vpre = vref = NULL; vidx = NULL; vcap = 0; return 0; }
    }
    uint32_t prev = 0;
    for (int32_t i = 0; i < n; i++) {
        const uint32_t ix = rd32(g + src + 0x1Cu * (uint32_t)i + 0x18) & 0xFFFFu;
        if (i && ix <= prev) { S.v_skip++; return 0; }
        prev = ix;
        vidx[i] = dstb + (ix << 5);
        memcpy(vpre + (size_t)i * 32u, g + vidx[i], 32);
    }
    vn = (uint32_t)n;
    return 1;
}
void sa2v_skj_vend(int kind, u8 *g, uint32_t src, int32_t n, uint32_t dstb, uint32_t mode, int p24, const u8 *m, const sa2v_skj_out *ref) {
    if (!vn || vn != (uint32_t)n) return;
    const uint32_t first = rd32(g + src + 0x18) & 0xFFFFu, last = rd32(g + src + 0x1Cu * (uint32_t)(n - 1) + 0x18) & 0xFFFFu;
    const uint32_t lo = dstb + (first << 5), hi = dstb + (last << 5) + 0x20u;
    const uint32_t sl = src, sh = src + 0x1Cu * (uint32_t)n, ml = (uint32_t)(m - g), mh = ml + 0x30u;
    if ((sl < hi && sh > lo) || (ml < hi && mh > lo)) { S.v_skip++; vn = 0; return; }
    for (uint32_t i = 0; i < vn; i++) memcpy(vref + (size_t)i * 32u, g + vidx[i], 32);       /* the native's result */
    for (uint32_t i = 0; i < vn; i++) memcpy(g + vidx[i], vpre + (size_t)i * 32u, 32);       /* back to the old bytes */
    sa2v_skj_out o;
    split(kind, g, src, n, dstb, mode, p24, m, &o);
    int bad = 0, obad = 0;
    for (uint32_t i = 0; i < vn; i++) if (memcmp(g + vidx[i], vref + (size_t)i * 32u, 32)) bad++;
    const int nt = kind == 0 ? 6 : 3;
    for (int k = 0; k < nt; k++) if (memcmp(&o.t[k], &ref->t[k], 4)) obad = 1;
    if (memcmp(&o.w, &ref->w, 4) || o.word != ref->word) obad = 1;
    S.v_ent += vn;
    if (bad) S.v_bad++; else if (obad) S.v_out_bad++; else S.v_ok++;
    for (uint32_t i = 0; i < vn; i++) memcpy(g + vidx[i], vref + (size_t)i * 32u, 32);       /* the reference stays */
    vn = 0;
}

int sa2v_skj_line(char *b, int cap) {
    if (!S.calls[0] && !S.calls[1] && !S.v_ok && !S.v_bad && !S.v_out_bad && !S.nohelper && !S.unsorted) return 0;
    const uint32_t tot = S.mainch + S.helpch;
    return snprintf(b, (size_t)cap, "SKINJOB mode %d min %d | split ops 2C %u (%llu ent) shadow %u (%llu ent) | chunks main %u helper %u (%.0f%% helper) | PC53 ops %u | helper posts %u, skipped: no helper %u, helper busy %u, unsorted %u, overlap %u | verify ok %u bad slots %u bad out %u skipped %u (%llu ent)",
        sa2v_skin_job, sa2v_skj_min, S.calls[0], (unsigned long long)S.ent[0], S.calls[1], (unsigned long long)S.ent[1], S.mainch, S.helpch, tot ? 100.0 * S.helpch / tot : 0.0, S.pc53,
        S.posts, S.nohelper, S.busy, S.unsorted, S.overlap, S.v_ok, S.v_bad, S.v_out_bad, S.v_skip, (unsigned long long)S.v_ent);
}
void sa2v_skj_dump(void (*sink)(const char *)) {
    char b[640];
    if (!sa2v_skj_line(b, sizeof b)) return;
    if (sink) sink(b); else fprintf(stderr, "%s\n", b);
}
