/* sa2v_corebusy.h: per-core busy-time diagnostic (run.cfg core_busy=N, default 0 = off; corebusy helper 2026-10-28,
 * work/corebusy/RESULT.md). Every N seconds the watchdog logs one COREBUSY line: for the last window, each user core's
 * busy time per presented frame (ms and %), and the top threads on each core (name/prio ms per frame). The numbers come
 * from the kernel's per-thread run-time counters (SceKernelThreadInfo.runClocks), sampled once per window: no per-frame
 * hook, nothing in hot paths. Limits (read before trusting a number):
 *   - only OUR threads are seen (sa2v_plat_thread_create registry + sa2v_corebusy_add_thread + the audio mixer);
 *     system threads in the process (GXM / display / audio drivers) and kernel work are not, so "busy" is a LOWER
 *     bound and "free" an UPPER bound;
 *   - the kernel keeps one run-time counter per thread, not per core: a thread pinned to one core (affinity mask with a
 *     single user core) is attributed exactly; a thread allowed on several cores is attributed to the core it last ran
 *     on and marked '~' (approximate).
 * With core_busy > 0, sa2v_corebusy_start also runs a one-off probe thread with affinity to user core 3
 * (CapUnlocker's extra core, mask 0x80000) and logs whether it could be created, ran, on which CPU id, and its
 * runClocks over a timed 10 ms spin (calibrates the runClocks unit, assumed microseconds). */
#ifndef SA2V_COREBUSY_H
#define SA2V_COREBUSY_H
#include <stdint.h>

#define SA2V_CB_MAXT 48
#define SA2V_CB_CORES 4
#define SA2V_CB_MASK_USER_3 0x00080000u   /* not in the VitaSDK headers (cpu.h stops at USER_2) */

/* ---------------------------------------------------------------------- portable parts (host-tested) */
typedef struct { int uid; char name[32]; int prio; uint32_t mask; int cpu; uint64_t run_us; } sa2v_cb_thr;
typedef struct { uint64_t t_us; uint32_t frames; int n; sa2v_cb_thr t[SA2V_CB_MAXT]; } sa2v_cb_sample;
/* the core a thread's run time is booked on: the single user core of its affinity mask (*exact = 1), else the core it
 * last ran on (*exact = 0); -1 when neither is known */
int sa2v_cb_core_of(uint32_t mask, int last_cpu, int *exact);
/* one COREBUSY line (no timestamp, no newline) for the window a -> b; ncores 3 or 4 (core 3 shown when 4, or when a
 * thread was seen on it); top = threads listed per core. Returns the length, 0 when the window is empty. */
int sa2v_cb_line(const sa2v_cb_sample *a, const sa2v_cb_sample *b, int ncores, int top, char *out, unsigned cap);

/* ---------------------------------------------------------------------- the Vita side (no-ops on the host) */
int  sa2v_corebusy_start(unsigned period_s, const volatile uint32_t *frames, void (*log)(const char *line));   /* 0 = on */
void sa2v_corebusy_add_thread(int uid, const char *name);   /* threads not created through sa2v_plat_thread_create */
void sa2v_corebusy_tick(void);                               /* the watchdog, every 0.5 s: samples once per period */
#endif
