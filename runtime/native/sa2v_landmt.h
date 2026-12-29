/* sa2v_landmt.h: City Escape "land off core 0" (CE60 step 5, day 2 prototype, 2026-12-04; docs/CE60_BRIEF.md, PERFORMANCE.md "Land design helper").
 * run.cfg land_mt=0 (default: no code path changes) / 1 (serve) / 2 (verify). Needs land_bake=1 and rv2n=1.
 *
 * With land_mt=1 the land table display 0x492970 (body_492970, sa2v_native_ninja2.c) does not run the frustum cull, the depth test or the bake's
 * defer for an entry that passed the game's own flag and block-mask tests and that the bake can serve as a plain sorted opaque run ("left" entries).
 * Where sa2v_lbk_lt_finish would emit its sorted run, core 0 pushes ONE record into the GXM ring (the cull snapshot sa2v_lc_snap, the 16 camera rows,
 * a bitmap of the left entries, a bitmap of the entries core 0 itself queued for the sorted run). The GXM thread, at that position of the stream,
 * runs the snapshot twin (sa2v_landcull.c) over the left entries, gathers the baked draws of the visible ones in walk order, sorts them with the
 * bake's key and executes them as rv2n runs. Core 0 never waits for it.
 *
 * An entry is left to the GXM thread only when ALL hold at the moment the game reaches it (else the game's normal path runs for that entry):
 *   - the bake has it BAKED, all draws opaque, same object / model, same land shader mode ([0x1AF1960] & ~1) as now;
 *   - it is bake-shaped (no flag 0x400000, a model with no translucent list and an opaque list);
 *   - the 28 bytes of the table entry the decision reads (object, centre, radius, block mask, flags) equal the cached copy;
 *   - no shadow caster reaches it (the bake's own test lb_shadowed_at on live memory, behind a conservative box pre-test).
 * A pass is not served at all (LANDMT fallbacks by reason) when: rv2n is off, the backend cannot take the record, the table has more than
 * SA2V_LMT_MAX entries, or casters exist and the selection count [0x1A5A3F0] is not 0 at the loop start (then the bake's per-entry reset of that
 * word could not be skipped). If the record cannot be pushed at the end (or the queue / draw bounds do not hold) core 0 classifies the left
 * entries itself with the same twin and emits through the normal path ("late").
 * land_mt=2: the normal walk runs untouched; the record carries core 0's sorted draw list; the GXM thread builds its own list and compares. */
#ifndef SA2V_LANDMT_H
#define SA2V_LANDMT_H
#include <stdint.h>
#include "sa2v_landcull.h"

#define SA2V_LMT_MAX 4096u        /* table entries */
#define SA2V_LMT_MAXD 4096u       /* draws of one record (GXM-side buffers) */
#define SA2V_LMT_VER 6000u        /* verify: longest core-0 list carried */
#define SA2V_LMT_MAXSHC 24u       /* Wave 16/66B: max active shadow casters offloaded to Core 2 lmt_gxm */
#define SA2V_LMT_MAXDTEX 128u     /* Wave 66B/68A: max dynamic stage-0 texture slots passed by value per pass */
enum { SA2V_LMT_FB_RV2N = 0, SA2V_LMT_FB_BACKEND, SA2V_LMT_FB_SIZE, SA2V_LMT_FB_SEL, SA2V_LMT_FB_RESET, SA2V_LMT_FB_INACTIVE, SA2V_LMT_FB_LATE, SA2V_LMT_FB_LATE_OVER, SA2V_LMT_FB_VER_SKIP, SA2V_LMT_FB_N };

typedef struct { uint32_t key; uint16_t didx; } sa2v_lmt_ord;   /* = sa2v_landbake.c's lb_ord_t */
typedef struct { uint32_t obj, model, mode; uint16_t d0; uint8_t nd, baked, all_opaque, geo; } sa2v_lmt_serve;
/* Wave 16: pre-resolved shadow caster passed by value in sa2v_lmt_rec payload for Core 2 lmt_gxm */
typedef struct {
    float x, y, z, r;
    uint32_t tex;
    uint32_t ss[7];
    float proj[3][4];
    uint8_t ss_valid, cm_valid, pad[2];
} sa2v_lmt_shc;
/* the record (GXM ring payload): this header, then nwords x uint32_t left bitmap, nwords x uint32_t extra bitmap, then n_shc x sa2v_lmt_shc (mode 1), then n_dtex x uint32_t live stage-0 tex ids, or nver x uint16_t (verify) */
typedef struct { sa2v_lc_snap snap; float cam[16][4]; uint32_t seq, mode, nwords, nver, ver_ok; uint8_t n_shc, sh_both_m, sh_stg[5], n_dtex; } sa2v_lmt_rec;

extern int sa2v_land_mt;
/* ---- sa2v_landbake.c (the bake's side; the three hooks body_492970 calls next to the bake's own, only when land_mt != 0) ---- */
void sa2v_lbk_mt_begin(void *s, uint8_t *g, uint32_t lt_key);                     /* right after sa2v_lbk_lt_begin */
void sa2v_lbk_mt_leave(uint8_t *g);                                               /* instead of sa2v_lbk_lt_opaque_leave (calls it) */
void sa2v_lbk_mt_finish(void *s, uint8_t *g);                                     /* right before sa2v_lbk_lt_finish */
int  sa2v_lbk_mt_query(uint32_t col, sa2v_lmt_serve *o);                          /* 1 = the bake knows `col` */
int  sa2v_lbk_mt_shadowed(const uint8_t *g, uint32_t flags, uint32_t center_addr, uint32_t radius_addr);   /* lb_shadowed_at */
uint32_t sa2v_lbk_mt_mode(const uint8_t *g);                                      /* lb_mode */
uint32_t sa2v_lbk_mt_key(uint32_t didx);
void sa2v_lbk_mt_items(const sa2v_lmt_ord *o, uint32_t n, void *v2_items);        /* n x sa2v_v2_item, as lb_v2_emit fills them */
void sa2v_lbk_mt_items_sh(const sa2v_lmt_ord *o, uint32_t n, void *v2_items);     /* Wave 16: same with cb + 64u (shadow shader block) */
void sa2v_lbk_mt_items_ex(const sa2v_lmt_ord *o, uint32_t n, void *v2_items, int is_sh, const uint32_t *dtex, uint32_t n_dtex); /* Wave 66B */
uint32_t sa2v_lbk_mt_dtex_copy(uint32_t out[SA2V_LMT_MAXDTEX]);                   /* Wave 66B/68A: returns n_dtex (0..128), or 0xFFFFFFFFu if unresolved */
int  sa2v_lbk_mt_sh_prep(const uint8_t *g, uint32_t mode_val, uint32_t ncas, const uint8_t *cas_k, sa2v_lmt_shc *out, uint8_t stg_out[5], uint8_t *both_m_out);
uint32_t sa2v_lbk_mt_v2gen(void);
int  sa2v_lbk_mt_lm_prep(void *s, uint8_t *g, int pass, int32_t n, float cam_out[16][4], float camV_out[12], uint32_t *mode_out);
void sa2v_lbk_mt_lm_set_last(const int32_t last[4]);
void sa2v_lbk_mt_lm_note(uint32_t ent_n, uint32_t dr_n, int pass2);
/* ---- sa2v_landmt.c ---- */
int  sa2v_lmt_lm_pass1(void *s, uint8_t *g, uint32_t list, int32_t n, uint16_t *stock_i, int32_t stock_cap);
int  sa2v_lmt_lm_p2_begin(void *s, uint8_t *g, uint32_t list, int32_t n);
int  sa2v_lmt_lm_p2_entry(uint8_t *g, uint32_t col, int32_t i, int32_t n);
void sa2v_lmt_lm_p2_end(void);
int  sa2v_lmt_entry(uint8_t *g, uint32_t addr, uint32_t flags);                    /* body_492970, after the flag + mask tests: 1 = skip the entry */
int  sa2v_lmt_skip_kind0(uint8_t *g, uint32_t *pebx, uint32_t *pebp, uint32_t mask, uint32_t *pedi); /* neon38: pure-C kind-0 batch skip */
int  sa2v_lmt_skip_kind1(uint8_t *g, uint32_t *pebp, uint32_t *pebx, uint32_t mask, uint32_t *pedi); /* neon39: pure-C kind-1 batch skip (City Escape / SA2B) */
void sa2v_lmt_note(uint32_t col);                                                  /* `col` became BAKED */
void sa2v_lmt_begin(const uint8_t *g, uint32_t table, int p24, int bake_reset);    /* a pass starts (bake_reset: the bake was wiped since the last pass) */
int  sa2v_lmt_end(void);                                                           /* the walk is over: the pass's mode (0 not served, 1 serve, 2 verify) */
uint32_t sa2v_lmt_left(void);                                                      /* entries left to the GXM thread in the pass just ended */
uint32_t sa2v_lmt_left_draws(void);
int  sa2v_lmt_kind(void);                                                          /* 0 / 1 of the pass just ended (sa2v_lc_snap.kind) */
int  sa2v_lmt_extra(uint32_t col, uint32_t d0, uint32_t nd);                       /* core 0 queued `col` for the sorted run; 0 = the cache does not hold these draws for it (the caller must not push) */
/* builds and pushes the record (cam = the 16 camera rows; ver / nver = core 0's sorted list in verify mode); 1 = pushed */
int  sa2v_lmt_push(const float cam[16][4], const sa2v_lmt_ord *ver, uint32_t nver);
/* late fallback (core 0): the addresses (`col`) of the left entries the twin finds visible, in walk order; returns their number */
uint32_t sa2v_lmt_gather_late(uint32_t *cols, uint32_t cap);
void sa2v_lmt_count(int reason);
int  sa2v_lmt_line(char *b, int n);                                                /* LANDMT line */
#endif
