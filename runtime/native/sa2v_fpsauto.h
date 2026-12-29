/* sa2v_fpsauto.h: Frame Rate "Auto" (option frame_rate = 1): per-frame scene class -> frame pacing. See sa2v_fpsauto.c. */
#ifndef SA2V_FPSAUTO_H
#define SA2V_FPSAUTO_H
#include <stdint.h>

enum { SA2V_FPS_MENU = 0, SA2V_FPS_EVENT = 1, SA2V_FPS_MINI_EVENT = 2, SA2V_FPS_GAMEPLAY = 3, SA2V_FPS_CLASSES };

/* scene class from GameMode [0x174B040], GameState int16 [0x1934BE0] and the mini-event byte [0x174AFF9] */
int sa2v_fps_class(uint32_t game_mode, int game_state, int mini_event);

/* what one class runs with: display vblanks per presented frame (1 unlocked, 2 = 30 fps cap) and the frameskip mode
 * (-2 = the boot value from run.cfg, i.e. unchanged; 0 = off: 1 logic tick per drawn frame) */
typedef struct { int min_vblanks; int frameskip; int pace; } sa2v_fps_policy;   /* pace 1 = vblank-locked pacing (sa2v_pace.h) */
extern const sa2v_fps_policy sa2v_fps_auto_policy[SA2V_FPS_CLASSES];
#define SA2V_FPS_BOOT (-2)

/* Auto = locked 30 (2026-11-27): menu catch-up. sa2v_fpsauto_calls() = GameModeHandler calls the frame being started owes (1 outside Auto / outside the
 * MENU class; 2 normally in menus, 1..3 by the wall clock); sa2v_fpsauto_menu_ticks(now_us) is the clock rule (exported for the host test). */
int sa2v_fpsauto_calls(void);
int sa2v_fpsauto_in_menu(void);   /* the frame being started is a MENU-class frame under Auto */
extern int sa2v_force_frame_rate; /* run.cfg force_frame_rate= test key, -1 = off */
int sa2v_fpsauto_menu_ticks(uint64_t now_us);
extern uint32_t sa2v_fpsauto_menu_calls_hist[4];

/* once per presented frame, at the frame boundary (sa2v_mods_frame, before GameModeHandler 0x434160) */
void sa2v_fpsauto_frame(void *state, void *memory);
#endif
