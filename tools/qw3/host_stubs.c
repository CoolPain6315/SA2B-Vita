/* qw3 host harness: the non-weak symbols that newer natives reference and the stale host runtime list does not define (never called with their keys off) */
#include <stdint.h>
uint32_t sa2v_pkt_nd_n[4];
int sa2v_sh_pre;
uint32_t sa2v_cdw_nd_sig_at(uint32_t i) { (void)i; return 0; }
int sa2v_shpre_try(uint8_t *g, uint32_t target, uint32_t task) { (void)g; (void)target; (void)task; return 0; }
int sa2v_shpre_vpre(uint8_t *g, uint32_t target, uint32_t task) { (void)g; (void)target; (void)task; return 0; }
void sa2v_shpre_vpost(uint8_t *g) { (void)g; }
