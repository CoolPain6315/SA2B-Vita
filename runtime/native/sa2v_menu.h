/* sa2v_menu.h: a small in-game menu layer drawn with the game's OWN 2D sprite routines and textures
 * (see sa2v_menu.c; first user: the character menu of sa2v_charsel.c; next: the skin selector).
 *
 * Drawing goes through the game's sprite queue (0x66EF40, the routine behind every stage-select / menu sprite), so
 * the menu has the game's look, depth sorting and fades for free. Textures: either the game's stage-select texlist
 * (StageMap, anims 0..103 of StageMapAnims) or a texture PAK of our own, loaded into a game texlist with the game's
 * LoadCharTextures (the PAK reaches the game's file layer through a VFS redirect, sa2v_menu_pak_redirect).
 *
 * Everything here runs on the game thread inside a wrapper of a translated function (needs `state`). */
#ifndef SA2V_MENU_H
#define SA2V_MENU_H
#include <stdint.h>

/* NJS_TEXANIM (20 bytes): sprite size, centre, UV rectangle in 0..255 units of the texture, texture index, attr */
typedef struct { int16_t sx, sy, cx, cy, u1, v1, u2, v2, texid, attr; } sa2v_texanim;

/* sprite flags of the queue routine: 0x20 = queue (depth-sorted, drawn with the menu), 0x02 = as the menu boxes use */
#define SA2V_SPR_QUEUE 0x20u
#define SA2V_SPR_BOX   0x22u

/* the game's InputDown bits [0x1DEFAB0] (presses of this frame; menus read it): */
#define SA2V_IN_BACK   0x02u      /* B (Vita: Circle) */
#define SA2V_IN_OK     0x0Cu      /* A or START (Vita: Cross / START) */
#define SA2V_IN_UP     0x10u
#define SA2V_IN_DOWN   0x20u
#define SA2V_IN_LEFT   0x40u
#define SA2V_IN_RIGHT  0x80u
uint32_t sa2v_menu_input_down(const uint8_t *g);

/* ---- primitives */
void sa2v_menu_color(uint8_t *g, float a, float r, float gr, float b);   /* sprite colour (1,1,1,1 = as is) */
/* one sprite of `texlist` (guest NJS_TEXLIST *) with texture rectangle `a`, top-left-ish at (x, y) in the game's
 * 640x480 menu space, depth z (the stage select uses -95 .. -80), scale sx/sy */
void sa2v_menu_sprite(void *state, uint8_t *g, uint32_t texlist, const sa2v_texanim *a, float x, float y, float z,
                      float sx, float sy, uint32_t flags);
/* the same through the sprite queue 0x66EF40, rotated by ang (BAMS, 0x10000 = one turn) about (x, y) when ang != 0 */
void sa2v_menu_sprite_ang(void *state, uint8_t *g, uint32_t texlist, const sa2v_texanim *a, float x, float y, float z,
                          float sx, float sy, uint32_t flags, int32_t ang);
/* the same, drawn NOW with njDrawSprite2D 0x77D0B0 (no queue): for drawing inside a display pass where the menu sprite
 * queue is not flushed, e.g. during a stage (the queue 0x1A3DA68 is only drawn by the menus' display 0x441650).
 * attr: 0x20 alpha blend, 0x02 use the colour of sa2v_menu_color */
#define SA2V_SPR_ALPHA 0x20u
#define SA2V_SPR_COLOR 0x02u
void sa2v_menu_sprite_now(void *state, uint8_t *g, uint32_t texlist, const sa2v_texanim *a, float x, float y, float z,
                          float sx, float sy, uint32_t attr);
/* the same, rotated by ang (BAMS, 0x10000 = one turn) about (x, y): attr bit 0 of 0x77D0B0 */
void sa2v_menu_sprite_now_ang(void *state, uint8_t *g, uint32_t texlist, const sa2v_texanim *a, float x, float y, float z,
                              float sx, float sy, uint32_t attr, int32_t ang);
/* one of the stage select's own sprites (StageMapAnims[anim], Display_stageMapTexture 0x675C90) */
void sa2v_menu_stagemap(void *state, uint8_t *g, int anim, float x, float y, float z, float scale, uint32_t flags);
/* M2 lever 2 (run.cfg cw_private_tl=1, default off): the Chao World picker's StageMap copy lives in its OWN static texlist object, so the stage select
 * (which loads the game's StageMap into 0xC68B68) never forces a release / reload of it. While this is non-zero sa2v_menu_stagemap draws the stock
 * icons through it (sa2v_menu_sprite with the anim record copied from the game's table 0xC68C50) instead of Display_stageMapTexture. 0 = the game's own. */
extern uint32_t sa2v_menu_stagemap_tl;
int sa2v_menu_sound_rc(void *state, int id);       /* same, returns the queue slot (>= 0) or -1 when the game refused the id */
void sa2v_menu_sound(void *state, int id);          /* 0x8000 move, 0x8001 ok, 0x8009 back, 0x800A refused */
void sa2v_menu_voice(void *state, int id);          /* the menu guide voice (2 = "select your character", 3 = stage) */

/* ---- textures of our own: PAK name (without .pak), e.g. "sa2v_csel"; returns the guest texlist or 0 */
uint32_t sa2v_menu_load_texlist(void *state, uint8_t *g, const char *name);
/* load PRS/<name>.pak into an EXISTING static texlist object with the game's 0x44C350 (ECX = name, EDX = texlist), as the
 * stage select does for StageMap (0xC68B68); free with sa2v_menu_free_static_texlist (FreeTexList only, no FreeMemory) */
void sa2v_menu_load_static_texlist(void *state, uint8_t *g, const char *name, uint32_t texlist_obj);
void sa2v_menu_free_static_texlist(void *state, uint32_t texlist_obj);
void sa2v_menu_free_texlist(void *state, uint8_t *g, uint32_t texlist);
/* make resource/gd_PC/PRS/<name>.pak open `host_path` (chains to the redirect installed before; 8 names; the same name
 * again changes its target, e.g. one name loaded several times from different files) */
void sa2v_menu_pak_redirect(const char *name, const char *host_path);
void sa2v_menu_pak_redirect_dir(const char *name, const char *host_path, const char *dir);   /* dir "prs" / "soc"; host_path "" = off */

/* ---- a compact picker (single row by default; optional grid for Chao World) */
#define SA2V_MENU_MAX 16
typedef struct {
    int16_t tex;          /* texture index in the menu's own texlist, -1 = use game_anim */
    int16_t game_anim;    /* StageMapAnims index when tex < 0 (or the own texture is missing) */
    uint8_t locked;       /* drawn as the menu's lock icon, cannot be confirmed */
    int16_t grey1;        /* 1 + the own-texlist texture holding this item's greyscale icon (the locked look: it shows behind the small '?' tile); 0 = none, the plain lock icon */
    int8_t  name_row;     /* row of the name sheet (menu.name_*) drawn while this item is highlighted; -1 = no name */
    int     value;        /* caller's id (a character pick, a skin index ...) */
} sa2v_menu_item;

typedef struct {
    int open, sel, n;
    sa2v_menu_item item[SA2V_MENU_MAX];
    uint32_t texlist;     /* own texlist (0 = not loaded: items fall back to game_anim) */
    int16_t lock_anim;    /* StageMapAnims index of the lock icon ('?') */
    int16_t cursor_anim;  /* StageMapAnims index of the selection frame */
    int16_t box_anim;     /* StageMapAnims index of the panel behind the row, -1 none */
    float box_sy;         /* optional nonuniform panel y-scale; 0 = normal game's uniform StageMap draw */
    float box_y_offset;   /* optional panel centre offset from x/y, used with box_sy */
    float x, y, z;        /* panel top-left in menu space, depth */
    float step, scale;    /* item spacing (px) and item scale */
    float row_x, row_y;   /* centre of the item row relative to (x, y); sprites are drawn centred */
    int grid_cols;        /* 0 = one row; otherwise center each row and use grid_step_y */
    float grid_step_y;
    float preview_x, preview_y, preview_scale;   /* the selected item again, large (scale 0 = no preview) */
    /* highlighted item's name plate: a sheet in the own texlist (texture name_tex, rows `name_pitch` px apart); `name`
     * is the texanim of row 0 (texid set by the draw); drawn centred at (x + name_x, y + name_y); name_tex < 0 = none.
     * Locked items show no name. */
    int16_t name_tex, name_pitch;
    sa2v_texanim name;
    float name_x, name_y;
    sa2v_texanim own;     /* texture rectangle used for own-texlist items (texid set per item); cx/cy = half size */
    int16_t shadow1;      /* 1 + the own-texlist texture of the soft dark shadow (64 x 64, whole texture) drawn under the '?' tile of a locked item; 0 = none */
    int16_t lock_tex;      /* 1 + a neutral-grey own-texlist question-mark texture; 0 = legacy game animation */
} sa2v_menu;

enum { SA2V_MENU_NONE, SA2V_MENU_MOVED, SA2V_MENU_CONFIRM, SA2V_MENU_CANCEL, SA2V_MENU_REFUSED };
/* LEFT/RIGHT (and UP/DOWN) cycle, OK confirms (refused on a locked item), BACK cancels; plays the menu sounds */
int  sa2v_menu_handle(void *state, sa2v_menu *m, uint32_t down);
void sa2v_menu_draw(void *state, uint8_t *g, const sa2v_menu *m);
#endif
