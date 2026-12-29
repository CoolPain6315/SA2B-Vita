/* sa2v_cwentry.h: the main menu's CHAO WORLD row (Jast 2026-11-04). Pure state machine, no game calls.
 *
 * The Chao World character picker (sa2v_charsel.c cs_menu_open_chao_world) lives inside the stage select: it draws with the
 * stage select's StageMap textures and StageSelectFlags, which the main menu does not have. So pressing CHAO WORLD walks the
 * game's own menus for the player with injected button presses (InputDown, the way the boot_menu test aid does):
 *     main menu: cursor to 1P PLAY, A  ->  1P list: RIGHT / LEFT to Stage Select, A  ->  stage select: cursor to the Chao
 *     World tile, A (sa2v_charsel.c opens the picker, with its locks and refusals)  ->  the picker's own confirm starts the
 *     garden as the chosen character (the same flow as the stage select's Chao World row).
 * Cancel in the picker comes back to the stage list; with the entry active that list immediately presses B once more, so the
 * player lands on the main menu again. Anything unexpected (another screen, a stage start, a timeout) ends the entry.
 * HYPOTHESIS until a Vita run: the injected InputDown bits are seen by the handlers (they are for the bst_menu_step route,
 * which drives the same screens through the pad filter instead). */
#ifndef SA2V_CWENTRY_H
#define SA2V_CWENTRY_H
#include <stdint.h>

#define SA2V_CWE_OK    0x0Cu    /* InputDown A / START (MAINMENU_INPUT_OK) */
#define SA2V_CWE_BACK  0x02u    /* B (stage select: & 2 goes back) */
#define SA2V_CWE_LEFT  0x40u    /* InputDown LEFT / RIGHT (SA2V_IN_LEFT / _RIGHT of sa2v_menu.h) */
#define SA2V_CWE_RIGHT 0x80u
#define SA2V_CWE_PERIOD 12u     /* one press every this many frames (press = one frame, the rest released) */
#define SA2V_CWE_TIMEOUT (60u * 20u)   /* frames before the entry gives up */
#define SA2V_CWE_LIST_STAGE_SELECT 1   /* the 1P list item byte: Story 0, Stage Select 1 */

enum { SA2V_CWE_IDLE = 0, SA2V_CWE_MAIN, SA2V_CWE_LIST, SA2V_CWE_STAGE, SA2V_CWE_PICKER };
enum { SA2V_CWE_SCR_MAIN = 0,      /* CurrentMenu 1, submenu 2: cur = the cursor row */
       SA2V_CWE_SCR_LIST,          /* CurrentMenu 1, submenu 4: cur = the 1P list item */
       SA2V_CWE_SCR_STAGE,         /* CurrentMenu 3, submenu 2 (stage list): cur = the stage cursor */
       SA2V_CWE_SCR_PICKER,        /* CurrentMenu 3, submenu 3 with our Chao World picker open */
       SA2V_CWE_SCR_OTHER };       /* any other screen / transition frame */

typedef struct { uint32_t input; int set_cursor; } sa2v_cwe_step_t;   /* bits to inject (0 = none); set_cursor >= 0: write it to the screen's cursor byte */

void sa2v_cwentry_begin(void);          /* the player confirmed CHAO WORLD on the main menu */
int  sa2v_cwentry_state(void);          /* SA2V_CWE_* (IDLE = not running) */
void sa2v_cwentry_cancel(void);
/* one call per frame from the handler of the screen the game is on. stage_target = index of the Chao World tile in
 * StageSelectLevels (-1 if not found: the entry ends). */
sa2v_cwe_step_t sa2v_cwentry_step(int screen, int cur, int stage_target);

/* ---- DIRECT PATH (Jast 2026-11-04 hand test: "it runs a script"): the main menu draws the Chao World character picker
 * itself (sa2v_charsel.c sa2v_charsel_cw_main_*, the same sa2v_menu panel, items and locks as the stage select's) and a
 * confirmed pick starts the garden at once, without walking the menus. The injected-input walk above stays as a fallback
 * behind run.cfg cw_direct=0 (sa2v_cwentry_direct). */
extern int sa2v_cwentry_direct;                 /* 1 = own picker (default); 0 = the injected-input walk */

/* the picker's items, in panel order: six stock on-foot characters (Sonic, Tails, Knuckles, Shadow, Eggman, Rouge) then the
 * four on-foot alternates (Amy, Metal Sonic, Tikal, Chaos). pick = base character | SA2V_CS_ALT for an alternate. */
#define SA2V_CWE_PICK_ALT 0x40                  /* = SA2V_CS_ALT (sa2v_charsel.h) */
#define SA2V_CWE_NPICKS 10
/* Panel depth on the main menu (larger z = in front, as in the stage select where the cursor is +10 over the items). The first
 * hand test (z -95, the stage select's) drew the picker BEHIND the main menu's rows; the row draw 0x6687A0 takes its z from the
 * position table, and its code uses -9.0 / -5.0 (0x12D4984 / 0xC773AC, VERIFIED) as the nearest values, so the panel
 * sits well above -95 and the rows and plates are not drawn while it is open (sa2v_mainmenu.c). HYPOTHESIS until a Vita look. */
#define SA2V_CWE_MAIN_Z (-40.0f)
extern const uint8_t sa2v_cwe_picks[SA2V_CWE_NPICKS];

/* picker result -> what the main menu does: stay, close (B: back to the main menu), start the garden */
enum { SA2V_CWE_ACT_NONE = 0, SA2V_CWE_ACT_CLOSE, SA2V_CWE_ACT_START };
int sa2v_cwe_action(int menu_result);           /* menu_result = SA2V_MENU_* (sa2v_menu.h) */

/* The start request, i.e. the stores the game itself performs to begin Chao World as one character: those of the stage select's
 * Chao World tile (0x678250 + 0x672AA3), with [0x174B017] = 0 (NOT 1: that is the Chao race entry; attempt 1 of 553af6e0 raced).
 * VERIFIED by disassembly of the Steam exe (see sa2v_cwentry.c). Returns the number of writes in out[]. */
#define SA2V_CWE_PLAN_MAX 16
typedef struct { uint32_t addr; uint32_t value; uint8_t size; } sa2v_cwe_write_t;   /* size 1, 2 or 4 */
int sa2v_cwe_start_plan(int pick, uint32_t level_now, uint32_t net_flag, sa2v_cwe_write_t out[SA2V_CWE_PLAN_MAX]);
int sa2v_cwe_base_char(int pick);               /* CurrentCharacter value of a pick (0..5); -1 = not offered */

#endif
