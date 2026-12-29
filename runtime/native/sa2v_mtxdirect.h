/* sa2v_mtxdirect.h: run.cfg mtx_direct= (ab_live switchable; 2026-11-26, branch ov26-int7): the Ninja matrix leaves 0x426CC0 (njCalcPoint) and 0x426E40
 * (njMultiMatrix) at the CALL sites of three existing x86c natives as direct calls (sa2v_leafdirect.h's lfd_426cc0 / lfd_426e40: the same arithmetic
 * and results as the hand natives the guest call reaches, proven by tools/x87sem/difftest/leaf_direct_diff.sh and the stage_nat bit 256 verify boots),
 * without writing the registers / status word to the state and reloading them: sites by bit: 1 sa2v_drawwrap.c (0x426E40 from 0x716580 and the 0x42D340
 * chain), 2 sa2v_shadownat2.c (0x426CC0 at 0x42F656), 4 sa2v_sortdisp.c (0x426CC0 at 0x470E11); 8 = hardware VERIFY: at each enabled site the direct
 * leaf runs first on the output cells (snapshot / restore), then the guest leaf runs as before and its output is compared with the direct one
 * (counters MTXDIRECT per site: calls, equal, MISMATCH; NaN payload-only differences count equal). The guest leaf's result is kept.
 * Host harnesses (draw_wrap=2 / sort_disp=2 / the recording-fake difftests) see no leaf call when a site bit is on: run them with mtx_direct=0 (the
 * default); drawwrap's own record phase and sortdisp's sd_sb mode always take the guest call. Needs, before the include: u8, rd32, wr32, ldf, r24
 * (define MTXD_NEED_R24 when the file has none), pc24-style variable p24 in the bodies, registers as C variables eax .. esp. */
#ifndef SA2V_MTXDIRECT_H
#define SA2V_MTXDIRECT_H
#include <string.h>
#ifdef MTXD_NEED_R24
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
#include "sa2v_native_trig.h"
#include "sa2v_leafdirect.h"
__attribute__((weak)) int sa2v_mtx_direct;
__attribute__((weak)) uint32_t sa2v_mtxd_cnt[4][4];   /* per site (1 / 2 / 4 -> 0 / 1 / 2): calls, equal, mismatches, nan-only */
#if !defined(__arm__)
#include <stdlib.h>
__attribute__((constructor)) static void mtxd_env(void) { const char *e = getenv("SA2V_MTX_DIRECT"); if (e) sa2v_mtx_direct = atoi(e); }   /* host: SA2V_MTX_DIRECT=bits (12 = site 4 + verify: the harness's fakes still see every leaf call) */
#endif
static inline int mtxd_site(int bit) { return bit == 1 ? 0 : bit == 2 ? 1 : 2; }
/* first statement of a CALL macro body (after `do {`): the direct call (break) or the verify pre-run (falls through to the guest call) */
#define MTXD_HOOK(bit, va, ret, d0, d1, en) \
    uint8_t mv_pre_[48], mv_d_[48]; uint32_t mv_o_ = 0, mv_n_ = 0; \
    if (((va) == 0x426cc0u || (va) == 0x426e40u) && __builtin_expect(sa2v_mtx_direct & (bit), 0) && (en)) { \
        _Static_assert(!((va) == 0x426cc0u || (va) == 0x426e40u) || ((d0) == 0 && (d1) == 0), "x87 values across a direct matrix leaf"); \
        uint16_t cwv_; memcpy(&cwv_, (const uint8_t *)s + N_CW, 2); const int p24 = (cwv_ & 0x300u) == 0;   /* the live precision (sortdisp's p24 parameter is not the CW) */ \
        wr32(g + (uint32_t)(esp - 4), (ret)); \
        if (!(sa2v_mtx_direct & 8)) { LFD_CALL(va); break; } \
        const uint32_t sa_ = eax, sc_ = ecx, sd_ = edx; \
        mv_o_ = edx; mv_n_ = (va) == 0x426cc0u ? 12u : 48u; memcpy(mv_pre_, g + mv_o_, mv_n_); \
        LFD_CALL(va); \
        memcpy(mv_d_, g + mv_o_, mv_n_); memcpy(g + mv_o_, mv_pre_, mv_n_); eax = sa_; ecx = sc_; edx = sd_; \
    }
/* last statement of the CALL macro body: compare the guest leaf's output with the direct one */
#define MTXD_POST(bit) \
    if (__builtin_expect(mv_n_ != 0, 0)) { \
        uint32_t *c_ = sa2v_mtxd_cnt[mtxd_site(bit)]; c_[0]++; \
        if (!memcmp(g + mv_o_, mv_d_, mv_n_)) c_[1]++; \
        else { int nan_ = 1; for (uint32_t k_ = 0; k_ < mv_n_; k_ += 4) { uint32_t x_ = rd32(g + mv_o_ + k_), y_ = rd32(mv_d_ + k_); \
                   if (x_ != y_ && !((x_ & 0x7F800000u) == 0x7F800000u && (x_ & 0x7FFFFFu) && (y_ & 0x7F800000u) == 0x7F800000u && (y_ & 0x7FFFFFu))) nan_ = 0; } \
               if (nan_) { c_[1]++; c_[3]++; } else c_[2]++; } \
    }
#endif
