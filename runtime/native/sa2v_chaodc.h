/* sa2v_chaodc.h: the Chao display pose memo (sa2v_chaodcache.c) can be filled by the pose walker (sa2v_chaowalk.c) as well as by the wrapped 0x56EF80. */
#ifndef SA2V_CHAODC_H
#define SA2V_CHAODC_H
#include <stdint.h>
#define DC_NOPS 6
#define DC_MAXK 24
typedef struct { uint8_t id, pad[3]; uint32_t a[3]; uint32_t blk[12]; } dc_op;   /* id 1 = translate(a[0..2] float bits), 2 = rotX(a[0]), 3 = rotY, 4 = rotZ (BAMS int), 5 = scale block blk[12] */
int sa2v_chaodc_want_record(const uint8_t *g);   /* chao_dcache on and this tick is the last of the drawn frame */
void sa2v_chaodc_record(uint32_t node, const uint32_t *key, unsigned nk, const dc_op *ops, unsigned nops, uint32_t cur_before, uint32_t b4_before);
#endif
