/* Host (Mac/Linux) platform layer: pthreads. Not for the Vita build. */
#include "sa2v_plat.h"
#include <errno.h>
#include <time.h>

int sa2v_plat_sem_init(sa2v_plat_sem *s) {
    s->n = 0;
    if (pthread_mutex_init(&s->m, NULL)) return -1;
    if (pthread_cond_init(&s->c, NULL)) return -1;
    return 0;
}
void sa2v_plat_sem_destroy(sa2v_plat_sem *s) { pthread_cond_destroy(&s->c); pthread_mutex_destroy(&s->m); }
void sa2v_plat_sem_post(sa2v_plat_sem *s) {
    pthread_mutex_lock(&s->m); s->n++; pthread_cond_signal(&s->c); pthread_mutex_unlock(&s->m);
}
void sa2v_plat_sem_wait(sa2v_plat_sem *s) {
    pthread_mutex_lock(&s->m);
    while (s->n == 0) pthread_cond_wait(&s->c, &s->m);
    s->n--;
    pthread_mutex_unlock(&s->m);
}
int sa2v_plat_sem_wait_us(sa2v_plat_sem *s, uint64_t us) {
    struct timespec ts; clock_gettime(CLOCK_REALTIME, &ts);
    uint64_t ns = (uint64_t)ts.tv_nsec + (us % 1000000u) * 1000u;
    ts.tv_sec += (time_t)(us / 1000000u + ns / 1000000000u); ts.tv_nsec = (long)(ns % 1000000000u);
    int r = 0;
    pthread_mutex_lock(&s->m);
    while (s->n == 0) if (pthread_cond_timedwait(&s->c, &s->m, &ts) == ETIMEDOUT) { r = 1; break; }
    if (!r) s->n--;
    pthread_mutex_unlock(&s->m);
    return r;
}
int  sa2v_plat_mutex_init(sa2v_plat_mutex *m) { return pthread_mutex_init(&m->m, NULL) ? -1 : 0; }
void sa2v_plat_mutex_lock(sa2v_plat_mutex *m) { pthread_mutex_lock(&m->m); }
void sa2v_plat_mutex_unlock(sa2v_plat_mutex *m) { pthread_mutex_unlock(&m->m); }
int  sa2v_plat_mutex_trylock(sa2v_plat_mutex *m) { return pthread_mutex_trylock(&m->m) == 0; }
__thread unsigned sa2v_plat_test_cores;          /* tests: the last mask this host thread asked for (no pinning on the host) */
void sa2v_plat_set_cores(unsigned core_mask) { sa2v_plat_test_cores = core_mask; }
__thread int sa2v_plat_test_prio = 160;          /* host: what the Vita calls would have set (tests read it) */
__thread unsigned sa2v_plat_test_affinity;       /* tests: the last sa2v_plat_set_affinity mask of this host thread */
int sa2v_plat_set_affinity(unsigned core_mask) { sa2v_plat_test_affinity = core_mask; return 0; }
int sa2v_plat_cpu_id(void) { return -1; }
void sa2v_plat_set_prio(int prio) { if (prio > 0) sa2v_plat_test_prio = prio; }
int  sa2v_plat_get_prio(void) { return sa2v_plat_test_prio; }
int  sa2v_plat_tid(void) { return 0; }
void sa2v_plat_set_tid_prio(int tid, int prio) { (void)tid; (void)prio; }
uint64_t sa2v_plat_thread_cpu_us(void) {
    struct timespec ts; clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts);
    return (uint64_t)ts.tv_sec * 1000000u + (uint64_t)ts.tv_nsec / 1000u;
}

typedef struct { void (*entry)(void *); void *arg; } start_t;
#include <stdlib.h>
static void *tramp(void *p) {
    start_t st = *(start_t *)p; free(p);
    st.entry(st.arg);
    return NULL;
}
int sa2v_plat_thread_create(void (*entry)(void *), void *arg, uint32_t stack_bytes, const char *name) {
    (void)name;
    start_t *st = malloc(sizeof *st);
    if (!st) return -1;
    st->entry = entry; st->arg = arg;
    pthread_attr_t at; pthread_t t;
    pthread_attr_init(&at);
    pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
    if (stack_bytes) pthread_attr_setstacksize(&at, stack_bytes < 16384u ? 16384u : stack_bytes);
    int r = pthread_create(&t, &at, tramp, st);
    pthread_attr_destroy(&at);
    if (r) { free(st); return -1; }
    return 0;
}
void sa2v_plat_thread_exit(void) { pthread_exit(NULL); }
uint64_t sa2v_plat_mono_us(void) {
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000u + (uint64_t)ts.tv_nsec / 1000u;
}
void sa2v_plat_sleep_us(uint64_t us) {
    struct timespec ts = { (time_t)(us / 1000000u), (long)(us % 1000000u) * 1000L };
    while (nanosleep(&ts, &ts) == -1 && errno == EINTR) {}
}
uint32_t sa2v_plat_fp_init(void) { return 0; }
