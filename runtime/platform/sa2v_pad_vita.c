/* Vita pad source: sceCtrlPeekBufferPositive on port 0 (the built-in pad).
 * pad_per_tick=0 (default): the current state only, read at every game poll (one per drawn frame).
 * pad_per_tick=1 (docs/FIDELITY_TICK.md section 4): sa2v_pad_platform_drain (called by the 0x77E780 wrapper,
 * native/sa2v_frameskip.c, before every game pad poll) peeks the driver's sample buffer (one sample per vblank in
 * ANALOG mode: HYPOTHESIS, the PADTICK line's samples per second checks it) and queues the samples newer than the last
 * one seen (by timeStamp) in input/sa2v_padtick.c; every read then answers the sample the wrapper delivered for that
 * poll. Peek never blocks (sceCtrlReadBuffer* would wait for the next vblank). */
#include "sa2v_input.h"
#include "sa2v_padtick.h"
#include "sa2v_padring.h"
#include "sa2v_padscript.h"
#include <psp2/ctrl.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/kernel/processmgr.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <time.h>
#include <psp2/io/stat.h>
#include "sa2v_gfx_gxm.h"
void sa2v_gfxdiag_log_line(const char *line);   /* main.c: one line into log.txt */

/* Jast's playtest screenshots (2026-11-13): disabled by default for release (2026-12-23; opt-in via run.cfg shotkey=1,
 * or scripted pad_script SELECT). When enabled, pressing SELECT saves a BMP to ux0:data/sa2v/shots/ and logs SHOTPOS. */
int sa2v_shotkey_en = 0;
volatile unsigned sa2v_shotkey_n; char sa2v_shotkey_path[112];   /* the last screenshot request (read by main.c SHOTPOS) */
static void shotkey(uint32_t b, int forced) {
    static int prev, dir; static unsigned n;
    if (!sa2v_shotkey_en && !forced) { prev = 0; return; }
    /* Jast 2026-11-13: SELECT is the screenshot button (unused by the game and the port; was L+R together) */
    const int both = (b & SCE_CTRL_SELECT) != 0;
    if (both && !prev) {
        char sp[112]; time_t now = time(NULL); struct tm tmv; n++;
        if (!dir) { sceIoMkdir("ux0:data/sa2v/shots", 0777); dir = 1; }
        if (now > 1700000000 && localtime_r(&now, &tmv))
            snprintf(sp, sizeof sp, "ux0:data/sa2v/shots/%04d-%02d-%02d-%02d%02d%02d-%u.bmp", tmv.tm_year + 1900, tmv.tm_mon + 1,
                     tmv.tm_mday, tmv.tm_hour, tmv.tm_min, tmv.tm_sec, n);
        else snprintf(sp, sizeof sp, "ux0:data/sa2v/shots/shot-%u.bmp", n);
        sa2v_gxm_request_shot(sp);
        memcpy(sa2v_shotkey_path, sp, sizeof sa2v_shotkey_path); sa2v_shotkey_path[sizeof sa2v_shotkey_path - 1] = 0; sa2v_shotkey_n = n;
        { char ll[160]; snprintf(ll, sizeof ll, "SHOTKEY %u -> %s", n, sp); sa2v_gfxdiag_log_line(ll); }
    }
    prev = both;
}

#define PT_WINDOW 16                 /* samples peeked per drain (16 vblanks = 267 ms; longer gaps are loading) */
/* gap3 (evidence/chaogap3-1107-2228): one sceCtrlPeekBufferPositive(0, d, 16) costs 115-140 us on the game thread, once per pad poll (0.2 ms/frame City, 0.43 garden); gap5
 * (chaopad2-1107-2351): the thread removes it from the main thread.
 * run.cfg pad_thread=1: a background thread peeks every 3 ms and fills a ring (input/sa2v_padring.c); the drain reads the ring instead of the syscall (falls back to the syscall until the
 * thread has delivered a sample, and for ever when the driver gives no timestamps). The same sample sequence reaches the game; a sample that appears between the thread's last peek and
 * a drain is seen one poll later (at most ~3 ms of added latency, sometimes). pad_thread=2 (verify): the drain still peeks and delivers the peek's samples, the ring is read in parallel
 * and the PADTHR line counts polls where the peek had a sample the ring lacked. */
int sa2v_pad_thread;
int sa2v_padthr_err[2];      /* sceKernelCreateThread / sceKernelStartThread results (PADTHR line) */
uint32_t sa2v_padthr_stat[8];   /* 0 ring drains, 1 ring samples, 2 fallback peeks, 3 verify polls, 4 verify: peek newer than ring, 5 verify: ring newer than peek, 6 ring samples skipped, 7 thread peeks */
static sa2v_padring pt_ring; static uint32_t pt_cursor, pt_vcursor; static SceUID pt_thr = -1; static volatile int pt_stop, pt_ts_ok = 1, pt_started;
static uint64_t pt_last_ring_ts;
static int pt_cmp(const void *a, const void *b) { const SceCtrlData *x = a, *y = b; return x->timeStamp < y->timeStamp ? -1 : x->timeStamp > y->timeStamp; }
static int pt_thread_main(SceSize args, void *argp) {
    (void)args; (void)argp;
    uint64_t last = 0;
    while (!pt_stop) {
        SceCtrlData d[PT_WINDOW];
        const int n = sceCtrlPeekBufferPositive(0, d, PT_WINDOW);
        __atomic_add_fetch(&sa2v_padthr_stat[7], 1, __ATOMIC_RELAXED);
        if (n > 0) {
            qsort(d, (size_t)n, sizeof d[0], pt_cmp);
            if (d[n - 1].timeStamp == 0) __atomic_store_n(&pt_ts_ok, 0, __ATOMIC_RELAXED);
            else for (int i = 0; i < n; i++) {
                if (d[i].timeStamp <= last || (i > 0 && d[i].timeStamp == d[i - 1].timeStamp)) continue;
                sa2v_ctrl_s s; s.ts = d[i].timeStamp; s.buttons = d[i].buttons; s.lx = d[i].lx; s.ly = d[i].ly; s.rx = d[i].rx; s.ry = d[i].ry;
                sa2v_padring_push(&pt_ring, &s); last = d[i].timeStamp;
            }
        }
        sceKernelDelayThread(3000);
    }
    return 0;
}
static void pt_start(void) {
    if (pt_started) return;
    pt_started = 1; sa2v_padring_init(&pt_ring);
    pt_thr = sceKernelCreateThread("sa2v_pad", pt_thread_main, 0x10000100, 0x4000, 0, 0x60000, NULL);   /* cores 1-2 (core-0 audit Q1, 2026-12-11). (0x10000140 was refused: only the documented default or 64..191 are priorities) */
    sa2v_padthr_err[0] = pt_thr;
    if (pt_thr >= 0) sa2v_padthr_err[1] = sceKernelStartThread(pt_thr, 0, NULL);
}
uint32_t sa2v_padtick_hw_reads, sa2v_padtick_hw_gaps;
static uint64_t pt_last_ts;

void sa2v_pad_platform_init(void) { sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG); }

void sa2v_pad_platform_drain(sa2v_padtick *pt) {
    SceCtrlData d[PT_WINDOW];
    int n = 0;
    const int thr = sa2v_pad_thread;
    if (thr) pt_start();
    if (thr == 1 && pt_ts_ok && pt_thr >= 0) {          /* the ring (once the thread has delivered at least one sample) */
        sa2v_ctrl_s rs[PT_WINDOW];
        const unsigned m = sa2v_padring_read(&pt_ring, &pt_cursor, rs, PT_WINDOW, &sa2v_padthr_stat[6]);
        sa2v_padthr_stat[0]++;
        if (m || pt_last_ring_ts) {
            for (unsigned i = 0; i < m; i++) { memset(&d[i], 0, sizeof d[i]); d[i].timeStamp = rs[i].ts; d[i].buttons = rs[i].buttons; d[i].lx = rs[i].lx; d[i].ly = rs[i].ly; d[i].rx = rs[i].rx; d[i].ry = rs[i].ry; }
            n = (int)m; sa2v_padthr_stat[1] += m; if (m) pt_last_ring_ts = rs[m - 1].ts;
            sa2v_padtick_hw_reads++;
            if (n < 1) return;
            goto have;
        }
        sa2v_padthr_stat[2]++;                          /* nothing from the thread yet: the real peek */
    }
    n = sceCtrlPeekBufferPositive(0, d, PT_WINDOW);
    if (thr == 2 && pt_ts_ok && pt_thr >= 0 && n > 0) {   /* verify: what the ring holds against what the peek just returned */
        sa2v_ctrl_s rs[PT_WINDOW];
        const unsigned m = sa2v_padring_read(&pt_ring, &pt_vcursor, rs, PT_WINDOW, &sa2v_padthr_stat[6]);
        uint64_t pn = 0; for (int i = 0; i < n; i++) if (d[i].timeStamp > pn) pn = d[i].timeStamp;
        static uint64_t vlast_ring, vlast_peek;
        if (m) vlast_ring = rs[m - 1].ts;
        sa2v_padthr_stat[3]++;
        if (pn > vlast_peek) { if (pn > vlast_ring) sa2v_padthr_stat[4]++; vlast_peek = pn; }
        else if (vlast_ring > pn) sa2v_padthr_stat[5]++;
    }
    sa2v_padtick_hw_reads++;
    if (n < 1) return;
have:
    for (int i = 1; i < n; i++) {    /* chronological order (insertion sort; normally already oldest first) */
        SceCtrlData t = d[i]; int j = i - 1;
        while (j >= 0 && d[j].timeStamp > t.timeStamp) { d[j + 1] = d[j]; j--; }
        d[j + 1] = t;
    }
    const uint64_t newest = d[n - 1].timeStamp;
    int first = 0;
    if (newest == 0 || newest < pt_last_ts) first = n - 1;   /* no timestamps / clock reset: the newest only */
    else {
        while (first < n && d[first].timeStamp <= pt_last_ts) first++;
        if (first == 0 && pt_last_ts && n == PT_WINDOW) sa2v_padtick_hw_gaps++;   /* whole window new: older ones gone */
    }
    const uint32_t ps_bits = sa2v_padscript_active() ? sa2v_padscript_buttons(sceKernelGetProcessTimeWide() / 1000u) : 0;   /* run.cfg pad_script= (hardware tests) */
    uint8_t psx, psy; const int ps_stick = sa2v_padscript_stick(sceKernelGetProcessTimeWide() / 1000u, &psx, &psy);
    for (int i = first; i < n; i++) {
        if (newest != 0 && i > first && d[i].timeStamp == d[i - 1].timeStamp) continue;   /* duplicate entry */
        sa2v_pad p;
        shotkey(d[i].buttons | ps_bits, (ps_bits & SCE_CTRL_SELECT) != 0);   /* pad_script SELECT still works for automated captures; live SELECT requires run.cfg shotkey=1 */
        sa2v_pad_from_vita(d[i].buttons | ps_bits, ps_stick ? psx : d[i].lx, ps_stick ? psy : d[i].ly, d[i].rx, d[i].ry, &p);   /* stick command: left stick */
        sa2v_padtick_push(pt, &p);
    }
    pt_last_ts = newest;
}

int sa2v_pad_platform_read(void *ctx, unsigned index, sa2v_pad *out) {
    (void)ctx;
    if (index != 0) { out->connected = 0; return 0; }
    /* pad_per_tick: the sample the 0x77E780 wrapper delivered for this poll. Before the first delivery (the XInput
     * device class enumerates the pads at start-up, before any 0x77E780 call) read the pad directly: answering
     * "not connected" there made the game drop the pad for good (Vita 2, evidence/ab-padtick2/2: 2 pad polls in the
     * whole run, boot_stage never reached gameplay). */
    if (sa2v_pad_per_tick && sa2v_padtick_answer(&sa2v_padtick_g, out)) return out->connected;
    SceCtrlData d;
    if (sceCtrlPeekBufferPositive(0, &d, 1) < 1) { out->connected = 0; return 0; }
    const uint32_t ps_bits = sa2v_padscript_active() ? sa2v_padscript_buttons(sceKernelGetProcessTimeWide() / 1000u) : 0;
    shotkey(d.buttons | ps_bits, (ps_bits & SCE_CTRL_SELECT) != 0);
    uint8_t lx = d.lx, ly = d.ly;
    (void)sa2v_padscript_stick(sceKernelGetProcessTimeWide() / 1000u, &lx, &ly);   /* a stick command overrides the left stick */
    sa2v_pad_from_vita(d.buttons | ps_bits, lx, ly, d.rx, d.ry, out);
    return 1;
}
