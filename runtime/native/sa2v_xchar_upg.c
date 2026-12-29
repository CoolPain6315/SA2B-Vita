/* sa2v_xchar_upg.c: Optional physics tweaks (Chao Walker Mech Speed & Metal Sonic Reduced Slide).
 * Hook: --wrap=sub_4599c0 (character loader physics/upgrade init). */
#include <stdint.h>
#include <string.h>
#include "sa2v_xchar_upg.h"

#define XU_MAIN_CO2      0x01DE9600u
#define XU_PHYSICS_ARRAY 0x017391E8u
#define XU_PHYSICS_SIZE  0x84u

int sa2v_xchar_phys_apply(uint8_t *g, uint32_t pnum, int mech_walker, int metal_less_slide) {
    if ((!mech_walker && !metal_less_slide) || pnum > 1u) return 0;
    uint32_t co2 = 0;
    memcpy(&co2, g + XU_MAIN_CO2 + 4u * pnum, 4);
    if (!co2) return 0;
    const int cid2 = (int8_t)g[co2 + 3u];
    if (mech_walker && (cid2 == 6 || cid2 == 7 || cid2 == 14)) {
        static const uint32_t offs[4] = { 0x10u, 0x3Cu, 0x40u, 0x60u };
        const uint32_t cw = XU_PHYSICS_ARRAY + 13u * XU_PHYSICS_SIZE;
        for (int i = 0; i < 4; i++) memcpy(g + co2 + 0xC0u + offs[i], g + cw + offs[i], 4);
        return 1;
    }
    if (metal_less_slide && cid2 == 12) {
        static const float decel[3] = { -0.035f, -0.10f, -0.10f };
        for (int i = 0; i < 3; i++) memcpy(g + co2 + 0x104u + 4u * (uint32_t)i, &decel[i], 4);
        return 1;
    }
    return 0;
}

#if !defined(SA2V_XCHAR_UPG_TEST)
#include "sa2v_guestcall.h"
#include "sa2v_options.h"

void *__real_sub_4599c0(void *state, uint32_t pc, void *memory);
void *__wrap_sub_4599c0(void *state, uint32_t pc, void *memory) {
    const int do_mech = sa2v_opt.mech_walker_physics != 0;
    const int do_metal = sa2v_opt.metal_less_slide != 0;
    if (!do_mech && !do_metal) return __real_sub_4599c0(state, pc, memory);
    const uint32_t pnum = gc_rd32((uint8_t *)state + GC_ECX);
    void *r = __real_sub_4599c0(state, pc, memory);
    sa2v_xchar_phys_apply((uint8_t *)memory, pnum, do_mech, do_metal);
    return r;
}
#endif
