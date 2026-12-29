/* sa2v_grindfix.h: Grind Input Fix (option grind_input_fix, Gameplay). Optional analog stick calibration curve fix
 * implemented natively (sa2v_grindfix.c): the game turns the stick
 * into a push strength ("stroke", 0..1) with a divisor that makes a ~quarter tilt already count as a full push, so rail
 * leaning / balance and slow walking are twitchy. With the fix the stroke ramps as magnitude^3 up to a full tilt. */
#ifndef SA2V_GRINDFIX_H
#define SA2V_GRINDFIX_H
#include <stdint.h>

extern int sa2v_grind_input_fix;   /* option; the options code sets it, default 0 = vanilla */

/* Vanilla stroke of GetPlayersInputData 0x441EF0 for stick x1/y1 (PeripheralData +0x1C/+0x1E, HD range about
 * -225..224): axial deadzone 14, then min(1, |v|^3 / 125000). Model only (the tests compare against it). */
float sa2v_gf_stroke_vanilla(int x1, int y1);

/* Fixed stroke: 0 where vanilla is dead (both axes within 14), else min(1, r^3) with the scaled radial magnitude
 * r = (|raw| - 14) / (224 - 14), so a full tilt in any direction is 1 and half tilt is about 0.1. */
float sa2v_gf_stroke(int x1, int y1);

/* After the original 0x441EF0 ran on guest memory g: rewrite players 0..1's stroke in input_data (0x1DEFAC4) and, when
 * input is enabled for that player, input_dataG (0x1DEFBA4), and redo AnalogThrust (0x1DEFDA0) from prev_gated (the
 * input_dataG strokes before the call). Angles untouched. Returns the number of players changed. */
int sa2v_gf_after(uint8_t *g, const float prev_gated[2], int opt);

extern volatile uint32_t sa2v_gf_calls;   /* diagnostics: wrapper calls with the option on */
#endif
