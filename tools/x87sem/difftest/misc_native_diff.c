/* Differential test: native library routines (runtime/native/sa2v_native_misc.c, built as native_*) against the
 * translated guest functions (build/x87sem/lift/boot_<va>.sa2v.host.o) on random inputs. The game image's
 * sections are loaded into guest memory (the CRT memcpy reads its jump tables from .text). Run:
 * tools/x87sem/difftest/misc_native_diff.sh [CASES] (needs game-files/steam/sonic2app.exe.unpacked.exe, read only). */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <fenv.h>
#include "offsets_host.h"

typedef void *(*fn_t)(void *, uint32_t, void *);
void *native_7ab860(void *, uint32_t, void *);
void *native_783a30(void *, uint32_t, void *); void *native_783990(void *, uint32_t, void *);
void *native_8287c0(void *, uint32_t, void *); void *native_42d650(void *, uint32_t, void *);
void *native_42e660(void *, uint32_t, void *);
void *native_809420(void *, uint32_t, void *); void *native_80d160(void *, uint32_t, void *);
void *native_44a220(void *, uint32_t, void *);
void *native_8418b0(void *, uint32_t, void *); void *native_832da0(void *, uint32_t, void *);
void *native_853a30(void *, uint32_t, void *); void *native_8494d0(void *, uint32_t, void *);
void *native_831de0(void *, uint32_t, void *); void *native_7c75d0(void *, uint32_t, void *);
void *native_833e00(void *, uint32_t, void *); void *native_832970(void *, uint32_t, void *);
void *native_5f8fd0(void *, uint32_t, void *);
void *native_602200(void *, uint32_t, void *);

/* translated functions linked here: memcpy, its jump-table fragments and the SSE2 copy */
#define MEMCPY_PARTS(X) X(7ab860) X(7ab8f8) X(7ab924) X(7ab948) X(7ab9cb) X(7ab9b8) X(7ab9b0) X(7ab9a8) X(7ab9a0) \
    X(7ab998) X(7ab990) X(7ab988) X(7ab9e4) X(7ab9ec) X(7ab9f8) X(7aba0c) X(7aba84) X(7abaa8) X(7abad0) X(7abb24) \
    X(7abb2c) X(7abb34) X(7abb3c) X(7abb44) X(7abb4c) X(7abb54) X(7abb67) X(7abb80) X(7abb88) X(7abb98) X(7abbac) \
    X(7ae5ec) X(7ae565)
/* the shape morph 0x783A30, its jump-table cases and the key search it calls */
#define MORPH_PARTS(X) X(783990) X(783a30) X(783b65) X(783b72) X(783b87) X(783c07) X(783ba1) X(783bc3) X(783be5) X(42c2c0)
/* the camera classification 0x5F8FD0 and the leaf helpers / CRT routines it calls (0x7816B0, 0x6006C0 and the CRT
 * error reporter 0x82E49B are test fakes below) */
#define CAM_PARTS(X) X(5f8fd0) X(5f8f10) X(5f8f70) X(5f8fa0) X(8290a0) X(8290bd) X(82c288) X(82c1b7) X(82c215) \
    X(82c22c) X(8287c0) X(7816b0) X(6006c0) X(82e49b)
/* the event scheduler 0x602200: its jump-table fragments, the real 0x602B80, and fakes for every other callee */
#define EV_PARTS(X) X(602200) X(6023ce) X(6023dc) X(6023ee) X(602432) X(602476) X(602485) X(602854) X(6028e4) \
    X(6028f7) X(60290c) X(602b80) X(6b6e20) X(437960) X(799360) X(602ff0) X(442cf0) X(442d90) X(443480) X(604670) \
    X(603c60) X(602d40) X(604280) X(5fafb0) X(5fadd0) X(423c10) X(501000) X(501010)
#define DRAW_PARTS(X) X(42d650) X(42e660) X(42f640) X(42d340) X(42d500)
#define MOVIE_PARTS(X) X(809420) X(80a170) X(80d160) X(7a597f) X(44a220) X(42aab0) X(42ac30)
#define SOUND_PARTS(X) X(8418b0) X(832da0) X(833e00) X(843460) X(843400) X(842500) X(832970) X(501200) X(853a30) X(85210d) X(8494d0) X(831aa0) X(7acde0) X(832d40) X(7bdee0) X(501300) X(7ba902) X(7ba8ab) X(831de0) X(831c20) X(7c75d0) X(501400) X(501410) X(501420) X(501430)
/* the motion sampler 0x7816B0 and its channel calls 0x7827F0 / 0x782840 run in a second binary (built with
 * -DMISC_MOTION): the camera test above needs a fake 0x7816B0 under the same symbol */
#define MOTION_PARTS(X) X(7816b0) X(7827f0) X(782840) X(42c240) X(501100) X(501110) X(501120) X(501130) X(501140) \
    X(501150) X(501160) X(501170) X(501180)
#define DECL(v) void *sub_##v(void *, uint32_t, void *);
#ifndef MISC_MOTION
MEMCPY_PARTS(DECL)
MORPH_PARTS(DECL)
CAM_PARTS(DECL)
EV_PARTS(DECL)
DRAW_PARTS(DECL)
MOVIE_PARTS(DECL)
SOUND_PARTS(DECL)
#else
MOTION_PARTS(DECL)
void *native_7816b0(void *, uint32_t, void *); void *native_7827f0(void *, uint32_t, void *);
#endif
static const struct { uint32_t pc; fn_t f; } parts[] = {
#define ENT(v) {0x##v, sub_##v},
#ifndef MISC_MOTION
    MEMCPY_PARTS(ENT)
    MORPH_PARTS(ENT)
    CAM_PARTS(ENT)
    EV_PARTS(ENT)
    DRAW_PARTS(ENT)
    MOVIE_PARTS(ENT)
    SOUND_PARTS(ENT)
#else
    MOTION_PARTS(ENT)
#endif
};

volatile uint8_t sa2v_preempt_flag;
volatile uint32_t sa2v_cur_fn;                     /* the natives' profiling marks */
uint64_t __remill_undefined_64(void) { return 0; }  /* EMMS: the MMX / x87 registers become undefined */
struct f80_undef { uint64_t m; uint16_t e; };
struct f80_undef __remill_undefined_f80(void) { struct f80_undef r = {0, 0}; return r; }
void sa2v_preempt(void *s) { (void)s; }
void *__remill_function_return(void *s, uint32_t pc, void *m) { (void)s; (void)pc; return m; }
static void *dispatch(void *s, uint32_t pc, void *m, const char *what) {
    for (unsigned i = 0; i < sizeof parts / sizeof parts[0]; i++) if (parts[i].pc == pc) return parts[i].f(s, pc, m);
    fprintf(stderr, "unexpected %s to 0x%08x\n", what, pc);
    exit(3);
}
void *__remill_jump(void *s, uint32_t pc, void *m) { return dispatch(s, pc, m, "jump"); }
void *__remill_function_call(void *s, uint32_t pc, void *m) { return dispatch(s, pc, m, "call"); }
void *__remill_missing_block(void *s, uint32_t pc, void *m) { return dispatch(s, pc, m, "missing block"); }
void *__remill_error(void *s, uint32_t pc, void *m) { (void)s; (void)m; fprintf(stderr, "remill error at 0x%08x\n", pc); exit(3); }

/* x87 runtime pieces the lifted code needs (host versions of tools/x87sem/runtime/sa2v_x87_rt.c and
 * sa2v_fenv_shims.c, as in ninja2_native_diff.c) */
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
double sa2_df80_rint(double v) { return d_rint_rc(v, host_rc()); }
static int fe_from_x86(int x) { return (x & 1 ? FE_INVALID : 0) | (x & 4 ? FE_DIVBYZERO : 0) | (x & 8 ? FE_OVERFLOW : 0) | (x & 16 ? FE_UNDERFLOW : 0) | (x & 32 ? FE_INEXACT : 0); }
static int fe_to_x86(int f) { return (f & FE_INVALID ? 1 : 0) | (f & FE_DIVBYZERO ? 4 : 0) | (f & FE_OVERFLOW ? 8 : 0) | (f & FE_UNDERFLOW ? 16 : 0) | (f & FE_INEXACT ? 32 : 0); }
int sa2_x87_fetestexcept(int x86) { return fe_to_x86(fetestexcept(fe_from_x86(x86))); }
int sa2_x87_feraiseexcept(int x86) { return feraiseexcept(fe_from_x86(x86)); }
void *__remill_read_memory_f80_dbl(void *m, uint32_t a, uint8_t *out) {   /* as tools/x87sem/difftest/rt.c */
    long double ld = 0; memcpy(&ld, (uint8_t *)m + a, 10);
    double d = (double)ld; memset(out, 0, 16); memcpy(out, &d, 8); return m;
}

#define MEM 0x02800000u
static uint32_t rng = 12345;
static uint32_t rnd(void) { rng = rng * 1664525u + 1013904223u; return rng >> 8; }
static void put32(uint8_t *g, uint32_t a, uint32_t v) { memcpy(g + a, &v, 4); }
static uint32_t get32(const uint8_t *g, uint32_t a) { uint32_t v; memcpy(&v, g + a, 4); return v; }
static float fr(float lo, float hi) { return lo + (hi - lo) * (float)(rnd() & 0xFFFFF) / 1048575.0f; }
static uint32_t f2u(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }

static void load_image(uint8_t *g, const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) { perror(path); exit(2); }
    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *d = malloc((size_t)sz);
    if (fread(d, 1, (size_t)sz, f) != (size_t)sz) { perror("read"); exit(2); }
    fclose(f);
    uint32_t pe, ib; uint16_t ns, osz;
    memcpy(&pe, d + 0x3C, 4); memcpy(&ns, d + pe + 6, 2); memcpy(&osz, d + pe + 20, 2); memcpy(&ib, d + pe + 52, 4);
    for (unsigned i = 0; i < ns; i++) {
        const uint8_t *h = d + pe + 24 + osz + 40 * i;
        uint32_t vs, va, rs, ra;
        memcpy(&vs, h + 8, 4); memcpy(&va, h + 12, 4); memcpy(&rs, h + 16, 4); memcpy(&ra, h + 20, 4);
        uint32_t n = rs < vs ? rs : vs;
        if (ib + va + n <= MEM) memcpy(g + ib + va, d + ra, n);
    }
    free(d);
}

static const unsigned REGS[8] = {HOST_EAX, HOST_ECX, HOST_EDX, HOST_EBX, HOST_ESI, HOST_EDI, HOST_EBP, HOST_ESP};

static uint32_t cam_log[2][1024], cam_nlog, cam_run;
static float cam_pos[3], cam_dir[3], obj_pt[3];
static int obj_found;
static uint32_t mix(uint32_t h, uint32_t v) { h ^= v; h *= 16777619u; return h ^ (h >> 15); }
static uint32_t log_call(uint8_t *s, uint8_t *g, uint32_t pc, int nargs) {
    uint32_t h = 2166136261u ^ pc, esp = get32(s, HOST_ESP);
    for (int i = 0; i < 8; i++) h = mix(h, get32(s, REGS[i]));
    for (int i = 0; i < nargs; i++) h = mix(h, get32(g, esp + 4 + 4 * i));
    uint16_t sw; memcpy(&sw, s + HOST_FPU_SW, 2); h = mix(h, sw & 0x3800u);
    if (cam_nlog < 1024) cam_log[cam_run][cam_nlog++] = h;
    return h;
}

#ifndef MISC_MOTION
/* memcpy 0x7AB860: sizes 0..300 (and some up to 2100), dst/src alignments 0..15, disjoint and overlapping both ways */
static void test_memcpy(uint8_t *g1, uint8_t *g2, unsigned cases) {
    const uint32_t WIN = 0x00100000u, WSZ = 0x4000u, E = 0x00300000u;
    unsigned bad = 0, wrote = 0, kinds[4] = {0, 0, 0, 0}, sse = 0;
    for (unsigned c = 0; c < cases; c++) {
        const uint32_t n = c % 8 == 7 ? rnd() % 2100 : rnd() % 301;
        const int kind = rnd() % 4;                       /* 0 disjoint, 1 dst < src overlap, 2 dst > src overlap, 3 same */
        uint32_t src = WIN + 0x1000 + (rnd() & 0x3F0) + (rnd() & 15), dst;
        uint32_t d = n ? 1 + rnd() % n : 1;
        if (kind == 0) dst = WIN + 0x2000 + (rnd() & 0x3F0) + (rnd() & 15);
        else if (kind == 1) dst = src - d;
        else if (kind == 2) dst = src + d;
        else dst = src;
        if (c % 16 == 15) { dst = (dst & ~15u) | (src & 15); }   /* same alignment mod 16 more often (SSE2 path) */
        kinds[kind]++;
        const uint32_t sse2 = rnd() & 1;
        for (uint32_t i = 0; i < WSZ; i += 4) put32(g1, WIN + i, rnd() ^ (rnd() << 12));
        put32(g1, 0x01D19BA4u, sse2);
        put32(g1, E, 0x42E8EBu); put32(g1, E + 4, dst); put32(g1, E + 8, src); put32(g1, E + 12, n);
        memcpy(g2 + WIN, g1 + WIN, WSZ); memcpy(g2 + E - 0x100, g1 + E - 0x100, 0x200);
        put32(g2, 0x01D19BA4u, sse2);
        static uint8_t before[0x4000]; memcpy(before, g1 + WIN, WSZ);
        uint8_t s1[4096], s2[4096]; memset(s1, 0, sizeof s1);
        for (int i = 0; i < 7; i++) put32(s1, REGS[i], rnd());
        put32(s1, HOST_ESP, E);
        memcpy(s2, s1, sizeof s1);
        sub_7ab860(s1, 0x7ab860, g1);
        native_7ab860(s2, 0x7ab860, g2);
        int diff = memcmp(g1 + WIN, g2 + WIN, WSZ) != 0;
        for (int i = 0; i < 8; i++) if (memcmp(s1 + REGS[i], s2 + REGS[i], 4)) diff = 1;
        if (memcmp(before, g1 + WIN, WSZ)) wrote++;
        if (sse2 && n >= 256 && (dst & 15) == (src & 15) && !(dst > src && dst < src + n)) sse++;
        if (diff && bad < 5) {
            fprintf(stderr, "memcpy differs: dst %x src %x n %u sse2 %u:", dst, src, n, sse2);
            for (int i = 0; i < 8; i++) { uint32_t a, b; memcpy(&a, s1 + REGS[i], 4); memcpy(&b, s2 + REGS[i], 4); if (a != b) fprintf(stderr, " r%d %x/%x", i, a, b); }
            fprintf(stderr, "\n");
        }
        bad += diff;
    }
    printf("memcpy 0x7AB860: %u cases (disjoint %u, dst<src overlap %u, dst>src overlap %u, same %u; SSE2 path %u), "
           "%u differ; cases where the translated code wrote memory: %u\n", cases, kinds[0], kinds[1], kinds[2], kinds[3], sse, bad, wrote);
    if (bad) exit(1);
}

/* shape morph 0x783A30: random chunk lists (types 20h-2Dh and others, 0-20 vertices, FFh end), 1-8 keys per
 * array with increasing frames, either key array absent, big-endian or native key data, CW 0x7F / 0x27F, random
 * x87 TOP and random stale stack contents (the guest reads some uninitialised locals on the a1 == 0 / a3 == 0 paths) */
static void test_morph(uint8_t *g1, uint8_t *g2, unsigned cases) {
    const uint32_t WIN = 0x00100000u, WSZ = 0x40000u, E = 0x001F0000u;
    const uint32_t K1 = WIN, K2 = WIN + 0x100, D1 = WIN + 0x1000, D2 = WIN + 0x12000, CH = WIN + 0x30000;
    const uint32_t OUT = WIN + 0x38000, A6 = WIN + 0x3F000;
    unsigned bad[2] = {0, 0}, runs[2] = {0, 0}, rawbad = 0, raw = 0, wrote = 0, blended = 0, drv_runs = 0, drv_bad = 0;
    static uint8_t before[0x40000];
    for (unsigned c = 0; c < cases; c++) {
        const uint16_t cw = c & 1 ? 0x027F : 0x007F;
        const int a7 = rnd() & 1, rawbits = a7 && (rnd() % 8 == 0);
        for (uint32_t i = 0; i < WSZ; i += 4) put32(g1, WIN + i, rnd() ^ (rnd() << 12));
        for (uint32_t i = E - 0x200; i < E + 0x40; i += 4) put32(g1, i, rnd() ^ (rnd() << 12));
        /* key data: realistic floats (big-endian when a7), or raw random bit patterns */
        for (uint32_t a = D1; a < D2 + 0x10000; a += 4) {
            const uint32_t v = rawbits ? (rnd() ^ (rnd() << 16)) : f2u(fr(-100.0f, 100.0f));
            put32(g1, a, a7 && !rawbits ? __builtin_bswap32(v) : v);
        }
        const uint32_t n1 = 1 + rnd() % 8, n2 = 1 + rnd() % 8;
        uint32_t fr1 = 0, fr2 = 0;
        for (uint32_t k = 0; k < 8; k++) {
            put32(g1, K1 + 8 * k, fr1); put32(g1, K1 + 8 * k + 4, D1 + 0x2000 * k); fr1 += 1 + rnd() % 10;
            put32(g1, K2 + 8 * k, fr2); put32(g1, K2 + 8 * k + 4, D2 + 0x2000 * k); fr2 += 1 + rnd() % 10;
        }
        const float frame = fr(0.0f, (float)(get32(g1, K1 + 8 * (n1 - 1)) + 3));
        /* chunk list */
        uint32_t ch = CH;
        const int nch = (int)(rnd() % 6);
        for (int i = 0; i < nch; i++) {
            static const uint8_t types[] = {0x22, 0x23, 0x24, 0x25, 0x26, 0x27, 0x28, 0x29, 0x2A, 0x2B, 0x2C, 0x29, 0x29, 0x2B, 0x20, 0x2D, 0x40};
            const uint8_t ty = types[rnd() % sizeof types];
            const uint32_t cnt = rnd() % 21;
            const uint32_t stride = (ty == 0x22 ? 12 : ty == 0x23 || ty == 0x24 ? 16 : ty == 0x29 ? 24 : ty >= 0x2A && ty <= 0x2C ? 28 : 0);
            const uint32_t size = 1 + (cnt * stride) / 4;
            put32(g1, ch, ty | (rnd() & 0xFF00u) | (size << 16));
            put32(g1, ch + 4, (rnd() & 0xFFFFu) | (cnt << 16));
            ch += 4 * size + 4;
        }
        put32(g1, ch, 0xFFu | (rnd() & 0xFFFFFF00u));
        put32(g1, 0x02670540u, OUT);
        const int a1 = rnd() % 4 != 0, a3 = rnd() % 4 != 0;
        put32(g1, E, 0x783A26u);
        put32(g1, E + 4, a1 ? K1 : 0); put32(g1, E + 8, n1); put32(g1, E + 12, a3 ? K2 : 0); put32(g1, E + 16, n2);
        put32(g1, E + 20, f2u(frame)); put32(g1, E + 24, A6); put32(g1, E + 28, a7);
        memcpy(g2 + WIN, g1 + WIN, WSZ); memcpy(g2 + E - 0x200, g1 + E - 0x200, 0x240);
        put32(g2, 0x02670540u, OUT);
        memcpy(before, g1 + WIN, WSZ);
        uint8_t s1[4096], s2[4096]; memset(s1, 0, sizeof s1);
        for (int i = 0; i < 7; i++) put32(s1, REGS[i], rnd());
        put32(s1, HOST_EAX, CH); put32(s1, HOST_ESP, E);
        memcpy(s1 + HOST_FPU_CW, &cw, 2);
        const uint16_t sw = (uint16_t)((rnd() & 7) << 11);
        memcpy(s1 + HOST_FPU_SW, &sw, 2);
        memcpy(s2, s1, sizeof s1);
        /* every third case through the driver 0x783990 instead: a motion context [0x1D19C5C] whose channels give
         * the same key arrays (flags bits 4/5), the model P -> chunk list (sometimes P->0) */
        const int drv = c % 3 == 2;
        if (drv) {
            const uint32_t CTX = WIN + 0x3E000, P = WIN + 0x3E100, LST = WIN + 0x3E200, CNT = WIN + 0x3E300;
            const uint32_t idx = rnd() % 4, fl = (a1 ? 0x10 : 0) | (a3 ? 0x20 : 0) | (rnd() & ~0x30u & 0xFF);
            put32(g1, 0x01D19C5Cu, CTX); put32(g1, CTX + 0x0C, LST); put32(g1, CTX + 0x10, CNT);
            put32(g1, CTX + 0x1C, idx); put32(g1, CTX + 0x20, fl); memcpy(g1 + CTX + 0x14, &frame, 4);
            const uint32_t ch0 = a1 ? idx : idx - 1;
            if (a1) { put32(g1, LST + 4 * idx, rnd() % 5 ? K1 : 0); put32(g1, CNT + 4 * idx, n1); }
            if (a3) { put32(g1, LST + 4 * (ch0 + 1), rnd() % 5 ? K2 : 0); put32(g1, CNT + 4 * (ch0 + 1), n2); }
            put32(g1, P, rnd() % 10 ? CH : 0);
            put32(g1, E, 0x5FB000u); put32(g1, E + 4, P); put32(g1, E + 8, A6); put32(g1, E + 12, a7);
            memcpy(g2 + WIN, g1 + WIN, WSZ); memcpy(g2 + E - 0x200, g1 + E - 0x200, 0x240);
            put32(g2, 0x01D19C5Cu, CTX);
            memcpy(before, g1 + WIN, WSZ);
            sub_783990(s1, 0x783990, g1);
            native_783990(s2, 0x783990, g2);
            drv_runs++;
        } else {
            sub_783a30(s1, 0x783a30, g1);
            native_783a30(s2, 0x783a30, g2);
        }
        int diff = memcmp(g1 + WIN, g2 + WIN, WSZ) != 0 || memcmp(g1 + E, g2 + E, 0x40) != 0;
        if (drv) drv_bad += diff;
        for (int i = 0; i < 8; i++) if (memcmp(s1 + REGS[i], s2 + REGS[i], 4)) diff = 1;
        if (memcmp(s1 + HOST_FPU_SW, s2 + HOST_FPU_SW, 2) || memcmp(s1 + HOST_FPU_CW, s2 + HOST_FPU_CW, 2)) diff = 1;
        if (memcmp(before, g1 + WIN, WSZ)) wrote++;
        if (a1 || a3) blended++;
        if (rawbits) { raw++; rawbad += diff; continue; }   /* counted separately, also required to be 0 */
        runs[c & 1]++;
        if (diff && bad[0] + bad[1] < 5) {
            fprintf(stderr, "morph differs (case %u, cw %x, a1 %d a3 %d a7 %d):", c, cw, a1, a3, a7);
            for (int i = 0; i < 8; i++) { uint32_t x = get32(s1, REGS[i]), y = get32(s2, REGS[i]); if (x != y) fprintf(stderr, " r%d %x/%x", i, x, y); }
            for (uint32_t i = 0; i < WSZ; i += 4) if (get32(g1, WIN + i) != get32(g2, WIN + i)) { fprintf(stderr, " first mem diff at %x: %08x/%08x", WIN + i, get32(g1, WIN + i), get32(g2, WIN + i)); break; }
            fprintf(stderr, "\n");
        }
        bad[c & 1] += diff;
    }
    printf("shape morph 0x783A30: PC24 %u cases, %u differ; PC53 %u cases, %u differ; cases with a key array: %u; "
           "cases where the translated code wrote memory: %u; raw random bit patterns as key data (NaN, denormal, huge: "
           "PC24 wide-exponent path): %u cases, %u differ; of all these, through the driver 0x783990: %u cases, %u differ\n",
           runs[0], bad[0], runs[1], bad[1], blended, wrote, raw, rawbad, drv_runs, drv_bad);
    if (bad[0] || bad[1] || rawbad) exit(1);
}

/* camera classification 0x5F8FD0. The camera-motion sampler 0x7816B0, the object point lookup 0x6006C0 and the
 * CRT error reporter 0x82E49B are fakes here: deterministic functions of the registers, arguments and x87 TOP they
 * are called with (logged and compared, so the native must call them in exactly the guest's state), writing
 * per-case data where the real ones write theirs. */
void *sub_7816b0(void *st, uint32_t pc, void *m) {
    uint8_t *s = st, *g = m; (void)pc;
    const uint32_t eax = get32(s, HOST_EAX);
    uint32_t h = log_call(s, g, 0x7816b0, 2);
    for (int k = 0; k < 4; k++) h = mix(h, get32(g, eax + 4 * k));    /* the output pointers it is handed */
    if (cam_nlog < 1024) cam_log[cam_run][cam_nlog++] = h;
    for (int k = 0; k < 3; k++) { memcpy(g + get32(g, eax) + 4 * k, &cam_pos[k], 4); memcpy(g + get32(g, eax + 4) + 4 * k, &cam_dir[k], 4); }
    put32(g, get32(g, eax + 8), h); put32(g, get32(g, eax + 12), h * 3);
    put32(s, HOST_EAX, h); put32(s, HOST_ECX, h * 5); put32(s, HOST_EDX, h * 7);
    put32(s, HOST_ESP, get32(s, HOST_ESP) + 4);
    return m;
}
void *cam_motion_fake(void *st, uint32_t pc, void *m) { return sub_7816b0(st, pc, m); }   /* -DSA2V_MISC_CAM_MOTION */
void *sub_6006c0(void *st, uint32_t pc, void *m) {
    uint8_t *s = st, *g = m; (void)pc;
    const uint32_t h = log_call(s, g, 0x6006c0, 1), out = get32(s, HOST_EBX);
    if (obj_found) for (int k = 0; k < 3; k++) memcpy(g + out + 4 * k, &obj_pt[k], 4);
    else for (int k = 0; k < 3; k++) put32(g, out + 4 * k, 0);
    put32(s, HOST_EAX, (uint32_t)obj_found); put32(s, HOST_ECX, h * 11); put32(s, HOST_EDX, h * 13);
    put32(s, HOST_ESP, get32(s, HOST_ESP) + 4);
    return m;
}
void *sub_82e49b(void *st, uint32_t pc, void *m) {
    uint8_t *s = st, *g = m; (void)pc;
    const uint32_t h = log_call(s, g, 0x82e49b, 3);
    put32(s, HOST_EAX, h); put32(s, HOST_ECX, h * 17); put32(s, HOST_EDX, h * 19);
    put32(s, HOST_ESP, get32(s, HOST_ESP) + 4);
    return m;
}

static void test_cam(uint8_t *g1, uint8_t *g2, unsigned cases) {
    const uint32_t WIN = 0x00100000u, WSZ = 0x10000u, E = 0x001F0000u, P = WIN + 0x100, TAB = WIN + 0x1000;
    const uint32_t GL[] = {0x01DB0FCCu, 0x01DB0FC4u, 0x01DB0FC8u, 0x01DB0FD4u, 0x01DB0EC4u, 0x01D19BA4u, 0x017517F8u};
    unsigned bad[2] = {0, 0}, runs[2] = {0, 0}, cls[10] = {0}, nan_cases = 0, x87ftol = 0, frame_bad = 0;
    for (unsigned c = 0; c < cases; c++) {
        const uint16_t cw = c & 1 ? 0x027F : 0x007F;
        for (uint32_t i = 0; i < WSZ; i += 4) put32(g1, WIN + i, rnd() ^ (rnd() << 12));
        for (uint32_t i = E - 0x200; i < E + 0x40; i += 4) put32(g1, i, rnd() ^ (rnd() << 12));
        const uint32_t r = rnd() % 16;
        put32(g1, P, r == 0 ? 0 : rnd()); put32(g1, P + 0x0C, r == 0 || r == 1 ? 0 : rnd());
        put32(g1, P + 4, rnd() % 5 == 0 ? 0 : WIN + 0x2000); put32(g1, P + 8, rnd() & 1 ? 0 : 1);
        put32(g1, P + 0x24, rnd() & 0x3FF);
        put32(g1, 0x01DB0FCCu, rnd() % 8 == 0 ? 0x16A : 0x168 + (rnd() & 1));
        { float fr0 = fr(0.0f, 600.0f); memcpy(g1 + 0x01DB0FC4u, &fr0, 4); }
        put32(g1, 0x01DB0FC8u, rnd() % 4); put32(g1, 0x01DB0FD4u, TAB); put32(g1, 0x01DB0EC4u, rnd() % 4);
        for (uint32_t i = 0; i < 4; i++) put32(g1, TAB + 32 * i + 8, TAB + 0x200);
        put32(g1, 0x01D19BA4u, rnd() % 4 != 0); put32(g1, 0x017517F8u, rnd() % 4 == 0);
        x87ftol += get32(g1, 0x01D19BA4u) == 0;
        /* camera: position, direction (sometimes zero: 0/0 = NaN reaches _CIsqrt's error path), object point */
        for (int k = 0; k < 3; k++) { cam_pos[k] = fr(-2000.0f, 2000.0f); cam_dir[k] = fr(-1.0f, 1.0f); }
        const int zero_dir = rnd() % 32 == 0;
        if (zero_dir) { cam_dir[0] = cam_dir[1] = cam_dir[2] = 0.0f; nan_cases++; }
        const float along = fr(-500.0f, 3500.0f);
        for (int k = 0; k < 3; k++) obj_pt[k] = cam_pos[k] + cam_dir[k] * along + fr(-1200.0f, 1200.0f);
        obj_found = rnd() & 1;
        for (int k = 0; k < 3; k++) memcpy(g1 + P + 0x18 + 4 * k, &obj_pt[k], 4);
        if (rnd() & 1) for (int k = 0; k < 3; k++) obj_pt[k] += fr(-50.0f, 50.0f);
        put32(g1, E, 0x401234u); put32(g1, E + 4, P);
        memcpy(g2 + WIN, g1 + WIN, WSZ); memcpy(g2 + E - 0x200, g1 + E - 0x200, 0x240);
        for (unsigned i = 0; i < sizeof GL / sizeof GL[0]; i++) put32(g2, GL[i], get32(g1, GL[i]));
        uint8_t s1[4096], s2[4096]; memset(s1, 0, sizeof s1);
        for (int i = 0; i < 7; i++) put32(s1, REGS[i], rnd());
        put32(s1, HOST_ESP, E);
        memcpy(s1 + HOST_FPU_CW, &cw, 2);
        const uint16_t sw = (uint16_t)((rnd() & 7) << 11);
        memcpy(s1 + HOST_FPU_SW, &sw, 2);
        memcpy(s2, s1, sizeof s1);
        cam_run = 0; cam_nlog = 0; memset(cam_log, 0, sizeof cam_log);
        sub_5f8fd0(s1, 0x5f8fd0, g1);
        const uint32_t n0 = cam_nlog;
        cam_run = 1; cam_nlog = 0;
        native_5f8fd0(s2, 0x5f8fd0, g2);
        int diff = n0 != cam_nlog || memcmp(cam_log[0], cam_log[1], sizeof cam_log[0]) != 0;
        diff |= memcmp(g1 + WIN, g2 + WIN, WSZ) != 0 || memcmp(g1 + E, g2 + E, 0x40) != 0;
        for (int i = 0; i < 8; i++) if (memcmp(s1 + REGS[i], s2 + REGS[i], 4)) diff = 1;
        /* stricter than needed (the frame is below ESP on return): the float locals F+14h..67h the native keeps
         * in the guest frame as the guest does, so intermediate results are compared, not only the class */
        if (memcmp(g1 + E - 0x90 + 0x14, g2 + E - 0x90 + 0x14, 0x54)) { diff = 1; frame_bad++; }
        uint16_t w1, w2; memcpy(&w1, s1 + HOST_FPU_SW, 2); memcpy(&w2, s2 + HOST_FPU_SW, 2);
        if ((w1 ^ w2) & 0x3800u || memcmp(s1 + HOST_FPU_CW, s2 + HOST_FPU_CW, 2)) diff = 1;
        const uint32_t e1 = get32(s1, HOST_EAX);
        if (e1 < 10) cls[e1]++;
        runs[c & 1]++;
        if (diff && bad[0] + bad[1] < 5) {
            fprintf(stderr, "camera differs (case %u, cw %x, calls %u/%u):", c, cw, n0, cam_nlog);
            for (int i = 0; i < 8; i++) { uint32_t x = get32(s1, REGS[i]), y = get32(s2, REGS[i]); if (x != y) fprintf(stderr, " r%d %x/%x", i, x, y); }
            for (uint32_t i = 0; i < 1024; i++) if (cam_log[0][i] != cam_log[1][i]) { fprintf(stderr, " call %u differs", i); break; }
            fprintf(stderr, " TOP %x/%x\n", w1 >> 11 & 7, w2 >> 11 & 7);
        }
        bad[c & 1] += diff;
    }
    printf("camera test 0x5F8FD0: PC24 %u cases, %u differ; PC53 %u cases, %u differ; results 0..9: %u %u %u %u %u %u %u %u %u %u "
           "(0 includes behind / outside the cone); zero camera direction (NaN through _CIsqrt's error path): %u; "
           "x87 ftol path: %u; frame-local mismatches: %u\n", runs[0], bad[0], runs[1], bad[1], cls[0], cls[1], cls[2], cls[3], cls[4], cls[5], cls[6],
           cls[7], cls[8], cls[9], nan_cases, x87ftol, frame_bad);
    if (bad[0] || bad[1]) exit(1);
}

/* event scheduler 0x602200 */
static const uint32_t EVW = 0x00100000u;           /* fake objects */
static void *ev_fake(void *st, void *m, uint32_t pc, int nargs) {
    uint8_t *s = st, *g = m;
    const uint32_t h = log_call(s, g, pc, nargs);
    uint32_t eax = h, ecx = h * 5, edx = h * 7;
    if (pc == 0x6b6e20) eax = EVW + 0x1000;
    if (pc == 0x423c10) eax = EVW + 0x1200;
    if (pc == 0x604670 && (h & 7) == 0) { float t = (float)(h % 1000); memcpy(g + 0x01DB0EC0u, &t, 4); }  /* moves "now" */
    if (pc == 0x603c60 && (h & 15) == 0) { float t = (float)(h % 900); memcpy(g + 0x01DB0FC0u, &t, 4); }  /* and "prev" */
    if (pc == 0x602d40) put32(g, EVW + 0x1800 + (h & 0xFC), h);
    put32(s, HOST_EAX, eax); put32(s, HOST_ECX, ecx); put32(s, HOST_EDX, edx);
    put32(s, HOST_ESP, get32(s, HOST_ESP) + 4);
    return m;
}
#define EVFAKE(v, n) void *sub_##v(void *st, uint32_t pc, void *m) { (void)pc; return ev_fake(st, m, 0x##v, n); }
EVFAKE(6b6e20, 4) EVFAKE(437960, 0) EVFAKE(799360, 0) EVFAKE(602ff0, 1) EVFAKE(442cf0, 0) EVFAKE(442d90, 0)
EVFAKE(443480, 0) EVFAKE(604670, 1) EVFAKE(603c60, 0) EVFAKE(602d40, 1) EVFAKE(604280, 1) EVFAKE(5fafb0, 1)
EVFAKE(5fadd0, 2) EVFAKE(423c10, 0) EVFAKE(501000, 0) EVFAKE(501010, 0)

static void test_events(uint8_t *g1, uint8_t *g2, unsigned cases) {
    static const uint32_t R[][2] = {{0x0174AF00u, 0x200}, {0x01A28E00u, 0x500}, {0x01A55600u, 0x400},
        {0x01DAF000u, 0x3000}, {0x01DEFB00u, 0x100}, {0x01FEFE00u, 0x3AA00}, {0x00100000u, 0x2000}};
    const uint32_t E = 0x001F0000u;
    unsigned bad[2] = {0, 0}, runs[2] = {0, 0}, calls = 0, x87ftol = 0;
    static uint8_t snap[0x3AA00];
    char str[16]; memcpy(str, g1 + 0x008C72DCu, 16);
    for (unsigned c = 0; c < cases; c++) {
        const uint16_t cw = c & 1 ? 0x027F : 0x007F;
        for (unsigned r = 0; r < sizeof R / sizeof R[0]; r++)
            for (uint32_t i = 0; i < R[r][1]; i += 4) put32(g1, R[r][0] + i, rnd() ^ (rnd() << 12));
        for (uint32_t i = E - 0x200; i < E + 0x40; i += 4) put32(g1, i, rnd() ^ (rnd() << 12));
        /* event times around the window (prev, now] */
        float prev = fr(0.0f, 1000.0f), now = rnd() % 8 == 0 ? prev - fr(0.0f, 5.0f) : prev + fr(0.0f, rnd() % 4 == 0 ? 200.0f : 20.0f);
        if (c % 64 == 33) now = __builtin_nanf(""); else if (c % 64 == 34) prev = __builtin_nanf("");   /* unordered compares */
        memcpy(g1 + 0x01DB0FC0u, &prev, 4); memcpy(g1 + 0x01DB0EC0u, &now, 4);
        const uint32_t evt = c % 5 == 0 ? 0x7FFFFFFFu : 0;   /* some cases: no table fires (the common frame) */
        #define T(a) put32(g1, (a), evt ? evt : (uint32_t)(rnd() % 1100))
        for (uint32_t i = 0; i < 256; i++) T(0x01FEFE20u + 8 * i);
        for (uint32_t a = 0x01FF0620u; a < 0x01FF9620u; a += 0x48) T(a);
        for (uint32_t a = 0x01FF9620u; a < 0x01FFA620u; a += 0x40) { T(a); g1[a + 4] = (uint8_t)(rnd() % 8); }
        for (uint32_t a = 0x01FFA620u; a < 0x02016620u; a += 0x38) T(a);
        for (uint32_t a = 0x02016620u; a < 0x02027620u; a += 0x44) { T(a); put32(g1, a + 4, rnd() % 4); }
        for (uint32_t a = 0x02027620u; a < 0x02028620u; a += 0x40) { T(a); for (int k = 0; k < 6; k++) g1[a + 8 + k] = rnd() & 1 ? 0xFF : (uint8_t)(rnd() & 0x7F); }
        for (uint32_t a = 0x02028620u; a < 0x02029620u; a += 0x40) { T(a + 0x20); for (int k = 0; k < 6; k++) { float f = fr(-100.0f, 100.0f); memcpy(g1 + a + 4 * k, &f, 4); } }
        for (uint32_t a = 0x02029620u; a < 0x0202A620u; a += 0x40) {
            T(a); g1[a + 0x0C] = (uint8_t)(rnd() % 8);
            float f = rnd() & 1 ? 0.0f : fr(-3.0f, 3.0f); memcpy(g1 + a + 8, &f, 4);
            if (rnd() & 1) memcpy(g1 + a + 0x10, str, 12);
        }
        #undef T
        for (uint32_t a = 0x01FF0620u; a < 0x01FF9620u; a += 0x48) {       /* table 2 flags: mostly "nothing" */
            g1[a + 4] = rnd() & 1 ? 0xFF : (uint8_t)rnd(); g1[a + 5] = rnd() & 1 ? 0xFF : (uint8_t)rnd();
            if (rnd() & 1) { g1[a + 6] = 0xFF; g1[a + 7] = 0xFF; }
            const uint8_t k8[] = {0, 0x20, 0x2D, 0x41}; g1[a + 8] = k8[rnd() % 4]; g1[a + 0x18] = k8[rnd() % 4];
        }
        put32(g1, 0x01DB0EC8u, rnd() % 6 == 0 ? 0 : EVW + 0x100);
        put32(g1, EVW + 0x104, EVW + 0x200); put32(g1, EVW + 0x108, rnd() % 257);
        put32(g1, EVW + 0x1038, EVW + 0x1100);
        put32(g1, EVW + 0x1208, rnd() & 1 ? EVW + 0x1300 : 0); put32(g1, EVW + 0x1300, EVW + 0x1400);
        put32(g1, EVW + 0x1420, 0x00501000u); put32(g1, EVW + 0x1424, 0x00501010u);
        g1[0x0174AFD1u] = (uint8_t)(rnd() & 1);
        put32(g1, 0x01DB0FCCu, rnd() % 3 == 0 ? 0xD2 : rnd() % 300);
        put32(g1, 0x01A55998u, rnd() & 1 ? EVW + 0x1500 : 0);
        put32(g1, 0x01DB0FBCu, rnd() & 1 ? 0 : 0xFFFFFFFFu); put32(g1, 0x01DB0FC8u, rnd() % 4); put32(g1, 0x01DB0FD4u, EVW + 0x1600);
        for (int i = 0; i < 4; i++) put32(g1, EVW + 0x1600 + 32 * i + 0x18, EVW + 0x1700);
        put32(g1, EVW + 0x1708, rnd() & 1); put32(g1, 0x01DB0FD8u, rnd() % 3); put32(g1, 0x01DEFB60u, EVW + 0x1780);
        put32(g1, 0x01D19BA4u, rnd() % 4 != 0);
        x87ftol += get32(g1, 0x01D19BA4u) == 0;
        put32(g1, E, 0x401234u);
        for (unsigned r = 0; r < sizeof R / sizeof R[0]; r++) memcpy(g2 + R[r][0], g1 + R[r][0], R[r][1]);
        memcpy(g2 + E - 0x200, g1 + E - 0x200, 0x240);
        put32(g2, 0x01D19BA4u, get32(g1, 0x01D19BA4u));
        memcpy(snap, g1 + 0x01FEFE00u, sizeof snap);
        uint8_t s1[4096], s2[4096]; memset(s1, 0, sizeof s1);
        for (int i = 0; i < 7; i++) put32(s1, REGS[i], rnd());
        put32(s1, HOST_ESP, E);
        memcpy(s1 + HOST_FPU_CW, &cw, 2);
        const uint16_t sw = (uint16_t)((rnd() & 7) << 11);
        memcpy(s1 + HOST_FPU_SW, &sw, 2);
        memcpy(s2, s1, sizeof s1);
        cam_run = 0; cam_nlog = 0; memset(cam_log, 0, sizeof cam_log);
        sub_602200(s1, 0x602200, g1);
        const uint32_t n0 = cam_nlog;
        cam_run = 1; cam_nlog = 0;
        native_602200(s2, 0x602200, g2);
        calls += n0;
        int diff = n0 != cam_nlog || memcmp(cam_log[0], cam_log[1], sizeof cam_log[0]) != 0, where = 0;
        for (unsigned r = 0; r < sizeof R / sizeof R[0]; r++) if (memcmp(g1 + R[r][0], g2 + R[r][0], R[r][1])) { diff = 1; where = (int)r + 1; }
        if (memcmp(g1 + E - 0xB4, g2 + E - 0xB4, 0xB4 + 0x40)) { diff = 1; where = 10; }
        for (int i = 0; i < 8; i++) if (memcmp(s1 + REGS[i], s2 + REGS[i], 4)) diff = 1;
        if (memcmp(s1 + HOST_FPU_SW, s2 + HOST_FPU_SW, 2) || memcmp(s1 + HOST_FPU_CW, s2 + HOST_FPU_CW, 2)) diff = 1;
        runs[c & 1]++;
        if (diff && bad[0] + bad[1] < 5) {
            fprintf(stderr, "events differ (case %u, cw %x, calls %u/%u, mem region %d):", c, cw, n0, cam_nlog, where);
            for (int i = 0; i < 8; i++) { uint32_t x = get32(s1, REGS[i]), y = get32(s2, REGS[i]); if (x != y) fprintf(stderr, " r%d %x/%x", i, x, y); }
            for (uint32_t i = 0; i < 1024; i++) if (cam_log[0][i] != cam_log[1][i]) { fprintf(stderr, " call %u differs", i); break; }
            uint16_t w1, w2; memcpy(&w1, s1 + HOST_FPU_SW, 2); memcpy(&w2, s2 + HOST_FPU_SW, 2);
            fprintf(stderr, " SW %04x/%04x\n", w1, w2);
            if (where) for (unsigned r = 0; r < sizeof R / sizeof R[0]; r++) for (uint32_t i = 0; i < R[r][1]; i += 4)
                if (get32(g1, R[r][0] + i) != get32(g2, R[r][0] + i)) { fprintf(stderr, "   first diff %x: %08x/%08x\n", R[r][0] + i, get32(g1, R[r][0] + i), get32(g2, R[r][0] + i)); break; }
        }
        bad[c & 1] += diff;
    }
    printf("event scheduler 0x602200: PC24 %u cases, %u differ; PC53 %u cases, %u differ; callee calls compared: %u; "
           "x87 ftol path cases: %u\n", runs[0], bad[0], runs[1], bad[1], calls, x87ftol);
    if (bad[0] || bad[1]) exit(1);
}


/* ftol 0x8287C0, both paths: values around integers and halves, negatives, huge / out of range, NaN, infinities;
 * CWs 0x7F / 0x27F and, for some cases, the other rounding modes (host rounding mode set to match, as the runtime
 * keeps it) */
static void test_ftol(uint8_t *g1, uint8_t *g2, unsigned cases) {
    const uint32_t E = 0x001F0000u;
    unsigned bad = 0, runs = 0, sse = 0;
    for (unsigned c = 0; c < cases; c++) {
        double x;
        switch (rnd() % 8) {
        case 0: x = (double)(int32_t)(rnd() << 8) + 0.5 * (rnd() % 3) - 0.5; break;
        case 1: x = fr(-5.0f, 5.0f); break;
        case 2: x = (double)fr(-1.0f, 1.0f) * 1e10; break;
        case 3: x = (double)fr(-1.0f, 1.0f) * 1e19; break;
        case 4: { const double sp[] = {0.0, -0.0, 2147483647.5, -2147483648.5, 4294967296.0, -4294967296.25, 1e300,
                    -1e300, __builtin_inf(), -__builtin_inf(), __builtin_nan(""), 9.2233720368547758e18, -9.2233720368547758e18};
                  x = sp[rnd() % (sizeof sp / sizeof sp[0])]; break; }
        case 5: {   /* r with a zero low half: the 0x828855 path and the carries across the halves */
            const double k = (double)(int32_t)((rnd() % 9) - 4) * 4294967296.0, d[] = {-0.75, -0.5, -0.25, 0.0, 0.25, 0.5, 0.75};
            x = k + d[rnd() % 7]; break; }
        default: x = (double)fr(-70000.0f, 70000.0f); break;
        }
        static const uint16_t cws[] = {0x007F, 0x027F, 0x007F, 0x027F, 0x047F, 0x087F, 0x0C7F, 0x067F};
        const uint16_t cw = cws[c % 8];
        const int rc = (cw >> 10) & 3;
        const uint32_t sse2 = rnd() & 1;
        put32(g1, 0x01D19BA4u, sse2); put32(g2, 0x01D19BA4u, sse2);
        for (uint32_t i = E - 0x80; i < E + 0x10; i += 4) { const uint32_t v = rnd(); put32(g1, i, v); put32(g2, i, v); }
        put32(g1, E, 0x401000u); put32(g2, E, 0x401000u);
        uint8_t s1[4096], s2[4096]; memset(s1, 0, sizeof s1);
        for (int i = 0; i < 7; i++) put32(s1, REGS[i], rnd());
        put32(s1, HOST_ESP, E);
        memcpy(s1 + HOST_FPU_CW, &cw, 2);
        const unsigned top = (rnd() & 7);
        const uint16_t sw = (uint16_t)(top << 11);
        memcpy(s1 + HOST_FPU_SW, &sw, 2);
        memcpy(s1 + HOST_ST0 + HOST_ST_STRIDE * top, &x, 8);
        memcpy(s2, s1, sizeof s1);
        static const int modes[] = {FE_TONEAREST, FE_DOWNWARD, FE_UPWARD, FE_TOWARDZERO};
        fesetround(modes[rc]);
        sub_8287c0(s1, 0x8287c0, g1);
        fesetround(modes[rc]);
        native_8287c0(s2, 0x8287c0, g2);
        fesetround(FE_TONEAREST);
        int diff = 0;
        for (int i = 0; i < 8; i++) if (memcmp(s1 + REGS[i], s2 + REGS[i], 4)) diff = 1;
        uint16_t w1, w2; memcpy(&w1, s1 + HOST_FPU_SW, 2); memcpy(&w2, s2 + HOST_FPU_SW, 2);
        if ((w1 ^ w2) & 0x3800u) diff = 1;
        if (memcmp(g1 + E - 0x80, g2 + E - 0x80, 0x90)) diff = 1;       /* its frame too */
        sse += sse2; runs++;
        if (diff && bad < 5) {
            fprintf(stderr, "ftol differs: x %.17g cw %x sse2 %u:", x, cw, sse2);
            for (int i = 0; i < 8; i++) { uint32_t a = get32(s1, REGS[i]), b = get32(s2, REGS[i]); if (a != b) fprintf(stderr, " r%d %x/%x", i, a, b); }
            for (uint32_t i = 0; i < 0x90; i += 4) if (get32(g1, E - 0x80 + i) != get32(g2, E - 0x80 + i)) { fprintf(stderr, " frame E-%x", 0x80 - i); break; }
            fprintf(stderr, "\n");
        }
        bad += diff;
    }
    printf("ftol 0x8287C0: %u cases (SSE2 path %u, x87 path %u; CW 7F/27F and the three other rounding modes), %u differ\n",
           runs, sse, runs - sse, bad);
    if (bad) exit(1);
}

/* draw callbacks 0x42D650 / 0x42E660 around 0x42D500 (0x42F640, 0x42D340 and 0x42D500 are logging fakes) */
static void *dc_fake(void *st, void *m, uint32_t pc, int nargs) {
    uint8_t *s = st, *g = m;
    const uint32_t h = log_call(s, g, pc, nargs);
    put32(s, HOST_EAX, pc == 0x42f640 ? ((h & 1) ? 0 : h) : h); put32(s, HOST_ECX, h * 3); put32(s, HOST_EDX, h * 5);
    put32(s, HOST_ESP, get32(s, HOST_ESP) + 4);
    return m;
}
void *sub_42f640(void *st, uint32_t pc, void *m) { (void)pc; return dc_fake(st, m, 0x42f640, 0); }
void *sub_42d340(void *st, uint32_t pc, void *m) { (void)pc; return dc_fake(st, m, 0x42d340, 0); }
void *sub_42d500(void *st, uint32_t pc, void *m) { (void)pc; return dc_fake(st, m, 0x42d500, 1); }
static void test_drawcb(uint8_t *g1, uint8_t *g2, unsigned cases) {
    const uint32_t E = 0x001F0000u, OBJ = 0x00100100u;
    unsigned bad[2] = {0, 0}, runs[2] = {0, 0};
    for (unsigned c = 0; c < cases; c++) {
        const int which = c & 1;
        const float vals[] = {0.0f, -0.0f, 1.0f, -1.0f, 0.001f, __builtin_nanf("")};
        float f = (rnd() & 1) ? vals[rnd() % 6] : fr(-10.0f, 10.0f);
        memcpy(g1 + OBJ + 0x14, &f, 4); put32(g1, 0x025F02D8u, rnd() & 0x3FF);
        put32(g1, E, 0x401000u); put32(g1, E + 4, OBJ);
        for (uint32_t i = E - 0x40; i < E; i += 4) put32(g1, i, rnd());
        memcpy(g2 + OBJ, g1 + OBJ, 0x40); put32(g2, 0x025F02D8u, get32(g1, 0x025F02D8u)); memcpy(g2 + E - 0x40, g1 + E - 0x40, 0x48);
        uint8_t s1[4096], s2[4096]; memset(s1, 0, sizeof s1);
        for (int i = 0; i < 7; i++) put32(s1, REGS[i], rnd());
        put32(s1, HOST_ESP, E);
        const uint16_t cw = c & 2 ? 0x027F : 0x007F; memcpy(s1 + HOST_FPU_CW, &cw, 2);
        const uint16_t sw = (uint16_t)(((rnd() & 7) << 11) | (rnd() & 0x4500)); memcpy(s1 + HOST_FPU_SW, &sw, 2);
        memcpy(s2, s1, sizeof s1);
        cam_run = 0; cam_nlog = 0; memset(cam_log, 0, sizeof cam_log);
        if (which) sub_42e660(s1, 0x42e660, g1); else sub_42d650(s1, 0x42d650, g1);
        const uint32_t n0 = cam_nlog; cam_run = 1; cam_nlog = 0;
        if (which) native_42e660(s2, 0x42e660, g2); else native_42d650(s2, 0x42d650, g2);
        int diff = n0 != cam_nlog || memcmp(cam_log[0], cam_log[1], sizeof cam_log[0]) != 0;
        for (int i = 0; i < 8; i++) if (memcmp(s1 + REGS[i], s2 + REGS[i], 4)) diff = 1;
        if (memcmp(s1 + HOST_FPU_SW, s2 + HOST_FPU_SW, 2)) diff = 1;
        if (memcmp(g1 + E - 0x40, g2 + E - 0x40, 0x48)) diff = 1;
        runs[which]++;
        if (diff && bad[0] + bad[1] < 5) {
            fprintf(stderr, "draw callback %s differs (f %g, flag %x):", which ? "0x42E660" : "0x42D650", f, get32(g1, 0x025F02D8u));
            for (int i = 0; i < 8; i++) { uint32_t a = get32(s1, REGS[i]), b = get32(s2, REGS[i]); if (a != b) fprintf(stderr, " r%d %x/%x", i, a, b); }
            fprintf(stderr, " calls %u/%u\n", n0, cam_nlog);
        }
        bad[which] += diff;
    }
    printf("draw callbacks: 0x42D650 %u cases, %u differ; 0x42E660 %u cases, %u differ\n", runs[0], bad[0], runs[1], bad[1]);
    if (bad[0] || bad[1]) exit(1);
}

void *sub_7b4a97(void *s, uint32_t pc, void *m) { (void)s; (void)pc; (void)m; fprintf(stderr, "stack cookie check failed\n"); exit(3); }
/* Sofdec colour conversion 0x809420: random YUV planes and tables (with extreme entries, so both PACKUSWB clamps
 * and the 16-bit wraparound of PADDW happen), widths 2..80, heights 2..12, pitches with slack */
static void test_color(uint8_t *g1, uint8_t *g2, unsigned cases) {
    const uint32_t W = 0x00100000u, WSZ = 0x40000u, E = 0x001F0000u;
    const uint32_t TAB = W, PL = W + 0x2000, DS = W + 0x2100, YP = W + 0x3000, UP = W + 0xB000, VP = W + 0xD000, DST = W + 0x10000;
    unsigned bad = 0, sat = 0;
    for (unsigned c = 0; c < cases; c++) {
        for (uint32_t i = 0; i < WSZ; i += 4) put32(g1, W + i, rnd() ^ (rnd() << 12));
        for (uint32_t i = 0; i < 768 * 4; i++) {                 /* table words: mostly moderate, some extreme */
            const uint32_t r = rnd() % 16;
            const int16_t v = r == 0 ? (int16_t)(rnd() & 0xFFFF) : r == 1 ? 32767 : r == 2 ? -32768 : (int16_t)((int)(rnd() % 24000) - 8000);
            memcpy(g1 + TAB + 2 * i, &v, 2);
        }
        const uint32_t width = 2 + 2 * (rnd() % 40), height = 2 + 2 * (rnd() % 6);
        const uint32_t ypitch = width + 8 * (rnd() % 4) + 16, cpitch = width / 2 + 8 * (rnd() % 3) + 8, pitch = 4 * width + 4 * (rnd() % 8) + 64;
        put32(g1, PL, YP); put32(g1, PL + 4, UP); put32(g1, PL + 8, VP);
        put32(g1, PL + 12, ypitch); put32(g1, PL + 16, cpitch); put32(g1, PL + 20, cpitch);
        put32(g1, DS, DST); put32(g1, DS + 4, width); put32(g1, DS + 8, height); put32(g1, DS + 12, pitch);
        put32(g1, E, 0x809EFEu); put32(g1, E + 4, PL); put32(g1, E + 8, DS); put32(g1, E + 12, TAB);
        put32(g1, E + 16, pitch); put32(g1, E + 20, 2 * pitch);
        for (uint32_t i = E - 0x80; i < E; i += 4) put32(g1, i, rnd());
        memcpy(g2 + W, g1 + W, WSZ); memcpy(g2 + E - 0x80, g1 + E - 0x80, 0xC0);
        put32(g1, 0x00922B08u, 0); put32(g2, 0x00922B08u, 0);
        uint8_t s1[4096], s2[4096]; memset(s1, 0, sizeof s1);
        for (int i = 0; i < 7; i++) put32(s1, REGS[i], rnd());
        put32(s1, HOST_ESP, E);
        const uint16_t cw = c & 1 ? 0x027F : 0x007F; memcpy(s1 + HOST_FPU_CW, &cw, 2);
        memcpy(s2, s1, sizeof s1);
        sub_809420(s1, 0x809420, g1);
        native_809420(s2, 0x809420, g2);
        int diff = memcmp(g1 + W, g2 + W, WSZ) != 0 || memcmp(g1 + E - 0x80, g2 + E - 0x80, 0xC0) != 0;
        diff |= get32(g1, 0x00922B08u) != get32(g2, 0x00922B08u);
        for (int i = 0; i < 8; i++) if (memcmp(s1 + REGS[i], s2 + REGS[i], 4)) diff = 1;
        for (uint32_t i = 0; i < 4 * width; i++) { const uint8_t b = g1[DST + i]; if (b == 0 || b == 255) { sat++; break; } }
        if (diff && bad < 5) {
            fprintf(stderr, "colour conversion differs (w %u h %u):", width, height);
            for (int i = 0; i < 8; i++) { uint32_t a = get32(s1, REGS[i]), b = get32(s2, REGS[i]); if (a != b) fprintf(stderr, " r%d %x/%x", i, a, b); }
            for (uint32_t i = 0; i < WSZ; i += 4) if (get32(g1, W + i) != get32(g2, W + i)) { fprintf(stderr, " mem %x %08x/%08x", W + i, get32(g1, W + i), get32(g2, W + i)); break; }
            for (uint32_t i = 0; i < 0xC0; i += 4) if (get32(g1, E - 0x80 + i) != get32(g2, E - 0x80 + i)) { fprintf(stderr, " stack E%+d", (int)i - 0x80); break; }
            fprintf(stderr, "\n");
        }
        bad += diff;
    }
    printf("colour conversion 0x809420: %u cases, %u differ (cases with clamped output bytes: %u)\n", cases, bad, sat);
    if (bad) exit(1);
}

/* Sofdec IDCT 0x80D160: sparse integer-valued coefficients like MPEG blocks, dense random ones, huge ones (both
 * PACKSSDW saturations and the out-of-int32 CVTPS2PI result), the AAN constants or random ones; all four rounding
 * modes for the CVTPS2PI rounding (host mode set as the runtime does) */
static void test_idct(uint8_t *g1, uint8_t *g2, unsigned cases) {
    const uint32_t W = 0x00100000u, WSZ = 0x1000u, E = 0x001F0000u, SRC = W, DST = W + 0x200, TMP = W + 0x400, K = W + 0x600;
    unsigned bad = 0, satc = 0, nanonly = 0;
    static const float aan[5] = {1.41421356f, 2.61312593f, 0.0f, 1.08239220f, 0.76536686f};
    for (unsigned c = 0; c < cases; c++) {
        for (uint32_t i = 0; i < WSZ; i += 4) put32(g1, W + i, rnd() ^ (rnd() << 12));
        const int kind = (int)(rnd() % 6);
        for (int i = 0; i < 64; i++) {
            float f;
            if (kind == 0) f = rnd() % 6 ? 0.0f : (float)((int)(rnd() % 512) - 256);
            else if (kind == 1) f = (float)((int)(rnd() % 4096) - 2048);
            else if (kind == 2) f = fr(-300.0f, 300.0f);
            else if (kind == 3) f = fr(-1.0f, 1.0f) * (rnd() & 1 ? 3e4f : 3e9f);
            else if (kind == 4) f = (float)((int)(rnd() % 64) - 32) * 0.5f;
            else f = rnd() % 40 ? fr(-100.0f, 100.0f) : (rnd() & 1 ? __builtin_inff() : __builtin_nanf(""));
            memcpy(g1 + SRC + 4 * i, &f, 4);
        }
        for (int i = 0; i < 20; i++) { float f = rnd() % 4 ? aan[i / 4] : fr(-3.0f, 3.0f); memcpy(g1 + K + 4 * i, &f, 4); }
        put32(g1, 0x01908EB8u, K); put32(g1, 0x00917300u, rnd());
        put32(g1, E, 0x80D614u); put32(g1, E + 4, SRC); put32(g1, E + 8, DST); put32(g1, E + 12, TMP);
        for (uint32_t i = E - 0x100; i < E; i += 4) put32(g1, i, rnd());
        memcpy(g2 + W, g1 + W, WSZ); memcpy(g2 + E - 0x100, g1 + E - 0x100, 0x110);
        put32(g2, 0x01908EB8u, K); put32(g2, 0x00917300u, get32(g1, 0x00917300u));
        uint8_t s1[4096], s2[4096]; memset(s1, 0, sizeof s1);
        for (int i = 0; i < 7; i++) put32(s1, REGS[i], rnd());
        put32(s1, HOST_ESP, E);
        static const uint16_t cws[] = {0x027F, 0x007F, 0x027F, 0x007F, 0x067F, 0x0A7F, 0x0E7F, 0x027F};
        const uint16_t cw = cws[c % 8]; memcpy(s1 + HOST_FPU_CW, &cw, 2);
        static const int modes[] = {FE_TONEAREST, FE_DOWNWARD, FE_UPWARD, FE_TOWARDZERO};
        memcpy(s2, s1, sizeof s1);
        fesetround(modes[(cw >> 10) & 3]);
        sub_80d160(s1, 0x80d160, g1);
        fesetround(modes[(cw >> 10) & 3]);
        native_80d160(s2, 0x80d160, g2);
        fesetround(FE_TONEAREST);
        int diff = memcmp(g1 + W, g2 + W, WSZ) != 0 || memcmp(g1 + E - 0x100, g2 + E - 0x100, 0x110) != 0;
        for (int i = 0; i < 8; i++) if (memcmp(s1 + REGS[i], s2 + REGS[i], 4)) diff = 1;
        for (int i = 0; i < 64; i++) { int16_t v; memcpy(&v, g1 + DST + 2 * i, 2); if (v == 32767 || v == -32768) { satc++; break; } }
        if (diff && kind != 5 && bad < 5) {
            fprintf(stderr, "IDCT differs (kind %d, cw %x):", kind, cw);
            for (int i = 0; i < 8; i++) { uint32_t a = get32(s1, REGS[i]), b = get32(s2, REGS[i]); if (a != b) fprintf(stderr, " r%d %x/%x", i, a, b); }
            for (uint32_t i = 0; i < WSZ; i += 4) if (get32(g1, W + i) != get32(g2, W + i)) { fprintf(stderr, " mem +%x %08x/%08x", i, get32(g1, W + i), get32(g2, W + i)); break; }
            for (uint32_t i = 0; i < 0x110; i += 4) if (get32(g1, E - 0x100 + i) != get32(g2, E - 0x100 + i)) { fprintf(stderr, " stack E%+d", (int)i - 0x100); break; }
            fprintf(stderr, "\n");
        }
        if (kind == 5 && diff) {          /* inf/NaN inputs: allowed to differ only in NaN bit patterns in tmp */
            int real = memcmp(g1 + DST, g2 + DST, 128) != 0 || memcmp(g1 + E - 0x100, g2 + E - 0x100, 0x110) != 0;
            for (int i = 0; i < 8; i++) if (memcmp(s1 + REGS[i], s2 + REGS[i], 4)) real = 1;
            for (uint32_t i = 0; i < 0x100; i += 4) {
                const uint32_t a = get32(g1, TMP + i), b = get32(g2, TMP + i);
                if (a != b && !((a & 0x7F800000u) == 0x7F800000u && (a & 0x7FFFFFu) && (b & 0x7F800000u) == 0x7F800000u && (b & 0x7FFFFFu))) real = 1;
            }
            if (!real) { nanonly++; continue; }
        }
        bad += diff;
    }
    printf("IDCT 0x80D160: %u cases, %u differ (cases with saturated outputs: %u; all four rounding modes); cases with "
           "inf/NaN inputs differing only in NaN sign/payload in the float temporary (host operand order / default NaN, "
           "the int16 output identical): %u\n", cases, bad, satc, nanonly);
    if (bad) exit(1);
}

/* wave deformation 0x44A220: random waves (phase in both halves, amplitude, increment, count 0..40), input vertices
 * around the wave (so all five cases occur), w in [0, 1], CW 0x7F / 0x27F, random x87 TOP and status bits */
static void test_wave(uint8_t *g1, uint8_t *g2, unsigned cases) {
    const uint32_t W = 0x00100000u, WSZ = 0x4000u, E = 0x001F0000u, OBJ = W, P1 = W + 0x40, P2 = W + 0x80, IN = W + 0x100, OUT = W + 0x1100;
    unsigned bad[2] = {0, 0}, runs[2] = {0, 0}, verts = 0;
    for (unsigned c = 0; c < cases; c++) {
        const uint16_t cw = c & 1 ? 0x027F : 0x007F;
        for (uint32_t i = 0; i < WSZ; i += 4) put32(g1, W + i, rnd() ^ (rnd() << 12));
        const uint32_t n = rnd() % 8 == 0 ? 0 : 1 + rnd() % 40;
        g1[OBJ + 2] = (uint8_t)n; g1[OBJ + 3] = (uint8_t)(n >> 8);
        put32(g1, OBJ + 8, rnd() & 0xFFFF); put32(g1, OBJ + 0x0C, rnd() & 0xFFFF); put32(g1, OBJ + 0x10, rnd() % 4096);
        put32(g1, OBJ + 0x18, P1); put32(g1, P1 + 4, P2);
        const float amp = rnd() % 16 == 0 ? 0.0f : fr(0.0f, 20.0f); memcpy(g1 + P2 + 0x14, &amp, 4);
        for (uint32_t i = 0; i < 40; i++) {
            float x0 = fr(-50.0f, 50.0f), x1 = rnd() % 8 == 0 ? 0.0f : fr(-30.0f, 60.0f), x2 = fr(-50.0f, 50.0f);
            if (rnd() % 16 == 0) x1 = -x1;
            memcpy(g1 + IN + 0x18 * i, &x0, 4); memcpy(g1 + IN + 0x18 * i + 4, &x1, 4); memcpy(g1 + IN + 0x18 * i + 8, &x2, 4);
        }
        const float w = rnd() % 8 == 0 ? (rnd() & 1 ? 0.0f : 1.0f) : fr(0.0f, 1.0f);
        for (uint32_t i = E - 0x100; i < E + 0x10; i += 4) put32(g1, i, rnd());
        put32(g1, E, 0x401000u); put32(g1, E + 4, IN); memcpy(g1 + E + 8, &w, 4);
        memcpy(g2 + W, g1 + W, WSZ); memcpy(g2 + E - 0x100, g1 + E - 0x100, 0x110);
        uint8_t s1[4096], s2[4096]; memset(s1, 0, sizeof s1);
        for (int i = 0; i < 7; i++) put32(s1, REGS[i], rnd());
        put32(s1, HOST_EAX, OBJ); put32(s1, HOST_ECX, OUT); put32(s1, HOST_ESP, E);
        memcpy(s1 + HOST_FPU_CW, &cw, 2);
        const uint16_t sw = (uint16_t)(((rnd() & 7) << 11) | (rnd() & 0x4500)); memcpy(s1 + HOST_FPU_SW, &sw, 2);
        memcpy(s2, s1, sizeof s1);
        sub_44a220(s1, 0x44a220, g1);
        native_44a220(s2, 0x44a220, g2);
        int diff = memcmp(g1 + W, g2 + W, WSZ) != 0 || memcmp(g1 + E - 0x100, g2 + E - 0x100, 0x110) != 0;
        for (int i = 0; i < 8; i++) if (memcmp(s1 + REGS[i], s2 + REGS[i], 4)) diff = 1;
        if (memcmp(s1 + HOST_FPU_SW, s2 + HOST_FPU_SW, 2)) diff = 1;
        runs[c & 1]++; verts += n;
        if (diff && bad[0] + bad[1] < 5) {
            uint16_t w1, w2; memcpy(&w1, s1 + HOST_FPU_SW, 2); memcpy(&w2, s2 + HOST_FPU_SW, 2);
            fprintf(stderr, "wave differs (case %u, cw %x, n %u, SW %04x/%04x):", c, cw, n, w1, w2);
            for (int i = 0; i < 8; i++) { uint32_t a = get32(s1, REGS[i]), b = get32(s2, REGS[i]); if (a != b) fprintf(stderr, " r%d %x/%x", i, a, b); }
            for (uint32_t i = 0; i < WSZ; i += 4) if (get32(g1, W + i) != get32(g2, W + i)) { fprintf(stderr, " mem +%x %08x/%08x", i, get32(g1, W + i), get32(g2, W + i)); break; }
            for (uint32_t i = 0; i < 0x110; i += 4) if (get32(g1, E - 0x100 + i) != get32(g2, E - 0x100 + i)) { fprintf(stderr, " stack E%+d", (int)i - 0x100); break; }
            fprintf(stderr, "\n");
        }
        bad[c & 1] += diff;
    }
    extern unsigned sa2v_misc_wave_cases[5];
    printf("wave deformation 0x44A220: PC24 %u cases, %u differ; PC53 %u cases, %u differ; vertices: %u (cases A x1<0: %u, "
           "B sin/cos: %u, C Y==0: %u, D sin/cos: %u, E V==0: %u)\n", runs[0], bad[0], runs[1], bad[1], verts,
           sa2v_misc_wave_cases[0], sa2v_misc_wave_cases[1], sa2v_misc_wave_cases[2], sa2v_misc_wave_cases[3], sa2v_misc_wave_cases[4]);
    if (bad[0] || bad[1]) exit(1);
}

/* CRI sound DSP. The exact build (-DSA2V_CRI_EXACT, this binary) must match bit for bit; the float build is checked
 * for its error in the NEON-emulation binary. */
static float snd_val(void) {           /* audio-like samples, sometimes tiny (denormal range) or zero */
    const uint32_t r = rnd() % 32;
    if (r == 0) return 0.0f;
    if (r == 1) return fr(-1.0f, 1.0f) * 1e-39f;
    return fr(-1.5f, 1.5f);
}
/* mix 0x8418B0 and add 0x832DA0: n 0..100, dst/src disjoint, the same, or overlapping by a few elements */
static void test_mixadd(uint8_t *g1, uint8_t *g2, unsigned cases, int float_build) {
    const uint32_t W = 0x00100000u, WSZ = 0x2000u, E = 0x001F0000u;
    unsigned bad[2] = {0, 0}, runs[2] = {0, 0}, overlap = 0;
    double worst = 0, worst_ov = 0;
    for (unsigned c = 0; c < cases; c++) {
        const int fn = c & 1;                          /* 0: mix, 1: add */
        const uint16_t cw = (c >> 1) & 1 ? 0x027F : 0x007F;
        for (uint32_t i = 0; i < WSZ; i += 4) { float f = snd_val(); memcpy(g1 + W + i, &f, 4); }
        const uint32_t n = rnd() % 101, kind = rnd() % 4;
        const uint32_t dst = W + 0x100 + 4 * (rnd() % 64);
        uint32_t src = kind == 0 ? W + 0x1000 + 4 * (rnd() % 64) : kind == 1 ? dst : dst + 4 * (int32_t)((int)(rnd() % 17) - 8);
        if (kind >= 2) overlap++;
        const float gain = rnd() % 8 == 0 ? 0.0f : fr(-2.0f, 2.0f);
        put32(g1, E, 0x841F3Fu); put32(g1, E + 4, dst); put32(g1, E + 8, src); put32(g1, E + 12, n); memcpy(g1 + E + 16, &gain, 4);
        memcpy(g2 + W, g1 + W, WSZ); memcpy(g2 + E, g1 + E, 0x20);
        uint8_t s1[4096], s2[4096]; memset(s1, 0, sizeof s1);
        for (int i = 0; i < 7; i++) put32(s1, REGS[i], rnd());
        put32(s1, HOST_ESP, E); memcpy(s1 + HOST_FPU_CW, &cw, 2);
        memcpy(s2, s1, sizeof s1);
        if (fn) { sub_832da0(s1, 0x832da0, g1); native_832da0(s2, 0x832da0, g2); }
        else { sub_8418b0(s1, 0x8418b0, g1); native_8418b0(s2, 0x8418b0, g2); }
        int diff = 0;
        if (float_build && !fn) {                     /* float build of the mix: error against the exact result */
            for (uint32_t i = 0; i < WSZ; i += 4) {
                float a, b; memcpy(&a, g1 + W + i, 4); memcpy(&b, g2 + W + i, 4);
                const double e = fabs((double)a - b) / (fabs((double)a) + 1.0);   /* samples are O(1): absolute near 0 */
                if (kind >= 2) { if (e > worst_ov) worst_ov = e; continue; }   /* overlapping: errors feed back */
                if (e > worst) worst = e;
                if (e > 1e-6) diff = 1;
            }
        } else diff = memcmp(g1 + W, g2 + W, WSZ) != 0;
        for (int i = 0; i < 8; i++) if (memcmp(s1 + REGS[i], s2 + REGS[i], 4)) diff = 1;
        runs[fn]++;
        if (diff && bad[0] + bad[1] < 5) {
            fprintf(stderr, "%s differs (n %u, kind %u, cw %x):", fn ? "add" : "mix", n, kind, cw);
            for (int i = 0; i < 8; i++) { uint32_t a = get32(s1, REGS[i]), b = get32(s2, REGS[i]); if (a != b) fprintf(stderr, " r%d %x/%x", i, a, b); }
            for (uint32_t i = 0; i < WSZ; i += 4) if (get32(g1, W + i) != get32(g2, W + i)) { fprintf(stderr, " mem +%x %08x/%08x", i, get32(g1, W + i), get32(g2, W + i)); break; }
            fprintf(stderr, "\n");
        }
        bad[fn] += diff;
    }
    if (float_build)
        printf("mix 0x8418B0, float build: %u cases, %u beyond 1e-6 of |exact| + 1 with separate or identical buffers "
               "(worst %.2e; overlapping buffers, where errors feed back: worst %.2e); add 0x832DA0: %u cases, %u differ\n",
               runs[0], bad[0], worst, worst_ov, runs[1], bad[1]);
    else
        printf("mix 0x8418B0: %u cases, %u differ; add 0x832DA0: %u cases, %u differ (CW 7F/27F; overlapping buffers: %u)\n",
               runs[0], bad[0], runs[1], bad[1], overlap);
    if (bad[0] || bad[1]) exit(1);
}

#ifdef MISC_CRI_FLOAT   /* the float network replaces the translated one; its comb and biquad are not linked */
void *sub_843400(void *s, uint32_t pc, void *m) { (void)s; (void)m; fprintf(stderr, "unexpected 0x%x\n", pc); exit(3); }
void *sub_842500(void *s, uint32_t pc, void *m) { (void)s; (void)m; fprintf(stderr, "unexpected 0x%x\n", pc); exit(3); }
#endif
/* the input hook both units call first ([[unit+8]]'s first virtual, thiscall (B), ret 4): a logging fake */
void *sub_501200(void *st, uint32_t pc, void *m) {
    uint8_t *s = st, *g = m; (void)pc;
    const uint32_t h = log_call(s, g, 0x501200, 1);
    put32(s, HOST_EAX, h); put32(s, HOST_ECX, h * 3); put32(s, HOST_EDX, h * 5);
    put32(s, HOST_ESP, get32(s, HOST_ESP) + 8);
    return m;
}

#define RV_OBJ 0x00A00000u
#define RV_RINGS 0x00B00000u
static uint32_t rv_next;
static void rv_ring(uint8_t *g, uint32_t o, uint32_t fw, uint32_t fm, uint32_t fr_, uint32_t fd) {
    const uint32_t mask = 0x3FF;
    put32(g, o + fm, mask); put32(g, o + fr_, rv_next); put32(g, o + fd, 1 + rnd() % 900); put32(g, o + fw, rnd() & mask);
    for (uint32_t i = 0; i <= mask; i++) { float f = fr(-0.5f, 0.5f); memcpy(g + rv_next + 4 * i, &f, 4); }
    rv_next += 4 * (mask + 1);
}
/* a reverb unit like tools/x87sem/difftest/cri_native_diff.c's */
static void rv_setup(uint8_t *g) {
    rv_next = RV_RINGS;
    { float f = fr(0.2f, 1.0f); memcpy(g + RV_OBJ + 0x744, &f, 4); }
    rv_ring(g, RV_OBJ, 0x734, 0x738, 0x728, 0x730);
    const uint32_t st[5][6] = {{0x680, 0x684, 0x674, 0x67C, 0x68C, 0x690}, {0x6A4, 0x6A8, 0x698, 0x6A0, 0x6B0, 0x6B4},
                               {0x6C8, 0x6CC, 0x6BC, 0x6C4, 0x6D4, 0x6D8}, {0x6EC, 0x6F0, 0x6E0, 0x6E8, 0x6F8, 0x6FC},
                               {0x710, 0x714, 0x704, 0x70C, 0x71C, 0x720}};
    for (int k = 0; k < 5; k++) {
        rv_ring(g, RV_OBJ, st[k][0], st[k][1], st[k][2], st[k][3]);
        float a = fr(-0.7f, 0.7f), b = fr(0.5f, 1.0f); memcpy(g + RV_OBJ + st[k][4], &a, 4); memcpy(g + RV_OBJ + st[k][5], &b, 4);
    }
    for (int k = 0; k < 9; k++) {
        const uint32_t c = RV_OBJ + 0x1C + 0xB4 * k, b = c + 0x20;
        rv_ring(g, c, 0x10, 0x14, 0x04, 0x0C);
        const float v[] = {fr(0.3f, 0.8f), fr(0.5f, 1.0f), fr(-0.3f, 0.3f), fr(-0.2f, 0.2f), fr(0.2f, 0.6f), fr(0.1f, 0.3f), fr(0.0f, 0.2f)};
        memcpy(g + c + 0x1C, &v[0], 4); memcpy(g + b + 0x08, &v[1], 4); memcpy(g + b + 0x14, &v[2], 4); memcpy(g + b + 0x18, &v[3], 4);
        memcpy(g + b + 0x54, &v[4], 4); memcpy(g + b + 0x58, &v[5], 4); memcpy(g + b + 0x5C, &v[6], 4);
        for (uint32_t f = 0x34; f <= 0x38; f += 4) { float x = fr(-0.1f, 0.1f); memcpy(g + b + f, &x, 4); }
        for (uint32_t f = 0x78; f <= 0x7C; f += 4) { float x = fr(-0.1f, 0.1f); memcpy(g + b + f, &x, 4); }
    }
    const uint32_t kd[8] = {0x905240, 0x905D88, 0x899278, 0x899270, 0x905738, 0x899268, 0x905748, 0x899260};
    for (int i = 0; i < 8; i++) { double d = fr(-0.6f, 0.6f); memcpy(g + kd[i], &d, 8); }
    { float h = 0.5f; memcpy(g + 0x93290C, &h, 4); }
}
/* the reverb send loop 0x833E00 and the echo 0x832970: channel sets with 0-5 channels, n 0..48, silent or live
 * input, hook present or not, the unit enabled or not; CW 0x27F (the sound thread) and 0x7F */
static void test_units(uint8_t *g1, uint8_t *g2, unsigned cases) {
    const uint32_t W = 0x00100000u, WSZ = 0x2000u, E = 0x001F0000u, Bs = W, BUF = W + 0x100, HOOK = W + 0x80, U = W + 0x1800;
    unsigned bad[2] = {0, 0}, runs[2] = {0, 0}, samples = 0;
    for (unsigned c = 0; c < cases; c++) {
        const int fn = c & 1;                          /* 0: reverb loop, 1: echo */
        const uint16_t cw = (c >> 1) % 4 == 3 ? 0x007F : 0x027F;
        for (uint32_t i = 0; i < WSZ; i += 4) { float f = snd_val(); memcpy(g1 + W + i, &f, 4); }
        const uint32_t nch = rnd() % 6, n = rnd() % 49;
        for (uint32_t k = 0; k < 4; k++) put32(g1, Bs + 4 * k, BUF + 0x100 * k);
        put32(g1, Bs + 0x40, nch); put32(g1, Bs + 0x44, rnd() % 3); put32(g1, Bs + 0x48, n); g1[Bs + 0x50] = (uint8_t)(rnd() % 3 ? 1 : 0);
        put32(g1, HOOK, rnd() & 1 ? HOOK + 8 : 0); put32(g1, HOOK + 8, HOOK + 16); put32(g1, HOOK + 16, 0x501200u);
        uint32_t unit;
        if (!fn) {
            if (c % 64 == 0) { memset(g1 + RV_OBJ, 0, 0x900); rv_setup(g1); memcpy(g2 + RV_OBJ, g1 + RV_OBJ, 0x900); memcpy(g2 + RV_RINGS, g1 + RV_RINGS, 0x10000);
                               const uint32_t kd[8] = {0x905240, 0x905D88, 0x899278, 0x899270, 0x905738, 0x899268, 0x905748, 0x899260};
                               for (int i = 0; i < 8; i++) memcpy(g2 + kd[i], g1 + kd[i], 8); memcpy(g2 + 0x93290C, g1 + 0x93290C, 4); }
            unit = RV_OBJ; put32(g1, RV_OBJ + 8, HOOK); put32(g1, RV_OBJ + 0x80C, rnd() % 8 ? 1 : 0);
            put32(g2, RV_OBJ + 8, HOOK); put32(g2, RV_OBJ + 0x80C, get32(g1, RV_OBJ + 0x80C));
        } else {
            unit = U; put32(g1, U + 8, HOOK); put32(g1, U + 0x20, W + 0x1000); put32(g1, U + 0x28, 1 + rnd() % 200);
            put32(g1, U + 0x2C, rnd() & 0x1FF); put32(g1, U + 0x30, 0x1FF); { float f = fr(-0.9f, 0.9f); memcpy(g1 + U + 0x38, &f, 4); }
            put32(g1, U + 0x48, rnd() % 8 ? 1 : 0);
        }
        put32(g1, E, 0x832FFFu); put32(g1, E + 4, Bs);
        for (uint32_t i = E - 0x80; i < E; i += 4) put32(g1, i, rnd());
        memcpy(g2 + W, g1 + W, WSZ); memcpy(g2 + E - 0x80, g1 + E - 0x80, 0x90);
        uint8_t s1[4096], s2[4096]; memset(s1, 0, sizeof s1);
        for (int i = 0; i < 7; i++) put32(s1, REGS[i], rnd());
        put32(s1, HOST_ESP, E); put32(s1, HOST_ECX, unit); memcpy(s1 + HOST_FPU_CW, &cw, 2);
        const uint16_t sw = (uint16_t)((rnd() & 7) << 11); memcpy(s1 + HOST_FPU_SW, &sw, 2);
        memcpy(s2, s1, sizeof s1);
        cam_run = 0; cam_nlog = 0; memset(cam_log, 0, sizeof cam_log);
        if (fn) sub_832970(s1, 0x832970, g1); else sub_833e00(s1, 0x833e00, g1);
        const uint32_t n0 = cam_nlog; cam_run = 1; cam_nlog = 0;
        if (fn) native_832970(s2, 0x832970, g2); else native_833e00(s2, 0x833e00, g2);
        int diff = n0 != cam_nlog || memcmp(cam_log[0], cam_log[1], sizeof cam_log[0]) != 0;
        diff |= memcmp(g1 + W, g2 + W, WSZ) != 0 || memcmp(g1 + E - 0x80, g2 + E - 0x80, 0x90) != 0;
        if (!fn) diff |= memcmp(g1 + RV_OBJ, g2 + RV_OBJ, 0x900) != 0 || memcmp(g1 + RV_RINGS, g2 + RV_RINGS, 0x10000) != 0;
        for (int i = 0; i < 8; i++) if (memcmp(s1 + REGS[i], s2 + REGS[i], 4)) diff = 1;
        uint16_t w1, w2; memcpy(&w1, s1 + HOST_FPU_SW, 2); memcpy(&w2, s2 + HOST_FPU_SW, 2);
        if ((w1 ^ w2) & 0x3800u) diff = 1;
        runs[fn]++; samples += n;
        if (diff && bad[0] + bad[1] < 6) {
            fprintf(stderr, "%s differs (nch %u n %u cw %x live %u/%u):", fn ? "echo" : "reverb loop", nch, n, cw, get32(g1, Bs + 0x44), g1[Bs + 0x50]);
            for (int i = 0; i < 8; i++) { uint32_t a = get32(s1, REGS[i]), b = get32(s2, REGS[i]); if (a != b) fprintf(stderr, " r%d %x/%x", i, a, b); }
            for (uint32_t i = 0; i < WSZ; i += 4) if (get32(g1, W + i) != get32(g2, W + i)) { fprintf(stderr, " mem +%x %08x/%08x", i, get32(g1, W + i), get32(g2, W + i)); break; }
            for (uint32_t i = 0; i < 0x90; i += 4) if (get32(g1, E - 0x80 + i) != get32(g2, E - 0x80 + i)) { fprintf(stderr, " stack E%+d", (int)i - 0x80); break; }
            fprintf(stderr, " calls %u/%u\n", n0, cam_nlog);
        }
        bad[fn] += diff;
    }
#ifdef MISC_CRI_FLOAT
    printf("reverb send loop 0x833E00, float build (block + NEON model vs the float network per sample): %u cases, %u differ; "
           "echo 0x832970: %u cases, %u differ; samples: %u\n", runs[0], bad[0], runs[1], bad[1], samples);
#else
    printf("reverb send loop 0x833E00: %u cases, %u differ; echo 0x832970: %u cases, %u differ; samples: %u\n",
           runs[0], bad[0], runs[1], bad[1], samples);
#endif
    if (bad[0] || bad[1]) exit(1);
}

/* the CRI error reporter, a logging fake (0x853A30 calls it on a channel-count mismatch) */
void *sub_85210d(void *st, uint32_t pc, void *m) {
    uint8_t *s = st, *g = m; (void)pc;
    const uint32_t h = log_call(s, g, 0x85210d, 5);
    put32(s, HOST_EAX, h); put32(s, HOST_ECX, h * 3); put32(s, HOST_EDX, h * 5);
    put32(s, HOST_ESP, get32(s, HOST_ESP) + 4);
    return m;
}
/* ADX decoder 0x853A30: 1-2 channels (sometimes a mismatching count), random keys/coefficients/history, frames
 * limited by each of the three caps, end-of-stream headers, CW 0x27F and 0x7F */
static void test_adx(uint8_t *g1, uint8_t *g2, unsigned cases) {
    const uint32_t W = 0x00100000u, WSZ = 0x4000u, E = 0x001F0000u, S = W, IN = W + 0x100, OUTP = W + 0x80, O0 = W + 0x1000, CNT = W + 0x90;
    unsigned bad = 0, frames_total = 0, stops = 0, mism = 0;
    for (unsigned c = 0; c < cases; c++) {
        const uint16_t cw = c % 4 == 3 ? 0x007F : 0x027F;
        for (uint32_t i = 0; i < WSZ; i += 4) put32(g1, W + i, rnd() ^ (rnd() << 12));
        const uint32_t nch = 1 + rnd() % 2;
        g1[S] = (uint8_t)nch;
        const uint16_t key = rnd() & 0x7FFF, mul = rnd(), add = rnd();
        int16_t k8 = (int16_t)(rnd() % 8192), k10 = (int16_t)(-(int)(rnd() % 4096));
        memcpy(g1 + S + 2, &key, 2); memcpy(g1 + S + 4, &mul, 2); memcpy(g1 + S + 6, &add, 2);
        memcpy(g1 + S + 8, &k8, 2); memcpy(g1 + S + 10, &k10, 2);
        for (uint32_t ch = 0; ch < 2; ch++) { float a = fr(-1.0f, 1.0f) * (rnd() % 4 ? 3000.0f : 1e-30f), b = fr(-3000.0f, 3000.0f);
            memcpy(g1 + S + 0x2C + 8 * ch, &a, 4); memcpy(g1 + S + 0x30 + 8 * ch, &b, 4); }
        const uint32_t nfr = 1 + rnd() % 8;
        for (uint32_t f = 0; f < nfr; f++) for (uint32_t ch = 0; ch < nch; ch++) {
            const uint32_t a = IN + 18 * (f * nch + ch);
            g1[a] = (uint8_t)(rnd() % 40 == 0 ? 0x80 | (rnd() & 0x7F) : rnd() & 0x7F);
        }
        put32(g1, OUTP, O0); put32(g1, OUTP + 4, O0 + 0x1000);
        const int mm = rnd() % 32 == 0;
        mism += mm;
        put32(g1, E, 0x848FB9u); put32(g1, E + 4, S); put32(g1, E + 8, rnd() % 300); put32(g1, E + 12, IN);
        put32(g1, E + 16, rnd() % (18 * nch * 10)); put32(g1, E + 20, CNT); put32(g1, E + 24, mm ? nch + 1 : nch);
        put32(g1, E + 28, OUTP); put32(g1, E + 32, rnd() % 400);
        for (uint32_t i = E - 0x80; i < E; i += 4) put32(g1, i, rnd());
        memcpy(g2 + W, g1 + W, WSZ); memcpy(g2 + E - 0x80, g1 + E - 0x80, 0xA4);
        uint8_t s1[4096], s2[4096]; memset(s1, 0, sizeof s1);
        for (int i = 0; i < 7; i++) put32(s1, REGS[i], rnd());
        put32(s1, HOST_ESP, E); memcpy(s1 + HOST_FPU_CW, &cw, 2);
        const uint16_t sw = (uint16_t)((rnd() & 7) << 11); memcpy(s1 + HOST_FPU_SW, &sw, 2);
        memcpy(s2, s1, sizeof s1);
        cam_run = 0; cam_nlog = 0; memset(cam_log, 0, sizeof cam_log);
        sub_853a30(s1, 0x853a30, g1);
        const uint32_t n0 = cam_nlog; cam_run = 1; cam_nlog = 0;
        native_853a30(s2, 0x853a30, g2);
        int diff = n0 != cam_nlog || memcmp(cam_log[0], cam_log[1], sizeof cam_log[0]) != 0;
        diff |= memcmp(g1 + W, g2 + W, WSZ) != 0 || memcmp(g1 + E - 0x80, g2 + E - 0x80, 0xA4) != 0;
        for (int i = 0; i < 8; i++) if (memcmp(s1 + REGS[i], s2 + REGS[i], 4)) diff = 1;
        uint16_t w1, w2; memcpy(&w1, s1 + HOST_FPU_SW, 2); memcpy(&w2, s2 + HOST_FPU_SW, 2);
        if ((w1 ^ w2) & 0x3800u) diff = 1;
        if (!mm) frames_total += get32(s1, HOST_ECX);
        if (!mm && get32(s1, HOST_ECX) < get32(g1, E + 4)) stops++;
        if (diff && bad < 5) {
            fprintf(stderr, "ADX differs (case %u, nch %u, cw %x):", c, nch, cw);
            for (int i = 0; i < 8; i++) { uint32_t a = get32(s1, REGS[i]), b = get32(s2, REGS[i]); if (a != b) fprintf(stderr, " r%d %x/%x", i, a, b); }
            for (uint32_t i = 0; i < WSZ; i += 4) if (get32(g1, W + i) != get32(g2, W + i)) { fprintf(stderr, " mem +%x %08x/%08x", i, get32(g1, W + i), get32(g2, W + i)); break; }
            for (uint32_t i = 0; i < 0xA4; i += 4) if (get32(g1, E - 0x80 + i) != get32(g2, E - 0x80 + i)) { fprintf(stderr, " stack E%+d", (int)i - 0x80); break; }
            fprintf(stderr, "\n");
        }
        bad += diff;
    }
    printf("ADX decoder 0x853A30: %u cases, %u differ (frames decoded: %u; stopped by an end header: %u; channel-count "
           "mismatches: %u)\n", cases, bad, frames_total, stops, mism);
    if (bad) exit(1);
}

/* the converter's input hook ([[R+8]]'s first virtual, thiscall (&L), ret 4): logs its call and fills L with a
 * deterministic set: a channel count, a sample count, per-channel "has signal" flags and samples */
static uint32_t sr_nch, sr_n, sr_flags;
void *sub_501300(void *st, uint32_t pc, void *m) {
    uint8_t *s = st, *g = m; (void)pc;
    const uint32_t L = get32(g, get32(s, HOST_ESP) + 4);
    uint32_t h = log_call(s, g, 0x501300, 1);
    {   /* the SEH chain as the callee sees it: fs:[0] and the record it points at, and the frame cookie */
        const uint32_t fsb = get32(s, HOST_DSBASE - 16), rec = get32(g, fsb);
        h = mix(mix(mix(mix(mix(h, rec), get32(g, rec)), get32(g, rec + 4)), get32(g, rec + 8)), get32(g, rec - 4));
        if (cam_nlog < 1024) cam_log[cam_run][cam_nlog++] = h;
    }
    put32(g, L + 0x44, sr_nch); put32(g, L + 0x48, sr_n);
    for (uint32_t i = 0; i < 8; i++) {
        g[L + 0x50 + i] = (uint8_t)((sr_flags >> i) & 1);
        const uint32_t b = get32(g, L + 4 * i);
        for (uint32_t k = 0; k < 0x81 && b; k++) { float f = (float)((int32_t)(mix(h, i * 977 + k) % 20001u) - 10000) * 1e-4f; memcpy(g + b + 4 * k, &f, 4); }
    }
    put32(s, HOST_EAX, h); put32(s, HOST_ECX, h * 3); put32(s, HOST_EDX, h * 5);
    put32(s, HOST_ESP, get32(s, HOST_ESP) + 8);
    return m;
}
/* resampler 0x8494D0: rates 0.1-3, phases, a4 0..80 output samples, a5 start offsets, 0-4 channels with signal
 * flags, first-call flags, B channel counts, short input, hook present or not, CW 0x27F / 0x7F; the SEH chain head
 * (fs:[0]) and the whole frame region the callers could see are compared, and the frame's SEH record/cookies */
static void test_resampler(uint8_t *g1, uint8_t *g2, unsigned cases) {
    const uint32_t W = 0x00100000u, WSZ = 0x6000u, Ehi = 0x001F0000u, R = W, Bs = W + 0x200, HOOK = W + 0x100, TIB = W + 0x300;
    const uint32_t OB = W + 0x1000;     /* output buffers: 4 x 0x400 */
    unsigned bad = 0, silent = 0, shortin = 0, nonzero = 0;
    for (unsigned c = 0; c < cases; c++) {
        /* every other case the stack sits low (ESP near 0x4000, below the output set): the frame's local channel
         * set then lies below B, so L - B wraps in 32 bits (a native computing guest addresses in 64 bits faults) */
        const uint32_t E = (c & 1) ? Ehi : 0x00004000u;
        const uint16_t cw = c % 4 == 3 ? 0x007F : 0x027F;
        for (uint32_t i = 0; i < WSZ; i += 4) { float f = fr(-1.0f, 1.0f); memcpy(g1 + W + i, &f, 4); }
        static const float exact_rates[] = {0.25f, 0.5f, 1.0f, 2.0f, 0.75f};
        const int ex = rnd() % 4 == 0;      /* rates and phases that land exactly on 1.0 (the >= 1 boundary) */
        const float rate = ex ? exact_rates[rnd() % 5] : rnd() % 4 == 0 ? fr(1.0f, 3.0f) : fr(0.1f, 1.0f);
        const float ph = ex ? 0.25f * (float)(rnd() % 4) : fr(0.0f, 1.0f);
        memcpy(g1 + R + 0x1C, &rate, 4); memcpy(g1 + R + 0x20, &ph, 4);
        put32(g1, R + 8, rnd() % 8 ? HOOK : HOOK + 0x40); put32(g1, HOOK, HOOK + 8); put32(g1, HOOK + 8, HOOK + 0x10); put32(g1, HOOK + 0x10, 0x501300u); put32(g1, HOOK + 0x40, 0);
        for (uint32_t i = 0; i < 16; i++) g1[R + 0x64 + i] = (uint8_t)(rnd() % 4 == 0);
        const uint32_t bn = rnd() % 5;
        put32(g1, Bs + 0x40, bn); put32(g1, Bs + 0x48, 0x100);
        for (uint32_t i = 0; i < 16; i++) { put32(g1, Bs + 4 * i, OB + 0x400 * (i & 3)); g1[Bs + 0x50 + i] = (uint8_t)(rnd() & 1); }
        sr_nch = rnd() % 5; sr_n = rnd() % 0x82; sr_flags = rnd() & 0xFF;
        const uint32_t a3 = rnd() % 6 == 0 ? rnd() % (sr_n + 1) : sr_n + rnd() % 10, a4 = rnd() % 81, a5 = rnd() % 4 == 0 ? rnd() % 64 : 0;
        if (a3 < sr_n && get32(g1, R + 8) == HOOK) {} 
        put32(g1, TIB, 0x12345678u);
        const float a2 = fr(0.5f, 2.0f);
        put32(g1, E, 0x84AE2Au); put32(g1, E + 4, Bs); memcpy(g1 + E + 8, &a2, 4); put32(g1, E + 12, a3); put32(g1, E + 16, a4); put32(g1, E + 20, a5);
        for (uint32_t i = E - 0x1200; i < E; i += 4) put32(g1, i, rnd());
        put32(g1, 0x01D19BA4u, rnd() & 1); put32(g2, 0x01D19BA4u, get32(g1, 0x01D19BA4u));
        put32(g1, 0x00917300u, 0xBB40E64Eu ^ c); put32(g2, 0x00917300u, get32(g1, 0x00917300u));
        { float k = 1e-20f; memcpy(g1 + 0x008971F4u, &k, 4); memcpy(g2 + 0x008971F4u, &k, 4); }
        memcpy(g2 + W, g1 + W, WSZ); memcpy(g2 + E - 0x1200, g1 + E - 0x1200, 0x1220);
        uint8_t s1[4096], s2[4096]; memset(s1, 0, sizeof s1);
        for (int i = 0; i < 7; i++) put32(s1, REGS[i], rnd());
        put32(s1, HOST_ESP, E); put32(s1, HOST_ECX, R); put32(s1, HOST_DSBASE - 16, TIB);
        memcpy(s1 + HOST_FPU_CW, &cw, 2);
        const uint16_t sw = (uint16_t)((rnd() & 7) << 11); memcpy(s1 + HOST_FPU_SW, &sw, 2);
        memcpy(s2, s1, sizeof s1);
        cam_run = 0; cam_nlog = 0; memset(cam_log, 0, sizeof cam_log);
        sub_8494d0(s1, 0x8494d0, g1);
        const uint32_t n0 = cam_nlog; cam_run = 1; cam_nlog = 0;
        native_8494d0(s2, 0x8494d0, g2);
        int diff = n0 != cam_nlog || memcmp(cam_log[0], cam_log[1], sizeof cam_log[0]) != 0, where = 0;
        if (memcmp(g1 + W, g2 + W, WSZ)) { diff = 1; where = 1; }
        if (memcmp(g1 + E - 0x10, g2 + E - 0x10, 0x30)) { diff = 1; where = 2; }      /* SEH record, cookie, args */
        const uint32_t L = E - 0x10DC + 0x4C;
        if (memcmp(g1 + L, g2 + L, 0x60 + 0x204 * 8)) { diff = 1; where = 3; }        /* the local channel set */
        for (int i = 0; i < 8; i++) if (memcmp(s1 + REGS[i], s2 + REGS[i], 4)) diff = 1;
        if (memcmp(s1 + HOST_FPU_SW, s2 + HOST_FPU_SW, 2)) diff = 1;
        if (memcmp(s1 + HOST_DSBASE - 16, s2 + HOST_DSBASE - 16, 4)) diff = 1;
        if (a3 < sr_n && get32(g1, R + 8) == HOOK) shortin++;
        if (sr_nch && sr_flags != 0xFF) silent++;
        if (get32(s1, HOST_EAX) != 0) nonzero++;
        if (diff && bad < 5) {
            uint16_t w1, w2; memcpy(&w1, s1 + HOST_FPU_SW, 2); memcpy(&w2, s2 + HOST_FPU_SW, 2);
            fprintf(stderr, "resampler differs (case %u, cw %x, nch %u n %u a3 %u a4 %u a5 %u, region %d, SW %04x/%04x, calls %u/%u):",
                    c, cw, sr_nch, sr_n, a3, a4, a5, where, w1, w2, n0, cam_nlog);
            for (int i = 0; i < 8; i++) { uint32_t a = get32(s1, REGS[i]), b = get32(s2, REGS[i]); if (a != b) fprintf(stderr, " r%d %x/%x", i, a, b); }
            for (uint32_t i = 0; i < WSZ; i += 4) if (get32(g1, W + i) != get32(g2, W + i)) { fprintf(stderr, " mem +%x %08x/%08x", i, get32(g1, W + i), get32(g2, W + i)); break; }
            for (uint32_t i = 0; i < 0x30; i += 4) if (get32(g1, E - 0x10 + i) != get32(g2, E - 0x10 + i)) { fprintf(stderr, " frame E%+d %08x/%08x", (int)i - 0x10, get32(g1, E - 0x10 + i), get32(g2, E - 0x10 + i)); break; }
            for (uint32_t i = 0; i < 0x60 + 0x204 * 8; i += 4) if (get32(g1, L + i) != get32(g2, L + i)) { fprintf(stderr, " L+%x %08x/%08x", i, get32(g1, L + i), get32(g2, L + i)); break; }
            fprintf(stderr, "\n");
        }
        bad += diff;
    }
    printf("resampler 0x8494D0: %u cases, %u differ (short input: %u; with a silent channel: %u; EAX nonzero: %u)\n",
           cases, bad, shortin, silent, nonzero);
    if (bad) exit(1);
}

/* gain/route stage 0x831DE0: routing modes, gains (positive, zero, negative, NaN), 0-5 output channels, the input
 * hook (the 0x501300 fake) present or not, CW 0x27F / 0x7F; the SEH chain, frame, L and the outputs compared */
static void test_gainstage(uint8_t *g1, uint8_t *g2, unsigned cases) {
    const uint32_t W = 0x00100000u, WSZ = 0x6000u, Ehi = 0x001F0000u, U = W, Bs = W + 0x200, HOOK = W + 0x100, TIB = W + 0x300;
    const uint32_t OB = W + 0x1000;
    unsigned bad = 0, scaled = 0;
    for (unsigned c = 0; c < cases; c++) {
        /* every other case the stack sits low (ESP near 0x4000, below the output set): the frame's local channel
         * set then lies below B, so L - B wraps in 32 bits (a native computing guest addresses in 64 bits faults) */
        const uint32_t E = (c & 1) ? Ehi : 0x00004000u;
        const uint16_t cw = c % 4 == 3 ? 0x007F : 0x027F;
        for (uint32_t i = 0; i < WSZ; i += 4) { float f = fr(-1.0f, 1.0f); memcpy(g1 + W + i, &f, 4); }
        put32(g1, U + 8, rnd() % 8 ? HOOK : HOOK + 0x40); put32(g1, HOOK, HOOK + 8); put32(g1, HOOK + 8, HOOK + 0x10);
        put32(g1, HOOK + 0x10, 0x501300u); put32(g1, HOOK + 0x40, 0);
        put32(g1, U + 0x1C, rnd() % 4);
        for (uint32_t i = 0; i < 8; i++) { put32(g1, U + 0x44 + 4 * i, rnd() % 10); put32(g1, U + 0x24 + 4 * i, rnd() % 10); }
        /* routing: 0x831C20 sets U+44h.. per mode (1, 2) or copies the user table U+24h.. */
        for (uint32_t i = 0; i < 8; i++) {
            const uint32_t r = rnd() % 8;
            float gv = r == 0 ? 0.0f : r == 1 ? -fr(0.0f, 1.0f) : r == 2 ? __builtin_nanf("") : fr(0.0f, 2.0f);
            memcpy(g1 + U + 0x64 + 4 * i, &gv, 4);
        }
        const uint32_t bn = rnd() % 6;
        put32(g1, Bs + 0x40, bn); put32(g1, Bs + 0x48, rnd() % 0x81);
        for (uint32_t i = 0; i < 16; i++) { put32(g1, Bs + 4 * i, OB + 0x400 * (i & 3)); g1[Bs + 0x50 + i] = (uint8_t)(rnd() & 1); }
        sr_nch = rnd() % 5; sr_n = rnd() % 0x82; sr_flags = rnd() & 0xFF;
        put32(g1, TIB, 0x12345678u);
        put32(g1, E, 0x8321C0u); put32(g1, E + 4, Bs);
        for (uint32_t i = E - 0x1200; i < E; i += 4) put32(g1, i, rnd());
        put32(g1, 0x01D19BA4u, rnd() & 1); put32(g2, 0x01D19BA4u, get32(g1, 0x01D19BA4u));
        put32(g1, 0x00917300u, 0x5C4E1A2Bu ^ c); put32(g2, 0x00917300u, get32(g1, 0x00917300u));
        memcpy(g2 + W, g1 + W, WSZ); memcpy(g2 + E - 0x1200, g1 + E - 0x1200, 0x1220);
        uint8_t s1[4096], s2[4096]; memset(s1, 0, sizeof s1);
        for (int i = 0; i < 7; i++) put32(s1, REGS[i], rnd());
        put32(s1, HOST_ESP, E); put32(s1, HOST_ECX, U); put32(s1, HOST_DSBASE - 16, TIB);
        memcpy(s1 + HOST_FPU_CW, &cw, 2);
        const uint16_t sw = (uint16_t)((rnd() & 7) << 11); memcpy(s1 + HOST_FPU_SW, &sw, 2);
        memcpy(s2, s1, sizeof s1);
        cam_run = 0; cam_nlog = 0; memset(cam_log, 0, sizeof cam_log);
        sub_831de0(s1, 0x831de0, g1);
        const uint32_t n0 = cam_nlog; cam_run = 1; cam_nlog = 0;
        native_831de0(s2, 0x831de0, g2);
        int diff = n0 != cam_nlog || memcmp(cam_log[0], cam_log[1], sizeof cam_log[0]) != 0, where = 0;
        if (memcmp(g1 + W, g2 + W, WSZ)) { diff = 1; where = 1; }
        if (memcmp(g1 + E - 0x10, g2 + E - 0x10, 0x18)) { diff = 1; where = 2; }
        const uint32_t L = E - 0x10BC + 0x2C;
        if (memcmp(g1 + L, g2 + L, 0x60 + 0x204 * 8)) { diff = 1; where = 3; }
        for (int i = 0; i < 8; i++) if (memcmp(s1 + REGS[i], s2 + REGS[i], 4)) diff = 1;
        if (memcmp(s1 + HOST_FPU_SW, s2 + HOST_FPU_SW, 2)) diff = 1;
        if (memcmp(s1 + HOST_DSBASE - 16, s2 + HOST_DSBASE - 16, 4) || get32(g1, TIB) != get32(g2, TIB)) diff = 1;
        for (uint32_t i = 0; i < bn; i++) scaled += g1[Bs + 0x50 + i];
        if (diff && bad < 5) {
            uint16_t w1, w2; memcpy(&w1, s1 + HOST_FPU_SW, 2); memcpy(&w2, s2 + HOST_FPU_SW, 2);
            fprintf(stderr, "gain stage differs (case %u, cw %x, region %d, SW %04x/%04x, calls %u/%u):", c, cw, where, w1, w2, n0, cam_nlog);
            for (int i = 0; i < 8; i++) { uint32_t a = get32(s1, REGS[i]), b = get32(s2, REGS[i]); if (a != b) fprintf(stderr, " r%d %x/%x", i, a, b); }
            for (uint32_t i = 0; i < WSZ; i += 4) if (get32(g1, W + i) != get32(g2, W + i)) { fprintf(stderr, " mem +%x %08x/%08x", i, get32(g1, W + i), get32(g2, W + i)); break; }
            for (uint32_t i = 0; i < 0x60 + 0x204 * 8; i += 4) if (get32(g1, L + i) != get32(g2, L + i)) { fprintf(stderr, " L+%x %08x/%08x", i, get32(g1, L + i), get32(g2, L + i)); break; }
            fprintf(stderr, "\n");
        }
        bad += diff;
    }
    printf("gain stage 0x831DE0: %u cases, %u differ (channels scaled: %u)\n", cases, bad, scaled);
    if (bad) exit(1);
}

/* DirectSound mixer 0x7C75D0: fakes for IDirectSoundBuffer::Lock/Unlock and the voices' get/release; they log the
 * arguments and EAX/ECX/EDX/ESP (C callees: the callee-saved registers they receive are not compared) */
static uint32_t ds_short, ds_fail, ds_out;
static uint32_t log_call3(uint8_t *s, uint8_t *g, uint32_t pc, int nargs) {
    uint32_t h = 2166136261u ^ pc, esp = get32(s, HOST_ESP);
    const unsigned r3[4] = {HOST_EAX, HOST_ECX, HOST_EDX, HOST_ESP};
    for (int i = 0; i < 4; i++) h = mix(h, get32(s, r3[i]));
    for (int i = 0; i < nargs; i++) h = mix(h, get32(g, esp + 4 + 4 * i));
    if (cam_nlog < 1024) cam_log[cam_run][cam_nlog++] = h;
    return h;
}
void *sub_501400(void *st, uint32_t pc, void *m) {        /* Lock (stdcall, 8 args) */
    uint8_t *s = st, *g = m; (void)pc;
    const uint32_t h = log_call3(s, g, 0x501400, 8), esp = get32(s, HOST_ESP), want = get32(g, esp + 12);
    put32(g, get32(g, esp + 16), ds_out); put32(g, get32(g, esp + 20), ds_short ? want / 2 : want);
    put32(s, HOST_EAX, ds_fail ? 0x88780096u : 0); put32(s, HOST_ECX, h); put32(s, HOST_EDX, h * 3);
    put32(s, HOST_ESP, esp + 4 + 32);
    return m;
}
void *sub_501410(void *st, uint32_t pc, void *m) {        /* voice: get samples (cdecl (voice, 1, bytes, &lock)) */
    uint8_t *s = st, *g = m; (void)pc;
    const uint32_t h = log_call3(s, g, 0x501410, 4), esp = get32(s, HOST_ESP), vo = get32(g, esp + 4);
    put32(g, get32(g, esp + 16), get32(g, vo + 4)); put32(g, get32(g, esp + 16) + 4, h);
    put32(s, HOST_EAX, h); put32(s, HOST_ECX, h * 5); put32(s, HOST_EDX, h * 7);
    put32(s, HOST_ESP, esp + 4);
    return m;
}
void *sub_501420(void *st, uint32_t pc, void *m) {        /* voice: release (cdecl (voice, 0, &lock)) */
    uint8_t *s = st, *g = m; (void)pc;
    const uint32_t h = log_call3(s, g, 0x501420, 3);
    put32(s, HOST_EAX, h); put32(s, HOST_ECX, h * 5); put32(s, HOST_EDX, h * 7);
    put32(s, HOST_ESP, get32(s, HOST_ESP) + 4);
    return m;
}
void *sub_501430(void *st, uint32_t pc, void *m) {        /* Unlock (stdcall, 5 args) */
    uint8_t *s = st, *g = m; (void)pc;
    const uint32_t h = log_call3(s, g, 0x501430, 5);
    put32(s, HOST_EAX, 0); put32(s, HOST_ECX, h); put32(s, HOST_EDX, h * 3);
    put32(s, HOST_ESP, get32(s, HOST_ESP) + 4 + 20);
    return m;
}
static void test_dsmix(uint8_t *g1, uint8_t *g2, unsigned cases) {
    const uint32_t W = 0x00100000u, WSZ = 0x30000u, E = 0x001F0000u, M = W, DS = W + 0x800, VO = W + 0x900, VT = W + 0xC00;
    const uint32_t VD = W + 0x1000, OUT = W + 0x20000;
    unsigned bad = 0, clamped = 0, samples = 0;
    for (unsigned c = 0; c < cases; c++) {
        const uint16_t cw = c % 4 == 3 ? 0x007F : 0x027F;
        for (uint32_t i = 0; i < WSZ; i += 4) put32(g1, W + i, rnd() ^ (rnd() << 12));
        put32(g1, M + 0x14, 22050 + rnd() % 30000); put32(g1, M + 0x618, rnd() % 40); put32(g1, M + 0x1C, 1 + rnd() % 7);
        put32(g1, M + 0x20, 0x10000 + rnd() % 0x10000); put32(g1, M + 0x24, rnd() % 0x10000);
        put32(g1, M + 8, DS); put32(g1, DS, VT); put32(g1, VT + 0x2C, 0x501400u); put32(g1, VT + 0x4C, 0x501430u);
        put32(g1, VT + 0x80 + 0x18, 0x501410u); put32(g1, VT + 0x80 + 0x20, 0x501420u);
        for (uint32_t i = 0; i < 32; i++) {
            const uint32_t vo = VO + 8 * i;
            put32(g1, M + 0x598 + 4 * i, vo); put32(g1, vo, VT + 0x80); put32(g1, vo + 4, VD + 0x400 * (i % 32));
            float pan0 = fr(0.0f, 1.0f), pan1 = fr(0.0f, 1.0f), vol = rnd() % 8 ? fr(0.0f, 1.5f) : fr(5.0f, 40.0f);
            memcpy(g1 + M + 0x400 + 8 * i, &pan0, 4); memcpy(g1 + M + 0x404 + 8 * i, &pan1, 4); memcpy(g1 + M + 0x68 + 4 * i, &vol, 4);
            put32(g1, M + 0x620 + 4 * i, rnd() % 6 == 0);
        }
        { float m0 = fr(0.0f, 1.0f), m1 = fr(0.0f, 1.0f); memcpy(g1 + M + 0xE8, &m0, 4); memcpy(g1 + M + 0xEC, &m1, 4); }
        ds_short = rnd() % 6 == 0; ds_fail = rnd() % 20 == 0; ds_out = OUT;
        const uint32_t want = rnd() % 400;
        put32(g1, E, 0x7C8BA9u); put32(g1, E + 4, M);
        for (uint32_t i = E - 0x300; i < E; i += 4) put32(g1, i, rnd());
        put32(g1, 0x01D19BA4u, rnd() & 1); put32(g2, 0x01D19BA4u, get32(g1, 0x01D19BA4u));
        memcpy(g2 + W, g1 + W, WSZ); memcpy(g2 + E - 0x300, g1 + E - 0x300, 0x308);
        uint8_t s1[4096], s2[4096]; memset(s1, 0, sizeof s1);
        for (int i = 0; i < 7; i++) put32(s1, REGS[i], rnd());
        put32(s1, HOST_ESP, E); put32(s1, HOST_ECX, want);
        memcpy(s1 + HOST_FPU_CW, &cw, 2);
        const uint16_t sw = (uint16_t)((rnd() & 7) << 11); memcpy(s1 + HOST_FPU_SW, &sw, 2);
        memcpy(s2, s1, sizeof s1);
        cam_run = 0; cam_nlog = 0; memset(cam_log, 0, sizeof cam_log);
        sub_7c75d0(s1, 0x7c75d0, g1);
        const uint32_t n0 = cam_nlog; cam_run = 1; cam_nlog = 0;
        native_7c75d0(s2, 0x7c75d0, g2);
        int diff = n0 != cam_nlog || memcmp(cam_log[0], cam_log[1], sizeof cam_log[0]) != 0;
        diff |= memcmp(g1 + W, g2 + W, WSZ) != 0;
        for (int i = 0; i < 8; i++) if (memcmp(s1 + REGS[i], s2 + REGS[i], 4)) diff = 1;
        uint16_t w1, w2; memcpy(&w1, s1 + HOST_FPU_SW, 2); memcpy(&w2, s2 + HOST_FPU_SW, 2);
        if ((w1 ^ w2) & 0x3800u) diff = 1;
        for (uint32_t i = 0; i < 0x2000; i += 2) { int16_t v; memcpy(&v, g1 + OUT + i, 2); if (v == 32767 || v == -32768) { clamped++; break; } }
        samples += get32(g1, E - 0x2B8 + 0x20);
        if (diff && bad < 5) {
            fprintf(stderr, "DS mixer differs (case %u, nv %u nch %u want %u short %u fail %u, calls %u/%u):", c, get32(g1, M + 0x618),
                    get32(g1, M + 0x1C), want, ds_short, ds_fail, n0, cam_nlog);
            for (int i = 0; i < 8; i++) { uint32_t a = get32(s1, REGS[i]), b = get32(s2, REGS[i]); if (a != b) fprintf(stderr, " r%d %x/%x", i, a, b); }
            for (uint32_t i = 0; i < WSZ; i += 4) if (get32(g1, W + i) != get32(g2, W + i)) { fprintf(stderr, " mem +%x %08x/%08x", i, get32(g1, W + i), get32(g2, W + i)); break; }
            fprintf(stderr, "\n");
        }
        bad += diff;
    }
    printf("DS mixer 0x7C75D0: %u cases, %u differ (frames mixed: %u; cases with clamped samples: %u)\n", cases, bad, samples, clamped);
    if (bad) exit(1);
}
#else  /* MISC_MOTION */
/* Motion sampler 0x7816B0 with its channel calls 0x7827F0 / 0x782840 (all native vs all translated, incl. the
 * translated 0x42C240), and 0x7827F0 on its own. The interpolators the context points at are fakes (0x501100..):
 * they log what they are called with and write three floats to the output. */
static void *interp_fake(void *st, void *m, uint32_t pc) {
    uint8_t *s = st, *g = m;
    const uint32_t h = log_call(s, g, pc, 4), out = get32(g, get32(s, HOST_ESP) + 16);
    for (int k = 0; k < 3; k++) { float f = (float)((int32_t)(mix(h, (uint32_t)k) % 20001u) - 10000) * 0.01f; memcpy(g + out + 4 * k, &f, 4); }
    if ((pc == 0x501100 || pc == 0x501140) && (h & 3) == 0) {    /* sometimes moves the context (callers reload it) */
        const uint32_t ctx = get32(g, 0x025EFE54u), alt = ctx == 0x00101800u ? 0x00101880u : 0x00101800u;
        memmove(g + alt, g + ctx, 0x30); put32(g, 0x025EFE54u, alt);
    }
    put32(s, HOST_EAX, h); put32(s, HOST_ECX, h * 3); put32(s, HOST_EDX, h * 5);
    put32(s, HOST_ESP, get32(s, HOST_ESP) + 4);
    return m;
}
#define IFAKE(v) void *sub_##v(void *st, uint32_t pc, void *m) { (void)pc; return interp_fake(st, m, 0x##v); }
IFAKE(501100) IFAKE(501110) IFAKE(501120) IFAKE(501130) IFAKE(501140) IFAKE(501150) IFAKE(501160) IFAKE(501170) IFAKE(501180)
/* callees of the other natives in sa2v_native_misc.c, not used by this binary */
#define UNUSED(v) void *sub_##v(void *s, uint32_t pc, void *m) { (void)s; (void)m; fprintf(stderr, "unexpected call to %s (0x%x)\n", #v, pc); exit(3); }
UNUSED(42c2c0) UNUSED(6006c0) UNUSED(8287c0) UNUSED(8290a0) UNUSED(6b6e20) UNUSED(437960) UNUSED(799360) UNUSED(602ff0)
UNUSED(442cf0) UNUSED(442d90) UNUSED(443480) UNUSED(604670) UNUSED(603c60) UNUSED(602d40) UNUSED(604280) UNUSED(5fafb0)
UNUSED(5fadd0) UNUSED(423c10) UNUSED(602b80) UNUSED(42f640) UNUSED(42d340) UNUSED(42d500) UNUSED(42aab0) UNUSED(42ac30) UNUSED(843460) UNUSED(85210d) UNUSED(7acde0) UNUSED(832d40) UNUSED(831c20)

static void test_motion(uint8_t *g1, uint8_t *g2, unsigned cases) {
    const uint32_t W = 0x00100000u, WSZ = 0x2000u, E = 0x001F0000u, CTX = 0x025EFE40u;
    const uint32_t M = W + 0x100, BASE = W + 0x200, PT = W + 0x600, DEF = W + 0x800, OUT = W + 0xA00;
    unsigned bad[2] = {0, 0}, runs[2] = {0, 0}, calls = 0, sub = 0, solo_bad = 0;
    for (unsigned c = 0; c < cases; c++) {
        const uint16_t cw = c & 1 ? 0x027F : 0x007F;
        for (uint32_t i = 0; i < WSZ; i += 4) put32(g1, W + i, rnd() ^ (rnd() << 12));
        for (uint32_t i = 0; i < 0x80; i += 4) put32(g1, CTX + i, rnd());
        for (uint32_t i = E - 0x100; i < E + 0x40; i += 4) put32(g1, i, rnd() ^ (rnd() << 12));
        for (int k = 0; k < 4; k++) { put32(g1, 0x0174B294u + 4 * k, 0x501100u + 0x10 * k); put32(g1, 0x0174B2F8u + 4 * k, 0x501140u + 0x10 * k); }
        put32(g1, 0x0174B304u, 0x501180u);
        const uint32_t nch = 4 + rnd() % 6, k = rnd() & 3;
        put32(g1, M, BASE); put32(g1, M + 4, rnd());
        const uint32_t flags = rnd() & 0x1FF;
        g1[M + 8] = (uint8_t)flags; g1[M + 9] = (uint8_t)(flags >> 8);
        const uint32_t w = nch | (k << 6) | (rnd() & 0x100 ? 0x0 : 0);
        g1[M + 10] = (uint8_t)w; g1[M + 11] = (uint8_t)(w >> 8);
        for (uint32_t i = 0; i < nch; i++) { put32(g1, BASE + 4 * i, rnd() % 4 ? W + 0x1000 + 0x40 * i : 0); put32(g1, BASE + 4 * nch + 4 * i, rnd() % 10); }
        for (int i = 0; i < 8; i++) { float f = fr(-500.0f, 500.0f); memcpy(g1 + DEF + 4 * i, &f, 4); }
        for (int i = 0; i < 4; i++) put32(g1, PT + 4 * i, OUT + 0x20 * (uint32_t)i);
        const float frame = fr(0.0f, 300.0f);
        put32(g1, E, 0x5F9077u); put32(g1, E + 4, rnd() % 16 == 0 ? 0 : M); memcpy(g1 + E + 8, &frame, 4);
        memcpy(g2 + W, g1 + W, WSZ); memcpy(g2 + CTX, g1 + CTX, 0x80); memcpy(g2 + E - 0x100, g1 + E - 0x100, 0x140);
        memcpy(g2 + 0x0174B294u, g1 + 0x0174B294u, 0x80);
        uint8_t s1[4096], s2[4096]; memset(s1, 0, sizeof s1);
        for (int i = 0; i < 7; i++) put32(s1, REGS[i], rnd());
        put32(s1, HOST_EAX, PT); put32(s1, HOST_EDI, DEF); put32(s1, HOST_ESP, E);
        memcpy(s1 + HOST_FPU_CW, &cw, 2);
        const uint16_t sw = (uint16_t)((rnd() & 7) << 11);
        memcpy(s1 + HOST_FPU_SW, &sw, 2);
        memcpy(s2, s1, sizeof s1);
        const int solo = (c / 2) % 4 == 3;         /* 0x7827F0 on its own, with the context left by a 0x42C240 setup */
        if (solo) {
            const uint32_t X = 0x025EFE60u;    /* the context 0x42C240 uses ([0x25EFE54] itself is X - 0Ch) */
            put32(g1, 0x025EFE54u, X); put32(g1, X + 0x0C, BASE); put32(g1, X + 0x10, BASE + 4 * nch);
            put32(g1, X + 0x1C, rnd() % (nch + 1)); put32(g1, X + 0x24, 0x501100u + 0x10 * k); memcpy(g1 + X + 0x14, &frame, 4);
            memcpy(g2 + CTX, g1 + CTX, 0x80);
            put32(g1, E + 4, OUT); put32(g2, E + 4, OUT);
        }
        cam_run = 0; cam_nlog = 0; memset(cam_log, 0, sizeof cam_log);
        if (solo) sub_7827f0(s1, 0x7827f0, g1); else sub_7816b0(s1, 0x7816b0, g1);
        const uint32_t n0 = cam_nlog;
        cam_run = 1; cam_nlog = 0;
        if (solo) native_7827f0(s2, 0x7827f0, g2); else native_7816b0(s2, 0x7816b0, g2);
        calls += n0;
        int diff = n0 != cam_nlog || memcmp(cam_log[0], cam_log[1], sizeof cam_log[0]) != 0;
        diff |= memcmp(g1 + W, g2 + W, WSZ) != 0 || memcmp(g1 + CTX, g2 + CTX, 0x80) != 0 || get32(g1, 0x025EFE54u) != get32(g2, 0x025EFE54u);
        diff |= memcmp(g1 + E - 0x40, g2 + E - 0x40, 0x80) != 0;      /* the guest frame too */
        for (int i = 0; i < 8; i++) if (memcmp(s1 + REGS[i], s2 + REGS[i], 4)) diff = 1;
        if (memcmp(s1 + HOST_FPU_SW, s2 + HOST_FPU_SW, 2)) diff = 1;
        if (!solo && (flags & 0x40)) sub++;
        if (diff && bad[0] + bad[1] + solo_bad < 5) {
            fprintf(stderr, "motion differs (case %u, cw %x, solo %d, flags %x, calls %u/%u):", c, cw, solo, flags, n0, cam_nlog);
            for (int i = 0; i < 8; i++) { uint32_t x = get32(s1, REGS[i]), y = get32(s2, REGS[i]); if (x != y) fprintf(stderr, " r%d %x/%x", i, x, y); }
            for (uint32_t i = 0; i < 0x80; i += 4) if (get32(g1, E - 0x40 + i) != get32(g2, E - 0x40 + i)) { fprintf(stderr, " frame E-%x", 0x40 - i); break; }
            for (uint32_t i = 0; i < WSZ; i += 4) if (get32(g1, W + i) != get32(g2, W + i)) { fprintf(stderr, " mem %x %08x/%08x", W + i, get32(g1, W + i), get32(g2, W + i)); break; }
            fprintf(stderr, "\n");
        }
        if (solo) solo_bad += diff; else { runs[c & 1]++; bad[c & 1] += diff; }
    }
    printf("motion sampler 0x7816B0 (+ native 0x7827F0/0x782840): PC24 %u cases, %u differ; PC53 %u cases, %u differ; "
           "cases with the vector -= pos subtraction: %u; interpolator calls compared: %u; 0x7827F0 alone: %u cases, %u differ\n",
           runs[0], bad[0], runs[1], bad[1], sub, calls, cases - runs[0] - runs[1], solo_bad);
    if (bad[0] || bad[1] || solo_bad) exit(1);
}
#endif

int main(int argc, char **argv) {
    const unsigned cases = argc > 1 ? (unsigned)atoi(argv[1]) : 3000;
    const char *img = argc > 2 ? argv[2] : "game-files/steam/sonic2app.exe.unpacked.exe";
    uint8_t *g1 = calloc(1, MEM), *g2 = calloc(1, MEM);
    load_image(g1, img); memcpy(g2, g1, MEM);
#ifndef MISC_MOTION
    if (argc > 3) {                                    /* NEON-emulation / CRI float build */
        test_color(g1, g2, cases); test_mixadd(g1, g2, cases, 1); test_units(g1, g2, cases);
        test_gainstage(g1, g2, cases);     /* float products: the same as the x87's at these values */
        return 0;
    }
    test_dsmix(g1, g2, cases);
    test_gainstage(g1, g2, cases);
    test_resampler(g1, g2, cases);
    test_adx(g1, g2, cases);
    test_mixadd(g1, g2, cases, 0);
    test_units(g1, g2, cases);
    test_wave(g1, g2, cases);
    test_color(g1, g2, cases);
    test_idct(g1, g2, cases);
    test_ftol(g1, g2, cases);
    test_memcpy(g1, g2, cases);
    test_morph(g1, g2, cases);
    test_cam(g1, g2, cases);
    test_events(g1, g2, cases);
    test_drawcb(g1, g2, cases);
#else
    test_motion(g1, g2, cases);
#endif
    return 0;
}
