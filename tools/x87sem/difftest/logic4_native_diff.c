/* Differential test: the native of runtime/native/sa2v_native_logic4.c (0x5DEA20, built as native_5dea20) against the
 * translated guest function (current-pass host object boot_5dea20.sa2v.host.o, SA2V_LIFT_DIR) on random inputs, with
 * the game executable's sections loaded, at the control words the game uses (0x7F PC24, 0x27F PC53).
 * Inputs: the task argument [E+4] and everything it reaches is a random "heap" (each dword a heap pointer, a small
 * integer, zero, a float or random bits), and the globals the function names (absolute addresses in its code, +-40h)
 * are filled the same way, so the function's many state-driven branches are taken at random.
 * The guest space is a 4 GB reservation (any pointer is readable; reads outside the image see zeros); everything past
 * MEM starts read-only: a write there makes its page writable and records it, and those pages are compared too.
 * Compared: all of guest memory [0, MEM), the eight registers, the x87 TOP / ST0, the CW, the host rounding mode, and a
 * log of every call (eight registers, eight stack dwords, a hash of the memory they point to, the CW and the host
 * rounding mode at the call). Callees are recording fakes shared by both sides (eax from the same value mix, ecx/edx
 * scrambled; 0x5DE060 returns a float in ST0; _ftol 0x8287C0 pops ST0 and returns its truncation); 0x77FC30 with
 * _CIsqrt and its CRT helpers are the real translated ones.
 * Runaway cases (a guest loop writing more than PGCAP pages past MEM, or a side running over CASE_S seconds) are
 * aborted on that side (siglongjmp); both sides must abort the same way with the same pages, and the case is then
 * counted as runaway and not compared further (reported; env LOGIC_PGCAP overrides the page cap). Cases where the
 * native writes past 4 GB through a random pointer near 4 GB (host-only basefold difference) are counted, not compared.
 * Label coverage is reported (informational: a quick sanity run, not a full proof).
 * Run: tools/x87sem/difftest/logic4_native_diff.sh [cases per control word] */
#include <fenv.h>
#include <math.h>
#include <setjmp.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include "offsets_host.h"

typedef void *fn_t(void *, uint32_t, void *);
fn_t sub_5dea20, native_5dea20;
volatile uint8_t sa2v_preempt_flag;
volatile uint32_t sa2v_cur_fn;
void sa2v_preempt(void *s) { (void)s; }
void *__remill_function_return(void *s, uint32_t pc, void *m) { (void)s; (void)pc; return m; }
static unsigned jumps;
void *__remill_jump(void *s, uint32_t pc, void *m) { (void)s; fprintf(stderr, "unexpected jump to %08x\n", pc); jumps++; return m; }
void *__remill_function_call(void *s, uint32_t pc, void *m) { (void)s; fprintf(stderr, "unexpected indirect call to %08x\n", pc); jumps++; return m; }

#define MEM 0x03000000u   /* image (to 0x2775000) + heap + stack */
#define HEAP 0x02800000u
#define HEAPN 0x00040000u
#define STK 0x02F00000u

typedef struct { uint32_t va, r[8], st[8], argmem, cw, rm; uint64_t x; } call_rec;
static call_rec logv[2][1024]; static unsigned nlog[2]; static int side;
static uint32_t greg(uint8_t *s, unsigned o) { uint32_t v; memcpy(&v, s + o, 4); return v; }
static void sreg(uint8_t *s, unsigned o, uint32_t v) { memcpy(s + o, &v, 4); }
static int isnanf32(uint32_t u) { return (u & 0x7F800000u) == 0x7F800000u && (u & 0x007FFFFFu); }
static uint32_t canon(uint32_t u) { return isnanf32(u) ? 0x7FC00000u : u; }
static const unsigned RO[8] = {HOST_EAX, HOST_ECX, HOST_EDX, HOST_EBX, HOST_EBP, HOST_ESI, HOST_EDI, HOST_ESP};
static uint32_t mix(uint32_t h) {   /* a value from the input mix, chosen by a hash */
    h ^= h >> 13; h *= 0x5bd1e995u; h ^= h >> 15;
    switch (h % 10) {
    case 0: case 1: case 2: return HEAP + ((h >> 4) % (HEAPN - 0x400)) & ~3u;
    case 3: case 4: return (h >> 8) % 9;
    case 5: return 0;
    case 6: case 7: { float f = (float)((int)((h >> 8) % 4001) - 2000) / 16.0f; uint32_t u; memcpy(&u, &f, 4); return u; }
    case 8: return (h >> 8) & 0x0F0Fu & (0x0101u * (1u + (h >> 28) % 6));   /* sparse flag bytes */
    default: return h * 2654435761u;
    }
}
static int rmode(void) { switch (fegetround()) { case FE_DOWNWARD: return 1; case FE_UPWARD: return 2; case FE_TOWARDZERO: return 3; default: return 0; } }
static uint32_t fake_common(void *state, uint32_t va, uint8_t *g) {
    uint8_t *s = state;
    uint32_t h = va;
    call_rec c; memset(&c, 0, sizeof c);
    c.va = va;
    for (int i = 0; i < 8; i++) { c.r[i] = greg(s, RO[i]); h = h * 31 + c.r[i]; }
    for (int i = 0; i < 8; i++) { memcpy(&c.st[i], g + c.r[7] + 4 * i, 4); c.st[i] = canon(c.st[i]); h = h * 17 + c.st[i]; }
    for (int a = 0; a < 8; a++) if (c.st[a] < MEM - 0x100) for (int i = 0; i < 0x40; i += 4) { uint32_t u; memcpy(&u, g + c.st[a] + i, 4); c.argmem = c.argmem * 31 + canon(u); }
    for (int a = 0; a < 7; a++) if (c.r[a] < MEM - 0x100) for (int i = 0; i < 0x40; i += 4) { uint32_t u; memcpy(&u, g + c.r[a] + i, 4); c.argmem = c.argmem * 37 + canon(u); }
    { uint16_t w; memcpy(&w, s + HOST_FPU_CW, 2); c.cw = w; memcpy(&w, s + HOST_FPU_SW, 2); c.cw |= (uint32_t)(w & 0x3800) << 16; }
    c.rm = (uint32_t)rmode();
    if (nlog[side] < 1024) logv[side][nlog[side]++] = c;
    h ^= h >> 13; h *= 0x5bd1e995u; h ^= h >> 15;
    sreg(s, HOST_ESP, greg(s, HOST_ESP) + 4);   /* the return */
    sreg(s, HOST_EAX, (h >> 27) % 2 ? 0 : (h >> 27) % 4 == 2 ? 1 : mix(h));   /* zero / one often (flag results) */ sreg(s, HOST_ECX, h * 3); sreg(s, HOST_EDX, h * 5);
    return h;
}
static unsigned top(uint8_t *s) { uint16_t w; memcpy(&w, s + HOST_FPU_SW, 2); return (w >> 11) & 7; }
static void settop(uint8_t *s, unsigned t) { uint16_t w; memcpy(&w, s + HOST_FPU_SW, 2); w = (uint16_t)((w & ~0x3800) | (t & 7) << 11); memcpy(s + HOST_FPU_SW, &w, 2); }
static void push87(uint8_t *s, double v) { const unsigned t = (top(s) - 1) & 7; memcpy(s + HOST_ST0 + HOST_ST_STRIDE * t, &v, 8); settop(s, t); }
static double pop87(uint8_t *s) { const unsigned t = top(s); double v; memcpy(&v, s + HOST_ST0 + HOST_ST_STRIDE * t, 8); settop(s, t + 1); return v; }
#define FAKE(v) void *sub_##v(void *s, uint32_t pc, void *m) { (void)pc; fake_common(s, 0x##v, m); return m; }
FAKE(7a89d8) FAKE(426cc0) FAKE(7acde0) FAKE(429710) FAKE(427470) FAKE(4275b0) FAKE(4273b0) FAKE(427040) FAKE(7a597f)
FAKE(5de0b0) FAKE(5de010) FAKE(437590) FAKE(429000) FAKE(427680) FAKE(4274e0) FAKE(6f0410) FAKE(6deec0) FAKE(5ec2b0)
FAKE(5e1300) FAKE(5de950) FAKE(5de8a0) FAKE(5de3d0) FAKE(5de240) FAKE(5ddf00) FAKE(488c80) FAKE(486520) FAKE(47e750)
FAKE(46c730) FAKE(46c020) FAKE(44d2d0) FAKE(82c1b7)
void *sub_5de060(void *s, uint32_t pc, void *m) {   /* returns a float in ST0 */
    (void)pc; const uint32_t h = fake_common(s, 0x5de060, m);
    push87(s, h % 7 == 0 ? 0.0 : (double)(float)((int)(h % 20001) - 10000) / 64.0);
    return m;
}
void *sub_8287c0(void *s, uint32_t pc, void *m) {   /* _ftol: pops ST0, eax = its truncation (SSE2 path) */
    (void)pc; const double x = pop87(s);
    fake_common(s, 0x8287c0, m);
    memcpy(&logv[side][nlog[side] - 1].x, &x, 8);
    sreg(s, HOST_EAX, (x > -2147483649.0 && x < 2147483648.0) ? (uint32_t)(int32_t)x : 0x80000000u);
    return m;
}
static unsigned diverrs[2];
void *__remill_error(void *s, uint32_t pc, void *m) { (void)s; diverrs[side]++; fake_common(s, 0xdead0000u | (pc & 0xFFFF), m); sreg(s, HOST_ESP, greg(s, HOST_ESP) - 4); return m; }
/* host versions of the runtime's x87 hooks (tools/x87sem/runtime/sa2v_fenv_shims.c) */
double __sa2v_round24_wide(double v) {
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
static int fe_from_x86(int x) { return (x & 1 ? FE_INVALID : 0) | (x & 4 ? FE_DIVBYZERO : 0) | (x & 8 ? FE_OVERFLOW : 0) | (x & 16 ? FE_UNDERFLOW : 0) | (x & 32 ? FE_INEXACT : 0); }
static int fe_to_x86(int f) { return (f & FE_INVALID ? 1 : 0) | (f & FE_DIVBYZERO ? 4 : 0) | (f & FE_OVERFLOW ? 8 : 0) | (f & FE_UNDERFLOW ? 16 : 0) | (f & FE_INEXACT ? 32 : 0); }
int sa2_x87_fetestexcept(int x86) { return fe_to_x86(fetestexcept(fe_from_x86(x86))); }
int sa2_x87_feraiseexcept(int x86) { return feraiseexcept(fe_from_x86(x86)); }
int sa2_x87_feclearexcept(int x86) { return feclearexcept(fe_from_x86(x86)); }
static double d_rint_rc(double v, unsigned rc) {
    if (!(fabs(v) < 4503599627370496.0)) return v;
    const double t = trunc(v), frac = v - t;
    double r = t;
    if (frac != 0) {
        switch (rc) {
        case 0: { const double af = fabs(frac); if (af > 0.5 || (af == 0.5 && ((int64_t)t & 1))) r = v < 0 ? t - 1 : t + 1; break; }
        case 1: if (frac < 0) r = t - 1; break;
        case 2: if (frac > 0) r = t + 1; break;
        default: break;
        }
    }
    return r == 0 ? copysign(0.0, v) : r;
}
int32_t sa2_df80_to_i32(double v) { double r = d_rint_rc(v, 3); if (!(r >= -2147483648.0 && r < 2147483648.0)) return INT32_MIN; return (int32_t)r; }
double sa2_df80_rint(double v) { return d_rint_rc(v, (unsigned)rmode()); }
void *__remill_read_memory_f80_dbl(void *m, uint32_t a, uint8_t *out) {
    long double ld = 0; memcpy(&ld, (uint8_t *)m + a, 10);
    double d = (double)ld; memset(out, 0, 16); memcpy(out, &d, 8); return m;
}

/* label coverage (COVX hook; the list comes from the native source) */
static const uint32_t cov_labels[] = {
#include "logic4_cov.h"
};
#define NCOV (sizeof cov_labels / sizeof cov_labels[0])
static uint8_t cov_map[0x1000000];
void logic_cov(uint32_t a) { if (side == 1) cov_map[a & 0xFFFFFF] = 1; }

static uint8_t *g0, *g1, *g2;
static uint8_t s1[4096], s2[4096];
static uint32_t rng = 4242;
static uint32_t rnd(void) { rng = rng * 1664525u + 1013904223u; return rng >> 8; }
static uint32_t rnd32(void) { return (rnd() << 16) ^ rnd(); }
static void put32(uint32_t a, uint32_t v) { memcpy(g1 + a, &v, 4); }
static void reg(unsigned off, uint32_t v) { memcpy(s1 + off, &v, 4); }
/* the globals the function names (absolute addresses in 0x5DEA20's code, .data only; tables indexed from them get
 * their first 40h bytes) */
static const uint32_t GLOB[] = {0x104ff64, 0x109e000, 0x109e030, 0x10d9500, 0x10d9520, 0x10da170, 0x10da188, 0x10da1a0,
    0x10da1b8, 0x145d484, 0x174aff4, 0x1a557fc, 0x1aedcec, 0x1dd92b0, 0x1dea6c4, 0x267053c, 0x2670588, 0x9b9994,
    0xc5f0a4, 0x1dea6c0, 0x1dea6e0, 0x10a7ea8, 0x1de9600};

/* writes past MEM: the page is made writable and recorded (both sides), compared after the case, then zeroed and made
 * read-only again; a fault outside the guest reservation is a real crash */
#define MAXPG 4096
static uint64_t pg[2][MAXPG];   /* offsets: 64-bit (a wrapped access can reach past 4 GB) */ static unsigned npg[2], pgover;
static uint8_t *gbase[2];
#define CASE_S 20
static unsigned pgcap = 256;
static sigjmp_buf jb;
static void on_alrm(int sig) { (void)sig; siglongjmp(jb, 2); }
static void on_segv(int sig, siginfo_t *si, void *u) {
    (void)u;
    uint8_t *a = si->si_addr, *b = gbase[side];
    if (!b || a < b + MEM || a >= b + ((size_t)1 << 32) + 0x10000) {
        fprintf(stderr, "fault outside the guest pages past MEM: side %d addr %p (g1 %p g2 %p)\n", side, (void *)a, (void *)gbase[0], (void *)gbase[1]); signal(sig, SIG_DFL); return; }
    const uint64_t o = (uint64_t)((size_t)(a - b) & ~(size_t)0xFFF);
    if (mprotect(b + o, 0x1000, PROT_READ | PROT_WRITE)) { signal(sig, SIG_DFL); return; }
    if (npg[side] < MAXPG) pg[side][npg[side]++] = o; else pgover = 1;
    if (npg[side] >= pgcap) siglongjmp(jb, 1);   /* runaway: the case is aborted on this side */
}

static uint32_t setup(void) {
    memset(s1, 0, sizeof s1);
    const uint32_t E = STK + 4 * (rnd() % 4);   /* both alignments of the frame (and esp, -8) */
    reg(HOST_ESP, E);
    reg(HOST_EAX, rnd32()); reg(HOST_EBX, rnd32()); reg(HOST_EBP, rnd32()); reg(HOST_ESI, rnd32()); reg(HOST_EDI, rnd32());
    reg(HOST_EDX, rnd32()); reg(HOST_ECX, rnd32());
    for (uint32_t i = 0; i < 0x400; i += 4) put32(E - 0x300 + i, rnd32());
    for (uint32_t i = 0; i < HEAPN; i += 4) put32(HEAP + i, mix(rnd32()));
    const int lean = rnd() % 2;   /* half the cases: mostly zero globals (the image's values), else mixed */
    for (unsigned k = 0; k < sizeof GLOB / sizeof GLOB[0]; k++)
        for (uint32_t i = 0; i < 0x40; i += 4) if (!lean || rnd() % 4 == 0) put32(GLOB[k] - 0x20 + i, mix(rnd32()));
    put32(0x917300, rnd32());   /* the stack cookie */
    put32(E, 0x401000);
    put32(E + 4, HEAP + (rnd() % (HEAPN / 2)) * 4 % (HEAPN - 0x400));
    return 0x5dea20;
}

int main(int argc, char **argv) {
    const unsigned cases = argc > 1 ? (unsigned)atoi(argv[1]) : 300;
    setvbuf(stdout, NULL, _IONBF, 0);
    if (getenv("LOGIC_PGCAP")) pgcap = (unsigned)atoi(getenv("LOGIC_PGCAP"));
    if (pgcap < 1 || pgcap > MAXPG) pgcap = MAXPG;
    const size_t RES = (size_t)1 << 32;
    g0 = calloc(1, MEM);
    g1 = mmap(NULL, RES + 0x10000, PROT_READ, MAP_ANON | MAP_PRIVATE | MAP_NORESERVE, -1, 0);
    g2 = mmap(NULL, RES + 0x10000, PROT_READ, MAP_ANON | MAP_PRIVATE | MAP_NORESERVE, -1, 0);
    if (g1 == MAP_FAILED || g2 == MAP_FAILED || mprotect(g1, MEM, PROT_READ | PROT_WRITE) || mprotect(g2, MEM, PROT_READ | PROT_WRITE)) { perror("mmap"); return 2; }
    {   /* the game executable's sections (constants, tables, initial globals): sonic2app.exe, read only */
        const char *exe = argc > 2 ? argv[2] : "game-files/steam/sonic2app.exe.unpacked.exe";
        FILE *fx = fopen(exe, "rb"); if (!fx) { fprintf(stderr, "cannot open %s\n", exe); return 2; }
        fseek(fx, 0, SEEK_END); const long n = ftell(fx); fseek(fx, 0, SEEK_SET);
        uint8_t *b = malloc((size_t)n); if (fread(b, 1, (size_t)n, fx) != (size_t)n) return 2; fclose(fx);
        uint32_t pe, base; uint16_t ns, opt; memcpy(&pe, b + 0x3C, 4); memcpy(&ns, b + pe + 6, 2); memcpy(&opt, b + pe + 20, 2); memcpy(&base, b + pe + 52, 4);
        for (unsigned i = 0; i < ns; i++) {
            const uint8_t *o = b + pe + 24 + opt + 40 * i; uint32_t vs, va, rs, ro;
            memcpy(&vs, o + 8, 4); memcpy(&va, o + 12, 4); memcpy(&rs, o + 16, 4); memcpy(&ro, o + 20, 4);
            const uint32_t len = rs < vs ? rs : vs;
            if (base + va + len <= MEM) memcpy(g0 + base + va, b + ro, len);
        }
        free(b);
    }
    struct sigaction sa; memset(&sa, 0, sizeof sa); sa.sa_sigaction = on_segv; sa.sa_flags = SA_SIGINFO;
    gbase[0] = g1; gbase[1] = g2;
    sigaction(SIGSEGV, &sa, NULL); sigaction(SIGBUS, &sa, NULL);
    signal(SIGALRM, on_alrm);
    const uint16_t cws[2] = {0x007F, 0x027F};
    int fail = 0; const int trace = getenv("LOGIC_TRACE") != NULL;
    unsigned bad[2] = {0, 0}, runs[2] = {0, 0}, calls = 0, maxcalls = 0, badmark = 0, nfault = 0, runaway = 0, runbad = 0, wrapped = 0;
    for (unsigned c = 0; c < 2 * cases; c++) {
        const int ci = c % 2; const uint16_t cw = cws[ci];
        memcpy(g1, g0, MEM);
        const uint32_t pc = setup();
        memcpy(s1 + HOST_FPU_CW, &cw, 2);
        { const uint16_t sw = (uint16_t)((rnd() % 8) << 11); memcpy(s1 + HOST_FPU_SW, &sw, 2); }
        memcpy(s2, s1, sizeof s1);
        memcpy(g2, g1, MEM);
        nlog[0] = nlog[1] = 0; diverrs[0] = diverrs[1] = 0;
        if (trace) fprintf(stderr, "case %u cw %x: translated\n", c, cw);
        npg[0] = npg[1] = 0;
        volatile int ab0 = 0, ab1 = 0;
        side = 0; sa2v_cur_fn = 0; alarm(CASE_S);
        if (!(ab0 = sigsetjmp(jb, 1))) sub_5dea20(s1, pc, g1);
        alarm(0); fesetround(FE_TONEAREST);
        if (trace) fprintf(stderr, "  native\n");
        side = 1; sa2v_cur_fn = 0; alarm(CASE_S);
        if (!(ab1 = sigsetjmp(jb, 1))) native_5dea20(s2, pc, g2);
        alarm(0);
        if (ab0 || ab1) {   /* runaway: both sides must stop the same way at the same pages; not compared further */
            fesetround(FE_TONEAREST);
            const int same = ab0 == ab1 && npg[0] == npg[1] && !memcmp(pg[0], pg[1], npg[0] * sizeof pg[0][0]);
            runaway++; if (trace) fprintf(stderr, "case %u: runaway (abort %d/%d, pages %u/%u)\n", c, ab0, ab1, npg[0], npg[1]);
            if (!same) { runbad++; fprintf(stderr, "case %u: runaway differs (abort %d/%d, pages %u/%u)\n", c, ab0, ab1, npg[0], npg[1]); }
            for (int q = 0; q < 2; q++) for (unsigned k = 0; k < npg[q]; k++) {
                uint8_t *b = q ? g2 : g1; memset(b + pg[q][k], 0, 0x1000); mprotect(b + pg[q][k], 0x1000, PROT_READ);
            }
            continue;
        }
        {   /* a random pointer near 4 GB: the base-folded native (gp(g, REG) + c, basefold.py) does not wrap mod 2^32 on
             * the host, so it writes past 4 GB where the translated code wraps to low guest memory. Host-only (on the Vita
             * both wrap); counted and not compared when the page lists differ and the native's has a page past 4 GB. */
            int hi = 0; for (unsigned k = 0; k < npg[1]; k++) hi |= pg[1][k] >= ((uint64_t)1 << 32);
            if (hi && (npg[0] != npg[1] || memcmp(pg[0], pg[1], npg[0] * sizeof pg[0][0]))) {
                wrapped++; if (trace) fprintf(stderr, "case %u: wrapped pointer (host-only basefold difference)\n", c);
                for (int q = 0; q < 2; q++) for (unsigned k = 0; k < npg[q]; k++) {
                    uint8_t *b = q ? g2 : g1; memset(b + pg[q][k], 0, 0x1000); mprotect(b + pg[q][k], 0x1000, PROT_READ);
                }
                fesetround(FE_TONEAREST); continue;
            }
        }
        int diff = 0; nfault += npg[0];
        {   /* pages written past MEM: the same pages, the same contents */
            int pd = npg[0] != npg[1] || memcmp(pg[0], pg[1], npg[0] * sizeof pg[0][0]);
            for (unsigned k = 0; k < npg[0] && !pd; k++) pd = memcmp(g1 + pg[0][k], g2 + pg[0][k], 0x1000) != 0;
            if (pd) { diff = 1; fprintf(stderr, "case %u: pages written past MEM differ (%u/%u)\n", c, npg[0], npg[1]); }
            for (int q = 0; q < 2; q++) for (unsigned k = 0; k < npg[q]; k++) {
                uint8_t *b = q ? g2 : g1; memset(b + pg[q][k], 0, 0x1000); mprotect(b + pg[q][k], 0x1000, PROT_READ);
            }
        }
        const int rm2 = rmode(); fesetround(FE_TONEAREST);
        if (sa2v_cur_fn != pc) badmark++;
        if (rm2 != 0) diff = 1;   /* the native leaves the host mode as the translated code does (round to nearest) */
        uint32_t firstdiff = 0; int nd = 0;
        if (memcmp(g1, g2, MEM)) for (uint32_t o = 0; o < MEM; o += 4) {
            uint32_t a, b; memcpy(&a, g1 + o, 4); memcpy(&b, g2 + o, 4);
            if (a != b) { if (!nd++) firstdiff = o; diff = 1; }
        }
        for (int i = 0; i < 8; i++) if (memcmp(s1 + RO[i], s2 + RO[i], 4)) diff = 1;
        if (memcmp(s1 + HOST_FPU_CW, s2 + HOST_FPU_CW, 2)) diff = 1;
        {   uint16_t w1, w2; memcpy(&w1, s1 + HOST_FPU_SW, 2); memcpy(&w2, s2 + HOST_FPU_SW, 2);
            if ((w1 ^ w2) & 0x3800) diff = 1; }
        if (nlog[0] != nlog[1] || memcmp(logv[0], logv[1], nlog[0] * sizeof(call_rec))) diff = 1;
        calls += nlog[0]; if (nlog[0] > maxcalls) maxcalls = nlog[0];
        runs[ci]++;
        if (diff && bad[ci]++ < 4) {
            fprintf(stderr, "cw %04x case %u differs (calls %u/%u, rm %d):", cw, c, nlog[0], nlog[1], rm2);
            for (int i = 0; i < 8; i++) { uint32_t a = greg(s1, RO[i]), b = greg(s2, RO[i]); if (a != b) fprintf(stderr, " reg%d %08x/%08x", i, a, b); }
            if (nd) fprintf(stderr, " %d memory dwords differ, first [%08x] %08x/%08x", nd, firstdiff, greg(g1, firstdiff), greg(g2, firstdiff));
            for (unsigned q = 0; q < nlog[0] && q < nlog[1]; q++) if (memcmp(&logv[0][q], &logv[1][q], sizeof(call_rec))) { fprintf(stderr, " first differing call #%u (%x/%x)", q, logv[0][q].va, logv[1][q].va); break; }
            fprintf(stderr, "\n");
        }
    }
    printf("0x5DEA20: PC24 %u cases, %u differ; PC53 %u cases, %u differ; %u pages written past the image "
           "(compared); %u calls logged (max %u in a case); sa2v_cur_fn wrong after %u\n",
           runs[0], bad[0], runs[1], bad[1], nfault, calls, maxcalls, badmark);
    printf("runaway cases (aborted, not compared): %u, %u of them inconsistent; wrapped-pointer cases (host-only, not "
           "compared): %u\n", runaway, runbad, wrapped);
    if (bad[0] || bad[1] || badmark || jumps || pgover || runbad) fail = 1;
    unsigned hit = 0;
    for (unsigned i = 0; i < NCOV; i++) hit += cov_map[cov_labels[i] & 0xFFFFFF];
    printf("label coverage (informational): %u of %u labels reached\n", hit, (unsigned)NCOV);
    if (getenv("LOGIC_COV")) for (unsigned i = 0; i < NCOV; i++) if (!cov_map[cov_labels[i] & 0xFFFFFF]) fprintf(stderr, "label 0x%x never reached\n", cov_labels[i]);
    printf(fail ? "FAIL\n" : "PASS\n");
    return fail;
}
