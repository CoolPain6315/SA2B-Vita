/* sa2v_nce.h: NCE, the native chunk engine (branch native-chunk, 2026-11-21; run.cfg nce=0/1/2/3, default 0).
 *
 * What it replaces on Dry Lagoon (docs/NCE_20261121.md): for the Ninja chunk models the stage draws with the clip/light flag [0x1A55844] set
 * (0x6475A0 / 0x6458A0 -> 0x716520 -> 0x42E6C0 -> 0x42D500: the GPU already transforms those, the model matrix is a vertex-shader constant),
 * everything that depends only on the model's own data is done once: the vertex copy pass 0x42D190 (type 23h: position + dword -> 32-byte slots)
 * and, per strip chunk, the 0x42E750 topology + gather + UP upload. The result lives in static GXM-visible vertex / index buffers (blocks, private
 * COM objects of the front end) and every later call of the model draws DrawIndexedPrimitive from them. What stays per call and per chunk is the
 * game's own: matrix block, constant uploads, the walker 0x42CAD0 with its state leaves (so the guest's render-state caches and every front-end
 * binding stay exactly as the stock path leaves them), the guest wrapper chain around the draw.
 *
 * Validity: events are not available for guest memory, so a ready entry is checked by a hash of exactly what the geometry depends on (the vertex
 * list and the strip lists; material / texture chunks are read live by the walker) at the first use of each display pass (nce_val=1: every use).
 * A model whose hash ever changes twice is dynamic: excluded until the scene changes. Everything not provably static, every unusual drawer, every
 * refusal at call time falls back to the stock path: the skipped vertex pass is then run first (lazy), so the slots hold what stock would have.
 *
 * Modes (run.cfg nce=, host env SA2V_NCE): 0 off; 1 serve (skip the vertex pass, static draws); 2 shadow (the stock path draws; each stock compact
 * draw is compared with the entry: vcmp ok / bad counters); 3 serve + compare (the stock geometry is rebuilt lazily for every served strip and
 * compared with the entry before the static draw; slow, the validity proof). nce_val=0/1, nce_blocks= (max 16 blocks of 128 KB + 64 KB).
 */
#ifndef SA2V_NCE_H
#define SA2V_NCE_H
#include <stdint.h>
#include "sa2v_chunkpkt.h"

extern int sa2v_nce_mode;      /* 0 off, 1 serve, 2 shadow, 3 serve + compare */
extern int sa2v_nce_val;       /* 0 hash at the first use per display pass, 1 at every use */
extern int sa2v_nce_blocks;    /* blocks the arena may use (default 8, max 16) */
extern int sa2v_nce_leaf;      /* run.cfg nce_leaf=: 0 off, 1 elide the state leaves of a strip group whose chunk bytes + guard words equal the previous group's while the front end is untouched, 2 verify (run them, compare device state + guest caches) */
extern int sa2v_nce_chain;     /* run.cfg nce_chain=: 1 = a served strip skips the guest draw chain 0x41C620 / 0x41C070 / 0x867D60 (the front end draws directly; the chain's guest-visible writes are made here) */
extern int sa2v_nce_l730;      /* run.cfg nce_l730=: 0 off, 1 skip 0x42C730 when its inputs (globals) equal the last run's and its outputs (rs block + VS c40-58 / c70-81) still hold what it left, 2 verify */
extern int sa2v_nce_lm[8];      /* run.cfg nce_l4d0= / nce_lca20= / nce_l3f0=: output-compare memo of the texture / blend / material leaf (0 off, 1 skip, 2 verify) */
extern int sa2v_nce_walk;       /* run.cfg nce_walk=: 0 stock chunk loop, 1 restricted native twin of the loop for served calls, 2 verify (stock loop for real, the twin dry, events + walker state compared) */
extern int sa2v_nce_ca20n;     /* run.cfg nce_ca20n=: 1 = the blend leaf 0x42CA20 is skipped when it provably stores nothing, 2 = verify */
extern int sa2v_nce_l730c;     /* run.cfg nce_l730c=: 1 = multi-entry result cache of the light leaf 0x42C730 (docs/NCE section 26; needs nce_l730=1), 2 = verify (the leaf runs, its effect is compared with the entry) */
extern int sa2v_nce_l3f0c;     /* run.cfg nce_l3f0c=: 1 = result cache of the material colour leaf 0x42C3F0, 2 = verify */
extern int sa2v_ncx_vw;        /* run.cfg ncx_vw=: 1 = native dispatch twin of the display-list-mode vertex walker 0x42D270 (sa2v_native_ninja2.c), 2 = verify */
extern int sa2v_ncx_mode, sa2v_ncx_vskip, sa2v_ncx_shd, sa2v_ncx_fast;
extern const void *sa2v_nce_cur_state;   /* the register state of the 0x42D500 call in flight (x87 precision for the result caches) */
extern uint32_t sa2v_ncx_vw_st[4]; extern int sa2v_ncx_vw_mut;
extern int sa2v_nce_lfn;       /* run.cfg nce_lfn=: 1 = the constant-upload leaves 0x56E4D0 / 0x424480 are skipped when the front end already holds their values, 2 = verify */
extern int sa2v_nce_cup;       /* run.cfg nce_cup=: 1 = an unflagged 0x42E1E0 compact draw skips the guest draw chain (the front end's DrawPrimitiveUP method is called directly), 2 = verify the chain's guest writes */
extern int sa2v_nce_pass;      /* run.cfg nce_pass=1: unflagged calls consult the l730 memo too (mode NCE_PASS) */
extern int sa2v_nce_probe;     /* run.cfg nce_probe=: 0 compare the model's probe words at every use (default), 1 only at the first use per display pass */
extern int sa2v_nce_prob;      /* display passes a ready entry's hash must have matched before it is served (default 3) */

enum { NCE_NONE = 0, NCE_BUILD, NCE_SERVE, NCE_SHADOW, NCE_FALLBACK, NCE_PASS /* an unflagged call (CPU transform, nothing else wrong): the stock path runs, only the l730 memo is consulted (nce_l730 >= 1) */ };
struct nce_model;
typedef struct nce_ctx {
    uint8_t mode, vp_pending, verify, failed, fbits;
    uint16_t k, nst;                       /* strips matched so far (serve) / recorded (build) */
    uint16_t gk; uint8_t gdec, gpad;       /* leaf elision: the group (strip index) the decision belongs to, 0 run / 1 skip / 2 verify-run */
    uint64_t t0;                           /* cpu_sections: begin time (us) */
    uint32_t gsig, gfe, gmem;              /* the group's signature; verify: device-state digest and guest-cache digest before the leaves */
    uint32_t model, vlist, varr;
    struct nce_model *m;
    struct nce_bs *bs;                     /* build: strips recorded so far */
} nce_ctx;
extern nce_ctx *sa2v_nce_top;              /* the engaged call in flight on the owner thread, else NULL */

/* 0x42D500 (sa2v_native_ninja2.c): `inel` = 0 when eligible, else the reasons: 1 = no clip/light flag, 2 = display-list mode, 4 = a stock hook / config the engine does not support
 * (vtx_clip, cpk_e750 != 1, skin strip hook, ws sky, no compact draw), 8 = no polygon list. Returns bit 0 = a context was pushed
 * (pass the result to sa2v_nce_end), bit 1 = skip the vertex pass (the model is served). */
int  sa2v_nce_begin(const uint8_t *g, uint32_t model, int inel, uint32_t vlist, uint32_t varr);
void sa2v_nce_end(int tok);
/* the 0x42E750 hook (sa2v_chunkpkt_hook.c) */
int  sa2v_nce_strip(nce_ctx *c, uint32_t list, uint32_t cw, uint32_t uv16, uint32_t varr, uint32_t base, uint32_t off, sa2v_cpk_draw *d, sa2v_cpk_globals *gl, uint32_t *last_py);
void sa2v_nce_build_note(nce_ctx *c, const uint8_t *g, uint32_t list, uint32_t cw, uint32_t uv16, uint32_t varr, const sa2v_cpk_draw *d, const sa2v_cpk_globals *gl, uint32_t last_py);
void sa2v_nce_build_fail(nce_ctx *c);
void sa2v_nce_shadow_cmp(nce_ctx *c, uint32_t list, uint32_t cw, uint32_t uv16, uint32_t varr, const sa2v_cpk_draw *d, const sa2v_cpk_globals *gl, uint32_t last_py);
int  sa2v_nce_cmp(nce_ctx *c, uint32_t list, uint32_t cw, uint32_t uv16, uint32_t varr, uint32_t off, const sa2v_cpk_draw *d, const sa2v_cpk_globals *gl, uint32_t last_py);   /* mode 3: 1 equal */
void sa2v_nce_expand_kept(nce_ctx *c, uint8_t *dst);   /* host research: the expanded bytes of the strip just served (needs the kept copy) */
/* implemented in sa2v_native_ninja2.c (it owns the register / call machinery): run the vertex pass that serving skipped, once */
void sa2v_nce_vp_flush(void *state, void *memory, uint32_t esp_free);
/* Present (sa2v_d3d9.c): geometry built this frame goes into the blocks */
void sa2v_nce_frame(void);
/* Section timers. Host: rdtsc cycles, inclusive, always on (harness). Vita: run.cfg nce_prof=N (0 off): one 0x42D500 call in N is timed with sceKernelGetProcessTimeWide
 * (us, ~0.7 us a read, calibrated and printed by the NCEP lines); outside a sampled call every macro is one load + one branch. Ids (inclusive, per sampled call):
 *   0 vertex pass, 1 0x42E750 hook, 2 0x42D500 body, 3 polygon pass 0x42CAD0, 4 matrix block before, 5 matrix block after, 6 leaf 0x42C730, 7 0x42CA20, 8 0x42C4D0, 9 0x42C3F0,
 *   10 nce_begin, 11 model hash, 12 cull 0x41C740, 14 dl_obj compute, 15 dl_obj uploads, 16 leaf 0x56E4D0, 17 leaf 0x424480, 18-22 memo decision (4D0 CA20 3F0 56 4244),
 *   23-27 memo done (same order), 28 l730 decision, 29 l730 done, 30 nce_end, 31 nce_strip (serve match), 32 direct static draw (chain=1), 33 guest draw chain (set_pending + 0x41C620),
 *   34 cpk_build2 (stock strip build), 35 vp_flush, 36 vtx-job sync before a stock strip build, 37 nce_begin hash+probe (whole READY check),
 *   38 skin strip hook before a strip, 39 after, 41 gcall 0x42E1E0 (unflagged compact draw), 42 other strip drawers (0x42F2B0 / 42F3C0 / 42F0B0 / 42E910), 43 shadow-pass body (0x42CF30 + 41C070), 45-47 counts of chunks by class,
 *   44 vertex-job begin, 40 vertex-job flush, 48 vertex-job end, 49 / 50 / 51 twin branch for chunks < 10h / 10h-3Fh / strips (all inclusive), 52 poly prologue (0x42CAD0 entry .. before the loop),
 *   53 whole twin, 54 e750 hook entry .. serve decision,
 *   56 m_DrawPrimitiveUP entry .. the compact-draw take, 57 backend draw_up(_fill) call, 58 clear_dirty + unbind after it, 59 job post inside w_draw_up_fill, 60 put_state inside it, 61 whole w_draw_up_fill,
 *   (nce20, the stages of an NCX call) 62 ncx_begin, 63 ncx stale_call, 64 ncx_shd_begin (incl. the static shadow draw when served), 65 the display-list-mode vertex walker 0x42D270 (translated or its twin),
 *   66 shadow gather draw, 67 ncx_end, 68 l730 cache (lookup + replay), 69 ncx fastmatch, 70 static draw inside the UP method (the take path), 71 ncx_draw_up before the UP method (checks + register override),
 *   72 ncx_draw_up after it (restore), 73 kernel 0x42EF90, 74 kernel 0x42E520, 75 l3f0 cache (lookup + replay), 76 the 0x42E1E0 hook of an NCX strip from entry to the draw (prologue, 0x41C790) */
#define NCE_NT 96u
#if !defined(__arm__) && !defined(__vita__) && !defined(SA2V_NP_TEST)   /* (SA2V_NP_TEST: host unit test of the Vita profiler, tools/nce/np_test.c) */
extern uint64_t sa2v_nce_hostt[2 * NCE_NT];   /* [i] cycles, [NCE_NT + i] counts */
#include <x86intrin.h>
#define NCE_T0() const uint64_t nce_t0_ = __rdtsc()
#define NCE_T1(i) do { sa2v_nce_hostt[i] += __rdtsc() - nce_t0_; sa2v_nce_hostt[NCE_NT + (i)]++; } while (0)
#define NCE_CNT(i) ((void)0)
#define sa2v_np_begin() 0
#define sa2v_np_end(cat) ((void)(cat))
#else
#include "../platform/sa2v_tp.h"
extern int sa2v_nce_prof, sa2v_nce_prof_from;   /* run.cfg nce_prof=N: time one 0x42D500 call in N (0 = off); nce_prof_from=S: record from S seconds of process time */
extern int sa2v_np_on;               /* 1 only inside a sampled call, on the game thread */
extern uintptr_t sa2v_np_tp;         /* that thread's sa2v_self_tp() */
uint64_t sa2v_plat_mono_us(void);
void sa2v_np_add(unsigned id, uint64_t dt);
int  sa2v_np_begin(void);            /* 0x42D500 body entry: 1 = this call is sampled */
void sa2v_np_end(int cat);           /* body exit: cat 0 not eligible (no clip/light flag: CPU transform), 1 eligible + engine off, 2 served, 3 eligible + engine on but not served, 4 shadow pass ([1A55798]), 5 no polygon list (main pass), 6 cfg refusal,
                                      * 7 unflagged + served by NCX, 8 shadow pass + drawn by NCX (static or gather), 9 no polygon list in the shadow pass (vertex-only display-list-mode call) */
#define NCE_CNT(i) do { if (__builtin_expect(sa2v_np_on, 0) && sa2v_self_tp() == sa2v_np_tp) sa2v_np_add((i), 0); } while (0)   /* a count only (id 45 strip chunks, 46 chunks 10h-3Fh, 47 chunks < 10h) */
#define NCE_T0() const uint64_t nce_t0_ = (__builtin_expect(sa2v_np_on, 0) && sa2v_self_tp() == sa2v_np_tp) ? sa2v_plat_mono_us() : 0
#define NCE_T1(i) do { if (__builtin_expect(nce_t0_ != 0, 0)) sa2v_np_add((i), sa2v_plat_mono_us() - nce_t0_); } while (0)
#endif
/* ---- D1 (docs/NATIVE_S2.md section 11): run.cfg d1= 0 off / 1 replay / 2 verify. Render-only relaxation (Jast 2026-11-23, decision B): default off. */
#define D1_RS 210u      /* render states 0..209 */
#define D1_ST 2u        /* sampler stages */
#define D1_VA 4u        /* VS c4..c11 */
#define D1_VAN 8u
#define D1_VB 16u       /* VS c16..c163 (c164.. are the front end's own) */
#define D1_VBN 148u
#define D1_PN 32u       /* PS c0..c31 */
#define D1_MAXS 4u      /* strips per replayable model */
#define D1_PG 160u      /* PS c160..c163 (s.14: a rare leaf path uploads c160-162, found by the memo verify) */
#define D1_PGN 4u
typedef struct { uint32_t rs[D1_RS]; uint32_t tex[D1_ST]; uint32_t ss[D1_ST][16]; uint32_t decl, vs, ps, pad; float va[D1_VAN][4], vb[D1_VBN][4], pf[D1_PN][4], pg[D1_PGN][4]; } sa2v_d1_slots;
void sa2v_d3d9_d1_diff(const sa2v_d1_slots *ref, uint32_t *bits); uint32_t sa2v_d3d9_d1_getw(unsigned w); void sa2v_d3d9_d1_putw(const uint16_t *idx, const uint32_t *val, unsigned n);   /* s.14c sparse records */
extern int sa2v_d1_sparse, sa2v_d1_prof;
extern int sa2v_d1_acc_on; void sa2v_d3d9_d1_dbupd(const sa2v_d1_slots *ref, uint32_t *bits); void sa2v_d3d9_d1_dbreset(void);   /* s.14d */
int  sa2v_d3d9_d1_clean(void);   /* s.14: no material slot written since the last draw */
extern int sa2v_d1_mode, sa2v_d1_scope;   /* scope: set by objd's emitter templates around their one model draw call */
int  sa2v_d1_begin(uint8_t *g, uint32_t model);   /* the walker site of a served flagged 0x42D500 call: 0 = stock, 1 = replayed (no walker), 2 = stock + record, 3 = stock + verify */
void sa2v_d1_end(uint8_t *g, int tok);
int  sa2v_d1_set(int v);
void sa2v_d3d9_d1_get(sa2v_d1_slots *o); void sa2v_d3d9_d1_put(const sa2v_d1_slots *in);
void sa2v_d3d9_d1_putm(const sa2v_d1_slots *in, const sa2v_d1_slots *pm);   /* s.14: pm = words left alone */
int  sa2v_d3d9_d1_same(const sa2v_d1_slots *x, const sa2v_d1_slots *cm);    /* s.14: live slots == x except where cm != 0, compared in place */
extern int sa2v_d1_wide, sa2v_d1_ip, sa2v_d1_memo;
int  sa2v_d3d9_d1_ok(uint32_t blk, uint32_t *vs, uint32_t *ps, uint32_t *gen);
int  sa2v_d3d9_d1_draw(uint32_t blk, uint32_t gbase, uint32_t gstart, uint32_t nvtx, uint32_t nexp);
void sa2v_d3d9_d1_vsave(unsigned i); uint32_t sa2v_d3d9_d1_vcmp(unsigned i, uint32_t *idx);
int  sa2v_nce_leaf_dec(nce_ctx *c);              /* walker leaf sites: 1 = skip this leaf (decided once per strip group) */
int  sa2v_nce_lv_begin(nce_ctx *c);              /* nce_leaf=2: around a leaf that would have been skipped */
void sa2v_nce_lv_end(nce_ctx *c, unsigned which);   /* which: 0 0x42C4D0, 1 0x42C3F0, 2 0x42CA20 */
int  sa2v_nce_l730_dec(nce_ctx *c, uint32_t ebx);   /* 0x42C730 site: 1 = skip */
void sa2v_nce_l730_done(nce_ctx *c, int ran);       /* after the leaf ran (verify compare / footprint snapshot) */
enum { NCE_LM_4D0 = 0, NCE_LM_CA20, NCE_LM_3F0, NCE_LM_56, NCE_LM_4244, NCE_LM_N };
int  sa2v_nce_lm_dec(nce_ctx *c, unsigned which, uint32_t eax, uint32_t arg, const uint32_t *r4);   /* 1 = skip the leaf (inputs equal the last run's and its footprint still holds what it left) */
void sa2v_nce_lm_replay(uint8_t *g, unsigned which);                            /* after a skip: the stores the leaf makes that cannot be part of the footprint */
void sa2v_nce_lm_done(nce_ctx *c, unsigned which, const uint32_t *r4);                              /* after the leaf ran */
int  sa2v_nce_walk_ok(nce_ctx *c, uint32_t plist);   /* 1 = this served call's plist is inside the twin's grammar */
void sa2v_nce_walk_note(int ev_ok, int st_ok);        /* verify result */
void sa2v_nce_group_end(nce_ctx *c);             /* the 0x42E750 hook, right before the draw: verify compare */
void sa2v_nce_group_done(nce_ctx *c);            /* ... after the draw: the signature the next group is compared with */
void sa2v_nce_note_chain(int taken);
void sa2v_nce_note_chain_cmp(int ok);
void sa2v_nce_note_cup(int taken);
void sa2v_nce_note_cup_cmp(int ok);
void sa2v_nce_dump(void (*sink)(const char *));
void sa2v_nce_note_vp_flush(void);
void sa2v_nce_note_fallback_strip(void);
#endif
