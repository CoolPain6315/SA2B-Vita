/* x87 entry-state probe for the uncold dispatch (core-0 step 4.1, 2026-12-11).
 * The uncold link gives sub_4d6530 a dispatcher: x87 CW & 0x300 == 0 (PC24) and SW TOP == 0 -> fast .top0 body, else .generic.
 * This wrapper only counts which way each call would go (read-only; behaviour unchanged) and prints one X87PROBE line at exit. */
#include <stdint.h>
#include <stdio.h>
#if defined(__arm__)
#  include "offsets_vita.h"
#  define P_CW VITA_FPU_CW
#  define P_SW VITA_FPU_SW
#else
#  define P_CW 2768
#  define P_SW 2770
#endif
void *__real_sub_4d6530(void *state, uint32_t pc, void *memory);
static unsigned px_fast, px_pc, px_top, px_both, px_cw53, px_cw64;
void *__wrap_sub_4d6530(void *state, uint32_t pc, void *memory) {
    const uint8_t *s = (const uint8_t *)state;
    const unsigned cw = *(const uint16_t *)(s + P_CW), sw = *(const uint16_t *)(s + P_SW);
    const int bpc = (cw & 0x300) != 0, btop = (sw & 0x3800) != 0;
    if (!bpc && !btop) px_fast++; else if (bpc && btop) px_both++; else if (bpc) px_pc++; else px_top++;
    if ((cw & 0x300) == 0x200) px_cw53++; else if ((cw & 0x300) == 0x300) px_cw64++;
    return __real_sub_4d6530(state, pc, memory);
}
void sa2v_x87probe_report(void (*sink)(const char *), double nf) {
    char b[192];
    const unsigned n = px_fast + px_pc + px_top + px_both;
    snprintf(b, sizeof b, "X87PROBE 4d6530 calls=%u per_frame=%.2f fast=%u pc_nonzero=%u top_nonzero=%u both=%u pc53=%u pc64=%u",
             n, nf > 0 ? n / nf : 0.0, px_fast, px_pc, px_top, px_both, px_cw53, px_cw64);
    sink(b);
}
