/* sa2v_leafdirect.h: P4-C "matrix leaves without the guest call protocol" (Phase 4 helper 2026-10-28, docs/PHASE4_CENSUS.md
 * 6.2, work/phase4/RESULT.md). Behind run.cfg leaf_inline= (host env SA2V_LEAF_INLINE), default 0 = unchanged.
 *
 * The native callers (the x86c-generated bodies and the hand natives) reach the Ninja matrix leaves through a guest call:
 * every register and the status word stored to the state, the leaf native reading them back, its result registers stored,
 * all of them reloaded (CALL macro / gcall_f). Here the leaves are plain C functions on the caller's register variables:
 *   0x426CC0 njCalcPoint, 0x426E40 njMultiMatrix     the hand natives' semantics (sa2v_native_ninja.c / _ninja2.c): no
 *                                                     frame written, results as theirs;
 *   0x426D50 (point by the current matrix), 0x4273B0 (3x3 times a vector), 0x427470 njTranslate, 0x4274E0 / 0x4275B0 /
 *   0x427680 the rotations                           the x86c natives' semantics (sa2v_native_logic.c / _logic2.c): the
 *                                                     same x87 dataflow (R = PC24 rounding r24, or double at PC53), the same
 *                                                     guest stack frame writes (saved registers, the matrix copy, the
 *                                                     njSin / njCos frames, the float temporaries) and result registers.
 * The return address is still written by the caller (as before). The status word is not touched (the leaves leave TOP and,
 * in the CALL convention, the condition bits as they find them); no x87 values are passed (d0 = d1 = 0 at all these sites).
 * Proven against the translated leaves by tools/x87sem/difftest/leaf_direct_diff.sh (registers, every compared byte of
 * memory including the stack frames for the x86c ones).
 *
 * Use: include after the file's own helpers and sa2v_native_trig.h (u8, rd32, wr32, ldf, r24, r24_wide, trig_sin /
 * trig_cos); the hand natives call lfd_426cc0 directly; the x86c CALL macros carry LFD_HOOK(va, ret) before the guest call,
 * empty unless -DSA2V_LEAF_DIRECT_X86C (see the note at the end). LFD_VA folds at compile time (va is a literal at every
 * call site), so other call sites are unchanged. */
#ifndef SA2V_LEAFDIRECT_H
#define SA2V_LEAFDIRECT_H
__attribute__((weak)) int sa2v_leaf_inline;   /* run.cfg leaf_inline= (main.c); one definition across the files that include this */
#if !defined(__arm__)
#include <stdlib.h>
__attribute__((constructor)) static void lfd_env(void) { const char *e = getenv("SA2V_LEAF_INLINE"); if (e) sa2v_leaf_inline = atoi(e); }
#endif
#ifndef LFD_MUTANT
#define LFD_MUTANT 0   /* difftest self-check only: 1 = 0x426D50 frame cell clobbered, 2 = 0x4274E0 sign, 3 = njCalcPoint point flag */
#endif
#ifndef LFD_COUNT
#if defined(__arm__) && !defined(SA2V_NATIVE_COUNTERS)
#define LFD_COUNT(i) ((void)0)
#else
__attribute__((weak)) uint64_t sa2v_lfd_cnt[8];   /* host research: direct calls per leaf (sa2v_skelnat.c prints LEAFINL lines) */
#define LFD_COUNT(i) (sa2v_lfd_cnt[i]++)
#endif
#endif
static inline float lfd_f(const u8 *g, uint32_t a) { return ldf(g + a); }
/* a float store from the x87 (the x86c natives' stf: a NaN stored is quiet) */
static inline void lfd_st(u8 *g, uint32_t a, double v) {
    float f = (float)v; uint32_t u; memcpy(&u, &f, 4);
    if ((u & 0x7F800000u) == 0x7F800000u && (u & 0x007FFFFFu)) u |= 0x00400000u;
    wr32(g + a, u);
}
#define LR(x) (p24 ? r24(x) : (x))

/* 0x426CC0 njCalcPoint (eax matrix, ecx vector, edx out, byte [E+4]: 0 = point): sa2v_native_ninja.c's arithmetic */
static __attribute__((noinline)) void lfd_426cc0(u8 *g, uint32_t E, int p24, uint32_t eax, uint32_t ecx, uint32_t edx) {
    const u8 *m = g + eax, *v = g + ecx;
    const int point = (g[E + 4] == 0) ^ (LFD_MUTANT == 3);
    float r0, r1, r2;
    if (p24) {
        float x = ldf(m + 0x04) * ldf(v + 4) + ldf(m + 0x00) * ldf(v + 0); x = x + ldf(m + 0x08) * ldf(v + 8);
        float y = ldf(m + 0x10) * ldf(v + 0) + ldf(m + 0x14) * ldf(v + 4); y = y + ldf(m + 0x18) * ldf(v + 8);
        float z = ldf(m + 0x20) * ldf(v + 0) + ldf(m + 0x24) * ldf(v + 4); z = z + ldf(m + 0x28) * ldf(v + 8);
        if (point) { x = ldf(m + 0x0C) + x; y = ldf(m + 0x1C) + y; z = ldf(m + 0x2C) + z; }
        r0 = x; r1 = y; r2 = z;
    } else {
        double x = (double)ldf(m + 0x04) * ldf(v + 4) + (double)ldf(m + 0x00) * ldf(v + 0); x = x + (double)ldf(m + 0x08) * ldf(v + 8);
        double y = (double)ldf(m + 0x10) * ldf(v + 0) + (double)ldf(m + 0x14) * ldf(v + 4); y = y + (double)ldf(m + 0x18) * ldf(v + 8);
        double z = (double)ldf(m + 0x20) * ldf(v + 0) + (double)ldf(m + 0x24) * ldf(v + 4); z = z + (double)ldf(m + 0x28) * ldf(v + 8);
        float fx = (float)x, fy = (float)y, fz = (float)z;
        if (point) { fx = (float)((double)ldf(m + 0x0C) + fx); fy = (float)((double)ldf(m + 0x1C) + fy); fz = (float)((double)ldf(m + 0x2C) + fz); }
        r0 = fx; r1 = fy; r2 = fz;
    }
    u8 *o = g + edx;
    memcpy(o, &r0, 4); memcpy(o + 4, &r1, 4); memcpy(o + 8, &r2, 4);
    LFD_COUNT(0);
}
/* 0x426E40 njMultiMatrix (eax A, ecx B, edx out): sub_426e40 of sa2v_native_ninja2.c */
static inline float lfd_mmf(const u8 *a, const u8 *b, int j) {
    float x = ldf(a + 4) * ldf(b + 0x10 + 4 * j) + ldf(a) * ldf(b + 4 * j);
    return x + ldf(b + 0x20 + 4 * j) * ldf(a + 8);
}
static inline double lfd_mmd(const u8 *a, const u8 *b, int j) {
    double x = (double)ldf(a + 4) * ldf(b + 0x10 + 4 * j) + (double)ldf(a) * ldf(b + 4 * j);
    return x + (double)ldf(b + 0x20 + 4 * j) * ldf(a + 8);
}
static __attribute__((noinline)) void lfd_426e40(u8 *g, uint32_t E, int p24, uint32_t *eax, uint32_t *ecx, uint32_t *edx) {
    const uint32_t A = *eax, B = *ecx, O = *edx;
    if (!(A && B && O)) return;
    float ca[12], cb[12];
    const u8 *pa = g + A, *pb = g + B;
    uint32_t abase = A, bbase = B;
    if (A == O) { for (int k = 0; k < 12; k++) ca[k] = ldf(g + A + 4 * k); pa = (const u8 *)ca; abase = E - 0x30; }
    if (B == O) { for (int k = 0; k < 12; k++) cb[k] = ldf(g + B + 4 * k); pb = (const u8 *)cb; bbase = E - 0x30; }
    u8 *o = g + O;
    for (int i = 0; i < 3; i++, pa += 16, o += 16) {
        float r[4];
        if (p24) { r[0] = lfd_mmf(pa, pb, 0); r[1] = lfd_mmf(pa, pb, 1); r[2] = lfd_mmf(pa, pb, 2); r[3] = lfd_mmf(pa, pb, 3) + ldf(pa + 12); }
        else { r[0] = (float)lfd_mmd(pa, pb, 0); r[1] = (float)lfd_mmd(pa, pb, 1); r[2] = (float)lfd_mmd(pa, pb, 2); r[3] = (float)(lfd_mmd(pa, pb, 3) + ldf(pa + 12)); }
        for (int j = 0; j < 4; j++) memcpy(o + 4 * j, &r[j], 4);
    }
    *eax = abase + 0x38; *ecx = bbase; *edx = O + 0x30;
    LFD_COUNT(1);
}
/* 0x426D50: the point ecx through the current matrix [0x1A557FC] to edx (temporaries in its frame E-0Ch..E-4); EAX = M */
static __attribute__((noinline)) void lfd_426d50(u8 *g, uint32_t E, int p24, uint32_t *eax, uint32_t ecx, uint32_t edx) {
    const uint32_t M = rd32(g + 0x01A557FCu), T = E - 0x0C;
    *eax = M;
    const double v0 = lfd_f(g, ecx), v1 = lfd_f(g, ecx + 4), v2 = lfd_f(g, ecx + 8);
    lfd_st(g, T, LR(LR(LR(lfd_f(g, M + 4) * v1) + LR(lfd_f(g, M) * v0)) + LR(lfd_f(g, M + 8) * v2)));
    lfd_st(g, T + 4, LR(LR(LR(lfd_f(g, M + 0x10) * v0) + LR(lfd_f(g, M + 0x14) * v1)) + LR(lfd_f(g, M + 0x18) * v2)));
    lfd_st(g, T + 8, LR(LR(LR(lfd_f(g, M + 0x20) * v0) + LR(lfd_f(g, M + 0x24) * v1)) + LR(lfd_f(g, M + 0x28) * v2)));
#if LFD_MUTANT == 1
    wr32(g + T + 8, 0);
#endif
    lfd_st(g, T, LR(lfd_f(g, M + 0x0C) + (double)lfd_f(g, T)));
    lfd_st(g, T + 4, LR(lfd_f(g, M + 0x1C) + (double)lfd_f(g, T + 4)));
    lfd_st(g, T + 8, LR(lfd_f(g, M + 0x2C) + (double)lfd_f(g, T + 8)));
    lfd_st(g, edx, lfd_f(g, T)); lfd_st(g, edx + 4, lfd_f(g, T + 4)); lfd_st(g, edx + 8, lfd_f(g, T + 8));
    LFD_COUNT(2);
}
/* 0x4273B0: the 3x3 part of ecx times the vector eax to edx (rows 1 / 2 through the frame E-8 / E-4) */
static __attribute__((noinline)) void lfd_4273b0(u8 *g, uint32_t E, int p24, uint32_t eax, uint32_t ecx, uint32_t edx) {
    const uint32_t T = E - 8;
    const double v0 = lfd_f(g, eax), v1 = lfd_f(g, eax + 4), v2 = lfd_f(g, eax + 8);
    lfd_st(g, T, LR(LR(LR(lfd_f(g, ecx + 0x10) * v0) + LR(lfd_f(g, ecx + 0x14) * v1)) + LR(lfd_f(g, ecx + 0x18) * v2)));
    lfd_st(g, T + 4, LR(LR(LR(lfd_f(g, ecx + 0x20) * v0) + LR(lfd_f(g, ecx + 0x24) * v1)) + LR(lfd_f(g, ecx + 0x28) * v2)));
    lfd_st(g, edx, LR(LR(LR(lfd_f(g, ecx + 4) * v1) + LR(lfd_f(g, ecx) * v0)) + LR(lfd_f(g, ecx + 8) * v2)));
    lfd_st(g, edx + 4, lfd_f(g, T)); lfd_st(g, edx + 8, lfd_f(g, T + 4));
    LFD_COUNT(3);
}
/* 0x427470 njTranslate (eax matrix, floats x, y, z at [E+4..E+0Ch]); nothing for a null matrix */
static __attribute__((noinline)) void lfd_427470(u8 *g, uint32_t E, int p24, uint32_t eax) {
    if (!eax) return;
    const double x = lfd_f(g, E + 4), y = lfd_f(g, E + 8), z = lfd_f(g, E + 0x0C);
    lfd_st(g, eax + 0x0C, LR(LR(LR(lfd_f(g, eax + 8) * z) + LR(LR(lfd_f(g, eax) * x) + LR(lfd_f(g, eax + 4) * y))) + lfd_f(g, eax + 0x0C)));
    lfd_st(g, eax + 0x1C, LR(LR(LR(LR(lfd_f(g, eax + 0x10) * x) + LR(lfd_f(g, eax + 0x14) * y)) + LR(lfd_f(g, eax + 0x18) * z)) + lfd_f(g, eax + 0x1C)));
    lfd_st(g, eax + 0x2C, LR(LR(LR(lfd_f(g, eax + 0x28) * z) + LR(LR(y * lfd_f(g, eax + 0x24)) + LR(x * lfd_f(g, eax + 0x20)))) + lfd_f(g, eax + 0x2C)));
    LFD_COUNT(4);
}
/* the rotations (ebx matrix, the angle at [E+4]): kind 0 = 0x4274E0 (X), 1 = 0x4275B0 (Y), 2 = 0x427680 (Z). The frame as
 * the guest writes it: saved EBP at E-3Ch (always), ESI / EDI at E-40h / E-44h, the matrix copy at E-30h..E-4, the
 * njSin / njCos calls (return addresses at E-48h, their frames below), the sine / cosine slots E-38h / E-34h and the
 * negated sine over one of them. Registers out: EAX / ECX / EDX as njCos leaves them (unchanged on the early exit). */
static __attribute__((noinline)) void lfd_rot(u8 *g, uint32_t E, int p24, int kind, uint32_t ebx, uint32_t ebp, uint32_t esi, uint32_t edi,
                                             uint32_t *eax, uint32_t *ecx, uint32_t *edx) {
    static const uint32_t rs[3] = {0x0042750Eu, 0x004275DEu, 0x004276AEu}, rc[3] = {0x00427519u, 0x004275E9u, 0x004276B9u};
    wr32(g + E - 0x3C, ebp);
    const uint32_t ang = rd32(g + E + 4);
    if (!ebx || !ang) return;
    wr32(g + E - 0x40, esi); wr32(g + E - 0x44, edi);
    for (uint32_t k = 0; k < 0x30; k += 4) wr32(g + E - 0x30 + k, rd32(g + ebx + k));
    const uint32_t ss = kind == 1 ? E - 0x38 : E - 0x34, cs = kind == 1 ? E - 0x34 : E - 0x38;
    wr32(g + E - 0x48, rs[kind]);
    float t = trig_sin(g, E - 0x48, ebx + 0x30, ang, p24, eax, ecx, edx);
    { uint32_t u; memcpy(&u, &t, 4); wr32(g + ss, u); }
    wr32(g + E - 0x48, rc[kind]);
    t = trig_cos(g, E - 0x48, ebx + 0x30, ang, p24, eax, ecx, edx);
    { uint32_t u; memcpy(&u, &t, 4); wr32(g + cs, u); }
    const double sn = lfd_f(g, ss), cn = lfd_f(g, cs);
    lfd_st(g, ss, -sn);
    const double ns = lfd_f(g, ss);
    const uint32_t C = E - 0x30;   /* the copy: m[i] at C + 4 i */
#define MC(i) ((double)lfd_f(g, C + 4 * (i)))
    if (kind == 0) {        /* 0x4274E0 */
        lfd_st(g, ebx + 0x04, LR(LR(MC(2) * sn) + LR(MC(1) * cn)));
        lfd_st(g, ebx + 0x08, LR(LR(MC(2) * cn) + LR(MC(1) * ns)));
        lfd_st(g, ebx + 0x14, LR(LR(MC(5) * cn) + LR(MC(6) * sn)));
        lfd_st(g, ebx + 0x18, LR(LR(MC(5) * ns) + LR(MC(6) * cn)));
        lfd_st(g, ebx + 0x24, LR(LR((LFD_MUTANT == 2 ? ns : sn) * MC(10)) + LR(MC(9) * cn)));
        lfd_st(g, ebx + 0x28, LR(LR(ns * MC(9)) + LR(MC(10) * cn)));
    } else if (kind == 1) { /* 0x4275B0 */
        lfd_st(g, ebx + 0x00, LR(LR(MC(0) * cn) + LR(ns * MC(2))));
        lfd_st(g, ebx + 0x08, LR(LR(MC(2) * cn) + LR(MC(0) * sn)));
        lfd_st(g, ebx + 0x10, LR(LR(ns * MC(6)) + LR(MC(4) * cn)));
        lfd_st(g, ebx + 0x18, LR(LR(MC(4) * sn) + LR(MC(6) * cn)));
        lfd_st(g, ebx + 0x20, LR(LR(ns * MC(10)) + LR(MC(8) * cn)));
        lfd_st(g, ebx + 0x28, LR(LR(sn * MC(8)) + LR(cn * MC(10))));
    } else {                /* 0x427680 */
        lfd_st(g, ebx + 0x00, LR(LR(MC(1) * sn) + LR(MC(0) * cn)));
        lfd_st(g, ebx + 0x04, LR(LR(MC(1) * cn) + LR(MC(0) * ns)));
        lfd_st(g, ebx + 0x10, LR(LR(MC(4) * cn) + LR(MC(5) * sn)));
        lfd_st(g, ebx + 0x14, LR(LR(MC(4) * ns) + LR(MC(5) * cn)));
        lfd_st(g, ebx + 0x20, LR(LR(sn * MC(9)) + LR(MC(8) * cn)));
        lfd_st(g, ebx + 0x24, LR(LR(ns * MC(8)) + LR(MC(9) * cn)));
    }
#undef MC
    LFD_COUNT(5 + kind);
}
#define LFD_VA(va) ((va) == 0x426cc0u || (va) == 0x426e40u || (va) == 0x426d50u || (va) == 0x4273b0u || (va) == 0x427470u || \
                    (va) == 0x4274e0u || (va) == 0x4275b0u || (va) == 0x427680u)
/* the leaf at the CALL site: E = esp - 4 (the leaf's entry ESP, its return address there) */
#define LFD_CALL(va) do { const uint32_t E_ = (uint32_t)(esp - 4); \
        switch (va) { \
        case 0x426cc0u: lfd_426cc0(g, E_, p24, eax, ecx, edx); break; \
        case 0x426e40u: lfd_426e40(g, E_, p24, &eax, &ecx, &edx); break; \
        case 0x426d50u: lfd_426d50(g, E_, p24, &eax, ecx, edx); break; \
        case 0x4273b0u: lfd_4273b0(g, E_, p24, eax, ecx, edx); break; \
        case 0x427470u: lfd_427470(g, E_, p24, eax); break; \
        case 0x4274e0u: lfd_rot(g, E_, p24, 0, ebx, ebp, esi, edi, &eax, &ecx, &edx); break; \
        case 0x4275b0u: lfd_rot(g, E_, p24, 1, ebx, ebp, esi, edi, &eax, &ecx, &edx); break; \
        case 0x427680u: lfd_rot(g, E_, p24, 2, ebx, ebp, esi, edi, &eax, &ecx, &edx); break; \
        default: break; } } while (0)
/* The CALL-macro hook is compiled in only with -DSA2V_LEAF_DIRECT_X86C (default off): measured on the Vita compiler it
 * grows the four x86c files by 54 KB of text (ninja2 135 -> 156 KB, logic4 72 -> 85, objnat 32 -> 40, camnat 49 -> 61; the
 * two paths at every call site defeat the register allocation and get tail-duplicated) for ~180 leaf calls per frame on
 * this route (host LEAFINL counts): not worth the I-cache. The default build takes only the hand natives' call sites
 * (0x4926D0, 0x42B400 in sa2v_native_ninja2.c: ~760 njCalcPoint per frame). */
#if defined(SA2V_LEAF_DIRECT_X86C)
#define LFD_HOOK(va, ret) if (LFD_VA(va) && sa2v_leaf_inline) { wr32(g + (uint32_t)(esp - 4), (ret)); LFD_CALL(va); break; }
#else
#define LFD_HOOK(va, ret)
#endif
#endif
