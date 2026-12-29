/* sa2v_widescreen.c: removes the 4:3 pillarbox bars of the 14 "pillarboxed" events (cutscenes) of SA2 (Steam sonic2app.exe).
 * Drop into runtime/ (e.g. runtime/win/ or next to the loader), call sa2v_widescreen_apply(guest_base) once after the
 * PE image is mapped and before the first guest instruction runs, behind a config switch (run.cfg widescreen=1).
 *
 * How the game decides (VERIFIED by disassembly + Mac recordings, see build/widescreen/REPORT notes in the lead message):
 *   0x005F8EC0  (ecx = event id)  returns 1 when ecx is in the dword table 0x008A0ED8..0x008A0F10 (14 ids) else 0.
 *   Callers 0x005FB503 (event state machine 0x5FB270) and 0x00601943 (event load/fade) draw two black 2D quads
 *   (0x5F8E50, x = 0..103.5 and -640..-744.5 in 640x480 units for a 960x544 screen) when
 *   (ScreenW/4)/(ScreenH/3) >= 1.0 (ScreenW/H floats at 0x174BA64/0x174BA68) AND 0x5F8EC0 returned non-zero.
 *   The 3D projection of those events is already full-width (y/x scale = 1.7647 = 960/544); the bars only cover it.
 * Patch: make no event id match (the table lives in .rdata; translated code reads it from guest memory at run time).
 * Evidence: Mac recordings with/without: 361 draws -> 359 draws in frame 700 (both bars gone), correct wide image. */
#include <stdint.h>
#include <string.h>

#define SA2V_WS_TABLE_VA 0x008A0ED8u
static const uint32_t ws_expect[14] = {0x15, 0x18, 0x19, 0x64, 0x65, 0x7E, 0x80, 0x81, 0xCB, 0xCD, 0xCE, 0x168, 0x169, 0x199};

/* guest_base: host pointer such that guest VA v is guest_base[v]. Returns 1 if applied, 0 if the table is not the expected one. */
int sa2v_widescreen_apply(uint8_t *guest_base) {
    uint32_t cur[14]; memcpy(cur, guest_base + SA2V_WS_TABLE_VA, sizeof cur);
    if (memcmp(cur, ws_expect, sizeof cur) != 0) return 0;
    for (int i = 0; i < 14; i++) { uint32_t v = 0xFFFFFFFFu; memcpy(guest_base + SA2V_WS_TABLE_VA + 4 * i, &v, 4); }
    return 1;
}
