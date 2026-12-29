/* sa2v_hedgepanel.h: two gameplay fixes for rail grinding and homing bounce, reimplemented from our own
 * disassembly (sa2v_hedgepanel.c): Modern Grinding (no balance loss / hanging / falling off rails) and No Low Enemy
 * Bounces (the jump-hold timer restarts at a homing-attack bounce). Sonic, Shadow, Amy and Metal Sonic only. */
#ifndef SA2V_HEDGEPANEL_H
#define SA2V_HEDGEPANEL_H
#include <stdint.h>

/* options (Gameplay: modern_grind / no_low_bounce; the options code sets them, default 0 = vanilla) */
extern int sa2v_modern_grind, sa2v_no_low_bounce;

/* Modern Grinding decision, made after the game's grind function 0x725F30 ran one frame.
 * action: EntityData1 +0 (0x47 = grinding); cur: CharObj2Base +0x178 (current animation); next_entry / next_after:
 * CharObj2Base +0x176 (requested animation) before / after the call; action_held: Action_Held[pnum] (B/X held).
 * Returns the animation to request instead (the game then also gets its balance timer cleared), or -1 = leave it. */
int sa2v_hp_grind_next(int opt, int action, int cur, int next_entry, int next_after, int action_held);

/* the same on guest memory g: data1 / co2 / sco2 = the function's 1st / 3rd / 4th argument (sco2 = SonicCharObj2,
 * the same pointer as co2 at the only call, 0x718359). Writes co2 +0x176 and sco2 +0x360 when it decides. 1 = changed */
int sa2v_hp_grind_after(uint8_t *g, uint32_t data1, uint32_t co2, uint32_t sco2, uint16_t next_entry, int opt);

/* No Low Enemy Bounces: the bounce-velocity call (0x46C020 called from 0x71C564, return address 0x71C569) after a
 * homing-attack hit. ecx_pnum: ECX at the call (= co2->PlayerNum); tbl_co2: MainCharObj2[pnum]; ebp_co2: EBP at the
 * call (the caller's co2). 1 = reset the jump timer (co2 +0x12) to 0. */
int sa2v_hp_bounce_decide(int opt, uint32_t ret, uint32_t ecx_pnum, uint32_t tbl_co2, uint32_t ebp_co2);

/* the same on guest memory: reads MainCharObj2[ecx], writes co2 +0x12 = 0 when it decides. 1 = reset */
int sa2v_hp_bounce_apply(uint8_t *g, uint32_t ret, uint32_t ecx, uint32_t ebp, int opt);

extern volatile uint32_t sa2v_hp_grind_fixes, sa2v_hp_bounce_resets;   /* diagnostics */
extern void (*sa2v_hedgepanel_log)(const char *line);   /* first 20 of each logged when set (e.g. by sa2v_mods_init) */
#endif
