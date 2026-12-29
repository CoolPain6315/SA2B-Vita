/* ==== end of the generated section ==== */

/* ---- the wrappers, the key, the hardware verify and the CRINAT line (hand-written; tools/crinat/tail.c) ---- */
int sa2v_cri_nat;   /* run.cfg cri_nat= (main.c) / host env SA2V_CRI_NAT: bit 1 0x845250, 2 0x845650, 4 0x83AA10 (7 = all), 8 verify (15),
                       32 0x845650 without its lean copy (exact per-operation rounding, the first version; A/B) */
void (*sa2v_crinat_log)(const char *);   /* main.c sets it with the key (the CRINAT line every 16384 calls of 0x845250) */
#if !defined(__arm__)
#include <stdio.h>
#include <stdlib.h>
static int cv_mut;   /* host-only mutants (SA2V_CRINAT_MUT): 1..3 flip one byte of the native's recorded 0x845650 result (verify),
                         4 drops the lean copy's exact redo (the difftest must then differ) */
int sa2v_crinat_line(char *, int);
static void cn_exit_dump(void) { char b[600]; if (sa2v_crinat_line(b, sizeof b) > 0) fprintf(stderr, "%s\n", b); }
__attribute__((constructor)) static void crinat_env(void) {
    const char *e = getenv("SA2V_CRI_NAT"); if (e) sa2v_cri_nat = atoi(e);
    e = getenv("SA2V_CRINAT_MUT"); if (e) cv_mut = atoi(e);
    if (sa2v_cri_nat) atexit(cn_exit_dump);
}
#else
#include <stdio.h>
#endif
#define CN_NAT(va, VA) \
static __attribute__((noinline)) void *nat_##va(void *state, uint32_t pc, void *memory) { \
    (void)pc; const uint32_t SELF = VA; MARK(SELF); u8 *s = (u8 *)state, *g = (u8 *)memory; \
    if (pc24(s)) body_##va(s, g, SELF, 1); else body_##va(s, g, SELF, 0); \
    return memory; }
CN_NAT(845250, 0x845250u)
enum { CV_OBJ = 0x400, CV_STK_LO = 0x100, CV_STK_HI = 0x10, CV_STK = CV_STK_LO + CV_STK_HI, CV_CPU = 32 + 2 + 2 + 20 };
static const unsigned cv_ro[8] = {N_EAX, N_ECX, N_EDX, N_EBX, N_EBP, N_ESI, N_EDI, N_ESP};
/* 0x845650 in PC24: the LEAN copy (p24 = 2: plain float conversions, no per-operation range test and no VFP->core transfer for it)
 * with an exact redo. The copy's writes are confined to the object [this+0x28, this+0x3D8) (its own stores and 0x839FC0's), its
 * frame and the callee frame [ESP-0x40, ESP) (deepest store ESP-0x24) and the CPU block; those are snapshotted (on the C stack, NEON
 * copy), the OFC / UFC flags cleared, the lean copy run; if a flag was raised (cn_fl_acc: before the callee, or at the end) the
 * snapshot is restored and the exact copy (p24 = 1) runs from the start. Exact by docs/LEAN_ROUND.md s.2 (C2: plain != exact implies
 * OFC or UFC; flags are sticky over a chain). cri_nat bit 32: always the exact copy (A/B). PC53: the p24 = 0 copy. */
static uint32_t cn_lean_calls, cn_lean_redo, cn_lean_off;
static __attribute__((noinline, cold)) void b845650_exact(u8 *s, u8 *g) { body_845650(s, g, 0x845650u, 1); }
static __attribute__((noinline, cold)) void b845650_p53(u8 *s, u8 *g) { body_845650(s, g, 0x845650u, 0); }
static __attribute__((noinline)) void b845650_lean(u8 *s, u8 *g) { body_845650(s, g, 0x845650u, 2); }
enum { CL_OBJ0 = 0x28, CL_OBJ = 0x3B0, CL_STK = 0x40 };
static __attribute__((noinline)) void *nat_845650(void *state, uint32_t pc, void *memory) {
    (void)pc; MARK(0x845650u); u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (!pc24(s)) { b845650_p53(s, g); return memory; }
    const uint32_t E = rd32(s + N_ESP), T = rd32(s + N_ECX);
    if ((sa2v_cri_nat & 32) || !(E >= 0x10000u + CL_STK && E <= 0x10000000u && T >= 0x10000u && T <= 0x10000000u - 0x400u)) {
        cn_lean_off++; b845650_exact(s, g); return memory;
    }
    u8 obj[CL_OBJ] __attribute__((aligned(16))), stk[CL_STK] __attribute__((aligned(16))), st[64] __attribute__((aligned(16))), cpu[CV_CPU];
    for (int i = 0; i < 8; i++) memcpy(cpu + 4 * i, s + cv_ro[i], 4);
    memcpy(cpu + 32, s + N_SW, 2); memcpy(cpu + 34, s + N_CW, 2); memcpy(cpu + 36, s + N_SWF, 20);
    for (int i = 0; i < 8; i++) memcpy(st + 8 * i, s + N_ST0 + N_STS * i, 8);
    cn_copy(stk, g + E - CL_STK, CL_STK); cn_copy(obj, g + T + CL_OBJ0, CL_OBJ);
    const uint32_t f0 = lean_csr(); lean_setcsr(f0 & ~LEAN_FM); cn_fl_acc = 0;
    b845650_lean(s, g);
    cn_lean_calls++;
#if !defined(__arm__)
    if (cv_mut == 4) { cn_fl_acc = 0; lean_setcsr(lean_csr() & ~LEAN_FM); }   /* host mutant: the redo never taken (must differ) */
#endif
    if (__builtin_expect((cn_fl_acc | lean_csr()) & LEAN_FM, 0)) {
        cn_lean_redo++;
        for (int i = 0; i < 8; i++) memcpy(s + cv_ro[i], cpu + 4 * i, 4);
        memcpy(s + N_SW, cpu + 32, 2); memcpy(s + N_CW, cpu + 34, 2); memcpy(s + N_SWF, cpu + 36, 20);
        for (int i = 0; i < 8; i++) memcpy(s + N_ST0 + N_STS * i, st + 8 * i, 8);
        cn_copy(g + E - CL_STK, stk, CL_STK); cn_copy(g + T + CL_OBJ0, obj, CL_OBJ);
        lean_setcsr(lean_csr() & ~LEAN_FM);
        b845650_exact(s, g);
    }
    lean_setcsr(lean_csr() | (f0 & LEAN_FM));   /* the caller's flags back (LEAN_LEAVE's rule) */
    return memory;
}
CN_NAT(83aa10, 0x83AA10u)

/* ---- cri_nat bit 8: hardware verify.
 *   0x845650 (CriAuSynthPrimitive vfunc +0x4C): two runs. Its only callee is 0x839FC0 (an 8-lane ramp on this+0x28: writes
 *            [this+0xD8, this+0x118)); its own stores go to [this+0x28, this+0x3D8) (EBP = this+0x28: +0x20..+0x3AF; EBX = this:
 *            +0xCC..+0x3B7) and its frame (read off the listing: every store is EBX-, EBP- or ESP-based). Snapshot: the CPU block
 *            (EAX..ESP, SW, CW, the FCOM flag bytes), the 8 x87 slots, the object [this, this+0x400) and the stack
 *            [ESP-0x100, ESP+0x10). Run the native, record, restore, run the translated body, compare (object and stack
 *            [ESP-0x40, ESP+4), which holds float temporaries: a dword pair that is NaN on both sides counts as equal, counted
 *            nan-only, as the difftest allows NaN payload differences); the CPU block bit for bit;
 *            the x87 slots counted apart (deadST: the stack is empty at the return, the translated code leaves stale values),
 *            KEEP THE TRANSLATED RESULT.
 *   0x845250 / 0x83AA10: NO two-run verify: their vtable callees (AISAC curve / apply, the player's status method, 0x845650)
 *            must not run twice. Bit 8 re-checks every fast copy (destination == source right after the memcpy: cn_rep_*); the
 *            exactness proof is the host difftest with recording fakes (tools/crinat/crinat_diff.sh).
 * Status: SW, CW, C1 and the exception-flag bytes are compared, not the C0 / C2 / C3 flag bytes (the translated code leaves them
 * unspecified after arithmetic; every FNSTSW image is compared through EAX / SW), as sa2v_stagenat.c's verify does.
 * Skipped (translated result, counted busy): another thread or an outer call already inside verify (static buffers), or a
 * window outside 0x10000..0x10000000. */
typedef struct { u8 cpu[CV_CPU]; u8 st[64]; u8 stk[CV_STK]; u8 obj[CV_OBJ]; } cvs_t;
static cvs_t cv_pre, cv_nat;
static int cv_busy;
static uint32_t cv_calls, cv_ok, cv_bad, cv_skip, cv_busy_n, cv_dead_st, cv_nanonly, cv_f[4], cv_first_call, cv_first_off; static int cv_first_f;
static const char *const cv_fname[4] = {"regs", "sw", "frame", "obj"};
static void cv_get(cvs_t *o, const u8 *s, const u8 *g, uint32_t E, uint32_t T) {
    for (int i = 0; i < 8; i++) memcpy(o->cpu + 4 * i, s + cv_ro[i], 4);
    memcpy(o->cpu + 32, s + N_SW, 2); memcpy(o->cpu + 34, s + N_CW, 2); memcpy(o->cpu + 36, s + N_SWF, 20);
    for (int i = 0; i < 8; i++) memcpy(o->st + 8 * i, s + N_ST0 + N_STS * i, 8);
    memcpy(o->stk, g + E - CV_STK_LO, CV_STK); memcpy(o->obj, g + T, CV_OBJ);
}
static void cv_put(const cvs_t *o, u8 *s, u8 *g, uint32_t E, uint32_t T) {
    for (int i = 0; i < 8; i++) memcpy(s + cv_ro[i], o->cpu + 4 * i, 4);
    memcpy(s + N_SW, o->cpu + 32, 2); memcpy(s + N_CW, o->cpu + 34, 2); memcpy(s + N_SWF, o->cpu + 36, 20);
    for (int i = 0; i < 8; i++) memcpy(s + N_ST0 + N_STS * i, o->st + 8 * i, 8);
    memcpy(g + E - CV_STK_LO, o->stk, CV_STK); memcpy(g + T, o->obj, CV_OBJ);
}
static int cv_first_nan(const u8 *a, const u8 *b, uint32_t n) {   /* n: a multiple of 4 */
    for (uint32_t i = 0; i + 4 <= n; i += 4) {
        const uint32_t x = rd32(a + i), y = rd32(b + i);
        if (x == y) continue;
        if ((x & 0x7F800000u) == 0x7F800000u && (x & 0x007FFFFFu) && (y & 0x7F800000u) == 0x7F800000u && (y & 0x007FFFFFu)) { cv_nanonly++; continue; }
        for (uint32_t k = 0; k < 4; k++) if (a[i + k] != b[i + k]) return (int)(i + k);
    }
    return -1;
}
static int cv_first(const u8 *a, const u8 *b, uint32_t n) { for (uint32_t i = 0; i < n; i++) if (a[i] != b[i]) return (int)i; return -1; }
static __attribute__((noinline)) void *cv_run_845650(void *state, uint32_t pc, void *memory) {
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP), T = rd32(s + N_ECX);
    if (!(E >= 0x10000u + CV_STK_LO && E <= 0x10000000u - CV_STK_HI && T >= 0x10000u && T <= 0x10000000u - CV_OBJ)) { cv_skip++; return tsx_845650(state, pc, memory); }
    if (__atomic_exchange_n(&cv_busy, 1, __ATOMIC_ACQUIRE)) { cv_busy_n++; return tsx_845650(state, pc, memory); }
    cv_calls++;
    cv_get(&cv_pre, s, g, E, T);
    nat_845650(state, pc, memory);
    cv_get(&cv_nat, s, g, E, T);
#if !defined(__arm__)
    if (cv_mut == 1) cv_nat.obj[0x48 + (cv_calls % 0x300)] ^= 0x10;          /* an object byte */
    else if (cv_mut == 2) cv_nat.cpu[0] ^= 1;                                /* EAX */
    else if (cv_mut == 3) cv_nat.stk[CV_STK_LO - 0x10] ^= 1;                 /* a frame byte (the saved EBX) */
#endif
    cv_put(&cv_pre, s, g, E, T);
    void *r = tsx_845650(state, pc, memory);
    cvs_t *t = &cv_pre; cv_get(t, s, g, E, T);   /* cv_pre now holds the translated result */
    int f = -1, off = -1;
    t->cpu[37] = cv_nat.cpu[37]; t->cpu[41] = cv_nat.cpu[41]; t->cpu[43] = cv_nat.cpu[43];   /* the C0 / C2 / C3 flag bytes: not compared (below) */
    if ((off = cv_first(t->cpu, cv_nat.cpu, 32)) >= 0) f = 0;
    else if ((off = cv_first(t->cpu + 32, cv_nat.cpu + 32, CV_CPU - 32)) >= 0) f = 1;
    else if ((off = cv_first_nan(t->stk + CV_STK_LO - 0x40, cv_nat.stk + CV_STK_LO - 0x40, 0x44)) >= 0) f = 2;   /* float temporaries at [ESP+8]: NaN-only allowed */
    else if ((off = cv_first_nan(t->obj, cv_nat.obj, CV_OBJ)) >= 0) f = 3;
    if (memcmp(t->st, cv_nat.st, 64)) cv_dead_st++;
    if (f < 0) cv_ok++;
    else { cv_bad++; cv_f[f]++; if (!cv_first_f) { cv_first_f = f + 1; cv_first_call = cv_calls; cv_first_off = (uint32_t)off; } }
    __atomic_store_n(&cv_busy, 0, __ATOMIC_RELEASE);
    return r;
}

static uint32_t cn_calls[3];   /* calls of the natives (and of the verify path) */
#if !defined(__arm__)
/* host-only census (docs/P1_CRI_SYNTH_20261210.md s.1): 0x845250's callers (its return address) and results, and calls of the three
 * functions on a thread other than the first caller's (the CRI sound thread would be one): CRICENSUS line */
#include <pthread.h>
static pthread_t cc_main; static int cc_have; static uint32_t cc_foreign[3], cc_ret[4], cc_site[4], cc_site_n[4], cc_site_other;
static void cc_note(int k, const u8 *s, const u8 *g) {
    if (!cc_have) { cc_main = pthread_self(); cc_have = 1; }
    else if (!pthread_equal(cc_main, pthread_self())) cc_foreign[k]++;
    if (k) return;
    const uint32_t ra = rd32(g + rd32(s + N_ESP));
    for (int i = 0; i < 4; i++) { if (cc_site[i] == ra) { cc_site_n[i]++; return; } if (!cc_site[i]) { cc_site[i] = ra; cc_site_n[i] = 1; return; } }
    cc_site_other++;
}
#define CC_NOTE(k) cc_note((k), (const u8 *)state, (const u8 *)memory)
#define CC_RET() do { const uint32_t e_ = rd32((const u8 *)state + N_EAX); cc_ret[e_ < 3 ? e_ : 3]++; } while (0)
#else
#define CC_NOTE(k) ((void)0)
#define CC_RET() ((void)0)
#endif
int sa2v_crinat_line(char *b, int cap) {
    if (!sa2v_cri_nat) return 0;
    char ff[80] = "";
    if (cv_first_f) snprintf(ff, sizeof ff, " first: %s +0x%x at call %u", cv_fname[cv_first_f - 1], (unsigned)cv_first_off, (unsigned)cv_first_call);
    return snprintf(b, (size_t)cap, "CRINAT mode %d: calls 845250 %u 845650 %u 83aa10 %u | 845650 lean %u redo %u exact %u | copy fast %u literal %u | verify(bit 8) 845650 two-run calls %u ok %u MISMATCH %u"
        " (regs %u sw %u frame %u obj %u) skip %u busy %u deadST %u nan-only %u%s | copy-check %u bad %u",
        sa2v_cri_nat, (unsigned)cn_calls[0], (unsigned)cn_calls[1], (unsigned)cn_calls[2], (unsigned)cn_lean_calls, (unsigned)cn_lean_redo, (unsigned)cn_lean_off, (unsigned)cn_rep_fast, (unsigned)cn_rep_slow,
        (unsigned)cv_calls, (unsigned)cv_ok, (unsigned)cv_bad, (unsigned)cv_f[0], (unsigned)cv_f[1], (unsigned)cv_f[2], (unsigned)cv_f[3],
        (unsigned)cv_skip, (unsigned)cv_busy_n, (unsigned)cv_dead_st, (unsigned)cv_nanonly, ff, (unsigned)cn_rep_checks, (unsigned)cn_rep_bad);
}
static __attribute__((noinline, cold)) void cn_periodic(void) {
    char b[600];
#if !defined(__arm__)
    if (sa2v_crinat_line(b, sizeof b) > 0) fprintf(stderr, "%s\n", b);
    fprintf(stderr, "CRICENSUS 845250 callers %08x:%u %08x:%u %08x:%u %08x:%u other %u | EAX 0/1/2/other %u/%u/%u/%u | calls off the first thread 845250 %u 845650 %u 83aa10 %u\n",
        cc_site[0], cc_site_n[0], cc_site[1], cc_site_n[1], cc_site[2], cc_site_n[2], cc_site[3], cc_site_n[3], cc_site_other,
        cc_ret[0], cc_ret[1], cc_ret[2], cc_ret[3], cc_foreign[0], cc_foreign[1], cc_foreign[2]);
#else
    if (sa2v_crinat_log && sa2v_crinat_line(b, sizeof b) > 0) sa2v_crinat_log(b);
#endif
}

/* the entries. Key off: the translated body (one load and a branch). Every caller is guest code on the main thread (the sound
 * manager 0x77EE90 -> CriAuSynth vfuncs 0x8466C0 / 0x846BF0 -> 0x845250 -> vtable 0x83AA10 / 0x845650); the counters are
 * statistics only. */
void *sub_845250(void *state, uint32_t pc, void *memory) {
    if (!(sa2v_cri_nat & 1)) return tsx_845250(state, pc, memory);
    if (__builtin_expect((++cn_calls[0] & 0x3FFFu) == 0, 0)) cn_periodic();
    CC_NOTE(0);
    void *r = nat_845250(state, pc, memory); CC_RET(); return r;
}
void *sub_845650(void *state, uint32_t pc, void *memory) {
    if (!(sa2v_cri_nat & 2)) return tsx_845650(state, pc, memory);
    cn_calls[1]++; CC_NOTE(1);
    if (sa2v_cri_nat & 8) return cv_run_845650(state, pc, memory);
    return nat_845650(state, pc, memory);
}
void *sub_83aa10(void *state, uint32_t pc, void *memory) {
    if (!(sa2v_cri_nat & 4)) return tsx_83aa10(state, pc, memory);
    cn_calls[2]++; CC_NOTE(2);
    return nat_83aa10(state, pc, memory);
}
