/* sa2v_drawdist.h: the land table draw-distance cap (sa2v_drawdist.c) and the GAME SETTINGS "Draw distance" row.
 *
 * sa2v_landtable_dist is the cap in stage units (0 = the game's own distance, City Escape 3000). It comes from, in
 * order (poc/sa2v-vita/src/main.c): run.cfg `force_landtable_dist=N` (A/B tests) > options.cfg `draw_dist=L` (the
 * row below) > run.cfg `landtable_dist=N` > 0.
 * Row levels (sa2v_options.c `draw_dist`, 0..2): 0 Full (game default), 1 Far (2000), 2 Near (1500, fastest).
 * Measured on the Vita (PERFORMANCE.md 2026-10-27 20:10, City Escape): 1500 = -3 ms/frame (+1.6 fps) with visible
 * pop-in of distant stage pieces; 2000 barely engages on the bench route. */
#ifndef SA2V_DRAWDIST_H
#define SA2V_DRAWDIST_H

#ifdef __cplusplus
extern "C" {
#endif

extern int sa2v_landtable_dist;   /* units; 0 = off (sa2v_drawdist.c) */

#define SA2V_DRAW_DIST_LEVELS 3
static inline int sa2v_draw_dist_units(int level) {   /* options row level -> cap in units; out of range = 0 (off) */
    static const int units[SA2V_DRAW_DIST_LEVELS] = { 0, 2000, 1500 };
    return level >= 0 && level < SA2V_DRAW_DIST_LEVELS ? units[level] : 0;
}

#ifdef __cplusplus
}
#endif
#endif
