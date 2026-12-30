/* SA2V first Vita build of the translated game (title SAVP00011): a port of tools/x87sem/glue/test_glue.c.
 * Allocates the guest window (compact map, one block), loads ux0:data/sa2v/sonic2app.exe (falls back to
 * ux0:data/sa2vdiff/sonic2app.exe), maps the PE, binds imports, patches the IAT, attaches the runtime modules and runs
 * from the PE entry point on the scheduler's 2 MiB main stack. Everything is logged to ux0:data/sa2v/log.txt (append and
 * close per line: a hang or a power-off leaves the last step on the card). A watchdog thread ends the run after N seconds.
 * Settings (optional text file ux0:data/sa2v/run.cfg, one key=value per line): gfx=null|gxm  seconds=N  trace=0|1  trace_from=N
 * (trace=1 writes every import call from call number N on to ux0:data/sa2v/trace.txt, unbuffered so a crash keeps it; ~12 ms/line)
 * The only traps/stops: rt trap (unimplemented import, window fault), glue trap (untranslated function), ExitProcess,
 * entry returned, watchdog. Never force-quits a frozen game: the watchdog logs first and then ends the process itself. */
#include "../../../runtime/gxm/sa2v_pace.h"
#include "../../../runtime/native/sa2v_ui_text.h"
#include "sa2v_rt.h"
#ifdef SA2V_HAVE_BUILD_CFG_H
#include "sa2v_build_cfg.h"   /* generated in the build dir: SA2V_BUILD_TAG (own header so a new tag recompiles only main.c) */
#endif
#ifndef SA2V_BUILD_TAG
#define SA2V_BUILD_TAG "unlabelled"
#endif
#include "sa2v_state.h"
#include "sa2v_pmu.h"
#include "sa2v_sched.h"
#include "sa2v_padscript.h"
#include "sa2v_glue.h"
#include "sa2v_window.h"
#include "sa2v_com.h"
#include "sa2v_input.h"
#include "sa2v_padtick.h"
#include "sa2v_vfs.h"
#include "sa2v_audio.h"
#include "sa2v_mixer.h"
#include "sa2v_d3d9.h"
#include "sa2v_gfx_gxm.h"
#include "sa2v_gfx_thread.h"
#include "../../../runtime/native/sa2v_dsamp.h"
#pragma weak sa2v_dsamp_record   /* diagnostic (SA2V_CPU_DISPLAY_PROFILE) build only */
#pragma weak sa2v_dsamp_report
#include "sa2v_vtxjob.h"
#include "../../../runtime/native/sa2v_cpu_sections.h"
#include "sa2v_plat.h"
#include "sa2v_hangrep.h"
#include "sa2v_corebusy.h"
#include "sa2v_logq.h"
#include "../../../runtime/native/sa2v_relax.h"   /* experimental fidelity-relaxing options (docs/RELAX_OPTIONS.md) */
#include "../../../runtime/native/sa2v_ne.h"      /* native engine: ne_tasks / ne_obj / ne_verify (docs/NATIVE_ENGINE.md) */
#include "../../../runtime/native/sa2v_nshadow.h"   /* ne_shadow: native shadow decals (docs/NATIVE_SHADOWS.md) */
#include "../../../runtime/native/sa2v_gfxprofile.h"   /* gfx_profile -> relax_* mapping */
#include "ablive.h"   /* in-boot A/B: run.cfg ab_live= (docs/LIVE_AB.md) */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <malloc.h>
#include <psp2/display.h>
#include <psp2/kernel/processmgr.h>
#include <malloc.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/appmgr.h>
#include <psp2/power.h>
#include <psp2/gxm.h>
#include <psp2/ctrl.h>
#include <time.h>
int sa2v_plat_stack_report(char *buf, int cap);
#include "../../../runtime/native/sa2v_cri_stopwait.h"   /* CRISTOP line (runtime/native is on the include path too) */
#include "../../../runtime/files/sa2v_files_rt.h"        /* READT lines */
#ifdef SA2V_HAVE_OPTSCREEN
#include "../../../runtime/native/sa2v_optscreen.h"
#include "../../../runtime/native/sa2v_drawdist.h"    /* GAME SETTINGS "Draw distance" row -> sa2v_landtable_dist */
#endif   /* runtime/platform/sa2v_plat_vita.c (memory patch 02) */

int _newlib_heap_size_user = 32 * 1024 * 1024;  /* Wave 47: bumped 24->32 MB (with ANIMRP capped at 12 MB) so Egg Golem/Big Foot/Hot Shot never exhaust C heap & fail GXM res_slot(). Still leaves ~20-40 MB free user RAM. */
unsigned int sceUserMainThreadStackSize = 512 * 1024;

#define ROOT "ux0:data/sa2v"
#define LOGP ROOT "/log.txt"
#define EXE_PRIMARY ROOT "/sonic2app.exe"
#define EXE_FALLBACK "ux0:data/sa2vdiff/sonic2app.exe"
#define GAME_ROOT ROOT "/game"
#define SAVE_ROOT ROOT "/save"

static uint64_t g_t0;
/* lg() runs on several threads (game, loader, sound, GXM). newlib's float formatting (_dtoa_r) is not safe to run
 * concurrently: two Vita dumps (25 Oct 19:40, 27 Oct 16:38 Chao Garden load) faulted inside _dtoa_r under lg().
 * So: integer timestamp, and one lg() at a time (spin lock with a short sleep; logging is rare and short). */
extern volatile int sa2v_fmt_lock;   /* runtime/gxm/sa2v_gfx_gxm.c: shared with the GXM log */
/* format attribute: -Wall checks every lg() call (combo5 2026-10-28: the EXITSEQ line lacked its audio %d argument, so
 * %s read an unwritten stack word and the watchdog faulted in strlen during exit; work/exit-crash/RESULT.md) */
static int g_var_preload, g_io_async, g_var_async, g_var_compile_max, g_shd_prefetch;   /* shader-variant stall fixes (default 0, work/gpuvar/RESULT.md) */
/* log_async=1 (default 0, work/log-async/RESULT.md): lg() formats under the format lock, then only copies the line into a
 * lock-free 32 KB queue (runtime/platform/sa2v_logq.h); the writer thread sa2v_logwr (low priority, cores 1-2) appends
 * batches to log.txt. A producer never touches the card and never waits for a lock the writer holds across a card write.
 * Ring full: before the first presented frame the line is written synchronously (boot keeps every line); in play it
 * is dropped and counted (an "INFO  log_async: N lines dropped" note follows). Exit and fatal paths call log_go_sync():
 * flush (bounded), then synchronous logging as before. log_quiet=1 (default 0): the periodic play lines are cut. */
static int g_lowspace;   /* ux0 nearly full (< 2 GB free): fewer small writes (see the ux0 line at boot) */
static int g_log_async, g_log_quiet, g_log_async_prio = 185; static unsigned g_log_async_cores = 6;
static volatile int g_log_file_lock;                 /* log.txt appends (writer batches, synchronous lines with log_async/io_async) */
static sa2v_logq g_lq; static uint32_t g_lq_mem[8192];   /* 32 KB ring, 4-byte aligned */
static volatile int g_lq_on;                         /* 1: lg() queues (the writer thread runs) */
static SceUID g_lq_thid = -1;
static volatile uint32_t g_lq_busy_since;            /* process time (low 32 bits, us) when the writer's card write began; 0 = idle */
static uint32_t g_lq_sync_full;                      /* boot lines written synchronously because the ring was full */
static const volatile uint32_t *g_lq_frames;         /* presented frames (g_d3.frames, set once the front end exists) */
static SceUID g_log_fd = -1;
static void lg_file(const char *b, int n) {          /* append to log.txt under the file lock (Wave 71B: keep fd open to avoid exFAT GC stalls) */
    while (__sync_lock_test_and_set(&g_log_file_lock, 1)) sceKernelDelayThread(50);
    if (g_log_fd < 0) g_log_fd = sceIoOpen(LOGP, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_APPEND, 0777);
    if (g_log_fd >= 0) {
        if (sceIoWrite(g_log_fd, b, (SceSize)n) < 0) {
            sceIoClose(g_log_fd);
            g_log_fd = sceIoOpen(LOGP, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_APPEND, 0777);
            if (g_log_fd >= 0) sceIoWrite(g_log_fd, b, (SceSize)n);
        }
    }
    __sync_lock_release(&g_log_file_lock);
}
static void lg(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void lg(const char *fmt, ...) {
    char b[600];
    while (__sync_lock_test_and_set(&sa2v_fmt_lock, 1)) sceKernelDelayThread(50);
    const uint64_t us = sceKernelGetSystemTimeWide() - g_t0;
    int n = snprintf(b, sizeof b, "[%3u.%03u] ", (unsigned)(us / 1000000u), (unsigned)(us / 1000u % 1000u));
    va_list ap; va_start(ap, fmt); n += vsnprintf(b + n, sizeof b - (size_t)n - 2, fmt, ap); va_end(ap);
    if (n > (int)sizeof b - 2) n = (int)sizeof b - 2;
    b[n++] = '\n';
    if (sa2v_padscript_gate) { b[n] = 0; sa2v_padscript_note_log(b); }   /* pad_script wait_log / press_until gates */
    if (g_lq_on) {                                   /* log_async: no card I/O on this thread */
        __sync_lock_release(&sa2v_fmt_lock);
        const int q = sa2v_logq_push(&g_lq, b, (uint32_t)n);
        if (q > 0 || (q < 0 && g_lq_frames && *g_lq_frames)) return;   /* queued, or full in play: dropped and counted */
        if (q < 0) g_lq_sync_full++;
        lg_file(b, n);                               /* full during boot (or refused): synchronous, as without log_async */
        return;
    }
    if (g_io_async || g_log_async) {   /* the shared format lock only for formatting: a slow card must not hold the GXM thread's logging */
        __sync_lock_release(&sa2v_fmt_lock);         /* (Vita 2, ab-v2gpu3base1: one gxm.log line waited 3.5 s behind log.txt writes) */
        lg_file(b, n);
        return;
    }
    SceUID fd = sceIoOpen(LOGP, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_APPEND, 0777);
    if (fd >= 0) { sceIoWrite(fd, b, (SceSize)n); sceIoClose(fd); }
    __sync_lock_release(&sa2v_fmt_lock);
}

static void pad_script_log(const char *line) { lg("%s", line); }

/* Runtime-native diagnostics that cannot reach this file's private lg() use
 * this narrow line bridge. Keep their output in the same Vita log. */
void sa2v_gfxdiag_log_line(const char *line) {
    if (line) lg("GFXDIAG %s", line);
}
/* the writer thread (log_async=1): batches of whole lines, one open + write + close per batch (up to 8 KB) */
static void lq_sink(void *u, const char *p, uint32_t n) {
    (void)u;
    __atomic_store_n(&g_lq_busy_since, sceKernelGetProcessTimeLow() | 1u, __ATOMIC_RELAXED);
    lg_file(p, (int)n);
    __atomic_store_n(&g_lq_busy_since, 0u, __ATOMIC_RELAXED);
}
static int logq_writer(SceSize a, void *p) {
    (void)a; (void)p;
    static char batch[8192];
    uint32_t said = 0; int pend = 0;
    for (;;) {
        const uint32_t w = sa2v_logq_service(&g_lq, batch, sizeof batch, lq_sink, NULL, &pend);
        const uint32_t d = __atomic_load_n(&g_lq.dropped, __ATOMIC_RELAXED);
        if (d != said) {                             /* the drop note: integer formatting only, no snprintf on this thread */
            said = d;
            char t[160]; uint32_t k = 0; const uint64_t us = sceKernelGetSystemTimeWide() - g_t0;
            const uint32_t sec = (uint32_t)(us / 1000000u), ms = (uint32_t)(us / 1000u % 1000u);
            t[k++] = '[';
            if (sec < 100) t[k++] = ' ';
            if (sec < 10) t[k++] = ' ';
            k += sa2v_logq_u32(t + k, sec); t[k++] = '.';
            if (ms < 100) t[k++] = '0';
            if (ms < 10) t[k++] = '0';
            k += sa2v_logq_u32(t + k, ms);
            static const char a1[] = "] INFO  log_async: ", a2[] = " lines (", a3[] = " bytes) dropped so far (ring full)\n";
            memcpy(t + k, a1, sizeof a1 - 1); k += sizeof a1 - 1; k += sa2v_logq_u32(t + k, d);
            memcpy(t + k, a2, sizeof a2 - 1); k += sizeof a2 - 1; k += sa2v_logq_u32(t + k, __atomic_load_n(&g_lq.dropped_bytes, __ATOMIC_RELAXED));
            memcpy(t + k, a3, sizeof a3 - 1); k += sizeof a3 - 1;
            lq_sink(NULL, t, k);
        }
        if (!w) sceKernelDelayThread(pend ? 2000 : 100000);   /* Wave 71B: 100 ms idle poll coalesces batches & avoids SD2Vita exFAT thrash */
    }
    return 0;
}
static void logq_start(void) {
    if (!g_log_async) return;
    sa2v_logq_init(&g_lq, g_lq_mem, sizeof g_lq_mem);
    const int mask = (int)((g_log_async_cores & 7u) << 16);   /* bit i = user core i; default cores 1-2 (never core 0's game thread) */
    g_lq_thid = sceKernelCreateThread("sa2v_logwr", logq_writer, g_log_async_prio, 0x4000, 0, mask, NULL);
    const int r = g_lq_thid >= 0 ? sceKernelStartThread(g_lq_thid, 0, NULL) : g_lq_thid;
    if (g_lq_thid >= 0 && r >= 0) { __sync_synchronize(); g_lq_on = 1; }
    lg("INFO  log_async %d: writer thread sa2v_logwr prio %d cores %#x ring %u KB -> %#x (%s)", g_log_async, g_log_async_prio,
       g_log_async_cores & 7u, (unsigned)(sizeof g_lq_mem >> 10), (unsigned)r, g_lq_on ? "lg() queues, batches to log.txt" : "FAILED: synchronous logging");
}
/* wait until every line queued so far reached the card (1) or the timeout passed (0) */
static int logq_flush(uint32_t timeout_us) {
    if (g_lq_thid < 0) return 1;
    const uint32_t mark = sa2v_logq_mark(&g_lq); const uint64_t t0 = sceKernelGetSystemTimeWide();
    while (!sa2v_logq_flushed(&g_lq, mark)) {
        if (sceKernelGetSystemTimeWide() - t0 >= timeout_us) return 0;
        sceKernelDelayThread(1000);
    }
    return 1;
}
/* exit and fatal paths: flush what is queued (bounded), then log synchronously as without log_async. A writer stuck in
 * a card write keeps the file lock: the synchronous lines then wait for it, exactly as every line did before. */
static void log_go_sync(const char *why, uint32_t timeout_us) {
    if (!g_lq_on) return;
    const uint64_t t0 = sceKernelGetSystemTimeWide();
    const int ok = logq_flush(timeout_us);
    g_lq_on = 0; __sync_synchronize();
    if (ok) logq_flush(200000u);                     /* a producer that saw g_lq_on = 1 a moment ago */
    lg("INFO  log_async: %s: queue flush %s after %.1f ms; %u lines queued, %u written in %u batches, %u dropped (%u bytes), %u boot lines synchronous (ring full); later lines synchronous",
       why, ok ? "done" : "TIMEOUT", (sceKernelGetSystemTimeWide() - t0) / 1000.0, g_lq.pushed, g_lq.written, g_lq.batches, g_lq.dropped, g_lq.dropped_bytes, g_lq_sync_full);
}
/* the hang reporter (runtime/platform/sa2v_hangrep.c, weak references): the queue's state in each HANG header, and a
 * priority boost of the writer while frames are stopped (spinning threads must not starve the last lines before a hang) */
int sa2v_logq_diag(uint32_t *pending, uint32_t *dropped, uint32_t *busy_ms) {   /* 0 = log_async off (nothing printed) */
    if (g_lq_thid < 0) return 0;
    const uint32_t bs = __atomic_load_n(&g_lq_busy_since, __ATOMIC_RELAXED);
    *pending = sa2v_logq_pending(&g_lq);
    *dropped = __atomic_load_n(&g_lq.dropped, __ATOMIC_RELAXED);
    *busy_ms = bs ? (sceKernelGetProcessTimeLow() - bs) / 1000u : 0;
    return 1;
}
int sa2v_logq_hang(int hung) {
    if (g_lq_thid < 0) return -1;
    return sceKernelChangeThreadPriority(g_lq_thid, hung ? 100 : g_log_async_prio);   /* 100: below the mixer (96), above the sound threads (160) */
}
static void mk(const char *p) { sceIoMkdir(p, 0777); }
/* Diagnostic-only callbacks are linked by SA2V_CPU_CALLBACK_PROFILE. Normal builds have no call wrapper. */
extern void sa2v_cpu_callbacks_start(void) __attribute__((weak));
extern void sa2v_cpu_callbacks_dump(void (*sink)(const char *)) __attribute__((weak));
extern void sa2v_snd_prof_dump(void (*sink)(const char *)) __attribute__((weak));   /* SA2V_SND_PROFILE builds */
extern void sa2v_obj_prof_dump(void (*sink)(const char *)) __attribute__((weak));   /* SA2V_OBJ_WRAP_PROFILE builds */
extern void sa2v_lock_prof_dump(void (*sink)(const char *)) __attribute__((weak));   /* SA2V_LOCK_PROFILE builds */
#ifdef SA2V_AUD2_TRACE   /* audio redesign validation trace (runtime/native/sa2v_aud2_trace.c, AUD2T lines); diagnostic builds only */
extern void sa2v_aud2_trace_dump(void (*sink)(const char *));
extern void sa2v_aud2_trace_tick(void (*sink)(const char *));
extern void sa2v_aud2_trace_frame(void);
extern void sa2v_aud2_trace_reset(void);
#endif
extern void sa2v_sonic_prof_dump(void (*sink)(const char *)) __attribute__((weak));   /* SA2V_SONIC_PROFILE builds */
static void cpu_callback_line(const char *line) { lg("%s", line); }
void sa2v_lbk_log(const char *l) { lg("%s", l); }   /* sa2v_landbake.c's messages */
/* run.cfg / ab_live cpk_cache (runtime/native/sa2v_chunkpkt.c): the mode plus the reports of every guest heap free and ReadFile destination */
static void cpk_cache_set(int v) {
    extern void sa2v_cpk_cache_set(int); extern void sa2v_cpk_wr_range(uint32_t, uint32_t);
    extern void (*volatile sa2v_heap_cpk_hook)(uint32_t, uint32_t); extern void (*volatile sa2v_files_cpk_hook)(uint32_t, uint32_t);
    sa2v_cpk_cache_set(v);
    sa2v_heap_cpk_hook = v ? sa2v_cpk_wr_range : NULL; sa2v_files_cpk_hook = v ? sa2v_cpk_wr_range : NULL;
}
/* AUD2 / AUD2M / AUD2NF lines come from the own-core audio thread (sa2v_aud2_log_sink). Since 2026-10-28 (freeze helper,
 * work/audio-freeze/RESULT.md) that thread no longer writes the log itself: lg() takes sa2v_fmt_lock and does three
 * file-system calls on ux0, i.e. the audio thread could stall behind the memory card or hold the log lock while it is
 * preempted. The sink copies the line into this ring (no lock, no I/O); the watchdog prints it at its next tick
 * (<= 0.5 s later, with the watchdog's timestamp). A full ring drops the line and counts it. */
#define A2Q_N 16u
static char g_a2q[A2Q_N][400]; static uint32_t g_a2q_ready[A2Q_N], g_a2q_head, g_a2q_tail, g_a2q_drops;
static void aud2_log_sink(const char *line) {   /* any thread (normally only the audio thread) */
    uint32_t h = __atomic_load_n(&g_a2q_head, __ATOMIC_RELAXED);
    do { if (h - __atomic_load_n(&g_a2q_tail, __ATOMIC_ACQUIRE) >= A2Q_N) { __atomic_fetch_add(&g_a2q_drops, 1u, __ATOMIC_RELAXED); return; } }
    while (!__atomic_compare_exchange_n(&g_a2q_head, &h, h + 1u, 0, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED));
    char *d = g_a2q[h % A2Q_N]; size_t n = strlen(line); if (n > sizeof g_a2q[0] - 1) n = sizeof g_a2q[0] - 1;
    memcpy(d, line, n); d[n] = 0;
    __atomic_store_n(&g_a2q_ready[h % A2Q_N], h + 1u, __ATOMIC_RELEASE);
}
static void aud_diag_sink(const char *line) { lg("%s", line); }
static void aud2_log_flush(void) {               /* the watchdog (single consumer) */
    { extern void sa2v_aud_diag_drain(void (*)(const char *)); sa2v_aud_diag_drain(aud_diag_sink); }
    static uint32_t drops_said;
    for (;;) {
        const uint32_t t = g_a2q_tail;
        if (t == __atomic_load_n(&g_a2q_head, __ATOMIC_ACQUIRE) || __atomic_load_n(&g_a2q_ready[t % A2Q_N], __ATOMIC_ACQUIRE) != t + 1u) break;
        lg("%s", g_a2q[t % A2Q_N]);
        __atomic_store_n(&g_a2q_tail, t + 1u, __ATOMIC_RELEASE);
    }
    const uint32_t d = __atomic_load_n(&g_a2q_drops, __ATOMIC_RELAXED);
    if (d != drops_said) { drops_said = d; lg("INFO  aud2 log ring: %u lines dropped so far", d); }
}
/* CRI ADX stop-and-wait (runtime/native/sa2v_cri_stopwait.c): one line when stops waited since the last tick */
static void cristop_log(void) {
    sa2v_cri_stopwait_st c; sa2v_cri_stopwait_stats(&c);
    static uint32_t said;
    if (c.waited == said) return;
    said = c.waited;
    lg("CRISTOP calls %u (main %u), waited %u, passes %llu (max %llu), yields %llu, wait %.1f ms total, max %.2f ms, >=50 ms %u | last h %#x %u passes %.2f ms",
       c.calls, c.calls_main, c.waited, (unsigned long long)c.passes, (unsigned long long)c.max_passes, (unsigned long long)c.yields,
       (double)c.wait_us / 1000.0, (double)c.max_wait_us / 1000.0, c.over_50ms, c.last_handle, c.last_passes, (double)c.last_wait_us / 1000.0);
}
/* per-read timing (run.cfg read_timing=MS, runtime/files/sa2v_files.c): callers whose reads changed, and new slow reads */
static void readt_log(void) {
    extern int sa2v_read_timing_ms;
    if (sa2v_read_timing_ms <= 0) return;
    const sa2v_read_timing *r = &sa2v_read_timing_st;
    static uint32_t said_n[SA2V_RT_CALLERS], said_slow;
    for (unsigned i = 0; i < SA2V_RT_CALLERS; i++) {
        const sa2v_read_timing_caller *c = &r->c[i];
        const uint32_t n = c->n;
        if (!n || n == said_n[i]) continue;
        said_n[i] = n;
        lg("READT caller %#x: %u reads, %llu KB, %.1f ms total (read %.1f), mean %.2f ms, max %.2f ms, last t%u",
           c->caller, n, (unsigned long long)(c->bytes >> 10), (double)c->us / 1000.0, (double)c->read_us / 1000.0,
           (double)c->us / 1000.0 / n, (double)c->max_us / 1000.0, c->last_slot);
    }
    const uint32_t sn = __atomic_load_n(&r->slow_n, __ATOMIC_ACQUIRE);
    if (sn - said_slow > SA2V_RT_SLOW) said_slow = sn - SA2V_RT_SLOW;
    for (; said_slow < sn; said_slow++) {
        const sa2v_read_timing_slow *w = &r->slow[said_slow % SA2V_RT_SLOW];
        lg("READT slow #%u: caller %#x t%u %u bytes %.1f ms (read %.1f ms) at %u ms", said_slow + 1u, w->caller, w->slot, w->bytes,
           w->total_us / 1000.0, w->read_us / 1000.0, w->at_ms);
    }
}
/* final-menuret r5: kept .adx descriptors (runtime/files/sa2v_vfs.c, run.cfg adx_keep) */
static void vfskeep_log(void) {
    static uint32_t said = ~0u;
    const sa2v_vfs_keep_st k = sa2v_vfs_keep_stats;
    if (k.kept + k.reused + k.evicted == said) return;
    said = k.kept + k.reused + k.evicted;
    lg("VFSKEEP adx_keep %d: kept %u, reopened from a kept descriptor %u, evicted %u", sa2v_vfs_adx_keep, k.kept, k.reused, k.evicted);
}
static void mods_log(const char *line) { lg("MODS  %s", line); }
static void loadwait_log(const char *line) { lg("LOADWAIT %s", line); }
static void cristop_wait_log(const char *line) { lg("%s", line); }   /* final-menuret r2: CRISTOP wait lines (sa2v_cri_stopwait.c) */
static void d3d9_diag_log(const char *line) {   /* QUADDIAG lines run to ~900 chars, lg() keeps ~580: split, "+" marks a continuation */
    size_t n = strlen(line);
    for (size_t o = 0; o < n; o += 500) lg("%s%.500s", o ? "+ " : "", line + o);
}
static void optscreen_log(const char *line) { lg("OPTS  %s", line); }
static uint32_t fpscr_bits(void) { uint32_t v; __asm__ volatile("vmrs %0, fpscr" : "=r"(v)); return v; }

/* the glue allocates each thread's register state with calloc(1, 4096): Remill's State holds 16-byte-aligned members */
void *__real_calloc(size_t, size_t);
void *__wrap_calloc(size_t n, size_t s) {
    if (n * s == SA2V_GLUE_STATE_BYTES) { void *p = memalign(16, SA2V_GLUE_STATE_BYTES); if (p) memset(p, 0, SA2V_GLUE_STATE_BYTES); return p; }
    return __real_calloc(n, s);
}

/* ------------------------------------------------------------------------------------------------ settings */
static int g_dsamp;   /* run.cfg dsamp= */
static void dsamp_dump(const char *tag);
static volatile int g_ds_stop;   /* set at exit: the sampler stops recording */
static char g_gfx[8] = "null"; static unsigned g_seconds = 30; static int g_trace; static unsigned g_trace_from; static int g_audio = 1; static unsigned g_crash_at; static int g_noguest; static unsigned g_shot_every; static unsigned g_rec_mb = 300; static int g_native = 1; static int g_white_tex; static unsigned g_prof_from; static int g_thunk_prof; static int g_finish = 0; static int g_frameskip, g_frameskip_max = 4, g_frame_pace; static int g_rt_finish, g_no_defer_clear; static int g_widescreen = 1; static uint32_t g_parallel;   /* overlap CPU and GPU: intro 6.2 -> 8.2 frames/s (PERFORMANCE.md) */ static unsigned g_frames_at_prof; static int g_nowindow; static int g_log_ui_draws = 0;   /* diagnostics off by default (review 2026-10-27); run.cfg log_ui_draws=1 enables */
static int g_fast_pipe = 1, g_ub_memcpy = 1, g_incr_consts = 1, g_tex_cache = 1; static unsigned g_gxm_stat = 600;   /* renderer per-draw savings (runtime/gxm/README.md), 0 = old path */
static int g_snd_core, g_own_prio; static unsigned g_main_cores;   /* run.cfg own_prio= (own-core sound threads' priority), main_cores= (pin the main thread; bit i = core i) */
static unsigned g_native_cores = 6;   /* run.cfg native_cores= (0 = off): baton threads run their native sections (file reads) off the baton core (work/audio-freeze/RESULT.md) */
static int g_native_boost;   /* run.cfg native_boost=N (default 0 = off): baton threads run their native sections N priority steps above their own, on the baton core only (work/livelock2/RESULT.md) */
static unsigned g_own_cores = 6, g_baton_cores = 1, g_own_spin = 2000; static uint32_t g_own[8] = {0x784760u, 0x7c58b0u, 0x853192u, 0x7dae50u}; static int g_nown = 4;   /* snd_core=1: sound & CRI async I/O threads on their own cores (Wave 44: +0x7dae50u off Core 0 baton) */
/* run.cfg own_core_of=VA:CORE[,VA:CORE...] / own_prio_of=VA:PRIO[,...] (default none = every own thread on own_cores /
 * own_prio as before): place one own thread (by its real start routine VA, as in own=) on one user core 0..3 (core 3 works
 * here, unlike own_cores whose bit 3 is ignored) and/or give it its own priority. own_diag=1: OWNT lines (core per wake,
 * migrations, longest run, late Sleep resumes) every 10 s. */
typedef struct { uint32_t va; int v; } own_kv;
static own_kv g_own_core_of[8] = { { 0x7c58b0u, 1 }, { 0x7dae50u, 2 } }, g_own_prio_of[8] = { { 0x7c58b0u, 156 }, { 0x7dae50u, 159 } }; static int g_n_own_core_of = 2, g_n_own_prio_of = 2, g_own_diag; static int g_rl_fast = 1, g_rl_diag, g_rl_wait_release;   /* Wave 41+43+44+71B: 0x7c58b0 Core 1 prio 156, 0x7dae50 Core 2 prio 159 (above gxm_submit 160) */
/* run.cfg cri_own=MASK (branch audio-wait; default unset = the threads keep their start kind): bit 0 = the CRI ADX FS server
 * 0x7C5910, bit 1 = the Sofdec idle server 0x7C53F0 run as own threads on user core cri_own_core (default 3) at priority
 * cri_own_prio (default 170), off core 0, so the main thread no longer yields its core to them (BENCH main_cs_yield_wait /
 * other_baton_threads, docs/PLAN_B.md row 5). A bit that is 0 makes that thread a baton thread (overrides own= for these two).
 * Applied by the threads themselves at their next block (sa2v_sched_request_kind), so it is also an ab_live switch
 * (ab_live=cri_own=0/3). AWAIT lines at every change: underruns and the core-0 wait counters since the previous change. */
static int g_cri_own = 3, g_cri_own_core = 2, g_cri_own_prio = 159;   /* Wave 41: prio 159 (above gxm_submit 160, below colljob 158 / audio 96) eliminates 7-9 ms Core-2 CRI priority inversion on ADX refills */
static void cri_own_tick(void);

static int parse_kv_list(const char *q, own_kv *kv, int max) {
    int n = 0;
    while (*q && n < max) { char *e; const uint32_t va = (uint32_t)strtoul(q, &e, 0); if (*e != ':') break;
        q = e + 1; const long v = strtol(q, &e, 0); kv[n].va = va; kv[n].v = (int)v; n++; if (*e != ',') break; q = e + 1; }
    return n;
}
static int g_gpustat_set;   /* bit 0: run.cfg gpustat= given, bit 1: gxm_stat= given (log_quiet keeps an explicit value) */
static unsigned g_gpustat = 120, g_main_spf, g_rt_spf, g_param_kb;
static unsigned g_pool_mb = 48;   /* run.cfg pool_mb (pt28 R1: default 48 = the pt122 / PT5 card value; the ov26 run.cfg lineage had dropped the key and the menus stuttered again with 40) */
static unsigned g_main_stack_kb = 2048, g_guest_stack_kb = 384, g_ring_kb;   /* memory (tools/mem): host stacks (measured high water main 11K, guests <= 8K), UP ring slice */ static int g_rt_prebuild, g_rt_tiled, g_scene_merge, g_depth_keep, g_half_res; static unsigned g_mask_res; static int g_mask_fmt8, g_ps_nopow, g_shark_opt = -1, g_shark_fast, g_ld_after_vfs;   /* shadow-mask surface size / format (sa2v_gfx_gxm.h) */
static void gpustat_sink(const char *line);
static unsigned g_dispstat;   /* run.cfg dispstat=N (diagnostic): one DISPSTAT summary line every N seconds (per drawn frame: state-setter repeats, top COM calls)
 */
static unsigned g_samp_spike;   /* run.cfg samp_spike=N (with prof_from): the 1 ms sampler keeps only samples of frames over N ms (PROF / DSAMP tables = spike frames only; SAMPSPIKE line) */
static void spk_commit(uint32_t iv_us);
static unsigned g_spike_ms;   /* run.cfg spike_ms= (SPIKE lines: per-frame section split, needs cpu_sections=1) */
/* 2026-11-27 dips (docs/DIPS.md): run.cfg hitch_log=N (HITCH line per frame over N ms + HITCHSUM counters every 10 s, any build), rl_hold_diag=1 (RLHOLD: runtime calls that hold the
 * runtime lock >= 5 ms), rl_handoff=US (baton thread lets a kernel-sleeping own thread take the runtime lock first, waits <= US us; RLWAIT / RLHANDOFF counters) */
static unsigned g_hitch_ms, g_rl_handoff; static int g_rl_hold, g_lock_release, g_dll_preload, g_vfs_index, g_vfs_index_persist, g_vfs_index_prio;
static uint32_t g_hs_n[5], g_hs_win[5]; static uint64_t g_hs_sum_over33_us; static uint32_t g_hs_max_us, g_hs_max_at_s, g_hs_frames, g_hs_lines;   /* >100/>250/>500/>1000/>2000 ms frames */

static int g_pmerge;   /* run.cfg particle_merge= (docs/PMERGE.md) */
static int g_cdw_cull = -1;   /* run.cfg cdw_cull= (-1: not given, the chunkdraw bit as configured) */
static int g_pipe_any_prim, g_lvl_cache, g_defer_release, g_fe_fast;   /* g_fe_fast: run.cfg d3d_fe_fast= (docs/FE_PERDRAW.md; 0 off, 1 on, 2 check) */   /* per-draw switches (runtime/gxm/README.md) */
static int g_imp_map;
static int g_boot_stage = -1, g_boot_char = -1, g_boot_mission = 1;   /* TEST ONLY boot_stage= (runtime/native/sa2v_bootstage.c) */
static int g_gxm_plock;   /* run.cfg gxm_plock= (sa2v_gfx_thread_cfg.plock) */
static int g_gxm_thread, g_gxm_thread_core = 2, g_gxm_thread_verify, g_gxm_delta = 1; static unsigned g_gxm_thread_kb = 1024, g_gxm_thread_batch = 64, g_gxm_thread_spin = 2000, g_gxm_thread_ahead = 1, g_gxm_thread_stack_kb = 512; static sa2v_gfx_thread *g_gxt;   /* GXM submission thread (runtime/gxm/sa2v_gfx_thread.c) */
static int g_spin_lv[32], g_spin_n; static unsigned g_spin_v[32];   /* run.cfg gxm_spin_stages: per-level submit-thread spin */
static void gxt_park_release(void) { if (g_gxt) sa2v_gfx_thread_owner_release(g_gxt); }   /* glue park hook (gxm_plock=1) */
static int g_ps_ivar_live = 1;   /* wj-gpu: ps_ivar_live=0|1 (whole run) and live A/B key ps_ivar_live=0/1 (sa2v_gxm_set_ivar_live) */
static int g_ps_ivar, g_vs_prune, g_diag_frag, g_diag_noraster, g_diag_nodraw;   /* graphics brief G1/G6/G7 */
static int g_bb_alpha;                                     /* GPU pixel study P3: back-buffer colour mask 7 -> 15 (default 0) */
static int g_optscreen = 1, g_force_shadows = -1;   /* LiveArea options screen: 0 never, 1 when launched from OPTIONS (or Triangle held), 2 always (test), 3 also when options.cfg is missing; force_shadows= beats options.cfg (A/B tests) */
static int g_gfx_profile;
static int g_bfly_nat_expl, g_bfly_by_prof;   /* bfly_nat set in run.cfg / switched on by the Performance profile (relax_bfly needs it) */
static unsigned g_rx_explicit;   /* GFXP_X_*: relax keys / shadows set explicitly in run.cfg (override gfx_profile) */
static int g_gfxp_run = 0, g_gfxp_force = -1;   /* run.cfg gfx_profile= / force_gfx_profile= (force beats options.cfg) */
static int g_force_landtable_dist = -1;   /* run.cfg force_landtable_dist=N (units; beats options.cfg draw_dist=, A/B tests) */
static int g_hud_corners = 1, g_hud_delta = 36;   /* HUD toward the screen corners (build/widescreen/sa2v_hud.c -> runtime/d3d9/sa2v_hud.c) */
static int g_tex_source_diag;                     /* bounded DXT texture source/call-site trace for pickup HUD diagnosis */
static char g_pad_script[200];
static void pad_script_log(const char *line);   /* run.cfg pad_script= */
static int g_pad_per_tick;   /* run.cfg pad_per_tick=1: one pad sample per logic tick (docs/FIDELITY_TICK.md; default 0 until A/B'd) */
static int g_pad_real = 1;   /* run.cfg pad_real=0: TEST ONLY, real pad ignored once the level runs (docs/INPUT_AUDIT.md) */
static float g_tele_xyz[3]; static unsigned g_tele_s, g_tele_n; static int g_tele_roty, g_tele_rot; static float g_tele_camxyz[3]; static int g_tele_cam;   /* teleport_cam=X:Y:Z: the camera position SHOTPOS printed, set with the player (the camera does not follow a far teleport in every stage) */   /* run.cfg teleport_at=SECONDS:X:Y:Z (TEST ONLY, rv2fgap 2026-12-05): player 1's position (+0x14) set for teleport_n frames (default 5) */
static unsigned g_bench_from = 30; static int g_bench_route;   /* benchmark: BENCH lines (always on) and the scripted pad route (run.cfg bench_route=) */
static int g_upload_dedup = 1, g_upload_borrow = 1;   /* hot whole ARGB texture uploads (Black Market): upload_dedup=0 re-uploads unchanged ones, 2 also fingerprints lent ones; upload_borrow=0 copies instead of lending the store to the GXM thread (runtime/d3d9/sa2v_upload_cache.h) */
static void samp_dump(void);
/* exit sequence (finish, work/exit-hang/RESULT.md): run.cfg exit_seq=0 = the old exit (park guest threads 300 ms, exit) */
static int g_exit_seq = 1; static SceUID g_main_thid = -1;
int sa2v_audio_vita_stop(uint32_t timeout_us);
static int g_vtx_pool, g_vtx_pool_core = 2, g_vtx_pool_prio, g_vtx_pool_spin = -1;   /* run.cfg vtx_pool= 0 single worker, 1 scheduler, 2 = second worker on vtx_pool_core (sa2v_vtxjob.c worker pool) */
static int g_cj_core = 2, g_cj_prio = 158, g_cj_spin = 50000;   /* Wave 18: core 2 prio 158 (verified 0.0 us wait on DL/SH/AM); run.cfg coll_job_core= / _prio= / _spin= (runtime/native/sa2v_colljob.c) */
static int g_vtx_jobs, g_vtx_jobs_core = 3, g_vtx_jobs_prio = 180, g_vtx_jobs_spin = -1;   /* run.cfg vtx_jobs= (0 off, 1 on) + _core / _prio / _spin (runtime/native/sa2v_vtxjob.h) */
static int g_clock_probe, g_clock_probe_at = 60;   /* run.cfg clock_probe= (0 off, 1 boot, 2 boot + in-game pass on core 3) / clock_probe_at= s: READ-ONLY clocks + memory MB/s (runtime/native/sa2v_clockprobe.c) */
void sa2v_clockprobe_boot(int mode, int late_at_s, void (*sink)(const char *));
static unsigned g_ptrace_from_s, g_ptrace_n, g_ptrace_f;   /* run.cfg player_trace=FROM_S,N (TEST ONLY): N PTRACE lines, one per frame, from FROM_S s */
static unsigned g_core_busy;   /* run.cfg core_busy=N: COREBUSY line every N s (runtime/platform/sa2v_corebusy.h, work/corebusy/RESULT.md); 0 = off */
static unsigned g_freeze_exit;   /* run.cfg freeze_exit=S: no new presented frame for S s (from boot) -> log + clean self-exit (test runs; 0 = off) */
static unsigned g_hang_ms, g_hang_arm = 600; static int g_hang_unstick, g_hang_kinfo = 1;   /* run.cfg hang_report= / hang_arm_frames= / hang_unstick= / hang_kinfo= (diagnostics, default off) */
void sa2v_audio_vita_jitter(uint32_t *underruns, uint32_t *dropped_frames, uint32_t *max_pre_ms);
extern int (*sa2v_glue_parallel)(unsigned thread);
extern uint32_t sa2v_glue_par_enters, sa2v_glue_par_leaves;
#ifdef SA2V_PLM_BENCH
static char g_plm_bench[256]; static int g_plm_frames = 300;
#endif
/* pt5-native defaults (docs/PT5_NATIVE.md): the exact (bit- or image-exact) native engines are ON unless run.cfg says otherwise; every key below keeps its own
 * run.cfg switch and ab_live registration. run.cfg `pt5_native=0` restores the old all-off defaults (baseline / A-B cfgs that list their keys explicitly).
 * Visual / non-critical-simulation changes (ne_shadow, ne_chao 3 / 131, relax_*, ne_ptcl_sort 2) are NOT here: they belong to the Graphics Profile
 * (runtime/native/sa2v_gfxprofile.h). Not on by default: ne_ptcl_merge / ne_env (one open canonical-frame difference), fastr24 (PT5 decision 2026-11-21: Vita self-test on DL only and its lean twin bodies have no PGO training data: post-PT5 candidate), nce_pass (no gain),
 * ne_cam / hunt2 / cam_glue / rq_up bits 1-2 (no gain, code compiled out or off; rq_up bit 16 is on for mt_ptcl, see native-int4 below). native-int2 additions: see docs/INT2_RELEASE.md (ne_skin, pipe_prio, nl_walk 1, nl_light, nl_chain stay off; nl_walk 2 is Performance-profile). */
static int g_pt5_native = 1;
static void pt5_native_defaults(void) {
    sa2v_ne_set_tasks(1);                      /* native task system (object pass + display walk): VERIFIED Vita verify 99,229 calls 0 mismatches, SH +2.3 % */
    sa2v_ne_set_obj(0x00FFFFEFu);              /* Wave 67: native objects bits 0..23 minus bit 4 camera */
    { extern int sa2v_wq __attribute__((weak)); if (&sa2v_wq) sa2v_wq = 7; }   /* lean ClipObject + CheckDistance + SET mirror: VERIFIED DL +2.94 % */
    { extern int sa2v_set_nat __attribute__((weak)); if (&sa2v_set_nat) sa2v_set_nat = 3; }   /* Wave 67B: default native SET spawner on (matches run.cfg) */
    { extern int sa2v_nce_mode __attribute__((weak)); if (&sa2v_nce_mode) sa2v_nce_mode = 1; }
    { extern int sa2v_nce_chain __attribute__((weak)); if (&sa2v_nce_chain) sa2v_nce_chain = 1; }
    { extern int sa2v_nce_walk __attribute__((weak)); if (&sa2v_nce_walk) sa2v_nce_walk = 1; }
    { extern int sa2v_nce_probe __attribute__((weak)); if (&sa2v_nce_probe) sa2v_nce_probe = 1; }
    { extern int sa2v_nce_l730 __attribute__((weak)); if (&sa2v_nce_l730) sa2v_nce_l730 = 1; }
    { extern int sa2v_nce_cup __attribute__((weak)); if (&sa2v_nce_cup) sa2v_nce_cup = 1; }
    { extern int sa2v_mtx_fuse __attribute__((weak)); if (&sa2v_mtx_fuse) sa2v_mtx_fuse = 1; }   /* fused matrix chain in the DL display roots 0x647CA0 / 0x6475A0 / 0x640730 (ov26-int7): Vita A/B +2.52 % DL sig, verify 332k calls 0 mismatches */
    { extern int sa2v_nce_ca20n __attribute__((weak)); if (&sa2v_nce_ca20n) sa2v_nce_ca20n = 1; }
    { extern int sa2v_nce_lfn __attribute__((weak)); if (&sa2v_nce_lfn) sa2v_nce_lfn = 1; }   /* "best5": NCE chunk engine DL +10.9..11.6 % VERIFIED; ca20n / lfn host-verified, Vita number pending */
    { extern int sa2v_ne_ptcl __attribute__((weak)); if (&sa2v_ne_ptcl) sa2v_ne_ptcl = 1; }   /* native sprite-particle pass (needs particle_nat=1): AM +8.2 % VERIFIED */
    { extern int sa2v_ne_ptcl_sort __attribute__((weak)); if (&sa2v_ne_ptcl_sort) sa2v_ne_ptcl_sort = 3; }   /* image-exact reorder across non-overlapping quads: AM +2.75 % VERIFIED */
    { extern int sa2v_far30; sa2v_far30 = 4; }   /* rv1214ad: staggered steady 30 Hz far tasks (Jamal approved) */
    { extern int sa2v_far30_dist; sa2v_far30_dist = 250; }
    { extern int sa2v_obj_world __attribute__((weak)); if (&sa2v_obj_world) sa2v_obj_world = 2; }   /* rv1214ad: cross-copy static object world merger */
    { extern int sa2v_chao_dw __attribute__((weak)); if (&sa2v_chao_dw) sa2v_chao_dw = 14; }        /* rv1214ad: 100% native Chao display walker + mesh/light */
    { extern int sa2v_anim_replay __attribute__((weak)); if (&sa2v_anim_replay) sa2v_anim_replay = 1; }
    { extern int sa2v_ar_v2 __attribute__((weak)); if (&sa2v_ar_v2) sa2v_ar_v2 = 1; }
    { extern int sa2v_anim_replay_b __attribute__((weak)); if (&sa2v_anim_replay_b) sa2v_anim_replay_b = 0; }
    { extern int sa2v_anim_replay_c __attribute__((weak)); if (&sa2v_anim_replay_c) sa2v_anim_replay_c = 0; }
    { extern int sa2v_bfly_batch __attribute__((weak)); if (&sa2v_bfly_batch) sa2v_bfly_batch = 1; }
    { extern int sa2v_sensor_cache __attribute__((weak)); if (&sa2v_sensor_cache) sa2v_sensor_cache = 1; }
    { extern int sa2v_dfj_hunt __attribute__((weak)); if (&sa2v_dfj_hunt) sa2v_dfj_hunt = 1; }
    { extern int sa2v_land_mt __attribute__((weak)); if (&sa2v_land_mt) sa2v_land_mt = 1; }
    { extern int sa2v_land_merge __attribute__((weak)); if (&sa2v_land_merge) sa2v_land_merge = 2; }
    { extern int sa2v_gfx_tex_bilin; sa2v_gfx_tex_bilin = 1; }
    g_mask_fmt8 = 1;
    g_mask_res = 256;           /* Wave 45: 256x256 U8_R tiled real silhouette masks (4x fewer tiles on 4-mask SH/AM views) */
    g_rt_prebuild = 24;
    g_rt_tiled = 1;
    g_bb_alpha = 1;             /* Wave 45: restores SGX HSR (-2.0..-3.7 ms GPU) on retail boots too */
    g_ps_ivar = 1;
    g_vs_prune = 1;
    g_var_async = 1;
    g_io_async = 1;
    g_var_preload = 0;          /* Wave 45b: keep 0 (50 flooded ux0: with 300 shader reads during boot; shd_stage + ld_submit_hi handles per-stage shaders in ~0.3s) */
    g_ld_after_vfs = 1;
    { extern int sa2v_gfx_bcull; sa2v_gfx_bcull = 1; }   /* Wave 45: exact Core-2 frustum box cull (SH: -38% draws/f!) */
    { extern int sa2v_ncx_gxt; sa2v_ncx_gxt = 1; }
    { extern int sa2v_shd_job __attribute__((weak)); if (&sa2v_shd_job) sa2v_shd_job = 1; }
    { extern int aud2m_fast __attribute__((weak)); if (&aud2m_fast) aud2m_fast = 1; }
    { extern int sa2v_audio_sjnat __attribute__((weak)); if (&sa2v_audio_sjnat) sa2v_audio_sjnat = 15; }
    { extern int aud2m_rvskip __attribute__((weak)); if (&aud2m_rvskip) aud2m_rvskip = 1; }
    { extern uint32_t aud2m_gate __attribute__((weak)); if (&aud2m_gate) aud2m_gate = 193u; }
    { extern int sa2v_vtx_nocopy __attribute__((weak)); if (&sa2v_vtx_nocopy) sa2v_vtx_nocopy = 1; }
    { extern int sa2v_gfx_dfast __attribute__((weak)); if (&sa2v_gfx_dfast) sa2v_gfx_dfast = 1; }
    { extern int sa2v_ncx_t23 __attribute__((weak)); if (&sa2v_ncx_t23) sa2v_ncx_t23 = 1; }
    { extern int sa2v_rv2f_gap __attribute__((weak)); if (&sa2v_rv2f_gap) sa2v_rv2f_gap = 15; }
    { extern int sa2v_sh_pre __attribute__((weak)); if (&sa2v_sh_pre) sa2v_sh_pre = 1; }
    { extern int sa2v_sh_spr __attribute__((weak)); if (&sa2v_sh_spr) sa2v_sh_spr = 1; }
    { extern int sa2v_ncx_f29 __attribute__((weak)); if (&sa2v_ncx_f29) sa2v_ncx_f29 = 1; }
    { extern int sa2v_coll_tri __attribute__((weak)); if (&sa2v_coll_tri) sa2v_coll_tri = 1; }
    { extern int sa2v_coll_memo __attribute__((weak)); if (&sa2v_coll_memo) sa2v_coll_memo = 1; }
    { extern void sa2v_nskin_set(int) __attribute__((weak)); extern int sa2v_nskin __attribute__((weak)); if (sa2v_nskin_set) sa2v_nskin_set(1); else if (&sa2v_nskin) sa2v_nskin = 1; }
    { extern int sa2v_vtx_big __attribute__((weak)); if (&sa2v_vtx_big) sa2v_vtx_big = 1; }
    { extern int sa2v_ncx_40 __attribute__((weak)); if (&sa2v_ncx_40) sa2v_ncx_40 = 1; }
    { extern int sa2v_chunk_strip __attribute__((weak)); if (&sa2v_chunk_strip) sa2v_chunk_strip = 1; }
    { extern int sa2v_strip_env __attribute__((weak)); if (&sa2v_strip_env) sa2v_strip_env = 1; }
    { extern int sa2v_shadow_nat __attribute__((weak)); if (&sa2v_shadow_nat) sa2v_shadow_nat = 31; }
    { extern int sa2v_strip_fuse __attribute__((weak)); if (&sa2v_strip_fuse) sa2v_strip_fuse = 1; }
    { extern int sa2v_stage_nat __attribute__((weak)); if (&sa2v_stage_nat) sa2v_stage_nat |= 1024; }
    { extern int sa2v_chao_mesh __attribute__((weak)); if (&sa2v_chao_mesh) sa2v_chao_mesh = 1; }
    { extern int sa2v_chao_mesh_wr __attribute__((weak)); if (&sa2v_chao_mesh_wr) sa2v_chao_mesh_wr = 1; }
    { extern int sa2v_chao_mesh_gx __attribute__((weak)); if (&sa2v_chao_mesh_gx) sa2v_chao_mesh_gx = 1; }
    { extern int sa2v_chao_cmemo __attribute__((weak)); if (&sa2v_chao_cmemo) sa2v_chao_cmemo = 1; }
    { extern int sa2v_chao_smerge __attribute__((weak)); if (&sa2v_chao_smerge) sa2v_chao_smerge = 1; }
    { extern int sa2v_shadow_fcull __attribute__((weak)); if (&sa2v_shadow_fcull) sa2v_shadow_fcull = 1; }
    { extern int sa2v_vj_clip; sa2v_vj_clip = 2; }
    { extern int sa2v_cpk_nocopy __attribute__((weak)); if (&sa2v_cpk_nocopy) sa2v_cpk_nocopy = 2; }
    g_vtx_jobs_spin = 0;
    sa2v_ne_shadow = 0; sa2v_relax_shadow_reuse = 0;
    { extern int sa2v_dc_nat __attribute__((weak)); if (&sa2v_dc_nat) sa2v_dc_nat = 31; }   /* Hunt camera-chain natives: Vita 2 verify 705k calls bad 0 (DC), 2 ABBA at DC fps +1.7 / +2.2 %, core-0 work -0.49 / -0.69 ms */
    { extern int sa2v_cri_post __attribute__((weak)); if (&sa2v_cri_post) sa2v_cri_post = 1; }   /* CRI synth job on the audio thread (needs audio_native=2): Vita 1 CE verify 217k jobs mismatch 0, ABBA fps +3.7 %, core-0 work -0.91 ms; cri_post=0 turns it off */
    { extern int sa2v_cri_kick __attribute__((weak)); if (&sa2v_cri_kick) sa2v_cri_kick = 10; }   /* rv1214ab: bit 2 drain between refill blocks + bit 8 wake audio at sub_77ee90 exit */
    { extern int sa2v_qw1 __attribute__((weak)); if (&sa2v_qw1) sa2v_qw1 = 0x1EFF; }   /* qw1: 12 exact ports on (Vita verify mismatch 0 at DC/MH/AM/SH/PH/WC; ABBA -0.2..-0.45 ms core 0); bit 8 0x4813C0 OFF (verify freeze at WC, unproven) */
    { extern int sa2v_qw2 __attribute__((weak)); if (&sa2v_qw2) sa2v_qw2 = 0; }   /* 2026-12-12 Track 2: default OFF (444 f1 12-pair A/B on Vita 2: core 0 flat at DC/WB/IG/LC/MH, EE lows -34 % sig; set qw2=0x1FF to re-enable). Was: qw2: 9 exact ports on (Vita verify mismatch 0 at CE/SH/PH/WC/DC/MH/AM; PH same-boot ABBA comb1212c fps +5.9 %, core 0 23.10 -> 21.22 ms/frame, 3 pairs NOISY); bit 9 0x4932C0 OFF (known desync class) */
    { extern int sa2v_ne_chao; sa2v_ne_chao = 1; }   /* native Chao pose engine, exact (flush-to-zero denormals only); 3 / 131 are Graphics Profile levels */
    { extern void sa2v_nrq_set(int, int); extern int sa2v_rq_up; sa2v_nrq_set(3, sa2v_rq_up); }   /* render-queue constants: VERIFIED DL +1.3 % */
    { extern int sa2v_r24x __attribute__((weak)); if (&sa2v_r24x) sa2v_r24x = 3; }   /* fast lean PC24 + Wave 24 zero-spill NEON skinning (ns_fast_relaxed) */
    /* native-int2 (docs/INT2_RELEASE.md): exact pieces, Vita verify 0 bad, part of the +11.1 % DL / +5.4 % SH all-on A/B. Each keeps its run.cfg key and ab_live switch. */
    { extern int sa2v_ncx_mode __attribute__((weak)); if (&sa2v_ncx_mode) sa2v_ncx_mode = 1; }     /* NCX rigid chunk models on the GPU: DL +3.13 % sig */
    { extern int sa2v_ncx_vskip __attribute__((weak)); if (&sa2v_ncx_vskip) sa2v_ncx_vskip = 1; }
    { extern int sa2v_ncx_shd __attribute__((weak)); if (&sa2v_ncx_shd) sa2v_ncx_shd = 1; }
    { extern int sa2v_ncx_fast __attribute__((weak)); if (&sa2v_ncx_fast) sa2v_ncx_fast = 1; }     /* hidden by noise alone, exact, kept (Jast 14:08) */
    { extern int sa2v_ncx_vw __attribute__((weak)); if (&sa2v_ncx_vw) sa2v_ncx_vw = 1; }
    { extern int sa2v_nce_l730c __attribute__((weak)); if (&sa2v_nce_l730c) sa2v_nce_l730c = 1; }   /* light-leaf result cache (fix 8f7672cb: verify 44951 ok 0 bad) */
    { extern int sa2v_nce_l3f0c __attribute__((weak)); if (&sa2v_nce_l3f0c) sa2v_nce_l3f0c = 1; }
    { extern int sa2v_x87w __attribute__((weak)); if (&sa2v_x87w) sa2v_x87w = 15; }                /* x87 twins: DL +1.07 % n.s., exact */
    { extern int sa2v_nland __attribute__((weak)); if (&sa2v_nland) sa2v_nland = 1; }              /* LandManager walks as land passes (land_nat3 / land_fold engage) */
    { extern int sa2v_ntick __attribute__((weak)); if (&sa2v_ntick) sa2v_ntick = 1; }              /* certain-miss skip in 0x47CD60's land loop (needs obj_nat bit 4) */
    sa2v_objd_set(1);                                                                              /* native template display callbacks (OBJD 0 bad) */
    { extern int sa2v_s2_set(int); sa2v_s2_set(1); }                                               /* S2 slice 1: emitter instance matrices on the vertex worker (DL +1.71 % sig, verify 443057 ok 0 bad; needs objd) */
    /* native-int4 (docs/INT4_RELEASE.md): D1 + D2 + mt_ptcl=6, each exact on the Vita (D1 verify 0 bad, D2 verify 364187 ok 0 bad, MTPTCL BAD 0).
     * D1 needs objd + nce + nce_chain (above); D2 needs D1, dl_obj=1 and gxm_thread=1 (run.cfg; without them its draws stay inline); mt_ptcl=6 needs
     * ne_ptcl=1 + ne_ptcl_sort>=2 (above) and rq_up bit 16 at boot (the UP ring and job arenas are allocated from it). An explicit run.cfg line wins. */
    { extern int sa2v_d1_memo, sa2v_d1_wide, sa2v_d1_sparse; sa2v_d1_memo = 2; sa2v_d1_wide = 1; sa2v_d1_sparse = 15; }   /* (d1_sparse 15 default since 2026-12-11: Vita DC core 0 -2.10 ms, verify bad 0) */ /* D1 full memo + wide + sparse: DL +3.35 % (d1g), +3.18 % in int3 */
    /* ov26 2026-11-26: D1 (and D2, which needs it) OFF by default: in-boot on the release soak routes d1=1 measured DL -2.22 % sig, AM -2.10 % sig (int5rel1;
     * the +3.4 % / +4.0 % wins were at a dev standing spot with ne_skin / pipe_prio set). run.cfg d1=1 still turns it on. */
    { extern int sa2v_d1_set(int); sa2v_d1_set(1); }                                               /* D1 emitter material replay (verified across 64-stream PGO + 21-run rv1215z sweep) */
    { extern int sa2v_gfx_vs_fold __attribute__((weak)); if (&sa2v_gfx_vs_fold) sa2v_gfx_vs_fold = 1; }
    { extern int sa2v_rv2n_min __attribute__((weak)); if (&sa2v_rv2n_min) sa2v_rv2n_min = 1; }
    { extern int sa2v_lbk_fix __attribute__((weak)); if (&sa2v_lbk_fix) sa2v_lbk_fix = 7; }
    { extern int sa2v_d2_mode; sa2v_d2_mode = 1; }                                                 /* D2 replay draws as instance items on the GXM thread: DL +4.00 % on top of D1 (eboot d2b) */
    { extern void sa2v_nrq_set(int, int); extern int sa2v_rq_const, sa2v_rq_up; extern volatile int sa2v_gt_rq_up;   /* rq_up |= 16: job UP arenas + in-place UP draws */
      const int up_ = sa2v_rq_up | 16; sa2v_nrq_set(sa2v_rq_const, up_); sa2v_gt_rq_up = up_ & 0x17; }
    { extern int sa2v_mt_ptcl __attribute__((weak)); if (&sa2v_mt_ptcl) sa2v_mt_ptcl = 6; }      /* particle walk plan on core 2 + native run draws + setup tail: AM +14.07 % (int3) */
    /* ov26 (2026-11-26): native-lst slice 1 (lean shader-select chain + land_nat3 constant compare in place): DL ab16 +3.17 % sig, verify/shots clean (eboot-lst1) */
    { extern int sa2v_lst_sel __attribute__((weak)); if (&sa2v_lst_sel) sa2v_lst_sel = 1; }
    { extern int sa2v_lst_dev __attribute__((weak)); if (&sa2v_lst_dev) sa2v_lst_dev = 1; }   /* Wave 17: direct D3D9 FE shader bind in sa2v_od_41b1f0 (was accidentally left 0!) */
    { extern int sa2v_land_side __attribute__((weak)); if (&sa2v_land_side) sa2v_land_side = 5; } /* Wave 17: cdw_41bad0 decl memo ON */
    { extern int sa2v_coll_ax __attribute__((weak)); if (&sa2v_coll_ax) sa2v_coll_ax = 1; }   /* Wave 17: parity-verified (0 bad / 16,320 calls, -1.0 ms med / -2.0 ms mean) */
    { extern int sa2v_uvs_fast __attribute__((weak)); if (&sa2v_uvs_fast) sa2v_uvs_fast = 1; } /* Wave 18: native UV scroll 0x795D60 (Dry Lagoon water + Final Rush) */
    { extern int sa2v_dj_kid __attribute__((weak)); if (&sa2v_dj_kid) sa2v_dj_kid = 1; }       /* Wave 18: native butterfly last-child (kills translated 0x4E69B0) */
    { extern int sa2v_bfly_pre __attribute__((weak)); if (&sa2v_bfly_pre) sa2v_bfly_pre = 1; } /* Wave 18: conservative butterfly pre-cull */
    { extern int sa2v_cam_nat __attribute__((weak)); if (&sa2v_cam_nat) sa2v_cam_nat = 15; }   /* Wave 19: camera area loops + bit 8 float fast-stage */
    { extern int sa2v_ln3_fc; sa2v_ln3_fc = 1; }
    /* ov26 2026-11-26: pipe_prio=3 (helper threads above the GXM submit thread): DL release route in-boot +4.54 % sig, AM +0.15 % n.s. */
    { extern volatile int sa2v_pipe_prio __attribute__((weak)); if (&sa2v_pipe_prio) sa2v_pipe_prio = 3; }
    /* exact deform_nat3 (stock Rouge/Knuckles 0x4479E0 types 0x11/0x0D/0x00) ON by default so Original gets the exact native and Optimised's relax_deform=1 engages */
    { extern int sa2v_deform_nat3 __attribute__((weak)); if (&sa2v_deform_nat3) sa2v_deform_nat3 = 1; }
}
static int pt5_cfg_off(const char *b) {   /* does run.cfg contain the line pt5_native=0 ? */
    for (const char *p = b; (p = strstr(p, "pt5_native=")); p += 11) if ((p == b || p[-1] == '\n' || p[-1] == '\r') && atoi(p + 11) == 0) return 1;
    return 0;
}
static int tour_cfg(const char *l);   /* tele_tour keys (ROUTE-LOGIC block) */
static void read_cfg(void) {
    static char b[16384]; int n = 0;   /* was 512, then 4096: longer configs were silently cut (native-int1: 16384, the combined cfgs are ~5 KB) */
    SceUID fd = sceIoOpen(ROOT "/run.cfg", SCE_O_RDONLY, 0);
    if (fd >= 0) { n = sceIoRead(fd, b, sizeof b - 1); sceIoClose(fd); }
    if (n > 0) b[n] = 0; else n = 0;
    g_pt5_native = !(n > 0 && pt5_cfg_off(b));
    if (g_pt5_native) pt5_native_defaults(); else g_rx_explicit |= GFXP_X_NESHADOW | GFXP_X_NESHEVERY | GFXP_X_NECHAO | GFXP_X_PSORT | GFXP_X_NAT3 | GFXP_X_NLWALK;   /* all-off baseline: the Graphics Profile leaves the native engines alone */
    if (n <= 0) return;
    for (char *l = strtok(b, "\r\n"); l; l = strtok(NULL, "\r\n")) {
        if (!strncmp(l, "gfx=", 4)) snprintf(g_gfx, sizeof g_gfx, "%s", l + 4);
        else if (!strncmp(l, "pt5_native=", 11)) { }   /* handled before the loop (pt5_cfg_off): 0 = the pre-pt5 all-off native defaults */
        else if (sa2v_abl_cfg(l)) { }
        else if (tour_cfg(l)) { }   /* tele_tour / tele_tour_* (TEST ONLY, ROUTE-LOGIC block) */   /* ab_live / ab_live_* keys (src/ablive.h, docs/LIVE_AB.md) */
        else if (!strncmp(l, "seconds=", 8)) g_seconds = (unsigned)atoi(l + 8);
        else if (!strncmp(l, "trace=", 6)) g_trace = atoi(l + 6);
        else if (!strncmp(l, "trace_from=", 11)) g_trace_from = (unsigned)atoi(l + 11);
        else if (!strncmp(l, "audio=", 6)) g_audio = atoi(l + 6);
        else if (!strncmp(l, "nowindow=", 9)) g_nowindow = atoi(l + 9);   /* diagnostics: idle before allocating anything */
        else if (!strncmp(l, "prof_from=", 10)) g_prof_from = (unsigned)atoi(l + 10);   /* reset the profiles at N s */
        else if (!strncmp(l, "thunk_prof=", 11)) g_thunk_prof = atoi(l + 11);   /* time every import call (adds two clock reads each) */
        else if (!strncmp(l, "cpu_sections=", 13)) sa2v_cpu_sections = atoi(l + 13);
        else if (!strncmp(l, "samp_spike=", 11)) g_samp_spike = (unsigned)atoi(l + 11);
        else if (!strncmp(l, "spike_ms=", 9)) g_spike_ms = (unsigned)atoi(l + 9);
        else if (!strncmp(l, "relax_cull_ex=", 14)) sa2v_relax_exclude((uint32_t)strtoul(l + 14, NULL, 0));   /* extra display-callback / MainSub address never culled */
        else if (!strncmp(l, "relax_cull_q=", 13)) sa2v_relax_cull_q = atoi(l + 13);
        else if (!strncmp(l, "obj_bake=", 9)) { extern int sa2v_objbake; sa2v_objbake = atoi(l + 9); }   /* 12-13 WB scenery merge (sa2v_objbake.c); 9 = census */
        else if (!strncmp(l, "obj_world=", 10)) { extern int sa2v_obj_world __attribute__((weak)); if (&sa2v_obj_world) sa2v_obj_world = atoi(l + 10); }   /* 12-13 cross-copy world-space static object merger (sa2v_objworld.c) */
        else if (!strncmp(l, "aud2m_gate=", 11)) { extern uint32_t aud2m_gate __attribute__((weak)); if (&aud2m_gate) aud2m_gate = (uint32_t)strtoul(l + 11, NULL, 0); }   /* 12-13 native mixer gate bitmask (bit 2 = reverb sends) */
        else if (!strncmp(l, "diag_skipcb=", 12)) { extern int sa2v_diag_skipcb; sa2v_diag_skipcb = (int)strtol(l + 12, NULL, 0); }   /* TEST ONLY: display callback not run */
        else if (!strncmp(l, "relax_cull=", 11)) sa2v_relax_set_cull(atoi(l + 11));   /* units; 0 = off (needs chunkdraw bit 262144) */
        else if (!strncmp(l, "relax_shadow_res=", 17)) { extern int sa2v_relax_shadow_res; sa2v_relax_shadow_res = atoi(l + 17); }   /* boot-time: 512x512 shadow masks created NxN (256 / 384) */
        else if (!strncmp(l, "ne_shadow_scale=", 16)) sa2v_ne_shadow_scale = atoi(l + 16);   /* percent of the per-caster decal radius */
        else if (!strncmp(l, "ne_shadow_alpha=", 16)) sa2v_ne_shadow_alpha = atoi(l + 16);   /* 0..255 decal core opacity */
        else if (!strncmp(l, "ne_shadow_lift=", 15)) sa2v_ne_shadow_lift = atoi(l + 15);     /* tenths of a unit above the floor */
        else if (!strncmp(l, "ne_shadow_every=", 16)) { sa2v_ne_shadow_every = atoi(l + 16); g_rx_explicit |= GFXP_X_NESHEVERY; }   /* mode 2: the players' mask is rendered every Nth pass */
        else if (!strncmp(l, "ne_shadow_auto=", 15)) sa2v_ne_shadow_auto = atoi(l + 15);     /* 1 = decals for casters outside the table too */
        else if (!strncmp(l, "ne_shadow=", 10)) { sa2v_ne_shadow = atoi(l + 10); g_rx_explicit |= GFXP_X_NESHADOW; }               /* 1 = decals instead of mask scenes (needs shadows=2) */
        else if (!strncmp(l, "relax_shadow_blob_scale=", 24)) sa2v_relax_shadow_blob_scale = atoi(l + 24);   /* percent of the per-character disc radius */
        else if (!strncmp(l, "relax_shadow_blob=", 18)) sa2v_relax_shadow_blob = atoi(l + 18);   /* players' shadow casters draw a flat disc (needs shadows=2 or 1) */
        else if (!strncmp(l, "player_shadow_off=", 18)) { extern int sa2v_player_shadow_off; sa2v_player_shadow_off = atoi(l + 18); g_rx_explicit |= GFXP_X_PSHADOWOFF; }   /* 1 = the player's shadow is not drawn (Performance profile default) */
        else if (!strncmp(l, "object_shadow_off=", 18)) { extern int sa2v_object_shadow_off; sa2v_object_shadow_off = atoi(l + 18); g_rx_explicit |= GFXP_X_OBJSHADOWOFF; }   /* 1 = every non-player, non-essential shadow is not drawn in gameplay (Performance profile default; pt28 U10) */
        else if (!strncmp(l, "relax_shadow_reuse=", 19)) { sa2v_relax_shadow_reuse = atoi(l + 19); g_rx_explicit |= GFXP_X_REUSE; }
        else if (!strncmp(l, "relax_folia=", 12)) { sa2v_relax_folia = atoi(l + 12); g_rx_explicit |= GFXP_X_FOLIA; }   /* DL foliage LEAF / FLOWER / SASA: 1 in N plants not drawn (sa2v_relax.c; 0/1 off; render-only) */
        else if (!strncmp(l, "relax_bfly=", 11)) { sa2v_relax_bfly = atoi(l + 11); g_rx_explicit |= GFXP_X_BFLY; }     /* DL butterflies: 1 in N drawn (sa2v_bfly.c; needs bfly_nat=1; 0/1 off; render-only) */
        else if (!strncmp(l, "relax_deform=", 13)) { sa2v_relax_deform = atoi(l + 13); g_rx_explicit |= GFXP_X_DEFORM; }
        else if (!strncmp(l, "relax_chao_far=", 15)) { sa2v_relax_chao_far = atoi(l + 15); g_rx_explicit |= GFXP_X_CHAOFAR; }
        else if (!strncmp(l, "relax_chao_pose=", 16)) { sa2v_relax_chao_pose = atoi(l + 16); g_rx_explicit |= GFXP_X_CHAO; }
        else if (!strncmp(l, "relax_ptcl=", 11)) { sa2v_relax_ptcl = atoi(l + 11); g_rx_explicit |= GFXP_X_PTCL; }
        else if (!strncmp(l, "force_gfx_profile=", 18)) g_gfxp_force = atoi(l + 18);
        else if (!strncmp(l, "gfx_profile=", 12)) g_gfxp_run = atoi(l + 12);
        else if (!strncmp(l, "ne_tasks=", 9)) sa2v_ne_set_tasks(atoi(l + 9));   /* native task system: 1 = object pass + display walk, 2 / 4 = one of them */
        else if (!strncmp(l, "ne_obj=", 7)) sa2v_ne_set_obj((unsigned)strtoul(l + 7, NULL, 0));   /* native object mask (sa2v_ne_obj.c bits) */
        else if (!strncmp(l, "d1_sparse=", 10)) { extern int sa2v_d1_sparse; sa2v_d1_sparse = atoi(l + 10); }   /* NATIVE_S2 s.14c: D1 memo, bit 1 compact hot records (word lists vs one reference block), bit 2 hash only the polygon list's non-strip chunks; default 0 */
        else if (!strncmp(l, "d1_prof=", 8)) { extern int sa2v_d1_prof; sa2v_d1_prof = atoi(l + 8); }           /* s.14c: microsecond split of the replay (key / compare / put / draw / tail) in the D1X line; default 0 */
        else if (!strncmp(l, "d1_memo=", 8)) { extern int sa2v_d1_memo; sa2v_d1_memo = atoi(l + 8); }   /* NATIVE_S2 s.14: D1 full memo (front end + guest render-cache words; any key-matching call replays): 0 off (default), 1 records live one frame, 2 they survive Present */
        else if (!strncmp(l, "d1_wide=", 8)) { extern int sa2v_d1_wide; sa2v_d1_wide = atoi(l + 8); }   /* s.14: D1 also for served flagged calls outside objd's emitters; default 0 */
        else if (!strncmp(l, "d1_ip=", 6)) { extern int sa2v_d1_ip; sa2v_d1_ip = atoi(l + 6); }         /* s.14: D1 (memo off) compares its preconditions against the live front end instead of copying 4 KB; default 0 */
        else if (!strncmp(l, "d2=", 3)) { extern int sa2v_d2_mode; const int v_ = atoi(l + 3); sa2v_d2_mode = v_ >= 0 && v_ <= 2 ? v_ : 0; }   /* D2 (sa2v_d3d9.c, docs/NATIVE_S2.md s.15): the draw of a D1 replay as an instance item the GXM thread expands (matrix registers, bindings, draw record leave core 0); 0 off (default), 1 on, 2 verify (stock draw + the worker compares its expansion); needs d1=1, dl_obj=1, gxm thread */
        else if (!strncmp(l, "d1=", 3)) { extern int sa2v_d1_set(int); sa2v_d1_set(atoi(l + 3)); }   /* D1 (sa2v_nce.c, docs/NATIVE_S2.md s.11): render-only relaxation, emitter instances replay their model's material slots; 0 off (default), 1 on, 2 verify; needs objd=1 + nce=1 + nce_chain=1 */
        else if (!strncmp(l, "s2=", 3)) { extern int sa2v_s2_set(int); sa2v_s2_set(atoi(l + 3)); }   /* S2 slice 1 (sa2v_objd.c, docs/NATIVE_S2.md): emitter instance matrices evaluated on the vertex worker; 0 off, 1 on, 2 verify (needs objd=1, vtx_jobs worker) */
        else if (!strncmp(l, "ln3_obj=", 8)) { extern int sa2v_ln3_obj; sa2v_ln3_obj = atoi(l + 8); }   /* land_nat3 (native state list + direct draws) also for GC models drawn outside the land passes (object draws through 0x42B5A0); needs land_nat3 */
        else if (!strncmp(l, "bfly_prof=", 10)) { extern int sa2v_bfly_prof; sa2v_bfly_prof = atoi(l + 10); }   /* butterflies: 1 = time collect / draw (BFLY line), 2 = stage split of one drawn chain in 16 (BFLYPROF line) */
        else if (!strncmp(l, "bfly_capfast=", 13)) { extern int sa2v_bfly_capfast; sa2v_bfly_capfast = atoi(l + 13); }   /* packet capture of a butterfly through the bfly_setup entry (sa2v_bfly.c): 1 on (default), 0 = as rpk2 */
        else if (!strncmp(l, "snd_pin=", 8)) { extern int sa2v_snd_pin; sa2v_snd_pin = atoi(l + 8) & 7; }   /* the stream thread 0x784760 pinned to a core mask (2 = core 1); 0 = own_cores (sa2v_native_snd.c) */
        else if (!strncmp(l, "snd_pin_prio=", 13)) { extern int sa2v_snd_pin_prio; sa2v_snd_pin_prio = atoi(l + 13); }
        else if (!strncmp(l, "ce40_fast=", 10)) { extern int sa2v_ce40_fast __attribute__((weak)); if (&sa2v_ce40_fast) sa2v_ce40_fast = atoi(l + 10); }   /* ce40_memo lookup compares in place (sa2v_collmemo.h): 1 on (default), 0 the old copy + memcmp */
        else if (!strncmp(l, "dj_kid=", 7)) { extern int sa2v_dj_kid; sa2v_dj_kid = atoi(l + 7); }   /* dl_job: the last swarm child by the kernel on main instead of through the guest (sa2v_dljob.c): 0 off, 1 on; verify = dl_job=2 with dj_kid=1 */
        else if (!strncmp(l, "mdl_fast=", 9)) { extern int sa2v_mdl_fast; sa2v_mdl_fast = atoi(l + 9); }   /* every 0x716520 scaled model draw decided natively and entered at 0x42D340 (sa2v_bfly.c): 0 off, 1 on, 2 verify */
        else if (!strncmp(l, "bfly_setup=", 11)) { extern int sa2v_bfly_setup; sa2v_bfly_setup = atoi(l + 11); }   /* butterflies that draw enter the chain at 0x42D340 (sa2v_bfly.c): 0 off, 1 on, 2 verify */
        else if (!strncmp(l, "sh_pre=", 7)) { extern int sa2v_sh_pre; sa2v_sh_pre = atoi(l + 7); }   /* hunt-sh 12-11: exact skip of display calls that draw nothing, before the callback (sa2v_shpre.c): 0 off, 1 on, 2 verify (SHPRE lines) */
        else if (!strncmp(l, "sh_cull=", 8)) { extern int sa2v_sh_cull; sa2v_sh_cull = atoi(l + 8); }   /* hunt-sh 12-10: SH display list 0x6398E0 pre-reject of culled items (sa2v_shcull.c): 0 off, 1 on, 2 verify (SHCULL line) */
        else if (!strncmp(l, "sh_spr=", 7)) { extern int sa2v_sh_spr; sa2v_sh_spr = atoi(l + 7); }   /* hunt-sh 12-10: SH sprite batch 0x635390 skips the repeated per-record setup (sa2v_native_disp3.c): 0 off, 1 on, 2 verify (SHSPR line) */
        else if (!strncmp(l, "bfly_pre=", 9)) { extern int sa2v_bfly_pre; sa2v_bfly_pre = atoi(l + 9); }   /* butterflies (hunt-disp 12-10): conservative pre-reject before the instance matrix (needs bfly_cull=1): 0 off, 1 on, 2 verify (BFLYPRE line) */
        else if (!strncmp(l, "bfly_cull=", 10)) { extern int sa2v_bfly_cull; sa2v_bfly_cull = atoi(l + 10); }   /* butterflies: the stock cull decision before the chain (sa2v_bfly.c): 0 off, 1 skip the chain of a culled one, 2 verify */
        else if (!strncmp(l, "bfly_xframe=", 12)) { extern int sa2v_bfly_xframe; sa2v_bfly_xframe = atoi(l + 12); }   /* bfly_nat=2: representatives kept across frames while the probe matches */
        else if (!strncmp(l, "bfly_nat=", 9)) { sa2v_bfly_set(atoi(l + 9)); g_bfly_nat_expl = 1; }   /* native DL butterflies display 0x647B30 (sa2v_bfly.c): 0 off, 1 native on main, 3 verify, 2 reserved (packet) (sorted display: needs sort_disp native) */
        else if (!strncmp(l, "objd=", 5)) sa2v_objd_set(atoi(l + 5));   /* native object display (sa2v_objd.c): 0 off, 1 native, 2 verify (needs ne_tasks display walk / sort_disp for the sorted ones) */
        else if (!strncmp(l, "ne_cam=", 7)) sa2v_ne_set_cam(atoi(l + 7));   /* native camera driver 0x4EB8E0 (sa2v_ne_cam.c): 1 native, 2 verify (needs ne_tasks=1 or 2) */
        else if (!strncmp(l, "ne_clip=", 8)) sa2v_ne_set_clip(atoi(l + 8));   /* 0 original ClipObject, 1 lean native for all callers (--wrap=sub_488c80), 2 verify */
        else if (!strncmp(l, "ne_d3dw=", 8)) { extern int sa2v_ne_d3dw __attribute__((weak)); if (&sa2v_ne_d3dw) sa2v_ne_d3dw = atoi(l + 8); }   /* 0 = translated 0x866E30 / 0x866E80 / 0x869070 (default), 1 = exact x86c natives, 2 = verify (sa2v_d3dw.c; NE d3dw line) */
        else if (!strncmp(l, "ne_41c9b0=", 10)) { extern int sa2v_ne_41c9b0 __attribute__((weak)); extern void (*sa2v_n41_log)(const char *) __attribute__((weak)); if (&sa2v_ne_41c9b0) { sa2v_ne_41c9b0 = atoi(l + 10); if (&sa2v_n41_log) sa2v_n41_log = cpu_callback_line; } }   /* 0x41C9B0 deformed GC model draw / cached-VB build (sa2v_41c9b0.c): 0 translated (default), 1 exact native, 2 verify (NE 41c9b0 line) */
        else if (!strncmp(l, "fx_skip=", 8)) { extern int sa2v_fx_skip; sa2v_fx_skip = atoi(l + 8); }   /* DIAGNOSTIC: skip explosion debris / effect displays (sa2v_ne.c), default 0 */
        else if (!strncmp(l, "ne_prof=", 8)) sa2v_ne_set_prof(atoi(l + 8));   /* per-sub (slot, va) calls + inclusive time of every task callback: NEPROF lines at shutdown */
        else if (!strncmp(l, "ne_verify=", 10)) sa2v_ne_set_verify(atoi(l + 10));   /* every native sub also runs the translated one and compares its write set */
        else if (!strncmp(l, "relax_tick_far=", 15)) sa2v_relax_tick_far = atoi(l + 15);
        else if (!strncmp(l, "relax_tick=", 11)) sa2v_relax_tick = atoi(l + 11);
        else if (!strncmp(l, "far30_dist=", 11)) { extern int sa2v_far30_dist; const int v = atoi(l + 11); if (v >= 50) sa2v_far30_dist = v; }   /* far30: player distance (units), default 400 */
        else if (!strncmp(l, "far30_main=", 11)) { extern void sa2v_far30_allow(uint32_t); for (const char *q = l + 11; *q;) { char *e; const unsigned long m = strtoul(q, &e, 0); if (e == q) break; sa2v_far30_allow((uint32_t)m); q = *e == ',' ? e + 1 : e; } }   /* far30=3 whitelist: MainSub addresses, comma list, repeatable */
        else if (!strncmp(l, "far30=", 6)) { extern int sa2v_far30; const int v = atoi(l + 6); if ((v >= 0 && v <= 5) || v == 8 || v == 9) sa2v_far30 = v; }   /* far30 (sa2v_ne.c): 1-3 catch-up only; 4-5 staggered steady 30 Hz far tasks */
        else if (!strncmp(l, "landtable_dist=", 15)) sa2v_landtable_dist = atoi(l + 15);   /* cap the stage's land table draw distance in units (runtime/native/sa2v_drawdist.c); options.cfg draw_dist= wins when present */
        else if (!strncmp(l, "land_hide_test=", 15)) { extern int sa2v_land_hide_test; sa2v_land_hide_test = atoi(l + 15); }   /* TEST ONLY (mech-drawjob s8): 1 = the IG spot / SH spot 4 pixcov-hidden land entries culled in their zones (sa2v_landmt.c) */
        else if (!strncmp(l, "land_mt=", 8)) { extern int sa2v_land_mt; sa2v_land_mt = atoi(l + 8); }   /* CE60 step 5 prototype (native/sa2v_landmt.h): 1 = baked land culled + drawn by the GXM thread, 2 = verify; needs land_bake=1 rv2n=1; default 0 */ else if (!strncmp(l, "land_ceil=", 10)) { extern int sa2v_land_ceil; sa2v_land_ceil = atoi(l + 10); }   /* TEST ONLY: CE60 land ceiling (sa2v_native_ninja2.c L_493f3b) */
        else if (!strncmp(l, "force_landtable_dist=", 21)) g_force_landtable_dist = atoi(l + 21);   /* beats options.cfg draw_dist= (A/B tests) */
        else if (!strncmp(l, "display_sample=", 15)) { extern void sa2v_cpu_display_sample(unsigned) __attribute__((weak)); if (sa2v_cpu_display_sample) sa2v_cpu_display_sample((unsigned)atoi(l + 15)); }   /* SA2V_CPU_DISPLAY_PROFILE builds: time 1/N display callbacks */
        else if (!strncmp(l, "white_tex=", 10)) g_white_tex = atoi(l + 10);
        else if (!strncmp(l, "log_ui_draws=", 13)) g_log_ui_draws = atoi(l + 13);
        else if (!strncmp(l, "chaoprize_test=", 15)) { extern int sa2v_chaoprize_test_n __attribute__((weak)); if (&sa2v_chaoprize_test_n) sa2v_chaoprize_test_n = atoi(l + 15); }   /* TEST AID (off): N drives of each colour + 500 rings, once, in a garden */
        else if (!strncmp(l, "chaoprize_debug=", 16)) { extern int sa2v_chaoprize_debug __attribute__((weak)); if (&sa2v_chaoprize_debug) sa2v_chaoprize_debug = atoi(l + 16); }   /* TEST AID: 1 = prize state trace, 3 = Kindergarten room/visibility trace */
        else if (!strncmp(l, "chao_mesh_wr=", 13)) { extern int sa2v_chao_mesh_wr __attribute__((weak)); if (&sa2v_chao_mesh_wr) sa2v_chao_mesh_wr = atoi(l + 13); }   /* 0 = off (default), 1 = identical shader-constant uploads / cached SetState hits answered in C at the wrapper entries 0x866DE0/0x866E30/0x866E80/0x869070, 2 = verify */
        else if (!strncmp(l, "chao_mesh_gx=", 13)) { extern int sa2v_chao_mesh_gx __attribute__((weak)); if (&sa2v_chao_mesh_gx) sa2v_chao_mesh_gx = atoi(l + 13); }   /* 0 = guest 0x41C070 chain (default), 1 = direct GX_End for every caller (sa2v_chaomesh.c) */
        else if (!strncmp(l, "chao_mesh=", 10)) { extern int sa2v_chao_mesh __attribute__((weak)); if (&sa2v_chao_mesh) sa2v_chao_mesh = atoi(l + 10); }   /* 0 = translated Chao strip drawers 0x5A57C0 / 0x5A5DE0 / 0x5A5530 (default), 1 = native, 2 = verify (CHAOMESH lines) */
        else if (!strncmp(l, "chao_cmemo=", 11)) { extern int sa2v_chao_cmemo __attribute__((weak)); if (&sa2v_chao_cmemo) sa2v_chao_cmemo = atoi(l + 11); }   /* 0 = translated 0x534670 (default), 1 = memo (skip an unchanged Chao colour-texture update), 2 = verify (CHAOCMEMO line) */
        else if (!strncmp(l, "rgb_nat=", 8)) { extern int sa2v_rgb_nat __attribute__((weak)); if (&sa2v_rgb_nat) sa2v_rgb_nat = atoi(l + 8); }   /* 0 = translated 0x420F10 (default), 1 = native RGB565 pack, 2 = verify (RGBNAT lines) */
        else if (!strncmp(l, "dispstat=", 9)) g_dispstat = (unsigned)atoi(l + 9);   /* DIAGNOSTIC: DISPSTAT line every N s */
        else if (!strncmp(l, "coll_tri=", 9)) { extern int sa2v_f48_mode; sa2v_f48_mode = atoi(l + 9); }   /* 0x48C5E0 triangle classification: 0 scalar, 1 batched NEON, 2 verify (F48 line), 3 scalar timed (sa2v_native_logic2.c) */
        else if (!strncmp(l, "coll_memo=", 10)) { extern int sa2v_f48_memo; sa2v_f48_memo = atoi(l + 10); }   /* 0x48C5E0 call memo (sa2v_native_logic2.c): 0 off (default), 1 on, 2 verify (F48MEMO line) */
        else if (!strncmp(l, "walk_stages=", 12)) { extern int sa2v_walk_stages; sa2v_walk_stages = atoi(l + 12); }   /* chao_walker=5 stage timers (WALKSTG lines; diagnostic, default 0) */
        else if (!strncmp(l, "ne_chao_n=", 10)) { extern int sa2v_ne_chao_n; sa2v_ne_chao_n = atoi(l + 10); }   /* ne_chao bit 128: off-view / far Chao posed 1 frame in N (default 3) */
        else if (!strncmp(l, "ne_chao_far=", 12)) { extern int sa2v_ne_chao_far; sa2v_ne_chao_far = atoi(l + 12); }   /* ne_chao bit 128: also "far" beyond this many units (0 = off-view only) */
        else if (!strncmp(l, "ne_chao=", 8)) { extern int sa2v_ne_chao; sa2v_ne_chao = atoi(l + 8); g_rx_explicit |= GFXP_X_NECHAO; }   /* native Chao pose engine (sa2v_nchao.inc, docs/NATIVE_CHAO.md): bits 1 engine, 2 jiggle once per frame, 4 verify, 8 skip dead scratch, 16 scalar loop, 32 NEON self-check; live: ab_live=ne_chao=a/b */
        else if (!strncmp(l, "chao_walker=", 12)) { extern int sa2v_chao_walker; sa2v_chao_walker = atoi(l + 12); }   /* Chao unified pose walker (sa2v_chaowalk.c): 0 off, 1 on, 2 verify (WALK lines: counts, first mismatches), 3 time the original only; v2 (sa2v_chaowalk2.inc): 5 on, 6 verify (WALK2 / WALK2MIS lines), 8 on + phase timers */
        else if (!strncmp(l, "chao_dcache=", 12)) { extern int sa2v_chao_dcache; sa2v_chao_dcache = atoi(l + 12); }   /* Chao display pose memo (sa2v_chaodcache.c): 1 = on, 2 = verify (CHAODC line) */
        else if (!strncmp(l, "chao_nat2=", 10)) { extern int sa2v_chao_nat2; sa2v_chao_nat2 = atoi(l + 10); }   /* 0 = translated 0x56EA30 (default), 1 = native keyframe interpolation, 2 = verify (CHAONAT2 lines) */
        else if (!strncmp(l, "chao_prof=", 10)) { extern int sa2v_chao_prof; sa2v_chao_prof = atoi(l + 10); }   /* DIAGNOSTIC: CHAOPROF lines, 1 in N nodes of the native 0x56F5C0 timed section by section (0 = off) */
        else if (!strncmp(l, "chao_nat3=", 10)) { extern int sa2v_chao_nat3; sa2v_chao_nat3 = atoi(l + 10); }   /* bit 1 = native 0x780280 vertex transform loop, bit 2 = native 0x56F180 node setup, bit 4 = verify mode for the enabled ones (CHAONAT2/CHAONAT3 lines); 0 = translated (default) */
        else if (!strncmp(l, "chao_nat=", 9)) { extern int sa2v_chao_nat; sa2v_chao_nat = atoi(l + 9); }   /* 0 = off (default), 1 = 0x56F5C0 vertex-loop float fast path, 2 = verify (fast vs exact, CHAONAT lines in the log) */
        else if (!strncmp(l, "chao_room=", 10)) { extern int sa2v_bootstage_chao_room; sa2v_bootstage_chao_room = atoi(l + 10); }   /* TEST ONLY: Kindergarten room (2 = Black Market) */
        else if (!strncmp(l, "boot_chao=", 10)) { extern int sa2v_bootstage_set_chao(const char *); sa2v_bootstage_set_chao(l + 10); }   /* TEST ONLY: neutral/hero/dark/race/kindergarten/lobby/karate/N: Chao World through the real file select (no save is written) */
        else if (!strncmp(l, "chao_press=", 11)) { extern char sa2v_bootstage_chao_press[640]; snprintf(sa2v_bootstage_chao_press, sizeof sa2v_bootstage_chao_press, "%s", l + 11); }   /* TEST ONLY: pad masks, one 6-frame press per 60 frames once Chao World has settled */
        else if (!strncmp(l, "chaoprize_debug=", 16)) { extern int sa2v_chaoprize_debug __attribute__((weak)); if (&sa2v_chaoprize_debug) sa2v_chaoprize_debug = atoi(l + 16); }   /* DIAGNOSTIC (off): one CHAOPRIZE dbg line per second with the preview gate values */
        else if (!strncmp(l, "chaoprize_preview_test=", 23)) { extern int sa2v_chaoprize_preview_test __attribute__((weak)); if (&sa2v_chaoprize_preview_test) sa2v_chaoprize_preview_test = atoi(l + 23); }   /* TEST AID (off): 1 race / 2 karate / 3 karate Super window at a fixed entry */
        else if (!strncmp(l, "snd_core=", 9)) g_snd_core = atoi(l + 9);
        else if (!strncmp(l, "vtx_jobs=", 9)) g_vtx_jobs = atoi(l + 9);                 /* deferred vertex jobs for 0x42D500 on core 3 (default 0 = off) */
        else if (!strncmp(l, "vtx_jobs_core=", 14)) g_vtx_jobs_core = atoi(l + 14);
        else if (!strncmp(l, "vtx_jobs_prio=", 14)) g_vtx_jobs_prio = atoi(l + 14);
        else if (!strncmp(l, "vtx_jobs_spin=", 14)) g_vtx_jobs_spin = atoi(l + 14);
        else if (!strncmp(l, "vtx_pool=", 9)) g_vtx_pool = atoi(l + 9);                 /* 0 (default) single FIFO worker; 1 dependency scheduler, one worker; 2 = + second worker on core vtx_pool_core */
        else if (!strncmp(l, "vtx_pool_core=", 14)) g_vtx_pool_core = atoi(l + 14);      /* default 2 (the GXM submit thread's core); 0 is refused (main) */
        else if (!strncmp(l, "vtx_pool_prio=", 14)) g_vtx_pool_prio = atoi(l + 14);
        else if (!strncmp(l, "vtx_pool_spin=", 14)) g_vtx_pool_spin = atoi(l + 14);
        else if (!strncmp(l, "vtx_clip=", 9)) sa2v_vj_clip = atoi(l + 9);               /* 1 = the [0x1A55844] clip/light-flag 0x42D500 calls go to vtx_jobs too (default 0; sa2v_vtxjob.c) */
        else if (!strncmp(l, "clock_probe=", 12)) g_clock_probe = atoi(l + 12);       /* read-only clock + bandwidth probe (default 0) */
        else if (!strncmp(l, "clock_probe_at=", 15)) g_clock_probe_at = atoi(l + 15);
        else if (!strncmp(l, "core_busy=", 10)) g_core_busy = (unsigned)atoi(l + 10);   /* per-core busy ms per frame every N s + a core-3 probe; 0 = off */
        else if (!strncmp(l, "freeze_exit=", 12)) g_freeze_exit = (unsigned)atoi(l + 12);   /* clean self-exit on a freeze (test configs; no hands needed) */
        else if (!strncmp(l, "hang_report=", 12)) g_hang_ms = (unsigned)atoi(l + 12);   /* diagnostic hang reporter (runtime/platform/sa2v_hangrep.h): ms without a new frame; 0 = off */
        else if (!strncmp(l, "hang_unstick=", 13)) g_hang_unstick = atoi(l + 13);       /* with hang_report: lower spinning threads to 191 when I/O stalls (test only) */
        else if (!strncmp(l, "trophy_try=", 11)) { extern int sa2v_trophy_try; sa2v_trophy_try = atoi(l + 11); }   /* test runs: try the trophy pack (C0-11133-9 open) */
        else if (!strncmp(l, "cri_own_force=", 14)) { extern int sa2v_cri_own_force; sa2v_cri_own_force = atoi(l + 14); }   /* DIAGNOSTIC: lift the ADX FS own-core clamp (reproduces the 11-11 freeze) */
        else if (!strncmp(l, "hang_arm_frames=", 16)) g_hang_arm = (unsigned)atoi(l + 16);   /* with hang_report: watch only from this presented frame on (boot stalls > 2 s) */
#ifdef SA2V_RAZOR
        else if (!strncmp(l, "razor=", 6)) { extern char sa2v_razor_opts[512]; snprintf(sa2v_razor_opts, sizeof sa2v_razor_opts, "%s", l + 6); }   /* TEST BUILD ONLY (cmake -DSA2V_RAZOR=ON): Sony Razor GPU recorder options (runtime/gxm/razor/README.md) */
#endif
        else if (!strncmp(l, "exit_seq=", 9)) g_exit_seq = atoi(l + 9);   /* 1 (default): stop the GXM thread after the GPU and display queue are idle, stop audio, then exit */
        else if (!strncmp(l, "hang_kinfo=", 11)) g_hang_kinfo = atoi(l + 11);                  /* with hang_report: 0 = no per-thread kernel info */
        else if (!strncmp(l, "cs_handoff=", 11)) { extern int sa2v_cs_handoff; sa2v_cs_handoff = atoi(l + 11); }   /* runtime/crt/sa2v_sync.c */
        else if (!strncmp(l, "strip_fuse=", 11)) { extern int sa2v_strip_fuse; sa2v_strip_fuse = atoi(l + 11); }   /* fps-char: fused 0x42E370 strip loop (needs shadow_nat bit 2): 0 off, 1 on, 2 verify (STRIPFUSE line) */
        else if (!strncmp(l, "cpk_cache=", 10)) cpk_cache_set(atoi(l + 10));   /* cpkcache: sealed chunk-strip topology entries, no list compare per use (sa2v_chunkpkt.c): 0 off, 1 on, 2 verify (CPKCACHE line) */
        else if (!strncmp(l, "cpk_cache_kb=", 13)) { extern void sa2v_cpk_cache_shape(uint32_t, uint32_t); sa2v_cpk_cache_shape((uint32_t)atoi(l + 13), 0); }   /* cpkcache: topology arena KB (default 256, 16..4096), boot only */
        else if (!strncmp(l, "cpk_cache_n=", 12)) { extern void sa2v_cpk_cache_shape(uint32_t, uint32_t); sa2v_cpk_cache_shape(0, (uint32_t)atoi(l + 12)); }   /* cpkcache: entries (power of two, default 512), boot only */
        else if (!strncmp(l, "cpk_idx=", 8)) { extern int sa2v_cpk_idx; sa2v_cpk_idx = atoi(l + 8); }   /* ce60-mhfr: address index for the cpk_cache writer check (sa2v_chunkpkt.c): 0 off (linear walk of every entry), 1 on, 2 verify (CPKIDX line), 3 mutant; ce60-frmh: 4 = 1 + insert memo (no duplicate nodes; FR), 5 = verify of 4 */
        else if (!strncmp(l, "mbk_ceil=", 9)) { extern int sa2v_mbk_ceil; sa2v_mbk_ceil = atoi(l + 9); }   /* TEST ONLY, CHANGES THE PICTURE (ce60-mbake ceiling probe, sa2v_native_logic.c): skip 0x42B5A0 model draws by caller class mask (1 queue flush, 2 object helper, 4 deformed, 8 stock land, 16 other); default 0 */
        else if (!strncmp(l, "mbake=", 6)) { extern int sa2v_mbake; sa2v_mbake = atoi(l + 6); }   /* ce60-mbake model bake (native/sa2v_mbake.c, docs/MBAKE_DESIGN_20261205.md): 1 = baked 0x42BED0 calls replayed as v2 runs (exact), 2 = verify (stock drawn, compared), 3 = census, 4 = replay check (the replay path into shadows, stock drawn, compared); needs dl_obj=1 rv2n; default 0 */
        else if (!strncmp(l, "mbake_land=", 11)) { extern int sa2v_mbake_land; sa2v_mbake_land = atoi(l + 11); }   /* ce60-mbake: 1 = also stock-land calls the land bake leaves stock (not lit / rejected / land_bake=0), never its baked ones; default 0 */
        else if (!strncmp(l, "fast_memcpy=", 12)) { extern int sa2v_fast_memcpy; sa2v_fast_memcpy = atoi(l + 12); }   /* 12-10: small non-overlapping memcpy inline instead of sceClibMemcpy (sa2v_fastmem.c; default 1 since 12-11) */
        else if (!strncmp(l, "ncx_ovf=", 8)) { extern int sa2v_ncx_ovf __attribute__((weak)); if (&sa2v_ncx_ovf) sa2v_ncx_ovf = atoi(l + 8); }   /* 12-10 p2-ncxov: 1 = prefetch in ncx_begin's model hash, 8 = verify (sa2v_ncx.h; default 0) */
        else if (!strncmp(l, "sc_gen=", 7)) { extern int sa2v_sc_genmode __attribute__((weak)); if (&sa2v_sc_genmode) sa2v_sc_genmode = atoi(l + 7); }   /* 12-10 hunt-scgen: 1 = sensor chain caches survive 0x48BE80 rewrites (sa2v_sensorc.c; default 0) */
        else if (!strncmp(l, "calli_ic=", 9)) { extern void sa2v_glue_calli_ic_set(int); sa2v_glue_calli_ic_set(atoi(l + 9)); }   /* 12-10 p1-calli: per-call-site inline caches in front of __remill_function_call (sa2v_glue.c; exact; default 0) */
        else if (!strncmp(l, "imp_map=", 8)) g_imp_map = atoi(l + 8);   /* 12-10 diag: log the resolved target of every import stub (IMPMAP lines; maps PC samples in system modules to names) */
        else if (!strncmp(l, "mbake_split=", 12)) { extern int sa2v_mbake_split; sa2v_mbake_split = atoi(l + 12); }   /* ce60-mbake cheaper input check (docs/MBAKE_INPUTS_20261210.md s.6): 1 = per-call (L) words at every replay + the shared static-word table once per frame, 2 = 1 + the full check too (MBAKE split line: mismatches must be 0; verify mode); default 0 = every input at every replay */
        else if (!strncmp(l, "cri_nat=", 8)) { extern int sa2v_cri_nat __attribute__((weak)); extern void (*sa2v_crinat_log)(const char *) __attribute__((weak)); if (&sa2v_cri_nat) { sa2v_cri_nat = atoi(l + 8); if (&sa2v_crinat_log) sa2v_crinat_log = cpu_callback_line; } }   /* p1-cri CRI synth natives (sa2v_crinat.c): bits 1 0x845250, 2 0x845650, 4 0x83AA10 (7 = all), 8 verify (15; CRINAT line, MISMATCH must be 0); default 0 = translated */
        else if (!strncmp(l, "mbake_h2=", 9)) { extern int sa2v_mbake_h2; sa2v_mbake_h2 = atoi(l + 9); }   /* ce60-mbake: 1 = also the calls from 0x42D8E0 (0x42B530 -> 0x42D790 batched path, hooked at sub_42bed0), 0 = body_42b5a0 calls only; default 1 */
        else if (!strncmp(l, "mbk_ceil_mode=", 14)) { extern int sa2v_mbk_ceil_mode; sa2v_mbk_ceil_mode = atoi(l + 14); }   /* TEST ONLY: 2 (default) skip only the model draw 0x42BED0, 1 skip the whole 0x42B5A0 call */
        else if (!strncmp(l, "gcuv_fast=", 10)) { extern int sa2v_gcuv_fast; sa2v_gcuv_fast = atoi(l + 10); }   /* ce60-cecpu: GC per-vertex UV conversion leaf 0x41BC60 as C (sa2v_gcuv.c; City Escape queued car models): 0 off, 1 on, 2 verify (GCUV line), 3 mutant */
        else if (!strncmp(l, "elight_nat=", 11)) { extern int sa2v_elight_nat; sa2v_elight_nat = atoi(l + 11); }   /* ce60-mech: enemy-light batch 0x510A00 native (sa2v_elight.c): 0 off, 1 on, 2 verify (ELIGHT line; draws the batch twice), 3 mutant, 4 verify + mutant */
        else if (!strncmp(l, "elight_run=", 11)) { extern int sa2v_elight_run __attribute__((weak)); if (&sa2v_elight_run) sa2v_elight_run = atoi(l + 11); }   /* ce60-skelwalk: 0x510A00 with the per-item state block elided for items 2.. (sa2v_elrun_part.c): 0 off, 1 on, 2 verify (ELRUN line bad), 3 mutant (hash must change), 4 verify mutant (must count bad) */
        else if (!strncmp(l, "small_nat=", 10)) { extern int sa2v_small_nat __attribute__((weak)); if (&sa2v_small_nat) sa2v_small_nat = atoi(l + 10); }   /* ce60-skelwalk (sa2v_smallnat.c): bit 1 = native 0x77F3A0 normalise, 2 = native 0x7ACDE0 memset, 4 = verify (SMALLNAT line mism) */
        else if (!strncmp(l, "uvs_fast=", 9)) { extern int sa2v_uvs_fast; sa2v_uvs_fast = atoi(l + 9); }   /* ce60-mhfr: UV-scroll writer 0x795D60 store loop as C (sa2v_cpkwrap.c): 0 off, 1 on, 2 verify (UVSFAST line), 3 mutant */
        else if (!strncmp(l, "cpk_cache_mut=", 14)) { extern int sa2v_cpk_cache_mut; sa2v_cpk_cache_mut = atoi(l + 14); }   /* cpkcache verify mutants 1-3 (must be caught: CPKCACHE bad > 0) */
        else if (!strncmp(l, "cpk_fast=", 9)) { extern int sa2v_cpk_fast; sa2v_cpk_fast = atoi(l + 9); }   /* fps-char: word-wise compare for the chunkpkt topology cache guard: 0 memcmp, 1 fast, 2 verify (CPKFAST line) */
        else if (!strncmp(l, "strip_fuse=", 11)) { extern int sa2v_strip_fuse; extern void (*sa2v_fz_log)(const char *); sa2v_strip_fuse = atoi(l + 11); sa2v_fz_log = cpu_callback_line; }   /* fps-char: fused 0x42E370 strip loop (needs shadow_nat bit 2): 0 off, 1 on, 2 verify (STRIPFUSE line) */
        else if (!strncmp(l, "mm_fast=", 8)) { extern int sa2v_mm_fast; sa2v_mm_fast = atoi(l + 8); }   /* fps-char: small disjoint memmoves (0x7AB860 native core) without the libc call: 0 off, 1 on, 2 verify (MMFAST line) */
        else if (!strncmp(l, "pgo_dump=", 9)) { extern int sa2v_pgo_dump_key; sa2v_pgo_dump_key = atoi(l + 9); }   /* instrumented PGO build only: write ux0:/data/sa2v/pgo.stream at exit */
        else if (!strncmp(l, "diag_freeze=", 12)) { extern unsigned sa2v_diag_freeze_s; sa2v_diag_freeze_s = (unsigned)atoi(l + 12); }   /* chao-dwalk TEST: the object pass stops from S seconds */
        else if (!strncmp(l, "chao_smerge_at=", 15)) { extern void sa2v_chao_smerge_sched(const char *) __attribute__((weak)); if (sa2v_chao_smerge_sched) sa2v_chao_smerge_sched(l + 15); }   /* chao-dwalk TEST: S:V,... */
        else if (!strncmp(l, "carry_row=", 10)) { extern int sa2v_carry_row __attribute__((weak)); if (&sa2v_carry_row) sa2v_carry_row = atoi(l + 10); }   /* sa2v_carryrow.c: 1 repair non-finite item-row slide floats (default), 0 log only */
        else if (!strncmp(l, "chao_dw=", 8)) { extern int sa2v_chao_dw __attribute__((weak)); if (&sa2v_chao_dw) sa2v_chao_dw = atoi(l + 8); }   /* chao-dwalk: 0 off, 1 native tree walker 0x53FCF0, 2 verify */
        else if (!strncmp(l, "diag_chao_parade=", 17)) { extern unsigned sa2v_diag_parade; sa2v_diag_parade = (unsigned)atoi(l + 17); }   /* chao-dwalk TEST: Chao placed in front of the camera from the freeze on */
        else if (!strncmp(l, "chao_smerge=", 12)) { extern int sa2v_chao_smerge __attribute__((weak)); if (&sa2v_chao_smerge) sa2v_chao_smerge = atoi(l + 12); }   /* chao-dwalk: 0 off, 1 whole-call strip merge, 2 verify, 3 same-cull runs only */
        else if (!strncmp(l, "dtime_prims=", 12)) { extern int sa2v_dc_prims __attribute__((weak)); if (&sa2v_dc_prims) sa2v_dc_prims = atoi(l + 12); }   /* chao-dwalk: DTIME also times the six matrix primitives */
        else if (!strncmp(l, "strip_prof=", 11)) { extern int sa2v_sp_on __attribute__((weak)); if (&sa2v_sp_on) sa2v_sp_on = atoi(l + 11); }   /* chao-diag: STRIPPROF timers on (diagnostic build, SA2V_STRIP_PROF) */
        else if (!strncmp(l, "strip_inl=", 10)) { extern int sa2v_strip_inl; sa2v_strip_inl = atoi(l + 10); }   /* fps-char: inline 0x41BCF0/0x7AB860 in the strip natives: 0 off, 1 on, 2 verify (STRIPINL line) */
        else if (!strncmp(l, "shadow_nat=", 11)) { extern int sa2v_shadow_nat __attribute__((weak)); if (&sa2v_shadow_nat) sa2v_shadow_nat = atoi(l + 11); }   /* shadow-pass natives (sa2v_shadownat.c 0x42EF90 bit 1, 0x42E370 bit 2; sa2v_shadownat2.c 0x42F640 bit 4; costfps: 0x42E570 bit 8, 0x42E520 bit 16, 32 = verify of 0x42E520): 7 = the first three, 31 = all */
        else if (!strncmp(l, "xlu_flush=", 10)) { extern int sa2v_xlu_flush __attribute__((weak)); if (&sa2v_xlu_flush) sa2v_xlu_flush = atoi(l + 10); }   /* native draw-queue flush 0x493A90 (sa2v_xlu_flush.c): 1 = on */
        else if (!strncmp(l, "trig_nat=", 9)) { extern int sa2v_trig_nat __attribute__((weak)); if (&sa2v_trig_nat) sa2v_trig_nat = atoi(l + 9); }   /* native CRT atan2 0x859B6A / acos 0x86BF10 / asin 0x86BC80 (sa2v_trignat.c, docs/TRAFFIC_CAMERA.md): 1 = atan2, 5 = + acos/asin, 2 / 6 = verify (TRIGNAT lines) */
        else if (!strncmp(l, "part_batch=", 11)) { extern int sa2v_part_batch __attribute__((weak)); if (&sa2v_part_batch) sa2v_part_batch = atoi(l + 11); }   /* particle setup batcher (sa2v_partnat.c part_batch block): 1 = skip redundant per-particle setups, 2 = verify (PARTBATCH line), 3 = also replay key transitions from a per-run memo, 4 = verify 3 */
        else if (!strncmp(l, "nce=", 4)) { extern int sa2v_nce_mode __attribute__((weak)); if (&sa2v_nce_mode) sa2v_nce_mode = atoi(l + 4); }   /* NCE native chunk engine (sa2v_nce.h): 0 off (default), 1 serve static chunk geometry from GPU blocks, 2 shadow compare, 3 serve + compare */
        else if (!strncmp(l, "nce_val=", 8)) { extern int sa2v_nce_val __attribute__((weak)); if (&sa2v_nce_val) sa2v_nce_val = atoi(l + 8); }   /* 0 hash a ready entry at the first use per display pass, 1 at every use */
        else if (!strncmp(l, "nce_prob=", 9)) { extern int sa2v_nce_prob __attribute__((weak)); if (&sa2v_nce_prob) sa2v_nce_prob = atoi(l + 9); }   /* passes a ready entry must hash equal before it is served (default 3) */
        else if (!strncmp(l, "nce_leaf=", 9)) { extern int sa2v_nce_leaf __attribute__((weak)); if (&sa2v_nce_leaf) sa2v_nce_leaf = atoi(l + 9); }   /* NCE state-leaf elision: 0 off, 1 skip, 2 verify */
        else if (!strncmp(l, "nce_chain=", 10)) { extern int sa2v_nce_chain __attribute__((weak)); if (&sa2v_nce_chain) sa2v_nce_chain = atoi(l + 10); }   /* NCE: served strips skip the guest draw chain (0x41C620 / 0x41C070 / 0x867D60) */
        else if (!strncmp(l, "nce_l730=", 9)) { extern int sa2v_nce_l730 __attribute__((weak)); if (&sa2v_nce_l730) sa2v_nce_l730 = atoi(l + 9); }   /* NCE: memoised 0x42C730 (0 off, 1 skip, 2 verify) */
        else if (!strncmp(l, "nce_l4d0=", 9)) { extern int sa2v_nce_lm[8] __attribute__((weak)); if (&sa2v_nce_lm) sa2v_nce_lm[0] = atoi(l + 9); }   /* NCE: memoised texture-state leaf 0x42C4D0 (0 off, 1 skip, 2 verify) */
        else if (!strncmp(l, "nce_lca20=", 10)) { extern int sa2v_nce_lm[8] __attribute__((weak)); if (&sa2v_nce_lm) sa2v_nce_lm[1] = atoi(l + 10); }   /* NCE: memoised blend leaf 0x42CA20 */
        else if (!strncmp(l, "nce_walk=", 9)) { extern int sa2v_nce_walk __attribute__((weak)); if (&sa2v_nce_walk) sa2v_nce_walk = atoi(l + 9); }   /* NCE: restricted native twin of the chunk loop for served calls (0 off, 1 on, 2 verify) */
        else if (!strncmp(l, "nce_l56e4d0=", 12)) { extern int sa2v_nce_lm[8] __attribute__((weak)); if (&sa2v_nce_lm) sa2v_nce_lm[3] = atoi(l + 12); }   /* NCE: memoised constant leaf 0x56E4D0 (strip set-up) */
        else if (!strncmp(l, "nce_l424480=", 12)) { extern int sa2v_nce_lm[8] __attribute__((weak)); if (&sa2v_nce_lm) sa2v_nce_lm[4] = atoi(l + 12); }   /* NCE: memoised matrix-slot leaf 0x424480 */
        else if (!strncmp(l, "nce_l3f0=", 9)) { extern int sa2v_nce_lm[8] __attribute__((weak)); if (&sa2v_nce_lm) sa2v_nce_lm[2] = atoi(l + 9); }   /* NCE: memoised material leaf 0x42C3F0 */
        else if (!strncmp(l, "ncx=", 4)) { extern int sa2v_ncx_mode __attribute__((weak)); if (&sa2v_ncx_mode) sa2v_ncx_mode = atoi(l + 4); }   /* NCX: rigid unflagged chunk models drawn from static model-space blocks with the node matrix on the GPU (1), 2 = verify (sa2v_ncx.h) */
        else if (!strncmp(l, "ncx_vskip=", 10)) { extern int sa2v_ncx_vskip __attribute__((weak)); if (&sa2v_ncx_vskip) sa2v_ncx_vskip = atoi(l + 10); }   /* NCX piece 2: a served call skips its CPU vertex pass (1), 2 = verify the stale-slot tracking */
        else if (!strncmp(l, "ncx_shd=", 8)) { extern int sa2v_ncx_shd __attribute__((weak)); if (&sa2v_ncx_shd) sa2v_ncx_shd = atoi(l + 8); }   /* NCX piece 3: the shadow pass of served rigid models from a static position block (1), 2 = verify */
        else if (!strncmp(l, "nce_l730c=", 10)) { extern int sa2v_nce_l730c __attribute__((weak)); if (&sa2v_nce_l730c) sa2v_nce_l730c = atoi(l + 10); }   /* NCE: multi-entry result cache of the light leaf 0x42C730 (needs nce_l730=1); 2 = verify */
        else if (!strncmp(l, "nce_l3f0c=", 10)) { extern int sa2v_nce_l3f0c __attribute__((weak)); if (&sa2v_nce_l3f0c) sa2v_nce_l3f0c = atoi(l + 10); }   /* NCE: result cache of the material colour leaf 0x42C3F0; 2 = verify */
        else if (!strncmp(l, "ncx_vw=", 7)) { extern int sa2v_ncx_vw __attribute__((weak)); if (&sa2v_ncx_vw) sa2v_ncx_vw = atoi(l + 7); }   /* NCX: native dispatch twin of the display-list-mode vertex walker 0x42D270; 2 = verify */
        else if (!strncmp(l, "ncx_40=", 7)) { extern int sa2v_ncx_40 __attribute__((weak)); if (&sa2v_ncx_40) sa2v_ncx_40 = atoi(l + 7) == 1; }   /* NCX: the type-40h strips (0x42F2B0, no UV; env-mapped with composed texgen rows) of rigid type-29h models too (docs/NCX40_20261205.md); default 0, boot key */
        else if (!strncmp(l, "ncx_f29=", 8)) { extern int sa2v_ncx_f29 __attribute__((weak)); if (&sa2v_ncx_f29) sa2v_ncx_f29 = atoi(l + 8) == 1; }   /* NCX: also the FLAGGED calls of rigid type-29h models NCE did not take, from the static block with no matrix override (sa2v_ncx.h, ce60-f29); default 0, live (ab_live=ncx_f29=0/1) */
        else if (!strncmp(l, "ncx_t23=", 8)) { extern int sa2v_ncx_t23 __attribute__((weak)); if (&sa2v_ncx_t23) sa2v_ncx_t23 = atoi(l + 8) == 1; }   /* NCX: rigid type-23h (position + colour) models through the 0x42E750 route too (docs/NCXCOV_20261205.md); default 0, boot key */
        else if (!strncmp(l, "anim_replay=", 12)) { extern int sa2v_anim_replay __attribute__((weak)); if (&sa2v_anim_replay) sa2v_anim_replay = atoi(l + 12); }   /* anim replay class A (sa2v_animreplay.c): 0 off, 1 serve, 2 verify, 3 mutant, 4 timing (servable calls walked stock and timed: ANIMRP servable-walk) */
        else if (!strncmp(l, "anim_replay_v2=", 15)) { extern int sa2v_ar_v2 __attribute__((weak)); if (&sa2v_ar_v2) sa2v_ar_v2 = atoi(l + 15); }   /* 1 = served calls as one v2 run of indexed items on the GXM worker (else front-end draws) */
        else if (!strncmp(l, "anim_replay_prob=", 17)) { extern int sa2v_ar_prob __attribute__((weak)); if (&sa2v_ar_prob) sa2v_ar_prob = atoi(l + 17); }
        else if (!strncmp(l, "anim_replay_b=", 14)) { extern int sa2v_anim_replay_b __attribute__((weak)); if (&sa2v_anim_replay_b) sa2v_anim_replay_b = atoi(l + 14); }   /* anim replay class B (sa2v_animreplay_b.c): 0 off, 1 serve, 2 verify, 3 mutant */
        else if (!strncmp(l, "anim_replay_c=", 14)) { extern int sa2v_anim_replay_c __attribute__((weak)); if (&sa2v_anim_replay_c) sa2v_anim_replay_c = atoi(l + 14); }   /* anim replay class C (sa2v_animreplay_b.c: walks with the other strip drawers, the mech enemies): 0 off, 1 serve, 2 verify, 3 mutant */
        else if (!strncmp(l, "anim_replay_b_prob=", 19)) { extern int sa2v_arb_prob __attribute__((weak)); if (&sa2v_arb_prob) sa2v_arb_prob = atoi(l + 19); }
        else if (!strncmp(l, "ncx_fast=", 9)) { extern int sa2v_ncx_fast __attribute__((weak)); if (&sa2v_ncx_fast) sa2v_ncx_fast = atoi(l + 9); }   /* NCX: served strips skip the compact build (guest values from the entry) */
        else if (!strncmp(l, "ncx_prob=", 9)) { extern int sa2v_ncx_prob __attribute__((weak)); if (&sa2v_ncx_prob) sa2v_ncx_prob = atoi(l + 9); }
        else if (!strncmp(l, "nce_cup=", 8)) { extern int sa2v_nce_cup __attribute__((weak)); if (&sa2v_nce_cup) sa2v_nce_cup = atoi(l + 8); }   /* NCE: unflagged 0x42E1E0 compact draws skip the guest draw chain (1), 2 = verify */
        else if (!strncmp(l, "nce_ca20n=", 10)) { extern int sa2v_nce_ca20n __attribute__((weak)); if (&sa2v_nce_ca20n) sa2v_nce_ca20n = atoi(l + 10); }   /* NCE: the blend leaf 0x42CA20 is skipped when it provably stores nothing (wrapper cache hits + routine early exit); 2 = verify */
        else if (!strncmp(l, "nce_lfn=", 8)) { extern int sa2v_nce_lfn __attribute__((weak)); if (&sa2v_nce_lfn) sa2v_nce_lfn = atoi(l + 8); }   /* NCE: leaves 0x56E4D0 / 0x424480 skipped when the front end already holds their constants; 2 = verify */
        else if (!strncmp(l, "nce_pass=", 9)) { extern int sa2v_nce_pass __attribute__((weak)); if (&sa2v_nce_pass) sa2v_nce_pass = atoi(l + 9); }   /* NCE: unflagged calls (CPU transform) consult the l730 memo as well (needs nce_l730) */
        else if (!strncmp(l, "nce_probe=", 10)) { extern int sa2v_nce_probe __attribute__((weak)); if (&sa2v_nce_probe) sa2v_nce_probe = atoi(l + 10); }   /* NCE: 0 compare the 24 probe words of a ready model at every use (default), 1 only at its first use per display pass (experiment: the probes catch a rewrite inside a pass) */
        else if (!strncmp(l, "nce_prof=", 9)) { extern int sa2v_nce_prof __attribute__((weak)); if (&sa2v_nce_prof) sa2v_nce_prof = atoi(l + 9); }   /* NCE profile: time one 0x42D500 call in N section by section (NCEP lines at the end; tools/nce/np_report.py); 0 off */
        else if (!strncmp(l, "nce_prof_from=", 14)) { extern int sa2v_nce_prof_from __attribute__((weak)); if (&sa2v_nce_prof_from) sa2v_nce_prof_from = atoi(l + 14); }   /* NCE profile: record from S seconds after the process start */
        else if (!strncmp(l, "nce_blocks=", 11)) { extern int sa2v_nce_blocks __attribute__((weak)); if (&sa2v_nce_blocks) sa2v_nce_blocks = atoi(l + 11); }   /* geometry blocks (128 KB vertices + 64 KB indices each, max 16, default 8) */
        else if (!strncmp(l, "cpk_dfill=", 10)) { extern int sa2v_cpk_dfill __attribute__((weak)); if (&sa2v_cpk_dfill) sa2v_cpk_dfill = atoi(l + 10); }   /* ov1203: neon26 zero-copy chunk gather fill (sa2v_chunkpkt_hook.c), default 0 (1 broke City Escape: invisible board, black cars) */
        else if (!strncmp(l, "cpk_e750=", 9)) { extern int sa2v_cpk_e750 __attribute__((weak)); if (&sa2v_cpk_e750) sa2v_cpk_e750 = atoi(l + 9); }   /* poly-pkt: compact draw for 0x42E750 (sa2v_chunkpkt_hook.c): 0 off, 1 on, 2 verify (CPKE750 line) */
        else if (!strncmp(l, "strip_fast=", 11)) { extern int sa2v_strip_fast __attribute__((weak)); if (&sa2v_strip_fast) sa2v_strip_fast = atoi(l + 11); }   /* 0x42E750 entry loop: 0 literal (default), 1 fast, 2 verify (STRIPFAST line; sa2v_native_ninja2.c) */
        else if (!strncmp(l, "efx_nat=", 8)) { extern int sa2v_efx_nat __attribute__((weak)); if (&sa2v_efx_nat) sa2v_efx_nat = atoi(l + 8); }   /* garden effect vertex-vector draw 0x41E650 (sa2v_efxnat.h): 1 = native, 2 = verify (EFXNAT line) */
        else if (!strncmp(l, "env_part=", 9)) { extern int sa2v_env_part __attribute__((weak)); if (&sa2v_env_part) sa2v_env_part = atoi(l + 9); }   /* Green Forest / White Jungle particle quad builder natives 0x491600 / 0x491830 (sa2v_envpart.h): 1 = natives, 2 = verify (ENVPART line) */
        else if (!strncmp(l, "pj_early=", 9)) { extern int sa2v_pj_early __attribute__((weak)); if (&sa2v_pj_early) sa2v_pj_early = atoi(l + 9); }   /* part_job: 1 (default) = post at the tick's first task list, 0 = at the particle task's slot */
        else if (!strncmp(l, "part_job=", 9)) { extern int sa2v_part_job __attribute__((weak)); if (&sa2v_part_job) sa2v_part_job = atoi(l + 9); }   /* sprite-particle task main as a vertex-worker job (sa2v_partjob.inc; needs particle_nat=1 and the vtx_jobs worker): 1 = job, 2 = verify at the slot, 3 = job + window check (PARTJOB line) */
        else if (!strncmp(l, "pdraw_job=", 10)) { extern int sa2v_pdraw_job __attribute__((weak)); if (&sa2v_pdraw_job) sa2v_pdraw_job = atoi(l + 10); }   /* sprite-particle draw walk: the quad builder 0x4911E0 computed ahead on the vertex worker (sa2v_pdrawjob.inc; needs particle_nat=1 and the worker): 1 = job, 2 = verify (PDRAWJOB line) */
        else if (!strncmp(l, "ne_ptcl=", 8)) { extern int sa2v_ne_ptcl __attribute__((weak)); if (&sa2v_ne_ptcl) sa2v_ne_ptcl = atoi(l + 8); }   /* native sprite-particle draw pass (sa2v_neptcl.inc; needs particle_nat=1): 1 = native, 2 = verify against the exact builder (NEPTCL line) */
        else if (!strncmp(l, "mt_ptcl=", 8)) { extern int sa2v_mt_ptcl __attribute__((weak)); if (&sa2v_mt_ptcl) sa2v_mt_ptcl = atoi(l + 8); }   /* MT slice L3 (sa2v_neptcl.inc): the particle walk's pure part as a job on another core; 1 = on, 2 = verify; needs ne_ptcl=1 + a grouped sort (ne_ptcl_sort >= 2) */
        else if (!strncmp(l, "mt_ptcl_core=", 13)) { extern int sa2v_mt_ptcl_core __attribute__((weak)); if (&sa2v_mt_ptcl_core) sa2v_mt_ptcl_core = atoi(l + 13); }   /* its thread's core (default 2) */
        else if (!strncmp(l, "ne_ptcl_sort=", 13)) { extern int sa2v_ne_ptcl_sort __attribute__((weak)); if (&sa2v_ne_ptcl_sort) sa2v_ne_ptcl_sort = atoi(l + 13); g_rx_explicit |= GFXP_X_PSORT; }   /* ne_ptcl: draw a group's quads grouped by texture (1 = additive groups only, 2 = all; VISUAL compromise: overlapping translucent quads of different textures change order) */
        else if (!strncmp(l, "ne_ptcl_merge=", 14)) { extern int sa2v_ne_ptcl_merge __attribute__((weak)); if (&sa2v_ne_ptcl_merge) sa2v_ne_ptcl_merge = atoi(l + 14); }   /* ne_ptcl: 1 = keep the pending run across a setup that changes no device state (exact order) */
        else if (!strncmp(l, "ne_env=", 7)) { extern int sa2v_ne_env __attribute__((weak)); if (&sa2v_ne_env) sa2v_ne_env = atoi(l + 7); }   /* env quad builders 0x491600 / 0x491830: one stitched draw per call instead of one per quad (sa2v_neenv.inc; needs env_part=1) */
        else if (!strncmp(l, "env_fast=", 9)) { extern int sa2v_env_fast __attribute__((weak)); if (&sa2v_env_fast) sa2v_env_fast = atoi(l + 9); }   /* fast exact twin of the env quad builders 0x491600 / 0x491830 (sa2v_envfast.inc; needs env_part=1 + ne_env=1): 1 = on, 2 = verify (ENVFAST line), 3 = on + the stitched strip written directly (no second copy; the vertex cursor advances less), 4 = verify of 3 */
        else if (!strncmp(l, "ne_ptcl_maxv=", 13)) { extern int sa2v_ne_ptcl_maxv __attribute__((weak)); if (&sa2v_ne_ptcl_maxv) sa2v_ne_ptcl_maxv = atoi(l + 13); }   /* ne_ptcl: the longest stitched strip, vertices (default 2640) */
        else if (!strncmp(l, "pd_early=", 9)) { extern int sa2v_pd_early __attribute__((weak)); if (&sa2v_pd_early) sa2v_pd_early = atoi(l + 9); }   /* pdraw_job: 0 (default) = post at the walk, 1 = at the display pass entry (the worker has the display time before the walk) */
        else if (!strncmp(l, "coll_job=", 9)) { extern int sa2v_coll_job __attribute__((weak)); if (&sa2v_coll_job) sa2v_coll_job = atoi(l + 9); }   /* collision pair pass 0x486190 as a job on its own worker core (sa2v_colljob.c): 0 off (default), 1 on, 2 verify, 3 window check */
        else if (!strncmp(l, "coll_job_skip=", 14)) { extern uint64_t sa2v_cj_skip_levels __attribute__((weak)); if (&sa2v_cj_skip_levels) sa2v_cj_skip_levels = strtoull(l + 14, NULL, 0); }   /* LevelIDs bit mask where coll_job stays inline (default bit 5 Pumpkin Hill) */
        else if (!strncmp(l, "coll_job_join=", 14)) { extern int sa2v_cj_join_list __attribute__((weak)); if (&sa2v_cj_join_list) sa2v_cj_join_list = atoi(l + 14); }   /* coll_job: the first task list that joins (0 default, exact; 1 = list 0 overlaps too) */
        else if (!strncmp(l, "coll_job_disp=", 14)) { extern int sa2v_cj_disp __attribute__((weak)); if (&sa2v_cj_disp) sa2v_cj_disp = atoi(l + 14); }   /* coll_job: 1 = also join before the display passes */
        else if (!strncmp(l, "coll_job_fast=", 14)) { extern volatile int sa2v_cj_fast __attribute__((weak)); if (&sa2v_cj_fast) sa2v_cj_fast = atoi(l + 14); }   /* coll_job: 1 = the fast C job copy of the item-response handlers (tools/jobtwin/ctwin.py fast; same stores logged), 0 default */
        else if (!strncmp(l, "coll_job_core=", 14)) g_cj_core = atoi(l + 14);
        else if (!strncmp(l, "coll_job_prio=", 14)) g_cj_prio = atoi(l + 14);
        else if (!strncmp(l, "pipe_steal=", 11)) { extern int sa2v_pipe_steal __attribute__((weak)); if (&sa2v_pipe_steal) sa2v_pipe_steal = atoi(l + 11); }   /* native-pipe: coll_job steal-back at the join (docs/NATIVE_PIPE.md), default 0 */
        else if (!strncmp(l, "pipe_prio=", 10)) { extern volatile int sa2v_pipe_prio __attribute__((weak)); if (&sa2v_pipe_prio) sa2v_pipe_prio = (int)strtol(l + 10, NULL, 0); }   /* native-pipe: bit 0 coll_job worker, bit 1 vtx worker at prio 159 */
        else if (!strncmp(l, "pipe_cj_prio=", 13)) { extern int sa2v_pipe_cj_prio __attribute__((weak)); const int v = atoi(l + 13); if (&sa2v_pipe_cj_prio && v >= 64 && v <= 191) sa2v_pipe_cj_prio = v; }
        else if (!strncmp(l, "pipe_vj_prio=", 13)) { extern int sa2v_pipe_vj_prio __attribute__((weak)); const int v = atoi(l + 13); if (&sa2v_pipe_vj_prio && v >= 64 && v <= 191) sa2v_pipe_vj_prio = v; }
        else if (!strncmp(l, "coll_job_spin=", 14)) g_cj_spin = atoi(l + 14);
        else if (!strncmp(l, "skin_job_min=", 13)) { extern int sa2v_skj_min __attribute__((weak)); if (&sa2v_skj_min) sa2v_skj_min = atoi(l + 13); }   /* skin_job: ops with fewer entries run inline (default 512) */
        else if (!strncmp(l, "ne_skin=", 8)) { extern void sa2v_nskin_set(int) __attribute__((weak)); if (sa2v_nskin_set) sa2v_nskin_set(atoi(l + 8)); }   /* native-char2: NEON weighted vertex loops 0x42ED60 / 0x42EF90 (sa2v_nskin.h): 0 off, 1 on, 2 verify (NSKIN lines) */
        else if (!strncmp(l, "nskin_prof=", 11)) { extern void sa2v_nskin_set_prof(int) __attribute__((weak)); if (sa2v_nskin_set_prof) sa2v_nskin_set_prof(atoi(l + 11)); }   /* native-char2: per-pass weighted-loop timers in every arm (NSKIN prof lines) */
        else if (!strncmp(l, "skin_job=", 9)) { extern int sa2v_skin_job __attribute__((weak)); if (&sa2v_skin_job) sa2v_skin_job = atoi(l + 9); }   /* the weighted vertex loops 0x42ED60 / 0x42EF90 split between main and the vtx_jobs worker (sa2v_skinjob.c; needs the worker): 0 off, 1 split, 2 verify (SKINJOB line) */
        else if (!strncmp(l, "dl_job=", 7)) { extern int sa2v_dl_job __attribute__((weak)); if (&sa2v_dl_job) sa2v_dl_job = atoi(l + 7); }   /* Dry Lagoon swarm children update (0x647AE0 -> 0x4E69B0) as a vertex-worker job (sa2v_dljob.c; needs the vtx_jobs worker): 1 = job, 2 = verify at the slot, 3 = job + window check (DLJOB line) */
        else if (!strncmp(l, "part_fast=", 10)) { extern int sa2v_part_fast __attribute__((weak)); if (&sa2v_part_fast) sa2v_part_fast = atoi(l + 10); }   /* sprite-particle callback 0x6C9F90 as exact single-precision arithmetic (Aquatic Mine: 952 a tick) */
        else if (!strncmp(l, "quad_fast=", 10)) { extern int sa2v_quad_fast __attribute__((weak)); if (&sa2v_quad_fast) sa2v_quad_fast = atoi(l + 10); }   /* sprite-particle quad builder 0x4911E0 as exact plain C (sa2v_quadfast.inc; Aquatic Mine: ~950 quads a frame; needs particle_nat=1|2) */
        else if (!strncmp(l, "part_ftol=", 10)) { extern int sa2v_part_ftol __attribute__((weak)); if (&sa2v_part_ftol) sa2v_part_ftol = atoi(l + 10); }   /* sprite-particle callback 0x6C9F90: its two _ftol calls done in place (sa2v_partnat.c PN_FTOL; needs particle_nat=1|2): 0 = as the guest, 1 = inline */
        else if (!strncmp(l, "particle_nat=", 13)) { extern int sa2v_particle_nat __attribute__((weak)); if (&sa2v_particle_nat) sa2v_particle_nat = atoi(l + 13); }   /* sprite-particle task natives 0x491BE0 (sa2v_partnat.c): 1 = natives, 2 = verify (PARTNAT line) */
        else if (!strncmp(l, "rand_nat=", 9)) { extern int sa2v_rand_nat __attribute__((weak)); if (&sa2v_rand_nat) sa2v_rand_nat = atoi(l + 9); }   /* native CRT rand 0x7A89D8 without its 4 import calls (sa2v_randnat.c): 1 = native, 2 = verify (RANDNAT line) */
        else if (!strncmp(l, "cam_soa=", 8)) { extern int sa2v_cam_soa __attribute__((weak)); if (&sa2v_cam_soa) sa2v_cam_soa = atoi(l + 8); }   /* 1 = Wave 30B NEON camera-area pre-filter (sa2v_camnat.c; default 0 since 2026-12-19: White Jungle opening camera differs with it) */
        else if (!strncmp(l, "cam_nat=", 8)) { extern int sa2v_cam_nat __attribute__((weak)); if (&sa2v_cam_nat) sa2v_cam_nat = atoi(l + 8); }   /* camera area loop natives (sa2v_camnat.c): 3 = exact natives, 7 = + certain-miss skips */
        else if (!strncmp(l, "wq=", 3)) { extern int sa2v_wq __attribute__((weak)); if (&sa2v_wq) sa2v_wq = atoi(l + 3); }   /* world-query service (sa2v_wq.c, docs/WORLD_QUERY.md): bit 1 lean ClipObject, 2 lean CheckDistance, 4 SET sweep mirror, 16 verify */
        else if (!strncmp(l, "qw1=", 4)) { extern int sa2v_qw1 __attribute__((weak)); if (&sa2v_qw1) sa2v_qw1 = (int)strtoul(l + 4, NULL, 0); }   /* qw1 (sa2v_qw1.c, tools/qw1): exact x86c natives of 15 hot translated functions, bit i = SET[i] (see its header), 0x80000000 = hardware verify (QW1 line); default 0 */
        else if (!strncmp(l, "qw2=", 4)) { extern int sa2v_qw2 __attribute__((weak)); if (&sa2v_qw2) sa2v_qw2 = (int)strtoul(l + 4, NULL, 0); }   /* qw2 (sa2v_qw2.c, tools/qw2): batch 2: exact x86c natives of hot translated functions, bit i = SET[i] (see its header), 0x80000000 = hardware verify (QW2 line); default 0 */
        else if (!strncmp(l, "qw3=", 4)) { extern int sa2v_qw3 __attribute__((weak)); if (&sa2v_qw3) sa2v_qw3 = (int)strtoul(l + 4, NULL, 0); }   /* qw3 (sa2v_qw3.c, tools/qw3): batch 3: exact x86c natives of hot translated functions, bit i = SET[i] (see its header), 0x80000000 = hardware verify (QW3 line); default 0 */
        else if (!strncmp(l, "x87w=", 5)) { extern int sa2v_x87w; sa2v_x87w = (int)strtol(l + 5, NULL, 0); }   /* x87-twins: exact lean twins with redo (sa2v_x87w.h, docs/X87_TWINS.md): bit 1 0x42B400, 2 0x4926D0, 4 0x783A30, 0x100 verify; 0 off */
        else if (!strncmp(l, "fastr24=", 8)) { extern int sa2v_fastr24; sa2v_fastr24 = atoi(l + 8); }   /* lean PC24 rounding in the hot natives (sa2v_lean.h, docs/LEAN_ROUND.md): 0 exact, 1 all groups, 0x10000 per-call flag check */
        else if (!strncmp(l, "set_nat=", 8)) { extern int sa2v_set_nat __attribute__((weak)); if (&sa2v_set_nat) sa2v_set_nat = atoi(l + 8); }   /* SET loader sweep native (sa2v_setnat.c) */
        else if (!strncmp(l, "coll_ax=", 8)) { extern int sa2v_coll_ax __attribute__((weak)); if (&sa2v_coll_ax) sa2v_coll_ax = atoi(l + 8); }   /* 0x48CE40 axis-polygon certain-miss skips at any slot (sa2v_landskip.h lq_axis; needs land_skip bit 1): 1 on, 2 parity (both rules every call, COLLAX line); 0 off */
        else if (!strncmp(l, "ce40_memo=", 10) || !strncmp(l, "coll_memo48=", 12)) { extern int sa2v_ce40_memo __attribute__((weak)); if (&sa2v_ce40_memo) sa2v_ce40_memo = atoi(l + (l[0] == 'c' && l[1] == 'e' ? 10 : 12)); }   /* 0x48CE40 polygon-frame memo (sa2v_collmemo.h), key ce40_memo (alias coll_memo48; NOT coll_memo = the 0x48C5E0 memo): 1 = memo, 2 = verify (CE40MEMO line) */
        else if (!strncmp(l, "land_skip=", 10)) { extern int sa2v_land_skip __attribute__((weak)); if (&sa2v_land_skip) sa2v_land_skip = atoi(l + 10); }   /* 0x48CE40 certain-miss skips (sa2v_landskip.h): 1 = plane test, 3 = + in-plane test */
        else if (!strncmp(l, "skel_prof=", 10)) { extern int sa2v_skel_prof __attribute__((weak)); if (&sa2v_skel_prof) sa2v_skel_prof = atoi(l + 10); }   /* diagnostic: SKELPROF lines (per-walk node matrix / callback / chunk draw time, sa2v_skelnat.c) */
        else if (!strncmp(l, "skel_pf=", 8)) { extern int sa2v_skel_pf __attribute__((weak)); if (&sa2v_skel_pf) sa2v_skel_pf = atoi(l + 8); }   /* ce60-chunk780: walk cache hints (sa2v_skelnat.c), 0 off, bit 1 key arrays, 2 next nodes */
        else if (!strncmp(l, "skel_nat=", 9)) { extern int sa2v_skel_nat __attribute__((weak)); if (&sa2v_skel_nat) sa2v_skel_nat = atoi(l + 9); }   /* P4-A native Ninja tree walk 0x782420 (sa2v_skelnat.c) */
        else if (!strncmp(l, "cam_glue=", 9)) { extern int sa2v_cam_glue __attribute__((weak)); if (&sa2v_cam_glue) sa2v_cam_glue = atoi(l + 9); }   /* 0x77F3A0 + matrix leaves without the guest call in the ninja2 x86c natives (sa2v_camglue.h): 1 on, 3 = 77F3A0 only, 4 = leaves only, 2 = verify (CAMGLUE line) */
        else if (!strncmp(l, "leaf_inline=", 12)) { extern int sa2v_leaf_inline __attribute__((weak)); if (&sa2v_leaf_inline) sa2v_leaf_inline = atoi(l + 12); }   /* P4-C matrix leaves without the guest call (sa2v_leafdirect.h) */
        else if (!strncmp(l, "deform_job=", 11)) { extern int sa2v_deform_job __attribute__((weak)); if (&sa2v_deform_job) sa2v_deform_job = atoi(l + 11); }   /* 0x4479E0 vertex loop as a core-3 job (sa2v_deformnat.c, docs/DEFORM_JOB.md; 2 = verify) */
        else if (!strncmp(l, "deform_stats=", 13)) { extern int sa2v_deform_stats; sa2v_deform_stats = atoi(l + 13); }   /* diagnostic: DEFORMSTAT lines (0x4479E0 per type) */
        else if (!strncmp(l, "dfj_hunt=", 9)) { extern int sa2v_dfj_hunt __attribute__((weak)); if (&sa2v_dfj_hunt) sa2v_dfj_hunt = atoi(l + 9); }   /* the hunters' deform calls (Knuckles 0x0F, Rouge 0x11) as a core-3 job (sa2v_deformnat.c, docs/DFJ_HUNT.md; 2 = verify; needs deform_nat2=1 / deform_nat3=1) */
        else if (!strncmp(l, "deform_nat=", 11)) { extern int sa2v_deform_nat __attribute__((weak)); if (&sa2v_deform_nat) sa2v_deform_nat = atoi(l + 11); }   /* 0x4479E0 type 0x12 fast exact native (sa2v_deformnat.c) */
        else if (!strncmp(l, "deform_nat2=", 12)) { extern int sa2v_deform_nat2; sa2v_deform_nat2 = atoi(l + 12); }   /* 0x4479E0 types 0x0F / 0x13 fast exact native: 1 = on, 2 = hardware verify (DEFORMV line; sa2v_deformnat.c) */
        else if (!strncmp(l, "deform_nat3=", 12)) { extern int sa2v_deform_nat3; sa2v_deform_nat3 = atoi(l + 12); g_rx_explicit |= GFXP_X_NAT3; }   /* 0x4479E0 types 0x11 / 0x0D / 0x00 (stock Rouge / Knuckles) fast exact native: 1 = on, 2 = hardware verify (DEFORMV3 line; sa2v_deformnat.c) */
        else if (!strncmp(l, "coll_nat=", 9)) { extern int sa2v_coll_nat __attribute__((weak)); if (&sa2v_coll_nat) sa2v_coll_nat = atoi(l + 9); }   /* collision pair pass 0x486190 (sa2v_collnat.c): 1 = exact natives, 3 = + pair skips, 7 = + response skips */
        else if (!strncmp(l, "sort_disp=", 10)) { extern int sa2v_sort_disp __attribute__((weak)); if (&sa2v_sort_disp) sa2v_sort_disp = atoi(l + 10); }   /* sorted display 0x470D20 (sa2v_sortdisp.c): 1 = exact x86c native, 2 = verify (SORTDISP line), 3 = stable merge sort path */
        else if (!strncmp(l, "coll_resp2=", 11)) { extern int sa2v_coll_resp2 __attribute__((weak)); if (&sa2v_coll_resp2) sa2v_coll_resp2 = atoi(l + 11); }   /* item-response handlers 0x480C50 / 0x47FFC0 / 0x47F920 / 0x483450 / 0x484460 (sa2v_collresp2.c): 1 = exact x86c natives, 2 = verify (COLLRESP2 line) */
        else if (!strncmp(l, "coll_rskip=", 11)) { extern int sa2v_coll_rskip __attribute__((weak)); if (&sa2v_coll_rskip) sa2v_coll_rskip = atoi(l + 11); }   /* hunt-obj far-miss filter of the item response 0x485620 (sa2v_collresp.c, end): 0 off (default), 1 skip, 2 verify (RSKIP line, BAD must be 0) */
        else if (!strncmp(l, "wj_fly=", 7)) { extern int sa2v_wj_fly __attribute__((weak)); if (&sa2v_wj_fly) sa2v_wj_fly = atoi(l + 7); }   /* White Jungle firefly update 0x630550 (sa2v_wjfly.c): 1 = exact x86c native, 2 = verify (WJFLY line) */
        else if (!strncmp(l, "fly_fast=", 9)) { extern int sa2v_wj_flyfast __attribute__((weak)), sa2v_gf_flyfast __attribute__((weak)); const int v_ = atoi(l + 9); if (&sa2v_wj_flyfast) sa2v_wj_flyfast = v_ & 1; if (&sa2v_gf_flyfast) sa2v_gf_flyfast = (v_ >> 1) & 1; }   /* ce60-objwj (sa2v_flyfast.h): exact single-precision point loops inside the wj_fly / gf_fly natives: bit 1 WJ 0x630550, bit 2 GF 0x5EE270 (need wj_fly / gf_fly 1, or 2 to verify them); default 0 */
        else if (!strncmp(l, "gf_fly=", 7)) { extern int sa2v_gf_fly __attribute__((weak)); if (&sa2v_gf_fly) sa2v_gf_fly = atoi(l + 7); }   /* Green Forest particle-cloud update native 0x5EE270 (sa2v_gffly.c): 1 = native, 2 = verify (GFFLY line) */
        else if (!strncmp(l, "golem_coll=", 11)) { extern int sa2v_golem_coll __attribute__((weak)); if (&sa2v_golem_coll) sa2v_golem_coll = atoi(l + 11); }   /* dynamic-collision rebuild walk 0x48B9F0 + 0x48B610 / 0x48B510 / 0x4974F0 (sa2v_golemcoll.c): 1 = exact x86c natives, 2 = verify (GOLEMCOLL line) */
        else if (!strncmp(l, "lst_dev=", 8)) { extern int sa2v_lst_dev __attribute__((weak)); if (&sa2v_lst_dev) sa2v_lst_dev = atoi(l + 8); }   /* native-lst: the lean chain's shader set direct into the FE (sa2v_objdraw.c lst_stage; needs lst_sel=1): 0 thunk, 1 direct, 2 check (LSTSEL line "dev mode") */
        else if (!strncmp(l, "lst_fa=", 7)) { extern int sa2v_lst_fa; sa2v_lst_fa = atoi(l + 7); }   /* native-lst: 0x41FA60 by land_nat3's state-8 tail, every caller (sa2v_lstfa.inc): 0 off, 1 lean, 2 verify (LSTFA line) */
        else if (!strncmp(l, "lst_sel=", 8)) { extern int sa2v_lst_sel __attribute__((weak)); if (&sa2v_lst_sel) sa2v_lst_sel = atoi(l + 8); }   /* native-lst: lean shader-select chain 0x41B1F0 (sa2v_objdraw.c lst_run): 0 off, 1 lean, 2 verify (LSTSEL line) */
        else if (!strncmp(l, "obj_draw=", 9)) { extern int sa2v_obj_draw __attribute__((weak)); if (&sa2v_obj_draw) sa2v_obj_draw = atoi(l + 9); }   /* shader-select chain 0x41B1F0 natives (sa2v_objdraw.c): 0 off, 1 native, 2 verify */
        else if (!strncmp(l, "draw_wrap=", 10)) { extern int sa2v_draw_wrap __attribute__((weak)); if (&sa2v_draw_wrap) sa2v_draw_wrap = atoi(l + 10); }   /* per-draw wrappers 0x716520/0x42E6C0/0x42D340/0x421320 + glue 0x41C070/0x867D60 natives (sa2v_drawwrap.c): 0 off, 1 native, 2 verify */
        else if (!strncmp(l, "chunk_merge=", 12)) { extern int sa2v_chunk_merge __attribute__((weak)); if (&sa2v_chunk_merge) sa2v_chunk_merge = atoi(l + 12); }   /* chunk-pipe: consecutive strip chunks with the same set-up share one submit (sa2v_native_ninja2.c): 0 off, 1 on, 2 verify (CHUNKMERGE lines) */
        else if (!strncmp(l, "chunk_strip=", 12)) { extern int sa2v_chunk_strip __attribute__((weak)); if (&sa2v_chunk_strip) sa2v_chunk_strip = atoi(l + 12); }
        else if (!strncmp(l, "cpk_nocopy=", 11)) { extern int sa2v_cpk_nocopy __attribute__((weak)); if (&sa2v_cpk_nocopy) sa2v_cpk_nocopy = atoi(l + 11); }   /* costfps: sealed topology-cache entries without the list-byte copy (sa2v_chunkpkt.c): 0 none, 1 kinds 2 / 3 (cpk_slot, default), 2 every kind (a list once rewritten in place keeps its copy) */
        else if (!strncmp(l, "cpk_uvref=", 10)) { extern int sa2v_cpk_uvref __attribute__((weak)); if (&sa2v_cpk_uvref) sa2v_cpk_uvref = atoi(l + 10); }   /* Wave 20: in-place UV refresh for 0x795D60 UV-scrolled strip lists (default 1) */
        else if (!strncmp(l, "cpk_slot=", 9)) { extern int sa2v_cpk_slot __attribute__((weak)); if (&sa2v_cpk_slot) sa2v_cpk_slot = atoi(l + 9); }   /* costfps: compact (indexed) draw for the slot-reading strip drawers 0x42F2B0 / 0x42F0B0 (sa2v_native_ninja2.c, topology cache kinds 2 / 3): 0 off, 1 on, 2 verify (CPKSLOT line) */
        else if (!strncmp(l, "wpf=", 4)) { extern int sa2v_wpf __attribute__((weak)); if (&sa2v_wpf) sa2v_wpf = atoi(l + 4); }   /* cost-lever: software prefetch (PLD) for the strip / vertex loops, sa2v_wpf.h: bits 1 destination, 2 strip list, 4 slots, 8 weighted source, 16 demand loads instead of PLD for 1 / 2; 0 off (default) */
        else if (!strncmp(l, "strip_env=", 10)) { extern int sa2v_strip_env __attribute__((weak)); if (&sa2v_strip_env) sa2v_strip_env = atoi(l + 10); }   /* costfps: 0x42F0B0 (environment-mapped strips, e.g. Metal Knuckles) as C, the 0x42F2B0 body with stride 6 (sa2v_native_ninja2.c): 0 translated, 1 on, 2 verify of its entry loop (STRIPENV line) */   /* chunk-pipe: 0x42F2B0 strip drawer as C (sa2v_native_ninja2.c): 0 translated, 1 on, 2 verify of its entry loop (CHUNKSTRIP line) */
        else if (!strncmp(l, "vtx_garden_inline=", 18)) { extern int sa2v_vtx_garden_inline __attribute__((weak)); if (&sa2v_vtx_garden_inline) sa2v_vtx_garden_inline = atoi(l + 18); }   /* 1 = Chao garden / Kindergarten / lobby: vertex jobs run inline as vtx_jobs=0 (sa2v_vtxjob.c) */
        else if (!strncmp(l, "vtx_big=", 8)) { extern int sa2v_vtx_big __attribute__((weak)); if (&sa2v_vtx_big) sa2v_vtx_big = atoi(l + 8); }   /* 1 = vertex-job snapshots for transform ops over 32 KB too (second 128 KB ring segment only while such ops occur; sa2v_vtxjob.c); default 0 */
        else if (!strncmp(l, "vtx_nocopy=", 11)) { extern int sa2v_vtx_nocopy __attribute__((weak)); if (&sa2v_vtx_nocopy) sa2v_vtx_nocopy = atoi(l + 11); }   /* neon33: 1 = zero-copy o->sd = g + src for XF29/XF2C, 2 = verify */
        else if (!strncmp(l, "shd_job=", 8)) { extern int sa2v_shd_job __attribute__((weak)); if (&sa2v_shd_job) sa2v_shd_job = atoi(l + 8); }   /* neon34: 1 = defer 0x42EF90 shadow skinning + NCX shadow gather to vtx_jobs worker */
        else if (!strncmp(l, "vtx_steal=", 10)) { extern int sa2v_vtx_steal __attribute__((weak)); if (&sa2v_vtx_steal) sa2v_vtx_steal = atoi(l + 10); }   /* chunk-pipe: main runs the head vertex-job op itself instead of sleeping on the worker (sa2v_vtxjob.c): 0 off, 1 on, 2 verify (VTXSYNC line) */
        else if (!strncmp(l, "chunk_fuse=", 11)) { extern int sa2v_chunk_fuse __attribute__((weak)); if (&sa2v_chunk_fuse) sa2v_chunk_fuse = atoi(l + 11); }   /* chunk-fuse: constant-upload leaves 0x56E4D0/0x56E470/0x424480 on the direct route (sa2v_chunkfuse.c): 0 off, 1 leaves, 2 leaves verify, 3 leaves + vertex-job range sync, 4 verify of both, 5 + 0x42C3F0 / 0x41FA60 routes, 6 verify of all (CHUNKFUSE lines) */
        else if (!strncmp(l, "chunk_glue=", 11)) { extern int sa2v_chunk_glue __attribute__((weak)); if (&sa2v_chunk_glue) sa2v_chunk_glue = atoi(l + 11); }   /* chunk glue 0x41C620/0x42C4D0/0x42CA20 natives + the 0x41F620/0x4241E0 direct route (sa2v_chunkglue.c): 0 off, 1 on, 2 verify (bits 4 no route, 8 no natives) */
        else if (!strncmp(l, "rq_const=", 9)) { extern void sa2v_nrq_set(int, int); extern int sa2v_rq_up; sa2v_nrq_set(atoi(l + 9), sa2v_rq_up); }   /* native render queue (docs/NATIVE_RQ.md): constant-upload memos, bit 1 sites / 2 dl_obj matrix cache / 4 verify */
        else if (!strncmp(l, "rq_up=", 6)) { extern void sa2v_nrq_set(int, int); extern int sa2v_rq_const; extern volatile int sa2v_gt_rq_up; const int v = atoi(l + 6); sa2v_nrq_set(sa2v_rq_const, v); sa2v_gt_rq_up = v & 0x17; }   /* bit 16 (native-mt E / F): job arenas + in-place UP draws (mt_ptcl=4) */   /* native render queue (docs/NATIVE_RQ.md): UP data written once. Any non-zero value allocates the 4-slice UP ring at boot; mode bits 1 deferred-fill draws, 2 inline UP draws, 4 verify (8 = allocate only) */
        else if (!strncmp(l, "rq_time=", 8)) { extern volatile int sa2v_rq_time; sa2v_rq_time = atoi(l + 8); }   /* native render queue: per-core microsecond timing of the UP paths (RQTIME lines at every rq_up / rq_const switch and at exit) */
        else if (!strncmp(l, "rq_stat=", 8)) { extern int sa2v_rq_stat; sa2v_rq_stat = atoi(l + 8); }   /* native render queue: per-call-site counters (RQ / RQCONST lines) */
        else if (!strncmp(l, "dl_wide=", 8)) { extern int sa2v_dl_wide __attribute__((weak)); if (&sa2v_dl_wide) sa2v_dl_wide = atoi(l + 8); }   /* dl2: dl_obj's deferral also at the other 0x424350 callers (0x41FDE0 model path, sa2v_dlobj.c); needs dl_obj 1..3 */
        else if (!strncmp(l, "mesh_pf=", 8)) { extern int sa2v_mesh_pf __attribute__((weak)); if (&sa2v_mesh_pf) sa2v_mesh_pf = atoi(l + 8); }   /* land-mesh walk prefetch (sa2v_meshpf.h): bits 1 on, 2 MESHPF counters, 4 chain record; 0 off */
        else if (!strncmp(l, "sensor_cache=", 13)) { extern int sa2v_sensor_cache __attribute__((weak)); if (&sa2v_sensor_cache) sa2v_sensor_cache = atoi(l + 13); }   /* polygon-pool mirror for the 0x48C290 scan (sa2v_sensorc.h): 1 on, 2 verify; 0 off */
        else if (!strncmp(l, "mesh_pf_d=", 10)) { extern int sa2v_mesh_pf_d __attribute__((weak)); if (&sa2v_mesh_pf_d) sa2v_mesh_pf_d = atoi(l + 10); }   /* records ahead 1..16 (default 4) */
        else if (!strncmp(l, "fastnat=", 8)) { extern int sa2v_fastnat __attribute__((weak)); if (&sa2v_fastnat) sa2v_fastnat = atoi(l + 8); }   /* 0x48C290 float pre-test scan (sa2v_fastnat.h): 1 = on, 2 = verify (FASTNAT line) */
        else if (!strncmp(l, "perdraw=", 8)) { extern int sa2v_perdraw __attribute__((weak)); if (&sa2v_perdraw) sa2v_perdraw = atoi(l + 8); }   /* the natives' device-wrapper calls without the dispatcher hop (sa2v_perdraw.c): 1 = direct, 2 = verify (PERDRAW line) */
        else if (!strncmp(l, "hunt=", 5)) { extern int sa2v_hunt __attribute__((weak)); if (&sa2v_hunt) sa2v_hunt = atoi(l + 5); }   /* hunter sensor-chain natives 0x48E8C0 / 0x494DF0 / 0x4951C0 / 0x461F10 (sa2v_hunt.c): 1 = exact x86c natives, 2 = verify (HUNT line) */
        else if (!strncmp(l, "hunt_mask=", 10)) { extern int sa2v_hunt_mask __attribute__((weak)); if (&sa2v_hunt_mask) sa2v_hunt_mask = atoi(l + 10); }   /* which of the four (bits 1 0x4951C0, 2 0x494DF0, 4 0x48E8C0, 8 0x461F10; default 15) */
        else if (!strncmp(l, "hunt2=", 6)) { extern int sa2v_hunt2 __attribute__((weak)); if (&sa2v_hunt2) sa2v_hunt2 = atoi(l + 6); }   /* hunter main 0x728D70 + 0x72A520 / 0x7358A0 / 0x461060 natives (sa2v_hunt2.c): 1 = exact x86c natives, 2 = verify (HUNT2 line) */
        else if (!strncmp(l, "hunt2_mask=", 11)) { extern int sa2v_hunt2_mask __attribute__((weak)); if (&sa2v_hunt2_mask) sa2v_hunt2_mask = atoi(l + 11); }   /* which of the four (bits 1 0x728D70, 2 0x72A520, 4 0x7358A0, 8 0x461060; default 15) */
        else if (!strncmp(l, "r24x=", 5)) { extern int sa2v_r24x __attribute__((weak)); if (&sa2v_r24x) { sa2v_r24x = atoi(l + 5); if (sa2v_r24x == 2) { extern int sa2v_r24x_force __attribute__((weak)); if (&sa2v_r24x_force) sa2v_r24x_force = 1; } } }   /* fast exact PC24 rounding in the x86c natives (runtime/native/sa2v_r24x.h): 0 = exact as before, 1 = fast, 2 = verify (every segment forced to bail, R24X line) */
        else if (!strncmp(l, "dl_obj=", 7)) { extern int sa2v_dl_obj __attribute__((weak)); extern void sa2v_dlobj_install(void) __attribute__((weak)); if (&sa2v_dl_obj) sa2v_dl_obj = atoi(l + 7); if (sa2v_dlobj_install) sa2v_dlobj_install(); }   /* deferred 0x424350 model-matrix uploads at the 0x42D340 / 0x42D500 sites (sa2v_dlobj.c): 0 off, 1 defer, 2 verify */
        else if (!strncmp(l, "coll_resp=", 10)) { extern int sa2v_coll_resp __attribute__((weak)); if (&sa2v_coll_resp) sa2v_coll_resp = atoi(l + 10); }   /* item-response miss path 0x485620 (sa2v_collresp.c): 1 = exact native miss path */
        else if (!strncmp(l, "coll_grid=", 10)) { extern int sa2v_coll_grid; sa2v_coll_grid = atoi(l + 10); }   /* land-table grid of 0x47D160 (sa2v_landgrid.c, hook in sa2v_native_ninja2.c): 1 = skip the proven misses */
        else if (!strncmp(l, "mtx_direct=", 11)) { extern int sa2v_mtx_direct __attribute__((weak)); if (&sa2v_mtx_direct) sa2v_mtx_direct = atoi(l + 11); }   /* sa2v_mtxdirect.h: matrix leaves 0x426CC0 / 0x426E40 direct at the CALL sites of drawwrap (1), shadownat2 (2), sortdisp (4); +8 = verify (MTXDIRECT line) */
        else if (!strncmp(l, "mtx_fuse=", 9)) { extern int sa2v_mtx_fuse __attribute__((weak)); if (&sa2v_mtx_fuse) sa2v_mtx_fuse = atoi(l + 9); }   /* sa2v_stagenat.c: 0x647CA0 (Dry Lagoon swarm child display) with the three matrix leaves fused (1), + hardware verify (2: MTXFUSE counters in the STAGENATV line) */
        else if (!strncmp(l, "ring_nat=", 9)) { extern int sa2v_ring_nat __attribute__((weak)); if (&sa2v_ring_nat) sa2v_ring_nat = atoi(l + 9); }   /* ov26-tick1: native ring_step 0x6C0F80 (sa2v_ticknat.c), 0 translated (default) */
        else if (!strncmp(l, "fish_nat=", 9)) { extern int sa2v_fish_nat __attribute__((weak)); if (&sa2v_fish_nat) sa2v_fish_nat = atoi(l + 9); }   /* ov26-tick1: native fish school step 0x63F450 (sa2v_ticknat.c) */
        else if (!strncmp(l, "acl_nat=", 8)) { extern int sa2v_acl_nat __attribute__((weak)); if (&sa2v_acl_nat) sa2v_acl_nat = atoi(l + 8); }   /* ov26-tick1: native AddToCollisionList 0x47E750 (sa2v_ticknat.c): 1 native, 2 verify (TICKNATC) */
        else if (!strncmp(l, "tick_nat=", 9)) { extern int sa2v_ring_nat __attribute__((weak)), sa2v_fish_nat __attribute__((weak)); const int v_ = atoi(l + 9); if (&sa2v_ring_nat) { extern void sa2v_tick_nat_apply(int); sa2v_tick_nat_apply(v_); } }   /* bit 1 ring, 2 fish, 4 verify, 8 acl_nat, 16 am_nat (all), 32 ce_nat, 64 dl_nat, 128 wj_nat */
        else if (!strncmp(l, "am_nat=", 7)) { extern int sa2v_am_nat __attribute__((weak)); if (&sa2v_am_nat) sa2v_am_nat = atoi(l + 7); }   /* ov26-tick1 AM natives (sa2v_ticknat.c tail2): bits 1 0x4D6AD0, 2 0x4D8790, 4 0x6D0AD0, 8 0x4DA7A0, 32 0x4DA1E0, 64 0x4D7670, 16 verify */
        else if (!strncmp(l, "dl_nat=", 7)) { extern int sa2v_dl_nat __attribute__((weak)); if (&sa2v_dl_nat) sa2v_dl_nat = atoi(l + 7); }   /* ov26-tick1 DL exec native 0x6E7170 (bit 1), 16 verify */
        else if (!strncmp(l, "wj_nat=", 7)) { extern int sa2v_wj_nat __attribute__((weak)); if (&sa2v_wj_nat) sa2v_wj_nat = atoi(l + 7); }   /* ov26-tick1 WJ natives: 1 0x6337F0, 2 0x62F740, 4 0x62F6A0, 8 0x6B9D60, 16 verify */
        else if (!strncmp(l, "ce_nat=", 7)) { extern int sa2v_ce_nat __attribute__((weak)); if (&sa2v_ce_nat) sa2v_ce_nat = atoi(l + 7); }   /* ov26-tick1 CE native 0x754DF0 (bit 1), 16 verify */
        else if (!strncmp(l, "stage_nat=", 10)) { extern int sa2v_stage_nat __attribute__((weak)); if (&sa2v_stage_nat) sa2v_stage_nat = atoi(l + 10); }   /* hunting-stage object natives (sa2v_stagenat.c): bits 1 0x4D55A0 + 32 0x46C730 (Aquatic Mine), 2 0x4E69B0 + 4 0x7962B0 + 16 0x647790 (Dry Lagoon), 64 0x6368B0 (Security Hall), 128 0x82F6E0 (CRI object); 247 = all, +8 = verify (stage_nat=255, STAGENATV line) */
        else if (!strncmp(l, "ntick=", 6)) { extern int sa2v_ntick __attribute__((weak)); if (&sa2v_ntick) sa2v_ntick = atoi(l + 6); }   /* native-tick (sa2v_objnat.c, docs/NATIVE_TICK.md): bit 1 = exact certain-miss skip in 0x47CD60's land loop (needs obj_nat bit 4) */
        else if (!strncmp(l, "obj_nat=", 8)) { extern int sa2v_obj_nat __attribute__((weak)); if (&sa2v_obj_nat) sa2v_obj_nat = atoi(l + 8); }   /* object-pass leaf natives (sa2v_objnat.c): 7 = all three, +8 = verify 0x47CD60 (obj_nat=12, OBJNATV line) */
        else if (!strncmp(l, "dc_nat=", 7)) { extern int sa2v_dc_nat __attribute__((weak)); if (&sa2v_dc_nat) sa2v_dc_nat = atoi(l + 7); }   /* Death Chamber camera-chain natives (sa2v_dcnat.c): 1 0x781860, 2 0x784BC0, 4 0x4EF890, 8 0x4EDC60, 16 0x4EEA90 (31 = all), +32 = hardware verify (DCNATV line); needs obj_nat=7 for the callee natives */
        else if (!strncmp(l, "audio_async_server=", 19)) { extern int sa2v_audio_async_server __attribute__((weak)); if (&sa2v_audio_async_server) sa2v_audio_async_server = atoi(l + 19); }   /* aud2 shim: per-tick server posted without waiting */
        else if (!strncmp(l, "audio_vmsrv=", 12)) { extern int sa2v_audio_vmsrv __attribute__((weak)); if (&sa2v_audio_vmsrv) sa2v_audio_vmsrv = atoi(l + 12); }   /* H6: voice-manager server on the audio thread */
        else if (!strncmp(l, "audio_env_nat=", 14)) { extern int sa2v_audio_env_nat __attribute__((weak)); if (&sa2v_audio_env_nat) sa2v_audio_env_nat = atoi(l + 14); }   /* H6: native envelope 0x84C2B0 */
        else if (!strncmp(l, "audio_sjnat=", 12)) { extern int sa2v_audio_sjnat __attribute__((weak)); if (&sa2v_audio_sjnat) sa2v_audio_sjnat = atoi(l + 12); }   /* bits: 1 native CRI SJ ops + VoiceCoreSj, 2 slot pass 0x841460, 4 decoder driver 0x848DA0, 8 parameter copy 0x840E60 (sa2v_aud2_sj.c) */
        else if (!strncmp(l, "audio_rvskip=", 13)) { extern int aud2m_rvskip __attribute__((weak)); if (&aud2m_rvskip) aud2m_rvskip = atoi(l + 13); }   /* reverb skip on silence, exact (12-13): 0 off, 1 skip, 2 count only */
        else if (!strncmp(l, "audio_mixfast=", 14)) { extern int aud2m_fast __attribute__((weak)); if (&aud2m_fast) aud2m_fast = atoi(l + 14); }   /* native mixer exact fast paths (sa2v_aud2_mix.c, work/audio-mixfast) */
        else if (!strncmp(l, "audio_cre_async=", 16)) { extern int sa2v_audio_cre_async __attribute__((weak)); if (&sa2v_audio_cre_async) sa2v_audio_cre_async = atoi(l + 16); }   /* Wave 44: optimistic async K_CRE (default 1) */
        else if (!strncmp(l, "cri_kick=", 9)) { extern int sa2v_cri_kick __attribute__((weak)); if (&sa2v_cri_kick) { const int v = atoi(l + 9); if (v >= 0 && v <= 15) sa2v_cri_kick = v; } }   /* 12-13 LC audio wait (sa2v_aud2_shim.c) */
        else if (!strncmp(l, "cri_post=", 9)) { extern int sa2v_cri_post __attribute__((weak)); if (&sa2v_cri_post) { const int v = atoi(l + 9); if (v >= 0 && v <= 3) sa2v_cri_post = v; } }   /* core-0 step 4.6 (sa2v_aud2_shim.c, docs/CRI_SYNTH_POST_20261212.md): CRI synth job 0x846BF0 on the audio thread; 1 post, 2/3 verify (inline + shadow, CRIPOST mismatch must be 0); needs audio_native=2; default 0 */
        else if (!strncmp(l, "audio_noflush=", 14)) { extern int sa2v_audio_noflush __attribute__((weak)); if (&sa2v_audio_noflush) sa2v_audio_noflush = (int)strtol(l + 14, 0, 0); }   /* H7: shim flush removal bits */
        else if (!strncmp(l, "audio_native=", 13)) { extern int sa2v_audio_native; sa2v_audio_native = atoi(l + 13); }   /* native audio redesign stage (docs/AUDIO_REDESIGN.md); 0 = today's path */
        else if (!strncmp(l, "cri_queue=", 10)) { extern int sa2v_cri_queue; sa2v_cri_queue = atoi(l + 10); }   /* XAudio2 buffers the CRI stream keeps queued: 4 (game) or 8 (sa2v_native_snd.c) */
        else if (!strncmp(l, "cri_sleep=", 10)) { extern int sa2v_cri_sleep_ms; sa2v_cri_sleep_ms = atoi(l + 10); }   /* CRI stream thread refill period ms (sa2v_native_snd.c sub_784760; default 10 = the game's) */
        else if (!strncmp(l, "sqrt_pe=", 8)) { extern int sa2v_sqrt_pe; sa2v_sqrt_pe = atoi(l + 8); }   /* _CIsqrt direct path also with the x87 PE flag set: 0 off (default), 1 on, 2 verify (sa2v_native_sqrt.h, small-wins) */
        else if (!strncmp(l, "snd_fast=", 9)) { extern int sa2v_snd_fast; sa2v_snd_fast = atoi(l + 9); }   /* CRI per-sample loops in float, exact (sa2v_native_misc.c) */
        else if (!strncmp(l, "snd_mid=", 8)) { extern int sa2v_snd_mid; sa2v_snd_mid = atoi(l + 8); }   /* answer a waiting main between sub-renders (sa2v_native_snd.c) */
        else if (!strncmp(l, "snd_split=", 10)) { extern int sa2v_snd_split; sa2v_snd_split = atoi(l + 10); }   /* runtime/native/sa2v_native_snd.c */
        else if (!strncmp(l, "own_prio=", 9)) g_own_prio = atoi(l + 9);
        else if (!strncmp(l, "main_cores=", 11)) g_main_cores = (unsigned)strtoul(l + 11, NULL, 0);
        else if (!strncmp(l, "own_cores=", 10)) g_own_cores = (unsigned)strtoul(l + 10, NULL, 0);
        else if (!strncmp(l, "baton_cores=", 12)) g_baton_cores = (unsigned)strtoul(l + 12, NULL, 0);
        else if (!strncmp(l, "native_cores=", 13)) g_native_cores = (unsigned)strtoul(l + 13, NULL, 0);
        else if (!strncmp(l, "native_boost=", 13)) g_native_boost = atoi(l + 13);
        else if (!strncmp(l, "cri_stopwait=", 13)) { extern int sa2v_cri_stopwait_mode; sa2v_cri_stopwait_mode = atoi(l + 13); }   /* CRI ADX stop-and-wait 0x7CDBB0: 0 = the game's spin, N = sleep N us per unfinished pass (default 100), -M = Sleep(M ms) (runtime/native/sa2v_cri_stopwait.c) */
        else if (!strncmp(l, "cri_wait_block=", 15)) { extern unsigned sa2v_cri_wait_block_us; sa2v_cri_wait_block_us = (unsigned)atoi(l + 15); }   /* final-menuret r3: CRI waits (0x7CDBB0 / 0x7CDD00 / 0x7C4230) block 1 ms in the scheduler per pass after N us (default 2000; 0 = the r2 policy) */
        else if (!strncmp(l, "cri_stopwait_spin=", 18)) { extern unsigned sa2v_cri_stopwait_spin; sa2v_cri_stopwait_spin = (unsigned)atoi(l + 18); }
        else if (!strncmp(l, "read_timing=", 12)) { extern int sa2v_read_timing_ms; sa2v_read_timing_ms = atoi(l + 12); }   /* diagnostic: time every ReadFile, READT lines, list reads >= N ms (default 0 = off) */
        else if (!strncmp(l, "aud_diag=", 9)) { extern int sa2v_aud_diag; sa2v_aud_diag = atoi(l + 9); }   /* diagnostic: lock-free audio/voice/SFX tracer (bypasses log_quiet=1; default 0) */
        else if (!strncmp(l, "own_core_of=", 12)) g_n_own_core_of = parse_kv_list(l + 12, g_own_core_of, 8);
        else if (!strncmp(l, "own_prio_of=", 12)) g_n_own_prio_of = parse_kv_list(l + 12, g_own_prio_of, 8);
        else if (!strncmp(l, "own_diag=", 9)) g_own_diag = atoi(l + 9);
        else if (!strncmp(l, "cri_own=", 8)) g_cri_own = (int)strtol(l + 8, NULL, 0) & 3;
        else if (!strncmp(l, "cri_own_core=", 13)) g_cri_own_core = atoi(l + 13);
        else if (!strncmp(l, "cri_own_prio=", 13)) g_cri_own_prio = atoi(l + 13);
        else if (!strncmp(l, "rl_fast=", 8)) g_rl_fast = atoi(l + 8);     /* own threads: lock-free imports (sa2v_rt.h rl_fast), default 0 */
        else if (!strncmp(l, "cs_backoff=", 11)) { extern int sa2v_cs_backoff_us; const int v = atoi(l + 11); sa2v_cs_backoff_us = v < 0 ? 0 : v > 1000 ? 1000 : v; }   /* 12-13 CRI freeze fix: contended lock spinner sleeps N us per pass after 4000 reads (0 = old spin, default) */
        else if (!strncmp(l, "cs_lwmutex=", 11)) { extern int sa2v_cs_lwmutex; sa2v_cs_lwmutex = atoi(l + 11) != 0; }   /* 12-13: SceKernelLwMutex for g_cs_spin / g_atomic_spin (default 1; 0 = old spinlock+backoff) */
        else if (!strncmp(l, "rl_diag=", 8)) g_rl_diag = atoi(l + 8);
        else if (!strncmp(l, "hitch_log=", 10)) g_hitch_ms = (unsigned)atoi(l + 10);
        else if (!strncmp(l, "rl_hold_diag=", 13)) g_rl_hold = atoi(l + 13);
        else if (!strncmp(l, "rl_handoff=", 11)) g_rl_handoff = (unsigned)atoi(l + 11);
        else if (!strncmp(l, "lock_release=", 13)) g_lock_release = atoi(l + 13);
        else if (!strncmp(l, "adx_keep=", 9)) { sa2v_vfs_adx_keep = atoi(l + 9); }
        else if (!strncmp(l, "snap_demo=", 10)) { extern int sa2v_snap_demo; sa2v_snap_demo = atoi(l + 10); }   /* TEST AID: Chaos Snap visuals every N s without a homing attack (sa2v_homingtp.c; default 0) */
        else if (!strncmp(l, "snap_parts=", 11)) { extern int sa2v_snap_parts; sa2v_snap_parts = atoi(l + 11); }   /* TEST AID: Chaos Snap parts drawn, bit 0 cross, 1 afterimage, 2 sound (default 7 = all; cost A/B) */
        else if (!strncmp(l, "snap_pose=", 10)) { extern int sa2v_snap_pose; sa2v_snap_pose = atoi(l + 10); }   /* Chaos Snap afterimage animation (default 0 = standing) */
        else if (!strncmp(l, "snap_off=", 9)) { extern float sa2v_snap_off[3]; sscanf(l + 9, "%f,%f,%f", &sa2v_snap_off[0], &sa2v_snap_off[1], &sa2v_snap_off[2]); }   /* TEST AID: pose survey placement */
        else if (!strncmp(l, "snap_poses=", 11)) { extern int sa2v_snap_poses[12], sa2v_snap_poses_n; const char *q = l + 11; sa2v_snap_poses_n = 0;   /* TEST AID: snap_demo cycles these, held + ahead of him */
            while (*q && sa2v_snap_poses_n < 12) { char *e; const long v = strtol(q, &e, 10); if (e == q) break; sa2v_snap_poses[sa2v_snap_poses_n++] = (int)v; q = *e == ',' ? e + 1 : e; } }
        else if (!strncmp(l, "audio_rec=", 10)) { extern int sa2v_audio_rec; sa2v_audio_rec = atoi(l + 10); }   /* DIAGNOSTIC: the mixer output as audio_rec.pcm, N seconds (sa2v_audio_vita.c; default 0) */
        else if (!strncmp(l, "music_lat=", 10)) { extern int sa2v_musiclat_on; sa2v_musiclat_on = atoi(l + 10); }      /* RG5: MUSICLAT lines, music request -> first audio (sa2v_musiclat.c; default 0) */
        else if (!strncmp(l, "music_early=", 12)) { extern int sa2v_music_early; sa2v_music_early = atoi(l + 12); }   /* RG5: held stage song opened + first blocks read at its state-2 request (default 0) */
        else if (!strncmp(l, "music_kick=", 11)) { extern int sa2v_music_kick_ms; sa2v_music_kick_ms = atoi(l + 11); }  /* RG5 candidate: up to N ms of extra CRI server passes a frame while a song starts (default 0 = off) */   /* final-menuret r5: closed .adx music descriptors kept open for a reopen (default 8, max 16, 0 = off) */
        else if (!strncmp(l, "open_log=", 9)) { extern int sa2v_open_log_ms; sa2v_open_log_ms = atoi(l + 9); }   /* OPENSLOW lines for CreateFileA over N ms (phases: backend stat / list / open) */
        else if (!strncmp(l, "dll_preload=", 12)) g_dll_preload = atoi(l + 12);
        else if (!strncmp(l, "vfs_index=", 10)) g_vfs_index = atoi(l + 10);   /* game tree listed once on a host thread (DEPTH levels below the game root); resolve without stat / list */
        else if (!strncmp(l, "vfs_index_persist=", 18)) g_vfs_index_persist = atoi(l + 18);   /* save the finished index to ux0:data/sa2v/vfsindex.bin, load it at boot (validated), refresh in the background */
        else if (!strncmp(l, "vfs_index_refresh=", 18)) { extern int sa2v_vfs_index_refresh; sa2v_vfs_index_refresh = atoi(l + 18); }   /* pt1204: 1 = directory-time check, re-list only on a change (default); 2 = always re-list (pu22); 0 = never */
        else if (!strncmp(l, "vfs_index_prio=", 15)) g_vfs_index_prio = atoi(l + 15);   /* Vita priority of the listing thread (0 = default; game threads 160, lower = more urgent) */
        else if (!strncmp(l, "rl_wait_release=", 16)) g_rl_wait_release = atoi(l + 16);   /* GIL-style: no runtime lock in GXM producer waits, default 0 */     /* RLDIAG lines: who waits for / holds the runtime lock, default 0 */
        else if (!strncmp(l, "own_spin=", 9)) g_own_spin = (unsigned)strtoul(l + 9, NULL, 0);
        else if (!strncmp(l, "own=", 4)) { const char *q = l + 4; g_nown = 0; while (*q && g_nown < 8) { char *e; g_own[g_nown++] = (uint32_t)strtoul(q, &e, 0); if (*e != ',') break; q = e + 1; } }
        else if (!strncmp(l, "parallel=", 9)) g_parallel = (uint32_t)strtoul(l + 9, NULL, 0);   /* experimental: guest thread with this start runs on another core */
        else if (!strncmp(l, "widescreen=", 11)) g_widescreen = atoi(l + 11);   /* 1 (default): no 4:3 bars in cutscenes */
        else if (!strncmp(l, "rt_finish=", 10)) g_rt_finish = atoi(l + 10);   /* 1: wait for the GPU after render-target scenes (fallback) */
        else if (!strncmp(l, "pipe_any_prim=", 14)) g_pipe_any_prim = atoi(l + 14);
        else if (!strncmp(l, "d3d_lvl_cache=", 14)) g_lvl_cache = atoi(l + 14);
        else if (!strncmp(l, "d3d_defer_release=", 18)) g_defer_release = atoi(l + 18);
        else if (!strncmp(l, "d3d_fe_fast=", 12)) g_fe_fast = atoi(l + 12);
        else if (!strncmp(l, "particle_merge=", 15)) g_pmerge = atoi(l + 15);   /* docs/PMERGE.md: 0 off, 1 merge same-state UP draws, 2 verify */
        else if (!strncmp(l, "fast_pipe=", 10)) g_fast_pipe = atoi(l + 10);
        else if (!strncmp(l, "ub_memcpy=", 10)) g_ub_memcpy = atoi(l + 10);
        else if (!strncmp(l, "incr_consts=", 12)) g_incr_consts = atoi(l + 12);
        else if (!strncmp(l, "tex_cache=", 10)) g_tex_cache = atoi(l + 10);
        else if (!strncmp(l, "gpustat=", 8)) { g_gpustat = (unsigned)atoi(l + 8); g_gpustat_set = 1; }
        else if (!strncmp(l, "rt_tiled=", 9)) g_rt_tiled = atoi(l + 9); else if (!strncmp(l, "rt_prebuild=", 12)) g_rt_prebuild = atoi(l + 12);
        else if (!strncmp(l, "near_clip=", 10)) { extern int sa2v_near_clip; sa2v_near_clip = atoi(l + 10); }   /* 0 off, 1 every vertex program gets D3D's near-plane clip (CLP0 = z; deletes stage draws: pt122), 2 = event scenes only (DEFAULT in code, pt28 ARK hangar slab) */
        else if (!strncmp(l, "mask_vs_fix=", 12)) { extern int sa2v_mask_vs_fix; sa2v_mask_vs_fix = atoi(l + 12); }   /* shadow-mask caster VS 4d21c49ddd99 compiled from a plain text (default 1; 0 = the cache text, which draws nothing) */
        else if (!strncmp(l, "scene_merge=", 12)) g_scene_merge = atoi(l + 12);
        else if (!strncmp(l, "depth_keep=", 11)) g_depth_keep = atoi(l + 11);         /* back-buffer depth kept across a scene split (results flicker test, sa2v_gfx_gxm.h) */
        else if (!strncmp(l, "shadow_events=", 14)) { extern int sa2v_shadow_events; sa2v_shadow_events = atoi(l + 14); }   /* shadows=0 in mini-events: 0 skip, 1 state pass (default), 2 all shadows */
        else if (!strncmp(l, "shadow_essential=", 17)) { extern int sa2v_shadow_essential; sa2v_shadow_essential = atoi(l + 17); }   /* King Boom Boo's shadow in every shadow mode (default 1) */
        else if (!strncmp(l, "main_spf=", 9)) g_main_spf = (unsigned)atoi(l + 9);
        else if (!strncmp(l, "rt_spf=", 7)) g_rt_spf = (unsigned)atoi(l + 7);
        else if (!strncmp(l, "half_res=", 9)) g_half_res = atoi(l + 9);
        else if (!strncmp(l, "mask_res=", 9)) g_mask_res = (unsigned)atoi(l + 9);     /* shadow masks N x N instead of 512 (0 = off) */
        else if (!strncmp(l, "mask_fmt=", 9)) g_mask_fmt8 = atoi(l + 9) == 8;         /* 8 = 8-bit single-channel shadow masks */
        else if (!strncmp(l, "mkdir=ux0:data/sa2v/", 20) && !strstr(l, "..")) { char p[200]; snprintf(p, sizeof p, "%s", l + 6); size_t n = strlen(p); while (n && (p[n-1] == '\r' || p[n-1] == ' ')) p[--n] = 0; for (char *q = p + 14; *q; q++) if (*q == '/') { *q = 0; sceIoMkdir(p, 0777); *q = '/'; } sceIoMkdir(p, 0777); }   /* test aid (2026-12-03): create a folder (and its parents) under ux0:data/sa2v/ at boot; the USB copy cannot make folders */
        else if (!strncmp(l, "ld_after_vfs=", 13)) g_ld_after_vfs = atoi(l + 13);    /* 1 = variant loader waits for the boot VFS listing */
        else if (!strncmp(l, "shark_opt=", 10)) g_shark_opt = atoi(l + 10);           /* GPU study: libshacccg -O level 0..4 (-1 = stock call) */
        else if (!strncmp(l, "shark_fast=", 11)) g_shark_fast = atoi(l + 11);         /* bits: 1 fastmath, 2 fastprecision, 4 fastint */
        else if (!strncmp(l, "ps_nopow=", 9)) g_ps_nopow = atoi(l + 9);               /* 1 = stage pixel shaders without the final pow 1/1.1 (visual compromise) */
        else if (!strncmp(l, "ps_ivar_live=", 13)) g_ps_ivar_live = atoi(l + 13);    /* 0 = linked variants ignored (A/B of cache rows) */
        else if (!strncmp(l, "ps_ivar=", 8)) g_ps_ivar = atoi(l + 8);                 /* G1 linked pixel variants (.ivar/.jN) */
        else if (!strncmp(l, "bb_alpha=", 9)) g_bb_alpha = atoi(l + 9);               /* P3 back buffer writes alpha (HSR test) */
        else if (!strncmp(l, "var_preload=", 12)) g_var_preload = atoi(l + 12);       /* bits 1 K, 2 linked, 4 +.at5_64, 8 base .at5_64, 16 pruned VS, 32 via the loader thread: variants loaded at boot (install: 63) */
        else if (!strncmp(l, "io_async=", 9)) g_io_async = atoi(l + 9);
        else if (!strncmp(l, "log_async=", 10)) g_log_async = atoi(l + 10);           /* 1 = lg() queues, the sa2v_logwr thread writes log.txt (default 0) */
        else if (!strncmp(l, "log_async_prio=", 15)) g_log_async_prio = atoi(l + 15); /* writer priority (default 185, low) */
        else if (!strncmp(l, "log_async_cores=", 16)) g_log_async_cores = (unsigned)strtoul(l + 16, NULL, 0);   /* writer cores (bit i = core i; default 6 = cores 1-2; 0 = any) */
        else if (!strncmp(l, "log_quiet=", 10)) g_log_quiet = atoi(l + 10);           /* 1 = periodic play lines off (TICK/AUDIO/FSKIP every 60 s; default 0) */               /* 1 = gxm.log info + wanted_*.txt via the writer thread */
        else if (!strncmp(l, "var_async=", 10)) g_var_async = atoi(l + 10);           /* 1 = variants / pruned VS loaded by a loader thread */
        else if (!strncmp(l, "shd_prefetch=", 13)) g_shd_prefetch = atoi(l + 13);     /* 1 = learned shader-cache files read into RAM at boot (cores 1-2) */
        else if (!strncmp(l, "var_compile_max=", 16)) g_var_compile_max = atoi(l + 16); /* N = at most N compiles at boot (var_preload) */
        else if (!strncmp(l, "vs_prune=", 9)) g_vs_prune = atoi(l + 9);               /* G6 pruned vertex programs (.oMASK) */
        else if (!strncmp(l, "diag_frag=", 10)) g_diag_frag = atoi(l + 10);           /* G7 TEST ONLY */
        else if (!strncmp(l, "diag_noraster=", 14)) g_diag_noraster = atoi(l + 14);   /* G7 TEST ONLY */
        else if (!strncmp(l, "diag_nodraw=", 12)) g_diag_nodraw = atoi(l + 12);       /* G7 TEST ONLY */
        else if (!strncmp(l, "diag_nodisp=", 12)) { extern int sa2v_diag_nodisp; sa2v_diag_nodisp = atoi(l + 12); }   /* TEST ONLY: display pass 0x4704B0/0x470840 not run (sa2v_cpu_sections.c) */
        else if (!strncmp(l, "diag_nod3d=", 11)) { extern int sa2v_diag_nod3d; sa2v_diag_nod3d = atoi(l + 11); }     /* TEST ONLY: 1 = draw submissions dropped before recording, 2 = D3D setters/draws return at once, 3 = recorded but the worker discards the draws */
        else if (!strncmp(l, "dsamp=", 6)) { extern int sa2v_disp_light __attribute__((weak)); g_dsamp = atoi(l + 6); if (&sa2v_disp_light) sa2v_disp_light = g_dsamp >= 1; }                       /* 1 = DSAMP: the 1 ms sampler also splits the display pass by phase / callback root / function, with exact call counts (needs prof_from and the SA2V_CPU_DISPLAY_PROFILE build) */
        else if (!strncmp(l, "force_frame_rate=", 17)) { extern int sa2v_force_frame_rate; sa2v_force_frame_rate = atoi(l + 17); }   /* TEST key: 0 Unlocked / 2 Auto (locked 30) whatever options.cfg says (native/sa2v_fpsauto.c) */
        else if (!strncmp(l, "frametrace=", 11)) { extern int sa2v_frametrace; sa2v_frametrace = atoi(l + 11); }     /* N = seconds per FRAMETRACE summary (sa2v_frametrace.c); 0 = off */
#ifdef SA2V_TICKPROF
        else if (!strncmp(l, "tickprof=", 9)) { extern int sa2v_tickprof; sa2v_tickprof = atoi(l + 9); }   /* 1 = exact per-tick timers (sa2v_tickprof.c; needs frametrace=N; diagnostic build) */
#endif
#ifdef SA2V_HAVE_NSH
        else if (!strncmp(l, "no_shadows=", 11)) { extern int sa2v_no_shadows; sa2v_no_shadows = atoi(l + 11); }   /* C0 TEST ONLY (= shadows=0) */
        else if (!strncmp(l, "shadows=", 8)) { extern int sa2v_shadows; sa2v_shadows = atoi(l + 8); }   /* 2 full, 1 reduced, 0 off (runtime/native/sa2v_gfxdiag.c) */
        else if (!strncmp(l, "chao_shadow_area=", 17)) { extern int sa2v_chao_shadow_area; sa2v_chao_shadow_area = atoi(l + 17); }   /* Chao World round shadows: width of the shared mask in percent, 100 = the game's own, 0 = off (sa2v_bootstage.c) */
        else if (!strncmp(l, "shadow_dist=", 12)) { extern float sa2v_shadow_dist; sa2v_shadow_dist = (float)atof(l + 12); }   /* reduced: object shadows within N units of player 1 */
        else if (!strncmp(l, "shadow_max=", 11)) { extern int sa2v_shadow_max; sa2v_shadow_max = atoi(l + 11); }   /* reduced: at most N shadows per frame (0 = no cap; players always) */
        else if (!strncmp(l, "shadow_prof=", 12)) { extern int sa2v_shadow_prof; sa2v_shadow_prof = atoi(l + 12); }   /* SHADOWS log line every 300 frames */
        else if (!strncmp(l, "shadow_fcull=", 13)) { extern int sa2v_shadow_fcull __attribute__((weak)); if (&sa2v_shadow_fcull) sa2v_shadow_fcull = atoi(l + 13); }
        else if (!strncmp(l, "bfly_batch=", 11)) { extern int sa2v_bfly_batch __attribute__((weak)); if (&sa2v_bfly_batch) sa2v_bfly_batch = atoi(l + 11); }
        else if (!strncmp(l, "shadow_trace=", 13)) { extern int sa2v_shadow_trace; sa2v_shadow_trace = atoi(l + 13); } /* bounded SHADOWTRACE lines; no callback timers */
#endif
        else if (!strncmp(l, "options_screen=", 15)) g_optscreen = atoi(l + 15);
        else if (!strncmp(l, "force_shadows=", 14)) { g_force_shadows = atoi(l + 14); g_rx_explicit |= GFXP_X_SHADOWS; }
        else if (!strncmp(l, "param_kb=", 9)) g_param_kb = (unsigned)atoi(l + 9);
        else if (!strncmp(l, "main_stack_kb=", 14)) g_main_stack_kb = (unsigned)atoi(l + 14);    /* host stack of guest thread 0 (default 2048) */
        else if (!strncmp(l, "guest_stack_kb=", 15)) g_guest_stack_kb = (unsigned)atoi(l + 15);  /* host stack of every other guest thread (default 384) */
        else if (!strncmp(l, "pool_mb=", 8)) { const int v = atoi(l + 8); g_pool_mb = v >= 40 && v <= 64 ? (unsigned)v : 40u; }   /* GXM CDRAM texture pool (default 40; pt121 menu stutter: 48-56 keeps the menu lists parked). NOTE pool_init halves on failure */
        else if (!strncmp(l, "menu_cache_keep=", 16)) { extern int sa2v_mainmenu_cache_keep; sa2v_mainmenu_cache_keep = atoi(l + 16) != 0; }   /* 1: the SOC pak read cache + title PNG pixels survive a bank reset (movies still drop them) */
        else if (!strncmp(l, "ring_kb=", 8)) g_ring_kb = (unsigned)atoi(l + 8);                  /* GXM UP vertex ring slice per frame (default 1024) */
        else if (!strncmp(l, "gxm_stat=", 9)) { g_gxm_stat = (unsigned)atoi(l + 9); g_gpustat_set |= 2; }
        else if (!strncmp(l, "hud_corners=", 12)) g_hud_corners = atoi(l + 12);
        else if (!strncmp(l, "hud_delta=", 10)) g_hud_delta = atoi(l + 10);
        else if (!strncmp(l, "tex_source_diag=", 16)) g_tex_source_diag = atoi(l + 16);
        else if (!strncmp(l, "upload_dedup=", 13)) g_upload_dedup = atoi(l + 13);
        else if (!strncmp(l, "upload_borrow=", 14)) g_upload_borrow = atoi(l + 14);
        else if (!strncmp(l, "no_defer_clear=", 15)) g_no_defer_clear = atoi(l + 15);   /* 1: draw back-buffer clears immediately (fallback) */
        else if (!strncmp(l, "frameskip=", 10)) g_frameskip = !strncmp(l + 10, "auto", 4) ? -1 : atoi(l + 10);   /* game logic ticks per drawn frame: N, or auto (keep 60 ticks/s) */
        else if (!strncmp(l, "loadwait=", 9)) { extern int sa2v_loadwait_mode; sa2v_loadwait_mode = atoi(l + 9); }   /* loading-screen poll: 0 = the game's busy-spin, N = block N ms (default 1), -1 = yield (runtime/native/sa2v_loadwait.c) */
        else if (!strncmp(l, "blankhold_fe_tail=", 18)) { extern int sa2v_blankhold_fe_tail __attribute__((weak)); if (&sa2v_blankhold_fe_tail) sa2v_blankhold_fe_tail = atoi(l + 18); }   /* 1 (default): with hide_loading != 0 end the stock Now Loading overlay after a frontend loop-0x428740 load (title -> main menu flash); 2 always; 0 stock */
        else if (!strncmp(l, "blankhold_stage=", 16)) { extern int sa2v_blankhold_stage __attribute__((weak)); if (&sa2v_blankhold_stage) sa2v_blankhold_stage = atoi(l + 16); }   /* 1 (default): with hide_loading=1 also hold clear-only Presents of the stage load loop 0x428740 (cap 1500 ms); 0 = off */
        else if (!strncmp(l, "blankhold=", 10)) { extern int sa2v_blankhold_mode __attribute__((weak)); if (&sa2v_blankhold_mode) sa2v_blankhold_mode = atoi(l + 10); }   /* 1 (default): keep the last good frame instead of a clear-only (black) Present during the stock loader loop; 0 = count and log only */
        else if (!strncmp(l, "dl_budget=", 10)) { extern uint32_t sa2v_chunkdraw_dlbudget; sa2v_chunkdraw_dlbudget = (uint32_t)atoi(l + 10); }   /* chunkdraw bit 32768: flag-1 display-list cache builds per frame (default 16; 0 = unlimited = every build when the guest does it) */
        else if (!strncmp(l, "chunkdraw=", 10)) { extern int sa2v_chunkdraw_mode; sa2v_chunkdraw_mode = atoi(l + 10); }
        else if (!strncmp(l, "cdw_cull=", 9)) { g_cdw_cull = atoi(l + 9); if (g_cdw_cull < 0 || g_cdw_cull > 3) g_cdw_cull = 0; }
        else if (!strncmp(l, "cdw_cull_minv=", 14)) { extern int sa2v_cull_minv; sa2v_cull_minv = atoi(l + 14); }   /* mdraw 12-12b: draws fetching fewer vertices are not tested; live key cdw_cull_minv */   /* mdraw 12-12: 0 off, 1 exact frustum cull (chunkdraw bit 524288, sa2v_cull.h), 2 verify (nothing skipped; CULL line: checked / BAD / tight); applied after run.cfg, overrides the chunkdraw bit; live key cdw_cull
        else if (!strncmp(l, "land_side=", 10)) { extern int sa2v_land_side; sa2v_land_side = atoi(l + 10); }   /* land-elim: 1 declaration-rebuild memo (land), 5 = all draws (land + objects), 3/7 verify (sa2v_chunkdraw.c cdw_41bad0) */
        else if (!strncmp(l, "ncx_seal=", 9)) { extern int sa2v_ncx_seal __attribute__((weak)); if (&sa2v_ncx_seal) sa2v_ncx_seal = atoi(l + 9) != 0; }   /* 12-13: seal static NCX models after 32 clean passes (default 1) */
        else if (!strncmp(l, "land_mgr=", 9)) { extern int sa2v_land_mgr; sa2v_land_mgr = atoi(l + 9); }   /* land_mgr: 0 stock, 1 skip the matrix chain of LandManager models with no set in the pass, 2 verify (runtime/native/sa2v_landfold.c) */
        else if (!strncmp(l, "gpuprof=", 8)) { extern int sa2v_gfx_gpuprof; sa2v_gfx_gpuprof = atoi(l + 8); }   /* GXM GPU switch-off profile (needs gpu_timer=1; picture wrong while it runs): per-shader GPU cost */
        else if (!strncmp(l, "gpuprof_vs=", 11)) { extern int sa2v_gfx_gpuprof_vs; sa2v_gfx_gpuprof_vs = atoi(l + 11); }
        else if (!strncmp(l, "gpuprof_start=", 14)) { extern int sa2v_gfx_gpuprof_start; sa2v_gfx_gpuprof_start = atoi(l + 14); }   /* frame number */
        else if (!strncmp(l, "gpuprof_seg=", 12)) { extern int sa2v_gfx_gpuprof_seg; sa2v_gfx_gpuprof_seg = atoi(l + 12); }
        else if (!strncmp(l, "gpuprof_rounds=", 15)) { extern int sa2v_gfx_gpuprof_rounds; sa2v_gfx_gpuprof_rounds = atoi(l + 15); }
        else if (!strncmp(l, "gpuprof_learn=", 14)) { extern int sa2v_gfx_gpuprof_learn; sa2v_gfx_gpuprof_learn = atoi(l + 14); }
        else if (!strncmp(l, "res_mode=", 9)) { extern int sa2v_gfx_res_force; sa2v_gfx_res_force = atoi(l + 9); }   /* GXM Resolution test key: -1 the options.cfg value (default), 0 Full 960x544, 1 Dynamic, 2 Lower 720x408 (display scaler); live key res_mode */
        else if (!strncmp(l, "kvar_live=", 10)) { extern int sa2v_gfx_kvar_live; sa2v_gfx_kvar_live = atoi(l + 10) ? 1 : 0; }   /* GXM: 0 = K variants (.var rows) ignored, base programs (A/B of a K package; live key kvar_live); 1 (default) normal */
        else if (!strncmp(l, "tex_bilin=", 10)) { extern int sa2v_gfx_tex_bilin; sa2v_gfx_tex_bilin = atoi(l + 10) ? 1 : 0; }   /* GXM: 1 = nearest-mip instead of trilinear on MIPFILTER POINT/LINEAR draws (the PC "bilinear" filter; not exact for LINEAR: mip-boundary steps; live key tex_bilin); 0 (default) trilinear */
        else if (!strncmp(l, "vs_fold_warm=", 13)) { extern int sa2v_gfx_vs_fold_warm; sa2v_gfx_vs_fold_warm = atoi(l + 13) ? 1 : 0; }   /* GXM: compile + cache every program in <stem>.fold.warm when the .fold loads (one-off install step; needs vs_fold) */
        else if (!strncmp(l, "vs_fold=", 8)) { extern int sa2v_gfx_vs_fold; sa2v_gfx_vs_fold = atoi(l + 8) ? 1 : 0; }   /* GXM: folded vertex programs from <stem>.fold (VS 5507 light loop folded per draw state, exact; live key vs_fold); 0 = rows loaded but unused (in-boot A/B); key absent (default) = no .fold read */
        else if (!strncmp(l, "at_off=", 7)) { extern int sa2v_gfx_at_off, sa2v_gfx_at_off_track; int v = atoi(l + 7); sa2v_gfx_at_off = v == 1 || v == 2 ? v : 0; sa2v_gfx_at_off_track = 1; }   /* GXM: draw alpha-tested opaque stage draws (ps 04e3 / 98fa) proven to pass every fragment without the test (sa2v_gxm_atoff.h; 2 = count only; live key at_off); 0 (default) off. Any at_off= line keeps texture alpha bounds from boot */
        else if (!strncmp(l, "gxm_bcull=", 10)) { extern int sa2v_gfx_bcull; int v = atoi(l + 10); sa2v_gfx_bcull = v == 1 || v == 2 ? v : 0; }   /* hunt-sh 12-10: GXM per-draw box frustum cull of VS 5507 draws wholly beyond an x / y clip plane (sa2v_gxm_bcull.h): 0 off, 1 on, 2 verify (GPUSTAT BCULL) */
        else if (!strncmp(l, "fog_skip=", 9)) { extern int sa2v_gfx_fog_skip; int v = atoi(l + 9); sa2v_gfx_fog_skip = v == 1 || v == 2 ? v : 0; }   /* GXM: skip alpha-tested fog-alpha stage draws proven to discard every fragment (sa2v_gxm_fogskip.h; 2 = count only; live key fog_skip); 0 (default) off */
        else if (!strncmp(l, "idx_draw=", 9)) { extern int sa2v_gfx_idx_draw; sa2v_gfx_idx_draw = atoi(l + 9) ? 1 : 0; }   /* GXM: exact vertex reuse for non-indexed vertex-buffer draws (cached first-identical-vertex index lists; live key idx_draw); 0 (default) off */
        else if (!strncmp(l, "ps_cheap=", 9)) { extern int sa2v_gfx_ps_cheap; sa2v_gfx_ps_cheap = atoi(l + 9) & 3; }   /* GXM: exact cheaper pixel-program siblings (1 = c70 identity, 2 = shadow select, 3 = both; live key ps_cheap); 0 (default) off */
        else if (!strncmp(l, "gpu_timer=", 10)) { extern int sa2v_gfx_gpu_timer; sa2v_gfx_gpu_timer = atoi(l + 10); }   /* GXM: 1 = exact GPU time per scene (fragment notifications), GPUSTAT GPUTIMER line; 0 (default) off */
        else if (!strncmp(l, "mask_border=", 12)) { extern int sa2v_gfx_mask_border; sa2v_gfx_mask_border = atoi(l + 12); }   /* GXM: shadow masks sampled with BORDER: 1 (default) edge ring kept at 0 = D3D border colour 0 (Chao Karate sign squares, HYPOTHESIS), 0 old CLAMP smear, 2 old + MASKEDGE readback counts on the GPUSTAT SHADOWMASK line */
        else if (!strncmp(l, "tex_standin=", 12)) { extern int sa2v_gfx_tex_standin; sa2v_gfx_tex_standin = atoi(l + 12); }   /* GXM: 1 (default) = a draw whose render target / texture id is unusable gets a stand-in instead of being dropped (GPUSTAT DROPS); 0 = dropped as before */
        else if (!strncmp(l, "mip_none=", 9)) { extern int sa2v_gfx_mip_none; sa2v_gfx_mip_none = atoi(l + 9); }   /* GXM: MIPFILTER NONE on a mip chain: 1 (default) level 0 only as D3D (Chao Karate sign/backdrop mip pops), 0 old nearest-mip, 2 trilinear */
        else if (!strncmp(l, "land_block_union=", 17)) { extern int sa2v_land_block_union; sa2v_land_block_union = atoi(l + 17); }   /* 1 (default): City Escape etc. land blocks = the camera cell (stock) | the player cell (runtime/native/sa2v_landblock.c, docs/LAND_BLOCKS.md); 0 stock */
        else if (!strncmp(l, "land_fold=", 10)) { extern int sa2v_land_fold; sa2v_land_fold = atoi(l + 10); }   /* land-elim: 0 stock, 1 exact native matrix chain, 2 folded (rounding-level), 5/6 verify (runtime/native/sa2v_landfold.c) */
        else if (!strncmp(l, "nl_light=", 9)) { extern int sa2v_nl_light; sa2v_nl_light = atoi(l + 9); }   /* native-land: x86c natives of the light code 0x495EB0 / 0x496160 / 0x496310 (1), verify (2) (sa2v_nllight.c, NLL line) */
        else if (!strncmp(l, "nl_chain=", 9)) { extern int sa2v_nl_chain; sa2v_nl_chain = atoi(l + 9); }   /* native-land: land_fold's chain faster: 1 exact (float inverse, memo, direct FE constants), 2/3 render-only (no 2nd inverse / affine inverse) (sa2v_landfold.c, NLC line) */
        else if (!strncmp(l, "nl_chain_vfy=", 13)) { extern int sa2v_nl_chain_vfy; sa2v_nl_chain_vfy = atoi(l + 13); }   /* native-land: nl_chain compared with land_fold's chain (NLC line) */
        else if (!strncmp(l, "nl_walk=", 8)) { extern int sa2v_nl_walk; sa2v_nl_walk = atoi(l + 8); g_rx_explicit |= GFXP_X_NLWALK; }   /* native-land: native LandManager walk 0x47C2E0 (1), + delayed-pass skip of draw-less entries (2) (sa2v_nlwalk.c, NLW line) */
        else if (!strncmp(l, "nl_time=", 8)) { extern int sa2v_nl_time; sa2v_nl_time = atoi(l + 8); }   /* native-land timer split: time one land pass in N (NLT line; sa2v_nltime.h) */
        else if (!strncmp(l, "gc_prof=", 8)) { extern int sa2v_rv2n_gc_prof; sa2v_rv2n_gc_prof = atoi(l + 8); }   /* rv2n_gc profile (sa2v_d3d9.c, branch gcprof1212b): time 1 run in N (0 off); GCPROF line at exit */
        else if (!strncmp(l, "rv2n_gc=", 8)) { extern int sa2v_rv2n_gc; sa2v_rv2n_gc = atoi(l + 8); }   /* Renderer V2 Stage C PR 1 (stagec-pr1, docs/STAGEC_PR1_20261211.md; sa2v_d3d9.c gc_draw): the opaque cached display-list draws of the native GC model draw as v2 runs: 0 off (default), 1 on, 2 verify (RV2NGC line) */
        else if (!strncmp(l, "rv2n_b=", 7)) { extern int sa2v_rv2n_b; sa2v_rv2n_b = atoi(l + 7); }   /* rv2n stage B: plain draws merged into R_DRAW_RUN records (default 0) */
        else if (!strncmp(l, "gxm_dfast=", 10)) { extern int sa2v_gfx_dfast; sa2v_gfx_dfast = atoi(l + 10); }   /* ce60-offload: small-pattern state delta fast path (same bytes), default 0; 2 = verify against delta_enc2 (GXMTHREAD dfast ... bad) */
        else if (!strncmp(l, "ncx_gxt=", 8)) { extern int sa2v_ncx_gxt; sa2v_ncx_gxt = atoi(l + 8); }   /* R_DRAW_NCX: offload NCX m12/proj/tg composition + double-dirtying to Core 2 (default 1) */
        else if (!strncmp(l, "run_tex=", 8)) { extern int sa2v_run_tex; sa2v_run_tex = atoi(l + 8); }   /* ce60-mechgpu: stage B runs also take plain draws whose delta is stream 0 + texture 0 + sampler 0 ADDRESSU/V (mech stages); 1 on (implies the stage B path), 2 count-only (RUNX line), default 0 */
        else if (!strncmp(l, "rv2n_min=", 9)) { extern int sa2v_rv2n_min; sa2v_rv2n_min = atoi(l + 9); }   /* smallest land pass sent as v2 runs (default 128) */
        else if (!strncmp(l, "rv2n=", 5)) { extern int sa2v_rv2n; sa2v_rv2n = atoi(l + 5); }   /* Renderer V2 direct runs (docs/RENDERER_V2_N.md): 1 = baked land drawn as v2 runs (no front-end setters) */
        else if (!strncmp(l, "land_bake_slots=", 16)) { extern void sa2v_lbk_set_slots(int); sa2v_lbk_set_slots(atoi(l + 16)); }   /* CE60 landfix: bake sample slots 8 (default, stock) .. 64: more entries sampled at once = a shorter warm-up when a new part of the level comes into view (docs/CE60_LANDFIX.md) */
        else if (!strncmp(l, "lmt_pfm=", 8)) { extern int sa2v_lmt_pfm; sa2v_lmt_pfm = atoi(l + 8); }   /* ce60 12-10: prefetch next land entry model word (default 0) */
        else if (!strncmp(l, "shadow_cars=", 12)) { extern int sa2v_shadow_cars; sa2v_shadow_cars = atoi(l + 12); } else if (!strncmp(l, "mk_diag=", 8)) { extern int sa2v_gfx_mk_diag; sa2v_gfx_mk_diag = atoi(l + 8); } else if (!strncmp(l, "land_merge=", 11)) { extern int sa2v_land_merge; sa2v_land_merge = atoi(l + 11); } else if (!strncmp(l, "land_bake_pass_max=", 19)) { extern int sa2v_lbk_bpm; sa2v_lbk_bpm = atoi(l + 19); if (sa2v_lbk_bpm < 1) sa2v_lbk_bpm = 1; } else if (!strncmp(l, "land_bake_fix=", 14)) { extern int sa2v_lbk_fix; sa2v_lbk_fix = atoi(l + 14); }   /* ce60-soland: bits 1 = mode restart, 2 = texture restart (land bake sampling restarts instead of "shader pair" / "texture" rejects, MH), docs/LAND_BAKE.md "land_bake_fix"; default 0; boot-time only (entries baked under it stay baked) */
        else if (!strncmp(l, "land_bake_geo=", 14)) { extern void sa2v_lbk_set_geo(int); sa2v_lbk_set_geo(atoi(l + 14)); }   /* ce60-soland: 1 = a land draw that moved between bake samples is accepted when its source bytes are identical (re-hashed at bake time, one geo entry re-checked a pass), docs/LAND_BAKE.md "land_bake_geo"; default 0 */
        else if (!strncmp(l, "land_bake=", 10)) { extern void sa2v_lbk_set(int); sa2v_lbk_set(atoi(l + 10)); }   /* land pre-bake (sa2v_landbake.c, docs/LAND_BAKE.md): 1 = baked land entries drawn from static world-space buffers, 2 = verify, 9 = census; render-only (Jast-approved, not pixel-identical) */
        else if (!strncmp(l, "nland=", 6)) { extern int sa2v_nland; sa2v_nland = atoi(l + 6); }   /* native-land step 1: LandManager walks run as land passes (land_nat3 / land_fold engage there; runtime/native/sa2v_nland.c) */
        else if (!strncmp(l, "ln3_fc=", 7)) { extern int sa2v_ln3_fc; sa2v_ln3_fc = atoi(l + 7); }   /* native-lst: land_nat3 constant uploads compared in place (sa2v_ln3.inc l3_fc_hit): 0 off, 1 on, 2 check (LN3FC line) */
        else if (!strncmp(l, "rv2pc=", 6)) { extern int sa2v_rv2_pc __attribute__((weak)); if (&sa2v_rv2_pc) sa2v_rv2_pc = atoi(l + 6); }   /* rv2h: plist hash cache once a display pass + light-key input reuse: 0 off, 1 on (default), 2 verify (RV2H line) */
        else if (!strncmp(l, "rv2v=", 5)) { extern int sa2v_rv2_prof __attribute__((weak)); if (&sa2v_rv2_prof) sa2v_rv2_prof = atoi(l + 5); }   /* rv2: 1 = the 1-in-64 clock samples (RV2V split, serve us, RV2F timers); 0 (default) = no clock reads */
        else if (!strncmp(l, "teleport_at=", 12)) { const int nf = sscanf(l + 12, "%u:%f:%f:%f:%d", &g_tele_s, &g_tele_xyz[0], &g_tele_xyz[1], &g_tele_xyz[2], &g_tele_roty); g_tele_rot = nf == 5; if (nf >= 4 && !g_tele_n) g_tele_n = 5; }   /* optional 5th field: Y rotation (BAMS), as SHOTPOS prints it */   /* TEST ONLY: see g_tele_xyz */
        else if (!strncmp(l, "teleport_cam=", 13)) { g_tele_cam = sscanf(l + 13, "%f:%f:%f", &g_tele_camxyz[0], &g_tele_camxyz[1], &g_tele_camxyz[2]) == 3; }
        else if (!strncmp(l, "teleport_n=", 11)) g_tele_n = (unsigned)atoi(l + 11);
        else if (!strncmp(l, "shotkey=", 8)) { extern int sa2v_shotkey_en; sa2v_shotkey_en = atoi(l + 8) != 0; }   /* 0 (default, release): SELECT does not take BMP screenshots / SHOTPOS; 1 = playtest capture on */
        else if (!strncmp(l, "rv2f_gap=", 9)) { extern int sa2v_rv2f_gap __attribute__((weak)); if (&sa2v_rv2f_gap) sa2v_rv2f_gap = atoi(l + 9); }   /* rv2f_gap (sa2v_bfly.c, docs/RV2F_GAP.md; needs rv2f=1|2): bit 1 no rv2ok gate, 2 first use in a display pass, 4 rv2d = direct 0x42E6C0 calls (Sand Ocean vases), 8 0x42D340 long path (flag 100000h clear); RV2FG line */
        else if (!strncmp(l, "rv2f=", 5)) { extern int sa2v_rv2f __attribute__((weak)); if (&sa2v_rv2f) sa2v_rv2f = atoi(l + 5); }   /* renderer v2 Stage 3 (sa2v_bfly.c rv2f): a drawn 0x716520 instance served whole (needs rv2=6, mdl_fast=1, dl_obj=1): 0 off, 1 on, 2 verify, 3 sizing (decided, stock runs; RV2F line) */
        else if (!strncmp(l, "rv2i=", 5)) { extern int sa2v_rv2i __attribute__((weak)); if (&sa2v_rv2i) sa2v_rv2i = atoi(l + 5); }   /* rv2i (sa2v_nce.c): sorted foliage pass as GPU-instanced groups, gfx profile 2 only: 0 off, 1 LEAF + FLOWER, 2 + butterflies (RV2I line) */
        else if (!strncmp(l, "rv2i_rep=", 9)) { extern int sa2v_gxm_inst_rep __attribute__((weak)); if (&sa2v_gxm_inst_rep) sa2v_gxm_inst_rep = atoi(l + 9); }   /* rv2i fallback: 1 = list indices written n times (if sceGxmDrawInstanced does not wrap) */
        else if (!strncmp(l, "rv2i_exp=", 9)) { extern int sa2v_gfx_grp_expand __attribute__((weak)); if (&sa2v_gfx_grp_expand) sa2v_gfx_grp_expand = atoi(l + 9); }   /* rv2i: 1 = groups drawn as single draws on the worker (no GPU instancing; A/B of the GPU part) */
        else if (!strncmp(l, "rv2=", 4)) { extern int sa2v_rv2_set(int) __attribute__((weak)); if (sa2v_rv2_set) sa2v_rv2_set(atoi(l + 4)); }   /* renderer v2 (runtime/native/sa2v_rv2.h, docs/RENDERER_V2.md): 0 = stock, 1/2 = Stage 1a observer, 3 = Stage 1 serve (items), 4 = serve verify, 5 = serve (inline) */
        else if (!strncmp(l, "rpk=", 4)) { extern int sa2v_rpk; sa2v_rpk = atoi(l + 4); }   /* ov26-packet: render packet groups on the packet thread (runtime/native/sa2v_rpk.h); 0 = stock */
        else if (!strncmp(l, "rpk_mask=", 9)) { extern uint32_t sa2v_rpk_mask; sa2v_rpk_mask = (uint32_t)strtoul(l + 9, NULL, 0); }
        else if (!strncmp(l, "rpk_core=", 9)) { extern int sa2v_rpk_core; sa2v_rpk_core = atoi(l + 9); }
        else if (!strncmp(l, "pk_land=", 8)) { extern int sa2v_pk_land; sa2v_pk_land = atoi(l + 8); }   /* ov26-packet first test: land piece capture cost only (1 inputs, 2 + textures); draws unchanged (runtime/native/sa2v_pkland.inc) */
        else if (!strncmp(l, "land_nat3=", 10)) { extern int sa2v_land_nat3; sa2v_land_nat3 = atoi(l + 10); }   /* land-native v3: 0 stock, 1 native state-list apply, 2 verify (runtime/native/sa2v_ln3.inc) */   /* native GC-model draw (runtime/native/sa2v_chunkdraw.c) */
        else if (!strncmp(l, "pkt_arena_kb=", 13)) { extern uint32_t sa2v_pkt_arena_kb; sa2v_pkt_arena_kb = (uint32_t)atoi(l + 13); }   /* Phase 2a packet memory (sa2v_packet.c, default 4096) */
        else if (!strncmp(l, "chunkdraw_prof=", 15)) { extern int sa2v_chunkdraw_prof; sa2v_chunkdraw_prof = atoi(l + 15); }   /* phase profiler of the native GC draw: time 1 in N mesh sets, CHUNKDRAW PROF lines at exit (tools/chunkdraw/README.md 12) */
        else if (!strncmp(l, "gxm_thread=", 11)) g_gxm_thread = atoi(l + 11);
        else if (!strncmp(l, "gxm_thread_core=", 16)) g_gxm_thread_core = atoi(l + 16);
        else if (!strncmp(l, "gxm_thread_kb=", 14)) { unsigned v_ = (unsigned)atoi(l + 14); g_gxm_thread_kb = v_ < 1024u ? 1024u : v_; }   /* Wave 25: floor 1024 KB eliminates 257-944 ms ring-space stalls on SO/B67/FC */
        else if (!strncmp(l, "gxm_thread_batch=", 17)) g_gxm_thread_batch = (unsigned)atoi(l + 17);
        else if (!strncmp(l, "gxm_thread_spin=", 16)) g_gxm_thread_spin = (unsigned)atoi(l + 16);
        else if (!strncmp(l, "gxm_spin_stages=", 16)) { const char *q = l + 16; g_spin_n = 0;   /* LEVEL:SPIN,... (2026-11-19 A/B: spin 0 = Death Chamber +8 %, Aquatic Mine +2 %, Dry Lagoon / Security Hall -1 %) */
            while (*q && g_spin_n < 32) { char *e; long lv = strtol(q, &e, 10); if (*e != ':') break; long sp = strtol(e + 1, &e, 10);
                g_spin_lv[g_spin_n] = (int)lv; g_spin_v[g_spin_n] = (unsigned)sp; g_spin_n++; q = *e == ',' ? e + 1 : e; } }
        else if (!strncmp(l, "gxm_thread_ahead=", 17)) g_gxm_thread_ahead = (unsigned)atoi(l + 17);
        else if (!strncmp(l, "gxm_thread_stack_kb=", 20)) g_gxm_thread_stack_kb = (unsigned)atoi(l + 20);
        else if (!strncmp(l, "gxm_thread_verify=", 18)) g_gxm_thread_verify = atoi(l + 18);
        else if (!strncmp(l, "dq_cores=", 9)) { extern volatile int sa2v_gfx_dq_cores; sa2v_gfx_dq_cores = atoi(l + 9) & 7; }   /* E1: display-queue thread CPU mask (0 = default) */
        else if (!strncmp(l, "gxm_plock=", 10)) g_gxm_plock = atoi(l + 10);   /* producer lock: 0 atomic per call (default), 1 owner fast path, 2 verify counters (small-wins) */
        else if (!strncmp(l, "gxm_delta=", 10)) g_gxm_delta = atoi(l + 10);   /* 2 = compact state deltas + 16-byte plain draws (fe-hotpath; default 1) */
        else if (!strncmp(l, "pmu=", 4)) { extern int sa2v_pmu; sa2v_pmu = atoi(l + 4); }   /* ARM PMU probe: 0 off (default), 1..3 event set; PMU lines every 10 s (runtime/native/sa2v_pmu.c) */
        else if (!strncmp(l, "pmu_from=", 9)) { extern unsigned sa2v_pmu_from_s; sa2v_pmu_from_s = (unsigned)atoi(l + 9); }   /* PMU logging starts at N s (default prof_from) */
        else if (!strncmp(l, "cut_sweep=", 10)) { extern int sa2v_cutsweep_mode __attribute__((weak)); extern int sa2v_cutsweep_parse(const char *) __attribute__((weak)); if (&sa2v_cutsweep_mode && sa2v_cutsweep_parse) sa2v_cutsweep_mode = sa2v_cutsweep_parse(l + 10); }   /* TEST ONLY: play every story cutscene (hero|dark|last|all) in one boot, CUTSWEEP lines + ux0:data/sa2v/cutsweep.txt (runtime/native/sa2v_cutsweep.c); needs a long seconds= */
        else if (!strncmp(l, "cut_from=", 9)) { extern int sa2v_cutsweep_from __attribute__((weak)); if (&sa2v_cutsweep_from) sa2v_cutsweep_from = atoi(l + 9); }   /* first story entry */
        else if (!strncmp(l, "cut_stage_secs=", 15)) { extern int sa2v_cutsweep_stage_secs __attribute__((weak)); if (&sa2v_cutsweep_stage_secs) sa2v_cutsweep_stage_secs = atoi(l + 15); }   /* live play before the forced clear (default 12; 0 = at once) */
        else if (!strncmp(l, "cut_event_skip_secs=", 20)) { extern int sa2v_cutsweep_event_skip_secs __attribute__((weak)); if (&sa2v_cutsweep_event_skip_secs) sa2v_cutsweep_event_skip_secs = atoi(l + 20); }   /* 0 = events play to their end; E > 0 = START after E s */
        else if (!strncmp(l, "cut_ending_secs=", 16)) { extern int sa2v_cutsweep_ending_secs __attribute__((weak)); if (&sa2v_cutsweep_ending_secs) sa2v_cutsweep_ending_secs = atoi(l + 16); }   /* the ENDING staff roll: START after N s (default 30; 0 = natural) */
        else if (!strncmp(l, "cut_shot=", 9)) { extern int sa2v_cutsweep_shot __attribute__((weak)); if (&sa2v_cutsweep_shot) sa2v_cutsweep_shot = atoi(l + 9); }   /* screenshot 3 s after each movie start (default 1) */
        else if (!strncmp(l, "bench_from=", 11)) g_bench_from = (unsigned)atoi(l + 11);   /* BENCH: steady-state frame statistics from N s (default 30) to exit */
        else if (!strncmp(l, "tex_private=", 12)) { extern int sa2v_texslot_private __attribute__((weak)); if (&sa2v_texslot_private) sa2v_texslot_private = atoi(l + 12); }   /* 0 = the game's own global index slot reuse (runtime/native/sa2v_texslot.c) */
        else if (!strncmp(l, "shd_stage=", 10)) {   /* pt1205j A/B (default 0): per-level shader list read inside the level's load (runtime/gxm/sa2v_shd_stage.h) */
            extern int sa2v_gxm_shd_stage __attribute__((weak)); extern void sa2v_gxm_shd_stage_hook(int, int, uint32_t) __attribute__((weak));
            extern void (*sa2v_menu_stage_load_hook)(int, int, uint32_t) __attribute__((weak));
            const int on = atoi(l + 10) != 0;
            if (&sa2v_gxm_shd_stage && &sa2v_gxm_shd_stage_hook && &sa2v_menu_stage_load_hook) {
                sa2v_gxm_shd_stage = on; sa2v_menu_stage_load_hook = on ? sa2v_gxm_shd_stage_hook : NULL;
            }
        }
        else if (!strncmp(l, "menutrace=", 10)) { extern int sa2v_mainmenu_trace __attribute__((weak)); if (&sa2v_mainmenu_trace) sa2v_mainmenu_trace = atoi(l + 10); }   /* diagnostic: N updates of MENUTRACE lines after each main-menu state change (runtime/native/sa2v_mainmenu.c), default off */
        else if (!strncmp(l, "ws_overlay_fit=", 15)) { extern int sa2v_ws_overlay_fit; sa2v_ws_overlay_fit = atoi(l + 15); }   /* 0 = old linear stretch of the intro effect layer (A/B) */
        else if (!strncmp(l, "movie_stretch=", 14)) { extern int sa2v_movie_stretch; sa2v_movie_stretch = atoi(l + 14); }   /* 1 = the movie quad fills the 16:9 screen (sa2v_ws_overlay.c) */
        else if (!strncmp(l, "boot_reseed=", 12)) { extern int sa2v_bootstage_reseed __attribute__((weak)); if (&sa2v_bootstage_reseed) sa2v_bootstage_reseed = atoi(l + 12); }   /* TEST ONLY: srand at stage start (docs/INPUT_AUDIT.md) */
        else if (!strncmp(l, "gun_sparks=", 11)) { extern int sa2v_gun_sparks __attribute__((weak)); if (&sa2v_gun_sparks) sa2v_gun_sparks = atoi(l + 11); }   /* gun board orange spark streaks (sa2v_gunsparks.c), default 1; 0 = stock (points, dropped on the Vita) */
        else if (!strncmp(l, "gun_sparks_all=", 15)) { extern int sa2v_gun_sparks_all __attribute__((weak)); if (&sa2v_gun_sparks_all) sa2v_gun_sparks_all = atoi(l + 15); }   /* 0 (default) = gun board only; 1 = sparks on all boards */
        else if (!strncmp(l, "gun_sparks_len=", 15)) { extern float sa2v_gun_sparks_len __attribute__((weak)); if (&sa2v_gun_sparks_len) sa2v_gun_sparks_len = (float)atoi(l + 15) * 0.1f; }   /* streak length, tenths of a tick of velocity (default 10) */
        else if (!strncmp(l, "gun_sparks_style=", 17)) { extern int sa2v_gun_sparks_style __attribute__((weak)); if (&sa2v_gun_sparks_style) sa2v_gun_sparks_style = !strncmp(l + 17, "streak", 6) ? 1 : !strncmp(l + 17, "plus", 4) ? 2 : 0; }   /* dot (default, 2 px square like DC/GC), streak or plus */
        else if (!strncmp(l, "gun_sparks_dot=", 15)) { extern float sa2v_gun_sparks_dot __attribute__((weak)); if (&sa2v_gun_sparks_dot) sa2v_gun_sparks_dot = (float)atoi(l + 15) * 0.1f; }   /* dot size, tenths of a Vita pixel (default 23) */
        else if (!strncmp(l, "gun_sparks_colour=", 18)) { extern int sa2v_gun_sparks_colour __attribute__((weak)); if (&sa2v_gun_sparks_colour) sa2v_gun_sparks_colour = !strncmp(l + 18, "orange", 6) ? 1 : 0; }   /* game (default, the game's own colours) or orange */
        else if (!strncmp(l, "gun_sparks_type=", 16)) { extern int sa2v_gun_sparks_type __attribute__((weak)); if (&sa2v_gun_sparks_type) sa2v_gun_sparks_type = atoi(l + 16); }   /* line type: 1 plain orange (default), 2 additive glow */
        else if (!strncmp(l, "laser_trace=", 12)) { extern int sa2v_laser_trace; sa2v_laser_trace = atoi(l + 12); }   /* TEST ONLY: N LSRTRACE lines (mech laser displays vs gun point, sa2v_frameskip.c) */
        else if (!strncmp(l, "mech_pose_fix=", 14)) { extern int sa2v_mech_pose_fix; sa2v_mech_pose_fix = atoi(l + 14) != 0; }   /* mech gun / laser nodes follow the body on frameskip ticks (native/sa2v_frameskip.c) */
        else if (!strncmp(l, "texcache_noshare=", 17)) { extern int sa2v_texcache_noshare; sa2v_texcache_noshare = atoi(l + 17) != 0; }   /* 1 = old texcache frees (shared GBIX slots not kept) */
        else if (!strncmp(l, "menu_resident=", 14)) { extern int sa2v_menu_resident; sa2v_menu_resident = atoi(l + 14) != 0; { extern int sa2v_readcache_on; sa2v_readcache_on = sa2v_menu_resident; } }   /* menu textures stay loaded while the frontend runs (sa2v_mainmenu.c) */
        else if (!strncmp(l, "pad_script=", 11)) { snprintf(g_pad_script, sizeof g_pad_script, "%s", l + 11); size_t e = strlen(g_pad_script); while (e && (g_pad_script[e - 1] == '\r' || g_pad_script[e - 1] == '\n' || g_pad_script[e - 1] == ' ')) g_pad_script[--e] = 0; }   /* scripted pad input file (runtime/input/sa2v_padscript.h), default off */
#ifdef SA2V_PLM_BENCH
        else if (!strncmp(l, "plm_bench=", 10)) { snprintf(g_plm_bench, sizeof g_plm_bench, "%s", l + 10); }   /* pl_mpeg decode benchmark of this SFD at boot, then exit (sa2v_plmbench.c) */
        else if (!strncmp(l, "plm_frames=", 11)) g_plm_frames = atoi(l + 11);
#endif
#ifdef SA2V_MOVIE_NATIVE
        else if (!strncmp(l, "player_trace=", 13)) { g_ptrace_from_s = (unsigned)atoi(l + 13); const char *c = strchr(l + 13, ','); g_ptrace_n = c ? (unsigned)atoi(c + 1) : 600u; }   /* TEST ONLY: per-frame player position */
        else if (!strncmp(l, "movie_native_hw=", 16)) { extern int sa2v_movie_native_hw; sa2v_movie_native_hw = atoi(l + 16); }
        else if (!strncmp(l, "movie_native_swap=", 18)) { extern int sa2v_movie_native_swap; sa2v_movie_native_swap = atoi(l + 18); }
        else if (!strncmp(l, "movie_native_prio=", 18)) { extern int sa2v_movie_native_prio; sa2v_movie_native_prio = atoi(l + 18); }
        else if (!strncmp(l, "movie_native_async=", 19)) { extern int sa2v_movie_native_async; sa2v_movie_native_async = atoi(l + 19); }   /* 0 = all movie start set-up on the game thread (the old behaviour) */
        else if (!strncmp(l, "win_cam_cut=", 12)) { extern int sa2v_win_cam_cut; sa2v_win_cam_cut = atoi(l + 12); }   /* 1 (default) = no in-between shot at the clear camera's cut (sa2v_wincam.c) */
        else if (!strncmp(l, "movie_native_synclog=", 21)) { extern int sa2v_movie_native_synclog; sa2v_movie_native_synclog = atoi(l + 21); }   /* 1 = movnative.txt written line by line on the logging thread (crash-proof, slow) */
        else if (!strncmp(l, "movie_native_core=", 18)) { extern int sa2v_movie_native_core; sa2v_movie_native_core = atoi(l + 18); }
        else if (!strncmp(l, "movie_inevent=", 14)) { extern int sa2v_movie_inevent; sa2v_movie_inevent = !strncmp(l + 14, "native", 6) ? 1 : !strncmp(l + 14, "guest", 5) ? 0 : atoi(l + 14) != 0; }   /* in-event movies (320x240 clips on a TV / monitor inside a 3D event, sa2v_movienative.c): guest (default) = the game's own Sofdec player, native = the native player */
        else if (!strncmp(l, "movie_native=", 13)) { extern int sa2v_movie_native_on; sa2v_movie_native_on = atoi(l + 13); }   /* 1 = native pl_mpeg + ADX movie player (sa2v_movienative.c) */
#endif
#ifdef SA2V_MOVIE_DIAG
        else if (!strncmp(l, "movie_override=", 15)) { extern char sa2v_movie_override[16]; snprintf(sa2v_movie_override, sizeof sa2v_movie_override, "%s", l + 15); }
        else if (!strncmp(l, "movie_diag=", 11)) { extern int sa2v_moviediag_on; sa2v_moviediag_on = atoi(l + 11); }   /* 1 = MOVIEDIAG lines (diagnostic build, sa2v_moviediag.c) */
#endif
        else if (!strncmp(l, "pad_thread=", 11)) { extern int sa2v_pad_thread __attribute__((weak)); if (&sa2v_pad_thread) sa2v_pad_thread = atoi(l + 11); }   /* 0 off (default), 1 = a thread peeks the pad and the drain reads its ring, 2 = verify (PADTHR line); sa2v_pad_vita.c */
        else if (!strncmp(l, "chao_inherit=", 13)) { extern int sa2v_chaoslot_inherit; sa2v_chaoslot_inherit = atoi(l + 13); }   /* 0 (default): a new save has its own empty garden; 1 = a new generation starts as a copy of the previous garden */
        else if (!strncmp(l, "chao_per_slot=", 14)) { extern int sa2v_chaoslot_on; sa2v_chaoslot_on = atoi(l + 14); }   /* S1: one Chao garden file per save slot (runtime/files/sa2v_vfs.c), default 0 */
        else if (!strncmp(l, "chao_main_slot=", 15)) { extern int sa2v_chaoslot_main; sa2v_chaoslot_main = atoi(l + 15); }   /* the slot that inherits the shared SONIC2B__ALF, default -1 = none */
        else if (!strncmp(l, "pad_per_tick=", 13)) g_pad_per_tick = atoi(l + 13);   /* 1 = one pad sample per logic tick (docs/FIDELITY_TICK.md) */
        else if (!strncmp(l, "pad_real=", 9)) g_pad_real = atoi(l + 9);   /* TEST ONLY: 0 = ignore the real pad once the level runs (docs/INPUT_AUDIT.md) */
        else if (!strncmp(l, "bench_route=", 12)) g_bench_route = atoi(l + 12);   /* TEST ONLY: 1/2/3 = scripted pad route once the player is controllable (BUILD_AND_TEST.md); 4 = Chao garden circles + camera sweeps, 110 s, no buttons (tools/regress) */
        else if (!strncmp(l, "boot_stage=", 11)) g_boot_stage = atoi(l + 11);   /* TEST ONLY: 13 = City Escape */
        else if (!strncmp(l, "fileselect_test=", 16)) { extern int sa2v_fileselect_test; sa2v_fileselect_test = atoi(l + 16); } /* TEST ONLY: boot_menu + unlock_all required; unsupported-stage UI record in RAM */
        else if (!strncmp(l, "chao_race_hud=", 14)) { extern int sa2v_hud_chao_race; sa2v_hud_chao_race = atoi(l + 14); } /* Chao Race HUD for 16:9: bit1 minimap top left (default), bit2 name + stamina under TIME (default ON, sa2v_hud.c) */
        else if (!strncmp(l, "hud_dump=", 9)) { extern int sa2v_hud_dump; sa2v_hud_dump = atoi(l + 9); } /* TEST ONLY: log Chao World 2D sprite positions */
        else if (!strncmp(l, "hud_test=", 9)) { extern int sa2v_hud_test; sa2v_hud_test = atoi(l + 9); } /* TEST ONLY: 1 die, 2 mission-2 clear (sa2v_bootstage.c) */
        else if (!strncmp(l, "collector_test=", 15)) { extern int sa2v_collector_test; sa2v_collector_test = atoi(l + 15); } /* TEST ONLY: ten stock drives, boot_stage save protection required */
        else if (!strncmp(l, "glow_reload=", 12)) { extern int sa2v_glow_reload; sa2v_glow_reload = atoi(l + 12); } /* TEST ONLY: original Chaos Drive + Quit/reenter Pyramid Cave, no saves */
        else if (!strncmp(l, "boot_char=", 10)) g_boot_char = atoi(l + 10);
        else if (!strncmp(l, "unlock_all=", 11)) { extern int sa2v_bootstage_unlock_all; sa2v_bootstage_unlock_all = atoi(l + 11); }   /* TEST ONLY, never saved */
        else if (!strncmp(l, "hud_hidden=", 11)) { extern int sa2v_hud_hidden; sa2v_hud_hidden = atoi(l + 11); }   /* TEST ONLY: start with the HUD hidden (preview captures, 2026-11-17) */
        else if (!strncmp(l, "boot_menu=", 10)) { extern int sa2v_bootstage_menu, sa2v_bootstage_story_stop, sa2v_bootstage_boss_stop; sa2v_bootstage_menu = !strncmp(l + 10, "stageselect", 11); sa2v_bootstage_story_stop = !strncmp(l + 10, "story", 5); sa2v_bootstage_boss_stop = !strncmp(l + 10, "boss", 4); }
        else if (!strncmp(l, "boot_menu_story=", 16)) { extern int sa2v_bootstage_menu_story; sa2v_bootstage_menu_story = atoi(l + 16); }
        else if (!strncmp(l, "boot_menu_boss=", 15)) { extern int sa2v_bootstage_menu_boss; sa2v_bootstage_menu_boss = atoi(l + 15); }   /* boot_menu=boss: highlighted row 0 Hero / 1 Dark / 2 Last-All */
        else if (!strncmp(l, "boot_boss_done=", 15)) { extern int sa2v_bootstage_boss_done; sa2v_bootstage_boss_done = atoi(l + 15); }   /* boot_menu=boss: cleared mask (bit 0 Hero, 1 Dark, 2 Last-All) */
        else if (!strncmp(l, "boot_story_done=", 16)) { extern int sa2v_bootstage_story_done; sa2v_bootstage_story_done = atoi(l + 16); }
        else if (!strncmp(l, "boot_mainmenu=", 14)) { extern int sa2v_bootstage_menu, sa2v_bootstage_mainmenu; if (atoi(l + 14)) { sa2v_bootstage_menu = 1; sa2v_bootstage_mainmenu = 1; } }   /* test aid: title START + File Select A (FILE 01), stop on the idle main menu; default off */
        else if (!strncmp(l, "boot_menu_mission=", 18)) { extern int sa2v_bootstage_menu_mission; sa2v_bootstage_menu_mission = atoi(l + 18); }
        else if (!strncmp(l, "boot_menu_level=", 16)) { extern int sa2v_bootstage_menu_level; sa2v_bootstage_menu_level = atoi(l + 16); }
        else if (!strncmp(l, "test_chao_dest=", 15)) { extern int sa2v_bootstage_chao_dest; sa2v_bootstage_chao_dest = atoi(l + 15); }
        else if (!strncmp(l, "boot_story_pos=", 15)) { extern int sa2v_bootstage_story_pos; sa2v_bootstage_story_pos = atoi(l + 15); }   /* TEST ONLY: story sequence entry to start at (Dark 24: the e0411 FMV) */
        else if (!strncmp(l, "boot_story=", 11)) { extern int sa2v_bootstage_story; extern int sa2v_bootstage_parse_story(const char *); sa2v_bootstage_story = sa2v_bootstage_parse_story(l + 11); }   /* TEST ONLY: hero / dark = that story from the beginning, no saves */
        else if (!strncmp(l, "boot_mission=", 13)) g_boot_mission = atoi(l + 13);
        else if (!strncmp(l, "frameskip_max=", 14)) g_frameskip_max = atoi(l + 14);
        else if (!strncmp(l, "snd_tick=", 9)) { extern int sa2v_snd_tick; sa2v_snd_tick = atoi(l + 9); }   /* the game's sound update before every extra logic tick of a drawn frame (sa2v_frameskip.c; default 1) */
        else if (!strncmp(l, "snd_tick_log=", 13)) { extern int sa2v_snd_tick_log; sa2v_snd_tick_log = atoi(l + 13); }   /* DIAGNOSTIC: SNDPOOL line per 600 stage frames */
        else if (!strncmp(l, "fmv_audio=", 10)) { extern int sa2v_fmv_audio; sa2v_fmv_audio = atoi(l + 10); }   /* the intro's event clock follows its song (sa2v_fmvsync.h fix C; default 1) */
        else if (!strncmp(l, "fmvsync=", 8)) { extern int sa2v_fmvsync; sa2v_fmvsync = atoi(l + 8); }   /* event movies on the CRI clock: 0 off, 1 on, 2 measure (sa2v_fmvsync.h) */
        else if (!strncmp(l, "movie_lock=", 11)) { extern int sa2v_movie_lock __attribute__((weak)); if (&sa2v_movie_lock) sa2v_movie_lock = atoi(l + 11); }   /* 1 (default): movies shown at an even 2 vblanks per frame (sa2v_fpsauto.c) */
        else if (!strncmp(l, "fade_fix=", 9)) { extern int sa2v_fade_fix __attribute__((weak)); if (&sa2v_fade_fix) sa2v_fade_fix = atoi(l + 9); }   /* 1 (default): hide the near-zero fade bounce (sa2v_fadefix.c) */
        else if (!strncmp(l, "fade_cover=", 11)) { extern int sa2v_fade_cover __attribute__((weak)); if (&sa2v_fade_cover) sa2v_fade_cover = atoi(l + 11); }   /* 1 (default): the results-exit fade also covers the results text + HUD (sa2v_fadefix.c); 0 = the game's order */
        else if (!strncmp(l, "frame_pace=", 11)) g_frame_pace = atoi(l + 11);   /* 0 off; N >= 1: vblank-locked stage pacing, at most N vblanks per frame (sa2v_pace.h, docs/CAR_STUTTER.md) */
        else if (!strncmp(l, "finish=", 7)) g_finish = atoi(l + 7);   /* 1: wait for the GPU at every Present; 0: overlap CPU and GPU */
        else if (!strncmp(l, "native=", 7)) g_native = atoi(l + 7);
        else if (!strncmp(l, "rec_mb=", 7)) g_rec_mb = (unsigned)atoi(l + 7);
        else if (!strncmp(l, "shots=", 6)) g_shot_every = (unsigned)atoi(l + 6);
        else if (!strncmp(l, "shot_burst_stage=", 17)) { extern int sa2v_stageshot_n; sa2v_stageshot_n = atoi(l + 17); }   /* test aid: N (<= 60) frames from the shot_burst_on trigger as burst_NN.bmp + STAGESHOT lines (sa2v_stageshot.h) */
        else if (!strncmp(l, "shot_burst_skip=", 16)) { extern int sa2v_stageshot_skip; sa2v_stageshot_skip = atoi(l + 16); }   /* frames after the trigger before the first saved one */
        else if (!strncmp(l, "shot_burst_on=", 14)) { extern int sa2v_stageshot_on; extern int sa2v_stageshot_parse_on(const char *); const int w = sa2v_stageshot_parse_on(l + 14); if (w >= 0) sa2v_stageshot_on = w; }   /* load | init | mini | restore | end */
        else if (!strncmp(l, "shot_burst_level=", 17)) { extern int sa2v_stageshot_level; sa2v_stageshot_level = atoi(l + 17); }   /* only in this level (Big Foot 60) */
        else if (!strncmp(l, "shot_burst_log=", 15)) { extern int sa2v_stageshot_log; sa2v_stageshot_log = atoi(l + 15); }   /* STAGESHOT lines for M frames from the trigger (no extra images) */
        else if (!strncmp(l, "shot_anom=", 10)) { extern int sa2v_stageshot_anom; sa2v_stageshot_anom = atoi(l + 10); }   /* 1: inside the log window also save frames that jump vs the previous drawn one (ANOM[...], sa2v_stageshot.h) */
        else if (!strncmp(l, "shot_anom_max=", 14)) { extern int sa2v_stageshot_anom_max; sa2v_stageshot_anom_max = atoi(l + 14); }   /* cap of saved anomaly frames (default 40, <= 60) */
        else if (!strncmp(l, "shot_anom_pct=", 14)) { extern int sa2v_stageshot_anom_pct; sa2v_stageshot_anom_pct = atoi(l + 14); }   /* draws / tris / verts change threshold, percent (default 25) */
        else if (!strncmp(l, "shot_anom_cam=", 14)) { extern int sa2v_stageshot_anom_cam; sa2v_stageshot_anom_cam = atoi(l + 14); }   /* camera / target / player 0 jump threshold, units (default 15) */
        else if (!strncmp(l, "shot_anom_min=", 14)) { extern int sa2v_stageshot_anom_min; sa2v_stageshot_anom_min = atoi(l + 14); }   /* draw-count floor for the count test (default 100: loading frames ignored) */
        else if (!strncmp(l, "shot_longtri=", 13)) { extern int sa2v_longtri_n; sa2v_longtri_n = atoi(l + 13); }   /* test aid: log up to N stretched sprite quads (LONGTRI lines, sa2v_d3d9.c; 0 off) */
        else if (!strncmp(l, "shot_longtri_px=", 16)) { extern int sa2v_longtri_px; sa2v_longtri_px = atoi(l + 16); }   /* screen length floor (120) */
        else if (!strncmp(l, "shot_longtri_aspect=", 20)) { extern int sa2v_longtri_aspect; sa2v_longtri_aspect = atoi(l + 20); }   /* length / width floor (10) */
        else if (!strncmp(l, "shot_longtri_world=", 19)) { extern int sa2v_longtri_world; sa2v_longtri_world = atoi(l + 19); }   /* 1: also thin in the world (aspect / 2) */
        else if (!strncmp(l, "shot_longtri_verts=", 19)) { extern int sa2v_longtri_verts; sa2v_longtri_verts = atoi(l + 19); }   /* 0: sprite quads; 3..6: any draw up to N vertices */
        else if (!strncmp(l, "shot_longtri_blend=", 19)) { extern int sa2v_longtri_blend; sa2v_longtri_blend = atoi(l + 19); }   /* 1: alpha-blended draws only */
        else if (!strncmp(l, "shot_longtri_2d=", 16)) { extern int sa2v_longtri_2d; sa2v_longtri_2d = atoi(l + 16); }   /* 1: also the 2D layer */
        else if (!strncmp(l, "shot_longtri_frame=", 19)) { extern int sa2v_longtri_frame; sa2v_longtri_frame = atoi(l + 19); }   /* lines per frame (8) */
        else if (!strncmp(l, "light_trail_fix=", 16)) { extern int sa2v_lighttrail_fix __attribute__((weak)); if (&sa2v_lighttrail_fix) sa2v_lighttrail_fix = atoi(l + 16); }   /* 1 (default): street-light trails drop a mini-event's camera-reset frame (sa2v_lighttrail.c); 0 stock */
        else if (!strncmp(l, "noguest=", 8)) g_noguest = atoi(l + 8);   /* diagnostics: start nothing, only the monitors */
        else if (!strncmp(l, "crash_at=", 9)) g_crash_at = (unsigned)atoi(l + 9);   /* diagnostics: does a crash leave a dump? */
    }
}

/* ------------------------------------------------------------------------------------------------ trace ring */
static sa2v_rt g_rt;
/* Galaxy-kit lead 3 (2026-11-19): the reported ARM clock is not proof of the real one (Galaxy saw 444 reported as 500 and the reverse).
 * A chain of 8 dependent adds per loop runs at ~1 add per cycle on the A9, so adds / microsecond ~ MHz (a calibrated estimate: compare
 * runs, a 444 MHz unit reads ~11 % lower). About 4 ms on the calling thread. */
static unsigned sa2v_measure_mhz(void) {
    uint32_t n = 500000u, a = 1u;
    const uint64_t t0 = sceKernelGetProcessTimeWide();
    __asm__ volatile("1:\n\tadd %1, %1, #1\n\tadd %1, %1, #1\n\tadd %1, %1, #1\n\tadd %1, %1, #1\n"
                     "\tadd %1, %1, #1\n\tadd %1, %1, #1\n\tadd %1, %1, #1\n\tadd %1, %1, #1\n\tsubs %0, %0, #1\n\tbne 1b\n"
                     : "+r"(n), "+r"(a) : : "cc");
    const uint64_t dt = sceKernelGetProcessTimeWide() - t0;
    return dt ? (unsigned)(500000ull * 8ull / dt) : 0u;
}
#define RING_N 96
static char g_ring[RING_N][160]; static volatile unsigned g_ring_n; static SceUID g_trace_fd = -1;
/* every indirect call/jump target (with trace=1, once the import counter passes trace_from): the last lines before
 * a silent stop name the code that was running */
static void lookup_trace(uint32_t va) {
    if (g_trace_fd < 0 || g_rt.calls < g_trace_from) return;
    char b[48]; int n = snprintf(b, sizeof b, "L %08x t%u\n", (unsigned)va, g_rt.cur);
    sceIoWrite(g_trace_fd, b, (SceSize)n);
}
static void trace_line(void *ctx, const char *line) {
    (void)ctx;
    /* Forward the bounded mech-beam diagnostic directly to log.txt; the normal
     * trace ring is only dumped on crashes and trace=1 is far too noisy here. */
    if (!strncmp(line, "FRONTMECH ", 10)) lg("MECHDIAG %s", line);
    if (!strncmp(line, "TEXSRC ", 7)) lg("TEXSRC %s", line + 7);
    if (!strncmp(line, "COMLIVE ", 8)) lg("%s", line);
    unsigned i = g_ring_n++ % RING_N;
    snprintf(g_ring[i], sizeof g_ring[i], "%s", line);
    if (g_trace_fd >= 0 && g_rt.calls >= g_trace_from) { char b[200]; int n = snprintf(b, sizeof b, "%s\n", line); sceIoWrite(g_trace_fd, b, (SceSize)n); }
}
static void dump_ring(const char *why) {
    unsigned n = g_ring_n, from = n > RING_N ? n - RING_N : 0;
    lg("RING  last %u import calls (%s):", n - from, why);
    for (unsigned k = from; k < n; k++) lg("RING  %s", g_ring[k % RING_N]);
}

/* ------------------------------------------------------------------------------------------------ the runtime rig */
static uint8_t *g_mem;          /* guest address A is g_mem + A for A in [WINDOW_LO, WINDOW_HI) */
extern uint8_t *g_guest;
static sa2v_sched g_s;
/* rl_wait_release=1: the GXM producer's blocking waits (inside locked D3D9 calls: Present's frame-ahead wait, ring space,
 * fences) run without the runtime lock (sa2v_sched_wait_release; the baton stays with the caller) */
/* Safety (2026-10-29): while released, no other thread can enter D3D9/GXM: baton threads cannot run guest code (the
 * baton stays here), own threads are refused every D3D9/D3DX COM method (glue: sa2v_com_type_unlocked -> fatal) and wait
 * at the glue's gate for d3d9/d3dx9 imports (sa2v_d3d_released, set/cleared while this thread holds the lock). Not when
 * sa2v_com_unlocked_off = 1 (that switch also turns the COM refusal off). */
static void *gfx_wait_begin(void) {
    extern int sa2v_com_unlocked_off; extern volatile int sa2v_d3d_released;
    static __thread sa2v_sched_saved sv;
    if (sa2v_com_unlocked_off || __atomic_load_n(&sa2v_d3d_released, __ATOMIC_RELAXED)) return NULL;
    if (!sa2v_sched_holds_lock(&g_s)) return NULL;
    __atomic_store_n(&sa2v_d3d_released, 1, __ATOMIC_RELEASE);          /* still under the lock */
    if (sa2v_sched_wait_release(&g_s, &sv)) return (void *)&sv;
    __atomic_store_n(&sa2v_d3d_released, 0, __ATOMIC_RELEASE);
    return NULL;
}
static void gfx_wait_end(void *tok) {
    extern volatile int sa2v_d3d_released;
    sa2v_sched_wait_reacquire(&g_s, (const sa2v_sched_saved *)tok);
    __atomic_store_n(&sa2v_d3d_released, 0, __ATOMIC_RELEASE);          /* under the lock again */
}
/* run.cfg lock_release=MASK (runtime/imports/sa2v_relock.h): heavy runtime calls (VFS opens / probes 1, LoadLibrary 2, D3DX decode + mips 4) drop the runtime lock with the
 * rl_wait_release mechanism (needs rl_wait_release=1). LOCKREL line: releases done / refused (lock not held as a slot, or another release active), and the time spent unlocked. */
static uint32_t g_rel_n[4], g_rel_fail[4]; static uint64_t g_rel_us[4]; static __thread uint64_t t_rel_t0;
static int rel_k(int bit) { return bit == 1 ? 0 : bit == 2 ? 1 : bit == 4 ? 2 : 3; }
void *sa2v_rel_enter(int bit) {
    if (!(g_lock_release & bit)) return NULL;
    void *tok = gfx_wait_begin();
    if (!tok) { __atomic_add_fetch(&g_rel_fail[rel_k(bit)], 1u, __ATOMIC_RELAXED); return NULL; }
    t_rel_t0 = sa2v_plat_mono_us();
    return tok;
}
void sa2v_rel_leave(int bit, void *tok) {
    const uint64_t dt = sa2v_plat_mono_us() - t_rel_t0;
    gfx_wait_end(tok);
    const int k = rel_k(bit); g_rel_n[k]++; g_rel_us[k] += dt;   /* under the runtime lock again */
}
/* diagnostics (sa2v_snd_prof.c): the scheduler's wait counters of the own thread started at guest address `start` */
int sa2v_sched_own_waits(uint32_t start, uint64_t *rl_us, uint64_t w_us[8]) {
    for (unsigned i = 0; i < SA2V_MAX_THREADS; i++) if (g_s.t[i].own && g_s.t[i].start == start) {
        *rl_us = g_s.t[i].rl_wait_us; for (int k = 0; k < 8; k++) w_us[k] = g_s.t[i].wait_us[k]; return 1; }
    return 0;
}
/* the same thread's wait counts by kind and its state summary (diagnostics); returns 0 when no own thread has that start */
int sa2v_sched_own_wait_counts(uint32_t start, uint32_t n[8], uint64_t *run_us) {
    for (unsigned i = 0; i < SA2V_MAX_THREADS; i++) if (g_s.t[i].start == start) {
        for (int k = 0; k < 8; k++) n[k] = g_s.t[i].waits[k]; *run_us = g_s.t[i].run_us; return g_s.t[i].own ? 1 : 2; }
    return 0;
}
static sa2v_win g_win; static sa2v_com g_com; static sa2v_steam g_steam; static sa2v_input g_in; static sa2v_vfs g_vfs;
static sa2v_audio g_au; static sa2v_d3d9 g_d3;
extern const sa2v_glue_fn sa2v_glue_table[]; extern const unsigned sa2v_glue_table_n;
static volatile int g_done;

/* recording sink with a size cap (rec_mb in run.cfg, default 300): the card and the FTP pull stay manageable */
static uint64_t g_rec_bytes;
static int rec_capped_sink(void *ctx, const void *p, uint32_t n) {
    if (!ctx || g_rec_bytes + n > (uint64_t)g_rec_mb << 20) return 0;
    g_rec_bytes += n;
    return sa2v_rec_file_sink(ctx, p, n);
}
static uint64_t prof_clock(void) { return sceKernelGetSystemTimeWide(); }
static void prof_line(uint32_t pc, uint64_t us, uint32_t n) {
    const char *nm = "?"; char b[80];
    if (pc < 0x201400u) { const sa2v_import *it = sa2v_slot_info((pc - 0x200000u) / 16u); if (it) { snprintf(b, sizeof b, "%s!%s", it->dll, it->name); nm = b; } }
    else { unsigned ty, sl; if (sa2v_com_decode(pc, &ty, &sl)) { const sa2v_com_method *m = sa2v_com_find_method(&g_com, ty, sl);
                snprintf(b, sizeof b, "COM type %u slot %u %s", ty, sl, m && m->name ? m->name : ""); nm = b; } }
    lg("PROF  %#x %-48s %8.1f ms over %u calls (%.1f us each)", pc, nm, us / 1000.0, n, n ? (double)us / n : 0.0);
}
/* ------------------------------------------------------------------------------------------------ benchmark (BENCH / ROUTE) */
/* Frame statistics, always on (FPS brief 2, 2026-10-27). The gxm backend's present is wrapped (bench_present): per
 * presented frame two clock reads (around the inner present) and, with the GXM submission thread, one read of its
 * producer-side wait counters (ring space, fence, frames_ahead present, lent uploads: the time the game thread waited for
 * the GXM thread / GPU). Each frame's interval (end of one Present to the end of the next) and wait go to fixed arrays;
 * nothing is logged per frame. finish() prints the BENCH lines: "cold" (app start to bench_from s) and "steady"
 * (bench_from s to exit). cpu = interval - wait (the game thread's own work, translated + native + D3D9/GXM record).
 * Percentiles use the kept samples (kept= on the line; all frames while fewer than BENCH_N); fps, mean, max and the
 * over-33.4/50 ms counts use every frame. 1 % low = 1000 / mean of the slowest 1 % of frames (at least one frame). */
#ifndef SA2V_BENCH_N
#define SA2V_BENCH_N 65536u
#endif
#define BENCH_N SA2V_BENCH_N   /* rc22: 16384 covered only ~30-555 s of a soak at 30 fps; 7 arrays, 25 B/frame = 1.6 MB BSS */
#define BENCH_COLD_MAX (BENCH_N / 4u)
static uint32_t g_bf_iv[BENCH_N], g_bf_wt[BENCH_N], g_bf_tmp[BENCH_N];   /* interval us, wait us, sort scratch */
/* per frame also: game logic ticks run in it (FrameCount delta, capped at 255) and the main guest thread's yield + CS
 * wait time (sched wait_us[0] + [2]): BENCH ticks / BENCH worst lines show what the slow frames have in common */
static uint8_t g_bf_tk[BENCH_N]; static uint32_t g_bf_cs[BENCH_N], g_bf_bt[BENCH_N], g_bf_ow[BENCH_N]; static uint32_t g_bf_prev_fc; static uint64_t g_bf_prev_csw, g_bf_prev_bt, g_bf_prev_ow;
/* g_bf_ow: the main guest thread's other waits in the frame (event, thread, sleep, timer, multi, file I/O, runtime lock) */
/* g_bf_bt: run time of the OTHER baton guest threads (not own-core) in the frame: while one runs, the main thread cannot */
static uint32_t g_bf_n, g_bf_cold_n, g_bf_frame; static int g_bf_steady;
static struct bench_acc { uint32_t n, over33, over50, max_us, max_frame; uint64_t sum_us, wait_us, max_at_us, first_us, last_us; } g_ba[2];
static uint64_t g_bf_t0, g_bf_prev, g_bf_from_us; static uint32_t g_bf_prev_wait;
static volatile int g_bf_stop;
static void (*g_bf_inner)(void *ctx, const sa2v_gfx_state *st);
static const sa2v_gfx_thread_stats *g_bf_gst;
static uint32_t rt_rd32(uint32_t va);
static void ablive_stop(uint64_t now);
static int rt_player(float pos[3], int *act);
static unsigned g_tour_n, g_tour_auto; static int g_tour_twirl; static int tour_frame(uint64_t t_us, uint32_t iv_us, uint32_t wait_us, uint32_t gpu_us);   /* tele_tour (ROUTE-LOGIC block) */
static void bench_present(void *ctx, const sa2v_gfx_state *st) {
    const uint64_t t_in = sa2v_plat_mono_us();
    if (__builtin_expect(g_tele_n != 0, 0) && (t_in - g_bf_t0) / 1000000u >= g_tele_s) {
        const uint32_t e = rt_rd32(0x01DEA6C0u);   /* RT_PLAYER1 */
        if (e && rt_rd32(0x0174B03Cu)) { memcpy(g_mem + e + 0x14u, g_tele_xyz, 12); if (g_tele_cam) { memcpy(g_mem + 0x01DCFF0Cu, g_tele_camxyz, 12); } if (g_tele_rot) { const int32_t ry = g_tele_roty; memcpy(g_mem + e + 0x0Cu, &ry, 4); }
            if (--g_tele_n == 0) lg("TELEPORT done: player 1 at %.1f %.1f %.1f", (double)g_tele_xyz[0], (double)g_tele_xyz[1], (double)g_tele_xyz[2]); }
    }
    {   /* Jast 2026-12-19: SELECT (screenshot key) also stamps where the player and the camera are, as a ready teleport_at= line for a scripted run */
        extern volatile unsigned sa2v_shotkey_n; static unsigned seen;
        const unsigned sn = sa2v_shotkey_n;
        if (__builtin_expect(sn != seen, 0)) {
            seen = sn;
            const uint32_t e = rt_rd32(0x01DEA6C0u);
            if (e >= SA2V_WINDOW_LO && e + 0x20u < SA2V_WINDOW_HI) {
                float pp[3], cp[3], ct[3]; int32_t rot[3]; int16_t lv;
                memcpy(pp, g_mem + e + 0x14u, 12); memcpy(rot, g_mem + e + 0x08u, 12); memcpy(cp, g_mem + 0x01DCFF0Cu, 12); memcpy(ct, g_mem + 0x01DCFF30u, 12);
                memcpy(&lv, g_mem + 0x01934B70u, 2);
                lg("SHOTPOS %u level %d action %d pos %.2f %.2f %.2f rot %d %d %d | camera %.2f %.2f %.2f target %.2f %.2f %.2f | run.cfg: teleport_at=SECONDS:%.2f:%.2f:%.2f:%d",
                   sn, (int)lv, (int)g_mem[e], (double)pp[0], (double)pp[1], (double)pp[2], (int)rot[0], (int)rot[1], (int)rot[2],
                   (double)cp[0], (double)cp[1], (double)cp[2], (double)ct[0], (double)ct[1], (double)ct[2], (double)pp[0], (double)pp[1], (double)pp[2], (int)rot[1]);
            } else lg("SHOTPOS %u: no player object", sn);
        }
    }
    if (__builtin_expect(g_ptrace_n, 0) && (t_in - g_bf_t0) / 1000000u >= g_ptrace_from_s) {
        float pp[3]; int pa = -1; g_ptrace_f++;
        if (rt_player(pp, &pa)) {
            /* 2026-11-17 Chao World shake (pos constant at the middle panel): status (ground / object bits), rotation, the animation the game asks
             * for and plays (AnimInfo +0x174 mode, +0x176 next, +0x178 cur, +0x184 frame, MainCharObj2[0] 0x1DE9600) and the camera position, per frame */
            const uint32_t e = rt_rd32(0x01DEA6C0u), c2 = rt_rd32(0x01DE9600u);   /* RT_PLAYER1, MainCharObj2[0] */
            float cp[3]; memcpy(cp, g_mem + 0x01DCFF0Cu, 12);   /* RT_CAM_POS */
            unsigned st = 0, mo = 0, nx = 0, cu = 0; int32_t rx = 0, ry = 0, rz = 0; float fr = 0.0f;
            if (e) { uint16_t v; memcpy(&v, g_mem + e + 4u, 2); st = v; memcpy(&rx, g_mem + e + 8u, 4); memcpy(&ry, g_mem + e + 12u, 4); memcpy(&rz, g_mem + e + 16u, 4); }
            if (c2) { uint16_t v; memcpy(&v, g_mem + c2 + 0x174u, 2); mo = v; memcpy(&v, g_mem + c2 + 0x176u, 2); nx = v; memcpy(&v, g_mem + c2 + 0x178u, 2); cu = v; memcpy(&fr, g_mem + c2 + 0x184u, 4); }
            lg("PTRACE %u pos %.3f %.3f %.3f act %d st %04x rot %x %x %x anim m%u n%u c%u f%.3f cam %.3f %.3f %.3f", g_ptrace_f, pp[0], pp[1], pp[2], pa,
               st, (unsigned)rx & 0xFFFFu, (unsigned)ry & 0xFFFFu, (unsigned)rz & 0xFFFFu, mo, nx, cu, (double)fr, (double)cp[0], (double)cp[1], (double)cp[2]);
            g_ptrace_n--;
        }
    }
    if (__builtin_expect(sa2v_pmu, 0) || __builtin_expect(sa2v_pmu_pending(), 0)) {   /* PMU probe: frame boundary at Present entry (the game thread's CPU work of the frame is done) */
        char pb[420]; const unsigned ns = (unsigned)((t_in - g_bf_t0) / 1000000u);
        if (!sa2v_pmu_from_s) sa2v_pmu_from_s = g_prof_from;
        if (sa2v_pmu_frame(ns, pb, sizeof pb) > 0) lg("%s", pb);
    }
    { extern uint64_t sa2v_frame_start_us; extern uint32_t sa2v_prev_cpu_us;
      if (sa2v_frame_start_us && t_in > sa2v_frame_start_us) {
          const uint64_t dt = t_in - sa2v_frame_start_us;
          sa2v_prev_cpu_us = dt < 100000u ? (uint32_t)dt : 100000u;
      } }
    g_bf_inner(ctx, st);
    const uint64_t now = sa2v_plat_mono_us();
    extern uint64_t sa2v_frame_start_us;
    sa2v_frame_start_us = now;
    { extern int sa2v_cutsweep_mode __attribute__((weak)); extern volatile int sa2v_cutsweep_done __attribute__((weak)); extern void sa2v_cutsweep_present(uint32_t) __attribute__((weak));
      if (__builtin_expect(&sa2v_cutsweep_mode && sa2v_cutsweep_mode >= 0, 0)) {   /* run.cfg cut_sweep: the scene statistics take this frame's interval; the end of the sweep ends the run like skin_cycle */
          if (g_bf_prev && sa2v_cutsweep_present) sa2v_cutsweep_present((uint32_t)(now - g_bf_prev));
          if (&sa2v_cutsweep_done && sa2v_cutsweep_done) ablive_stop(now);
      } }
    uint32_t w;
    if (g_bf_gst) { const uint32_t c = g_bf_gst->wait_us_space + g_bf_gst->wait_us_fence + g_bf_gst->wait_us_present + g_bf_gst->wait_us_lent;
                    w = c - g_bf_prev_wait; g_bf_prev_wait = c; }
    else w = (uint32_t)(now - t_in);
    g_bf_frame++;
    sa2v_relax_frame();
    sa2v_ne_frame();
#ifdef SA2V_AUD2_TRACE
    sa2v_aud2_trace_frame();
#endif
    if (!g_bf_prev || g_bf_stop) { g_bf_prev = now; return; }
    const uint32_t iv = (uint32_t)(now - g_bf_prev);
    if (__builtin_expect(g_samp_spike, 0) && g_bf_prev) spk_commit(iv);
    g_bf_prev = now;
    if (w > iv) w = iv;
    if (__builtin_expect(g_tour_n != 0 || g_tour_auto != 0, 0)) { extern uint32_t sa2v_gfx_gpu_busy_us(void) __attribute__((weak));   /* run.cfg tele_tour (TEST ONLY) */
        if (tour_frame(now - g_bf_t0, iv, w, sa2v_gfx_gpu_busy_us ? sa2v_gfx_gpu_busy_us() : 0u)) ablive_stop(now); }
    if (__builtin_expect(sa2v_abl_on, 0) && sa2v_abl_frame(now - g_bf_t0, iv, w)) ablive_stop(now);
    if (__builtin_expect(g_cri_own >= 0, 0) && (g_bf_frame & 7u) == 0) cri_own_tick();   /* cri_own: threads created later too */   /* live A/B: segment stats + switches at this frame boundary */
    const int s = now >= g_bf_from_us;
    if (s && !g_bf_steady) { g_bf_steady = 1; g_bf_cold_n = g_bf_n;
#ifdef SA2V_AUD2_TRACE
                             sa2v_aud2_trace_reset();   /* the AUD2T sums then cover the BENCH steady window */
#endif
    }
    const uint32_t fc = rt_rd32(0x0174B03Cu); uint32_t tk = fc - g_bf_prev_fc; g_bf_prev_fc = fc; if (tk > 255u) tk = 255u;
    const uint64_t csw = g_s.t[0].wait_us[0] + g_s.t[0].wait_us[2]; const uint32_t cs = (uint32_t)(csw - g_bf_prev_csw); g_bf_prev_csw = csw;
    uint64_t btw = 0; for (unsigned i = 1; i < SA2V_MAX_THREADS; i++) btw += g_s.t[i].brun_us;   /* baton time only (own threads: 0) */
    const uint32_t bt = btw > g_bf_prev_bt ? (uint32_t)(btw - g_bf_prev_bt) : 0u; g_bf_prev_bt = btw;
    const sa2v_sthread *m0 = &g_s.t[0]; const uint64_t oww = m0->wait_us[1] + m0->wait_us[3] + m0->wait_us[4] + m0->wait_us[5] + m0->wait_us[6] + m0->wait_us[7] + m0->rl_wait_us;
    const uint32_t ow = (uint32_t)(oww - g_bf_prev_ow); g_bf_prev_ow = oww;
    struct bench_acc *a = &g_ba[s];
    if (!a->n) a->first_us = now - iv - g_bf_t0;
    a->last_us = now - g_bf_t0;
    a->n++; a->sum_us += iv; a->wait_us += w;
    if (iv > 33400u) a->over33++;
    if (iv > 50000u) a->over50++;
    if (iv > a->max_us) { a->max_us = iv; a->max_at_us = now - g_bf_t0; a->max_frame = g_bf_frame; }
    const uint32_t k = g_bf_n;
    if (k < (s ? BENCH_N : BENCH_COLD_MAX)) { g_bf_iv[k] = iv; g_bf_wt[k] = w; g_bf_tk[k] = (uint8_t)tk; g_bf_cs[k] = cs; g_bf_bt[k] = bt; g_bf_ow[k] = ow; g_bf_n = k + 1; }
    if (g_hitch_ms) {   /* run.cfg hitch_log=N: counters for every frame, one HITCH line per frame over N ms (what the main thread waited on, loads, audio underruns) */
        static uint64_t pw[8], prl, prc, prs, plw; static uint32_t pur, pll, pfc2;
        const sa2v_sthread *m = &g_s.t[0]; uint64_t cw[8]; for (int i = 0; i < 8; i++) cw[i] = m->wait_us[i];
        g_hs_frames++;
        static const uint32_t thr[5] = {100000u, 250000u, 500000u, 1000000u, 2000000u};
        for (int i = 0; i < 5; i++) if (iv > thr[i]) { g_hs_n[i]++; g_hs_win[i]++; }
        if (iv > 33400u) g_hs_sum_over33_us += iv - 33400u;
        if (iv > g_hs_max_us) { g_hs_max_us = iv; g_hs_max_at_s = (uint32_t)((now - g_bf_t0) / 1000000u); }
        if (iv > g_hitch_ms * 1000u && g_hs_lines < 300u) {
            extern uint32_t sa2v_loadwait_loads; extern uint64_t sa2v_loadwait_us;
            uint32_t ur = 0, dr = 0, mp = 0; sa2v_audio_vita_jitter(&ur, &dr, &mp);
            const uint32_t gm = rt_rd32(0x0174B040u), lvl = rt_rd32(0x01934B70u) & 0xFFFFu, fcn = rt_rd32(0x0174B03Cu);
            g_hs_lines++;
            lg("HITCH frame %u t %.2f s %.1f ms | gpu_wait %.1f | main waited: yield %.1f event %.1f cs %.1f thread %.1f sleep %.1f timer %.1f wfmo %.1f native %.1f rl %.1f ms | "
               "loads +%u (%.1f ms), underruns +%u, rl contended +%u slept +%u | game mode %u level %u fc %u (+%u)",
               g_bf_frame, (now - g_bf_t0) / 1e6, iv / 1000.0, w / 1000.0,
               (cw[0] - pw[0]) / 1000.0, (cw[1] - pw[1]) / 1000.0, (cw[2] - pw[2]) / 1000.0, (cw[3] - pw[3]) / 1000.0, (cw[4] - pw[4]) / 1000.0, (cw[5] - pw[5]) / 1000.0, (cw[6] - pw[6]) / 1000.0, (cw[7] - pw[7]) / 1000.0,
               (m->rl_wait_us - prl) / 1000.0, sa2v_loadwait_loads - pll, (sa2v_loadwait_us - plw) / 1000.0, ur - pur,
               g_s.rl_contended - (uint32_t)prc, g_s.rl_slept - (uint32_t)prs, gm, lvl, fcn, fcn - pfc2);
        }
        { extern uint32_t sa2v_loadwait_loads; extern uint64_t sa2v_loadwait_us; uint32_t ur = 0, dr = 0, mp = 0; sa2v_audio_vita_jitter(&ur, &dr, &mp);
          for (int i = 0; i < 8; i++) pw[i] = cw[i]; prl = m->rl_wait_us; prc = g_s.rl_contended; prs = g_s.rl_slept; plw = sa2v_loadwait_us; pll = sa2v_loadwait_loads; pur = ur; pfc2 = rt_rd32(0x0174B03Cu); }
    }
    if (g_spike_ms && sa2v_cpu_sections) {   /* run.cfg spike_ms=N (with cpu_sections=1): per-frame section split of frames over N ms */
        static unsigned prev[5]; unsigned cur[5]; sa2v_cpu_sections_snapshot(cur);
        unsigned d[5]; for (int i = 0; i < 5; i++) { d[i] = cur[i] - prev[i]; prev[i] = cur[i]; }
        static unsigned nlog;
        if (s && iv > g_spike_ms * 1000u && nlog < 600u) {
            nlog++;
            lg("SPIKE frame %u t %.1f ms %.1f ticks %u | stage %.1f objects %.1f collA %.1f collB %.1f display %.1f | gpu_wait %.1f cs_yield %.1f other_thr %.1f other_wait %.1f",
               g_bf_frame, (now - g_bf_t0) / 1e6, iv / 1000.0, tk, d[0] / 1000.0, d[1] / 1000.0, d[2] / 1000.0, d[3] / 1000.0, d[4] / 1000.0,
               w / 1000.0, cs / 1000.0, bt / 1000.0, ow / 1000.0);
        }
    }
}
static void frametrace_sink(const char *line) { lg("%s", line); }
/* installs the wrapper on the backend table before sa2v_d3d9_attach copies it (gxm only) */
static void bench_wrap(sa2v_gfx_backend *be) {
    g_bf_t0 = sa2v_plat_mono_us() - (sceKernelGetSystemTimeWide() - g_t0);   /* the app's start on the mono clock (log time 0) */
    g_bf_from_us = g_bf_t0 + (uint64_t)g_bench_from * 1000000u;
    if (g_gxt) g_bf_gst = sa2v_gfx_thread_stats_get(g_gxt);
    if (!be->present) return;
    g_bf_inner = be->present; be->present = bench_present;
}
static int bench_u32cmp(const void *x, const void *y) { const uint32_t a = *(const uint32_t *)x, b = *(const uint32_t *)y; return a < b ? -1 : a > b; }
static double bench_pct(const uint32_t *v, uint32_t k, double q) {   /* nearest rank of sorted v[0..k) */
    uint32_t i = (uint32_t)(q * k + 0.999999); if (i < 1) i = 1; if (i > k) i = k;
    return v[i - 1] / 1000.0;
}
static double bench_low(const uint32_t *v, uint32_t k, uint32_t per) {   /* fps of the mean of the slowest k/per frames */
    uint32_t m = (k + per - 1) / per; uint64_t sum = 0;
    for (uint32_t i = k - m; i < k; i++) sum += v[i];
    return sum ? 1e6 * m / (double)sum : 0.0;
}
static void bench_line(const char *name, const struct bench_acc *a, uint32_t from, uint32_t to) {
    const uint32_t k = to > from ? to - from : 0;
    if (!a->n || !k) { lg("BENCH %s frames=0", name); return; }
    memcpy(g_bf_tmp, g_bf_iv + from, k * sizeof g_bf_tmp[0]); qsort(g_bf_tmp, k, sizeof g_bf_tmp[0], bench_u32cmp);
    const double med = bench_pct(g_bf_tmp, k, 0.5), p95 = bench_pct(g_bf_tmp, k, 0.95), p99 = bench_pct(g_bf_tmp, k, 0.99);
    const double low1 = bench_low(g_bf_tmp, k, 100), low01 = bench_low(g_bf_tmp, k, 1000);
    for (uint32_t i = 0; i < k; i++) g_bf_tmp[i] = g_bf_iv[from + i] - g_bf_wt[from + i];
    qsort(g_bf_tmp, k, sizeof g_bf_tmp[0], bench_u32cmp);
    const double cmed = bench_pct(g_bf_tmp, k, 0.5), cp99 = bench_pct(g_bf_tmp, k, 0.99);
    memcpy(g_bf_tmp, g_bf_wt + from, k * sizeof g_bf_tmp[0]); qsort(g_bf_tmp, k, sizeof g_bf_tmp[0], bench_u32cmp);
    const double wp99 = bench_pct(g_bf_tmp, k, 0.99);
    const double mean = a->sum_us / 1000.0 / a->n, wmean = a->wait_us / 1000.0 / a->n;
    lg("BENCH %s from=%.1f to=%.1f frames=%u kept=%u fps=%.2f mean=%.2f median=%.2f p95=%.2f p99=%.2f low1=%.2f low01=%.2f "
       "over33=%u over50=%u max=%.1f max_at=%.1f max_frame=%u cpu_mean=%.2f cpu_median=%.2f cpu_p99=%.2f wait_mean=%.2f wait_p99=%.2f",
       name, a->first_us / 1e6, a->last_us / 1e6, a->n, k, a->sum_us ? 1e6 * a->n / (double)a->sum_us : 0.0, mean, med, p95, p99, low1, low01,
       a->over33, a->over50, a->max_us / 1000.0, a->max_at_us / 1e6, a->max_frame, mean - wmean, cmed, cp99, wmean, wp99);
}

/* ------------------------------------------------------------------------------------------------ live A/B switches */
/* Live-safe switches for run.cfg ab_live= (src/ablive.h, docs/LIVE_AB.md). Each runs on the game thread right after
 * Present returned (a frame boundary: no game draw call in progress). Anything not registered here is refused. */
static int abl_vtx_jobs(void *ctx, int v, int dry, const char **why) {   /* 0/1: pause / resume the worker's hooks */
    (void)ctx;
    if (v != 0 && v != 1 && v != 3) { *why = "values 0/1/3 only (2 = verify is a diagnostic, not live)"; return -1; }
    if (g_vtx_jobs == 2) { *why = "base vtx_jobs=2 (verify) is not live-switchable"; return -1; }
    if (!sa2v_vj_active() && sa2v_vj_pause(1) < 0) { *why = "worker not running (core 3 unavailable or start failed)"; return -1; }
    if (dry) return 0;
    const int r = sa2v_vj_pause(!v);
    if (r < 0) { *why = "worker not running"; return -1; }
    if (!r) g_vtx_jobs = v;
    return r;
}
static int g_vtx_pool_park;
static void vtx_pool_cfg(sa2v_vj_cfg *vc) {   /* vtx_pool= (sa2v_vtxjob.h): the second worker shares core 2 with the GXM submit thread (prio 160): it stays below it and never runs on core 0 */
    vc->pool = g_vtx_pool; vc->pool_core = g_vtx_pool_core; if (vc->pool_core == 0) vc->pool = vc->pool > 1 ? 1 : vc->pool;
    vc->pool_prio = g_vtx_pool_prio > 0 ? g_vtx_pool_prio : 0;
    if (vc->pool_prio && vc->pool_prio < 170) vc->pool_prio = 170;
    if (g_vtx_pool_spin >= 0) vc->pool_spin = (uint32_t)g_vtx_pool_spin;
}
static int abl_vtx_pool(void *ctx, int v, int dry, const char **why) {   /* 1 = second worker parked, 2 = both workers (needs a boot with vtx_pool>=1, or ab_live=vtx_pool=... which boots it) */
    (void)ctx;
    if (v != 1 && v != 2) { *why = "values 1/2 only (0 = the single-FIFO worker is a boot-time setting)"; return -1; }
    if (!sa2v_vj_pool_second()) { *why = "no second worker (vtx_jobs off, core 2 unusable, or start failed)"; return -1; }
    if (dry) return 0;
    if (sa2v_vj_pool_set(v) < 0) { *why = "pool_set refused"; return -1; }
    return 0;
}
static int abl_vtx_clip(void *ctx, int v, int dry, const char **why) {   /* 0/1: the flag-path 0x42D500 calls inline / to jobs */
    (void)ctx;
    if (v != 0 && v != 1) { *why = "values 0/1 only"; return -1; }
    if (!sa2v_vj_active() && sa2v_vj_pause(1) < 0) { *why = "needs vtx_jobs (worker not running)"; return -1; }
    if (dry) return 0;
    sa2v_vj_clip = v;                   /* read once per 0x42D500 call; at a frame boundary no call is in progress */
    return 0;
}
static int abl_ps_ivar_live(void *ctx, int v, int dry, const char **why) {   /* 0/1: linked pixel variants ignored / used */
    (void)ctx;
    if (v != 0 && v != 1) { *why = "values 0/1 only"; return -1; }
    if (!g_ps_ivar) { *why = "needs ps_ivar=1 (the .ivar rows are only read then)"; return -1; }
    if (dry) return 0;
    sa2v_gxm_set_ivar_live(v); g_ps_ivar_live = v;
    return 0;
}
static int abl_ps_cheap(void *ctx, int v, int dry, const char **why) {   /* 0..3: ps_cheap sibling programs (runtime/gxm sa2v_gfx_gxm.c) */
    (void)ctx;
    if (v < 0 || v > 3) { *why = "values 0..3 only"; return -1; }
    if (dry) return 0;
    extern int sa2v_gfx_ps_cheap;
    __atomic_store_n(&sa2v_gfx_ps_cheap, v, __ATOMIC_RELEASE);   /* latched by the render thread at its next draw */
    return 0;
}
static int abl_res_mode(void *ctx, int v, int dry, const char **why) {   /* -1 / 0 / 1 / 2: Resolution (runtime/gxm res_*), applied between frames */
    (void)ctx;
    if (v < -1 || v > 2) { *why = "res_mode is -1..2"; return -1; }
    if (dry) return 0;
    extern int sa2v_gfx_res_force;
    __atomic_store_n(&sa2v_gfx_res_force, v, __ATOMIC_RELEASE);
    return 0;
}
static int abl_at_off(void *ctx, int v, int dry, const char **why) {   /* 0/1/2: at_off (runtime/gxm/sa2v_gxm_atoff.h) */
    (void)ctx;
    if (v < 0 || v > 2) { *why = "values 0/1/2 only"; return -1; }
    extern int sa2v_gfx_at_off, sa2v_gfx_at_off_track;
    sa2v_gfx_at_off_track = 1;                                    /* texture alpha bounds from now on (textures uploaded before keep the test) */
    if (dry) return 0;
    __atomic_store_n(&sa2v_gfx_at_off, v, __ATOMIC_RELEASE);     /* latched by the render thread at its next draw */
    return 0;
}
static int abl_gxm_bcull(void *ctx, int v, int dry, const char **why) {   /* 0/1/2: gxm_bcull (runtime/gxm/sa2v_gxm_bcull.h) */
    (void)ctx;
    if (v < 0 || v > 2) { *why = "values 0/1/2 only"; return -1; }
    if (dry) return 0;
    extern int sa2v_gfx_bcull;
    __atomic_store_n(&sa2v_gfx_bcull, v, __ATOMIC_RELEASE);   /* latched by the render thread at its next draw */
    return 0;
}
static int abl_fog_skip(void *ctx, int v, int dry, const char **why) {   /* 0/1/2: fog_skip (runtime/gxm/sa2v_gxm_fogskip.h) */
    (void)ctx;
    if (v < 0 || v > 2) { *why = "values 0/1/2 only"; return -1; }
    if (dry) return 0;
    extern int sa2v_gfx_fog_skip;
    __atomic_store_n(&sa2v_gfx_fog_skip, v, __ATOMIC_RELEASE);   /* latched by the render thread at its next draw */
    return 0;
}
static int abl_idx_draw(void *ctx, int v, int dry, const char **why) {   /* 0/1: idx_draw (runtime/gxm/sa2v_gxm_idx.h) */
    (void)ctx;
    if (v != 0 && v != 1) { *why = "values 0/1 only"; return -1; }
    if (dry) return 0;
    extern int sa2v_gfx_idx_draw;
    __atomic_store_n(&sa2v_gfx_idx_draw, v, __ATOMIC_RELEASE);   /* latched by the render thread at its next draw */
    return 0;
}
static int abl_vs_fold(void *ctx, int v, int dry, const char **why) {   /* 0/1: vs_fold (runtime/gxm sa2v_gfx_gxm.c); needs vs_fold= in run.cfg at boot */
    (void)ctx;
    if (v != 0 && v != 1) { *why = "values 0/1 only"; return -1; }
    extern int sa2v_gfx_vs_fold;
    if (__atomic_load_n(&sa2v_gfx_vs_fold, __ATOMIC_ACQUIRE) < 0) { *why = "vs_fold not in run.cfg at boot (no .fold rows loaded)"; return -1; }
    if (dry) return 0;
    __atomic_store_n(&sa2v_gfx_vs_fold, v, __ATOMIC_RELEASE);   /* latched by the render thread at its next draw */
    return 0;
}
static int abl_kvar_live(void *ctx, int v, int dry, const char **why) {   /* 0/1: K variants (.var rows) ignored / used */
    (void)ctx;
    if (v != 0 && v != 1) { *why = "values 0/1 only"; return -1; }
    if (dry) return 0;
    extern int sa2v_gfx_kvar_live;
    __atomic_store_n(&sa2v_gfx_kvar_live, v, __ATOMIC_RELEASE);
    return 0;
}
static int abl_tex_bilin(void *ctx, int v, int dry, const char **why) {   /* 0/1: trilinear / nearest-mip (runtime/gxm sa2v_gfx_gxm.c tex_bilin) */
    (void)ctx;
    if (v != 0 && v != 1) { *why = "values 0/1 only"; return -1; }
    if (dry) return 0;
    extern int sa2v_gfx_tex_bilin;
    __atomic_store_n(&sa2v_gfx_tex_bilin, v, __ATOMIC_RELEASE);   /* latched by the render thread at its next draw */
    return 0;
}
static int abl_gxm_delta(void *ctx, int v, int dry, const char **why) {   /* 1/2: the GXM thread's state-delta encoding */
    (void)ctx;
    if (v != 1 && v != 2) { *why = "values 1/2 only"; return -1; }
    if (!g_gxt) { *why = "needs the GXM submission thread (gxm_thread=1)"; return -1; }
    if (dry) return 0;
    sa2v_gfx_thread_set_delta_v2(g_gxt, v == 2); g_gxm_delta = v;
    return 0;
}
/* chunkdraw bits that may change between frames: 1048576 CDW_LP (land pre-resolve: entries are validated per use by the
 * front end's res_gen, its texture-creation count, the texlist key and a per-model context hash, never by continuity, and
 * the recording writes only while the bit is set) and 32 CDW_PREF (prefetches only). Every other bit keeps caches whose
 * contents assume the bit was set all along (memo, keyed tables, constant skip, packets, 2c topology) or changes the
 * draw stream's structure: refused. */
#define ABL_CDW_LIVE (1048576 | 32 | 524288)   /* + 524288 CDW_CULL (mdraw 12-12): its caches are keyed on exact inputs, a culled call keeps its route */
static int abl_cdw_base = -1;
static int abl_chunkdraw(void *ctx, int v, int dry, const char **why) {
    (void)ctx; extern int sa2v_chunkdraw_mode;
    if (abl_cdw_base < 0) abl_cdw_base = sa2v_chunkdraw_mode;
    if ((v ^ abl_cdw_base) & ~ABL_CDW_LIVE) { *why = "only chunkdraw bits 1048576 (CDW_LP), 32 (CDW_PREF) and 524288 (CDW_CULL) may differ from the run.cfg value"; return -1; }
    if (dry) return 0;
    sa2v_chunkdraw_mode = (sa2v_chunkdraw_mode & ~ABL_CDW_LIVE) | (v & ABL_CDW_LIVE);   /* keep bits the runtime cleared itself */
    return 0;
}
/* cdw_cull (mdraw 12-12): 0 off, 1 the exact frustum cull (chunkdraw bit 524288), 2 verify (the bit on, sa2v_cull_verify:
 * every would-cull draw is re-checked per vertex and drawn anyway). Safe between frames: sa2v_cull.h (caches keyed on
 * exact inputs; a culled call still takes its route; cull_req is 0 outside a draw call). */
static void cdw_cull_apply(int v) {
    extern int sa2v_chunkdraw_mode; extern int sa2v_cull_verify;
    if (v) sa2v_chunkdraw_mode |= 524288; else sa2v_chunkdraw_mode &= ~524288;
    sa2v_cull_verify = v == 2;
    { extern int sa2v_cull_timing; sa2v_cull_timing = v == 3; }   /* 3 (mdraw 12-12b): cull + the CULLT cost line */
}
static int abl_cdw_cull(void *ctx, int v, int dry, const char **why) {
    (void)ctx;
    if (v < 0 || v > 3) { *why = "values 0/1/2/3 only"; return -1; }
    if (dry) return 0;
    cdw_cull_apply(v);
    return 0;
}
static int abl_cdw_cull_minv(void *ctx, int v, int dry, const char **why) {   /* mdraw 12-12b: sa2v_cull_minv (0 = test every draw) */
    (void)ctx; extern int sa2v_cull_minv;
    if (v < 0 || v > 65536) { *why = "0..65536"; return -1; }
    if (!dry) sa2v_cull_minv = v;
    return 0;
}
static int abl_chunkdraw_lp(void *ctx, int v, int dry, const char **why) {   /* 0/1 alias for chunkdraw bit 1048576 */
    (void)ctx; extern int sa2v_chunkdraw_mode;
    if (v != 0 && v != 1) { *why = "values 0/1 only"; return -1; }
    if (dry) return 0;
    if (v) sa2v_chunkdraw_mode |= 1048576; else sa2v_chunkdraw_mode &= ~1048576;
    return 0;
}
static int abl_fe_fast(void *ctx, int v, int dry, const char **why) {   /* 0/1: d3d_fe_fast (docs/FE_PERDRAW.md); switched at a
    frame boundary on the main thread; the resolve bitmap is dropped on every switch so no answer from an earlier "on" phase
    survives (entries are also generation-checked against res_gen) */
    (void)ctx;
    if (v != 0 && v != 1) { *why = "values 0/1 only (2 = check mode is a whole-run setting)"; return -1; }
    if (dry) return 0;
    sa2v_d3d9_fe_fast_forget(&g_d3); sa2v_d3d9_fe_fast = v; g_fe_fast = v;
    return 0;
}
static int abl_pmerge(void *ctx, int v, int dry, const char **why) {   /* 0/1: particle_merge (docs/PMERGE.md); switched after
    Present returned, which closed any open batch (a backend call), so no batch spans the switch */
    (void)ctx;
    if (v != 0 && v != 1) { *why = "values 0/1 only (2 = verify is a whole-run setting)"; return -1; }
    if (g_pmerge == 2) { *why = "base particle_merge=2 (verify) is not live-switchable"; return -1; }
    if (dry) return 0;
    sa2v_d3d9_pm_flush(&g_d3); sa2v_d3d9_pmerge = v;
    return 0;
}
static int g_deform_job_base = -1;   /* run.cfg deform_job= as started (live switching refused from 2 = verify) */
static int abl_deform_job(void *ctx, int v, int dry, const char **why) {   /* 0/1: the 0x4479E0 core-3 job (docs/DEFORM_JOB.md);
    a frame boundary: a job posted this frame was joined in the display pass already; sa2v_dfj_sync joins anything left */
    (void)ctx; extern int sa2v_deform_job, sa2v_deform_nat; extern void sa2v_dfj_sync(void);
    if (v != 0 && v != 1) { *why = "values 0/1 only (2 = verify is a whole-run setting)"; return -1; }
    if (g_deform_job_base == 2) { *why = "base deform_job=2 (verify) is not live-switchable"; return -1; }
    if (!sa2v_deform_nat) { *why = "needs deform_nat=1"; return -1; }
    if (!sa2v_vj_worker_alive()) { *why = "core-3 worker not running"; return -1; }
    if (dry) return 0;
    sa2v_dfj_sync(); sa2v_deform_job = v;
    return 0;
}
static int g_dfj_hunt_base = -1;   /* run.cfg dfj_hunt= as started (live switching refused from 2 = verify) */
static int abl_dfj_hunt(void *ctx, int v, int dry, const char **why) {   /* 0/1: the hunters' deform job (docs/DFJ_HUNT.md); a frame boundary: a job posted this frame
    was joined in the display pass already; sa2v_dfj_sync joins anything left */
    (void)ctx; extern int sa2v_dfj_hunt, sa2v_deform_nat2, sa2v_deform_nat3; extern void sa2v_dfj_sync(void);
    if (v != 0 && v != 1) { *why = "values 0/1 only (2 = verify is a whole-run setting)"; return -1; }
    if (g_dfj_hunt_base == 2) { *why = "base dfj_hunt=2 (verify) is not live-switchable"; return -1; }
    if (sa2v_deform_nat2 != 1 && sa2v_deform_nat3 != 1) { *why = "needs deform_nat2=1 and / or deform_nat3=1"; return -1; }
    if (!sa2v_vj_worker_alive()) { *why = "core-3 worker not running"; return -1; }
    if (dry) return 0;
    sa2v_dfj_sync(); sa2v_dfj_hunt = v;
    return 0;
}
static int g_deform_nat2_base = -1;   /* run.cfg deform_nat2= as started (live switching refused from 2 = verify) */
static int abl_deform_nat2(void *ctx, int v, int dry, const char **why) {   /* 0/1: the 0x4479E0 types 0x0F / 0x13 fast exact native (sa2v_deformnat.c);
    the switch is read once per call and the call is complete in itself (snapshot, no state across calls), so any frame boundary is safe */
    (void)ctx; extern int sa2v_deform_nat2;
    if (v != 0 && v != 1) { *why = "values 0/1 only (2 = verify is a whole-run setting)"; return -1; }
    if (g_deform_nat2_base == 2) { *why = "base deform_nat2=2 (verify) is not live-switchable"; return -1; }
    if (dry) return 0;
    sa2v_deform_nat2 = v;
    return 0;
}
static int g_deform_nat3_base = -1;   /* run.cfg deform_nat3= as started (live switching refused from 2 = verify) */
static int abl_deform_nat3(void *ctx, int v, int dry, const char **why) {   /* 0/1: the 0x4479E0 types 0x11 / 0x0D / 0x00 fast exact native (sa2v_deformnat.c);
    read once per call, the call is complete in itself (snapshot, no state across calls), so any frame boundary is safe */
    (void)ctx; extern int sa2v_deform_nat3;
    if (v != 0 && v != 1) { *why = "values 0/1 only (2 = verify is a whole-run setting)"; return -1; }
    if (g_deform_nat3_base == 2) { *why = "base deform_nat3=2 (verify) is not live-switchable"; return -1; }
    if (dry) return 0;
    sa2v_deform_nat3 = v;
    return 0;
}
static int g_coll_ax_base = -1;
static int abl_coll_ax(void *ctx, int v, int dry, const char **why) {   /* 0/1: the axis-polygon skip rule of 0x48CE40 (sa2v_landskip.h); read once per
    call on the main thread at the call's start: safe to switch any time */
    (void)ctx; extern int sa2v_coll_ax __attribute__((weak));
    if (!&sa2v_coll_ax) { *why = "coll_ax not linked in"; return -1; }
    if (g_coll_ax_base < 0) g_coll_ax_base = sa2v_coll_ax;
    if (v != 0 && v != 1) { *why = "values 0/1 only (2 = parity is a whole-run setting)"; return -1; }
    if (g_coll_ax_base == 2) { *why = "base coll_ax=2 (parity) is not live-switchable"; return -1; }
    if (dry) return 0;
    __atomic_store_n(&sa2v_coll_ax, v, __ATOMIC_RELAXED);
    return 0;
}
static int g_ce40_memo_base = -1;
static int abl_ce40_memo(void *ctx, int v, int dry, const char **why) {   /* 0/1: 0x48CE40 polygon-frame memo (sa2v_collmemo.h); a pure
    function memo (every input keyed, never invalidated) read once per polygon frame on the main thread: safe to switch any time */
    (void)ctx; extern int sa2v_ce40_memo __attribute__((weak));
    if (!&sa2v_ce40_memo) { *why = "ce40_memo not linked in"; return -1; }
    if (g_ce40_memo_base < 0) g_ce40_memo_base = sa2v_ce40_memo;
    if (v != 0 && v != 1) { *why = "values 0/1 only (2 = verify is a whole-run setting)"; return -1; }
    if (g_ce40_memo_base == 2) { *why = "base ce40_memo=2 (verify) is not live-switchable"; return -1; }
    if (dry) return 0;
    __atomic_store_n(&sa2v_ce40_memo, v, __ATOMIC_RELAXED);
    return 0;
}
static int g_f48_memo_base = -1, g_f48_mode_base = -1;
static int abl_land_block_union(void *ctx, int v, int dry, const char **why) {   /* 0/1: stock land block mask / union with the player cell */
    (void)ctx; extern int sa2v_land_block_union;
    if (v != 0 && v != 1) { *why = "values 0/1 only"; return -1; }
    if (dry) return 0;
    __atomic_store_n(&sa2v_land_block_union, v, __ATOMIC_RELAXED);
    return 0;
}
static int abl_coll_memo(void *ctx, int v, int dry, const char **why) {   /* 0/1: the 0x48C5E0 call memo (sa2v_native_logic2.c, run.cfg coll_memo): a pure function memo
    keyed by the probe, the key node, the mesh digest and the CRT flags (never invalidated), read once per call on the main thread: safe to switch any time */
    (void)ctx; extern int sa2v_f48_memo __attribute__((weak));
    if (!&sa2v_f48_memo) { *why = "coll_memo not linked in"; return -1; }
    if (g_f48_memo_base < 0) g_f48_memo_base = sa2v_f48_memo;
    if (v != 0 && v != 1) { *why = "values 0/1 only (2 = verify is a whole-run setting)"; return -1; }
    if (g_f48_memo_base == 2) { *why = "base coll_memo=2 (verify) is not live-switchable"; return -1; }
    if (dry) return 0;
    __atomic_store_n(&sa2v_f48_memo, v, __ATOMIC_RELAXED);
    return 0;
}
static int abl_coll_tri(void *ctx, int v, int dry, const char **why) {   /* 0/1/4: 0x48C5E0 triangle classification scalar / batched NEON / integer sign tests (run.cfg coll_tri): both exact
    (host difftest 0 differ), chosen per call on the main thread: safe to switch any time */
    (void)ctx; extern int sa2v_f48_mode __attribute__((weak));
    if (!&sa2v_f48_mode) { *why = "coll_tri not linked in"; return -1; }
    if (g_f48_mode_base < 0) g_f48_mode_base = sa2v_f48_mode;
    if (v != 0 && v != 1 && v != 4) { *why = "values 0 scalar / 1 batched / 4 integer signs only (2, 3, 5, 6 are diagnostic whole-run settings)"; return -1; }
    if (g_f48_mode_base >= 2) { *why = "base coll_tri=2/3 (verify / timed) is not live-switchable"; return -1; }
    if (dry) return 0;
    __atomic_store_n(&sa2v_f48_mode, v, __ATOMIC_RELAXED);
    return 0;
}
static int abl_trig_nat(void *ctx, int v, int dry, const char **why) {   /* 0/1/4/5: native atan2 (bit 1) / acos+asin (bit 4) (sa2v_trignat.c); pure
    function, so any switch point is safe (the frame boundary here) */
    (void)ctx; extern int sa2v_trig_nat __attribute__((weak));
    if (!&sa2v_trig_nat) { *why = "sa2v_trignat.c not linked"; return -1; }
    if (v != 0 && v != 1 && v != 4 && v != 5) { *why = "values 0/1/4/5 only (bit 2 = verify is a whole-run setting)"; return -1; }
    if (sa2v_trig_nat & 2) { *why = "base trig_nat with bit 2 (verify) is not live-switchable"; return -1; }
    if (dry) return 0;
    sa2v_trig_nat = v;
    return 0;
}
static int abl_ntick(void *ctx, int v, int dry, const char **why) {   /* 0/1: native-tick land skip (sa2v_objnat.c). The skip is decided per
    call of 0x47CD60 (plan at its land loop start) and leaves the same state as the full loop, so any switch point is safe (the frame boundary here) */
    (void)ctx; extern int sa2v_ntick __attribute__((weak));
    if (!&sa2v_ntick) { *why = "sa2v_objnat.c not linked"; return -1; }
    if (v != 0 && v != 1) { *why = "values 0/1 only"; return -1; }
    if (dry) return 0;
    sa2v_ntick = v;
    return 0;
}
static int abl_cam_glue(void *ctx, int v, int dry, const char **why) {   /* 0/1/3/4: cam_glue (sa2v_camglue.h); both paths leave the same
    state, so any switch point is safe (the frame boundary here) */
    (void)ctx; extern int sa2v_cam_glue __attribute__((weak));
    if (!&sa2v_cam_glue) { *why = "sa2v_camglue.h not linked"; return -1; }
    if (v != 0 && v != 1 && v != 3 && v != 4) { *why = "values 0/1/3/4 only (2 = verify is a whole-run setting)"; return -1; }
    if (sa2v_cam_glue == 2) { *why = "base cam_glue=2 (verify) is not live-switchable"; return -1; }
    if (dry) return 0;
    sa2v_cam_glue = v;
    return 0;
}
static int abl_part_batch(void *ctx, int v, int dry, const char **why) {   /* 0/1: particle setup batcher (sa2v_partnat.c); switched at a frame
    boundary, where no run is open, and both paths leave identical state */
    (void)ctx; extern int sa2v_part_batch __attribute__((weak));
    if (!&sa2v_part_batch) { *why = "sa2v_partnat.c not linked"; return -1; }
    if (v != 0 && v != 1 && v != 3) { *why = "values 0/1/3 only (2 / 4 = verify are whole-run settings)"; return -1; }
    if (sa2v_part_batch == 2 || sa2v_part_batch == 4) { *why = "base part_batch=2/4 (verify) is not live-switchable"; return -1; }
    if (dry) return 0;
    sa2v_part_batch = v;
    return 0;
}
static int abl_nce(void *ctx, int v, int dry, const char **why) {   /* 0/1 live (a frame boundary: no 0x42D500 call in flight); 2 / 3 are whole-run settings */
    (void)ctx; extern int sa2v_nce_mode __attribute__((weak));
    if (!&sa2v_nce_mode) { *why = "nce not linked"; return -1; }
    if (v != 0 && v != 1) { *why = "values 0/1 only (2 shadow / 3 verify are whole-run settings)"; return -1; }
    if (sa2v_nce_mode > 1) { *why = "base nce=2/3 is not live-switchable"; return -1; }
    if (dry) return 0;
    sa2v_nce_mode = v;
    return 0;
}
static int abl_nce_chain(void *ctx, int v, int dry, const char **why) {   /* 0/1 live (read per strip); 2 (verify the chain's guest writes) is a whole-run setting */
    (void)ctx; extern int sa2v_nce_chain __attribute__((weak));
    if (!&sa2v_nce_chain) { *why = "nce not linked"; return -1; }
    if (v != 0 && v != 1) { *why = "values 0/1 only"; return -1; }
    if (sa2v_nce_chain == 2) { *why = "base nce_chain=2 is not live-switchable"; return -1; }
    if (dry) return 0;
    sa2v_nce_chain = v;
    return 0;
}
static int abl_nce_l730(void *ctx, int v, int dry, const char **why) {   /* 0/1 live (a frame boundary); 2 (verify) is a whole-run setting */
    (void)ctx; extern int sa2v_nce_l730 __attribute__((weak));
    if (!&sa2v_nce_l730) { *why = "nce not linked"; return -1; }
    if (v != 0 && v != 1) { *why = "values 0/1 only"; return -1; }
    if (sa2v_nce_l730 == 2) { *why = "base nce_l730=2 is not live-switchable"; return -1; }
    if (dry) return 0;
    sa2v_nce_l730 = v;
    return 0;
}
static int abl_nce_lm(void *ctx, int v, int dry, const char **why) {   /* 0/1 live (a frame boundary); 2 (verify) is a whole-run setting */
    extern int sa2v_nce_lm[8] __attribute__((weak)); const unsigned w = (unsigned)(uintptr_t)ctx;
    if (!&sa2v_nce_lm) { *why = "nce not linked"; return -1; }
    if (v != 0 && v != 1) { *why = "values 0/1 only"; return -1; }
    if (sa2v_nce_lm[w] == 2) { *why = "base value 2 (verify) is not live-switchable"; return -1; }
    if (dry) return 0;
    sa2v_nce_lm[w] = v;
    return 0;
}
static int abl_nce_walk(void *ctx, int v, int dry, const char **why) {   /* 0/1 live (read per 0x42CAD0 call); 2 (verify) is a whole-run setting */
    (void)ctx; extern int sa2v_nce_walk __attribute__((weak));
    if (!&sa2v_nce_walk) { *why = "nce not linked"; return -1; }
    if (v != 0 && v != 1) { *why = "values 0/1 only"; return -1; }
    if (sa2v_nce_walk == 2) { *why = "base nce_walk=2 is not live-switchable"; return -1; }
    if (dry) return 0;
    sa2v_nce_walk = v;
    return 0;
}
static int abl_ncx(void *ctx, int v, int dry, const char **why) {   /* 0/1 live (read per 0x42D500 call); 2 (verify) is a whole-run setting */
    (void)ctx; extern int sa2v_ncx_mode __attribute__((weak));
    if (!&sa2v_ncx_mode) { *why = "ncx not linked"; return -1; }
    if (v != 0 && v != 1) { *why = "ncx live values are 0 and 1"; return -1; }
    if (sa2v_ncx_mode == 2) { *why = "base ncx=2 is not live-switchable"; return -1; }
    if (dry) return 0;
    sa2v_ncx_mode = v;
    return 0;
}
static int abl_ncx_vskip(void *ctx, int v, int dry, const char **why) {   /* 0/1 live: switching off materialises every live range at the next 0x42D500 call */
    (void)ctx; extern int sa2v_ncx_vskip __attribute__((weak));
    if (!&sa2v_ncx_vskip) { *why = "ncx not linked"; return -1; }
    if (v != 0 && v != 1) { *why = "ncx_vskip live values are 0 and 1"; return -1; }
    if (sa2v_ncx_vskip == 2) { *why = "base ncx_vskip=2 is not live-switchable"; return -1; }
    if (dry) return 0;
    sa2v_ncx_vskip = v;
    return 0;
}
static int abl_ncx_shd(void *ctx, int v, int dry, const char **why) {   /* 0/1 live (read per shadow-pass 0x42D500 call) */
    (void)ctx; extern int sa2v_ncx_shd __attribute__((weak));
    if (!&sa2v_ncx_shd) { *why = "ncx not linked"; return -1; }
    if (v != 0 && v != 1) { *why = "ncx_shd live values are 0 and 1"; return -1; }
    if (sa2v_ncx_shd == 2) { *why = "base ncx_shd=2 is not live-switchable"; return -1; }
    if (dry) return 0;
    sa2v_ncx_shd = v;
    return 0;
}
static int abl_ncx_fast(void *ctx, int v, int dry, const char **why) {   /* 0/1 live (read per strip) */
    (void)ctx; extern int sa2v_ncx_fast __attribute__((weak));
    if (!&sa2v_ncx_fast) { *why = "ncx not linked"; return -1; }
    if (v != 0 && v != 1) { *why = "ncx_fast live values are 0 and 1"; return -1; }
    if (dry) return 0;
    sa2v_ncx_fast = v;
    return 0;
}
static int abl_anim_replay(void *ctx, int v, int dry, const char **why) {   /* 0/1 live (read per 0x42D500 call); 2 (verify) / 3 (mutant) are whole-run settings */
    (void)ctx; extern int sa2v_anim_replay __attribute__((weak));
    if (!&sa2v_anim_replay) { *why = "anim replay not linked"; return -1; }
    if (v != 0 && v != 1) { *why = "anim_replay live values are 0 and 1"; return -1; }
    if (sa2v_anim_replay >= 2) { *why = "base anim_replay=2/3 is not live-switchable"; return -1; }
    if (dry) return 0;
    sa2v_anim_replay = v;
    return 0;
}
static int abl_anim_replay_v2(void *ctx, int v, int dry, const char **why) {   /* 0/1 live (read per served call): front-end strips vs one v2 run */
    (void)ctx; extern int sa2v_ar_v2 __attribute__((weak));
    if (!&sa2v_ar_v2) { *why = "anim replay not linked"; return -1; }
    if (v != 0 && v != 1) { *why = "anim_replay_v2 live values are 0 and 1"; return -1; }
    if (dry) return 0;
    sa2v_ar_v2 = v;
    return 0;
}
static int abl_anim_replay_b(void *ctx, int v, int dry, const char **why) {   /* 0/1 live (read per 0x42D500 call); 2 (verify) / 3 (mutant) are whole-run settings */
    (void)ctx; extern int sa2v_anim_replay_b __attribute__((weak));
    if (!&sa2v_anim_replay_b) { *why = "anim replay b not linked"; return -1; }
    if (v != 0 && v != 1) { *why = "anim_replay_b live values are 0 and 1"; return -1; }
    if (sa2v_anim_replay_b >= 2) { *why = "base anim_replay_b=2/3 is not live-switchable"; return -1; }
    if (dry) return 0;
    sa2v_anim_replay_b = v;
    return 0;
}
static int abl_anim_replay_c(void *ctx, int v, int dry, const char **why) {   /* 0/1 live (read per 0x42D500 call); 2 (verify) / 3 (mutant) are whole-run settings */
    (void)ctx; extern int sa2v_anim_replay_c __attribute__((weak));
    if (!&sa2v_anim_replay_c) { *why = "anim replay c not linked"; return -1; }
    if (v != 0 && v != 1) { *why = "anim_replay_c live values are 0 and 1"; return -1; }
    if (sa2v_anim_replay_c >= 2) { *why = "base anim_replay_c=2/3 is not live-switchable"; return -1; }
    if (dry) return 0;
    sa2v_anim_replay_c = v;
    return 0;
}
static int abl_nce_cup(void *ctx, int v, int dry, const char **why) {   /* 0/1 live (read per strip); 2 (verify) is a whole-run setting */
    (void)ctx; extern int sa2v_nce_cup __attribute__((weak));
    if (!&sa2v_nce_cup) { *why = "nce not linked"; return -1; }
    if (v != 0 && v != 1) { *why = "values 0/1 only"; return -1; }
    if (sa2v_nce_cup == 2) { *why = "base nce_cup=2 is not live-switchable"; return -1; }
    if (dry) return 0;
    sa2v_nce_cup = v;
    return 0;
}
static int abl_nce_ca20n(void *ctx, int v, int dry, const char **why) {   /* 0/1 live; 2 (verify) is a whole-run setting */
    (void)ctx; extern int sa2v_nce_ca20n __attribute__((weak));
    if (!&sa2v_nce_ca20n) { *why = "nce not linked"; return -1; }
    if (v != 0 && v != 1) { *why = "values 0/1 only"; return -1; }
    if (sa2v_nce_ca20n == 2) { *why = "base nce_ca20n=2 is not live-switchable"; return -1; }
    if (dry) return 0;
    sa2v_nce_ca20n = v;
    return 0;
}
#define ABL_SIMPLE01(fn, var, nm) static int fn(void *ctx, int v, int dry, const char **why) { (void)ctx; extern int var __attribute__((weak)); \
    if (!&var) { *why = nm " not linked"; return -1; } if (v != 0 && v != 1) { *why = nm " live values are 0 and 1"; return -1; } \
    if (var == 2) { *why = "base " nm "=2 is not live-switchable"; return -1; } if (dry) return 0; var = v; return 0; }
ABL_SIMPLE01(abl_nce_l730c, sa2v_nce_l730c, "nce_l730c")   /* 0/1 live (read per leaf call; the cache keeps its entries, every hit re-checks its inputs) */
ABL_SIMPLE01(abl_nce_l3f0c, sa2v_nce_l3f0c, "nce_l3f0c")
ABL_SIMPLE01(abl_ncx_vw, sa2v_ncx_vw, "ncx_vw")           /* 0/1 live (read per call) */
ABL_SIMPLE01(abl_ncx_f29, sa2v_ncx_f29, "ncx_f29")        /* 0/1 live (read per flagged 0x42D500 call; entries are shared with the unflagged calls, stale copy ranges are written late by the next reader) */
static int abl_nce20(void *ctx, int v, int dry, const char **why) {   /* the three nce20 pieces together: nce_l730c, nce_l3f0c, ncx_vw (0/1) */
    const int a = abl_nce_l730c(ctx, v, 1, why), b = a ? a : abl_nce_l3f0c(ctx, v, 1, why), c = b ? b : abl_ncx_vw(ctx, v, 1, why);
    if (c || dry) return c;
    abl_nce_l730c(ctx, v, 0, why); abl_nce_l3f0c(ctx, v, 0, why); abl_ncx_vw(ctx, v, 0, why);
    return 0;
}
static int abl_nce_lfn(void *ctx, int v, int dry, const char **why) {   /* 0/1 live; 2 (verify) is a whole-run setting */
    (void)ctx; extern int sa2v_nce_lfn __attribute__((weak));
    if (!&sa2v_nce_lfn) { *why = "nce not linked"; return -1; }
    if (v != 0 && v != 1) { *why = "values 0/1 only"; return -1; }
    if (sa2v_nce_lfn == 2) { *why = "base nce_lfn=2 is not live-switchable"; return -1; }
    if (dry) return 0;
    sa2v_nce_lfn = v;
    return 0;
}
static int abl_nce_pass(void *ctx, int v, int dry, const char **why) {   /* 0/1 live (read per call) */
    (void)ctx; extern int sa2v_nce_pass __attribute__((weak));
    if (!&sa2v_nce_pass) { *why = "nce not linked"; return -1; }
    if (v != 0 && v != 1) { *why = "values 0/1 only"; return -1; }
    if (dry) return 0;
    sa2v_nce_pass = v;
    return 0;
}
static int abl_nce_probe(void *ctx, int v, int dry, const char **why) {   /* 0/1 live (read per call): 0 probe the model's words at every use, 1 only at the first use per display pass */
    (void)ctx; extern int sa2v_nce_probe __attribute__((weak));
    if (!&sa2v_nce_probe) { *why = "nce not linked"; return -1; }
    if (v != 0 && v != 1) { *why = "values 0/1 only"; return -1; }
    if (dry) return 0;
    sa2v_nce_probe = v;
    return 0;
}
static int abl_nce_leaf(void *ctx, int v, int dry, const char **why) {   /* 0/1 live (decided per strip group); 2 (verify) is a whole-run setting */
    (void)ctx; extern int sa2v_nce_leaf __attribute__((weak));
    if (!&sa2v_nce_leaf) { *why = "nce not linked"; return -1; }
    if (v != 0 && v != 1) { *why = "values 0/1 only"; return -1; }
    if (sa2v_nce_leaf == 2) { *why = "base nce_leaf=2 is not live-switchable"; return -1; }
    if (dry) return 0;
    sa2v_nce_leaf = v;
    return 0;
}
static int abl_strip_fast(void *ctx, int v, int dry, const char **why) {   /* 0/1: the 0x42E750 entry loop (sa2v_native_ninja2.c strip750_*): both paths leave identical guest state */
    (void)ctx; extern int sa2v_strip_fast __attribute__((weak));
    if (!&sa2v_strip_fast) { *why = "strip_fast not linked"; return -1; }
    if (v != 0 && v != 1) { *why = "values 0/1 only (2 = verify is a whole-run setting)"; return -1; }
    if (sa2v_strip_fast & 2) { *why = "base strip_fast=2 (verify) is not live-switchable"; return -1; }
    if (dry) return 0;
    sa2v_strip_fast = v;
    return 0;
}
static int abl_efx_nat(void *ctx, int v, int dry, const char **why) {   /* 0/1/5: the garden effect vertex-vector draw native 0x41E650 (sa2v_efxnat.h); both
    paths leave identical guest state, so any frame boundary works */
    (void)ctx; extern int sa2v_efx_nat __attribute__((weak));
    if (!&sa2v_efx_nat) { *why = "sa2v_efxnat.h not linked"; return -1; }
    if (v != 0 && v != 1 && v != 5) { *why = "values 0 / 1 (literal native) / 5 (native + fast loops) only (2, 6 = verify are whole-run settings)"; return -1; }
    if (sa2v_efx_nat & 2) { *why = "base efx_nat=2 (verify) is not live-switchable"; return -1; }
    if (dry) return 0;
    sa2v_efx_nat = v;
    return 0;
}
static int abl_env_part(void *ctx, int v, int dry, const char **why) {   /* 0/1: env particle quad builder natives (sa2v_envpart.h); both
    paths leave identical guest state, so any frame boundary works */
    (void)ctx; extern int sa2v_env_part __attribute__((weak));
    if (!&sa2v_env_part) { *why = "sa2v_envpart.h not linked"; return -1; }
    if (v != 0 && v != 1) { *why = "values 0/1 only (2 = verify is a whole-run setting)"; return -1; }
    if (sa2v_env_part & 2) { *why = "base env_part=2 (verify) is not live-switchable"; return -1; }
    if (dry) return 0;
    sa2v_env_part = v;
    return 0;
}
static int abl_particle_nat(void *ctx, int v, int dry, const char **why) {   /* 0/1: sprite-particle task natives (sa2v_partnat.c); both
    paths leave identical state, so any switch point is safe (the frame boundary here) */
    (void)ctx; extern int sa2v_particle_nat __attribute__((weak));
    if (!&sa2v_particle_nat) { *why = "sa2v_partnat.c not linked"; return -1; }
    if (v != 0 && v != 1) { *why = "values 0/1 only (2 = verify is a whole-run setting)"; return -1; }
    if (sa2v_particle_nat & 2) { *why = "base particle_nat=2 (verify) is not live-switchable"; return -1; }
    if (dry) return 0;
    sa2v_particle_nat = v;
    return 0;
}
static int abl_part_ftol(void *ctx, int v, int dry, const char **why) {   /* 0/1: the particle callback's two _ftol calls done in place (sa2v_partnat.c PN_FTOL);
    read once per task-main call at entry and both paths leave identical guest state (particle_nat=2 verifies it), so any frame boundary works */
    (void)ctx; extern int sa2v_part_ftol __attribute__((weak));
    if (!&sa2v_part_ftol) { *why = "sa2v_partnat.c not linked"; return -1; }
    if (v != 0 && v != 1) { *why = "values 0/1 only"; return -1; }
    if (dry) return 0;
    sa2v_part_ftol = v;
    return 0;
}
/* part_fast=0/1: the particle callback as single-precision arithmetic when provably identical (sa2v_partnat.c pn_fast_cb); read per call */
static int abl_part_fast(void *ctx, int v, int dry, const char **why) {   /* 0/1: the particle callback's two _ftol calls done in place (sa2v_partnat.c PN_FTOL);
    read once per task-main call at entry and both paths leave identical guest state (particle_nat=2 verifies it), so any frame boundary works */
    (void)ctx; extern int sa2v_part_fast __attribute__((weak));
    if (!&sa2v_part_fast) { *why = "sa2v_partnat.c not linked"; return -1; }
    if (v != 0 && v != 1) { *why = "values 0/1 only"; return -1; }
    if (dry) return 0;
    sa2v_part_fast = v;
    return 0;
}
/* part_job=0/1: the particle task main as a worker job (sa2v_partjob.inc). The job is joined before the next task list / display / heap op,
 * so at the frame boundary where the switch runs nothing is pending; sa2v_pj_sync joins anything left. 2 / 3 (verify / window check) are whole-run settings. */
static int g_part_job_base = -1;
static int abl_part_job(void *ctx, int v, int dry, const char **why) {
    (void)ctx; extern int sa2v_part_job __attribute__((weak)); extern void sa2v_pj_sync(void) __attribute__((weak));
    if (!&sa2v_part_job) { *why = "sa2v_partnat.c not linked"; return -1; }
    if (v != 0 && v != 1) { *why = "values 0/1 only (2 / 3 are whole-run settings)"; return -1; }
    if (g_part_job_base < 0) g_part_job_base = sa2v_part_job;
    if (g_part_job_base >= 2) { *why = "base part_job=2|3 is not live-switchable"; return -1; }
    if (!sa2v_vj_worker_alive()) { *why = "vtx_jobs worker not running"; return -1; }
    if (dry) return 0;
    if (sa2v_pj_sync) sa2v_pj_sync();
    sa2v_part_job = v;
    return 0;
}
/* pdraw_job=0/1: the particle draw walk's quad builder computed ahead on the worker (sa2v_pdrawjob.inc). Between walks nothing is consumed;
 * a job still running only reads guest memory: sa2v_pdraw_sync waits for it. 2 (verify) is a whole-run setting. */
static int g_pdraw_job_base = -1;
static int abl_pdraw_job(void *ctx, int v, int dry, const char **why) {
    (void)ctx; extern int sa2v_pdraw_job __attribute__((weak)); extern void sa2v_pdraw_sync(void) __attribute__((weak));
    if (!&sa2v_pdraw_job) { *why = "sa2v_partnat.c not linked"; return -1; }
    if (v != 0 && v != 1) { *why = "values 0/1 only (2 = verify is a whole-run setting)"; return -1; }
    if (g_pdraw_job_base < 0) g_pdraw_job_base = sa2v_pdraw_job;
    if (g_pdraw_job_base >= 2) { *why = "base pdraw_job=2 is not live-switchable"; return -1; }
    if (v && !sa2v_vj_worker_alive()) { *why = "vtx_jobs worker not running"; return -1; }
    if (dry) return 0;
    if (sa2v_pdraw_sync) sa2v_pdraw_sync();
    sa2v_pdraw_job = v;
    return 0;
}
/* dl_job=0/1: the Dry Lagoon swarm children update as a worker job (sa2v_dljob.c). Pending jobs are joined (sa2v_dj_sync) before the
 * switch; 2 / 3 (verify / window check) are whole-run settings. */
/* coll_job=0/1 live: a pending job is joined (sa2v_cj_sync) before the switch; 2 / 3 (verify / window check) are whole-run settings. */
static int g_coll_job_base = -1;
static int abl_coll_job(void *ctx, int v, int dry, const char **why) {
    (void)ctx; extern int sa2v_coll_job __attribute__((weak)); extern void sa2v_cj_sync(void) __attribute__((weak)); extern int sa2v_cj_start(int, int, uint32_t) __attribute__((weak));
    if (!&sa2v_coll_job || !sa2v_cj_start) { *why = "sa2v_colljob.c not linked"; return -1; }
    if (v != 0 && v != 1) { *why = "values 0/1 only (2 / 3 are whole-run settings)"; return -1; }
    if (g_coll_job_base < 0) g_coll_job_base = sa2v_coll_job;
    if (g_coll_job_base >= 2) { *why = "base coll_job=2|3 is not live-switchable"; return -1; }
    if (dry) return 0;
    if (v && sa2v_cj_start(g_cj_core, g_cj_prio, (uint32_t)g_cj_spin)) { *why = "coll_job worker not started"; return -1; }
    if (sa2v_cj_sync) sa2v_cj_sync();
    sa2v_coll_job = v;
    return 0;
}
/* native-pipe (docs/NATIVE_PIPE.md) live switches: pipe_steal 0/1/2 (read by main at each join: no sync needed), pipe_prio mask 0..3 (each worker
 * applies it at its next loop turn, <= 100 ms) */
static int abl_pipe_steal(void *ctx, int v, int dry, const char **why) {
    (void)ctx; extern int sa2v_pipe_steal __attribute__((weak));
    if (!&sa2v_pipe_steal) { *why = "sa2v_colljob.c not linked"; return -1; }
    if (v < 0 || v > 2) { *why = "values 0/1/2"; return -1; }
    if (!dry) sa2v_pipe_steal = v;
    return 0;
}
static int abl_pipe_prio(void *ctx, int v, int dry, const char **why) {
    (void)ctx; extern volatile int sa2v_pipe_prio __attribute__((weak));
    if (!&sa2v_pipe_prio) { *why = "sa2v_colljob.c not linked"; return -1; }
    if (v < 0 || v > 3) { *why = "mask 0..3"; return -1; }
    if (!dry) sa2v_pipe_prio = v;
    return 0;
}
/* coll_job_fast=0/1 live (sa2v_jobtwin.c): the switch waits for a pending job (sa2v_cj_sync); the routers read it per handler call */
static int abl_coll_job_fast(void *ctx, int v, int dry, const char **why) {
    (void)ctx; extern volatile int sa2v_cj_fast __attribute__((weak)); extern void sa2v_cj_sync(void) __attribute__((weak));
    if (!&sa2v_cj_fast) { *why = "sa2v_jobtwin.c not linked"; return -1; }
    if (v != 0 && v != 1) { *why = "values 0/1 only"; return -1; }
    if (dry) return 0;
    if (sa2v_cj_sync) sa2v_cj_sync();
    sa2v_cj_fast = v;
    return 0;
}
/* ne_skin=0/1 live (native-char2): stateless per op (each weighted op decides on entry; the vertex worker reads the key per op) */
static int g_ne_skin_base = -1;
static int abl_ne_skin(void *ctx, int v, int dry, const char **why) {
    (void)ctx; extern int sa2v_nskin __attribute__((weak)); extern void sa2v_nskin_set(int) __attribute__((weak));
    if (!&sa2v_nskin || !sa2v_nskin_set) { *why = "sa2v_nskin.c not linked"; return -1; }
    if (v != 0 && v != 1) { *why = "values 0/1 only (2 = verify is a whole-run setting)"; return -1; }
    if (g_ne_skin_base < 0) g_ne_skin_base = sa2v_nskin;
    if (g_ne_skin_base >= 2) { *why = "base ne_skin=2 is not live-switchable"; return -1; }
    if (dry) return 0;
    sa2v_nskin_set(v);
    return 0;
}
/* skin_job=0/1 live: the op is a synchronous fork-join inside one native call, nothing pends between calls */
static int g_skin_job_base = -1;
static int abl_skin_job(void *ctx, int v, int dry, const char **why) {
    (void)ctx; extern int sa2v_skin_job __attribute__((weak));
    if (!&sa2v_skin_job) { *why = "sa2v_skinjob.c not linked"; return -1; }
    if (v != 0 && v != 1) { *why = "values 0/1 only (2 = verify is a whole-run setting)"; return -1; }
    if (g_skin_job_base < 0) g_skin_job_base = sa2v_skin_job;
    if (g_skin_job_base >= 2) { *why = "base skin_job=2 is not live-switchable"; return -1; }
    if (!sa2v_vj_worker_alive()) { *why = "vtx_jobs worker not running"; return -1; }
    if (dry) return 0;
    sa2v_skin_job = v;
    return 0;
}
static int abl_rvskip(void *ctx, int v, int dry, const char **why) {   /* audio_rvskip 0/1/2 (exact reverb skip on silence) */
    (void)ctx; extern int aud2m_rvskip __attribute__((weak));
    if (v < 0 || v > 2 || !&aud2m_rvskip) { *why = "0..2 (native mixer)"; return -1; }
    if (!dry) aud2m_rvskip = v;
    return 0;
}
static int abl_obj_bake(void *ctx, int v, int dry, const char **why) {   /* 0 / 8 (TEST ONLY ceiling) / 9 census; needs chunkdraw bit 262144 */
    (void)ctx; extern int sa2v_chunkdraw_mode, sa2v_objbake;
    if (v != 0 && v != 1 && v != 8 && v != 9) { *why = "0, 1 (merge), 8 or 9"; return -1; }
    if (v && !(sa2v_chunkdraw_mode & 262144)) { *why = "needs chunkdraw bit 262144"; return -1; }
    if (!dry) sa2v_objbake = v;
    return 0;
}
static int abl_obj_world(void *ctx, int v, int dry, const char **why) {
    (void)ctx; extern int sa2v_obj_world __attribute__((weak));
    if (!&sa2v_obj_world) { *why = "not built"; return -1; }
    if (v < 0 || v > 2) { *why = "0, 1 (curated), 2 (auto)"; return -1; }
    if (!dry) sa2v_obj_world = v;
    return 0;
}
static int abl_aud2m_gate(void *ctx, int v, int dry, const char **why) {
    (void)ctx; extern uint32_t aud2m_gate __attribute__((weak));
    if (!&aud2m_gate) { *why = "not built"; return -1; }
    if (v < 0 || v > 255) { *why = "0..255 bitmask"; return -1; }
    if (!dry) aud2m_gate = (uint32_t)v;
    return 0;
}
static int abl_diag_skipcb(void *ctx, int v, int dry, const char **why) {   /* TEST ONLY: decimal guest address of a display callback, 0 = off; needs chunkdraw bit 262144 */
    (void)ctx; extern int sa2v_chunkdraw_mode, sa2v_diag_skipcb;
    if (v && !(sa2v_chunkdraw_mode & 262144)) { *why = "needs chunkdraw bit 262144 (native display walk) in run.cfg"; return -1; }
    if (!dry) sa2v_diag_skipcb = v;
    return 0;
}
static int abl_relax_cull(void *ctx, int v, int dry, const char **why) {   /* units, 0 = off; needs chunkdraw bit 262144 in the boot */
    (void)ctx; extern int sa2v_chunkdraw_mode;
    if (v < 0 || v > 100000) { *why = "0..100000 units"; return -1; }
    if (v > 0 && !(sa2v_chunkdraw_mode & 262144)) { *why = "needs chunkdraw bit 262144 (native display walk) in run.cfg"; return -1; }
    if (!dry) sa2v_relax_set_cull(v);
    return 0;
}
static int abl_relax_cull_q(void *ctx, int v, int dry, const char **why) {
    (void)ctx; if (v != 0 && v != 1) { *why = "0/1 only"; return -1; }
    if (!dry) sa2v_relax_cull_q = v;
    return 0;
}
static int abl_ne_ptcl(void *ctx, int v, int dry, const char **why) {   /* ne_ptcl 0/1 (2 = verify is a whole-run setting); the pass keeps no state across frames */
    (void)ctx; extern int sa2v_ne_ptcl __attribute__((weak));
    if (!&sa2v_ne_ptcl) { *why = "sa2v_partnat.c not linked"; return -1; }
    if (v != 0 && v != 1) { *why = "values 0/1 only (2 = verify is a whole-run setting)"; return -1; }
    if (!dry) sa2v_ne_ptcl = v;
    return 0;
}
static int abl_mt_ptcl(void *ctx, int v, int dry, const char **why) {   /* mt_ptcl 0/1: read by the main thread only (post at the display entry, take at the walk); a plan left over is dropped at the next post */
    (void)ctx; extern int sa2v_mt_ptcl __attribute__((weak));
    if (!&sa2v_mt_ptcl) { *why = "sa2v_partnat.c not linked"; return -1; }
    if (v != 0 && v != 1 && v != 3 && v != 4 && v != 5 && v != 6) { *why = "0, 1, 3, 4, 5 or 6 (2 = verify is a whole-run setting)"; return -1; }   /* 6 = 5 + the native setup tail */   /* 5 (native-mt J) = 4 without core 0's copy of the blocks into the game's vertex buffer */   /* 3 = + vertex blocks, 4 = + native run draw / UP-ring arena (native-mt F) */
    if (!dry) sa2v_mt_ptcl = v;
    return 0;
}
static int abl_ne_ptcl_merge(void *ctx, int v, int dry, const char **why) {
    (void)ctx; extern int sa2v_ne_ptcl_merge __attribute__((weak));
    if (!&sa2v_ne_ptcl_merge) { *why = "sa2v_partnat.c not linked"; return -1; }
    if (v != 0 && v != 1) { *why = "0/1 only"; return -1; }
    if (!dry) sa2v_ne_ptcl_merge = v;
    return 0;
}
static int abl_ne_env(void *ctx, int v, int dry, const char **why) {   /* between builder calls nothing is pending, so a switch at any frame boundary is safe */
    (void)ctx; extern int sa2v_ne_env __attribute__((weak));
    if (!&sa2v_ne_env) { *why = "sa2v_partnat.c not linked"; return -1; }
    if (v != 0 && v != 1) { *why = "0/1 only"; return -1; }
    if (!dry) sa2v_ne_env = v;
    return 0;
}
static int abl_env_fast(void *ctx, int v, int dry, const char **why) {   /* 0/1: a builder call is done by one path from entry to return, so a switch at any frame boundary is safe */
    (void)ctx; extern int sa2v_env_fast __attribute__((weak));
    if (!&sa2v_env_fast) { *why = "sa2v_partnat.c not linked"; return -1; }
    if (v != 0 && v != 1 && v != 3) { *why = "0/1/3 only"; return -1; }
    if (sa2v_env_fast == 2 || sa2v_env_fast == 4) { *why = "base env_fast=2/4 (verify) is not live-switchable"; return -1; }
    if (!dry) sa2v_env_fast = v;
    return 0;
}
static int abl_ne_ptcl_sort(void *ctx, int v, int dry, const char **why) {
    (void)ctx; extern int sa2v_ne_ptcl_sort __attribute__((weak));
    if (!&sa2v_ne_ptcl_sort) { *why = "sa2v_partnat.c not linked"; return -1; }
    if (v < 0 || v > 3) { *why = "0..3 only"; return -1; }
    if (!dry) sa2v_ne_ptcl_sort = v;
    return 0;
}
static int abl_relax_ptcl(void *ctx, int v, int dry, const char **why) {   /* keep 1 of N cosmetic particle draws; 0/1 = all */
    (void)ctx; if (v < 0 || v > 64) { *why = "0..64 only"; return -1; }
    if (!dry) sa2v_relax_ptcl = v;
    return 0;
}
static int abl_shadow_dist(void *ctx, int v, int dry, const char **why) {   /* units; reduced mode (shadows=1) keeps other tasks' shadows within N of player 1; 0 = players only */
    (void)ctx; extern float sa2v_shadow_dist;
    if (v < 0 || v > 100000) { *why = "0..100000"; return -1; }
    if (!dry) sa2v_shadow_dist = (float)v;
    return 0;
}
static int abl_chao_shadow_area(void *ctx, int v, int dry, const char **why) {   /* Chao World round shadows; 100 = the game's own */
    (void)ctx; extern int sa2v_chao_shadow_area;
    if (v < 1 || v > 1000) { *why = "1..1000"; return -1; }
    if (!dry) sa2v_chao_shadow_area = v;
    return 0;
}
static int abl_shadow_max(void *ctx, int v, int dry, const char **why) {   /* reduced mode cap of shadows per frame, 0 = none */
    (void)ctx; extern int sa2v_shadow_max;
    if (v < 0 || v > 64) { *why = "0..64"; return -1; }
    if (!dry) sa2v_shadow_max = v;
    return 0;
}
static int abl_relax_shadow_reuse(void *ctx, int v, int dry, const char **why) {   /* N: full mask pass every Nth frame; 0/1 off; needs shadows=2 */
    (void)ctx; if (v < 0 || v > 16) { *why = "0..16"; return -1; }
    if (!dry) sa2v_relax_shadow_reuse = v;
    return 0;
}
static int abl_relax_folia(void *ctx, int v, int dry, const char **why) {   /* N: 1 in N DL foliage plants not drawn; 0/1 off; stateless */
    (void)ctx; if (v < 0 || v > 16) { *why = "0..16"; return -1; }
    if (!dry) sa2v_relax_folia = v;
    return 0;
}
static int abl_relax_bfly(void *ctx, int v, int dry, const char **why) {   /* N: 1 in N DL butterflies drawn; 0/1 off; stateless; needs bfly_nat=1 */
    (void)ctx; extern int sa2v_bfly_nat;
    if (v < 0 || v > 16) { *why = "0..16"; return -1; }
    if (v > 1 && sa2v_bfly_nat != 1 && sa2v_bfly_nat != 2) { *why = "needs bfly_nat=1"; return -1; }
    if (!dry) sa2v_relax_bfly = v;
    return 0;
}
static int abl_ne_shadow(void *ctx, int v, int dry, const char **why) {   /* 0/1; needs shadows=2 */
    (void)ctx; extern int sa2v_shadows;
    if (v < 0 || v > 2) { *why = "0 off, 1 decals, 2 silhouette + decals"; return -1; }
    if (v && sa2v_shadows != 2) { *why = "needs shadows=2"; return -1; }
    if (!dry) sa2v_ne_shadow = v;
    return 0;
}
static int abl_ne_shadow_scale(void *ctx, int v, int dry, const char **why) {
    (void)ctx; if (v < 25 || v > 400) { *why = "25..400 percent"; return -1; }
    if (!dry) sa2v_ne_shadow_scale = v;
    return 0;
}
static int abl_ne_shadow_alpha(void *ctx, int v, int dry, const char **why) {
    (void)ctx; if (v < 0 || v > 255) { *why = "0..255"; return -1; }
    if (!dry) sa2v_ne_shadow_alpha = v;
    return 0;
}
static int abl_ne_shadow_every(void *ctx, int v, int dry, const char **why) {
    (void)ctx; if (v < 1 || v > 4) { *why = "1..4"; return -1; }
    if (!dry) sa2v_ne_shadow_every = v;
    return 0;
}
static int abl_ne_shadow_auto(void *ctx, int v, int dry, const char **why) {
    (void)ctx; if (v != 0 && v != 1) { *why = "0/1 only"; return -1; }
    if (!dry) sa2v_ne_shadow_auto = v;
    return 0;
}
static int abl_ne_shadow_lift(void *ctx, int v, int dry, const char **why) {
    (void)ctx; if (v < 0 || v > 100) { *why = "0..100 tenths"; return -1; }
    if (!dry) sa2v_ne_shadow_lift = v;
    return 0;
}
static int abl_relax_shadow_blob(void *ctx, int v, int dry, const char **why) {   /* 0/1; needs shadows=2 or 1 */
    (void)ctx; if (v != 0 && v != 1) { *why = "0/1 only"; return -1; }
    if (!dry) sa2v_relax_shadow_blob = v;
    return 0;
}
static int abl_relax_shadow_blob_scale(void *ctx, int v, int dry, const char **why) {
    (void)ctx; if (v < 25 || v > 400) { *why = "25..400 percent"; return -1; }
    if (!dry) sa2v_relax_shadow_blob_scale = v;
    return 0;
}
static int abl_ne_chao(void *ctx, int v, int dry, const char **why) {   /* bit mask, see sa2v_nchao.inc */
    (void)ctx; extern int sa2v_ne_chao; if (v < 0 || v > 255) { *why = "0..255 (bits 1 engine, 2 jiggle once per frame, 4 verify, 8 skip scratch, 16 scalar, 32 self-check, 64 stage timers + kernel bench, 128 far/off-view skip)"; return -1; }
    if (!dry) sa2v_ne_chao = v;
    return 0;
}
static int abl_relax_deform(void *ctx, int v, int dry, const char **why) {   /* 0/1; needs deform_nat2=1 / deform_nat3=1 (the hunters' natives) */
    (void)ctx; if (v != 0 && v != 1) { *why = "0/1 only"; return -1; }
    if (!dry) sa2v_relax_deform = v;
    return 0;
}
static int abl_relax_chao_pose(void *ctx, int v, int dry, const char **why) {   /* N: pose of off-view / far Chao 1 call in N; 0/1 off */
    (void)ctx; if (v < 0 || v > 16) { *why = "0..16"; return -1; }
    if (!dry) sa2v_relax_chao_pose = v;
    return 0;
}
static int abl_relax_chao_far(void *ctx, int v, int dry, const char **why) {
    (void)ctx; if (v < 0 || v > 100000) { *why = "0..100000 units"; return -1; }
    if (!dry) sa2v_relax_chao_far = v;
    return 0;
}
static void gfxp_apply_now(int prof) {   /* pt5-native: the mapping of sa2v_gfxprofile.h applied to the live variables (boot and ab_live) */
    extern int sa2v_shadows, sa2v_ne_shadow, sa2v_ne_shadow_every, sa2v_ne_chao, sa2v_deform_nat3, sa2v_player_shadow_off, sa2v_object_shadow_off;
    extern int sa2v_ne_ptcl_sort __attribute__((weak)); extern int sa2v_nl_walk;
    sa2v_gfxp_vars_t gv = { &sa2v_shadows, &sa2v_relax_shadow_reuse, &sa2v_relax_deform, &sa2v_relax_chao_pose, &sa2v_relax_chao_far, &sa2v_relax_ptcl,
                            &sa2v_ne_shadow, &sa2v_ne_shadow_every, &sa2v_ne_chao, &sa2v_ne_ptcl_sort, &sa2v_deform_nat3, &sa2v_nl_walk, &sa2v_relax_folia, &sa2v_relax_bfly, &sa2v_player_shadow_off, &sa2v_object_shadow_off };
    sa2v_gfxp_apply_v(prof, g_rx_explicit, &gv);
    if (!g_bfly_nat_expl) {   /* relax_bfly (Performance) needs the native butterflies display (exact; bfly_nat=1); other profiles put it back */
        extern int sa2v_bfly_nat;
        if (prof == 2 && sa2v_bfly_nat == 0) { sa2v_bfly_set(1); g_bfly_by_prof = 1; }
        else if (prof != 2 && g_bfly_by_prof) { sa2v_bfly_set(0); g_bfly_by_prof = 0; }
    }
    { extern int sa2v_rv2i_prof2 __attribute__((weak)); if (&sa2v_rv2i_prof2) sa2v_rv2i_prof2 = prof == 2; }   /* rv2i: GPU-instanced foliage only under Performance (Jast: the reorder is allowed there) */
}
static int abl_gfx_profile(void *ctx, int v, int dry, const char **why) {   /* 0/1/2: re-applies the mapping (explicit run.cfg keys keep their value) */
    (void)ctx; extern int sa2v_shadows;
    if (v < 0 || v > 2) { *why = "0/1/2 only"; return -1; }
    if (dry) return 0;
    g_gfx_profile = v;
    gfxp_apply_now(v);
    return 0;
}
static int abl_ne_tasks(void *ctx, int v, int dry, const char **why) {   /* 0/1/2/4: native task walks (sa2v_ne.c) */
    (void)ctx; if (v < 0 || v > 7) { *why = "0..7"; return -1; }
    if (!dry) sa2v_ne_set_tasks(v);
    return 0;
}
static int abl_ne_obj(void *ctx, int v, int dry, const char **why) {   /* mask of native objects (sa2v_ne_obj.c) */
    (void)ctx; if (v < 0 || v > 0xFFFF) { *why = "0..65535"; return -1; }
    if (!dry) sa2v_ne_set_obj((unsigned)v);
    return 0;
}
static int abl_d1x(void *ctx, int v, int dry, const char **why) {   /* D1 sub-switches (NATIVE_S2 s.14): ctx 0 d1_memo 0..2, 1 d1_wide 0/1, 2 d1_ip 0/1 */
    extern int sa2v_d1_memo, sa2v_d1_wide, sa2v_d1_ip;
    extern int sa2v_d1_sparse;
    const int k = (int)(intptr_t)ctx, mx = k == 3 ? 15 : k ? 1 : 2; if (v < 0 || v > mx) { *why = "0..max"; return -1; }
    if (!dry) { if (k == 0) sa2v_d1_memo = v; else if (k == 1) sa2v_d1_wide = v; else if (k == 2) sa2v_d1_ip = v; else sa2v_d1_sparse = v; }
    return 0;
}
static int abl_d2(void *ctx, int v, int dry, const char **why) {   /* D2 instance items (sa2v_d3d9.c) 0 / 1 / 2; any switch point is safe: the pending matrix upload and the dirty marks stay valid for the inline path */
    extern int sa2v_d2_mode;
    (void)ctx; if (v < 0 || v > 2) { *why = "0/1/2"; return -1; }
    if (!dry) sa2v_d2_mode = v;
    return 0;
}
static int abl_d1(void *ctx, int v, int dry, const char **why) {   /* D1 emitter material replay (sa2v_nce.c) 0 / 1 / 2 */
    extern int sa2v_d1_set(int);
    (void)ctx; if (v < 0 || v > 2) { *why = "0/1/2"; return -1; }
    if (!dry) sa2v_d1_set(v);
    return 0;
}
static int abl_s2(void *ctx, int v, int dry, const char **why) {   /* S2 prep-ahead (sa2v_objd.c) 0 / 1 / 2 */
    extern int sa2v_s2_set(int);
    (void)ctx; if (v < 0 || v > 2) { *why = "0/1/2"; return -1; }
    if (!dry) sa2v_s2_set(v);
    return 0;
}
static int abl_bfly(void *ctx, int v, int dry, const char **why) {   /* native DL butterflies display (sa2v_bfly.c) 0 guest / 1 native on main / 3 verify (2 = packet: not built); stateless per call */
    (void)ctx; if (v < 0 || v > 3 || v == 2) { *why = "0/1/3 (2 = packet drawer not built)"; return -1; }
    if (!dry) sa2v_bfly_set(v);
    return 0;
}
static int abl_objd(void *ctx, int v, int dry, const char **why) {   /* native object display (sa2v_objd.c) 0 / 1 / 2 */
    (void)ctx; if (v < 0 || v > 2) { *why = "0/1/2"; return -1; }
    if (!dry) sa2v_objd_set(v);
    return 0;
}
static int abl_ne_cam(void *ctx, int v, int dry, const char **why) {   /* 0 translated / 1 native / 2 verify camera driver (sa2v_ne_cam.c) */
    (void)ctx; if (v < 0 || v > 2) { *why = "0/1/2"; return -1; }
    if (!dry) sa2v_ne_set_cam(v);
    return 0;
}
static int abl_ne_clip(void *ctx, int v, int dry, const char **why) {   /* 0/1/2 ClipObject wrap (sa2v_ne_clip.c) */
    (void)ctx; if (v < 0 || v > 2) { *why = "0/1/2"; return -1; }
    if (!dry) sa2v_ne_set_clip(v);
    return 0;
}
static int abl_ne_verify(void *ctx, int v, int dry, const char **why) {
    (void)ctx; if (v < 0 || v > 1) { *why = "0/1"; return -1; }
    if (!dry) sa2v_ne_set_verify(v);
    return 0;
}
static int abl_relax_tick(void *ctx, int v, int dry, const char **why) {   /* N: decorative off-view / far objects run 1 tick in N; 0/1 off */
    (void)ctx; if (v < 0 || v > 8) { *why = "0..8"; return -1; }
    if (!dry) sa2v_relax_tick = v;
    return 0;
}
static int abl_relax_tick_far(void *ctx, int v, int dry, const char **why) {
    (void)ctx; if (v < 0 || v > 100000) { *why = "0..100000 units"; return -1; }
    if (!dry) sa2v_relax_tick_far = v;
    return 0;
}
static int abl_far30(void *ctx, int v, int dry, const char **why) {   /* far30 (sa2v_ne.c): 0 off, 1 far non-colliding, 2 + far colliding, 9 census */
    (void)ctx; extern int sa2v_far30; if (v != 0 && v != 1 && v != 2 && v != 3 && v != 8 && v != 9) { *why = "0, 1, 2, 3 (safe), 8 (safe census) or 9"; return -1; }
    if (!dry) sa2v_far30 = v;
    return 0;
}
static int abl_cri_post(void *ctx, int v, int dry, const char **why) {   /* cri_post (sa2v_aud2_shim.c): 0 inline, 1 post, 2/3 verify. No drain needed: every
    fence works from the shim's pending table, not from the key, so jobs posted before a switch are still fenced (0x77EE90 entry, re-job, free) */
    (void)ctx; extern int sa2v_cri_post __attribute__((weak));
    if (!&sa2v_cri_post) { *why = "not built (aud2 shim / SA2V_CRIPOST)"; return -1; }
    if (v < 0 || v > 3) { *why = "0 (inline), 1 (post), 2/3 (verify)"; return -1; }
    if (!dry) __atomic_store_n(&sa2v_cri_post, v, __ATOMIC_RELAXED);
    return 0;
}
static int abl_cri_kick(void *ctx, int v, int dry, const char **why) {   /* cri_kick (sa2v_aud2_shim.c): bit 1 wake audio after a posted job, bit 2 drain between burst blocks, bit 4 first-job only, bit 8 wake once at sub_77ee90 exit */
    (void)ctx; extern int sa2v_cri_kick __attribute__((weak));
    if (!&sa2v_cri_kick) { *why = "not built"; return -1; }
    if (v < 0 || v > 15) { *why = "0..15"; return -1; }
    if (!dry) __atomic_store_n(&sa2v_cri_kick, v, __ATOMIC_RELAXED);
    return 0;
}
static int abl_far30_dist(void *ctx, int v, int dry, const char **why) {
    (void)ctx; extern int sa2v_far30_dist; if (v < 50 || v > 100000) { *why = "50..100000 units"; return -1; }
    if (!dry) sa2v_far30_dist = v;
    return 0;
}
static int abl_shadows(void *ctx, int v, int dry, const char **why) {   /* 0/1/2: sa2v_shadows (gfxdiag.c), read per shadow pass */
    (void)ctx; extern int sa2v_shadows;
    if (v < 0 || v > 2) { *why = "0/1/2 only"; return -1; }
    if (!dry) sa2v_shadows = v;
    return 0;
}
static int abl_landtable_dist(void *ctx, int v, int dry, const char **why) {   /* units; 0 = game's own distance; read per land pass (sa2v_drawdist.c) */
    (void)ctx;
    if (v < 0 || v > 100000) { *why = "0..100000 units"; return -1; }
    if (!dry) sa2v_landtable_dist = v;
    return 0;
}
static int abl_skin_job_min(void *ctx, int v, int dry, const char **why) {   /* entries per op below which the op runs inline; read per call on the main thread */
    (void)ctx; extern int sa2v_skj_min __attribute__((weak));
    if (!&sa2v_skj_min) { *why = "sa2v_skinjob.c not linked"; return -1; }
    if (v < 16 || v > 65536) { *why = "16..65536 only"; return -1; }
    if (dry) return 0;
    sa2v_skj_min = v;
    return 0;
}
static int g_dl_job_base = -1;
static int abl_dl_job(void *ctx, int v, int dry, const char **why) {
    (void)ctx; extern int sa2v_dl_job __attribute__((weak)); extern void sa2v_dj_sync(void) __attribute__((weak));
    if (!&sa2v_dl_job) { *why = "sa2v_dljob.c not linked"; return -1; }
    if (v != 0 && v != 1) { *why = "values 0/1 only (2 / 3 are whole-run settings)"; return -1; }
    if (g_dl_job_base < 0) g_dl_job_base = sa2v_dl_job;
    if (g_dl_job_base >= 2) { *why = "base dl_job=2|3 is not live-switchable"; return -1; }
    if (!sa2v_vj_worker_alive()) { *why = "vtx_jobs worker not running"; return -1; }
    if (dry) return 0;
    if (sa2v_dj_sync) sa2v_dj_sync();
    sa2v_dl_job = v;
    return 0;
}
/* quad_fast=0/1: the quad builder 0x4911E0 as plain C when provably identical (sa2v_quadfast.inc); read per call, both paths leave identical guest state (particle_nat=2 verifies it) */
static int abl_quad_fast(void *ctx, int v, int dry, const char **why) {
    (void)ctx; extern int sa2v_quad_fast __attribute__((weak));
    if (!&sa2v_quad_fast) { *why = "sa2v_partnat.c not linked"; return -1; }
    if (v != 0 && v != 1) { *why = "values 0/1 only"; return -1; }
    if (dry) return 0;
    sa2v_quad_fast = v;
    return 0;
}
static int abl_sort_disp(void *ctx, int v, int dry, const char **why) {   /* 0/1/3: the sorted display natives 0x470D20
    (sa2v_sortdisp.c); exact and stateless (no cache), the switch is read once per call at entry, so any point is safe */
    (void)ctx; extern int sa2v_sort_disp __attribute__((weak));
    if (!&sa2v_sort_disp) { *why = "sa2v_sortdisp.c not linked"; return -1; }
    if (v != 0 && v != 1 && v != 3) { *why = "values 0/1/3 only (2 = verify is a whole-run setting)"; return -1; }
    if (sa2v_sort_disp == 2) { *why = "base sort_disp=2 (verify) is not live-switchable"; return -1; }
    if (dry) return 0;
    sa2v_sort_disp = v;
    return 0;
}
static int abl_coll_resp2(void *ctx, int v, int dry, const char **why) {   /* 0/1: the item-response handler natives
    (sa2v_collresp2.c); exact and stateless (no cache, no counters the game reads), so any switch point is safe (frame boundary) */
    (void)ctx; extern int sa2v_coll_resp2 __attribute__((weak));
    if (!&sa2v_coll_resp2) { *why = "sa2v_collresp2.c not linked"; return -1; }
    if (v != 0 && v != 1) { *why = "values 0/1 only (2 = verify is a whole-run setting)"; return -1; }
    if (sa2v_coll_resp2 & 2) { *why = "base coll_resp2=2 (verify) is not live-switchable"; return -1; }
    if (dry) return 0;
    sa2v_coll_resp2 = v;
    return 0;
}
static int abl_coll_rskip(void *ctx, int v, int dry, const char **why) {   /* 0/1: hunt-obj response far-miss filter (sa2v_collresp.c);
    stateless (decided per call on live values), so any switch point is safe */
    (void)ctx; extern int sa2v_coll_rskip __attribute__((weak));
    if (!&sa2v_coll_rskip) { *why = "coll_rskip not linked"; return -1; }
    if (v != 0 && v != 1) { *why = "values 0/1 only (2 = verify is a whole-run setting)"; return -1; }
    if (sa2v_coll_rskip == 2) { *why = "base coll_rskip=2 (verify) is not live-switchable"; return -1; }
    if (dry) return 0;
    sa2v_coll_rskip = v;
    return 0;
}
static int abl_golem_coll(void *ctx, int v, int dry, const char **why) {   /* 0/1: the dynamic-collision rebuild natives
    (sa2v_golemcoll.c); exact and stateless (no cache, no counters the game reads), so any switch point between two calls
    of 0x48B9F0 is safe (frame boundary) */
    (void)ctx; extern int sa2v_golem_coll __attribute__((weak));
    if (!&sa2v_golem_coll) { *why = "sa2v_golemcoll.c not linked"; return -1; }
    if (v != 0 && v != 1) { *why = "values 0/1 only (2 = verify is a whole-run setting)"; return -1; }
    if (sa2v_golem_coll & 2) { *why = "base golem_coll=2 (verify) is not live-switchable"; return -1; }
    if (dry) return 0;
    sa2v_golem_coll = v;
    return 0;
}
static int abl_fastnat(void *ctx, int v, int dry, const char **why) {   /* 0/1: 0x48C290's float pre-test scan (sa2v_fastnat.h);
    exact and stateless (no cache, no counters the game reads), so any switch point between two calls is safe (frame boundary) */
    (void)ctx; extern int sa2v_fastnat __attribute__((weak));
    if (!&sa2v_fastnat) { *why = "sa2v_fastnat.h not linked"; return -1; }
    if (v != 0 && v != 1) { *why = "values 0/1 only (2 = verify is a whole-run setting)"; return -1; }
    if (sa2v_fastnat & 2) { *why = "base fastnat=2 (verify) is not live-switchable"; return -1; }
    if (dry) return 0;
    sa2v_fastnat = v;
    return 0;
}
static int abl_mesh_pf(void *ctx, int v, int dry, const char **why) {   /* 0/1/5 (and 3/7 with counters): the land-mesh walk prefetch
    (sa2v_meshpf.h). Prefetch only: no game state, so any switch point between two calls is safe; the chain record is only a hint */
    (void)ctx; extern int sa2v_mesh_pf __attribute__((weak));
    if (!&sa2v_mesh_pf) { *why = "sa2v_meshpf.h not linked"; return -1; }
    if (v < 0 || v > 7) { *why = "values 0..7 (bits: 1 on, 2 counters, 4 chain record)"; return -1; }
    if (dry) return 0;
    sa2v_mesh_pf = v;
    return 0;
}
static int abl_sensor_cache(void *ctx, int v, int dry, const char **why) {   /* 0/1/2: the polygon-pool mirror of the 0x48C290 scan
    (sa2v_sensorc.h). Exact either way and the writer hooks always mark it dirty, so any switch point between two scans is safe */
    (void)ctx; extern int sa2v_sensor_cache __attribute__((weak));
    if (!&sa2v_sensor_cache) { *why = "sa2v_sensorc.h not linked"; return -1; }
    if (v < 0 || v > 2) { *why = "values 0 off, 1 on, 2 verify"; return -1; }
    if (dry) return 0;
    sa2v_sensor_cache = v;
    return 0;
}
static int abl_mesh_pf_d(void *ctx, int v, int dry, const char **why) {   /* 1..16: records the mesh prefetch runs ahead */
    (void)ctx; extern int sa2v_mesh_pf_d __attribute__((weak));
    if (!&sa2v_mesh_pf_d) { *why = "sa2v_meshpf.h not linked"; return -1; }
    if (v < 1 || v > 16) { *why = "values 1..16"; return -1; }
    if (dry) return 0;
    sa2v_mesh_pf_d = v;
    return 0;
}
static int abl_chunk_fuse(void *ctx, int v, int dry, const char **why) {   /* 0/1 live; 2 (verify) is a whole-run setting */
    (void)ctx; extern int sa2v_chunk_fuse __attribute__((weak));
    if (!&sa2v_chunk_fuse) { *why = "sa2v_chunkfuse.c not linked"; return -1; }
    if (v != 0 && v != 1 && v != 3 && v != 5) { *why = "values 0/1/3/5 only (2, 4, 6 = verify are whole-run settings)"; return -1; }
    if (sa2v_chunk_fuse == 2 || sa2v_chunk_fuse == 4 || sa2v_chunk_fuse == 6) { *why = "base chunk_fuse=2/4 (verify) is not live-switchable"; return -1; }
    if (dry) return 0;
    sa2v_chunk_fuse = v;
    return 0;
}
static int abl_chunk_strip(void *ctx, int v, int dry, const char **why) {   /* 0/1 live; 2 (verify) is a whole-run setting */
    (void)ctx; extern int sa2v_chunk_strip __attribute__((weak));
    if (!&sa2v_chunk_strip) { *why = "not linked"; return -1; }
    if (v != 0 && v != 1) { *why = "values 0/1 only (2 = verify is a whole-run setting)"; return -1; }
    if (sa2v_chunk_strip == 2) { *why = "base chunk_strip=2 (verify) is not live-switchable"; return -1; }
    if (dry) return 0;
    sa2v_chunk_strip = v;
    return 0;
}
static int abl_strip_env(void *ctx, int v, int dry, const char **why) {   /* 0/1 live (per call; no state between calls); 2 (verify) is a whole-run setting */
    (void)ctx; extern int sa2v_strip_env __attribute__((weak));
    if (!&sa2v_strip_env) { *why = "not linked"; return -1; }
    if (v != 0 && v != 1) { *why = "values 0/1 only (2 = verify is a whole-run setting)"; return -1; }
    if (sa2v_strip_env == 2) { *why = "base strip_env=2 (verify) is not live-switchable"; return -1; }
    if (dry) return 0;
    sa2v_strip_env = v;
    return 0;
}
static int abl_wpf(void *ctx, int v, int dry, const char **why) {   /* 0..15 live: read at each strip loop / weighted call; a prefetch changes no state */
    (void)ctx; extern int sa2v_wpf __attribute__((weak));
    if (!&sa2v_wpf) { *why = "not linked"; return -1; }
    if (v < 0 || v > 31) { *why = "values 0..31 only"; return -1; }
    if (dry) return 0;
    sa2v_wpf = v;
    return 0;
}
static int abl_cpk_nocopy(void *ctx, int v, int dry, const char **why) {   /* 0/1/2 live: read at each cache insert only (an entry keeps the form it was made in) */
    (void)ctx; extern int sa2v_cpk_nocopy __attribute__((weak));
    if (!&sa2v_cpk_nocopy) { *why = "not linked"; return -1; }
    if (v < 0 || v > 2) { *why = "values 0/1/2 only"; return -1; }
    if (dry) return 0;
    sa2v_cpk_nocopy = v;
    return 0;
}
static int abl_cpk_slot(void *ctx, int v, int dry, const char **why) {   /* 0/1 live (a frame boundary: no pending compact draw; the shared topology cache keeps its entries) */
    (void)ctx; extern int sa2v_cpk_slot __attribute__((weak));
    if (!&sa2v_cpk_slot) { *why = "not linked"; return -1; }
    if (v != 0 && v != 1) { *why = "values 0/1 only (2 = verify is a whole-run setting)"; return -1; }
    if (sa2v_cpk_slot == 2) { *why = "base cpk_slot=2 (verify) is not live-switchable"; return -1; }
    if (dry) return 0;
    sa2v_cpk_slot = v;
    return 0;
}
static int abl_shadow_nat(void *ctx, int v, int dry, const char **why) {   /* 0..31 live (each bit selects natives per call; no state between calls); bit 32 (verify) only from run.cfg */
    (void)ctx; extern int sa2v_shadow_nat __attribute__((weak));
    if (!&sa2v_shadow_nat) { *why = "not linked"; return -1; }
    if (v < 0 || v > 31) { *why = "values 0..31 only (bit 32 = verify is a whole-run setting)"; return -1; }
    if (dry) return 0;
    sa2v_shadow_nat = v;
    return 0;
}
static int abl_chunk_merge(void *ctx, int v, int dry, const char **why) {   /* 0/1 live (between passes; a pending draw is always flushed at the end of its pass); 2 (verify) is a whole-run setting */
    (void)ctx; extern int sa2v_chunk_merge __attribute__((weak));
    if (!&sa2v_chunk_merge) { *why = "not linked"; return -1; }
    if (v != 0 && v != 1) { *why = "values 0/1 only (2 = verify is a whole-run setting)"; return -1; }
    if (sa2v_chunk_merge == 2) { *why = "base chunk_merge=2 (verify) is not live-switchable"; return -1; }
    if (dry) return 0;
    sa2v_chunk_merge = v;
    return 0;
}
static int abl_vtx_big(void *ctx, int v, int dry, const char **why) {   /* 0/1 live: read per oversized op on the main thread; 0 releases the extra ring segment at the next 0x42D500 call */
    (void)ctx; extern int sa2v_vtx_big __attribute__((weak));
    if (!&sa2v_vtx_big) { *why = "sa2v_vtxjob.c not linked"; return -1; }
    if (v != 0 && v != 1) { *why = "0 or 1 only"; return -1; }
    if (dry) return 0;
    sa2v_vtx_big = v;
    return 0;
}
static int abl_vtx_steal(void *ctx, int v, int dry, const char **why) {   /* 0/1 live; 2 (verify) is a whole-run setting */
    (void)ctx; extern int sa2v_vtx_steal __attribute__((weak));
    if (!&sa2v_vtx_steal) { *why = "sa2v_vtxjob.c not linked"; return -1; }
    if (v != 0 && v != 1 && v != 3) { *why = "0, 1 or 3 only (2 = verify is a whole-run setting)"; return -1; }
    if (sa2v_vtx_steal == 2) { *why = "base vtx_steal=2 (verify) is not live-switchable"; return -1; }
    if (dry) return 0;
    sa2v_vtx_steal = v;
    return 0;
}
static int abl_mask_border(void *ctx, int v, int dry, const char **why) {   /* live 0/1/2: read at each render-target scene end / start */
    (void)ctx; extern int sa2v_gfx_mask_border;
    if (v < 0 || v > 2) { *why = "0, 1 or 2 only"; return -1; }
    if (dry) return 0;
    sa2v_gfx_mask_border = v;
    return 0;
}
static int abl_vtx_garden_inline(void *ctx, int v, int dry, const char **why) {   /* live 0/1/2: read between 0x42D500 calls on the main thread */
    (void)ctx; extern int sa2v_vtx_garden_inline __attribute__((weak));
    if (!&sa2v_vtx_garden_inline) { *why = "sa2v_vtxjob.c not linked"; return -1; }
    if (v < 0 || v > 2) { *why = "values 0/1/2 only"; return -1; }
    if (dry) return 0;
    sa2v_vtx_garden_inline = v;
    return 0;
}
static int abl_cpk_cache(void *ctx, int v, int dry, const char **why) {   /* 0/1 live (at a frame boundary, main thread); 2 (verify) is a whole-run setting */
    (void)ctx; extern int sa2v_cpk_cache;
    if (v != 0 && v != 1) { *why = "values 0/1 only (2 = verify is a whole-run setting)"; return -1; }
    if (sa2v_cpk_cache == 2) { *why = "base cpk_cache=2 (verify) is not live-switchable"; return -1; }
    if (dry) return 0;
    cpk_cache_set(v);
    return 0;
}
static int abl_cpk_idx(void *ctx, int v, int dry, const char **why) {   /* ce60-mhfr: 0/1 live (the index is kept up to date under 0 too); 2 / 3 are whole-run settings; ce60-frmh: 4 (1 + insert memo) live too */
    (void)ctx; extern int sa2v_cpk_idx;
    if (v != 0 && v != 1 && v != 4) { *why = "values 0/1/4 only"; return -1; }
    if (!dry) sa2v_cpk_idx = v;
    return 0;
}
static int abl_mbk_ceil(void *ctx, int v, int dry, const char **why) {   /* TEST ONLY ce60-mbake ceiling probe: caller mask 0..31 live (no state) */
    (void)ctx; extern int sa2v_mbk_ceil;
    if (v < 0 || v > 31) { *why = "mask 0..31 only"; return -1; }
    if (!dry) sa2v_mbk_ceil = v;
    return 0;
}
static int abl_gcuv_fast(void *ctx, int v, int dry, const char **why) {   /* ce60-cecpu: 0/1 live (no state) */
    (void)ctx; extern int sa2v_gcuv_fast;
    if (v != 0 && v != 1) { *why = "values 0/1 only"; return -1; }
    if (!dry) sa2v_gcuv_fast = v;
    return 0;
}
static int abl_elight_nat(void *ctx, int v, int dry, const char **why) {   /* ce60-mech: 0/1 live (no state) */
    (void)ctx; extern int sa2v_elight_nat;
    if (v != 0 && v != 1) { *why = "values 0/1 only"; return -1; }
    if (!dry) sa2v_elight_nat = v;
    return 0;
}
static int abl_elight_run(void *ctx, int v, int dry, const char **why) { (void)ctx; extern int sa2v_elight_run __attribute__((weak)); if (!&sa2v_elight_run) { *why = "not linked"; return -1; } if (v != 0 && v != 1) { *why = "values 0/1 only"; return -1; } if (!dry) sa2v_elight_run = v; return 0; }   /* ce60-skelwalk: 0/1 live (per-call state only, reset at every 0x510A00 call) */
static int abl_small_nat(void *ctx, int v, int dry, const char **why) { (void)ctx; extern int sa2v_small_nat __attribute__((weak)); if (!&sa2v_small_nat) { *why = "not linked"; return -1; } if (v < 0 || v > 3) { *why = "values 0..3 only"; return -1; } if (!dry) sa2v_small_nat = v; return 0; }   /* ce60-skelwalk: 0..3 live (stateless natives) */
static int abl_uvs_fast(void *ctx, int v, int dry, const char **why) {   /* ce60-mhfr: 0/1 live (no state) */
    (void)ctx; extern int sa2v_uvs_fast;
    if (v != 0 && v != 1) { *why = "values 0/1 only"; return -1; }
    if (!dry) sa2v_uvs_fast = v;
    return 0;
}
static int abl_cpk_fast(void *ctx, int v, int dry, const char **why) {   /* 0/1 live; 2 (verify) is a whole-run setting */
    (void)ctx; extern int sa2v_cpk_fast;
    if (v != 0 && v != 1) { *why = "values 0/1 only (2 = verify is a whole-run setting)"; return -1; }
    if (sa2v_cpk_fast == 2) { *why = "base cpk_fast=2 (verify) is not live-switchable"; return -1; }
    if (dry) return 0;
    sa2v_cpk_fast = v;
    return 0;
}
static int abl_chao_smerge(void *ctx, int v, int dry, const char **why) {   /* 0/1/3 live (the drawers read the key per pass); 2 = verify is a whole-run setting */
    (void)ctx; extern int sa2v_chao_smerge __attribute__((weak));
    if (!&sa2v_chao_smerge) { *why = "sa2v_chaomesh.c not linked"; return -1; }
    if (v != 0 && v != 1 && v != 3) { *why = "values 0/1/3 only (2 = verify is a whole-run setting)"; return -1; }
    if (sa2v_chao_smerge == 2) { *why = "base chao_smerge=2 (verify) is not live-switchable"; return -1; }
    if (dry) return 0;
    sa2v_chao_smerge = v;
    return 0;
}
static int abl_chao_dw(void *ctx, int v, int dry, const char **why) {   /* 0/1 live between frames; 2 = verify is a whole-run setting */
    (void)ctx; extern int sa2v_chao_dw __attribute__((weak));
    if (!&sa2v_chao_dw) { *why = "sa2v_chaodw.c not linked"; return -1; }
    if (v != 0 && v != 1) { *why = "values 0/1 only (2 = verify is a whole-run setting)"; return -1; }
    if (sa2v_chao_dw == 2) { *why = "base chao_dw=2 (verify) is not live-switchable"; return -1; }
    if (dry) return 0;
    sa2v_chao_dw = v;
    return 0;
}
static int abl_strip_fuse(void *ctx, int v, int dry, const char **why) {   /* 0/1 live; 2 (verify) is a whole-run setting */
    (void)ctx; extern int sa2v_strip_fuse;
    if (v != 0 && v != 1) { *why = "values 0/1 only (2 = verify is a whole-run setting)"; return -1; }
    if (sa2v_strip_fuse == 2) { *why = "base strip_fuse=2 (verify) is not live-switchable"; return -1; }
    if (dry) return 0;
    sa2v_strip_fuse = v;
    return 0;
}
static int abl_mm_fast(void *ctx, int v, int dry, const char **why) {   /* 0/1 live; 2 (verify) is a whole-run setting */
    (void)ctx; extern int sa2v_mm_fast;
    if (v != 0 && v != 1) { *why = "values 0/1 only (2 = verify is a whole-run setting)"; return -1; }
    if (sa2v_mm_fast == 2) { *why = "base mm_fast=2 (verify) is not live-switchable"; return -1; }
    if (dry) return 0;
    sa2v_mm_fast = v;
    return 0;
}
static int abl_strip_inl(void *ctx, int v, int dry, const char **why) {   /* 0/1 live; 2 (verify) is a whole-run setting; switching between two strips is safe (same results) */
    (void)ctx; extern int sa2v_strip_inl;
    if (v != 0 && v != 1) { *why = "values 0/1 only (2 = verify is a whole-run setting)"; return -1; }
    if (sa2v_strip_inl == 2) { *why = "base strip_inl=2 (verify) is not live-switchable"; return -1; }
    if (dry) return 0;
    sa2v_strip_inl = v;
    return 0;
}
static int abl_wq(void *ctx, int v, int dry, const char **why) {   /* 0..31 (bits: 1 lean ClipObject, 2 lean CheckDistance, 4 SET mirror scan, 16 verify): every path gives the guest's results;
    stateless per call (ClipObject / CheckDistance), the SET mirror is rebuilt after the switch (sa2v_setidx_reset). Switch point: a frame boundary. */
    (void)ctx; extern int sa2v_wq __attribute__((weak)); extern void sa2v_setidx_reset(void) __attribute__((weak));
    if (!&sa2v_wq) { *why = "sa2v_wq.c not linked"; return -1; }
    if (v < 0 || v > 31) { *why = "values 0..31 only (1 clip, 2 dist, 4 set mirror, 16 verify)"; return -1; }
    if (dry) return 0;
    if (&sa2v_setidx_reset) sa2v_setidx_reset();
    sa2v_wq = v;
    return 0;
}
static int abl_x87w(void *ctx, int v, int dry, const char **why) {   /* x87-twins mask (sa2v_x87w.h): each native call reads the key once and runs a whole twin or exact body: any switch point is safe */
    (void)ctx; extern int sa2v_x87w;
    if (v < 0 || v > 0x1FF) { *why = "values 0..0x1FF only (bits 1, 2, 4 = twins, 0x100 = verify)"; return -1; }
    if (dry) return 0;
    sa2v_x87w = v;
    return 0;
}
static int abl_fastr24(void *ctx, int v, int dry, const char **why) {   /* 0/1 (or a group mask, bit 0x10000 = per-call flag check): the lean PC24 rounding of the hot natives (sa2v_lean.h).
    Each native call reads the key once and runs a complete exact or lean body, so any switch point is safe (frame boundary) */
    (void)ctx; extern int sa2v_fastr24;
    if (v < 0 || v > 0x113FF) { *why = "values 0..0x113FF only (bit 0 = all groups, bits 1..10 single groups, 0x10000 = per-call flag check)"; return -1; }
    if (dry) return 0;
    sa2v_fastr24 = v;
    return 0;
}
static int abl_set_nat(void *ctx, int v, int dry, const char **why) {   /* 1/3: the SET loader sweep without (1) or with (3) the spatial
    index of sa2v_setnat.c (obj-cpu). Both give identical results; the index is rebuilt after the switch (sa2v_setidx_reset), and
    SET loads reset it anyway. Switch point: the frame boundary on the main thread, between two sweeps. */
    (void)ctx; extern int sa2v_set_nat __attribute__((weak)); extern void sa2v_setidx_reset(void) __attribute__((weak));
    if (!&sa2v_set_nat || !&sa2v_setidx_reset) { *why = "sa2v_setnat.c not linked"; return -1; }
    if (v != 1 && v != 3) { *why = "values 1/3 only"; return -1; }
    if (!(sa2v_set_nat & 1)) { *why = "base set_nat=0 (translated loader) is not live-switchable"; return -1; }
    if (dry) return 0;
    sa2v_setidx_reset();
    sa2v_set_nat = v;
    return 0;
}
static int abl_cam_nat(void *ctx, int v, int dry, const char **why) {   /* 7/15: the camera area loops' certain-miss skips (sa2v_camnat.c)
    without (7) or with (15) the single-precision first stage (bit 8). Both skip exactly the same tests; stateless, any frame boundary is safe. */
    (void)ctx; extern int sa2v_cam_nat __attribute__((weak));
    if (!&sa2v_cam_nat) { *why = "sa2v_camnat.c not linked"; return -1; }
    if (v != 7 && v != 15) { *why = "values 7/15 only"; return -1; }
    if ((sa2v_cam_nat & 7) != 7) { *why = "base cam_nat is not 7 or 15"; return -1; }
    if (dry) return 0;
    sa2v_cam_nat = v;
    return 0;
}
static int abl_qw1(void *ctx, int v, int dry, const char **why) {   /* qw1 (sa2v_qw1.c): the natives' bit mask (not verify: a whole-run setting); exact and stateless per entry, so any switch point between two calls is safe */
    (void)ctx; extern int sa2v_qw1 __attribute__((weak));
    if (!&sa2v_qw1) { *why = "sa2v_qw1.c not linked"; return -1; }
    if ((unsigned)v & 0x80000000u) { *why = "verify (0x80000000) is a whole-run setting"; return -1; }
    if ((unsigned)sa2v_qw1 & 0x80000000u) { *why = "base qw1 has the verify bit: not live-switchable"; return -1; }
    if (dry) return 0;
    sa2v_qw1 = v;
    return 0;
}
static int abl_qw2(void *ctx, int v, int dry, const char **why) {   /* qw2 (sa2v_qw2.c): the natives' bit mask (not verify: a whole-run setting); exact and stateless per entry, so any switch point between two calls is safe */
    (void)ctx; extern int sa2v_qw2 __attribute__((weak));
    if (!&sa2v_qw2) { *why = "sa2v_qw2.c not linked"; return -1; }
    if ((unsigned)v & 0x80000000u) { *why = "verify (0x80000000) is a whole-run setting"; return -1; }
    if ((unsigned)sa2v_qw2 & 0x80000000u) { *why = "base qw2 has the verify bit: not live-switchable"; return -1; }
    if (dry) return 0;
    sa2v_qw2 = v;
    return 0;
}
static int abl_qw3(void *ctx, int v, int dry, const char **why) {   /* qw3 (sa2v_qw3.c): the natives' bit mask (not verify: a whole-run setting); exact and stateless per entry, so any switch point between two calls is safe */
    (void)ctx; extern int sa2v_qw3 __attribute__((weak));
    if (!&sa2v_qw3) { *why = "sa2v_qw3.c not linked"; return -1; }
    if ((unsigned)v & 0x80000000u) { *why = "verify (0x80000000) is a whole-run setting"; return -1; }
    if ((unsigned)sa2v_qw3 & 0x80000000u) { *why = "base qw3 has the verify bit: not live-switchable"; return -1; }
    if (dry) return 0;
    sa2v_qw3 = v;
    return 0;
}
static int abl_hunt(void *ctx, int v, int dry, const char **why) {   /* 0/1: the hunter sensor-chain natives (sa2v_hunt.c);
    exact and stateless (no cache, no counters the game reads), so any switch point between two hunter ticks is safe (frame boundary) */
    (void)ctx; extern int sa2v_hunt __attribute__((weak));
    if (!&sa2v_hunt) { *why = "sa2v_hunt.c not linked"; return -1; }
    if (v != 0 && v != 1) { *why = "values 0/1 only (2 = verify is a whole-run setting)"; return -1; }
    if (sa2v_hunt & 2) { *why = "base hunt=2 (verify) is not live-switchable"; return -1; }
    if (dry) return 0;
    sa2v_hunt = v;
    return 0;
}
static int abl_obj_nat(void *ctx, int v, int dry, const char **why) {   /* 0..7: the object-pass leaf natives (sa2v_objnat.c; bit 1 0x780310,
    2 0x4EEF90, 4 0x47CD60 = the land-table sphere list the hunting stages call ~0.4 ms/tick in translated form); exact and stateless
    (each call reads the key once, a complete native or translated body runs), so any switch point is safe (hunt-stage lever, 2026-11-12) */
    (void)ctx; extern int sa2v_obj_nat __attribute__((weak));
    if (!&sa2v_obj_nat) { *why = "sa2v_objnat.c not linked"; return -1; }
    if (v < 0 || v > 15) { *why = "values 0..15 only (bits 1 0x780310, 2 0x4EEF90, 4 0x47CD60, 8 = verify 0x47CD60 with bit 4)"; return -1; }
    if (dry) return 0;
    sa2v_obj_nat = v;
    return 0;
}
static int abl_dc_nat(void *ctx, int v, int dry, const char **why) {   /* 0..63: the Death Chamber camera-chain natives (sa2v_dcnat.c; bits 1 0x781860, 2 0x784BC0, 4 0x4EF890, 8 0x4EDC60, 16 0x4EEA90, 32 = verify);
    exact and stateless (each call reads the key once, a complete native or translated body runs), so any switch point is safe */
    (void)ctx; extern int sa2v_dc_nat __attribute__((weak));
    if (!&sa2v_dc_nat) { *why = "sa2v_dcnat.c not linked"; return -1; }
    if (v < 0 || v > 63) { *why = "values 0..63 only (bits 1 0x781860, 2 0x784BC0, 4 0x4EF890, 8 0x4EDC60, 16 0x4EEA90, 32 = verify)"; return -1; }
    if (dry) return 0;
    sa2v_dc_nat = v;
    return 0;
}
static int abl_mtx_direct(void *ctx, int v, int dry, const char **why) {   /* 0..7 live (stateless: each call site reads the key once); +8 verify is a whole-run setting */
    (void)ctx; extern int sa2v_mtx_direct __attribute__((weak));
    if (!&sa2v_mtx_direct) { *why = "not linked"; return -1; }
    if (v < 0 || v > 7) { *why = "values 0..7 only (bit 8 = verify is run.cfg only)"; return -1; }
    if (dry) return 0;
    sa2v_mtx_direct = v;
    return 0;
}
static int abl_mtx_fuse(void *ctx, int v, int dry, const char **why) {   /* 0 = translated 0x647CA0, 1 = native body with the fused matrix chain, 2 = verify (stateless: each call reads the key once) */
    (void)ctx; extern int sa2v_mtx_fuse __attribute__((weak));
    if (!&sa2v_mtx_fuse) { *why = "sa2v_stagenat.c not linked"; return -1; }
    if (v < 0 || v > 2) { *why = "values 0..2 only"; return -1; }
    if (dry) return 0;
    sa2v_mtx_fuse = v;
    return 0;
}
static int abl_tick_nat(void *ctx, int v, int dry, const char **why) {   /* ov26-tick1 (sa2v_ticknat.c): ctx 0 = tick_nat 0..7 (bit 1 ring_step 0x6C0F80,
    bit 2 fish step 0x63F450, bit 4 verify), 1 = ring_nat 0..2, 2 = fish_nat 0..2 (2 = verify). Each call reads its key once and runs a complete native or translated body: any switch point is safe */
    extern int sa2v_ring_nat __attribute__((weak)), sa2v_fish_nat __attribute__((weak));
    const int k = (int)(intptr_t)ctx;
    if (!&sa2v_ring_nat) { *why = "sa2v_ticknat.c not linked"; return -1; }
    extern int sa2v_acl_nat __attribute__((weak));
    if (k == 3) { if (!&sa2v_acl_nat || v < 0 || v > 2) { *why = "acl_nat 0 translated, 1 native, 2 verify"; return -1; } if (!dry) sa2v_acl_nat = v; return 0; }
    extern int sa2v_am_nat __attribute__((weak)), sa2v_ce_nat __attribute__((weak));
    extern int sa2v_dl_nat __attribute__((weak));
    extern int sa2v_wj_nat __attribute__((weak));
    if (k >= 4 && k <= 7) { if (v < 0 || v > 127) { *why = "0..127"; return -1; } if (!dry) { if (k == 4) sa2v_am_nat = v; else if (k == 5) sa2v_ce_nat = v; else if (k == 6) sa2v_dl_nat = v; else sa2v_wj_nat = v; } return 0; }
    if (v < 0 || v > (k ? 2 : 255)) { *why = k ? "0 translated, 1 native, 2 verify" : "0..255 (1 ring, 2 fish, 4 verify, 8 acl, 16 am, 32 ce, 64 dl, 128 wj)"; return -1; }
    if (dry) return 0;
    if (k == 0) { extern void sa2v_tick_nat_apply(int); sa2v_tick_nat_apply(v); } else if (k == 1) sa2v_ring_nat = v; else sa2v_fish_nat = v;
    return 0;
}
static int abl_stage_nat(void *ctx, int v, int dry, const char **why) {   /* 0..4095: the hunting-stage object natives (sa2v_stagenat.c; bit 1
    0x4D55A0 the Aquatic Mine vertex-list bounding box, 2 0x4E69B0 the Dry Lagoon swarm child update, 4 0x7962B0 its vector -> angles, 16 0x647790
    the Dry Lagoon object-near-player test, 32 0x46C730 the Aquatic Mine player-in-range test, 64 0x6368B0 Security Hall object matrix, 128 0x82F6E0
    the CRI object update (copy + vtable calls; verify = copy check only), 8 = verify; 247 = all, 255 = all + verify;
    256 = the Ninja matrix leaves inside these bodies as direct calls (leaf-direct, sa2v_leafdirect.h), 512 = the Dry Lagoon display roots 0x647CA0 / 0x6475A0 /
    0x640730 (no verify: they draw); 1015 = 247 + 256 + 512);
    exact and stateless (each call reads the key once, a complete native or translated body runs), so any switch point is safe (FPS hunt 2026-11-14) */
    (void)ctx; extern int sa2v_stage_nat __attribute__((weak));
    if (!&sa2v_stage_nat) { *why = "sa2v_stagenat.c not linked"; return -1; }
    if (v < 0 || v > 4095) { *why = "values 0..4095 only (bits 1 0x4D55A0, 2 0x4E69B0, 4 0x7962B0, 16 0x647790, 32 0x46C730, 64 0x6368B0, 128 0x82F6E0, 8 = verify, 256 direct matrix leaves, 512 0x647CA0 + 0x6475A0 + 0x640730, 1024 0x41FDE0, 2048 0x4911E0 leaves)"; return -1; }
    if (dry) return 0;
    sa2v_stage_nat = v;
    return 0;
}
static int abl_perdraw(void *ctx, int v, int dry, const char **why) {   /* 0/1: the natives' device-wrapper calls without the
    dispatcher hop (sa2v_perdraw.c); exact and stateless (the same function runs either way), so any switch point is safe */
    (void)ctx; extern int sa2v_perdraw __attribute__((weak));
    if (!&sa2v_perdraw) { *why = "sa2v_perdraw.c not linked"; return -1; }
    if (v != 0 && v != 1) { *why = "values 0/1 only (2 = verify is a whole-run setting)"; return -1; }
    if (sa2v_perdraw & 2) { *why = "base perdraw=2 (verify) is not live-switchable"; return -1; }
    if (dry) return 0;
    sa2v_perdraw = v;
    return 0;
}
static int abl_hunt2(void *ctx, int v, int dry, const char **why) {   /* 0/1: the hunter main natives (sa2v_hunt2.c);
    exact and stateless (no cache, no counters the game reads), so any switch point between two hunter ticks is safe (frame boundary) */
    (void)ctx; extern int sa2v_hunt2 __attribute__((weak));
    if (!&sa2v_hunt2) { *why = "sa2v_hunt2.c not linked"; return -1; }
    if (v != 0 && v != 1) { *why = "values 0/1 only (2 = verify is a whole-run setting)"; return -1; }
    if (sa2v_hunt2 & 2) { *why = "base hunt2=2 (verify) is not live-switchable"; return -1; }
    if (dry) return 0;
    sa2v_hunt2 = v;
    return 0;
}
static int abl_r24x(void *ctx, int v, int dry, const char **why) {   /* 0/1/3: fast exact / lean PC24 rounding in the x86c natives
    (runtime/native/sa2v_r24x.h); exact and stateless (the fast path keeps no state across bodies, no counters the game reads),
    so any frame boundary is a safe switch point */
    (void)ctx; extern int sa2v_r24x __attribute__((weak));
    if (!&sa2v_r24x) { *why = "sa2v_r24x.h not linked"; return -1; }
    if (v != 0 && v != 1 && v != 3) { *why = "values 0/1/3 only (2 = verify is a whole-run setting)"; return -1; }
    if (sa2v_r24x == 2) { *why = "base r24x=2 (verify) is not live-switchable"; return -1; }
    if (dry) return 0;
    sa2v_r24x = v;
    return 0;
}
static int abl_wj_fly(void *ctx, int v, int dry, const char **why) {   /* 0/1: the White Jungle firefly update native
    (sa2v_wjfly.c); exact and stateless (no cache, no counters the game reads), so any switch point between two calls of
    0x630550 is safe (frame boundary) */
    (void)ctx; extern int sa2v_wj_fly __attribute__((weak));
    if (!&sa2v_wj_fly) { *why = "sa2v_wjfly.c not linked"; return -1; }
    if (v != 0 && v != 1) { *why = "values 0/1 only (2 = verify is a whole-run setting)"; return -1; }
    if (sa2v_wj_fly & 2) { *why = "base wj_fly=2 (verify) is not live-switchable"; return -1; }
    if (dry) return 0;
    sa2v_wj_fly = v;
    return 0;
}
static int abl_gf_fly(void *ctx, int v, int dry, const char **why) {   /* 0/1: the Green Forest particle-cloud update native
    (sa2v_gffly.c); exact and stateless (no cache, no counters the game reads), so any switch point between two calls of
    0x5EE270 is safe (frame boundary) */
    (void)ctx; extern int sa2v_gf_fly __attribute__((weak));
    if (!&sa2v_gf_fly) { *why = "sa2v_gffly.c not linked"; return -1; }
    if (v != 0 && v != 1) { *why = "values 0/1 only (2 = verify is a whole-run setting)"; return -1; }
    if (sa2v_gf_fly & 2) { *why = "base gf_fly=2 (verify) is not live-switchable"; return -1; }
    if (dry) return 0;
    sa2v_gf_fly = v;
    return 0;
}
static int abl_skel_pf(void *ctx, int v, int dry, const char **why) {   /* 0..3: prefetch hints of the native tree walk (sa2v_skelnat.c); no value changes, any switch point is safe */
    (void)ctx; extern int sa2v_skel_pf __attribute__((weak));
    if (!&sa2v_skel_pf) { *why = "sa2v_skelnat.c not linked"; return -1; }
    if (v < 0 || v > 3) { *why = "values 0..3 only"; return -1; }
    if (!dry) sa2v_skel_pf = v;
    return 0;
}
static int abl_fly_fast(void *ctx, int v, int dry, const char **why) {   /* 0..3: the single-precision point loops of the fly natives
    (sa2v_flyfast.h, bit 1 WJ, bit 2 GF); exact and stateless (the counters are diagnostics), any switch point between two calls is safe */
    (void)ctx; extern int sa2v_wj_flyfast __attribute__((weak)), sa2v_gf_flyfast __attribute__((weak));
    if (!&sa2v_wj_flyfast && !&sa2v_gf_flyfast) { *why = "sa2v_wjfly.c / sa2v_gffly.c not linked"; return -1; }
    if (v < 0 || v > 3) { *why = "values 0..3 only"; return -1; }
    if (dry) return 0;
    if (&sa2v_wj_flyfast) sa2v_wj_flyfast = v & 1;
    if (&sa2v_gf_flyfast) sa2v_gf_flyfast = (v >> 1) & 1;
    return 0;
}
static int abl_lst_sel(void *ctx, int v, int dry, const char **why) {   /* 0/1: lean shader-select chain (sa2v_objdraw.c); nothing kept between calls */
    (void)ctx; extern int sa2v_lst_sel __attribute__((weak)); static int base = -1;
    if (!&sa2v_lst_sel) { *why = "sa2v_objdraw.c not linked"; return -1; }
    if (base < 0) base = sa2v_lst_sel;
    if (v != 0 && v != 1) { *why = "lst_sel takes 0 or 1"; return -1; }
    if (base == 2) { *why = "base lst_sel=2 (verify) is not live-switchable"; return -1; }
    if (dry) return 0;
    sa2v_lst_sel = v;
    return 0;
}
static int abl_ln3_fc(void *ctx, int v, int dry, const char **why) {   /* 0/1: land_nat3 in-place constant compare (stateless) */
    (void)ctx; extern int sa2v_ln3_fc; static int base = -1;
    if (base < 0) base = sa2v_ln3_fc;
    if (v != 0 && v != 1) { *why = "ln3_fc takes 0 or 1"; return -1; }
    if (base == 2) { *why = "base ln3_fc=2 (check) is not live-switchable"; return -1; }
    if (dry) return 0;
    sa2v_ln3_fc = v;
    return 0;
}
static int abl_lst_dev(void *ctx, int v, int dry, const char **why) {   /* 0/1: the lean chain's shader set direct (stateless; acts only while lst_sel=1) */
    (void)ctx; extern int sa2v_lst_dev __attribute__((weak)); static int base = -1;
    if (!&sa2v_lst_dev) { *why = "sa2v_objdraw.c not linked"; return -1; }
    if (base < 0) base = sa2v_lst_dev;
    if (v != 0 && v != 1) { *why = "lst_dev takes 0 or 1"; return -1; }
    if (base == 2) { *why = "base lst_dev=2 (check) is not live-switchable"; return -1; }
    if (dry) return 0;
    sa2v_lst_dev = v;
    return 0;
}
static int abl_lst_fa(void *ctx, int v, int dry, const char **why) {   /* 0/1: the lean 0x41FA60 (stateless: nothing kept between calls) */
    (void)ctx; extern int sa2v_lst_fa; static int base = -1;
    if (base < 0) base = sa2v_lst_fa;
    if (v != 0 && v != 1) { *why = "lst_fa takes 0 or 1"; return -1; }
    if (base == 2) { *why = "base lst_fa=2 (verify) is not live-switchable"; return -1; }
    if (dry) return 0;
    sa2v_lst_fa = v;
    return 0;
}
static int abl_lst2(void *ctx, int v, int dry, const char **why) {   /* 0/1: lst_dev + lst_fa together (native-lst second slice; lst_sel / ln3_fc stay as the cfg set them) */
    extern int sa2v_lst_fa; extern int sa2v_lst_dev __attribute__((weak));
    (void)ctx; if (v != 0 && v != 1) { *why = "lst2 takes 0 or 1"; return -1; }
    if (!&sa2v_lst_dev) { *why = "sa2v_objdraw.c not linked"; return -1; }
    if (dry) return 0;
    sa2v_lst_fa = v; sa2v_lst_dev = v;
    return 0;
}
static int abl_lst(void *ctx, int v, int dry, const char **why) {   /* 0/1: lst_sel + ln3_fc together (native-lst) */
    extern int sa2v_ln3_fc; extern int sa2v_lst_sel __attribute__((weak));
    (void)ctx; if (v != 0 && v != 1) { *why = "lst takes 0 or 1"; return -1; }
    if (!&sa2v_lst_sel) { *why = "sa2v_objdraw.c not linked"; return -1; }
    if (dry) return 0;
    sa2v_ln3_fc = v; sa2v_lst_sel = v;
    return 0;
}
static int abl_obj_draw(void *ctx, int v, int dry, const char **why) {   /* 0/1: the shader-select chain natives (sa2v_objdraw.c);
    exact and stateless (no cache of their own, no counters the game reads), so any switch point is safe (frame boundary) */
    (void)ctx; extern int sa2v_obj_draw __attribute__((weak));
    if (!&sa2v_obj_draw) { *why = "sa2v_objdraw.c not linked"; return -1; }
    if (v != 0 && v != 1) { *why = "values 0/1 only (2 = verify is a whole-run setting)"; return -1; }
    if (sa2v_obj_draw & 2) { *why = "base obj_draw=2 (verify) is not live-switchable"; return -1; }
    if (dry) return 0;
    sa2v_obj_draw = v;
    return 0;
}
static int abl_draw_wrap(void *ctx, int v, int dry, const char **why) {   /* 0/1: the per-draw wrapper natives (sa2v_drawwrap.c);
    exact and stateless (no cache of their own, no counters the game reads), so any switch point is safe (frame boundary) */
    (void)ctx; extern int sa2v_draw_wrap __attribute__((weak));
    if (!&sa2v_draw_wrap) { *why = "sa2v_drawwrap.c not linked"; return -1; }
    if (v != 0 && v != 1) { *why = "values 0/1 only (2 = verify is a whole-run setting)"; return -1; }
    if (sa2v_draw_wrap & 2) { *why = "base draw_wrap=2 (verify) is not live-switchable"; return -1; }
    if (dry) return 0;
    sa2v_draw_wrap = v;
    return 0;
}
static int abl_chunk_glue(void *ctx, int v, int dry, const char **why) {   /* 0/1 (5 = natives only, 9 = route only): the chunk
    glue natives + the 0x41F620/0x4241E0 direct route (sa2v_chunkglue.c); exact and stateless (the route's constant skip compares
    with the front end's state at the call), so any switch point is safe (frame boundary) */
    (void)ctx; extern int sa2v_chunk_glue __attribute__((weak));
    if (!&sa2v_chunk_glue) { *why = "sa2v_chunkglue.c not linked"; return -1; }
    if (v != 0 && v != 1 && v != 5 && v != 9) { *why = "values 0/1/5/9 only (2 = verify is a whole-run setting)"; return -1; }
    if (sa2v_chunk_glue & 2) { *why = "base chunk_glue=2 (verify) is not live-switchable"; return -1; }
    if (dry) return 0;
    sa2v_chunk_glue = v;
    return 0;
}
static int abl_dl_obj(void *ctx, int v, int dry, const char **why) {   /* 0/1: deferred 0x424350 uploads (sa2v_dlobj.c); a pending
    upload is resolved by the next flush point whatever the mode, so any switch point is safe (frame boundary) */
    (void)ctx; extern int sa2v_dl_obj __attribute__((weak));
    if (!&sa2v_dl_obj) { *why = "sa2v_dlobj.c not linked"; return -1; }
    if (v != 0 && v != 1) { *why = "values 0/1 only (2 = verify is a whole-run setting)"; return -1; }
    if (sa2v_dl_obj & 2) { *why = "base dl_obj=2 (verify) is not live-switchable"; return -1; }
    if (dry) return 0;
    sa2v_dl_obj = v;
    return 0;
}
static int abl_rq_const(void *ctx, int v, int dry, const char **why) {   /* 0..7 (bits: 1 sites memo, 2 dl_obj matrix cache, 4 verify): the memos are tagged with an epoch that a change bumps, so any switch point is safe */
    (void)ctx; extern void sa2v_nrq_set(int, int); extern int sa2v_rq_up;
    if (v < 0 || v > 7) { *why = "values 0..7 only"; return -1; }
    if (dry) return 0;
    { extern void sa2v_nrq_dump_time(void (*)(const char *)); sa2v_nrq_dump_time(cpu_callback_line); }
    sa2v_nrq_set(v, sa2v_rq_up);
    return 0;
}
static int abl_rq_up(void *ctx, int v, int dry, const char **why) {   /* 0..7 (bits: 1 fills, 2 inline, 4 verify); needs a boot with rq_up != 0 (the 4-slice ring); applied at the next Present (frame boundary) */
    (void)ctx; extern int sa2v_rq_up; extern volatile int sa2v_gt_rq_up; extern void sa2v_nrq_dump_time(void (*)(const char *));
    if (v < 0 || (v & ~0x17)) { *why = "bits 1, 2, 4, 16 only"; return -1; }
    if (!sa2v_rq_up) { *why = "boot without rq_up= (the UP ring has 3 slices): add rq_up=8 to run.cfg"; return -1; }
    if (dry) return 0;
    sa2v_nrq_dump_time(cpu_callback_line);   /* the interval that ends here ran in the old mode */
    sa2v_gt_rq_up = v;
    return 0;
}
static int abl_dl_wide(void *ctx, int v, int dry, const char **why) {   /* 0/1: dl_obj's deferral at the wider 0x424350 site set
    (sa2v_dlobj.c); a pending upload is resolved by the next flush point whatever the setting, so any switch point is safe */
    (void)ctx; extern int sa2v_dl_wide __attribute__((weak));
    if (!&sa2v_dl_wide) { *why = "sa2v_dlobj.c has no dl_wide"; return -1; }
    if (v != 0 && v != 1) { *why = "values 0/1 only"; return -1; }
    if (dry) return 0;
    sa2v_dl_wide = v;
    return 0;
}
static int abl_rand_nat(void *ctx, int v, int dry, const char **why) {   /* 0/1: native CRT rand (sa2v_randnat.c); both paths leave
    identical state, so any switch point is safe (the frame boundary here) */
    (void)ctx; extern int sa2v_rand_nat __attribute__((weak));
    if (!&sa2v_rand_nat) { *why = "sa2v_randnat.c not linked"; return -1; }
    if (v != 0 && v != 1) { *why = "values 0/1 only (2 = verify is a whole-run setting)"; return -1; }
    if (sa2v_rand_nat & 2) { *why = "base rand_nat=2 (verify) is not live-switchable"; return -1; }
    if (dry) return 0;
    sa2v_rand_nat = v;
    return 0;
}
static int abl_dq_cores(void *ctx, int v, int dry, const char **why) {   /* 0..7: CPU mask of the SceGxm display-queue thread (E1); the thread applies it itself at its next callback */
    extern volatile int sa2v_gfx_dq_cores; (void)ctx;
    if (v < 0 || v > 7) { *why = "mask 0..7"; return -1; }
    if (dry) return 0;
    sa2v_gfx_dq_cores = v;
    return 0;
}
static int abl_gxm_plock(void *ctx, int v, int dry, const char **why) {   /* 0/1: the GXM producer lock's owner fast path
    (small-wins, docs/SMALL_WINS.md); called on the presenting thread right after Present: the owner, between its calls */
    (void)ctx;
    if (v != 0 && v != 1) { *why = "values 0/1 only (2 = verify counters is a whole-run setting)"; return -1; }
    if (!g_gxt) { *why = "needs the GXM submission thread (gxm_thread=1)"; return -1; }
    if (g_gxm_plock == 2) { *why = "base gxm_plock=2 (verify) is not live-switchable"; return -1; }
    if (dry) return 0;
    if (sa2v_gfx_thread_set_plock(g_gxt, v) < 0) { *why = "not the presenting thread"; return -1; }
    g_gxm_plock = v;
    return 0;
}
static int g_sqrt_pe_base = -1;
static int abl_sqrt_pe(void *ctx, int v, int dry, const char **why) {   /* 0/1: _CIsqrt's direct path with PE set (exact either way;
    every caller reads the switch once per call, so a change on any thread at any time is safe) */
    (void)ctx; extern int sa2v_sqrt_pe;
    if (g_sqrt_pe_base < 0) g_sqrt_pe_base = sa2v_sqrt_pe;
    if (v != 0 && v != 1) { *why = "values 0/1 only (2 = verify is a whole-run setting)"; return -1; }
    if (g_sqrt_pe_base == 2) { *why = "base sqrt_pe=2 (verify) is not live-switchable"; return -1; }
    if (dry) return 0;
    __atomic_store_n(&sa2v_sqrt_pe, v, __ATOMIC_RELAXED);
    return 0;
}
static int g_land_nat3_base = -1;
static int abl_land_nat3(void *ctx, int v, int dry, const char **why) {   /* 0/1: land-native v3 (sa2v_ln3.inc); no state is kept
    between models (every model re-reads the guest's caches), so a frame boundary is a safe switch point */
    (void)ctx; extern int sa2v_land_nat3;
    if (g_land_nat3_base < 0) g_land_nat3_base = sa2v_land_nat3;
    if (v != 0 && v != 1 && v != 3) { *why = "values 0/1/3 only (2 = verify is a whole-run setting)"; return -1; }
    if (g_land_nat3_base == 2) { *why = "base land_nat3=2 (verify) is not live-switchable"; return -1; }
    if (dry) return 0;
    sa2v_land_nat3 = v;
    return 0;
}
static int g_land_fold_base = -1;
static int abl_land_fold(void *ctx, int v, int dry, const char **why) {   /* 0/1/2: land-elim (sa2v_landfold.c); nothing is kept between
    models but a validated per-object cache, so a frame boundary is a safe switch point */
    (void)ctx; extern int sa2v_land_fold;
    if (g_land_fold_base < 0) g_land_fold_base = sa2v_land_fold;
    if (v < 0 || v > 2) { *why = "values 0/1/2 only (5/6 = verify are whole-run settings)"; return -1; }
    if (g_land_fold_base >= 5) { *why = "base land_fold verify mode is not live-switchable"; return -1; }
    if (dry) return 0;
    sa2v_land_fold = v;
    return 0;
}
static int g_nl_light_base = -1;
static int abl_nl_light(void *ctx, int v, int dry, const char **why) {   /* 0/1: native light code (sa2v_nllight.c); nothing kept between calls */
    (void)ctx; extern int sa2v_nl_light;
    if (g_nl_light_base < 0) g_nl_light_base = sa2v_nl_light;
    if (v != 0 && v != 1) { *why = "values 0/1 only (2 = verify is a whole-run setting)"; return -1; }
    if (g_nl_light_base == 2) { *why = "base nl_light=2 (verify) is not live-switchable"; return -1; }
    if (dry) return 0;
    sa2v_nl_light = v;
    return 0;
}
static int abl_nl_chain(void *ctx, int v, int dry, const char **why) {   /* 0..3: nl_chain (sa2v_landfold.c); the memo is keyed by the inputs and the mode */
    (void)ctx; extern int sa2v_nl_chain;
    if (v < 0 || v > 3) { *why = "values 0/1 (exact), 2/3 (render-only relaxations, Jast 2026-11-23 rule B)"; return -1; }
    if (dry) return 0;
    sa2v_nl_chain = v;
    return 0;
}
static int abl_nl_walk(void *ctx, int v, int dry, const char **why) {   /* 0/1/2: native land walk (sa2v_nlwalk.c); per-pass state only */
    (void)ctx; extern int sa2v_nl_walk;
    if (v < 0 || v > 3) { *why = "values 0/1 (exact), 2/3 (render-only relaxations, Jast 2026-11-23 decision B)"; return -1; }
    if (dry) return 0;
    sa2v_nl_walk = v;
    return 0;
}
static int abl_ln3_obj(void *ctx, int v, int dry, const char **why) {   /* 0/1: nothing is kept between models (as land_nat3 0 <-> 1) */
    (void)ctx; extern int sa2v_ln3_obj;
    if (v < 0 || v > 1) { *why = "values 0/1 only"; return -1; }
    if (dry) return 0;
    sa2v_ln3_obj = v;
    return 0;
}
static int abl_vtx_jobs_spin(void *ctx, int v, int dry, const char **why) {   /* idle polls of the vertex worker before it sleeps (read by the worker at every idle episode: live-safe; scheduling only) */
    (void)ctx; extern void sa2v_vj_set_spin(uint32_t);
    if (v < 0) { *why = "polls >= 0"; return -1; }
    if (dry) return 0;
    sa2v_vj_set_spin((uint32_t)v);
    return 0;
}
static int abl_snd_pin(void *ctx, int v, int dry, const char **why) {   /* core mask 0..7; the stream thread applies it at its next loop pass (<= ~10 ms) */
    (void)ctx; extern int sa2v_snd_pin;
    if (v < 0 || v > 7) { *why = "core mask 0..7 (bit i = core i; 0 = default)"; return -1; }
    if (dry) return 0;
    sa2v_snd_pin = v;
    return 0;
}
static int abl_ce40_fast(void *ctx, int v, int dry, const char **why) {   /* 0/1: two lookups of one table with one key definition: live-safe */
    (void)ctx; extern int sa2v_ce40_fast __attribute__((weak));
    if (!&sa2v_ce40_fast) { *why = "not linked"; return -1; }
    if (v < 0 || v > 1) { *why = "values 0/1 only"; return -1; }
    if (dry) return 0;
    sa2v_ce40_fast = v;
    return 0;
}
static int abl_dj_kid(void *ctx, int v, int dry, const char **why) {   /* 0/1: nothing is kept between parent calls */
    (void)ctx; extern int sa2v_dj_kid;
    if (v < 0 || v > 1) { *why = "values 0/1 only"; return -1; }
    if (dry) return 0;
    sa2v_dj_kid = v;
    return 0;
}
static int abl_mdl_fast(void *ctx, int v, int dry, const char **why) {   /* 0/1/2: nothing is kept between draws */
    (void)ctx; extern int sa2v_mdl_fast;
    if (v < 0 || v > 2) { *why = "values 0/1/2 only"; return -1; }
    if (dry) return 0;
    sa2v_mdl_fast = v;
    return 0;
}
static int abl_bfly_setup(void *ctx, int v, int dry, const char **why) {   /* 0/1/2: nothing is kept between butterflies */
    (void)ctx; extern int sa2v_bfly_setup;
    if (v < 0 || v > 2) { *why = "values 0/1/2 only"; return -1; }
    if (dry) return 0;
    sa2v_bfly_setup = v;
    return 0;
}
static int abl_sh_cull(void *ctx, int v, int dry, const char **why) {   /* 0/1/2: nothing is kept between calls of 0x6398E0 */
    (void)ctx; extern int sa2v_sh_cull;
    if (v < 0 || v > 2) { *why = "values 0/1/2 only"; return -1; }
    if (dry) return 0;
    sa2v_sh_cull = v;
    return 0;
}
static int abl_sh_pre(void *ctx, int v, int dry, const char **why) {   /* 0/1/2: nothing is kept between display calls */
    (void)ctx; extern int sa2v_sh_pre;
    if (v < 0 || v > 2) { *why = "values 0/1/2 only"; return -1; }
    if (dry) return 0;
    sa2v_sh_pre = v;
    return 0;
}
static int abl_sh_spr(void *ctx, int v, int dry, const char **why) {   /* 0/1/2: nothing is kept between calls of 0x634EB0 */
    (void)ctx; extern int sa2v_sh_spr;
    if (v < 0 || v > 2) { *why = "values 0/1/2 only"; return -1; }
    if (dry) return 0;
    sa2v_sh_spr = v;
    return 0;
}
static int abl_bfly_pre(void *ctx, int v, int dry, const char **why) {   /* 0/1/2: nothing is kept between callbacks */
    (void)ctx; extern int sa2v_bfly_pre;
    if (v < 0 || v > 2) { *why = "values 0/1/2 only"; return -1; }
    if (dry) return 0;
    sa2v_bfly_pre = v;
    return 0;
}
static int abl_bfly_cull(void *ctx, int v, int dry, const char **why) {   /* 0/1/2: nothing is kept between butterflies */
    (void)ctx; extern int sa2v_bfly_cull;
    if (v < 0 || v > 2) { *why = "values 0/1/2 only"; return -1; }
    if (dry) return 0;
    sa2v_bfly_cull = v;
    return 0;
}
static int abl_rv2(void *ctx, int v, int dry, const char **why) {   /* 0/1 live (2 = verify is a whole-run setting): read per 0x42D500 call, so any switch point is safe */
    (void)ctx; extern int sa2v_rv2_set(int) __attribute__((weak));
    if (!sa2v_rv2_set) { *why = "rv2 not linked"; return -1; }
    if (v < 0 || v > 6) { *why = "values 0-6 only"; return -1; }   /* 3 serve (items), 4 verify, 5 serve (inline draws): Stage 1, live-switchable (the serve re-puts in full after a switch) */
    if (dry) return 0;
    sa2v_rv2_set(v);
    return 0;
}
static int abl_land_hide_test(void *ctx, int v, int dry, const char **why) {   /* 0/1 live: decided per entry at each 0x492970 pass, nothing cached */
    (void)ctx; extern int sa2v_land_hide_test;
    if (v < 0 || v > 1) { *why = "values 0/1 only"; return -1; }
    if (dry) return 0;
    sa2v_land_hide_test = v;
    return 0;
}
static int abl_rv2f(void *ctx, int v, int dry, const char **why) {   /* 0/1 live: decided per 0x716520 instance, nothing kept between instances */
    (void)ctx; extern int sa2v_rv2f __attribute__((weak));
    if (!&sa2v_rv2f) { *why = "rv2f not linked"; return -1; }
    if (v < 0 || v > 3 || v == 2) { *why = "values 0/1/3 only (2 = verify is a whole-run setting)"; return -1; }
    if (dry) return 0;
    sa2v_rv2f = v;
    return 0;
}
static int abl_rv2f_gap(void *ctx, int v, int dry, const char **why) {   /* 0..15 live: decided per instance (bit 8 = per-instance state only); the bit-2 hash token lives only between one peek and its commit */
    (void)ctx; extern int sa2v_rv2f_gap __attribute__((weak));
    if (!&sa2v_rv2f_gap) { *why = "rv2f_gap not linked"; return -1; }
    if (v < 0 || v > 15) { *why = "values 0..15"; return -1; }
    if (dry) return 0;
    sa2v_rv2f_gap = v;
    return 0;
}
static int abl_rv2i(void *ctx, int v, int dry, const char **why) {   /* 0/1/2 live: groups pending at the switch are flushed at the end of the sorted pass as always */
    (void)ctx; extern int sa2v_rv2i __attribute__((weak));
    if (!&sa2v_rv2i) { *why = "rv2i not linked"; return -1; }
    if (v < 0 || v > 2) { *why = "values 0/1/2 only"; return -1; }
    if (dry) return 0;
    sa2v_rv2i = v;
    return 0;
}
static int abl_rv2i_exp(void *ctx, int v, int dry, const char **why) {   /* 0/1 live: the worker reads it per group record */
    (void)ctx; extern int sa2v_gfx_grp_expand __attribute__((weak));
    if (!&sa2v_gfx_grp_expand) { *why = "rv2i_exp not linked"; return -1; }
    if (v < 0 || v > 1) { *why = "values 0/1 only"; return -1; }
    if (dry) return 0;
    sa2v_gfx_grp_expand = v;
    return 0;
}
static int abl_rpk(void *ctx, int v, int dry, const char **why) {   /* 0/1: render packet groups; a group already submitted finishes on the packet thread, the next begin sees the value */
    (void)ctx; extern int sa2v_rpk;
    if (v < 0 || v > 1) { *why = "values 0/1 only"; return -1; }
    if (dry) return 0;
    sa2v_rpk = v;
    return 0;
}
static int abl_pk_land(void *ctx, int v, int dry, const char **why) {   /* 0/1/2: land packet capture probe (sa2v_pkland.inc); a pass opened before the switch still closes */
    (void)ctx; extern int sa2v_pk_land;
    if (v < 0 || v > 4 || v == 3) { *why = "values 0/1/2/4 only"; return -1; }
    if (dry) return 0;
    sa2v_pk_land = v;
    return 0;
}
static int abl_rv2n_b(void *ctx, int v, int dry, const char **why) {   /* 0/1 live: read per draw by the producer */
    (void)ctx; extern int sa2v_rv2n_b;
    if (v < 0 || v > 1) { *why = "values 0/1 only"; return -1; }
    if (!dry) sa2v_rv2n_b = v;
    return 0;
}
static int abl_gxm_dfast(void *ctx, int v, int dry, const char **why) {   /* 0/1 live: read per record by the producer */
    (void)ctx; extern int sa2v_gfx_dfast;
    if (v < 0 || v > 2) { *why = "values 0/1/2 only"; return -1; }
    if (!dry) sa2v_gfx_dfast = v;
    return 0;
}
static int abl_run_tex(void *ctx, int v, int dry, const char **why) {   /* 0/1/2 live: read per draw by the producer */
    (void)ctx; extern int sa2v_run_tex;
    if (v < 0 || v > 2) { *why = "values 0/1/2 only"; return -1; }
    if (!dry) sa2v_run_tex = v;
    return 0;
}
static int abl_rv2n_gc(void *ctx, int v, int dry, const char **why) {   /* 0/1/2 live: read per draw; an open run is closed by the next record */
    (void)ctx; extern int sa2v_rv2n_gc;
    if (v < 0 || v > 2) { *why = "values 0/1/2 only"; return -1; }
    if (!dry) sa2v_rv2n_gc = v;
    return 0;
}
static int abl_rv2n(void *ctx, int v, int dry, const char **why) {   /* 0/1 live: decided per land pass */
    (void)ctx; extern int sa2v_rv2n;
    if (v < 0 || v > 1) { *why = "values 0/1 only"; return -1; }
    if (!dry) sa2v_rv2n = v;
    return 0;
}
static int abl_land_bake(void *ctx, int v, int dry, const char **why) {   /* 0/1: land pre-bake; the bake is kept while off (switching back on reuses it) */
    (void)ctx; extern int sa2v_land_bake; extern void sa2v_lbk_set(int);
    if (v != 0 && v != 1) { *why = "values 0/1 only (2 = verify / 9 = census: boot keys)"; return -1; }
    if (sa2v_land_bake >= 2) { *why = "base land_bake=2/9 is not live-switchable"; return -1; }
    if (!dry) sa2v_lbk_set(v);
    return 0;
}
static int abl_land_bake_geo(void *ctx, int v, int dry, const char **why) {   /* ce60-soland 0/1 live: off = geo-accepted entries drawn stock (kept, not re-checked), on = served again with the rotating re-check */
    (void)ctx; extern void sa2v_lbk_set_geo(int);
    if (v != 0 && v != 1) { *why = "values 0/1 only"; return -1; }
    if (!dry) sa2v_lbk_set_geo(v);
    return 0;
}
static int abl_nland(void *ctx, int v, int dry, const char **why) {   /* 0/1: native land step 1 (sa2v_nland.c); the marker is per walk, nothing kept */
    (void)ctx; extern int sa2v_nland;
    if (v < 0 || v > 2) { *why = "values 0/1/2 only"; return -1; }
    if (dry) return 0;
    sa2v_nland = v;
    return 0;
}
static int g_land_mgr_base = -1;
static int abl_land_mgr(void *ctx, int v, int dry, const char **why) {   /* 0/1: land_mgr (sa2v_landfold.c); per-pass state only */
    (void)ctx; extern int sa2v_land_mgr;
    if (g_land_mgr_base < 0) g_land_mgr_base = sa2v_land_mgr;
    if (v != 0 && v != 1) { *why = "values 0/1 only (2 = verify is a whole-run setting)"; return -1; }
    if (g_land_mgr_base == 2) { *why = "base land_mgr=2 (verify) is not live-switchable"; return -1; }
    if (dry) return 0;
    sa2v_land_mgr = v;
    return 0;
}
static int g_land_side_base = -1;
static int abl_land_side(void *ctx, int v, int dry, const char **why) {   /* 0/1/4/5: declaration memo (validated on every use) */
    (void)ctx; extern int sa2v_land_side;
    if (g_land_side_base < 0) g_land_side_base = sa2v_land_side;
    if (v != 0 && v != 1 && v != 4 && v != 5) { *why = "values 0/1/4/5 only (3 = verify is a whole-run setting)"; return -1; }
    if (g_land_side_base & 2) { *why = "base land_side verify mode is not live-switchable"; return -1; }
    if (dry) return 0;
    sa2v_land_side = v;
    return 0;
}
/* ab_live key pt5_native=0/1 (native-int4): every engine of pt5_native_defaults() off vs on in ONE boot (the combined default set). It drives the
 * existing per-key switches: on = the pt5_native_defaults() value in that order, off = 0 in the reverse order (dependants first). rq_up: on = the boot
 * value (bit 16 included), off = the boot value without bit 16 (the UP ring stays: it is allocated at boot). The ab_live cfg must boot with the defaults
 * on (no pt5_native=0 line) and must NOT list these keys itself (the composite overrides them at every switch). Graphics-profile keys are untouched. */
typedef struct { sa2v_abl_fn fn; void *ctx; int on; } pt5_live_sw;
static const pt5_live_sw g_pt5_live[] = {
    { abl_ne_tasks, NULL, 1 }, { abl_ne_obj, NULL, 0xEF }, { abl_wq, NULL, 7 }, { abl_nce, NULL, 1 }, { abl_nce_chain, NULL, 1 }, { abl_nce_walk, NULL, 1 },
    { abl_nce_probe, NULL, 1 }, { abl_nce_l730, NULL, 1 }, { abl_nce_cup, NULL, 1 }, { abl_nce_ca20n, NULL, 1 }, { abl_nce_lfn, NULL, 1 }, { abl_ne_ptcl, NULL, 1 },
    { abl_ne_ptcl_sort, NULL, 3 }, { abl_ne_chao, NULL, 1 }, { abl_rq_const, NULL, 3 }, { abl_r24x, NULL, 1 }, { abl_ncx, NULL, 1 }, { abl_ncx_vskip, NULL, 1 },
    { abl_ncx_shd, NULL, 1 }, { abl_ncx_fast, NULL, 1 }, { abl_ncx_vw, NULL, 1 }, { abl_nce_l730c, NULL, 1 }, { abl_nce_l3f0c, NULL, 1 }, { abl_x87w, NULL, 15 },
    { abl_nland, NULL, 1 }, { abl_ntick, NULL, 1 }, { abl_objd, NULL, 1 }, { abl_s2, NULL, 1 },
    { abl_d1x, (void *)0, 2 }, { abl_d1x, (void *)1, 1 }, { abl_d1x, (void *)3, 7 }, { abl_d1, NULL, 1 }, { abl_d2, NULL, 1 },
    { abl_rq_up, NULL, -1 }, { abl_mt_ptcl, NULL, 6 },
};
static int abl_pt5(void *ctx, int v, int dry, const char **why) {
    extern int sa2v_rq_up; const int n = (int)(sizeof g_pt5_live / sizeof g_pt5_live[0]);
    (void)ctx; if (v != 0 && v != 1) { *why = "0/1"; return -1; }
    if (!(sa2v_rq_up & 16)) { *why = "boot with the pt5 defaults on (rq_up bit 16 at boot)"; return -1; }
    for (int pass = 0; pass < (dry ? 1 : 2); pass++)   /* pass 0 checks every value (dry), pass 1 applies (live only): no half-applied set */
        for (int k = 0; k < n; k++) {
            const pt5_live_sw *w = &g_pt5_live[v ? k : n - 1 - k];
            const int val = w->on >= 0 ? (v ? w->on : 0) : (v ? (sa2v_rq_up & 0x17) : (sa2v_rq_up & 0x07));
            if (w->fn(w->ctx, val, pass == 0, why) != 0 && pass == 0) return -1;
        }
    return 0;
}
static void ablive_setup(void) {
    sa2v_abl_register("land_side", abl_land_side, NULL);
    sa2v_abl_register("land_nat3", abl_land_nat3, NULL);
    sa2v_abl_register("land_fold", abl_land_fold, NULL);
    sa2v_abl_register("land_mgr", abl_land_mgr, NULL);
    sa2v_abl_register("nland", abl_nland, NULL);
    sa2v_abl_register("pk_land", abl_pk_land, NULL);
    sa2v_abl_register("rv2", abl_rv2, NULL);
    sa2v_abl_register("rv2f", abl_rv2f, NULL);
    sa2v_abl_register("land_hide_test", abl_land_hide_test, NULL);
    sa2v_abl_register("rv2f_gap", abl_rv2f_gap, NULL);
    sa2v_abl_register("rv2i", abl_rv2i, NULL);
    sa2v_abl_register("rv2i_exp", abl_rv2i_exp, NULL);
    sa2v_abl_register("rpk", abl_rpk, NULL);
    sa2v_abl_register("bfly_cull", abl_bfly_cull, NULL);
    sa2v_abl_register("sh_spr", abl_sh_spr, NULL);
    sa2v_abl_register("sh_cull", abl_sh_cull, NULL);
    sa2v_abl_register("bfly_pre", abl_bfly_pre, NULL);
    sa2v_abl_register("sh_pre", abl_sh_pre, NULL);
    sa2v_abl_register("bfly_setup", abl_bfly_setup, NULL);
    sa2v_abl_register("mdl_fast", abl_mdl_fast, NULL);
    sa2v_abl_register("dj_kid", abl_dj_kid, NULL);
    sa2v_abl_register("ce40_fast", abl_ce40_fast, NULL);
    sa2v_abl_register("snd_pin", abl_snd_pin, NULL);
    sa2v_abl_register("vtx_jobs_spin", abl_vtx_jobs_spin, NULL);
    sa2v_abl_register("ln3_obj", abl_ln3_obj, NULL);
    sa2v_abl_register("nl_walk", abl_nl_walk, NULL);
    sa2v_abl_register("land_bake", abl_land_bake, NULL);
    sa2v_abl_register("land_bake_geo", abl_land_bake_geo, NULL);
    sa2v_abl_register("rv2n", abl_rv2n, NULL);
    sa2v_abl_register("rv2n_b", abl_rv2n_b, NULL);
    sa2v_abl_register("rv2n_gc", abl_rv2n_gc, NULL);
    sa2v_abl_register("run_tex", abl_run_tex, NULL);
    sa2v_abl_register("gxm_dfast", abl_gxm_dfast, NULL);
    sa2v_abl_register("nl_light", abl_nl_light, NULL);
    sa2v_abl_register("nl_chain", abl_nl_chain, NULL);
    sa2v_abl_register("deform_job", abl_deform_job, NULL);
    sa2v_abl_register("dfj_hunt", abl_dfj_hunt, NULL);
    sa2v_abl_register("deform_nat2", abl_deform_nat2, NULL);
    sa2v_abl_register("deform_nat3", abl_deform_nat3, NULL);
    sa2v_abl_register("vtx_jobs", abl_vtx_jobs, NULL);
    sa2v_abl_register("vtx_pool", abl_vtx_pool, NULL);
    sa2v_abl_register("vtx_clip", abl_vtx_clip, NULL);
    sa2v_abl_register("gxm_delta", abl_gxm_delta, NULL);
    sa2v_abl_register("ps_ivar_live", abl_ps_ivar_live, NULL);
    sa2v_abl_register("ps_cheap", abl_ps_cheap, NULL);
    sa2v_abl_register("kvar_live", abl_kvar_live, NULL);
    sa2v_abl_register("res_mode", abl_res_mode, NULL);
    sa2v_abl_register("tex_bilin", abl_tex_bilin, NULL);
    sa2v_abl_register("idx_draw", abl_idx_draw, NULL);
    sa2v_abl_register("fog_skip", abl_fog_skip, NULL);
    sa2v_abl_register("gxm_bcull", abl_gxm_bcull, NULL);
    sa2v_abl_register("at_off", abl_at_off, NULL);
    sa2v_abl_register("vs_fold", abl_vs_fold, NULL);
    sa2v_abl_register("chunkdraw", abl_chunkdraw, NULL);
    sa2v_abl_register("chunkdraw_lp", abl_chunkdraw_lp, NULL);
    sa2v_abl_register("cdw_cull", abl_cdw_cull, NULL);
    sa2v_abl_register("cdw_cull_minv", abl_cdw_cull_minv, NULL);
    sa2v_abl_register("d3d_fe_fast", abl_fe_fast, NULL);
    sa2v_abl_register("particle_merge", abl_pmerge, NULL);
    sa2v_abl_register("part_batch", abl_part_batch, NULL);
    sa2v_abl_register("trig_nat", abl_trig_nat, NULL);
    sa2v_abl_register("cam_glue", abl_cam_glue, NULL);
    sa2v_abl_register("ntick", abl_ntick, NULL);
    sa2v_abl_register("coll_resp2", abl_coll_resp2, NULL);
    sa2v_abl_register("coll_rskip", abl_coll_rskip, NULL);
    sa2v_abl_register("golem_coll", abl_golem_coll, NULL);
    sa2v_abl_register("wj_fly", abl_wj_fly, NULL);
    sa2v_abl_register("gf_fly", abl_gf_fly, NULL);
    sa2v_abl_register("fly_fast", abl_fly_fast, NULL);
    sa2v_abl_register("skel_pf", abl_skel_pf, NULL);
    sa2v_abl_register("hunt", abl_hunt, NULL);
    sa2v_abl_register("obj_nat", abl_obj_nat, NULL);
    sa2v_abl_register("dc_nat", abl_dc_nat, NULL);
    sa2v_abl_register("stage_nat", abl_stage_nat, NULL);
    sa2v_abl_register("tick_nat", abl_tick_nat, (void *)0);
    sa2v_abl_register("ring_nat", abl_tick_nat, (void *)1);
    sa2v_abl_register("fish_nat", abl_tick_nat, (void *)2);
    sa2v_abl_register("acl_nat", abl_tick_nat, (void *)3);
    sa2v_abl_register("am_nat", abl_tick_nat, (void *)4);
    sa2v_abl_register("ce_nat", abl_tick_nat, (void *)5);
    sa2v_abl_register("dl_nat", abl_tick_nat, (void *)6);
    sa2v_abl_register("wj_nat", abl_tick_nat, (void *)7);
    sa2v_abl_register("mtx_fuse", abl_mtx_fuse, NULL);
    sa2v_abl_register("mtx_direct", abl_mtx_direct, NULL);
    sa2v_abl_register("strip_inl", abl_strip_inl, NULL);
    sa2v_abl_register("mm_fast", abl_mm_fast, NULL);
    sa2v_abl_register("strip_fuse", abl_strip_fuse, NULL);
    sa2v_abl_register("chao_smerge", abl_chao_smerge, NULL);
    sa2v_abl_register("chao_dw", abl_chao_dw, NULL);
    sa2v_abl_register("cpk_fast", abl_cpk_fast, NULL);
    sa2v_abl_register("cpk_cache", abl_cpk_cache, NULL);
    sa2v_abl_register("cpk_idx", abl_cpk_idx, NULL);
    sa2v_abl_register("uvs_fast", abl_uvs_fast, NULL);
    sa2v_abl_register("elight_nat", abl_elight_nat, NULL);
    sa2v_abl_register("elight_run", abl_elight_run, NULL);
    sa2v_abl_register("small_nat", abl_small_nat, NULL);
    sa2v_abl_register("gcuv_fast", abl_gcuv_fast, NULL);
    sa2v_abl_register("mbk_ceil", abl_mbk_ceil, NULL);
    sa2v_abl_register("chunk_fuse", abl_chunk_fuse, NULL);
    sa2v_abl_register("vtx_steal", abl_vtx_steal, NULL);
    sa2v_abl_register("vtx_big", abl_vtx_big, NULL);
    sa2v_abl_register("vtx_garden_inline", abl_vtx_garden_inline, NULL);
    sa2v_abl_register("mask_border", abl_mask_border, NULL);
    sa2v_abl_register("chunk_strip", abl_chunk_strip, NULL);
    sa2v_abl_register("strip_env", abl_strip_env, NULL);
    sa2v_abl_register("wpf", abl_wpf, NULL);
    sa2v_abl_register("shadow_nat", abl_shadow_nat, NULL);
    sa2v_abl_register("cpk_slot", abl_cpk_slot, NULL);
    sa2v_abl_register("cpk_nocopy", abl_cpk_nocopy, NULL);
    sa2v_abl_register("chunk_merge", abl_chunk_merge, NULL);
    sa2v_abl_register("wq", abl_wq, NULL);
    sa2v_abl_register("set_nat", abl_set_nat, NULL);
    sa2v_abl_register("fastr24", abl_fastr24, NULL);
    sa2v_abl_register("x87w", abl_x87w, NULL);
    sa2v_abl_register("qw1", abl_qw1, NULL);
    sa2v_abl_register("qw2", abl_qw2, NULL);
    sa2v_abl_register("qw3", abl_qw3, NULL);
    sa2v_abl_register("cam_nat", abl_cam_nat, NULL);
    sa2v_abl_register("fastnat", abl_fastnat, NULL);
    sa2v_abl_register("mesh_pf", abl_mesh_pf, NULL);
    sa2v_abl_register("mesh_pf_d", abl_mesh_pf_d, NULL);
    sa2v_abl_register("sensor_cache", abl_sensor_cache, NULL);
    sa2v_abl_register("perdraw", abl_perdraw, NULL);
    sa2v_abl_register("hunt2", abl_hunt2, NULL);
    sa2v_abl_register("r24x", abl_r24x, NULL);
    sa2v_abl_register("sort_disp", abl_sort_disp, NULL);
    sa2v_abl_register("obj_draw", abl_obj_draw, NULL);
    sa2v_abl_register("lst_sel", abl_lst_sel, NULL);
    sa2v_abl_register("ln3_fc", abl_ln3_fc, NULL);
    sa2v_abl_register("lst", abl_lst, NULL);
    sa2v_abl_register("lst_dev", abl_lst_dev, NULL);
    sa2v_abl_register("lst_fa", abl_lst_fa, NULL);
    sa2v_abl_register("lst2", abl_lst2, NULL);
    sa2v_abl_register("draw_wrap", abl_draw_wrap, NULL);
    sa2v_abl_register("chunk_glue", abl_chunk_glue, NULL);
    sa2v_abl_register("dl_obj", abl_dl_obj, NULL);
    sa2v_abl_register("dl_wide", abl_dl_wide, NULL);
    sa2v_abl_register("rq_const", abl_rq_const, NULL);
    sa2v_abl_register("rq_up", abl_rq_up, NULL);
    sa2v_abl_register("rand_nat", abl_rand_nat, NULL);
    sa2v_abl_register("particle_nat", abl_particle_nat, NULL);
    sa2v_abl_register("part_ftol", abl_part_ftol, NULL);
    sa2v_abl_register("part_fast", abl_part_fast, NULL);
    sa2v_abl_register("part_job", abl_part_job, NULL);
    sa2v_abl_register("pdraw_job", abl_pdraw_job, NULL);
    sa2v_abl_register("dl_job", abl_dl_job, NULL);
    sa2v_abl_register("skin_job", abl_skin_job, NULL);
    sa2v_abl_register("ne_skin", abl_ne_skin, NULL);
    sa2v_abl_register("skin_job_min", abl_skin_job_min, NULL);
    sa2v_abl_register("shadows", abl_shadows, NULL);
    sa2v_abl_register("shadow_dist", abl_shadow_dist, NULL);
    sa2v_abl_register("chao_shadow_area", abl_chao_shadow_area, NULL);
    sa2v_abl_register("shadow_max", abl_shadow_max, NULL);
    sa2v_abl_register("relax_shadow_reuse", abl_relax_shadow_reuse, NULL);
    sa2v_abl_register("relax_folia", abl_relax_folia, NULL);
    sa2v_abl_register("relax_bfly", abl_relax_bfly, NULL);
    sa2v_abl_register("ne_shadow", abl_ne_shadow, NULL);
    sa2v_abl_register("ne_shadow_scale", abl_ne_shadow_scale, NULL);
    sa2v_abl_register("ne_shadow_alpha", abl_ne_shadow_alpha, NULL);
    sa2v_abl_register("ne_shadow_lift", abl_ne_shadow_lift, NULL);
    sa2v_abl_register("ne_shadow_auto", abl_ne_shadow_auto, NULL);
    sa2v_abl_register("ne_shadow_every", abl_ne_shadow_every, NULL);
    sa2v_abl_register("relax_shadow_blob", abl_relax_shadow_blob, NULL);
    sa2v_abl_register("relax_shadow_blob_scale", abl_relax_shadow_blob_scale, NULL);
    sa2v_abl_register("ne_chao", abl_ne_chao, NULL);
    sa2v_abl_register("relax_deform", abl_relax_deform, NULL);
    sa2v_abl_register("relax_chao_pose", abl_relax_chao_pose, NULL);
    sa2v_abl_register("relax_chao_far", abl_relax_chao_far, NULL);
    sa2v_abl_register("gfx_profile", abl_gfx_profile, NULL);
    sa2v_abl_register("ne_tasks", abl_ne_tasks, NULL);
    sa2v_abl_register("ne_obj", abl_ne_obj, NULL);
    sa2v_abl_register("objd", abl_objd, NULL);
    sa2v_abl_register("bfly_nat", abl_bfly, NULL);
    sa2v_abl_register("s2", abl_s2, NULL);
    sa2v_abl_register("d1", abl_d1, NULL);
    sa2v_abl_register("d2", abl_d2, NULL);
    sa2v_abl_register("pt5_native", abl_pt5, NULL);   /* native-int4: the whole pt5_native_defaults() set off / on (composite) */
    sa2v_abl_register("d1_memo", abl_d1x, (void *)0); sa2v_abl_register("d1_wide", abl_d1x, (void *)1); sa2v_abl_register("d1_ip", abl_d1x, (void *)2); sa2v_abl_register("d1_sparse", abl_d1x, (void *)3);
    sa2v_abl_register("ne_verify", abl_ne_verify, NULL);
    sa2v_abl_register("ne_clip", abl_ne_clip, NULL);
    sa2v_abl_register("ne_cam", abl_ne_cam, NULL);
    sa2v_abl_register("relax_tick", abl_relax_tick, NULL);
    sa2v_abl_register("relax_tick_far", abl_relax_tick_far, NULL);
    sa2v_abl_register("far30", abl_far30, NULL);
    sa2v_abl_register("far30_dist", abl_far30_dist, NULL);
    sa2v_abl_register("cri_post", abl_cri_post, NULL);
    sa2v_abl_register("cri_kick", abl_cri_kick, NULL);
    sa2v_abl_register("relax_cull", abl_relax_cull, NULL);
    sa2v_abl_register("diag_skipcb", abl_diag_skipcb, NULL);
    sa2v_abl_register("obj_bake", abl_obj_bake, NULL);
    sa2v_abl_register("obj_world", abl_obj_world, NULL);
    sa2v_abl_register("aud2m_gate", abl_aud2m_gate, NULL);
    sa2v_abl_register("audio_rvskip", abl_rvskip, NULL);
    sa2v_abl_register("relax_cull_q", abl_relax_cull_q, NULL);
    sa2v_abl_register("relax_ptcl", abl_relax_ptcl, NULL);
    sa2v_abl_register("ne_ptcl", abl_ne_ptcl, NULL);
    sa2v_abl_register("ne_ptcl_sort", abl_ne_ptcl_sort, NULL);
    sa2v_abl_register("mt_ptcl", abl_mt_ptcl, NULL);
    sa2v_abl_register("ne_ptcl_merge", abl_ne_ptcl_merge, NULL);
    sa2v_abl_register("ne_env", abl_ne_env, NULL);
    sa2v_abl_register("env_fast", abl_env_fast, NULL);
    sa2v_abl_register("landtable_dist", abl_landtable_dist, NULL);
    sa2v_abl_register("coll_job", abl_coll_job, NULL);
    sa2v_abl_register("coll_job_fast", abl_coll_job_fast, NULL);
    sa2v_abl_register("pipe_steal", abl_pipe_steal, NULL);
    sa2v_abl_register("pipe_prio", abl_pipe_prio, NULL);
    sa2v_abl_register("quad_fast", abl_quad_fast, NULL);
    sa2v_abl_register("env_part", abl_env_part, NULL);
    sa2v_abl_register("efx_nat", abl_efx_nat, NULL);
    sa2v_abl_register("strip_fast", abl_strip_fast, NULL);
    sa2v_abl_register("nce", abl_nce, NULL);
    sa2v_abl_register("nce_chain", abl_nce_chain, NULL);
    sa2v_abl_register("nce_leaf", abl_nce_leaf, NULL);
    sa2v_abl_register("nce_l4d0", abl_nce_lm, (void *)0);
    sa2v_abl_register("nce_lca20", abl_nce_lm, (void *)1);
    sa2v_abl_register("nce_l3f0", abl_nce_lm, (void *)2);
    sa2v_abl_register("nce_l56e4d0", abl_nce_lm, (void *)3);
    sa2v_abl_register("nce_l424480", abl_nce_lm, (void *)4);
    sa2v_abl_register("nce_walk", abl_nce_walk, NULL);
    sa2v_abl_register("nce_probe", abl_nce_probe, NULL);
    sa2v_abl_register("nce_pass", abl_nce_pass, NULL);
    sa2v_abl_register("nce_cup", abl_nce_cup, NULL);
    sa2v_abl_register("ncx", abl_ncx, NULL);
    sa2v_abl_register("ncx_vskip", abl_ncx_vskip, NULL);
    sa2v_abl_register("ncx_shd", abl_ncx_shd, NULL);
    sa2v_abl_register("ncx_fast", abl_ncx_fast, NULL);
    sa2v_abl_register("anim_replay", abl_anim_replay, NULL);
    sa2v_abl_register("anim_replay_v2", abl_anim_replay_v2, NULL);
    sa2v_abl_register("anim_replay_b", abl_anim_replay_b, NULL);
    sa2v_abl_register("anim_replay_c", abl_anim_replay_c, NULL);
    sa2v_abl_register("nce_ca20n", abl_nce_ca20n, NULL);
    sa2v_abl_register("nce_lfn", abl_nce_lfn, NULL);
    sa2v_abl_register("nce_l730c", abl_nce_l730c, NULL);
    sa2v_abl_register("nce_l3f0c", abl_nce_l3f0c, NULL);
    sa2v_abl_register("ncx_vw", abl_ncx_vw, NULL);
    sa2v_abl_register("ncx_f29", abl_ncx_f29, NULL);
    sa2v_abl_register("nce20", abl_nce20, NULL);
    sa2v_abl_register("nce_l730", abl_nce_l730, NULL);   /* native chunk engine: static chunk geometry (sa2v_nce.h) */
    sa2v_abl_register("ce40_memo", abl_ce40_memo, NULL);
    sa2v_abl_register("coll_ax", abl_coll_ax, NULL);   /* 0x48CE40 axis-polygon skips (sa2v_landskip.h) */
    sa2v_abl_register("land_block_union", abl_land_block_union, NULL);   /* 0/1 (sa2v_landblock.c): read once per 0x47C8D0 call on the main thread */
    sa2v_abl_register("coll_memo", abl_coll_memo, NULL);   /* 0x48C5E0 call memo (NOT the 0x48CE40 memo, key ce40_memo) */
    sa2v_abl_register("coll_tri", abl_coll_tri, NULL);
    sa2v_abl_register("coll_memo48", abl_ce40_memo, NULL);   /* alias */
    sa2v_abl_register("gxm_plock", abl_gxm_plock, NULL);
    sa2v_abl_register("dq_cores", abl_dq_cores, NULL);
    sa2v_abl_register("sqrt_pe", abl_sqrt_pe, NULL);
    { extern int abl_cri_own(void *, int, int, const char **); sa2v_abl_register("cri_own", abl_cri_own, NULL); }
    /* future switches (e.g. land_par on branch land-par-proto): sa2v_abl_register("land_par", fn, ctx) here, fn as above */
    if (g_cdw_cull >= 0) { cdw_cull_apply(g_cdw_cull); lg("INFO  cdw_cull=%d (chunkdraw bit 524288 %s, verify %d, timing %d)", g_cdw_cull, g_cdw_cull ? "on" : "off", g_cdw_cull == 2, g_cdw_cull == 3); }
    if (sa2v_abl_init(cpu_callback_line) && g_bench_route) lg("INFO  ab_live with bench_route=%d: the scene changes between segments (stand still for a clean A/B)", g_bench_route);
}
static void ablive_stop(uint64_t now) {   /* ab_live_exit / autostop: the watchdog ends the run within its next poll */
    const unsigned s = (unsigned)((now - g_bf_t0) / 1000000u);
    if (!g_seconds || s < g_seconds) g_seconds = s;   /* seconds=0 = no time limit */
}

/* ROUTE-LOGIC-BEGIN (bench_route; host harness work/fps-helpers-20261028/route/build_route_host.sh compiles this block as is)
 * bench_route=N (TEST ONLY, BUILD_AND_TEST.md "Benchmark route"): a scripted pad replaces the real pad (index 0) in City
 * Escape for BENCH_ROUTE_TICKS game ticks.
 * Start: NOT the first gameplay frame and never a fixed delay. The route starts on the first pad poll at which the player
 * is controllable: GameState [0x1934BE0] == 16, player 1 exists, ControllerEnabled[0] [0x174AFFF] == 1, the stage timer
 * runs (TimerStopped [0x174AFDA] == 0) and the player stands on the ground (EntityData1 +4 Status bit 0), all held for
 * RT_READY_TICKS game ticks. (Host trace 2026-10-28: the flags are already set while Sonic drops onto the board, and
 * stick input during the drop, with the fixed start camera looking back, turns him uphill into the wall at x 60: the
 * "pos 60 -159 260" runs.) Fast loading only moves that point; until then the pad is neutral. The fast-load setting
 * (sa2v_fast_load) goes on the ROUTE / BENCH route lines.
 * Clock: the game's stage tick counter FrameCount [0x174B03C] (+1 per logic tick): all timing is in game ticks, none in
 * wall time. The game samples the pad once per drawn frame (before that frame's 1..frameskip_max ticks), so a frame's
 * ticks share one pad state; route 3 is closed-loop (steers from the player's position each poll), so a different
 * grouping of ticks into frames converges back onto the same path instead of drifting off it.
 * Routes: 1 = left stick full forward, Cross/A 15 ticks every 240 (first at 120) [old route; it stops at the end of the
 *   board section, pos ~-1290 -6260 9400, so it is marked invalid there]; 2 = route 1 + a camera swing every 900 ticks;
 *   3 = waypoint route through the whole board (car) section to the closed area at its end (g_rt_wp3: steer toward the next waypoint in
 *   camera space; Cross on the waypoints that say so); after the last waypoint the pad is neutral (a known stop);
 *   4 = Chao garden regression (boot_chao=neutral|hero|dark, 110 s = 6600 ticks): closed loop, Sonic runs circles: the wanted world heading turns by 0.03 rad
 *   per tick (period ~210 ticks), the left stick points that heading in camera space (as route 3: the camera follows him, so the view turns with him); when he
 *   has gained less than 40 units in 90 ticks (a wall) the heading is turned by 2 rad; outside a +-60 unit box around (-30, -30) he heads back to its middle
 *   (host runs 2026-11-07: free runs walked into transporters at (72, 28) area 12, (72, -175) and (-132, 147) area 7, the lobby). NO buttons at all (nothing is picked up, no jump, no menu, no transporter
 *   activation, no Chao interaction; the right stick stays neutral: the garden camera does not take it). Ready = GameState 16, player exists, ControllerEnabled,
 *   on the ground (the stage timer flag is not required: a garden has no timer); the stuck test is off; invalid on noplayer / restart / notstarted / unfinished,
 *   and when the area id [0x134046C] changes (a transporter) or the GameState leaves 16 (a menu) while the route runs (why=area / menu).
 * Validity: invalid when the player makes no progress (stays within RT_STUCK_DIST units) for RT_STUCK_TICKS game ticks
 * outside a known stop (why=stuck), when the stage restarts (FrameCount steps back or jumps: why=restart), when the player
 * object goes (noplayer), when the route never starts (notstarted) or does not finish before exit (unfinished).
 * ROUTE lines: ready/start, every 5 s (ticks, GameState, position, action, waypoint), INVALID (once), end; at exit
 * "BENCH route=N started= start= done= end= ticks= valid= why= wp= fast_load=". */
#define RT_GAMESTATE  0x01934BE0u   /* int16: 7 LoadFinished, 16 Ingame, 17 Pause */
#define RT_FRAMECOUNT 0x0174B03Cu   /* stage logic ticks */
#define RT_PLAYER1    0x01DEA6C0u   /* EntityData1 * of player 1: +0 action byte, +0x14 position (3 floats) */
#define RT_CTRL_ON    0x0174AFFFu   /* char ControllerEnabled[0] (runtime/native/sa2v_super.c) */
#define RT_TIMER_STOP 0x0174AFDAu   /* char TimerStopped (runtime/native/sa2v_skinmenu.c) */
#define RT_CAM_POS    0x01DCFF0Cu   /* camera point, 3 floats (runtime/native/sa2v_camnat.c, 0x4F0BC0) */
#define RT_CAM_TGT    0x01DCFF30u   /* camera target, 3 floats */
#define RT_AREA       0x0134046Cu   /* Chao area id (1 neutral, 2 hero, 3 dark ...) */
#ifndef BENCH_ROUTE_TICKS   /* (the host harness overrides it for exploration runs) */
#define BENCH_ROUTE_TICKS (90u * 60u)
#endif
#define BENCH_ROUTE4_TICKS (110u * 60u)
#define RT_TICKS() (g_bench_route == 4 ? BENCH_ROUTE4_TICKS : BENCH_ROUTE_TICKS)
#define RT_READY_TICKS 20u          /* controllable this long before the route starts */
#define RT_STUCK_TICKS 180u         /* 3 s of game time */
#define RT_STUCK_DIST  60.0f        /* units: "progress" = leaving a sphere of this radius */
#ifndef RT_RIGHT_SIGN
#define RT_RIGHT_SIGN  1.0f         /* stick x = right; host check 2026-10-28: camera looking +z, lx > 0 moves the player to -x */
#endif
typedef struct { float x, z; uint8_t jump; } rt_wp;   /* jump: 0 none, 1 = Cross held 15 ticks, n >= 2 = n Cross taps (8 ticks down, 8 up: jump + homing attacks) */
/* route 3 waypoints (x, z in world units; jump = press Cross when it becomes the target): the board (car) section from the
 * Vita route-1 positions (evidence/ab-route1/1, ab-genrt/1) and host runs; it ends in the closed area at x -1600..-1290,
 * z 9310..9445 (y -6260) where the board breaks: no exit found on the host (walls at x -1290, jumps, 2550 ticks of random
 * walk), so the route stops there (known stop). Host 1:1 and frameskip runs: all 12 reached by route tick 2855..3070. */
static const rt_wp g_rt_wp3[] = {
    {20, 1600, 0}, {0, 3100, 0}, {-20, 4500, 0}, {-300, 4880, 0}, {-1000, 4840, 0}, {-1700, 4930, 0}, {-1780, 5400, 0},
    {-1760, 6400, 0}, {-1650, 7100, 0}, {-1570, 7800, 0}, {-1580, 9100, 0}, {-1450, 9400, 0},
};
#define RT_NWP3_CE (sizeof g_rt_wp3 / sizeof g_rt_wp3[0])
/* route 5 = one waypoint table per stage, chosen by CurrentLevel [0x1934B70] when the route starts (same steering, validity and log lines as route 3);
 * the tables are in docs/BENCH_ROUTES_5.md with the host evidence. RT_NWP3 = number of waypoints of the table in use. */
#define RT_LEVEL 0x01934B70u   /* int16 CurrentLevel */
/* ROUTE5-TABLES-BEGIN (generated by tools/regress/apply_route5.py from tools/regress/route5_tables.txt) */
static const rt_wp g_rt_wp5_gf[] = {   /* level 3 */
    {2, 179, 0}, {6, 304, 0}, {14, 444, 0}, {24, 556, 0}, {28, 672, 0}, {0, 788, 0}, {2, 915, 0}, {2, 1028, 0}, {2, 1141, 0}, {2, 1254, 0}, {1, 1367, 0}, {45, 1487, 0}, {17, 1596, 0}, {-15, 1716, 0}, {-19, 1848, 0}, {-21, 1969, 0}, {-18, 2089, 0}, {-9, 2226, 0}, {-1, 2341, 0}, {13, 2494, 0}, {28, 2607, 0}, {49, 2736, 0}, {90, 2844, 0}, {175, 2938, 0}, {301, 2971, 0}, {432, 2982, 0}, {566, 2983, 0}, {701, 2978, 0}, {830, 2965, 0}, {960, 2954, 0}, {1079, 2947, 0}, {1203, 2939, 0}, {1337, 2920, 1}, {1464, 2920, 0}, {1597, 2920, 0},
};
static const rt_wp g_rt_wp5_wj[] = {   /* level 4 */
    {0, 256, 0}, {11, 392, 0}, {-0, 516, 0}, {-2, 642, 0}, {-2, 753, 0}, {-1, 875, 0}, {0, 1010, 0}, {11, 1151, 0}, {23, 1262, 0}, {56, 1390, 0}, {104, 1495, 0}, {174, 1585, 0}, {265, 1646, 0}, {395, 1684, 0}, {507, 1673, 0}, {622, 1653, 0}, {737, 1594, 0}, {759, 1527, 1}, {790, 1496, 0}, {869, 1410, 0}, {947, 1319, 0}, {1359, 1265, 0}, {1677, 1148, 0},
};
static const rt_wp g_rt_wp5_sr[] = {   /* level 6 */
    {-10, -447, 0}, {-10, -321, 0}, {-10, -236, 0}, {8, -160, 1}, {8, -99, 0}, {8, 17, 0}, {8, 146, 0}, {8, 258, 0}, {8, 377, 0}, {8, 496, 0}, {8, 614, 0}, {8, 733, 0}, {8, 851, 0}, {8, 970, 0}, {8, 1083, 0},
};
static const rt_wp g_rt_wp5_rh[] = {   /* level 14 */
    {103, -187, 0}, {103, -306, 0}, {103, -440, 0}, {103, -566, 0}, {103, -697, 0}, {99, -828, 0}, {91, -951, 0}, {55, -1088, 0}, {-19, -1191, 0}, {-47, -1296, 0}, {-25, -1417, 0}, {-7, -1528, 0}, {-5, -1644, 0}, {-4, -1774, 0}, {-3, -1916, 0}, {-3, -2057, 0}, {-3, -2197, 0}, {-3, -2309, 0}, {-4, -2433, 0}, {-4, -2545, 0}, {-4, -2670, 0}, {-44, -2761, 0}, {-55, -2905, 0}, {-91, -3020, 0}, {-93, -3149, 0}, {-69, -3116, 0}, {-60, -3003, 0}, {-41, -2910, 0}, {-29, -3026, 0}, {-28, -3141, 0}, {-26, -3269, 0}, {-25, -3419, 0}, {-25, -3530, 0}, {-26, -3658, 0}, {-37, -3789, 0}, {-45, -3924, 0}, {-45, -4036, 0}, {-53, -4147, 0}, {-81, -4257, 0}, {-131, -4388, 0}, {-219, -4447, 0}, {-329, -4472, 0}, {-444, -4479, 0}, {-573, -4480, 0}, {-704, -4481, 0}, {-815, -4481, 0}, {-924, -4452, 0}, {-1070, -4452, 0}, {-1212, -4452, 0}, {-1326, -4441, 0},
};
static const rt_wp g_rt_wp5_fr[] = {   /* level 30 */
    {754, 0, 0}, {871, 0, 0}, {988, 0, 0}, {1105, 0, 0}, {1222, 0, 0}, {1339, 0, 0}, {1456, 0, 0}, {1572, 0, 0}, {1690, 0, 0}, {1806, 0, 0}, {1922, -1, 0}, {2031, -21, 0}, {2141, -26, 0}, {2257, -31, 0}, {2377, -36, 0}, {2502, -36, 0}, {2624, -19, 0}, {2751, -17, 0}, {2862, -17, 0},
};
static const rt_wp g_rt_wp5_fc[] = {   /* level 40 */
    {-551, 352, 0}, {-599, 454, 0}, {-632, 588, 0}, {-632, 717, 0}, {-601, 848, 0}, {-548, 969, 0}, {-481, 1072, 0}, {-395, 1173, 0}, {-300, 1254, 0}, {-193, 1319, 0}, {-75, 1364, 0}, {46, 1379, 0}, {158, 1367, 0}, {284, 1327, 0}, {400, 1273, 0}, {506, 1214, 0}, {605, 1152, 0}, {701, 1094, 0}, {823, 1041, 0}, {938, 1048, 0}, {1026, 1119, 0}, {1101, 1210, 0}, {1179, 1307, 0}, {1256, 1392, 0}, {1372, 1467, 0}, {1505, 1500, 0}, {1620, 1504, 0}, {1765, 1504, 0}, {1887, 1504, 0}, {2003, 1504, 0}, {2130, 1504, 0}, {2256, 1505, 0}, {2367, 1516, 0}, {2499, 1565, 0}, {2598, 1640, 0}, {2555, 1755, 0}, {2509, 1858, 0}, {2604, 1948, 0}, {2568, 2044, 0}, {2500, 2138, 0}, {2578, 2216, 0}, {2691, 2256, 0}, {2817, 2265, 0}, {2942, 2274, 0}, {3065, 2279, 0}, {3195, 2320, 0}, {3230, 2431, 0}, {3189, 2545, 0}, {3182, 2691, 0}, {3182, 2806, 0}, {3182, 2946, 0}, {3180, 3057, 0}, {3177, 3168, 0},
};
static const rt_wp g_rt_wp5_mh[] = {   /* level 10 */
    {-6, -186, 0}, {-5, -303, 0}, {-3, -421, 0}, {-2, -572, 0}, {-2, -718, 0}, {-2, -863, 0}, {-2, -1009, 0}, {-2, -1149, 0}, {-1, -1260, 0}, {-1, -1372, 0}, {1, -1495, 0}, {11, -1609, 0}, {38, -1741, 0}, {78, -1637, 0}, {93, -1523, 0}, {128, -1482, 0}, {143, -1592, 0}, {163, -1702, 0}, {168, -1798, 1}, {161, -1836, 0}, {153, -1977, 0}, {166, -2102, 0}, {264, -2176, 0}, {385, -2184, 0}, {453, -2128, 0}, {534, -2161, 1}, {572, -2163, 0}, {705, -2163, 0}, {837, -2163, 0}, {965, -2163, 0}, {1097, -2162, 0}, {1225, -2160, 0}, {1360, -2157, 0}, {1481, -2157, 0}, {1604, -2165, 0}, {1726, -2176, 0}, {1777, -2189, 0}, {1852, -2217, 1}, {1787, -2166, 0}, {1877, -2236, 0}, {1988, -2275, 0},
};
/* ROUTE5-TABLES-END */
static const rt_wp *g_rt_tab = g_rt_wp3; static unsigned g_rt_nwp = RT_NWP3_CE; static int g_rt_level = -1;
#define RT_NWP3 g_rt_nwp
static void rt_select(void) {   /* at the route start */
    int16_t lv; memcpy(&lv, g_mem + RT_LEVEL, 2); g_rt_level = lv;
    g_rt_tab = g_rt_wp3; g_rt_nwp = RT_NWP3_CE;
    if (g_bench_route == 5) {
        g_rt_tab = NULL; g_rt_nwp = 0;
        /* ROUTE5-SELECT-BEGIN */
        if (lv == 3) { g_rt_tab = g_rt_wp5_gf; g_rt_nwp = sizeof g_rt_wp5_gf / sizeof g_rt_wp5_gf[0]; }
        if (lv == 4) { g_rt_tab = g_rt_wp5_wj; g_rt_nwp = sizeof g_rt_wp5_wj / sizeof g_rt_wp5_wj[0]; }
        if (lv == 6) { g_rt_tab = g_rt_wp5_sr; g_rt_nwp = sizeof g_rt_wp5_sr / sizeof g_rt_wp5_sr[0]; }
        if (lv == 14) { g_rt_tab = g_rt_wp5_rh; g_rt_nwp = sizeof g_rt_wp5_rh / sizeof g_rt_wp5_rh[0]; }
        if (lv == 30) { g_rt_tab = g_rt_wp5_fr; g_rt_nwp = sizeof g_rt_wp5_fr / sizeof g_rt_wp5_fr[0]; }
        if (lv == 40) { g_rt_tab = g_rt_wp5_fc; g_rt_nwp = sizeof g_rt_wp5_fc / sizeof g_rt_wp5_fc[0]; }
        if (lv == 10) { g_rt_tab = g_rt_wp5_mh; g_rt_nwp = sizeof g_rt_wp5_mh / sizeof g_rt_wp5_mh[0]; }
        /* ROUTE5-SELECT-END */
    }
}
static volatile uint32_t g_rt_ticks; static uint32_t g_rt_lastfc; static volatile int g_rt_on, g_rt_done;
static uint64_t g_rt_start_us, g_rt_end_us;
static uint32_t g_rt_tapn, g_rt_tapt0, g_rt_wp_tick;
static uint32_t g_rt_area0; static int g_rt_seen16, g_rt_invalid; static uint32_t g_rt_ready, g_rt_wait_ticks, g_rt_stuck, g_rt_wp, g_rt_jump_end, g_rt_stopped;
static const char *g_rt_why = "-"; static float g_rt_anchor[3];
static uint32_t rt_rd32(uint32_t va) { uint32_t v; memcpy(&v, g_mem + va, 4); return v; }
static int rt_fast_load(void) {
#ifdef SA2V_HAVE_FASTLOAD
    extern int sa2v_fast_load; return sa2v_fast_load;
#else
    return -1;   /* not built in: unknown */
#endif
}
static int rt_player(float pos[3], int *act) {   /* player 1 position and action; 0 when there is no player object */
    const uint32_t e = rt_rd32(RT_PLAYER1);
    if (e < SA2V_WINDOW_LO || e + 0x20u >= SA2V_WINDOW_HI) return 0;
    memcpy(pos, g_mem + e + 0x14u, 12); if (act) *act = g_mem[e];
    return 1;
}
static void rt_invalid(const char *why, const float *pos) {
    if (g_rt_invalid) return;
    g_rt_invalid = 1; g_rt_why = why;
    lg("ROUTE INVALID why=%s at tick %u pos %.0f %.0f %.0f waypoint %u: this run must not be counted", why, g_rt_ticks, pos[0], pos[1], pos[2], g_rt_wp);
}
/* route 3: left stick toward waypoint g_rt_wp in camera space (forward = camera point -> camera target, ground plane) */
static void rt_steer(const float p[3], sa2v_pad *o) {
    while (g_rt_wp < RT_NWP3) {   /* passed the target: its plane toward the next one (or within 40 units of it) */
        const rt_wp *w = &g_rt_tab[g_rt_wp];
        const float dx = p[0] - w->x, dz = p[2] - w->z;
        const float pr = (g_rt_wp + 1 < RT_NWP3 && g_rt_tab[g_rt_wp + 1].jump) ? 8.0f : 40.0f;   /* the waypoint before a jump one: tight, the press starts when it is passed */
        int passed = dx * dx + dz * dz < pr * pr;
        if (!passed && g_rt_wp + 1 < RT_NWP3) passed = dx * (g_rt_tab[g_rt_wp + 1].x - w->x) + dz * (g_rt_tab[g_rt_wp + 1].z - w->z) > 0;
        if (!passed) break;
        g_rt_wp++;
        if (g_rt_wp < RT_NWP3 && g_rt_tab[g_rt_wp].jump == 1) g_rt_jump_end = g_rt_ticks + 15u;
        else if (g_rt_wp < RT_NWP3 && g_rt_tab[g_rt_wp].jump >= 2) { g_rt_tapn = g_rt_tab[g_rt_wp].jump; g_rt_tapt0 = g_rt_ticks; }
        if (g_rt_wp >= RT_NWP3) g_rt_wp_tick = g_rt_ticks;
        if (g_rt_wp >= RT_NWP3) lg("ROUTE all %u waypoints passed at tick %u pos %.0f %.0f %.0f (level %d)", (unsigned)RT_NWP3, g_rt_ticks, p[0], p[1], p[2], g_rt_level);
    }
    if (g_rt_wp >= RT_NWP3) return;   /* route complete: neutral pad (known stop) */
    float cp[3], ct[3]; memcpy(cp, g_mem + RT_CAM_POS, 12); memcpy(ct, g_mem + RT_CAM_TGT, 12);
    float fx = ct[0] - cp[0], fz = ct[2] - cp[2], fl = fx * fx + fz * fz;   /* camera forward on the ground plane */
    if (fl < 1.0f) { fx = 0; fz = -1; fl = 1; }
    fl = __builtin_sqrtf(fl); fx /= fl; fz /= fl;
    float dx = g_rt_tab[g_rt_wp].x - p[0], dz = g_rt_tab[g_rt_wp].z - p[2], dl = __builtin_sqrtf(dx * dx + dz * dz);
    if (dl < 1.0f) dl = 1.0f;
    dx /= dl; dz /= dl;
    const float fwd = fx * dx + fz * dz, right = RT_RIGHT_SIGN * (fx * dz - fz * dx);
    o->ly = (int16_t)(fwd * 32767.0f); o->lx = (int16_t)(right * 32767.0f);
    if (g_rt_ticks < g_rt_jump_end) o->buttons |= XB_A;
    if (g_rt_tapn && g_rt_ticks - g_rt_tapt0 < 16u * g_rt_tapn && ((g_rt_ticks - g_rt_tapt0) & 15u) < 8u) o->buttons |= XB_A;   /* taps */
}
/* route 4: circles with wall bounce (closed loop, no buttons) */
static float g_rt4_h0, g_rt4_a[3], g_rt4_home[3]; static uint32_t g_rt4_chk; static int g_rt4_inited;
static void rt_circle(uint32_t t, const float p[3], sa2v_pad *o) {
    if (!g_rt4_inited) { g_rt4_inited = 1; g_rt4_home[0] = -30.0f; g_rt4_home[1] = 0.0f; g_rt4_home[2] = -30.0f; }
    if (t >= g_rt4_chk) {
        const float ddx = p[0] - g_rt4_a[0], ddz = p[2] - g_rt4_a[2];
        if (g_rt4_chk && ddx * ddx + ddz * ddz < 40.0f * 40.0f) g_rt4_h0 += 2.0f;
        memcpy(g_rt4_a, p, 12); g_rt4_chk = t + 90u;
    }
    float h = g_rt4_h0 + 0.03f * (float)t, dx = __builtin_sinf(h), dz = __builtin_cosf(h);
    /* stay within +-60 units of (-30, -30), the middle of the gardens (the transporters seen on the host are at (72, 28), (72, -175), (-132, 147): all further out): outside that box head for its middle */
    const float hx = g_rt4_home[0] - p[0], hz = g_rt4_home[2] - p[2];
    if (hx > 60.0f || hx < -60.0f || hz > 60.0f || hz < -60.0f) { const float hl = __builtin_sqrtf(hx * hx + hz * hz); dx = hx / hl; dz = hz / hl; }
    (void)h;
    float cp[3], ct[3]; memcpy(cp, g_mem + RT_CAM_POS, 12); memcpy(ct, g_mem + RT_CAM_TGT, 12);
    float fx = ct[0] - cp[0], fz = ct[2] - cp[2], fl = fx * fx + fz * fz;
    if (fl < 1.0f) { fx = 0; fz = -1; fl = 1; }
    fl = __builtin_sqrtf(fl); fx /= fl; fz /= fl;
    const float fwd = fx * dx + fz * dz, right = RT_RIGHT_SIGN * (fx * dz - fz * dx);
    o->ly = (int16_t)(fwd * 32767.0f); o->lx = (int16_t)(right * 32767.0f);
}
static void route_pad_at(uint32_t t, const float p[3], sa2v_pad *o) {
    if (g_bench_route == 3 || g_bench_route == 5) { rt_steer(p, o); return; }
    if (g_bench_route == 4) { rt_circle(t, p, o); return; }
    o->ly = 32767;                                                /* XInput +y = up = forward */
    if (t % 240u >= 120u && t % 240u < 135u) o->buttons |= XB_A;  /* jump */
    if (g_bench_route == 2) {
        const uint32_t c = t % 900u;
        if (c >= 450u && c < 490u) o->rx = -24000; else if (c >= 490u && c < 530u) o->rx = 24000;
    }
}
/* called with the real pad 0 already read into *out; returns 1 when the route replaced it */
static int route_poll(sa2v_pad *out) {
    if (g_rt_done) return 0;
    int16_t gs; memcpy(&gs, g_mem + RT_GAMESTATE, 2);
    const uint32_t fc = rt_rd32(RT_FRAMECOUNT);
    float pos[3] = {0, 0, 0}; int act = -1;
    const int have = rt_player(pos, &act);
    if (!g_rt_on) {
        if (gs != 16 && !g_rt_seen16) return 0;              /* menus / loading: the real pad */
        if (!g_rt_seen16) { g_rt_seen16 = 1; g_rt_lastfc = fc;
            lg("ROUTE bench_route=%d: first gameplay frame (frame %u, FrameCount %u, fast_load %d); waiting until the player is controllable", g_bench_route, g_bf_frame, fc, rt_fast_load()); }
        const uint32_t d = fc - g_rt_lastfc; g_rt_lastfc = fc;
        uint16_t st = 0; if (have) memcpy(&st, g_mem + rt_rd32(RT_PLAYER1) + 4u, 2);   /* EntityData1 +4 Status, bit 0 = on the ground */
        const int ok = gs == 16 && have && g_mem[RT_CTRL_ON] == 1 && (g_bench_route == 4 || g_mem[RT_TIMER_STOP] == 0) && (st & 1u);
        if (d <= 8u) g_rt_wait_ticks += d;
        g_rt_ready = ok ? g_rt_ready + (d <= 8u ? d : 0u) : 0u;
        if (g_rt_ready < RT_READY_TICKS) { const uint8_t q = out->quit; memset(out, 0, sizeof *out); out->connected = 1; out->quit = q; return 1; }
        g_rt_on = 1; rt_select(); g_rt_start_us = sa2v_plat_mono_us(); memcpy(g_rt_anchor, pos, 12); g_rt_area0 = rt_rd32(RT_AREA);
        lg("ROUTE bench_route=%d started: player controllable (frame %u, FrameCount %u, %u ticks after the first gameplay frame, fast_load %d, pos %.0f %.0f %.0f action %d); real pad ignored for %u ticks",
           g_bench_route, g_bf_frame, fc, g_rt_wait_ticks, rt_fast_load(), pos[0], pos[1], pos[2], act, RT_TICKS());
    } else {
        const uint32_t d = fc - g_rt_lastfc; g_rt_lastfc = fc;
        if (d <= 8u) g_rt_ticks += d;
        else if ((g_bench_route == 3 || g_bench_route == 5) && g_rt_wp >= RT_NWP3 && !g_rt_invalid) {   /* route 5 stops where the stage may still kill the idle player: a restart after the last waypoint ends the route, valid */
            g_rt_done = 1; g_rt_end_us = sa2v_plat_mono_us(); g_rt_stopped = 0;
            lg("ROUTE end: restart after the last waypoint (all %u passed at tick %u): %u ticks in %.1f s (frame %u), valid; real pad back", (unsigned)RT_NWP3, g_rt_wp_tick, g_rt_ticks, (g_rt_end_us - g_rt_start_us) / 1e6, g_bf_frame);
            return 0;
        } else rt_invalid("restart", pos);
        if (!have) rt_invalid("noplayer", pos);
        if (g_bench_route == 4 && rt_rd32(RT_AREA) != g_rt_area0) rt_invalid("area", pos);   /* a transporter */
        if (g_bench_route == 4 && gs != 16 && !g_rt_invalid) rt_invalid("menu", pos);        /* a menu / pause / loading */
        const int known_stop = gs != 16 || ((g_bench_route == 3 || g_bench_route == 5) && g_rt_wp >= RT_NWP3);
        const float ax = pos[0] - g_rt_anchor[0], ay = pos[1] - g_rt_anchor[1], az = pos[2] - g_rt_anchor[2];
        if (ax * ax + ay * ay + az * az > RT_STUCK_DIST * RT_STUCK_DIST) { memcpy(g_rt_anchor, pos, 12); g_rt_stuck = 0; }
        else if (!known_stop && g_bench_route != 4 && d <= 8u && (g_rt_stuck += d) >= RT_STUCK_TICKS) rt_invalid("stuck", pos);
        if (known_stop && gs == 16) g_rt_stopped += d <= 8u ? d : 0u;
    }
    if (g_rt_ticks >= RT_TICKS()) {
        if ((g_bench_route == 3 || g_bench_route == 5) && g_rt_wp < RT_NWP3) rt_invalid("short", pos);   /* moved, but never reached the last waypoint */
        g_rt_done = 1; g_rt_end_us = sa2v_plat_mono_us();
        lg("ROUTE end: %u ticks in %.1f s (frame %u), %s, waypoint %u/%u; real pad back", g_rt_ticks, (g_rt_end_us - g_rt_start_us) / 1e6, g_bf_frame,
           g_rt_invalid ? "INVALID" : "valid", g_rt_wp, (g_bench_route == 3 || g_bench_route == 5) ? (unsigned)RT_NWP3 : 0u);
        return 0;
    }
    const uint8_t quit = out->quit;
    memset(out, 0, sizeof *out); out->connected = 1; out->quit = quit;
    route_pad_at(g_rt_ticks, pos, out);
    return 1;
}
static void route_log(void) {   /* watchdog thread, every 5 s while the route runs (reads only) */
    int16_t gs; memcpy(&gs, g_mem + RT_GAMESTATE, 2);
    float pos[3] = {0, 0, 0}; int act = -1; rt_player(pos, &act);
    lg("ROUTE tick %u gamestate %d player1 pos %.0f %.0f %.0f action %d waypoint %u frame %u%s", g_rt_ticks, gs, pos[0], pos[1], pos[2], act, g_rt_wp, g_bf_frame, g_rt_invalid ? " INVALID" : "");
}
static void route_bench_line(void) {   /* at exit (bench_dump) */
    if (g_rt_on && !g_rt_done) route_log();
    if (!g_rt_on) { g_rt_invalid = 1; g_rt_why = "notstarted"; }
    else if (!g_rt_done) { g_rt_invalid = 1; if (!strcmp(g_rt_why, "-")) g_rt_why = "unfinished"; }
    lg("BENCH route=%d level=%d wp_tick=%u started=%d start=%.1f done=%d end=%.1f ticks=%u valid=%d why=%s wp=%u/%u stopped=%u wait=%u fast_load=%d", g_bench_route, g_rt_level, g_rt_wp_tick, g_rt_on,
       g_rt_on ? (g_rt_start_us - g_bf_t0) / 1e6 : 0.0, g_rt_done, g_rt_done ? (g_rt_end_us - g_bf_t0) / 1e6 : 0.0, g_rt_ticks, !g_rt_invalid, g_rt_why,
       g_rt_wp, (g_bench_route == 3 || g_bench_route == 5) ? (unsigned)RT_NWP3 : 0u, g_rt_stopped, g_rt_wait_ticks, rt_fast_load());
}
/* tele_tour (TEST ONLY, ce60-cctour 2026-12-05; tools/cctour/, BUILD_AND_TEST.md "Cannon's Core teleport tour"): FPS per place in a stage
 * without anyone playing. run.cfg keys (all default off / unused unless tele_tour= is given):
 *   tele_tour=X:Y:Z[:rotY][p],...   up to TOUR_MAX spots (world units; rotY in BAMS, 65536 = 360 degrees; omitted = keep; a trailing p = pin this spot)
 *   tele_tour_from=S      absolute boot second of the first spot (default 88; levels start ~83 s after boot); it also waits for GameState 16 + player 1
 *   tele_tour_dwell=S     seconds per spot (default 8), of which tele_tour_settle=S (default 2) are not counted (the camera catches up)
 *   tele_tour_hold=N      frames the position is written after a teleport (default 6; speed zeroed too)
 *   tele_tour_pin=1       write the position every frame of the spot (a spot over a pit then still measures; default 0 = the player stands by himself)
 *   tele_tour_safe=0      by default lives are kept at 99 and rings at >= 20 during the tour (a hit or a death must not end the run); 0 = off
 *   tele_tour_act=N       at each teleport also set the action byte (EntityData1 +0) to N (10 = falling; frees a player an object holds; default -1 off)
 *   tele_tour_exit=0      by default the run ends (like the watchdog) after the last spot; 0 = keep running to seconds=
 * Teleport = player 1 EntityData1 +0x14 position (as teleport_at) + CharObj2Base +0x64 Speed and +0x58 Acceleration zeroed, +0xC rotation y.
 * One line per spot: "TOUR spot i/n level L pos x y z frames N mean p50 p95 p99 fps cpu_mean wait_mean gpu_mean | restart R fell F drift D miny Y gs_other G"
 * (ms; cpu = frame interval minus the GPU waits, as BENCH cpu_mean; gpu = exact GPU busy per frame when gpu_timer=1, else 0; restart = FrameCount
 * stepped back (death / restart; a section exit loads the next level: level_changed 1) in the spot: the first one restarts the spot's clock and statistics (a clean re-measure after the re-teleport); fell = player y went 150+ units below the spot; drift = distance from the spot at its end). */
#define TOUR_MAX 24
#define TOUR_FR 2048u
static float g_tour_p[TOUR_MAX][3]; static int g_tour_rot[TOUR_MAX]; static uint8_t g_tour_spin[TOUR_MAX];
static unsigned g_tour_n, g_tour_auto, g_tour_from = 88, g_tour_dwell = 8, g_tour_settle = 2, g_tour_hold = 6; static int g_tour_pin, g_tour_safe = 1, g_tour_exit = 1, g_tour_act = -1, g_tour_twirl;
static int tour_cfg(const char *l) {   /* run.cfg line -> 1 when it is a tele_tour key */
    if (!strncmp(l, "tele_tour=", 10)) {
        const char *p = l + 10; g_tour_n = 0;
        while (*p && g_tour_n < TOUR_MAX) {
            char *e; float v[4]; int k = 0;
            while (k < 4) { v[k] = strtof(p, &e); if (e == p) break; k++; p = e; if (*p != ':') break; p++; }
            if (k >= 3) { memcpy(g_tour_p[g_tour_n], v, 12); g_tour_rot[g_tour_n] = k == 4 ? (int)v[3] : -1; g_tour_spin[g_tour_n] = *p == 'p'; g_tour_n++; }
            while (*p && *p != ',' && *p != ';') p++;
            if (*p) p++;
        }
        return 1;
    }
    if (!strncmp(l, "tele_tour_from=", 15)) { g_tour_from = (unsigned)atoi(l + 15); return 1; }
    if (!strncmp(l, "tele_tour_dwell=", 16)) { g_tour_dwell = (unsigned)atoi(l + 16); return 1; }
    if (!strncmp(l, "tele_tour_settle=", 17)) { g_tour_settle = (unsigned)atoi(l + 17); return 1; }
    if (!strncmp(l, "tele_tour_hold=", 15)) { g_tour_hold = (unsigned)atoi(l + 15); return 1; }
    if (!strncmp(l, "tele_tour_pin=", 14)) { g_tour_pin = atoi(l + 14); return 1; }
    if (!strncmp(l, "tele_tour_safe=", 15)) { g_tour_safe = atoi(l + 15); return 1; }
    if (!strncmp(l, "tele_tour_exit=", 15)) { g_tour_exit = atoi(l + 15); return 1; }
    if (!strncmp(l, "tele_tour_act=", 14)) { g_tour_act = atoi(l + 14); return 1; }
    if (!strncmp(l, "tele_tour_auto=", 15)) { int v = atoi(l + 15); g_tour_auto = (unsigned)(v < 0 ? 0 : v > TOUR_MAX ? TOUR_MAX : v); return 1; }
    if (!strncmp(l, "tele_tour_twirl=", 16)) { g_tour_twirl = atoi(l + 16); return 1; }
    return 0;
}
static struct { int state, level0, wait_gs16; unsigned i, hold, n, restarts, gs_other; uint64_t t0; uint32_t prev_fc, gpu0; float miny; uint64_t sum, sum_w; uint32_t iv[TOUR_FR]; } g_tr;
static void tour_put(unsigned i) {   /* teleport player 1 to spot i, speed zero */
    const uint32_t e = rt_rd32(RT_PLAYER1), c2 = rt_rd32(0x01DE9600u);   /* MainCharObj2[0] = CharObj2Base * */
    if (e < SA2V_WINDOW_LO || e + 0x20u >= SA2V_WINDOW_HI) return;
    memcpy(g_mem + e + 0x14u, g_tour_p[i], 12);
    if (g_tour_act >= 0 && g_tr.hold == g_tour_hold) g_mem[e] = (uint8_t)g_tour_act;   /* first write of a teleport only: lets go of an object that holds the player */
    if (g_tour_rot[i] >= 0) { const int32_t r = g_tour_rot[i]; memcpy(g_mem + e + 0x0Cu, &r, 4); }
    if (c2 >= SA2V_WINDOW_LO && c2 + 0x70u < SA2V_WINDOW_HI) memset(g_mem + c2 + 0x58u, 0, 24);   /* Acceleration, Speed (sa2v_super.c / sa2v_nmtoggles.c: Speed.x +0x64) */
}
static int tour_u32cmp(const void *x, const void *y) { const uint32_t a = *(const uint32_t *)x, b = *(const uint32_t *)y; return a < b ? -1 : a > b; }
static void tour_line(void) {
    const unsigned i = g_tr.i, n = g_tr.n < TOUR_FR ? g_tr.n : TOUR_FR;
    float p[3] = {0, 0, 0}; int act = -1; rt_player(p, &act);
    const float dx = p[0] - g_tour_p[i][0], dy = p[1] - g_tour_p[i][1], dz = p[2] - g_tour_p[i][2];
    int16_t lv; memcpy(&lv, g_mem + RT_LEVEL, 2);
    double p50 = 0, p95 = 0, p99 = 0;
    if (n) { qsort(g_tr.iv, n, sizeof g_tr.iv[0], tour_u32cmp);
             p50 = g_tr.iv[(n - 1) / 2] / 1000.0; p95 = g_tr.iv[(uint32_t)(0.95 * n + 0.999999) - 1u] / 1000.0; p99 = g_tr.iv[(uint32_t)(0.99 * n + 0.999999) - 1u] / 1000.0; }
    const double mean = g_tr.n ? g_tr.sum / 1000.0 / g_tr.n : 0.0, wmean = g_tr.n ? g_tr.sum_w / 1000.0 / g_tr.n : 0.0;
    lg("TOUR spot %u/%u level %d pos %.0f %.0f %.0f%s frames %u mean %.2f p50 %.2f p95 %.2f p99 %.2f fps %.2f cpu_mean %.2f wait_mean %.2f gpu_mean %.2f | restart %u fell %d drift %.0f miny %.0f gs_other %u act %d level_changed %d",
       i + 1, g_tour_n, lv, (double)g_tour_p[i][0], (double)g_tour_p[i][1], (double)g_tour_p[i][2], (g_tour_pin || g_tour_spin[i]) ? " pinned" : "", g_tr.n, mean, p50, p95, p99, mean > 0 ? 1000.0 / mean : 0.0,
       mean - wmean, wmean, g_tr.n ? (double)(uint32_t)(g_tr.gpu0) / 1000.0 / g_tr.n : 0.0, g_tr.restarts, g_tr.miny < g_tour_p[i][1] - 150.0f,
       (double)__builtin_sqrtf(dx * dx + dy * dy + dz * dz), (double)g_tr.miny, g_tr.gs_other, act, lv != g_tr.level0);
}
/* once per presented frame: t_us = time since app start, iv_us = this frame's interval, wait_us = its GPU waits, gpu_us = cumulative exact GPU busy (0 = none).
 * Returns 1 once when the last spot is done and tele_tour_exit is on (the caller ends the run). */
static int tour_frame(uint64_t t_us, uint32_t iv_us, uint32_t wait_us, uint32_t gpu_us) {
    static uint32_t gpu_prev, gpu_mark;
    int16_t gs; memcpy(&gs, g_mem + RT_GAMESTATE, 2);
    const uint32_t fc = rt_rd32(RT_FRAMECOUNT);
    float p[3]; int act;
    const int have = rt_player(p, &act);
    if (g_tr.state == 2) return 0;
    if (g_tr.state == 0) {
        if (t_us < (uint64_t)g_tour_from * 1000000u || gs != 16 || !have) return 0;
        if (g_tour_n == 0 && g_tour_auto > 0) {
            /* auto-sample spot 0 = start pos + (g_tour_auto - 1) spread-out solid LandTable COL centres */
            memcpy(g_tour_p[0], p, 12); g_tour_rot[0] = -1; g_tour_spin[0] = 0; g_tour_n = 1;
            const uint32_t lt = rt_rd32(0x019459DCu);
            if (g_tour_auto > 1 && lt >= SA2V_WINDOW_LO && lt + 0x18u < SA2V_WINDOW_HI) {
                uint16_t cnt = 0; memcpy(&cnt, g_mem + lt, 2);
                const uint32_t cols = rt_rd32(lt + 0x10u);
                if (cnt > 0 && cols >= SA2V_WINDOW_LO && cols + (uint32_t)cnt * 0x20u < SA2V_WINDOW_HI) {
                    static uint16_t good[2048]; unsigned ng = 0;
                    for (uint16_t k = 0; k < cnt && ng < 2048u; k++) {
                        const uint32_t a = cols + (uint32_t)k * 0x20u;
                        const uint32_t fl = rt_rd32(a + 0x1Cu);
                        float rad = 0; memcpy(&rad, g_mem + a + 0x0Cu, 4);
                        if ((fl & 1u) && rad >= 20.0f && rad < 2000.0f) good[ng++] = k;
                    }
                    const unsigned want = g_tour_auto - 1u;
                    for (unsigned j = 0; j < want && j < ng && g_tour_n < TOUR_MAX; j++) {
                        const uint16_t idx = good[(unsigned)((uint64_t)(j + 1u) * ng / (want + 1u))];
                        const uint32_t a = cols + (uint32_t)idx * 0x20u;
                        float c[3]; memcpy(c, g_mem + a, 12);
                        g_tour_p[g_tour_n][0] = c[0]; g_tour_p[g_tour_n][1] = c[1] + 15.0f; g_tour_p[g_tour_n][2] = c[2];
                        g_tour_rot[g_tour_n] = -1; g_tour_spin[g_tour_n] = 0; g_tour_n++;
                    }
                }
            }
        }
        g_tr.state = 1; g_tr.i = 0; { int16_t l0; memcpy(&l0, g_mem + RT_LEVEL, 2); g_tr.level0 = l0; }
        lg("TOUR start: %u spots (auto %u twirl %d), dwell %u s (settle %u), hold %u, pin %d, safe %d, frame %u", g_tour_n, g_tour_auto, g_tour_twirl, g_tour_dwell, g_tour_settle, g_tour_hold, g_tour_pin, g_tour_safe, g_bf_frame);
        goto begin;
    }
    if (g_tour_safe) { g_mem[0x0174B024u] = 99; int16_t r; memcpy(&r, g_mem + 0x0174B028u, 2); if (r < 20) { r = 20; memcpy(g_mem + 0x0174B028u, &r, 2); } }   /* LifeCount, RingCount[0] */
    if (fc + 20u < g_tr.prev_fc) {   /* death / restart (often of the previous spot: the death sequence outlasts it): the spot is measured again once, after reload returns to gs==16 */
        g_tr.restarts++; g_tr.hold = g_tour_hold; lg("TOUR spot %u: restart (FrameCount %u -> %u)%s", g_tr.i + 1, g_tr.prev_fc, fc, g_tr.restarts == 1 ? ", measured again" : "");
        if (g_tr.restarts == 1) { g_tr.wait_gs16 = 1; g_tr.t0 = t_us; g_tr.n = 0; g_tr.sum = g_tr.sum_w = 0; g_tr.gs_other = 0; g_tr.gpu0 = 0; gpu_mark = 0; g_tr.miny = g_tour_p[g_tr.i][1]; }
        else { g_tr.wait_gs16 = 2; }   /* Wave 52: on 2nd+ death-pit reload, pause iv/sum accumulation across gs!=16 reload frames so reload stalls don't pollute gameplay stats */
    }
    g_tr.prev_fc = fc;
    if (g_tr.wait_gs16) {
        if (gs != 16 || !have) { if (g_tr.wait_gs16 == 1) g_tr.t0 = t_us; else g_tr.gs_other++; return 0; }
        const int wmode = g_tr.wait_gs16;
        g_tr.wait_gs16 = 0; if (wmode == 1) g_tr.t0 = t_us; g_tr.hold = g_tour_hold; tour_put(g_tr.i);
        return 0;
    }
    if (gs != 16) g_tr.gs_other++;
    if (have && gs == 16 && (g_tr.hold || g_tour_pin || g_tour_spin[g_tr.i])) { tour_put(g_tr.i); if (g_tr.hold) g_tr.hold--; }
    if (have && !g_tr.hold && p[1] < g_tr.miny) g_tr.miny = p[1];   /* after the teleport (not the respawn point before a re-teleport) */
    if (t_us >= g_tr.t0 + (uint64_t)g_tour_settle * 1000000u) {
        if (!gpu_mark) { gpu_mark = 1; gpu_prev = gpu_us; }
        if (g_tr.n < TOUR_FR) g_tr.iv[g_tr.n] = iv_us;
        g_tr.n++; g_tr.sum += iv_us; g_tr.sum_w += wait_us; g_tr.gpu0 = gpu_us - gpu_prev;
    }
    if (t_us < g_tr.t0 + (uint64_t)g_tour_dwell * 1000000u) return 0;
    tour_line();
    if (++g_tr.i >= g_tour_n) { g_tr.state = 2; lg("TOUR done: %u spots, frame %u", g_tour_n, g_bf_frame); return g_tour_exit; }
begin:
    g_tr.t0 = t_us; g_tr.wait_gs16 = 0; g_tr.hold = g_tour_hold; g_tr.n = 0; g_tr.sum = g_tr.sum_w = 0; g_tr.restarts = g_tr.gs_other = 0; g_tr.gpu0 = 0; gpu_mark = 0;
    g_tr.miny = g_tour_p[g_tr.i][1]; g_tr.prev_fc = fc;
    if (have) tour_put(g_tr.i);
    return 0;
}
/* ROUTE-LOGIC-END */
/* ------------------------------------------------------------------------------------------------ input audit (docs/INPUT_AUDIT.md)
 * Every pad-0 sample the game asks for goes through pad_read_diag (all runs, real play too): it reads the real pad, lets the
 * route replace it (bench_route only), and counts per phase (pre = before the first GameState 16, level = after) what the
 * game was given: real samples with a button/trigger held or a stick outside the game's own radial dead zone (0.24 of full
 * scale, VERIFIED disassembly 0x862260 called from the XInput device class 0x863F3E), real stick drift inside the dead zone,
 * samples replaced by the route ("injected"), samples changed by sa2v_input_filter (boot_menu presses, g_in.filter_changes)
 * and drawn frames whose game-side pad struct ControllersRaw[0] (0x1A52918: +0x8 held, +0x1C/+0x1E x1/y1, +0x20/+0x22 x2/y2,
 * written by 0x77E780 every presented frame) was non-neutral, i.e. what the game itself saw, from whatever source.
 * Lines (no run.cfg key needed): "INPUT level start", up to 16 "INPUT real event" lines, "INPUT phase=..." every 10 s while a
 * level runs and at exit. boot_stage runs also log "PLAYER" (position/action/game pad) every 1 s for 60 s of level, then 5 s.
 * Hand-overs (TEST runs only: boot_stage or bench_route set): at level start and when the route ends the pad given to the game
 * stays neutral until the real pad itself reads neutral, so nothing held across a hand-over reaches the game as a press.
 * run.cfg pad_real=0 (TEST ONLY): the real pad is ignored (neutral) once the level runs: a standing run nobody can disturb. */
typedef struct { uint32_t polls, absent, active, btn, stick, drift, injected, filtered, latched, game_frames, game_active; int maxdev; } in_stat;
static in_stat g_ind[2]; static volatile int g_in_phase; static int g_in_latch, g_in_was_routed; static uint32_t g_in_events, g_in_filter0;
static const char *const g_in_phase_name[2] = {"pre", "level"};
#define IN_DZ2 ((0.24f * 32768.0f) * (0.24f * 32768.0f))   /* the game's radial dead zone, squared, in XInput units */
static int in_live(const sa2v_pad *p) {   /* would the game act on it: a button/trigger or a stick outside its dead zone */
    return p->buttons || p->lt || p->rt || (float)p->lx * p->lx + (float)p->ly * p->ly > IN_DZ2 || (float)p->rx * p->rx + (float)p->ry * p->ry > IN_DZ2;
}
static void in_neutral(sa2v_pad *o) { const uint8_t q = o->quit; memset(o, 0, sizeof *o); o->connected = 1; o->quit = q; }
static void in_game_pad(uint32_t *held, int16_t ax[4]) { *held = rt_rd32(0x01A52920u); memcpy(ax, g_mem + 0x01A52934u, 8); }
static int pad_read_diag(void *ctx, unsigned index, sa2v_pad *out) {
    const int r = sa2v_pad_platform_read(ctx, index, out);
    if (index) return r;
    int16_t gs; memcpy(&gs, g_mem + RT_GAMESTATE, 2);
    if (!g_in_phase && gs == 16) {
        g_in_phase = 1; g_in_filter0 = g_in.filter_changes;
        if (g_boot_stage >= 0 || g_bench_route) g_in_latch = 1;
        float pos[3] = {0, 0, 0}; int act = -1; rt_player(pos, &act);
        extern uint32_t sa2v_bootstage_reseeded __attribute__((weak));
        lg("INPUT level start (first GameState 16): frame %u FrameCount %u pos %.0f %.0f %.0f action %d reseeded %d; pre-level: polls %u real active %u injected %u filtered %u%s",
           g_bf_frame, rt_rd32(RT_FRAMECOUNT), pos[0], pos[1], pos[2], act, &sa2v_bootstage_reseeded ? (int)sa2v_bootstage_reseeded - 1 : -2,
           g_ind[0].polls, g_ind[0].active, g_ind[0].injected, g_in.filter_changes,
           g_in_latch ? "; pad neutral until the real pad reads neutral (test run hand-over)" : "");
    }
    in_stat *st = &g_ind[g_in_phase];
    st->polls++;
    const sa2v_pad raw = *out;
    if (!r || !raw.connected) st->absent++;
    else {
        int dev = 0; const int16_t a[4] = {raw.lx, raw.ly, raw.rx, raw.ry};
        for (int k = 0; k < 4; k++) { const int v = a[k] < 0 ? -a[k] : a[k]; if (v > dev) dev = v; }
        if (dev > st->maxdev) st->maxdev = dev;
        const int live = in_live(&raw), btn = raw.buttons || raw.lt || raw.rt;
        if (live) { st->active++; if (btn) st->btn++; else st->stick++; }
        else if (dev > 3 * 257) st->drift++;
        if (live && g_in_phase && g_in_events < 16) {
            g_in_events++;
            lg("INPUT real event %u (level, frame %u FrameCount %u): buttons 0x%04x lt %u rt %u lx %d ly %d rx %d ry %d%s", g_in_events, g_bf_frame,
               rt_rd32(RT_FRAMECOUNT), raw.buttons, raw.lt, raw.rt, raw.lx, raw.ly, raw.rx, raw.ry,
               (g_bench_route && !g_rt_done) || (!g_pad_real && g_in_phase) ? " (not given to the game)" : "");
        }
    }
    {   /* what the game saw (its pad struct from the previous presented frame) */
        uint32_t held; int16_t ax[4]; in_game_pad(&held, ax);
        st->game_frames++;
        if (held || ax[0] || ax[1] || ax[2] || ax[3]) st->game_active++;
    }
    int ret = r;
    const int routed = g_bench_route ? route_poll(out) : 0;
    if (routed) { ret = 1; if (memcmp(out, &raw, sizeof raw)) st->injected++; }
    else if (g_tour_twirl && g_tr.state == 1 && gs == 16) {
        static float tw_ang; static unsigned tw_f;
        tw_ang += 0.045f; tw_f++;
        const uint8_t q = out->quit; memset(out, 0, sizeof *out); out->connected = 1; out->quit = q;
        out->lx = (int16_t)(__builtin_cosf(tw_ang) * 28000.0f);
        out->ly = (int16_t)(__builtin_sinf(tw_ang) * 28000.0f);
        if ((tw_f % 90u) < 6u) out->buttons |= 0x1000u;   /* occasional jump tap */
        ret = 1; st->injected++;
    }
    else {
        if (g_in_was_routed) g_in_latch = 1;            /* route end -> real pad: neutral until the real pad is neutral */
        if (g_in_phase && !g_pad_real) { in_neutral(out); ret = 1; }
        else if (g_in_latch) {
            /* 2026-11-17 (captures54: the pad script's `stick` began 1.6 s before level start, the latch saw that scripted stick as a held real
             * pad and kept the game's pad neutral for the whole 25 s: nobody moved). The latch is for a HUMAN's held input across the hand-over;
             * input a pad script is driving (its commands or its stick override) is meant for the level: no latch. */
            uint8_t sx, sy;
            if (sa2v_padscript_active() || sa2v_padscript_stick(sceKernelGetProcessTimeWide() / 1000u, &sx, &sy)) g_in_latch = 0;
            else if (r && raw.connected && !in_live(&raw)) g_in_latch = 0;
            else { in_neutral(out); ret = 1; st->latched++; }
        }
    }
    g_in_was_routed = routed;
    return ret;
}
/* pad_per_tick=1 (docs/FIDELITY_TICK.md): per log window, game ticks, pad polls (frame = the game's own one per drawn frame,
 * tick = the extra ones before ticks 2..N), hardware samples queued, samples folded into another one (more samples than
 * ticks), polls without a fresh sample (fewer samples than ticks: the last one repeated), samples carried over a frame
 * (tick-count guess too high), mispredicted frames, buffer windows that were all new (samples possibly missed), largest queue */
static void padtick_log(const char *when) {
    extern int sa2v_pad_per_tick; if (!sa2v_pad_per_tick) return;
    extern sa2v_padtick sa2v_padtick_g; extern uint32_t sa2v_padtick_frame_polls, sa2v_padtick_tick_polls, sa2v_padtick_carried,
        sa2v_padtick_mispredict, sa2v_padtick_hw_reads, sa2v_padtick_hw_gaps, sa2v_frameskip_frames, sa2v_frameskip_ticks;
    static uint64_t t0; static uint32_t p[11];
    const uint64_t now = sceKernelGetProcessTimeWide();
    const sa2v_padtick *pt = &sa2v_padtick_g;
    const uint32_t c[11] = {sa2v_frameskip_frames, sa2v_frameskip_ticks, sa2v_padtick_frame_polls, sa2v_padtick_tick_polls, pt->pushed, pt->merged,
                            pt->stale, sa2v_padtick_carried, sa2v_padtick_mispredict, sa2v_padtick_hw_gaps, pt->overflow};
    const double w = t0 ? (now - t0) / 1e6 : 0.0;
    lg("PADTICK (%s, %.1f s): stage frames %u ticks %u | polls frame %u tick %u | samples %u (%.1f/s) merged %u stale %u carried %u | mispredict %u gaps %u overflow %u maxq %u",
       when, w, c[0] - p[0], c[1] - p[1], c[2] - p[2], c[3] - p[3], c[4] - p[4], w > 0 ? (c[4] - p[4]) / w : 0.0, c[5] - p[5], c[6] - p[6], c[7] - p[7],
       c[8] - p[8], c[9] - p[9], c[10] - p[10], pt->maxq);
    memcpy(p, c, sizeof p); t0 = now; (void)sa2v_padtick_hw_reads;
    { extern int sa2v_pad_thread; extern uint32_t sa2v_padthr_stat[8]; extern int sa2v_padthr_err[2];   /* sa2v_pad_vita.c (always linked in this app) */
      if (sa2v_pad_thread)
          lg("PADTHR key %d: thread create %d start %d | ring drains %u samples %u (skipped %u), fallback peeks %u, thread peeks %u | verify polls %u: peek newer than ring %u, ring newer than peek %u",
             sa2v_pad_thread, sa2v_padthr_err[0], sa2v_padthr_err[1], sa2v_padthr_stat[0], sa2v_padthr_stat[1], sa2v_padthr_stat[6], sa2v_padthr_stat[2], sa2v_padthr_stat[7], sa2v_padthr_stat[3], sa2v_padthr_stat[4], sa2v_padthr_stat[5]); }
}
static void input_log(const char *when) {   /* watchdog thread (reads only; counters may be one poll stale) */
    padtick_log(when);
    for (int ph = 0; ph < 2; ph++) {
        const in_stat *st = &g_ind[ph];
        if (ph == 0 && strcmp(when, "exit")) continue;
        lg("INPUT phase=%s (%s): polls %u absent %u | real active %u (buttons %u, stick>deadzone %u) drift %u max|axis| %d | injected %u route, %u filter | "
           "held neutral %u | game pad non-neutral %u of %u frames", g_in_phase_name[ph], when, st->polls, st->absent, st->active, st->btn, st->stick,
           st->drift, st->maxdev, st->injected, ph ? g_in.filter_changes - g_in_filter0 : (g_in_phase ? g_in_filter0 : g_in.filter_changes),
           st->latched, st->game_active, st->game_frames);
    }
}
static void player_log(void) {   /* watchdog thread, boot_stage runs: where the player is and what the game's pad struct holds */
    int16_t gs; memcpy(&gs, g_mem + RT_GAMESTATE, 2);
    float pos[3] = {0, 0, 0}; int act = -1; const int have = rt_player(pos, &act);
    uint32_t held; int16_t ax[4]; in_game_pad(&held, ax);
    extern uint32_t sa2v_frameskip_frames, sa2v_frameskip_ticks;
    lg("PLAYER FrameCount %u gamestate %d %s pos %.0f %.0f %.0f action %d | game pad held 0x%x x1 %d y1 %d x2 %d y2 %d | frame %u stage frames %u ticks %u",
       rt_rd32(RT_FRAMECOUNT), gs, have ? "player1" : "noplayer", pos[0], pos[1], pos[2], act, held, ax[0], ax[1], ax[2], ax[3], g_bf_frame,
       sa2v_frameskip_frames, sa2v_frameskip_ticks);
}
/* steady frames grouped by logic ticks run in the frame, and the slowest 1 % of frames: their ticks, waits */
static void bench_ticks(uint32_t from, uint32_t to) {
    if (to <= from) return;
    struct { uint32_t n; uint64_t iv, wt, cs, bt, ow; } b[8]; memset(b, 0, sizeof b);
    for (uint32_t i = from; i < to; i++) { const unsigned t = g_bf_tk[i] > 7u ? 7u : g_bf_tk[i]; b[t].n++; b[t].iv += g_bf_iv[i]; b[t].wt += g_bf_wt[i]; b[t].cs += g_bf_cs[i]; b[t].bt += g_bf_bt[i]; b[t].ow += g_bf_ow[i]; }
    for (unsigned t = 0; t < 8; t++) if (b[t].n)
        lg("BENCH ticks=%u%s frames=%u (%.1f%%) mean=%.2f gxm_wait=%.2f main_cs_yield_wait=%.2f other_baton_threads=%.2f main_other_waits=%.2f ms", t, t == 7 ? "+" : "", b[t].n, 100.0 * b[t].n / (to - from),
           b[t].iv / 1000.0 / b[t].n, b[t].wt / 1000.0 / b[t].n, b[t].cs / 1000.0 / b[t].n, b[t].bt / 1000.0 / b[t].n, b[t].ow / 1000.0 / b[t].n);
    const uint32_t k = to - from, nw = k / 100u ? k / 100u : 1u;   /* slowest 1 %: threshold = interval at rank k - nw */
    memcpy(g_bf_tmp, g_bf_iv + from, k * sizeof g_bf_tmp[0]); qsort(g_bf_tmp, k, sizeof g_bf_tmp[0], bench_u32cmp);
    const uint32_t thr = g_bf_tmp[k - nw];
    uint32_t n = 0, th[8] = {0}; uint64_t iv = 0, wt = 0, cs = 0, bt = 0, ow = 0;
    for (uint32_t i = from; i < to; i++) if (g_bf_iv[i] >= thr) { n++; iv += g_bf_iv[i]; wt += g_bf_wt[i]; cs += g_bf_cs[i]; bt += g_bf_bt[i]; ow += g_bf_ow[i]; th[g_bf_tk[i] > 7u ? 7u : g_bf_tk[i]]++; }
    lg("BENCH worst1%% frames=%u (>= %.1f ms) mean=%.2f gxm_wait=%.2f main_cs_yield_wait=%.2f other_baton_threads=%.2f main_other_waits=%.2f ms; ticks 0:%u 1:%u 2:%u 3:%u 4:%u 5:%u 6:%u 7+:%u", n, thr / 1000.0,
       n ? iv / 1000.0 / n : 0.0, n ? wt / 1000.0 / n : 0.0, n ? cs / 1000.0 / n : 0.0, n ? bt / 1000.0 / n : 0.0, n ? ow / 1000.0 / n : 0.0, th[0], th[1], th[2], th[3], th[4], th[5], th[6], th[7]);
}
static void bench_dump(void) {
    g_bf_stop = 1;
    const uint32_t n = g_bf_n, cold_n = g_bf_steady ? g_bf_cold_n : n;
    lg("BENCH frame statistics (bench_from=%u s; interval = Present end to Present end; wait = game thread waiting for the GXM thread/GPU; ms; low1/low01 = fps)", g_bench_from);
    bench_line("cold", &g_ba[0], 0, cold_n);
    bench_line("steady", &g_ba[1], cold_n, n);
    bench_ticks(cold_n, n);
    if (g_bench_route) route_bench_line();
    { extern void sa2v_ow_report(void (*)(const char *)) __attribute__((weak)); if (&sa2v_ow_report) sa2v_ow_report(cpu_callback_line); }
    { extern void sa2v_aud2m_report(void (*)(const char *)) __attribute__((weak)); if (&sa2v_aud2m_report) sa2v_aud2m_report(cpu_callback_line); }
    input_log("exit");
}
/* Exit sequence (2026-10-28, work/exit-hang/RESULT.md: the system froze during process teardown after a normal "EXIT watchdog").
 * Runs after the guest threads were told to park; it cannot change gameplay (the game is over). Every step is bounded, so a
 * stuck step leaves the exit exactly as before (process killed with that work still running):
 *   1. the guest main thread drops to the lowest user priority (191): a spinning main can no longer starve a same-priority
 *      thread that must finish a kernel call (a file read holding the memory card) before the process can die
 *      (attract-demo livelock, work/audio-freeze/RESULT.md section 8);
 *   2. GXM: the submission thread drains its queue, ends the open scene, waits for the GPU (sceGxmFinish) and the display
 *      queue (sceGxmDisplayQueueFinish), then stops; until now the process died with a scene open and GPU work in flight;
 *   3. audio: the mixer thread stops after its last sceAudioOutOutput and the port is released.
 * Memory blocks are not freed: the kernel frees them at exit and freeing GPU-mapped memory early adds risk, not safety.
 * gxm_thread=0 (GXM calls on the guest main thread, not the default since 2026-10-24): step 2 is skipped (logged). */
static void exit_seq(void) {
    const uint64_t t0 = sceKernelGetSystemTimeWide();
    int pr = -9, gx = -9, au = -9;
    if (g_main_thid > 0 && g_main_thid != sceKernelGetThreadId()) pr = sceKernelChangeThreadPriority(g_main_thid, 191);
    const uint64_t t1 = sceKernelGetSystemTimeWide();
    if (g_gxt) gx = sa2v_gfx_thread_exit(g_gxt, 1500000u);
    const uint64_t t2 = sceKernelGetSystemTimeWide();
    if (g_audio) au = sa2v_audio_vita_stop(200000u);
    const uint64_t t3 = sceKernelGetSystemTimeWide();
    lg("EXITSEQ main prio 191 -> %d; gxm %d (%s, %.1f ms); audio %d (%s, %.1f ms); total %.1f ms", pr, gx,
       gx == 0 ? "scene ended, GPU + display queue idle, worker stopped" : gx == 1 ? "TIMEOUT: producer lock held" : gx == 2 ? "TIMEOUT: queue not drained" :
       gx == 3 ? "TIMEOUT: GPU finish / worker stop" : g_gxt ? "no worker" : "gxm_thread off: skipped", (t2 - t1) / 1000.0, au,
       au == 0 ? "mixer stopped, port released" : au == 1 ? "TIMEOUT: mixer still running, port kept" : "no audio", (t3 - t2) / 1000.0, (t3 - t0) / 1000.0);
}
static void finish(const char *why, int code) {
    {   /* one exit: a second thread (trap during the watchdog's exit) parks; the same thread re-entering exits at once */
        static volatile SceUID owner = 0; const SceUID me = sceKernelGetThreadId(); SceUID none = 0;
        if (!__atomic_compare_exchange_n(&owner, &none, me, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            if (none == me) sceKernelExitProcess(code);
            for (;;) sceKernelDelayThread(1000000);
        } }
    g_ds_stop = 1; g_bf_stop = 1; dsamp_dump("final");   /* first: before any exit work that could fail (DSAMP tables are static, see sa2v_dsamp.c; stop BENCH so shutdown dumps don't skew low1) */
    aud2_log_flush();
    log_go_sync(why, 2000000u);   /* log_async: the queued lines first (<= 2 s), then the exit summaries synchronously as before */
    const sa2v_glue *gs = sa2v_glue_stats();
    lg("STOP  %s; lifted calls %llu thunk calls %llu import calls %u; vfs opens %u not_found %u; threads created %u",
       why, gs->lifted_calls, gs->thunk_calls, g_rt.calls, g_vfs.st.opens, g_vfs.st.not_found, g_s.created);
    { char cl[640]; sa2v_d3d9_comlive_line(&g_d3, cl, sizeof cl); lg("STOP  %s", cl); }
    { extern uint32_t sa2v_snd_heal[8]; if (sa2v_snd_heal[0] || sa2v_snd_heal[5]) lg("STOP  SNDHEAL source-voice pointer overwritten: repaired %u, not repairable %u (first bad value %#x, O+8 %#x, O+0Ch %#x, O+14h %#x)", sa2v_snd_heal[0], sa2v_snd_heal[5], sa2v_snd_heal[1], sa2v_snd_heal[2], sa2v_snd_heal[3], sa2v_snd_heal[4]); }
    lg("STOP  d3d9 setters %u redundant register/state writes %u (%.1f%%); draws %u UP %u locks %u presents %u",
       g_d3.stats.sets, g_d3.stats.sets_redundant,
       g_d3.stats.sets ? 100.0 * g_d3.stats.sets_redundant / g_d3.stats.sets : 0.0,
       g_d3.stats.draws, g_d3.stats.draws_up, g_d3.stats.locks, g_d3.stats.presents);
    if (!strcmp(g_gfx, "gxm")) { const sa2v_gxm_stats *x = sa2v_gxm_stats_get(); const char *m = NULL; uint32_t st = sa2v_gxm_status(&m);
        lg("STOP  gxm: scenes %u draws %u clears %u presents %u refused %u/%u gxm_errors %u setup_errors %u status %u %s", x->scenes, x->draws, x->clears, x->presents, x->refused_draws, x->refused_clears, x->gxm_errors, x->setup_errors, st, m ? m : "-"); }
    if (sa2v_glue_clock) { lg("PROF  time inside runtime thunks (all threads) since the reset, %u frames, top 25:", g_d3.frames - g_frames_at_prof); sa2v_glue_profile_top(prof_line, 25); }
    if (g_gxt) { char b[900]; sa2v_gfx_thread_stats_line(g_gxt, b, sizeof b); lg("STOP  %s", b); }
    { extern int sa2v_sqrt_pe, sa2v_sqrt_pe_line(char *, int); char b[200]; if (sa2v_sqrt_pe) { sa2v_sqrt_pe_line(b, sizeof b); lg("STOP  %s", b); } }
    sa2v_relax_report(cpu_callback_line);
    sa2v_ne_report(cpu_callback_line, g_d3.frames > 0 ? (double)g_d3.frames : 1.0);
    { extern void sa2v_far30_report(void (*)(const char *), double); sa2v_far30_report(cpu_callback_line, g_d3.frames > 0 ? (double)g_d3.frames : 1.0); }
    { extern void sa2v_qw1_dump(void (*)(const char *)) __attribute__((weak)); if (sa2v_qw1_dump) sa2v_qw1_dump(cpu_callback_line); }   /* QW1 line (run.cfg qw1=): per function entries / verify / mismatches */
    { extern void sa2v_cripost_report(void (*)(const char *)) __attribute__((weak)); if (sa2v_cripost_report) sa2v_cripost_report(cpu_callback_line); }   /* CRIPOST / CRIPOST2 lines (cri_post, sa2v_aud2_shim.c) */
    { extern void sa2v_qw2_dump(void (*)(const char *)) __attribute__((weak)); if (sa2v_qw2_dump) sa2v_qw2_dump(cpu_callback_line); }   /* QW2 line (run.cfg qw2=): per function entries / verify / mismatches */
    { extern void sa2v_qw3_dump(void (*)(const char *)) __attribute__((weak)); if (sa2v_qw3_dump) sa2v_qw3_dump(cpu_callback_line); }   /* QW3 line (run.cfg qw3=): per function entries / verify / mismatches */
#ifdef SA2V_HAVE_X87PROBE
    { extern void sa2v_x87probe_report(void (*)(const char *), double); sa2v_x87probe_report(cpu_callback_line, g_d3.frames > 0 ? (double)g_d3.frames : 1.0); }
#endif
    if (sa2v_cpu_callbacks_dump) sa2v_cpu_callbacks_dump(cpu_callback_line);
    if (sa2v_snd_prof_dump) sa2v_snd_prof_dump(cpu_callback_line);
    if (sa2v_obj_prof_dump) sa2v_obj_prof_dump(cpu_callback_line);
    { extern int sa2v_vj_sync_line(char *, int) __attribute__((weak)); char vb_[900]; if (sa2v_vj_sync_line && sa2v_vj_sync_line(vb_, sizeof vb_) > 70) cpu_callback_line(vb_); }   /* chao-diag: VTXSYNC per-site waits */
    { extern void sa2v_stripprof_dump(void (*sink)(const char *)) __attribute__((weak)); extern uint32_t sa2v_sp_frames_now __attribute__((weak)); if (&sa2v_sp_frames_now) sa2v_sp_frames_now = g_d3.frames; if (sa2v_stripprof_dump) sa2v_stripprof_dump(cpu_callback_line); }
    { extern unsigned sa2v_chunk_strip_cnt[8] __attribute__((weak)); extern int sa2v_chunk_strip __attribute__((weak)); if (&sa2v_chunk_strip) lg("CHUNKSTRIP key %d: fast loops %u, literal %u, verify runs %u mismatches %u skipped %u | strips %u vertices %u", sa2v_chunk_strip, sa2v_chunk_strip_cnt[0], sa2v_chunk_strip_cnt[1], sa2v_chunk_strip_cnt[2], sa2v_chunk_strip_cnt[3], sa2v_chunk_strip_cnt[4], sa2v_chunk_strip_cnt[5], sa2v_chunk_strip_cnt[6]); }
    { extern unsigned sa2v_wpf_cnt[6] __attribute__((weak)); extern int sa2v_wpf __attribute__((weak)); if (&sa2v_wpf) lg("WPF key %d: strips %u, destination lines %u, list lines %u, slot prefetches %u, weighted calls %u, frontier resets %u", sa2v_wpf, sa2v_wpf_cnt[0], sa2v_wpf_cnt[1], sa2v_wpf_cnt[2], sa2v_wpf_cnt[3], sa2v_wpf_cnt[4], sa2v_wpf_cnt[5]); }
    { extern unsigned sa2v_strip_env_cnt[8] __attribute__((weak)); extern int sa2v_strip_env __attribute__((weak)); if (&sa2v_strip_env) lg("STRIPENV key %d: fast loops %u, literal %u, verify runs %u mismatches %u skipped %u | strips %u vertices %u", sa2v_strip_env, sa2v_strip_env_cnt[0], sa2v_strip_env_cnt[1], sa2v_strip_env_cnt[2], sa2v_strip_env_cnt[3], sa2v_strip_env_cnt[4], sa2v_strip_env_cnt[5], sa2v_strip_env_cnt[6]); }
    { extern unsigned sa2v_cpk_slot_cnt[12] __attribute__((weak)); extern int sa2v_cpk_slot __attribute__((weak)); if (&sa2v_cpk_slot) { const unsigned *c = sa2v_cpk_slot_cnt; lg("CPKSLOT key %d: calls %u compact %u chunk_merge-pending %u refused %u (small %u big %u) verify ok %u bad %u glob_bad %u | expanded %u unique %u", sa2v_cpk_slot, c[0], c[1], c[2], c[3], c[9], c[10], c[4], c[5], c[6], c[7], c[8]); } }
    { extern uint32_t sa2v_mtxd_cnt[4][4] __attribute__((weak)); extern int sa2v_mtx_direct __attribute__((weak));
      if (&sa2v_mtxd_cnt && &sa2v_mtx_direct && (sa2v_mtx_direct & 8)) lg("MTXDIRECT mode %d | drawwrap calls %u equal %u MISMATCH %u (nan-only %u) | shadownat2 calls %u equal %u MISMATCH %u (nan-only %u) | sortdisp calls %u equal %u MISMATCH %u (nan-only %u)", sa2v_mtx_direct,
         sa2v_mtxd_cnt[0][0], sa2v_mtxd_cnt[0][1], sa2v_mtxd_cnt[0][2], sa2v_mtxd_cnt[0][3], sa2v_mtxd_cnt[1][0], sa2v_mtxd_cnt[1][1], sa2v_mtxd_cnt[1][2], sa2v_mtxd_cnt[1][3], sa2v_mtxd_cnt[2][0], sa2v_mtxd_cnt[2][1], sa2v_mtxd_cnt[2][2], sa2v_mtxd_cnt[2][3]); }
    { extern unsigned sa2v_shadow570_cnt[4] __attribute__((weak)), sa2v_shadow520_cnt[2] __attribute__((weak)), sa2v_shadow520_vf[3] __attribute__((weak));
      if (sa2v_shadow570_cnt && sa2v_shadow520_cnt && sa2v_shadow520_vf) lg("SHADOWNAT 0x42E570 native calls %u strips %u vertices %u | 0x42E520 native calls %u vertices %u, verify %u mismatches %u skipped %u", sa2v_shadow570_cnt[0], sa2v_shadow570_cnt[1], sa2v_shadow570_cnt[2], sa2v_shadow520_cnt[0], sa2v_shadow520_cnt[1], sa2v_shadow520_vf[0], sa2v_shadow520_vf[1], sa2v_shadow520_vf[2]); }
    { extern void sa2v_chunkfuse_dump(void (*sink)(const char *)) __attribute__((weak)); if (sa2v_chunkfuse_dump) sa2v_chunkfuse_dump(cpu_callback_line); }   /* CHUNKFUSE lines (run.cfg chunk_fuse=1|2) */
    { extern void sa2v_cpk_cache_dump(void (*)(const char *)); sa2v_cpk_cache_dump(cpu_callback_line); }
    { extern void sa2v_cpk_idx_dump(void (*)(const char *)); sa2v_cpk_idx_dump(cpu_callback_line); }   /* CPKIDX line */
    { extern void sa2v_gcuv_dump(void (*)(const char *)); sa2v_gcuv_dump(cpu_callback_line); }   /* GCUV line */
    { extern void sa2v_mbk_ceil_dump(void (*)(const char *)); sa2v_mbk_ceil_dump(cpu_callback_line); }   /* MBKC line (TEST ONLY probe) */
    { extern int sa2v_mbake; extern void sa2v_mbake_report(void (*)(const char *)); if (sa2v_mbake) sa2v_mbake_report(cpu_callback_line); }   /* MBAKE lines (ce60-mbake) */
    { extern void sa2v_elight_dump(void (*)(const char *)); sa2v_elight_dump(cpu_callback_line); }   /* ELIGHT line */
    { extern void sa2v_smallnat_dump(void (*)(const char *)) __attribute__((weak)); if (sa2v_smallnat_dump) sa2v_smallnat_dump(cpu_callback_line); }   /* SMALLNAT line (run.cfg small_nat=) */
    { extern void sa2v_uvs_fast_dump(void (*)(const char *)); sa2v_uvs_fast_dump(cpu_callback_line); }   /* UVSFAST line */   /* CPKCACHE line */
    { extern unsigned sa2v_cpk_fast_cnt[4]; extern int sa2v_cpk_fast; lg("CPKFAST key %d: fast lookups %u, verify runs %u, mismatches %u", sa2v_cpk_fast, sa2v_cpk_fast_cnt[0], sa2v_cpk_fast_cnt[1], sa2v_cpk_fast_cnt[2]); }
    { extern unsigned sa2v_strip_fuse_cnt[10]; extern int sa2v_strip_fuse; lg("STRIPFUSE key %d: fused calls %u, verify runs %u, mismatches %u, verify skipped %u (base0 %u, list-scan %u, vsize %u, window %u, alloc %u)", sa2v_strip_fuse, sa2v_strip_fuse_cnt[0], sa2v_strip_fuse_cnt[1], sa2v_strip_fuse_cnt[2], sa2v_strip_fuse_cnt[3], sa2v_strip_fuse_cnt[4], sa2v_strip_fuse_cnt[5], sa2v_strip_fuse_cnt[6], sa2v_strip_fuse_cnt[7], sa2v_strip_fuse_cnt[8]); }
    { extern unsigned sa2v_mm_fast_cnt[4]; extern int sa2v_mm_fast; lg("MMFAST key %d: fast copies %u, verify runs %u, mismatches %u", sa2v_mm_fast, sa2v_mm_fast_cnt[0], sa2v_mm_fast_cnt[1], sa2v_mm_fast_cnt[2]); }
    { extern unsigned sa2v_strip_inl_cnt[6]; extern int sa2v_strip_inl;
      lg("STRIPINL key %d: inline strip starts %u, verify runs %u, mismatches %u, verify skipped %u, inline memmoves %u",
         sa2v_strip_inl, sa2v_strip_inl_cnt[0], sa2v_strip_inl_cnt[1], sa2v_strip_inl_cnt[2], sa2v_strip_inl_cnt[3], sa2v_strip_inl_cnt[4]); }
    if (sa2v_lock_prof_dump) sa2v_lock_prof_dump(cpu_callback_line);
#ifdef SA2V_AUD2_TRACE
    sa2v_aud2_trace_dump(cpu_callback_line);
#endif
    if (sa2v_sonic_prof_dump) sa2v_sonic_prof_dump(cpu_callback_line);
    { extern void sa2v_chunkdraw_prof_dump(void (*)(const char *)); sa2v_chunkdraw_prof_dump(cpu_callback_line); }
    sa2v_abl_finish();                 /* live A/B: partial summary when the run ended before the plan (nothing otherwise) */
    if (sa2v_d3d9_fe_fast) { char b[200]; sa2v_d3d9_fe_fast_line(b, sizeof b); lg("STOP  %s", b); }   /* run.cfg d3d_fe_fast=1|2 (docs/FE_PERDRAW.md) */
    if (g_pmerge || sa2v_d3d9_pmerge) { char b[400]; sa2v_d3d9_pmerge_line(b, sizeof b); lg("STOP  %s", b); }
    { extern uint32_t sa2v_gfx_up_inplace_n[4], sa2v_gfx_job_up_n[8]; if (sa2v_gfx_job_up_n[0] | sa2v_gfx_job_up_n[1]) { char b[700]; sa2v_d3d9_fe_job_line(b, sizeof b); lg("STOP  %s", b); lg("STOP  UPINPLACE draws %u bytes %u | arenas granted %u refused %u guard-waits %u", sa2v_gfx_up_inplace_n[0], sa2v_gfx_up_inplace_n[1], sa2v_gfx_job_up_n[0], sa2v_gfx_job_up_n[1], sa2v_gfx_job_up_n[7]); } }   /* native-mt E / F */   /* run.cfg particle_merge=1|2 (docs/PMERGE.md) */
    { extern void sa2v_trignat_dump(void (*)(const char *)) __attribute__((weak)); if (sa2v_trignat_dump) sa2v_trignat_dump(cpu_callback_line); }
    { extern void sa2v_camglue_dump(void (*)(const char *)) __attribute__((weak)); if (sa2v_camglue_dump) sa2v_camglue_dump(cpu_callback_line); }   /* CAMGLUE line (run.cfg cam_glue=1|2) */   /* TRIGNAT line (run.cfg trig_nat=1|2) */
    { extern void sa2v_randnat_dump(void (*)(const char *)) __attribute__((weak)); if (sa2v_randnat_dump) sa2v_randnat_dump(cpu_callback_line); }
    { extern void sa2v_gunsparks_dump(void (*)(const char *)) __attribute__((weak)); if (sa2v_gunsparks_dump) sa2v_gunsparks_dump(cpu_callback_line); }   /* SPARKS line (gun board sparks, sa2v_gunsparks.c) */   /* RANDNAT line (run.cfg rand_nat=1|2) */
    { extern void sa2v_stripfast_dump(void (*)(const char *)) __attribute__((weak)); if (sa2v_stripfast_dump) sa2v_stripfast_dump(cpu_callback_line); }   /* STRIPFAST line (run.cfg strip_fast=1|2) */
    { extern void sa2v_chaomesh_dump(void (*)(const char *)) __attribute__((weak)); if (sa2v_chaomesh_dump) sa2v_chaomesh_dump(cpu_callback_line); }
    { extern void sa2v_chaodw_dump(void (*)(const char *)) __attribute__((weak)); if (sa2v_chaodw_dump) sa2v_chaodw_dump(cpu_callback_line); }   /* CHAODW line (run.cfg chao_dw=1|2) */   /* CHAOMESH line (run.cfg chao_mesh=1|2, chao_mesh_gx=1) */
    { extern void sa2v_chaocmemo_dump(void (*)(const char *)) __attribute__((weak)); if (sa2v_chaocmemo_dump) sa2v_chaocmemo_dump(cpu_callback_line); }   /* CHAOCMEMO line (run.cfg chao_cmemo=1|2) */
    { extern void sa2v_objnat_dump(void (*)(const char *)) __attribute__((weak)); if (sa2v_objnat_dump) sa2v_objnat_dump(cpu_callback_line); }   /* OBJNATV line (run.cfg obj_nat=12) */
    { extern void sa2v_dcnat_dump(void (*)(const char *)) __attribute__((weak)); if (sa2v_dcnat_dump) sa2v_dcnat_dump(cpu_callback_line); }   /* DCNATV line (run.cfg dc_nat=63) */
    { extern void sa2v_stagenat_dump(void (*)(const char *)) __attribute__((weak)); if (sa2v_stagenat_dump) sa2v_stagenat_dump(cpu_callback_line); }   /* STAGENATV line (run.cfg stage_nat=255) */
    { extern void sa2v_partnat_dump(void (*)(const char *)) __attribute__((weak)); if (sa2v_partnat_dump) sa2v_partnat_dump(cpu_callback_line); }   /* PARTNAT line (run.cfg particle_nat=1|2) */
    { extern void sa2v_dljob_dump(void (*)(const char *)) __attribute__((weak)); if (sa2v_dljob_dump) sa2v_dljob_dump(cpu_callback_line); }
    { extern void sa2v_skj_dump(void (*)(const char *)) __attribute__((weak)); if (sa2v_skj_dump) sa2v_skj_dump(cpu_callback_line); }
    { extern void sa2v_nskin_dump(void (*)(const char *)) __attribute__((weak)); if (sa2v_nskin_dump) sa2v_nskin_dump(cpu_callback_line); }   /* NSKIN lines (run.cfg ne_skin / nskin_prof) */   /* SKINJOB line (run.cfg skin_job=1|2) */
    { extern void sa2v_colljob_dump(void (*)(const char *)) __attribute__((weak)); if (sa2v_colljob_dump) sa2v_colljob_dump(cpu_callback_line); }   /* COLLJOB line (run.cfg coll_job=1|2|3) */   /* DLJOB line (run.cfg dl_job=1|2|3) */
    { extern void sa2v_partbatch_dump(void (*)(const char *)) __attribute__((weak)); if (sa2v_partbatch_dump) sa2v_partbatch_dump(cpu_callback_line); }   /* PARTBATCH line (run.cfg part_batch=1|2) */
    { extern void sa2v_collresp2_dump(void (*)(const char *)) __attribute__((weak)); if (sa2v_collresp2_dump) sa2v_collresp2_dump(cpu_callback_line); }   /* COLLRESP2 line (run.cfg coll_resp2=1|2) */
    { extern int sa2v_rskip_line(char *, int) __attribute__((weak)); char b_[400]; if (sa2v_rskip_line && sa2v_rskip_line(b_, sizeof b_) > 0) lg("%s", b_); }   /* RSKIP line (run.cfg coll_rskip=1|2) */
    { extern void sa2v_golemcoll_dump(void (*)(const char *)) __attribute__((weak)); if (sa2v_golemcoll_dump) sa2v_golemcoll_dump(cpu_callback_line); }   /* GOLEMCOLL line (run.cfg golem_coll=1|2) */
    { extern void sa2v_wjfly_dump(void (*)(const char *)) __attribute__((weak)); if (sa2v_wjfly_dump) sa2v_wjfly_dump(cpu_callback_line); }   /* WJFLY line (run.cfg wj_fly=1|2) */
    { extern void sa2v_gffly_dump(void (*)(const char *)) __attribute__((weak)); if (sa2v_gffly_dump) sa2v_gffly_dump(cpu_callback_line); }   /* GFFLY line (run.cfg gf_fly=1|2) */
    { extern void sa2v_hunt_dump(void (*)(const char *)) __attribute__((weak)); if (sa2v_hunt_dump) sa2v_hunt_dump(cpu_callback_line); }   /* HUNT line (run.cfg hunt=1|2) */
    { extern void sa2v_fastnat_dump(void (*)(const char *)) __attribute__((weak)); if (sa2v_fastnat_dump) sa2v_fastnat_dump(cpu_callback_line); }   /* FASTNAT line (run.cfg fastnat=1|2) */
    { extern void sa2v_meshpf_dump(void (*)(const char *)) __attribute__((weak)); if (sa2v_meshpf_dump) sa2v_meshpf_dump(cpu_callback_line); }   /* MESHPF line (run.cfg mesh_pf=3|7) */
    { extern void sa2v_sensorc_dump(void (*)(const char *)) __attribute__((weak)); if (sa2v_sensorc_dump) sa2v_sensorc_dump(cpu_callback_line); }   /* SENSORC line (run.cfg sensor_cache=1|2) */
    { extern void sa2v_scgen_dump(void (*)(const char *)) __attribute__((weak)); if (sa2v_scgen_dump) sa2v_scgen_dump(cpu_callback_line); }   /* SCGEN line (run.cfg sc_gen=1) */
    { extern void sa2v_perdraw_dump(void (*)(const char *)) __attribute__((weak)); if (sa2v_perdraw_dump) sa2v_perdraw_dump(cpu_callback_line); }   /* PERDRAW line (run.cfg perdraw=1|2) */
    { extern void sa2v_hunt2_dump(void (*)(const char *)) __attribute__((weak)); if (sa2v_hunt2_dump) sa2v_hunt2_dump(cpu_callback_line); }   /* HUNT2 line (run.cfg hunt2=1|2) */
    { extern void sa2v_r24x_dump(void (*)(const char *)) __attribute__((weak)); if (sa2v_r24x_dump) sa2v_r24x_dump(cpu_callback_line); }   /* R24X line (run.cfg r24x=1|2) */
    { extern void sa2v_sortdisp_dump(void (*)(const char *)) __attribute__((weak)); if (sa2v_sortdisp_dump) sa2v_sortdisp_dump(cpu_callback_line); }   /* SORTDISP line (run.cfg sort_disp=1|2) */
    { extern void sa2v_objdraw_dump(void (*)(const char *)) __attribute__((weak)); if (sa2v_objdraw_dump) sa2v_objdraw_dump(cpu_callback_line); }   /* OBJDRAW line (run.cfg obj_draw=1|2) */
    { extern void sa2v_drawwrap_dump(void (*)(const char *)) __attribute__((weak)); if (sa2v_drawwrap_dump) sa2v_drawwrap_dump(cpu_callback_line); }   /* DRAWWRAP line (run.cfg draw_wrap=1|2) */
    { extern void sa2v_chunkglue_dump(void (*)(const char *)) __attribute__((weak)); if (sa2v_chunkglue_dump) sa2v_chunkglue_dump(cpu_callback_line); }   /* CHUNKGLUE line (run.cfg chunk_glue=1|2) */
    { extern void sa2v_nrq_dump(void (*)(const char *)); extern void sa2v_nrq_dump_time(void (*)(const char *)); sa2v_nrq_dump(cpu_callback_line); sa2v_nrq_dump_time(cpu_callback_line); }   /* RQ / RQCONST lines (run.cfg rq_const= / rq_up= / rq_stat=) */
    { extern void sa2v_dlobj_dump(void (*)(const char *)) __attribute__((weak)); if (sa2v_dlobj_dump) sa2v_dlobj_dump(cpu_callback_line); }   /* DLOBJ line (run.cfg dl_obj=1|2) */
    { extern int sa2v_snd_pin, sa2v_snd_pin_now, sa2v_snd_pin_prio; extern uint32_t sa2v_snd_pin_changes; lg("STOP  SNDPIN snd_pin %d (applied %d, prio %d), changes %u", sa2v_snd_pin, sa2v_snd_pin_now, sa2v_snd_pin_prio, (unsigned)sa2v_snd_pin_changes); }
    { extern void sa2v_c290prof_line(char *, int) __attribute__((weak)); if (sa2v_c290prof_line) { char b[700]; sa2v_c290prof_line(b, sizeof b); lg("STOP  %s", b); } }   /* C290PROF line (diag build SA2V_CE40_PROF) */
    { extern void sa2v_ce40prof_line(char *, int) __attribute__((weak)); if (sa2v_ce40prof_line) { char b[900]; sa2v_ce40prof_line(b, sizeof b); lg("STOP  %s", b); } }   /* CE40PROF line (diag build SA2V_CE40_PROF) */
    { extern void sa2v_ce40memo_line(char *, int) __attribute__((weak)); if (sa2v_ce40memo_line) { char b[200]; sa2v_ce40memo_line(b, sizeof b); lg("STOP  %s", b); } }   /* CE40MEMO line (run.cfg ce40_memo=1|2) */
    { extern void sa2v_collax_line(char *, int) __attribute__((weak)); if (sa2v_collax_line) { char b[400]; sa2v_collax_line(b, sizeof b); lg("STOP  %s", b); } }   /* COLLAX line (run.cfg coll_ax=1|2) */
    { extern int sa2v_wq_line(char *, int) __attribute__((weak)); if (sa2v_wq_line) { char b[400]; if (sa2v_wq_line(b, sizeof b) > 0) lg("STOP  %s", b); } }   /* WQLINE (run.cfg wq=) */
    { extern int sa2v_setidx_line(char *, int) __attribute__((weak)); if (sa2v_setidx_line) { char b[260]; if (sa2v_setidx_line(b, sizeof b) > 0) lg("STOP  %s", b); } }   /* SETIDX line (run.cfg set_nat bit 2; bit 4 = verify) */
    { extern int sa2v_camfloat_line(char *, int) __attribute__((weak)); if (sa2v_camfloat_line) { char b[260]; if (sa2v_camfloat_line(b, sizeof b) > 0) lg("STOP  %s", b); } }   /* CAMFLOAT line (run.cfg cam_nat bit 8; bit 16 = verify) */
    sa2v_vj_dump(cpu_callback_line);   /* (also the VTXPOOL line with vtx_pool>=1)  VTXJOB line (run.cfg vtx_jobs=1; nothing when off) */
    { extern void sa2v_dfj_dump(void (*)(const char *)); sa2v_dfj_dump(cpu_callback_line); }
    { extern void sa2v_chao_dcache_dump(void (*)(const char *)); sa2v_chao_dcache_dump(cpu_callback_line); }
    { extern void sa2v_f48_dump(void (*)(const char *)); sa2v_f48_dump(cpu_callback_line); }   /* F48 line (run.cfg coll_tri=1|2|3) */
    { extern void sa2v_chaowalk_dump(void (*)(const char *)); sa2v_chaowalk_dump(cpu_callback_line); }
    { extern void sa2v_skelprof_dump(void (*)(const char *)) __attribute__((weak)); if (&sa2v_skelprof_dump) sa2v_skelprof_dump(cpu_callback_line); }   /* WALK line (run.cfg chao_walker=1|2|3; nothing when off) */   /* CHAODC line (run.cfg chao_dcache=1|2; nothing when off) */   /* DEFORMJOB line (run.cfg deform_job=1|2; nothing when off) */
    { extern void sa2v_chunkpkt_dump(void (*)(const char *)); sa2v_chunkpkt_dump(cpu_callback_line); }
    { extern void sa2v_cpk_e750_dump(void (*)(const char *)) __attribute__((weak)); if (sa2v_cpk_e750_dump) sa2v_cpk_e750_dump(cpu_callback_line); }   /* CPKE750 line */   /* CHUNKDRAW CHUNKPKT line (chunkdraw bit 131072: built == taken, lost 0; zeros when unused) */
    { extern void sa2v_nce_dump(void (*)(const char *)) __attribute__((weak)); if (sa2v_nce_dump) sa2v_nce_dump(cpu_callback_line); }   /* NCE line (run.cfg nce=) */   { extern void sa2v_ncx_ov_dump(void (*)(const char *)) __attribute__((weak)); if (sa2v_ncx_ov_dump) sa2v_ncx_ov_dump(cpu_callback_line); }   /* NCXFAST line (run.cfg ncx_ovf=) */
    { extern void sa2v_pkt_report(void (*)(const char *)); sa2v_pkt_report(cpu_callback_line); }
    { extern void sa2v_lp_report(void (*)(const char *)); sa2v_lp_report(cpu_callback_line); }
    { extern void sa2v_lf_report(void (*)(const char *)); sa2v_lf_report(cpu_callback_line); }   /* LF line (land_fold: models native/folded, verify deltas) */
    { extern int sa2v_lst_line(char *, int) __attribute__((weak)); char nb[640]; if (sa2v_lst_line) { sa2v_lst_line(nb, sizeof nb); cpu_callback_line(nb); } }   /* LSTSEL line (lst_sel, lst_dev) */
    { extern int sa2v_lst_dev_line(char *, int) __attribute__((weak)); char nb[560]; if (sa2v_lst_dev_line) { sa2v_lst_dev_line(nb, sizeof nb); cpu_callback_line(nb); } }   /* LSTDEV line (lst_dev) */
    { extern int sa2v_lfa_line(char *, int, int) __attribute__((weak)); char nb[560]; if (sa2v_lfa_line) { sa2v_lfa_line(nb, sizeof nb, 0); cpu_callback_line(nb); sa2v_lfa_line(nb, sizeof nb, 1); cpu_callback_line(nb); } }   /* LSTFA + LSTFAT lines (lst_fa) */
    { extern int sa2v_nland_line(char *, int); char nb[160]; sa2v_nland_line(nb, sizeof nb); cpu_callback_line(nb); }
    { extern int sa2v_nll_line(char *, int); char nb[200]; sa2v_nll_line(nb, sizeof nb); cpu_callback_line(nb); }   /* NLL line (nl_light) */
    { extern int sa2v_nlw_line(char *, int); char nb[200]; sa2v_nlw_line(nb, sizeof nb); cpu_callback_line(nb); }
    { extern int sa2v_land_mt; extern int sa2v_lmt_line(char *, int); if (sa2v_land_mt) { static char lm[1400]; const int n = sa2v_lmt_line(lm, sizeof lm); for (int o = 0; o < n && o < (int)sizeof lm; o += 520) { char c[540]; snprintf(c, sizeof c, "%s%.520s", o ? "LANDMT+ " : "", lm + o); cpu_callback_line(c); } } } { extern int sa2v_land_bake; extern int sa2v_lbk_v2_line(char *, int); if (sa2v_land_bake) { char v2l[400]; sa2v_lbk_v2_line(v2l, sizeof v2l); cpu_callback_line(v2l); } }   /* RV2N line (Renderer V2 direct runs) */ { extern int sa2v_rv2n_gc; extern int sa2v_d3d9_gc_line(char *, int); if (sa2v_rv2n_gc) { char gl[480]; sa2v_d3d9_gc_line(gl, sizeof gl); cpu_callback_line(gl); { extern int sa2v_rv2n_gc_prof; extern int sa2v_d3d9_gcp_line(char *, int, int); if (sa2v_rv2n_gc_prof) { char gp[520]; for (int q = 0; q < 2; q++) { sa2v_d3d9_gcp_line(gp, sizeof gp, q); cpu_callback_line(gp); } } } } }   /* RV2NGC line (stagec-pr1) */ { extern int sa2v_run_tex, sa2v_rv2n_b; extern uint32_t sa2v_gfx_runx_n[4], sa2v_gfx_run_n[3]; if (sa2v_run_tex || sa2v_rv2n_b) { char rl[240];
      snprintf(rl, sizeof rl, "RUNX run_tex %d rv2n_b %d: ext items %u eligible %u worker ext %u with texture %u | runs %u appended %u worker items %u", sa2v_run_tex, sa2v_rv2n_b,
               sa2v_gfx_runx_n[0], sa2v_gfx_runx_n[1], sa2v_gfx_runx_n[2], sa2v_gfx_runx_n[3], sa2v_gfx_run_n[0], sa2v_gfx_run_n[1], sa2v_gfx_run_n[2]); cpu_callback_line(rl); } }   /* RUNX line (ce60-mechgpu run_tex) */
    { extern int sa2v_land_bake; extern int sa2v_lbk_line(char *, int); static char lb[5200]; if (sa2v_land_bake) { const int n = sa2v_lbk_line(lb, sizeof lb); for (int o = 0; o < n && o < (int)sizeof lb; o += 520) { char c[540]; snprintf(c, sizeof c, "%s%.520s", o ? "LBK+ " : "", lb + o); cpu_callback_line(c); } } }   /* lg() keeps 600 bytes a line */   /* LBK line (land_bake) */   /* NLW line (nl_walk) */
    { extern int sa2v_nlt_line(char *, int); char nb[1600]; sa2v_nlt_line(nb, sizeof nb); for (char *p = nb, *e; p && *p; p = e ? e + 1 : NULL) { e = strchr(p, '\n'); if (e) *e = 0; cpu_callback_line(p); } }   /* NLT line (nl_time timer split) */   /* NLAND line (native land step 1) */
    { extern int sa2v_chunkdraw_mode; extern void sa2v_cull_report(void (*)(const char *)); if ((sa2v_chunkdraw_mode & 524288) || g_cdw_cull > 0) sa2v_cull_report(cpu_callback_line); }   /* CULL line (cdw_cull / chunkdraw bit 524288, mdraw) */
    { extern void sa2v_ln3_report(void (*)(const char *)); sa2v_ln3_report(cpu_callback_line); } { extern void sa2v_pkl_report(void (*)(const char *)); sa2v_pkl_report(cpu_callback_line); } { extern void sa2v_rpk_report(void (*)(const char *)); sa2v_rpk_report(cpu_callback_line); }   /* LN3 line (land_nat3: models native/refused, texture audit, verify mismatches) */   /* LP line (chunkdraw bit 1048576, land pre-resolve; zeros when unused) */   /* PKT line (chunkdraw bit 65536; zeros when unused) */   /* run.cfg chunkdraw_prof=N (nothing when 0) */
    if (g_prof_from) samp_dump();
    if (g_prof_from) {   /* how long each guest thread held the baton since the reset (only one runs at a time) */
        if (g_parallel) lg("PROF  parallel thread: %u baton re-entries, %u leaves", sa2v_glue_par_enters, sa2v_glue_par_leaves);
        lg("PROF  idle since the reset: %.1f ms all guest threads blocked, %.1f ms waiting for native sections", g_s.idle_real_us / 1000.0, g_s.idle_native_us / 1000.0);
        lg("PROF  CPU time per guest thread since the reset (thread, start, real start, state, ms, times scheduled, suspend count):");
        for (unsigned i = 0; i < SA2V_MAX_THREADS; i++) { const sa2v_sthread *t = &g_s.t[i];
            if (t->state != SA2V_TS_FREE && (t->run_us || t->runs))
            { uint32_t real = t->start == 0x828a50u && t->param ? sa2v_rd32(&g_rt, t->param + 0x54) : t->start;   /* CRT _threadstartex: ptd->_initaddr */
                lg("PROF  thread %2u start %#9x real %#9x state %u %10.1f ms %8u runs susp %u", i, t->start, real, t->state, t->run_us / 1000.0, t->runs, t->susp); } }
    }
    if (!strcmp(g_gfx, "gxm")) bench_dump();
    dump_ring(why);
    { extern volatile int sa2v_glue_halt; extern volatile uint8_t sa2v_preempt_flag;
      sa2v_glue_halt = 1; sa2v_preempt_flag = 1;          /* park the guest threads before exiting (see sa2v_glue.c) */
      sceKernelDelayThread(300000); }
    if (g_exit_seq) exit_seq();
    { extern int sa2v_pgo_dump(void (*)(const char *)); extern int sa2v_pgo_dump_key; if (sa2v_pgo_dump_key) { sa2v_pgo_dump(cpu_callback_line); log_go_sync("pgo", 2000000u); } }   /* PGO counters (stub unless SA2V_PGO=generate) */
    lg("EXIT  %s", why);
    if (g_log_fd >= 0) { sceIoClose(g_log_fd); g_log_fd = -1; }
    sceKernelExitProcess(code);
}
static void on_trap(sa2v_rt *rt) { lg("TRAP  %s (slot %u)", rt->trap_msg, rt->trap_slot); finish("runtime trap", 3); }
static void on_exit_cb(sa2v_rt *rt) { lg("INFO  guest ExitProcess(%u)", rt->exit_code); finish("guest ExitProcess", 0); }
void sa2v_glue_fatal(const char *msg) { lg("TRAP  glue: %s", msg); finish("glue trap", 3); }

/* file backend that logs every open/stat the guest makes (so the game files the start-up needs are known) */
static sa2v_fsb g_fsb; static int g_vfs_log_n;   /* file-open log: first 60 opens, then failures only (each lg() costs an open/write/close on the card) */
/* dips3: time spent in the card backend by kind (0 stat, 1 open, 2 list), read by files.c (OPENSLOW) and the OPENPROF line */
uint32_t sa2v_fsbtm_n[3]; uint64_t sa2v_fsbtm_us[3];
void sa2v_files_log(const char *line) { lg("%s", line); }
extern volatile uint32_t sa2v_game_io_seq; extern volatile int32_t sa2v_game_io_busy;   /* sa2v_files.c: the shader prefetch waits while these move */
static inline void fsb_busy(int d) { if (d > 0) __sync_fetch_and_add(&sa2v_game_io_busy, 1); else __sync_fetch_and_sub(&sa2v_game_io_busy, 1); sa2v_game_io_seq++; }
static void fsbtm_add(int k, uint64_t t0) { __atomic_add_fetch(&sa2v_fsbtm_n[k], 1u, __ATOMIC_RELAXED); __atomic_add_fetch(&sa2v_fsbtm_us[k], sa2v_plat_mono_us() - t0, __ATOMIC_RELAXED); }
static int fsb_list(void *c, const char *d, sa2v_fsb_list_cb cb, void *ck) { const uint64_t t0 = sa2v_plat_mono_us(); fsb_busy(1); const int r = sa2v_fsb_vita.list(c, d, cb, ck); fsb_busy(-1); fsbtm_add(2, t0); return r; }
static int fsb_open(void *c, const char *p, int fl, int *fd) { const uint64_t tm0 = sa2v_plat_mono_us(); fsb_busy(1); int r = sa2v_fsb_vita.open(c, p, fl, fd); fsb_busy(-1); fsbtm_add(1, tm0); if (g_vfs_log_n < 400 && (r || g_vfs_log_n < 60)) { g_vfs_log_n++; lg("VFS   open %s flags %d -> %d", p, fl, r); } return r; }
static int fsb_stat(void *c, const char *p, sa2v_fsb_stat *st) { const uint64_t tm0 = sa2v_plat_mono_us(); fsb_busy(1); int r = sa2v_fsb_vita.stat(c, p, st); fsb_busy(-1); fsbtm_add(0, tm0); if (g_vfs_log_n < 400 && r && !g_log_quiet) { g_vfs_log_n++; lg("VFS   stat %s -> %d", p, r); } return r; }

static uint32_t u32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static uint16_t u16(const uint8_t *p) { uint16_t v; memcpy(&v, p, 2); return v; }
static int read_at(SceUID fd, uint32_t off, void *dst, uint32_t n) {
    if (sceIoLseek(fd, off, SCE_SEEK_SET) < 0) return -1;
    uint8_t *d = dst;
    while (n) { uint32_t k = n > 1u << 20 ? 1u << 20 : n; int r = sceIoRead(fd, d, k); if (r <= 0) return -1; d += r; n -= (uint32_t)r; }
    return 0;
}
/* map the PE at 0x400000 straight from the file into the window; returns the entry VA or 0 */
static uint32_t load_pe(const char *path) {
    SceUID fd = sceIoOpen(path, SCE_O_RDONLY, 0);
    if (fd < 0) { lg("INFO  %s: open failed %#x", path, (unsigned)fd); return 0; }
    uint8_t hdr[0x1000];
    if (read_at(fd, 0, hdr, sizeof hdr)) { log_go_sync("fatal", 1000000u); lg("FATAL header read"); sceIoClose(fd); return 0; }
    uint32_t lfanew = u32(hdr + 0x3C), nsec = u16(hdr + lfanew + 6), optsz = u16(hdr + lfanew + 20), hsz = u32(hdr + lfanew + 24 + 60);
    uint32_t entry = SA2V_IMAGE_BASE + u32(hdr + lfanew + 40);
    memcpy(g_mem + SA2V_IMAGE_BASE, hdr, hsz < sizeof hdr ? hsz : sizeof hdr);
    for (uint32_t i = 0; i < nsec; i++) {
        const uint8_t *s = hdr + lfanew + 24 + optsz + 40 * i;
        uint32_t vsize = u32(s + 8), va = u32(s + 12), raw = u32(s + 16), rawptr = u32(s + 20);
        uint32_t take = raw < vsize || !vsize ? raw : vsize;
        if (SA2V_IMAGE_BASE + va + take > SA2V_IMAGE_END) { log_go_sync("fatal", 1000000u); lg("FATAL section %u beyond image window", i); sceIoClose(fd); return 0; }
        if (take && read_at(fd, rawptr, g_mem + SA2V_IMAGE_BASE + va, take)) { log_go_sync("fatal", 1000000u); lg("FATAL section %u read", i); sceIoClose(fd); return 0; }
    }
    sceIoClose(fd);
    lg("INFO  PE loaded from %s: %u sections, entry %#x", path, nsec, entry);
    { extern int sa2v_widescreen_apply(uint8_t *guest_base); extern int sa2v_ws_overlay;   /* + full-width event effects */
      extern int sa2v_ws_sky;   /* opening-event backdrop poster widened too (runtime/native/sa2v_wssky.c) */
      if (g_widescreen) { sa2v_ws_overlay = sa2v_widescreen_apply(g_mem); sa2v_ws_sky = sa2v_ws_overlay;
          lg("INFO  widescreen cutscenes: %s", sa2v_ws_overlay ? "applied" : "table not as expected, NOT applied"); } }
    return entry;
}

static int main_body(void *arg) {
    uint32_t entry = (uint32_t)(uintptr_t)arg;
    g_main_thid = sceKernelGetThreadId();   /* exit_seq lowers its priority */
    lg("INFO  guest main thread up; FPSCR=%#x (FZ=%u DN=%u)", fpscr_bits(), (fpscr_bits() >> 24) & 1, (fpscr_bits() >> 25) & 1);
    { extern void sa2v_r24x_diag(void (*)(const char *)) __attribute__((weak)); if (sa2v_r24x_diag) sa2v_r24x_diag(cpu_callback_line); }
    { extern int sa2v_nskin_selftest(char *, int) __attribute__((weak)); if (sa2v_nskin_selftest) { char b[256]; sa2v_nskin_selftest(b, sizeof b); lg("%s", b); } }   /* NSKIN selftest (native-char2: NEON flush / NaN detection on this thread's FPSCR) */   /* R24X diag + selftest lines on this (guest) thread's FPSCR (runtime/native/sa2v_r24x_diag.c) */
    uint32_t eax = sa2v_glue_run(&g_rt, 0, SA2V_MAIN_STACK_TOP - 64, entry, 0, NULL, NULL);
    lg("INFO  entry RETURNED eax=%08x", eax);
    finish("entry returned", 0);
    return 0;
}

static int preempt_ticker(SceSize a, void *p) {   /* time slices for guest threads that never call an import */
    (void)a; (void)p;
    while (!g_done) { sceKernelDelayThread(4000); sa2v_glue_preempt_request(); }
    return 0;
}

/* parallel mode (run.cfg parallel=VA): the guest thread whose real start routine is VA runs its translated code
 * without the scheduler's baton (tools/x87sem/glue/sa2v_glue.c) */
static uint32_t real_start(unsigned t) {   /* the guest start routine behind the CRT thread wrapper 0x828A50 */
    const sa2v_sthread *th = &g_s.t[t];
    return th->start == 0x828a50u && th->param ? sa2v_rd32(&g_rt, th->param + 0x54) : th->start;
}
/* sched cfg.own_place: per-thread core / priority from own_core_of= / own_prio_of= (called by the thread at go_own) */
static void own_place(unsigned t, int *core, int *prio) {
    if (t >= SA2V_MAX_THREADS) return;
    const uint32_t real = real_start(t);
    for (int i = 0; i < g_n_own_core_of; i++) if (g_own_core_of[i].va == real && g_own_core_of[i].v >= 0 && g_own_core_of[i].v <= 3) *core = g_own_core_of[i].v;
    for (int i = 0; i < g_n_own_prio_of; i++) if (g_own_prio_of[i].va == real && g_own_prio_of[i].v > 0) *prio = g_own_prio_of[i].v;
}
/* cri_own (see g_cri_own): ask the two CRI servers to become own / baton threads as the mask says. Main thread only (it is
 * guest thread 0 for the request's runtime lock); cheap: 16 slots, every 8th Present. */
static const uint32_t k_cri_va[2] = {0x7c5910u, 0x7c53f0u};
static uint32_t g_cri_req[2];
static void cri_own_tick(void) {
    if (!g_snd_core || g_cri_own < 0 || sceKernelGetThreadId() != g_main_thid) return;
    const int effective_mask = sa2v_sched_cri_own_effective_mask(g_cri_own);
    for (unsigned i = 1; i < SA2V_MAX_THREADS; i++) {
        const sa2v_sthread *t = &g_s.t[i];
        if (t->state == SA2V_TS_FREE || t->state == SA2V_TS_DONE || t->internal) continue;
        const uint32_t real = real_start(i);
        for (unsigned b = 0; b < 2; b++) if (real == k_cri_va[b]) {
            const int want = (effective_mask >> b) & 1;
            if (want != (int)t->own && sa2v_sched_request_kind(&g_s, 0, i, want, g_cri_own_core, g_cri_own_prio) == 0) g_cri_req[b]++;
        }
    }
}
static void cri_own_log(const char *why) {   /* AWAIT: audio and core-0 wait counters since the previous AWAIT line */
    static uint64_t t_prev, cs_prev, bt_prev; static uint32_t ur_prev; static int have;
    uint32_t ur = 0, dr = 0, mp = 0; sa2v_audio_vita_jitter(&ur, &dr, &mp);
    const uint64_t now = sa2v_plat_mono_us();
    const uint64_t cs = g_s.t[0].wait_us[0] + g_s.t[0].wait_us[2];
    uint64_t bt = 0; for (unsigned i = 1; i < SA2V_MAX_THREADS; i++) bt += g_s.t[i].brun_us;
    char k[96]; int n = 0; k[0] = 0;
    for (unsigned i = 1; i < SA2V_MAX_THREADS && n < 80; i++) { const sa2v_sthread *t = &g_s.t[i];
        if (t->state == SA2V_TS_FREE || t->state == SA2V_TS_DONE) continue;
        const uint32_t real = real_start(i);
        if (real == k_cri_va[0] || real == k_cri_va[1]) n += snprintf(k + n, sizeof k - n, " t%u:%s%s", i, real == k_cri_va[0] ? "adxfs" : "sofdec", t->own ? "=own" : "=baton"); }
    if (have) {
        const double sec = (now - t_prev) / 1e6;
        lg("AWAIT %s cri_own requested=%d effective=%d at %.1f s | last %.1f s: underruns +%u, main yield+CS wait %.1f ms/s, other baton threads %.1f ms/s | now%s | kind switches %u, requests adxfs %u sofdec %u, runtime lock contended %u",
           why, g_cri_own, sa2v_sched_cri_own_effective_mask(g_cri_own), (now - g_bf_t0) / 1e6, sec, ur - ur_prev, sec > 0 ? (cs - cs_prev) / 1e3 / sec : 0.0, sec > 0 ? (bt - bt_prev) / 1e3 / sec : 0.0,
           k, g_s.kind_switches, g_cri_req[0], g_cri_req[1], g_s.rl_contended);
    } else lg("AWAIT %s cri_own requested=%d effective=%d at %.1f s | underruns %u | now%s", why, g_cri_own, sa2v_sched_cri_own_effective_mask(g_cri_own), (now - g_bf_t0) / 1e6, ur, k);
    have = 1; t_prev = now; cs_prev = cs; bt_prev = bt; ur_prev = ur;
}
/* ab_live=cri_own=A/B: values 0..3 (mask above). Applied at the frame boundary; each thread switches at its next block
 * (<= ~17 ms: both servers wake at 60 Hz), inside the ab_live settle time. Not an audio-format switch: only where two CRI
 * server threads run (the audio data path, buffers and voices are untouched). */
int abl_cri_own(void *ctx, int v, int dry, const char **why) {
    (void)ctx;
    if (!g_snd_core) { *why = "needs snd_core=1 (own-core mode)"; return -1; }
    if (v < 0 || v > 3) { *why = "values 0..3 (bit 0 ADX FS server, bit 1 Sofdec server)"; return -1; }
    if (g_cri_own_core < -1 || g_cri_own_core > 3) { *why = "cri_own_core must be -1..3"; return -1; }
    if (dry) return 0;
    if (g_cri_own >= 0) cri_own_log("switch-from");
    g_cri_own = v;
    cri_own_tick();
    cri_own_log("switch-to");
    return 0;
}
static int par_thread(unsigned t) {
    if (t >= SA2V_MAX_THREADS) return 0;
    uint32_t real = real_start(t);
    if (g_snd_core) { for (int i = 0; i < g_nown; i++) if (real == g_own[i]) return 1; return 0; }
    return real == g_parallel;
}
/* function sampler (prof_from): every ~1 ms record which guest function runs now (sa2v_cur_fn, written by every
 * translated function at entry and after each call) and on which guest thread. Time a thread spends blocked in an
 * import shows under the function that called it until another thread enters a function. */
extern volatile uint32_t sa2v_cur_fn;
/* own-core mode (snd_core=1): own threads store to the same sa2v_cur_fn, so a sample is the baton thread's (t<cur>)
 * only while no own thread runs guest code (sa2v_own_guest, tools/x87sem/glue/sa2v_glue.c); otherwise it is counted
 * as overlap "o<own thread>" (sa2v_cur_fn may then be either thread's). The t samples are a subsample of the baton
 * thread (own threads run on their own timing, uncorrelated with the game tick). */
extern volatile uint8_t sa2v_own_guest[SA2V_GLUE_MAX_THREADS];
static uint32_t g_samp_ovl;
static const char *samp_tag(uint32_t key) { return (key >> 24) >= 0x80u ? "o" : "t"; }
static unsigned samp_tid(uint32_t key) { return (key >> 24) & 0x3Fu; }
#define SAMP_N 16384u
static struct { uint32_t key, n; } *g_samp;   /* pt5-native: 128 KB, allocated when the sampler first runs (run.cfg profiling), not in .bss */
static volatile int g_samp_on; static uint32_t g_samp_total, g_samp_lost;
/* DSAMP (run.cfg dsamp=1, SA2V_CPU_DISPLAY_PROFILE build): samples of the main guest thread while the display pass runs, keyed by
 * (phase, callback root, function). The period of one sample is the window's wall time / all samples. */
extern volatile unsigned sa2v_disp_ph __attribute__((weak));
extern unsigned sa2v_cpu_display_nph(void) __attribute__((weak));
extern volatile uint32_t sa2v_disp_root __attribute__((weak));
extern int sa2v_dc_on __attribute__((weak));
static uint32_t g_ds_all, g_ds_frames0; static uint64_t g_ds_t0, g_ds_t1;
/* per second: frames presented and the three functions with most samples (to see what the frame-rate dips are) */
#define SEC_MAX 240u
static struct { uint32_t frames, n, key[3], cnt[3]; } g_sec[SEC_MAX];
static unsigned g_nsec;
static struct { uint32_t key, n; } g_w[512];
/* WAIT accounting (runtime/sched: sa2v_sthread.wait_us): cumulative snapshots per second, printed as deltas at the end */
typedef struct { uint64_t run0, rl0, w0[8], own_run, own_rl; uint32_t gxt_present, gxt_space, gxt_fence; } wsnap;
static wsnap g_wsec[SEC_MAX + 1]; static wsnap g_wbase;
static void wsnap_take(wsnap *w) {
    const sa2v_sthread *t = &g_s.t[0];
    w->run0 = t->run_us; w->rl0 = t->rl_wait_us; for (int k = 0; k < 8; k++) w->w0[k] = t->wait_us[k];
    w->own_run = w->own_rl = 0;
    for (unsigned i = 1; i < SA2V_MAX_THREADS; i++) if (g_s.t[i].own) { w->own_run += g_s.t[i].run_us; w->own_rl += g_s.t[i].rl_wait_us; }
    w->gxt_present = w->gxt_space = w->gxt_fence = 0;
    if (g_gxt) { const sa2v_gfx_thread_stats *x = sa2v_gfx_thread_stats_get(g_gxt); w->gxt_present = x->wait_us_present; w->gxt_space = x->wait_us_space; w->gxt_fence = x->wait_us_fence; }
}
static void wait_line(const char *what, const wsnap *a, const wsnap *b) {
#define D(f) ((double)(b->f - a->f) / 1000.0)
    lg("WAIT  %s: main ran %.0f ms (baton), runtime-lock wait %.0f, yield %.0f, event %.0f, CS %.0f, thread %.0f, sleep %.0f, timer %.0f, multi %.0f, "
       "file I/O %.0f | gxm-thread waits present %.0f space %.0f fence %.0f | own threads ran %.0f, lock wait %.0f ms",
       what, D(run0), D(rl0), D(w0[0]), D(w0[1]), D(w0[2]), D(w0[3]), D(w0[4]), D(w0[5]), D(w0[6]), D(w0[7]),
       (double)(b->gxt_present - a->gxt_present) / 1000.0, (double)(b->gxt_space - a->gxt_space) / 1000.0, (double)(b->gxt_fence - a->gxt_fence) / 1000.0,
       D(own_run), D(own_rl));
#undef D
}
static void sec_close(void) {
    if (g_nsec >= SEC_MAX) return;
    wsnap_take(&g_wsec[g_nsec]);
    uint32_t tot = 0;
    for (unsigned i = 0; i < 512; i++) tot += g_w[i].n;
    g_sec[g_nsec].frames = g_d3.frames; g_sec[g_nsec].n = tot;
    for (unsigned r = 0; r < 3; r++) {
        unsigned best = 0; uint32_t bn = 0;
        for (unsigned i = 0; i < 512; i++) if (g_w[i].n > bn) { bn = g_w[i].n; best = i; }
        g_sec[g_nsec].key[r] = bn ? g_w[best].key : 0; g_sec[g_nsec].cnt[r] = bn;
        if (bn) g_w[best].n = 0;
    }
    memset(g_w, 0, sizeof g_w);
    g_nsec++;
}
/* samp_spike (2026-12-04, CE60 first-turn dip): per-frame sample buffers, Dekker flip (sampler: busy=1, read cur; commit: write cur, wait busy=0) */
#define SPK_N 256u
static struct { uint32_t fn, root; uint8_t tag, ph; } g_spk[2][SPK_N];
static unsigned g_spk_n[2]; static volatile unsigned g_spk_cur, g_spk_busy;
static uint32_t g_spk_frames, g_spk_all_frames, g_spk_kept, g_spk_dropped; static uint64_t g_spk_us;
static void samp_add(uint32_t key) {
    uint32_t h = (key * 2654435761u) >> 18;
    for (unsigned k = 0; k < 64; k++, h = (h + 1) & (SAMP_N - 1)) {
        if (g_samp[h].key == key && g_samp[h].n) { g_samp[h].n++; g_samp_total++; return; }
        if (!g_samp[h].n) { g_samp[h].key = key; g_samp[h].n = 1; g_samp_total++; return; }
    }
    g_samp_lost++; g_samp_total++;
}
static void spk_commit(uint32_t iv_us) {
    if (!g_samp_on || !g_samp) return;
    const unsigned c = g_spk_cur, o = c ^ 1u;
    g_spk_n[o] = 0;
    __atomic_store_n(&g_spk_cur, o, __ATOMIC_SEQ_CST);
    while (__atomic_load_n(&g_spk_busy, __ATOMIC_SEQ_CST)) { }
    const unsigned n = g_spk_n[c]; g_spk_all_frames++;
    { extern void sa2v_dc_frame(int) __attribute__((weak)); if (&sa2v_dc_frame) sa2v_dc_frame(iv_us > g_samp_spike * 1000u); }
    if (iv_us <= g_samp_spike * 1000u || g_ds_stop) { g_spk_dropped += n; return; }
    g_spk_frames++; g_spk_us += iv_us; g_spk_kept += n;
    for (unsigned i = 0; i < n; i++) {
        samp_add(g_spk[c][i].fn | ((uint32_t)g_spk[c][i].tag << 24));
        if (g_spk[c][i].ph != 0xFFu && &sa2v_dsamp_record && g_spk[c][i].ph < sa2v_cpu_display_nph()) sa2v_dsamp_record(g_spk[c][i].fn, g_spk[c][i].ph, g_spk[c][i].root, g_spk[c][i].tag);
    }
    if (g_dsamp) { const uint64_t t = sa2v_plat_mono_us(); if (!g_ds_t0) { g_ds_t0 = t - iv_us; g_ds_frames0 = g_d3.frames - 1u; } g_ds_t1 = g_ds_t0 + g_spk_us; g_ds_all += n; g_ds_frames0 = g_d3.frames - g_spk_frames; }
}
static int sampler(SceSize a, void *p) {
    (void)a; (void)p;
    uint64_t sec_end = 0;
    while (!g_done) {
        sceKernelDelayThread(1000);
        if (!g_samp_on) continue;
        if (!g_samp) { g_samp = calloc(SAMP_N, sizeof g_samp[0]); if (!g_samp) { g_samp_on = 0; continue; } }
        uint64_t now = sceKernelGetProcessTimeWide();
        if (!sec_end) sec_end = now + 1000000u;
        if (now >= sec_end) { sec_close(); sec_end += 1000000u; }
        uint32_t tag = (uint32_t)g_rt.cur & 0x3Fu;
        if (g_snd_core) {
            unsigned own = 0;
            for (unsigned t = 1; t < SA2V_GLUE_MAX_THREADS; t++) if (sa2v_own_guest[t]) { own = t; break; }
            if (own) { tag = 0x80u | own; g_samp_ovl++; }
        }
        if (g_samp_spike) {   /* spike mode: into the current frame's buffer; spk_commit (frame end, main thread) keeps or drops it */
            __atomic_store_n(&g_spk_busy, 1u, __ATOMIC_SEQ_CST);
            const unsigned c = __atomic_load_n(&g_spk_cur, __ATOMIC_SEQ_CST), n = g_spk_n[c];
            if (n < SPK_N) { g_spk[c][n].fn = sa2v_cur_fn & 0x00FFFFFFu; g_spk[c][n].tag = (uint8_t)tag;
                             g_spk[c][n].ph = (g_dsamp && &sa2v_disp_ph) ? (uint8_t)sa2v_disp_ph : 0xFFu; g_spk[c][n].root = (g_dsamp && &sa2v_disp_root) ? sa2v_disp_root : 0; g_spk_n[c] = n + 1; }
            __atomic_store_n(&g_spk_busy, 0u, __ATOMIC_SEQ_CST);
            continue;
        }
        if (g_dsamp && &sa2v_disp_ph) {
            if (!g_ds_t0) { g_ds_t0 = now; g_ds_frames0 = g_d3.frames; }
            g_ds_t1 = now; g_ds_all++;
            const unsigned ph = sa2v_disp_ph;   /* the main thread's display owner; every sample while it is in the display pass counts for the phase / root tables (any tag: the time is the main thread's), the tag says whose function sa2v_cur_fn names */
            if (&sa2v_dsamp_record && ph < sa2v_cpu_display_nph() && !g_ds_stop) sa2v_dsamp_record(sa2v_cur_fn & 0x00FFFFFFu, ph, sa2v_disp_root, tag);
        }
        uint32_t key = (sa2v_cur_fn & 0x00FFFFFFu) | (tag << 24), h = (key * 2654435761u) >> 18;
        {
            unsigned w = (key * 2654435761u) >> 23;
            for (unsigned k = 0; k < 16; k++, w = (w + 1) & 511u) {
                if (g_w[w].key == key && g_w[w].n) { g_w[w].n++; break; }
                if (!g_w[w].n) { g_w[w].key = key; g_w[w].n = 1; break; }
            }
        }
        for (unsigned k = 0; k < 64; k++, h = (h + 1) & (SAMP_N - 1)) {
            if (g_samp[h].key == key && g_samp[h].n) { g_samp[h].n++; goto done; }
            if (!g_samp[h].n) { g_samp[h].key = key; g_samp[h].n = 1; goto done; }
        }
        g_samp_lost++;
    done:
        g_samp_total++;
    }
    return 0;
}
/* DSAMP report (runtime/native/sa2v_dsamp.c: static tables, tested on the host with a 16 KB stack by tools/dsamp_test.c). */
extern int sa2v_cpu_display_root(unsigned i, uint32_t *target, const char **slot, uint32_t *main_sub) __attribute__((weak));
extern const char *sa2v_cpu_display_phase_name(unsigned ph) __attribute__((weak));
extern unsigned sa2v_cpu_display_nph(void) __attribute__((weak));
extern uint32_t sa2v_dc_root_count(unsigned root, unsigned fn) __attribute__((weak));
extern uint32_t sa2v_dc_phase_count(unsigned ph, unsigned fn) __attribute__((weak));
extern int sa2v_dc_index(uint32_t va) __attribute__((weak));
extern void sa2v_dc_report(void (*sink)(const char *), double frames, const char *tag) __attribute__((weak));
static void dsamp_dump(const char *tag) {
    if (!g_dsamp || !&sa2v_disp_ph || !&sa2v_dsamp_report) return;
    sa2v_dsamp_env e; memset(&e, 0, sizeof e);
    e.wall_us = (double)(g_ds_t1 - g_ds_t0); e.frames = (double)(g_d3.frames - g_ds_frames0); e.all_samples = g_ds_all;
    e.phase_name = sa2v_cpu_display_phase_name; e.root_info = sa2v_cpu_display_root; e.fn_index = sa2v_dc_index;
    e.phase_count = sa2v_dc_phase_count; e.root_count = sa2v_dc_root_count;
    sa2v_dsamp_report(&e, cpu_callback_line, tag);
    if (&sa2v_dc_report) sa2v_dc_report(cpu_callback_line, e.frames, tag);   /* DTIME: exact timers on the display subtree (sa2v_dispcount.c) */
}
static int samp_cmp(const void *x, const void *y) { uint32_t a = ((const uint32_t *)x)[1], b = ((const uint32_t *)y)[1]; return a < b ? 1 : a > b ? -1 : 0; }

static void gpustat_sink(const char *line) {
    lg("%s", line); { extern int sa2v_land_mt; extern int sa2v_lmt_line(char *, int); if (sa2v_land_mt && !strncmp(line, "GPUSTAT textures", 16)) { static char lm[1400]; const int n = sa2v_lmt_line(lm, sizeof lm); for (int o = 0; o < n && o < (int)sizeof lm; o += 520) lg("%s%.520s", o ? "LANDMT+ " : "", lm + o); } }   /* LANDMT line, once per GPUSTAT window (from the GXM thread: diagnostics only) */
    if (!strncmp(line, "GPUSTAT textures", 16)) {   /* upload de-duplication over the same window (front end counters, deltas) */
        static uint32_t s0, l0, w0; static uint64_t b0, h0;
        const sa2v_d3d9_stats *s = &g_d3.stats;   /* (read from the GXM thread: diagnostics only) */
        if (s->uploads_skipped != s0 || s->upload_hash_bytes != h0 || s->uploads_borrowed != l0)
            lg("UPLOADDEDUP skipped %u uploads (%llu KB), fingerprinted %llu KB, lent %u (settled at LockRect/free %u) (upload_dedup=%d upload_borrow=%d)",
               s->uploads_skipped - s0, (unsigned long long)((s->upload_bytes_skipped - b0) >> 10),
               (unsigned long long)((s->upload_hash_bytes - h0) >> 10), s->uploads_borrowed - l0, s->borrow_waits - w0, g_upload_dedup, g_upload_borrow);
        s0 = s->uploads_skipped; b0 = s->upload_bytes_skipped; h0 = s->upload_hash_bytes; l0 = s->uploads_borrowed; w0 = s->borrow_waits;
    }
}
static void samp_dump(void) {
    g_samp_on = 0;
    if (g_samp_spike) lg("SAMPSPIKE samp_spike %u ms: %u of %u frames kept (%.1f ms wall, %.2f ms each), samples kept %u dropped %u: the PROF/DSAMP tables below are those frames only",
                         g_samp_spike, g_spk_frames, g_spk_all_frames, g_spk_us / 1000.0, g_spk_frames ? g_spk_us / 1000.0 / g_spk_frames : 0.0, g_spk_kept, g_spk_dropped);
    lg("PROF  per second since the reset (frames that second, samples, top 3 thread:function samples):");
    for (unsigned i = 0; i < g_nsec; i++)
        lg("PROF  sec %3u: %3u frames, %4u samples; %s%u:%#x %u, %s%u:%#x %u, %s%u:%#x %u", i, g_sec[i].frames - (i ? g_sec[i - 1].frames : g_frames_at_prof), g_sec[i].n,
           samp_tag(g_sec[i].key[0]), samp_tid(g_sec[i].key[0]), g_sec[i].key[0] & 0xFFFFFFu, g_sec[i].cnt[0], samp_tag(g_sec[i].key[1]), samp_tid(g_sec[i].key[1]), g_sec[i].key[1] & 0xFFFFFFu, g_sec[i].cnt[1],
           samp_tag(g_sec[i].key[2]), samp_tid(g_sec[i].key[2]), g_sec[i].key[2] & 0xFFFFFFu, g_sec[i].cnt[2]);
    for (unsigned i = 0; i < g_nsec; i++) { char w[16]; snprintf(w, sizeof w, "sec %3u", i); wait_line(w, i ? &g_wsec[i - 1] : &g_wbase, &g_wsec[i]); }
    { wsnap now; wsnap_take(&now); wait_line("total", &g_wbase, &now); }
    { extern int sa2v_cs_handoff; extern uint32_t sa2v_cs_handoffs; lg("WAIT  cs_handoff %d: %u handoffs since start", sa2v_cs_handoff, sa2v_cs_handoffs); }
    { extern int sa2v_snd_split; extern uint32_t sa2v_snd_subcalls; lg("WAIT  snd_split %d: %u split sub-renders since start", sa2v_snd_split, sa2v_snd_subcalls); }
    {   /* the main thread's waits by (kind, handle/CS, guest caller), most time first */
        static const char *const kn[8] = {"yield", "event", "CS", "thread", "sleep", "timer", "multi", "file"};
        sa2v_sched_wkey k[SA2V_SCHED_WKEYS]; memcpy(k, g_s.wkeys, sizeof k);
        for (unsigned a = 0; a < SA2V_SCHED_WKEYS; a++) for (unsigned b = a + 1; b < SA2V_SCHED_WKEYS; b++) if (k[b].us > k[a].us) { sa2v_sched_wkey x = k[a]; k[a] = k[b]; k[b] = x; }
        lg("WAIT  main thread waits by object (kind, handle or CS address, guest caller, count, ms; CS: owner thread id when the wait began); %u not tracked", g_s.wkeys_lost);
        for (unsigned a = 0; a < SA2V_SCHED_WKEYS && k[a].n; a++)
            lg("WAIT  key %-6s %#10x from %#8x: %6u waits %9.1f ms%s%#x (thread %u), owner itself blocked at %u of them (last on kind %u)", kn[k[a].kind & 7u], k[a].key, k[a].caller, k[a].n, k[a].us / 1000.0,
               k[a].owner ? ", owner " : "", k[a].owner, k[a].owner_slot, k[a].owner_blocked, k[a].owner_wkind);
        for (unsigned i = 0; i < SA2V_MAX_THREADS; i++) { const sa2v_sthread *t = &g_s.t[i]; uint64_t tot = 0; for (int q = 0; q < 8; q++) tot += t->wait_us[q];
            if (t->state != SA2V_TS_FREE && (tot || t->rl_wait_us))
                lg("WAIT  thread %2u%s: lock wait %.1f ms; waits ms (count): yield %.1f (%u) event %.1f (%u) CS %.1f (%u) thread %.1f (%u) sleep %.1f (%u) multi %.1f (%u) file %.1f (%u)",
                   i, t->own ? " (own core)" : "", t->rl_wait_us / 1000.0, t->wait_us[0] / 1000.0, t->waits[0], t->wait_us[1] / 1000.0, t->waits[1], t->wait_us[2] / 1000.0, t->waits[2],
                   t->wait_us[3] / 1000.0, t->waits[3], t->wait_us[4] / 1000.0, t->waits[4], t->wait_us[6] / 1000.0, t->waits[6], t->wait_us[7] / 1000.0, t->waits[7]); }
    }
    if (!g_samp) return;
    qsort(g_samp, SAMP_N, sizeof g_samp[0], samp_cmp);
    lg("PROF  function samples (~1 ms each) since the reset: %u (lost %u); top 80 (thread, guest function or runtime thunk, samples, %%):", g_samp_total, g_samp_lost);
    if (g_snd_core) lg("PROF  own-core: %u samples baton-thread only (t), %u overlap with an own thread in guest code (o = either thread's function)", g_samp_total - g_samp_ovl, g_samp_ovl);
    for (unsigned i = 0; i < 80 && g_samp[i].n; i++)
    {
        const uint32_t va = g_samp[i].key & 0xFFFFFFu;
        char nm[96] = "";
        if (va >= 0xFD0000u && va < 0xFD0010u) {
            static const char *const ph[] = {"", "validate+shader pick", "layout+programs", "samplers", "scene+state", "constants", "textures", "draw call", "vertex copy"};
            snprintf(nm, sizeof nm, "GXM draw: %s", ph[(va - 0xFD0000u) < 9 ? va - 0xFD0000u : 0]);
        }
        if (va >= 0xFD0010u && va < 0xFD001Du) { static const char *const ph2[] = {"Clear", "open scene", "clear quad", "", "sceGxmFinish wait", "sceGxmEndScene", "display-queue add", "Present bookkeeping", "texture create", "texture upload", "copy-on-write", "Present yield", "shot wait"}; snprintf(nm, sizeof nm, "GXM: %s", ph2[va - 0xFD0010u]); }
        if (va == 0xFE0001u) snprintf(nm, sizeof nm, "COM dispatch (before the method)");
        if (va == 0xFE0002u) snprintf(nm, sizeof nm, "COM dispatch (after the method)");
        if (va >= 0x200000u && va < 0x220000u) {   /* runtime thunk: import or COM method */
            if (va < 0x201400u) { const sa2v_import *it = sa2v_slot_info((va - 0x200000u) / 16u); if (it) snprintf(nm, sizeof nm, "%s!%s", it->dll, it->name); }
            else { unsigned ty, sl; if (sa2v_com_decode(va, &ty, &sl)) { const sa2v_com_method *m = sa2v_com_find_method(&g_com, ty, sl); snprintf(nm, sizeof nm, "COM %u/%u %s", ty, sl, m && m->name ? m->name : ""); } }
        }
        lg("PROF  fn %s%-2u %#08x %7u %5.1f%% %s", samp_tag(g_samp[i].key), samp_tid(g_samp[i].key), va, g_samp[i].n, 100.0 * g_samp[i].n / (g_samp_total ? g_samp_total : 1), nm);
    }
}

/* a heartbeat that uses no C library (no snprintf, no malloc locks): ux0:data/sa2v/beat.txt gets one line per
 * half second with the import call counter in hex, so a stop of the normal log can be told apart from a stop of
 * the whole process */
static void beat(unsigned n, unsigned calls, unsigned frames) {
    static SceUID fd = -1;
    if (fd < 0) fd = sceIoOpen(ROOT "/beat.txt", SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0777);
    if (fd < 0) return;
    /* "tick calls frames" (hex). beat_prev.txt keeps the previous boot's file: after a freeze + restart it shows whether the watchdog
     * kept ticking (calls and frames constant = the game threads are stuck, the process is alive) or stopped (whole process / card
     * stalled), which the log cannot say with log_async (playtest 2026-11-13: Iron Gate froze, log_prev just ended). */
    char b[28]; const char *hx = "0123456789abcdef";
    for (int i = 0; i < 8; i++) { b[i] = hx[(n >> (28 - 4 * i)) & 15]; b[9 + i] = hx[(calls >> (28 - 4 * i)) & 15]; b[18 + i] = hx[(frames >> (28 - 4 * i)) & 15]; }
    b[8] = ' '; b[17] = ' '; b[26] = '\n';
    sceIoWrite(fd, b, 27);
}
/* own_diag=1: one OWNT line per own thread (cumulative): start VA, placement, priority now, cores of its wakes, migrations,
 * run ms / wakes, runtime-lock wait, longest run between blocks, Sleep resumes > 5 / > 20 ms late and the worst */
static void rld_sink(const char *l) { lg("%s", l); }
/* dips counters (watchdog, every 10 s while hitch_log / rl_hold_diag / rl_handoff is set): cumulative since boot; subtract the previous line for a window */
static void dips_log(void) {
    uint32_t ur = 0, dr = 0, mp = 0; sa2v_audio_vita_jitter(&ur, &dr, &mp);
    if (g_hitch_ms) {
        lg("HITCHSUM frames %u: >100 ms %u, >250 ms %u, >500 ms %u, >1 s %u, >2 s %u | last 10 s: >100 %u >250 %u >500 %u >1s %u >2s %u | worst %.1f ms at %u s | sum over 33 ms %.2f s | audio underruns %u | HITCH lines %u",
           g_hs_frames, g_hs_n[0], g_hs_n[1], g_hs_n[2], g_hs_n[3], g_hs_n[4], g_hs_win[0], g_hs_win[1], g_hs_win[2], g_hs_win[3], g_hs_win[4],
           g_hs_max_us / 1000.0, g_hs_max_at_s, g_hs_sum_over33_us / 1e6, ur, g_hs_lines);
        for (int i = 0; i < 5; i++) g_hs_win[i] = 0;
    }
    if (g_snd_core && (g_rl_handoff || g_rl_hold || g_hitch_ms)) {
        sa2v_sched *const s = &g_s;
        lg("RLHANDOFF us %u: handoffs %u, timed out %u, spun %.1f ms | runtime lock contended %u, slept in kernel %u, sleepers now %d",
           s->rl_handoff_us, s->rlh_n, s->rlh_to, (double)s->rlh_us / 1000.0, s->rl_contended, s->rl_slept, s->rl_sleepers);
        for (unsigned i = 0; i < SA2V_MAX_THREADS; i++) {
            const sa2v_sthread *t = &s->t[i];
            if (t->state == SA2V_TS_FREE || (!t->rlw_n10 && t->rlw_max_us < 2000u)) continue;
            lg("RLWAIT thread %2u start %#x %s | runtime-lock wait total %.1f ms, longest %.1f ms, waits >= 10 ms %u, >= 40 ms %u",
               i, real_start(i), t->own ? "own " : "baton", t->rl_wait_us / 1000.0, t->rlw_max_us / 1000.0, t->rlw_n10, t->rlw_n40);
        }
    }
    if (g_lock_release) lg("LOCKREL released: vfs %u (%.1f ms unlocked, %u refused) | dll %u (%.1f ms, %u refused) | d3dx %u (%.1f ms, %u refused) | surf %u (%.1f ms, %u refused)",
                           g_rel_n[0], g_rel_us[0] / 1000.0, g_rel_fail[0], g_rel_n[1], g_rel_us[1] / 1000.0, g_rel_fail[1], g_rel_n[2], g_rel_us[2] / 1000.0, g_rel_fail[2], g_rel_n[3], g_rel_us[3] / 1000.0, g_rel_fail[3]);
    if (g_vfs_index) { extern uint32_t sa2v_vfs_index_dirs, sa2v_vfs_index_entries, sa2v_vfs_index_skipped, sa2v_vfs_index_hits, sa2v_vfs_index_loaded; extern uint64_t sa2v_vfs_index_us, sa2v_vfs_index_cpu_us;
      lg("VFSINDEX dirs %u, entries %u, skipped %u, %s, thread %s wall %.1f ms cpu %.1f ms | components answered from the index %u", sa2v_vfs_index_dirs, sa2v_vfs_index_entries, sa2v_vfs_index_skipped,
         sa2v_vfs_index_loaded ? "LOADED from the card file" : "built live", sa2v_vfs_index_us ? "done" : "still running", sa2v_vfs_index_us / 1000.0, sa2v_vfs_index_cpu_us / 1000.0, sa2v_vfs_index_hits); }
    { extern int sa2v_open_log_ms; extern uint32_t sa2v_dll_preload_hit, sa2v_dll_preload_waited_us; extern uint64_t sa2v_dll_preload_map_us;
      if (sa2v_open_log_ms || g_dll_preload) lg("OPENPROF backend: stat %u (%.1f ms), open %u (%.1f ms), list %u (%.1f ms) | dll_preload: used %u, mapped in %.1f ms, game waited %.1f ms",
          sa2v_fsbtm_n[0], sa2v_fsbtm_us[0] / 1000.0, sa2v_fsbtm_n[1], sa2v_fsbtm_us[1] / 1000.0, sa2v_fsbtm_n[2], sa2v_fsbtm_us[2] / 1000.0,
          sa2v_dll_preload_hit, sa2v_dll_preload_map_us / 1000.0, sa2v_dll_preload_waited_us / 1000.0); }
    if (g_rl_hold) { extern void sa2v_glue_hold_report(void (*)(const char *)); sa2v_glue_hold_report(rld_sink); }
}
static void own_diag_log(void) {
    { extern uint32_t sa2v_atomic_contended, sa2v_atomic_spins; sa2v_sched *const s = &g_s;
      lg("OWNT  runtime lock contended %u (slept %u); x86 LOCK/Interlocked spinlock contended %u, spin reads %u; rl_fast %d: lock-free calls %u, CS busy fallbacks %u, CS release wakes %u; wait releases %u",
         s->rl_contended, s->rl_slept, sa2v_atomic_contended, sa2v_atomic_spins, sa2v_rl_fast, sa2v_import_fast_calls, sa2v_import_fast_fallbacks, sa2v_cs_fast_wakes, s->wait_releases);
      extern int sa2v_cs_backoff_us; extern uint32_t sa2v_cs_backoff_sleeps, sa2v_cs_backoff_waits;
      lg("CSBACKOFF us=%d long waits %u sleeps %u", sa2v_cs_backoff_us, sa2v_cs_backoff_waits, sa2v_cs_backoff_sleeps); }
    { extern int sa2v_glue_rl_diag; extern void sa2v_glue_rl_report(void (*)(const char *)); if (sa2v_glue_rl_diag) sa2v_glue_rl_report(rld_sink); }
    for (unsigned i = 1; i < SA2V_MAX_THREADS; i++) {
        const sa2v_sthread *t = &g_s.t[i];
        if (!t->own || t->state == SA2V_TS_FREE) continue;
        lg("OWNT  thread %2u start %#x core %d prio %d | wakes on core0 %u core1 %u core2 %u core3 %u, migrations %u | run %.1f ms in %u wakes, lock wait %.1f ms, longest run %.2f ms | late >5ms %u >20ms %u max %.2f ms",
           i, real_start(i), t->place_core, t->place_prio, t->cpu_hist[0], t->cpu_hist[1], t->cpu_hist[2], t->cpu_hist[3], t->migr,
           t->run_us / 1000.0, t->runs, t->rl_wait_us / 1000.0, t->run_max_us / 1000.0, t->late5, t->late20, t->late_max_us / 1000.0);
    }
}
/* DISPSTAT (run.cfg dispstat=N): per drawn frame over the last window, from the front end's counters (repeats = the setter changed
 * nothing) and the COM layer's per-method call counts; read from the watchdog thread (approximate across cores, diagnostic only). */
static void dispstat_report(void) {
    static uint32_t fr0, dr0, dup0, sk0[8][2], sets0, red0, n0[SA2V_COM_TYPES][SA2V_COM_SLOTS]; static int init;
    const sa2v_d3d9_stats *st = &g_d3.stats;
    const uint32_t fr = g_d3.frames;
    if (!init) { init = 1; fr0 = fr; dr0 = st->draws; dup0 = st->draws_up; sets0 = st->sets; red0 = st->sets_redundant; memcpy(sk0, st->setk, sizeof sk0);
        for (unsigned t = 0; t < SA2V_COM_TYPES; t++) for (unsigned i = 0; i < SA2V_COM_SLOTS; i++) n0[t][i] = g_com.fast[t][i].n; return; }
    const uint32_t nf = fr - fr0 ? fr - fr0 : 1u;
    char top[200]; top[0] = 0; unsigned tl = 0;
    for (int k = 0; k < 7; k++) {   /* the seven busiest COM methods in this window */
        unsigned bt = 0, bs = 0; uint32_t bn = 0;
        for (unsigned t = 0; t < SA2V_COM_TYPES; t++) for (unsigned i = 0; i < SA2V_COM_SLOTS; i++) { const uint32_t d = g_com.fast[t][i].n - n0[t][i]; if (d > bn) { bn = d; bt = t; bs = i; } }
        if (!bn) break;
        const sa2v_com_method *m = sa2v_com_find_method(&g_com, bt, bs);
        if (tl < sizeof top - 40) tl += (unsigned)snprintf(top + tl, sizeof top - tl, " %s %.1f", m && m->name ? m->name : "?", (double)bn / nf);
        n0[bt][bs] = g_com.fast[bt][bs].n;   /* exclude it from the next pick (the baseline is refreshed below for all) */
    }
    lg("DISPSTAT %u frames: per frame draws %.1f (UP %.1f) | setters %.1f repeated %.1f | RS %.1f/%.1f rep, sampler %.1f/%.1f, texture %.1f/%.1f, stream %.1f/%.1f, const regs %.1f/%.1f in %.1f calls (%.1f all-repeat) | COM calls:%s",
       nf, (double)(st->draws - dr0) / nf, (double)(st->draws_up - dup0) / nf, (double)(st->sets - sets0) / nf, (double)(st->sets_redundant - red0) / nf,
       (double)(st->setk[0][0] - sk0[0][0]) / nf, (double)(st->setk[0][1] - sk0[0][1]) / nf, (double)(st->setk[1][0] - sk0[1][0]) / nf, (double)(st->setk[1][1] - sk0[1][1]) / nf,
       (double)(st->setk[2][0] - sk0[2][0]) / nf, (double)(st->setk[2][1] - sk0[2][1]) / nf, (double)(st->setk[3][0] - sk0[3][0]) / nf, (double)(st->setk[3][1] - sk0[3][1]) / nf,
       (double)(st->setk[4][0] - sk0[4][0]) / nf, (double)(st->setk[4][1] - sk0[4][1]) / nf, (double)(st->setk[5][0] - sk0[5][0]) / nf, (double)(st->setk[5][1] - sk0[5][1]) / nf, top);
    fr0 = fr; dr0 = st->draws; dup0 = st->draws_up; sets0 = st->sets; red0 = st->sets_redundant; memcpy(sk0, st->setk, sizeof sk0);
    for (unsigned t = 0; t < SA2V_COM_TYPES; t++) for (unsigned i = 0; i < SA2V_COM_SLOTS; i++) n0[t][i] = g_com.fast[t][i].n;
}
static volatile uint32_t g_wd_beat;   /* +1 per watchdog loop right after beat(): the hang reporter's second trigger */
static int watchdog(SceSize a, void *p) {
    (void)a; (void)p;
    uint64_t t0 = sceKernelGetSystemTimeWide(); unsigned tick = 0;
    while (!g_done) {
        sceKernelDelayThread(500000);
        if (tick % 10u == 0) beat(tick, g_rt.calls, g_d3.frames);   /* Wave 71B: one heartbeat write per 5 s to avoid SD2Vita exFAT GC stalls */
        g_wd_beat++;
        if (g_dispstat && tick % (2u * g_dispstat) == 0) dispstat_report();
        if (g_prof_from && tick == 2 * g_prof_from) { { extern void sa2v_sp_reset(uint32_t) __attribute__((weak)); if (sa2v_sp_reset) sa2v_sp_reset(g_d3.frames); } sa2v_glue_profile_reset(); g_frames_at_prof = g_d3.frames; for (unsigned i = 0; i < SA2V_MAX_THREADS; i++) { g_s.t[i].run_us = 0; g_s.t[i].runs = 0; g_s.t[i].rl_wait_us = 0; memset(g_s.t[i].wait_us, 0, sizeof g_s.t[i].wait_us); memset(g_s.t[i].waits, 0, sizeof g_s.t[i].waits); } memset(g_s.wkeys, 0, sizeof g_s.wkeys); g_s.wkeys_lost = 0; wsnap_take(&g_wbase); if (sa2v_cpu_callbacks_start) sa2v_cpu_callbacks_start(); if (g_dsamp && &sa2v_dc_on) { extern void sa2v_dc_reset(void) __attribute__((weak)); extern void sa2v_cpu_display_root_time_reset(void) __attribute__((weak)); if (&sa2v_dc_reset) sa2v_dc_reset(); if (&sa2v_cpu_display_root_time_reset) sa2v_cpu_display_root_time_reset(); sa2v_dc_on = 1; } { extern void sa2v_chunkdraw_prof_reset(void); sa2v_chunkdraw_prof_reset(); } g_s.idle_real_us = g_s.idle_native_us = 0; g_samp_on = 1; lg("PROF  reset at %u s (frame %u)", g_prof_from, g_d3.frames); }
        /* Respect the Vita's auto-dim / OLED-off / auto-standby settings during normal idle gameplay and menus.
         * Physical button/stick input already resets the OS standby timer automatically; only keep the Vita awake
         * during automated test/benchmark runs or active FMV movie playback. */
        {
            extern int sa2v_movie_native_active(void) __attribute__((weak));
            const int keep_awake = (g_seconds > 0u) || (g_bench_route != 0) || (g_tour_n != 0u) ||
                                   (g_tour_auto != 0u) || (g_shot_every != 0u) || sa2v_padscript_active() ||
                                   (&sa2v_movie_native_active && sa2v_movie_native_active());
            if (keep_awake) sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DEFAULT);
        }
        /* Remote visual checks request one frame, avoiding continuous screenshot stalls during normal play. */
        if (!strcmp(g_gfx, "gxm")) {
            SceIoStat shot_request;
            if ((tick % 4u == 0) && (!g_lowspace || tick % 10u == 0) && sceIoGetstat(ROOT "/shot.req", &shot_request) >= 0 && sceIoRemove(ROOT "/shot.req") >= 0)
                sa2v_gxm_request_shot(ROOT "/manual.bmp");
            /* Jast's playtest screenshot key (L+R, every pad sample): runtime/platform/sa2v_pad_vita.c shotkey(). */
        }
        if (g_shot_every && !strcmp(g_gfx, "gxm") && tick && tick % (2 * g_shot_every) == 0) {
            char sp[96]; snprintf(sp, sizeof sp, ROOT "/shot_%03u.bmp", tick / 2); sa2v_gxm_request_shot(sp); }
        uint64_t el = sceKernelGetSystemTimeWide() - t0;
        if (++tick % 1 == 0) { const sa2v_glue *gs = sa2v_glue_stats(); const sa2v_import *it = sa2v_slot_info(g_rt.cur_slot);
            const int loud = !g_log_quiet || tick == 1 || tick % 120u == 0;   /* log_quiet: this block at 0.5 s, then every 60 s */
            SceKernelFreeMemorySizeInfo mi; mi.size = sizeof mi;
            struct mallinfo ma; memset(&ma, 0, sizeof ma);
            if (loud) { sceKernelGetFreeMemorySize(&mi); ma = mallinfo(); }   /* Wave 37: never walk global __malloc_lock every 0.5 s at prio 64! */
#ifdef SA2V_HAVE_BOOTSTAGE
            { extern int sa2v_bootstage_state; extern char sa2v_bootstage_msg[]; static int said;
              if (sa2v_bootstage_state && !said) { said = 1; lg("BOOTSTAGE %s", sa2v_bootstage_msg); } }
#endif
            if (loud) lg("TICK  %2llu s: frames %u; import calls %u (last %s!%s from %#x), lifted %llu, thunks %llu, cur thread %u; free user %u KB, C heap used %u KB, guest heap %u KB (peak %u KB, failed %u, last failed request %u bytes, largest free block then %u KB)",
               (unsigned long long)(el / 1000000), g_d3.frames, g_rt.calls,
               it ? it->dll : "?", it ? it->name : "?", g_rt.cur_caller, gs->lifted_calls, gs->thunk_calls, g_rt.cur,
               (unsigned)(mi.size_user >> 10), (unsigned)(ma.uordblks >> 10),
               g_rt.heap.live_bytes >> 10, g_rt.heap.peak_bytes >> 10, g_rt.heap.failed, g_rt.heap.fail_bytes, g_rt.heap.fail_largest >> 10);
            /* STACK report removed 2026-10-23: scanning a thread's stack raced with the thread exiting and crashed the watchdog twice
             * (evidence/sa2v-vita-03/nav1, ab_noown); the high water was measured already (sa2v_main 11K/2048K, guests 2K/384K) */
            uint32_t ur = 0, dr = 0, mp = 0; sa2v_audio_vita_jitter(&ur, &dr, &mp);
            if (loud) lg("AUDIO underruns %u, dropped frames %u, jitter prefill max %u ms", ur, dr, mp);
            { extern int aud2m_rvskip __attribute__((weak)); extern uint32_t aud2m_rvs[3] __attribute__((weak));
              { extern int sa2v_objbake; extern void sa2v_objbake_report(void (*)(const char *)); if (loud && sa2v_objbake) sa2v_objbake_report(cpu_callback_line); }
              { extern int sa2v_obj_world __attribute__((weak)); extern void sa2v_ow_report(void (*)(const char *)) __attribute__((weak)); if ((tick == 1 || tick % 120u == 0) && &sa2v_obj_world && &sa2v_ow_report) sa2v_ow_report(cpu_callback_line); }
              { extern int sa2v_diag_skipcb; extern uint32_t sa2v_diag_skipcb_n; if (loud && sa2v_diag_skipcb) lg("DIAGSKIPCB 0x%X skipped %u calls", (unsigned)sa2v_diag_skipcb, sa2v_diag_skipcb_n); }
              if (loud && &aud2m_rvskip && aud2m_rvskip) lg("RVSKIP mode %d: reverb chunks %u, zero input %u, quiet (skipped if mode 1) %u", aud2m_rvskip, aud2m_rvs[0], aud2m_rvs[1], aud2m_rvs[2]); }
            { static uint32_t ur_last; if (ur != ur_last && !g_log_quiet) { extern int sa2v_audio_vita_streams(char *, int); char sb[320]; sa2v_audio_vita_streams(sb, sizeof sb);
                lg("AUDIO streams (frame %u):%s", g_d3.frames, sb); ur_last = ur; } }   /* which stream starves (2026-10-28 SFX stutter) */
            aud2_log_flush();
            if ((g_own_diag || g_rl_diag || g_rl_wait_release) && g_snd_core && tick % 20u == 0) own_diag_log();
            if ((g_hitch_ms || g_rl_hold || g_rl_handoff || g_lock_release || g_dll_preload || g_vfs_index) && tick % 20u == 0) dips_log();
            if (g_spin_n && g_gxt && g_mem) {   /* per-stage GXM submit spin: CurrentLevel, applied within 0.5 s of a stage start */
                static int last_lv = -999;
                uint16_t lw; memcpy(&lw, g_mem + 0x01934B70u, 2); const int lv = (int16_t)lw;
                if (lv != last_lv) { last_lv = lv; unsigned sp = g_gxm_thread_spin;
                    for (int i = 0; i < g_spin_n; i++) if (g_spin_lv[i] == lv) sp = g_spin_v[i];
                    sa2v_gfx_thread_set_spin(g_gxt, sp); lg("GXMSPIN level %d: submit-thread spin %u", lv, sp); }
            }
            if (g_clock_probe && tick % 120u == 60u) lg("CLOCKCHECK %u s: measured ~%u MHz (monitor thread), reported %d MHz", tick / 2u, sa2v_measure_mhz(), scePowerGetArmClockFrequency());
            if (g_core_busy) sa2v_corebusy_tick();   /* one COREBUSY line per core_busy seconds (kernel run-time counters, sampled) */
#ifdef SA2V_AUD2_TRACE
            sa2v_aud2_trace_tick(cpu_callback_line);
#endif
            if (sa2v_cpu_sections && tick % 5u == 0) {
                char line[400]; sa2v_cpu_sections_line(line, sizeof line); lg("%s", line);
            }
            if (g_dsamp && g_prof_from && tick == 2 * (g_prof_from + 30u)) dsamp_dump("interim (30 s)");   /* tables on the card early: a crash at exit loses nothing */
            { extern int sa2v_frametrace; extern int sa2v_frametrace_drain(void (*)(const char *));
              if (sa2v_frametrace) sa2v_frametrace_drain(frametrace_sink); }
            if (g_frameskip && loud) { extern uint32_t sa2v_frameskip_frames, sa2v_frameskip_ticks, sa2v_frameskip_logic_n; extern uint64_t sa2v_frameskip_logic_us;
                lg("FSKIP stage frames %u, logic ticks %u, tick cost %.2f ms", sa2v_frameskip_frames, sa2v_frameskip_ticks,
                   sa2v_frameskip_logic_n ? sa2v_frameskip_logic_us / 1000.0 / sa2v_frameskip_logic_n : 0.0); }
            { extern int sa2v_deform_stats; extern uint32_t sa2v_dfs_calls[256], sa2v_dfs_cnt[256]; extern uint64_t sa2v_dfs_us[256];
              if (sa2v_deform_stats && loud) for (int ty = 0; ty < 256; ty++) if (sa2v_dfs_calls[ty])
                  lg("DEFORMSTAT type %02x calls %u mean_count %.1f mean_us %.1f total_ms %.1f", ty, sa2v_dfs_calls[ty], (double)sa2v_dfs_cnt[ty] / sa2v_dfs_calls[ty],
                     (double)sa2v_dfs_us[ty] / sa2v_dfs_calls[ty], sa2v_dfs_us[ty] / 1000.0); }
            { extern int sa2v_deform_v_line(char *, int);   /* DEFORMV: deform_nat2 fast / verify counters (prints nothing while off and never used) */
              if (loud) { char dl[400]; if (sa2v_deform_v_line(dl, sizeof dl) > 0) lg("%s", dl); } }
            { extern int sa2v_ntick_line(char *, int) __attribute__((weak));   /* NTICK: native-tick engagement counters (plans / tested / skipped) */
              if (loud && sa2v_ntick_line) { char dl[300]; if (sa2v_ntick_line(dl, sizeof dl) > 0) lg("%s", dl); } }
            { extern int sa2v_objnat_v_line(char *, int) __attribute__((weak));   /* OBJNATV: obj_nat bit 8 verify counters of 0x47CD60 (nothing while bit 8 is off) */
              if (loud && sa2v_objnat_v_line) { char dl[400]; if (sa2v_objnat_v_line(dl, sizeof dl) > 0) lg("%s", dl); } }
            { extern int sa2v_dcnat_v_line(char *, int) __attribute__((weak));   /* DCNATV: dc_nat bit 32 verify counters (nothing while bit 32 is off) */
              if (loud && sa2v_dcnat_v_line) { char dl[900]; if (sa2v_dcnat_v_line(dl, sizeof dl) > 0) lg("%s", dl); } }
            { extern int sa2v_x87w_line(char *, int);   /* X87W: x87-twins counters (nothing while the key is off and nothing was counted) */
              if (loud) { char dl[400]; if (sa2v_x87w_line(dl, sizeof dl) > 0) lg("%s", dl); } }
            { extern int sa2v_lean_line(char *, int);   /* LEAN: fastr24 counters (prints nothing while the key is off and nothing was counted) */
              extern int sa2v_lean_selftest_line(char *, int);
              if (loud) { char dl[500]; if (sa2v_lean_line(dl, sizeof dl) > 0) lg("%s", dl); if (sa2v_lean_selftest_line(dl, sizeof dl) > 0) lg("%s", dl); } }
            { extern int sa2v_ticknat_line(char *, int) __attribute__((weak));   /* TICKNAT: ring / fish native counters (sa2v_ticknat.c) */
              extern int sa2v_ticknatv_line(char *, int) __attribute__((weak));   /* TICKNATV: verify counters (nothing unless ring_nat / fish_nat = 2) */
              if (loud && sa2v_ticknat_line) { char dl[400]; if (sa2v_ticknat_line(dl, sizeof dl) > 0) lg("%s", dl); if (sa2v_ticknatv_line && sa2v_ticknatv_line(dl, sizeof dl) > 0) lg("%s", dl);
                extern int sa2v_ticknatc_line(char *, int) __attribute__((weak)); if (sa2v_ticknatc_line && sa2v_ticknatc_line(dl, sizeof dl) > 0) lg("%s", dl);
                extern int sa2v_ticknata_line(char *, int) __attribute__((weak)); { char al[900]; if (sa2v_ticknata_line && sa2v_ticknata_line(al, sizeof al) > 0) lg("%s", al);
                  extern int sa2v_ticknatw_line(char *, int) __attribute__((weak)); if (sa2v_ticknatw_line && sa2v_ticknatw_line(al, sizeof al) > 0) lg("%s", al); } } }
            { extern int sa2v_stagenat_v_line(char *, int) __attribute__((weak));   /* STAGENATV: stage_nat bit 8 verify counters (nothing while bit 8 is off) */
              if (loud && sa2v_stagenat_v_line) { char dl[900]; if (sa2v_stagenat_v_line(dl, sizeof dl) > 0) lg("%s", dl); } }
            { extern int sa2v_deform_v3_line(char *, int);   /* DEFORMV3: deform_nat3 fast / verify counters (prints nothing while off and never used) */
              if (loud) { char dl[640]; if (sa2v_deform_v3_line(dl, sizeof dl) > 0) lg("%s", dl); } }
#ifdef SA2V_MOVIE_DIAG
            { extern int sa2v_moviediag_on; extern int sa2v_moviediag_line(char *, int);
              if (sa2v_moviediag_on && !g_log_quiet) { char ml[1200]; if (sa2v_moviediag_line(ml, sizeof ml) > 0) lg("%s", ml); }
#ifdef SA2V_MOVIE_NATIVE
              { extern int sa2v_mn_line(char *, int); extern int sa2v_movie_native_on; if (sa2v_movie_native_on && !g_log_quiet) { char nl[900]; if (sa2v_mn_line(nl, sizeof nl) > 0) lg("%s", nl); } }
#endif
            }
#endif
            { extern void sa2v_movstretch_flush(void); sa2v_movstretch_flush(); }   /* movstretch.txt lines are queued by the render path (no SD access there) and written here */
            { extern int sa2v_fmvsync; extern int sa2v_fmvsync_line(char *, int);   /* de26fmvsync: movie vs overlay clocks */
              if (sa2v_fmvsync && !g_log_quiet) { char fl[400]; sa2v_fmvsync_line(fl, sizeof fl); lg("%s", fl); } }
            if (g_frameskip && loud && sa2v_pace_st.frames) { const sa2v_pace *pc = &sa2v_pace_st;
                lg("PACE %s frames %u n %d (hist %u/%u/%u/%u/%u) late %u up %u down %u reset %u | judder |ticks-vblanks|: 0:%u 1:%u 2:%u 3:%u 4:%u 5:%u 6+:%u drift %lld vblanks, tick %.1f ms",
                   sa2v_pace_on ? "ON" : "stats", pc->frames, pc->n, pc->n_hist[1], pc->n_hist[2], pc->n_hist[3], pc->n_hist[4], pc->n_hist[5], pc->late, pc->ups, pc->downs, pc->resets,
                   pc->jhist[0], pc->jhist[1], pc->jhist[2], pc->jhist[3], pc->jhist[4], pc->jhist[5], pc->jhist[6], (long long)pc->jsum, (double)pc->tick_us / 1000.0); }
            { extern uint32_t sa2v_loadwait_loads, sa2v_loadwait_polls, sa2v_loadwait_sleeps, sa2v_loadwait_instant; extern uint64_t sa2v_loadwait_us;
              static uint32_t loadwait_logged;   /* only when a load finished since the last line (it printed every tick: log spam) */
              if (sa2v_loadwait_loads + sa2v_loadwait_instant != loadwait_logged && !g_log_quiet) { loadwait_logged = sa2v_loadwait_loads + sa2v_loadwait_instant;
                  lg("LOADWAIT total: %u loads, %.1f s waited, %u polls, %u sleeps; %u more loads done at their first poll", sa2v_loadwait_loads,
                     (double)sa2v_loadwait_us / 1e6, sa2v_loadwait_polls, sa2v_loadwait_sleeps, sa2v_loadwait_instant); } }
            { extern void sa2v_blankhold_flush(void) __attribute__((weak)); if (&sa2v_blankhold_flush && !g_log_quiet) sa2v_blankhold_flush(); }   /* BLANKHOLD line of a finished title/menu load transition */
            if (!g_log_quiet) cristop_log();
            readt_log(); vfskeep_log(); }
        if (g_rt_on && !g_rt_done && tick % 10u == 0) route_log();
        if (g_in_phase) {
            static unsigned lvl_t; lvl_t++;   /* half-seconds since the level started */
            if (lvl_t % 20u == 0) input_log("running");
            if (g_boot_stage >= 0 && (lvl_t <= 120u ? lvl_t % 2u == 0 : lvl_t % 10u == 0)) player_log();
        }
        if (g_crash_at && el > (uint64_t)g_crash_at * 1000000u) { log_go_sync("crash_at", 1000000u); lg("DIAG  deliberate NULL write now"); *(volatile int *)0 = 1; }
        if (g_freeze_exit) {   /* frames stuck (loading-screen freezes included: armed from boot) -> clean exit, never a force-quit */
            static unsigned last_frames, still_ticks;
            if (g_d3.frames != last_frames) { last_frames = g_d3.frames; still_ticks = 0; }
            else if (++still_ticks >= 2u * g_freeze_exit) { lg("FREEZE no new frame for %u s at frame %u (last import %s): exiting by itself", g_freeze_exit, g_d3.frames,
                     sa2v_slot_info(g_rt.cur_slot) ? sa2v_slot_info(g_rt.cur_slot)->name : "?"); finish("freeze", 0); }
        }
        if (g_seconds && el > (uint64_t)g_seconds * 1000000u) { lg("WATCHDOG %u s reached", g_seconds); finish("watchdog", 0); }
    }
    return 0;
}

int main(void) {
    g_t0 = sceKernelGetSystemTimeWide();
    mk("ux0:data"); mk(ROOT); mk(GAME_ROOT); mk(SAVE_ROOT); mk(ROOT "/shaders");
    mk(GAME_ROOT "/Config"); mk(GAME_ROOT "/resource"); mk(GAME_ROOT "/resource/gd_PC");
    { static const char *sub[] = {"ADX","DLL","Debug","Font","MLT","MPB","Message","MessageK","PRS","SAVEDATA","SOC","event"}; for (unsigned i = 0; i < 12; i++) { char p[128]; snprintf(p, sizeof p, GAME_ROOT "/resource/gd_PC/%s", sub[i]); mk(p); } }
    sceIoRemove(ROOT "/log_prev.txt"); sceIoRename(LOGP, ROOT "/log_prev.txt");   /* keep the previous session's log */
    sceIoRemove(ROOT "/beat_prev.txt"); sceIoRename(ROOT "/beat.txt", ROOT "/beat_prev.txt");   /* and its heartbeat (see beat()) */
    read_cfg();
    if (g_pad_script[0]) {      /* run.cfg pad_script=: scripted pad input for hardware tests (off unless named) */
        static char ps_text[8192];
        SceUID pf = sceIoOpen(g_pad_script, SCE_O_RDONLY, 0);
        int pn = pf >= 0 ? sceIoRead(pf, ps_text, sizeof ps_text - 1) : -1;
        if (pf >= 0) sceIoClose(pf);
        if (pn > 0) { ps_text[pn] = 0; sa2v_padscript_log = pad_script_log; lg("PADSCRIPT %s: %d commands", g_pad_script, sa2v_padscript_load(ps_text)); }
        else lg("PADSCRIPT %s: cannot read (%d)", g_pad_script, pn);
    }
    if (g_log_quiet) { if (!(g_gpustat_set & 1)) g_gpustat = 0; if (!(g_gpustat_set & 2)) g_gxm_stat = 0; }
    logq_start();
    g_lq_frames = &g_d3.frames;   /* log_async: a full ring drops (instead of writing synchronously) from the first presented frame on */
    lg("BUILD_TAG %s", SA2V_BUILD_TAG);
#ifdef SA2V_BUILD_REV
    lg("BUILD_REV %s", SA2V_BUILD_REV);   /* git commit (dirty = uncommitted edits) + PGO mode: a build missing PGO shows here */
#endif
    lg("TEXTBASE main=%p (link address from nm; base = this - nm(main))", (void *)main);
    lg("SA2V translated game on the Vita (SAVP00011): gfx=%s seconds=%u trace=%d; %u translated functions; CPU %d MHz GPU %d MHz",
       g_gfx, g_seconds, g_trace, sa2v_glue_table_n, scePowerGetArmClockFrequency(), scePowerGetGpuClockFrequency());
    lg("INFO  clocks set: arm %d bus %d gpu %d xbar %d", scePowerSetArmClockFrequency(444), scePowerSetBusClockFrequency(222), scePowerSetGpuClockFrequency(222), scePowerSetGpuXbarClockFrequency(166));
    if (g_log_quiet) lg("INFO  log_quiet %d: TICK/AUDIO/FSKIP every 60 s; no AUDIO streams, AUD2, LOADWAIT, CRISTOP, VFS stat lines; GPUSTAT/MEMSTAT/GXMIO %u, GXMSTAT %u (0 = off)",
                        g_log_quiet, g_gpustat, g_gxm_stat);
    lg("INFO  clocks after setters: CPU %d MHz GPU %d MHz", scePowerGetArmClockFrequency(), scePowerGetGpuClockFrequency());
    { const unsigned m1 = sa2v_measure_mhz(), m2 = sa2v_measure_mhz(); lg("CLOCKCHECK boot: measured ~%u / %u MHz (8-add chain), reported %d MHz", m1, m2, scePowerGetArmClockFrequency()); }
    sa2v_clockprobe_boot(g_clock_probe, g_clock_probe_at, cpu_callback_line);
#ifdef SA2V_PLM_BENCH
    if (g_plm_bench[0]) { extern void sa2v_plm_bench_run(const char *, int, void (*)(const char *)); sa2v_plm_bench_run(g_plm_bench, g_plm_frames < 1 ? 300 : g_plm_frames, cpu_callback_line);
        log_go_sync("plm_bench done", 2000000u); lg("EXIT  plm_bench done"); sceKernelExitProcess(0); }
#endif   /* clock_probe=0 (default): returns at once */
    lg("INFO  battery %d %% charging=%d ac=%d low=%d", scePowerGetBatteryLifePercent(), scePowerIsBatteryCharging(), scePowerIsPowerOnline(), scePowerIsLowBattery());   /* coordinator 09:36: warn before Vita 1 dies */
    { uint64_t mx = 0, fr = 0; if (sceAppMgrGetDevInfo("ux0:", &mx, &fr) == 0) {
        lg("INFO  ux0: %llu MB total, %llu MB free", (unsigned long long)(mx >> 20), (unsigned long long)(fr >> 20));
        /* Playtester 2026-11-16 (fresh logs, 60 GB card with ~850 MB free): the whole process stood still for 22-34 s several times per session (no log line, no TICK, ~9 frames in 22 s; the
         * threads' run times and lock waits did not move: the process was not scheduled) and the sessions ended shortly after a stall, with no exit line. A nearly full card is the one thing
         * those two devices differ in from the healthy logs (a 240 GB card with 91 GB free). HYPOTHESIS: card stalls (a slow free-space search on a full card). Less to write: the periodic
         * play lines go quiet (TICK etc. every 60 s) and the heartbeat / screenshot-request poll run at a tenth of the rate. */
        if (fr < (2048ull << 20)) { g_lowspace = 1; if (!g_log_quiet) g_log_quiet = 1; lg("WARN  ux0 has only %llu MB free: a nearly full memory card can stall the whole game for 20+ s; free some space (5 GB or more). Quiet log + slow heartbeat on.", (unsigned long long)(fr >> 20)); }
    } }
#ifdef SA2V_HAVE_OPTSCREEN
    if (g_optscreen) {   /* SA Mod Manager options screen (runtime/native/sa2v_optscreen.c): before the guest window and GXM exist */
        char info[640]; SceIoStat st;
        const int want = sa2v_optscreen_wanted(info, sizeof info);
        const int first = g_optscreen == 3 && sceIoGetstat(ROOT "/options.cfg", &st) < 0;
        lg("INFO  launch: %s; options_screen=%d", info, g_optscreen);
        if (want || first || g_optscreen == 2) {
            const int r = sa2v_optscreen_run(ROOT "/options.cfg", optscreen_log);
            if (r == SA2V_OS_EXIT) { log_go_sync("options screen exit", 2000000u); lg("DONE  options screen closed with Circle: exit"); sceKernelExitProcess(0); }
        }
    }
#endif
#if defined(SA2V_HAVE_NSH) && defined(SA2V_HAVE_OPTSCREEN)
    {   /* user settings: options.cfg wins over run.cfg/play.cfg shadows=; run.cfg force_shadows= wins over both (tests) */
        extern int sa2v_shadows; int v = -1;
        const int r = 0; (void)v;   /* pt28 U7: the Shadows row is gone; options.cfg shadows= (old mirror values) is ignored, the Graphics profile decides */
        if (g_force_shadows >= 0) sa2v_shadows = g_force_shadows;
        lg("INFO  shadows %d (%s)", sa2v_shadows, g_force_shadows >= 0 ? "run.cfg force_shadows" : r == 1 ? "options.cfg" : "run.cfg or default");
    }
#endif
#ifdef SA2V_HAVE_OPTSCREEN
    {   /* user setting: options.cfg draw_dist= (GAME SETTINGS "Draw distance": 0 full, 1 far 2000, 2 near 1500) wins over
         * run.cfg landtable_dist= (units, already parsed into sa2v_landtable_dist); run.cfg force_landtable_dist= (units)
         * wins over both (A/B tests); none = 0 (the game's own distance). runtime/native/sa2v_drawdist.c */
        int v = -1; const int r = 0;   /* pt28 U8: the Draw Distance row is gone; options.cfg draw_dist= is ignored (run.cfg keys still work) */
        const char *src = "run.cfg or default";
        if (g_force_landtable_dist >= 0) { sa2v_landtable_dist = g_force_landtable_dist; src = "run.cfg force_landtable_dist"; }
        else if (r == 1 && v >= 0 && v < SA2V_DRAW_DIST_LEVELS) { sa2v_landtable_dist = sa2v_draw_dist_units(v); src = "options.cfg draw_dist"; }
        lg("INFO  landtable_dist %d (%s)", sa2v_landtable_dist, src);
        {   /* Graphics profile (sa2v_gfxprofile.h): run.cfg force_gfx_profile > options.cfg gfx_profile > run.cfg gfx_profile > 0 Original; explicit relax keys / force_shadows keep their value */
            extern int sa2v_shadows;
            int pv = -1; const int pr = sa2v_optfile_get_int(ROOT "/options.cfg", "gfx_profile", &pv);
            int prof = g_gfxp_force >= 0 ? g_gfxp_force : (pr == 1 && pv >= 0 && pv <= 2) ? pv : g_gfxp_run;
            if (prof < 0 || prof > 2) prof = 0;
            g_gfx_profile = prof;
            gfxp_apply_now(prof);
            {   extern int sa2v_ne_shadow, sa2v_ne_shadow_every, sa2v_ne_chao, sa2v_deform_nat3; extern int sa2v_ne_ptcl_sort __attribute__((weak));
                lg("INFO  gfx_profile %d (%s) -> shadows %d shadow_reuse %d deform %d chao_pose %d chao_far %d ptcl %d ne_shadow %d every %d ne_chao %d ptcl_sort %d deform_nat3 %d (explicit mask %u)", prof,
                   g_gfxp_force >= 0 ? "run.cfg force_gfx_profile" : pr == 1 ? "options.cfg" : "run.cfg or default", sa2v_shadows,
                   sa2v_relax_shadow_reuse, sa2v_relax_deform, sa2v_relax_chao_pose, sa2v_relax_chao_far, sa2v_relax_ptcl,
                   sa2v_ne_shadow, sa2v_ne_shadow_every, sa2v_ne_chao, &sa2v_ne_ptcl_sort ? sa2v_ne_ptcl_sort : -1, sa2v_deform_nat3, g_rx_explicit); }
        }
        sa2v_relax_boot_log(cpu_callback_line);
        sa2v_ne_boot_log(cpu_callback_line);
    }
#endif
    if (g_trace) { g_trace_fd = sceIoOpen(ROOT "/trace.txt", SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0777); sa2v_glue_lookup_trace = lookup_trace; }

    if (g_nowindow) {   /* diagnostics: an idle app with no big allocation */
        lg("DIAG  nowindow: idling");
        for (unsigned v = 0; v < 60 * 40; v++) { sceKernelDelayThread(16666); if (v % 60 == 0) lg("DIAG  idle %u", v); }
        finish("nowindow done", 0);
    }
    {   /* how much memory this process has (the window needs one block of ~198 MB) */
        SceKernelFreeMemorySizeInfo mi; mi.size = sizeof mi;
        int r = sceKernelGetFreeMemorySize(&mi);
        unsigned lo = 0, hi = 512;
        while (lo < hi) { unsigned m = (lo + hi + 1) / 2; SceUID b = sceKernelAllocMemBlock("probe", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, m << 20, NULL);
                          if (b >= 0) { sceKernelFreeMemBlock(b); lo = m; } else hi = m - 1; }
        lg("INFO  free memory r=%#x user %u MB cdram %u MB phycont %u MB; largest USER_RW block %u MB", (unsigned)r,
           (unsigned)(mi.size_user >> 20), (unsigned)(mi.size_cdram >> 20), (unsigned)(mi.size_phycont >> 20), lo);
    }
    /* guest window: one block, [WINDOW_LO, WINDOW_HI) */
    uint32_t sz = (SA2V_WINDOW_HI - SA2V_WINDOW_LO + 0xFFFFFu) & ~0xFFFFFu;
    SceUID blk = sceKernelAllocMemBlock("sa2v_window", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, sz, NULL);
    void *base = NULL;
    if (blk < 0 || sceKernelGetMemBlockBase(blk, &base) < 0) { log_go_sync("fatal", 1000000u); lg("FATAL guest window %u MB: alloc %#x", sz >> 20, (unsigned)blk); sceKernelExitProcess(1); }
    g_mem = (uint8_t *)base - SA2V_WINDOW_LO;
    g_guest = g_mem;
    { int nz = 0; for (uint32_t i = 0; i < sz; i += 4096) nz += ((uint8_t *)base)[i] != 0; lg("INFO  guest window %u MB at %p (mem base %p), nonzero sampled pages %d", sz >> 20, base, (void *)g_mem, nz); }

    uint32_t entry = load_pe(EXE_PRIMARY);
    if (!entry) entry = load_pe(EXE_FALLBACK);
    if (!entry) { log_go_sync("fatal", 1000000u); lg("FATAL no PE image"); sceKernelExitProcess(1); }

    sa2v_rt_init_default(&g_rt, g_mem);
    { extern void sa2v_sync_init_lwmutex(void); sa2v_sync_init_lwmutex(); }
    sa2v_rt_set_current(&g_rt);
    g_rt.clock = sa2v_clock_vita;
    g_rt.on_trap = on_trap; g_rt.on_exit = on_exit_cb;
    g_rt.trace = g_trace; g_rt.trace_fn = trace_line;   /* the per-call line (snprintf) cost ~12 us on every import (PROF): only with trace=1 */
    sa2v_coverage cov = sa2v_imports_bind();
    sa2v_sched_cfg c; sa2v_sched_cfg_default(&c);
    c.native_sections = g_native;   /* file reads (~34 ms each on the Vita) run while other guest threads run */
    c.worker_stack_bytes = (g_guest_stack_kb < 64 ? 64u : g_guest_stack_kb) << 10; c.main_stack_bytes = (g_main_stack_kb < 256 ? 256u : g_main_stack_kb) << 10;
    lg("INFO  memory: guest heap %u MB (SA2V_HEAP_MB), guest window %u MB, host stacks main %u KB, guest threads %u KB each",
       (unsigned)((SA2V_HEAP_END - SA2V_HEAP_BASE) >> 20), (unsigned)((SA2V_WINDOW_HI - SA2V_WINDOW_LO) >> 20), c.main_stack_bytes >> 10, c.worker_stack_bytes >> 10);   /* user memory is tight: 1 MiB stacks for ~13 threads left none for the GPU rings (call to 0 at 8 s) */
    c.run = sa2v_glue_run;
    c.guest_stack_base = SA2V_TSTACK_BASE; c.guest_stack_stride = SA2V_GUEST_STACK_STRIDE;
    c.main_cores = g_main_cores;
    { extern unsigned sa2v_snd_pin_def; sa2v_snd_pin_def = g_own_cores & 7u ? g_own_cores & 7u : 6u; }
    if (g_snd_core) { c.own_threads = 1; c.own_cores = g_own_cores; c.baton_cores = g_baton_cores; c.native_cores = g_native_cores & 7u; c.own_spin = g_own_spin; c.own_prio = g_own_prio; c.native_boost = g_native_boost;
                      c.own_place = (g_n_own_core_of || g_n_own_prio_of) ? own_place : NULL; c.own_diag = g_own_diag; c.rl_handoff_us = g_rl_handoff;
                      c.wait_release = g_rl_wait_release != 0; c.own_switched = sa2v_glue_set_own; }
    sa2v_sched_init(&g_s, &g_rt, &c);
    sa2v_glue_init(&g_rt, g_mem, sa2v_glue_table, sa2v_glue_table_n);
    { extern void sa2v_aud_diag_set_mem(const uint8_t *); extern int sa2v_aud_diag; sa2v_aud_diag_set_mem(g_mem);
      if (sa2v_aud_diag) { extern int sa2v_snd_tick_log; sa2v_snd_tick_log = 1; lg("INFO  aud_diag %d active (AUDDIAG + AUD2 + SNDPOOL forced on even with log_quiet)", sa2v_aud_diag); } }
    lg("INFO  scheduling: main_cores %#x own_prio %d (0 = default)", g_main_cores, g_own_prio);
    { extern int sa2v_audio_native; extern int sa2v_aud_diag; if (sa2v_audio_native && !g_snd_core) { lg("INFO  audio_native %d needs snd_core=1 (own-core sound threads): forced to 0", sa2v_audio_native); sa2v_audio_native = 0; }
      lg("INFO  audio_native %d (docs/AUDIO_REDESIGN.md; 0 = original audio path)", sa2v_audio_native);
      if (sa2v_audio_native) { extern void (*sa2v_aud2_log_sink)(const char *); if (!g_log_quiet || sa2v_aud_diag) sa2v_aud2_log_sink = aud2_log_sink; } }   /* AUD2 stats line every ~10 s (queued, printed by the watchdog) */
    if (g_snd_core && g_rl_wait_release) {
        extern void *(*sa2v_gfx_wait_begin)(void); extern void (*sa2v_gfx_wait_end)(void *);
        sa2v_gfx_wait_begin = gfx_wait_begin; sa2v_gfx_wait_end = gfx_wait_end;
        lg("INFO  rl_wait_release 1 (GXM producer waits in locked D3D9 calls drop the runtime lock; the baton stays)");
    }
    if (g_snd_core && (g_rl_fast || g_rl_diag)) {
        extern int sa2v_glue_rl_diag; sa2v_glue_rl_diag = g_rl_diag;
        if (g_rl_fast) { sa2v_import_fast_init(); sa2v_rl_fast = 1; }
        extern int sa2v_cs_handoff;
        lg("INFO  rl_fast %d (own threads: thread-local / clock / Interlocked / critical-section imports without the runtime lock%s), rl_diag %d",
           sa2v_rl_fast, sa2v_cs_handoff ? "; CS part off: cs_handoff=1" : "", g_rl_diag);
    }
    if (g_rl_hold) { extern int sa2v_glue_hold_diag, sa2v_rl_hold_diag; sa2v_glue_hold_diag = 1; sa2v_rl_hold_diag = 1; }
    if (g_lock_release) lg("INFO  lock_release %d (1 VFS opens/probes, 2 LoadLibrary, 4 D3DX decode+mips, 8 LoadSurfaceFromSurface)%s", g_lock_release, g_snd_core && g_rl_wait_release ? "" : "; INACTIVE: needs snd_core=1 and rl_wait_release=1");
    if (g_hitch_ms || g_rl_hold || g_rl_handoff) lg("INFO  dips: hitch_log %u ms, rl_hold_diag %d, rl_handoff %u us%s", g_hitch_ms, g_rl_hold, g_rl_handoff, g_snd_core ? "" : " (needs snd_core=1: handoff / hold counters inactive)");
    if (g_snd_core && (g_n_own_core_of || g_n_own_prio_of || g_own_diag || (g_own_cores & 8u))) {
        char b[200]; int n = 0; b[0] = 0;
        for (int i = 0; i < g_n_own_core_of && n < 180; i++) n += snprintf(b + n, sizeof b - n, " %#x:core%d", g_own_core_of[i].va, g_own_core_of[i].v);
        for (int i = 0; i < g_n_own_prio_of && n < 180; i++) n += snprintf(b + n, sizeof b - n, " %#x:prio%d", g_own_prio_of[i].va, g_own_prio_of[i].v);
        lg("INFO  own placement:%s; own_diag %d%s", n ? b : " none", g_own_diag,
           (g_own_cores & 8u) ? "; WARNING own_cores bit 3 is ignored (sa2v_plat_set_cores uses cores 0-2): use own_core_of=VA:3" : "");
    }
    if (g_snd_core && g_cri_own >= 0) {
        const int effective = sa2v_sched_cri_own_effective_mask(g_cri_own);
        lg("INFO  cri_own requested %d effective %d (ADX FS server 0x7c5910 %s, Sofdec server 0x7c53f0 %s; own core %d prio %d; ADX FS forced baton after Vita City Escape A/B)",
           g_cri_own, effective, effective & 1 ? "own" : "baton", effective & 2 ? "own" : "baton", g_cri_own_core, g_cri_own_prio);
    }
    if (g_snd_core) { sa2v_glue_parallel = par_thread; lg("INFO  snd_core: %d sound threads on their own cores (mask %#x, baton %#x, native sections %#x, native_boost %d, spin %u)", g_nown, g_own_cores, g_baton_cores, g_native_cores & 7u, g_native_boost, g_own_spin); }
    else if (g_parallel) { sa2v_glue_parallel = par_thread; lg("INFO  parallel mode: guest thread starting at %#x runs without the baton", g_parallel); }
    { extern int sa2v_cs_handoff; lg("INFO  cs_handoff %d (LeaveCriticalSection hands a contended CS to its oldest waiter)", sa2v_cs_handoff); }
#ifdef SA2V_HAVE_MODS
    { extern void sa2v_mods_init(const char *, void (*)(const char *)); sa2v_mods_init(ROOT, mods_log); }
#endif
#ifdef SA2V_HAVE_BOOTSTAGE
    { extern int sa2v_bootstage_level, sa2v_bootstage_character, sa2v_bootstage_mission;
      sa2v_bootstage_level = g_boot_stage; sa2v_bootstage_character = g_boot_char; sa2v_bootstage_mission = g_boot_mission;
      extern int sa2v_glow_reload; extern void (*sa2v_glowtest_log)(const char *); sa2v_glowtest_log = d3d9_diag_log;
      if (sa2v_glow_reload) {
          /* Fixture input is injected later by the mods filter; unrelated input/route automation must stay neutral. */
          g_pad_real = 0; g_bench_route = 0;
          lg("INFO  glow_reload=%d TEST ONLY: original drop + Quit/reenter Pyramid Cave; pad_real=0 bench_route=0; binding coverage is not visual proof", sa2v_glow_reload);
      }
      if (g_boot_stage >= 0) lg("INFO  boot_stage=%d char %d mission %d (TEST ONLY: intro/title/menus skipped, no saves)", g_boot_stage, g_boot_char, g_boot_mission); }
    if (g_imp_map) {   /* ARM vitalink stubs: movw r12,#lo; movt r12,#hi; bx r12 (16 bytes each). Range around sceKernelLockLwMutex's stub; offline: name = nm entry at (stub - anchor + nm anchor) */
        extern int sceKernelLockLwMutex(); const uint32_t an = (uint32_t)(uintptr_t)&sceKernelLockLwMutex & ~1u;
        for (uint32_t st = an - 0x1000u; st < an + 0x200u; st += 4u) {
            const uint32_t w0 = *(const volatile uint32_t *)(uintptr_t)st, w1 = *(const volatile uint32_t *)(uintptr_t)(st + 4u);
            if ((w0 & 0x0FF0F000u) != 0x0300C000u || (w1 & 0x0FF0F000u) != 0x0340C000u) continue;   /* movw r12 / movt r12 */
            const uint32_t t = ((w1 >> 4 & 0xF000u) | (w1 & 0xFFFu)) << 16 | (w0 >> 4 & 0xF000u) | (w0 & 0xFFFu);
            lg("IMPMAP %08x %+d -> %08x", st, (int)(st - an), t);
        }
    }
#endif
    { extern int sa2v_frameskip_mode, sa2v_frameskip_max;
      sa2v_frameskip_mode = g_frameskip; sa2v_frameskip_max = g_frameskip_max < 1 ? 1 : g_frameskip_max > 8 ? 8 : g_frameskip_max;
      if (g_frameskip) lg("INFO  frameskip %s (max %d ticks per frame)", g_frameskip < 0 ? "auto" : "fixed", sa2v_frameskip_max);
      { extern int sa2v_fmvsync; if (sa2v_fmvsync) lg("INFO  fmvsync %d (%s)", sa2v_fmvsync, sa2v_fmvsync == 1 ? "CRI 60 Hz catch-up + event movie passes on the CRI clock" : sa2v_fmvsync == 3 ? "CRI 60 Hz catch-up only" : sa2v_fmvsync == 4 ? "event movie passes on the CRI clock only" : "measure only"); } }
    pace_init(&sa2v_pace_st, 1000000.0 / 59.94, 2);   /* statistics always; the policy only with frame_pace= and frameskip=auto */
    if (g_frame_pace > 0 && g_frameskip < 0) { sa2v_pace_st.nmax = g_frame_pace > PACE_N_MAX ? PACE_N_MAX : g_frame_pace; sa2v_pace_on = 1; }
    lg("INFO  frame_pace %s (n max %d)", sa2v_pace_on ? "ON" : "off", sa2v_pace_st.nmax);
    { extern int sa2v_loadwait_mode; extern void (*sa2v_loadwait_log)(const char *);
      sa2v_cri_stopwait_log = g_log_quiet ? NULL : cristop_wait_log;
      { extern int sa2v_musiclat_on, sa2v_music_kick_ms; extern void sa2v_musiclat_set_log(void (*)(const char *)); extern void sa2v_musiclat_install(void);
        sa2v_musiclat_set_log(cristop_wait_log); sa2v_musiclat_install();   /* RG5: hooks only when music_lat / music_kick is set */
        { extern int sa2v_music_early; lg("INFO  music_lat %d music_kick %d ms music_early %d", sa2v_musiclat_on, sa2v_music_kick_ms, sa2v_music_early); } }
      sa2v_cri_wait_io_busy = &sa2v_game_io_busy;
      sa2v_loadwait_log = g_log_quiet ? NULL : loadwait_log;   /* log_quiet: no per-load LOADWAIT lines (main thread) */
      extern void (*sa2v_d3d9_diag_log)(const char *); sa2v_d3d9_diag_log = d3d9_diag_log;   /* QUADDIAG (log_ui_draws=1) */
      { extern void (*sa2v_landblock_log)(const char *); extern int sa2v_land_block_union; sa2v_landblock_log = d3d9_diag_log;   /* LANDBLK lines (main thread, <= 40 a boot) */
        lg("INFO  land_block_union %d (land blocks also from the player cell: docs/LAND_BLOCKS.md)", sa2v_land_block_union); }
      lg("INFO  loadwait %d (loading-screen poll: 0 = busy-spin, N = block N ms, -1 = yield)", sa2v_loadwait_mode); }
    { extern int sa2v_cri_stopwait_mode; extern unsigned sa2v_cri_stopwait_spin; extern int sa2v_read_timing_ms;
      lg("INFO  cri_stopwait %d spin %u (CRI ADX stop-and-wait: 0 = the game's spin, N = sleep N us per pass, -M = Sleep(M ms)); cri_wait_block %u us; read_timing %d",
         sa2v_cri_stopwait_mode, sa2v_cri_stopwait_spin, sa2v_cri_wait_block_us, sa2v_read_timing_ms); }
    if (g_thunk_prof) { sa2v_glue_profile_reset(); sa2v_glue_clock = prof_clock; }   /* pt5-native: the 512 KB profile table is allocated here (lazy), not in .bss; two clock reads per import call: only when asked (run.cfg thunk_prof=1) */
    sa2v_glue_install_hooks(&g_rt);
    sa2v_win_attach(&g_win, &g_rt);
    sa2v_com_attach(&g_com, &g_rt, 0);
    sa2v_steam_attach(&g_steam, &g_com);
    sa2v_input_attach(&g_in, &g_rt, &g_com);
    sa2v_pad_platform_init();
    sa2v_input_set_pad_source(&g_in, pad_read_diag, NULL);   /* real pad (+ bench_route's scripted pad) with the INPUT audit counters */
    if (!g_pad_real) lg("INFO  pad_real=0 (TEST ONLY: the real pad is ignored once the level runs)");
    { extern int sa2v_pad_per_tick; extern const int sa2v_padtick_available;
      if (g_pad_per_tick && !sa2v_padtick_available) lg("WARN  pad_per_tick=1 ignored: this build has no 0x77E780 wrapper (tools/vita_fsk_obj.sh)");
      sa2v_pad_per_tick = g_pad_per_tick && sa2v_padtick_available;
      if (sa2v_pad_per_tick) lg("INFO  pad_per_tick=1: one buffered pad sample per logic tick (docs/FIDELITY_TICK.md)"); }
    if (g_bench_route) lg("INFO  bench_route=%d (TEST ONLY: scripted pad for %u ticks from the first poll with the player controllable)", g_bench_route, RT_TICKS());
    g_fsb = sa2v_fsb_vita; g_fsb.open = fsb_open; g_fsb.stat = fsb_stat; g_fsb.list = fsb_list;
    sa2v_vfs_init(&g_vfs, &g_fsb, "C:\\SA2", GAME_ROOT, SAVE_ROOT);
    sa2v_vfs_attach(&g_vfs, &g_rt);
    sa2v_dll_attach(&g_rt, &g_vfs);                     /* resource/gd_PC/DLL/Win32/Data_DLL.dll */
    if (g_vfs_index) { extern int sa2v_vfs_index_start(sa2v_vfs *, int, int, int); const int ok = sa2v_vfs_index_start(&g_vfs, g_vfs_index, g_vfs_index_persist, g_vfs_index_prio); lg("INFO  vfs_index %d (persist %d, prio %d): game tree %s (code %d)", g_vfs_index, g_vfs_index_persist, g_vfs_index_prio, ok > 0 ? "indexing on a host thread" : "NOT started", ok); }
    if (g_dll_preload) { extern int sa2v_dll_preload(sa2v_rt *, const char *); const int ok = sa2v_dll_preload(&g_rt, "resource/gd_PC/DLL/Win32/Data_DLL.dll"); lg("INFO  dll_preload %d: Data_DLL.dll %s", g_dll_preload, ok ? "mapping on a host thread" : "NOT started (not found / threads unavailable)"); }
    {   /* the Steam launcher writes Config/UserConfig.cfg; we supply it (Vita screen size) in the save overlay */
        mk(SAVE_ROOT "/Config");
        SceIoStat st;
        if (sceIoGetstat(SAVE_ROOT "/Config/UserConfig.cfg", &st) < 0) {
            static const char cfg[] = "<?xml version=\"1.0\" ?>\n<Configs FullScreen=\"1\" Display=\"0\" Width=\"960\" "
                                      "Height=\"544\" RefreshRate=\"60\" Language=\"" SA2V_TEXT("0", "3") "\" Analytics=\"0\" />\n";
            SceUID f = sceIoOpen(SAVE_ROOT "/Config/UserConfig.cfg", SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0777);
            if (f >= 0) { sceIoWrite(f, cfg, sizeof cfg - 1); sceIoClose(f); }
            lg("INFO  wrote " SAVE_ROOT "/Config/UserConfig.cfg -> %#x", (unsigned)f);
        }
    }
    sa2v_audio_attach(&g_au, &g_rt, &g_com);
    if (g_audio) { sa2v_audio_backend be; sa2v_audio_backend_vita(&be); sa2v_audio_set_backend(&g_au, &be); }
    else lg("INFO  audio output off (run.cfg audio=0)");
    sa2v_d3d9_lvl_cache = g_lvl_cache; sa2v_d3d9_defer_release = g_defer_release; sa2v_d3d9_fe_fast = (g_fe_fast >= 0 && g_fe_fast <= 2) ? g_fe_fast : 0;
    sa2v_d3d9_pmerge = (g_pmerge >= 0 && g_pmerge <= 2) ? g_pmerge : 0;
    if (sa2v_d3d9_pmerge) lg("INFO  particle_merge %d (docs/PMERGE.md)", sa2v_d3d9_pmerge);
    if (!strcmp(g_gfx, "gxm")) {
        sa2v_gxm_config gc; sa2v_gxm_config_default(&gc);
        gc.cache_dir = ROOT "/shaders"; gc.log_path = ROOT "/gxm.log"; gc.pool_mb = g_pool_mb; gc.debug_white_tex = g_white_tex; gc.log_ui_draws = g_log_ui_draws; gc.finish_each_frame = g_finish; gc.rt_finish = g_rt_finish; gc.no_defer_clear = g_no_defer_clear;
        gc.no_fast_pipe = !g_fast_pipe; gc.no_uniform_memcpy = !g_ub_memcpy; gc.no_incr_consts = !g_incr_consts; gc.no_tex_cache = !g_tex_cache; gc.stat_every = g_gxm_stat; gc.pipe_any_prim = g_pipe_any_prim;
        gc.gpustat_every = g_gpustat; gc.gpustat_sink = gpustat_sink; gc.rt_tiled = g_rt_tiled; gc.rt_prebuild = g_rt_prebuild; gc.scene_merge = g_scene_merge; gc.depth_keep = g_depth_keep; gc.main_scenes_per_frame = g_main_spf; gc.rt_scenes_per_frame = g_rt_spf; gc.diag_half_res = g_half_res; gc.mask_res = g_mask_res; gc.mask_fmt8 = g_mask_fmt8; gc.ps_nopow = g_ps_nopow; gc.ld_after_vfs = g_ld_after_vfs; gc.shark_opt = g_shark_opt; gc.shark_fast = g_shark_fast; if (g_param_kb) gc.param_buffer_kb = g_param_kb;
        gc.ps_ivar = g_ps_ivar; sa2v_gxm_set_ivar_live(g_ps_ivar_live); gc.vs_prune = g_vs_prune; gc.bb_alpha = g_bb_alpha; gc.var_preload = g_var_preload; gc.io_async = g_io_async; gc.var_async = g_var_async; gc.var_compile_max = g_var_compile_max; gc.shd_prefetch = g_shd_prefetch; gc.diag_frag = g_diag_frag; gc.diag_noraster = g_diag_noraster; gc.diag_nodraw = g_diag_nodraw; if (g_ring_kb) gc.ring_kb = g_ring_kb;
        { extern int sa2v_hud_corners; extern struct { float delta, left_max, right_min, up, life_down, action, top_max, bottom_min, left_out, left_up, life_out, row_in, row_down, pause_in, pause_down; } sa2v_hud_cfg_g; sa2v_hud_corners = g_hud_corners; sa2v_hud_cfg_g.delta = (float)g_hud_delta; }
        sa2v_gfx_backend gbe = sa2v_gfx_gxm_backend(&gc);
        if (g_gxm_thread) {
            extern volatile uint32_t sa2v_cur_fn;
            sa2v_gfx_thread_cfg tc; sa2v_gfx_thread_cfg_default(&tc);
            tc.ring_kb = g_gxm_thread_kb; tc.core = g_gxm_thread_core; tc.batch = g_gxm_thread_batch; tc.spin = g_gxm_thread_spin;
            tc.frames_ahead = g_gxm_thread_ahead; tc.stack_kb = g_gxm_thread_stack_kb; tc.verify = g_gxm_thread_verify; tc.main_phase = &sa2v_cur_fn; tc.delta_v2 = g_gxm_delta == 2; tc.plock = g_gxm_plock;
            sa2v_gxm_phase_sink(&sa2v_gfx_thread_fn);
            gbe = sa2v_gfx_thread_backend(&gbe, &tc, &g_gxt);
            sa2v_d3d9_fe_job_thread(g_gxt, g_gxm_delta == 2);   /* native-mt A / F: the front end's job context and UP arenas reach the submission thread through this */
            if (!g_gxt) sa2v_gxm_phase_sink(NULL);
            lg("INFO  gxm_thread: %s core %d ring %u KB batch %u spin %u ahead %u verify %d delta v%d plock %d", g_gxt ? "on" : "FAILED (direct)",
               g_gxm_thread_core, g_gxm_thread_kb, g_gxm_thread_batch, g_gxm_thread_spin, g_gxm_thread_ahead, g_gxm_thread_verify, g_gxm_delta == 2 ? 2 : 1, g_gxm_plock);
            if (g_gxt) { extern void (*volatile sa2v_glue_park_hook)(void); sa2v_glue_park_hook = gxt_park_release;   /* gxm_plock=1: a parked owner gives the lock back */
                         extern void (*volatile sa2v_sched_block_hook)(void); sa2v_sched_block_hook = gxt_park_release; }   /* ... and so does a blocking one (sched waits, contended runtime lock: the neon25b-plock1-ng freeze) */
        }
        bench_wrap(&gbe);   /* BENCH frame statistics: two clock reads per Present */
        { extern int sa2v_diag_nodisp, sa2v_diag_nod3d, sa2v_frametrace; extern void sa2v_frametrace_start(const sa2v_gfx_thread_stats *);
          sa2v_frametrace_start(g_gxt ? sa2v_gfx_thread_stats_get(g_gxt) : NULL);
          if (sa2v_diag_nodisp || sa2v_diag_nod3d || sa2v_frametrace || g_diag_nodraw)
              lg("INFO  TEST KEYS diag_nodisp %d diag_nod3d %d diag_nodraw %d frametrace %d s (gxm_thread %s%s)", sa2v_diag_nodisp, sa2v_diag_nod3d, g_diag_nodraw, sa2v_frametrace,
                 g_gxt ? "on" : "OFF", sa2v_diag_nod3d && !g_gxt ? ": diag_nod3d=1 and 3 need gxm_thread=1 (3 does nothing without it), only level 2 acts" : ""); }
        int r = sa2v_d3d9_attach(&g_d3, &g_com, &gbe);
        g_d3.cfg.tex_source_diag = (uint32_t)g_tex_source_diag; g_d3.cfg.no_upload_dedup = !g_upload_dedup; g_d3.cfg.dedup_borrowed = g_upload_dedup == 2; g_d3.cfg.no_upload_borrow = !g_upload_borrow;
        { int nu = sa2v_d3d9_enable_unlocked_binds(&g_d3); lg("INFO  d3d switches: lvl_cache %d, defer_release %d (%d methods unlocked), pipe_any_prim %d, fe_fast %d", g_lvl_cache, g_defer_release, nu, g_pipe_any_prim, sa2v_d3d9_fe_fast); }
        lg("INFO  D3D9 front end with the GXM backend: attach -> %d", r);
    } else if (!strcmp(g_gfx, "rec")) {   /* record the D3D9 stream on the card (replay it on the Mac: render_frame.py) */
        static sa2v_rec rec; static FILE *rf;
        rf = fopen(ROOT "/vita.sa2s", "wb");
        sa2v_rec_init(&rec, rec_capped_sink, rf);
        static sa2v_gfx_backend rbe; rbe = sa2v_rec_backend(&rec, &g_d3);
        int r = sa2v_d3d9_attach(&g_d3, &g_com, &rbe);
        lg("INFO  D3D9 front end with the recording backend (%s): attach -> %d", rf ? "file open" : "file FAILED", r);
    } else {
        int r = sa2v_d3d9_attach(&g_d3, &g_com, NULL);
        lg("INFO  D3D9 front end with the null backend: attach -> %d", r);
    }
    unsigned unmatched = 0, patched = sa2v_glue_patch_iat(SA2V_IMAGE_BASE, &unmatched);
    lg("INFO  imports bound real %u stub %u hook %u trap %u; IAT entries patched %u (unmatched %u); %u translated functions; entry %#x",
       cov.real, cov.stub, cov.hook, cov.trap, patched, unmatched, sa2v_glue_table_n, entry);

    /* above the guest threads (0x10000100): equal-priority Vita threads are not time-sliced, so a busy guest thread
     * starved the watchdog and its log stopped at 13.6 s while the game may still have been running */
    /* cores 1-2 only (core-0 audit Q1, 2026-12-11): it writes beat.txt, stats shot.req and calls mallinfo() every 0.5 s above main's priority */
    SceUID wd = sceKernelCreateThread("sa2v_watchdog", watchdog, 0x40, 0x4000, 0, 0x60000, NULL);
    lg("INFO  watchdog thread create -> %#x", (unsigned)wd);
    if (wd >= 0) sceKernelStartThread(wd, 0, NULL);
    SceUID pt = sceKernelCreateThread("sa2v_preempt", preempt_ticker, 0x60, 0x2000, 0, 0x60000, NULL);   /* cores 1-2 only (Q1): it only stores a flag */
    lg("INFO  preempt ticker thread create -> %#x", (unsigned)pt);
    if (pt >= 0) sceKernelStartThread(pt, 0, NULL);
    if (g_hang_ms) {   /* diagnostic hang reporter: priority 64, lock-free, own writer thread (work/audio-freeze/RESULT.md) */
        sa2v_hangrep_add_thread(sceKernelGetThreadId(), "main(host)"); sa2v_hangrep_add_thread(wd, "sa2v_watchdog");
        sa2v_hangrep_add_thread(pt, "sa2v_preempt");   /* the mixer thread (sa2v_audio) is added by the reporter itself */
        sa2v_hangrep_cfg hc; memset(&hc, 0, sizeof hc);
        hc.threshold_ms = g_hang_ms < 500u ? 500u : g_hang_ms; hc.unstick = g_hang_unstick; hc.frames = &g_d3.frames;
        hc.rt = &g_rt; hc.sched = &g_s; hc.log = cpu_callback_line; hc.arm_frames = g_hang_arm; hc.kinfo = g_hang_kinfo; hc.beat = &g_wd_beat;
        lg("INFO  hang_report %u ms, arm at frame %u, kinfo %d, hang_unstick %d -> %d", hc.threshold_ms, g_hang_arm, g_hang_kinfo, g_hang_unstick, sa2v_hangrep_start(&hc));
    }
    if (sa2v_abl_has("vtx_pool") && g_vtx_pool < 2) g_vtx_pool_park = g_vtx_pool ? g_vtx_pool : 1, g_vtx_pool = 2;   /* live A/B: boot the pool, then park the second worker for a base value of 1 (0 = single FIFO worker cannot be switched to live) */
    const int vj_live_paused = sa2v_abl_has("vtx_jobs") && g_vtx_jobs == 0;   /* live A/B on vtx_jobs from a 0 base: start the worker, then pause it */
    if (vj_live_paused) g_vtx_jobs = 1;
    if (g_vtx_jobs == 1 || g_vtx_jobs == 2) {   /* deferred vertex jobs: worker on user core 3, priority below every audio thread (sa2v_vtxjob.h); 2 = verify on the Vita too (2026-10-29: hardware exactness check, VTXJOB line counts verify regs/mem/gather mismatches) */
        sa2v_vj_cfg vc; sa2v_vj_cfg_default(&vc);
        vc.mode = g_vtx_jobs; vc.core = g_vtx_jobs_core; vc.prio = g_vtx_jobs_prio; if (g_vtx_jobs_spin >= 0) vc.spin = (uint32_t)g_vtx_jobs_spin;
        vtx_pool_cfg(&vc);
        if (vc.prio < 161) vc.prio = 161;                                   /* the sound threads run at 160, the mixer at 96 */
        if (g_own_prio > 0 && vc.prio <= g_own_prio) vc.prio = g_own_prio + 1;
        if (vc.prio > 191) vc.prio = 191;
        const int r = sa2v_vj_start(&vc);
        lg("INFO  vtx_jobs core %d prio %d spin %u -> %d (%s) vtx_clip %d", vc.core, vc.prio, vc.spin, r, r ? "OFF: everything inline" : "on", sa2v_vj_clip);
        if (g_vtx_pool_park == 1 && !r) lg("INFO  vtx_pool: ab_live base value 1: second worker parked -> %d", sa2v_vj_pool_set(1));
        if (vj_live_paused) { g_vtx_jobs = 0; lg("INFO  vtx_jobs: ab_live base value 0: worker started for live switching, hooks paused -> %d", r ? -1 : sa2v_vj_pause(1)); }
    }
    {   /* deform job (run.cfg deform_job=1|2, default 0; docs/DEFORM_JOB.md): needs deform_nat=1 and the core-3 worker of
         * vtx_jobs; with vtx_jobs off the worker alone is started (same core / priority rules, no 0x42D500 hooks) */
        extern int sa2v_deform_job, sa2v_deform_nat;
        g_deform_job_base = sa2v_deform_job;
        { extern int sa2v_deform_nat2; g_deform_nat2_base = sa2v_deform_nat2; }
        { extern int sa2v_deform_nat3; g_deform_nat3_base = sa2v_deform_nat3; }
        const int dj_live0 = sa2v_abl_has("deform_job") && sa2v_deform_job == 0;   /* live A/B from a 0 base: start the worker */
        if (dj_live0) sa2v_deform_job = 1;
        if (sa2v_deform_job) {
            int r = 0;
            if (!sa2v_deform_nat) r = -10;
            else if (!sa2v_vj_worker_alive()) {
                sa2v_vj_cfg vc; sa2v_vj_cfg_default(&vc);
                vc.core = g_vtx_jobs_core; vc.prio = g_vtx_jobs_prio; if (g_vtx_jobs_spin >= 0) vc.spin = (uint32_t)g_vtx_jobs_spin;
                vtx_pool_cfg(&vc);
                if (vc.prio < 161) vc.prio = 161;
                if (g_own_prio > 0 && vc.prio <= g_own_prio) vc.prio = g_own_prio + 1;
                if (vc.prio > 191) vc.prio = 191;
                r = sa2v_vj_worker_start(&vc);
            }
            lg("INFO  deform_job %d -> %d (%s)", sa2v_deform_job, r, r == -10 ? "OFF: needs deform_nat=1" : r ? "OFF: no core-3 worker" : "on");
            if (r) sa2v_deform_job = 0;
            if (dj_live0) { sa2v_deform_job = 0; lg("INFO  deform_job: ab_live base value 0: worker %s, job off until switched", r ? "NOT started" : "started"); }
        }
    }
    {   /* coll_job (run.cfg coll_job=1|2|3, default 0; sa2v_colljob.c): its own worker thread on coll_job_core (default 2) at coll_job_prio; needs coll_nat bit 1 and coll_resp=1 */
        extern int sa2v_coll_job __attribute__((weak)); extern int sa2v_cj_start(int, int, uint32_t) __attribute__((weak));
        const int cj_live0 = sa2v_abl_has("coll_job");
        if (&sa2v_coll_job && sa2v_cj_start && (sa2v_coll_job || cj_live0)) {
            int cp = g_cj_prio; if (cp < 158) cp = 158; if (g_own_prio > 0 && cp <= g_own_prio) cp = g_own_prio + 1; if (cp > 191) cp = 191;
            g_cj_prio = cp;
            const int r = sa2v_cj_start(g_cj_core, cp, (uint32_t)g_cj_spin);
            lg("INFO  coll_job %d core %d prio %d spin %d -> %d (%s)", sa2v_coll_job, g_cj_core, cp, g_cj_spin, r, r ? "OFF: everything inline" : "worker up");
            { extern int sa2v_pipe_steal __attribute__((weak)), sa2v_pipe_cj_prio __attribute__((weak)); extern volatile int sa2v_pipe_prio __attribute__((weak));
              if (&sa2v_pipe_steal) lg("INFO  pipe steal %d prio mask %d (coll_job worker %d when bit 0)", sa2v_pipe_steal, sa2v_pipe_prio, sa2v_pipe_cj_prio); }
            if (r) sa2v_coll_job = 0;
        }
    }
    {   /* dfj_hunt (run.cfg dfj_hunt=1|2, default 0; docs/DFJ_HUNT.md): the hunters' deform calls on the core-3 worker; needs deform_nat2=1 (Knuckles 0x0F) and / or
         * deform_nat3=1 (Rouge 0x11); the worker is started here when neither vtx_jobs nor deform_job did */
        extern int sa2v_dfj_hunt, sa2v_deform_nat2, sa2v_deform_nat3;
        g_dfj_hunt_base = sa2v_dfj_hunt;
        const int dh_live0 = sa2v_abl_has("dfj_hunt") && sa2v_dfj_hunt == 0;   /* live A/B from a 0 base: start the worker */
        if (dh_live0) sa2v_dfj_hunt = 1;
        if (sa2v_dfj_hunt) {
            int r = 0;
            if (sa2v_deform_nat2 == 0 && sa2v_deform_nat3 == 0) r = -10;
            else if (!sa2v_vj_worker_alive()) {
                sa2v_vj_cfg vc; sa2v_vj_cfg_default(&vc);
                vc.core = g_vtx_jobs_core; vc.prio = g_vtx_jobs_prio; if (g_vtx_jobs_spin >= 0) vc.spin = (uint32_t)g_vtx_jobs_spin;
                vtx_pool_cfg(&vc);
                if (vc.prio < 161) vc.prio = 161;
                if (g_own_prio > 0 && vc.prio <= g_own_prio) vc.prio = g_own_prio + 1;
                if (vc.prio > 191) vc.prio = 191;
                r = sa2v_vj_worker_start(&vc);
            }
            lg("INFO  dfj_hunt %d -> %d (%s)", sa2v_dfj_hunt, r, r == -10 ? "OFF: needs deform_nat2=1 / deform_nat3=1" : r ? "OFF: no core-3 worker" : "on");
            if (r) sa2v_dfj_hunt = 0;
            if (dh_live0) { sa2v_dfj_hunt = 0; lg("INFO  dfj_hunt: ab_live base value 0: worker %s, job off until switched", r ? "NOT started" : "started"); }
        }
    }
    ablive_setup();   /* live A/B (run.cfg ab_live=): register the live-safe switches, validate the plan (nothing when unset) */
    if (g_core_busy) {   /* per-core busy diagnostic: sampled by the watchdog, plus a one-off core-3 probe (<= 0.5 s here) */
        sa2v_corebusy_add_thread(sceKernelGetThreadId(), "main(host)"); sa2v_corebusy_add_thread(wd, "sa2v_watchdog");
        sa2v_corebusy_add_thread(pt, "sa2v_preempt");   /* guest / GXM threads come from the plat registry, the mixer is added itself */
        lg("INFO  core_busy %u s -> %d", g_core_busy, sa2v_corebusy_start(g_core_busy, &g_d3.frames, cpu_callback_line));
    }
    if (g_prof_from) { SceUID sp = sceKernelCreateThread("sa2v_sampler", sampler, 0x50, 0x2000, 0, 0, NULL); if (sp >= 0) sceKernelStartThread(sp, 0, NULL); }
    if (g_noguest) {   /* diagnostics: does showing a framebuffer keep the app running past ~14 s? */
        lg("DIAG  noguest: idling with a framebuffer on the display");
        SceUID fb = sceKernelAllocMemBlock("diag_fb", SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, 256 * 1024 * 8, NULL);
        void *fbp = NULL; sceKernelGetMemBlockBase(fb, &fbp);
        SceDisplayFrameBuf f; memset(&f, 0, sizeof f); f.size = sizeof f; f.base = fbp; f.pitch = 960;
        f.pixelformat = SCE_DISPLAY_PIXELFORMAT_A8B8G8R8; f.width = 960; f.height = 544;
        if (fbp) memset(fbp, 0x40, 960 * 544 * 4);
        lg("DIAG  framebuffer %#x -> %d", (unsigned)fb, fbp ? sceDisplaySetFrameBuf(&f, SCE_DISPLAY_SETBUF_NEXTFRAME) : -1);
        for (unsigned v = 0; !g_done; v++) { sceDisplayWaitVblankStart(); if (v % 60 == 0) lg("DIAG  main loop vblank %u", v); }
    }
    int r = sa2v_sched_run_main(&g_s, main_body, (void *)(uintptr_t)entry);
    lg("DONE  run_main returned %d", r);
    g_done = 1;
    finish("run_main returned", r);
    return 0;
}
