/* sa2v_lifeicon.h: guard of the stage HUD life-counter icon 0x44E4C0 (pure check, host unit test runtime/tests/test_lifeicon.c).
 *
 * Tester crash (PT3 v1.03, evidence elf-pt3mk): data abort in the lifted sub_44e4c0 (called 0x43CE20 -> 0x44E9C0 -> 0x44E080 -> 0x44E4C0) at
 * Egg Golem (CurrentLevel 67, character 7, GameState 7, MainCharObj1[0] = 0). VERIFIED by disassembly of the Steam exe: esi = signed byte
 * [[0x1DE9600] + 3] (-1: the function returns at once; [0x174B00B] != 0: esi = 10); tl = LifeIconTexs[esi] = [0x173B3D8 + 4 * esi]
 * (an NJS_TEXLIST *); the draw stores tl in [[0x2670544] + 0x20]; for esi 3 / 7 / 14 (Eggman's two-part icon, 0x44E676) it reads
 * textures = [tl], entry0 = [textures + 8], rec0 = [entry0 + 0xC], [rec0] (global index) and later entry1 = [textures + 0x14],
 * rec1 = [entry1 + 0xC], [rec1]; every other character goes through 0x42ED30 / 0x77F6B0 with texture 0 (the same entry0). Texture-table
 * entries are NJS_TEXNAME.texaddr values = 0x18-byte slots of the table at [0x2670590] (0x800 slots, 0x42FA60; record = [slot + 0xC],
 * 0x28 bytes: +0 global index, +0x20 texture, +0x24 references). In the crash the list pointed at memory that is not a table slot
 * (tx = 0x6B6E617A, ASCII "zank"). The check accepts exactly the states the game itself draws from; anything else = skip the draw.
 *
 * The icon list is not loaded yet (or already freed) around a stage's LoadFinished: [tl] is then stale. sa2v_lifeicon_check returns 0
 * when the draw is safe, else a reason code (1 = no counter object, 2 = list pointer, 3 = textures pointer, 4 = texture count,
 * 5 = entry outside the texture table, 6 = record pointer, 7 = no texture in the record). */
#ifndef SA2V_LIFEICON_H
#define SA2V_LIFEICON_H
#include <stdint.h>
#include <string.h>

#define SA2V_LI_OBJ        0x01DE9600u   /* pointer to the counter object (+3: icon byte) */
#define SA2V_LI_FLAG       0x0174B00Bu   /* byte: icon 10 */
#define SA2V_LI_ICONS      0x0173B3D8u   /* LifeIconTexs[] */
#define SA2V_LI_TABLE      0x02670590u   /* pointer to the texture table */
#define SA2V_LI_SLOT       0x18u
#define SA2V_LI_SLOTS      0x800u

static inline uint32_t sa2v_li_rd(const uint8_t *g, uint32_t va) { uint32_t v; memcpy(&v, g + va, 4); return v; }
static inline int sa2v_li_valid(uint32_t p, uint32_t n) { return p >= 0x400000u && p <= 0x0A000000u - n; }

/* needed = 2 for the two-part icons (3, 7, 14), else 1. Returns 0 = safe (also when the game would return at once: icon byte -1) */
static inline int sa2v_lifeicon_check(const uint8_t *g, int *icon_out) {
    const uint32_t obj = sa2v_li_rd(g, SA2V_LI_OBJ);
    if (!sa2v_li_valid(obj, 4)) return 1;
    int esi = (int8_t)g[obj + 3];
    if (esi == -1) { if (icon_out) *icon_out = esi; return 0; }
    if (g[SA2V_LI_FLAG]) esi = 10;
    if (icon_out) *icon_out = esi;
    if (esi < 0 || esi > 63) return 2;    /* LifeIconTexs has a handful of entries; the byte is a character / icon index */
    const uint32_t tl = sa2v_li_rd(g, SA2V_LI_ICONS + 4u * (uint32_t)esi);
    if (!sa2v_li_valid(tl, 8)) return 2;
    const uint32_t textures = sa2v_li_rd(g, tl), n = sa2v_li_rd(g, tl + 4u);
    const uint32_t need = (esi == 3 || esi == 7 || esi == 14) ? 2u : 1u;
    if (!sa2v_li_valid(textures, 12u * need)) return 3;
    if (n < need || n > SA2V_LI_SLOTS) return 4;
    const uint32_t table = sa2v_li_rd(g, SA2V_LI_TABLE);
    if (!sa2v_li_valid(table, SA2V_LI_SLOT * SA2V_LI_SLOTS)) return 5;
    for (uint32_t i = 0; i < need; i++) {
        const uint32_t entry = sa2v_li_rd(g, textures + 12u * i + 8u);     /* NJS_TEXNAME.texaddr */
        if (entry < table || entry >= table + SA2V_LI_SLOT * SA2V_LI_SLOTS || (entry - table) % SA2V_LI_SLOT) return 5;
        const uint32_t rec = sa2v_li_rd(g, entry + 0xCu);
        if (!sa2v_li_valid(rec, 0x28)) return 6;
        if (!sa2v_li_rd(g, rec + 0x20u)) return 7;
    }
    return 0;
}
#endif
