/* ==== end of the generated section ==== */

/* ---- the wrappers, the key and the hardware verify (hand-written; tools/stagenat/tail.c) ---- */
int sa2v_stage_nat;   /* run.cfg stage_nat= (main.c) / host env SA2V_STAGE_NAT: bit 1 0x4D55A0, 2 0x4E69B0, 4 0x7962B0, 8 verify,
                         16 0x647790, 32 0x46C730, 64 0x6368B0, 128 0x82F6E0 (247 = all natives, 255 = all + verify),
                         256 direct matrix leaves inside these bodies, 512 0x647CA0 + 0x6475A0 + 0x640730 (Dry Lagoon display roots) */
#if !defined(__arm__)
static int sv_mut;    /* host-only mutant of the verify (SA2V_STAGEV_MUT=1..4): flips one byte of the native's recorded result */
#include <stdio.h>
int sa2v_stagenat_v_line(char *, int);
static void sn_exit_dump(void) { char b[900]; if (sa2v_stagenat_v_line(b, sizeof b) > 0) fprintf(stderr, "%s\n", b); }   /* host: the STAGENATV line at exit */
__attribute__((constructor)) static void stagenat_env(void) {
    const char *e = getenv("SA2V_STAGE_NAT"); if (e) sa2v_stage_nat = atoi(e);
    e = getenv("SA2V_STAGEV_MUT"); if (e) sv_mut = atoi(e);
    if (sa2v_stage_nat & 8) atexit(sn_exit_dump);
}
#endif
#define SN_NAT(va, VA) \
static __attribute__((noinline)) void *nat_##va(void *state, uint32_t pc, void *memory) { \
    (void)pc; const uint32_t SELF = VA; MARK(SELF); u8 *s = (u8 *)state, *g = (u8 *)memory; \
    if (pc24(s)) body_##va(s, g, SELF, 1); else body_##va(s, g, SELF, 0); \
    return memory; }
SN_NAT(4d55a0, 0x4D55A0u)
SN_NAT(4e69b0, 0x4E69B0u)
SN_NAT(7962b0, 0x7962B0u)
SN_NAT(647790, 0x647790u)
SN_NAT(46c730, 0x46C730u)
SN_NAT(6368b0, 0x6368B0u)
SN_NAT(82f6e0, 0x82F6E0u)
SN_NAT(647ca0, 0x647CA0u)
SN_NAT(6475a0, 0x6475A0u)
SN_NAT(640730, 0x640730u)
SN_NAT(41fde0, 0x41FDE0u)

/* ---- stage_nat bit 8: hardware verify. What each function can write (read off its generated body: every wr32 / stf and
 * CALL site; callees: njSin 0x42AAB0 / njCos 0x42AC30 / _ftol 0x8287C0 / atan2 0x859B6A are pure, memset 0x7ACDE0 and the
 * matrix ops 0x427470 / 0x4275B0 / 0x4274E0 / 0x426CC0 write the current matrix at [0x1A557FC] (0x426CC0 its out point)
 * and their own frames), and so what is snapshotted, compared, restored:
 *   cpu    EAX..ESP, SW, CW, the FCOM status-flag bytes (N_SWF, 20): compared; the 8 x87 slots: counted apart (deadST: the
 *          stack is empty across these MSVC calls, the native keeps its values in C variables where the translated code
 *          leaves stale ones), as OBJNATV / DEFORMV do
 *   stack  [ESP-0x300, ESP+0x40) snapshotted / restored; COMPARED: the function's own frame and its argument slots
 *          (0x4D55A0 [ESP-0x20, ESP+0x10): it stores a float over its first argument; 0x4E69B0 [ESP-0x2C, ESP+0x10): it
 *          stores a float over its argument; 0x7962B0 [ESP-0x18, ESP+0x14)); below that: the callees' frames (dead)
 *   0x4D55A0  the centre [*(ESP+4), +12) and the half extents [*(ESP+8), +4), [*(ESP+0xC), +4) (pointers read at entry)
 *   0x4E69B0  the child object [*(ESP+4), +0x40) (njCalcPoint's out point +8, 0x7962B0's angles +0x14 / +0x18), the matrix
 *             stack [M, M+0x60) with M = [0x1A557FC] at entry (the pushed matrix at M+0x30) and the pointer dword itself
 *   0x7962B0  the angle out [*(ESP+0x10), +4) and [ESI, +4)
 *   0x647790 / 0x46C730  nothing but their frames (both return a flag in EAX; 0x46C730's callee 0x77FC30 is a pure length)
 *   0x6368B0  the object [*(ESP+4), +0x50) (+4C), its out block [obj+38, +0x78), the matrix stack [M, M+0x60) and the pointer; the CW
 *             (FLDCW) is part of the cpu block; the host rounding mode is back at the entry RC when either body returns
 *   0x82F6E0  NO two-run verify: its five vtable callees (CRI objects) have side effects that must not run twice. Bit 8 there
 *             re-checks each fast copy (destination == source bytes right after the memmove) and counts (SN82 fields of the
 *             STAGENATV line); the exactness proof is the host difftest (recording fakes behind __remill_function_call).
 * Status: SW, CW, C1 and the exception-flag bytes are compared, not the C0 / C2 / C3 flag bytes (the translated code leaves
 * them unspecified after arithmetic; every FNSTSW image is compared through EAX / SW), as the difftest does.
 * Skipped (counted, translated result used, nothing compared): a window outside 0x10000..0x10000000, or another thread or an
 * outer call already inside verify (static buffers; "busy": 0x4E69B0's verify runs 0x7962B0 translated in both of its runs).
 * Floats (the frames, 0x4D55A0's outputs, the matrix stack): a differing dword pair that is NaN on both sides counts as equal
 * (counted nan-only; NaN payloads are not fixed in C); integer windows (0x4E69B0's child object and the stack pointer,
 * 0x7962B0's BAMS angles, whose 0xFFFFxxxx values look like NaNs) are compared bit for bit. */
#include <stdio.h>
enum { SV_STK_LO = 0x300, SV_STK_HI = 0x40, SV_STK = SV_STK_LO + SV_STK_HI, SV_REGS = 32, SV_CPU = SV_REGS + 2 + 2 + 20,
       SV_NW = 4, SV_WMAX = 0x80, SV_GMAX = 0x10000000, SV_NF = 6 };
typedef struct { u8 cpu[SV_CPU]; u8 st[64]; u8 stk[SV_STK]; u8 w[SV_NW][SV_WMAX]; } svs_t;
typedef struct { uint32_t a[SV_NW], n[SV_NW], lo, hi; u8 exact[SV_NW]; } svw_t;   /* windows (exact: integer data, compared bit for bit) + the compared stack range [E-lo, E+hi) */
static svs_t sv_pre, sv_nat;
static int sv_busy;
enum { SVF_REGS, SVF_SW, SVF_STACK, SVF_W0, SVF_N = SVF_W0 + SV_NW };
static const char *const sv_fname[SVF_N] = {"regs", "sw", "frame", "out0", "out1", "out2", "out3"};
static struct { uint32_t calls, ok, bad, skip, dead_st, f[SVF_N], first_call, first_off; int first_f; } SV[SV_NF];   /* first_f: 0 = none, else field + 1 */
static uint32_t sv_busy_n, sv_nanonly;
static const unsigned sv_ro[8] = {N_EAX, N_ECX, N_EDX, N_EBX, N_EBP, N_ESI, N_EDI, N_ESP};
static void sv_get(svs_t *o, const u8 *s, const u8 *g, uint32_t E, const svw_t *w) {
    for (int i = 0; i < 8; i++) memcpy(o->cpu + 4 * i, s + sv_ro[i], 4);
    memcpy(o->cpu + 32, s + N_SW, 2); memcpy(o->cpu + 34, s + N_CW, 2); memcpy(o->cpu + 36, s + N_SWF, 20);
    for (int i = 0; i < 8; i++) memcpy(o->st + 8 * i, s + N_ST0 + N_STS * i, 8);
    memcpy(o->stk, g + E - SV_STK_LO, SV_STK);
    for (int k = 0; k < SV_NW; k++) if (w->n[k]) memcpy(o->w[k], g + w->a[k], w->n[k]);
}
static void sv_put(const svs_t *o, u8 *s, u8 *g, uint32_t E, const svw_t *w) {
    for (int i = 0; i < 8; i++) memcpy(s + sv_ro[i], o->cpu + 4 * i, 4);
    memcpy(s + N_SW, o->cpu + 32, 2); memcpy(s + N_CW, o->cpu + 34, 2); memcpy(s + N_SWF, o->cpu + 36, 20);
    for (int i = 0; i < 8; i++) memcpy(s + N_ST0 + N_STS * i, o->st + 8 * i, 8);
    memcpy(g + E - SV_STK_LO, o->stk, SV_STK);
    for (int k = 0; k < SV_NW; k++) if (w->n[k]) memcpy(g + w->a[k], o->w[k], w->n[k]);
}
static inline int sv_in(uint32_t a, uint32_t n) { return a >= 0x10000u && a <= SV_GMAX && n <= SV_GMAX - a; }
static int sv_first(const u8 *a, const u8 *b, uint32_t n) { for (uint32_t i = 0; i < n; i++) if (a[i] != b[i]) return (int)i; return -1; }
static int sv_first_nan(const u8 *a, const u8 *b, uint32_t n) {   /* n: a multiple of 4 */
    for (uint32_t i = 0; i + 4 <= n; i += 4) {
        const uint32_t x = rd32(a + i), y = rd32(b + i);
        if (x == y) continue;
        if ((x & 0x7F800000u) == 0x7F800000u && (x & 0x007FFFFFu) && (y & 0x7F800000u) == 0x7F800000u && (y & 0x007FFFFFu)) { sv_nanonly++; continue; }
        for (uint32_t k = 0; k < 4; k++) if (a[i + k] != b[i + k]) return (int)(i + k);
    }
    return -1;
}
/* the windows of function k from the entry state (ESP = E: the return address at [E]) */
static void sv_windows(int k, const u8 *s, const u8 *g, uint32_t E, svw_t *w) {
    memset(w, 0, sizeof *w);
    if (k == 0) { w->lo = 0x20; w->hi = 0x10; w->a[0] = rd32(g + E + 4); w->n[0] = 12; w->a[1] = rd32(g + E + 8); w->n[1] = 4; w->a[2] = rd32(g + E + 12); w->n[2] = 4; }
    else if (k == 1) { w->lo = 0x2C; w->hi = 0x10; w->a[0] = rd32(g + E + 4); w->n[0] = 0x40; w->a[1] = rd32(g + 0x1a557fcu); w->n[1] = 0x60; w->a[2] = 0x1a557fcu; w->n[2] = 4; w->exact[0] = w->exact[2] = 1; }
    else if (k == 3) { w->lo = 0x0C; w->hi = 0x04; }   /* 0x647790: its frame only (result in EAX) */
    else if (k == 4) { w->lo = 0x30; w->hi = 0x08; }   /* 0x46C730: its frame only (result in EAX; the float argument at [ESP+4] is read) */
    else if (k == 5) {   /* 0x6368B0(obj): +4C, the out block [obj+38] (+0 matrix copy, +30/+3C/+54/+60/+6C points), the matrix stack */
        const uint32_t o = rd32(g + E + 4);
        w->lo = 0x50; w->hi = 0x08; w->a[0] = o; w->n[0] = 0x50; w->a[1] = rd32(g + o + 0x38); w->n[1] = 0x78;
        w->a[2] = rd32(g + 0x1a557fcu); w->n[2] = 0x60; w->a[3] = 0x1a557fcu; w->n[3] = 4; w->exact[3] = 1; }
    else { w->lo = 0x18; w->hi = 0x14; w->a[0] = rd32(g + E + 0x10); w->n[0] = 4; w->a[1] = rd32(s + N_ESI); w->n[1] = 4; w->exact[0] = w->exact[1] = 1; }   /* BAMS ints */
}
typedef void *svfn(void *, uint32_t, void *);
static __attribute__((noinline)) void *sv_run(int k, svfn *nat, svfn *trn, void *state, uint32_t pc, void *memory) {
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (__atomic_exchange_n(&sv_busy, 1, __ATOMIC_ACQUIRE)) { sv_busy_n++; return trn(state, pc, memory); }
    SV[k].calls++;
#if !defined(__arm__)
    if ((SV[k].calls & 0x7FFu) == 0) { __atomic_store_n(&sv_busy, 0, __ATOMIC_RELEASE); sn_exit_dump(); __atomic_store_n(&sv_busy, 1, __ATOMIC_ACQUIRE); }   /* host: periodic STAGENATV line (the harness exits without atexit) */
#endif
    const uint32_t E = rd32(s + N_ESP);
    svw_t w; sv_windows(k, s, g, E, &w);
    int ok = sv_in(E - SV_STK_LO, SV_STK);
    for (int i = 0; i < SV_NW; i++) if (w.n[i] && !sv_in(w.a[i], w.n[i])) ok = 0;
    if (!ok) { SV[k].skip++; __atomic_store_n(&sv_busy, 0, __ATOMIC_RELEASE); return trn(state, pc, memory); }
    sv_get(&sv_pre, s, g, E, &w);
    (void)nat(state, pc, memory);                   /* the native */
    sv_get(&sv_nat, s, g, E, &w);
#if !defined(__arm__)
    switch (sv_mut) {   /* host-only mutants of the native's recorded result */
    case 1: if (w.n[0]) sv_nat.w[0][0] ^= 1; else sv_nat.cpu[0] ^= 1; break;   /* (no output window: the result register) */
    case 2: sv_nat.cpu[0] ^= 1; break;
    case 3: sv_nat.stk[SV_STK_LO - 4] ^= 1; break;
    case 4: sv_nat.cpu[32] ^= 1; break;
    default: break;
    }
#endif
    sv_put(&sv_pre, s, g, E, &w);                   /* restore: both runs start from the same state */
    void *rv = trn(state, pc, memory);              /* the translated body: its result stays */
    svs_t *t = &sv_pre;                             /* (reuse: the pre-snapshot is no longer needed) */
    sv_get(t, s, g, E, &w);
    int bad = 0, first = -1, off = 0, o2;
#define SV_CHK(fld, expr) if ((o2 = (expr)) >= 0) { SV[k].f[fld]++; bad = 1; if (first < 0) { first = (fld); off = o2; } }
    SV_CHK(SVF_REGS, sv_first(sv_nat.cpu, t->cpu, SV_REGS))
    /* SW, CW, C1 (flag byte 3) and the exception flags (bytes 9..19); NOT the C0 / C2 / C3 bytes 1 / 5 / 7: the translated
     * code's FADD / FMUL ... leave them unspecified (UUndefined8 in the semantics), the x86c natives write them at each FCOM
     * + FNSTSW only; every FNSTSW image (EAX, SW) is compared, as in tools/x87sem/difftest/math_native_diff.c */
    SV_CHK(SVF_SW, sv_first(sv_nat.cpu + SV_REGS, t->cpu + SV_REGS, 4))
    SV_CHK(SVF_SW, sv_first(sv_nat.cpu + SV_REGS + 4 + 3, t->cpu + SV_REGS + 4 + 3, 1))
    SV_CHK(SVF_SW, sv_first(sv_nat.cpu + SV_REGS + 4 + 9, t->cpu + SV_REGS + 4 + 9, 11))
    SV_CHK(SVF_STACK, sv_first_nan(sv_nat.stk + SV_STK_LO - w.lo, t->stk + SV_STK_LO - w.lo, w.lo + w.hi))
    for (int i = 0; i < SV_NW; i++) if (w.n[i]) { SV_CHK(SVF_W0 + i, w.exact[i] ? sv_first(sv_nat.w[i], t->w[i], w.n[i]) : sv_first_nan(sv_nat.w[i], t->w[i], w.n[i])) }
#undef SV_CHK
    if (memcmp(sv_nat.st, t->st, 64)) SV[k].dead_st++;
    if (bad) { SV[k].bad++; if (SV[k].first_f == 0) { SV[k].first_f = first + 1; SV[k].first_off = (uint32_t)off; SV[k].first_call = SV[k].calls; } }
    else SV[k].ok++;
    __atomic_store_n(&sv_busy, 0, __ATOMIC_RELEASE);
    return rv;
}
/* the STAGENATV log line (main.c periodic log + shutdown dump; 0 = nothing to print). Pass = mismatch 0 with verified > 0. */
int sa2v_stagenat_v_line(char *b, int cap) {
    if (!(sa2v_stage_nat & 8) && !SV[0].calls && !SV[1].calls && !SV[2].calls && !SV[3].calls && !SV[4].calls && !SV[5].calls && !sn82_calls) return 0;
    static const uint32_t va[SV_NF] = {0x4d55a0, 0x4e69b0, 0x7962b0, 0x647790, 0x46c730, 0x6368b0};
    int o = snprintf(b, (size_t)cap, "STAGENATV mode %d", sa2v_stage_nat);
    for (int k = 0; k < SV_NF && o > 0 && o < cap; k++) {
        char fb[64] = "-";
        if (SV[k].first_f > 0) snprintf(fb, sizeof fb, "%s+0x%x call #%u", sv_fname[SV[k].first_f - 1], (unsigned)SV[k].first_off, (unsigned)SV[k].first_call);
        o += snprintf(b + o, (size_t)(cap - o), " | 0x%06x: calls %u verified %u mismatch %u (regs %u sw %u frame %u out %u/%u/%u) skipped %u deadST %u first %s",
                      (unsigned)va[k], SV[k].calls, SV[k].ok, SV[k].bad, SV[k].f[SVF_REGS], SV[k].f[SVF_SW], SV[k].f[SVF_STACK],
                      SV[k].f[SVF_W0], SV[k].f[SVF_W0 + 1], SV[k].f[SVF_W0 + 2], SV[k].skip, SV[k].dead_st, fb);
    }
    if (o > 0 && o < cap) o += snprintf(b + o, (size_t)(cap - o), " | 0x82f6e0: calls %u fast-copy %u literal %u copy-check %u mismatch %u (no two-run verify)",
                                         sn82_calls, sn_rep_fast, sn_rep_slow, sn82_checks, sn82_bad);
    if (o > 0 && o < cap) o += snprintf(b + o, (size_t)(cap - o), " | busy %u nan-only %u", sv_busy_n, sv_nanonly);
    return o;
}
void sa2v_stagenat_dump(void (*out)(const char *)) { char b[900]; if (sa2v_stagenat_v_line(b, sizeof b) > 0) out(b); }
/* difftest accessors: function k; 0 = calls, 1 = verified equal, 2 = mismatches, 3 = skipped */
uint32_t sa2v_stagenat_v_count(int k, int what) {   /* k = SV_NF: 0x82F6E0 (calls, copy checks, copy-check mismatches, 0) */
    if (k == SV_NF) return what == 0 ? sn82_calls : what == 1 ? sn82_checks : what == 2 ? sn82_bad : 0;
    if (k < 0 || k > SV_NF) return 0;
    return what == 0 ? SV[k].calls : what == 1 ? SV[k].ok : what == 2 ? SV[k].bad : SV[k].skip; }

#define SN_RUN(va, k, BIT) \
void *sub_##va(void *state, uint32_t pc, void *memory) { \
    if (!(sa2v_stage_nat & (BIT))) return tsx_##va(state, pc, memory); \
    if (__builtin_expect(sa2v_stage_nat & 8, 0)) return sv_run((k), nat_##va, tsx_##va, state, pc, memory); \
    return nat_##va(state, pc, memory); }
SN_RUN(4d55a0, 0, 1)
SN_RUN(4e69b0, 1, 2)
SN_RUN(7962b0, 2, 4)
SN_RUN(647790, 3, 16)
SN_RUN(46c730, 4, 32)
SN_RUN(6368b0, 5, 64)
void *sub_82f6e0(void *state, uint32_t pc, void *memory) {   /* no two-run verify (see above): bit 8 only adds the copy check */
    if (!(sa2v_stage_nat & 128)) return tsx_82f6e0(state, pc, memory);
    sn82_calls++;
    return nat_82f6e0(state, pc, memory); }
/* bit 512: the Dry Lagoon display roots (no two-run verify: their callees draw); bit 256 (see extra.c) turns the matrix leaves inside
 * every body of this file, 0x4E69B0 included, into direct calls */
#define SN_RUN_NV(va, BIT) \
void *sub_##va(void *state, uint32_t pc, void *memory) { \
    if (!(sa2v_stage_nat & (BIT))) return tsx_##va(state, pc, memory); \
    return nat_##va(state, pc, memory); }
SN_RUN_NV(647ca0, 512)
SN_RUN_NV(6475a0, 512)
SN_RUN_NV(640730, 512)
SN_RUN_NV(41fde0, 1024)   /* bit 1024: the matrix upload 0x41FDE0 (Aquatic Mine / Dry Lagoon): body + direct 0x426BF0 copy */
