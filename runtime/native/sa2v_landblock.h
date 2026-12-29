/* sa2v_landblock.h: land block visibility union (playtest-1113m "invisible stage" in City Escape as Super Sonic, 2026-11-14).
 *
 * VERIFIED by disassembly (Steam sonic2app.exe, llvm-objdump; docs/LAND_BLOCKS.md): stages that load a block map
 * (0x47BE40: City Escape "CITY_ESCAPE.BMP" -> city_escape.prs, a 512 x 512 8-bit palette bitmap over x/z, 34.3 units a
 * cell; also FINAL RUSH / FINAL CHASE / HIGHWAY / MISSION / SKY / WATER / GREENFOREST / short2p_city) hide whole groups
 * of land pieces every frame. 0x47CAE0 (LandManager display) reads the map cell under the CAMERA'S OWN x / z
 * (0x47CBED..0x47CBF9 -> 0x47C8D0: cell colour -> 32-bit block mask, table 0x10DC6F0) and stores base & mask to
 * [0x174B068 + 4 x camera] (base [0x174B060] = -1 in City Escape); the land walks (0x492970 GC land, 0x47C2E0) skip every
 * COL entry whose block word (+0x18) shares no bit with it. Black cells and points outside the map = every block.
 * The map was painted for the stock camera, which stays on the course close behind the player. A camera that is left in
 * another section's cell (Super Sonic past a corner at speed, a flight over / beside another street, a fixed camera zone)
 * gets that section's blocks: the ground around the player vanishes until the camera moves back (host model: a camera
 * 400 units from a land piece hides it in 3.5 % of 16 headings, 200 units 1.5 %).
 *
 * Fix (run.cfg land_block_union=1, default; 0 = stock): wrap 0x47C8D0 and OR into its result the mask of the cell under
 * that camera's PLAYER. A cell's colour is the block set for a camera standing there, so it holds the ground there
 * (2358 of 2375 City Escape pieces are in their own centre cell's mask). Nothing the stock showed is hidden (union);
 * outside the map or with no map the result is the stock one; camera and player in one cell: no change. */
#ifndef SA2V_LANDBLOCK_H
#define SA2V_LANDBLOCK_H
#include <stdint.h>

/* guest addresses (VERIFIED, 0x47BCC0 / 0x47BE40 / 0x47C8D0 / 0x47CAE0) */
#define LBK_GRID_ON     0x0174AFFBu   /* u8: a block map is loaded (0x47C0D5) */
#define LBK_GRID_DATA   0x01A5A2E8u   /* pixel rows (no row padding) */
#define LBK_GRID_TABLE  0x01A5A2ECu   /* {colour, mask} x palette entries */
#define LBK_GRID_X0     0x01A5A2F0u   /* float origin x */
#define LBK_GRID_Z0     0x01A5A2F4u   /* float origin z */
#define LBK_GRID_W      0x01A5A2F8u   /* int width (pixels) */
#define LBK_GRID_H      0x01A5A2FCu   /* int height */
#define LBK_GRID_BPP    0x0171CAB0u   /* int 1 / 4 / 8 */
#define LBK_GRID_CX     0x0171CAB4u   /* float cell size x */
#define LBK_GRID_CZ     0x0171CAB8u   /* float cell size z (rows run towards -z) */
#define LBK_CAM_INDEX   0x01DD92A0u   /* u32: camera being processed */
#define LBK_CAM_POS     0x01DD92B0u   /* camera data *[]: position +0 / +8 (what 0x47CAE0 passes to 0x47C8D0) */
#define LBK_PLAYERS     0x01DEA6C0u   /* EntityData1 *[]: position +0x14 / +0x1C */
#define LBK_BLOCK_MASK  0x0174B068u   /* u32 [2]: the mask the land walks use */
#define LBK_GC_LAND     0x01DDA3E0u   /* host census only: the GC land table copy 0x4929D0 makes (City Escape 2376 COL: count s16 +0, list +0x10, 0x20 bytes each) */

extern int sa2v_land_block_union;             /* run.cfg land_block_union (default 1) */
extern void (*sa2v_landblock_log)(const char *line);
extern uint32_t sa2v_lbk_calls, sa2v_lbk_widened, sa2v_lbk_episodes;

/* the cell mask at (x, z) as 0x47C8D0 reads it; *inside = 0 (result 0) when no map is loaded, the point is outside the
 * map or not finite (the stock function would return the caller's base mask there: callers here want "no extra blocks") */
uint32_t sa2v_lbk_cell(const uint8_t *g, float x, float z, int *inside);
/* stock | the cell under camera `cam`'s player (what the wrapper returns); *cells gets that player cell's mask */
uint32_t sa2v_lbk_union(const uint8_t *g, uint32_t stock, uint32_t cam, uint32_t *cells);
#endif
