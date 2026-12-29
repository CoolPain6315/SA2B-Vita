/* A cheap per-thread identity. On the Vita one `mrc` reads TPIDRURO (per thread, VERIFIED against sceKernelGetThreadId
 * by the gxm_plock verify run, id_bad 0: PERFORMANCE.md "gxm_plock"). Use it instead of a `__thread` variable for
 * "is this the thread X?" tests on hot paths: with arm-vita-eabi-gcc every access to a __thread variable defined
 * outside the function's own translation unit (or any, with emulated TLS) is a call of __emutls_get_address
 * (libgcc: __gthread_active_p + pthread_getspecific -> pte_osTlsGetValue -> vitasdk_get_tls_data, a dmb, ~100 instructions,
 * 2026-11-04 asm audit, docs/GXM_OVERHEAD_20261104.md). Host: the address of a thread-local byte. Never 0. */
#ifndef SA2V_TP_H
#define SA2V_TP_H
#include <stdint.h>
static inline uintptr_t sa2v_self_tp(void) {
#if defined(__vita__) && defined(__arm__)
    uintptr_t v; __asm__ volatile("mrc p15, 0, %0, c13, c0, 3" : "=r"(v)); return v;
#else
    static __thread char tl; return (uintptr_t)&tl;
#endif
}
#endif
