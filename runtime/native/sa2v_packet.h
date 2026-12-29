/* sa2v_packet.h: Phase 2 Stage 2a CONTRACT — compiled mesh-set packets for the land-table opaque draws
 * (docs/PHASE2_RENDER_PLAN.md sections 3, 8, 10; rules and flip tests: docs/PHASE2_2A_CONTRACT.md). Lead, 2026-10-28.
 *
 * A packet is everything the COM path derives for ONE opaque GC mesh set drawn by the native 0x42BED0 (chunkdraw, the
 * 0x42BDB0 parameter-list apply + 0x41BAD0 declaration + 0x41C9B0 cache hit + 0x41BE30 replay), resolved once and reused
 * while every validity field below still matches. Built on main (H-A, sa2v_chunkdraw.c), copied BY VALUE into the GXM
 * submission ring as one draw_packet record (H-B, sa2v_gfx_thread.c / sa2v_gfx_gxm.c), verified by H-C.
 *
 * Switch: chunkdraw bit CDW_PACKET (65536; 32768 is CDW_DLNAT; 131072 = CDW_CHUNKPKT, H-D stage 2c; run.cfg chunkdraw=N), default off. Off = not one extra instruction on the
 * COM path (only the existing mode test); the off-cost is measured on the Vita before anything else (rule P0).
 *
 * Hard rules (any change to this header goes through the lead; helpers propose, the lead edits):
 *   P1 A packet never names a guest pointer it dereferences later: guest addresses are KEYS only.
 *   P2 A packet never spans a render-target / depth-stencil change: rt_epoch is part of validity.
 *   P3 Every validity field is checked on every use (one compare each, all in the 32-byte validity block); any mismatch
 *      rebuilds the packet through the COM path in the same call (the rebuild draw IS the COM draw: no frame drops).
 *   P4 After a packet draw the D3D9 front end (sa2v_d3d9: st, refcounts, dirty bits, stats that the game can observe)
 *      equals what the COM path would have left (rule C1-C5 in the contract doc), verified per draw by H-C.
 *   P5 Anything the packet cannot express (UP draws, indexed draws, a set touching a state outside the key, a fog /
 *      texture-matrix / stencil state not in the key, more than SA2V_PKT_TEX stages, more than SA2V_PKT_LANES constant
 *      lanes) is NOT packeted: the set stays on the COM path (counted in sa2v_pkt_stats.refused_*).
 *   P6 Packets are built and validated on main only; the GXM thread receives copies and never reads the packet table.
 */
#ifndef SA2V_PACKET_H
#define SA2V_PACKET_H
#include <stdint.h>

#define SA2V_PKT_VERSION 1u
#define SA2V_PKT_TEX     4u    /* texture stages a packet may bind (City Escape land table: <= 2 VERIFIED? -> H-A census) */
#define SA2V_PKT_LANES   16u   /* constant lane runs (start, count, source) per packet */
#define CDW_PACKET       65536 /* chunkdraw bit (sa2v_chunkdraw.c), needs CDW_GC | CDW_MEMO | CDW_NODETAB | CDW_KEYTAB */

/* ---------------------------------------------------------------------------------------------- validity (32 bytes)
 * Each field names exactly one invalidation source (contract doc, table V). All must equal the live values at use. */
typedef struct {
    uint32_t res_gen;        /* V1 sa2v_d3d9.res_gen: bumped on destroy of ANY resource kind the packet can name
                              *    (texture, cube, volume, VB, IB, decl, VS, PS; H-A extends today's bump, which misses
                              *    IB / VS / PS) and on device reset: id reuse can never alias */
    uint32_t map_epoch;      /* V2 cdw_map_epoch: bumped by the 0x41C150 converted-list cache clear (the cached VB draws
                              *    and node addresses die with it) */
    uint32_t plist_hash;     /* V3 hash of the mesh set's parameter-list bytes (all entries 0x42BDB0 reads) AND of every
                              *    global word its handlers read (table V row V3: material / texture-list selection,
                              *    texture animation index, blend / alpha / cull globals) */
    uint32_t tex_bind_gen;   /* V4 sum-free generation of the game texture lists the set's texture handler resolves
                              *    through (texlist pointer + its entry ids): texture animation that swaps the texture id */
    uint32_t rt_epoch;       /* V5 identity of the bound targets (P-C1): a hash of st.rt[0..3] + st.ds ids and the device
                              *    reset count, recomputed by the front end when SetRenderTarget / SetDepthStencilSurface /
                              *    Reset change them (NOT bumped by BeginScene: a packet survives frames while its targets
                              *    stay bound; it is still never used across a target change, rule P2) */
    uint32_t shader_gen;     /* V6 the game's current shader selection (VS/PS object ids + variant key from the renderer
                              *    tier globals); covers lighting-mode switches that change shaders, not constants */
    uint32_t node_stamp;     /* V7 0x41C790's stamp of the converted node, checked against the node key: a node rebuilt
                              *    at the same address (after a free + realloc) is a different node */
    uint32_t key_dl;         /* the mesh set's GX display-list guest address (KEY only, P1) */
} sa2v_pkt_valid;

/* ---------------------------------------------------------------------------------------------- resolved state */
typedef struct { uint8_t stage, pad; uint16_t sampler_key; uint32_t tex_id; } sa2v_pkt_tex;   /* tex_id = FE id */

/* Constant plan: which VS/PS float registers the COM path would have written for this set, and where the values come
 * from at DRAW time. Values are never cached for per-frame or per-draw sources (lighting, matrices, UV scroll, morph
 * weights): the lane is re-read from the live source on every use and only changed lanes go to the backend (delta). */
enum { SA2V_LANE_STATIC = 0,   /* constant for the packet's life (material colour from the parameter list: covered by V3) */
       SA2V_LANE_FRAME  = 1,   /* written once per frame by the game (lights, ambient, fog colour, view/projection) */
       SA2V_LANE_DRAW   = 2 }; /* per draw (model / model-view matrix, UV scroll matrix, morph / skin weights) */
typedef struct { uint8_t ps, src_kind; uint16_t reg; uint16_t count; uint16_t src_off; } sa2v_pkt_lane;
/*   src_off: STATIC: offset into sa2v_pkt.static_f; FRAME / DRAW: index of the live source in the chunkdraw source table
 *   (H-A defines the table; each entry = how the COM path computed the value; the packet stores the index, never a pointer) */

typedef struct {
    sa2v_pkt_valid v;                    /* 32 B */
    uint32_t decl_id, vb_id, vb_offset, vb_stride;   /* FE ids (object index + 1) */
    uint32_t vs_id, ps_id;
    uint32_t pipe_key;                   /* blend src/dst/op, alpha test func/ref, z enable/write/func, cull, colour mask:
                                          * the render states the set's handlers write, packed; full values in rs_post */
    uint32_t prim, start, count;         /* DrawPrimitive (non-indexed: P5); merged node draw = one entry */
    uint8_t  ntex, nlanes, nrs, flags;
    sa2v_pkt_tex  tex[SA2V_PKT_TEX];
    sa2v_pkt_lane lane[SA2V_PKT_LANES];
    /* front-end post-state (P4): the LAST value of every render / sampler state the COM path set for this set, in the
     * order of first write, so the front end can be left exactly as the COM path leaves it */
    struct { uint16_t state; uint16_t pad; uint32_t value; } rs_post[24];
    struct { uint8_t stage, type; uint16_t pad; uint32_t value; } ss_post[16];
    uint8_t  nss;
    float    static_f[32][4];            /* STATIC lane values */
    uint32_t built_frame, uses;          /* diagnostics only (never part of validity) */
} sa2v_pkt;

/* ---------------------------------------------------------------------------------------------- ring record (H-B)
 * One record per packet draw, by value, 64-128 B + delta lanes. The backend resolves ids to its own objects (shader
 * programs, textures, VB storage) through its per-id tables AT APPLY TIME (a VB locked with DISCARD or a texture
 * re-uploaded / lent between uses is drawn with its current storage: content changes never need invalidation). */
typedef struct sa2v_pkt_record {     /* tagged so sa2v_d3d9.h can forward-declare it (P-B1) */
    uint32_t pipe_cache;                 /* a stable small nonzero integer per packet (packet table index + 1); the backend
                                          * uses pipe_cache & 1023 as a slot checked against the full state key, so
                                          * collisions and reuse are safe; 0 = no slot (resolve from vs/ps/decl/pipe_key) */
    uint32_t vs_id, ps_id, decl_id, vb_id, vb_offset, vb_stride, pipe_key;
    uint32_t prim, start, count;
    uint8_t  ntex, ndelta_vs, ndelta_ps, pad;
    sa2v_pkt_tex tex[SA2V_PKT_TEX];
    /* followed by ndelta_vs + ndelta_ps runs (P-B2, enforced by sa2v_pkt_delta_check; a bad blob refuses the draw):
     * { uint16_t reg, count; float v[count][4]; }, VS runs first then PS runs, 4-byte aligned, count >= 1,
     * reg + count <= 256, no register twice within the VS runs nor within the PS runs. `count` of the record is the
     * DrawPrimitive PrimitiveCount (not vertices). The caller may reuse its delta buffer once draw_packet returns.
     * Caller rules R1-R6 (work/phase2/hb/RESULT.md): `st` already holds every field the record names (no dirty bits
     * needed, R5), clear_dirty after the call as after draw, call only when be.draw_packet != NULL. */
} sa2v_pkt_record;

typedef struct {
    uint32_t built, used, rebuilt[8];     /* rebuilt[k] = invalidations by validity field k (V1..V7, 0 = first build) */
    uint32_t refused_up, refused_indexed, refused_state, refused_tex, refused_lanes, refused_other;
    uint32_t coherence_checks, coherence_bad;   /* H-C verify mode (diagnostic builds only) */
} sa2v_pkt_stats;
extern sa2v_pkt_stats sa2v_pkt_stats_g;

#endif
