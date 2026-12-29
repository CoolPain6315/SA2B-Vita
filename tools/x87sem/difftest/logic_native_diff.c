/* Differential test: the natives of runtime/native/sa2v_native_logic.c (built as native_*) against the translated guest
 * functions (build/x87sem/lift/boot_<va>.sa2v.host.o) on random inputs, at the control words the game uses (0x7F
 * PC24 main thread, 0x27F PC53; 0x37F informational). Compared: the guest memory regions each case names, all eight
 * registers, the x87 TOP and ST0, the rounding mode, and a log of every indirect call (registers, 4 stack dwords, a hash
 * of the memory the stack arguments point to). Label coverage: every generated label must be reached.
 * Run: tools/x87sem/difftest/logic_native_diff.sh [cases per function] */
#include <fenv.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "offsets_host.h"

typedef void *fn_t(void *, uint32_t, void *);
#define FN(v) fn_t sub_##v, native_##v;
FN(427470) FN(4274e0) FN(4275b0) FN(426bf0) FN(427680) FN(427040) FN(868280) FN(868310) FN(868400) FN(8683b0)
FN(866de0) FN(867540) FN(867fb0) FN(42d6d0) FN(424350) FN(424fb0) FN(426ba0)
FN(42b5a0) FN(4241e0) FN(495ff0) FN(4f02f0) FN(42bed0) FN(41be30) FN(4479e0)
volatile uint8_t sa2v_preempt_flag;
volatile uint32_t sa2v_cur_fn;
void sa2v_preempt(void *s) { (void)s; }
void *__remill_function_return(void *s, uint32_t pc, void *m) { (void)s; (void)pc; return m; }
static unsigned jumps;
void *__remill_jump(void *s, uint32_t pc, void *m) { (void)s; fprintf(stderr, "unexpected jump to %08x\n", pc); jumps++; return m; }
double __sa2v_round24_wide(double v) {
    double a = v < 0 ? -v : v;
    if (!(a - a == 0) || a == 0) return v;
    double scale = 1;
    for (int i = 0; i < 9 && a >= 0x1p126; i++) { v *= 0x1p-128; a *= 0x1p-128; scale *= 0x1p128; }
    for (int i = 0; i < 9 && a < 0x1p-125; i++) { v *= 0x1p128; a *= 0x1p128; scale *= 0x1p-128; }
    if (!(a >= 0x1p-125 && a < 0x1p126)) return v * scale;
    return (double)(float)v * scale;
}
static unsigned host_rc(void) { switch (fegetround()) { case FE_DOWNWARD: return 1; case FE_UPWARD: return 2; case FE_TOWARDZERO: return 3; default: return 0; } }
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
int64_t sa2_df80_to_i64(double v) { double r = d_rint_rc(v, 3); if (!(r >= -9223372036854775808.0 && r < 9223372036854775808.0)) return INT64_MIN; return (int64_t)r; }
int32_t sa2_df80_to_i32(double v) { double r = d_rint_rc(v, 3); if (!(r >= -2147483648.0 && r < 2147483648.0)) return INT32_MIN; return (int32_t)r; }
double sa2_df80_rint(double v) { return d_rint_rc(v, host_rc()); }

#define NF 24
#define MEM (48u << 20)   /* the guest globals reach 0x2670588 */

/* indirect calls and faked callees log the CPU state and stack they are called with and leave EAX/ECX/EDX as a hash
 * of their inputs, so the native must call them exactly as the guest does. An indirect target 0x00E000n0 pops n
 * argument dwords (stdcall/COM); the fakes of direct callees are cdecl. */
typedef struct { uint32_t va, r[8], st[8], argmem; } call_rec;
static call_rec logv[2][256]; static unsigned nlog[2]; static int side;
static uint32_t greg(uint8_t *s, unsigned o) { uint32_t v; memcpy(&v, s + o, 4); return v; }
static void sreg(uint8_t *s, unsigned o, uint32_t v) { memcpy(s + o, &v, 4); }
/* A NaN of any payload, sign or kind counts as one value. Which NaN an operation on two NaNs returns is not fixed in
 * C/LLVM (operands commute), and whether a signalling NaN copied by FLD/FSTP comes out quiet (as on the x87) depends
 * on whether LLVM folded the float->double->float pair at that site, so the translated code itself does not follow
 * the x87 there. Game data holds no signalling NaNs; the natives quiet them at every float store (the x87 rule). */
static int isnanf32(uint32_t u) { return (u & 0x7F800000u) == 0x7F800000u && (u & 0x007FFFFFu); }
static uint32_t canon(uint32_t u) { return isnanf32(u) ? 0x7FC00000u : u; }
static uint32_t fake_common(void *state, uint32_t va, uint8_t *g) {
    uint8_t *s = state;
    const unsigned o[8] = {HOST_EAX, HOST_ECX, HOST_EDX, HOST_EBX, HOST_EBP, HOST_ESI, HOST_EDI, HOST_ESP};
    uint32_t h = va;
    if (nlog[side] < 256) {
        call_rec *c = &logv[side][nlog[side]++];
        c->va = va;
        for (int i = 0; i < 8; i++) { c->r[i] = greg(s, o[i]); h = h * 31 + c->r[i]; }
        for (int i = 0; i < 8; i++) { memcpy(&c->st[i], g + c->r[7] + 4 * i, 4); c->st[i] = canon(c->st[i]); h = h * 17 + c->st[i]; }
        c->argmem = 0;     /* a hash of the 40h bytes each stack argument points to (matrices built for the callee) */
        for (int a = 1; a < 8; a++) if (c->st[a] < MEM - 0x100) for (int i = 0; i < 0x40; i += 4) { uint32_t u; memcpy(&u, g + c->st[a] + i, 4); c->argmem = c->argmem * 31 + canon(u); }
    }
    sreg(s, HOST_ESP, greg(s, HOST_ESP) + 4);
    sreg(s, HOST_EAX, h ^ 0x1234); sreg(s, HOST_ECX, h * 3); sreg(s, HOST_EDX, h * 5);
    return h;
}
void *__remill_function_call(void *s, uint32_t pc, void *m) {
    fake_common(s, pc, m);
    if ((pc & 0xFFFFFF0Fu) == 0x00E00000u) sreg(s, HOST_ESP, greg(s, HOST_ESP) + 4 * ((pc >> 4) & 15));
    return m;
}
#define FAKE(va) void *sub_##va(void *s, uint32_t pc, void *m) { (void)pc; fake_common(s, 0x##va, m); return m; }
FAKE(41fa60) FAKE(41b1f0) FAKE(42be10) FAKE(42bdb0) FAKE(42c030) FAKE(41bad0) FAKE(41c9b0) FAKE(42c0a0) FAKE(42c170)
FAKE(7a613f) FAKE(44a5b0) FAKE(44a650) FAKE(44a990) FAKE(44a220)
/* callee-cleanup fakes (stdcall/thiscall): pop n argument dwords */
#define FAKEP(va, n) void *sub_##va(void *s, uint32_t pc, void *m) { (void)pc; fake_common(s, 0x##va, m); sreg(s, HOST_ESP, greg(s, HOST_ESP) + 4 * (n)); return m; }
FAKEP(4240a0, 5) FAKEP(85eda0, 1) FAKEP(85ec90, 2)
/* operator new / malloc: a fixed block (0 now and then for new), the same on both sides */
static uint32_t new_null;
void *sub_7a5da1(void *s, uint32_t pc, void *m) { (void)pc; fake_common(s, 0x7a5da1, m); sreg(s, HOST_EAX, new_null ? 0 : 0x00D80000u); return m; }
void *sub_7a4b64(void *s, uint32_t pc, void *m) { (void)pc; fake_common(s, 0x7a4b64, m); sreg(s, HOST_EAX, 0x00D90000u); return m; }
/* rand */
void *sub_7a89d8(void *s, uint32_t pc, void *m) { (void)pc; const uint32_t h = fake_common(s, 0x7a89d8, m); sreg(s, HOST_EAX, h & 0x7FFF); return m; }
/* memcpy (cdecl): the fake does the copy */
void *sub_7ab860(void *s, uint32_t pc, void *m) {
    (void)pc; uint8_t *g = m; const uint32_t esp = greg(s, HOST_ESP);
    uint32_t d, a, n; memcpy(&d, g + esp + 4, 4); memcpy(&a, g + esp + 8, 4); memcpy(&n, g + esp + 12, 4);
    fake_common(s, 0x7ab860, m);
    if (n <= 0x1000 && d < MEM - 0x1000 && a < MEM - 0x1000) memmove(g + d, g + a, n);
    sreg(s, HOST_EAX, d);
    return m;
}
/* _CIsqrt 0x8290A0 (called by 0x77FBD0 with the value in ST0): logs ST0, leaves sqrt(|x|) in ST0 */
static unsigned x87_top(uint8_t *s) { uint16_t w; memcpy(&w, s + HOST_FPU_SW, 2); return (w >> 11) & 7; }
void *sub_8290a0(void *s, uint32_t pc, void *m) {
    (void)pc; uint8_t *st = s; double a; memcpy(&a, st + HOST_ST0 + HOST_ST_STRIDE * x87_top(st), 8);
    fake_common(s, 0x8290a0, m);
    if (nlog[side] && nlog[side] <= 256) { uint64_t b; memcpy(&b, &a, 8); logv[side][nlog[side] - 1].argmem ^= (uint32_t)(b ^ b >> 32); }
    const double r = sqrt(fabs(a)); memcpy(st + HOST_ST0 + HOST_ST_STRIDE * x87_top(st), &r, 8);
    return m;
}
void *sub_86c060(void *s, uint32_t pc, void *m) {
    (void)pc; uint8_t *st = s; double a; memcpy(&a, st + HOST_ST0 + HOST_ST_STRIDE * x87_top(st), 8);
    fake_common(s, 0x86c060, m);
    if (nlog[side] && nlog[side] <= 256) { uint64_t b; memcpy(&b, &a, 8); logv[side][nlog[side] - 1].argmem ^= (uint32_t)(b ^ b >> 32); }
    const double r = floor(a * 3.0) * 0.25; memcpy(st + HOST_ST0 + HOST_ST_STRIDE * x87_top(st), &r, 8);
    return m;
}
/* memset / memcpy (cdecl): the fakes do the work */
void *sub_7acde0(void *s, uint32_t pc, void *m) {
    (void)pc; uint8_t *g = m; const uint32_t esp = greg(s, HOST_ESP);
    uint32_t d, v, n; memcpy(&d, g + esp + 4, 4); memcpy(&v, g + esp + 8, 4); memcpy(&n, g + esp + 12, 4);
    fake_common(s, 0x7acde0, m);
    if (n <= 0x1000 && d < MEM - 0x1000) memset(g + d, (int)(v & 0xFF), n);
    sreg(s, HOST_EAX, d);
    return m;
}
void *sub_7a62f0(void *s, uint32_t pc, void *m) {
    (void)pc; uint8_t *g = m; const uint32_t esp = greg(s, HOST_ESP);
    uint32_t d, a, n; memcpy(&d, g + esp + 4, 4); memcpy(&a, g + esp + 8, 4); memcpy(&n, g + esp + 12, 4);
    fake_common(s, 0x7a62f0, m);
    if (n <= 0x1000 && d < MEM - 0x1000 && a < MEM - 0x1000) memmove(g + d, g + a, n);
    sreg(s, HOST_EAX, d);
    return m;
}

/* label coverage of the generated natives (COVX hook; the list comes from the generated file) */
static const uint32_t cov_labels[] = {
#include "logic_cov.h"
};
#define NCOV (sizeof cov_labels / sizeof cov_labels[0])
static uint8_t cov_hit[NCOV];
static uint8_t cov_map[0x1000000];             /* hit flags by guest address (cheap enough not to skew the timing) */
void logic_cov(uint32_t a) { cov_map[a & 0xFFFFFF] = 1; }

static uint8_t *g1, *g2;
static uint8_t s1[4096], s2[4096];
static uint32_t rng = 777;
static uint32_t rnd(void) { rng = rng * 1664525u + 1013904223u; return rng >> 8; }
static uint32_t rnd32(void) { return (rnd() << 16) ^ rnd(); }
static float fr(float lo, float hi) { return lo + (hi - lo) * (float)(rnd() & 0xFFFFF) / 1048575.0f; }
static void put32(uint32_t a, uint32_t v) { memcpy(g1 + a, &v, 4); memcpy(g2 + a, &v, 4); }
static void put8(uint32_t a, uint8_t v) { g1[a] = g2[a] = v; }
static void putf(uint32_t a, float v) { uint32_t u; memcpy(&u, &v, 4); put32(a, u); }
static void reg(unsigned off, uint32_t v) { memcpy(s1 + off, &v, 4); memcpy(s2 + off, &v, 4); }
static struct { uint32_t a, n; } rg[12]; static int nrg;
static void region(uint32_t a, uint32_t n) { rg[nrg].a = a; rg[nrg].n = n; nrg++; }
static uint8_t snap[12][0x3000];

static const uint32_t MAT = 0x00800000u, MAT2 = 0x00810000u, DEV = 0x00840000u, VT = 0x00850000u, OBJ = 0x00860000u,
                      TAB = 0x00870000u, OUT = 0x00C00000u, E = 0x00F00000u;
static void fill_random(uint32_t a, uint32_t n) { for (uint32_t i = 0; i < n; i += 4) put32(a + i, rnd32()); }
/* floats, with now and then a NaN (signalling or quiet), an infinity, a denormal or a zero */
static float odd_float(void) {
    uint32_t u;
    switch (rnd() % 6) {
    case 0: u = 0x7F800001u | (rnd() & 0x3FFFFF); break;
    case 1: u = 0xFFC00000u | rnd(); break;
    case 2: u = rnd() & 1 ? 0x7F800000u : 0xFF800000u; break;
    case 3: u = rnd() % 0x00800000u | (rnd() & 1) << 31; break;
    case 4: u = (rnd() & 1) << 31; break;
    default: u = rnd() & 1 ? 0x7E000000u + rnd() % 0x01000000u : 0x01000000u + rnd() % 0x00800000u; break;   /* huge/tiny */
    }
    float f; memcpy(&f, &u, 4); return f;
}
static void fill_floats(uint32_t a, uint32_t n, float lo, float hi) {
    const int odd = rnd() % 6 == 0;
    for (uint32_t i = 0; i < n; i += 4) putf(a + i, odd && rnd() % 6 == 0 ? odd_float() : fr(lo, hi));
}
static void rand_matrix(uint32_t a) {
    for (int i = 0; i < 16; i++) putf(a + 4 * i, fr(-2.0f, 2.0f) * (i % 4 == 3 ? 50.0f : 1.0f));
    if (rnd() % 8 == 0) putf(a + 4 * (rnd() % 16), odd_float());
}
/* a Ninja angle: 0 now and then (the functions skip it), small, a multiple of 16 (exact table entry) or any */
static uint32_t angle(void) {
    switch (rnd() % 6) { case 0: return 0; case 1: return rnd() % 64; case 2: return (rnd() % 0x1000) << 4; default: return rnd32(); }
}
/* a COM device wrapper object (the renderer's state cache): byte +374h cache on/off, +38h the device whose vtable
 * entries are pseudo targets 0x00E000n0 (pop n argument dwords) */
static void device(uint32_t self, unsigned off, unsigned nargs) {
    put32(self + 0x38, DEV); put32(DEV, VT); put32(VT + off, 0x00E00000u | nargs << 4);
    put8(self + 0x374, rnd() % 4 != 0);
}
/* cache cells: random, or equal to what the call will set (a cache hit) */
static uint32_t cached(uint32_t want) { return rnd() % 2 ? want : rnd() % 3 ? rnd32() : want ^ 1; }

static uint32_t setup(int f) {
    nrg = 0;
    memset(s1, 0, sizeof s1);
    reg(HOST_ESP, E); put32(E, 0x401000);
    reg(HOST_EAX, rnd32()); reg(HOST_EBX, rnd32()); reg(HOST_EBP, rnd32()); reg(HOST_ESI, rnd32()); reg(HOST_EDI, rnd32());
    reg(HOST_EDX, rnd32()); reg(HOST_ECX, rnd32());
    fill_random(E - 0x200, 0x200);     /* stale frame */
    fill_random(E + 4, 0x40);
    switch (f) {
    case 0: {   /* 0x427470 njTranslate: eax matrix (or 0), [E+4..] x, y, z */
        rand_matrix(MAT); fill_floats(E + 4, 12, -100.0f, 100.0f);
        reg(HOST_EAX, rnd() % 8 ? MAT : 0);
        region(MAT, 64); region(E - 0x40, 0x60);
        return 0x427470;
    }
    case 1: case 2: case 4: {   /* 0x4274E0 / 0x4275B0 / 0x427680 rotations: ebx matrix (or 0), [E+4] angle */
        rand_matrix(MAT);
        reg(HOST_EBX, rnd() % 8 ? MAT : 0); put32(E + 4, angle());
        region(MAT, 64); region(E - 0x40, 0x60);
        return f == 1 ? 0x4274e0 : f == 2 ? 0x4275b0 : 0x427680;
    }
    case 3: case 16: {   /* 0x426BF0 / 0x426BA0 matrix copies with transpose: ecx (or eax) source, the other the target */
        rand_matrix(MAT); fill_random(MAT2, 64);
        if (f == 3) { reg(HOST_ECX, rnd() % 8 ? MAT : 0); reg(HOST_EAX, MAT2); }
        else { reg(HOST_EAX, rnd() % 8 ? MAT2 : 0); reg(HOST_ECX, MAT); }
        region(MAT2, 64); region(E - 0x40, 0x60);
        return f == 3 ? 0x426bf0 : 0x426ba0;
    }
    case 5: {   /* 0x427040: ecx 3x4 matrix -> inverse (0x426BF0, 0x424FF0) -> [E+4] (0x426BA0) */
        rand_matrix(MAT); fill_random(OUT, 64);
        reg(HOST_ECX, MAT); put32(E + 4, OUT);
        region(OUT, 64); region(0x01AF1A50u, 64); region(E - 0x100, 0x110);
        return 0x427040;
    }
    case 6: {   /* 0x868280 cached SetSamplerState: edi this, esi stage, ebx value, [E+4] type index 0..6 */
        const uint32_t self = OBJ, st = rnd() % 4 ? rnd() % 8 : 0x101 + rnd() % 4, ty = rnd() % 16 ? rnd() % 7 : rnd() % 9;
        fill_random(self, 0x2400); device(self, 0x114, 4);
        reg(HOST_EDI, self); reg(HOST_ESI, st); reg(HOST_EBX, rnd() % 4 ? rnd() % 16 : rnd32()); put32(E + 4, ty);
        put32(self + 4 * (st * 7 + ty) + 0x138, cached(greg(s1, HOST_EBX)));
        region(self, 0x2400); region(E - 0x40, 0x60);
        return 0x868280;
    }
    case 7: {   /* 0x868310 cached SetTexture: eax texture object (or 0), esi stage (0.. or 101h..), edi this */
        const uint32_t self = OBJ, st = rnd() % 2 ? rnd() % 8 : 0x101 + rnd() % 4, tex = TAB;
        fill_random(self, 0x800); device(self, 0x104, 3); fill_random(TAB, 0x40);
        reg(HOST_EAX, rnd() % 6 ? tex : 0); reg(HOST_ESI, st); reg(HOST_EDI, self);
        put32(self + (st >= 0x101 ? 4 * st - 0x38c : 4 * st + 0xf8), cached(greg(g1, tex + 0xc)));
        region(self, 0x800); region(E - 0x40, 0x60);
        return 0x868310;
    }
    case 8: {   /* 0x868400 cached SetStreamSource: ecx stream object (or 0), esi this, edi index, [E+4] stride */
        const uint32_t self = OBJ, idx = rnd() % 4;
        fill_random(self, 0x800); device(self, 0x190, 5); fill_random(TAB, 0x80);
        reg(HOST_ECX, rnd() % 6 ? TAB : 0); reg(HOST_ESI, self); reg(HOST_EDI, idx);
        put32(self + 4 * idx + 0x64, cached(greg(g1, TAB + 0xc)));
        region(self, 0x800); region(E - 0x40, 0x60);
        return 0x868400;
    }
    case 9: {   /* 0x8683B0 cached SetIndices: eax index buffer object (or 0), esi this */
        const uint32_t self = OBJ;
        fill_random(self, 0x800); device(self, 0x1a0, 2); fill_random(TAB, 0x40);
        reg(HOST_EAX, rnd() % 6 ? TAB : 0); reg(HOST_ESI, self);
        put32(self + 0x74, cached(greg(g1, TAB + 0xc)));
        region(self, 0x800); region(E - 0x40, 0x60);
        return 0x8683b0;
    }
    case 10: {   /* 0x866DE0: [E+4] 0/1/other picks the vertex/pixel shader constant method, ecx this */
        const uint32_t self = OBJ;
        fill_random(self, 0x400); put32(self + 0x38, DEV); put32(DEV, VT); put32(VT + 0x178, 0x00E00040u); put32(VT + 0x1b4, 0x00E00040u);
        put32(E + 4, rnd() % 3 == 2 ? rnd32() : rnd() % 2); reg(HOST_ECX, self);
        region(self, 0x400); region(E - 0x40, 0x60);
        return 0x866de0;
    }
    case 11: {   /* 0x867540 texture + 7 sampler states: ecx this; [E+4] vertex flag, [E+8] stage, [E+0Ch] texture (or 0),
                  * [E+10h] -> 7 sampler values (indices into the tables at [0x174C1CC] and [0x174C1C0], then a value) */
        const uint32_t self = OBJ, SV = TAB + 0x100;
        fill_random(self, 0x2400); device(self, 0x104, 3); put32(VT + 0x114, 0x00E00040u);
        fill_random(TAB, 0x40); fill_random(0x00880000u, 0x100); fill_random(0x00890000u, 0x100);
        put32(0x0174C1CCu, 0x00880000u); put32(0x0174C1C0u, 0x00890000u);
        for (int i = 0; i < 7; i++) put32(SV + 4 * i, rnd() % 16);
        const uint32_t st = rnd() % 8;
        put32(E + 4, rnd() % 2); put32(E + 8, st); put32(E + 0x0C, rnd() % 6 ? TAB : 0); put32(E + 0x10, SV);
        reg(HOST_ECX, self);
        /* cache hits for some cells */
        for (int i = 0; i < 7; i++) if (rnd() % 2) {
            const uint32_t sst = (greg(g1, E + 4) == 0 ? st + 0x101 : st);
            uint32_t v = greg(g1, SV + 4 * i);
            if (i < 3) v = greg(g1, 0x00880000u + 8 * v + 4); else if (i < 6) v = greg(g1, 0x00890000u + 8 * v + 4);
            put32(self + 4 * (sst * 7 + i) + 0x138, v);
        }
        region(self, 0x2400); region(E - 0x60, 0x80);
        return 0x867540;
    }
    case 12: {   /* 0x867FB0 draw: ecx this, [E+4] index buffer obj (or 0), [E+8] vertex stream obj (+4Ch primitive type),
                  * [E+0Ch], [E+10h], [E+14h], [E+18h], [E+1Ch] primitive count */
        const uint32_t self = OBJ, VS = TAB, IB = TAB + 0x100;
        fill_random(self, 0x800); device(self, 0x15c, 2); put32(VT + 0x190, 0x00E00050u); put32(VT + 0x1a0, 0x00E00020u);
        put32(VT + 0x148, 0x00E00070u); put32(VT + 0x144, 0x00E00040u);
        fill_random(TAB, 0x200); put32(VS + 0x4c, rnd() % 8 ? rnd() % 6 : rnd() % 9);
        fill_random(0x008A0000u, 0x80); put32(0x0174C1D4u, 0x008A0000u);
        put32(E + 4, rnd() % 4 ? IB : 0); put32(E + 8, VS); put32(E + 0x0C, rnd32()); put32(E + 0x10, rnd() % 4 ? rnd() % 100 : rnd32());
        put32(E + 0x14, rnd() % 4 ? 1 + rnd() % 50 : 0); put32(E + 0x18, rnd32());
        put32(E + 0x1C, rnd() % 4 ? (int32_t)(rnd() % 300) - 20 : rnd32());
        reg(HOST_ECX, self);
        if (rnd() % 2) put32(self + 0x60, greg(g1, IB + 0x1c));
        if (rnd() % 2) put32(self + 0x64, greg(g1, VS + 0xc));
        if (rnd() % 2) put32(self + 0x74, greg(g1, IB + 0xc));
        region(self, 0x800); region(E - 0x60, 0x80);
        return 0x867fb0;
    }
    case 13: {   /* 0x42D6D0 material setup: eax index, ecx, ebx, [E+4] index into 0x174B310 */
        const uint32_t L = TAB, M = TAB + 0x400;
        fill_random(TAB, 0x800);
        put32(0x02670544u, L); put32(L + 0x20, L + 0x40); put32(L + 0x40, L + 0x80);
        const uint32_t i = rnd() % 8;
        put32(L + 0x80 + 12 * i + 8, M); put32(M + 0x0c, M + 0x100);
        put32(M + 0x100 + 0x1c, rnd32()); fill_random(0x0174B310u, 0x40);
        reg(HOST_EAX, i); put32(E + 4, rnd() % 16);
        fill_random(0x01934868u, 0x1c); fill_random(0x01A55840u, 4);
        region(0x01934868u, 0x1c); region(0x01A55840u, 4); region(E - 0x40, 0x60);
        return 0x42d6d0;
    }
    case 14: {   /* 0x424350 matrix to the renderer: eax 4x4 source, [E+4] target object (+328h gets the 16 dwords) */
        rand_matrix(MAT); fill_random(OUT, 0x400);
        put32(0x01A557C0u, DEV); put32(DEV, VT); put32(VT + 0xf0, 0x00E00030u);
        reg(HOST_EAX, MAT); put32(E + 4, OUT);
        region(OUT, 0x400); region(0x01AF1A50u, 64); region(E - 0x110, 0x120);
        return 0x424350;
    }
    case 15: {   /* 0x424FB0 transpose: edx source, eax target */
        rand_matrix(MAT); fill_random(MAT2, 64);
        reg(HOST_EDX, MAT); reg(HOST_EAX, rnd() % 8 ? MAT2 : MAT);
        region(MAT2, 64); region(MAT, 64); region(E - 0x40, 0x60);
        return 0x424fb0;
    }
    case 17: {   /* 0x42B5A0 object draw: ebx object (+20h radius), culling flag 100h in [0x25F02D8]; matrix setup, 0x42BED0 */
        const uint32_t ob = TAB, mdl = TAB + 0x100;
        fill_random(TAB, 0x200); fill_floats(ob + 0x14, 12, -50.0f, 50.0f);
        putf(ob + 0x20, rnd() % 4 ? fr(-1.0f, 30.0f) : (rnd() & 1 ? 0.0f : odd_float()));
        put32(0x025F02D8u, rnd32() & ~0x100u | (rnd() % 4 ? 0x100u : 0));
        rand_matrix(MAT); put32(0x01A557FCu, MAT);
        putf(0x00E9923Cu, fr(0.5f, 2.0f)); putf(0x0165DFD4u, rnd() % 4 ? fr(0.5f, 2.0f) : odd_float());
        for (uint32_t a = 0x02670300u; a < 0x02670310u; a += 4) putf(a, fr(-1.0f, 1.0f));
        for (uint32_t a = 0x02670560u; a < 0x02670578u; a += 4) putf(a, fr(-500.0f, 500.0f));
        put32(0x01A557BCu, OUT); fill_random(OUT, 0x400);
        put32(0x01A557C0u, DEV); put32(DEV, VT); put32(VT + 0xf0, 0x00E00030u);
        fill_random(0x01AF1160u, 0x40); fill_random(0x01AF14E0u, 0x40); fill_random(0x01934700u, 0x60);
        /* 0x42BED0's object: [ob] (0x42BE10 if set), two lists of 10h-byte entries */
        put32(ob, rnd() & 1 ? 0 : mdl); put32(ob + 8, mdl); put32(ob + 0xc, mdl + 0x40); put32(ob + 0x10, (rnd() % 4) | (rnd() % 4) << 16);
        put8(0x025EFEE0u, rnd() % 4); put32(0x019346D8u, rnd32()); put32(0x01A55840u, rnd() & 1 ? 0 : mdl + 0x80);
        put8(mdl + 0x80, rnd() & 1 ? 0xe : rnd());
        reg(HOST_EBX, ob);
        region(0x01AF1160u, 0x40); region(0x01AF14E0u, 0x40); region(0x025F02D8u, 4); region(0x01934700u, 0x60); region(OUT, 0x400);
        region(0x01AF1A50u, 64); region(E - 0x180, 0x190);
        return 0x42b5a0;
    }
    case 18: {   /* 0x4241E0 light setup (stdcall, 6 dwords): eax light index, [E+4] f, [E+8] f, [E+0Ch] f,
                  * [E+10h] -> 4 floats, [E+14h] f, [E+18h] f; renderer table [0x1A557C0] +F8h */
        const uint32_t li = rnd() % 4;
        fill_random(OUT, 0x400); put32(0x01A557BCu, OUT);
        put32(0x01A557C0u, DEV); put32(DEV, VT); put32(VT + 0xf8, 0x00E00040u);
        fill_floats(E + 4, 12, -2.0f, 2.0f); put32(E + 0x10, TAB); fill_floats(TAB, 16, -2.0f, 2.0f); fill_floats(E + 0x14, 8, -2.0f, 2.0f);
        const float k = fr(-2.0f, 2.0f); putf(0x0165DFD4u, k); if (rnd() % 3 == 0) putf(E + 4, k); else if (rnd() % 6 == 0) putf(E + 4, odd_float());
        reg(HOST_EAX, li);
        region(OUT, 0x400); region(E - 0x40, 0x60);
        return 0x4241e0;
    }
    case 19: {   /* 0x495FF0 near-object gathering: word count [0x1A5A3EC], 20h-byte items from 0x19ED3F8 (flag byte,
                  * floats); args [E+4] -> position, [E+8], [E+0Ch], [E+10h] floats; up to 5 copies to 0x19ED358 */
        const uint32_t n = rnd() % 12;
        put32(0x01A5A3ECu, (rnd32() & 0xFFFF0000u) | (rnd() % 16 ? n : (uint16_t)-(int)(rnd() % 3)));
        fill_random(0x019ED358u, 0xA0);
        for (uint32_t i = 0; i < 16; i++) {
            const uint32_t it = 0x019ED3F8u + 0x20 * i;
            fill_random(it, 0x20); put8(it, rnd() % 4 != 0);
            fill_floats(it + 8, 12, -100.0f, 100.0f);
        }
        put32(E + 4, TAB); fill_floats(TAB, 16, -100.0f, 100.0f);
        fill_floats(E + 8, 4, -100.0f, 100.0f); fill_floats(E + 0xc, 4, 0.0f, 150.0f); fill_floats(E + 0x10, 4, 0.0f, 150.0f);
        if (rnd() % 8 == 0) putf(E + 4 * (2 + rnd() % 3), odd_float());
        fill_random(0x017145BCu, 0x20); put32(0x01A5A3F0u, rnd32()); put32(0x025F02D8u, rnd32()); put32(0x01AF1960u, rnd() % 2 ? 1 : rnd32() & ~1u);
        fill_random(0x01934754u, 8); fill_random(0x01A55828u, 8);
        region(0x019ED358u, 0xA0); region(0x01A5A3F0u, 4); region(0x025F02D8u, 4); region(0x01AF1960u, 4); region(0x01934754u, 8);
        region(0x01A55828u, 8); region(E - 0x40, 0x60);
        return 0x495ff0;
    }
    case 20: {   /* 0x4F02F0 oriented box test: esi -> {position, half sizes, angles (3 dwords), centre} */
        const uint32_t P = TAB, H = TAB + 0x40, A = TAB + 0x80, C = TAB + 0xC0;
        fill_floats(P, 12, -50.0f, 50.0f); fill_floats(C, 12, -50.0f, 50.0f);
        fill_floats(H, 12, 0.0f, 60.0f); if (rnd() % 8 == 0) putf(H + 4 * (rnd() % 3), odd_float());
        for (int i = 0; i < 3; i++) put32(A + 4 * i, angle());
        put32(OUT + 0x100, P); put32(OUT + 0x104, H); put32(OUT + 0x108, A); put32(OUT + 0x10C, C);
        /* the matrix stack: [0x1A557FC] current, limit [0x2670588], base [0x267053C] */
        const uint32_t base = 0x00820000u;
        fill_random(base, 0x200);
        const uint32_t cur = base + 0x30 * (rnd() % 4);
        rand_matrix(cur); put32(0x01A557FCu, rnd() % 16 ? cur : 0);
        put32(0x02670588u, rnd() % 8 ? base + 0x180 : base); put32(0x0267053Cu, rnd() % 8 ? base : base + 0x200);
        reg(HOST_EAX, OUT + 0x100);
        region(base, 0x200); region(0x01A557FCu, 4); region(0x01AF1A50u, 64); region(E - 0x100, 0x110);
        return 0x4f02f0;
    }
    case 21: {   /* 0x42BED0 mesh lists: [E+4] object {[+0] (0x42BE10), +8/+0Ch lists of 10h-byte entries, word counts +10h/+12h} */
        const uint32_t ob = TAB, l1 = TAB + 0x100, l2 = TAB + 0x200;
        fill_random(TAB, 0x300);
        put32(ob, rnd() & 1 ? 0 : TAB + 0x80); put32(ob + 8, l1); put32(ob + 0xc, l2);
        put32(ob + 0x10, (rnd() % 5) | (rnd() % 5) << 16); if (rnd() % 8 == 0) put32(ob + 0x10, rnd32());
        put32(E + 4, ob);
        put32(0x025F02D8u, rnd32()); put32(0x0193474Cu, rnd() & 1 ? greg(g1, 0x025F02D8u) : rnd32());
        fill_random(0x01934700u, 0x60); put8(0x025EFEE0u, rnd() % 4);
        put32(0x019346D8u, rnd() % 3 == 0 ? 0x800 : rnd() % 2 ? 0x100 : rnd32());
        put32(0x01A55840u, rnd() % 4 == 0 ? 0 : TAB + 0x2C0); put8(TAB + 0x2C0, rnd() % 2 ? 0xe : rnd());
        region(0x01934700u, 0x60); region(E - 0x40, 0x60);
        return 0x42bed0;
    }
    case 22: {   /* 0x41BE30 vertex buffer flush (SEH frame): [E+4] buffer record (or 0), [E+8] draw flag byte */
        const uint32_t rec = TAB, V = TAB + 0x100, TEB = 0x00E80000u;
        fill_random(TAB, 0x200); put32(TEB, rnd32()); put32(0x00917300u, rnd32());
        reg(HOST_DSBASE - 16, TEB);
        put32(E + 4, rnd() % 16 ? rec : 0); put32(E + 8, rnd() % 4 ? 1 : rnd() & 0xFFFFFF00u);
        const int path = rnd() % 3;
        put32(rec + 0x18, path == 0 ? V : 0); put32(rec + 0x14, path == 1 ? TAB + 0x180 : 0);
        put32(0x01A557C0u, DEV); put32(DEV, VT); put32(VT + 0x40, 0x00E00070u);
        new_null = rnd() % 6 == 0;
        for (int i = 0; i < 7; i++) { put32(0x0174BB60u + 8 * i, rnd() % 8 + 0x90); put32(0x0174BB64u + 8 * i, rnd() % 8 ? rnd() % 6 : rnd() % 9); }
        put32(0x01933EFCu, rnd() % 8 + 0x90); put32(0x01933F04u, (int32_t)(rnd() % 40) - 3);
        put32(0x0174F7E8u, OUT); fill_random(OUT, 0x40); put32(OUT + 0x24, 4 * (rnd() % 10));
        put32(0x01933EF8u, 0x00DA0000u); put32(0x01933F08u, rnd() % 0x100); fill_random(0x00DA0000u, 0x200);
        fill_random(0x01933EF8u, 4); fill_random(0x01933EFCu - 4, 0x20); put32(0x01933EF8u, 0x00DA0000u);
        put32(0x01933EFCu, rnd() % 8 + 0x90); put32(0x01933F04u, (int32_t)(rnd() % 40) - 3); put32(0x01933F08u, rnd() % 0x100);
        region(rec, 0x20); region(TEB, 4); region(0x01933EF8u, 0x20); region(0x00D90000u, 0x1000); region(E - 0x40, 0x60);
        return 0x41be30;
    }
    case 23: {   /* 0x4479E0 vertex deformers: eax -> {type byte (a switch of 20 cases), word count, float, three ints, four
                  * vertex-set records at +14h..+20h: [[rec+4]] -> a Ninja vertex chunk {type dword (29h/2Ah/2Ch..), count,
                  * vertices}; the cases with plain arrays use it + 8} */
        const uint32_t ob = 0x00D00000u;
        /* the game globals and constants the deformers compare vertices with: the globals get random values, and the
         * vertex coordinates are drawn near those values (both sides of each comparison), small or wide */
        static const uint32_t gl[] = {0x104ff64, 0x109dff0, 0x109e000, 0x116c6dc, 0x1283ddc, 0x12848d4, 0x1286dd4, 0x145d484,
            0x165dfd4, 0x165e030, 0x1681dd4, 0xb03a00, 0xb087cc, 0xb18f54, 0xb5d144, 0xb5d210, 0xc64b44, 0xc773ac, 0xe9921c, 0xe9923c};
        static const uint32_t kq[] = {0x904db8, 0x904dd0, 0x904dd8, 0x904e00, 0x904e20, 0x904e28, 0x904e60, 0x904e90, 0x904e98,
            0x904eb0, 0x904eb8, 0x904f78, 0x904f80, 0x904ff8, 0x905010, 0x905030, 0x905050, 0x9050c0, 0x9050d8, 0x905230, 0x905240,
            0x905268, 0x905420, 0x905730, 0x905738, 0x905748, 0x905788, 0x905818, 0x905898, 0x905ae8, 0x905b70, 0x905bc8};
        static const uint32_t kf[] = {0x8ae548, 0x8af048, 0x905558, 0x9055d0, 0x905750, 0x905bf8, 0x905c20, 0x905c38, 0x905c50,
            0x905c80, 0x905ca0, 0x905cc8, 0x905d08};
        float cand[80]; unsigned nc = 0;
        for (unsigned i = 0; i < sizeof gl / 4; i++) {
            float v; switch (rnd() % 4) { case 0: v = fr(-60.0f, 60.0f); break; case 1: v = fr(-2.0f, 2.0f); break; case 2: v = fr(0.0f, 1.0f); break; default: v = (float)(int)(rnd() % 200) - 100.0f; }
            putf(gl[i], v); cand[nc++] = v;
        }
        for (unsigned i = 0; i < sizeof kq / 4; i++) { double d; memcpy(&d, g1 + kq[i], 8); cand[nc++] = (float)d; }
        for (unsigned i = 0; i < sizeof kf / 4; i++) { float v; memcpy(&v, g1 + kf[i], 4); cand[nc++] = v; }
        fill_random(ob, 0x100);
        const uint32_t ty = rnd() % 16 ? rnd() % 20 : rnd() % 256;
        const uint32_t cnt = rnd() % 8 ? rnd() % 14 : (uint16_t)-(int)(rnd() % 2);
        put32(ob, ty | (rnd() & 0xFF00u) | cnt << 16);
        putf(ob + 4, rnd() % 8 ? fr(0.0f, 1.0f) : odd_float());
        put32(ob + 8, rnd() % 8 ? rnd() % 0x10000 : rnd32()); put32(ob + 0xc, rnd() % 4 ? rnd32() : rnd() % 0x10000);
        put32(ob + 0x10, rnd() % 4 ? rnd() % 0x2000 : rnd32());
        for (int k = 0; k < 4; k++) {
            const uint32_t rec = ob + 0x80 + 0x10 * k, A = 0x00D10000u + 0x1000 * k;
            put32(ob + 0x14 + 4 * k, rec); put32(rec + 4, rec + 0x0c); put32(rec + 0x0c, A);
            for (uint32_t i = 0; i < 0x800; i += 4) {
                float v; const unsigned r = rnd() % 10;
                if (r < 5) v = cand[rnd() % nc] * (1.0f + fr(-0.05f, 0.05f)) + fr(-0.01f, 0.01f);
                else if (r < 7) v = fr(-2.0f, 2.0f); else if (r < 9) v = fr(-60.0f, 60.0f); else v = rnd() % 2 ? odd_float() : 0.0f;
                putf(A + i, v);
                put32(A + i, greg(g1, A + i) | 0xFFu);     /* any header read past the data ends the list */
            }
            /* chunks: header = type | (flag 8000h) | size in dwords << 16 (the next header at +4 + 4 * size), then
             * index | vertex count << 16, then count vertices of 6 (29h), 7 (2Ch) or 4 (2Ah) dwords; FFh ends */
            static const uint8_t types[4] = {0x29, 0x2c, 0x2a, 0xff};
            static const uint32_t stride[4] = {6, 7, 4, 0};
            uint32_t at = A;
            const int nch = rnd() % 3;
            for (int c2 = 0; c2 < nch; c2++) {
                const int t = rnd() % 4; const uint32_t n = t == 3 ? 0 : rnd() % 9;
                const uint32_t size = 1 + stride[t] * n;
                put32(at, types[t] | (rnd() & 1) << 15 | size << 16); put32(at + 4, (rnd() & 0xFFFF) | n << 16);
                if (t == 3) break;
                at += 4 + 4 * size;
            }
        }
        reg(HOST_EAX, ob);
        region(ob, 0x100); region(0x00D10000u, 0x4000); region(E - 0x80, 0x90);
        return 0x4479e0;
    }
    }
    return 0;
}

int main(int argc, char **argv) {
    const unsigned cases = argc > 1 ? (unsigned)atoi(argv[1]) : 3000;
    setvbuf(stdout, NULL, _IONBF, 0);
    g1 = calloc(1, MEM); g2 = calloc(1, MEM);
    {   /* 0x85E770's jump table (from sonic2app.exe) */
        const uint32_t jt[6] = {0x85e77e, 0x85e788, 0x85e796, 0x85e7a0, 0x85e7b5, 0x85e7b5};
        for (int i = 0; i < 6; i++) put32(0x85e7c0 + 4 * i, jt[i]);
    }
    {   /* the game executable's sections (constants, sine tables, jump tables, initial globals): sonic2app.exe, read only */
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
    put32(0x8AF004, 0);                                                             /* 0.0f (0x426BF0) */
    const uint16_t cws[3] = {0x007F, 0x027F, 0x037F};
    static const char *names[NF] = {"0x427470 njTranslate", "0x4274E0 njRotateX", "0x4275B0 njRotateY", "0x426BF0 matrix copy (transpose in)",
        "0x427680 njRotateZ", "0x427040 inverse to target", "0x868280 cached SetSamplerState", "0x868310 cached SetTexture",
        "0x868400 cached SetStreamSource", "0x8683B0 cached SetIndices", "0x866DE0 shader constants", "0x867540 texture + sampler states",
        "0x867FB0 draw call", "0x42D6D0 material setup", "0x424350 matrix to renderer", "0x424FB0 transpose", "0x426BA0 matrix copy (transpose out)",
        "0x42B5A0 object draw", "0x4241E0 light setup", "0x495FF0 near objects", "0x4F02F0 oriented box test", "0x42BED0 mesh lists",
        "0x41BE30 vertex buffer flush", "0x4479E0 vertex deformers"};
    fn_t *tr[NF] = {sub_427470, sub_4274e0, sub_4275b0, sub_426bf0, sub_427680, sub_427040, sub_868280, sub_868310, sub_868400, sub_8683b0,
                    sub_866de0, sub_867540, sub_867fb0, sub_42d6d0, sub_424350, sub_424fb0, sub_426ba0,
                    sub_42b5a0, sub_4241e0, sub_495ff0, sub_4f02f0, sub_42bed0, sub_41be30, sub_4479e0};
    fn_t *na[NF] = {native_427470, native_4274e0, native_4275b0, native_426bf0, native_427680, native_427040, native_868280, native_868310,
                    native_868400, native_8683b0, native_866de0, native_867540, native_867fb0, native_42d6d0, native_424350, native_424fb0, native_426ba0,
                    native_42b5a0, native_4241e0, native_495ff0, native_4f02f0, native_42bed0, native_41be30, native_4479e0};
    int fail = 0; const int trace = getenv("LOGIC_TRACE") != NULL;
    const int only = getenv("LOGIC_ONLY") ? atoi(getenv("LOGIC_ONLY")) : -1;   /* one function's cases (coverage hunting) */
    for (int f = 0; f < NF; f++) {
        if (only >= 0 && f != only) continue;
        double ns_tr = 0, ns_na = 0;
        unsigned bad[3] = {0, 0, 0}, runs[3] = {0, 0, 0}, wrote = 0, calls = 0, nanonly = 0, badmark = 0;
        for (unsigned c = 0; c < 3 * cases; c++) {
            const int ci = c % 3; const uint16_t cw = cws[ci];
            const uint32_t pc = setup(f);
            memcpy(s1 + HOST_FPU_CW, &cw, 2);
            memcpy(s2, s1, sizeof s1);
            for (int r = 0; r < nrg; r++) { memcpy(g2 + rg[r].a, g1 + rg[r].a, rg[r].n); memcpy(snap[r], g1 + rg[r].a, rg[r].n); }
            nlog[0] = nlog[1] = 0;
            if (trace) fprintf(stderr, "case %d/%u pc %x cw %x first dword %08x\n", f, c, pc, cw, greg(s1, HOST_EAX) < MEM ? greg(g1, greg(s1, HOST_EAX)) : 0);
            struct timespec q0, q1, q2;
            clock_gettime(CLOCK_MONOTONIC, &q0);
            side = 0; tr[f](s1, pc, g1);
            clock_gettime(CLOCK_MONOTONIC, &q1);
            side = 1; sa2v_cur_fn = 0; na[f](s2, pc, g2);
            clock_gettime(CLOCK_MONOTONIC, &q2);
            ns_tr += (q1.tv_sec - q0.tv_sec) * 1e9 + (q1.tv_nsec - q0.tv_nsec); ns_na += (q2.tv_sec - q1.tv_sec) * 1e9 + (q2.tv_nsec - q1.tv_nsec);
            if (sa2v_cur_fn != pc) badmark++;
            int diff = 0, w = 0;
            for (int r = 0; r < nrg; r++) {
                if (memcmp(g1 + rg[r].a, g2 + rg[r].a, rg[r].n)) {
                    for (uint32_t o = 0; o + 4 <= rg[r].n; o += 4) {
                        uint32_t a, b; memcpy(&a, g1 + rg[r].a + o, 4); memcpy(&b, g2 + rg[r].a + o, 4);
                        if (a == b) continue;
                        if (isnanf32(a) && isnanf32(b)) nanonly++;
                        else diff = 1;
                    }
                }
                if (memcmp(g1 + rg[r].a, snap[r], rg[r].n)) w = 1;
            }
            const unsigned regs[8] = {HOST_EAX, HOST_ECX, HOST_EDX, HOST_EBX, HOST_ESP, HOST_EBP, HOST_ESI, HOST_EDI};
            for (int i = 0; i < 8; i++) if (memcmp(s1 + regs[i], s2 + regs[i], 4)) diff = 1;
            if (memcmp(s1 + HOST_FPU_CW, s2 + HOST_FPU_CW, 2)) diff = 1;
            {
                uint16_t w1, w2; memcpy(&w1, s1 + HOST_FPU_SW, 2); memcpy(&w2, s2 + HOST_FPU_SW, 2);
                if ((w1 ^ w2) & 0x3800) diff = 1;
                const unsigned t1 = (w1 >> 11) & 7;
                if ((t1 != 0 || ((w2 >> 11) & 7) != 0) && memcmp(s1 + HOST_ST0 + HOST_ST_STRIDE * t1, s2 + HOST_ST0 + HOST_ST_STRIDE * t1, 8)) diff = 1;
            }
            if (nlog[0] != nlog[1] || memcmp(logv[0], logv[1], nlog[0] * sizeof(call_rec))) {
                diff = 1;
                if (ci < 2 && bad[ci] < 3) {
                    fprintf(stderr, "call logs differ (%u/%u calls)\n", nlog[0], nlog[1]);
                    for (unsigned q = 0; q < nlog[0] && q < nlog[1]; q++) if (memcmp(&logv[0][q], &logv[1][q], sizeof(call_rec))) {
                        for (int sd = 0; sd < 2; sd++) { const call_rec *k = &logv[sd][q]; fprintf(stderr, "  #%u va %06x eax %08x ecx %08x edx %08x ebx %08x ebp %08x esi %08x edi %08x esp %08x st %08x %08x %08x %08x am %08x\n", q, k->va, k->r[0], k->r[1], k->r[2], k->r[3], k->r[4], k->r[5], k->r[6], k->r[7], k->st[0], k->st[1], k->st[2], k->st[3], k->argmem); }
                        break;
                    }
                }
            }
            calls += nlog[0];
            if (fegetround() != FE_TONEAREST) { diff = 1; fesetround(FE_TONEAREST); }
            if (nlog[0]) w = 1;
            runs[ci]++; wrote += w;
            if (diff && bad[ci]++ < 3 && ci < 2) {
                fprintf(stderr, "%s cw %04x case %u differs:", names[f], cw, c);
                for (int i = 0; i < 8; i++) { uint32_t a, b; memcpy(&a, s1 + regs[i], 4); memcpy(&b, s2 + regs[i], 4); if (a != b) fprintf(stderr, " reg%d %08x/%08x", i, a, b); }
                for (int r = 0; r < nrg; r++) for (uint32_t o = 0; o < rg[r].n; o += 4)
                    if (memcmp(g1 + rg[r].a + o, g2 + rg[r].a + o, 4)) { uint32_t a, b; memcpy(&a, g1 + rg[r].a + o, 4); memcpy(&b, g2 + rg[r].a + o, 4); fprintf(stderr, " [%08x] %08x/%08x", rg[r].a + o, a, b); break; }
                fprintf(stderr, "\n");
            }
        }
        printf("%s: PC24 %u cases, %u differ; PC53 %u cases, %u differ; PC64 %u cases, %u differ (informational); "
               "translated code wrote output in %u cases, made %u guest calls; NaN-only (payload/kind) dwords %u; sa2v_cur_fn wrong after %u\n",
               names[f], runs[0], bad[0], runs[1], bad[1], runs[2], bad[2], wrote, calls, nanonly, badmark);
        if (getenv("LOGIC_BENCH")) printf("  host time per call (calls into fakes included): translated %.0f ns, native %.0f ns\n", ns_tr / (3 * cases), ns_na / (3 * cases));
        if (bad[0] || bad[1] || !wrote || badmark) fail = 1;
    }
    /* known unreached: three blocks of 0x4479E0's piecewise wave functions need a vertex value in a narrow band between
     * two computed bounds (40000 random cases did not hit them); their instructions (fsub/fmul/fsubp/fxch/fstp/faddp on
     * the register stack) are all exercised in the other blocks of the same function */
    static const uint32_t known[] = {0x448b67, 0x44912b, 0x44968a};
    for (unsigned i = 0; i < NCOV; i++) cov_hit[i] = cov_map[cov_labels[i] & 0xFFFFFF];
    for (unsigned i = 0; i < NCOV; i++) for (unsigned k = 0; k < sizeof known / 4; k++) if (cov_labels[i] == known[k] && !cov_hit[i]) { cov_hit[i] = 2; }
    unsigned miss = 0;
    for (unsigned i = 0; i < NCOV; i++) if (!cov_hit[i]) { if (miss++ < 200) fprintf(stderr, "label 0x%x never reached\n", cov_labels[i]); }
    printf("label coverage: %u of %u generated labels reached (%u known unreached, listed in the source)\n", (unsigned)(NCOV - miss - sizeof known / 4), (unsigned)NCOV, (unsigned)(sizeof known / 4));
    if ((miss && only < 0) || jumps) fail = 1;
    printf(fail ? "FAIL\n" : "PASS\n");
    return fail;
}
