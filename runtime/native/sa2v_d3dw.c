/* sa2v_d3dw.c: exact x86c natives of the render device wrapper's translated methods 0x866E30 / 0x866E80 / 0x869070 (p1-d3dw, 2026-12-10;
 * generator tools/d3dw/gen.sh, proof tools/d3dw/diff.sh, docs/P1_D3D_WRAPPERS_20261210.md).
 *
 * Why: in the City Escape car section the three are still translated code and cost 0.15 ms/frame together on the Vita's main core
 * (docs/CE_CORE0_BUCKET_AUDIT_20261210.md row 10, DTrace qip1 / qcb1: 0.34 / 0.30 / 0.26 % of the main thread's samples). Their sibling 0x866DE0 is
 * already an x86c native (sa2v_native_logic.c); these are the same kind of function:
 *   0x866E30  SetPixel/VertexShaderConstantF of 1 register   thiscall, ret 0xC:  kind [esp+4] 0 -> COM +178h, 1 -> COM +1B4h, else nothing
 *   0x866E80  the same for n floats (rounded up to registers)  ret 0x10, tail-jumps into the COM method (`jmp ecx`)
 *   0x869070  cached SetRenderState (state [esp+4], value [esp+8]), ret 8: cache fields at [this+300h..374h], 10 setter shapes through
 *             a switch (two-level jump table), one of them converts the value as an unsigned int through the x87 (FILD + FADD 2^32).
 * Every guest load / store happens as the guest does it, in the guest's order; the COM method (the D3D9 front end) is called exactly as the
 * translated code calls it (SA2V_PD_CALL for `call reg`, __remill_jump for the tail jump), so the front end sees identical calls.
 * Not reproduced (dead after the return, as in the other x86c natives): the integer flags, FOP/FIP, the tag word and the x87 data slots.
 *
 * Key: run.cfg ne_d3dw= (host env SA2V_NE_D3DW), default 0 = the translated bodies (tsx_X, one load, a test and a tail branch per call).
 *   1 = the natives (where chao_mesh_wr=1 answers a call itself, sa2v_chaomesh.c's skip of a redundant upload / SetState and its direct-to-front-end route, the
 *   call never reaches them: on the Vita CE run all 866E30 / 866E80 uploads are such calls).   4 = the natives AND no chao_mesh_wr shortcut for these three methods
 *   (A/B against the shortcut).   2 (or 6) = verify, also without the shortcut so that every call is verified: for every call the native runs with the REAL callee (the call is recorded: target, registers, status / control
 *   word, the live stack window, the wrapper's cache fields), then the state, stack window and cache fields are put back and the TRANSLATED copy
 *   (d3t_X, linked with its indirect calls renamed __remill_function_d3ic / __remill_jd3i) runs; its call is checked against the record (same
 *   target, same registers / status word / live stack / cache fields) and answered from it (the callee runs once); then the eight registers, the status
 *   word, the stack window and the cache fields are compared. The game continues with the native's result.
 *   "NE d3dw" line at exit (sa2v_d3dw_dump, called from sa2v_chaomesh_dump): calls per function, verified, mismatches (field mask, first field).
 * Entries d3w_X are called by sa2v_chaomesh.c's sub_X wrappers in place of tsx_X (chao_mesh_wr still decides first). */
#include <stdint.h>
#include "sa2v_perdraw.h"   /* run.cfg perdraw= (SA2V_PD_CALL) */
#include <string.h>
#include <stdlib.h>
#include <stdio.h>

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
static inline __attribute__((always_inline)) u8 *gp(u8 *g, uint32_t r) { return g + r; }
static inline void wr32(u8 *p, uint32_t v) { *(u32u *)p = v; }
static inline float ldf(const u8 *p) { return *(const f32a *)p; }
/* a float store from the x87: a register never holds a signalling NaN (FLD quiets it), so a stored NaN is quiet even when the compiler folds a
 * load-store copy (float)(double)f into a plain move */
static inline void stf(u8 *p, float v) {
    uint32_t u; memcpy(&u, &v, 4);
    if ((u & 0x7F800000u) == 0x7F800000u && (u & 0x007FFFFFu)) u |= 0x00400000u;
    wr32(p, u);
}
static inline double ldd(const u8 *p) { double v; memcpy(&v, p, 8); return v; }
static inline void std_(u8 *p, double v) { memcpy(p, &v, 8); }
static inline uint32_t rd16z(const u8 *p) { uint16_t v; memcpy(&v, p, 2); return v; }
static inline void wr16(u8 *p, uint32_t v) { const uint16_t w = (uint16_t)v; memcpy(p, &w, 2); }
static inline int par8(uint32_t v) { v ^= v >> 4; return (int)((0x6996u >> (v & 0xFu)) & 1u); }
static inline unsigned cmpcc(double a, double b) {
    if (__builtin_isunordered(a, b)) return 0x4500u;
    return a < b ? 0x0100u : a > b ? 0u : 0x4000u;
}
extern volatile uint32_t sa2v_cur_fn;
#define MARK(va) (sa2v_cur_fn = (va))
static inline int pc24(const u8 *s) { uint16_t cw; memcpy(&cw, s + N_CW, 2); return (cw & 0x300u) == 0; }
/* PC24 rounding of a double result exactly as the translated code does it (same as sa2v_native_logic.c) */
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
#define R(x) (p24 ? r24(x) : (x))
#ifndef COVX
#define COVX(a)                 /* a coverage hook for the difftest (empty in the game) */
#endif
/* D3_X87 (defined per body by the generator): 1 = the body uses the x87 (869070's FILD / FSTP: the status word is read at entry and written back at calls and
 * at the end, as the other x86c natives); 0 = no x87 instruction (866E30 / 866E80): the status word is not touched at all (exactly as the translated code) */
#define X86C_PROLOGUE \
    uint32_t eax = rd32(s + N_EAX), ecx = rd32(s + N_ECX), edx = rd32(s + N_EDX), ebx = rd32(s + N_EBX); \
    uint32_t ebp = rd32(s + N_EBP), esi = rd32(s + N_ESI), edi = rd32(s + N_EDI), esp = rd32(s + N_ESP); \
    double x[8]; uint16_t sw0 = 0; if (D3_X87) memcpy(&sw0, s + N_SW, 2); \
    const unsigned top0 = (sw0 >> 11) & 7u; uint32_t swbase = sw0 & ~0x7D00u, ax_sw = 0; (void)ax_sw; (void)x; \
    int fl_z = 0, fl_s = 0; (void)fl_z; (void)fl_s; (void)p24; \
    const uint32_t fsbase = rd32(s + N_FSB); (void)fsbase;
/* D3_W (defined per body by the generator): the registers the body assigns (bit 0 EAX, 1 ECX, 2 EDX, 3 EBX, 4 EBP, 5 ESI, 6 EDI); ESP is always written. The state already
 * holds every other register, and the translated code leaves those words alone too, so they are not stored (nor handed over at a call: same words) */
#define D3_ST(bit, off, v) do { if (D3_W & (bit)) wr32(s + (off), (v)); } while (0)
#define D3_STORE_REGS() do { D3_ST(1, N_EAX, eax); D3_ST(2, N_ECX, ecx); D3_ST(4, N_EDX, edx); D3_ST(8, N_EBX, ebx); D3_ST(16, N_EBP, ebp); D3_ST(32, N_ESI, esi); D3_ST(64, N_EDI, edi); } while (0)
#define X86C_EPILOGUE \
    D3_STORE_REGS(); wr32(s + N_ESP, esp); \
    if (D3_X87) { const uint16_t sw_ = (uint16_t)(swbase | (top0 << 11)); memcpy(s + N_SW, &sw_, 2); }

int sa2v_ne_d3dw;   /* run.cfg ne_d3dw= (main.c) / host env SA2V_NE_D3DW: 1 = natives, 2 = verify */
gfn tsx_866e30, tsx_866e80, tsx_869070;   /* the translated bodies, renamed (sa2v_chaomesh.c's block: sa2v_tsx_gen) */
gfn d3t_866e30, d3t_866e80, d3t_869070;   /* the verify copies: the translated bodies, indirect calls renamed */
void *__remill_jump(void *, uint32_t, void *);

/* ---- counters -------------------------------------------------------------------------------------------------------------------------------- */
/* per-call counters: host only (a load, add and store per call saved on the Vita; there the line's call counts are the verified calls) */
#if defined(__arm__)
#define D3_COUNT(k) ((void)0)
#else
/* host: the harnesses end with _exit (no destructor), so the totals line is printed every 65536 counted calls (the last line is the result) */
static void d3_host_dump(void);
#define D3_COUNT(k) do { d3_n[k]++; if (__builtin_expect(((d3_n[0] + d3_n[1] + d3_n[2]) & 0xFFFFu) == 0, 0)) d3_host_dump(); } while (0)
#endif
/* The x87 status word is compared on TOP only (bits 11-13): the condition codes C0-C3 and the sticky exception flags are dead at a call and at a return (the
 * D3D9 methods are not x87 code; the game's compares always run fcom / fnstsw first), and the x86c natives do not reproduce them (as the other natives and
 * sa2v_drawwrap.c's verify). The translated FILD / FUCOM leave e.g. C0 / C3 set where the native keeps the entry word's. */
#define D3_SWM 0x3800u
static uint32_t d3_n[3], d3_ver, d3_mism, d3_mfield, d3_first = 0xFFFFFFFFu, d3_first_d, d3_skip, d3_desync;

/* ---- verify (ne_d3dw=2) ---------------------------------------------------------------------------------------------------------------------- */
/* The state block (4 KB), the stack window [ESP - D3_LO, ESP + D3_HI) at entry, and the wrapper's cache fields [this + D3_GLO, + D3_GN) (0x869070
 * writes [this+300h+4*state] and [this+35Ch+state], reads +374h). Every guest write of the three is inside one of them (stack pushes and the two stack
 * argument slots, the cache words); the COM method (the front end) writes none of them but a callee's effect is recorded and replayed anyway. */
enum { D3_SB = 4096, D3_LO = 0x100, D3_HI = 0x40, D3_WN = D3_LO + D3_HI, D3_GLO = 0x2F0, D3_GN = 0x90 };
static int d3_rec_on, d3_replay;
static struct {
    int have, used; uint32_t va, esp, gbase, r_in[8]; uint16_t sw_in, cw_in;
    u8 w_in[D3_WN], g_in[D3_GN], s_out[D3_SB], w_out[D3_WN], g_out[D3_GN];
} d3_r;
static u8 d3_buf[2][D3_SB + D3_WN + D3_GN];   /* [0] the entry state, [1] the native's result */
static const unsigned d3_F[8] = {N_EAX, N_ECX, N_EDX, N_EBX, N_EBP, N_ESI, N_EDI, N_ESP};
static uint32_t d3_E, d3_G;                    /* the verify's ESP at entry, the cache base (0 = none) */
static int d3_cur_bad;
static void d3_bad(unsigned field, uint32_t detail) {
    if (d3_first == 0xFFFFFFFFu) { d3_first = field; d3_first_d = detail; }
    d3_mfield |= 1u << field; d3_cur_bad = 1;
}
static unsigned d3_diff(const u8 *a, const u8 *b, unsigned n) { unsigned k = 0; while (k < n && a[k] == b[k]) k++; return k; }
static void d3_save(u8 *o, const u8 *s, const u8 *g) {
    memcpy(o, s, D3_SB); memcpy(o + D3_SB, g + d3_E - D3_LO, D3_WN);
    if (d3_G) memcpy(o + D3_SB + D3_WN, g + d3_G + D3_GLO, D3_GN);
}
static void d3_load(const u8 *o, u8 *s, u8 *g) {
    memcpy(s, o, D3_SB); memcpy(g + d3_E - D3_LO, o + D3_SB, D3_WN);
    if (d3_G) memcpy(g + d3_G + D3_GLO, o + D3_SB + D3_WN, D3_GN);
}
/* phase 1: the call leaving the function (the state already holds the call's registers and ESP) */
static void d3_rec_pre(u8 *s, u8 *g, uint32_t va) {
    if (d3_r.have) { d3_r.have = 2; return; }   /* a second call: not expected (each path calls at most once) */
    d3_r.have = 1; d3_r.used = 0; d3_r.va = va; d3_r.esp = rd32(s + N_ESP);
    for (int i = 0; i < 8; i++) d3_r.r_in[i] = rd32(s + d3_F[i]);
    memcpy(&d3_r.sw_in, s + N_SW, 2); memcpy(&d3_r.cw_in, s + N_CW, 2);
    memcpy(d3_r.w_in, g + d3_E - D3_LO, D3_WN);
    if (d3_G) memcpy(d3_r.g_in, g + d3_G + D3_GLO, D3_GN);
}
static void d3_rec_post(u8 *s, u8 *g) {
    if (d3_r.have != 1) return;
    memcpy(d3_r.s_out, s, D3_SB); memcpy(d3_r.w_out, g + d3_E - D3_LO, D3_WN);
    if (d3_G) memcpy(d3_r.g_out, g + d3_G + D3_GLO, D3_GN);
}
/* phase 2: the translated copy's call: check it against the record, apply the recorded effect */
static void *d3_replay_call(u8 *s, u8 *g, uint32_t va) {
    if (d3_r.have != 1 || d3_r.used || d3_r.va != va) {   /* the runs diverged: `ret` and go on */
        d3_bad(8, va); d3_desync++;
        wr32(s + N_ESP, rd32(s + N_ESP) + 4u);
        return g;
    }
    d3_r.used = 1;
    for (int i = 0; i < 8; i++) if (rd32(s + d3_F[i]) != d3_r.r_in[i]) {
        d3_bad(4, (uint32_t)i | (va << 8));
#if !defined(__arm__)
        static int shown; if (shown++ < 8) { printf("D3DW call %06x reg %d translated %08x native %08x\n", (unsigned)va, i, (unsigned)rd32(s + d3_F[i]), (unsigned)d3_r.r_in[i]); fflush(stdout); }
#endif
        break;
    }
    if (((rd16z(s + N_SW) ^ d3_r.sw_in) & D3_SWM) || memcmp(s + N_CW, &d3_r.cw_in, 2)) {
        d3_bad(5, va);
#if !defined(__arm__)
        static int shown5; if (shown5++ < 6) { printf("D3DW call %06x sw translated %04x native %04x cw translated %04x native %04x\n", (unsigned)va, (unsigned)rd16z(s + N_SW), (unsigned)d3_r.sw_in, (unsigned)rd16z(s + N_CW), (unsigned)d3_r.cw_in); fflush(stdout); }
#endif
    }
    const uint32_t lo = d3_E - D3_LO, live = d3_r.esp - lo;   /* the live stack: [ESP at the call, E + D3_HI) */
    if (live <= D3_WN && memcmp(g + d3_r.esp, d3_r.w_in + live, D3_WN - live)) d3_bad(6, live + d3_diff(g + d3_r.esp, d3_r.w_in + live, D3_WN - live));
    if (d3_G && memcmp(g + d3_G + D3_GLO, d3_r.g_in, D3_GN)) d3_bad(7, d3_diff(g + d3_G + D3_GLO, d3_r.g_in, D3_GN));
    memcpy(s, d3_r.s_out, D3_SB); memcpy(g + lo, d3_r.w_out, D3_WN);
    if (d3_G) memcpy(g + d3_G + D3_GLO, d3_r.g_out, D3_GN);
    return g;
}
/* the verify copies' indirect call / tail jump (the lifted objects' __remill_function_call / __remill_jump, renamed) */
void *__remill_function_d3ic(void *s, uint32_t pc, void *g) {
    if (!d3_replay) return __remill_function_call(s, pc, g);
    return d3_replay_call((u8 *)s, (u8 *)g, pc);
}
void *__remill_jd3i(void *s, uint32_t pc, void *g) {
    if (!d3_replay) return __remill_jump(s, pc, g);
    return d3_replay_call((u8 *)s, (u8 *)g, pc);
}

static void *d3_verify(u8 *s, uint32_t pc, u8 *g, gfn *nat, gfn *tr) {
    if (d3_rec_on || d3_replay) { d3_skip++; return nat(s, pc, g); }   /* (a re-entry under a verify: no nesting) */
    d3_E = rd32(s + N_ESP);
    { const uint32_t w = rd32(s + N_ECX); d3_G = (w >= 0x10000u && w < 0x7F000000u) ? w : 0; }
    d3_save(d3_buf[0], s, g);
    memset(&d3_r, 0, sizeof d3_r); d3_cur_bad = 0;
    d3_rec_on = 1; nat(s, pc, g); d3_rec_on = 0;
    d3_save(d3_buf[1], s, g);
    d3_load(d3_buf[0], s, g);
    d3_replay = 1; tr(s, pc, g); d3_replay = 0;
    if (d3_r.have > 1 || (d3_r.have == 1 && !d3_r.used)) d3_bad(9, (uint32_t)d3_r.have);   /* (no call on a path is fine: the replay would have flagged a call the native did not make) */
    {   /* the translated copy's result against the native's */
        const u8 *n = d3_buf[1];
        for (int i = 0; i < 8; i++) if (memcmp(s + d3_F[i], n + d3_F[i], 4)) { d3_bad(0, (uint32_t)i); break; }
        if ((rd16z(s + N_SW) ^ rd16z(n + N_SW)) & D3_SWM) d3_bad(1, rd16z(s + N_SW) | rd16z(n + N_SW) << 16);
        if (memcmp(g + d3_E - D3_LO, n + D3_SB, D3_WN)) d3_bad(2, d3_diff(g + d3_E - D3_LO, n + D3_SB, D3_WN));
        if (d3_G && memcmp(g + d3_G + D3_GLO, n + D3_SB + D3_WN, D3_GN)) d3_bad(3, d3_diff(g + d3_G + D3_GLO, n + D3_SB + D3_WN, D3_GN));
    }
    d3_ver++;
#if defined(__arm__)
    d3_n[pc == 0x866e30u ? 0 : pc == 0x866e80u ? 1 : 2]++;
#endif
    if (d3_cur_bad) {
        d3_mism++;
#if !defined(__arm__)
        if (d3_mism <= 8) { printf("D3DW VERIFY FAIL entry %06x fields 0x%x first %d+0x%x\n", (unsigned)pc, (unsigned)d3_mfield, (int)d3_first, (unsigned)d3_first_d); fflush(stdout); }
#endif
    }
    d3_load(d3_buf[1], s, g);   /* the game goes on with the native's result (its callee really ran) */
    return g;
}

/* ---- calls: the real callee (recorded in verify phase 1), exactly as the translated code calls it ---------------------------------------------- */
#define D3_REGS_OUT_() \
        D3_STORE_REGS(); \
        if (D3_X87) { const uint16_t sw_ = (uint16_t)(swbase | (top0 << 11)); memcpy(s + N_SW, &sw_, 2); }
#define D3_IN_() \
        MARK(SELF); \
        eax = rd32(s + N_EAX); ecx = rd32(s + N_ECX); edx = rd32(s + N_EDX); ebx = rd32(s + N_EBX); \
        ebp = rd32(s + N_EBP); esi = rd32(s + N_ESI); edi = rd32(s + N_EDI); esp = rd32(s + N_ESP); \
        if (D3_X87) { uint16_t sw_; memcpy(&sw_, s + N_SW, 2); swbase = sw_ & ~0x7D00u; }
#define D3_EXT_(call, va_) do { \
        if (__builtin_expect(d3_rec_on, 0)) { d3_rec_pre(s, g, (va_)); call; d3_rec_post(s, g); } else { call; } \
    } while (0)
#define CALLI(tv, ret, d0, d1) do { _Static_assert((d0) == 0 && (d1) == 0, "x87 call"); const uint32_t tgt_ = (tv); \
        wr32(g + esp - 4, (ret)); D3_REGS_OUT_() wr32(s + N_ESP, esp - 4); \
        D3_EXT_(SA2V_PD_CALL(s, tgt_, g), tgt_); \
        D3_IN_() } while (0)
/* a call whose return address is the function's `ret N` (nothing of ours runs after it): the callee's final state IS the result, so the registers are not read
 * back and written again; only ESP gets the `ret N` pop (the same state the epilogue would store) */
#define CALLI_RET(tv, ret, pop) do { _Static_assert(!D3_X87, "terminal call with x87 state"); const uint32_t tgt_ = (tv); \
        wr32(g + esp - 4, (ret)); D3_REGS_OUT_() wr32(s + N_ESP, esp - 4); \
        D3_EXT_(SA2V_PD_CALL(s, tgt_, g), tgt_); \
        MARK(SELF); wr32(s + N_ESP, rd32(s + N_ESP) + 4u + (pop)); return; } while (0)
/* `jmp reg` into the COM method: the registers handed over as at a call, no return address pushed (the method returns to our caller through the one
 * at ESP, and pops our arguments); nothing of ours runs after it (the callee's state is the result) */
#define TAILJMPI(tv) do { _Static_assert(!D3_X87, "tail jump with x87 state"); const uint32_t tgt_ = (tv); \
        D3_REGS_OUT_() wr32(s + N_ESP, esp); \
        D3_EXT_(__remill_jump(s, tgt_, g), tgt_); \
        MARK(SELF); return; } while (0)

/* ==== generated by tools/d3dw/gen.sh (do not edit below; regenerate) ==== */

/* guest 0x866E30 (x86c) */
#define D3_X87 0
#define D3_W 0x07
static inline __attribute__((always_inline)) void body_866e30(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_866e30: COVX(0x866e30);
        /* 866e30 mov eax, dword ptr [esp + 0x4] */
        eax = rd32((gp(g, esp) + 0x4));
        /* 866e34 test eax, eax */
        const uint32_t t0 = (eax & eax);
        /* 866e36 jne 0x866e55 */
        if (t0 != 0) {
        fl_z = t0 == 0; fl_s = ((int32_t)t0 < 0);
        goto L_866e55;
        }
        fl_z = t0 == 0; fl_s = ((int32_t)t0 < 0);
        goto L_866e38;
        L_866e55: COVX(0x866e55);
        /* 866e55 cmp eax, 0x1 */
        const uint32_t t1 = eax;
        const uint32_t t2 = 0x1u;
        /* 866e58 jne 0x866e74 */
        if (t1 != t2) {
        fl_z = (uint32_t)t1 == (uint32_t)t2; fl_s = ((int32_t)(uint32_t)(t1 - t2) < 0);
        goto L_866e74;
        }
        fl_z = (uint32_t)t1 == (uint32_t)t2; fl_s = ((int32_t)(uint32_t)(t1 - t2) < 0);
        goto L_866e5a;
        L_866e38: COVX(0x866e38);
        /* 866e38 mov edx, dword ptr [esp + 0xc] */
        edx = rd32((gp(g, esp) + 0xc));
        /* 866e3c mov eax, dword ptr [ecx + 0x38] */
        eax = rd32((gp(g, ecx) + 0x38));
        /* 866e3f mov ecx, dword ptr [eax] */
        ecx = rd32(gp(g, eax));
        /* 866e41 push 0x1 */
        const uint32_t t3 = 0x1u;
        esp -= 4; wr32(gp(g, esp), t3);
        /* 866e43 push edx */
        const uint32_t t4 = edx;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 866e44 mov edx, dword ptr [esp + 0x10] */
        edx = rd32((gp(g, esp) + 0x10));
        /* 866e48 push edx */
        const uint32_t t5 = edx;
        esp -= 4; wr32(gp(g, esp), t5);
        /* 866e49 push eax */
        const uint32_t t6 = eax;
        esp -= 4; wr32(gp(g, esp), t6);
        /* 866e4a mov eax, dword ptr [ecx + 0x178] */
        eax = rd32((gp(g, ecx) + 0x178));
        /* 866e50 call eax */
        const uint32_t t7 = eax;
        CALLI_RET(t7, 0x866e52u, 0xc);
        L_866e74: COVX(0x866e74);
        /* 866e74 ret 0xc */
        esp += 4 + 0xc;
        goto out;
        L_866e5a: COVX(0x866e5a);
        /* 866e5a mov edx, dword ptr [esp + 0xc] */
        edx = rd32((gp(g, esp) + 0xc));
        /* 866e5e mov eax, dword ptr [ecx + 0x38] */
        eax = rd32((gp(g, ecx) + 0x38));
        /* 866e61 mov ecx, dword ptr [eax] */
        ecx = rd32(gp(g, eax));
        /* 866e63 push 0x1 */
        const uint32_t t8 = 0x1u;
        esp -= 4; wr32(gp(g, esp), t8);
        /* 866e65 push edx */
        const uint32_t t9 = edx;
        esp -= 4; wr32(gp(g, esp), t9);
        /* 866e66 mov edx, dword ptr [esp + 0x10] */
        edx = rd32((gp(g, esp) + 0x10));
        /* 866e6a push edx */
        const uint32_t t10 = edx;
        esp -= 4; wr32(gp(g, esp), t10);
        /* 866e6b push eax */
        const uint32_t t11 = eax;
        esp -= 4; wr32(gp(g, esp), t11);
        /* 866e6c mov eax, dword ptr [ecx + 0x1b4] */
        eax = rd32((gp(g, ecx) + 0x1b4));
        /* 866e72 call eax */
        const uint32_t t12 = eax;
        CALLI_RET(t12, 0x866e74u, 0xc);
    
out:
    X86C_EPILOGUE
}
#undef D3_X87
#undef D3_W
static void *nat_866e30(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory; const uint32_t SELF = 0x866E30U; MARK(SELF);
    body_866e30(s, g, SELF, 0);   /* no rounding: one body for both precision settings */
    return memory;
}
void *d3w_866e30(void *state, uint32_t pc, void *memory) {
    const int m_ = sa2v_ne_d3dw;
    if (__builtin_expect(!m_ || pc != 0x866E30U, 1)) return tsx_866e30(state, pc, memory);   /* key off: one load, a test, a tail branch */
    D3_COUNT(0);
    if (m_ & 2) return d3_verify((u8 *)state, pc, (u8 *)memory, nat_866e30, d3t_866e30);
    return nat_866e30(state, pc, memory);
}
/* guest 0x866E80 (x86c) */
#define D3_X87 0
#define D3_W 0x07
static inline __attribute__((always_inline)) void body_866e80(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_866e80: COVX(0x866e80);
        /* 866e80 mov eax, dword ptr [esp + 0x10] */
        eax = rd32((gp(g, esp) + 0x10));
        /* 866e84 mov edx, eax */
        edx = eax;
        /* 866e86 and edx, 0x80000003 */
        const uint32_t t0 = (uint32_t)(edx & 0x80000003u);
        edx = t0;
        /* 866e8c jns 0x866e93 */
        if (!((int32_t)t0 < 0)) {
        fl_z = t0 == 0; fl_s = ((int32_t)t0 < 0);
        goto L_866e93;
        }
        fl_z = t0 == 0; fl_s = ((int32_t)t0 < 0);
        goto L_866e8e;
        L_866e93: COVX(0x866e93);
        /* 866e93 cdq  */
        edx = (uint32_t)((int32_t)eax >> 31);
        /* 866e94 jne 0x866ea0 */
        if (!fl_z) {
        goto L_866ea0;
        }
        goto L_866e96;
        L_866e8e: COVX(0x866e8e);
        /* 866e8e dec edx */
        const uint32_t t1 = (uint32_t)(edx - 1u);
        edx = t1;
        /* 866e8f or edx, -0x4 */
        const uint32_t t2 = (uint32_t)(edx | 0xfffffffcu);
        edx = t2;
        /* 866e92 inc edx */
        const uint32_t t3 = (uint32_t)(edx + 1u);
        edx = t3;
        fl_z = t3 == 0; fl_s = ((int32_t)t3 < 0);
        goto L_866e93;
        L_866ea0: COVX(0x866ea0);
        /* 866ea0 and edx, 0x3 */
        const uint32_t t4 = (uint32_t)(edx & 0x3u);
        edx = t4;
        /* 866ea3 add eax, edx */
        const uint32_t t5 = (uint32_t)(eax + edx);
        eax = t5;
        /* 866ea5 sar eax, 0x2 */
        const uint32_t t6 = (uint32_t)((int32_t)eax >> 2);
        eax = t6;
        /* 866ea8 inc eax */
        const uint32_t t7 = (uint32_t)(eax + 1u);
        eax = t7;
        fl_z = t7 == 0; fl_s = ((int32_t)t7 < 0);
        goto L_866ea9;
        L_866e96: COVX(0x866e96);
        /* 866e96 and edx, 0x3 */
        const uint32_t t8 = (uint32_t)(edx & 0x3u);
        edx = t8;
        /* 866e99 add eax, edx */
        const uint32_t t9 = (uint32_t)(eax + edx);
        eax = t9;
        /* 866e9b sar eax, 0x2 */
        const uint32_t t10 = (uint32_t)((int32_t)eax >> 2);
        eax = t10;
        /* 866e9e jmp 0x866ea9 */
        fl_z = t10 == 0; fl_s = ((int32_t)t10 < 0);
        goto L_866ea9;
        L_866ea9: COVX(0x866ea9);
        /* 866ea9 mov edx, dword ptr [esp + 0x4] */
        edx = rd32((gp(g, esp) + 0x4));
        /* 866ead test edx, edx */
        const uint32_t t11 = (edx & edx);
        /* 866eaf jne 0x866ec6 */
        if (t11 != 0) {
        fl_z = t11 == 0; fl_s = ((int32_t)t11 < 0);
        goto L_866ec6;
        }
        fl_z = t11 == 0; fl_s = ((int32_t)t11 < 0);
        goto L_866eb1;
        L_866ec6: COVX(0x866ec6);
        /* 866ec6 cmp edx, 0x1 */
        const uint32_t t12 = edx;
        const uint32_t t13 = 0x1u;
        /* 866ec9 jne 0x866ee0 */
        if (t12 != t13) {
        fl_z = (uint32_t)t12 == (uint32_t)t13; fl_s = ((int32_t)(uint32_t)(t12 - t13) < 0);
        goto L_866ee0;
        }
        fl_z = (uint32_t)t12 == (uint32_t)t13; fl_s = ((int32_t)(uint32_t)(t12 - t13) < 0);
        goto L_866ecb;
        L_866eb1: COVX(0x866eb1);
        /* 866eb1 mov ecx, dword ptr [ecx + 0x38] */
        ecx = rd32((gp(g, ecx) + 0x38));
        /* 866eb4 mov edx, dword ptr [ecx] */
        edx = rd32(gp(g, ecx));
        /* 866eb6 mov dword ptr [esp + 0x4], ecx */
        wr32((gp(g, esp) + 0x4), ecx);
        /* 866eba mov ecx, dword ptr [edx + 0x178] */
        ecx = rd32((gp(g, edx) + 0x178));
        /* 866ec0 mov dword ptr [esp + 0x10], eax */
        wr32((gp(g, esp) + 0x10), eax);
        /* 866ec4 jmp ecx */
        const uint32_t t14 = ecx;
        TAILJMPI(t14);
        goto out;
        L_866ee0: COVX(0x866ee0);
        /* 866ee0 ret 0x10 */
        esp += 4 + 0x10;
        goto out;
        L_866ecb: COVX(0x866ecb);
        /* 866ecb mov ecx, dword ptr [ecx + 0x38] */
        ecx = rd32((gp(g, ecx) + 0x38));
        /* 866ece mov edx, dword ptr [ecx] */
        edx = rd32(gp(g, ecx));
        /* 866ed0 mov dword ptr [esp + 0x4], ecx */
        wr32((gp(g, esp) + 0x4), ecx);
        /* 866ed4 mov ecx, dword ptr [edx + 0x1b4] */
        ecx = rd32((gp(g, edx) + 0x1b4));
        /* 866eda mov dword ptr [esp + 0x10], eax */
        wr32((gp(g, esp) + 0x10), eax);
        /* 866ede jmp ecx */
        const uint32_t t15 = ecx;
        TAILJMPI(t15);
        goto out;
    
out:
    X86C_EPILOGUE
}
#undef D3_X87
#undef D3_W
static void *nat_866e80(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory; const uint32_t SELF = 0x866E80U; MARK(SELF);
    body_866e80(s, g, SELF, 0);   /* no rounding: one body for both precision settings */
    return memory;
}
void *d3w_866e80(void *state, uint32_t pc, void *memory) {
    const int m_ = sa2v_ne_d3dw;
    if (__builtin_expect(!m_ || pc != 0x866E80U, 1)) return tsx_866e80(state, pc, memory);   /* key off: one load, a test, a tail branch */
    D3_COUNT(1);
    if (m_ & 2) return d3_verify((u8 *)state, pc, (u8 *)memory, nat_866e80, d3t_866e80);
    return nat_866e80(state, pc, memory);
}
/* guest 0x869070 (x86c) */
#define D3_X87 1
#define D3_W 0x6f
static inline __attribute__((always_inline)) void body_869070(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_869070: COVX(0x869070);
        /* 869070 cmp byte ptr [ecx + 0x374], 0x0 */
        const uint32_t t0 = (uint32_t)g[(uint32_t)(ecx + 0x374u)];
        const uint32_t t1 = 0x0u;
        /* 869077 mov eax, dword ptr [esp + 0x8] */
        eax = rd32((gp(g, esp) + 0x8));
        /* 86907b mov edx, dword ptr [esp + 0x4] */
        edx = rd32((gp(g, esp) + 0x4));
        /* 86907f je 0x8690b0 */
        if ((uint8_t)t0 == (uint8_t)t1) {
        fl_z = (uint8_t)t0 == (uint8_t)t1; fl_s = ((int8_t)(uint8_t)(t0 - t1) < 0);
        goto L_8690b0;
        }
        fl_z = (uint8_t)t0 == (uint8_t)t1; fl_s = ((int8_t)(uint8_t)(t0 - t1) < 0);
        goto L_869081;
        L_8690b0: COVX(0x8690b0);
        /* 8690b0 push esi */
        const uint32_t t2 = esi;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 8690b1 mov esi, dword ptr [0x174c1e4] */
        esi = rd32(g + (uint32_t)(0x174c1e4u));
        /* 8690b7 mov esi, dword ptr [esi + 8*edx + 0x4] */
        esi = rd32(g + (uint32_t)(esi + 8*edx + 0x4u));
        /* 8690bb cmp edx, 0x16 */
        const uint32_t t3 = edx;
        const uint32_t t4 = 0x16u;
        /* 8690be ja 0x869245 */
        if (t3 > t4) {
        fl_z = (uint32_t)t3 == (uint32_t)t4; fl_s = ((int32_t)(uint32_t)(t3 - t4) < 0);
        goto L_869245;
        }
        fl_z = (uint32_t)t3 == (uint32_t)t4; fl_s = ((int32_t)(uint32_t)(t3 - t4) < 0);
        goto L_8690c4;
        L_869081: COVX(0x869081);
        /* 869081 cmp byte ptr [edx + ecx + 0x35c], 0x0 */
        const uint32_t t5 = (uint32_t)g[(uint32_t)(edx + ecx + 0x35cu)];
        const uint32_t t6 = 0x0u;
        /* 869089 je 0x86909c */
        if ((uint8_t)t5 == (uint8_t)t6) {
        fl_z = (uint8_t)t5 == (uint8_t)t6; fl_s = ((int8_t)(uint8_t)(t5 - t6) < 0);
        goto L_86909c;
        }
        fl_z = (uint8_t)t5 == (uint8_t)t6; fl_s = ((int8_t)(uint8_t)(t5 - t6) < 0);
        goto L_86908b;
        L_869245: COVX(0x869245);
        /* 869245 pop esi */
        const uint32_t t7 = rd32(gp(g, esp));
        esp += 4;
        esi = t7;
        goto L_869246;
        L_8690c4: COVX(0x8690c4);
        /* 8690c4 movzx edx, byte ptr [edx + 0x869274] */
        edx = (uint32_t)g[(uint32_t)(edx + 0x869274u)];
        /* 8690cb push ebx */
        const uint32_t t8 = ebx;
        esp -= 4; wr32(gp(g, esp), t8);
        /* 8690cc push edi */
        const uint32_t t9 = edi;
        esp -= 4; wr32(gp(g, esp), t9);
        /* 8690cd jmp dword ptr [4*edx + 0x86924c] */
        switch (edx) {
        case 0u:
        goto L_8690d4;
        case 1u:
        goto L_869114;
        case 2u:
        goto L_869134;
        case 3u:
        goto L_869154;
        case 4u:
        goto L_869171;
        case 5u:
        goto L_8690f4;
        case 6u:
        goto L_869191;
        case 7u:
        goto L_8691d7;
        case 8u:
        goto L_8691f7;
        case 9u:
        goto L_8691a7;
        default: __builtin_unreachable();
        }
        L_86909c: COVX(0x86909c);
        /* 86909c cmp dword ptr [ecx + 4*edx + 0x300], eax */
        const uint32_t t10 = rd32(g + (uint32_t)(ecx + 4*edx + 0x300u));
        const uint32_t t11 = eax;
        /* 8690a3 je 0x869246 */
        if (t10 == t11) {
        fl_z = (uint32_t)t10 == (uint32_t)t11; fl_s = ((int32_t)(uint32_t)(t10 - t11) < 0);
        goto L_869246;
        }
        fl_z = (uint32_t)t10 == (uint32_t)t11; fl_s = ((int32_t)(uint32_t)(t10 - t11) < 0);
        goto L_8690a9;
        L_86908b: COVX(0x86908b);
        /* 86908b mov dword ptr [ecx + 4*edx + 0x300], eax */
        wr32(g + (uint32_t)(ecx + 4*edx + 0x300u), eax);
        /* 869092 mov byte ptr [edx + ecx + 0x35c], 0x0 */
        g[(uint32_t)(edx + ecx + 0x35cu)] = (u8)(0x0u);
        /* 86909a jmp 0x8690b0 */
        goto L_8690b0;
        L_869246: COVX(0x869246);
        /* 869246 ret 0x8 */
        esp += 4 + 0x8;
        goto out;
        L_8690d4: COVX(0x8690d4);
        /* 8690d4 mov edi, dword ptr [0x174c1b8] */
        edi = rd32(g + (uint32_t)(0x174c1b8u));
        /* 8690da mov eax, dword ptr [edi + 8*eax + 0x4] */
        eax = rd32(g + (uint32_t)(edi + 8*eax + 0x4u));
        /* 8690de mov ecx, dword ptr [ecx + 0x38] */
        ecx = rd32((gp(g, ecx) + 0x38));
        /* 8690e1 mov edx, dword ptr [ecx] */
        edx = rd32(gp(g, ecx));
        /* 8690e3 push eax */
        const uint32_t t12 = eax;
        esp -= 4; wr32(gp(g, esp), t12);
        /* 8690e4 push esi */
        const uint32_t t13 = esi;
        esp -= 4; wr32(gp(g, esp), t13);
        /* 8690e5 push ecx */
        const uint32_t t14 = ecx;
        esp -= 4; wr32(gp(g, esp), t14);
        /* 8690e6 mov ecx, dword ptr [edx + 0xe4] */
        ecx = rd32((gp(g, edx) + 0xe4));
        /* 8690ec call ecx */
        const uint32_t t15 = ecx;
        CALLI(t15, 0x8690eeu, 0, 0);
        /* 8690ee pop edi */
        const uint32_t t16 = rd32(gp(g, esp));
        esp += 4;
        edi = t16;
        /* 8690ef pop ebx */
        const uint32_t t17 = rd32(gp(g, esp));
        esp += 4;
        ebx = t17;
        /* 8690f0 pop esi */
        const uint32_t t18 = rd32(gp(g, esp));
        esp += 4;
        esi = t18;
        /* 8690f1 ret 0x8 */
        esp += 4 + 0x8;
        goto out;
        L_869114: COVX(0x869114);
        /* 869114 mov edi, dword ptr [0x174c1e8] */
        edi = rd32(g + (uint32_t)(0x174c1e8u));
        /* 86911a mov eax, dword ptr [edi + 8*eax + 0x4] */
        eax = rd32(g + (uint32_t)(edi + 8*eax + 0x4u));
        /* 86911e mov ecx, dword ptr [ecx + 0x38] */
        ecx = rd32((gp(g, ecx) + 0x38));
        /* 869121 mov edx, dword ptr [ecx] */
        edx = rd32(gp(g, ecx));
        /* 869123 push eax */
        const uint32_t t19 = eax;
        esp -= 4; wr32(gp(g, esp), t19);
        /* 869124 push esi */
        const uint32_t t20 = esi;
        esp -= 4; wr32(gp(g, esp), t20);
        /* 869125 push ecx */
        const uint32_t t21 = ecx;
        esp -= 4; wr32(gp(g, esp), t21);
        /* 869126 mov ecx, dword ptr [edx + 0xe4] */
        ecx = rd32((gp(g, edx) + 0xe4));
        /* 86912c call ecx */
        const uint32_t t22 = ecx;
        CALLI(t22, 0x86912eu, 0, 0);
        /* 86912e pop edi */
        const uint32_t t23 = rd32(gp(g, esp));
        esp += 4;
        edi = t23;
        /* 86912f pop ebx */
        const uint32_t t24 = rd32(gp(g, esp));
        esp += 4;
        ebx = t24;
        /* 869130 pop esi */
        const uint32_t t25 = rd32(gp(g, esp));
        esp += 4;
        esi = t25;
        /* 869131 ret 0x8 */
        esp += 4 + 0x8;
        goto out;
        L_869134: COVX(0x869134);
        /* 869134 mov edi, dword ptr [0x174c1ec] */
        edi = rd32(g + (uint32_t)(0x174c1ecu));
        /* 86913a mov eax, dword ptr [edi + 8*eax + 0x4] */
        eax = rd32(g + (uint32_t)(edi + 8*eax + 0x4u));
        /* 86913e mov ecx, dword ptr [ecx + 0x38] */
        ecx = rd32((gp(g, ecx) + 0x38));
        /* 869141 mov edx, dword ptr [ecx] */
        edx = rd32(gp(g, ecx));
        /* 869143 push eax */
        const uint32_t t26 = eax;
        esp -= 4; wr32(gp(g, esp), t26);
        /* 869144 push esi */
        const uint32_t t27 = esi;
        esp -= 4; wr32(gp(g, esp), t27);
        /* 869145 push ecx */
        const uint32_t t28 = ecx;
        esp -= 4; wr32(gp(g, esp), t28);
        /* 869146 mov ecx, dword ptr [edx + 0xe4] */
        ecx = rd32((gp(g, edx) + 0xe4));
        /* 86914c call ecx */
        const uint32_t t29 = ecx;
        CALLI(t29, 0x86914eu, 0, 0);
        /* 86914e pop edi */
        const uint32_t t30 = rd32(gp(g, esp));
        esp += 4;
        edi = t30;
        /* 86914f pop ebx */
        const uint32_t t31 = rd32(gp(g, esp));
        esp += 4;
        ebx = t31;
        /* 869150 pop esi */
        const uint32_t t32 = rd32(gp(g, esp));
        esp += 4;
        esi = t32;
        /* 869151 ret 0x8 */
        esp += 4 + 0x8;
        goto out;
        L_869154: COVX(0x869154);
        /* 869154 mov ecx, dword ptr [ecx + 0x38] */
        ecx = rd32((gp(g, ecx) + 0x38));
        /* 869157 mov edx, dword ptr [ecx] */
        edx = rd32(gp(g, ecx));
        /* 869159 xor ebx, ebx */
        ebx = 0u;
        /* 86915b test eax, eax */
        const uint32_t t33 = (eax & eax);
        /* 86915d mov eax, dword ptr [edx + 0xe4] */
        eax = rd32((gp(g, edx) + 0xe4));
        /* 869163 setne bl */
        ebx = (ebx & ~(0xFFu << 0)) | ((((uint32_t)!(t33 == 0)) & 0xFFu) << 0);
        /* 869166 push ebx */
        const uint32_t t34 = ebx;
        esp -= 4; wr32(gp(g, esp), t34);
        /* 869167 push esi */
        const uint32_t t35 = esi;
        esp -= 4; wr32(gp(g, esp), t35);
        /* 869168 push ecx */
        const uint32_t t36 = ecx;
        esp -= 4; wr32(gp(g, esp), t36);
        /* 869169 call eax */
        const uint32_t t37 = eax;
        CALLI(t37, 0x86916bu, 0, 0);
        /* 86916b pop edi */
        const uint32_t t38 = rd32(gp(g, esp));
        esp += 4;
        edi = t38;
        /* 86916c pop ebx */
        const uint32_t t39 = rd32(gp(g, esp));
        esp += 4;
        ebx = t39;
        /* 86916d pop esi */
        const uint32_t t40 = rd32(gp(g, esp));
        esp += 4;
        esi = t40;
        /* 86916e ret 0x8 */
        esp += 4 + 0x8;
        goto out;
        L_869171: COVX(0x869171);
        /* 869171 mov edi, dword ptr [0x174c1f0] */
        edi = rd32(g + (uint32_t)(0x174c1f0u));
        /* 869177 mov eax, dword ptr [edi + 8*eax + 0x4] */
        eax = rd32(g + (uint32_t)(edi + 8*eax + 0x4u));
        /* 86917b mov ecx, dword ptr [ecx + 0x38] */
        ecx = rd32((gp(g, ecx) + 0x38));
        /* 86917e mov edx, dword ptr [ecx] */
        edx = rd32(gp(g, ecx));
        /* 869180 push eax */
        const uint32_t t41 = eax;
        esp -= 4; wr32(gp(g, esp), t41);
        /* 869181 push esi */
        const uint32_t t42 = esi;
        esp -= 4; wr32(gp(g, esp), t42);
        /* 869182 push ecx */
        const uint32_t t43 = ecx;
        esp -= 4; wr32(gp(g, esp), t43);
        /* 869183 mov ecx, dword ptr [edx + 0xe4] */
        ecx = rd32((gp(g, edx) + 0xe4));
        /* 869189 call ecx */
        const uint32_t t44 = ecx;
        CALLI(t44, 0x86918bu, 0, 0);
        /* 86918b pop edi */
        const uint32_t t45 = rd32(gp(g, esp));
        esp += 4;
        edi = t45;
        /* 86918c pop ebx */
        const uint32_t t46 = rd32(gp(g, esp));
        esp += 4;
        ebx = t46;
        /* 86918d pop esi */
        const uint32_t t47 = rd32(gp(g, esp));
        esp += 4;
        esi = t47;
        /* 86918e ret 0x8 */
        esp += 4 + 0x8;
        goto out;
        L_8690f4: COVX(0x8690f4);
        /* 8690f4 mov edi, dword ptr [0x174c1d0] */
        edi = rd32(g + (uint32_t)(0x174c1d0u));
        /* 8690fa mov eax, dword ptr [edi + 8*eax + 0x4] */
        eax = rd32(g + (uint32_t)(edi + 8*eax + 0x4u));
        /* 8690fe mov ecx, dword ptr [ecx + 0x38] */
        ecx = rd32((gp(g, ecx) + 0x38));
        /* 869101 mov edx, dword ptr [ecx] */
        edx = rd32(gp(g, ecx));
        /* 869103 push eax */
        const uint32_t t48 = eax;
        esp -= 4; wr32(gp(g, esp), t48);
        /* 869104 push esi */
        const uint32_t t49 = esi;
        esp -= 4; wr32(gp(g, esp), t49);
        /* 869105 push ecx */
        const uint32_t t50 = ecx;
        esp -= 4; wr32(gp(g, esp), t50);
        /* 869106 mov ecx, dword ptr [edx + 0xe4] */
        ecx = rd32((gp(g, edx) + 0xe4));
        /* 86910c call ecx */
        const uint32_t t51 = ecx;
        CALLI(t51, 0x86910eu, 0, 0);
        /* 86910e pop edi */
        const uint32_t t52 = rd32(gp(g, esp));
        esp += 4;
        edi = t52;
        /* 86910f pop ebx */
        const uint32_t t53 = rd32(gp(g, esp));
        esp += 4;
        ebx = t53;
        /* 869110 pop esi */
        const uint32_t t54 = rd32(gp(g, esp));
        esp += 4;
        esi = t54;
        /* 869111 ret 0x8 */
        esp += 4 + 0x8;
        goto out;
        L_869191: COVX(0x869191);
        /* 869191 mov ecx, dword ptr [ecx + 0x38] */
        ecx = rd32((gp(g, ecx) + 0x38));
        /* 869194 mov edx, dword ptr [ecx] */
        edx = rd32(gp(g, ecx));
        /* 869196 push eax */
        const uint32_t t55 = eax;
        esp -= 4; wr32(gp(g, esp), t55);
        /* 869197 mov eax, dword ptr [edx + 0xe4] */
        eax = rd32((gp(g, edx) + 0xe4));
        /* 86919d push esi */
        const uint32_t t56 = esi;
        esp -= 4; wr32(gp(g, esp), t56);
        /* 86919e push ecx */
        const uint32_t t57 = ecx;
        esp -= 4; wr32(gp(g, esp), t57);
        /* 86919f call eax */
        const uint32_t t58 = eax;
        CALLI(t58, 0x8691a1u, 0, 0);
        /* 8691a1 pop edi */
        const uint32_t t59 = rd32(gp(g, esp));
        esp += 4;
        edi = t59;
        /* 8691a2 pop ebx */
        const uint32_t t60 = rd32(gp(g, esp));
        esp += 4;
        ebx = t60;
        /* 8691a3 pop esi */
        const uint32_t t61 = rd32(gp(g, esp));
        esp += 4;
        esi = t61;
        /* 8691a4 ret 0x8 */
        esp += 4 + 0x8;
        goto out;
        L_8691d7: COVX(0x8691d7);
        /* 8691d7 mov edi, dword ptr [0x174c204] */
        edi = rd32(g + (uint32_t)(0x174c204u));
        /* 8691dd mov eax, dword ptr [edi + 8*eax + 0x4] */
        eax = rd32(g + (uint32_t)(edi + 8*eax + 0x4u));
        /* 8691e1 mov ecx, dword ptr [ecx + 0x38] */
        ecx = rd32((gp(g, ecx) + 0x38));
        /* 8691e4 mov edx, dword ptr [ecx] */
        edx = rd32(gp(g, ecx));
        /* 8691e6 push eax */
        const uint32_t t62 = eax;
        esp -= 4; wr32(gp(g, esp), t62);
        /* 8691e7 push esi */
        const uint32_t t63 = esi;
        esp -= 4; wr32(gp(g, esp), t63);
        /* 8691e8 push ecx */
        const uint32_t t64 = ecx;
        esp -= 4; wr32(gp(g, esp), t64);
        /* 8691e9 mov ecx, dword ptr [edx + 0xe4] */
        ecx = rd32((gp(g, edx) + 0xe4));
        /* 8691ef call ecx */
        const uint32_t t65 = ecx;
        CALLI(t65, 0x8691f1u, 0, 0);
        /* 8691f1 pop edi */
        const uint32_t t66 = rd32(gp(g, esp));
        esp += 4;
        edi = t66;
        /* 8691f2 pop ebx */
        const uint32_t t67 = rd32(gp(g, esp));
        esp += 4;
        ebx = t67;
        /* 8691f3 pop esi */
        const uint32_t t68 = rd32(gp(g, esp));
        esp += 4;
        esi = t68;
        /* 8691f4 ret 0x8 */
        esp += 4 + 0x8;
        goto out;
        L_8691f7: COVX(0x8691f7);
        /* 8691f7 mov edi, dword ptr [ecx + 0x38] */
        edi = rd32((gp(g, ecx) + 0x38));
        /* 8691fa mov edx, dword ptr [edi] */
        edx = rd32(gp(g, edi));
        /* 8691fc mov ecx, eax */
        ecx = eax;
        /* 8691fe and cl, 0x8 */
        const uint32_t t69 = (uint32_t)(((ecx >> 0) & 0xFFu) & 0x8u);
        ecx = (ecx & ~(0xFFu << 0)) | (((t69) & 0xFFu) << 0);
        /* 869201 xor bl, bl */
        ebx = (ebx & ~(0xFFu << 0)) | (((0u) & 0xFFu) << 0);
        /* 869203 cmp bl, cl */
        const uint32_t t70 = ((ebx >> 0) & 0xFFu);
        const uint32_t t71 = ((ecx >> 0) & 0xFFu);
        /* 869205 mov ebx, eax */
        ebx = eax;
        /* 869207 sbb ecx, ecx */
        const uint32_t t72 = (uint32_t)(0u - (uint32_t)((uint8_t)t70 < (uint8_t)t71));
        ecx = t72;
        /* 869209 xor dl, dl */
        edx = (edx & ~(0xFFu << 0)) | (((0u) & 0xFFu) << 0);
        /* 86920b and ecx, 0x8 */
        const uint32_t t73 = (uint32_t)(ecx & 0x8u);
        ecx = t73;
        /* 86920e and bl, 0x4 */
        const uint32_t t74 = (uint32_t)(((ebx >> 0) & 0xFFu) & 0x4u);
        ebx = (ebx & ~(0xFFu << 0)) | (((t74) & 0xFFu) << 0);
        /* 869211 cmp dl, bl */
        const uint32_t t75 = ((edx >> 0) & 0xFFu);
        const uint32_t t76 = ((ebx >> 0) & 0xFFu);
        /* 869213 sbb edx, edx */
        const uint32_t t77 = (uint32_t)(0u - (uint32_t)((uint8_t)t75 < (uint8_t)t76));
        edx = t77;
        /* 869215 and edx, 0x4 */
        const uint32_t t78 = (uint32_t)(edx & 0x4u);
        edx = t78;
        /* 869218 or ecx, edx */
        const uint32_t t79 = (uint32_t)(ecx | edx);
        ecx = t79;
        /* 86921a mov edx, eax */
        edx = eax;
        /* 86921c and dl, 0x2 */
        const uint32_t t80 = (uint32_t)(((edx >> 0) & 0xFFu) & 0x2u);
        edx = (edx & ~(0xFFu << 0)) | (((t80) & 0xFFu) << 0);
        /* 86921f xor bl, bl */
        ebx = (ebx & ~(0xFFu << 0)) | (((0u) & 0xFFu) << 0);
        /* 869221 cmp bl, dl */
        const uint32_t t81 = ((ebx >> 0) & 0xFFu);
        const uint32_t t82 = ((edx >> 0) & 0xFFu);
        /* 869223 sbb edx, edx */
        const uint32_t t83 = (uint32_t)(0u - (uint32_t)((uint8_t)t81 < (uint8_t)t82));
        edx = t83;
        /* 869225 and edx, 0x2 */
        const uint32_t t84 = (uint32_t)(edx & 0x2u);
        edx = t84;
        /* 869228 and al, 0x1 */
        const uint32_t t85 = (uint32_t)(((eax >> 0) & 0xFFu) & 0x1u);
        eax = (eax & ~(0xFFu << 0)) | (((t85) & 0xFFu) << 0);
        /* 86922a or ecx, edx */
        const uint32_t t86 = (uint32_t)(ecx | edx);
        ecx = t86;
        /* 86922c xor dl, dl */
        edx = (edx & ~(0xFFu << 0)) | (((0u) & 0xFFu) << 0);
        /* 86922e cmp dl, al */
        const uint32_t t87 = ((edx >> 0) & 0xFFu);
        const uint32_t t88 = ((eax >> 0) & 0xFFu);
        /* 869230 sbb eax, eax */
        const uint32_t t89 = (uint32_t)(0u - (uint32_t)((uint8_t)t87 < (uint8_t)t88));
        eax = t89;
        /* 869232 neg eax */
        const uint32_t t90 = (uint32_t)(0u - eax);
        eax = t90;
        /* 869234 or ecx, eax */
        const uint32_t t91 = (uint32_t)(ecx | eax);
        ecx = t91;
        /* 869236 push ecx */
        const uint32_t t92 = ecx;
        esp -= 4; wr32(gp(g, esp), t92);
        /* 869237 mov ecx, dword ptr [edi] */
        ecx = rd32(gp(g, edi));
        /* 869239 mov edx, dword ptr [ecx + 0xe4] */
        edx = rd32((gp(g, ecx) + 0xe4));
        /* 86923f push esi */
        const uint32_t t93 = esi;
        esp -= 4; wr32(gp(g, esp), t93);
        /* 869240 push edi */
        const uint32_t t94 = edi;
        esp -= 4; wr32(gp(g, esp), t94);
        /* 869241 call edx */
        const uint32_t t95 = edx;
        CALLI(t95, 0x869243u, 0, 0);
        /* 869243 pop edi */
        const uint32_t t96 = rd32(gp(g, esp));
        esp += 4;
        edi = t96;
        /* 869244 pop ebx */
        const uint32_t t97 = rd32(gp(g, esp));
        esp += 4;
        ebx = t97;
        fl_z = t91 == 0; fl_s = ((int32_t)t91 < 0);
        goto L_869245;
        L_8691a7: COVX(0x8691a7);
        /* 8691a7 mov dword ptr [esp + 0x14], eax */
        wr32((gp(g, esp) + 0x14), eax);
        /* 8691ab fild dword ptr [esp + 0x14] */
        const double t98 = (double)(int32_t)rd32((gp(g, esp) + 0x14));
        /* 8691af test eax, eax */
        const uint32_t t99 = (eax & eax);
        /* 8691b1 jge 0x8691b9 */
        if (!((int32_t)t99 < 0)) {
        { const double n0_ = t98; x[0] = n0_; }
        fl_z = t99 == 0; fl_s = ((int32_t)t99 < 0);
        goto L_8691b9;
        }
        { const double n0_ = t98; x[0] = n0_; }
        fl_z = t99 == 0; fl_s = ((int32_t)t99 < 0);
        goto L_8691b3;
        L_8690a9: COVX(0x8690a9);
        /* 8690a9 mov dword ptr [ecx + 4*edx + 0x300], eax */
        wr32(g + (uint32_t)(ecx + 4*edx + 0x300u), eax);
        goto L_8690b0;
        L_8691b9: COVX(0x8691b9);
        /* 8691b9 mov ecx, dword ptr [ecx + 0x38] */
        ecx = rd32((gp(g, ecx) + 0x38));
        /* 8691bc fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)x[0]);
        /* 8691c0 mov eax, dword ptr [esp + 0x14] */
        eax = rd32((gp(g, esp) + 0x14));
        /* 8691c4 mov edx, dword ptr [ecx] */
        edx = rd32(gp(g, ecx));
        /* 8691c6 push eax */
        const uint32_t t100 = eax;
        esp -= 4; wr32(gp(g, esp), t100);
        /* 8691c7 push esi */
        const uint32_t t101 = esi;
        esp -= 4; wr32(gp(g, esp), t101);
        /* 8691c8 push ecx */
        const uint32_t t102 = ecx;
        esp -= 4; wr32(gp(g, esp), t102);
        /* 8691c9 mov ecx, dword ptr [edx + 0xe4] */
        ecx = rd32((gp(g, edx) + 0xe4));
        /* 8691cf call ecx */
        const uint32_t t103 = ecx;
        CALLI(t103, 0x8691d1u, 0, 0);
        /* 8691d1 pop edi */
        const uint32_t t104 = rd32(gp(g, esp));
        esp += 4;
        edi = t104;
        /* 8691d2 pop ebx */
        const uint32_t t105 = rd32(gp(g, esp));
        esp += 4;
        ebx = t105;
        /* 8691d3 pop esi */
        const uint32_t t106 = rd32(gp(g, esp));
        esp += 4;
        esi = t106;
        /* 8691d4 ret 0x8 */
        esp += 4 + 0x8;
        goto out;
        L_8691b3: COVX(0x8691b3);
        /* 8691b3 fadd dword ptr [0x904df8] */
        const double t107 = R(x[0] + (double)ldf(g + (uint32_t)(0x904df8u)));
        { const double n0_ = t107; x[0] = n0_; }
        goto L_8691b9;
    
out:
    X86C_EPILOGUE
}
#undef D3_X87
#undef D3_W
static void *nat_869070(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory; const uint32_t SELF = 0x869070U; MARK(SELF);
    if (pc24(s)) body_869070(s, g, SELF, 1); else body_869070(s, g, SELF, 0);
    return memory;
}
void *d3w_869070(void *state, uint32_t pc, void *memory) {
    const int m_ = sa2v_ne_d3dw;
    if (__builtin_expect(!m_ || pc != 0x869070U, 1)) return tsx_869070(state, pc, memory);   /* key off: one load, a test, a tail branch */
    D3_COUNT(2);
    if (m_ & 2) return d3_verify((u8 *)state, pc, (u8 *)memory, nat_869070, d3t_869070);
    return nat_869070(state, pc, memory);
}
void sa2v_d3dw_dump(void (*out)(const char *)) {
    if (!sa2v_ne_d3dw && !d3_ver) return;
    char b[260];
    snprintf(b, sizeof b, "NE d3dw mode %d calls 866e30 %u 866e80 %u 869070 %u verified %u mismatches %u fields 0x%x first %d+0x%x skipped %u desync %u",
             sa2v_ne_d3dw, (unsigned)d3_n[0], (unsigned)d3_n[1], (unsigned)d3_n[2], (unsigned)d3_ver, (unsigned)d3_mism, (unsigned)d3_mfield,
             d3_first == 0xFFFFFFFFu ? -1 : (int)d3_first, (unsigned)d3_first_d, (unsigned)d3_skip, (unsigned)d3_desync);
    out(b);
}
#if !defined(__arm__)
static void d3_out(const char *l) { printf("%s\n", l); fflush(stdout); }
static void d3_host_dump(void) { sa2v_d3dw_dump(d3_out); }
__attribute__((constructor)) static void d3dw_env(void) { const char *e = getenv("SA2V_NE_D3DW"); if (e) sa2v_ne_d3dw = atoi(e); }
__attribute__((destructor)) static void d3dw_stats(void) { sa2v_d3dw_dump(d3_out); }
#endif
