/* sa2v_hc.h: HEAPCOST diagnostics (CE60 landfix follow-up, 2026-12-05). Compiled ONLY when SA2V_HEAPCOST is defined (CMake: -DSA2V_CPU_DISPLAY_PROFILE=ON,
 * or EXTRA_CFLAGS=-DSA2V_HEAPCOST on the host harness); otherwise every macro is empty: zero cost in release.
 * Counts, per frame class (slow = frames over samp_spike, normal = the rest; merged by sa2v_hc_frame from sa2v_dc_frame), calls and
 * microseconds of: guest HeapAlloc / HeapFree (sa2v_heap_alloc / sa2v_heap_free, which includes the joins inside them), each JOIN / sync macro
 * of sa2v_heap.c (time spent in the hook and how often it took >= HC_WAIT_US = "waited"), CreateVertexBuffer (create_buffer) with the GXM pool-page
 * allocation (be_res_create) split out, and the bytes newly handed out above the heap high-water mark. Main thread only (the thread that calls
 * sa2v_hc_frame), except HC_POOL which is counted on any thread (the backend may run on the gxm thread) next to HC_POOLM (main thread only). */
#ifndef SA2V_HC_H
#define SA2V_HC_H
#ifdef SA2V_HEAPCOST
#include <stdint.h>
enum { HC_ALLOC, HC_FREE, HC_PJ, HC_CJ, HC_NCHAO, HC_CMFILL, HC_CVB, HC_CIB, HC_POOL, HC_POOLM, HC_NEWOBJ, HC_COMNEW, HC_ANNOUNCE, HC_N };
#define HC_WAIT_US 20u
extern uint32_t sa2v_hc_on;
extern uintptr_t sa2v_hc_main_tp, sa2v_self_tp_hc(void);
extern uint64_t sa2v_plat_mono_us(void);
void sa2v_hc_add(unsigned id, uint64_t us, uint64_t bytes);
void sa2v_hc_newbytes(uint32_t b);
void sa2v_hc_frame(int slow);
void sa2v_hc_report(void (*sink)(const char *), const char *tag);
void sa2v_hc_enable(int on);
/* HC_T0 declares a timer variable v (0 = not counted: off, or not the main thread); HC_T1 adds the elapsed time (clock-read cost subtracted) to counter id */
#define HC_T0(v) uint64_t v = (sa2v_hc_on && sa2v_self_tp_hc() == sa2v_hc_main_tp) ? sa2v_plat_mono_us() : 0
#define HC_T0_ANY(v) uint64_t v = sa2v_hc_on ? sa2v_plat_mono_us() : 0
#define HC_T1(v, id, bytes) do { if (v) sa2v_hc_add((id), sa2v_plat_mono_us() - (v), (bytes)); } while (0)
#else
#define HC_T0(v) (void)0
#define HC_T0_ANY(v) (void)0
#define HC_T1(v, id, bytes) (void)0
#endif
#endif
