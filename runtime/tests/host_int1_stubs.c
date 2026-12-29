/* pt5-native: weak host stand-ins for the native-int1 symbols that the d3d9 front end / scheduler / vtxjob reference but the unit-test links do not include
 * (sa2v_nce.c, sa2v_lean.c, sa2v_r24x*.c, sa2v_relax.c). Weak: a test that links the real module takes its definition. Host only. */
#include <stdint.h>
__attribute__((weak)) void sa2v_lean_frame(void) {}
__attribute__((weak)) void sa2v_nce_frame(void) {}
__attribute__((weak)) void sa2v_r24x_fold(void) {}
__attribute__((weak)) void sa2v_r24x_own_set(int v) { (void)v; }
__attribute__((weak)) uint64_t sa2v_nce_hostt[64];
__attribute__((weak)) int sa2v_nce_walk;
__attribute__((weak)) int sa2v_relax_deform;
