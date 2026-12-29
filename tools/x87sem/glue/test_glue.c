/* Host harness: run a translated SA2 function through the translator glue with the real runtime (imports bound,
 * IAT patched), translating callees on demand (see boot.sh). Prints the result registers and a trap message.
 * Usage: test_glue EXE ENTRY_VA [EBX ECX EDX ESI EDI as hex, optional]   (exit 0 = returned, 3 = trap) */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include "sa2v_glue.h"
#include "sa2v_window.h"
#include "sa2v_com.h"
#include "sa2v_input.h"
#include "sa2v_vfs.h"
#include "sa2v_d3d9.h"
#include "sa2v_audio.h"
#include "sa2v_sched.h"
#include <signal.h>
#include <unistd.h>

static sa2v_rec g_rec; static FILE *g_rec_file;
/* a host fault inside translated code: print the guest address and the host call stack (sub_X frames = guest
 * functions), then stop */
#include <execinfo.h>
#include <sys/ucontext.h>
extern uint8_t *g_guest;
/* SA2V_DLL_TOUCH=1 (host diagnostic): after the game's first GetProcAddress on the data DLL, its pages are made
 * inaccessible; each first access faults here, is recorded and the page is opened again (see memreport()). */
#define DLLT_MAX_PAGES 16384u
static uint32_t g_dllt_base, g_dllt_size; static volatile int g_dllt_on, g_dllt_in_proc; static uint8_t g_dllt_seen[DLLT_MAX_PAGES];
static void memreport(void);
/* memory patch 05 (optional; weak so test_glue still links without it) */
extern int sa2v_d3d9_free_stores __attribute__((weak)); extern unsigned sa2v_d3d9_stores_freed __attribute__((weak)), sa2v_d3d9_store_relocks __attribute__((weak));
/* SA2V_IMG_TOUCH=1: the same for parts of the image the Vita might not need to hold: .text (x86 code, translated now),
 * .rsrc, .reloc. Armed just before the guest starts. */
static struct { const char *n; uint32_t lo, hi; uint8_t seen[2048]; } g_imgt[3] = {{".text", 0x00401000u, 0x00871000u}, {".rsrc", 0x02671000u, 0x026D5000u}, {".reloc", 0x026D5000u, 0x02773000u}};
static volatile int g_imgt_on;
static void on_fault(int sig, siginfo_t *si, void *uc) {
    if (g_imgt_on) {
        uintptr_t fa = (uintptr_t)si->si_addr - (uintptr_t)g_guest;
        for (int k = 0; k < 3; k++) if (fa >= g_imgt[k].lo && fa < g_imgt[k].hi) {
            uint32_t pg = (uint32_t)(fa - g_imgt[k].lo) >> 12;
            if (!g_imgt[k].seen[pg]) { g_imgt[k].seen[pg] = 1; extern sa2v_rt *g_rtp; printf("IMGTOUCH %s page %x (guest %lx)\n", g_imgt[k].n, pg, (unsigned long)fa);
                if (sa2v_glue_shadow && g_rtp && g_rtp->state) sa2v_glue_print_shadow(g_rtp->state, 1); fflush(stdout); }
            mprotect((void *)((uintptr_t)g_guest + g_imgt[k].lo + ((uintptr_t)pg << 12)), 4096, PROT_READ | PROT_WRITE);
            return;
        }
    }
    if (g_dllt_on) {
        uintptr_t fa = (uintptr_t)si->si_addr, lo = (uintptr_t)g_guest + g_dllt_base;
        if (fa >= lo && fa < lo + g_dllt_size) {
            uintptr_t pg = (fa - lo) >> 12;
            if (!g_dllt_in_proc && pg < DLLT_MAX_PAGES && !g_dllt_seen[pg]) {
                g_dllt_seen[pg] = 1; static unsigned cnt;
                ++cnt; if (cnt % 250 == 0 || (cnt > 3000 && cnt < 3012)) printf("DLLORDER #%u page %lx\n", cnt, (unsigned long)pg);
                if (cnt == 1 || cnt == 50 || cnt == 500 || cnt == 3000) {   /* who is reading: the guest call stack (needs SA2V_SHADOW=1) */
                    extern sa2v_rt *g_rtp; printf("DLLTOUCH #%u page %lx\n", cnt, (unsigned long)pg);
                    if (sa2v_glue_shadow && g_rtp && g_rtp->state) sa2v_glue_print_shadow(g_rtp->state, 1);
                    fflush(stdout);
                    { void *pcx = (void *)((ucontext_t *)uc)->uc_mcontext->__ss.__rip; backtrace_symbols_fd(&pcx, 1, 1); }
                }
            }
            mprotect((void *)(lo + (pg << 12)), 4096, PROT_READ | PROT_WRITE);
            return;
        }
    }
    char m[200]; uintptr_t a = (uintptr_t)si->si_addr; void *pc = NULL;
#if defined(__APPLE__) && defined(__x86_64__)
    pc = (void *)((ucontext_t *)uc)->uc_mcontext->__ss.__rip;
#else
    (void)uc;
#endif
    int n = snprintf(m, sizeof m, "HOST FAULT signal %d at host %p = guest 0x%llx, pc %p\n", sig, si->si_addr,
                     (unsigned long long)(a - (uintptr_t)g_guest), pc);
    fflush(stdout); write(1, m, (size_t)n);
    if (pc) backtrace_symbols_fd(&pc, 1, 1);
    /* SA2V_DUMP="0xA,0xB": guest dwords to print at a fault (debugging aid) */
    for (const char *d = getenv("SA2V_DUMP"); d && *d;) {
        char *e; uint32_t ga = (uint32_t)strtoul(d, &e, 16); if (e == d) break;
        uint32_t v = 0; if (ga >= 0x10000 && ga < 0x10000000u - 4) memcpy(&v, g_guest + ga, 4);
        n = snprintf(m, sizeof m, "  [0x%08x] = 0x%08x\n", ga, v); write(1, m, (size_t)n);
        d = *e == ',' ? e + 1 : e;
    }
    extern sa2v_rt *g_rtp;
    if (g_rtp && g_rtp->state) {   /* the guest registers of the thread in flight (as of its last write-back) */
        const uint8_t *st = (const uint8_t *)g_rtp->state; uint32_t r[8];
        const int o[8] = {HOST_EAX, HOST_EBX, HOST_ECX, HOST_EDX, HOST_ESI, HOST_EDI, HOST_EBP, HOST_ESP};
        for (int i = 0; i < 8; i++) memcpy(&r[i], st + o[i], 4);
        n = snprintf(m, sizeof m, "  guest eax %08x ebx %08x ecx %08x edx %08x esi %08x edi %08x ebp %08x esp %08x\n",
                     r[0], r[1], r[2], r[3], r[4], r[5], r[6], r[7]);
        write(1, m, (size_t)n);
        uint32_t sp = r[7];
        for (int i = 0; i < 12 && sp >= 0x10000 && sp < 0x0C800000u; i++, sp += 4) {
            uint32_t v; memcpy(&v, g_guest + sp, 4);
            n = snprintf(m, sizeof m, "    [esp+%02x] %08x\n", i * 4, v); write(1, m, (size_t)n);
        }
    }
    if (sa2v_glue_shadow && g_rtp) sa2v_glue_print_shadow(g_rtp->state, 1);
    void *bt[40]; int k = backtrace(bt, 40); backtrace_symbols_fd(bt, k, 1);
    _exit(4);
}
/* Watchdog thread: stop the run at the time limit (SA2V_MAX_SECONDS, default 60) or when the D3D9 recording passes
 * SA2V_REC_MAX_MB (default 400; a 10-minute run once wrote 3.8 GB). It does not touch the recording's FILE: a signal
 * handler that closed it deadlocked on the lock held by the writing thread, so the run went on past its limit. The
 * recording simply ends where the run stopped. */
#include <pthread.h>
#include <sys/stat.h>
struct sa2v_rt; extern sa2v_rt *g_rtp;
static const char *g_rec_path; static unsigned g_max_s, g_max_mb;
static void *preempt_ticker(void *arg) {   /* time slices for guest threads that never call an import */
    (void)arg;
    for (;;) { usleep(4000); sa2v_glue_preempt_request(); }
    return NULL;
}
static sa2v_d3d9 *g_d3dp;
/* SA2V_OWN="0x784760,0x7c58b0" (own-core mode, runtime/sched/sa2v_sched.c): guest threads whose real start routine is
 * in the list run on their own core. SA2V_PROF_FROM=N: the thread report covers the run from N s on. */
#include <sys/resource.h>
extern uint32_t sa2v_glue_par_enters, sa2v_glue_par_leaves;
static double now_s(void);
static sa2v_sched *g_sp; static sa2v_audio *g_aup; static uint32_t g_own_va[8]; static unsigned g_own_nva, g_prof_from;
struct sa2v_rt; extern sa2v_rt *g_rtp;
static uint32_t real_start(unsigned t) {
    const sa2v_sthread *th = &g_sp->t[t];
    if (th->start == 0x828a50u && th->param) { uint32_t v; memcpy(&v, g_guest + th->param + 0x54, 4); return v; }   /* CRT _threadstartex: ptd->_initaddr */
    return th->start;
}
static int own_pred(unsigned t) {
    if (!g_sp || t >= SA2V_MAX_THREADS) return 0;
    uint32_t r = real_start(t);
    for (unsigned i = 0; i < g_own_nva; i++) if (g_own_va[i] == r) return 1;
    return 0;
}
/* SA2V_KIND_FLIP_MS=N (branch audio-wait, live kind switch): from SA2V_KIND_FROM s (default 20) on, every N ms flip the
 * CRI ADX FS server 0x7C5910 (mask bit 0) and the Sofdec server 0x7C53F0 (bit 1) of SA2V_KIND_MASK (default 3) between
 * baton and own kind (sa2v_sched_request_kind; own on core 3, as run.cfg cri_own on the Vita). SA2V_KIND_FLIP_MS=0: switch
 * once to own at SA2V_KIND_FROM and stay (the boot-level cri_own case) */
static volatile unsigned g_kind_flips;
static void *kind_flipper(void *arg) {
    (void)arg;
    const unsigned ms = (unsigned)atoi(getenv("SA2V_KIND_FLIP_MS")), from = getenv("SA2V_KIND_FROM") ? (unsigned)atoi(getenv("SA2V_KIND_FROM")) : 20;
    const unsigned mask = getenv("SA2V_KIND_MASK") ? (unsigned)strtoul(getenv("SA2V_KIND_MASK"), NULL, 0) : 3u;
    static const uint32_t va[2] = {0x7c5910u, 0x7c53f0u};
    sleep(from);
    for (unsigned r = 0;; r++) {
        const int own = ms ? (int)(r & 1u) : 1;
        for (unsigned i = 1; i < SA2V_MAX_THREADS; i++) {
            const uint32_t real = real_start(i);
            for (unsigned b = 0; b < 2; b++) if ((mask >> b & 1u) && real == va[b])
                if (sa2v_sched_request_kind(g_sp, SA2V_SCHED_FOREIGN, i, own, 3, 0) == 0) g_kind_flips++;
        }
        usleep((ms ? ms : 500u) * 1000u);
    }
    return NULL;
}
static double cpu_s(void) { struct rusage ru; getrusage(RUSAGE_SELF, &ru); return ru.ru_utime.tv_sec + ru.ru_stime.tv_sec + (ru.ru_utime.tv_usec + ru.ru_stime.tv_usec) * 1e-6; }
static double g_prof_cpu0, g_prof_wall0; static unsigned g_prof_frames0; static uint64_t g_prof_tcpu0[SA2V_MAX_THREADS], g_prof_wait0[SA2V_MAX_THREADS];
static uint32_t audio_counts(uint32_t *subs, uint32_t *done, uint32_t *locks, uint32_t *getpos) {
    *subs = *done = *locks = *getpos = 0;
    if (!g_aup) return 0;
    for (unsigned i = 0; i < SA2V_XA_MAX_VOICES; i++) { *subs += g_aup->xv[i].submits; *done += g_aup->xv[i].completed; }
    for (unsigned i = 0; i < SA2V_DS_MAX_BUFFERS; i++) { *locks += g_aup->ds[i].lock_calls; *getpos += g_aup->ds[i].getpos_calls; }
    return 1;
}
static void prof_reset(void) {
    for (unsigned i = 0; i < SA2V_MAX_THREADS; i++) { g_sp->t[i].run_us = 0; g_sp->t[i].runs = 0; g_prof_tcpu0[i] = g_sp->t[i].cpu_us; g_prof_wait0[i] = g_sp->t[i].rl_wait_us; }
    g_sp->idle_real_us = g_sp->idle_native_us = 0;
    g_prof_cpu0 = cpu_s(); g_prof_wall0 = now_s(); g_prof_frames0 = g_d3dp ? g_d3dp->frames : 0;
    uint32_t a, b, c, d; audio_counts(&a, &b, &c, &d);
    printf("PROF  reset at %u s: audio XAudio2 submits %u completed %u, DirectSound locks %u\n", g_prof_from, a, b, c); fflush(stdout);
}
static void prof_report(void) {
    if (!g_sp) return;
    const double wall = now_s() - g_prof_wall0, cpu = cpu_s() - g_prof_cpu0;
    printf("PROF  window %.1f s wall: process CPU %.1f s (%.0f%% of one core), frames %u (%.1f fps)\n", wall, cpu, 100.0 * cpu / wall,
           (g_d3dp ? g_d3dp->frames : 0) - g_prof_frames0, ((g_d3dp ? g_d3dp->frames : 0) - g_prof_frames0) / wall);
    printf("PROF  sched: own threads %u, runtime lock contended %u (slept %u), parks %u, own wakes %u, switches %u; glue own starts %u, own thunk calls %u\n",
           g_sp->own_count, g_sp->rl_contended, g_sp->rl_slept, g_sp->parks, g_sp->own_wakes, g_sp->switches, sa2v_glue_par_enters, sa2v_glue_par_leaves);
    uint64_t baton = 0, own = 0;
    for (unsigned i = 0; i < SA2V_MAX_THREADS; i++) { const sa2v_sthread *t = &g_sp->t[i];
        if (t->state == SA2V_TS_FREE || !(t->run_us || t->runs)) continue;
        if (t->own) own += t->run_us; else baton += t->run_us;
        printf("PROF  thread %2u real %#9x %s state %u %9.1f ms running %7u runs  cpu %8.1f ms  lock wait %7.1f ms\n", i, real_start(i), t->own ? "OWN  " : "baton",
               t->state, t->run_us / 1000.0, t->runs, t->own ? (t->cpu_us - g_prof_tcpu0[i]) / 1000.0 : 0.0, (t->rl_wait_us - g_prof_wait0[i]) / 1000.0);
        printf("PROF  thread %2u waits (whole run): yield %.1f ms (%u), CS %.1f ms (%u), event %.1f (%u), sleep %.1f (%u); baton held %.1f ms; kind switches %u\n", i,
               t->wait_us[0] / 1000.0, t->waits[0], t->wait_us[2] / 1000.0, t->waits[2], t->wait_us[1] / 1000.0, t->waits[1], t->wait_us[4] / 1000.0, t->waits[4],
               t->brun_us / 1000.0, t->kind_switches); }
    printf("PROF  baton threads %.1f s + own threads %.1f s running = %.1f s in %.1f s wall (overlap %.1f s)\n", baton / 1e6, own / 1e6,
           (baton + own) / 1e6, wall, (baton + own) / 1e6 > wall ? (baton + own) / 1e6 - wall : 0.0);
    printf("PROF  live kind switch: %u requests, %u switches done, own threads now %u\n", g_kind_flips, g_sp->kind_switches, g_sp->own_count);
    uint32_t a, b, c, d; audio_counts(&a, &b, &c, &d);
    printf("PROF  audio totals: XAudio2 submits %u completed %u starvations", a, b);
    { uint32_t st = 0; for (unsigned i = 0; i < SA2V_XA_MAX_VOICES; i++) st += g_aup->xv[i].starvations; printf(" %u", st); }
    printf(", DirectSound locks %u getpos %u, callbacks delivered %u dropped %u\n", c, d, g_aup->callbacks_delivered, g_aup->callbacks_dropped);
    fflush(stdout);
}
static void *watchdog(void *arg) {
    (void)arg;
    for (unsigned t = 0;; t++) {
        if (g_prof_from && t == g_prof_from && g_sp) prof_reset();
        struct stat st; long long mb = g_rec_path && stat(g_rec_path, &st) == 0 ? (long long)st.st_size >> 20 : 0;
        const char *why = t >= g_max_s ? "TIME LIMIT" : mb >= g_max_mb ? "RECORDING SIZE LIMIT" : NULL;
        if (why) {
            char m[240]; int n = snprintf(m, sizeof m, "%s reached after %u s; frames presented %u, D3D9 calls %u, recording %lld MB; "
                                          "guest heap peak %.1f MB (live %.1f MB, %u failed)\n",
                                          why, t, g_rec.frames, g_rec.calls, mb,
                                          g_rtp ? g_rtp->heap.peak_bytes / 1048576.0 : 0.0, g_rtp ? g_rtp->heap.live_bytes / 1048576.0 : 0.0,
                                          g_rtp ? g_rtp->heap.failed : 0u);
            fflush(stdout); write(1, m, (size_t)n);
            prof_report();
            { extern uint32_t sa2v_native_cri_calls; printf("native: CRI reverb network calls %u\n", sa2v_native_cri_calls); }
            if (g_d3dp) { printf("x87: CreateDevice set PC24 %u times; control word at the last Present %#x\n", g_d3dp->stats.fpu_pc24_set, g_d3dp->stats.present_cw); fflush(stdout); }
            if (getenv("SA2V_HITS")) { unsigned h = sa2v_glue_write_hits(getenv("SA2V_HITS")); printf("hits written: %u\n", h); fflush(stdout); }
            if (sa2v_glue_shadow && g_rtp && g_rtp->state) {   /* where the thread in flight is (a run that stalls) */
                const uint8_t *st = (const uint8_t *)g_rtp->state; uint32_t eip_ret, esp;
                memcpy(&esp, st + HOST_ESP, 4); memcpy(&eip_ret, g_guest + esp, 4);
                printf("thread in flight: scheduler slot %u, esp %08x, [esp] %08x\n", g_rtp->cur, esp, eip_ret); fflush(stdout);
                sa2v_glue_print_shadow(g_rtp->state, 1);
            }
            if (getenv("SA2V_MEMREPORT")) memreport();
            _exit(0);
        }
        sleep(1);
    }
    return NULL;
}

extern const sa2v_glue_fn sa2v_glue_table[];
extern const unsigned sa2v_glue_table_n;

static uint32_t u32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static uint16_t u16(const uint8_t *p) { uint16_t v; memcpy(&v, p, 2); return v; }


/* SA2V_MEMREPORT=1 (host diagnostic): at the end of the run print, per region of the Vita guest window, how many 4 KiB
 * pages hold a non-zero byte and the highest such address (the guest never zeroes freed memory, so this is the high
 * water mark), the guest stacks' deepest use, and (with SA2V_DLL_TOUCH=1) the data-DLL pages that were read. */
static uint32_t g_up_frame, g_up_max_frame, g_up_max_draw, g_up_draws_frame, g_up_max_draws; static uint64_t g_up_total;   /* see upstat_* below */
static int pg_nonzero(const uint8_t *p) { const uint64_t *q = (const uint64_t *)p; for (unsigned i = 0; i < 512; i++) if (q[i]) return 1; return 0; }
static void memreport(void) {
    static const struct { const char *n; uint32_t lo, hi; } R[] = {
        {"gap/thunks 0x200000", 0x00200000u, 0x00400000u}, {"image .text", 0x00401000u, 0x00871000u},
        {"image .rdata+PSFD", 0x00871000u, 0x00917000u}, {"image .datad", 0x00917000u, 0x02671000u},
        {"image .rsrc", 0x02671000u, 0x026D5000u}, {"image .reloc", 0x026D5000u, 0x02773000u},
        {"worker stacks", SA2V_TSTACK_BASE, SA2V_TSTACK_END}, {"main stack", SA2V_MAIN_STACK_BASE, SA2V_MAIN_STACK_TOP},
        {"TEBs", SA2V_TEB_BASE, SA2V_SCRATCH_BASE}, {"COM scratch", SA2V_SCRATCH_BASE, SA2V_ARENA_BASE},
        {"runtime arena", SA2V_ARENA_BASE, SA2V_ARENA_END}, {"guest heap", SA2V_HEAP_BASE, SA2V_HEAP_END},
        {"data DLL", SA2V_DLL_BASE, SA2V_DLL_END}};
    unsigned dllt_final = g_dllt_on; if (g_dllt_on) { g_dllt_on = 0; mprotect(g_guest + g_dllt_base, g_dllt_size, PROT_READ | PROT_WRITE); }   /* the scan below must not count */
    if (g_imgt_on) { g_imgt_on = 0; for (int k = 0; k < 3; k++) { mprotect(g_guest + g_imgt[k].lo, g_imgt[k].hi - g_imgt[k].lo, PROT_READ | PROT_WRITE);
        unsigned n = 0, tot = (g_imgt[k].hi - g_imgt[k].lo) >> 12; for (unsigned i = 0; i < tot; i++) n += g_imgt[k].seen[i];
        printf("  image %s: %u of %u pages accessed by the running game (%.1f of %.1f MB)\n", g_imgt[k].n, n, tot, n / 256.0, tot / 256.0); } }
    printf("MEMREPORT (4 KiB pages with a non-zero byte; window %u MB)\n", (SA2V_WINDOW_HI - SA2V_WINDOW_LO) >> 20);
    for (unsigned r = 0; r < sizeof R / sizeof R[0]; r++) {
        if (R[r].lo < SA2V_WINDOW_LO) continue;   /* below the window (no memory there) */
        unsigned nz = 0, tot = (R[r].hi - R[r].lo) >> 12; uint32_t top = 0;
        for (uint32_t a = R[r].lo & ~0xFFFu; a < R[r].hi; a += 4096) if (pg_nonzero(g_guest + a)) { nz++; top = a + 4096; }
        printf("  %-20s %08x-%08x  %6.1f MB total  %6.1f MB nonzero  high water %08x (%.1f MB from start)\n", R[r].n, R[r].lo, R[r].hi,
               tot / 256.0, nz / 256.0, top, top ? (top - R[r].lo) / 1048576.0 : 0.0);
    }
    {   /* walk the guest heap's boundary tags (runtime/crt/sa2v_heap.c): big used blocks and how much of them was ever written */
        static struct { uint32_t tag; unsigned n; uint64_t bytes, big; } T[16]; unsigned nt = 0;
        uint32_t a = SA2V_HEAP_BASE; unsigned nused = 0, nfree = 0; uint64_t bused = 0, bfree = 0, bigpages = 0, bigtouched = 0, maxfree = 0;
        printf("  guest heap blocks >= 256 KB (address size requested tag, pages written/total):\n");
        while (a + 16 <= SA2V_HEAP_END) {
            uint32_t sz = u32(g_guest + a) & ~1u, used = u32(g_guest + a) & 1u;
            if (sz < 32 || a + sz > SA2V_HEAP_END) break;
            if (used) { nused++; bused += sz; uint32_t tg = u32(g_guest + a + 12); unsigned q = 0; while (q < nt && T[q].tag != tg) q++; if (q == nt && nt < 16) T[nt++].tag = tg; if (q < 16) { T[q].n++; T[q].bytes += sz; if (sz >= 262144u) T[q].big += sz; } } else { nfree++; bfree += sz; if (sz > maxfree) maxfree = sz; }
            if (used && sz >= 262144u) {
                unsigned tp = 0, nzp = 0;
                for (uint32_t q = (a + 16 + 4095) & ~4095u; q + 4096 <= a + sz; q += 4096) { tp++; nzp += pg_nonzero(g_guest + q); }
                bigpages += tp; bigtouched += nzp;
                printf("    %08x %8u KB req %8u KB tag %08x  %u/%u pages written\n", a, sz >> 10, u32(g_guest + a + 8) >> 10, u32(g_guest + a + 12), nzp, tp);
            }
            a += sz;
        }
        for (unsigned q = 0; q < nt; q++) printf("  heap tag %08x: %u blocks, %.1f MB (%.1f MB in blocks >= 256 KB)\n", T[q].tag, T[q].n, T[q].bytes / 1048576.0, T[q].big / 1048576.0);
        printf("  heap walk: %u used blocks %.1f MB, %u free blocks %.1f MB (largest free %.1f MB), ends at %08x; big blocks: %.1f MB never written\n",
               nused, bused / 1048576.0, nfree, bfree / 1048576.0, maxfree / 1048576.0, a, (bigpages - bigtouched) / 256.0);
    }
    if (g_d3dp) {   /* D3D9 front end: guest-heap shadow stores (heap tag 0) by resource kind and pool */
        static const char *kn[SA2V_T_COUNT] = {"d3d9","device","texture","cubetex","voltex","surface","volume","vb","ib","decl","vs","ps","stateblock","swapchain","query","ctable"};
        uint64_t by[SA2V_T_COUNT][2] = {{0}}; unsigned cnt[SA2V_T_COUNT] = {0};
        for (unsigned i = 0; i < SA2V_COM_MAX_OBJ; i++) { sa2v_d3d_res *r = &g_d3dp->res[i]; if (r->live && r->store && r->kind < SA2V_T_COUNT) { by[r->kind][r->pool == 1 ? 1 : 0] += r->store_bytes; cnt[r->kind]++; } }
        printf("  D3D9 shadow stores (live): ");
        for (unsigned k = 0; k < SA2V_T_COUNT; k++) if (cnt[k]) printf(" %s=%u (%.1f MB; pool MANAGED %.1f MB)", kn[k], cnt[k], (by[k][0] + by[k][1]) / 1048576.0, by[k][1] / 1048576.0);
        printf("\n");
    }
    if (&sa2v_d3d9_free_stores) printf("  texture stores: SA2V_FREE_STORES=%d, %u freed, %u locked again after being freed (must be 0)\n", sa2v_d3d9_free_stores, sa2v_d3d9_stores_freed, sa2v_d3d9_store_relocks);
    printf("  UP-draw ring need: largest frame %u KB (slice is 1024 KB), largest single draw %u KB, most UP draws in a frame %u, average %.0f KB/frame over %u presents\n",
           g_up_max_frame >> 10, g_up_max_draw >> 10, g_up_max_draws, g_rec.frames ? g_up_total / 1024.0 / g_rec.frames : 0.0, g_rec.frames);
    printf("  guest stacks (deepest use = top minus lowest non-zero 16 bytes):");
    for (unsigned i = 0; i < 17; i++) {
        uint32_t base = i < 16 ? SA2V_TSTACK_BASE + i * 0x20000u : SA2V_MAIN_STACK_BASE, size = i < 16 ? 0x20000u : 0x100000u, a = base;
        while (a < base + size && !(((const uint64_t *)(g_guest + a))[0] | ((const uint64_t *)(g_guest + a))[1])) a += 16;
        if (a < base + size) printf(" %s%u=%uK", i < 16 ? "w" : "main", i < 16 ? i : 0, (base + size - a + 1023) >> 10);
    }
    printf("\n");
    if (dllt_final) {
        unsigned n = 0, pages = (g_dllt_size + 4095) >> 12;
        for (unsigned i = 0; i < pages && i < DLLT_MAX_PAGES; i++) n += g_dllt_seen[i];
        printf("  data DLL pages read after the first GetProcAddress: %u of %u (%.1f of %.1f MB); ranges (page offsets):", n, pages, n / 256.0, pages / 256.0);
        for (unsigned i = 0; i < pages && i < DLLT_MAX_PAGES;) { if (!g_dllt_seen[i]) { i++; continue; } unsigned j = i; while (j + 1 < pages && g_dllt_seen[j + 1]) j++; printf(" %x-%x", i, j); i = j + 1; }
        printf("\n");
    }
    fflush(stdout);
}
/* UP-draw ring need per frame (the GXM backend's 3 x 1 MB ring slices, runtime/gxm/sa2v_gfx_gxm.c ring_alloc): wrapped around the recorder */
static uint32_t g_up_frame, g_up_max_frame, g_up_max_draw, g_up_draws_frame, g_up_max_draws; static uint64_t g_up_total;
static void (*g_orig_draw_up)(void *, const sa2v_gfx_state *, const sa2v_gfx_draw *, const void *, uint32_t, const void *, uint32_t);
static void (*g_orig_present)(void *, const sa2v_gfx_state *);
static void upstat_draw_up(void *ctx, const sa2v_gfx_state *st, const sa2v_gfx_draw *d, const void *v, uint32_t vb, const void *i, uint32_t ib) {
    uint32_t need = ((vb + 15u) & ~15u) + (d->indexed ? ((ib + 15u) & ~15u) : 0u) + 32u;
    g_up_frame = ((g_up_frame + 15u) & ~15u) + need; g_up_draws_frame++; if (need > g_up_max_draw) g_up_max_draw = need;
    if (g_orig_draw_up) g_orig_draw_up(ctx, st, d, v, vb, i, ib);
}
static void upstat_present(void *ctx, const sa2v_gfx_state *st) {
    if (g_up_frame > g_up_max_frame) g_up_max_frame = g_up_frame;
    if (g_up_draws_frame > g_up_max_draws) g_up_max_draws = g_up_draws_frame;
    g_up_total += g_up_frame; g_up_frame = 0; g_up_draws_frame = 0;
    if (g_orig_present) g_orig_present(ctx, st);
}
static uint32_t (*g_orig_get_proc)(sa2v_rt *, uint32_t, const char *);
static uint32_t dllt_get_proc(sa2v_rt *rt, uint32_t mod, const char *name) {
    g_dllt_in_proc = 1;
    uint32_t r = g_orig_get_proc(rt, mod, name);
    g_dllt_in_proc = 0;
    printf("DLLPROC %s -> %08x\n", name, r);
    if (!g_dllt_on && mod >= SA2V_DLL_BASE) {   /* first lookup: from now on count accesses */
        g_dllt_base = mod; g_dllt_size = (u32(g_guest + mod + u32(g_guest + mod + 0x3C) + 24 + 56) + 4095u) & ~4095u;
        mprotect(g_guest + mod, g_dllt_size, PROT_NONE); g_dllt_on = 1;
    }
    return r;
}

void sa2v_glue_fatal(const char *msg) {          /* overrides the weak default: a trap ends the run with exit 3 */
    if (getenv("SA2V_HITS")) sa2v_glue_write_hits(getenv("SA2V_HITS"));
    printf("TRAP %s\n", msg);
    fflush(stdout);
    exit(3);
}

sa2v_rt *g_rtp;
static sa2v_d3d9 *g_d3dp;
unsigned g_frames_presented(void) { return g_d3dp ? g_d3dp->frames : 0; }
/* SA2V_INPUT="2.0-2.2:START,5-5.2:A,7:DOWN..." : buttons held over game time in seconds (frames presented / 60) (a bare time holds
 * for 0.15 s). Names: A B X Y START BACK UP DOWN LEFT RIGHT LB RB. Lets a host run reach menus with no pad. */
#include <time.h>
static struct { double t0, t1; uint16_t b; } g_in[64]; static unsigned g_nin; static double g_start;
static double now_s(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return ts.tv_sec + ts.tv_nsec * 1e-9; }
uint32_t sa2v_frameskip_extra __attribute__((weak)) = 0;
int sa2v_pad_per_tick __attribute__((weak)) = 0;   /* the Vita app's pad_per_tick (main.c); host: off */
static int script_pad(void *ctx, unsigned index, sa2v_pad *out) {
    (void)ctx; memset(out, 0, sizeof *out);
    if (index != 0) return 0;
    /* script time = presented frames / 60 (stable however fast the host runs, e.g. with tracing on) */
    extern unsigned g_frames_presented(void);
    /* + extra logic ticks run by frameskip (runtime/native/sa2v_frameskip.c; weak 0 when it is not linked), so a
     * script means the same game time with and without frameskip */
    double t = (g_frames_presented() + sa2v_frameskip_extra) / 60.0;
    for (unsigned i = 0; i < g_nin; i++) if (t >= g_in[i].t0 && t < g_in[i].t1) out->buttons |= g_in[i].b;
    out->connected = 1;
    return 1;
}
static void parse_input(const char *s) {
    static const struct { const char *n; uint16_t b; } names[] = {{"A", XB_A}, {"B", XB_B}, {"X", XB_X}, {"Y", XB_Y},
        {"START", XB_START}, {"BACK", XB_BACK}, {"UP", XB_DPAD_UP}, {"DOWN", XB_DPAD_DOWN}, {"LEFT", XB_DPAD_LEFT},
        {"RIGHT", XB_DPAD_RIGHT}, {"LB", XB_LB}, {"RB", XB_RB}};
    while (s && *s && g_nin < 64) {
        char *e; double a = strtod(s, &e), b = a + 0.15;
        if (*e == '-') b = strtod(e + 1, &e);
        if (*e != ':') break;
        const char *nm = e + 1; size_t L = strcspn(nm, ",");
        for (unsigned k = 0; k < sizeof names / sizeof names[0]; k++)
            if (strlen(names[k].n) == L && !strncmp(names[k].n, nm, L)) { g_in[g_nin].t0 = a; g_in[g_nin].t1 = b; g_in[g_nin].b = names[k].b; g_nin++; }
        s = nm + L; if (*s == ',') s++;
    }
}
int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: test_glue EXE ENTRY_VA [EBX ECX EDX ESI EDI]\n"); return 2; }
    uint8_t *mem = mmap(NULL, 0x10000000u, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (mem == MAP_FAILED) { perror("mmap"); return 2; }
    FILE *f = fopen(argv[1], "rb");
    if (!f) { perror(argv[1]); return 2; }
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *pe = malloc(n);
    if (fread(pe, 1, n, f) != (size_t)n) return 2;
    fclose(f);
    uint32_t lfanew = u32(pe + 0x3C), nsec = u16(pe + lfanew + 6), optsz = u16(pe + lfanew + 20);
    memcpy(mem + 0x400000, pe, u32(pe + lfanew + 24 + 60));
    const uint8_t *s = pe + lfanew + 24 + optsz;
    for (uint32_t i = 0; i < nsec; i++, s += 40) {
        uint32_t vsize = u32(s + 8), va = u32(s + 12), raw = u32(s + 16), rawptr = u32(s + 20);
        memcpy(mem + 0x400000 + va, pe + rawptr, raw < vsize || !vsize ? raw : vsize);
    }
    extern uint8_t *g_guest; g_guest = mem;
    /* as on Windows, the first 64 KiB are never mapped: a NULL-pointer access faults at once instead of reading or
     * corrupting guest address 0 (a run read a garbage count from address 4 and overran a copy) */
    if (!getenv("SA2V_NULL_PAGE_RW")) mprotect(mem, 0x10000, PROT_NONE);
    /* the Vita's guest window ends at SA2V_WINDOW_HI: make the rest of the host mapping fault too, so a guest access
     * the Vita could not serve shows up here */
    /* SA2V_STRICT_LO=1 (diagnostic): everything between the NULL page and the window start faults too, as on the Vita
     * (default off: the host has always allowed it) */
    if (getenv("SA2V_STRICT_LO") && SA2V_WINDOW_LO > 0x10000u) mprotect(mem + 0x10000, SA2V_WINDOW_LO - 0x10000u, PROT_NONE);
    if (!getenv("SA2V_WIDE_WINDOW")) mprotect(mem + SA2V_WINDOW_HI, 0x10000000u - SA2V_WINDOW_HI, PROT_NONE);
    { struct sigaction sa; memset(&sa, 0, sizeof sa); sa.sa_sigaction = on_fault; sa.sa_flags = SA_SIGINFO;
      sigaction(SIGSEGV, &sa, NULL); sigaction(SIGBUS, &sa, NULL); }
    static sa2v_rt rt; g_rtp = &rt;
    sa2v_glue_shadow = getenv("SA2V_SHADOW") != NULL;
    sa2v_glue_track_hits(getenv("SA2V_HITS") != NULL);
    sa2v_rt_init_default(&rt, mem);
    /* real time: with the virtual clock, time only moved when every thread was idle, so a thread polling for a
     * server thread that sleeps (the game's stream/sound servers) froze time and the run never progressed */
    rt.clock = sa2v_clock_posix;
    if (&sa2v_d3d9_free_stores && getenv("SA2V_FREE_STORES")) sa2v_d3d9_free_stores = atoi(getenv("SA2V_FREE_STORES"));
    sa2v_coverage cov = sa2v_imports_bind();
    if (getenv("SA2V_TRACE")) {   /* every import call; line-buffered so a crash loses nothing */
        FILE *tf = fopen(getenv("SA2V_TRACE"), "w"); setvbuf(tf, NULL, _IOLBF, 0); sa2v_trace_to_file(&rt, tf);
    }
    sa2v_glue_init(&rt, mem, sa2v_glue_table, sa2v_glue_table_n);
    sa2v_glue_install_hooks(&rt);
    /* the runtime's modules: window/message model, COM thunks + Steam, input, file system (game root = the
     * user's Steam copy, read-only; saves under build/) */
    static sa2v_win win; sa2v_win_attach(&win, &rt);
    static sa2v_com com; sa2v_com_attach(&com, &rt, 0);
    static sa2v_steam steam; sa2v_steam_attach(&steam, &com);
    static sa2v_input in; sa2v_input_attach(&in, &rt, &com);
    g_start = now_s();
    if (getenv("SA2V_INPUT")) { parse_input(getenv("SA2V_INPUT")); sa2v_input_set_pad_source(&in, script_pad, NULL); }
    static sa2v_vfs vfs;
    const char *game_root = getenv("SA2V_GAME_ROOT") ? getenv("SA2V_GAME_ROOT") : "/Users/jamal/SA2-Steam";
    sa2v_vfs_init(&vfs, &sa2v_fsb_posix, "C:\\SA2", game_root, "build/glue-saves");
    sa2v_vfs_attach(&vfs, &rt);
    sa2v_dll_attach(&rt, &vfs);                                               /* Data_DLL.dll */
    if (getenv("SA2V_DLL_TOUCH")) { g_orig_get_proc = rt.hooks.get_proc; rt.hooks.get_proc = dllt_get_proc; }
    static sa2v_audio audio; sa2v_audio_attach(&audio, &rt, &com);          /* silent (null backend) */
    g_aup = &audio;
    static sa2v_d3d9 d3d;
    g_rec_path = getenv("SA2V_REC") ? getenv("SA2V_REC") : "build/glue-boot.sa2s";
    g_rec_file = fopen(g_rec_path, "wb");
    sa2v_rec_init(&g_rec, sa2v_rec_file_sink, g_rec_file);
    static sa2v_gfx_backend recbe; recbe = sa2v_rec_backend(&g_rec, &d3d);
    if (getenv("SA2V_MEMREPORT")) { g_orig_draw_up = recbe.draw_up; recbe.draw_up = upstat_draw_up; g_orig_present = recbe.present; recbe.present = upstat_present; }
    sa2v_d3d9_attach(&d3d, &com, &recbe);
    g_d3dp = &d3d;
    if (!getenv("SA2V_UNPACED")) d3d.pace_us = 16667;    /* 60 Hz like the real display (SA2V_UNPACED=1: as fast as possible) */
    /* guest threads: the single-lock scheduler, each thread entering translated code through the glue */
    static sa2v_sched sched; static sa2v_sched_cfg scfg;
    sa2v_sched_cfg_default(&scfg);
    scfg.run = sa2v_glue_run;
    scfg.guest_stack_base = SA2V_TSTACK_BASE;
    scfg.native_sections = getenv("SA2V_NO_NATIVE") ? 0 : 1;   /* file reads run while other guest threads run */
    for (const char *o = getenv("SA2V_OWN"); o && *o && g_own_nva < 8;) {   /* own-core mode for these thread starts */
        char *e; uint32_t v = (uint32_t)strtoul(o, &e, 0); if (e == o) break;
        g_own_va[g_own_nva++] = v; o = *e == ',' ? e + 1 : e;
    }
    if (g_own_nva) { scfg.own_switched = sa2v_glue_set_own; }
    if (g_own_nva) { scfg.own_threads = 1; scfg.own_spin = getenv("SA2V_OWN_SPIN") ? (unsigned)atoi(getenv("SA2V_OWN_SPIN")) : 2000; extern int (*sa2v_glue_parallel)(unsigned); sa2v_glue_parallel = own_pred;
                     printf("own-core mode: %u thread start(s), first %#x\n", g_own_nva, g_own_va[0]); }
    g_prof_from = getenv("SA2V_PROF_FROM") ? (unsigned)atoi(getenv("SA2V_PROF_FROM")) : 0;
    sa2v_sched_init(&sched, &rt, &scfg);
    g_sp = &sched;
    sa2v_sched_attach_main(&sched);
    g_max_s = getenv("SA2V_MAX_SECONDS") ? (unsigned)atoi(getenv("SA2V_MAX_SECONDS")) : 60;
    g_max_mb = getenv("SA2V_REC_MAX_MB") ? (unsigned)atoi(getenv("SA2V_REC_MAX_MB")) : 400;
    { pthread_t wd; pthread_create(&wd, NULL, watchdog, NULL); pthread_detach(wd); }
    if (getenv("SA2V_KIND_FLIP_MS") && g_own_nva) { pthread_t kf; pthread_create(&kf, NULL, kind_flipper, NULL); pthread_detach(kf); }
    if (!getenv("SA2V_NO_PREEMPT")) { pthread_t pt; pthread_create(&pt, NULL, preempt_ticker, NULL); pthread_detach(pt); }
    unsigned unmatched = 0, patched = sa2v_glue_patch_iat(0x400000, &unmatched);
    printf("imports bound real %u stub %u hook %u trap %u; IAT entries patched %u (unmatched %u); %u translated functions\n",
           cov.real, cov.stub, cov.hook, cov.trap, patched, unmatched, sa2v_glue_table_n);

    static uint8_t state[SA2V_GLUE_STATE_BYTES] __attribute__((aligned(16)));
    uint16_t cw = 0x027F;
    memcpy(state + HOST_FPU_CW, &cw, 2);
    uint32_t esp = SA2V_MAIN_STACK_BASE + 0x100000u - 64;
    memcpy(state + HOST_ESP, &esp, 4);
    const int offs[5] = {HOST_EBX, HOST_ECX, HOST_EDX, HOST_ESI, HOST_EDI};
    for (int i = 0; i < 5 && 3 + i < argc; i++) { uint32_t v = (uint32_t)strtoul(argv[3 + i], NULL, 16); memcpy(state + offs[i], &v, 4); }
    sa2v_glue_set_main_state(state);
    sa2v_glue_setup_teb(state, 0, SA2V_MAIN_STACK_BASE + 0x100000u, 0x100000u);    /* main thread = scheduler slot 0 */
    rt.state = state;
    uint32_t entry = strcmp(argv[2], "pe") == 0 ? 0x400000u + u32(pe + lfanew + 40) : (uint32_t)strtoul(argv[2], NULL, 16);
    printf("entry 0x%08x\n", entry);
    if (getenv("SA2V_IMG_TOUCH")) { for (int k = 0; k < 3; k++) mprotect(mem + g_imgt[k].lo, g_imgt[k].hi - g_imgt[k].lo, PROT_NONE); g_imgt_on = 1; }
    uint32_t eax = sa2v_glue_call_on(state, entry, 0, NULL);
    const sa2v_glue *g = sa2v_glue_stats();
    printf("RETURNED eax=%08x; lifted calls %llu, runtime thunk calls %llu\n", eax, g->lifted_calls, g->thunk_calls);
    return 0;
}
