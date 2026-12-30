/* sa2v_mainmenu.c: Compact Vita main menu (omits Steam-only Leaderboards/Achievements/DLC),
 * optional CHAO WORLD shortcut row (sa2v_opt.cw_menu_btn), frontend texture-list cache,
 * loading-screen visibility (hide_loading), and "...saving" top-right anchor. */
#include "sa2v_ui_text.h"
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include "sa2v_guestcall.h"
#include "../../tools/x87sem/glue/sa2v_glue.h"
#include "sa2v_mainmenu.h"
#include "sa2v_options.h"
#include "sa2v_menu.h"
#include "sa2v_cwentry.h"

#define MAINMENU_CURRENT_MENU          0x01D7BB10u
#define MAINMENU_CURRENT_SUBMENU       0x01D7BB14u
#define MAINMENU_CURSOR_PTR            0x00C77F14u
#define MAINMENU_INPUT_DOWN            0x01DEFAB0u
#define MAINMENU_POSITION_TABLE        0x01A3D678u
#define MAINMENU_PARENT_POSITION_TABLE 0x01A3D880u
#define MAINMENU_SPRITE_TABLE          0x00C77828u
#define MAINMENU_DESCRIPTION_TABLES    0x00C70590u
#define MAINMENU_ACTION_TABLE          0x00666154u
#define MAINMENU_EXTRA_ACTION          0x0066519Eu
#define MAINMENU_OPTIONS_ACTION        0x0066519Eu
#define MAINMENU_EXIT_ACTION           0x00665213u
#define MAINMENU_DRAW_RETURN           0x006696C7u
#define MAINMENU_PARENT_DRAW_RETURN    0x006698EAu
#define MAINMENU_DLC_FLAG              0x01A556F8u
#define MAINMENU_ALL_DIM_FLAG          0x01AEE2F0u
#define MAINMENU_INPUT_OK              0x0Cu
#define MAINMENU_INPUT_MOVE            0x30u
#define MAINMENU_SOUND_OK              0x8001
#define MAINMENU_MEMMAN                0x01D19CACu
#define MAINMENU_CW_LABEL              75u
#define MAINMENU_CW_LABEL_SEL          85u
#define MAINMENU_EXIT_DESC_ID          6u
#define MAINMENU_CW_DESC_ID            2u
#define MAINMENU_LIST_CURSOR_PTR       0x00C77F14u
#define MAINMENU_SS_LEVELS             0x00C75078u
#define MAINMENU_SS_CURSOR             0x01D1BF08u
#define MAINMENU_SS_COUNT              33u
#define MAINMENU_LEVEL_CHAO_WORLD      90
#define MAINMENU_GUEST_LIMIT           0x0A000000u
#define FILESELECT_STAGE_LABELS        0x008A0470u

static const char cw_description[] = SA2V_TEXT("\tVisit the Chao Garden.", "\tVisite le jardin Chao.");

enum { MENU_CONTEXT_NONE, MENU_CONTEXT_EXTRA, MENU_CONTEXT_OPTIONS };
static int menu_context;
extern void (*sa2v_d3d9_diag_log)(const char *) __attribute__((weak));
uint64_t sa2v_plat_mono_us(void);

unsigned sa2v_mainmenu_fix_file_stage_labels(void *memory) {
    uint8_t *g = memory;
    unsigned changed = 0;
    for (unsigned level = 46; level < 60; ++level) {
        uint8_t *entry = g + FILESELECT_STAGE_LABELS + level * 4u;
        if (gc_rd32(entry) == 0u) { gc_wr32(entry, UINT32_MAX); ++changed; }
    }
    return changed;
}

int sa2v_mainmenu_draw_mode(uint32_t current_menu, uint32_t current_submenu) {
    if (current_menu > 1u) return 0;
    return current_submenu <= 2u ? 1 : -1;
}

static int menu_input_active(const uint8_t *g) {
    return gc_rd32(g + MAINMENU_CURRENT_MENU) == 1u &&
           gc_rd32(g + MAINMENU_CURRENT_SUBMENU) == 2u;
}

/* ---- layout: 5 rows (1P, 2P, Extra, Options, Exit) or 6 rows (+ CHAO WORLD at row 2) */
enum { R_P1, R_P2, R_CW, R_EXTRA, R_OPT, R_EXIT, R_NONE };
static int cw_on;
void sa2v_mainmenu_set_cw_row(int on) { cw_on = on != 0; }
int  sa2v_mainmenu_cw_row_on(void) { return cw_on; }
static void sync_cw(void) { sa2v_mainmenu_set_cw_row(sa2v_opt.cw_menu_btn); }

static int role_of(int row) {
    if (row < 0) return R_NONE;
    if (cw_on) return row <= 5 ? row : R_NONE;
    switch (row) { case 0: return R_P1; case 1: return R_P2; case 2: return R_EXTRA; case 3: return R_OPT; case 4: return R_EXIT; default: return R_NONE; }
}
int sa2v_mainmenu_row_is_cw(int row) { return role_of(row) == R_CW; }
int sa2v_mainmenu_last_row(void) { return cw_on ? 5 : 4; }
int sa2v_mainmenu_row_context(int row) { const int r = role_of(row); return r == R_EXTRA ? 1 : r == R_OPT ? 2 : 0; }
int sa2v_mainmenu_cw_confirm(int row, uint32_t input_down) {
    return sa2v_mainmenu_row_is_cw(row) && (input_down & MAINMENU_INPUT_OK) && !(input_down & MAINMENU_INPUT_MOVE);
}
void sa2v_mainmenu_row_art(int row, uint32_t out[2]) {
    static const uint32_t ids[R_NONE][2] = { {0, 0}, {0, 0}, {MAINMENU_CW_LABEL, MAINMENU_CW_LABEL_SEL}, {2u, 8u}, {3u, 9u}, {81u, 91u} };
    const int r = role_of(row);
    out[0] = out[1] = 0;
    if (r == R_EXTRA || r == R_OPT || r == R_EXIT || r == R_CW) { out[0] = ids[r][0]; out[1] = ids[r][1]; }
}
uint32_t sa2v_mainmenu_top_description_id(uint32_t id) {
    return cw_on && id == 5u ? MAINMENU_EXIT_DESC_ID : id;
}
uint32_t sa2v_mainmenu_action_target(int row) {
    switch (role_of(row)) {
    case R_CW:    return MAINMENU_EXTRA_ACTION;
    case R_EXTRA: return MAINMENU_EXTRA_ACTION;
    case R_OPT:   return MAINMENU_OPTIONS_ACTION;
    case R_EXIT:  return MAINMENU_EXIT_ACTION;
    default:      return 0;
    }
}
int sa2v_mainmenu_parent_slot(int context, int row) {
    if (context == MENU_CONTEXT_EXTRA) return row == 0 ? 2 : -1;
    if (context == MENU_CONTEXT_OPTIONS) return row >= 2 && row <= 5 ? row - 1 : -1;
    return row;
}
int sa2v_mainmenu_extra_list_back(uint32_t input_down) {
    return (input_down & 0x02u) && !(input_down & 0xC0u);
}
int sa2v_mainmenu_visible_slot(int row) { return role_of(row) == R_NONE ? -1 : row; }
int sa2v_mainmenu_skip_row(int row, int direction) {
    (void)direction;
    if (cw_on) return row >= 6 ? 5 : row;
    if (row == 5 || row == 6) return 4;
    return row;
}
int sa2v_mainmenu_row_undim(int row, uint32_t dlc_flag, uint32_t all_dimmed) {
    return row == 5 && role_of(row) == R_EXIT && dlc_flag != 0u && all_dimmed == 0u;
}
int sa2v_mainmenu_cursor_valid(uint32_t cursor) {
    return cursor >= 0x00400000u && cursor <= MAINMENU_GUEST_LIMIT - 0xB1u;
}

static void restore_mainmenu_actions(uint8_t *g) {
    for (int row = 2; row <= sa2v_mainmenu_last_row(); ++row) {
        const uint32_t target = sa2v_mainmenu_action_target(row);
        const uint32_t address = MAINMENU_ACTION_TABLE + (uint32_t)row * 4u;
        if (gc_rd32(g + address) != target) gc_wr32(g + address, target);
    }
}
static void restore_mainmenu_art(uint8_t *g) {
    for (int row = 2; row <= sa2v_mainmenu_last_row(); ++row) {
        uint32_t ids[2];
        sa2v_mainmenu_row_art(row, ids);
        uint32_t address = MAINMENU_SPRITE_TABLE + (uint32_t)row * 24u + 4u;
        for (uint32_t column = 0; column < 2; ++column, address += 4u)
            if (ids[column] && gc_rd32(g + address) != ids[column]) gc_wr32(g + address, ids[column]);
    }
}
static uint32_t alloc_text(void *state, uint8_t *g, const char *str, size_t n, uint32_t slot) {
    const uint32_t mm = gc_rd32(g + MAINMENU_MEMMAN);
    if (!mm) return 0;
    const uint32_t args[3] = { (uint32_t)n + 4u, 0, 0 };
    const uint32_t p = gc_call(state, gc_rd32(g + mm), NULL, 3, args);
    if (!p) return 0;
    gc_wr32(g + p, 0x12345678u);
    const uint32_t text = p + 4u;
    memcpy(g + text, str, n);
    for (uint32_t locale = 0; locale < 12u; ++locale) {
        const uint32_t table = gc_rd32(g + MAINMENU_DESCRIPTION_TABLES + locale * 4u);
        if (table < 0x00C00000u || table > 0x00C80000u) continue;
        gc_wr32(g + table + slot * 4u, text);
    }
    return text;
}
static void set_cw_description(void *state, uint8_t *g) {
    static uint32_t cw_text;
    if (cw_on && !cw_text) cw_text = alloc_text(state, g, cw_description, sizeof cw_description, MAINMENU_CW_DESC_ID);
}
static void restore_mainmenu_descriptions(uint8_t *g) {
    static int patched;
    const int layout = cw_on ? 2 : 1;
    if (patched == layout) return;
    for (uint32_t locale = 0; locale < 12u; ++locale) {
        const uint32_t table = gc_rd32(g + MAINMENU_DESCRIPTION_TABLES + locale * 4u);
        if (table < 0x00C00000u || table > 0x00C80000u) return;
        const uint32_t extra = gc_rd32(g + table + 7u * 4u);
        const uint32_t options = gc_rd32(g + table + 4u * 4u);
        const uint32_t quit = gc_rd32(g + table + 6u * 4u);
        if (cw_on) {
            gc_wr32(g + table + 3u * 4u, extra);
            gc_wr32(g + table + 4u * 4u, options);
        } else {
            gc_wr32(g + table + 2u * 4u, extra);
            gc_wr32(g + table + 3u * 4u, options);
            gc_wr32(g + table + 4u * 4u, quit);
        }
    }
    patched = layout;
}

int sa2v_mainmenu_trace;
int sa2v_menu_resident;
int sa2v_mainmenu_cache_keep = 1;
int sa2v_texcache_noshare;
static int mr_force, mr_grace;
static void mt_note(const char *what) {
    if (!sa2v_mainmenu_trace || !sa2v_d3d9_diag_log) return;
    char line[112]; snprintf(line, sizeof line, "MENUTRACE note %s", what); sa2v_d3d9_diag_log(line);
}

/* ---- Main menu row draw wrap (0x6687A0) */
void *__real_sub_6687a0(void *state, uint32_t pc, void *memory);
void *__wrap_sub_6687a0(void *state, uint32_t pc, void *memory) {
    uint8_t *g = (uint8_t *)memory;
    sync_cw();
    const uint32_t esp = gc_rd32((uint8_t *)state + GC_ESP);
    if (gc_rd32(g + esp) == MAINMENU_PARENT_DRAW_RETURN && menu_context) {
        const int row = (int32_t)gc_rd32((uint8_t *)state + GC_ECX) - 19;
        const int slot = sa2v_mainmenu_parent_slot(menu_context, row);
        if (slot < 0) return gc_return(state, memory, 0);
        gc_wr32((uint8_t *)state + GC_EAX, MAINMENU_PARENT_POSITION_TABLE + (uint32_t)slot * 12u);
    }
    if (gc_rd32(g + esp) == MAINMENU_DRAW_RETURN) {
        const int mode = sa2v_mainmenu_draw_mode(gc_rd32(g + MAINMENU_CURRENT_MENU),
                                                  gc_rd32(g + MAINMENU_CURRENT_SUBMENU));
        if (mode < 0) return gc_return(state, memory, 0);
        if (mode == 0) return __real_sub_6687a0(state, pc, memory);
        restore_mainmenu_actions(g);
        restore_mainmenu_art(g);
        restore_mainmenu_descriptions(g);
        set_cw_description(state, g);
        const int row = (int32_t)gc_rd32((uint8_t *)state + GC_ECX);
        const int slot = sa2v_mainmenu_visible_slot(row);
        if (slot < 0) return gc_return(state, memory, 0);
        if (sa2v_mainmenu_row_undim(row, gc_rd32(g + MAINMENU_DLC_FLAG), gc_rd32(g + MAINMENU_ALL_DIM_FLAG))) {
            uint32_t bits = gc_rd32(g + esp + 4u);
            float colour;
            memcpy(&colour, &bits, sizeof colour);
            colour *= 2.0f;
            memcpy(&bits, &colour, sizeof bits);
            gc_wr32(g + esp + 4u, bits);
        }
        gc_wr32((uint8_t *)state + GC_EAX, MAINMENU_POSITION_TABLE + (uint32_t)slot * 12u);
    }
    return __real_sub_6687a0(state, pc, memory);
}

/* ---- Footer description wrap (0x666F90) */
void *__real_sub_666f90(void *state, uint32_t pc, void *memory);
void *__wrap_sub_666f90(void *state, uint32_t pc, void *memory) {
    sync_cw();
    if (cw_on && gc_rd32((uint8_t *)memory + MAINMENU_CURRENT_SUBMENU) != 16u) {
        uint8_t *eax = (uint8_t *)state + GC_EAX;
        gc_wr32(eax, sa2v_mainmenu_top_description_id(gc_rd32(eax)));
    }
    return __real_sub_666f90(state, pc, memory);
}

/* ---- Frontend texture-list cache (menu_resident) */
#if defined(__arm__)
#  include <psp2/kernel/sysmem.h>
uint32_t sa2v_gxm_pool_deferred_kb(void) __attribute__((weak));
int sa2v_gxm_memstat_snapshot(uint32_t out[6]) __attribute__((weak));
static unsigned tc_cdram_free_kb(void) {
    uint32_t m[6];
    if (sa2v_gxm_memstat_snapshot && sa2v_gxm_memstat_snapshot(m) && m[4] > m[3]) {
        const uint32_t def = sa2v_gxm_pool_deferred_kb ? sa2v_gxm_pool_deferred_kb() : 0u;
        return m[4] - m[3] + (def < m[3] ? def : m[3]);
    }
    SceKernelFreeMemorySizeInfo i; i.size = sizeof i;
    return sceKernelGetFreeMemorySize(&i) < 0 ? 0u : (unsigned)(i.size_cdram / 1024);
}
#else
static unsigned tc_cdram_free_kb(void) { return 64u * 1024u; }
#endif

#define TC_MAX 12
#define TC_MIN_FREE_KB (12u * 1024u)
#define TC_MAIN_PARK_MIN_KB (6u * 1024u)
static struct { uint32_t list, eax; char name[32]; uint8_t loaded, parked; } tc[TC_MAX];
static int tc_dest_main;
static int tc_on(const uint8_t *g) { return sa2v_menu_resident && GM32(g, 0x0174B040u) == 14u; }
int sa2v_mainmenu_resident_hold(const void *memory) { return sa2v_menu_resident && !mr_force && GM32((const uint8_t *)memory, 0x0174B040u) == 14u; }
static int tc_allowed(const char *nm) {
    return !strcmp(nm, "stageMap") || !strcmp(nm, "stageMapBG") || !strcmp(nm, "storyMain") || !strcmp(nm, "newMenu") || !strncmp(nm, "fileSelect_", 11)
        || !strncmp(nm, "alphaTitle", 10) || !strcmp(nm, "options") || !strcmp(nm, "emblemResult") || !strncmp(nm, "soundTest", 9);
}
static int tc_is_main(const char *nm) {
    return !strcmp(nm, "storyMain") || !strcmp(nm, "newMenu") || !strncmp(nm, "fileSelect_", 11) || !strncmp(nm, "alphaTitle", 10);
}
static int tc_find(uint32_t list) { for (int i = 0; i < TC_MAX; i++) if (tc[i].list == list && (tc[i].loaded || tc[i].parked)) return i; return -1; }
static int tc_ptr_ok(uint32_t p) { return p > 0x400000u && p < 0x1FFFFFF0u; }
static int tc_list_has_slot(const uint8_t *g, uint32_t list, uint32_t slot) {
    const uint32_t arr = GM32(g, list), n = GM32(g, list + 4u);
    if (!tc_ptr_ok(arr) || n > 1024u) return 0;
    for (uint32_t k = 0; k < n; k++) if (GM32(g, arr + 12u * k + 8u) == slot) return 1;
    return 0;
}
unsigned sa2v_texcache_detach_shared(void *memory, uint32_t list) {
    uint8_t *g = memory;
    if (sa2v_texcache_noshare || !tc_ptr_ok(list)) return 0;
    const uint32_t arr = GM32(g, list), n = GM32(g, list + 4u);
    if (!tc_ptr_ok(arr) || n > 1024u) return 0;
    unsigned cut = 0;
    for (uint32_t k = 0; k < n; k++) {
        const uint32_t slot = GM32(g, arr + 12u * k + 8u);
        if (!slot) continue;
        for (int j = 0; j < TC_MAX; j++) {
            if (!tc[j].list || tc[j].list == list || !(tc[j].loaded || tc[j].parked) || !tc_ptr_ok(tc[j].list)) continue;
            if (tc_list_has_slot(g, tc[j].list, slot)) { gc_wr32(g + arr + 12u * k + 8u, 0u); ++cut; break; }
        }
    }
    return cut;
}
int sa2v_texcache_load_hit(const void *memory, const char *name, uint32_t list, uint32_t *eax) {
    tc_dest_main = 0;
    if (!tc_on((const uint8_t *)memory)) return 0;
    const int i = tc_find(list);
    if (i < 0 || !tc[i].parked || strcmp(tc[i].name, name)) { tc_dest_main = tc_is_main(name); return 0; }
    tc[i].parked = 0; tc[i].loaded = 1; *eax = tc[i].eax;
    return 1;
}
void sa2v_texcache_loaded(const void *memory, const char *name, uint32_t list, uint32_t eax) {
    (void)memory;
    int i = tc_find(list);
    if (i >= 0) { tc[i].loaded = tc[i].parked = 0; tc[i].list = 0; }
    if (!sa2v_menu_resident || !tc_allowed(name) || eax != 1u || strlen(name) >= sizeof tc[0].name) return;
    for (i = 0; i < TC_MAX && tc[i].list; i++) {}
    if (i == TC_MAX) return;
    tc[i].list = list; tc[i].eax = eax; tc[i].loaded = 1; tc[i].parked = 0; snprintf(tc[i].name, sizeof tc[i].name, "%s", name);
}
int sa2v_texcache_free_park(const void *memory, uint32_t list) {
    const uint8_t *g = memory;
    const int i = tc_find(list);
    if (i < 0) { sa2v_texcache_detach_shared((void *)memory, list); return 0; }
    if (tc[i].parked) return 1;
    const unsigned floor_kb = tc_is_main(tc[i].name) ? TC_MAIN_PARK_MIN_KB : TC_MIN_FREE_KB;
    if (!tc_on(g) || mr_force || tc_cdram_free_kb() < floor_kb) {
        tc[i].loaded = 0; tc[i].list = 0;
        sa2v_texcache_detach_shared((void *)memory, list);
        return 0;
    }
    tc[i].parked = 1; tc[i].loaded = 0;
    return 1;
}
static void tc_forget(void) { memset(tc, 0, sizeof tc); }
static int tc_any_parked(void) { for (int i = 0; i < TC_MAX; i++) if (tc[i].parked) return 1; return 0; }
static void tc_flush(void *state, const char *why) {
    (void)why;
    if (!tc_any_parked()) return;
    const int f = mr_force; mr_force = 1;
    uint8_t saved[SA2V_GLUE_STATE_BYTES] __attribute__((aligned(16)));
    memcpy(saved, state, sizeof saved);
    for (int i = 0; i < TC_MAX; i++) if (tc[i].parked) {
        const uint32_t list = tc[i].list;
        tc[i].parked = 0; tc[i].loaded = 1;
        gc_call1(state, 0x0077F9F0u, list);
    }
    memcpy(state, saved, sizeof saved);
    mr_force = f;
}
int sa2v_texcache_flush_rank(const char *nm) {
    if (!strncmp(nm, "storyMain", 9)) return 6;
    if (!strcmp(nm, "newMenu")) return 5;
    if (!strncmp(nm, "fileSelect_", 11)) return 4;
    if (!strncmp(nm, "alphaTitle", 10)) return 3;
    if (!strcmp(nm, "stageMap") || !strcmp(nm, "stageMapBG")) return 1;
    return 0;
}
void sa2v_texcache_pressure(void *state) {
    const int dest_main = tc_dest_main; tc_dest_main = 0;
    if (!tc_any_parked() || tc_cdram_free_kb() >= TC_MIN_FREE_KB) return;
    if (dest_main) {
        int other = 0;
        for (int i = 0; i < TC_MAX; i++) if (tc[i].parked && !tc_is_main(tc[i].name)) other = 1;
        if (!other) return;
    }
    const int f = mr_force; mr_force = 1;
    uint8_t saved[SA2V_GLUE_STATE_BYTES] __attribute__((aligned(16)));
    memcpy(saved, state, sizeof saved);
    for (int rank = 0; rank <= 6 && tc_cdram_free_kb() < TC_MIN_FREE_KB; rank++)
        for (int i = 0; i < TC_MAX && tc_cdram_free_kb() < TC_MIN_FREE_KB; i++) {
            if (!tc[i].parked || sa2v_texcache_flush_rank(tc[i].name) != rank) continue;
            if (dest_main && tc_is_main(tc[i].name)) continue;
            const uint32_t list = tc[i].list;
            tc[i].parked = 0; tc[i].loaded = 1;
            gc_call1(state, 0x0077F9F0u, list);
        }
    memcpy(state, saved, sizeof saved);
    mr_force = f;
}

static void mainlists_preload(void *state, uint8_t *g) {
#if !defined(__arm__)
    (void)state; (void)g;
#else
    const int e = g[0x0174AFD1u] != 0;
    const struct { const char *name; uint32_t list; } want[4] = {
        { "storyMain", 0x00C625F0u }, { "newMenu", 0x00C6A240u }, { "fileSelect_e", 0x08873DB4u }, { "alphaTitle_e", 0x00C698B8u }
    };
    uint8_t saved[SA2V_GLUE_STATE_BYTES] __attribute__((aligned(16)));
    memcpy(saved, state, sizeof saved);
    for (int k = 0; k < 4; k++) {
        if (k >= 2 && !e) break;
        if (tc_find(want[k].list) >= 0) continue;
        if (tc_cdram_free_kb() < TC_MIN_FREE_KB + 5u * 1024u) break;
        sa2v_menu_load_static_texlist(state, g, want[k].name, want[k].list);
        const int i = tc_find(want[k].list);
        if (i >= 0 && tc[i].loaded) { tc[i].loaded = 0; tc[i].parked = 1; }
    }
    memcpy(state, saved, sizeof saved);
#endif
}

void *__real_sub_666600(void *state, uint32_t pc, void *memory);
void *__wrap_sub_666600(void *state, uint32_t pc, void *memory) {
    memory = __real_sub_666600(state, pc, memory);
    sa2v_mainmenu_fix_file_stage_labels(memory);
    if (sa2v_menu_resident) {
        static unsigned ctor_calls;
        extern void sa2v_gfx_thread_fence_active(void) __attribute__((weak));
        extern void sa2v_gfx_thread_flush_deferred_active(void) __attribute__((weak));
        if (++ctor_calls >= 2u) {
            if (&sa2v_gfx_thread_flush_deferred_active) sa2v_gfx_thread_flush_deferred_active();
            else if (&sa2v_gfx_thread_fence_active) sa2v_gfx_thread_fence_active();
            mr_grace = 1;
            const uint32_t dest_menu = GM32((uint8_t *)memory, MAINMENU_CURRENT_MENU);
            if (!(dest_menu == 3u || dest_menu == 10u || dest_menu == 12u || (ctor_calls >= 3u && dest_menu == 0u))) {
                mainlists_preload(state, memory);
            }
        }
    }
    return memory;
}

#if defined(__arm__)
extern int sa2v_d3dx_lazy_png __attribute__((weak));
extern int sa2v_d3dx_png_cache __attribute__((weak));
void *__real_sub_41d490(void *state, uint32_t pc, void *memory);
void *__wrap_sub_41d490(void *state, uint32_t pc, void *memory) {
    const uint8_t *g = memory;
    const uint32_t path = gc_rd32((uint8_t *)state + GC_ECX);
    static const char want[] = "soc\\leaderboards\\", keep[] = "soc\\alphatitle\\";
    int lazy = sa2v_menu_resident && &sa2v_d3dx_lazy_png && path > 0x00400000u && path < 0x1FFFFF00u;
    int resident = lazy && &sa2v_d3dx_png_cache;
    for (unsigned i = 0; lazy && want[i]; i++) { const int c = g[path + i]; if ((c >= 'A' && c <= 'Z' ? c + 32 : c) != want[i]) lazy = 0; }
    for (unsigned i = 0; resident && keep[i]; i++) { const int c = g[path + i]; if ((c >= 'A' && c <= 'Z' ? c + 32 : c) != keep[i]) resident = 0; }
    if (resident) {
        sa2v_d3dx_png_cache = 1;
        void *r = __real_sub_41d490(state, pc, memory);
        sa2v_d3dx_png_cache = 0;
        return r;
    }
    if (!lazy) {
        if (tc_any_parked() && path > 0x00400000u && path < 0x1FFFFF00u) {
            static const char smbg[] = "stagemapbg";
            int is_smbg = 0;
            for (unsigned i = 0; i < 64u && g[path + i] && !is_smbg; i++) {
                unsigned k = 0;
                while (smbg[k] && ((g[path + i + k] >= 'A' && g[path + i + k] <= 'Z') ? g[path + i + k] + 32 : g[path + i + k]) == smbg[k]) k++;
                is_smbg = !smbg[k];
            }
            if (is_smbg) { if (tc_cdram_free_kb() < 18u * 1024u) tc_flush(state, "stageMapBG load"); }
            else sa2v_texcache_pressure(state);
        }
        return __real_sub_41d490(state, pc, memory);
    }
    sa2v_d3dx_lazy_png = 1;
    void *r = __real_sub_41d490(state, pc, memory);
    sa2v_d3dx_lazy_png = 0;
    return r;
}

void *__real_sub_41d430(void *state, uint32_t pc, void *memory);
void *__wrap_sub_41d430(void *state, uint32_t pc, void *memory) {
    const uint8_t *g = memory;
    const uint32_t path = gc_rd32((uint8_t *)state + GC_EAX);
    static const char want[] = "dlc_title_menu_";
    int hit = 0;
    if (sa2v_menu_resident && &sa2v_d3dx_png_cache && path > 0x00010000u && path < 0x1FFFFF00u)
        for (unsigned i = 0; i < 200u && g[path + i] && !hit; i++) {
            unsigned k = 0;
            while (want[k] && ((g[path + i + k] >= 'A' && g[path + i + k] <= 'Z') ? g[path + i + k] + 32 : g[path + i + k]) == want[k]) k++;
            hit = !want[k];
        }
    if (!hit) return __real_sub_41d430(state, pc, memory);
    sa2v_d3dx_png_cache = 1;
    void *r = __real_sub_41d430(state, pc, memory);
    sa2v_d3dx_png_cache = 0;
    return r;
}

void *__real_sub_44c510(void *state, uint32_t pc, void *memory);
void *__wrap_sub_44c510(void *state, uint32_t pc, void *memory) {
    return __real_sub_44c510(state, pc, memory);
}
#endif

void sa2v_mainmenu_before_bank_reset(void *state, void *memory) {
    { extern void sa2v_homingret_before_bank_reset(void *, void *) __attribute__((weak)); if (sa2v_homingret_before_bank_reset) sa2v_homingret_before_bank_reset(state, memory); }
    { extern void sa2v_somersault_before_bank_reset(void *, void *) __attribute__((weak)); if (sa2v_somersault_before_bank_reset) sa2v_somersault_before_bank_reset(state, memory); }
    { extern void sa2v_alight_before_bank_reset(void *, void *) __attribute__((weak)); if (sa2v_alight_before_bank_reset) sa2v_alight_before_bank_reset(state, memory); }
    tc_forget();
#if defined(__arm__)
    {
        extern void sa2v_readcache_drop(void) __attribute__((weak));
        extern void sa2v_d3dx_pngcache_drop(void) __attribute__((weak));
        if (sa2v_readcache_drop && !sa2v_mainmenu_cache_keep) {
            sa2v_readcache_drop();
            if (sa2v_d3dx_pngcache_drop) sa2v_d3dx_pngcache_drop();
        }
    }
#endif
}

void sa2v_mainmenu_leave_check(void *state, void *memory) {
    uint8_t *g = memory;
    const uint32_t mode = GM32(g, 0x0174B040u);
    if (mr_grace) {
        if (mode == 13u) return;
        mr_grace = 0;
    }
    if (mode != 14u) tc_flush(state, "left the frontend");
}

/* ---- Loading screen visibility (hide_loading: 0 Off, 1 On, 2 Hybrid) + SP2D flush before PNG sprites */
static unsigned hy_shown, hy_hidden;
int sa2v_mainmenu_loading_shown(uint32_t caller, uint32_t game_mode, uint64_t now_us) {
    (void)caller; (void)game_mode; (void)now_us;
    return 0;
}
int sa2v_mainmenu_hybrid_hides(int card_alive, int title_tail) { return card_alive || title_tail; }
void sa2v_mainmenu_hybrid_note(int hidden) { if (hidden) hy_hidden++; else hy_shown++; }
void sa2v_mainmenu_hybrid_counts(unsigned *shown, unsigned *hidden) { *shown = hy_shown; *hidden = hy_hidden; }

void *__real_sub_41dc80(void *state, uint32_t pc, void *memory);
void *__wrap_sub_41dc80(void *state, uint32_t pc, void *memory) {
    { extern void sa2v_sp2d_flush(void *, void *) __attribute__((weak)); if (&sa2v_sp2d_flush) sa2v_sp2d_flush(state, memory); }
    extern int sa2v_blankhold_title_tail(void) __attribute__((weak));
    const int hybrid = sa2v_opt.hide_loading >= 2;
    const int hybrid_hide = hybrid && sa2v_mainmenu_hybrid_hides(GM32(memory, 0x01A5A284u) != 0u, sa2v_blankhold_title_tail ? sa2v_blankhold_title_tail() : 0);
    if (hybrid) {
        const uint32_t caller = GM32(memory, gc_rd32((uint8_t *)state + GC_ESP));
        if (caller == 0x00428208u || caller == 0x004282FDu || caller == 0x004283F4u || caller == 0x00428464u) sa2v_mainmenu_hybrid_note(hybrid_hide);
    }
    if (sa2v_opt.hide_loading == 1 || hybrid_hide) {
        const uint32_t caller = GM32(memory, gc_rd32((uint8_t *)state + GC_ESP));
        if (caller == 0x00428208u || caller == 0x004282FDu || caller == 0x004283F4u || caller == 0x00428464u)
            return gc_return(state, memory, gc_rd32((uint8_t *)state + GC_EAX));
    }
    return __real_sub_41dc80(state, pc, memory);
}

extern void sa2v_chaoui_flush(void *state, void *memory) __attribute__((weak));
void *__real_sub_669b90(void *state, uint32_t pc, void *memory);
void *__wrap_sub_669b90(void *state, uint32_t pc, void *memory) {
    if (&sa2v_chaoui_flush) sa2v_chaoui_flush(state, memory);
    return __real_sub_669b90(state, pc, memory);
}

/* ---- Stage Select handler (0x672760, over chs_672760): completes the optional Main Menu CHAO WORLD walk */
void *chs_672760(void *state, uint32_t pc, void *memory);
void *sub_672760(void *state, uint32_t pc, void *memory) {
    uint8_t *g = (uint8_t *)memory;
    if (sa2v_cwentry_state() != SA2V_CWE_IDLE) {
        const uint32_t sub = GM32(g, MAINMENU_CURRENT_SUBMENU);
        if (sub == 3u || sub == 5u) {
            sa2v_cwentry_cancel();   /* vanilla Chao World character select (sub 3) or stage start (sub 5) reached */
        } else {
            int tile = -1;
            for (unsigned i = 0; i < MAINMENU_SS_COUNT; i++)
                if ((int)GM32(g, MAINMENU_SS_LEVELS + 16u * i) == MAINMENU_LEVEL_CHAO_WORLD) tile = (int)i;
            const int scr = sub == 2u ? SA2V_CWE_SCR_STAGE : SA2V_CWE_SCR_OTHER;
            const sa2v_cwe_step_t st = sa2v_cwentry_step(scr, (int8_t)GM8(g, MAINMENU_SS_CURSOR), tile);
            if (st.set_cursor >= 0) g[MAINMENU_SS_CURSOR] = (uint8_t)st.set_cursor;
            if (st.input) gc_wr32(g + MAINMENU_INPUT_DOWN, st.input);
        }
    }
    return chs_672760(state, pc, memory);
}

/* ---- Main menu input handler wrap (0x664EC0) */
void *__real_sub_664ec0(void *state, uint32_t pc, void *memory);
void *__wrap_sub_664ec0(void *state, uint32_t pc, void *memory) {
    uint8_t *g = (uint8_t *)memory;
    sync_cw();
    const uint32_t submenu = gc_rd32(g + MAINMENU_CURRENT_SUBMENU);

    if (submenu == 10u) {
        /* EXTRA opened directly into Emblem Results / Sound Test: Back returns to top level. */
        const uint32_t cursor = gc_rd32(g + MAINMENU_CURSOR_PTR);
        uint8_t *input = g + MAINMENU_INPUT_DOWN;
        if (sa2v_mainmenu_cursor_valid(cursor) && sa2v_mainmenu_extra_list_back(gc_rd32(input))) {
            gc_wr32(input, 0); gc_wr32(input + 4, 0);
            memory = __real_sub_664ec0(state, pc, memory);
            if (gc_rd32(g + MAINMENU_CURRENT_SUBMENU) == 10u) {
                gc_wr32(g + cursor + 0x68u, 0); gc_wr32(g + cursor + 0x6Cu, 0);
                gc_wr32(g + cursor + 0x14u, 1);
                gc_wr32(g + MAINMENU_CURRENT_SUBMENU, 1u);
                sa2v_menu_sound(state, 0x8009);
            }
            return memory;
        }
        return __real_sub_664ec0(state, pc, memory);
    }

    if (submenu == 16u && menu_context) {
        const uint32_t cursor = gc_rd32(g + MAINMENU_CURSOR_PTR);
        if (!sa2v_mainmenu_cursor_valid(cursor)) return __real_sub_664ec0(state, pc, memory);
        uint8_t *row = g + cursor + 0xB0u;
        const uint8_t lo = menu_context == MENU_CONTEXT_EXTRA ? 0u : 2u;
        const uint8_t hi = menu_context == MENU_CONTEXT_EXTRA ? 0u : 5u;
        if (*row < lo) *row = lo;
        if (*row > hi) *row = hi;
        memory = __real_sub_664ec0(state, pc, memory);
        if (gc_rd32(g + MAINMENU_CURRENT_SUBMENU) == 16u) {
            if (*row < lo) *row = lo;
            if (*row > hi) *row = hi;
        }
        return memory;
    }

    if (!menu_input_active(g)) {
        if (cw_on && sa2v_cwentry_state() != SA2V_CWE_IDLE) {
            const uint32_t gm = GM32(g, 0x0174B040u);
            if (gm == 4u || gm == 5u) sa2v_cwentry_cancel();
            else if (gc_rd32(g + MAINMENU_CURRENT_MENU) == 1u && gc_rd32(g + MAINMENU_CURRENT_SUBMENU) == 4u) {
                const uint32_t md = gc_rd32(g + MAINMENU_LIST_CURSOR_PTR);
                if (sa2v_mainmenu_cursor_valid(md)) {
                    const sa2v_cwe_step_t st = sa2v_cwentry_step(SA2V_CWE_SCR_LIST, (int8_t)g[md + 0x40u], -1);
                    if (st.input) gc_wr32(g + MAINMENU_INPUT_DOWN, st.input);
                }
            } else (void)sa2v_cwentry_step(SA2V_CWE_SCR_OTHER, 0, -1);
        }
        return __real_sub_664ec0(state, pc, memory);
    }

    restore_mainmenu_actions(g);
    const uint32_t cursor = gc_rd32(g + MAINMENU_CURSOR_PTR);
    if (!sa2v_mainmenu_cursor_valid(cursor)) return __real_sub_664ec0(state, pc, memory);

    uint8_t *cursor_byte = g + cursor + 0x24u;
    uint8_t *input = g + MAINMENU_INPUT_DOWN;
    const uint8_t original_input = *input;
    const uint8_t directions = original_input & 0x30u;
    int row = (int8_t)*cursor_byte;
    if (sa2v_mainmenu_skip_row(row, 0) != row) {
        row = sa2v_mainmenu_skip_row(row, directions & 0x10u ? -1 : 1);
        *cursor_byte = (uint8_t)row;
    }
    uint8_t cw_input = original_input;
    if (cw_on && sa2v_cwentry_state() != SA2V_CWE_IDLE) {
        const sa2v_cwe_step_t st = sa2v_cwentry_step(SA2V_CWE_SCR_MAIN, row, -1);
        if (st.set_cursor >= 0) { row = st.set_cursor; *cursor_byte = (uint8_t)row; }
        cw_input = (uint8_t)(original_input | st.input);
        *input = cw_input;
    }

    if (directions) *input = (uint8_t)(cw_input & (uint8_t)~0x0Cu);
    const int selected_row = row;
    const int cw_confirm = sa2v_mainmenu_cw_confirm(row, cw_input) && sa2v_cwentry_state() == SA2V_CWE_IDLE;
    if (cw_confirm) *input = (uint8_t)(cw_input & (uint8_t)~0x0Cu);

    memory = __real_sub_664ec0(state, pc, memory);
    *input = original_input;

    if (cw_confirm) {
        sa2v_menu_sound(state, MAINMENU_SOUND_OK);
        sa2v_cwentry_begin();
    }

    if (gc_rd32(g + MAINMENU_CURRENT_SUBMENU) == 15u && sa2v_mainmenu_row_context(selected_row) == 1) {
        /* EXTRA goes straight to Emblem Results / Sound Test round buttons. */
        gc_wr32(g + cursor + 0xA0u, 0); gc_wr32(g + cursor + 0xA4u, 0);
        gc_wr32(g + cursor + 0x68u, 1);
        gc_wr32(g + MAINMENU_CURRENT_SUBMENU, 9u);
        menu_context = MENU_CONTEXT_NONE;
        mt_note("extra: opened Extra list");
    } else if (gc_rd32(g + MAINMENU_CURRENT_SUBMENU) == 15u && sa2v_mainmenu_row_context(selected_row) == 2) {
        menu_context = MENU_CONTEXT_OPTIONS;
        g[cursor + 0xB0u] = 2u;
    }

    row = (int8_t)*cursor_byte;
    if (sa2v_mainmenu_skip_row(row, 0) != row)
        *cursor_byte = (uint8_t)sa2v_mainmenu_skip_row(row, directions & 0x10u ? -1 : 1);
    return memory;
}

#if defined(__arm__)
/* "...saving" indicator anchored cleanly in the 16:9 top-right corner */
static void *mm_saving_anchor(void *(*orig)(void *, uint32_t, void *), void *state, uint32_t pc, void *memory) {
    uint8_t *g = (uint8_t *)memory;
    double old_x; float old_y;
    memcpy(&old_x, g + 0x00907288u, 8);
    memcpy(&old_y, g + 0x008AF024u, 4);
    const double new_x = 734.0;
    const float new_y = 10.0f;
    memcpy(g + 0x00907288u, &new_x, 8);
    memcpy(g + 0x008AF024u, &new_y, 4);
    void *r = orig(state, pc, memory);
    memcpy(g + 0x00907288u, &old_x, 8);
    memcpy(g + 0x008AF024u, &old_y, 4);
    return r;
}
void *__real_sub_456140(void *state, uint32_t pc, void *memory);
void *__wrap_sub_456140(void *state, uint32_t pc, void *memory) { return mm_saving_anchor(__real_sub_456140, state, pc, memory); }
void *__real_sub_456fc0(void *state, uint32_t pc, void *memory);
void *__wrap_sub_456fc0(void *state, uint32_t pc, void *memory) { return mm_saving_anchor(__real_sub_456fc0, state, pc, memory); }
#endif
