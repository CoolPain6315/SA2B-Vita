/* sa2v_wincam.c: the stage-clear camera without its one-tick in-between shot (Jast 2026-12-21: "when you get the goal ring as Sonic and his results
 * cutscene plays there are 3 camera angles; the 2nd one only flashes briefly so it looks buggy and strange. I'd like it to only ever do angles 1 and 3").
 *
 * VERIFIED by disassembly (sonic2app.exe): the clear camera is camera mode 14 "MOTION" (mode table 0x8ABD38, entry 14 = 0x4EBF70), set by 0x4EBEC0 from the
 * clear code at 0x43EE53 with the speed [0x165DFD4] = 0.5 frame per tick. Sonic's camera motion is 0x173DAE8 (80 frames, POS | TARGET | ROLL | ANGLE):
 * two shots, the cut between key frame 25 and 26 (position (-1.4, 12.4, 22.2) -> (-26.3, 6.5, -9.4)). The motion is interpolated linearly, and at
 * 0.5 frame a tick the camera lands on frame 25.5 for one tick: halfway between the two shots = the "2nd angle" that flashes. Shadow's 0x173DAF4 has the
 * same cut at 35. The mode function 0x4EBF70 (cdecl, param block = 2nd stack arg) first adds the speed (+0x24) to the frame (+0x14), then evaluates
 * the motion (+0x2C). Here, before it runs: when this tick's frame would land strictly between the two cut keys, the frame is moved so that it lands
 * on the cut's second key. No other camera motion is touched. run.cfg win_cam_cut=0 restores the original. */
#include <stdint.h>
#include <string.h>
#include "sa2v_guestcall.h"

int sa2v_win_cam_cut = 1;

static const struct { uint32_t motion; float cut; } wc_cuts[] = {
    { 0x0173DAE8u, 26.0f },   /* Sonic (and the other users of case 0) */
    { 0x0173DAF4u, 35.0f },   /* Shadow */
};

void *__real_sub_4ebf70(void *state, uint32_t pc, void *memory);
void *__wrap_sub_4ebf70(void *state, uint32_t pc, void *memory) {
    if (sa2v_win_cam_cut) {
        uint8_t *g = (uint8_t *)memory;
        const uint32_t esp = gc_rd32((const uint8_t *)state + GC_ESP);
        const uint32_t prm = gc_rd32(g + esp + 8u);
        if (prm) {
            const uint32_t mot = gc_rd32(g + prm + 0x2Cu);
            for (unsigned i = 0; i < sizeof wc_cuts / sizeof wc_cuts[0]; i++) {
                if (mot != wc_cuts[i].motion) continue;
                float f, sp; memcpy(&f, g + prm + 0x14u, 4); memcpy(&sp, g + prm + 0x24u, 4);
                const float next = f + sp, c = wc_cuts[i].cut;
                if (sp > 0.0f && next > c - 1.0f && next < c) { const float nf = c - sp; memcpy(g + prm + 0x14u, &nf, 4); }
                break;
            }
        }
    }
    return __real_sub_4ebf70(state, pc, memory);
}
