
/* ---- indirect calls (CRI vtable methods): the target read before the push, as the guest does, then the translated code's own
 * route __remill_function_call(state, target, memory) (as sa2v_stagenat.c's CALLI for 0x82F6E0). Unlike that one, x87 values
 * may cross these calls (0x83AA10: the AISAC methods +0x10 and the control method [+0x3C] return a float in ST0; x86c's
 * X86C_IDELTA_AT gives the per-site delta), so live values go to the state slots and come back exactly as CALL does. The difftest
 * (tools/crinat/crinat_diff.c) has recording fakes behind __remill_function_call that check the ST-in values and push the ST-out ones. */
void *__remill_function_call(void *, uint32_t, void *);
#ifndef CN_ICALL
#define CN_ICALL __remill_function_call
#endif
void *CN_ICALL(void *, uint32_t, void *);
#define CALLI(tv, ret, d0, d1) do { \
        const uint32_t tgt_ = (tv); \
        for (unsigned i_ = 0; i_ < (d0); i_++) memcpy(s + N_ST0 + N_STS * ((top0 - (d0) + i_) & 7u), &x[i_], 8); \
        { const uint16_t sw_ = (uint16_t)(swbase | (((top0 - (d0)) & 7u) << 11)); memcpy(s + N_SW, &sw_, 2); } \
        wr32(g + (uint32_t)(esp - 4), (ret)); \
        wr32(s + N_EAX, eax); wr32(s + N_ECX, ecx); wr32(s + N_EDX, edx); wr32(s + N_EBX, ebx); \
        wr32(s + N_EBP, ebp); wr32(s + N_ESI, esi); wr32(s + N_EDI, edi); wr32(s + N_ESP, esp - 4); \
        CN_ICALL(s, tgt_, g); MARK(SELF); \
        eax = rd32(s + N_EAX); ecx = rd32(s + N_ECX); edx = rd32(s + N_EDX); ebx = rd32(s + N_EBX); \
        ebp = rd32(s + N_EBP); esi = rd32(s + N_ESI); edi = rd32(s + N_EDI); esp = rd32(s + N_ESP); \
        { uint16_t sw_; memcpy(&sw_, s + N_SW, 2); swbase = sw_ & ~0x3800u; } \
        for (unsigned i_ = 0; i_ < (d1); i_++) memcpy(&x[i_], s + N_ST0 + N_STS * ((top0 - (d1) + i_) & 7u), 8); \
    } while (0)

/* REP MOVSD (DF = 0, as the translated code assumes) as one block copy (cn_copy) when that is the same as the element loop: the two ranges
 * do not overlap and neither wraps the 32-bit guest space; else the literal loop (a forward element copy over an overlap
 * replicates a pattern). 0x845250 copies 0xEC dwords (944 B) from its argument to this+0x28, 0x845650 8 dwords from
 * this+0x3D8 to this+0x28: disjoint in every call seen (CRINAT slow counter). cri_nat bit 8 re-checks every fast copy
 * (destination bytes == source bytes right after the copy). */
extern int sa2v_cri_nat;
/* cn_copy: a fixed-size guest copy (n a multiple of 4) without the library call. On the Vita newlib's memcpy tail-calls
 * sceClibMemcpy (DTrace cn1210a: the 944-B copy moved into the system-library bucket, +0.49 points); here 64-byte NEON blocks
 * (vld1/vst1 .8: no alignment requirement), then 16-byte blocks, then words. Host: memcpy (inlined for constant sizes). */
#if defined(__arm__) && defined(__ARM_NEON)
#include <arm_neon.h>
static inline __attribute__((always_inline)) void cn_copy(u8 *d, const u8 *s, uint32_t n) {
    while (n >= 64) {
        const uint8x16_t a = vld1q_u8(s), b = vld1q_u8(s + 16), c = vld1q_u8(s + 32), e = vld1q_u8(s + 48);
        vst1q_u8(d, a); vst1q_u8(d + 16, b); vst1q_u8(d + 32, c); vst1q_u8(d + 48, e);
        s += 64; d += 64; n -= 64;
    }
    while (n >= 16) { vst1q_u8(d, vld1q_u8(s)); s += 16; d += 16; n -= 16; }
    while (n >= 4) { wr32(d, rd32(s)); s += 4; d += 4; n -= 4; }
}
#else
static inline __attribute__((always_inline)) void cn_copy(u8 *d, const u8 *s, uint32_t n) { memcpy(d, s, n); }
#endif
static uint32_t cn_rep_fast, cn_rep_slow, cn_rep_checks, cn_rep_bad;   /* CRINAT counters (main thread; statistics) */
static __attribute__((noinline, cold)) void cn_rep_check(const u8 *g, uint32_t src, uint32_t dst, uint32_t n) {
    cn_rep_checks++; if (memcmp(g + src, g + dst, n)) cn_rep_bad++;
}
#define CN_REP_MOVSD() do { \
        const uint32_t n_ = ecx << 2; \
        if (ecx && ecx < 0x40000000u && esi <= 0xFFFFFFFFu - n_ && edi <= 0xFFFFFFFFu - n_ && (esi + n_ <= edi || edi + n_ <= esi)) { \
            cn_copy(g + edi, g + esi, n_); \
            if (__builtin_expect(sa2v_cri_nat & 8, 0)) cn_rep_check(g, esi, edi, n_); \
            esi += n_; edi += n_; ecx = 0; cn_rep_fast++; \
        } else { cn_rep_slow += ecx != 0; while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; } } \
    } while (0)

/* lean PC24 rounding for 0x845650 (docs/LEAN_ROUND.md: plain (double)(float) differs from the exact wide-exponent PC24 rounding only
 * when the conversion raises the overflow or underflow flag, OFC / UFC on the Vita, OE / UE on the host). The body's one callee
 * 0x839FC0 may clear the flags itself (the translated top0 clones read and clear them), so the flags gathered so far are saved
 * before that call and the callee's own flags are dropped after it (the callee is exact on its own). Only in the p24 == 2 copy. */
static uint32_t cn_fl_acc;   /* main thread (0x845650's only caller thread, host census) */
#define CN_FLAGS_SAVE() do { if (p24 == 2) cn_fl_acc |= lean_csr() & LEAN_FM; } while (0)
#define CN_FLAGS_CLEAR() do { if (p24 == 2) lean_setcsr(lean_csr() & ~LEAN_FM); } while (0)
