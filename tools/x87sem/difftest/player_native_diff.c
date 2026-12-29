/* Differential test: the natives of runtime/native/sa2v_native_player.c (built with their definitions renamed native_X)
 * against the translated guest functions (host objects boot_X.sa2v.host.o, SA2V_LIFT_DIR) on pointer-safe random
 * inputs, with the game executable's sections loaded, at the control words the game uses (0x7F PC24, 0x27F PC53).
 *
 * Inputs (generic, no per-function structure model): a 1 MB arena of random dwords that are forward pointers into the
 * arena, small integers, floats (odd floats in 1 of 5 cases) or plain random bits; the registers and the stack
 * arguments point into it or hold small values; every absolute memory operand of the set (build/x87sem/x86c/player/
 * player_globals.h, writable sections only) is poked the same way; the guest memory is a full 4 GB mapping, so a read
 * through any dword is defined (zeros outside the image and the arena) on both sides. Compared after each call: all
 * eight registers, the x87 CW and status word, the state's x87 flag bytes, the live x87 values (the ST0 result of
 * the ST-out functions and the caller's values below), the host rounding mode, the arena, the stack and every
 * writable section of the image, and a log of every call that reached a fake (registers, 8 stack dwords, a hash of
 * what the stack arguments point to, ST0). Callees outside the set are recording fakes shared by both sides (EAX/ECX/
 * EDX from a hash of the call); indirect calls reach the same fake through __remill_function_call; callees inside the
 * set run as their translated objects on both sides; _CIsqrt 0x8290A0 runs translated on the translated side and on the
 * native's direct path (sa2v_native_sqrt.h) on the other, both producing the guest's stack writes.
 * Not covered: writes through pointers outside the compared ranges (plain random bits used as an address: both sides
 * write the same place, it is just not compared), and branches the random data never reaches (label coverage is
 * printed; it does not fail the test).
 * Run: tools/x87sem/difftest/player_native_diff.sh [cases per function and control word] */
#include <fenv.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/mman.h>
#include "offsets_host.h"

typedef void *fn_t(void *, uint32_t, void *);
#define NF 11
static const uint32_t FVA[NF] = {0x71eaa0, 0x42c730, 0x42c3f0, 0x427750, 0x781a20, 0x781b10, 0x784b50, 0x42d340, 0x725c70, 0x77f3a0, 0x77fc30};
static const int DOUT[NF] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1};
static const char *NAME[NF] = {"0x71EAA0 Sonic node callback", "0x42C730 material decode", "0x42C3F0 material chunk (+0x41F4E0)",
    "0x427750 matrix multiply", "0x781A20 motion node matrix", "0x781B10 motion keys", "0x784B50 motion helper",
    "0x42D340 chunk draw set-up", "0x725C70 display helper", "0x77F3A0 vector length (ST0 out)", "0x77FC30 vector helper (ST0 out)"};
fn_t sub_71eaa0, sub_42c730, sub_42c3f0, sub_427750, sub_781a20, sub_781b10, sub_784b50, sub_42d340, sub_725c70, sub_77f3a0, sub_77fc30;
fn_t native_71eaa0, native_42c730, native_42c3f0, native_427750, native_781a20, native_781b10, native_784b50, native_42d340, native_725c70, native_77f3a0, native_77fc30;
fn_t sub_41f4e0;
static fn_t *const TR[NF] = {sub_71eaa0, sub_42c730, sub_42c3f0, sub_427750, sub_781a20, sub_781b10, sub_784b50, sub_42d340, sub_725c70, sub_77f3a0, sub_77fc30};
static fn_t *const NA[NF] = {native_71eaa0, native_42c730, native_42c3f0, native_427750, native_781a20, native_781b10, native_784b50, native_42d340, native_725c70, native_77f3a0, native_77fc30};

volatile uint8_t sa2v_preempt_flag;
volatile uint32_t sa2v_cur_fn;
void sa2v_preempt(void *s) { (void)s; }
void *__remill_function_return(void *s, uint32_t pc, void *m) { (void)s; (void)pc; return m; }
static unsigned jumps;
/* 0x42C3F0 ends in a tail jump to 0x41F4E0: the translated object leaves through __remill_missing_block, the glue
 * continues in the translated 0x41F4E0 (the native has it inlined from the appended listing) */
void *__remill_missing_block(void *s, uint32_t pc, void *m) {
    if (pc == 0x41f4e0u) return sub_41f4e0(s, pc, m);
    fprintf(stderr, "unexpected missing block %08x\n", pc); jumps++; return m;
}
void *__remill_jump(void *s, uint32_t pc, void *m) { return __remill_missing_block(s, pc, m); }
void *__remill_error(void *s, uint32_t pc, void *m) { (void)s; fprintf(stderr, "unexpected error at %08x\n", pc); jumps++; return m; }

#define MEM ((size_t)1 << 32)
#define GUARD ((size_t)16 << 20)
#define NLOG 1024
typedef struct { uint32_t va, r[8], st[8], argmem; uint64_t st0; } call_rec;
static call_rec logv[2][NLOG]; static unsigned nlog[2]; static int side;
static uint32_t greg(const uint8_t *s, unsigned o) { uint32_t v; memcpy(&v, s + o, 4); return v; }
static void sreg(uint8_t *s, unsigned o, uint32_t v) { memcpy(s + o, &v, 4); }
static int isnanf32(uint32_t u) { return (u & 0x7F800000u) == 0x7F800000u && (u & 0x007FFFFFu); }
static uint32_t canon(uint32_t u) { return isnanf32(u) ? 0x7FC00000u : u; }
static unsigned x87_top(const uint8_t *s) { uint16_t w; memcpy(&w, s + HOST_FPU_SW, 2); return (w >> 11) & 7; }
static const unsigned RO[8] = {HOST_EAX, HOST_ECX, HOST_EDX, HOST_EBX, HOST_EBP, HOST_ESI, HOST_EDI, HOST_ESP};
static uint32_t fake_common(void *state, uint32_t va, uint8_t *g) {
    uint8_t *s = state;
    uint32_t h = va;
    if (nlog[side] < NLOG) {
        call_rec *c = &logv[side][nlog[side]++];
        memset(c, 0, sizeof *c);
        c->va = va;
        for (int i = 0; i < 8; i++) { c->r[i] = greg(s, RO[i]); h = h * 31 + c->r[i]; }
        for (int i = 0; i < 8; i++) { memcpy(&c->st[i], g + (uint32_t)(c->r[7] + 4 * i), 4); c->st[i] = canon(c->st[i]); h = h * 17 + c->st[i]; }
        /* 4-aligned windows only, so a NaN-payload-only difference canonicalises (the current translator stores an sNaN
         * copied by fld/fstp unquieted, the x87 and the older objects quiet it: 0x781B10 fuzz, 2026-10-27) */
        for (int a = 1; a < 8; a++) if (!(c->st[a] & 3u)) for (int i = 0; i < 0x40; i += 4) { uint32_t u; memcpy(&u, g + (uint32_t)(c->st[a] + i), 4); c->argmem = c->argmem * 31 + canon(u); }
        double d; memcpy(&d, s + HOST_ST0 + HOST_ST_STRIDE * x87_top(s), 8); if (d != d) d = NAN;
        memcpy(&c->st0, &d, 8); h ^= (uint32_t)(c->st0 ^ (c->st0 >> 32));
    } else nlog[side]++;
    h ^= h >> 13; h *= 0x5bd1e995u; h ^= h >> 15;
    sreg(s, HOST_ESP, greg(s, HOST_ESP) + 4);
    sreg(s, HOST_EAX, h ^ 0x1234); sreg(s, HOST_ECX, h * 3); sreg(s, HOST_EDX, h * 5);
    return h;
}
void *__remill_function_call(void *s, uint32_t pc, void *m) { fake_common(s, pc, m); return m; }
#define FAKE(va) void *sub_##va(void *s, uint32_t pc, void *m) { (void)pc; fake_common(s, 0x##va, m); return m; }
FAKE(41ae60) FAKE(41b1f0) FAKE(41f620) FAKE(4241e0) FAKE(424350) FAKE(426ba0) FAKE(426bf0) FAKE(426cc0) FAKE(426e40)
FAKE(4273b0) FAKE(427470) FAKE(4274e0) FAKE(4275b0) FAKE(427680) FAKE(427970) FAKE(42da00) FAKE(42db70) FAKE(45a2e0)
FAKE(82c1b7)   /* the CRT's math error handler (_CIsqrt's error path) */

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
#include "player_cov.h"
};
#define NCOV (sizeof cov_labels / sizeof cov_labels[0])
static uint8_t cov_map[0x1000000];
void player_cov(uint32_t a) { if (side == 1) cov_map[a & 0xFFFFFF] = 1; }
static const uint32_t globals[] = {
#include "player_globals.h"
};
#define NGLOB (sizeof globals / sizeof globals[0])

static uint8_t *g1, *g2;
static uint8_t s1[4096], s2[4096];
static uint32_t rng = 7272;
static uint32_t rnd(void) { rng = rng * 1664525u + 1013904223u; return rng >> 8; }
static uint32_t rnd32(void) { uint32_t v = (rnd() << 16) ^ rnd(); return v < 0xF0000000u ? v : v - 0x20000000u; }
static float fr(float lo, float hi) { return lo + (hi - lo) * (float)(rnd() & 0xFFFFF) / 1048575.0f; }
static void put32(uint32_t a, uint32_t v) { memcpy(g1 + a, &v, 4); memcpy(g2 + a, &v, 4); }
static void putf(uint32_t a, float v) { uint32_t u; memcpy(&u, &v, 4); put32(a, u); }
static void reg(unsigned off, uint32_t v) { memcpy(s1 + off, &v, 4); }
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
static int oddcase;
static uint32_t fbits(float lo, float hi) { float f = oddcase && rnd() % 8 == 0 ? odd_float() : fr(lo, hi); uint32_t u; memcpy(&u, &f, 4); return u; }

/* guest layout */
#define ARENA 0x00A00000u
#define ASIZE 0x00100000u
#define STK   0x00F00000u
static uint32_t ptr_any(void) { return ARENA + 4u * (rnd() % ((ASIZE - 0x2000u) / 4u)); }
static uint32_t small_int(void) { return rnd() % 256; }
/* a pointer-safe random dword for the arena cell at a: forward pointers only (walks over linked cells terminate) */
static uint32_t cell(uint32_t a) {
    switch (rnd() % 8) {
    case 0: case 1: { uint32_t p = a + 4u + 4u * (rnd() % 0x1000u); return p < ARENA + ASIZE - 0x1000u ? p : small_int(); }
    case 2: return small_int();
    case 3: return rnd32();
    default: return fbits(-100.0f, 100.0f);
    }
}
static uint32_t value_any(void) {   /* for registers, arguments and globals */
    switch (rnd() % 8) {
    case 0: case 1: case 2: return ptr_any();
    case 3: { const uint32_t p = ptr_any(); put32(p, 1u); return p; }   /* -> a cell holding 1 (flag / list-walk tests) */
    case 4: case 5: return small_int();
    default: return fbits(-100.0f, 100.0f);
    }
}
typedef struct { uint32_t a, n; } range_t;
static range_t cmp_rg[32]; static int ncmp;
static void add_range(uint32_t a, uint32_t n) { if (ncmp < 32) { cmp_rg[ncmp].a = a; cmp_rg[ncmp].n = n; ncmp++; } }
static int writable(uint32_t a) { for (int r = 2; r < ncmp; r++) if (a >= cmp_rg[r].a && a + 4 <= cmp_rg[r].a + cmp_rg[r].n) return 1; return 0; }

static int ref_slots;
static uint32_t setup(int f) {
    oddcase = rnd() % 5 == 0;
    memset(s1, 0, sizeof s1);
    const uint32_t E = STK + 4u * (rnd() % 4);
    reg(HOST_ESP, E); put32(E, 0x401000u);
    for (uint32_t a = ARENA; a < ARENA + ASIZE; a += 4) put32(a, cell(a));
    for (int i = 0; i < 7; i++) reg(RO[i], value_any());
    reg(HOST_DSBASE - 16, 0x00B00000u);
    for (uint32_t a = E - 0x800u; a < E; a += 4) put32(a, rnd32());
    for (uint32_t a = E + 4u; a < E + 0x100u; a += 4) put32(a, value_any());
    for (unsigned i = 0; i < NGLOB; i++) if (writable(globals[i])) { put32(globals[i], value_any()); put32(globals[i] + 4u, value_any()); }
    (void)f;
    /* x87: a random TOP with random values in every slot; the caller may keep up to 2 values */
    const unsigned top = rnd() % 8; ref_slots = rnd() % 3;
    uint16_t sw = (uint16_t)((rnd() & 0x47FF & ~0x3800) | top << 11); memcpy(s1 + HOST_FPU_SW, &sw, 2);
    for (int i = 0; i < 20; i++) s1[HOST_FPU_CW - 32 + i] = (uint8_t)(rnd() % 4 == 0);
    if (rnd() % 8) s1[HOST_FPU_CW - 32 + 9] = 0;
    s1[HOST_EAX - 145] = (uint8_t)(rnd() & 1);
    for (int i = 0; i < 8; i++) { const double d = fr(-1000.0f, 1000.0f) * (1.0 + 0x1p-40 * (rnd() & 0xFF)); memcpy(s1 + HOST_ST0 + HOST_ST_STRIDE * i, &d, 8); }
    return E;
}

int main(int argc, char **argv) {
    const unsigned cases = argc > 1 ? (unsigned)atoi(argv[1]) : 300;
    setvbuf(stdout, NULL, _IONBF, 0);
    alarm(600);
    /* the natives' base-folded addresses (gp(g, REG) + c) do not wrap at 2^32 as the translated code's do (they never
     * need to in the game): 16 MB guard regions on both sides keep a near-wrap random base defined; the random values
     * stay below 0xF0000000 and small integers are non-negative, so such accesses are rare and never compared */
    g1 = mmap(NULL, MEM + 2 * GUARD, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_NORESERVE, -1, 0);
    g2 = mmap(NULL, MEM + 2 * GUARD, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_NORESERVE, -1, 0);
    if (g1 == MAP_FAILED || g2 == MAP_FAILED) { fprintf(stderr, "mmap failed\n"); return 2; }
    g1 += GUARD; g2 += GUARD;
    add_range(ARENA, ASIZE); add_range(STK - 0x800u, 0x900u);
    {   /* the game executable's sections (constants, tables, initial globals): sonic2app.exe, read only */
        const char *exe = argc > 2 ? argv[2] : "game-files/steam/sonic2app.exe.unpacked.exe";
        FILE *fx = fopen(exe, "rb"); if (!fx) { fprintf(stderr, "cannot open %s\n", exe); return 2; }
        fseek(fx, 0, SEEK_END); const long n = ftell(fx); fseek(fx, 0, SEEK_SET);
        uint8_t *b = malloc((size_t)n); if (fread(b, 1, (size_t)n, fx) != (size_t)n) return 2; fclose(fx);
        uint32_t pe, base; uint16_t ns, opt; memcpy(&pe, b + 0x3C, 4); memcpy(&ns, b + pe + 6, 2); memcpy(&opt, b + pe + 20, 2); memcpy(&base, b + pe + 52, 4);
        for (unsigned i = 0; i < ns; i++) {
            const uint8_t *o = b + pe + 24 + opt + 40 * i; uint32_t vs, va, rs, ro, ch;
            memcpy(&vs, o + 8, 4); memcpy(&va, o + 12, 4); memcpy(&rs, o + 16, 4); memcpy(&ro, o + 20, 4); memcpy(&ch, o + 36, 4);
            const uint32_t len = rs < vs ? rs : vs;
            memcpy(g1 + base + va, b + ro, len); memcpy(g2 + base + va, b + ro, len);
            if (ch & 0x80000000u) add_range(base + va, (vs + 0xFFFu) & ~0xFFFu);   /* writable: compared */
        }
        free(b);
    }
    const uint16_t cws[2] = {0x007F, 0x027F};
    int fail = 0; unsigned nanonly = 0;
    for (int f = 0; f < NF; f++) {
        unsigned bad[2] = {0, 0}, runs[2] = {0, 0}, calls = 0, overflow = 0, badmark = 0; double ns_tr = 0, ns_na = 0;
        for (unsigned c = 0; c < 2 * cases; c++) {
            const int ci = c % 2; const uint16_t cw = cws[ci];
            const uint32_t E = setup(f);
            memcpy(s1 + HOST_FPU_CW, &cw, 2);
            memcpy(s2, s1, sizeof s1);
            nlog[0] = nlog[1] = 0;
            const unsigned top_in = x87_top(s1);
            struct timespec q0, q1, q2;
            clock_gettime(CLOCK_MONOTONIC, &q0);
            sa2_x87_fesetround(cw & 0xC00);
            side = 0; sa2v_cur_fn = 0; TR[f](s1, FVA[f], g1);
            clock_gettime(CLOCK_MONOTONIC, &q1);
            const int rm1 = fegetround();
            sa2_x87_fesetround(cw & 0xC00);
            side = 1; sa2v_cur_fn = 0; NA[f](s2, FVA[f], g2);
            clock_gettime(CLOCK_MONOTONIC, &q2);
            const int rm2 = fegetround(); fesetround(FE_TONEAREST);
            ns_tr += (q1.tv_sec - q0.tv_sec) * 1e9 + (q1.tv_nsec - q0.tv_nsec); ns_na += (q2.tv_sec - q1.tv_sec) * 1e9 + (q2.tv_nsec - q1.tv_nsec);
            if (sa2v_cur_fn != FVA[f]) badmark++;
            int diff = 0; uint32_t first = 0, fa = 0, fb = 0;
            for (int r = 0; r < ncmp; r++) if (memcmp(g1 + cmp_rg[r].a, g2 + cmp_rg[r].a, cmp_rg[r].n))
                for (uint32_t o = 0; o + 4 <= cmp_rg[r].n; o += 4) {
                    uint32_t a, b; memcpy(&a, g1 + cmp_rg[r].a + o, 4); memcpy(&b, g2 + cmp_rg[r].a + o, 4);
                    if (a == b) continue;
                    if (isnanf32(a) && isnanf32(b)) nanonly++;
                    else { if (!diff) { first = cmp_rg[r].a + o; fa = a; fb = b; } diff = 1; }
                }
            for (int i = 0; i < 8; i++) if (memcmp(s1 + RO[i], s2 + RO[i], 4)) diff = 1;
            if (memcmp(s1 + HOST_FPU_CW, s2 + HOST_FPU_CW, 2)) diff = 1;
            {
                uint16_t w1, w2; memcpy(&w1, s1 + HOST_FPU_SW, 2); memcpy(&w2, s2 + HOST_FPU_SW, 2);
                if (w1 != w2) diff = 1;   /* the whole status word: TOP, condition codes, flags */
                if (s1[HOST_FPU_CW - 32 + 3] != s2[HOST_FPU_CW - 32 + 3] || memcmp(s1 + HOST_FPU_CW - 32 + 9, s2 + HOST_FPU_CW - 32 + 9, 11)) diff = 1;
                const unsigned t1 = (w1 >> 11) & 7;
                const unsigned live = (unsigned)DOUT[f] + (unsigned)ref_slots;
                if (t1 != ((top_in - (unsigned)DOUT[f]) & 7u)) diff = 1;
                for (unsigned i = 0; i < live; i++) {
                    double a, b; const unsigned sl = (t1 + i) & 7u;
                    memcpy(&a, s1 + HOST_ST0 + HOST_ST_STRIDE * sl, 8); memcpy(&b, s2 + HOST_ST0 + HOST_ST_STRIDE * sl, 8);
                    if (memcmp(&a, &b, 8)) { if (a != a && b != b) nanonly++; else diff = 1; }
                }
            }
            if (nlog[0] != nlog[1] || memcmp(logv[0], logv[1], (nlog[0] < NLOG ? nlog[0] : NLOG) * sizeof(call_rec))) {
                diff = 1;
                if (bad[ci] < 3) {
                    fprintf(stderr, "%s: call logs differ (%u/%u calls)\n", NAME[f], nlog[0], nlog[1]);
                    for (unsigned q = 0; q < nlog[0] && q < nlog[1] && q < NLOG; q++) if (memcmp(&logv[0][q], &logv[1][q], sizeof(call_rec))) {
                        for (int sd = 0; sd < 2; sd++) { const call_rec *k = &logv[sd][q]; fprintf(stderr, "  #%u va %06x eax %08x ecx %08x edx %08x ebx %08x ebp %08x esi %08x edi %08x esp %08x st %08x %08x %08x %08x am %08x st0 %016llx\n", q, k->va, k->r[0], k->r[1], k->r[2], k->r[3], k->r[4], k->r[5], k->r[6], k->r[7], k->st[0], k->st[1], k->st[2], k->st[3], k->argmem, (unsigned long long)k->st0); }
                        /* which argument window differs now (the memory both sides hold after the call) */
                        for (int a_ = 1; a_ < 8; a_++) for (int i = 0; i < 0x40; i += 4) {
                            uint32_t u1, u2; memcpy(&u1, g1 + (uint32_t)(logv[0][q].st[a_] + i), 4); memcpy(&u2, g2 + (uint32_t)(logv[1][q].st[a_] + i), 4);
                            if (u1 != u2) { fprintf(stderr, "  window st[%d] = %08x: [+%02x] %08x / %08x\n", a_, logv[0][q].st[a_], i, u1, u2); break; }
                        }
                        break;
                    }
                }
            }
            if (nlog[0] >= NLOG) overflow++;
            calls += nlog[0];
            if (rm1 != rm2) diff = 1;
            runs[ci]++;
            if (diff && bad[ci]++ < 3) {
                fprintf(stderr, "%s cw %04x case %u differs:", NAME[f], cw, c);
                for (int i = 0; i < 8; i++) { uint32_t a, b; memcpy(&a, s1 + RO[i], 4); memcpy(&b, s2 + RO[i], 4); if (a != b) fprintf(stderr, " reg%d %08x/%08x", i, a, b); }
                { uint16_t a, b; memcpy(&a, s1 + HOST_FPU_SW, 2); memcpy(&b, s2 + HOST_FPU_SW, 2); if (a != b) fprintf(stderr, " sw %04x/%04x", a, b); }
                if (first) fprintf(stderr, " [%08x] %08x/%08x", first, fa, fb);
                fprintf(stderr, " (E %08x)\n", E);
            }
            if (diff) for (int r = 0; r < ncmp; r++) memcpy(g2 + cmp_rg[r].a, g1 + cmp_rg[r].a, cmp_rg[r].n);
        }
        printf("%-38s PC24 %u cases %u differ; PC53 %u cases %u differ; %u fake calls (%u over the log), badmark %u; host translated %.1f us, native %.1f us per call (%.1fx)\n",
               NAME[f], runs[0], bad[0], runs[1], bad[1], calls, overflow, badmark, ns_tr / 1e3 / (2 * cases), ns_na / 1e3 / (2 * cases), ns_na > 0 ? ns_tr / ns_na : 0.0);
        if (bad[0] || bad[1]) fail = 1;
    }
    unsigned miss = 0;
    for (unsigned i = 0; i < NCOV; i++) if (!cov_map[cov_labels[i] & 0xFFFFFF]) { if (miss < 12) fprintf(stderr, "label 0x%x never reached\n", cov_labels[i]); miss++; }
    printf("label coverage: %u of %u labels reached (%u never; informational); NaN-only dwords %u\n", (unsigned)(NCOV - miss), (unsigned)NCOV, miss, nanonly);
    if (jumps) fail = 1;
    printf(fail ? "FAIL\n" : "PASS\n");
    return fail;
}
