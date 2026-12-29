/* Differential test: the P4-C direct matrix leaves of runtime/native/sa2v_leafdirect.h (called on C register variables, as
 * from the CALL macro of an x86c native with run.cfg leaf_inline=1) against the translated guest leaves (host objects
 * boot_X.sa2v.host.o, called through the guest protocol): 0x426D50,
 * 0x4273B0, 0x427470 njTranslate, the rotations 0x4274E0 / 0x4275B0 / 0x427680 (their njSin / njCos translated too);
 * and 0x426CC0 njCalcPoint / 0x426E40 njMultiMatrix against the hand natives the game links (sa2v_native_ninja.c /
 * _ninja2.c; they round as float at PC24, which differs from the translated code only below / above float's range).
 * Inputs: random matrices / vectors in a 64 KB arena (1 in 4 cases with odd values: tiny, huge, infinities, NaNs, -0),
 * angles (0, small, 16-bit, any), the njCalcPoint point byte, in-place operands for njMultiMatrix, null pointers, random
 * registers, CW 0x7F / 0x27F, the game executable's sections loaded (the sine tables).
 * Compared: EAX ECX EDX EBX EBP ESI EDI ESP, the arena, and the stack: for the x86c-equivalent leaves (0x426D50, 0x4273B0,
 * 0x427470, the rotations) every byte from 0x100 below the entry ESP up (the frame residue too); for 0x426CC0 / 0x426E40
 * (whose natives do not write the guest frame) from the entry ESP up, the residue below counted (informational).
 * NaN-only differences (payload / sign from the host's operand order) are counted apart, as in player_native_diff.c.
 * Run: tools/x87sem/difftest/leaf_direct_diff.sh [CASES per leaf and CW] */
#include <fenv.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/mman.h>
#include <time.h>
#include "offsets_host.h"
typedef uint8_t u8;
typedef float __attribute__((may_alias, aligned(4))) f32a;
typedef uint32_t __attribute__((may_alias, aligned(1))) u32u;
static inline uint32_t rd32(const u8 *p) { return *(const u32u *)p; }
static inline void wr32(u8 *p, uint32_t v) { *(u32u *)p = v; }
static inline float ldf(const u8 *p) { return *(const f32a *)p; }
static __attribute__((noinline, cold)) double r24_wide(double v) {
    double a = v < 0 ? -v : v;
    if (!(a - a == 0) || a == 0) return v;
    double scale = 1;
    for (int i = 0; i < 9 && a >= 0x1p126; i++) { v *= 0x1p-128; a *= 0x1p-128; scale *= 0x1p128; }
    for (int i = 0; i < 9 && a < 0x1p-125; i++) { v *= 0x1p128; a *= 0x1p128; scale *= 0x1p-128; }
    if (!(a >= 0x1p-125 && a < 0x1p126)) return v * scale;
    return (double)(float)v * scale;
}
static inline double r24(double v) {
    uint64_t b; memcpy(&b, &v, 8);
    if (((uint32_t)(b >> 52) & 2047u) - 898u < 251u) return (double)(float)v;
    if ((b & UINT64_C(0x7fffffffffffffff)) == 0) return v;
    return r24_wide(v);
}
#include "sa2v_native_trig.h"
#include "sa2v_leafdirect.h"

typedef void *fn_t(void *, uint32_t, void *);
fn_t nat_426cc0, nat_426e40;   /* the hand natives (sa2v_native_ninja.c / _ninja2.c, renamed): the reference for these two */
fn_t sub_426cc0, sub_426e40, sub_426d50, sub_4273b0, sub_427470, sub_4274e0, sub_4275b0, sub_427680;
volatile uint8_t sa2v_preempt_flag;
volatile uint32_t sa2v_cur_fn;
void sa2v_preempt(void *s) { (void)s; }
static unsigned jumps;
void *__remill_function_return(void *s, uint32_t pc, void *m) { (void)s; (void)pc; return m; }
void *__remill_missing_block(void *s, uint32_t pc, void *m) { (void)s; fprintf(stderr, "unexpected missing block %08x\n", pc); jumps++; return m; }
void *__remill_jump(void *s, uint32_t pc, void *m) { return __remill_missing_block(s, pc, m); }
void *__remill_error(void *s, uint32_t pc, void *m) { (void)s; fprintf(stderr, "unexpected error at %08x\n", pc); jumps++; return m; }
void *__remill_function_call(void *s, uint32_t pc, void *m) { (void)s; fprintf(stderr, "unexpected call %08x\n", pc); jumps++; return m; }
double __sa2v_round24_wide(double v) { return r24_wide(v); }
int sa2_x87_fesetround(int x86) {
    switch (x86) { case 0x000: return fesetround(FE_TONEAREST); case 0x400: return fesetround(FE_DOWNWARD);
    case 0x800: return fesetround(FE_UPWARD); case 0xC00: return fesetround(FE_TOWARDZERO); default: return -1; }
}

#define MEM ((size_t)1 << 32)
#define GUARD ((size_t)16 << 20)
#define ARENA 0x20000000u
#define ASIZE 0x00010000u
#define STK   0x30000000u
static u8 *g1, *g2, s1[4096];
static uint32_t rng = 9090;
static uint32_t rnd(void) { rng = rng * 1664525u + 1013904223u; return rng >> 8; }
static uint32_t rnd32(void) { return (rnd() << 16) ^ rnd(); }
static void put32(uint32_t a, uint32_t v) { memcpy(g1 + a, &v, 4); memcpy(g2 + a, &v, 4); }
static uint32_t get32(const u8 *g, uint32_t a) { uint32_t v; memcpy(&v, g + a, 4); return v; }
static uint32_t greg(const u8 *s, unsigned o) { uint32_t v; memcpy(&v, s + o, 4); return v; }
static void sreg(u8 *s, unsigned o, uint32_t v) { memcpy(s + o, &v, 4); }
static int isnan32(uint32_t u) { return (u & 0x7FFFFFFFu) > 0x7F800000u; }
static int odd;
static uint32_t fbits(void) {
    if (odd && rnd() % 5 == 0) switch (rnd() % 6) {
        case 0: return 0x7FC00000u | (rnd() & 1) << 31;
        case 1: return rnd() & 1 ? 0x7F800000u : 0xFF800000u;
        case 2: return (rnd() % 0x00800000u) | (rnd() & 1) << 31;
        case 3: return 0x80000000u;
        case 4: return (0x00800000u + rnd() % 0x04000000u) | (rnd() & 1) << 31;
        default: return (0x7E000000u + rnd() % 0x00FFFFFFu) | (rnd() & 1) << 31;
    }
    const float f = -4.0f + 8.0f * (float)(rnd() & 0xFFFFF) / 1048575.0f; uint32_t u; memcpy(&u, &f, 4); return u;
}
static uint32_t mat(void) { return ARENA + 0x40u * (rnd() % 0x3F0u); }

int main(int argc, char **argv) {
    const unsigned cases = argc > 1 ? (unsigned)atoi(argv[1]) : 20000;
    setvbuf(stdout, NULL, _IONBF, 0);
    alarm(600);
    g1 = mmap(NULL, MEM + 2 * GUARD, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_NORESERVE, -1, 0);
    g2 = mmap(NULL, MEM + 2 * GUARD, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_NORESERVE, -1, 0);
    if (g1 == MAP_FAILED || g2 == MAP_FAILED) return 2;
    g1 += GUARD; g2 += GUARD;
    {
        const char *exe = argc > 2 ? argv[2] : "game-files/steam/sonic2app.exe.unpacked.exe";
        FILE *fx = fopen(exe, "rb"); if (!fx) { fprintf(stderr, "cannot open %s\n", exe); return 2; }
        fseek(fx, 0, SEEK_END); const long n = ftell(fx); fseek(fx, 0, SEEK_SET);
        u8 *b = malloc((size_t)n); if (fread(b, 1, (size_t)n, fx) != (size_t)n) return 2; fclose(fx);
        uint32_t pe, base; uint16_t ns, opt; memcpy(&pe, b + 0x3C, 4); memcpy(&ns, b + pe + 6, 2); memcpy(&opt, b + pe + 20, 2); memcpy(&base, b + pe + 52, 4);
        for (unsigned i = 0; i < ns; i++) {
            const u8 *o = b + pe + 24 + opt + 40 * i; uint32_t vs, va, rs, ro;
            memcpy(&vs, o + 8, 4); memcpy(&va, o + 12, 4); memcpy(&rs, o + 16, 4); memcpy(&ro, o + 20, 4);
            const uint32_t len = rs < vs ? rs : vs;
            memcpy(g1 + base + va, b + ro, len); memcpy(g2 + base + va, b + ro, len);
        }
        free(b);
    }
    static const uint32_t VA[8] = {0x426cc0, 0x426e40, 0x426d50, 0x4273b0, 0x427470, 0x4274e0, 0x4275b0, 0x427680};
    static fn_t *const TR[8] = {nat_426cc0, nat_426e40, sub_426d50, sub_4273b0, sub_427470, sub_4274e0, sub_4275b0, sub_427680};
    static const unsigned RO[8] = {HOST_EAX, HOST_ECX, HOST_EDX, HOST_EBX, HOST_EBP, HOST_ESI, HOST_EDI, HOST_ESP};
    int fail = 0;
    if (getenv("LFD_BENCH")) {   /* host ns per njCalcPoint: the hand natives' gcall_f path vs the direct call */
        const unsigned n = 2000000; const uint32_t E = STK, m = ARENA, v = ARENA + 0x100, o = ARENA + 0x200;
        for (uint32_t a = ARENA; a < ARENA + 0x300; a += 4) put32(a, fbits());
        put32(E + 4, 0); memset(s1, 0, sizeof s1); const uint16_t cw = 0x007F; memcpy(s1 + HOST_FPU_CW, &cw, 2);
        struct timespec t0, t1, t2;
        clock_gettime(CLOCK_MONOTONIC, &t0);
        for (unsigned i = 0; i < n; i++) {
            uint32_t r[7] = {m, v, o, i, 0, 0, 0};
            wr32(g1 + E, 0x004926E3u);
            for (int k = 0; k < 7; k++) sreg(s1, RO[k], r[k]);
            sreg(s1, HOST_ESP, E);
            nat_426cc0(s1, 0x426cc0, g1);
            for (int k = 0; k < 7; k++) r[k] = greg(s1, RO[k]);
            __asm__ volatile("" ::: "memory");
        }
        clock_gettime(CLOCK_MONOTONIC, &t1);
        for (unsigned i = 0; i < n; i++) {
            const uint16_t w = cw; const int p24 = (w & 0x300) == 0;
            wr32(g2 + E, 0x004926E3u);
            lfd_426cc0(g2, E, p24, m, v, o + 0 * i);
            __asm__ volatile("" ::: "memory");
        }
        clock_gettime(CLOCK_MONOTONIC, &t2);
        const double a = ((t1.tv_sec - t0.tv_sec) * 1e9 + (t1.tv_nsec - t0.tv_nsec)) / n, b = ((t2.tv_sec - t1.tv_sec) * 1e9 + (t2.tv_nsec - t1.tv_nsec)) / n;
        printf("LFD_BENCH njCalcPoint: gcall path %.1f ns, direct %.1f ns per call (host)\n", a, b);
        return 0;
    }
    for (int f = 0; f < 8; f++) {
        const int full = f >= 2;   /* the x86c-equivalent ones: the frame residue below ESP is compared too */
        unsigned bad[2] = {0, 0}, nanonly = 0, below = 0;
        for (unsigned c = 0; c < 2 * cases; c++) {
            const int p24 = c % 2 == 0;
            odd = rnd() % 4 == 0;
            for (uint32_t a = ARENA; a < ARENA + ASIZE; a += 4) put32(a, fbits());
            const uint32_t E = STK - 4u * (rnd() % 8);
            for (uint32_t a = E - 0x200u; a < E + 0x40u; a += 4) put32(a, rnd32());
            put32(E, 0x00401000u);
            memset(s1, 0, sizeof s1);
            uint32_t r[8];
            for (int i = 0; i < 7; i++) r[i] = rnd32();
            r[0] = mat(); r[1] = mat(); r[2] = mat(); r[3] = mat();   /* eax, ecx, edx, ebx: pointers */
            if (f == 1) { const unsigned k = rnd() % 4; if (k == 1) r[2] = r[0]; else if (k == 2) r[2] = r[1]; else if (rnd() % 16 == 0) r[rnd() % 3] = 0; }
            if (f == 4 && rnd() % 16 == 0) r[0] = 0;
            if (f >= 5 && rnd() % 16 == 0) r[3] = 0;
            if (f == 0) put32(E + 4, rnd() % 2 ? 0 : rnd32());
            if (f == 4) for (int i = 0; i < 3; i++) put32(E + 4 + 4 * i, fbits());
            if (f >= 5) { uint32_t a; switch (rnd() % 5) { case 0: a = 0; break; case 1: a = (rnd() % 0x8000u) - 0x4000u; break; case 2: a = rnd() & 0xFFFFu; break; case 3: a = rnd() & 0xFFF0u; break; default: a = rnd32(); } put32(E + 4, a); }
            r[7] = E;
            for (int i = 0; i < 8; i++) sreg(s1, RO[i], r[i]);
            const uint16_t cw = p24 ? 0x007F : 0x027F; memcpy(s1 + HOST_FPU_CW, &cw, 2);
            const uint16_t sw = (uint16_t)((rnd() % 8) << 11); memcpy(s1 + HOST_FPU_SW, &sw, 2);
            fesetround(FE_TONEAREST); feclearexcept(FE_ALL_EXCEPT);
            TR[f](s1, VA[f], g1);
            fesetround(FE_TONEAREST);
            /* the direct leaf, as LFD_CALL does it at a CALL site with esp = E + 4 (the return address already at E) */
            uint32_t eax = r[0], ecx = r[1], edx = r[2];
            const uint32_t ebx = r[3], ebp = r[4], esi = r[5], edi = r[6];
            {
                u8 *g = g2; const uint32_t esp = E + 4; const uint32_t va = VA[f];
                switch (f) {   /* LFD_CALL needs a literal va at a real site; here the same switch on the runtime value */
                case 0: LFD_CALL(0x426cc0u); break; case 1: LFD_CALL(0x426e40u); break; case 2: LFD_CALL(0x426d50u); break;
                case 3: LFD_CALL(0x4273b0u); break; case 4: LFD_CALL(0x427470u); break; case 5: LFD_CALL(0x4274e0u); break;
                case 6: LFD_CALL(0x4275b0u); break; default: LFD_CALL(0x427680u); break;
                }
                (void)va;
            }
            const uint32_t out[8] = {eax, ecx, edx, ebx, ebp, esi, edi, E + 4};
            int diff = 0; uint32_t first = 0, fa = 0, fb = 0;
            for (int i = 0; i < 8; i++) if (greg(s1, RO[i]) != out[i]) { diff = 1; if (!first) { first = 0xEE000000u + i; fa = greg(s1, RO[i]); fb = out[i]; } }
            const uint32_t lo = full ? E - 0x100u : E;
            for (uint32_t a = E - 0x200u; a < E + 0x40u; a += 4) {
                const uint32_t x = get32(g1, a), y = get32(g2, a);
                if (x == y) continue;
                if (a < lo) { below++; continue; }
                if (isnan32(x) && isnan32(y)) { nanonly++; continue; }
                diff = 1; if (!first) { first = a; fa = x; fb = y; }
            }
            for (uint32_t a = ARENA; a < ARENA + ASIZE; a += 4) {
                const uint32_t x = get32(g1, a), y = get32(g2, a);
                if (x == y) continue;
                if (isnan32(x) && isnan32(y)) { nanonly++; continue; }
                diff = 1; if (!first) { first = a; fa = x; fb = y; }
            }
            if (diff && bad[p24 ? 0 : 1]++ < 3) fprintf(stderr, "leaf %06x %s case %u differs at %08x: %08x / %08x\n", VA[f], p24 ? "PC24" : "PC53", c, first, fa, fb);
            memcpy(g2 + E - 0x200u, g1 + E - 0x200u, 0x240u);
        }
        printf("leaf 0x%06x: PC24 %u cases %u differ, PC53 %u cases %u differ; NaN-only dwords %u; below-ESP dwords differing %u%s\n", VA[f], cases, bad[0],
               cases, bad[1], nanonly, below, full ? "" : " (informational: the native writes no frame)");
        if (bad[0] || bad[1]) fail = 1;
    }
    if (jumps) fail = 1;
    printf(fail ? "FAIL\n" : "PASS\n");
    return fail;
}
