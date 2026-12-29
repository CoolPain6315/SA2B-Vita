/* D1's host debug cells (defined in native/sa2v_nce.c, which the d3d9 unit suites do not link): sa2v_d3d9.c references them under sa2v_d1_cap == 2 */
#include <stdint.h>
uint32_t sa2v_d1_wlog[8], sa2v_d1_wsrc[4]; float sa2v_d1_wv[4][8];
