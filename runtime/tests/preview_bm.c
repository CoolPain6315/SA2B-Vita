/* preview_bm.c: Mac-side preview of the Black Market MUSIC tab (native/sa2v_chaoext_bm.c bm_draw + native/sa2v_chaoext_art.c, the REAL layout code)
 * with every sprite call stubbed to a "DUMP" line; tools/music/preview_bm.py composites the lines over a Vita shot of the shop with the prize text
 * pack and the chaoext pack atlases. Not a test of the guest calls: those stay a Vita check.
 * Usage: build/preview_bm LEVEL SEL [DLG] [TIME]   LEVEL 0 = games (SEL = group), 1 = songs of group SEL>>8, song SEL&255; DLG 1 = the Buy question;
 *        TIME = seconds of animation to run before the dumped frame (default 1.5). Env SA2V_PZREG = sa2v_prize.reg. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sa2v_menu.h"
#include "sa2v_shop_game.h"
#include "sa2v_guestcall.h"

/* ---- stubs of the guest-side helpers (before the included sources) */
static uint32_t pv_tl_prize = 0x100, pv_tl_cx = 0x200;
static float pv_col[4] = { 1, 1, 1, 1 };
static int pv_dump;
void sa2v_menu_color(uint8_t *g, float a, float r, float gr, float b) { (void)g; pv_col[0] = a; pv_col[1] = r; pv_col[2] = gr; pv_col[3] = b; }
static void pv_spr(uint32_t tl, const sa2v_texanim *a, float x, float y, float sx, float sy, int32_t ang) {
    if (!pv_dump) return;
    const uint32_t c = (uint32_t)(pv_col[0] * 255.0f + .5f) << 24 | (uint32_t)(pv_col[1] * 255.0f + .5f) << 16 | (uint32_t)(pv_col[2] * 255.0f + .5f) << 8 | (uint32_t)(pv_col[3] * 255.0f + .5f);
    printf("DUMP %s %d %d %d %d %d %d %d %d %d %.3f %.3f %.5f %.5f %d %08X\n", tl == pv_tl_cx ? "cx" : "pz", a->texid, a->sx, a->sy, a->cx, a->cy, a->u1, a->v1, a->u2, a->v2, x, y, sx, sy, ang, c);
}
void sa2v_menu_sprite_now(void *state, uint8_t *g, uint32_t tl, const sa2v_texanim *a, float x, float y, float z, float sx, float sy, uint32_t attr) { (void)state; (void)g; (void)z; (void)attr; pv_spr(tl, a, x, y, sx, sy, 0); }
void sa2v_menu_sprite_now_ang(void *state, uint8_t *g, uint32_t tl, const sa2v_texanim *a, float x, float y, float z, float sx, float sy, uint32_t attr, int32_t ang) { (void)state; (void)g; (void)z; (void)attr; pv_spr(tl, a, x, y, sx, sy, ang); }
uint32_t sa2v_menu_load_texlist(void *state, uint8_t *g, const char *name) { (void)state; (void)g; (void)name; return 0; }
void sa2v_menu_free_texlist(void *state, uint8_t *g, uint32_t tl) { (void)state; (void)g; (void)tl; }
void sa2v_menu_pak_redirect(const char *name, const char *p) { (void)name; (void)p; }
void sa2v_menu_sound(void *state, int id) { (void)state; (void)id; }
/* the guest calls of the stock drawing pieces (sa2v_chaoext_bm.c bm_st_*): dumped as CALL lines for tools/music/preview_bm.py, which draws the game's own records from the
 * game's textures. CALL fn eax ecx edx esi edi arg0 arg1 [+ the 16 record bytes at EAX for the quad function 0x583F50] */
static uint8_t *pv_mem;
uint32_t sa2v_glue_call_on(void *state, uint32_t fn, unsigned nargs, const uint32_t *args) {
    if (!pv_dump) return 0;
    const uint8_t *s = (const uint8_t *)state;
    uint32_t e[6];
    const int off[6] = { GC_EAX, GC_ECX, GC_EDX, GC_ESI, GC_EDI, GC_EBX };
    for (int i = 0; i < 6; i++) memcpy(&e[i], s + off[i], 4);
    printf("CALL %08X %08X %08X %08X %08X %08X %u %08X %08X", fn, e[0], e[1], e[2], e[3], e[4], nargs, nargs > 0 ? args[0] : 0, nargs > 1 ? args[1] : 0);
    if (fn == 0x583F50u && e[0] < 0x02600000u) { printf(" "); for (int i = 0; i < 16; i++) printf("%02X", pv_mem[e[0] + (uint32_t)i]); }
    printf("\n");
    return 0;
}
int sa2v_cx_on(int v) { return v != 0; }
/* the screen mapping of sa2v_shop_game.c (copied: that file needs the whole shop) */
#define SHOP_MENU_K    (480.0f / 544.0f)
#define SHOP_MENU_X0   (320.0f - 480.0f * SHOP_MENU_K)
#include <math.h>
int sa2v_shop_game_map(const sa2v_shopui_sprite *s, const sa2v_shop_region *r, int pw, int ph, sa2v_shop_mapped *o) {
    if (!s || !r || !o || pw <= 0 || ph <= 0 || !r->w || !r->h || s->w <= 0 || s->h <= 0) return 0;
    if (r->x + r->w > pw || r->y + r->h > ph) return 0;
    sa2v_shop_region rc;
    if (s->cl | s->ct | s->cr | s->cb) {
        const int x0 = r->x + (r->w * s->cl + 128) / 256, x1 = r->x + r->w - (r->w * s->cr + 128) / 256;
        const int y0 = r->y + (r->h * s->ct + 128) / 256, y1 = r->y + r->h - (r->h * s->cb + 128) / 256;
        if (x1 <= x0 || y1 <= y0) return 0;
        rc.page = r->page; rc.x = (uint16_t)x0; rc.y = (uint16_t)y0; rc.w = (uint16_t)(x1 - x0); rc.h = (uint16_t)(y1 - y0);
        r = &rc;
    }
    const int u1 = (int)((long)r->x * 256 / pw), v1 = (int)((long)r->y * 256 / ph);
    const int u2 = (int)(((long)(r->x + r->w) * 256 + pw - 1) / pw), v2 = (int)(((long)(r->y + r->h) * 256 + ph - 1) / ph);
    const float tx0 = (float)u1 * (float)pw / 256.0f, ty0 = (float)v1 * (float)ph / 256.0f;
    const float tw = (float)(u2 - u1) * (float)pw / 256.0f, th = (float)(v2 - v1) * (float)ph / 256.0f;
    const float kx = (float)s->w / (float)r->w, ky = (float)s->h / (float)r->h;
    const float x0 = (float)s->x - ((float)r->x - tx0) * kx, y0 = (float)s->y - ((float)r->y - ty0) * ky;
    const int iw = (int)lroundf(tw), ih = (int)lroundf(th);
    if (iw <= 0 || ih <= 0) return 0;
    o->x = x0 * SHOP_MENU_K + SHOP_MENU_X0; o->y = y0 * SHOP_MENU_K;
    o->sx = tw * kx * SHOP_MENU_K / (float)iw; o->sy = th * ky * SHOP_MENU_K / (float)ih;
    o->a.sx = (int16_t)iw; o->a.sy = (int16_t)ih; o->a.cx = 0; o->a.cy = 0;
    o->a.u1 = (int16_t)u1; o->a.v1 = (int16_t)v1; o->a.u2 = (int16_t)u2; o->a.v2 = (int16_t)v2;
    o->a.texid = (int16_t)r->page; o->a.attr = 0;
    return 1;
}
int sa2v_shop_game_map_solid(const sa2v_shopui_sprite *s, const sa2v_shop_region *r, int pw, int ph, sa2v_shop_mapped *o) { return sa2v_shop_game_map(s, r, pw, ph, o); }   /* the exact-box mapping of fills: the same here (the preview draws boxes as given) */
/* the prize text pack */
#include "sa2v_prizeui.h"
static pz_regions pv_reg;
const pz_regions *sa2v_chaoprize_text_pack_if_loaded(void) { return &pv_reg; }
uint32_t sa2v_chaoprize_text_texlist(void) { return pv_tl_prize; }
void (*sa2v_chaoprize_log)(const char *line);
void sa2v_chaoprize_text_preload(void *state, void *memory) { (void)state; (void)memory; }
/* the music tab's provider functions (sa2v_music_shop.c outside its host-test build) */
#include "sa2v_music_shop.h"
#include "sa2v_musicpick.h"
#include "sa2v_menutheme.h"
static sa2v_mp_state pv_mp; static sa2v_mt_state pv_mt;
sa2v_mp_state *sa2v_music_state(void) { return &pv_mp; }
sa2v_mt_state *sa2v_music_themes(void) { return &pv_mt; }
void (*sa2v_music_log)(const char *line);
int sa2v_music_bm_count(void) { return sa2v_music_shop_count(); }
const char *sa2v_music_bm_name(int i) { static char b[4][96]; static int k; char *o = b[k++ & 3]; sa2v_music_shop_title(i, o, 96); return o; }
int sa2v_music_bm_price(int i) { sa2v_music_shop_item it; if (!sa2v_music_shop_get(i, &it)) return -1; return sa2v_music_shop_owned(i) ? -1 : it.price; }
int sa2v_music_bm_buy(void *state, uint8_t *g, int i) { (void)state; (void)g; (void)i; return 0; }
void sa2v_music_shop_preview(void *state, uint8_t *g, int i) { (void)state; (void)g; (void)i; }
/* the game's routines the wrappers chain to (never called here) */
void *__real_sub_58a170(void *s, uint32_t pc, void *m) { (void)s; (void)pc; return m; }
void *__real_sub_58bfc0(void *s, uint32_t pc, void *m) { (void)s; (void)pc; return m; }
void *__real_sub_58ab40(void *s, uint32_t pc, void *m) { (void)s; (void)pc; return m; }
void *__real_sub_58a210(void *s, uint32_t pc, void *m) { (void)s; (void)pc; return m; }
void *__real_sub_58bf60(void *s, uint32_t pc, void *m) { (void)s; (void)pc; return m; }
void *__real_sub_52ede0(void *s, uint32_t pc, void *m) { (void)s; (void)pc; return m; }
void *__real_sub_548f40(void *s, uint32_t pc, void *m) { (void)s; (void)pc; return m; }

#include "../native/sa2v_chaoext_art.c"
#include "../native/sa2v_chaoext_bm.c"

int main(int argc, char **argv) {
    const int lvl = argc > 1 ? atoi(argv[1]) : 0, sel = argc > 2 ? atoi(argv[2]) : 0, dlg = argc > 3 ? atoi(argv[3]) : 0;
    const float secs = argc > 4 ? (float)atof(argv[4]) : 1.5f;
    const char *regp = getenv("SA2V_PZREG");
    FILE *f = regp ? fopen(regp, "rb") : NULL;
    if (!f) { fprintf(stderr, "SA2V_PZREG: no prize .reg\n"); return 2; }
    static uint8_t buf[1 << 16]; const size_t nb = fread(buf, 1, sizeof buf, f); fclose(f);
    if (!pz_parse_reg(buf, nb, &pv_reg)) { fprintf(stderr, "bad .reg\n"); return 2; }
    sa2v_mp_init(&pv_mp);
    /* owned: a few, so the grey / Sold look shows (env SA2V_PV_OWNED = shop item indices, comma separated) */
    if (getenv("SA2V_PV_OWNED")) for (char *p = getenv("SA2V_PV_OWNED"); *p; ) {
        const int i = atoi(p); sa2v_music_shop_item it;
        if (sa2v_music_shop_get(i, &it)) { if (it.kind == SA2V_MSHOP_SONG) sa2v_mp_buy(&pv_mp, it.index); else pv_mt.owned |= 1u << it.index; }
        while (*p && *p != ',') p++; if (*p) p++;
    }
    uint8_t *g = calloc(1, 0x02700000u);   /* the guest address space incl. [0x2670544] (the nj state pointer, 0 here) */
    uint8_t *st = calloc(1, 4096);          /* a guest register file: only ESP and the scratch registers are touched */
    if (!g || !st) return 3;
    pv_mem = g; memcpy(st + GC_ESP, &(uint32_t){ 0x01000000u }, 4);
    a.tl = pv_tl_cx; a.tex = 1; a.npages = 2;             /* the chaoext pack "loaded" */
    bm.on = 1; bm.nfull = 4;
    const uint8_t stock[8] = { 1, 1, 3, 1, 7, 1, 9, 1 };  /* one egg, fruit, seed, hat: the stock tabs show */
    memcpy(bm.full, stock, 8);
    for (int t = 0; t < sa2v_cx_bm_ntabs; t++) if (!strcmp(sa2v_cx_bm_tabs[t].name, "MUSIC")) bm.tab = t;
    const sa2v_cx_bm_tab *tb = &sa2v_cx_bm_tabs[bm.tab];
    if (lvl == 0) { bm.gsel = sel; bm_clamp(&bm.gsel, &bm.gtop, tb->ngroups()); }
    else { bm.lvl = 1; bm.grp = sel >> 8; bm.gsel = bm.grp; bm.psel = sel & 255; bm_clamp(&bm.psel, &bm.ptop, tb->group_len(bm.grp)); bm.dlg = dlg; bm.dsel = dlg == 2 ? 0 : 1; }
    /* run the animation clock: frames at 1/30 s with the fake time below */
    for (float t = 0; t < secs; t += 1.0f / 30.0f) {
        pv_dump = t + 1.0f / 30.0f >= secs;
        bmt.last = 0;                                       /* the clock: add 1/30 s per frame */
        bmt.t += 1.0f / 30.0f; bmt.hl_t += 1.0f / 30.0f; bmt.flip_t += 1.0f / 30.0f;
        bm_draw(st, g);
        if (pv_dump) printf("END %s %s\n", tb->group_name(bm.lvl ? bm.grp : bm.gsel), bm.lvl ? tb->item_name(bm_cur_item(tb)) : "");
    }
    free(g);
    return 0;
}
