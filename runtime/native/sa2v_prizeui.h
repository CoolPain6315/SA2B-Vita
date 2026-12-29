/* sa2v_prizeui.h: the PRIZE window shown on the Chao Race / Karate select screens (docs/features/CHAO_PRIZES.md, Jast-approved
 * mockups v2_*.png). Pure part (host-tested in runtime/tests/test_prizeui.c): the baked piece list, the region table
 * (sa2v_prize.reg, "PZR1") and the layout that turns a prize into a sprite list in 960x544 screen pixels.
 * The pieces are baked on the Mac from the user's game files by tools/chaoprize/make_prize_pak.py (never in git).
 * The game side (sa2v_chaoprize_game.c) maps the list to the menu's space with sa2v_shop_game_map and draws it with
 * sa2v_menu_sprite_now. Text is glyph sprites: every glyph sprite is as wide as its pen advance (+ outline overhang). */
#ifndef SA2V_PRIZEUI_H
#define SA2V_PRIZEUI_H
#include <math.h>
#include <stdint.h>
#include "sa2v_chaoprize.h"

/* Prize window & results card colours / dimensions */
#define RS_ARGB(a, r, g, b) (((uint32_t)(a) << 24) | ((uint32_t)(r) << 16) | ((uint32_t)(g) << 8) | (uint32_t)(b))
#define RS_BAND_ALPHA_WIN   242u
#define RS_ULINE_ARGB       RS_ARGB(240, 255, 255, 255)
#define RS_ULINE_SH_ARGB    RS_ARGB(90, 0, 0, 0)
#define RS_ULINE_H          3
#define RS_GREY             RS_ARGB(255, 196, 204, 214)
#define RS_YELLOW           RS_ARGB(255, 255, 222, 40)
#define RS_CARD_FRAME       RS_ARGB(255, 205, 210, 220)
#define RS_CARD_OUTLINE     RS_ARGB(255, 20, 24, 34)
#define RS_CARD_BORDER      2
#define RS_CARD_SIDE(pic)   ((pic) + 2 * RS_CARD_BORDER + 2)
#define RS_CARD_PIC_OFF     (RS_CARD_BORDER + 1)
#define RS_PZ_W             156
#define RS_PZ_ROW_PITCH     27
#define RS_PZ_PAD_BOTTOM    10
#define RS_CC_W             196
#define RS_CC_UNLOCK_PIC    56
#define RS_CC_STAMP_K100    37
#define RS_SLIDE_MS         250u
#define RS_HOLD_MS          600u
#define RS_SLAM_MS          500u
#define RS_SLAM_LAND_PERMIL 450u
#define RS_SLAM_START_MS    (RS_SLIDE_MS + RS_HOLD_MS)
#define RS_SLAM_LAND_MS     (RS_SLAM_START_MS + RS_SLAM_MS * RS_SLAM_LAND_PERMIL / 1000u)
#define RS_SLAM_SCALE_FROM  2.4f
#define RS_SLAM_ALPHA_FROM  0.25f

typedef struct { int visible; float scale, alpha; int jolt_x, jolt_y; int landed; } rs_slam;
static inline rs_slam rs_slam_eval(unsigned ms) {
    rs_slam s = { 0, 1.0f, 1.0f, 0, 0, 0 };
    if (ms < RS_SLAM_START_MS) return s;
    s.visible = 1;
    const float t = ms >= RS_SLAM_START_MS + RS_SLAM_MS ? 1.0f : (float)(ms - RS_SLAM_START_MS) / (float)RS_SLAM_MS;
    const float land = RS_SLAM_LAND_PERMIL / 1000.0f;
    if (t < land) {
        const float u = t / land, e = u * u * u;
        s.scale = RS_SLAM_SCALE_FROM - (RS_SLAM_SCALE_FROM - 1.0f) * e;
        s.alpha = RS_SLAM_ALPHA_FROM + (1.0f - RS_SLAM_ALPHA_FROM) * e;
        return s;
    }
    const float u = (t - land) / (1.0f - land);
    const float k = u * 2.5f > 1.0f ? 1.0f : u * 2.5f;
    s.scale = 1.0f - 0.08f * sinf(3.14159265f * k);
    const float j = 3.0f * expf(-u * 7.0f) * sinf(u * 40.0f);
    s.jolt_x = (int)lroundf(j); s.jolt_y = (int)lroundf(-j * 0.5f);
    s.landed = 1;
    return s;
}
static inline int rs_slam_sound_due(unsigned prev_ms, unsigned ms) { return prev_ms < RS_SLAM_LAND_MS && ms >= RS_SLAM_LAND_MS; }
static inline int rs_slide_dx(unsigned ms, int card_w) {
    if (ms >= RS_SLIDE_MS) return 0;
    const float u = (float)ms / (float)RS_SLIDE_MS, e = 1.0f - (1.0f - u) * (1.0f - u) * (1.0f - u);
    return (int)lroundf((1.0f - e) * (float)(card_w + 30));
}
static inline void rs_stamp_centre(int px, int py, int ps, int sw, int sh, int bx0, int by0, int *cx, int *cy) {
    int x = px + ps / 2, y = py + ps / 2;
    if (x - sw / 2 < bx0 + 2) x = bx0 + 2 + sw / 2;
    if (y - sh / 2 < by0 + 2) y = by0 + 2 + sh / 2;
    *cx = x; *cy = y;
}

/* sprite ids (the baker and the runtime share this list). Drive icons and labels are in PRIZE-index order Y,P,G,R = Swim, Fly, Run, Power */
enum {
    PZ_WHITE = 0,            /* solid white 8x8: fills, tinted by colour */
    PZ_TAB_O, PZ_TAB_B,      /* the white PRIZE tab, orange / blue text */
    PZ_DRV0,                 /* 4 drive icons (42 px high) */
    PZ_RING = PZ_DRV0 + 4,   /* ring icon (x76 y60 w28 h31 of ad_common, 1.3x) */
    PZ_LBL_DRV0,             /* 4 labels "Swim Chaos Drive" ... (22 px white) */
    PZ_LBL_RINGS = PZ_LBL_DRV0 + 4,   /* "Rings" 22 px white */
    PZ_LBL_ROUND,            /* "+100 Rings for every round won" 18 px yellow */
    PZ_LBL_LOSES,            /* "If your Chao loses:" 18 px light blue */
    PZ_TAB_WON_O, PZ_TAB_WON_B,   /* the results popup's tab "YOU WON!" (orange / blue) */
    PZ_LBL_TOTAL,            /* "Ring Total" 22 px white */
    PZ_RB_L, PZ_RB_M, PZ_RB_R,   /* the game's Chao World ring box (ad_common x73 y56 w53 h40) cut in three: ring part (36 px), stretchable cream strip (6 px), right cap (11 px) */
    PZ_PORT0,                /* 4 portraits 36 px: Chaos, Tikal, Chao Walker, Dark Chao Walker (8 x 8 = not baked) */
    PZ_FY0 = PZ_PORT0 + 4,   /* 13 yellow 30 px glyphs: 0-9 x + , */
    PZ_FW0 = PZ_FY0 + 13,    /* 94 white 18 px glyphs: ASCII 33..126 */
    PZ_FD0 = PZ_FW0 + 94,    /* 11 dark-brown 24 px glyphs for the ring box: 0-9 , */
    /* ---- the REWARD card kit (Jast 2026-11-13, Rewards window variant B; shared by the Stage Select Rewards card, the select-screen PRIZE column
     * and the results popup). Appended after the original pieces, so the ids above are unchanged; the .reg sprite count grew, so the .pak and the
     * .reg must be deployed together (an old .reg is rejected by pz_parse_reg and the windows stay off). */
    PZ_CARD0 = PZ_FD0 + 11,  /* 9: the game's plate_m tinted (.55,.62,.95) alpha .92, nine-slice pieces TL T TR L C R BL B BR (corner PZ_CARD_C) */
    PZ_BAR_O0 = PZ_CARD0 + 9,/* 3: orange header bar, left cap (8) / stretchable middle (4) / right cap (8), 22 px high */
    PZ_BAR_B0 = PZ_BAR_O0 + 3,   /* 3: the same in blue (karate) */
    PZ_PFRAME = PZ_BAR_B0 + 3,   /* 64x64 gold double frame with the navy well; the portrait sits inset by size * 4 / 64 */
    PZ_STAR,                 /* the four-point sparkle (the shop pack's STAR art), tinted / pulsed by the runtime */
    PZ_LBL_H_REWARD, PZ_LBL_H_PRIZE, PZ_LBL_H_WON,   /* 16 px white bar headings "REWARD" "PRIZE" "YOU WON!" (label padding PZ_LABEL_PAD) */
    PZ_TAG_COSTUME, PZ_TAG_CHAR, PZ_TAG_STAGE, PZ_TAG_UNLOCK,   /* rounded purple pill tags (the shop's SPECIAL strip look): SPECIAL COSTUME / NEW CHARACTER / NEW STAGE / reward UI (menufont has no K, so no \"UNLOCK\"), native size, no padding */
    PZ_TAG_BAR0, PZ_TAG_BAR1, PZ_TAG_BAR2,   /* 3: the reward UI bar's red rounded background, left cap (8) / stretchable middle (4) / right cap (8), 18 px high: drawn across the window's full width, the PZ_TAG_UNLOCK lettering (text only) centred on it */
    PZ_TAG_PBAR0, PZ_TAG_PBAR1, PZ_TAG_PBAR2,   /* 3: the same bar in purple (SPECIAL COSTUME / NEW CHARACTER / NEW STAGE); the PZ_TAG_* lettering is text only */
    /* ---- the Stage Select REWARD card, design B4 (Jast 2026-11-17; mock evidence/portraits/style-ref/G2_B4_scourge_red.png). Appended: the ids above are unchanged,
     * the .reg grew, so sa2v_prize.pak and .reg are deployed together. All of it lives in the prize pack the Stage Select already preloads (no new load). */
    PZ_RW_PANEL0,            /* 3: the dark-blue rounded panel with its white rim, left cap (PZ_RW_PANEL_CAP) / stretchable middle (4) / right cap, PZ_RW_PANEL_H high */
    PZ_RW_PILL0 = PZ_RW_PANEL0 + 3,   /* 3: the purple pill with its lavender rim, cap (PZ_RW_PILL_CAP) / stretchable middle (4) / cap, PZ_RW_PILL_H high; lettering = the PZ_TAG_* sprites */
    PZ_RW_HEAD = PZ_RW_PILL0 + 3,     /* "UNLOCKED BY THIS MISSION", yellow italic, a label (PZ_LABEL_PAD padding) */
    PZ_RN0,                  /* PZ_RN_N italic white glyphs 24 px, ASCII PZ_RN_FIRST.. (lower case folds to upper): the item's name (font 3 of pz_text) */
    PZ_TAG_STD = PZ_RN0 + 64,   /* the purple pill "STANDARD COSTUME" (holiday costumes, Jast 2026-11-17): appended last, so every id above is unchanged; the .pak and .reg are deployed together */
    PZ_RW_PILLB0 = PZ_TAG_STD + 1,   /* 3: the BLUE pill (standard costumes, Jast 2026-11-17 "standard costume reward banner should be blue"), like PZ_RW_PILL0 */
    PZ_TAG_BBAR0 = PZ_RW_PILLB0 + 3, /* 3: the tag bar in blue (results popup, standard costumes), like PZ_TAG_PBAR0 */
    /* ---- rw4 (Jast 2026-11-20): the fixed 300x120 Stage Select REWARD window + the shared special-costume shine (sa2v_shine.h). Appended again; they live on their own
     * atlas page (page 2), so pages 0 and 1 are bit-identical to before. The .pak and .reg are deployed together. */
    PZ_SHINE = PZ_TAG_BBAR0 + 3,   /* the diagonal glint band (80x92), cropped by the layout where it leaves the portrait (pz_sprite.cl..cb) */
    PZ_STARW,                /* the pure-white four-point lens flare (64x64) */
    PZ_GLOW,                 /* soft warm ghost disc (32x32) */
    PZ_RINGFX,               /* thin expanding ring (72x72) */
    PZ_LBL_UNLOCKS,          /* "UNLOCKS" 15 px white (label padding PZ_LABEL_PAD) */
    PZ_LBL_CLEAR,            /* "Clear this mission" 14 px light blue (label) */
    PZ_TAG_COSTUME_STD,      /* "COSTUME" lettering of the blue tag bar of standard costumes (text only, like PZ_TAG_COSTUME) */
    PZ_NG0,                  /* PZ_NG_N gold 22 px glyphs, ASCII 33..126: the reward name (font 4 of pz_text) */
    PZ_STAMP_CLEARED = PZ_NG0 + 94,   /* the worn red-ink CLEARED rubber stamp of a cleared mission reward (Jast 2026-11-23; tools/ui/make_ui_stamps.py), tilted -12 deg, shadow/halo included, native size 182x82 */
    PZ_MF0 = PZ_STAMP_CLEARED + 1,   /* PZ_MF_N white glyphs, ASCII 33..126: the Chao World shop's OWN message font (efmsgfont_ascii24E.bin, 24 px cells, no outline), pen advances from the game's width table; font 5 of pz_text. Black Market (pt1204 K): the stock look. Appended: ids above unchanged; the .pak and .reg are deployed together */
    PZ_BM_MUSIC = PZ_MF0 + 94,   /* "Music" in the stock tag lettering (yellow, dark outline): M, s cut from "Mask", u, i from "Fruit", c from "Special" of the shop's own al_stg_kinder_ad_tex kin_ad_waku1/2 (pt1204 K); native size */
    PZ_BM_RINGS,             /* the stock "rings" lettering (kin_ade_moji2), native size */
    /* ---- Black Market redesign (Jast 2026-12-07 13:21, BUILD_SPEC items 1-4). Appended: ids above unchanged; the .reg grew, so the .pak and .reg are deployed together with the eboot.
     * PZ_BM_MUSIC is now the approved T3 tag word (76x30, tag3.py: the game's own letter fills with the "Item" outline + shadow; cy = its baseline row), and the
     * PZ_MF font is baked the way the game's own font texture is (RGB = A, so straight-alpha blending gives colour * a * a, the stock's faint dark rim). */
    PZ_BM_STRIP0,            /* 3: the tab strip's rounded bar, white (tinted at runtime), left cap (PZ_BM_STRIP_CAP) / stretchable middle (4) / right cap, PZ_BM_STRIP_H high */
    PZ_BM_PILL0 = PZ_BM_STRIP0 + 3,   /* 3: the chosen tab's orange tag, white, cap (PZ_BM_PILL_CAP) / middle (4) / cap, PZ_BM_PILL_H high */
    PZ_BM_LBL0 = PZ_BM_PILL0 + 3,     /* 4: "songs", "themes", "song", "theme": count-box labels built from kin_ade_moji1's letters at 12/13; cy = baseline row */
    /* ---- 2026-12-15 UI reskin (docs/features/UI_RESKIN_1215.md, sa2v_reskin.h): REWARD / PRIZE windows, mission toast, Chao results card.
     * Appended after PZ_BM_LBL0 + 4 so every id above is unchanged; sa2v_prize.pak and .reg are deployed together. */
    PZ_RS_BAND = PZ_BM_LBL0 + 4,      /* 256x64 square teal band (CU_BAND rows 18..95, no slant) */
    PZ_RS_H_REWARD28, PZ_RS_H_REWARD22, PZ_RS_H_PRIZE28, PZ_RS_H_YOUWON26, PZ_RS_H_PRIZE26,   /* SOC light-yellow headings with thicker drop shadow */
    PZ_RS_K_UNLOCKS10, PZ_RS_K_UNLOCKED9, PZ_RS_K_SHOP9, PZ_RS_K_SHOP8,   /* cyan chevron kickers */
    PZ_RS_K_MIS0,                     /* 5: ">> MISSION 1" .. ">> MISSION 5" */
    PZ_RS_LBL_UNLOCKS8 = PZ_RS_K_MIS0 + 5,   /* "UNLOCKS" 8 px cyan (Chao unlock chip) */
    PZ_RS_F_CLEAR, PZ_RS_F_LOSE, PZ_RS_F_TOTAL,   /* grey Arial Black footers: CLEAR THIS MISSION, IF YOUR CHAO LOSES, RING TOTAL */
    PZ_RS_TAG_SPEC10, PZ_RS_TAG_SPEC9, PZ_RS_TAG_STD10, PZ_RS_TAG_STD9, PZ_RS_TAG_CHAR10, PZ_RS_TAG_CHAR9, PZ_RS_TAG_STAGE10, PZ_RS_TAG_STAGE9,
    PZ_RS_RING,                       /* clean ring icon (orange tile removed) */
    PZ_RS_CHIP_L, PZ_RS_CHIP_M, PZ_RS_CHIP_R,   /* 3: 44 px navy rounded chip with light-blue rim (Chao unlock row) */
    PZ_RS_FBI0,                       /* PZ_RS_FBI_N (94) Arial Bold Italic 22 px white glyphs (2 px navy outline + shadow), ASCII 33..126; font 6 of pz_text */
    /* Step 7 (2026-12-16): song rewards (blue-teal SONG tag chip 10/9 px + soft round CD drop shadow) */
    PZ_RS_TAG_SONG10 = PZ_RS_FBI0 + 94,
    PZ_RS_TAG_SONG9,
    PZ_RS_CD_SHADOW,
    PZ_COUNT
};
#define PZ_RS_FBI_N 94
#define PZ_BM_STRIP_CAP 12
#define PZ_BM_STRIP_H 30
#define PZ_BM_PILL_CAP 13
#define PZ_BM_PILL_H 26
#define PZ_MF_N 94
#define PZ_NG_N 94
#define PZ_STAMP_W 182       /* the CLEARED stamp sprite (rotated, cropped to its ink) */
#define PZ_STAMP_H 82
#define PZ_RW_PANEL_H 74
#define PZ_RW_PANEL_CAP 16
#define PZ_RW_PILL_H 22
#define PZ_RW_PILL_CAP 11
#define PZ_RN_FIRST 33
#define PZ_RN_N 64
#define PZ_CARD_C 10         /* plate corner size / nine-slice edge */
#define PZ_BAR_H 22
#define PZ_BAR_CAP 8
#define PZ_PFRAME_PX 64
#define PZ_PORTRAITS 4
extern const char *const sa2v_pz_portrait_keys[PZ_PORTRAITS];   /* shop catalogue ids: character.chaos, .tikal, .chaowalker, .darkchaowalker */

/* baked text: label sprites keep 4 px of padding on every side, glyph sprites 2 px (so outlines are not clipped); the layout offsets them */
#define PZ_LABEL_PAD 4
#define PZ_GLYPH_PAD 2
/* the race / karate select-screen window (reskin1215 column layout) */
#define PZ_WIN_TOP 112         /* race select column top */
#define PZ_WIN_TOP_KARATE 132  /* karate: clear of the LEVEL SELECT banner (x 555..960, y 88..122) */
#define PZ_WIN_X 790           /* reskin1215 (156 wide: x 790..946, same right edge 946) */
#define PZ_WIN_W RS_PZ_W
#define PZ_POPUP_BOTTOM 452   /* the results popup sits bottom right: its bottom edge, above the game's button bar (y ~ 468) */
typedef struct { uint16_t page, x, y, w, h; int16_t adv, cy; } pz_region;   /* adv = pen advance (glyphs), cy = text centre row inside the sprite */
#define PZ_MAX_PAGES 4
typedef struct { int npages; uint16_t pw[PZ_MAX_PAGES], ph[PZ_MAX_PAGES]; pz_region spr[PZ_COUNT]; } pz_regions;
int pz_parse_reg(const uint8_t *buf, unsigned long n, pz_regions *out);   /* 1 = ok */

typedef struct { uint16_t spr; int16_t x, y, w, h; uint32_t argb; uint8_t cl, ct, cr, cb; } pz_sprite;   /* same field order as sa2v_shopui_sprite; cl.. = optional UV crop in 1/256 (sa2v_shine.h) */
#define PZ_MAX_DRAW 192

typedef struct {
    int karate;                  /* karate round bonus line */
    sa2v_prize_t win;
    int has_lose; sa2v_prize_t lose;   /* the "IF YOUR CHAO LOSES" lines (select window only; never on results popup) */
    const char *unlock;          /* display name of an unlock, or NULL */
    int portrait;                /* 0..PZ_PORTRAITS-1, or -1 */
    int popup;                   /* results card: bottom-right (944, 452); title "YOU WON!" when won, else "PRIZE" */
    int won;
    int show_total, total;       /* show_total: RING TOTAL row (the player's TotalRings) */
    unsigned tick;               /* legacy frame counter */
    unsigned anim_ms;            /* results card elapsed ms since slide-in started (drives A Slam CLEARED stamp when popup && unlock != NULL) */
} pz_view;

/* pen width of a glyph string / draws it: font 0 = yellow big (0-9 x + ,), 1 = white small, 2 = dark (0-9 ,), 3 = italic white name font, 5 = the shop's own message font (white, no outline: tint by argb) (A-Z 0-9 punctuation; lower case folds to upper). cy = text centre row on screen. */
int pz_text_w(const pz_regions *r, int font, const char *s);
int pz_text(const pz_regions *r, int font, int x, int cy, const char *s, uint32_t argb, pz_sprite *out, int n, int cap);
/* the same at scale k (glyphs and advances scaled to whole pixels, at least 1) */
int pz_text_scaled_w(const pz_regions *r, int font, const char *s, float k);
int pz_text_scaled(const pz_regions *r, int font, int x, int cy, const char *s, uint32_t argb, float k, pz_sprite *out, int n, int cap);
/* ---- card kit (shared look of the Rewards card and the PRIZE windows). All append to out[n..cap) and return the new count. */
/* plate (9 pieces) + header bar (3) + heading label `head` (PZ_LBL_H_*): the window rectangle x y w h, blue bar when `blue` */
int pz_card(const pz_regions *r, int x, int y, int w, int h, int blue, int head, pz_sprite *out, int n, int cap);
/* the gold portrait frame, size x size at x y; *inset = the portrait's offset inside it (portrait size = size - 2 * inset) */
int pz_pframe(const pz_regions *r, int x, int y, int size, int *inset, pz_sprite *out, int n, int cap);
/* three pulsing stars circling a frame of half-size `half` around (cx, cy); tick = frame counter. Stays within 1.09 * half of the centre (stars 4+ px, up to 0.56 * half wide). */
int pz_sparkle(const pz_regions *r, int cx, int cy, int half, unsigned tick, pz_sprite *out, int n, int cap);
#define PZ_SPARKLES 3
/* a tag (PZ_TAG_*) at x y at native size, scaled down proportionally when wider than maxw (> 0). *wout = drawn width, *hout = drawn height (may be NULL). */
/* a full-width bar (3 pieces at bar0) across the window x0..x0+W (2 px inset), the text-only tag sprite spr centred on it, at y */
int pz_tagbar(const pz_regions *r, int bar0, int spr, int x0, int y, int W, pz_sprite *out, int n, int cap);
int pz_tag(const pz_regions *r, int spr, int x, int y, int maxw, int *wout, int *hout, pz_sprite *out, int n, int cap);
/* The whole window: back to front into out[cap]; returns the count. *bx, *by, *bw, *bh = the window rectangle (may be NULL). */
int pz_layout(const pz_regions *r, const pz_view *v, pz_sprite *out, int cap, int *bx, int *by, int *bw, int *bh);
/* one tiny sprite of each rw4 piece (shine band, flare, ghost, ring, labels, tag lettering, gold glyph, tag bars) for the 1/255 alpha warm draw (docs/UI_ASSET_RULES.md) */
int pz_warm_extra(const pz_regions *r, pz_sprite *out, int n, int cap);
/* The Chao World HUD (top right): the game's ring box widened to the digits of `rings`, the number inside it in dark digits. Returns the sprite count. */
int pz_hud_layout(const pz_regions *r, int rings, int dy, pz_sprite *out, int cap);   /* dy > 0 lifts the box (the Chao World entrance slide, pz_toast_dy) */
int pz_hud_area_visible(int area); /* gardens and Main Hall; area 6 needs the hallway-position check below */
int pz_hud_kindergarten_hall3(float x, float y, float z);
int pz_hud_kindergarten_hall_cam(float x, float y, float z, const float cam[3]);
int pz_hud_kindergarten_hall(float x, float z); /* provisional corridor bounds from Vita roomprobe; exclude room clusters */
int pz_hud_area_transition(int previous_mode, int previous_area, int mode, int area); /* new Chao World area entry */
/* load the HUD pack now? Chao World (mode 5, level 90), a HUD area (or the Kindergarten, area 6), the player exists, the area stable for at
 * least PZ_PRELOAD_MIN_FRAMES (the area-change frame itself is never used) but before the HUD's own settle, and the screen fade alpha
 * ([0x171CDA3], 255 = covered) at least PZ_PRELOAD_FADE_MIN: the load's frozen frames are spent under the fade, never on a drawn lobby frame */
#define PZ_PRELOAD_MIN_FRAMES 2u
#define PZ_PRELOAD_MAX_FRAMES 60u   /* = HUD_SETTLE (sa2v_chaoprize_game.c): from there on the HUD path loads it anyway */
#define PZ_PRELOAD_FADE_MIN   0xC0u
int pz_hud_preload_now(int mode, int level, int area, unsigned area_settled, int have_player, unsigned fade_alpha);
/* PT5c item 1 (Jast: "still clipping through the floor on the blue panel floor where you spawn in Chao World"; pt5ctest log CHAOSPAWN frames 117-120):
 * the lobby places the player at the exact origin (0, 0, 0) standing on the land under the teleporter pad (status 0x1) and the pad's own collision
 * lifts him to y 3.09 (status 0x22) about 3 frames later. The preload at area_settled 2 froze that sunk frame for 144-241 ms. 1 = wait: the player is
 * still at the origin without object collision (status bit 0x2) and the area is younger than PZ_PRELOAD_SPAWN_MAX frames (then the preload goes on). */
#define PZ_PRELOAD_SPAWN_MAX 8u
int pz_hud_preload_wait_spawn(int have_pos, float x, float y, float z, uint32_t status, unsigned area_settled);
/* "x1 Run, x2 Swim, 160 Rings" (comma list: drives, then rings; "-" when empty) */
void pz_loss_text(const sa2v_prize_t *p, char *buf, unsigned cap);
/* "x5" / "+1,000" */
void pz_count_text(unsigned n, char *buf, unsigned cap);
void pz_ring_text(unsigned n, char *buf, unsigned cap);


/* ---- toast / fade timing of the windows (pure, host-tested). The results popup slides up from below the screen bottom over PZ_TOAST_MS (ease-out),
 * holds, and slides back down over PZ_TOAST_MS when it is dismissed; the select window fades in over PZ_FADE_MS. */
#define PZ_TOAST_MS 300u
#define PZ_FADE_MS 250u
/* vertical offset of the popup in px (0 = final place, `slide` = fully below the screen); -1 once the slide out has finished.
 * since_show: ms since it began to show; closing: 0 / 1; since_close: ms since the dismissal began. */
int pz_toast_dy(int slide, unsigned since_show, int closing, unsigned since_close);
/* fade-in factor 0..256 for `since` ms after the window became visible */
int pz_fade256(unsigned since);
#define PZ_UNLOCK_NAME_K 0.72f   /* the ONE scale of the unlock name in the prize windows (Jast 2026-11-13) */
#endif

