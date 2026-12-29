/* sa2v_aud2.h: main -> audio-thread command channel of the native audio redesign (docs/AUDIO_REDESIGN.md, owned by
 * Helper 3). Stage audio_native >= 1: the audio thread (the CRI stream thread, native loop sub_784760) owns every CRI
 * renderer object; the main thread never takes the renderer locks A/B. Instead it
 *   - posts ordered commands into a fixed-size lock-free single-producer / single-consumer ring (sa2v_aud2_post),
 *   - or posts and waits for the result (sa2v_aud2_post_wait: the audio thread drains before it renders, so the wait is
 *     bounded by the audio loop's period, not by main's lock luck),
 *   - and reads status from a seqlock snapshot the audio thread publishes after each drain + render (sa2v_aud2_status).
 * The audio thread replays each command by calling the guest entry point c->fn with the registers / stack it would
 * have had (ECX = c->ecx, c->nargs dwords pushed, a return address), exactly like the natives' cx_call.
 *
 * Threads: functions marked "main" may be called by exactly ONE producer thread (the guest main thread); functions
 * marked "audio" only by the consumer (the audio thread). Nothing here allocates after the first call; every table is
 * static and fixed-size. Memory ordering: see sa2v_aud2.c (top comment). */
#ifndef SA2V_AUD2_H
#define SA2V_AUD2_H
#include <stdint.h>

/* ------------------------------------------------------------------------------------------------- the contract */
typedef struct { uint32_t fn;        /* guest address of the original entry point the command replays (e.g. 0x83B820),
                                        or an internal op < SA2V_AUD2_OP_LIMIT (below) */
                 uint32_t nargs;     /* stdcall/thiscall argument dwords captured (<= 8), low 4 bits; flags above */
                 uint32_t ecx;       /* `this` for thiscall entries, else 0 */
                 uint32_t args[8];
                 uint32_t seq; } sa2v_aud2_cmd;   /* ordered: seq increments per command, single producer (main).
                                                     post assigns it (the caller's value is ignored): 1, 2, 3, ... */
int  sa2v_aud2_post(const sa2v_aud2_cmd *c);          /* main: lock-free SPSC ring; returns 0, or -1 when the channel is
                                                         not active or stays full for sa2v_aud2_timeout_us (caller then
                                                         falls back to the original locked call; see "fallback order") */
uint32_t sa2v_aud2_post_wait(const sa2v_aud2_cmd *c); /* main: post + wait until the audio thread executed it; returns EAX
                                                         (0 on failure: use sa2v_aud2_post_wait_r to tell) */
void sa2v_aud2_drain(void *state, void *memory);       /* audio, before each render: replays every queued command */
void sa2v_aud2_publish(void *memory);                  /* audio, after each render: runs deferred commands, copies the
                                                         watched status fields into the snapshot (seqlock) */
uint32_t sa2v_aud2_status(uint32_t guest_addr);        /* main: snapshot dword at guest_addr (watched; else 0) */

/* ----------------------------------------------------------------------------------------- extensions (Helper 3) */
/* nargs flags. Register arguments (usercall entries) are taken from the top argument dwords, which then must not be
 * stack arguments: F_EAX: EAX = args[7]; F_EDX: EDX = args[6]; F_ESI: ESI = args[5]. Registers not given are 0. */
#define SA2V_AUD2_NARGS(c)  ((c)->nargs & 0x0Fu)
#define SA2V_AUD2_F_DEFER   0x100u   /* run in the NEXT publish (after the render that follows this drain): deferred
                                        reclamation of anything the render may still use (frees, unlinks). Deferred
                                        commands keep their order among themselves; not allowed with post_wait. */
#define SA2V_AUD2_F_EAX     0x200u
#define SA2V_AUD2_F_EDX     0x400u
#define SA2V_AUD2_F_ESI     0x800u
/* internal ops (c->fn below 0x10000: the guest's null-guard page, never a guest function) */
#define SA2V_AUD2_OP_LIMIT  0x10000u
#define SA2V_AUD2_OP_NOP    0u       /* executes nothing; EAX 0 (sa2v_aud2_flush uses it) */
#define SA2V_AUD2_OP_NATIVE 1u       /* call native callback args[0] (sa2v_aud2_native_register) with the command */
#define SA2V_AUD2_OP_HFREE  2u       /* retire handle args[0] (sa2v_aud2_h_release posts it) */

#define SA2V_AUD2_RING      1024u    /* commands in the ring (power of two) */
#define SA2V_AUD2_RET_PC    0x007847A5u   /* return address the replay pushes: inside the 0x784760 loop */

/* channel state */
int  sa2v_aud2_active(void);                            /* any thread: the consumer drains (set by the first drain) */
void sa2v_aud2_shutdown(void *state, void *memory);     /* audio, when its loop ends: last drain, then inactive */
int  sa2v_aud2_is_audio_thread(const void *state);      /* any: `state` is the register file that drains (a shim
                                                           reached from a replay must run the original, not post) */
int  sa2v_aud2_waiting(void);                           /* audio: main is blocked in post_wait / flush / a full ring
                                                           (the loop may drain again instead of sleeping) */
void sa2v_aud2_wake_audio(void);                        /* any: wake the audio thread from its timed sleep (main waiting / vmsrv tick) */
void sa2v_aud2_audio_wait_us(uint64_t wait_us, int (*extra_ready)(void)); /* audio (own-core): event-driven timed wait */
uint32_t sa2v_aud2_pending(void);                       /* any: commands posted, not yet drained (approximate) */
uint32_t sa2v_aud2_last_seq(void);                      /* main: seq of the last command it posted (0 = none) */
uint32_t sa2v_aud2_done_seq(void);                      /* any: commands drained so far = seq of the last one */
int  sa2v_aud2_post_wait_r(const sa2v_aud2_cmd *c, uint32_t *eax);   /* main: 0 = executed (EAX in *eax); -1 = not
                                                           executed (inactive, or timed out and cancelled): fall back */
int  sa2v_aud2_flush(void);                             /* main: wait until everything posted so far ran; 0 / -1 */
extern uint32_t sa2v_aud2_timeout_us;                   /* post (full ring) / post_wait give up after this (100 ms) */

/* status snapshot. Watched ranges are registered by main (or init) and never removed while active; up to 32 ranges,
 * SA2V_AUD2_SNAP_DW dwords in all. Each publish copies them all under one seqlock write. */
#define SA2V_AUD2_SNAP_DW   1024u
int  sa2v_aud2_watch(uint32_t guest_addr, uint32_t bytes);   /* main: 0 = ok, -1 = table full / bad range */
int  sa2v_aud2_status_get(uint32_t guest_addr, uint32_t *v); /* main: 0 = ok, -1 = not watched / no snapshot yet */
int  sa2v_aud2_status_read(uint32_t guest_addr, uint32_t *dst, uint32_t ndw);   /* consistent multi-dword read of
                                                           ONE watched range (all dwords from the same publish) */
uint32_t sa2v_aud2_status_seq(void);                    /* main: done_seq at the last publish (commands <= it are
                                                           reflected in the snapshot) */
uint32_t sa2v_aud2_snapshot_gen(void);                  /* main: publishes so far (0 = no snapshot yet) */

/* generation handles: index (10 bits) + generation (22 bits, never 0); 0 is never a valid handle. Main allocates and
 * releases; the release is an ordered command, so commands posted before it still resolve; afterwards the
 * generation changes and a stale handle resolves to nothing (the command is a no-op). */
#define SA2V_AUD2_HMAX      1024u
uint32_t sa2v_aud2_h_alloc(uint32_t obj);               /* main: new handle bound to guest object obj; 0 = none free */
int  sa2v_aud2_h_release(uint32_t h);                   /* main: posts OP_HFREE; 0 / -1 (channel full / inactive) */
int  sa2v_aud2_h_resolve(uint32_t h, uint32_t *obj);    /* audio: 1 = live (obj set), 0 = stale */
int  sa2v_aud2_h_bind(uint32_t h, uint32_t obj);        /* audio: rebind a live handle; 1 / 0 = stale */

/* native callbacks (OP_NATIVE): registered before the channel is active; 32 slots */
typedef uint32_t (*sa2v_aud2_native_fn)(void *state, void *memory, const sa2v_aud2_cmd *c);
int  sa2v_aud2_native_register(sa2v_aud2_native_fn fn); /* returns the id for args[0], or -1 */

/* statistics (any thread, approximate) */
typedef struct {
    uint32_t wait_timeouts, full_stalls, last_timeout_fn, wait_total_ms;   /* + total main wait in post_wait (ms) */   /* post_wait / full-ring timeouts (counted, never dropped) */
    uint32_t posted, full_waits, full_fail, inactive_fail, waited, wait_cancel, wait_max_us, drains, executed,
             deferred, defer_overflow, cancelled_skipped, stale_handles, status_miss, seqlock_retries, publishes;
} sa2v_aud2_stats;
void sa2v_aud2_stats_get(sa2v_aud2_stats *out);

/* hang diagnostics (any thread, lock-free reads, approximate; the hang reporter runtime/platform/sa2v_hangrep.c).
 * main_wait: what main blocks on now: 0 = nothing, 1 = post_wait / flush (wait_fn / wait_kind / wait_seq = the command),
 * 2 = a full ring (wait_seq = the seq it wants to post). audio_phase: sa2v_aud2_phase, written by the audio loop
 * (runtime/native/sa2v_native_snd.c sub_784760): phase code << 24 | a running step counter. */
typedef struct {
    uint32_t head, tail, active, waiting, ndefer, main_wait, wait_fn, wait_kind, wait_seq, wait_n, audio_phase;
} sa2v_aud2_diag_t;
void sa2v_aud2_diag(sa2v_aud2_diag_t *out);
extern volatile uint32_t sa2v_aud2_phase;               /* weak in sa2v_aud2.c and sa2v_native_snd.c (the writer) */
enum { SA2V_A2P_GETSTATE = 1, SA2V_A2P_DRAIN, SA2V_A2P_VMSRV, SA2V_A2P_RENDER, SA2V_A2P_MIDDRAIN, SA2V_A2P_PUBLISH,
       SA2V_A2P_SLEEP, SA2V_A2P_STEPDRAIN, SA2V_A2P_STEPVMSRV, SA2V_A2P_EXIT };
void sa2v_aud2_reset_for_test(void);                    /* tests only: back to the initial state (no threads running) */
#endif
