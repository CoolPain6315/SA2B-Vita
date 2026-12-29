/* sa2v_ncx.h: NCX, the native path for the CPU-transformed ("unflagged") chunk models (branch native-chunk, 2026-11-23; docs/NCE_20261121.md section 21).
 *
 * What the stock path does for a model drawn without the clip/light flag [0x1A55844] (the player's nodes through 0x42E660, a few stage objects): the vertex pass
 * 0x42D190 multiplies every type-29h vertex (position + normal) by the current matrix on the CPU into the slot array, the strip drawer 0x42E1E0 gathers
 * {slot position, slot normal, u, v} per corner (compact: unique vertices + indices) and uploads them as a DrawPrimitiveUP; the universal vertex shader then multiplies
 * by c0-3 / c12-14, which hold the identity for these draws.
 *
 * Piece 1 (run.cfg ncx=0/1/2, default 0; live for ab_live): for a RIGID model (vertex list = type-29h chunks only, every strip slot its own) whose data is static
 * (hash per display pass + probes, probation, as NCE) the strip geometry is kept once in MODEL space in a static GXM block (stride 32, the stock declaration) and each
 * 0x42E1E0 strip becomes one indexed draw from it with the node matrix in VS c0-2 / c12-14 for that draw (sa2v_d3d9_ncx_draw_up: the conditions under which that
 * equals the stock draw are checked per draw there; any refusal = the stock draw). The CPU vertex pass still runs (jobs): every other reader of the slot array sees
 * stock data; skipping it is piece 2 (needs stale-slot tracking).
 * ncx=2 (verify): the stock path draws; every strip that would be served is compared with the stock compact draw: indices and UV bytes exact, position and normal
 * recomputed as float32 matrix x model vertex against the CPU-transformed bytes (relative error; NCX line: verify ok / bad / max rel).
 * Host census (SA2V_NCX_CENSUS=1): what the 0x42D500 calls are by transform class (NCXC lines). */
#ifndef SA2V_NCX_H
#define SA2V_NCX_H
#include <stdint.h>
#include "sa2v_chunkpkt.h"
extern int sa2v_ncx_mode;        /* run.cfg ncx=: 0 off, 1 serve, 2 verify */
extern int sa2v_ncx_prob;        /* display passes a ready model's hash must have matched before it is served (default 3) */
enum { NCX_NONE = 0, NCX_LEARN, NCX_SERVE, NCX_VERIFY };
extern int sa2v_ncx_vskip;       /* run.cfg ncx_vskip=: piece 2: 0 off, 1 = a served call skips its CPU vertex pass (stale-slot tracking below), 2 = verify (nothing is skipped; the tracking runs as if, and every
                                  * materialisation is a compare of the kernel's output with the stock bytes in the slots, plus all live ranges at every Present) */
extern unsigned sa2v_ncx_nstale; /* live stale ranges (slots whose CPU transform was skipped): while nonzero every 0x42D500 call reports to sa2v_ncx_stale_call */
typedef struct ncx_ctx { uint8_t mode, failed, retry, skipped, remat, k750; uint16_t k; struct ncx_model *m; float mtx[12]; uint8_t f29; } ncx_ctx;   /* f29: a FLAGGED call (ncx_f29): the stock vertices are the model-space bytes, drawn with no matrix override */
#define NCX_M12(c) ((c)->f29 ? (const float *)0 : (c)->mtx)   /* the matrix sa2v_d3d9_ncx_draw_up overrides c0-2 / c12-14 with; NULL = none (ncx_f29) */   /* skipped: this call's vertex pass was not run; remat: its slots were written late (rebuild a compact draw built before) */
extern ncx_ctx *sa2v_ncx_top;    /* the engaged unflagged 0x42D500 call in flight, else NULL */
/* 0x42D500 (sa2v_native_ninja2.c), an unflagged normal-mode call with a vertex list and a polygon list, after the matrix push: returns 1 when a context was pushed (then call sa2v_ncx_end) */
int  sa2v_ncx_begin(const uint8_t *g, uint32_t model, uint32_t vlist, uint32_t varr, const void *state);   /* bit 0 = pushed, bit 1 = skip the vertex pass */
int  sa2v_ncx_try_serve(const uint8_t *g, uint32_t model, uint32_t vlist, uint32_t varr, const void *state, int f29);
void sa2v_ncx_abort_serve(void);
/* run.cfg ncx_f29=0/1 (default 0, live; ce60-f29, docs/RV2F_GAP.md (A)): NCX also engages FLAGGED (clip/light flag [0x1A55844] set), non-display-list 0x42D500 calls of rigid type-29h models
 * that NCE did not take (NCE's vlist_scan takes type 23h only). Their vertex pass 0x42D190 -> 0x42E440 runs in COPY mode (the slot = the vertex chunk's 6 dwords, +18h = -1), the polygon pass sends the
 * strips to 0x42E1E0 and VS c0-3 already hold the model matrix (dl_obj): NCX's static model-space block drawn with NO constant override is the stock draw byte for byte. Same entries as the unflagged
 * calls (model space either way). ncx=2 verifies these strips' vertex bytes EXACTLY (NCXF29 line). With ncx_vskip the copy pass is skipped (stale kind "copy": late write = the copy). */
extern int sa2v_ncx_f29;
int  sa2v_ncx_begin_f29(const uint8_t *g, uint32_t model, uint32_t vlist, uint32_t varr, const void *state);   /* as sa2v_ncx_begin, for a flagged call (ctx f29 = 1) */
/* piece 2: a 0x42D500 call that runs its stock vertex pass / polygon pass while stale ranges exist (not a call NCX or NCE serves): its slot writes trim the ranges, the slots it reads are materialised first.
 * kind 0 normal, 1 display-list mode (everything live is materialised: that pass writes positions only) */
void sa2v_ncx_stale_call(uint8_t *g, uint32_t model, int kind);
void sa2v_ncx_end(void);
void sa2v_ncx_other_drawer(void);   /* the walker: a strip chunk of the call in flight goes to another drawer than the plain 0x42E1E0 */
/* the 0x42E1E0 hook (sa2v_chunkpkt_hook.c), after a successful sa2v_cpk_build2:
 * learn / verify: record or compare; serve: 1 = *d now names the static geometry (gpu / gbase / gstart) and the strip may be drawn with sa2v_d3d9_ncx_draw_up */
void sa2v_ncx_note(ncx_ctx *c, const uint8_t *g, const sa2v_cpk_in *in, const sa2v_cpk_draw *d, const sa2v_cpk_globals *gl);
/* run.cfg ncx_fast=0/1 (live): a strip about to be served does not run the compact build (topology cache lookup) at all: the draw and the guest values it would return come from the entry
 * (recorded at learning, re-checked against every build in ncx=2). 1 = *d / *gl filled and the strip counted as matched; 0 = the normal path */
extern int sa2v_ncx_fast;
/* run.cfg ncx_t23=0/1 (default 0; read when a model is first seen, so set it at boot): rigid models whose vertex list is type-23h chunks only (position + a colour dword, no normal; CPU-transformed by
 * 0x42ECD0, drawn by the 0x42E750 strip drawer as 24-byte vertices {position, dword, u, v}) are learned and served like the type-29h ones: static model-space geometry (stride 24) + the node matrix in
 * VS c0-2 for the draw. Their CPU vertex pass always runs (it sets [0x19346DC]; ncx_vskip does not apply), the shadow pieces do not apply. Needs cpk_e750=1. k750 in the context = such a call.
 * ncx=2 verifies them as the others (index, dword and UV bytes exact, position recomputed). docs/NCXCOV_20261205.md */
extern int sa2v_ncx_t23;
/* run.cfg ncx_40=0/1 (default 0; read when a model is learned, so set it at boot; ce60-ncx40, docs/NCX40_20261205.md): the type-40h strips (no UV: entries = slot index + skipped words) of a
 * rigid type-29h model, drawn stock by 0x42F2B0 (the route when [0x19346DC] bit 1 is clear; cpk_slot kind 2: 24-byte vertices = the slot's position + normal), are learned and served like the
 * 0x42E1E0 strips: static model-space {position, normal} (stride 24, the vertex chunk's own bytes) + the node matrix in VS c0-2 / c12-14. Env-mapped ones (strip flag 40h: 0x56E4D0 / 0x424480
 * upload the texgen matrix c160-162; texgen selector c140.x < 2 reads the RAW normal / position) are drawn with c160-162 composed with the node matrix for the draw (front end, as the c164-182
 * projections). The leaves before the drawer stay live. Needs chunk_strip=1 and cpk_slot=1 (else the strip leaves the engine as before). ncx=2 verifies them as the others. */
extern int sa2v_ncx_40;
int  sa2v_ncx_k40_ok(void);       /* the walker: the call in flight is a type-29h one whose 40h strips this key may serve (0 = the strip leaves the engine as before) */
extern int sa2v_d3d9_ncx_k40;
void sa2v_ncx_k40_chain(const uint8_t *g, uint32_t w, uint32_t decl, int phase);   /* ncx=2: phase 0 before the stock 0x41C620 chain of a would-be-served 40h strip, 1 after: its guest effects (render globals, wrapper, ...) = the replay? (NCX40 chain ok / bad) */     /* (sa2v_d3d9.c) set by the 0x42F2B0 NCX path around sa2v_d3d9_ncx_draw_up: the stride-24 draw is {position, normal} and texgen may be composed */
int  sa2v_ncx_fastmatch(ncx_ctx *c, const uint8_t *g, const sa2v_cpk_in *in, uint32_t vsize, sa2v_cpk_draw *d, sa2v_cpk_globals *gl);
int  sa2v_ncx_match(ncx_ctx *c, const sa2v_cpk_in *in, sa2v_cpk_draw *d);
void sa2v_ncx_served(ncx_ctx *c, int drawn, uint32_t why);
/* piece 3 (run.cfg ncx_shd=0/1/2): the shadow pass (display-list mode, [0x1A55798] != 0) of a rigid model the main pass already serves. Stock: 0x42D270 transforms the positions on the CPU (inline),
 * the translated walker 0x42CF30 expands every strip corner's position into the UP buffer, 0x41C070 draws it. Served: one indexed draw of model-space positions from a static block (stride 12) with the
 * current matrix in VS c0-2 (the shadow VS 4d21c49ddd99 is position x c0-3 x c8-11 only), then the guest cells those three leave (learned from a stock call, see sa2v_ncx.c). The geometry (index per
 * expanded vertex) is learned by matching the stock expansion against the slots, keyed by the polygon list's structure + the walker's flag globals.
 * sa2v_ncx_shd_begin: 0 = stock, nothing to do; 1 = stock, call _mid after 0x42CF30 and _end after 0x41C070 (learn / verify); 2 = served (skip 0x42CF30 and 0x41C070); 6 = served and the vertex pass too */
extern int sa2v_ncx_shd;
int  sa2v_ncx_shd_begin(uint8_t *g, uint32_t model, uint32_t vlist, uint32_t varr, const void *state);
/* piece 4 (same key): every other shadow-pass call with a polygon list (weighted slots, deformer models, models the main pass does not serve): sa2v_ncx_shd_begin returns 8 = run the stock vertex pass,
 * then sa2v_ncx_shd_gdraw replaces the walker + 0x41C070 by one indexed UP draw of the slot positions (bit-identical vertex data; 0 = not done: run the stock pair) */
int  sa2v_ncx_shd_gdraw(uint8_t *g);
void sa2v_ncx_shd_pre(uint8_t *g);    /* (return 1 only) right before the stock 0x42CF30: the gather learn tags the slots */
int  sa2v_d3d9_ncx_shd_up(const uint8_t *vtx, uint32_t nvtx, const uint16_t *idx, uint32_t nexp, uint32_t decl_addr, int set_decl);
void sa2v_ncx_shd_mid(uint8_t *g);
void sa2v_ncx_shd_end(uint8_t *g);
int  sa2v_d3d9_ncx_shd_draw(const void *cd, uint32_t decl_addr, int set_decl, const float *m12, int dry, uint32_t *why);
void sa2v_ncx_frame(void);          /* Present: staged geometry goes into the blocks */
void sa2v_ncx_invalidate_models(void); /* Live costume swap: clear NCX entries and stale refs */
void sa2v_ncx_dump(void (*sink)(const char *));
int  sa2v_d3d9_ncx_draw_up(const void *cd, uint32_t decl_addr, int set_decl, const float *m12, int dry, uint32_t *why);
#ifndef __arm__
extern unsigned sa2v_ncx_od_why;   /* census: why the next sa2v_ncx_other_drawer call happens (0 = the compact build refused, 0x100|type = strip chunk type, 2 = flag 40h, 3 = 0x42E750 route, 4 = skin hook, 6 = nested call) */
extern int sa2v_ncx_census_on;   /* -1 unknown, 0 off, 1 on (env SA2V_NCX_CENSUS) */
void sa2v_ncx_census(const uint8_t *g, uint32_t model, uint32_t ret, int flag, int dlmode);
void sa2v_ncx_census_frame(void);
#endif
/* run.cfg ncx_ovf= (p2-ncxov 2026-12-10, docs/P2_NCX_OVERHEAD_20261210.md; default 0, bitmask; the name ncx_fast= is the older compact-build skip above): exact fast paths of the
 * per-call bookkeeping of ncx_begin. 1 = model_hash with prefetch (same value), 8 = verify (both hashes, the stock one decides; NCXFAST line: mismatches N). Code at the end of sa2v_ncx.c. */
extern int sa2v_ncx_ovf;
enum { NCX_OVF_HASH = 1, NCX_OVF_VERIFY = 8 };
extern uint32_t sa2v_ncx_ovf_st[16];   /* [0] fast hashes, [1] verify ok, [2] mismatches */
void sa2v_ncx_ov_dump(void (*sink)(const char *));   /* NCXFAST line */
#endif
