/* quad_diff.c: host difftest of quad_fast (runtime/native/sa2v_quadfast.inc), the sprite-particle quad builder 0x4911E0.
 * Links the WHOLE runtime/native/sa2v_partnat.c (as the shipping build compiles it) with the lifted 0x4911E0 (renamed tsx_4911e0
 * by tools/partnat/quad_diff.sh), the lifted leaves 0x427470 / 0x427680 (+ njSin / njCos) and 0x7ACDE0, and the hand native
 * 0x426CC0, and runs the same random guest state through
 *   R   particle_nat=0: the translated (lifted) 0x4911E0, its tail jump 0x41C070 caught by the sa2v_dw_41c070 stub below
 *   N0  particle_nat=1, quad_fast=0: the generated x86c body
 *   N1  particle_nat=1, quad_fast=1: sa2v_quadfast.inc where it applies, the generated body elsewhere
 *   V   particle_nat=2, quad_fast=1: the shipping verify mode (native with the tail captured vs the translated builder, compared)
 * At the tail (or at the return of the early-out) the registers, the status / control word, and every byte of the stack window, the
 * matrix arena, the vertex buffer, the write-pointer words and the matrix-stack cells are compared: N1 vs R (the claim), N0 vs R
 * (the baseline), N1 vs N0 (the whole 4 KB state block too). Mutants: SA2V_PART_MUT=30..38 (quad_fast) must make N1 differ.
 * Usage: quad_diff CASES [IMAGE]   (BENCH=N: host time per call, N0 vs N1, on game-like inputs). */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <fenv.h>
#include <time.h>
#include "offsets_host.h"

volatile uint8_t sa2v_preempt_flag;
volatile uint32_t sa2v_cur_fn;
int sa2v_perdraw;
int sa2v_com_unlocked_off;
void *g_rtp;
uint64_t (*sa2v_glue_clock)(void);
void *sa2v_pd_call(void *s, uint32_t pc, void *m);
uint64_t __remill_undefined_64(void) { return 0; }
struct f80_undef { uint64_t m; uint16_t e; };
struct f80_undef __remill_undefined_f80(void) { struct f80_undef r = {0, 0}; return r; }
void sa2v_preempt(void *s) { (void)s; }
void *__remill_function_return(void *s, uint32_t pc, void *m) { (void)s; (void)pc; return m; }
void *sub_41c070(void *, uint32_t, void *);   /* partnat's wrapper */
void *sub_4911e0(void *, uint32_t, void *);   /* partnat's wrapper */
void sa2v_partnat_dump(void (*out)(const char *));
extern int sa2v_particle_nat, sa2v_quad_fast;

/* the capture stub behind 0x41C070: the state at the tail jump, then `ret` to the builder's caller (ESP + 4, as the verify mode's capture does) */
static uint8_t cap_state[4096]; static int cap_hit;
static int bench_mode;
void *sa2v_dw_41c070(void *s, uint32_t pc, void *m) { (void)pc; if (!bench_mode) memcpy(cap_state, s, 4096); cap_hit++; uint32_t e; memcpy(&e, (uint8_t *)s + HOST_ESP, 4); e += 4; memcpy((uint8_t *)s + HOST_ESP, &e, 4); return m; }
void *sa2v_od_41b1f0(void *s, uint32_t pc, void *m) { (void)s; (void)pc; fprintf(stderr, "unexpected 41b1f0\n"); exit(3); return m; }
void *sa2v_rt_current(void) { return NULL; }
void *sa2v_d3d9_of(void *rt) { (void)rt; return NULL; }
unsigned sa2v_dlo_pend; void *sa2v_dlo_flush_fn;
/* sa2v_native_logic.c's references to the land passes (never reached here) */
int sa2v_land_fold, sa2v_land_mgr; void (*sa2v_lm_probe)(const uint8_t *);
int sa2v_lm_skip(uint8_t *s, uint8_t *g, uint32_t a, uint32_t b, uint32_t c, int d) { (void)s; (void)g; (void)a; (void)b; (void)c; (void)d; return 0; }
void sa2v_lm_culled(uint8_t *s, uint8_t *g, uint32_t a) { (void)s; (void)g; (void)a; }
void sa2v_lm_probe_at(const uint8_t *g, uint32_t a) { (void)g; (void)a; }
int sa2v_lf_42b5a0(uint8_t *s, uint8_t *g, uint32_t a, int b) { (void)s; (void)g; (void)a; (void)b; return 0; }
void sa2v_lf_42b5a0_check(const uint8_t *g, uint32_t a) { (void)g; (void)a; }
int sa2v_lf_42bff0(uint8_t *g) { (void)g; return 0; }
static void *dispatch(void *s, uint32_t pc, void *m, const char *what) {
    if (pc == 0x41c070) return sub_41c070(s, pc, m);
    fprintf(stderr, "unexpected %s to 0x%08x\n", what, pc);
    exit(3);
}
void *__remill_jump(void *s, uint32_t pc, void *m) { return dispatch(s, pc, m, "jump"); }
void *__remill_function_call(void *s, uint32_t pc, void *m) { return dispatch(s, pc, m, "call"); }
void *__remill_missing_block(void *s, uint32_t pc, void *m) { return dispatch(s, pc, m, "missing block"); }
void *__remill_error(void *s, uint32_t pc, void *m) { (void)s; (void)m; fprintf(stderr, "remill error at 0x%08x\n", pc); exit(3); }
void *sa2v_pd_call(void *s, uint32_t pc, void *m) { return __remill_function_call(s, pc, m); }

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
void *__remill_read_memory_f80_dbl(void *m, uint32_t a, uint8_t *out) {
    long double ld = 0; memcpy(&ld, (uint8_t *)m + a, 10);
    double d = (double)ld; memset(out, 0, 16); memcpy(out, &d, 8); return m;
}
void *tsx_4911e0(void *, uint32_t, void *);

#define MEM 0x02800000u
static uint32_t rng = 4242;
static uint32_t rnd(void) { rng = rng * 1664525u + 1013904223u; return rng >> 8; }
static uint32_t rnd32(void) { return (rnd() << 16) ^ rnd(); }
static void put32(uint8_t *g, uint32_t a, uint32_t v) { memcpy(g + a, &v, 4); }
static uint32_t get32(const uint8_t *g, uint32_t a) { uint32_t v; memcpy(&v, g + a, 4); return v; }
static uint32_t F(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }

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

/* float inputs: ordinary, small integers / halves, zeros, and now and then the specials the fast path must refuse */
static float frange(float lo, float hi) { return lo + (hi - lo) * (float)((double)(rnd() & 0xFFFFF) / 1048575.0); }
static float special(void) {
    static const uint32_t sp[] = {0x7F800000u, 0xFF800000u, 0x7FC00000u, 0xFFC00000u, 0x7F800001u, 0x00000001u, 0x007FFFFFu, 0x80000001u, 0x7F7FFFFFu, 0xFF7FFFFFu,
                                  0x00800000u, 0x80800000u, 0x01000000u, 0x00000000u, 0x80000000u, 0x7E800000u, 0x3F800000u};
    float f; const uint32_t u = sp[rnd() % (sizeof sp / sizeof sp[0])]; memcpy(&f, &u, 4); return f;
}
static float fin(float lo, float hi, int sp) {
    if (sp && rnd() % 100 < (unsigned)sp) return special();
    switch (rnd() % 8) {
    case 0: return (float)((int)(rnd() % 41) - 20);
    case 1: return ((float)((int)(rnd() % 81) - 40)) * 0.5f;
    case 2: return 0.0f;
    default: return frange(lo, hi);
    }
}

typedef struct { uint8_t s[4096]; } St;
static const unsigned REGS[8] = {HOST_EAX, HOST_ECX, HOST_EDX, HOST_EBX, HOST_ESI, HOST_EDI, HOST_EBP, HOST_ESP};
static const char *RN[8] = {"eax", "ecx", "edx", "ebx", "esi", "edi", "ebp", "esp"};

/* the guest windows synchronised and compared */
#define NWIN 8
static struct { uint32_t a, n; } win[NWIN];
static unsigned nwin;
static void winset(uint32_t E, uint32_t vp, uint32_t vb) {
    nwin = 0;
    win[nwin].a = E - 0x400; win[nwin++].n = 0x440;
    win[nwin].a = vp - 0x10; win[nwin++].n = 0x40;
    win[nwin].a = 0x00400000; win[nwin++].n = 0x1000;
    win[nwin].a = vb - 0x100; win[nwin++].n = 0x2100;
    win[nwin].a = 0x01933EE8; win[nwin++].n = 0x100;
    win[nwin].a = 0x01A557E0; win[nwin++].n = 0x100;
    win[nwin].a = 0x02670520; win[nwin++].n = 0xC0;
    win[nwin].a = 0x008AF000; win[nwin++].n = 0x10;
}
static char qf_line[1024];
static void qf_cb(const char *t) { if (strstr(t, "PARTNAT")) strncpy(qf_line, t, sizeof qf_line - 1); }
static unsigned qfstat(unsigned *hit, unsigned *rot, unsigned *early, unsigned *miss, unsigned *vq, unsigned *vbad) {
    char *line = qf_line; line[0] = 0;
    sa2v_partnat_dump(qf_cb);
    unsigned a = 0, b = 0, c = 0, d = 0, e = 0, f = 0;
    const char *p = strstr(line, "quad_fast");
    if (p) { int m; sscanf(p, "quad_fast %d (fast %u of which early-out %u, generated body %u of which rotated %u)", &m, &a, &c, &d, &b); }
    p = strstr(line, ", quad ");
    if (p) sscanf(p, ", quad %u mism %u", &e, &f);
    *hit = a; *rot = b; *early = c; *miss = d; *vq = e; *vbad = f;
    return 1;
}

int main(int argc, char **argv) {
    const unsigned cases = argc > 1 ? (unsigned)atoi(argv[1]) : 100000;
    const char *img = argc > 2 ? argv[2] : "game-files/steam/sonic2app.exe.unpacked.exe";
    const int gonly = getenv("GAMEONLY") != NULL;   /* in-range values, no overlaps, no specials, PC24 only: the shape of the game's calls */
    const int mutenv = getenv("SA2V_PART_MUT") ? atoi(getenv("SA2V_PART_MUT")) : 0;
    uint8_t *gr = calloc(MEM, 1), *g0 = calloc(MEM, 1), *g1 = calloc(MEM, 1), *gv = calloc(MEM, 1), *gt = calloc(MEM, 1), *gw = calloc(MEM, 1);
    if (!gr || !g0 || !g1 || !gv || !gt || !gw) { fprintf(stderr, "alloc\n"); return 2; }
    load_image(gr, img);
    memcpy(g0, gr, MEM); memcpy(g1, gr, MEM); memcpy(gv, gr, MEM); memcpy(gt, gr, MEM); memcpy(gw, gr, MEM);
    static const uint16_t cws[] = {0x007F, 0x007F, 0x007F, 0x007F, 0x007F, 0x007F, 0x007F, 0x007F, 0x027F, 0x047F, 0x087F, 0x0C7F, 0x007F, 0x027F};
    static const int modes[] = {FE_TONEAREST, FE_DOWNWARD, FE_UPWARD, FE_TOWARDZERO};
    if (getenv("BENCH")) {   /* host time per call: a game-like unrotated and a rotated quad, N0 vs N1 */
        const unsigned it = (unsigned)atoi(getenv("BENCH")); bench_mode = 1;
        const uint32_t E = 0x001F0000u, VP = 0x00500000u, M = 0x00400000u, VB = 0x00600000u;
        for (int rot = 0; rot < 2; rot++) for (int qf = 0; qf < 2; qf++) for (int rep = 0; rep < 2; rep++) {
            uint8_t *g = gt; sa2v_particle_nat = 1; sa2v_quad_fast = qf;
            uint8_t st[4096]; memset(st, 0, sizeof st); { const uint16_t cw = 0x007F; memcpy(st + HOST_FPU_CW, &cw, 2); }
            for (unsigned i = 0; i < 12; i++) put32(g, M + 4 * i, F(i == 0 || i == 5 || i == 10 ? 0.9f : (i == 3 ? 1.5f : (i == 7 ? -4.0f : (i == 11 ? -30.0f : 0.1f * (float)i)))));
            put32(g, 0x01A557FC, M); put32(g, 0x0267053C, M); put32(g, 0x02670588, M + 0x30 * 16);
            put32(g, VP, F(1.0f)); put32(g, VP + 4, F(2.0f)); put32(g, VP + 8, F(3.0f));
            put32(g, 0x01933EF8, VB); put32(g, 0x01933F0C, 0);
            put32(g, E + 4, F(0.5f)); put32(g, E + 8, F(2.0f)); put32(g, E + 12, F(3.0f)); put32(g, E + 0x10, rot ? 0x1234u : 0u); put32(g, E + 0x14, 0xFF808080u); put32(g, E + 0x18, 0x10u);
            struct timespec a, b; clock_gettime(CLOCK_MONOTONIC, &a);
            for (unsigned i = 0; i < it; i++) {
                put32(g, 0x01A557FC, M); put32(g, 0x01933F0C, 0x60 * (i & 15)); put32(g, E, 0x492531u);
                put32(st, HOST_ESP, E); put32(st, HOST_ECX, VP);
                sub_4911e0(st, 0x4911e0, g);
            }
            clock_gettime(CLOCK_MONOTONIC, &b);
            if (rep) printf("BENCH %s quad_fast %d: %.1f ns per call (%u calls)\n", rot ? "rotated  " : "unrotated", qf, ((b.tv_sec - a.tv_sec) * 1e9 + (b.tv_nsec - a.tv_nsec)) / it, it);
        }
        return 0;
    }
    unsigned bad[3] = {0, 0, 0};   /* N1 vs R, N0 vs R, N1 vs N0 */
    unsigned fields[3][24]; memset(fields, 0, sizeof fields);
    unsigned shown = 0, vbad_tot = 0, vq_tot = 0, early_c = 0, cap_c = 0, alias_c = 0, sp_c = 0, rot_c = 0, p24_c = 0;
    unsigned v1_bad = 0, v0_bad = 0, v1_only = 0, vb_prev = 0, extra = 0;
    unsigned catn[4] = {0, 0, 0, 0};   /* N1 per case: fast unrotated, fast rotated, fast early, generated body */
    for (unsigned c = 0; c < cases; c++) {
        const uint16_t cw = gonly ? 0x007F : cws[rnd() % (sizeof cws / sizeof cws[0])];
        const int rc = (cw >> 10) & 3;
        const int gamelike = gonly || rnd() % 10 < 7;                    /* mostly in-range values and mostly drawn quads */
        const int spf = gamelike ? 0 : (rnd() % 3 == 0 ? 4 : 0);
        const uint32_t E = 0x001F0000u - 4u * (rnd() & 15);
        const uint32_t VP = 0x00500000u + 4u * (rnd() & 63);
        const uint32_t BASE = 0x00400000u, LIMk = 4u + rnd() % 20u;
        uint32_t M = BASE + 0x30u * (rnd() % (LIMk + 3u));
        if (rnd() % 12 == 0) M += 4u * (rnd() & 3);
        const uint32_t VB = 0x00600000u + 0x1000u * (rnd() & 7);
        uint32_t W0 = 0x60u * (rnd() % 32u); if (rnd() % 16 == 0) W0 += 4u * (rnd() & 7);
        int alias = 0;
        uint32_t vb = VB, ecxv = VP;
        if (!gonly && !getenv("NOALIAS") && rnd() % 14 == 0) {   /* overlap cases: the fast path must refuse, the generated body must produce the reference state */
            alias = 1 + (int)(rnd() % 8);
            switch (alias) {
            case 1: vb = (E - 0x60u - 4u * (rnd() & 7)) - W0; break;
            case 2: M = E - 0x30u - 4u * (rnd() & 15); break;
            case 3: ecxv = E - 0x70u + 4u * (rnd() & 15); break;
            case 4: vb = 0x01933F10u - W0 + 4u * (rnd() & 1); break;   /* the quad over the write-pointer words that are only written (F10h, F14h) */
            case 5: M = 0x01933F10u + 4u * (rnd() & 3); break;
            case 6: M = VB + W0 + 4u * (rnd() & 7); break;
            case 7: M = 0x01A557F0u + 4u * (rnd() & 3); break;
            default: M = 0x02670570u + 4u * (rnd() & 3); break;
            }
        }
        winset(E, VP, VB);
        const uint32_t O = vb + W0;
        /* window membership of the regions the aliases move around: make sure they are synchronised */
        if (alias == 3) { win[1].a = ecxv - 0x10; }
        alias_c += alias != 0;
        /* shared state, built in gr's windows then copied */
        for (unsigned w = 0; w < nwin; w++) for (uint32_t i = 0; i < win[w].n; i += 4) put32(gr, win[w].a + i, rnd32());
        const int ident = rnd() % 3 == 0;
        for (unsigned i = 0; i < 12; i++) {
            float v;
            if (ident) v = (i == 0 || i == 5 || i == 10) ? 1.0f : 0.0f;
            else if (!gamelike && rnd() % 50 == 0) v = special();
            else if (i == 3 || i == 7 || i == 11) v = fin(-40.0f, 40.0f, 0);
            else v = frange(-1.2f, 1.2f);
            if (!ident && gamelike && i == 11) v = frange(-60.0f, 4.0f);      /* mostly in front of the near plane */
            put32(gr, M + 4 * i, F(v));
        }
        float vec[3]; for (int i = 0; i < 3; i++) vec[i] = fin(-30.0f, 30.0f, spf);
        if (ident) vec[2] = -fabsf(vec[2]) - (rnd() % 8 ? 0.0f : 0.0f);
        for (int i = 0; i < 3; i++) put32(gr, ecxv + 4 * i, F(vec[i]));
        float zo = fin(-4.0f, 4.0f, spf), w = gamelike ? frange(0.01f, 12.0f) : fin(-5.0f, 20.0f, spf), h = gamelike ? frange(0.01f, 12.0f) : fin(-5.0f, 20.0f, spf);
        if (ident && rnd() % 3 == 0) { switch (rnd() % 4) { case 0: w = vec[0]; break; case 1: w = -vec[0]; break; case 2: h = vec[1]; break; default: zo = -vec[2]; break; } }
        if (ident && rnd() % 6 == 0) { zo = 0.0f; w = 0.0f; h = 0.0f; }
        uint32_t ang;
        switch (rnd() % 10) { case 0: case 1: case 2: case 3: case 4: ang = 0; break; case 5: ang = 0x10000u * (rnd() & 0xFF); break; case 6: ang = rnd32(); break; default: ang = 1u + (rnd() & 0xFFFFu); if (rnd() & 1) ang |= rnd() << 16; break; }
        const uint32_t flags = (rnd() % 4 == 0) ? (rnd32()) : ((rnd() & 0x70u) | ((rnd() % 8 == 0) ? (rnd() & 0xFFFFFF8Fu) : 0u));
        put32(gr, E, 0x492531u); put32(gr, E + 4, F(zo)); put32(gr, E + 8, F(w)); put32(gr, E + 12, F(h)); put32(gr, E + 0x10, ang); put32(gr, E + 0x14, rnd32() | 0xFF000000u * (rnd() & 1)); put32(gr, E + 0x18, flags);
        put32(gr, 0x01A557FC, M); put32(gr, 0x0267053C, BASE + (rnd() % 8 == 0 ? 0x30u * (rnd() % 24) : 0u)); put32(gr, 0x02670588, BASE + 0x30u * LIMk);
        put32(gr, 0x01933EF8, vb); put32(gr, 0x01933F0C, W0);
        if (!gonly && rnd() % 6 == 0) put32(gr, 0x008AF004, F(rnd() % 2 ? -1.0f : (rnd() % 3 ? 0.5f : special()))); else put32(gr, 0x008AF004, 0);
        for (unsigned w2 = 0; w2 < nwin; w2++) {   /* the same windows into the other memories */
            memcpy(g0 + win[w2].a, gr + win[w2].a, win[w2].n); memcpy(g1 + win[w2].a, gr + win[w2].a, win[w2].n); memcpy(gv + win[w2].a, gr + win[w2].a, win[w2].n); memcpy(gw + win[w2].a, gr + win[w2].a, win[w2].n);
        }
        (void)O;
        if (getenv("TRACE")) { fprintf(stderr, "case %u cw %04x E %08x M %08x vb %08x W0 %x ecx %08x ang %08x flags %08x alias %d\n", c, cw, E, M, vb, W0, ecxv, ang, flags, alias); fflush(stderr); }
        uint8_t sr[4096], s0[4096], s1[4096], sv[4096], sw0[4096]; memset(sr, 0, sizeof sr);
        for (int i = 0; i < 7; i++) put32(sr, REGS[i], rnd32());
        put32(sr, HOST_ECX, ecxv); put32(sr, HOST_ESP, E);
        memcpy(sr + HOST_FPU_CW, &cw, 2);
        const unsigned top = rnd() & 7;
        const uint16_t sw = (uint16_t)((top << 11) | (rnd() & 0x47FFu & ~0x3800u));
        memcpy(sr + HOST_FPU_SW, &sw, 2);
        for (unsigned k = 0; k < 32; k++) sr[HOST_FPU_CW - 32 + k] = (uint8_t)(rnd() & 1);   /* the x87 status-flag bytes the FNSTSW macro reads (the state block holds them as 0 / 1) */
        memcpy(s0, sr, sizeof sr); memcpy(s1, sr, sizeof sr); memcpy(sv, sr, sizeof sr); memcpy(sw0, sr, sizeof sr);
        uint8_t sR[4096]; memcpy(sR, sr, sizeof sr);
        uint8_t cR[4096], c0[4096], c1[4096]; int hR, h0, h1;
        fesetround(modes[rc]);
        if (getenv("TRACE")) fprintf(stderr, " R"); cap_hit = 0; sa2v_particle_nat = 0; sa2v_quad_fast = 0; sub_4911e0(sR, 0x4911e0, gr);          hR = cap_hit; memcpy(cR, hR ? cap_state : sR, 4096);
        fesetround(modes[rc]);
        if (getenv("TRACE")) fprintf(stderr, " N0"); cap_hit = 0; sa2v_particle_nat = 1; sa2v_quad_fast = 0; sub_4911e0(s0, 0x4911e0, g0);          h0 = cap_hit; memcpy(c0, h0 ? cap_state : s0, 4096);
        unsigned h_a, r_a, e_a, m_a, v_a, vb_a, h_b, r_b, e_b, m_b, v_b, vb_b;
        qfstat(&h_a, &r_a, &e_a, &m_a, &v_a, &vb_a);
        fesetround(modes[rc]);
        if (getenv("TRACE")) fprintf(stderr, " N1"); cap_hit = 0; sa2v_particle_nat = 1; sa2v_quad_fast = 1; sub_4911e0(s1, 0x4911e0, g1);          h1 = cap_hit; memcpy(c1, h1 ? cap_state : s1, 4096);
        qfstat(&h_b, &r_b, &e_b, &m_b, &v_b, &vb_b);
        fesetround(modes[rc]);
        if (getenv("TRACE")) fprintf(stderr, " V"); cap_hit = 0; sa2v_particle_nat = 2; sa2v_quad_fast = 1; sub_4911e0(sv, 0x4911e0, gv);
        fesetround(FE_TONEAREST);
        {   /* the verify mode's own mismatch count for this case with quad_fast=1, then with quad_fast=0 (the baseline's) */
            unsigned x1, x2, x3, x4, vqa, vba, vbb;
            qfstat(&x1, &x2, &x3, &x4, &vqa, &vba);
            fesetround(modes[rc]);
            sa2v_particle_nat = 2; sa2v_quad_fast = 0; cap_hit = 0; sub_4911e0(sw0, 0x4911e0, gw);
            fesetround(FE_TONEAREST);
            qfstat(&x1, &x2, &x3, &x4, &vqa, &vbb);
            vq_tot = vqa; vbad_tot = vba;
            const unsigned d1 = vba - vb_prev, d0 = vbb - vba;
            v1_bad += d1 != 0; v0_bad += d0 != 0; v1_only += (d1 != 0 && d0 == 0);
            vb_prev = vbb;
        }
        sa2v_particle_nat = 1;
        {   /* what N1 did this case */
            const unsigned dh = h_b - h_a, dr = r_b - r_a, de = e_b - e_a;
            if (dh == 0) { catn[3]++; catn[1] += dr != 0; } else if (de) catn[2]++; else catn[0]++;
        }
        /* compare */
        const uint8_t *ss[3] = {c1, c0, c1}, *sx[3] = {cR, cR, c0};
        const uint8_t *gg[3] = {g1, g0, g1}, *gx[3] = {gr, gr, g0};
        const int hh1[3] = {h1, h0, h1}, hh2[3] = {hR, hR, h0};
        for (int k = 0; k < 3; k++) {
            int d = 0;
            for (int i = 0; i < 8; i++) if (memcmp(ss[k] + REGS[i], sx[k] + REGS[i], 4)) { d = 1; fields[k][i]++; }
            if (memcmp(ss[k] + HOST_FPU_SW, sx[k] + HOST_FPU_SW, 2)) { d = 1; fields[k][8]++; }
            if (memcmp(ss[k] + HOST_FPU_CW, sx[k] + HOST_FPU_CW, 2)) { d = 1; fields[k][9]++; }
            if (hh1[k] != hh2[k]) { d = 1; fields[k][10]++; }
            for (unsigned w2 = 0; w2 < nwin; w2++) if (memcmp(gg[k] + win[w2].a, gx[k] + win[w2].a, win[w2].n)) { d = 1; fields[k][11 + w2]++; }
            if (k == 2 && memcmp(ss[k], sx[k], 4096)) { d = 1; fields[k][19]++; }   /* the whole state block, N1 vs N0 */
            if (d && k == (getenv("DBGK") ? atoi(getenv("DBGK")) : 0) && shown < (getenv("SHOWN") ? (unsigned)atoi(getenv("SHOWN")) : 8)) {
                shown++;
                printf("  diff case %u k %d cw %04x rot %d ang %08x flags %02x alias %d gamelike %d spf %d ident %d: ", c, k, cw, (ang & 0xFFFF) != 0, ang, flags & 0xFF, alias, gamelike, spf, ident);
                for (int i = 0; i < 8; i++) if (memcmp(ss[k] + REGS[i], sx[k] + REGS[i], 4)) printf("%s %08x/%08x ", RN[i], get32(ss[k], REGS[i]), get32(sx[k], REGS[i]));
                { uint16_t a, b2; memcpy(&a, ss[k] + HOST_FPU_SW, 2); memcpy(&b2, sx[k] + HOST_FPU_SW, 2); if (a != b2) printf("sw %04x/%04x ", a, b2); }
                for (unsigned w2 = 0; w2 < nwin; w2++) for (uint32_t i = 0; i < win[w2].n; i++) if (gg[k][win[w2].a + i] != gx[k][win[w2].a + i]) { printf("win%u+%x@%08x (%02x/%02x) ", w2, i, win[w2].a + i, gg[k][win[w2].a + i], gx[k][win[w2].a + i]); w2 = nwin; break; }
                printf("\n");
            }
            bad[k] += (unsigned)d;
        }
        if (h1 == 0) early_c++; else cap_c++;
        sp_c += spf != 0; rot_c += (ang & 0xFFFF) != 0; p24_c += (cw & 0x300) == 0;
    }
    (void)p24_c;
    printf("cases %u (rotated %u, specials %u, overlap cases %u; early-out %u, drawn %u)\n", cases, rot_c, sp_c, alias_c, early_c, cap_c);
    printf("  N1 (quad_fast 1) vs translated: %u differ; N0 (generated body) vs translated: %u differ; N1 vs N0 (incl. the whole state block): %u differ\n", bad[0], bad[1], bad[2]);
    printf("  N1 path: fast unrotated %u, fast early-out %u, generated body %u (of which rotated quads %u) (%.1f %% on the fast path)\n", catn[0], catn[2], catn[3], catn[1], 100.0 * (catn[0] + catn[2]) / cases);
    printf("  verify mode (particle_nat=2): quad_fast=1 mismatching cases %u of %u; the same with quad_fast=0 (baseline) %u; mismatching only with quad_fast=1: %u\n", v1_bad, cases, v0_bad, v1_only);
    static const char *fn[24] = {"eax", "ecx", "edx", "ebx", "esi", "edi", "ebp", "esp", "SW", "CW", "tailhit", "stack", "vec", "arena", "vbuf", "globals", "mptr", "cells", "n/a", "state"};
    for (int k = 0; k < 3; k++) {
        if (!bad[k]) continue;
        printf("  %s differing fields:", k == 0 ? "N1 vs R" : k == 1 ? "N0 vs R" : "N1 vs N0");
        for (int i = 0; i < 20; i++) if (fields[k][i]) printf(" %s=%u", fn[i], fields[k][i]);
        printf("\n");
    }
    extra = fields[0][19]; (void)extra;
    if (mutenv) { const int caught = bad[0] || bad[2] || v1_bad; printf("MUTANT %d: %s\n", mutenv, caught ? "CAUGHT" : "NOT CAUGHT"); return caught ? 0 : 1; }
    /* pass: N1 identical to N0 on every case (the fast path changes nothing), the verify mode never worse than the baseline, and, on the game-shaped set, no difference from the translated code at all */
    return (bad[2] || v1_only || (gonly && (bad[0] || bad[1] || v1_bad))) ? 1 : 0;
}
