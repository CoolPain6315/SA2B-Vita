/* sa2v_padscript.h: scripted pad input for hardware tests (run.cfg pad_script=<file>, off by default).
 *
 * Why (2026-11-08, menu walks 1-3): vitacompanion's `press` never reached our pad path (INPUT lines "real active 0 (buttons 0)" for whole
 * runs), so the Mac-side scripts could not drive the menus. This module ORs scripted buttons into the samples at the two places real
 * samples enter (runtime/platform/sa2v_pad_vita.c: the per-tick drain and the direct read), so the game sees them as real buttons.
 *
 * Script file (text, one command per line, '#' comments; times in ms, the clock starts at the first pad poll):
 *   wait <ms>                         pause the script
 *   wait_log <substring>              block until a log line contains the text (only lines logged after this command became current)
 *   press <BUTTON> [<ms>]             hold BUTTON for <ms> (default 150), then a short gap
 *   press_until <BUTTON> <every_ms> <timeout_ms> <substring>   tap BUTTON every <every_ms> until a log line contains the text (or the timeout)
 *   mark <text>                       just log it (a screenshot cue for the Mac side)
 *   stick <lx> <ly> <ms>              left stick at (lx, ly) (0..255, 128 = centre; ly 0 = up) for <ms>; does not block (combine with wait / press)
 * BUTTON: START SELECT UP DOWN LEFT RIGHT L R TRIANGLE CIRCLE CROSS SQUARE (also A/B = CROSS/CIRCLE as on the Xbox pad mapping).
 * Every executed command is logged as "PADSCRIPT <ms> <command>". */
#ifndef SA2V_PADSCRIPT_H
#define SA2V_PADSCRIPT_H
#include <stdint.h>

extern void (*sa2v_padscript_log)(const char *line);     /* set by the app (its logger) */
extern volatile int sa2v_padscript_gate;                 /* 1 while a wait_log / press_until gate is active: the logger then calls note_log */
int sa2v_padscript_load(const char *text);               /* parse (replaces the script); returns the number of commands, -1 = none */
void sa2v_padscript_note_log(const char *line);          /* every log line while sa2v_padscript_gate */
uint32_t sa2v_padscript_buttons(uint64_t now_ms);        /* SCE_CTRL_* bits held now; advances the script */
int sa2v_padscript_active(void);
int sa2v_padscript_stick(uint64_t now_ms, uint8_t *lx, uint8_t *ly);   /* 1 = a stick command overrides the left stick now */                         /* a script is loaded and not finished */
#endif
