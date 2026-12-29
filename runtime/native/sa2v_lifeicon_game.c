/* sa2v_lifeicon_game.c: Dark Chao Walker life icon in a 1P stage (skin sweep 2026-11-16).
 *
 * VERIFIED by disassembly (Steam sonic2app.exe) and host fault (tools/skins/sweep_card.py, Iron Gate / level 21 with boot_char=darkchaowalker,
 * with AND without a costume): the 1P life-icon display 0x44E4C0 reads CharID2 = MainCharObj2[0] +3 into ESI, takes LifeIconTexs[ESI]
 * (0x173B3D8) and for ESI 3 / 7 / 14 (Eggman, Mech Eggman, Dark Chao Walker; 0x44E62E..0x44E63B) draws a TWO-texture icon (textures[1] at
 * 0x44E6B8). Dark Chao Walker's static texlist 0x171A708 has ONE texture, so textures[1] is the next static texlist: its texaddr is a
 * file-name pointer and [texaddr + 0xC] reads the bytes "zank" (HOST FAULT guest 0x6b6e617a in sub_44e4c0). The stock game never runs this
 * (Dark Chao Walker is 2P only). The PC Character Select mods (SA2CharSel / Character Select PLUS Base.cpp: "Dark Chao Walker Life Icon
 * Patch", WriteData 0x44E63B two-byte NOP) remove the `je` for 14, so Dark Chao Walker takes the one-texture path like the other characters.
 *
 * A byte patch has no effect on translated code, so this wrapper gives the function the same view: while Dark Chao Walker is player 0,
 * CharID2 is shown as 2 (a value with no special case in 0x44E4C0: ESI is compared only with 0, 1, 3, 7, 14) and LifeIconTexs[2] holds
 * Dark Chao Walker's texlist for the duration of the call; both are restored at once. Every other character runs the function unchanged.
 *
 * Vita: -Wl,--wrap=sub_44e4c0 (poc/sa2v-vita/CMakeLists.txt); host harness (tools/profile/build_mods_ss.sh) links the translated body
 * renamed lic_44e4c0. */
#include <stdint.h>
#include <string.h>

#if defined(__arm__)
void *sa2v_lifeicon_guard_call(void *state, uint32_t pc, void *memory);   /* sa2v_lifeicon.c: texture-entry validation, then __real_sub_44e4c0 */
#define LIC_REAL sa2v_lifeicon_guard_call
#define LIC_WRAP __wrap_sub_44e4c0
#else
void *lic_44e4c0(void *state, uint32_t pc, void *memory);
#define LIC_REAL lic_44e4c0
#define LIC_WRAP sub_44e4c0
#endif

#define LIC_MAIN_CO2   0x01DE9600u   /* MainCharObj2[0] (read at 0x44E4C0) */
#define LIC_LIFE_ICONS 0x0173B3D8u   /* NJS_TEXLIST *LifeIconTexs[17] by CharID2 */
#define LIC_DCW        14            /* CharID2 of Dark Chao Walker */
#define LIC_STAND_IN   2             /* CharID2 with no special case in 0x44E4C0 */

unsigned sa2v_lifeicon_dcw_calls;   /* host test evidence: calls that took the one-texture path */

#if !defined(__arm__)
#include <stdio.h>
#include <stdlib.h>
#include "sa2v_lifeicon.h"
/* HOST-ONLY probe (SA2V_LIC_TRACE=N: one line every N calls, PT5 "Sonic's life icon invisible"): the icon index the function will use, the list,
 * its first texture's table record (global index, texture) and the guard's verdict. Never built for the Vita. */
static void lic_trace(const uint8_t *g) {
    static int every = -1; static unsigned calls;
    if (every < 0) every = getenv("SA2V_LIC_TRACE") ? atoi(getenv("SA2V_LIC_TRACE")) : 0;
    if (every <= 0 || calls++ % (unsigned)every) return;
    int icon = -9; const int why = sa2v_lifeicon_check(g, &icon);
    const uint32_t obj = sa2v_li_rd(g, SA2V_LI_OBJ);
    const uint32_t tl = icon >= 0 && icon < 17 ? sa2v_li_rd(g, SA2V_LI_ICONS + 4u * (uint32_t)icon) : 0;
    const uint32_t tx = tl ? sa2v_li_rd(g, tl) : 0, n = tl ? sa2v_li_rd(g, tl + 4u) : 0, ent = tx ? sa2v_li_rd(g, tx + 8u) : 0;
    const uint32_t rec = ent ? sa2v_li_rd(g, ent + 0xCu) : 0;
    fprintf(stderr, "LICTRACE call %u frame %u level %u icon %d flag174B00B %u obj %08x list %08x n %u entry %08x rec %08x gbix %08x tex %08x refs %u check %d | LifeIconTexs[0] %08x [10] %08x\n",
            calls, sa2v_li_rd(g, 0x0174B03Cu), (unsigned)(sa2v_li_rd(g, 0x01934B70u) & 0xFFFFu), icon, g[SA2V_LI_FLAG], obj, tl, n, ent, rec,
            rec ? sa2v_li_rd(g, rec) : 0, rec ? sa2v_li_rd(g, rec + 0x20u) : 0, rec ? sa2v_li_rd(g, rec + 0x24u) : 0, why,
            sa2v_li_rd(g, SA2V_LI_ICONS), sa2v_li_rd(g, SA2V_LI_ICONS + 40u));
}
#else
#define lic_trace(g) ((void)0)
#endif

void *LIC_WRAP(void *state, uint32_t pc, void *memory) {
    uint8_t *g = (uint8_t *)memory;
    lic_trace(g);
    uint32_t co2; memcpy(&co2, g + LIC_MAIN_CO2, 4);
    if (!co2 || co2 >= 0x10000000u || (int8_t)g[co2 + 3] != LIC_DCW) return LIC_REAL(state, pc, memory);
    uint32_t mine, other;
    memcpy(&mine, g + LIC_LIFE_ICONS + 4u * LIC_DCW, 4);
    memcpy(&other, g + LIC_LIFE_ICONS + 4u * LIC_STAND_IN, 4);
    g[co2 + 3] = LIC_STAND_IN;
    memcpy(g + LIC_LIFE_ICONS + 4u * LIC_STAND_IN, &mine, 4);
    void *r = LIC_REAL(state, pc, memory);
    memcpy(g + LIC_LIFE_ICONS + 4u * LIC_STAND_IN, &other, 4);
    g[co2 + 3] = LIC_DCW;
    sa2v_lifeicon_dcw_calls++;
    return r;
}

#if defined(__arm__)
#include "sa2v_guestcall.h"

/* 1-UP item box icons (3D ground boxes sub_6df030 + 2D collected HUD popup sub_6df1a0):
 * show extra characters' own life icon when CharID2 >= 8. */
static int lic_1up_swap_begin(uint8_t *g, uint32_t ecx, uint32_t *slot_addr, uint32_t *saved_tex) {
    if (ecx != 10u) return 0;
    uint32_t cam; memcpy(&cam, g + 0x01DD92A0u, 4);
    if (cam > 1u) return 0;
    uint32_t p; memcpy(&p, g + LIC_MAIN_CO2 + 4u * cam, 4);
    if (!p || p >= 0x10000000u) return 0;
    const int ch = (int)(int8_t)g[p + 1u];
    const uint8_t cid2 = g[p + 3u];
    if (ch < 0 || ch > 7 || cid2 >= 17u || cid2 < 8u) return 0;
    uint32_t ltl; memcpy(&ltl, g + LIC_LIFE_ICONS + 4u * (uint32_t)cid2, 4);
    if (!ltl || ltl >= 0x10000000u) return 0;
    uint32_t larr; memcpy(&larr, g + ltl, 4);
    if (!larr || larr >= 0x10000000u) return 0;
    uint32_t ltex; memcpy(&ltex, g + larr + 8u, 4);
    if (!ltex || ltex >= 0x10000000u) return 0;
    uint32_t lsurf; memcpy(&lsurf, g + ltex + 0x0Cu, 4);
    if (!lsurf || lsurf >= 0x10000000u) return 0;
    uint32_t obj_arr; memcpy(&obj_arr, g + 0x00B15EB4u, 4);
    if (!obj_arr || obj_arr >= 0x10000000u) return 0;
    const uint32_t sa = obj_arr + (uint32_t)(ch + 10) * 12u + 8u;
    uint32_t prev; memcpy(&prev, g + sa, 4);
    memcpy(g + sa, &ltex, 4);
    *slot_addr = sa; *saved_tex = prev;
    return 1;
}

void *__real_sub_6df030(void *state, uint32_t pc, void *memory);
void *__wrap_sub_6df030(void *state, uint32_t pc, void *memory) {
    uint8_t *g = (uint8_t *)memory;
    uint32_t sa = 0, prev = 0;
    const int sw = lic_1up_swap_begin(g, gc_rd32((const uint8_t *)state + GC_ECX), &sa, &prev);
    void *r = __real_sub_6df030(state, pc, memory);
    if (sw) memcpy(g + sa, &prev, 4);
    return r;
}

void *__real_sub_6df1a0(void *state, uint32_t pc, void *memory);
void *__wrap_sub_6df1a0(void *state, uint32_t pc, void *memory) {
    uint8_t *g = (uint8_t *)memory;
    uint32_t sa = 0, prev = 0;
    const int sw = lic_1up_swap_begin(g, gc_rd32((const uint8_t *)state + GC_ECX), &sa, &prev);
    void *r = __real_sub_6df1a0(state, pc, memory);
    if (sw) memcpy(g + sa, &prev, 4);
    return r;
}
#endif
