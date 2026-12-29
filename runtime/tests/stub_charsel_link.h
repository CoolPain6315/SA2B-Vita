/* link stubs for the host harnesses that include native/sa2v_charsel.c without the shop / race-board / chunk-glue modules */
#include "../native/sa2v_shop.h"
void sa2v_chunkglue_stage_reset(void) {}
void sa2v_raceboard_prepare(void *state, void *memory) { (void)state; (void)memory; }
void sa2v_raceboard_stage_reset(void) {}
const sa2v_shop_item *sa2v_shop_find(const char *id) { (void)id; return 0; }   /* not on sale: every character selectable */
int sa2v_shop_owns(const sa2v_shop_state *st, const char *id) { (void)st; (void)id; return 0; }
int sa2v_shop_load(sa2v_shop_state *st, int slot, const char *dir) { (void)st; (void)slot; (void)dir; return 0; }
/* only referenced when not dead-stripped (-O0 / sanitizer builds) */
void *chs_438b00(void *s, uint32_t pc, void *m) { (void)s; (void)pc; return m; }
void *chs_531fc0(void *s, uint32_t pc, void *m) { (void)s; (void)pc; return m; }
void (*sa2v_d3d9_diag_log)(const char *);
