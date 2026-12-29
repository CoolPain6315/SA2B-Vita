/* sa2v_ne_cam.c: native engine camera driver (docs/NATIVE_ENGINE.md section 9).
 *
 * The camera MainSub 0x4EB8E0 together with its whole steady-state call tree (history ring, the 5-mode switch 0x4EC520 with its
 * jump table, the rand / atan step 0x4EE490 and its tail 0x4EE3C0, the collision chain 0x4EC9A0 -> 0x4EFDE0 -> 0x4EF890 -> 0x4EEF90
 * ..., the view apply 0x4EB550 with the matrix / D3D glue) translated by tools/native/x86i.py (x86c with inlining: every guest
 * function of the tree is one labelled region of one C body, calls / rets are gotos through the guest stack, registers and the x87
 * values live in C locals across the whole tree, only the externals cross the CPU state: land query 0x48CE40, the two area loops
 * 0x4F04B0 / 0x4F0BC0 (cam_nat natives), CRT rand / atan / ftol / sqrt, and the indirect mode callback [area+0xC]).
 * Register-exact and x87-exact by construction (the same model as the other x86c natives: R() = the translated code's PC24
 * rounding, float stores rounded to float, FCOM + FNSTSW images, every guest store in the guest's order); PC24 + round-to-nearest only
 * (anything else runs the translated 0x4EB8E0). Generated file: runtime/native/sa2v_ne_cam_body.inc (tools/native/gen_cam.sh).
 *
 * Key: run.cfg ne_cam= (live ab_live=ne_cam=a/b; host env SA2V_NE_CAM): 0 = the translated driver (default), 1 = native, 2 = verify
 * (native first on the real input with every own guest store journaled, state rolled back, the translated driver run on the same
 * input and authoritative; compared: the camera memory windows + every address the native stored to; host: the whole guest memory).
 * ne_cam needs ne_tasks bit 1 (the native object pass dispatches the MainSub through the registry, sa2v_ne_obj.c). */
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include "sa2v_ne.h"

#if defined(__arm__)
#  include "offsets_vita.h"
#  define N_EAX VITA_EAX
#  define N_ECX VITA_ECX
#  define N_EDX VITA_EDX
#  define N_EBX VITA_EBX
#  define N_EBP VITA_EBP
#  define N_ESI VITA_ESI
#  define N_EDI VITA_EDI
#  define N_ESP VITA_ESP
#  define N_CW  VITA_FPU_CW
#  define N_SW  VITA_FPU_SW
#  define N_ST0 VITA_ST0
#  define N_STS VITA_ST_STRIDE
#  define N_FSB (VITA_DSBASE - 16)
#else
#  include "offsets_host.h"
#  define N_EAX HOST_EAX
#  define N_ECX HOST_ECX
#  define N_EDX HOST_EDX
#  define N_EBX HOST_EBX
#  define N_EBP HOST_EBP
#  define N_ESI HOST_ESI
#  define N_EDI HOST_EDI
#  define N_ESP HOST_ESP
#  define N_CW  HOST_FPU_CW
#  define N_SW  HOST_FPU_SW
#  define N_ST0 HOST_ST0
#  define N_STS HOST_ST_STRIDE
#  define N_FSB (HOST_DSBASE - 16)
#endif

#pragma STDC FP_CONTRACT OFF
#if defined(__clang__)
#pragma clang fp contract(off)
#endif
#if defined(__GNUC__)
#pragma GCC diagnostic ignored "-Wunused-label"
#pragma GCC diagnostic ignored "-Wunused-variable"
#pragma GCC diagnostic ignored "-Wunused-but-set-variable"
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wtype-limits"
#endif

int sa2v_ne_cam;   /* run.cfg ne_cam= */
typedef uint8_t u8;
typedef void *gfn(void *, uint32_t, void *);
typedef float __attribute__((may_alias, aligned(4))) f32a;
typedef uint32_t __attribute__((may_alias, aligned(1))) u32u;
extern volatile uint32_t sa2v_cur_fn;
#define MARK(va) (sa2v_cur_fn = (va))

/* ---- the journal (verify mode): every own guest store is logged with the bytes it overwrites ------------------------------------- */
#if defined(__arm__)
#define JR_MAX 8192      /* Vita verify: 8K journaled stores per tick (overflow is counted; the windows cover the rest) */
#else
#define JR_MAX 65536
#endif
static struct { uint32_t addr; uint8_t len; uint64_t old; } jr_buf[JR_MAX];
static unsigned jr_n, jr_over; static int jr_on; static const u8 *jr_g;
static __attribute__((noinline)) void jr_log(const u8 *p, unsigned len) {
    if (jr_n >= JR_MAX) { jr_over++; return; }
    uint64_t o = 0; memcpy(&o, p, len);
    jr_buf[jr_n].addr = (uint32_t)(p - jr_g); jr_buf[jr_n].len = (uint8_t)len; jr_buf[jr_n].old = o; jr_n++;
}
#define JR(p, n) do { if (__builtin_expect(jr_on, 0)) jr_log((p), (n)); } while (0)

static inline uint32_t rd32(const u8 *p) { return *(const u32u *)p; }
static inline void wr32(u8 *p, uint32_t v) { JR(p, 4); *(u32u *)p = v; }
static inline void swr32(u8 *p, uint32_t v) { *(u32u *)p = v; }   /* CPU state words: never journaled */
static inline void wr8(u8 *p, uint8_t v) { JR(p, 1); *p = v; }
static inline void wr64(u8 *p, uint64_t v) { JR(p, 8); memcpy(p, &v, 8); }
static inline float ldf(const u8 *p) { return *(const f32a *)p; }
/* a float store from the x87: a register never holds a signalling NaN (FLD quiets it), so a stored NaN is quiet even when the compiler folds a
 * load-store copy (float)(double)f into a plain move */
static inline void stf(u8 *p, float v) {
    uint32_t u; memcpy(&u, &v, 4);
    if ((u & 0x7F800000u) == 0x7F800000u && (u & 0x007FFFFFu)) u |= 0x00400000u;
    wr32(p, u);
}
static inline double ldd(const u8 *p) { double v; memcpy(&v, p, 8); return v; }
static inline void std_(u8 *p, double v) { JR(p, 8); memcpy(p, &v, 8); }
static inline uint32_t rd16z(const u8 *p) { uint16_t v; memcpy(&v, p, 2); return v; }
static inline void wr16(u8 *p, uint32_t v) { const uint16_t w = (uint16_t)v; JR(p, 2); memcpy(p, &w, 2); }
static inline int par8(uint32_t v) { v ^= v >> 4; return (int)((0x6996u >> (v & 0xFu)) & 1u); }
static inline unsigned cmpcc(double a, double b) {
    if (__builtin_isunordered(a, b)) return 0x4500u;
    return a < b ? 0x0100u : a > b ? 0u : 0x4000u;
}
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
#define R(x) r24(x)

/* FISTP with the control word's rounding (the view glue truncates via FLDCW) */
static inline __attribute__((always_inline)) double rint_rc(double v, unsigned rc) {
    if (!(__builtin_fabs(v) < 4503599627370496.0)) return v;
    const double t = __builtin_trunc(v), frac = v - t;
    double r = t;
    if (frac != 0) {
        switch (rc) {
        case 0: { const double af = __builtin_fabs(frac); if (af > 0.5 || (af == 0.5 && ((int64_t)t & 1))) r = v < 0 ? t - 1 : t + 1; break; }
        case 1: if (frac < 0) r = t - 1; break;
        case 2: if (frac > 0) r = t + 1; break;
        default: break;
        }
    }
    return r == 0 ? __builtin_copysign(0.0, v) : r;
}
static inline __attribute__((always_inline)) uint32_t fist32(double v, uint32_t cw) {
    const double r = rint_rc(v, (cw >> 10) & 3u);
    return (r >= -2147483648.0 && r < 2147483648.0) ? (uint32_t)(int32_t)r : 0x80000000u;
}
static inline __attribute__((always_inline)) uint64_t fist64(double v, uint32_t cw) {
    const double r = rint_rc(v, (cw >> 10) & 3u);
    return (r >= -9223372036854775808.0 && r < 9223372036854775808.0) ? (uint64_t)(int64_t)r : 0x8000000000000000ull;
}
#define X86C_FNSTCW() (cw_)
#define X86C_FLDCW(v) do { cw_ = (uint32_t)(v); { const uint16_t c_ = (uint16_t)cw_; memcpy(s + N_CW, &c_, 2); } \
        if (((cw_ >> 8) & 3u) != pc0_) __builtin_trap(); } while (0)
#define X86C_RCSYNC() do { if ((cw_ & 0xC00u) != rc_host) { rc_host = cw_ & 0xC00u; sa2_x87_fesetround((int)rc_host); } } while (0)
int sa2_x87_fesetround(int x86);
#define X86C_FIST32(v) fist32((v), cw_)
#define X86C_FIST64(v) fist64((v), cw_)
#define X86C_DIVERR(a) __builtin_trap()
#define X86I_BADRET(ra) __builtin_trap()

#define N_SWF (N_CW - 32)
#define N_ZF  (N_EAX - 145)
#define X86C_FNSTSW(fcc, d) ({ \
        u8 *f_ = s + N_SWF; const unsigned c_ = (fcc); \
        f_[1] = (u8)((c_ >> 8) & 1u); f_[5] = (u8)((c_ >> 10) & 1u); f_[7] = (u8)((c_ >> 14) & 1u); \
        const uint32_t i_ = (swbase & 0x80C0u) | c_ | (f_[3] & 1u) << 9 | (f_[9] & 1u) << 5 | (f_[11] & 1u) << 4 | \
            (f_[13] & 1u) << 3 | (f_[15] & 1u) << 2 | (f_[17] & 1u) << 1 | (f_[19] & 1u); \
        swbase = i_; i_ | (((top0 - (d)) & 7u) << 11); })
#ifdef NE_CAM_COV
#include <unistd.h>
static uint32_t cam_cov[0x400000];
static volatile uint32_t cam_last, cam_last2;
#define COVX(a) (cam_cov[(a) - 0x400000u]++, cam_last2 = cam_last, cam_last = (a))
#else
#define COVX(a)
#endif
#ifdef NE_CAM_COV
#define CAM_DBG(a) do { fprintf(stderr, "CAMDBG %06x: eax %08x ecx %08x edx %08x ebx %08x ebp %08x esi %08x edi %08x esp %08x [ebp+8] %08x [ebp+4] %08x [ebp] %08x\n", (unsigned)(a), eax, ecx, edx, ebx, ebp, esi, edi, esp, rd32(g + ebp + 8), rd32(g + ebp + 4), rd32(g + ebp)); } while (0)
#else
#define CAM_DBG(a)
#endif
#define X86C_PROLOGUE \
    uint32_t eax = rd32(s + N_EAX), ecx = rd32(s + N_ECX), edx = rd32(s + N_EDX), ebx = rd32(s + N_EBX); \
    uint32_t ebp = rd32(s + N_EBP), esi = rd32(s + N_ESI), edi = rd32(s + N_EDI), esp = rd32(s + N_ESP); \
    double x[8]; uint16_t sw0; memcpy(&sw0, s + N_SW, 2); \
    const unsigned top0 = (sw0 >> 11) & 7u; uint32_t swbase = sw0 & ~0x3800u, ax_sw = 0; (void)ax_sw; (void)x; \
    int fl_z = 0, fl_s = 0; (void)fl_z; (void)fl_s; (void)p24; \
    uint32_t fl_a = 0, fl_b = 0, fl_r = 0, ra_ = 0; unsigned fccv = 0; (void)fl_a; (void)fl_b; (void)fl_r; (void)ra_; (void)fccv; \
    const uint32_t fsbase = rd32(s + N_FSB); (void)fsbase; \
    uint32_t cw_; { uint16_t c_; memcpy(&c_, s + N_CW, 2); cw_ = c_; } \
    const uint32_t pc0_ = (cw_ >> 8) & 3u; uint32_t rc_host = cw_ & 0xC00u; (void)pc0_; (void)rc_host;
#define X86C_EPILOGUE \
    swr32(s + N_EAX, eax); swr32(s + N_ECX, ecx); swr32(s + N_EDX, edx); swr32(s + N_EBX, ebx); \
    swr32(s + N_EBP, ebp); swr32(s + N_ESI, esi); swr32(s + N_EDI, edi); swr32(s + N_ESP, esp); \
    { const uint16_t sw_ = (uint16_t)(swbase | (top0 << 11)); memcpy(s + N_SW, &sw_, 2); }
#include "sa2v_native_sqrt.h"     /* cis_direct: _CIsqrt without the guest call */
#ifdef NE_CAM_PROF   /* host: time spent in each external callee */
#include <time.h>
static uint64_t ext_ns[512], ext_n[512]; static uint32_t ext_va[512];
static inline uint64_t prof_now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec; }
static inline void prof_add(uint32_t va, uint64_t ns) { unsigned h = (va >> 2) & 511u; while (ext_va[h] && ext_va[h] != va) h = (h + 1) & 511u; ext_va[h] = va; ext_ns[h] += ns; ext_n[h]++; }
#define PROF0 const uint64_t pt0_ = prof_now();
#define PROF1(va) prof_add((va), prof_now() - pt0_);
#else
#define PROF0
#define PROF1(va)
#endif
/* call fn (guest va) with d0 x87 values in ST0.. on the way in and d1 on the way out */
#define CALL(fn, va, ret, d0, d1) do { PROF0 \
        if ((va) == 0x8290a0u && (d0) == 1 && (d1) == 1) {   /* _CIsqrt: its direct path without the guest call */ \
            double r_; uint16_t sw_ = (uint16_t)(swbase | (((top0 - 1u) & 7u) << 11)); \
            if (cis_direct(s, g, (uint32_t)(esp - 4), x[0], sw_, &r_, &eax, &ecx, &edx, &sw_, ebx, ebp, esi, edi)) { \
                wr32(g + (uint32_t)(esp - 4), (ret)); \
                memcpy(s + N_ST0 + N_STS * ((top0 - 1u) & 7u), &r_, 8); memcpy(s + N_SW, &sw_, 2); \
                swbase = sw_ & ~0x3800u; x[0] = r_; break; \
            } \
        } \
        for (unsigned i_ = 0; i_ < (d0); i_++) memcpy(s + N_ST0 + N_STS * ((top0 - (d0) + i_) & 7u), &x[i_], 8); \
        { const uint16_t sw_ = (uint16_t)(swbase | (((top0 - (d0)) & 7u) << 11)); memcpy(s + N_SW, &sw_, 2); } \
        wr32(g + (uint32_t)(esp - 4), (ret)); \
        swr32(s + N_EAX, eax); swr32(s + N_ECX, ecx); swr32(s + N_EDX, edx); swr32(s + N_EBX, ebx); \
        swr32(s + N_EBP, ebp); swr32(s + N_ESI, esi); swr32(s + N_EDI, edi); swr32(s + N_ESP, esp - 4); \
        fn(s, (va), g); MARK(SELF); PROF1(va) \
        eax = rd32(s + N_EAX); ecx = rd32(s + N_ECX); edx = rd32(s + N_EDX); ebx = rd32(s + N_EBX); \
        ebp = rd32(s + N_EBP); esi = rd32(s + N_ESI); edi = rd32(s + N_EDI); esp = rd32(s + N_ESP); \
        { uint16_t sw_; memcpy(&sw_, s + N_SW, 2); swbase = sw_ & ~0x3800u; } \
        { uint16_t c_; memcpy(&c_, s + N_CW, 2); cw_ = c_; rc_host = cw_ & 0xC00u; } \
        for (unsigned i_ = 0; i_ < (d1); i_++) memcpy(&x[i_], s + N_ST0 + N_STS * ((top0 - (d1) + i_) & 7u), 8); \
    } while (0)
void *__remill_function_call(void *, uint32_t, void *);
#define CALLI(tv, ret, d0, d1) do { \
        const uint32_t tgt_ = (tv); \
        for (unsigned i_ = 0; i_ < (d0); i_++) memcpy(s + N_ST0 + N_STS * ((top0 - (d0) + i_) & 7u), &x[i_], 8); \
        { const uint16_t sw_ = (uint16_t)(swbase | (((top0 - (d0)) & 7u) << 11)); memcpy(s + N_SW, &sw_, 2); } \
        wr32(g + (uint32_t)(esp - 4), (ret)); \
        swr32(s + N_EAX, eax); swr32(s + N_ECX, ecx); swr32(s + N_EDX, edx); swr32(s + N_EBX, ebx); \
        swr32(s + N_EBP, ebp); swr32(s + N_ESI, esi); swr32(s + N_EDI, edi); swr32(s + N_ESP, esp - 4); \
        __remill_function_call(s, tgt_, g); MARK(SELF); \
        eax = rd32(s + N_EAX); ecx = rd32(s + N_ECX); edx = rd32(s + N_EDX); ebx = rd32(s + N_EBX); \
        ebp = rd32(s + N_EBP); esi = rd32(s + N_ESI); edi = rd32(s + N_EDI); esp = rd32(s + N_ESP); \
        { uint16_t sw_; memcpy(&sw_, s + N_SW, 2); swbase = sw_ & ~0x3800u; } \
        { uint16_t c_; memcpy(&c_, s + N_CW, 2); cw_ = c_; rc_host = cw_ & 0xC00u; } \
        for (unsigned i_ = 0; i_ < (d1); i_++) memcpy(&x[i_], s + N_ST0 + N_STS * ((top0 - (d1) + i_) & 7u), 8); \
    } while (0)

/* the externals of the tree (translated, or natives elsewhere: matrix stack, land query, area loops, CRT) */
#include "sa2v_ne_cam_body.decl"

static __attribute__((noinline)) void body_cam(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
#include "sa2v_ne_cam_body.inc"
out:
    X86C_EPILOGUE
}

/* ---- counters ---------------------------------------------------------------------------------------------------------------------------- */
static struct { uint64_t native, fallback, verify, vbad, vwin_bad, vjr_bad, vmem_bad, vreg_bad, vrec_bad, jr_over, fuzz, fuzz_bad; uint32_t first_bad; } cc;
uint32_t sa2v_ne_cam_first_bad[4];

static inline int cam_pc24(const u8 *s) { uint16_t cw; memcpy(&cw, s + N_CW, 2); return (cw & 0xF00u) == 0; }

#ifdef NE_CAM_COV
#include <signal.h>
static struct sigaction cam_old_segv, cam_old_bus;
static void cam_fault(int sig, siginfo_t *si, void *uc) {
    char m[120]; int n = snprintf(m, sizeof m, "NECAM fault: last labels %06x <- %06x\n", cam_last, cam_last2); (void)!write(1, m, (size_t)n);
    struct sigaction *o = sig == SIGBUS ? &cam_old_bus : &cam_old_segv;
    if (o->sa_flags & SA_SIGINFO) o->sa_sigaction(sig, si, uc); else _exit(5);
}
static void cam_install_fault(void) { static int done; if (done) return; done = 1; struct sigaction sa; memset(&sa, 0, sizeof sa); sa.sa_sigaction = cam_fault; sa.sa_flags = SA_SIGINFO;
    sigaction(SIGSEGV, &sa, &cam_old_segv); sigaction(SIGBUS, &sa, &cam_old_bus); }
#else
static void cam_install_fault(void) {}
#endif
/* the native driver call, framed exactly as the dispatcher call of the guest walkers (task pushed, the walker's return address, ESI = task) */
static int cam_run_native(ne_ctx *c, uint32_t esp, uint32_t task, uint32_t ret, uint32_t mark) {
    u8 *s = (u8 *)c->s, *g = c->g;
    if (!cam_pc24(s)) return 0;
    cam_install_fault();
    ne_poll(s, g, esp - 0x10);   /* (before the frame: a yield rewrites the CPU state's ESP) */
    wr32(g + esp - 4, task); wr32(g + esp - 8, ret); ne_wr32(s + NE_ESP, esp - 8); ne_wr32(s + NE_ESI, task);
    MARK(0x4EB8E0u);
    body_cam(s, g, 0x4EB8E0u, 1);
    MARK(mark);
    return 1;
}

/* ---- verify ------------------------------------------------------------------------------------------------------------------------------------- */
/* windows compared + restored (guest addresses): the camera globals / per-camera records / collision scratch, the player history rings; the
 * camera object's entity data and everything else the native stores to is reached through the journal */
static struct { uint32_t a, n; } vwin[] = {
    { 0x01DCFD00u, 0xC800u },      /* 0x1DCFD00..0x1DDC500: collision scratch, current camera block, per-camera records (2 x 0x24D8), loop index, counts */
    { 0x019EFF30u, 0x1500u },      /* player 0 position history ring + camera follow ring */
    { 0x019F0B30u, 0x1500u },
    { 0x019F1700u, 0x1400u },      /* ring head bytes 0x19F173C / 0x19F173D, ring data 0x19F1740.. */
    { 0x019F2300u, 0x1000u },
    { 0x019EF4C0u, 0x0900u },      /* 0x19EF4C8 + 0x19EF4D8: follow ring */
    { 0x0174AFE0u, 0x20u },
    { 0x00000000u, 0x50u },        /* the camera task (ObjectMaster) itself: address set per verify call */
    { 0x00000000u, 0x80u },        /* the camera task's entity data [task+0x34] (position / rotation / scale the driver writes): address set per verify call */
    { 0x00000000u, 0x40u },        /* the CRT per-thread data of the calling thread (rand seed): address set per verify call (_getptd) */
};
#define NWIN (sizeof vwin / sizeof vwin[0])
#define WIN_BYTES 0x16200u
#define CPU_OFF 2100u
#define CPU_LEN 800u
static u8 vsnap[WIN_BYTES], vnat[WIN_BYTES];
static struct { uint32_t addr; uint8_t len; uint64_t val; } vjr[JR_MAX];
#ifndef __arm__
#define GM_LO 0x00400000u
#define GM_SIZE (0x0A000000u - GM_LO)   /* host: the whole guest window [0x400000, 0x0A000000) (SA2V_NE_CAM_FULL=1) */
static u8 *gm_pre; static uint32_t mem_seen[512]; static unsigned nmem_seen;
#endif
static void win_save(const u8 *g, u8 *dst) { u8 *p = dst; for (unsigned i = 0; i < NWIN; i++) { memcpy(p, g + vwin[i].a, vwin[i].n); p += vwin[i].n; } }
static void win_load(u8 *g, const u8 *src) { const u8 *p = src; for (unsigned i = 0; i < NWIN; i++) { memcpy(g + vwin[i].a, p, vwin[i].n); p += vwin[i].n; } }
static void note_bad(unsigned kind, uint32_t addr, uint32_t tr, uint32_t nat) {
#ifndef __arm__
    { static int on = -1, n; if (on < 0) on = getenv("SA2V_NE_CAM_BADLOG") != NULL; if (on && n < 40) { n++; fprintf(stderr, "NECAMBAD kind %u addr %08x translated %08x native %08x (verify call %llu fuzz %llu) shake in: mode %u count %d amp %08x\n", kind, addr, tr, nat, (unsigned long long)cc.verify, (unsigned long long)cc.fuzz, rd32(vsnap + 0x3A0), (int)rd32(vsnap + 0x3A4), rd32(vsnap + 0x3A8)); } }
#endif
    if (!cc.first_bad) { cc.first_bad = kind; sa2v_ne_cam_first_bad[0] = addr; sa2v_ne_cam_first_bad[1] = tr; sa2v_ne_cam_first_bad[2] = nat; }
}

#ifndef __arm__
/* ---- host fuzz (SA2V_NE_CAM_FUZZ=K: K extra verified runs per tick on perturbed inputs, before the normal one) ---- */
static uint32_t fz_s = 0x9E3779B9u; static const u8 *fz_g;
static uint32_t fz_r(void) { fz_s ^= fz_s << 13; fz_s ^= fz_s >> 17; fz_s ^= fz_s << 5; return fz_s; }
static struct { uint32_t a, o, n; } fz_log[32]; static unsigned fz_nlog;
static void fz_float(u8 *p) {
    float f; memcpy(&f, p, 4); const float f0 = f;
    switch (fz_r() % 12) {
    case 0: f += 0.001f * (float)(int)(fz_r() % 21u - 10u); break;
    case 1: f += (float)(int)(fz_r() % 2001u - 1000u) * 0.1f; break;
    case 2: f *= 1.0f + (float)(int)(fz_r() % 21u - 10u) * 0.01f; break;
    case 3: f *= -1.0f; break;
    case 4: f = 0.0f; break;
    case 5: f = (float)(int)(fz_r() % 200001u - 100000u); break;
    case 6: f += (float)(int)(fz_r() % 201u - 100u) * 100.0f; break;
    case 7: f *= 0.5f; break;
    case 8: f *= 2.0f; break;
    case 9: f += (fz_r() & 1u) ? 1e-6f : -1e-6f; break;
    case 10: f = (float)(int)(fz_r() % 7u) - 3.0f; break;
    default: f = (fz_r() & 1u) ? 1.0f : 1e7f; break;
    }
    memcpy(p, &f, 4);
    if (fz_nlog < 32) { uint32_t o, n2; memcpy(&o, &f0, 4); memcpy(&n2, &f, 4); fz_log[fz_nlog].a = (uint32_t)(p - fz_g); fz_log[fz_nlog].o = o; fz_log[fz_nlog].n = n2; fz_nlog++; }
}
static struct { uint8_t p0[0x80], p1[0x80]; uint32_t a0, a1; } fz_pl;
static void fz_perturb(u8 *g) {
    fz_g = g; fz_nlog = 0;
    /* the players' entities (position, rotation): restored by fz_restore */
    fz_pl.a0 = rd32(g + 0x01DEA6C0u); fz_pl.a1 = rd32(g + 0x01DEA6C4u);
    if (fz_pl.a0) memcpy(fz_pl.p0, g + fz_pl.a0, 0x80);
    if (fz_pl.a1) memcpy(fz_pl.p1, g + fz_pl.a1, 0x80);
    const unsigned n = 1 + fz_r() % 6u;
    for (unsigned k = 0; k < n; k++) {
        const unsigned r = fz_r() % 9u; uint32_t base; unsigned cnt;
        switch (r) {
        case 0: base = 0x01DCFF0Cu; cnt = 13; break;                                        /* the current camera block */
        case 1: base = 0x01DD00D4u; cnt = 16; break;                                        /* camera 0 record head (position, vectors, distance) */
        case 2: base = 0x01DD00D4u + 0x24D8u; cnt = 16; break;                              /* camera 1 */
        case 3: base = 0x01DD0094u; cnt = 3; break;                                         /* shake vector */
        case 4: base = 0x01DD0154u; cnt = 16; break;                                        /* the previous-frame copy block */
        case 5: if (!fz_pl.a0) continue; base = fz_pl.a0 + 0x14u; cnt = 3; break;           /* player 0 position */
        case 6: if (!fz_pl.a1) continue; base = fz_pl.a1 + 0x14u; cnt = 3; break;
        case 7: base = 0x019EFF38u; cnt = 18; break;                                        /* follow rings */
        default: base = 0x019F1740u; cnt = 18; break;
        }
        fz_float(g + base + 4u * (fz_r() % cnt));
    }
    if (fz_r() % 4u == 0) { fz_log[fz_nlog < 31 ? fz_nlog++ : 31] = (typeof(fz_log[0])){ 0x01DCFF00u, rd32(g + 0x01DCFF00u), 0 }; wr32(g + 0x01DCFF00u, fz_r() % 6u); fz_log[fz_nlog - 1].n = rd32(g + 0x01DCFF00u); }                                  /* the camera mode word 0x1DCFF00: 0..5 (5 = no-op) */
    if (fz_r() % 6u == 0) { const uint32_t ar = rd32(g + 0x01DD0194u); if (ar < 64) { u8 *e = g + 0x01DD0198u + 0x114u * ar; wr32(e, 3u + fz_r() % 11u); } }   /* the active area's mode id (0x4EE490's switch: 3..13) */
    if (fz_r() % 16u == 0) wr32(g + 0x01DD00A0u, fz_r() % 3u);                                 /* the shake state machine (0 / 1 / 2) */
    if (fz_r() % 8u == 0) wr32(g + 0x01DD00A4u, fz_r() % 70u);
}
static void fz_restore(u8 *g) {
    if (fz_pl.a0) memcpy(g + fz_pl.a0, fz_pl.p0, 0x80);
    if (fz_pl.a1) memcpy(g + fz_pl.a1, fz_pl.p1, 0x80);
}
static u8 fzorig[WIN_BYTES];
#endif

#ifndef __arm__
extern uint64_t sa2v_rec_hash;   /* host: the D3D shim's recording hash (SA2V_DRAW_HASH=2): the view glue's state / draw calls */
#define REC_SEED 1469598103934665603ull
#endif
static int cam_verify_once(ne_ctx *c, uint32_t esp, uint32_t task, uint32_t ret, uint32_t mark, int fuzz) {
    u8 *s = (u8 *)c->s, *g = c->g;
    _Static_assert(0x1500u * 2 + 0xC800u + 0x1400u + 0x1000u + 0x0900u + 0x20u + 0x40u + 0x50u + 0x80u <= WIN_BYTES, "window buffer");
    const uint32_t esp_lo = esp - 0x6000u, esp_hi = esp + 0x100u;   /* the stack region both runs scribble on (not compared) */
    u8 cpu_save[CPU_LEN]; memcpy(cpu_save, s + CPU_OFF, CPU_LEN);
#ifndef __arm__
    if (fuzz) { win_save(g, fzorig); fz_perturb(g); }
#endif
    win_save(g, vsnap);
#ifndef __arm__
    const int full = !fuzz && getenv("SA2V_NE_CAM_FULL") != NULL;
    if (full) { if (!gm_pre) gm_pre = malloc(GM_SIZE); memcpy(gm_pre, g + GM_LO, GM_SIZE); }
#else
    const int full = 0; (void)full;
#endif
    /* 1. native, own stores journaled */
#ifndef __arm__
    const uint64_t rec0 = sa2v_rec_hash; sa2v_rec_hash = REC_SEED;
#endif
    jr_g = g; jr_n = 0; jr_over = 0; jr_on = 1;
    wr32(g + esp - 4, task); wr32(g + esp - 8, ret); ne_wr32(s + NE_ESP, esp - 8); ne_wr32(s + NE_ESI, task);
    body_cam(s, g, 0x4EB8E0u, 1);
    jr_on = 0; cc.jr_over += jr_over;
#ifndef __arm__
    const uint64_t rec_n = sa2v_rec_hash; sa2v_rec_hash = REC_SEED;
#endif
    win_save(g, vnat);
    uint32_t rn[5]; { rn[0] = ne_rd32(s + N_EBX); rn[1] = ne_rd32(s + NE_ESI); rn[2] = ne_rd32(s + N_EDI); rn[3] = ne_rd32(s + N_EBP); rn[4] = ne_rd32(s + NE_ESP); }
    uint16_t cw_n, sw_n; memcpy(&cw_n, s + N_CW, 2); memcpy(&sw_n, s + N_SW, 2);
    const unsigned njr = jr_n;
    for (unsigned i = 0; i < njr; i++) { vjr[i].addr = jr_buf[i].addr; vjr[i].len = jr_buf[i].len; vjr[i].val = 0; memcpy(&vjr[i].val, g + jr_buf[i].addr, jr_buf[i].len); }
    { for (unsigned i = njr; i > 0; i--) memcpy(g + jr_buf[i - 1].addr, &jr_buf[i - 1].old, jr_buf[i - 1].len); win_load(g, vsnap); }
    memcpy(s + CPU_OFF, cpu_save, CPU_LEN);
    /* 2. translated, on the same input (authoritative in the normal run) */
    wr32(g + esp - 4, task); wr32(g + esp - 8, ret); ne_wr32(s + NE_ESP, esp - 8); ne_wr32(s + NE_ESI, task);
    __remill_function_call(s, 0x4EB8E0u, g);
    MARK(mark);
    /* 3. compare */
    int bad = 0;
#ifndef __arm__
    { const uint64_t rec_t = sa2v_rec_hash; sa2v_rec_hash = rec0; if (rec_t != rec_n) { note_bad(6, 0, (uint32_t)rec_t, (uint32_t)rec_n); cc.vrec_bad++; bad = 1; } }
#endif
    { const u8 *pn = vnat; for (unsigned i = 0; i < NWIN; i++) { const u8 *gp = g + vwin[i].a;
        if (memcmp(gp, pn, vwin[i].n)) { for (uint32_t o = 0; o < vwin[i].n; o++) if (gp[o] != pn[o]) { note_bad(1, vwin[i].a + o, gp[o], pn[o]); cc.vwin_bad++; bad = 1; break; } }
        pn += vwin[i].n; } }
    for (unsigned i = 0; i < njr; i++) {
        const uint32_t a = vjr[i].addr;
        if (a >= esp_lo && a < esp_hi) continue;
        uint64_t cur = 0; memcpy(&cur, g + a, vjr[i].len);
        if (cur != vjr[i].val) { note_bad(2, a, (uint32_t)cur, (uint32_t)vjr[i].val); cc.vjr_bad++; bad = 1; break; }
    }
    { /* callee-saved registers, ESP, the x87 control / status words (TOP) */
        const uint32_t rt[5] = { ne_rd32(s + N_EBX), ne_rd32(s + NE_ESI), ne_rd32(s + N_EDI), ne_rd32(s + N_EBP), ne_rd32(s + NE_ESP) };
        uint16_t cw_t, sw_t; memcpy(&cw_t, s + N_CW, 2); memcpy(&sw_t, s + N_SW, 2);
        for (unsigned k = 0; k < 5; k++) if (rt[k] != rn[k]) { note_bad(4, k, rt[k], rn[k]); cc.vreg_bad++; bad = 1; break; }
        if (cw_t != cw_n || (sw_t & 0x3800u) != (sw_n & 0x3800u)) { note_bad(5, 0, (uint32_t)cw_t | ((uint32_t)sw_t << 16), (uint32_t)cw_n | ((uint32_t)sw_n << 16)); cc.vreg_bad++; bad = 1; }
    }
#ifndef __arm__
    if (full && cc.verify > (getenv("SA2V_NE_CAM_SKIP") ? (uint64_t)atoi(getenv("SA2V_NE_CAM_SKIP")) : 0)) {   /* host: every byte the TRANSLATED run changed must be one the native stored to (journal / window), or in the stack scribble region */
        for (uint32_t o = 0; o < GM_SIZE; o += 4096) {
            if (!memcmp(gm_pre + o, g + GM_LO + o, 4096)) continue;
            for (uint32_t k = 0; k < 4096; k++) { const uint32_t a = GM_LO + o + k; if (gm_pre[o + k] == g[a] || (a >= esp_lo && a < esp_hi)) continue;
                int covered = 0;
                for (unsigned i = 0; i < NWIN && !covered; i++) covered = a >= vwin[i].a && a < vwin[i].a + vwin[i].n;
                for (unsigned i = 0; i < njr && !covered; i++) covered = a >= vjr[i].addr && a < vjr[i].addr + vjr[i].len;
                if (covered) continue;
                if (getenv("SA2V_NE_CAM_IGN") == NULL) {
                    unsigned h; for (h = 0; h < nmem_seen; h++) if (mem_seen[h] == (a >> 4)) break;
                    if (h == nmem_seen && nmem_seen < 512) { mem_seen[nmem_seen++] = a >> 4; fprintf(stderr, "NECAMBAD translated wrote %08x (%02x -> %02x), native did not (call %llu)\n", a, gm_pre[o + k], g[a], (unsigned long long)cc.verify); }
                }
                note_bad(3, a, g[a], gm_pre[o + k]); cc.vmem_bad++; bad = 1; }
        }
    }
    if (fuzz && bad) { static int pr; if (pr < 6 && getenv("SA2V_NE_CAM_BADLOG")) { pr++;
        fprintf(stderr, "NECAMBAD fuzz perturbation:"); for (unsigned i = 0; i < fz_nlog; i++) fprintf(stderr, " [%08x] %08x->%08x", fz_log[i].a, fz_log[i].o, fz_log[i].n); fprintf(stderr, "\n");
        unsigned shown = 0; const u8 *pn = vnat; for (unsigned i = 0; i < NWIN && shown < 12; i++) { for (uint32_t o = 0; o + 4 <= vwin[i].n && shown < 12; o += 4) { uint32_t t = rd32(g + vwin[i].a + o), nv = rd32(pn + o); if (t != nv) { fprintf(stderr, "NECAMBAD   diff [%08x] translated %08x native %08x (was %08x)\n", vwin[i].a + o, t, nv, rd32(vsnap + (pn - vnat) + o)); shown++; } } pn += vwin[i].n; } } }
    if (fuzz) { win_load(g, fzorig); fz_restore(g); memcpy(s + CPU_OFF, cpu_save, CPU_LEN); }
#endif
    return bad;
}
static void cam_run_verify(ne_ctx *c, uint32_t esp, uint32_t task, uint32_t ret, uint32_t mark) {
    if (!cam_pc24((u8 *)c->s)) { cc.fallback++; return; }
    vwin[NWIN - 3].a = task; { const uint32_t d1 = rd32(c->g + task + 0x34); vwin[NWIN - 2].a = (d1 >= 0x10000u && d1 < 0x0A000000u - 0x100u) ? d1 : task; }
    c->sp = esp - 0x40; vwin[NWIN - 1].a = ne_call_cdecl(c, 0x7AC4D3u, 0, NULL) & ~0x3u;   /* _getptd(): the rand() seed lives at ptd+0x14 */
#ifndef __arm__
    { static int fzk = -1; if (fzk < 0) { fzk = getenv("SA2V_NE_CAM_FUZZ") ? atoi(getenv("SA2V_NE_CAM_FUZZ")) : 0; if (getenv("SA2V_NE_CAM_SEED")) fz_s = (uint32_t)strtoul(getenv("SA2V_NE_CAM_SEED"), NULL, 0) * 2654435761u + 1u; }
      for (int k = 0; k < fzk; k++) { cc.fuzz++; if (cam_verify_once(c, esp, task, ret, mark, 1)) cc.fuzz_bad++; } }
#endif
    cc.verify++;
    if (cam_verify_once(c, esp, task, ret, mark, 0)) cc.vbad++;
}

#ifndef __arm__
#include <time.h>
static uint64_t now_ns(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec; }
static uint64_t t_nat, t_tr, n_tr;   /* host timing: ne_cam=1 times the native, ne_cam=3 times the translated driver (same registry path) */
#endif
int sa2v_ne_cam_sub(ne_ctx *c, uint32_t esp, uint32_t task, uint32_t ret, uint32_t mark) {
    /* returns 1 when handled (native or verify), 0 = the caller makes the plain guest call */
    if (sa2v_ne_cam == 2) { cam_run_verify(c, esp, task, ret, mark); return 1; }
#ifndef __arm__
    if (sa2v_ne_cam == 3) {   /* host measurement: the translated driver, timed */
        u8 *s = (u8 *)c->s, *g = c->g; const uint64_t t0 = now_ns();
        wr32(g + esp - 4, task); wr32(g + esp - 8, ret); ne_wr32(s + NE_ESP, esp - 8); ne_wr32(s + NE_ESI, task);
        __remill_function_call(s, 0x4EB8E0u, g); MARK(mark); t_tr += now_ns() - t0; n_tr++; return 1;
    }
    if (sa2v_ne_cam == 1) { const uint64_t t0 = now_ns(); if (cam_run_native(c, esp, task, ret, mark)) { t_nat += now_ns() - t0; cc.native++; return 1; } cc.fallback++; }
#else
    if (sa2v_ne_cam == 1) { if (cam_run_native(c, esp, task, ret, mark)) { cc.native++; return 1; } cc.fallback++; }
#endif
    return 0;
}

void sa2v_ne_cam_apply(void);
int sa2v_ne_set_cam(int v) { if (v < 0 || v > 3) return -1; sa2v_ne_cam = v; sa2v_ne_cam_apply(); return 0; }
void sa2v_ne_cam_report(void (*sink)(const char *)) {
    if (!sa2v_ne_cam && !cc.native && !cc.verify) return;
    char b[520];
    snprintf(b, sizeof b, "NE cam: ne_cam=%d native %llu fallback (non-PC24) %llu verify %llu bad %llu (windows %llu journal %llu memory %llu registers %llu, D3D rec hash %llu, journal overflow %llu) fuzz runs %llu bad %llu; first mismatch kind %u addr %08x translated %08x native %08x",
             sa2v_ne_cam, (unsigned long long)cc.native, (unsigned long long)cc.fallback, (unsigned long long)cc.verify, (unsigned long long)cc.vbad,
             (unsigned long long)cc.vwin_bad, (unsigned long long)cc.vjr_bad, (unsigned long long)cc.vmem_bad, (unsigned long long)cc.vreg_bad, (unsigned long long)cc.vrec_bad, (unsigned long long)cc.jr_over, (unsigned long long)cc.fuzz, (unsigned long long)cc.fuzz_bad,
             cc.first_bad, sa2v_ne_cam_first_bad[0], sa2v_ne_cam_first_bad[1], sa2v_ne_cam_first_bad[2]);
    sink(b);
#ifndef __arm__
    if (cc.native || n_tr) { snprintf(b, sizeof b, "NE cam time (host): native %.2f us/call (%llu calls), translated %.2f us/call (%llu calls)", cc.native ? t_nat / 1000.0 / (double)cc.native : 0.0, (unsigned long long)cc.native, n_tr ? t_tr / 1000.0 / (double)n_tr : 0.0, (unsigned long long)n_tr); sink(b); }
#endif
#ifdef NE_CAM_PROF
    { uint64_t tot = 0; for (unsigned i = 0; i < 512; i++) if (ext_va[i]) tot += ext_ns[i];
      snprintf(b, sizeof b, "NE cam ext total %.2f us/call:", cc.native ? tot / 1000.0 / (double)cc.native : 0.0); sink(b);
      for (unsigned i = 0; i < 512; i++) if (ext_va[i] && ext_ns[i] > tot / 50) { snprintf(b, sizeof b, "NE cam ext %06x: %.2f us/call, %.1f calls/call", ext_va[i], cc.native ? ext_ns[i] / 1000.0 / (double)cc.native : 0.0, cc.native ? (double)ext_n[i] / (double)cc.native : 0.0); sink(b); } }
#endif
#ifdef NE_CAM_COV
    { unsigned hit = 0; for (unsigned i = 0; i < 0x400000u; i++) hit += cam_cov[i] != 0; snprintf(b, sizeof b, "NE cam coverage: %u guest labels executed", hit); sink(b); }
#endif
}
#ifndef NE_CAM_COV
void sa2v_ne_cam_cov_dump(const char *path) { (void)path; }
#endif
#ifdef NE_CAM_COV
void sa2v_ne_cam_cov_dump(const char *path) { FILE *f = fopen(path, "w"); if (!f) return; for (unsigned i = 0; i < 0x400000u; i++) if (cam_cov[i]) fprintf(f, "%06x %u\n", 0x400000u + i, cam_cov[i]); fclose(f); }
#endif
