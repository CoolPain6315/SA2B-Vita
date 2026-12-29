/* sa2v_blob_model.h: the hand-built Ninja chunk model of relax_shadow_blob (docs/RELAX_OPTIONS.md). Pure, no guest calls, so
 * tools/relax/test_blob.c can check the byte layout against an independent decoder of the formats the game's own readers use.
 *
 * Layout at guest address `va` (everything little endian, written into guest memory by sa2v_relax_blob.c):
 *   +0x00 model {vlist, plist, center xyz, radius}: the NJS_CNK_MODEL the chunk draw 0x42D500 / 0x42E660 reads ([model] = vertex
 *         chunk list, [model+4] = polygon chunk list). radius = 0: 0x42E660 only runs its cull test (0x42F640) for a radius > 0.
 *   +0x20 vertex chunk list (read by 0x42D270 in the shadow pass, [0x1A55798] != 0):
 *         dword 0 = type 0x23 | (size << 16), size = 1 + 4 * N (dwords after dword 0: the index dword + N vertices; the next chunk
 *         starts at chunk + 4 + 4 * size, 0x42D270: esi = chunk + 8 after the header, next = esi + size * 4 - 4);
 *         dword 1 = first cache slot (low 16) | N << 16; N vertices of 16 bytes (x, y, z, one dword: 0x42ECD0 copies the position
 *         through the current matrix into the vertex cache entry slot * 0x20 and the dword to +0x18); end: dword with low byte 0xFF.
 *   +0x130 polygon chunk list (u16 stream read by 0x42CF30): one plain strip chunk (type 0x40, no flags):
 *         u16 0x0040, u16 size (u16 words after this one: 1 + sum over strips of 1 + n), u16 strip count (user flags 0),
 *         per strip: s16 n (negative = reversed winding) then n u16 cache slots (0x42E570 reads one u16 per vertex when the user
 *         flag count is 0, writes x, y, z of cache entry slot * 0x20 into the draw buffer); end: u16 0x00FF.
 * The disc is a regular 16-gon in the model's XZ plane (Y up), drawn as ONE zig-zag strip (0, 1, 15, 2, 14, ...: every triangle
 * of a convex polygon) twice, once per winding, so it shows from above whatever the culling state is. */
#ifndef SA2V_BLOB_MODEL_H
#define SA2V_BLOB_MODEL_H
#include <stdint.h>
#include <string.h>
#include <math.h>

#define SA2V_BLOB_NV        16u
#define SA2V_BLOB_SLOT      0x200u    /* bytes per model slot (model + vlist + plist = 0x17C) */
#define SA2V_BLOB_OFF_V     0x20u
#define SA2V_BLOB_OFF_P     0x130u

static inline void sa2v_blob_w32(uint8_t *p, uint32_t v) { memcpy(p, &v, 4); }
static inline void sa2v_blob_w16(uint8_t *p, uint16_t v) { memcpy(p, &v, 2); }
static inline void sa2v_blob_wf(uint8_t *p, float v) { memcpy(p, &v, 4); }

/* rewrite only the 16 vertex positions (a live scale change; the chunk list structure stays) */
static inline void sa2v_blob_set_radius(uint8_t *slot, float r) {
    uint8_t *v = slot + SA2V_BLOB_OFF_V + 8;
    for (unsigned i = 0; i < SA2V_BLOB_NV; i++) {
        const float a = 6.28318530718f * (float)i / (float)SA2V_BLOB_NV;
        sa2v_blob_wf(v + 16u * i + 0, r * cosf(a)); sa2v_blob_wf(v + 16u * i + 4, 0.0f); sa2v_blob_wf(v + 16u * i + 8, r * sinf(a));
        sa2v_blob_w32(v + 16u * i + 12, 0);
    }
}
/* build one slot at host pointer `slot` for guest address `va`; returns the model's guest address (= va) */
static inline uint32_t sa2v_blob_build(uint8_t *slot, uint32_t va, float r) {
    memset(slot, 0, SA2V_BLOB_SLOT);
    const uint32_t vl = va + SA2V_BLOB_OFF_V, pl = va + SA2V_BLOB_OFF_P;
    sa2v_blob_w32(slot + 0, vl); sa2v_blob_w32(slot + 4, pl);   /* center 0, radius 0 */
    uint8_t *v = slot + SA2V_BLOB_OFF_V;
    sa2v_blob_w32(v + 0, 0x23u | ((1u + 4u * SA2V_BLOB_NV) << 16));
    sa2v_blob_w32(v + 4, SA2V_BLOB_NV << 16);
    sa2v_blob_set_radius(slot, r);
    sa2v_blob_w32(v + 8 + 16u * SA2V_BLOB_NV, 0xFFu);
    uint8_t *p = slot + SA2V_BLOB_OFF_P;
    const unsigned n = SA2V_BLOB_NV;
    sa2v_blob_w16(p + 0, 0x0040); sa2v_blob_w16(p + 2, (uint16_t)(1u + 2u * (1u + n))); sa2v_blob_w16(p + 4, 2);
    unsigned o = 6;
    for (int pass = 0; pass < 2; pass++) {
        sa2v_blob_w16(p + o, (uint16_t)(pass ? -(int)n : (int)n)); o += 2;
        for (unsigned k = 0; k < n; k++) {   /* 0, 1, n-1, 2, n-2, ... n/2 */
            const unsigned idx = (k & 1u) ? (k >> 1) + 1u : (k == 0 ? 0u : n - (k >> 1));
            sa2v_blob_w16(p + o, (uint16_t)idx); o += 2;
        }
    }
    sa2v_blob_w16(p + o, 0x00FF);
    return va;
}
#endif
