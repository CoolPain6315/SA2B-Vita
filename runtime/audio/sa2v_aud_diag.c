/* sa2v_aud_diag.c: 40 KB lock-free MPSC audio diagnostic ring (256 x 160 B). */
#include "sa2v_aud_diag.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#ifdef __vita__
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#else
#include <time.h>
#include <pthread.h>
#endif

int sa2v_aud_diag = 0;

volatile uint64_t sa2v_aud_diag_vox_t0_us = 0;
volatile uint64_t sa2v_aud_diag_vox_read_us = 0;
volatile int32_t  sa2v_aud_diag_vox_entry = -1;
volatile uint32_t sa2v_aud_diag_vox_gen = 0;
volatile uint32_t sa2v_aud_diag_vox_dec_gen = 0;
volatile uint32_t sa2v_aud_diag_vox_ds_gen = 0;

static const uint8_t *s_gmem = NULL;
static uint64_t s_boot_us = 0;

#define AD_SLOTS 256u
#define AD_MASK  (AD_SLOTS - 1u)
#define AD_LINE  160u

typedef struct {
    volatile uint32_t ready;   /* 0 = free, 1 = written and ready for consumer */
    char text[AD_LINE];
} ad_slot;

static ad_slot s_ring[AD_SLOTS];
static volatile uint32_t s_wr = 0;
static volatile uint32_t s_rd = 0;
static volatile uint32_t s_drops = 0;

uint64_t sa2v_aud_diag_now_us(void) {
#ifdef __vita__
    return (uint64_t)sceKernelGetProcessTimeWide();
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000ull + (uint64_t)(ts.tv_nsec / 1000);
#endif
}

static uint32_t ad_tid_short(void) {
#ifdef __vita__
    return (uint32_t)sceKernelGetThreadId() & 0xFFFFu;
#else
    return (uint32_t)((uintptr_t)pthread_self() >> 4) & 0xFFFFu;
#endif
}

void sa2v_aud_diag_set_mem(const uint8_t *g) {
    s_gmem = g;
    if (!s_boot_us) s_boot_us = sa2v_aud_diag_now_us();
}

void sa2v_aud_diag_log(const char *tag, const char *fmt, ...) {
    if (!sa2v_aud_diag) return;
    const uint64_t now = sa2v_aud_diag_now_us();
    if (!s_boot_us) s_boot_us = now;
    /* Reserve a slot lock-free; if consumer hasn't caught up, drop and count. */
    uint32_t idx;
    for (;;) {
        uint32_t w = __atomic_load_n(&s_wr, __ATOMIC_RELAXED);
        const uint32_t r = __atomic_load_n(&s_rd, __ATOMIC_ACQUIRE);
        if ((uint32_t)(w - r) >= AD_SLOTS) {
            __atomic_fetch_add(&s_drops, 1u, __ATOMIC_RELAXED);
            return;
        }
        if (__atomic_compare_exchange_n(&s_wr, &w, w + 1u, 1, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED)) {
            idx = w & AD_MASK;
            break;
        }
    }
    ad_slot *sl = &s_ring[idx];
    /* Wait briefly if an earlier consumer pass hasn't cleared ready yet (never happens unless wrap). */
    if (__atomic_load_n(&sl->ready, __ATOMIC_ACQUIRE) != 0u) {
        __atomic_fetch_add(&s_drops, 1u, __ATOMIC_RELAXED);
        return;
    }
    uint32_t fr = 0; int lv = -1, gs = -1;
    const uint8_t *g = s_gmem;
    if (g) {
        memcpy(&fr, g + 0x01A5578Cu, 4);
        int16_t l16 = -1, s16 = -1;
        memcpy(&l16, g + 0x01934B70u, 2);
        memcpy(&s16, g + 0x01934BE0u, 2);
        lv = l16; gs = s16;
    }
    const uint64_t ms = (now - s_boot_us) / 1000ull;
    int n = snprintf(sl->text, AD_LINE, "AUDDIAG [%llu.%03u f=%u lv=%d gs=%d t=%04x] %s ",
                     (unsigned long long)(ms / 1000ull), (unsigned)(ms % 1000ull),
                     (unsigned)fr, lv, gs, (unsigned)ad_tid_short(), tag ? tag : "EVT");
    if (n > 0 && (size_t)n < AD_LINE - 1u) {
        va_list ap; va_start(ap, fmt);
        vsnprintf(sl->text + n, AD_LINE - (size_t)n, fmt, ap);
        va_end(ap);
    }
    sl->text[AD_LINE - 1u] = '\0';
    __atomic_store_n(&sl->ready, 1u, __ATOMIC_RELEASE);
}

void sa2v_aud_diag_drain(void (*sink)(const char *line)) {
    if (!sa2v_aud_diag || !sink) return;
    uint32_t r = __atomic_load_n(&s_rd, __ATOMIC_RELAXED);
    const uint32_t w = __atomic_load_n(&s_wr, __ATOMIC_ACQUIRE);
    uint32_t emitted = 0;
    while (r != w && emitted < AD_SLOTS) {
        ad_slot *sl = &s_ring[r & AD_MASK];
        if (__atomic_load_n(&sl->ready, __ATOMIC_ACQUIRE) == 0u) break;   /* producer mid-write */
        sink(sl->text);
        __atomic_store_n(&sl->ready, 0u, __ATOMIC_RELEASE);
        r++;
        emitted++;
    }
    if (emitted) __atomic_store_n(&s_rd, r, __ATOMIC_RELEASE);
    const uint32_t d = __atomic_exchange_n(&s_drops, 0u, __ATOMIC_RELAXED);
    if (d) {
        char buf[96];
        snprintf(buf, sizeof buf, "AUDDIAG RING_DROPS %u lines dropped (ring full)", (unsigned)d);
        sink(buf);
    }
}
