/* Differential test: the natives of runtime/native/sa2v_native_logic3.c (built as native_*) against the translated guest
 * functions (current-pass host objects boot_<va>.sa2v.host.o, SA2V_LIFT_DIR) on random inputs, with the game
 * executable's sections loaded, at the control words the game uses (0x7F PC24, 0x27F PC53; 0x37F informational).
 * Compared: the guest memory regions each case names (the whole frame included), all eight registers, the x87 TOP /
 * ST0 and CW, and a log of every call (eight registers, eight stack dwords, a hash of the memory the stack dwords
 * point to). The callees are recording fakes shared by both sides; they also act on what they are given so that the
 * caller's use of their results is tested: 0x47EA90 returns zero or nonzero, 0x485620 scrambles eax/ecx/edx and,
 * driven by a hash of its call record, rewrites an item's flags, a type mask, a record's type word, the caller's
 * A-item slot [esp+0Ch], or its ebx / esi / edi; 0x47CD60 (polygon gathering) records its four float arguments.
 * Real translated callees shared by both sides: 0x774340, 0x77FBD0 (CheckDistance; a native in the game), 0x77FC30
 * and _CIsqrt 0x8290A0 with its CRT helpers (the CRT error handler 0x82C1B7 is a recording fake).
 * Label coverage: every COVX label of the natives must be reached.
 * Run: tools/x87sem/difftest/logic3_native_diff.sh [cases per function and control word] */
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
FN(485850) FN(5e3d90) FN(48baf0)
volatile uint8_t sa2v_preempt_flag;
volatile uint32_t sa2v_cur_fn;
void sa2v_preempt(void *s) { (void)s; }
void *__remill_function_return(void *s, uint32_t pc, void *m) { (void)s; (void)pc; return m; }
static unsigned jumps;
void *__remill_jump(void *s, uint32_t pc, void *m) { (void)s; fprintf(stderr, "unexpected jump to %08x\n", pc); jumps++; return m; }
void *__remill_function_call(void *s, uint32_t pc, void *m) { (void)s; fprintf(stderr, "unexpected indirect call to %08x\n", pc); jumps++; return m; }

#define NF 3
#define MEM (48u << 20)   /* the guest globals reach 0x2670588 */

typedef struct { uint32_t va, r[8], st[8], argmem; } call_rec;
static call_rec logv[2][512]; static unsigned nlog[2]; static int side;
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
    for (int a = 0; a < 8; a++) if (c.st[a] < MEM - 0x100) for (int i = 0; i < 0x40; i += 4) { uint32_t u; memcpy(&u, g + c.st[a] + i, 4); c.argmem = c.argmem * 31 + canon(u); }
    /* registers point into the item arrays: their memory too */
    for (int a = 0; a < 7; a++) if (c.r[a] < MEM - 0x100) for (int i = 0; i < 0x40; i += 4) { uint32_t u; memcpy(&u, g + c.r[a] + i, 4); c.argmem = c.argmem * 37 + canon(u); }
    if (nlog[side] < 512) logv[side][nlog[side]++] = c;
    h ^= h >> 13; h *= 0x5bd1e995u; h ^= h >> 15;
    sreg(s, HOST_ESP, greg(s, HOST_ESP) + 4);
    return h;
}
void *sub_47cd60(void *s, uint32_t pc, void *m) { (void)pc; fake_common(s, 0x47cd60, m); return m; }
void *sub_82c1b7(void *s, uint32_t pc, void *m) { (void)pc; fake_common(s, 0x82c1b7, m); return m; }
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
static uint32_t TBL_TYPES = 16;
#define TYPETAB 0x0171CA7Cu
void *sub_47ea90(void *s, uint32_t pc, void *m) {
    (void)pc; const uint32_t h = fake_common(s, 0x47ea90, m);
    sreg(s, HOST_EAX, h % 5 == 0 ? 0 : (h | 1)); sreg(s, HOST_ECX, h * 3); sreg(s, HOST_EDX, h * 5);
    return m;
}
static uint32_t IA, IB, CA, CB;   /* this case's item arrays and records */
void *sub_485620(void *s, uint32_t pc, void *m) {
    (void)pc; uint8_t *g = m; const uint32_t h = fake_common(s, 0x485620, m);
    sreg(s, HOST_EAX, h ^ 0x1234); sreg(s, HOST_ECX, h * 3); sreg(s, HOST_EDX, h * 5);
    const uint32_t v = h >> 8, sp = greg(s, HOST_ESP);   /* sp: the caller's esp after the return */
    switch (h % 16) {
    case 0: { const uint32_t a = IB + 0x30 * (v % 8) + 4; const uint32_t f = 1u << (v % 9); memcpy(g + a, &f, 4); break; }
    case 1: { const uint32_t a = IA + 0x30 * (v % 8) + 4; const uint32_t f = (v & 1) ? 0x10 : 1u << (v % 8); memcpy(g + a, &f, 4); break; }
    case 2: { const uint32_t a = TYPETAB + 4 * (v % TBL_TYPES); const uint32_t f = (v & 3) ? 0 : 1u << (v % 8); memcpy(g + a, &f, 4); break; }
    case 3: { const uint16_t t = (uint16_t)(v % TBL_TYPES); memcpy(g + (v & 1 ? CA : CB), &t, 2); break; }
    case 4: { uint32_t x; memcpy(&x, g + sp + 0xc, 4); x += 0x30; memcpy(g + sp + 0xc, &x, 4); break; }   /* the A-item slot */
    case 5: sreg(s, HOST_EDI, h * 7); break;
    case 6: sreg(s, HOST_EBX, greg(s, HOST_EBX) - 0x30); break;
    case 7: sreg(s, HOST_ESI, greg(s, HOST_ESI) + 0x30); break;
    default: break;
    }
    return m;
}

/* label coverage (COVX hook; the list comes from the native source) */
static const uint32_t cov_labels[] = {
#include "logic3_cov.h"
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
static void reg(unsigned off, uint32_t v) { memcpy(s1 + off, &v, 4); memcpy(s2 + off, &v, 4); }
static struct { uint32_t a, n; } rg[12]; static int nrg;
static void region(uint32_t a, uint32_t n) { rg[nrg].a = a; rg[nrg].n = n; nrg++; }
static void fill_random(uint32_t a, uint32_t n) { for (uint32_t i = 0; i < n; i += 4) put32(a + i, rnd32()); }
static uint32_t sparse_flags(void) {
    uint32_t f = 0;
    const unsigned k = rnd() % 3;
    for (unsigned i = 0; i < k; i++) f |= 1u << (rnd() % 8);
    if (rnd() % 7 == 0) f |= 0x10;
    if (rnd() % 9 == 0) f |= rnd32() & 0xFFFFFF00u;
    return f;
}

static float fr(float lo, float hi) { return lo + (hi - lo) * (float)(rnd() & 0xFFFFF) / 1048575.0f; }
static void putf(uint32_t a, float v) { uint32_t u; memcpy(&u, &v, 4); put32(a, u); }
static float getf(uint32_t a) { float v; memcpy(&v, g1 + a, 4); return v; }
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
static float maybe_odd(float v) { return rnd() % 40 == 0 ? odd_float() : v; }
/* odd values without infinities or huge magnitudes (a path distance of inf never ends the guest's segment walk) */
static float maybe_odd_finite(float v) {
    if (rnd() % 30) return v;
    uint32_t u;
    switch (rnd() % 4) {
    case 0: u = 0x7F800001u | (rnd() & 0x3FFFFF); break;
    case 1: u = 0xFFC00000u | rnd(); break;
    case 2: u = rnd() % 0x00800000u | (rnd() & 1) << 31; break;
    default: u = (rnd() & 1) << 31; break;
    }
    float f; memcpy(&f, &u, 4); return f;
}

static uint32_t setup(int f) {
    nrg = 0;
    memset(s1, 0, sizeof s1);
    const uint32_t E = 0x00F00000u + 4 * (rnd() % 4);   /* both alignments of the frame (and esp, -8) */
    reg(HOST_ESP, E);
    reg(HOST_EAX, rnd32()); reg(HOST_EBX, rnd32()); reg(HOST_EBP, rnd32()); reg(HOST_ESI, rnd32()); reg(HOST_EDI, rnd32());
    reg(HOST_EDX, rnd32()); reg(HOST_ECX, rnd32());
    fill_random(E - 0x100, 0x120);
    put32(E, 0x401000);
    if (f == 1) {   /* 0x5E3D90 path follower: eax -> {word flag, word count, +8 points}, [E+4] -> index, [E+8] -> t,
                     * [E+0Ch] distance, [E+10h] -> output position; 0x774340 point lookup, 0x77FBD0 distance (real) */
        const uint32_t H = 0x00870000u, PT = H + 0x100, IX = 0x00C00000u, TT = IX + 0x10, OV = IX + 0x20;
        const uint32_t cnt = 3 + rnd() % 8;   /* 0x774340 extrapolates past the end from points cnt-1 and cnt-3 */
        fill_random(H, 0x10); put16(H, rnd() % 8 ? 0 : (uint16_t)rnd()); put16(H + 2, (uint16_t)cnt); put32(H + 8, PT);
        float q[3] = {fr(-100.0f, 100.0f), fr(-100.0f, 100.0f), fr(-100.0f, 100.0f)};
        const int same = rnd() % 10 == 0;   /* repeated points: zero-length segments (not at the ends: past the last point
                                             * 0x774340 extrapolates the end segment, and a zero-length one there loops forever on both sides) */
        for (uint32_t i = 0; i < cnt + 2; i++) {
            for (int c = 0; c < 3; c++) { putf(PT + 12 * i + 4 * c, q[c]);   /* no odd values: huge points make the guest loop forever (both sides) */ if (!same || rnd() % 2 || i == 0 || i + 3 >= cnt) q[c] += (rnd() % 2 ? 1.0f : -1.0f) * fr(1.0f, 40.0f); }
        }
        put32(IX, (uint32_t)((int32_t)(rnd() % cnt) - 1));   /* -1 .. cnt-1: further out 0x774340 can return the same point twice (zero-length segment, endless walk on both sides) */ putf(TT, rnd() % 6 ? (rnd() % 5 ? fr(0.0f, 0.999f) : fr(-0.6f, 1.6f)) : 0.0f);   /* t = 1 past the end can loop forever at PC64 (both sides) */
        fill_random(OV, 0x10);
        putf(E + 0xc, rnd() % 8 == 0 ? 0.0f : rnd() % 3 ? maybe_odd_finite(fr(-120.0f, 120.0f)) : fr(-12.0f, 12.0f));
        if (rnd() % 10 == 0) { putf(TT, fr(1.0f, 1.5f)); putf(E + 0xc, -fr(0.0f, 5.0f)); }   /* backward walk ending past t = 1 */
        if (rnd() % 3 == 0) {   /* exact mode: axis-aligned integer segments (exact lengths), t and the distance on a
                                * coarse grid: ties in the compares (remaining distance == segment length, t == 1, ...) */
            float e[3] = {(float)(int)(rnd() % 9) - 4, (float)(int)(rnd() % 9) - 4, (float)(int)(rnd() % 9) - 4};
            for (uint32_t i = 0; i < cnt + 2; i++) {
                for (int c = 0; c < 3; c++) putf(PT + 12 * i + 4 * c, e[c]);
                e[rnd() % 3] += (float)(1 + rnd() % 4) * (rnd() % 2 ? 1.0f : -1.0f);
            }
            static const float tg[6] = {0.0f, 0.25f, 0.5f, 0.75f, 1.0f, 2.0f};
            putf(TT, tg[rnd() % 6]);
            putf(E + 0xc, (float)((int)(rnd() % 17) - 8));
            if (rnd() % 6 == 0) { uint32_t u = 0x7FC00000u | rnd(); float nf; memcpy(&nf, &u, 4); putf(rnd() % 2 ? TT : E + 0xc, nf); }
        }
        put32(E + 4, IX); put32(E + 8, TT); put32(E + 0x10, OV);
        reg(HOST_EAX, H);
        if (getenv("LOGIC_TRACE")) { fprintf(stderr, "  cnt %u idx %d t %g dist %g flag %04x pts", cnt, (int)greg(g1, IX), getf(TT), getf(E + 0xc), (unsigned)(g1[H] | g1[H + 1] << 8)); for (uint32_t i = 0; i < 3 * (cnt + 2); i++) fprintf(stderr, " %g", getf(PT + 4 * i)); fprintf(stderr, "\n"); }
        region(IX, 0x40); region(E - 0x100, 0x120);
        return 0x5e3d90;
    }
    if (f == 2) {   /* 0x48BAF0 polygon gathering: [E+4] -> sphere P (+0.. floats, +10h vector for 0x77FC30); record
                     * list [0x1A5A400] {+0 next, +8 id, +10h / +14h start nodes, +1Ch first slot, +24h count, +28h};
                     * id table [0x1A5A2DC] (count word [0x1DE9484], 0Ch-byte entries, id at +4); sorted node list
                     * {+0 next, +4 prev, +8 x, +0Ch y, +10h key z, +14h radius} with a sentinel before the first;
                     * results: pointers from 0x194F030, count [0x194715C] (at most 0C0h) */
        const uint32_t P = 0x00870000u, PL = 0x00B00000u, RL = 0x00B10000u, IT = 0x00B20000u;
        const int big = rnd() % 5 == 0;   /* 200+ nearby nodes: reaches the 0C0h result cap */
        const uint32_t K = big ? 200 + rnd() % 40 : rnd() % 14;
        const float sc = big ? 0.05f : 1.0f;
        float pc[3] = {fr(-100.0f, 100.0f), fr(-100.0f, 100.0f), fr(-100.0f, 100.0f)};
        fill_random(P, 0x20);
        putf(P + 0, maybe_odd(fr(0.0f, 20.0f))); putf(P + 4, pc[0]); putf(P + 8, pc[1]); putf(P + 0xc, maybe_odd(pc[2]));
        for (int c = 0; c < 3; c++) putf(P + 0x10 + 4 * c, maybe_odd(fr(-20.0f, 20.0f) * sc));
        fill_random(PL - 0x20, 0x20 * (K + 1));
        put32(PL - 0x20, 0); put32(PL - 0x20 + 4, PL - 0x20); putf(PL - 0x20 + 0x10, -1e30f);   /* sentinel */
        float key = pc[2] - fr(30.0f, 120.0f) * sc;
        for (uint32_t i = 0; i < K; i++) {
            const uint32_t n = PL + 0x20 * i;
            put32(n, i + 1 < K ? n + 0x20 : 0); put32(n + 4, i ? n - 0x20 : PL - 0x20);
            putf(n + 8, maybe_odd(pc[0] + fr(-60.0f, 60.0f) * sc)); putf(n + 0xc, maybe_odd(pc[1] + fr(-60.0f, 60.0f) * sc));
            key += rnd() % 5 ? fr(0.0f, 25.0f) * sc : 0.0f; putf(n + 0x10, rnd() % 50 ? key : odd_float());
            putf(n + 0x14, maybe_odd(fr(0.0f, 40.0f)));
        }
        const uint32_t NR = 1 + rnd() % 3, NI = big ? 4 : rnd() % 5;
        fill_random(RL, 0x40 * NR); fill_random(IT, 0x10 + 0xc * NI);
        for (uint32_t r = 0; r < NR; r++) {
            const uint32_t q = RL + 0x40 * r;
            put32(q, r + 1 < NR ? q + 0x40 : 0); put32(q + 8, rnd() % 4);
            const uint32_t i0 = K ? rnd() % K : 0, i1 = K && rnd() % 3 ? (i0 ? i0 - 1 : 0) : i0;
            put32(q + 0x10, K ? PL + 0x20 * i0 : PL - 0x20); put32(q + 0x14, K ? PL + 0x20 * i1 : PL - 0x20);
            putf(q + 0x28, maybe_odd(fr(-30.0f, 30.0f)));
        }
        for (uint32_t j = 0; j < NI; j++) put32(IT + 4 + 0xc * j, big ? j : rnd() % 4);
        put16(0x01DE9484u, (uint16_t)(big || rnd() % 10 ? NI : (uint32_t)-1));
        put32(0x01A5A2DCu, IT); put32(0x01A5A400u, rnd() % 10 ? RL : 0);
        if (!big && rnd() % 3 == 0) {   /* exact mode: zero vector (its length is 0), small integers everywhere, node keys
                                           * on the window bounds (r -/+ w -/+ P0) and radii that tie the distance test */
            putf(P + 0x10, 0.0f); putf(P + 0x14, 0.0f); putf(P + 0x18, 0.0f);
            const float p0 = (float)(rnd() % 4), r = (float)((int)(rnd() % 9) - 4), x = (float)((int)(rnd() % 5) - 2), y = (float)((int)(rnd() % 5) - 2);
            putf(P + 0, p0); putf(P + 4, x); putf(P + 8, y); putf(P + 0xc, r);
            const float w = (float)(rnd() % 4);
            for (uint32_t q = 0; q < NR; q++) putf(RL + 0x40 * q + 0x28, w);
            float key = r - w - p0 - 2.0f;
            for (uint32_t i = 0; i < K; i++) {
                const uint32_t n = PL + 0x20 * i;
                const float dx = (float)((int)(rnd() % 5) - 2), dy = (float)((int)(rnd() % 5) - 2);
                putf(n + 8, x + dx); putf(n + 0xc, y + dy);
                switch (rnd() % 4) { case 0: key = r - w - p0; break; case 1: key = r + w + p0; break; default: key += (float)(rnd() % 2); break; }
                putf(n + 0x10, key);
                const float dz = key - r;
                const float d2 = dx * dx + dy * dy + dz * dz;   /* exact: small integers */
                putf(n + 0x14, rnd() % 2 ? sqrtf(d2) - p0 : (float)(rnd() % 6));
                if (rnd() % 12 == 0) { uint32_t u = 0x7FC00000u | rnd(); float nf; memcpy(&nf, &u, 4); putf(n + 8 + 4 * (rnd() % 4), nf); }
            }
        }
        fill_random(0x0194F030u, 0x320); fill_random(0x0194715Cu, 4);
        put32(E + 4, P);
        region(0x0194715Cu, 4); region(0x0194F030u, 0x320); region(RL, 0x100); region(E - 0x100, 0x120);
        return 0x48baf0;
    }
    const uint32_t TA = 0x00860000u, TB = rnd() % 6 ? 0x00860100u : TA;
    const uint32_t HA = 0x00860200u, HB = TB == TA ? HA : 0x00860400u;
    CA = 0x00860300u; CB = TB == TA ? CA : 0x00860500u;
    IA = 0x00870000u; IB = TB == TA ? IA : 0x00874000u;
    fill_random(0x00860000u, 0x600); fill_random(IA, 0x400); fill_random(0x00874000u, 0x400);
    put32(TA + 0x34, HA); put32(HA + 0x2c, CA);
    put32(TB + 0x34, HB); put32(HB + 0x2c, CB);
    TBL_TYPES = rnd() % 4 ? 16 : 3;
    for (uint32_t t = 0; t < 16; t++) put32(TYPETAB + 4 * t, rnd() % 3 ? 0 : sparse_flags());
    const uint32_t big = rnd() % 10 == 0;
    const uint16_t na = (uint16_t)(rnd() % 4 == 0 ? rnd() % 2 : rnd() % (big ? 12 : 6)), nb = (uint16_t)(rnd() % 4 == 0 ? rnd() % 2 : rnd() % (big ? 12 : 6));
    put16(CA, (uint16_t)(rnd() % TBL_TYPES)); put16(CA + 6, na); put32(CA + 0xc, IA);
    if (CB != CA) { put16(CB, (uint16_t)(rnd() % TBL_TYPES)); put16(CB + 6, nb); put32(CB + 0xc, IB); }
    for (uint32_t i = 0; i < 12; i++) { put32(IA + 0x30 * i + 4, sparse_flags()); put32(0x00874000u + 0x30 * i + 4, sparse_flags()); }
    put32(E + 4, TA); put32(E + 8, TB);
    region(E - 0x100, 0x120); region(0x00860000u, 0x600); region(IA, 0x400); region(0x00874000u, 0x400); region(TYPETAB, 0x40);
    return 0x485850;
}

int main(int argc, char **argv) {
    const unsigned cases = argc > 1 ? (unsigned)atoi(argv[1]) : 3000;
    setvbuf(stdout, NULL, _IONBF, 0);
    alarm(120);   /* a native that loops (mutation checks) ends the run instead of hanging it */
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
    const uint16_t cws[3] = {0x007F, 0x027F, 0x037F};
    static const char *names[NF] = {"0x485850 collision pair loop", "0x5E3D90 path follower", "0x48BAF0 polygon gathering"};
    fn_t *tr[NF] = {sub_485850, sub_5e3d90, sub_48baf0};
    fn_t *na[NF] = {native_485850, native_5e3d90, native_48baf0};
    int fail = 0; const int trace = getenv("LOGIC_TRACE") != NULL;
    const int only = getenv("LOGIC_ONLY") ? atoi(getenv("LOGIC_ONLY")) : -1;
    for (int f = 0; f < NF; f++) {
        if (only >= 0 && f != only) continue;
        unsigned bad[3] = {0, 0, 0}, runs[3] = {0, 0, 0}, calls = 0, pairs = 0, badmark = 0, maxcalls = 0, nanonly = 0;
        const unsigned nc = f == 1 ? 4 * cases : cases;   /* 0x5E3D90: more cases for its rare clamps */
        for (unsigned c = 0; c < 3 * nc; c++) {
            const int ci = c % 3; const uint16_t cw = cws[ci];
            const uint32_t pc = setup(f);
            memcpy(s1 + HOST_FPU_CW, &cw, 2);
            memcpy(s2, s1, sizeof s1);
            nlog[0] = nlog[1] = 0;
            if (trace) fprintf(stderr, "case %d/%u cw %x: translated\n", f, c, cw);
            side = 0; sa2v_cur_fn = 0; tr[f](s1, pc, g1);
            if (trace) fprintf(stderr, "  native\n");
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
            {   /* x87: TOP and, when the stack is not empty, ST0 */
                uint16_t w1, w2; memcpy(&w1, s1 + HOST_FPU_SW, 2); memcpy(&w2, s2 + HOST_FPU_SW, 2);
                if ((w1 ^ w2) & 0x3800) diff = 1;
                const unsigned t1 = (w1 >> 11) & 7;
                if ((t1 != 0 || ((w2 >> 11) & 7) != 0) && memcmp(s1 + HOST_ST0 + HOST_ST_STRIDE * t1, s2 + HOST_ST0 + HOST_ST_STRIDE * t1, 8)) diff = 1;
            }
            if (fegetround() != FE_TONEAREST) { diff = 1; fesetround(FE_TONEAREST); }
            if (nlog[0] != nlog[1] || memcmp(logv[0], logv[1], nlog[0] * sizeof(call_rec))) diff = 1;
            calls += nlog[0]; if (nlog[0] > maxcalls) maxcalls = nlog[0];
            for (unsigned q = 0; q < nlog[0]; q++) if (logv[0][q].va == 0x485620) pairs++;
            runs[ci]++;
            if (diff && bad[ci]++ < 3 && ci < 2) {
                fprintf(stderr, "%s cw %04x case %u differs (calls %u/%u):", names[f], cw, c, nlog[0], nlog[1]);
                for (int i = 0; i < 8; i++) { uint32_t a = greg(s1, RO[i]), b = greg(s2, RO[i]); if (a != b) fprintf(stderr, " reg%d %08x/%08x", i, a, b); }
                for (int r = 0; r < nrg; r++) for (uint32_t o = 0; o + 4 <= rg[r].n; o += 4)
                    if (memcmp(g1 + rg[r].a + o, g2 + rg[r].a + o, 4)) { fprintf(stderr, " [%08x] %08x/%08x", rg[r].a + o, greg(g1, rg[r].a + o), greg(g2, rg[r].a + o)); break; }
                for (unsigned q = 0; q < nlog[0] && q < nlog[1]; q++) if (memcmp(&logv[0][q], &logv[1][q], sizeof(call_rec))) { fprintf(stderr, " first differing call #%u", q); break; }
                fprintf(stderr, "\n");
            }
        }
        printf("%s: PC24 %u cases, %u differ; PC53 %u cases, %u differ; PC64 %u cases, %u differ (informational); "
               "%u calls logged (%u pair calls, max %u in a case); NaN-only (payload/kind) dwords %u; sa2v_cur_fn wrong after %u\n",
               names[f], runs[0], bad[0], runs[1], bad[1], runs[2], bad[2], calls, pairs, maxcalls, nanonly, badmark);
        if (bad[0] || bad[1] || (f == 0 && (bad[2] || !pairs)) || badmark) fail = 1;
    }
    /* labels no input reaches: 0x5E4005 (0x5E3D90's backward walk, t' = (X + D) / L > 1 after the loop): the loop exits
     * with -D <= X, D <= 0 and X = L * T clamped to <= L, so X + D lies in [0, L]; non-finite values take the
     * unordered branch at 0x5E4003 instead */
    static const uint32_t unreachable[] = {0x5e4005};
    unsigned miss = 0;
    for (unsigned i = 0; i < NCOV; i++) {
        if (cov_map[cov_labels[i] & 0xFFFFFF]) continue;
        int known = 0;
        for (unsigned k = 0; k < sizeof unreachable / sizeof unreachable[0]; k++) if (cov_labels[i] == unreachable[k]) known = 1;
        if (known) { fprintf(stderr, "label 0x%x not reached (known unreachable)\n", cov_labels[i]); continue; }
        if (miss++ < 50) fprintf(stderr, "label 0x%x never reached\n", cov_labels[i]);
    }
    printf("label coverage: %u of %u labels reached or known unreachable (%u known unreachable)\n", (unsigned)(NCOV - miss), (unsigned)NCOV, (unsigned)(sizeof unreachable / sizeof unreachable[0]));
    if (miss || jumps) fail = 1;
    printf(fail ? "FAIL\n" : "PASS\n");
    return fail;
}
