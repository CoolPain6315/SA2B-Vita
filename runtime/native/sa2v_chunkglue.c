/* sa2v_chunkglue.c: exact natives of the per-draw chunk glue under the native chunk draw, and the direct-constant route of
 * 0x41F620 / 0x4241E0 (chunkglue helper, 2026-10-30, branch chunkglue from rc27 102fb51; generator tools/chunkglue/gen.sh).
 *
 * Why (mech walker deep-dive 2026-10-30, Vita CPUDISP + host profiles /Users/jamal/sa2v-dl2/build/mechwalk): the Eggman walker
 * display 0x7444F0 (6.5-6.8 ms/frame, ~220 draws at ~30 us) and the Tails walker 0x747DD0 (4.2 ms, 104 draws) go through the
 * generic chunk path, whose remaining translated per-draw glue is:
 *   0x41C620 (end of a primitive: [1A5570Ah] == 0 -> tail jump to 0x41C070; else the display-list cache element through
 *            0x41BE30 and the list / map at 1AF1860h), host self 0.48 % of all samples on Sand Ocean (+ its dispatcher jump);
 *   0x42C4D0 / 0x42CA20 (material helpers of native 0x42CAD0: texture-stage record 1934768h -> 0x41FA60; blend mode ->
 *            0x420480 + tail jump to 0x42C170 / 0x42C0A0 / 0x42C030 through the dispatcher), host self 0.69 / 0.62 %;
 *   0x42C730 -> 0x41F620 / 0x4241E0 (per-light constants): the uploads go through the translated wrapper 0x866E80 (5.1 % of
 *            all samples under 0x42C730 on Sand Ocean) although chunkdraw has the direct route (cdw_41f620 / cdw_4241e0,
 *            bit 128 + 512) for its own lighting path (recovery register 2026-10-30).
 * What: (a) the three functions translated by x86c (every guest load and store in the guest's order, every path; none
 * keeps an x87 value, no rounding, no FNSTSW: the lean register wrapper), callees called as the translated code calls them
 * (direct sub_X; the natives 0x41BE30 / 0x41FA60 / 0x420480 are C calls, the tail jumps direct calls of sub_41c070 / sub_42c170
 * / sub_42c0a0 / sub_42c030 instead of the dispatcher); (b) sub_41f620 / sub_4241e0 entered from translated code (0x42C730,
 * 0x42B780 off the chunkdraw path, 0x41EA60, 0x429330) take chunkdraw's direct route when it applies (sa2v_cdw_route_*),
 * else the reference natives (sa2v_native_ninja2.c n2_41f620, sa2v_native_logic.c lg_4241e0, renamed from sub_X).
 *
 * Key: run.cfg chunk_glue= (host env SA2V_CHUNK_GLUE), default 0 = the translated code / the reference natives. 1 = the
 * natives + the route. 2 = verify (hardware and host); bits 4 = no route, 8 = no natives (diagnostics). Verify:
 *   (a) as sa2v_drawwrap.c: phase 1 the native with the REAL callees, every call leaving the set recorded (callee, registers,
 *       status / control word, the stack window, the globals 1A55840h / 1934768h..1934783h); phase 2 the TRANSLATED copy
 *       (cgt_*, callees renamed cgc_* / __remill_function_cgic / __remill_cgjp) on the restored state with each call checked
 *       against the record and its effect applied; registers, status word, stack window and globals compared; the game
 *       continues with the translated result (the native's on a mismatch). 0x41C620's cache path is not replayed
 *       ("skipped (cache)": its callees allocate and free).
 *   (b) the route first (real uploads), then the guest state, stack window, render-state block [1A557BCh]+258h..2E7h and the
 *       front end's vertex constants c40..c85 are put back and the reference native runs (real uploads); compared (field
 *       bits 0..4): EAX / EBX / EBP / ESI / EDI / ESP, the live stack [ESP after, entry + 40h), the render-state block,
 *       c40..c85, the status word; ECX / EDX counted on their own ("vol": after the COM call they hold the host thunk's
 *       values, which the reference path does not define either; dead in every caller). The dead stack below ESP is not
 *       compared. The game continues with the reference result.
 * CHUNKGLUE line: entries, verified, mismatches (field mask, first field + detail), skipped, desync; route calls / taken /
 * verified / mismatches. Live A/B (ab_live): chunk_glue 0/1. */
#include <stdint.h>
#include "sa2v_perdraw.h"   /* run.cfg perdraw= (SA2V_PD_CALL) */
#include "sa2v_guestcall.h" /* gc_return for the bounded invalid-material skip */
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
/* lean wrapper: the eight registers; the status word only in the bodies with FNSTSW (CG_SW 1: written back at calls and
 * the end); no x87 register is live across a call or at entry / exit in any of the six (gen.sh refuses x[] code) */
#define X86C_PROLOGUE \
    uint32_t eax = rd32(s + N_EAX), ecx = rd32(s + N_ECX), edx = rd32(s + N_EDX), ebx = rd32(s + N_EBX); \
    uint32_t ebp = rd32(s + N_EBP), esi = rd32(s + N_ESI), edi = rd32(s + N_EDI), esp = rd32(s + N_ESP); \
    uint32_t swbase = 0; unsigned top0 = 0; uint32_t ax_sw = 0; (void)ax_sw; (void)top0; \
    if (CG_SW) { uint16_t sw0_; memcpy(&sw0_, s + N_SW, 2); top0 = ((unsigned)sw0_ >> 11) & 7u; swbase = sw0_ & ~0x3800u; } \
    int fl_z = 0, fl_s = 0; (void)fl_z; (void)fl_s; (void)p24; (void)SELF; \
    const uint32_t fsbase = rd32(s + N_FSB); (void)fsbase;
#define CG_SW_OUT() do { if (CG_SW) { const uint16_t sw_ = (uint16_t)(swbase | (top0 << 11)); memcpy(s + N_SW, &sw_, 2); } } while (0)
#define CG_SW_IN() do { if (CG_SW) { uint16_t sw_; memcpy(&sw_, s + N_SW, 2); swbase = sw_ & ~0x3800u; } } while (0)
#define X86C_EPILOGUE \
    wr32(s + N_EAX, eax); wr32(s + N_ECX, ecx); wr32(s + N_EDX, edx); wr32(s + N_EBX, ebx); \
    wr32(s + N_EBP, ebp); wr32(s + N_ESI, esi); wr32(s + N_EDI, edi); wr32(s + N_ESP, esp); CG_SW_OUT();
/* FCOMP + FNSTSW as the translated code does them (sa2v_native_player.c X86C_FNSTSW): C0/C2/C3 into the state's flags; the
 * image (B/ES/SF of the status word, C1 and the exception flags as the state holds them, TOP) is also the new status word */
#define X86C_FNSTSW(fcc, d) ({ \
        u8 *f_ = s + N_SWF; const unsigned c_ = (fcc); \
        f_[1] = (u8)((c_ >> 8) & 1u); f_[5] = (u8)((c_ >> 10) & 1u); f_[7] = (u8)((c_ >> 14) & 1u); \
        const uint32_t i_ = (swbase & 0x80C0u) | c_ | (f_[3] & 1u) << 9 | (f_[9] & 1u) << 5 | (f_[11] & 1u) << 4 | \
            (f_[13] & 1u) << 3 | (f_[15] & 1u) << 2 | (f_[17] & 1u) << 1 | (f_[19] & 1u); \
        swbase = i_; i_ | (((top0 - (d)) & 7u) << 11); })

int sa2v_chunk_glue;   /* run.cfg chunk_glue= (main.c) / host env SA2V_CHUNK_GLUE: 1 = natives + route, 2 = verify */

/* Big Foot (level 60) diagnostic: the 3 Nov dump faults when 0x42C4D0 follows a material
 * pointer to guest offset 0x14000000. Log the first malformed chain before entering the
 * translated body so the next manual dump can identify which material-table entry supplied it.
 * This path is gated to that one stage and is silent for valid pointers. */
extern void (*sa2v_d3d9_diag_log)(const char *) __attribute__((weak));
static int cg_guest_range(uint32_t p, uint32_t n) {
    return p >= 0x00400000u && (uint64_t)p + n <= 0x0A000000u;
}
static unsigned cg_bigfoot_logged;
void sa2v_chunkglue_stage_reset(void) { cg_bigfoot_logged = 0; }
static int cg_trace_bigfoot_material(void *state, uint8_t *g) {
    if (rd16z(g + 0x01934B70u) != 60u) return 0;
    const uint32_t idx = rd32((u8 *)state + N_EAX) & 0x1FFFu;
    const uint32_t global = rd32(g + 0x02670544u);
    uint32_t table = 0, slot = 0, entry = 0, material = 0;
    const char *why = NULL;
    if (!cg_guest_range(global, 0x24u)) why = "global material base";
    else {
        const uint32_t list = rd32(g + global + 0x20u);
        if (!cg_guest_range(list, 4u)) why = "material list";
        else {
            table = rd32(g + list);
            const uint64_t wide_slot = (uint64_t)table + (uint64_t)idx * 12u + 8u;
            slot = (uint32_t)wide_slot;
            if (wide_slot > UINT32_MAX || !cg_guest_range(slot, 4u)) why = "material slot";
            else {
                entry = rd32(g + slot);
                if (!cg_guest_range(entry, 0x10u)) why = "material entry";
                else {
                    material = rd32(g + entry + 0x0Cu);
                    if (!cg_guest_range(material, 0x20u)) why = "material target";
                }
            }
        }
    }
    if (!why) return 0;
    if (cg_bigfoot_logged < 8u && &sa2v_d3d9_diag_log && sa2v_d3d9_diag_log) {
        char line[192];
        snprintf(line, sizeof line, "BIGFOOT material guard: %s idx=%u base=%08x table=%08x slot=%08x entry=%08x target=%08x",
                 why, idx, global, table, slot, entry, material);
        sa2v_d3d9_diag_log(line);
        ++cg_bigfoot_logged;
    }
    return 1;
}

/* ---- verify (chunk_glue=2) --------------------------------------------------------------------------------------------- */
enum { CG_SB = 4096, CG_WLO = 0x400, CG_WHI = 0x40, CG_WN = CG_WLO + CG_WHI, CG_MAXREC = 96, CG_MAXLV = 4, CG_GMAX = 0x200 };
/* the globals the set and its tail targets write (0x42C4D0: the material pointer [1A55840h] and the texture-stage record
 * 1934768h..1934780h; 0x42CA20's targets 0x42C170 / 0x42C0A0 / 0x42C030: the blend-mode cache [25EFE50h]; 0x41C620's target
 * 0x41C070: the pending primitive 1933EFCh..1933F14h, + the wrapper's [w+60h..+68h] (dyn below); 0x41C620 / 0x42CA20 write
 * only their frames otherwise) */
static const uint32_t cg_gl[][2] = {
    {0x1a55840u, 4u}, {0x1934768u, 0x1cu}, {0x25efe50u, 4u}, {0x1933efcu, 0x1cu},
};
typedef struct { uint32_t a, n; } cg_slot;
typedef struct {   /* one verify level (nested when a callee of the set re-enters it, e.g. 0x42D500 -> 0x41C070) */
    uint32_t e;                    /* ESP at entry: the window is [e - CG_WLO, e + CG_WHI) */
    cg_slot dyn[2]; unsigned ndyn; /* object fields the entry writes: 0x41C620 (its target 0x41C070) [w+60h..+68h] */
    unsigned gn;                   /* bytes of globals + object fields */
    int base, cur;                 /* this level's records: [base, top) ; replay cursor */
    int bad, skip;
} cg_lv;
typedef struct {
    uint32_t va, esp; int noreplay;
    uint32_t r_in[8]; uint16_t sw_in, cw_in;
    u8 w_in[CG_WN], g_in[CG_GMAX];
    u8 s_out[CG_SB], w_out[CG_WN], g_out[CG_GMAX];
} cg_rec;
static cg_rec *cg_r;          /* CG_MAXREC records (allocated at the first verify) */
static u8 *cg_snap;           /* per level: entry state / window / globals, phase-1 result state / window / globals */
enum { CG_SNAP = 2 * (CG_SB + CG_WN + CG_GMAX) };
static cg_lv cg_l[CG_MAXLV];
static int cg_nlv, cg_top;    /* active levels; next free record */
static int cg_rec_on;         /* phase 1 of the innermost level: record the calls leaving the set */
static int cg_replay;         /* phase 2 of the innermost level: cgc_* / __remill_function_cgic replay */
static uint32_t cg_n, cg_ver, cg_mism, cg_skip, cg_skip_ins, cg_skip_ovf, cg_skip_nest, cg_desync, cg_mfield, cg_first = 0xFFFFFFFFu, cg_first_d;
static const unsigned cg_F[8] = {N_EAX, N_ECX, N_EDX, N_EBX, N_EBP, N_ESI, N_EDI, N_ESP};

static void cg_gget(const cg_lv *L, const u8 *g, u8 *b) {
    unsigned k = 0;
    for (unsigned i = 0; i < sizeof cg_gl / sizeof cg_gl[0]; i++) { memcpy(b + k, g + cg_gl[i][0], cg_gl[i][1]); k += cg_gl[i][1]; }
    for (unsigned i = 0; i < L->ndyn; i++) { memcpy(b + k, g + L->dyn[i].a, L->dyn[i].n); k += L->dyn[i].n; }
}
static void cg_gput(const cg_lv *L, u8 *g, const u8 *b) {
    unsigned k = 0;
    for (unsigned i = 0; i < sizeof cg_gl / sizeof cg_gl[0]; i++) { memcpy(g + cg_gl[i][0], b + k, cg_gl[i][1]); k += cg_gl[i][1]; }
    for (unsigned i = 0; i < L->ndyn; i++) { memcpy(g + L->dyn[i].a, b + k, L->dyn[i].n); k += L->dyn[i].n; }
}
static void cg_bad(cg_lv *L, unsigned field, uint32_t detail) {
    if (!L->bad && cg_first == 0xFFFFFFFFu) { cg_first = field; cg_first_d = detail; }
    L->bad = 1; cg_mfield |= 1u << field;
}
static unsigned cg_diff(const u8 *a, const u8 *b, unsigned n) { unsigned k = 0; while (k < n && a[k] == b[k]) k++; return k; }
/* the callees whose effect cannot be replayed exactly by a later run: 0x41C620's display-list cache path ([1A5570Ah] != 0:
 * 0x41BE30 builds the cached element, 0x421030 / 0x422590 allocate the list sentinel and node, 0x4210A0 inserts into the map
 * at 1AF1860h, 0x7A5974 frees; a second run would store into freed heap): a level that recorded one is not run a second
 * time ("skipped (cache)"). The common path (flag 0: tail jump to 0x41C070) and 0x42C4D0 / 0x42CA20 are replayed. */
static int cg_noreplay(uint32_t va) { return va == 0x41be30u || va == 0x421030u || va == 0x422590u || va == 0x4210a0u || va == 0x7a5974u; }

/* phase 1: a call leaving the set (called with the state already holding the call's registers and ESP) */
static int cg_rec_pre(u8 *s, u8 *g, uint32_t va) {
    cg_lv *L = &cg_l[cg_nlv - 1];
    if (cg_top >= CG_MAXREC) { L->skip = 2; return -1; }
    cg_rec *r = &cg_r[cg_top++];
    r->va = va; r->esp = rd32(s + N_ESP); r->noreplay = cg_noreplay(va);
    if (r->noreplay && !L->skip) L->skip = 1;
    for (int i = 0; i < 8; i++) r->r_in[i] = rd32(s + cg_F[i]);
    memcpy(&r->sw_in, s + N_SW, 2); memcpy(&r->cw_in, s + N_CW, 2);
    memcpy(r->w_in, g + L->e - CG_WLO, CG_WN); cg_gget(L, g, r->g_in);
    return (int)(r - cg_r);
}
static void cg_rec_post(int k, u8 *s, u8 *g) {
    if (k < 0) return;
    cg_lv *L = &cg_l[cg_nlv - 1]; cg_rec *r = &cg_r[k];
    memcpy(r->s_out, s, CG_SB); memcpy(r->w_out, g + L->e - CG_WLO, CG_WN); cg_gget(L, g, r->g_out);
}
/* phase 2: the translated copy's call leaving the set: check it against the next record, apply its effect */
static void *cg_replay_call(u8 *s, u8 *g, uint32_t va) {
    cg_lv *L = &cg_l[cg_nlv - 1];
    if (L->cur >= cg_top || cg_r[L->cur].va != va) {   /* a different callee: the runs diverged; `ret` and stop replaying */
        cg_bad(L, 8, va); cg_desync++;
        wr32(s + N_ESP, rd32(s + N_ESP) + 4u); L->cur = cg_top + 1;
        return g;
    }
    cg_rec *r = &cg_r[L->cur++];
    for (int i = 0; i < 8; i++) if (rd32(s + cg_F[i]) != r->r_in[i]) {
        cg_bad(L, 4, (uint32_t)i | (va << 8));
#if !defined(__arm__)
        static int shown;
        if (shown++ < 8) { printf("CGVERIFY call %06x e %08x reg %d translated %08x native %08x\n", (unsigned)va, (unsigned)L->e, i, (unsigned)rd32(s + cg_F[i]), (unsigned)r->r_in[i]); fflush(stdout); }
#endif
        break;
    }
    if (memcmp(s + N_SW, &r->sw_in, 2) || memcmp(s + N_CW, &r->cw_in, 2)) cg_bad(L, 5, va);
    const uint32_t lo = L->e - CG_WLO, live = r->esp - lo;   /* the live stack: [ESP at the call, e + CG_WHI) */
    if (live <= CG_WN && memcmp(g + r->esp, r->w_in + live, CG_WN - live)) cg_bad(L, 6, live + cg_diff(g + r->esp, r->w_in + live, CG_WN - live));
    { u8 gb[CG_GMAX]; cg_gget(L, g, gb); if (memcmp(gb, r->g_in, L->gn)) cg_bad(L, 7, cg_diff(gb, r->g_in, L->gn)); }
    memcpy(s, r->s_out, CG_SB); memcpy(g + lo, r->w_out, CG_WN); cg_gput(L, g, r->g_out);
    return g;
}
/* the translated copies' external callees (tools/chunkglue: cgt_* objects link these in place of sub_X) */
static inline void *cg_ext(void *s, uint32_t pc, void *g, uint32_t va, gfn *fn) {
    if (cg_replay) return cg_replay_call((u8 *)s, (u8 *)g, va);
    if (cg_rec_on) { const int k = cg_rec_pre((u8 *)s, (u8 *)g, va); fn(s, pc, g); cg_rec_post(k, (u8 *)s, (u8 *)g); return g; }
    return fn(s, pc, g);
}

gfn nh_41c620, nh_42c4d0, nh_42ca20;
gfn cgt_41c620, cgt_42c4d0, cgt_42ca20;
void *__remill_jump(void *, uint32_t, void *);
/* the translated copies' indirect calls and jumps (the tail jumps 0x41C620 -> 0x41C070, 0x42CA20 -> 0x42C170 / 0x42C0A0 /
 * 0x42C030 go through these; no target is inside the set) */
/* The lifted 0x41C620 / 0x42CA20 contain their tail targets inline (the lifter follows the jumps), 0x41C070's jump table
 * included (__remill_jump to its case labels). So in verify the native's tail jump runs the translated copy of the target
 * (cgt_41c070 / cgt_42c170 / cgt_42c0a0 / cgt_42c030, callees renamed as the set's copies) with its calls recorded, and a
 * jump into 0x41C070's body enters cgt_41c070 at that pc in both phases: phase 2's inline copy then makes the same calls. */
gfn cgt_41c070, cgt_42c170, cgt_42c0a0, cgt_42c030;
void *__remill_function_cgic(void *s, uint32_t pc, void *g) {
    if (cg_replay) return cg_replay_call((u8 *)s, (u8 *)g, pc);
    if (cg_rec_on) { const int k = cg_rec_pre((u8 *)s, (u8 *)g, pc); __remill_function_call(s, pc, g); cg_rec_post(k, (u8 *)s, (u8 *)g); return g; }
    return __remill_function_call(s, pc, g);
}
void *__remill_cgjp(void *s, uint32_t pc, void *g) {
    if (pc - 0x41c070u < 0xbdu) return cgt_41c070(s, pc, g);   /* 0x41C070 .. 0x41C12C */
    if (cg_replay) return cg_replay_call((u8 *)s, (u8 *)g, pc);
    if (cg_rec_on) { const int k = cg_rec_pre((u8 *)s, (u8 *)g, pc); __remill_jump(s, pc, g); cg_rec_post(k, (u8 *)s, (u8 *)g); return g; }
    return __remill_jump(s, pc, g);
}
static inline __attribute__((always_inline)) void cg_tail(u8 *s, u8 *g, uint32_t va, gfn *fn) {
    if (__builtin_expect(cg_rec_on, 0)) {
        gfn *t = va == 0x41c070u ? cgt_41c070 : va == 0x42c170u ? cgt_42c170 : va == 0x42c0a0u ? cgt_42c0a0 : va == 0x42c030u ? cgt_42c030 : NULL;
        if (t) { t(s, va, g); return; }
        const int k = cg_rec_pre(s, g, va); fn(s, va, g); cg_rec_post(k, s, g); return;
    }
    fn(s, va, g);
}

static void *cg_verify(u8 *s, uint32_t pc, u8 *g, gfn *nat, gfn *tr, uint32_t va) {
    if (cg_replay || cg_nlv >= CG_MAXLV) { cg_skip++; cg_skip_nest++; return nat(s, pc, g); }   /* (no replayed callee re-enters the set; depth cap) */
    if (!cg_r) {
        cg_r = (cg_rec *)malloc(sizeof(cg_rec) * CG_MAXREC); cg_snap = (u8 *)malloc((size_t)CG_SNAP * CG_MAXLV);
        if (!cg_r || !cg_snap) { free(cg_r); free(cg_snap); cg_r = NULL; cg_snap = NULL; cg_skip++; return nat(s, pc, g); }
    }
    const int rec0 = cg_rec_on;
    cg_lv *L = &cg_l[cg_nlv++];
    memset(L, 0, sizeof *L);
    L->e = rd32(s + N_ESP); L->base = L->cur = cg_top;
    if (va == 0x41c620u) { const uint32_t w = rd32(g + 0x1a557c0u); if (w >= 0x10000u) { L->dyn[L->ndyn].a = w + 0x60u; L->dyn[L->ndyn++].n = 8u; } }
    L->gn = 0; for (unsigned i = 0; i < sizeof cg_gl / sizeof cg_gl[0]; i++) L->gn += cg_gl[i][1];
    for (unsigned i = 0; i < L->ndyn; i++) L->gn += L->dyn[i].n;
    u8 *S0 = cg_snap + (size_t)CG_SNAP * (cg_nlv - 1), *W0 = S0 + CG_SB, *G0 = W0 + CG_WN;
    u8 *S1 = G0 + CG_GMAX, *W1 = S1 + CG_SB, *G1 = W1 + CG_WN;
    const uint32_t lo = L->e - CG_WLO;
    memcpy(S0, s, CG_SB); memcpy(W0, g + lo, CG_WN); cg_gget(L, g, G0);
    /* phase 1: the native, real callees, recorded */
    cg_rec_on = 1;
    nat(s, pc, g);
    cg_rec_on = 0;
    if (L->skip) { cg_skip++; if (L->skip == 1) cg_skip_ins++; else cg_skip_ovf++; goto done; }   /* the native's result stands */
    memcpy(S1, s, CG_SB); memcpy(W1, g + lo, CG_WN); cg_gget(L, g, G1);
    /* phase 2: the translated copy on the entry state, the recorded calls replayed */
    memcpy(s, S0, CG_SB); memcpy(g + lo, W0, CG_WN); cg_gput(L, g, G0);
    cg_replay = 1;
    tr(s, pc, g);
    cg_replay = 0;
    if (L->cur != cg_top) cg_bad(L, 9, (uint32_t)(cg_top - L->cur));
#if !defined(__arm__) && defined(CG_DEBUG)
    if (L->cur != cg_top) { static int sh8; if (sh8++ < 6) { printf("CGDBG regs tr/nat:"); for (int i = 0; i < 8; i++) printf(" %08x/%08x", (unsigned)rd32(s + cg_F[i]), (unsigned)rd32(S1 + cg_F[i])); printf(" e %08x\n", (unsigned)L->e); } }
    if (L->cur != cg_top) { static int sh9; if (sh9++ < 6) { printf("CGDBG entry %06x records %d consumed %d:", (unsigned)va, cg_top - L->base, L->cur - L->base); for (int i = L->base; i < cg_top; i++) printf(" %06x", (unsigned)cg_r[i].va); printf("\n"); } }
#endif
    for (int i = 0; i < 8; i++) if (memcmp(s + cg_F[i], S1 + cg_F[i], 4)) { cg_bad(L, 0, (uint32_t)i); break; }
    if (memcmp(s + N_SW, S1 + N_SW, 2)) cg_bad(L, 1, rd16z(s + N_SW) | rd16z(S1 + N_SW) << 16);
    if (memcmp(g + lo, W1, CG_WN)) cg_bad(L, 2, cg_diff(g + lo, W1, CG_WN));
    { u8 gb[CG_GMAX]; cg_gget(L, g, gb); if (memcmp(gb, G1, L->gn)) cg_bad(L, 3, cg_diff(gb, G1, L->gn)); }
    cg_ver++;
    if (L->bad) {   /* continue with the native's result (its callees really ran) */
        cg_mism++;
        memcpy(s, S1, CG_SB); memcpy(g + lo, W1, CG_WN); cg_gput(L, g, G1);
#if !defined(__arm__)
        static int shown;
        if (shown++ < 8) { printf("CGVERIFY FAIL entry %06x fields 0x%x first %d+0x%x\n", (unsigned)va, (unsigned)cg_mfield, (int)cg_first, (unsigned)cg_first_d); fflush(stdout); }
#endif
    }
done:
    cg_top = L->base; cg_nlv--; cg_rec_on = rec0;
    return g;
}
static uint32_t cr_n[2], cr_taken[2], cr_ver[2], cr_mism[2], cr_vol, cr_sw, cr_mfield, cr_first = 0xFFFFFFFFu, cr_first_d, cr_na;   /* route counters ((b) below) */
void sa2v_chunkglue_dump(void (*out)(const char *)) {
    if (!sa2v_chunk_glue && !cg_ver && !cr_ver[0] && !cr_ver[1]) return;
    char b[400];
    snprintf(b, sizeof b, "CHUNKGLUE mode %d calls %u verify %u mism %u fields 0x%x first %d+0x%x skipped %u (cache %u full %u depth %u) desync %u"
             " | route 41f620 %u taken %u verify %u mism %u, 4241e0 %u taken %u verify %u mism %u, fields 0x%x first %d+0x%x vol %u sw %u na %u",
             sa2v_chunk_glue, (unsigned)cg_n, (unsigned)cg_ver, (unsigned)cg_mism, (unsigned)cg_mfield,
             cg_first == 0xFFFFFFFFu ? -1 : (int)cg_first, (unsigned)cg_first_d, (unsigned)cg_skip, (unsigned)cg_skip_ins, (unsigned)cg_skip_ovf, (unsigned)cg_skip_nest, (unsigned)cg_desync,
             (unsigned)cr_n[0], (unsigned)cr_taken[0], (unsigned)cr_ver[0], (unsigned)cr_mism[0], (unsigned)cr_n[1], (unsigned)cr_taken[1], (unsigned)cr_ver[1], (unsigned)cr_mism[1],
             (unsigned)cr_mfield, cr_first == 0xFFFFFFFFu ? -1 : (int)cr_first, (unsigned)cr_first_d, (unsigned)cr_vol, (unsigned)cr_sw, (unsigned)cr_na);
    out(b);
}
#if !defined(__arm__)
static void cg_out(const char *l) { printf("%s\n", l); fflush(stdout); }
extern int sa2v_d3d9_fe_fast __attribute__((weak)), sa2v_d3d9_defer_release __attribute__((weak)), sa2v_d3d9_lvl_cache __attribute__((weak));
__attribute__((constructor)) static void chunkglue_env(void) {
    const char *e = getenv("SA2V_CHUNK_GLUE"); if (e) sa2v_chunk_glue = atoi(e);
    if (getenv("SA2V_CG_FE") && atoi(getenv("SA2V_CG_FE"))) {   /* host verify with rc28's front-end keys (d3d_fe_fast=1 d3d_defer_release=1 d3d_lvl_cache=1) */
        if (&sa2v_d3d9_fe_fast) sa2v_d3d9_fe_fast = 1;
        if (&sa2v_d3d9_defer_release) sa2v_d3d9_defer_release = 1;
        if (&sa2v_d3d9_lvl_cache) sa2v_d3d9_lvl_cache = 1;
    }
}
__attribute__((destructor)) static void chunkglue_stats(void) { sa2v_chunkglue_dump(cg_out); }
#define CG_COUNT() do { cg_n++; if (cg_n % 65536u == 0) sa2v_chunkglue_dump(cg_out); } while (0)
#else
#define CG_COUNT() (cg_n++)
#endif

/* calls: inside the set (CALLN: the native directly) / leaving it (CALL, CALLI: as the translated code, recorded in verify) */
#define CG_OUT_(ret_) \
        wr32(g + esp - 4, (ret_)); \
        wr32(s + N_EAX, eax); wr32(s + N_ECX, ecx); wr32(s + N_EDX, edx); wr32(s + N_EBX, ebx); \
        wr32(s + N_EBP, ebp); wr32(s + N_ESI, esi); wr32(s + N_EDI, edi); wr32(s + N_ESP, esp - 4); CG_SW_OUT();
#define CG_IN_() \
        MARK(SELF); \
        eax = rd32(s + N_EAX); ecx = rd32(s + N_ECX); edx = rd32(s + N_EDX); ebx = rd32(s + N_EBX); \
        ebp = rd32(s + N_EBP); esi = rd32(s + N_ESI); edi = rd32(s + N_EDI); esp = rd32(s + N_ESP); CG_SW_IN();
#define CG_EXT_(call, va_) do { \
        if (__builtin_expect(cg_rec_on, 0)) { const int k_ = cg_rec_pre(s, g, (va_)); call; cg_rec_post(k_, s, g); } else { call; } \
    } while (0)
#define CALLN(fn, va, ret, d0, d1) do { _Static_assert((d0) == 0 && (d1) == 0, "x87 call"); CG_OUT_(ret) fn(s, (va), g); CG_IN_() } while (0)
#define CALL(fn, va, ret, d0, d1) do { _Static_assert((d0) == 0 && (d1) == 0, "x87 call"); CG_OUT_(ret) CG_EXT_(fn(s, (va), g), (va)); CG_IN_() } while (0)
#define CALLI(tv, ret, d0, d1) do { _Static_assert((d0) == 0 && (d1) == 0, "x87 call"); const uint32_t tgt_ = (tv); \
        CG_OUT_(ret) CG_EXT_(SA2V_PD_CALL(s, tgt_, g), tgt_); CG_IN_() } while (0)
/* tail jump (x86c X86C_TAIL): the registers handed over as at a call, no return address pushed (the callee returns to our
 * caller through the one at ESP), recorded in verify like a call; the body ends after it */
#define TAILJMP(fn, va) do { \
        wr32(s + N_EAX, eax); wr32(s + N_ECX, ecx); wr32(s + N_EDX, edx); wr32(s + N_EBX, ebx); \
        wr32(s + N_EBP, ebp); wr32(s + N_ESI, esi); wr32(s + N_EDI, edi); wr32(s + N_ESP, esp); CG_SW_OUT(); \
        cg_tail(s, g, (va), fn); CG_IN_() } while (0)


/* ---- (b) the 0x41F620 / 0x4241E0 route ------------------------------------------------------------------------------- */
int sa2v_cdw_route_41f620(void *state, void *memory);   /* sa2v_chunkdraw.c */
int sa2v_cdw_route_4241e0(void *state, void *memory);
int sa2v_cg_fe_vsf(int put, uint32_t reg, uint32_t n, float (*buf)[4]);
gfn n2_41f620, lg_4241e0;   /* the reference natives (sa2v_native_ninja2.c / sa2v_native_logic.c) */
enum { CR_LO = 0x400, CR_HI = 0x40, CR_WN = CR_LO + CR_HI, CR_RS = 0x258, CR_RSN = 0x90, CR_C0 = 0x28, CR_CN = 0x2E };
static int cr_in;      /* a route verify is running: the hooks entered under it go to the reference */
static u8 *cr_buf;
static void cr_bad(int *bad, unsigned field, uint32_t d) {
    if (!*bad && cr_first == 0xFFFFFFFFu) { cr_first = field; cr_first_d = d; }
    *bad = 1; cr_mfield |= 1u << field;
}
static void *cr_verify(u8 *s, uint32_t pc, u8 *g, int k, gfn *ref) {
    int (*route)(void *, void *) = k ? sa2v_cdw_route_4241e0 : sa2v_cdw_route_41f620;
    enum { BLK = CG_SB + CR_WN + CR_RSN + 16 * CR_CN };
    if (!cr_buf && !(cr_buf = (u8 *)malloc(2 * BLK))) { cr_na++; return ref(s, pc, g); }
    u8 *S0 = cr_buf, *W0 = S0 + CG_SB, *Q0 = W0 + CR_WN, *F0 = Q0 + CR_RSN;
    u8 *S1 = cr_buf + BLK, *W1 = S1 + CG_SB, *Q1 = W1 + CR_WN, *F1 = Q1 + CR_RSN;
    const uint32_t E = rd32(s + N_ESP), lo = E - CR_LO, rs = rd32(g + 0x1a557bcu);
    if (!sa2v_cg_fe_vsf(0, CR_C0, CR_CN, (float (*)[4])F0)) { cr_na++; return ref(s, pc, g); }
    memcpy(S0, s, CG_SB); memcpy(W0, g + lo, CR_WN); memcpy(Q0, g + rs + CR_RS, CR_RSN);
    cr_in = 1;
    if (!route(s, g)) { ref(s, pc, g); cr_in = 0; return g; }   /* not taken: the reference as with chunk_glue=0 */
    cr_taken[k]++;
    memcpy(S1, s, CG_SB); memcpy(W1, g + lo, CR_WN); memcpy(Q1, g + rs + CR_RS, CR_RSN); sa2v_cg_fe_vsf(0, CR_C0, CR_CN, (float (*)[4])F1);
    memcpy(s, S0, CG_SB); memcpy(g + lo, W0, CR_WN); memcpy(g + rs + CR_RS, Q0, CR_RSN); sa2v_cg_fe_vsf(1, CR_C0, CR_CN, (float (*)[4])F0);
    ref(s, pc, g);
    cr_in = 0;
    cr_ver[k]++;
    int bad = 0;
    static const unsigned keep[6] = {N_EAX, N_EBX, N_EBP, N_ESI, N_EDI, N_ESP};
    for (int i = 0; i < 6; i++) if (memcmp(s + keep[i], S1 + keep[i], 4)) { cr_bad(&bad, 0, (uint32_t)i); break; }
#if !defined(__arm__) && defined(CG_DEBUG)
    if (memcmp(s + N_EAX, S1 + N_EAX, 4)) { static int she; if (she++ < 8) printf("CGDBG route %d ret %08x eax ref %08x route %08x in %08x\n", k, (unsigned)rd32(g + E), (unsigned)rd32(s + N_EAX), (unsigned)rd32(S1 + N_EAX), (unsigned)rd32(S0 + N_EAX)); }
#endif
    if (memcmp(s + N_ECX, S1 + N_ECX, 4) || memcmp(s + N_EDX, S1 + N_EDX, 4)) cr_vol++;
    if (memcmp(s + N_SW, S1 + N_SW, 2)) {
        cr_sw++; cr_bad(&bad, 4, rd16z(s + N_SW) | rd16z(S1 + N_SW) << 16);
#if !defined(__arm__)
        static int shs; if (shs++ < 4) { printf("CGVERIFY ROUTE sw %s ret %08x ref %04x route %04x\n", k ? "4241e0" : "41f620", (unsigned)rd32(g + E), (unsigned)rd16z(s + N_SW), (unsigned)rd16z(S1 + N_SW)); fflush(stdout); }
#endif
    }
    const uint32_t e1 = rd32(s + N_ESP), live = e1 - lo;
    if (live <= CR_WN && memcmp(g + e1, W1 + live, CR_WN - live)) cr_bad(&bad, 1, live + cg_diff(g + e1, W1 + live, CR_WN - live));
    if (memcmp(g + rs + CR_RS, Q1, CR_RSN)) cr_bad(&bad, 2, cg_diff(g + rs + CR_RS, Q1, CR_RSN));
    { u8 F2[16 * CR_CN]; sa2v_cg_fe_vsf(0, CR_C0, CR_CN, (float (*)[4])F2); if (memcmp(F2, F1, sizeof F2)) cr_bad(&bad, 3, cg_diff(F2, F1, sizeof F2)); }
    if (bad) {
        cr_mism[k]++;
#if !defined(__arm__)
        static int shown;
        if (shown++ < 8) { printf("CGVERIFY ROUTE FAIL %s ret %08x fields 0x%x first %d+0x%x\n", k ? "4241e0" : "41f620", (unsigned)rd32(g + E), (unsigned)cr_mfield, (int)cr_first, (unsigned)cr_first_d); fflush(stdout); }
#endif
    }
    return g;
}
/* the hooks: every caller of 0x41F620 / 0x4241E0 (translated code, the dispatcher, chunkdraw's dcall fallback, n2_41f620) */
void *sub_41f620(void *state, uint32_t pc, void *memory) {
    const int m_ = sa2v_chunk_glue;
    if (!m_ || (m_ & 4) || cr_in) return n2_41f620(state, pc, memory);
    cr_n[0]++;
    if (m_ & 2) return cr_verify((u8 *)state, pc, (u8 *)memory, 0, n2_41f620);
    if (sa2v_cdw_route_41f620(state, memory)) { cr_taken[0]++; return memory; }
    return n2_41f620(state, pc, memory);
}
void *sub_4241e0(void *state, uint32_t pc, void *memory) {
    const int m_ = sa2v_chunk_glue;
    if (!m_ || (m_ & 4) || cr_in) return lg_4241e0(state, pc, memory);
    cr_n[1]++;
    if (m_ & 2) return cr_verify((u8 *)state, pc, (u8 *)memory, 1, lg_4241e0);
    if (sa2v_cdw_route_4241e0(state, memory)) { cr_taken[1]++; return memory; }
    return lg_4241e0(state, pc, memory);
}

/* ---- (a) the entries ------------------------------------------------------------------------------------------------ */
gfn tsx_41c620, tsx_42c4d0, tsx_42ca20;   /* the translated bodies, renamed */
#define CG_ENTRY(x) \
    void *sub_##x(void *state, uint32_t pc, void *memory) { \
        const int m_ = sa2v_chunk_glue; \
        if (!m_ || (m_ & 8)) return tsx_##x(state, pc, memory);   /* key off: one load, a test, a tail branch */ \
        if (__builtin_expect(pc != 0x##x##u, 0)) return cg_replay ? cgt_##x(state, pc, memory) : tsx_##x(state, pc, memory); \
        CG_COUNT(); \
        if (m_ & 2) return cg_verify((u8 *)state, pc, (u8 *)memory, nh_##x, cgt_##x, 0x##x##u); \
        return nh_##x(state, pc, memory); \
    }
CG_ENTRY(41c620)
CG_ENTRY(42ca20)
void *sub_42c4d0(void *state, uint32_t pc, void *memory) {
    /* Big Foot's broken material chain previously dereferenced 0x14000004 in translated code.
     * Skip only a malformed level-60 material callback; valid chains and all other stages keep the stock path. */
    if (cg_trace_bigfoot_material(state, (u8 *)memory))
        return gc_return(state, memory, 0);
    const int m_ = sa2v_chunk_glue;
    if (!m_ || (m_ & 8)) return tsx_42c4d0(state, pc, memory);
    if (__builtin_expect(pc != 0x42c4d0u, 0)) return cg_replay ? cgt_42c4d0(state, pc, memory) : tsx_42c4d0(state, pc, memory);
    CG_COUNT();
    if (m_ & 2) return cg_verify((u8 *)state, pc, (u8 *)memory, nh_42c4d0, cgt_42c4d0, 0x42c4d0u);
    return nh_42c4d0(state, pc, memory);
}

/* ==== generated by tools/chunkglue/gen.sh (do not edit below; regenerate) ==== */
gfn sub_41be30, sub_41c6f0, sub_421030, sub_4210a0, sub_422590, sub_4225d0, sub_70a520, sub_7a5974, sub_41fa60, sub_420480, sub_41c070, sub_42c170, sub_42c0a0, sub_42c030;
void *cgc_41be30(void *s, uint32_t pc, void *g) { return cg_ext(s, pc, g, 0x41be30u, sub_41be30); }
void *cgc_41c6f0(void *s, uint32_t pc, void *g) { return cg_ext(s, pc, g, 0x41c6f0u, sub_41c6f0); }
void *cgc_421030(void *s, uint32_t pc, void *g) { return cg_ext(s, pc, g, 0x421030u, sub_421030); }
void *cgc_4210a0(void *s, uint32_t pc, void *g) { return cg_ext(s, pc, g, 0x4210a0u, sub_4210a0); }
void *cgc_422590(void *s, uint32_t pc, void *g) { return cg_ext(s, pc, g, 0x422590u, sub_422590); }
void *cgc_4225d0(void *s, uint32_t pc, void *g) { return cg_ext(s, pc, g, 0x4225d0u, sub_4225d0); }
void *cgc_70a520(void *s, uint32_t pc, void *g) { return cg_ext(s, pc, g, 0x70a520u, sub_70a520); }
void *cgc_7a5974(void *s, uint32_t pc, void *g) { return cg_ext(s, pc, g, 0x7a5974u, sub_7a5974); }
void *cgc_41fa60(void *s, uint32_t pc, void *g) { return cg_ext(s, pc, g, 0x41fa60u, sub_41fa60); }
void *cgc_420480(void *s, uint32_t pc, void *g) { return cg_ext(s, pc, g, 0x420480u, sub_420480); }

/* guest 0x41C620 (x86c) */
#define CG_SW 0
static inline __attribute__((always_inline)) void body_41c620(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_41c620: COVX(0x41c620);
        /* 41c620 sub esp, 0x3c */
        const uint32_t t0 = (uint32_t)(esp - 0x3cu);
        const uint32_t t1 = esp;
        esp = t0;
        /* 41c623 push ebx */
        const uint32_t t2 = ebx;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 41c624 xor ebx, ebx */
        ebx = 0u;
        /* 41c626 push esi */
        const uint32_t t3 = esi;
        esp -= 4; wr32(gp(g, esp), t3);
        /* 41c627 push edi */
        const uint32_t t4 = edi;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 41c628 cmp byte ptr [0x1a5570a], bl */
        const uint32_t t5 = (uint32_t)g[(uint32_t)(0x1a5570au)];
        const uint32_t t6 = ((ebx >> 0) & 0xFFu);
        /* 41c62e je 0x41c6df */
        if ((uint8_t)t5 == (uint8_t)t6) {
        fl_z = (uint8_t)t5 == (uint8_t)t6; fl_s = ((int8_t)(uint8_t)(t5 - t6) < 0);
        goto L_41c6df;
        }
        fl_z = (uint8_t)t5 == (uint8_t)t6; fl_s = ((int8_t)(uint8_t)(t5 - t6) < 0);
        goto L_41c634;
        L_41c6df: COVX(0x41c6df);
        /* 41c6df pop edi */
        const uint32_t t7 = rd32(gp(g, esp));
        esp += 4;
        edi = t7;
        /* 41c6e0 pop esi */
        const uint32_t t8 = rd32(gp(g, esp));
        esp += 4;
        esi = t8;
        /* 41c6e1 pop ebx */
        const uint32_t t9 = rd32(gp(g, esp));
        esp += 4;
        ebx = t9;
        /* 41c6e2 add esp, 0x3c */
        const uint32_t t10 = (uint32_t)(esp + 0x3cu);
        esp = t10;
        /* 41c6e5 jmp 0x41c070 */
        TAILJMP(sub_41c070, 0x41c070u);
        goto out;
        L_41c634: COVX(0x41c634);
        /* 41c634 lea eax, [esp + 0xc] */
        eax = (uint32_t)(esp + 0xcu);
        /* 41c638 push 0x1 */
        const uint32_t t11 = 0x1u;
        esp -= 4; wr32(gp(g, esp), t11);
        /* 41c63a push eax */
        const uint32_t t12 = eax;
        esp -= 4; wr32(gp(g, esp), t12);
        /* 41c63b mov dword ptr [esp + 0x14], ebx */
        wr32((gp(g, esp) + 0x14), ebx);
        /* 41c63f mov dword ptr [esp + 0x18], ebx */
        wr32((gp(g, esp) + 0x18), ebx);
        /* 41c643 mov dword ptr [esp + 0x1c], ebx */
        wr32((gp(g, esp) + 0x1c), ebx);
        /* 41c647 mov dword ptr [esp + 0x20], ebx */
        wr32((gp(g, esp) + 0x20), ebx);
        /* 41c64b mov dword ptr [esp + 0x24], ebx */
        wr32((gp(g, esp) + 0x24), ebx);
        /* 41c64f mov dword ptr [esp + 0x28], ebx */
        wr32((gp(g, esp) + 0x28), ebx);
        /* 41c653 mov dword ptr [esp + 0x2c], ebx */
        wr32((gp(g, esp) + 0x2c), ebx);
        /* 41c657 call 0x41be30 */
        CALL(sub_41be30, 0x41be30u, 0x41c65cu, 0, 0);
        /* 41c65c add esp, 0x8 */
        const uint32_t t13 = (uint32_t)(esp + 0x8u);
        esp = t13;
        /* 41c65f lea ecx, [esp + 0x28] */
        ecx = (uint32_t)(esp + 0x28u);
        /* 41c663 push ecx */
        const uint32_t t14 = ecx;
        esp -= 4; wr32(gp(g, esp), t14);
        /* 41c664 call 0x421030 */
        CALL(sub_421030, 0x421030u, 0x41c669u, 0, 0);
        /* 41c669 mov eax, dword ptr [esp + 0x3c] */
        eax = rd32((gp(g, esp) + 0x3c));
        /* 41c66d lea edi, [eax + 0x4] */
        edi = (uint32_t)(eax + 0x4u);
        /* 41c670 lea edx, [esp + 0xc] */
        edx = (uint32_t)(esp + 0xcu);
        /* 41c674 mov dword ptr [esp + 0x44], ebx */
        wr32((gp(g, esp) + 0x44), ebx);
        /* 41c678 mov ecx, dword ptr [edi] */
        ecx = rd32(gp(g, edi));
        /* 41c67a push edx */
        const uint32_t t15 = edx;
        esp -= 4; wr32(gp(g, esp), t15);
        /* 41c67b push ecx */
        const uint32_t t16 = ecx;
        esp -= 4; wr32(gp(g, esp), t16);
        /* 41c67c push eax */
        const uint32_t t17 = eax;
        esp -= 4; wr32(gp(g, esp), t17);
        /* 41c67d call 0x422590 */
        CALL(sub_422590, 0x422590u, 0x41c682u, 0, 0);
        /* 41c682 lea ecx, [esp + 0x28] */
        ecx = (uint32_t)(esp + 0x28u);
        /* 41c686 mov esi, eax */
        esi = eax;
        /* 41c688 call 0x4225d0 */
        CALL(sub_4225d0, 0x4225d0u, 0x41c68du, 0, 0);
        /* 41c68d lea eax, [esp + 0x28] */
        eax = (uint32_t)(esp + 0x28u);
        /* 41c691 push eax */
        const uint32_t t18 = eax;
        esp -= 4; wr32(gp(g, esp), t18);
        /* 41c692 push ecx */
        const uint32_t t19 = ecx;
        esp -= 4; wr32(gp(g, esp), t19);
        /* 41c693 mov dword ptr [edi], esi */
        wr32(gp(g, edi), esi);
        /* 41c695 mov edx, dword ptr [esi + 0x4] */
        edx = rd32((gp(g, esi) + 0x4));
        /* 41c698 lea ecx, [esp + 0x54] */
        ecx = (uint32_t)(esp + 0x54u);
        /* 41c69c push ecx */
        const uint32_t t20 = ecx;
        esp -= 4; wr32(gp(g, esp), t20);
        /* 41c69d mov ecx, 0x1af1860 */
        ecx = 0x1af1860u;
        /* 41c6a2 mov dword ptr [edx], esi */
        wr32(gp(g, edx), esi);
        /* 41c6a4 call 0x4210a0 */
        CALL(sub_4210a0, 0x4210a0u, 0x41c6a9u, 0, 0);
        /* 41c6a9 add esp, 0x4 */
        const uint32_t t21 = (uint32_t)(esp + 0x4u);
        esp = t21;
        /* 41c6ac call 0x41c6f0 */
        CALL(sub_41c6f0, 0x41c6f0u, 0x41c6b1u, 0, 0);
        /* 41c6b1 lea esi, [esp + 0x28] */
        esi = (uint32_t)(esp + 0x28u);
        /* 41c6b5 call 0x70a520 */
        CALL(sub_70a520, 0x70a520u, 0x41c6bau, 0, 0);
        /* 41c6ba mov edx, dword ptr [esp + 0x3c] */
        edx = rd32((gp(g, esp) + 0x3c));
        /* 41c6be push edx */
        const uint32_t t22 = edx;
        esp -= 4; wr32(gp(g, esp), t22);
        /* 41c6bf call 0x7a5974 */
        CALL(sub_7a5974, 0x7a5974u, 0x41c6c4u, 0, 0);
        /* 41c6c4 mov eax, dword ptr [esp + 0x2c] */
        eax = rd32((gp(g, esp) + 0x2c));
        /* 41c6c8 add esp, 0x4 */
        const uint32_t t23 = (uint32_t)(esp + 0x4u);
        esp = t23;
        /* 41c6cb push eax */
        const uint32_t t24 = eax;
        esp -= 4; wr32(gp(g, esp), t24);
        /* 41c6cc mov dword ptr [esp + 0x40], ebx */
        wr32((gp(g, esp) + 0x40), ebx);
        /* 41c6d0 call 0x7a5974 */
        CALL(sub_7a5974, 0x7a5974u, 0x41c6d5u, 0, 0);
        /* 41c6d5 add esp, 0x4 */
        const uint32_t t25 = (uint32_t)(esp + 0x4u);
        esp = t25;
        /* 41c6d8 pop edi */
        const uint32_t t26 = rd32(gp(g, esp));
        esp += 4;
        edi = t26;
        /* 41c6d9 pop esi */
        const uint32_t t27 = rd32(gp(g, esp));
        esp += 4;
        esi = t27;
        /* 41c6da pop ebx */
        const uint32_t t28 = rd32(gp(g, esp));
        esp += 4;
        ebx = t28;
        /* 41c6db add esp, 0x3c */
        const uint32_t t29 = (uint32_t)(esp + 0x3cu);
        esp = t29;
        /* 41c6de ret  */
        esp += 4;
        goto out;
    
out:
    X86C_EPILOGUE
}
#undef CG_SW
void *nh_41c620(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory; const uint32_t SELF = 0x41C620U; MARK(SELF);
    body_41c620(s, g, SELF, 0);   /* no rounding: one body for both precision settings */
    return memory;
}
/* guest 0x42C4D0 (x86c) */
#define CG_SW 0
static inline __attribute__((always_inline)) void body_42c4d0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_42c4d0: COVX(0x42c4d0);
        /* 42c4d0 and eax, 0x1fff */
        const uint32_t t0 = (uint32_t)(eax & 0x1fffu);
        eax = t0;
        /* 42c4d5 push ebx */
        const uint32_t t1 = ebx;
        esp -= 4; wr32(gp(g, esp), t1);
        /* 42c4d6 lea ecx, [eax + 2*eax] */
        ecx = (uint32_t)(eax + 2*eax);
        /* 42c4d9 mov eax, dword ptr [0x2670544] */
        eax = rd32(g + (uint32_t)(0x2670544u));
        /* 42c4de push ebp */
        const uint32_t t2 = ebp;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 42c4df mov ebp, dword ptr [esp + 0xc] */
        ebp = rd32((gp(g, esp) + 0xc));
        /* 42c4e3 push esi */
        const uint32_t t3 = esi;
        esp -= 4; wr32(gp(g, esp), t3);
        /* 42c4e4 mov esi, dword ptr [eax + 0x20] */
        esi = rd32((gp(g, eax) + 0x20));
        /* 42c4e7 mov edx, dword ptr [esi] */
        edx = rd32(gp(g, esi));
        /* 42c4e9 add ecx, ecx */
        const uint32_t t4 = (uint32_t)(ecx + ecx);
        ecx = t4;
        /* 42c4eb add ecx, ecx */
        const uint32_t t5 = (uint32_t)(ecx + ecx);
        ecx = t5;
        /* 42c4ed mov eax, dword ptr [ecx + edx + 0x8] */
        eax = rd32(g + (uint32_t)(ecx + edx + 0x8u));
        /* 42c4f1 mov eax, dword ptr [eax + 0xc] */
        eax = rd32((gp(g, eax) + 0xc));
        /* 42c4f4 mov edx, dword ptr [eax + 0x1c] */
        edx = rd32((gp(g, eax) + 0x1c));
        /* 42c4f7 add eax, 0x4 */
        const uint32_t t6 = (uint32_t)(eax + 0x4u);
        eax = t6;
        /* 42c4fa push edi */
        const uint32_t t7 = edi;
        esp -= 4; wr32(gp(g, esp), t7);
        /* 42c4fb shr edx, 0x1f */
        const uint32_t t8 = (uint32_t)(edx >> 31);
        edx = t8;
        /* 42c4fe mov edi, 0x1 */
        edi = 0x1u;
        /* 42c503 mov dword ptr [0x1a55840], eax */
        wr32(g + (uint32_t)(0x1a55840u), eax);
        /* 42c508 mov ebx, edi */
        ebx = edi;
        /* 42c50a test ebp, 0x2000 */
        const uint32_t t9 = (ebp & 0x2000u);
        /* 42c510 je 0x42c516 */
        if (t9 == 0) {
        fl_z = t9 == 0; fl_s = ((int32_t)t9 < 0);
        goto L_42c516;
        }
        fl_z = t9 == 0; fl_s = ((int32_t)t9 < 0);
        goto L_42c512;
        L_42c516: COVX(0x42c516);
        /* 42c516 test ebp, 0x8000 */
        const uint32_t t10 = (ebp & 0x8000u);
        /* 42c51c je 0x42c523 */
        if (t10 == 0) {
        fl_z = t10 == 0; fl_s = ((int32_t)t10 < 0);
        goto L_42c523;
        }
        fl_z = t10 == 0; fl_s = ((int32_t)t10 < 0);
        goto L_42c51e;
        L_42c512: COVX(0x42c512);
        /* 42c512 xor ebx, ebx */
        ebx = 0u;
        /* 42c514 jmp 0x42c523 */
        fl_z = 0u == 0; fl_s = ((int32_t)0u < 0);
        goto L_42c523;
        L_42c523: COVX(0x42c523);
        /* 42c523 test ebp, 0x1000 */
        const uint32_t t11 = (ebp & 0x1000u);
        /* 42c529 je 0x42c52f */
        if (t11 == 0) {
        fl_z = t11 == 0; fl_s = ((int32_t)t11 < 0);
        goto L_42c52f;
        }
        fl_z = t11 == 0; fl_s = ((int32_t)t11 < 0);
        goto L_42c52b;
        L_42c51e: COVX(0x42c51e);
        /* 42c51e mov ebx, 0x2 */
        ebx = 0x2u;
        goto L_42c523;
        L_42c52f: COVX(0x42c52f);
        /* 42c52f test ebp, 0x4000 */
        const uint32_t t12 = (ebp & 0x4000u);
        /* 42c535 je 0x42c53c */
        if (t12 == 0) {
        fl_z = t12 == 0; fl_s = ((int32_t)t12 < 0);
        goto L_42c53c;
        }
        fl_z = t12 == 0; fl_s = ((int32_t)t12 < 0);
        goto L_42c537;
        L_42c52b: COVX(0x42c52b);
        /* 42c52b xor edi, edi */
        edi = 0u;
        /* 42c52d jmp 0x42c53c */
        fl_z = 0u == 0; fl_s = ((int32_t)0u < 0);
        goto L_42c53c;
        L_42c53c: COVX(0x42c53c);
        /* 42c53c test dword ptr [eax + 0x18], 0x8000 */
        const uint32_t t13 = (rd32((gp(g, eax) + 0x18)) & 0x8000u);
        /* 42c543 je 0x42c55e */
        if (t13 == 0) {
        fl_z = t13 == 0; fl_s = ((int32_t)t13 < 0);
        goto L_42c55e;
        }
        fl_z = t13 == 0; fl_s = ((int32_t)t13 < 0);
        goto L_42c545;
        L_42c537: COVX(0x42c537);
        /* 42c537 mov edi, 0x2 */
        edi = 0x2u;
        goto L_42c53c;
        L_42c55e: COVX(0x42c55e);
        /* 42c55e mov ecx, dword ptr [eax + 0x1c] */
        ecx = rd32((gp(g, eax) + 0x1c));
        /* 42c561 mov dword ptr [0x1934768], ecx */
        wr32(g + (uint32_t)(0x1934768u), ecx);
        /* 42c567 mov dword ptr [0x1934780], 0xffffffff */
        wr32(g + (uint32_t)(0x1934780u), 0xffffffffu);
        goto L_42c571;
        L_42c545: COVX(0x42c545);
        /* 42c545 mov esi, dword ptr [esi] */
        esi = rd32(gp(g, esi));
        /* 42c547 mov ecx, dword ptr [ecx + esi + 0x8] */
        ecx = rd32(g + (uint32_t)(ecx + esi + 0x8u));
        /* 42c54b mov ecx, dword ptr [ecx + 0x8] */
        ecx = rd32((gp(g, ecx) + 0x8));
        /* 42c54e mov eax, dword ptr [eax + 0x1c] */
        eax = rd32((gp(g, eax) + 0x1c));
        /* 42c551 mov dword ptr [0x1934768], eax */
        wr32(g + (uint32_t)(0x1934768u), eax);
        /* 42c556 mov dword ptr [0x1934780], ecx */
        wr32(g + (uint32_t)(0x1934780u), ecx);
        /* 42c55c jmp 0x42c571 */
        goto L_42c571;
        L_42c571: COVX(0x42c571);
        /* 42c571 mov eax, 0x1 */
        eax = 0x1u;
        /* 42c576 mov dword ptr [0x1934774], eax */
        wr32(g + (uint32_t)(0x1934774u), eax);
        /* 42c57b mov dword ptr [0x1934778], eax */
        wr32(g + (uint32_t)(0x1934778u), eax);
        /* 42c580 xor eax, eax */
        eax = 0u;
        /* 42c582 test edx, edx */
        const uint32_t t14 = (edx & edx);
        /* 42c584 setne al */
        eax = (eax & ~(0xFFu << 0)) | ((((uint32_t)!(t14 == 0)) & 0xFFu) << 0);
        /* 42c587 mov dword ptr [0x1934770], edi */
        wr32(g + (uint32_t)(0x1934770u), edi);
        /* 42c58d push 0x0 */
        const uint32_t t15 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t15);
        /* 42c58f mov edi, 0x1934768 */
        edi = 0x1934768u;
        /* 42c594 mov dword ptr [0x193476c], ebx */
        wr32(g + (uint32_t)(0x193476cu), ebx);
        /* 42c59a mov dword ptr [0x193477c], eax */
        wr32(g + (uint32_t)(0x193477cu), eax);
        /* 42c59f call 0x41fa60 */
        CALL(sub_41fa60, 0x41fa60u, 0x42c5a4u, 0, 0);
        /* 42c5a4 add esp, 0x4 */
        const uint32_t t16 = (uint32_t)(esp + 0x4u);
        esp = t16;
        /* 42c5a7 pop edi */
        const uint32_t t17 = rd32(gp(g, esp));
        esp += 4;
        edi = t17;
        /* 42c5a8 pop esi */
        const uint32_t t18 = rd32(gp(g, esp));
        esp += 4;
        esi = t18;
        /* 42c5a9 pop ebp */
        const uint32_t t19 = rd32(gp(g, esp));
        esp += 4;
        ebp = t19;
        /* 42c5aa pop ebx */
        const uint32_t t20 = rd32(gp(g, esp));
        esp += 4;
        ebx = t20;
        /* 42c5ab ret  */
        esp += 4;
        goto out;
    
out:
    X86C_EPILOGUE
}
#undef CG_SW
void *nh_42c4d0(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory; const uint32_t SELF = 0x42C4D0U; MARK(SELF);
    body_42c4d0(s, g, SELF, 0);   /* no rounding: one body for both precision settings */
    return memory;
}
/* guest 0x42CA20 (x86c) */
#define CG_SW 0
static inline __attribute__((always_inline)) void body_42ca20(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_42ca20: COVX(0x42ca20);
        /* 42ca20 cmp byte ptr [0x1a55832], 0x0 */
        const uint32_t t0 = (uint32_t)g[(uint32_t)(0x1a55832u)];
        const uint32_t t1 = 0x0u;
        /* 42ca27 push ebx */
        const uint32_t t2 = ebx;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 42ca28 mov bl, byte ptr [esp + 0x8] */
        ebx = (ebx & ~(0xFFu << 0)) | ((((uint32_t)g[(uint32_t)(esp + 0x8u)]) & 0xFFu) << 0);
        /* 42ca2c push ebp */
        const uint32_t t3 = ebp;
        esp -= 4; wr32(gp(g, esp), t3);
        /* 42ca2d je 0x42ca36 */
        if ((uint8_t)t0 == (uint8_t)t1) {
        fl_z = (uint8_t)t0 == (uint8_t)t1; fl_s = ((int8_t)(uint8_t)(t0 - t1) < 0);
        goto L_42ca36;
        }
        fl_z = (uint8_t)t0 == (uint8_t)t1; fl_s = ((int8_t)(uint8_t)(t0 - t1) < 0);
        goto L_42ca2f;
        L_42ca36: COVX(0x42ca36);
        /* 42ca36 mov eax, 0x0 */
        eax = 0x0u;
        /* 42ca3b test bl, -0x78 */
        const uint32_t t4 = (((ebx >> 0) & 0xFFu) & 0xffffff88u);
        /* 42ca3e setne al */
        eax = (eax & ~(0xFFu << 0)) | ((((uint32_t)!(t4 == 0)) & 0xFFu) << 0);
        /* 42ca41 mov ebp, eax */
        ebp = eax;
        fl_z = t4 == 0; fl_s = ((int8_t)t4 < 0);
        goto L_42ca43;
        L_42ca2f: COVX(0x42ca2f);
        /* 42ca2f mov ebp, 0x1 */
        ebp = 0x1u;
        /* 42ca34 jmp 0x42ca43 */
        goto L_42ca43;
        L_42ca43: COVX(0x42ca43);
        /* 42ca43 mov eax, dword ptr [0x25f0264] */
        eax = rd32(g + (uint32_t)(0x25f0264u));
        /* 42ca48 push esi */
        const uint32_t t5 = esi;
        esp -= 4; wr32(gp(g, esp), t5);
        /* 42ca49 mov esi, eax */
        esi = eax;
        /* 42ca4b shr esi, 0xb */
        const uint32_t t6 = (uint32_t)(esi >> 11);
        esi = t6;
        /* 42ca4e and esi, 0x7 */
        const uint32_t t7 = (uint32_t)(esi & 0x7u);
        esi = t7;
        /* 42ca51 cmp byte ptr [0x1a55833], 0x1 */
        const uint32_t t8 = (uint32_t)g[(uint32_t)(0x1a55833u)];
        const uint32_t t9 = 0x1u;
        /* 42ca58 push edi */
        const uint32_t t10 = edi;
        esp -= 4; wr32(gp(g, esp), t10);
        /* 42ca59 jne 0x42ca62 */
        if ((uint8_t)t8 != (uint8_t)t9) {
        fl_z = (uint8_t)t8 == (uint8_t)t9; fl_s = ((int8_t)(uint8_t)(t8 - t9) < 0);
        goto L_42ca62;
        }
        fl_z = (uint8_t)t8 == (uint8_t)t9; fl_s = ((int8_t)(uint8_t)(t8 - t9) < 0);
        goto L_42ca5b;
        L_42ca62: COVX(0x42ca62);
        /* 42ca62 shr eax, 0x8 */
        const uint32_t t11 = (uint32_t)(eax >> 8);
        eax = t11;
        /* 42ca65 and eax, 0x7 */
        const uint32_t t12 = (uint32_t)(eax & 0x7u);
        eax = t12;
        fl_z = t12 == 0; fl_s = ((int32_t)t12 < 0);
        goto L_42ca68;
        L_42ca5b: COVX(0x42ca5b);
        /* 42ca5b mov eax, 0x3 */
        eax = 0x3u;
        /* 42ca60 jmp 0x42ca68 */
        goto L_42ca68;
        L_42ca68: COVX(0x42ca68);
        /* 42ca68 push ebp */
        const uint32_t t13 = ebp;
        esp -= 4; wr32(gp(g, esp), t13);
        /* 42ca69 mov edi, eax */
        edi = eax;
        /* 42ca6b call 0x420480 */
        CALL(sub_420480, 0x420480u, 0x42ca70u, 0, 0);
        /* 42ca70 add esp, 0x4 */
        const uint32_t t14 = (uint32_t)(esp + 0x4u);
        esp = t14;
        /* 42ca73 pop edi */
        const uint32_t t15 = rd32(gp(g, esp));
        esp += 4;
        edi = t15;
        /* 42ca74 pop esi */
        const uint32_t t16 = rd32(gp(g, esp));
        esp += 4;
        esi = t16;
        /* 42ca75 cmp ebp, 0x3 */
        const uint32_t t17 = ebp;
        const uint32_t t18 = 0x3u;
        /* 42ca78 jne 0x42ca81 */
        if (t17 != t18) {
        fl_z = (uint32_t)t17 == (uint32_t)t18; fl_s = ((int32_t)(uint32_t)(t17 - t18) < 0);
        goto L_42ca81;
        }
        fl_z = (uint32_t)t17 == (uint32_t)t18; fl_s = ((int32_t)(uint32_t)(t17 - t18) < 0);
        goto L_42ca7a;
        L_42ca81: COVX(0x42ca81);
        /* 42ca81 cmp ebp, 0x1 */
        const uint32_t t19 = ebp;
        const uint32_t t20 = 0x1u;
        /* 42ca84 jne 0x42cac0 */
        if (t19 != t20) {
        fl_z = (uint32_t)t19 == (uint32_t)t20; fl_s = ((int32_t)(uint32_t)(t19 - t20) < 0);
        goto L_42cac0;
        }
        fl_z = (uint32_t)t19 == (uint32_t)t20; fl_s = ((int32_t)(uint32_t)(t19 - t20) < 0);
        goto L_42ca86;
        L_42ca7a: COVX(0x42ca7a);
        /* 42ca7a pop ebp */
        const uint32_t t21 = rd32(gp(g, esp));
        esp += 4;
        ebp = t21;
        /* 42ca7b pop ebx */
        const uint32_t t22 = rd32(gp(g, esp));
        esp += 4;
        ebx = t22;
        /* 42ca7c jmp 0x42c170 */
        TAILJMP(sub_42c170, 0x42c170u);
        goto out;
        L_42cac0: COVX(0x42cac0);
        /* 42cac0 pop ebp */
        const uint32_t t23 = rd32(gp(g, esp));
        esp += 4;
        ebp = t23;
        /* 42cac1 pop ebx */
        const uint32_t t24 = rd32(gp(g, esp));
        esp += 4;
        ebx = t24;
        /* 42cac2 jmp 0x42c030 */
        TAILJMP(sub_42c030, 0x42c030u);
        goto out;
        L_42ca86: COVX(0x42ca86);
        /* 42ca86 test bl, bl */
        const uint32_t t25 = (((ebx >> 0) & 0xFFu) & ((ebx >> 0) & 0xFFu));
        /* 42ca88 js 0x42ca7a */
        if (((int8_t)t25 < 0)) {
        fl_z = t25 == 0; fl_s = ((int8_t)t25 < 0);
        goto L_42ca7a;
        }
        fl_z = t25 == 0; fl_s = ((int8_t)t25 < 0);
        goto L_42ca8a;
        L_42ca8a: COVX(0x42ca8a);
        /* 42ca8a mov eax, dword ptr [0x25f0264] */
        eax = rd32(g + (uint32_t)(0x25f0264u));
        /* 42ca8f mov ecx, eax */
        ecx = eax;
        /* 42ca91 and ecx, 0x3800 */
        const uint32_t t26 = (uint32_t)(ecx & 0x3800u);
        ecx = t26;
        /* 42ca97 cmp ecx, 0x800 */
        const uint32_t t27 = ecx;
        const uint32_t t28 = 0x800u;
        /* 42ca9d je 0x42ca7a */
        if (t27 == t28) {
        fl_z = (uint32_t)t27 == (uint32_t)t28; fl_s = ((int32_t)(uint32_t)(t27 - t28) < 0);
        goto L_42ca7a;
        }
        fl_z = (uint32_t)t27 == (uint32_t)t28; fl_s = ((int32_t)(uint32_t)(t27 - t28) < 0);
        goto L_42ca9f;
        L_42ca9f: COVX(0x42ca9f);
        /* 42ca9f and eax, 0x700 */
        const uint32_t t29 = (uint32_t)(eax & 0x700u);
        eax = t29;
        /* 42caa4 cmp eax, 0x100 */
        const uint32_t t30 = eax;
        const uint32_t t31 = 0x100u;
        /* 42caa9 je 0x42ca7a */
        if (t30 == t31) {
        fl_z = (uint32_t)t30 == (uint32_t)t31; fl_s = ((int32_t)(uint32_t)(t30 - t31) < 0);
        goto L_42ca7a;
        }
        fl_z = (uint32_t)t30 == (uint32_t)t31; fl_s = ((int32_t)(uint32_t)(t30 - t31) < 0);
        goto L_42caab;
        L_42caab: COVX(0x42caab);
        /* 42caab mov eax, dword ptr [0x1a55840] */
        eax = rd32(g + (uint32_t)(0x1a55840u));
        /* 42cab0 test eax, eax */
        const uint32_t t32 = (eax & eax);
        /* 42cab2 je 0x42ca7a */
        if (t32 == 0) {
        fl_z = t32 == 0; fl_s = ((int32_t)t32 < 0);
        goto L_42ca7a;
        }
        fl_z = t32 == 0; fl_s = ((int32_t)t32 < 0);
        goto L_42cab4;
        L_42cab4: COVX(0x42cab4);
        /* 42cab4 cmp dword ptr [eax], 0xe */
        const uint32_t t33 = rd32(gp(g, eax));
        const uint32_t t34 = 0xeu;
        /* 42cab7 jne 0x42ca7a */
        if (t33 != t34) {
        fl_z = (uint32_t)t33 == (uint32_t)t34; fl_s = ((int32_t)(uint32_t)(t33 - t34) < 0);
        goto L_42ca7a;
        }
        fl_z = (uint32_t)t33 == (uint32_t)t34; fl_s = ((int32_t)(uint32_t)(t33 - t34) < 0);
        goto L_42cab9;
        L_42cab9: COVX(0x42cab9);
        /* 42cab9 pop ebp */
        const uint32_t t35 = rd32(gp(g, esp));
        esp += 4;
        ebp = t35;
        /* 42caba pop ebx */
        const uint32_t t36 = rd32(gp(g, esp));
        esp += 4;
        ebx = t36;
        /* 42cabb jmp 0x42c0a0 */
        TAILJMP(sub_42c0a0, 0x42c0a0u);
        goto out;
    
out:
    X86C_EPILOGUE
}
#undef CG_SW
void *nh_42ca20(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory; const uint32_t SELF = 0x42CA20U; MARK(SELF);
    body_42ca20(s, g, SELF, 0);   /* no rounding: one body for both precision settings */
    return memory;
}
