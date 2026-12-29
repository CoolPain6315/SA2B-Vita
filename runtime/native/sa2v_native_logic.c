/* Native replacements for hot main-thread functions of City Escape's game tick (profile evidence/sa2v-vita-03/stage3,
 * PROF lines): the Ninja rotation/translation helpers and the Direct3D state-cache wrappers the renderer calls per
 * draw. Each function defines sub_X, so the link uses it instead of the translated one. Proven bit-identical to the
 * translated code at PC24 (CW 0x007F, main thread) and PC53 (CW 0x027F) by tools/x87sem/difftest/logic_native_diff.sh.
 *
 * The bodies after the "generated" marker come from tools/x87sem/difftest/logic_native_gen.sh: the guest's code
 * translated instruction by instruction by tools/x87sem/x86c/x86c.py (see its README for the model). Integer registers
 * are C variables, the x87 stack a double array whose depth is fixed at every instruction, R() the precision rounding
 * (PC24: 24-bit significand as the translated code does it; PC53: double), every memory access is the guest's and in
 * the guest's order. Calls push the return address and hand over all registers and live x87 values through the state
 * exactly as the guest does; a register-indirect `call reg` (COM methods, the renderer's function tables) goes to the
 * pseudo target 0xFEED00R0, which sub_feed00R0 below sends to the runtime's dispatcher with the register's value.
 *
 * Not reproduced (dead after the return, as in the other natives): FOP/FIP, the tag word and the status flags. */
#include <stdint.h>
#include "sa2v_perdraw.h"   /* run.cfg perdraw= (SA2V_PD_CALL) */
#include <string.h>
#include <stdio.h>   /* snprintf: MBKC line (TEST ONLY probe) */
/* per-native call counters (host profiling tools read them; nobody on the Vita): compiled out there unless
 * SA2V_NATIVE_COUNTERS is defined (a load, add and store per call saved) */
#ifndef NCOUNT
#if defined(__arm__) && !defined(SA2V_NATIVE_COUNTERS)
#define NCOUNT(c) ((void)0)
#else
#define NCOUNT(c) ((c)++)
#endif
#endif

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
#  define N_FSB (VITA_DSBASE - 16)   /* FS base (the TEB), as tools/x87sem/glue/sa2v_glue.c sets it */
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

typedef uint8_t u8;
typedef void *gfn(void *, uint32_t, void *);
typedef float __attribute__((may_alias, aligned(4))) f32a;
typedef uint32_t __attribute__((may_alias, aligned(1))) u32u;
static inline uint32_t rd32(const u8 *p) { return *(const u32u *)p; }
/* a guest address REG + c in the generated bodies: gp(g, REG) + c (tools/x87sem/difftest/basefold.py: one base pointer per
 * register value, constant offsets, so the compiler can tell the frame slots apart) */
static inline __attribute__((always_inline)) u8 *gp(u8 *g, uint32_t r) { return g + r; }
static inline void wr32(u8 *p, uint32_t v) { *(u32u *)p = v; }
static inline float ldf(const u8 *p) { return *(const f32a *)p; }
/* a float store from the x87: a register never holds a signalling NaN (FLD quiets it), so a stored NaN is quiet even
 * when the compiler folds a load-store copy (float)(double)f into a plain move */
static inline void stf(u8 *p, float v) {
    uint32_t u; memcpy(&u, &v, 4);
    if ((u & 0x7F800000u) == 0x7F800000u && (u & 0x007FFFFFu)) u |= 0x00400000u;
    wr32(p, u);
}
static inline double ldd(const u8 *p) { double v; memcpy(&v, p, 8); return v; }
static inline void std_(u8 *p, double v) { memcpy(p, &v, 8); }
static inline uint32_t rd16z(const u8 *p) { uint16_t v; memcpy(&v, p, 2); return v; }
static inline void wr16(u8 *p, uint32_t v) { const uint16_t w = (uint16_t)v; memcpy(p, &w, 2); }
/* parity of the low 8 bits (x86 PF after TEST AH, imm): 1 when the count of set bits is odd */
static inline int par8(uint32_t v) { v ^= v >> 4; return (int)((0x6996u >> (v & 0xFu)) & 1u); }
/* FCOM/FUCOM condition codes as FNSTSW leaves them in AX (C0 0100h, C2 0400h, C3 4000h) */
static inline unsigned cmpcc(double a, double b) {
    if (__builtin_isunordered(a, b)) return 0x4500u;
    return a < b ? 0x0100u : a > b ? 0u : 0x4000u;
}
/* the Vita sampler's "current guest function" (defined in the glue): marked at entry and after each call returns */
extern volatile uint32_t sa2v_cur_fn;
#define MARK(va) (sa2v_cur_fn = (va))
static inline int pc24(const u8 *s) { uint16_t cw; memcpy(&cw, s + N_CW, 2); return (cw & 0x300u) == 0; }

/* PC24 rounding of a double result exactly as the translated code does it (tools/vita_ir_cleanup.py __sa2v_pc24 and
 * tools/x87sem/runtime/sa2v_x87_rt.c __sa2v_round24_wide): inside float's normal range a float conversion; outside it,
 * 24-bit rounding with the x87's wide exponent (same as sa2v_native_ninja2.c). */
static __attribute__((noinline, cold)) double r24_wide(double v) {
    double a = v < 0 ? -v : v;
    if (!(a - a == 0) || a == 0) return v;
    double scale = 1;
    for (int i = 0; i < 9 && a >= 0x1p126; i++) { v *= 0x1p-128; a *= 0x1p-128; scale *= 0x1p128; }
    for (int i = 0; i < 9 && a < 0x1p-125; i++) { v *= 0x1p128; a *= 0x1p128; scale *= 0x1p-128; }
    if (!(a >= 0x1p-125 && a < 0x1p126)) return v * scale;
    return (double)(float)v * scale;
}
/* |v| in [2^-125, 2^126) is the biased exponent field in [898, 1148]: one integer test on the double's bits instead of
 * the three double compares (each a VFP -> ARM flags transfer on the Vita); same predicate (NaN, infinities, zeros,
 * subnormals: r24_wide, which returns them unchanged), as in sa2v_native_misc.c / sa2v_native_snd.c */
static inline __attribute__((always_inline)) double r24(double v) {
    uint64_t b; memcpy(&b, &v, 8);
    if (((uint32_t)(b >> 52) & 2047u) - 898u < 251u) return (double)(float)v;
    if ((b & UINT64_C(0x7fffffffffffffff)) == 0) return v;
    return r24_wide(v);
}
#include "sa2v_native_trig.h"   /* njSin / njCos inline (the CALL macro takes them for `call 0x42aab0` / `call 0x42ac30`) */
/* land-elim (runtime/native/sa2v_landfold.c, run.cfg land_fold=): the land walk's matrix chain, native / folded */
extern int sa2v_land_fold;
extern int sa2v_objbake_scope __attribute__((weak)); int sa2v_objbake_part(const uint8_t *g, uint32_t model) __attribute__((weak)); void sa2v_objbake_after(const uint8_t *g) __attribute__((weak));
extern int sa2v_land_mgr; int sa2v_lm_skip(u8 *s, u8 *g, uint32_t esp_b, uint32_t ebp_, uint32_t model, int p24); void sa2v_lm_culled(u8 *s, u8 *g, uint32_t esp_b); extern void (*sa2v_lm_probe)(const u8 *); void sa2v_lm_probe_at(const u8 *g, uint32_t ebp_);   /* land_mgr (sa2v_landfold.c) */
/* ---- TEST ONLY, CHANGES THE PICTURE (diagnostic ceiling probe, ce60-mbake 2026-12-05, docs/MBAKE_DESIGN_20261205.md): run.cfg mbk_ceil=MASK
 * drops 0x42B5A0 model draws by the guest caller class, so the frame-time drop bounds what a model bake/replay could take off core 0.
 * Classes (bit = 1 << class): 0 queue flush 0x493A90 (ret 0x493DE7); 1 object helper 0x4932C0 (ret 0x493406 / 0x49348D);
 * 2 queued deformed models 0x494890 (ret 0x494938: NOT bakeable, reference only); 3 stock land entries (ret 0x494422 / 0x4943BF / 0x4940F8 /
 * 0x4940D8); 4 every other caller. run.cfg mbk_ceil_mode=2 (default): the sphere cull, the matrix chain and 0x42BFF0 still run, only the
 * model draw 0x42BED0 is skipped (what a bake would still pay stays on core 0); 1: the whole call is skipped (looser bound). Default 0 = off:
 * one predicted branch per call. MBKC line at exit (calls seen / skipped per class). Never ship a cfg with mbk_ceil != 0. */
int sa2v_mbk_ceil, sa2v_mbk_ceil_mode = 2;
extern int sa2v_mbake;   /* ce60-mbake engine (sa2v_mbake.c): run.cfg mbake= */
int sa2v_mbake_pre(uint8_t *s, uint8_t *g, uint32_t cls, uint32_t model, uint32_t esp, uint32_t *rx);
extern uint32_t sa2v_mbake_ret;   /* the 0x42B5A0 call's return address (the engine's per-caller census) */
void sa2v_mbake_post(uint8_t *s, uint8_t *g, uint32_t eax, uint32_t ecx, uint32_t edx);
uint32_t sa2v_mbk_n[5][2];
static inline unsigned mbk_class(uint32_t ret) {
    switch (ret) {
    case 0x493DE7u: return 0;
    case 0x493406u: case 0x49348Du: return 1;
    case 0x494938u: return 2;
    case 0x494422u: case 0x4943BFu: case 0x4940F8u: case 0x4940D8u: return 3;
    default: return 4;
    }
}
static __attribute__((noinline, cold)) int mbk_skip(uint32_t ret) {
    const unsigned c = mbk_class(ret); sa2v_mbk_n[c][0]++;
    if (!((unsigned)sa2v_mbk_ceil >> c & 1u)) return 0;
    sa2v_mbk_n[c][1]++; return 1;
}
#if !defined(__vita__)
/* host census (ce60-mbake, SA2V_MBK_CENSUS=1): every 0x42B5A0 call that reaches its model draw 0x42BED0, by caller class and model (EBX):
 * a hash of the model's first 24 bytes and of 256 bytes behind each of its first 4 pointer-like words (vertex / polygon / mesh lists: a
 * guest-level proxy for "vertex data and material words unchanged"), and of the matrix-stack top (12 floats at [[0x1A557FC]]). Each call
 * is matched with the previous display pass's call of the same (class, model, occurrence) and counted as data-same (bake candidate),
 * data-changed or unmatched; data-same calls are split by whether the matrix input is the same too. MBKCEN lines at exit. */
#include <stdlib.h>
static int mbc_on = -1; static uint32_t mbc_frame = 0xFFFFFFFFu;
typedef struct { uint32_t cls, model, occ, dh, mh; } mbc_ent;
#define MBC_N 4096u
static mbc_ent mbc_tab[2][MBC_N]; static unsigned mbc_cnt[2], mbc_cur;
static uint64_t mbc_st[5][6]; static double mbc_us[5]; static unsigned mbc_cls_cur;
#include <time.h>
static double mbc_now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e6 + t.tv_nsec * 1e-3; }
static void mbc_done(double t0) { if (mbc_on > 0 && t0 > 0) mbc_us[mbc_cls_cur] += mbc_now() - t0; }   /* calls, data-same, data-same + matrix-same, data-changed, unmatched, passes with the class */
static uint32_t mbc_h(uint32_t h, const u8 *p, unsigned n) { for (unsigned i = 0; i < n; i++) h = (h ^ p[i]) * 16777619u; return h; }
void sa2v_mbka_begin(uint8_t *g, uint32_t cls, uint32_t model, uint32_t esp) __attribute__((weak)); void sa2v_mbka_end(void) __attribute__((weak)); void sa2v_mbka_report(void) __attribute__((weak));   /* sa2v_mbake_acc.c (host tool, optional) */
static void mbc_report(void) {
    if (sa2v_mbka_report) sa2v_mbka_report();
    static const char *const nm[5] = { "qflush", "objhelp", "deform", "land", "other" };
    for (unsigned c = 0; c < 5u; c++) {
        const uint64_t *t = mbc_st[c]; if (!t[0]) continue;
        fprintf(stderr, "MBKCEN %s host draw (0x42BED0) %.1f us total %.2f us/call | ", nm[c], mbc_us[c], mbc_us[c] / (double)t[0]);
        fprintf(stderr, "MBKCEN %s calls %llu: data-same %.1f %% (of them matrix-same %.1f %%), data-changed %.1f %%, unmatched %.1f %%\n", nm[c],
                (unsigned long long)t[0], 100.0 * t[1] / t[0], t[1] ? 100.0 * t[2] / t[1] : 0.0, 100.0 * t[3] / t[0], 100.0 * t[4] / t[0]);
    }
}
static void mbc_call(const u8 *g, uint32_t ret, uint32_t model) {
    if (mbc_on < 0) { const char *e = getenv("SA2V_MBK_CENSUS"); mbc_on = e && *e == '1'; if (mbc_on) atexit(mbc_report); }
    if (!mbc_on) return;
    const uint32_t fr = rd32(g + 0x0174B03Cu);
    if (fr != mbc_frame) { static unsigned np; mbc_frame = fr; mbc_cur ^= 1u; mbc_cnt[mbc_cur] = 0; if (++np % 400u == 0) { fprintf(stderr, "MBKCEN passes %u\n", np); mbc_report(); } }   /* cumulative report every 400 passes (the harness exits without atexit) */
    const unsigned c = mbk_class(ret); mbc_cls_cur = c;
    uint32_t dh = 2166136261u;
    if (model >= 0x400000u && model < 0x7F000000u) {
        dh = mbc_h(dh, g + model, 24);
        for (unsigned k = 0; k < 4u; k++) { const uint32_t q = rd32(g + model + 4u * k); if (q >= 0x400000u && q < 0x7F000000u) dh = mbc_h(dh, g + q, 256); }
    }
    uint32_t mh = 2166136261u; const uint32_t mt = rd32(g + 0x01A557FCu); if (mt >= 0x400000u && mt < 0x7F000000u) mh = mbc_h(mh, g + mt, 48);
    mbc_ent *cur = mbc_tab[mbc_cur]; unsigned occ = 0;
    for (unsigned i = 0; i < mbc_cnt[mbc_cur]; i++) if (cur[i].cls == c && cur[i].model == model) occ++;
    if (mbc_cnt[mbc_cur] < MBC_N) { mbc_ent *e = &cur[mbc_cnt[mbc_cur]++]; e->cls = c; e->model = model; e->occ = occ; e->dh = dh; e->mh = mh; }
    const mbc_ent *pv = mbc_tab[mbc_cur ^ 1u]; int hit = -1;
    for (unsigned i = 0; i < mbc_cnt[mbc_cur ^ 1u]; i++) if (pv[i].cls == c && pv[i].model == model && pv[i].occ == occ) { hit = (int)i; break; }
    uint64_t *t = mbc_st[c]; t[0]++;
    if (hit < 0) t[4]++; else if (pv[hit].dh == dh) { t[1]++; if (pv[hit].mh == mh) t[2]++; } else t[3]++;
}
#endif
void sa2v_mbk_ceil_dump(void (*sink)(const char *)) {
    static const char *const nm[5] = { "qflush", "objhelp", "deform", "land", "other" };
    char line[400]; int n = snprintf(line, sizeof line, "MBKC TEST ONLY mbk_ceil %d mode %d (seen / skipped 0x42B5A0 calls):", sa2v_mbk_ceil, sa2v_mbk_ceil_mode);
    for (unsigned c = 0; c < 5u && n > 0 && (size_t)n < sizeof line; c++) n += snprintf(line + n, sizeof line - (size_t)n, " %s %u/%u", nm[c], sa2v_mbk_n[c][0], sa2v_mbk_n[c][1]);
    sink(line);
}
int sa2v_lf_42b5a0(u8 *s, u8 *g, uint32_t esp_b, int p24);
void sa2v_lf_42b5a0_check(const u8 *g, uint32_t esp_b);
int sa2v_lf_42bff0(u8 *g);
#define R(x) (p24 ? r24(x) : (x))

#ifndef COVX
#define COVX(a)                 /* a coverage hook for the difftest (empty in the game) */
#endif
#define X86C_PROLOGUE \
    uint32_t eax = rd32(s + N_EAX), ecx = rd32(s + N_ECX), edx = rd32(s + N_EDX), ebx = rd32(s + N_EBX); \
    uint32_t ebp = rd32(s + N_EBP), esi = rd32(s + N_ESI), edi = rd32(s + N_EDI), esp = rd32(s + N_ESP); \
    double x[8]; uint16_t sw0; memcpy(&sw0, s + N_SW, 2); \
    const unsigned top0 = (sw0 >> 11) & 7u; uint32_t swbase = sw0 & ~0x7D00u, ax_sw = 0; (void)ax_sw; (void)x; \
    int fl_z = 0, fl_s = 0; (void)fl_z; (void)fl_s; (void)p24; \
    const uint32_t fsbase = rd32(s + N_FSB); (void)fsbase;
#define X86C_EPILOGUE \
    wr32(s + N_EAX, eax); wr32(s + N_ECX, ecx); wr32(s + N_EDX, edx); wr32(s + N_EBX, ebx); \
    wr32(s + N_EBP, ebp); wr32(s + N_ESI, esi); wr32(s + N_EDI, edi); wr32(s + N_ESP, esp); \
    { const uint16_t sw_ = (uint16_t)(swbase | (top0 << 11)); memcpy(s + N_SW, &sw_, 2); }
/* call fn (guest va) with d0 x87 values in ST0.. on the way in and d1 on the way out */
#define CALL(fn, va, ret, d0, d1) do { \
        if (((va) == 0x42aab0u || (va) == 0x42ac30u) && (d0) == 0 && (d1) == 1 && SELF != 0x4479E0u) {   /* njSin / njCos without the \
            guest call (not in 0x4479E0: 58 call sites, ~9 calls a tick, not worth the code size) */ \
            wr32(g + (uint32_t)(esp - 4), (ret)); \
            const double r_ = (va) == 0x42aab0u ? (double)trig_sin(g, (uint32_t)(esp - 4), esi, ecx, p24, &eax, &ecx, &edx) \
                                                : (double)trig_cos(g, (uint32_t)(esp - 4), esi, ecx, p24, &eax, &ecx, &edx); \
            memcpy(s + N_ST0 + N_STS * ((top0 - 1u) & 7u), &r_, 8); \
            { const uint16_t sw_ = (uint16_t)(swbase | (((top0 - 1u) & 7u) << 11)); memcpy(s + N_SW, &sw_, 2); } \
            x[0] = r_; break; \
        } \
        for (unsigned i_ = 0; i_ < (d0); i_++) memcpy(s + N_ST0 + N_STS * ((top0 - (d0) + i_) & 7u), &x[i_], 8); \
        { const uint16_t sw_ = (uint16_t)(swbase | (((top0 - (d0)) & 7u) << 11)); memcpy(s + N_SW, &sw_, 2); } \
        wr32(g + esp - 4, (ret)); \
        wr32(s + N_EAX, eax); wr32(s + N_ECX, ecx); wr32(s + N_EDX, edx); wr32(s + N_EBX, ebx); \
        wr32(s + N_EBP, ebp); wr32(s + N_ESI, esi); wr32(s + N_EDI, edi); wr32(s + N_ESP, esp - 4); \
        fn(s, (va), g); MARK(SELF); \
        eax = rd32(s + N_EAX); ecx = rd32(s + N_ECX); edx = rd32(s + N_EDX); ebx = rd32(s + N_EBX); \
        ebp = rd32(s + N_EBP); esi = rd32(s + N_ESI); edi = rd32(s + N_EDI); esp = rd32(s + N_ESP); \
        { uint16_t sw_; memcpy(&sw_, s + N_SW, 2); swbase = sw_ & ~0x7D00u; } \
        for (unsigned i_ = 0; i_ < (d1); i_++) memcpy(&x[i_], s + N_ST0 + N_STS * ((top0 - (d1) + i_) & 7u), 8); \
    } while (0)

/* register-indirect calls: the runtime's dispatcher (lifted function table / COM and import thunks) on the target the
 * register holds, as the translated code's `call reg` does (the return address is already pushed by CALL) */
void *__remill_function_call(void *, uint32_t, void *);
#define ICALL_REG(n, off) \
    static void *sub_feed00##n##0(void *st, uint32_t pc, void *m) { (void)pc; return SA2V_PD_CALL(st, rd32((const u8 *)st + (off)), m); }
ICALL_REG(0, N_EAX) ICALL_REG(1, N_ECX) ICALL_REG(2, N_EDX) ICALL_REG(3, N_EBX)
ICALL_REG(5, N_EBP) ICALL_REG(6, N_ESI) ICALL_REG(7, N_EDI)

/* direct callees (translated, or natives elsewhere) */
gfn sub_42aab0, sub_42ac30, sub_8287c0, sub_426bf0, sub_424ff0, sub_426ba0, sub_85e770, sub_868400, sub_8683b0,
    sub_868310, sub_868280, sub_41fa60, sub_424fb0, sub_77fbd0, sub_41fde0, sub_426e40, sub_427090, sub_42b400, sub_42bed0,
    sub_42bff0, sub_427040, sub_41b1f0, sub_426cc0, sub_7a62f0, sub_7acde0, sub_427470, sub_4274e0, sub_4275b0, sub_427680,
    sub_41bad0, sub_41c9b0, sub_42bdb0, sub_42be10, sub_42c030, sub_42c0a0, sub_42c170, sub_4240a0, sub_7a4b64, sub_7a5da1,
    sub_7a613f, sub_7ab860, sub_85ec90, sub_85eda0, sub_41bc60, sub_41be30, sub_41c070, sub_41c8a0, sub_421030, sub_4210a0,
    sub_421240, sub_422590, sub_4225d0, sub_423920, sub_70a520, sub_7a5974, sub_7a7e65, sub_44a220, sub_44a5b0, sub_44a650,
    sub_44a990, sub_7a89d8, sub_86c060;

uint32_t sa2v_native_logic_calls[32];   /* per-function call counters (debugging; index = generator order) */
#if !defined(__arm__)
/* host census (mech-drawjob s8, 2026-12-10): SA2V_LEAFHIST=FROM:TO (presented frames) = callers (return addresses) of njTranslate 0x427470 and
 * njRotateY 0x4275B0, per frame, printed once ("LEAFHIST" lines) when the window ends */
#include <stdlib.h>
static struct { uint32_t ra; uint64_t n; } lh_t[4][512]; static int lh_on = -1, lh_from, lh_to, lh_done; static uint64_t lh_tot[4], lh_lost;
static void leafhist(int k, uint32_t ra) {
    extern uint32_t sa2v_d3d9_nce_present_count(void) __attribute__((weak));
    if (lh_on < 0) { const char *e = getenv("SA2V_LEAFHIST"); lh_on = e != NULL; if (e) { lh_from = atoi(e); const char *c = strchr(e, ':'); lh_to = c ? atoi(c + 1) : lh_from + 100; } }
    if (!lh_on || lh_done || !sa2v_d3d9_nce_present_count) return;
    const int f = (int)sa2v_d3d9_nce_present_count();
    if (f < lh_from) return;
    if (f > lh_to) {
        lh_done = 1; const double nf = (double)(lh_to - lh_from + 1);
        static const char *nm[4] = { "0x427470", "0x4275B0", "0x427470-slow", "0x4275B0-slow" };
        for (int j = 0; j < 4; j++) {
            fprintf(stderr, "LEAFHIST %s calls/frame %.1f (frames %d..%d)\n", nm[j], lh_tot[j] / nf, lh_from, lh_to);
            for (int r = 0; r < 512; r++) if (lh_t[j][r].n) fprintf(stderr, "LEAFHIST %s ra %08X %.1f\n", nm[j], lh_t[j][r].ra, lh_t[j][r].n / nf);
        }
        if (lh_lost) fprintf(stderr, "LEAFHIST lost %llu\n", (unsigned long long)lh_lost);
        return;
    }
    lh_tot[k]++;
    for (uint32_t h = (ra * 2654435761u) >> 23, i = 0; i < 512; i++, h = (h + 1u) & 511u) {
        if (lh_t[k][h].ra == ra || !lh_t[k][h].n) { lh_t[k][h].ra = ra; lh_t[k][h].n++; return; }
    }
    lh_lost++;
}
#define LEAFHIST(k, s, g) leafhist((k) + (l_fast24(s) ? 0 : 2), rd32((g) + rd32((s) + N_ESP)))
#else
#define LEAFHIST(k, s, g) ((void)0)
#endif

/* ==== generated by tools/x87sem/difftest/logic_native_gen.sh (do not edit below; regenerate) ==== */
#include "sa2v_r24x.h"   /* r24x: fast exact PC24 rounding of the bodies below (tools/r24x/patch.py) */
static inline __attribute__((always_inline)) int body_427470(u8 *s, u8 *g, const uint32_t SELF, const int p24, const int fast) {
    X86C_PROLOGUE
    R24X_ENTER(, r24x_xd, , 0)
        L_427470: COVX(0x427470);
        /* 427470 test eax, eax */
        const uint32_t t0 = (eax & eax);
        /* 427472 je 0x4274d6 */
        if (t0 == 0) {
        fl_z = t0 == 0; fl_s = ((int32_t)t0 < 0);
        goto L_4274d6;
        }
        fl_z = t0 == 0; fl_s = ((int32_t)t0 < 0);
        goto L_427474;
        L_4274d6: COVX(0x4274d6);
        /* 4274d6 ret  */
        esp += 4;
        goto out;
        L_427474: COVX(0x427474);
        /* 427474 fld dword ptr [eax + 0x4] */
        const double t1 = (double)ldf((gp(g, eax) + 0x4));
        /* 427477 fld dword ptr [esp + 0x8] */
        const double t2 = (double)ldf((gp(g, esp) + 0x8));
        /* 42747b fld st(0) */
        /* 42747d fmulp st(2), st */
        const double t3 = RX(t1 * t2);
        /* 42747f fld dword ptr [eax] */
        const double t4 = (double)ldf(gp(g, eax));
        /* 427481 fld dword ptr [esp + 0x4] */
        const double t5 = (double)ldf((gp(g, esp) + 0x4));
        /* 427485 fld st(0) */
        /* 427487 fmulp st(2), st */
        const double t6 = RX(t4 * t5);
        /* 427489 fxch st(3) */
        /* 42748b faddp st(1), st */
        const double t7 = RX(t6 + t3);
        /* 42748d fld dword ptr [eax + 0x8] */
        const double t8 = (double)ldf((gp(g, eax) + 0x8));
        /* 427490 fld dword ptr [esp + 0xc] */
        const double t9 = (double)ldf((gp(g, esp) + 0xc));
        /* 427494 fld st(0) */
        /* 427496 fmulp st(2), st */
        const double t10 = RX(t8 * t9);
        /* 427498 fxch st(2) */
        /* 42749a faddp st(1), st */
        const double t11 = RX(t10 + t7);
        /* 42749c fadd dword ptr [eax + 0xc] */
        const double t12 = RX(t11 + (double)ldf((gp(g, eax) + 0xc)));
        /* 42749f fstp dword ptr [eax + 0xc] */
        XSTF((gp(g, eax) + 0xc), (float)t12);
        /* 4274a2 fld dword ptr [eax + 0x10] */
        const double t13 = (double)ldf((gp(g, eax) + 0x10));
        /* 4274a5 fmul st, st(3) */
        const double t14 = RX(t13 * t5);
        /* 4274a7 fld dword ptr [eax + 0x14] */
        const double t15 = (double)ldf((gp(g, eax) + 0x14));
        /* 4274aa fmul st, st(3) */
        const double t16 = RX(t15 * t2);
        /* 4274ac faddp st(1), st */
        const double t17 = RX(t14 + t16);
        /* 4274ae fld dword ptr [eax + 0x18] */
        const double t18 = (double)ldf((gp(g, eax) + 0x18));
        /* 4274b1 fmul st, st(2) */
        const double t19 = RX(t18 * t9);
        /* 4274b3 faddp st(1), st */
        const double t20 = RX(t17 + t19);
        /* 4274b5 fadd dword ptr [eax + 0x1c] */
        const double t21 = RX(t20 + (double)ldf((gp(g, eax) + 0x1c)));
        /* 4274b8 fstp dword ptr [eax + 0x1c] */
        XSTF((gp(g, eax) + 0x1c), (float)t21);
        /* 4274bb fld dword ptr [eax + 0x20] */
        const double t22 = (double)ldf((gp(g, eax) + 0x20));
        /* 4274be fmulp st(3), st */
        const double t23 = RX(t5 * t22);
        /* 4274c0 fld dword ptr [eax + 0x24] */
        const double t24 = (double)ldf((gp(g, eax) + 0x24));
        /* 4274c3 fmulp st(2), st */
        const double t25 = RX(t2 * t24);
        /* 4274c5 fxch st(2) */
        /* 4274c7 faddp st(1), st */
        const double t26 = RX(t25 + t23);
        /* 4274c9 fld dword ptr [eax + 0x28] */
        const double t27 = (double)ldf((gp(g, eax) + 0x28));
        /* 4274cc fmulp st(2), st */
        const double t28 = RX(t9 * t27);
        /* 4274ce faddp st(1), st */
        const double t29 = RX(t28 + t26);
        /* 4274d0 fadd dword ptr [eax + 0x2c] */
        const double t30 = RX(t29 + (double)ldf((gp(g, eax) + 0x2c)));
        /* 4274d3 fstp dword ptr [eax + 0x2c] */
        XSTF((gp(g, eax) + 0x2c), (float)t30);
        R24X_LOOPCHK();
        goto L_4274d6;
    
out:
    R24X_CHK_OUT();
    X86C_EPILOGUE
    R24X_LEAVE()
}
R24X_CLONES(body_427470)
R24X_LEAN_EXPORT(sa2v_cjn_lean_427470, body_427470, 0x427470U)
/* neon14: direct PC24 float inline helpers for njTranslate/njRotateX/Y/Z (same proven exact math as sa2v_jobtwin.c; eliminates X86C_PROLOGUE/R24X/rep movsd/2x CALL per rotation) */
static inline float l_q(float f) { uint32_t b; memcpy(&b, &f, 4); if ((b & 0x7F800000u) == 0x7F800000u && (b & 0x007FFFFFu)) { b |= 0x00400000u; memcpy(&f, &b, 4); } return f; }
static inline void l_sincos24(const u8 *g, uint32_t ang, float *so, float *co) {
    const uint32_t idx = ((uint32_t)((int32_t)ang >> 4)) & 0xFFFu, q = idx & 0xC00u, fr = ang & 0xFu;
    float sa, ca;
    if (fr == 0u) {
        switch (q) {
        case 0x000: sa =  ldf(g + 0x008ACF88u + 4u * idx); ca =  ldf(g + 0x008ADF88u - 4u * idx); break;
        case 0x400: sa =  ldf(g + 0x008AEF88u - 4u * idx); ca = -ldf(g + 0x008ABF88u + 4u * idx); break;
        case 0x800: sa = -ldf(g + 0x008AAF88u + 4u * idx); ca = -ldf(g + 0x008AFF88u - 4u * idx); break;
        default:    sa = -ldf(g + 0x008B0F88u - 4u * idx); ca =  ldf(g + 0x008A9F88u + 4u * idx); break;
        }
        *so = l_q(sa); *co = l_q(ca);
        return;
    }
    float sb, cb;
    switch (q) {
    case 0x000: sa =  ldf(g + 0x008ACF88u + 4u * idx); sb =  ldf(g + 0x008ACF8Cu + 4u * idx);
                ca =  ldf(g + 0x008ADF88u - 4u * idx); cb =  ldf(g + 0x008ADF84u - 4u * idx); break;
    case 0x400: sa =  ldf(g + 0x008AEF88u - 4u * idx); sb =  ldf(g + 0x008AEF84u - 4u * idx);
                ca = -ldf(g + 0x008ABF88u + 4u * idx); cb = -ldf(g + 0x008ABF8Cu + 4u * idx); break;
    case 0x800: sa = -ldf(g + 0x008AAF88u + 4u * idx); sb = -ldf(g + 0x008AAF8Cu + 4u * idx);
                ca = -ldf(g + 0x008AFF88u - 4u * idx); cb = -ldf(g + 0x008AFF84u - 4u * idx); break;
    default:    sa = -ldf(g + 0x008B0F88u - 4u * idx); sb = -ldf(g + 0x008B0F84u - 4u * idx);
                ca =  ldf(g + 0x008A9F88u + 4u * idx); cb =  ldf(g + 0x008A9F8Cu + 4u * idx); break;
    }
    const float w = (float)fr * 0.0625f;
    *so = l_q((sb - sa) * w + sa);
    *co = l_q((cb - ca) * w + ca);
}
extern int sa2v_fastr24 __attribute__((weak));
static inline int l_fast24(const u8 *s) {
    return &sa2v_fastr24 && (sa2v_fastr24 & 1) && !(sa2v_fastr24 & 2) && (rd16z(s + N_CW) & 0xF00u) == 0u;
}
void *sub_427470(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x427470U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    LEAFHIST(0, s, g);
    if (__builtin_expect(l_fast24(s), 1)) {
        const uint32_t eax = rd32(s + N_EAX), esp = rd32(s + N_ESP);
        if (eax) {
            const float x = ldf(g + esp + 4u), y = ldf(g + esp + 8u), z = ldf(g + esp + 12u);
            float M[12]; memcpy(M, g + eax, 48);
            const float r3  = ((M[1] * y + M[0] * x) + M[2] * z) + M[3];
            const float r7  = ((M[4] * x + M[5] * y) + M[6] * z) + M[7];
            const float r11 = ((M[8] * x + M[9] * y) + M[10] * z) + M[11];
            stf(g + eax + 12u, r3); stf(g + eax + 28u, r7); stf(g + eax + 44u, r11);
        }
        wr32(s + N_ESP, esp + 4u);
        NCOUNT(sa2v_native_logic_calls[0]);
        return memory;
    }
    R24X_WRAP(body_427470);
    NCOUNT(sa2v_native_logic_calls[0]);
    return memory;
}
static inline __attribute__((always_inline)) int body_4274e0(u8 *s, u8 *g, const uint32_t SELF, const int p24, const int fast) {
    X86C_PROLOGUE
    R24X_ENTER(, r24x_xd, , 0)
        L_4274e0: COVX(0x4274e0);
        /* 4274e0 sub esp, 0x38 */
        const uint32_t t0 = (uint32_t)(esp - 0x38u);
        const uint32_t t1 = esp;
        esp = t0;
        /* 4274e3 push ebp */
        const uint32_t t2 = ebp;
        esp -= 4; XW32(gp(g, esp), t2);
        /* 4274e4 mov ebp, dword ptr [esp + 0x40] */
        ebp = rd32((gp(g, esp) + 0x40));
        /* 4274e8 test ebx, ebx */
        const uint32_t t3 = (ebx & ebx);
        /* 4274ea je 0x4275a1 */
        if (t3 == 0) {
        fl_z = t3 == 0; fl_s = ((int32_t)t3 < 0);
        goto L_4275a1;
        }
        fl_z = t3 == 0; fl_s = ((int32_t)t3 < 0);
        goto L_4274f0;
        L_4275a1: COVX(0x4275a1);
        /* 4275a1 pop ebp */
        const uint32_t t4 = rd32(gp(g, esp));
        esp += 4;
        ebp = t4;
        /* 4275a2 add esp, 0x38 */
        const uint32_t t5 = (uint32_t)(esp + 0x38u);
        esp = t5;
        /* 4275a5 ret  */
        esp += 4;
        goto out;
        L_4274f0: COVX(0x4274f0);
        /* 4274f0 test ebp, ebp */
        const uint32_t t6 = (ebp & ebp);
        /* 4274f2 je 0x4275a1 */
        if (t6 == 0) {
        fl_z = t6 == 0; fl_s = ((int32_t)t6 < 0);
        R24X_LOOPCHK();
        goto L_4275a1;
        }
        fl_z = t6 == 0; fl_s = ((int32_t)t6 < 0);
        goto L_4274f8;
        L_4274f8: COVX(0x4274f8);
        /* 4274f8 push esi */
        const uint32_t t7 = esi;
        esp -= 4; XW32(gp(g, esp), t7);
        /* 4274f9 push edi */
        const uint32_t t8 = edi;
        esp -= 4; XW32(gp(g, esp), t8);
        /* 4274fa mov ecx, 0xc */
        ecx = 0xcu;
        /* 4274ff mov esi, ebx */
        esi = ebx;
        /* 427501 lea edi, [esp + 0x14] */
        edi = (uint32_t)(esp + 0x14u);
        /* 427505 rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { R24X_LOOPCHK(); XW32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 427507 mov ecx, ebp */
        ecx = ebp;
        /* 427509 call 0x42aab0 */
        R24X_LOGS(s + N_ST0 + N_STS * ((top0 - 1u) & 7u), 8); R24X_LOGS(s + N_SW, 2);
        CALL(sub_42aab0, 0x42aab0u, 0x42750eu, 0, 1);
        /* 42750e mov ecx, ebp */
        ecx = ebp;
        /* 427510 fstp dword ptr [esp + 0x10] */
        XSTF((gp(g, esp) + 0x10), (float)x[0]);
        /* 427514 call 0x42ac30 */
        R24X_LOGS(s + N_ST0 + N_STS * ((top0 - 1u) & 7u), 8); R24X_LOGS(s + N_SW, 2);
        CALL(sub_42ac30, 0x42ac30u, 0x427519u, 0, 1);
        /* 427519 fstp dword ptr [esp + 0xc] */
        XSTF((gp(g, esp) + 0xc), (float)x[0]);
        /* 42751d pop edi */
        const uint32_t t9 = rd32(gp(g, esp));
        esp += 4;
        edi = t9;
        /* 42751e fld dword ptr [esp + 0x14] */
        const double t10 = (double)ldf((gp(g, esp) + 0x14));
        /* 427522 pop esi */
        const uint32_t t11 = rd32(gp(g, esp));
        esp += 4;
        esi = t11;
        /* 427523 fld st(0) */
        /* 427525 fld dword ptr [esp + 0x4] */
        const double t12 = (double)ldf((gp(g, esp) + 0x4));
        /* 427529 fld st(0) */
        /* 42752b fmulp st(2), st */
        const double t13 = RX(t10 * t12);
        /* 42752d fld dword ptr [esp + 0x14] */
        const double t14 = (double)ldf((gp(g, esp) + 0x14));
        /* 427531 fld st(0) */
        /* 427533 fld dword ptr [esp + 0x8] */
        const double t15 = (double)ldf((gp(g, esp) + 0x8));
        /* 427537 fld st(0) */
        /* 427539 fmulp st(2), st */
        const double t16 = RX(t14 * t15);
        /* 42753b fxch st(4) */
        /* 42753d faddp st(1), st */
        const double t17 = RX(t16 + t13);
        /* 42753f fstp dword ptr [ebx + 0x4] */
        XSTF((gp(g, ebx) + 0x4), (float)t17);
        /* 427542 fld st(2) */
        /* 427544 fchs  */
        const double t18 = -t15;
        /* 427546 fstp dword ptr [esp + 0x8] */
        XSTF((gp(g, esp) + 0x8), (float)t18);
        /* 42754a fld dword ptr [esp + 0x8] */
        const double t19 = (double)ldf((gp(g, esp) + 0x8));
        /* 42754e fld st(0) */
        /* 427550 fmulp st(5), st */
        const double t20 = RX(t10 * t19);
        /* 427552 fld st(2) */
        /* 427554 fmulp st(2), st */
        const double t21 = RX(t14 * t12);
        /* 427556 fxch st(4) */
        /* 427558 faddp st(1), st */
        const double t22 = RX(t21 + t20);
        /* 42755a fstp dword ptr [ebx + 0x8] */
        XSTF((gp(g, ebx) + 0x8), (float)t22);
        /* 42755d fld dword ptr [esp + 0x20] */
        const double t23 = (double)ldf((gp(g, esp) + 0x20));
        /* 427561 fld st(0) */
        /* 427563 fmul st, st(2) */
        const double t24 = RX(t23 * t12);
        /* 427565 fld dword ptr [esp + 0x24] */
        const double t25 = (double)ldf((gp(g, esp) + 0x24));
        /* 427569 fld st(0) */
        /* 42756b fmul st, st(5) */
        const double t26 = RX(t25 * t15);
        /* 42756d faddp st(2), st */
        const double t27 = RX(t24 + t26);
        /* 42756f fxch st(1) */
        /* 427571 fstp dword ptr [ebx + 0x14] */
        XSTF((gp(g, ebx) + 0x14), (float)t27);
        /* 427574 fld st(4) */
        /* 427576 fmulp st(2), st */
        const double t28 = RX(t23 * t19);
        /* 427578 fmul st, st(2) */
        const double t29 = RX(t25 * t12);
        /* 42757a faddp st(1), st */
        const double t30 = RX(t28 + t29);
        /* 42757c fstp dword ptr [ebx + 0x18] */
        XSTF((gp(g, ebx) + 0x18), (float)t30);
        /* 42757f fld dword ptr [esp + 0x30] */
        const double t31 = (double)ldf((gp(g, esp) + 0x30));
        /* 427583 fld st(0) */
        /* 427585 fmul st, st(2) */
        const double t32 = RX(t31 * t12);
        /* 427587 fld dword ptr [esp + 0x34] */
        const double t33 = (double)ldf((gp(g, esp) + 0x34));
        /* 42758b fld st(0) */
        /* 42758d fmulp st(5), st */
        const double t34 = RX(t15 * t33);
        /* 42758f fxch st(1) */
        /* 427591 faddp st(4), st */
        const double t35 = RX(t34 + t32);
        /* 427593 fxch st(3) */
        /* 427595 fstp dword ptr [ebx + 0x24] */
        XSTF((gp(g, ebx) + 0x24), (float)t35);
        /* 427598 fmulp st(3), st */
        const double t36 = RX(t19 * t31);
        /* 42759a fmulp st(1), st */
        const double t37 = RX(t33 * t12);
        /* 42759c faddp st(1), st */
        const double t38 = RX(t36 + t37);
        /* 42759e fstp dword ptr [ebx + 0x28] */
        XSTF((gp(g, ebx) + 0x28), (float)t38);
        R24X_LOOPCHK();
        goto L_4275a1;
    
out:
    R24X_CHK_OUT();
    X86C_EPILOGUE
    R24X_LEAVE()
}
R24X_CLONES(body_4274e0)
R24X_LEAN_EXPORT(sa2v_cjn_lean_4274e0, body_4274e0, 0x4274E0U)
void *sub_4274e0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x4274E0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (__builtin_expect(l_fast24(s), 1)) {
        const uint32_t ebx = rd32(s + N_EBX), esp = rd32(s + N_ESP);
        if (ebx) {
            const uint32_t ang = rd32(g + esp + 4u);
            if (ang) {
                float sn, cs, M[12]; l_sincos24(g, ang, &sn, &cs); const float ns = -sn;
                memcpy(M, g + ebx, 48);
                const float m1  = M[2]  * sn + M[1]  * cs, m2  = M[2]  * cs + M[1]  * ns;
                const float m5  = M[6]  * sn + M[5]  * cs, m6  = M[6]  * cs + M[5]  * ns;
                const float m9  = M[10] * sn + M[9]  * cs, m10 = M[10] * cs + M[9]  * ns;
                stf(g + ebx + 4u, m1);  stf(g + ebx + 8u, m2);
                stf(g + ebx + 20u, m5); stf(g + ebx + 24u, m6);
                stf(g + ebx + 36u, m9); stf(g + ebx + 40u, m10);
            }
        }
        wr32(s + N_ESP, esp + 4u);
        NCOUNT(sa2v_native_logic_calls[1]);
        return memory;
    }
    R24X_WRAP(body_4274e0);
    NCOUNT(sa2v_native_logic_calls[1]);
    return memory;
}
static inline __attribute__((always_inline)) int body_4275b0(u8 *s, u8 *g, const uint32_t SELF, const int p24, const int fast) {
    X86C_PROLOGUE
    R24X_ENTER(, r24x_xd, , 0)
        L_4275b0: COVX(0x4275b0);
        /* 4275b0 sub esp, 0x38 */
        const uint32_t t0 = (uint32_t)(esp - 0x38u);
        const uint32_t t1 = esp;
        esp = t0;
        /* 4275b3 push ebp */
        const uint32_t t2 = ebp;
        esp -= 4; XW32(gp(g, esp), t2);
        /* 4275b4 mov ebp, dword ptr [esp + 0x40] */
        ebp = rd32((gp(g, esp) + 0x40));
        /* 4275b8 test ebx, ebx */
        const uint32_t t3 = (ebx & ebx);
        /* 4275ba je 0x42766e */
        if (t3 == 0) {
        fl_z = t3 == 0; fl_s = ((int32_t)t3 < 0);
        goto L_42766e;
        }
        fl_z = t3 == 0; fl_s = ((int32_t)t3 < 0);
        goto L_4275c0;
        L_42766e: COVX(0x42766e);
        /* 42766e pop ebp */
        const uint32_t t4 = rd32(gp(g, esp));
        esp += 4;
        ebp = t4;
        /* 42766f add esp, 0x38 */
        const uint32_t t5 = (uint32_t)(esp + 0x38u);
        esp = t5;
        /* 427672 ret  */
        esp += 4;
        goto out;
        L_4275c0: COVX(0x4275c0);
        /* 4275c0 test ebp, ebp */
        const uint32_t t6 = (ebp & ebp);
        /* 4275c2 je 0x42766e */
        if (t6 == 0) {
        fl_z = t6 == 0; fl_s = ((int32_t)t6 < 0);
        R24X_LOOPCHK();
        goto L_42766e;
        }
        fl_z = t6 == 0; fl_s = ((int32_t)t6 < 0);
        goto L_4275c8;
        L_4275c8: COVX(0x4275c8);
        /* 4275c8 push esi */
        const uint32_t t7 = esi;
        esp -= 4; XW32(gp(g, esp), t7);
        /* 4275c9 push edi */
        const uint32_t t8 = edi;
        esp -= 4; XW32(gp(g, esp), t8);
        /* 4275ca mov ecx, 0xc */
        ecx = 0xcu;
        /* 4275cf mov esi, ebx */
        esi = ebx;
        /* 4275d1 lea edi, [esp + 0x14] */
        edi = (uint32_t)(esp + 0x14u);
        /* 4275d5 rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { R24X_LOOPCHK(); XW32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 4275d7 mov ecx, ebp */
        ecx = ebp;
        /* 4275d9 call 0x42aab0 */
        R24X_LOGS(s + N_ST0 + N_STS * ((top0 - 1u) & 7u), 8); R24X_LOGS(s + N_SW, 2);
        CALL(sub_42aab0, 0x42aab0u, 0x4275deu, 0, 1);
        /* 4275de mov ecx, ebp */
        ecx = ebp;
        /* 4275e0 fstp dword ptr [esp + 0xc] */
        XSTF((gp(g, esp) + 0xc), (float)x[0]);
        /* 4275e4 call 0x42ac30 */
        R24X_LOGS(s + N_ST0 + N_STS * ((top0 - 1u) & 7u), 8); R24X_LOGS(s + N_SW, 2);
        CALL(sub_42ac30, 0x42ac30u, 0x4275e9u, 0, 1);
        /* 4275e9 fstp dword ptr [esp + 0x10] */
        XSTF((gp(g, esp) + 0x10), (float)x[0]);
        /* 4275ed pop edi */
        const uint32_t t9 = rd32(gp(g, esp));
        esp += 4;
        edi = t9;
        /* 4275ee fld dword ptr [esp + 0x8] */
        const double t10 = (double)ldf((gp(g, esp) + 0x8));
        /* 4275f2 pop esi */
        const uint32_t t11 = rd32(gp(g, esp));
        esp += 4;
        esi = t11;
        /* 4275f3 fld st(0) */
        /* 4275f5 fchs  */
        const double t12 = -t10;
        /* 4275f7 fstp dword ptr [esp + 0x4] */
        XSTF((gp(g, esp) + 0x4), (float)t12);
        /* 4275fb fld dword ptr [esp + 0x4] */
        const double t13 = (double)ldf((gp(g, esp) + 0x4));
        /* 4275ff fld st(0) */
        /* 427601 fld dword ptr [esp + 0x14] */
        const double t14 = (double)ldf((gp(g, esp) + 0x14));
        /* 427605 fld st(0) */
        /* 427607 fmulp st(2), st */
        const double t15 = RX(t13 * t14);
        /* 427609 fld dword ptr [esp + 0xc] */
        const double t16 = (double)ldf((gp(g, esp) + 0xc));
        /* 42760d fld st(0) */
        /* 42760f fld dword ptr [esp + 0x8] */
        const double t17 = (double)ldf((gp(g, esp) + 0x8));
        /* 427613 fld st(0) */
        /* 427615 fmulp st(2), st */
        const double t18 = RX(t16 * t17);
        /* 427617 fxch st(4) */
        /* 427619 faddp st(1), st */
        const double t19 = RX(t18 + t15);
        /* 42761b fstp dword ptr [ebx] */
        XSTF(gp(g, ebx), (float)t19);
        /* 42761d fld st(2) */
        /* 42761f fmulp st(2), st */
        const double t20 = RX(t14 * t17);
        /* 427621 fmul st, st(4) */
        const double t21 = RX(t16 * t10);
        /* 427623 faddp st(1), st */
        const double t22 = RX(t20 + t21);
        /* 427625 fstp dword ptr [ebx + 0x8] */
        XSTF((gp(g, ebx) + 0x8), (float)t22);
        /* 427628 fld st(1) */
        /* 42762a fld dword ptr [esp + 0x24] */
        const double t23 = (double)ldf((gp(g, esp) + 0x24));
        /* 42762e fld st(0) */
        /* 427630 fmulp st(2), st */
        const double t24 = RX(t13 * t23);
        /* 427632 fld dword ptr [esp + 0x1c] */
        const double t25 = (double)ldf((gp(g, esp) + 0x1c));
        /* 427636 fld st(0) */
        /* 427638 fmul st, st(4) */
        const double t26 = RX(t25 * t17);
        /* 42763a faddp st(3), st */
        const double t27 = RX(t24 + t26);
        /* 42763c fxch st(2) */
        /* 42763e fstp dword ptr [ebx + 0x10] */
        XSTF((gp(g, ebx) + 0x10), (float)t27);
        /* 427641 fmul st, st(2) */
        const double t28 = RX(t23 * t17);
        /* 427643 fld st(4) */
        /* 427645 fmulp st(2), st */
        const double t29 = RX(t25 * t10);
        /* 427647 faddp st(1), st */
        const double t30 = RX(t29 + t28);
        /* 427649 fstp dword ptr [ebx + 0x18] */
        XSTF((gp(g, ebx) + 0x18), (float)t30);
        /* 42764c fld dword ptr [esp + 0x34] */
        const double t31 = (double)ldf((gp(g, esp) + 0x34));
        /* 427650 fld st(0) */
        /* 427652 fmulp st(3), st */
        const double t32 = RX(t13 * t31);
        /* 427654 fld dword ptr [esp + 0x2c] */
        const double t33 = (double)ldf((gp(g, esp) + 0x2c));
        /* 427658 fld st(0) */
        /* 42765a fmul st, st(3) */
        const double t34 = RX(t33 * t17);
        /* 42765c faddp st(4), st */
        const double t35 = RX(t32 + t34);
        /* 42765e fxch st(3) */
        /* 427660 fstp dword ptr [ebx + 0x20] */
        XSTF((gp(g, ebx) + 0x20), (float)t35);
        /* 427663 fmulp st(1), st */
        const double t36 = RX(t17 * t31);
        /* 427665 fxch st(1) */
        /* 427667 fmulp st(2), st */
        const double t37 = RX(t10 * t33);
        /* 427669 faddp st(1), st */
        const double t38 = RX(t37 + t36);
        /* 42766b fstp dword ptr [ebx + 0x28] */
        XSTF((gp(g, ebx) + 0x28), (float)t38);
        R24X_LOOPCHK();
        goto L_42766e;
    
out:
    R24X_CHK_OUT();
    X86C_EPILOGUE
    R24X_LEAVE()
}
R24X_CLONES(body_4275b0)
R24X_LEAN_EXPORT(sa2v_cjn_lean_4275b0, body_4275b0, 0x4275B0U)
void *sub_4275b0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x4275B0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    LEAFHIST(1, s, g);
    if (__builtin_expect(l_fast24(s), 1)) {
        const uint32_t ebx = rd32(s + N_EBX), esp = rd32(s + N_ESP);
        if (ebx) {
            const uint32_t ang = rd32(g + esp + 4u);
            if (ang) {
                float sn, cs, M[12]; l_sincos24(g, ang, &sn, &cs); const float ns = -sn;
                memcpy(M, g + ebx, 48);
                const float m0  = M[0] * cs + ns * M[2],  m2  = M[2]  * cs + M[0] * sn;
                const float m4  = ns * M[6] + M[4] * cs,  m6  = M[4]  * sn + M[6] * cs;
                const float m8  = ns * M[10] + M[8] * cs, m10 = sn * M[8] + cs * M[10];
                stf(g + ebx + 0u, m0);  stf(g + ebx + 8u, m2);
                stf(g + ebx + 16u, m4); stf(g + ebx + 24u, m6);
                stf(g + ebx + 32u, m8); stf(g + ebx + 40u, m10);
            }
        }
        wr32(s + N_ESP, esp + 4u);
        NCOUNT(sa2v_native_logic_calls[2]);
        return memory;
    }
    R24X_WRAP(body_4275b0);
    NCOUNT(sa2v_native_logic_calls[2]);
    return memory;
}
static inline __attribute__((always_inline)) void body_426bf0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_426bf0: COVX(0x426bf0);
        /* 426bf0 test ecx, ecx */
        const uint32_t t0 = (ecx & ecx);
        /* 426bf2 je 0x426c4e */
        if (t0 == 0) {
        fl_z = t0 == 0; fl_s = ((int32_t)t0 < 0);
        goto L_426c4e;
        }
        fl_z = t0 == 0; fl_s = ((int32_t)t0 < 0);
        goto L_426bf4;
        L_426c4e: COVX(0x426c4e);
        /* 426c4e ret  */
        esp += 4;
        goto out;
        L_426bf4: COVX(0x426bf4);
        /* 426bf4 fld dword ptr [ecx] */
        const double t1 = (double)ldf(gp(g, ecx));
        /* 426bf6 fstp dword ptr [eax] */
        stf(gp(g, eax), (float)t1);
        /* 426bf8 fld dword ptr [ecx + 0x4] */
        const double t2 = (double)ldf((gp(g, ecx) + 0x4));
        /* 426bfb fstp dword ptr [eax + 0x10] */
        stf((gp(g, eax) + 0x10), (float)t2);
        /* 426bfe fld dword ptr [ecx + 0x8] */
        const double t3 = (double)ldf((gp(g, ecx) + 0x8));
        /* 426c01 fstp dword ptr [eax + 0x20] */
        stf((gp(g, eax) + 0x20), (float)t3);
        /* 426c04 fld dword ptr [ecx + 0xc] */
        const double t4 = (double)ldf((gp(g, ecx) + 0xc));
        /* 426c07 fstp dword ptr [eax + 0x30] */
        stf((gp(g, eax) + 0x30), (float)t4);
        /* 426c0a fld dword ptr [ecx + 0x10] */
        const double t5 = (double)ldf((gp(g, ecx) + 0x10));
        /* 426c0d fstp dword ptr [eax + 0x4] */
        stf((gp(g, eax) + 0x4), (float)t5);
        /* 426c10 fld dword ptr [ecx + 0x14] */
        const double t6 = (double)ldf((gp(g, ecx) + 0x14));
        /* 426c13 fstp dword ptr [eax + 0x14] */
        stf((gp(g, eax) + 0x14), (float)t6);
        /* 426c16 fld dword ptr [ecx + 0x18] */
        const double t7 = (double)ldf((gp(g, ecx) + 0x18));
        /* 426c19 fstp dword ptr [eax + 0x24] */
        stf((gp(g, eax) + 0x24), (float)t7);
        /* 426c1c fld dword ptr [ecx + 0x1c] */
        const double t8 = (double)ldf((gp(g, ecx) + 0x1c));
        /* 426c1f fstp dword ptr [eax + 0x34] */
        stf((gp(g, eax) + 0x34), (float)t8);
        /* 426c22 fld dword ptr [ecx + 0x20] */
        const double t9 = (double)ldf((gp(g, ecx) + 0x20));
        /* 426c25 fstp dword ptr [eax + 0x8] */
        stf((gp(g, eax) + 0x8), (float)t9);
        /* 426c28 fld dword ptr [ecx + 0x24] */
        const double t10 = (double)ldf((gp(g, ecx) + 0x24));
        /* 426c2b fstp dword ptr [eax + 0x18] */
        stf((gp(g, eax) + 0x18), (float)t10);
        /* 426c2e fld dword ptr [ecx + 0x28] */
        const double t11 = (double)ldf((gp(g, ecx) + 0x28));
        /* 426c31 fstp dword ptr [eax + 0x28] */
        stf((gp(g, eax) + 0x28), (float)t11);
        /* 426c34 fld dword ptr [ecx + 0x2c] */
        const double t12 = (double)ldf((gp(g, ecx) + 0x2c));
        /* 426c37 fstp dword ptr [eax + 0x38] */
        stf((gp(g, eax) + 0x38), (float)t12);
        /* 426c3a fld dword ptr [0x8af004] */
        const double t13 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 426c40 fst dword ptr [eax + 0xc] */
        stf((gp(g, eax) + 0xc), (float)t13);
        /* 426c43 fst dword ptr [eax + 0x1c] */
        stf((gp(g, eax) + 0x1c), (float)t13);
        /* 426c46 fstp dword ptr [eax + 0x2c] */
        stf((gp(g, eax) + 0x2c), (float)t13);
        /* 426c49 fld1  */
        /* 426c4b fstp dword ptr [eax + 0x3c] */
        stf((gp(g, eax) + 0x3c), (float)1.0);
        goto L_426c4e;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_426bf0_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_426bf0(s, g, SELF, 0); }
void *sub_426bf0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x426BF0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (__builtin_expect(pc24(s), 1)) body_426bf0(s, g, SELF, 1); else body_426bf0_pc53(s, g, SELF);
    NCOUNT(sa2v_native_logic_calls[3]);
    return memory;
}
static inline __attribute__((always_inline)) int body_427680(u8 *s, u8 *g, const uint32_t SELF, const int p24, const int fast) {
    X86C_PROLOGUE
    R24X_ENTER(, r24x_xd, , 0)
        L_427680: COVX(0x427680);
        /* 427680 sub esp, 0x38 */
        const uint32_t t0 = (uint32_t)(esp - 0x38u);
        const uint32_t t1 = esp;
        esp = t0;
        /* 427683 push ebp */
        const uint32_t t2 = ebp;
        esp -= 4; XW32(gp(g, esp), t2);
        /* 427684 mov ebp, dword ptr [esp + 0x40] */
        ebp = rd32((gp(g, esp) + 0x40));
        /* 427688 test ebx, ebx */
        const uint32_t t3 = (ebx & ebx);
        /* 42768a je 0x427740 */
        if (t3 == 0) {
        fl_z = t3 == 0; fl_s = ((int32_t)t3 < 0);
        goto L_427740;
        }
        fl_z = t3 == 0; fl_s = ((int32_t)t3 < 0);
        goto L_427690;
        L_427740: COVX(0x427740);
        /* 427740 pop ebp */
        const uint32_t t4 = rd32(gp(g, esp));
        esp += 4;
        ebp = t4;
        /* 427741 add esp, 0x38 */
        const uint32_t t5 = (uint32_t)(esp + 0x38u);
        esp = t5;
        /* 427744 ret  */
        esp += 4;
        goto out;
        L_427690: COVX(0x427690);
        /* 427690 test ebp, ebp */
        const uint32_t t6 = (ebp & ebp);
        /* 427692 je 0x427740 */
        if (t6 == 0) {
        fl_z = t6 == 0; fl_s = ((int32_t)t6 < 0);
        R24X_LOOPCHK();
        goto L_427740;
        }
        fl_z = t6 == 0; fl_s = ((int32_t)t6 < 0);
        goto L_427698;
        L_427698: COVX(0x427698);
        /* 427698 push esi */
        const uint32_t t7 = esi;
        esp -= 4; XW32(gp(g, esp), t7);
        /* 427699 push edi */
        const uint32_t t8 = edi;
        esp -= 4; XW32(gp(g, esp), t8);
        /* 42769a mov ecx, 0xc */
        ecx = 0xcu;
        /* 42769f mov esi, ebx */
        esi = ebx;
        /* 4276a1 lea edi, [esp + 0x14] */
        edi = (uint32_t)(esp + 0x14u);
        /* 4276a5 rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { R24X_LOOPCHK(); XW32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 4276a7 mov ecx, ebp */
        ecx = ebp;
        /* 4276a9 call 0x42aab0 */
        R24X_LOGS(s + N_ST0 + N_STS * ((top0 - 1u) & 7u), 8); R24X_LOGS(s + N_SW, 2);
        CALL(sub_42aab0, 0x42aab0u, 0x4276aeu, 0, 1);
        /* 4276ae mov ecx, ebp */
        ecx = ebp;
        /* 4276b0 fstp dword ptr [esp + 0x10] */
        XSTF((gp(g, esp) + 0x10), (float)x[0]);
        /* 4276b4 call 0x42ac30 */
        R24X_LOGS(s + N_ST0 + N_STS * ((top0 - 1u) & 7u), 8); R24X_LOGS(s + N_SW, 2);
        CALL(sub_42ac30, 0x42ac30u, 0x4276b9u, 0, 1);
        /* 4276b9 fstp dword ptr [esp + 0xc] */
        XSTF((gp(g, esp) + 0xc), (float)x[0]);
        /* 4276bd pop edi */
        const uint32_t t9 = rd32(gp(g, esp));
        esp += 4;
        edi = t9;
        /* 4276be fld dword ptr [esp + 0x10] */
        const double t10 = (double)ldf((gp(g, esp) + 0x10));
        /* 4276c2 pop esi */
        const uint32_t t11 = rd32(gp(g, esp));
        esp += 4;
        esi = t11;
        /* 4276c3 fld st(0) */
        /* 4276c5 fld dword ptr [esp + 0x4] */
        const double t12 = (double)ldf((gp(g, esp) + 0x4));
        /* 4276c9 fld st(0) */
        /* 4276cb fmulp st(2), st */
        const double t13 = RX(t10 * t12);
        /* 4276cd fld dword ptr [esp + 0x10] */
        const double t14 = (double)ldf((gp(g, esp) + 0x10));
        /* 4276d1 fld st(0) */
        /* 4276d3 fld dword ptr [esp + 0x8] */
        const double t15 = (double)ldf((gp(g, esp) + 0x8));
        /* 4276d7 fld st(0) */
        /* 4276d9 fmulp st(2), st */
        const double t16 = RX(t14 * t15);
        /* 4276db fxch st(4) */
        /* 4276dd faddp st(1), st */
        const double t17 = RX(t16 + t13);
        /* 4276df fstp dword ptr [ebx] */
        XSTF(gp(g, ebx), (float)t17);
        /* 4276e1 fld st(2) */
        /* 4276e3 fchs  */
        const double t18 = -t15;
        /* 4276e5 fstp dword ptr [esp + 0x8] */
        XSTF((gp(g, esp) + 0x8), (float)t18);
        /* 4276e9 fld dword ptr [esp + 0x8] */
        const double t19 = (double)ldf((gp(g, esp) + 0x8));
        /* 4276ed fld st(0) */
        /* 4276ef fmulp st(5), st */
        const double t20 = RX(t10 * t19);
        /* 4276f1 fld st(2) */
        /* 4276f3 fmulp st(2), st */
        const double t21 = RX(t14 * t12);
        /* 4276f5 fxch st(4) */
        /* 4276f7 faddp st(1), st */
        const double t22 = RX(t21 + t20);
        /* 4276f9 fstp dword ptr [ebx + 0x4] */
        XSTF((gp(g, ebx) + 0x4), (float)t22);
        /* 4276fc fld dword ptr [esp + 0x1c] */
        const double t23 = (double)ldf((gp(g, esp) + 0x1c));
        /* 427700 fld st(0) */
        /* 427702 fmul st, st(2) */
        const double t24 = RX(t23 * t12);
        /* 427704 fld dword ptr [esp + 0x20] */
        const double t25 = (double)ldf((gp(g, esp) + 0x20));
        /* 427708 fld st(0) */
        /* 42770a fmul st, st(5) */
        const double t26 = RX(t25 * t15);
        /* 42770c faddp st(2), st */
        const double t27 = RX(t24 + t26);
        /* 42770e fxch st(1) */
        /* 427710 fstp dword ptr [ebx + 0x10] */
        XSTF((gp(g, ebx) + 0x10), (float)t27);
        /* 427713 fld st(4) */
        /* 427715 fmulp st(2), st */
        const double t28 = RX(t23 * t19);
        /* 427717 fmul st, st(2) */
        const double t29 = RX(t25 * t12);
        /* 427719 faddp st(1), st */
        const double t30 = RX(t28 + t29);
        /* 42771b fstp dword ptr [ebx + 0x14] */
        XSTF((gp(g, ebx) + 0x14), (float)t30);
        /* 42771e fld dword ptr [esp + 0x2c] */
        const double t31 = (double)ldf((gp(g, esp) + 0x2c));
        /* 427722 fld st(0) */
        /* 427724 fmul st, st(2) */
        const double t32 = RX(t31 * t12);
        /* 427726 fld dword ptr [esp + 0x30] */
        const double t33 = (double)ldf((gp(g, esp) + 0x30));
        /* 42772a fld st(0) */
        /* 42772c fmulp st(5), st */
        const double t34 = RX(t15 * t33);
        /* 42772e fxch st(1) */
        /* 427730 faddp st(4), st */
        const double t35 = RX(t34 + t32);
        /* 427732 fxch st(3) */
        /* 427734 fstp dword ptr [ebx + 0x20] */
        XSTF((gp(g, ebx) + 0x20), (float)t35);
        /* 427737 fmulp st(3), st */
        const double t36 = RX(t19 * t31);
        /* 427739 fmulp st(1), st */
        const double t37 = RX(t33 * t12);
        /* 42773b faddp st(1), st */
        const double t38 = RX(t36 + t37);
        /* 42773d fstp dword ptr [ebx + 0x24] */
        XSTF((gp(g, ebx) + 0x24), (float)t38);
        R24X_LOOPCHK();
        goto L_427740;
    
out:
    R24X_CHK_OUT();
    X86C_EPILOGUE
    R24X_LEAVE()
}
R24X_CLONES(body_427680)
R24X_LEAN_EXPORT(sa2v_cjn_lean_427680, body_427680, 0x427680U)
void *sub_427680(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x427680U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (__builtin_expect(l_fast24(s), 1)) {
        const uint32_t ebx = rd32(s + N_EBX), esp = rd32(s + N_ESP);
        if (ebx) {
            const uint32_t ang = rd32(g + esp + 4u);
            if (ang) {
                float sn, cs, M[12]; l_sincos24(g, ang, &sn, &cs); const float ns = -sn;
                memcpy(M, g + ebx, 48);
                const float m0 = M[1] * sn + M[0] * cs, m1 = M[1] * cs + M[0] * ns;
                const float m4 = M[5] * sn + M[4] * cs, m5 = M[5] * cs + M[4] * ns;
                const float m8 = M[9] * sn + M[8] * cs, m9 = M[9] * cs + M[8] * ns;
                stf(g + ebx + 0u, m0);  stf(g + ebx + 4u, m1);
                stf(g + ebx + 16u, m4); stf(g + ebx + 20u, m5);
                stf(g + ebx + 32u, m8); stf(g + ebx + 36u, m9);
            }
        }
        wr32(s + N_ESP, esp + 4u);
        NCOUNT(sa2v_native_logic_calls[4]);
        return memory;
    }
    R24X_WRAP(body_427680);
    NCOUNT(sa2v_native_logic_calls[4]);
    return memory;
}
static inline __attribute__((always_inline)) void body_427040(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_427040: COVX(0x427040);
        /* 427040 push ebp */
        const uint32_t t0 = ebp;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 427041 mov ebp, esp */
        ebp = esp;
        /* 427043 and esp, -0x8 */
        const uint32_t t1 = (uint32_t)(esp & 0xfffffff8u);
        esp = t1;
        /* 427046 sub esp, 0x84 */
        const uint32_t t2 = (uint32_t)(esp - 0x84u);
        const uint32_t t3 = esp;
        esp = t2;
        /* 42704c push ebx */
        const uint32_t t4 = ebx;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 42704d push esi */
        const uint32_t t5 = esi;
        esp -= 4; wr32(gp(g, esp), t5);
        /* 42704e push edi */
        const uint32_t t6 = edi;
        esp -= 4; wr32(gp(g, esp), t6);
        /* 42704f lea eax, [esp + 0x10] */
        eax = (uint32_t)(esp + 0x10u);
        /* 427053 call 0x426bf0 */
        CALL(sub_426bf0, 0x426bf0u, 0x427058u, 0, 0);
        /* 427058 lea ebx, [esp + 0x50] */
        ebx = (uint32_t)(esp + 0x50u);
        /* 42705c mov ecx, eax */
        ecx = eax;
        /* 42705e call 0x424ff0 */
        CALL(sub_424ff0, 0x424ff0u, 0x427063u, 0, 0);
        /* 427063 mov eax, dword ptr [ebp + 0x8] */
        eax = rd32((gp(g, ebp) + 0x8));
        /* 427066 mov ecx, 0x10 */
        ecx = 0x10u;
        /* 42706b mov esi, ebx */
        esi = ebx;
        /* 42706d lea edi, [esp + 0x10] */
        edi = (uint32_t)(esp + 0x10u);
        /* 427071 rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 427073 lea ecx, [esp + 0x10] */
        ecx = (uint32_t)(esp + 0x10u);
        /* 427077 call 0x426ba0 */
        CALL(sub_426ba0, 0x426ba0u, 0x42707cu, 0, 0);
        /* 42707c pop edi */
        const uint32_t t7 = rd32(gp(g, esp));
        esp += 4;
        edi = t7;
        /* 42707d pop esi */
        const uint32_t t8 = rd32(gp(g, esp));
        esp += 4;
        esi = t8;
        /* 42707e mov eax, 0x1 */
        eax = 0x1u;
        /* 427083 pop ebx */
        const uint32_t t9 = rd32(gp(g, esp));
        esp += 4;
        ebx = t9;
        /* 427084 mov esp, ebp */
        esp = ebp;
        /* 427086 pop ebp */
        const uint32_t t10 = rd32(gp(g, esp));
        esp += 4;
        ebp = t10;
        /* 427087 ret  */
        esp += 4;
        goto out;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_427040_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_427040(s, g, SELF, 0); }
void *sub_427040(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x427040U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (__builtin_expect(pc24(s), 1)) body_427040(s, g, SELF, 1); else body_427040_pc53(s, g, SELF);
    NCOUNT(sa2v_native_logic_calls[5]);
    return memory;
}
static inline __attribute__((always_inline)) void body_868280(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_868280: COVX(0x868280);
        /* 868280 sub esp, 0x1c */
        const uint32_t t0 = (uint32_t)(esp - 0x1cu);
        const uint32_t t1 = esp;
        esp = t0;
        /* 868283 cmp byte ptr [edi + 0x374], 0x0 */
        const uint32_t t2 = (uint32_t)g[(uint32_t)(edi + 0x374u)];
        const uint32_t t3 = 0x0u;
        /* 86828a push ebp */
        const uint32_t t4 = ebp;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 86828b mov ebp, dword ptr [esp + 0x24] */
        ebp = rd32((gp(g, esp) + 0x24));
        /* 86828f je 0x8682a5 */
        if ((uint8_t)t2 == (uint8_t)t3) {
        fl_z = (uint8_t)t2 == (uint8_t)t3; fl_s = ((int8_t)(uint8_t)(t2 - t3) < 0);
        goto L_8682a5;
        }
        fl_z = (uint8_t)t2 == (uint8_t)t3; fl_s = ((int8_t)(uint8_t)(t2 - t3) < 0);
        goto L_868291;
        L_8682a5: COVX(0x8682a5);
        /* 8682a5 mov eax, dword ptr [edi + 0x38] */
        eax = rd32((gp(g, edi) + 0x38));
        /* 8682a8 mov ecx, dword ptr [eax] */
        ecx = rd32(gp(g, eax));
        /* 8682aa push ebx */
        const uint32_t t5 = ebx;
        esp -= 4; wr32(gp(g, esp), t5);
        /* 8682ab mov dword ptr [esp + 0x8], 0x6 */
        wr32((gp(g, esp) + 0x8), 0x6u);
        /* 8682b3 mov dword ptr [esp + 0xc], 0x5 */
        wr32((gp(g, esp) + 0xc), 0x5u);
        /* 8682bb mov dword ptr [esp + 0x10], 0x7 */
        wr32((gp(g, esp) + 0x10), 0x7u);
        /* 8682c3 mov dword ptr [esp + 0x14], 0x1 */
        wr32((gp(g, esp) + 0x14), 0x1u);
        /* 8682cb mov dword ptr [esp + 0x18], 0x2 */
        wr32((gp(g, esp) + 0x18), 0x2u);
        /* 8682d3 mov dword ptr [esp + 0x1c], 0x3 */
        wr32((gp(g, esp) + 0x1c), 0x3u);
        /* 8682db mov dword ptr [esp + 0x20], 0x4 */
        wr32((gp(g, esp) + 0x20), 0x4u);
        /* 8682e3 mov edx, dword ptr [esp + 4*ebp + 0x8] */
        edx = rd32(g + (uint32_t)(esp + 4*ebp + 0x8u));
        /* 8682e7 push edx */
        const uint32_t t6 = edx;
        esp -= 4; wr32(gp(g, esp), t6);
        /* 8682e8 push esi */
        const uint32_t t7 = esi;
        esp -= 4; wr32(gp(g, esp), t7);
        /* 8682e9 push eax */
        const uint32_t t8 = eax;
        esp -= 4; wr32(gp(g, esp), t8);
        /* 8682ea mov eax, dword ptr [ecx + 0x114] */
        eax = rd32((gp(g, ecx) + 0x114));
        /* 8682f0 call 0xfeed0000 */
        CALL(sub_feed0000, 0xfeed0000u, 0x8682f2u, 0, 0);
        goto L_8682f2;
        L_868291: COVX(0x868291);
        /* 868291 lea eax, [8*esi] */
        eax = (uint32_t)(8*esi);
        /* 868298 sub eax, esi */
        const uint32_t t9 = (uint32_t)(eax - esi);
        const uint32_t t10 = eax;
        eax = t9;
        /* 86829a add eax, ebp */
        const uint32_t t11 = (uint32_t)(eax + ebp);
        eax = t11;
        /* 86829c cmp dword ptr [edi + 4*eax + 0x138], ebx */
        const uint32_t t12 = rd32(g + (uint32_t)(edi + 4*eax + 0x138u));
        const uint32_t t13 = ebx;
        /* 8682a3 je 0x8682f2 */
        if (t12 == t13) {
        fl_z = (uint32_t)t12 == (uint32_t)t13; fl_s = ((int32_t)(uint32_t)(t12 - t13) < 0);
        goto L_8682f2;
        }
        fl_z = (uint32_t)t12 == (uint32_t)t13; fl_s = ((int32_t)(uint32_t)(t12 - t13) < 0);
        goto L_8682a5;
        L_8682f2: COVX(0x8682f2);
        /* 8682f2 lea ecx, [8*esi] */
        ecx = (uint32_t)(8*esi);
        /* 8682f9 sub ecx, esi */
        const uint32_t t14 = (uint32_t)(ecx - esi);
        const uint32_t t15 = ecx;
        ecx = t14;
        /* 8682fb add ecx, ebp */
        const uint32_t t16 = (uint32_t)(ecx + ebp);
        ecx = t16;
        /* 8682fd mov dword ptr [edi + 4*ecx + 0x138], ebx */
        wr32(g + (uint32_t)(edi + 4*ecx + 0x138u), ebx);
        /* 868304 pop ebp */
        const uint32_t t17 = rd32(gp(g, esp));
        esp += 4;
        ebp = t17;
        /* 868305 add esp, 0x1c */
        const uint32_t t18 = (uint32_t)(esp + 0x1cu);
        esp = t18;
        /* 868308 ret 0x4 */
        esp += 4 + 0x4;
        goto out;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_868280_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_868280(s, g, SELF, 0); }
void *sub_868280(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x868280U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (__builtin_expect(pc24(s), 1)) body_868280(s, g, SELF, 1); else body_868280_pc53(s, g, SELF);
    NCOUNT(sa2v_native_logic_calls[6]);
    return memory;
}
static inline __attribute__((always_inline)) void body_868310(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_868310: COVX(0x868310);
        /* 868310 test eax, eax */
        const uint32_t t0 = (eax & eax);
        /* 868312 je 0x868376 */
        if (t0 == 0) {
        fl_z = t0 == 0; fl_s = ((int32_t)t0 < 0);
        goto L_868376;
        }
        fl_z = t0 == 0; fl_s = ((int32_t)t0 < 0);
        goto L_868314;
        L_868376: COVX(0x868376);
        /* 868376 mov eax, dword ptr [edi + 0x38] */
        eax = rd32((gp(g, edi) + 0x38));
        /* 868379 mov ecx, dword ptr [eax] */
        ecx = rd32(gp(g, eax));
        /* 86837b mov edx, dword ptr [ecx + 0x104] */
        edx = rd32((gp(g, ecx) + 0x104));
        /* 868381 push 0x0 */
        const uint32_t t1 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t1);
        /* 868383 push esi */
        const uint32_t t2 = esi;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 868384 push eax */
        const uint32_t t3 = eax;
        esp -= 4; wr32(gp(g, esp), t3);
        /* 868385 call 0xfeed0020 */
        CALL(sub_feed0020, 0xfeed0020u, 0x868387u, 0, 0);
        /* 868387 cmp esi, 0x101 */
        const uint32_t t4 = esi;
        const uint32_t t5 = 0x101u;
        /* 86838d jl 0x86839b */
        if ((int32_t)t4 < (int32_t)t5) {
        fl_z = (uint32_t)t4 == (uint32_t)t5; fl_s = ((int32_t)(uint32_t)(t4 - t5) < 0);
        goto L_86839b;
        }
        fl_z = (uint32_t)t4 == (uint32_t)t5; fl_s = ((int32_t)(uint32_t)(t4 - t5) < 0);
        goto L_86838f;
        L_868314: COVX(0x868314);
        /* 868314 cmp esi, 0x101 */
        const uint32_t t6 = esi;
        const uint32_t t7 = 0x101u;
        /* 86831a push ebp */
        const uint32_t t8 = ebp;
        esp -= 4; wr32(gp(g, esp), t8);
        /* 86831b mov ebp, dword ptr [eax + 0xc] */
        ebp = rd32((gp(g, eax) + 0xc));
        /* 86831e jl 0x86834b */
        if ((int32_t)t6 < (int32_t)t7) {
        fl_z = (uint32_t)t6 == (uint32_t)t7; fl_s = ((int32_t)(uint32_t)(t6 - t7) < 0);
        goto L_86834b;
        }
        fl_z = (uint32_t)t6 == (uint32_t)t7; fl_s = ((int32_t)(uint32_t)(t6 - t7) < 0);
        goto L_868320;
        L_86839b: COVX(0x86839b);
        /* 86839b mov dword ptr [edi + 4*esi + 0xf8], 0x0 */
        wr32(g + (uint32_t)(edi + 4*esi + 0xf8u), 0x0u);
        /* 8683a6 ret  */
        esp += 4;
        goto out;
        L_86838f: COVX(0x86838f);
        /* 86838f mov dword ptr [edi + 4*esi - 0x38c], 0x0 */
        wr32(g + (uint32_t)(edi + 4*esi + 0xfffffc74u), 0x0u);
        /* 86839a ret  */
        esp += 4;
        goto out;
        L_86834b: COVX(0x86834b);
        /* 86834b cmp byte ptr [edi + 0x374], 0x0 */
        const uint32_t t9 = (uint32_t)g[(uint32_t)(edi + 0x374u)];
        const uint32_t t10 = 0x0u;
        /* 868352 je 0x86835d */
        if ((uint8_t)t9 == (uint8_t)t10) {
        fl_z = (uint8_t)t9 == (uint8_t)t10; fl_s = ((int8_t)(uint8_t)(t9 - t10) < 0);
        goto L_86835d;
        }
        fl_z = (uint8_t)t9 == (uint8_t)t10; fl_s = ((int8_t)(uint8_t)(t9 - t10) < 0);
        goto L_868354;
        L_868320: COVX(0x868320);
        /* 868320 cmp byte ptr [edi + 0x374], 0x0 */
        const uint32_t t11 = (uint32_t)g[(uint32_t)(edi + 0x374u)];
        const uint32_t t12 = 0x0u;
        /* 868327 je 0x868332 */
        if ((uint8_t)t11 == (uint8_t)t12) {
        fl_z = (uint8_t)t11 == (uint8_t)t12; fl_s = ((int8_t)(uint8_t)(t11 - t12) < 0);
        goto L_868332;
        }
        fl_z = (uint8_t)t11 == (uint8_t)t12; fl_s = ((int8_t)(uint8_t)(t11 - t12) < 0);
        goto L_868329;
        L_86835d: COVX(0x86835d);
        /* 86835d mov eax, dword ptr [edi + 0x38] */
        eax = rd32((gp(g, edi) + 0x38));
        /* 868360 mov ecx, dword ptr [eax] */
        ecx = rd32(gp(g, eax));
        /* 868362 mov edx, dword ptr [ecx + 0x104] */
        edx = rd32((gp(g, ecx) + 0x104));
        /* 868368 push ebp */
        const uint32_t t13 = ebp;
        esp -= 4; wr32(gp(g, esp), t13);
        /* 868369 push esi */
        const uint32_t t14 = esi;
        esp -= 4; wr32(gp(g, esp), t14);
        /* 86836a push eax */
        const uint32_t t15 = eax;
        esp -= 4; wr32(gp(g, esp), t15);
        /* 86836b call 0xfeed0020 */
        CALL(sub_feed0020, 0xfeed0020u, 0x86836du, 0, 0);
        goto L_86836d;
        L_868354: COVX(0x868354);
        /* 868354 cmp dword ptr [edi + 4*esi + 0xf8], ebp */
        const uint32_t t16 = rd32(g + (uint32_t)(edi + 4*esi + 0xf8u));
        const uint32_t t17 = ebp;
        /* 86835b je 0x86836d */
        if (t16 == t17) {
        fl_z = (uint32_t)t16 == (uint32_t)t17; fl_s = ((int32_t)(uint32_t)(t16 - t17) < 0);
        goto L_86836d;
        }
        fl_z = (uint32_t)t16 == (uint32_t)t17; fl_s = ((int32_t)(uint32_t)(t16 - t17) < 0);
        goto L_86835d;
        L_868332: COVX(0x868332);
        /* 868332 mov eax, dword ptr [edi + 0x38] */
        eax = rd32((gp(g, edi) + 0x38));
        /* 868335 mov ecx, dword ptr [eax] */
        ecx = rd32(gp(g, eax));
        /* 868337 mov edx, dword ptr [ecx + 0x104] */
        edx = rd32((gp(g, ecx) + 0x104));
        /* 86833d push ebp */
        const uint32_t t18 = ebp;
        esp -= 4; wr32(gp(g, esp), t18);
        /* 86833e push esi */
        const uint32_t t19 = esi;
        esp -= 4; wr32(gp(g, esp), t19);
        /* 86833f push eax */
        const uint32_t t20 = eax;
        esp -= 4; wr32(gp(g, esp), t20);
        /* 868340 call 0xfeed0020 */
        CALL(sub_feed0020, 0xfeed0020u, 0x868342u, 0, 0);
        goto L_868342;
        L_868329: COVX(0x868329);
        /* 868329 cmp dword ptr [edi + 4*esi - 0x38c], ebp */
        const uint32_t t21 = rd32(g + (uint32_t)(edi + 4*esi + 0xfffffc74u));
        const uint32_t t22 = ebp;
        /* 868330 je 0x868342 */
        if (t21 == t22) {
        fl_z = (uint32_t)t21 == (uint32_t)t22; fl_s = ((int32_t)(uint32_t)(t21 - t22) < 0);
        goto L_868342;
        }
        fl_z = (uint32_t)t21 == (uint32_t)t22; fl_s = ((int32_t)(uint32_t)(t21 - t22) < 0);
        goto L_868332;
        L_86836d: COVX(0x86836d);
        /* 86836d mov dword ptr [edi + 4*esi + 0xf8], ebp */
        wr32(g + (uint32_t)(edi + 4*esi + 0xf8u), ebp);
        /* 868374 pop ebp */
        const uint32_t t23 = rd32(gp(g, esp));
        esp += 4;
        ebp = t23;
        /* 868375 ret  */
        esp += 4;
        goto out;
        L_868342: COVX(0x868342);
        /* 868342 mov dword ptr [edi + 4*esi - 0x38c], ebp */
        wr32(g + (uint32_t)(edi + 4*esi + 0xfffffc74u), ebp);
        /* 868349 pop ebp */
        const uint32_t t24 = rd32(gp(g, esp));
        esp += 4;
        ebp = t24;
        /* 86834a ret  */
        esp += 4;
        goto out;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_868310_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_868310(s, g, SELF, 0); }
void *sub_868310(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x868310U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (__builtin_expect(pc24(s), 1)) body_868310(s, g, SELF, 1); else body_868310_pc53(s, g, SELF);
    NCOUNT(sa2v_native_logic_calls[7]);
    return memory;
}
static inline __attribute__((always_inline)) void body_868400(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_868400: COVX(0x868400);
        /* 868400 test ecx, ecx */
        const uint32_t t0 = (ecx & ecx);
        /* 868402 je 0x868438 */
        if (t0 == 0) {
        fl_z = t0 == 0; fl_s = ((int32_t)t0 < 0);
        goto L_868438;
        }
        fl_z = t0 == 0; fl_s = ((int32_t)t0 < 0);
        goto L_868404;
        L_868438: COVX(0x868438);
        /* 868438 mov eax, dword ptr [esi + 0x38] */
        eax = rd32((gp(g, esi) + 0x38));
        /* 86843b mov ecx, dword ptr [eax] */
        ecx = rd32(gp(g, eax));
        /* 86843d mov edx, dword ptr [ecx + 0x190] */
        edx = rd32((gp(g, ecx) + 0x190));
        /* 868443 push 0x0 */
        const uint32_t t1 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t1);
        /* 868445 push 0x0 */
        const uint32_t t2 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 868447 push 0x0 */
        const uint32_t t3 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t3);
        /* 868449 push edi */
        const uint32_t t4 = edi;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 86844a push eax */
        const uint32_t t5 = eax;
        esp -= 4; wr32(gp(g, esp), t5);
        /* 86844b call 0xfeed0020 */
        CALL(sub_feed0020, 0xfeed0020u, 0x86844du, 0, 0);
        /* 86844d mov dword ptr [esi + 4*edi + 0x64], 0x0 */
        wr32(g + (uint32_t)(esi + 4*edi + 0x64u), 0x0u);
        /* 868455 ret 0x4 */
        esp += 4 + 0x4;
        goto out;
        L_868404: COVX(0x868404);
        /* 868404 cmp byte ptr [esi + 0x374], 0x0 */
        const uint32_t t6 = (uint32_t)g[(uint32_t)(esi + 0x374u)];
        const uint32_t t7 = 0x0u;
        /* 86840b push ebx */
        const uint32_t t8 = ebx;
        esp -= 4; wr32(gp(g, esp), t8);
        /* 86840c mov ebx, dword ptr [ecx + 0xc] */
        ebx = rd32((gp(g, ecx) + 0xc));
        /* 86840f je 0x868417 */
        if ((uint8_t)t6 == (uint8_t)t7) {
        fl_z = (uint8_t)t6 == (uint8_t)t7; fl_s = ((int8_t)(uint8_t)(t6 - t7) < 0);
        goto L_868417;
        }
        fl_z = (uint8_t)t6 == (uint8_t)t7; fl_s = ((int8_t)(uint8_t)(t6 - t7) < 0);
        goto L_868411;
        L_868417: COVX(0x868417);
        /* 868417 mov ecx, dword ptr [ecx + 0x54] */
        ecx = rd32((gp(g, ecx) + 0x54));
        /* 86841a mov eax, dword ptr [esi + 0x38] */
        eax = rd32((gp(g, esi) + 0x38));
        /* 86841d mov edx, dword ptr [eax] */
        edx = rd32(gp(g, eax));
        /* 86841f mov edx, dword ptr [edx + 0x190] */
        edx = rd32((gp(g, edx) + 0x190));
        /* 868425 push ecx */
        const uint32_t t9 = ecx;
        esp -= 4; wr32(gp(g, esp), t9);
        /* 868426 mov ecx, dword ptr [esp + 0xc] */
        ecx = rd32((gp(g, esp) + 0xc));
        /* 86842a push ecx */
        const uint32_t t10 = ecx;
        esp -= 4; wr32(gp(g, esp), t10);
        /* 86842b push ebx */
        const uint32_t t11 = ebx;
        esp -= 4; wr32(gp(g, esp), t11);
        /* 86842c push edi */
        const uint32_t t12 = edi;
        esp -= 4; wr32(gp(g, esp), t12);
        /* 86842d push eax */
        const uint32_t t13 = eax;
        esp -= 4; wr32(gp(g, esp), t13);
        /* 86842e call 0xfeed0020 */
        CALL(sub_feed0020, 0xfeed0020u, 0x868430u, 0, 0);
        goto L_868430;
        L_868411: COVX(0x868411);
        /* 868411 cmp dword ptr [esi + 4*edi + 0x64], ebx */
        const uint32_t t14 = rd32(g + (uint32_t)(esi + 4*edi + 0x64u));
        const uint32_t t15 = ebx;
        /* 868415 je 0x868430 */
        if (t14 == t15) {
        fl_z = (uint32_t)t14 == (uint32_t)t15; fl_s = ((int32_t)(uint32_t)(t14 - t15) < 0);
        goto L_868430;
        }
        fl_z = (uint32_t)t14 == (uint32_t)t15; fl_s = ((int32_t)(uint32_t)(t14 - t15) < 0);
        goto L_868417;
        L_868430: COVX(0x868430);
        /* 868430 mov dword ptr [esi + 4*edi + 0x64], ebx */
        wr32(g + (uint32_t)(esi + 4*edi + 0x64u), ebx);
        /* 868434 pop ebx */
        const uint32_t t16 = rd32(gp(g, esp));
        esp += 4;
        ebx = t16;
        /* 868435 ret 0x4 */
        esp += 4 + 0x4;
        goto out;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_868400_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_868400(s, g, SELF, 0); }
void *sub_868400(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x868400U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (__builtin_expect(pc24(s), 1)) body_868400(s, g, SELF, 1); else body_868400_pc53(s, g, SELF);
    NCOUNT(sa2v_native_logic_calls[8]);
    return memory;
}
static inline __attribute__((always_inline)) void body_8683b0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_8683b0: COVX(0x8683b0);
        /* 8683b0 test eax, eax */
        const uint32_t t0 = (eax & eax);
        /* 8683b2 je 0x8683da */
        if (t0 == 0) {
        fl_z = t0 == 0; fl_s = ((int32_t)t0 < 0);
        goto L_8683da;
        }
        fl_z = t0 == 0; fl_s = ((int32_t)t0 < 0);
        goto L_8683b4;
        L_8683da: COVX(0x8683da);
        /* 8683da mov eax, dword ptr [esi + 0x38] */
        eax = rd32((gp(g, esi) + 0x38));
        /* 8683dd mov ecx, dword ptr [eax] */
        ecx = rd32(gp(g, eax));
        /* 8683df mov edx, dword ptr [ecx + 0x1a0] */
        edx = rd32((gp(g, ecx) + 0x1a0));
        /* 8683e5 push 0x0 */
        const uint32_t t1 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t1);
        /* 8683e7 push eax */
        const uint32_t t2 = eax;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 8683e8 call 0xfeed0020 */
        CALL(sub_feed0020, 0xfeed0020u, 0x8683eau, 0, 0);
        /* 8683ea mov dword ptr [esi + 0x74], 0x0 */
        wr32((gp(g, esi) + 0x74), 0x0u);
        /* 8683f1 ret  */
        esp += 4;
        goto out;
        L_8683b4: COVX(0x8683b4);
        /* 8683b4 cmp byte ptr [esi + 0x374], 0x0 */
        const uint32_t t3 = (uint32_t)g[(uint32_t)(esi + 0x374u)];
        const uint32_t t4 = 0x0u;
        /* 8683bb push edi */
        const uint32_t t5 = edi;
        esp -= 4; wr32(gp(g, esp), t5);
        /* 8683bc mov edi, dword ptr [eax + 0xc] */
        edi = rd32((gp(g, eax) + 0xc));
        /* 8683bf je 0x8683c6 */
        if ((uint8_t)t3 == (uint8_t)t4) {
        fl_z = (uint8_t)t3 == (uint8_t)t4; fl_s = ((int8_t)(uint8_t)(t3 - t4) < 0);
        goto L_8683c6;
        }
        fl_z = (uint8_t)t3 == (uint8_t)t4; fl_s = ((int8_t)(uint8_t)(t3 - t4) < 0);
        goto L_8683c1;
        L_8683c6: COVX(0x8683c6);
        /* 8683c6 mov eax, dword ptr [esi + 0x38] */
        eax = rd32((gp(g, esi) + 0x38));
        /* 8683c9 mov ecx, dword ptr [eax] */
        ecx = rd32(gp(g, eax));
        /* 8683cb mov edx, dword ptr [ecx + 0x1a0] */
        edx = rd32((gp(g, ecx) + 0x1a0));
        /* 8683d1 push edi */
        const uint32_t t6 = edi;
        esp -= 4; wr32(gp(g, esp), t6);
        /* 8683d2 push eax */
        const uint32_t t7 = eax;
        esp -= 4; wr32(gp(g, esp), t7);
        /* 8683d3 call 0xfeed0020 */
        CALL(sub_feed0020, 0xfeed0020u, 0x8683d5u, 0, 0);
        goto L_8683d5;
        L_8683c1: COVX(0x8683c1);
        /* 8683c1 cmp dword ptr [esi + 0x74], edi */
        const uint32_t t8 = rd32((gp(g, esi) + 0x74));
        const uint32_t t9 = edi;
        /* 8683c4 je 0x8683d5 */
        if (t8 == t9) {
        fl_z = (uint32_t)t8 == (uint32_t)t9; fl_s = ((int32_t)(uint32_t)(t8 - t9) < 0);
        goto L_8683d5;
        }
        fl_z = (uint32_t)t8 == (uint32_t)t9; fl_s = ((int32_t)(uint32_t)(t8 - t9) < 0);
        goto L_8683c6;
        L_8683d5: COVX(0x8683d5);
        /* 8683d5 mov dword ptr [esi + 0x74], edi */
        wr32((gp(g, esi) + 0x74), edi);
        /* 8683d8 pop edi */
        const uint32_t t10 = rd32(gp(g, esp));
        esp += 4;
        edi = t10;
        /* 8683d9 ret  */
        esp += 4;
        goto out;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_8683b0_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_8683b0(s, g, SELF, 0); }
void *sub_8683b0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x8683B0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (__builtin_expect(pc24(s), 1)) body_8683b0(s, g, SELF, 1); else body_8683b0_pc53(s, g, SELF);
    NCOUNT(sa2v_native_logic_calls[9]);
    return memory;
}
static inline __attribute__((always_inline)) void body_866de0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_866de0: COVX(0x866de0);
        /* 866de0 mov eax, dword ptr [esp + 0x4] */
        eax = rd32((gp(g, esp) + 0x4));
        /* 866de4 test eax, eax */
        const uint32_t t0 = (eax & eax);
        /* 866de6 jne 0x866e05 */
        if (t0 != 0) {
        fl_z = t0 == 0; fl_s = ((int32_t)t0 < 0);
        goto L_866e05;
        }
        fl_z = t0 == 0; fl_s = ((int32_t)t0 < 0);
        goto L_866de8;
        L_866e05: COVX(0x866e05);
        /* 866e05 cmp eax, 0x1 */
        const uint32_t t1 = eax;
        const uint32_t t2 = 0x1u;
        /* 866e08 jne 0x866e24 */
        if (t1 != t2) {
        fl_z = (uint32_t)t1 == (uint32_t)t2; fl_s = ((int32_t)(uint32_t)(t1 - t2) < 0);
        goto L_866e24;
        }
        fl_z = (uint32_t)t1 == (uint32_t)t2; fl_s = ((int32_t)(uint32_t)(t1 - t2) < 0);
        goto L_866e0a;
        L_866de8: COVX(0x866de8);
        /* 866de8 mov edx, dword ptr [esp + 0xc] */
        edx = rd32((gp(g, esp) + 0xc));
        /* 866dec mov eax, dword ptr [ecx + 0x38] */
        eax = rd32((gp(g, ecx) + 0x38));
        /* 866def mov ecx, dword ptr [eax] */
        ecx = rd32(gp(g, eax));
        /* 866df1 push 0x4 */
        const uint32_t t3 = 0x4u;
        esp -= 4; wr32(gp(g, esp), t3);
        /* 866df3 push edx */
        const uint32_t t4 = edx;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 866df4 mov edx, dword ptr [esp + 0x10] */
        edx = rd32((gp(g, esp) + 0x10));
        /* 866df8 push edx */
        const uint32_t t5 = edx;
        esp -= 4; wr32(gp(g, esp), t5);
        /* 866df9 push eax */
        const uint32_t t6 = eax;
        esp -= 4; wr32(gp(g, esp), t6);
        /* 866dfa mov eax, dword ptr [ecx + 0x178] */
        eax = rd32((gp(g, ecx) + 0x178));
        /* 866e00 call 0xfeed0000 */
        CALL(sub_feed0000, 0xfeed0000u, 0x866e02u, 0, 0);
        /* 866e02 ret 0xc */
        esp += 4 + 0xc;
        goto out;
        L_866e24: COVX(0x866e24);
        /* 866e24 ret 0xc */
        esp += 4 + 0xc;
        goto out;
        L_866e0a: COVX(0x866e0a);
        /* 866e0a mov edx, dword ptr [esp + 0xc] */
        edx = rd32((gp(g, esp) + 0xc));
        /* 866e0e mov eax, dword ptr [ecx + 0x38] */
        eax = rd32((gp(g, ecx) + 0x38));
        /* 866e11 mov ecx, dword ptr [eax] */
        ecx = rd32(gp(g, eax));
        /* 866e13 push 0x4 */
        const uint32_t t7 = 0x4u;
        esp -= 4; wr32(gp(g, esp), t7);
        /* 866e15 push edx */
        const uint32_t t8 = edx;
        esp -= 4; wr32(gp(g, esp), t8);
        /* 866e16 mov edx, dword ptr [esp + 0x10] */
        edx = rd32((gp(g, esp) + 0x10));
        /* 866e1a push edx */
        const uint32_t t9 = edx;
        esp -= 4; wr32(gp(g, esp), t9);
        /* 866e1b push eax */
        const uint32_t t10 = eax;
        esp -= 4; wr32(gp(g, esp), t10);
        /* 866e1c mov eax, dword ptr [ecx + 0x1b4] */
        eax = rd32((gp(g, ecx) + 0x1b4));
        /* 866e22 call 0xfeed0000 */
        CALL(sub_feed0000, 0xfeed0000u, 0x866e24u, 0, 0);
        goto L_866e24;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_866de0_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_866de0(s, g, SELF, 0); }
void *sub_866de0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x866DE0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    { extern int sa2v_chaomesh_wr_866de0(void *, void *) __attribute__((weak)); if (sa2v_chaomesh_wr_866de0 && sa2v_chaomesh_wr_866de0(state, memory)) return memory; }   /* chao_mesh_wr: identical constant upload not issued */
    if (__builtin_expect(pc24(s), 1)) body_866de0(s, g, SELF, 1); else body_866de0_pc53(s, g, SELF);
    NCOUNT(sa2v_native_logic_calls[10]);
    return memory;
}
static inline __attribute__((always_inline)) void body_867540(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_867540: COVX(0x867540);
        /* 867540 push ebx */
        const uint32_t t0 = ebx;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 867541 push esi */
        const uint32_t t1 = esi;
        esp -= 4; wr32(gp(g, esp), t1);
        /* 867542 mov esi, dword ptr [esp + 0x10] */
        esi = rd32((gp(g, esp) + 0x10));
        /* 867546 xor ebx, ebx */
        ebx = 0u;
        /* 867548 push edi */
        const uint32_t t2 = edi;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 867549 mov edi, ecx */
        edi = ecx;
        /* 86754b cmp dword ptr [esp + 0x10], ebx */
        const uint32_t t3 = rd32((gp(g, esp) + 0x10));
        const uint32_t t4 = ebx;
        /* 86754f jne 0x867557 */
        if (t3 != t4) {
        fl_z = (uint32_t)t3 == (uint32_t)t4; fl_s = ((int32_t)(uint32_t)(t3 - t4) < 0);
        goto L_867557;
        }
        fl_z = (uint32_t)t3 == (uint32_t)t4; fl_s = ((int32_t)(uint32_t)(t3 - t4) < 0);
        goto L_867551;
        L_867557: COVX(0x867557);
        /* 867557 mov eax, dword ptr [esp + 0x18] */
        eax = rd32((gp(g, esp) + 0x18));
        /* 86755b cmp eax, ebx */
        const uint32_t t5 = eax;
        const uint32_t t6 = ebx;
        /* 86755d je 0x8675f3 */
        if (t5 == t6) {
        fl_z = (uint32_t)t5 == (uint32_t)t6; fl_s = ((int32_t)(uint32_t)(t5 - t6) < 0);
        goto L_8675f3;
        }
        fl_z = (uint32_t)t5 == (uint32_t)t6; fl_s = ((int32_t)(uint32_t)(t5 - t6) < 0);
        goto L_867563;
        L_867551: COVX(0x867551);
        /* 867551 add esi, 0x101 */
        const uint32_t t7 = (uint32_t)(esi + 0x101u);
        esi = t7;
        fl_z = t7 == 0; fl_s = ((int32_t)t7 < 0);
        goto L_867557;
        L_8675f3: COVX(0x8675f3);
        /* 8675f3 mov eax, dword ptr [edi + 0x38] */
        eax = rd32((gp(g, edi) + 0x38));
        /* 8675f6 mov ecx, dword ptr [eax] */
        ecx = rd32(gp(g, eax));
        /* 8675f8 mov edx, dword ptr [ecx + 0x104] */
        edx = rd32((gp(g, ecx) + 0x104));
        /* 8675fe push ebx */
        const uint32_t t8 = ebx;
        esp -= 4; wr32(gp(g, esp), t8);
        /* 8675ff push esi */
        const uint32_t t9 = esi;
        esp -= 4; wr32(gp(g, esp), t9);
        /* 867600 push eax */
        const uint32_t t10 = eax;
        esp -= 4; wr32(gp(g, esp), t10);
        /* 867601 call 0xfeed0020 */
        CALL(sub_feed0020, 0xfeed0020u, 0x867603u, 0, 0);
        /* 867603 cmp esi, 0x101 */
        const uint32_t t11 = esi;
        const uint32_t t12 = 0x101u;
        /* 867609 jl 0x867618 */
        if ((int32_t)t11 < (int32_t)t12) {
        fl_z = (uint32_t)t11 == (uint32_t)t12; fl_s = ((int32_t)(uint32_t)(t11 - t12) < 0);
        goto L_867618;
        }
        fl_z = (uint32_t)t11 == (uint32_t)t12; fl_s = ((int32_t)(uint32_t)(t11 - t12) < 0);
        goto L_86760b;
        L_867563: COVX(0x867563);
        /* 867563 push ebp */
        const uint32_t t13 = ebp;
        esp -= 4; wr32(gp(g, esp), t13);
        /* 867564 call 0x868310 */
        CALL(sub_868310, 0x868310u, 0x867569u, 0, 0);
        /* 867569 mov ebp, dword ptr [esp + 0x20] */
        ebp = rd32((gp(g, esp) + 0x20));
        /* 86756d mov eax, dword ptr [ebp] */
        eax = rd32(gp(g, ebp));
        /* 867570 mov ecx, dword ptr [0x174c1cc] */
        ecx = rd32(g + (uint32_t)(0x174c1ccu));
        /* 867576 push ebx */
        const uint32_t t14 = ebx;
        esp -= 4; wr32(gp(g, esp), t14);
        /* 867577 mov ebx, dword ptr [ecx + 8*eax + 0x4] */
        ebx = rd32(g + (uint32_t)(ecx + 8*eax + 0x4u));
        /* 86757b call 0x868280 */
        CALL(sub_868280, 0x868280u, 0x867580u, 0, 0);
        /* 867580 mov edx, dword ptr [ebp + 0x4] */
        edx = rd32((gp(g, ebp) + 0x4));
        /* 867583 mov eax, dword ptr [0x174c1cc] */
        eax = rd32(g + (uint32_t)(0x174c1ccu));
        /* 867588 mov ebx, dword ptr [eax + 8*edx + 0x4] */
        ebx = rd32(g + (uint32_t)(eax + 8*edx + 0x4u));
        /* 86758c push 0x1 */
        const uint32_t t15 = 0x1u;
        esp -= 4; wr32(gp(g, esp), t15);
        /* 86758e call 0x868280 */
        CALL(sub_868280, 0x868280u, 0x867593u, 0, 0);
        /* 867593 mov ecx, dword ptr [ebp + 0x8] */
        ecx = rd32((gp(g, ebp) + 0x8));
        /* 867596 mov edx, dword ptr [0x174c1cc] */
        edx = rd32(g + (uint32_t)(0x174c1ccu));
        /* 86759c mov ebx, dword ptr [edx + 8*ecx + 0x4] */
        ebx = rd32(g + (uint32_t)(edx + 8*ecx + 0x4u));
        /* 8675a0 push 0x2 */
        const uint32_t t16 = 0x2u;
        esp -= 4; wr32(gp(g, esp), t16);
        /* 8675a2 call 0x868280 */
        CALL(sub_868280, 0x868280u, 0x8675a7u, 0, 0);
        /* 8675a7 mov eax, dword ptr [ebp + 0xc] */
        eax = rd32((gp(g, ebp) + 0xc));
        /* 8675aa mov ecx, dword ptr [0x174c1c0] */
        ecx = rd32(g + (uint32_t)(0x174c1c0u));
        /* 8675b0 mov ebx, dword ptr [ecx + 8*eax + 0x4] */
        ebx = rd32(g + (uint32_t)(ecx + 8*eax + 0x4u));
        /* 8675b4 push 0x3 */
        const uint32_t t17 = 0x3u;
        esp -= 4; wr32(gp(g, esp), t17);
        /* 8675b6 call 0x868280 */
        CALL(sub_868280, 0x868280u, 0x8675bbu, 0, 0);
        /* 8675bb mov edx, dword ptr [ebp + 0x10] */
        edx = rd32((gp(g, ebp) + 0x10));
        /* 8675be mov eax, dword ptr [0x174c1c0] */
        eax = rd32(g + (uint32_t)(0x174c1c0u));
        /* 8675c3 mov ebx, dword ptr [eax + 8*edx + 0x4] */
        ebx = rd32(g + (uint32_t)(eax + 8*edx + 0x4u));
        /* 8675c7 push 0x4 */
        const uint32_t t18 = 0x4u;
        esp -= 4; wr32(gp(g, esp), t18);
        /* 8675c9 call 0x868280 */
        CALL(sub_868280, 0x868280u, 0x8675ceu, 0, 0);
        /* 8675ce mov ecx, dword ptr [ebp + 0x14] */
        ecx = rd32((gp(g, ebp) + 0x14));
        /* 8675d1 mov edx, dword ptr [0x174c1c0] */
        edx = rd32(g + (uint32_t)(0x174c1c0u));
        /* 8675d7 mov ebx, dword ptr [edx + 8*ecx + 0x4] */
        ebx = rd32(g + (uint32_t)(edx + 8*ecx + 0x4u));
        /* 8675db push 0x5 */
        const uint32_t t19 = 0x5u;
        esp -= 4; wr32(gp(g, esp), t19);
        /* 8675dd call 0x868280 */
        CALL(sub_868280, 0x868280u, 0x8675e2u, 0, 0);
        /* 8675e2 mov ebx, dword ptr [ebp + 0x18] */
        ebx = rd32((gp(g, ebp) + 0x18));
        /* 8675e5 push 0x6 */
        const uint32_t t20 = 0x6u;
        esp -= 4; wr32(gp(g, esp), t20);
        /* 8675e7 call 0x868280 */
        CALL(sub_868280, 0x868280u, 0x8675ecu, 0, 0);
        /* 8675ec pop ebp */
        const uint32_t t21 = rd32(gp(g, esp));
        esp += 4;
        ebp = t21;
        /* 8675ed pop edi */
        const uint32_t t22 = rd32(gp(g, esp));
        esp += 4;
        edi = t22;
        /* 8675ee pop esi */
        const uint32_t t23 = rd32(gp(g, esp));
        esp += 4;
        esi = t23;
        /* 8675ef pop ebx */
        const uint32_t t24 = rd32(gp(g, esp));
        esp += 4;
        ebx = t24;
        /* 8675f0 ret 0x10 */
        esp += 4 + 0x10;
        goto out;
        L_867618: COVX(0x867618);
        /* 867618 mov dword ptr [edi + 4*esi + 0xf8], ebx */
        wr32(g + (uint32_t)(edi + 4*esi + 0xf8u), ebx);
        /* 86761f pop edi */
        const uint32_t t25 = rd32(gp(g, esp));
        esp += 4;
        edi = t25;
        /* 867620 pop esi */
        const uint32_t t26 = rd32(gp(g, esp));
        esp += 4;
        esi = t26;
        /* 867621 pop ebx */
        const uint32_t t27 = rd32(gp(g, esp));
        esp += 4;
        ebx = t27;
        /* 867622 ret 0x10 */
        esp += 4 + 0x10;
        goto out;
        L_86760b: COVX(0x86760b);
        /* 86760b mov dword ptr [edi + 4*esi - 0x38c], ebx */
        wr32(g + (uint32_t)(edi + 4*esi + 0xfffffc74u), ebx);
        /* 867612 pop edi */
        const uint32_t t28 = rd32(gp(g, esp));
        esp += 4;
        edi = t28;
        /* 867613 pop esi */
        const uint32_t t29 = rd32(gp(g, esp));
        esp += 4;
        esi = t29;
        /* 867614 pop ebx */
        const uint32_t t30 = rd32(gp(g, esp));
        esp += 4;
        ebx = t30;
        /* 867615 ret 0x10 */
        esp += 4 + 0x10;
        goto out;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_867540_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_867540(s, g, SELF, 0); }
void *sub_867540(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x867540U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (__builtin_expect(pc24(s), 1)) body_867540(s, g, SELF, 1); else body_867540_pc53(s, g, SELF);
    NCOUNT(sa2v_native_logic_calls[11]);
    return memory;
}
static inline __attribute__((always_inline)) void body_867fb0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_867fb0: COVX(0x867fb0);
        /* 867fb0 push ebx */
        const uint32_t t0 = ebx;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 867fb1 push ebp */
        const uint32_t t1 = ebp;
        esp -= 4; wr32(gp(g, esp), t1);
        /* 867fb2 push esi */
        const uint32_t t2 = esi;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 867fb3 mov esi, dword ptr [esp + 0x1c] */
        esi = rd32((gp(g, esp) + 0x1c));
        /* 867fb7 push edi */
        const uint32_t t3 = edi;
        esp -= 4; wr32(gp(g, esp), t3);
        /* 867fb8 mov edi, dword ptr [esp + 0x18] */
        edi = rd32((gp(g, esp) + 0x18));
        /* 867fbc mov ebp, dword ptr [edi + 0x4c] */
        ebp = rd32((gp(g, edi) + 0x4c));
        /* 867fbf mov ebx, ecx */
        ebx = ecx;
        /* 867fc1 mov ecx, dword ptr [esp + 0x2c] */
        ecx = rd32((gp(g, esp) + 0x2c));
        /* 867fc5 mov edx, ebp */
        edx = ebp;
        /* 867fc7 call 0x85e770 */
        CALL(sub_85e770, 0x85e770u, 0x867fccu, 0, 0);
        /* 867fcc mov ecx, edi */
        ecx = edi;
        /* 867fce push 0x0 */
        const uint32_t t4 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 867fd0 xor edi, edi */
        edi = 0u;
        /* 867fd2 mov esi, ebx */
        esi = ebx;
        /* 867fd4 mov dword ptr [esp + 0x1c], eax */
        wr32((gp(g, esp) + 0x1c), eax);
        /* 867fd8 call 0x868400 */
        CALL(sub_868400, 0x868400u, 0x867fddu, 0, 0);
        /* 867fdd mov eax, dword ptr [esp + 0x14] */
        eax = rd32((gp(g, esp) + 0x14));
        /* 867fe1 test eax, eax */
        const uint32_t t5 = (eax & eax);
        /* 867fe3 je 0x86800a */
        if (t5 == 0) {
        fl_z = t5 == 0; fl_s = ((int32_t)t5 < 0);
        goto L_86800a;
        }
        fl_z = t5 == 0; fl_s = ((int32_t)t5 < 0);
        goto L_867fe5;
        L_86800a: COVX(0x86800a);
        /* 86800a mov eax, dword ptr [ebx + 0x38] */
        eax = rd32((gp(g, ebx) + 0x38));
        /* 86800d mov ecx, dword ptr [eax] */
        ecx = rd32(gp(g, eax));
        /* 86800f mov edx, dword ptr [ecx + 0x15c] */
        edx = rd32((gp(g, ecx) + 0x15c));
        /* 868015 push 0x0 */
        const uint32_t t6 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t6);
        /* 868017 push eax */
        const uint32_t t7 = eax;
        esp -= 4; wr32(gp(g, esp), t7);
        /* 868018 call 0xfeed0020 */
        CALL(sub_feed0020, 0xfeed0020u, 0x86801au, 0, 0);
        /* 86801a mov dword ptr [ebx + 0x60], edi */
        wr32((gp(g, ebx) + 0x60), edi);
        goto L_86801d;
        L_867fe5: COVX(0x867fe5);
        /* 867fe5 cmp byte ptr [ebx + 0x374], 0x0 */
        const uint32_t t8 = (uint32_t)g[(uint32_t)(ebx + 0x374u)];
        const uint32_t t9 = 0x0u;
        /* 867fec mov esi, dword ptr [eax + 0x1c] */
        esi = rd32((gp(g, eax) + 0x1c));
        /* 867fef je 0x867ff6 */
        if ((uint8_t)t8 == (uint8_t)t9) {
        fl_z = (uint8_t)t8 == (uint8_t)t9; fl_s = ((int8_t)(uint8_t)(t8 - t9) < 0);
        goto L_867ff6;
        }
        fl_z = (uint8_t)t8 == (uint8_t)t9; fl_s = ((int8_t)(uint8_t)(t8 - t9) < 0);
        goto L_867ff1;
        L_86801d: COVX(0x86801d);
        /* 86801d mov eax, dword ptr [esp + 0x24] */
        eax = rd32((gp(g, esp) + 0x24));
        /* 868021 test eax, eax */
        const uint32_t t10 = (eax & eax);
        /* 868023 je 0x868068 */
        if (t10 == 0) {
        fl_z = t10 == 0; fl_s = ((int32_t)t10 < 0);
        goto L_868068;
        }
        fl_z = t10 == 0; fl_s = ((int32_t)t10 < 0);
        goto L_868025;
        L_867ff6: COVX(0x867ff6);
        /* 867ff6 mov eax, dword ptr [ebx + 0x38] */
        eax = rd32((gp(g, ebx) + 0x38));
        /* 867ff9 mov ecx, dword ptr [eax] */
        ecx = rd32(gp(g, eax));
        /* 867ffb mov edx, dword ptr [ecx + 0x15c] */
        edx = rd32((gp(g, ecx) + 0x15c));
        /* 868001 push esi */
        const uint32_t t11 = esi;
        esp -= 4; wr32(gp(g, esp), t11);
        /* 868002 push eax */
        const uint32_t t12 = eax;
        esp -= 4; wr32(gp(g, esp), t12);
        /* 868003 call 0xfeed0020 */
        CALL(sub_feed0020, 0xfeed0020u, 0x868005u, 0, 0);
        goto L_868005;
        L_867ff1: COVX(0x867ff1);
        /* 867ff1 cmp dword ptr [ebx + 0x60], esi */
        const uint32_t t13 = rd32((gp(g, ebx) + 0x60));
        const uint32_t t14 = esi;
        /* 867ff4 je 0x868005 */
        if (t13 == t14) {
        fl_z = (uint32_t)t13 == (uint32_t)t14; fl_s = ((int32_t)(uint32_t)(t13 - t14) < 0);
        goto L_868005;
        }
        fl_z = (uint32_t)t13 == (uint32_t)t14; fl_s = ((int32_t)(uint32_t)(t13 - t14) < 0);
        goto L_867ff6;
        L_868068: COVX(0x868068);
        /* 868068 mov edx, dword ptr [esp + 0x18] */
        edx = rd32((gp(g, esp) + 0x18));
        /* 86806c mov eax, dword ptr [esp + 0x1c] */
        eax = rd32((gp(g, esp) + 0x1c));
        /* 868070 mov ebx, dword ptr [ebx + 0x38] */
        ebx = rd32((gp(g, ebx) + 0x38));
        /* 868073 mov ecx, dword ptr [ebx] */
        ecx = rd32(gp(g, ebx));
        /* 868075 mov ecx, dword ptr [ecx + 0x144] */
        ecx = rd32((gp(g, ecx) + 0x144));
        /* 86807b push edx */
        const uint32_t t15 = edx;
        esp -= 4; wr32(gp(g, esp), t15);
        /* 86807c mov edx, dword ptr [0x174c1d4] */
        edx = rd32(g + (uint32_t)(0x174c1d4u));
        /* 868082 push eax */
        const uint32_t t16 = eax;
        esp -= 4; wr32(gp(g, esp), t16);
        /* 868083 mov eax, dword ptr [edx + 8*ebp + 0x4] */
        eax = rd32(g + (uint32_t)(edx + 8*ebp + 0x4u));
        /* 868087 push eax */
        const uint32_t t17 = eax;
        esp -= 4; wr32(gp(g, esp), t17);
        /* 868088 push ebx */
        const uint32_t t18 = ebx;
        esp -= 4; wr32(gp(g, esp), t18);
        /* 868089 call 0xfeed0010 */
        CALL(sub_feed0010, 0xfeed0010u, 0x86808bu, 0, 0);
        /* 86808b pop edi */
        const uint32_t t19 = rd32(gp(g, esp));
        esp += 4;
        edi = t19;
        /* 86808c pop esi */
        const uint32_t t20 = rd32(gp(g, esp));
        esp += 4;
        esi = t20;
        /* 86808d pop ebp */
        const uint32_t t21 = rd32(gp(g, esp));
        esp += 4;
        ebp = t21;
        /* 86808e pop ebx */
        const uint32_t t22 = rd32(gp(g, esp));
        esp += 4;
        ebx = t22;
        /* 86808f ret 0x1c */
        esp += 4 + 0x1c;
        goto out;
        L_868025: COVX(0x868025);
        /* 868025 cmp dword ptr [esp + 0x2c], edi */
        const uint32_t t23 = rd32((gp(g, esp) + 0x2c));
        const uint32_t t24 = edi;
        /* 868029 jle 0x868068 */
        if ((int32_t)t23 <= (int32_t)t24) {
        fl_z = (uint32_t)t23 == (uint32_t)t24; fl_s = ((int32_t)(uint32_t)(t23 - t24) < 0);
        goto L_868068;
        }
        fl_z = (uint32_t)t23 == (uint32_t)t24; fl_s = ((int32_t)(uint32_t)(t23 - t24) < 0);
        goto L_86802b;
        L_868005: COVX(0x868005);
        /* 868005 mov dword ptr [ebx + 0x60], esi */
        wr32((gp(g, ebx) + 0x60), esi);
        /* 868008 jmp 0x86801d */
        goto L_86801d;
        L_86802b: COVX(0x86802b);
        /* 86802b mov esi, ebx */
        esi = ebx;
        /* 86802d call 0x8683b0 */
        CALL(sub_8683b0, 0x8683b0u, 0x868032u, 0, 0);
        /* 868032 mov ecx, dword ptr [esp + 0x18] */
        ecx = rd32((gp(g, esp) + 0x18));
        /* 868036 mov edx, dword ptr [esp + 0x28] */
        edx = rd32((gp(g, esp) + 0x28));
        /* 86803a mov ebx, dword ptr [ebx + 0x38] */
        ebx = rd32((gp(g, ebx) + 0x38));
        /* 86803d mov eax, dword ptr [ebx] */
        eax = rd32(gp(g, ebx));
        /* 86803f mov eax, dword ptr [eax + 0x148] */
        eax = rd32((gp(g, eax) + 0x148));
        /* 868045 push ecx */
        const uint32_t t25 = ecx;
        esp -= 4; wr32(gp(g, esp), t25);
        /* 868046 mov ecx, dword ptr [esp + 0x24] */
        ecx = rd32((gp(g, esp) + 0x24));
        /* 86804a push edx */
        const uint32_t t26 = edx;
        esp -= 4; wr32(gp(g, esp), t26);
        /* 86804b mov edx, dword ptr [esp + 0x24] */
        edx = rd32((gp(g, esp) + 0x24));
        /* 86804f push ecx */
        const uint32_t t27 = ecx;
        esp -= 4; wr32(gp(g, esp), t27);
        /* 868050 mov ecx, dword ptr [0x174c1d4] */
        ecx = rd32(g + (uint32_t)(0x174c1d4u));
        /* 868056 push 0x0 */
        const uint32_t t28 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t28);
        /* 868058 push edx */
        const uint32_t t29 = edx;
        esp -= 4; wr32(gp(g, esp), t29);
        /* 868059 mov edx, dword ptr [ecx + 8*ebp + 0x4] */
        edx = rd32(g + (uint32_t)(ecx + 8*ebp + 0x4u));
        /* 86805d push edx */
        const uint32_t t30 = edx;
        esp -= 4; wr32(gp(g, esp), t30);
        /* 86805e push ebx */
        const uint32_t t31 = ebx;
        esp -= 4; wr32(gp(g, esp), t31);
        /* 86805f call 0xfeed0000 */
        CALL(sub_feed0000, 0xfeed0000u, 0x868061u, 0, 0);
        /* 868061 pop edi */
        const uint32_t t32 = rd32(gp(g, esp));
        esp += 4;
        edi = t32;
        /* 868062 pop esi */
        const uint32_t t33 = rd32(gp(g, esp));
        esp += 4;
        esi = t33;
        /* 868063 pop ebp */
        const uint32_t t34 = rd32(gp(g, esp));
        esp += 4;
        ebp = t34;
        /* 868064 pop ebx */
        const uint32_t t35 = rd32(gp(g, esp));
        esp += 4;
        ebx = t35;
        /* 868065 ret 0x1c */
        esp += 4 + 0x1c;
        goto out;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_867fb0_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_867fb0(s, g, SELF, 0); }
void *sub_867fb0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x867FB0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (__builtin_expect(pc24(s), 1)) body_867fb0(s, g, SELF, 1); else body_867fb0_pc53(s, g, SELF);
    NCOUNT(sa2v_native_logic_calls[12]);
    return memory;
}
static inline __attribute__((always_inline)) void body_42d6d0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_42d6d0: COVX(0x42d6d0);
        /* 42d6d0 push esi */
        const uint32_t t0 = esi;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 42d6d1 push edi */
        const uint32_t t1 = edi;
        esp -= 4; wr32(gp(g, esp), t1);
        /* 42d6d2 mov edi, ecx */
        edi = ecx;
        /* 42d6d4 mov ecx, dword ptr [0x2670544] */
        ecx = rd32(g + (uint32_t)(0x2670544u));
        /* 42d6da mov edx, dword ptr [ecx + 0x20] */
        edx = rd32((gp(g, ecx) + 0x20));
        /* 42d6dd mov ecx, dword ptr [edx] */
        ecx = rd32(gp(g, edx));
        /* 42d6df lea eax, [eax + 2*eax] */
        eax = (uint32_t)(eax + 2*eax);
        /* 42d6e2 mov esi, dword ptr [ecx + 4*eax + 0x8] */
        esi = rd32(g + (uint32_t)(ecx + 4*eax + 0x8u));
        /* 42d6e6 mov eax, dword ptr [esi + 0xc] */
        eax = rd32((gp(g, esi) + 0xc));
        /* 42d6e9 mov edx, dword ptr [eax + 0x1c] */
        edx = rd32((gp(g, eax) + 0x1c));
        /* 42d6ec add eax, 0x4 */
        const uint32_t t2 = (uint32_t)(eax + 0x4u);
        eax = t2;
        /* 42d6ef mov ecx, edx */
        ecx = edx;
        /* 42d6f1 shr ecx, 0x1f */
        const uint32_t t3 = (uint32_t)(ecx >> 31);
        ecx = t3;
        /* 42d6f4 test edx, 0x8000 */
        const uint32_t t4 = (edx & 0x8000u);
        /* 42d6fa mov edx, dword ptr [eax + 0x1c] */
        edx = rd32((gp(g, eax) + 0x1c));
        /* 42d6fd mov dword ptr [0x1a55840], eax */
        wr32(g + (uint32_t)(0x1a55840u), eax);
        /* 42d702 mov eax, 0x1 */
        eax = 0x1u;
        /* 42d707 je 0x42d714 */
        if (t4 == 0) {
        fl_z = t4 == 0; fl_s = ((int32_t)t4 < 0);
        goto L_42d714;
        }
        fl_z = t4 == 0; fl_s = ((int32_t)t4 < 0);
        goto L_42d709;
        L_42d714: COVX(0x42d714);
        /* 42d714 mov dword ptr [0x1934880], 0xffffffff */
        wr32(g + (uint32_t)(0x1934880u), 0xffffffffu);
        goto L_42d71e;
        L_42d709: COVX(0x42d709);
        /* 42d709 mov esi, dword ptr [esi + 0x8] */
        esi = rd32((gp(g, esi) + 0x8));
        /* 42d70c mov dword ptr [0x1934880], esi */
        wr32(g + (uint32_t)(0x1934880u), esi);
        /* 42d712 jmp 0x42d71e */
        goto L_42d71e;
        L_42d71e: COVX(0x42d71e);
        /* 42d71e mov dword ptr [0x1934874], eax */
        wr32(g + (uint32_t)(0x1934874u), eax);
        /* 42d723 mov dword ptr [0x1934878], eax */
        wr32(g + (uint32_t)(0x1934878u), eax);
        /* 42d728 xor eax, eax */
        eax = 0u;
        /* 42d72a test ecx, ecx */
        const uint32_t t5 = (ecx & ecx);
        /* 42d72c mov ecx, dword ptr [esp + 0xc] */
        ecx = rd32((gp(g, esp) + 0xc));
        /* 42d730 setne al */
        eax = (eax & ~(0xFFu << 0)) | ((((uint32_t)!(t5 == 0)) & 0xFFu) << 0);
        /* 42d733 mov dword ptr [0x1934868], edx */
        wr32(g + (uint32_t)(0x1934868u), edx);
        /* 42d739 mov edx, dword ptr [4*ecx + 0x174b310] */
        edx = rd32(g + (uint32_t)(4*ecx + 0x174b310u));
        /* 42d740 mov dword ptr [0x1934870], edi */
        wr32(g + (uint32_t)(0x1934870u), edi);
        /* 42d746 push edx */
        const uint32_t t6 = edx;
        esp -= 4; wr32(gp(g, esp), t6);
        /* 42d747 mov edi, 0x1934868 */
        edi = 0x1934868u;
        /* 42d74c mov dword ptr [0x193486c], ebx */
        wr32(g + (uint32_t)(0x193486cu), ebx);
        /* 42d752 mov dword ptr [0x193487c], eax */
        wr32(g + (uint32_t)(0x193487cu), eax);
        /* 42d757 call 0x41fa60 */
        CALL(sub_41fa60, 0x41fa60u, 0x42d75cu, 0, 0);
        /* 42d75c add esp, 0x4 */
        const uint32_t t7 = (uint32_t)(esp + 0x4u);
        esp = t7;
        /* 42d75f pop edi */
        const uint32_t t8 = rd32(gp(g, esp));
        esp += 4;
        edi = t8;
        /* 42d760 pop esi */
        const uint32_t t9 = rd32(gp(g, esp));
        esp += 4;
        esi = t9;
        /* 42d761 ret  */
        esp += 4;
        goto out;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_42d6d0_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_42d6d0(s, g, SELF, 0); }
void *sub_42d6d0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x42D6D0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (__builtin_expect(pc24(s), 1)) body_42d6d0(s, g, SELF, 1); else body_42d6d0_pc53(s, g, SELF);
    NCOUNT(sa2v_native_logic_calls[13]);
    return memory;
}
static inline __attribute__((always_inline)) void body_424350(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_424350: COVX(0x424350);
        /* 424350 push ebp */
        const uint32_t t0 = ebp;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 424351 mov ebp, esp */
        ebp = esp;
        /* 424353 and esp, -0x8 */
        const uint32_t t1 = (uint32_t)(esp & 0xfffffff8u);
        esp = t1;
        /* 424356 sub esp, 0xc4 */
        const uint32_t t2 = (uint32_t)(esp - 0xc4u);
        const uint32_t t3 = esp;
        esp = t2;
        /* 42435c push ebx */
        const uint32_t t4 = ebx;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 42435d push esi */
        const uint32_t t5 = esi;
        esp -= 4; wr32(gp(g, esp), t5);
        /* 42435e mov esi, eax */
        esi = eax;
        /* 424360 push edi */
        const uint32_t t6 = edi;
        esp -= 4; wr32(gp(g, esp), t6);
        /* 424361 lea eax, [esp + 0x10] */
        eax = (uint32_t)(esp + 0x10u);
        /* 424365 mov edx, esi */
        edx = esi;
        /* 424367 call 0x424fb0 */
        CALL(sub_424fb0, 0x424fb0u, 0x42436cu, 0, 0);
        /* 42436c lea ebx, [esp + 0x50] */
        ebx = (uint32_t)(esp + 0x50u);
        /* 424370 lea ecx, [esp + 0x10] */
        ecx = (uint32_t)(esp + 0x10u);
        /* 424374 call 0x424ff0 */
        CALL(sub_424ff0, 0x424ff0u, 0x424379u, 0, 0);
        /* 424379 lea eax, [esp + 0x90] */
        eax = (uint32_t)(esp + 0x90u);
        /* 424380 mov edx, ebx */
        edx = ebx;
        /* 424382 call 0x424fb0 */
        CALL(sub_424fb0, 0x424fb0u, 0x424387u, 0, 0);
        /* 424387 mov ecx, dword ptr [0x1a557c0] */
        ecx = rd32(g + (uint32_t)(0x1a557c0u));
        /* 42438d mov eax, dword ptr [ecx] */
        eax = rd32(gp(g, ecx));
        /* 42438f mov eax, dword ptr [eax + 0xf0] */
        eax = rd32((gp(g, eax) + 0xf0));
        /* 424395 lea edx, [esp + 0x10] */
        edx = (uint32_t)(esp + 0x10u);
        /* 424399 push edx */
        const uint32_t t7 = edx;
        esp -= 4; wr32(gp(g, esp), t7);
        /* 42439a push 0x0 */
        const uint32_t t8 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t8);
        /* 42439c push 0x0 */
        const uint32_t t9 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t9);
        /* 42439e call 0xfeed0000 */
        CALL(sub_feed0000, 0xfeed0000u, 0x4243a0u, 0, 0);
        /* 4243a0 mov ecx, dword ptr [0x1a557c0] */
        ecx = rd32(g + (uint32_t)(0x1a557c0u));
        /* 4243a6 mov edx, dword ptr [ecx] */
        edx = rd32(gp(g, ecx));
        /* 4243a8 mov edx, dword ptr [edx + 0xf0] */
        edx = rd32((gp(g, edx) + 0xf0));
        /* 4243ae lea eax, [esp + 0x10] */
        eax = (uint32_t)(esp + 0x10u);
        /* 4243b2 push eax */
        const uint32_t t10 = eax;
        esp -= 4; wr32(gp(g, esp), t10);
        /* 4243b3 push 0x64 */
        const uint32_t t11 = 0x64u;
        esp -= 4; wr32(gp(g, esp), t11);
        /* 4243b5 push 0x1 */
        const uint32_t t12 = 0x1u;
        esp -= 4; wr32(gp(g, esp), t12);
        /* 4243b7 call 0xfeed0020 */
        CALL(sub_feed0020, 0xfeed0020u, 0x4243b9u, 0, 0);
        /* 4243b9 mov ecx, dword ptr [0x1a557c0] */
        ecx = rd32(g + (uint32_t)(0x1a557c0u));
        /* 4243bf mov eax, dword ptr [ecx] */
        eax = rd32(gp(g, ecx));
        /* 4243c1 mov eax, dword ptr [eax + 0xf0] */
        eax = rd32((gp(g, eax) + 0xf0));
        /* 4243c7 lea edx, [esp + 0x90] */
        edx = (uint32_t)(esp + 0x90u);
        /* 4243ce push edx */
        const uint32_t t13 = edx;
        esp -= 4; wr32(gp(g, esp), t13);
        /* 4243cf push 0xc */
        const uint32_t t14 = 0xcu;
        esp -= 4; wr32(gp(g, esp), t14);
        /* 4243d1 push 0x0 */
        const uint32_t t15 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t15);
        /* 4243d3 call 0xfeed0000 */
        CALL(sub_feed0000, 0xfeed0000u, 0x4243d5u, 0, 0);
        /* 4243d5 mov edi, dword ptr [ebp + 0x8] */
        edi = rd32((gp(g, ebp) + 0x8));
        /* 4243d8 add edi, 0x328 */
        const uint32_t t16 = (uint32_t)(edi + 0x328u);
        edi = t16;
        /* 4243de mov ecx, 0x10 */
        ecx = 0x10u;
        /* 4243e3 rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 4243e5 pop edi */
        const uint32_t t17 = rd32(gp(g, esp));
        esp += 4;
        edi = t17;
        /* 4243e6 pop esi */
        const uint32_t t18 = rd32(gp(g, esp));
        esp += 4;
        esi = t18;
        /* 4243e7 pop ebx */
        const uint32_t t19 = rd32(gp(g, esp));
        esp += 4;
        ebx = t19;
        /* 4243e8 mov esp, ebp */
        esp = ebp;
        /* 4243ea pop ebp */
        const uint32_t t20 = rd32(gp(g, esp));
        esp += 4;
        ebp = t20;
        /* 4243eb ret 0x4 */
        esp += 4 + 0x4;
        goto out;
    
out:
    X86C_EPILOGUE
}
/* dl_obj (sa2v_dlobj.c): deferred model-matrix uploads at the 0x42D340 / 0x42D500 sites; NULL when that file is not linked */
int (*sa2v_dlo_hook)(u8 *s, u8 *g, int post);
static __attribute__((noinline, cold)) void body_424350_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_424350(s, g, SELF, 0); }
void *sub_424350(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x424350U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    int (*const hk)(u8 *, u8 *, int) = sa2v_dlo_hook;
    if (hk && hk(s, g, 0)) return memory;
    if (__builtin_expect(pc24(s), 1)) body_424350(s, g, SELF, 1); else body_424350_pc53(s, g, SELF);
    if (hk) hk(s, g, 1);
    NCOUNT(sa2v_native_logic_calls[14]);
    return memory;
}
static inline __attribute__((always_inline)) void body_424fb0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_424fb0: COVX(0x424fb0);
        /* 424fb0 push esi */
        const uint32_t t0 = esi;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 424fb1 add edx, 0x20 */
        const uint32_t t1 = (uint32_t)(edx + 0x20u);
        edx = t1;
        /* 424fb4 lea ecx, [eax + 0x8] */
        ecx = (uint32_t)(eax + 0x8u);
        /* 424fb7 mov esi, 0x4 */
        esi = 0x4u;
        /* 424fbc lea esp, [esp] */
        esp = (uint32_t)(esp);
        fl_z = t1 == 0; fl_s = ((int32_t)t1 < 0);
        goto L_424fc0;
        L_424fc0: COVX(0x424fc0);
        /* 424fc0 fld dword ptr [edx - 0x20] */
        const double t2 = (double)ldf((gp(g, edx) - 0x20));
        /* 424fc3 add ecx, 0x10 */
        const uint32_t t3 = (uint32_t)(ecx + 0x10u);
        ecx = t3;
        /* 424fc6 fstp dword ptr [ecx - 0x18] */
        stf((gp(g, ecx) - 0x18), (float)t2);
        /* 424fc9 add edx, 0x4 */
        const uint32_t t4 = (uint32_t)(edx + 0x4u);
        edx = t4;
        /* 424fcc sub esi, 0x1 */
        const uint32_t t5 = (uint32_t)(esi - 0x1u);
        const uint32_t t6 = esi;
        esi = t5;
        /* 424fcf fld dword ptr [edx - 0x14] */
        const double t7 = (double)ldf((gp(g, edx) - 0x14));
        /* 424fd2 fstp dword ptr [ecx - 0x14] */
        stf((gp(g, ecx) - 0x14), (float)t7);
        /* 424fd5 fld dword ptr [edx - 0x4] */
        const double t8 = (double)ldf((gp(g, edx) - 0x4));
        /* 424fd8 fstp dword ptr [ecx - 0x10] */
        stf((gp(g, ecx) - 0x10), (float)t8);
        /* 424fdb fld dword ptr [edx + 0xc] */
        const double t9 = (double)ldf((gp(g, edx) + 0xc));
        /* 424fde fstp dword ptr [ecx - 0xc] */
        stf((gp(g, ecx) - 0xc), (float)t9);
        /* 424fe1 jne 0x424fc0 */
        if (t5 != 0) {
        fl_z = t5 == 0; fl_s = ((int32_t)t5 < 0);
        goto L_424fc0;
        }
        fl_z = t5 == 0; fl_s = ((int32_t)t5 < 0);
        goto L_424fe3;
        L_424fe3: COVX(0x424fe3);
        /* 424fe3 pop esi */
        const uint32_t t10 = rd32(gp(g, esp));
        esp += 4;
        esi = t10;
        /* 424fe4 ret  */
        esp += 4;
        goto out;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_424fb0_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_424fb0(s, g, SELF, 0); }
void *sub_424fb0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x424FB0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (__builtin_expect(pc24(s), 1)) body_424fb0(s, g, SELF, 1); else body_424fb0_pc53(s, g, SELF);
    NCOUNT(sa2v_native_logic_calls[15]);
    return memory;
}
static inline __attribute__((always_inline)) void body_426ba0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_426ba0: COVX(0x426ba0);
        /* 426ba0 test eax, eax */
        const uint32_t t0 = (eax & eax);
        /* 426ba2 je 0x426bea */
        if (t0 == 0) {
        fl_z = t0 == 0; fl_s = ((int32_t)t0 < 0);
        goto L_426bea;
        }
        fl_z = t0 == 0; fl_s = ((int32_t)t0 < 0);
        goto L_426ba4;
        L_426bea: COVX(0x426bea);
        /* 426bea ret  */
        esp += 4;
        goto out;
        L_426ba4: COVX(0x426ba4);
        /* 426ba4 fld dword ptr [ecx] */
        const double t1 = (double)ldf(gp(g, ecx));
        /* 426ba6 fstp dword ptr [eax] */
        stf(gp(g, eax), (float)t1);
        /* 426ba8 fld dword ptr [ecx + 0x10] */
        const double t2 = (double)ldf((gp(g, ecx) + 0x10));
        /* 426bab fstp dword ptr [eax + 0x4] */
        stf((gp(g, eax) + 0x4), (float)t2);
        /* 426bae fld dword ptr [ecx + 0x20] */
        const double t3 = (double)ldf((gp(g, ecx) + 0x20));
        /* 426bb1 fstp dword ptr [eax + 0x8] */
        stf((gp(g, eax) + 0x8), (float)t3);
        /* 426bb4 fld dword ptr [ecx + 0x30] */
        const double t4 = (double)ldf((gp(g, ecx) + 0x30));
        /* 426bb7 fstp dword ptr [eax + 0xc] */
        stf((gp(g, eax) + 0xc), (float)t4);
        /* 426bba fld dword ptr [ecx + 0x4] */
        const double t5 = (double)ldf((gp(g, ecx) + 0x4));
        /* 426bbd fstp dword ptr [eax + 0x10] */
        stf((gp(g, eax) + 0x10), (float)t5);
        /* 426bc0 fld dword ptr [ecx + 0x14] */
        const double t6 = (double)ldf((gp(g, ecx) + 0x14));
        /* 426bc3 fstp dword ptr [eax + 0x14] */
        stf((gp(g, eax) + 0x14), (float)t6);
        /* 426bc6 fld dword ptr [ecx + 0x24] */
        const double t7 = (double)ldf((gp(g, ecx) + 0x24));
        /* 426bc9 fstp dword ptr [eax + 0x18] */
        stf((gp(g, eax) + 0x18), (float)t7);
        /* 426bcc fld dword ptr [ecx + 0x34] */
        const double t8 = (double)ldf((gp(g, ecx) + 0x34));
        /* 426bcf fstp dword ptr [eax + 0x1c] */
        stf((gp(g, eax) + 0x1c), (float)t8);
        /* 426bd2 fld dword ptr [ecx + 0x8] */
        const double t9 = (double)ldf((gp(g, ecx) + 0x8));
        /* 426bd5 fstp dword ptr [eax + 0x20] */
        stf((gp(g, eax) + 0x20), (float)t9);
        /* 426bd8 fld dword ptr [ecx + 0x18] */
        const double t10 = (double)ldf((gp(g, ecx) + 0x18));
        /* 426bdb fstp dword ptr [eax + 0x24] */
        stf((gp(g, eax) + 0x24), (float)t10);
        /* 426bde fld dword ptr [ecx + 0x28] */
        const double t11 = (double)ldf((gp(g, ecx) + 0x28));
        /* 426be1 fstp dword ptr [eax + 0x28] */
        stf((gp(g, eax) + 0x28), (float)t11);
        /* 426be4 fld dword ptr [ecx + 0x38] */
        const double t12 = (double)ldf((gp(g, ecx) + 0x38));
        /* 426be7 fstp dword ptr [eax + 0x2c] */
        stf((gp(g, eax) + 0x2c), (float)t12);
        goto L_426bea;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_426ba0_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_426ba0(s, g, SELF, 0); }
void *sub_426ba0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x426BA0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (__builtin_expect(pc24(s), 1)) body_426ba0(s, g, SELF, 1); else body_426ba0_pc53(s, g, SELF);
    NCOUNT(sa2v_native_logic_calls[16]);
    return memory;
}
static inline __attribute__((always_inline)) void body_42b5a0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_42b5a0: COVX(0x42b5a0);
        /* 42b5a0 push ebp */
        const uint32_t t0 = ebp;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 42b5a1 mov ebp, esp */
        ebp = esp;
        /* 42b5a3 and esp, -0x8 */
        const uint32_t t1 = (uint32_t)(esp & 0xfffffff8u);
        esp = t1;
        /* 42b5a6 sub esp, 0xa0 */
        const uint32_t t2 = (uint32_t)(esp - 0xa0u);
        const uint32_t t3 = esp;
        esp = t2;
        /* 42b5ac test dword ptr [0x25f02d8], 0x100 */
        const uint32_t t4 = (rd32(g + (uint32_t)(0x25f02d8u)) & 0x100u);
        /* 42b5b6 push esi */
        const uint32_t t5 = esi;
        esp -= 4; wr32(gp(g, esp), t5);
        /* 42b5b7 push edi */
        const uint32_t t6 = edi;
        esp -= 4; wr32(gp(g, esp), t6);
        /* 42b5b8 je 0x42b5d9 */
        if (t4 == 0) {
        fl_z = t4 == 0; fl_s = ((int32_t)t4 < 0);
        goto L_42b5d9;
        }
        fl_z = t4 == 0; fl_s = ((int32_t)t4 < 0);
        goto L_42b5ba;
        L_42b5d9: COVX(0x42b5d9);
        if (__builtin_expect(&sa2v_objbake_scope != NULL && sa2v_objbake_scope != 0, 0) && sa2v_objbake_part(g, ebx)) { eax = 1; esi = ebx; goto L_42b6eb; }   /* obj_bake 8 (TEST ONLY ceiling): parts after the first of a 0x76F060 copy take the stock culled exit */
        if (__builtin_expect(sa2v_land_mgr != 0, 0) && sa2v_lm_skip(s, g, esp, ebp, ebx, p24)) {   /* land_mgr: a model with no set in this pass */
            wr32(g + 0x025F02D8u, rd32(g + 0x025F02D8u) & 0xFFEFFFFFu);   /* the chain's flag clear (42b6c5) */
            eax = esp + 0x8u; ecx = 0; esi = esp + 0x48u; edi = 0x1af1520u;   /* as the chain leaves them (as land_fold) */
            goto L_42b6dd_lf;
        }
        if (__builtin_expect(sa2v_land_fold != 0, 0) && sa2v_lf_42b5a0(s, g, esp, p24)) {   /* land-elim: the chain up to 0x42B6DD natively */
            eax = esp + 0x8u; ecx = 0; esi = esp + 0x48u; edi = 0x1af1520u;
            if (sa2v_lf_42bff0(g)) { eax = 1; goto L_42b6e2_lf; }
            goto L_42b6dd_lf;
        }
        /* 42b5d9 mov ecx, dword ptr [0x1a557fc] */
        ecx = rd32(g + (uint32_t)(0x1a557fcu));
        /* 42b5df push 0x0 */
        const uint32_t t7 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t7);
        /* 42b5e1 call 0x41fde0 */
        CALL(sub_41fde0, 0x41fde0u, 0x42b5e6u, 0, 0);
        /* 42b5e6 mov ecx, dword ptr [0x1a557fc] */
        ecx = rd32(g + (uint32_t)(0x1a557fcu));
        /* 42b5ec lea eax, [esp + 0xc] */
        eax = (uint32_t)(esp + 0xcu);
        /* 42b5f0 add esp, 0x4 */
        const uint32_t t8 = (uint32_t)(esp + 0x4u);
        esp = t8;
        /* 42b5f3 push eax */
        const uint32_t t9 = eax;
        esp -= 4; wr32(gp(g, esp), t9);
        /* 42b5f4 call 0x427040 */
        CALL(sub_427040, 0x427040u, 0x42b5f9u, 0, 0);
        /* 42b5f9 add esp, 0x4 */
        const uint32_t t10 = (uint32_t)(esp + 0x4u);
        esp = t10;
        /* 42b5fc lea eax, [esp + 0x78] */
        eax = (uint32_t)(esp + 0x78u);
        /* 42b600 lea ecx, [esp + 0x8] */
        ecx = (uint32_t)(esp + 0x8u);
        /* 42b604 call 0x427090 */
        CALL(sub_427090, 0x427090u, 0x42b609u, 0, 0);
        /* 42b609 mov ecx, eax */
        ecx = eax;
        /* 42b60b lea eax, [esp + 0x8] */
        eax = (uint32_t)(esp + 0x8u);
        /* 42b60f call 0x426bf0 */
        CALL(sub_426bf0, 0x426bf0u, 0x42b614u, 0, 0);
        /* 42b614 fld dword ptr [0xe9923c] */
        const double t11 = (double)ldf(g + (uint32_t)(0xe9923cu));
        /* 42b61a fst dword ptr [esp + 0x48] */
        stf((gp(g, esp) + 0x48), (float)t11);
        /* 42b61e mov esi, eax */
        esi = eax;
        /* 42b620 fld dword ptr [0x8af004] */
        const double t12 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 42b626 mov ecx, 0x10 */
        ecx = 0x10u;
        /* 42b62b fst dword ptr [esp + 0x4c] */
        stf((gp(g, esp) + 0x4c), (float)t12);
        /* 42b62f mov edi, 0x1af1160 */
        edi = 0x1af1160u;
        /* 42b634 fst dword ptr [esp + 0x50] */
        stf((gp(g, esp) + 0x50), (float)t12);
        /* 42b638 rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 42b63a fst dword ptr [esp + 0x54] */
        stf((gp(g, esp) + 0x54), (float)t12);
        /* 42b63e fst dword ptr [esp + 0x58] */
        stf((gp(g, esp) + 0x58), (float)t12);
        /* 42b642 fst dword ptr [esp + 0x60] */
        stf((gp(g, esp) + 0x60), (float)t12);
        /* 42b646 fst dword ptr [esp + 0x64] */
        stf((gp(g, esp) + 0x64), (float)t12);
        /* 42b64a fst dword ptr [esp + 0x68] */
        stf((gp(g, esp) + 0x68), (float)t12);
        /* 42b64e fst dword ptr [esp + 0x6c] */
        stf((gp(g, esp) + 0x6c), (float)t12);
        /* 42b652 fst dword ptr [esp + 0x70] */
        stf((gp(g, esp) + 0x70), (float)t12);
        /* 42b656 fst dword ptr [esp + 0x74] */
        stf((gp(g, esp) + 0x74), (float)t12);
        /* 42b65a fxch st(1) */
        /* 42b65c fstp dword ptr [esp + 0x5c] */
        stf((gp(g, esp) + 0x5c), (float)t11);
        /* 42b660 fld1  */
        /* 42b662 lea edx, [esp + 0x78] */
        edx = (uint32_t)(esp + 0x78u);
        /* 42b666 fst dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)1.0);
        /* 42b66a mov ecx, edx */
        ecx = edx;
        /* 42b66c fxch st(1) */
        /* 42b66e lea eax, [esp + 0x48] */
        eax = (uint32_t)(esp + 0x48u);
        /* 42b672 fst dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t12);
        /* 42b676 fst dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t12);
        /* 42b67a fld dword ptr [0x165dfd4] */
        const double t13 = (double)ldf(g + (uint32_t)(0x165dfd4u));
        /* 42b680 fst dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t13);
        /* 42b684 fstp dword ptr [esp + 0x24] */
        stf((gp(g, esp) + 0x24), (float)t13);
        /* 42b688 fst dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t12);
        /* 42b68c fst dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t12);
        /* 42b690 fst dword ptr [esp + 0x28] */
        stf((gp(g, esp) + 0x28), (float)t12);
        /* 42b694 fstp dword ptr [esp + 0x2c] */
        stf((gp(g, esp) + 0x2c), (float)t12);
        /* 42b698 fst dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)1.0);
        /* 42b69c fst dword ptr [esp + 0x30] */
        stf((gp(g, esp) + 0x30), (float)1.0);
        /* 42b6a0 fstp dword ptr [esp + 0x34] */
        stf((gp(g, esp) + 0x34), (float)1.0);
        /* 42b6a4 call 0x426e40 */
        CALL(sub_426e40, 0x426e40u, 0x42b6a9u, 0, 0);
        /* 42b6a9 lea edx, [esp + 0x78] */
        edx = (uint32_t)(esp + 0x78u);
        /* 42b6ad mov ecx, edx */
        ecx = edx;
        /* 42b6af lea eax, [esp + 0x8] */
        eax = (uint32_t)(esp + 0x8u);
        /* 42b6b3 call 0x426e40 */
        CALL(sub_426e40, 0x426e40u, 0x42b6b8u, 0, 0);
        /* 42b6b8 lea ecx, [esp + 0x78] */
        ecx = (uint32_t)(esp + 0x78u);
        /* 42b6bc lea eax, [esp + 0x8] */
        eax = (uint32_t)(esp + 0x8u);
        /* 42b6c0 call 0x426bf0 */
        CALL(sub_426bf0, 0x426bf0u, 0x42b6c5u, 0, 0);
        /* 42b6c5 and dword ptr [0x25f02d8], 0xffefffff */
        const uint32_t t14 = (uint32_t)(rd32(g + (uint32_t)(0x25f02d8u)) & 0xffefffffu);
        wr32(g + (uint32_t)(0x25f02d8u), t14);
        /* 42b6cf mov esi, eax */
        esi = eax;
        /* 42b6d1 mov ecx, 0x10 */
        ecx = 0x10u;
        /* 42b6d6 mov edi, 0x1af14e0 */
        edi = 0x1af14e0u;
        /* 42b6db rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        L_42b6dd_lf:
        if (__builtin_expect(sa2v_land_fold >= 5, 0)) sa2v_lf_42b5a0_check(g, esp);   /* land-elim verify modes */
        /* 42b6dd call 0x42bff0 */
        CALL(sub_42bff0, 0x42bff0u, 0x42b6e2u, 0, 0);
        L_42b6e2_lf:
#if !defined(__vita__)
        mbc_call(g, rd32(gp(g, ebp + 4u)), ebx);   /* host census (SA2V_MBK_CENSUS=1) */
        const double mbc_t0 = mbc_on > 0 ? mbc_now() : 0.0;
#endif
        if (__builtin_expect(sa2v_mbk_ceil != 0, 0) && sa2v_mbk_ceil_mode == 2 && mbk_skip(rd32(gp(g, ebp + 4u)))) goto L_42b6eb;   /* TEST ONLY ceiling probe: model draw skipped */
        if (__builtin_expect(sa2v_mbake != 0, 0)) { uint32_t rx_[3]; sa2v_mbake_ret = rd32(gp(g, ebp + 4u)); if (sa2v_mbake_pre(s, g, mbk_class(rd32(gp(g, ebp + 4u))), ebx, esp, rx_)) { eax = rx_[0]; ecx = rx_[1]; edx = rx_[2]; goto L_42b6eb; } }   /* model bake: replayed */
        /* 42b6e2 push ebx */
        const uint32_t t15 = ebx;
        esp -= 4; wr32(gp(g, esp), t15);
        /* 42b6e3 call 0x42bed0 */
#if !defined(__vita__)
        if (sa2v_mbka_begin && mbc_on > 0) sa2v_mbka_begin(g, mbk_class(rd32(gp(g, ebp + 4u))), ebx, esp);   /* access census (SA2V_MBK_ACC=1) */
#endif
        CALL(sub_42bed0, 0x42bed0u, 0x42b6e8u, 0, 0);
        if (__builtin_expect(&sa2v_objbake_scope != NULL && sa2v_objbake_scope != 0, 0)) sa2v_objbake_after(g);   /* obj_bake 1: the merged groups right after part 0 */
        if (__builtin_expect(sa2v_mbake != 0, 0)) sa2v_mbake_post(s, g, eax, ecx, edx);
#if !defined(__vita__)
        if (sa2v_mbka_end) sa2v_mbka_end();
        mbc_done(mbc_t0);
#endif
        /* 42b6e8 add esp, 0x4 */
        const uint32_t t16 = (uint32_t)(esp + 0x4u);
        esp = t16;
        fl_z = t16 == 0; fl_s = ((int32_t)t16 < 0);
        goto L_42b6eb;
        L_42b5ba: COVX(0x42b5ba);
        /* 42b5ba fld dword ptr [0x8af004] */
        const double t17 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 42b5c0 fcomp dword ptr [ebx + 0x20] */
        const unsigned t18 = cmpcc(t17, (double)ldf((gp(g, ebx) + 0x20)));
        /* 42b5c3 fnstsw ax */
        ax_sw = swbase | t18 | (((top0 - 0u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 42b5c5 test ah, 0x5 */
        /* 42b5c8 jp 0x42b5d9 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_42b5d9;
        }
        goto L_42b5ca;
        L_42b6eb: COVX(0x42b6eb);
        if (__builtin_expect(sa2v_lm_probe != 0, 0)) sa2v_lm_probe_at(g, ebp);   /* land_mgr host proof probe */
        /* 42b6eb pop edi */
        const uint32_t t19 = rd32(gp(g, esp));
        esp += 4;
        edi = t19;
        /* 42b6ec pop esi */
        const uint32_t t20 = rd32(gp(g, esp));
        esp += 4;
        esi = t20;
        /* 42b6ed mov esp, ebp */
        esp = ebp;
        /* 42b6ef pop ebp */
        const uint32_t t21 = rd32(gp(g, esp));
        esp += 4;
        ebp = t21;
        /* 42b6f0 ret  */
        esp += 4;
        goto out;
        L_42b5ca: COVX(0x42b5ca);
        /* 42b5ca mov esi, ebx */
        esi = ebx;
        /* 42b5cc call 0x42b400 */
        CALL(sub_42b400, 0x42b400u, 0x42b5d1u, 0, 0);
        /* 42b5d1 test eax, eax */
        const uint32_t t22 = (eax & eax);
        /* 42b5d3 jne 0x42b6eb */
        if (t22 != 0) {
        fl_z = t22 == 0; fl_s = ((int32_t)t22 < 0);
        if (__builtin_expect(sa2v_land_mgr != 0, 0)) sa2v_lm_culled(s, g, esp);   /* land_mgr check */
        goto L_42b6eb;
        }
        fl_z = t22 == 0; fl_s = ((int32_t)t22 < 0);
        goto L_42b5d9;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_42b5a0_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_42b5a0(s, g, SELF, 0); }
void *sub_42b5a0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x42B5A0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (__builtin_expect(sa2v_mbk_ceil != 0, 0) && sa2v_mbk_ceil_mode == 1) {   /* TEST ONLY ceiling probe: the whole call skipped (ret) */
        const uint32_t esp_ = rd32(s + N_ESP);
        if (mbk_skip(rd32(gp(g, esp_)))) { wr32(s + N_ESP, esp_ + 4u); return memory; }
    }
    if (__builtin_expect(pc24(s), 1)) body_42b5a0(s, g, SELF, 1); else body_42b5a0_pc53(s, g, SELF);
    NCOUNT(sa2v_native_logic_calls[17]);
    return memory;
}
static inline __attribute__((always_inline)) void body_4241e0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_4241e0: COVX(0x4241e0);
        /* 4241e0 fld dword ptr [esp + 0xc] */
        const double t0 = (double)ldf((gp(g, esp) + 0xc));
        /* 4241e4 mov ecx, dword ptr [0x1a557c0] */
        ecx = rd32(g + (uint32_t)(0x1a557c0u));
        /* 4241ea mov edx, dword ptr [ecx] */
        edx = rd32(gp(g, ecx));
        /* 4241ec mov edx, dword ptr [edx + 0xf8] */
        edx = rd32((gp(g, edx) + 0xf8));
        /* 4241f2 push ebx */
        const uint32_t t1 = ebx;
        esp -= 4; wr32(gp(g, esp), t1);
        /* 4241f3 push ebp */
        const uint32_t t2 = ebp;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 4241f4 mov ebp, dword ptr [esp + 0x18] */
        ebp = rd32((gp(g, esp) + 0x18));
        /* 4241f8 push esi */
        const uint32_t t3 = esi;
        esp -= 4; wr32(gp(g, esp), t3);
        /* 4241f9 push edi */
        const uint32_t t4 = edi;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 4241fa mov edi, dword ptr [0x1a557bc] */
        edi = rd32(g + (uint32_t)(0x1a557bcu));
        /* 424200 mov esi, eax */
        esi = eax;
        /* 424202 push 0x1 */
        const uint32_t t5 = 0x1u;
        esp -= 4; wr32(gp(g, esp), t5);
        /* 424204 fstp dword ptr [edi + 4*esi + 0x258] */
        stf(g + (uint32_t)(edi + 4*esi + 0x258u), (float)t0);
        /* 42420b fld dword ptr [esp + 0x18] */
        const double t6 = (double)ldf((gp(g, esp) + 0x18));
        /* 42420f lea eax, [edi + 4*esi + 0x258] */
        eax = (uint32_t)(edi + 4*esi + 0x258u);
        /* 424216 push eax */
        const uint32_t t7 = eax;
        esp -= 4; wr32(gp(g, esp), t7);
        /* 424217 fstp dword ptr [edi + 4*esi + 0x288] */
        stf(g + (uint32_t)(edi + 4*esi + 0x288u), (float)t6);
        /* 42421e lea eax, [esi + 0x28] */
        eax = (uint32_t)(esi + 0x28u);
        /* 424221 push eax */
        const uint32_t t8 = eax;
        esp -= 4; wr32(gp(g, esp), t8);
        /* 424222 lea ebx, [edi + 4*esi + 0x288] */
        ebx = (uint32_t)(edi + 4*esi + 0x288u);
        /* 424229 push 0x0 */
        const uint32_t t9 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t9);
        /* 42422b call 0xfeed0020 */
        CALL(sub_feed0020, 0xfeed0020u, 0x42422du, 0, 0);
        /* 42422d mov ecx, dword ptr [0x1a557c0] */
        ecx = rd32(g + (uint32_t)(0x1a557c0u));
        /* 424233 mov eax, dword ptr [ecx] */
        eax = rd32(gp(g, ecx));
        /* 424235 mov eax, dword ptr [eax + 0xf8] */
        eax = rd32((gp(g, eax) + 0xf8));
        /* 42423b push 0x1 */
        const uint32_t t10 = 0x1u;
        esp -= 4; wr32(gp(g, esp), t10);
        /* 42423d push ebx */
        const uint32_t t11 = ebx;
        esp -= 4; wr32(gp(g, esp), t11);
        /* 42423e lea edx, [esi + 0x34] */
        edx = (uint32_t)(esi + 0x34u);
        /* 424241 push edx */
        const uint32_t t12 = edx;
        esp -= 4; wr32(gp(g, esp), t12);
        /* 424242 push 0x0 */
        const uint32_t t13 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t13);
        /* 424244 call 0xfeed0000 */
        CALL(sub_feed0000, 0xfeed0000u, 0x424246u, 0, 0);
        /* 424246 fld dword ptr [0x165dfd4] */
        const double t14 = (double)ldf(g + (uint32_t)(0x165dfd4u));
        /* 42424c fcomp dword ptr [esp + 0x14] */
        const unsigned t15 = cmpcc(t14, (double)ldf((gp(g, esp) + 0x14)));
        /* 424250 fnstsw ax */
        ax_sw = swbase | t15 | (((top0 - 0u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 424252 test ah, 0x5 */
        /* 424255 jp 0x42433f */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_42433f;
        }
        goto L_42425b;
        L_42433f: COVX(0x42433f);
        /* 42433f pop edi */
        const uint32_t t16 = rd32(gp(g, esp));
        esp += 4;
        edi = t16;
        /* 424340 pop esi */
        const uint32_t t17 = rd32(gp(g, esp));
        esp += 4;
        esi = t17;
        /* 424341 pop ebp */
        const uint32_t t18 = rd32(gp(g, esp));
        esp += 4;
        ebp = t18;
        /* 424342 pop ebx */
        const uint32_t t19 = rd32(gp(g, esp));
        esp += 4;
        ebx = t19;
        /* 424343 ret 0x18 */
        esp += 4 + 0x18;
        goto out;
        L_42425b: COVX(0x42425b);
        /* 42425b fld dword ptr [esp + 0x18] */
        const double t20 = (double)ldf((gp(g, esp) + 0x18));
        /* 42425f lea eax, [edi + 4*esi + 0x268] */
        eax = (uint32_t)(edi + 4*esi + 0x268u);
        /* 424266 fstp dword ptr [eax] */
        stf(gp(g, eax), (float)t20);
        /* 424268 lea ebx, [4*esi] */
        ebx = (uint32_t)(4*esi);
        /* 42426f fld dword ptr [esp + 0x24] */
        const double t21 = (double)ldf((gp(g, esp) + 0x24));
        /* 424273 push 0x1 */
        const uint32_t t22 = 0x1u;
        esp -= 4; wr32(gp(g, esp), t22);
        /* 424275 fstp dword ptr [edi + 4*esi + 0x278] */
        stf(g + (uint32_t)(edi + 4*esi + 0x278u), (float)t21);
        /* 42427c lea ecx, [esi + 0x2b] */
        ecx = (uint32_t)(esi + 0x2bu);
        /* 42427f fld dword ptr [esp + 0x2c] */
        const double t23 = (double)ldf((gp(g, esp) + 0x2c));
        /* 424283 shl ecx, 0x4 */
        const uint32_t t24 = (uint32_t)(ecx << 4);
        ecx = t24;
        /* 424286 fstp dword ptr [edi + 4*esi + 0x298] */
        stf(g + (uint32_t)(edi + 4*esi + 0x298u), (float)t23);
        /* 42428d push eax */
        const uint32_t t25 = eax;
        esp -= 4; wr32(gp(g, esp), t25);
        /* 42428e fld dword ptr [ebp] */
        const double t26 = (double)ldf(gp(g, ebp));
        /* 424291 lea eax, [esi + 0x2c] */
        eax = (uint32_t)(esi + 0x2cu);
        /* 424294 fstp dword ptr [edi + 4*ebx + 0x2a8] */
        stf(g + (uint32_t)(edi + 4*ebx + 0x2a8u), (float)t26);
        /* 42429b push eax */
        const uint32_t t27 = eax;
        esp -= 4; wr32(gp(g, esp), t27);
        /* 42429c fld dword ptr [ebp + 0x4] */
        const double t28 = (double)ldf((gp(g, ebp) + 0x4));
        /* 42429f push 0x0 */
        const uint32_t t29 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t29);
        /* 4242a1 fstp dword ptr [edi + 4*ebx + 0x2ac] */
        stf(g + (uint32_t)(edi + 4*ebx + 0x2acu), (float)t28);
        /* 4242a8 fld dword ptr [ebp + 0x8] */
        const double t30 = (double)ldf((gp(g, ebp) + 0x8));
        /* 4242ab fstp dword ptr [ecx + edi] */
        stf(g + (uint32_t)(ecx + edi), (float)t30);
        /* 4242ae mov ecx, dword ptr [0x1a557c0] */
        ecx = rd32(g + (uint32_t)(0x1a557c0u));
        /* 4242b4 mov edx, dword ptr [ecx] */
        edx = rd32(gp(g, ecx));
        /* 4242b6 fld dword ptr [ebp + 0xc] */
        const double t31 = (double)ldf((gp(g, ebp) + 0xc));
        /* 4242b9 mov edx, dword ptr [edx + 0xf8] */
        edx = rd32((gp(g, edx) + 0xf8));
        /* 4242bf fstp dword ptr [edi + 4*ebx + 0x2b4] */
        stf(g + (uint32_t)(edi + 4*ebx + 0x2b4u), (float)t31);
        /* 4242c6 call 0xfeed0020 */
        CALL(sub_feed0020, 0xfeed0020u, 0x4242c8u, 0, 0);
        /* 4242c8 mov ecx, dword ptr [0x1a557c0] */
        ecx = rd32(g + (uint32_t)(0x1a557c0u));
        /* 4242ce mov edx, dword ptr [ecx] */
        edx = rd32(gp(g, ecx));
        /* 4242d0 mov edx, dword ptr [edx + 0xf8] */
        edx = rd32((gp(g, edx) + 0xf8));
        /* 4242d6 push 0x1 */
        const uint32_t t32 = 0x1u;
        esp -= 4; wr32(gp(g, esp), t32);
        /* 4242d8 lea eax, [edi + 4*esi + 0x278] */
        eax = (uint32_t)(edi + 4*esi + 0x278u);
        /* 4242df push eax */
        const uint32_t t33 = eax;
        esp -= 4; wr32(gp(g, esp), t33);
        /* 4242e0 lea eax, [esi + 0x30] */
        eax = (uint32_t)(esi + 0x30u);
        /* 4242e3 push eax */
        const uint32_t t34 = eax;
        esp -= 4; wr32(gp(g, esp), t34);
        /* 4242e4 push 0x0 */
        const uint32_t t35 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t35);
        /* 4242e6 call 0xfeed0020 */
        CALL(sub_feed0020, 0xfeed0020u, 0x4242e8u, 0, 0);
        /* 4242e8 mov ecx, dword ptr [0x1a557c0] */
        ecx = rd32(g + (uint32_t)(0x1a557c0u));
        /* 4242ee mov edx, dword ptr [ecx] */
        edx = rd32(gp(g, ecx));
        /* 4242f0 mov edx, dword ptr [edx + 0xf8] */
        edx = rd32((gp(g, edx) + 0xf8));
        /* 4242f6 push 0x1 */
        const uint32_t t36 = 0x1u;
        esp -= 4; wr32(gp(g, esp), t36);
        /* 4242f8 lea eax, [edi + 4*esi + 0x298] */
        eax = (uint32_t)(edi + 4*esi + 0x298u);
        /* 4242ff push eax */
        const uint32_t t37 = eax;
        esp -= 4; wr32(gp(g, esp), t37);
        /* 424300 lea eax, [esi + 0x38] */
        eax = (uint32_t)(esi + 0x38u);
        /* 424303 push eax */
        const uint32_t t38 = eax;
        esp -= 4; wr32(gp(g, esp), t38);
        /* 424304 push 0x0 */
        const uint32_t t39 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t39);
        /* 424306 call 0xfeed0020 */
        CALL(sub_feed0020, 0xfeed0020u, 0x424308u, 0, 0);
        /* 424308 add ebx, 0x46 */
        const uint32_t t40 = (uint32_t)(ebx + 0x46u);
        ebx = t40;
        /* 42430b shl esi, 0x4 */
        const uint32_t t41 = (uint32_t)(esi << 4);
        esi = t41;
        /* 42430e lea esi, [esi + edi + 0x2a8] */
        esi = (uint32_t)(esi + edi + 0x2a8u);
        /* 424315 mov edi, 0x4 */
        edi = 0x4u;
        /* 42431a lea ebx, [ebx] */
        ebx = (uint32_t)(ebx);
        fl_z = t41 == 0; fl_s = ((int32_t)t41 < 0);
        goto L_424320;
        L_424320: COVX(0x424320);
        /* 424320 mov ecx, dword ptr [0x1a557c0] */
        ecx = rd32(g + (uint32_t)(0x1a557c0u));
        /* 424326 mov eax, dword ptr [ecx] */
        eax = rd32(gp(g, ecx));
        /* 424328 mov edx, dword ptr [eax + 0xf8] */
        edx = rd32((gp(g, eax) + 0xf8));
        /* 42432e push 0x1 */
        const uint32_t t42 = 0x1u;
        esp -= 4; wr32(gp(g, esp), t42);
        /* 424330 push esi */
        const uint32_t t43 = esi;
        esp -= 4; wr32(gp(g, esp), t43);
        /* 424331 push ebx */
        const uint32_t t44 = ebx;
        esp -= 4; wr32(gp(g, esp), t44);
        /* 424332 push 0x0 */
        const uint32_t t45 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t45);
        /* 424334 call 0xfeed0020 */
        CALL(sub_feed0020, 0xfeed0020u, 0x424336u, 0, 0);
        /* 424336 add esi, 0x4 */
        const uint32_t t46 = (uint32_t)(esi + 0x4u);
        esi = t46;
        /* 424339 inc ebx */
        const uint32_t t47 = (uint32_t)(ebx + 1u);
        ebx = t47;
        /* 42433a sub edi, 0x1 */
        const uint32_t t48 = (uint32_t)(edi - 0x1u);
        const uint32_t t49 = edi;
        edi = t48;
        /* 42433d jne 0x424320 */
        if (t48 != 0) {
        fl_z = t48 == 0; fl_s = ((int32_t)t48 < 0);
        goto L_424320;
        }
        fl_z = t48 == 0; fl_s = ((int32_t)t48 < 0);
        goto L_42433f;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_4241e0_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_4241e0(s, g, SELF, 0); }
void *lg_4241e0(void *state, uint32_t pc, void *memory) {   /* entered from sa2v_chunkglue.c sub_4241e0 (chunk_glue= route) */
    (void)pc;
    const uint32_t SELF = 0x4241E0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (__builtin_expect(pc24(s), 1)) body_4241e0(s, g, SELF, 1); else body_4241e0_pc53(s, g, SELF);
    NCOUNT(sa2v_native_logic_calls[18]);
    return memory;
}
static inline __attribute__((always_inline)) void body_495ff0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_495ff0: COVX(0x495ff0);
        /* 495ff0 push ebp */
        const uint32_t t0 = ebp;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 495ff1 mov ebp, esp */
        ebp = esp;
        /* 495ff3 and esp, -0x8 */
        const uint32_t t1 = (uint32_t)(esp & 0xfffffff8u);
        esp = t1;
        /* 495ff6 mov ax, word ptr [0x1a5a3ec] */
        eax = (eax & 0xFFFF0000u) | ((rd16z(g + (uint32_t)(0x1a5a3ecu))) & 0xFFFFu);
        /* 495ffc sub esp, 0xc */
        const uint32_t t2 = (uint32_t)(esp - 0xcu);
        const uint32_t t3 = esp;
        esp = t2;
        /* 495fff push ebx */
        const uint32_t t4 = ebx;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 496000 push esi */
        const uint32_t t5 = esi;
        esp -= 4; wr32(gp(g, esp), t5);
        /* 496001 push edi */
        const uint32_t t6 = edi;
        esp -= 4; wr32(gp(g, esp), t6);
        /* 496002 test ax, ax */
        const uint32_t t7 = ((eax & 0xFFFFu) & (eax & 0xFFFFu));
        /* 496005 jle 0x49614b */
        if ((int16_t)t7 <= 0) {
        fl_z = t7 == 0; fl_s = ((int16_t)t7 < 0);
        goto L_49614b;
        }
        fl_z = t7 == 0; fl_s = ((int16_t)t7 < 0);
        goto L_49600b;
        L_49614b: COVX(0x49614b);
        /* 49614b pop edi */
        const uint32_t t8 = rd32(gp(g, esp));
        esp += 4;
        edi = t8;
        /* 49614c pop esi */
        const uint32_t t9 = rd32(gp(g, esp));
        esp += 4;
        esi = t9;
        /* 49614d pop ebx */
        const uint32_t t10 = rd32(gp(g, esp));
        esp += 4;
        ebx = t10;
        /* 49614e mov esp, ebp */
        esp = ebp;
        /* 496150 pop ebp */
        const uint32_t t11 = rd32(gp(g, esp));
        esp += 4;
        ebp = t11;
        /* 496151 ret  */
        esp += 4;
        goto out;
        L_49600b: COVX(0x49600b);
        /* 49600b xor ebx, ebx */
        ebx = 0u;
        /* 49600d xor ecx, ecx */
        ecx = 0u;
        /* 49600f cmp cx, ax */
        const uint32_t t12 = (ecx & 0xFFFFu);
        const uint32_t t13 = (eax & 0xFFFFu);
        /* 496012 mov word ptr [0x1a5a3f0], bx */
        wr16(g + (uint32_t)(0x1a5a3f0u), (ebx & 0xFFFFu));
        /* 496019 mov dword ptr [esp + 0x10], ebx */
        wr32((gp(g, esp) + 0x10), ebx);
        /* 49601d jge 0x49614b */
        if ((int16_t)(uint16_t)t12 >= (int16_t)(uint16_t)t13) {
        fl_z = (uint16_t)t12 == (uint16_t)t13; fl_s = ((int16_t)(uint16_t)(t12 - t13) < 0);
        goto L_49614b;
        }
        fl_z = (uint16_t)t12 == (uint16_t)t13; fl_s = ((int16_t)(uint16_t)(t12 - t13) < 0);
        goto L_496023;
        L_496023: COVX(0x496023);
        /* 496023 mov edi, 0x19ed400 */
        edi = 0x19ed400u;
        /* 496028 mov dword ptr [esp + 0x14], edi */
        wr32((gp(g, esp) + 0x14), edi);
        /* 49602c lea esp, [esp] */
        esp = (uint32_t)(esp);
        goto L_496030;
        L_496030: COVX(0x496030);
        /* 496030 cmp byte ptr [edi - 0x8], 0x0 */
        const uint32_t t14 = (uint32_t)g[(uint32_t)(edi + 0xfffffff8u)];
        const uint32_t t15 = 0x0u;
        /* 496034 fld1  */
        /* 496036 lea esi, [edi - 0x8] */
        esi = (uint32_t)(edi + 0xfffffff8u);
        /* 496039 je 0x496096 */
        if ((uint8_t)t14 == (uint8_t)t15) {
        { const double n0_ = 1.0; x[0] = n0_; }
        fl_z = (uint8_t)t14 == (uint8_t)t15; fl_s = ((int8_t)(uint8_t)(t14 - t15) < 0);
        goto L_496096;
        }
        { const double n0_ = 1.0; x[0] = n0_; }
        fl_z = (uint8_t)t14 == (uint8_t)t15; fl_s = ((int8_t)(uint8_t)(t14 - t15) < 0);
        goto L_49603b;
        L_496096: COVX(0x496096);
        /* 496096 fstp st(0) */
        goto L_496098;
        L_49603b: COVX(0x49603b);
        /* 49603b fld dword ptr [edi] */
        const double t16 = (double)ldf(gp(g, edi));
        /* 49603d fld dword ptr [ebp + 0x10] */
        const double t17 = (double)ldf((gp(g, ebp) + 0x10));
        /* 496040 fadd st, st(2) */
        const double t18 = R(t17 + x[0]);
        /* 496042 fcompp  */
        const unsigned t19 = cmpcc(t18, t16);
        /* 496044 fnstsw ax */
        ax_sw = swbase | t19 | (((top0 - 1u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 496046 test ah, 0x5 */
        /* 496049 jnp 0x496096 */
        if (par8(((ax_sw >> 8) & 0x5u))) {
        goto L_496096;
        }
        goto L_49604b;
        L_496098: COVX(0x496098);
        /* 496098 mov eax, dword ptr [esp + 0x10] */
        eax = rd32((gp(g, esp) + 0x10));
        /* 49609c inc eax */
        const uint32_t t20 = (uint32_t)(eax + 1u);
        eax = t20;
        /* 49609d add edi, 0x20 */
        const uint32_t t21 = (uint32_t)(edi + 0x20u);
        edi = t21;
        /* 4960a0 cmp ax, word ptr [0x1a5a3ec] */
        const uint32_t t22 = (eax & 0xFFFFu);
        const uint32_t t23 = rd16z(g + (uint32_t)(0x1a5a3ecu));
        /* 4960a7 mov dword ptr [esp + 0x10], eax */
        wr32((gp(g, esp) + 0x10), eax);
        /* 4960ab mov dword ptr [esp + 0x14], edi */
        wr32((gp(g, esp) + 0x14), edi);
        /* 4960af jl 0x496030 */
        if ((int16_t)(uint16_t)t22 < (int16_t)(uint16_t)t23) {
        fl_z = (uint16_t)t22 == (uint16_t)t23; fl_s = ((int16_t)(uint16_t)(t22 - t23) < 0);
        goto L_496030;
        }
        fl_z = (uint16_t)t22 == (uint16_t)t23; fl_s = ((int16_t)(uint16_t)(t22 - t23) < 0);
        goto L_4960b5;
        L_49604b: COVX(0x49604b);
        /* 49604b fld dword ptr [edi] */
        const double t24 = (double)ldf(gp(g, edi));
        /* 49604d fld dword ptr [ebp + 0x14] */
        const double t25 = (double)ldf((gp(g, ebp) + 0x14));
        /* 496050 fsubrp st(2), st */
        const double t26 = R(t25 - x[0]);
        /* 496052 fcompp  */
        const unsigned t27 = cmpcc(t24, t26);
        /* 496054 fnstsw ax */
        ax_sw = swbase | t27 | (((top0 - 0u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 496056 test ah, 0x5 */
        /* 496059 jnp 0x496098 */
        if (par8(((ax_sw >> 8) & 0x5u))) {
        goto L_496098;
        }
        goto L_49605b;
        L_4960b5: COVX(0x4960b5);
        /* 4960b5 mov word ptr [0x1a5a3f0], bx */
        wr16(g + (uint32_t)(0x1a5a3f0u), (ebx & 0xFFFFu));
        /* 4960bc test bx, bx */
        const uint32_t t28 = ((ebx & 0xFFFFu) & (ebx & 0xFFFFu));
        /* 4960bf jle 0x49614b */
        if ((int16_t)t28 <= 0) {
        fl_z = t28 == 0; fl_s = ((int16_t)t28 < 0);
        goto L_49614b;
        }
        fl_z = t28 == 0; fl_s = ((int16_t)t28 < 0);
        goto L_4960c5;
        L_49605b: COVX(0x49605b);
        /* 49605b mov eax, dword ptr [ebp + 0x8] */
        eax = rd32((gp(g, ebp) + 0x8));
        /* 49605e lea ecx, [edi - 0x4] */
        ecx = (uint32_t)(edi + 0xfffffffcu);
        /* 496061 call 0x77fbd0 */
        CALL(sub_77fbd0, 0x77fbd0u, 0x496066u, 0, 1);
        /* 496066 fld dword ptr [edi + 0x8] */
        const double t29 = (double)ldf((gp(g, edi) + 0x8));
        /* 496069 fadd dword ptr [ebp + 0xc] */
        const double t30 = R(t29 + (double)ldf((gp(g, ebp) + 0xc)));
        /* 49606c fcompp  */
        const unsigned t31 = cmpcc(t30, x[0]);
        /* 49606e fnstsw ax */
        ax_sw = swbase | t31 | (((top0 - 0u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 496070 test ah, 0x5 */
        /* 496073 jnp 0x496098 */
        if (par8(((ax_sw >> 8) & 0x5u))) {
        goto L_496098;
        }
        goto L_496075;
        L_4960c5: COVX(0x4960c5);
        /* 4960c5 or dword ptr [0x25f02d8], 0x80000 */
        const uint32_t t32 = (uint32_t)(rd32(g + (uint32_t)(0x25f02d8u)) | 0x80000u);
        wr32(g + (uint32_t)(0x25f02d8u), t32);
        /* 4960cf xor edx, edx */
        edx = 0u;
        /* 4960d1 xor esi, esi */
        esi = 0u;
        /* 4960d3 cmp dx, bx */
        const uint32_t t33 = (edx & 0xFFFFu);
        const uint32_t t34 = (ebx & 0xFFFFu);
        /* 4960d6 jge 0x49610e */
        if ((int16_t)(uint16_t)t33 >= (int16_t)(uint16_t)t34) {
        fl_z = (uint16_t)t33 == (uint16_t)t34; fl_s = ((int16_t)(uint16_t)(t33 - t34) < 0);
        goto L_49610e;
        }
        fl_z = (uint16_t)t33 == (uint16_t)t34; fl_s = ((int16_t)(uint16_t)(t33 - t34) < 0);
        goto L_4960d8;
        L_496075: COVX(0x496075);
        /* 496075 cmp bx, 0x5 */
        const uint32_t t35 = (ebx & 0xFFFFu);
        const uint32_t t36 = 0x5u;
        /* 496079 jge 0x4960b5 */
        if ((int16_t)(uint16_t)t35 >= (int16_t)(uint16_t)t36) {
        fl_z = (uint16_t)t35 == (uint16_t)t36; fl_s = ((int16_t)(uint16_t)(t35 - t36) < 0);
        goto L_4960b5;
        }
        fl_z = (uint16_t)t35 == (uint16_t)t36; fl_s = ((int16_t)(uint16_t)(t35 - t36) < 0);
        goto L_49607b;
        L_49610e: COVX(0x49610e);
        /* 49610e mov eax, dword ptr [0x1af1960] */
        eax = rd32(g + (uint32_t)(0x1af1960u));
        /* 496113 mov ecx, eax */
        ecx = eax;
        /* 496115 or eax, 0x1 */
        const uint32_t t37 = (uint32_t)(eax | 0x1u);
        eax = t37;
        /* 496118 mov byte ptr [0x1934758], bl */
        g[(uint32_t)(0x1934758u)] = (u8)(((ebx >> 0) & 0xFFu));
        /* 49611e mov dword ptr [0x1a5582c], 0x495e00 */
        wr32(g + (uint32_t)(0x1a5582cu), 0x495e00u);
        /* 496128 mov byte ptr [0x1934757], bl */
        g[(uint32_t)(0x1934757u)] = (u8)(((ebx >> 0) & 0xFFu));
        /* 49612e mov dword ptr [0x1a55828], 0x495d80 */
        wr32(g + (uint32_t)(0x1a55828u), 0x495d80u);
        /* 496138 mov dword ptr [0x1af1960], eax */
        wr32(g + (uint32_t)(0x1af1960u), eax);
        /* 49613d cmp ecx, eax */
        const uint32_t t38 = ecx;
        const uint32_t t39 = eax;
        /* 49613f je 0x49614b */
        if (t38 == t39) {
        fl_z = (uint32_t)t38 == (uint32_t)t39; fl_s = ((int32_t)(uint32_t)(t38 - t39) < 0);
        goto L_49614b;
        }
        fl_z = (uint32_t)t38 == (uint32_t)t39; fl_s = ((int32_t)(uint32_t)(t38 - t39) < 0);
        goto L_496141;
        L_4960d8: COVX(0x4960d8);
        /* 4960d8 mov ebx, 0x19ed36c */
        ebx = 0x19ed36cu;
        /* 4960dd jmp 0x4960e4 */
        goto L_4960e4;
        L_49607b: COVX(0x49607b);
        /* 49607b movsx edi, bx */
        edi = (uint32_t)(int32_t)(int16_t)(ebx & 0xFFFFu);
        /* 49607e shl edi, 0x5 */
        const uint32_t t40 = (uint32_t)(edi << 5);
        edi = t40;
        /* 496081 add edi, 0x19ed358 */
        const uint32_t t41 = (uint32_t)(edi + 0x19ed358u);
        edi = t41;
        /* 496087 mov ecx, 0x8 */
        ecx = 0x8u;
        /* 49608c rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 49608e mov edi, dword ptr [esp + 0x14] */
        edi = rd32((gp(g, esp) + 0x14));
        /* 496092 inc bx */
        const uint32_t t42 = (uint32_t)((ebx & 0xFFFFu) + 1u);
        ebx = (ebx & 0xFFFF0000u) | ((t42) & 0xFFFFu);
        /* 496094 jmp 0x496098 */
        fl_z = t42 == 0; fl_s = ((int32_t)t42 < 0);
        goto L_496098;
        L_496141: COVX(0x496141);
        /* 496141 mov eax, 0x1 */
        eax = 0x1u;
        /* 496146 call 0x41b1f0 */
        CALL(sub_41b1f0, 0x41b1f0u, 0x49614bu, 0, 0);
        goto L_49614b;
        L_4960e4: COVX(0x4960e4);
        /* 4960e4 mov edi, dword ptr [ebx] */
        edi = rd32(gp(g, ebx));
        /* 4960e6 movsx eax, si */
        eax = (uint32_t)(int32_t)(int16_t)(esi & 0xFFFFu);
        /* 4960e9 movsx ecx, word ptr [2*eax + 0x17145bc] */
        ecx = (uint32_t)(int32_t)(int16_t)rd16z(g + (uint32_t)(2*eax + 0x17145bcu));
        /* 4960f1 push ecx */
        const uint32_t t43 = ecx;
        esp -= 4; wr32(gp(g, esp), t43);
        /* 4960f2 call 0x41fa60 */
        CALL(sub_41fa60, 0x41fa60u, 0x4960f7u, 0, 0);
        /* 4960f7 add ebx, 0x20 */
        const uint32_t t44 = (uint32_t)(ebx + 0x20u);
        ebx = t44;
        /* 4960fa mov dword ptr [esp + 0x18], ebx */
        wr32((gp(g, esp) + 0x18), ebx);
        /* 4960fe mov bx, word ptr [0x1a5a3f0] */
        ebx = (ebx & 0xFFFF0000u) | ((rd16z(g + (uint32_t)(0x1a5a3f0u))) & 0xFFFFu);
        /* 496105 inc esi */
        const uint32_t t45 = (uint32_t)(esi + 1u);
        esi = t45;
        /* 496106 add esp, 0x4 */
        const uint32_t t46 = (uint32_t)(esp + 0x4u);
        esp = t46;
        /* 496109 cmp si, bx */
        const uint32_t t47 = (esi & 0xFFFFu);
        const uint32_t t48 = (ebx & 0xFFFFu);
        /* 49610c jl 0x4960e0 */
        if ((int16_t)(uint16_t)t47 < (int16_t)(uint16_t)t48) {
        fl_z = (uint16_t)t47 == (uint16_t)t48; fl_s = ((int16_t)(uint16_t)(t47 - t48) < 0);
        goto L_4960e0;
        }
        fl_z = (uint16_t)t47 == (uint16_t)t48; fl_s = ((int16_t)(uint16_t)(t47 - t48) < 0);
        goto L_49610e;
        L_4960e0: COVX(0x4960e0);
        /* 4960e0 mov ebx, dword ptr [esp + 0x14] */
        ebx = rd32((gp(g, esp) + 0x14));
        goto L_4960e4;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_495ff0_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_495ff0(s, g, SELF, 0); }
extern volatile uint32_t sa2v_495eb0_n __attribute__((weak));
void *sub_495ff0(void *state, uint32_t pc, void *memory) {
    if (&sa2v_495eb0_n) sa2v_495eb0_n++;
    (void)pc;
    const uint32_t SELF = 0x495FF0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (__builtin_expect(pc24(s), 1)) {
        const int16_t n = (int16_t)rd16z(g + 0x01A5A3ECu);
        const uint32_t esp0 = rd32(s + N_ESP);
        if (n <= 0) { wr16(g + 0x01A5A3F0u, 0u); wr32(s + N_ESP, esp0 + 4u); NCOUNT(sa2v_native_logic_calls[19]); return memory; }
        const uint32_t pos_va = rd32(g + esp0 + 4u);
        if (n <= 256 && !(esp0 & 3u) && pos_va >= 0x00010000u && pos_va < 0x03800000u && !(pos_va & 3u)) {
            float args[3], pv[3]; memcpy(args, g + esp0 + 8u, 12); memcpy(pv, g + pos_va, 12);
            const float r_obj = args[0], y_hi = args[1] + 1.001f, y_lo = args[2] - 1.001f;
            const float px = pv[0], py = pv[1], pz = pv[2];
            int hit = 0;
            for (int32_t i = 0; i < (int32_t)n; i++) {
                const u8 *c = g + 0x019ED3F8u + 0x20u * (uint32_t)i;
                if (!c[0]) continue;
                const float cy = ldf(c + 8u);
                if (cy > y_hi || cy < y_lo) continue;
                const float sum = ldf(c + 16u) + r_obj + 1e-3f;
                const float dx = ldf(c + 4u) - px, dy = cy - py, dz = ldf(c + 12u) - pz;
                if (!(dx * dx + dy * dy + dz * dz > sum * sum) || sum != sum) { hit = 1; break; }
            }
            if (!hit) { wr16(g + 0x01A5A3F0u, 0u); wr32(s + N_ESP, esp0 + 4u); NCOUNT(sa2v_native_logic_calls[19]); return memory; }
        }
        body_495ff0(s, g, SELF, 1);
    } else body_495ff0_pc53(s, g, SELF);
    NCOUNT(sa2v_native_logic_calls[19]);
    return memory;
}
static inline __attribute__((always_inline)) void body_4f02f0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_4f02f0: COVX(0x4f02f0);
        /* 4f02f0 sub esp, 0x10 */
        const uint32_t t0 = (uint32_t)(esp - 0x10u);
        const uint32_t t1 = esp;
        esp = t0;
        /* 4f02f3 push ebx */
        const uint32_t t2 = ebx;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 4f02f4 push esi */
        const uint32_t t3 = esi;
        esp -= 4; wr32(gp(g, esp), t3);
        /* 4f02f5 mov esi, eax */
        esi = eax;
        /* 4f02f7 mov eax, dword ptr [esi] */
        eax = rd32(gp(g, esi));
        /* 4f02f9 mov ecx, dword ptr [esi + 0xc] */
        ecx = rd32((gp(g, esi) + 0xc));
        /* 4f02fc fld dword ptr [eax] */
        const double t4 = (double)ldf(gp(g, eax));
        /* 4f02fe fsub dword ptr [ecx] */
        const double t5 = R(t4 - (double)ldf(gp(g, ecx)));
        /* 4f0300 push edi */
        const uint32_t t6 = edi;
        esp -= 4; wr32(gp(g, esp), t6);
        /* 4f0301 fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t5);
        /* 4f0305 fld dword ptr [eax + 0x4] */
        const double t7 = (double)ldf((gp(g, eax) + 0x4));
        /* 4f0308 fsub dword ptr [ecx + 0x4] */
        const double t8 = R(t7 - (double)ldf((gp(g, ecx) + 0x4)));
        /* 4f030b fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t8);
        /* 4f030f fld dword ptr [eax + 0x8] */
        const double t9 = (double)ldf((gp(g, eax) + 0x8));
        /* 4f0312 mov eax, dword ptr [esi + 0x4] */
        eax = rd32((gp(g, esi) + 0x4));
        /* 4f0315 fsub dword ptr [ecx + 0x8] */
        const double t10 = R(t9 - (double)ldf((gp(g, ecx) + 0x8)));
        /* 4f0318 fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t10);
        /* 4f031c fld dword ptr [esp + 0x14] */
        const double t11 = (double)ldf((gp(g, esp) + 0x14));
        /* 4f0320 fld dword ptr [esp + 0x10] */
        const double t12 = (double)ldf((gp(g, esp) + 0x10));
        /* 4f0324 fld dword ptr [esp + 0x18] */
        const double t13 = (double)ldf((gp(g, esp) + 0x18));
        /* 4f0328 fld dword ptr [eax + 0x4] */
        const double t14 = (double)ldf((gp(g, eax) + 0x4));
        /* 4f032b fld dword ptr [eax] */
        const double t15 = (double)ldf(gp(g, eax));
        /* 4f032d fld dword ptr [eax + 0x8] */
        const double t16 = (double)ldf((gp(g, eax) + 0x8));
        /* 4f0330 fld st(4) */
        /* 4f0332 fmulp st(5), st */
        const double t17 = R(t12 * t12);
        /* 4f0334 fld st(5) */
        /* 4f0336 fmulp st(6), st */
        const double t18 = R(t11 * t11);
        /* 4f0338 fxch st(4) */
        /* 4f033a faddp st(5), st */
        const double t19 = R(t18 + t17);
        /* 4f033c fld st(2) */
        /* 4f033e fmulp st(3), st */
        const double t20 = R(t13 * t13);
        /* 4f0340 fxch st(4) */
        /* 4f0342 faddp st(2), st */
        const double t21 = R(t20 + t19);
        /* 4f0344 fxch st(1) */
        /* 4f0346 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t21);
        /* 4f034a fld dword ptr [esp + 0xc] */
        const double t22 = (double)ldf((gp(g, esp) + 0xc));
        /* 4f034e fld st(3) */
        /* 4f0350 fmulp st(4), st */
        const double t23 = R(t15 * t15);
        /* 4f0352 fld st(1) */
        /* 4f0354 fmulp st(2), st */
        const double t24 = R(t14 * t14);
        /* 4f0356 fxch st(3) */
        /* 4f0358 faddp st(1), st */
        const double t25 = R(t24 + t23);
        /* 4f035a fld st(1) */
        /* 4f035c fmulp st(2), st */
        const double t26 = R(t16 * t16);
        /* 4f035e faddp st(1), st */
        const double t27 = R(t26 + t25);
        /* 4f0360 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t27);
        /* 4f0364 fld dword ptr [esp + 0xc] */
        const double t28 = (double)ldf((gp(g, esp) + 0xc));
        /* 4f0368 fcompp  */
        const unsigned t29 = cmpcc(t28, t22);
        /* 4f036a fnstsw ax */
        ax_sw = swbase | t29 | (((top0 - 0u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4f036c test ah, 0x5 */
        /* 4f036f jnp 0x4f0451 */
        if (par8(((ax_sw >> 8) & 0x5u))) {
        goto L_4f0451;
        }
        goto L_4f0375;
        L_4f0451: COVX(0x4f0451);
        /* 4f0451 xor eax, eax */
        eax = 0u;
        /* 4f0453 pop edi */
        const uint32_t t30 = rd32(gp(g, esp));
        esp += 4;
        edi = t30;
        /* 4f0454 pop esi */
        const uint32_t t31 = rd32(gp(g, esp));
        esp += 4;
        esi = t31;
        /* 4f0455 pop ebx */
        const uint32_t t32 = rd32(gp(g, esp));
        esp += 4;
        ebx = t32;
        /* 4f0456 add esp, 0x10 */
        const uint32_t t33 = (uint32_t)(esp + 0x10u);
        esp = t33;
        /* 4f0459 ret  */
        esp += 4;
        goto out;
        L_4f0375: COVX(0x4f0375);
        /* 4f0375 mov ebx, dword ptr [0x1a557fc] */
        ebx = rd32(g + (uint32_t)(0x1a557fcu));
        /* 4f037b lea edi, [ebx + 0x30] */
        edi = (uint32_t)(ebx + 0x30u);
        /* 4f037e cmp edi, dword ptr [0x2670588] */
        const uint32_t t34 = edi;
        const uint32_t t35 = rd32(g + (uint32_t)(0x2670588u));
        /* 4f0384 ja 0x4f039a */
        if (t34 > t35) {
        fl_z = (uint32_t)t34 == (uint32_t)t35; fl_s = ((int32_t)(uint32_t)(t34 - t35) < 0);
        goto L_4f039a;
        }
        fl_z = (uint32_t)t34 == (uint32_t)t35; fl_s = ((int32_t)(uint32_t)(t34 - t35) < 0);
        goto L_4f0386;
        L_4f039a: COVX(0x4f039a);
        /* 4f039a test ebx, ebx */
        const uint32_t t36 = (ebx & ebx);
        /* 4f039c je 0x4f03b5 */
        if (t36 == 0) {
        fl_z = t36 == 0; fl_s = ((int32_t)t36 < 0);
        goto L_4f03b5;
        }
        fl_z = t36 == 0; fl_s = ((int32_t)t36 < 0);
        goto L_4f039e;
        L_4f0386: COVX(0x4f0386);
        /* 4f0386 push 0x30 */
        const uint32_t t37 = 0x30u;
        esp -= 4; wr32(gp(g, esp), t37);
        /* 4f0388 push ebx */
        const uint32_t t38 = ebx;
        esp -= 4; wr32(gp(g, esp), t38);
        /* 4f0389 push edi */
        const uint32_t t39 = edi;
        esp -= 4; wr32(gp(g, esp), t39);
        /* 4f038a call 0x7a62f0 */
        CALL(sub_7a62f0, 0x7a62f0u, 0x4f038fu, 0, 0);
        /* 4f038f mov ebx, edi */
        ebx = edi;
        /* 4f0391 add esp, 0xc */
        const uint32_t t40 = (uint32_t)(esp + 0xcu);
        esp = t40;
        /* 4f0394 mov dword ptr [0x1a557fc], ebx */
        wr32(g + (uint32_t)(0x1a557fcu), ebx);
        fl_z = t40 == 0; fl_s = ((int32_t)t40 < 0);
        goto L_4f039a;
        L_4f03b5: COVX(0x4f03b5);
        /* 4f03b5 mov eax, dword ptr [esi] */
        eax = rd32(gp(g, esi));
        /* 4f03b7 fld dword ptr [eax + 0x8] */
        const double t41 = (double)ldf((gp(g, eax) + 0x8));
        /* 4f03ba sub esp, 0xc */
        const uint32_t t42 = (uint32_t)(esp - 0xcu);
        const uint32_t t43 = esp;
        esp = t42;
        /* 4f03bd fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t41);
        /* 4f03c1 fld dword ptr [eax + 0x4] */
        const double t44 = (double)ldf((gp(g, eax) + 0x4));
        /* 4f03c4 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t44);
        /* 4f03c8 fld dword ptr [eax] */
        const double t45 = (double)ldf(gp(g, eax));
        /* 4f03ca mov eax, ebx */
        eax = ebx;
        /* 4f03cc fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t45);
        /* 4f03cf call 0x427470 */
        CALL(sub_427470, 0x427470u, 0x4f03d4u, 0, 0);
        /* 4f03d4 mov eax, dword ptr [esi + 0x8] */
        eax = rd32((gp(g, esi) + 0x8));
        /* 4f03d7 mov eax, dword ptr [eax + 0x8] */
        eax = rd32((gp(g, eax) + 0x8));
        /* 4f03da add esp, 0xc */
        const uint32_t t46 = (uint32_t)(esp + 0xcu);
        esp = t46;
        /* 4f03dd test eax, eax */
        const uint32_t t47 = (eax & eax);
        /* 4f03df je 0x4f03ea */
        if (t47 == 0) {
        fl_z = t47 == 0; fl_s = ((int32_t)t47 < 0);
        goto L_4f03ea;
        }
        fl_z = t47 == 0; fl_s = ((int32_t)t47 < 0);
        goto L_4f03e1;
        L_4f039e: COVX(0x4f039e);
        /* 4f039e push 0x30 */
        const uint32_t t48 = 0x30u;
        esp -= 4; wr32(gp(g, esp), t48);
        /* 4f03a0 push 0x0 */
        const uint32_t t49 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t49);
        /* 4f03a2 push ebx */
        const uint32_t t50 = ebx;
        esp -= 4; wr32(gp(g, esp), t50);
        /* 4f03a3 call 0x7acde0 */
        CALL(sub_7acde0, 0x7acde0u, 0x4f03a8u, 0, 0);
        /* 4f03a8 fld1  */
        /* 4f03aa fst dword ptr [ebx] */
        stf(gp(g, ebx), (float)1.0);
        /* 4f03ac add esp, 0xc */
        const uint32_t t51 = (uint32_t)(esp + 0xcu);
        esp = t51;
        /* 4f03af fst dword ptr [ebx + 0x14] */
        stf((gp(g, ebx) + 0x14), (float)1.0);
        /* 4f03b2 fstp dword ptr [ebx + 0x28] */
        stf((gp(g, ebx) + 0x28), (float)1.0);
        fl_z = t51 == 0; fl_s = ((int32_t)t51 < 0);
        goto L_4f03b5;
        L_4f03ea: COVX(0x4f03ea);
        /* 4f03ea mov ecx, dword ptr [esi + 0x8] */
        ecx = rd32((gp(g, esi) + 0x8));
        /* 4f03ed mov eax, dword ptr [ecx] */
        eax = rd32(gp(g, ecx));
        /* 4f03ef test eax, eax */
        const uint32_t t52 = (eax & eax);
        /* 4f03f1 je 0x4f03fc */
        if (t52 == 0) {
        fl_z = t52 == 0; fl_s = ((int32_t)t52 < 0);
        goto L_4f03fc;
        }
        fl_z = t52 == 0; fl_s = ((int32_t)t52 < 0);
        goto L_4f03f3;
        L_4f03e1: COVX(0x4f03e1);
        /* 4f03e1 push eax */
        const uint32_t t53 = eax;
        esp -= 4; wr32(gp(g, esp), t53);
        /* 4f03e2 call 0x427680 */
        CALL(sub_427680, 0x427680u, 0x4f03e7u, 0, 0);
        /* 4f03e7 add esp, 0x4 */
        const uint32_t t54 = (uint32_t)(esp + 0x4u);
        esp = t54;
        fl_z = t54 == 0; fl_s = ((int32_t)t54 < 0);
        goto L_4f03ea;
        L_4f03fc: COVX(0x4f03fc);
        /* 4f03fc mov edx, dword ptr [esi + 0x8] */
        edx = rd32((gp(g, esi) + 0x8));
        /* 4f03ff mov eax, dword ptr [edx + 0x4] */
        eax = rd32((gp(g, edx) + 0x4));
        /* 4f0402 test eax, eax */
        const uint32_t t55 = (eax & eax);
        /* 4f0404 je 0x4f040f */
        if (t55 == 0) {
        fl_z = t55 == 0; fl_s = ((int32_t)t55 < 0);
        goto L_4f040f;
        }
        fl_z = t55 == 0; fl_s = ((int32_t)t55 < 0);
        goto L_4f0406;
        L_4f03f3: COVX(0x4f03f3);
        /* 4f03f3 push eax */
        const uint32_t t56 = eax;
        esp -= 4; wr32(gp(g, esp), t56);
        /* 4f03f4 call 0x4274e0 */
        CALL(sub_4274e0, 0x4274e0u, 0x4f03f9u, 0, 0);
        /* 4f03f9 add esp, 0x4 */
        const uint32_t t57 = (uint32_t)(esp + 0x4u);
        esp = t57;
        fl_z = t57 == 0; fl_s = ((int32_t)t57 < 0);
        goto L_4f03fc;
        L_4f040f: COVX(0x4f040f);
        /* 4f040f push ebx */
        const uint32_t t58 = ebx;
        esp -= 4; wr32(gp(g, esp), t58);
        /* 4f0410 mov ecx, ebx */
        ecx = ebx;
        /* 4f0412 call 0x427040 */
        CALL(sub_427040, 0x427040u, 0x4f0417u, 0, 0);
        /* 4f0417 mov ecx, dword ptr [esi + 0xc] */
        ecx = rd32((gp(g, esi) + 0xc));
        /* 4f041a add esp, 0x4 */
        const uint32_t t59 = (uint32_t)(esp + 0x4u);
        esp = t59;
        /* 4f041d push 0x0 */
        const uint32_t t60 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t60);
        /* 4f041f lea edx, [esp + 0x14] */
        edx = (uint32_t)(esp + 0x14u);
        /* 4f0423 mov eax, ebx */
        eax = ebx;
        /* 4f0425 call 0x426cc0 */
        CALL(sub_426cc0, 0x426cc0u, 0x4f042au, 0, 0);
        /* 4f042a lea eax, [ebx - 0x30] */
        eax = (uint32_t)(ebx + 0xffffffd0u);
        /* 4f042d add esp, 0x4 */
        const uint32_t t61 = (uint32_t)(esp + 0x4u);
        esp = t61;
        /* 4f0430 cmp eax, dword ptr [0x267053c] */
        const uint32_t t62 = eax;
        const uint32_t t63 = rd32(g + (uint32_t)(0x267053cu));
        /* 4f0436 jb 0x4f043d */
        if (t62 < t63) {
        fl_z = (uint32_t)t62 == (uint32_t)t63; fl_s = ((int32_t)(uint32_t)(t62 - t63) < 0);
        goto L_4f043d;
        }
        fl_z = (uint32_t)t62 == (uint32_t)t63; fl_s = ((int32_t)(uint32_t)(t62 - t63) < 0);
        goto L_4f0438;
        L_4f0406: COVX(0x4f0406);
        /* 4f0406 push eax */
        const uint32_t t64 = eax;
        esp -= 4; wr32(gp(g, esp), t64);
        /* 4f0407 call 0x4275b0 */
        CALL(sub_4275b0, 0x4275b0u, 0x4f040cu, 0, 0);
        /* 4f040c add esp, 0x4 */
        const uint32_t t65 = (uint32_t)(esp + 0x4u);
        esp = t65;
        fl_z = t65 == 0; fl_s = ((int32_t)t65 < 0);
        goto L_4f040f;
        L_4f043d: COVX(0x4f043d);
        /* 4f043d mov esi, dword ptr [esi + 0x4] */
        esi = rd32((gp(g, esi) + 0x4));
        /* 4f0440 fld dword ptr [esp + 0x10] */
        const double t66 = (double)ldf((gp(g, esp) + 0x10));
        /* 4f0444 fld dword ptr [esi] */
        const double t67 = (double)ldf(gp(g, esi));
        /* 4f0446 fcomp st(1) */
        const unsigned t68 = cmpcc(t67, t66);
        /* 4f0448 fnstsw ax */
        ax_sw = swbase | t68 | (((top0 - 1u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4f044a test ah, 0x5 */
        /* 4f044d jp 0x4f045a */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = t66; x[0] = n0_; }
        goto L_4f045a;
        }
        { const double n0_ = t66; x[0] = n0_; }
        goto L_4f044f;
        L_4f0438: COVX(0x4f0438);
        /* 4f0438 mov dword ptr [0x1a557fc], eax */
        wr32(g + (uint32_t)(0x1a557fcu), eax);
        goto L_4f043d;
        L_4f045a: COVX(0x4f045a);
        /* 4f045a fld dword ptr [esi] */
        const double t69 = (double)ldf(gp(g, esi));
        /* 4f045c fchs  */
        const double t70 = -t69;
        /* 4f045e fcompp  */
        const unsigned t71 = cmpcc(t70, x[0]);
        /* 4f0460 fnstsw ax */
        ax_sw = swbase | t71 | (((top0 - 0u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4f0462 test ah, 0x41 */
        /* 4f0465 je 0x4f0451 */
        if (((ax_sw >> 8) & 0x41u) == 0) {
        goto L_4f0451;
        }
        goto L_4f0467;
        L_4f044f: COVX(0x4f044f);
        /* 4f044f fstp st(0) */
        goto L_4f0451;
        L_4f0467: COVX(0x4f0467);
        /* 4f0467 fld dword ptr [esp + 0x14] */
        const double t72 = (double)ldf((gp(g, esp) + 0x14));
        /* 4f046b fld dword ptr [esi + 0x4] */
        const double t73 = (double)ldf((gp(g, esi) + 0x4));
        /* 4f046e fcomp st(1) */
        const unsigned t74 = cmpcc(t73, t72);
        /* 4f0470 fnstsw ax */
        ax_sw = swbase | t74 | (((top0 - 1u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4f0472 test ah, 0x5 */
        /* 4f0475 jnp 0x4f044f */
        if (par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = t72; x[0] = n0_; }
        goto L_4f044f;
        }
        { const double n0_ = t72; x[0] = n0_; }
        goto L_4f0477;
        L_4f0477: COVX(0x4f0477);
        /* 4f0477 fld dword ptr [esi + 0x4] */
        const double t75 = (double)ldf((gp(g, esi) + 0x4));
        /* 4f047a fchs  */
        const double t76 = -t75;
        /* 4f047c fcompp  */
        const unsigned t77 = cmpcc(t76, x[0]);
        /* 4f047e fnstsw ax */
        ax_sw = swbase | t77 | (((top0 - 0u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4f0480 test ah, 0x41 */
        /* 4f0483 je 0x4f0451 */
        if (((ax_sw >> 8) & 0x41u) == 0) {
        goto L_4f0451;
        }
        goto L_4f0485;
        L_4f0485: COVX(0x4f0485);
        /* 4f0485 fld dword ptr [esp + 0x18] */
        const double t78 = (double)ldf((gp(g, esp) + 0x18));
        /* 4f0489 fld dword ptr [esi + 0x8] */
        const double t79 = (double)ldf((gp(g, esi) + 0x8));
        /* 4f048c fcomp st(1) */
        const unsigned t80 = cmpcc(t79, t78);
        /* 4f048e fnstsw ax */
        ax_sw = swbase | t80 | (((top0 - 1u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4f0490 test ah, 0x5 */
        /* 4f0493 jnp 0x4f044f */
        if (par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = t78; x[0] = n0_; }
        goto L_4f044f;
        }
        { const double n0_ = t78; x[0] = n0_; }
        goto L_4f0495;
        L_4f0495: COVX(0x4f0495);
        /* 4f0495 fld dword ptr [esi + 0x8] */
        const double t81 = (double)ldf((gp(g, esi) + 0x8));
        /* 4f0498 fchs  */
        const double t82 = -t81;
        /* 4f049a fcompp  */
        const unsigned t83 = cmpcc(t82, x[0]);
        /* 4f049c fnstsw ax */
        ax_sw = swbase | t83 | (((top0 - 0u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4f049e test ah, 0x41 */
        /* 4f04a1 je 0x4f0451 */
        if (((ax_sw >> 8) & 0x41u) == 0) {
        goto L_4f0451;
        }
        goto L_4f04a3;
        L_4f04a3: COVX(0x4f04a3);
        /* 4f04a3 pop edi */
        const uint32_t t84 = rd32(gp(g, esp));
        esp += 4;
        edi = t84;
        /* 4f04a4 pop esi */
        const uint32_t t85 = rd32(gp(g, esp));
        esp += 4;
        esi = t85;
        /* 4f04a5 mov eax, 0x1 */
        eax = 0x1u;
        /* 4f04aa pop ebx */
        const uint32_t t86 = rd32(gp(g, esp));
        esp += 4;
        ebx = t86;
        /* 4f04ab add esp, 0x10 */
        const uint32_t t87 = (uint32_t)(esp + 0x10u);
        esp = t87;
        /* 4f04ae ret  */
        esp += 4;
        goto out;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_4f02f0_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_4f02f0(s, g, SELF, 0); }
void *sub_4f02f0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x4F02F0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (__builtin_expect(pc24(s), 1)) body_4f02f0(s, g, SELF, 1); else body_4f02f0_pc53(s, g, SELF);
    NCOUNT(sa2v_native_logic_calls[20]);
    return memory;
}
static inline __attribute__((always_inline)) void body_42bed0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_42bed0: COVX(0x42bed0);
        /* 42bed0 push ebp */
        const uint32_t t0 = ebp;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 42bed1 mov ebp, esp */
        ebp = esp;
        /* 42bed3 and esp, -0x8 */
        const uint32_t t1 = (uint32_t)(esp & 0xfffffff8u);
        esp = t1;
        /* 42bed6 push ecx */
        const uint32_t t2 = ecx;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 42bed7 mov eax, dword ptr [0x25f02d8] */
        eax = rd32(g + (uint32_t)(0x25f02d8u));
        /* 42bedc mov ecx, eax */
        ecx = eax;
        /* 42bede xor ecx, dword ptr [0x193474c] */
        const uint32_t t3 = (uint32_t)(ecx ^ rd32(g + (uint32_t)(0x193474cu)));
        ecx = t3;
        /* 42bee4 push ebx */
        const uint32_t t4 = ebx;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 42bee5 push esi */
        const uint32_t t5 = esi;
        esp -= 4; wr32(gp(g, esp), t5);
        /* 42bee6 push edi */
        const uint32_t t6 = edi;
        esp -= 4; wr32(gp(g, esp), t6);
        /* 42bee7 test ecx, 0x80000 */
        const uint32_t t7 = (ecx & 0x80000u);
        /* 42beed je 0x42bf0b */
        if (t7 == 0) {
        fl_z = t7 == 0; fl_s = ((int32_t)t7 < 0);
        goto L_42bf0b;
        }
        fl_z = t7 == 0; fl_s = ((int32_t)t7 < 0);
        goto L_42beef;
        L_42bf0b: COVX(0x42bf0b);
        /* 42bf0b mov ebx, dword ptr [ebp + 0x8] */
        ebx = rd32((gp(g, ebp) + 0x8));
        /* 42bf0e mov eax, dword ptr [ebx] */
        eax = rd32(gp(g, ebx));
        /* 42bf10 test eax, eax */
        const uint32_t t8 = (eax & eax);
        /* 42bf12 je 0x42bf19 */
        if (t8 == 0) {
        fl_z = t8 == 0; fl_s = ((int32_t)t8 < 0);
        goto L_42bf19;
        }
        fl_z = t8 == 0; fl_s = ((int32_t)t8 < 0);
        goto L_42bf14;
        L_42beef: COVX(0x42beef);
        /* 42beef or dword ptr [0x193471c], 0xf00f3 */
        const uint32_t t9 = (uint32_t)(rd32(g + (uint32_t)(0x193471cu)) | 0xf00f3u);
        wr32(g + (uint32_t)(0x193471cu), t9);
        /* 42bef9 mov dword ptr [0x193474c], eax */
        wr32(g + (uint32_t)(0x193474cu), eax);
        /* 42befe or eax, -0x1 */
        const uint32_t t10 = (uint32_t)(eax | 0xffffffffu);
        eax = t10;
        /* 42bf01 mov dword ptr [0x1934738], eax */
        wr32(g + (uint32_t)(0x1934738u), eax);
        /* 42bf06 mov dword ptr [0x193473c], eax */
        wr32(g + (uint32_t)(0x193473cu), eax);
        fl_z = t10 == 0; fl_s = ((int32_t)t10 < 0);
        goto L_42bf0b;
        L_42bf19: COVX(0x42bf19);
        /* 42bf19 test byte ptr [0x25efee0], 0x1 */
        const uint32_t t11 = ((uint32_t)g[(uint32_t)(0x25efee0u)] & 0x1u);
        /* 42bf20 je 0x42bf59 */
        if (t11 == 0) {
        fl_z = t11 == 0; fl_s = ((int8_t)t11 < 0);
        goto L_42bf59;
        }
        fl_z = t11 == 0; fl_s = ((int8_t)t11 < 0);
        goto L_42bf22;
        L_42bf14: COVX(0x42bf14);
        /* 42bf14 call 0x42be10 */
        CALL(sub_42be10, 0x42be10u, 0x42bf19u, 0, 0);
        goto L_42bf19;
        L_42bf59: COVX(0x42bf59);
        /* 42bf59 test byte ptr [0x25efee0], 0x2 */
        const uint32_t t12 = ((uint32_t)g[(uint32_t)(0x25efee0u)] & 0x2u);
        /* 42bf60 je 0x42bfcf */
        if (t12 == 0) {
        fl_z = t12 == 0; fl_s = ((int8_t)t12 < 0);
        goto L_42bfcf;
        }
        fl_z = t12 == 0; fl_s = ((int8_t)t12 < 0);
        goto L_42bf62;
        L_42bf22: COVX(0x42bf22);
        /* 42bf22 movzx edi, word ptr [ebx + 0x10] */
        edi = rd16z((gp(g, ebx) + 0x10));
        /* 42bf26 mov esi, dword ptr [ebx + 0x8] */
        esi = rd32((gp(g, ebx) + 0x8));
        /* 42bf29 test edi, edi */
        const uint32_t t13 = (edi & edi);
        /* 42bf2b jle 0x42bf59 */
        if ((int32_t)t13 <= 0) {
        fl_z = t13 == 0; fl_s = ((int32_t)t13 < 0);
        goto L_42bf59;
        }
        fl_z = t13 == 0; fl_s = ((int32_t)t13 < 0);
        goto L_42bf2d;
        L_42bfcf: COVX(0x42bfcf);
        /* 42bfcf pop edi */
        const uint32_t t14 = rd32(gp(g, esp));
        esp += 4;
        edi = t14;
        /* 42bfd0 pop esi */
        const uint32_t t15 = rd32(gp(g, esp));
        esp += 4;
        esi = t15;
        /* 42bfd1 xor eax, eax */
        eax = 0u;
        /* 42bfd3 pop ebx */
        const uint32_t t16 = rd32(gp(g, esp));
        esp += 4;
        ebx = t16;
        /* 42bfd4 mov esp, ebp */
        esp = ebp;
        /* 42bfd6 pop ebp */
        const uint32_t t17 = rd32(gp(g, esp));
        esp += 4;
        ebp = t17;
        /* 42bfd7 ret  */
        esp += 4;
        goto out;
        L_42bf62: COVX(0x42bf62);
        /* 42bf62 movzx edi, word ptr [ebx + 0x12] */
        edi = rd16z((gp(g, ebx) + 0x12));
        /* 42bf66 mov esi, dword ptr [ebx + 0xc] */
        esi = rd32((gp(g, ebx) + 0xc));
        /* 42bf69 test edi, edi */
        const uint32_t t18 = (edi & edi);
        /* 42bf6b jle 0x42bfcf */
        if ((int32_t)t18 <= 0) {
        fl_z = t18 == 0; fl_s = ((int32_t)t18 < 0);
        goto L_42bfcf;
        }
        fl_z = t18 == 0; fl_s = ((int32_t)t18 < 0);
        goto L_42bf6d;
        L_42bf2d: COVX(0x42bf2d);
        /* 42bf2d lea ecx, [ecx] */
        ecx = (uint32_t)(ecx);
        goto L_42bf30;
        L_42bf6d: COVX(0x42bf6d);
        /* 42bf6d lea ecx, [ecx] */
        ecx = (uint32_t)(ecx);
        goto L_42bf70;
        L_42bf30: COVX(0x42bf30);
        /* 42bf30 mov eax, esi */
        eax = esi;
        /* 42bf32 call 0x42bdb0 */
        CALL(sub_42bdb0, 0x42bdb0u, 0x42bf37u, 0, 0);
        /* 42bf37 call 0x42c030 */
        CALL(sub_42c030, 0x42c030u, 0x42bf3cu, 0, 0);
        /* 42bf3c call 0x41bad0 */
        CALL(sub_41bad0, 0x41bad0u, 0x42bf41u, 0, 0);
        /* 42bf41 mov edx, dword ptr [esi + 0xc] */
        edx = rd32((gp(g, esi) + 0xc));
        /* 42bf44 mov eax, dword ptr [esi + 0x8] */
        eax = rd32((gp(g, esi) + 0x8));
        /* 42bf47 push edx */
        const uint32_t t19 = edx;
        esp -= 4; wr32(gp(g, esp), t19);
        /* 42bf48 push eax */
        const uint32_t t20 = eax;
        esp -= 4; wr32(gp(g, esp), t20);
        /* 42bf49 call 0x41c9b0 */
        CALL(sub_41c9b0, 0x41c9b0u, 0x42bf4eu, 0, 0);
        /* 42bf4e dec edi */
        const uint32_t t21 = (uint32_t)(edi - 1u);
        edi = t21;
        /* 42bf4f add esp, 0x8 */
        const uint32_t t22 = (uint32_t)(esp + 0x8u);
        esp = t22;
        /* 42bf52 add esi, 0x10 */
        const uint32_t t23 = (uint32_t)(esi + 0x10u);
        esi = t23;
        /* 42bf55 test edi, edi */
        const uint32_t t24 = (edi & edi);
        /* 42bf57 jg 0x42bf30 */
        if ((int32_t)t24 > 0) {
        fl_z = t24 == 0; fl_s = ((int32_t)t24 < 0);
        goto L_42bf30;
        }
        fl_z = t24 == 0; fl_s = ((int32_t)t24 < 0);
        goto L_42bf59;
        L_42bf70: COVX(0x42bf70);
        /* 42bf70 mov eax, esi */
        eax = esi;
        /* 42bf72 call 0x42bdb0 */
        CALL(sub_42bdb0, 0x42bdb0u, 0x42bf77u, 0, 0);
        /* 42bf77 mov eax, dword ptr [0x19346d8] */
        eax = rd32(g + (uint32_t)(0x19346d8u));
        /* 42bf7c mov ecx, eax */
        ecx = eax;
        /* 42bf7e and ecx, 0x3800 */
        const uint32_t t25 = (uint32_t)(ecx & 0x3800u);
        ecx = t25;
        /* 42bf84 cmp ecx, 0x800 */
        const uint32_t t26 = ecx;
        const uint32_t t27 = 0x800u;
        /* 42bf8a je 0x42bfad */
        if (t26 == t27) {
        fl_z = (uint32_t)t26 == (uint32_t)t27; fl_s = ((int32_t)(uint32_t)(t26 - t27) < 0);
        goto L_42bfad;
        }
        fl_z = (uint32_t)t26 == (uint32_t)t27; fl_s = ((int32_t)(uint32_t)(t26 - t27) < 0);
        goto L_42bf8c;
        L_42bfad: COVX(0x42bfad);
        /* 42bfad call 0x42c170 */
        CALL(sub_42c170, 0x42c170u, 0x42bfb2u, 0, 0);
        goto L_42bfb2;
        L_42bf8c: COVX(0x42bf8c);
        /* 42bf8c and eax, 0x700 */
        const uint32_t t28 = (uint32_t)(eax & 0x700u);
        eax = t28;
        /* 42bf91 cmp eax, 0x100 */
        const uint32_t t29 = eax;
        const uint32_t t30 = 0x100u;
        /* 42bf96 je 0x42bfad */
        if (t29 == t30) {
        fl_z = (uint32_t)t29 == (uint32_t)t30; fl_s = ((int32_t)(uint32_t)(t29 - t30) < 0);
        goto L_42bfad;
        }
        fl_z = (uint32_t)t29 == (uint32_t)t30; fl_s = ((int32_t)(uint32_t)(t29 - t30) < 0);
        goto L_42bf98;
        L_42bfb2: COVX(0x42bfb2);
        /* 42bfb2 call 0x41bad0 */
        CALL(sub_41bad0, 0x41bad0u, 0x42bfb7u, 0, 0);
        /* 42bfb7 mov edx, dword ptr [esi + 0xc] */
        edx = rd32((gp(g, esi) + 0xc));
        /* 42bfba mov eax, dword ptr [esi + 0x8] */
        eax = rd32((gp(g, esi) + 0x8));
        /* 42bfbd push edx */
        const uint32_t t31 = edx;
        esp -= 4; wr32(gp(g, esp), t31);
        /* 42bfbe push eax */
        const uint32_t t32 = eax;
        esp -= 4; wr32(gp(g, esp), t32);
        /* 42bfbf call 0x41c9b0 */
        CALL(sub_41c9b0, 0x41c9b0u, 0x42bfc4u, 0, 0);
        /* 42bfc4 dec edi */
        const uint32_t t33 = (uint32_t)(edi - 1u);
        edi = t33;
        /* 42bfc5 add esp, 0x8 */
        const uint32_t t34 = (uint32_t)(esp + 0x8u);
        esp = t34;
        /* 42bfc8 add esi, 0x10 */
        const uint32_t t35 = (uint32_t)(esi + 0x10u);
        esi = t35;
        /* 42bfcb test edi, edi */
        const uint32_t t36 = (edi & edi);
        /* 42bfcd jg 0x42bf70 */
        if ((int32_t)t36 > 0) {
        fl_z = t36 == 0; fl_s = ((int32_t)t36 < 0);
        goto L_42bf70;
        }
        fl_z = t36 == 0; fl_s = ((int32_t)t36 < 0);
        goto L_42bfcf;
        L_42bf98: COVX(0x42bf98);
        /* 42bf98 mov eax, dword ptr [0x1a55840] */
        eax = rd32(g + (uint32_t)(0x1a55840u));
        /* 42bf9d test eax, eax */
        const uint32_t t37 = (eax & eax);
        /* 42bf9f je 0x42bfad */
        if (t37 == 0) {
        fl_z = t37 == 0; fl_s = ((int32_t)t37 < 0);
        goto L_42bfad;
        }
        fl_z = t37 == 0; fl_s = ((int32_t)t37 < 0);
        goto L_42bfa1;
        L_42bfa1: COVX(0x42bfa1);
        /* 42bfa1 cmp byte ptr [eax], 0xe */
        const uint32_t t38 = (uint32_t)g[(uint32_t)(eax)];
        const uint32_t t39 = 0xeu;
        /* 42bfa4 jne 0x42bfad */
        if ((uint8_t)t38 != (uint8_t)t39) {
        fl_z = (uint8_t)t38 == (uint8_t)t39; fl_s = ((int8_t)(uint8_t)(t38 - t39) < 0);
        goto L_42bfad;
        }
        fl_z = (uint8_t)t38 == (uint8_t)t39; fl_s = ((int8_t)(uint8_t)(t38 - t39) < 0);
        goto L_42bfa6;
        L_42bfa6: COVX(0x42bfa6);
        /* 42bfa6 call 0x42c0a0 */
        CALL(sub_42c0a0, 0x42c0a0u, 0x42bfabu, 0, 0);
        /* 42bfab jmp 0x42bfb2 */
        goto L_42bfb2;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_42bed0_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_42bed0(s, g, SELF, 0); }
void *cdx_42bed0(void *state, uint32_t pc, void *memory) {   /* the entry point is sub_42bed0 in sa2v_chunkdraw.c (native GC-model draw, chunkdraw=1) */
    (void)pc;
    const uint32_t SELF = 0x42BED0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (__builtin_expect(pc24(s), 1)) body_42bed0(s, g, SELF, 1); else body_42bed0_pc53(s, g, SELF);
    NCOUNT(sa2v_native_logic_calls[21]);
    return memory;
}
static inline __attribute__((always_inline)) void body_41be30(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_41be30: COVX(0x41be30);
        /* 41be30 push -0x1 */
        const uint32_t t0 = 0xffffffffu;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 41be32 push 0x86fa8b */
        const uint32_t t1 = 0x86fa8bu;
        esp -= 4; wr32(gp(g, esp), t1);
        /* 41be37 mov eax, dword ptr fs:[0x0] */
        eax = rd32(g + (uint32_t)(fsbase + 0x0u));
        /* 41be3d push eax */
        const uint32_t t2 = eax;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 41be3e push ecx */
        const uint32_t t3 = ecx;
        esp -= 4; wr32(gp(g, esp), t3);
        /* 41be3f push ebx */
        const uint32_t t4 = ebx;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 41be40 push ebp */
        const uint32_t t5 = ebp;
        esp -= 4; wr32(gp(g, esp), t5);
        /* 41be41 push esi */
        const uint32_t t6 = esi;
        esp -= 4; wr32(gp(g, esp), t6);
        /* 41be42 push edi */
        const uint32_t t7 = edi;
        esp -= 4; wr32(gp(g, esp), t7);
        /* 41be43 mov eax, dword ptr [0x917300] */
        eax = rd32(g + (uint32_t)(0x917300u));
        /* 41be48 xor eax, esp */
        const uint32_t t8 = (uint32_t)(eax ^ esp);
        eax = t8;
        /* 41be4a push eax */
        const uint32_t t9 = eax;
        esp -= 4; wr32(gp(g, esp), t9);
        /* 41be4b lea eax, [esp + 0x18] */
        eax = (uint32_t)(esp + 0x18u);
        /* 41be4f mov dword ptr fs:[0x0], eax */
        wr32(g + (uint32_t)(fsbase + 0x0u), eax);
        /* 41be55 mov ebp, dword ptr [esp + 0x28] */
        ebp = rd32((gp(g, esp) + 0x28));
        /* 41be59 xor esi, esi */
        esi = 0u;
        /* 41be5b cmp ebp, esi */
        const uint32_t t10 = ebp;
        const uint32_t t11 = esi;
        /* 41be5d je 0x41c042 */
        if (t10 == t11) {
        fl_z = (uint32_t)t10 == (uint32_t)t11; fl_s = ((int32_t)(uint32_t)(t10 - t11) < 0);
        goto L_41c042;
        }
        fl_z = (uint32_t)t10 == (uint32_t)t11; fl_s = ((int32_t)(uint32_t)(t10 - t11) < 0);
        goto L_41be63;
        L_41c042: COVX(0x41c042);
        /* 41c042 mov ecx, dword ptr [esp + 0x18] */
        ecx = rd32((gp(g, esp) + 0x18));
        /* 41c046 mov dword ptr fs:[0x0], ecx */
        wr32(g + (uint32_t)(fsbase + 0x0u), ecx);
        /* 41c04d pop ecx */
        const uint32_t t12 = rd32(gp(g, esp));
        esp += 4;
        ecx = t12;
        /* 41c04e pop edi */
        const uint32_t t13 = rd32(gp(g, esp));
        esp += 4;
        edi = t13;
        /* 41c04f pop esi */
        const uint32_t t14 = rd32(gp(g, esp));
        esp += 4;
        esi = t14;
        /* 41c050 pop ebp */
        const uint32_t t15 = rd32(gp(g, esp));
        esp += 4;
        ebp = t15;
        /* 41c051 pop ebx */
        const uint32_t t16 = rd32(gp(g, esp));
        esp += 4;
        ebx = t16;
        /* 41c052 add esp, 0x10 */
        const uint32_t t17 = (uint32_t)(esp + 0x10u);
        esp = t17;
        /* 41c055 ret  */
        esp += 4;
        goto out;
        L_41be63: COVX(0x41be63);
        /* 41be63 mov eax, dword ptr [ebp + 0x18] */
        eax = rd32((gp(g, ebp) + 0x18));
        /* 41be66 cmp eax, esi */
        const uint32_t t18 = eax;
        const uint32_t t19 = esi;
        /* 41be68 je 0x41bea3 */
        if (t18 == t19) {
        fl_z = (uint32_t)t18 == (uint32_t)t19; fl_s = ((int32_t)(uint32_t)(t18 - t19) < 0);
        goto L_41bea3;
        }
        fl_z = (uint32_t)t18 == (uint32_t)t19; fl_s = ((int32_t)(uint32_t)(t18 - t19) < 0);
        goto L_41be6a;
        L_41bea3: COVX(0x41bea3);
        /* 41bea3 mov eax, dword ptr [ebp + 0x14] */
        eax = rd32((gp(g, ebp) + 0x14));
        /* 41bea6 cmp eax, esi */
        const uint32_t t20 = eax;
        const uint32_t t21 = esi;
        /* 41bea8 je 0x41bf49 */
        if (t20 == t21) {
        fl_z = (uint32_t)t20 == (uint32_t)t21; fl_s = ((int32_t)(uint32_t)(t20 - t21) < 0);
        goto L_41bf49;
        }
        fl_z = (uint32_t)t20 == (uint32_t)t21; fl_s = ((int32_t)(uint32_t)(t20 - t21) < 0);
        goto L_41beae;
        L_41be6a: COVX(0x41be6a);
        /* 41be6a cmp byte ptr [esp + 0x2c], 0x0 */
        const uint32_t t22 = (uint32_t)g[(uint32_t)(esp + 0x2cu)];
        const uint32_t t23 = 0x0u;
        /* 41be6f je 0x41c042 */
        if ((uint8_t)t22 == (uint8_t)t23) {
        fl_z = (uint8_t)t22 == (uint8_t)t23; fl_s = ((int8_t)(uint8_t)(t22 - t23) < 0);
        goto L_41c042;
        }
        fl_z = (uint8_t)t22 == (uint8_t)t23; fl_s = ((int8_t)(uint8_t)(t22 - t23) < 0);
        goto L_41be75;
        L_41bf49: COVX(0x41bf49);
        /* 41bf49 mov ecx, dword ptr [0x1933efc] */
        ecx = rd32(g + (uint32_t)(0x1933efcu));
        /* 41bf4f xor eax, eax */
        eax = 0u;
        fl_z = 0u == 0; fl_s = ((int32_t)0u < 0);
        goto L_41bf51;
        L_41beae: COVX(0x41beae);
        /* 41beae cmp byte ptr [esp + 0x2c], 0x0 */
        const uint32_t t24 = (uint32_t)g[(uint32_t)(esp + 0x2cu)];
        const uint32_t t25 = 0x0u;
        /* 41beb3 je 0x41c042 */
        if ((uint8_t)t24 == (uint8_t)t25) {
        fl_z = (uint8_t)t24 == (uint8_t)t25; fl_s = ((int8_t)(uint8_t)(t24 - t25) < 0);
        goto L_41c042;
        }
        fl_z = (uint8_t)t24 == (uint8_t)t25; fl_s = ((int8_t)(uint8_t)(t24 - t25) < 0);
        goto L_41beb9;
        L_41be75: COVX(0x41be75);
        /* 41be75 mov edi, dword ptr [eax + 0x50] */
        edi = rd32((gp(g, eax) + 0x50));
        /* 41be78 mov ecx, dword ptr [0x1a557c0] */
        ecx = rd32(g + (uint32_t)(0x1a557c0u));
        /* 41be7e mov edx, dword ptr [ecx] */
        edx = rd32(gp(g, ecx));
        /* 41be80 mov edx, dword ptr [edx + 0x40] */
        edx = rd32((gp(g, edx) + 0x40));
        /* 41be83 push esi */
        const uint32_t t26 = esi;
        esp -= 4; wr32(gp(g, esp), t26);
        /* 41be84 push esi */
        const uint32_t t27 = esi;
        esp -= 4; wr32(gp(g, esp), t27);
        /* 41be85 push esi */
        const uint32_t t28 = esi;
        esp -= 4; wr32(gp(g, esp), t28);
        /* 41be86 push edi */
        const uint32_t t29 = edi;
        esp -= 4; wr32(gp(g, esp), t29);
        /* 41be87 push esi */
        const uint32_t t30 = esi;
        esp -= 4; wr32(gp(g, esp), t30);
        /* 41be88 push eax */
        const uint32_t t31 = eax;
        esp -= 4; wr32(gp(g, esp), t31);
        /* 41be89 mov eax, dword ptr [ebp] */
        eax = rd32(gp(g, ebp));
        /* 41be8c push eax */
        const uint32_t t32 = eax;
        esp -= 4; wr32(gp(g, esp), t32);
        /* 41be8d call 0xfeed0020 */
        CALL(sub_feed0020, 0xfeed0020u, 0x41be8fu, 0, 0);
        /* 41be8f mov ecx, dword ptr [esp + 0x18] */
        ecx = rd32((gp(g, esp) + 0x18));
        /* 41be93 mov dword ptr fs:[0x0], ecx */
        wr32(g + (uint32_t)(fsbase + 0x0u), ecx);
        /* 41be9a pop ecx */
        const uint32_t t33 = rd32(gp(g, esp));
        esp += 4;
        ecx = t33;
        /* 41be9b pop edi */
        const uint32_t t34 = rd32(gp(g, esp));
        esp += 4;
        edi = t34;
        /* 41be9c pop esi */
        const uint32_t t35 = rd32(gp(g, esp));
        esp += 4;
        esi = t35;
        /* 41be9d pop ebp */
        const uint32_t t36 = rd32(gp(g, esp));
        esp += 4;
        ebp = t36;
        /* 41be9e pop ebx */
        const uint32_t t37 = rd32(gp(g, esp));
        esp += 4;
        ebx = t37;
        /* 41be9f add esp, 0x10 */
        const uint32_t t38 = (uint32_t)(esp + 0x10u);
        esp = t38;
        /* 41bea2 ret  */
        esp += 4;
        goto out;
        L_41bf51: COVX(0x41bf51);
        /* 41bf51 cmp dword ptr [8*eax + 0x174bb60], ecx */
        const uint32_t t39 = rd32(g + (uint32_t)(8*eax + 0x174bb60u));
        const uint32_t t40 = ecx;
        /* 41bf58 je 0x41bf78 */
        if (t39 == t40) {
        fl_z = (uint32_t)t39 == (uint32_t)t40; fl_s = ((int32_t)(uint32_t)(t39 - t40) < 0);
        goto L_41bf78;
        }
        fl_z = (uint32_t)t39 == (uint32_t)t40; fl_s = ((int32_t)(uint32_t)(t39 - t40) < 0);
        goto L_41bf5a;
        L_41beb9: COVX(0x41beb9);
        /* 41beb9 mov ecx, dword ptr [ebp + 0x10] */
        ecx = rd32((gp(g, ebp) + 0x10));
        /* 41bebc mov edx, dword ptr [ebp + 0x8] */
        edx = rd32((gp(g, ebp) + 0x8));
        /* 41bebf push ecx */
        const uint32_t t41 = ecx;
        esp -= 4; wr32(gp(g, esp), t41);
        /* 41bec0 mov ecx, dword ptr [ebp] */
        ecx = rd32(gp(g, ebp));
        /* 41bec3 push eax */
        const uint32_t t42 = eax;
        esp -= 4; wr32(gp(g, esp), t42);
        /* 41bec4 mov eax, dword ptr [ebp + 0x4] */
        eax = rd32((gp(g, ebp) + 0x4));
        /* 41bec7 push edx */
        const uint32_t t43 = edx;
        esp -= 4; wr32(gp(g, esp), t43);
        /* 41bec8 push eax */
        const uint32_t t44 = eax;
        esp -= 4; wr32(gp(g, esp), t44);
        /* 41bec9 push ecx */
        const uint32_t t45 = ecx;
        esp -= 4; wr32(gp(g, esp), t45);
        /* 41beca mov dl, 0x1 */
        edx = (edx & ~(0xFFu << 0)) | (((0x1u) & 0xFFu) << 0);
        /* 41becc call 0x4240a0 */
        CALL(sub_4240a0, 0x4240a0u, 0x41bed1u, 0, 0);
        /* 41bed1 cmp dword ptr [ebp + 0x18], esi */
        const uint32_t t46 = rd32((gp(g, ebp) + 0x18));
        const uint32_t t47 = esi;
        /* 41bed4 jne 0x41c042 */
        if (t46 != t47) {
        fl_z = (uint32_t)t46 == (uint32_t)t47; fl_s = ((int32_t)(uint32_t)(t46 - t47) < 0);
        goto L_41c042;
        }
        fl_z = (uint32_t)t46 == (uint32_t)t47; fl_s = ((int32_t)(uint32_t)(t46 - t47) < 0);
        goto L_41beda;
        L_41bf78: COVX(0x41bf78);
        /* 41bf78 mov edi, dword ptr [8*eax + 0x174bb64] */
        edi = rd32(g + (uint32_t)(8*eax + 0x174bb64u));
        /* 41bf7f mov dword ptr [esp + 0x28], edi */
        wr32((gp(g, esp) + 0x28), edi);
        /* 41bf83 jmp 0x41bf66 */
        goto L_41bf66;
        L_41bf5a: COVX(0x41bf5a);
        /* 41bf5a inc eax */
        const uint32_t t48 = (uint32_t)(eax + 1u);
        eax = t48;
        /* 41bf5b cmp eax, 0x7 */
        const uint32_t t49 = eax;
        const uint32_t t50 = 0x7u;
        /* 41bf5e jl 0x41bf51 */
        if ((int32_t)t49 < (int32_t)t50) {
        fl_z = (uint32_t)t49 == (uint32_t)t50; fl_s = ((int32_t)(uint32_t)(t49 - t50) < 0);
        goto L_41bf51;
        }
        fl_z = (uint32_t)t49 == (uint32_t)t50; fl_s = ((int32_t)(uint32_t)(t49 - t50) < 0);
        goto L_41bf60;
        L_41beda: COVX(0x41beda);
        /* 41beda push 0x5c */
        const uint32_t t51 = 0x5cu;
        esp -= 4; wr32(gp(g, esp), t51);
        /* 41bedc call 0x7a5da1 */
        CALL(sub_7a5da1, 0x7a5da1u, 0x41bee1u, 0, 0);
        /* 41bee1 add esp, 0x4 */
        const uint32_t t52 = (uint32_t)(esp + 0x4u);
        esp = t52;
        /* 41bee4 mov dword ptr [esp + 0x28], eax */
        wr32((gp(g, esp) + 0x28), eax);
        /* 41bee8 mov dword ptr [esp + 0x20], esi */
        wr32((gp(g, esp) + 0x20), esi);
        /* 41beec cmp eax, esi */
        const uint32_t t53 = eax;
        const uint32_t t54 = esi;
        /* 41beee je 0x41bef8 */
        if (t53 == t54) {
        fl_z = (uint32_t)t53 == (uint32_t)t54; fl_s = ((int32_t)(uint32_t)(t53 - t54) < 0);
        goto L_41bef8;
        }
        fl_z = (uint32_t)t53 == (uint32_t)t54; fl_s = ((int32_t)(uint32_t)(t53 - t54) < 0);
        goto L_41bef0;
        L_41bf66: COVX(0x41bf66);
        /* 41bf66 mov ecx, dword ptr [0x1933f04] */
        ecx = rd32(g + (uint32_t)(0x1933f04u));
        /* 41bf6c cmp edi, 0x5 */
        const uint32_t t55 = edi;
        const uint32_t t56 = 0x5u;
        /* 41bf6f ja 0x41bfac */
        if (t55 > t56) {
        fl_z = (uint32_t)t55 == (uint32_t)t56; fl_s = ((int32_t)(uint32_t)(t55 - t56) < 0);
        goto L_41bfac;
        }
        fl_z = (uint32_t)t55 == (uint32_t)t56; fl_s = ((int32_t)(uint32_t)(t55 - t56) < 0);
        goto L_41bf71;
        L_41bf60: COVX(0x41bf60);
        /* 41bf60 mov dword ptr [esp + 0x28], esi */
        wr32((gp(g, esp) + 0x28), esi);
        /* 41bf64 mov edi, esi */
        edi = esi;
        goto L_41bf66;
        L_41bef8: COVX(0x41bef8);
        /* 41bef8 xor eax, eax */
        eax = 0u;
        fl_z = 0u == 0; fl_s = ((int32_t)0u < 0);
        goto L_41befa;
        L_41bef0: COVX(0x41bef0);
        /* 41bef0 push eax */
        const uint32_t t57 = eax;
        esp -= 4; wr32(gp(g, esp), t57);
        /* 41bef1 call 0x85eda0 */
        CALL(sub_85eda0, 0x85eda0u, 0x41bef6u, 0, 0);
        /* 41bef6 jmp 0x41befa */
        goto L_41befa;
        L_41bfac: COVX(0x41bfac);
        /* 41bfac cmp byte ptr [esp + 0x2c], 0x0 */
        const uint32_t t58 = (uint32_t)g[(uint32_t)(esp + 0x2cu)];
        const uint32_t t59 = 0x0u;
        /* 41bfb1 mov eax, dword ptr [0x174f7e8] */
        eax = rd32(g + (uint32_t)(0x174f7e8u));
        /* 41bfb6 mov ebx, dword ptr [eax + 0x24] */
        ebx = rd32((gp(g, eax) + 0x24));
        /* 41bfb9 je 0x41bfe0 */
        if ((uint8_t)t58 == (uint8_t)t59) {
        fl_z = (uint8_t)t58 == (uint8_t)t59; fl_s = ((int8_t)(uint8_t)(t58 - t59) < 0);
        goto L_41bfe0;
        }
        fl_z = (uint8_t)t58 == (uint8_t)t59; fl_s = ((int8_t)(uint8_t)(t58 - t59) < 0);
        goto L_41bfbb;
        L_41bf71: COVX(0x41bf71);
        /* 41bf71 jmp dword ptr [4*edi + 0x41c058] */
        switch (edi) {
        case 0u:
        goto L_41bf85;
        case 1u:
        goto L_41bf89;
        case 2u:
        goto L_41bf94;
        case 3u:
        goto L_41bf99;
        case 4u:
        goto L_41bfa9;
        case 5u:
        goto L_41bfa9;
        default: __builtin_unreachable();
        }
        L_41befa: COVX(0x41befa);
        /* 41befa mov dword ptr [esp + 0x20], 0xffffffff */
        wr32((gp(g, esp) + 0x20), 0xffffffffu);
        /* 41bf02 mov edx, dword ptr [ebp + 0x14] */
        edx = rd32((gp(g, ebp) + 0x14));
        /* 41bf05 mov ecx, dword ptr [ebp + 0x4] */
        ecx = rd32((gp(g, ebp) + 0x4));
        /* 41bf08 mov edi, dword ptr [ebp + 0x10] */
        edi = rd32((gp(g, ebp) + 0x10));
        /* 41bf0b mov ebx, dword ptr [ebp + 0xc] */
        ebx = rd32((gp(g, ebp) + 0xc));
        /* 41bf0e push edx */
        const uint32_t t60 = edx;
        esp -= 4; wr32(gp(g, esp), t60);
        /* 41bf0f push ecx */
        const uint32_t t61 = ecx;
        esp -= 4; wr32(gp(g, esp), t61);
        /* 41bf10 mov esi, eax */
        esi = eax;
        /* 41bf12 mov dword ptr [ebp + 0x18], eax */
        wr32((gp(g, ebp) + 0x18), eax);
        /* 41bf15 call 0x85ec90 */
        CALL(sub_85ec90, 0x85ec90u, 0x41bf1au, 0, 0);
        /* 41bf1a mov eax, dword ptr [ebp + 0x14] */
        eax = rd32((gp(g, ebp) + 0x14));
        /* 41bf1d test eax, eax */
        const uint32_t t62 = (eax & eax);
        /* 41bf1f je 0x41c042 */
        if (t62 == 0) {
        fl_z = t62 == 0; fl_s = ((int32_t)t62 < 0);
        goto L_41c042;
        }
        fl_z = t62 == 0; fl_s = ((int32_t)t62 < 0);
        goto L_41bf25;
        L_41bfe0: COVX(0x41bfe0);
        /* 41bfe0 mov edx, dword ptr [esp + 0x28] */
        edx = rd32((gp(g, esp) + 0x28));
        /* 41bfe4 imul ecx, ebx */
        const uint32_t t63 = (uint32_t)(ecx * ebx);
        ecx = t63;
        /* 41bfe7 mov edi, ecx */
        edi = ecx;
        /* 41bfe9 mov dword ptr [ebp], eax */
        wr32(gp(g, ebp), eax);
        /* 41bfec mov dword ptr [ebp + 0x4], edx */
        wr32((gp(g, ebp) + 0x4), edx);
        /* 41bfef mov dword ptr [ebp + 0x8], esi */
        wr32((gp(g, ebp) + 0x8), esi);
        /* 41bff2 mov eax, dword ptr [0x1933f04] */
        eax = rd32(g + (uint32_t)(0x1933f04u));
        /* 41bff7 push edi */
        const uint32_t t64 = edi;
        esp -= 4; wr32(gp(g, esp), t64);
        /* 41bff8 mov dword ptr [ebp + 0xc], eax */
        wr32((gp(g, ebp) + 0xc), eax);
        /* 41bffb call 0x7a4b64 */
        CALL(sub_7a4b64, 0x7a4b64u, 0x41c000u, 0, 0);
        /* 41c000 mov dword ptr [ebp + 0x14], eax */
        wr32((gp(g, ebp) + 0x14), eax);
        /* 41c003 mov dword ptr [ebp + 0x10], ebx */
        wr32((gp(g, ebp) + 0x10), ebx);
        /* 41c006 mov ecx, dword ptr [0x1933ef8] */
        ecx = rd32(g + (uint32_t)(0x1933ef8u));
        /* 41c00c mov edx, dword ptr [0x1933f08] */
        edx = rd32(g + (uint32_t)(0x1933f08u));
        /* 41c012 add esp, 0x4 */
        const uint32_t t65 = (uint32_t)(esp + 0x4u);
        esp = t65;
        /* 41c015 push edi */
        const uint32_t t66 = edi;
        esp -= 4; wr32(gp(g, esp), t66);
        /* 41c016 add edx, ecx */
        const uint32_t t67 = (uint32_t)(edx + ecx);
        edx = t67;
        /* 41c018 push edx */
        const uint32_t t68 = edx;
        esp -= 4; wr32(gp(g, esp), t68);
        /* 41c019 push eax */
        const uint32_t t69 = eax;
        esp -= 4; wr32(gp(g, esp), t69);
        /* 41c01a call 0x7ab860 */
        CALL(sub_7ab860, 0x7ab860u, 0x41c01fu, 0, 0);
        /* 41c01f add esp, 0xc */
        const uint32_t t70 = (uint32_t)(esp + 0xcu);
        esp = t70;
        /* 41c022 xor eax, eax */
        eax = 0u;
        /* 41c024 mov dword ptr [0x1933efc], eax */
        wr32(g + (uint32_t)(0x1933efcu), eax);
        /* 41c029 mov dword ptr [0x1933f00], eax */
        wr32(g + (uint32_t)(0x1933f00u), eax);
        /* 41c02e mov dword ptr [0x1933f04], eax */
        wr32(g + (uint32_t)(0x1933f04u), eax);
        /* 41c033 mov dword ptr [0x1933f08], eax */
        wr32(g + (uint32_t)(0x1933f08u), eax);
        /* 41c038 mov dword ptr [0x1933f10], eax */
        wr32(g + (uint32_t)(0x1933f10u), eax);
        /* 41c03d mov dword ptr [0x1933f14], eax */
        wr32(g + (uint32_t)(0x1933f14u), eax);
        fl_z = 0u == 0; fl_s = ((int32_t)0u < 0);
        goto L_41c042;
        L_41bfbb: COVX(0x41bfbb);
        /* 41bfbb mov edx, dword ptr [0x1933ef8] */
        edx = rd32(g + (uint32_t)(0x1933ef8u));
        /* 41bfc1 mov ecx, dword ptr [0x1933f08] */
        ecx = rd32(g + (uint32_t)(0x1933f08u));
        /* 41bfc7 push ebx */
        const uint32_t t71 = ebx;
        esp -= 4; wr32(gp(g, esp), t71);
        /* 41bfc8 add ecx, edx */
        const uint32_t t72 = (uint32_t)(ecx + edx);
        ecx = t72;
        /* 41bfca push ecx */
        const uint32_t t73 = ecx;
        esp -= 4; wr32(gp(g, esp), t73);
        /* 41bfcb push esi */
        const uint32_t t74 = esi;
        esp -= 4; wr32(gp(g, esp), t74);
        /* 41bfcc push edi */
        const uint32_t t75 = edi;
        esp -= 4; wr32(gp(g, esp), t75);
        /* 41bfcd push eax */
        const uint32_t t76 = eax;
        esp -= 4; wr32(gp(g, esp), t76);
        /* 41bfce xor dl, dl */
        edx = (edx & ~(0xFFu << 0)) | (((0u) & 0xFFu) << 0);
        /* 41bfd0 call 0x4240a0 */
        CALL(sub_4240a0, 0x4240a0u, 0x41bfd5u, 0, 0);
        /* 41bfd5 mov ecx, dword ptr [0x1933f04] */
        ecx = rd32(g + (uint32_t)(0x1933f04u));
        /* 41bfdb mov eax, dword ptr [0x174f7e8] */
        eax = rd32(g + (uint32_t)(0x174f7e8u));
        fl_z = 0u == 0; fl_s = ((int32_t)0u < 0);
        goto L_41bfe0;
        L_41bf85: COVX(0x41bf85);
        /* 41bf85 mov esi, ecx */
        esi = ecx;
        /* 41bf87 jmp 0x41bfac */
        goto L_41bfac;
        L_41bf89: COVX(0x41bf89);
        /* 41bf89 mov eax, ecx */
        eax = ecx;
        /* 41bf8b cdq  */
        edx = (uint32_t)((int32_t)eax >> 31);
        /* 41bf8c sub eax, edx */
        const uint32_t t77 = (uint32_t)(eax - edx);
        const uint32_t t78 = eax;
        eax = t77;
        /* 41bf8e mov esi, eax */
        esi = eax;
        /* 41bf90 sar esi */
        const uint32_t t79 = (uint32_t)((int32_t)esi >> 1);
        esi = t79;
        /* 41bf92 jmp 0x41bfac */
        fl_z = t79 == 0; fl_s = ((int32_t)t79 < 0);
        goto L_41bfac;
        L_41bf94: COVX(0x41bf94);
        /* 41bf94 lea esi, [ecx - 0x1] */
        esi = (uint32_t)(ecx + 0xffffffffu);
        /* 41bf97 jmp 0x41bfac */
        goto L_41bfac;
        L_41bf99: COVX(0x41bf99);
        /* 41bf99 mov eax, 0x55555556 */
        eax = 0x55555556u;
        /* 41bf9e imul ecx */
        const int64_t t80 = (int64_t)(int32_t)eax * (int32_t)ecx;
        eax = (uint32_t)t80; edx = (uint32_t)((uint64_t)t80 >> 32);
        /* 41bfa0 mov esi, edx */
        esi = edx;
        /* 41bfa2 shr esi, 0x1f */
        const uint32_t t81 = (uint32_t)(esi >> 31);
        esi = t81;
        /* 41bfa5 add esi, edx */
        const uint32_t t82 = (uint32_t)(esi + edx);
        esi = t82;
        /* 41bfa7 jmp 0x41bfac */
        fl_z = t82 == 0; fl_s = ((int32_t)t82 < 0);
        goto L_41bfac;
        L_41bfa9: COVX(0x41bfa9);
        /* 41bfa9 lea esi, [ecx - 0x2] */
        esi = (uint32_t)(ecx + 0xfffffffeu);
        goto L_41bfac;
        L_41bf25: COVX(0x41bf25);
        /* 41bf25 push eax */
        const uint32_t t83 = eax;
        esp -= 4; wr32(gp(g, esp), t83);
        /* 41bf26 call 0x7a613f */
        CALL(sub_7a613f, 0x7a613fu, 0x41bf2bu, 0, 0);
        /* 41bf2b add esp, 0x4 */
        const uint32_t t84 = (uint32_t)(esp + 0x4u);
        esp = t84;
        /* 41bf2e mov dword ptr [ebp + 0x14], 0x0 */
        wr32((gp(g, ebp) + 0x14), 0x0u);
        /* 41bf35 mov ecx, dword ptr [esp + 0x18] */
        ecx = rd32((gp(g, esp) + 0x18));
        /* 41bf39 mov dword ptr fs:[0x0], ecx */
        wr32(g + (uint32_t)(fsbase + 0x0u), ecx);
        /* 41bf40 pop ecx */
        const uint32_t t85 = rd32(gp(g, esp));
        esp += 4;
        ecx = t85;
        /* 41bf41 pop edi */
        const uint32_t t86 = rd32(gp(g, esp));
        esp += 4;
        edi = t86;
        /* 41bf42 pop esi */
        const uint32_t t87 = rd32(gp(g, esp));
        esp += 4;
        esi = t87;
        /* 41bf43 pop ebp */
        const uint32_t t88 = rd32(gp(g, esp));
        esp += 4;
        ebp = t88;
        /* 41bf44 pop ebx */
        const uint32_t t89 = rd32(gp(g, esp));
        esp += 4;
        ebx = t89;
        /* 41bf45 add esp, 0x10 */
        const uint32_t t90 = (uint32_t)(esp + 0x10u);
        esp = t90;
        /* 41bf48 ret  */
        esp += 4;
        goto out;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_41be30_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_41be30(s, g, SELF, 0); }
void *sub_41be30(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x41BE30U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (__builtin_expect(pc24(s), 1)) body_41be30(s, g, SELF, 1); else body_41be30_pc53(s, g, SELF);
    NCOUNT(sa2v_native_logic_calls[22]);
    return memory;
}
static inline __attribute__((always_inline)) int body_4479e0(u8 *s, u8 *g, const uint32_t SELF, const int p24, const int fast) {
    X86C_PROLOGUE
    R24X_ENTER(case 1: goto R24X_L_1; case 2: goto R24X_L_2; case 3: goto R24X_L_3; case 4: goto R24X_L_4; case 5: goto R24X_L_5; case 6: goto R24X_L_6; case 7: goto R24X_L_7; case 8: goto R24X_L_8; case 9: goto R24X_L_9; case 10: goto R24X_L_10; case 11: goto R24X_L_11; case 12: goto R24X_L_12; case 13: goto R24X_L_13; case 14: goto R24X_L_14; case 15: goto R24X_L_15; case 16: goto R24X_L_16; case 17: goto R24X_L_17; case 18: goto R24X_L_18; case 19: goto R24X_L_19; case 20: goto R24X_L_20; case 21: goto R24X_L_21; case 22: goto R24X_L_22; case 23: goto R24X_L_23; case 24: goto R24X_L_24; case 25: goto R24X_L_25; case 26: goto R24X_L_26; case 27: goto R24X_L_27; case 28: goto R24X_L_28; case 29: goto R24X_L_29; case 30: goto R24X_L_30; case 31: goto R24X_L_31; case 32: goto R24X_L_32; case 33: goto R24X_L_33; case 34: goto R24X_L_34; case 35: goto R24X_L_35; case 36: goto R24X_L_36; case 37: goto R24X_L_37; case 38: goto R24X_L_38; case 39: goto R24X_L_39; case 40: goto R24X_L_40; case 41: goto R24X_L_41; case 42: goto R24X_L_42; case 43: goto R24X_L_43; case 44: goto R24X_L_44; case 45: goto R24X_L_45; case 46: goto R24X_L_46; case 47: goto R24X_L_47; case 48: goto R24X_L_48; case 49: goto R24X_L_49; case 50: goto R24X_L_50; case 51: goto R24X_L_51; case 52: goto R24X_L_52; case 53: goto R24X_L_53; case 54: goto R24X_L_54; case 55: goto R24X_L_55; case 56: goto R24X_L_56; case 57: goto R24X_L_57; case 58: goto R24X_L_58; case 59: goto R24X_L_59; case 60: goto R24X_L_60; case 61: goto R24X_L_61; case 62: goto R24X_L_62; case 63: goto R24X_L_63; case 64: goto R24X_L_64; case 65: goto R24X_L_65; case 66: goto R24X_L_66; case 67: goto R24X_L_67; case 68: goto R24X_L_68; case 69: goto R24X_L_69; case 70: goto R24X_L_70; case 71: goto R24X_L_71; case 72: goto R24X_L_72; case 73: goto R24X_L_73; case 74: goto R24X_L_74; case 75: goto R24X_L_75; case 76: goto R24X_L_76; case 77: goto R24X_L_77; case 78: goto R24X_L_78; case 79: goto R24X_L_79; case 80: goto R24X_L_80; case 81: goto R24X_L_81; case 82: goto R24X_L_82; case 83: goto R24X_L_83; case 84: goto R24X_L_84; case 85: goto R24X_L_85; case 86: goto R24X_L_86; case 87: goto R24X_L_87; case 88: goto R24X_L_88; case 89: goto R24X_L_89; case 90: goto R24X_L_90; case 91: goto R24X_L_91; case 92: goto R24X_L_92; case 93: goto R24X_L_93; case 94: goto R24X_L_94; case 95: goto R24X_L_95; case 96: goto R24X_L_96;, r24x_xd, , 0)
        L_4479e0: COVX(0x4479e0);
        /* 4479e0 sub esp, 0x5c */
        const uint32_t t0 = (uint32_t)(esp - 0x5cu);
        const uint32_t t1 = esp;
        esp = t0;
        /* 4479e3 push ebx */
        const uint32_t t2 = ebx;
        esp -= 4; XW32(gp(g, esp), t2);
        /* 4479e4 push ebp */
        const uint32_t t3 = ebp;
        esp -= 4; XW32(gp(g, esp), t3);
        /* 4479e5 push esi */
        const uint32_t t4 = esi;
        esp -= 4; XW32(gp(g, esp), t4);
        /* 4479e6 push edi */
        const uint32_t t5 = edi;
        esp -= 4; XW32(gp(g, esp), t5);
        /* 4479e7 mov edi, eax */
        edi = eax;
        /* 4479e9 mov ebp, dword ptr [edi + 0x14] */
        ebp = rd32((gp(g, edi) + 0x14));
        /* 4479ec mov eax, dword ptr [ebp + 0x4] */
        eax = rd32((gp(g, ebp) + 0x4));
        /* 4479ef mov ebx, dword ptr [eax] */
        ebx = rd32(gp(g, eax));
        /* 4479f1 mov eax, dword ptr [edi + 0x18] */
        eax = rd32((gp(g, edi) + 0x18));
        /* 4479f4 mov ecx, dword ptr [eax + 0x4] */
        ecx = rd32((gp(g, eax) + 0x4));
        /* 4479f7 mov esi, dword ptr [ecx] */
        esi = rd32(gp(g, ecx));
        /* 4479f9 movsx ecx, byte ptr [edi] */
        ecx = (uint32_t)(int32_t)(int8_t)(uint32_t)g[(uint32_t)(edi)];
        /* 4479fc add ebx, 0x8 */
        const uint32_t t6 = (uint32_t)(ebx + 0x8u);
        ebx = t6;
        /* 4479ff add esi, 0x8 */
        const uint32_t t7 = (uint32_t)(esi + 0x8u);
        esi = t7;
        /* 447a02 cmp ecx, 0x13 */
        const uint32_t t8 = ecx;
        const uint32_t t9 = 0x13u;
        /* 447a05 ja 0x4482e5 */
        if (t8 > t9) {
        fl_z = (uint32_t)t8 == (uint32_t)t9; fl_s = ((int32_t)(uint32_t)(t8 - t9) < 0);
        goto L_4482e5;
        }
        fl_z = (uint32_t)t8 == (uint32_t)t9; fl_s = ((int32_t)(uint32_t)(t8 - t9) < 0);
        goto L_447a0b;
        L_4482e5: COVX(0x4482e5);
        /* 4482e5 pop edi */
        const uint32_t t10 = rd32(gp(g, esp));
        esp += 4;
        edi = t10;
        /* 4482e6 pop esi */
        const uint32_t t11 = rd32(gp(g, esp));
        esp += 4;
        esi = t11;
        /* 4482e7 pop ebp */
        const uint32_t t12 = rd32(gp(g, esp));
        esp += 4;
        ebp = t12;
        /* 4482e8 pop ebx */
        const uint32_t t13 = rd32(gp(g, esp));
        esp += 4;
        ebx = t13;
        /* 4482e9 add esp, 0x5c */
        const uint32_t t14 = (uint32_t)(esp + 0x5cu);
        esp = t14;
        /* 4482ec ret  */
        esp += 4;
        goto out;
        L_447a0b: COVX(0x447a0b);
        /* 447a0b jmp dword ptr [4*ecx + 0x44a1cc] */
        switch (ecx) {
        case 0u:
        goto L_447a12;
        case 1u:
        goto L_447ae9;
        case 2u:
        goto L_447bc7;
        case 3u:
        goto L_447ae9;
        case 4u:
        goto L_447cfa;
        case 5u:
        goto L_447e5f;
        case 6u:
        goto L_44a1a2;
        case 7u:
        goto L_44a1b6;
        case 8u:
        goto L_447f37;
        case 9u:
        goto L_447f60;
        case 10u:
        goto L_447f89;
        case 11u:
        goto L_447fa1;
        case 12u:
        goto L_447fbb;
        case 13u:
        goto L_447fcf;
        case 14u:
        goto L_4482ed;
        case 15u:
        goto L_448893;
        case 16u:
        goto L_448d8e;
        case 17u:
        goto L_44929f;
        case 18u:
        goto L_4496c5;
        case 19u:
        goto L_449b57;
        default: __builtin_unreachable();
        }
        L_447a12: COVX(0x447a12);
        /* 447a12 mov ecx, dword ptr [edi + 0xc] */
        ecx = rd32((gp(g, edi) + 0xc));
        /* 447a15 fld dword ptr [edi + 0x4] */
        const double t15 = (double)ldf((gp(g, edi) + 0x4));
        /* 447a18 mov edx, dword ptr [edi + 0x10] */
        edx = rd32((gp(g, edi) + 0x10));
        /* 447a1b fstp dword ptr [esp + 0x44] */
        XSTF((gp(g, esp) + 0x44), (float)t15);
        /* 447a1f add edx, ecx */
        const uint32_t t16 = (uint32_t)(edx + ecx);
        edx = t16;
        /* 447a21 mov dword ptr [edi + 0xc], edx */
        XW32((gp(g, edi) + 0xc), edx);
        /* 447a24 mov edx, dword ptr [eax + 0x4] */
        edx = rd32((gp(g, eax) + 0x4));
        /* 447a27 fld dword ptr [edx + 0x14] */
        const double t17 = (double)ldf((gp(g, edx) + 0x14));
        /* 447a2a mov dword ptr [esp + 0x50], ecx */
        XW32((gp(g, esp) + 0x50), ecx);
        /* 447a2e mov ecx, dword ptr [edi + 0x8] */
        ecx = rd32((gp(g, edi) + 0x8));
        /* 447a31 fstp dword ptr [esp + 0x38] */
        XSTF((gp(g, esp) + 0x38), (float)t17);
        /* 447a35 movsx edi, word ptr [edi + 0x2] */
        edi = (uint32_t)(int32_t)(int16_t)rd16z((gp(g, edi) + 0x2));
        /* 447a39 mov dword ptr [esp + 0x58], ecx */
        XW32((gp(g, esp) + 0x58), ecx);
        /* 447a3d test edi, edi */
        const uint32_t t18 = (edi & edi);
        /* 447a3f jle 0x4482e5 */
        if ((int32_t)t18 <= 0) {
        fl_z = t18 == 0; fl_s = ((int32_t)t18 < 0);
        R24X_LOOPCHK();
        goto L_4482e5;
        }
        fl_z = t18 == 0; fl_s = ((int32_t)t18 < 0);
        goto L_447a45;
        L_447ae9: COVX(0x447ae9);
        /* 447ae9 mov eax, dword ptr [edi + 0xc] */
        eax = rd32((gp(g, edi) + 0xc));
        /* 447aec mov dword ptr [esp + 0x50], eax */
        XW32((gp(g, esp) + 0x50), eax);
        /* 447af0 call 0x7a89d8 */
        R24X_CHK(0);
        CALL(sub_7a89d8, 0x7a89d8u, 0x447af5u, 0, 0);
        R24X_L_1: R24X_SEG(1, r24x_xd, 0);
        /* 447af5 mov dword ptr [esp + 0x58], eax */
        XW32((gp(g, esp) + 0x58), eax);
        /* 447af9 fild dword ptr [esp + 0x58] */
        const double t19 = (double)(int32_t)rd32((gp(g, esp) + 0x58));
        /* 447afd fmul qword ptr [0x904e90] */
        const double t20 = RX(t19 * ldd(g + (uint32_t)(0x904e90u)));
        /* 447b03 fadd qword ptr [0x904dd8] */
        const double t21 = RX(t20 + ldd(g + (uint32_t)(0x904dd8u)));
        /* 447b09 fimul dword ptr [edi + 0x10] */
        const double t22 = RX(t21 * (double)(int32_t)rd32((gp(g, edi) + 0x10)));
        /* 447b0c fmul qword ptr [0x904eb8] */
        const double t23 = RX(t22 * ldd(g + (uint32_t)(0x904eb8u)));
        /* 447b12 fiadd dword ptr [edi + 0xc] */
        const double t24 = RX(t23 + (double)(int32_t)rd32((gp(g, edi) + 0xc)));
        /* 447b15 call 0x8287c0 */
        { const double n0_ = t24; x[0] = n0_; }
        R24X_CHK(1);
        CALL(sub_8287c0, 0x8287c0u, 0x447b1au, 1, 0);
        R24X_L_2: R24X_SEG(2, r24x_xd, 0);
        /* 447b1a fld dword ptr [edi + 0x4] */
        const double t25 = (double)ldf((gp(g, edi) + 0x4));
        /* 447b1d mov ecx, dword ptr [edi + 0x8] */
        ecx = rd32((gp(g, edi) + 0x8));
        /* 447b20 fstp dword ptr [esp + 0x44] */
        XSTF((gp(g, esp) + 0x44), (float)t25);
        /* 447b24 mov dword ptr [edi + 0xc], eax */
        XW32((gp(g, edi) + 0xc), eax);
        /* 447b27 movsx edi, word ptr [edi + 0x2] */
        edi = (uint32_t)(int32_t)(int16_t)rd16z((gp(g, edi) + 0x2));
        /* 447b2b mov dword ptr [esp + 0x58], ecx */
        XW32((gp(g, esp) + 0x58), ecx);
        /* 447b2f test edi, edi */
        const uint32_t t26 = (edi & edi);
        /* 447b31 jle 0x4482e5 */
        if ((int32_t)t26 <= 0) {
        fl_z = t26 == 0; fl_s = ((int32_t)t26 < 0);
        R24X_LOOPCHK();
        goto L_4482e5;
        }
        fl_z = t26 == 0; fl_s = ((int32_t)t26 < 0);
        goto L_447b37;
        L_447bc7: COVX(0x447bc7);
        /* 447bc7 mov edx, dword ptr [edi + 0xc] */
        edx = rd32((gp(g, edi) + 0xc));
        /* 447bca mov dword ptr [esp + 0x50], edx */
        XW32((gp(g, esp) + 0x50), edx);
        /* 447bce call 0x7a89d8 */
        R24X_CHK(0);
        CALL(sub_7a89d8, 0x7a89d8u, 0x447bd3u, 0, 0);
        R24X_L_3: R24X_SEG(3, r24x_xd, 0);
        /* 447bd3 mov dword ptr [esp + 0x58], eax */
        XW32((gp(g, esp) + 0x58), eax);
        /* 447bd7 fild dword ptr [esp + 0x58] */
        const double t27 = (double)(int32_t)rd32((gp(g, esp) + 0x58));
        /* 447bdb fmul qword ptr [0x904e90] */
        const double t28 = RX(t27 * ldd(g + (uint32_t)(0x904e90u)));
        /* 447be1 fadd qword ptr [0x904dd8] */
        const double t29 = RX(t28 + ldd(g + (uint32_t)(0x904dd8u)));
        /* 447be7 fimul dword ptr [edi + 0x10] */
        const double t30 = RX(t29 * (double)(int32_t)rd32((gp(g, edi) + 0x10)));
        /* 447bea fmul qword ptr [0x904eb8] */
        const double t31 = RX(t30 * ldd(g + (uint32_t)(0x904eb8u)));
        /* 447bf0 fiadd dword ptr [edi + 0xc] */
        const double t32 = RX(t31 + (double)(int32_t)rd32((gp(g, edi) + 0xc)));
        /* 447bf3 call 0x8287c0 */
        { const double n0_ = t32; x[0] = n0_; }
        R24X_CHK(1);
        CALL(sub_8287c0, 0x8287c0u, 0x447bf8u, 1, 0);
        R24X_L_4: R24X_SEG(4, r24x_xd, 0);
        /* 447bf8 fld dword ptr [edi + 0x4] */
        const double t33 = (double)ldf((gp(g, edi) + 0x4));
        /* 447bfb movsx ebp, word ptr [edi + 0x2] */
        ebp = (uint32_t)(int32_t)(int16_t)rd16z((gp(g, edi) + 0x2));
        /* 447bff fstp dword ptr [esp + 0x44] */
        XSTF((gp(g, esp) + 0x44), (float)t33);
        /* 447c03 mov dword ptr [edi + 0xc], eax */
        XW32((gp(g, edi) + 0xc), eax);
        /* 447c06 mov eax, dword ptr [edi + 0x8] */
        eax = rd32((gp(g, edi) + 0x8));
        /* 447c09 mov dword ptr [esp + 0x58], eax */
        XW32((gp(g, esp) + 0x58), eax);
        /* 447c0d test ebp, ebp */
        const uint32_t t34 = (ebp & ebp);
        /* 447c0f jle 0x4482e5 */
        if ((int32_t)t34 <= 0) {
        fl_z = t34 == 0; fl_s = ((int32_t)t34 < 0);
        R24X_LOOPCHK();
        goto L_4482e5;
        }
        fl_z = t34 == 0; fl_s = ((int32_t)t34 < 0);
        goto L_447c15;
        L_447cfa: COVX(0x447cfa);
        /* 447cfa mov ecx, dword ptr [edi + 0xc] */
        ecx = rd32((gp(g, edi) + 0xc));
        /* 447cfd mov dword ptr [esp + 0x50], ecx */
        XW32((gp(g, esp) + 0x50), ecx);
        /* 447d01 call 0x7a89d8 */
        R24X_CHK(0);
        CALL(sub_7a89d8, 0x7a89d8u, 0x447d06u, 0, 0);
        R24X_L_5: R24X_SEG(5, r24x_xd, 0);
        /* 447d06 mov dword ptr [esp + 0x58], eax */
        XW32((gp(g, esp) + 0x58), eax);
        /* 447d0a fild dword ptr [esp + 0x58] */
        const double t35 = (double)(int32_t)rd32((gp(g, esp) + 0x58));
        /* 447d0e fmul qword ptr [0x904e90] */
        const double t36 = RX(t35 * ldd(g + (uint32_t)(0x904e90u)));
        /* 447d14 fadd qword ptr [0x904dd8] */
        const double t37 = RX(t36 + ldd(g + (uint32_t)(0x904dd8u)));
        /* 447d1a fimul dword ptr [edi + 0x10] */
        const double t38 = RX(t37 * (double)(int32_t)rd32((gp(g, edi) + 0x10)));
        /* 447d1d fmul qword ptr [0x904eb8] */
        const double t39 = RX(t38 * ldd(g + (uint32_t)(0x904eb8u)));
        /* 447d23 fiadd dword ptr [edi + 0xc] */
        const double t40 = RX(t39 + (double)(int32_t)rd32((gp(g, edi) + 0xc)));
        /* 447d26 call 0x8287c0 */
        { const double n0_ = t40; x[0] = n0_; }
        R24X_CHK(1);
        CALL(sub_8287c0, 0x8287c0u, 0x447d2bu, 1, 0);
        R24X_L_6: R24X_SEG(6, r24x_xd, 0);
        /* 447d2b fld dword ptr [edi + 0x4] */
        const double t41 = (double)ldf((gp(g, edi) + 0x4));
        /* 447d2e mov edx, dword ptr [edi + 0x8] */
        edx = rd32((gp(g, edi) + 0x8));
        /* 447d31 fstp dword ptr [esp + 0x44] */
        XSTF((gp(g, esp) + 0x44), (float)t41);
        /* 447d35 mov dword ptr [edi + 0xc], eax */
        XW32((gp(g, edi) + 0xc), eax);
        /* 447d38 movsx edi, word ptr [edi + 0x2] */
        edi = (uint32_t)(int32_t)(int16_t)rd16z((gp(g, edi) + 0x2));
        /* 447d3c mov dword ptr [esp + 0x58], edx */
        XW32((gp(g, esp) + 0x58), edx);
        /* 447d40 test edi, edi */
        const uint32_t t42 = (edi & edi);
        /* 447d42 jle 0x4482e5 */
        if ((int32_t)t42 <= 0) {
        fl_z = t42 == 0; fl_s = ((int32_t)t42 < 0);
        R24X_LOOPCHK();
        goto L_4482e5;
        }
        fl_z = t42 == 0; fl_s = ((int32_t)t42 < 0);
        goto L_447d48;
        L_447e5f: COVX(0x447e5f);
        /* 447e5f fld1  */
        /* 447e61 push ecx */
        const uint32_t t43 = ecx;
        esp -= 4; XW32(gp(g, esp), t43);
        /* 447e62 fstp dword ptr [esp] */
        XSTF(gp(g, esp), (float)1.0);
        /* 447e65 mov eax, edi */
        eax = edi;
        /* 447e67 push ebx */
        const uint32_t t44 = ebx;
        esp -= 4; XW32(gp(g, esp), t44);
        /* 447e68 mov ecx, esi */
        ecx = esi;
        /* 447e6a call 0x44a220 */
        R24X_CHK(0);
        CALL(sub_44a220, 0x44a220u, 0x447e6fu, 0, 0);
        R24X_L_7: R24X_SEG(7, r24x_xd, 0);
        /* 447e6f mov eax, dword ptr [edi + 0xc] */
        eax = rd32((gp(g, edi) + 0xc));
        /* 447e72 and eax, 0x70000 */
        const uint32_t t45 = (uint32_t)(eax & 0x70000u);
        eax = t45;
        /* 447e77 add esp, 0x8 */
        const uint32_t t46 = (uint32_t)(esp + 0x8u);
        esp = t46;
        /* 447e7a cmp eax, 0x40000 */
        const uint32_t t47 = eax;
        const uint32_t t48 = 0x40000u;
        /* 447e7f jg 0x447ef1 */
        if ((int32_t)t47 > (int32_t)t48) {
        fl_z = (uint32_t)t47 == (uint32_t)t48; fl_s = ((int32_t)(uint32_t)(t47 - t48) < 0);
        goto L_447ef1;
        }
        fl_z = (uint32_t)t47 == (uint32_t)t48; fl_s = ((int32_t)(uint32_t)(t47 - t48) < 0);
        goto L_447e81;
        L_44a1a2: COVX(0x44a1a2);
        /* 44a1a2 push 0x0 */
        const uint32_t t49 = 0x0u;
        esp -= 4; XW32(gp(g, esp), t49);
        /* 44a1a4 push esi */
        const uint32_t t50 = esi;
        esp -= 4; XW32(gp(g, esp), t50);
        /* 44a1a5 push ebx */
        const uint32_t t51 = ebx;
        esp -= 4; XW32(gp(g, esp), t51);
        /* 44a1a6 call 0x44a990 */
        R24X_CHK(0);
        CALL(sub_44a990, 0x44a990u, 0x44a1abu, 0, 0);
        R24X_L_8: R24X_SEG(8, r24x_xd, 0);
        /* 44a1ab add esp, 0xc */
        const uint32_t t52 = (uint32_t)(esp + 0xcu);
        esp = t52;
        /* 44a1ae pop edi */
        const uint32_t t53 = rd32(gp(g, esp));
        esp += 4;
        edi = t53;
        /* 44a1af pop esi */
        const uint32_t t54 = rd32(gp(g, esp));
        esp += 4;
        esi = t54;
        /* 44a1b0 pop ebp */
        const uint32_t t55 = rd32(gp(g, esp));
        esp += 4;
        ebp = t55;
        /* 44a1b1 pop ebx */
        const uint32_t t56 = rd32(gp(g, esp));
        esp += 4;
        ebx = t56;
        /* 44a1b2 add esp, 0x5c */
        const uint32_t t57 = (uint32_t)(esp + 0x5cu);
        esp = t57;
        /* 44a1b5 ret  */
        esp += 4;
        goto out;
        L_44a1b6: COVX(0x44a1b6);
        /* 44a1b6 push 0x2 */
        const uint32_t t58 = 0x2u;
        esp -= 4; XW32(gp(g, esp), t58);
        /* 44a1b8 push esi */
        const uint32_t t59 = esi;
        esp -= 4; XW32(gp(g, esp), t59);
        /* 44a1b9 push ebx */
        const uint32_t t60 = ebx;
        esp -= 4; XW32(gp(g, esp), t60);
        /* 44a1ba call 0x44a990 */
        R24X_CHK(0);
        CALL(sub_44a990, 0x44a990u, 0x44a1bfu, 0, 0);
        R24X_L_9: R24X_SEG(9, r24x_xd, 0);
        /* 44a1bf add esp, 0xc */
        const uint32_t t61 = (uint32_t)(esp + 0xcu);
        esp = t61;
        /* 44a1c2 pop edi */
        const uint32_t t62 = rd32(gp(g, esp));
        esp += 4;
        edi = t62;
        /* 44a1c3 pop esi */
        const uint32_t t63 = rd32(gp(g, esp));
        esp += 4;
        esi = t63;
        /* 44a1c4 pop ebp */
        const uint32_t t64 = rd32(gp(g, esp));
        esp += 4;
        ebp = t64;
        /* 44a1c5 pop ebx */
        const uint32_t t65 = rd32(gp(g, esp));
        esp += 4;
        ebx = t65;
        /* 44a1c6 add esp, 0x5c */
        const uint32_t t66 = (uint32_t)(esp + 0x5cu);
        esp = t66;
        /* 44a1c9 ret  */
        esp += 4;
        goto out;
        L_447f37: COVX(0x447f37);
        /* 447f37 mov eax, dword ptr [edi + 0x1c] */
        eax = rd32((gp(g, edi) + 0x1c));
        /* 447f3a fld dword ptr [0x8ae548] */
        const double t67 = (double)ldf(g + (uint32_t)(0x8ae548u));
        /* 447f40 push ecx */
        const uint32_t t68 = ecx;
        esp -= 4; XW32(gp(g, esp), t68);
        /* 447f41 mov ecx, dword ptr [eax + 0x4] */
        ecx = rd32((gp(g, eax) + 0x4));
        /* 447f44 fstp dword ptr [esp] */
        XSTF(gp(g, esp), (float)t67);
        /* 447f47 mov ecx, dword ptr [ecx] */
        ecx = rd32(gp(g, ecx));
        /* 447f49 add ecx, 0x8 */
        const uint32_t t69 = (uint32_t)(ecx + 0x8u);
        ecx = t69;
        /* 447f4c mov edx, edi */
        edx = edi;
        /* 447f4e mov eax, esi */
        eax = esi;
        /* 447f50 call 0x44a5b0 */
        R24X_CHK(0);
        CALL(sub_44a5b0, 0x44a5b0u, 0x447f55u, 0, 0);
        R24X_L_10: R24X_SEG(10, r24x_xd, 0);
        /* 447f55 add esp, 0x4 */
        const uint32_t t70 = (uint32_t)(esp + 0x4u);
        esp = t70;
        /* 447f58 pop edi */
        const uint32_t t71 = rd32(gp(g, esp));
        esp += 4;
        edi = t71;
        /* 447f59 pop esi */
        const uint32_t t72 = rd32(gp(g, esp));
        esp += 4;
        esi = t72;
        /* 447f5a pop ebp */
        const uint32_t t73 = rd32(gp(g, esp));
        esp += 4;
        ebp = t73;
        /* 447f5b pop ebx */
        const uint32_t t74 = rd32(gp(g, esp));
        esp += 4;
        ebx = t74;
        /* 447f5c add esp, 0x5c */
        const uint32_t t75 = (uint32_t)(esp + 0x5cu);
        esp = t75;
        /* 447f5f ret  */
        esp += 4;
        goto out;
        L_447f60: COVX(0x447f60);
        /* 447f60 mov edx, dword ptr [edi + 0x20] */
        edx = rd32((gp(g, edi) + 0x20));
        /* 447f63 fld dword ptr [0x165dfd4] */
        const double t76 = (double)ldf(g + (uint32_t)(0x165dfd4u));
        /* 447f69 mov eax, dword ptr [edx + 0x4] */
        eax = rd32((gp(g, edx) + 0x4));
        /* 447f6c push ecx */
        const uint32_t t77 = ecx;
        esp -= 4; XW32(gp(g, esp), t77);
        /* 447f6d mov ecx, dword ptr [eax] */
        ecx = rd32(gp(g, eax));
        /* 447f6f fstp dword ptr [esp] */
        XSTF(gp(g, esp), (float)t76);
        /* 447f72 add ecx, 0x8 */
        const uint32_t t78 = (uint32_t)(ecx + 0x8u);
        ecx = t78;
        /* 447f75 mov edx, edi */
        edx = edi;
        /* 447f77 mov eax, esi */
        eax = esi;
        /* 447f79 call 0x44a5b0 */
        R24X_CHK(0);
        CALL(sub_44a5b0, 0x44a5b0u, 0x447f7eu, 0, 0);
        R24X_L_11: R24X_SEG(11, r24x_xd, 0);
        /* 447f7e add esp, 0x4 */
        const uint32_t t79 = (uint32_t)(esp + 0x4u);
        esp = t79;
        /* 447f81 pop edi */
        const uint32_t t80 = rd32(gp(g, esp));
        esp += 4;
        edi = t80;
        /* 447f82 pop esi */
        const uint32_t t81 = rd32(gp(g, esp));
        esp += 4;
        esi = t81;
        /* 447f83 pop ebp */
        const uint32_t t82 = rd32(gp(g, esp));
        esp += 4;
        ebp = t82;
        /* 447f84 pop ebx */
        const uint32_t t83 = rd32(gp(g, esp));
        esp += 4;
        ebx = t83;
        /* 447f85 add esp, 0x5c */
        const uint32_t t84 = (uint32_t)(esp + 0x5cu);
        esp = t84;
        /* 447f88 ret  */
        esp += 4;
        goto out;
        L_447f89: COVX(0x447f89);
        /* 447f89 fld dword ptr [0x8ae548] */
        const double t85 = (double)ldf(g + (uint32_t)(0x8ae548u));
        /* 447f8f push ecx */
        const uint32_t t86 = ecx;
        esp -= 4; XW32(gp(g, esp), t86);
        /* 447f90 mov edx, edi */
        edx = edi;
        /* 447f92 fstp dword ptr [esp] */
        XSTF(gp(g, esp), (float)t85);
        /* 447f95 mov ecx, ebx */
        ecx = ebx;
        /* 447f97 mov eax, esi */
        eax = esi;
        /* 447f99 call 0x44a5b0 */
        R24X_CHK(0);
        CALL(sub_44a5b0, 0x44a5b0u, 0x447f9eu, 0, 0);
        R24X_L_12: R24X_SEG(12, r24x_xd, 0);
        /* 447f9e add esp, 0x4 */
        const uint32_t t87 = (uint32_t)(esp + 0x4u);
        esp = t87;
        fl_z = t87 == 0; fl_s = ((int32_t)t87 < 0);
        goto L_447fa1;
        L_447fa1: COVX(0x447fa1);
        /* 447fa1 fld1  */
        /* 447fa3 push ecx */
        const uint32_t t88 = ecx;
        esp -= 4; XW32(gp(g, esp), t88);
        /* 447fa4 fstp dword ptr [esp] */
        XSTF(gp(g, esp), (float)1.0);
        /* 447fa7 mov eax, edi */
        eax = edi;
        /* 447fa9 push esi */
        const uint32_t t89 = esi;
        esp -= 4; XW32(gp(g, esp), t89);
        /* 447faa push ebx */
        const uint32_t t90 = ebx;
        esp -= 4; XW32(gp(g, esp), t90);
        /* 447fab call 0x44a650 */
        R24X_CHK(0);
        CALL(sub_44a650, 0x44a650u, 0x447fb0u, 0, 0);
        R24X_L_13: R24X_SEG(13, r24x_xd, 0);
        /* 447fb0 add esp, 0xc */
        const uint32_t t91 = (uint32_t)(esp + 0xcu);
        esp = t91;
        /* 447fb3 pop edi */
        const uint32_t t92 = rd32(gp(g, esp));
        esp += 4;
        edi = t92;
        /* 447fb4 pop esi */
        const uint32_t t93 = rd32(gp(g, esp));
        esp += 4;
        esi = t93;
        /* 447fb5 pop ebp */
        const uint32_t t94 = rd32(gp(g, esp));
        esp += 4;
        ebp = t94;
        /* 447fb6 pop ebx */
        const uint32_t t95 = rd32(gp(g, esp));
        esp += 4;
        ebx = t95;
        /* 447fb7 add esp, 0x5c */
        const uint32_t t96 = (uint32_t)(esp + 0x5cu);
        esp = t96;
        /* 447fba ret  */
        esp += 4;
        goto out;
        L_447fbb: COVX(0x447fbb);
        /* 447fbb push 0x1 */
        const uint32_t t97 = 0x1u;
        esp -= 4; XW32(gp(g, esp), t97);
        /* 447fbd push esi */
        const uint32_t t98 = esi;
        esp -= 4; XW32(gp(g, esp), t98);
        /* 447fbe push ebx */
        const uint32_t t99 = ebx;
        esp -= 4; XW32(gp(g, esp), t99);
        /* 447fbf call 0x44a990 */
        R24X_CHK(0);
        CALL(sub_44a990, 0x44a990u, 0x447fc4u, 0, 0);
        R24X_L_14: R24X_SEG(14, r24x_xd, 0);
        /* 447fc4 add esp, 0xc */
        const uint32_t t100 = (uint32_t)(esp + 0xcu);
        esp = t100;
        /* 447fc7 pop edi */
        const uint32_t t101 = rd32(gp(g, esp));
        esp += 4;
        edi = t101;
        /* 447fc8 pop esi */
        const uint32_t t102 = rd32(gp(g, esp));
        esp += 4;
        esi = t102;
        /* 447fc9 pop ebp */
        const uint32_t t103 = rd32(gp(g, esp));
        esp += 4;
        ebp = t103;
        /* 447fca pop ebx */
        const uint32_t t104 = rd32(gp(g, esp));
        esp += 4;
        ebx = t104;
        /* 447fcb add esp, 0x5c */
        const uint32_t t105 = (uint32_t)(esp + 0x5cu);
        esp = t105;
        /* 447fce ret  */
        esp += 4;
        goto out;
        L_447fcf: COVX(0x447fcf);
        /* 447fcf fld dword ptr [edi + 0x4] */
        const double t106 = (double)ldf((gp(g, edi) + 0x4));
        /* 447fd2 mov edx, dword ptr [edi + 0xc] */
        edx = rd32((gp(g, edi) + 0xc));
        /* 447fd5 fstp dword ptr [esp + 0x2c] */
        XSTF((gp(g, esp) + 0x2c), (float)t106);
        /* 447fd9 lea ecx, [edx + 0x480] */
        ecx = (uint32_t)(edx + 0x480u);
        /* 447fdf fld dword ptr [edi + 0x4] */
        const double t107 = (double)ldf((gp(g, edi) + 0x4));
        /* 447fe2 mov dword ptr [edi + 0xc], ecx */
        XW32((gp(g, edi) + 0xc), ecx);
        /* 447fe5 fabs  */
        const double t108 = __builtin_fabs(t107);
        /* 447fe7 fstp dword ptr [esp + 0x58] */
        XSTF((gp(g, esp) + 0x58), (float)t108);
        /* 447feb fld dword ptr [esp + 0x58] */
        const double t109 = (double)ldf((gp(g, esp) + 0x58));
        /* 447fef fcomp dword ptr [0x109e000] */
        const unsigned t110 = cmpcc(t109, (double)ldf(g + (uint32_t)(0x109e000u)));
        /* 447ff5 fnstsw ax */
        ax_sw = swbase | t110 | (((top0 - 0u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 447ff7 fld qword ptr [0x904e28] */
        const double t111 = ldd(g + (uint32_t)(0x904e28u));
        /* 447ffd fld dword ptr [edi + 0x4] */
        const double t112 = (double)ldf((gp(g, edi) + 0x4));
        /* 448000 test ah, 0x41 */
        /* 448003 jne 0x44800d */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t112; const double n1_ = t111; x[0] = n0_; x[1] = n1_; }
        goto L_44800d;
        }
        { const double n0_ = t112; const double n1_ = t111; x[0] = n0_; x[1] = n1_; }
        goto L_448005;
        L_4482ed: COVX(0x4482ed);
        /* 4482ed fld dword ptr [edi + 0x4] */
        const double t113 = (double)ldf((gp(g, edi) + 0x4));
        /* 4482f0 mov edx, dword ptr [edi + 0xc] */
        edx = rd32((gp(g, edi) + 0xc));
        /* 4482f3 fstp dword ptr [esp + 0x2c] */
        XSTF((gp(g, esp) + 0x2c), (float)t113);
        /* 4482f7 lea eax, [edx + 0x480] */
        eax = (uint32_t)(edx + 0x480u);
        /* 4482fd fld dword ptr [edi + 0x4] */
        const double t114 = (double)ldf((gp(g, edi) + 0x4));
        /* 448300 mov dword ptr [edi + 0xc], eax */
        XW32((gp(g, edi) + 0xc), eax);
        /* 448303 fabs  */
        const double t115 = __builtin_fabs(t114);
        /* 448305 fstp dword ptr [esp + 0x58] */
        XSTF((gp(g, esp) + 0x58), (float)t115);
        /* 448309 fld dword ptr [esp + 0x58] */
        const double t116 = (double)ldf((gp(g, esp) + 0x58));
        /* 44830d fcomp dword ptr [0x109e000] */
        const unsigned t117 = cmpcc(t116, (double)ldf(g + (uint32_t)(0x109e000u)));
        /* 448313 fnstsw ax */
        ax_sw = swbase | t117 | (((top0 - 0u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 448315 fld qword ptr [0x904e28] */
        const double t118 = ldd(g + (uint32_t)(0x904e28u));
        /* 44831b fld dword ptr [edi + 0x4] */
        const double t119 = (double)ldf((gp(g, edi) + 0x4));
        /* 44831e test ah, 0x41 */
        /* 448321 jne 0x44832b */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t119; const double n1_ = t118; x[0] = n0_; x[1] = n1_; }
        goto L_44832b;
        }
        { const double n0_ = t119; const double n1_ = t118; x[0] = n0_; x[1] = n1_; }
        goto L_448323;
        L_448893: COVX(0x448893);
        /* 448893 fld dword ptr [edi + 0x4] */
        const double t120 = (double)ldf((gp(g, edi) + 0x4));
        /* 448896 mov ecx, dword ptr [edi + 0xc] */
        ecx = rd32((gp(g, edi) + 0xc));
        /* 448899 fstp dword ptr [esp + 0x2c] */
        XSTF((gp(g, esp) + 0x2c), (float)t120);
        /* 44889d lea edx, [ecx + 0x400] */
        edx = (uint32_t)(ecx + 0x400u);
        /* 4488a3 fld dword ptr [edi + 0x4] */
        const double t121 = (double)ldf((gp(g, edi) + 0x4));
        /* 4488a6 mov dword ptr [edi + 0xc], edx */
        XW32((gp(g, edi) + 0xc), edx);
        /* 4488a9 fmul qword ptr [0x905050] */
        const double t122 = RX(t121 * ldd(g + (uint32_t)(0x905050u)));
        /* 4488af fstp dword ptr [esp + 0x34] */
        XSTF((gp(g, esp) + 0x34), (float)t122);
        /* 4488b3 fld dword ptr [esp + 0x34] */
        const double t123 = (double)ldf((gp(g, esp) + 0x34));
        /* 4488b7 fst dword ptr [edi + 0x4] */
        XSTF((gp(g, edi) + 0x4), (float)t123);
        /* 4488ba fabs  */
        const double t124 = __builtin_fabs(t123);
        /* 4488bc fstp dword ptr [esp + 0x58] */
        XSTF((gp(g, esp) + 0x58), (float)t124);
        /* 4488c0 fld dword ptr [esp + 0x58] */
        const double t125 = (double)ldf((gp(g, esp) + 0x58));
        /* 4488c4 fcomp dword ptr [0x116c6dc] */
        const unsigned t126 = cmpcc(t125, (double)ldf(g + (uint32_t)(0x116c6dcu)));
        /* 4488ca fnstsw ax */
        ax_sw = swbase | t126 | (((top0 - 0u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4488cc test ah, 0x5 */
        /* 4488cf jp 0x4488da */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_4488da;
        }
        goto L_4488d1;
        L_448d8e: COVX(0x448d8e);
        /* 448d8e mov eax, dword ptr [edi + 0x1c] */
        eax = rd32((gp(g, edi) + 0x1c));
        /* 448d91 mov dword ptr [edi + 0x8], 0x78 */
        XW32((gp(g, edi) + 0x8), 0x78u);
        /* 448d98 mov ecx, dword ptr [eax + 0x4] */
        ecx = rd32((gp(g, eax) + 0x4));
        /* 448d9b mov ebp, dword ptr [ecx] */
        ebp = rd32(gp(g, ecx));
        /* 448d9d add ebp, 0x8 */
        const uint32_t t127 = (uint32_t)(ebp + 0x8u);
        ebp = t127;
        /* 448da0 call 0x7a89d8 */
        R24X_CHK(0);
        CALL(sub_7a89d8, 0x7a89d8u, 0x448da5u, 0, 0);
        R24X_L_15: R24X_SEG(15, r24x_xd, 0);
        /* 448da5 mov dword ptr [esp + 0x58], eax */
        XW32((gp(g, esp) + 0x58), eax);
        /* 448da9 fild dword ptr [esp + 0x58] */
        const double t128 = (double)(int32_t)rd32((gp(g, esp) + 0x58));
        /* 448dad fmul qword ptr [0x904e90] */
        const double t129 = RX(t128 * ldd(g + (uint32_t)(0x904e90u)));
        /* 448db3 fld qword ptr [0x905ae8] */
        const double t130 = ldd(g + (uint32_t)(0x905ae8u));
        /* 448db9 fmul st(1), st */
        const double t131 = RX(t129 * t130);
        /* 448dbb faddp st(1), st */
        const double t132 = RX(t131 + t130);
        /* 448dbd fiadd dword ptr [edi + 0xc] */
        const double t133 = RX(t132 + (double)(int32_t)rd32((gp(g, edi) + 0xc)));
        /* 448dc0 call 0x8287c0 */
        { const double n0_ = t133; x[0] = n0_; }
        R24X_CHK(1);
        CALL(sub_8287c0, 0x8287c0u, 0x448dc5u, 1, 0);
        R24X_L_16: R24X_SEG(16, r24x_xd, 0);
        /* 448dc5 mov ebx, eax */
        ebx = eax;
        /* 448dc7 mov ecx, ebx */
        ecx = ebx;
        /* 448dc9 mov dword ptr [edi + 0xc], eax */
        XW32((gp(g, edi) + 0xc), eax);
        /* 448dcc call 0x42aab0 */
        R24X_CHK(0);
        CALL(sub_42aab0, 0x42aab0u, 0x448dd1u, 0, 1);
        R24X_L_17: R24X_SEG(17, r24x_xd, 0);
        /* 448dd1 fmul qword ptr [0x904e98] */
        const double t134 = RX(x[0] * ldd(g + (uint32_t)(0x904e98u)));
        /* 448dd7 call 0x86c060 */
        { const double n0_ = t134; x[0] = n0_; }
        R24X_CHK(1);
        CALL(sub_86c060, 0x86c060u, 0x448ddcu, 1, 1);
        R24X_L_18: R24X_SEG(18, r24x_xd, 0);
        /* 448ddc fstp dword ptr [esp + 0x58] */
        XSTF((gp(g, esp) + 0x58), (float)x[0]);
        /* 448de0 fld dword ptr [esp + 0x58] */
        const double t135 = (double)ldf((gp(g, esp) + 0x58));
        /* 448de4 fmul qword ptr [0x904db8] */
        const double t136 = RX(t135 * ldd(g + (uint32_t)(0x904db8u)));
        /* 448dea call 0x8287c0 */
        { const double n0_ = t136; x[0] = n0_; }
        R24X_CHK(1);
        CALL(sub_8287c0, 0x8287c0u, 0x448defu, 1, 0);
        R24X_L_19: R24X_SEG(19, r24x_xd, 0);
        /* 448def mov ecx, eax */
        ecx = eax;
        /* 448df1 mov dword ptr [esp + 0x28], eax */
        XW32((gp(g, esp) + 0x28), eax);
        /* 448df5 call 0x42aab0 */
        R24X_CHK(0);
        CALL(sub_42aab0, 0x42aab0u, 0x448dfau, 0, 1);
        R24X_L_20: R24X_SEG(20, r24x_xd, 0);
        /* 448dfa fstp dword ptr [esp + 0x50] */
        XSTF((gp(g, esp) + 0x50), (float)x[0]);
        /* 448dfe mov ecx, dword ptr [esp + 0x28] */
        ecx = rd32((gp(g, esp) + 0x28));
        /* 448e02 call 0x42ac30 */
        R24X_CHK(0);
        CALL(sub_42ac30, 0x42ac30u, 0x448e07u, 0, 1);
        R24X_L_21: R24X_SEG(21, r24x_xd, 0);
        /* 448e07 fabs  */
        const double t137 = __builtin_fabs(x[0]);
        /* 448e09 fstp dword ptr [esp + 0x58] */
        XSTF((gp(g, esp) + 0x58), (float)t137);
        /* 448e0d sub ebx, 0x1000 */
        const uint32_t t138 = (uint32_t)(ebx - 0x1000u);
        const uint32_t t139 = ebx;
        ebx = t138;
        /* 448e13 fld dword ptr [esp + 0x58] */
        const double t140 = (double)ldf((gp(g, esp) + 0x58));
        /* 448e17 mov ecx, ebx */
        ecx = ebx;
        /* 448e19 fstp dword ptr [esp + 0x48] */
        XSTF((gp(g, esp) + 0x48), (float)t140);
        /* 448e1d call 0x42aab0 */
        R24X_CHK(0);
        CALL(sub_42aab0, 0x42aab0u, 0x448e22u, 0, 1);
        R24X_L_22: R24X_SEG(22, r24x_xd, 0);
        /* 448e22 fmul qword ptr [0x904e98] */
        const double t141 = RX(x[0] * ldd(g + (uint32_t)(0x904e98u)));
        /* 448e28 call 0x86c060 */
        { const double n0_ = t141; x[0] = n0_; }
        R24X_CHK(1);
        CALL(sub_86c060, 0x86c060u, 0x448e2du, 1, 1);
        R24X_L_23: R24X_SEG(23, r24x_xd, 0);
        /* 448e2d fstp dword ptr [esp + 0x58] */
        XSTF((gp(g, esp) + 0x58), (float)x[0]);
        /* 448e31 fld dword ptr [esp + 0x58] */
        const double t142 = (double)ldf((gp(g, esp) + 0x58));
        /* 448e35 fmul qword ptr [0x904db8] */
        const double t143 = RX(t142 * ldd(g + (uint32_t)(0x904db8u)));
        /* 448e3b call 0x8287c0 */
        { const double n0_ = t143; x[0] = n0_; }
        R24X_CHK(1);
        CALL(sub_8287c0, 0x8287c0u, 0x448e40u, 1, 0);
        R24X_L_24: R24X_SEG(24, r24x_xd, 0);
        /* 448e40 mov ecx, eax */
        ecx = eax;
        /* 448e42 mov dword ptr [esp + 0x28], eax */
        XW32((gp(g, esp) + 0x28), eax);
        /* 448e46 call 0x42aab0 */
        R24X_CHK(0);
        CALL(sub_42aab0, 0x42aab0u, 0x448e4bu, 0, 1);
        R24X_L_25: R24X_SEG(25, r24x_xd, 0);
        /* 448e4b fstp dword ptr [esp + 0x38] */
        XSTF((gp(g, esp) + 0x38), (float)x[0]);
        /* 448e4f mov ecx, dword ptr [esp + 0x28] */
        ecx = rd32((gp(g, esp) + 0x28));
        /* 448e53 call 0x42ac30 */
        R24X_CHK(0);
        CALL(sub_42ac30, 0x42ac30u, 0x448e58u, 0, 1);
        R24X_L_26: R24X_SEG(26, r24x_xd, 0);
        /* 448e58 fabs  */
        const double t144 = __builtin_fabs(x[0]);
        /* 448e5a fstp dword ptr [esp + 0x58] */
        XSTF((gp(g, esp) + 0x58), (float)t144);
        /* 448e5e sub ebx, 0x1000 */
        const uint32_t t145 = (uint32_t)(ebx - 0x1000u);
        const uint32_t t146 = ebx;
        ebx = t145;
        /* 448e64 fld dword ptr [esp + 0x58] */
        const double t147 = (double)ldf((gp(g, esp) + 0x58));
        /* 448e68 mov ecx, ebx */
        ecx = ebx;
        /* 448e6a fstp dword ptr [esp + 0x24] */
        XSTF((gp(g, esp) + 0x24), (float)t147);
        /* 448e6e call 0x42aab0 */
        R24X_CHK(0);
        CALL(sub_42aab0, 0x42aab0u, 0x448e73u, 0, 1);
        R24X_L_27: R24X_SEG(27, r24x_xd, 0);
        /* 448e73 fmul qword ptr [0x904e98] */
        const double t148 = RX(x[0] * ldd(g + (uint32_t)(0x904e98u)));
        /* 448e79 call 0x86c060 */
        { const double n0_ = t148; x[0] = n0_; }
        R24X_CHK(1);
        CALL(sub_86c060, 0x86c060u, 0x448e7eu, 1, 1);
        R24X_L_28: R24X_SEG(28, r24x_xd, 0);
        /* 448e7e fstp dword ptr [esp + 0x58] */
        XSTF((gp(g, esp) + 0x58), (float)x[0]);
        /* 448e82 fld dword ptr [esp + 0x58] */
        const double t149 = (double)ldf((gp(g, esp) + 0x58));
        /* 448e86 fmul qword ptr [0x904db8] */
        const double t150 = RX(t149 * ldd(g + (uint32_t)(0x904db8u)));
        /* 448e8c call 0x8287c0 */
        { const double n0_ = t150; x[0] = n0_; }
        R24X_CHK(1);
        CALL(sub_8287c0, 0x8287c0u, 0x448e91u, 1, 0);
        R24X_L_29: R24X_SEG(29, r24x_xd, 0);
        /* 448e91 mov ecx, eax */
        ecx = eax;
        /* 448e93 mov dword ptr [esp + 0x28], eax */
        XW32((gp(g, esp) + 0x28), eax);
        /* 448e97 call 0x42aab0 */
        R24X_CHK(0);
        CALL(sub_42aab0, 0x42aab0u, 0x448e9cu, 0, 1);
        R24X_L_30: R24X_SEG(30, r24x_xd, 0);
        /* 448e9c fstp dword ptr [esp + 0x2c] */
        XSTF((gp(g, esp) + 0x2c), (float)x[0]);
        /* 448ea0 mov ecx, dword ptr [esp + 0x28] */
        ecx = rd32((gp(g, esp) + 0x28));
        /* 448ea4 call 0x42ac30 */
        R24X_CHK(0);
        CALL(sub_42ac30, 0x42ac30u, 0x448ea9u, 0, 1);
        R24X_L_31: R24X_SEG(31, r24x_xd, 0);
        /* 448ea9 fabs  */
        const double t151 = __builtin_fabs(x[0]);
        /* 448eab fstp dword ptr [esp + 0x58] */
        XSTF((gp(g, esp) + 0x58), (float)t151);
        /* 448eaf lea ecx, [ebx - 0x1000] */
        ecx = (uint32_t)(ebx + 0xfffff000u);
        /* 448eb5 fld dword ptr [esp + 0x58] */
        const double t152 = (double)ldf((gp(g, esp) + 0x58));
        /* 448eb9 fstp dword ptr [esp + 0x28] */
        XSTF((gp(g, esp) + 0x28), (float)t152);
        /* 448ebd call 0x42aab0 */
        R24X_CHK(0);
        CALL(sub_42aab0, 0x42aab0u, 0x448ec2u, 0, 1);
        R24X_L_32: R24X_SEG(32, r24x_xd, 0);
        /* 448ec2 fmul qword ptr [0x904e98] */
        const double t153 = RX(x[0] * ldd(g + (uint32_t)(0x904e98u)));
        /* 448ec8 call 0x86c060 */
        { const double n0_ = t153; x[0] = n0_; }
        R24X_CHK(1);
        CALL(sub_86c060, 0x86c060u, 0x448ecdu, 1, 1);
        R24X_L_33: R24X_SEG(33, r24x_xd, 0);
        /* 448ecd fstp dword ptr [esp + 0x58] */
        XSTF((gp(g, esp) + 0x58), (float)x[0]);
        /* 448ed1 fld dword ptr [esp + 0x58] */
        const double t154 = (double)ldf((gp(g, esp) + 0x58));
        /* 448ed5 fmul qword ptr [0x904db8] */
        const double t155 = RX(t154 * ldd(g + (uint32_t)(0x904db8u)));
        /* 448edb call 0x8287c0 */
        { const double n0_ = t155; x[0] = n0_; }
        R24X_CHK(1);
        CALL(sub_8287c0, 0x8287c0u, 0x448ee0u, 1, 0);
        R24X_L_34: R24X_SEG(34, r24x_xd, 0);
        /* 448ee0 mov ebx, eax */
        ebx = eax;
        /* 448ee2 mov ecx, ebx */
        ecx = ebx;
        /* 448ee4 call 0x42aab0 */
        R24X_CHK(0);
        CALL(sub_42aab0, 0x42aab0u, 0x448ee9u, 0, 1);
        R24X_L_35: R24X_SEG(35, r24x_xd, 0);
        /* 448ee9 fstp dword ptr [esp + 0x44] */
        XSTF((gp(g, esp) + 0x44), (float)x[0]);
        /* 448eed mov ecx, ebx */
        ecx = ebx;
        /* 448eef call 0x42ac30 */
        R24X_CHK(0);
        CALL(sub_42ac30, 0x42ac30u, 0x448ef4u, 0, 1);
        R24X_L_36: R24X_SEG(36, r24x_xd, 0);
        /* 448ef4 fabs  */
        const double t156 = __builtin_fabs(x[0]);
        /* 448ef6 movsx ecx, word ptr [edi + 0x2] */
        ecx = (uint32_t)(int32_t)(int16_t)rd16z((gp(g, edi) + 0x2));
        /* 448efa fstp dword ptr [esp + 0x58] */
        XSTF((gp(g, esp) + 0x58), (float)t156);
        /* 448efe fld dword ptr [esp + 0x58] */
        const double t157 = (double)ldf((gp(g, esp) + 0x58));
        /* 448f02 fstp dword ptr [esp + 0x40] */
        XSTF((gp(g, esp) + 0x40), (float)t157);
        /* 448f06 test ecx, ecx */
        const uint32_t t158 = (ecx & ecx);
        /* 448f08 jle 0x4482e5 */
        if ((int32_t)t158 <= 0) {
        fl_z = t158 == 0; fl_s = ((int32_t)t158 < 0);
        R24X_LOOPCHK();
        goto L_4482e5;
        }
        fl_z = t158 == 0; fl_s = ((int32_t)t158 < 0);
        goto L_448f0e;
        L_44929f: COVX(0x44929f);
        /* 44929f fld dword ptr [edi + 0x4] */
        const double t159 = (double)ldf((gp(g, edi) + 0x4));
        /* 4492a2 mov ecx, dword ptr [edi + 0xc] */
        ecx = rd32((gp(g, edi) + 0xc));
        /* 4492a5 fstp dword ptr [esp + 0x2c] */
        XSTF((gp(g, esp) + 0x2c), (float)t159);
        /* 4492a9 lea edx, [ecx + 0x800] */
        edx = (uint32_t)(ecx + 0x800u);
        /* 4492af fld dword ptr [edi + 0x4] */
        const double t160 = (double)ldf((gp(g, edi) + 0x4));
        /* 4492b2 mov dword ptr [edi + 0xc], edx */
        XW32((gp(g, edi) + 0xc), edx);
        /* 4492b5 fmul qword ptr [0x905898] */
        const double t161 = RX(t160 * ldd(g + (uint32_t)(0x905898u)));
        /* 4492bb fstp dword ptr [esp + 0x58] */
        XSTF((gp(g, esp) + 0x58), (float)t161);
        /* 4492bf fld dword ptr [esp + 0x58] */
        const double t162 = (double)ldf((gp(g, esp) + 0x58));
        /* 4492c3 fst dword ptr [edi + 0x4] */
        XSTF((gp(g, edi) + 0x4), (float)t162);
        /* 4492c6 fabs  */
        const double t163 = __builtin_fabs(t162);
        /* 4492c8 fstp dword ptr [esp + 0x58] */
        XSTF((gp(g, esp) + 0x58), (float)t163);
        /* 4492cc fld dword ptr [esp + 0x58] */
        const double t164 = (double)ldf((gp(g, esp) + 0x58));
        /* 4492d0 fcomp dword ptr [0x116c6dc] */
        const unsigned t165 = cmpcc(t164, (double)ldf(g + (uint32_t)(0x116c6dcu)));
        /* 4492d6 fnstsw ax */
        ax_sw = swbase | t165 | (((top0 - 0u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4492d8 test ah, 0x5 */
        /* 4492db jp 0x4492e6 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_4492e6;
        }
        goto L_4492dd;
        L_4496c5: COVX(0x4496c5);
        /* 4496c5 fld dword ptr [edi + 0x4] */
        const double t166 = (double)ldf((gp(g, edi) + 0x4));
        /* 4496c8 mov ecx, dword ptr [edi + 0xc] */
        ecx = rd32((gp(g, edi) + 0xc));
        /* 4496cb fstp dword ptr [esp + 0x2c] */
        XSTF((gp(g, esp) + 0x2c), (float)t166);
        /* 4496cf lea eax, [ecx + 0x400] */
        eax = (uint32_t)(ecx + 0x400u);
        /* 4496d5 fld dword ptr [edi + 0x4] */
        const double t167 = (double)ldf((gp(g, edi) + 0x4));
        /* 4496d8 mov dword ptr [edi + 0xc], eax */
        XW32((gp(g, edi) + 0xc), eax);
        /* 4496db fmul qword ptr [0x905050] */
        const double t168 = RX(t167 * ldd(g + (uint32_t)(0x905050u)));
        /* 4496e1 fstp dword ptr [esp + 0x34] */
        XSTF((gp(g, esp) + 0x34), (float)t168);
        /* 4496e5 fld dword ptr [esp + 0x34] */
        const double t169 = (double)ldf((gp(g, esp) + 0x34));
        /* 4496e9 fst dword ptr [edi + 0x4] */
        XSTF((gp(g, edi) + 0x4), (float)t169);
        /* 4496ec fabs  */
        const double t170 = __builtin_fabs(t169);
        /* 4496ee fstp dword ptr [esp + 0x58] */
        XSTF((gp(g, esp) + 0x58), (float)t170);
        /* 4496f2 fld dword ptr [esp + 0x58] */
        const double t171 = (double)ldf((gp(g, esp) + 0x58));
        /* 4496f6 fcomp dword ptr [0x116c6dc] */
        const unsigned t172 = cmpcc(t171, (double)ldf(g + (uint32_t)(0x116c6dcu)));
        /* 4496fc fnstsw ax */
        ax_sw = swbase | t172 | (((top0 - 0u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4496fe test ah, 0x5 */
        /* 449701 jp 0x44970c */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_44970c;
        }
        goto L_449703;
        L_449b57: COVX(0x449b57);
        /* 449b57 fld dword ptr [edi + 0x4] */
        const double t173 = (double)ldf((gp(g, edi) + 0x4));
        /* 449b5a mov ecx, dword ptr [edi + 0xc] */
        ecx = rd32((gp(g, edi) + 0xc));
        /* 449b5d fstp dword ptr [esp + 0x2c] */
        XSTF((gp(g, esp) + 0x2c), (float)t173);
        /* 449b61 lea edx, [ecx + 0x600] */
        edx = (uint32_t)(ecx + 0x600u);
        /* 449b67 fld dword ptr [edi + 0x4] */
        const double t174 = (double)ldf((gp(g, edi) + 0x4));
        /* 449b6a mov dword ptr [edi + 0xc], edx */
        XW32((gp(g, edi) + 0xc), edx);
        /* 449b6d fmul qword ptr [0x905420] */
        const double t175 = RX(t174 * ldd(g + (uint32_t)(0x905420u)));
        /* 449b73 fstp dword ptr [esp + 0x58] */
        XSTF((gp(g, esp) + 0x58), (float)t175);
        /* 449b77 fld dword ptr [esp + 0x58] */
        const double t176 = (double)ldf((gp(g, esp) + 0x58));
        /* 449b7b fst dword ptr [edi + 0x4] */
        XSTF((gp(g, edi) + 0x4), (float)t176);
        /* 449b7e fabs  */
        const double t177 = __builtin_fabs(t176);
        /* 449b80 fstp dword ptr [esp + 0x58] */
        XSTF((gp(g, esp) + 0x58), (float)t177);
        /* 449b84 fld dword ptr [esp + 0x58] */
        const double t178 = (double)ldf((gp(g, esp) + 0x58));
        /* 449b88 fcomp dword ptr [0x116c6dc] */
        const unsigned t179 = cmpcc(t178, (double)ldf(g + (uint32_t)(0x116c6dcu)));
        /* 449b8e fnstsw ax */
        ax_sw = swbase | t179 | (((top0 - 0u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 449b90 test ah, 0x5 */
        /* 449b93 jp 0x449b9e */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_449b9e;
        }
        goto L_449b95;
        L_447a45: COVX(0x447a45);
        /* 447a45 fild dword ptr [esp + 0x58] */
        const double t180 = (double)(int32_t)rd32((gp(g, esp) + 0x58));
        /* 447a49 fstp dword ptr [esp + 0x58] */
        XSTF((gp(g, esp) + 0x58), (float)t180);
        /* 447a4d fild dword ptr [esp + 0x50] */
        const double t181 = (double)(int32_t)rd32((gp(g, esp) + 0x50));
        /* 447a51 fstp dword ptr [esp + 0x50] */
        XSTF((gp(g, esp) + 0x50), (float)t181);
        /* 447a55 fld dword ptr [esp + 0x44] */
        const double t182 = (double)ldf((gp(g, esp) + 0x44));
        /* 447a59 fld1  */
        /* 447a5b fsubrp st(1), st */
        const double t183 = RX(1.0 - t182);
        /* 447a5d fstp qword ptr [esp + 0x60] */
        XSTD((gp(g, esp) + 0x60), t183);
        /* 447a61 fld dword ptr [esp + 0x38] */
        const double t184 = (double)ldf((gp(g, esp) + 0x38));
        { const double n0_ = t184; x[0] = n0_; }
        goto L_447a65;
        L_447b37: COVX(0x447b37);
        /* 447b37 fild dword ptr [esp + 0x58] */
        const double t185 = (double)(int32_t)rd32((gp(g, esp) + 0x58));
        /* 447b3b fstp dword ptr [esp + 0x58] */
        XSTF((gp(g, esp) + 0x58), (float)t185);
        /* 447b3f fild dword ptr [esp + 0x50] */
        const double t186 = (double)(int32_t)rd32((gp(g, esp) + 0x50));
        /* 447b43 fstp dword ptr [esp + 0x50] */
        XSTF((gp(g, esp) + 0x50), (float)t186);
        /* 447b47 fld dword ptr [esp + 0x44] */
        const double t187 = (double)ldf((gp(g, esp) + 0x44));
        /* 447b4b fld1  */
        /* 447b4d fsubrp st(1), st */
        const double t188 = RX(1.0 - t187);
        /* 447b4f fstp qword ptr [esp + 0x60] */
        XSTD((gp(g, esp) + 0x60), t188);
        goto L_447b53;
        L_447c15: COVX(0x447c15);
        /* 447c15 fld dword ptr [esp + 0x44] */
        const double t189 = (double)ldf((gp(g, esp) + 0x44));
        /* 447c19 fld1  */
        /* 447c1b fsubrp st(1), st */
        const double t190 = RX(1.0 - t189);
        /* 447c1d fstp qword ptr [esp + 0x60] */
        XSTD((gp(g, esp) + 0x60), t190);
        /* 447c21 fild dword ptr [esp + 0x58] */
        const double t191 = (double)(int32_t)rd32((gp(g, esp) + 0x58));
        /* 447c25 fstp dword ptr [esp + 0x58] */
        XSTF((gp(g, esp) + 0x58), (float)t191);
        /* 447c29 fild dword ptr [esp + 0x50] */
        const double t192 = (double)(int32_t)rd32((gp(g, esp) + 0x50));
        /* 447c2d fstp dword ptr [esp + 0x50] */
        XSTF((gp(g, esp) + 0x50), (float)t192);
        goto L_447c31;
        L_447d48: COVX(0x447d48);
        /* 447d48 fld dword ptr [esp + 0x44] */
        const double t193 = (double)ldf((gp(g, esp) + 0x44));
        /* 447d4c fld1  */
        /* 447d4e fsubrp st(1), st */
        const double t194 = RX(1.0 - t193);
        /* 447d50 fstp qword ptr [esp + 0x38] */
        XSTD((gp(g, esp) + 0x38), t194);
        /* 447d54 fild dword ptr [esp + 0x58] */
        const double t195 = (double)(int32_t)rd32((gp(g, esp) + 0x58));
        /* 447d58 fstp dword ptr [esp + 0x58] */
        XSTF((gp(g, esp) + 0x58), (float)t195);
        /* 447d5c fild dword ptr [esp + 0x50] */
        const double t196 = (double)(int32_t)rd32((gp(g, esp) + 0x50));
        /* 447d60 fstp dword ptr [esp + 0x34] */
        XSTF((gp(g, esp) + 0x34), (float)t196);
        goto L_447d64;
        L_447ef1: COVX(0x447ef1);
        /* 447ef1 cmp eax, 0x50000 */
        const uint32_t t197 = eax;
        const uint32_t t198 = 0x50000u;
        /* 447ef6 je 0x447f28 */
        if (t197 == t198) {
        fl_z = (uint32_t)t197 == (uint32_t)t198; fl_s = ((int32_t)(uint32_t)(t197 - t198) < 0);
        goto L_447f28;
        }
        fl_z = (uint32_t)t197 == (uint32_t)t198; fl_s = ((int32_t)(uint32_t)(t197 - t198) < 0);
        goto L_447ef8;
        L_447e81: COVX(0x447e81);
        /* 447e81 je 0x447ee2 */
        if (fl_z) {
        goto L_447ee2;
        }
        goto L_447e83;
        L_44800d: COVX(0x44800d);
        /* 44800d fmul st, st(1) */
        const double t199 = RX(x[0] * x[1]);
        { const double n0_ = t199; x[0] = n0_; }
        goto L_44800f;
        L_448005: COVX(0x448005);
        /* 448005 fmul qword ptr [0x905bc8] */
        const double t200 = RX(x[0] * ldd(g + (uint32_t)(0x905bc8u)));
        /* 44800b jmp 0x44800f */
        { const double n0_ = t200; x[0] = n0_; }
        goto L_44800f;
        L_44832b: COVX(0x44832b);
        /* 44832b fmul st, st(1) */
        const double t201 = RX(x[0] * x[1]);
        { const double n0_ = t201; x[0] = n0_; }
        goto L_44832d;
        L_448323: COVX(0x448323);
        /* 448323 fmul qword ptr [0x905bc8] */
        const double t202 = RX(x[0] * ldd(g + (uint32_t)(0x905bc8u)));
        /* 448329 jmp 0x44832d */
        { const double n0_ = t202; x[0] = n0_; }
        goto L_44832d;
        L_4488da: COVX(0x4488da);
        /* 4488da fld dword ptr [0xb18f54] */
        const double t203 = (double)ldf(g + (uint32_t)(0xb18f54u));
        /* 4488e0 fld dword ptr [esp + 0x2c] */
        const double t204 = (double)ldf((gp(g, esp) + 0x2c));
        /* 4488e4 fcom st(1) */
        const unsigned t205 = cmpcc(t204, t203);
        /* 4488e6 fnstsw ax */
        ax_sw = swbase | t205 | (((top0 - 2u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4488e8 test ah, 0x41 */
        /* 4488eb jne 0x4488f5 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t204; const double n1_ = t203; x[0] = n0_; x[1] = n1_; }
        goto L_4488f5;
        }
        { const double n0_ = t204; const double n1_ = t203; x[0] = n0_; x[1] = n1_; }
        goto L_4488ed;
        L_4488d1: COVX(0x4488d1);
        /* 4488d1 fld dword ptr [0x8af004] */
        const double t206 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 4488d7 fstp dword ptr [edi + 0x4] */
        XSTF((gp(g, edi) + 0x4), (float)t206);
        R24X_LOOPCHK();
        goto L_4488da;
        L_448f0e: COVX(0x448f0e);
        /* 448f0e fld dword ptr [esp + 0x50] */
        const double t207 = (double)ldf((gp(g, esp) + 0x50));
        /* 448f12 fld dword ptr [esp + 0x48] */
        const double t208 = (double)ldf((gp(g, esp) + 0x48));
        /* 448f16 fld dword ptr [esp + 0x38] */
        const double t209 = (double)ldf((gp(g, esp) + 0x38));
        /* 448f1a fld qword ptr [0x905b70] */
        const double t210 = ldd(g + (uint32_t)(0x905b70u));
        /* 448f20 fld qword ptr [0x904f78] */
        const double t211 = ldd(g + (uint32_t)(0x904f78u));
        /* 448f26 jmp 0x448f2a */
        { const double n0_ = t211; const double n1_ = t210; const double n2_ = t209; const double n3_ = t208; const double n4_ = t207; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_448f2a;
        L_4492e6: COVX(0x4492e6);
        /* 4492e6 fld dword ptr [esp + 0x2c] */
        const double t212 = (double)ldf((gp(g, esp) + 0x2c));
        /* 4492ea fcom qword ptr [0x905748] */
        const unsigned t213 = cmpcc(t212, ldd(g + (uint32_t)(0x905748u)));
        /* 4492f0 fnstsw ax */
        ax_sw = swbase | t213 | (((top0 - 1u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4492f2 test ah, 0x41 */
        /* 4492f5 jne 0x449301 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t212; x[0] = n0_; }
        goto L_449301;
        }
        { const double n0_ = t212; x[0] = n0_; }
        goto L_4492f7;
        L_4492dd: COVX(0x4492dd);
        /* 4492dd fld dword ptr [0x8af004] */
        const double t214 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 4492e3 fstp dword ptr [edi + 0x4] */
        XSTF((gp(g, edi) + 0x4), (float)t214);
        R24X_LOOPCHK();
        goto L_4492e6;
        L_44970c: COVX(0x44970c);
        /* 44970c fld1  */
        /* 44970e fld dword ptr [esp + 0x2c] */
        const double t215 = (double)ldf((gp(g, esp) + 0x2c));
        /* 449712 fcom st(1) */
        const unsigned t216 = cmpcc(t215, 1.0);
        /* 449714 fnstsw ax */
        ax_sw = swbase | t216 | (((top0 - 2u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 449716 fld dword ptr [0xb087cc] */
        const double t217 = (double)ldf(g + (uint32_t)(0xb087ccu));
        /* 44971c test ah, 0x41 */
        /* 44971f jne 0x44972b */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t217; const double n1_ = t215; const double n2_ = 1.0; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_44972b;
        }
        { const double n0_ = t217; const double n1_ = t215; const double n2_ = 1.0; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_449721;
        L_449703: COVX(0x449703);
        /* 449703 fld dword ptr [0x8af004] */
        const double t218 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 449709 fstp dword ptr [edi + 0x4] */
        XSTF((gp(g, edi) + 0x4), (float)t218);
        R24X_LOOPCHK();
        goto L_44970c;
        L_449b9e: COVX(0x449b9e);
        /* 449b9e fld1  */
        /* 449ba0 fld dword ptr [esp + 0x2c] */
        const double t219 = (double)ldf((gp(g, esp) + 0x2c));
        /* 449ba4 fcom st(1) */
        const unsigned t220 = cmpcc(t219, 1.0);
        /* 449ba6 fnstsw ax */
        ax_sw = swbase | t220 | (((top0 - 2u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 449ba8 fld dword ptr [0xb087cc] */
        const double t221 = (double)ldf(g + (uint32_t)(0xb087ccu));
        /* 449bae test ah, 0x41 */
        /* 449bb1 jne 0x449bbd */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t221; const double n1_ = t219; const double n2_ = 1.0; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_449bbd;
        }
        { const double n0_ = t221; const double n1_ = t219; const double n2_ = 1.0; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_449bb3;
        L_449b95: COVX(0x449b95);
        /* 449b95 fld dword ptr [0x8af004] */
        const double t222 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 449b9b fstp dword ptr [edi + 0x4] */
        XSTF((gp(g, edi) + 0x4), (float)t222);
        R24X_LOOPCHK();
        goto L_449b9e;
        L_447a65: COVX(0x447a65);
        /* 447a65 fld dword ptr [ebx] */
        const double t223 = (double)ldf(gp(g, ebx));
        /* 447a67 add ebx, 0x4 */
        const uint32_t t224 = (uint32_t)(ebx + 0x4u);
        ebx = t224;
        /* 447a6a fstp dword ptr [esp + 0x34] */
        XSTF((gp(g, esp) + 0x34), (float)t223);
        /* 447a6e add ebx, 0x4 */
        const uint32_t t225 = (uint32_t)(ebx + 0x4u);
        ebx = t225;
        /* 447a71 add ebx, 0x10 */
        const uint32_t t226 = (uint32_t)(ebx + 0x10u);
        ebx = t226;
        /* 447a74 fsubr dword ptr [ebx - 0x14] */
        const double t227 = RX((double)ldf((gp(g, ebx) - 0x14)) - x[0]);
        /* 447a77 fstp dword ptr [esp + 0x40] */
        XSTF((gp(g, esp) + 0x40), (float)t227);
        /* 447a7b fld dword ptr [ebx - 0x10] */
        const double t228 = (double)ldf((gp(g, ebx) - 0x10));
        /* 447a7e fstp dword ptr [esp + 0x30] */
        XSTF((gp(g, esp) + 0x30), (float)t228);
        /* 447a82 fld dword ptr [esp + 0x58] */
        const double t229 = (double)ldf((gp(g, esp) + 0x58));
        /* 447a86 fmul dword ptr [esp + 0x40] */
        const double t230 = RX(t229 * (double)ldf((gp(g, esp) + 0x40)));
        /* 447a8a fadd dword ptr [esp + 0x50] */
        const double t231 = RX(t230 + (double)ldf((gp(g, esp) + 0x50)));
        /* 447a8e call 0x8287c0 */
        { const double n0_ = t231; x[0] = n0_; }
        R24X_CHK(1);
        CALL(sub_8287c0, 0x8287c0u, 0x447a93u, 1, 0);
        R24X_L_37: R24X_SEG(37, r24x_xd, 0);
        /* 447a93 mov ecx, eax */
        ecx = eax;
        /* 447a95 call 0x42aab0 */
        R24X_CHK(0);
        CALL(sub_42aab0, 0x42aab0u, 0x447a9au, 0, 1);
        R24X_L_38: R24X_SEG(38, r24x_xd, 0);
        /* 447a9a fmul qword ptr [esp + 0x60] */
        const double t232 = RX(x[0] * ldd((gp(g, esp) + 0x60)));
        /* 447a9e add esi, 0x4 */
        const uint32_t t233 = (uint32_t)(esi + 0x4u);
        esi = t233;
        /* 447aa1 add esi, 0x4 */
        const uint32_t t234 = (uint32_t)(esi + 0x4u);
        esi = t234;
        /* 447aa4 fadd dword ptr [esp + 0x44] */
        const double t235 = RX(t232 + (double)ldf((gp(g, esp) + 0x44)));
        /* 447aa8 dec edi */
        const uint32_t t236 = (uint32_t)(edi - 1u);
        edi = t236;
        /* 447aa9 add esi, 0x10 */
        const uint32_t t237 = (uint32_t)(esi + 0x10u);
        esi = t237;
        /* 447aac fstp dword ptr [esp + 0x48] */
        XSTF((gp(g, esp) + 0x48), (float)t235);
        /* 447ab0 fld dword ptr [esp + 0x48] */
        const double t238 = (double)ldf((gp(g, esp) + 0x48));
        /* 447ab4 fld st(0) */
        /* 447ab6 fmul dword ptr [esp + 0x34] */
        const double t239 = RX(t238 * (double)ldf((gp(g, esp) + 0x34)));
        /* 447aba fstp dword ptr [esi - 0x18] */
        XSTF((gp(g, esi) - 0x18), (float)t239);
        /* 447abd fld st(0) */
        /* 447abf fmul dword ptr [esp + 0x40] */
        const double t240 = RX(t238 * (double)ldf((gp(g, esp) + 0x40)));
        /* 447ac3 fld dword ptr [esp + 0x38] */
        const double t241 = (double)ldf((gp(g, esp) + 0x38));
        /* 447ac7 fld st(0) */
        /* 447ac9 faddp st(2), st */
        const double t242 = RX(t240 + t241);
        /* 447acb fxch st(1) */
        /* 447acd fstp dword ptr [esi - 0x14] */
        XSTF((gp(g, esi) - 0x14), (float)t242);
        /* 447ad0 fld dword ptr [esp + 0x30] */
        const double t243 = (double)ldf((gp(g, esp) + 0x30));
        /* 447ad4 fmulp st(2), st */
        const double t244 = RX(t238 * t243);
        /* 447ad6 fxch st(1) */
        /* 447ad8 fstp dword ptr [esi - 0x10] */
        XSTF((gp(g, esi) - 0x10), (float)t244);
        /* 447adb test edi, edi */
        const uint32_t t245 = (edi & edi);
        /* 447add jg 0x447a65 */
        if ((int32_t)t245 > 0) {
        { const double n0_ = t241; x[0] = n0_; }
        fl_z = t245 == 0; fl_s = ((int32_t)t245 < 0);
        R24X_LOOPCHK();
        goto L_447a65;
        }
        { const double n0_ = t241; x[0] = n0_; }
        fl_z = t245 == 0; fl_s = ((int32_t)t245 < 0);
        goto L_447adf;
        L_447b53: COVX(0x447b53);
        /* 447b53 fld dword ptr [ebx] */
        const double t246 = (double)ldf(gp(g, ebx));
        /* 447b55 add ebx, 0x4 */
        const uint32_t t247 = (uint32_t)(ebx + 0x4u);
        ebx = t247;
        /* 447b58 fstp dword ptr [esp + 0x38] */
        XSTF((gp(g, esp) + 0x38), (float)t246);
        /* 447b5c add ebx, 0x4 */
        const uint32_t t248 = (uint32_t)(ebx + 0x4u);
        ebx = t248;
        /* 447b5f fld dword ptr [ebx - 0x4] */
        const double t249 = (double)ldf((gp(g, ebx) - 0x4));
        /* 447b62 add ebx, 0x10 */
        const uint32_t t250 = (uint32_t)(ebx + 0x10u);
        ebx = t250;
        /* 447b65 fstp dword ptr [esp + 0x40] */
        XSTF((gp(g, esp) + 0x40), (float)t249);
        /* 447b69 fld dword ptr [ebx - 0x10] */
        const double t251 = (double)ldf((gp(g, ebx) - 0x10));
        /* 447b6c fstp dword ptr [esp + 0x34] */
        XSTF((gp(g, esp) + 0x34), (float)t251);
        /* 447b70 fld dword ptr [esp + 0x58] */
        const double t252 = (double)ldf((gp(g, esp) + 0x58));
        /* 447b74 fmul dword ptr [esp + 0x40] */
        const double t253 = RX(t252 * (double)ldf((gp(g, esp) + 0x40)));
        /* 447b78 fadd dword ptr [esp + 0x50] */
        const double t254 = RX(t253 + (double)ldf((gp(g, esp) + 0x50)));
        /* 447b7c call 0x8287c0 */
        { const double n0_ = t254; x[0] = n0_; }
        R24X_CHK(1);
        CALL(sub_8287c0, 0x8287c0u, 0x447b81u, 1, 0);
        R24X_L_39: R24X_SEG(39, r24x_xd, 0);
        /* 447b81 mov ecx, eax */
        ecx = eax;
        /* 447b83 call 0x42aab0 */
        R24X_CHK(0);
        CALL(sub_42aab0, 0x42aab0u, 0x447b88u, 0, 1);
        R24X_L_40: R24X_SEG(40, r24x_xd, 0);
        /* 447b88 fmul qword ptr [esp + 0x60] */
        const double t255 = RX(x[0] * ldd((gp(g, esp) + 0x60)));
        /* 447b8c add esi, 0x4 */
        const uint32_t t256 = (uint32_t)(esi + 0x4u);
        esi = t256;
        /* 447b8f add esi, 0x4 */
        const uint32_t t257 = (uint32_t)(esi + 0x4u);
        esi = t257;
        /* 447b92 fadd dword ptr [esp + 0x44] */
        const double t258 = RX(t255 + (double)ldf((gp(g, esp) + 0x44)));
        /* 447b96 dec edi */
        const uint32_t t259 = (uint32_t)(edi - 1u);
        edi = t259;
        /* 447b97 add esi, 0x10 */
        const uint32_t t260 = (uint32_t)(esi + 0x10u);
        esi = t260;
        /* 447b9a fstp dword ptr [esp + 0x48] */
        XSTF((gp(g, esp) + 0x48), (float)t258);
        /* 447b9e fld dword ptr [esp + 0x48] */
        const double t261 = (double)ldf((gp(g, esp) + 0x48));
        /* 447ba2 fld st(0) */
        /* 447ba4 fmul dword ptr [esp + 0x38] */
        const double t262 = RX(t261 * (double)ldf((gp(g, esp) + 0x38)));
        /* 447ba8 fstp dword ptr [esi - 0x18] */
        XSTF((gp(g, esi) - 0x18), (float)t262);
        /* 447bab fld st(0) */
        /* 447bad fmul dword ptr [esp + 0x40] */
        const double t263 = RX(t261 * (double)ldf((gp(g, esp) + 0x40)));
        /* 447bb1 fstp dword ptr [esi - 0x14] */
        XSTF((gp(g, esi) - 0x14), (float)t263);
        /* 447bb4 fmul dword ptr [esp + 0x34] */
        const double t264 = RX(t261 * (double)ldf((gp(g, esp) + 0x34)));
        /* 447bb8 fstp dword ptr [esi - 0x10] */
        XSTF((gp(g, esi) - 0x10), (float)t264);
        /* 447bbb test edi, edi */
        const uint32_t t265 = (edi & edi);
        /* 447bbd jg 0x447b53 */
        if ((int32_t)t265 > 0) {
        fl_z = t265 == 0; fl_s = ((int32_t)t265 < 0);
        R24X_LOOPCHK();
        goto L_447b53;
        }
        fl_z = t265 == 0; fl_s = ((int32_t)t265 < 0);
        goto L_447bbf;
        L_447c31: COVX(0x447c31);
        /* 447c31 fld dword ptr [ebx] */
        const double t266 = (double)ldf(gp(g, ebx));
        /* 447c33 add ebx, 0x4 */
        const uint32_t t267 = (uint32_t)(ebx + 0x4u);
        ebx = t267;
        /* 447c36 fstp dword ptr [esp + 0x38] */
        XSTF((gp(g, esp) + 0x38), (float)t266);
        /* 447c3a add ebx, 0x4 */
        const uint32_t t268 = (uint32_t)(ebx + 0x4u);
        ebx = t268;
        /* 447c3d fld dword ptr [ebx - 0x4] */
        const double t269 = (double)ldf((gp(g, ebx) - 0x4));
        /* 447c40 add ebx, 0x10 */
        const uint32_t t270 = (uint32_t)(ebx + 0x10u);
        ebx = t270;
        /* 447c43 fstp dword ptr [esp + 0x40] */
        XSTF((gp(g, esp) + 0x40), (float)t269);
        /* 447c47 fld dword ptr [ebx - 0x10] */
        const double t271 = (double)ldf((gp(g, ebx) - 0x10));
        /* 447c4a fstp dword ptr [esp + 0x34] */
        XSTF((gp(g, esp) + 0x34), (float)t271);
        /* 447c4e fld dword ptr [esp + 0x58] */
        const double t272 = (double)ldf((gp(g, esp) + 0x58));
        /* 447c52 fmul dword ptr [esp + 0x40] */
        const double t273 = RX(t272 * (double)ldf((gp(g, esp) + 0x40)));
        /* 447c56 fadd dword ptr [esp + 0x50] */
        const double t274 = RX(t273 + (double)ldf((gp(g, esp) + 0x50)));
        /* 447c5a call 0x8287c0 */
        { const double n0_ = t274; x[0] = n0_; }
        R24X_CHK(1);
        CALL(sub_8287c0, 0x8287c0u, 0x447c5fu, 1, 0);
        R24X_L_41: R24X_SEG(41, r24x_xd, 0);
        /* 447c5f mov edi, eax */
        edi = eax;
        /* 447c61 mov ecx, eax */
        ecx = eax;
        /* 447c63 call 0x42aab0 */
        R24X_CHK(0);
        CALL(sub_42aab0, 0x42aab0u, 0x447c68u, 0, 1);
        R24X_L_42: R24X_SEG(42, r24x_xd, 0);
        /* 447c68 fmul qword ptr [esp + 0x60] */
        const double t275 = RX(x[0] * ldd((gp(g, esp) + 0x60)));
        /* 447c6c add esi, 0x4 */
        const uint32_t t276 = (uint32_t)(esi + 0x4u);
        esi = t276;
        /* 447c6f fadd dword ptr [esp + 0x44] */
        const double t277 = RX(t275 + (double)ldf((gp(g, esp) + 0x44)));
        /* 447c73 fstp dword ptr [esp + 0x48] */
        XSTF((gp(g, esp) + 0x48), (float)t277);
        /* 447c77 fld dword ptr [esp + 0x48] */
        const double t278 = (double)ldf((gp(g, esp) + 0x48));
        /* 447c7b fld st(0) */
        /* 447c7d fld dword ptr [esp + 0x38] */
        const double t279 = (double)ldf((gp(g, esp) + 0x38));
        /* 447c81 fld st(0) */
        /* 447c83 fmulp st(2), st */
        const double t280 = RX(t278 * t279);
        /* 447c85 fxch st(1) */
        /* 447c87 fstp dword ptr [esi - 0x4] */
        XSTF((gp(g, esi) - 0x4), (float)t280);
        /* 447c8a fld dword ptr [0xc64b44] */
        const double t281 = (double)ldf(g + (uint32_t)(0xc64b44u));
        /* 447c90 fld dword ptr [esp + 0x40] */
        const double t282 = (double)ldf((gp(g, esp) + 0x40));
        /* 447c94 fcom st(1) */
        const unsigned t283 = cmpcc(t282, t281);
        /* 447c96 fnstsw ax */
        ax_sw = swbase | t283 | (((top0 - 4u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 447c98 fstp st(1) */
        /* 447c9a test ah, 0x5 */
        /* 447c9d jp 0x447cd6 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = t282; const double n1_ = t279; const double n2_ = t278; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_447cd6;
        }
        { const double n0_ = t282; const double n1_ = t279; const double n2_ = t278; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_447c9f;
        L_447d64: COVX(0x447d64);
        /* 447d64 fld dword ptr [ebx] */
        const double t284 = (double)ldf(gp(g, ebx));
        /* 447d66 add ebx, 0x4 */
        const uint32_t t285 = (uint32_t)(ebx + 0x4u);
        ebx = t285;
        /* 447d69 fstp dword ptr [esp + 0x48] */
        XSTF((gp(g, esp) + 0x48), (float)t284);
        /* 447d6d add ebx, 0x4 */
        const uint32_t t286 = (uint32_t)(ebx + 0x4u);
        ebx = t286;
        /* 447d70 fld dword ptr [ebx - 0x4] */
        const double t287 = (double)ldf((gp(g, ebx) - 0x4));
        /* 447d73 add ebx, 0x10 */
        const uint32_t t288 = (uint32_t)(ebx + 0x10u);
        ebx = t288;
        /* 447d76 fstp dword ptr [esp + 0x40] */
        XSTF((gp(g, esp) + 0x40), (float)t287);
        /* 447d7a fld dword ptr [ebx - 0x10] */
        const double t289 = (double)ldf((gp(g, ebx) - 0x10));
        /* 447d7d fstp dword ptr [esp + 0x30] */
        XSTF((gp(g, esp) + 0x30), (float)t289);
        /* 447d81 fld dword ptr [esp + 0x58] */
        const double t290 = (double)ldf((gp(g, esp) + 0x58));
        /* 447d85 fmul dword ptr [esp + 0x40] */
        const double t291 = RX(t290 * (double)ldf((gp(g, esp) + 0x40)));
        /* 447d89 fst qword ptr [esp + 0x60] */
        XSTD((gp(g, esp) + 0x60), t291);
        /* 447d8d fadd dword ptr [esp + 0x34] */
        const double t292 = RX(t291 + (double)ldf((gp(g, esp) + 0x34)));
        /* 447d91 call 0x8287c0 */
        { const double n0_ = t292; x[0] = n0_; }
        R24X_CHK(1);
        CALL(sub_8287c0, 0x8287c0u, 0x447d96u, 1, 0);
        R24X_L_43: R24X_SEG(43, r24x_xd, 0);
        /* 447d96 mov ecx, eax */
        ecx = eax;
        /* 447d98 call 0x42aab0 */
        R24X_CHK(0);
        CALL(sub_42aab0, 0x42aab0u, 0x447d9du, 0, 1);
        R24X_L_44: R24X_SEG(44, r24x_xd, 0);
        /* 447d9d fmul qword ptr [esp + 0x38] */
        const double t293 = RX(x[0] * ldd((gp(g, esp) + 0x38)));
        /* 447da1 add esi, 0x4 */
        const uint32_t t294 = (uint32_t)(esi + 0x4u);
        esi = t294;
        /* 447da4 fadd dword ptr [esp + 0x44] */
        const double t295 = RX(t293 + (double)ldf((gp(g, esp) + 0x44)));
        /* 447da8 fstp dword ptr [esp + 0x50] */
        XSTF((gp(g, esp) + 0x50), (float)t295);
        /* 447dac fld dword ptr [esp + 0x50] */
        const double t296 = (double)ldf((gp(g, esp) + 0x50));
        /* 447db0 fld st(0) */
        /* 447db2 fld dword ptr [esp + 0x48] */
        const double t297 = (double)ldf((gp(g, esp) + 0x48));
        /* 447db6 fld st(0) */
        /* 447db8 fmulp st(2), st */
        const double t298 = RX(t296 * t297);
        /* 447dba fxch st(1) */
        /* 447dbc fstp dword ptr [esi - 0x4] */
        XSTF((gp(g, esi) - 0x4), (float)t298);
        /* 447dbf fld dword ptr [esp + 0x40] */
        const double t299 = (double)ldf((gp(g, esp) + 0x40));
        /* 447dc3 fcom qword ptr [0x905d18] */
        const unsigned t300 = cmpcc(t299, ldd(g + (uint32_t)(0x905d18u)));
        /* 447dc9 fnstsw ax */
        ax_sw = swbase | t300 | (((top0 - 3u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 447dcb test ah, 0x5 */
        /* 447dce jp 0x447e3b */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = t299; const double n1_ = t297; const double n2_ = t296; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_447e3b;
        }
        { const double n0_ = t299; const double n1_ = t297; const double n2_ = t296; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_447dd0;
        L_447f28: COVX(0x447f28);
        /* 447f28 mov dword ptr [edi + 0x10], 0x1c0 */
        XW32((gp(g, edi) + 0x10), 0x1c0u);
        /* 447f2f pop edi */
        const uint32_t t301 = rd32(gp(g, esp));
        esp += 4;
        edi = t301;
        /* 447f30 pop esi */
        const uint32_t t302 = rd32(gp(g, esp));
        esp += 4;
        esi = t302;
        /* 447f31 pop ebp */
        const uint32_t t303 = rd32(gp(g, esp));
        esp += 4;
        ebp = t303;
        /* 447f32 pop ebx */
        const uint32_t t304 = rd32(gp(g, esp));
        esp += 4;
        ebx = t304;
        /* 447f33 add esp, 0x5c */
        const uint32_t t305 = (uint32_t)(esp + 0x5cu);
        esp = t305;
        /* 447f36 ret  */
        esp += 4;
        goto out;
        L_447ef8: COVX(0x447ef8);
        /* 447ef8 cmp eax, 0x60000 */
        const uint32_t t306 = eax;
        const uint32_t t307 = 0x60000u;
        /* 447efd je 0x447f19 */
        if (t306 == t307) {
        fl_z = (uint32_t)t306 == (uint32_t)t307; fl_s = ((int32_t)(uint32_t)(t306 - t307) < 0);
        goto L_447f19;
        }
        fl_z = (uint32_t)t306 == (uint32_t)t307; fl_s = ((int32_t)(uint32_t)(t306 - t307) < 0);
        goto L_447eff;
        L_447ee2: COVX(0x447ee2);
        /* 447ee2 mov dword ptr [edi + 0x10], 0x140 */
        XW32((gp(g, edi) + 0x10), 0x140u);
        /* 447ee9 pop edi */
        const uint32_t t308 = rd32(gp(g, esp));
        esp += 4;
        edi = t308;
        /* 447eea pop esi */
        const uint32_t t309 = rd32(gp(g, esp));
        esp += 4;
        esi = t309;
        /* 447eeb pop ebp */
        const uint32_t t310 = rd32(gp(g, esp));
        esp += 4;
        ebp = t310;
        /* 447eec pop ebx */
        const uint32_t t311 = rd32(gp(g, esp));
        esp += 4;
        ebx = t311;
        /* 447eed add esp, 0x5c */
        const uint32_t t312 = (uint32_t)(esp + 0x5cu);
        esp = t312;
        /* 447ef0 ret  */
        esp += 4;
        goto out;
        L_447e83: COVX(0x447e83);
        /* 447e83 cmp eax, 0x20000 */
        const uint32_t t313 = eax;
        const uint32_t t314 = 0x20000u;
        /* 447e88 jg 0x447ec8 */
        if ((int32_t)t313 > (int32_t)t314) {
        fl_z = (uint32_t)t313 == (uint32_t)t314; fl_s = ((int32_t)(uint32_t)(t313 - t314) < 0);
        goto L_447ec8;
        }
        fl_z = (uint32_t)t313 == (uint32_t)t314; fl_s = ((int32_t)(uint32_t)(t313 - t314) < 0);
        goto L_447e8a;
        L_44800f: COVX(0x44800f);
        /* 44800f fstp dword ptr [edi + 0x4] */
        XSTF((gp(g, edi) + 0x4), (float)x[0]);
        /* 448012 fld dword ptr [edi + 0x4] */
        const double t315 = (double)ldf((gp(g, edi) + 0x4));
        /* 448015 fabs  */
        const double t316 = __builtin_fabs(t315);
        /* 448017 fstp dword ptr [esp + 0x58] */
        XSTF((gp(g, esp) + 0x58), (float)t316);
        /* 44801b fld dword ptr [esp + 0x58] */
        const double t317 = (double)ldf((gp(g, esp) + 0x58));
        /* 44801f fcomp qword ptr [0x904ff8] */
        const unsigned t318 = cmpcc(t317, ldd(g + (uint32_t)(0x904ff8u)));
        /* 448025 fnstsw ax */
        ax_sw = swbase | t318 | (((top0 - 1u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 448027 test ah, 0x5 */
        /* 44802a jp 0x448035 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = x[1]; x[0] = n0_; }
        goto L_448035;
        }
        { const double n0_ = x[1]; x[0] = n0_; }
        goto L_44802c;
        L_44832d: COVX(0x44832d);
        /* 44832d fstp dword ptr [edi + 0x4] */
        XSTF((gp(g, edi) + 0x4), (float)x[0]);
        /* 448330 fld dword ptr [edi + 0x4] */
        const double t319 = (double)ldf((gp(g, edi) + 0x4));
        /* 448333 fabs  */
        const double t320 = __builtin_fabs(t319);
        /* 448335 fstp dword ptr [esp + 0x58] */
        XSTF((gp(g, esp) + 0x58), (float)t320);
        /* 448339 fld dword ptr [esp + 0x58] */
        const double t321 = (double)ldf((gp(g, esp) + 0x58));
        /* 44833d fcomp qword ptr [0x904ff8] */
        const unsigned t322 = cmpcc(t321, ldd(g + (uint32_t)(0x904ff8u)));
        /* 448343 fnstsw ax */
        ax_sw = swbase | t322 | (((top0 - 1u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 448345 test ah, 0x5 */
        /* 448348 jp 0x448353 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = x[1]; x[0] = n0_; }
        goto L_448353;
        }
        { const double n0_ = x[1]; x[0] = n0_; }
        goto L_44834a;
        L_4488f5: COVX(0x4488f5);
        /* 4488f5 fstp st(1) */
        /* 4488f7 fld dword ptr [0x905d08] */
        const double t323 = (double)ldf(g + (uint32_t)(0x905d08u));
        /* 4488fd fcom st(1) */
        const unsigned t324 = cmpcc(t323, x[0]);
        /* 4488ff fnstsw ax */
        ax_sw = swbase | t324 | (((top0 - 2u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 448901 fstp st(1) */
        /* 448903 test ah, 0x41 */
        /* 448906 jne 0x44890e */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t323; x[0] = n0_; }
        goto L_44890e;
        }
        { const double n0_ = t323; x[0] = n0_; }
        goto L_448908;
        L_4488ed: COVX(0x4488ed);
        /* 4488ed fstp st(0) */
        /* 4488ef fstp dword ptr [esp + 0x2c] */
        XSTF((gp(g, esp) + 0x2c), (float)x[1]);
        /* 4488f3 jmp 0x448910 */
        goto L_448910;
        L_448f2a: COVX(0x448f2a);
        /* 448f2a fld dword ptr [ebp] */
        const double t325 = (double)ldf(gp(g, ebp));
        /* 448f2d add ebp, 0x4 */
        const uint32_t t326 = (uint32_t)(ebp + 0x4u);
        ebp = t326;
        /* 448f30 fstp dword ptr [esp + 0x18] */
        XSTF((gp(g, esp) + 0x18), (float)t325);
        /* 448f34 add ebp, 0x4 */
        const uint32_t t327 = (uint32_t)(ebp + 0x4u);
        ebp = t327;
        /* 448f37 fld dword ptr [ebp - 0x4] */
        const double t328 = (double)ldf((gp(g, ebp) - 0x4));
        /* 448f3a add ebp, 0x10 */
        const uint32_t t329 = (uint32_t)(ebp + 0x10u);
        ebp = t329;
        /* 448f3d fstp dword ptr [esp + 0x14] */
        XSTF((gp(g, esp) + 0x14), (float)t328);
        /* 448f41 fld dword ptr [ebp - 0x10] */
        const double t330 = (double)ldf((gp(g, ebp) - 0x10));
        /* 448f44 fstp dword ptr [esp + 0x20] */
        XSTF((gp(g, esp) + 0x20), (float)t330);
        /* 448f48 fld dword ptr [0xb5d210] */
        const double t331 = (double)ldf(g + (uint32_t)(0xb5d210u));
        /* 448f4e fld dword ptr [esp + 0x14] */
        const double t332 = (double)ldf((gp(g, esp) + 0x14));
        /* 448f52 fcom st(1) */
        const unsigned t333 = cmpcc(t332, t331);
        /* 448f54 fnstsw ax */
        ax_sw = swbase | t333 | (((top0 - 7u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 448f56 fstp st(1) */
        /* 448f58 fld dword ptr [esp + 0x18] */
        const double t334 = (double)ldf((gp(g, esp) + 0x18));
        /* 448f5c test ah, 0x5 */
        /* 448f5f jp 0x44926f */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = t334; const double n1_ = t332; const double n2_ = x[0]; const double n3_ = x[1]; const double n4_ = x[2]; const double n5_ = x[3]; const double n6_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; x[6] = n6_; }
        goto L_44926f;
        }
        { const double n0_ = t334; const double n1_ = t332; const double n2_ = x[0]; const double n3_ = x[1]; const double n4_ = x[2]; const double n5_ = x[3]; const double n6_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; x[6] = n6_; }
        goto L_448f65;
        L_449301: COVX(0x449301);
        /* 449301 fcomp qword ptr [0x905cd0] */
        const unsigned t335 = cmpcc(x[0], ldd(g + (uint32_t)(0x905cd0u)));
        /* 449307 fnstsw ax */
        ax_sw = swbase | t335 | (((top0 - 0u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 449309 test ah, 0x5 */
        /* 44930c jp 0x449318 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_449318;
        }
        goto L_44930e;
        L_4492f7: COVX(0x4492f7);
        /* 4492f7 fstp st(0) */
        /* 4492f9 fld dword ptr [0xb03a00] */
        const double t336 = (double)ldf(g + (uint32_t)(0xb03a00u));
        /* 4492ff jmp 0x449314 */
        { const double n0_ = t336; x[0] = n0_; }
        goto L_449314;
        L_44972b: COVX(0x44972b);
        /* 44972b fstp st(2) */
        /* 44972d fcomp st(1) */
        const unsigned t337 = cmpcc(x[1], x[0]);
        /* 44972f fnstsw ax */
        ax_sw = swbase | t337 | (((top0 - 1u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 449731 test ah, 0x5 */
        /* 449734 jp 0x44973c */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_44973c;
        }
        goto L_449736;
        L_449721: COVX(0x449721);
        /* 449721 fstp st(1) */
        /* 449723 fstp st(0) */
        /* 449725 fstp dword ptr [esp + 0x2c] */
        XSTF((gp(g, esp) + 0x2c), (float)x[2]);
        /* 449729 jmp 0x44973e */
        goto L_44973e;
        L_449bbd: COVX(0x449bbd);
        /* 449bbd fstp st(2) */
        /* 449bbf fcomp st(1) */
        const unsigned t338 = cmpcc(x[1], x[0]);
        /* 449bc1 fnstsw ax */
        ax_sw = swbase | t338 | (((top0 - 1u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 449bc3 test ah, 0x5 */
        /* 449bc6 jp 0x449bce */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_449bce;
        }
        goto L_449bc8;
        L_449bb3: COVX(0x449bb3);
        /* 449bb3 fstp st(1) */
        /* 449bb5 fstp st(0) */
        /* 449bb7 fstp dword ptr [esp + 0x2c] */
        XSTF((gp(g, esp) + 0x2c), (float)x[2]);
        /* 449bbb jmp 0x449bd0 */
        goto L_449bd0;
        L_447adf: COVX(0x447adf);
        /* 447adf fstp st(0) */
        /* 447ae1 pop edi */
        const uint32_t t339 = rd32(gp(g, esp));
        esp += 4;
        edi = t339;
        /* 447ae2 pop esi */
        const uint32_t t340 = rd32(gp(g, esp));
        esp += 4;
        esi = t340;
        /* 447ae3 pop ebp */
        const uint32_t t341 = rd32(gp(g, esp));
        esp += 4;
        ebp = t341;
        /* 447ae4 pop ebx */
        const uint32_t t342 = rd32(gp(g, esp));
        esp += 4;
        ebx = t342;
        /* 447ae5 add esp, 0x5c */
        const uint32_t t343 = (uint32_t)(esp + 0x5cu);
        esp = t343;
        /* 447ae8 ret  */
        esp += 4;
        goto out;
        L_447bbf: COVX(0x447bbf);
        /* 447bbf pop edi */
        const uint32_t t344 = rd32(gp(g, esp));
        esp += 4;
        edi = t344;
        /* 447bc0 pop esi */
        const uint32_t t345 = rd32(gp(g, esp));
        esp += 4;
        esi = t345;
        /* 447bc1 pop ebp */
        const uint32_t t346 = rd32(gp(g, esp));
        esp += 4;
        ebp = t346;
        /* 447bc2 pop ebx */
        const uint32_t t347 = rd32(gp(g, esp));
        esp += 4;
        ebx = t347;
        /* 447bc3 add esp, 0x5c */
        const uint32_t t348 = (uint32_t)(esp + 0x5cu);
        esp = t348;
        /* 447bc6 ret  */
        esp += 4;
        goto out;
        L_447cd6: COVX(0x447cd6);
        /* 447cd6 fstp st(1) */
        /* 447cd8 add esi, 0x4 */
        const uint32_t t349 = (uint32_t)(esi + 0x4u);
        esi = t349;
        /* 447cdb fmul st, st(1) */
        const double t350 = RX(x[0] * x[2]);
        /* 447cdd fstp dword ptr [esi - 0x4] */
        XSTF((gp(g, esi) - 0x4), (float)t350);
        /* 447ce0 fmul dword ptr [esp + 0x34] */
        const double t351 = RX(x[2] * (double)ldf((gp(g, esp) + 0x34)));
        { const double n0_ = t351; x[0] = n0_; }
        fl_z = t349 == 0; fl_s = ((int32_t)t349 < 0);
        goto L_447ce4;
        L_447c9f: COVX(0x447c9f);
        /* 447c9f fstp st(2) */
        /* 447ca1 add esi, 0x4 */
        const uint32_t t352 = (uint32_t)(esi + 0x4u);
        esi = t352;
        /* 447ca4 fxch st(1) */
        /* 447ca6 mov ecx, edi */
        ecx = edi;
        /* 447ca8 fstp dword ptr [esi - 0x4] */
        XSTF((gp(g, esi) - 0x4), (float)x[0]);
        /* 447cab fcomp dword ptr [0x8af004] */
        const unsigned t353 = cmpcc(x[1], (double)ldf(g + (uint32_t)(0x8af004u)));
        /* 447cb1 fnstsw ax */
        ax_sw = swbase | t353 | (((top0 - 0u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 447cb3 test ah, 0x41 */
        /* 447cb6 jne 0x447cc3 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        goto L_447cc3;
        }
        goto L_447cb8;
        L_447e3b: COVX(0x447e3b);
        /* 447e3b fstp st(1) */
        /* 447e3d add esi, 0x4 */
        const uint32_t t354 = (uint32_t)(esi + 0x4u);
        esi = t354;
        /* 447e40 fmul st, st(1) */
        const double t355 = RX(x[0] * x[2]);
        /* 447e42 fstp dword ptr [esi - 0x4] */
        XSTF((gp(g, esi) - 0x4), (float)t355);
        /* 447e45 fmul dword ptr [esp + 0x30] */
        const double t356 = RX(x[2] * (double)ldf((gp(g, esp) + 0x30)));
        { const double n0_ = t356; x[0] = n0_; }
        fl_z = t354 == 0; fl_s = ((int32_t)t354 < 0);
        goto L_447e49;
        L_447dd0: COVX(0x447dd0);
        /* 447dd0 fstp st(2) */
        /* 447dd2 add esi, 0x4 */
        const uint32_t t357 = (uint32_t)(esi + 0x4u);
        esi = t357;
        /* 447dd5 fxch st(1) */
        /* 447dd7 fstp dword ptr [esi - 0x4] */
        XSTF((gp(g, esi) - 0x4), (float)x[0]);
        /* 447dda fcomp dword ptr [0x8af004] */
        const unsigned t358 = cmpcc(x[1], (double)ldf(g + (uint32_t)(0x8af004u)));
        /* 447de0 fnstsw ax */
        ax_sw = swbase | t358 | (((top0 - 0u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 447de2 test ah, 0x41 */
        /* 447de5 jne 0x447e0d */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        goto L_447e0d;
        }
        goto L_447de7;
        L_447f19: COVX(0x447f19);
        /* 447f19 mov dword ptr [edi + 0x10], 0x240 */
        XW32((gp(g, edi) + 0x10), 0x240u);
        /* 447f20 pop edi */
        const uint32_t t359 = rd32(gp(g, esp));
        esp += 4;
        edi = t359;
        /* 447f21 pop esi */
        const uint32_t t360 = rd32(gp(g, esp));
        esp += 4;
        esi = t360;
        /* 447f22 pop ebp */
        const uint32_t t361 = rd32(gp(g, esp));
        esp += 4;
        ebp = t361;
        /* 447f23 pop ebx */
        const uint32_t t362 = rd32(gp(g, esp));
        esp += 4;
        ebx = t362;
        /* 447f24 add esp, 0x5c */
        const uint32_t t363 = (uint32_t)(esp + 0x5cu);
        esp = t363;
        /* 447f27 ret  */
        esp += 4;
        goto out;
        L_447eff: COVX(0x447eff);
        /* 447eff cmp eax, 0x70000 */
        const uint32_t t364 = eax;
        const uint32_t t365 = 0x70000u;
        /* 447f04 jne 0x4482e5 */
        if (t364 != t365) {
        fl_z = (uint32_t)t364 == (uint32_t)t365; fl_s = ((int32_t)(uint32_t)(t364 - t365) < 0);
        R24X_LOOPCHK();
        goto L_4482e5;
        }
        fl_z = (uint32_t)t364 == (uint32_t)t365; fl_s = ((int32_t)(uint32_t)(t364 - t365) < 0);
        goto L_447f0a;
        L_447ec8: COVX(0x447ec8);
        /* 447ec8 cmp eax, 0x30000 */
        const uint32_t t366 = eax;
        const uint32_t t367 = 0x30000u;
        /* 447ecd jne 0x4482e5 */
        if (t366 != t367) {
        fl_z = (uint32_t)t366 == (uint32_t)t367; fl_s = ((int32_t)(uint32_t)(t366 - t367) < 0);
        R24X_LOOPCHK();
        goto L_4482e5;
        }
        fl_z = (uint32_t)t366 == (uint32_t)t367; fl_s = ((int32_t)(uint32_t)(t366 - t367) < 0);
        goto L_447ed3;
        L_447e8a: COVX(0x447e8a);
        /* 447e8a je 0x447eb9 */
        if (fl_z) {
        goto L_447eb9;
        }
        goto L_447e8c;
        L_448035: COVX(0x448035);
        /* 448035 fld dword ptr [esp + 0x2c] */
        const double t368 = (double)ldf((gp(g, esp) + 0x2c));
        /* 448039 fcom st(1) */
        const unsigned t369 = cmpcc(t368, x[0]);
        /* 44803b fnstsw ax */
        ax_sw = swbase | t369 | (((top0 - 2u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 44803d fstp st(1) */
        /* 44803f test ah, 0x41 */
        /* 448042 jne 0x44804e */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t368; x[0] = n0_; }
        goto L_44804e;
        }
        { const double n0_ = t368; x[0] = n0_; }
        goto L_448044;
        L_44802c: COVX(0x44802c);
        /* 44802c fld dword ptr [0x8af004] */
        const double t370 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 448032 fstp dword ptr [edi + 0x4] */
        XSTF((gp(g, edi) + 0x4), (float)t370);
        R24X_LOOPCHK();
        goto L_448035;
        L_448353: COVX(0x448353);
        /* 448353 fld dword ptr [esp + 0x2c] */
        const double t371 = (double)ldf((gp(g, esp) + 0x2c));
        /* 448357 fcom st(1) */
        const unsigned t372 = cmpcc(t371, x[0]);
        /* 448359 fnstsw ax */
        ax_sw = swbase | t372 | (((top0 - 2u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 44835b fstp st(1) */
        /* 44835d test ah, 0x41 */
        /* 448360 jne 0x44836c */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t371; x[0] = n0_; }
        goto L_44836c;
        }
        { const double n0_ = t371; x[0] = n0_; }
        goto L_448362;
        L_44834a: COVX(0x44834a);
        /* 44834a fld dword ptr [0x8af004] */
        const double t373 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 448350 fstp dword ptr [edi + 0x4] */
        XSTF((gp(g, edi) + 0x4), (float)t373);
        R24X_LOOPCHK();
        goto L_448353;
        L_44890e: COVX(0x44890e);
        /* 44890e fstp st(0) */
        goto L_448910;
        L_448908: COVX(0x448908);
        /* 448908 fstp dword ptr [esp + 0x2c] */
        XSTF((gp(g, esp) + 0x2c), (float)x[0]);
        /* 44890c jmp 0x448910 */
        goto L_448910;
        L_448910: COVX(0x448910);
        /* 448910 call 0x42aab0 */
        R24X_CHK(0);
        CALL(sub_42aab0, 0x42aab0u, 0x448915u, 0, 1);
        R24X_L_45: R24X_SEG(45, r24x_xd, 0);
        /* 448915 fmul dword ptr [esp + 0x2c] */
        const double t374 = RX(x[0] * (double)ldf((gp(g, esp) + 0x2c)));
        /* 448919 fstp dword ptr [esp + 0x58] */
        XSTF((gp(g, esp) + 0x58), (float)t374);
        /* 44891d fld dword ptr [esp + 0x58] */
        const double t375 = (double)ldf((gp(g, esp) + 0x58));
        /* 448921 fdiv qword ptr [0x905730] */
        const double t376 = RX(t375 / ldd(g + (uint32_t)(0x905730u)));
        /* 448927 call 0x86c060 */
        { const double n0_ = t376; x[0] = n0_; }
        R24X_CHK(1);
        CALL(sub_86c060, 0x86c060u, 0x44892cu, 1, 1);
        R24X_L_46: R24X_SEG(46, r24x_xd, 0);
        /* 44892c fstp dword ptr [esp + 0x58] */
        XSTF((gp(g, esp) + 0x58), (float)x[0]);
        /* 448930 fld dword ptr [esp + 0x58] */
        const double t377 = (double)ldf((gp(g, esp) + 0x58));
        /* 448934 fmul qword ptr [0x904db8] */
        const double t378 = RX(t377 * ldd(g + (uint32_t)(0x904db8u)));
        /* 44893a call 0x8287c0 */
        { const double n0_ = t378; x[0] = n0_; }
        R24X_CHK(1);
        CALL(sub_8287c0, 0x8287c0u, 0x44893fu, 1, 0);
        R24X_L_47: R24X_SEG(47, r24x_xd, 0);
        /* 44893f mov ebp, eax */
        ebp = eax;
        /* 448941 mov ecx, ebp */
        ecx = ebp;
        /* 448943 sar ecx, 0x2 */
        const uint32_t t379 = (uint32_t)((int32_t)ecx >> 2);
        ecx = t379;
        /* 448946 mov dword ptr [esp + 0x58], ecx */
        XW32((gp(g, esp) + 0x58), ecx);
        /* 44894a call 0x42aab0 */
        R24X_CHK(0);
        CALL(sub_42aab0, 0x42aab0u, 0x44894fu, 0, 1);
        R24X_L_48: R24X_SEG(48, r24x_xd, 0);
        /* 44894f fstp dword ptr [esp + 0x38] */
        XSTF((gp(g, esp) + 0x38), (float)x[0]);
        /* 448953 mov ecx, ebp */
        ecx = ebp;
        /* 448955 sar ecx */
        const uint32_t t380 = (uint32_t)((int32_t)ecx >> 1);
        ecx = t380;
        /* 448957 mov dword ptr [esp + 0x50], ecx */
        XW32((gp(g, esp) + 0x50), ecx);
        /* 44895b call 0x42aab0 */
        R24X_CHK(0);
        CALL(sub_42aab0, 0x42aab0u, 0x448960u, 0, 1);
        R24X_L_49: R24X_SEG(49, r24x_xd, 0);
        /* 448960 fstp dword ptr [esp + 0x34] */
        XSTF((gp(g, esp) + 0x34), (float)x[0]);
        /* 448964 mov ecx, ebp */
        ecx = ebp;
        /* 448966 call 0x42aab0 */
        R24X_CHK(0);
        CALL(sub_42aab0, 0x42aab0u, 0x44896bu, 0, 1);
        R24X_L_50: R24X_SEG(50, r24x_xd, 0);
        /* 44896b fstp dword ptr [esp + 0x2c] */
        XSTF((gp(g, esp) + 0x2c), (float)x[0]);
        /* 44896f lea ecx, [ebp + ebp] */
        ecx = (uint32_t)(ebp + ebp);
        /* 448973 sar ecx */
        const uint32_t t381 = (uint32_t)((int32_t)ecx >> 1);
        ecx = t381;
        /* 448975 mov dword ptr [esp + 0x48], ecx */
        XW32((gp(g, esp) + 0x48), ecx);
        /* 448979 call 0x42aab0 */
        R24X_CHK(0);
        CALL(sub_42aab0, 0x42aab0u, 0x44897eu, 0, 1);
        R24X_L_51: R24X_SEG(51, r24x_xd, 0);
        /* 44897e fstp dword ptr [esp + 0x44] */
        XSTF((gp(g, esp) + 0x44), (float)x[0]);
        /* 448982 mov ecx, dword ptr [esp + 0x58] */
        ecx = rd32((gp(g, esp) + 0x58));
        /* 448986 call 0x42ac30 */
        R24X_CHK(0);
        CALL(sub_42ac30, 0x42ac30u, 0x44898bu, 0, 1);
        R24X_L_52: R24X_SEG(52, r24x_xd, 0);
        /* 44898b fabs  */
        const double t382 = __builtin_fabs(x[0]);
        /* 44898d mov ecx, dword ptr [esp + 0x50] */
        ecx = rd32((gp(g, esp) + 0x50));
        /* 448991 fstp dword ptr [esp + 0x58] */
        XSTF((gp(g, esp) + 0x58), (float)t382);
        /* 448995 fld dword ptr [esp + 0x58] */
        const double t383 = (double)ldf((gp(g, esp) + 0x58));
        /* 448999 fstp dword ptr [esp + 0x30] */
        XSTF((gp(g, esp) + 0x30), (float)t383);
        /* 44899d call 0x42ac30 */
        R24X_CHK(0);
        CALL(sub_42ac30, 0x42ac30u, 0x4489a2u, 0, 1);
        R24X_L_53: R24X_SEG(53, r24x_xd, 0);
        /* 4489a2 fabs  */
        const double t384 = __builtin_fabs(x[0]);
        /* 4489a4 mov ecx, ebp */
        ecx = ebp;
        /* 4489a6 fstp dword ptr [esp + 0x58] */
        XSTF((gp(g, esp) + 0x58), (float)t384);
        /* 4489aa fld dword ptr [esp + 0x58] */
        const double t385 = (double)ldf((gp(g, esp) + 0x58));
        /* 4489ae fstp dword ptr [esp + 0x50] */
        XSTF((gp(g, esp) + 0x50), (float)t385);
        /* 4489b2 call 0x42ac30 */
        R24X_CHK(0);
        CALL(sub_42ac30, 0x42ac30u, 0x4489b7u, 0, 1);
        R24X_L_54: R24X_SEG(54, r24x_xd, 0);
        /* 4489b7 mov ecx, dword ptr [esp + 0x48] */
        ecx = rd32((gp(g, esp) + 0x48));
        /* 4489bb fabs  */
        const double t386 = __builtin_fabs(x[0]);
        /* 4489bd fstp dword ptr [esp + 0x58] */
        XSTF((gp(g, esp) + 0x58), (float)t386);
        /* 4489c1 fld dword ptr [esp + 0x58] */
        const double t387 = (double)ldf((gp(g, esp) + 0x58));
        /* 4489c5 fstp dword ptr [esp + 0x28] */
        XSTF((gp(g, esp) + 0x28), (float)t387);
        /* 4489c9 call 0x42ac30 */
        R24X_CHK(0);
        CALL(sub_42ac30, 0x42ac30u, 0x4489ceu, 0, 1);
        R24X_L_55: R24X_SEG(55, r24x_xd, 0);
        /* 4489ce mov eax, dword ptr [edi + 0x8] */
        eax = rd32((gp(g, edi) + 0x8));
        /* 4489d1 fabs  */
        const double t388 = __builtin_fabs(x[0]);
        /* 4489d3 fstp dword ptr [esp + 0x58] */
        XSTF((gp(g, esp) + 0x58), (float)t388);
        /* 4489d7 fld dword ptr [esp + 0x58] */
        const double t389 = (double)ldf((gp(g, esp) + 0x58));
        /* 4489db fstp dword ptr [esp + 0x40] */
        XSTF((gp(g, esp) + 0x40), (float)t389);
        /* 4489df test eax, eax */
        const uint32_t t390 = (eax & eax);
        /* 4489e1 jg 0x4489ec */
        if ((int32_t)t390 > 0) {
        fl_z = t390 == 0; fl_s = ((int32_t)t390 < 0);
        goto L_4489ec;
        }
        fl_z = t390 == 0; fl_s = ((int32_t)t390 < 0);
        goto L_4489e3;
        L_44926f: COVX(0x44926f);
        /* 44926f fstp dword ptr [esi] */
        XSTF(gp(g, esi), (float)x[0]);
        /* 449271 add esi, 0x4 */
        const uint32_t t391 = (uint32_t)(esi + 0x4u);
        esi = t391;
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; const double n5_ = x[6]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        fl_z = t391 == 0; fl_s = ((int32_t)t391 < 0);
        goto L_449274;
        L_448f65: COVX(0x448f65);
        /* 448f65 fld dword ptr [0xb087cc] */
        const double t392 = (double)ldf(g + (uint32_t)(0xb087ccu));
        /* 448f6b fcomp st(2) */
        const unsigned t393 = cmpcc(t392, x[1]);
        /* 448f6d fnstsw ax */
        ax_sw = swbase | t393 | (((top0 - 7u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 448f6f test ah, 0x5 */
        /* 448f72 jp 0x448fc8 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_448fc8;
        }
        goto L_448f74;
        L_449318: COVX(0x449318);
        /* 449318 call 0x42aab0 */
        R24X_CHK(0);
        CALL(sub_42aab0, 0x42aab0u, 0x44931du, 0, 1);
        R24X_L_56: R24X_SEG(56, r24x_xd, 0);
        /* 44931d fmul dword ptr [esp + 0x2c] */
        const double t394 = RX(x[0] * (double)ldf((gp(g, esp) + 0x2c)));
        /* 449321 fstp dword ptr [esp + 0x58] */
        XSTF((gp(g, esp) + 0x58), (float)t394);
        /* 449325 fld dword ptr [esp + 0x58] */
        const double t395 = (double)ldf((gp(g, esp) + 0x58));
        /* 449329 fdiv qword ptr [0x905730] */
        const double t396 = RX(t395 / ldd(g + (uint32_t)(0x905730u)));
        /* 44932f call 0x86c060 */
        { const double n0_ = t396; x[0] = n0_; }
        R24X_CHK(1);
        CALL(sub_86c060, 0x86c060u, 0x449334u, 1, 1);
        R24X_L_57: R24X_SEG(57, r24x_xd, 0);
        /* 449334 fstp dword ptr [esp + 0x58] */
        XSTF((gp(g, esp) + 0x58), (float)x[0]);
        /* 449338 fld dword ptr [esp + 0x58] */
        const double t397 = (double)ldf((gp(g, esp) + 0x58));
        /* 44933c fmul qword ptr [0x904db8] */
        const double t398 = RX(t397 * ldd(g + (uint32_t)(0x904db8u)));
        /* 449342 call 0x8287c0 */
        { const double n0_ = t398; x[0] = n0_; }
        R24X_CHK(1);
        CALL(sub_8287c0, 0x8287c0u, 0x449347u, 1, 0);
        R24X_L_58: R24X_SEG(58, r24x_xd, 0);
        /* 449347 mov ebp, eax */
        ebp = eax;
        /* 449349 mov ecx, ebp */
        ecx = ebp;
        /* 44934b sar ecx, 0x2 */
        const uint32_t t399 = (uint32_t)((int32_t)ecx >> 2);
        ecx = t399;
        /* 44934e mov dword ptr [esp + 0x58], ecx */
        XW32((gp(g, esp) + 0x58), ecx);
        /* 449352 call 0x42aab0 */
        R24X_CHK(0);
        CALL(sub_42aab0, 0x42aab0u, 0x449357u, 0, 1);
        R24X_L_59: R24X_SEG(59, r24x_xd, 0);
        /* 449357 fstp dword ptr [esp + 0x38] */
        XSTF((gp(g, esp) + 0x38), (float)x[0]);
        /* 44935b mov ecx, ebp */
        ecx = ebp;
        /* 44935d sar ecx */
        const uint32_t t400 = (uint32_t)((int32_t)ecx >> 1);
        ecx = t400;
        /* 44935f mov dword ptr [esp + 0x50], ecx */
        XW32((gp(g, esp) + 0x50), ecx);
        /* 449363 call 0x42aab0 */
        R24X_CHK(0);
        CALL(sub_42aab0, 0x42aab0u, 0x449368u, 0, 1);
        R24X_L_60: R24X_SEG(60, r24x_xd, 0);
        /* 449368 fstp dword ptr [esp + 0x34] */
        XSTF((gp(g, esp) + 0x34), (float)x[0]);
        /* 44936c mov ecx, ebp */
        ecx = ebp;
        /* 44936e call 0x42aab0 */
        R24X_CHK(0);
        CALL(sub_42aab0, 0x42aab0u, 0x449373u, 0, 1);
        R24X_L_61: R24X_SEG(61, r24x_xd, 0);
        /* 449373 fstp dword ptr [esp + 0x2c] */
        XSTF((gp(g, esp) + 0x2c), (float)x[0]);
        /* 449377 lea ecx, [ebp + ebp] */
        ecx = (uint32_t)(ebp + ebp);
        /* 44937b sar ecx */
        const uint32_t t401 = (uint32_t)((int32_t)ecx >> 1);
        ecx = t401;
        /* 44937d mov dword ptr [esp + 0x48], ecx */
        XW32((gp(g, esp) + 0x48), ecx);
        /* 449381 call 0x42aab0 */
        R24X_CHK(0);
        CALL(sub_42aab0, 0x42aab0u, 0x449386u, 0, 1);
        R24X_L_62: R24X_SEG(62, r24x_xd, 0);
        /* 449386 fstp dword ptr [esp + 0x44] */
        XSTF((gp(g, esp) + 0x44), (float)x[0]);
        /* 44938a mov ecx, dword ptr [esp + 0x58] */
        ecx = rd32((gp(g, esp) + 0x58));
        /* 44938e call 0x42ac30 */
        R24X_CHK(0);
        CALL(sub_42ac30, 0x42ac30u, 0x449393u, 0, 1);
        R24X_L_63: R24X_SEG(63, r24x_xd, 0);
        /* 449393 fabs  */
        const double t402 = __builtin_fabs(x[0]);
        /* 449395 mov ecx, dword ptr [esp + 0x50] */
        ecx = rd32((gp(g, esp) + 0x50));
        /* 449399 fstp dword ptr [esp + 0x58] */
        XSTF((gp(g, esp) + 0x58), (float)t402);
        /* 44939d fld dword ptr [esp + 0x58] */
        const double t403 = (double)ldf((gp(g, esp) + 0x58));
        /* 4493a1 fstp dword ptr [esp + 0x30] */
        XSTF((gp(g, esp) + 0x30), (float)t403);
        /* 4493a5 call 0x42ac30 */
        R24X_CHK(0);
        CALL(sub_42ac30, 0x42ac30u, 0x4493aau, 0, 1);
        R24X_L_64: R24X_SEG(64, r24x_xd, 0);
        /* 4493aa fabs  */
        const double t404 = __builtin_fabs(x[0]);
        /* 4493ac mov ecx, ebp */
        ecx = ebp;
        /* 4493ae fstp dword ptr [esp + 0x58] */
        XSTF((gp(g, esp) + 0x58), (float)t404);
        /* 4493b2 fld dword ptr [esp + 0x58] */
        const double t405 = (double)ldf((gp(g, esp) + 0x58));
        /* 4493b6 fstp dword ptr [esp + 0x28] */
        XSTF((gp(g, esp) + 0x28), (float)t405);
        /* 4493ba call 0x42ac30 */
        R24X_CHK(0);
        CALL(sub_42ac30, 0x42ac30u, 0x4493bfu, 0, 1);
        R24X_L_65: R24X_SEG(65, r24x_xd, 0);
        /* 4493bf mov ecx, dword ptr [esp + 0x48] */
        ecx = rd32((gp(g, esp) + 0x48));
        /* 4493c3 fabs  */
        const double t406 = __builtin_fabs(x[0]);
        /* 4493c5 fstp dword ptr [esp + 0x58] */
        XSTF((gp(g, esp) + 0x58), (float)t406);
        /* 4493c9 fld dword ptr [esp + 0x58] */
        const double t407 = (double)ldf((gp(g, esp) + 0x58));
        /* 4493cd fstp dword ptr [esp + 0x20] */
        XSTF((gp(g, esp) + 0x20), (float)t407);
        /* 4493d1 call 0x42ac30 */
        R24X_CHK(0);
        CALL(sub_42ac30, 0x42ac30u, 0x4493d6u, 0, 1);
        R24X_L_66: R24X_SEG(66, r24x_xd, 0);
        /* 4493d6 movsx ecx, word ptr [edi + 0x2] */
        ecx = (uint32_t)(int32_t)(int16_t)rd16z((gp(g, edi) + 0x2));
        /* 4493da fabs  */
        const double t408 = __builtin_fabs(x[0]);
        /* 4493dc fstp dword ptr [esp + 0x58] */
        XSTF((gp(g, esp) + 0x58), (float)t408);
        /* 4493e0 fld dword ptr [esp + 0x58] */
        const double t409 = (double)ldf((gp(g, esp) + 0x58));
        /* 4493e4 fstp dword ptr [esp + 0x40] */
        XSTF((gp(g, esp) + 0x40), (float)t409);
        /* 4493e8 test ecx, ecx */
        const uint32_t t410 = (ecx & ecx);
        /* 4493ea jle 0x4482e5 */
        if ((int32_t)t410 <= 0) {
        fl_z = t410 == 0; fl_s = ((int32_t)t410 < 0);
        R24X_LOOPCHK();
        goto L_4482e5;
        }
        fl_z = t410 == 0; fl_s = ((int32_t)t410 < 0);
        goto L_4493f0;
        L_44930e: COVX(0x44930e);
        /* 44930e fld dword ptr [0x905cc8] */
        const double t411 = (double)ldf(g + (uint32_t)(0x905cc8u));
        { const double n0_ = t411; x[0] = n0_; }
        goto L_449314;
        L_449314: COVX(0x449314);
        /* 449314 fstp dword ptr [esp + 0x2c] */
        XSTF((gp(g, esp) + 0x2c), (float)x[0]);
        R24X_LOOPCHK();
        goto L_449318;
        L_44973c: COVX(0x44973c);
        /* 44973c fstp st(0) */
        goto L_44973e;
        L_449736: COVX(0x449736);
        /* 449736 fstp dword ptr [esp + 0x2c] */
        XSTF((gp(g, esp) + 0x2c), (float)x[0]);
        /* 44973a jmp 0x44973e */
        goto L_44973e;
        L_44973e: COVX(0x44973e);
        /* 44973e call 0x42aab0 */
        R24X_CHK(0);
        CALL(sub_42aab0, 0x42aab0u, 0x449743u, 0, 1);
        R24X_L_67: R24X_SEG(67, r24x_xd, 0);
        /* 449743 fmul dword ptr [esp + 0x2c] */
        const double t412 = RX(x[0] * (double)ldf((gp(g, esp) + 0x2c)));
        /* 449747 fstp dword ptr [esp + 0x58] */
        XSTF((gp(g, esp) + 0x58), (float)t412);
        /* 44974b fld dword ptr [esp + 0x58] */
        const double t413 = (double)ldf((gp(g, esp) + 0x58));
        /* 44974f fdiv qword ptr [0x905b70] */
        const double t414 = RX(t413 / ldd(g + (uint32_t)(0x905b70u)));
        /* 449755 call 0x86c060 */
        { const double n0_ = t414; x[0] = n0_; }
        R24X_CHK(1);
        CALL(sub_86c060, 0x86c060u, 0x44975au, 1, 1);
        R24X_L_68: R24X_SEG(68, r24x_xd, 0);
        /* 44975a fstp dword ptr [esp + 0x58] */
        XSTF((gp(g, esp) + 0x58), (float)x[0]);
        /* 44975e fld dword ptr [esp + 0x58] */
        const double t415 = (double)ldf((gp(g, esp) + 0x58));
        /* 449762 fmul qword ptr [0x904db8] */
        const double t416 = RX(t415 * ldd(g + (uint32_t)(0x904db8u)));
        /* 449768 call 0x8287c0 */
        { const double n0_ = t416; x[0] = n0_; }
        R24X_CHK(1);
        CALL(sub_8287c0, 0x8287c0u, 0x44976du, 1, 0);
        R24X_L_69: R24X_SEG(69, r24x_xd, 0);
        /* 44976d mov ebp, eax */
        ebp = eax;
        /* 44976f mov ecx, ebp */
        ecx = ebp;
        /* 449771 sar ecx, 0x2 */
        const uint32_t t417 = (uint32_t)((int32_t)ecx >> 2);
        ecx = t417;
        /* 449774 mov dword ptr [esp + 0x58], ecx */
        XW32((gp(g, esp) + 0x58), ecx);
        /* 449778 call 0x42aab0 */
        R24X_CHK(0);
        CALL(sub_42aab0, 0x42aab0u, 0x44977du, 0, 1);
        R24X_L_70: R24X_SEG(70, r24x_xd, 0);
        /* 44977d fstp dword ptr [esp + 0x34] */
        XSTF((gp(g, esp) + 0x34), (float)x[0]);
        /* 449781 mov ecx, ebp */
        ecx = ebp;
        /* 449783 sar ecx */
        const uint32_t t418 = (uint32_t)((int32_t)ecx >> 1);
        ecx = t418;
        /* 449785 mov dword ptr [esp + 0x50], ecx */
        XW32((gp(g, esp) + 0x50), ecx);
        /* 449789 call 0x42aab0 */
        R24X_CHK(0);
        CALL(sub_42aab0, 0x42aab0u, 0x44978eu, 0, 1);
        R24X_L_71: R24X_SEG(71, r24x_xd, 0);
        /* 44978e fstp dword ptr [esp + 0x30] */
        XSTF((gp(g, esp) + 0x30), (float)x[0]);
        /* 449792 mov ecx, ebp */
        ecx = ebp;
        /* 449794 call 0x42aab0 */
        R24X_CHK(0);
        CALL(sub_42aab0, 0x42aab0u, 0x449799u, 0, 1);
        R24X_L_72: R24X_SEG(72, r24x_xd, 0);
        /* 449799 fstp dword ptr [esp + 0x44] */
        XSTF((gp(g, esp) + 0x44), (float)x[0]);
        /* 44979d lea ecx, [ebp + ebp] */
        ecx = (uint32_t)(ebp + ebp);
        /* 4497a1 sar ecx */
        const uint32_t t419 = (uint32_t)((int32_t)ecx >> 1);
        ecx = t419;
        /* 4497a3 mov dword ptr [esp + 0x48], ecx */
        XW32((gp(g, esp) + 0x48), ecx);
        /* 4497a7 call 0x42aab0 */
        R24X_CHK(0);
        CALL(sub_42aab0, 0x42aab0u, 0x4497acu, 0, 1);
        R24X_L_73: R24X_SEG(73, r24x_xd, 0);
        /* 4497ac fstp dword ptr [esp + 0x40] */
        XSTF((gp(g, esp) + 0x40), (float)x[0]);
        /* 4497b0 mov ecx, dword ptr [esp + 0x58] */
        ecx = rd32((gp(g, esp) + 0x58));
        /* 4497b4 call 0x42ac30 */
        R24X_CHK(0);
        CALL(sub_42ac30, 0x42ac30u, 0x4497b9u, 0, 1);
        R24X_L_74: R24X_SEG(74, r24x_xd, 0);
        /* 4497b9 fabs  */
        const double t420 = __builtin_fabs(x[0]);
        /* 4497bb mov ecx, dword ptr [esp + 0x50] */
        ecx = rd32((gp(g, esp) + 0x50));
        /* 4497bf fstp dword ptr [esp + 0x58] */
        XSTF((gp(g, esp) + 0x58), (float)t420);
        /* 4497c3 fld dword ptr [esp + 0x58] */
        const double t421 = (double)ldf((gp(g, esp) + 0x58));
        /* 4497c7 fstp dword ptr [esp + 0x28] */
        XSTF((gp(g, esp) + 0x28), (float)t421);
        /* 4497cb call 0x42ac30 */
        R24X_CHK(0);
        CALL(sub_42ac30, 0x42ac30u, 0x4497d0u, 0, 1);
        R24X_L_75: R24X_SEG(75, r24x_xd, 0);
        /* 4497d0 fabs  */
        const double t422 = __builtin_fabs(x[0]);
        /* 4497d2 mov ecx, ebp */
        ecx = ebp;
        /* 4497d4 fstp dword ptr [esp + 0x58] */
        XSTF((gp(g, esp) + 0x58), (float)t422);
        /* 4497d8 fld dword ptr [esp + 0x58] */
        const double t423 = (double)ldf((gp(g, esp) + 0x58));
        /* 4497dc fstp dword ptr [esp + 0x50] */
        XSTF((gp(g, esp) + 0x50), (float)t423);
        /* 4497e0 call 0x42ac30 */
        R24X_CHK(0);
        CALL(sub_42ac30, 0x42ac30u, 0x4497e5u, 0, 1);
        R24X_L_76: R24X_SEG(76, r24x_xd, 0);
        /* 4497e5 mov ecx, dword ptr [esp + 0x48] */
        ecx = rd32((gp(g, esp) + 0x48));
        /* 4497e9 fabs  */
        const double t424 = __builtin_fabs(x[0]);
        /* 4497eb fstp dword ptr [esp + 0x58] */
        XSTF((gp(g, esp) + 0x58), (float)t424);
        /* 4497ef fld dword ptr [esp + 0x58] */
        const double t425 = (double)ldf((gp(g, esp) + 0x58));
        /* 4497f3 fstp dword ptr [esp + 0x2c] */
        XSTF((gp(g, esp) + 0x2c), (float)t425);
        /* 4497f7 call 0x42ac30 */
        R24X_CHK(0);
        CALL(sub_42ac30, 0x42ac30u, 0x4497fcu, 0, 1);
        R24X_L_77: R24X_SEG(77, r24x_xd, 0);
        /* 4497fc mov eax, dword ptr [edi + 0x8] */
        eax = rd32((gp(g, edi) + 0x8));
        /* 4497ff fabs  */
        const double t426 = __builtin_fabs(x[0]);
        /* 449801 fstp dword ptr [esp + 0x58] */
        XSTF((gp(g, esp) + 0x58), (float)t426);
        /* 449805 fld dword ptr [esp + 0x58] */
        const double t427 = (double)ldf((gp(g, esp) + 0x58));
        /* 449809 fstp dword ptr [esp + 0x38] */
        XSTF((gp(g, esp) + 0x38), (float)t427);
        /* 44980d test eax, eax */
        const uint32_t t428 = (eax & eax);
        /* 44980f jg 0x449820 */
        if ((int32_t)t428 > 0) {
        fl_z = t428 == 0; fl_s = ((int32_t)t428 < 0);
        goto L_449820;
        }
        fl_z = t428 == 0; fl_s = ((int32_t)t428 < 0);
        goto L_449811;
        L_449bce: COVX(0x449bce);
        /* 449bce fstp st(0) */
        goto L_449bd0;
        L_449bc8: COVX(0x449bc8);
        /* 449bc8 fstp dword ptr [esp + 0x2c] */
        XSTF((gp(g, esp) + 0x2c), (float)x[0]);
        /* 449bcc jmp 0x449bd0 */
        goto L_449bd0;
        L_449bd0: COVX(0x449bd0);
        /* 449bd0 call 0x42aab0 */
        R24X_CHK(0);
        CALL(sub_42aab0, 0x42aab0u, 0x449bd5u, 0, 1);
        R24X_L_78: R24X_SEG(78, r24x_xd, 0);
        /* 449bd5 fmul dword ptr [esp + 0x2c] */
        const double t429 = RX(x[0] * (double)ldf((gp(g, esp) + 0x2c)));
        /* 449bd9 fstp dword ptr [esp + 0x58] */
        XSTF((gp(g, esp) + 0x58), (float)t429);
        /* 449bdd fld dword ptr [esp + 0x58] */
        const double t430 = (double)ldf((gp(g, esp) + 0x58));
        /* 449be1 fmul qword ptr [0x904e98] */
        const double t431 = RX(t430 * ldd(g + (uint32_t)(0x904e98u)));
        /* 449be7 call 0x86c060 */
        { const double n0_ = t431; x[0] = n0_; }
        R24X_CHK(1);
        CALL(sub_86c060, 0x86c060u, 0x449becu, 1, 1);
        R24X_L_79: R24X_SEG(79, r24x_xd, 0);
        /* 449bec fstp dword ptr [esp + 0x58] */
        XSTF((gp(g, esp) + 0x58), (float)x[0]);
        /* 449bf0 fld dword ptr [esp + 0x58] */
        const double t432 = (double)ldf((gp(g, esp) + 0x58));
        /* 449bf4 fmul qword ptr [0x904db8] */
        const double t433 = RX(t432 * ldd(g + (uint32_t)(0x904db8u)));
        /* 449bfa call 0x8287c0 */
        { const double n0_ = t433; x[0] = n0_; }
        R24X_CHK(1);
        CALL(sub_8287c0, 0x8287c0u, 0x449bffu, 1, 0);
        R24X_L_80: R24X_SEG(80, r24x_xd, 0);
        /* 449bff mov ebp, eax */
        ebp = eax;
        /* 449c01 mov ecx, ebp */
        ecx = ebp;
        /* 449c03 sar ecx, 0x2 */
        const uint32_t t434 = (uint32_t)((int32_t)ecx >> 2);
        ecx = t434;
        /* 449c06 mov dword ptr [esp + 0x58], ecx */
        XW32((gp(g, esp) + 0x58), ecx);
        /* 449c0a call 0x42aab0 */
        R24X_CHK(0);
        CALL(sub_42aab0, 0x42aab0u, 0x449c0fu, 0, 1);
        R24X_L_81: R24X_SEG(81, r24x_xd, 0);
        /* 449c0f fstp dword ptr [esp + 0x20] */
        XSTF((gp(g, esp) + 0x20), (float)x[0]);
        /* 449c13 mov ecx, ebp */
        ecx = ebp;
        /* 449c15 sar ecx */
        const uint32_t t435 = (uint32_t)((int32_t)ecx >> 1);
        ecx = t435;
        /* 449c17 mov dword ptr [esp + 0x50], ecx */
        XW32((gp(g, esp) + 0x50), ecx);
        /* 449c1b call 0x42aab0 */
        R24X_CHK(0);
        CALL(sub_42aab0, 0x42aab0u, 0x449c20u, 0, 1);
        R24X_L_82: R24X_SEG(82, r24x_xd, 0);
        /* 449c20 fstp dword ptr [esp + 0x38] */
        XSTF((gp(g, esp) + 0x38), (float)x[0]);
        /* 449c24 mov ecx, ebp */
        ecx = ebp;
        /* 449c26 call 0x42aab0 */
        R24X_CHK(0);
        CALL(sub_42aab0, 0x42aab0u, 0x449c2bu, 0, 1);
        R24X_L_83: R24X_SEG(83, r24x_xd, 0);
        /* 449c2b fstp dword ptr [esp + 0x48] */
        XSTF((gp(g, esp) + 0x48), (float)x[0]);
        /* 449c2f lea ecx, [ebp + ebp] */
        ecx = (uint32_t)(ebp + ebp);
        /* 449c33 sar ecx */
        const uint32_t t436 = (uint32_t)((int32_t)ecx >> 1);
        ecx = t436;
        /* 449c35 mov dword ptr [esp + 0x44], ecx */
        XW32((gp(g, esp) + 0x44), ecx);
        /* 449c39 call 0x42aab0 */
        R24X_CHK(0);
        CALL(sub_42aab0, 0x42aab0u, 0x449c3eu, 0, 1);
        R24X_L_84: R24X_SEG(84, r24x_xd, 0);
        /* 449c3e fstp dword ptr [esp + 0x40] */
        XSTF((gp(g, esp) + 0x40), (float)x[0]);
        /* 449c42 mov ecx, dword ptr [esp + 0x58] */
        ecx = rd32((gp(g, esp) + 0x58));
        /* 449c46 call 0x42ac30 */
        R24X_CHK(0);
        CALL(sub_42ac30, 0x42ac30u, 0x449c4bu, 0, 1);
        R24X_L_85: R24X_SEG(85, r24x_xd, 0);
        /* 449c4b fabs  */
        const double t437 = __builtin_fabs(x[0]);
        /* 449c4d mov ecx, dword ptr [esp + 0x50] */
        ecx = rd32((gp(g, esp) + 0x50));
        /* 449c51 fstp dword ptr [esp + 0x58] */
        XSTF((gp(g, esp) + 0x58), (float)t437);
        /* 449c55 fld dword ptr [esp + 0x58] */
        const double t438 = (double)ldf((gp(g, esp) + 0x58));
        /* 449c59 fstp dword ptr [esp + 0x24] */
        XSTF((gp(g, esp) + 0x24), (float)t438);
        /* 449c5d call 0x42ac30 */
        R24X_CHK(0);
        CALL(sub_42ac30, 0x42ac30u, 0x449c62u, 0, 1);
        R24X_L_86: R24X_SEG(86, r24x_xd, 0);
        /* 449c62 fabs  */
        const double t439 = __builtin_fabs(x[0]);
        /* 449c64 mov ecx, ebp */
        ecx = ebp;
        /* 449c66 fstp dword ptr [esp + 0x58] */
        XSTF((gp(g, esp) + 0x58), (float)t439);
        /* 449c6a fld dword ptr [esp + 0x58] */
        const double t440 = (double)ldf((gp(g, esp) + 0x58));
        /* 449c6e fstp dword ptr [esp + 0x28] */
        XSTF((gp(g, esp) + 0x28), (float)t440);
        /* 449c72 call 0x42ac30 */
        R24X_CHK(0);
        CALL(sub_42ac30, 0x42ac30u, 0x449c77u, 0, 1);
        R24X_L_87: R24X_SEG(87, r24x_xd, 0);
        /* 449c77 mov ecx, dword ptr [esp + 0x44] */
        ecx = rd32((gp(g, esp) + 0x44));
        /* 449c7b fabs  */
        const double t441 = __builtin_fabs(x[0]);
        /* 449c7d fstp dword ptr [esp + 0x58] */
        XSTF((gp(g, esp) + 0x58), (float)t441);
        /* 449c81 fld dword ptr [esp + 0x58] */
        const double t442 = (double)ldf((gp(g, esp) + 0x58));
        /* 449c85 fstp dword ptr [esp + 0x2c] */
        XSTF((gp(g, esp) + 0x2c), (float)t442);
        /* 449c89 call 0x42ac30 */
        R24X_CHK(0);
        CALL(sub_42ac30, 0x42ac30u, 0x449c8eu, 0, 1);
        R24X_L_88: R24X_SEG(88, r24x_xd, 0);
        /* 449c8e fabs  */
        const double t443 = __builtin_fabs(x[0]);
        /* 449c90 fstp dword ptr [esp + 0x58] */
        XSTF((gp(g, esp) + 0x58), (float)t443);
        /* 449c94 fld dword ptr [esp + 0x58] */
        const double t444 = (double)ldf((gp(g, esp) + 0x58));
        /* 449c98 fstp dword ptr [esp + 0x44] */
        XSTF((gp(g, esp) + 0x44), (float)t444);
        /* 449c9c fld dword ptr [esp + 0x20] */
        const double t445 = (double)ldf((gp(g, esp) + 0x20));
        /* 449ca0 fld qword ptr [0x905240] */
        const double t446 = ldd(g + (uint32_t)(0x905240u));
        /* 449ca6 fmul st(1), st */
        const double t447 = RX(t445 * t446);
        /* 449ca8 fxch st(1) */
        /* 449caa fstp dword ptr [esp + 0x1c] */
        XSTF((gp(g, esp) + 0x1c), (float)t447);
        /* 449cae fld dword ptr [esp + 0x38] */
        const double t448 = (double)ldf((gp(g, esp) + 0x38));
        /* 449cb2 fld st(0) */
        /* 449cb4 fld qword ptr [0x905c28] */
        const double t449 = ldd(g + (uint32_t)(0x905c28u));
        /* 449cba fmul st(1), st */
        const double t450 = RX(t448 * t449);
        /* 449cbc fxch st(1) */
        /* 449cbe fstp dword ptr [esp + 0x30] */
        XSTF((gp(g, esp) + 0x30), (float)t450);
        /* 449cc2 fld dword ptr [esp + 0x48] */
        const double t451 = (double)ldf((gp(g, esp) + 0x48));
        /* 449cc6 fld st(0) */
        /* 449cc8 fld qword ptr [0x905ce8] */
        const double t452 = ldd(g + (uint32_t)(0x905ce8u));
        /* 449cce fmul st(1), st */
        const double t453 = RX(t451 * t452);
        /* 449cd0 fxch st(1) */
        /* 449cd2 fstp dword ptr [esp + 0x50] */
        XSTF((gp(g, esp) + 0x50), (float)t453);
        /* 449cd6 fld dword ptr [esp + 0x24] */
        const double t454 = (double)ldf((gp(g, esp) + 0x24));
        /* 449cda fmulp st(5), st */
        const double t455 = RX(t446 * t454);
        /* 449cdc fxch st(4) */
        /* 449cde fstp dword ptr [esp + 0x18] */
        XSTF((gp(g, esp) + 0x18), (float)t455);
        /* 449ce2 fld dword ptr [esp + 0x28] */
        const double t456 = (double)ldf((gp(g, esp) + 0x28));
        /* 449ce6 fmulp st(2), st */
        const double t457 = RX(t449 * t456);
        /* 449ce8 fxch st(1) */
        /* 449cea fstp dword ptr [esp + 0x34] */
        XSTF((gp(g, esp) + 0x34), (float)t457);
        /* 449cee fld dword ptr [esp + 0x2c] */
        const double t458 = (double)ldf((gp(g, esp) + 0x2c));
        /* 449cf2 fmulp st(3), st */
        const double t459 = RX(t452 * t458);
        /* 449cf4 fxch st(2) */
        /* 449cf6 mov eax, dword ptr [edi + 0x8] */
        eax = rd32((gp(g, edi) + 0x8));
        /* 449cf9 fstp dword ptr [esp + 0x58] */
        XSTF((gp(g, esp) + 0x58), (float)t459);
        /* 449cfd test eax, eax */
        const uint32_t t460 = (eax & eax);
        /* 449cff jg 0x449d10 */
        if ((int32_t)t460 > 0) {
        { const double n0_ = t448; const double n1_ = t451; x[0] = n0_; x[1] = n1_; }
        fl_z = t460 == 0; fl_s = ((int32_t)t460 < 0);
        goto L_449d10;
        }
        { const double n0_ = t448; const double n1_ = t451; x[0] = n0_; x[1] = n1_; }
        fl_z = t460 == 0; fl_s = ((int32_t)t460 < 0);
        goto L_449d01;
        L_447ce4: COVX(0x447ce4);
        /* 447ce4 fstp dword ptr [esi] */
        XSTF(gp(g, esi), (float)x[0]);
        /* 447ce6 dec ebp */
        const uint32_t t461 = (uint32_t)(ebp - 1u);
        ebp = t461;
        /* 447ce7 add esi, 0x10 */
        const uint32_t t462 = (uint32_t)(esi + 0x10u);
        esi = t462;
        /* 447cea test ebp, ebp */
        const uint32_t t463 = (ebp & ebp);
        /* 447cec jg 0x447c31 */
        if ((int32_t)t463 > 0) {
        fl_z = t463 == 0; fl_s = ((int32_t)t463 < 0);
        R24X_LOOPCHK();
        goto L_447c31;
        }
        fl_z = t463 == 0; fl_s = ((int32_t)t463 < 0);
        goto L_447cf2;
        L_447cc3: COVX(0x447cc3);
        /* 447cc3 fld dword ptr [esp + 0x34] */
        const double t464 = (double)ldf((gp(g, esp) + 0x34));
        /* 447cc7 fstp qword ptr [esp + 0x48] */
        XSTD((gp(g, esp) + 0x48), t464);
        /* 447ccb call 0x42aab0 */
        R24X_CHK(0);
        CALL(sub_42aab0, 0x42aab0u, 0x447cd0u, 0, 1);
        R24X_L_89: R24X_SEG(89, r24x_xd, 0);
        /* 447cd0 fsubr qword ptr [esp + 0x48] */
        const double t465 = RX(ldd((gp(g, esp) + 0x48)) - x[0]);
        /* 447cd4 jmp 0x447ce4 */
        { const double n0_ = t465; x[0] = n0_; }
        R24X_LOOPCHK();
        goto L_447ce4;
        L_447cb8: COVX(0x447cb8);
        /* 447cb8 call 0x42aab0 */
        R24X_CHK(0);
        CALL(sub_42aab0, 0x42aab0u, 0x447cbdu, 0, 1);
        R24X_L_90: R24X_SEG(90, r24x_xd, 0);
        /* 447cbd fadd dword ptr [esp + 0x34] */
        const double t466 = RX(x[0] + (double)ldf((gp(g, esp) + 0x34)));
        /* 447cc1 jmp 0x447ce4 */
        { const double n0_ = t466; x[0] = n0_; }
        R24X_LOOPCHK();
        goto L_447ce4;
        L_447e49: COVX(0x447e49);
        /* 447e49 fstp dword ptr [esi] */
        XSTF(gp(g, esi), (float)x[0]);
        /* 447e4b dec edi */
        const uint32_t t467 = (uint32_t)(edi - 1u);
        edi = t467;
        /* 447e4c add esi, 0x10 */
        const uint32_t t468 = (uint32_t)(esi + 0x10u);
        esi = t468;
        /* 447e4f test edi, edi */
        const uint32_t t469 = (edi & edi);
        /* 447e51 jg 0x447d64 */
        if ((int32_t)t469 > 0) {
        fl_z = t469 == 0; fl_s = ((int32_t)t469 < 0);
        R24X_LOOPCHK();
        goto L_447d64;
        }
        fl_z = t469 == 0; fl_s = ((int32_t)t469 < 0);
        goto L_447e57;
        L_447e0d: COVX(0x447e0d);
        /* 447e0d fld dword ptr [esp + 0x30] */
        const double t470 = (double)ldf((gp(g, esp) + 0x30));
        /* 447e11 fstp qword ptr [esp + 0x50] */
        XSTD((gp(g, esp) + 0x50), t470);
        /* 447e15 fld dword ptr [esp + 0x34] */
        const double t471 = (double)ldf((gp(g, esp) + 0x34));
        /* 447e19 fmul qword ptr [0x904e98] */
        const double t472 = RX(t471 * ldd(g + (uint32_t)(0x904e98u)));
        /* 447e1f fadd qword ptr [esp + 0x60] */
        const double t473 = RX(t472 + ldd((gp(g, esp) + 0x60)));
        /* 447e23 call 0x8287c0 */
        { const double n0_ = t473; x[0] = n0_; }
        R24X_CHK(1);
        CALL(sub_8287c0, 0x8287c0u, 0x447e28u, 1, 0);
        R24X_L_91: R24X_SEG(91, r24x_xd, 0);
        /* 447e28 mov ecx, eax */
        ecx = eax;
        /* 447e2a call 0x42aab0 */
        R24X_CHK(0);
        CALL(sub_42aab0, 0x42aab0u, 0x447e2fu, 0, 1);
        R24X_L_92: R24X_SEG(92, r24x_xd, 0);
        /* 447e2f fmul qword ptr [0x905010] */
        const double t474 = RX(x[0] * ldd(g + (uint32_t)(0x905010u)));
        /* 447e35 fsubr qword ptr [esp + 0x50] */
        const double t475 = RX(ldd((gp(g, esp) + 0x50)) - t474);
        /* 447e39 jmp 0x447e49 */
        { const double n0_ = t475; x[0] = n0_; }
        R24X_LOOPCHK();
        goto L_447e49;
        L_447de7: COVX(0x447de7);
        /* 447de7 fld dword ptr [esp + 0x34] */
        const double t476 = (double)ldf((gp(g, esp) + 0x34));
        /* 447deb fmul qword ptr [0x904e98] */
        const double t477 = RX(t476 * ldd(g + (uint32_t)(0x904e98u)));
        /* 447df1 fadd qword ptr [esp + 0x60] */
        const double t478 = RX(t477 + ldd((gp(g, esp) + 0x60)));
        /* 447df5 call 0x8287c0 */
        { const double n0_ = t478; x[0] = n0_; }
        R24X_CHK(1);
        CALL(sub_8287c0, 0x8287c0u, 0x447dfau, 1, 0);
        R24X_L_93: R24X_SEG(93, r24x_xd, 0);
        /* 447dfa mov ecx, eax */
        ecx = eax;
        /* 447dfc call 0x42aab0 */
        R24X_CHK(0);
        CALL(sub_42aab0, 0x42aab0u, 0x447e01u, 0, 1);
        R24X_L_94: R24X_SEG(94, r24x_xd, 0);
        /* 447e01 fmul qword ptr [0x905010] */
        const double t479 = RX(x[0] * ldd(g + (uint32_t)(0x905010u)));
        /* 447e07 fadd dword ptr [esp + 0x30] */
        const double t480 = RX(t479 + (double)ldf((gp(g, esp) + 0x30)));
        /* 447e0b jmp 0x447e49 */
        { const double n0_ = t480; x[0] = n0_; }
        R24X_LOOPCHK();
        goto L_447e49;
        L_447f0a: COVX(0x447f0a);
        /* 447f0a mov dword ptr [edi + 0x10], 0x2a0 */
        XW32((gp(g, edi) + 0x10), 0x2a0u);
        /* 447f11 pop edi */
        const uint32_t t481 = rd32(gp(g, esp));
        esp += 4;
        edi = t481;
        /* 447f12 pop esi */
        const uint32_t t482 = rd32(gp(g, esp));
        esp += 4;
        esi = t482;
        /* 447f13 pop ebp */
        const uint32_t t483 = rd32(gp(g, esp));
        esp += 4;
        ebp = t483;
        /* 447f14 pop ebx */
        const uint32_t t484 = rd32(gp(g, esp));
        esp += 4;
        ebx = t484;
        /* 447f15 add esp, 0x5c */
        const uint32_t t485 = (uint32_t)(esp + 0x5cu);
        esp = t485;
        /* 447f18 ret  */
        esp += 4;
        goto out;
        L_447ed3: COVX(0x447ed3);
        /* 447ed3 mov dword ptr [edi + 0x10], 0x280 */
        XW32((gp(g, edi) + 0x10), 0x280u);
        /* 447eda pop edi */
        const uint32_t t486 = rd32(gp(g, esp));
        esp += 4;
        edi = t486;
        /* 447edb pop esi */
        const uint32_t t487 = rd32(gp(g, esp));
        esp += 4;
        esi = t487;
        /* 447edc pop ebp */
        const uint32_t t488 = rd32(gp(g, esp));
        esp += 4;
        ebp = t488;
        /* 447edd pop ebx */
        const uint32_t t489 = rd32(gp(g, esp));
        esp += 4;
        ebx = t489;
        /* 447ede add esp, 0x5c */
        const uint32_t t490 = (uint32_t)(esp + 0x5cu);
        esp = t490;
        /* 447ee1 ret  */
        esp += 4;
        goto out;
        L_447eb9: COVX(0x447eb9);
        /* 447eb9 mov dword ptr [edi + 0x10], 0x2c0 */
        XW32((gp(g, edi) + 0x10), 0x2c0u);
        /* 447ec0 pop edi */
        const uint32_t t491 = rd32(gp(g, esp));
        esp += 4;
        edi = t491;
        /* 447ec1 pop esi */
        const uint32_t t492 = rd32(gp(g, esp));
        esp += 4;
        esi = t492;
        /* 447ec2 pop ebp */
        const uint32_t t493 = rd32(gp(g, esp));
        esp += 4;
        ebp = t493;
        /* 447ec3 pop ebx */
        const uint32_t t494 = rd32(gp(g, esp));
        esp += 4;
        ebx = t494;
        /* 447ec4 add esp, 0x5c */
        const uint32_t t495 = (uint32_t)(esp + 0x5cu);
        esp = t495;
        /* 447ec7 ret  */
        esp += 4;
        goto out;
        L_447e8c: COVX(0x447e8c);
        /* 447e8c test eax, eax */
        const uint32_t t496 = (eax & eax);
        /* 447e8e je 0x447eaa */
        if (t496 == 0) {
        fl_z = t496 == 0; fl_s = ((int32_t)t496 < 0);
        goto L_447eaa;
        }
        fl_z = t496 == 0; fl_s = ((int32_t)t496 < 0);
        goto L_447e90;
        L_44804e: COVX(0x44804e);
        /* 44804e fcomp qword ptr [0x904e20] */
        const unsigned t497 = cmpcc(x[0], ldd(g + (uint32_t)(0x904e20u)));
        /* 448054 fnstsw ax */
        ax_sw = swbase | t497 | (((top0 - 0u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 448056 test ah, 0x5 */
        /* 448059 jp 0x448065 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_448065;
        }
        goto L_44805b;
        L_448044: COVX(0x448044);
        /* 448044 fstp st(0) */
        /* 448046 fld dword ptr [0x8ae548] */
        const double t498 = (double)ldf(g + (uint32_t)(0x8ae548u));
        /* 44804c jmp 0x448061 */
        { const double n0_ = t498; x[0] = n0_; }
        goto L_448061;
        L_44836c: COVX(0x44836c);
        /* 44836c fcomp qword ptr [0x904e20] */
        const unsigned t499 = cmpcc(x[0], ldd(g + (uint32_t)(0x904e20u)));
        /* 448372 fnstsw ax */
        ax_sw = swbase | t499 | (((top0 - 0u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 448374 test ah, 0x5 */
        /* 448377 jp 0x448383 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_448383;
        }
        goto L_448379;
        L_448362: COVX(0x448362);
        /* 448362 fstp st(0) */
        /* 448364 fld dword ptr [0x8ae548] */
        const double t500 = (double)ldf(g + (uint32_t)(0x8ae548u));
        /* 44836a jmp 0x44837f */
        { const double n0_ = t500; x[0] = n0_; }
        goto L_44837f;
        L_4489ec: COVX(0x4489ec);
        /* 4489ec dec eax */
        const uint32_t t501 = (uint32_t)(eax - 1u);
        eax = t501;
        /* 4489ed mov dword ptr [edi + 0x8], eax */
        XW32((gp(g, edi) + 0x8), eax);
        fl_z = t501 == 0; fl_s = ((int32_t)t501 < 0);
        goto L_4489f0;
        L_4489e3: COVX(0x4489e3);
        /* 4489e3 mov dword ptr [edi + 0x8], 0x0 */
        XW32((gp(g, edi) + 0x8), 0x0u);
        /* 4489ea jmp 0x4489f0 */
        goto L_4489f0;
        L_449274: COVX(0x449274);
        /* 449274 fstp dword ptr [esi] */
        XSTF(gp(g, esi), (float)x[0]);
        /* 449276 add esi, 0x4 */
        const uint32_t t502 = (uint32_t)(esi + 0x4u);
        esi = t502;
        /* 449279 fld dword ptr [esp + 0x20] */
        const double t503 = (double)ldf((gp(g, esp) + 0x20));
        /* 44927d fstp dword ptr [esi] */
        XSTF(gp(g, esi), (float)t503);
        /* 44927f fxch st(1) */
        { const double n0_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; x[0] = n0_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        fl_z = t502 == 0; fl_s = ((int32_t)t502 < 0);
        goto L_449281;
        L_448fc8: COVX(0x448fc8);
        /* 448fc8 fld dword ptr [0x104ff64] */
        const double t504 = (double)ldf(g + (uint32_t)(0x104ff64u));
        /* 448fce fcomp st(2) */
        const unsigned t505 = cmpcc(t504, x[1]);
        /* 448fd0 fnstsw ax */
        ax_sw = swbase | t505 | (((top0 - 7u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 448fd2 test ah, 0x5 */
        /* 448fd5 jp 0x44926f */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        R24X_LOOPCHK();
        goto L_44926f;
        }
        goto L_448fdb;
        L_448f74: COVX(0x448f74);
        /* 448f74 fld dword ptr [0x1681dd4] */
        const double t506 = (double)ldf(g + (uint32_t)(0x1681dd4u));
        /* 448f7a fcomp st(1) */
        const unsigned t507 = cmpcc(t506, x[0]);
        /* 448f7c fnstsw ax */
        ax_sw = swbase | t507 | (((top0 - 7u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 448f7e test ah, 0x41 */
        /* 448f81 jne 0x448fc8 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        R24X_LOOPCHK();
        goto L_448fc8;
        }
        goto L_448f83;
        L_4493f0: COVX(0x4493f0);
        /* 4493f0 fld dword ptr [esp + 0x38] */
        const double t508 = (double)ldf((gp(g, esp) + 0x38));
        /* 4493f4 fld dword ptr [esp + 0x34] */
        const double t509 = (double)ldf((gp(g, esp) + 0x34));
        /* 4493f8 fld dword ptr [esp + 0x30] */
        const double t510 = (double)ldf((gp(g, esp) + 0x30));
        /* 4493fc fld qword ptr [0x905cc0] */
        const double t511 = ldd(g + (uint32_t)(0x905cc0u));
        /* 449402 fld qword ptr [0x905cb8] */
        const double t512 = ldd(g + (uint32_t)(0x905cb8u));
        { const double n0_ = t512; const double n1_ = t511; const double n2_ = t510; const double n3_ = t509; const double n4_ = t508; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_449408;
        L_449820: COVX(0x449820);
        /* 449820 fld dword ptr [0x8ae548] */
        const double t513 = (double)ldf(g + (uint32_t)(0x8ae548u));
        /* 449826 dec eax */
        const uint32_t t514 = (uint32_t)(eax - 1u);
        eax = t514;
        /* 449827 mov dword ptr [edi + 0x8], eax */
        XW32((gp(g, edi) + 0x8), eax);
        { const double n0_ = t513; x[0] = n0_; }
        fl_z = t514 == 0; fl_s = ((int32_t)t514 < 0);
        goto L_44982a;
        L_449811: COVX(0x449811);
        /* 449811 fld dword ptr [0xb5d144] */
        const double t515 = (double)ldf(g + (uint32_t)(0xb5d144u));
        /* 449817 mov dword ptr [edi + 0x8], 0x0 */
        XW32((gp(g, edi) + 0x8), 0x0u);
        /* 44981e jmp 0x44982a */
        { const double n0_ = t515; x[0] = n0_; }
        goto L_44982a;
        L_449d10: COVX(0x449d10);
        /* 449d10 fld dword ptr [0x8ae548] */
        const double t516 = (double)ldf(g + (uint32_t)(0x8ae548u));
        /* 449d16 dec eax */
        const uint32_t t517 = (uint32_t)(eax - 1u);
        eax = t517;
        /* 449d17 mov dword ptr [edi + 0x8], eax */
        XW32((gp(g, edi) + 0x8), eax);
        { const double n0_ = t516; const double n1_ = x[0]; const double n2_ = x[1]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        fl_z = t517 == 0; fl_s = ((int32_t)t517 < 0);
        goto L_449d1a;
        L_449d01: COVX(0x449d01);
        /* 449d01 fld dword ptr [0xb5d144] */
        const double t518 = (double)ldf(g + (uint32_t)(0xb5d144u));
        /* 449d07 mov dword ptr [edi + 0x8], 0x0 */
        XW32((gp(g, edi) + 0x8), 0x0u);
        /* 449d0e jmp 0x449d1a */
        { const double n0_ = t518; const double n1_ = x[0]; const double n2_ = x[1]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_449d1a;
        L_447cf2: COVX(0x447cf2);
        /* 447cf2 pop edi */
        const uint32_t t519 = rd32(gp(g, esp));
        esp += 4;
        edi = t519;
        /* 447cf3 pop esi */
        const uint32_t t520 = rd32(gp(g, esp));
        esp += 4;
        esi = t520;
        /* 447cf4 pop ebp */
        const uint32_t t521 = rd32(gp(g, esp));
        esp += 4;
        ebp = t521;
        /* 447cf5 pop ebx */
        const uint32_t t522 = rd32(gp(g, esp));
        esp += 4;
        ebx = t522;
        /* 447cf6 add esp, 0x5c */
        const uint32_t t523 = (uint32_t)(esp + 0x5cu);
        esp = t523;
        /* 447cf9 ret  */
        esp += 4;
        goto out;
        L_447e57: COVX(0x447e57);
        /* 447e57 pop edi */
        const uint32_t t524 = rd32(gp(g, esp));
        esp += 4;
        edi = t524;
        /* 447e58 pop esi */
        const uint32_t t525 = rd32(gp(g, esp));
        esp += 4;
        esi = t525;
        /* 447e59 pop ebp */
        const uint32_t t526 = rd32(gp(g, esp));
        esp += 4;
        ebp = t526;
        /* 447e5a pop ebx */
        const uint32_t t527 = rd32(gp(g, esp));
        esp += 4;
        ebx = t527;
        /* 447e5b add esp, 0x5c */
        const uint32_t t528 = (uint32_t)(esp + 0x5cu);
        esp = t528;
        /* 447e5e ret  */
        esp += 4;
        goto out;
        L_447eaa: COVX(0x447eaa);
        /* 447eaa mov dword ptr [edi + 0x10], 0x300 */
        XW32((gp(g, edi) + 0x10), 0x300u);
        /* 447eb1 pop edi */
        const uint32_t t529 = rd32(gp(g, esp));
        esp += 4;
        edi = t529;
        /* 447eb2 pop esi */
        const uint32_t t530 = rd32(gp(g, esp));
        esp += 4;
        esi = t530;
        /* 447eb3 pop ebp */
        const uint32_t t531 = rd32(gp(g, esp));
        esp += 4;
        ebp = t531;
        /* 447eb4 pop ebx */
        const uint32_t t532 = rd32(gp(g, esp));
        esp += 4;
        ebx = t532;
        /* 447eb5 add esp, 0x5c */
        const uint32_t t533 = (uint32_t)(esp + 0x5cu);
        esp = t533;
        /* 447eb8 ret  */
        esp += 4;
        goto out;
        L_447e90: COVX(0x447e90);
        /* 447e90 cmp eax, 0x10000 */
        const uint32_t t534 = eax;
        const uint32_t t535 = 0x10000u;
        /* 447e95 jne 0x4482e5 */
        if (t534 != t535) {
        fl_z = (uint32_t)t534 == (uint32_t)t535; fl_s = ((int32_t)(uint32_t)(t534 - t535) < 0);
        R24X_LOOPCHK();
        goto L_4482e5;
        }
        fl_z = (uint32_t)t534 == (uint32_t)t535; fl_s = ((int32_t)(uint32_t)(t534 - t535) < 0);
        goto L_447e9b;
        L_448065: COVX(0x448065);
        /* 448065 mov ecx, dword ptr [edi + 0x8] */
        ecx = rd32((gp(g, edi) + 0x8));
        /* 448068 add ecx, edx */
        const uint32_t t536 = (uint32_t)(ecx + edx);
        ecx = t536;
        /* 44806a call 0x42aab0 */
        R24X_CHK(0);
        CALL(sub_42aab0, 0x42aab0u, 0x44806fu, 0, 1);
        R24X_L_95: R24X_SEG(95, r24x_xd, 0);
        /* 44806f fmul dword ptr [esp + 0x2c] */
        const double t537 = RX(x[0] * (double)ldf((gp(g, esp) + 0x2c)));
        /* 448073 mov edx, dword ptr [ebp + 0x4] */
        edx = rd32((gp(g, ebp) + 0x4));
        /* 448076 mov ecx, dword ptr [edx] */
        ecx = rd32(gp(g, edx));
        /* 448078 mov eax, dword ptr [ecx] */
        eax = rd32(gp(g, ecx));
        /* 44807a fstp dword ptr [esp + 0x58] */
        XSTF((gp(g, esp) + 0x58), (float)t537);
        /* 44807e cmp al, -0x1 */
        const uint32_t t538 = ((eax >> 0) & 0xFFu);
        const uint32_t t539 = 0xffffffffu;
        /* 448080 je 0x4482e5 */
        if ((uint8_t)t538 == (uint8_t)t539) {
        fl_z = (uint8_t)t538 == (uint8_t)t539; fl_s = ((int8_t)(uint8_t)(t538 - t539) < 0);
        R24X_LOOPCHK();
        goto L_4482e5;
        }
        fl_z = (uint8_t)t538 == (uint8_t)t539; fl_s = ((int8_t)(uint8_t)(t538 - t539) < 0);
        goto L_448086;
        L_44805b: COVX(0x44805b);
        /* 44805b fld dword ptr [0x905558] */
        const double t540 = (double)ldf(g + (uint32_t)(0x905558u));
        { const double n0_ = t540; x[0] = n0_; }
        goto L_448061;
        L_448061: COVX(0x448061);
        /* 448061 fstp dword ptr [esp + 0x2c] */
        XSTF((gp(g, esp) + 0x2c), (float)x[0]);
        R24X_LOOPCHK();
        goto L_448065;
        L_448383: COVX(0x448383);
        /* 448383 mov ecx, dword ptr [edi + 0x8] */
        ecx = rd32((gp(g, edi) + 0x8));
        /* 448386 add ecx, edx */
        const uint32_t t541 = (uint32_t)(ecx + edx);
        ecx = t541;
        /* 448388 call 0x42aab0 */
        R24X_CHK(0);
        CALL(sub_42aab0, 0x42aab0u, 0x44838du, 0, 1);
        R24X_L_96: R24X_SEG(96, r24x_xd, 0);
        /* 44838d fmul dword ptr [esp + 0x2c] */
        const double t542 = RX(x[0] * (double)ldf((gp(g, esp) + 0x2c)));
        /* 448391 mov ecx, dword ptr [ebp + 0x4] */
        ecx = rd32((gp(g, ebp) + 0x4));
        /* 448394 mov edx, dword ptr [ecx] */
        edx = rd32(gp(g, ecx));
        /* 448396 mov eax, dword ptr [edx] */
        eax = rd32(gp(g, edx));
        /* 448398 fstp dword ptr [esp + 0x58] */
        XSTF((gp(g, esp) + 0x58), (float)t542);
        /* 44839c cmp al, -0x1 */
        const uint32_t t543 = ((eax >> 0) & 0xFFu);
        const uint32_t t544 = 0xffffffffu;
        /* 44839e je 0x4482e5 */
        if ((uint8_t)t543 == (uint8_t)t544) {
        fl_z = (uint8_t)t543 == (uint8_t)t544; fl_s = ((int8_t)(uint8_t)(t543 - t544) < 0);
        R24X_LOOPCHK();
        goto L_4482e5;
        }
        fl_z = (uint8_t)t543 == (uint8_t)t544; fl_s = ((int8_t)(uint8_t)(t543 - t544) < 0);
        goto L_4483a4;
        L_448379: COVX(0x448379);
        /* 448379 fld dword ptr [0x905558] */
        const double t545 = (double)ldf(g + (uint32_t)(0x905558u));
        { const double n0_ = t545; x[0] = n0_; }
        goto L_44837f;
        L_44837f: COVX(0x44837f);
        /* 44837f fstp dword ptr [esp + 0x2c] */
        XSTF((gp(g, esp) + 0x2c), (float)x[0]);
        R24X_LOOPCHK();
        goto L_448383;
        L_4489f0: COVX(0x4489f0);
        /* 4489f0 movsx ecx, word ptr [edi + 0x2] */
        ecx = (uint32_t)(int32_t)(int16_t)rd16z((gp(g, edi) + 0x2));
        /* 4489f4 test ecx, ecx */
        const uint32_t t546 = (ecx & ecx);
        /* 4489f6 jle 0x4482e5 */
        if ((int32_t)t546 <= 0) {
        fl_z = t546 == 0; fl_s = ((int32_t)t546 < 0);
        R24X_LOOPCHK();
        goto L_4482e5;
        }
        fl_z = t546 == 0; fl_s = ((int32_t)t546 < 0);
        goto L_4489fc;
        L_449281: COVX(0x449281);
        /* 449281 dec ecx */
        const uint32_t t547 = (uint32_t)(ecx - 1u);
        ecx = t547;
        /* 449282 add esi, 0x10 */
        const uint32_t t548 = (uint32_t)(esi + 0x10u);
        esi = t548;
        /* 449285 test ecx, ecx */
        const uint32_t t549 = (ecx & ecx);
        /* 449287 jg 0x448f28 */
        if ((int32_t)t549 > 0) {
        fl_z = t549 == 0; fl_s = ((int32_t)t549 < 0);
        goto L_448f28;
        }
        fl_z = t549 == 0; fl_s = ((int32_t)t549 < 0);
        goto L_44928d;
        L_448fdb: COVX(0x448fdb);
        /* 448fdb fld dword ptr [0x8af004] */
        const double t550 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 448fe1 fcomp st(1) */
        const unsigned t551 = cmpcc(t550, x[0]);
        /* 448fe3 fnstsw ax */
        ax_sw = swbase | t551 | (((top0 - 7u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 448fe5 test ah, 0x41 */
        /* 448fe8 jne 0x44926f */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        R24X_LOOPCHK();
        goto L_44926f;
        }
        goto L_448fee;
        L_448f83: COVX(0x448f83);
        /* 448f83 fstp st(3) */
        /* 448f85 fxch st(2) */
        /* 448f87 fcom qword ptr [0x904f80] */
        const unsigned t552 = cmpcc(x[0], ldd(g + (uint32_t)(0x904f80u)));
        /* 448f8d fnstsw ax */
        ax_sw = swbase | t552 | (((top0 - 6u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 448f8f test ah, 0x41 */
        /* 448f92 jne 0x448fbe */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n1_ = x[2]; const double n2_ = x[1]; const double n3_ = x[4]; const double n4_ = x[5]; const double n5_ = x[6]; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_448fbe;
        }
        { const double n1_ = x[2]; const double n2_ = x[1]; const double n3_ = x[4]; const double n4_ = x[5]; const double n5_ = x[6]; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_448f94;
        L_449408: COVX(0x449408);
        /* 449408 fld dword ptr [ebx] */
        const double t553 = (double)ldf(gp(g, ebx));
        /* 44940a add ebx, 0x4 */
        const uint32_t t554 = (uint32_t)(ebx + 0x4u);
        ebx = t554;
        /* 44940d fstp dword ptr [esp + 0x50] */
        XSTF((gp(g, esp) + 0x50), (float)t553);
        /* 449411 add ebx, 0x4 */
        const uint32_t t555 = (uint32_t)(ebx + 0x4u);
        ebx = t555;
        /* 449414 fld dword ptr [ebx - 0x4] */
        const double t556 = (double)ldf((gp(g, ebx) - 0x4));
        /* 449417 add ebx, 0x10 */
        const uint32_t t557 = (uint32_t)(ebx + 0x10u);
        ebx = t557;
        /* 44941a fstp dword ptr [esp + 0x58] */
        XSTF((gp(g, esp) + 0x58), (float)t556);
        /* 44941e fld dword ptr [ebx - 0x10] */
        const double t558 = (double)ldf((gp(g, ebx) - 0x10));
        /* 449421 fstp dword ptr [esp + 0x24] */
        XSTF((gp(g, esp) + 0x24), (float)t558);
        /* 449425 fld dword ptr [esp + 0x58] */
        const double t559 = (double)ldf((gp(g, esp) + 0x58));
        /* 449429 fcom qword ptr [0x905230] */
        const unsigned t560 = cmpcc(t559, ldd(g + (uint32_t)(0x905230u)));
        /* 44942f fnstsw ax */
        ax_sw = swbase | t560 | (((top0 - 6u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 449431 fld dword ptr [esp + 0x50] */
        const double t561 = (double)ldf((gp(g, esp) + 0x50));
        /* 449435 test ah, 0x5 */
        /* 449438 jp 0x4495d0 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = t561; const double n1_ = t559; const double n2_ = x[0]; const double n3_ = x[1]; const double n4_ = x[2]; const double n5_ = x[3]; const double n6_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; x[6] = n6_; }
        goto L_4495d0;
        }
        { const double n0_ = t561; const double n1_ = t559; const double n2_ = x[0]; const double n3_ = x[1]; const double n4_ = x[2]; const double n5_ = x[3]; const double n6_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; x[6] = n6_; }
        goto L_44943e;
        L_44982a: COVX(0x44982a);
        /* 44982a movsx ecx, word ptr [edi + 0x2] */
        ecx = (uint32_t)(int32_t)(int16_t)rd16z((gp(g, edi) + 0x2));
        /* 44982e fstp dword ptr [esp + 0x24] */
        XSTF((gp(g, esp) + 0x24), (float)x[0]);
        /* 449832 test ecx, ecx */
        const uint32_t t562 = (ecx & ecx);
        /* 449834 jle 0x4482e5 */
        if ((int32_t)t562 <= 0) {
        fl_z = t562 == 0; fl_s = ((int32_t)t562 < 0);
        R24X_LOOPCHK();
        goto L_4482e5;
        }
        fl_z = t562 == 0; fl_s = ((int32_t)t562 < 0);
        goto L_44983a;
        L_449d1a: COVX(0x449d1a);
        /* 449d1a movsx ecx, word ptr [edi + 0x2] */
        ecx = (uint32_t)(int32_t)(int16_t)rd16z((gp(g, edi) + 0x2));
        /* 449d1e fstp dword ptr [esp + 0x38] */
        XSTF((gp(g, esp) + 0x38), (float)x[0]);
        /* 449d22 test ecx, ecx */
        const uint32_t t563 = (ecx & ecx);
        /* 449d24 jle 0x4482e1 */
        if ((int32_t)t563 <= 0) {
        { const double n0_ = x[1]; const double n1_ = x[2]; x[0] = n0_; x[1] = n1_; }
        fl_z = t563 == 0; fl_s = ((int32_t)t563 < 0);
        goto L_4482e1;
        }
        { const double n0_ = x[1]; const double n1_ = x[2]; x[0] = n0_; x[1] = n1_; }
        fl_z = t563 == 0; fl_s = ((int32_t)t563 < 0);
        goto L_449d2a;
        L_447e9b: COVX(0x447e9b);
        /* 447e9b mov dword ptr [edi + 0x10], 0x220 */
        XW32((gp(g, edi) + 0x10), 0x220u);
        /* 447ea2 pop edi */
        const uint32_t t564 = rd32(gp(g, esp));
        esp += 4;
        edi = t564;
        /* 447ea3 pop esi */
        const uint32_t t565 = rd32(gp(g, esp));
        esp += 4;
        esi = t565;
        /* 447ea4 pop ebp */
        const uint32_t t566 = rd32(gp(g, esp));
        esp += 4;
        ebp = t566;
        /* 447ea5 pop ebx */
        const uint32_t t567 = rd32(gp(g, esp));
        esp += 4;
        ebx = t567;
        /* 447ea6 add esp, 0x5c */
        const uint32_t t568 = (uint32_t)(esp + 0x5cu);
        esp = t568;
        /* 447ea9 ret  */
        esp += 4;
        goto out;
        L_448086: COVX(0x448086);
        /* 448086 fld qword ptr [0x904e60] */
        const double t569 = ldd(g + (uint32_t)(0x904e60u));
        /* 44808c fld dword ptr [esp + 0x58] */
        const double t570 = (double)ldf((gp(g, esp) + 0x58));
        /* 448090 fld qword ptr [0x905030] */
        const double t571 = ldd(g + (uint32_t)(0x905030u));
        { const double n0_ = t571; const double n1_ = t570; const double n2_ = t569; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_448096;
        L_4483a4: COVX(0x4483a4);
        /* 4483a4 fld qword ptr [0x904e98] */
        const double t572 = ldd(g + (uint32_t)(0x904e98u));
        /* 4483aa mov edi, dword ptr [esp + 0x2c] */
        edi = rd32((gp(g, esp) + 0x2c));
        /* 4483ae fld qword ptr [0x904e60] */
        const double t573 = ldd(g + (uint32_t)(0x904e60u));
        /* 4483b4 fld dword ptr [esp + 0x58] */
        const double t574 = (double)ldf((gp(g, esp) + 0x58));
        { const double n0_ = t574; const double n1_ = t573; const double n2_ = t572; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_4483b8;
        L_4489fc: COVX(0x4489fc);
        /* 4489fc fld dword ptr [esp + 0x38] */
        const double t575 = (double)ldf((gp(g, esp) + 0x38));
        /* 448a00 fld dword ptr [esp + 0x34] */
        const double t576 = (double)ldf((gp(g, esp) + 0x34));
        /* 448a04 fld dword ptr [esp + 0x30] */
        const double t577 = (double)ldf((gp(g, esp) + 0x30));
        /* 448a08 fld dword ptr [esp + 0x50] */
        const double t578 = (double)ldf((gp(g, esp) + 0x50));
        /* 448a0c fld qword ptr [0x905748] */
        const double t579 = ldd(g + (uint32_t)(0x905748u));
        { const double n0_ = t579; const double n1_ = t578; const double n2_ = t577; const double n3_ = t576; const double n4_ = t575; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_448a12;
        L_448f28: COVX(0x448f28);
        /* 448f28 fxch st(1) */
        { const double n0_ = x[1]; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        R24X_LOOPCHK();
        goto L_448f2a;
        L_44928d: COVX(0x44928d);
        /* 44928d fstp st(1) */
        /* 44928f fstp st(3) */
        /* 449291 fstp st(1) */
        /* 449293 fstp st(0) */
        /* 449295 fstp st(0) */
        /* 449297 pop edi */
        const uint32_t t580 = rd32(gp(g, esp));
        esp += 4;
        edi = t580;
        /* 449298 pop esi */
        const uint32_t t581 = rd32(gp(g, esp));
        esp += 4;
        esi = t581;
        /* 449299 pop ebp */
        const uint32_t t582 = rd32(gp(g, esp));
        esp += 4;
        ebp = t582;
        /* 44929a pop ebx */
        const uint32_t t583 = rd32(gp(g, esp));
        esp += 4;
        ebx = t583;
        /* 44929b add esp, 0x5c */
        const uint32_t t584 = (uint32_t)(esp + 0x5cu);
        esp = t584;
        /* 44929e ret  */
        esp += 4;
        goto out;
        L_448fee: COVX(0x448fee);
        /* 448fee fld dword ptr [0xc773ac] */
        const double t585 = (double)ldf(g + (uint32_t)(0xc773acu));
        /* 448ff4 fcomp st(1) */
        const unsigned t586 = cmpcc(t585, x[0]);
        /* 448ff6 fnstsw ax */
        ax_sw = swbase | t586 | (((top0 - 7u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 448ff8 test ah, 0x5 */
        /* 448ffb jp 0x44926f */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        R24X_LOOPCHK();
        goto L_44926f;
        }
        goto L_449001;
        L_448fbe: COVX(0x448fbe);
        /* 448fbe fld qword ptr [0x905b70] */
        const double t587 = ldd(g + (uint32_t)(0x905b70u));
        /* 448fc4 fxch st(3) */
        /* 448fc6 fxch st(1) */
        { const double n1_ = x[2]; const double n2_ = x[1]; const double n3_ = t587; const double n4_ = x[3]; const double n5_ = x[4]; const double n6_ = x[5]; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; x[6] = n6_; }
        R24X_LOOPCHK();
        goto L_448fc8;
        L_448f94: COVX(0x448f94);
        /* 448f94 fld dword ptr [0x905d08] */
        const double t588 = (double)ldf(g + (uint32_t)(0x905d08u));
        /* 448f9a fld dword ptr [esp + 0x20] */
        const double t589 = (double)ldf((gp(g, esp) + 0x20));
        /* 448f9e fcom st(1) */
        const unsigned t590 = cmpcc(t589, t588);
        /* 448fa0 fnstsw ax */
        ax_sw = swbase | t590 | (((top0 - 8u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 448fa2 fstp st(1) */
        /* 448fa4 test ah, 0x5 */
        /* 448fa7 jnp 0x44906b */
        if (par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = t589; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; const double n5_ = x[4]; const double n6_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; x[6] = n6_; }
        goto L_44906b;
        }
        { const double n0_ = t589; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; const double n5_ = x[4]; const double n6_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; x[6] = n6_; }
        goto L_448fad;
        L_4495d0: COVX(0x4495d0);
        /* 4495d0 fxch st(1) */
        /* 4495d2 fcom st(2) */
        const unsigned t591 = cmpcc(x[1], x[2]);
        /* 4495d4 fnstsw ax */
        ax_sw = swbase | t591 | (((top0 - 7u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4495d6 test ah, 0x5 */
        /* 4495d9 jp 0x449693 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = x[1]; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        goto L_449693;
        }
        { const double n0_ = x[1]; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        goto L_4495df;
        L_44943e: COVX(0x44943e);
        /* 44943e fld dword ptr [0xc773ac] */
        const double t592 = (double)ldf(g + (uint32_t)(0xc773acu));
        /* 449444 fcomp st(2) */
        const unsigned t593 = cmpcc(t592, x[1]);
        /* 449446 fnstsw ax */
        ax_sw = swbase | t593 | (((top0 - 7u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 449448 test ah, 0x5 */
        /* 44944b jp 0x4495d0 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        R24X_LOOPCHK();
        goto L_4495d0;
        }
        goto L_449451;
        L_44983a: COVX(0x44983a);
        /* 44983a fld dword ptr [esp + 0x24] */
        const double t594 = (double)ldf((gp(g, esp) + 0x24));
        /* 44983e fld1  */
        /* 449840 fsubrp st(1), st */
        const double t595 = RX(1.0 - t594);
        /* 449842 fstp qword ptr [esp + 0x58] */
        XSTD((gp(g, esp) + 0x58), t595);
        /* 449846 fld dword ptr [esp + 0x34] */
        const double t596 = (double)ldf((gp(g, esp) + 0x34));
        /* 44984a fld dword ptr [esp + 0x30] */
        const double t597 = (double)ldf((gp(g, esp) + 0x30));
        /* 44984e fld dword ptr [esp + 0x44] */
        const double t598 = (double)ldf((gp(g, esp) + 0x44));
        /* 449852 fld dword ptr [esp + 0x28] */
        const double t599 = (double)ldf((gp(g, esp) + 0x28));
        /* 449856 fld dword ptr [esp + 0x50] */
        const double t600 = (double)ldf((gp(g, esp) + 0x50));
        /* 44985a jmp 0x449862 */
        { const double n0_ = t600; const double n1_ = t599; const double n2_ = t598; const double n3_ = t597; const double n4_ = t596; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_449862;
        L_4482e1: COVX(0x4482e1);
        /* 4482e1 fstp st(0) */
        /* 4482e3 fstp st(0) */
        R24X_LOOPCHK();
        goto L_4482e5;
        L_449d2a: COVX(0x449d2a);
        /* 449d2a fld dword ptr [esp + 0x38] */
        const double t601 = (double)ldf((gp(g, esp) + 0x38));
        /* 449d2e fld st(0) */
        /* 449d30 fld1  */
        /* 449d32 fsubrp st(1), st */
        const double t602 = RX(1.0 - t601);
        /* 449d34 fst qword ptr [esp + 0x60] */
        XSTD((gp(g, esp) + 0x60), t602);
        /* 449d38 fld dword ptr [esp + 0x1c] */
        const double t603 = (double)ldf((gp(g, esp) + 0x1c));
        /* 449d3c fld dword ptr [esp + 0x18] */
        const double t604 = (double)ldf((gp(g, esp) + 0x18));
        /* 449d40 jmp 0x449d52 */
        { const double n0_ = t604; const double n1_ = t603; const double n2_ = t602; const double n3_ = t601; const double n4_ = x[0]; const double n5_ = x[1]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_449d52;
        L_448096: COVX(0x448096);
        /* 448096 movzx edx, ax */
        edx = (eax & 0xFFFFu);
        /* 448099 shr eax, 0x10 */
        const uint32_t t605 = (uint32_t)(eax >> 16);
        eax = t605;
        /* 44809c add ecx, 0x4 */
        const uint32_t t606 = (uint32_t)(ecx + 0x4u);
        ecx = t606;
        /* 44809f mov ebp, eax */
        ebp = eax;
        /* 4480a1 mov eax, dword ptr [ecx] */
        eax = rd32(gp(g, ecx));
        /* 4480a3 and edx, 0xffff7fff */
        const uint32_t t607 = (uint32_t)(edx & 0xffff7fffu);
        edx = t607;
        /* 4480a9 and edx, 0xff */
        const uint32_t t608 = (uint32_t)(edx & 0xffu);
        edx = t608;
        /* 4480af add ecx, 0x4 */
        const uint32_t t609 = (uint32_t)(ecx + 0x4u);
        ecx = t609;
        /* 4480b2 shr eax, 0x10 */
        const uint32_t t610 = (uint32_t)(eax >> 16);
        eax = t610;
        /* 4480b5 cmp edx, 0x29 */
        const uint32_t t611 = edx;
        const uint32_t t612 = 0x29u;
        /* 4480b8 jne 0x4480c4 */
        if (t611 != t612) {
        fl_z = (uint32_t)t611 == (uint32_t)t612; fl_s = ((int32_t)(uint32_t)(t611 - t612) < 0);
        goto L_4480c4;
        }
        fl_z = (uint32_t)t611 == (uint32_t)t612; fl_s = ((int32_t)(uint32_t)(t611 - t612) < 0);
        goto L_4480ba;
        L_4483b8: COVX(0x4483b8);
        /* 4483b8 movzx ecx, ax */
        ecx = (eax & 0xFFFFu);
        /* 4483bb shr eax, 0x10 */
        const uint32_t t613 = (uint32_t)(eax >> 16);
        eax = t613;
        /* 4483be add edx, 0x4 */
        const uint32_t t614 = (uint32_t)(edx + 0x4u);
        edx = t614;
        /* 4483c1 mov dword ptr [esp + 0x50], eax */
        XW32((gp(g, esp) + 0x50), eax);
        /* 4483c5 mov eax, dword ptr [edx] */
        eax = rd32(gp(g, edx));
        /* 4483c7 and ecx, 0xffff7fff */
        const uint32_t t615 = (uint32_t)(ecx & 0xffff7fffu);
        ecx = t615;
        /* 4483cd and ecx, 0xff */
        const uint32_t t616 = (uint32_t)(ecx & 0xffu);
        ecx = t616;
        /* 4483d3 add edx, 0x4 */
        const uint32_t t617 = (uint32_t)(edx + 0x4u);
        edx = t617;
        /* 4483d6 shr eax, 0x10 */
        const uint32_t t618 = (uint32_t)(eax >> 16);
        eax = t618;
        /* 4483d9 cmp ecx, 0x29 */
        const uint32_t t619 = ecx;
        const uint32_t t620 = 0x29u;
        /* 4483dc jne 0x4483e3 */
        if (t619 != t620) {
        fl_z = (uint32_t)t619 == (uint32_t)t620; fl_s = ((int32_t)(uint32_t)(t619 - t620) < 0);
        goto L_4483e3;
        }
        fl_z = (uint32_t)t619 == (uint32_t)t620; fl_s = ((int32_t)(uint32_t)(t619 - t620) < 0);
        goto L_4483de;
        L_448a12: COVX(0x448a12);
        /* 448a12 fld dword ptr [ebx] */
        const double t621 = (double)ldf(gp(g, ebx));
        /* 448a14 add ebx, 0x4 */
        const uint32_t t622 = (uint32_t)(ebx + 0x4u);
        ebx = t622;
        /* 448a17 fstp dword ptr [esp + 0x14] */
        XSTF((gp(g, esp) + 0x14), (float)t621);
        /* 448a1b add ebx, 0x4 */
        const uint32_t t623 = (uint32_t)(ebx + 0x4u);
        ebx = t623;
        /* 448a1e fld dword ptr [ebx - 0x4] */
        const double t624 = (double)ldf((gp(g, ebx) - 0x4));
        /* 448a21 add ebx, 0x10 */
        const uint32_t t625 = (uint32_t)(ebx + 0x10u);
        ebx = t625;
        /* 448a24 fstp dword ptr [esp + 0x18] */
        XSTF((gp(g, esp) + 0x18), (float)t624);
        /* 448a28 fld dword ptr [ebx - 0x10] */
        const double t626 = (double)ldf((gp(g, ebx) - 0x10));
        /* 448a2b fstp dword ptr [esp + 0x24] */
        XSTF((gp(g, esp) + 0x24), (float)t626);
        /* 448a2f fld dword ptr [0xb5d210] */
        const double t627 = (double)ldf(g + (uint32_t)(0xb5d210u));
        /* 448a35 fld dword ptr [esp + 0x18] */
        const double t628 = (double)ldf((gp(g, esp) + 0x18));
        /* 448a39 fcom st(1) */
        const unsigned t629 = cmpcc(t628, t627);
        /* 448a3b fnstsw ax */
        ax_sw = swbase | t629 | (((top0 - 7u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 448a3d fstp st(1) */
        /* 448a3f fld dword ptr [esp + 0x14] */
        const double t630 = (double)ldf((gp(g, esp) + 0x14));
        /* 448a43 test ah, 0x5 */
        /* 448a46 jp 0x448d32 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = t630; const double n1_ = t628; const double n2_ = x[0]; const double n3_ = x[1]; const double n4_ = x[2]; const double n5_ = x[3]; const double n6_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; x[6] = n6_; }
        goto L_448d32;
        }
        { const double n0_ = t630; const double n1_ = t628; const double n2_ = x[0]; const double n3_ = x[1]; const double n4_ = x[2]; const double n5_ = x[3]; const double n6_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; x[6] = n6_; }
        goto L_448a4c;
        L_449001: COVX(0x449001);
        /* 449001 fld dword ptr [0x1286dd4] */
        const double t631 = (double)ldf(g + (uint32_t)(0x1286dd4u));
        /* 449007 fcomp st(2) */
        const unsigned t632 = cmpcc(t631, x[1]);
        /* 449009 fnstsw ax */
        ax_sw = swbase | t632 | (((top0 - 7u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 44900b test ah, 0x5 */
        /* 44900e jp 0x4491b2 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_4491b2;
        }
        goto L_449014;
        L_44906b: COVX(0x44906b);
        /* 44906b fstp st(0) */
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; const double n5_ = x[6]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_44906d;
        L_448fad: COVX(0x448fad);
        /* 448fad fcomp dword ptr [0xb18f54] */
        const unsigned t633 = cmpcc(x[0], (double)ldf(g + (uint32_t)(0xb18f54u)));
        /* 448fb3 fnstsw ax */
        ax_sw = swbase | t633 | (((top0 - 6u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 448fb5 test ah, 0x41 */
        /* 448fb8 je 0x44906d */
        if (((ax_sw >> 8) & 0x41u) == 0) {
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; const double n5_ = x[6]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_44906d;
        }
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; const double n5_ = x[6]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        R24X_LOOPCHK();
        goto L_448fbe;
        L_449693: COVX(0x449693);
        /* 449693 fxch st(1) */
        /* 449695 add esi, 0x4 */
        const uint32_t t634 = (uint32_t)(esi + 0x4u);
        esi = t634;
        /* 449698 fstp dword ptr [esi - 0x4] */
        XSTF((gp(g, esi) - 0x4), (float)x[1]);
        /* 44969b add esi, 0x4 */
        const uint32_t t635 = (uint32_t)(esi + 0x4u);
        esi = t635;
        /* 44969e fstp dword ptr [esi - 0x4] */
        XSTF((gp(g, esi) - 0x4), (float)x[0]);
        { const double n0_ = x[2]; const double n1_ = x[3]; const double n2_ = x[4]; const double n3_ = x[5]; const double n4_ = x[6]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        fl_z = t635 == 0; fl_s = ((int32_t)t635 < 0);
        goto L_4496a1;
        L_4495df: COVX(0x4495df);
        /* 4495df fld dword ptr [0xc773ac] */
        const double t636 = (double)ldf(g + (uint32_t)(0xc773acu));
        /* 4495e5 fcomp st(1) */
        const unsigned t637 = cmpcc(t636, x[0]);
        /* 4495e7 fnstsw ax */
        ax_sw = swbase | t637 | (((top0 - 7u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4495e9 test ah, 0x5 */
        /* 4495ec jp 0x449693 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        R24X_LOOPCHK();
        goto L_449693;
        }
        goto L_4495f2;
        L_449451: COVX(0x449451);
        /* 449451 fld dword ptr [0x12848d4] */
        const double t638 = (double)ldf(g + (uint32_t)(0x12848d4u));
        /* 449457 fcomp st(1) */
        const unsigned t639 = cmpcc(t638, x[0]);
        /* 449459 fnstsw ax */
        ax_sw = swbase | t639 | (((top0 - 7u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 44945b test ah, 0x41 */
        /* 44945e jne 0x4495d0 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        R24X_LOOPCHK();
        goto L_4495d0;
        }
        goto L_449464;
        L_449862: COVX(0x449862);
        /* 449862 fld dword ptr [ebx] */
        const double t640 = (double)ldf(gp(g, ebx));
        /* 449864 add ebx, 0x4 */
        const uint32_t t641 = (uint32_t)(ebx + 0x4u);
        ebx = t641;
        /* 449867 fstp dword ptr [esp + 0x18] */
        XSTF((gp(g, esp) + 0x18), (float)t640);
        /* 44986b add ebx, 0x4 */
        const uint32_t t642 = (uint32_t)(ebx + 0x4u);
        ebx = t642;
        /* 44986e fld dword ptr [ebx - 0x4] */
        const double t643 = (double)ldf((gp(g, ebx) - 0x4));
        /* 449871 add ebx, 0x10 */
        const uint32_t t644 = (uint32_t)(ebx + 0x10u);
        ebx = t644;
        /* 449874 fstp dword ptr [esp + 0x14] */
        XSTF((gp(g, esp) + 0x14), (float)t643);
        /* 449878 fld dword ptr [ebx - 0x10] */
        const double t645 = (double)ldf((gp(g, ebx) - 0x10));
        /* 44987b fstp dword ptr [esp + 0x34] */
        XSTF((gp(g, esp) + 0x34), (float)t645);
        /* 44987f fld dword ptr [0xb087cc] */
        const double t646 = (double)ldf(g + (uint32_t)(0xb087ccu));
        /* 449885 fld dword ptr [esp + 0x18] */
        const double t647 = (double)ldf((gp(g, esp) + 0x18));
        /* 449889 fcom st(1) */
        const unsigned t648 = cmpcc(t647, t646);
        /* 44988b fnstsw ax */
        ax_sw = swbase | t648 | (((top0 - 7u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 44988d fld dword ptr [esp + 0x34] */
        const double t649 = (double)ldf((gp(g, esp) + 0x34));
        /* 449891 test ah, 0x5 */
        /* 449894 jp 0x4499fe */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = t649; const double n1_ = t647; const double n2_ = t646; const double n3_ = x[0]; const double n4_ = x[1]; const double n5_ = x[2]; const double n6_ = x[3]; const double n7_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; x[6] = n6_; x[7] = n7_; }
        goto L_4499fe;
        }
        { const double n0_ = t649; const double n1_ = t647; const double n2_ = t646; const double n3_ = x[0]; const double n4_ = x[1]; const double n5_ = x[2]; const double n6_ = x[3]; const double n7_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; x[6] = n6_; x[7] = n7_; }
        goto L_44989a;
        L_449d52: COVX(0x449d52);
        /* 449d52 fld dword ptr [ebx] */
        const double t650 = (double)ldf(gp(g, ebx));
        /* 449d54 add ebx, 0x4 */
        const uint32_t t651 = (uint32_t)(ebx + 0x4u);
        ebx = t651;
        /* 449d57 fstp dword ptr [esp + 0x14] */
        XSTF((gp(g, esp) + 0x14), (float)t650);
        /* 449d5b add ebx, 0x4 */
        const uint32_t t652 = (uint32_t)(ebx + 0x4u);
        ebx = t652;
        /* 449d5e fld dword ptr [ebx - 0x4] */
        const double t653 = (double)ldf((gp(g, ebx) - 0x4));
        /* 449d61 add ebx, 0x10 */
        const uint32_t t654 = (uint32_t)(ebx + 0x10u);
        ebx = t654;
        /* 449d64 fstp dword ptr [esp + 0x18] */
        XSTF((gp(g, esp) + 0x18), (float)t653);
        /* 449d68 fld dword ptr [ebx - 0x10] */
        const double t655 = (double)ldf((gp(g, ebx) - 0x10));
        /* 449d6b fstp dword ptr [esp + 0x1c] */
        XSTF((gp(g, esp) + 0x1c), (float)t655);
        /* 449d6f fld dword ptr [0x9055d0] */
        const double t656 = (double)ldf(g + (uint32_t)(0x9055d0u));
        /* 449d75 fld dword ptr [esp + 0x1c] */
        const double t657 = (double)ldf((gp(g, esp) + 0x1c));
        /* 449d79 fcom st(1) */
        const unsigned t658 = cmpcc(t657, t656);
        /* 449d7b fnstsw ax */
        ax_sw = swbase | t658 | (((top0 - 8u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 449d7d fstp st(1) */
        /* 449d7f test ah, 0x5 */
        /* 449d82 jnp 0x449f75 */
        if (par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = t657; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; const double n5_ = x[4]; const double n6_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; x[6] = n6_; }
        goto L_449f75;
        }
        { const double n0_ = t657; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; const double n5_ = x[4]; const double n6_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; x[6] = n6_; }
        goto L_449d88;
        L_4480c4: COVX(0x4480c4);
        /* 4480c4 cmp edx, 0x2c */
        const uint32_t t659 = edx;
        const uint32_t t660 = 0x2cu;
        /* 4480c7 jne 0x4480d3 */
        if (t659 != t660) {
        fl_z = (uint32_t)t659 == (uint32_t)t660; fl_s = ((int32_t)(uint32_t)(t659 - t660) < 0);
        goto L_4480d3;
        }
        fl_z = (uint32_t)t659 == (uint32_t)t660; fl_s = ((int32_t)(uint32_t)(t659 - t660) < 0);
        goto L_4480c9;
        L_4480ba: COVX(0x4480ba);
        /* 4480ba mov dword ptr [esp + 0x34], 0x6 */
        XW32((gp(g, esp) + 0x34), 0x6u);
        /* 4480c2 jmp 0x4480e0 */
        goto L_4480e0;
        L_4483e3: COVX(0x4483e3);
        /* 4483e3 cmp ecx, 0x2c */
        const uint32_t t661 = ecx;
        const uint32_t t662 = 0x2cu;
        /* 4483e6 jne 0x4483ed */
        if (t661 != t662) {
        fl_z = (uint32_t)t661 == (uint32_t)t662; fl_s = ((int32_t)(uint32_t)(t661 - t662) < 0);
        goto L_4483ed;
        }
        fl_z = (uint32_t)t661 == (uint32_t)t662; fl_s = ((int32_t)(uint32_t)(t661 - t662) < 0);
        goto L_4483e8;
        L_4483de: COVX(0x4483de);
        /* 4483de lea edi, [ecx - 0x23] */
        edi = (uint32_t)(ecx + 0xffffffddu);
        /* 4483e1 jmp 0x4483f7 */
        goto L_4483f7;
        L_448d32: COVX(0x448d32);
        /* 448d32 fstp st(2) */
        { const double n0_ = x[1]; const double n1_ = x[0]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; const double n5_ = x[6]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_448d34;
        L_448a4c: COVX(0x448a4c);
        /* 448a4c fld dword ptr [0xb087cc] */
        const double t663 = (double)ldf(g + (uint32_t)(0xb087ccu));
        /* 448a52 fcomp st(2) */
        const unsigned t664 = cmpcc(t663, x[1]);
        /* 448a54 fnstsw ax */
        ax_sw = swbase | t664 | (((top0 - 7u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 448a56 test ah, 0x5 */
        /* 448a59 jp 0x448d32 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        R24X_LOOPCHK();
        goto L_448d32;
        }
        goto L_448a5f;
        L_4491b2: COVX(0x4491b2);
        /* 4491b2 fld dword ptr [0x165e030] */
        const double t665 = (double)ldf(g + (uint32_t)(0x165e030u));
        /* 4491b8 fcomp st(2) */
        const unsigned t666 = cmpcc(t665, x[1]);
        /* 4491ba fnstsw ax */
        ax_sw = swbase | t666 | (((top0 - 7u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4491bc test ah, 0x5 */
        /* 4491bf jp 0x4491f3 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_4491f3;
        }
        goto L_4491c1;
        L_449014: COVX(0x449014);
        /* 449014 fstp st(3) */
        /* 449016 fsub qword ptr [0x904dd8] */
        const double t667 = RX(x[1] - ldd(g + (uint32_t)(0x904dd8u)));
        /* 44901c fld dword ptr [esp + 0x44] */
        const double t668 = (double)ldf((gp(g, esp) + 0x44));
        /* 449020 fmul st, st(1) */
        const double t669 = RX(t668 * t667);
        /* 449022 fsubp st(3), st */
        const double t670 = RX(x[0] - t669);
        /* 449024 fld dword ptr [esp + 0x2c] */
        const double t671 = (double)ldf((gp(g, esp) + 0x2c));
        /* 449028 fmul qword ptr [0x904e98] */
        const double t672 = RX(t671 * ldd(g + (uint32_t)(0x904e98u)));
        /* 44902e fsubp st(3), st */
        const double t673 = RX(t670 - t672);
        /* 449030 fld st(3) */
        /* 449032 fld qword ptr [0x905b70] */
        const double t674 = ldd(g + (uint32_t)(0x905b70u));
        /* 449038 fmul st(1), st */
        const double t675 = RX(x[4] * t674);
        /* 44903a fxch st(4) */
        /* 44903c fsubrp st(1), st */
        const double t676 = RX(t673 - t675);
        /* 44903e fld st(6) */
        /* 449040 fmul st, st(3) */
        const double t677 = RX(x[6] * x[2]);
        /* 449042 fsubp st(1), st */
        const double t678 = RX(t676 - t677);
        /* 449044 fstp dword ptr [esp + 0x18] */
        XSTF((gp(g, esp) + 0x18), (float)t678);
        /* 449048 fmul dword ptr [esp + 0x40] */
        const double t679 = RX(t667 * (double)ldf((gp(g, esp) + 0x40)));
        /* 44904c fld dword ptr [esp + 0x28] */
        const double t680 = (double)ldf((gp(g, esp) + 0x28));
        /* 449050 fmul qword ptr [0x904e98] */
        const double t681 = RX(t680 * ldd(g + (uint32_t)(0x904e98u)));
        /* 449056 faddp st(1), st */
        const double t682 = RX(t679 + t681);
        /* 449058 fld dword ptr [esp + 0x24] */
        const double t683 = (double)ldf((gp(g, esp) + 0x24));
        /* 44905c fmul st, st(3) */
        const double t684 = RX(t683 * t674);
        /* 44905e faddp st(1), st */
        const double t685 = RX(t682 + t684);
        /* 449060 fld st(4) */
        /* 449062 fmul st, st(2) */
        const double t686 = RX(x[5] * x[2]);
        /* 449064 faddp st(1), st */
        const double t687 = RX(t685 + t686);
        /* 449066 jmp 0x449238 */
        { const double n0_ = t687; const double n1_ = x[2]; const double n2_ = t674; const double n3_ = x[4]; const double n4_ = x[5]; const double n5_ = x[6]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_449238;
        L_44906d: COVX(0x44906d);
        /* 44906d fld dword ptr [0x8af004] */
        const double t688 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 449073 fcomp st(3) */
        const unsigned t689 = cmpcc(t688, x[2]);
        /* 449075 fnstsw ax */
        ax_sw = swbase | t689 | (((top0 - 6u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 449077 test ah, 0x5 */
        /* 44907a jp 0x4490db */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_4490db;
        }
        goto L_44907c;
        L_4496a1: COVX(0x4496a1);
        /* 4496a1 fld dword ptr [esp + 0x24] */
        const double t690 = (double)ldf((gp(g, esp) + 0x24));
        /* 4496a5 dec ecx */
        const uint32_t t691 = (uint32_t)(ecx - 1u);
        ecx = t691;
        /* 4496a6 fstp dword ptr [esi] */
        XSTF(gp(g, esi), (float)t690);
        /* 4496a8 add esi, 0x10 */
        const uint32_t t692 = (uint32_t)(esi + 0x10u);
        esi = t692;
        /* 4496ab test ecx, ecx */
        const uint32_t t693 = (ecx & ecx);
        /* 4496ad jg 0x449408 */
        if ((int32_t)t693 > 0) {
        fl_z = t693 == 0; fl_s = ((int32_t)t693 < 0);
        R24X_LOOPCHK();
        goto L_449408;
        }
        fl_z = t693 == 0; fl_s = ((int32_t)t693 < 0);
        goto L_4496b3;
        L_4495f2: COVX(0x4495f2);
        /* 4495f2 fld dword ptr [0x905ca0] */
        const double t694 = (double)ldf(g + (uint32_t)(0x905ca0u));
        /* 4495f8 fcomp st(1) */
        const unsigned t695 = cmpcc(t694, x[0]);
        /* 4495fa fnstsw ax */
        ax_sw = swbase | t695 | (((top0 - 7u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4495fc test ah, 0x41 */
        /* 4495ff jne 0x449641 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        goto L_449641;
        }
        goto L_449601;
        L_449464: COVX(0x449464);
        /* 449464 fld dword ptr [0x104ff64] */
        const double t696 = (double)ldf(g + (uint32_t)(0x104ff64u));
        /* 44946a fcomp st(1) */
        const unsigned t697 = cmpcc(t696, x[0]);
        /* 44946c fnstsw ax */
        ax_sw = swbase | t697 | (((top0 - 7u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 44946e test ah, 0x5 */
        /* 449471 jp 0x4495d0 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        R24X_LOOPCHK();
        goto L_4495d0;
        }
        goto L_449477;
        L_4499fe: COVX(0x4499fe);
        /* 4499fe fstp st(2) */
        { const double n0_ = x[1]; const double n1_ = x[0]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; const double n5_ = x[6]; const double n6_ = x[7]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; x[6] = n6_; }
        goto L_449a00;
        L_44989a: COVX(0x44989a);
        /* 44989a fcom st(2) */
        const unsigned t698 = cmpcc(x[0], x[2]);
        /* 44989c fnstsw ax */
        ax_sw = swbase | t698 | (((top0 - 8u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 44989e fstp st(2) */
        /* 4498a0 test ah, 0x5 */
        /* 4498a3 jnp 0x4498b4 */
        if (par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = x[1]; const double n1_ = x[0]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; const double n5_ = x[6]; const double n6_ = x[7]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; x[6] = n6_; }
        goto L_4498b4;
        }
        { const double n0_ = x[1]; const double n1_ = x[0]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; const double n5_ = x[6]; const double n6_ = x[7]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; x[6] = n6_; }
        goto L_4498a5;
        L_449f75: COVX(0x449f75);
        /* 449f75 fld dword ptr [0x1286dd4] */
        const double t699 = (double)ldf(g + (uint32_t)(0x1286dd4u));
        /* 449f7b fcomp st(1) */
        const unsigned t700 = cmpcc(t699, x[0]);
        /* 449f7d fnstsw ax */
        ax_sw = swbase | t700 | (((top0 - 7u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 449f7f test ah, 0x5 */
        /* 449f82 jp 0x449fbf */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_449fbf;
        }
        goto L_449f84;
        L_449d88: COVX(0x449d88);
        /* 449d88 fld dword ptr [0x1283ddc] */
        const double t701 = (double)ldf(g + (uint32_t)(0x1283ddcu));
        /* 449d8e fcomp st(1) */
        const unsigned t702 = cmpcc(t701, x[0]);
        /* 449d90 fnstsw ax */
        ax_sw = swbase | t702 | (((top0 - 7u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 449d92 test ah, 0x5 */
        /* 449d95 jnp 0x449f75 */
        if (par8(((ax_sw >> 8) & 0x5u))) {
        R24X_LOOPCHK();
        goto L_449f75;
        }
        goto L_449d9b;
        L_4480d3: COVX(0x4480d3);
        /* 4480d3 cmp edx, 0x2a */
        const uint32_t t703 = edx;
        const uint32_t t704 = 0x2au;
        /* 4480d6 jne 0x4480e0 */
        if (t703 != t704) {
        fl_z = (uint32_t)t703 == (uint32_t)t704; fl_s = ((int32_t)(uint32_t)(t703 - t704) < 0);
        goto L_4480e0;
        }
        fl_z = (uint32_t)t703 == (uint32_t)t704; fl_s = ((int32_t)(uint32_t)(t703 - t704) < 0);
        goto L_4480d8;
        L_4480c9: COVX(0x4480c9);
        /* 4480c9 mov dword ptr [esp + 0x34], 0x7 */
        XW32((gp(g, esp) + 0x34), 0x7u);
        /* 4480d1 jmp 0x4480e0 */
        goto L_4480e0;
        L_4480e0: COVX(0x4480e0);
        /* 4480e0 mov edi, eax */
        edi = eax;
        /* 4480e2 test eax, eax */
        const uint32_t t705 = (eax & eax);
        /* 4480e4 jle 0x4482c9 */
        if ((int32_t)t705 <= 0) {
        fl_z = t705 == 0; fl_s = ((int32_t)t705 < 0);
        goto L_4482c9;
        }
        fl_z = t705 == 0; fl_s = ((int32_t)t705 < 0);
        goto L_4480ea;
        L_4483ed: COVX(0x4483ed);
        /* 4483ed cmp ecx, 0x2a */
        const uint32_t t706 = ecx;
        const uint32_t t707 = 0x2au;
        /* 4483f0 jne 0x4483fb */
        if (t706 != t707) {
        fl_z = (uint32_t)t706 == (uint32_t)t707; fl_s = ((int32_t)(uint32_t)(t706 - t707) < 0);
        goto L_4483fb;
        }
        fl_z = (uint32_t)t706 == (uint32_t)t707; fl_s = ((int32_t)(uint32_t)(t706 - t707) < 0);
        goto L_4483f2;
        L_4483e8: COVX(0x4483e8);
        /* 4483e8 lea edi, [ecx - 0x25] */
        edi = (uint32_t)(ecx + 0xffffffdbu);
        /* 4483eb jmp 0x4483f7 */
        goto L_4483f7;
        L_4483f7: COVX(0x4483f7);
        /* 4483f7 mov dword ptr [esp + 0x2c], edi */
        XW32((gp(g, esp) + 0x2c), edi);
        goto L_4483fb;
        L_448d34: COVX(0x448d34);
        /* 448d34 fxch st(1) */
        /* 448d36 fmul qword ptr [0x905cf0] */
        const double t708 = RX(x[1] * ldd(g + (uint32_t)(0x905cf0u)));
        /* 448d3c fld dword ptr [esi] */
        const double t709 = (double)ldf(gp(g, esi));
        /* 448d3e fld qword ptr [0x904e28] */
        const double t710 = ldd(g + (uint32_t)(0x904e28u));
        /* 448d44 fmul st(1), st */
        const double t711 = RX(t709 * t710);
        /* 448d46 fxch st(2) */
        /* 448d48 faddp st(1), st */
        const double t712 = RX(t711 + t708);
        /* 448d4a fstp dword ptr [esi] */
        XSTF(gp(g, esi), (float)t712);
        /* 448d4c fxch st(1) */
        /* 448d4e fmul qword ptr [0x905cf0] */
        const double t713 = RX(x[0] * ldd(g + (uint32_t)(0x905cf0u)));
        { const double n0_ = t713; const double n1_ = t710; x[0] = n0_; x[1] = n1_; }
        goto L_448d54;
        L_448a5f: COVX(0x448a5f);
        /* 448a5f fld dword ptr [0x1681dd4] */
        const double t714 = (double)ldf(g + (uint32_t)(0x1681dd4u));
        /* 448a65 fcomp st(1) */
        const unsigned t715 = cmpcc(t714, x[0]);
        /* 448a67 fnstsw ax */
        ax_sw = swbase | t715 | (((top0 - 7u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 448a69 test ah, 0x41 */
        /* 448a6c jne 0x448bbe */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        goto L_448bbe;
        }
        goto L_448a72;
        L_4491f3: COVX(0x4491f3);
        /* 4491f3 fld dword ptr [0x8af004] */
        const double t716 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 4491f9 fcomp st(2) */
        const unsigned t717 = cmpcc(t716, x[1]);
        /* 4491fb fnstsw ax */
        ax_sw = swbase | t717 | (((top0 - 7u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4491fd fxch st(1) */
        /* 4491ff test ah, 0x5 */
        /* 449202 jp 0x449228 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = x[1]; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        goto L_449228;
        }
        { const double n0_ = x[1]; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        goto L_449204;
        L_4491c1: COVX(0x4491c1);
        /* 4491c1 fxch st(1) */
        /* 4491c3 fsub st, st(3) */
        const double t718 = RX(x[1] - x[3]);
        /* 4491c5 fld dword ptr [esp + 0x2c] */
        const double t719 = (double)ldf((gp(g, esp) + 0x2c));
        /* 4491c9 fmul st, st(1) */
        const double t720 = RX(t719 * t718);
        /* 4491cb fsubp st(2), st */
        const double t721 = RX(x[0] - t720);
        /* 4491cd fld st(4) */
        /* 4491cf fmul st, st(4) */
        const double t722 = RX(x[4] * x[3]);
        /* 4491d1 fsubp st(2), st */
        const double t723 = RX(t721 - t722);
        /* 4491d3 fld st(6) */
        /* 4491d5 fmul st, st(3) */
        const double t724 = RX(x[6] * x[2]);
        /* 4491d7 fsubp st(2), st */
        const double t725 = RX(t723 - t724);
        /* 4491d9 fxch st(1) */
        /* 4491db fstp dword ptr [esp + 0x18] */
        XSTF((gp(g, esp) + 0x18), (float)t725);
        /* 4491df fmul dword ptr [esp + 0x28] */
        const double t726 = RX(t718 * (double)ldf((gp(g, esp) + 0x28)));
        /* 4491e3 fld dword ptr [esp + 0x24] */
        const double t727 = (double)ldf((gp(g, esp) + 0x24));
        /* 4491e7 fmul st, st(3) */
        const double t728 = RX(t727 * x[3]);
        /* 4491e9 faddp st(1), st */
        const double t729 = RX(t726 + t728);
        /* 4491eb fld st(4) */
        /* 4491ed fmul st, st(2) */
        const double t730 = RX(x[5] * x[2]);
        /* 4491ef faddp st(1), st */
        const double t731 = RX(t729 + t730);
        /* 4491f1 jmp 0x449238 */
        { const double n0_ = t731; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; const double n5_ = x[6]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_449238;
        L_449238: COVX(0x449238);
        /* 449238 fsub st, st(1) */
        const double t732 = RX(x[0] - x[1]);
        /* 44923a add esi, 0x4 */
        const uint32_t t733 = (uint32_t)(esi + 0x4u);
        esi = t733;
        /* 44923d fstp dword ptr [esp + 0x14] */
        XSTF((gp(g, esp) + 0x14), (float)t732);
        /* 449241 fld dword ptr [esp + 0x18] */
        const double t734 = (double)ldf((gp(g, esp) + 0x18));
        /* 449245 fmul qword ptr [0x905030] */
        const double t735 = RX(t734 * ldd(g + (uint32_t)(0x905030u)));
        /* 44924b fld dword ptr [esi - 0x4] */
        const double t736 = (double)ldf((gp(g, esi) - 0x4));
        /* 44924e fld qword ptr [0x904e28] */
        const double t737 = ldd(g + (uint32_t)(0x904e28u));
        /* 449254 fmul st(1), st */
        const double t738 = RX(t736 * t737);
        /* 449256 fxch st(2) */
        /* 449258 faddp st(1), st */
        const double t739 = RX(t738 + t735);
        /* 44925a fstp dword ptr [esi - 0x4] */
        XSTF((gp(g, esi) - 0x4), (float)t739);
        /* 44925d fld dword ptr [esp + 0x14] */
        const double t740 = (double)ldf((gp(g, esp) + 0x14));
        /* 449261 fmul qword ptr [0x905030] */
        const double t741 = RX(t740 * ldd(g + (uint32_t)(0x905030u)));
        /* 449267 fld dword ptr [esi] */
        const double t742 = (double)ldf(gp(g, esi));
        /* 449269 fmulp st(2), st */
        const double t743 = RX(t737 * t742);
        /* 44926b faddp st(1), st */
        const double t744 = RX(t743 + t741);
        /* 44926d jmp 0x449274 */
        { const double n0_ = t744; x[0] = n0_; }
        fl_z = t733 == 0; fl_s = ((int32_t)t733 < 0);
        R24X_LOOPCHK();
        goto L_449274;
        L_4490db: COVX(0x4490db);
        /* 4490db fld dword ptr [0x1283ddc] */
        const double t745 = (double)ldf(g + (uint32_t)(0x1283ddcu));
        /* 4490e1 fcomp st(3) */
        const unsigned t746 = cmpcc(t745, x[2]);
        /* 4490e3 fnstsw ax */
        ax_sw = swbase | t746 | (((top0 - 6u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4490e5 test ah, 0x5 */
        /* 4490e8 jp 0x44911c */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_44911c;
        }
        goto L_4490ea;
        L_44907c: COVX(0x44907c);
        /* 44907c fxch st(2) */
        /* 44907e fsub qword ptr [0x904e00] */
        const double t747 = RX(x[2] - ldd(g + (uint32_t)(0x904e00u)));
        /* 449084 fld dword ptr [esp + 0x44] */
        const double t748 = (double)ldf((gp(g, esp) + 0x44));
        /* 449088 fmul st, st(1) */
        const double t749 = RX(t748 * t747);
        /* 44908a fsubp st(3), st */
        const double t750 = RX(x[0] - t749);
        /* 44908c fld dword ptr [esp + 0x2c] */
        const double t751 = (double)ldf((gp(g, esp) + 0x2c));
        /* 449090 fmul qword ptr [0x905ce0] */
        const double t752 = RX(t751 * ldd(g + (uint32_t)(0x905ce0u)));
        /* 449096 fsubp st(3), st */
        const double t753 = RX(t750 - t752);
        /* 449098 fld st(3) */
        /* 44909a fmul qword ptr [0x905cf8] */
        const double t754 = RX(x[3] * ldd(g + (uint32_t)(0x905cf8u)));
        /* 4490a0 fsubp st(3), st */
        const double t755 = RX(t753 - t754);
        /* 4490a2 fld st(5) */
        /* 4490a4 fld qword ptr [0x905cd8] */
        const double t756 = ldd(g + (uint32_t)(0x905cd8u));
        /* 4490aa fmul st(1), st */
        const double t757 = RX(x[5] * t756);
        /* 4490ac fxch st(4) */
        /* 4490ae fsubrp st(1), st */
        const double t758 = RX(t755 - t757);
        /* 4490b0 fstp dword ptr [esp + 0x18] */
        XSTF((gp(g, esp) + 0x18), (float)t758);
        /* 4490b4 fmul dword ptr [esp + 0x40] */
        const double t759 = RX(t747 * (double)ldf((gp(g, esp) + 0x40)));
        /* 4490b8 fld dword ptr [esp + 0x28] */
        const double t760 = (double)ldf((gp(g, esp) + 0x28));
        /* 4490bc fmul qword ptr [0x905730] */
        const double t761 = RX(t760 * ldd(g + (uint32_t)(0x905730u)));
        /* 4490c2 fsubp st(1), st */
        const double t762 = RX(t759 - t761);
        { const double n0_ = t762; const double n2_ = t756; x[0] = n0_; x[2] = n2_; }
        goto L_4490c4;
        L_4496b3: COVX(0x4496b3);
        /* 4496b3 fstp st(1) */
        /* 4496b5 fstp st(3) */
        /* 4496b7 fstp st(0) */
        /* 4496b9 fstp st(0) */
        /* 4496bb fstp st(0) */
        /* 4496bd pop edi */
        const uint32_t t763 = rd32(gp(g, esp));
        esp += 4;
        edi = t763;
        /* 4496be pop esi */
        const uint32_t t764 = rd32(gp(g, esp));
        esp += 4;
        esi = t764;
        /* 4496bf pop ebp */
        const uint32_t t765 = rd32(gp(g, esp));
        esp += 4;
        ebp = t765;
        /* 4496c0 pop ebx */
        const uint32_t t766 = rd32(gp(g, esp));
        esp += 4;
        ebx = t766;
        /* 4496c1 add esp, 0x5c */
        const uint32_t t767 = (uint32_t)(esp + 0x5cu);
        esp = t767;
        /* 4496c4 ret  */
        esp += 4;
        goto out;
        L_449641: COVX(0x449641);
        /* 449641 fcom st(2) */
        const unsigned t768 = cmpcc(x[0], x[2]);
        /* 449643 fnstsw ax */
        ax_sw = swbase | t768 | (((top0 - 7u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 449645 test ah, 0x5 */
        /* 449648 jp 0x44968a */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_44968a;
        }
        goto L_44964a;
        L_449601: COVX(0x449601);
        /* 449601 fsub qword ptr [0x905c98] */
        const double t769 = RX(x[0] - ldd(g + (uint32_t)(0x905c98u)));
        /* 449607 fld dword ptr [esp + 0x44] */
        const double t770 = (double)ldf((gp(g, esp) + 0x44));
        /* 44960b fmul st, st(1) */
        const double t771 = RX(t770 * t769);
        /* 44960d fsubp st(2), st */
        const double t772 = RX(x[1] - t771);
        /* 44960f fld dword ptr [esp + 0x2c] */
        const double t773 = (double)ldf((gp(g, esp) + 0x2c));
        /* 449613 fmul qword ptr [0x905c90] */
        const double t774 = RX(t773 * ldd(g + (uint32_t)(0x905c90u)));
        /* 449619 fsubp st(2), st */
        const double t775 = RX(t772 - t774);
        /* 44961b fld st(5) */
        /* 44961d fmul qword ptr [0x905788] */
        const double t776 = RX(x[5] * ldd(g + (uint32_t)(0x905788u)));
        /* 449623 fsubp st(2), st */
        const double t777 = RX(t775 - t776);
        /* 449625 fld st(6) */
        /* 449627 fmul st, st(4) */
        const double t778 = RX(x[6] * x[3]);
        /* 449629 fsubp st(2), st */
        const double t779 = RX(t777 - t778);
        /* 44962b fxch st(1) */
        /* 44962d fstp dword ptr [esi] */
        XSTF(gp(g, esi), (float)t779);
        /* 44962f fmul dword ptr [esp + 0x40] */
        const double t780 = RX(t769 * (double)ldf((gp(g, esp) + 0x40)));
        /* 449633 fld dword ptr [esp + 0x20] */
        const double t781 = (double)ldf((gp(g, esp) + 0x20));
        /* 449637 fmul qword ptr [0x905c88] */
        const double t782 = RX(t781 * ldd(g + (uint32_t)(0x905c88u)));
        /* 44963d fsubp st(1), st */
        const double t783 = RX(t780 - t782);
        /* 44963f jmp 0x44966c */
        { const double n0_ = t783; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; const double n5_ = x[6]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_44966c;
        L_449477: COVX(0x449477);
        /* 449477 fstp st(2) */
        /* 449479 fld dword ptr [esp + 0x24] */
        const double t784 = (double)ldf((gp(g, esp) + 0x24));
        /* 44947d fcomp qword ptr [0x905cb0] */
        const unsigned t785 = cmpcc(t784, ldd(g + (uint32_t)(0x905cb0u)));
        /* 449483 fnstsw ax */
        ax_sw = swbase | t785 | (((top0 - 6u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 449485 test ah, 0x41 */
        /* 449488 je 0x44949f */
        if (((ax_sw >> 8) & 0x41u) == 0) {
        { const double n0_ = x[1]; const double n1_ = x[0]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; const double n5_ = x[6]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_44949f;
        }
        { const double n0_ = x[1]; const double n1_ = x[0]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; const double n5_ = x[6]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_44948a;
        L_449a00: COVX(0x449a00);
        /* 449a00 fcom qword ptr [0x904f80] */
        const unsigned t786 = cmpcc(x[0], ldd(g + (uint32_t)(0x904f80u)));
        /* 449a06 fnstsw ax */
        ax_sw = swbase | t786 | (((top0 - 7u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 449a08 test ah, 0x5 */
        /* 449a0b jp 0x449b07 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_449b07;
        }
        goto L_449a11;
        L_4498b4: COVX(0x4498b4);
        /* 4498b4 fstp st(1) */
        /* 4498b6 fld dword ptr [0x905c80] */
        const double t787 = (double)ldf(g + (uint32_t)(0x905c80u));
        /* 4498bc fcomp st(1) */
        const unsigned t788 = cmpcc(t787, x[0]);
        /* 4498be fnstsw ax */
        ax_sw = swbase | t788 | (((top0 - 6u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4498c0 test ah, 0x41 */
        /* 4498c3 jne 0x449926 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; const double n5_ = x[6]; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_449926;
        }
        { const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; const double n5_ = x[6]; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_4498c5;
        L_4498a5: COVX(0x4498a5);
        /* 4498a5 fld1  */
        /* 4498a7 fcomp st(2) */
        const unsigned t789 = cmpcc(1.0, x[1]);
        /* 4498a9 fnstsw ax */
        ax_sw = swbase | t789 | (((top0 - 7u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4498ab test ah, 0x5 */
        /* 4498ae jp 0x449a00 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        R24X_LOOPCHK();
        goto L_449a00;
        }
        R24X_LOOPCHK();
        goto L_4498b4;
        L_449fbf: COVX(0x449fbf);
        /* 449fbf fld dword ptr [0xc64b44] */
        const double t790 = (double)ldf(g + (uint32_t)(0xc64b44u));
        /* 449fc5 fcomp st(1) */
        const unsigned t791 = cmpcc(t790, x[0]);
        /* 449fc7 fnstsw ax */
        ax_sw = swbase | t791 | (((top0 - 7u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 449fc9 test ah, 0x41 */
        /* 449fcc jne 0x44a007 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        goto L_44a007;
        }
        goto L_449fce;
        L_449f84: COVX(0x449f84);
        /* 449f84 fstp st(6) */
        /* 449f86 fxch st(5) */
        /* 449f88 fsub qword ptr [0x904dd8] */
        const double t792 = RX(x[0] - ldd(g + (uint32_t)(0x904dd8u)));
        /* 449f8e fld dword ptr [esp + 0x14] */
        const double t793 = (double)ldf((gp(g, esp) + 0x14));
        /* 449f92 fld dword ptr [esp + 0x40] */
        const double t794 = (double)ldf((gp(g, esp) + 0x40));
        /* 449f96 fmul st, st(2) */
        const double t795 = RX(t794 * t792);
        /* 449f98 fsubp st(1), st */
        const double t796 = RX(t793 - t795);
        /* 449f9a fsub dword ptr [esp + 0x50] */
        const double t797 = RX(t796 - (double)ldf((gp(g, esp) + 0x50)));
        /* 449f9e fsub dword ptr [esp + 0x30] */
        const double t798 = RX(t797 - (double)ldf((gp(g, esp) + 0x30)));
        /* 449fa2 fsub st, st(2) */
        const double t799 = RX(t798 - x[2]);
        /* 449fa4 fstp dword ptr [esp + 0x14] */
        XSTF((gp(g, esp) + 0x14), (float)t799);
        /* 449fa8 fmul dword ptr [esp + 0x44] */
        const double t800 = RX(t792 * (double)ldf((gp(g, esp) + 0x44)));
        /* 449fac fadd dword ptr [esp + 0x58] */
        const double t801 = RX(t800 + (double)ldf((gp(g, esp) + 0x58)));
        /* 449fb0 fadd dword ptr [esp + 0x34] */
        const double t802 = RX(t801 + (double)ldf((gp(g, esp) + 0x34)));
        /* 449fb4 fadd st, st(5) */
        const double t803 = RX(t802 + x[1]);
        /* 449fb6 fstp dword ptr [esp + 0x1c] */
        XSTF((gp(g, esp) + 0x1c), (float)t803);
        /* 449fba jmp 0x44a136 */
        { const double n0_ = x[2]; const double n1_ = x[3]; const double n2_ = x[4]; const double n3_ = x[5]; const double n4_ = x[1]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_44a136;
        L_449d9b: COVX(0x449d9b);
        /* 449d9b fstp st(3) */
        /* 449d9d fld dword ptr [0xb087cc] */
        const double t804 = (double)ldf(g + (uint32_t)(0xb087ccu));
        /* 449da3 fld dword ptr [esp + 0x14] */
        const double t805 = (double)ldf((gp(g, esp) + 0x14));
        /* 449da7 fcom st(1) */
        const unsigned t806 = cmpcc(t805, t804);
        /* 449da9 fnstsw ax */
        ax_sw = swbase | t806 | (((top0 - 8u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 449dab fstp st(1) */
        /* 449dad test ah, 0x5 */
        /* 449db0 jp 0x449f38 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = t805; const double n3_ = x[0]; x[0] = n0_; x[3] = n3_; }
        goto L_449f38;
        }
        { const double n0_ = t805; const double n3_ = x[0]; x[0] = n0_; x[3] = n3_; }
        goto L_449db6;
        L_4480d8: COVX(0x4480d8);
        /* 4480d8 mov dword ptr [esp + 0x34], 0x4 */
        XW32((gp(g, esp) + 0x34), 0x4u);
        R24X_LOOPCHK();
        goto L_4480e0;
        L_4482c9: COVX(0x4482c9);
        /* 4482c9 mov eax, dword ptr [ecx + 4*ebp - 0x4] */
        eax = rd32(g + (uint32_t)(ecx + 4*ebp + 0xfffffffcu));
        /* 4482cd lea ecx, [ecx + 4*ebp - 0x4] */
        ecx = (uint32_t)(ecx + 4*ebp + 0xfffffffcu);
        /* 4482d1 add esi, 0x8 */
        const uint32_t t807 = (uint32_t)(esi + 0x8u);
        esi = t807;
        /* 4482d4 add ebx, 0x8 */
        const uint32_t t808 = (uint32_t)(ebx + 0x8u);
        ebx = t808;
        /* 4482d7 cmp al, -0x1 */
        const uint32_t t809 = ((eax >> 0) & 0xFFu);
        const uint32_t t810 = 0xffffffffu;
        /* 4482d9 jne 0x448096 */
        if ((uint8_t)t809 != (uint8_t)t810) {
        fl_z = (uint8_t)t809 == (uint8_t)t810; fl_s = ((int8_t)(uint8_t)(t809 - t810) < 0);
        R24X_LOOPCHK();
        goto L_448096;
        }
        fl_z = (uint8_t)t809 == (uint8_t)t810; fl_s = ((int8_t)(uint8_t)(t809 - t810) < 0);
        goto L_4482df;
        L_4480ea: COVX(0x4480ea);
        /* 4480ea mov edx, dword ptr [esp + 0x34] */
        edx = rd32((gp(g, esp) + 0x34));
        /* 4480ee add edx, edx */
        const uint32_t t811 = (uint32_t)(edx + edx);
        edx = t811;
        /* 4480f0 add edx, edx */
        const uint32_t t812 = (uint32_t)(edx + edx);
        edx = t812;
        fl_z = t812 == 0; fl_s = ((int32_t)t812 < 0);
        goto L_4480f2;
        L_4483fb: COVX(0x4483fb);
        /* 4483fb cmp eax, 0x4 */
        const uint32_t t813 = eax;
        const uint32_t t814 = 0x4u;
        /* 4483fe mov ebp, eax */
        ebp = eax;
        /* 448400 jl 0x448780 */
        if ((int32_t)t813 < (int32_t)t814) {
        fl_z = (uint32_t)t813 == (uint32_t)t814; fl_s = ((int32_t)(uint32_t)(t813 - t814) < 0);
        goto L_448780;
        }
        fl_z = (uint32_t)t813 == (uint32_t)t814; fl_s = ((int32_t)(uint32_t)(t813 - t814) < 0);
        goto L_448406;
        L_4483f2: COVX(0x4483f2);
        /* 4483f2 mov edi, 0x4 */
        edi = 0x4u;
        R24X_LOOPCHK();
        goto L_4483f7;
        L_448d54: COVX(0x448d54);
        /* 448d54 fld dword ptr [esi + 0x4] */
        const double t815 = (double)ldf((gp(g, esi) + 0x4));
        /* 448d57 add esi, 0x4 */
        const uint32_t t816 = (uint32_t)(esi + 0x4u);
        esi = t816;
        /* 448d5a fmulp st(2), st */
        const double t817 = RX(x[1] * t815);
        /* 448d5c add esi, 0x4 */
        const uint32_t t818 = (uint32_t)(esi + 0x4u);
        esi = t818;
        /* 448d5f faddp st(1), st */
        const double t819 = RX(t817 + x[0]);
        /* 448d61 fstp dword ptr [esi - 0x4] */
        XSTF((gp(g, esi) - 0x4), (float)t819);
        /* 448d64 fld dword ptr [esp + 0x24] */
        const double t820 = (double)ldf((gp(g, esp) + 0x24));
        /* 448d68 fstp dword ptr [esi] */
        XSTF(gp(g, esi), (float)t820);
        /* 448d6a fld qword ptr [0x905748] */
        const double t821 = ldd(g + (uint32_t)(0x905748u));
        { const double n0_ = t821; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        fl_z = t818 == 0; fl_s = ((int32_t)t818 < 0);
        goto L_448d70;
        L_448bbe: COVX(0x448bbe);
        /* 448bbe fxch st(2) */
        { const double n0_ = x[2]; const double n2_ = x[0]; x[0] = n0_; x[2] = n2_; }
        goto L_448bc0;
        L_448a72: COVX(0x448a72);
        /* 448a72 fld dword ptr [0x8af004] */
        const double t822 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 448a78 fcomp st(1) */
        const unsigned t823 = cmpcc(t822, x[0]);
        /* 448a7a fnstsw ax */
        ax_sw = swbase | t823 | (((top0 - 7u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 448a7c test ah, 0x5 */
        /* 448a7f jp 0x448bbe */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        R24X_LOOPCHK();
        goto L_448bbe;
        }
        goto L_448a85;
        L_449228: COVX(0x449228);
        /* 449228 fadd st, st(2) */
        const double t824 = RX(x[0] + x[2]);
        /* 44922a fld st(6) */
        /* 44922c fmul st, st(1) */
        const double t825 = RX(x[6] * t824);
        /* 44922e fsubp st(2), st */
        const double t826 = RX(x[1] - t825);
        /* 449230 fxch st(1) */
        /* 449232 fstp dword ptr [esp + 0x18] */
        XSTF((gp(g, esp) + 0x18), (float)t826);
        /* 449236 fmul st, st(4) */
        const double t827 = RX(t824 * x[5]);
        { const double n0_ = t827; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; const double n5_ = x[6]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        R24X_LOOPCHK();
        goto L_449238;
        L_449204: COVX(0x449204);
        /* 449204 fsub qword ptr [0x904e00] */
        const double t828 = RX(x[0] - ldd(g + (uint32_t)(0x904e00u)));
        /* 44920a fld st(4) */
        /* 44920c fmul st, st(1) */
        const double t829 = RX(x[4] * t828);
        /* 44920e fsubp st(2), st */
        const double t830 = RX(x[1] - t829);
        /* 449210 fld st(6) */
        /* 449212 fmul st, st(3) */
        const double t831 = RX(x[6] * x[2]);
        /* 449214 fsubp st(2), st */
        const double t832 = RX(t830 - t831);
        /* 449216 fxch st(1) */
        /* 449218 fstp dword ptr [esp + 0x18] */
        XSTF((gp(g, esp) + 0x18), (float)t832);
        /* 44921c fmul dword ptr [esp + 0x24] */
        const double t833 = RX(t828 * (double)ldf((gp(g, esp) + 0x24)));
        /* 449220 fld st(4) */
        /* 449222 fmul st, st(2) */
        const double t834 = RX(x[5] * x[2]);
        /* 449224 faddp st(1), st */
        const double t835 = RX(t833 + t834);
        /* 449226 jmp 0x449238 */
        { const double n0_ = t835; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; const double n5_ = x[6]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        R24X_LOOPCHK();
        goto L_449238;
        L_44911c: COVX(0x44911c);
        /* 44911c fld qword ptr [0x905240] */
        const double t836 = ldd(g + (uint32_t)(0x905240u));
        /* 449122 fcom st(3) */
        const unsigned t837 = cmpcc(t836, x[2]);
        /* 449124 fnstsw ax */
        ax_sw = swbase | t837 | (((top0 - 7u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 449126 test ah, 0x5 */
        /* 449129 jp 0x449151 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = t836; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; const double n5_ = x[4]; const double n6_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; x[6] = n6_; }
        goto L_449151;
        }
        { const double n0_ = t836; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; const double n5_ = x[4]; const double n6_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; x[6] = n6_; }
        goto L_44912b;
        L_4490ea: COVX(0x4490ea);
        /* 4490ea fxch st(2) */
        /* 4490ec fsub qword ptr [0x905730] */
        const double t838 = RX(x[2] - ldd(g + (uint32_t)(0x905730u)));
        /* 4490f2 fld dword ptr [esp + 0x2c] */
        const double t839 = (double)ldf((gp(g, esp) + 0x2c));
        /* 4490f6 fmul st, st(1) */
        const double t840 = RX(t839 * t838);
        /* 4490f8 fsubp st(3), st */
        const double t841 = RX(x[0] - t840);
        /* 4490fa fld st(3) */
        /* 4490fc fmul qword ptr [0x905cf8] */
        const double t842 = RX(x[3] * ldd(g + (uint32_t)(0x905cf8u)));
        /* 449102 fsubp st(3), st */
        const double t843 = RX(t841 - t842);
        /* 449104 fld st(5) */
        /* 449106 fld qword ptr [0x905cd8] */
        const double t844 = ldd(g + (uint32_t)(0x905cd8u));
        /* 44910c fmul st(1), st */
        const double t845 = RX(x[5] * t844);
        /* 44910e fxch st(4) */
        /* 449110 fsubrp st(1), st */
        const double t846 = RX(t843 - t845);
        /* 449112 fstp dword ptr [esp + 0x18] */
        XSTF((gp(g, esp) + 0x18), (float)t846);
        /* 449116 fmul dword ptr [esp + 0x28] */
        const double t847 = RX(t838 * (double)ldf((gp(g, esp) + 0x28)));
        /* 44911a jmp 0x4490c4 */
        { const double n0_ = t847; const double n2_ = t844; x[0] = n0_; x[2] = n2_; }
        goto L_4490c4;
        L_4490c4: COVX(0x4490c4);
        /* 4490c4 fld dword ptr [esp + 0x24] */
        const double t848 = (double)ldf((gp(g, esp) + 0x24));
        /* 4490c8 fmul qword ptr [0x905cf0] */
        const double t849 = RX(t848 * ldd(g + (uint32_t)(0x905cf0u)));
        /* 4490ce fsubp st(1), st */
        const double t850 = RX(x[0] - t849);
        /* 4490d0 fld st(4) */
        /* 4490d2 fmulp st(3), st */
        const double t851 = RX(x[2] * x[4]);
        /* 4490d4 faddp st(2), st */
        const double t852 = RX(t851 + t850);
        /* 4490d6 jmp 0x449167 */
        { const double n0_ = x[1]; const double n1_ = t852; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_449167;
        L_44968a: COVX(0x44968a);
        /* 44968a fstp st(0) */
        /* 44968c add esi, 0x8 */
        const uint32_t t853 = (uint32_t)(esi + 0x8u);
        esi = t853;
        /* 44968f fstp st(0) */
        /* 449691 jmp 0x4496a1 */
        { const double n0_ = x[2]; const double n1_ = x[3]; const double n2_ = x[4]; const double n3_ = x[5]; const double n4_ = x[6]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        fl_z = t853 == 0; fl_s = ((int32_t)t853 < 0);
        R24X_LOOPCHK();
        goto L_4496a1;
        L_44964a: COVX(0x44964a);
        /* 44964a fsub st, st(2) */
        const double t854 = RX(x[0] - x[2]);
        /* 44964c fld dword ptr [esp + 0x2c] */
        const double t855 = (double)ldf((gp(g, esp) + 0x2c));
        /* 449650 fmul st, st(1) */
        const double t856 = RX(t855 * t854);
        /* 449652 fsubp st(2), st */
        const double t857 = RX(x[1] - t856);
        /* 449654 fld st(5) */
        /* 449656 fmul qword ptr [0x905788] */
        const double t858 = RX(x[5] * ldd(g + (uint32_t)(0x905788u)));
        /* 44965c fsubp st(2), st */
        const double t859 = RX(t857 - t858);
        /* 44965e fld st(6) */
        /* 449660 fmul st, st(4) */
        const double t860 = RX(x[6] * x[3]);
        /* 449662 fsubp st(2), st */
        const double t861 = RX(t859 - t860);
        /* 449664 fxch st(1) */
        /* 449666 fstp dword ptr [esi] */
        XSTF(gp(g, esi), (float)t861);
        /* 449668 fmul dword ptr [esp + 0x20] */
        const double t862 = RX(t854 * (double)ldf((gp(g, esp) + 0x20)));
        { const double n0_ = t862; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; const double n5_ = x[6]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_44966c;
        L_44966c: COVX(0x44966c);
        /* 44966c fld dword ptr [esp + 0x28] */
        const double t863 = (double)ldf((gp(g, esp) + 0x28));
        /* 449670 add esi, 0x8 */
        const uint32_t t864 = (uint32_t)(esi + 0x8u);
        esi = t864;
        /* 449673 fmul qword ptr [0x904e98] */
        const double t865 = RX(t863 * ldd(g + (uint32_t)(0x904e98u)));
        /* 449679 fsubp st(1), st */
        const double t866 = RX(x[0] - t865);
        /* 44967b fld st(3) */
        /* 44967d fmul qword ptr [0x905738] */
        const double t867 = RX(x[3] * ldd(g + (uint32_t)(0x905738u)));
        /* 449683 fsubp st(1), st */
        const double t868 = RX(t866 - t867);
        /* 449685 fstp dword ptr [esi - 0x4] */
        XSTF((gp(g, esi) - 0x4), (float)t868);
        /* 449688 jmp 0x4496a1 */
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        fl_z = t864 == 0; fl_s = ((int32_t)t864 < 0);
        R24X_LOOPCHK();
        goto L_4496a1;
        L_44949f: COVX(0x44949f);
        /* 44949f fld dword ptr [0x905ca0] */
        const double t869 = (double)ldf(g + (uint32_t)(0x905ca0u));
        /* 4494a5 fcomp st(1) */
        const unsigned t870 = cmpcc(t869, x[0]);
        /* 4494a7 fnstsw ax */
        ax_sw = swbase | t870 | (((top0 - 6u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4494a9 test ah, 0x41 */
        /* 4494ac jne 0x449514 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        goto L_449514;
        }
        goto L_4494ae;
        L_44948a: COVX(0x44948a);
        /* 44948a fld dword ptr [esp + 0x24] */
        const double t871 = (double)ldf((gp(g, esp) + 0x24));
        /* 44948e fcomp qword ptr [0x905ca8] */
        const unsigned t872 = cmpcc(t871, ldd(g + (uint32_t)(0x905ca8u)));
        /* 449494 fnstsw ax */
        ax_sw = swbase | t872 | (((top0 - 6u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 449496 test ah, 0x5 */
        /* 449499 jp 0x4495c8 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_4495c8;
        }
        R24X_LOOPCHK();
        goto L_44949f;
        L_449b07: COVX(0x449b07);
        /* 449b07 fstp st(4) */
        /* 449b09 add esi, 0x4 */
        const uint32_t t873 = (uint32_t)(esi + 0x4u);
        esi = t873;
        /* 449b0c fld dword ptr [esp + 0x24] */
        const double t874 = (double)ldf((gp(g, esp) + 0x24));
        /* 449b10 fmul dword ptr [esi - 0x4] */
        const double t875 = RX(t874 * (double)ldf((gp(g, esi) - 0x4)));
        /* 449b13 fld qword ptr [esp + 0x58] */
        const double t876 = ldd((gp(g, esp) + 0x58));
        /* 449b17 fmul st(5), st */
        const double t877 = RX(x[0] * t876);
        /* 449b19 fxch st(1) */
        /* 449b1b faddp st(5), st */
        const double t878 = RX(t877 + t875);
        /* 449b1d fxch st(4) */
        /* 449b1f fstp dword ptr [esi - 0x4] */
        XSTF((gp(g, esi) - 0x4), (float)t878);
        /* 449b22 fld dword ptr [esp + 0x24] */
        const double t879 = (double)ldf((gp(g, esp) + 0x24));
        /* 449b26 fmul dword ptr [esi] */
        const double t880 = RX(t879 * (double)ldf(gp(g, esi)));
        /* 449b28 fld dword ptr [esp + 0x14] */
        const double t881 = (double)ldf((gp(g, esp) + 0x14));
        /* 449b2c fmulp st(5), st */
        const double t882 = RX(t876 * t881);
        /* 449b2e faddp st(4), st */
        const double t883 = RX(t882 + t880);
        /* 449b30 fxch st(3) */
        /* 449b32 fstp dword ptr [esi] */
        XSTF(gp(g, esi), (float)t883);
        /* 449b34 fxch st(2) */
        { const double n0_ = x[1]; const double n1_ = x[3]; const double n3_ = x[5]; const double n4_ = x[6]; x[0] = n0_; x[1] = n1_; x[3] = n3_; x[4] = n4_; }
        fl_z = t873 == 0; fl_s = ((int32_t)t873 < 0);
        goto L_449b36;
        L_449a11: COVX(0x449a11);
        /* 449a11 fstp st(1) */
        /* 449a13 fld qword ptr [0x905c40] */
        const double t884 = ldd(g + (uint32_t)(0x905c40u));
        /* 449a19 fcom st(1) */
        const unsigned t885 = cmpcc(t884, x[0]);
        /* 449a1b fnstsw ax */
        ax_sw = swbase | t885 | (((top0 - 7u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 449a1d test ah, 0x41 */
        /* 449a20 jne 0x449a6f */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t884; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        goto L_449a6f;
        }
        { const double n0_ = t884; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        goto L_449a22;
        L_449926: COVX(0x449926);
        /* 449926 fld dword ptr [0x905c50] */
        const double t886 = (double)ldf(g + (uint32_t)(0x905c50u));
        /* 44992c fcomp st(1) */
        const unsigned t887 = cmpcc(t886, x[0]);
        /* 44992e fnstsw ax */
        ax_sw = swbase | t887 | (((top0 - 6u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 449930 test ah, 0x41 */
        /* 449933 jne 0x44997b */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        goto L_44997b;
        }
        goto L_449935;
        L_4498c5: COVX(0x4498c5);
        /* 4498c5 fsub qword ptr [0x905c78] */
        const double t888 = RX(x[0] - ldd(g + (uint32_t)(0x905c78u)));
        /* 4498cb fld dword ptr [esp + 0x14] */
        const double t889 = (double)ldf((gp(g, esp) + 0x14));
        /* 4498cf fld dword ptr [esp + 0x40] */
        const double t890 = (double)ldf((gp(g, esp) + 0x40));
        /* 4498d3 fmul st, st(2) */
        const double t891 = RX(t890 * t888);
        /* 4498d5 fsubp st(1), st */
        const double t892 = RX(t889 - t891);
        /* 4498d7 fxch st(4) */
        /* 4498d9 fmul qword ptr [0x905c70] */
        const double t893 = RX(x[3] * ldd(g + (uint32_t)(0x905c70u)));
        /* 4498df fsubp st(4), st */
        const double t894 = RX(t892 - t893);
        /* 4498e1 fld st(4) */
        /* 4498e3 fmul qword ptr [0x905c68] */
        const double t895 = RX(x[4] * ldd(g + (uint32_t)(0x905c68u)));
        /* 4498e9 fsubp st(4), st */
        const double t896 = RX(t894 - t895);
        /* 4498eb fld st(5) */
        /* 4498ed fmul qword ptr [0x905c60] */
        const double t897 = RX(x[5] * ldd(g + (uint32_t)(0x905c60u)));
        /* 4498f3 fsubp st(4), st */
        const double t898 = RX(t896 - t897);
        /* 4498f5 fxch st(3) */
        /* 4498f7 fstp dword ptr [esp + 0x14] */
        XSTF((gp(g, esp) + 0x14), (float)t898);
        /* 4498fb fld dword ptr [esp + 0x38] */
        const double t899 = (double)ldf((gp(g, esp) + 0x38));
        /* 4498ff fmulp st(3), st */
        const double t900 = RX(t888 * t899);
        /* 449901 fld dword ptr [esp + 0x2c] */
        const double t901 = (double)ldf((gp(g, esp) + 0x2c));
        /* 449905 fmul qword ptr [0x905c58] */
        const double t902 = RX(t901 * ldd(g + (uint32_t)(0x905c58u)));
        /* 44990b fsubp st(3), st */
        const double t903 = RX(t900 - t902);
        /* 44990d fld qword ptr [0x905268] */
        const double t904 = ldd(g + (uint32_t)(0x905268u));
        /* 449913 fmul st, st(1) */
        const double t905 = RX(t904 * x[1]);
        /* 449915 fsubp st(3), st */
        const double t906 = RX(t903 - t905);
        /* 449917 fld st(1) */
        /* 449919 fmul qword ptr [0x905240] */
        const double t907 = RX(x[2] * ldd(g + (uint32_t)(0x905240u)));
        /* 44991f fsubp st(3), st */
        const double t908 = RX(t906 - t907);
        /* 449921 jmp 0x4499c6 */
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = t908; const double n3_ = x[4]; const double n4_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_4499c6;
        L_44a007: COVX(0x44a007);
        /* 44a007 fld dword ptr [0xe9921c] */
        const double t909 = (double)ldf(g + (uint32_t)(0xe9921cu));
        /* 44a00d fcomp st(1) */
        const unsigned t910 = cmpcc(t909, x[0]);
        /* 44a00f fnstsw ax */
        ax_sw = swbase | t910 | (((top0 - 7u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 44a011 test ah, 0x5 */
        /* 44a014 jp 0x44a051 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_44a051;
        }
        goto L_44a016;
        L_449fce: COVX(0x449fce);
        /* 449fce fstp st(6) */
        /* 449fd0 fxch st(5) */
        /* 449fd2 fadd qword ptr [0x904dd8] */
        const double t911 = RX(x[0] + ldd(g + (uint32_t)(0x904dd8u)));
        /* 449fd8 fld dword ptr [esp + 0x40] */
        const double t912 = (double)ldf((gp(g, esp) + 0x40));
        /* 449fdc fmul st, st(1) */
        const double t913 = RX(t912 * t911);
        /* 449fde fadd dword ptr [esp + 0x14] */
        const double t914 = RX(t913 + (double)ldf((gp(g, esp) + 0x14)));
        /* 449fe2 fsub dword ptr [esp + 0x50] */
        const double t915 = RX(t914 - (double)ldf((gp(g, esp) + 0x50)));
        /* 449fe6 fsub dword ptr [esp + 0x30] */
        const double t916 = RX(t915 - (double)ldf((gp(g, esp) + 0x30)));
        /* 449fea fsub st, st(2) */
        const double t917 = RX(t916 - x[2]);
        /* 449fec fstp dword ptr [esp + 0x14] */
        XSTF((gp(g, esp) + 0x14), (float)t917);
        /* 449ff0 fmul dword ptr [esp + 0x44] */
        const double t918 = RX(t911 * (double)ldf((gp(g, esp) + 0x44)));
        /* 449ff4 fsub dword ptr [esp + 0x58] */
        const double t919 = RX(t918 - (double)ldf((gp(g, esp) + 0x58)));
        /* 449ff8 fsub dword ptr [esp + 0x34] */
        const double t920 = RX(t919 - (double)ldf((gp(g, esp) + 0x34)));
        /* 449ffc fsub st, st(5) */
        const double t921 = RX(t920 - x[1]);
        /* 449ffe fstp dword ptr [esp + 0x1c] */
        XSTF((gp(g, esp) + 0x1c), (float)t921);
        /* 44a002 jmp 0x44a136 */
        { const double n0_ = x[2]; const double n1_ = x[3]; const double n2_ = x[4]; const double n3_ = x[5]; const double n4_ = x[1]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_44a136;
        L_44a136: COVX(0x44a136);
        /* 44a136 fld dword ptr [esi] */
        const double t922 = (double)ldf(gp(g, esi));
        /* 44a138 add esi, 0x4 */
        const uint32_t t923 = (uint32_t)(esi + 0x4u);
        esi = t923;
        /* 44a13b fmul st, st(3) */
        const double t924 = RX(t922 * x[2]);
        /* 44a13d add esi, 0x4 */
        const uint32_t t925 = (uint32_t)(esi + 0x4u);
        esi = t925;
        /* 44a140 fld dword ptr [esp + 0x14] */
        const double t926 = (double)ldf((gp(g, esp) + 0x14));
        /* 44a144 add esi, 0x10 */
        const uint32_t t927 = (uint32_t)(esi + 0x10u);
        esi = t927;
        /* 44a147 fmul st, st(3) */
        const double t928 = RX(t926 * x[1]);
        /* 44a149 faddp st(1), st */
        const double t929 = RX(t924 + t928);
        /* 44a14b fstp dword ptr [esi - 0x18] */
        XSTF((gp(g, esi) - 0x18), (float)t929);
        /* 44a14e fld dword ptr [esp + 0x18] */
        const double t930 = (double)ldf((gp(g, esp) + 0x18));
        /* 44a152 fstp dword ptr [esi - 0x14] */
        XSTF((gp(g, esi) - 0x14), (float)t930);
        /* 44a155 fld dword ptr [esi - 0x10] */
        const double t931 = (double)ldf((gp(g, esi) - 0x10));
        /* 44a158 fmul st, st(3) */
        const double t932 = RX(t931 * x[2]);
        /* 44a15a fld dword ptr [esp + 0x1c] */
        const double t933 = (double)ldf((gp(g, esp) + 0x1c));
        /* 44a15e fmul st, st(3) */
        const double t934 = RX(t933 * x[1]);
        /* 44a160 faddp st(1), st */
        const double t935 = RX(t932 + t934);
        /* 44a162 fstp dword ptr [esi - 0x10] */
        XSTF((gp(g, esi) - 0x10), (float)t935);
        /* 44a165 fxch st(4) */
        { const double n0_ = x[4]; const double n4_ = x[0]; x[0] = n0_; x[4] = n4_; }
        fl_z = t927 == 0; fl_s = ((int32_t)t927 < 0);
        goto L_44a167;
        L_449f38: COVX(0x449f38);
        /* 449f38 fstp st(6) */
        /* 449f3a add esi, 0x4 */
        const uint32_t t936 = (uint32_t)(esi + 0x4u);
        esi = t936;
        /* 449f3d fld dword ptr [esi - 0x4] */
        const double t937 = (double)ldf((gp(g, esi) - 0x4));
        /* 449f40 add esi, 0x4 */
        const uint32_t t938 = (uint32_t)(esi + 0x4u);
        esi = t938;
        /* 449f43 fmul st, st(4) */
        const double t939 = RX(t937 * x[4]);
        /* 449f45 add esi, 0x10 */
        const uint32_t t940 = (uint32_t)(esi + 0x10u);
        esi = t940;
        /* 449f48 fld qword ptr [esp + 0x60] */
        const double t941 = ldd((gp(g, esp) + 0x60));
        /* 449f4c fmul st(7), st */
        const double t942 = RX(x[0] * t941);
        /* 449f4e fxch st(1) */
        /* 449f50 faddp st(7), st */
        const double t943 = RX(t942 + t939);
        /* 449f52 fxch st(6) */
        /* 449f54 fstp dword ptr [esi - 0x18] */
        XSTF((gp(g, esi) - 0x18), (float)t943);
        /* 449f57 fld dword ptr [esi - 0x14] */
        const double t944 = (double)ldf((gp(g, esi) - 0x14));
        /* 449f5a fmul st, st(4) */
        const double t945 = RX(t944 * x[4]);
        /* 449f5c fld dword ptr [esp + 0x18] */
        const double t946 = (double)ldf((gp(g, esp) + 0x18));
        /* 449f60 fmul st, st(7) */
        const double t947 = RX(t946 * t941);
        /* 449f62 faddp st(1), st */
        const double t948 = RX(t945 + t947);
        /* 449f64 fstp dword ptr [esi - 0x14] */
        XSTF((gp(g, esi) - 0x14), (float)t948);
        /* 449f67 fxch st(2) */
        /* 449f69 fstp dword ptr [esi - 0x10] */
        XSTF((gp(g, esi) - 0x10), (float)x[3]);
        /* 449f6c fxch st(4) */
        /* 449f6e fxch st(1) */
        /* 449f70 jmp 0x44a167 */
        { const double n0_ = x[1]; const double n1_ = t941; const double n2_ = x[4]; const double n3_ = x[5]; const double n4_ = x[2]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        fl_z = t940 == 0; fl_s = ((int32_t)t940 < 0);
        goto L_44a167;
        L_449db6: COVX(0x449db6);
        /* 449db6 fstp st(4) */
        /* 449db8 fld dword ptr [0x905c20] */
        const double t949 = (double)ldf(g + (uint32_t)(0x905c20u));
        /* 449dbe fcomp st(4) */
        const unsigned t950 = cmpcc(t949, x[0]);
        /* 449dc0 fnstsw ax */
        ax_sw = swbase | t950 | (((top0 - 6u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 449dc2 test ah, 0x41 */
        /* 449dc5 jne 0x449e36 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[0]; const double n4_ = x[5]; const double n5_ = x[6]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_449e36;
        }
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[0]; const double n4_ = x[5]; const double n5_ = x[6]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_449dc7;
        L_4482df: COVX(0x4482df);
        /* 4482df fstp st(1) */
        { const double n1_ = x[2]; x[1] = n1_; }
        R24X_LOOPCHK();
        goto L_4482e1;
        L_4480f2: COVX(0x4480f2);
        /* 4480f2 fld dword ptr [ebx] */
        const double t951 = (double)ldf(gp(g, ebx));
        /* 4480f4 fstp dword ptr [esp + 0x50] */
        XSTF((gp(g, esp) + 0x50), (float)t951);
        /* 4480f8 fld dword ptr [ebx + 0x4] */
        const double t952 = (double)ldf((gp(g, ebx) + 0x4));
        /* 4480fb fstp dword ptr [esp + 0x58] */
        XSTF((gp(g, esp) + 0x58), (float)t952);
        /* 4480ff fld dword ptr [ebx + 0x8] */
        const double t953 = (double)ldf((gp(g, ebx) + 0x8));
        /* 448102 add ebx, edx */
        const uint32_t t954 = (uint32_t)(ebx + edx);
        ebx = t954;
        /* 448104 fstp dword ptr [esp + 0x48] */
        XSTF((gp(g, esp) + 0x48), (float)t953);
        /* 448108 fld dword ptr [0x8af048] */
        const double t955 = (double)ldf(g + (uint32_t)(0x8af048u));
        /* 44810e fld dword ptr [esp + 0x58] */
        const double t956 = (double)ldf((gp(g, esp) + 0x58));
        /* 448112 fcom st(1) */
        const unsigned t957 = cmpcc(t956, t955);
        /* 448114 fnstsw ax */
        ax_sw = swbase | t957 | (((top0 - 5u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 448116 fstp st(1) */
        /* 448118 fld dword ptr [esp + 0x50] */
        const double t958 = (double)ldf((gp(g, esp) + 0x50));
        /* 44811c fld dword ptr [esp + 0x48] */
        const double t959 = (double)ldf((gp(g, esp) + 0x48));
        /* 448120 test ah, 0x5 */
        /* 448123 jp 0x448175 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = t959; const double n1_ = t958; const double n2_ = t956; const double n3_ = x[0]; const double n4_ = x[1]; const double n5_ = x[2]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_448175;
        }
        { const double n0_ = t959; const double n1_ = t958; const double n2_ = t956; const double n3_ = x[0]; const double n4_ = x[1]; const double n5_ = x[2]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_448125;
        L_448780: COVX(0x448780);
        /* 448780 test ebp, ebp */
        const uint32_t t960 = (ebp & ebp);
        /* 448782 jle 0x44886d */
        if ((int32_t)t960 <= 0) {
        fl_z = t960 == 0; fl_s = ((int32_t)t960 < 0);
        goto L_44886d;
        }
        fl_z = t960 == 0; fl_s = ((int32_t)t960 < 0);
        goto L_448788;
        L_448406: COVX(0x448406);
        /* 448406 lea ecx, [4*edi] */
        ecx = (uint32_t)(4*edi);
        /* 44840d lea edi, [eax - 0x4] */
        edi = (uint32_t)(eax + 0xfffffffcu);
        /* 448410 shr edi, 0x2 */
        const uint32_t t961 = (uint32_t)(edi >> 2);
        edi = t961;
        /* 448413 inc edi */
        const uint32_t t962 = (uint32_t)(edi + 1u);
        edi = t962;
        /* 448414 lea ebp, [4*edi] */
        ebp = (uint32_t)(4*edi);
        /* 44841b sub eax, ebp */
        const uint32_t t963 = (uint32_t)(eax - ebp);
        const uint32_t t964 = eax;
        eax = t963;
        /* 44841d mov ebp, eax */
        ebp = eax;
        fl_z = t963 == 0; fl_s = ((int32_t)t963 < 0);
        goto L_44841f;
        L_448d70: COVX(0x448d70);
        /* 448d70 dec ecx */
        const uint32_t t965 = (uint32_t)(ecx - 1u);
        ecx = t965;
        /* 448d71 add esi, 0x10 */
        const uint32_t t966 = (uint32_t)(esi + 0x10u);
        esi = t966;
        /* 448d74 test ecx, ecx */
        const uint32_t t967 = (ecx & ecx);
        /* 448d76 jg 0x448a12 */
        if ((int32_t)t967 > 0) {
        fl_z = t967 == 0; fl_s = ((int32_t)t967 < 0);
        R24X_LOOPCHK();
        goto L_448a12;
        }
        fl_z = t967 == 0; fl_s = ((int32_t)t967 < 0);
        goto L_448d7c;
        L_448bc0: COVX(0x448bc0);
        /* 448bc0 fld dword ptr [0x1283ddc] */
        const double t968 = (double)ldf(g + (uint32_t)(0x1283ddcu));
        /* 448bc6 fcomp st(3) */
        const unsigned t969 = cmpcc(t968, x[2]);
        /* 448bc8 fnstsw ax */
        ax_sw = swbase | t969 | (((top0 - 7u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 448bca test ah, 0x41 */
        /* 448bcd jne 0x448d2e */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        goto L_448d2e;
        }
        goto L_448bd3;
        L_448a85: COVX(0x448a85);
        /* 448a85 fstp st(2) */
        /* 448a87 fld dword ptr [0xb087cc] */
        const double t970 = (double)ldf(g + (uint32_t)(0xb087ccu));
        /* 448a8d fld dword ptr [esp + 0x24] */
        const double t971 = (double)ldf((gp(g, esp) + 0x24));
        /* 448a91 fcom st(1) */
        const unsigned t972 = cmpcc(t971, t970);
        /* 448a93 fnstsw ax */
        ax_sw = swbase | t972 | (((top0 - 8u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 448a95 fstp st(1) */
        /* 448a97 test ah, 0x5 */
        /* 448a9a jnp 0x448ab2 */
        if (par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = t971; const double n2_ = x[0]; x[0] = n0_; x[2] = n2_; }
        goto L_448ab2;
        }
        { const double n0_ = t971; const double n2_ = x[0]; x[0] = n0_; x[2] = n2_; }
        goto L_448a9c;
        L_449151: COVX(0x449151);
        /* 449151 fstp st(0) */
        /* 449153 fxch st(2) */
        /* 449155 fadd st, st(1) */
        const double t973 = RX(x[3] + x[2]);
        /* 449157 fld st(5) */
        /* 449159 fmul st, st(1) */
        const double t974 = RX(x[6] * t973);
        /* 44915b fsubp st(3), st */
        const double t975 = RX(x[1] - t974);
        /* 44915d fxch st(2) */
        /* 44915f fstp dword ptr [esp + 0x18] */
        XSTF((gp(g, esp) + 0x18), (float)t975);
        /* 449163 fld st(3) */
        /* 449165 fmulp st(2), st */
        const double t976 = RX(t973 * x[5]);
        { const double n0_ = x[2]; const double n1_ = t976; const double n2_ = x[4]; const double n3_ = x[5]; const double n4_ = x[6]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_449167;
        L_44912b: COVX(0x44912b);
        /* 44912b fsubp st(3), st */
        const double t977 = RX(x[3] - x[0]);
        /* 44912d fld st(3) */
        /* 44912f fmul st, st(3) */
        const double t978 = RX(x[4] * t977);
        /* 449131 fsubp st(1), st */
        const double t979 = RX(x[1] - t978);
        /* 449133 fld st(5) */
        /* 449135 fld qword ptr [0x905cd8] */
        const double t980 = ldd(g + (uint32_t)(0x905cd8u));
        /* 44913b fmul st(1), st */
        const double t981 = RX(x[6] * t980);
        /* 44913d fxch st(2) */
        /* 44913f fsubrp st(1), st */
        const double t982 = RX(t979 - t981);
        /* 449141 fstp dword ptr [esp + 0x18] */
        XSTF((gp(g, esp) + 0x18), (float)t982);
        /* 449145 fld dword ptr [esp + 0x24] */
        const double t983 = (double)ldf((gp(g, esp) + 0x24));
        /* 449149 fmulp st(3), st */
        const double t984 = RX(t977 * t983);
        /* 44914b fmul st, st(4) */
        const double t985 = RX(t980 * x[5]);
        /* 44914d faddp st(2), st */
        const double t986 = RX(t984 + t985);
        /* 44914f jmp 0x449167 */
        { const double n0_ = x[2]; const double n1_ = t986; const double n2_ = x[4]; const double n3_ = x[5]; const double n4_ = x[6]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_449167;
        L_449167: COVX(0x449167);
        /* 449167 fsub st(1), st */
        const double t987 = RX(x[1] - x[0]);
        /* 449169 add esi, 0x4 */
        const uint32_t t988 = (uint32_t)(esi + 0x4u);
        esi = t988;
        /* 44916c fxch st(1) */
        /* 44916e add esi, 0x4 */
        const uint32_t t989 = (uint32_t)(esi + 0x4u);
        esi = t989;
        /* 449171 fstp dword ptr [esp + 0x14] */
        XSTF((gp(g, esp) + 0x14), (float)t987);
        /* 449175 fld dword ptr [esp + 0x18] */
        const double t990 = (double)ldf((gp(g, esp) + 0x18));
        /* 449179 fld qword ptr [0x905030] */
        const double t991 = ldd(g + (uint32_t)(0x905030u));
        /* 44917f fmul st(1), st */
        const double t992 = RX(t990 * t991);
        /* 449181 fld dword ptr [esi - 0x8] */
        const double t993 = (double)ldf((gp(g, esi) - 0x8));
        /* 449184 fld qword ptr [0x904e28] */
        const double t994 = ldd(g + (uint32_t)(0x904e28u));
        /* 44918a fmul st(1), st */
        const double t995 = RX(t993 * t994);
        /* 44918c fxch st(3) */
        /* 44918e faddp st(1), st */
        const double t996 = RX(t995 + t992);
        /* 449190 fstp dword ptr [esi - 0x8] */
        XSTF((gp(g, esi) - 0x8), (float)t996);
        /* 449193 fmul dword ptr [esp + 0x14] */
        const double t997 = RX(t991 * (double)ldf((gp(g, esp) + 0x14)));
        /* 449197 fld dword ptr [esi - 0x4] */
        const double t998 = (double)ldf((gp(g, esi) - 0x4));
        /* 44919a fmulp st(2), st */
        const double t999 = RX(t994 * t998);
        /* 44919c faddp st(1), st */
        const double t1000 = RX(t999 + t997);
        /* 44919e fstp dword ptr [esi - 0x4] */
        XSTF((gp(g, esi) - 0x4), (float)t1000);
        /* 4491a1 fld dword ptr [esp + 0x20] */
        const double t1001 = (double)ldf((gp(g, esp) + 0x20));
        /* 4491a5 fstp dword ptr [esi] */
        XSTF(gp(g, esi), (float)t1001);
        /* 4491a7 fld qword ptr [0x905b70] */
        const double t1002 = ldd(g + (uint32_t)(0x905b70u));
        /* 4491ad jmp 0x449281 */
        { const double n0_ = t1002; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        fl_z = t989 == 0; fl_s = ((int32_t)t989 < 0);
        R24X_LOOPCHK();
        goto L_449281;
        L_449514: COVX(0x449514);
        /* 449514 fld qword ptr [0x905cb8] */
        const double t1003 = ldd(g + (uint32_t)(0x905cb8u));
        /* 44951a fcom st(1) */
        const unsigned t1004 = cmpcc(t1003, x[0]);
        /* 44951c fnstsw ax */
        ax_sw = swbase | t1004 | (((top0 - 7u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 44951e test ah, 0x41 */
        /* 449521 jne 0x449567 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t1003; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; const double n5_ = x[4]; const double n6_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; x[6] = n6_; }
        goto L_449567;
        }
        { const double n0_ = t1003; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; const double n5_ = x[4]; const double n6_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; x[6] = n6_; }
        goto L_449523;
        L_4494ae: COVX(0x4494ae);
        /* 4494ae fsub qword ptr [0x905c98] */
        const double t1005 = RX(x[0] - ldd(g + (uint32_t)(0x905c98u)));
        /* 4494b4 add esi, 0x8 */
        const uint32_t t1006 = (uint32_t)(esi + 0x8u);
        esi = t1006;
        /* 4494b7 fld dword ptr [esp + 0x44] */
        const double t1007 = (double)ldf((gp(g, esp) + 0x44));
        /* 4494bb fmul st, st(1) */
        const double t1008 = RX(t1007 * t1005);
        /* 4494bd fsubp st(2), st */
        const double t1009 = RX(x[1] - t1008);
        /* 4494bf fld dword ptr [esp + 0x2c] */
        const double t1010 = (double)ldf((gp(g, esp) + 0x2c));
        /* 4494c3 fmul qword ptr [0x905c90] */
        const double t1011 = RX(t1010 * ldd(g + (uint32_t)(0x905c90u)));
        /* 4494c9 fsubp st(2), st */
        const double t1012 = RX(t1009 - t1011);
        /* 4494cb fld st(4) */
        /* 4494cd fmul qword ptr [0x905788] */
        const double t1013 = RX(x[4] * ldd(g + (uint32_t)(0x905788u)));
        /* 4494d3 fsubp st(2), st */
        const double t1014 = RX(t1012 - t1013);
        /* 4494d5 fld st(5) */
        /* 4494d7 fmul st, st(3) */
        const double t1015 = RX(x[5] * x[2]);
        /* 4494d9 fsubp st(2), st */
        const double t1016 = RX(t1014 - t1015);
        /* 4494db fxch st(1) */
        /* 4494dd fstp dword ptr [esi - 0x8] */
        XSTF((gp(g, esi) - 0x8), (float)t1016);
        /* 4494e0 fmul dword ptr [esp + 0x40] */
        const double t1017 = RX(t1005 * (double)ldf((gp(g, esp) + 0x40)));
        /* 4494e4 fld dword ptr [esp + 0x20] */
        const double t1018 = (double)ldf((gp(g, esp) + 0x20));
        /* 4494e8 fmul qword ptr [0x905c88] */
        const double t1019 = RX(t1018 * ldd(g + (uint32_t)(0x905c88u)));
        /* 4494ee fsubp st(1), st */
        const double t1020 = RX(t1017 - t1019);
        /* 4494f0 fld dword ptr [esp + 0x28] */
        const double t1021 = (double)ldf((gp(g, esp) + 0x28));
        /* 4494f4 fmul qword ptr [0x904e98] */
        const double t1022 = RX(t1021 * ldd(g + (uint32_t)(0x904e98u)));
        /* 4494fa fsubp st(1), st */
        const double t1023 = RX(t1020 - t1022);
        /* 4494fc fld st(2) */
        /* 4494fe fmul qword ptr [0x905738] */
        const double t1024 = RX(x[3] * ldd(g + (uint32_t)(0x905738u)));
        /* 449504 fsubp st(1), st */
        const double t1025 = RX(t1023 - t1024);
        /* 449506 fstp dword ptr [esi - 0x4] */
        XSTF((gp(g, esi) - 0x4), (float)t1025);
        /* 449509 fld qword ptr [0x905cb8] */
        const double t1026 = ldd(g + (uint32_t)(0x905cb8u));
        /* 44950f jmp 0x4496a1 */
        { const double n0_ = t1026; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        fl_z = t1006 == 0; fl_s = ((int32_t)t1006 < 0);
        R24X_LOOPCHK();
        goto L_4496a1;
        L_4495c8: COVX(0x4495c8);
        /* 4495c8 fld qword ptr [0x905cb8] */
        const double t1027 = ldd(g + (uint32_t)(0x905cb8u));
        /* 4495ce fxch st(2) */
        { const double n0_ = x[1]; const double n1_ = x[0]; const double n2_ = t1027; const double n3_ = x[2]; const double n4_ = x[3]; const double n5_ = x[4]; const double n6_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; x[6] = n6_; }
        R24X_LOOPCHK();
        goto L_4495d0;
        L_449b36: COVX(0x449b36);
        /* 449b36 add esi, 0x4 */
        const uint32_t t1028 = (uint32_t)(esi + 0x4u);
        esi = t1028;
        /* 449b39 fstp dword ptr [esi] */
        XSTF(gp(g, esi), (float)x[0]);
        /* 449b3b dec ecx */
        const uint32_t t1029 = (uint32_t)(ecx - 1u);
        ecx = t1029;
        /* 449b3c add esi, 0x10 */
        const uint32_t t1030 = (uint32_t)(esi + 0x10u);
        esi = t1030;
        /* 449b3f test ecx, ecx */
        const uint32_t t1031 = (ecx & ecx);
        /* 449b41 jg 0x44985c */
        if ((int32_t)t1031 > 0) {
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        fl_z = t1031 == 0; fl_s = ((int32_t)t1031 < 0);
        goto L_44985c;
        }
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        fl_z = t1031 == 0; fl_s = ((int32_t)t1031 < 0);
        goto L_449b47;
        L_449a6f: COVX(0x449a6f);
        /* 449a6f fstp st(0) */
        /* 449a71 fld dword ptr [0x905c38] */
        const double t1032 = (double)ldf(g + (uint32_t)(0x905c38u));
        /* 449a77 fcomp st(1) */
        const unsigned t1033 = cmpcc(t1032, x[1]);
        /* 449a79 fnstsw ax */
        ax_sw = swbase | t1033 | (((top0 - 6u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 449a7b test ah, 0x41 */
        /* 449a7e jne 0x449ac3 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; const double n5_ = x[6]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_449ac3;
        }
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; const double n5_ = x[6]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_449a80;
        L_449a22: COVX(0x449a22);
        /* 449a22 fsubp st(1), st */
        const double t1034 = RX(x[1] - x[0]);
        /* 449a24 fld dword ptr [esp + 0x14] */
        const double t1035 = (double)ldf((gp(g, esp) + 0x14));
        /* 449a28 fld dword ptr [esp + 0x40] */
        const double t1036 = (double)ldf((gp(g, esp) + 0x40));
        /* 449a2c fmul st, st(2) */
        const double t1037 = RX(t1036 * t1034);
        /* 449a2e fsubp st(1), st */
        const double t1038 = RX(t1035 - t1037);
        /* 449a30 fld qword ptr [0x904dd0] */
        const double t1039 = ldd(g + (uint32_t)(0x904dd0u));
        /* 449a36 fmul st(5), st */
        const double t1040 = RX(x[4] * t1039);
        /* 449a38 fxch st(1) */
        /* 449a3a fsubrp st(5), st */
        const double t1041 = RX(t1038 - t1040);
        /* 449a3c fmul st, st(5) */
        const double t1042 = RX(t1039 * x[5]);
        /* 449a3e fsubp st(4), st */
        const double t1043 = RX(t1041 - t1042);
        /* 449a40 fld st(5) */
        /* 449a42 fmul qword ptr [0x905ce0] */
        const double t1044 = RX(x[6] * ldd(g + (uint32_t)(0x905ce0u)));
        /* 449a48 fsubp st(4), st */
        const double t1045 = RX(t1043 - t1044);
        /* 449a4a fxch st(3) */
        /* 449a4c fstp dword ptr [esp + 0x14] */
        XSTF((gp(g, esp) + 0x14), (float)t1045);
        /* 449a50 fld dword ptr [esp + 0x38] */
        const double t1046 = (double)ldf((gp(g, esp) + 0x38));
        /* 449a54 fmulp st(3), st */
        const double t1047 = RX(t1034 * t1046);
        /* 449a56 fld dword ptr [esp + 0x2c] */
        const double t1048 = (double)ldf((gp(g, esp) + 0x2c));
        /* 449a5a fsubp st(3), st */
        const double t1049 = RX(t1047 - t1048);
        /* 449a5c fld st(0) */
        /* 449a5e fsubp st(3), st */
        const double t1050 = RX(t1049 - x[2]);
        /* 449a60 fld st(1) */
        /* 449a62 fmul qword ptr [0x905730] */
        const double t1051 = RX(x[3] * ldd(g + (uint32_t)(0x905730u)));
        /* 449a68 fsubp st(3), st */
        const double t1052 = RX(t1050 - t1051);
        /* 449a6a jmp 0x4499c6 */
        { const double n0_ = x[2]; const double n1_ = x[3]; const double n2_ = t1052; const double n3_ = x[5]; const double n4_ = x[6]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_4499c6;
        L_44997b: COVX(0x44997b);
        /* 44997b fstp st(3) */
        /* 44997d fld qword ptr [0x905c60] */
        const double t1053 = ldd(g + (uint32_t)(0x905c60u));
        /* 449983 fcom st(3) */
        const unsigned t1054 = cmpcc(t1053, x[0]);
        /* 449985 fnstsw ax */
        ax_sw = swbase | t1054 | (((top0 - 6u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 449987 test ah, 0x41 */
        /* 44998a jne 0x4499b2 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t1053; const double n3_ = x[0]; x[0] = n0_; x[3] = n3_; }
        goto L_4499b2;
        }
        { const double n0_ = t1053; const double n3_ = x[0]; x[0] = n0_; x[3] = n3_; }
        goto L_44998c;
        L_449935: COVX(0x449935);
        /* 449935 fsub qword ptr [0x905c48] */
        const double t1055 = RX(x[0] - ldd(g + (uint32_t)(0x905c48u)));
        /* 44993b fld dword ptr [esp + 0x14] */
        const double t1056 = (double)ldf((gp(g, esp) + 0x14));
        /* 44993f fxch st(4) */
        /* 449941 fmul st, st(1) */
        const double t1057 = RX(x[3] * t1055);
        /* 449943 fsubp st(4), st */
        const double t1058 = RX(t1056 - t1057);
        /* 449945 fld st(4) */
        /* 449947 fmul qword ptr [0x905c68] */
        const double t1059 = RX(x[4] * ldd(g + (uint32_t)(0x905c68u)));
        /* 44994d fsubp st(4), st */
        const double t1060 = RX(t1058 - t1059);
        /* 44994f fld st(5) */
        /* 449951 fmul qword ptr [0x905c60] */
        const double t1061 = RX(x[5] * ldd(g + (uint32_t)(0x905c60u)));
        /* 449957 fsubp st(4), st */
        const double t1062 = RX(t1060 - t1061);
        /* 449959 fxch st(3) */
        /* 44995b fstp dword ptr [esp + 0x14] */
        XSTF((gp(g, esp) + 0x14), (float)t1062);
        /* 44995f fld dword ptr [esp + 0x2c] */
        const double t1063 = (double)ldf((gp(g, esp) + 0x2c));
        /* 449963 fmulp st(3), st */
        const double t1064 = RX(t1055 * t1063);
        /* 449965 fld qword ptr [0x905268] */
        const double t1065 = ldd(g + (uint32_t)(0x905268u));
        /* 44996b fmul st, st(1) */
        const double t1066 = RX(t1065 * x[1]);
        /* 44996d fsubp st(3), st */
        const double t1067 = RX(t1064 - t1066);
        /* 44996f fld st(1) */
        /* 449971 fmul qword ptr [0x905240] */
        const double t1068 = RX(x[2] * ldd(g + (uint32_t)(0x905240u)));
        /* 449977 fsubp st(3), st */
        const double t1069 = RX(t1067 - t1068);
        /* 449979 jmp 0x4499c6 */
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = t1069; const double n3_ = x[4]; const double n4_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_4499c6;
        L_4499c6: COVX(0x4499c6);
        /* 4499c6 fxch st(2) */
        /* 4499c8 add esi, 0x4 */
        const uint32_t t1070 = (uint32_t)(esi + 0x4u);
        esi = t1070;
        /* 4499cb fstp dword ptr [esp + 0x18] */
        XSTF((gp(g, esp) + 0x18), (float)x[2]);
        /* 4499cf fld dword ptr [esp + 0x24] */
        const double t1071 = (double)ldf((gp(g, esp) + 0x24));
        /* 4499d3 fld st(0) */
        /* 4499d5 fmul dword ptr [esi - 0x4] */
        const double t1072 = RX(t1071 * (double)ldf((gp(g, esi) - 0x4)));
        /* 4499d8 fld dword ptr [esp + 0x18] */
        const double t1073 = (double)ldf((gp(g, esp) + 0x18));
        /* 4499dc fld qword ptr [esp + 0x58] */
        const double t1074 = ldd((gp(g, esp) + 0x58));
        /* 4499e0 fmul st(1), st */
        const double t1075 = RX(t1073 * t1074);
        /* 4499e2 fxch st(2) */
        /* 4499e4 faddp st(1), st */
        const double t1076 = RX(t1075 + t1072);
        /* 4499e6 fstp dword ptr [esi - 0x4] */
        XSTF((gp(g, esi) - 0x4), (float)t1076);
        /* 4499e9 fld dword ptr [esi] */
        const double t1077 = (double)ldf(gp(g, esi));
        /* 4499eb fmulp st(2), st */
        const double t1078 = RX(t1071 * t1077);
        /* 4499ed fmul dword ptr [esp + 0x14] */
        const double t1079 = RX(t1074 * (double)ldf((gp(g, esp) + 0x14)));
        /* 4499f1 faddp st(1), st */
        const double t1080 = RX(t1078 + t1079);
        /* 4499f3 fstp dword ptr [esi] */
        XSTF(gp(g, esi), (float)t1080);
        /* 4499f5 fld dword ptr [esp + 0x34] */
        const double t1081 = (double)ldf((gp(g, esp) + 0x34));
        /* 4499f9 jmp 0x449b36 */
        { const double n0_ = t1081; const double n2_ = x[0]; x[0] = n0_; x[2] = n2_; }
        fl_z = t1070 == 0; fl_s = ((int32_t)t1070 < 0);
        R24X_LOOPCHK();
        goto L_449b36;
        L_44a051: COVX(0x44a051);
        /* 44a051 fld dword ptr [0x905bf8] */
        const double t1082 = (double)ldf(g + (uint32_t)(0x905bf8u));
        /* 44a057 fcomp st(1) */
        const unsigned t1083 = cmpcc(t1082, x[0]);
        /* 44a059 fnstsw ax */
        ax_sw = swbase | t1083 | (((top0 - 7u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 44a05b test ah, 0x41 */
        /* 44a05e jne 0x44a099 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        goto L_44a099;
        }
        goto L_44a060;
        L_44a016: COVX(0x44a016);
        /* 44a016 fsub qword ptr [0x905c00] */
        const double t1084 = RX(x[0] - ldd(g + (uint32_t)(0x905c00u)));
        /* 44a01c fld dword ptr [esp + 0x14] */
        const double t1085 = (double)ldf((gp(g, esp) + 0x14));
        /* 44a020 fxch st(7) */
        /* 44a022 fmul st, st(1) */
        const double t1086 = RX(x[6] * t1084);
        /* 44a024 fsubp st(7), st */
        const double t1087 = RX(t1085 - t1086);
        /* 44a026 fld dword ptr [esp + 0x30] */
        const double t1088 = (double)ldf((gp(g, esp) + 0x30));
        /* 44a02a fsubp st(7), st */
        const double t1089 = RX(t1087 - t1088);
        /* 44a02c fld st(2) */
        /* 44a02e fsubp st(7), st */
        const double t1090 = RX(t1089 - x[2]);
        /* 44a030 fxch st(6) */
        /* 44a032 fstp dword ptr [esp + 0x14] */
        XSTF((gp(g, esp) + 0x14), (float)t1090);
        /* 44a036 fld dword ptr [esp + 0x2c] */
        const double t1091 = (double)ldf((gp(g, esp) + 0x2c));
        /* 44a03a fmulp st(6), st */
        const double t1092 = RX(t1084 * t1091);
        /* 44a03c fld dword ptr [esp + 0x34] */
        const double t1093 = (double)ldf((gp(g, esp) + 0x34));
        /* 44a040 faddp st(6), st */
        const double t1094 = RX(t1092 + t1093);
        /* 44a042 fld st(0) */
        /* 44a044 faddp st(6), st */
        const double t1095 = RX(t1094 + x[1]);
        /* 44a046 fxch st(5) */
        /* 44a048 fstp dword ptr [esp + 0x1c] */
        XSTF((gp(g, esp) + 0x1c), (float)t1095);
        /* 44a04c jmp 0x44a136 */
        { const double n0_ = x[2]; const double n1_ = x[3]; const double n2_ = x[4]; const double n3_ = x[5]; const double n4_ = x[1]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        R24X_LOOPCHK();
        goto L_44a136;
        L_44a167: COVX(0x44a167);
        /* 44a167 fxch st(2) */
        /* 44a169 fxch st(1) */
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[0]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_44a16b;
        L_449e36: COVX(0x449e36);
        /* 449e36 fld dword ptr [0x905c38] */
        const double t1096 = (double)ldf(g + (uint32_t)(0x905c38u));
        /* 449e3c fcomp st(4) */
        const unsigned t1097 = cmpcc(t1096, x[3]);
        /* 449e3e fnstsw ax */
        ax_sw = swbase | t1097 | (((top0 - 6u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 449e40 test ah, 0x41 */
        /* 449e43 jne 0x449e99 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        goto L_449e99;
        }
        goto L_449e45;
        L_449dc7: COVX(0x449dc7);
        /* 449dc7 fxch st(3) */
        /* 449dc9 fsub qword ptr [0x905c18] */
        const double t1098 = RX(x[3] - ldd(g + (uint32_t)(0x905c18u)));
        /* 449dcf fld dword ptr [esp + 0x18] */
        const double t1099 = (double)ldf((gp(g, esp) + 0x18));
        /* 449dd3 fld dword ptr [esp + 0x40] */
        const double t1100 = (double)ldf((gp(g, esp) + 0x40));
        /* 449dd7 fmul st, st(2) */
        const double t1101 = RX(t1100 * t1098);
        /* 449dd9 fsubp st(1), st */
        const double t1102 = RX(t1099 - t1101);
        /* 449ddb fxch st(6) */
        /* 449ddd fmul qword ptr [0x905c40] */
        const double t1103 = RX(x[5] * ldd(g + (uint32_t)(0x905c40u)));
        /* 449de3 fsubp st(6), st */
        const double t1104 = RX(t1102 - t1103);
        /* 449de5 fld st(4) */
        /* 449de7 fmul qword ptr [0x905c10] */
        const double t1105 = RX(x[4] * ldd(g + (uint32_t)(0x905c10u)));
        /* 449ded fsubp st(6), st */
        const double t1106 = RX(t1104 - t1105);
        /* 449def fld dword ptr [esp + 0x20] */
        const double t1107 = (double)ldf((gp(g, esp) + 0x20));
        /* 449df3 fmul qword ptr [0x905cd0] */
        const double t1108 = RX(t1107 * ldd(g + (uint32_t)(0x905cd0u)));
        /* 449df9 fsubp st(6), st */
        const double t1109 = RX(t1106 - t1108);
        /* 449dfb fxch st(5) */
        /* 449dfd fstp dword ptr [esp + 0x18] */
        XSTF((gp(g, esp) + 0x18), (float)t1109);
        /* 449e01 fld dword ptr [esp + 0x44] */
        const double t1110 = (double)ldf((gp(g, esp) + 0x44));
        /* 449e05 fmulp st(5), st */
        const double t1111 = RX(t1098 * t1110);
        /* 449e07 fld dword ptr [esp + 0x2c] */
        const double t1112 = (double)ldf((gp(g, esp) + 0x2c));
        /* 449e0b fmul qword ptr [0x905c08] */
        const double t1113 = RX(t1112 * ldd(g + (uint32_t)(0x905c08u)));
        /* 449e11 fsubp st(5), st */
        const double t1114 = RX(t1111 - t1113);
        /* 449e13 fld dword ptr [esp + 0x28] */
        const double t1115 = (double)ldf((gp(g, esp) + 0x28));
        /* 449e17 fmul qword ptr [0x905ce8] */
        const double t1116 = RX(t1115 * ldd(g + (uint32_t)(0x905ce8u)));
        /* 449e1d fsubp st(5), st */
        const double t1117 = RX(t1114 - t1116);
        /* 449e1f fld dword ptr [esp + 0x24] */
        const double t1118 = (double)ldf((gp(g, esp) + 0x24));
        /* 449e23 fmul qword ptr [0x905748] */
        const double t1119 = RX(t1118 * ldd(g + (uint32_t)(0x905748u)));
        /* 449e29 fsubp st(5), st */
        const double t1120 = RX(t1117 - t1119);
        /* 449e2b fxch st(4) */
        /* 449e2d fstp dword ptr [esp + 0x14] */
        XSTF((gp(g, esp) + 0x14), (float)t1120);
        /* 449e31 jmp 0x449efa */
        { const double n0_ = x[2]; const double n1_ = x[0]; const double n2_ = x[4]; const double n3_ = x[1]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_449efa;
        L_448175: COVX(0x448175);
        /* 448175 fld dword ptr [0x109dff0] */
        const double t1121 = (double)ldf(g + (uint32_t)(0x109dff0u));
        /* 44817b fcom st(3) */
        const unsigned t1122 = cmpcc(t1121, x[2]);
        /* 44817d fnstsw ax */
        ax_sw = swbase | t1122 | (((top0 - 7u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 44817f test ah, 0x41 */
        /* 448182 jne 0x448215 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t1121; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; const double n5_ = x[4]; const double n6_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; x[6] = n6_; }
        goto L_448215;
        }
        { const double n0_ = t1121; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; const double n5_ = x[4]; const double n6_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; x[6] = n6_; }
        goto L_448188;
        L_448125: COVX(0x448125);
        /* 448125 fxch st(2) */
        /* 448127 fcom qword ptr [0x904eb0] */
        const unsigned t1123 = cmpcc(x[2], ldd(g + (uint32_t)(0x904eb0u)));
        /* 44812d fnstsw ax */
        ax_sw = swbase | t1123 | (((top0 - 6u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 44812f test ah, 0x41 */
        /* 448132 jne 0x448173 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = x[2]; const double n2_ = x[0]; x[0] = n0_; x[2] = n2_; }
        goto L_448173;
        }
        { const double n0_ = x[2]; const double n2_ = x[0]; x[0] = n0_; x[2] = n2_; }
        goto L_448134;
        L_44886d: COVX(0x44886d);
        /* 44886d mov eax, dword ptr [esp + 0x50] */
        eax = rd32((gp(g, esp) + 0x50));
        /* 448871 lea edx, [edx + 4*eax - 0x4] */
        edx = (uint32_t)(edx + 4*eax + 0xfffffffcu);
        /* 448875 mov eax, dword ptr [edx] */
        eax = rd32(gp(g, edx));
        /* 448877 add esi, 0x8 */
        const uint32_t t1124 = (uint32_t)(esi + 0x8u);
        esi = t1124;
        /* 44887a add ebx, 0x8 */
        const uint32_t t1125 = (uint32_t)(ebx + 0x8u);
        ebx = t1125;
        /* 44887d cmp al, -0x1 */
        const uint32_t t1126 = ((eax >> 0) & 0xFFu);
        const uint32_t t1127 = 0xffffffffu;
        /* 44887f jne 0x4483b8 */
        if ((uint8_t)t1126 != (uint8_t)t1127) {
        fl_z = (uint8_t)t1126 == (uint8_t)t1127; fl_s = ((int8_t)(uint8_t)(t1126 - t1127) < 0);
        R24X_LOOPCHK();
        goto L_4483b8;
        }
        fl_z = (uint8_t)t1126 == (uint8_t)t1127; fl_s = ((int8_t)(uint8_t)(t1126 - t1127) < 0);
        goto L_448885;
        L_448788: COVX(0x448788);
        /* 448788 lea ecx, [4*edi] */
        ecx = (uint32_t)(4*edi);
        goto L_44878f;
        L_44841f: COVX(0x44841f);
        /* 44841f fld dword ptr [ebx] */
        const double t1128 = (double)ldf(gp(g, ebx));
        /* 448421 fstp dword ptr [esp + 0x18] */
        XSTF((gp(g, esp) + 0x18), (float)t1128);
        /* 448425 fld dword ptr [ebx + 0x4] */
        const double t1129 = (double)ldf((gp(g, ebx) + 0x4));
        /* 448428 fstp dword ptr [esp + 0x1c] */
        XSTF((gp(g, esp) + 0x1c), (float)t1129);
        /* 44842c fld dword ptr [ebx + 0x8] */
        const double t1130 = (double)ldf((gp(g, ebx) + 0x8));
        /* 44842f add ebx, ecx */
        const uint32_t t1131 = (uint32_t)(ebx + ecx);
        ebx = t1131;
        /* 448431 fstp dword ptr [esp + 0x14] */
        XSTF((gp(g, esp) + 0x14), (float)t1130);
        /* 448435 fld dword ptr [0xb5d210] */
        const double t1132 = (double)ldf(g + (uint32_t)(0xb5d210u));
        /* 44843b fld dword ptr [esp + 0x1c] */
        const double t1133 = (double)ldf((gp(g, esp) + 0x1c));
        /* 44843f fcom st(1) */
        const unsigned t1134 = cmpcc(t1133, t1132);
        /* 448441 fnstsw ax */
        ax_sw = swbase | t1134 | (((top0 - 5u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 448443 fstp st(1) */
        /* 448445 fld dword ptr [esp + 0x18] */
        const double t1135 = (double)ldf((gp(g, esp) + 0x18));
        /* 448449 fld dword ptr [esp + 0x14] */
        const double t1136 = (double)ldf((gp(g, esp) + 0x14));
        /* 44844d test ah, 0x5 */
        /* 448450 jp 0x4484e6 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = t1136; const double n1_ = t1135; const double n2_ = t1133; const double n3_ = x[0]; const double n4_ = x[1]; const double n5_ = x[2]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_4484e6;
        }
        { const double n0_ = t1136; const double n1_ = t1135; const double n2_ = t1133; const double n3_ = x[0]; const double n4_ = x[1]; const double n5_ = x[2]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_448456;
        L_448d7c: COVX(0x448d7c);
        /* 448d7c fstp st(4) */
        /* 448d7e fstp st(1) */
        /* 448d80 fstp st(1) */
        /* 448d82 fstp st(0) */
        /* 448d84 fstp st(0) */
        /* 448d86 pop edi */
        const uint32_t t1137 = rd32(gp(g, esp));
        esp += 4;
        edi = t1137;
        /* 448d87 pop esi */
        const uint32_t t1138 = rd32(gp(g, esp));
        esp += 4;
        esi = t1138;
        /* 448d88 pop ebp */
        const uint32_t t1139 = rd32(gp(g, esp));
        esp += 4;
        ebp = t1139;
        /* 448d89 pop ebx */
        const uint32_t t1140 = rd32(gp(g, esp));
        esp += 4;
        ebx = t1140;
        /* 448d8a add esp, 0x5c */
        const uint32_t t1141 = (uint32_t)(esp + 0x5cu);
        esp = t1141;
        /* 448d8d ret  */
        esp += 4;
        goto out;
        L_448d2e: COVX(0x448d2e);
        /* 448d2e fstp st(0) */
        /* 448d30 jmp 0x448d34 */
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; const double n5_ = x[6]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        R24X_LOOPCHK();
        goto L_448d34;
        L_448bd3: COVX(0x448bd3);
        /* 448bd3 fld dword ptr [0xc773ac] */
        const double t1142 = (double)ldf(g + (uint32_t)(0xc773acu));
        /* 448bd9 fcomp st(3) */
        const unsigned t1143 = cmpcc(t1142, x[2]);
        /* 448bdb fnstsw ax */
        ax_sw = swbase | t1143 | (((top0 - 7u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 448bdd test ah, 0x5 */
        /* 448be0 jp 0x448d2e */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        R24X_LOOPCHK();
        goto L_448d2e;
        }
        goto L_448be6;
        L_448ab2: COVX(0x448ab2);
        /* 448ab2 fstp st(0) */
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; const double n5_ = x[6]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_448ab4;
        L_448a9c: COVX(0x448a9c);
        /* 448a9c fld1  */
        /* 448a9e fcompp  */
        const unsigned t1144 = cmpcc(1.0, x[0]);
        /* 448aa0 fnstsw ax */
        ax_sw = swbase | t1144 | (((top0 - 6u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 448aa2 test ah, 0x5 */
        /* 448aa5 jnp 0x448ab4 */
        if (par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; const double n5_ = x[6]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_448ab4;
        }
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; const double n5_ = x[6]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_448aa7;
        L_449567: COVX(0x449567);
        /* 449567 fld dword ptr [0x905d08] */
        const double t1145 = (double)ldf(g + (uint32_t)(0x905d08u));
        /* 44956d fcomp st(2) */
        const unsigned t1146 = cmpcc(t1145, x[1]);
        /* 44956f fnstsw ax */
        ax_sw = swbase | t1146 | (((top0 - 7u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 449571 test ah, 0x41 */
        /* 449574 jne 0x4495a8 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        goto L_4495a8;
        }
        goto L_449576;
        L_449523: COVX(0x449523);
        /* 449523 fsub st(1), st */
        const double t1147 = RX(x[1] - x[0]);
        /* 449525 add esi, 0x8 */
        const uint32_t t1148 = (uint32_t)(esi + 0x8u);
        esi = t1148;
        /* 449528 fld dword ptr [esp + 0x2c] */
        const double t1149 = (double)ldf((gp(g, esp) + 0x2c));
        /* 44952c fmul st, st(2) */
        const double t1150 = RX(t1149 * t1147);
        /* 44952e fsubp st(3), st */
        const double t1151 = RX(x[2] - t1150);
        /* 449530 fld st(5) */
        /* 449532 fmul qword ptr [0x905788] */
        const double t1152 = RX(x[5] * ldd(g + (uint32_t)(0x905788u)));
        /* 449538 fsubp st(3), st */
        const double t1153 = RX(t1151 - t1152);
        /* 44953a fld st(6) */
        /* 44953c fmul st, st(4) */
        const double t1154 = RX(x[6] * x[3]);
        /* 44953e fsubp st(3), st */
        const double t1155 = RX(t1153 - t1154);
        /* 449540 fxch st(2) */
        /* 449542 fstp dword ptr [esi - 0x8] */
        XSTF((gp(g, esi) - 0x8), (float)t1155);
        /* 449545 fmul dword ptr [esp + 0x20] */
        const double t1156 = RX(t1147 * (double)ldf((gp(g, esp) + 0x20)));
        /* 449549 fld dword ptr [esp + 0x28] */
        const double t1157 = (double)ldf((gp(g, esp) + 0x28));
        /* 44954d fmul qword ptr [0x904e98] */
        const double t1158 = RX(t1157 * ldd(g + (uint32_t)(0x904e98u)));
        /* 449553 fsubp st(1), st */
        const double t1159 = RX(t1156 - t1158);
        /* 449555 fld st(3) */
        /* 449557 fmul qword ptr [0x905738] */
        const double t1160 = RX(x[4] * ldd(g + (uint32_t)(0x905738u)));
        /* 44955d fsubp st(1), st */
        const double t1161 = RX(t1159 - t1160);
        /* 44955f fstp dword ptr [esi - 0x4] */
        XSTF((gp(g, esi) - 0x4), (float)t1161);
        /* 449562 jmp 0x4496a1 */
        { const double n1_ = x[3]; const double n2_ = x[4]; const double n3_ = x[5]; const double n4_ = x[6]; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        fl_z = t1148 == 0; fl_s = ((int32_t)t1148 < 0);
        R24X_LOOPCHK();
        goto L_4496a1;
        L_44985c: COVX(0x44985c);
        /* 44985c fld dword ptr [esp + 0x44] */
        const double t1162 = (double)ldf((gp(g, esp) + 0x44));
        /* 449860 fxch st(2) */
        { const double n0_ = x[1]; const double n1_ = x[0]; const double n2_ = t1162; const double n3_ = x[2]; const double n4_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        R24X_LOOPCHK();
        goto L_449862;
        L_449b47: COVX(0x449b47);
        /* 449b47 fstp st(3) */
        /* 449b49 fstp st(2) */
        /* 449b4b fstp st(0) */
        /* 449b4d fstp st(0) */
        /* 449b4f pop edi */
        const uint32_t t1163 = rd32(gp(g, esp));
        esp += 4;
        edi = t1163;
        /* 449b50 pop esi */
        const uint32_t t1164 = rd32(gp(g, esp));
        esp += 4;
        esi = t1164;
        /* 449b51 pop ebp */
        const uint32_t t1165 = rd32(gp(g, esp));
        esp += 4;
        ebp = t1165;
        /* 449b52 pop ebx */
        const uint32_t t1166 = rd32(gp(g, esp));
        esp += 4;
        ebx = t1166;
        /* 449b53 add esp, 0x5c */
        const uint32_t t1167 = (uint32_t)(esp + 0x5cu);
        esp = t1167;
        /* 449b56 ret  */
        esp += 4;
        goto out;
        L_449ac3: COVX(0x449ac3);
        /* 449ac3 fstp st(3) */
        /* 449ac5 fld dword ptr [0x9055d0] */
        const double t1168 = (double)ldf(g + (uint32_t)(0x9055d0u));
        /* 449acb fcomp st(3) */
        const unsigned t1169 = cmpcc(t1168, x[0]);
        /* 449acd fnstsw ax */
        ax_sw = swbase | t1169 | (((top0 - 5u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 449acf test ah, 0x41 */
        /* 449ad2 jne 0x4499b4 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[0]; const double n3_ = x[4]; const double n4_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_4499b4;
        }
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[0]; const double n3_ = x[4]; const double n4_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_449ad8;
        L_449a80: COVX(0x449a80);
        /* 449a80 fsub qword ptr [0x905c30] */
        const double t1170 = RX(x[0] - ldd(g + (uint32_t)(0x905c30u)));
        /* 449a86 fld dword ptr [esp + 0x14] */
        const double t1171 = (double)ldf((gp(g, esp) + 0x14));
        /* 449a8a fxch st(4) */
        /* 449a8c fmul st, st(1) */
        const double t1172 = RX(x[3] * t1170);
        /* 449a8e fsubp st(4), st */
        const double t1173 = RX(t1171 - t1172);
        /* 449a90 fld st(4) */
        /* 449a92 fmul qword ptr [0x904dd0] */
        const double t1174 = RX(x[4] * ldd(g + (uint32_t)(0x904dd0u)));
        /* 449a98 fsubp st(4), st */
        const double t1175 = RX(t1173 - t1174);
        /* 449a9a fld st(5) */
        /* 449a9c fmul qword ptr [0x905ce0] */
        const double t1176 = RX(x[5] * ldd(g + (uint32_t)(0x905ce0u)));
        /* 449aa2 fsubp st(4), st */
        const double t1177 = RX(t1175 - t1176);
        /* 449aa4 fxch st(3) */
        /* 449aa6 fstp dword ptr [esp + 0x14] */
        XSTF((gp(g, esp) + 0x14), (float)t1177);
        /* 449aaa fld dword ptr [esp + 0x2c] */
        const double t1178 = (double)ldf((gp(g, esp) + 0x2c));
        /* 449aae fmulp st(3), st */
        const double t1179 = RX(t1170 * t1178);
        /* 449ab0 fld st(0) */
        /* 449ab2 fsubp st(3), st */
        const double t1180 = RX(t1179 - x[1]);
        /* 449ab4 fld st(1) */
        /* 449ab6 fmul qword ptr [0x905730] */
        const double t1181 = RX(x[2] * ldd(g + (uint32_t)(0x905730u)));
        /* 449abc fsubp st(3), st */
        const double t1182 = RX(t1180 - t1181);
        /* 449abe jmp 0x4499c6 */
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = t1182; const double n3_ = x[4]; const double n4_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        R24X_LOOPCHK();
        goto L_4499c6;
        L_4499b2: COVX(0x4499b2);
        /* 4499b2 fstp st(0) */
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_4499b4;
        L_44998c: COVX(0x44998c);
        /* 44998c fsub st(3), st */
        const double t1183 = RX(x[3] - x[0]);
        /* 44998e fld dword ptr [esp + 0x14] */
        const double t1184 = (double)ldf((gp(g, esp) + 0x14));
        /* 449992 fld st(5) */
        /* 449994 fmul st, st(5) */
        const double t1185 = RX(x[4] * t1183);
        /* 449996 fsubp st(1), st */
        const double t1186 = RX(t1184 - t1185);
        /* 449998 fld st(6) */
        /* 44999a fmulp st(2), st */
        const double t1187 = RX(x[0] * x[5]);
        /* 44999c fsubrp st(1), st */
        const double t1188 = RX(t1186 - t1187);
        /* 44999e fstp dword ptr [esp + 0x14] */
        XSTF((gp(g, esp) + 0x14), (float)t1188);
        /* 4499a2 fld st(0) */
        /* 4499a4 fmulp st(3), st */
        const double t1189 = RX(t1183 * x[1]);
        /* 4499a6 fld st(1) */
        /* 4499a8 fmul qword ptr [0x905240] */
        const double t1190 = RX(x[2] * ldd(g + (uint32_t)(0x905240u)));
        /* 4499ae fsubp st(3), st */
        const double t1191 = RX(t1189 - t1190);
        /* 4499b0 jmp 0x4499c6 */
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = t1191; const double n3_ = x[4]; const double n4_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        R24X_LOOPCHK();
        goto L_4499c6;
        L_44a099: COVX(0x44a099);
        /* 44a099 fstp st(6) */
        /* 44a09b fld qword ptr [0x905240] */
        const double t1192 = ldd(g + (uint32_t)(0x905240u));
        /* 44a0a1 fcom st(6) */
        const unsigned t1193 = cmpcc(t1192, x[0]);
        /* 44a0a3 fnstsw ax */
        ax_sw = swbase | t1193 | (((top0 - 7u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 44a0a5 test ah, 0x5 */
        /* 44a0a8 jp 0x44a0ce */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = t1192; const double n6_ = x[0]; x[0] = n0_; x[6] = n6_; }
        goto L_44a0ce;
        }
        { const double n0_ = t1192; const double n6_ = x[0]; x[0] = n0_; x[6] = n6_; }
        goto L_44a0aa;
        L_44a060: COVX(0x44a060);
        /* 44a060 fadd qword ptr [0x905c00] */
        const double t1194 = RX(x[0] + ldd(g + (uint32_t)(0x905c00u)));
        /* 44a066 fmul st(6), st */
        const double t1195 = RX(x[6] * t1194);
        /* 44a068 fld dword ptr [esp + 0x14] */
        const double t1196 = (double)ldf((gp(g, esp) + 0x14));
        /* 44a06c faddp st(7), st */
        const double t1197 = RX(t1195 + t1196);
        /* 44a06e fld dword ptr [esp + 0x30] */
        const double t1198 = (double)ldf((gp(g, esp) + 0x30));
        /* 44a072 fsubp st(7), st */
        const double t1199 = RX(t1197 - t1198);
        /* 44a074 fld st(2) */
        /* 44a076 fsubp st(7), st */
        const double t1200 = RX(t1199 - x[2]);
        /* 44a078 fxch st(6) */
        /* 44a07a fstp dword ptr [esp + 0x14] */
        XSTF((gp(g, esp) + 0x14), (float)t1200);
        /* 44a07e fld dword ptr [esp + 0x2c] */
        const double t1201 = (double)ldf((gp(g, esp) + 0x2c));
        /* 44a082 fmulp st(6), st */
        const double t1202 = RX(t1194 * t1201);
        /* 44a084 fld dword ptr [esp + 0x34] */
        const double t1203 = (double)ldf((gp(g, esp) + 0x34));
        /* 44a088 fsubp st(6), st */
        const double t1204 = RX(t1202 - t1203);
        /* 44a08a fld st(0) */
        /* 44a08c fsubp st(6), st */
        const double t1205 = RX(t1204 - x[1]);
        /* 44a08e fxch st(5) */
        /* 44a090 fstp dword ptr [esp + 0x1c] */
        XSTF((gp(g, esp) + 0x1c), (float)t1205);
        /* 44a094 jmp 0x44a136 */
        { const double n0_ = x[2]; const double n1_ = x[3]; const double n2_ = x[4]; const double n3_ = x[5]; const double n4_ = x[1]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        R24X_LOOPCHK();
        goto L_44a136;
        L_44a16b: COVX(0x44a16b);
        /* 44a16b dec ecx */
        const uint32_t t1206 = (uint32_t)(ecx - 1u);
        ecx = t1206;
        /* 44a16c test ecx, ecx */
        const uint32_t t1207 = (ecx & ecx);
        /* 44a16e jg 0x449d42 */
        if ((int32_t)t1207 > 0) {
        fl_z = t1207 == 0; fl_s = ((int32_t)t1207 < 0);
        goto L_449d42;
        }
        fl_z = t1207 == 0; fl_s = ((int32_t)t1207 < 0);
        goto L_44a174;
        L_449e99: COVX(0x449e99);
        /* 449e99 fstp st(5) */
        /* 449e9b fld qword ptr [0x905cd0] */
        const double t1208 = ldd(g + (uint32_t)(0x905cd0u));
        /* 449ea1 fcom st(3) */
        const unsigned t1209 = cmpcc(t1208, x[3]);
        /* 449ea3 fnstsw ax */
        ax_sw = swbase | t1209 | (((top0 - 6u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 449ea5 test ah, 0x41 */
        /* 449ea8 jne 0x449ed6 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t1208; const double n5_ = x[0]; x[0] = n0_; x[5] = n5_; }
        goto L_449ed6;
        }
        { const double n0_ = t1208; const double n5_ = x[0]; x[0] = n0_; x[5] = n5_; }
        goto L_449eaa;
        L_449e45: COVX(0x449e45);
        /* 449e45 fxch st(3) */
        /* 449e47 fsub qword ptr [0x905c30] */
        const double t1210 = RX(x[3] - ldd(g + (uint32_t)(0x905c30u)));
        /* 449e4d fld dword ptr [esp + 0x18] */
        const double t1211 = (double)ldf((gp(g, esp) + 0x18));
        /* 449e51 fxch st(6) */
        /* 449e53 fmul st, st(1) */
        const double t1212 = RX(x[5] * t1210);
        /* 449e55 fsubp st(6), st */
        const double t1213 = RX(t1211 - t1212);
        /* 449e57 fld st(4) */
        /* 449e59 fmul qword ptr [0x905c10] */
        const double t1214 = RX(x[4] * ldd(g + (uint32_t)(0x905c10u)));
        /* 449e5f fsubp st(6), st */
        const double t1215 = RX(t1213 - t1214);
        /* 449e61 fld dword ptr [esp + 0x20] */
        const double t1216 = (double)ldf((gp(g, esp) + 0x20));
        /* 449e65 fmul qword ptr [0x905cd0] */
        const double t1217 = RX(t1216 * ldd(g + (uint32_t)(0x905cd0u)));
        /* 449e6b fsubp st(6), st */
        const double t1218 = RX(t1215 - t1217);
        /* 449e6d fxch st(5) */
        /* 449e6f fstp dword ptr [esp + 0x18] */
        XSTF((gp(g, esp) + 0x18), (float)t1218);
        /* 449e73 fld dword ptr [esp + 0x2c] */
        const double t1219 = (double)ldf((gp(g, esp) + 0x2c));
        /* 449e77 fmulp st(5), st */
        const double t1220 = RX(t1210 * t1219);
        /* 449e79 fld dword ptr [esp + 0x28] */
        const double t1221 = (double)ldf((gp(g, esp) + 0x28));
        /* 449e7d fmul qword ptr [0x905ce8] */
        const double t1222 = RX(t1221 * ldd(g + (uint32_t)(0x905ce8u)));
        /* 449e83 fsubp st(5), st */
        const double t1223 = RX(t1220 - t1222);
        /* 449e85 fld dword ptr [esp + 0x24] */
        const double t1224 = (double)ldf((gp(g, esp) + 0x24));
        /* 449e89 fmul qword ptr [0x905748] */
        const double t1225 = RX(t1224 * ldd(g + (uint32_t)(0x905748u)));
        /* 449e8f fsubp st(5), st */
        const double t1226 = RX(t1223 - t1225);
        /* 449e91 fxch st(4) */
        /* 449e93 fstp dword ptr [esp + 0x14] */
        XSTF((gp(g, esp) + 0x14), (float)t1226);
        /* 449e97 jmp 0x449efa */
        { const double n0_ = x[2]; const double n1_ = x[0]; const double n2_ = x[4]; const double n3_ = x[1]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_449efa;
        L_449efa: COVX(0x449efa);
        /* 449efa fld dword ptr [esi] */
        const double t1227 = (double)ldf(gp(g, esi));
        /* 449efc add esi, 0x4 */
        const uint32_t t1228 = (uint32_t)(esi + 0x4u);
        esi = t1228;
        /* 449eff fld dword ptr [esp + 0x38] */
        const double t1229 = (double)ldf((gp(g, esp) + 0x38));
        /* 449f03 add esi, 0x4 */
        const uint32_t t1230 = (uint32_t)(esi + 0x4u);
        esi = t1230;
        /* 449f06 fld st(0) */
        /* 449f08 add esi, 0x10 */
        const uint32_t t1231 = (uint32_t)(esi + 0x10u);
        esi = t1231;
        /* 449f0b fmulp st(2), st */
        const double t1232 = RX(t1227 * t1229);
        /* 449f0d fld dword ptr [esp + 0x14] */
        const double t1233 = (double)ldf((gp(g, esp) + 0x14));
        /* 449f11 fld qword ptr [esp + 0x60] */
        const double t1234 = ldd((gp(g, esp) + 0x60));
        /* 449f15 fmul st(1), st */
        const double t1235 = RX(t1233 * t1234);
        /* 449f17 fxch st(3) */
        /* 449f19 faddp st(1), st */
        const double t1236 = RX(t1235 + t1232);
        /* 449f1b fstp dword ptr [esi - 0x18] */
        XSTF((gp(g, esi) - 0x18), (float)t1236);
        /* 449f1e fld dword ptr [esi - 0x14] */
        const double t1237 = (double)ldf((gp(g, esi) - 0x14));
        /* 449f21 fmul st, st(1) */
        const double t1238 = RX(t1237 * t1229);
        /* 449f23 fld dword ptr [esp + 0x18] */
        const double t1239 = (double)ldf((gp(g, esp) + 0x18));
        /* 449f27 fmul st, st(3) */
        const double t1240 = RX(t1239 * t1234);
        /* 449f29 faddp st(1), st */
        const double t1241 = RX(t1238 + t1240);
        /* 449f2b fstp dword ptr [esi - 0x14] */
        XSTF((gp(g, esi) - 0x14), (float)t1241);
        /* 449f2e fxch st(2) */
        /* 449f30 fstp dword ptr [esi - 0x10] */
        XSTF((gp(g, esi) - 0x10), (float)x[0]);
        /* 449f33 jmp 0x44a16b */
        { const double n0_ = t1234; const double n1_ = t1229; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        fl_z = t1231 == 0; fl_s = ((int32_t)t1231 < 0);
        R24X_LOOPCHK();
        goto L_44a16b;
        L_448215: COVX(0x448215);
        /* 448215 fstp st(0) */
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; const double n5_ = x[6]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_448217;
        L_448188: COVX(0x448188);
        /* 448188 fld dword ptr [0x145d484] */
        const double t1242 = (double)ldf(g + (uint32_t)(0x145d484u));
        /* 44818e fcomp st(4) */
        const unsigned t1243 = cmpcc(t1242, x[3]);
        /* 448190 fnstsw ax */
        ax_sw = swbase | t1243 | (((top0 - 7u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 448192 test ah, 0x5 */
        /* 448195 jp 0x448215 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        R24X_LOOPCHK();
        goto L_448215;
        }
        goto L_448197;
        L_448173: COVX(0x448173);
        /* 448173 fxch st(2) */
        { const double n0_ = x[2]; const double n2_ = x[0]; x[0] = n0_; x[2] = n2_; }
        R24X_LOOPCHK();
        goto L_448175;
        L_448134: COVX(0x448134);
        /* 448134 fld1  */
        /* 448136 fcomp st(2) */
        const unsigned t1244 = cmpcc(1.0, x[1]);
        /* 448138 fnstsw ax */
        ax_sw = swbase | t1244 | (((top0 - 6u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 44813a test ah, 0x41 */
        /* 44813d jne 0x448173 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        R24X_LOOPCHK();
        goto L_448173;
        }
        goto L_44813f;
        L_448885: COVX(0x448885);
        /* 448885 fstp st(0) */
        /* 448887 fstp st(1) */
        /* 448889 fstp st(0) */
        /* 44888b pop edi */
        const uint32_t t1245 = rd32(gp(g, esp));
        esp += 4;
        edi = t1245;
        /* 44888c pop esi */
        const uint32_t t1246 = rd32(gp(g, esp));
        esp += 4;
        esi = t1246;
        /* 44888d pop ebp */
        const uint32_t t1247 = rd32(gp(g, esp));
        esp += 4;
        ebp = t1247;
        /* 44888e pop ebx */
        const uint32_t t1248 = rd32(gp(g, esp));
        esp += 4;
        ebx = t1248;
        /* 44888f add esp, 0x5c */
        const uint32_t t1249 = (uint32_t)(esp + 0x5cu);
        esp = t1249;
        /* 448892 ret  */
        esp += 4;
        goto out;
        L_44878f: COVX(0x44878f);
        /* 44878f fld dword ptr [ebx] */
        const double t1250 = (double)ldf(gp(g, ebx));
        /* 448791 fstp dword ptr [esp + 0x18] */
        XSTF((gp(g, esp) + 0x18), (float)t1250);
        /* 448795 fld dword ptr [ebx + 0x4] */
        const double t1251 = (double)ldf((gp(g, ebx) + 0x4));
        /* 448798 fstp dword ptr [esp + 0x1c] */
        XSTF((gp(g, esp) + 0x1c), (float)t1251);
        /* 44879c fld dword ptr [ebx + 0x8] */
        const double t1252 = (double)ldf((gp(g, ebx) + 0x8));
        /* 44879f add ebx, ecx */
        const uint32_t t1253 = (uint32_t)(ebx + ecx);
        ebx = t1253;
        /* 4487a1 fstp dword ptr [esp + 0x14] */
        XSTF((gp(g, esp) + 0x14), (float)t1252);
        /* 4487a5 fld dword ptr [0xb5d210] */
        const double t1254 = (double)ldf(g + (uint32_t)(0xb5d210u));
        /* 4487ab fld dword ptr [esp + 0x1c] */
        const double t1255 = (double)ldf((gp(g, esp) + 0x1c));
        /* 4487af fcom st(1) */
        const unsigned t1256 = cmpcc(t1255, t1254);
        /* 4487b1 fnstsw ax */
        ax_sw = swbase | t1256 | (((top0 - 5u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4487b3 fstp st(1) */
        /* 4487b5 fld dword ptr [esp + 0x18] */
        const double t1257 = (double)ldf((gp(g, esp) + 0x18));
        /* 4487b9 fld dword ptr [esp + 0x14] */
        const double t1258 = (double)ldf((gp(g, esp) + 0x14));
        /* 4487bd test ah, 0x5 */
        /* 4487c0 jp 0x448856 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = t1258; const double n1_ = t1257; const double n2_ = t1255; const double n3_ = x[0]; const double n4_ = x[1]; const double n5_ = x[2]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_448856;
        }
        { const double n0_ = t1258; const double n1_ = t1257; const double n2_ = t1255; const double n3_ = x[0]; const double n4_ = x[1]; const double n5_ = x[2]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_4487c6;
        L_4484e6: COVX(0x4484e6);
        /* 4484e6 fxch st(1) */
        /* 4484e8 fstp dword ptr [esi] */
        XSTF(gp(g, esi), (float)x[1]);
        /* 4484ea fxch st(1) */
        /* 4484ec fstp dword ptr [esi + 0x4] */
        XSTF((gp(g, esi) + 0x4), (float)x[2]);
        { const double n1_ = x[3]; const double n2_ = x[4]; const double n3_ = x[5]; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_4484ef;
        L_448456: COVX(0x448456);
        /* 448456 fxch st(2) */
        /* 448458 fcom qword ptr [0x905d10] */
        const unsigned t1259 = cmpcc(x[2], ldd(g + (uint32_t)(0x905d10u)));
        /* 44845e fnstsw ax */
        ax_sw = swbase | t1259 | (((top0 - 6u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 448460 test ah, 0x41 */
        /* 448463 jne 0x4484e4 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = x[2]; const double n2_ = x[0]; x[0] = n0_; x[2] = n2_; }
        goto L_4484e4;
        }
        { const double n0_ = x[2]; const double n2_ = x[0]; x[0] = n0_; x[2] = n2_; }
        goto L_448465;
        L_448be6: COVX(0x448be6);
        /* 448be6 fld dword ptr [0x1286dd4] */
        const double t1260 = (double)ldf(g + (uint32_t)(0x1286dd4u));
        /* 448bec fcomp st(2) */
        const unsigned t1261 = cmpcc(t1260, x[1]);
        /* 448bee fnstsw ax */
        ax_sw = swbase | t1261 | (((top0 - 7u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 448bf0 test ah, 0x5 */
        /* 448bf3 jp 0x448c56 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_448c56;
        }
        goto L_448bf5;
        L_448ab4: COVX(0x448ab4);
        /* 448ab4 fld qword ptr [0x905230] */
        const double t1262 = ldd(g + (uint32_t)(0x905230u));
        /* 448aba fcom st(1) */
        const unsigned t1263 = cmpcc(t1262, x[0]);
        /* 448abc fnstsw ax */
        ax_sw = swbase | t1263 | (((top0 - 7u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 448abe test ah, 0x5 */
        /* 448ac1 jp 0x448b17 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = t1262; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; const double n5_ = x[4]; const double n6_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; x[6] = n6_; }
        goto L_448b17;
        }
        { const double n0_ = t1262; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; const double n5_ = x[4]; const double n6_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; x[6] = n6_; }
        goto L_448ac3;
        L_448aa7: COVX(0x448aa7);
        /* 448aa7 fld qword ptr [0x905748] */
        const double t1264 = ldd(g + (uint32_t)(0x905748u));
        /* 448aad jmp 0x448bc0 */
        { const double n0_ = t1264; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; const double n5_ = x[4]; const double n6_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; x[6] = n6_; }
        R24X_LOOPCHK();
        goto L_448bc0;
        L_4495a8: COVX(0x4495a8);
        /* 4495a8 fstp st(0) */
        /* 4495aa add esi, 0x8 */
        const uint32_t t1265 = (uint32_t)(esi + 0x8u);
        esi = t1265;
        /* 4495ad fld st(0) */
        /* 4495af fmul st, st(6) */
        const double t1266 = RX(x[1] * x[6]);
        /* 4495b1 fsubp st(2), st */
        const double t1267 = RX(x[2] - t1266);
        /* 4495b3 fxch st(1) */
        /* 4495b5 fstp dword ptr [esi - 0x8] */
        XSTF((gp(g, esi) - 0x8), (float)t1267);
        /* 4495b8 fmul st, st(2) */
        const double t1268 = RX(x[1] * x[4]);
        /* 4495ba fstp dword ptr [esi - 0x4] */
        XSTF((gp(g, esi) - 0x4), (float)t1268);
        /* 4495bd fld qword ptr [0x905cb8] */
        const double t1269 = ldd(g + (uint32_t)(0x905cb8u));
        /* 4495c3 jmp 0x4496a1 */
        { const double n0_ = t1269; const double n1_ = x[3]; const double n2_ = x[4]; const double n3_ = x[5]; const double n4_ = x[6]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        fl_z = t1265 == 0; fl_s = ((int32_t)t1265 < 0);
        R24X_LOOPCHK();
        goto L_4496a1;
        L_449576: COVX(0x449576);
        /* 449576 fsubr st, st(1) */
        const double t1270 = RX(x[1] - x[0]);
        /* 449578 add esi, 0x8 */
        const uint32_t t1271 = (uint32_t)(esi + 0x8u);
        esi = t1271;
        /* 44957b fmul st, st(5) */
        const double t1272 = RX(t1270 * x[5]);
        /* 44957d fsubp st(2), st */
        const double t1273 = RX(x[2] - t1272);
        /* 44957f fld st(5) */
        /* 449581 fmul st, st(3) */
        const double t1274 = RX(x[6] * x[3]);
        /* 449583 fsubp st(2), st */
        const double t1275 = RX(t1273 - t1274);
        /* 449585 fxch st(1) */
        /* 449587 fstp dword ptr [esi - 0x8] */
        XSTF((gp(g, esi) - 0x8), (float)t1275);
        /* 44958a fsub st, st(1) */
        const double t1276 = RX(x[1] - x[3]);
        /* 44958c fmul dword ptr [esp + 0x28] */
        const double t1277 = RX(t1276 * (double)ldf((gp(g, esp) + 0x28)));
        /* 449590 fld st(2) */
        /* 449592 fmul qword ptr [0x905738] */
        const double t1278 = RX(x[4] * ldd(g + (uint32_t)(0x905738u)));
        /* 449598 fsubp st(1), st */
        const double t1279 = RX(t1277 - t1278);
        /* 44959a fstp dword ptr [esi - 0x4] */
        XSTF((gp(g, esi) - 0x4), (float)t1279);
        /* 44959d fld qword ptr [0x905cb8] */
        const double t1280 = ldd(g + (uint32_t)(0x905cb8u));
        /* 4495a3 jmp 0x4496a1 */
        { const double n0_ = t1280; const double n1_ = x[3]; const double n2_ = x[4]; const double n3_ = x[5]; const double n4_ = x[6]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        fl_z = t1271 == 0; fl_s = ((int32_t)t1271 < 0);
        R24X_LOOPCHK();
        goto L_4496a1;
        L_4499b4: COVX(0x4499b4);
        /* 4499b4 fld dword ptr [esp + 0x14] */
        const double t1281 = (double)ldf((gp(g, esp) + 0x14));
        /* 4499b8 fld st(5) */
        /* 4499ba fmul st, st(4) */
        const double t1282 = RX(x[4] * x[2]);
        /* 4499bc fsubp st(1), st */
        const double t1283 = RX(t1281 - t1282);
        /* 4499be fstp dword ptr [esp + 0x14] */
        XSTF((gp(g, esp) + 0x14), (float)t1283);
        /* 4499c2 fld st(1) */
        /* 4499c4 fmulp st(3), st */
        const double t1284 = RX(x[2] * x[1]);
        { const double n2_ = t1284; x[2] = n2_; }
        R24X_LOOPCHK();
        goto L_4499c6;
        L_449ad8: COVX(0x449ad8);
        /* 449ad8 fld qword ptr [0x905ce0] */
        const double t1285 = ldd(g + (uint32_t)(0x905ce0u));
        /* 449ade fsub st(3), st */
        const double t1286 = RX(x[2] - t1285);
        /* 449ae0 fld dword ptr [esp + 0x14] */
        const double t1287 = (double)ldf((gp(g, esp) + 0x14));
        /* 449ae4 fld st(5) */
        /* 449ae6 fmul st, st(5) */
        const double t1288 = RX(x[3] * t1286);
        /* 449ae8 fsubp st(1), st */
        const double t1289 = RX(t1287 - t1288);
        /* 449aea fld st(6) */
        /* 449aec fmulp st(2), st */
        const double t1290 = RX(t1285 * x[4]);
        /* 449aee fsubrp st(1), st */
        const double t1291 = RX(t1289 - t1290);
        /* 449af0 fstp dword ptr [esp + 0x14] */
        XSTF((gp(g, esp) + 0x14), (float)t1291);
        /* 449af4 fld st(0) */
        /* 449af6 fmulp st(3), st */
        const double t1292 = RX(t1286 * x[0]);
        /* 449af8 fld st(1) */
        /* 449afa fmul qword ptr [0x905730] */
        const double t1293 = RX(x[1] * ldd(g + (uint32_t)(0x905730u)));
        /* 449b00 fsubp st(3), st */
        const double t1294 = RX(t1292 - t1293);
        /* 449b02 jmp 0x4499c6 */
        { const double n2_ = t1294; x[2] = n2_; }
        R24X_LOOPCHK();
        goto L_4499c6;
        L_44a0ce: COVX(0x44a0ce);
        /* 44a0ce fxch st(6) */
        /* 44a0d0 fcom qword ptr [0x905c60] */
        const unsigned t1295 = cmpcc(x[6], ldd(g + (uint32_t)(0x905c60u)));
        /* 44a0d6 fnstsw ax */
        ax_sw = swbase | t1295 | (((top0 - 7u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 44a0d8 test ah, 0x5 */
        /* 44a0db jp 0x44a0ff */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = x[6]; const double n6_ = x[0]; x[0] = n0_; x[6] = n6_; }
        goto L_44a0ff;
        }
        { const double n0_ = x[6]; const double n6_ = x[0]; x[0] = n0_; x[6] = n6_; }
        goto L_44a0dd;
        L_44a0aa: COVX(0x44a0aa);
        /* 44a0aa fsubp st(6), st */
        const double t1296 = RX(x[6] - x[0]);
        /* 44a0ac fld dword ptr [esp + 0x14] */
        const double t1297 = (double)ldf((gp(g, esp) + 0x14));
        /* 44a0b0 fld st(5) */
        /* 44a0b2 fmul st, st(7) */
        const double t1298 = RX(x[5] * t1296);
        /* 44a0b4 fsubp st(1), st */
        const double t1299 = RX(t1297 - t1298);
        /* 44a0b6 fsub st, st(2) */
        const double t1300 = RX(t1299 - x[2]);
        /* 44a0b8 fstp dword ptr [esp + 0x14] */
        XSTF((gp(g, esp) + 0x14), (float)t1300);
        /* 44a0bc fld dword ptr [esp + 0x28] */
        const double t1301 = (double)ldf((gp(g, esp) + 0x28));
        /* 44a0c0 fmulp st(6), st */
        const double t1302 = RX(t1296 * t1301);
        /* 44a0c2 fld st(0) */
        /* 44a0c4 faddp st(6), st */
        const double t1303 = RX(t1302 + x[1]);
        /* 44a0c6 fxch st(5) */
        /* 44a0c8 fstp dword ptr [esp + 0x1c] */
        XSTF((gp(g, esp) + 0x1c), (float)t1303);
        /* 44a0cc jmp 0x44a136 */
        { const double n0_ = x[2]; const double n1_ = x[3]; const double n2_ = x[4]; const double n3_ = x[5]; const double n4_ = x[1]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        R24X_LOOPCHK();
        goto L_44a136;
        L_449d42: COVX(0x449d42);
        /* 449d42 fld dword ptr [esp + 0x48] */
        const double t1304 = (double)ldf((gp(g, esp) + 0x48));
        /* 449d46 fxch st(5) */
        /* 449d48 fxch st(2) */
        /* 449d4a fxch st(3) */
        /* 449d4c fxch st(1) */
        /* 449d4e fxch st(2) */
        /* 449d50 fxch st(1) */
        { const double n0_ = x[2]; const double n1_ = x[4]; const double n2_ = x[0]; const double n3_ = x[1]; const double n4_ = x[3]; const double n5_ = t1304; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        R24X_LOOPCHK();
        goto L_449d52;
        L_44a174: COVX(0x44a174);
        /* 44a174 fstp st(0) */
        /* 44a176 fstp st(3) */
        /* 44a178 fstp st(0) */
        /* 44a17a fstp st(0) */
        /* 44a17c fstp st(0) */
        /* 44a17e pop edi */
        const uint32_t t1305 = rd32(gp(g, esp));
        esp += 4;
        edi = t1305;
        /* 44a17f pop esi */
        const uint32_t t1306 = rd32(gp(g, esp));
        esp += 4;
        esi = t1306;
        /* 44a180 pop ebp */
        const uint32_t t1307 = rd32(gp(g, esp));
        esp += 4;
        ebp = t1307;
        /* 44a181 pop ebx */
        const uint32_t t1308 = rd32(gp(g, esp));
        esp += 4;
        ebx = t1308;
        /* 44a182 add esp, 0x5c */
        const uint32_t t1309 = (uint32_t)(esp + 0x5cu);
        esp = t1309;
        /* 44a185 ret  */
        esp += 4;
        goto out;
        L_449ed6: COVX(0x449ed6);
        /* 449ed6 fstp st(0) */
        /* 449ed8 fld dword ptr [esp + 0x18] */
        const double t1310 = (double)ldf((gp(g, esp) + 0x18));
        /* 449edc fld st(3) */
        /* 449ede fmul dword ptr [esp + 0x20] */
        const double t1311 = RX(x[3] * (double)ldf((gp(g, esp) + 0x20)));
        /* 449ee2 fsubp st(1), st */
        const double t1312 = RX(t1310 - t1311);
        /* 449ee4 fstp dword ptr [esp + 0x18] */
        XSTF((gp(g, esp) + 0x18), (float)t1312);
        /* 449ee8 fld dword ptr [esp + 0x24] */
        const double t1313 = (double)ldf((gp(g, esp) + 0x24));
        /* 449eec fmulp st(3), st */
        const double t1314 = RX(x[3] * t1313);
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = t1314; const double n3_ = x[4]; const double n4_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_449eee;
        L_449eaa: COVX(0x449eaa);
        /* 449eaa fsub st(3), st */
        const double t1315 = RX(x[3] - x[0]);
        /* 449eac fld dword ptr [esp + 0x18] */
        const double t1316 = (double)ldf((gp(g, esp) + 0x18));
        /* 449eb0 fld st(5) */
        /* 449eb2 fmul st, st(5) */
        const double t1317 = RX(x[4] * t1315);
        /* 449eb4 fsubp st(1), st */
        const double t1318 = RX(t1316 - t1317);
        /* 449eb6 fld dword ptr [esp + 0x20] */
        const double t1319 = (double)ldf((gp(g, esp) + 0x20));
        /* 449eba fmulp st(2), st */
        const double t1320 = RX(x[0] * t1319);
        /* 449ebc fsubrp st(1), st */
        const double t1321 = RX(t1318 - t1320);
        /* 449ebe fstp dword ptr [esp + 0x18] */
        XSTF((gp(g, esp) + 0x18), (float)t1321);
        /* 449ec2 fld dword ptr [esp + 0x28] */
        const double t1322 = (double)ldf((gp(g, esp) + 0x28));
        /* 449ec6 fmulp st(3), st */
        const double t1323 = RX(t1315 * t1322);
        /* 449ec8 fld dword ptr [esp + 0x24] */
        const double t1324 = (double)ldf((gp(g, esp) + 0x24));
        /* 449ecc fmul qword ptr [0x905748] */
        const double t1325 = RX(t1324 * ldd(g + (uint32_t)(0x905748u)));
        /* 449ed2 fsubp st(3), st */
        const double t1326 = RX(t1323 - t1325);
        /* 449ed4 jmp 0x449eee */
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = t1326; const double n3_ = x[4]; const double n4_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_449eee;
        L_448217: COVX(0x448217);
        /* 448217 fld dword ptr [0xb5d210] */
        const double t1327 = (double)ldf(g + (uint32_t)(0xb5d210u));
        /* 44821d fcomp st(3) */
        const unsigned t1328 = cmpcc(t1327, x[2]);
        /* 44821f fnstsw ax */
        ax_sw = swbase | t1328 | (((top0 - 6u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 448221 test ah, 0x41 */
        /* 448224 jne 0x4482b2 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        goto L_4482b2;
        }
        goto L_44822a;
        L_448197: COVX(0x448197);
        /* 448197 fld1  */
        /* 448199 fcomp st(3) */
        const unsigned t1329 = cmpcc(1.0, x[2]);
        /* 44819b fnstsw ax */
        ax_sw = swbase | t1329 | (((top0 - 7u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 44819d test ah, 0x41 */
        /* 4481a0 jne 0x448215 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        R24X_LOOPCHK();
        goto L_448215;
        }
        goto L_4481a2;
        L_44813f: COVX(0x44813f);
        /* 44813f fxch st(1) */
        /* 448141 fcom qword ptr [0x905230] */
        const unsigned t1330 = cmpcc(x[1], ldd(g + (uint32_t)(0x905230u)));
        /* 448147 fnstsw ax */
        ax_sw = swbase | t1330 | (((top0 - 6u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 448149 test ah, 0x41 */
        /* 44814c jne 0x448171 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = x[1]; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        goto L_448171;
        }
        { const double n0_ = x[1]; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        goto L_44814e;
        L_448856: COVX(0x448856);
        /* 448856 fxch st(1) */
        /* 448858 fstp dword ptr [esi] */
        XSTF(gp(g, esi), (float)x[1]);
        /* 44885a fxch st(1) */
        /* 44885c fstp dword ptr [esi + 0x4] */
        XSTF((gp(g, esi) + 0x4), (float)x[2]);
        { const double n1_ = x[3]; const double n2_ = x[4]; const double n3_ = x[5]; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_44885f;
        L_4487c6: COVX(0x4487c6);
        /* 4487c6 fxch st(2) */
        /* 4487c8 fcom qword ptr [0x905d10] */
        const unsigned t1331 = cmpcc(x[2], ldd(g + (uint32_t)(0x905d10u)));
        /* 4487ce fnstsw ax */
        ax_sw = swbase | t1331 | (((top0 - 6u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4487d0 test ah, 0x41 */
        /* 4487d3 jne 0x448854 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = x[2]; const double n2_ = x[0]; x[0] = n0_; x[2] = n2_; }
        goto L_448854;
        }
        { const double n0_ = x[2]; const double n2_ = x[0]; x[0] = n0_; x[2] = n2_; }
        goto L_4487d5;
        L_4484ef: COVX(0x4484ef);
        /* 4484ef fstp dword ptr [esi + 0x8] */
        XSTF((gp(g, esi) + 0x8), (float)x[0]);
        /* 4484f2 add esi, ecx */
        const uint32_t t1332 = (uint32_t)(esi + ecx);
        esi = t1332;
        /* 4484f4 fld dword ptr [ebx] */
        const double t1333 = (double)ldf(gp(g, ebx));
        /* 4484f6 fstp dword ptr [esp + 0x18] */
        XSTF((gp(g, esp) + 0x18), (float)t1333);
        /* 4484fa fld dword ptr [ebx + 0x4] */
        const double t1334 = (double)ldf((gp(g, ebx) + 0x4));
        /* 4484fd fstp dword ptr [esp + 0x1c] */
        XSTF((gp(g, esp) + 0x1c), (float)t1334);
        /* 448501 fld dword ptr [ebx + 0x8] */
        const double t1335 = (double)ldf((gp(g, ebx) + 0x8));
        /* 448504 add ebx, ecx */
        const uint32_t t1336 = (uint32_t)(ebx + ecx);
        ebx = t1336;
        /* 448506 fstp dword ptr [esp + 0x14] */
        XSTF((gp(g, esp) + 0x14), (float)t1335);
        /* 44850a fld dword ptr [0xb5d210] */
        const double t1337 = (double)ldf(g + (uint32_t)(0xb5d210u));
        /* 448510 fld dword ptr [esp + 0x1c] */
        const double t1338 = (double)ldf((gp(g, esp) + 0x1c));
        /* 448514 fcom st(1) */
        const unsigned t1339 = cmpcc(t1338, t1337);
        /* 448516 fnstsw ax */
        ax_sw = swbase | t1339 | (((top0 - 5u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 448518 fstp st(1) */
        /* 44851a fld dword ptr [esp + 0x18] */
        const double t1340 = (double)ldf((gp(g, esp) + 0x18));
        /* 44851e fld dword ptr [esp + 0x14] */
        const double t1341 = (double)ldf((gp(g, esp) + 0x14));
        /* 448522 test ah, 0x5 */
        /* 448525 jp 0x4485bb */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = t1341; const double n1_ = t1340; const double n2_ = t1338; const double n3_ = x[1]; const double n4_ = x[2]; const double n5_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_4485bb;
        }
        { const double n0_ = t1341; const double n1_ = t1340; const double n2_ = t1338; const double n3_ = x[1]; const double n4_ = x[2]; const double n5_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_44852b;
        L_4484e4: COVX(0x4484e4);
        /* 4484e4 fxch st(2) */
        { const double n0_ = x[2]; const double n2_ = x[0]; x[0] = n0_; x[2] = n2_; }
        R24X_LOOPCHK();
        goto L_4484e6;
        L_448465: COVX(0x448465);
        /* 448465 fld dword ptr [0x8af048] */
        const double t1342 = (double)ldf(g + (uint32_t)(0x8af048u));
        /* 44846b fcomp st(2) */
        const unsigned t1343 = cmpcc(t1342, x[1]);
        /* 44846d fnstsw ax */
        ax_sw = swbase | t1343 | (((top0 - 6u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 44846f test ah, 0x41 */
        /* 448472 jne 0x4484e4 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        R24X_LOOPCHK();
        goto L_4484e4;
        }
        goto L_448474;
        L_448c56: COVX(0x448c56);
        /* 448c56 fld dword ptr [0x165e030] */
        const double t1344 = (double)ldf(g + (uint32_t)(0x165e030u));
        /* 448c5c fcomp st(2) */
        const unsigned t1345 = cmpcc(t1344, x[1]);
        /* 448c5e fnstsw ax */
        ax_sw = swbase | t1345 | (((top0 - 7u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 448c60 test ah, 0x5 */
        /* 448c63 jp 0x448cab */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_448cab;
        }
        goto L_448c65;
        L_448bf5: COVX(0x448bf5);
        /* 448bf5 fxch st(1) */
        /* 448bf7 fsub qword ptr [0x904dd8] */
        const double t1346 = RX(x[1] - ldd(g + (uint32_t)(0x904dd8u)));
        /* 448bfd fst qword ptr [esp + 0x60] */
        XSTD((gp(g, esp) + 0x60), t1346);
        /* 448c01 fmul dword ptr [esp + 0x44] */
        const double t1347 = RX(t1346 * (double)ldf((gp(g, esp) + 0x44)));
        /* 448c05 fsubp st(2), st */
        const double t1348 = RX(x[2] - t1347);
        /* 448c07 fld dword ptr [esp + 0x2c] */
        const double t1349 = (double)ldf((gp(g, esp) + 0x2c));
        /* 448c0b fmul qword ptr [0x904e98] */
        const double t1350 = RX(t1349 * ldd(g + (uint32_t)(0x904e98u)));
        /* 448c11 fsubp st(2), st */
        const double t1351 = RX(t1348 - t1350);
        /* 448c13 fld st(4) */
        /* 448c15 fmul qword ptr [0x905ce8] */
        const double t1352 = RX(x[5] * ldd(g + (uint32_t)(0x905ce8u)));
        /* 448c1b fsubp st(2), st */
        const double t1353 = RX(t1351 - t1352);
        /* 448c1d fld st(5) */
        /* 448c1f fmul st, st(1) */
        const double t1354 = RX(x[6] * x[0]);
        /* 448c21 fsubp st(2), st */
        const double t1355 = RX(t1353 - t1354);
        /* 448c23 fxch st(1) */
        /* 448c25 fstp dword ptr [esp + 0x14] */
        XSTF((gp(g, esp) + 0x14), (float)t1355);
        /* 448c29 fld dword ptr [esp + 0x40] */
        const double t1356 = (double)ldf((gp(g, esp) + 0x40));
        /* 448c2d fmul qword ptr [esp + 0x60] */
        const double t1357 = RX(t1356 * ldd((gp(g, esp) + 0x60)));
        /* 448c31 fld dword ptr [esp + 0x28] */
        const double t1358 = (double)ldf((gp(g, esp) + 0x28));
        /* 448c35 fmul qword ptr [0x904e98] */
        const double t1359 = RX(t1358 * ldd(g + (uint32_t)(0x904e98u)));
        /* 448c3b faddp st(1), st */
        const double t1360 = RX(t1357 + t1359);
        /* 448c3d fld st(2) */
        /* 448c3f fmul qword ptr [0x905ce8] */
        const double t1361 = RX(x[3] * ldd(g + (uint32_t)(0x905ce8u)));
        /* 448c45 faddp st(1), st */
        const double t1362 = RX(t1360 + t1361);
        /* 448c47 fld st(3) */
        /* 448c49 fmul st, st(2) */
        const double t1363 = RX(x[4] * x[0]);
        /* 448c4b faddp st(1), st */
        const double t1364 = RX(t1362 + t1363);
        /* 448c4d fstp dword ptr [esp + 0x18] */
        XSTF((gp(g, esp) + 0x18), (float)t1364);
        /* 448c51 jmp 0x448cf0 */
        { const double n1_ = x[3]; const double n2_ = x[4]; const double n3_ = x[5]; const double n4_ = x[6]; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_448cf0;
        L_448b17: COVX(0x448b17);
        /* 448b17 fstp st(0) */
        /* 448b19 fld dword ptr [0x1283ddc] */
        const double t1365 = (double)ldf(g + (uint32_t)(0x1283ddcu));
        /* 448b1f fcomp st(1) */
        const unsigned t1366 = cmpcc(t1365, x[1]);
        /* 448b21 fnstsw ax */
        ax_sw = swbase | t1366 | (((top0 - 6u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 448b23 test ah, 0x5 */
        /* 448b26 jp 0x448b58 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; const double n5_ = x[6]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_448b58;
        }
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; const double n5_ = x[6]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_448b28;
        L_448ac3: COVX(0x448ac3);
        /* 448ac3 fsubp st(1), st */
        const double t1367 = RX(x[1] - x[0]);
        /* 448ac5 fld dword ptr [esp + 0x44] */
        const double t1368 = (double)ldf((gp(g, esp) + 0x44));
        /* 448ac9 fmul st, st(1) */
        const double t1369 = RX(t1368 * t1367);
        /* 448acb fsubp st(2), st */
        const double t1370 = RX(x[2] - t1369);
        /* 448acd fld dword ptr [esp + 0x2c] */
        const double t1371 = (double)ldf((gp(g, esp) + 0x2c));
        /* 448ad1 fmul qword ptr [0x905d00] */
        const double t1372 = RX(t1371 * ldd(g + (uint32_t)(0x905d00u)));
        /* 448ad7 fsubp st(2), st */
        const double t1373 = RX(t1370 - t1372);
        /* 448ad9 fld st(4) */
        /* 448adb fmul qword ptr [0x905cf8] */
        const double t1374 = RX(x[5] * ldd(g + (uint32_t)(0x905cf8u)));
        /* 448ae1 fsubp st(2), st */
        const double t1375 = RX(t1373 - t1374);
        /* 448ae3 fld st(5) */
        /* 448ae5 fld qword ptr [0x905240] */
        const double t1376 = ldd(g + (uint32_t)(0x905240u));
        /* 448aeb fmul st(1), st */
        const double t1377 = RX(x[6] * t1376);
        /* 448aed fxch st(3) */
        /* 448aef fsubrp st(1), st */
        const double t1378 = RX(t1375 - t1377);
        /* 448af1 fstp dword ptr [esp + 0x14] */
        XSTF((gp(g, esp) + 0x14), (float)t1378);
        /* 448af5 fmul dword ptr [esp + 0x40] */
        const double t1379 = RX(t1367 * (double)ldf((gp(g, esp) + 0x40)));
        /* 448af9 fld dword ptr [esp + 0x28] */
        const double t1380 = (double)ldf((gp(g, esp) + 0x28));
        /* 448afd fmul qword ptr [0x9050c0] */
        const double t1381 = RX(t1380 * ldd(g + (uint32_t)(0x9050c0u)));
        /* 448b03 fsubp st(1), st */
        const double t1382 = RX(t1379 - t1381);
        { const double n0_ = t1382; const double n1_ = t1376; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; const double n5_ = x[6]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_448b05;
        L_44a0ff: COVX(0x44a0ff);
        /* 44a0ff fstp st(6) */
        /* 44a101 fld dword ptr [0x8af004] */
        const double t1383 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 44a107 fcomp st(6) */
        const unsigned t1384 = cmpcc(t1383, x[0]);
        /* 44a109 fnstsw ax */
        ax_sw = swbase | t1384 | (((top0 - 6u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 44a10b test ah, 0x5 */
        /* 44a10e jp 0x44a186 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; const double n5_ = x[0]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_44a186;
        }
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; const double n5_ = x[0]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_44a110;
        L_44a0dd: COVX(0x44a0dd);
        /* 44a0dd faddp st(6), st */
        const double t1385 = RX(x[6] + x[0]);
        /* 44a0df fld st(4) */
        /* 44a0e1 fmul st, st(6) */
        const double t1386 = RX(x[5] * t1385);
        /* 44a0e3 fadd dword ptr [esp + 0x14] */
        const double t1387 = RX(t1386 + (double)ldf((gp(g, esp) + 0x14)));
        /* 44a0e7 fsub st, st(2) */
        const double t1388 = RX(t1387 - x[2]);
        /* 44a0e9 fstp dword ptr [esp + 0x14] */
        XSTF((gp(g, esp) + 0x14), (float)t1388);
        /* 44a0ed fld dword ptr [esp + 0x28] */
        const double t1389 = (double)ldf((gp(g, esp) + 0x28));
        /* 44a0f1 fmulp st(6), st */
        const double t1390 = RX(t1385 * t1389);
        /* 44a0f3 fld st(0) */
        /* 44a0f5 fsubp st(6), st */
        const double t1391 = RX(t1390 - x[1]);
        /* 44a0f7 fxch st(5) */
        /* 44a0f9 fstp dword ptr [esp + 0x1c] */
        XSTF((gp(g, esp) + 0x1c), (float)t1391);
        /* 44a0fd jmp 0x44a136 */
        { const double n0_ = x[2]; const double n1_ = x[3]; const double n2_ = x[4]; const double n3_ = x[5]; const double n4_ = x[1]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        R24X_LOOPCHK();
        goto L_44a136;
        L_449eee: COVX(0x449eee);
        /* 449eee fxch st(2) */
        /* 449ef0 fstp dword ptr [esp + 0x14] */
        XSTF((gp(g, esp) + 0x14), (float)x[2]);
        /* 449ef4 fxch st(1) */
        /* 449ef6 fxch st(3) */
        /* 449ef8 fxch st(1) */
        { const double n0_ = x[1]; const double n1_ = x[4]; const double n2_ = x[3]; const double n3_ = x[0]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        R24X_LOOPCHK();
        goto L_449efa;
        L_4482b2: COVX(0x4482b2);
        /* 4482b2 fxch st(1) */
        /* 4482b4 fstp dword ptr [esi] */
        XSTF(gp(g, esi), (float)x[1]);
        /* 4482b6 fxch st(1) */
        { const double n0_ = x[2]; const double n1_ = x[0]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_4482b8;
        L_44822a: COVX(0x44822a);
        /* 44822a fld dword ptr [0x8af004] */
        const double t1392 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 448230 fcomp st(3) */
        const unsigned t1393 = cmpcc(t1392, x[2]);
        /* 448232 fnstsw ax */
        ax_sw = swbase | t1393 | (((top0 - 6u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 448234 test ah, 0x5 */
        /* 448237 jp 0x4482b2 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        R24X_LOOPCHK();
        goto L_4482b2;
        }
        goto L_448239;
        L_4481a2: COVX(0x4481a2);
        /* 4481a2 fcomp st(2) */
        const unsigned t1394 = cmpcc(x[0], x[2]);
        /* 4481a4 fnstsw ax */
        ax_sw = swbase | t1394 | (((top0 - 6u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4481a6 test ah, 0x5 */
        /* 4481a9 jp 0x448217 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; const double n5_ = x[6]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        R24X_LOOPCHK();
        goto L_448217;
        }
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; const double n5_ = x[6]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_4481ab;
        L_448171: COVX(0x448171);
        /* 448171 fxch st(1) */
        { const double n0_ = x[1]; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        R24X_LOOPCHK();
        goto L_448173;
        L_44814e: COVX(0x44814e);
        /* 44814e fxch st(2) */
        /* 448150 fcom st(5) */
        const unsigned t1395 = cmpcc(x[2], x[5]);
        /* 448152 fnstsw ax */
        ax_sw = swbase | t1395 | (((top0 - 6u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 448154 test ah, 0x5 */
        /* 448157 jp 0x44816f */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = x[2]; const double n2_ = x[0]; x[0] = n0_; x[2] = n2_; }
        goto L_44816f;
        }
        { const double n0_ = x[2]; const double n2_ = x[0]; x[0] = n0_; x[2] = n2_; }
        goto L_448159;
        L_44885f: COVX(0x44885f);
        /* 44885f fstp dword ptr [esi + 0x8] */
        XSTF((gp(g, esi) + 0x8), (float)x[0]);
        /* 448862 dec ebp */
        const uint32_t t1396 = (uint32_t)(ebp - 1u);
        ebp = t1396;
        /* 448863 add esi, ecx */
        const uint32_t t1397 = (uint32_t)(esi + ecx);
        esi = t1397;
        /* 448865 test ebp, ebp */
        const uint32_t t1398 = (ebp & ebp);
        /* 448867 jg 0x44878f */
        if ((int32_t)t1398 > 0) {
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        fl_z = t1398 == 0; fl_s = ((int32_t)t1398 < 0);
        R24X_LOOPCHK();
        goto L_44878f;
        }
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        fl_z = t1398 == 0; fl_s = ((int32_t)t1398 < 0);
        R24X_LOOPCHK();
        goto L_44886d;
        L_448854: COVX(0x448854);
        /* 448854 fxch st(2) */
        { const double n0_ = x[2]; const double n2_ = x[0]; x[0] = n0_; x[2] = n2_; }
        R24X_LOOPCHK();
        goto L_448856;
        L_4487d5: COVX(0x4487d5);
        /* 4487d5 fld dword ptr [0x8af048] */
        const double t1399 = (double)ldf(g + (uint32_t)(0x8af048u));
        /* 4487db fcomp st(2) */
        const unsigned t1400 = cmpcc(t1399, x[1]);
        /* 4487dd fnstsw ax */
        ax_sw = swbase | t1400 | (((top0 - 6u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4487df test ah, 0x41 */
        /* 4487e2 jne 0x448854 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        R24X_LOOPCHK();
        goto L_448854;
        }
        goto L_4487e4;
        L_4485bb: COVX(0x4485bb);
        /* 4485bb fxch st(1) */
        /* 4485bd fstp dword ptr [esi] */
        XSTF(gp(g, esi), (float)x[1]);
        /* 4485bf fxch st(1) */
        /* 4485c1 fstp dword ptr [esi + 0x4] */
        XSTF((gp(g, esi) + 0x4), (float)x[2]);
        { const double n1_ = x[3]; const double n2_ = x[4]; const double n3_ = x[5]; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_4485c4;
        L_44852b: COVX(0x44852b);
        /* 44852b fxch st(2) */
        /* 44852d fcom qword ptr [0x905d10] */
        const unsigned t1401 = cmpcc(x[2], ldd(g + (uint32_t)(0x905d10u)));
        /* 448533 fnstsw ax */
        ax_sw = swbase | t1401 | (((top0 - 6u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 448535 test ah, 0x41 */
        /* 448538 jne 0x4485b9 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = x[2]; const double n2_ = x[0]; x[0] = n0_; x[2] = n2_; }
        goto L_4485b9;
        }
        { const double n0_ = x[2]; const double n2_ = x[0]; x[0] = n0_; x[2] = n2_; }
        goto L_44853a;
        L_448474: COVX(0x448474);
        /* 448474 fld dword ptr [0xe9923c] */
        const double t1402 = (double)ldf(g + (uint32_t)(0xe9923cu));
        /* 44847a fcomp st(2) */
        const unsigned t1403 = cmpcc(t1402, x[1]);
        /* 44847c fnstsw ax */
        ax_sw = swbase | t1403 | (((top0 - 6u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 44847e test ah, 0x5 */
        /* 448481 jp 0x4484e4 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        R24X_LOOPCHK();
        goto L_4484e4;
        }
        goto L_448483;
        L_448cab: COVX(0x448cab);
        /* 448cab fcom st(1) */
        const unsigned t1404 = cmpcc(x[0], x[1]);
        /* 448cad fnstsw ax */
        ax_sw = swbase | t1404 | (((top0 - 7u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 448caf test ah, 0x5 */
        /* 448cb2 jp 0x448cd6 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_448cd6;
        }
        goto L_448cb4;
        L_448c65: COVX(0x448c65);
        /* 448c65 fxch st(1) */
        /* 448c67 fsub qword ptr [0x905b70] */
        const double t1405 = RX(x[1] - ldd(g + (uint32_t)(0x905b70u)));
        /* 448c6d fst qword ptr [esp + 0x60] */
        XSTD((gp(g, esp) + 0x60), t1405);
        /* 448c71 fmul dword ptr [esp + 0x2c] */
        const double t1406 = RX(t1405 * (double)ldf((gp(g, esp) + 0x2c)));
        /* 448c75 fsubp st(2), st */
        const double t1407 = RX(x[2] - t1406);
        /* 448c77 fld st(4) */
        /* 448c79 fld qword ptr [0x905ce8] */
        const double t1408 = ldd(g + (uint32_t)(0x905ce8u));
        /* 448c7f fmul st(1), st */
        const double t1409 = RX(x[5] * t1408);
        /* 448c81 fxch st(3) */
        /* 448c83 fsubrp st(1), st */
        const double t1410 = RX(t1407 - t1409);
        /* 448c85 fld st(6) */
        /* 448c87 fmul st, st(2) */
        const double t1411 = RX(x[6] * x[0]);
        /* 448c89 fsubp st(1), st */
        const double t1412 = RX(t1410 - t1411);
        /* 448c8b fstp dword ptr [esp + 0x14] */
        XSTF((gp(g, esp) + 0x14), (float)t1412);
        /* 448c8f fld dword ptr [esp + 0x28] */
        const double t1413 = (double)ldf((gp(g, esp) + 0x28));
        /* 448c93 fmul qword ptr [esp + 0x60] */
        const double t1414 = RX(t1413 * ldd((gp(g, esp) + 0x60)));
        /* 448c97 fld st(3) */
        /* 448c99 fmulp st(3), st */
        const double t1415 = RX(t1408 * x[3]);
        /* 448c9b faddp st(2), st */
        const double t1416 = RX(t1415 + t1414);
        /* 448c9d fld st(3) */
        /* 448c9f fmul st, st(1) */
        const double t1417 = RX(x[4] * x[0]);
        /* 448ca1 faddp st(2), st */
        const double t1418 = RX(t1416 + t1417);
        /* 448ca3 fxch st(1) */
        /* 448ca5 fstp dword ptr [esp + 0x18] */
        XSTF((gp(g, esp) + 0x18), (float)t1418);
        /* 448ca9 jmp 0x448cf0 */
        { const double n1_ = x[3]; const double n2_ = x[4]; const double n3_ = x[5]; const double n4_ = x[6]; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_448cf0;
        L_448cf0: COVX(0x448cf0);
        /* 448cf0 fld dword ptr [esp + 0x14] */
        const double t1419 = (double)ldf((gp(g, esp) + 0x14));
        /* 448cf4 add esi, 0x4 */
        const uint32_t t1420 = (uint32_t)(esi + 0x4u);
        esi = t1420;
        /* 448cf7 fmul qword ptr [0x905cf0] */
        const double t1421 = RX(t1419 * ldd(g + (uint32_t)(0x905cf0u)));
        /* 448cfd add esi, 0x4 */
        const uint32_t t1422 = (uint32_t)(esi + 0x4u);
        esi = t1422;
        /* 448d00 fld dword ptr [esi - 0x8] */
        const double t1423 = (double)ldf((gp(g, esi) - 0x8));
        /* 448d03 fld qword ptr [0x904e28] */
        const double t1424 = ldd(g + (uint32_t)(0x904e28u));
        /* 448d09 fmul st(1), st */
        const double t1425 = RX(t1423 * t1424);
        /* 448d0b fxch st(2) */
        /* 448d0d faddp st(1), st */
        const double t1426 = RX(t1425 + t1421);
        /* 448d0f fstp dword ptr [esi - 0x8] */
        XSTF((gp(g, esi) - 0x8), (float)t1426);
        /* 448d12 fld dword ptr [esp + 0x18] */
        const double t1427 = (double)ldf((gp(g, esp) + 0x18));
        /* 448d16 fmul qword ptr [0x905cf0] */
        const double t1428 = RX(t1427 * ldd(g + (uint32_t)(0x905cf0u)));
        /* 448d1c fld dword ptr [esi - 0x4] */
        const double t1429 = (double)ldf((gp(g, esi) - 0x4));
        /* 448d1f fmulp st(2), st */
        const double t1430 = RX(t1424 * t1429);
        /* 448d21 faddp st(1), st */
        const double t1431 = RX(t1430 + t1428);
        /* 448d23 fstp dword ptr [esi - 0x4] */
        XSTF((gp(g, esi) - 0x4), (float)t1431);
        /* 448d26 fld dword ptr [esp + 0x24] */
        const double t1432 = (double)ldf((gp(g, esp) + 0x24));
        /* 448d2a fstp dword ptr [esi] */
        XSTF(gp(g, esi), (float)t1432);
        /* 448d2c jmp 0x448d70 */
        fl_z = t1422 == 0; fl_s = ((int32_t)t1422 < 0);
        R24X_LOOPCHK();
        goto L_448d70;
        L_448b58: COVX(0x448b58);
        /* 448b58 fld qword ptr [0x905240] */
        const double t1433 = ldd(g + (uint32_t)(0x905240u));
        /* 448b5e fcom st(1) */
        const unsigned t1434 = cmpcc(t1433, x[0]);
        /* 448b60 fnstsw ax */
        ax_sw = swbase | t1434 | (((top0 - 7u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 448b62 test ah, 0x5 */
        /* 448b65 jp 0x448b85 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = t1433; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; const double n5_ = x[4]; const double n6_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; x[6] = n6_; }
        goto L_448b85;
        }
        { const double n0_ = t1433; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; const double n5_ = x[4]; const double n6_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; x[6] = n6_; }
        goto L_448b67;
        L_448b28: COVX(0x448b28);
        /* 448b28 fsub qword ptr [0x905730] */
        const double t1435 = RX(x[0] - ldd(g + (uint32_t)(0x905730u)));
        /* 448b2e fld dword ptr [esp + 0x2c] */
        const double t1436 = (double)ldf((gp(g, esp) + 0x2c));
        /* 448b32 fmul st, st(1) */
        const double t1437 = RX(t1436 * t1435);
        /* 448b34 fsubp st(2), st */
        const double t1438 = RX(x[1] - t1437);
        /* 448b36 fld st(4) */
        /* 448b38 fmul qword ptr [0x905cf8] */
        const double t1439 = RX(x[4] * ldd(g + (uint32_t)(0x905cf8u)));
        /* 448b3e fsubp st(2), st */
        const double t1440 = RX(t1438 - t1439);
        /* 448b40 fld st(5) */
        /* 448b42 fld qword ptr [0x905240] */
        const double t1441 = ldd(g + (uint32_t)(0x905240u));
        /* 448b48 fmul st(1), st */
        const double t1442 = RX(x[5] * t1441);
        /* 448b4a fxch st(3) */
        /* 448b4c fsubrp st(1), st */
        const double t1443 = RX(t1440 - t1442);
        /* 448b4e fstp dword ptr [esp + 0x14] */
        XSTF((gp(g, esp) + 0x14), (float)t1443);
        /* 448b52 fmul dword ptr [esp + 0x28] */
        const double t1444 = RX(t1435 * (double)ldf((gp(g, esp) + 0x28)));
        /* 448b56 jmp 0x448b05 */
        { const double n0_ = t1444; const double n1_ = t1441; x[0] = n0_; x[1] = n1_; }
        goto L_448b05;
        L_448b05: COVX(0x448b05);
        /* 448b05 fld st(2) */
        /* 448b07 fmul qword ptr [0x905cf0] */
        const double t1445 = RX(x[2] * ldd(g + (uint32_t)(0x905cf0u)));
        /* 448b0d fsubp st(1), st */
        const double t1446 = RX(x[0] - t1445);
        /* 448b0f fld st(3) */
        /* 448b11 fmulp st(2), st */
        const double t1447 = RX(x[1] * x[3]);
        /* 448b13 faddp st(1), st */
        const double t1448 = RX(t1447 + t1446);
        /* 448b15 jmp 0x448b95 */
        { const double n0_ = t1448; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_448b95;
        L_44a186: COVX(0x44a186);
        /* 44a186 fld st(5) */
        /* 44a188 fmul dword ptr [esp + 0x20] */
        const double t1449 = RX(x[5] * (double)ldf((gp(g, esp) + 0x20)));
        /* 44a18c fadd dword ptr [esp + 0x14] */
        const double t1450 = RX(t1449 + (double)ldf((gp(g, esp) + 0x14)));
        /* 44a190 fstp dword ptr [esp + 0x14] */
        XSTF((gp(g, esp) + 0x14), (float)t1450);
        /* 44a194 fld dword ptr [esp + 0x24] */
        const double t1451 = (double)ldf((gp(g, esp) + 0x24));
        /* 44a198 fmulp st(6), st */
        const double t1452 = RX(x[5] * t1451);
        /* 44a19a fxch st(5) */
        /* 44a19c fstp dword ptr [esp + 0x1c] */
        XSTF((gp(g, esp) + 0x1c), (float)t1452);
        /* 44a1a0 jmp 0x44a136 */
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[0]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        R24X_LOOPCHK();
        goto L_44a136;
        L_44a110: COVX(0x44a110);
        /* 44a110 fstp st(2) */
        /* 44a112 fld dword ptr [esp + 0x14] */
        const double t1453 = (double)ldf((gp(g, esp) + 0x14));
        /* 44a116 fld st(5) */
        /* 44a118 fmul dword ptr [esp + 0x20] */
        const double t1454 = RX(x[5] * (double)ldf((gp(g, esp) + 0x20)));
        /* 44a11c fsubp st(1), st */
        const double t1455 = RX(t1453 - t1454);
        /* 44a11e fstp dword ptr [esp + 0x14] */
        XSTF((gp(g, esp) + 0x14), (float)t1455);
        /* 44a122 fld dword ptr [esp + 0x24] */
        const double t1456 = (double)ldf((gp(g, esp) + 0x24));
        /* 44a126 fmulp st(5), st */
        const double t1457 = RX(x[5] * t1456);
        /* 44a128 fxch st(4) */
        /* 44a12a fstp dword ptr [esp + 0x1c] */
        XSTF((gp(g, esp) + 0x1c), (float)t1457);
        /* 44a12e fld qword ptr [esp + 0x60] */
        const double t1458 = ldd((gp(g, esp) + 0x60));
        /* 44a132 fxch st(1) */
        /* 44a134 fxch st(4) */
        { const double n0_ = x[1]; const double n1_ = t1458; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[0]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        R24X_LOOPCHK();
        goto L_44a136;
        L_4482b8: COVX(0x4482b8);
        /* 4482b8 fstp dword ptr [esi + 0x4] */
        XSTF((gp(g, esi) + 0x4), (float)x[0]);
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_4482bb;
        L_448239: COVX(0x448239);
        /* 448239 fld1  */
        /* 44823b fcom st(2) */
        const unsigned t1459 = cmpcc(1.0, x[1]);
        /* 44823d fnstsw ax */
        ax_sw = swbase | t1459 | (((top0 - 7u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 44823f test ah, 0x41 */
        /* 448242 jne 0x4482b0 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = 1.0; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; const double n5_ = x[4]; const double n6_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; x[6] = n6_; }
        goto L_4482b0;
        }
        { const double n0_ = 1.0; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; const double n5_ = x[4]; const double n6_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; x[6] = n6_; }
        goto L_448244;
        L_4481ab: COVX(0x4481ab);
        /* 4481ab fld dword ptr [0x8af048] */
        const double t1460 = (double)ldf(g + (uint32_t)(0x8af048u));
        /* 4481b1 fcomp st(1) */
        const unsigned t1461 = cmpcc(t1460, x[0]);
        /* 4481b3 fnstsw ax */
        ax_sw = swbase | t1461 | (((top0 - 6u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4481b5 test ah, 0x41 */
        /* 4481b8 jne 0x448217 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        R24X_LOOPCHK();
        goto L_448217;
        }
        goto L_4481ba;
        L_44816f: COVX(0x44816f);
        /* 44816f fxch st(2) */
        { const double n0_ = x[2]; const double n2_ = x[0]; x[0] = n0_; x[2] = n2_; }
        R24X_LOOPCHK();
        goto L_448171;
        L_448159: COVX(0x448159);
        /* 448159 fcom qword ptr [0x905818] */
        const unsigned t1462 = cmpcc(x[0], ldd(g + (uint32_t)(0x905818u)));
        /* 44815f fnstsw ax */
        ax_sw = swbase | t1462 | (((top0 - 6u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 448161 fxch st(2) */
        /* 448163 test ah, 0x41 */
        /* 448166 jne 0x448171 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = x[2]; const double n2_ = x[0]; x[0] = n0_; x[2] = n2_; }
        R24X_LOOPCHK();
        goto L_448171;
        }
        { const double n0_ = x[2]; const double n2_ = x[0]; x[0] = n0_; x[2] = n2_; }
        goto L_448168;
        L_4487e4: COVX(0x4487e4);
        /* 4487e4 fld dword ptr [0xe9923c] */
        const double t1463 = (double)ldf(g + (uint32_t)(0xe9923cu));
        /* 4487ea fcomp st(2) */
        const unsigned t1464 = cmpcc(t1463, x[1]);
        /* 4487ec fnstsw ax */
        ax_sw = swbase | t1464 | (((top0 - 6u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4487ee test ah, 0x5 */
        /* 4487f1 jp 0x448854 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        R24X_LOOPCHK();
        goto L_448854;
        }
        goto L_4487f3;
        L_4485c4: COVX(0x4485c4);
        /* 4485c4 fstp dword ptr [esi + 0x8] */
        XSTF((gp(g, esi) + 0x8), (float)x[0]);
        /* 4485c7 add esi, ecx */
        const uint32_t t1465 = (uint32_t)(esi + ecx);
        esi = t1465;
        /* 4485c9 fld dword ptr [ebx] */
        const double t1466 = (double)ldf(gp(g, ebx));
        /* 4485cb fstp dword ptr [esp + 0x18] */
        XSTF((gp(g, esp) + 0x18), (float)t1466);
        /* 4485cf fld dword ptr [ebx + 0x4] */
        const double t1467 = (double)ldf((gp(g, ebx) + 0x4));
        /* 4485d2 fstp dword ptr [esp + 0x1c] */
        XSTF((gp(g, esp) + 0x1c), (float)t1467);
        /* 4485d6 fld dword ptr [ebx + 0x8] */
        const double t1468 = (double)ldf((gp(g, ebx) + 0x8));
        /* 4485d9 add ebx, ecx */
        const uint32_t t1469 = (uint32_t)(ebx + ecx);
        ebx = t1469;
        /* 4485db fstp dword ptr [esp + 0x14] */
        XSTF((gp(g, esp) + 0x14), (float)t1468);
        /* 4485df fld dword ptr [0xb5d210] */
        const double t1470 = (double)ldf(g + (uint32_t)(0xb5d210u));
        /* 4485e5 fld dword ptr [esp + 0x1c] */
        const double t1471 = (double)ldf((gp(g, esp) + 0x1c));
        /* 4485e9 fcom st(1) */
        const unsigned t1472 = cmpcc(t1471, t1470);
        /* 4485eb fnstsw ax */
        ax_sw = swbase | t1472 | (((top0 - 5u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4485ed fstp st(1) */
        /* 4485ef fld dword ptr [esp + 0x18] */
        const double t1473 = (double)ldf((gp(g, esp) + 0x18));
        /* 4485f3 fld dword ptr [esp + 0x14] */
        const double t1474 = (double)ldf((gp(g, esp) + 0x14));
        /* 4485f7 test ah, 0x5 */
        /* 4485fa jp 0x448690 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = t1474; const double n1_ = t1473; const double n2_ = t1471; const double n3_ = x[1]; const double n4_ = x[2]; const double n5_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_448690;
        }
        { const double n0_ = t1474; const double n1_ = t1473; const double n2_ = t1471; const double n3_ = x[1]; const double n4_ = x[2]; const double n5_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_448600;
        L_4485b9: COVX(0x4485b9);
        /* 4485b9 fxch st(2) */
        { const double n0_ = x[2]; const double n2_ = x[0]; x[0] = n0_; x[2] = n2_; }
        R24X_LOOPCHK();
        goto L_4485bb;
        L_44853a: COVX(0x44853a);
        /* 44853a fld dword ptr [0x8af048] */
        const double t1475 = (double)ldf(g + (uint32_t)(0x8af048u));
        /* 448540 fcomp st(2) */
        const unsigned t1476 = cmpcc(t1475, x[1]);
        /* 448542 fnstsw ax */
        ax_sw = swbase | t1476 | (((top0 - 6u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 448544 test ah, 0x41 */
        /* 448547 jne 0x4485b9 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        R24X_LOOPCHK();
        goto L_4485b9;
        }
        goto L_448549;
        L_448483: COVX(0x448483);
        /* 448483 fld dword ptr [0x1283ddc] */
        const double t1477 = (double)ldf(g + (uint32_t)(0x1283ddcu));
        /* 448489 fcomp st(3) */
        const unsigned t1478 = cmpcc(t1477, x[2]);
        /* 44848b fnstsw ax */
        ax_sw = swbase | t1478 | (((top0 - 6u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 44848d test ah, 0x41 */
        /* 448490 jne 0x4484e4 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        R24X_LOOPCHK();
        goto L_4484e4;
        }
        goto L_448492;
        L_448cd6: COVX(0x448cd6);
        /* 448cd6 fstp st(0) */
        /* 448cd8 fld st(0) */
        /* 448cda fmul st, st(6) */
        const double t1479 = RX(x[1] * x[6]);
        /* 448cdc fsubp st(2), st */
        const double t1480 = RX(x[2] - t1479);
        /* 448cde fxch st(1) */
        /* 448ce0 fstp dword ptr [esp + 0x14] */
        XSTF((gp(g, esp) + 0x14), (float)t1480);
        /* 448ce4 fmul st, st(2) */
        const double t1481 = RX(x[1] * x[4]);
        /* 448ce6 fstp dword ptr [esp + 0x18] */
        XSTF((gp(g, esp) + 0x18), (float)t1481);
        /* 448cea fld qword ptr [0x905748] */
        const double t1482 = ldd(g + (uint32_t)(0x905748u));
        { const double n0_ = t1482; const double n1_ = x[3]; const double n2_ = x[4]; const double n3_ = x[5]; const double n4_ = x[6]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        R24X_LOOPCHK();
        goto L_448cf0;
        L_448cb4: COVX(0x448cb4);
        /* 448cb4 fsub st(1), st */
        const double t1483 = RX(x[1] - x[0]);
        /* 448cb6 fld st(5) */
        /* 448cb8 fmul st, st(2) */
        const double t1484 = RX(x[5] * t1483);
        /* 448cba fsubp st(3), st */
        const double t1485 = RX(x[2] - t1484);
        /* 448cbc fld st(6) */
        /* 448cbe fmul st, st(1) */
        const double t1486 = RX(x[6] * x[0]);
        /* 448cc0 fsubp st(3), st */
        const double t1487 = RX(t1485 - t1486);
        /* 448cc2 fxch st(2) */
        /* 448cc4 fstp dword ptr [esp + 0x14] */
        XSTF((gp(g, esp) + 0x14), (float)t1487);
        /* 448cc8 fmul st, st(2) */
        const double t1488 = RX(t1483 * x[3]);
        /* 448cca fld st(3) */
        /* 448ccc fmul st, st(2) */
        const double t1489 = RX(x[4] * x[0]);
        /* 448cce faddp st(1), st */
        const double t1490 = RX(t1488 + t1489);
        /* 448cd0 fstp dword ptr [esp + 0x18] */
        XSTF((gp(g, esp) + 0x18), (float)t1490);
        /* 448cd4 jmp 0x448cf0 */
        { const double n1_ = x[3]; const double n2_ = x[4]; const double n3_ = x[5]; const double n4_ = x[6]; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        R24X_LOOPCHK();
        goto L_448cf0;
        L_448b85: COVX(0x448b85);
        /* 448b85 fstp st(0) */
        /* 448b87 fld st(0) */
        /* 448b89 fmul st, st(6) */
        const double t1491 = RX(x[1] * x[6]);
        /* 448b8b fsubp st(2), st */
        const double t1492 = RX(x[2] - t1491);
        /* 448b8d fxch st(1) */
        /* 448b8f fstp dword ptr [esp + 0x14] */
        XSTF((gp(g, esp) + 0x14), (float)t1492);
        /* 448b93 fmul st, st(2) */
        const double t1493 = RX(x[1] * x[4]);
        { const double n0_ = t1493; const double n1_ = x[3]; const double n2_ = x[4]; const double n3_ = x[5]; const double n4_ = x[6]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_448b95;
        L_448b67: COVX(0x448b67);
        /* 448b67 fsub st(1), st */
        const double t1494 = RX(x[1] - x[0]);
        /* 448b69 fld st(5) */
        /* 448b6b fmul st, st(2) */
        const double t1495 = RX(x[5] * t1494);
        /* 448b6d fsubp st(3), st */
        const double t1496 = RX(x[2] - t1495);
        /* 448b6f fld st(6) */
        /* 448b71 fmul st, st(1) */
        const double t1497 = RX(x[6] * x[0]);
        /* 448b73 fsubp st(3), st */
        const double t1498 = RX(t1496 - t1497);
        /* 448b75 fxch st(2) */
        /* 448b77 fstp dword ptr [esp + 0x14] */
        XSTF((gp(g, esp) + 0x14), (float)t1498);
        /* 448b7b fmul st, st(2) */
        const double t1499 = RX(t1494 * x[3]);
        /* 448b7d fld st(3) */
        /* 448b7f fmulp st(2), st */
        const double t1500 = RX(x[0] * x[4]);
        /* 448b81 faddp st(1), st */
        const double t1501 = RX(t1500 + t1499);
        /* 448b83 jmp 0x448b95 */
        { const double n0_ = t1501; const double n1_ = x[3]; const double n2_ = x[4]; const double n3_ = x[5]; const double n4_ = x[6]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_448b95;
        L_448b95: COVX(0x448b95);
        /* 448b95 fstp dword ptr [esp + 0x18] */
        XSTF((gp(g, esp) + 0x18), (float)x[0]);
        /* 448b99 fld dword ptr [esp + 0x14] */
        const double t1502 = (double)ldf((gp(g, esp) + 0x14));
        /* 448b9d fld qword ptr [0x905cf0] */
        const double t1503 = ldd(g + (uint32_t)(0x905cf0u));
        /* 448ba3 fmul st(1), st */
        const double t1504 = RX(t1502 * t1503);
        /* 448ba5 fld dword ptr [esi] */
        const double t1505 = (double)ldf(gp(g, esi));
        /* 448ba7 fld qword ptr [0x904e28] */
        const double t1506 = ldd(g + (uint32_t)(0x904e28u));
        /* 448bad fmul st(1), st */
        const double t1507 = RX(t1505 * t1506);
        /* 448baf fxch st(3) */
        /* 448bb1 faddp st(1), st */
        const double t1508 = RX(t1507 + t1504);
        /* 448bb3 fstp dword ptr [esi] */
        XSTF(gp(g, esi), (float)t1508);
        /* 448bb5 fmul dword ptr [esp + 0x18] */
        const double t1509 = RX(t1503 * (double)ldf((gp(g, esp) + 0x18)));
        /* 448bb9 jmp 0x448d54 */
        { const double n0_ = t1509; const double n1_ = t1506; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; const double n5_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        R24X_LOOPCHK();
        goto L_448d54;
        L_4482bb: COVX(0x4482bb);
        /* 4482bb fstp dword ptr [esi + 0x8] */
        XSTF((gp(g, esi) + 0x8), (float)x[0]);
        /* 4482be dec edi */
        const uint32_t t1510 = (uint32_t)(edi - 1u);
        edi = t1510;
        /* 4482bf add esi, edx */
        const uint32_t t1511 = (uint32_t)(esi + edx);
        esi = t1511;
        /* 4482c1 test edi, edi */
        const uint32_t t1512 = (edi & edi);
        /* 4482c3 jg 0x4480f2 */
        if ((int32_t)t1512 > 0) {
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        fl_z = t1512 == 0; fl_s = ((int32_t)t1512 < 0);
        R24X_LOOPCHK();
        goto L_4480f2;
        }
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        fl_z = t1512 == 0; fl_s = ((int32_t)t1512 < 0);
        R24X_LOOPCHK();
        goto L_4482c9;
        L_4482b0: COVX(0x4482b0);
        /* 4482b0 fstp st(0) */
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; const double n5_ = x[6]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        R24X_LOOPCHK();
        goto L_4482b2;
        L_448244: COVX(0x448244);
        /* 448244 fld dword ptr [0x905750] */
        const double t1513 = (double)ldf(g + (uint32_t)(0x905750u));
        /* 44824a fcomp st(3) */
        const unsigned t1514 = cmpcc(t1513, x[2]);
        /* 44824c fnstsw ax */
        ax_sw = swbase | t1514 | (((top0 - 7u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 44824e test ah, 0x5 */
        /* 448251 jp 0x4482b0 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        R24X_LOOPCHK();
        goto L_4482b0;
        }
        goto L_448253;
        L_4481ba: COVX(0x4481ba);
        /* 4481ba fld dword ptr [0x905750] */
        const double t1515 = (double)ldf(g + (uint32_t)(0x905750u));
        /* 4481c0 fcomp st(1) */
        const unsigned t1516 = cmpcc(t1515, x[0]);
        /* 4481c2 fnstsw ax */
        ax_sw = swbase | t1516 | (((top0 - 6u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4481c4 test ah, 0x5 */
        /* 4481c7 jp 0x448217 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        R24X_LOOPCHK();
        goto L_448217;
        }
        goto L_4481c9;
        L_448168: COVX(0x448168);
        /* 448168 fstp dword ptr [esi] */
        XSTF(gp(g, esi), (float)x[0]);
        /* 44816a jmp 0x4482b8 */
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        R24X_LOOPCHK();
        goto L_4482b8;
        L_4487f3: COVX(0x4487f3);
        /* 4487f3 fld dword ptr [0x1283ddc] */
        const double t1517 = (double)ldf(g + (uint32_t)(0x1283ddcu));
        /* 4487f9 fcomp st(3) */
        const unsigned t1518 = cmpcc(t1517, x[2]);
        /* 4487fb fnstsw ax */
        ax_sw = swbase | t1518 | (((top0 - 6u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4487fd test ah, 0x41 */
        /* 448800 jne 0x448854 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        R24X_LOOPCHK();
        goto L_448854;
        }
        goto L_448802;
        L_448690: COVX(0x448690);
        /* 448690 fxch st(1) */
        /* 448692 fstp dword ptr [esi] */
        XSTF(gp(g, esi), (float)x[1]);
        /* 448694 fxch st(1) */
        /* 448696 fstp dword ptr [esi + 0x4] */
        XSTF((gp(g, esi) + 0x4), (float)x[2]);
        { const double n1_ = x[3]; const double n2_ = x[4]; const double n3_ = x[5]; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_448699;
        L_448600: COVX(0x448600);
        /* 448600 fxch st(2) */
        /* 448602 fcom qword ptr [0x905d10] */
        const unsigned t1519 = cmpcc(x[2], ldd(g + (uint32_t)(0x905d10u)));
        /* 448608 fnstsw ax */
        ax_sw = swbase | t1519 | (((top0 - 6u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 44860a test ah, 0x41 */
        /* 44860d jne 0x44868e */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = x[2]; const double n2_ = x[0]; x[0] = n0_; x[2] = n2_; }
        goto L_44868e;
        }
        { const double n0_ = x[2]; const double n2_ = x[0]; x[0] = n0_; x[2] = n2_; }
        goto L_44860f;
        L_448549: COVX(0x448549);
        /* 448549 fld dword ptr [0xe9923c] */
        const double t1520 = (double)ldf(g + (uint32_t)(0xe9923cu));
        /* 44854f fcomp st(2) */
        const unsigned t1521 = cmpcc(t1520, x[1]);
        /* 448551 fnstsw ax */
        ax_sw = swbase | t1521 | (((top0 - 6u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 448553 test ah, 0x5 */
        /* 448556 jp 0x4485b9 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        R24X_LOOPCHK();
        goto L_4485b9;
        }
        goto L_448558;
        L_448492: COVX(0x448492);
        /* 448492 fld dword ptr [0x9055d0] */
        const double t1522 = (double)ldf(g + (uint32_t)(0x9055d0u));
        /* 448498 fcomp st(3) */
        const unsigned t1523 = cmpcc(t1522, x[2]);
        /* 44849a fnstsw ax */
        ax_sw = swbase | t1523 | (((top0 - 6u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 44849c test ah, 0x5 */
        /* 44849f jp 0x4484e4 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        R24X_LOOPCHK();
        goto L_4484e4;
        }
        goto L_4484a1;
        L_448253: COVX(0x448253);
        /* 448253 fcomp st(1) */
        const unsigned t1524 = cmpcc(x[0], x[1]);
        /* 448255 fnstsw ax */
        ax_sw = swbase | t1524 | (((top0 - 6u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 448257 test ah, 0x41 */
        /* 44825a jne 0x4482b2 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; const double n5_ = x[6]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        R24X_LOOPCHK();
        goto L_4482b2;
        }
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; const double n5_ = x[6]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_44825c;
        L_4481c9: COVX(0x4481c9);
        /* 4481c9 fld st(4) */
        /* 4481cb fmul qword ptr [0x904eb8] */
        const double t1525 = RX(x[4] * ldd(g + (uint32_t)(0x904eb8u)));
        /* 4481d1 fmul st, st(3) */
        const double t1526 = RX(t1525 * x[2]);
        /* 4481d3 fabs  */
        const double t1527 = __builtin_fabs(t1526);
        /* 4481d5 fstp dword ptr [esp + 0x58] */
        XSTF((gp(g, esp) + 0x58), (float)t1527);
        /* 4481d9 fld dword ptr [esp + 0x58] */
        const double t1528 = (double)ldf((gp(g, esp) + 0x58));
        /* 4481dd faddp st(2), st */
        const double t1529 = RX(x[1] + t1528);
        /* 4481df fxch st(1) */
        /* 4481e1 fstp dword ptr [esi] */
        XSTF(gp(g, esi), (float)t1529);
        /* 4481e3 fld st(3) */
        /* 4481e5 fmul st, st(2) */
        const double t1530 = RX(x[4] * x[2]);
        /* 4481e7 fabs  */
        const double t1531 = __builtin_fabs(t1530);
        /* 4481e9 fstp dword ptr [esp + 0x58] */
        XSTF((gp(g, esp) + 0x58), (float)t1531);
        /* 4481ed fld dword ptr [esp + 0x58] */
        const double t1532 = (double)ldf((gp(g, esp) + 0x58));
        /* 4481f1 fmul qword ptr [0x9050d8] */
        const double t1533 = RX(t1532 * ldd(g + (uint32_t)(0x9050d8u)));
        /* 4481f7 fsubp st(2), st */
        const double t1534 = RX(x[2] - t1533);
        /* 4481f9 fxch st(1) */
        /* 4481fb fstp dword ptr [esi + 0x4] */
        XSTF((gp(g, esi) + 0x4), (float)t1534);
        /* 4481fe fld st(2) */
        /* 448200 fmul st, st(2) */
        const double t1535 = RX(x[4] * x[3]);
        /* 448202 fabs  */
        const double t1536 = __builtin_fabs(t1535);
        /* 448204 fstp dword ptr [esp + 0x58] */
        XSTF((gp(g, esp) + 0x58), (float)t1536);
        /* 448208 fld dword ptr [esp + 0x58] */
        const double t1537 = (double)ldf((gp(g, esp) + 0x58));
        /* 44820c fmul st, st(1) */
        const double t1538 = RX(t1537 * x[0]);
        /* 44820e faddp st(1), st */
        const double t1539 = RX(x[0] + t1538);
        /* 448210 jmp 0x4482bb */
        { const double n0_ = t1539; const double n1_ = x[3]; const double n2_ = x[4]; const double n3_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        R24X_LOOPCHK();
        goto L_4482bb;
        L_448802: COVX(0x448802);
        /* 448802 fld dword ptr [0x9055d0] */
        const double t1540 = (double)ldf(g + (uint32_t)(0x9055d0u));
        /* 448808 fcomp st(3) */
        const unsigned t1541 = cmpcc(t1540, x[2]);
        /* 44880a fnstsw ax */
        ax_sw = swbase | t1541 | (((top0 - 6u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 44880c test ah, 0x5 */
        /* 44880f jp 0x448854 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        R24X_LOOPCHK();
        goto L_448854;
        }
        goto L_448811;
        L_448699: COVX(0x448699);
        /* 448699 fstp dword ptr [esi + 0x8] */
        XSTF((gp(g, esi) + 0x8), (float)x[0]);
        /* 44869c add esi, ecx */
        const uint32_t t1542 = (uint32_t)(esi + ecx);
        esi = t1542;
        /* 44869e fld dword ptr [ebx] */
        const double t1543 = (double)ldf(gp(g, ebx));
        /* 4486a0 fstp dword ptr [esp + 0x18] */
        XSTF((gp(g, esp) + 0x18), (float)t1543);
        /* 4486a4 fld dword ptr [ebx + 0x4] */
        const double t1544 = (double)ldf((gp(g, ebx) + 0x4));
        /* 4486a7 fstp dword ptr [esp + 0x1c] */
        XSTF((gp(g, esp) + 0x1c), (float)t1544);
        /* 4486ab fld dword ptr [ebx + 0x8] */
        const double t1545 = (double)ldf((gp(g, ebx) + 0x8));
        /* 4486ae add ebx, ecx */
        const uint32_t t1546 = (uint32_t)(ebx + ecx);
        ebx = t1546;
        /* 4486b0 fstp dword ptr [esp + 0x14] */
        XSTF((gp(g, esp) + 0x14), (float)t1545);
        /* 4486b4 fld dword ptr [0xb5d210] */
        const double t1547 = (double)ldf(g + (uint32_t)(0xb5d210u));
        /* 4486ba fld dword ptr [esp + 0x1c] */
        const double t1548 = (double)ldf((gp(g, esp) + 0x1c));
        /* 4486be fcom st(1) */
        const unsigned t1549 = cmpcc(t1548, t1547);
        /* 4486c0 fnstsw ax */
        ax_sw = swbase | t1549 | (((top0 - 5u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4486c2 fstp st(1) */
        /* 4486c4 fld dword ptr [esp + 0x18] */
        const double t1550 = (double)ldf((gp(g, esp) + 0x18));
        /* 4486c8 fld dword ptr [esp + 0x14] */
        const double t1551 = (double)ldf((gp(g, esp) + 0x14));
        /* 4486cc test ah, 0x5 */
        /* 4486cf jp 0x448765 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = t1551; const double n1_ = t1550; const double n2_ = t1548; const double n3_ = x[1]; const double n4_ = x[2]; const double n5_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_448765;
        }
        { const double n0_ = t1551; const double n1_ = t1550; const double n2_ = t1548; const double n3_ = x[1]; const double n4_ = x[2]; const double n5_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_4486d5;
        L_44868e: COVX(0x44868e);
        /* 44868e fxch st(2) */
        { const double n0_ = x[2]; const double n2_ = x[0]; x[0] = n0_; x[2] = n2_; }
        R24X_LOOPCHK();
        goto L_448690;
        L_44860f: COVX(0x44860f);
        /* 44860f fld dword ptr [0x8af048] */
        const double t1552 = (double)ldf(g + (uint32_t)(0x8af048u));
        /* 448615 fcomp st(2) */
        const unsigned t1553 = cmpcc(t1552, x[1]);
        /* 448617 fnstsw ax */
        ax_sw = swbase | t1553 | (((top0 - 6u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 448619 test ah, 0x41 */
        /* 44861c jne 0x44868e */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        R24X_LOOPCHK();
        goto L_44868e;
        }
        goto L_44861e;
        L_448558: COVX(0x448558);
        /* 448558 fld dword ptr [0x1283ddc] */
        const double t1554 = (double)ldf(g + (uint32_t)(0x1283ddcu));
        /* 44855e fcomp st(3) */
        const unsigned t1555 = cmpcc(t1554, x[2]);
        /* 448560 fnstsw ax */
        ax_sw = swbase | t1555 | (((top0 - 6u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 448562 test ah, 0x41 */
        /* 448565 jne 0x4485b9 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        R24X_LOOPCHK();
        goto L_4485b9;
        }
        goto L_448567;
        L_4484a1: COVX(0x4484a1);
        /* 4484a1 fld st(3) */
        /* 4484a3 fmul st, st(6) */
        const double t1556 = RX(x[3] * x[5]);
        /* 4484a5 fmul st, st(1) */
        const double t1557 = RX(t1556 * x[0]);
        /* 4484a7 fabs  */
        const double t1558 = __builtin_fabs(t1557);
        /* 4484a9 fstp dword ptr [esp + 0x58] */
        XSTF((gp(g, esp) + 0x58), (float)t1558);
        /* 4484ad fld dword ptr [esp + 0x58] */
        const double t1559 = (double)ldf((gp(g, esp) + 0x58));
        /* 4484b1 faddp st(2), st */
        const double t1560 = RX(x[1] + t1559);
        /* 4484b3 fxch st(1) */
        /* 4484b5 fstp dword ptr [esi] */
        XSTF(gp(g, esi), (float)t1560);
        /* 4484b7 fld st(2) */
        /* 4484b9 fmul st, st(1) */
        const double t1561 = RX(x[3] * x[0]);
        /* 4484bb fabs  */
        const double t1562 = __builtin_fabs(t1561);
        /* 4484bd fstp dword ptr [esp + 0x58] */
        XSTF((gp(g, esp) + 0x58), (float)t1562);
        /* 4484c1 fld dword ptr [esp + 0x58] */
        const double t1563 = (double)ldf((gp(g, esp) + 0x58));
        /* 4484c5 fmul qword ptr [0x905030] */
        const double t1564 = RX(t1563 * ldd(g + (uint32_t)(0x905030u)));
        /* 4484cb fsubp st(1), st */
        const double t1565 = RX(x[0] - t1564);
        /* 4484cd fstp dword ptr [esi + 0x4] */
        XSTF((gp(g, esi) + 0x4), (float)t1565);
        /* 4484d0 fld st(1) */
        /* 4484d2 fmul st, st(3) */
        const double t1566 = RX(x[3] * x[4]);
        /* 4484d4 fabs  */
        const double t1567 = __builtin_fabs(t1566);
        /* 4484d6 fstp dword ptr [esp + 0x58] */
        XSTF((gp(g, esp) + 0x58), (float)t1567);
        /* 4484da fld dword ptr [esp + 0x58] */
        const double t1568 = (double)ldf((gp(g, esp) + 0x58));
        /* 4484de fmul st, st(1) */
        const double t1569 = RX(t1568 * x[2]);
        /* 4484e0 faddp st(1), st */
        const double t1570 = RX(x[2] + t1569);
        /* 4484e2 jmp 0x4484ef */
        { const double n0_ = t1570; const double n1_ = x[3]; const double n2_ = x[4]; const double n3_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        R24X_LOOPCHK();
        goto L_4484ef;
        L_44825c: COVX(0x44825c);
        /* 44825c fld dword ptr [0xb087cc] */
        const double t1571 = (double)ldf(g + (uint32_t)(0xb087ccu));
        /* 448262 fcomp st(1) */
        const unsigned t1572 = cmpcc(t1571, x[0]);
        /* 448264 fnstsw ax */
        ax_sw = swbase | t1572 | (((top0 - 6u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 448266 test ah, 0x5 */
        /* 448269 jp 0x4482b2 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        R24X_LOOPCHK();
        goto L_4482b2;
        }
        goto L_44826b;
        L_448811: COVX(0x448811);
        /* 448811 fld st(3) */
        /* 448813 fmul st, st(6) */
        const double t1573 = RX(x[3] * x[5]);
        /* 448815 fmul st, st(1) */
        const double t1574 = RX(t1573 * x[0]);
        /* 448817 fabs  */
        const double t1575 = __builtin_fabs(t1574);
        /* 448819 fstp dword ptr [esp + 0x58] */
        XSTF((gp(g, esp) + 0x58), (float)t1575);
        /* 44881d fld dword ptr [esp + 0x58] */
        const double t1576 = (double)ldf((gp(g, esp) + 0x58));
        /* 448821 faddp st(2), st */
        const double t1577 = RX(x[1] + t1576);
        /* 448823 fxch st(1) */
        /* 448825 fstp dword ptr [esi] */
        XSTF(gp(g, esi), (float)t1577);
        /* 448827 fld st(2) */
        /* 448829 fmul st, st(1) */
        const double t1578 = RX(x[3] * x[0]);
        /* 44882b fabs  */
        const double t1579 = __builtin_fabs(t1578);
        /* 44882d fstp dword ptr [esp + 0x58] */
        XSTF((gp(g, esp) + 0x58), (float)t1579);
        /* 448831 fld dword ptr [esp + 0x58] */
        const double t1580 = (double)ldf((gp(g, esp) + 0x58));
        /* 448835 fmul qword ptr [0x905030] */
        const double t1581 = RX(t1580 * ldd(g + (uint32_t)(0x905030u)));
        /* 44883b fsubp st(1), st */
        const double t1582 = RX(x[0] - t1581);
        /* 44883d fstp dword ptr [esi + 0x4] */
        XSTF((gp(g, esi) + 0x4), (float)t1582);
        /* 448840 fld st(1) */
        /* 448842 fmul st, st(3) */
        const double t1583 = RX(x[3] * x[4]);
        /* 448844 fabs  */
        const double t1584 = __builtin_fabs(t1583);
        /* 448846 fstp dword ptr [esp + 0x58] */
        XSTF((gp(g, esp) + 0x58), (float)t1584);
        /* 44884a fld dword ptr [esp + 0x58] */
        const double t1585 = (double)ldf((gp(g, esp) + 0x58));
        /* 44884e fmul st, st(1) */
        const double t1586 = RX(t1585 * x[2]);
        /* 448850 faddp st(1), st */
        const double t1587 = RX(x[2] + t1586);
        /* 448852 jmp 0x44885f */
        { const double n0_ = t1587; const double n1_ = x[3]; const double n2_ = x[4]; const double n3_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        R24X_LOOPCHK();
        goto L_44885f;
        L_448765: COVX(0x448765);
        /* 448765 fxch st(1) */
        /* 448767 fstp dword ptr [esi] */
        XSTF(gp(g, esi), (float)x[1]);
        /* 448769 fxch st(1) */
        /* 44876b fstp dword ptr [esi + 0x4] */
        XSTF((gp(g, esi) + 0x4), (float)x[2]);
        { const double n1_ = x[3]; const double n2_ = x[4]; const double n3_ = x[5]; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_44876e;
        L_4486d5: COVX(0x4486d5);
        /* 4486d5 fxch st(2) */
        /* 4486d7 fcom qword ptr [0x905d10] */
        const unsigned t1588 = cmpcc(x[2], ldd(g + (uint32_t)(0x905d10u)));
        /* 4486dd fnstsw ax */
        ax_sw = swbase | t1588 | (((top0 - 6u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4486df test ah, 0x41 */
        /* 4486e2 jne 0x448763 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = x[2]; const double n2_ = x[0]; x[0] = n0_; x[2] = n2_; }
        goto L_448763;
        }
        { const double n0_ = x[2]; const double n2_ = x[0]; x[0] = n0_; x[2] = n2_; }
        goto L_4486e4;
        L_44861e: COVX(0x44861e);
        /* 44861e fld dword ptr [0xe9923c] */
        const double t1589 = (double)ldf(g + (uint32_t)(0xe9923cu));
        /* 448624 fcomp st(2) */
        const unsigned t1590 = cmpcc(t1589, x[1]);
        /* 448626 fnstsw ax */
        ax_sw = swbase | t1590 | (((top0 - 6u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 448628 test ah, 0x5 */
        /* 44862b jp 0x44868e */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        R24X_LOOPCHK();
        goto L_44868e;
        }
        goto L_44862d;
        L_448567: COVX(0x448567);
        /* 448567 fld dword ptr [0x9055d0] */
        const double t1591 = (double)ldf(g + (uint32_t)(0x9055d0u));
        /* 44856d fcomp st(3) */
        const unsigned t1592 = cmpcc(t1591, x[2]);
        /* 44856f fnstsw ax */
        ax_sw = swbase | t1592 | (((top0 - 6u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 448571 test ah, 0x5 */
        /* 448574 jp 0x4485b9 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        R24X_LOOPCHK();
        goto L_4485b9;
        }
        goto L_448576;
        L_44826b: COVX(0x44826b);
        /* 44826b fld st(4) */
        /* 44826d fmul qword ptr [0x904e98] */
        const double t1593 = RX(x[4] * ldd(g + (uint32_t)(0x904e98u)));
        /* 448273 fmul st, st(3) */
        const double t1594 = RX(t1593 * x[2]);
        /* 448275 fabs  */
        const double t1595 = __builtin_fabs(t1594);
        /* 448277 fstp dword ptr [esp + 0x58] */
        XSTF((gp(g, esp) + 0x58), (float)t1595);
        /* 44827b fld dword ptr [esp + 0x58] */
        const double t1596 = (double)ldf((gp(g, esp) + 0x58));
        /* 44827f faddp st(2), st */
        const double t1597 = RX(x[1] + t1596);
        /* 448281 fxch st(1) */
        /* 448283 fstp dword ptr [esi] */
        XSTF(gp(g, esi), (float)t1597);
        /* 448285 fld st(3) */
        /* 448287 fmul st, st(2) */
        const double t1598 = RX(x[4] * x[2]);
        /* 448289 fabs  */
        const double t1599 = __builtin_fabs(t1598);
        /* 44828b fstp dword ptr [esp + 0x58] */
        XSTF((gp(g, esp) + 0x58), (float)t1599);
        /* 44828f fld dword ptr [esp + 0x58] */
        const double t1600 = (double)ldf((gp(g, esp) + 0x58));
        /* 448293 fmul st, st(3) */
        const double t1601 = RX(t1600 * x[3]);
        /* 448295 fsubp st(2), st */
        const double t1602 = RX(x[2] - t1601);
        /* 448297 fxch st(1) */
        /* 448299 fstp dword ptr [esi + 0x4] */
        XSTF((gp(g, esi) + 0x4), (float)t1602);
        /* 44829c fld st(2) */
        /* 44829e fmul st, st(4) */
        const double t1603 = RX(x[4] * x[5]);
        /* 4482a0 fabs  */
        const double t1604 = __builtin_fabs(t1603);
        /* 4482a2 fstp dword ptr [esp + 0x58] */
        XSTF((gp(g, esp) + 0x58), (float)t1604);
        /* 4482a6 fld dword ptr [esp + 0x58] */
        const double t1605 = (double)ldf((gp(g, esp) + 0x58));
        /* 4482aa fmul st, st(1) */
        const double t1606 = RX(t1605 * x[0]);
        /* 4482ac faddp st(1), st */
        const double t1607 = RX(x[0] + t1606);
        /* 4482ae jmp 0x4482bb */
        { const double n0_ = t1607; const double n1_ = x[3]; const double n2_ = x[4]; const double n3_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        R24X_LOOPCHK();
        goto L_4482bb;
        L_44876e: COVX(0x44876e);
        /* 44876e fstp dword ptr [esi + 0x8] */
        XSTF((gp(g, esi) + 0x8), (float)x[0]);
        /* 448771 add esi, ecx */
        const uint32_t t1608 = (uint32_t)(esi + ecx);
        esi = t1608;
        /* 448773 sub edi, 0x1 */
        const uint32_t t1609 = (uint32_t)(edi - 0x1u);
        const uint32_t t1610 = edi;
        edi = t1609;
        /* 448776 jne 0x44841f */
        if (t1609 != 0) {
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        fl_z = t1609 == 0; fl_s = ((int32_t)t1609 < 0);
        R24X_LOOPCHK();
        goto L_44841f;
        }
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        fl_z = t1609 == 0; fl_s = ((int32_t)t1609 < 0);
        goto L_44877c;
        L_448763: COVX(0x448763);
        /* 448763 fxch st(2) */
        { const double n0_ = x[2]; const double n2_ = x[0]; x[0] = n0_; x[2] = n2_; }
        R24X_LOOPCHK();
        goto L_448765;
        L_4486e4: COVX(0x4486e4);
        /* 4486e4 fld dword ptr [0x8af048] */
        const double t1611 = (double)ldf(g + (uint32_t)(0x8af048u));
        /* 4486ea fcomp st(2) */
        const unsigned t1612 = cmpcc(t1611, x[1]);
        /* 4486ec fnstsw ax */
        ax_sw = swbase | t1612 | (((top0 - 6u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4486ee test ah, 0x41 */
        /* 4486f1 jne 0x448763 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        R24X_LOOPCHK();
        goto L_448763;
        }
        goto L_4486f3;
        L_44862d: COVX(0x44862d);
        /* 44862d fld dword ptr [0x1283ddc] */
        const double t1613 = (double)ldf(g + (uint32_t)(0x1283ddcu));
        /* 448633 fcomp st(3) */
        const unsigned t1614 = cmpcc(t1613, x[2]);
        /* 448635 fnstsw ax */
        ax_sw = swbase | t1614 | (((top0 - 6u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 448637 test ah, 0x41 */
        /* 44863a jne 0x44868e */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        R24X_LOOPCHK();
        goto L_44868e;
        }
        goto L_44863c;
        L_448576: COVX(0x448576);
        /* 448576 fld st(3) */
        /* 448578 fmul st, st(6) */
        const double t1615 = RX(x[3] * x[5]);
        /* 44857a fmul st, st(1) */
        const double t1616 = RX(t1615 * x[0]);
        /* 44857c fabs  */
        const double t1617 = __builtin_fabs(t1616);
        /* 44857e fstp dword ptr [esp + 0x58] */
        XSTF((gp(g, esp) + 0x58), (float)t1617);
        /* 448582 fld dword ptr [esp + 0x58] */
        const double t1618 = (double)ldf((gp(g, esp) + 0x58));
        /* 448586 faddp st(2), st */
        const double t1619 = RX(x[1] + t1618);
        /* 448588 fxch st(1) */
        /* 44858a fstp dword ptr [esi] */
        XSTF(gp(g, esi), (float)t1619);
        /* 44858c fld st(2) */
        /* 44858e fmul st, st(1) */
        const double t1620 = RX(x[3] * x[0]);
        /* 448590 fabs  */
        const double t1621 = __builtin_fabs(t1620);
        /* 448592 fstp dword ptr [esp + 0x58] */
        XSTF((gp(g, esp) + 0x58), (float)t1621);
        /* 448596 fld dword ptr [esp + 0x58] */
        const double t1622 = (double)ldf((gp(g, esp) + 0x58));
        /* 44859a fmul qword ptr [0x905030] */
        const double t1623 = RX(t1622 * ldd(g + (uint32_t)(0x905030u)));
        /* 4485a0 fsubp st(1), st */
        const double t1624 = RX(x[0] - t1623);
        /* 4485a2 fstp dword ptr [esi + 0x4] */
        XSTF((gp(g, esi) + 0x4), (float)t1624);
        /* 4485a5 fld st(1) */
        /* 4485a7 fmul st, st(3) */
        const double t1625 = RX(x[3] * x[4]);
        /* 4485a9 fabs  */
        const double t1626 = __builtin_fabs(t1625);
        /* 4485ab fstp dword ptr [esp + 0x58] */
        XSTF((gp(g, esp) + 0x58), (float)t1626);
        /* 4485af fld dword ptr [esp + 0x58] */
        const double t1627 = (double)ldf((gp(g, esp) + 0x58));
        /* 4485b3 fmul st, st(1) */
        const double t1628 = RX(t1627 * x[2]);
        /* 4485b5 faddp st(1), st */
        const double t1629 = RX(x[2] + t1628);
        /* 4485b7 jmp 0x4485c4 */
        { const double n0_ = t1629; const double n1_ = x[3]; const double n2_ = x[4]; const double n3_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        R24X_LOOPCHK();
        goto L_4485c4;
        L_44877c: COVX(0x44877c);
        /* 44877c mov edi, dword ptr [esp + 0x2c] */
        edi = rd32((gp(g, esp) + 0x2c));
        R24X_LOOPCHK();
        goto L_448780;
        L_4486f3: COVX(0x4486f3);
        /* 4486f3 fld dword ptr [0xe9923c] */
        const double t1630 = (double)ldf(g + (uint32_t)(0xe9923cu));
        /* 4486f9 fcomp st(2) */
        const unsigned t1631 = cmpcc(t1630, x[1]);
        /* 4486fb fnstsw ax */
        ax_sw = swbase | t1631 | (((top0 - 6u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4486fd test ah, 0x5 */
        /* 448700 jp 0x448763 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        R24X_LOOPCHK();
        goto L_448763;
        }
        goto L_448702;
        L_44863c: COVX(0x44863c);
        /* 44863c fld dword ptr [0x9055d0] */
        const double t1632 = (double)ldf(g + (uint32_t)(0x9055d0u));
        /* 448642 fcomp st(3) */
        const unsigned t1633 = cmpcc(t1632, x[2]);
        /* 448644 fnstsw ax */
        ax_sw = swbase | t1633 | (((top0 - 6u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 448646 test ah, 0x5 */
        /* 448649 jp 0x44868e */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        R24X_LOOPCHK();
        goto L_44868e;
        }
        goto L_44864b;
        L_448702: COVX(0x448702);
        /* 448702 fld dword ptr [0x1283ddc] */
        const double t1634 = (double)ldf(g + (uint32_t)(0x1283ddcu));
        /* 448708 fcomp st(3) */
        const unsigned t1635 = cmpcc(t1634, x[2]);
        /* 44870a fnstsw ax */
        ax_sw = swbase | t1635 | (((top0 - 6u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 44870c test ah, 0x41 */
        /* 44870f jne 0x448763 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        R24X_LOOPCHK();
        goto L_448763;
        }
        goto L_448711;
        L_44864b: COVX(0x44864b);
        /* 44864b fld st(3) */
        /* 44864d fmul st, st(6) */
        const double t1636 = RX(x[3] * x[5]);
        /* 44864f fmul st, st(1) */
        const double t1637 = RX(t1636 * x[0]);
        /* 448651 fabs  */
        const double t1638 = __builtin_fabs(t1637);
        /* 448653 fstp dword ptr [esp + 0x58] */
        XSTF((gp(g, esp) + 0x58), (float)t1638);
        /* 448657 fld dword ptr [esp + 0x58] */
        const double t1639 = (double)ldf((gp(g, esp) + 0x58));
        /* 44865b faddp st(2), st */
        const double t1640 = RX(x[1] + t1639);
        /* 44865d fxch st(1) */
        /* 44865f fstp dword ptr [esi] */
        XSTF(gp(g, esi), (float)t1640);
        /* 448661 fld st(2) */
        /* 448663 fmul st, st(1) */
        const double t1641 = RX(x[3] * x[0]);
        /* 448665 fabs  */
        const double t1642 = __builtin_fabs(t1641);
        /* 448667 fstp dword ptr [esp + 0x58] */
        XSTF((gp(g, esp) + 0x58), (float)t1642);
        /* 44866b fld dword ptr [esp + 0x58] */
        const double t1643 = (double)ldf((gp(g, esp) + 0x58));
        /* 44866f fmul qword ptr [0x905030] */
        const double t1644 = RX(t1643 * ldd(g + (uint32_t)(0x905030u)));
        /* 448675 fsubp st(1), st */
        const double t1645 = RX(x[0] - t1644);
        /* 448677 fstp dword ptr [esi + 0x4] */
        XSTF((gp(g, esi) + 0x4), (float)t1645);
        /* 44867a fld st(1) */
        /* 44867c fmul st, st(3) */
        const double t1646 = RX(x[3] * x[4]);
        /* 44867e fabs  */
        const double t1647 = __builtin_fabs(t1646);
        /* 448680 fstp dword ptr [esp + 0x58] */
        XSTF((gp(g, esp) + 0x58), (float)t1647);
        /* 448684 fld dword ptr [esp + 0x58] */
        const double t1648 = (double)ldf((gp(g, esp) + 0x58));
        /* 448688 fmul st, st(1) */
        const double t1649 = RX(t1648 * x[2]);
        /* 44868a faddp st(1), st */
        const double t1650 = RX(x[2] + t1649);
        /* 44868c jmp 0x448699 */
        { const double n0_ = t1650; const double n1_ = x[3]; const double n2_ = x[4]; const double n3_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        R24X_LOOPCHK();
        goto L_448699;
        L_448711: COVX(0x448711);
        /* 448711 fld dword ptr [0x9055d0] */
        const double t1651 = (double)ldf(g + (uint32_t)(0x9055d0u));
        /* 448717 fcomp st(3) */
        const unsigned t1652 = cmpcc(t1651, x[2]);
        /* 448719 fnstsw ax */
        ax_sw = swbase | t1652 | (((top0 - 6u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 44871b test ah, 0x5 */
        /* 44871e jp 0x448763 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        R24X_LOOPCHK();
        goto L_448763;
        }
        goto L_448720;
        L_448720: COVX(0x448720);
        /* 448720 fld st(3) */
        /* 448722 fmul st, st(6) */
        const double t1653 = RX(x[3] * x[5]);
        /* 448724 fmul st, st(1) */
        const double t1654 = RX(t1653 * x[0]);
        /* 448726 fabs  */
        const double t1655 = __builtin_fabs(t1654);
        /* 448728 fstp dword ptr [esp + 0x58] */
        XSTF((gp(g, esp) + 0x58), (float)t1655);
        /* 44872c fld dword ptr [esp + 0x58] */
        const double t1656 = (double)ldf((gp(g, esp) + 0x58));
        /* 448730 faddp st(2), st */
        const double t1657 = RX(x[1] + t1656);
        /* 448732 fxch st(1) */
        /* 448734 fstp dword ptr [esi] */
        XSTF(gp(g, esi), (float)t1657);
        /* 448736 fld st(2) */
        /* 448738 fmul st, st(1) */
        const double t1658 = RX(x[3] * x[0]);
        /* 44873a fabs  */
        const double t1659 = __builtin_fabs(t1658);
        /* 44873c fstp dword ptr [esp + 0x58] */
        XSTF((gp(g, esp) + 0x58), (float)t1659);
        /* 448740 fld dword ptr [esp + 0x58] */
        const double t1660 = (double)ldf((gp(g, esp) + 0x58));
        /* 448744 fmul qword ptr [0x905030] */
        const double t1661 = RX(t1660 * ldd(g + (uint32_t)(0x905030u)));
        /* 44874a fsubp st(1), st */
        const double t1662 = RX(x[0] - t1661);
        /* 44874c fstp dword ptr [esi + 0x4] */
        XSTF((gp(g, esi) + 0x4), (float)t1662);
        /* 44874f fld st(1) */
        /* 448751 fmul st, st(3) */
        const double t1663 = RX(x[3] * x[4]);
        /* 448753 fabs  */
        const double t1664 = __builtin_fabs(t1663);
        /* 448755 fstp dword ptr [esp + 0x58] */
        XSTF((gp(g, esp) + 0x58), (float)t1664);
        /* 448759 fld dword ptr [esp + 0x58] */
        const double t1665 = (double)ldf((gp(g, esp) + 0x58));
        /* 44875d fmul st, st(1) */
        const double t1666 = RX(t1665 * x[2]);
        /* 44875f faddp st(1), st */
        const double t1667 = RX(x[2] + t1666);
        /* 448761 jmp 0x44876e */
        { const double n0_ = t1667; const double n1_ = x[3]; const double n2_ = x[4]; const double n3_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        R24X_LOOPCHK();
        goto L_44876e;
    
out:
    R24X_CHK_OUT();
    X86C_EPILOGUE
    R24X_LEAVE()
}
R24X_CLONES(body_4479e0)
void *sub_4479e0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x4479E0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    R24X_WRAP(body_4479e0);
    NCOUNT(sa2v_native_logic_calls[23]);
    return memory;
}
