/* sa2v_aud2_shim.c: main-thread side of the native audio redesign, stage 1 (docs/AUDIO_REDESIGN.md;
 * work/audio-redesign/h1/API_MAP.md). Helper 1, 2026-10-28.
 *
 * Every main-thread path into the CRI sound renderer goes through one of the 19 direct entries of the CRI voice-list
 * code 0x83B820-0x83CCC0, or through the player methods that read [player+778h]. VERIFIED by crixref over
 * 0x83B800-0x83CD00 and by the +778h/+790h scan; the details are in API_MAP.md table 1. Each entry is replaced here by:
 *   POST       0x83B820 (setters), 0x83C190 (stop by player), 0x83C2B0 (stop by id): the whole original function is
 *              replayed later on the audio thread, in ring order, between renders, with the locks held and main's
 *              x87 control word. The param struct is copied by value at post. Main does not wait.
 *   POST_WAIT  0x8355B0 (per-tick server): replayed on the audio thread while main waits. It also drains every
 *              earlier POST first, in order. Main sees all results on return, so [player+778h] stays exact.
 *   FLUSH      0x83CC00 create, 0x83CA30 / 0x83C880 stop-and-wait, 0x831180 player wait, 0x83BFA0 / 0x83C0C0 stop4,
 *              0x83B9E0 flag, 0x83BF00 destroy-all, 0x83CCC0: wait until every posted command has run, then call the
 *              original on main (it takes the locks as today). These cannot run on the audio thread: the steal and
 *              stop-and-wait loops Sleep(1) until a render progresses.
 *   READ       0x83B8E0, 0x83BC50, 0x83BC80, 0x83BCC0, 0x83BD40, 0x83BDC0, 0x83BEC0 (unlocked queries, return used):
 *              flush only when commands are pending, then the original.
 *   STATUS     player methods 0x82F6C0 (+4), 0x82F7D0 (+38h), 0x82FF50, 0x82FF80, 0x830260, 0x8302C0, 0x830350
 *              (they read [+778h] / [+790h]): flush only while a posted stop (which recomputes [+778h] through
 *              0x8300A0 -> 0x82FE60) has not run yet.
 * Exactness argument and the list of observable differences: API_MAP.md sections 2 and 3. In short: a run with
 * the shim equals an original run in which main lost the lock race up to the next drain, and main reads nothing that
 * a pending command writes.
 *
 * Key: run.cfg audio_native (the lead parses it in main.c into sa2v_audio_native; host env SA2V_AUDIO_NATIVE), default 0.
 * With 0, or on the audio thread (replays and the audio thread's own calls), every shim calls the renamed translated
 * body (tsx_X) straight through: one load and a branch. With 1, before the audio thread's first drain
 * (sa2v_aud2_active() == 0), or when post fails, the original locked path runs too, after a flush when anything is
 * queued, so order is kept.
 * Linking: the translated bodies are renamed tsx_X. On the host: same-length Mach-O string patch, WRAPS "tsx:X" in
 * build_mods.sh. On the Vita: arm-vita-eabi-objcopy --redefine-sym sub_X=tsx_X on each translated object
 * (RESULT.md has the lines).
 *
 * Thread safety. Main is the only producer. Payload slots are main-owned until posted, and the command's seq retires
 * them (done_seq >= seq, acquire inside sa2v_aud2_done_seq). The audio thread reads a payload only while executing
 * that command. Each replay runs under the audio thread's locks A+B (drain contract). */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sa2v_aud2.h"
#include "sa2v_plat.h"
#ifdef __vita__
#include "../audio/sa2v_aud_diag.h"
#endif

#if defined(__arm__)
#  include "offsets_vita.h"
#  define N_EAX VITA_EAX
#  define N_ECX VITA_ECX
#  define N_EDX VITA_EDX
#  define N_ESP VITA_ESP
#  define N_CW  VITA_FPU_CW
#else
#  include "offsets_host.h"
#  define N_EAX HOST_EAX
#  define N_ECX HOST_ECX
#  define N_EDX HOST_EDX
#  define N_ESP HOST_ESP
#  define N_CW  HOST_FPU_CW
#  include <stdlib.h>
#endif

typedef uint8_t u8;
typedef uint32_t __attribute__((may_alias, aligned(1))) u32u;
typedef uint16_t __attribute__((may_alias, aligned(1))) u16u;
static inline uint32_t rd32(const u8 *p) { return *(const u32u *)p; }
static inline void wr32(u8 *p, uint32_t v) { *(u32u *)p = v; }
static inline uint16_t rd16(const u8 *p) { return *(const u16u *)p; }
static inline void wr16(u8 *p, uint16_t v) { *(u16u *)p = v; }
static inline float ldf(const u8 *p) { float f; memcpy(&f, p, 4); return f; }
static inline void stf(u8 *p, float f) { memcpy(p, &f, 4); }

typedef void *gfn(void *, uint32_t, void *);
void *__remill_function_call(void *, uint32_t, void *);
#define TSX(x) gfn tsx_##x;
TSX(83b820) TSX(83c190) TSX(83c2b0) TSX(8355b0)
TSX(83cc00) TSX(83ca30) TSX(83c880) TSX(831180) TSX(83bfa0) TSX(83c0c0) TSX(83b9e0) TSX(83bf00) TSX(83ccc0)
TSX(83b8e0) TSX(83bc50) TSX(83bc80) TSX(83bcc0) TSX(83bd40) TSX(83bdc0) TSX(83bec0)
TSX(82f6c0) TSX(82f7d0) TSX(82ff50) TSX(82ff80) TSX(830260) TSX(8302c0) TSX(830350)

extern int sa2v_audio_async_server;   /* below (K_SRVA) */
/* run.cfg audio_noflush= (bits, default 0; Helper 7, 2026-10-28; host env SA2V_AUDIO_NOFLUSH). Each bit removes one kind
 * of main-thread wait; every bit falls back to the stage-1 behaviour (flush, then the original) when its precondition
 * does not hold. Details and the exactness arguments: work/audio-redesign/h7/RESULT.md.
 *   NF_STATUS 1: a STATUS reader after a posted stop does not flush when the player's current [+778h] lies in that
 *                reader's stop-invariant set (a stop or stop4 maps it to a value the reader treats the same way).
 *   NF_CREATE 2: voice create 0x83CC00 runs on the audio thread as a post_wait (main gets the exact EAX; no flush and
 *                no lock wait behind the render) unless the voice list is in steal-and-wait mode ([list+20h] == 1).
 *   NF_POST4  4: stop4 0x83BFA0 / 0x83C0C0 and the flag call 0x83B9E0 are posted like the stops (return value 0). The
 *                stop4s are posted only together with NF_STATUS: alone they would make the STATUS readers flush more
 *                (host: 0x83C0C0 runs ~7 times/s, mostly with nothing queued, so as FLUSH + original it cost nothing). */
int sa2v_audio_noflush;
int sa2v_audio_cre_async = 1;   /* Wave 44: optimistic async K_CRE (0x83CC00) when NF_CREATE is enabled; 0 = sync post_wait fallback */
enum { NF_STATUS = 1, NF_CREATE = 2, NF_POST4 = 4, NF_CRE_ASYNC = 8 };
extern int sa2v_audio_native;   /* defined in sa2v_native_snd.c; run.cfg audio_native= (main.c) / host env SA2V_AUDIO_NATIVE; 0 = original path */
#if !defined(__arm__)
__attribute__((constructor)) static void shim_env(void) {
    const char *e = getenv("SA2V_AUDIO_NATIVE"); if (e) sa2v_audio_native = atoi(e);
    if ((e = getenv("SA2V_AUDIO_ASYNC_SERVER"))) sa2v_audio_async_server = atoi(e);
    if ((e = getenv("SA2V_AUDIO_NOFLUSH"))) sa2v_audio_noflush = (int)strtol(e, 0, 0);
}
#endif

/* statistics (main writes; any thread may read approximately) */
typedef struct { uint32_t posted, post_fail, slot_busy, waited, flushes, flush_fail, read_flush, status_flush; } shim_stats;
static shim_stats SS;
static uint32_t replay_player_diff;
extern uint32_t sa2v_snd_mid_drains;   /* sa2v_native_snd.c */
static uint32_t cre_exec_us, cre_exec_n, cre_exec_max;   /* audio thread writes, the AUD2NF line reads (approximate) */
void sa2v_aud2_shim_stats(uint32_t out[9]) { memcpy(out, &SS, sizeof SS); out[8] = __atomic_load_n(&replay_player_diff, __ATOMIC_RELAXED); }
/* audio_noflush statistics (Helper 7). Main-side counters are written by main only; the stop verifier (vf_*) by the
 * audio thread only. Entry index: 0 create 0x83CC00, 1 0x83CA30, 2 0x83C880, 3 0x831180, 4 0x83BFA0, 5 0x83C0C0,
 * 6 0x83B9E0, 7 0x83BF00, 8 0x83CCC0. */
enum { E_CRE, E_SWID, E_SWPL, E_PWAIT, E_S4P, E_S4I, E_FLAG, E_DALL, E_CUE, E_N };
typedef struct { uint32_t calls[E_N], flushes[E_N];   /* per FLUSH-class entry: calls on main, calls that flushed */
                 uint32_t st_reads, st_skip, cre_wait, cre_steal, cre_fail, posted4, steal_vals, cre_us, cre_max_us;
                 uint32_t vf_stops, vf_players, vf_unsafe, vf_trans[6][6]; } nf_stats;
static nf_stats NS;
void sa2v_aud2_noflush_stats(nf_stats *out);
void sa2v_aud2_noflush_stats(nf_stats *out) { memcpy(out, &NS, sizeof NS); }

static inline int on(const void *state) {
    return sa2v_audio_native >= 1 && !sa2v_aud2_is_audio_thread(state);
}
/* wait until every command posted so far has executed. sa2v_aud2_flush fails only when the channel is inactive (then
 * nothing is queued: post fails while inactive) or after sa2v_aud2_timeout_us. A timed-out flush is retried, because
 * running a locked original with commands still queued would reorder them. */
static uint32_t flush_all_count(void);
static void flush_all(void) {
    while (sa2v_aud2_pending() != 0) {
        SS.flushes++;
        if (sa2v_aud2_flush() == 0) return;
        if (!sa2v_aud2_active()) return;
        SS.flush_fail++;
    }
}
static uint32_t flush_all_count(void) { if (sa2v_aud2_pending() == 0) return 0; flush_all(); return 1; }

/* ------------------------------------------------------------------------------------- payload slots (POST) */
#define PAY_BYTES 0x3B0u          /* the CRI param struct (player+28h); 0x838DB0 reads up to +380h, +394h = player */
#define NPAY      128u
static u8 pay[NPAY][PAY_BYTES] __attribute__((aligned(16)));
static uint32_t pay_seq[NPAY];    /* seq of the command that uses the slot (0 = free) */
static uint32_t pay_next;
/* Wave 45: per-player status_dirty tracking so K_CREA / K_STOPP / K_S4P on one player never force STATUS_SHIM flushes on unrelated idle players */
#define ST_DIRTY_MAX 8u
static uint32_t status_dirty_all;
static uint32_t status_dirty_pl[ST_DIRTY_MAX];
static uint32_t status_dirty_pseq[ST_DIRTY_MAX];

static inline void status_mark_dirty(uint32_t pl, uint32_t seq) {
    if (!pl) { status_dirty_all = seq; return; }
    const uint32_t done = sa2v_aud2_done_seq();
    int free_i = -1;
    for (unsigned i = 0; i < ST_DIRTY_MAX; i++) {
        if (status_dirty_pl[i] == pl) { status_dirty_pseq[i] = seq; return; }
        if (free_i < 0 && (!status_dirty_pl[i] || status_dirty_pseq[i] <= done)) free_i = (int)i;
    }
    if (free_i >= 0) { status_dirty_pl[free_i] = pl; status_dirty_pseq[free_i] = seq; return; }
    status_dirty_all = seq;
}
static inline int status_is_dirty(uint32_t pl) {
    const uint32_t done = sa2v_aud2_done_seq();
    if (status_dirty_all && done < status_dirty_all) return 1;
    for (unsigned i = 0; i < ST_DIRTY_MAX; i++)
        if (status_dirty_pl[i] == pl && done < status_dirty_pseq[i]) return 1;
    return 0;
}

/* the replay (audio thread, under A+B): copy the payload onto the guest stack well below the live frame, push
 * (payload, arg2), set ECX and main's x87 control word, call the translated body, restore. */
enum { K_SET = 0, K_STOPP = 1, K_STOPI = 2, K_SRV = 3, K_SRVA = 4,   /* K_SRV: server with post_wait; K_SRVA: async */
       K_CRE = 5, K_S4P = 6, K_S4I = 7, K_FLAG = 8,                     /* audio_noflush (Helper 7) */
       K_SYN = 9, K_SYNV = 10, K_CREA = 11 };                           /* cri_post + Wave 44 async K_CRE */
#ifdef SA2V_CRIPOST
static void syn_replay(u8 *s, u8 *g, void *memory, const sa2v_aud2_cmd *c, uint32_t base, uint32_t esp);   /* below */
static int  syn_cre_prep(const void *state, uint32_t syn);
static void syn_cre_note(uint32_t syn, uint32_t seq);
#endif
static void *native_83b820(void *state, void *memory);   /* below */
/* args of the Helper 7 kinds: K_CRE (post_wait) param* = args[2], id = args[3]; K_S4P player = args[5], id = args[3],
 * player [+780h]/[+784h] at post = args[6]/[7]; K_S4I mode = args[2], id = args[3]; K_FLAG ids = args[2], args[3],
 * args[5], flag = args[6]. */

/* stop verifier (audio thread, inside the replay of every posted stop / stop4): [+778h] of every player owning a voice
 * in the list, before and after. NF_STATUS is exact iff no transition leaves a reader's invariant set (vf_unsafe == 0).
 * Reader classes (from the disassembly): 0x82F6C0 -> game 0x4370A0: {1,2} {0,3} {4}; 0x82F7D0: {0,1,2} {3} {4};
 * 0x82FF80 / 0x830260 / 0x8302C0 / 0x830350: {0} vs non-zero; 0x82FF50 does not read [+778h]. */
#define ST_A 0x06u   /* {1,2}: 0x82F6C0 */
#define ST_B 0x07u   /* {0,1,2}: 0x82F7D0 */
#define ST_C 0x16u   /* {1,2,4}: the zero-testing readers */
#define ST_ALL 0xFFFFFFFFu
static inline uint32_t clsA(uint32_t v) { return v == 1 || v == 2 ? 0 : v == 0 || v == 3 ? 1 : v == 4 ? 2 : 3 + v; }
static inline uint32_t clsB(uint32_t v) { return v <= 2 ? 0 : v == 3 ? 1 : v == 4 ? 2 : 3 + v; }
static inline uint32_t clsC(uint32_t v) { return v != 0; }
#define VF_MAXP 16u
typedef struct { uint32_t n, pl[VF_MAXP], pre[VF_MAXP]; } vf_set;
static void vf_collect(const u8 *g, uint32_t vl, vf_set *v) {
    v->n = 0;
    for (uint32_t li = 0; li < 2; li++) {
        uint32_t node = rd32(g + vl + (li ? 0x10u : 0x4u));
        for (uint32_t k = 0; node && k < 512u; k++) {
            const uint32_t voice = node - 4u, pl = rd32(g + voice + 0xC8u);
            uint32_t j = 0; while (j < v->n && v->pl[j] != pl) j++;
            if (j == v->n && pl && v->n < VF_MAXP) { v->pl[v->n] = pl; v->pre[v->n] = rd32(g + pl + 0x778u); v->n++; }
            node = rd32(g + voice + 8u);
        }
    }
}
static void vf_check(const u8 *g, const vf_set *v) {
    NS.vf_stops++;
    for (uint32_t j = 0; j < v->n; j++) {
        const uint32_t a = v->pre[j], b = rd32(g + v->pl[j] + 0x778u);
        NS.vf_players++; NS.vf_trans[a < 5 ? a : 5][b < 5 ? b : 5]++;
        if ((a < 5 && ((ST_A >> a) & 1u) && clsA(a) != clsA(b)) || (a < 5 && ((ST_B >> a) & 1u) && clsB(a) != clsB(b)) ||
            (a < 5 && ((ST_C >> a) & 1u) && clsC(a) != clsC(b))) NS.vf_unsafe++;
    }
}
static void nf_log(void);
static void snd_lists_log(const u8 *g);
/* run.cfg audio_async_server=1 (default 0): the per-tick server is posted without waiting (lead, 2026-10-28; Vita stage 1
 * showed main waiting ~1.3 ms per tick in post_wait for it). Main writes the server's out* = 0 itself and returns the
 * previous pass's EAX (HYPOTHESIS: the callers use neither EAX nor out beyond the constant 0); the replay writes out*
 * into a scratch slot on the audio thread's stack. Observable difference (documented in docs/AUDIO_REDESIGN.md):
 * the player status [player+778h] / [+790h] and the voice statuses the server computes become visible at the drain
 * after the post (<= one block, ~10.7 ms) instead of before main's next instruction; the 7 STATUS readers read the
 * value of the previous pass in that window. Stops keep their flush-before-read rule. */
int sa2v_audio_async_server;
static uint32_t srv_last_eax;
/* SA2V_AUD2_TRACE builds: the trace's onset clock needs the moment a server pass really completed (on main, or replayed
 * on the audio thread), not the return of a posted call: the trace does not wrap 0x8355B0 when the shim is linked */
#ifdef SA2V_AUD2_TRACE
void sa2v_aud2_trace_server_done(int posted, uint32_t seq);
#  define A2T_SERVER_DONE() sa2v_aud2_trace_server_done(0, 0)
#else
#  define A2T_SERVER_DONE() ((void)0)
#endif
#ifdef SA2V_CRIPOST
static volatile int syn_replaying;          /* audio thread: inside a K_SYN replay (main-only entries reached from it are counted) */
static uint32_t syn_bad_calls;              /* audio thread writes */
#  define SYN_BAD_CALL() do { if (syn_replaying) __atomic_store_n(&syn_bad_calls, syn_bad_calls + 1u, __ATOMIC_RELAXED); } while (0)
#else
#  define SYN_BAD_CALL() ((void)0)
#endif
static uint32_t replay(void *state, void *memory, const sa2v_aud2_cmd *c) {
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t kind = c->args[1], slot = c->args[2], cw = c->args[4];
    const uint32_t esp0 = rd32(s + N_ESP), eax0 = rd32(s + N_EAX), ecx0 = rd32(s + N_ECX), edx0 = rd32(s + N_EDX);
    const uint16_t cw0 = rd16(s + N_CW);
    const uint32_t base = ((esp0 - 0x800u) & ~0xFu) - PAY_BYTES;    /* exec's own args sit at esp - 0x100 */
    uint32_t esp = base;
#ifdef SA2V_CRIPOST
    if (kind == K_SYN || kind == K_SYNV) {   /* own stack layout and register setup; restores like the others */
        syn_replay(s, g, memory, c, base, esp);
        wr16(s + N_CW, cw0);
        wr32(s + N_ESP, esp0); wr32(s + N_EAX, eax0); wr32(s + N_ECX, ecx0); wr32(s + N_EDX, edx0);
        return 0;
    }
#endif
    if (kind == K_SET || kind == K_STOPP) {
        memcpy(g + base, pay[slot], PAY_BYTES);
        const uint32_t pl = rd32(pay[slot] + 0x394u);                /* player fields the body reads (HYPOTHESIS: stable) */
        if (pl && (rd32(g + pl + 0x780u) != c->args[6] || rd32(g + pl + 0x784u) != c->args[7])) __atomic_store_n(&replay_player_diff, replay_player_diff + 1u, __ATOMIC_RELAXED);
        esp -= 12; wr32(g + esp + 4, base); wr32(g + esp + 8, c->args[3]);
    } else if (kind == K_SRVA) {
        esp -= 8; wr32(g + base, 0); wr32(g + esp + 4, base);          /* out* -> scratch on the audio stack */
    } else if (kind == K_S4P) {                                         /* 0x83BFA0 reads only [param+394h] */
        wr32(g + base + 0x394u, c->args[5]);
        const uint32_t pl = c->args[5];
        if (pl && (rd32(g + pl + 0x780u) != c->args[6] || rd32(g + pl + 0x784u) != c->args[7])) __atomic_store_n(&replay_player_diff, replay_player_diff + 1u, __ATOMIC_RELAXED);
        esp -= 12; wr32(g + esp + 4, base); wr32(g + esp + 8, c->args[3]);
    } else if (kind == K_CREA) {
        memcpy(g + base, pay[slot], PAY_BYTES);
        esp -= 12; wr32(g + esp + 4, base); wr32(g + esp + 8, c->args[3]);
    } else if (kind == K_CRE || kind == K_S4I) {
        esp -= 12; wr32(g + esp + 4, c->args[2]); wr32(g + esp + 8, c->args[3]);
    } else if (kind == K_FLAG) {
        esp -= 20; wr32(g + esp + 4, c->args[2]); wr32(g + esp + 8, c->args[3]); wr32(g + esp + 12, c->args[5]); wr32(g + esp + 16, c->args[6]);
    } else {
        esp -= 8; wr32(g + esp + 4, c->args[3]);
    }
    wr32(g + esp, SA2V_AUD2_RET_PC);
    wr32(s + N_ECX, c->ecx); wr32(s + N_ESP, esp); wr16(s + N_CW, (uint16_t)cw);
    vf_set vf; const int verify = (sa2v_audio_noflush & NF_STATUS) && (kind == K_STOPP || kind == K_STOPI || kind == K_S4P || kind == K_S4I);
    if (verify) vf_collect(g, c->ecx, &vf);
    switch (kind) {
    case K_SET:   native_83b820(s, memory); break;
    case K_STOPP: tsx_83c190(s, 0x0083C190u, memory); break;
    case K_STOPI: tsx_83c2b0(s, 0x0083C2B0u, memory); break;
    case K_CRE: { const uint64_t t0 = sa2v_plat_mono_us(); tsx_83cc00(s, 0x0083CC00u, memory);   /* diag 2026-11-12: the create's own time on the audio thread */
                  const uint32_t us = (uint32_t)(sa2v_plat_mono_us() - t0); cre_exec_us += us; cre_exec_n++; if (us > cre_exec_max) cre_exec_max = us; break; }
    case K_CREA: { const uint64_t t0 = sa2v_plat_mono_us(); tsx_83cc00(s, 0x0083CC00u, memory);
                   const uint32_t us = (uint32_t)(sa2v_plat_mono_us() - t0); cre_exec_us += us; cre_exec_n++; if (us > cre_exec_max) cre_exec_max = us;
                   if (__builtin_expect(rd32(s + N_EAX) == 0u, 0)) {
                       /* Roll back main's optimistic 0x845330 ([node+0x14]++) via synth->vfunc+0x38 (0x846520) */
                       const uint32_t syn = rd32(pay[slot] + 0x38Cu);
#ifdef __vita__
                       if (__builtin_expect(sa2v_aud_diag, 0))
                           sa2v_aud_diag_log("AUD2_FAIL", "K_CREA_ROLLBACK syn=%08x ecx=%08x a5=%08x a6=%08x a7=%08x",
                                             (unsigned)syn, (unsigned)c->ecx, (unsigned)c->args[5], (unsigned)c->args[6], (unsigned)c->args[7]);
#endif
                       if (syn) {
                           const uint32_t vfn = rd32(g + rd32(g + syn) + 0x38u);
                           const uint32_t sp2 = base - 0x20u;
                           wr32(g + sp2, SA2V_AUD2_RET_PC);
                           wr32(g + sp2 + 4u, c->args[5]);
                           wr32(g + sp2 + 8u, c->args[6]);
                           wr32(g + sp2 + 12u, c->args[7]);
                           wr32(s + N_ECX, syn); wr32(s + N_ESP, sp2);
                           __remill_function_call(s, vfn, g);
                           wr32(s + N_EAX, 0u);
                       }
                   }
                   break; }
    case K_S4P:   tsx_83bfa0(s, 0x0083BFA0u, memory); break;
    case K_S4I:   tsx_83c0c0(s, 0x0083C0C0u, memory); break;
    case K_FLAG:  tsx_83b9e0(s, 0x0083B9E0u, memory); break;
    default:      tsx_8355b0(s, 0x008355B0u, memory); A2T_SERVER_DONE(); nf_log(); snd_lists_log(g); break;
    }
    if (verify) vf_check(g, &vf);
    const uint32_t r = rd32(s + N_EAX);
    if (kind == K_SRVA || kind == K_SRV) __atomic_store_n(&srv_last_eax, r, __ATOMIC_RELAXED);
    wr16(s + N_CW, cw0);
    wr32(s + N_ESP, esp0); wr32(s + N_EAX, eax0); wr32(s + N_ECX, ecx0); wr32(s + N_EDX, edx0);
    return r;
}
/* the contract wants natives registered before the channel is active: at load time */
static int replay_id = -1;
__attribute__((constructor)) static void shim_register(void) { replay_id = sa2v_aud2_native_register(replay); }
static int ensure_registered(void) { return replay_id; }

/* post one of the three fire-and-forget entries; 0 = posted (the guest call is complete), -1 = run the original */
static int post_kind(u8 *s, u8 *g, uint32_t kind, uint32_t param, uint32_t arg2) {
    if (ensure_registered() < 0 || !sa2v_aud2_active()) return -1;
    sa2v_aud2_cmd c; memset(&c, 0, sizeof c);
    c.fn = SA2V_AUD2_OP_NATIVE; c.nargs = 0; c.ecx = rd32(s + N_ECX);
    c.args[0] = (uint32_t)replay_id; c.args[1] = kind; c.args[3] = arg2; c.args[4] = rd16(s + N_CW);
    uint32_t slot = 0;
    if (kind == K_SET || kind == K_STOPP) {
        slot = pay_next;
        if (pay_seq[slot] && pay_seq[slot] > sa2v_aud2_done_seq()) { SS.slot_busy++; return -1; }
        memcpy(pay[slot], g + param, PAY_BYTES);
        const uint32_t pl = rd32(pay[slot] + 0x394u);
        if (pl) { c.args[6] = rd32(g + pl + 0x780u); c.args[7] = rd32(g + pl + 0x784u); }
        c.args[2] = slot;
    }
    if (sa2v_aud2_post(&c) != 0) { SS.post_fail++; return -1; }
    const uint32_t seq = sa2v_aud2_last_seq();
    if (kind == K_SET || kind == K_STOPP) { pay_seq[slot] = seq; pay_next = (slot + 1u) % NPAY; }
    if (kind == K_STOPP) status_mark_dirty(rd32(pay[slot] + 0x394u), seq);
    else if (kind != K_SET) status_mark_dirty(0u, seq);
    SS.posted++;
    return 0;
}
/* post one of the Helper 7 fire-and-forget kinds (args already filled: [2], [3], [5], [6], [7]); 0 = posted */
static int post_nf(u8 *s, uint32_t kind, sa2v_aud2_cmd *c, int dirty) {
    if (ensure_registered() < 0 || !sa2v_aud2_active()) return -1;
    c->fn = SA2V_AUD2_OP_NATIVE; c->nargs = 0; c->ecx = rd32(s + N_ECX);
    c->args[0] = (uint32_t)replay_id; c->args[1] = kind; c->args[4] = rd16(s + N_CW);
    if (sa2v_aud2_post(c) != 0) { SS.post_fail++; return -1; }
    if (dirty) status_mark_dirty(kind == K_S4P ? c->args[5] : 0u, sa2v_aud2_last_seq());
    SS.posted++; NS.posted4++;
    return 0;
}
static inline void *ret_n(u8 *s, void *memory, uint32_t eax, uint32_t pop) {
    wr32(s + N_EAX, eax); wr32(s + N_ESP, rd32(s + N_ESP) + 4u + pop);
    return memory;
}

/* Native 0x838DB0 (CriAuVoice::SetParam, vtable 0x898454[+0x04]): exact 1:1 translation of 0x838DB0..0x8390E1.
 * Replaces ~165 nested translated x86 getter/setter calls per voice (incl. 64x2=128 calls for an 8x8 float memcpy).
 * Uses a 4-entry cache for pure speaker-pan helper 0x838CD0(angle, dist, out[8]), calling guest 0x838CD0 on miss.
 * Returns 1 if handled natively, 0 to fall back to guest 0x838DB0 (only if [esi+0x94] string len >= 0x80 or null p/st). */
static uint32_t nat838db0_fast, nat838db0_pan_hit, nat838db0_pan_miss;
typedef struct { uint32_t ang, dist, cfg0, cfg24, valid; float pan[8]; } pan_ent;
static pan_ent pan_cache[4];
static uint32_t pan_rr;
static int native_838db0(u8 *s, u8 *g, uint32_t edi, uint32_t esi, uint32_t sp) {
    const uint32_t v = rd32(g + edi + 0x1Cu);
    if (__builtin_expect(!v, 0)) return 0;
    const uint32_t sr = rd32(g + v + 0x2Cu);
    if (!sr) { nat838db0_fast++; return 1; }
    const uint32_t p = rd32(g + sr + 0x18u), st = rd32(g + sr + 0x14u);
    if (__builtin_expect(!p || !st, 0)) return 0;
    const uint32_t strp = rd32(g + esi + 0x94u);
    size_t slen = 0;
    if (strp) {
        const char *cs = (const char *)(g + strp);
        while (slen < 0x80u && cs[slen] != '\0') slen++;
        if (__builtin_expect(slen >= 0x80u, 0)) return 0;
    }
    /* 0x8444D0 -> 0x83EE00 */
    {
        const uint32_t a363 = (uint32_t)g[esi + 0x363u];
        uint32_t fl = rd32(g + st + 4u);
        if (a363 == 1u) fl = (fl | 8u) & ~0x10u; else fl = (fl & ~8u) | 0x10u;
        wr32(g + st + 4u, fl);
        wr32(g + v + 0x34u, a363);
    }
    /* 0x8442D0, 0x8442F0, 0x8443D0, 0x844310, 0x844760 */
    wr32(g + p + 0x08u, rd32(g + esi + 0x20u));
    wr32(g + p + 0x0Cu, rd32(g + esi + 0x28u));
    wr32(g + p + 0x10u, rd32(g + esi + 0x30u));
    memcpy(g + p + 0x14u, g + esi + 0x38u, 24u);
    wr32(g + p + 0x19Cu, rd32(g + esi + 0x380u));
    /* 0x838CD0(angle=[esi+0x36C], dist=[esi+0x374], pan[8]) with ECX=0x932534 */
    float pan[8];
    {
        const uint32_t ang = rd32(g + esi + 0x36Cu), dist = rd32(g + esi + 0x374u);
        const uint32_t cfg0 = rd32(g + 0x00932534u), cfg24 = rd32(g + 0x00932558u);
        int hit = 0;
        for (unsigned i = 0; i < 4u; i++) {
            if (pan_cache[i].valid && pan_cache[i].ang == ang && pan_cache[i].dist == dist &&
                pan_cache[i].cfg0 == cfg0 && pan_cache[i].cfg24 == cfg24) {
                memcpy(pan, pan_cache[i].pan, 32u);
                nat838db0_pan_hit++;
                hit = 1;
                break;
            }
        }
        if (!hit) {
            const uint32_t out_va = sp - 0x40u, csp = out_va - 0x10u;
            memset(g + out_va, 0, 32u);
            wr32(g + csp, 0x00838E93u);
            wr32(g + csp + 4u, ang);
            wr32(g + csp + 8u, dist);
            wr32(g + csp + 12u, out_va);
            wr32(s + N_ECX, 0x00932534u);
            wr32(s + N_ESP, csp);
            __remill_function_call(s, 0x00838CD0u, g);
            memcpy(pan, g + out_va, 32u);
            pan_ent *pe = &pan_cache[pan_rr++ & 3u];
            pe->ang = ang; pe->dist = dist; pe->cfg0 = cfg0; pe->cfg24 = cfg24; pe->valid = 1u;
            memcpy(pe->pan, pan, 32u);
            nat838db0_pan_miss++;
        }
    }
    /* 0x844370 x 8 -> 0x83E970 */
    {
        const int p24 = (rd16(s + N_CW) & 0x0300u) == 0u;
        const float pw = ldf(g + esi + 0x364u);
        if (p24) {
            for (unsigned k = 0; k < 8u; k++)
                stf(g + p + 0x4Cu + 4u * k, pan[k] * pw + ldf(g + esi + 0xB0u + 4u * k));
        } else {
            const double dpw = (double)pw;
            for (unsigned k = 0; k < 8u; k++)
                stf(g + p + 0x4Cu + 4u * k, (float)((double)pan[k] * dpw + (double)ldf(g + esi + 0xB0u + 4u * k)));
        }
    }
    /* 0x844390 x 64 -> 0x83E990: 8x8 float matrix */
    memcpy(g + p + 0x6Cu, g + esi + 0xF0u, 256u);
    /* 0x8443B0 x 2, 0x844350, 0x8443F0 */
    wr32(g + p + 0x16Cu, rd32(g + esi + 0x2F8u));
    wr32(g + p + 0x170u, rd32(g + esi + 0x2FCu));
    wr32(g + p + 0x30u, rd32(g + esi + 0x74u));
    wr32(g + p + 0x38u, rd32(g + esi + 0x7Cu));
    {
        const uint32_t val = rd32(g + esi + 0xA8u) + rd32(g + esi + 0x98u);
        wr32(g + p + 0x194u, val);
        wr32(g + sr + 0x3Cu, val);
    }
    /* 0x8444C0 -> 0x83EDF0 when [edi+0x20] in 1..4 */
    {
        const uint32_t s20 = rd32(g + edi + 0x20u);
        if (s20 >= 1u && s20 <= 4u) wr32(g + st + 4u, rd32(g + st + 4u) | 0x20u);
    }
    /* string copy to [edi+0x48] */
    if (!strp) g[edi + 0x48u] = 0u;
    else memcpy(g + edi + 0x48u, g + strp, slen + 1u);
    /* 0x844740 */
    {
        const uint32_t a = rd32(g + v + 0x28u);
        if (a) wr32(g + a + 0x38u, (uint32_t)g[esi + 0x360u]);
    }
    nat838db0_fast++;
    return 1;
}

/* Native 0x83B820 (CriAuVoiceList::SetParam): replaces the O(N_voices) translated x86 double linked-list scan
 * (which called translated 0x830180 + 0x830170 + 0x8396C0 per voice on Core 1 for every K_SET / K_SYN job).
 * Exact 1:1 translation of 0x83B820..0x83B8DA; only calls guest vfuncs on matching voice(s). */
static uint32_t nat83b820_calls, nat83b820_nodes, nat83b820_hits;
static void *native_83b820(void *state, void *memory) {
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t edi = rd32(s + N_ECX), E = rd32(s + N_ESP);
    const uint32_t ebp = rd32(g + E + 4u), arg_id = rd32(g + E + 8u);
    if (__builtin_expect(!edi || !ebp, 0)) return tsx_83b820(state, 0x0083B820u, memory);
    const uint32_t ebx = rd32(g + ebp + 0x394u);
    if (__builtin_expect(!ebx, 0)) return tsx_83b820(state, 0x0083B820u, memory);
    nat83b820_calls++;
    const uint32_t sp = E - 0x20u;
    uint32_t node = rd32(g + edi + 4u);
    while (node != 0u) {
        const uint32_t esi = node - 4u;
        if (!esi) break;
        nat83b820_nodes++;
        const uint32_t id0 = rd32(g + ebx + 0x780u), id1 = rd32(g + ebx + 0x784u);
        if ((id0 == 0xFFFFFFFFu || rd32(g + esi + 0x24u) == id0) &&
            (id1 == 0xFFFFFFFFu || rd32(g + esi + 0x28u) == id1) &&
            (arg_id == 0xFFFFFFFFu || rd32(g + esi + 0x2Cu) == arg_id)) {
            nat83b820_hits++;
            {
                const uint32_t lk = rd32(g + rd32(g + edi) + 0x3Cu);
                const uint32_t fn = rd32(g + rd32(g + lk) + 0x0Cu);
                wr32(g + sp, 0x0083B86Cu); wr32(s + N_ECX, lk); wr32(s + N_ESP, sp);
                __remill_function_call(s, fn, g);
            }
            {
                const uint32_t fn = rd32(g + rd32(g + esi) + 0x04u);
                if (__builtin_expect(fn != 0x00838DB0u || !native_838db0(s, g, esi, ebp, sp), 0)) {
                    wr32(g + sp + 4u, ebp); wr32(g + sp, 0x0083B876u); wr32(s + N_ECX, esi); wr32(s + N_ESP, sp);
                    __remill_function_call(s, fn, g);
                }
            }
            {
                const uint32_t lk = rd32(g + rd32(g + edi) + 0x3Cu);
                const uint32_t fn = rd32(g + rd32(g + lk) + 0x10u);
                wr32(g + sp, 0x0083B882u); wr32(s + N_ECX, lk); wr32(s + N_ESP, sp);
                __remill_function_call(s, fn, g);
            }
        }
        node = rd32(g + esi + 8u);
    }
    node = rd32(g + edi + 0x10u);
    while (node != 0u) {
        const uint32_t esi = node - 4u;
        if (!esi) break;
        nat83b820_nodes++;
        const uint32_t id0 = rd32(g + ebx + 0x780u), id1 = rd32(g + ebx + 0x784u);
        if ((id0 == 0xFFFFFFFFu || rd32(g + esi + 0x24u) == id0) &&
            (id1 == 0xFFFFFFFFu || rd32(g + esi + 0x28u) == id1) &&
            (arg_id == 0xFFFFFFFFu || rd32(g + esi + 0x2Cu) == arg_id)) {
            nat83b820_hits++;
            const uint32_t fn = rd32(g + rd32(g + esi) + 0x08u);
            wr32(g + sp + 4u, ebp); wr32(g + sp, 0x0083B8CAu); wr32(s + N_ECX, esi); wr32(s + N_ESP, sp);
            __remill_function_call(s, fn, g);
        }
        node = rd32(g + esi + 8u);
    }
    wr32(s + N_EAX, 0u); wr32(s + N_ESP, E + 12u);
    return memory;
}

/* ------------------------------------------------------------------------------------------------ POST */
void *sub_83b820(void *state, uint32_t pc, void *memory) {   /* thiscall (param*, id), ret 8; return unused */
    (void)pc;
    if (!on(state)) return native_83b820(state, memory);
    u8 *s = (u8 *)state, *g = (u8 *)memory; const uint32_t E = rd32(s + N_ESP);
    if (post_kind(s, g, K_SET, rd32(g + E + 4), rd32(g + E + 8)) == 0) return ret_n(s, memory, 0, 8);
    flush_all(); return native_83b820(state, memory);
}
void *sub_83c190(void *state, uint32_t pc, void *memory) {   /* thiscall (param*, id), ret 8; return unused */
    if (!on(state)) { SYN_BAD_CALL(); return tsx_83c190(state, pc, memory); }
    u8 *s = (u8 *)state, *g = (u8 *)memory; const uint32_t E = rd32(s + N_ESP);
    if (post_kind(s, g, K_STOPP, rd32(g + E + 4), rd32(g + E + 8)) == 0) return ret_n(s, memory, 0, 8);
    flush_all(); return tsx_83c190(state, pc, memory);
}
void *sub_83c2b0(void *state, uint32_t pc, void *memory) {   /* thiscall (id), ret 4; return unused */
    if (!on(state)) return tsx_83c2b0(state, pc, memory);
    u8 *s = (u8 *)state, *g = (u8 *)memory; const uint32_t E = rd32(s + N_ESP);
    if (post_kind(s, g, K_STOPI, 0, rd32(g + E + 4)) == 0) return ret_n(s, memory, 0, 4);
    flush_all(); return tsx_83c2b0(state, pc, memory);
}

/* ------------------------------------------------------------------------------------------------ POST_WAIT */
void *sub_8355b0(void *state, uint32_t pc, void *memory) {   /* thiscall (out*), ret 4; *out = 0 */
    if (!on(state)) { void *r = tsx_8355b0(state, pc, memory); A2T_SERVER_DONE(); return r; }
    u8 *s = (u8 *)state, *g = (u8 *)memory; const uint32_t E = rd32(s + N_ESP);
    if (ensure_registered() >= 0 && sa2v_aud2_active()) {
        sa2v_aud2_cmd c; memset(&c, 0, sizeof c);
        c.fn = SA2V_AUD2_OP_NATIVE; c.ecx = rd32(s + N_ECX);
        c.args[0] = (uint32_t)replay_id; c.args[1] = K_SRV; c.args[3] = rd32(g + E + 4); c.args[4] = rd16(s + N_CW);
        uint32_t r;
        if (sa2v_audio_async_server) {
            c.args[1] = K_SRVA;
            const uint32_t outp = rd32(g + E + 4);
            if (sa2v_aud2_post(&c) == 0) { SS.posted++; if (outp) wr32(g + outp, 0); return ret_n(s, memory, __atomic_load_n(&srv_last_eax, __ATOMIC_RELAXED), 4); }
        } else if (sa2v_aud2_post_wait_r(&c, &r) == 0) { SS.waited++; status_dirty_all = 0; memset(status_dirty_pseq, 0, sizeof status_dirty_pseq); return ret_n(s, memory, r, 4); }
    }
    flush_all(); { void *r = tsx_8355b0(state, pc, memory); A2T_SERVER_DONE(); return r; }
}

/* ------------------------------------------------------------------------------------------------ FLUSH */
#define FLUSH_SHIM(x, e) void *sub_##x(void *state, uint32_t pc, void *memory) { \
    if (on(state)) { NS.calls[e]++; NS.flushes[e] += flush_all_count(); } \
    return tsx_##x(state, pc, memory); }
/* Classification of the FLUSH class (Helper 7, from the disassembly; RESULT.md table):
 *   0x83CA30 / 0x83C880 stop-and-wait and 0x831180 player wait: they poll (Sleep(1) / a server loop) until a render or the
 *     voice-manager server has progressed: they cannot run inside the drain (which holds A+B) and main needs their
 *     completion: stay FLUSH + original.
 *   0x83BF00 destroy-all (teardown) and 0x83CCC0 (cue-sheet release: walks the global list 0x1932E04 and destroys
 *     [entry+30h] objects): rare, free objects the render may use: stay FLUSH + original.
 *   0x83CC00 create, 0x83BFA0 / 0x83C0C0 stop4, 0x83B9E0 flag: below (audio_noflush bits 2 and 4). */
FLUSH_SHIM(83ca30, E_SWID) FLUSH_SHIM(83c880, E_SWPL) FLUSH_SHIM(831180, E_PWAIT) FLUSH_SHIM(83bf00, E_DALL) FLUSH_SHIM(83ccc0, E_CUE)

/* create (thiscall (param*, id), ret 8; EAX = 1 created / 0 not, used at once by 0x846B40 / 0x846BF0). NF_CREATE: replay
 * the whole original on the audio thread while main waits (post_wait). Main then sees every effect (voice lists,
 * status, counters, [player+778h], heap) exactly as after the original call, and the replay runs in ring order after
 * every earlier command, between renders, under A+B, with main's CW. Saved: the second wait (the original takes A+B
 * right after the flush, i.e. usually behind the render that the audio thread starts after its drain). Not allowed
 * when the list is in steal-and-wait mode ([list+20h] == 1, 0x83C799): that path polls with Sleep(1) for the
 * voice-manager server, which cannot take A+B while the drain holds them. */
void *sub_83cc00(void *state, uint32_t pc, void *memory) {
    if (!on(state)) { SYN_BAD_CALL(); return tsx_83cc00(state, pc, memory); }
    u8 *s = (u8 *)state, *g = (u8 *)memory; const uint32_t E = rd32(s + N_ESP), vl = rd32(s + N_ECX);
    NS.calls[E_CRE]++;
    if ((sa2v_audio_noflush & (NF_CREATE | NF_CRE_ASYNC)) && ensure_registered() >= 0 && sa2v_aud2_active()) {
        const uint32_t mode = rd32(g + vl + 0x20u);
        NS.steal_vals |= 1u << (mode < 31u ? mode : 31u);
        if (mode == 1u) NS.cre_steal++;
        else {
            if (sa2v_audio_cre_async || (sa2v_audio_noflush & NF_CRE_ASYNC)) {
                const uint32_t par = rd32(g + E + 4u), id = rd32(g + E + 8u);
                const uint32_t pl  = par ? rd32(g + par + 0x394u) : 0u;
                int syn_ok = 1;
#ifdef SA2V_CRIPOST
                const uint32_t syn = par ? rd32(g + par + 0x38Cu) : 0u;
                if (syn) syn_ok = syn_cre_prep(state, syn);
#endif
                const uint32_t slot = pay_next;
                if (par && syn_ok && !(pay_seq[slot] && pay_seq[slot] > sa2v_aud2_done_seq())) {
                    sa2v_aud2_cmd c; memset(&c, 0, sizeof c);
                    c.fn = SA2V_AUD2_OP_NATIVE; c.ecx = vl;
                    c.args[0] = (uint32_t)replay_id; c.args[1] = K_CREA;
                    c.args[2] = slot; c.args[3] = id; c.args[4] = rd16(s + N_CW);
                    if (pl) {
                        c.args[5] = rd32(g + pl + 0x780u);
                        c.args[6] = rd32(g + pl + 0x784u);
                        c.args[7] = rd32(g + pl + 0x788u);
                    }
                    memcpy(pay[slot], g + par, PAY_BYTES);
                    if (sa2v_aud2_post(&c) == 0) {
                        const uint32_t seq = sa2v_aud2_last_seq();
                        pay_seq[slot] = seq; pay_next = (slot + 1u) % NPAY;
                        status_mark_dirty(pl, seq);
#ifdef SA2V_CRIPOST
                        if (syn) syn_cre_note(syn, seq);
#endif
                        SS.posted++;
                        sa2v_aud2_wake_audio();
                        return ret_n(s, memory, 1u, 8);
                    }
                }
            }
            sa2v_aud2_cmd c; memset(&c, 0, sizeof c);
            c.fn = SA2V_AUD2_OP_NATIVE; c.ecx = vl;
            c.args[0] = (uint32_t)replay_id; c.args[1] = K_CRE; c.args[2] = rd32(g + E + 4); c.args[3] = rd32(g + E + 8);
            c.args[4] = rd16(s + N_CW);
            uint32_t r; const uint64_t t0 = sa2v_plat_mono_us();
            const int ok = sa2v_aud2_post_wait_r(&c, &r);
            const uint32_t us = (uint32_t)(sa2v_plat_mono_us() - t0);
            NS.cre_us += us; if (us > NS.cre_max_us) NS.cre_max_us = us;
            if (ok == 0) { NS.cre_wait++; return ret_n(s, memory, r, 8); }
            NS.cre_fail++;
        }
    }
    const uint64_t t0 = sa2v_plat_mono_us();
    NS.flushes[E_CRE] += flush_all_count();
    void *ret = tsx_83cc00(state, pc, memory);     /* flush + original (its lock wait included in the time) */
    const uint32_t us = (uint32_t)(sa2v_plat_mono_us() - t0);
    NS.cre_us += us; if (us > NS.cre_max_us) NS.cre_max_us = us;
    return ret;
}
/* stop4 by player (thiscall (param*, id), ret 8: reads only [param+394h], then player [+780h]/[+784h]); stop4 by id
 * (thiscall (mode, id), ret 8); flag by ids (thiscall (id0, id1, id2, flag), ret 10h). They change only VL / W / LL
 * state (0x839590: cw bit 4, status 4 -> counter +7A4h, [player+778h] recomputed; 0x839610 / 0x839640: W flag, no
 * status), like the posted stops, and no caller uses EAX except possibly through 0x8452D0's return (vtable slot;
 * HYPOTHESIS unused, the posted version returns 0, which is also what the original returns when the pending list is
 * empty). NF_POST4: posted; the stop4s mark the status dirty. */
void *sub_83bfa0(void *state, uint32_t pc, void *memory) {
    if (!on(state)) return tsx_83bfa0(state, pc, memory);
    u8 *s = (u8 *)state, *g = (u8 *)memory; const uint32_t E = rd32(s + N_ESP);
    NS.calls[E_S4P]++;
    if ((sa2v_audio_noflush & (NF_POST4 | NF_STATUS)) == (NF_POST4 | NF_STATUS)) {   /* see NF_POST4 */
        sa2v_aud2_cmd c; memset(&c, 0, sizeof c);
        const uint32_t pl = rd32(g + rd32(g + E + 4) + 0x394u);
        c.args[5] = pl; c.args[3] = rd32(g + E + 8);
        if (pl) { c.args[6] = rd32(g + pl + 0x780u); c.args[7] = rd32(g + pl + 0x784u); }
        if (post_nf(s, K_S4P, &c, 1) == 0) return ret_n(s, memory, 0, 8);
    }
    NS.flushes[E_S4P] += flush_all_count(); return tsx_83bfa0(state, pc, memory);
}
void *sub_83c0c0(void *state, uint32_t pc, void *memory) {
    if (!on(state)) return tsx_83c0c0(state, pc, memory);
    u8 *s = (u8 *)state, *g = (u8 *)memory; const uint32_t E = rd32(s + N_ESP);
    NS.calls[E_S4I]++;
    if ((sa2v_audio_noflush & (NF_POST4 | NF_STATUS)) == (NF_POST4 | NF_STATUS)) {   /* see NF_POST4 */
        sa2v_aud2_cmd c; memset(&c, 0, sizeof c);
        c.args[2] = rd32(g + E + 4); c.args[3] = rd32(g + E + 8);
        if (post_nf(s, K_S4I, &c, 1) == 0) return ret_n(s, memory, 0, 8);
    }
    NS.flushes[E_S4I] += flush_all_count(); return tsx_83c0c0(state, pc, memory);
}
void *sub_83b9e0(void *state, uint32_t pc, void *memory) {
    if (!on(state)) return tsx_83b9e0(state, pc, memory);
    u8 *s = (u8 *)state, *g = (u8 *)memory; const uint32_t E = rd32(s + N_ESP);
    NS.calls[E_FLAG]++;
    if (sa2v_audio_noflush & NF_POST4) {
        sa2v_aud2_cmd c; memset(&c, 0, sizeof c);
        c.args[2] = rd32(g + E + 4); c.args[3] = rd32(g + E + 8); c.args[5] = rd32(g + E + 12); c.args[6] = rd32(g + E + 16);
        if (post_nf(s, K_FLAG, &c, 0) == 0) return ret_n(s, memory, 0, 16);
    }
    NS.flushes[E_FLAG] += flush_all_count(); return tsx_83b9e0(state, pc, memory);
}

/* ------------------------------------------------------------------------------------------------ READ */
#define READ_SHIM(x) void *sub_##x(void *state, uint32_t pc, void *memory) { \
    if (on(state) && sa2v_aud2_pending() != 0) { SS.read_flush++; flush_all(); } return tsx_##x(state, pc, memory); }
void *sub_83b8e0(void *state, uint32_t pc, void *memory) {   /* READ_SHIM + the cri_post bad-call count (path 1 of 0x846BF0) */
    if (on(state)) { if (sa2v_aud2_pending() != 0) { SS.read_flush++; flush_all(); } } else SYN_BAD_CALL();
    return tsx_83b8e0(state, pc, memory); }
READ_SHIM(83bc50) READ_SHIM(83bc80) READ_SHIM(83bcc0) READ_SHIM(83bd40) READ_SHIM(83bdc0)
READ_SHIM(83bec0)

/* ------------------------------------------------------------------------------------------------ STATUS */
/* NF_STATUS: with a posted stop still pending, the reader skips the flush when the player's current [+778h] is in the
 * reader's stop-invariant set (ST_A / ST_B / ST_C above; the replayed stop verifies it: vf_unsafe). Main then reads the
 * same value it would read with no stop pending: the async-server window (<= one block stale, docs/AUDIO_REDESIGN.md
 * Stage 1b) and nothing new. [+778h] is written by the audio thread meanwhile: an aligned 32-bit load sees the value
 * before or after a replay, both inside the set. */
static inline int status_ok(const void *state, const void *memory, uint32_t set) {
    if (set == ST_ALL) return 1;
    const uint32_t pl = rd32((const u8 *)state + N_ECX);
    const uint32_t v = __atomic_load_n((const uint32_t *)((const u8 *)memory + pl + 0x778u), __ATOMIC_RELAXED);
    return v < 5u && ((set >> v) & 1u);
}
#define STATUS_SHIM(x, set) void *sub_##x(void *state, uint32_t pc, void *memory) { \
    if (on(state) && status_is_dirty(rd32((const u8 *)state + N_ECX))) { \
        NS.st_reads++; \
        if ((sa2v_audio_noflush & NF_STATUS) && status_ok(state, memory, set)) NS.st_skip++; \
        else { SS.status_flush++; flush_all(); } } \
    return tsx_##x(state, pc, memory); }
STATUS_SHIM(82f6c0, ST_A) STATUS_SHIM(82f7d0, ST_B) STATUS_SHIM(82ff50, ST_ALL) STATUS_SHIM(82ff80, ST_C)
STATUS_SHIM(830260, ST_C) STATUS_SHIM(8302c0, ST_C) STATUS_SHIM(830350, ST_C)

/* one AUD2NF line every 256 server replays (audio thread; host: env SA2V_AUD2_LOG=1 to stderr; Vita: the lead's
 * sa2v_aud2_log_sink). Main-side counters are read approximately (diagnostics only). */
extern void (*sa2v_aud2_log_sink)(const char *);
/* AUD2SND diagnostic (tester audio bug 2026-11-17: after a costume swap in Chao World every 0x1nnn sound played a wrong cue because SoundInfo +0x844
 * held the stage's id list instead of the garden's). SoundInfo = [0x1A55874]: +0x840..+0x85C = the id -> {bank, cue} lists (0x8xxx, 0x1xxx, character,
 * ...), +8 = the last-played group. Checked every 16th server pass (~0.7 s): logged at once when any list pointer changed, else every 256th pass
 * (~11 s, the AUD2NF cadence). list1_ok is 0 when the level is Chao World (90) and +0x844 is not the garden's 0x8A67C8 (or, in a stage, not 0x8ACA38):
 * a BAD line is the bug. Read on the audio thread without a lock (benign: the lists are word writes). */
static void snd_lists_log(const u8 *g) {
    static uint32_t n, last[9]; static int have;
    n++;
    if ((n & 15u) != 0) return;
    const uint32_t si = rd32(g + 0x01A55874u);
    if (si < 0x00400000u || si >= 0x08000000u - 0x870u) return;
    uint32_t cur[9]; for (uint32_t i = 0; i < 8; i++) cur[i] = rd32(g + si + 0x840u + 4u * i); cur[8] = rd32(g + si + 8u);
    const int changed = !have || memcmp(cur, last, sizeof cur) != 0;
    if (!changed && (n & 255u) != 0) return;
    have = 1; memcpy(last, cur, sizeof cur);
    const int lvl = (int16_t)rd16(g + 0x01934B70u);
    const int ok = lvl == 90 ? (cur[1] == 0x008A67C8u) : (cur[1] == 0x008ACA38u || cur[1] == 0);   /* 0 = reset / menu */
#if !defined(__arm__)
    static int init, en;
    if (!init) { init = 1; const char *e = getenv("SA2V_AUD2_LOG"); en = e && *e == '1'; }
#else
    const int en = sa2v_aud2_log_sink != 0;
#endif
    if (!en) return;
    char line[300];
    snprintf(line, sizeof line, "AUD2SND %s soundinfo %08x level %d | lists 840 %08x 844 %08x 848 %08x 84C %08x 850 %08x 854 %08x 858 %08x 85C %08x | +8 %08x | list1_ok %d%s",
        changed ? "CHANGE" : "periodic", (unsigned)si, lvl, (unsigned)cur[0], (unsigned)cur[1], (unsigned)cur[2], (unsigned)cur[3], (unsigned)cur[4], (unsigned)cur[5],
        (unsigned)cur[6], (unsigned)cur[7], (unsigned)cur[8], ok, ok ? "" : " BAD (0x1nnn sounds resolve through the wrong bank)");
#if !defined(__arm__)
    fprintf(stderr, "%s\n", line);
#else
    sa2v_aud2_log_sink(line);
#endif
}

static void nf_log(void) {
    static uint32_t n;
    if ((++n & 255u) != 0) return;
#if !defined(__arm__)
    static int init, en;
    if (!init) { init = 1; const char *e = getenv("SA2V_AUD2_LOG"); en = e && *e == '1'; }
#else
    const int en = sa2v_aud2_log_sink != 0;
#endif
    if (!en) return;
    char line[400]; int k = snprintf(line, sizeof line, "AUD2NF bits %d | calls/flushes cre %u/%u swid %u/%u swpl %u/%u pwait %u/%u s4p %u/%u s4i %u/%u flag %u/%u dall %u/%u cue %u/%u"
        " | cre_wait %u steal %u fail %u modes 0x%x cre_time %u us max %u (exec on audio thread %u us in %u, max %u; mid-block drains %u) posted4 %u | status reads %u skip %u | verify stops %u players %u unsafe %u",
        sa2v_audio_noflush, NS.calls[0], NS.flushes[0], NS.calls[1], NS.flushes[1], NS.calls[2], NS.flushes[2], NS.calls[3], NS.flushes[3],
        NS.calls[4], NS.flushes[4], NS.calls[5], NS.flushes[5], NS.calls[6], NS.flushes[6], NS.calls[7], NS.flushes[7], NS.calls[8], NS.flushes[8],
        NS.cre_wait, NS.cre_steal, NS.cre_fail, NS.steal_vals, NS.cre_us, NS.cre_max_us, cre_exec_us, cre_exec_n, cre_exec_max, sa2v_snd_mid_drains, NS.posted4, NS.st_reads, NS.st_skip, NS.vf_stops, NS.vf_players, NS.vf_unsafe);
    if (k > 0 && (unsigned)k < sizeof line) {   /* the non-zero 778h transitions pre>post */
        for (int a = 0; a < 6; a++) for (int b = 0; b < 6; b++)
            if (NS.vf_trans[a][b] && (unsigned)k + 16u < sizeof line) k += snprintf(line + k, sizeof line - (unsigned)k, " %d>%d:%u", a, b, NS.vf_trans[a][b]);
    }
#if !defined(__arm__)
    fprintf(stderr, "%s\n", line);
#else
    sa2v_aud2_log_sink(line);
#endif
}

#ifdef SA2V_CRIPOST
/* ============================================================================ cri_post (core-0 step 4.6, 2026-12-12)
 * Design + census: docs/CRI_SYNTH_POST_20261212.md (s.4). The CriAuSynth per-voice job 0x846BF0 (vfunc +8 of vtable 0x8996FC,
 * thiscall (arg*), ret 4, EAX always 0 and unused by its only caller 0x82F6E0) runs on the audio thread instead of main.
 * Key: run.cfg cri_post= (host env SA2V_CRI_POST), default 0 = today's path. Needs audio_native >= 2 (else inline).
 *   bit 1  post the job (K_SYN): main copies the 0x3B0-byte arg block by value into a payload slot, posts, returns EAX 0.
 *          Eligible iff [this] == 0x8996FC, the predicted [this+0xD4] after Sync != 1 (= path 0 of 0x846BF0: 0x830190 +
 *          0x83B820 only; 4,954 / 4,954 + 2,804 / 2,804 host), the AISAC slot array [[this+0x774]+8] has no live entry
 *          among [+0xC] (<= 256), a payload slot is free and the post succeeds; else the original runs inline (counted by reason).
 *   bit 2  verify (cri_post=3 or 2): the original still runs inline (game semantics unchanged) AND a shadow K_SYNV runs Sync
 *          0x845250 only on a scratch copy of the object (taken before the inline job) on the audio stack; at the next
 *          fence main compares scratch [0x28,0x75C) with the object its inline job produced (NaN-only differences tolerated).
 * Fences (main): (a) the sound manager 0x77EE90 entry waits until every job posted in the previous manager call ran (the
 * census model: no main access to job fields between a job and the next manager entry); (b) a new job on an object whose
 * job is still pending waits for it first; (c) the deleting destructor 0x846DC0 (writes the base vtable) and the CRI free
 * 0x85224F(ptr, size) wait for a pending job on any object in the freed range; (d) every existing FLUSH shim drains all.
 * All fences work from the pending table, not from the key: switching cri_post live (ab_live) needs no extra drain.
 * Replay (audio thread, under A+B, main's x87 CW): tsx_846bf0 with ECX = this and the arg copy on the audio stack; its
 * 0x83B820 runs straight through (on() is 0 there), exactly what K_SET replays today. CRIPOST line every CP_LOG_EVERY
 * manager calls and at exit (sa2v_cripost_report). */
int sa2v_cri_post;
/* cri_kick (12-13, Jast 06:20 OK "fix the audio wait"; run.cfg / ab_live cri_kick=, default 0). LC: main waited ~0.8 ms/frame at
 * fence (a) because a posted job sat in the ring until the audio thread's next 10 ms cycle or main's own wait. bit 1: wake the
 * audio thread after each posted job (sa2v_aud2_wake_audio: a sem post only when it sleeps). bit 2: the audio loop also drains
 * between two blocks of a refill burst when commands are pending (today only when main already waits; sa2v_native_snd.c).
 * The job code, its order in the ring and every fence are unchanged: only WHEN the audio thread picks the jobs up moves. */
int sa2v_cri_kick;
static int cp_kicked;   /* main: a wake was sent since the last fence (bit 4) */
TSX(846bf0) TSX(77ee90) TSX(85224f) TSX(846dc0)
gfn sub_845250;
#if !defined(__arm__)
__attribute__((constructor)) static void cp_env(void) { const char *e = getenv("SA2V_CRI_POST"); if (e) sa2v_cri_post = atoi(e); }
#  define CP_LOG_EVERY 300u
#else
#  define CP_LOG_EVERY 3600u
#endif
#define SYN_VT     0x008996FCu
#define SYN_OBJ    0x7C0u
#define SYN_CMP_LO 0x28u
#define SYN_CMPB   (0x75Cu - SYN_CMP_LO)
#define SYN_T      128u
#define NVER       64u
#define VIN_B      (PAY_BYTES + SYN_OBJ)
enum { CP_POST = 1, CP_VERIFY = 2 };
enum { IR_NOAUD, IR_VT, IR_D4, IR_AISAC, IR_TABLE, IR_SLOT, IR_FAIL, IR_N };
enum { W_MGR, W_PEND, W_DTOR, W_FREE, W_N };
static struct {   /* main writes */
    uint32_t jobs, posted, inline_n, inl[IR_N];
    uint32_t vposted, vskip_full, vskip_self, self_off, verified, vmism, vmism_dw, vfirst_off, veax_nz, voffs[8], nvoffs;
    uint32_t waits[W_N], wait_max[W_N], fences, wait_fail, mgr;
    uint64_t wait_us[W_N];
} CP;
static uint32_t cp_vl_diff, cp_player_diff, cp_path_bad, cp_aisac_late;   /* audio thread writes */
static uint32_t syn_this[SYN_T], syn_seq[SYN_T], syn_n, syn_max_seq;      /* main only: objects with a job posted since the last fence */
static u8 *ver_in, *ver_out; static int ver_alloc;                        /* verify slots (malloc on first use) */
static const void *syn_main;                                              /* main's register file (set by the job shim, main only) */
static uint32_t cp_free_other;                                            /* a non-main guest thread freed a pending object (racy count) */
static uint32_t ver_this[NVER], ver_seq[NVER], ver_eax[NVER], ver_n;      /* ver_this 0 = checked; ver_eax: audio writes */

#define SYN_HT 256u
static int16_t syn_ht[SYN_HT];   /* open-addressed hash table: 0 = empty, idx+1 = index into syn_this[] */
static inline unsigned syn_hash(uint32_t th) { return ((th >> 4) * 2654435761u) >> 24; }
static int syn_find(uint32_t th) {
    if (!syn_n) return -1;
    unsigned h = syn_hash(th);
    for (unsigned k = 0; k < SYN_HT; k++) {
        const int16_t e = syn_ht[h];
        if (!e) return -1;
        if (syn_this[e - 1] == th) return (int)(e - 1);
        h = (h + 1u) & (SYN_HT - 1u);
    }
    return -1;
}
static void syn_add(uint32_t th, uint32_t seq) {
    unsigned h = syn_hash(th);
    for (unsigned k = 0; k < SYN_HT; k++) {
        const int16_t e = syn_ht[h];
        if (!e) {
            syn_this[syn_n] = th; syn_seq[syn_n] = seq;
            syn_ht[h] = (int16_t)(syn_n + 1u);
            syn_n++;
            syn_max_seq = seq;
            return;
        }
        if (syn_this[e - 1] == th) { syn_seq[e - 1] = seq; syn_max_seq = seq; return; }
        h = (h + 1u) & (SYN_HT - 1u);
    }
}
static void syn_wait(uint32_t seq, int w) {   /* main: until the command with this seq ran */
    if (sa2v_aud2_done_seq() >= seq) return;
    const uint64_t t0 = sa2v_plat_mono_us();
    CP.waits[w]++;
    while (sa2v_aud2_done_seq() < seq) {
        if (!sa2v_aud2_active()) break;    /* shutdown drained everything */
        if (sa2v_aud2_flush() == 0) break;
        CP.wait_fail++;
    }
    const uint32_t us = (uint32_t)(sa2v_plat_mono_us() - t0);
    CP.wait_us[w] += us; if (us > CP.wait_max[w]) CP.wait_max[w] = us;
}
static int syn_cre_prep(const void *state, uint32_t syn) {
    syn_main = state;
    const int pi = syn_find(syn);
    if (pi >= 0) syn_wait(syn_seq[pi], W_PEND);
    return (pi >= 0 || syn_n < SYN_T);
}
static void syn_cre_note(uint32_t syn, uint32_t seq) { syn_add(syn, seq); }
static inline int nan32(uint32_t v) { return (v & 0x7F800000u) == 0x7F800000u && (v & 0x007FFFFFu); }
static void ver_check(const u8 *g, uint32_t i) {   /* main, after ver_seq[i] ran */
    const u8 *a = ver_out + i * SYN_CMPB, *b = g + ver_this[i] + SYN_CMP_LO;
    uint32_t bad = 0, first = 0;
    for (uint32_t o = 0; o < SYN_CMPB; o += 4) {
        const uint32_t x = rd32(a + o), y = rd32(b + o);
        if (x == y || (nan32(x) && nan32(y))) continue;
        if (!bad) first = o + SYN_CMP_LO;
        bad++;
        uint32_t k = 0; while (k < CP.nvoffs && CP.voffs[k] != o + SYN_CMP_LO) k++;
        if (k == CP.nvoffs && k < 8u) CP.voffs[CP.nvoffs++] = o + SYN_CMP_LO;
    }
    CP.verified++;
    if (bad) { CP.vmism++; CP.vmism_dw += bad; if (CP.vmism == 1u) CP.vfirst_off = first; }
    if (__atomic_load_n(&ver_eax[i], __ATOMIC_RELAXED)) CP.veax_nz++;
    ver_this[i] = 0;
}
static void ver_settle(const u8 *g, uint32_t lo, uint32_t hi, int w) {   /* check (and retire) the verify entries of objects in [lo, hi) */
    for (uint32_t i = 0; i < ver_n; i++)
        if (ver_this[i] && ver_this[i] - lo < hi - lo) { syn_wait(ver_seq[i], w); ver_check(g, i); }
}
static void syn_fence(const u8 *g, int w) {   /* main: every posted job (and shadow) ran; verify compares; table empty */
    if (syn_n) { syn_wait(syn_max_seq, w); memset(syn_ht, 0, sizeof syn_ht); }
    for (uint32_t i = 0; i < ver_n; i++) if (ver_this[i]) { syn_wait(ver_seq[i], w); ver_check(g, i); }
    syn_n = 0; ver_n = 0; CP.fences++; cp_kicked = 0;
}
static void cp_log(void);

/* Direct C entry from sa2v_stagenat.c 0x82F6E0 fast path: returns 1 if posted to Core 1, 0 = caller falls back to sub_846bf0 */
int sa2v_cripost_846bf0_direct(void *state, uint8_t *g, uint32_t th, uint32_t arg) {
    const int key = __atomic_load_n(&sa2v_cri_post, __ATOMIC_RELAXED);
    if (!(key & CP_POST) || (key & CP_VERIFY) || !on(state)) return 0;
    syn_main = state;
    const int pi = syn_find(th);
    if (pi >= 0) syn_wait(syn_seq[pi], W_PEND);
    if (ver_n) ver_settle(g, th, th + 1u, W_PEND);
    CP.jobs++;
    int why = -1;
    if (sa2v_audio_native < 2 || ensure_registered() < 0 || !sa2v_aud2_active()) why = IR_NOAUD;
    else if (rd32(g + th) != SYN_VT) why = IR_VT;
    else if (((rd32(g + th + 0x3C0u) & 4u) ? rd32(g + arg + 0xACu) : rd32(g + th + 0x484u)) == 1u) why = IR_D4;
    else {
        const uint32_t grp = rd32(g + th + 0x774u), sl = grp ? rd32(g + grp + 8u) : 0, n = grp ? rd32(g + grp + 0xCu) : 0;
        if (!grp || n > 256u || (n && !sl)) why = IR_AISAC;
        else for (uint32_t i = 0; i < n; i++) if (rd32(g + sl + 4u * i)) { why = IR_AISAC; break; }
    }
    if (why < 0 && pi < 0 && syn_n >= SYN_T) why = IR_TABLE;
    if (why >= 0) { CP.jobs--; return 0; }
    const uint32_t slot = pay_next;
    if (pay_seq[slot] && pay_seq[slot] > sa2v_aud2_done_seq()) { CP.jobs--; return 0; }
    sa2v_aud2_cmd c; memset(&c, 0, sizeof c);
    c.fn = SA2V_AUD2_OP_NATIVE; c.ecx = th; c.args[0] = (uint32_t)replay_id; c.args[4] = rd16((const u8 *)state + N_CW);
    memcpy(pay[slot], g + arg, PAY_BYTES);
    const uint32_t pl = rd32(pay[slot] + 0x394u);
    if (pl) { c.args[5] = rd32(g + pl + 0x77Cu); c.args[6] = rd32(g + pl + 0x780u); c.args[7] = rd32(g + pl + 0x784u); }
    c.args[1] = K_SYN; c.args[2] = slot;
    if (sa2v_aud2_post(&c) != 0) { CP.jobs--; return 0; }
    const uint32_t seq = sa2v_aud2_last_seq();
    pay_seq[slot] = seq; pay_next = (slot + 1u) % NPAY;
    syn_add(th, seq);
    CP.posted++;
    { const int kk = __atomic_load_n(&sa2v_cri_kick, __ATOMIC_RELAXED);
      if ((kk & 1) && (!(kk & 4) || !cp_kicked)) { cp_kicked = 1; sa2v_aud2_wake_audio(); } }
    return 1;
}
static void native_845650(u8 *g, uint32_t th);
static inline void *cp_inline_fast(u8 *s, u8 *g, void *memory, uint32_t E, uint32_t th, uint32_t arg, uint32_t pc) {
    const uint32_t pl = rd32(g + arg + 0x394u);
    const uint32_t d4_pred = (rd32(g + arg + 0x398u) & 4u) ? rd32(g + arg + 0xACu) : rd32(g + th + 0x484u);
    if (__builtin_expect(pl != 0u && d4_pred != 1u, 1)) {
        memcpy(g + th + 0x28u, g + arg, PAY_BYTES);
        native_845650(g, th);
        const uint32_t vl = rd32(g + pl + 0x77Cu), arg_id = rd32(g + th + 0x770u);
        const uint32_t sv_ecx = rd32(s + N_ECX);
        uint32_t e2 = E - 12u;
        wr32(g + e2 + 8u, arg_id); wr32(g + e2 + 4u, th + 0x28u); wr32(g + e2, 0x00846C90u);
        wr32(s + N_ECX, vl); wr32(s + N_ESP, e2);
        native_83b820(s, memory);
        wr32(s + N_ECX, sv_ecx); wr32(s + N_ESP, E);
        return ret_n(s, memory, 0, 4);
    }
    return tsx_846bf0(s, pc, memory);
}
/* the job (main): post, verify or inline */
void *sub_846bf0(void *state, uint32_t pc, void *memory) {
    const int key = __atomic_load_n(&sa2v_cri_post, __ATOMIC_RELAXED);
    if ((key == 0 && syn_n == 0 && ver_n == 0) || !on(state)) return tsx_846bf0(state, pc, memory);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP), th = rd32(s + N_ECX), arg = rd32(g + E + 4);
    syn_main = state;   /* 0x846BF0 runs on the game thread only (census: its one caller is the player update 0x82F6E0) */
    const int pi = syn_find(th);
    if (pi >= 0) syn_wait(syn_seq[pi], W_PEND);    /* this object's earlier job first (no-op when it already ran) */
    if (ver_n) ver_settle(g, th, th + 1u, W_PEND);
    if (key == 0) return tsx_846bf0(state, pc, memory);
    CP.jobs++;
    int why = -1;
    if (sa2v_audio_native < 2 || ensure_registered() < 0 || !sa2v_aud2_active()) why = IR_NOAUD;
    else if (rd32(g + th) != SYN_VT) why = IR_VT;
    else if (((rd32(g + th + 0x3C0u) & 4u) ? rd32(g + arg + 0xACu) : rd32(g + th + 0x484u)) == 1u) why = IR_D4;
    else {
        const uint32_t grp = rd32(g + th + 0x774u), sl = grp ? rd32(g + grp + 8u) : 0, n = grp ? rd32(g + grp + 0xCu) : 0;
        if (!grp || n > 256u || (n && !sl)) why = IR_AISAC;
        else for (uint32_t i = 0; i < n; i++) if (rd32(g + sl + 4u * i)) { why = IR_AISAC; break; }
    }
    if (why < 0 && pi < 0 && syn_n >= SYN_T) why = IR_TABLE;
    if (why >= 0) {
        CP.inline_n++; CP.inl[why]++;
        if (why == IR_TABLE && !(key & CP_VERIFY)) return cp_inline_fast(s, g, memory, E, th, arg, pc);
        return tsx_846bf0(state, pc, memory);
    }
    sa2v_aud2_cmd c; memset(&c, 0, sizeof c);
    c.fn = SA2V_AUD2_OP_NATIVE; c.ecx = th; c.args[0] = (uint32_t)replay_id; c.args[4] = rd16(s + N_CW);
    if (key & CP_VERIFY) {   /* shadow Sync on a copy; the game keeps the inline result */
        if (!ver_alloc) { ver_in = (u8 *)malloc(NVER * VIN_B); ver_out = (u8 *)malloc(NVER * SYN_CMPB); ver_alloc = ver_in && ver_out ? 1 : -1; }
        if (ver_alloc < 0 || ver_n >= NVER) { CP.vskip_full++; return tsx_846bf0(state, pc, memory); }
        u8 *vi = ver_in + ver_n * VIN_B;
        memcpy(vi, g + arg, PAY_BYTES); memcpy(vi + PAY_BYTES, g + th, SYN_OBJ);
        for (uint32_t o = 0; o < SYN_OBJ; o += 4) { const uint32_t v = rd32(vi + PAY_BYTES + o) - th;   /* self pointers (host: [this+0x3B4] = this): */
            if (v < SYN_OBJ) { CP.vskip_self++; if (!CP.self_off) CP.self_off = (o << 16) | v; break; } }       /* relocated in the shadow, counted */
        c.args[1] = K_SYNV; c.args[2] = ver_n;
        __atomic_store_n(&ver_eax[ver_n], 0u, __ATOMIC_RELAXED);
        if (sa2v_aud2_post(&c) != 0) { CP.inline_n++; CP.inl[IR_FAIL]++; return tsx_846bf0(state, pc, memory); }
        const uint32_t seq = sa2v_aud2_last_seq();
        ver_this[ver_n] = th; ver_seq[ver_n] = seq; ver_n++; syn_add(th, seq);
        CP.vposted++;
        return tsx_846bf0(state, pc, memory);
    }
    const uint32_t slot = pay_next;
    if (pay_seq[slot] && pay_seq[slot] > sa2v_aud2_done_seq()) { CP.inline_n++; CP.inl[IR_SLOT]++; return cp_inline_fast(s, g, memory, E, th, arg, pc); }
    memcpy(pay[slot], g + arg, PAY_BYTES);
    const uint32_t pl = rd32(pay[slot] + 0x394u);
    if (pl) { c.args[5] = rd32(g + pl + 0x77Cu); c.args[6] = rd32(g + pl + 0x780u); c.args[7] = rd32(g + pl + 0x784u); }
    c.args[1] = K_SYN; c.args[2] = slot;
    if (sa2v_aud2_post(&c) != 0) { CP.inline_n++; CP.inl[IR_FAIL]++; return cp_inline_fast(s, g, memory, E, th, arg, pc); }
    const uint32_t seq = sa2v_aud2_last_seq();
    pay_seq[slot] = seq; pay_next = (slot + 1u) % NPAY;
    syn_add(th, seq);
    CP.posted++;
    { const int kk = __atomic_load_n(&sa2v_cri_kick, __ATOMIC_RELAXED);   /* cri_kick bit 1: the audio thread runs the job now, not at the fence; + bit 4: only the first job after a fence wakes it */
      if ((kk & 1) && (!(kk & 4) || !cp_kicked)) { cp_kicked = 1; sa2v_aud2_wake_audio(); } }
    return ret_n(s, memory, 0, 4);
}
/* Native 0x845650 (CriAuSynth::SyncRamps + 0x839FC0): exact 1:1 translation of 0x845650..0x845C02.
 * Eliminates 236-dword translated rep movsd + ~300 x87 emulation ops per K_SYN job on Core 1. */
static uint32_t nat846bf0_fast;
static void native_845650(u8 *g, uint32_t th) {
    const uint32_t bp = th + 0x28u;
    { const float t = ldf(g + th + 0x3FCu); stf(g + bp + 0x20u, ldf(g + th + 0x3F8u) * ldf(g + bp + 0x24u) + ldf(g + bp + 0x20u)); stf(g + bp + 0x24u, ldf(g + bp + 0x24u) * t); }
    { const float t = ldf(g + th + 0x404u); stf(g + bp + 0x28u, ldf(g + th + 0x400u) * ldf(g + bp + 0x2Cu) + ldf(g + bp + 0x28u)); stf(g + bp + 0x2Cu, ldf(g + bp + 0x2Cu) * t); }
    {
        const float t = ldf(g + th + 0x40Cu);
        float v;
        if (g[th + 0x389u] != 0) {
            stf(g + bp + 0x35Cu, ldf(g + th + 0x408u) + ldf(g + bp + 0x35Cu));
            v = ldf(g + bp + 0x34u) * 0.0f;
        } else {
            v = ldf(g + th + 0x408u) * ldf(g + bp + 0x34u);
        }
        stf(g + bp + 0x30u, v + ldf(g + bp + 0x30u));
        stf(g + bp + 0x34u, ldf(g + bp + 0x34u) * t);
    }
    { uint32_t a = rd32(g + bp + 0x398u); if (!(a & 1u)) { memcpy(g + bp, g + th + 0x3D8u, 32); a |= 1u; wr32(g + bp + 0x398u, a); }
      if (!(a & 2u)) { memcpy(g + bp + 0x38u, g + th + 0x410u, 24); a |= 2u; wr32(g + bp + 0x398u, a); } }
    { const float t = ldf(g + th + 0xA0u); stf(g + bp + 0x74u, ldf(g + th + 0x44Cu) * ldf(g + bp + 0x78u) + ldf(g + bp + 0x74u)); stf(g + bp + 0x78u, t * ldf(g + bp + 0x78u)); }
    {
        const float tc = ldf(g + th + 0xA8u);
        const float tmp = (1.0f - ldf(g + th + 0x454u)) * ldf(g + bp + 0x80u);
        stf(g + bp + 0x7Cu, 1.0f - (tmp + (1.0f - ldf(g + bp + 0x7Cu))));
        stf(g + bp + 0x80u, tc * ldf(g + bp + 0x80u));
    }
    if (rd32(g + bp + 0x39Cu) == 0u) { wr32(g + bp + 0x90u, rd32(g + th + 0x468u)); wr32(g + bp + 0x39Cu, 1u); }
    { uint32_t a = rd32(g + bp + 0x3A4u);
      if (!(a & 1u)) { wr32(g + bp + 0x9Cu, rd32(g + th + 0x474u)); a |= 1u; wr32(g + bp + 0x3A4u, a); }
      if (!(a & 2u)) { g[bp + 0xA0u] = g[th + 0x478u]; a |= 2u; wr32(g + bp + 0x3A4u, a); } }
    { uint32_t a = rd32(g + bp + 0x398u); if (!(a & 4u)) { wr32(g + bp + 0xACu, rd32(g + th + 0x484u)); wr32(g + bp + 0x398u, a | 4u); } }
    /* 0x839FC0(bp, th + 0x488, th + 0x4A8) */
    for (unsigned i = 0; i < 8u; i++) {
        const float d = ldf(g + bp + 0xD0u + 4u * i);
        stf(g + bp + 0xB0u + 4u * i, d * ldf(g + th + 0x488u + 4u * i) + ldf(g + bp + 0xB0u + 4u * i));
        stf(g + bp + 0xD0u + 4u * i, d * ldf(g + th + 0x4A8u + 4u * i));
    }
    { uint32_t a = rd32(g + bp + 0x3A4u);
      if (!(a & 0x10u)) { wr32(g + bp + 0x2F0u, rd32(g + th + 0x6C8u)); a |= 0x10u; wr32(g + bp + 0x3A4u, a); }
      if (!(a & 0x20u)) { wr32(g + bp + 0x2F4u, rd32(g + th + 0x6CCu)); a |= 0x20u; wr32(g + bp + 0x3A4u, a); }
      if (!(a & 0x40u)) { wr32(g + bp + 0x338u, rd32(g + th + 0x710u)); a |= 0x40u; wr32(g + bp + 0x3A4u, a); } }
    for (unsigned i = 0; i < 8u; i++) {
        const float t = ldf(g + th + 0x6F0u + 4u * i);
        const float cur = ldf(g + bp + 0x318u + 4u * i);
        stf(g + bp + 0x2F8u + 4u * i, ldf(g + th + 0x6D0u + 4u * i) * cur + ldf(g + bp + 0x2F8u + 4u * i));
        stf(g + bp + 0x318u + 4u * i, cur * t);
        if (g[bp + 0x3A8u + i] == 0) { wr32(g + bp + 0x33Cu + 4u * i, rd32(g + th + 0x714u + 4u * i)); g[bp + 0x3A8u + i] = 1; }
    }
    { const float t = ldf(g + th + 0x748u); stf(g + bp + 0x36Cu, ldf(g + th + 0x744u) * ldf(g + bp + 0x370u) + ldf(g + bp + 0x36Cu)); stf(g + bp + 0x370u, ldf(g + bp + 0x370u) * t); }
    { const float t = ldf(g + th + 0x750u); stf(g + bp + 0x374u, ldf(g + th + 0x74Cu) * ldf(g + bp + 0x378u) + ldf(g + bp + 0x374u)); stf(g + bp + 0x378u, ldf(g + bp + 0x378u) * t); }
    { const float t = ldf(g + th + 0x740u); stf(g + bp + 0x364u, ldf(g + th + 0x73Cu) * ldf(g + bp + 0x368u) + ldf(g + bp + 0x364u)); stf(g + bp + 0x368u, ldf(g + bp + 0x368u) * t); }
    wr32(g + bp + 0x98u, rd32(g + bp + 0x98u) + rd32(g + th + 0x470u));
    wr32(g + bp + 0x94u, rd32(g + th + 0x46Cu));
    wr32(g + bp + 0x3A0u, 1u);
    wr32(g + th + 0xCCu, rd32(g + th + 0x47Cu));
    g[th + 0x3ACu] = g[th + 0x75Cu];
    wr32(g + th + 0x3B4u, th);
}

/* the replays (audio thread, under A+B; replay() restores the registers) */
static void syn_replay(u8 *s, u8 *g, void *memory, const sa2v_aud2_cmd *c, uint32_t base, uint32_t esp) {
    const uint32_t slot = c->args[2];
    if (c->args[1] == K_SYN) {
        const uint32_t th = c->ecx, pl = rd32(pay[slot] + 0x394u);
        if (pl && rd32(g + pl + 0x77Cu) != c->args[5]) __atomic_store_n(&cp_vl_diff, cp_vl_diff + 1u, __ATOMIC_RELAXED);
        if (pl && (rd32(g + pl + 0x780u) != c->args[6] || rd32(g + pl + 0x784u) != c->args[7])) __atomic_store_n(&cp_player_diff, cp_player_diff + 1u, __ATOMIC_RELAXED);
        int live;
        {   const uint32_t grp = rd32(g + th + 0x774u), sl = grp ? rd32(g + grp + 8u) : 0, n = grp ? rd32(g + grp + 0xCu) : 0;
            live = !grp || n > 256u || (n && !sl);
            for (uint32_t i = 0; !live && i < n; i++) live = rd32(g + sl + 4u * i) != 0;
            if (live) __atomic_store_n(&cp_aisac_late, cp_aisac_late + 1u, __ATOMIC_RELAXED); }
        const uint32_t vt = rd32(g + th);
        const uint32_t d4_pred = (rd32(pay[slot] + 0x398u) & 4u) ? rd32(pay[slot] + 0xACu) : rd32(g + th + 0x484u);
        if (__builtin_expect(!live && vt == SYN_VT && pl != 0u && d4_pred != 1u, 1)) {
            /* Pure native path-0 of 0x846BF0: memcpy(th+0x28, pay[slot], 0x3B0) -> native_845650 -> native_83b820 */
            nat846bf0_fast++;
            memcpy(g + th + 0x28u, pay[slot], PAY_BYTES);
            native_845650(g, th);
            const uint32_t vl = rd32(g + pl + 0x77Cu);
            const uint32_t arg_id = rd32(g + th + 0x770u);
            esp -= 12u;
            wr32(g + esp + 8u, arg_id); wr32(g + esp + 4u, th + 0x28u); wr32(g + esp, SA2V_AUD2_RET_PC);
            wr32(s + N_ECX, vl); wr32(s + N_ESP, esp); wr16(s + N_CW, (uint16_t)c->args[4]);
            syn_replaying = 1; native_83b820(s, memory); syn_replaying = 0;
            return;
        }
        memcpy(g + base, pay[slot], PAY_BYTES);
        esp -= 8; wr32(g + esp + 4, base); wr32(g + esp, SA2V_AUD2_RET_PC);
        wr32(s + N_ECX, th); wr32(s + N_ESP, esp); wr16(s + N_CW, (uint16_t)c->args[4]);
        syn_replaying = 1; tsx_846bf0(s, 0x00846BF0u, memory); syn_replaying = 0;
        if (rd32(g + th + 0xD4u) == 1u) __atomic_store_n(&cp_path_bad, cp_path_bad + 1u, __ATOMIC_RELAXED);   /* path 1 / 2 ran here */
    } else {   /* K_SYNV: Sync only, on a scratch object below the arg copy */
        const u8 *vi = ver_in + slot * VIN_B;
        const uint32_t objb = (base - SYN_OBJ) & ~0xFu;
        memcpy(g + base, vi, PAY_BYTES); memcpy(g + objb, vi + PAY_BYTES, SYN_OBJ);
        for (uint32_t o = 0; o < SYN_OBJ; o += 4) { const uint32_t v = rd32(g + objb + o) - c->ecx; if (v < SYN_OBJ) wr32(g + objb + o, objb + v); }   /* self pointers -> scratch */
        esp = objb - 8u; wr32(g + esp + 4, base); wr32(g + esp, SA2V_AUD2_RET_PC);
        wr32(s + N_ECX, objb); wr32(s + N_ESP, esp); wr16(s + N_CW, (uint16_t)c->args[4]);
        syn_replaying = 1; sub_845250(s, 0x00845250u, memory); syn_replaying = 0;
        __atomic_store_n(&ver_eax[slot], rd32(s + N_EAX), __ATOMIC_RELAXED);
        u8 *vo = ver_out + slot * SYN_CMPB;
        memcpy(vo, g + objb + SYN_CMP_LO, SYN_CMPB);
        for (uint32_t o = 0; o < SYN_CMPB; o += 4) { const uint32_t v = rd32(vo + o) - objb; if (v < SYN_OBJ) wr32(vo + o, c->ecx + v); }   /* scratch pointers -> this */
    }
}
/* fence (a): sound manager entry; cri_kick bit 8 wakes audio once at exit when jobs were posted this tick */
void *sub_77ee90(void *state, uint32_t pc, void *memory) {
    if ((syn_n || ver_n) && state == syn_main) syn_fence((const u8 *)memory, W_MGR);
    if (sa2v_cri_post && (++CP.mgr % CP_LOG_EVERY) == 0u) cp_log();
    void *r = tsx_77ee90(state, pc, memory);
    if (syn_n && state == syn_main && (__atomic_load_n(&sa2v_cri_kick, __ATOMIC_RELAXED) & 8))
        sa2v_aud2_wake_audio();
    return r;
}
/* fence (c): deleting destructor of the 0x8996FC class (thiscall (flags), ret 4; stores the base vtable, then 0x85224F(this, 0x7C0)) */
void *sub_846dc0(void *state, uint32_t pc, void *memory) {
    if ((syn_n || ver_n) && state == syn_main) {
        const uint32_t th = rd32((const u8 *)state + N_ECX); const int i = syn_find(th);
        if (i >= 0) syn_wait(syn_seq[i], W_DTOR);
        if (ver_n) ver_settle((const u8 *)memory, th, th + 1u, W_DTOR);
    }
    return tsx_846dc0(state, pc, memory);
}
/* fence (c): CRI free (cdecl (ptr, size)): a pending job on any object in [ptr, ptr+size) runs first; the entry leaves the table.
 * Only main may wait (single producer); another thread freeing a pending object is counted (racy read of main's table, diagnostics). */
void *sub_85224f(void *state, uint32_t pc, void *memory) {
    if (syn_n && state != syn_main && syn_main && !sa2v_aud2_is_audio_thread(state)) {
        const u8 *g = (const u8 *)memory; const uint32_t E = rd32((const u8 *)state + N_ESP), p = rd32(g + E + 4), sz = rd32(g + E + 8);
        const uint32_t n = syn_n < SYN_T ? syn_n : SYN_T;
        for (uint32_t i = 0; i < n; i++) if (syn_this[i] - p < sz && syn_seq[i] > sa2v_aud2_done_seq()) { __atomic_fetch_add(&cp_free_other, 1u, __ATOMIC_RELAXED); break; }
    }
    if ((syn_n || ver_n) && state == syn_main) {
        const u8 *g = (const u8 *)memory; const uint32_t E = rd32((const u8 *)state + N_ESP), p = rd32(g + E + 4), sz = rd32(g + E + 8);
        for (uint32_t i = 0; i < syn_n;) {
            if (syn_this[i] - p < sz) { syn_wait(syn_seq[i], W_FREE); syn_this[i] = syn_this[syn_n - 1u]; syn_seq[i] = syn_seq[syn_n - 1u]; syn_n--; }
            else i++;
        }
        if (ver_n && sz) ver_settle(g, p, p + sz, W_FREE);
    }
    return tsx_85224f(state, pc, memory);
}
static void cp_line(void (*out)(const char *)) {   /* two lines (the Vita audio log ring keeps 399 characters a line) */
    char line[400];
    snprintf(line, sizeof line, "CRIPOST key %d an %d mgr %u | jobs %u posted %u inline %u (noaud %u vt %u d4 %u aisac %u table %u slot %u fail %u)"
        " | verify posted %u checked %u mismatch %u dwords %u first_off 0x%x skip full %u | self-ptr objs %u (first off<<16|target 0x%x, relocated) eax_nz %u",
        sa2v_cri_post, sa2v_audio_native, CP.mgr, CP.jobs, CP.posted, CP.inline_n, CP.inl[IR_NOAUD], CP.inl[IR_VT], CP.inl[IR_D4], CP.inl[IR_AISAC],
        CP.inl[IR_TABLE], CP.inl[IR_SLOT], CP.inl[IR_FAIL], CP.vposted, CP.verified, CP.vmism, CP.vmism_dw, CP.vfirst_off, CP.vskip_full, CP.vskip_self, CP.self_off, CP.veax_nz);
    out(line);
    int k = snprintf(line, sizeof line, "CRIPOST2 fences %u | waits mgr %u / %llu us max %u | pend %u / %llu us max %u | dtor %u / %llu us | free %u / %llu us | flush fail %u"
        " | free_other %u | replay vl_diff %u player_diff %u path_bad %u aisac_late %u bad_calls %u | nat83b820 %u/%u/%u fast %u db0 %u (%u/%u)",
        CP.fences, CP.waits[W_MGR], (unsigned long long)CP.wait_us[W_MGR], CP.wait_max[W_MGR], CP.waits[W_PEND], (unsigned long long)CP.wait_us[W_PEND], CP.wait_max[W_PEND],
        CP.waits[W_DTOR], (unsigned long long)CP.wait_us[W_DTOR], CP.waits[W_FREE], (unsigned long long)CP.wait_us[W_FREE], CP.wait_fail,
        __atomic_load_n(&cp_free_other, __ATOMIC_RELAXED), __atomic_load_n(&cp_vl_diff, __ATOMIC_RELAXED), __atomic_load_n(&cp_player_diff, __ATOMIC_RELAXED), __atomic_load_n(&cp_path_bad, __ATOMIC_RELAXED),
        __atomic_load_n(&cp_aisac_late, __ATOMIC_RELAXED), __atomic_load_n(&syn_bad_calls, __ATOMIC_RELAXED),
        __atomic_load_n(&nat83b820_calls, __ATOMIC_RELAXED), __atomic_load_n(&nat83b820_nodes, __ATOMIC_RELAXED), __atomic_load_n(&nat83b820_hits, __ATOMIC_RELAXED),
        __atomic_load_n(&nat846bf0_fast, __ATOMIC_RELAXED), __atomic_load_n(&nat838db0_fast, __ATOMIC_RELAXED),
        __atomic_load_n(&nat838db0_pan_hit, __ATOMIC_RELAXED), __atomic_load_n(&nat838db0_pan_miss, __ATOMIC_RELAXED));
    if (CP.nvoffs && k > 0 && (unsigned)k + 12u < sizeof line) {
        k += snprintf(line + k, sizeof line - (unsigned)k, " | mism offs");
        for (uint32_t i = 0; i < CP.nvoffs && (unsigned)k + 8u < sizeof line; i++) k += snprintf(line + k, sizeof line - (unsigned)k, " %x", (unsigned)CP.voffs[i]);
    }
    out(line);
}
#if !defined(__arm__)
static void cp_err(const char *l) { fprintf(stderr, "%s\n", l); fflush(stderr); }
static void cp_log(void) { cp_line(cp_err); }
__attribute__((destructor)) static void cp_exit(void) { if (sa2v_cri_post || CP.jobs) cp_line(cp_err); }
#else
static void cp_log(void) { if (sa2v_aud2_log_sink) cp_line(sa2v_aud2_log_sink); }
#endif
void sa2v_cripost_report(void (*out)(const char *));
void sa2v_cripost_report(void (*out)(const char *)) { if (sa2v_cri_post || CP.jobs) cp_line(out); }   /* main.c STOP section */
#endif /* SA2V_CRIPOST */
