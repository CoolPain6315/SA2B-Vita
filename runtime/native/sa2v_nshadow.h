/* sa2v_nshadow.h: ne_shadow (native Vita shadows), docs/NATIVE_SHADOWS.md. Default 0 = the game's own shadow-map pipeline, unchanged. */
#ifndef SA2V_NSHADOW_H
#define SA2V_NSHADOW_H
#include <stdint.h>

extern int sa2v_ne_shadow;          /* run.cfg ne_shadow= (live): 0 off, 1 soft decals for every caster, 2 the players keep their silhouette mask (refreshed every ne_shadow_every drawn frames), other casters get decals (needs shadows=2) */
extern int sa2v_ne_shadow_every;    /* ne_shadow_every= (live, 1..4, default 2): mode 2 renders the players' mask every Nth shadow pass and reuses it between */
extern int sa2v_ne_shadow_scale;    /* ne_shadow_scale= percent of the per-caster radius (live, default 100) */
extern int sa2v_ne_shadow_alpha;    /* ne_shadow_alpha= 0..255 opacity of the decal core (live, default 170) */
extern int sa2v_ne_shadow_auto;     /* ne_shadow_auto= (live, default 1): casters not in the table, and the table's "auto" ones, get a decal sized from their collision radius */
extern int sa2v_ne_shadow_lift;     /* ne_shadow_lift= tenths of a unit the decal floats above the floor along its normal (live, default 6) */

/* shadow pass (sa2v_gfxdiag.c): 1 = decal mode is active for this pass (no mask scenes); resets the caster list */
int  sa2v_ne_shadow_pass_begin(const uint8_t *g, int allowed, int essential_present);   /* returns the mode for this pass: 0 off, 1 decals, 2 silhouette (see ne_shadow=2) */
void sa2v_ne_shadow_pass_end(uint8_t *g);   /* mode 2: snapshot (real pass) or restore (reuse pass) the registry of the players' masks */
/* the shadow walk met task `tp` with disp_shad `fn`: 1 = taken (do not run the callback), 0 = run it as the game does */
int  sa2v_ne_shadow_collect(const uint8_t *g, uint32_t tp, uint32_t fn);
/* the draw-queue flush entry (sa2v_xlu_flush.c sub_493a90): draw this viewport's decals */
void sa2v_ne_shadow_draw(void *state, uint8_t *g);
/* fallback hook at the screen-fade call of 0x470010 (stages without a draw queue): sub_4785a0 entry */
void sa2v_ne_shadow_late(void *state, uint8_t *g);
void sa2v_ne_shadow_boot_log(void (*sink)(const char *)) __attribute__((weak));   /* weak: builds without sa2v_nshadow.c still link sa2v_relax.c */
void sa2v_ne_shadow_report(void (*sink)(const char *), double frames) __attribute__((weak));
#endif
