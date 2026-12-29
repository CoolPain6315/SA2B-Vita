/* Platform layer for the scheduler: threads, binary semaphores, sleeping, FP mode.
 * POSIX threads on the Mac (host tests), sceKernel threads/semaphores on the Vita (#ifdef __vita__).
 * Nothing else in the runtime includes this header except sched/. */
#ifndef SA2V_PLAT_H
#define SA2V_PLAT_H
#include <stdint.h>

#ifdef __vita__
typedef struct { int uid; } sa2v_plat_sem;
typedef struct { int64_t work[4]; } sa2v_plat_mutex;   /* SceKernelLwMutexWork (32 bytes, 8-aligned) */
#else
#include <pthread.h>
typedef struct { pthread_mutex_t m; pthread_cond_t c; unsigned n; } sa2v_plat_sem;
typedef struct { pthread_mutex_t m; } sa2v_plat_mutex;
#endif

int  sa2v_plat_sem_init(sa2v_plat_sem *s);       /* count 0; 0 = ok */
void sa2v_plat_sem_destroy(sa2v_plat_sem *s);
void sa2v_plat_sem_post(sa2v_plat_sem *s);
void sa2v_plat_sem_wait(sa2v_plat_sem *s);
int  sa2v_plat_sem_wait_us(sa2v_plat_sem *s, uint64_t us);   /* 0 = got it, 1 = timed out */

/* A plain (non-recursive) lock with a user-space fast path: the runtime lock of the scheduler's own-core mode */
int  sa2v_plat_mutex_init(sa2v_plat_mutex *m);   /* 0 = ok */
void sa2v_plat_mutex_lock(sa2v_plat_mutex *m);
int  sa2v_plat_mutex_trylock(sa2v_plat_mutex *m);   /* 1 = locked, 0 = busy */
void sa2v_plat_mutex_unlock(sa2v_plat_mutex *m);
/* Pin the calling thread to user cores (bit i = core i; 0 = leave as is). Vita only; a no-op on the host. */
void sa2v_plat_set_cores(unsigned core_mask);
/* Pin the calling thread to user cores 0..3 (bit 3 = CapUnlocker's core 3, affinity 0x80000). Vita: the kernel's answer
 * (< 0 = refused); host: 0 (no pinning). sa2v_plat_cpu_id: the CPU the calling thread runs on (host: -1). */
int  sa2v_plat_set_affinity(unsigned core_mask);
int  sa2v_plat_cpu_id(void);
void sa2v_plat_set_prio(int prio);            /* calling thread's priority (Vita: lower = more urgent; 0 = leave) */
int  sa2v_plat_get_prio(void);                /* calling thread's current priority (Vita: 64-191; host: a test value) */
int  sa2v_plat_tid(void);                     /* calling thread's OS id (Vita: SceUID; host: 0) */
void sa2v_plat_set_tid_prio(int tid, int prio); /* change another thread's priority (Vita: sceKernelChangeThreadPriority; host: no-op) */
/* CPU time the calling thread has used, microseconds (host: CLOCK_THREAD_CPUTIME_ID; Vita: runClocks) */
uint64_t sa2v_plat_thread_cpu_us(void);

/* Start a detached thread with its own host stack of stack_bytes. 0 = ok. */
int  sa2v_plat_thread_create(void (*entry)(void *), void *arg, uint32_t stack_bytes, const char *name);
void sa2v_plat_thread_exit(void);                /* ends the calling thread (created by sa2v_plat_thread_create) */
void sa2v_plat_sleep_us(uint64_t us);
int  sa2v_plat_stack_report(char *buf, int cap);   /* Vita only (memory patch 02): per-thread stack high water, for the TICK log */
uint64_t sa2v_plat_mono_us(void);              /* monotonic microseconds (profiling) */
/* Make the calling thread's FP unit behave like x87 for the lifted code: on ARM clear FPSCR FZ (bit 24, flush to
 * zero) and DN (bit 25, default NaN). A no-op on the host. Returns the FPSCR bits 24-25 AFTER the call (0 on host). */
uint32_t sa2v_plat_fp_init(void);
#endif
