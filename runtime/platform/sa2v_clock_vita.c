/* PS Vita clock for sa2v: sceKernelGetSystemTimeWide (microseconds, 64-bit). Needs the vitasdk. */
#include "sa2v_rt.h"
#include <psp2/kernel/processmgr.h>
static uint64_t now(void *ctx) { (void)ctx; return (uint64_t)sceKernelGetSystemTimeWide(); }
const sa2v_clock sa2v_clock_vita = {0, now};
