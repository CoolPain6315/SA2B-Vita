/* HOST harness only (tools/profile/build_mods_ss.sh): the Vita's private texture slots (sa2v_texslot.c, ld --wrap=sub_42fad0) on the
 * Mac. The lifted 0x42FAD0 is linked renamed tsl_42fad0 (build_mods_ss.sh WRAPS "tsl:42fad0"); the game's calls of sub_42fad0 reach the
 * Vita wrapper through here, so the host keeps the same slot ownership as the Vita (every texture list owns its slots) and the
 * Vita-only body-texture preload (sa2v_skins_prefetch, needs sa2v_texslot_private) runs on the host too. SA2V_TEX_PRIVATE=0 = the
 * game's own global-index reuse (the host behaviour before 2026-11-14). Not part of the Vita build. */
#if !defined(__arm__)
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include "sa2v_texslot.h"
void *tsl_42fad0(void *state, uint32_t pc, void *memory);
void *__wrap_sub_42fad0(void *state, uint32_t pc, void *memory);
void *__real_sub_42fad0(void *state, uint32_t pc, void *memory) { return tsl_42fad0(state, pc, memory); }
void *sub_42fad0(void *state, uint32_t pc, void *memory) {
    static int init, trace;
    if (!init) { init = 1; if (getenv("SA2V_TEX_PRIVATE")) sa2v_texslot_private = atoi(getenv("SA2V_TEX_PRIVATE")); trace = getenv("SA2V_TEXSLOT_TRACE") != NULL; }
    const unsigned before = sa2v_texslot_hits_private + sa2v_texslot_hits_stock;
    void *r = __wrap_sub_42fad0(state, pc, memory);
    if (trace && sa2v_texslot_hits_private + sa2v_texslot_hits_stock != before)
        fprintf(stderr, "TEXSLOT host: global index hit (private %u, stock %u)\n", sa2v_texslot_hits_private, sa2v_texslot_hits_stock);
    return r;
}
#endif
