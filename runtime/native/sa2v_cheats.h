/* sa2v_cheats.h: Infinite Lives, Immortal Chao, and hidden Test Cheats (Unlock Everything / All Emblems). */
#ifndef SA2V_CHEATS_H
#define SA2V_CHEATS_H
#include <stdint.h>

#define SA2V_LIVES_ADDR   0x0174B024u
#define SA2V_LIVES_HELD   99
#define SA2V_LIFE_NUM_OBJ 0x0173B63Cu

void sa2v_cheats_frame_mem(uint8_t *g, uint32_t hi, int infinite_lives, int unlock_all, int emblems);
void sa2v_cheats_frame(void *memory);
int  sa2v_cheats_nosave(void);
int  sa2v_cheats_chao_immortal_mem(uint8_t *g, uint32_t hi, uint32_t task);
#endif
