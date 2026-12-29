/* host tests that link sa2v_gfx_thread.c without sa2v_nce.c (NCE_T0/T1 host timers, sa2v_nce.h): the counter array alone */
#include <stdint.h>
#include "sa2v_nce.h"
uint64_t sa2v_nce_hostt[2 * NCE_NT];
void sa2v_vj_flush_pub(void) {}
