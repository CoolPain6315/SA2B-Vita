/* Differential test: the natives of runtime/native/sa2v_native_logic5.c (built as native_*) against the translated guest
 * functions (host objects boot_<va>.sa2v.host.o, SA2V_LIFT_DIR) on random inputs, with the game executable's sections
 * loaded, at the control words the game uses (0x7F PC24, 0x27F PC53). Compared: the guest memory regions each case
 * names (the frame included), all eight registers, the x87 TOP / ST0 and CW, the host rounding mode, and a log of
 * every call (eight registers, eight stack dwords, a hash of the memory they point to). The only callee, 0x488340 (the
 * sphere test of 0x488C80), is a recording fake shared by both sides that returns 0 or 1 from a hash of its call.
 * Label coverage: every COVX label of the natives must be reached.
 * Run: tools/x87sem/difftest/logic5_native_diff.sh [cases per function and control word] */
#include <fenv.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "offsets_host.h"

typedef void *fn_t(void *, uint32_t, void *);
#define FN(v) fn_t sub_##v, native_##v;
FN(47e6c0) FN(47e960) FN(48af70) FN(839fc0) FN(488c80)
volatile uint8_t sa2v_preempt_flag;
volatile uint32_t sa2v_cur_fn;
void sa2v_preempt(void *s) { (void)s; }
void *__remill_function_return(void *s, uint32_t pc, void *m) { (void)s; (void)pc; return m; }
static unsigned jumps;
void *__remill_jump(void *s, uint32_t pc, void *m) { (void)s; fprintf(stderr, "unexpected jump to %08x\n", pc); jumps++; return m; }
void *__remill_function_call(void *s, uint32_t pc, void *m) { (void)s; fprintf(stderr, "unexpected indirect call to %08x\n", pc); jumps++; return m; }
void *__remill_error(void *s, uint32_t pc, void *m) { (void)s; fprintf(stderr, "unexpected error at %08x\n", pc); jumps++; return m; }

#define NF 5
#define MEM (48u << 20)

typedef struct { uint32_t va, r[8], st[8], argmem; } call_rec;
static call_rec logv[2][64]; static unsigned nlog[2]; static int side;
static uint32_t greg(uint8_t *s, unsigned o) { uint32_t v; memcpy(&v, s + o, 4); return v; }
static void sreg(uint8_t *s, unsigned o, uint32_t v) { memcpy(s + o, &v, 4); }
static int isnanf32(uint32_t u) { return (u & 0x7F800000u) == 0x7F800000u && (u & 0x007FFFFFu); }
static uint32_t canon(uint32_t u) { return isnanf32(u) ? 0x7FC00000u : u; }
static const unsigned RO[8] = {HOST_EAX, HOST_ECX, HOST_EDX, HOST_EBX, HOST_EBP, HOST_ESI, HOST_EDI, HOST_ESP};
static uint32_t fake_common(void *state, uint32_t va, uint8_t *g) {
    uint8_t *s = state;
    uint32_t h = va;
    call_rec c; memset(&c, 0, sizeof c);
    c.va = va;
    for (int i = 0; i < 8; i++) { c.r[i] = greg(s, RO[i]); h = h * 31 + c.r[i]; }
    for (int i = 0; i < 8; i++) { memcpy(&c.st[i], g + c.r[7] + 4 * i, 4); c.st[i] = canon(c.st[i]); h = h * 17 + c.st[i]; }
    for (int a = 0; a < 7; a++) if (c.r[a] < MEM - 0x100) for (int i = 0; i < 0x40; i += 4) { uint32_t u; memcpy(&u, g + c.r[a] + i, 4); c.argmem = c.argmem * 37 + canon(u); }
    { uint16_t sw; memcpy(&sw, s + HOST_FPU_SW, 2); c.argmem = c.argmem * 41 + ((sw >> 11) & 7); }   /* x87 TOP at the call */
    if (nlog[side] < 64) logv[side][nlog[side]++] = c;
    h ^= h >> 13; h *= 0x5bd1e995u; h ^= h >> 15;
    sreg(s, HOST_ESP, greg(s, HOST_ESP) + 4);
    return h;
}
void *sub_488340(void *s, uint32_t pc, void *m) {
    (void)pc; const uint32_t h = fake_common(s, 0x488340, m);
    sreg(s, HOST_EAX, h % 3 == 0); sreg(s, HOST_ECX, h * 3);   /* EDX kept, as the real 0x488340 does (0x488C80 reuses it) */
    return m;
}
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
#include "logic5_cov.h"
};
#define NCOV (sizeof cov_labels / sizeof cov_labels[0])
static uint8_t cov_map[0x1000000];
void logic_cov(uint32_t a) { if (side == 1) cov_map[a & 0xFFFFFF] = 1; }

static uint8_t *g1, *g2;
static uint8_t s1[4096], s2[4096];
static uint32_t rng = 4242;
static uint32_t rnd(void) { rng = rng * 1664525u + 1013904223u; return rng >> 8; }
static uint32_t rnd32(void) { return (rnd() << 16) ^ rnd(); }
static void put32(uint32_t a, uint32_t v) { memcpy(g1 + a, &v, 4); memcpy(g2 + a, &v, 4); }
static void put16(uint32_t a, uint16_t v) { memcpy(g1 + a, &v, 2); memcpy(g2 + a, &v, 2); }
static void put8(uint32_t a, uint8_t v) { g1[a] = v; g2[a] = v; }
static void reg(unsigned off, uint32_t v) { memcpy(s1 + off, &v, 4); memcpy(s2 + off, &v, 4); }
static struct { uint32_t a, n; } rg[12]; static int nrg;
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
static float mo(float v) { return rnd() % 25 == 0 ? odd_float() : v; }
static void vec(uint32_t a, int n, float r) { for (int i = 0; i < n; i++) putf(a + 4 * i, mo(fr(-r, r))); }

static uint32_t setup(int f) {
    nrg = 0;
    memset(s1, 0, sizeof s1);
    const uint32_t E = 0x00F00000u + 4 * (rnd() % 4);
    reg(HOST_ESP, E);
    reg(HOST_EAX, rnd32()); reg(HOST_EBX, rnd32()); reg(HOST_EBP, rnd32()); reg(HOST_ESI, rnd32()); reg(HOST_EDI, rnd32());
    reg(HOST_EDX, rnd32()); reg(HOST_ECX, rnd32());
    fill_random(E - 0x100, 0x120);
    put32(E, 0x401000);
    region(E - 0x100, 0x120);
    if (f == 0) {   /* 0x47E6C0: eax -> task, [+34h] -> H, [H+2Ch] -> C {+2 w, +4 w, +6 count, +0Ch items, +10h..90h slots, +A0h..} */
        const uint32_t T = 0x00860000u, H = T + 0x100, C = T + 0x200, IT = 0x00870000u;
        fill_random(T, 0x400); fill_random(IT, 0x1000);
        const uint16_t n = (uint16_t)(rnd() % 5 == 0 ? 0 : rnd() % 8 == 0 ? 40 + rnd() % 40 : rnd() % 12);
        put32(T + 0x34, H); put32(H + 0x2c, C); put16(C + 6, n); put32(C + 0xc, IT + (rnd() % 4));
        reg(HOST_EAX, T);
        region(C, 0xb0); region(IT, 0x1000);
        return 0x47e6c0;
    }
    if (f == 1) {   /* 0x47E960: [E+4] float d (< 10000 to go on), ecx / edx objects, queues by player and type */
        const uint32_t A = 0x00860000u, B = 0x00860100u, CA = 0x00860200u, CB = 0x00860300u;
        fill_random(A, 0x400);
        put32(A + 0x2c, CA); put32(B + 0x2c, CB);
        put16(CA, rnd() % 4 ? 0 : (uint16_t)rnd()); put8(CB + 4, (uint8_t)(rnd() % 4 ? 0x40 | rnd() : rnd() & ~0x40u));
        put8(B + 2, rnd() % 2 ? 0x11 : (uint8_t)rnd());
        const uint32_t P0 = 0x00860400u, P1 = 0x00860500u, which = rnd() % 3;
        put32(0x01DEA6C0u, P0); put32(0x01DEA6C4u, P1);
        reg(HOST_ECX, which == 0 ? P0 : which == 1 ? P1 : A); if (which < 2) { put32((which ? P1 : P0) + 0x2c, CA); }
        reg(HOST_EDX, B);
        static const uint32_t cnt[4] = {0x01DE8C28u, 0x01DE46B8u, 0x01DE9448u, 0x01DE50E0u};
        static const uint16_t lim[4] = {0x100, 0x390, 0x100, 0x390};
        for (int i = 0; i < 4; i++) put16(cnt[i], (uint16_t)(rnd() % 6 == 0 ? lim[i] - rnd() % 2 : rnd() % 6 == 0 ? lim[i] + rnd() % 3 : rnd() % lim[i]));
        const uint32_t OUT = 0x00C00000u + 4 * (rnd() % 64);   /* other objects: the float's bits are the output address */
        float d;
        if (which == 2) { if (rnd() % 4) memcpy(&d, &OUT, 4); else d = fr(10000.0f, 20000.0f); }
        else switch (rnd() % 5) { case 0: d = 10000.0f; break; case 1: d = fr(10000.0f, 20000.0f); break; case 2: d = odd_float(); break; default: d = fr(-10.0f, 9999.0f); break; }
        putf(E + 4, d);
        region(0x01DE4600u, 0x6100); region(0x00C00000u, 0x110);
        return 0x47e960;
    }
    if (f == 2) {   /* 0x48AF70: esi -> A, edx -> B, ecx -> C, eax -> out: (B - A) x (C - A) in the guest's order */
        const uint32_t A = 0x00860000u, B = A + 0x10, C = A + 0x20, O = A + 0x30;
        fill_random(A, 0x40); vec(A, 3, 1000.0f); vec(B, 3, 1000.0f); vec(C, 3, 1000.0f);
        if (rnd() % 4 == 0) for (int i = 0; i < 3; i++) putf(A + 4 * i, (float)(int)(rnd() % 7) - 3), putf(B + 4 * i, (float)(int)(rnd() % 7) - 3), putf(C + 4 * i, (float)(int)(rnd() % 7) - 3);
        reg(HOST_ESI, A); reg(HOST_EDX, B); reg(HOST_ECX, C); reg(HOST_EAX, rnd() % 8 ? O : A);
        region(A, 0x40);
        return 0x48af70;
    }
    if (f == 3) {   /* 0x839FC0: ecx -> object (+B0h..ECh), [E+4] -> a, [E+8] -> b (8 floats each) */
        const uint32_t O = 0x00860000u, PA = 0x00861000u, PB = 0x00861100u;
        fill_random(O, 0x100); vec(O + 0xb0, 16, 100.0f); vec(PA, 8, 10.0f); vec(PB, 8, 2.0f);
        reg(HOST_ECX, O); put32(E + 4, PA); put32(E + 8, rnd() % 8 ? PB : PA);
        region(O, 0x100); region(PA, 0x20); region(PB, 0x20);
        return 0x839fc0;
    }
    /* 0x488C80: edx -> task {+10h main sub, +30h -> P (byte +2 bit 8), +34h -> data (pos at +14h)}; [E+4] radius;
     * [0x174AFC0] byte, camera [0x1A5A784], players [0x1DEA6C0/C4]; 0x488340 (fake) does each sphere test */
    const uint32_t T = 0x00860000u, P = T + 0x100, D = T + 0x200;
    fill_random(T, 0x300); vec(D + 0x14, 3, 5000.0f);
    put32(T + 0x30, rnd() % 6 ? P : 0); put8(P + 2, (uint8_t)(rnd() % 4 ? rnd() & ~8u : 8));
    put32(T + 0x34, D);
    put8(0x0174AFC0u, rnd() % 3 ? 0 : (uint8_t)(1 + rnd() % 255));
    put32(0x01A5A784u, rnd() % 4 ? 0x00862000u : 0); put32(0x01DEA6C0u, rnd() % 4 ? 0x00862100u : 0); put32(0x01DEA6C4u, rnd() % 2 ? 0x00862200u : 0);
    putf(E + 4, rnd() % 6 == 0 ? (rnd() % 2 ? 0.0f : -0.0f) : mo(fr(0.0f, 300.0f)));
    reg(HOST_EDX, T);
    region(T, 0x40);
    return 0x488c80;
}

int main(int argc, char **argv) {
    const unsigned cases = argc > 1 ? (unsigned)atoi(argv[1]) : 2000;
    setvbuf(stdout, NULL, _IONBF, 0);
    alarm(120);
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
    static const char *names[NF] = {"0x47E6C0 record reset", "0x47E960 pair queue push", "0x48AF70 cross product",
                                    "0x839FC0 filter update", "0x488C80 range-out check"};
    fn_t *tr[NF] = {sub_47e6c0, sub_47e960, sub_48af70, sub_839fc0, sub_488c80};
    fn_t *na[NF] = {native_47e6c0, native_47e960, native_48af70, native_839fc0, native_488c80};
    int fail = 0;
    for (int f = 0; f < NF; f++) {
        unsigned bad[2] = {0, 0}, runs[2] = {0, 0}, calls = 0, badmark = 0, nanonly = 0;
        for (unsigned c = 0; c < 2 * cases; c++) {
            const int ci = c % 2; const uint16_t cw = cws[ci];
            const uint32_t pc = setup(f);
            memcpy(s1 + HOST_FPU_CW, &cw, 2);
            { const uint16_t sw = (uint16_t)((rnd() % 8) << 11); memcpy(s1 + HOST_FPU_SW, &sw, 2); }   /* any x87 TOP */
            memcpy(s2, s1, sizeof s1);
            nlog[0] = nlog[1] = 0;
            side = 0; sa2v_cur_fn = 0; tr[f](s1, pc, g1);
            side = 1; sa2v_cur_fn = 0; na[f](s2, pc, g2);
            if (sa2v_cur_fn != pc) badmark++;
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
            calls += nlog[0];
            runs[ci]++;
            if (diff && bad[ci]++ < 3) {
                fprintf(stderr, "%s cw %04x case %u differs (calls %u/%u):", names[f], cw, c, nlog[0], nlog[1]);
                for (int i = 0; i < 8; i++) { uint32_t a = greg(s1, RO[i]), b = greg(s2, RO[i]); if (a != b) fprintf(stderr, " reg%d %08x/%08x", i, a, b); }
                for (int r = 0; r < nrg; r++) for (uint32_t o = 0; o + 4 <= rg[r].n; o += 4)
                    if (memcmp(g1 + rg[r].a + o, g2 + rg[r].a + o, 4)) { fprintf(stderr, " [%08x] %08x/%08x", rg[r].a + o, greg(g1, rg[r].a + o), greg(g2, rg[r].a + o)); break; }
                fprintf(stderr, "\n");
            }
            /* reset the memory both sides wrote to (the next case's setup overwrites what it uses; the rest must match) */
            for (int r = 0; r < nrg; r++) memcpy(g2 + rg[r].a, g1 + rg[r].a, rg[r].n);
        }
        printf("%s: PC24 %u cases, %u differ; PC53 %u cases, %u differ; %u calls logged; NaN-only dwords %u; "
               "sa2v_cur_fn wrong after %u\n", names[f], runs[0], bad[0], runs[1], bad[1], calls, nanonly, badmark);
        if (bad[0] || bad[1] || badmark) fail = 1;
    }
    unsigned miss = 0;
    for (unsigned i = 0; i < NCOV; i++) if (!cov_map[cov_labels[i] & 0xFFFFFF] && miss++ < 50) fprintf(stderr, "label 0x%x never reached\n", cov_labels[i]);
    printf("label coverage: %u of %u labels reached\n", (unsigned)(NCOV - miss), (unsigned)NCOV);
    if (miss || jumps) fail = 1;
    printf(fail ? "FAIL\n" : "PASS\n");
    return fail;
}
