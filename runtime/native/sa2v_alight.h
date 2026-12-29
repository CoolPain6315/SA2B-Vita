/* sa2v_alight.h: Ancient Light Colour (options alc_col_sonic / _shadow / _amy / _metal). */
#ifndef SA2V_ALIGHT_H
#define SA2V_ALIGHT_H
#include <stdint.h>
enum { SA2V_ALC_TEX_N = 2, SA2V_ALC_FIRST = 25, SA2V_ALC_COLOURS = 7 };   /* 0 = Original, 1..7 = custom colour pak */
extern void (*sa2v_alight_log)(const char *line);
int   sa2v_alight_colour(int char_id2);
void  sa2v_alight_frame(void *state, void *memory);
void  sa2v_alight_before_bank_reset(void *state, void *memory);
typedef void *sa2v_alight_fn(void *state, uint32_t pc, void *memory);
void *sa2v_alight_task(void *state, uint32_t pc, void *memory, sa2v_alight_fn *real);
#endif
