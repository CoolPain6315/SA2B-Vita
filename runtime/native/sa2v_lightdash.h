/* sa2v_lightdash.h: Light Speed Dash on Triangle (Xbox Y) for the Sonic-family characters (sa2v_lightdash.c). */
#ifndef SA2V_LIGHTDASH_H
#define SA2V_LIGHTDASH_H
#include <stdint.h>

/* decision of the Sonic_CheckActionWindow (0x7230E0) wrapper */
enum { SA2V_LD_ORIG = 0,      /* run the game's own function unchanged (vanilla) */
       SA2V_LD_PERFORM = 1,   /* Y pressed, the game offers Light Dash: call Sonic_PerformLightDash 0x724010, return 1 */
       SA2V_LD_SKIP = 2 };    /* B/X pressed, the game offers Light Dash, no Y: return 0 so B/X keep somersault etc. */

/* opt: sa2v_opt.light_dash_tri; charid2: CharObj2Base+3; count/items/selected: +0xC / +4..+0xB / +0xD;
 * press: Controllers[pnum].press (PC button bits, Y = 0x200); action_pressed: Action_Pressed[pnum] (B|X this frame) */
int sa2v_ld_decide(int opt, int charid2, int count, const int8_t items[8], int8_t selected, uint32_t press, int action_pressed);

/* the same, read from guest memory g for co2 (guest address) */
int sa2v_ld_eval(const uint8_t *g, uint32_t co2, int opt);

/* Action-window glyph scope: only the original one-prompt button quad, when THIS window's player offers Light Dash.
 * Caller return 0x794C95, quad 0x96F018; window is the display task's data at task+0x40. */
int sa2v_ld_prompt_eval(const uint8_t *g, uint32_t window, uint32_t caller, uint32_t quad, int opt);
/* Resolve a live owned Triangle texlist afresh, temporarily replace the original Circle descriptor, then restore it.
 * saved[0..1] hold ctx+8 / ctx+0x14. Return 0 leaves all guest memory unchanged. */
int sa2v_ld_prompt_begin(uint8_t *g, uint32_t ctx, uint32_t triangle_tl, uint32_t saved[2]);
int sa2v_ld_texlist_ok(const uint8_t *g, uint32_t triangle_tl);   /* the owned texlist still looks like the Triangle list (a stage end frees it) */
void sa2v_ld_prompt_end(uint8_t *g, uint32_t ctx, const uint32_t saved[2]);
/* Called before GameModeHandler: load the tiny standalone glyph at StartLevel, outside the renderer. */
void sa2v_lightdash_frame(void *state, void *memory);

extern volatile uint32_t sa2v_lightdash_count;   /* Light Dashes started by Triangle (diagnostics) */
extern void (*sa2v_lightdash_log)(const char *line);   /* first 50 performs logged; set by sa2v_mods_init */
#endif
