/* sa2v_cri_stopwait.c: CRI ADX's stop-and-wait loop 0x7CDBB0 natively, with an optional yield per unfinished pass
 * (run.cfg cri_stopwait=, host env SA2V_CRI_STOPWAIT=). Fix for the attract-demo livelock (work/livelock2/RESULT.md).
 *
 * The guest function (x86 0x7CDBB0-0x7CDBFB, read with tools/binan/dis.py; usercall ESI = ADXT handle, EBX saved):
 *     push ebx
 *     call 7CC9D0 (ADX lock: CRICRS_Enter on CS 0x175486C)   call 7F4700 (a bare ret)
 *     bl = 1
 *     if ([esi+1] == 2 && [esi+2] == 1) { [esi+4Ch] = 1; if ([esi+4Bh] == 1) [esi+4Bh] = 0; } else [esi+1] = 1;
 *     call 7F4700   call 7CC9F0 (ADX unlock)
 *     while (!([esi+1] == bl && dword [esi+28h] == 0)) { call 7D0CB0 (lock, ADX server 7D0C00, unlock);
 *                                                        call 7C3010 (lock, 7C2840, unlock); }
 *     pop ebx; ret
 * Callers (E8 scan of .text): 0x7CDCCA (ADXT stop), 0x7CDD08 and 0x7CDD83 (ADXT destroy). Each holds the CRICRS lock
 * around the call and calls 0x7CC9F0 right after it, so EAX/ECX/EDX and the flags the loop leaves are dead.
 *
 * Why it livelocked on the Vita (work/livelock2/FREEZE_RESULT.md section 8, VERIFIED from the HANG blocks): the loop has
 * no Sleep. The main thread spun in it ~147k passes/s on core 0 at priority 160 while the baton thread doing the CRI file
 * read (ReadFile from 0x7D3A78, a native section without the baton) was READY on the same core at the same priority;
 * equal Vita priorities are not time-sliced, so the read could not finish and the loop could not end.
 *
 * This file defines sub_7cdbb0, so the link uses it instead of the translated function. Every guest call is made as the
 * translated code makes it (return address pushed, the callee pops it, registers live in the state), so callees see the
 * same ESP, the same return addresses on the stack and the same register values; EBX is set to (EBX & ~0xFF) | 1 during
 * the calls and restored at the end exactly as the guest does. Proven against the translated function by
 * tools/x87sem/difftest/cri_stopwait_diff.c (same calls in the same order with the same registers and stack, same memory,
 * same final registers). Not reproduced (dead at every caller): the arithmetic flags and Remill's PC field.
 *
 * The only change is time between passes. Modes (sa2v_cri_stopwait_mode):
 *    0      the game's spin (no yield): the exact port
 *    N > 0  after each unfinished pass the thread sleeps N us in the host kernel (sa2v_plat_sleep_us = sceKernelDelayThread)
 *           while it keeps the baton: no other guest thread runs in between, so the guest-visible schedule is the
 *           original one; the core is free for the host thread that does the read (default 100 us)
 *   -M      after each unfinished pass the thread blocks M ms in the scheduler like Sleep(M) (baton handed on; A/B only)
 * sa2v_cri_stopwait_spin passes are made without yielding first (default 0).
 * Statistics: sa2v_cri_stopwait_stats() (the Vita watchdog's CRISTOP line); host: SA2V_CRI_STOPWAIT_TRACE=1 prints one
 * line per stop (handle, the five state bytes on entry and exit, passes, wait). */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sa2v_guestcall.h"
#include "sa2v_plat.h"
#include "sa2v_cri_stopwait.h"
#ifdef __vita__
#include "../audio/sa2v_aud_diag.h"
#endif

int sa2v_cri_stopwait_mode = 100;              /* run.cfg cri_stopwait= / SA2V_CRI_STOPWAIT= (see above) */
unsigned sa2v_cri_stopwait_spin = 0;           /* run.cfg cri_stopwait_spin= */
static sa2v_cri_stopwait_st st;
void (*sa2v_cri_stopwait_log)(const char *line);                /* counters (diagnostics; relaxed atomics, max values racy) */

extern volatile uint8_t sa2v_preempt_flag;     /* the translated function's entry preemption point (tools/x87sem/preempt.py) */
void sa2v_preempt(void *state);
extern volatile uint32_t sa2v_cur_fn;          /* profiler / hang reporter mark, stored as the translated code stores it */
void sa2v_glue_sleep_ms(void *state, unsigned ms, uint32_t caller);   /* tools/x87sem/glue/sa2v_glue.c */
void *sa2v_glue_thread_state(unsigned t);
void *sub_7cc9d0(void *, uint32_t, void *);
void *sub_7cc9f0(void *, uint32_t, void *);
void *sub_7f4700(void *, uint32_t, void *);
void *sub_7d0cb0(void *, uint32_t, void *);
void *sub_7c3010(void *, uint32_t, void *);

static int sw_inited, sw_trace;
static void sw_init(void) {
    sw_inited = 1;
#if !defined(__arm__)
    if (getenv("SA2V_CRI_STOPWAIT")) sa2v_cri_stopwait_mode = atoi(getenv("SA2V_CRI_STOPWAIT"));
    if (getenv("SA2V_CRI_STOPWAIT_SPIN")) sa2v_cri_stopwait_spin = (unsigned)atoi(getenv("SA2V_CRI_STOPWAIT_SPIN"));
    sw_trace = getenv("SA2V_CRI_STOPWAIT_TRACE") != NULL;
    if (getenv("SA2V_CRI_WAIT_BLOCK")) sa2v_cri_wait_block_us = (unsigned)atoi(getenv("SA2V_CRI_WAIT_BLOCK"));
#endif
}

/* `call fn` from the guest instruction before return address `ret`: push it, the callee pops it */
static inline void gcall_in(uint8_t *s, uint8_t *g, void *(*fn)(void *, uint32_t, void *), uint32_t va, uint32_t ret, uint32_t self) {
    const uint32_t esp = gc_rd32(s + GC_ESP) - 4u;
    gc_wr32(g + esp, ret); gc_wr32(s + GC_ESP, esp);
    fn(s, va, g);
    sa2v_cur_fn = self;
}
static inline void gcall(uint8_t *s, uint8_t *g, void *(*fn)(void *, uint32_t, void *), uint32_t va, uint32_t ret) { gcall_in(s, g, fn, va, ret, 0x7cdbb0u); }
static inline void gpush(uint8_t *s, uint8_t *g, uint32_t v) { const uint32_t esp = gc_rd32(s + GC_ESP) - 4u; gc_wr32(g + esp, v); gc_wr32(s + GC_ESP, esp); }
static inline uint32_t gpop(uint8_t *s, const uint8_t *g) { const uint32_t esp = gc_rd32(s + GC_ESP); gc_wr32(s + GC_ESP, esp + 4u); return GM32(g, esp); }

/* final-menuret r3: the wait policy shared by the three CRI wait loops (see the block comment above sub_7c4230). One unfinished pass:
 * after sa2v_cri_wait_block_us of waiting, block 1 ms in the guest scheduler (the baton goes to the READY guest threads, among them
 * the one finishing the CRI file read); before that, the mode's host sleep / scheduler sleep as before. */
unsigned sa2v_cri_wait_block_us = 2000;        /* run.cfg cri_wait_block= / SA2V_CRI_WAIT_BLOCK= (0 = never: the r2 behaviour) */
volatile const int32_t *sa2v_cri_wait_io_busy; /* the app's game-I/O-in-flight counter (main.c), for the wait line; NULL = not sampled */
typedef struct { uint32_t passes, yields, blocks, io_busy; uint64_t t0; } cw_wait;
static void cw_pass(void *state, cw_wait *w, int mode, uint32_t site, uint32_t self) {
    if (!w->passes) w->t0 = sa2v_plat_mono_us();
    w->passes++;
    if (sa2v_cri_wait_io_busy && *sa2v_cri_wait_io_busy > 0) w->io_busy++;
    if (!mode || w->passes <= sa2v_cri_stopwait_spin) return;
    w->yields++;
    if (sa2v_cri_wait_block_us) {
        const uint64_t el = sa2v_plat_mono_us() - w->t0;
        if (el >= sa2v_cri_wait_block_us) {
            w->blocks++;
            const unsigned ms = (el >= 20000u && sa2v_cri_wait_io_busy && *sa2v_cri_wait_io_busy > 0) ? 4u : 1u;
            sa2v_glue_sleep_ms(state, ms, site);
            sa2v_cur_fn = self;
            return;
        }
    }
    if (mode > 0) sa2v_plat_sleep_us((uint64_t)mode);
    else sa2v_glue_sleep_ms(state, (unsigned)-mode, site);
    sa2v_cur_fn = self;
}
static void cw_line(const char *what, const cw_wait *w, uint64_t dt, uint32_t h, int main_thr, uint32_t caller) {
#ifdef __vita__
    if (__builtin_expect(sa2v_aud_diag && dt >= 2000u, 0)) {
        sa2v_aud_diag_log("VOX_STOPWAIT", "%s %.2fms passes=%u blk=%u io=%u h=%#x %s caller=%#x",
                          what, (double)dt / 1000.0, w->passes, w->blocks, w->io_busy, h, main_thr ? "main" : "other", caller);
    }
#endif
    if (dt < 20000u || !sa2v_cri_stopwait_log) return;
    char m[200]; snprintf(m, sizeof m, "CRISTOP %s %.2f ms, %u passes (blocked %u, game I/O in flight %u), h %#x, thread %s, caller %#x",
                          what, (double)dt / 1000.0, w->passes, w->blocks, w->io_busy, h, main_thr ? "main" : "other", caller);
    sa2v_cri_stopwait_log(m);
}
static inline int finished(const uint8_t *s, const uint8_t *g) {   /* cmp [esi+1],bl / cmp dword [esi+28h],0 */
    const uint32_t esi = gc_rd32(s + GC_ESI);
    return GM8(g, esi + 1u) == (uint8_t)gc_rd32(s + GC_EBX) && GM32(g, esi + 0x28u) == 0;
}
static inline void amax(uint64_t *m, uint64_t v) { if (v > *m) *m = v; }

void *sub_7cdbb0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    if (!sw_inited) sw_init();
    sa2v_cur_fn = 0x7cdbb0u;
    if (sa2v_preempt_flag) sa2v_preempt(state);
    uint8_t *s = (uint8_t *)state, *g = (uint8_t *)memory;
    const int mode = sa2v_cri_stopwait_mode;
    /* push ebx */
    const uint32_t ebx0 = gc_rd32(s + GC_EBX);
    { const uint32_t esp = gc_rd32(s + GC_ESP) - 4u; gc_wr32(g + esp, ebx0); gc_wr32(s + GC_ESP, esp); }
    gcall(s, g, sub_7cc9d0, 0x7cc9d0u, 0x7cdbb6u);
    gcall(s, g, sub_7f4700, 0x7f4700u, 0x7cdbbbu);
    uint32_t esi = gc_rd32(s + GC_ESI);
    const uint8_t in1 = GM8(g, esi + 1u), in2 = GM8(g, esi + 2u), in4b = GM8(g, esi + 0x4Bu), in4c = GM8(g, esi + 0x4Cu);
    const uint32_t in28 = GM32(g, esi + 0x28u);
    gc_wr32(s + GC_EBX, (gc_rd32(s + GC_EBX) & 0xFFFFFF00u) | 1u);                /* mov bl,1 */
    if (GM8(g, esi + 1u) == 2u && GM8(g, esi + 2u) == 1u) {
        GM8(g, esi + 0x4Cu) = 1u;
        if (GM8(g, esi + 0x4Bu) == 1u) GM8(g, esi + 0x4Bu) = 0u;
    } else GM8(g, esi + 1u) = 1u;
    gcall(s, g, sub_7f4700, 0x7f4700u, 0x7cdbdeu);
    gcall(s, g, sub_7cc9f0, 0x7cc9f0u, 0x7cdbe3u);
    cw_wait w = {0};
    uint64_t t0 = 0;
    while (!finished(s, g)) {
        if (!w.passes) t0 = sa2v_plat_mono_us();
        gcall(s, g, sub_7d0cb0, 0x7d0cb0u, 0x7cdbf3u);
        gcall(s, g, sub_7c3010, 0x7c3010u, 0x7cdbf8u);
        if (!finished(s, g)) cw_pass(state, &w, mode, 0x7cdbeeu, 0x7cdbb0u);
        else w.passes++;
    }
    const uint32_t passes = w.passes, yields = w.yields;
    /* pop ebx; ret */
    { const uint32_t esp = gc_rd32(s + GC_ESP); gc_wr32(s + GC_EBX, GM32(g, esp)); gc_wr32(s + GC_ESP, esp + 8u); }
    /* statistics */
    const int main_thr = state == sa2v_glue_thread_state(0);
    __atomic_fetch_add(&st.calls, 1u, __ATOMIC_RELAXED);
    if (main_thr) __atomic_fetch_add(&st.calls_main, 1u, __ATOMIC_RELAXED);
    if (passes) {
        const uint64_t dt = sa2v_plat_mono_us() - t0;
        __atomic_fetch_add(&st.waited, 1u, __ATOMIC_RELAXED);
        __atomic_fetch_add(&st.passes, (uint64_t)passes, __ATOMIC_RELAXED);
        __atomic_fetch_add(&st.yields, (uint64_t)yields, __ATOMIC_RELAXED);
        __atomic_fetch_add(&st.wait_us, dt, __ATOMIC_RELAXED);
        amax(&st.max_passes, passes); amax(&st.max_wait_us, dt);
        if (dt >= 50000u) __atomic_fetch_add(&st.over_50ms, 1u, __ATOMIC_RELAXED);
        st.last_handle = esi; st.last_passes = passes; st.last_wait_us = dt;
        cw_line("wait", &w, dt, esi, main_thr, GM32(g, gc_rd32(s + GC_ESP) - 4u));
        if (sw_trace) fprintf(stderr, "CRISTOP t%s h=%#x in %u/%u/%u/%u/%#x out %u/%u/%u/%u/%#x passes %u yields %u wait %.3f ms (mode %d)\n",
                              main_thr ? "0" : "x", esi, in1, in2, in4b, in4c, in28, GM8(g, esi + 1u), GM8(g, esi + 2u),
                              GM8(g, esi + 0x4Bu), GM8(g, esi + 0x4Cu), GM32(g, esi + 0x28u), passes, yields, (double)dt / 1000.0, mode);
    } else if (sw_trace) {
        fprintf(stderr, "CRISTOP t%s h=%#x in %u/%u/%u/%u/%#x out %u/%u/%u/%u/%#x passes 0\n", main_thr ? "0" : "x", esi,
                in1, in2, in4b, in4c, in28, GM8(g, esi + 1u), GM8(g, esi + 2u), GM8(g, esi + 0x4Bu), GM8(g, esi + 0x4Cu),
                GM32(g, esi + 0x28u));
    }
    return memory;
}

/* final-menuret r3 (Vita final1205f): the two other CRI wait loops, natively, with the same wait policy.
 * Evidence: CRISTOP waits of 46.8 / 96.6 / 540.7 ms (888 passes) on the main thread from ADXT_Destroy (0x7CDD70 -> 0x7CDBB0, caller
 * 0x7CDD88) at the Boss entry, the Boss Back and the Kart entry; the 1P menu stalls there. Why the wait is long (HYPOTHESIS, from the
 * livelock analysis in the header): the stream may only stop once its CRI file read has finished, and the guest thread that finishes
 * that read is a baton thread. The r2 policy (host sleep, the main thread KEEPS the baton) lets that thread in only at the 4 ms
 * preemption ticks, one step per tick. Blocking in the scheduler hands it the baton at once (what the load-wait fix does for the
 * loader, sa2v_loadwait.c). The first sa2v_cri_wait_block_us keep the old policy, so a short wait costs what it did.
 * The wait itself is NOT removed or deferred: ADXT_Destroy (0x7CDD70: stop 0x7CDBB0, then 0x7CDD00 below, which waits again and
 * frees the handle) must not return while a read may still write into the stream's buffers.
 * Same loops as the guest (x86 read with objdump on sonic2app.exe, 2026-12-05); difftest tools/x87sem/difftest/cri_waits_diff.sh.
 *
 * 0x7C4230 (usercall ESI = a sound slot whose +4 is an ADXT): the slot-reuse wait in 0x7C4380 (called at 0x7C43D3 before the
 * stop + destroy of the slot's old stream: the Stage Select guide voice):
 *     loop: if (!esi) { push 0x8767A8; call 7C6DD0; add esp,4; goto b }
 *           eax = [esi+4]; push eax; call 7CD130; add esp,4; if (eax == 1) ret
 *        b: ecx = [esi+4]; push ecx; call 7CD160; add esp,4; if (eax == 0) ret
 *           call 7D0CB0; call 7C3010; goto loop                                   (no Sleep: a pure spin on the PC) */
void *sub_7cd130(void *, uint32_t, void *);
void *sub_7cd160(void *, uint32_t, void *);
void *sub_7c6dd0(void *, uint32_t, void *);
void *sub_7cdc60(void *, uint32_t, void *);
void *sub_7cd6f0(void *, uint32_t, void *);
void *sub_7c4230(void *state, uint32_t pc, void *memory) {
    (void)pc;
    if (!sw_inited) sw_init();
    uint8_t *s = (uint8_t *)state, *g = (uint8_t *)memory;
    const uint32_t self = 0x7c4230u;
    sa2v_cur_fn = self;
    const int mode = sa2v_cri_stopwait_mode;
    cw_wait w = {0};
    uint32_t h = 0;
    if (sa2v_preempt_flag) sa2v_preempt(state);           /* the translated function's entry check (not repeated on the back edge jmp 0x7C4230) */
    for (;;) {
        const uint32_t esi = gc_rd32(s + GC_ESI);
        int to_b = 0;
        if (!esi) {
            gpush(s, g, 0x008767a8u); gcall_in(s, g, sub_7c6dd0, 0x7c6dd0u, 0x7c423eu, self);
            gc_wr32(s + GC_ESP, gc_rd32(s + GC_ESP) + 4u); to_b = 1;
        }
        if (!to_b) {
            const uint32_t v = GM32(g, gc_rd32(s + GC_ESI) + 4u);
            gc_wr32(s + GC_EAX, v); gpush(s, g, v); gcall_in(s, g, sub_7cd130, 0x7cd130u, 0x7c424cu, self);
            gc_wr32(s + GC_ESP, gc_rd32(s + GC_ESP) + 4u);
            if (gc_rd32(s + GC_EAX) == 1u) break;
        }
        {   const uint32_t v = GM32(g, gc_rd32(s + GC_ESI) + 4u);
            gc_wr32(s + GC_ECX, v); gpush(s, g, v); gcall_in(s, g, sub_7cd160, 0x7cd160u, 0x7c425du, self);
            gc_wr32(s + GC_ESP, gc_rd32(s + GC_ESP) + 4u);
            if (gc_rd32(s + GC_EAX) == 0u) break; }
        h = GM32(g, gc_rd32(s + GC_ESI) + 4u);
        gcall_in(s, g, sub_7d0cb0, 0x7d0cb0u, 0x7c4269u, self);
        gcall_in(s, g, sub_7c3010, 0x7c3010u, 0x7c426eu, self);
        cw_pass(state, &w, mode, 0x7c4264u, self);
    }
    const uint32_t ret = gpop(s, g);                      /* ret */
    if (w.passes) cw_line("slot wait 0x7C4230", &w, sa2v_plat_mono_us() - w.t0, h, state == sa2v_glue_thread_state(0), ret);
    return memory;
}

/* 0x7CDD00 (usercall EAX = ADXT; called by ADXT_Destroy 0x7CDD70 and 0x7CDD50 inside the ADX lock):
 *     push esi; esi = eax; lock; call 7CDBB0 (stop + wait); unlock; lock; call 7CDC60; unlock; push esi; call 7CD6F0; add esp,4
 *     while ([esi+4Dh] != 0 || [esi+4Ah] != 0) { call 7D0CB0; call 7C3010 }      (no Sleep: a pure spin on the PC)
 *     pop esi; ret */
void *sub_7cdd00(void *state, uint32_t pc, void *memory) {
    (void)pc;
    if (!sw_inited) sw_init();
    if (sa2v_preempt_flag) sa2v_preempt(state);
    uint8_t *s = (uint8_t *)state, *g = (uint8_t *)memory;
    const uint32_t self = 0x7cdd00u;
    sa2v_cur_fn = self;
    const int mode = sa2v_cri_stopwait_mode;
    gpush(s, g, gc_rd32(s + GC_ESI));
    gc_wr32(s + GC_ESI, gc_rd32(s + GC_EAX));
    gcall_in(s, g, sub_7cc9d0, 0x7cc9d0u, 0x7cdd08u, self);
    gcall_in(s, g, sub_7cdbb0, 0x7cdbb0u, 0x7cdd0du, self);
    gcall_in(s, g, sub_7cc9f0, 0x7cc9f0u, 0x7cdd12u, self);
    gcall_in(s, g, sub_7cc9d0, 0x7cc9d0u, 0x7cdd17u, self);
    gcall_in(s, g, sub_7cdc60, 0x7cdc60u, 0x7cdd1cu, self);
    gcall_in(s, g, sub_7cc9f0, 0x7cc9f0u, 0x7cdd21u, self);
    gpush(s, g, gc_rd32(s + GC_ESI)); gcall_in(s, g, sub_7cd6f0, 0x7cd6f0u, 0x7cdd27u, self);
    gc_wr32(s + GC_ESP, gc_rd32(s + GC_ESP) + 4u);
    cw_wait w = {0};
    for (;;) {
        const uint32_t esi = gc_rd32(s + GC_ESI);
        if (GM8(g, esi + 0x4Du) == 0u && GM8(g, esi + 0x4Au) == 0u) break;
        gcall_in(s, g, sub_7d0cb0, 0x7d0cb0u, 0x7cdd41u, self);
        gcall_in(s, g, sub_7c3010, 0x7c3010u, 0x7cdd46u, self);
        cw_pass(state, &w, mode, 0x7cdd3cu, self);
    }
    const uint32_t h = gc_rd32(s + GC_ESI);
    gc_wr32(s + GC_ESI, gpop(s, g));                       /* pop esi */
    const uint32_t ret = gpop(s, g);                      /* ret */
    if (w.passes) cw_line("destroy wait 0x7CDD00", &w, sa2v_plat_mono_us() - w.t0, h, state == sa2v_glue_thread_state(0), ret);
    return memory;
}

void sa2v_cri_stopwait_stats(sa2v_cri_stopwait_st *out) { memcpy(out, (const void *)&st, sizeof *out); }
