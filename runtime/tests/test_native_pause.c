#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "../native/sa2v_costumeui.c"
#include "../native/sa2v_skinmenu.c"
int sa2v_skins_prefetch_frames;   /* 0: the Costumes preload is off in this test */
void sa2v_skins_prefetch_close(void *s) { (void)s; }
int sa2v_skins_prefetch(void *s, void *m, int p, const char *n) { (void)s; (void)m; (void)p; (void)n; return 0; }
sa2v_options_t sa2v_opt;
uint32_t sa2v_upv_model_bits(int ch) { (void)ch; return 0; }
int sa2v_shop_game_map(const sa2v_shopui_sprite *s, const sa2v_shop_region *r, int pw, int ph, sa2v_shop_mapped *o) { (void)s; (void)r; (void)pw; (void)ph; memset(o, 0, sizeof *o); return 1; }
int sa2v_shop_game_wallet(void) { return 0; }
static int scene_draws;
static uint8_t *layout_guest;
static int text_draws, layout_failed;
static int setup_check, setup_failed, setup_states, projection_calls, compact_sprites;
static unsigned setup_order;
static int stock_pause_draws;
static uint8_t *pause_text_guest;
static int pause_text_prepare_test, pause_text_prepare_failed, pause_text_prepare_calls;
static uint8_t *subtitle_guest;
static uint32_t subtitle_disp_expected;
static int subtitle_disp_seen, subtitle_disp_failed;
uint32_t sa2v_glue_call_on(void *state, uint32_t fn, unsigned nargs, const uint32_t *args) {
    if (pause_text_prepare_test && fn == 0x006B7F40u) {
        static const char *const want[] = {"CONTINUE", "RESTART", "COSTUMES", "HELP & OPTIONS", "QUIT"};
        const int i = pause_text_prepare_calls++;
        if (nargs != 4 || i >= 5 || strcmp((char *)pause_text_guest + args[0], want[i])) pause_text_prepare_failed = 1;
        return 0xD000u + (uint32_t)i;
    }
    if (setup_check && fn == 0x00420510u) {
        const uint32_t wanted = projection_calls ? 0x12345678u : 0;
        if (nargs != 4 || args[0] != wanted || args[1] != 0x3F000000u || args[2] != 0x3F400000u || args[3] != 0xAABBCCDDu ||
            GM8(layout_guest, 0x025EFFCCu) != (projection_calls != 0) ||
            (projection_calls == 0 ? setup_order != 0 : compact_sprites == 0)) setup_failed = 1;
        projection_calls++; setup_order++;
    }
    if (setup_check && fn == 0x00869070u) {
        static const uint32_t want[3][2] = {{3,0},{4,7},{5,0}};
        if (setup_states >= 3 || nargs != 2 || gc_rd32((uint8_t *)state + GC_ECX) != 0x5000u ||
            memcmp(args, want[setup_states < 3 ? setup_states : 0], sizeof want[0]) ||
            GM8(layout_guest, 0x025EFFCCu) || compact_sprites) setup_failed = 1;
        setup_states++; setup_order++;
    }
    if (fn == 0x0043F640u) {
        if (setup_check && (setup_states != 3 || !compact_sprites || GM8(layout_guest, 0x025EFFCCu))) setup_failed = 1;
        double pitch, x, y;
        memcpy(&pitch, layout_guest + 0x009052C8u, sizeof pitch);
        memcpy(&x, layout_guest + 0x00905080u, sizeof x);
        memcpy(&y, layout_guest + 0x00905378u, sizeof y);
        if (pitch != 40.0 || x != 325.0 || y != 246.0) layout_failed = 1;
        ++text_draws;
    }
    return 0;
}

void *skm_44e9c0(void *state, uint32_t pc, void *memory) { (void)state; (void)pc; return memory; }
static uint8_t *stock_guest; static uint8_t seen_count, seen_sel; static uint32_t seen_slot[6];
void *skm_440ad0(void *state, uint32_t pc, void *memory) {
    (void)state; (void)pc; stock_pause_draws++;
    if (stock_guest) {
        seen_count = GM8(stock_guest, 0x01933EB2u); seen_sel = GM8(stock_guest, 0x01933EB1u);
        memcpy(seen_slot, stock_guest + 0x01A558C4u, sizeof seen_slot);
    }
    return memory;
}
void sa2v_menu_color(uint8_t *g, float a, float r, float gr, float b) {
    const float c[4] = {a, r, gr, b}; memcpy(g + 0x025EFFD0u, c, sizeof c);
}
/* panel sprites (texture SKM_TEX_PAUSE_PANEL): screen rows top..bottom and texture rows v1..v2 of each draw */
static int panel_n; static float panel_top[4], panel_bot[4]; static int panel_v1[4], panel_v2[4];
void sa2v_menu_sprite_now(void *s, uint8_t *g, uint32_t tl, const sa2v_texanim *a,
                        float x,float y,float z,float sx,float sy,uint32_t flags) {
    (void)s;(void)g;(void)tl;(void)x;(void)z;(void)flags;
    if (setup_check) {
        if (setup_states != 3 || GM8(g, 0x025EFFCCu) || GM32(g, 0x400Cu) != 0x95234567u) setup_failed = 1;
        compact_sprites++;
    }
    if (a->texid == SKM_TEX_PAUSE_PANEL && panel_n < 4) {
        panel_top[panel_n] = y - a->cy * sy; panel_bot[panel_n] = panel_top[panel_n] + a->sy * sy;
        panel_v1[panel_n] = a->v1; panel_v2[panel_n] = a->v2; panel_n++;
    }
}
/* the panel drawn for n rows: one full sprite (five rows, as the user accepted) or two unscaled halves that abut,
 * texture rows matching their height, title from the top of the texture, frame from the bottom */
static int check_panel(void *state, uint8_t *guest, int n, float want_top, float want_bot) {
    int labels[5] = {0, 2, 3, 4, 1};
    panel_n = 0;
    pause_draw_compact(state, guest, labels, n);
    if (n >= 5) return panel_n == 1 && panel_top[0] == want_top && panel_bot[0] == want_bot && panel_v1[0] == 0 && panel_v2[0] == 255;
    if (panel_n != 2 || panel_top[0] != want_top || panel_bot[1] != want_bot || panel_bot[0] != panel_top[1]) return 0;
    const float h0 = panel_bot[0] - panel_top[0], h1 = panel_bot[1] - panel_top[1];
    return panel_v1[0] == 0 && panel_v2[0] == (int)h0 && panel_v2[1] == 255 && panel_v1[1] == 256 - (int)h1 &&
           panel_v2[0] > 24 && panel_v1[1] < 232;   /* the seam stays inside the plain panel (title bar 0..22, frame 236..) */
}

void *skm_43d240(void *state, uint32_t pc, void *memory) {
    (void)state; (void)pc; ++scene_draws;
    if (subtitle_guest) {
        if (GM32(subtitle_guest, 0x0128u) != subtitle_disp_expected) subtitle_disp_failed = 1;
        subtitle_disp_seen++;
    }
    return memory;
}
void *skm_43d310(void *state, uint32_t pc, void *memory) {
    return sub_43d240(state, pc, memory);
}
int main(void) {
    uint8_t state[4096] = {0};
    uint8_t *guest = calloc(1, 0x02800000u);
    if (!guest) return 19;
    gc_wr32(state + GC_ESP, 0x100);
    sub_43d240(state, 0, guest);
    if (scene_draws != 1) return 1;
    pause_dispatch_after_display(state, 0, guest);
    if (scene_draws != 1 || gc_rd32(state + GC_ESP) != 0x104) return 2;
    sub_43d240(state, 0, guest);
    if (scene_draws != 2 || pause_display_already_drawn) return 3;
    const float tint[4] = {0.6f, 0.4f, 0.3f, 0.2f};
    memcpy(guest + 0x025EFFD0u, tint, sizeof tint);
    sa2v_skinmenu_open = 1; skm.menu_tl = 1; skm.n = 0;
    sub_44e9c0(state, 0, guest);
    if (memcmp(guest + 0x025EFFD0u, tint, sizeof tint)) return 4;
    layout_guest = guest;
    const double old_layout[3] = {32.0, 320.0, 240.0};
    const uint32_t addr[3] = {0x009052C8u, 0x00905080u, 0x00905378u};
    for (int i=0;i<3;i++) memcpy(guest+addr[i], &old_layout[i], sizeof(double));
    gc_wr32(state + GC_ESP, 0x2000);
    pause_text_state=1;
    int labels[5]={0,1,2,3,4};
    GM8(guest,0x01933EB2u)=6;
    pause_draw_compact(state,guest,labels,5);
    pause_draw_compact(state,guest,labels,4);
    if (text_draws != 9 || layout_failed || GM8(guest,0x01933EB2u)!=6) return 5;
    for (int i=0;i<3;i++) if (memcmp(guest+addr[i],&old_layout[i],sizeof(double))) return 6;
    puts("four/five row text anchors match; stock layout constants/count restored");
    /* panel: five rows (pitch 40, rows 146..306) keep the full 256 panel 112..368; four rows (166..286) the same
     * margins in 216 (132..348); three rows 176 (152..328) */
    if (!check_panel(state, guest, 5, 112.0f, 368.0f)) return 7;
    if (!check_panel(state, guest, 4, 132.0f, 348.0f)) return 8;
    if (!check_panel(state, guest, 3, 152.0f, 328.0f)) return 9;
    pause_text_state = 0;
    if (!check_panel(state, guest, 4, 132.0f, 348.0f)) return 10;
    puts("pause panel: full for five rows, 216 for four (two halves, no overlap), 176 for three");
    /* The compact replacement must preserve the stock list's state setup without drawing the stock panel too. */
    gc_wr32(guest + 0x02670544u, 0x4000u); gc_wr32(guest + 0x01A557C0u, 0x5000u);
    gc_wr32(guest + 0x5000u, 0x6000u); gc_wr32(guest + 0x605Cu, 0x00869070u);
    gc_wr32(guest + 0x0193411Cu, 0x12345678u); gc_wr32(guest + 0x019341C4u, 0x3F000000u);
    gc_wr32(guest + 0x019341C8u, 0x3F400000u); gc_wr32(guest + 0x019341C0u, 0xAABBCCDDu);
    for (int skip_projection = 0; skip_projection < 2; skip_projection++) {
        setup_states = projection_calls = compact_sprites = setup_order = setup_failed = 0;
        gc_wr32(guest + 0x01A55808u, (uint32_t)skip_projection); gc_wr32(guest + 0x400Cu, 0xA1234567u);
        GM8(guest,0x025EFFCCu)=1; setup_check=1; pause_text_state=1;
        pause_draw_compact(state,guest,labels,5);
        setup_check=0;
        if (setup_failed || setup_states != 3 || projection_calls != (skip_projection ? 0 : 2) ||
            compact_sprites != 1 || GM8(guest,0x025EFFCCu) != 1) return 11;
    }
    /* The original confirmation/fallback renderer remains responsible for its own setup. */
    gc_wr32(guest + 0x017472BCu, 0); setup_states=0; setup_check=1;
    sub_440ad0(state, 0, guest); setup_check=0;
    if (stock_pause_draws != 1 || setup_states != 0) return 12;
    gc_wr32(guest + 0x017472BCu, 1); gc_wr32(guest + 0x01A558B8u, 1);
    setup_check=1; sub_440ad0(state, 0, guest); setup_check=0;
    if (stock_pause_draws != 2 || setup_states != 0) return 13;
    puts("compact pause: stock depth setup before sprites; projection pair and sprite flag lifetime match; fallback unchanged");
    /* Pack-less Chao World pause: native text is prepared without a menu pack, then replaces stock Settings with the
     * requested label. Other stock text objects, the cursor row, and original count must be restored afterwards. */
    skm.menu_tl = 0; stock_guest = guest;
    pause_text_guest = guest; pause_text_state = 0; pause_text_prepare_calls = 0;
    pause_text_prepare_failed = 0; pause_text_prepare_test = 1;
    prepare_pause_text(state, guest);
    pause_text_prepare_test = 0;
    if (pause_text_prepare_failed || pause_text_prepare_calls != 5 || pause_text_state != 1 || pause_text[3] != 0xD003u) return 18;
    gc_wr32(guest + 0x017472BCu, 1); gc_wr32(guest + 0x01A558B8u, 0); gc_wr32(guest + 0x01A558BCu, 0);
    for (int i = 0; i < 6; i++) gc_wr32(guest + 0x01A558C4u + 4u * (uint32_t)i, 0xA0u + (uint32_t)i);
    for (int stock = 5; stock <= 6; stock++) {
        const int rows = stock == 6 ? 4 : 3;
        const uint32_t want[4] = {0xA0, stock == 6 ? 0xA1 : 0xD003, stock == 6 ? 0xD003 : 0xA5, 0xA5};
        GM8(guest, 0x01933EB2u) = (uint8_t)stock; GM8(guest, 0x01933EB1u) = 9; pause_sel = rows - 1;
        const int before = stock_pause_draws;
        sub_440ad0(state, 0, guest);
        if (stock_pause_draws != before + 1 || seen_count != rows || seen_sel != rows - 1) return 14;
        for (int i = 0; i < rows; i++) if (seen_slot[i] != (uint32_t)want[i]) return 15;
        for (int i = 0; i < 6; i++) if (gc_rd32(guest + 0x01A558C4u + 4u * (uint32_t)i) != 0xA0u + (uint32_t)i) return 16;
        if (GM8(guest, 0x01933EB2u) != stock || GM8(guest, 0x01933EB1u) != 9) return 17;
    }
    stock_guest = NULL;
    puts("pack-less pause: Help & Options native label replaces Settings; original slots, count and cursor restored");
    /* K11: suppress the subtitle callback only while drawing the paused scene, then restore it for resume. */
    subtitle_guest = guest; subtitle_disp_expected = 0x1234u; subtitle_disp_seen = subtitle_disp_failed = 0;
    gc_wr32(guest + 0x01AEFD50u, 0x0100u); gc_wr32(guest + 0x0128u, subtitle_disp_expected);
    gc_wr32(guest + 0x017472BCu, 0);
    sub_43d240(state, 0, guest);
    gc_wr32(guest + 0x017472BCu, 1); subtitle_disp_expected = 0;
    sub_43d240(state, 0, guest);
    if (subtitle_disp_failed || subtitle_disp_seen != 2 || GM32(guest, 0x0128u) != 0x1234u) return 20;
    subtitle_guest = NULL;
    puts("pause hint subtitle: hidden during paused draw and restored for gameplay");
    free(guest);
    puts("costume draw restores incoming sprite tint");
    puts("pause transition: one scene draw; duplicate skipped; next frame restored");
    return 0;
}
