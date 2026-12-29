/* test_deformjob_ref.c: the reference for test_deformjob.c's fallback path: body_dfm12 with the exact 24-bit rounding r24
 * (= the generated native dfm_4479e0 of sa2v_native_logic.c for type 0x12; gen_deform.py step 5 undone). The Makefile
 * makes build/dfj_ref_gen.h from runtime/native/sa2v_deformnat_gen.h with sed (R -> r24, body_dfm12 -> body_ref12). */
#include <stdint.h>
#include <string.h>
#define dfr_flags() 0
#include "dfj_ref_gen.h"
void *dfm_4479e0(void *s, uint32_t pc, void *g) { (void)pc; body_ref12((u8 *)s, (u8 *)g, 0x4479E0u, pc24((u8 *)s)); return g; }
