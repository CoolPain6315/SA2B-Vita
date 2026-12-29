/* sa2v_somersault.h: Somersault Colour (options som_col_sonic / _shadow / _amy / _metal). */
#ifndef SA2V_SOMERSAULT_H
#define SA2V_SOMERSAULT_H
#include <stdint.h>
enum { SA2V_SOM_FIRE = 0, SA2V_SOM_FLAME = 8, SA2V_SOM_RING = 9, SA2V_SOM_TEX_N = 10, SA2V_SOM_COLOURS = 6 };   /* 0 = Original, 1..6 = custom colour pak */
extern void (*sa2v_somersault_log)(const char *line);
int      sa2v_somersault_colour(int char_id2);
int      sa2v_somersault_texid(const uint8_t *g, uint32_t obj);
void     sa2v_somersault_frame(void *state, void *memory);
void     sa2v_somersault_before_bank_reset(void *state, void *memory);
uint32_t sa2v_somersault_ring_list(void *state, uint8_t *g, uint32_t co2, uint32_t cur);
#endif
