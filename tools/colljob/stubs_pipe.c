/* tools/colljob/stubs_pipe.c (native-pipe, 2026-11-23): definitions the coll_job host harness needs since pt5-native added
 * relax_ptcl to sa2v_partnat.c (sa2v_relax.c is not in runtime/Makefile). Relax off = stock behaviour. */
#include <stdint.h>
int sa2v_relax_ptcl;
int sa2v_relax_ptcl_skip(uint32_t particle) { (void)particle; return 0; }
