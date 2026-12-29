#ifndef SA2V_MAINMENU_H
#define SA2V_MAINMENU_H
#include <stdint.h>

/* Compact 5-row Vita main menu (1P Play, 2P Play, Extra, Options, Exit), with optional
 * 6th CHAO WORLD shortcut row (sa2v_opt.cw_menu_btn), frontend texture-list cache
 * (menu_resident), loading-screen visibility policy, and "...saving" top-right anchor. */
void sa2v_mainmenu_set_cw_row(int on);
int  sa2v_mainmenu_cw_row_on(void);
int  sa2v_mainmenu_row_is_cw(int game_row);
int  sa2v_mainmenu_last_row(void);
int  sa2v_mainmenu_row_context(int game_row);
int  sa2v_mainmenu_cw_confirm(int game_row, uint32_t input_down);
void sa2v_mainmenu_row_art(int game_row, uint32_t out[2]);
int  sa2v_mainmenu_row_undim(int game_row, uint32_t dlc_flag, uint32_t all_dimmed);
uint32_t sa2v_mainmenu_top_description_id(uint32_t id);
int  sa2v_mainmenu_visible_slot(int game_row);
int  sa2v_mainmenu_skip_row(int game_row, int direction);
uint32_t sa2v_mainmenu_action_target(int game_row);
int  sa2v_mainmenu_cursor_valid(uint32_t cursor);
int  sa2v_mainmenu_draw_mode(uint32_t current_menu, uint32_t current_submenu);
unsigned sa2v_mainmenu_fix_file_stage_labels(void *memory);
int  sa2v_mainmenu_parent_slot(int context, int row);
int  sa2v_mainmenu_extra_list_back(uint32_t input_down);

int  sa2v_mainmenu_loading_shown(uint32_t caller, uint32_t game_mode, uint64_t now_us);
int  sa2v_mainmenu_hybrid_hides(int card_alive, int title_tail);
void sa2v_mainmenu_hybrid_note(int hidden);
void sa2v_mainmenu_hybrid_counts(unsigned *shown, unsigned *hidden);

extern int sa2v_menu_resident;
extern int sa2v_mainmenu_cache_keep;
int  sa2v_mainmenu_resident_hold(const void *memory);
int  sa2v_texcache_load_hit(const void *memory, const char *name, uint32_t list, uint32_t *eax);
void sa2v_texcache_loaded(const void *memory, const char *name, uint32_t list, uint32_t eax);
int  sa2v_texcache_free_park(const void *memory, uint32_t list);
void sa2v_texcache_pressure(void *state);
int  sa2v_texcache_flush_rank(const char *name);
unsigned sa2v_texcache_detach_shared(void *memory, uint32_t list);
extern int sa2v_texcache_noshare;

void sa2v_mainmenu_leave_check(void *state, void *memory);
void sa2v_mainmenu_before_bank_reset(void *state, void *memory);

#endif
