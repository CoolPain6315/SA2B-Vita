/* sa2v_elight.c: exact native of the enemy-light sprite batch 0x510A00 "EnemyLightPtclDrawExec" (branch ce60-mech, 2026-12-05, docs/MECH_20261205.md).
 *
 * What it is: the display callback the enemy-light queue (up to 512 16-byte items at 0x19F3E98, count [0x1A5AD90], filled by 0x510E20 from the
 * enemies' display 0x510EC0) is drawn by: per item a matrix push / translate / rotate (natives 0x427470 / 0x426E40 / 0x427680 / 0x4275B0), the matrix
 * upload 0x424350, the texture / blend setters 0x4293B0 / 0x429330 / 0x429420 / 0x41FC30 (translated, with their tail 0x4291B0) and the quad builder
 * 0x781370 (translated) whose tail is the draw 0x41C070. Mech stages (Prison Lane 84 items a frame) spend 66-362 host us a frame in it; the Nov 12
 * Vita profile showed 5.5 ms (diag build, DSAMP: possibly inflated by stale markers, DTIME rows added on this branch).
 *
 * The body (runtime/native/sa2v_elight_body.inc, tools/native/gen_elight.sh) is tools/native/x86i.py's whole-tree translation: 0x510A00 with the
 * translated setters, 0x4291B0 and 0x781370 inlined (one C function, registers / x87 values in locals, calls / rets as gotos through the guest
 * stack); natives and FE entry points (tools/native/elight_ext.txt) stay guest calls in the same order with the same arguments; tail jumps into them
 * (0x42C0A0 / 0x42C170 from the setters, 0x41C070 from the quad builder) are a call + our ret (X86I_TAILEXT). The COM vtable calls of the setters
 * are CALLI through the runtime dispatcher, as the translated code. The tree has no x87 arithmetic (loads / stores / FXCH only): float-exact by
 * construction, no PC24 dependence. Every guest store in the guest's order; only the integer flags / FOP / tag word after return are not reproduced
 * (dead, as in the other x86c / x86i natives).
 *
 * Key: run.cfg elight_nat= (host env SA2V_ELIGHT_NAT), default 0 = the translated function, unchanged.
 *   1  native.
 *   2  verify: the native runs first with every own store journaled, guest state rolled back (journal + windows), then the translated function runs on the same input and is authoritative; compared: the journaled addresses, the windows,
 *      callee-saved registers + ESP + CW / TOP (host, SA2V_ELIGHT_FULL=1: also every byte of the guest window after the two runs). ELIGHT line.
 *      The D3D recording hashes of the two runs are reported, not counted: the device-side state of the first run is not rolled back, and the
 *      native-vs-native control (SA2V_ELIGHT_SELF=2) differs on the same calls with the same hash values.
 *      NOTE: mode 2 issues the batch's draws twice (both runs reach the device): diagnostic only.
 *   3  mutant: native with one float store perturbed by 1 ulp (the 3rd own float store of each call outside its stack frame): the hash / verify
 *      proof must see it.
 *   4  verify with the mutant: must count bad.
 * Vita: -Wl,--wrap=sub_510a00 (not in the display-profile build, whose DTIME list wraps the same symbol: there the key is inert). Host harness:
 * the translated body renamed tsx_510a00 (tools/mech/build_host.sh). */
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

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
#endif

#if defined(SA2V_ELIGHT_INERT)   /* Vita display-profile build: DTIME wraps sub_510a00 there; the key exists, the wrapper is not linked in */
#  define WRAPPED sa2v_elight_unused_wrap
#  define REAL sub_510a00
#elif defined(__vita__) || defined(__arm__)
#  define WRAPPED __wrap_sub_510a00
#  define REAL __real_sub_510a00
#else
#  define WRAPPED sub_510a00
#  define REAL tsx_510a00
#endif
void *REAL(void *, uint32_t, void *);
void *__remill_function_call(void *, uint32_t, void *);

int sa2v_elight_nat;   /* run.cfg elight_nat= */
typedef uint8_t u8;
typedef float __attribute__((may_alias, aligned(4))) f32a;
typedef uint32_t __attribute__((may_alias, aligned(1))) u32u;
extern volatile uint32_t sa2v_cur_fn;
#define MARK(va) (sa2v_cur_fn = (va))

/* ---- journal (verify): every own guest store, with the bytes it overwrites ---- */
#if defined(__arm__)
#define JR_MAX 16384
#else
#define JR_MAX 65536
#endif
static struct { uint32_t addr; uint8_t len; uint64_t old; } jr_buf[JR_MAX];
static unsigned jr_n, jr_over; static int jr_on; static const u8 *jr_g, *mut_g;
static unsigned mut_on, mut_n; static uint32_t mut_lo, mut_hi;   /* mutant: the 3rd own float store of a call outside the call's stack frame gets +1 ulp */
static __attribute__((noinline)) void jr_log(const u8 *p, unsigned len) {
    if (jr_n >= JR_MAX) { jr_over++; return; }
    uint64_t o = 0; memcpy(&o, p, len);
    jr_buf[jr_n].addr = (uint32_t)(p - jr_g); jr_buf[jr_n].len = (uint8_t)len; jr_buf[jr_n].old = o; jr_n++;
}
#define JR(p, n) do { if (__builtin_expect(jr_on, 0)) jr_log((p), (n)); } while (0)
static inline uint32_t rd32(const u8 *p) { return *(const u32u *)p; }
static inline void wr32(u8 *p, uint32_t v) { JR(p, 4); *(u32u *)p = v; }
static inline void swr32(u8 *p, uint32_t v) { *(u32u *)p = v; }
static inline void wr8(u8 *p, uint8_t v) { JR(p, 1); *p = v; }
static inline float ldf(const u8 *p) { return *(const f32a *)p; }
static inline void stf(u8 *p, float v) {
    uint32_t u; memcpy(&u, &v, 4);
    if ((u & 0x7F800000u) == 0x7F800000u && (u & 0x007FFFFFu)) u |= 0x00400000u;   /* x87 never holds a signalling NaN */
    wr32(p, u);
    if (__builtin_expect(mut_on, 0)) { const uint32_t a_ = (uint32_t)(p - mut_g); if ((a_ < mut_lo || a_ >= mut_hi) && ++mut_n == 3) *(u32u *)p = u + 1; }
}
#define COVX(a)

#define X86C_PROLOGUE \
    uint32_t eax = rd32(s + N_EAX), ecx = rd32(s + N_ECX), edx = rd32(s + N_EDX), ebx = rd32(s + N_EBX); \
    uint32_t ebp = rd32(s + N_EBP), esi = rd32(s + N_ESI), edi = rd32(s + N_EDI), esp = rd32(s + N_ESP); \
    double x[8]; uint16_t sw0; memcpy(&sw0, s + N_SW, 2); \
    const unsigned top0 = (sw0 >> 11) & 7u; uint32_t swbase = sw0 & ~0x3800u; (void)x; \
    int fl_z = 0, fl_s = 0; (void)fl_z; (void)fl_s; \
    uint32_t fl_a = 0, fl_b = 0, fl_r = 0, ra_ = 0; (void)fl_a; (void)fl_b; (void)fl_r; (void)ra_;
#define X86C_EPILOGUE \
    swr32(s + N_EAX, eax); swr32(s + N_ECX, ecx); swr32(s + N_EDX, edx); swr32(s + N_EBX, ebx); \
    swr32(s + N_EBP, ebp); swr32(s + N_ESI, esi); swr32(s + N_EDI, edi); swr32(s + N_ESP, esp); \
    { const uint16_t sw_ = (uint16_t)(swbase | (top0 << 11)); memcpy(s + N_SW, &sw_, 2); }
#define X86I_BADRET(ra) __builtin_trap()
/* the guest call protocol (as sa2v_ne_cam.c): d0 x87 values handed over in ST0.., d1 taken back */
#define CALLX(DO, va, ret, d0, d1) do { \
        for (unsigned i_ = 0; i_ < (d0); i_++) memcpy(s + N_ST0 + N_STS * ((top0 - (d0) + i_) & 7u), &x[i_], 8); \
        { const uint16_t sw_ = (uint16_t)(swbase | (((top0 - (d0)) & 7u) << 11)); memcpy(s + N_SW, &sw_, 2); } \
        wr32(g + (uint32_t)(esp - 4), (ret)); \
        swr32(s + N_EAX, eax); swr32(s + N_ECX, ecx); swr32(s + N_EDX, edx); swr32(s + N_EBX, ebx); \
        swr32(s + N_EBP, ebp); swr32(s + N_ESI, esi); swr32(s + N_EDI, edi); swr32(s + N_ESP, esp - 4); \
        DO; MARK(SELF); \
        eax = rd32(s + N_EAX); ecx = rd32(s + N_ECX); edx = rd32(s + N_EDX); ebx = rd32(s + N_EBX); \
        ebp = rd32(s + N_EBP); esi = rd32(s + N_ESI); edi = rd32(s + N_EDI); esp = rd32(s + N_ESP); \
        { uint16_t sw_; memcpy(&sw_, s + N_SW, 2); swbase = sw_ & ~0x3800u; } \
        for (unsigned i_ = 0; i_ < (d1); i_++) memcpy(&x[i_], s + N_ST0 + N_STS * ((top0 - (d1) + i_) & 7u), 8); \
    } while (0)
#ifdef ELIGHT_PROF   /* host: time inside the externals (-DELIGHT_PROF; ELIGHTEXT line) */
#include <time.h>
static uint64_t ext_ns, ext_n, exti_ns, exti_n;
#define CALL(fn, va, ret, d0, d1) do { const uint64_t t0_ = clock_gettime_nsec_np(CLOCK_UPTIME_RAW); CALLX(fn(s, (va), g), va, ret, d0, d1); ext_ns += clock_gettime_nsec_np(CLOCK_UPTIME_RAW) - t0_; ext_n++; } while (0)
#define CALLI(tv, ret, d0, d1) do { const uint32_t tgt_ = (tv); const uint64_t t0_ = clock_gettime_nsec_np(CLOCK_UPTIME_RAW); CALLX(__remill_function_call(s, tgt_, g), tgt_, ret, d0, d1); exti_ns += clock_gettime_nsec_np(CLOCK_UPTIME_RAW) - t0_; exti_n++; } while (0)
#else
#define CALL(fn, va, ret, d0, d1) CALLX(fn(s, (va), g), va, ret, d0, d1)
#define CALLI(tv, ret, d0, d1) do { const uint32_t tgt_ = (tv); CALLX(__remill_function_call(s, tgt_, g), tgt_, ret, d0, d1); } while (0)
#endif

#include "sa2v_elight_body.decl"

#define ELRUN_PRE() do { } while (0)
#define ELRUN_POST() do { } while (0)
static __attribute__((noinline)) void body_elight(u8 *s, u8 *g, const uint32_t SELF) {
    mut_g = g; mut_n = 0; mut_hi = rd32(s + N_ESP) + 8u; mut_lo = mut_hi - 0x4008u;
    X86C_PROLOGUE
#include "sa2v_elight_body.inc"
out:
    X86C_EPILOGUE
}
#undef ELRUN_PRE
#undef ELRUN_POST
#include "sa2v_elrun_part.c"   /* (a .c part, not a .inc: a new .h / .inc makes the host harness recompile every runtime file) */

/* ---- counters / verify ---- */
static struct { uint32_t calls, native, verify, vbad, vwin, vjr, vreg, vrec, vmem, jr_over; uint32_t first_kind, first_addr, first_t, first_n; } ec;
static void note_bad(unsigned kind, uint32_t addr, uint32_t t, uint32_t n) {
    if (!ec.first_kind) { ec.first_kind = kind; ec.first_addr = addr; ec.first_t = t; ec.first_n = n; }
}
/* windows (restored + compared): the vertex write-pointer / FE draw block 0x1933EF0.., the FE state object [0x2670544], 0x25EFFCC, the queue count
 * and the matrix stack around its pointer [0x1A557FC] (pointer word included) */
#define NWIN 5
static struct { uint32_t a, n; } vwin[NWIN];
#define WIN_BYTES 0x800u
static u8 vsnap[WIN_BYTES], vnat[WIN_BYTES];
static struct { uint32_t addr; uint8_t len; uint64_t val; } vjr[JR_MAX];
static void win_set(const u8 *g) {
    const uint32_t fe = rd32(g + 0x2670544u), ms = rd32(g + 0x1A557FCu);
    vwin[0].a = 0x1933EF0u; vwin[0].n = 0x2E0u;                                         /* 0x1933EF0 .. 0x19341D0 */
    vwin[1].a = (fe >= 0x400000u && fe < 0x0A000000u) ? fe : 0x2670544u; vwin[1].n = 0x40u;
    vwin[2].a = 0x25EFFC0u; vwin[2].n = 0x10u;
    vwin[3].a = 0x1A557C0u; vwin[3].n = 0x50u;                                         /* device pointer .. matrix-stack pointer .. 0x1A5580C */
    vwin[4].a = (ms >= 0x400030u && ms < 0x0A000000u - 0x300u) ? ms - 0x30u : 0x1A5AD80u; vwin[4].n = 0x300u;
}
static void win_save(const u8 *g, u8 *d) { for (unsigned i = 0; i < NWIN; i++) { memcpy(d, g + vwin[i].a, vwin[i].n); d += vwin[i].n; } }
static void win_load(u8 *g, const u8 *d) { for (unsigned i = 0; i < NWIN; i++) { memcpy(g + vwin[i].a, d, vwin[i].n); d += vwin[i].n; } }
#define CPU_OFF 2100u
#define CPU_LEN 800u
#ifndef __arm__
extern uint64_t sa2v_rec_hash;
#define REC_SEED 1469598103934665603ull
#define GM_LO 0x00400000u
#define GM_SIZE (0x0A000000u - GM_LO)
static u8 *gm_nat;   /* FULL: the whole guest window after the native run (rollback is journal + windows only: a whole-memory restore breaks the
                                   shim's host-side state, the SA2V_ELIGHT_SELF control faults with it); every byte must match after the translated run */ static int full = -1;
#endif

#ifndef __arm__
static int el_self = -1;   /* host controls of verify: SA2V_ELIGHT_SELF=1 the translated function in place of the native first run (its stores are not
                              journaled: windows only), =2 the native as the second, authoritative run (what the double run changes by itself) */
#endif
/* host FULL compare: bytes a second run of the same call changes by itself (the SA2V_ELIGHT_SELF control flags them too): call counters of the
 * runtime outside the guest program, listed here after that control (SA2V_ELIGHT_IGN=lo-hi,... adds ranges) */
static int el_ign(uint32_t a) {
    static uint32_t r[16][2]; static int n = -1;
    if (n < 0) { n = 0; const char *e = getenv("SA2V_ELIGHT_IGN"); while (e && *e && n < 16) { char *q; r[n][0] = (uint32_t)strtoul(e, &q, 16); if (*q != '-') break; r[n][1] = (uint32_t)strtoul(q + 1, &q, 16); n++; e = *q ? q + 1 : q; } }
    for (int i = 0; i < n; i++) if (a >= r[i][0] && a < r[i][1]) return 1;
    return 0;
}
static void *run_native(u8 *s, u8 *g) {
#ifndef __arm__
    if (el_self < 0) el_self = getenv("SA2V_ELIGHT_SELF") ? atoi(getenv("SA2V_ELIGHT_SELF")) : 0;
    if (el_self == 1 && jr_on) { const uint32_t pc = 0x510A00u; jr_on = 0; REAL(s, pc, g); jr_on = 1; return g; }
#endif
    body_elight(s, g, 0x510A00u);
    return g;
}
static void verify(u8 *s, u8 *g, uint32_t pc, int mut) {
    ec.verify++;
    win_set(g);
    const uint32_t esp = rd32(s + N_ESP), esp_lo = esp - 0x4000u, esp_hi = esp + 8u;   /* the frame both runs scribble on: not compared */
    u8 cpu_save[CPU_LEN]; memcpy(cpu_save, s + CPU_OFF, CPU_LEN);
    win_save(g, vsnap);
#ifndef __arm__
    if (full < 0) full = getenv("SA2V_ELIGHT_FULL") != NULL;
    if (full && !gm_nat) gm_nat = malloc(GM_SIZE);
    const uint64_t rec0 = sa2v_rec_hash; sa2v_rec_hash = REC_SEED;
#endif
    jr_g = g; jr_n = 0; jr_over = 0; jr_on = 1; mut_on = (unsigned)mut;
    run_native(s, g);
    jr_on = 0; mut_on = 0; ec.jr_over += jr_over;
#ifndef __arm__
    const uint64_t rec_n = sa2v_rec_hash; sa2v_rec_hash = REC_SEED;
    if (full) memcpy(gm_nat, g + GM_LO, GM_SIZE);
#endif
    win_save(g, vnat);
    const uint32_t rn[5] = { rd32(s + N_EBX), rd32(s + N_ESI), rd32(s + N_EDI), rd32(s + N_EBP), rd32(s + N_ESP) };
    uint16_t cw_n, sw_n; memcpy(&cw_n, s + N_CW, 2); memcpy(&sw_n, s + N_SW, 2);
    const unsigned njr = jr_n;
    for (unsigned i = 0; i < njr; i++) { vjr[i].addr = jr_buf[i].addr; vjr[i].len = jr_buf[i].len; vjr[i].val = 0; memcpy(&vjr[i].val, g + jr_buf[i].addr, jr_buf[i].len); }
    for (unsigned i = njr; i > 0; i--) memcpy(g + jr_buf[i - 1].addr, &jr_buf[i - 1].old, jr_buf[i - 1].len);
    win_load(g, vsnap);
    memcpy(s + CPU_OFF, cpu_save, CPU_LEN);
#ifndef __arm__
    if (el_self == 2) body_elight(s, g, 0x510A00u); else   /* control: native vs native (what the double run changes by itself) */
#endif
    REAL(s, pc, g);
    MARK(0x510A00u);
    int bad = 0;
#ifndef __arm__
    { const uint64_t rec_t = sa2v_rec_hash; sa2v_rec_hash = rec0; if (rec_t != rec_n) ec.vrec++; }   /* information only, not counted as bad: the native-vs-native control
        (SA2V_ELIGHT_SELF=2) differs on the same calls with the same hashes (the device-side state of the first run is not rolled back) */
    if (full) {
        for (uint32_t o = 0; o < GM_SIZE; o += 4096) {
            if (!memcmp(gm_nat + o, g + GM_LO + o, 4096)) continue;
            for (uint32_t k = 0; k < 4096; k++) { const uint32_t a = GM_LO + o + k;
                if (gm_nat[o + k] == g[a] || (a >= esp_lo && a < esp_hi) || el_ign(a)) continue;
                note_bad(3, a, g[a], gm_nat[o + k]); if (!bad) ec.vmem++; bad = 1;
                if (getenv("SA2V_ELIGHT_BADLOG") && ec.verify < 4) fprintf(stderr, "ELIGHTBAD mem %08x translated %02x native %02x (verify %u)\n", a, g[a], gm_nat[o + k], ec.verify); }
        }
    }
#endif
    { const u8 *pn = vnat; for (unsigned i = 0; i < NWIN; i++) { const u8 *gp = g + vwin[i].a;
        if (memcmp(gp, pn, vwin[i].n)) for (uint32_t o = 0; o < vwin[i].n; o++) if (gp[o] != pn[o]) { note_bad(1, vwin[i].a + o, gp[o], pn[o]); ec.vwin++; bad = 1; break; }
        pn += vwin[i].n; } }
    for (unsigned i = 0; i < njr; i++) {
        const uint32_t a = vjr[i].addr; if (a >= esp_lo && a < esp_hi) continue;
        uint64_t cur = 0; memcpy(&cur, g + a, vjr[i].len);
        if (cur != vjr[i].val) { note_bad(2, a, (uint32_t)cur, (uint32_t)vjr[i].val); ec.vjr++; bad = 1; break; }
    }
    { const uint32_t rt[5] = { rd32(s + N_EBX), rd32(s + N_ESI), rd32(s + N_EDI), rd32(s + N_EBP), rd32(s + N_ESP) };
      uint16_t cw_t, sw_t; memcpy(&cw_t, s + N_CW, 2); memcpy(&sw_t, s + N_SW, 2);
      for (unsigned k = 0; k < 5; k++) if (rt[k] != rn[k]) { note_bad(4, k, rt[k], rn[k]); ec.vreg++; bad = 1; break; }
      if (cw_t != cw_n || (sw_t & 0x3800u) != (sw_n & 0x3800u)) { note_bad(5, 0, cw_t | (uint32_t)sw_t << 16, cw_n | (uint32_t)sw_n << 16); ec.vreg++; bad = 1; } }
    if (bad) ec.vbad++;
}

void sa2v_elight_dump(void (*emit)(const char *)) {
    if (!ec.calls) return;
    char b[400];
    snprintf(b, sizeof b, "ELIGHT key %d: calls %u native %u | verify %u bad %u (windows %u journal %u memory %u registers %u, journal overflow %u; D3D rec differs %u: double-run artefact, not counted) | first kind %u addr %08x translated %08x native %08x",
             sa2v_elight_nat, ec.calls, ec.native, ec.verify, ec.vbad, ec.vwin, ec.vjr, ec.vmem, ec.vreg, ec.jr_over, ec.vrec, ec.first_kind, ec.first_addr, ec.first_t, ec.first_n);
    emit(b);
    elrun_dump(emit);
}
#ifndef __arm__
#include <time.h>
static int el_time = -1; static uint64_t el_ns;
static void el_emit(const char *l) { fprintf(stderr, "%s\n", l); }
__attribute__((constructor)) static void el_host_init(void) { const char *e = getenv("SA2V_ELIGHT_NAT"); if (e) sa2v_elight_nat = atoi(e);
    if ((e = getenv("SA2V_ELIGHT_RUN"))) sa2v_elight_run = atoi(e); if ((e = getenv("SA2V_ELRUN_CENSUS"))) er_census = atoi(e);
    /* SA2V_ELRUN_KEYFILE=name (A/B hash proofs): the keys from a file in the working directory ("nat N run M"), so the A and B runs have byte-identical
     * environments (the boot passes' draw hash depends on the environment block's bytes: uninitialised guest memory, VERIFIED 2026-12-05) */
    if ((e = getenv("SA2V_ELRUN_KEYFILE"))) { FILE *f = fopen(e, "r"); int a = 0, b = 0; if (f) { if (fscanf(f, "nat %d run %d", &a, &b) == 2) { sa2v_elight_nat = a; sa2v_elight_run = b; } fclose(f); } } }
#endif

#ifdef ELIGHT_PROF
#define EL_EXT() fprintf(stderr, "ELIGHTEXT direct externals %.2f us/call (%.1f calls), COM indirect %.2f us/call (%.1f calls)\n", ext_ns / 1000.0 / ec.calls, (double)ext_n / ec.calls, exti_ns / 1000.0 / ec.calls, (double)exti_n / ec.calls)
#else
#define EL_EXT() do { } while (0)
#endif
void *WRAPPED(void *state, uint32_t pc, void *memory) {
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const int k = sa2v_elight_nat;
    ec.calls++;
#ifndef __arm__
    if (el_time < 0) el_time = getenv("SA2V_ELIGHT_TIME") != NULL;
    const uint64_t t0 = el_time ? clock_gettime_nsec_np(CLOCK_UPTIME_RAW) : 0;
#  define EL_DONE() do { if (el_time) { el_ns += clock_gettime_nsec_np(CLOCK_UPTIME_RAW) - t0; if (!(ec.calls & 0xFFu)) fprintf(stderr, "ELIGHTTIME key %d calls %u us/call %.2f\n", k, ec.calls, (double)el_ns / 1000.0 / (double)ec.calls); \
            EL_EXT(); } \
        if (!(ec.calls & 0xFFu)) sa2v_elight_dump(el_emit); } while (0)
#else
#  define EL_DONE() do { } while (0)
#endif
    void *r = memory;
    if (sa2v_elight_run) {
        MARK(0x510A00u); elrun_call(s, g); ec.native++;
    } else if (k == 1 || k == 3) {
        mut_on = k == 3;
        MARK(0x510A00u); run_native(s, g); mut_on = 0; ec.native++;
    } else if (k == 2 || k == 4) {
        verify(s, g, pc, k == 4);
    } else {
        r = REAL(state, pc, memory);
    }
    EL_DONE();
    return r;
}
