/* hunter helper (2026-10-30): HOST-ONLY call-tree timer (never in the Vita build). tools/hunter/build_tree.sh links every
 * translated function reachable from the roots renamed osp_X with a wrapper sub_X -> hm_tree(idx, osp_X, ...).
 * While a root (idx < hm_nroot) is on this thread's stack, each wrapped call is timed (rdtsc); self = inclusive minus
 * the timed children; time is attributed to the outermost root on the stack. Window: root 0's calls HM_START..HM_START+HM_N
 * (env, default 300 / 1500); then TREE lines (per root: inclusive per root call; per function: self and inclusive per
 * root call, calls per root call, share of the root's inclusive time). Game state is never read or written. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <x86intrin.h>
/* hunt (2026-10-31): HM_DELTA=1 records each wrapped function's x87 stack delta (TOP in the state's status word before minus
 * after, = values left minus values taken) for the x86c calls.json; DELTA lines at exit. */
static uint32_t dcnt[8192][8];
typedef void *(*osp_fn)(void *, uint32_t, void *);
extern const int hm_nfn, hm_nroot; extern const uint32_t hm_va[]; extern const uint8_t hm_nat[];
#define MAXF 8192
#define MAXF_D 8192
#define MAXR 8
static uint64_t self_t[MAXR][MAXF], incl_t[MAXR][MAXF], ncall[MAXR][MAXF], rcalls[MAXR], rincl[MAXR];
static uint64_t root0_calls, start_n = 300, win_n = 1500; static int on, done, inited;
static uint64_t tsc0, ns0;
static __thread int depth, root_of, onst[MAXF], fstk[256]; static __thread uint64_t child[256];
#define EH 65536
static uint32_t ekey[EH]; static uint64_t ecnt[EH], etim[EH];
static void edge(int a, int b, uint64_t dt) { uint32_t k = ((uint32_t)a << 16 | (uint32_t)b) + 1u, h = (k * 2654435761u) & (EH - 1); while (ekey[h] && ekey[h] != k) h = (h + 1) & (EH - 1); ekey[h] = k; ecnt[h]++; etim[h] += dt; }
static uint64_t nsnow(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000000000ull + t.tv_nsec; }
static void report(void) {
    if (done) return; done = 1;
    for (int i = 0; i < hm_nfn; i++) { int any = 0; for (int d = 0; d < 8; d++) any |= dcnt[i][d] != 0; if (!any) continue;
        fprintf(stderr, "DELTA %06x %s", hm_va[i], hm_nat[i] ? "NAT" : "x86"); for (int d = 0; d < 8; d++) if (dcnt[i][d]) fprintf(stderr, " %d:%u", d > 4 ? d - 8 : d, dcnt[i][d]); fprintf(stderr, "\n"); }
    const double tpus = (double)(__rdtsc() - tsc0) / ((nsnow() - ns0) / 1000.0);
    fprintf(stderr, "TREE window root0 calls %llu (from %llu), tsc %.1f ticks/us\n", (unsigned long long)rcalls[0], (unsigned long long)start_n, tpus);
    for (int r = 0; r < hm_nroot && r < MAXR; r++) {
        const double rc = rcalls[r] ? (double)rcalls[r] : 1.0, tot = rincl[r] ? (double)rincl[r] : 1.0;
        fprintf(stderr, "TREE root %06x calls %llu incl %.2f us/call\n", hm_va[r], (unsigned long long)rcalls[r], rincl[r] / tpus / rc);
        int idx[MAXF], n = 0; for (int i = 0; i < hm_nfn; i++) if (ncall[r][i]) idx[n++] = i;
        for (int a = 0; a < n; a++) for (int b = a + 1; b < n; b++) if (self_t[r][idx[b]] > self_t[r][idx[a]]) { int t = idx[a]; idx[a] = idx[b]; idx[b] = t; }
        for (int k = 0; k < n && k < (getenv("HM_ROWS") ? atoi(getenv("HM_ROWS")) : 60); k++) {
            const int i = idx[k];
            fprintf(stderr, "TREE %06x fn %06x %s self %7.2f us/call (%5.1f%%) incl %7.2f us/call (%5.1f%%) calls %8.2f/call %6.3f us/fncall\n",
                    hm_va[r], hm_va[i], hm_nat[i] ? "NAT" : "x86", self_t[r][i] / tpus / rc, 100.0 * self_t[r][i] / tot, incl_t[r][i] / tpus / rc,
                    100.0 * incl_t[r][i] / tot, ncall[r][i] / rc, self_t[r][i] / tpus / ncall[r][i]);
        }
    }
    { const double rc = rcalls[0] ? (double)rcalls[0] : 1.0; const double mn = getenv("HM_EDGE_MIN") ? atof(getenv("HM_EDGE_MIN")) : 2.0;
      for (int h = 0; h < EH; h++) if (ekey[h]) { const uint32_t k = ekey[h] - 1u; const double us = etim[h] / tpus / rc;
        if (us >= mn) fprintf(stderr, "EDGE %06x -> %06x %s calls %9.2f/root0call incl %8.2f us/root0call\n", hm_va[k >> 16], hm_va[k & 0xffff], hm_nat[k & 0xffff] ? "NAT" : "x86", ecnt[h] / rc, us); } }
}
__attribute__((destructor)) static void at_end(void) { report(); }
void *hm_tree(int i, osp_fn fn, void *s, uint32_t pc, void *g) {
    if (!inited) { inited = 1; if (getenv("HM_START")) start_n = strtoull(getenv("HM_START"), 0, 10); if (getenv("HM_N")) win_n = strtoull(getenv("HM_N"), 0, 10); tsc0 = __rdtsc(); ns0 = nsnow(); }
    if (i == 0 && depth == 0) {   /* window on root 0's calls */
        root0_calls++;
        if (root0_calls == start_n + 1) on = 1;
        if (root0_calls == start_n + win_n + 1) { on = 0; report(); }
    }
    static long trva = -1; static int trn; if (trva < 0) trva = getenv("HM_TRACE") ? strtol(getenv("HM_TRACE"), 0, 16) : 0;
    if (trva && hm_va[i] == (uint32_t)trva && trn < 400) {   /* HM_TRACE=va: registers and the words at EAX / ECX at each call */
        trn++; uint32_t r[8]; memcpy(&r[0], (char *)s + HOST_EAX, 4); memcpy(&r[1], (char *)s + HOST_ECX, 4); memcpy(&r[2], (char *)s + HOST_EDX, 4);
        memcpy(&r[3], (char *)s + HOST_EBX, 4); memcpy(&r[4], (char *)s + HOST_ESP, 4); memcpy(&r[5], (char *)s + HOST_ESI, 4); memcpy(&r[6], (char *)s + HOST_EDI, 4); memcpy(&r[7], (char *)s + HOST_EBP, 4);
        fprintf(stderr, "HMTRACE %06x #%d eax %08x ecx %08x edx %08x ebx %08x esp %08x esi %08x edi %08x ebp %08x |", (unsigned)trva, trn, r[0], r[1], r[2], r[3], r[4], r[5], r[6], r[7]);
        for (int k = 0; k < 6; k++) { uint32_t w; memcpy(&w, (char *)g + r[0] + 4 * k, 4); fprintf(stderr, " %08x", w); } fprintf(stderr, " | ret %08x\n", *(uint32_t *)((char *)g + r[4])); }
    static int dmode = -1; if (dmode < 0) dmode = getenv("HM_DELTA") != NULL;
    if (dmode) { if (done) return fn(s, pc, g); uint16_t a, b; memcpy(&a, (char *)s + HOST_FPU_SW, 2); void *ret = fn(s, pc, g); memcpy(&b, (char *)s + HOST_FPU_SW, 2);
        dcnt[i][(((a >> 11) & 7) - ((b >> 11) & 7)) & 7]++; return ret; }
    static int flat = -1; if (flat < 0) flat = getenv("HM_FLAT") != NULL;
    if (flat) {   /* HM_FLAT=1: every wrapped function timed at any depth (inclusive, outermost occurrence), root 0 = the window */
        if (!on || done) return fn(s, pc, g);
        if (onst[i]++) { void *ret = fn(s, pc, g); onst[i]--; ncall[0][i]++; return ret; }
        const uint64_t t0 = __rdtsc(); void *ret = fn(s, pc, g); const uint64_t dt = __rdtsc() - t0;
        onst[i]--; ncall[0][i]++; incl_t[0][i] += dt; self_t[0][i] += dt; if (i == 0) { rcalls[0]++; rincl[0] += dt; }
        return ret;
    }
    if (!on || done || (depth == 0 && i >= hm_nroot) || depth >= 255) return fn(s, pc, g);
    if (depth == 0) root_of = i;
    const int r = root_of;
    child[depth + 1] = 0; fstk[depth] = i; depth++; onst[i]++;
    const uint64_t t0 = __rdtsc(); void *ret = fn(s, pc, g); const uint64_t dt = __rdtsc() - t0;
    onst[i]--; depth--;
    self_t[r][i] += dt - child[depth + 1]; ncall[r][i]++;
    if (!onst[i]) incl_t[r][i] += dt;   /* outermost occurrence only (recursion) */
    if (depth) { child[depth] += dt; edge(fstk[depth - 1], i, dt); } else { rcalls[r]++; rincl[r] += dt; }
    return ret;
}
