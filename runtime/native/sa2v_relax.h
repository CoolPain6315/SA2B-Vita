/* sa2v_relax.h: EXPERIMENTAL fidelity-relaxing FPS options (docs/RELAX_OPTIONS.md). Every key defaults to 0 = the game's exact
 * behaviour; each is live-switchable (run.cfg ab_live=<key>=a/b) and logged at boot / shutdown ("RELAX ..." lines). */
#ifndef SA2V_RELAX_H
#define SA2V_RELAX_H
#include <stdint.h>
#include <string.h>

extern float sa2v_relax_cull2;      /* relax_cull=N: squared distance in units, 0 = off  */
extern int   sa2v_relax_cull;       /* N in units */
extern int   sa2v_relax_cull_q;     /* relax_cull_q=1: also skip the draw-queue enqueue 0x492F60 of far tasks */
extern int   sa2v_relax_ptcl;       /* relax_ptcl=N: keep 1 of N cosmetic particle draws (0/1 = all) */
extern int   sa2v_relax_shadow_reuse;   /* relax_shadow_reuse=N: full shadow-mask pass every Nth drawn frame, last masks reused otherwise (0/1 = off) */
extern int   sa2v_relax_deform;         /* relax_deform=1: hunters' deformer loops (0x4479E0 types 0x0F/0x11) only on the last tick of a frame */
extern int   sa2v_relax_folia;          /* relax_folia=N: Dry Lagoon foliage displays LEAF 0x6475A0 / FLOWER 0x6458A0 / SASA 0x640730 of 1 in N plants skipped (stable: hash of the plant's position; 0/1 = off) */
extern int   sa2v_relax_bfly;           /* relax_bfly=N: Dry Lagoon butterflies, 1 in N drawn (list index; needs bfly_nat=1; 0/1 = off; sa2v_bfly.c) */
extern int   sa2v_relax_chao_pose;      /* relax_chao_pose=N: reserved */
extern int   sa2v_relax_tick;           /* relax_tick=N: decorative MainSubs of off-view / far objects run 1 tick in N (sa2v_relax_tick.c) */
extern int   sa2v_relax_tick_far;       /* relax_tick_far=D units from the camera (0 = no distance test) */
extern int   sa2v_relax_shadow_blob;        /* relax_shadow_blob=1: players' shadow casters draw a flat disc instead of the skinned character (sa2v_relax_blob.c) */
extern int   sa2v_relax_shadow_blob_scale;  /* relax_shadow_blob_scale=percent of the per-character disc radius (default 100) */
extern int   sa2v_relax_blob_active;        /* 1 while a player's shadow callback runs in blob mode: the 0x780870 wrapper asks sa2v_relax_blob_draw */
int  sa2v_relax_blob_family(uint32_t fn);   /* 1-based index of a player shadow callback address, 0 = not one */
void sa2v_relax_blob_unknown(uint32_t fn);
int  sa2v_relax_blob_enter(void *state, uint8_t *g, int fam_idx);
void sa2v_relax_blob_leave(void);
int  sa2v_relax_blob_draw(void *state);
void sa2v_relax_blob_boot_log(void (*sink)(const char *));
void sa2v_relax_blob_report(void (*sink)(const char *), double frames);
void sa2v_relax_tick_boot_log(void (*sink)(const char *));
void sa2v_relax_tick_report(void (*sink)(const char *), double frames);       /* relax_tick=N: reserved (option 3) */

void sa2v_relax_set_cull(int units);
int  sa2v_relax_cb_slow(const uint8_t *g, uint32_t task, uint32_t tgt, int queue);   /* 1 = skip this display callback */
void sa2v_relax_exclude(uint32_t addr);                                             /* run.cfg relax_cull_ex= */
int  sa2v_relax_ptcl_skip(uint32_t particle);   /* 1 = do not draw this sprite particle (stateless: hash of its address) */
static inline int sa2v_relax_ptcl_pick(uint32_t particle) {   /* pure (no counters; the pdraw_job worker thread uses it): 1 = thinned out */
    const int n = sa2v_relax_ptcl; return n > 1 && ((particle >> 6) % (uint32_t)n) != 0;
}
int  sa2v_relax_chao_skip(const uint8_t *g, uint32_t task);   /* 1 = skip this Chao's pose root this call */
extern int sa2v_relax_chao_far;
void sa2v_relax_frame(void);                                                         /* once per drawn frame (counters) */
void sa2v_relax_report(void (*sink)(const char *));                                  /* shutdown RELAX lines */
void sa2v_relax_boot_log(void (*sink)(const char *));

/* relax_folia pick (pure; shared by sa2v_relax.c and the host harness stub): -1 = not a foliage display, else the kind 0 LEAF / 1 FLOWER / 2 SASA,
 * *skip = 1 when this plant is one of the 1 in sa2v_relax_folia hidden ones. Hash of the Data1 position bits (task+0x34 -> +0x14..+0x1C): stable
 * while the camera moves and across a ClipObject reload; no Data1 -> the task address. */
static inline int sa2v_relax_folia_pick(const uint8_t *g, uint32_t task, uint32_t tgt, int *skip) {
    const int k = tgt == 0x6475A0u ? 0 : tgt == 0x6458A0u ? 1 : tgt == 0x640730u ? 2 : -1;
    *skip = 0;
    if (k < 0 || sa2v_relax_folia < 2) return k;
    uint32_t twp, h; __builtin_memcpy(&twp, g + task + 0x34, 4);
    if (twp >= 0x00010000u && twp < 0x0C000000u) {
        uint32_t x, y, z; __builtin_memcpy(&x, g + twp + 0x14, 4); __builtin_memcpy(&y, g + twp + 0x18, 4); __builtin_memcpy(&z, g + twp + 0x1C, 4);
        h = x * 0x9E3779B1u ^ y * 0x85EBCA77u ^ z * 0xC2B2AE3Du;
    } else h = task * 0x9E3779B1u;
    h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 12;
    *skip = (h % (uint32_t)sa2v_relax_folia) == 0;
    return k;
}
/* hot-path test inside the display walks: ONE load + branch when off */
extern int sa2v_diag_skipcb;   /* TEST ONLY (run.cfg / ab_live diag_skipcb=<decimal guest address>, 0 = off): that display callback is not run (12-13 ceiling test) */
#define SA2V_RELAX_SKIP_CB(g, task, tgt) (__builtin_expect((sa2v_relax_cull > 0) | (sa2v_relax_folia > 1) | (sa2v_diag_skipcb != 0), 0) && sa2v_relax_cb_slow((g), (task), (tgt), 0))
#define SA2V_RELAX_SKIP_Q(g, task)       (__builtin_expect(sa2v_relax_cull > 0 && sa2v_relax_cull_q, 0) && sa2v_relax_cb_slow((g), (task), 0u, 1))
#endif
