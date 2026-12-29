/* sa2v_nmtoggles.h: Bumper Rail Switching (option better_rail) + rail AABB fast-reject. */
#ifndef SA2V_NMTOGGLES_H
#define SA2V_NMTOGGLES_H
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef void *(*sa2v_nm_fn)(void *state, uint32_t pc, void *memory);

void sa2v_nmtoggles_init(void (*log)(const char *line));
void *sa2v_nm_719920(void *state, uint32_t pc, void *memory, sa2v_nm_fn inner);

float sa2v_nm_rail_delta(float len);
int sa2v_nm_rail_fix(const float sp0[3], int32_t rot0, int32_t rot1, float x1, float y1, int32_t *rot_new, float *y_new);
int32_t sa2v_nm_rail_jump_angle(int32_t rot, float px, float pz, float lastx, float lastz, float tx, float tz);

#ifdef __cplusplus
}
#endif
#endif
