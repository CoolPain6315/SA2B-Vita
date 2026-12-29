/* xlu_flush_native_diff.c: difftest of runtime/native/sa2v_xlu_flush.c (native 0x493A90, the depth-sorted draw-queue
 * flush; Phase 2 2b, helper H-F 2026-10-28) vs the translated code (build/x87sem/lift/boot_493a90.sa2v.host.o).
 * Driver: xlu_flush_native_diff.sh (also runs the mutants, each of which must FAIL).
 *
 * Each case builds a random queue (0..16 entries of every kind the flush dispatches: GC model 0x42B5A0, deformed models
 * 0x494890 / 0x494980, queued functions with and without the matrix push, queued task displays with and without
 * children, fog / light flags), random sort keys (ties and NaNs included: the sort must keep the guest's order for
 * them), random matrix-stack limits (push refused / pop refused), then runs the translated body on one guest image and
 * the native on a copy. Every callee is a recording fake shared by both sides (registers, 4 stack dwords, a hash of
 * 100h bytes behind each stack argument, the x87 TOP): the native must call them in the same order with the same frame.
 * Compared: the call logs, the queue array, the touched globals, the matrix stack, the frame, all registers, the x87
 * TOP. Exit 0 = 0 differences at PC24 and PC53, the sampler mark right and every reachable label reached. */
#include <fenv.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "offsets_host.h"
#include <time.h>
static uint64_t ns_now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000000000u + (uint64_t)t.tv_nsec; }
static uint64_t t_tr, t_na;   /* host time of each side (fakes included; informational) */

typedef void *fn_t(void *, uint32_t, void *);
fn_t sub_493a90, native_493a90;
volatile uint8_t sa2v_preempt_flag;
volatile uint32_t sa2v_cur_fn;
void sa2v_preempt(void *s) { (void)s; }
void *__remill_function_return(void *s, uint32_t pc, void *m) { (void)s; (void)pc; return m; }
void *__remill_error(void *s, uint32_t pc, void *m) { (void)s; (void)pc; abort(); return m; }
double __sa2v_round24_wide(double v) {   /* the runtime's version (tools/x87sem/runtime/sa2v_x87_rt.c) */
    double a = v < 0 ? -v : v;
    if (!(a - a == 0) || a == 0) return v;
    double scale = 1;
    for (int i = 0; i < 9 && a >= 0x1p126; i++) { v *= 0x1p-128; a *= 0x1p-128; scale *= 0x1p128; }
    for (int i = 0; i < 9 && a < 0x1p-125; i++) { v *= 0x1p128; a *= 0x1p128; scale *= 0x1p-128; }
    if (!(a >= 0x1p-125 && a < 0x1p126)) return v * scale;
    return (double)(float)v * scale;
}
int sa2_x87_fesetround(int x86) {
    switch (x86) {
    case 0x000: return fesetround(FE_TONEAREST);
    case 0x400: return fesetround(FE_DOWNWARD);
    case 0x800: return fesetround(FE_UPWARD);
    case 0xC00: return fesetround(FE_TOWARDZERO);
    default: return -1;
    }
}
/* label coverage of the native (COVX hook) */
#include "xlu_cov.h"
static unsigned covd[sizeof cov_labels / sizeof cov_labels[0]];
static int cheap;   /* timing pass: the fakes only return, no coverage search */
void xlu_cov(unsigned a) { if (cheap) return; for (unsigned i = 0; i < sizeof cov_labels / sizeof cov_labels[0]; i++) if (cov_labels[i] == a) { covd[i]++; return; } }
/* unreachable with any valid entry pointer: `lea esi, [ebp + 0Ch]; test esi, esi` is zero only for ebp = FFFFFFF4h */
static const unsigned cov_dead[] = {0x493c0e, 0x493ceb};

#define MEM (48u << 20)
static uint8_t *g1, *g2;
static uint8_t s1[4096], s2[4096];
static int side;
static uint32_t greg(const uint8_t *s, unsigned o) { uint32_t v; memcpy(&v, s + o, 4); return v; }
static void sreg(uint8_t *s, unsigned o, uint32_t v) { memcpy(s + o, &v, 4); }

/* recording fakes (cdecl `ret`; EAX/ECX/EDX = a hash of what they saw) */
typedef struct { uint32_t va, r[8], st[4], argmem, top; } call_rec;
#define NLOG 512
static call_rec logv[2][NLOG]; static unsigned nlog[2];
static uint32_t fake(void *state, uint32_t va, uint8_t *g) {
    uint8_t *s = state;
    if (cheap) { sreg(s, HOST_ESP, greg(s, HOST_ESP) + 4); return 0; }
    const unsigned o[8] = {HOST_EAX, HOST_ECX, HOST_EDX, HOST_EBX, HOST_EBP, HOST_ESI, HOST_EDI, HOST_ESP};
    uint32_t h = va;
    call_rec c; memset(&c, 0, sizeof c);
    c.va = va;
    for (int i = 0; i < 8; i++) { c.r[i] = greg(s, o[i]); h = h * 31 + c.r[i]; }
    for (int i = 0; i < 4; i++) { memcpy(&c.st[i], g + c.r[7] + 4 * i, 4); h = h * 17 + c.st[i]; }
    for (int a = 1; a < 4; a++) if (c.st[a] < MEM - 0x100) for (int i = 0; i < 0x100; i += 4) {
        uint32_t v; memcpy(&v, g + c.st[a] + i, 4); c.argmem = c.argmem * 31 + v;
    }
    { uint16_t w; memcpy(&w, s + HOST_FPU_SW, 2); c.top = (w >> 11) & 7; }
    if (nlog[side] < NLOG) logv[side][nlog[side]++] = c;
    sreg(s, HOST_ESP, greg(s, HOST_ESP) + 4);
    sreg(s, HOST_EAX, h ^ 0x1234); sreg(s, HOST_ECX, h * 3); sreg(s, HOST_EDX, h * 5);
    return h;
}
void *__remill_function_call(void *s, uint32_t pc, void *m) { fake(s, pc, m); return m; }
#define FAKE(va) void *sub_##va(void *s, uint32_t pc, void *m) { (void)pc; fake(s, 0x##va, m); return m; }
FAKE(487060) FAKE(420510) FAKE(493a50) FAKE(42b5a0) FAKE(494890) FAKE(494980) FAKE(426e40) FAKE(495eb0) FAKE(496270) FAKE(41b1f0)

static uint32_t rng = 4242;
static uint32_t rnd(void) { rng = rng * 1664525u + 1013904223u; return rng >> 8; }
static uint32_t rnd32(void) { return (rnd() << 16) ^ rnd(); }
static float fr(float lo, float hi) { return lo + (hi - lo) * (float)(rnd() & 0xFFFFF) / 1048575.0f; }
static void put32(uint32_t a, uint32_t v) { memcpy(g1 + a, &v, 4); memcpy(g2 + a, &v, 4); }
static void put16(uint32_t a, uint32_t v) { const uint16_t w = (uint16_t)v; memcpy(g1 + a, &w, 2); memcpy(g2 + a, &w, 2); }
static void put8(uint32_t a, uint32_t v) { g1[a] = g2[a] = (uint8_t)v; }
static void putf(uint32_t a, float v) { uint32_t u; memcpy(&u, &v, 4); put32(a, u); }
static void reg(unsigned off, uint32_t v) { memcpy(s1 + off, &v, 4); memcpy(s2 + off, &v, 4); }
static void fill_floats(uint32_t a, uint32_t n, float lo, float hi) { for (uint32_t i = 0; i < n; i += 4) putf(a + i, fr(lo, hi)); }
static void fill_random(uint32_t a, uint32_t n) { for (uint32_t i = 0; i < n; i += 4) put32(a + i, rnd32()); }

#define NRG 32
static struct { uint32_t a, n; } rg[NRG]; static int nrg;
static void region(uint32_t a, uint32_t n) { if (nrg < NRG) { rg[nrg].a = a; rg[nrg].n = n; nrg++; } }

static const uint32_t ENT = 0x00900000u, QA = 0x00A00000u, MS = 0x00B00000u, PS = 0x00B80000u, MODEL = 0x00C00000u,
                      TASK = 0x00C80000u, E0 = 0x00F00000u;
static unsigned kinds[8], nents, nties, nnan;
static void setup(void) {
    nrg = 0;
    memset(s1, 0, sizeof s1);
    const uint32_t E = E0 - 4 * (rnd() % 4);           /* the `and esp, -8` frame: both alignments */
    reg(HOST_ESP, E); put32(E, 0x00470200u);
    reg(HOST_EAX, rnd32()); reg(HOST_EBX, rnd32()); reg(HOST_ECX, rnd32()); reg(HOST_EDX, rnd32());
    reg(HOST_EBP, rnd32()); reg(HOST_ESI, rnd32()); reg(HOST_EDI, rnd32());
    fill_random(E - 0x200, 0x210);
    /* queue */
    const uint32_t n = rnd() % 8 == 0 ? rnd() % 2 : rnd() % 17;
    nents += n;
    put32(0x01A5A3C8u, QA); put32(0x01A5A3CCu, n);
    const uint32_t perm = rnd();
    for (uint32_t i = 0; i < 20; i++) put32(QA + 4 * i, ENT + 0x80 * ((i + perm) % 20));
    float keys[4] = {fr(-500.0f, 500.0f), fr(-500.0f, 500.0f), fr(-500.0f, 500.0f), fr(-500.0f, 500.0f)};
    for (uint32_t i = 0; i < 20; i++) {
        const uint32_t e = ENT + 0x80 * i;
        fill_random(e, 0x80);
        const unsigned kk = rnd() % 16;
        if (kk == 0) { putf(e, keys[rnd() % 4]); nties++; }                  /* equal keys */
        else if (kk == 1) { put32(e, rnd() & 1 ? 0x7FC00000u : 0xFFC00001u); nnan++; }   /* unordered */
        else putf(e, fr(-1000.0f, 1000.0f));
        fill_floats(e + 0x0C, 0x30, -10.0f, 10.0f);
        const unsigned k = rnd() % 8;
        put8(e + 0x70, rnd() & 3);
        put32(e + 0x5C, rnd32());
        if (k < 3) {           /* queued model: +8 = 0; +68h = -1 (GC model or 0x494980) or a deformed index */
            kinds[k]++;
            put32(e + 0x04, MODEL + 0x40 * i); put32(e + 0x08, 0);
            put32(e + 0x68, k == 2 ? rnd() % 5 : 0xFFFFFFFFu);
            put16(e + 0x6C, k == 1 ? (rnd() & 1 ? rnd() % 9 : 0) : 0); put16(e + 0x6E, k == 1 ? rnd() % 9 + 1 : 0);
        } else if (k < 5) {    /* queued function with the matrix push (+68h != 0) */
            kinds[3]++;
            put32(e + 0x04, 0x00D00000u + 16 * i); put32(e + 0x08, 0x00D80000u + 16 * i); put32(e + 0x68, 1 + rnd() % 3);
        } else if (k < 7) {    /* plain queued function (+68h = 0, +4 != 0) */
            kinds[4]++;
            put32(e + 0x04, 0x00D40000u + 16 * i); put32(e + 0x08, 0x00D80000u + 16 * i); put32(e + 0x68, 0);
        } else {               /* queued task display (+68h = 0, +4 = 0): [task+20h](task), children through 0x493A50 */
            kinds[5]++;
            const uint32_t t = TASK + 0x40 * i;
            fill_random(t, 0x40);
            put32(e + 0x04, 0); put32(e + 0x08, t); put32(e + 0x68, 0);
            put32(t + 0x20, 0x00D60000u + 16 * i); put32(t + 0x0C, rnd() & 1 ? 0 : TASK + 0x800);
        }
        fill_floats(MODEL + 0x40 * i, 0x40, -50.0f, 50.0f);
    }
    /* matrix stack: current [1A557FCh], limit [2670588h] (push refused above it), base [267053Ch] (pop refused below) */
    const uint32_t cur = MS + 0x30 * (2 + rnd() % 4);
    put32(0x01A557FCu, cur);
    fill_floats(MS, 0x30 * 24, -5.0f, 5.0f);
    put32(0x02670588u, rnd() % 6 ? cur + 0x30 * (rnd() % 12) : cur);
    put32(0x0267053Cu, rnd() % 6 ? MS : cur + 0x30);
    put32(0x02670544u, PS); fill_random(PS, 0x40);
    /* fog: flag byte, the disable word, the fog parameters */
    put8(0x025EFFCCu, rnd() & 1); put32(0x01A55808u, rnd() % 4 == 0); put32(0x019341C0u, rnd32());
    putf(0x019341C4u, fr(0.0f, 2000.0f)); putf(0x019341C8u, fr(0.0f, 4000.0f)); put32(0x0193411Cu, rnd32());
    /* light: matrix, counters and flags */
    fill_floats(0x01DDA380u, 0x30, -2.0f, 2.0f);
    put16(0x01A5A3F0u, rnd() % 3 ? rnd() % 4 : 0xFFFF);
    put32(0x025F02D8u, rnd32()); put32(0x01A5582Cu, rnd32()); put32(0x01A55828u, rnd32());
    put32(0x01AF1960u, rnd32()); put8(0x01934757u, rnd()); put8(0x01934758u, rnd());
    region(QA, 4 * 20); region(0x01A5A3C8u, 8); region(0x01A5A3F0u, 4); region(0x01A557FCu, 4); region(MS, 0x30 * 24);
    region(PS, 0x40); region(0x025EFFCCu, 4); region(0x01A55808u, 4); region(0x025F02D8u, 4); region(0x01A55828u, 8);
    region(0x01AF1960u, 4); region(0x01934754u, 8); region(E - 0x200, 0x210); region(ENT, 0x80 * 20);
}
static int is_snan32(uint32_t v) { return (v & 0x7FC00000u) == 0x7F800000u && (v & 0x003FFFFFu); }

int main(int argc, char **argv) {
    const unsigned cases = argc > 1 ? (unsigned)atoi(argv[1]) : 3000;
    extern int sa2v_xlu_flush; sa2v_xlu_flush = 1;
    g1 = calloc(1, MEM); g2 = calloc(1, MEM);
    const uint16_t cws[3] = {0x007F, 0x027F, 0x037F};
    unsigned bad[3] = {0, 0, 0}, runs[3] = {0, 0, 0}, calls = 0, badmark = 0, nanonly = 0, snan_only = 0;
    for (unsigned c = 0; c < 3 * cases; c++) {
        const int ci = c % 3; const uint16_t cw = cws[ci];
        setup();
        memcpy(s1 + HOST_FPU_CW, &cw, 2);
        { const uint16_t sw = (uint16_t)((rnd() % 8) << 11); memcpy(s1 + HOST_FPU_SW, &sw, 2); }
        memcpy(s2, s1, sizeof s1);
        nlog[0] = nlog[1] = 0;
        { const uint64_t t0_ = ns_now(); side = 0; sub_493a90(s1, 0x493a90, g1); t_tr += ns_now() - t0_; }
        { const uint64_t t0_ = ns_now(); side = 1; sa2v_cur_fn = 0; native_493a90(s2, 0x493a90, g2); t_na += ns_now() - t0_; }
        if (sa2v_cur_fn != 0x493a90u) badmark++;
        int diff = 0;
        for (int r = 0; r < nrg; r++) if (memcmp(g1 + rg[r].a, g2 + rg[r].a, rg[r].n))
            for (uint32_t o = 0; o + 4 <= rg[r].n; o += 4) {
                uint32_t x, y; memcpy(&x, g1 + rg[r].a + o, 4); memcpy(&y, g2 + rg[r].a + o, 4);
                if (x == y) continue;
                if ((x & 0x7FC00000u) == 0x7FC00000u && (y & 0x7FC00000u) == 0x7FC00000u) nanonly++;
                else if ((x ^ y) == 0x00400000u && (is_snan32(x) || is_snan32(y))) snan_only++;
                else diff = 1;
            }
        const unsigned regs[8] = {HOST_ESP, HOST_EAX, HOST_ECX, HOST_EDX, HOST_EBX, HOST_ESI, HOST_EDI, HOST_EBP};
        for (int i = 0; i < 8; i++) if (greg(s1, regs[i]) != greg(s2, regs[i])) diff = 1;
        { uint16_t w1, w2; memcpy(&w1, s1 + HOST_FPU_SW, 2); memcpy(&w2, s2 + HOST_FPU_SW, 2); if ((w1 ^ w2) & 0x3800) diff = 1; }
        if (nlog[0] != nlog[1] || memcmp(logv[0], logv[1], nlog[0] * sizeof(call_rec))) diff = 1;
        calls += nlog[0];
        runs[ci]++;
        if (diff && bad[ci]++ < 3 && ci < 2) {
            fprintf(stderr, "0x493A90 cw %04x case %u differs: calls %u/%u", cw, c, nlog[0], nlog[1]);
            for (unsigned i = 0; i < nlog[0] && i < nlog[1]; i++) if (memcmp(&logv[0][i], &logv[1][i], sizeof(call_rec))) { fprintf(stderr, " first call diff #%u va %x/%x", i, logv[0][i].va, logv[1][i].va); break; }
            for (int i = 0; i < 8; i++) if (greg(s1, regs[i]) != greg(s2, regs[i])) fprintf(stderr, " reg%d %08x/%08x", i, greg(s1, regs[i]), greg(s2, regs[i]));
            for (int r = 0; r < nrg; r++) for (uint32_t o = 0; o < rg[r].n; o += 4)
                if (memcmp(g1 + rg[r].a + o, g2 + rg[r].a + o, 4)) { fprintf(stderr, " [%08x] %08x/%08x", rg[r].a + o, greg(g1 + rg[r].a, o), greg(g2 + rg[r].a, o)); break; }
            fprintf(stderr, "\n");
        }
    }
    unsigned miss = 0, nl = (unsigned)(sizeof cov_labels / sizeof cov_labels[0]);
    for (unsigned i = 0; i < nl; i++) if (!covd[i]) {
        int dead = 0; for (unsigned k = 0; k < sizeof cov_dead / sizeof cov_dead[0]; k++) if (cov_dead[k] == cov_labels[i]) dead = 1;
        if (!dead) { if (miss < 8) fprintf(stderr, "0x493A90 label %#x never reached\n", cov_labels[i]); miss++; }
    }
    printf("0x493A90 draw-queue flush: PC24 %u cases, %u differ; PC53 %u cases, %u differ; PC64 %u cases, %u differ (informational); "
           "%u callee calls compared; queued entries %u (kinds set up: GC model %u, 0x494980 %u, 0x494890 %u, fn+matrix %u, fn %u, task %u; tied keys %u, NaN keys %u); "
           "NaN-payload-only dwords %u; sNaN quiet-bit-only dwords %u; sa2v_cur_fn wrong after %u; labels reached %u of %u (%u unreachable)\n",
           runs[0], bad[0], runs[1], bad[1], runs[2], bad[2], calls, nents, kinds[0], kinds[1], kinds[2], kinds[3], kinds[4], kinds[5],
           nties, nnan, nanonly, snan_only, badmark, nl - miss - (unsigned)(sizeof cov_dead / sizeof cov_dead[0]), nl,
           (unsigned)(sizeof cov_dead / sizeof cov_dead[0]));
    printf("host time (informational, recording fakes included): translated %.2f us, native %.2f us per flush\n", t_tr / 1e3 / (3.0 * cases), t_na / 1e3 / (3.0 * cases));
    /* timing pass with fakes that only return (the flush's own code + its call bridging), the two sides in alternating
     * order; each side 5 runs per case on the same input (the sort leaves the array sorted after the first run: runs 2-5
     * time the sorted case, as the game's next frame mostly is) */
    cheap = 1; t_tr = t_na = 0; uint64_t n_q = 0;
    for (unsigned c = 0; c < cases; c++) {
        setup();
        const uint16_t cw = 0x007F; memcpy(s1 + HOST_FPU_CW, &cw, 2); memcpy(s2, s1, sizeof s1);
        uint32_t cnt; memcpy(&cnt, g1 + 0x01A5A3CCu, 4); n_q += cnt;
        uint8_t st1[4096], st2[4096]; memcpy(st1, s1, sizeof st1); memcpy(st2, s2, sizeof st2);
        for (int k = 0; k < 10; k++) {
            const int tr_side = (k + (int)c) & 1;
            memcpy(g1 + 0x01A5A3CCu, &cnt, 4); memcpy(g2 + 0x01A5A3CCu, &cnt, 4);
            memcpy(s1, st1, sizeof st1); memcpy(s2, st2, sizeof st2);
            const uint64_t t0 = ns_now();
            if (tr_side) sub_493a90(s1, 0x493a90, g1); else native_493a90(s2, 0x493a90, g2);
            const uint64_t dt = ns_now() - t0;
            if (tr_side) t_tr += dt; else t_na += dt;
        }
    }
    printf("host time, cheap fakes (the flush's own code + call bridging; PC24; %.1f entries per flush): translated %.2f us, native %.2f us per flush\n",
           (double)n_q / cases, t_tr / 1e3 / (5.0 * cases), t_na / 1e3 / (5.0 * cases));
    return (bad[0] || bad[1] || badmark || miss || !calls) ? 1 : 0;
}
