/* Backend-call trace ("btrace"): records every sa2v_gfx_backend call exactly as the front end made it (the full state as
 * word-level diffs, every payload byte), and replays it into any backend with a state object that changes the same way.
 * Purpose: host proof that a backend wrapper (gxm/sa2v_gfx_thread.c) hands its inner backend byte-identical calls, on a
 * real game stream. Host runs: SA2V_GFX_TAP=file (".gz" = through gzip) makes sa2v_d3d9_attach wrap the backend with the
 * tap; SA2V_GFX_TAP_MAX_MB caps the file (default 200). Not used on the Vita. */
#ifndef SA2V_GFX_TAP_H
#define SA2V_GFX_TAP_H
#include "sa2v_d3d9.h"
#include "../native/sa2v_packet.h"
#include <stdio.h>

/* draw_packet (Phase 2 Stage 2a, H-B: the optional last entry of sa2v_gfx_backend). Rule for every wrapper here (tap, hash,
 * recorder): the wrapper offers draw_packet only when what it wraps can take one (forwarded with the INNER ctx), so a caller
 * that tests be.draw_packet != NULL (H-B rule R4) never sends a packet into a backend that would drop it. Kept as a switch
 * so the code can be built against a header without the entry (0). */
#ifndef SA2V_GFX_HAVE_DRAW_PACKET
#define SA2V_GFX_HAVE_DRAW_PACKET 1
#endif

enum { SA2V_TAP_DEV_CREATE = 1, SA2V_TAP_DEV_RESET, SA2V_TAP_DEV_DESTROY, SA2V_TAP_BEGIN, SA2V_TAP_END, SA2V_TAP_CLEAR, SA2V_TAP_DRAW,
       SA2V_TAP_DRAW_UP, SA2V_TAP_PRESENT, SA2V_TAP_RES_CREATE, SA2V_TAP_RES_UPDATE, SA2V_TAP_RES_DESTROY, SA2V_TAP_DRAW_PACKET, SA2V_TAP_KINDS };

/* the tap: forwards every call to `inner` after writing it to f; stops writing (not forwarding) after max_bytes */
sa2v_gfx_backend sa2v_gfx_tap_backend(const sa2v_gfx_backend *inner, FILE *f, uint64_t max_bytes);
/* install from the environment (SA2V_GFX_TAP, then SA2V_GFX_HASH below, each wrapping what is inside it); returns the backend
 * to use (inner itself when neither variable is set) */
sa2v_gfx_backend sa2v_gfx_tap_from_env(const sa2v_gfx_backend *inner);
void sa2v_gfx_tap_close(void);                 /* flush/close the env-installed tap file */

typedef struct { uint64_t calls, bytes; uint32_t by_kind[SA2V_TAP_KINDS], frames; int truncated, bad; } sa2v_tap_replay_stats;
/* replays up to max_calls calls (0 = all) into be; returns 0, or -1 for a malformed file (stats->bad) */
int sa2v_gfx_tap_replay(FILE *f, const sa2v_gfx_backend *be, uint64_t max_calls, sa2v_tap_replay_stats *rs);


/* ============================================================================================ resolved-state hash
 * (sa2v_gfx_record.c "hash mode"; docs/PHASE2_RENDER_PLAN.md section 4, docs/PHASE2_2A_CONTRACT.md table V)
 * A backend wrapper that, per draw (COM draw, UP draw or packet draw), hashes the RESOLVED inputs a backend uses: the
 * shader / declaration / stream / index / texture / target ids WITH a content generation per id (every resource_create,
 * resource_update, lent update and destroy of that id bumps it: a re-uploaded texture or a re-locked VB hashes differently),
 * all sampler and render states, the backend's model of the constant registers (COM draw: the front end's vsf/psf, which
 * the backend syncs; packet draw: the previous model + the record's delta runs), int/bool constants, the draw itself and
 * the UP bytes. One sa2v_hash_rec per draw (16 field hashes), so a COM-path run and a packet run of the same stream can be
 * compared draw by draw and the first mismatch named by field (tools/packet/hash_cmp.py, sa2v_gfx_hash_cmp).
 * A packet draw also gets a CONSIST bit set when the record disagrees with the front-end state it was handed (record ids
 * vs st, constant model vs st->vsf/psf after the delta, malformed delta): such a draw is wrong even if the hashes match.
 * Host: SA2V_GFX_HASH=file[.gz] (SA2V_GFX_HASH_FROM / _TO = frame window of per-draw records; frame records always). */
enum { SA2V_HF_DRAW = 0, SA2V_HF_VS, SA2V_HF_PS, SA2V_HF_DECL, SA2V_HF_STREAMS, SA2V_HF_INDICES, SA2V_HF_TEX, SA2V_HF_SAMP,
       SA2V_HF_RS, SA2V_HF_VSF, SA2V_HF_PSF, SA2V_HF_INTBOOL, SA2V_HF_TARGET, SA2V_HF_UPDATA, SA2V_HF_PIPEKEY, SA2V_HF_CONSIST,
       SA2V_HF_N };
extern const char *const sa2v_hash_field_names[SA2V_HF_N];
enum { SA2V_HK_DRAW = 1, SA2V_HK_DRAW_UP = 2, SA2V_HK_PACKET = 3 };
/* CONSIST bits (packet draws only) */
enum { SA2V_HC_VS = 1, SA2V_HC_PS = 2, SA2V_HC_DECL = 4, SA2V_HC_STREAM0 = 8, SA2V_HC_TEX = 16, SA2V_HC_VSF = 32, SA2V_HC_PSF = 64,
       SA2V_HC_DELTA = 128, SA2V_HC_NTEX = 256, SA2V_HC_PIPEKEY = 512 };
#define SA2V_HASH_TAG_DRAW  0x57524448u    /* "HDRW" */
#define SA2V_HASH_TAG_FRAME 0x4D524648u    /* "HFRM": f[0] = draws in the frame, f[1] = digest of its draw records, f[2] = packets */
typedef struct { uint32_t tag, frame, index, kind; uint32_t f[SA2V_HF_N]; } sa2v_hash_rec;     /* 80 bytes, host order */

typedef struct sa2v_gfx_hash {
    sa2v_gfx_backend inner;                 /* forwarded to (entries may be NULL) */
    int capture_only;                       /* 1: draws / clears / presents are hashed but NOT forwarded (verify mode);
                                             *    resource events are always forwarded (and counted in res_events) */
    int (*sink)(void *ctx, const void *p, uint32_t n); void *sink_ctx;     /* records (NULL = keep only `last`) */
    uint32_t from_frame, to_frame;          /* per-draw records only for frames in [from, to] */
    uint32_t frame, index, frame_packets;   /* current frame (Presents seen) / draw index inside it */
    uint32_t frame_digest;
    /* optional: the packed pipeline key of a front-end state (H-A's packing): COM draws hash pipe_key_of(st), packet draws
     * r->pipe_key (and CONSIST gets SA2V_HC_PIPEKEY when pipe_key_of(st) != r->pipe_key). NULL: field 0 for both */
    uint32_t (*pipe_key_of)(void *ctx, const sa2v_gfx_state *st); void *pipe_key_ctx;
    /* optional: the generation the BACKEND resolves for an id at apply time (e.g. GXM Res->gen); `own` = this wrapper's
     * event generation. NULL = own. Used for textures, VBs, IBs, declarations and shaders. */
    uint32_t (*gen_of)(void *ctx, int packet, uint32_t id, uint32_t own); void *gen_ctx;
    uint32_t ev;                            /* resource event counter */
    uint32_t gen[SA2V_COM_MAX_OBJ + 2u];    /* per id (object index + 1): ev at its last create / update / destroy */
    float vsf[SA2V_GFX_VS_F][4], psf[SA2V_GFX_PS_F][4];    /* the backend's constant registers (model) */
    sa2v_hash_rec last;                     /* the last draw's record */
    uint32_t draws, packets, consist_bad, res_events, failed;
} sa2v_gfx_hash;
/* h is caller memory (~ 25 KB; calloc it); inner may be NULL (nothing forwarded). Writes nothing until the first record. */
void sa2v_gfx_hash_init(sa2v_gfx_hash *h, const sa2v_gfx_backend *inner, int (*sink)(void *, const void *, uint32_t), void *sink_ctx);
sa2v_gfx_backend sa2v_gfx_hash_backend(sa2v_gfx_hash *h);       /* the wrapper (ctx = h); h outlives it. It has draw_packet when
                                                                  * the inner has one, or capture_only is set, or there is no inner
                                                                  * draw at all (pure hashing: tests, btrace_hash) */
/* the draw_packet handler (H-B's signature); ctx = the sa2v_gfx_hash. Forwards to inner.draw_packet when that exists. */
void sa2v_gfx_hash_draw_packet(void *ctx, const sa2v_gfx_state *st, const sa2v_pkt_record *r, const void *delta, uint32_t delta_bytes);
/* bitmask of the fields (1 << SA2V_HF_*) in which two draw records differ (tag / frame / index / kind are not compared) */
uint32_t sa2v_gfx_hash_cmp(const sa2v_hash_rec *a, const sa2v_hash_rec *b);
/* "VSF,TEX" style list of the fields in mask into buf; returns buf */
const char *sa2v_gfx_hash_fields(uint32_t mask, char *buf, unsigned n);
/* host: SA2V_GFX_HASH=file[.gz] wraps inner (called by sa2v_gfx_tap_from_env) */
sa2v_gfx_backend sa2v_gfx_hash_from_env(const sa2v_gfx_backend *inner);
void sa2v_gfx_hash_close(void);
extern sa2v_gfx_backend (*sa2v_gfx_tap_hash_env)(const sa2v_gfx_backend *inner);   /* set by sa2v_gfx_record.c (host) */

/* ============================================================================================ front-end coherence (C1-C5)
 * Snapshot of everything a draw can change in the D3D9 front end: sa2v_d3d9.st (incl. every dirty mask and the constant
 * shadows), the stats, res_gen, the deferred-release queue and per-object zombie / live flags and refcounts; plus up to
 * SA2V_FE_EXTRA caller regions (e.g. H-A's rt_epoch, chunkdraw counters). Compare names the first differing field and its
 * contract class (C1 state, C2 dirty masks, C3 refcounts / release queue, C4 stats, C5 shader constants). */
#define SA2V_FE_EXTRA 4u
#define SA2V_FE_EXTRA_BYTES 256u
typedef struct { void *p; uint32_t n; const char *name; } sa2v_fe_region;
typedef struct {
    sa2v_gfx_state st;
    sa2v_d3d9_stats stats;
    uint32_t res_gen, nzq, nobjs;
    uint16_t zq[SA2V_COM_MAX_OBJ];
    uint8_t  zombie[SA2V_COM_MAX_OBJ], live[SA2V_COM_MAX_OBJ];
    uint32_t refs[SA2V_COM_MAX_OBJ];
    uint32_t nextra; uint8_t extra[SA2V_FE_EXTRA][SA2V_FE_EXTRA_BYTES];
} sa2v_fe_snap;                                            /* ~ 45 KB: heap or static, never the stack */
void sa2v_fe_snap_take(const sa2v_d3d9 *d, sa2v_fe_snap *s, const sa2v_fe_region *x, unsigned nx);
/* restores what sa2v_fe_snap_take took; returns 0, or -1 when it cannot (objects were created or destroyed meanwhile) */
int  sa2v_fe_snap_restore(sa2v_d3d9 *d, const sa2v_fe_snap *s, const sa2v_fe_region *x, unsigned nx);
/* 0 = byte-identical; else the contract class 1..5 (C1..C5) of the first difference (6 = an extra region), named in why */
int  sa2v_fe_snap_cmp(const sa2v_fe_snap *com, const sa2v_fe_snap *pkt, const sa2v_fe_region *x, unsigned nx, char *why, unsigned whyn);

/* Verify one draw both ways from the same front-end snapshot: S0 = snapshot; run A (captured: its backend calls go to a
 * hash backend in capture_only mode, nothing reaches the real backend except resource events); restore S0; run B live
 * (through a forwarding hash wrapper around the real backend); compare the two after-snapshots (C1-C5) and the two draw
 * records. order 0: A = packet path, B = COM path (the frame is drawn by the COM path: safest); order 1: A = COM, B =
 * packet (exercises the backend's draw_packet on the device). The callbacks run the draw with whatever backend is in d->be
 * (the packet path must call d->be.draw_packet / sa2v_gfx_hash_draw_packet through d->be.ctx). Chunkdraw-internal state the
 * two runs change (memo, packet table) is the caller's: pass it as extra regions or keep the runs idempotent.
 * Returns 0 coherent, 1..5 first differing C class, 6 extra region, 7 resolved-state hash differs (fields in hash_diff),
 * 8 the packet draw had CONSIST bits, -1 not verifiable (objects created / destroyed in run A, or out of memory). */
typedef struct {
    int result;
    char why[192];
    uint32_t hash_diff;                    /* sa2v_gfx_hash_cmp(com, pkt) */
    sa2v_hash_rec com, pkt;                /* the two draw records (index = draws in that run) */
    uint32_t com_draws, pkt_draws;         /* draws each run issued (a packet hit must issue exactly what the COM path does) */
} sa2v_fe_verify_out;
int sa2v_fe_verify_draw(sa2v_d3d9 *d, void (*com_draw)(void *), void (*pkt_draw)(void *), void *ctx, int order,
                        const sa2v_fe_region *x, unsigned nx, sa2v_fe_verify_out *out);

#endif
