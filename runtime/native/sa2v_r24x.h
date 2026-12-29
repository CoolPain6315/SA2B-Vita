/* sa2v_r24x.h: exact removal of the per-operation PC24 range check r24() from the x86c-generated natives (helper r24x,
 * 2026-10-31, branch r24x; design and proofs in PERFORMANCE.md "r24x").
 *
 * Problem. Every x87 result at PC24 is rounded by R(x) = r24(x): a float conversion inside float's normal range, the
 * x87's wide-exponent 24-bit rounding (r24_wide) outside it. The range test moves the double from the VFP to a core
 * register per operation (vmov + ubfx + sub + cmp + branch, plus the cold r24_wide call site in every x87 op's register
 * allocation); the Vita measured the whole check at 7.0 ms per frame on Aquatic Mine, 5.0 on Dry Lagoon, 3.8 on City
 * Escape (job 210645, r24-nochk: NOT exact, measurement only).
 *
 * Method (the skelnat / deformnat method, made generic for whole generated bodies). A FAST clone of each body rounds with
 * the plain conversion r24x_cv(v) = (double)(float)v and never looks at the value; the VFP's sticky exception flags are
 * read once per SEGMENT (entry -> first guest call, between guest calls, last call -> exit). (double)(float)v is
 * bit-identical to r24(v) unless the conversion overflows (OFC), underflows inexactly (UFC), has a flushed input (IDC, only
 * with FZ on, which the runtime clears) or quiets a signalling NaN (IOC): those raise a MASK flag; the one case no flag
 * covers is a quiet NaN whose low 29 payload bits are not zero (the conversion truncates the payload), which is only
 * observable in a DOUBLE output (an x87 result left for the caller or a callee, a qword store): every such output is
 * tested for NaN. Proof of each case: PERFORMANCE.md r24x (unit test tools/r24x/unit.c; the same table runs on the Vita
 * as the self-test, R24X line).
 * A segment whose end sees a MASK flag, a NaN double output or an overflowed store log is UNDONE and REDONE exactly:
 * every guest store the segment made was logged with the old bytes, except those into the body's own fresh frame
 * [current ESP, segment-entry ESP) (nothing live is there at the segment start, and the redo writes those slots before it
 * reads them, as the guest does); the log is played back newest first, the state bytes the body writes mid-segment (CW,
 * SW, the FCOM/FNSTSW flag bytes) and the FPSCR are put back, and the EXACT clone of the body (R = r24, as before) is
 * entered with the segment's locals (the x87 register file x[], flags, TOP, the entry ESP) and jumps to the label right
 * after the guest call that started the segment (segment 0: the body's start). Guest calls are never made twice: a
 * segment ends BEFORE each call (the check runs first; the call's own stores are the next segment's starting state).
 * Between a clean segment end and the next segment start only the CALL macro runs (its direct memcpy / memset / _CIsqrt
 * paths included): all its inputs were verified exact, and it is the same code in both clones.
 * Flag transparency (the lifted CRT code reads the FPSCR flags as the x87 status through the fenv shims): a clean fast segment
 * raises exactly the flags the exact code raises (same instructions on in-range values; zeros, infinities and quiet NaNs raise
 * nothing in either; the exact path's r24_wide compares a NaN with 0 and so raises IOC where the conversion does not, which the
 * game's sticky IE, set early in every run (Vita preflags 0x01) and never cleared (no lifted feclearexcept caller), hides);
 * MASK flags already set when a segment starts move into the shadow (r24x3, see below); a redone segment runs the exact code
 * from the FPSCR the segment started with.
 * Compiler ordering: every flag read is an asm with the x87 register file x[0..7] as in-out operands (nothing computed from
 * them can move across it in either direction, including out of a loop) and a memory clobber (nothing feeding a store
 * can). x[] is zeroed at the fast clone's entry so the operands are defined.
 *
 * r24x3 (2026-10-31, after the Vita run of job 210664: exact, but the protocol cost about what the checks saved): the protocol
 * is WRITE-FREE in the common case. The FPSCR's MASK bits are kept CLEAR while fast segments run: a segment start that finds
 * one set (the game's sticky IE, a flag the exact code or other code raised) moves it into the software SHADOW
 * sa2v_r24x_shadow (one vmsr, then never again until something sets a bit); the segment end only reads the FPSCR (any MASK
 * bit is new) and a clean end writes nothing. The guest observes its x87 exception flags only through the fenv shims
 * (sa2_x87_fetestexcept / feclearexcept: the 38 CRT sites of the lifted code; natives build the status word from the state's
 * flag bytes), so the shims return FPSCR | shadow and clear both; a baton or runtime-lock handoff folds the shadow back into
 * the FPSCR first (sa2v_r24x_fold from the scheduler), so no other thread ever sees it; a bail restores the FPSCR to the
 * segment's start value without the moved bits (the shadow keeps them). The store log holds EVERY store (no fresh-frame test:
 * 3 instructions per store through a cursor pointer kept in a register; the log cannot overflow: a loop back-edge with LOGHI
 * entries bails, and tools/r24x/patch.py checks that a body's static store count fits in the rest); the 24 state bytes are
 * snapshotted only in bodies that write them mid-segment (FNSTSW / FLDCW: patch.py's NEEDST); bodies whose measured
 * conversions per segment do not pay for the protocol stay exact (patch.py R24X_EXCLUDE, from the host census
 * tools/r24x/census.sh: R24X BODY lines).
 * Keys: run.cfg r24x= (host env SA2V_R24X): 0 = the exact clone as before (default); 1 = fast; 2 = verify: the fast
 * clone runs with every segment forced to bail, so the undo / resume machinery runs on every segment and the exact
 * resume compares r24x_cv(v) with r24(v) at every operation, flags read around the conversion (R24X line: ops, mism,
 * covered-by-flag, NaN-payload, segments, bails by cause, self-test). Live A/B (ab_live r24x=0/1): stateless, any frame
 * boundary. Host-only debug env: SA2V_R24X_FORCE=n (bail every n-th segment), SA2V_R24X_INJECT=n (every n-th fast
 * conversion returns a wrong value and raises OFC: the machinery must hide it), SA2V_R24X_MODE=1 (every segment start is
 * treated as being in a non-x87 FP mode: all bail and are compared), SA2V_R24X_DIAG=1 (the boot diag lines), SA2V_R24X_DIGEST=1 (FNV digest of every
 * committed store and every body exit, printed at exit: equal between r24x=0 and r24x=1 runs = exactness of the whole
 * machinery, tools/r24x/diff.sh).
 * Thread safety (perf-r24x): the fast clone, the log, the snapshot, the compare record, the resume hand-over (r24x_rs) and the shadow
 * belong to ONE thread, the guest main thread (id recorded by sa2v_r24x_diag at boot). Every other thread, baton or own-core (CRI server,
 * cri_own), runs the exact clone, never consumes r24x_rs, never sees or folds the shadow (sa2v_r24x_fold, the fenv shims).
 * Included by each transformed file after its r24 / R / store helpers / CALL macros (needs u8, rd32, wr32, wr16, stf,
 * std_, r24, pc24, N_CW, N_SW). tools/r24x/patch.py applies the body transformation (RX / XW32 / XW16 / XSTF / XSTD /
 * R24X_ENTER / R24X_CHK / R24X_SEG / R24X_LEAVE / R24X_WRAP). */
#ifndef SA2V_R24X_H
#define SA2V_R24X_H
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#if !defined(__arm__)
#include <stdlib.h>
#endif
#ifndef N_SWF
#define N_SWF (N_CW - 32)   /* x87 status flags (FPUStatusFlags: c0 1, c1 3, c2 5, c3 7, pe 9, ..., ie 19) */
#endif

#ifndef R24X_MUTANT
#define R24X_MUTANT 0   /* difftest self-check only (tools/r24x/diff.sh): 1 undo skipped, 2 overflow flag ignored, 3 resume at the
                         * wrong label, 4 x87 registers not restored at the resume, 5 the undo plays the log oldest first (a slot
                         * stored twice in a segment gets its intermediate value back), 6 NaN double outputs not checked. (A "state
                         * bytes never restored" mutant is not observable with the current bodies: none reads the bytes it writes
                         * mid-segment before rewriting them; the snapshot exists for FLDCW bodies such as 5dea20, excluded today.) */
#endif
__attribute__((weak)) int sa2v_r24x;           /* run.cfg r24x= / env SA2V_R24X: 0 exact, 1 fast, 2 verify */
__attribute__((weak)) int sa2v_r24x_force;     /* bail every n-th segment (verify: 1; host env SA2V_R24X_FORCE) */
__attribute__((weak)) int sa2v_r24x_inject;    /* host: every n-th fast conversion is wrong + OFC raised */
__attribute__((weak)) int sa2v_r24x_digest;    /* host: digest of committed stores and body exits */
__attribute__((weak)) int sa2v_r24x_mode;      /* host: every segment start is treated as being in a non-x87 FP mode (all bail, compared) */
/* statistics (R24X line): 0 fast entries, 1 segments, 2 bails flag, 3 bails log high-water (loop back-edge), 4 bails NaN output,
 * 5 bails forced, 6 segment starts that moved pre-set flags into the shadow (vmsr), 7 verify ops, 8 verify mismatches, 9 first mismatch function, 10 self-test (1 pass,
 * 2 fail), 11 self-test failing case, 12 resumes, 13 verify differences covered by a flag, 14 log entries max,
 * 15 injected, 16 verify NaN-payload differences (covered by the double-output check), 17 resume compares, 18 compare
 * mismatches, 19 compare field mask, 20 segments begun in a non-x87 FP mode (FZ / DN set: bailed, redone exactly), 21 OR of
 * the pre-set MASK flags seen at segment starts; 14 log high-water (host only); 22 shadow folds (thread handoffs with a shadow) */
__attribute__((weak)) uint32_t sa2v_r24x_st[24];
__attribute__((weak)) uint32_t sa2v_r24x_dig, sa2v_r24x_dign;
/* the shadow: MASK flags moved out of the FPSCR by segment starts; guest view of the flags = FPSCR | shadow (the fenv shims
 * poc/difftest-vita-batch/src/fenv_shims.c, tools/r24x/host_shims.c OR it in / clear it); folded back by sa2v_r24x_fold() */
__attribute__((weak)) uint32_t sa2v_r24x_shadow;   /* the GUEST MAIN THREAD's (perf-r24x): only that thread runs the fast clone; every other thread (baton or own-core) neither sees nor changes it: the fenv shims skip it for them, sa2v_r24x_fold() returns at once on them (a foreign fold used to OR it into the foreign thread's FPSCR and zero it: the 'fields 0x20' hypothesis H1) */
/* Own-core threads (the CRI sound server, cri_own=3) run guest code concurrently with the baton thread; r24x3's snapshot, store log, compare record and
 * shadow are process-global and sized for ONE thread at a time, so an own thread must never run a fast clone nor touch them (root cause of the 167 resume-
 * compare flag mismatches, mech-nat analysis 2026-11-04). The thread identity is the CP15 user thread-ID register (TPIDRURO: per thread on the Vita; the
 * Vita toolchain's __thread is EMULATED TLS, which falls back to ONE shared slot when no pthread is linked - the first attempt of this fix lost every
 * fast segment that way) / pthread_self on the host. sa2v_r24x_own_set(1/0) (scheduler, on the thread whose kind changes) records / forgets it;
 * a main-thread id equal to an own id, or 0, means the register is not per thread: tidbad, the fast clone is never taken (fail safe, shown in the R24X line). */
#if defined(__arm__)
static inline uint32_t r24x_tid(void) { uint32_t t; __asm__ volatile("mrc p15, 0, %0, c13, c0, 3" : "=r"(t)); return t; }
#else
#include <pthread.h>
static inline uint32_t r24x_tid(void) { return (uint32_t)(uintptr_t)pthread_self() | 1u; }
#endif
__attribute__((weak)) volatile uint32_t sa2v_r24x_own_tid[4];
__attribute__((weak)) volatile uint32_t sa2v_r24x_main_tid, sa2v_r24x_tidbad;
/* "not the guest main thread": the fast clone runs ONLY on the guest main thread (id recorded at boot by sa2v_r24x_diag on that thread). Other baton threads
 * and the own-core threads use the exact clone. (v2 recorded own-core threads instead; the CRI threads outnumbered its 4-entry table, tidbad tripped, no fast
 * segment ran: job r24xu.) Everything the protocol keeps process-global (snapshot, log, compare record, shadow) is therefore only ever used by one thread. */
static inline int r24x_is_own(void) { const uint32_t m = sa2v_r24x_main_tid; return m == 0 || r24x_tid() != m; }

/* ---- the FP unit's sticky flags that make (double)(float)v differ from r24(v) */
#if defined(__arm__)
#define R24X_FMASK 0x8Du   /* FPSCR IOC (0), OFC (2), UFC (3), IDC (7) */
#define R24X_FOFC 0x4u
#define R24X_RMSH 22
/* FPSCR FZ (24) | DN (25): not the x87 mode the lifted code runs in (sa2v_plat_fp_init clears both on every guest thread; the
 * Vita's thread default is FZ=1 DN=1, job 210653). In it (double)(float)v can differ from r24(v) with no flag (DN: NaN sign and
 * payload replaced; FZ: flushed inputs / results), so a segment that STARTS in it is never kept: bailed and redone exactly. */
#define R24X_MODEMASK 0x03000000u
#define R24X_PIN(v) __asm__ volatile("" : "+w"(v) :: "memory")   /* v is computed before this point */
/* the flag read: the x87 register file is in-out (its values are computed before, nothing moves across), memory too */
#define R24X_CSR(f, x) __asm__ volatile("vmrs %0, fpscr" : "=r"(f), "+w"((x)[0]), "+w"((x)[1]), "+w"((x)[2]), "+w"((x)[3]), \
                                        "+w"((x)[4]), "+w"((x)[5]), "+w"((x)[6]), "+w"((x)[7]) :: "memory")
#define R24X_CSR1(f, v) __asm__ volatile("vmrs %0, fpscr" : "=r"(f), "+w"(v) :: "memory")
static inline uint32_t r24x_csr0(void) { uint32_t f; __asm__ volatile("vmrs %0, fpscr" : "=r"(f) :: "memory"); return f; }
static inline void r24x_setcsr(uint32_t f) { __asm__ volatile("vmsr fpscr, %0" :: "r"(f) : "memory"); }
/* a write the value v depends on (v is computed after it) */
#define R24X_SETCSR_DEP(f, v) do { const uint32_t f_ = (f); __asm__ volatile("vmsr fpscr, %1" : "+w"(v) : "r"(f_) : "memory"); } while (0)
#else
#define R24X_FMASK 0x1Bu   /* MXCSR IE (0), DE (1), OE (3), UE (4) */
#define R24X_FOFC 0x8u
#define R24X_RMSH 13
#define R24X_MODEMASK 0x8040u   /* MXCSR FTZ (15) | DAZ (6): the host analogue (DAZ: a subnormal input is read as zero, no flag) */
#define R24X_PIN(v) __asm__ volatile("" : "+x"(v) :: "memory")
#define R24X_CSR(f, x) __asm__ volatile("stmxcsr %0" : "=m"(f), "+x"((x)[0]), "+x"((x)[1]), "+x"((x)[2]), "+x"((x)[3]), \
                                        "+x"((x)[4]), "+x"((x)[5]), "+x"((x)[6]), "+x"((x)[7]) :: "memory")
#define R24X_CSR1(f, v) __asm__ volatile("stmxcsr %0" : "=m"(f), "+x"(v) :: "memory")
static inline uint32_t r24x_csr0(void) { uint32_t f; __asm__ volatile("stmxcsr %0" : "=m"(f) :: "memory"); return f; }
static inline void r24x_setcsr(uint32_t f) { __asm__ volatile("ldmxcsr %0" :: "m"(f) : "memory"); }
#define R24X_SETCSR_DEP(f, v) do { const uint32_t f_ = (f); __asm__ volatile("ldmxcsr %1" : "+x"(v) : "m"(f_) : "memory"); } while (0)
#endif

static inline __attribute__((always_inline)) int r24x_isnan(double v) {
    uint64_t b; memcpy(&b, &v, 8);
    return (b & UINT64_C(0x7FF0000000000000)) == UINT64_C(0x7FF0000000000000) && (b << 12) != 0;
}

/* ---- host census (r24x3): per body (SELF) entries, segments, conversions, logged / fresh stores, conversion-free segments, bails
 * (R24X BODY lines at exit): the economics of the protocol per body */
#if !defined(__arm__)
typedef struct { uint32_t self; uint32_t ent, segs, conv, st_live, st_fresh, segs0, bails; } r24x_bs_t;
__attribute__((weak)) r24x_bs_t r24x_bs[64]; __attribute__((weak)) uint32_t r24x_self, r24x_segconv, r24x_segfresh;
static inline r24x_bs_t *r24x_bsf(uint32_t self) { unsigned h = (self >> 4) & 63u; for (unsigned i = 0; i < 64; i++) { r24x_bs_t *b = &r24x_bs[(h + i) & 63u]; if (b->self == self || b->self == 0) { b->self = self; return b; } } return &r24x_bs[0]; }
#define R24X_CENSUS_BEGIN(self) do { r24x_self = (self); r24x_segconv = 0; r24x_segfresh = 0; } while (0)
#define R24X_CENSUS_ENTRY(self) (r24x_bsf(self)->ent++)
#define R24X_CENSUS_END(bail) do { r24x_bs_t *b_ = r24x_bsf(r24x_self); b_->segs++; b_->conv += r24x_segconv; b_->st_live += r24x_sn.n; b_->st_fresh += 0; b_->segs0 += r24x_segconv == 0; b_->bails += (bail) != 0; } while (0)
#else
#define R24X_CENSUS_BEGIN(self) ((void)0)
#define R24X_CENSUS_ENTRY(self) ((void)0)
#define R24X_CENSUS_END(bail) ((void)0)
#endif

/* ---- the fast rounding and the verify compare */
static inline __attribute__((always_inline)) double r24x_cv(double v) {
#if !defined(__arm__)
    if (__builtin_expect(sa2v_r24x_inject != 0, 0)) {   /* host debug: a wrong value with the flag the real case raises */
        static int inj_left;
        if (--inj_left <= 0) { inj_left = sa2v_r24x_inject; sa2v_r24x_st[15]++; r24x_setcsr(r24x_csr0() | R24X_FOFC); return (double)(float)v * 1.0000152587890625; }
    }
#endif
#if !defined(__arm__)
    r24x_segconv++;
#endif
    return (double)(float)v;
}
static __attribute__((noinline, cold)) void r24x_vmism(double v, double e, double c) {
    uint64_t be, bc; memcpy(&be, &e, 8); memcpy(&bc, &c, 8);
    if (sa2v_r24x_st[8]++ == 0) {
        extern volatile uint32_t sa2v_cur_fn;
        sa2v_r24x_st[9] = sa2v_cur_fn;
#if !defined(__arm__)
        fprintf(stderr, "R24X MISMATCH fn %06x v %a exact %016llx fast %016llx\n", (unsigned)sa2v_cur_fn, v, (unsigned long long)be, (unsigned long long)bc);
#endif
    }
}
/* verify: the proposition "fast == exact, or the conversion raised a MASK flag, or both are NaN (double-output check)" */
static __attribute__((noinline)) void r24x_vcheck(double v, double e) {
    const uint32_t f0 = r24x_csr0();
    double vv = v;
    R24X_SETCSR_DEP(f0 & ~R24X_FMASK, vv);
    double c = (double)(float)vv;
    uint32_t f1; R24X_CSR1(f1, c);
    r24x_setcsr(f1 | (f0 & R24X_FMASK));
    sa2v_r24x_st[7]++;
    uint64_t be, bc; memcpy(&be, &e, 8); memcpy(&bc, &c, 8);
    if (be != bc) {
        if (f1 & R24X_FMASK) sa2v_r24x_st[13]++;
        else if (r24x_isnan(e) && r24x_isnan(c)) sa2v_r24x_st[16]++;
        else r24x_vmism(v, e, c);
    }
}
/* the exact clone's rounding: r24, plus (verify only) the compare */
static inline __attribute__((always_inline)) double r24x_ex(double v, const int vfy) {
    const double e = r24(v);
    if (__builtin_expect(vfy, 0)) r24x_vcheck(v, e);
    return e;
}

/* ---- the store log (one segment at a time) and the resume snapshot */
/* a loop back-edge with LOGHI entries used bails; a straight-line run between two back-edges (or a segment start and the next
 * check) makes at most the body's static store count of entries, which tools/r24x/patch.py checks against R24X_LOG - R24X_LOGHI,
 * so the log never overflows and no entry needs a room test. Entries: {address, old 4 bytes}, written through a cursor */
enum { R24X_LOG = 16384, R24X_LOGHI = 8192 };
typedef struct { u8 *p; uint32_t v; } r24x_le_t;
__attribute__((weak)) r24x_le_t r24x_le[R24X_LOG];
typedef struct {
    double x[8]; uint32_t esp; unsigned top0; int fl_z, fl_s; uint32_t ax_sw, xtra; uint32_t f0; unsigned k;
    uint32_t r[7], swbase;   /* eax ecx edx ebx ebp esi edi; the body locals at the segment start (the CALL macro's direct
                              * memcpy / memset / _CIsqrt / njSin paths change the locals without writing the state block) */
    uint8_t cw[2], sw[2], swf[20];
    unsigned n; int bad, needst, mode;   /* n: entries (set by the bailing end); needst: the state bytes were snapshotted */
    uint32_t dig0, dign0;
    uint32_t sh0;   /* the shadow at this segment's start (after the pre-set flags moved in): put back by the undo (perf-r24x) */
} r24x_snap_t;
__attribute__((weak)) r24x_snap_t r24x_sn;
/* a forced bail of a CLEAN segment (verify, FORCE): the fast segment's outputs are recorded and the exact resume must
 * reproduce them at its first checkpoint: x87 registers, eax..edi, ESP, status base, the state's CW / SW / flag bytes, the
 * FP cumulative flags, and (host) the digest of every store since the segment start (the undo rewinds the digest, the
 * exact clone hashes its stores again). R24X line: cmp N mism M fields 0xF (bit 0 x87, 1 regs, 2 esp, 3 swbase, 4 state
 * bytes, 5 FP flags, 6 store digest) */
typedef struct { int on; double x[8]; uint32_t r[7], esp, swbase, fl, dig, dign; uint8_t cw[2], sw[2], swf[20]; uint32_t sh, folds; } r24x_cmp_t;   /* sh, folds: shadow and fold counter at the record (CMPDIAG) */
#if !defined(__arm__)
enum { R24X_DL = 512 };
__attribute__((weak)) uint32_t r24x_dla[R24X_DL], r24x_dlv[R24X_DL], r24x_dlf[R24X_DL], r24x_dlfv[R24X_DL]; __attribute__((weak)) unsigned r24x_dln, r24x_dlfn;
#endif
typedef struct { uint32_t n, fn, bad, fast, exact, f, shadow, sh_rec, sh0, folds_rec, folds; uint64_t x0f, x0e, x1f, x1e; } r24x_diag_t;
__attribute__((weak)) r24x_diag_t sa2v_r24x_cmpdiag[12]; __attribute__((weak)) unsigned sa2v_r24x_cmpdiag_n;
__attribute__((weak)) r24x_cmp_t r24x_cmp;
#if defined(__arm__)
#define R24X_FALL 0x1Fu
#else
#define R24X_FALL 0x3Fu
#endif
__attribute__((weak)) r24x_snap_t *r24x_rs;   /* set by a bailing fast clone right before the exact clone is entered */

/* every store of a fast segment is logged with its old 4 bytes (objects, globals, the frame: no address test; the redo
 * rewrites what the undo put back). lp is the body's cursor local (R24X_ENTER), a register in the generated code */
static inline __attribute__((always_inline)) void r24x_log(u8 *p, r24x_le_t **lp) {
    r24x_le_t *e = *lp; e->p = p; memcpy(&e->v, p, 4); *lp = e + 1;
}
/* a state-block write by a CALL macro's direct path that the segment continues across (the inline njSin / njCos of
 * sa2v_native_logic.c: no guest code runs): logged before the macro runs */
#define R24X_LOGS(p, n) do { if (fast) { u8 *q_ = (u8 *)(p); for (unsigned j_ = 0; j_ < (n); j_ += 4) r24x_log(q_ + j_, &r24x_lp); } } while (0)
#if !defined(__arm__)
static inline void r24x_dig(uint32_t a, uint32_t v) {
    if (sa2v_r24x_digest) { uint32_t h = sa2v_r24x_dig; h ^= a; h *= 16777619u; h ^= v; h *= 16777619u; sa2v_r24x_dig = h; sa2v_r24x_dign++;
        if (r24x_dln < R24X_DL) { r24x_dla[r24x_dln] = a; r24x_dlv[r24x_dln] = v; } r24x_dln++; }
}
#else
#define r24x_dig(a, v) ((void)0)
#endif

/* the stores of a transformed body (fast: logged; all clones: digested on the host) */
#define XW32(p, v) do { u8 *p_ = (p); const uint32_t v_ = (v); if (fast) r24x_log(p_, &r24x_lp); r24x_dig((uint32_t)(p_ - g), v_); wr32(p_, v_); } while (0)
#define XW16(p, v) do { u8 *p_ = (p); const uint32_t v_ = (v); if (fast) r24x_log(p_, &r24x_lp); r24x_dig((uint32_t)(p_ - g), v_ & 0xFFFFu); wr16(p_, v_); } while (0)
#define XSTF(p, v) do { u8 *p_ = (p); const float v_ = (v); if (fast) r24x_log(p_, &r24x_lp); { uint32_t u_; memcpy(&u_, &v_, 4); r24x_dig((uint32_t)(p_ - g), u_); } stf(p_, v_); } while (0)
#define XSTD(p, v) do { u8 *p_ = (p); const double v_ = (v); if (fast) { r24x_log(p_, &r24x_lp); r24x_log(p_ + 4, &r24x_lp); if (R24X_MUTANT != 6) r24x_sn.bad |= r24x_isnan(v_); } \
        { uint64_t u_; memcpy(&u_, &v_, 8); r24x_dig((uint32_t)(p_ - g), (uint32_t)u_); r24x_dig((uint32_t)(p_ - g) + 4, (uint32_t)(u_ >> 32)); } std_(p_, v_); } while (0)
/* the rounding: fast = plain conversion, p24==2 = thread-safe lean PC24 float (coll_job cjn_*), exact = r24 (+ the verify compare) */
#define RX(x) (p24 ? (fast ? r24x_cv(x) : (p24 == 2 ? (double)(float)(x) : r24x_ex((x), r24x_vfy))) : (x))

/* pre-set MASK flags at a segment start (the game's sticky IE; flags the exact code or any other code raised since the last
 * start): moved into the shadow and cleared in the FPSCR, once; the guest's view (FPSCR | shadow) is unchanged */
static __attribute__((noinline, cold)) void r24x_shadow_in(uint32_t f0) {
    sa2v_r24x_shadow |= f0 & R24X_FMASK; r24x_setcsr(f0 & ~R24X_FMASK); sa2v_r24x_st[6]++; sa2v_r24x_st[21] |= f0 & R24X_FMASK;
}
/* segment start (k = 0 at the body's entry, else the index of the guest call just made): flags, snapshot. needst (a body
 * constant from patch.py): the body writes the state's CW / SW / flag bytes mid-segment (FNSTSW / FLDCW): snapshot them */
static inline __attribute__((always_inline)) void r24x_seg_begin(unsigned k, double *x, uint32_t esp, unsigned top0, int fl_z, int fl_s,
                                                                 uint32_t ax_sw, uint32_t xtra, const u8 *s, const uint32_t *regs, uint32_t swbase, const int needst) {
    uint32_t f0; R24X_CSR(f0, x);
    if (__builtin_expect((f0 & R24X_FMASK) != 0, 0)) { r24x_shadow_in(f0); f0 &= ~R24X_FMASK; }
    r24x_sn.sh0 = sa2v_r24x_shadow;   /* (after the shadow_in above) */
    r24x_sn.f0 = f0; r24x_sn.k = k; r24x_sn.esp = esp; r24x_sn.top0 = top0; r24x_sn.fl_z = fl_z; r24x_sn.fl_s = fl_s;
    r24x_sn.ax_sw = ax_sw; r24x_sn.xtra = xtra; memcpy(r24x_sn.r, regs, sizeof r24x_sn.r); r24x_sn.swbase = swbase;
    memcpy(r24x_sn.x, x, sizeof r24x_sn.x);
    if (needst) { memcpy(r24x_sn.cw, s + N_CW, 2); memcpy(r24x_sn.sw, s + N_SW, 2); memcpy(r24x_sn.swf, s + N_SWF, 20); }
    r24x_sn.needst = needst;
    r24x_sn.bad = 0;
    r24x_sn.mode = (f0 & R24X_MODEMASK) != 0;   /* FZ / DN (host FTZ / DAZ) set: this segment bails at its end whatever it computes */
#if !defined(__arm__)
    r24x_sn.mode |= sa2v_r24x_mode != 0;         /* (simulated: the fast result is valid and is compared at the resume) */
#endif
#if !defined(__arm__)
    r24x_sn.dig0 = sa2v_r24x_dig; r24x_sn.dign0 = sa2v_r24x_dign;   /* (the host digest: not on the Vita) */
    r24x_dln = 0;
#endif
    sa2v_r24x_st[1]++;
}
/* everything undone: the log played back newest first, the state bytes (if snapshotted), the FPSCR of the segment start (its
 * moved MASK bits live in the shadow) */
static __attribute__((noinline, cold)) void r24x_undo(u8 *s, uint32_t f0) {
    if (R24X_MUTANT == 5) { for (unsigned i = 0; i < r24x_sn.n; i++) memcpy(r24x_le[i].p, &r24x_le[i].v, 4); }   /* (mutant: oldest first) */
    else if (R24X_MUTANT != 1) for (unsigned i = r24x_sn.n; i-- > 0;) memcpy(r24x_le[i].p, &r24x_le[i].v, 4);
    if (r24x_sn.needst) { memcpy(s + N_CW, r24x_sn.cw, 2); memcpy(s + N_SW, r24x_sn.sw, 2); memcpy(s + N_SWF, r24x_sn.swf, 20); }
#if !defined(__arm__)
    sa2v_r24x_dig = r24x_sn.dig0; sa2v_r24x_dign = r24x_sn.dign0;
#endif
    r24x_setcsr(f0);
    sa2v_r24x_shadow = r24x_sn.sh0;   /* the shadow the segment saw at its start (nothing legal changes it inside a segment; this keeps the exact resume's view exact) */
    r24x_rs = &r24x_sn;
    sa2v_r24x_st[12]++;
}
static __attribute__((noinline, cold)) int r24x_forced(void) {
    static int left;
    if (--left > 0) return 0;
    left = sa2v_r24x_force; sa2v_r24x_st[5]++; return 1;
}
/* segment end (before a guest call with nout x87 inputs, before X86C_RET_ST(nout), or at out: with 0):
 * 0 = clean (the segment's results are exact and committed), 1 = bail: everything undone, the exact clone must resume */
static __attribute__((noinline, cold)) void r24x_cmp_rec(const double *x, const u8 *s, const uint32_t *regs, uint32_t esp, uint32_t swbase, uint32_t f1) {
    memcpy(r24x_cmp.x, x, sizeof r24x_cmp.x); memcpy(r24x_cmp.r, regs, sizeof r24x_cmp.r); r24x_cmp.esp = esp; r24x_cmp.swbase = swbase;
    r24x_cmp.sh = sa2v_r24x_shadow; r24x_cmp.folds = sa2v_r24x_st[22];
    r24x_cmp.fl = (f1 | sa2v_r24x_shadow) & R24X_FALL;   /* the guest's view of the flags (FPSCR | shadow): what a clean end leaves */
    r24x_cmp.dig = sa2v_r24x_dig; r24x_cmp.dign = sa2v_r24x_dign;
    memcpy(r24x_cmp.cw, s + N_CW, 2); memcpy(r24x_cmp.sw, s + N_SW, 2); memcpy(r24x_cmp.swf, s + N_SWF, 20);
#if !defined(__arm__)
    r24x_dlfn = r24x_dln < R24X_DL ? r24x_dln : R24X_DL; memcpy(r24x_dlf, r24x_dla, 4 * r24x_dlfn); memcpy(r24x_dlfv, r24x_dlv, 4 * r24x_dlfn); r24x_dln = 0;
#endif
    r24x_cmp.on = 1;
}
/* the exact clone's first checkpoint after a compared resume (statistics 17 compares, 18 mismatches, 19 field mask) */
static __attribute__((noinline, cold)) void r24x_cmp_check(const double *x, const u8 *s, const uint32_t *regs, uint32_t esp, uint32_t swbase) {
    if (r24x_is_own()) return;   /* the record belongs to the baton thread */
    uint32_t f; R24X_CSR1(f, *(double *)x);   /* (x[0] in: the register file is computed) */
    unsigned bad = 0;
    if (memcmp(r24x_cmp.x, x, sizeof r24x_cmp.x)) bad |= 1u;
    if (memcmp(r24x_cmp.r, regs, sizeof r24x_cmp.r)) bad |= 2u;
    if (r24x_cmp.esp != esp) bad |= 4u;
    if (r24x_cmp.swbase != swbase) bad |= 8u;
    if (memcmp(r24x_cmp.cw, s + N_CW, 2) || memcmp(r24x_cmp.sw, s + N_SW, 2) || memcmp(r24x_cmp.swf, s + N_SWF, 20)) bad |= 16u;
    if (r24x_cmp.fl != ((f | sa2v_r24x_shadow) & R24X_FALL)) bad |= 32u;   /* (the view: the exact path's r24_wide raises IOC on a NaN
                                                                          * where the conversion does not; the sticky IE in the shadow hides it, as for the guest) */
    if (sa2v_r24x_digest && (r24x_cmp.dig != sa2v_r24x_dig || r24x_cmp.dign != sa2v_r24x_dign)) bad |= 64u;
    sa2v_r24x_st[17]++;
    if (bad) {
        sa2v_r24x_st[18]++; sa2v_r24x_st[19] |= bad;
        {   /* diagnostic (root-cause analysis 2026-11-04): the first 12 mismatches are kept for the R24X dump (which flag bits, which function, which values) */
            extern volatile uint32_t sa2v_cur_fn;
            if (sa2v_r24x_cmpdiag_n < 12) {
                r24x_diag_t *d = &sa2v_r24x_cmpdiag[sa2v_r24x_cmpdiag_n++];
                d->n = (uint32_t)sa2v_r24x_st[18]; d->fn = sa2v_cur_fn; d->bad = bad; d->fast = r24x_cmp.fl; d->exact = (f | sa2v_r24x_shadow) & R24X_FALL; d->f = f; d->shadow = sa2v_r24x_shadow; d->sh_rec = r24x_cmp.sh; d->sh0 = r24x_sn.sh0; d->folds_rec = r24x_cmp.folds; d->folds = sa2v_r24x_st[22];
                memcpy(&d->x0f, &r24x_cmp.x[0], 8); memcpy(&d->x0e, &x[0], 8); memcpy(&d->x1f, &r24x_cmp.x[1], 8); memcpy(&d->x1e, &x[1], 8);
            }
        }
#if !defined(__arm__)
        if (sa2v_r24x_st[18] <= 4) { extern volatile uint32_t sa2v_cur_fn; fprintf(stderr, "R24X CMP MISMATCH fn %06x seg %u esp %08x fields 0x%x (fast dig %08x/%u exact %08x/%u) x0 %a/%a\n", (unsigned)sa2v_cur_fn, r24x_sn.k, esp, bad, r24x_cmp.dig, r24x_cmp.dign, sa2v_r24x_dig, sa2v_r24x_dign, r24x_cmp.x[0], x[0]);
            for (unsigned i = 0; i < r24x_dlfn && i < 6; i++) fprintf(stderr, "  st%u fast %08x=%08x exact %08x=%08x\n", i, r24x_dlf[i], r24x_dlfv[i], i < r24x_dln ? r24x_dla[i] : 0, i < r24x_dln ? r24x_dlv[i] : 0);
            for (unsigned i = 0; i < r24x_dlfn && i < r24x_dln; i++) if (r24x_dlf[i] != r24x_dla[i] || r24x_dlfv[i] != r24x_dlv[i]) { fprintf(stderr, "  store %u: fast %08x=%08x exact %08x=%08x\n", i, r24x_dlf[i], r24x_dlfv[i], r24x_dla[i], r24x_dlv[i]); break; } }
#endif
    }
    r24x_cmp.on = 0;
}
/* the bail of a segment end (cold): statistics, the forced-bail compare record, the undo */
static __attribute__((noinline, cold)) void r24x_bail(double *x, u8 *s, const uint32_t *regs, uint32_t esp, uint32_t swbase, uint32_t f1, int bad, int wrong, unsigned n) {
    r24x_sn.n = n;   /* (wrong: the segment end's own verdict, flags under the mask + bad: a forced bail of a clean segment is compared) */
#if defined(__arm__)
    if (!wrong && !r24x_sn.mode) r24x_cmp_rec(x, s, regs, esp, swbase, f1);   /* a clean segment bailed on purpose: compared at the resume */
#else
    if (!wrong) r24x_cmp_rec(x, s, regs, esp, swbase, f1);   /* (host: a simulated mode bail is clean too: compared) */
    if (n > sa2v_r24x_st[14]) sa2v_r24x_st[14] = n;
#endif
    if (f1 & R24X_FMASK) sa2v_r24x_st[2]++;
    if (bad) sa2v_r24x_st[4]++;
    if (r24x_sn.mode) sa2v_r24x_st[20]++;
    R24X_CENSUS_END(1);
    r24x_undo(s, r24x_sn.f0);
}
/* segment end (before a guest call with nout x87 inputs, before X86C_RET_ST(nout), or at out: with 0); n = entries logged:
 * 0 = clean (the segment's results are exact and committed; nothing written), 1 = bail: everything undone, the exact clone
 * must resume */
static inline __attribute__((always_inline)) int r24x_seg_end(double *x, unsigned nout, u8 *s, const uint32_t *regs, uint32_t esp, uint32_t swbase, unsigned n) {
    uint32_t f1; R24X_CSR(f1, x);
    int bad = r24x_sn.bad;
    if (R24X_MUTANT != 6) { for (unsigned i = 0; i < nout; i++) bad |= r24x_isnan(x[i]); }
    const uint32_t wrong = (f1 & (R24X_MUTANT == 2 ? R24X_FMASK & ~R24X_FOFC : R24X_FMASK)) | (uint32_t)bad;
    const uint32_t dirty = wrong | (uint32_t)r24x_sn.mode;
    if (__builtin_expect(dirty != 0 || sa2v_r24x_force != 0, 0)) {
        if (dirty || r24x_forced()) { r24x_bail(x, s, regs, esp, swbase, f1, bad, (int)wrong, n); return 1; }
    }
#if !defined(__arm__)
    if (n > sa2v_r24x_st[14]) sa2v_r24x_st[14] = n;
    r24x_sn.n = n;
#endif
    R24X_CENSUS_END(0);
    return 0;
}

/* ---- body-level macros (tools/r24x/patch.py inserts these) */
#define R24X_REGS_ const uint32_t r24x_r_[7] = { eax, ecx, edx, ebx, ebp, esi, edi }
/* after the prologue: the resume (exact clone entered by a bailing fast clone), the segment-0 start (fast clone).
 * DISPATCH = "case 1: goto R24X_L_1; case 2: ..." for the body's guest calls; XTRA = an extra uint32_t local the body
 * declares on its prologue line (r24x_xd when none); TOPOUT = "top_out = top0;" in X86C_PROLOGUE_N files (else empty);
 * NEEDST = 1 when the body writes the state's CW / SW / flag bytes mid-segment (patch.py) */
#define R24X_ENTER(DISPATCH, XTRA, TOPOUT, NEEDST) \
    const unsigned r24x_t0 = top0; \
    { const unsigned top0 = (!fast && p24 != 2 && r24x_rs && !r24x_is_own()) ? r24x_rs->top0 : r24x_t0; (void)top0; \
      const int r24x_vfy = !fast && p24 != 2 && sa2v_r24x == 2; (void)r24x_vfy; \
      r24x_le_t *r24x_lp = r24x_le; (void)r24x_lp; int r24x_chk = 0; (void)r24x_chk; uint32_t r24x_xd = 0; (void)r24x_xd; \
      if (!fast && p24 != 2 && r24x_rs && !r24x_is_own()) { r24x_snap_t *rs_ = r24x_rs; r24x_rs = 0; \
          if (R24X_MUTANT != 4) { memcpy(x, rs_->x, sizeof rs_->x); } fl_z = rs_->fl_z; fl_s = rs_->fl_s; ax_sw = rs_->ax_sw; XTRA = rs_->xtra; TOPOUT \
          eax = rs_->r[0]; ecx = rs_->r[1]; edx = rs_->r[2]; ebx = rs_->r[3]; ebp = rs_->r[4]; esi = rs_->r[5]; edi = rs_->r[6]; esp = rs_->esp; swbase = rs_->swbase; \
          (void)fl_z; (void)fl_s; (void)ax_sw; \
          switch (rs_->k + (R24X_MUTANT == 3)) { DISPATCH default: break; } } \
      if (fast) { x[0] = 0; x[1] = 0; x[2] = 0; x[3] = 0; x[4] = 0; x[5] = 0; x[6] = 0; x[7] = 0; sa2v_r24x_st[0]++;   /* (defined asm operands) */ R24X_CENSUS_ENTRY(SELF); R24X_CENSUS_BEGIN(SELF); R24X_REGS_; r24x_seg_begin(0, x, esp, top0, fl_z, fl_s, ax_sw, XTRA, s, r24x_r_, swbase, NEEDST); }
#define R24X_LEAVE() r24x_dig(SELF, eax + 3u * ecx + 5u * edx + 7u * ebx + 11u * ebp + 13u * esi + 17u * edi + 19u * esp); return 0; }
/* before a guest call (nout x87 inputs) or X86C_RET_ST(nout) */
#define R24X_CHK(nout) do { if (fast) { R24X_REGS_; if (r24x_seg_end(x, (nout), s, r24x_r_, esp, swbase, (unsigned)(r24x_lp - r24x_le))) return 1; r24x_chk = 1; } \
        else if (p24 != 2 && __builtin_expect(r24x_cmp.on, 0)) { R24X_REGS_; r24x_cmp_check(x, s, r24x_r_, esp, swbase); } } while (0)
/* at out: (a body that returned x87 values checked at its X86C_RET_ST) */
#define R24X_CHK_OUT() do { if (fast) { if (!r24x_chk) { R24X_REGS_; if (r24x_seg_end(x, 0, s, r24x_r_, esp, swbase, (unsigned)(r24x_lp - r24x_le))) return 1; } } \
        else if (p24 != 2 && __builtin_expect(r24x_cmp.on, 0)) { R24X_REGS_; r24x_cmp_check(x, s, r24x_r_, esp, swbase); } } while (0)
/* at every loop back-edge (a backward goto, a while body): with LOGHI entries used the segment bails now (everything so
 * far is logged; the rest of any straight-line run fits in the log: patch.py checks the body's static store count) */
static __attribute__((noinline, cold)) int r24x_loop_bail(u8 *s, unsigned n) { r24x_sn.n = n; sa2v_r24x_st[3]++; R24X_CENSUS_END(1); r24x_undo(s, r24x_sn.f0); return 1; }
#define R24X_LOOPCHK() do { if (fast && __builtin_expect(r24x_lp >= r24x_le + R24X_LOGHI, 0)) return r24x_loop_bail(s, (unsigned)(r24x_lp - r24x_le)); } while (0)
/* after a guest call: the next segment (label R24X_L_k before it is the resume point); the log cursor restarts */
#define R24X_SEG(k, XTRA, NEEDST) do { if (fast) { R24X_CENSUS_BEGIN(SELF); R24X_REGS_; r24x_seg_begin((k), x, esp, top0, fl_z, fl_s, ax_sw, XTRA, s, r24x_r_, swbase, NEEDST); r24x_chk = 0; r24x_lp = r24x_le; } } while (0)
/* the three clones of a body as separate noinline functions (one giant function with three inlined copies compiled
 * 4x slower: 224 s vs 57 s for sa2v_native_logic.c on the Vita toolchain), and the wrapper: PC53 as before; PC24: exact
 * (r24x 0), or the fast clone and, when it bails, the exact clone resumed */
#ifndef R24X_FAST_ATTR
#define R24X_FAST_ATTR   /* e.g. __attribute__((optimize("O2"))) for the fast clone (compile-time experiments) */
#endif
/* 2026-12-13: B##_fast runs lean (p24=2, fast=0: zero undo log, zero r24x_sn snapshot, zero vmrs fpscr) IN-PLACE
 * under the original PGO-trained hot symbol name so it inherits 100% of ov-profile-all45-1207 counts & layout-1206.ld
 * hot placement while shrinking .text. r24x=0 / r24x=2 (verify) keep B##_ex exact. */
#define R24X_CLONES(B) \
    static __attribute__((noinline)) void B##_p53(u8 *s, u8 *g, const uint32_t SELF) { B(s, g, SELF, 0, 0); } \
    static __attribute__((noinline)) void B##_ex(u8 *s, u8 *g, const uint32_t SELF) { B(s, g, SELF, 1, 0); } \
    static __attribute__((noinline, hot)) R24X_FAST_ATTR int B##_fast(u8 *s, u8 *g, const uint32_t SELF) { sa2v_r24x_st[0]++; return B(s, g, SELF, 2, 0); }
#define R24X_WRAP(B) do { \
        if (!pc24(s)) B##_p53(s, g, SELF); \
        else if (sa2v_r24x == 0 || sa2v_r24x == 2) B##_ex(s, g, SELF); \
        else if (B##_fast(s, g, SELF)) B##_ex(s, g, SELF); } while (0)
/* thread-safe lean PC24 entry for worker threads (coll_job cjn_* matrix leaves): fast=0 (zero r24x globals), p24=2 ((double)(float)) */
#define R24X_LEAN_EXPORT(name, B, va) \
    void *name(void *state, uint32_t pc, void *memory) { (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory; const uint32_t SELF = (va); \
        if (__builtin_expect(pc24(s), 1)) B(s, g, SELF, 2, 0); else B##_p53(s, g, SELF); return memory; }

/* ---- self-test, boot diagnostic and R24X status line: runtime/native/sa2v_r24x_diag.c (one translation unit; a change there
 * does not recompile the transformed native files) */
typedef struct r24x_case_s r24x_case_t;
int sa2v_r24x_selftest(void);                      /* the table in the x87 mode (FZ / DN clear): 1 pass, 2 fail (statistics 10 / 11) */
void sa2v_r24x_diag(void (*out)(const char *));    /* two boot lines: R24X diag (FPSCR, flags per conversion), R24X selftest (3 modes) */
void sa2v_r24x_dump(void (*out)(const char *));    /* the R24X mode line */
#endif
