/* sa2v_carryrow.h: in-stage collected-item row guard (sa2v_carryrow.c). */
#pragma once
#include <stddef.h>
#include <stdint.h>

#define SA2V_CARRYROW_BLOCK0       0x01946EC8u   /* hero-side carry block; dark side = + 0xB4 */
#define SA2V_CARRYROW_STRIDE       0xB4u
#define SA2V_CARRYROW_STUCK_FRAMES 180u

typedef struct { unsigned stuck_frames, repairs; int repair_logged, stuck_logged; } sa2v_carryrow_track;

extern int sa2v_carry_row;   /* run.cfg carry_row= (1 default: repair; 0: diagnostic only) */
int  sa2v_carryrow_bad_float(float f);
/* one block k (0 / 1): 1 = repaired, 2 = stuck logged, 0 = nothing; msg gets at most one line (or "") */
int  sa2v_carryrow_check(uint8_t *g, int k, int repair, sa2v_carryrow_track *t, char *msg, size_t cap);
void sa2v_carryrow_frame(void *memory, int in_stage);
void sa2v_carryrow_set_log(void (*log)(const char *));
