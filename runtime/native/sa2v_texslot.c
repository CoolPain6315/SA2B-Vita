/* Private texture slots. The game's texture table ([0x2670590], 0x800 slots of 0x18 bytes, each -> a 0x28-byte record: +0 global index,
 * +0x20 D3D texture, +0x24 references) has a global index lookup, 0x42FAD0 (EDI = index; EAX = slot or -1), used by the PAK loader
 * (0x4304B1) and the GVM loader (0x430A62). On a hit neither loader shares the texture as the name suggests: both DESTROY the slot's
 * D3D texture and put the new one in the SAME slot, and the PAK path resets the references to 1 (VERIFIED by disassembly). So two texture
 * lists with one global index end up on one slot: the second load replaces the first list's picture, the first free destroys it for
 * both and frees the slot, the other list then shows whatever takes the slot next, and its own free destroys that texture too.
 * The stock game survives because lists sharing an index hold the same picture and die together at the bank reset 0x42F990. Mods do not:
 * stock SONICTEX and SSONICTEX share 4 indexes, every costume sonictex.pak keeps them with other pictures, and a live swap loads the new
 * body while the Super list is still resident (hand test 8: Sonic's textures broke on a costume change, and repaired on another).
 * Here a hit is reported as a miss, so every list owns its slots and frees only them. Cost: a texture two lists share is held twice while
 * both are alive; a list loaded again without a free leaks its old slots until the next bank reset, so the stock behaviour comes
 * back when the table is close to full. run.cfg tex_private=0 restores the game's lookup. */
#include <stdint.h>
#include <stdio.h>
#include "sa2v_guestcall.h"
#include "sa2v_texslot.h"

#define TS_LIVE      0x025F0260u   /* live slots ([0x25F0260], see 0x42FDE4 / 0x77FA80) */
#define TS_CAPACITY  0x800u        /* 0x42FA60 */
#define TS_RESERVE   128u

int sa2v_texslot_private = 1;
unsigned sa2v_texslot_hits_private, sa2v_texslot_hits_stock;
extern void (*sa2v_d3d9_diag_log)(const char *) __attribute__((weak));

int sa2v_texslot_keep_hit(int enabled, uint32_t live) { return !enabled || live + TS_RESERVE >= TS_CAPACITY; }

void *__real_sub_42fad0(void *state, uint32_t pc, void *memory);
void *__wrap_sub_42fad0(void *state, uint32_t pc, void *memory) {
    void *result = __real_sub_42fad0(state, pc, memory);
    const uint32_t slot = gc_rd32((uint8_t *)state + GC_EAX);
    if (slot == 0xFFFFFFFFu) return result;
    const uint32_t live = gc_rd32((uint8_t *)memory + TS_LIVE);
    const int keep = sa2v_texslot_keep_hit(sa2v_texslot_private, live);
    if (keep) ++sa2v_texslot_hits_stock; else { ++sa2v_texslot_hits_private; gc_wr32((uint8_t *)state + GC_EAX, 0xFFFFFFFFu); }
    if (&sa2v_d3d9_diag_log && sa2v_d3d9_diag_log) {
        const unsigned n = sa2v_texslot_hits_private + sa2v_texslot_hits_stock;
        if (n <= 24u || !(n % 256u)) {
            char line[120];
            snprintf(line, sizeof line, "TEXSLOT global index %08x already in slot %u (%u live): %s (private %u, stock %u)",
                     gc_rd32((uint8_t *)state + GC_EDI), slot, live, keep ? "stock reuse" : "private slot", sa2v_texslot_hits_private, sa2v_texslot_hits_stock);
            sa2v_d3d9_diag_log(line);
        }
    }
    return result;
}
