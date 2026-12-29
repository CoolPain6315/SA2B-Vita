/* Differential test: the native of runtime/native/sa2v_native_chao.c (built as native_56f5c0) against the translated
 * guest function (host object boot_56f5c0.sa2v.host.o, SA2V_LIFT_DIR) on random Chao node trees, with the game
 * executable's sections loaded, at the control words the game uses (0x7F PC24, 0x27F PC53). Compared: the guest memory
 * regions each case names (the stack frames of the whole recursion included), all eight registers, the x87 TOP and CW,
 * the host rounding mode, and a log of every call (eight registers, eight stack dwords, a hash of the memory they point
 * to, the x87 TOP). The thirteen callees are recording fakes shared by both sides (EAX/ECX/EDX from a hash of the call,
 * as a real callee may clobber them); the recursion is real: the native calls itself, the translated code itself.
 * Label coverage: every COVX label of the native must be reached.
 * Run: tools/x87sem/difftest/chao_native_diff.sh [cases per control word] */
#include <fenv.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "offsets_host.h"

typedef void *fn_t(void *, uint32_t, void *);
fn_t sub_56f5c0, native_56f5c0, sub_56faf5, sub_56fb07;
extern int sa2v_chao_nat, sa2v_chao_nat3, sa2v_chao_prof; extern uint32_t sa2v_chao_nat_st[8];
volatile uint8_t sa2v_preempt_flag;
volatile uint32_t sa2v_cur_fn;
void sa2v_preempt(void *s) { (void)s; }
void *__remill_function_return(void *s, uint32_t pc, void *m) { (void)s; (void)pc; return m; }
static unsigned jumps;
/* the translated code leaves through __remill_jump at the switch 0x56FAEE; the game's glue then runs the label's own
 * translated function (build/sa2v-vita/table.c maps 0x56FAF5 / 0x56FB07 to sub_56faf5 / sub_56fb07), as here */
void *__remill_jump(void *s, uint32_t pc, void *m) {
    if (pc == 0x56faf5u) return sub_56faf5(s, pc, m);
    if (pc == 0x56fb07u) return sub_56fb07(s, pc, m);
    fprintf(stderr, "unexpected jump to %08x\n", pc); jumps++; return m;
}
void *__remill_function_call(void *s, uint32_t pc, void *m) { (void)s; fprintf(stderr, "unexpected indirect call to %08x\n", pc); jumps++; return m; }
void *__remill_error(void *s, uint32_t pc, void *m) { (void)s; fprintf(stderr, "unexpected error at %08x\n", pc); jumps++; return m; }

#define MEM (48u << 20)
#define NLOG 512

typedef struct { uint32_t va, r[8], st[8], argmem; } call_rec;
static call_rec logv[2][NLOG]; static unsigned nlog[2]; static int side;
static uint32_t greg(uint8_t *s, unsigned o) { uint32_t v; memcpy(&v, s + o, 4); return v; }
static void sreg(uint8_t *s, unsigned o, uint32_t v) { memcpy(s + o, &v, 4); }
static int isnanf32(uint32_t u) { return (u & 0x7F800000u) == 0x7F800000u && (u & 0x007FFFFFu); }
static uint32_t canon(uint32_t u) { return isnanf32(u) ? 0x7FC00000u : u; }
static const unsigned RO[8] = {HOST_EAX, HOST_ECX, HOST_EDX, HOST_EBX, HOST_EBP, HOST_ESI, HOST_EDI, HOST_ESP};
static void *fake(void *state, uint32_t va, uint8_t *g) {
    uint8_t *s = state;
    uint32_t h = va;
    call_rec c; memset(&c, 0, sizeof c);
    c.va = va;
    for (int i = 0; i < 8; i++) { c.r[i] = greg(s, RO[i]); h = h * 31 + c.r[i]; }
    for (int i = 0; i < 8; i++) { memcpy(&c.st[i], g + c.r[7] + 4 * i, 4); c.st[i] = canon(c.st[i]); h = h * 17 + c.st[i]; }
    for (int a = 0; a < 7; a++) if (c.r[a] < MEM - 0x100) for (int i = 0; i < 0x40; i += 4) { uint32_t u; memcpy(&u, g + c.r[a] + i, 4); c.argmem = c.argmem * 37 + canon(u); }
    { uint16_t sw; memcpy(&sw, s + HOST_FPU_SW, 2); c.argmem = c.argmem * 41 + ((sw >> 11) & 7); }   /* x87 TOP at the call */
    if (nlog[side] < NLOG) logv[side][nlog[side]++] = c;
    h ^= h >> 13; h *= 0x5bd1e995u; h ^= h >> 15;
    sreg(s, HOST_EAX, h); sreg(s, HOST_ECX, h * 3); sreg(s, HOST_EDX, h * 7);   /* caller-saved registers clobbered */
    sreg(s, HOST_ESP, greg(s, HOST_ESP) + 4);
    return g;
}
#define FAKE(v) void *sub_##v(void *s, uint32_t pc, void *m) { (void)pc; return fake(s, 0x##v, m); }
FAKE(56ef80) FAKE(56f180) FAKE(426cc0) FAKE(426e40) FAKE(429000) FAKE(429710) FAKE(42f770) FAKE(77fe10)
FAKE(780280) FAKE(7806f0) FAKE(782700) FAKE(782760) FAKE(427470) FAKE(42aab0) FAKE(4273b0)
void *real_56f180(void *s, uint32_t pc, void *m) { return fake(s, 0x56f180, m); }
void *real_56ea30(void *s, uint32_t pc, void *m) { (void)s; (void)pc; (void)m; abort(); }
void *real_780280(void *s, uint32_t pc, void *m) { return fake(s, 0x780280, m); }
void *sa2v_cur_stub_dummy;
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
void *__remill_read_memory_f80_dbl(void *m, uint32_t a, uint8_t *out) {
    long double ld = 0; memcpy(&ld, (uint8_t *)m + a, 10);
    double d = (double)ld; memset(out, 0, 16); memcpy(out, &d, 8); return m;
}

static const uint32_t cov_labels[] = {
#include "chao_cov.h"
};
#define NCOV (sizeof cov_labels / sizeof cov_labels[0])
static uint8_t cov_map[0x1000000];
void logic_cov(uint32_t a) { if (side == 1) cov_map[a & 0xFFFFFF] = 1; }

static double now_s(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return ts.tv_sec + ts.tv_nsec * 1e-9; }
static double tt[2];
static uint8_t *g1, *g2;
static uint8_t s1[4096], s2[4096];
static uint32_t rng = 5656;
static uint32_t rnd(void) { rng = rng * 1664525u + 1013904223u; return rng >> 8; }
static uint32_t rnd32(void) { return (rnd() << 16) ^ rnd(); }
static void put32(uint32_t a, uint32_t v) { memcpy(g1 + a, &v, 4); memcpy(g2 + a, &v, 4); }
static void put16(uint32_t a, uint16_t v) { memcpy(g1 + a, &v, 2); memcpy(g2 + a, &v, 2); }
static void reg(unsigned off, uint32_t v) { memcpy(s1 + off, &v, 4); memcpy(s2 + off, &v, 4); }
static struct { uint32_t a, n; } rg[16]; static int nrg;
static void region(uint32_t a, uint32_t n) { rg[nrg].a = a; rg[nrg].n = n; nrg++; }
static void fill_random(uint32_t a, uint32_t n) { for (uint32_t i = 0; i < n; i += 4) put32(a + i, rnd32()); }
static float fr(float lo, float hi) { return lo + (hi - lo) * (float)(rnd() & 0xFFFFF) / 1048575.0f; }
static void putf(uint32_t a, float v) { uint32_t u; memcpy(&u, &v, 4); put32(a, u); }
static float odd_float(void) {
    uint32_t u;
    switch (rnd() % 6) {
    case 0: u = 0x7F800001u | (rnd() & 0x3FFFFF); break;
    case 1: u = 0xFFC00000u | rnd(); break;
    case 2: u = rnd() & 1 ? 0x7F800000u : 0xFF800000u; break;
    case 3: u = rnd() % 0x00800000u | (rnd() & 1) << 31; break;
    case 4: u = (rnd() & 1) << 31; break;
    default: u = rnd() & 1 ? 0x7E000000u + rnd() % 0x01000000u : 0x01000000u + rnd() % 0x00800000u; break;
    }
    float f; memcpy(&f, &u, 4); return f;
}
static float mo(float v) { return rnd() % 40 == 0 ? odd_float() : v; }
static void vec(uint32_t a, int n, float r) { for (int i = 0; i < n; i++) putf(a + 4 * i, mo(fr(-r, r))); }

/* guest layout of a case */
#define STK   0x00F00000u   /* ESP at entry (+0..0xC) */
#define OBJ   0x00860000u   /* arg 1: the Chao task; [+34h] -> data D, [D+0A0h] flags (20h, 1000h) */
#define NODES 0x00870000u   /* node i at NODES + 0x100 * i: +4 model, +2Ch child, +30h sibling, +50h.. spring */
#define MODEL 0x00880000u   /* model i at MODEL + 0x40 * i: +24h count, +28h/+2Ch/+30h/+34h vertex arrays */
#define VERT  0x00890000u   /* vertex arrays, 0x1000 per model */
#define MSTK  0x008A0000u   /* matrix stack ([0x1A557FC] top, limits [0x267053C] / [0x2670588]) */
#define WORK  0x01DBD900u   /* 0x1DBD920 matrix, 0x1DBD960 vertex workspace (stride 0Ch) */
#define MAXN  12
static unsigned nn;
static uint32_t make_node(int depth, unsigned *nm) {
    if (nn >= MAXN) return 0;
    const uint32_t N = NODES + 0x100u * nn++;
    fill_random(N, 0x100);
    if (rnd() % 4) {   /* a model block with vertices */
        const unsigned m = (*nm)++;
        const uint32_t M = MODEL + 0x40u * m, V = VERT + 0x1000u * m;
        const uint32_t cnt = rnd() % 8 == 0 ? 0 : 1 + rnd() % (rnd() % 4 ? 6 : 16);
        fill_random(M, 0x40);
        put32(M + 0x24, cnt); put32(M + 0x28, V); put32(M + 0x2c, V + 0x200); put32(M + 0x30, V + 0x400); put32(M + 0x34, V + 0x600);
        /* value style: 0 plain, 1 zeros, 2 scaled by 2^k (tiny / huge: underflow, overflow), 3 overlapping arrays, 4 big differences (clamps) */
        const unsigned sty = rnd() % 3 ? 0 : 1 + rnd() % 4;
        for (uint32_t i = 0; i < cnt; i++) {
            vec(V + 0x18 * i, 6, 20.0f); vec(V + 0x200 + 0xc * i, 3, 20.0f); vec(V + 0x400 + 0xc * i, 3, 2.0f);
            vec(V + 0x600 + 0x18 * i, 4, 2.0f); putf(V + 0x600 + 0x18 * i + 0x10, mo(fr(0.0f, 1.0f))); putf(V + 0x600 + 0x18 * i + 0x14, mo(fr(0.0f, 1.0f)));
            if (sty == 1) for (int j = 0; j < 6; j++) { if (rnd() % 2) putf(V + 0x18 * i + 4 * j, rnd() % 2 ? 0.0f : -0.0f); if (rnd() % 2) putf(V + 0x600 + 0x18 * i + 4 * j, rnd() % 2 ? 0.0f : -0.0f); if (rnd() % 3 == 0) putf(V + 0x200 + 0xc * (i % 4) + 4 * (j % 3), 0.0f); }
            if (sty == 2) { const int k = (int)(rnd() % 121) - 60; for (int j = 0; j < 6; j++) { uint32_t a = V + 0x600 + 0x18 * i + 4 * j; float f; memcpy(&f, g1 + a, 4); if (rnd() % 2) putf(a, ldexpf(f, k)); } for (int j = 0; j < 6; j++) { uint32_t a = V + 0x18 * i + 4 * j; float f; memcpy(&f, g1 + a, 4); if (rnd() % 2) putf(a, ldexpf(f, k)); } }
            if (sty == 4) vec(V + 0x200 + 0xc * i, 3, 1.0e6f);
        }
        if (sty == 3) { switch (rnd() % 4) { case 0: put32(M + 0x30, V + 0x18 * (rnd() % 3) + 4 * (rnd() % 6)); break; case 1: put32(M + 0x34, V + 0x18 * (rnd() % 3) + 4 * (rnd() % 6)); break; case 2: put32(M + 0x2c, V + 0x600 + 0x18 * (rnd() % 3)); break; default: put32(M + 0x28, V + 0x600 + 0x4 * (rnd() % 12)); } }
        put32(N + 4, M);
    } else put32(N + 4, 0);
    vec(N + 0x50, 6, 2.0f);                                       /* +50h..64h: rest / velocity */
    for (int i = 0; i < 3; i++) putf(N + 0x80 + 4 * i, mo(fr(0.0f, 1.0f)));
    put32(N + 0x8c, rnd() % 3 ? 0 : rnd32());
    put32(N + 0x90, rnd() % 2 ? 0 : rnd32());
    put32(N + 0x94, rnd() % 6 ? 0 : rnd32());
    put32(N + 0x98, rnd() % 6 ? 0 : rnd32());
    putf(N + 0xa0, mo(fr(-0.2f, 1.2f)));
    put32(N + 0xa4, rnd() % 2 ? 0 : rnd32());
    put32(N + 0xc4, rnd() % 4 ? 0x00865000u + 0x40u * (rnd() % 8) : 0);
    put32(N + 0x2c, depth < 3 && rnd() % 2 ? make_node(depth + 1, nm) : 0);
    put32(N + 0x30, rnd() % 3 == 0 ? make_node(depth, nm) : 0);
    return N;
}

static uint32_t setup(void) {
    nrg = 0; nn = 0;
    memset(s1, 0, sizeof s1);
    const uint32_t E = STK + 4 * (rnd() % 4);
    reg(HOST_ESP, E);
    reg(HOST_EAX, rnd32()); reg(HOST_EBX, rnd32()); reg(HOST_EBP, rnd32()); reg(HOST_ESI, rnd32()); reg(HOST_EDI, rnd32());
    reg(HOST_EDX, rnd32()); reg(HOST_ECX, rnd32());
    fill_random(E - 0x1000, 0x1010);
    fill_random(OBJ, 0x200); fill_random(0x00865000u, 0x200); fill_random(WORK, 0x200);
    fill_random(MSTK, 0x30 * 16);
    put32(OBJ + 0x34, OBJ + 0x100);
    put32(OBJ + 0x100 + 0xa0, (rnd() % 4 ? 0x20u : 0) | (rnd() % 4 ? 0x1000u : 0) | (rnd32() & ~0x1020u));
    put32(0x01A557FCu, MSTK + 0x30u * (rnd() % 4));
    put32(0x0267053Cu, MSTK + (rnd() % 8 == 0 ? 0x30u * 3 : 0));
    put32(0x02670588u, MSTK + 0x30u * (rnd() % 8 == 0 ? 2 + rnd() % 4 : 15));
    put16(0x01AED2D4u, (uint16_t)(rnd() % 4 ? 12 + rnd() % 12 : rnd()));
    unsigned nm = 0;
    const uint32_t root = make_node(0, &nm);
    put32(E, 0x401000); put32(E + 4, OBJ); put32(E + 8, root);
    region(E - 0x1000, 0x1010); region(OBJ, 0x200); region(NODES, 0x100 * MAXN); region(MODEL, 0x40 * MAXN);
    region(VERT, 0x1000 * MAXN); region(MSTK, 0x30 * 16); region(WORK, 0x200);
    region(0x01A557FCu, 4); region(0x01AED2D4u, 4); region(0x0267053Cu, 4); region(0x02670588u, 4);
    return 0x56f5c0;
}

int main(int argc, char **argv) {
    const unsigned cases = argc > 1 ? (unsigned)atoi(argv[1]) : 2000;
    sa2v_chao_nat = argc > 3 ? atoi(argv[3]) : 0;
    if (getenv("NAT3")) sa2v_chao_nat3 = atoi(getenv("NAT3"));   /* bit 8 = prefetch */
    if (getenv("CHAOPROF")) sa2v_chao_prof = atoi(getenv("CHAOPROF"));
    setvbuf(stdout, NULL, _IONBF, 0);
    alarm(300);
    g1 = calloc(1, MEM); g2 = calloc(1, MEM);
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
            if (base + va + len <= MEM) { memcpy(g1 + base + va, b + ro, len); memcpy(g2 + base + va, b + ro, len); }
        }
        free(b);
    }
    const uint16_t cws[2] = {0x007F, 0x027F};
    int fail = 0;
    unsigned bad[2] = {0, 0}, runs[2] = {0, 0}, calls = 0, maxcalls = 0, badmark = 0, nanonly = 0, overflow = 0;
    for (unsigned c = 0; c < 2 * cases; c++) {
        const int ci = c % 2; const uint16_t cw = cws[ci];
        const uint32_t pc = setup();
        memcpy(s1 + HOST_FPU_CW, &cw, 2);
        { const uint16_t sw = (uint16_t)((rnd() % 8) << 11); memcpy(s1 + HOST_FPU_SW, &sw, 2); }   /* any x87 TOP */
        memcpy(s2, s1, sizeof s1);
        nlog[0] = nlog[1] = 0;
        const double t0 = now_s();
        side = 0; sa2v_cur_fn = 0; sub_56f5c0(s1, pc, g1);
        const double t1 = now_s();
        side = 1; sa2v_cur_fn = 0; native_56f5c0(s2, pc, g2);
        tt[0] += t1 - t0; tt[1] += now_s() - t1;
        (void)badmark;   /* the last mark is the last callee's (or a recursion's) here, on both sides */
        int diff = 0;
        for (int r = 0; r < nrg; r++) if (memcmp(g1 + rg[r].a, g2 + rg[r].a, rg[r].n))
            for (uint32_t o = 0; o + 4 <= rg[r].n; o += 4) {
                const uint32_t a = greg(g1, rg[r].a + o), b = greg(g2, rg[r].a + o);
                if (a == b) continue;
                if (isnanf32(a) && isnanf32(b)) nanonly++; else diff = 1;
            }
        for (int i = 0; i < 8; i++) if (memcmp(s1 + RO[i], s2 + RO[i], 4)) diff = 1;
        if (memcmp(s1 + HOST_FPU_CW, s2 + HOST_FPU_CW, 2)) diff = 1;
        {
            uint16_t w1, w2; memcpy(&w1, s1 + HOST_FPU_SW, 2); memcpy(&w2, s2 + HOST_FPU_SW, 2);
            if ((w1 ^ w2) & 0x3800) diff = 1;
        }
        if (fegetround() != FE_TONEAREST) { diff = 1; fesetround(FE_TONEAREST); }
        if (nlog[0] != nlog[1] || memcmp(logv[0], logv[1], nlog[0] * sizeof(call_rec))) diff = 1;
        if (nlog[0] >= NLOG) overflow++;
        calls += nlog[0]; if (nlog[0] > maxcalls) maxcalls = nlog[0];
        runs[ci]++;
        if (diff && bad[ci]++ < 3) {
            fprintf(stderr, "0x56F5C0 cw %04x case %u differs (calls %u/%u):", cw, c, nlog[0], nlog[1]);
            for (int i = 0; i < 8; i++) { uint32_t a = greg(s1, RO[i]), b = greg(s2, RO[i]); if (a != b) fprintf(stderr, " reg%d %08x/%08x", i, a, b); }
            for (int r = 0; r < nrg; r++) for (uint32_t o = 0; o + 4 <= rg[r].n; o += 4)
                if (memcmp(g1 + rg[r].a + o, g2 + rg[r].a + o, 4)) { fprintf(stderr, " [%08x] %08x/%08x", rg[r].a + o, greg(g1, rg[r].a + o), greg(g2, rg[r].a + o)); break; }
            fprintf(stderr, "\n");
        }
        for (int r = 0; r < nrg; r++) memcpy(g2 + rg[r].a, g1 + rg[r].a, rg[r].n);
    }
    printf("host time (relative only; both sides call the same fakes): translated %.3f s, native %.3f s\n", tt[0], tt[1]);
    printf("0x56F5C0 Chao node tree: PC24 %u cases, %u differ; PC53 %u cases, %u differ; %u calls logged (max %u in a case, "
           "%u cases over the log); NaN-only dwords %u\n", runs[0], bad[0], runs[1], bad[1], calls, maxcalls, overflow, nanonly);
    if (bad[0] || bad[1]) fail = 1;
    printf("chao_nat=%d stats: loops %u fast-complete %u partial %u declined %u verify-ok %u verify-MISMATCH %u verts-fast %u skipped %u\n", sa2v_chao_nat, sa2v_chao_nat_st[0], sa2v_chao_nat_st[1], sa2v_chao_nat_st[2], sa2v_chao_nat_st[3], sa2v_chao_nat_st[4], sa2v_chao_nat_st[5], sa2v_chao_nat_st[6], sa2v_chao_nat_st[7]);
    if (sa2v_chao_nat_st[5]) fail = 1;
    unsigned miss = 0;
    for (unsigned i = 0; i < NCOV; i++) if (!cov_map[cov_labels[i] & 0xFFFFFF] && miss++ < 50) fprintf(stderr, "label 0x%x never reached\n", cov_labels[i]);
    printf("label coverage: %u of %u labels reached\n", (unsigned)(NCOV - miss), (unsigned)NCOV);
    if ((miss && sa2v_chao_nat != 1) || jumps) fail = 1;
    printf(fail ? "FAIL\n" : "PASS\n");
    return fail;
}
