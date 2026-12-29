/* ---- x87 control word (FNSTCW / FLDCW) and FISTP for 0x6368B0 (copied from runtime/native/sa2v_native_logic4.c /
 * sa2v_aud2_env.c, the x86c contract): the translated FLDCW writes the state's CW and sets the host rounding mode from its
 * RC (sa2_x87_fesetround); here the CW lives in cw_ (and the state, written at every FLDCW, so callees see it), the host
 * mode is set lazily (X86C_RCSYNC, emitted by x86c before every rounding x87 operation, call and return after a FLDCW);
 * FISTP m64 rounds by cw_'s RC. A FLDCW that changes the precision field traps (p24 is fixed at entry; 0x6368B0 only ORs
 * 0C00h into the stored word and restores it). SN_CW_DECL goes after X86C_PROLOGUE_N in such a body. */
int sa2_x87_fesetround(int x86);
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
/* FISTP m64: the integer indefinite 8000000000000000h out of range (and for NaN) */
static inline __attribute__((always_inline)) uint64_t fist64(double v, uint32_t cw) {
    const double r = rint_rc(v, (cw >> 10) & 3u);
    return (r >= -9223372036854775808.0 && r < 9223372036854775808.0) ? (uint64_t)(int64_t)r : 0x8000000000000000ull;
}
static inline void wr64(u8 *p, uint64_t v) { memcpy(p, &v, 8); }
#define SN_CW_DECL \
    uint32_t cw_; { uint16_t c_; memcpy(&c_, s + N_CW, 2); cw_ = c_; } \
    const uint32_t pc0_ = (cw_ >> 8) & 3u; uint32_t rc_host = cw_ & 0xC00u; (void)pc0_; (void)rc_host;
#define X86C_FNSTCW() (cw_)
#define X86C_FLDCW(v) do { \
        cw_ = (uint32_t)(v); { const uint16_t c_ = (uint16_t)cw_; memcpy(s + N_CW, &c_, 2); } \
        if (((cw_ >> 8) & 3u) != pc0_) __builtin_trap(); \
    } while (0)
#define X86C_RCSYNC() do { if ((cw_ & 0xC00u) != rc_host) { rc_host = cw_ & 0xC00u; sa2_x87_fesetround((int)rc_host); } } while (0)
#define X86C_FIST64(v) fist64((v), cw_)

/* ---- indirect calls for 0x82F6E0 (vtable methods): the target read before the push, as the guest does, then the
 * translated code's own route __remill_function_call(state, target, memory) (as sa2v_native_snd2.c's CALLI); 0x82F6E0
 * has no x87 instruction, so no x87 value crosses its calls (x86c checks d0 = d1 = 0 there). */
void *__remill_function_call(void *, uint32_t, void *);
#define CALLI(tv, ret, d0, d1) do { \
        _Static_assert((d0) == 0 && (d1) == 0, "x87 values across an indirect call"); \
        const uint32_t tgt_ = (tv); \
        { const uint16_t sw_ = (uint16_t)(swbase | ((top0 & 7u) << 11)); memcpy(s + N_SW, &sw_, 2); } \
        wr32(g + (uint32_t)(esp - 4), (ret)); \
        wr32(s + N_EAX, eax); wr32(s + N_ECX, ecx); wr32(s + N_EDX, edx); wr32(s + N_EBX, ebx); \
        wr32(s + N_EBP, ebp); wr32(s + N_ESI, esi); wr32(s + N_EDI, edi); wr32(s + N_ESP, esp - 4); \
        __remill_function_call(s, tgt_, g); MARK(SELF); \
        eax = rd32(s + N_EAX); ecx = rd32(s + N_ECX); edx = rd32(s + N_EDX); ebx = rd32(s + N_EBX); \
        ebp = rd32(s + N_EBP); esi = rd32(s + N_ESI); edi = rd32(s + N_EDI); esp = rd32(s + N_ESP); \
        { uint16_t sw_; memcpy(&sw_, s + N_SW, 2); swbase = sw_ & ~0x3800u; } \
    } while (0)
/* REP MOVSD (DF = 0, as the translated code assumes) as one memmove when that is the same as the element loop: the
 * destination does not start inside (source, source + n) (a forward element copy over such an overlap replicates a
 * pattern; every other placement equals memmove), and neither range wraps the 32-bit guest space; else the literal loop.
 * 0x82F6E0 copies 0xEC dwords from this+0x18 to this+0x3C8 (adjacent, no overlap) every call. */
static uint32_t sn_rep_fast, sn_rep_slow, sn82_calls, sn82_checks, sn82_bad;   /* STAGENATV counters (racy across threads: statistics) */
extern int sa2v_stage_nat;
/* stage_nat bit 8: the copied bytes equal the source bytes right after the copy (the source is not written by a copy that
 * memmove may do: destination outside (source, source + n)), byte for byte */
static __attribute__((noinline, cold)) void sn_rep_check(const u8 *g, uint32_t src, uint32_t dst, uint32_t n) {
    sn82_checks++; if (src + n <= dst || dst + n <= src) { if (memcmp(g + src, g + dst, n)) sn82_bad++; }
}
#define SN_REP_MOVSD() do { \
        const uint32_t n_ = ecx << 2; \
        if (ecx && ecx < 0x40000000u && (uint32_t)(edi - esi) >= n_ && esi <= 0xFFFFFFFFu - n_ && edi <= 0xFFFFFFFFu - n_) { \
            memmove(g + edi, g + esi, n_); \
            if (__builtin_expect(sa2v_stage_nat & 8, 0)) sn_rep_check(g, esi, edi, n_); \
            esi += n_; edi += n_; ecx = 0; sn_rep_fast++; \
        } else { sn_rep_slow += ecx != 0; while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; } } \
    } while (0)

/* ---- stage_nat bit 256: the Ninja matrix leaves (0x426CC0 0x426E40 0x426D50 0x4273B0 0x427470 0x4274E0 0x4275B0 0x427680) at
 * the call sites of these bodies without the guest call protocol: sa2v_leafdirect.h's LFD_CALL (P4-C, host-proven against the
 * translated leaves by tools/x87sem/difftest/leaf_direct_diff.sh: the same x87 dataflow, guest stack frame writes and result
 * registers). The header's own hook (-DSA2V_LEAF_DIRECT_X86C, run.cfg leaf_inline=) stays off here; this one is gated by the
 * stage_nat bit and, at compile time, requires that no x87 value crosses the call (d0 = d1 = 0 at every such site: the leaf
 * is entered with an empty x87 stack and leaves it empty, which LFD_CALL does not touch). 2026-11-14, FPS hunt Dry Lagoon:
 * the swarm update 0x4E69B0 and the display roots 0x647CA0 / 0x6475A0 / 0x640730 make ~37 % of the leaf calls of the stage. */
extern int sa2v_stage_nat;
#undef LFD_HOOK
#define LFD_HOOK(va, ret, d0, d1) \
    if (LFD_VA(va) && (sa2v_stage_nat & 256)) { \
        _Static_assert(!LFD_VA(va) || ((d0) == 0 && (d1) == 0), "x87 values across a direct matrix leaf"); \
        wr32(g + (uint32_t)(esp - 4), (ret)); LFD_CALL(va); break; }

/* divide error (#DE) of 0x647CA0's DIV ECX with ECX = 3 (unreachable there: the dividend is 32 bit): the translated code's
 * StopFailure, __remill_error(state, next pc, memory) with the registers in the state (as sa2v_native_logic4.c) */
void *__remill_error(void *, uint32_t, void *);
#define X86C_DIVERR(next) do { \
        wr32(s + N_EAX, eax); wr32(s + N_ECX, ecx); wr32(s + N_EDX, edx); wr32(s + N_EBX, ebx); \
        wr32(s + N_EBP, ebp); wr32(s + N_ESI, esi); wr32(s + N_EDI, edi); wr32(s + N_ESP, esp); \
        __remill_error(s, (next), g); goto out; \
    } while (0)

/* ---- 0x426BF0 (the 3x4 -> 4x4 matrix copy at EAX from ECX, ECX = 0: nothing; the 0x41FDE0 matrix upload) as a direct copy: the same
 * twelve float loads / stores in the order of the guest code (ldf / stf as the x86c bodies: a NaN stored is quiet), then the constant
 * [0x8AF004] into +0xC / +0x1C / +0x2C and 1.0 into +0x3C; the callee's frame holds nothing (no x87 value in or out, the status word
 * untouched, no register written). Taken with stage_nat bit 256 or 1024 (SN_D426BF0_BITS: the difftest's recording-fake build uses 256). */
#ifndef SN_D426BF0_BITS
#define SN_D426BF0_BITS (256 | 1024)
#endif
static inline __attribute__((always_inline)) void sn_426bf0(u8 *g, uint32_t eax, uint32_t ecx) {
    if (!ecx) return;
    static const uint8_t mp[12][2] = {{0x00, 0x00}, {0x04, 0x10}, {0x08, 0x20}, {0x0c, 0x30}, {0x10, 0x04}, {0x14, 0x14},
                                      {0x18, 0x24}, {0x1c, 0x34}, {0x20, 0x08}, {0x24, 0x18}, {0x28, 0x28}, {0x2c, 0x38}};
    for (int i = 0; i < 12; i++) stf(g + (uint32_t)(eax + mp[i][1]), (float)(double)ldf(g + (uint32_t)(ecx + mp[i][0])));
    const float k = ldf(g + 0x8af004u);
    stf(g + (uint32_t)(eax + 0x0c), k); stf(g + (uint32_t)(eax + 0x1c), k); stf(g + (uint32_t)(eax + 0x2c), k);
    stf(g + (uint32_t)(eax + 0x3c), LFD_MUTANT == 4 ? 2.0f : 1.0f);   /* LFD_MUTANT=4: difftest self-check */
}
#undef LFD_HOOK
#define LFD_HOOK(va, ret, d0, d1) \
    if ((va) == 0x426bf0u && (sa2v_stage_nat & SN_D426BF0_BITS)) { \
        _Static_assert((va) != 0x426bf0u || ((d0) == 0 && (d1) == 0), "x87 values across a direct matrix copy"); \
        wr32(g + (uint32_t)(esp - 4), (ret)); sn_426bf0(g, eax, ecx); break; } \
    if (LFD_VA(va) && (sa2v_stage_nat & 256)) { \
        _Static_assert(!LFD_VA(va) || ((d0) == 0 && (d1) == 0), "x87 values across a direct matrix leaf"); \
        wr32(g + (uint32_t)(esp - 4), (ret)); LFD_CALL(va); break; }
