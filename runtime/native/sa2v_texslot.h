/* Private texture slots: see sa2v_texslot.c */
#ifndef SA2V_TEXSLOT_H
#define SA2V_TEXSLOT_H
#include <stdint.h>
extern int sa2v_texslot_private;                       /* run.cfg tex_private (default 1) */
extern unsigned sa2v_texslot_hits_private, sa2v_texslot_hits_stock;
int sa2v_texslot_keep_hit(int enabled, uint32_t live);  /* 1: leave the game's reuse of the slot alone */
#endif
