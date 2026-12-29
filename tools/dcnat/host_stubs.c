/* host-only stubs for tools/dcnat/build_host.sh: the hunt-hide / hunt-sh hooks sa2v_ne.c references (all off) */
#include <stdint.h>
int sa2v_hh_disp_on, sa2v_hh_logic_on, sa2v_sh_pre;
int sa2v_hh_disp(const uint8_t *g, uint32_t task, uint32_t tgt, int queue) { (void)g; (void)task; (void)tgt; (void)queue; return 0; }
int sa2v_hh_logic(const uint8_t *g, uint32_t task) { (void)g; (void)task; return 0; }
int sa2v_shpre_try(uint8_t *g, uint32_t target, uint32_t task) { (void)g; (void)target; (void)task; return 0; }
int sa2v_shpre_vpre(uint8_t *g, uint32_t target, uint32_t task) { (void)g; (void)target; (void)task; return 0; }
void sa2v_shpre_vpost(uint8_t *g) { (void)g; }
void (*sa2v_glue_lookup_trace)(uint32_t va);
uint32_t sa2v_pkt_nd_n[4];
uint32_t sa2v_cdw_nd_sig_at(uint32_t i) { (void)i; return 0; }
void sa2v_mbka_begin(uint8_t *g, uint32_t cls, uint32_t model, uint32_t esp) { (void)g; (void)cls; (void)model; (void)esp; }
void sa2v_mbka_end(void) {}
void sa2v_mbka_report(void) {}
void sa2v_gfxdiag_log_line(const char *l) { (void)l; }
