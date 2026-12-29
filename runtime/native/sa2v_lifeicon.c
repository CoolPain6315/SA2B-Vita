/* sa2v_lifeicon.c: guard of the stage HUD life icon 0x44E4C0 (Vita: inner stage of the sub_44e4c0 wrap in sa2v_lifeicon_game.c). Calls the original unless the icon's texture
 * entries are not valid (see sa2v_lifeicon.h: Egg Golem data abort, PT3 v1.03); then the draw is skipped exactly as the function's own
 * early exit (icon byte -1: pop, ret; no other state touched) and one line per stage is logged. Valid states never change. */
#include <stdint.h>
#include <stdio.h>
#include "sa2v_guestcall.h"
#include "sa2v_lifeicon.h"

extern void (*sa2v_d3d9_diag_log)(const char *) __attribute__((weak));
void *__real_sub_44e4c0(void *state, uint32_t pc, void *memory);
unsigned sa2v_lifeicon_skips;

/* called by the Dark Chao Walker remap wrapper (sa2v_lifeicon_game.c, which owns --wrap=sub_44e4c0) after its CharID2 view change */
void *sa2v_lifeicon_guard_call(void *state, uint32_t pc, void *memory) {
    const uint8_t *g = (const uint8_t *)memory;
    int icon = 0;
    const int why = sa2v_lifeicon_check(g, &icon);
    if (__builtin_expect(!why, 1)) return __real_sub_44e4c0(state, pc, memory);
    static uint32_t last_key = 0xFFFFFFFFu; static unsigned logged;
    const uint32_t key = (uint32_t)(gc_rd16(g + 0x01934B70u)) << 8 | (gc_rd32(g + 0x01934B80u) & 0xFFu);   /* CurrentLevel / CurrentCharacter: once per stage */
    sa2v_lifeicon_skips++;
    if (key != last_key && logged < 32u) {
        last_key = key; logged++;
        if (&sa2v_d3d9_diag_log && sa2v_d3d9_diag_log) {
            char b[200];
            snprintf(b, sizeof b, "LIFEICON skip level %u char %u icon %d reason %d GameState %u obj %08x (draw skipped, %u so far)", (unsigned)gc_rd16(g + 0x01934B70u),
                     (unsigned)gc_rd32(g + 0x01934B80u), icon, why, (unsigned)gc_rd16(g + 0x01934BE0u), gc_rd32(g + SA2V_LI_OBJ), sa2v_lifeicon_skips);
            sa2v_d3d9_diag_log(b);
        }
    }
    uint8_t *s = (uint8_t *)state;
    gc_wr32(s + GC_EDX, 0xFFFFFFFFu);                /* the early exit leaves EDX = -1 (or edx, -1) and EAX = the counter object */
    return gc_return(state, memory, sa2v_li_rd(g, SA2V_LI_OBJ));
}
