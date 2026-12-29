/* sa2v_r24x_diag.c: the r24x self-test, boot diagnostic (R24X diag / R24X selftest lines) and status line (R24X mode line),
 * moved out of sa2v_r24x.h (helper r24x2, 2026-10-31) so that a diagnostic change no longer recompiles the 13 transformed native
 * files (sa2v_native_logic.c alone takes 156 s on the Vita toolchain).
 *
 * Why (job 210653, Vita 1): the R24X line is printed by finish() in main.c, which the WATCHDOG thread calls (freeze_exit /
 * seconds), and that thread never ran sa2v_plat_fp_init(): its FPSCR keeps the Vita's default FZ=1 DN=1 (RunFast), while the
 * guest threads run with FZ=0 DN=0 (log: "guest main thread up; FPSCR=0"). Under DN the conversion of the negative quiet NaN
 * (table index 45 = "case 46") returns the default NaN 7FF8000000000000 (sign and payload lost) with no flag, so the self-test
 * failed there, although the machinery itself was clean on the guest thread (64 M ops mism 0, 2 M resume compares mism 0).
 * Now: (1) the self-test runs with the mode bits (ARM FZ|DN, host FTZ|DAZ) cleared, as on the guest threads, on whatever
 * thread calls it; (2) sa2v_r24x_diag(), called at boot from the guest main thread (main.c main_body), prints the thread's FPSCR,
 * the flags after clearing, the flags each known conversion raises, and the self-test in three modes (x87 mode, the thread's
 * own mode, forced FZ|DN) with the first failing case's input / exact / fast / flags; (3) the fast clone itself bails and is
 * redone exactly whenever a segment starts with a mode bit set (sa2v_r24x.h R24X_MODEMASK: no fast result is ever kept in a
 * mode where (double)(float)v may differ from r24(v) without a flag).
 * Host: tools/r24x/unit.c includes this file (R24X_DIAG_NO_R24: its own r24 and helpers), the harness links it (diff.sh HS). */
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#ifndef R24X_DIAG_NO_R24
typedef uint8_t u8;
typedef uint32_t __attribute__((may_alias, aligned(1))) u32u;
static inline uint32_t rd32(const u8 *p) { return *(const u32u *)p; }
static inline void wr32(u8 *p, uint32_t v) { *(u32u *)p = v; }
static inline void wr16(u8 *p, uint32_t v) { const uint16_t w = (uint16_t)v; memcpy(p, &w, 2); }
static inline void stf(u8 *p, float v) { uint32_t u; memcpy(&u, &v, 4); if ((u & 0x7F800000u) == 0x7F800000u && (u & 0x007FFFFFu)) u |= 0x00400000u; wr32(p, u); }
static inline void std_(u8 *p, double v) { memcpy(p, &v, 8); }
#define N_CW 0x400
#define N_SW 0x402
static inline int pc24(const u8 *s) { uint16_t cw; memcpy(&cw, s + N_CW, 2); return (cw & 0x300u) == 0; }
/* the natives' r24 (sa2v_native_math.c / the x86c files), verbatim: the self-test's reference */
static __attribute__((noinline, cold)) double r24_wide(double v) {
    double a = v < 0 ? -v : v;
    if (!(a - a == 0) || a == 0) return v;
    double scale = 1;
    for (int i = 0; i < 9 && a >= 0x1p126; i++) { v *= 0x1p-128; a *= 0x1p-128; scale *= 0x1p128; }
    for (int i = 0; i < 9 && a < 0x1p-125; i++) { v *= 0x1p128; a *= 0x1p128; scale *= 0x1p-128; }
    if (!(a >= 0x1p-125 && a < 0x1p126)) return v * scale;
    return (double)(float)v * scale;
}
static inline __attribute__((always_inline)) double r24(double v) {
    uint64_t b; memcpy(&b, &v, 8);
    if (((uint32_t)(b >> 52) & 2047u) - 898u < 251u) return (double)(float)v;
    if ((b & UINT64_C(0x7fffffffffffffff)) == 0) return v;
    return r24_wide(v);
}
#endif
#include "sa2v_r24x.h"

#define R24X_FSHOW (R24X_FALL | R24X_FMASK)   /* the flag bits the lines print */

/* ---- self-test (boundary table, all four rounding modes): r24x_cv(v) == r24(v) or a MASK flag raised, for every v
 * (quiet NaNs with low payload bits are the documented exception: double-output check). */
static const uint64_t r24x_tbl[] = {
    0x0000000000000000ull, 0x8000000000000000ull,                 /* +-0 */
    0x3FF0000000000000ull, 0xBFF0000000000000ull, 0x3FF0000010000000ull, 0x3FF0000030000000ull, 0x3FF0000020000001ull,   /* 1, -1, ties */
    0x47EFFFFFE0000000ull, 0xC7EFFFFFE0000000ull,                 /* +-FLT_MAX */
    0x47EFFFFFEFFFFFFFull, 0x47EFFFFFF0000000ull, 0x47EFFFFFF0000001ull,   /* FLT_MAX + half ulp - eps / exact tie / + eps */
    0x47F0000000000000ull, 0x4800000000000000ull, 0x7FEFFFFFFFFFFFFFull, 0xFFEFFFFFFFFFFFFFull,   /* 2^128, 2^129, +-DBL_MAX */
    0x47D0000000000000ull, 0x47D0000020000000ull, 0x47E0000000000000ull, 0x47E8000010000000ull,   /* 2^126, 2^126 (1+2^-26), 2^127, 1.5*2^127 inexact */
    0x3810000000000000ull, 0xB810000000000000ull,                 /* +-FLT_MIN = 2^-126 */
    0x380FFFFFFFFFFFFFull, 0x380FFFFFE0000000ull, 0x380FFFFFC0000000ull,   /* just below FLT_MIN */
    0x3820000000000000ull, 0x3820000010000000ull, 0x3830000000000000ull, 0x3830000010000000ull,   /* 2^-125, inexact, 2^-124, inexact */
    0x36A0000000000000ull, 0xB6A0000000000000ull, 0x36A0000000000001ull, 0x3690000000000000ull, 0x3690000000000001ull,   /* 2^-149, -, +eps, 2^-150 (tie), +eps */
    0x3800000000000000ull, 0x3800000010000000ull, 0x37F0000000000000ull, 0x3700000000000000ull,   /* 2^-127 (exact subnormal), inexact, 2^-128, 2^-143 */
    0x0010000000000000ull, 0x0000000000000001ull, 0x000FFFFFFFFFFFFFull, 0x8000000000000001ull,   /* DBL_MIN, double subnormals */
    0x7FF0000000000000ull, 0xFFF0000000000000ull,                 /* +-inf */
    0x7FF8000000000000ull, 0xFFF8000000000000ull, 0x7FF8000020000000ull, 0x7FFFFFFFE0000000ull,   /* quiet NaNs, float-sourced payloads (index 45 = -qNaN: "case 46" under DN) */
    0x7FF8000000000001ull, 0x7FF800001FFFFFFFull,                 /* quiet NaNs with low payload bits (the exception) */
    0x7FF0000000000001ull, 0x7FF4000000000000ull,                 /* signalling NaNs: IOC */
    0x40091EB851EB851Full, 0xC0091EB851EB851Full, 0x3FB999999999999Aull, 0x4330000000000000ull, 0x4330000000000001ull,   /* 3.14, -3.14, 0.1, 2^52, 2^52+1 */
};
struct r24x_case_s { unsigned kase; uint64_t v, e, c; uint32_t f; };
/* the table with the FP mode bits set to modebits (0 = the x87 mode the lifted code runs in: ARM FZ/DN clear, host FTZ/DAZ clear),
 * r24 evaluated under the same mode (as the exact clone would on that thread). 1 pass, 2 fail (*fc: the first failing case,
 * numbered index + 1 + 1000 * rounding mode). The caller's FPSCR / MXCSR is restored. */
int sa2v_r24x_selftest_mode(uint32_t modebits, r24x_case_t *fc) {
    const uint32_t c0 = r24x_csr0();
    int fail = 0;
    memset(fc, 0, sizeof *fc);
    for (unsigned m = 0; m < 4 && !fail; m++) {
        for (unsigned i = 0; i < sizeof r24x_tbl / sizeof r24x_tbl[0]; i++) {
            double v; memcpy(&v, &r24x_tbl[i], 8);
            double vv = v;
            const uint32_t fm = (c0 & ~(3u << R24X_RMSH) & ~R24X_FSHOW & ~R24X_MODEMASK) | (modebits & R24X_MODEMASK) | ((uint32_t)m << R24X_RMSH);
            R24X_SETCSR_DEP(fm, vv);
            double e = r24(vv);                                   /* the reference, under the mode and rounding under test */
            R24X_PIN(e);                                          /* (computed here, before the flags are cleared again) */
            double v2 = vv;
            R24X_SETCSR_DEP(fm, v2);
            double c = (double)(float)v2;
            uint32_t f; R24X_CSR1(f, c);
            uint64_t be, bc; memcpy(&be, &e, 8); memcpy(&bc, &c, 8);
            const int payload_nan = r24x_isnan(v) && (r24x_tbl[i] << 35) != 0;
            if (!(be == bc || (f & R24X_FMASK) != 0 || payload_nan)) {
                fail = 1; fc->kase = i + 1 + 1000 * m; fc->v = r24x_tbl[i]; fc->e = be; fc->c = bc; fc->f = f & R24X_FSHOW; break;
            }
        }
    }
    r24x_setcsr(c0);
    return fail ? 2 : 1;
}
__attribute__((weak)) r24x_case_t r24x_fail;   /* the x87-mode self-test's first failing case (R24X mode line) */
/* the self-test in the x87 mode (statistics 10 result, 11 case): the one the R24X mode line and the verify gate use */
int sa2v_r24x_selftest(void) {
    const int r = sa2v_r24x_selftest_mode(0, &r24x_fail);
    sa2v_r24x_st[10] = (uint32_t)r; sa2v_r24x_st[11] = r24x_fail.kase;
    return r;
}

/* ---- boot diagnostic (two lines; called from the guest main thread after sa2v_plat_fp_init, main.c main_body; host: unit.c).
 * Restores the thread's FPSCR / MXCSR bit for bit. */
static size_t r24x_case_fmt(char *b, size_t n, const char *tag, uint32_t mode, int r, const r24x_case_t *fc) {
    if (r == 1) return (size_t)snprintf(b, n, " %s(mode %#x) PASS", tag, (unsigned)mode);
    return (size_t)snprintf(b, n, " %s(mode %#x) FAIL case %u v %016llx exact %016llx fast %016llx flags %02x", tag, (unsigned)mode, fc->kase,
                            (unsigned long long)fc->v, (unsigned long long)fc->e, (unsigned long long)fc->c, (unsigned)fc->f);
}
void sa2v_r24x_diag(void (*out)(const char *)) {
    char b[480]; size_t l = 0;
    sa2v_r24x_main_tid = r24x_tid();   /* the guest main thread's id (never an own thread) */
    const uint32_t c0 = r24x_csr0();
    r24x_setcsr(c0 & ~R24X_FSHOW);                       /* clear-then-read: are the cumulative flags writable from here? */
    const uint32_t c1 = r24x_csr0();
    static const struct { const char *n; uint64_t in; } pr[] = {
        { "ovf", 0x7E37E43C8800759Cull },      /* 1e300 -> float: OFC (+IXC) */
        { "unf", 0x01A56E1FC2F8F359ull },      /* 1e-300: UFC (+IXC) */
        { "den", 0x0000000000000001ull },      /* a double subnormal input: UFC+IXC; FZ (ARM) / DAZ (x86): flushed input, IDC / nothing */
        { "exact", 0x3FF0000000000000ull },    /* 1.0: nothing */
        { "inexact", 0x3FB999999999999Aull },  /* 0.1: IXC */
        { "subres", 0x3730000000000000ull },   /* 2^-140: an exact float subnormal result, nothing; FZ / FTZ: zero + UFC */
        { "negnan", 0xFFF8000000000000ull },   /* -qNaN: nothing, sign kept; DN: +default NaN, nothing (the job 210653 failure) */
        { "snan", 0x7FF4000000000000ull },     /* sNaN: IOC, quieted */
    };
    uint32_t pf[8]; uint64_t pc[8];
    for (unsigned i = 0; i < 8; i++) {
        double vv; memcpy(&vv, &pr[i].in, 8);
        R24X_SETCSR_DEP(c0 & ~R24X_FSHOW, vv);           /* the thread's own mode and rounding, flags clear */
        double c = (double)(float)vv;
        uint32_t f; R24X_CSR1(f, c);
        pf[i] = f & R24X_FSHOW; memcpy(&pc[i], &c, 8);
    }
    r24x_setcsr(c0);
#if defined(__arm__)
    l += (size_t)snprintf(b + l, sizeof b - l, "R24X diag fpscr %08x (FZ %u DN %u rm %u flags %02x) clear->%02x conv:", (unsigned)c0, (c0 >> 24) & 1u, (c0 >> 25) & 1u,
                          (c0 >> R24X_RMSH) & 3u, (unsigned)(c0 & R24X_FSHOW), (unsigned)(c1 & R24X_FSHOW));
#else
    l += (size_t)snprintf(b + l, sizeof b - l, "R24X diag mxcsr %08x (FTZ %u DAZ %u rm %u flags %02x) clear->%02x conv:", (unsigned)c0, (c0 >> 15) & 1u, (c0 >> 6) & 1u,
                          (c0 >> R24X_RMSH) & 3u, (unsigned)(c0 & R24X_FSHOW), (unsigned)(c1 & R24X_FSHOW));
#endif
    for (unsigned i = 0; i < 8 && l < sizeof b; i++) {
        if (i < 5) l += (size_t)snprintf(b + l, sizeof b - l, " %s %02x", pr[i].n, (unsigned)pf[i]);
        else l += (size_t)snprintf(b + l, sizeof b - l, " %s %02x:%016llx", pr[i].n, (unsigned)pf[i], (unsigned long long)pc[i]);
    }
    out(b);
    r24x_case_t fc; l = 0;
    l += (size_t)snprintf(b + l, sizeof b - l, "R24X selftest");
    { const int r = sa2v_r24x_selftest(); l += r24x_case_fmt(b + l, sizeof b - l, "x87", 0, r, &r24x_fail); }
    { const int r = sa2v_r24x_selftest_mode(c0 & R24X_MODEMASK, &fc); l += r24x_case_fmt(b + l, sizeof b - l, "thread", c0 & R24X_MODEMASK, r, &fc); }
    { const int r = sa2v_r24x_selftest_mode(R24X_MODEMASK, &fc); l += r24x_case_fmt(b + l, sizeof b - l, "forced", R24X_MODEMASK, r, &fc); }
    out(b);
    r24x_setcsr(c0);
}

/* ---- the shadow fold (r24x3): the MASK flags that segment starts moved out of the FPSCR go back into it before the guest
 * thread hands execution to another (scheduler: baton_to / baton_none / runtime-lock release), so the view FPSCR | shadow is
 * always that thread's own. Called on the leaving thread. */
int sa2v_r24x_is_own_thread(void) { return r24x_is_own(); }
void sa2v_r24x_own_set(int v) {   /* called by the scheduler on the thread whose kind changes (diagnostic only since v3: the gate is "not the guest main thread") */
    const uint32_t t = r24x_tid();
    if (v) { for (int i = 0; i < 4; i++) if (sa2v_r24x_own_tid[i] == t) return; for (int i = 0; i < 4; i++) if (sa2v_r24x_own_tid[i] == 0) { sa2v_r24x_own_tid[i] = t; return; } }
    else for (int i = 0; i < 4; i++) if (sa2v_r24x_own_tid[i] == t) sa2v_r24x_own_tid[i] = 0;
}
#if !defined(__arm__)
__attribute__((constructor)) static void r24x_tid_init(void) { if (!sa2v_r24x_main_tid) sa2v_r24x_main_tid = r24x_tid(); }   /* host: the process thread until the diag runs on the guest main thread */
#endif
void sa2v_r24x_fold(void) {
    /* perf-r24x (root cause H1 of the 'fields 0x20' compare mismatch, R24_ROOT_CAUSE_20261104): the scheduler calls this from rl_unlock / rl_drop / baton_to / baton_none on
     * WHATEVER thread runs them, including the own-core CRI server threads. The shadow belongs to the guest main thread; folding it on another thread OR-ed the main
     * thread's sticky IOC into the FOREIGN FPSCR and zeroed the shadow, so the main thread's flag view lost it between a bail's record and the exact clone's check.
     * Same identity test as the fast-clone gate (CP15 TPIDRURO, never __thread): act only on the recorded guest main thread. */
    if (r24x_is_own()) return;
    const uint32_t sh = sa2v_r24x_shadow;
    if (sh) { r24x_setcsr(r24x_csr0() | sh); sa2v_r24x_shadow = 0; sa2v_r24x_st[22]++; }
}

/* ---- the R24X status line (Vita: main.c finish(); host: at exit / PROF off) */
static void r24x_dump_to(void (*out)(const char *)) {
    char b[640];
    const uint32_t *t = sa2v_r24x_st;
    if (!sa2v_r24x && !t[0] && !t[7]) return;
    if (!t[10]) sa2v_r24x_selftest();
    snprintf(b, sizeof b, "R24X mode %d selftest %s fast %u segs %u bails flag %u over %u nan %u forced %u preset %u resumes %u logmax %u mode %u preflags 0x%02x folds %u shadow 0x%02x verify ops %u mism %u covered %u nanpay %u first %06x cmp %u mism %u fields 0x%x",
             sa2v_r24x, t[10] == 1 ? "PASS" : "FAIL", t[0], t[1], t[2], t[3], t[4], t[5], t[6], t[12], t[14], t[20], t[21], t[22], (unsigned)(sa2v_r24x_shadow & 0xFFu), t[7], t[8], t[13], t[16], t[9], t[17], t[18], t[19]);
    { size_t l_ = strlen(b); snprintf(b + l_, sizeof b - l_, " tid main %08x own %08x %08x tidbad %u", (unsigned)sa2v_r24x_main_tid, (unsigned)sa2v_r24x_own_tid[0], (unsigned)sa2v_r24x_own_tid[1], (unsigned)sa2v_r24x_tidbad); }
    if (t[10] == 2) { size_t l = strlen(b); snprintf(b + l, sizeof b - l, " case %u v %016llx exact %016llx fast %016llx flags %02x", t[11],
                                                      (unsigned long long)r24x_fail.v, (unsigned long long)r24x_fail.e, (unsigned long long)r24x_fail.c, (unsigned)r24x_fail.f); }
    out(b);
    for (unsigned k = 0; k < sa2v_r24x_cmpdiag_n && k < 12; k++) {   /* the first compare mismatches (flag bits / function / x87 values) */
        const r24x_diag_t *d = &sa2v_r24x_cmpdiag[k];
        snprintf(b, sizeof b, "R24X CMPDIAG n %u fn %06x fields 0x%x fastfl 0x%x exactfl 0x%x f 0x%x shadow 0x%x sh_rec 0x%x sh0 0x%x folds %u/%u x0 fast %016llx exact %016llx x1 %016llx/%016llx", d->n, d->fn, d->bad, d->fast, d->exact, d->f, d->shadow, d->sh_rec, d->sh0, d->folds_rec, d->folds,
                 (unsigned long long)d->x0f, (unsigned long long)d->x0e, (unsigned long long)d->x1f, (unsigned long long)d->x1e);
        out(b);
    }
}
void sa2v_r24x_dump(void (*out)(const char *)) { r24x_dump_to(out); }

#if !defined(__arm__)
__attribute__((weak)) int sa2v_r24x_dumped;
static void r24x_out_stdout(const char *l) { printf("%s\n", l); fflush(stdout); }
__attribute__((constructor)) static void r24x_env(void) {
    const char *e;
    if ((e = getenv("SA2V_R24X"))) { sa2v_r24x = atoi(e); if (sa2v_r24x == 2) sa2v_r24x_force = 1; }
    if ((e = getenv("SA2V_R24X_FORCE"))) sa2v_r24x_force = atoi(e);
    if ((e = getenv("SA2V_R24X_INJECT"))) sa2v_r24x_inject = atoi(e);
    if ((e = getenv("SA2V_R24X_DIGEST"))) sa2v_r24x_digest = atoi(e);
    if ((e = getenv("SA2V_R24X_MODE"))) sa2v_r24x_mode = atoi(e);
    if ((e = getenv("SA2V_R24X_DIAG")) && atoi(e)) sa2v_r24x_diag(r24x_out_stdout);
}
void sa2v_r24x_prof(const char *tag, unsigned frame) {   /* tools/profile/sa2v_prof.c at PROF on / off */
    if (strcmp(tag, "off")) return;
    (void)frame; sa2v_r24x_dumped++;
    r24x_dump_to(r24x_out_stdout);
    if (sa2v_r24x_digest) { char b[96]; snprintf(b, sizeof b, "R24X digest %08x n %u", sa2v_r24x_dig, sa2v_r24x_dign); r24x_out_stdout(b); }
    for (unsigned i = 0; i < 64; i++) if (r24x_bs[i].self) {   /* census: the protocol's economics per body */
        const r24x_bs_t *b = &r24x_bs[i]; char l[200];
        snprintf(l, sizeof l, "R24X BODY %06x ent %u segs %u conv %u live %u fresh %u segs0 %u bails %u", (unsigned)b->self, b->ent, b->segs, b->conv, b->st_live, b->st_fresh, b->segs0, b->bails);
        r24x_out_stdout(l);
    }
}
__attribute__((destructor)) static void r24x_exit(void) { if (!sa2v_r24x_dumped) sa2v_r24x_prof("off", 0); }
#endif
