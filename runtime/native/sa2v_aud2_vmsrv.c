/* sa2v_aud2_vmsrv.c: the CRI voice-manager server pass on the audio thread (audio redesign, Helper 6, 2026-10-28;
 * docs/AUDIO_REDESIGN.md, work/audio-redesign/h5/STREAMS.md section 4, work/audio-redesign/h6/RESULT.md).
 *
 * What the original does (VERIFIED, disassembly work/audio-redesign/h6/dis + exe reference scan): the CriSrVoiceManager
 * (0x83F9F0) starts two CRI threads (start 0x853192 -> loop 0x8534D9). The server thread waits on a manual-reset event
 * (0x83F8B0) that a ticker thread sets every Sleep(16) (0x83F8C0), then calls the body 0x83F9E0 (cdecl (X): `mov ecx,
 * [esp+4]; jmp 0x83F8D0`). 0x83F8D0 takes renderer locks A and B, runs 0x83D2B0 and 0x844500 for every CriSrVoice in
 * [X+8], unlocks and returns EAX = 0. The loop calls the wait again only when the body returned 0. 0x83F8D0 is reached
 * only through that jmp and 0x83F9E0 only through the pointer stored at 0x83FA45 (the thread setup).
 *
 * run.cfg audio_vmsrv=1 (default 0; host env SA2V_AUDIO_VMSRV), needs audio_native >= 1:
 *   - server thread: sub_83f9e0 (this file; the translated body is linked renamed tsx_83f9e0) records X and its own x87
 *     control word, counts one tick and returns EAX = 0 at once, without the locks: the thread stays parked on the
 *     ticker's event (one wake per 16 ms, no lock, no guest work).
 *   - audio thread: sa2v_aud2_vmsrv_poll(), called by the native loop sub_784760 after the drain that precedes a render
 *     and in each 1 ms sleep step, runs the original pass (tsx_83f9e0(X), which takes A+B itself, uncontended) once
 *     when at least one tick arrived since the last pass (several ticks coalesce into one pass, as the manual-reset
 *     event does in the original). Same ticker, so the same cadence; the pass starts <= ~1 ms after the tick (sleep
 *     step) or after the refill burst in progress.
 * Ordering: the pass runs on the audio thread, so never during a render or a drain. In the original it ran whenever it
 * got A+B: between two renders, before or after any of main's (now queued) calls. Every schedule produced here is
 * therefore a schedule of the original; the pass sees every command drained before it (VERIFIED by the counters
 * vmsrv_line: passes only on the audio thread, drained seq recorded per pass is monotonic).
 * Switch-over: the audio thread takes over only after the server thread delivered X; until then the server thread runs
 * the original pass itself. A pass of the server thread already in progress when it parks is serialised by A+B.
 * A second voice manager (never seen) is not parked: its thread keeps running the original. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "sa2v_aud2.h"
#include "sa2v_plat.h"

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

void *tsx_83f9e0(void *state, uint32_t pc, void *memory);
extern int sa2v_audio_native;
int sa2v_audio_vmsrv;                          /* run.cfg audio_vmsrv (main.c), host env SA2V_AUDIO_VMSRV */
#if !defined(__arm__)
__attribute__((constructor)) static void vmsrv_env(void) {
    const char *e = getenv("SA2V_AUDIO_VMSRV"); if (e) sa2v_audio_vmsrv = atoi(e);
}
#endif

static uint32_t vm_x;                          /* the parked manager (server thread writes once, release) */
static uint32_t vm_cw;                         /* the server thread's x87 control word at its parked call */
static uint32_t vm_ticks;                      /* ticks the parked server swallowed (server thread writes) */
static uint32_t vm_seen;                       /* ticks the audio thread consumed (audio thread only) */
static uint32_t vm_owned;                      /* the audio thread runs the passes (audio writes, release) */
/* statistics: one writer each (relaxed) */
static uint32_t st_srv_orig, st_srv_parked, st_other_x, st_passes, st_coalesced, st_seq_back, st_last_seq;
static uint64_t st_pass_us, st_pass_max_us;

/* server thread (and nobody else: 0x83F9E0 has no other caller) */
void *sub_83f9e0(void *state, uint32_t pc, void *memory) {
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (!(sa2v_audio_vmsrv && sa2v_audio_native >= 1) || sa2v_aud2_is_audio_thread(state))
        return tsx_83f9e0(state, pc, memory);
    const uint32_t E = rd32(s + N_ESP), X = rd32(g + E + 4);
    uint32_t x0 = __atomic_load_n(&vm_x, __ATOMIC_ACQUIRE);
    if (x0 == 0) {
        __atomic_store_n(&vm_cw, rd16(s + N_CW), __ATOMIC_RELAXED);
        __atomic_store_n(&vm_x, X, __ATOMIC_RELEASE);
        x0 = X;
    }
    if (x0 != X) { st_other_x++; return tsx_83f9e0(state, pc, memory); }
    if (!__atomic_load_n(&vm_owned, __ATOMIC_ACQUIRE)) {   /* audio thread not polling yet: run it here as today */
        st_srv_orig++;
        return tsx_83f9e0(state, pc, memory);
    }
    st_srv_parked++;
    __atomic_store_n(&vm_ticks, vm_ticks + 1u, __ATOMIC_RELEASE);
    sa2v_aud2_wake_audio();
    wr32(s + N_EAX, 0);                        /* body result 0: the loop waits on the event again */
    wr32(s + N_ESP, E + 4u);                   /* ret (cdecl) */
    return memory;
}

int sa2v_aud2_vmsrv_pending(void) {
    if (!(sa2v_audio_vmsrv && sa2v_audio_native >= 1)) return 0;
    if (!__atomic_load_n(&vm_owned, __ATOMIC_ACQUIRE)) return 0;
    return __atomic_load_n(&vm_ticks, __ATOMIC_ACQUIRE) != vm_seen;
}
/* audio thread (the native loop sub_784760), outside any render and outside the drain */
void sa2v_aud2_vmsrv_poll(void *state, void *memory) {
    if (!(sa2v_audio_vmsrv && sa2v_audio_native >= 1)) return;
    const uint32_t X = __atomic_load_n(&vm_x, __ATOMIC_ACQUIRE);
    if (X == 0) return;
    if (!vm_owned) { __atomic_store_n(&vm_owned, 1u, __ATOMIC_RELEASE); vm_seen = __atomic_load_n(&vm_ticks, __ATOMIC_ACQUIRE); return; }
    const uint32_t t = __atomic_load_n(&vm_ticks, __ATOMIC_ACQUIRE);
    if (t == vm_seen) return;
    if (t - vm_seen > 1u) st_coalesced += t - vm_seen - 1u;
    vm_seen = t;
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t esp0 = rd32(s + N_ESP), eax0 = rd32(s + N_EAX), ecx0 = rd32(s + N_ECX), edx0 = rd32(s + N_EDX);
    const uint16_t cw0 = rd16(s + N_CW);
    const uint32_t esp = ((esp0 - 0x100u) & ~0xFu) - 8u;   /* below the loop's live frame (as the drain's replays) */
    wr32(g + esp, SA2V_AUD2_RET_PC); wr32(g + esp + 4, X);
    wr32(s + N_ESP, esp); wr16(s + N_CW, (uint16_t)__atomic_load_n(&vm_cw, __ATOMIC_RELAXED));
    const uint32_t seq = sa2v_aud2_done_seq();
    if (seq < st_last_seq) st_seq_back++;
    st_last_seq = seq;
    const uint64_t t0 = sa2v_plat_mono_us();
    tsx_83f9e0(state, 0x0083F9E0u, memory);
    const uint64_t dt = sa2v_plat_mono_us() - t0;
    st_pass_us += dt; if (dt > st_pass_max_us) st_pass_max_us = dt;
    st_passes++;
    wr16(s + N_CW, cw0);
    wr32(s + N_ESP, esp0); wr32(s + N_EAX, eax0); wr32(s + N_ECX, ecx0); wr32(s + N_EDX, edx0);
#if !defined(__arm__)
    if ((st_passes & 1023u) == 0 && getenv("SA2V_AUD2_LOG")) {
        char line[240]; extern void sa2v_aud2_vmsrv_line(char *, unsigned); sa2v_aud2_vmsrv_line(line, sizeof line);
        fprintf(stderr, "%s\n", line);
    }
#endif
}

/* one stats line (any thread, approximate) */
void sa2v_aud2_vmsrv_line(char *out, unsigned n) {
    snprintf(out, n, "AUD2VM vmsrv %d owned %u | audio passes %u (avg %.1f us max %u us) coalesced %u seq_back %u | "
             "server thread: parked %u original %u other_mgr %u",
             sa2v_audio_vmsrv, vm_owned, st_passes, st_passes ? (double)st_pass_us / st_passes : 0.0,
             (unsigned)st_pass_max_us, st_coalesced, st_seq_back, st_srv_parked, st_srv_orig, st_other_x);
}

/* audio thread, when its loop ends (before sa2v_aud2_shutdown): hand the passes back to the server thread */
void sa2v_aud2_vmsrv_release(void) { __atomic_store_n(&vm_owned, 0u, __ATOMIC_RELEASE); }
