/* sa2v_deformnat.c: faster exact native of the vertex deformer 0x4479E0 for its type 0x12 (Sonic's spine jiggle:
 * 509 vertices, one call per game tick, 0.392 ms per call on the Vita), behind run.cfg deform_nat= (host env
 * SA2V_DEFORM_NAT). Deform helper 2026-10-28, work/fps-helpers-20261028/deform/RESULT.md.
 *
 * What 0x4479E0 type 0x12 does (disassembly 0x4496C5..0x449B56): phase +0x400, amplitude x0.99, countdown, then per
 * vertex dst = w * dst_old + (1 - w) * f(src, phase) for x and y (a recursive filter: state across calls), z fresh.
 *
 * The body (sa2v_deformnat_gen.h) is the existing x86c-generated native of sa2v_native_logic.c (instruction by
 * instruction, x87 PC24 / PC53 rounding as the translated code), transformed by
 * work/fps-helpers-20261028/deform/gen_deform.py: entered at case 0x12 only, the function's own 0x6C-byte stack frame
 * kept in a local array (synced to guest memory around guest calls and at exit), the inline njSin / njCos, constant
 * x87 hand-over indices, and the main win: PC24 rounding as (double)(float)v without the range test (on the Vita GCC
 * made that test three vcmpe + vmrs per rounded operation, ~35 per vertex). (double)(float)v equals the translated
 * code's 24-bit rounding unless the conversion overflows or underflows inexactly, which raises the FP unit's sticky
 * flags: checked before each guest call and at the end; then the call is redone with the generated native from a
 * snapshot (0 times in 3 x 1200-frame City Escape runs). Proven bit-identical to the translated code at CW 0x7F / 0x27F /
 * 0x37F by work/fps-helpers-20261028/deform/deform_diff.sh (wild and game-like data, mutants caught).
 *
 * Key: run.cfg deform_nat=1 (default 0 = the generated native, unchanged: one load and a branch per call, once a tick).
 * Link: sa2v_native_logic.c is compiled with -Dsub_4479e0=dfm_4479e0 (its generated native, unchanged), so this
 * file's sub_4479e0 is what the translated callers reach (host: work/fps-helpers-20261028/deform/build_rail.sh;
 * Vita CMake: set_source_files_properties(native/sa2v_native_logic.c PROPERTIES COMPILE_DEFINITIONS
 * sub_4479e0=dfm_4479e0)). */
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#if defined(__ARM_NEON)
#include <arm_neon.h>
#endif
/* the FP unit's sticky overflow / underflow flags (step 4 of gen_deform.py: the cheap PC24 rounding is exact unless one
 * of them is raised): host MXCSR OE (bit 3) / UE (bit 4), Vita FPSCR OFC (bit 2) / UFC (bit 3) */
#if defined(__arm__)
#define DFR_FMASK 0x0Cu
static inline uint32_t dfr_csr(void) { uint32_t f; __asm__ volatile("vmrs %0, fpscr" : "=r"(f) :: "memory"); return f; }
static inline void dfr_setcsr(uint32_t f) { __asm__ volatile("vmsr fpscr, %0" :: "r"(f) : "memory"); }
#else
#include <xmmintrin.h>
#define DFR_FMASK 0x18u
static inline uint32_t dfr_csr(void) { __asm__ volatile("" ::: "memory"); const uint32_t f = _mm_getcsr(); __asm__ volatile("" ::: "memory"); return f; }
static inline void dfr_setcsr(uint32_t f) { __asm__ volatile("" ::: "memory"); _mm_setcsr(f); __asm__ volatile("" ::: "memory"); }
#endif
extern int sa2v_r24x __attribute__((weak));
static inline int dfr_lean(void) { return &sa2v_r24x && sa2v_r24x == 3; }
static inline int dfr_flags(void) { if (__builtin_expect(dfr_lean(), 0)) return 0; return (dfr_csr() & DFR_FMASK) != 0; }
/* deform job (run.cfg deform_job=, docs/DEFORM_JOB.md): the hook at the vertex loop's first entry (tools/deformjob/
 * gen_dfj.py put DFJ_ENTRY() there). When the wrapper armed this call, vertices 0..n-2 go to the core-3 job and the body
 * runs only the last one, so every register, flag word and frame byte main leaves is the inline value (the loop's
 * iterations share only loop invariants: x[0..4] and frame slots the loop never writes; VERIFIED by gen_dfj.py's copy and
 * by deform_job=2). Locals pass by value: no address of a hot-loop register escapes. */
static int dfj_arm;
static uint32_t dfj_entry(uint8_t *g, const uint8_t *fr, uint32_t fr_base, uint32_t esp, uint32_t ebx, uint32_t esi, uint32_t ecx,
                          double x0, double x1, double x2, double x3, double x4, uint16_t sw0, int p24);
#define DFJ_ENTRY() do { if (__builtin_expect(dfj_arm, 0)) { \
        const uint32_t k_ = dfj_entry(g, fr, fr_base, esp, ebx, esi, ecx, x[0], x[1], x[2], x[3], x[4], sw0, p24); \
        ebx += 0x18u * k_; esi += 0x18u * k_; ecx -= k_; } } while (0)
/* dfj_hunt (run.cfg dfj_hunt=, branch dfjhunt 2026-11-15; docs/DFJ_HUNT.md): the same hand-over for the hunters' vertex loops, type 0x0F
 * (Knuckles, nat2 body) and 0x11 (Rouge, nat3 body), both counter ECX. tools/deformjob/gen_dfj2.py put DFJ_ENTRY_0F / _11 at the
 * loops' first entries; dfjh_arm = 1 / 2 is set by dfjh_call for an eligible call only. The tail (the vertices main keeps) is the last vertex. */
static uint32_t dfjh_T1 = 1, dfjh_tw_pend = 1;   /* type 0x0F: the tail (vertices main keeps) and whether the posted call's tail wrote the path-dependent slot */
static int dfjh_arm;
static uint32_t dfjh_tw;   /* path-dependent frame-slot writes of the main-side body (gen_dfj2.py: DFJH_TW before them) */
#define DFJH_TW() (dfjh_tw++)
#if !defined(__arm__)
static int dfjh_mut;   /* host mutants SA2V_DFJ_MUT (verify must catch): 1 every 16th job vertex not run, 2 one output bit flipped now and then, 3 every 13th output word not written back, 4 the type 0x0F tail 1 and never grown (the path-dependent frame slot ends differently: stack mismatch + stackdev) */
#endif
static uint32_t dfjh_entry(int ty, uint8_t *g, const uint8_t *fr, uint32_t fr_base, uint32_t esp, uint32_t ebx, uint32_t esi, uint32_t cnt,
                           double x0, double x1, double x2, double x3, double x4, double x5, uint16_t sw0, int p24);
/* relax_deform=1 (docs/RELAX_OPTIONS.md): the hunters' vertex loops (types 0x0F / 0x11; outputs read only by the display callbacks, DFJ_HUNT.md) are skipped on
 * every tick of a frame except the last ([0x1DEB510] = tick index, [0x1DEB50C] = ticks this frame, sa2v_frameskip.c). The prologue (phase / amplitude /
 * countdown) still runs each tick; the next full loop blends from the old destination. Visual only. */
extern int sa2v_relax_deform;
uint32_t sa2v_relax_def_seen[4], sa2v_relax_def_skip[4];
static inline int relax_def_skip(const uint8_t *g, int ty) {
    sa2v_relax_def_seen[ty]++;
    uint32_t n, k; memcpy(&n, g + 0x01DEB50Cu, 4); memcpy(&k, g + 0x01DEB510u, 4);
    if (n < 2u || n > 16u || k + 1u >= n) return 0;
    sa2v_relax_def_skip[ty]++;
    return 1;
}
#define RELAX_DEF_SKIP(ty) do { if (__builtin_expect(sa2v_relax_deform, 0) && relax_def_skip(g, (ty))) { dfjh_arm = 0; goto L_4482e5; } } while (0)
#define DFJ_ENTRY_0F() do { RELAX_DEF_SKIP(1); if (__builtin_expect(dfjh_arm == 1, 0)) { \
        const uint32_t k_ = dfjh_entry(1, g, fr, fr_base, esp, ebx, esi, ecx, x[0], x[1], x[2], x[3], x[4], 0.0, sw0, p24); \
        ebx += 0x18u * k_; esi += 0x18u * k_; ecx -= k_; } } while (0)
#define DFJ_ENTRY_11() do { RELAX_DEF_SKIP(2); if (__builtin_expect(dfjh_arm == 2, 0)) { \
        const uint32_t k_ = dfjh_entry(2, g, fr, fr_base, esp, ebx, esi, ecx, x[0], x[1], x[2], x[3], x[4], 0.0, sw0, p24); \
        ebx += 0x18u * k_; esi += 0x18u * k_; ecx -= k_; } } while (0)
#define DFJ_ENTRY_13() do { RELAX_DEF_SKIP(3); if (__builtin_expect(dfjh_arm == 3, 0)) { \
        const uint32_t k_ = dfjh_entry(3, g, fr, fr_base, esp, ebx, esi, ecx, x[0], x[1], x[2], x[3], x[4], x[5], sw0, p24); \
        ebx += 0x18u * k_; esi += 0x18u * k_; ecx -= k_; } } while (0)
#include "sa2v_deformnat_gen.h"
#ifndef SA2V_DFM2_GEN   /* the difftest mutants (tools/deform/deform_diff.sh) point it at a mutated copy */
#define SA2V_DFM2_GEN "sa2v_deformnat2_gen.h"
#endif
#include SA2V_DFM2_GEN   /* body_dfm2: types 0x0F / 0x13 (deform_nat2=, tools/deform/gen_deform.py --types 0f,13) */
#ifndef SA2V_DFM3_GEN
#define SA2V_DFM3_GEN "sa2v_deformnat3_gen.h"
#endif
#include SA2V_DFM3_GEN   /* body_dfm3: types 0x11 / 0x0D / 0x00 (deform_nat3=, gen_deform.py --types 11,0d,00 --fn body_dfm3 --key deform_nat3) */

gfn dfm_4479e0;    /* the generated native (sa2v_native_logic.c, renamed at compile time) */
int sa2v_deform_nat;   /* run.cfg deform_nat= (main.c) / host env SA2V_DEFORM_NAT */
int sa2v_deform_job;   /* run.cfg deform_job= (main.c) / host env SA2V_DEFORM_JOB: 0 off, 1 core-3 job, 2 verify */
int sa2v_deform_nat2;   /* run.cfg deform_nat2= (main.c) / host env SA2V_DEFORM_NAT2: 0 off, 1 fast native also for types 0x0F / 0x13, 2 verify */
int sa2v_dfj_hunt;   /* run.cfg dfj_hunt= (main.c) / host env SA2V_DFJ_HUNT: 0 off, 1 core-3 job for the hunters' types 0x0F (nat2) / 0x11 (nat3), 2 verify */
int sa2v_deform_nat3;   /* run.cfg deform_nat3= (main.c) / host env SA2V_DEFORM_NAT3: 0 off, 1 fast native for types 0x11 / 0x0D / 0x00, 2 verify */

#ifndef DFR_MUTANT_NOFALLBACK
#define DFR_MUTANT_NOFALLBACK 0   /* difftest self-check only: 1 = never fall back (must fail on the tiny-value cases) */
#endif
uint32_t sa2v_deform_slow;
volatile uint32_t sa2v_dfj_ticket;   /* != 0: the posted deform job, not joined yet (read by the object-pass wrapper) */
enum { DFJ_J_ENTRY, DFJ_J_DISPLAY, DFJ_J_FREE, DFJ_J_FALLBACK, DFJ_J_VERIFY, DFJ_J_SONICDISP, DFJ_J_SYNC, DFJ_J_HEAP, DFJ_J_TICK, DFJ_NJ };
static void dfjh_post_join(void);
static void dfj_join(int why);   /* calls redone with the generated native (a flag was raised); host statistics */
static u8 dfr_save[0x8000 + 0x300 + 0x14];
/* PC53 / PC64: the fast body (local frame, constant-index hand-over; same rounding as the generated one). PC24 (the
 * main thread): snapshot what case 0x12 can write (record +4..+0xC, the destination vertices, the stack below ESP that
 * the frame and callees use, the CPU state), run the fast body with the sticky flags cleared, and if a flag is raised
 * (before a guest call or at the end) restore the snapshot and run the generated native instead. */
static __attribute__((noinline)) void *dfm12_run(u8 *s, u8 *g, uint32_t pc) {
    const uint32_t SELF = 0x4479E0U; MARK(SELF);
    if (!pc24(s)) { body_dfm12(s, g, SELF, 0); return g; }
    if (__builtin_expect(dfr_lean(), 0)) { body_dfm12(s, g, SELF, 1); return g; }
    const uint32_t r = rd32(s + N_EAX), E = rd32(s + N_ESP);
    const uint32_t d = rd32(g + rd32(g + rd32(g + r + 0x18) + 4)) + 8;
    const int32_t c = (int16_t)rd16z(g + r + 2);
    const uint32_t n = c > 0 ? 0x18u * (uint32_t)c : 0;
    if (n > 0x8000u) return dfm_4479e0(s, pc, g);
    u8 st[8 * 4 + 2 + 8 * 16];
    static const unsigned ro[8] = {N_EAX, N_ECX, N_EDX, N_EBX, N_EBP, N_ESI, N_EDI, N_ESP};
    for (int i = 0; i < 8; i++) memcpy(st + 4 * i, s + ro[i], 4);
    memcpy(st + 32, s + N_SW, 2);
    for (int i = 0; i < 8; i++) memcpy(st + 34 + 16 * i, s + N_ST0 + N_STS * i, 8);
    memcpy(dfr_save, g + d, n); memcpy(dfr_save + 0x8000, g + E - 0x300, 0x300); memcpy(dfr_save + 0x8300, g + r, 0x14);
    const uint32_t csr0 = dfr_csr();
    dfr_setcsr(csr0 & ~DFR_FMASK);
    int bad = body_dfm12(s, g, SELF, 1);
    if (!bad) bad = dfr_flags();
    if (DFR_MUTANT_NOFALLBACK) bad = 0;
    dfr_setcsr(dfr_csr() | (csr0 & DFR_FMASK));
    if (!bad) return g;
    if (sa2v_dfj_ticket) dfj_join(DFJ_J_FALLBACK);   /* the job may still write the destination: wait before the restore */
    memcpy(g + d, dfr_save, n); memcpy(g + E - 0x300, dfr_save + 0x8000, 0x300); memcpy(g + r, dfr_save + 0x8300, 0x14);
    for (int i = 0; i < 8; i++) memcpy(s + ro[i], st + 4 * i, 4);
    memcpy(s + N_SW, st + 32, 2);
    for (int i = 0; i < 8; i++) memcpy(s + N_ST0 + N_STS * i, st + 34 + 16 * i, 8);
    NCOUNT(sa2v_deform_slow);
    return dfm_4479e0(s, pc, g);
}

/* ---------------------------------------------------------------------------------------------------------------------
 * deform_nat2: the same fast exact native for the types 0x0F (Aquatic Mine, Metal Knuckles: 5977 vertices, 5.6 ms a call on
 * the Vita) and 0x13 (White Jungle, cel-shaded Shadow: 2399 vertices, 2.6 ms). Both cases are the type 0x12 filter with a
 * different target function: phase += step, amplitude *= 0.99 (snapped to 0 under a threshold), countdown, then per vertex
 * dst.x/y = w * dst.x/y + (1 - w) * f(src, phase), dst.z fresh. Derived from the generated text (tools/deform/analyze_cases.py,
 * labels L_448893 = type 0x0F, L_449b57 = type 0x13 of the jump table 0x44A1CC):
 *   guest calls: njSin 0x42AAB0 and njCos 0x42AC30 (inline, pure), the asin-type CRT 0x86C060 (pure up to errno, same each
 *     time) and _ftol 0x8287C0 (pure): no rand 0x7A89D8, nothing with global side effects, so a redo from a snapshot repeats
 *     only idempotent calls (the flags are also checked before every one of them);
 *   guest stores: the record at +4 (amplitude float), +8 (countdown), +0xC (phase); the destination vertices (x, y, z of each
 *     0x18-byte vertex, read-modify-write: the filter state), the 0x6C-byte own frame, the callees' stack below ESP-0x70.
 * Snapshot = record +0..0x13, count * 0x18 destination bytes, 0x300 stack bytes below ESP, the CPU state. More than
 * DFM2_CAP destination bytes (10922 vertices) go to the generated native. Not reentrant, main thread only (static buffers).
 * deform_nat2=2 (hardware verify; PC24 only, other precisions and records over the cap count as "skipped"): every eligible call runs the fast body, then restores the snapshot and runs the generated
 * native, compares the record, the destination vertices, the stack window and the CPU state, and continues with the generated
 * native's result; DEFORMV counts them. The x87 register slots are not compared (the stack is empty across the call in the
 * MSVC ABI and the function returns void, so they are dead; the generated native leaves loop invariants in slots 5/6 where the
 * fast body leaves zeros: counted apart as "deadST", expected, not a mismatch). NaN-only: a differing pair of float NaNs counts
 * as equal and is counted in "nan-only" (never in game data). */
#define DFM2_CAP 0x40000u
enum { DFM2_CPU = 8 * 4 + 2 + 8 * 8 };
static u8 dfm2_save[DFM2_CAP + 0x300 + 0x14];
static u8 *dfm2_out_p;   /* verify only: the fast body's outputs (native-int1: allocated on the first verify call, was a 256 KB static) */
#define dfm2_out (dfm2_out_p ? dfm2_out_p : (dfm2_out_p = (u8 *)calloc(1, DFM2_CAP + 0x300 + 0x14)))
static struct { uint32_t calls, fast, fb, big, ok, bad, b_rec, b_dst, b_cpu, b_stk, d_st, nanonly; } DV2[2];
/* differing dwords of two byte ranges; a pair of float NaNs counts as equal (the payload / sign a NaN operation returns is not
 * fixed in C or on the x87, the difftest vs the translated code accepts the same; game data holds no NaN vertices) and is
 * counted in *nanonly. skip = a dword offset not compared as a float (the record's integers) */
static int dfm2_differs(const u8 *a, const u8 *b, uint32_t n, uint32_t *nanonly, int ints_from_dword) {
    if (!memcmp(a, b, n)) return 0;
    for (uint32_t o = 0; o + 4 <= n; o += 4) {
        const uint32_t x = rd32(a + o), y = rd32(b + o);
        if (x == y) continue;
        const int isf = !(ints_from_dword && o != 4);
        if (isf && (x & 0x7F800000u) == 0x7F800000u && (x & 0x007FFFFFu) && (y & 0x7F800000u) == 0x7F800000u && (y & 0x007FFFFFu)) { (*nanonly)++; continue; }
        return 1;
    }
    return 0;
}
static inline void dfm2_cpu_get(const u8 *s, u8 *o) {
    static const unsigned ro[8] = {N_EAX, N_ECX, N_EDX, N_EBX, N_EBP, N_ESI, N_EDI, N_ESP};
    for (int i = 0; i < 8; i++) memcpy(o + 4 * i, s + ro[i], 4);
    memcpy(o + 32, s + N_SW, 2);
    for (int i = 0; i < 8; i++) memcpy(o + 34 + 8 * i, s + N_ST0 + N_STS * i, 8);
}
static inline void dfm2_cpu_put(u8 *s, const u8 *o) {
    static const unsigned ro[8] = {N_EAX, N_ECX, N_EDX, N_EBX, N_EBP, N_ESI, N_EDI, N_ESP};
    for (int i = 0; i < 8; i++) memcpy(s + ro[i], o + 4 * i, 4);
    memcpy(s + N_SW, o + 32, 2);
    for (int i = 0; i < 8; i++) memcpy(s + N_ST0 + N_STS * i, o + 34 + 8 * i, 8);
}
static inline void dfm2_mem_get(const u8 *g, uint32_t d, uint32_t n, uint32_t E, uint32_t r, u8 *o) {
    memcpy(o, g + d, n); memcpy(o + DFM2_CAP, g + E - 0x300, 0x300); memcpy(o + DFM2_CAP + 0x300, g + r, 0x14);
}
static inline void dfm2_mem_put(u8 *g, uint32_t d, uint32_t n, uint32_t E, uint32_t r, const u8 *o) {
    memcpy(g + d, o, n); memcpy(g + E - 0x300, o + DFM2_CAP, 0x300); memcpy(g + r, o + DFM2_CAP + 0x300, 0x14);
}
static __attribute__((noinline)) void *dfm2_run(u8 *s, u8 *g, uint32_t pc, const int verify) {
    const uint32_t SELF = 0x4479E0U; MARK(SELF);
    const uint32_t r = rd32(s + N_EAX), E = rd32(s + N_ESP);
    const int ti = g[r] == 0x13;
    DV2[ti].calls++;
    const int p24 = pc24(s);
    if (!p24) {   /* PC53 / PC64 (not the main thread): no flag test needed, no snapshot; verify mode leaves it to the generated native */
        if (verify) { DV2[ti].big++; return dfm_4479e0(s, pc, g); }
        body_dfm2(s, g, SELF, 0); DV2[ti].fast++; return g;
    }
    if (__builtin_expect(!verify && dfr_lean(), 0)) { body_dfm2(s, g, SELF, 1); DV2[ti].fast++; return g; }
    const uint32_t d = rd32(g + rd32(g + rd32(g + r + 0x18) + 4)) + 8;
    const int32_t c = (int16_t)rd16z(g + r + 2);
    const uint32_t n = c > 0 ? 0x18u * (uint32_t)c : 0;
    if (n > DFM2_CAP) { DV2[ti].big++; return dfm_4479e0(s, pc, g); }
    u8 st[DFM2_CPU];
    dfm2_cpu_get(s, st); dfm2_mem_get(g, d, n, E, r, dfm2_save);
    const uint32_t csr0 = dfr_csr();
    dfr_setcsr(csr0 & ~DFR_FMASK);
    int bad = body_dfm2(s, g, SELF, 1);
    if (!bad) bad = dfr_flags();
    if (DFR_MUTANT_NOFALLBACK) bad = 0;
    dfr_setcsr(dfr_csr() | (csr0 & DFR_FMASK));
    if (bad) {
        if (sa2v_dfj_ticket) dfj_join(DFJ_J_FALLBACK);   /* dfj_hunt: the job may still write the destination: wait before the restore */
        dfm2_mem_put(g, d, n, E, r, dfm2_save); dfm2_cpu_put(s, st);
        DV2[ti].fb++; NCOUNT(sa2v_deform_slow);
        return dfm_4479e0(s, pc, g);
    }
    if (!verify) { DV2[ti].fast++; return g; }
    u8 st1[DFM2_CPU]; dfm2_cpu_get(s, st1); dfm2_mem_get(g, d, n, E, r, dfm2_out);
    dfm2_mem_put(g, d, n, E, r, dfm2_save); dfm2_cpu_put(s, st);
    void *rv = dfm_4479e0(s, pc, g);
    u8 st2[DFM2_CPU]; dfm2_cpu_get(s, st2);
    uint32_t nn = 0;
    const int bc = memcmp(st1, st2, 34) != 0, bd = dfm2_differs(g + d, dfm2_out, n, &nn, 0);   /* registers + SW; the x87 slots are dead after the return (below) */
    DV2[ti].d_st += memcmp(st1 + 34, st2 + 34, 8 * 8) != 0;
    const int bk = dfm2_differs(g + E - 0x300, dfm2_out + DFM2_CAP, 0x300, &nn, 0), br = dfm2_differs(g + r, dfm2_out + DFM2_CAP + 0x300, 0x14, &nn, 1);
    DV2[ti].nanonly += nn;
    DV2[ti].b_cpu += (uint32_t)bc; DV2[ti].b_dst += (uint32_t)bd; DV2[ti].b_stk += (uint32_t)bk; DV2[ti].b_rec += (uint32_t)br;
    if (bc | bd | bk | br) DV2[ti].bad++; else DV2[ti].ok++;
    return rv;
}
/* difftest accessors: what 0 = calls, 1 = verified equal, 2 = mismatches (deform_nat2=2), 3 = fallbacks; ti 0 = type 0x0F, 1 = 0x13 */
uint32_t sa2v_deform_v_count(int ti, int what) { return what == 0 ? DV2[ti].calls : what == 1 ? DV2[ti].ok : what == 2 ? DV2[ti].bad : DV2[ti].fb; }
/* the DEFORMV log line (main.c periodic log; 0 = nothing to print). Pass = mismatch 0 for both types with verified > 0
 * (deform_nat2=2); fallback = the fast body hit a sticky overflow / underflow flag and the generated native redid the call */
int sa2v_deform_v_line(char *b, int cap) {
    if (!sa2v_deform_nat2 && !DV2[0].calls && !DV2[1].calls) return 0;
    return snprintf(b, (size_t)cap,
        "DEFORMV mode %d | type 0f: calls %u fast %u fallback %u skipped %u verified %u mismatch %u (rec %u dst %u cpu %u stack %u) deadST %u nan-only %u | "
        "type 13: calls %u fast %u fallback %u skipped %u verified %u mismatch %u (rec %u dst %u cpu %u stack %u) deadST %u nan-only %u",
        sa2v_deform_nat2,
        DV2[0].calls, DV2[0].fast, DV2[0].fb, DV2[0].big, DV2[0].ok, DV2[0].bad, DV2[0].b_rec, DV2[0].b_dst, DV2[0].b_cpu, DV2[0].b_stk, DV2[0].d_st, DV2[0].nanonly,
        DV2[1].calls, DV2[1].fast, DV2[1].fb, DV2[1].big, DV2[1].ok, DV2[1].bad, DV2[1].b_rec, DV2[1].b_dst, DV2[1].b_cpu, DV2[1].b_stk, DV2[1].d_st, DV2[1].nanonly);
}

/* ---------------------------------------------------------------------------------------------------------------------
 * deform_nat3: the same fast exact native for the stock Rouge and Knuckles types of 0x4479E0 (Vita DEFORMSTAT, 12 Nov):
 *   0x11 Rouge (478 vertices, 0.28 ms a call), 0x0D Rouge (136 vertices, 0.105 ms), 0x00 Knuckles (44 vertices, 3 calls a tick).
 * Derived from the generated text (tools/deform/analyze_cases.py, gen_deform.py --types 11,0d,00): the guest calls are njSin
 * 0x42AAB0 / njCos 0x42AC30 (inline, pure), the asin-type CRT 0x86C060 (0x11 only) and _ftol 0x8287C0 (pure), as in deform_nat2;
 * the guest stores are the record at +4 / +8 / +0xC, the destination vertices, the own frame and the callees' stack. NOT written
 * by these types and not read from the destination: every destination store is a pure function of the source, the record and the
 * frame (grep of the three cases: no load through ESI), so the snapshot of the destination is only needed to redo exactly after
 * the sticky-flag fallback and for the verify compare.
 * Destination extent (bytes from d = [[[rec+0x18]+4]] + 8):
 *   0x11, 0x00: count * 0x18 (count = int16 [rec+2], <= 0 = nothing), plain vertex arrays like type 0x12;
 *   0x0D: a Ninja vertex chunk list, walked by dfm3_chunk_extent() below (a mirror of the integer control flow of 0x447FCF..0x4482D9,
 *     none of which depends on a float): per chunk header h = [L] (low byte 0xFF ends the list): type = h & 0xFF, size = h >> 16,
 *     count = [L + 4] >> 16, stride dwords 6 / 7 / 4 for chunk types 0x29 / 0x2C / 0x2A (any other type keeps the previous value,
 *     the first one the stale frame slot [E - 0x3C]), the destination written at +0, +4, +8 of every vertex, esi += 4 * stride per
 *     vertex and += 8 per chunk, the next header at L + 4 + 4 * size. Anything odd (negative stride, more than DFM2_CAP bytes, more
 *     than 4096 chunks) returns "refuse": the call goes to the generated native. A deviation of the mirror would show as a mismatch of
 *     the host difftest (wild chunk data forces the flag fallback) or of deform_nat3=2 on the Vita.
 * 0x01 / 0x02 / 0x03 (rand 0x7A89D8, a global side effect a redo would repeat) and 0x0E (a second, unrolled chunk loop, 40
 * vertices, ~0.03 ms) stay on the generated native.
 * deform_nat3=2 verifies like deform_nat2=2 (PC24 only; the x87 slots are not compared). */
static struct { uint32_t calls, fast, fb, big, ok, bad, b_rec, b_dst, b_cpu, b_stk, d_st, nanonly; } DV3[3];
/* 0 = ok (*n = destination bytes to snapshot), 1 = refuse (generated native) */
static __attribute__((noinline)) int dfm3_chunk_extent(const u8 *g, uint32_t r, uint32_t E, uint32_t *n) {
    uint32_t L = rd32(g + rd32(g + rd32(g + r + 0x14) + 4));
    uint32_t h = rd32(g + L);
    int32_t sd = (int32_t)rd32(g + E - 0x3Cu);   /* [esp + 0x34] of the body after its prologue: the stale stride slot */
    int64_t pos = 0, hi = 0;
    if ((h & 0xFFu) == 0xFFu) { *n = 0; return 0; }
    for (unsigned it = 0;; it++) {
        if (it >= 4096) return 1;
        const uint32_t ty = h & 0xFFu, sz = h >> 16;
        L += 4; const uint32_t w = rd32(g + L); L += 4;
        const int32_t cnt = (int32_t)(w >> 16);
        if (ty == 0x29) sd = 6; else if (ty == 0x2C) sd = 7; else if (ty == 0x2A) sd = 4;
        if (cnt > 0) {
            const int32_t st = (int32_t)((uint32_t)sd * 4u);
            if (st < 0) return 1;
            const int64_t e = pos + (int64_t)(cnt - 1) * st + 12;
            if (e > (int64_t)DFM2_CAP) return 1;
            if (e > hi) hi = e;
            pos += (int64_t)cnt * st;
        }
        L = L + 4u * sz - 4u;
        h = rd32(g + L);
        pos += 8;
        if ((h & 0xFFu) == 0xFFu) break;
        if (pos > (int64_t)DFM2_CAP) return 1;
    }
    *n = (uint32_t)hi;
    return 0;
}
/* Pure float32 fast paths for types 0x0D (Rouge chunk jiggle) and 0x00 (stage wave) under dfr_lean() (sa2v_r24x == 3).
 * Exact same math & memory writes as body_dfm3 without x86c double promotions, cmpcc/fnstsw/par8, or per-vertex njSin/ftol calls. */
static inline float dfm3_sin_f(const u8 *g, uint32_t ang) {
    const uint32_t idx = ((uint32_t)((int32_t)ang >> 4)) & 0xFFFu, q = idx & 0xC00u, fr = ang & 0xFu;
    float a, b;
    switch (q) {
    case 0x000: a = ldf(g + 0x008ACF88u + 4u * idx); b = fr ? ldf(g + 0x008ACF8Cu + 4u * idx) : 0.0f; break;
    case 0x400: a = ldf(g + 0x008AEF88u - 4u * idx); b = fr ? ldf(g + 0x008AEF84u - 4u * idx) : 0.0f; break;
    case 0x800: a = -ldf(g + 0x008AAF88u + 4u * idx); b = fr ? -ldf(g + 0x008AAF8Cu + 4u * idx) : 0.0f; break;
    default:    a = -ldf(g + 0x008B0F88u - 4u * idx); b = fr ? -ldf(g + 0x008B0F84u - 4u * idx) : 0.0f; break;
    }
    return fr ? ((b - a) * ((float)fr * 0.0625f) + a) : a;
}
static int dfm3_fast_00(u8 *s, u8 *g, uint32_t r, uint32_t E) {
    const uint32_t m_src = rd32(g + r + 0x14u), m_dst = rd32(g + r + 0x18u);
    const uint32_t a_src = rd32(g + m_src + 4u), a_dst = rd32(g + m_dst + 4u);
    uint32_t src = rd32(g + a_src) + 8u, dst = rd32(g + a_dst) + 8u;
    const uint32_t old_c = rd32(g + r + 0xCu);
    wr32(g + r + 0xCu, old_c + rd32(g + r + 0x10u));
    const int32_t cnt = (int16_t)rd16z(g + r + 2u);
    if (cnt > 0) {
        const float bias = ldf(g + r + 4u), amp = 1.0f - bias;
        const float base_y = ldf(g + a_dst + 0x14u);
        const float scale_k = (float)(int32_t)rd32(g + r + 8u), phase = (float)(int32_t)old_c;
        for (int32_t i = 0; i < cnt; i++, src += 0x18u, dst += 0x18u) {
            const float px = ldf(g + src), py = ldf(g + src + 4u) - base_y, pz = ldf(g + src + 8u);
            const float af = scale_k * py + phase;
            const uint32_t ang = (af > -2147483649.0f && af < 2147483648.0f) ? (uint32_t)(int32_t)af : 0x80000000u;
            const float sv = dfm3_sin_f(g, ang) * amp + bias;
            stf(g + dst, sv * px);
            stf(g + dst + 4u, sv * py + base_y);
            stf(g + dst + 8u, sv * pz);
        }
    }
    wr32(s + N_ESP, E + 4u);
    return 1;
}
static int dfm3_fast_0d(u8 *s, u8 *g, uint32_t r, uint32_t E) {
    const uint32_t m_src = rd32(g + r + 0x14u), m_dst = rd32(g + r + 0x18u);
    uint32_t L = rd32(g + rd32(g + m_src + 4u));
    uint32_t src = L + 8u, dst = rd32(g + rd32(g + m_dst + 4u)) + 8u;
    float v = ldf(g + r + 4u);
    const uint32_t old_c = rd32(g + r + 0xCu);
    wr32(g + r + 0xCu, old_c + 0x480u);
    const float av = v < 0.0f ? -v : v;
    const float nv = (av <= 0.01f) ? (v * 0.9f) : (v * 0.92f);
    stf(g + r + 4u, ((nv < 0.0f ? -nv : nv) < 0.0001f) ? 0.0f : nv);
    if (v > 0.9f) v = 0.9f;
    else if (v < -0.9f) v = -0.9f;
    const float sv = dfm3_sin_f(g, rd32(g + r + 8u) + old_c) * v;
    /* Wave 34B: idle dirty-skip when sv == 0.0f and same (src,dst) already holds verbatim base vertices */
    static uint32_t dfm0d_z_src, dfm0d_z_dst;
    if (sv == 0.0f && src == dfm0d_z_src && dst == dfm0d_z_dst) {
        wr32(s + N_ESP, E + 4u);
        return 1;
    }
    uint32_t hdr = rd32(g + L);
    if ((hdr & 0xFFu) != 0xFFu) {
        uint32_t sd = 0u;
        const float s025 = sv * 0.25f, s05 = sv * 0.5f;
        const float s01 = (sv * 0.1f) < 0.0f ? -(sv * 0.1f) : (sv * 0.1f);
        const float s02 = (sv * 0.2f) < 0.0f ? -(sv * 0.2f) : (sv * 0.2f);
        for (int it = 0; it < 4096; it++) {
            const uint32_t ty = hdr & 0xFFu, sz = hdr >> 16;
            const int32_t cnt = (int32_t)(rd32(g + L + 4u) >> 16);
            if (ty == 0x29u) sd = 6u; else if (ty == 0x2Cu) sd = 7u; else if (ty == 0x2Au) sd = 4u;
            const uint32_t stride = sd << 2;
            int32_t k = 0;
#if defined(__ARM_NEON)
            if (sv != 0.0f && cnt >= 4 && stride >= 16u) {
                const float32x4_t v_03 = vdupq_n_f32(0.3f), v_07 = vdupq_n_f32(0.7f), v_10 = vdupq_n_f32(1.0f);
                const float32x4_t v_06 = vdupq_n_f32(0.6f), v_n06 = vdupq_n_f32(-0.6f), v_50 = vdupq_n_f32(5.0f);
                const float32x4_t v_00 = vdupq_n_f32(0.0f), v_n10 = vdupq_n_f32(-1.0f);
                const float32x4_t vs025 = vdupq_n_f32(s025), vs05 = vdupq_n_f32(s05);
                const float32x4_t vsv   = vdupq_n_f32(sv),   vs01 = vdupq_n_f32(s01), vs02 = vdupq_n_f32(s02);
                const float32x4_t v_005 = vdupq_n_f32(0.05f), v_010 = vdupq_n_f32(0.1f);
                for (; k + 4 <= cnt; k += 4, src += 4u * stride, dst += 4u * stride) {
                    float ax[4], ay[4], az[4];
                    for (int j = 0; j < 4; j++) {
                        const u8 *sp_ = g + src + (uint32_t)j * stride;
                        ax[j] = ldf(sp_); ay[j] = ldf(sp_ + 4u); az[j] = ldf(sp_ + 8u);
                    }
                    const float32x4_t vx = vld1q_f32(ax), vy = vld1q_f32(ay), vz = vld1q_f32(az);
                    uint32x4_t m1, m2, t0, t1, t2, t3, t4, t5;
                    __asm__("vcgt.f32 %q0, %q1, %q2" : "=w"(t0) : "w"(v_07), "w"(vy));
                    __asm__("vcgt.f32 %q0, %q1, %q2" : "=w"(t1) : "w"(vy), "w"(v_03));
                    __asm__("vcgt.f32 %q0, %q1, %q2" : "=w"(t2) : "w"(v_10), "w"(vx));
                    __asm__("vcgt.f32 %q0, %q1, %q2" : "=w"(t3) : "w"(vx), "w"(v_07));
                    __asm__("vcgt.f32 %q0, %q1, %q2" : "=w"(t4) : "w"(v_06), "w"(vz));
                    __asm__("vcgt.f32 %q0, %q1, %q2" : "=w"(t5) : "w"(vz), "w"(v_n06));
                    m1 = vandq_u32(vandq_u32(vandq_u32(t0, t1), vandq_u32(t2, t3)), vandq_u32(t4, t5));
                    __asm__("vcgt.f32 %q0, %q1, %q2" : "=w"(t0) : "w"(v_50), "w"(vy));
                    __asm__("vcgt.f32 %q0, %q1, %q2" : "=w"(t1) : "w"(vy), "w"(v_00));
                    __asm__("vcgt.f32 %q0, %q1, %q2" : "=w"(t3) : "w"(vx), "w"(v_n06));
                    __asm__("vcgt.f32 %q0, %q1, %q2" : "=w"(t4) : "w"(v_10), "w"(vz));
                    __asm__("vcgt.f32 %q0, %q1, %q2" : "=w"(t5) : "w"(vz), "w"(v_n10));
                    m2 = vbicq_u32(vandq_u32(vandq_u32(vandq_u32(t0, t1), vandq_u32(t2, t3)), vandq_u32(t4, t5)), m1);
                    const float32x4_t p2 = vabsq_f32(vmulq_f32(vsv, vy));
                    const float32x4_t ox1 = vaddq_f32(vx, vabsq_f32(vmulq_f32(vs025, vy)));
                    const float32x4_t oy1 = vmlsq_f32(vy, p2, v_005);
                    const float32x4_t oz1 = vmlaq_f32(vz, vs01, vz);
                    const float32x4_t ox2 = vaddq_f32(vx, vabsq_f32(vmulq_f32(vs05, vy)));
                    const float32x4_t oy2 = vmlsq_f32(vy, p2, v_010);
                    const float32x4_t oz2 = vmlaq_f32(vz, vs02, vz);
                    const float32x4_t ox = vbslq_f32(m1, ox1, vbslq_f32(m2, ox2, vx));
                    const float32x4_t oy = vbslq_f32(m1, oy1, vbslq_f32(m2, oy2, vy));
                    const float32x4_t oz = vbslq_f32(m1, oz1, vbslq_f32(m2, oz2, vz));
                    vst1q_f32(ax, ox); vst1q_f32(ay, oy); vst1q_f32(az, oz);
                    for (int j = 0; j < 4; j++) {
                        u8 *dp_ = g + dst + (uint32_t)j * stride;
                        stf(dp_, ax[j]); stf(dp_ + 4u, ay[j]); stf(dp_ + 8u, az[j]);
                    }
                }
            }
#endif
            for (; k < cnt; k++, src += stride, dst += stride) {
                const float vx = ldf(g + src), vy = ldf(g + src + 4u), vz = ldf(g + src + 8u);
                float ox = vx, oy = vy, oz = vz;
                if (sv != 0.0f) {
                    if (vy < 0.7f && vy > 0.3f && vx < 1.0f && vx > 0.7f && vz < 0.6f && vz > -0.6f) {
                        const float p1 = s025 * vy, p2 = sv * vy;
                        ox = vx + (p1 < 0.0f ? -p1 : p1);
                        oy = vy - (p2 < 0.0f ? -p2 : p2) * 0.05f;
                        oz = vz + s01 * vz;
                    } else if (vy < 5.0f && vy > 0.0f && vx < 1.0f && vx > -0.6f && vz < 1.0f && vz > -1.0f) {
                        const float p1 = s05 * vy, p2 = sv * vy;
                        ox = vx + (p1 < 0.0f ? -p1 : p1);
                        oy = vy - (p2 < 0.0f ? -p2 : p2) * 0.1f;
                        oz = vz + s02 * vz;
                    }
                }
                stf(g + dst, ox); stf(g + dst + 4u, oy); stf(g + dst + 8u, oz);
            }
            L = L + 4u * sz + 4u;
            src += 8u; dst += 8u;
            hdr = rd32(g + L);
            if ((hdr & 0xFFu) == 0xFFu) break;
        }
    }
    if (sv == 0.0f) { dfm0d_z_src = rd32(g + rd32(g + m_src + 4u)) + 8u; dfm0d_z_dst = rd32(g + rd32(g + m_dst + 4u)) + 8u; }
    else            { dfm0d_z_src = 0u; dfm0d_z_dst = 0u; }
    wr32(s + N_ESP, E + 4u);
    return 1;
}
static int dfm3_fast_0e(u8 *s, u8 *g, uint32_t r, uint32_t E) {
    const uint32_t m_src = rd32(g + r + 0x14u), m_dst = rd32(g + r + 0x18u);
    uint32_t L = rd32(g + rd32(g + m_src + 4u));
    uint32_t src = L + 8u, dst = rd32(g + rd32(g + m_dst + 4u)) + 8u;
    float v = ldf(g + r + 4u);
    const uint32_t old_c = rd32(g + r + 0xCu);
    wr32(g + r + 0xCu, old_c + 0x480u);
    const float av = v < 0.0f ? -v : v;
    const float nv = (av <= 0.01f) ? (v * 0.9f) : (v * 0.92f);
    stf(g + r + 4u, ((nv < 0.0f ? -nv : nv) < 0.0001f) ? 0.0f : nv);
    if (v > 0.9f) v = 0.9f;
    else if (v < -0.9f) v = -0.9f;
    const float sv = dfm3_sin_f(g, rd32(g + r + 8u) + old_c) * v;
    uint32_t hdr = rd32(g + L);
    if ((hdr & 0xFFu) != 0xFFu) {
        uint32_t sd = 0u;
        const float s05 = sv * 0.5f;
        const float s02 = (sv * 0.2f) < 0.0f ? -(sv * 0.2f) : (sv * 0.2f);
        for (int it = 0; it < 4096; it++) {
            const uint32_t ty = hdr & 0xFFu, sz = hdr >> 16;
            const int32_t cnt = (int32_t)(rd32(g + L + 4u) >> 16);
            if (ty == 0x29u) sd = 6u; else if (ty == 0x2Cu) sd = 7u; else if (ty == 0x2Au) sd = 4u;
            const uint32_t stride = sd << 2;
            for (int32_t k = 0; k < cnt; k++, src += stride, dst += stride) {
                const float vx = ldf(g + src), vy = ldf(g + src + 4u), vz = ldf(g + src + 8u);
                float ox = vx, oy = vy, oz = vz;
                if (vy < 5.0f && vy > 0.24f && vx < 0.6f && vx > -0.5f && vz < 1.5f && vz > -1.5f) {
                    const float p1 = s05 * vy, p2 = sv * vy;
                    ox = vx + (p1 < 0.0f ? -p1 : p1);
                    oy = vy - (p2 < 0.0f ? -p2 : p2) * 0.1f;
                    oz = vz + s02 * vz;
                }
                stf(g + dst, ox); stf(g + dst + 4u, oy); stf(g + dst + 8u, oz);
            }
            L = L + 4u * sz + 4u;
            src += 8u; dst += 8u;
            hdr = rd32(g + L);
            if ((hdr & 0xFFu) == 0xFFu) break;
        }
    }
    wr32(s + N_ESP, E + 4u);
    return 1;
}
static __attribute__((noinline)) void *dfm3_run(u8 *s, u8 *g, uint32_t pc, const int verify) {
    const uint32_t SELF = 0x4479E0U; MARK(SELF);
    const uint32_t r = rd32(s + N_EAX), E = rd32(s + N_ESP);
    const unsigned ty = g[r];
    const int ti = ty == 0x11 ? 0 : ty == 0x0D ? 1 : 2;
    DV3[ti].calls++;
    const int p24 = pc24(s);
    if (!p24) {   /* PC53 / PC64 (not the main thread): no flag test needed, no snapshot; verify mode leaves it to the generated native */
        if (verify) { DV3[ti].big++; return dfm_4479e0(s, pc, g); }
        body_dfm3(s, g, SELF, 0); DV3[ti].fast++; return g;
    }
    if (__builtin_expect(!verify && dfr_lean(), 0)) {
        if (ty == 0x0Du) { dfm3_fast_0d(s, g, r, E); DV3[ti].fast++; return g; }
        if (ty == 0x00u) { dfm3_fast_00(s, g, r, E); DV3[ti].fast++; return g; }
        body_dfm3(s, g, SELF, 1); DV3[ti].fast++; return g;
    }
    const uint32_t d = rd32(g + rd32(g + rd32(g + r + 0x18) + 4)) + 8;
    uint32_t n;
    if (ti == 1) { if (dfm3_chunk_extent(g, r, E, &n)) { DV3[ti].big++; return dfm_4479e0(s, pc, g); } }
    else { const int32_t c = (int16_t)rd16z(g + r + 2); n = c > 0 ? 0x18u * (uint32_t)c : 0; }
    if (n > DFM2_CAP) { DV3[ti].big++; return dfm_4479e0(s, pc, g); }
    u8 st[DFM2_CPU];
    dfm2_cpu_get(s, st); dfm2_mem_get(g, d, n, E, r, dfm2_save);
    const uint32_t csr0 = dfr_csr();
    dfr_setcsr(csr0 & ~DFR_FMASK);
    int bad = body_dfm3(s, g, SELF, 1);
    if (!bad) bad = dfr_flags();
    if (DFR_MUTANT_NOFALLBACK) bad = 0;
    dfr_setcsr(dfr_csr() | (csr0 & DFR_FMASK));
    if (bad) {
        if (sa2v_dfj_ticket) dfj_join(DFJ_J_FALLBACK);   /* dfj_hunt: as dfm2_run */
        dfm2_mem_put(g, d, n, E, r, dfm2_save); dfm2_cpu_put(s, st);
        DV3[ti].fb++; NCOUNT(sa2v_deform_slow);
        return dfm_4479e0(s, pc, g);
    }
    if (!verify) { DV3[ti].fast++; return g; }
    u8 st1[DFM2_CPU]; dfm2_cpu_get(s, st1); dfm2_mem_get(g, d, n, E, r, dfm2_out);
    dfm2_mem_put(g, d, n, E, r, dfm2_save); dfm2_cpu_put(s, st);
    void *rv = dfm_4479e0(s, pc, g);
    u8 st2[DFM2_CPU]; dfm2_cpu_get(s, st2);
    uint32_t nn = 0;
    const int bc = memcmp(st1, st2, 34) != 0, bd = dfm2_differs(g + d, dfm2_out, n, &nn, 0);
    DV3[ti].d_st += memcmp(st1 + 34, st2 + 34, 8 * 8) != 0;
    const int bk = dfm2_differs(g + E - 0x300, dfm2_out + DFM2_CAP, 0x300, &nn, 0), br = dfm2_differs(g + r, dfm2_out + DFM2_CAP + 0x300, 0x14, &nn, 1);
    DV3[ti].nanonly += nn;
    DV3[ti].b_cpu += (uint32_t)bc; DV3[ti].b_dst += (uint32_t)bd; DV3[ti].b_stk += (uint32_t)bk; DV3[ti].b_rec += (uint32_t)br;
    if (bc | bd | bk | br) DV3[ti].bad++; else DV3[ti].ok++;
    return rv;
}
/* difftest accessors (what: 0 calls, 1 verified equal, 2 mismatches, 3 fallbacks); ti 0 = type 0x11, 1 = 0x0D, 2 = 0x00 */
uint32_t sa2v_deform3_v_count(int ti, int what) { return what == 0 ? DV3[ti].calls : what == 1 ? DV3[ti].ok : what == 2 ? DV3[ti].bad : DV3[ti].fb; }
/* the DEFORMV3 log line (main.c periodic log; 0 = nothing to print), the fields of DEFORMV for types 11 / 0d / 00 (shorter: lg() buffer is 600 bytes) */
int sa2v_deform_v3_line(char *b, int cap) {
    if (!sa2v_deform_nat3 && !DV3[0].calls && !DV3[1].calls && !DV3[2].calls) return 0;
    int k = snprintf(b, (size_t)cap, "DEFORMV3 mode %d", sa2v_deform_nat3);
    static const char *nm[3] = {"11", "0d", "00"};
    for (int i = 0; i < 3 && k > 0 && k < cap; i++)
        k += snprintf(b + k, (size_t)(cap - k), " | %s: calls %u fast %u fallback %u skipped %u verified %u mismatch %u (rec %u dst %u cpu %u stk %u) deadST %u nan %u",
            nm[i], DV3[i].calls, DV3[i].fast, DV3[i].fb, DV3[i].big, DV3[i].ok, DV3[i].bad, DV3[i].b_rec, DV3[i].b_dst, DV3[i].b_cpu, DV3[i].b_stk, DV3[i].d_st, DV3[i].nanonly);
    return k;
}

#if !defined(__arm__)
/* host research only (not compiled for the Vita):
 *   SA2V_DEFORM_STATS=1: per type, calls, mean vertex count and mean ns per call (DEFORMSTAT lines every 600 calls);
 *   SA2V_DEFORM_TRACE=1: after each call an FNV-1a hash of the record's state fields (+0..+0x14) and, for type 0x12,
 *   the destination vertices, chained; DEFORMTRACE every 64 calls (pointer-free, so key on / off runs compare). */
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
static int ds_on, dt_on;
static uint64_t ds_n[256], ds_ns[256], ds_cnt[256], dt_h = 1469598103934665603ull, dt_n;
static uint64_t ds_now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000000000u + (uint64_t)t.tv_nsec; }
static void ds_dump(void) {
    for (int i = 0; i < 256; i++) if (ds_n[i])
        printf("DEFORMSTAT nat %d type %02x calls %llu mean_count %.1f mean_ns %.0f slow %u\n", sa2v_deform_nat, i,
               (unsigned long long)ds_n[i], (double)ds_cnt[i] / ds_n[i], (double)ds_ns[i] / ds_n[i], sa2v_deform_slow);
    fflush(stdout);
}
static void dt_mix(const u8 *b, size_t n) { for (size_t i = 0; i < n; i++) dt_h = (dt_h ^ b[i]) * 1099511628211ull; }
static __attribute__((noinline)) void dt_rec(const u8 *s, const u8 *g, uint32_t r) {
    dt_mix(g + r, 0x14);
    if (g[r] == 0x12 || g[r] == 0x0F || g[r] == 0x13 || g[r] == 0x11 || g[r] == 0x00) { const uint32_t d = rd32(g + rd32(g + rd32(g + r + 0x18) + 4)) + 8, c = (uint32_t)(int16_t)rd16z(g + r + 2);
        if ((int32_t)c > 0) dt_mix(g + d, 0x18u * c); }
    uint16_t sw; memcpy(&sw, s + N_SW, 2); dt_mix((const u8 *)&sw, 2);
    if (++dt_n % 64 == 0) { printf("DEFORMTRACE calls %llu hash %016llx\n", (unsigned long long)dt_n, (unsigned long long)dt_h); fflush(stdout); }
}
__attribute__((constructor)) static void ds_env(void) {
    const char *e = getenv("SA2V_DEFORM_NAT"); if (e) sa2v_deform_nat = atoi(e);
    e = getenv("SA2V_DEFORM_JOB"); if (e) sa2v_deform_job = atoi(e);
    e = getenv("SA2V_DFJ_HUNT"); if (e) sa2v_dfj_hunt = atoi(e);
    e = getenv("SA2V_DFJ_MUT"); if (e) dfjh_mut = atoi(e);
    if (dfjh_mut == 4) dfjh_T1 = 1;
    e = getenv("SA2V_DEFORM_NAT2"); if (e) sa2v_deform_nat2 = atoi(e);
    e = getenv("SA2V_DEFORM_NAT3"); if (e) sa2v_deform_nat3 = atoi(e);
    ds_on = getenv("SA2V_DEFORM_STATS") != NULL; dt_on = getenv("SA2V_DEFORM_TRACE") != NULL;
}
static __attribute__((noinline)) void *dfm_research(void *state, uint32_t pc, void *memory) {
    u8 *s = state, *g = memory; const uint32_t r = rd32(s + N_EAX);
    const unsigned ty = g[r]; const uint32_t c = rd16z(g + r + 2);
    const uint64_t t0 = ds_now();
    if (sa2v_deform_nat && ty == 0x12) dfm12_run(s, g, pc); else if (sa2v_deform_nat2 && (ty == 0x0F || ty == 0x13)) dfm2_run(s, g, pc, sa2v_deform_nat2 == 2); else if (sa2v_deform_nat3 && (ty == 0x11 || ty == 0x0D || ty == 0x00)) dfm3_run(s, g, pc, sa2v_deform_nat3 == 2); else dfm_4479e0(state, pc, memory);
    const uint64_t t1 = ds_now();
    if (ds_on) { ds_n[ty]++; ds_ns[ty] += t1 - t0; ds_cnt[ty] += c; static unsigned k; if (++k % 600 == 0) ds_dump(); }
    if (dt_on) dt_rec(s, g, r);
    return memory;
}
#endif

/* ============================================================================ deform job (docs/DEFORM_JOB.md)
 * run.cfg deform_job=1 (default 0: one load and a branch per call, once a tick): the vertex loop of Sonic's spine jiggle
 * (type 0x12, 509 vertices) runs on the core-3 worker of sa2v_vtxjob.c (an OP_AUX op, FIFO with the vertex ops, the
 * worker's priority below every audio thread) while core 0 continues Sonic_Main. deform_job=2 = verify (diagnostic):
 * the split call (job joined at once) and the inline call from the same snapshot, every output byte compared.
 * Inputs of the job: the source vertices (snapshot copied by main at the post), the old destination vertices (only the
 * job touches them until the join), the loop invariants and frame (copied), read-only constants. Output: the destination
 * vertices 0..n-2 (the copy model's vertex list [[[jiggle+0x18]+4]]+8). Readers of that list (VERIFIED by disassembly,
 * docs/DEFORM_JOB.md): the next 0x4479E0 call (join at entry, J1), Sonic's display 0x720090 (it swaps the copy's attach
 * into the head node at 0x7204B5: join at its entry, J2b, ld --wrap, and at the entry of the display pass 0x4704B0 /
 * 0x470840, J2, sa2v_cpu_sections.c), Delete_Jiggle 0x447910 (join, J3, ld --wrap). Nothing between the object pass and
 * the display pass (remaining task lists, collision passes 0x486190 / 0x48BE80) reaches the copy model: it is reachable
 * only through the jiggle record. (v1 joined at every object-list return: conservative, cost ~0.43 ms/frame of waits.)
 * Deferred only inside the object pass, from Sonic-family main code (return addresses 0x7195A9 / 0x7196C1), at PC24,
 * with the worker running. */
#include "sa2v_vtxjob.h"
#include "../platform/sa2v_plat.h"
#include "../platform/sa2v_tp.h"
uint32_t sa2v_dfj_objdepth;          /* object-pass 0x46F8C0 nesting (sa2v_cpu_sections.c) */
extern void (*volatile sa2v_heap_dfj_hook)(uint32_t lo, uint32_t hi);   /* crt/sa2v_heap.c: freeing a block that holds the job's destination joins it first */
#define DFJ_CAP 0x10000u             /* vertex bytes per job (Sonic: 508*24=0x2FA0; Shadow: up to 2399*24=0xE0E8) */
typedef struct {
    u8 *g; uint32_t src0, dst0, n, fr_base, esp; int p24; uint16_t sw0;
    double x[6];
    u8 fr[0x6c];
    int ty;                          /* 0 = Sonic 0x12, 1 = Knuckles 0x0F, 2 = Rouge 0x11, 3 = Shadow 0x13 */
    u8 jk[256] __attribute__((aligned(16)));   /* dfj_hunt: the loop's absolute-address constants, copied by main at the post (gen_dfj2.py) */
    volatile uint32_t us, redo;      /* worker: job microseconds, exact redos (sticky flag raised) */
    volatile uint32_t w60;           /* dfj_hunt type 0x0F: 1 + the index of the last job vertex that wrote the path-dependent frame slot 0x60 (0 = none) */
    u8 src[DFJ_CAP] __attribute__((aligned(16)));   /* source vertices 0..n-2, copied by main at the post */
    u8 buf[DFJ_CAP] __attribute__((aligned(16)));   /* the job's output, copied to the guest at its end */
} dfj_t;
static dfj_t J __attribute__((aligned(64)));
static struct {
    uint32_t calls, deferred, verts, outside, small, big, overlap, noworker, notarm;
    uint32_t joins[DFJ_NJ], waits[DFJ_NJ]; uint64_t wait_us;
    uint32_t v_ok, v_bad, v_regs, v_rec, v_dst, v_stack, v_skip;
} DS;

/* the loop kernel: the generated blocks (sa2v_deformjob_gen.h) twice, fast PC24 rounding and exact r24 (the redo when a
 * sticky overflow / underflow flag was raised, as dfm12_run's fallback to the generated native) */
#include "sa2v_deformjob_gen.h"
#include "sa2v_deformjob2_gen.h"   /* loop bodies DFJ_LOOP_BODY_0F / _13 / _11 and their constant snapshots (tools/deformjob/gen_dfj2.py) */
_Static_assert(DFJ_NCONST_0F <= 256 && DFJ_NCONST_13 <= 256 && DFJ_NCONST_11 <= 256, "dfj_t.jk too small");
#define DJS(a) (jsrc + ((uint32_t)(a) - src0))
#define DJD(a) (jdst + ((uint32_t)(a) - dst0))
#define DJL(a) dj_##a
#define DFR(e) (fr + (uint32_t)((e) - fr_base))
#define DFJ_KERNEL(name) \
static __attribute__((noinline)) void name(u8 *g, const u8 *jsrc, uint32_t src0, u8 *jdst, uint32_t dst0, u8 *fr, uint32_t fr_base, \
        uint32_t esp, uint32_t ecx, const double *xin, uint16_t sw0, const int p24) { \
    uint32_t eax = 0, ebx = src0, esi = dst0; double x[8]; const unsigned top0 = (sw0 >> 11) & 7u; \
    uint32_t swbase = sw0 & ~0x7D00u, ax_sw = 0; int fl_z = 0, fl_s = 0; \
    (void)eax; (void)ax_sw; (void)fl_z; (void)fl_s; (void)swbase; (void)top0; (void)g; \
    for (int i = 0; i < 5; i++) x[i] = xin[i]; \
    goto DJL(449862); \
    DFJ_LOOP_BODY \
    DJL(exit): return; \
}
DFJ_KERNEL(dfj_k_fast)
#define DFJH_KERNEL(name, TAG, ENT, CTR) \
static __attribute__((noinline)) void name(u8 *g, const u8 *jk, const u8 *jsrc, uint32_t src0, u8 *jdst, uint32_t dst0, u8 *fr, uint32_t fr_base, \
        uint32_t esp, uint32_t cnt, const double *xin, uint16_t sw0, const int p24, volatile uint32_t *jwp) { \
    uint32_t eax = 0, ecx = 0, edx = 0, ebx = src0, esi = dst0, edi = 0, jw = 0; double x[8]; const unsigned top0 = (sw0 >> 11) & 7u; \
    uint32_t swbase = sw0 & ~0x7D00u, ax_sw = 0; int fl_z = 0, fl_s = 0; \
    (void)eax; (void)ecx; (void)edx; (void)edi; (void)ax_sw; (void)fl_z; (void)fl_s; (void)swbase; (void)top0; (void)g; (void)jk; (void)jw; \
    CTR = cnt; for (int i = 0; i < 6; i++) x[i] = xin[i]; for (int i = 6; i < 8; i++) x[i] = 0.0; \
    goto DJL(ENT); \
    DFJ_LOOP_BODY_##TAG \
    DJL(exit): *jwp = jw; return; \
}
DFJH_KERNEL(dfj_k0f_fast, 0F, 448a12, ecx)
DFJH_KERNEL(dfj_k13_fast, 13, 449d52, ecx)
DFJH_KERNEL(dfj_k11_fast, 11, 449408, ecx)
#undef R
#define R(x) (p24 ? r24(x) : (x))
DFJ_KERNEL(dfj_k_exact)
DFJH_KERNEL(dfj_k0f_exact, 0F, 448a12, ecx)
DFJH_KERNEL(dfj_k13_exact, 13, 449d52, ecx)
DFJH_KERNEL(dfj_k11_exact, 11, 449408, ecx)
#undef R
#define R(x) (p24 ? (double)(float)(x) : (x))
#undef DJS
#undef DJD
#undef DJL
#undef DFR

/* the job (worker thread) */
static void dfjh_run(dfj_t *j);
static void dfj_run(void *arg) {
    dfj_t *j = (dfj_t *)arg;
    if (j->ty) { dfjh_run(j); return; }
    const uint64_t t0 = sa2v_plat_mono_us();
    const uint32_t bytes = j->n * 0x18u;
    u8 fr[0x6c];
    memcpy(j->buf, j->g + j->dst0, bytes);
    memcpy(fr, j->fr, 0x6c);
    const uint32_t csr0 = dfr_csr();
    dfr_setcsr(csr0 & ~DFR_FMASK);
    dfj_k_fast(j->g, j->src, j->src0, j->buf, j->dst0, fr, j->fr_base, j->esp, j->n, j->x, j->sw0, j->p24);
    if (j->p24 && dfr_flags()) {             /* (double)(float) may differ from the x87 24-bit rounding: redo exactly */
        memcpy(j->buf, j->g + j->dst0, bytes);
        memcpy(fr, j->fr, 0x6c);
        dfj_k_exact(j->g, j->src, j->src0, j->buf, j->dst0, fr, j->fr_base, j->esp, j->n, j->x, j->sw0, j->p24);
        j->redo++;
    }
    dfr_setcsr(csr0);
    memcpy(j->g + j->dst0, j->buf, bytes);
    j->us += (uint32_t)(sa2v_plat_mono_us() - t0);
}

/* main thread, inside body_dfm12 at the loop's first entry (DFJ_ENTRY): post vertices 0..n-2, return how many */
static __attribute__((noinline)) uint32_t dfj_entry(uint8_t *g, const uint8_t *fr, uint32_t fr_base, uint32_t esp, uint32_t ebx,
        uint32_t esi, uint32_t ecx, double x0, double x1, double x2, double x3, double x4, uint16_t sw0, int p24) {
    dfj_arm = 0;
    const int32_t n = (int32_t)ecx;
    if (n < 2) { DS.small++; return 0; }
    const uint32_t k = (uint32_t)n - 1u, bytes = k * 0x18u, all = (uint32_t)n * 0x18u;
    if (bytes > DFJ_CAP) { DS.big++; return 0; }
    if (ebx < esi + all && esi < ebx + all) { DS.overlap++; return 0; }   /* source and destination must not alias */
    if (__builtin_expect(sa2v_dfj_ticket != 0, 0)) dfj_join(DFJ_J_ENTRY);   /* single global J: drain any in-flight job before overwriting */
    J.g = g; J.src0 = ebx; J.dst0 = esi; J.n = k; J.fr_base = fr_base; J.esp = esp; J.p24 = p24; J.sw0 = sw0; J.ty = 0;
    J.x[0] = x0; J.x[1] = x1; J.x[2] = x2; J.x[3] = x3; J.x[4] = x4;
    memcpy(J.fr, fr, 0x6c);
    memcpy(J.src, g + ebx, bytes);
    const uint32_t t = sa2v_vj_aux_post(dfj_run, &J);
    if (!t) { DS.noworker++; return 0; }
    __atomic_store_n(&sa2v_dfj_ticket, t, __ATOMIC_RELEASE);
    DS.deferred++; DS.verts += k;
    return k;
}
static void dfj_join(int why) {
    const uint32_t t = sa2v_dfj_ticket;
    if (!t) return;
    if (!sa2v_vj_aux_done(t)) DS.waits[why]++;
    DS.wait_us += sa2v_vj_aux_wait(t);
    DS.joins[why]++;
    __atomic_store_n(&sa2v_dfj_ticket, 0u, __ATOMIC_RELEASE);
    sa2v_heap_dfj_hook = 0;
    if (J.ty == 1) dfjh_post_join();
}
void sa2v_dfj_join_display(void) { dfj_join(DFJ_J_DISPLAY); }   /* display-pass entry (sa2v_cpu_sections.c) */
static uintptr_t dfj_main_tp;   /* the thread that posts (the main guest thread) */
static void dfj_heap_join(uint32_t lo, uint32_t hi) {   /* crt/sa2v_heap.c: a free of a block overlapping the job's destination, on the main thread */
    if (sa2v_dfj_ticket && sa2v_self_tp() == dfj_main_tp && lo < J.dst0 + J.n * 0x18u && J.dst0 < hi) dfj_join(DFJ_J_HEAP);
}
void sa2v_dfj_sync(void) { if (sa2v_dfj_ticket) dfj_join(DFJ_J_SYNC); }   /* live A/B switch, shutdown */
#if defined(SA2V_DFJ_WRAP_FREE)
void *__real_sub_447910(void *, uint32_t, void *);
void *__wrap_sub_447910(void *s, uint32_t pc, void *g) {     /* Delete_Jiggle (ESI = jiggle): frees the copy model */
    if (sa2v_dfj_ticket) dfj_join(DFJ_J_FREE);
    return __real_sub_447910(s, pc, g);
}
#endif
#if defined(SA2V_DFJ_WRAP_SONICDISP)
void *__real_sub_720090(void *, uint32_t, void *);
void *__wrap_sub_720090(void *s, uint32_t pc, void *g) {     /* Sonic's display: swaps the copy model into the head node */
    if (sa2v_dfj_ticket) dfj_join(DFJ_J_SONICDISP);
    return __real_sub_720090(s, pc, g);
}
#endif

/* verify (deform_job=2): the split call (joined at once) and the inline call from the same snapshot; every output byte */
static u8 dv_save[0x8000 + 0x300 + 0x14], dv_out[0x8000 + 0x300 + 0x14];
static u8 dv_st0[8 * 4 + 2 + 8 * 8], dv_st1[8 * 4 + 2 + 8 * 8];
static void dv_state(const u8 *s, u8 *o) {
    static const unsigned ro[8] = {N_EAX, N_ECX, N_EDX, N_EBX, N_EBP, N_ESI, N_EDI, N_ESP};
    for (int i = 0; i < 8; i++) memcpy(o + 4 * i, s + ro[i], 4);
    memcpy(o + 32, s + N_SW, 2);
    for (int i = 0; i < 8; i++) memcpy(o + 34 + 8 * i, s + N_ST0 + N_STS * i, 8);
}
static void dv_state_put(u8 *s, const u8 *o) {
    static const unsigned ro[8] = {N_EAX, N_ECX, N_EDX, N_EBX, N_EBP, N_ESI, N_EDI, N_ESP};
    for (int i = 0; i < 8; i++) memcpy(s + ro[i], o + 4 * i, 4);
    memcpy(s + N_SW, o + 32, 2);
    for (int i = 0; i < 8; i++) memcpy(s + N_ST0 + N_STS * i, o + 34 + 8 * i, 8);
}
static void dv_mem(const u8 *g, uint32_t d, uint32_t n, uint32_t E, uint32_t r, u8 *o) {
    memcpy(o, g + d, n); memcpy(o + 0x8000, g + E - 0x300, 0x300); memcpy(o + 0x8300, g + r, 0x14);
}
static void dv_mem_put(u8 *g, uint32_t d, uint32_t n, uint32_t E, uint32_t r, const u8 *o) {
    memcpy(g + d, o, n); memcpy(g + E - 0x300, o + 0x8000, 0x300); memcpy(g + r, o + 0x8300, 0x14);
}
static __attribute__((noinline)) void *dfj_verify(u8 *s, u8 *g, uint32_t pc) {
    const uint32_t r = rd32(s + N_EAX), E = rd32(s + N_ESP);
    const uint32_t d = rd32(g + rd32(g + rd32(g + r + 0x18) + 4)) + 8;
    const int32_t c = (int16_t)rd16z(g + r + 2);
    const uint32_t n = c > 0 ? 0x18u * (uint32_t)c : 0;
    if (n > 0x8000u) { DS.v_skip++; return dfm12_run(s, g, pc); }
    dv_state(s, dv_st0); dv_mem(g, d, n, E, r, dv_save);
    dfj_arm = 1; dfm12_run(s, g, pc); dfj_arm = 0;      /* the split call */
    if (sa2v_dfj_ticket) dfj_join(DFJ_J_VERIFY);
    dv_state(s, dv_st1); dv_mem(g, d, n, E, r, dv_out);
    dv_state_put(s, dv_st0); dv_mem_put(g, d, n, E, r, dv_save);
    dfm12_run(s, g, pc);                                /* the inline call: its result is kept */
    u8 st[sizeof dv_st0]; dv_state(s, st);
    const int br = memcmp(st, dv_st1, sizeof st) != 0, bd = memcmp(g + d, dv_out, n) != 0;
    const int bs = memcmp(g + E - 0x300, dv_out + 0x8000, 0x300) != 0, bc = memcmp(g + r, dv_out + 0x8300, 0x14) != 0;
    DS.v_regs += (uint32_t)br; DS.v_dst += (uint32_t)bd; DS.v_stack += (uint32_t)bs; DS.v_rec += (uint32_t)bc;
    if (br | bd | bs | bc) DS.v_bad++; else DS.v_ok++;
    return g;
}

/* 0x4479E0 type 0x12 with deform_job on */
static __attribute__((noinline)) void *dfj_call(u8 *s, u8 *g, uint32_t pc) {
    DS.calls++;
    const uint32_t ret = rd32(g + rd32(s + N_ESP));
    if (!sa2v_dfj_objdepth || (ret != 0x7195A9u && ret != 0x7196C1u) || !pc24(s)) { DS.outside++; return dfm12_run(s, g, pc); }
    if (!sa2v_vj_worker_alive()) { DS.noworker++; return dfm12_run(s, g, pc); }
    if (sa2v_deform_job == 2) return dfj_verify(s, g, pc);
    dfj_arm = 1;
    void *rv = dfm12_run(s, g, pc);
    if (dfj_arm) { dfj_arm = 0; DS.notarm++; }         /* the loop was not reached (count <= 0, too big, slow path) */
    return rv;
}

/* ============================================================================ dfj_hunt (branch dfjhunt, docs/DFJ_HUNT.md)
 * run.cfg dfj_hunt=1: the same job for the hunters' deform calls: Knuckles type 0x0F (446 vertices, deform_nat2's body) and Rouge type 0x11
 * (478 vertices, deform_nat3's body), called once a tick from the hunter main 0x728D70 at 0x72A0E4 (host census, tools/dfjhunt: DFSTAT; the
 * Rouge calls of types 0x0E / 0x0D at 0x729ED6 / 0x729F14 stay inline). dfj_hunt=2 = verify (the split call joined at once vs the inline call
 * from the same snapshot, every output byte). Needs deform_nat2=1 (0x0F) / deform_nat3=1 (0x11) and the core-3 worker.
 * READERS (VERIFIED, host access trap tools/dfjhunt/census.c mode 1, AM / SH / DC / DL 600 frames standing + 1500 moving, DFHIT lines): of the
 * destination vertices [[[rec+0x18]+4]]+8 only the hunter display callbacks (0x72EF20 / 0x72DCE0 Knuckles, 0x730970 / 0x72E390 Rouge)
 * read them, through the chunk draw 0x42E440 / 0x42ED60 / 0x426CC0, inside the display pass; nothing reads or writes them in the task
 * lists, the collision passes or by another thread. Joins: J1 every 0x4479E0 entry, J2 the display pass entry (sa2v_cpu_sections.c), J3
 * Delete_Jiggle 0x447910 (0x72D8A0, the hunters' delete, calls it), heap (any guest heap op on the main thread: the copy model is freed
 * there), tick (the first object list of the next tick), sync (live A/B, shutdown), fallback (the main-side redo).
 * Exactness: the prologue, the tail and every register / flag / frame byte stay on main (as deform_job); the job runs vertices 0..k-1 on private
 * copies (source snapshot, destination copy, frame, loop constants read at the post) and writes back the destination words that changed.
 * Neither loop makes a guest call (the loop with the _ftol / njSin pair, 0x447A65, is type 0x00, not a hunter's), so the job leaves no stack
 * words behind: the tail is the last vertex, as deform_job. */
#define DFJH_MIN 8u
static struct {
    uint32_t calls, deferred, verts, outside, small, big, overlap, noworker, notarm, stackdev, tailmax;
    uint32_t v_ok, v_bad, v_regs, v_rec, v_dst, v_stack, v_skip, v_st;
} DH[4];
static __attribute__((noinline)) uint32_t dfjh_entry(int ty, uint8_t *g, const uint8_t *fr, uint32_t fr_base, uint32_t esp, uint32_t ebx, uint32_t esi,
        uint32_t cnt, double x0, double x1, double x2, double x3, double x4, double x5, uint16_t sw0, int p24) {
    dfjh_arm = 0;
    const int32_t n = (int32_t)cnt;
    const uint32_t tail = ty == 1 ? dfjh_T1 : 1u;
    dfj_main_tp = sa2v_self_tp();
    if (n < 2) { DH[ty].small++; return 0; }
    if ((uint32_t)n < tail + DFJH_MIN) { DH[ty].small++; return 0; }
    if (tail > DH[ty].tailmax) DH[ty].tailmax = tail;
    const uint32_t k = (uint32_t)n - tail, bytes = k * 0x18u, all = (uint32_t)n * 0x18u;
    if (bytes > DFJ_CAP) { DH[ty].big++; return 0; }
    if (ebx < esi + all && esi < ebx + all) { DH[ty].overlap++; return 0; }
    if (__builtin_expect(sa2v_dfj_ticket != 0, 0)) dfj_join(DFJ_J_ENTRY);   /* single global J: drain any in-flight job before overwriting */
    J.g = g; J.src0 = ebx; J.dst0 = esi; J.n = k; J.fr_base = fr_base; J.esp = esp; J.p24 = p24; J.sw0 = sw0; J.ty = ty;
    J.x[0] = x0; J.x[1] = x1; J.x[2] = x2; J.x[3] = x3; J.x[4] = x4; J.x[5] = x5; J.w60 = 0;
    memcpy(J.fr, fr, 0x6c);
    memcpy(J.src, g + ebx, bytes);
    if (ty == 1) dfj_snap_0F(g, J.jk); else if (ty == 3) dfj_snap_13(g, J.jk); else dfj_snap_11(g, J.jk);
    const uint32_t t = sa2v_vj_aux_post(dfj_run, &J);
    if (!t) { DH[ty].noworker++; return 0; }
    __atomic_store_n(&sa2v_dfj_ticket, t, __ATOMIC_RELEASE);
    sa2v_heap_dfj_hook = dfj_heap_join;
    DH[ty].deferred++; DH[ty].verts += k;
    return k;
}
/* join of a type 0x0F job: the path-dependent frame slot [esp+0x60] (a dead temp) ends as the LAST writer left it. The job's range is before the tail; if the
 * tail wrote it, main's value is the inline one. If only the job's range wrote it, the slot differs (a dead word below ESP after the return): counted
 * (stackdev, dfj_hunt=2 verify shows it as a stack mismatch) and the tail grows so it does not happen again. */
static void dfjh_post_join(void) {
    if (J.w60 && !dfjh_tw_pend) {
        DH[1].stackdev++;
#if !defined(__arm__)
        if (dfjh_mut == 4) return;   /* mutant 4: the tail stays 1 (no adaptation) */
#endif
        const uint32_t need = dfjh_T1 + (J.n - J.w60 + 1u) + 8u;
        if (need > dfjh_T1) dfjh_T1 = need > 512u ? 512u : need;
    }
}
static void dfjh_run(dfj_t *j) {
    const uint64_t t0 = sa2v_plat_mono_us();
    const uint32_t bytes = j->n * 0x18u;
    u8 fr[0x6c];
    uint32_t cnt = j->n;
    memcpy(j->buf, j->g + j->dst0, bytes);
    memcpy(fr, j->fr, 0x6c);
    const uint32_t csr0 = dfr_csr();
    dfr_setcsr(csr0 & ~DFR_FMASK);
    if (j->ty == 1) dfj_k0f_fast(j->g, j->jk, j->src, j->src0, j->buf, j->dst0, fr, j->fr_base, j->esp, cnt, j->x, j->sw0, j->p24, &j->w60);
    else if (j->ty == 3) dfj_k13_fast(j->g, j->jk, j->src, j->src0, j->buf, j->dst0, fr, j->fr_base, j->esp, cnt, j->x, j->sw0, j->p24, &j->w60);
    else dfj_k11_fast(j->g, j->jk, j->src, j->src0, j->buf, j->dst0, fr, j->fr_base, j->esp, cnt, j->x, j->sw0, j->p24, &j->w60);
    if (j->p24 && dfr_flags()) {             /* (double)(float) may differ from the x87 24-bit rounding: redo exactly */
        memcpy(j->buf, j->g + j->dst0, bytes);
        memcpy(fr, j->fr, 0x6c);
        if (j->ty == 1) dfj_k0f_exact(j->g, j->jk, j->src, j->src0, j->buf, j->dst0, fr, j->fr_base, j->esp, cnt, j->x, j->sw0, j->p24, &j->w60);
        else if (j->ty == 3) dfj_k13_exact(j->g, j->jk, j->src, j->src0, j->buf, j->dst0, fr, j->fr_base, j->esp, cnt, j->x, j->sw0, j->p24, &j->w60);
        else dfj_k11_exact(j->g, j->jk, j->src, j->src0, j->buf, j->dst0, fr, j->fr_base, j->esp, cnt, j->x, j->sw0, j->p24, &j->w60);
        j->redo++;
    }
    dfr_setcsr(csr0);
#if !defined(__arm__)
    if (dfjh_mut == 1) for (uint32_t v = 5; v < j->n; v += 16) memcpy(j->buf + 0x18u * v, j->g + j->dst0 + 0x18u * v, 0x18);   /* every 16th vertex "not run" */
    if (dfjh_mut == 2) { static unsigned c; if (++c % 7 == 0) j->buf[(c * 4u) % bytes] ^= 1u; }   /* one output bit flipped now and then */
#endif
    u8 *d = j->g + j->dst0;   /* only the words the kernel changed: the untouched words of the vertices (normals ...) are never rewritten */
    for (uint32_t o = 0; o < bytes; o += 4) {
#if !defined(__arm__)
        if (dfjh_mut == 3 && (o >> 2) % 13u == 5u) continue;   /* every 13th word not written back */
#endif
        const uint32_t v = rd32(j->buf + o);
        if (v != rd32(d + o)) wr32(d + o, v);
    }
    j->us += (uint32_t)(sa2v_plat_mono_us() - t0);
}
static __attribute__((noinline)) void *dfjh_plain(u8 *s, u8 *g, uint32_t pc, int ty) { return (ty == 1 || ty == 3) ? dfm2_run(s, g, pc, 0) : dfm3_run(s, g, pc, 0); }
/* verify (dfj_hunt=2): as dfj_verify; the x87 slots are dead after the return (not compared: counted in v_st) */
static __attribute__((noinline)) void *dfjh_verify(u8 *s, u8 *g, uint32_t pc, int ty) {
    const uint32_t r = rd32(s + N_EAX), E = rd32(s + N_ESP);
    const uint32_t d = rd32(g + rd32(g + rd32(g + r + 0x18) + 4)) + 8;
    const int32_t c = (int16_t)rd16z(g + r + 2);
    const uint32_t n = c > 0 ? 0x18u * (uint32_t)c : 0;
    if (n > 0x8000u) { DH[ty].v_skip++; return dfjh_plain(s, g, pc, ty); }
    dv_state(s, dv_st0); dv_mem(g, d, n, E, r, dv_save);
    dfjh_arm = ty; dfjh_plain(s, g, pc, ty); dfjh_arm = 0;      /* the split call */
    if (sa2v_dfj_ticket) dfj_join(DFJ_J_VERIFY);
    dv_state(s, dv_st1); dv_mem(g, d, n, E, r, dv_out);
    dv_state_put(s, dv_st0); dv_mem_put(g, d, n, E, r, dv_save);
    dfjh_plain(s, g, pc, ty);                                   /* the inline call: its result is kept */
    u8 st[sizeof dv_st0]; dv_state(s, st);
    const int br = memcmp(st, dv_st1, 34) != 0, bd = memcmp(g + d, dv_out, n) != 0;
    const int bs = memcmp(g + E - 0x300, dv_out + 0x8000, 0x300) != 0, bc = memcmp(g + r, dv_out + 0x8300, 0x14) != 0;
#if !defined(__arm__)
    if (bs && getenv("SA2V_DFJ_DIAG")) { static unsigned nd; if (nd++ < 5) { fprintf(stderr, "DFJDIAG ty %d E %08x stack diffs (E-off: job-split / inline):", ty, E);
        for (uint32_t o = 0; o < 0x300; o += 4) { const uint32_t a = rd32(g + E - 0x300 + o), b = rd32(dv_out + 0x8000 + o); if (a != b) fprintf(stderr, " -%x: %08x/%08x", 0x300 - o, b, a); } fprintf(stderr, "\n"); } }
#endif
    DH[ty].v_st += memcmp(st + 34, dv_st1 + 34, 64) != 0;
    DH[ty].v_regs += (uint32_t)br; DH[ty].v_dst += (uint32_t)bd; DH[ty].v_stack += (uint32_t)bs; DH[ty].v_rec += (uint32_t)bc;
    if (br | bd | bs | bc) DH[ty].v_bad++; else DH[ty].v_ok++;
    return g;
}
/* 0x4479E0 type 0x0F (ty 1) / 0x11 (ty 2) / Shadow 0x13 (ty 3) */
static __attribute__((noinline)) void *dfjh_call(u8 *s, u8 *g, uint32_t pc, int ty) {
    DH[ty].calls++;
    const uint32_t ret = rd32(g + rd32(s + N_ESP));
    const int ret_ok = (ty == 3) ? (ret == 0x7195A9u || ret == 0x7196C1u) : (ret == 0x72A0E4u);
    if (!sa2v_dfj_objdepth || !ret_ok || !pc24(s)) { DH[ty].outside++; return dfjh_plain(s, g, pc, ty); }
    if (!sa2v_vj_worker_alive()) { DH[ty].noworker++; return dfjh_plain(s, g, pc, ty); }
    if (sa2v_dfj_hunt == 2) return dfjh_verify(s, g, pc, ty);
    dfjh_arm = ty;
    const uint32_t tw0 = dfjh_tw;
    void *rv = dfjh_plain(s, g, pc, ty);
    if (dfjh_arm) { dfjh_arm = 0; DH[ty].notarm++; }
    else if (sa2v_dfj_ticket && J.ty == ty) dfjh_tw_pend = dfjh_tw != tw0;
    return rv;
}
/* the entry of an object list 0x46F8C0 at depth 0 (sa2v_cpu_sections.c): list 0 is the first of a tick; only a hunter job is joined (Sonic's job (ty 0) is left to the display) */
void sa2v_dfj_join_tick(void *state, void *memory) {
    if (!sa2v_dfj_ticket || !J.ty) return;
    if (rd32((const u8 *)memory + rd32((const u8 *)state + N_ESP) + 4u) == 0) dfj_join(DFJ_J_TICK);
}
int sa2v_dfjh_line(char *b, int cap) {
    if (!sa2v_dfj_hunt && !DH[1].calls && !DH[2].calls && !DH[3].calls) return 0;
    int k = snprintf(b, (size_t)cap, "DFJHUNT mode %d", sa2v_dfj_hunt);
    static const char *const nm[4] = {"", "0f", "11", "13"};
    for (int i = 1; i < 4 && k > 0 && k < cap; i++)
        if (i < 3 || DH[i].calls)
        k += snprintf(b + k, (size_t)(cap - k), " | %s: calls %u deferred %u (%u v) inline: outside %u small %u big %u overlap %u no-worker %u not-reached %u tail %u stackdev %u verify ok %u bad %u (regs %u rec %u dst %u stack %u) deadST %u skip %u",
            nm[i], DH[i].calls, DH[i].deferred, DH[i].verts, DH[i].outside, DH[i].small, DH[i].big,
            DH[i].overlap, DH[i].noworker, DH[i].notarm, DH[i].tailmax, DH[i].stackdev, DH[i].v_ok, DH[i].v_bad, DH[i].v_regs, DH[i].v_rec, DH[i].v_dst, DH[i].v_stack, DH[i].v_st, DH[i].v_skip);
    return k;
}

/* J1 for a hunter job (ty != 0): another 0x4479E0 call (the type 0x00 objects of the object lists call it too) conflicts with the pending job only when its source
 * or destination vertex array overlaps the job's destination range [dst0, dst0 + k * 0x18); a type whose extent is not count * 0x18 (the chunk lists 0x0D / 0x0E,
 * the rand types ...) joins as before. The job reads no other live guest memory (its inputs are snapshots) and writes only that range. */
static int dfjh_conflict(const u8 *s, const u8 *g) {
    const uint32_t r = rd32(s + N_EAX);
    switch (g[r]) {
    case 0x00: case 0x0F: case 0x11: case 0x12: case 0x13: break;
    default: return 1;
    }
    const int32_t c = (int16_t)rd16z(g + r + 2);
    if (c <= 0) return 0;   /* nothing is read or written */
    const uint32_t n = 0x18u * (uint32_t)c, d = rd32(g + rd32(g + rd32(g + r + 0x18) + 4)) + 8, sa = rd32(g + rd32(g + rd32(g + r + 0x14) + 4)) + 8;
    const uint32_t lo = J.dst0, hi = J.dst0 + J.n * 0x18u;
    return (d < hi && lo < d + n) || (sa < hi && lo < sa + n);
}
int sa2v_dfj_line(char *b, int cap) {
    if (!sa2v_deform_job && !DS.calls && !sa2v_dfj_hunt && !DH[1].calls && !DH[2].calls) return 0;
    return snprintf(b, (size_t)cap,
        "DEFORMJOB mode %d calls %u deferred %u (%u v) | inline: outside %u small %u big %u overlap %u no-worker %u not-reached %u | "
        "joins entry %u display %u free %u fallback %u verify %u sonicdisp %u sync %u heap %u tick %u, waited %u/%u/%u/%u/%u/%u/%u/%u/%u = %.3f ms | job %.3f ms redo %u | "
        "verify ok %u bad %u (regs %u rec %u dst %u stack %u) skip %u | hunt mode %d: 0f calls %u deferred %u, 11 calls %u deferred %u",
        sa2v_deform_job, DS.calls, DS.deferred, DS.verts, DS.outside, DS.small, DS.big, DS.overlap, DS.noworker, DS.notarm,
        DS.joins[0], DS.joins[1], DS.joins[2], DS.joins[3], DS.joins[4], DS.joins[5], DS.joins[6], DS.joins[7], DS.joins[8], DS.waits[0], DS.waits[1],
        DS.waits[2], DS.waits[3], DS.waits[4], DS.waits[5], DS.waits[6], DS.waits[7], DS.waits[8], (double)DS.wait_us / 1000.0, (double)J.us / 1000.0, J.redo,
        DS.v_ok, DS.v_bad, DS.v_regs, DS.v_rec, DS.v_dst, DS.v_stack, DS.v_skip, sa2v_dfj_hunt, DH[1].calls, DH[1].deferred, DH[2].calls, DH[2].deferred);
}
void sa2v_dfj_dump(void (*sink)(const char *)) {
    char b[900];
    if (sa2v_dfj_line(b, sizeof b)) {
        if (sink) sink(b);
#if !defined(__arm__)
        else fprintf(stderr, "%s\n", b);
#endif
    }
    if (sa2v_dfjh_line(b, sizeof b)) {
        if (sink) sink(b);
#if !defined(__arm__)
        else fprintf(stderr, "%s\n", b);
#endif
    }
}

/* run.cfg deform_stats=1 (perf-20261112, diagnostic, default 0): per deformer type, calls, vertex-count sum and wall time of the whole
 * 0x4479E0 call (DEFORMSTAT log line, main.c). Off = one load and a predicted branch per call. Does not change what runs. */
int sa2v_deform_stats;
uint32_t sa2v_dfs_calls[256], sa2v_dfs_cnt[256]; uint64_t sa2v_dfs_us[256];
extern uint64_t sa2v_plat_mono_us(void);
static void *sub_4479e0_run(void *state, uint32_t pc, void *memory);
void *sub_4479e0(void *state, uint32_t pc, void *memory) {
    if (__builtin_expect(sa2v_deform_stats, 0)) {
        const u8 *s = (const u8 *)state, *g = (const u8 *)memory; const uint32_t r = rd32(s + N_EAX);
        const unsigned ty = g[r]; const uint32_t c = rd16z(g + r + 2);
        const uint64_t t0 = sa2v_plat_mono_us();
        void *ret = sub_4479e0_run(state, pc, memory);
        sa2v_dfs_us[ty] += sa2v_plat_mono_us() - t0; sa2v_dfs_calls[ty]++; sa2v_dfs_cnt[ty] += c;
        return ret;
    }
    return sub_4479e0_run(state, pc, memory);
}
static inline __attribute__((always_inline)) void *sub_4479e0_run(void *state, uint32_t pc, void *memory) {
#if !defined(__arm__)
    if (__builtin_expect(ds_on | dt_on, 0)) return dfm_research(state, pc, memory);
#endif
    if (__builtin_expect(sa2v_dfj_ticket != 0, 0) && (!J.ty || dfjh_conflict((u8 *)state, (const u8 *)memory))) dfj_join(DFJ_J_ENTRY);   /* J1: this call reads the destination */
    if (sa2v_deform_nat) {
        u8 *s = (u8 *)state, *g = (u8 *)memory;
        if (g[rd32(s + N_EAX)] == 0x12) return sa2v_deform_job ? dfj_call(s, g, pc) : dfm12_run(s, g, pc);
    }
    if (sa2v_deform_nat2) {
        u8 *s = (u8 *)state, *g = (u8 *)memory;
        const unsigned ty = g[rd32(s + N_EAX)];
        if (ty == 0x0F && sa2v_dfj_hunt && sa2v_deform_nat2 == 1) return dfjh_call(s, g, pc, 1);
        if (ty == 0x13 && (sa2v_deform_job || sa2v_dfj_hunt) && sa2v_deform_nat2 == 1) return dfjh_call(s, g, pc, 3);
        if (ty == 0x0F || ty == 0x13) return dfm2_run(s, g, pc, sa2v_deform_nat2 == 2);
    }
    if (sa2v_deform_nat3) {
        u8 *s = (u8 *)state, *g = (u8 *)memory;
        const unsigned ty = g[rd32(s + N_EAX)];
        if (ty == 0x11 && sa2v_dfj_hunt && sa2v_deform_nat3 == 1) return dfjh_call(s, g, pc, 2);
        if (ty == 0x0Eu && sa2v_deform_nat3 == 1 && pc24(s) && dfr_lean()) { dfm3_fast_0e(s, g, rd32(s + N_EAX), rd32(s + N_ESP)); return g; }
        if (ty == 0x0Du && sa2v_deform_nat3 == 1 && pc24(s) && dfr_lean()) { dfm3_fast_0d(s, g, rd32(s + N_EAX), rd32(s + N_ESP)); return g; }
        if (ty == 0x11 || ty == 0x0D || ty == 0x00) return dfm3_run(s, g, pc, sa2v_deform_nat3 == 2);
    }
    return dfm_4479e0(state, pc, memory);
}
