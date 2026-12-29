/* sa2v_gfxprofile.h: the Graphics profile option (options.cfg / run.cfg gfx_profile, ab_live gfx_profile) -> the relax_* and native-engine settings
 * (docs/RELAX_OPTIONS.md, docs/PT5_NATIVE.md). Pure mapping, host-tested (tools/relax/test_gfxp.c). -1 = leave the setting alone.
 * pt5-native mapping (the exact native engines are ON in every profile; only visual / non-critical-simulation changes live here):
 *   0 Original     all relax keys 0, ne_shadow 0 (the game's own shadow masks), ne_chao 1 (exact engine), ne_ptcl_sort 3 (image-exact), shadows as configured
 *   1 Optimised    shadows full (2), ne_shadow 2 (native decals; players keep their silhouette mask, redrawn EVERY pass: Jast 2026-11-27), ne_chao 3 (hunters' / Chao jiggle once per frame),
 *                  relax_deform 1 (hunter deform skip)
 *   2 Performance  shadows 2, ne_shadow 0 (the game's own shadows: Jast 2026-11-25 'remove the disc shadows'; was ne_shadow 1 soft disc decals), ne_chao 131 (+ off-view / far Chao posed 1 frame in ne_chao_n), relax_deform 1 + deform_nat3 1,
 *                  relax_ptcl 3 + ne_ptcl_sort 2 (texture-grouped particles),
 *                  nl_walk 2 (native-int2: delayed land pass skips its draw-less entries; render state only, DL +2.84 % sig, no visible difference; docs/INT2_RELEASE.md)
 *                  + the player's own shadow not drawn at all (pshadow_off; Jast 2026-11-27, replaces relax_shadow_reuse 2: reused masks lagged and flashed)
 *                  + every other object shadow (cars, objects, enemies, Chao: obj_shadow_off; Jast 2026-11-28, pt28 U10) in gameplay: the real pass runs with only the essential shadows (King Boom Boo), as shadows=0; mini-events and menus keep theirs
 *                  + ov26-relax2 (Dry Lagoon +16.6 % together with reuse on the Vita): relax_folia 3 (1 in 3 DL plants not drawn), relax_bfly 2 (half the DL butterflies; main.c also turns bfly_nat 1 on)
 *                  (profiles 0 / 1 set nl_walk / folia / bfly / pshadow_off 0; every profile sets reuse 0, unless run.cfg sets a key explicitly)
 * relax_chao_pose is not used by the profiles any more (nor is relax_shadow_reuse) (ne_chao / ne_shadow supersede them; relax_chao_pose runs before ne_chao and would compound).
 * A key set explicitly in run.cfg overrides the profile's value for that key (the `explicit` mask, GFXP_X_*). */
#ifndef SA2V_GFXPROFILE_H
#define SA2V_GFXPROFILE_H
enum { GFXP_X_SHADOWS = 1, GFXP_X_REUSE = 2, GFXP_X_DEFORM = 4, GFXP_X_CHAO = 8, GFXP_X_CHAOFAR = 16, GFXP_X_PTCL = 32,
       GFXP_X_NESHADOW = 64, GFXP_X_NESHEVERY = 128, GFXP_X_NECHAO = 256, GFXP_X_PSORT = 512, GFXP_X_NAT3 = 1024, GFXP_X_NLWALK = 2048, GFXP_X_FOLIA = 4096, GFXP_X_BFLY = 8192, GFXP_X_PSHADOWOFF = 16384, GFXP_X_OBJSHADOWOFF = 32768 };
typedef struct { int shadows, reuse, deform, chao_pose, chao_far, ptcl, ne_shadow, ne_shadow_every, ne_chao, ptcl_sort, deform_nat3, nl_walk, folia, bfly, pshadow_off, obj_shadow_off; } sa2v_gfxp_t;
static inline void sa2v_gfxp_map(int profile, sa2v_gfxp_t *o) {
    o->shadows = -1; o->reuse = 0; o->deform = 0; o->chao_pose = 0; o->chao_far = 0; o->ptcl = 0;
    o->ne_shadow = 0; o->ne_shadow_every = -1; o->ne_chao = 9; o->ptcl_sort = 3; o->deform_nat3 = -1; o->nl_walk = 0; o->folia = 0; o->bfly = 0; o->pshadow_off = 0; o->obj_shadow_off = 0;
    if (profile == 1) { o->shadows = 2; o->deform = 1; o->ne_shadow = 0; o->ne_shadow_every = 1; o->ne_chao = 11; }
    else if (profile == 2) { o->shadows = 2; o->deform = 1; o->ptcl = 3; o->ne_shadow = 0; o->ne_chao = 139; o->ptcl_sort = 2; o->deform_nat3 = 1; o->nl_walk = 2; o->reuse = 0; o->folia = 3; o->bfly = 2; o->pshadow_off = 1; o->obj_shadow_off = 1; }
}
/* apply the mapped values to the live variables, skipping the explicitly set ones. A NULL pointer = not available in this build. */
typedef struct { int *shadows, *reuse, *deform, *chao_pose, *chao_far, *ptcl, *ne_shadow, *ne_shadow_every, *ne_chao, *ptcl_sort, *deform_nat3, *nl_walk, *folia, *bfly, *pshadow_off, *obj_shadow_off; } sa2v_gfxp_vars_t;
static inline void sa2v_gfxp_apply_v(int profile, unsigned explicit_mask, const sa2v_gfxp_vars_t *v) {
    sa2v_gfxp_t m; sa2v_gfxp_map(profile, &m);
#define GFXP_SET(var, X, val) do { if ((v)->var && !(explicit_mask & (X)) && (val) >= 0) *(v)->var = (val); } while (0)
    GFXP_SET(shadows, GFXP_X_SHADOWS, m.shadows);
    GFXP_SET(reuse, GFXP_X_REUSE, m.reuse); GFXP_SET(deform, GFXP_X_DEFORM, m.deform);
    GFXP_SET(chao_pose, GFXP_X_CHAO, m.chao_pose); GFXP_SET(chao_far, GFXP_X_CHAOFAR, m.chao_far); GFXP_SET(ptcl, GFXP_X_PTCL, m.ptcl);
    GFXP_SET(ne_shadow, GFXP_X_NESHADOW, m.ne_shadow); GFXP_SET(ne_shadow_every, GFXP_X_NESHEVERY, m.ne_shadow_every);
    GFXP_SET(ne_chao, GFXP_X_NECHAO, m.ne_chao); GFXP_SET(ptcl_sort, GFXP_X_PSORT, m.ptcl_sort); GFXP_SET(deform_nat3, GFXP_X_NAT3, m.deform_nat3); GFXP_SET(nl_walk, GFXP_X_NLWALK, m.nl_walk);
    GFXP_SET(folia, GFXP_X_FOLIA, m.folia); GFXP_SET(bfly, GFXP_X_BFLY, m.bfly); GFXP_SET(pshadow_off, GFXP_X_PSHADOWOFF, m.pshadow_off); GFXP_SET(obj_shadow_off, GFXP_X_OBJSHADOWOFF, m.obj_shadow_off);
#undef GFXP_SET
}
/* the old six-variable form (relax_* only), kept for callers / tests that do not know the native engines */
static inline void sa2v_gfxp_apply(int profile, unsigned explicit_mask, int *shadows, int *reuse, int *deform, int *chao_pose, int *chao_far, int *ptcl) {
    sa2v_gfxp_vars_t v = { shadows, reuse, deform, chao_pose, chao_far, ptcl, 0, 0, 0, 0, 0, 0 };
    sa2v_gfxp_apply_v(profile, explicit_mask, &v);
}
#endif
