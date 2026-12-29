/* sa2v_drawwrap.c: exact natives of the per-draw model wrappers and the draw-call glue (drawwrap helper, 2026-10-30, branch
 * drawwrap from rc25 da88f96; generator tools/drawwrap/gen.sh).
 *
 * Why (host tree probe, objdraw logs build/od/logs/f18.log / f25.log / f13.log in the sa2v-od worktree, display pass 0x4704B0,
 * chunkdraw=142215): every model draw goes through
 *   (b) 0x716520 (object model draw: scale [esi+14h], identity-ish matrix, 0x426E40) -> 0x42E6C0 (draw wrapper: 0x42F640 cull,
 *       0x42D340 chunk set-up, native 0x42D500, 0x421320 the map lookup of the draw key) ; 0x42D340 also from 0x42E660 / 0x6E8970
 *   (c) 0x41C070 (GX_End: the pending primitive count -> wrapper +54h) -> 0x867D60 (the wrapper's DrawPrimitive: device
 *       +15Ch / +14Ch / +190h)
 * host self us per frame (b) 105 / 65 / 13, (c) 94 / 53 / 21 on Dry Lagoon / Death Chamber / City Escape.
 *
 * What: the six functions translated by x86c (tools/x87sem/x86c; setb/setae added 2026-10-30 for 0x42134C), every guest load
 * and store in the guest's order, every path. None keeps an x87 value across a call, so the lean register wrapper (as
 * sa2v_objdraw.c) plus the status word for 0x42E6C0's FCOMP/FNSTSW and the PC24 bit for 0x716520's one FMUL. Calls inside the
 * set are C calls of the natives (nh_*; 0x41C070's indirect call when its target is 0x867D60); every other callee is called as
 * the translated code calls it (direct sub_X, or __remill_function_call for the device methods). Not reproduced (dead after the
 * return, as in the other x86c natives): the integer flags. Entries: sub_716520 / sub_42e6c0 / sub_42d340 / sub_421320 (here,
 * the translated bodies linked renamed tsx_*) and 0x41C070 through sa2v_partnat.c's sub_41c070 (sa2v_dw_41c070).
 *
 * Key: run.cfg draw_wrap= (host env SA2V_DRAW_WRAP), default 0 = the translated code (one load and a branch per entry). 1 = the
 * natives. 2 = verify (hardware and host), exact without running any callee twice (0x42D500 and the device methods draw):
 *   phase 1: the native runs with the REAL callees; every call that leaves the set is recorded (callee, registers + status /
 *            control word, the guest stack window and the globals the set writes, before and after the call);
 *   phase 2: the state block, the stack window and those globals are put back, and a copy of the TRANSLATED code (dwt_*, linked
 *            with its callees renamed: inside the set dwt_*, outside dwc_* / __remill_function_dwic) runs; each call leaving
 *            the set is checked against the record (same callee, same registers / status word / live stack / globals) and its
 *            recorded effect (state block, stack window, globals) is applied instead of calling it;
 *   then registers, status word, stack window and globals are compared. The game continues with the translated result (the
 *   native's on a mismatch). An entry whose native run called the map insert 0x421D40 (heap) is not replayed: "skipped (insert)".
 * DRAWWRAP line: entries, verified, mismatches (field mask, first field + detail), skipped, desync. Live A/B (ab_live):
 * draw_wrap 0/1. */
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
static inline void wr32(u8 *p, uint32_t v) { *(u32u *)p = v; }
static inline __attribute__((always_inline)) u8 *gp(u8 *g, uint32_t r) { return g + r; }
static inline uint32_t rd16z(const u8 *p) { uint16_t v; memcpy(&v, p, 2); return v; }
static inline void wr16(u8 *p, uint32_t v) { const uint16_t w = (uint16_t)v; memcpy(p, &w, 2); }
static inline float ldf(const u8 *p) { return *(const f32a *)p; }
/* a float store from the x87: a register never holds a signalling NaN (FLD quiets it), so a stored NaN is quiet even when the
 * compiler folds a load-store copy into a plain move (as sa2v_native_player.c) */
static inline void stf(u8 *p, float v) {
    uint32_t u; memcpy(&u, &v, 4);
    if ((u & 0x7F800000u) == 0x7F800000u && (u & 0x007FFFFFu)) u |= 0x00400000u;
    wr32(p, u);
}
static inline int par8(uint32_t v) { v ^= v >> 4; return (int)((0x6996u >> (v & 0xFu)) & 1u); }
/* FCOM/FUCOM condition codes as FNSTSW leaves them in AX (C0 0100h, C2 0400h, C3 4000h) */
static inline unsigned cmpcc(double a, double b) {
    if (__builtin_isunordered(a, b)) return 0x4500u;
    return a < b ? 0x0100u : a > b ? 0u : 0x4000u;
}
extern volatile uint32_t sa2v_cur_fn;
#define MARK(va) (sa2v_cur_fn = (va))
static inline int pc24(const u8 *s) { uint16_t cw; memcpy(&cw, s + N_CW, 2); return (cw & 0x300u) == 0; }
/* PC24 rounding (one site: 0x716540's FMULP of two floats). Host: the checked rounding of the host harness's objects
 * (sa2v_native_player.c r24); Vita: the plain float conversion of the lean objects (SA2V_PC24_CHECK=fast). Inside float's
 * normal range both are the same float conversion. */
#if defined(__arm__)
#define R(x) (p24 ? (double)(float)(x) : (x))
#else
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
#endif
void *__remill_function_call(void *, uint32_t, void *);

#ifndef COVX
#define COVX(a)                 /* a coverage hook for the difftest (empty in the game) */
#endif
/* Remill's x87 status flags (FPUStatusFlags, 32 bytes before the CW; as sa2v_native_player.c): FCOM's C0/C2/C3 */
#define N_SWF (N_CW - 32)
/* lean wrapper: the eight registers; the status word only in the bodies with FNSTSW (DW_SW 1: written back at calls and
 * the end); no x87 register is live across a call or at entry / exit in any of the six (gen.sh refuses x[] code) */
#define X86C_PROLOGUE \
    uint32_t eax = rd32(s + N_EAX), ecx = rd32(s + N_ECX), edx = rd32(s + N_EDX), ebx = rd32(s + N_EBX); \
    uint32_t ebp = rd32(s + N_EBP), esi = rd32(s + N_ESI), edi = rd32(s + N_EDI), esp = rd32(s + N_ESP); \
    uint32_t swbase = 0; unsigned top0 = 0; uint32_t ax_sw = 0; (void)ax_sw; (void)top0; \
    if (DW_SW) { uint16_t sw0_; memcpy(&sw0_, s + N_SW, 2); top0 = ((unsigned)sw0_ >> 11) & 7u; swbase = sw0_ & ~0x3800u; } \
    int fl_z = 0, fl_s = 0; (void)fl_z; (void)fl_s; (void)p24; (void)SELF; \
    const uint32_t fsbase = rd32(s + N_FSB); (void)fsbase;
#define DW_SW_OUT() do { if (DW_SW) { const uint16_t sw_ = (uint16_t)(swbase | (top0 << 11)); memcpy(s + N_SW, &sw_, 2); } } while (0)
#define DW_SW_IN() do { if (DW_SW) { uint16_t sw_; memcpy(&sw_, s + N_SW, 2); swbase = sw_ & ~0x3800u; } } while (0)
#define X86C_EPILOGUE \
    wr32(s + N_EAX, eax); wr32(s + N_ECX, ecx); wr32(s + N_EDX, edx); wr32(s + N_EBX, ebx); \
    wr32(s + N_EBP, ebp); wr32(s + N_ESI, esi); wr32(s + N_EDI, edi); wr32(s + N_ESP, esp); DW_SW_OUT();
/* FCOMP + FNSTSW as the translated code does them (sa2v_native_player.c X86C_FNSTSW): C0/C2/C3 into the state's flags; the
 * image (B/ES/SF of the status word, C1 and the exception flags as the state holds them, TOP) is also the new status word */
#define X86C_FNSTSW(fcc, d) ({ \
        u8 *f_ = s + N_SWF; const unsigned c_ = (fcc); \
        f_[1] = (u8)((c_ >> 8) & 1u); f_[5] = (u8)((c_ >> 10) & 1u); f_[7] = (u8)((c_ >> 14) & 1u); \
        const uint32_t i_ = (swbase & 0x80C0u) | c_ | (f_[3] & 1u) << 9 | (f_[9] & 1u) << 5 | (f_[11] & 1u) << 4 | \
            (f_[13] & 1u) << 3 | (f_[15] & 1u) << 2 | (f_[17] & 1u) << 1 | (f_[19] & 1u); \
        swbase = i_; i_ | (((top0 - (d)) & 7u) << 11); })

int sa2v_draw_wrap;   /* run.cfg draw_wrap= (main.c) / host env SA2V_DRAW_WRAP: 1 = natives, 2 = verify */

/* ---- verify (draw_wrap=2) ---------------------------------------------------------------------------------------------- */
enum { DW_SB = 4096, DW_WLO = 0x400, DW_WHI = 0x40, DW_WN = DW_WLO + DW_WHI, DW_MAXREC = 96, DW_MAXLV = 4, DW_GMAX = 0x200 };
/* the globals the set writes (0x42E6C0 [1A55844h]; 0x42D340 174F604h..174F63Ch, 19346DCh, 1A55838h / 1A5583Ch, the two
 * 16-dword matrix copies 1AF1160h / 1AF14E0h, the flag word 25F02D8h; 0x41C070 the pending primitive 1933EFCh..1933F14h) */
static const uint32_t dw_gl[][2] = {
    {0x174f604u, 0x3cu}, {0x19346dcu, 4u}, {0x1a55838u, 0x10u}, {0x1af1160u, 0x40u}, {0x1af14e0u, 0x40u},
    {0x25f02d8u, 4u}, {0x1933efcu, 0x1cu},
};
typedef struct { uint32_t a, n; } dw_slot;
typedef struct {   /* one verify level (nested when a callee of the set re-enters it, e.g. 0x42D500 -> 0x41C070) */
    uint32_t e;                    /* ESP at entry: the window is [e - DW_WLO, e + DW_WHI) */
    dw_slot dyn[2]; unsigned ndyn; /* object fields the entry writes: 0x716520 [esi+14h]; 0x421320 [edi..+0Ch]; 0x41C070 [w+60h..+68h] */
    unsigned gn;                   /* bytes of globals + object fields */
    int base, cur;                 /* this level's records: [base, top) ; replay cursor */
    int bad, skip;
} dw_lv;
typedef struct {
    uint32_t va, esp; int noreplay;
    uint32_t r_in[8]; uint16_t sw_in, cw_in;
    u8 w_in[DW_WN], g_in[DW_GMAX];
    u8 s_out[DW_SB], w_out[DW_WN], g_out[DW_GMAX];
} dw_rec;
static dw_rec *dw_r;          /* DW_MAXREC records (allocated at the first verify) */
static u8 *dw_snap;           /* per level: entry state / window / globals, phase-1 result state / window / globals */
enum { DW_SNAP = 2 * (DW_SB + DW_WN + DW_GMAX) };
static dw_lv dw_l[DW_MAXLV];
static int dw_nlv, dw_top;    /* active levels; next free record */
static int dw_rec_on;         /* phase 1 of the innermost level: record the calls leaving the set */
static int dw_replay;         /* phase 2 of the innermost level: dwc_* / __remill_function_dwic replay */
static uint32_t dw_n, dw_ver, dw_mism, dw_skip, dw_skip_ins, dw_skip_ovf, dw_skip_nest, dw_desync, dw_mfield, dw_first = 0xFFFFFFFFu, dw_first_d;
static const unsigned dw_F[8] = {N_EAX, N_ECX, N_EDX, N_EBX, N_EBP, N_ESI, N_EDI, N_ESP};

static void dw_gget(const dw_lv *L, const u8 *g, u8 *b) {
    unsigned k = 0;
    for (unsigned i = 0; i < sizeof dw_gl / sizeof dw_gl[0]; i++) { memcpy(b + k, g + dw_gl[i][0], dw_gl[i][1]); k += dw_gl[i][1]; }
    for (unsigned i = 0; i < L->ndyn; i++) { memcpy(b + k, g + L->dyn[i].a, L->dyn[i].n); k += L->dyn[i].n; }
}
static void dw_gput(const dw_lv *L, u8 *g, const u8 *b) {
    unsigned k = 0;
    for (unsigned i = 0; i < sizeof dw_gl / sizeof dw_gl[0]; i++) { memcpy(g + dw_gl[i][0], b + k, dw_gl[i][1]); k += dw_gl[i][1]; }
    for (unsigned i = 0; i < L->ndyn; i++) { memcpy(g + L->dyn[i].a, b + k, L->dyn[i].n); k += L->dyn[i].n; }
}
static void dw_bad(dw_lv *L, unsigned field, uint32_t detail) {
    if (!L->bad && dw_first == 0xFFFFFFFFu) { dw_first = field; dw_first_d = detail; }
    L->bad = 1; dw_mfield |= 1u << field;
}
static unsigned dw_diff(const u8 *a, const u8 *b, unsigned n) { unsigned k = 0; while (k < n && a[k] == b[k]) k++; return k; }
/* the callees whose effect cannot be replayed exactly by a later run (0x421D40 the map insert: it allocates and links a
 * node, and the second run would find it; 0x7A7E65 the CRT's invalid-parameter handler): a level that recorded one is not
 * run a second time. 0x423490 (the iterator decrement) only reads the tree and writes the caller's iterator (in the stack
 * window): replayed. */
static int dw_noreplay(uint32_t va) { return va == 0x421d40u || va == 0x7a7e65u; }

/* phase 1: a call leaving the set (called with the state already holding the call's registers and ESP) */
static int dw_rec_pre(u8 *s, u8 *g, uint32_t va) {
    dw_lv *L = &dw_l[dw_nlv - 1];
    if (dw_top >= DW_MAXREC) { L->skip = 2; return -1; }
    dw_rec *r = &dw_r[dw_top++];
    r->va = va; r->esp = rd32(s + N_ESP); r->noreplay = dw_noreplay(va);
    if (r->noreplay && !L->skip) L->skip = 1;
    for (int i = 0; i < 8; i++) r->r_in[i] = rd32(s + dw_F[i]);
    memcpy(&r->sw_in, s + N_SW, 2); memcpy(&r->cw_in, s + N_CW, 2);
    memcpy(r->w_in, g + L->e - DW_WLO, DW_WN); dw_gget(L, g, r->g_in);
    return (int)(r - dw_r);
}
static void dw_rec_post(int k, u8 *s, u8 *g) {
    if (k < 0) return;
    dw_lv *L = &dw_l[dw_nlv - 1]; dw_rec *r = &dw_r[k];
    memcpy(r->s_out, s, DW_SB); memcpy(r->w_out, g + L->e - DW_WLO, DW_WN); dw_gget(L, g, r->g_out);
}
/* phase 2: the translated copy's call leaving the set: check it against the next record, apply its effect */
static void *dw_replay_call(u8 *s, u8 *g, uint32_t va) {
    dw_lv *L = &dw_l[dw_nlv - 1];
    if (L->cur >= dw_top || dw_r[L->cur].va != va) {   /* a different callee: the runs diverged; `ret` and stop replaying */
        dw_bad(L, 8, va); dw_desync++;
        wr32(s + N_ESP, rd32(s + N_ESP) + 4u); L->cur = dw_top + 1;
        return g;
    }
    dw_rec *r = &dw_r[L->cur++];
    for (int i = 0; i < 8; i++) if (rd32(s + dw_F[i]) != r->r_in[i]) {
        dw_bad(L, 4, (uint32_t)i | (va << 8));
#if !defined(__arm__)
        static int shown;
        if (shown++ < 8) { printf("DWVERIFY call %06x e %08x reg %d translated %08x native %08x\n", (unsigned)va, (unsigned)L->e, i, (unsigned)rd32(s + dw_F[i]), (unsigned)r->r_in[i]); fflush(stdout); }
#endif
        break;
    }
    if (memcmp(s + N_SW, &r->sw_in, 2) || memcmp(s + N_CW, &r->cw_in, 2)) dw_bad(L, 5, va);
    const uint32_t lo = L->e - DW_WLO, live = r->esp - lo;   /* the live stack: [ESP at the call, e + DW_WHI) */
    if (live <= DW_WN && memcmp(g + r->esp, r->w_in + live, DW_WN - live)) dw_bad(L, 6, live + dw_diff(g + r->esp, r->w_in + live, DW_WN - live));
    { u8 gb[DW_GMAX]; dw_gget(L, g, gb); if (memcmp(gb, r->g_in, L->gn)) dw_bad(L, 7, dw_diff(gb, r->g_in, L->gn)); }
    memcpy(s, r->s_out, DW_SB); memcpy(g + lo, r->w_out, DW_WN); dw_gput(L, g, r->g_out);
    return g;
}
/* the translated copies' external callees (tools/drawwrap: dwt_* objects link these in place of sub_X) */
static inline void *dw_ext(void *s, uint32_t pc, void *g, uint32_t va, gfn *fn) {
    if (!dw_replay) return fn(s, pc, g);
    return dw_replay_call((u8 *)s, (u8 *)g, va);
}

gfn nh_716520, nh_42e6c0, nh_42d340, nh_421320, nh_41c070, nh_867d60;
gfn dwt_716520, dwt_42e6c0, dwt_42d340, dwt_421320, dwt_41c070, dwt_867d60;
void *__remill_function_dwic(void *s, uint32_t pc, void *g) {   /* the translated copies' indirect calls */
    if (!dw_replay) return __remill_function_call(s, pc, g);
    if (pc == 0x867d60u) return dwt_867d60(s, pc, g);   /* inside the set */
    return dw_replay_call((u8 *)s, (u8 *)g, pc);
}

static void *dw_verify(u8 *s, uint32_t pc, u8 *g, gfn *nat, gfn *tr, uint32_t va) {
    if (dw_replay || dw_nlv >= DW_MAXLV) { dw_skip++; dw_skip_nest++; return nat(s, pc, g); }   /* (no replayed callee re-enters the set; depth cap) */
    if (!dw_r) {
        dw_r = (dw_rec *)malloc(sizeof(dw_rec) * DW_MAXREC); dw_snap = (u8 *)malloc((size_t)DW_SNAP * DW_MAXLV);
        if (!dw_r || !dw_snap) { free(dw_r); free(dw_snap); dw_r = NULL; dw_snap = NULL; dw_skip++; return nat(s, pc, g); }
    }
    const int rec0 = dw_rec_on;
    dw_lv *L = &dw_l[dw_nlv++];
    memset(L, 0, sizeof *L);
    L->e = rd32(s + N_ESP); L->base = L->cur = dw_top;
    if (va == 0x716520u) { L->dyn[L->ndyn].a = rd32(s + N_ESI) + 0x14u; L->dyn[L->ndyn++].n = 4u; }
    if (va == 0x421320u) { L->dyn[L->ndyn].a = rd32(s + N_EDI); L->dyn[L->ndyn++].n = 0xCu; }
    if (va == 0x41c070u) { const uint32_t w = rd32(g + 0x1a557c0u); if (w >= 0x10000u) { L->dyn[L->ndyn].a = w + 0x60u; L->dyn[L->ndyn++].n = 8u; } }
    L->gn = 0; for (unsigned i = 0; i < sizeof dw_gl / sizeof dw_gl[0]; i++) L->gn += dw_gl[i][1];
    for (unsigned i = 0; i < L->ndyn; i++) L->gn += L->dyn[i].n;
    u8 *S0 = dw_snap + (size_t)DW_SNAP * (dw_nlv - 1), *W0 = S0 + DW_SB, *G0 = W0 + DW_WN;
    u8 *S1 = G0 + DW_GMAX, *W1 = S1 + DW_SB, *G1 = W1 + DW_WN;
    const uint32_t lo = L->e - DW_WLO;
    memcpy(S0, s, DW_SB); memcpy(W0, g + lo, DW_WN); dw_gget(L, g, G0);
    /* phase 1: the native, real callees, recorded */
    dw_rec_on = 1;
    nat(s, pc, g);
    dw_rec_on = 0;
    if (L->skip) { dw_skip++; if (L->skip == 1) dw_skip_ins++; else dw_skip_ovf++; goto done; }   /* the native's result stands */
    memcpy(S1, s, DW_SB); memcpy(W1, g + lo, DW_WN); dw_gget(L, g, G1);
    /* phase 2: the translated copy on the entry state, the recorded calls replayed */
    memcpy(s, S0, DW_SB); memcpy(g + lo, W0, DW_WN); dw_gput(L, g, G0);
    dw_replay = 1;
    tr(s, pc, g);
    dw_replay = 0;
    if (L->cur != dw_top) dw_bad(L, 9, (uint32_t)(dw_top - L->cur));
    for (int i = 0; i < 8; i++) if (memcmp(s + dw_F[i], S1 + dw_F[i], 4)) { dw_bad(L, 0, (uint32_t)i); break; }
    if (memcmp(s + N_SW, S1 + N_SW, 2)) dw_bad(L, 1, rd16z(s + N_SW) | rd16z(S1 + N_SW) << 16);
    if (memcmp(g + lo, W1, DW_WN)) dw_bad(L, 2, dw_diff(g + lo, W1, DW_WN));
    { u8 gb[DW_GMAX]; dw_gget(L, g, gb); if (memcmp(gb, G1, L->gn)) dw_bad(L, 3, dw_diff(gb, G1, L->gn)); }
    dw_ver++;
    if (L->bad) {   /* continue with the native's result (its callees really ran) */
        dw_mism++;
        memcpy(s, S1, DW_SB); memcpy(g + lo, W1, DW_WN); dw_gput(L, g, G1);
#if !defined(__arm__)
        static int shown;
        if (shown++ < 8) { printf("DWVERIFY FAIL entry %06x fields 0x%x first %d+0x%x\n", (unsigned)va, (unsigned)dw_mfield, (int)dw_first, (unsigned)dw_first_d); fflush(stdout); }
#endif
    }
done:
    dw_top = L->base; dw_nlv--; dw_rec_on = rec0;
    return g;
}
extern uint32_t sa2v_dw_badattach[4];
void sa2v_drawwrap_dump(void (*out)(const char *)) {
    if (!sa2v_draw_wrap && !dw_ver) return;
    char b[240];
    if (sa2v_dw_badattach[0]) {
        snprintf(b, sizeof b, "DRAWWRAP BADATTACH 0x42E6C0 draws skipped: %u (last EAX %#x from %#x, flags word %#x)", sa2v_dw_badattach[0], sa2v_dw_badattach[1], sa2v_dw_badattach[2], sa2v_dw_badattach[3]);
        out(b);
    }
    snprintf(b, sizeof b, "DRAWWRAP mode %d calls %u verify %u mism %u fields 0x%x first %d+0x%x skipped %u (insert %u full %u depth %u) desync %u",
             sa2v_draw_wrap, (unsigned)dw_n, (unsigned)dw_ver, (unsigned)dw_mism, (unsigned)dw_mfield,
             dw_first == 0xFFFFFFFFu ? -1 : (int)dw_first, (unsigned)dw_first_d, (unsigned)dw_skip, (unsigned)dw_skip_ins, (unsigned)dw_skip_ovf, (unsigned)dw_skip_nest, (unsigned)dw_desync);
    out(b);
}
#if !defined(__arm__)
static void dw_out(const char *l) { printf("%s\n", l); fflush(stdout); }
__attribute__((constructor)) static void drawwrap_env(void) { const char *e = getenv("SA2V_DRAW_WRAP"); if (e) sa2v_draw_wrap = atoi(e); }
__attribute__((destructor)) static void drawwrap_stats(void) { sa2v_drawwrap_dump(dw_out); }
#define DW_COUNT() do { dw_n++; if (dw_n % 65536u == 0) sa2v_drawwrap_dump(dw_out); } while (0)
#else
#define DW_COUNT() (dw_n++)
#endif

/* calls: inside the set (CALLN: the native directly) / leaving it (CALL, CALLI: as the translated code, recorded in verify) */
#define DW_OUT_(ret_) \
        wr32(g + esp - 4, (ret_)); \
        wr32(s + N_EAX, eax); wr32(s + N_ECX, ecx); wr32(s + N_EDX, edx); wr32(s + N_EBX, ebx); \
        wr32(s + N_EBP, ebp); wr32(s + N_ESI, esi); wr32(s + N_EDI, edi); wr32(s + N_ESP, esp - 4); DW_SW_OUT();
#define DW_IN_() \
        MARK(SELF); \
        eax = rd32(s + N_EAX); ecx = rd32(s + N_ECX); edx = rd32(s + N_EDX); ebx = rd32(s + N_EBX); \
        ebp = rd32(s + N_EBP); esi = rd32(s + N_ESI); edi = rd32(s + N_EDI); esp = rd32(s + N_ESP); DW_SW_IN();
#define DW_EXT_(call, va_) do { \
        if (__builtin_expect(dw_rec_on, 0)) { const int k_ = dw_rec_pre(s, g, (va_)); call; dw_rec_post(k_, s, g); } else { call; } \
    } while (0)
#define CALLN(fn, va, ret, d0, d1) do { _Static_assert((d0) == 0 && (d1) == 0, "x87 call"); DW_OUT_(ret) fn(s, (va), g); DW_IN_() } while (0)
#if defined(__arm__)
#define MTXD_NEED_R24
#endif
#include "sa2v_mtxdirect.h"   /* run.cfg mtx_direct= bit 1: 0x426E40 at 0x716580 / 0x42D4B5 / 0x42D4C6 as a direct call (not while draw_wrap=2 records the callees) */
#define CALL(fn, va, ret, d0, d1) do { MTXD_HOOK(1, va, ret, d0, d1, !dw_rec_on) _Static_assert((d0) == 0 && (d1) == 0, "x87 call"); DW_OUT_(ret) DW_EXT_(fn(s, (va), g), (va)); DW_IN_() MTXD_POST(1) } while (0)
#define CALLI(tv, ret, d0, d1) do { _Static_assert((d0) == 0 && (d1) == 0, "x87 call"); const uint32_t tgt_ = (tv); \
        DW_OUT_(ret) \
        if (tgt_ == 0x867d60u) nh_867d60(s, tgt_, g); else DW_EXT_(SA2V_PD_CALL(s, tgt_, g), tgt_); \
        DW_IN_() } while (0)

/* the entries */
/* mdl_fast (sa2v_bfly.c): 0x716520 decided and entered at 0x42D340 directly; weak here so builds without that file link */
__attribute__((weak)) int sa2v_mdl_fast;
__attribute__((weak)) int (*sa2v_mdl_fast_hook)(u8 *, u8 *, gfn *);
#define DW_FAST_716520 if (__builtin_expect(sa2v_mdl_fast != 0, 0) && sa2v_mdl_fast_hook && !sa2v_objd_dwhook_p && sa2v_mdl_fast_hook((u8 *)state, (u8 *)memory, nh_716520)) return memory;
__attribute__((weak)) int sa2v_rv2f_gap;   /* rv2d (sa2v_bfly.c, rv2f_gap bit 4): a decided 0x42E6C0 call served whole */
__attribute__((weak)) int (*sa2v_rv2d_hook)(u8 *, u8 *, gfn *);
#define DW_FAST_42e6c0 if (__builtin_expect((sa2v_rv2f_gap & 4) != 0, 0) && sa2v_rv2d_hook && !sa2v_objd_dwhook_p && sa2v_rv2d_hook((u8 *)state, (u8 *)memory, nh_42e6c0)) return memory;
#define DW_FAST_42d340
#define DW_FAST_421320
extern void (*sa2v_objd_dwhook_p)(uint32_t, void *, void *);   /* sa2v_objd.c: non-null while an objd verify capture is armed */
gfn tsx_716520, tsx_42e6c0, tsx_42d340, tsx_421320, tsx_41c070;   /* the translated bodies, renamed (tsx_41c070: sa2v_partnat.c's) */
#define DW_ENTRY(x, tsx_) \
    void *sub_##x(void *state, uint32_t pc, void *memory) { \
        if (__builtin_expect(sa2v_objd_dwhook_p != 0, 0)) sa2v_objd_dwhook_p(0x##x##u, state, memory);   /* objd=2 verify capture (sa2v_objd.c) */ \
        const int m_ = sa2v_draw_wrap; \
        if (!m_) return tsx_(state, pc, memory);   /* key off: one load, a test, a tail branch */ \
        if (__builtin_expect(pc != 0x##x##u, 0)) return dw_replay ? dwt_##x(state, pc, memory) : tsx_(state, pc, memory); \
        DW_COUNT(); \
        if (m_ & 2) return dw_verify((u8 *)state, pc, (u8 *)memory, nh_##x, dwt_##x, 0x##x##u); \
        DW_FAST_##x \
        return nh_##x(state, pc, memory); \
    }
#if !defined(__arm__)
/* host census (env SA2V_DW_CENSUS=1, DWCENSUS lines every 65536 entries): entries of 0x716520 / 0x42E6C0 / 0x42D340 by the
 * caller's return address, and how many reached 0x42D500 (drawn). Nested entries count for the outermost one. */
extern void (*sa2v_chain_prof)(int);
static int dwc_on = -1, dwc_cur = -1, dwc_depth; static uint32_t dwc_ra[512], dwc_fn[512]; static uint64_t dwc_n[512], dwc_dr[512], dwc_tot;
static void dwc_cb(int st) { if (st == 6 && dwc_cur >= 0) dwc_dr[dwc_cur]++; }
static void dwc_dump(void) { for (int i = 0; i < 512; i++) if (dwc_n[i]) fprintf(stderr, "DWCENSUS %06x ra %06x n %llu drawn %llu\n", dwc_fn[i], dwc_ra[i], (unsigned long long)dwc_n[i], (unsigned long long)dwc_dr[i]); fprintf(stderr, "DWCENSUS end %llu\n", (unsigned long long)dwc_tot); }
#define DW_ENTRY_C(x) \
    static void *dwe_##x(void *state, uint32_t pc, void *memory); \
    void *sub_##x(void *state, uint32_t pc, void *memory) { \
        if (dwc_on < 0) { dwc_on = getenv("SA2V_DW_CENSUS") != NULL; if (dwc_on) sa2v_chain_prof = dwc_cb; } \
        if (!dwc_on || pc != 0x##x##u) return dwe_##x(state, pc, memory); \
        int top = dwc_depth++ == 0; \
        if (top) { uint32_t ra = rd32((u8 *)memory + rd32((u8 *)state + N_ESP)); unsigned h = (ra * 2654435761u + 0x##x##u) >> 23; \
            while (dwc_n[h] && (dwc_ra[h] != ra || dwc_fn[h] != 0x##x##u)) h = (h + 1) & 511; dwc_ra[h] = ra; dwc_fn[h] = 0x##x##u; dwc_n[h]++; dwc_cur = (int)h; \
            if (++dwc_tot % 262144u == 0) dwc_dump(); } \
        void *r = dwe_##x(state, pc, memory); dwc_depth--; if (top) dwc_cur = -1; return r; } \
    static void *dwe_##x(void *state, uint32_t pc, void *memory) {
#undef DW_ENTRY
#define DW_ENTRY(x, tsx_) DW_ENTRY_C(x) \
        if (__builtin_expect(sa2v_objd_dwhook_p != 0, 0)) sa2v_objd_dwhook_p(0x##x##u, state, memory); \
        const int m_ = sa2v_draw_wrap; \
        if (!m_) return tsx_(state, pc, memory); \
        if (__builtin_expect(pc != 0x##x##u, 0)) return dw_replay ? dwt_##x(state, pc, memory) : tsx_(state, pc, memory); \
        DW_COUNT(); \
        if (m_ & 2) return dw_verify((u8 *)state, pc, (u8 *)memory, nh_##x, dwt_##x, 0x##x##u); \
        DW_FAST_##x \
        return nh_##x(state, pc, memory); \
    }
#endif
DW_ENTRY(716520, tsx_716520)
DW_ENTRY(42e6c0, tsx_42e6c0)
DW_ENTRY(42d340, tsx_42d340)
DW_ENTRY(421320, tsx_421320)
/* 0x41C070 (called from sa2v_partnat.c's sub_41c070 wrapper) */
void *sa2v_dw_41c070(void *state, uint32_t pc, void *memory) {
    const int m_ = sa2v_draw_wrap;
    if (!m_) return tsx_41c070(state, pc, memory);
    /* a mid-function entry: the translated 0x41C070's jump table goes through the dispatcher, whose table maps the case
     * targets 0x41C0B8 / 0x41C0BC / 0x41C0C5 / 0x41C0CA / 0x41C0DA to sub_41c070 with that pc (the lifted function enters
     * there); the native never jumps, so only translated code arrives here: the verify copy in phase 2, else tsx */
    if (__builtin_expect(pc != 0x41c070u, 0)) return dw_replay ? dwt_41c070(state, pc, memory) : tsx_41c070(state, pc, memory);
    DW_COUNT();
    if (m_ & 2) return dw_verify((u8 *)state, pc, (u8 *)memory, nh_41c070, dwt_41c070, 0x41c070u);
    { extern int sa2v_chao_mesh_gx __attribute__((weak)); extern int sa2v_chaomesh_gx_entry(void *, void *) __attribute__((weak));   /* chao_mesh_gx=1: the direct GX_End (sa2v_chaomesh.c) answers the call */
      extern int sa2v_chaomesh_gx_verify(void *, void *, gfn *) __attribute__((weak));
      if (&sa2v_chao_mesh_gx && sa2v_chao_mesh_gx == 1 && sa2v_chaomesh_gx_entry(state, memory)) return memory;
      if (&sa2v_chao_mesh_gx && sa2v_chao_mesh_gx == 2 && sa2v_chaomesh_gx_verify) { sa2v_chaomesh_gx_verify(state, memory, nh_41c070); return memory; } }
    return nh_41c070(state, pc, memory);
}

/* ==== generated by tools/drawwrap/gen.sh (do not edit below; regenerate) ==== */
gfn sub_426e40, sub_42f640, sub_42d500, sub_426bf0, sub_424350, sub_41b1f0, sub_7a7e65, sub_421d40, sub_423490;
void *dwc_426e40(void *s, uint32_t pc, void *g) { return dw_ext(s, pc, g, 0x426e40u, sub_426e40); }
void *dwc_42f640(void *s, uint32_t pc, void *g) { return dw_ext(s, pc, g, 0x42f640u, sub_42f640); }
void *dwc_42d500(void *s, uint32_t pc, void *g) { return dw_ext(s, pc, g, 0x42d500u, sub_42d500); }
void *dwc_426bf0(void *s, uint32_t pc, void *g) { return dw_ext(s, pc, g, 0x426bf0u, sub_426bf0); }
void *dwc_424350(void *s, uint32_t pc, void *g) { return dw_ext(s, pc, g, 0x424350u, sub_424350); }
void *dwc_41b1f0(void *s, uint32_t pc, void *g) { return dw_ext(s, pc, g, 0x41b1f0u, sub_41b1f0); }
void *dwc_7a7e65(void *s, uint32_t pc, void *g) { return dw_ext(s, pc, g, 0x7a7e65u, sub_7a7e65); }
void *dwc_421d40(void *s, uint32_t pc, void *g) { return dw_ext(s, pc, g, 0x421d40u, sub_421d40); }
void *dwc_423490(void *s, uint32_t pc, void *g) { return dw_ext(s, pc, g, 0x423490u, sub_423490); }

/* guest 0x716520 (x86c) */
#define DW_SW 0
static inline __attribute__((always_inline)) void body_716520(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_716520: COVX(0x716520);
        /* 716520 sub esp, 0x38 */
        const uint32_t t0 = (uint32_t)(esp - 0x38u);
        const uint32_t t1 = esp;
        esp = t0;
        /* 716523 fld dword ptr [esi + 0x14] */
        const double t2 = (double)ldf((gp(g, esi) + 0x14));
        /* 716526 mov eax, dword ptr [0x1a557fc] */
        eax = rd32(g + (uint32_t)(0x1a557fcu));
        /* 71652b fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t2);
        /* 71652f mov edx, eax */
        edx = eax;
        /* 716531 fld dword ptr [esi + 0x14] */
        const double t3 = (double)ldf((gp(g, esi) + 0x14));
        /* 716534 lea ecx, [esp + 0x8] */
        ecx = (uint32_t)(esp + 0x8u);
        /* 716538 fld dword ptr [esp + 0x3c] */
        const double t4 = (double)ldf((gp(g, esp) + 0x3c));
        /* 71653c fld st(0) */
        /* 71653e fmulp st(2), st */
        const double t5 = R(t3 * t4);
        /* 716540 fxch st(1) */
        /* 716542 fstp dword ptr [esi + 0x14] */
        stf((gp(g, esi) + 0x14), (float)t5);
        /* 716545 fst dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t4);
        /* 716549 fld dword ptr [0x8af004] */
        const double t6 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 71654f fst dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t6);
        /* 716553 fst dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t6);
        /* 716557 fst dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t6);
        /* 71655b fst dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t6);
        /* 71655f fst dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t6);
        /* 716563 fst dword ptr [esp + 0x24] */
        stf((gp(g, esp) + 0x24), (float)t6);
        /* 716567 fst dword ptr [esp + 0x28] */
        stf((gp(g, esp) + 0x28), (float)t6);
        /* 71656b fst dword ptr [esp + 0x2c] */
        stf((gp(g, esp) + 0x2c), (float)t6);
        /* 71656f fstp dword ptr [esp + 0x34] */
        stf((gp(g, esp) + 0x34), (float)t6);
        /* 716573 fst dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t4);
        /* 716577 fstp dword ptr [esp + 0x30] */
        stf((gp(g, esp) + 0x30), (float)t4);
        /* 71657b call 0x426e40 */
        CALL(sub_426e40, 0x426e40u, 0x716580u, 0, 0);
        /* 716580 mov eax, esi */
        eax = esi;
        /* 716582 call 0x42e6c0 */
        CALLN(nh_42e6c0, 0x42e6c0u, 0x716587u, 0, 0);
        /* 716587 fld dword ptr [esp + 0x4] */
        const double t7 = (double)ldf((gp(g, esp) + 0x4));
        /* 71658b fstp dword ptr [esi + 0x14] */
        stf((gp(g, esi) + 0x14), (float)t7);
        /* 71658e add esp, 0x38 */
        const uint32_t t8 = (uint32_t)(esp + 0x38u);
        esp = t8;
        /* 716591 ret  */
        esp += 4;
        goto out;
    
out:
    X86C_EPILOGUE
}
#undef DW_SW
static __attribute__((noinline, cold)) void body_716520_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_716520(s, g, SELF, 0); }
#if !defined(__arm__)
void sa2v_nce_census_caller(unsigned kind, uint32_t ret, uint32_t model_attach, uint32_t flags) __attribute__((weak));
#endif
void *nh_716520(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory; const uint32_t SELF = 0x716520U; MARK(SELF);
#if !defined(__arm__)
    if (sa2v_nce_census_caller) sa2v_nce_census_caller(0, rd32(g + rd32(s + N_ESP)), rd32(g + rd32(s + N_ESI) + 0), rd32(g + 0x025F02D8u));
#endif
    if (__builtin_expect(pc24(s), 1)) body_716520(s, g, SELF, 1); else body_716520_pc53(s, g, SELF);
    return memory;
}
/* guest 0x42E6C0 (x86c) */
#define DW_SW 1
uint32_t sa2v_dw_badattach[4] = {0, 0, 0, 0};   /* [0] draws skipped for a non-pointer EAX, [1] last EAX, [2] its return address, [3] the flag word [0x25f02d8] then */
static inline __attribute__((always_inline)) void body_42e6c0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        /* Guard (crash dump 2026-11-08 07:06, Data abort at the FCOMP [esi+14h] below with EAX = 0x1B1): the attach (EAX) of a
         * model draw that is not a guest pointer (the guest image is at 0x400000 and up) cannot be a model; the guest would
         * fault on it too. Skip the draw as a culled one (return 0, nothing drawn) instead of aborting the process. */
        if (__builtin_expect(eax - 0x00400000u >= 0x3FC00000u, 0)) {
            sa2v_dw_badattach[0]++; sa2v_dw_badattach[1] = eax; sa2v_dw_badattach[2] = rd32(g + esp);
            sa2v_dw_badattach[3] = rd32(g + 0x25f02d8u);
            eax = 0; esp += 4; goto out;
        }
        L_42e6c0: COVX(0x42e6c0);
        /* 42e6c0 sub esp, 0x14 */
        const uint32_t t0 = (uint32_t)(esp - 0x14u);
        const uint32_t t1 = esp;
        esp = t0;
        /* 42e6c3 test dword ptr [0x25f02d8], 0x100 */
        const uint32_t t2 = (rd32(g + (uint32_t)(0x25f02d8u)) & 0x100u);
        /* 42e6cd push esi */
        const uint32_t t3 = esi;
        esp -= 4; wr32(gp(g, esp), t3);
        /* 42e6ce push edi */
        const uint32_t t4 = edi;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 42e6cf mov esi, eax */
        esi = eax;
        /* 42e6d1 mov dword ptr [0x1a55844], 0x1 */
        wr32(g + (uint32_t)(0x1a55844u), 0x1u);
        /* 42e6db je 0x42e6f6 */
        if (t2 == 0) {
        fl_z = t2 == 0; fl_s = ((int32_t)t2 < 0);
        goto L_42e6f6;
        }
        fl_z = t2 == 0; fl_s = ((int32_t)t2 < 0);
        goto L_42e6dd;
        L_42e6f6: COVX(0x42e6f6);
        /* 42e6f6 call 0x42d340 */
        CALLN(nh_42d340, 0x42d340u, 0x42e6fbu, 0, 0);
        /* 42e6fb push esi */
        const uint32_t t5 = esi;
        esp -= 4; wr32(gp(g, esp), t5);
        /* 42e6fc call 0x42d500 */
        CALL(sub_42d500, 0x42d500u, 0x42e701u, 0, 0);
        /* 42e701 add esp, 0x4 */
        const uint32_t t6 = (uint32_t)(esp + 0x4u);
        esp = t6;
        fl_z = t6 == 0; fl_s = ((int32_t)t6 < 0);
        goto L_42e704;
        L_42e6dd: COVX(0x42e6dd);
        /* 42e6dd fld dword ptr [0x8af004] */
        const double t7 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 42e6e3 fcomp dword ptr [esi + 0x14] */
        const unsigned t8 = cmpcc(t7, (double)ldf((gp(g, esi) + 0x14)));
        /* 42e6e6 fnstsw ax */
        ax_sw = X86C_FNSTSW(t8, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 42e6e8 test ah, 0x5 */
        /* 42e6eb jp 0x42e6f6 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_42e6f6;
        }
        goto L_42e6ed;
        L_42e704: COVX(0x42e704);
        /* 42e704 xor eax, eax */
        eax = 0u;
        /* 42e706 mov dword ptr [0x1a55844], eax */
        wr32(g + (uint32_t)(0x1a55844u), eax);
        /* 42e70b mov dword ptr [esp + 0xc], eax */
        wr32((gp(g, esp) + 0xc), eax);
        /* 42e70f lea eax, [esp + 0xc] */
        eax = (uint32_t)(esp + 0xcu);
        /* 42e713 push eax */
        const uint32_t t9 = eax;
        esp -= 4; wr32(gp(g, esp), t9);
        /* 42e714 lea edi, [esp + 0x14] */
        edi = (uint32_t)(esp + 0x14u);
        /* 42e718 call 0x421320 */
        CALLN(nh_421320, 0x421320u, 0x42e71du, 0, 0);
        /* 42e71d pop edi */
        const uint32_t t10 = rd32(gp(g, esp));
        esp += 4;
        edi = t10;
        /* 42e71e xor eax, eax */
        eax = 0u;
        /* 42e720 pop esi */
        const uint32_t t11 = rd32(gp(g, esp));
        esp += 4;
        esi = t11;
        /* 42e721 add esp, 0x14 */
        const uint32_t t12 = (uint32_t)(esp + 0x14u);
        esp = t12;
        /* 42e724 ret  */
        esp += 4;
        goto out;
        L_42e6ed: COVX(0x42e6ed);
        /* 42e6ed call 0x42f640 */
        CALL(sub_42f640, 0x42f640u, 0x42e6f2u, 0, 0);
        /* 42e6f2 test eax, eax */
        const uint32_t t13 = (eax & eax);
        /* 42e6f4 jne 0x42e704 */
        if (t13 != 0) {
        fl_z = t13 == 0; fl_s = ((int32_t)t13 < 0);
        goto L_42e704;
        }
        fl_z = t13 == 0; fl_s = ((int32_t)t13 < 0);
        goto L_42e6f6;
    
out:
    X86C_EPILOGUE
}
#undef DW_SW
/* Wave 36: direct f29 fast path in nh_42e6c0 (cull + shader-noop + O(1) 421320(0) + sa2v_n2_42d500_fast_f29) */
static inline int dw_cull_42f640(const u8 *g, uint32_t mdl) {
    const float r = ldf(g + mdl + 0x14u);
    if (!(r > 0.0f) || ldf(g + 0x008AF004u) != 0.0f) return 0;
    const uint32_t M = rd32(g + 0x01A557FCu);
    const float *o = (const float *)(g + M);
    const float c0 = ldf(g + mdl + 8u), c1 = ldf(g + mdl + 0x0Cu), c2 = ldf(g + mdl + 0x10u);
    const float z = o[11] + ((o[8] * c0 + o[9] * c1) + o[10] * c2);
    const float d = r - z, t2 = (-z) - r;
    if (ldf(g + 0x02670564u) >= d || ldf(g + 0x02670560u) < t2) return 1;
    const float x = o[3] + ((o[1] * c1 + o[0] * c0) + o[2] * c2), K0 = ldf(g + 0x02670300u);
    if ((x - r) * K0 > ldf(g + 0x02670568u) * d || ldf(g + 0x0267056Cu) * d > K0 * (x + r)) return 1;
    const float y = o[7] + ((o[4] * c0 + o[5] * c1) + o[6] * c2), K4 = ldf(g + 0x02670304u);
    if (ldf(g + 0x02670570u) * d < (y + r) * K4 || (y - r) * K4 < d * ldf(g + 0x02670574u)) return 1;
    return 0;
}
static inline int dw_d340_shader_noop(const u8 *g, int *out_write_79c) {
    const uint32_t locked = g[0x01A55709u], mode = locked ? rd32(g + 0x01A5579Cu) : 1u;
    *out_write_79c = !locked;
    uint32_t slot;
    if (mode == 0u) slot = 0u;
    else if (mode == 1u) { const uint32_t mm = rd32(g + 0x01AF1960u); if (mm > 7u) return 1; slot = 1u + mm; }
    else if (mode <= 5u) slot = 7u + mode;
    else return 1;
    const uint32_t rs = rd32(g + 0x01A557BCu), dev = rd32(g + 0x01A557C0u);
    if (rs < 0x10000u || dev < 0x10000u || g[rs + 0x644u]) return 0;
    const uint32_t vt = rd32(g + dev);
    if (vt < 0x10000u || rd32(g + vt + 0xCCu) != 0x00867040u) return 0;
    const uint32_t rec = rd32(g + rs + 0x648u + 4u * slot), c = rd32(g + dev + 0x5Cu);
    if (rec < 0x10000u || c < 0x10000u) return 0;
    return rd32(g + rec + 0xECu) == rd32(g + c) && rd32(g + rec + 0xF4u) == rd32(g + c + 4u);
}
static inline int dw_421320_has_zero(const u8 *g) {
    const uint32_t head = rd32(g + 0x01AF10FCu);
    if (head < 0x10000u || !rd32(g + 0x01AF10E4u)) return 0;
    const uint32_t left = rd32(g + head);
    return left >= 0x10000u && left != head && !g[left + 0x11u] && rd32(g + left + 0x0Cu) == 0u;
}
extern int sa2v_n2_42d500_fast_f29(void *state, void *memory, uint32_t model, uint32_t rs, int write_79c,
                                   uint32_t *out_ecx, uint32_t *out_edx) __attribute__((weak));

void *nh_42e6c0(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory; const uint32_t SELF = 0x42E6C0U; MARK(SELF);
#if !defined(__arm__)
    if (sa2v_nce_census_caller) sa2v_nce_census_caller(1, rd32(g + rd32(s + N_ESP)), rd32(s + N_EAX), rd32(g + 0x025F02D8u));
#endif
    if (__builtin_expect(sa2v_draw_wrap == 1 && !sa2v_objd_dwhook_p && &sa2v_n2_42d500_fast_f29, 1)) {
        const uint32_t mdl = rd32(s + N_EAX);
        if (__builtin_expect(mdl - 0x00400000u < 0x3FC00000u, 1) && dw_421320_has_zero(g)) {
            const uint32_t flags = rd32(g + 0x025F02D8u);
            int cull_ok = 1;
            if (flags & 0x100u) {
                const float f004 = ldf(g + 0x008AF004u), r = ldf(g + mdl + 0x14u);
                if (r > f004) {
                    if (f004 != 0.0f) cull_ok = 0;
                    else if (dw_cull_42f640(g, mdl)) {
                        wr32(g + 0x01A55844u, 0u);
                        wr32(s + N_EAX, 0u);
                        wr32(s + N_ESP, rd32(s + N_ESP) + 4u);
                        return memory;
                    }
                }
            }
#if defined(__arm__)
            /* Wave 76: batch Cannon's Core Eggman Sec C 11 rotating gears (tlist 0x0144DE38, 44 draws/f -> 3 W71 draws) */
            extern int sa2v_w71_append_42e6c0(void *state, uint8_t *g, uint32_t esp, uint32_t mdl, uint32_t tlist) __attribute__((weak));
            if (&sa2v_w71_append_42e6c0 && rd32(g + 0x01A55798u) == 0u && (g[0x025EFEE0u] & 1u)) {
                const uint32_t ctx = rd32(g + 0x02670544u);
                if (ctx >= 0x10000u && rd32(g + ctx + 0x20u) == 0x0144DE38u) {
                    if (sa2v_w71_append_42e6c0(s, g, rd32(s + N_ESP), mdl, 0x0144DE38u)) {
                        wr32(g + 0x01A55844u, 0u);
                        wr32(s + N_EAX, 0u);
                        wr32(s + N_ESP, rd32(s + N_ESP) + 4u);
                        return memory;
                    }
                }
            }
#endif
            int write_79c = 0;
            if (cull_ok && (flags & 0x100000u) && dw_d340_shader_noop(g, &write_79c)) {
                uint32_t out_ecx = 0u, out_edx = 0x0Cu;
                if (sa2v_n2_42d500_fast_f29(s, g, mdl, rd32(g + 0x01A557BCu), write_79c, &out_ecx, &out_edx)) {
                    wr32(s + N_EAX, 0u); wr32(s + N_ECX, 0u); wr32(s + N_EDX, 0x0Cu);
                    wr32(s + N_ESP, rd32(s + N_ESP) + 4u);
                    return memory;
                }
            }
        }
    }
#if !defined(__arm__)
    { extern uint64_t sa2v_rv2_wc[8]; const uint64_t t0_ = __builtin_ia32_rdtsc(); body_42e6c0(s, g, SELF, 0); sa2v_rv2_wc[0] += __builtin_ia32_rdtsc() - t0_; sa2v_rv2_wc[1]++; }   /* (renderer v2 sizing: host cycles of the whole wrapper) */
#else
    body_42e6c0(s, g, SELF, 0);   /* no rounding: one body for both precision settings */
#endif
    return memory;
}
/* guest 0x42D340 (x86c) */
#define DW_SW 0
static inline __attribute__((always_inline)) void body_42d340(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_42d340: COVX(0x42d340);
        /* 42d340 push ebp */
        const uint32_t t0 = ebp;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 42d341 mov ebp, esp */
        ebp = esp;
        /* 42d343 and esp, -0x8 */
        const uint32_t t1 = (uint32_t)(esp & 0xfffffff8u);
        esp = t1;
        /* 42d346 xor eax, eax */
        eax = 0u;
        /* 42d348 sub esp, 0xa0 */
        const uint32_t t2 = (uint32_t)(esp - 0xa0u);
        const uint32_t t3 = esp;
        esp = t2;
        /* 42d34e mov ecx, 0x4 */
        ecx = 0x4u;
        /* 42d353 push esi */
        const uint32_t t4 = esi;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 42d354 mov dword ptr [0x174f604], eax */
        wr32(g + (uint32_t)(0x174f604u), eax);
        /* 42d359 mov dword ptr [0x174f610], ecx */
        wr32(g + (uint32_t)(0x174f610u), ecx);
        /* 42d35f mov byte ptr [0x174f614], al */
        g[(uint32_t)(0x174f614u)] = (u8)(((eax >> 0) & 0xFFu));
        /* 42d364 mov dword ptr [0x174f618], eax */
        wr32(g + (uint32_t)(0x174f618u), eax);
        /* 42d369 mov dword ptr [0x174f620], eax */
        wr32(g + (uint32_t)(0x174f620u), eax);
        /* 42d36e mov dword ptr [0x174f624], ecx */
        wr32(g + (uint32_t)(0x174f624u), ecx);
        /* 42d374 mov byte ptr [0x174f628], al */
        g[(uint32_t)(0x174f628u)] = (u8)(((eax >> 0) & 0xFFu));
        /* 42d379 mov dword ptr [0x174f62c], eax */
        wr32(g + (uint32_t)(0x174f62cu), eax);
        /* 42d37e mov byte ptr [0x174f63c], al */
        g[(uint32_t)(0x174f63cu)] = (u8)(((eax >> 0) & 0xFFu));
        /* 42d383 mov dword ptr [0x1a55838], eax */
        wr32(g + (uint32_t)(0x1a55838u), eax);
        /* 42d388 mov dword ptr [0x19346dc], eax */
        wr32(g + (uint32_t)(0x19346dcu), eax);
        /* 42d38d push edi */
        const uint32_t t5 = edi;
        esp -= 4; wr32(gp(g, esp), t5);
        /* 42d38e mov ecx, 0x25f02a0 */
        ecx = 0x25f02a0u;
        /* 42d393 lea eax, [esp + 0x68] */
        eax = (uint32_t)(esp + 0x68u);
        /* 42d397 mov dword ptr [0x174f608], 0x9 */
        wr32(g + (uint32_t)(0x174f608u), 0x9u);
        /* 42d3a1 mov dword ptr [0x174f60c], 0x1 */
        wr32(g + (uint32_t)(0x174f60cu), 0x1u);
        /* 42d3ab mov dword ptr [0x174f61c], 0xa */
        wr32(g + (uint32_t)(0x174f61cu), 0xau);
        /* 42d3b5 mov dword ptr [0x174f630], 0xb */
        wr32(g + (uint32_t)(0x174f630u), 0xbu);
        /* 42d3bf mov dword ptr [0x174f634], 0x1 */
        wr32(g + (uint32_t)(0x174f634u), 0x1u);
        /* 42d3c9 mov dword ptr [0x174f638], 0x5 */
        wr32(g + (uint32_t)(0x174f638u), 0x5u);
        /* 42d3d3 mov dword ptr [0x1a5583c], 0xffffffff */
        wr32(g + (uint32_t)(0x1a5583cu), 0xffffffffu);
        /* 42d3dd call 0x426bf0 */
        CALL(sub_426bf0, 0x426bf0u, 0x42d3e2u, 0, 0);
        /* 42d3e2 mov esi, eax */
        esi = eax;
        /* 42d3e4 mov eax, dword ptr [0x1a557bc] */
        eax = rd32(g + (uint32_t)(0x1a557bcu));
        /* 42d3e9 push eax */
        const uint32_t t6 = eax;
        esp -= 4; wr32(gp(g, esp), t6);
        /* 42d3ea mov ecx, 0x10 */
        ecx = 0x10u;
        /* 42d3ef mov edi, 0x1af1160 */
        edi = 0x1af1160u;
        /* 42d3f4 lea eax, [esp + 0x6c] */
        eax = (uint32_t)(esp + 0x6cu);
        /* 42d3f8 rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 42d3fa call 0x424350 */
        CALL(sub_424350, 0x424350u, 0x42d3ffu, 0, 0);
        /* 42d3ff mov ecx, 0x25f02a0 */
        ecx = 0x25f02a0u;
        /* 42d404 lea eax, [esp + 0x68] */
        eax = (uint32_t)(esp + 0x68u);
        /* 42d408 call 0x426bf0 */
        CALL(sub_426bf0, 0x426bf0u, 0x42d40du, 0, 0);
        /* 42d40d test dword ptr [0x25f02d8], 0x100000 */
        const uint32_t t7 = (rd32(g + (uint32_t)(0x25f02d8u)) & 0x100000u);
        /* 42d417 mov ecx, 0x10 */
        ecx = 0x10u;
        /* 42d41c mov esi, eax */
        esi = eax;
        /* 42d41e mov edi, 0x1af1160 */
        edi = 0x1af1160u;
        /* 42d423 rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 42d425 jne 0x42d4eb */
        if (t7 != 0) {
        fl_z = t7 == 0; fl_s = ((int32_t)t7 < 0);
        goto L_42d4eb;
        }
        fl_z = t7 == 0; fl_s = ((int32_t)t7 < 0);
        goto L_42d42b;
        L_42d4eb: COVX(0x42d4eb);
        /* 42d4eb mov eax, 0x1 */
        eax = 0x1u;
        /* 42d4f0 call 0x41b1f0 */
        CALL(sub_41b1f0, 0x41b1f0u, 0x42d4f5u, 0, 0);
        /* 42d4f5 pop edi */
        const uint32_t t8 = rd32(gp(g, esp));
        esp += 4;
        edi = t8;
        /* 42d4f6 pop esi */
        const uint32_t t9 = rd32(gp(g, esp));
        esp += 4;
        esi = t9;
        /* 42d4f7 mov esp, ebp */
        esp = ebp;
        /* 42d4f9 pop ebp */
        const uint32_t t10 = rd32(gp(g, esp));
        esp += 4;
        ebp = t10;
        /* 42d4fa ret  */
        esp += 4;
        goto out;
        L_42d42b: COVX(0x42d42b);
        /* 42d42b fld dword ptr [0xe9923c] */
        const double t11 = (double)ldf(g + (uint32_t)(0xe9923cu));
        /* 42d431 lea edx, [esp + 0x68] */
        edx = (uint32_t)(esp + 0x68u);
        /* 42d435 fst dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t11);
        /* 42d439 mov ecx, 0x25f02a0 */
        ecx = 0x25f02a0u;
        /* 42d43e fld dword ptr [0x8af004] */
        const double t12 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 42d444 lea eax, [esp + 0x8] */
        eax = (uint32_t)(esp + 0x8u);
        /* 42d448 fst dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t12);
        /* 42d44c fst dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t12);
        /* 42d450 fst dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t12);
        /* 42d454 fst dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t12);
        /* 42d458 fst dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t12);
        /* 42d45c fst dword ptr [esp + 0x24] */
        stf((gp(g, esp) + 0x24), (float)t12);
        /* 42d460 fst dword ptr [esp + 0x28] */
        stf((gp(g, esp) + 0x28), (float)t12);
        /* 42d464 fst dword ptr [esp + 0x2c] */
        stf((gp(g, esp) + 0x2c), (float)t12);
        /* 42d468 fst dword ptr [esp + 0x30] */
        stf((gp(g, esp) + 0x30), (float)t12);
        /* 42d46c fst dword ptr [esp + 0x34] */
        stf((gp(g, esp) + 0x34), (float)t12);
        /* 42d470 fxch st(1) */
        /* 42d472 fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t11);
        /* 42d476 fld1  */
        /* 42d478 fst dword ptr [esp + 0x38] */
        stf((gp(g, esp) + 0x38), (float)1.0);
        /* 42d47c fxch st(1) */
        /* 42d47e fst dword ptr [esp + 0x3c] */
        stf((gp(g, esp) + 0x3c), (float)t12);
        /* 42d482 fst dword ptr [esp + 0x40] */
        stf((gp(g, esp) + 0x40), (float)t12);
        /* 42d486 fld dword ptr [0x165dfd4] */
        const double t13 = (double)ldf(g + (uint32_t)(0x165dfd4u));
        /* 42d48c fst dword ptr [esp + 0x44] */
        stf((gp(g, esp) + 0x44), (float)t13);
        /* 42d490 fstp dword ptr [esp + 0x54] */
        stf((gp(g, esp) + 0x54), (float)t13);
        /* 42d494 fst dword ptr [esp + 0x48] */
        stf((gp(g, esp) + 0x48), (float)t12);
        /* 42d498 fst dword ptr [esp + 0x50] */
        stf((gp(g, esp) + 0x50), (float)t12);
        /* 42d49c fst dword ptr [esp + 0x58] */
        stf((gp(g, esp) + 0x58), (float)t12);
        /* 42d4a0 fstp dword ptr [esp + 0x5c] */
        stf((gp(g, esp) + 0x5c), (float)t12);
        /* 42d4a4 fst dword ptr [esp + 0x4c] */
        stf((gp(g, esp) + 0x4c), (float)1.0);
        /* 42d4a8 fst dword ptr [esp + 0x60] */
        stf((gp(g, esp) + 0x60), (float)1.0);
        /* 42d4ac fstp dword ptr [esp + 0x64] */
        stf((gp(g, esp) + 0x64), (float)1.0);
        /* 42d4b0 call 0x426e40 */
        CALL(sub_426e40, 0x426e40u, 0x42d4b5u, 0, 0);
        /* 42d4b5 lea edx, [esp + 0x8] */
        edx = (uint32_t)(esp + 0x8u);
        /* 42d4b9 lea ecx, [esp + 0x68] */
        ecx = (uint32_t)(esp + 0x68u);
        /* 42d4bd lea eax, [esp + 0x38] */
        eax = (uint32_t)(esp + 0x38u);
        /* 42d4c1 call 0x426e40 */
        CALL(sub_426e40, 0x426e40u, 0x42d4c6u, 0, 0);
        /* 42d4c6 lea ecx, [esp + 0x8] */
        ecx = (uint32_t)(esp + 0x8u);
        /* 42d4ca lea eax, [esp + 0x68] */
        eax = (uint32_t)(esp + 0x68u);
        /* 42d4ce call 0x426bf0 */
        CALL(sub_426bf0, 0x426bf0u, 0x42d4d3u, 0, 0);
        /* 42d4d3 or dword ptr [0x25f02d8], 0x100000 */
        const uint32_t t14 = (uint32_t)(rd32(g + (uint32_t)(0x25f02d8u)) | 0x100000u);
        wr32(g + (uint32_t)(0x25f02d8u), t14);
        /* 42d4dd mov ecx, 0x10 */
        ecx = 0x10u;
        /* 42d4e2 mov esi, eax */
        esi = eax;
        /* 42d4e4 mov edi, 0x1af14e0 */
        edi = 0x1af14e0u;
        /* 42d4e9 rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        fl_z = t14 == 0; fl_s = ((int32_t)t14 < 0);
        goto L_42d4eb;
    
out:
    X86C_EPILOGUE
}
#undef DW_SW
void *nh_42d340(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory; const uint32_t SELF = 0x42D340U; MARK(SELF);
#if defined(__arm__)
    /* Wave 76: fast-path 0x42D340 when shader is already bound and 0x25F02D8 bit 0x100000 is set (skips body_42d340 + 426BF0x2 + 424350 + 41B1F0 on Mech attachments/Chaos Drives!) */
    extern int sa2v_dl_obj __attribute__((weak));
    extern int sa2v_dlo_set(u8 *s, u8 *g, uint32_t rs, const uint32_t m[16]) __attribute__((weak));
    int write_79c = 0;
    if (__builtin_expect(sa2v_draw_wrap == 1 && &sa2v_dl_obj && sa2v_dl_obj == 1 && &sa2v_dlo_set &&
        (rd32(g + 0x025F02D8u) & 0x100000u) && dw_d340_shader_noop(g, &write_79c), 1)) {
        const uint32_t rs = rd32(g + 0x01A557BCu);
        uint32_t m[12], T[16];
        memcpy(m, g + 0x025F02A0u, 48);
        const uint32_t c = rd32(g + 0x008AF004u);
        T[0]  = m[0]; T[4]  = m[1]; T[8]  = m[2];  T[12] = m[3];
        T[1]  = m[4]; T[5]  = m[5]; T[9]  = m[6];  T[13] = m[7];
        T[2]  = m[8]; T[6]  = m[9]; T[10] = m[10]; T[14] = m[11];
        T[3]  = c;    T[7]  = c;    T[11] = c;     T[15] = 0x3F800000u;
        if (sa2v_dlo_set(s, g, rs, T)) {
            wr32(g + 0x0174F604u, 0u);  wr32(g + 0x0174F608u, 9u);  wr32(g + 0x0174F60Cu, 1u);  wr32(g + 0x0174F610u, 4u);  g[0x0174F614u] = 0;
            wr32(g + 0x0174F618u, 0u);  wr32(g + 0x0174F61Cu, 0xAu); wr32(g + 0x0174F620u, 0u); wr32(g + 0x0174F624u, 4u);  g[0x0174F628u] = 0;
            wr32(g + 0x0174F62Cu, 0u);  wr32(g + 0x0174F630u, 0xBu); wr32(g + 0x0174F634u, 1u); wr32(g + 0x0174F638u, 5u);  g[0x0174F63Cu] = 0;
            wr32(g + 0x01A55838u, 0u);  wr32(g + 0x019346DCu, 0u);  wr32(g + 0x01A5583Cu, 0xFFFFFFFFu);
            memcpy(g + 0x01AF1160u, T, 64);
            if (write_79c) wr32(g + 0x01A5579Cu, 1u);
            wr32(s + N_ESP, rd32(s + N_ESP) + 4u);
            return memory;
        }
    }
    body_42d340(s, g, SELF, 0);   /* no rounding: one body for both precision settings */
#else
    { extern uint64_t sa2v_rv2_wc[8]; const uint64_t t0_ = __builtin_ia32_rdtsc(); body_42d340(s, g, SELF, 0); sa2v_rv2_wc[2] += __builtin_ia32_rdtsc() - t0_; sa2v_rv2_wc[3]++; }
#endif
    return memory;
}
/* guest 0x421320 (x86c) */
#define DW_SW 0
static inline __attribute__((always_inline)) void body_421320(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_421320: COVX(0x421320);
        /* 421320 push ebp */
        const uint32_t t0 = ebp;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 421321 mov ebp, esp */
        ebp = esp;
        /* 421323 and esp, -0x8 */
        const uint32_t t1 = (uint32_t)(esp & 0xfffffff8u);
        esp = t1;
        /* 421326 sub esp, 0x10 */
        const uint32_t t2 = (uint32_t)(esp - 0x10u);
        const uint32_t t3 = esp;
        esp = t2;
        /* 421329 push ebx */
        const uint32_t t4 = ebx;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 42132a push esi */
        const uint32_t t5 = esi;
        esp -= 4; wr32(gp(g, esp), t5);
        /* 42132b mov esi, dword ptr [0x1af10fc] */
        esi = rd32(g + (uint32_t)(0x1af10fcu));
        /* 421331 mov eax, dword ptr [esi + 0x4] */
        eax = rd32((gp(g, esi) + 0x4));
        /* 421334 cmp byte ptr [eax + 0x11], 0x0 */
        const uint32_t t6 = (uint32_t)g[(uint32_t)(eax + 0x11u)];
        const uint32_t t7 = 0x0u;
        /* 421338 mov cl, 0x1 */
        ecx = (ecx & ~(0xFFu << 0)) | (((0x1u) & 0xFFu) << 0);
        /* 42133a mov ebx, esi */
        ebx = esi;
        /* 42133c mov byte ptr [esp + 0xc], cl */
        g[(uint32_t)(esp + 0xcu)] = (u8)(((ecx >> 0) & 0xFFu));
        /* 421340 jne 0x421364 */
        if ((uint8_t)t6 != (uint8_t)t7) {
        fl_z = (uint8_t)t6 == (uint8_t)t7; fl_s = ((int8_t)(uint8_t)(t6 - t7) < 0);
        goto L_421364;
        }
        fl_z = (uint8_t)t6 == (uint8_t)t7; fl_s = ((int8_t)(uint8_t)(t6 - t7) < 0);
        goto L_421342;
        L_421364: COVX(0x421364);
        /* 421364 mov eax, dword ptr [0x1af10e4] */
        eax = rd32(g + (uint32_t)(0x1af10e4u));
        /* 421369 mov edx, ebx */
        edx = ebx;
        /* 42136b mov dword ptr [esp + 0x14], edx */
        wr32((gp(g, esp) + 0x14), edx);
        /* 42136f mov dword ptr [esp + 0x10], eax */
        wr32((gp(g, esp) + 0x10), eax);
        /* 421373 test cl, cl */
        const uint32_t t8 = (((ecx >> 0) & 0xFFu) & ((ecx >> 0) & 0xFFu));
        /* 421375 je 0x4213c5 */
        if (t8 == 0) {
        fl_z = t8 == 0; fl_s = ((int8_t)t8 < 0);
        goto L_4213c5;
        }
        fl_z = t8 == 0; fl_s = ((int8_t)t8 < 0);
        goto L_421377;
        L_421342: COVX(0x421342);
        /* 421342 mov ecx, dword ptr [ebp + 0x8] */
        ecx = rd32((gp(g, ebp) + 0x8));
        /* 421345 mov edx, dword ptr [ecx] */
        edx = rd32(gp(g, ecx));
        goto L_421347;
        L_4213c5: COVX(0x4213c5);
        /* 4213c5 mov esi, dword ptr [edx + 0xc] */
        esi = rd32((gp(g, edx) + 0xc));
        /* 4213c8 mov ecx, dword ptr [ebp + 0x8] */
        ecx = rd32((gp(g, ebp) + 0x8));
        /* 4213cb cmp esi, dword ptr [ecx] */
        const uint32_t t9 = esi;
        const uint32_t t10 = rd32(gp(g, ecx));
        /* 4213cd jae 0x4213f9 */
        if (t9 >= t10) {
        fl_z = (uint32_t)t9 == (uint32_t)t10; fl_s = ((int32_t)(uint32_t)(t9 - t10) < 0);
        goto L_4213f9;
        }
        fl_z = (uint32_t)t9 == (uint32_t)t10; fl_s = ((int32_t)(uint32_t)(t9 - t10) < 0);
        goto L_4213cf;
        L_421377: COVX(0x421377);
        /* 421377 mov esi, dword ptr [esi] */
        esi = rd32(gp(g, esi));
        /* 421379 test eax, eax */
        const uint32_t t11 = (eax & eax);
        /* 42137b je 0x421381 */
        if (t11 == 0) {
        fl_z = t11 == 0; fl_s = ((int32_t)t11 < 0);
        goto L_421381;
        }
        fl_z = t11 == 0; fl_s = ((int32_t)t11 < 0);
        goto L_42137d;
        L_421347: COVX(0x421347);
        /* 421347 cmp edx, dword ptr [eax + 0xc] */
        const uint32_t t12 = edx;
        const uint32_t t13 = rd32((gp(g, eax) + 0xc));
        /* 42134a mov ebx, eax */
        ebx = eax;
        /* 42134c setb cl */
        ecx = (ecx & ~(0xFFu << 0)) | ((((uint32_t)((uint32_t)t12 < (uint32_t)t13)) & 0xFFu) << 0);
        /* 42134f mov byte ptr [esp + 0xc], cl */
        g[(uint32_t)(esp + 0xcu)] = (u8)(((ecx >> 0) & 0xFFu));
        /* 421353 test cl, cl */
        const uint32_t t14 = (((ecx >> 0) & 0xFFu) & ((ecx >> 0) & 0xFFu));
        /* 421355 je 0x42135b */
        if (t14 == 0) {
        fl_z = t14 == 0; fl_s = ((int8_t)t14 < 0);
        goto L_42135b;
        }
        fl_z = t14 == 0; fl_s = ((int8_t)t14 < 0);
        goto L_421357;
        L_4213f9: COVX(0x4213f9);
        /* 4213f9 pop esi */
        const uint32_t t15 = rd32(gp(g, esp));
        esp += 4;
        esi = t15;
        /* 4213fa mov dword ptr [edi], eax */
        wr32(gp(g, edi), eax);
        /* 4213fc mov byte ptr [edi + 0x8], 0x0 */
        g[(uint32_t)(edi + 0x8u)] = (u8)(0x0u);
        /* 421400 mov dword ptr [edi + 0x4], edx */
        wr32((gp(g, edi) + 0x4), edx);
        /* 421403 mov eax, edi */
        eax = edi;
        /* 421405 pop ebx */
        const uint32_t t16 = rd32(gp(g, esp));
        esp += 4;
        ebx = t16;
        /* 421406 mov esp, ebp */
        esp = ebp;
        /* 421408 pop ebp */
        const uint32_t t17 = rd32(gp(g, esp));
        esp += 4;
        ebp = t17;
        /* 421409 ret 0x4 */
        esp += 4 + 0x4;
        goto out;
        L_4213cf: COVX(0x4213cf);
        /* 4213cf mov eax, dword ptr [esp + 0xc] */
        eax = rd32((gp(g, esp) + 0xc));
        /* 4213d3 push ecx */
        const uint32_t t18 = ecx;
        esp -= 4; wr32(gp(g, esp), t18);
        /* 4213d4 push eax */
        const uint32_t t19 = eax;
        esp -= 4; wr32(gp(g, esp), t19);
        /* 4213d5 lea ecx, [esp + 0x18] */
        ecx = (uint32_t)(esp + 0x18u);
        /* 4213d9 push ecx */
        const uint32_t t20 = ecx;
        esp -= 4; wr32(gp(g, esp), t20);
        /* 4213da mov ecx, ebx */
        ecx = ebx;
        /* 4213dc call 0x421d40 */
        CALL(sub_421d40, 0x421d40u, 0x4213e1u, 0, 0);
        /* 4213e1 mov edx, dword ptr [eax] */
        edx = rd32(gp(g, eax));
        /* 4213e3 mov eax, dword ptr [eax + 0x4] */
        eax = rd32((gp(g, eax) + 0x4));
        /* 4213e6 mov dword ptr [edi + 0x4], eax */
        wr32((gp(g, edi) + 0x4), eax);
        /* 4213e9 mov dword ptr [edi], edx */
        wr32(gp(g, edi), edx);
        /* 4213eb mov byte ptr [edi + 0x8], 0x1 */
        g[(uint32_t)(edi + 0x8u)] = (u8)(0x1u);
        /* 4213ef mov eax, edi */
        eax = edi;
        /* 4213f1 pop esi */
        const uint32_t t21 = rd32(gp(g, esp));
        esp += 4;
        esi = t21;
        /* 4213f2 pop ebx */
        const uint32_t t22 = rd32(gp(g, esp));
        esp += 4;
        ebx = t22;
        /* 4213f3 mov esp, ebp */
        esp = ebp;
        /* 4213f5 pop ebp */
        const uint32_t t23 = rd32(gp(g, esp));
        esp += 4;
        ebp = t23;
        /* 4213f6 ret 0x4 */
        esp += 4 + 0x4;
        goto out;
        L_421381: COVX(0x421381);
        /* 421381 call 0x7a7e65 */
        CALL(sub_7a7e65, 0x7a7e65u, 0x421386u, 0, 0);
        goto L_421386;
        L_42137d: COVX(0x42137d);
        /* 42137d cmp eax, eax */
        const uint32_t t24 = eax;
        const uint32_t t25 = eax;
        /* 42137f je 0x421386 */
        if (t24 == t25) {
        fl_z = (uint32_t)t24 == (uint32_t)t25; fl_s = ((int32_t)(uint32_t)(t24 - t25) < 0);
        goto L_421386;
        }
        fl_z = (uint32_t)t24 == (uint32_t)t25; fl_s = ((int32_t)(uint32_t)(t24 - t25) < 0);
        goto L_421381;
        L_42135b: COVX(0x42135b);
        /* 42135b mov eax, dword ptr [eax + 0x8] */
        eax = rd32((gp(g, eax) + 0x8));
        goto L_42135e;
        L_421357: COVX(0x421357);
        /* 421357 mov eax, dword ptr [eax] */
        eax = rd32(gp(g, eax));
        /* 421359 jmp 0x42135e */
        goto L_42135e;
        L_421386: COVX(0x421386);
        /* 421386 cmp ebx, esi */
        const uint32_t t26 = ebx;
        const uint32_t t27 = esi;
        /* 421388 jne 0x4213b4 */
        if (t26 != t27) {
        fl_z = (uint32_t)t26 == (uint32_t)t27; fl_s = ((int32_t)(uint32_t)(t26 - t27) < 0);
        goto L_4213b4;
        }
        fl_z = (uint32_t)t26 == (uint32_t)t27; fl_s = ((int32_t)(uint32_t)(t26 - t27) < 0);
        goto L_42138a;
        L_42135e: COVX(0x42135e);
        /* 42135e cmp byte ptr [eax + 0x11], 0x0 */
        const uint32_t t28 = (uint32_t)g[(uint32_t)(eax + 0x11u)];
        const uint32_t t29 = 0x0u;
        /* 421362 je 0x421347 */
        if ((uint8_t)t28 == (uint8_t)t29) {
        fl_z = (uint8_t)t28 == (uint8_t)t29; fl_s = ((int8_t)(uint8_t)(t28 - t29) < 0);
        goto L_421347;
        }
        fl_z = (uint8_t)t28 == (uint8_t)t29; fl_s = ((int8_t)(uint8_t)(t28 - t29) < 0);
        goto L_421364;
        L_4213b4: COVX(0x4213b4);
        /* 4213b4 lea esi, [esp + 0x10] */
        esi = (uint32_t)(esp + 0x10u);
        /* 4213b8 call 0x423490 */
        CALL(sub_423490, 0x423490u, 0x4213bdu, 0, 0);
        /* 4213bd mov edx, dword ptr [esp + 0x14] */
        edx = rd32((gp(g, esp) + 0x14));
        /* 4213c1 mov eax, dword ptr [esp + 0x10] */
        eax = rd32((gp(g, esp) + 0x10));
        goto L_4213c5;
        L_42138a: COVX(0x42138a);
        /* 42138a mov edx, dword ptr [ebp + 0x8] */
        edx = rd32((gp(g, ebp) + 0x8));
        /* 42138d push edx */
        const uint32_t t30 = edx;
        esp -= 4; wr32(gp(g, esp), t30);
        /* 42138e push 0x1 */
        const uint32_t t31 = 0x1u;
        esp -= 4; wr32(gp(g, esp), t31);
        /* 421390 lea eax, [esp + 0x18] */
        eax = (uint32_t)(esp + 0x18u);
        /* 421394 push eax */
        const uint32_t t32 = eax;
        esp -= 4; wr32(gp(g, esp), t32);
        /* 421395 mov ecx, ebx */
        ecx = ebx;
        /* 421397 call 0x421d40 */
        CALL(sub_421d40, 0x421d40u, 0x42139cu, 0, 0);
        /* 42139c mov ecx, dword ptr [eax] */
        ecx = rd32(gp(g, eax));
        /* 42139e mov edx, dword ptr [eax + 0x4] */
        edx = rd32((gp(g, eax) + 0x4));
        /* 4213a1 mov dword ptr [edi], ecx */
        wr32(gp(g, edi), ecx);
        /* 4213a3 mov byte ptr [edi + 0x8], 0x1 */
        g[(uint32_t)(edi + 0x8u)] = (u8)(0x1u);
        /* 4213a7 mov dword ptr [edi + 0x4], edx */
        wr32((gp(g, edi) + 0x4), edx);
        /* 4213aa mov eax, edi */
        eax = edi;
        /* 4213ac pop esi */
        const uint32_t t33 = rd32(gp(g, esp));
        esp += 4;
        esi = t33;
        /* 4213ad pop ebx */
        const uint32_t t34 = rd32(gp(g, esp));
        esp += 4;
        ebx = t34;
        /* 4213ae mov esp, ebp */
        esp = ebp;
        /* 4213b0 pop ebp */
        const uint32_t t35 = rd32(gp(g, esp));
        esp += 4;
        ebp = t35;
        /* 4213b1 ret 0x4 */
        esp += 4 + 0x4;
        goto out;
    
out:
    X86C_EPILOGUE
}
#undef DW_SW
void *nh_421320(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory; const uint32_t SELF = 0x421320U; MARK(SELF);
    body_421320(s, g, SELF, 0);   /* no rounding: one body for both precision settings */
    return memory;
}
/* guest 0x41C070 (x86c) */
#define DW_SW 0
static inline __attribute__((always_inline)) void body_41c070(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_41c070: COVX(0x41c070);
        /* 41c070 mov ecx, dword ptr [0x1933f04] */
        ecx = rd32(g + (uint32_t)(0x1933f04u));
        /* 41c076 test ecx, ecx */
        const uint32_t t0 = (ecx & ecx);
        /* 41c078 jbe 0x41c12c */
        if (t0 == 0) {
        fl_z = t0 == 0; fl_s = ((int32_t)t0 < 0);
        goto L_41c12c;
        }
        fl_z = t0 == 0; fl_s = ((int32_t)t0 < 0);
        goto L_41c07e;
        L_41c12c: COVX(0x41c12c);
        /* 41c12c ret  */
        esp += 4;
        goto out;
        L_41c07e: COVX(0x41c07e);
        /* 41c07e mov edx, dword ptr [0x1933efc] */
        edx = rd32(g + (uint32_t)(0x1933efcu));
        /* 41c084 push ebx */
        const uint32_t t1 = ebx;
        esp -= 4; wr32(gp(g, esp), t1);
        /* 41c085 push ebp */
        const uint32_t t2 = ebp;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 41c086 push esi */
        const uint32_t t3 = esi;
        esp -= 4; wr32(gp(g, esp), t3);
        /* 41c087 xor eax, eax */
        eax = 0u;
        /* 41c089 push edi */
        const uint32_t t4 = edi;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 41c08a lea ebx, [ebx] */
        ebx = (uint32_t)(ebx);
        fl_z = 0u == 0; fl_s = ((int32_t)0u < 0);
        goto L_41c090;
        L_41c090: COVX(0x41c090);
        /* 41c090 cmp dword ptr [8*eax + 0x174bb60], edx */
        const uint32_t t5 = rd32(g + (uint32_t)(8*eax + 0x174bb60u));
        const uint32_t t6 = edx;
        /* 41c097 je 0x41c0af */
        if (t5 == t6) {
        fl_z = (uint32_t)t5 == (uint32_t)t6; fl_s = ((int32_t)(uint32_t)(t5 - t6) < 0);
        goto L_41c0af;
        }
        fl_z = (uint32_t)t5 == (uint32_t)t6; fl_s = ((int32_t)(uint32_t)(t5 - t6) < 0);
        goto L_41c099;
        L_41c0af: COVX(0x41c0af);
        /* 41c0af mov esi, dword ptr [8*eax + 0x174bb64] */
        esi = rd32(g + (uint32_t)(8*eax + 0x174bb64u));
        /* 41c0b6 jmp 0x41c0a1 */
        goto L_41c0a1;
        L_41c099: COVX(0x41c099);
        /* 41c099 inc eax */
        const uint32_t t7 = (uint32_t)(eax + 1u);
        eax = t7;
        /* 41c09a cmp eax, 0x7 */
        const uint32_t t8 = eax;
        const uint32_t t9 = 0x7u;
        /* 41c09d jl 0x41c090 */
        if ((int32_t)t8 < (int32_t)t9) {
        fl_z = (uint32_t)t8 == (uint32_t)t9; fl_s = ((int32_t)(uint32_t)(t8 - t9) < 0);
        goto L_41c090;
        }
        fl_z = (uint32_t)t8 == (uint32_t)t9; fl_s = ((int32_t)(uint32_t)(t8 - t9) < 0);
        goto L_41c09f;
        L_41c0a1: COVX(0x41c0a1);
        /* 41c0a1 xor eax, eax */
        eax = 0u;
        /* 41c0a3 cmp esi, 0x5 */
        const uint32_t t10 = esi;
        const uint32_t t11 = 0x5u;
        /* 41c0a6 ja 0x41c0dd */
        if (t10 > t11) {
        fl_z = (uint32_t)t10 == (uint32_t)t11; fl_s = ((int32_t)(uint32_t)(t10 - t11) < 0);
        goto L_41c0dd;
        }
        fl_z = (uint32_t)t10 == (uint32_t)t11; fl_s = ((int32_t)(uint32_t)(t10 - t11) < 0);
        goto L_41c0a8;
        L_41c09f: COVX(0x41c09f);
        /* 41c09f xor esi, esi */
        esi = 0u;
        fl_z = 0u == 0; fl_s = ((int32_t)0u < 0);
        goto L_41c0a1;
        L_41c0dd: COVX(0x41c0dd);
        /* 41c0dd mov edx, dword ptr [0x174f7e8] */
        edx = rd32(g + (uint32_t)(0x174f7e8u));
        /* 41c0e3 mov ebx, dword ptr [edx + 0x24] */
        ebx = rd32((gp(g, edx) + 0x24));
        /* 41c0e6 mov ebp, dword ptr [0x1933f08] */
        ebp = rd32(g + (uint32_t)(0x1933f08u));
        /* 41c0ec mov ecx, dword ptr [0x1a557c0] */
        ecx = rd32(g + (uint32_t)(0x1a557c0u));
        /* 41c0f2 mov edi, dword ptr [ecx] */
        edi = rd32(gp(g, ecx));
        /* 41c0f4 push 0x0 */
        const uint32_t t12 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t12);
        /* 41c0f6 push ebx */
        const uint32_t t13 = ebx;
        esp -= 4; wr32(gp(g, esp), t13);
        /* 41c0f7 mov ebx, dword ptr [0x1933ef8] */
        ebx = rd32(g + (uint32_t)(0x1933ef8u));
        /* 41c0fd add ebp, ebx */
        const uint32_t t14 = (uint32_t)(ebp + ebx);
        ebp = t14;
        /* 41c0ff push ebp */
        const uint32_t t15 = ebp;
        esp -= 4; wr32(gp(g, esp), t15);
        /* 41c100 push eax */
        const uint32_t t16 = eax;
        esp -= 4; wr32(gp(g, esp), t16);
        /* 41c101 mov eax, dword ptr [edi + 0x54] */
        eax = rd32((gp(g, edi) + 0x54));
        /* 41c104 push esi */
        const uint32_t t17 = esi;
        esp -= 4; wr32(gp(g, esp), t17);
        /* 41c105 push edx */
        const uint32_t t18 = edx;
        esp -= 4; wr32(gp(g, esp), t18);
        /* 41c106 call eax */
        const uint32_t t19 = eax;
        CALLI(t19, 0x41c108u, 0, 0);
        /* 41c108 pop edi */
        const uint32_t t20 = rd32(gp(g, esp));
        esp += 4;
        edi = t20;
        /* 41c109 xor eax, eax */
        eax = 0u;
        /* 41c10b pop esi */
        const uint32_t t21 = rd32(gp(g, esp));
        esp += 4;
        esi = t21;
        /* 41c10c pop ebp */
        const uint32_t t22 = rd32(gp(g, esp));
        esp += 4;
        ebp = t22;
        /* 41c10d mov dword ptr [0x1933efc], eax */
        wr32(g + (uint32_t)(0x1933efcu), eax);
        /* 41c112 mov dword ptr [0x1933f00], eax */
        wr32(g + (uint32_t)(0x1933f00u), eax);
        /* 41c117 mov dword ptr [0x1933f04], eax */
        wr32(g + (uint32_t)(0x1933f04u), eax);
        /* 41c11c mov dword ptr [0x1933f08], eax */
        wr32(g + (uint32_t)(0x1933f08u), eax);
        /* 41c121 mov dword ptr [0x1933f10], eax */
        wr32(g + (uint32_t)(0x1933f10u), eax);
        /* 41c126 mov dword ptr [0x1933f14], eax */
        wr32(g + (uint32_t)(0x1933f14u), eax);
        /* 41c12b pop ebx */
        const uint32_t t23 = rd32(gp(g, esp));
        esp += 4;
        ebx = t23;
        fl_z = 0u == 0; fl_s = ((int32_t)0u < 0);
        goto L_41c12c;
        L_41c0a8: COVX(0x41c0a8);
        /* 41c0a8 jmp dword ptr [4*esi + 0x41c130] */
        switch (esi) {
        case 0u:
        goto L_41c0b8;
        case 1u:
        goto L_41c0bc;
        case 2u:
        goto L_41c0c5;
        case 3u:
        goto L_41c0ca;
        case 4u:
        goto L_41c0da;
        case 5u:
        goto L_41c0da;
        default: __builtin_unreachable();
        }
        L_41c0b8: COVX(0x41c0b8);
        /* 41c0b8 mov eax, ecx */
        eax = ecx;
        /* 41c0ba jmp 0x41c0dd */
        goto L_41c0dd;
        L_41c0bc: COVX(0x41c0bc);
        /* 41c0bc mov eax, ecx */
        eax = ecx;
        /* 41c0be cdq  */
        edx = (uint32_t)((int32_t)eax >> 31);
        /* 41c0bf sub eax, edx */
        const uint32_t t24 = (uint32_t)(eax - edx);
        const uint32_t t25 = eax;
        eax = t24;
        /* 41c0c1 sar eax */
        const uint32_t t26 = (uint32_t)((int32_t)eax >> 1);
        eax = t26;
        /* 41c0c3 jmp 0x41c0dd */
        fl_z = t26 == 0; fl_s = ((int32_t)t26 < 0);
        goto L_41c0dd;
        L_41c0c5: COVX(0x41c0c5);
        /* 41c0c5 lea eax, [ecx - 0x1] */
        eax = (uint32_t)(ecx + 0xffffffffu);
        /* 41c0c8 jmp 0x41c0dd */
        goto L_41c0dd;
        L_41c0ca: COVX(0x41c0ca);
        /* 41c0ca mov eax, 0x55555556 */
        eax = 0x55555556u;
        /* 41c0cf imul ecx */
        const int64_t t27 = (int64_t)(int32_t)eax * (int32_t)ecx;
        eax = (uint32_t)t27; edx = (uint32_t)((uint64_t)t27 >> 32);
        /* 41c0d1 mov eax, edx */
        eax = edx;
        /* 41c0d3 shr eax, 0x1f */
        const uint32_t t28 = (uint32_t)(eax >> 31);
        eax = t28;
        /* 41c0d6 add eax, edx */
        const uint32_t t29 = (uint32_t)(eax + edx);
        eax = t29;
        /* 41c0d8 jmp 0x41c0dd */
        fl_z = t29 == 0; fl_s = ((int32_t)t29 < 0);
        goto L_41c0dd;
        L_41c0da: COVX(0x41c0da);
        /* 41c0da lea eax, [ecx - 0x2] */
        eax = (uint32_t)(ecx + 0xfffffffeu);
        goto L_41c0dd;
    
out:
    X86C_EPILOGUE
}
#undef DW_SW
void *nh_41c070(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory; const uint32_t SELF = 0x41C070U; MARK(SELF);
    body_41c070(s, g, SELF, 0);   /* no rounding: one body for both precision settings */
    return memory;
}
/* guest 0x867D60 (x86c) */
#define DW_SW 0
static inline __attribute__((always_inline)) void body_867d60(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_867d60: COVX(0x867d60);
        /* 867d60 mov eax, dword ptr [esp + 0x4] */
        eax = rd32((gp(g, esp) + 0x4));
        /* 867d64 push esi */
        const uint32_t t0 = esi;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 867d65 push edi */
        const uint32_t t1 = edi;
        esp -= 4; wr32(gp(g, esp), t1);
        /* 867d66 mov esi, ecx */
        esi = ecx;
        /* 867d68 test eax, eax */
        const uint32_t t2 = (eax & eax);
        /* 867d6a je 0x867d91 */
        if (t2 == 0) {
        fl_z = t2 == 0; fl_s = ((int32_t)t2 < 0);
        goto L_867d91;
        }
        fl_z = t2 == 0; fl_s = ((int32_t)t2 < 0);
        goto L_867d6c;
        L_867d91: COVX(0x867d91);
        /* 867d91 mov eax, dword ptr [esi + 0x38] */
        eax = rd32((gp(g, esi) + 0x38));
        /* 867d94 mov ecx, dword ptr [eax] */
        ecx = rd32(gp(g, eax));
        /* 867d96 mov edx, dword ptr [ecx + 0x15c] */
        edx = rd32((gp(g, ecx) + 0x15c));
        /* 867d9c push 0x0 */
        const uint32_t t3 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t3);
        /* 867d9e push eax */
        const uint32_t t4 = eax;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 867d9f call edx */
        const uint32_t t5 = edx;
        CALLI(t5, 0x867da1u, 0, 0);
        /* 867da1 mov dword ptr [esi + 0x60], 0x0 */
        wr32((gp(g, esi) + 0x60), 0x0u);
        goto L_867da8;
        L_867d6c: COVX(0x867d6c);
        /* 867d6c cmp byte ptr [esi + 0x374], 0x0 */
        const uint32_t t6 = (uint32_t)g[(uint32_t)(esi + 0x374u)];
        const uint32_t t7 = 0x0u;
        /* 867d73 mov edi, dword ptr [eax + 0x1c] */
        edi = rd32((gp(g, eax) + 0x1c));
        /* 867d76 je 0x867d7d */
        if ((uint8_t)t6 == (uint8_t)t7) {
        fl_z = (uint8_t)t6 == (uint8_t)t7; fl_s = ((int8_t)(uint8_t)(t6 - t7) < 0);
        goto L_867d7d;
        }
        fl_z = (uint8_t)t6 == (uint8_t)t7; fl_s = ((int8_t)(uint8_t)(t6 - t7) < 0);
        goto L_867d78;
        L_867da8: COVX(0x867da8);
        /* 867da8 mov edx, dword ptr [esp + 0x1c] */
        edx = rd32((gp(g, esp) + 0x1c));
        /* 867dac mov edi, dword ptr [0x174c1d4] */
        edi = rd32(g + (uint32_t)(0x174c1d4u));
        /* 867db2 mov eax, dword ptr [esi + 0x38] */
        eax = rd32((gp(g, esi) + 0x38));
        /* 867db5 mov ecx, dword ptr [eax] */
        ecx = rd32(gp(g, eax));
        /* 867db7 push edx */
        const uint32_t t8 = edx;
        esp -= 4; wr32(gp(g, esp), t8);
        /* 867db8 mov edx, dword ptr [esp + 0x1c] */
        edx = rd32((gp(g, esp) + 0x1c));
        /* 867dbc push edx */
        const uint32_t t9 = edx;
        esp -= 4; wr32(gp(g, esp), t9);
        /* 867dbd mov edx, dword ptr [esp + 0x1c] */
        edx = rd32((gp(g, esp) + 0x1c));
        /* 867dc1 push edx */
        const uint32_t t10 = edx;
        esp -= 4; wr32(gp(g, esp), t10);
        /* 867dc2 mov edx, dword ptr [esp + 0x1c] */
        edx = rd32((gp(g, esp) + 0x1c));
        /* 867dc6 mov edx, dword ptr [edi + 8*edx + 0x4] */
        edx = rd32(g + (uint32_t)(edi + 8*edx + 0x4u));
        /* 867dca push edx */
        const uint32_t t11 = edx;
        esp -= 4; wr32(gp(g, esp), t11);
        /* 867dcb push eax */
        const uint32_t t12 = eax;
        esp -= 4; wr32(gp(g, esp), t12);
        /* 867dcc mov eax, dword ptr [ecx + 0x14c] */
        eax = rd32((gp(g, ecx) + 0x14c));
        /* 867dd2 call eax */
        const uint32_t t13 = eax;
        CALLI(t13, 0x867dd4u, 0, 0);
        /* 867dd4 mov eax, dword ptr [esi + 0x38] */
        eax = rd32((gp(g, esi) + 0x38));
        /* 867dd7 mov ecx, dword ptr [eax] */
        ecx = rd32(gp(g, eax));
        /* 867dd9 mov edx, dword ptr [ecx + 0x190] */
        edx = rd32((gp(g, ecx) + 0x190));
        /* 867ddf push 0x0 */
        const uint32_t t14 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t14);
        /* 867de1 push 0x0 */
        const uint32_t t15 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t15);
        /* 867de3 push 0x0 */
        const uint32_t t16 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t16);
        /* 867de5 push 0x0 */
        const uint32_t t17 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t17);
        /* 867de7 push eax */
        const uint32_t t18 = eax;
        esp -= 4; wr32(gp(g, esp), t18);
        /* 867de8 call edx */
        const uint32_t t19 = edx;
        CALLI(t19, 0x867deau, 0, 0);
        /* 867dea pop edi */
        const uint32_t t20 = rd32(gp(g, esp));
        esp += 4;
        edi = t20;
        /* 867deb mov dword ptr [esi + 0x64], 0x0 */
        wr32((gp(g, esi) + 0x64), 0x0u);
        /* 867df2 pop esi */
        const uint32_t t21 = rd32(gp(g, esp));
        esp += 4;
        esi = t21;
        /* 867df3 ret 0x18 */
        esp += 4 + 0x18;
        goto out;
        L_867d7d: COVX(0x867d7d);
        /* 867d7d mov eax, dword ptr [esi + 0x38] */
        eax = rd32((gp(g, esi) + 0x38));
        /* 867d80 mov ecx, dword ptr [eax] */
        ecx = rd32(gp(g, eax));
        /* 867d82 mov edx, dword ptr [ecx + 0x15c] */
        edx = rd32((gp(g, ecx) + 0x15c));
        /* 867d88 push edi */
        const uint32_t t22 = edi;
        esp -= 4; wr32(gp(g, esp), t22);
        /* 867d89 push eax */
        const uint32_t t23 = eax;
        esp -= 4; wr32(gp(g, esp), t23);
        /* 867d8a call edx */
        const uint32_t t24 = edx;
        CALLI(t24, 0x867d8cu, 0, 0);
        goto L_867d8c;
        L_867d78: COVX(0x867d78);
        /* 867d78 cmp dword ptr [esi + 0x60], edi */
        const uint32_t t25 = rd32((gp(g, esi) + 0x60));
        const uint32_t t26 = edi;
        /* 867d7b je 0x867d8c */
        if (t25 == t26) {
        fl_z = (uint32_t)t25 == (uint32_t)t26; fl_s = ((int32_t)(uint32_t)(t25 - t26) < 0);
        goto L_867d8c;
        }
        fl_z = (uint32_t)t25 == (uint32_t)t26; fl_s = ((int32_t)(uint32_t)(t25 - t26) < 0);
        goto L_867d7d;
        L_867d8c: COVX(0x867d8c);
        /* 867d8c mov dword ptr [esi + 0x60], edi */
        wr32((gp(g, esi) + 0x60), edi);
        /* 867d8f jmp 0x867da8 */
        goto L_867da8;
    
out:
    X86C_EPILOGUE
}
#undef DW_SW
void *nh_867d60(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory; const uint32_t SELF = 0x867D60U; MARK(SELF);
    body_867d60(s, g, SELF, 0);   /* no rounding: one body for both precision settings */
    return memory;
}
