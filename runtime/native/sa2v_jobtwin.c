/* sa2v_jobtwin.c: the runtime of job-safe twins (branch colljob, 2026-11-15; generator tools/jobtwin/).
 *
 * A twin (cjt_X) is the lifted code of guest function X rewritten by tools/jobtwin/twin.py so that a job worker (a host thread that is
 * not a guest thread) can run it next to the main guest thread:
 *   - every guest store first calls sa2v_jt_wst(memory, address, bytes): outside the worker's private block [sa2v_jt_plo, sa2v_jt_phi)
 *     the old bytes go to the undo log (the job can be undone exactly, in reverse order, if it aborts later);
 *   - the Ninja matrix stack words are the worker's private copies (inside the private block);
 *   - no preemption point (the worker never yields the baton; the glue's sa2v_preempt_filter is the second line of defence);
 *   - anything the worker cannot run (a callee outside the twin set: cjta_X, an indirect call or jump Remill could not resolve, a
 *     missing block, an error) calls sa2v_jt_abort: the job's abort handler (sa2v_jt_on_abort, set by the job) never returns.
 * One job at a time per process (the coll_job worker); the log is reset by sa2v_jt_begin.
 * Cost on the main thread: none (only the worker calls into here). */
#include <stdint.h>
#include <string.h>
#pragma STDC FP_CONTRACT OFF

typedef uint8_t u8;
uint32_t sa2v_jt_plo = 0x02980000u, sa2v_jt_phi = 0x02990000u;   /* the private block (the coll_job worker's: sa2v_colljob.c) */
void (*sa2v_jt_on_abort)(uint32_t why);                          /* the job's abort (longjmp); never returns */
volatile uint32_t sa2v_jt_last_abort;                            /* the guest address (or code) of the last abort, diagnostics */
/* coll_job_fast (run.cfg coll_job_fast=, ab_live; host env SA2V_CJ_FAST; branch dlnext 2026-11-16): 1 = the item-response handlers run from the fast
 * C job copy (tools/jobtwin/ctwin.py fast: the same stores logged, the test without global reloads, no out-of-line call for register-state
 * stores); 0 = the default copy. The routers cjc_X read it per call (a switch between jobs only: sa2v_cj_sync first). */
volatile int sa2v_cj_fast = 1;   /* default on 2026-11-16: Vita DL +12.0 %, AM +3.5 %, verify 7976 ok 0 bad */
uint32_t sa2v_jt_fast_calls, sa2v_jt_fast_fall;
#if !defined(__arm__)
#include <stdlib.h>
int sa2v_cjf_mut;   /* host mutants of the fast copy (ctwin.py JT_MUT) */
__attribute__((constructor)) static void jt_fast_env(void) {
    const char *e = getenv("SA2V_CJ_FAST"); if (e) sa2v_cj_fast = atoi(e);
    if ((e = getenv("SA2V_CJF_MUT"))) sa2v_cjf_mut = atoi(e);
}
#endif

/* The undo log is sized to what a job needs: the largest log of any job in the host proofs (AM / DL / SH / DC, standing and jumping, 1,500 frames,
 * tools/colljob/proof.sh, COLLJOB "log peak") is 60 entries, but Neutral Chao Garden (many Chao + fruits + trees) exceeds 1024 entries and aborted
 * 89% of jobs (neon42-ng-cj1). 8192 leaves wide margin for full Chao Gardens (~160 KB bss). */
#define JT_LOG 32768u
typedef struct { uint32_t a, n; u8 old[12]; } jt_ent;
static jt_ent jt_log[JT_LOG];
static uint32_t jt_n, jt_peak;
uint32_t sa2v_jt_stores, sa2v_jt_logged;                          /* counters (all stores the twins made / logged ones) */

/* Wave 14: 100%-exact, race-free undo-log deduplication keyed by exact (a, n).
 * Because sa2v_jt_undo replays newest-first, once the pre-job bytes of exact [a, a+n) are in jt_log,
 * any subsequent store of the exact same (a, n) during the same job never needs a duplicate entry,
 * and never touches any adjacent byte outside [a, a+n). Disabled in verify mode (sa2v_coll_job == 2). */
#define JT_SEEN_N 1024u
static uint64_t jt_seen_k[JT_SEEN_N];
static uint32_t jt_seen_gen[JT_SEEN_N];
static uint32_t jt_gen = 1u;
extern int sa2v_coll_job __attribute__((weak));

void sa2v_jt_begin(void) {
    jt_n = 0;
    if (++jt_gen == 0u) { memset(jt_seen_gen, 0, sizeof jt_seen_gen); jt_gen = 1u; }
}
uint32_t sa2v_jt_count(void) { return jt_n; }
uint32_t sa2v_jt_peak(void) { return jt_peak; }
/* the logged guest addresses (verify mode): address and size of entry i */
uint32_t sa2v_jt_addr(uint32_t i, uint32_t *n) { *n = jt_log[i].n; return jt_log[i].a; }

__attribute__((noreturn)) void sa2v_jt_abort(uint32_t why) {
    sa2v_jt_last_abort = why;
    void (*h)(uint32_t) = sa2v_jt_on_abort;
    if (h) h(why);
    for (;;) { }   /* no handler: unreachable in a correct build (only a job worker calls twins) */
}

static inline __attribute__((always_inline)) void jt_wst_inline(void *memory, uint32_t a, uint32_t n) {
    sa2v_jt_stores++;
    if (__builtin_expect(a - sa2v_jt_plo < sa2v_jt_phi - sa2v_jt_plo && a + n <= sa2v_jt_phi, 1)) return;   /* private block: nothing to undo */
    if (__builtin_expect(!(&sa2v_coll_job && sa2v_coll_job == 2) && n <= 12u, 1)) {
        const uint64_t key = ((uint64_t)a << 4) | (uint64_t)n;
        const unsigned sl = ((a ^ (a >> 9) ^ (n * 2654435761u)) * 2654435761u) >> 22;
        if (__builtin_expect(jt_seen_gen[sl] == jt_gen && jt_seen_k[sl] == key, 1)) return;
        jt_seen_gen[sl] = jt_gen;
        jt_seen_k[sl] = key;
    }
    if (__builtin_expect(jt_n >= JT_LOG, 0)) sa2v_jt_abort(0xFFFF0001u);
    jt_ent *e = &jt_log[jt_n++];
    e->a = a; e->n = n;
    if (__builtin_expect(n == 4u, 1)) { uint32_t v_; memcpy(&v_, (const u8 *)memory + a, 4); memcpy(e->old, &v_, 4); }
    else if (n == 8u) { uint64_t v_; memcpy(&v_, (const u8 *)memory + a, 8); memcpy(e->old, &v_, 8); }
    else if (n == 2u) { uint16_t v_; memcpy(&v_, (const u8 *)memory + a, 2); memcpy(e->old, &v_, 2); }
    else if (n == 1u) { e->old[0] = ((const u8 *)memory)[a]; }
    else memcpy(e->old, (const u8 *)memory + a, n);
    if (jt_n > jt_peak) jt_peak = jt_n;
    sa2v_jt_logged++;
}
void sa2v_jt_wst(void *memory, uint32_t a, uint32_t n) { jt_wst_inline(memory, a, n); }
void sa2v_jt_wst_log(void *memory, uint32_t a, uint32_t n) { jt_wst_inline(memory, a, n); }   /* the twins' out-of-line call (twin.py) */
/* put back every logged store, newest first (the job aborted) */
void sa2v_jt_undo(void *memory) {
    u8 *g = (u8 *)memory;
    while (jt_n) { const jt_ent *e = &jt_log[--jt_n]; memcpy(g + e->a, e->old, e->n); }
}

/* Remill's escapes in a twin (tools/jobtwin/twin.py renames them): the worker cannot follow them */
void *cjt_7b49c2(void *, uint32_t, void *);
void *cjt_82c2ab(void *, uint32_t, void *);
#if defined(__arm__)
#  include "offsets_vita.h"
#  define JT_EAX VITA_EAX
#  define JT_EDX VITA_EDX
#  define JT_ESP VITA_ESP
#  define JT_SW  VITA_FPU_SW
#  define JT_ST0 VITA_ST0
#  define JT_STS VITA_ST_STRIDE
#else
#  include "offsets_host.h"
#  define JT_EAX HOST_EAX
#  define JT_EDX HOST_EDX
#  define JT_ESP HOST_ESP
#  define JT_SW  HOST_FPU_SW
#  define JT_ST0 HOST_ST0
#  define JT_STS HOST_ST_STRIDE
#endif
static void *cjt_8287c0(void *s, uint32_t pc, void *m) {
    (void)pc;
    u8 *sb = (u8 *)s;
    uint16_t sw; memcpy(&sw, sb + JT_SW, 2);
    const unsigned top = (sw >> 11) & 7u;
    double v; memcpy(&v, sb + JT_ST0 + JT_STS * top, 8);
    int64_t iv;
    if (v >= -9223372036854775808.0 && v < 9223372036854775808.0) iv = (int64_t)v;
    else iv = (int64_t)0x8000000000000000ull;
    const uint32_t lo = (uint32_t)(uint64_t)iv, hi = (uint32_t)((uint64_t)iv >> 32);
    memcpy(sb + JT_EAX, &lo, 4); memcpy(sb + JT_EDX, &hi, 4);
    sw = (uint16_t)((sw & ~0x3800u) | (((top + 1u) & 7u) << 11));
    memcpy(sb + JT_SW, &sw, 2);
    uint32_t esp; memcpy(&esp, sb + JT_ESP, 4); esp += 4u; memcpy(sb + JT_ESP, &esp, 4);
    return m;
}
void *sa2v_jt_function_call(void *s, uint32_t pc, void *m) {
    if (__builtin_expect(pc == 0x008287C0u, 1)) return cjt_8287c0(s, pc, m);
    if (__builtin_expect(pc == 0x007B49C2u, 1)) return cjt_7b49c2(s, pc, m);
    if (__builtin_expect(pc == 0x0082C2ABu, 1)) return cjt_82c2ab(s, pc, m);
    sa2v_jt_abort(pc);
}
void *sa2v_jt_jump(void *s, uint32_t pc, void *m) {
    if (__builtin_expect(pc == 0x008287C0u, 1)) return cjt_8287c0(s, pc, m);
    if (__builtin_expect(pc == 0x007B49C2u, 1)) return cjt_7b49c2(s, pc, m);   /* Egg Quarters: 0x7b46fe indirect tail jump to CRT math 0x7b49c2 */
    if (__builtin_expect(pc == 0x0082C2ABu, 1)) return cjt_82c2ab(s, pc, m);   /* Egg Quarters: CRT math 0x82c2ab */
    sa2v_jt_abort(pc);
}
void *sa2v_jt_async_hyper_call(void *s, uint32_t pc, void *m) { (void)s; (void)m; sa2v_jt_abort(0xFFFF0002u); }
void *sa2v_jt_missing_block(void *s, uint32_t pc, void *m) {
    if (__builtin_expect(pc == 0x008287C0u, 1)) return cjt_8287c0(s, pc, m);   /* Egg Quarters: CRT _ftol2_sse 0x8287c0 */
    if (__builtin_expect(pc == 0x007B49C2u, 1)) return cjt_7b49c2(s, pc, m);   /* Egg Quarters: 0x7a7b50 missing_block call to CRT math 0x7b49c2 */
    if (__builtin_expect(pc == 0x0082C2ABu, 1)) return cjt_82c2ab(s, pc, m);   /* Egg Quarters: CRT math 0x82c2ab */
    sa2v_jt_abort(pc);
}
void *sa2v_jt_error(void *s, uint32_t pc, void *m) { (void)s; (void)m; sa2v_jt_abort(0xFFFF0003u); }

/* C job copies (tools/jobtwin/ctwin.py): a guest store through a host pointer. The worker's own register state and the private block are
 * not logged; anything else inside the guest window is. sa2v_jt_gbase / sa2v_jt_state: set by the job (sa2v_colljob.c). */
u8 *sa2v_jt_gbase; const u8 *sa2v_jt_state;
void sa2v_jt_wstp(const void *p, uint32_t n) {
    const u8 *q = (const u8 *)p;
    if ((uintptr_t)(q - sa2v_jt_state) < 4096u) return;
    const uintptr_t a = (uintptr_t)(q - sa2v_jt_gbase);
    if (a >= 0x20000000u) return;   /* not guest memory (host locals) */
    jt_wst_inline(sa2v_jt_gbase, (uint32_t)a, n);
}

/* Matrix leaves as natives (tools/jobtwin/twin.py / ctwin.py route sub_X -> cjn_X): the native runs when every guest store it can make
 * lands in the private block (the matrix it updates, or the vector it writes), else the translated twin (logged) runs. The natives are the
 * runtime's own exact x86c bodies (sa2v_native_logic.c / _logic2.c / _ninja.c), pure apart from those stores and their stack frame. */
#if defined(__arm__)
#  include "offsets_vita.h"
#  define J_EAX VITA_EAX
#  define J_EBX VITA_EBX
#  define J_EDX VITA_EDX
#  define J_ESP VITA_ESP
#  define J_CW  VITA_FPU_CW
#else
#  include "offsets_host.h"
#  define J_EAX HOST_EAX
#  define J_EBX HOST_EBX
#  define J_EDX HOST_EDX
#  define J_ESP HOST_ESP
#  define J_CW  HOST_FPU_CW
#endif
#include "sa2v_lean.h"
typedef void *jgfn(void *, uint32_t, void *);
jgfn sub_426cc0, sub_4273b0, sub_427470, sub_4274e0, sub_4275b0, sub_427680;
jgfn sa2v_cjn_lean_4273b0, sa2v_cjn_lean_427470, sa2v_cjn_lean_4274e0, sa2v_cjn_lean_4275b0, sa2v_cjn_lean_427680;
jgfn cjt_426cc0, cjt_4273b0, cjt_427470, cjt_4274e0, cjt_4275b0, cjt_427680;
static inline uint32_t jrd(const void *s, int off) { uint32_t v; memcpy(&v, (const u8 *)s + off, 4); return v; }
static inline void jwr(void *s, int off, uint32_t v) { memcpy((u8 *)s + off, &v, 4); }
static inline int jpriv(uint32_t a, uint32_t n) { return a - sa2v_jt_plo < sa2v_jt_phi - sa2v_jt_plo && a + n <= sa2v_jt_phi; }
static inline int jpc24(const void *s) { uint16_t cw; memcpy(&cw, (const u8 *)s + J_CW, 2); return (cw & 0x300u) == 0u; }
uint32_t sa2v_jt_ncall, sa2v_jt_nfall;   /* checked-native calls / falls to the twin */
#define CJN(x, cond) void *cjn_##x(void *s, uint32_t pc, void *m) { \
        sa2v_jt_ncall++; const uint32_t esp_ = jrd(s, J_ESP); (void)esp_; \
        if (jpriv(esp_ - 0x100u, 0x100u) && (cond)) return sub_##x(s, pc, m); \
        sa2v_jt_nfall++; return cjt_##x(s, pc, m); }
#define CJN_LEAN(x, cond) void *cjn_##x(void *s, uint32_t pc, void *m) { \
        sa2v_jt_ncall++; const uint32_t esp_ = jrd(s, J_ESP); (void)esp_; \
        if (jpriv(esp_ - 0x100u, 0x100u) && (cond)) return LEAN_ON(LEAN_G_COLL2) ? sa2v_cjn_lean_##x(s, pc, m) : sub_##x(s, pc, m); \
        sa2v_jt_nfall++; return cjt_##x(s, pc, m); }
/* neon7: direct inline float njTranslate for cjn_427470 when LEAN_G_COLL2 + PC24 (exact x87 evaluation order, zero x86c prologue/epilogue) */
void *cjn_427470(void *s, uint32_t pc, void *m) {
    sa2v_jt_ncall++;
    const uint32_t esp = jrd(s, J_ESP), eax = jrd(s, J_EAX);
    if (__builtin_expect(jpriv(esp - 0x100u, 0x100u) && (eax == 0u || jpriv(eax, 0x30u)), 1)) {
        if (__builtin_expect(LEAN_ON(LEAN_G_COLL2) && !(sa2v_fastr24 & LEAN_CHK) && jpc24(s), 1)) {
            if (eax) {
                u8 *g = (u8 *)m;
                float x, y, z, M[12];
                memcpy(&x, g + esp + 4u, 4); memcpy(&y, g + esp + 8u, 4); memcpy(&z, g + esp + 12u, 4);
                memcpy(M, g + eax, 48);
                const float r3  = ((M[1] * y + M[0] * x) + M[2] * z) + M[3];
                const float r7  = ((M[4] * x + M[5] * y) + M[6] * z) + M[7];
                const float r11 = ((M[8] * x + M[9] * y) + M[10] * z) + M[11];
                memcpy(g + eax + 12u, &r3, 4); memcpy(g + eax + 28u, &r7, 4); memcpy(g + eax + 44u, &r11, 4);
            }
            jwr(s, J_ESP, esp + 4u);
            return m;
        }
        return LEAN_ON(LEAN_G_COLL2) ? sa2v_cjn_lean_427470(s, pc, m) : sub_427470(s, pc, m);
    }
    sa2v_jt_nfall++;
    return cjt_427470(s, pc, m);
}
/* neon11: exact quarter-wave Ninja sin/cos lookup for PC24 direct inline rotation leaves in sa2v_colljob */
static inline float jt_ldf(const u8 *p) { float f; memcpy(&f, p, 4); return f; }
static inline float jt_q(float f) { uint32_t b; memcpy(&b, &f, 4); if ((b & 0x7F800000u) == 0x7F800000u && (b & 0x007FFFFFu)) { b |= 0x00400000u; memcpy(&f, &b, 4); } return f; }
static inline void jt_sincos24(const u8 *g, uint32_t ang, float *so, float *co) {
    const uint32_t idx = ((uint32_t)((int32_t)ang >> 4)) & 0xFFFu, q = idx & 0xC00u, fr = ang & 0xFu;
    float sa, ca;
    if (fr == 0u) {
        switch (q) {
        case 0x000: sa =  jt_ldf(g + 0x008ACF88u + 4u * idx); ca =  jt_ldf(g + 0x008ADF88u - 4u * idx); break;
        case 0x400: sa =  jt_ldf(g + 0x008AEF88u - 4u * idx); ca = -jt_ldf(g + 0x008ABF88u + 4u * idx); break;
        case 0x800: sa = -jt_ldf(g + 0x008AAF88u + 4u * idx); ca = -jt_ldf(g + 0x008AFF88u - 4u * idx); break;
        default:    sa = -jt_ldf(g + 0x008B0F88u - 4u * idx); ca =  jt_ldf(g + 0x008A9F88u + 4u * idx); break;
        }
        *so = jt_q(sa); *co = jt_q(ca);
        return;
    }
    float sb, cb;
    switch (q) {
    case 0x000: sa =  jt_ldf(g + 0x008ACF88u + 4u * idx); sb =  jt_ldf(g + 0x008ACF8Cu + 4u * idx);
                ca =  jt_ldf(g + 0x008ADF88u - 4u * idx); cb =  jt_ldf(g + 0x008ADF84u - 4u * idx); break;
    case 0x400: sa =  jt_ldf(g + 0x008AEF88u - 4u * idx); sb =  jt_ldf(g + 0x008AEF84u - 4u * idx);
                ca = -jt_ldf(g + 0x008ABF88u + 4u * idx); cb = -jt_ldf(g + 0x008ABF8Cu + 4u * idx); break;
    case 0x800: sa = -jt_ldf(g + 0x008AAF88u + 4u * idx); sb = -jt_ldf(g + 0x008AAF8Cu + 4u * idx);
                ca = -jt_ldf(g + 0x008AFF88u - 4u * idx); cb = -jt_ldf(g + 0x008AFF84u - 4u * idx); break;
    default:    sa = -jt_ldf(g + 0x008B0F88u - 4u * idx); sb = -jt_ldf(g + 0x008B0F84u - 4u * idx);
                ca =  jt_ldf(g + 0x008A9F88u + 4u * idx); cb =  jt_ldf(g + 0x008A9F8Cu + 4u * idx); break;
    }
    const float w = (float)fr * 0.0625f;
    *so = jt_q((sb - sa) * w + sa);
    *co = jt_q((cb - ca) * w + ca);
}
void *cjn_4274e0(void *s, uint32_t pc, void *m) {
    sa2v_jt_ncall++;
    const uint32_t esp = jrd(s, J_ESP), ebx = jrd(s, J_EBX);
    if (__builtin_expect(jpriv(esp - 0x100u, 0x100u) && (ebx == 0u || jpriv(ebx, 0x30u)), 1)) {
        if (__builtin_expect(LEAN_ON(LEAN_G_COLL2) && !(sa2v_fastr24 & LEAN_CHK) && jpc24(s), 1)) {
            if (ebx) {
                u8 *g = (u8 *)m;
                uint32_t ang; memcpy(&ang, g + esp + 4u, 4);
                if (ang) {
                    float sn, cs, M[12]; jt_sincos24(g, ang, &sn, &cs); const float ns = -sn;
                    memcpy(M, g + ebx, 48);
                    const float m1  = M[2]  * sn + M[1]  * cs, m2  = M[2]  * cs + M[1]  * ns;
                    const float m5  = M[6]  * sn + M[5]  * cs, m6  = M[6]  * cs + M[5]  * ns;
                    const float m9  = M[10] * sn + M[9]  * cs, m10 = M[10] * cs + M[9]  * ns;
                    memcpy(g + ebx + 4u, &m1, 4);  memcpy(g + ebx + 8u, &m2, 4);
                    memcpy(g + ebx + 20u, &m5, 4); memcpy(g + ebx + 24u, &m6, 4);
                    memcpy(g + ebx + 36u, &m9, 4); memcpy(g + ebx + 40u, &m10, 4);
                }
            }
            jwr(s, J_ESP, esp + 4u);
            return m;
        }
        return LEAN_ON(LEAN_G_COLL2) ? sa2v_cjn_lean_4274e0(s, pc, m) : sub_4274e0(s, pc, m);
    }
    sa2v_jt_nfall++;
    return cjt_4274e0(s, pc, m);
}
void *cjn_4275b0(void *s, uint32_t pc, void *m) {
    sa2v_jt_ncall++;
    const uint32_t esp = jrd(s, J_ESP), ebx = jrd(s, J_EBX);
    if (__builtin_expect(jpriv(esp - 0x100u, 0x100u) && (ebx == 0u || jpriv(ebx, 0x30u)), 1)) {
        if (__builtin_expect(LEAN_ON(LEAN_G_COLL2) && !(sa2v_fastr24 & LEAN_CHK) && jpc24(s), 1)) {
            if (ebx) {
                u8 *g = (u8 *)m;
                uint32_t ang; memcpy(&ang, g + esp + 4u, 4);
                if (ang) {
                    float sn, cs, M[12]; jt_sincos24(g, ang, &sn, &cs); const float ns = -sn;
                    memcpy(M, g + ebx, 48);
                    const float m0  = M[0] * cs + ns * M[2],  m2  = M[2]  * cs + M[0] * sn;
                    const float m4  = ns * M[6] + M[4] * cs,  m6  = M[4]  * sn + M[6] * cs;
                    const float m8  = ns * M[10] + M[8] * cs, m10 = sn * M[8] + cs * M[10];
                    memcpy(g + ebx + 0u, &m0, 4);  memcpy(g + ebx + 8u, &m2, 4);
                    memcpy(g + ebx + 16u, &m4, 4); memcpy(g + ebx + 24u, &m6, 4);
                    memcpy(g + ebx + 32u, &m8, 4); memcpy(g + ebx + 40u, &m10, 4);
                }
            }
            jwr(s, J_ESP, esp + 4u);
            return m;
        }
        return LEAN_ON(LEAN_G_COLL2) ? sa2v_cjn_lean_4275b0(s, pc, m) : sub_4275b0(s, pc, m);
    }
    sa2v_jt_nfall++;
    return cjt_4275b0(s, pc, m);
}
void *cjn_427680(void *s, uint32_t pc, void *m) {
    sa2v_jt_ncall++;
    const uint32_t esp = jrd(s, J_ESP), ebx = jrd(s, J_EBX);
    if (__builtin_expect(jpriv(esp - 0x100u, 0x100u) && (ebx == 0u || jpriv(ebx, 0x30u)), 1)) {
        if (__builtin_expect(LEAN_ON(LEAN_G_COLL2) && !(sa2v_fastr24 & LEAN_CHK) && jpc24(s), 1)) {
            if (ebx) {
                u8 *g = (u8 *)m;
                uint32_t ang; memcpy(&ang, g + esp + 4u, 4);
                if (ang) {
                    float sn, cs, M[12]; jt_sincos24(g, ang, &sn, &cs); const float ns = -sn;
                    memcpy(M, g + ebx, 48);
                    const float m0 = M[1] * sn + M[0] * cs, m1 = M[1] * cs + M[0] * ns;
                    const float m4 = M[5] * sn + M[4] * cs, m5 = M[5] * cs + M[4] * ns;
                    const float m8 = M[9] * sn + M[8] * cs, m9 = M[9] * cs + M[8] * ns;
                    memcpy(g + ebx + 0u, &m0, 4);  memcpy(g + ebx + 4u, &m1, 4);
                    memcpy(g + ebx + 16u, &m4, 4); memcpy(g + ebx + 20u, &m5, 4);
                    memcpy(g + ebx + 32u, &m8, 4); memcpy(g + ebx + 36u, &m9, 4);
                }
            }
            jwr(s, J_ESP, esp + 4u);
            return m;
        }
        return LEAN_ON(LEAN_G_COLL2) ? sa2v_cjn_lean_427680(s, pc, m) : sub_427680(s, pc, m);
    }
    sa2v_jt_nfall++;
    return cjt_427680(s, pc, m);
}
CJN(426cc0, jpriv(jrd(s, J_EDX), 12u))                                        /* njCalcPoint: the output vector EDX */
CJN_LEAN(4273b0, jpriv(jrd(s, J_EDX), 12u))                                   /* the vector transform: the output EDX */
