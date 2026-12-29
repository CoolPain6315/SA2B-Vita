/* Direct3D 9 front end for the sa2v runtime: guest-visible COM objects (IDirect3D9, IDirect3DDevice9 and the resources),
 * a state shadow with compare-and-set dirty bits, and a backend interface (sa2v_gfx_backend).
 *
 * Design (evidence/gxm-plan-01/REPORT.md): the game's D3D9 calls land here through the COM thunk mechanism
 * (runtime/com/sa2v_com.h); this layer owns the *shadow* (render/sampler states, textures, streams, shaders, constants,
 * targets), skips redundant sets, keeps lockable resource stores in the guest heap, and hands a backend only what a
 * draw needs: `draw(state, draw)` with dirty masks. Three backends exist or are planned:
 *   - sa2v_gfx_null_backend: counts and discards (host tests, bring-up);
 *   - sa2v_gfx_record_*: writes the OpenSA2 `sa2-d3d9-stream/v1` format (one SA2S_CALL per COM call, D3DX records,
 *     FRAME at Present), readable by tools/census/stream_draws.py;
 *   - the GXM backend (later; poc/gxm-replay) implements begin/end_scene, clear, draw, draw_up, present and
 *     resource_create/update/destroy only.
 *
 * Ported from / checked against OpenSA2 (GPL-3.0, (C) 2026 kittycache): runtime/sa2_d3d9.c (method table, argument counts,
 * texture/lock/D3DX rules, CTAB handling) and host/sa2_stream.h (the stream format). Argument counts were verified there
 * against the image's call sites; a wrong count drifts the guest stack, so every slot of every table carries its count and
 * a slot without a handler traps by name instead of guessing.
 *
 * Plain C99, no host malloc, no threads (the runtime runs one guest thread at a time). Guest memory goes through
 * sa2v_rt helpers; variable-size payloads (lock stores, shader tokens, declarations) live in the guest heap.
 */
#ifndef SA2V_D3D9_H
#define SA2V_D3D9_H
#define SA2V_D3D9_H_PASS1   /* first pass through this file (see the front-end job section at the end) */

#include "sa2v_com.h"
#include "../native/sa2v_packet.h"      /* sa2v_pkt_record (draw_packet); relative: the d3d9/gxm builds do not add -Inative */
#include "sa2v_gfx_fill.h"                /* sa2v_gfx_fill (draw_up_fill: deferred vertex jobs) */

#ifdef __cplusplus
extern "C" {
#endif

/* ----------------------------------------------------------------------------------------- HRESULTs */
#define SA2V_D3D_OK                 0u
#define SA2V_D3DERR_INVALIDCALL     0x8876086Cu
#define SA2V_D3DERR_NOTAVAILABLE    0x8876086Au
#define SA2V_D3DERR_OUTOFVIDEOMEMORY 0x8876017Cu
#define SA2V_D3DERR_WASSTILLDRAWING 0x8876021Cu
#define SA2V_D3DERR_NOTFOUND        0x88760866u
#define SA2V_D3DXERR_INVALIDDATA    0x88760B59u
#define SA2V_E_FAIL                 0x80004005u
#define SA2V_E_NOINTERFACE          0x80004002u
#define SA2V_E_POINTER              0x80004003u

/* ----------------------------------------------------------------------------------------- interface kinds
 * Index = the interface's position in the stream header's "interfaces" list (OpenSA2's order; tools/census/stream_draws.py
 * keys on 1 device, 2 texture, 5 surface, 7 vertex buffer, 13 swap chain). Not every kind has a COM type here. */
enum {
    SA2V_T_D3D9 = 0, SA2V_T_DEVICE, SA2V_T_TEXTURE, SA2V_T_CUBETEX, SA2V_T_VOLTEX, SA2V_T_SURFACE, SA2V_T_VOLUME,
    SA2V_T_VB, SA2V_T_IB, SA2V_T_DECL, SA2V_T_VS, SA2V_T_PS, SA2V_T_STATEBLOCK, SA2V_T_SWAPCHAIN, SA2V_T_QUERY,
    SA2V_T_CTABLE, SA2V_T_COUNT
};

/* ----------------------------------------------------------------------------------------- state shadow */
#define SA2V_GFX_RS        256u
#define SA2V_GFX_SAMPLERS  16u
#define SA2V_GFX_SS_TYPES  16u          /* D3DSAMPLERSTATETYPE 1..13 */
#define SA2V_GFX_STREAMS   16u
#define SA2V_GFX_VS_F      256u
#define SA2V_GFX_PS_F      256u         /* ps_3_0 has 224; the shadow keeps 256 so the bit masks are one word array */
#define SA2V_GFX_INT_REGS  16u
#define SA2V_GFX_BOOL_REGS 16u
#define SA2V_GFX_RTS       4u

/* `dirty` category bits (st->dirty) */
enum {
    SA2V_DIRTY_TARGETS  = 1u << 0,      /* render target 0..3 or depth-stencil changed */
    SA2V_DIRTY_VIEWPORT = 1u << 1,
    SA2V_DIRTY_SCISSOR  = 1u << 2,
    SA2V_DIRTY_DECL     = 1u << 3,
    SA2V_DIRTY_VS       = 1u << 4,
    SA2V_DIRTY_PS       = 1u << 5,
    SA2V_DIRTY_INDICES  = 1u << 6,
    SA2V_DIRTY_STREAMS  = 1u << 7,      /* see stream_dirty for which */
    SA2V_DIRTY_TEXTURES = 1u << 8,      /* see tex_dirty */
    SA2V_DIRTY_RS       = 1u << 9,      /* see rs_dirty */
    SA2V_DIRTY_SAMPLERS = 1u << 10,     /* see ss_dirty */
    SA2V_DIRTY_VSF      = 1u << 11,     /* see vsf_dirty (per register) */
    SA2V_DIRTY_PSF      = 1u << 12,
    SA2V_DIRTY_INTBOOL  = 1u << 13      /* vsi/vsb/psi/psb masks */
};

typedef struct { uint32_t vb, offset, stride, freq; } sa2v_gfx_stream;
typedef struct { uint32_t x, y, w, h; float minz, maxz; } sa2v_gfx_viewport;
typedef struct { int32_t left, top, right, bottom; } sa2v_gfx_rect;

/* Resource ids in the state are "COM object index + 1" (0 = nothing bound). The backend learns each id from
 * resource_create. */
typedef struct sa2v_gfx_state {
    uint32_t rs[SA2V_GFX_RS];           uint32_t rs_dirty[SA2V_GFX_RS / 32u];
    uint32_t ss[SA2V_GFX_SAMPLERS][SA2V_GFX_SS_TYPES];  uint16_t ss_dirty[SA2V_GFX_SAMPLERS];   /* bit n = type n changed */
    uint32_t tex[SA2V_GFX_SAMPLERS];    uint16_t tex_dirty;
    sa2v_gfx_stream stream[SA2V_GFX_STREAMS];  uint16_t stream_dirty;
    uint32_t indices, decl, vs, ps, fvf;
    uint32_t rt[SA2V_GFX_RTS], ds;
    sa2v_gfx_viewport vp;               sa2v_gfx_rect scissor;
    float    vsf[SA2V_GFX_VS_F][4];     uint32_t vsf_dirty[SA2V_GFX_VS_F / 32u];
    float    psf[SA2V_GFX_PS_F][4];     uint32_t psf_dirty[SA2V_GFX_PS_F / 32u];
    int32_t  vsi[SA2V_GFX_INT_REGS][4], psi[SA2V_GFX_INT_REGS][4];
    uint32_t vsb[SA2V_GFX_BOOL_REGS],   psb[SA2V_GFX_BOOL_REGS];
    uint16_t vsi_dirty, psi_dirty, vsb_dirty, psb_dirty;
    uint32_t dirty;                     /* SA2V_DIRTY_* categories; cleared by the front end after each draw/clear */
} sa2v_gfx_state;

/* ----------------------------------------------------------------------------------------- backend interface */
enum { SA2V_RES_TEXTURE = 1, SA2V_RES_CUBE, SA2V_RES_VOLUME, SA2V_RES_SURFACE, SA2V_RES_VB, SA2V_RES_IB, SA2V_RES_DECL,
       SA2V_RES_VS, SA2V_RES_PS };

typedef struct {
    uint32_t id;                        /* COM object index + 1 */
    uint32_t guest_addr;
    uint8_t  kind;                      /* SA2V_RES_* */
    uint32_t width, height, depth;      /* buffers: width = bytes */
    uint32_t levels, format, usage, pool;   /* buffers: format = FVF (VB) or D3DFMT_INDEX16/32 (IB) */
    uint32_t parent_id, level, face;    /* a texture level's surface names its texture */
    const uint8_t *code;                /* shader tokens (version token .. end token) or D3DVERTEXELEMENT9 array; host pointer, */
    uint32_t code_bytes;                /*   valid only during the callback: copy what you keep */
} sa2v_gfx_resource;

typedef struct {                        /* resource_update: bytes the guest wrote (Unlock) or D3DX decoded */
    uint32_t level, face;
    uint32_t x, y, w, h;                /* texture: rectangle in pixels (whole level when w,h = level size); buffer: x = byte offset, w = bytes */
    uint32_t pitch, rows, bytes;        /* bytes at `data`, row stride `pitch` (rows of 4x4 blocks for DXT) */
    const uint8_t *data;                /* host pointer, valid only during the callback */
    int      from_d3dx;
} sa2v_gfx_update;

typedef struct { uint32_t flags, color; float z; uint32_t stencil, nrects; const sa2v_gfx_rect *rects; } sa2v_gfx_clear;

typedef struct {
    uint32_t prim;                      /* D3DPRIMITIVETYPE 1..6 */
    uint32_t prim_count, vertices;      /* vertices = vertex count implied by prim/count (UP) or NumVertices */
    uint32_t start_vertex, base_vertex, min_vertex, start_index;
    uint32_t stride;                    /* UP draws */
    uint32_t index_format;              /* indexed UP draws: 101 = 16 bit, 102 = 32 bit */
    uint8_t  indexed, up;
} sa2v_gfx_draw;

/* D2 (docs/NATIVE_S2.md s.15): one static indexed strip of a D1 replay as an item. The submission thread (core 1) expands it: the dl_obj matrix
 * registers (VS c0-3 / c12-15, PS c100-103) computed from the matrix, stream 0 + indices bound, the draw. The producer's state delta in the same
 * record is the front end as it was BEFORE that flush and binding. */
#define SA2V_INST_MTX 1u                /* m[] is a pending dl_obj upload's matrix */
#define SA2V_INST_P24 2u                /* that upload's x87 precision bit */
#define SA2V_INST_VERIFY 4u             /* d2=2: compare the expansion with the next plain draw record, draw nothing */
#define SA2V_INST_FB 8u                 /* no draw: m[] = the guest's fallback matrix [0x1AF1A50] (what 0x424FF0 returns for a singular matrix) from here on */
#define SA2V_INST_MTX_ONLY 0x10u        /* no draw: expand m[] into VS c0-3 / PS c100-103 / VS c12-15 on the submission thread (offloads dl_obj for UP draws) */
#define SA2V_INST_TLIST 0x20u           /* indexed D3DPT_TRIANGLELIST (prim 4) instead of TRIANGLESTRIP (prim 5) */
#define SA2V_INST_NO_PS100 0x40u        /* active PS does not read c100..103: defer psf[100..103] on Core 2 until needed */
#define SA2V_INST_STATS 0x80u           /* no record: the backend writes its counters sa2v_gfx_inst_n[0..7] into m[0..7] (the one call that writes to the item) */
typedef struct sa2v_gfx_inst {
    uint32_t flags, vb, ib, stride, base_vertex, vertices, start_index, prim_count;
    uint32_t m[16];
} sa2v_gfx_inst;
/* rv2i (docs/RV2_STAGE1.md "rv2i"): a GROUP of D2 instances of one strip drawn with one state (the record's delta): header + n x sa2v_gfx_ginst
 * (each its dl_obj matrix + SA2V_INST_P24). The worker computes each instance's VS c0-3 / c12-15 and draws them with the inner backend's draw_group
 * (one GPU instanced draw), else as n single draws (exactly as n D2 items with that state). */
#define SA2V_GRP_MAX 64u
typedef struct sa2v_gfx_grp { uint32_t flags, vb, ib, stride, base_vertex, vertices, start_index, prim_count, n, pad[3]; } sa2v_gfx_grp;
typedef struct sa2v_gfx_ginst { uint32_t flags; uint32_t m[16]; } sa2v_gfx_ginst;

/* Renderer V2 direct batches (rv2n, docs/RENDERER_V2_N.md): a producer that knows its draws' full state (land bake first) sends the
 * blocks once (v2_def, by value: the worker keeps its own copy per index) and then one record per run of draws (v2_batch). The worker
 * draws them on a SCRATCH copy of its state, so the front end's state and the delta stream never change; the GPU backend's caches are
 * reset around the run (v2_reset). Layouts match the land bake's lb_cblk / lb_rsb / lb_ssb / lb_draw fields. */
#define SA2V_V2_NSTG 4u
#define SA2V_V2_CREG 96u
#define SA2V_V2_TAB 768u     /* 0..159 land bake (0..63 base, 64..127 shadowed); 160..223 mbake; 256..319 rv2n_gc; 384..511 animrp; 512..639 objworld base (128); 640..767 objworld shadowed (128) */
#define SA2V_V2_RUN 128u
typedef struct { uint8_t reg, ps, kind, lmask; float v[4]; } sa2v_v2_creg;   /* kind: 0 = v, 1 + k = the run's camera row k; lmask: 0/0xF = all 4 lanes, 1..14 = lane bitmask */
typedef struct { uint32_t vs, ps, n; sa2v_v2_creg r[SA2V_V2_CREG]; } sa2v_v2_cblk;
typedef struct { uint32_t v[SA2V_GFX_RS], m[8]; } sa2v_v2_rsb;
typedef struct { uint32_t v[SA2V_V2_NSTG][SA2V_GFX_SS_TYPES]; uint16_t m[SA2V_V2_NSTG]; } sa2v_v2_ssb;
typedef struct { uint32_t vb, start, prim, count, decl, tex[SA2V_V2_NSTG]; uint16_t cb, rsb, ssb; uint8_t texm, stride; } sa2v_v2_item;
typedef struct { uint32_t n, pad[3]; float cam[16][4]; } sa2v_v2_hdr;
/* v2 item extension (ce60-mbake 2026-12-05, docs/MBAKE_DESIGN_20261205.md s.1; shared by the model bake and ce60-skeljob): one sa2v_v2_iext per
 * item, sent with v2_batch_x. flags 0 = the item exactly as in v2_batch. SA2V_V2X_IDX: an indexed vertex-buffer draw: stream 0 = item vb / stride
 * (offset 0), indices = ib, DrawIndexedPrimitive(prim, base_vertex, min_vertex, vertices, start_index, item count); item start is ignored.
 * SA2V_V2X_PLACED: the vertex (and, when ibytes > 0, index: index_format 101 / 102) bytes were written by the producer into THIS frame's slice of
 * the backend's UP ring (sa2v_gfx_thread_v2_up_alloc); the worker draws them with draw_up_placed (stride = item stride, vertices / min_vertex
 * from here; item vb / start are ignored). A PLACED item reaching a backend without draw_up_placed is dropped and counted (sa2v_gfx_v2_n[3]). */
enum { SA2V_V2X_IDX = 1u, SA2V_V2X_PLACED = 2u };
/* header flags in sa2v_v2_hdr.pad[2] (ce60-mbake 2026-12-05; shared with ce60-animrp): SA2V_V2H_MTX: cam[0..3] hold a dl_obj matrix m (16 words, as
 * 0x424350 / sa2v_dlo_take give it) and cam[4..7] the fallback matrix [0x1AF1A50] (16 words); the worker replaces them, before the run, with the
 * 12 registers 0x424350 uploads, computed exactly as D2's sa2v_gfx_inst_expand does (sa2v_gfx_inst_mtx): cam[0..3] = VS c0-3 = PS c100-103,
 * cam[4..7] = VS c12-15. SA2V_V2H_P24: that upload's x87 precision bit. Rows 8..15 are untouched. A record with MTX and no sa2v_gfx_inst_mtx
 * (dl_obj never initialised) is dropped and counted (sa2v_gfx_v2_n[3]). */
enum { SA2V_V2H_MTX = 1u, SA2V_V2H_P24 = 2u, SA2V_V2H_SH = 4u };
/* Shadow override passed in-process from v2_land_exec callback via h->pad[0..1] (Core 2 only). */
typedef struct {
    uint8_t  nsel, cm_valid, ss_valid, pad;
    uint8_t  stage[5], pad2[3];
    uint16_t tex_mask;
    uint16_t pad3;
    uint32_t tex[5];
    uint32_t ss[5][7];
    float    proj[5][3][4];
} sa2v_v2_sh;
typedef struct { uint32_t flags, ib, start_index, base_vertex, min_vertex, vertices, index_format, voff, vbytes, ioff, ibytes, max_index; } sa2v_v2_iext;
enum { SA2V_V2_DEF_CB = 1, SA2V_V2_DEF_RSB, SA2V_V2_DEF_SSB }; typedef int (*sa2v_v2_land_fn)(const void *rec, uint32_t bytes, sa2v_v2_hdr *h, sa2v_v2_item *it, uint32_t *cur);   /* land_mt (native/sa2v_landmt.h): the worker calls it until it returns 0; each 1 = one run (h, it) to execute */

typedef struct {                        /* CreateDevice / Reset: D3DPRESENT_PARAMETERS the guest passed */
    uint32_t width, height, format, buffers, multisample, swap_effect, windowed, auto_depth, depth_format, flags, interval;
    uint32_t hwnd, behavior, device, backbuffer_id, depth_id;
} sa2v_gfx_device_desc;

typedef struct {                        /* one COM call, after the front end answered it (the recorder's input) */
    sa2v_rt *rt;
    uint32_t kind, slot, this_addr, thread;    /* kind = SA2V_T_* */
    uint32_t argc;  const uint32_t *args;      /* dwords after `this` */
    uint32_t eax;
    /* Unlock*: the lock this call closes (NULL otherwise) */
    const uint32_t *lock_info;          /* 17 dwords = sa2s_lock_info */
    const uint8_t  *locked;  uint32_t locked_bytes;
    /* CreateDevice */
    uint32_t dev_obj, dev_rt, dev_ds;
    /* Present */
    uint64_t virtual_us;  uint32_t frames;
    int      is_present;
} sa2v_gfx_call;

typedef struct {                        /* one d3dx9_42 / Direct3DCreate9 import call, after it answered */
    sa2v_rt *rt;
    uint32_t entry;                     /* SA2V_D3DX_* */
    uint32_t argc;  const uint32_t *args;
    uint32_t eax;
    const uint8_t *file;  uint32_t file_bytes;       /* the source image (FromFileInMemory) */
    const uint32_t *desc;  uint32_t desc_dwords;     /* 22 dwords = sa2s_desc_file_texture, when present */
    uint32_t tex_obj;                   /* object written through the out pointer (0 if none) */
    uint32_t dst_id, src_id;            /* LOAD_SURFACE: backend resource ids of the destination / source surfaces (0 if none) */
} sa2v_gfx_d3dx;

typedef struct sa2v_gfx_backend {
    const char *name;
    void *ctx;
    void (*device_create)(void *ctx, const sa2v_gfx_device_desc *d);
    void (*device_reset)(void *ctx, const sa2v_gfx_device_desc *d);
    void (*device_destroy)(void *ctx);
    void (*begin_scene)(void *ctx);
    void (*end_scene)(void *ctx);
    void (*clear)(void *ctx, const sa2v_gfx_state *st, const sa2v_gfx_clear *c);
    void (*draw)(void *ctx, const sa2v_gfx_state *st, const sa2v_gfx_draw *d);
    void (*draw_up)(void *ctx, const sa2v_gfx_state *st, const sa2v_gfx_draw *d,
                    const void *vertices, uint32_t vertex_bytes, const void *indices, uint32_t index_bytes);
    void (*present)(void *ctx, const sa2v_gfx_state *st);
    void (*resource_create)(void *ctx, const sa2v_gfx_resource *r);
    void (*resource_update)(void *ctx, const sa2v_gfx_resource *r, const sa2v_gfx_update *u);
    void (*resource_destroy)(void *ctx, const sa2v_gfx_resource *r);
    /* optional observers (the recording backend): every COM call / import call, after it answered */
    void (*on_call)(void *ctx, const sa2v_gfx_call *c);
    void (*on_d3dx)(void *ctx, const sa2v_gfx_d3dx *c);
    /* optional zero-copy upload (GXM submission thread): as resource_update, but `u->data` is only BORROWED: the caller keeps
     * those bytes unchanged and allocated until upload_wait(ticket) returns. Returns the ticket (0 = already consumed).
     * Wrappers that copy the backend table must clear both or forward them with their own ctx. */
    uint32_t (*resource_update_borrowed)(void *ctx, const sa2v_gfx_resource *r, const sa2v_gfx_update *u);
    void (*upload_wait)(void *ctx, uint32_t ticket);
    /* optional (Phase 2 Stage 2a, runtime/native/sa2v_packet.h; NULL = not supported: the caller draws through the COM path):
     * one non-indexed DrawPrimitive of a compiled mesh-set packet. `r` names everything by FE id (object index + 1); `delta`
     * holds r->ndelta_vs + r->ndelta_ps constant runs { uint16_t reg, count; float v[count][4]; } (VS runs first, 4-byte
     * aligned, NULL when there are none). Caller rules (work/phase2/hb/RESULT.md R1-R4): `st` already holds the packet's
     * post-state (C1) for every field the record names, every constant register whose value changed since the previous
     * backend draw/clear is in st->vsf_dirty / psf_dirty or in a delta run, the front end clears dirty after the call as
     * after draw. The backend marks its own derived state stale afterwards (C2): the next draw resolves fully against `st`.
     * Wrappers that copy the backend table must forward it with their own ctx or clear it (as resource_update_borrowed). */
    void (*draw_packet)(void *ctx, const sa2v_gfx_state *st, const sa2v_pkt_record *r, const void *delta, uint32_t delta_bytes);
    /* optional (deferred vertex jobs, native/sa2v_vtxjob.h; NULL = not supported: the front end waits for the job and calls
     * draw_up): draw_up whose vertex_bytes are not written yet. The backend gives f->post a destination for them (it must
     * stay valid and unread until f->wait(ticket) returned) and calls f->wait(ticket) before it reads them. Indices are
     * ready (copy them before returning). Wrappers that copy the backend table must forward it or clear it. */
    void (*draw_up_fill)(void *ctx, const sa2v_gfx_state *st, const sa2v_gfx_draw *d, uint32_t vertex_bytes,
                         const void *indices, uint32_t index_bytes, const sa2v_gfx_fill *f);
    /* optional, native render queue (rq_up; runtime/native/sa2v_nrq.h, docs/NATIVE_RQ.md; NULL = not supported): the backend's
     * frame ring for UP data is GPU-visible memory the submission thread's PRODUCER may fill itself, so the vertex / index bytes
     * are written once. up_ring: the ring base, the bytes per slice and the number of slices (slice = frame % nslices; the producer
     * may only write the slice of the frame it is recording). up_split(split): from the next frame on, the backend's own ring
     * allocations start at `split` bytes into each slice (0 = at 0) so they never overlap the producer's part [0, split).
     * draw_up_placed: draw_up whose vertex bytes are at `voff` and index bytes at `ioff` (offsets into the ring, 16-aligned,
     * indices right after the vertices); `mx` = the largest of the first icount source indices (the producer scanned them). */
    int  (*up_ring)(void *ctx, uint8_t **base, uint32_t *slice_bytes, uint32_t *nslices);
    void (*up_split)(void *ctx, uint32_t split);
    void (*draw_up_placed)(void *ctx, const sa2v_gfx_state *st, const sa2v_gfx_draw *d, uint32_t voff, uint32_t vertex_bytes,
                           uint32_t ioff, uint32_t index_bytes, uint32_t max_index);
    /* optional, D2 (docs/NATIVE_S2.md s.15; only the submission thread offers it): record `it` with the state delta of `st`. (st NULL, it NULL) = a
     * query: 1 = usable now. Returns 0 when nothing was recorded (the caller then draws inline). VERIFY / FB items take no state. */
    int  (*draw_inst)(void *ctx, const sa2v_gfx_state *st, const sa2v_gfx_inst *it);
    /* optional, rv2i (only the submission thread offers it): record a group (st = its state; gh->n instances in `in`). (NULL, NULL, NULL) = query, 1 = usable. */
    int  (*draw_grp)(void *ctx, const sa2v_gfx_state *st, const sa2v_gfx_grp *gh, const sa2v_gfx_ginst *in);
    /* optional, rv2i (the GPU backend; called by the submission thread's worker): one indexed draw `d` for n instances, inst = n x 8 float4
     * (VS c0 c1 c2 c3 c12 c13 c14 c66). 0 = drawn; < 0 = not drawn (the caller draws single draws). */
    int  (*draw_group)(void *ctx, const sa2v_gfx_state *st, const sa2v_gfx_draw *d, const float *inst, uint32_t n);
    /* optional, rv2n (only the submission thread offers v2_def / v2_batch; NULL = not supported: the caller draws through the front end).
     * v2_def: copy block `idx` of `kind` (SA2V_V2_DEF_*) for later runs. v2_batch: one run (h->n <= SA2V_V2_RUN items) recorded with the
     * state delta of `st` (the caller clears its dirty bits after, as after a draw); 0 = nothing recorded. */
    int  (*v2_def)(void *ctx, uint32_t kind, uint32_t idx, const void *data, uint32_t bytes);
    int  (*v2_batch)(void *ctx, const sa2v_gfx_state *st, const sa2v_v2_hdr *h, const sa2v_v2_item *it);
    /* optional, rv2n (the GPU backend; called by the worker before and after a run): forget every cached binding so the next draw resolves fully */
    void (*v2_reset)(void *ctx); int (*v2_land)(void *ctx, const sa2v_gfx_state *st, sa2v_v2_land_fn fn, const void *rec, uint32_t bytes);   /* optional, land_mt (only the submission thread): one record = `rec` by value + the state delta of `st`; the worker runs fn's runs as v2_batch runs. st NULL = wait until the worker passed every record. 0 = nothing recorded */
    /* optional, ce60-mbake (only the submission thread): v2_batch with one sa2v_v2_iext per item (x[i] for it[i]); 0 = nothing recorded */
    int  (*v2_batch_x)(void *ctx, const sa2v_gfx_state *st, const sa2v_v2_hdr *h, const sa2v_v2_item *it, const sa2v_v2_iext *x);
    /* optional, Wave 15 R_AR_BATCH (submission thread): multi-bone AnimReplay v2 batching (returns 0 = refused, 1 = new batch started -> caller clears dirty, 2 = appended -> caller keeps dirty!) */
    int  (*ar_v2_batch)(void *ctx, const sa2v_gfx_state *st, const sa2v_v2_hdr *h, const sa2v_v2_item *it, const sa2v_v2_iext *x, int can_append);
    /* optional, R_DRAW_NCX (submission thread): static-block indexed draw with temporary per-strip m12 / proj / texgen override on the worker; 0 = fallback inline */
    int  (*draw_ncx)(void *ctx, const sa2v_gfx_state *st, const void *nx);
} sa2v_gfx_backend;

typedef struct {
    sa2v_gfx_draw draw;
    float m12[12];
    uint32_t vb, ib, stride;
    uint32_t flags;   /* bit 0: has_nrm (vsf[12..14] 3x3), bit 1: proj (c164..182), bit 2: tg1 (normal c160..162), bit 3: tg2 (pos c160..162) */
} sa2v_gfx_ncx;
#define SA2V_NCX_F_NRM  1u
#define SA2V_NCX_F_PROJ 2u
#define SA2V_NCX_F_TG1  4u
#define SA2V_NCX_F_TG2  8u

/* ----------------------------------------------------------------------------------------- the front end */
#define SA2V_D3D9_SDK_VERSION 32u
#define SA2V_D3D9_PEND 8u
#define SA2V_D3D9_STICKY 3u     /* a texture relocked this often after its store was freed keeps the store (rewritten every frame) */
#include "sa2v_upload_cache.h"

typedef struct {
    uint32_t screen_w, screen_h, refresh_hz;     /* the virtual display (default 960x544 @ 60) */
    uint32_t vs_version, ps_version;             /* D3DCAPS9 shader versions: 0xFFFE0300 / 0xFFFF0300 (selects the game's renderer tier) */
    uint32_t texmem;                             /* GetAvailableTextureMem (default 256 MiB, a named placeholder) */
    /* 1 = keep every texture's bytes in the guest heap for the texture's life (the old behaviour). 0 (default): a
     * texture's guest-heap store exists only while it is being filled (a lock, a D3DX load) and is freed once the
     * backend has the bytes: MANAGED textures held ~29 MB of the 84 MiB guest heap and a 5.7 MB malloc failed */
    uint32_t keep_stores;
    uint32_t tex_source_diag;                    /* opt-in bounded trace for small late-game DXT textures */
    uint32_t no_upload_dedup;                    /* A/B switch: upload even identical hot ARGB levels (sa2v_upload_cache.h) */
    uint32_t no_upload_borrow;                   /* A/B switch: copy hot whole-level uploads instead of lending the store */
    uint32_t dedup_borrowed;                     /* also fingerprint uploads that are lent (costs the caller; saves the backend) */
    /* Direct3D 9 puts the x87 unit into single precision unless D3DCREATE_FPU_PRESERVE (0x2): the translator glue
     * applies `cw = (cw & ~0xF3F) | 0x3F` here (the game reads 0x007F afterwards). NULL = nothing to do. */
    void (*fpu_setup)(void *ctx, uint32_t behavior);  void *fpu_ctx;
} sa2v_d3d9_cfg;

typedef struct {
    uint32_t sets, sets_redundant;               /* state setters / how many changed nothing */
    uint32_t draws, draws_up, clears, presents, scenes, locks, unlocks;
    uint32_t created[SA2V_T_COUNT];
    uint32_t destroyed[SA2V_T_COUNT];            /* COMLIVE evidence: created - destroyed = live (per interface kind) */
    uint32_t d3dx_calls, d3dx_decoded, d3dx_header_only, d3dx_dxt_mips;
    uint32_t refused;                            /* hard errors returned (INVALIDCALL, OOM) */
    uint32_t present_cw;                 /* x87 control word of the thread at its last Present */
    uint32_t fpu_pc24_set;               /* CreateDevice put the caller's x87 in single precision */
    uint32_t deferred_destroys;          /* objects whose last reference went in a deferred-release bind (sa2v_d3d9_defer_release) */
    uint32_t lvl_cache_hits, lvl_scans;  /* GetSurfaceLevel/GetCubeMapSurface answered by the level cache / by the object scan */
    uint32_t uploads_skipped, uploads_borrowed, borrow_waits;   /* de-duplicated / lent uploads; lent ones settled (LockRect / store free) */
    uint64_t upload_hash_bytes, upload_bytes_skipped;
    uint32_t setk[8][2];                 /* DISPSTAT: per kind {total, redundant}: 0 render state, 1 sampler state, 2 texture bind, 3 stream source, 4 shader constant registers, 5 constant calls (redundant = every register unchanged) */
} sa2v_d3d9_stats;

/* d3d_res: per COM object host record, parallel to com->objs. Fields are internal; kept here so the struct is complete. */
typedef struct {
    uint8_t  kind, live, implicit, locked;       /* kind = SA2V_T_*; implicit = device-owned RT/DS (never freed at 0) */
    uint8_t  store_dropped;                      /* a texture whose store was freed after its bytes went to the backend */
    uint8_t  zombie;                             /* refcount reached 0 in a deferred-release bind: destroyed at the next drain */
    uint16_t level, face;
    uint32_t w, h, d, levels, fmt, usage, pool;  /* buffers: w = length, fmt = FVF/index format */
    uint32_t store, store_bytes;                 /* guest heap block (lock store / shader tokens / decl) */
    uint32_t parent;                             /* container (obj index + 1) of a level surface */
    uint32_t refs_owner;                         /* the guest return address of the call that created it (COMLIVE evidence: which call site leaks) */
    uint32_t lock_flags, lock_off, lock_size, lock_level, lock_face, lock_pitch, lock_rows, lock_bits;
    int32_t  lock_rect[4]; uint8_t lock_has_rect;
    uint8_t  relocks;                            /* locks that found the store freed (saturating): >= SA2V_D3D9_STICKY keeps it */
    sa2v_upload_cache upload_cache;              /* last full ARGB level-0 upload; invalidated by other writes */
    uint32_t upload_ticket;                      /* a lent upload of this store the backend may still read (0 = none) */
    uint32_t src_container;                      /* D3DX source container (SA2V_TEXC_*), 0 = created by the game */
    uint8_t *lazy_src; uint32_t lazy_size;       /* lazy PNG (sa2v_d3dx.c sa2v_d3dx_lazy_png): the file bytes of a texture not decoded yet; NULL = none */
    uint32_t aux;                                /* shader/decl byte count, constant-table index */
    uint32_t wgen;                               /* buffers: bumped at every Unlock (the bytes the backend got changed; Phase 2f cull boxes) */
} sa2v_d3d_res;

typedef struct sa2v_d3d9 {
    sa2v_com *com;  sa2v_rt *rt;
    sa2v_d3d9_cfg cfg;
    sa2v_gfx_backend be;
    int ty[SA2V_T_COUNT];                        /* COM type id per interface kind, -1 = not registered */
    sa2v_d3d_res res[SA2V_COM_MAX_OBJ];
    sa2v_gfx_state st;
    uint32_t device;                             /* guest address of the live device, 0 = none */
    uint32_t d3d_addr;                           /* the IDirect3D9 that created it */
    uint32_t device_idx1;                        /* its object index + 1 */
    uint32_t pp[14];  int pp_valid;
    uint32_t adapter, devtype, hfocus, behavior;
    uint32_t scene_open, frames;
    uint32_t cur_caller;
    sa2v_d3d9_stats stats;
    /* handed from a method to the `after` hook that reports it to the backend's on_call */
    uint32_t post_lock[17];  const uint8_t *post_locked;  uint32_t post_locked_bytes;  int post_has_lock;
    uint32_t post_dev, post_dev_rt, post_dev_ds;
    uint32_t pend[SA2V_D3D9_PEND], pend_next;                 /* textures (index + 1) whose stores are freed soon (sa2v_d3d9_store_done) */
    uint32_t pace_us; uint64_t pace_last;        /* host runs: Present waits until pace_us after the previous one (0 = off) */
    /* deferred release (sa2v_d3d9_defer_release): owners (object index) whose refcount reached 0 in a bind method; each is
     * queued at most once (res.zombie) and destroyed by the next drain, which runs only in methods that hold the runtime lock */
    uint16_t zq[SA2V_COM_MAX_OBJ]; uint32_t nzq;
    /* level-surface cache (sa2v_d3d9_lvl_cache): object index + 1 of a texture's level surface, hashed by (texture, face,
     * level); an entry is only a hint, checked against the object before use */
    uint16_t lvl_cache[1024];
    uint32_t res_gen;                            /* bumped when a texture, VB or declaration is destroyed: ids resolved by sa2v_d3d9_fe_*_id stay valid while it holds */
    uint32_t cgen[2][256];                       /* native render queue (rq_const, runtime/native/sa2v_nrq.h): per register of the VS (0) / PS (1) constant file, bumped by every write that CHANGED it (set_consts_src, set_const_f, sa2v_cg_fe_vsf put, mark_all_dirty) */
    uint32_t rt_epoch;                           /* Phase 2 packets (V5, P-C1): identity of the bound targets (hash of rt[0..3], ds, device resets); not changed by BeginScene */
    /* Phase 2f exact cull (runtime/native/sa2v_cull.h): 1 = armed by the native GC-model draw for the DrawPrimitive it is
     * issuing (sa2v_cull_test proved it draws no pixel): sa2v_d3d9_fe_draw skips its backend draw, stats and dirty-bit
     * clear, returns D3D_OK and sets 2, so the `after` hook does not report the call; the caller resets it to 0 */
    uint32_t cull_req;
    /* fe_fast (run.cfg d3d_fe_fast=, sa2v_d3d9_fe_fast; docs/FE_PERDRAW.md): per class (texture / vertex buffer / vertex
     * declaration) one bit per COM object index = "resolved by sa2v_d3d9_fe_*_id as a live object of this class while
     * res_gen + 1 == fp_gen1"; every destroy bumps res_gen, so the bits are cleared lazily at the next use (fp_sync) */
    uint32_t fp_gen1;
    uint32_t fp_bm[3][SA2V_COM_MAX_OBJ / 32u];
    uint32_t vs_3d_bm[SA2V_COM_MAX_OBJ / 32u]; /* Wave 34A: 1-bit per VS id = SM2/SM3 reads c0..c3 and NOT c104 (100% 3D) */
} sa2v_d3d9;

/* Attach: registers the COM types and binds d3d9.dll!Direct3DCreate9 + the d3dx9_42 imports (the sa2v_bind_d3d9 list).
 * `be` is copied; NULL = the null backend. Returns 0 or -1 (a trap names why). */
int  sa2v_d3d9_attach(sa2v_d3d9 *d, sa2v_com *com, const sa2v_gfx_backend *be);
void sa2v_d3d9_cfg_default(sa2v_d3d9_cfg *c);
/* Texture stores (cfg.keep_stores): process-wide switch (host runs: SA2V_FREE_STORES=0 keeps them, as keep_stores=1
 * does), how many stores were freed, and how many times a texture was filled again after its store was freed
 * (a lock, or D3DXFilterTexture: the old bytes are gone then, so this must stay 0 for the game to be unaffected) */
extern int sa2v_d3d9_free_stores;
/* Speed switches (2026-10-23, run.cfg; 0 = the behaviour before):
 *  sa2v_d3d9_lvl_cache: GetSurfaceLevel / GetCubeMapSurface find an existing level surface through a 1024-entry hint table
 *    instead of scanning every COM object (same object returned; VERIFIED by the host test).
 *  sa2v_d3d9_defer_release: when SetTexture, SetStreamSource, SetIndices, SetVertexDeclaration, SetVertexShader,
 *    SetPixelShader or the UP draws (stream-0 unbind) drop the last reference of a resource, the resource is destroyed at the
 *    next drain instead of inside the call (drains: object creation, BeginScene, EndScene, Clear, Present, Reset, device
 *    teardown). Those methods then touch no guest heap and no COM pool entry, so in own-core mode they may run without the
 *    runtime lock: sa2v_d3d9_enable_unlocked_binds marks them (call it after sa2v_d3d9_attach, with the switch on). */
extern int sa2v_d3d9_lvl_cache, sa2v_d3d9_defer_release;
int  sa2v_d3d9_enable_unlocked_binds(sa2v_d3d9 *d);    /* returns how many methods were marked (0 when defer_release is off) */
/* One COMLIVE evidence line: live COM objects per D3D interface kind (created / destroyed / live / refs), the pool size and
 * the guest call sites that created most of the live textures and surfaces. Returns the length written. */
const char *sa2v_d3d9_kind_name(unsigned kind);
int  sa2v_d3d9_comlive_line(sa2v_d3d9 *d, char *buf, size_t n);
void sa2v_d3d9_comlive_event(sa2v_d3d9 *d, const char *event);
void sa2v_d3d9_drain_releases(sa2v_d3d9 *d);          /* destroy the queued zero-reference resources (runtime lock held) */
extern unsigned sa2v_d3d9_stores_freed, sa2v_d3d9_store_relocks, sa2v_d3d9_sticky_stores;
/* Direct front-end entries (chunkdraw bit 4096, runtime/native/sa2v_chunkdraw.c, tools/chunkdraw/README.md 18): the bodies
 * of the COM methods SetRenderState, SetSamplerState, SetTexture, SetStreamSource, SetVertexDeclaration,
 * Set{Vertex,Pixel}ShaderConstantF and DrawPrimitive, which call these (one code path). Same return values (0 or the
 * failure HRESULT); the caller supplies what the COM call would have (the device's rt and state) and must hold the
 * conditions the COM fast path checks (sa2v_com unlocked eligibility in own-core mode). The *_id resolvers return the
 * front-end id (object index + 1; 0 for NULL, -1 for an address that is not a live resource of that kind) which stays
 * valid while d->res_gen is unchanged; the *_id setters take such an id (stage / stream index already checked). */
uint32_t sa2v_d3d9_fe_set_rs(sa2v_d3d9 *d, uint32_t state, uint32_t value);
uint32_t sa2v_d3d9_fe_set_sampler(sa2v_d3d9 *d, uint32_t s, uint32_t type, uint32_t value);
int64_t  sa2v_d3d9_fe_tex_id(sa2v_d3d9 *d, uint32_t addr);
void     sa2v_d3d9_fe_set_texture_id(sa2v_d3d9 *d, uint32_t stage, uint32_t id);
int64_t  sa2v_d3d9_fe_vb_id(sa2v_d3d9 *d, uint32_t addr);
void     sa2v_d3d9_fe_set_stream_id(sa2v_d3d9 *d, uint32_t n, uint32_t id, uint32_t offset, uint32_t stride);
int64_t  sa2v_d3d9_fe_decl_id(sa2v_d3d9 *d, uint32_t addr);
void     sa2v_d3d9_fe_set_decl_id(sa2v_d3d9 *d, uint32_t id);
/* native-mt F (docs/NATIVE_MT.md s.12): the particle run draw without the guest chain, and an UP-ring arena for a helper thread's vertex bytes */
int      sa2v_d3d9_ptcl_draw_up(uint32_t decl_addr, int set_decl, uint32_t count, uint32_t guest_ptr, uint32_t stride, const void *alias, const void *src);
int      sa2v_d3d9_ptcl_draw_batch(uint32_t decl_addr, int set_decl, const void *items, uint32_t n);
int      sa2v_d3d9_fog_set_direct(const uint8_t *g, uint32_t dev, const float c50_51[8]);
int      sa2v_d3d9_shd_rt_begin(uint8_t *g, uint32_t dev, uint32_t rt_tex_obj, uint32_t ds_obj);
int      sa2v_d3d9_shd_rt_end(uint8_t *g, uint32_t dev);
struct sa2v_gfx_job;
uint8_t *sa2v_d3d9_fe_up_arena(struct sa2v_gfx_job *gj, uint32_t bytes, uint32_t *cap, int *begun);
int      sa2v_d3d9_fe_up_live(const struct sa2v_gfx_job *gj);
/* NCE (native chunk engine, runtime/native/sa2v_nce.c): private static buffer blocks for pre-converted chunk-strip geometry.
 * Each block is a vertex buffer + a 16-bit index buffer (private COM objects the guest never sees, no guest-heap store); the
 * engine fills them through sa2v_d3d9_nce_put at a frame boundary (Present) and the front end draws from them when a pending
 * compact draw carries gpu = block + 1 (m_DrawPrimitiveUP). Returns 0 / -1 (no device, pool full). */
extern sa2v_d3d9 *sa2v_d3d9_nce_dev;
extern uint32_t sa2v_d3d9_nce_fe_draws;
struct sa2v_cpk_draw_s;
int  sa2v_d3d9_nce_draw_direct(const void *cd, uint32_t decl_addr, int set_decl);   /* (cd: a sa2v_cpk_draw with gpu set) */
void sa2v_d3d9_nce_vs_snap(float out[31][4]);
int  sa2v_d3d9_nce_vs_eq(const float in[31][4]);
int  sa2v_d3d9_nce_vs_consistent(const uint8_t *rsblk);
int  sa2v_d3d9_nce_clean(uint32_t last_draws);
uint32_t sa2v_d3d9_nce_draw_count(void);
void sa2v_d3d9_nce_samp_snap(uint32_t out[34]);
int  sa2v_d3d9_nce_samp_eq(const uint32_t in[34]);
void sa2v_d3d9_nce_rs_snap(const uint16_t *idx, unsigned n, uint32_t *out);
void sa2v_d3d9_nce_vsf_snap(const uint16_t *idx, unsigned n, float (*out)[4]);
int  sa2v_d3d9_nce_vsf_eq(const uint16_t *idx, unsigned n, const float (*in)[4]);
void sa2v_d3d9_nce_psf_snap(const uint16_t *idx, unsigned n, float (*out)[4]);
int  sa2v_d3d9_nce_psf_eq(const uint16_t *idx, unsigned n, const float (*in)[4]);
int  sa2v_d3d9_nce_rs_eq(const uint16_t *idx, unsigned n, const uint32_t *in);
uint32_t sa2v_d3d9_nce_state_digest(void);
int  sa2v_d3d9_nce_block(uint32_t k, uint32_t vb_bytes, uint32_t ib_bytes);
void sa2v_d3d9_nce_put(uint32_t k, int is_ib, uint32_t off, const void *data, uint32_t n);
uint32_t sa2v_d3d9_fe_set_consts(sa2v_rt *rt, sa2v_d3d9 *d, int ps, const uint32_t *a);
uint32_t sa2v_d3d9_fe_set_consts_host(sa2v_d3d9 *d, int ps, uint32_t start, const void *src, uint32_t count);   /* data in host memory (sa2v_ln3.inc) */
void sa2v_d3d9_fe_set_dlo12(sa2v_d3d9 *d, const uint32_t t1[16], const uint32_t t2[16], uint32_t g1[12]);        /* Wave 34A: fused VS c0..3 + PS c100..103 + VS c12..15 */
uint32_t sa2v_d3d9_fe_draw(sa2v_rt *rt, sa2v_d3d9 *d, uint32_t prim, uint32_t start, uint32_t count);
/* dl_obj (runtime/native/sa2v_dlobj.c): a deferred 0x424350 upload (VS c0-3, PS c100-103, VS c12-15) is pending while
 * sa2v_dlo_pend; every reader / overlapping writer of the front end's constants resolves it first (why = a source line) */
extern int sa2v_dlo_pend;
extern void (*sa2v_dlo_flush_fn)(int why);
static inline int sa2v_dlo_overlap(int ps, uint32_t start, uint32_t n) {
    return ps ? (start < 104u && start + n > 100u) : (start < 4u || (start < 16u && start + n > 12u));
}
extern int sa2v_dlo_chk;                                                   /* dl_obj=3: the shadow check (sa2v_dlobj.c) */
extern void (*sa2v_dlo_chk_fn)(sa2v_d3d9 *d);
extern void (*sa2v_dlo_wr_fn)(int ps, uint32_t start, const uint8_t *src, uint32_t n);
#define SA2V_DLO_FLUSH(why) do { if (__builtin_expect(sa2v_dlo_pend, 0)) sa2v_dlo_flush_fn(why); } while (0)
#define SA2V_DLO_FLUSH_OV(ps, start, n, why) do { if (__builtin_expect(sa2v_dlo_pend, 0) && sa2v_dlo_overlap((ps), (start), (n))) sa2v_dlo_flush_fn(why); } while (0)
/* fe_fast (run.cfg d3d_fe_fast=, default 0; docs/FE_PERDRAW.md): 1 = SetTexture / SetStreamSource / SetVertexDeclaration
 * resolve a handle the front end already resolved in this resource generation from a 1.5 KB bitmap instead of the COM pool
 * entry + the resource record (two cold cache lines), and bind / unbind such objects without re-reading their record for the
 * level-surface owner (textures, VBs and declarations are their own owners); 2 = check: the bitmap answers are also
 * computed the old way and compared (the old answer is used). Counters: 0 bitmap hits, 1 misses (resolved the old way),
 * 2 binds by the short path, 3 bitmap clears (resource generation changed), 4 check compares, 5 check mismatches. */
extern int sa2v_d3d9_fe_fast;
/* chao-draw verify (native/sa2v_chaomesh.c chao_mesh=2, chao_mesh_gx=2): while `on`, DrawPrimitiveUP / SetVertexDeclaration / SetStreamSource record the last arguments they received */
struct sa2v_fe_cap_s { uint32_t on, n_dp, dp[4], n_vd, vd, n_sv, sv[4]; };
extern struct sa2v_fe_cap_s sa2v_fe_cap;
extern uint32_t sa2v_d3d9_fe_fast_n[6];
void sa2v_d3d9_fe_fast_forget(sa2v_d3d9 *d);           /* drop every bit (front-end snapshot restore) */
int  sa2v_d3d9_fe_fast_line(char *buf, int cap);        /* "FEFAST ..." summary line */
/* particle_merge (run.cfg particle_merge=, default 0; docs/PMERGE.md, rule at the BE macro in sa2v_d3d9.c): 1 = consecutive
 * DrawPrimitiveUP triangle lists / strips (same stride) with no state change and no other backend call between them reach the
 * backend as one draw_up (strips stitched with zero-area bridges: same triangles, same order, same parity); 2 = verify: drawn
 * one by one as with 0, plus a shadow batch checked at every append (state unchanged) and close (triangles equal). */
extern int sa2v_d3d9_pmerge;
void sa2v_d3d9_pm_flush(sa2v_d3d9 *d);                 /* close the open batch: a backend call made outside sa2v_d3d9.c */
int  sa2v_d3d9_pm_pending(void);                     /* a particle-merge batch is open on this thread (anim replay: the first state change of a segment draws it) */
int  sa2v_d3d9_pmerge_line(char *buf, int cap);        /* "PMERGE ..." summary line */
/* Replace the backend (e.g. after attach). */
void sa2v_d3d9_set_backend(sa2v_d3d9 *d, const sa2v_gfx_backend *be);

/* the backends */
extern const sa2v_gfx_backend sa2v_gfx_null_backend;          /* counts into sa2v_gfx_null_counts */
typedef struct { uint32_t begin, end, clear, draw, draw_up, present, create, update, destroy, device_create, device_reset; } sa2v_gfx_null_stats;
extern sa2v_gfx_null_stats sa2v_gfx_null_counts;

/* ----------------------------------------------------------------------------------------- stream recorder
 * Writes `sa2-d3d9-stream/v1` (research/OpenSA2/host/sa2_stream.h). Output goes to a sink: a stdio file or a fixed memory buffer. */
typedef struct sa2v_rec {
    void *sink_ctx;
    int  (*sink)(void *ctx, const void *p, uint32_t n);      /* 0 = ok */
    uint32_t seq, bytes, frames, calls, d3dx, notes, rules_resolved;
    int      failed, header_written, ended;
    const sa2v_d3d9 *d3d;
    char     meta[128];
    /* locks: which GetSurfaceLevel result belongs to which texture level is in the front end's records */
    uint8_t  rule_slot[SA2V_T_COUNT][SA2V_COM_SLOTS];        /* 0 = none, else index+1 into the parsed rule table */
} sa2v_rec;
void sa2v_rec_init(sa2v_rec *r, int (*sink)(void *, const void *, uint32_t), void *sink_ctx);
sa2v_gfx_backend sa2v_rec_backend(sa2v_rec *r, sa2v_d3d9 *d);   /* also writes the header on the first record; r outlives the backend */
void sa2v_rec_end(sa2v_rec *r);                                  /* writes SA2S_END */
/* memory sink: appends to buf[cap]; ctx is a { uint8_t *buf; uint32_t cap, len; } */
typedef struct { uint8_t *buf; uint32_t cap, len; } sa2v_rec_mem;
int  sa2v_rec_mem_sink(void *ctx, const void *p, uint32_t n);
int  sa2v_rec_file_sink(void *ctx, const void *p, uint32_t n);   /* ctx = FILE* */

/* ----------------------------------------------------------------------------------------- D3DFORMAT helpers (shared with tests) */
uint32_t sa2v_fmt_bpp(uint32_t fmt);               /* bytes per pixel, 0 for block/unknown */
uint32_t sa2v_fmt_block(uint32_t fmt);             /* bytes per 4x4 block for DXT1..5, else 0 */
uint32_t sa2v_fmt_pitch(uint32_t fmt, uint32_t w); /* bytes per row (per block row for DXT); 0 if unknown format */
uint32_t sa2v_fmt_rows(uint32_t fmt, uint32_t h);
uint32_t sa2v_level_dim(uint32_t v, uint32_t level);
uint32_t sa2v_full_chain(uint32_t w, uint32_t h);
uint32_t sa2v_chain_bytes(uint32_t w, uint32_t h, uint32_t fmt, uint32_t levels);
uint32_t sa2v_chain_offset(uint32_t w, uint32_t h, uint32_t fmt, uint32_t level);

/* ----------------------------------------------------------------------------------------- d3dx (d3dx/sa2v_d3dx.c) */
enum { SA2V_D3DX_TEXTURE_FROM_MEMORY = 1, SA2V_D3DX_CREATE_TEXTURE = 2, SA2V_D3DX_FILTER_TEXTURE = 3, SA2V_D3DX_LOAD_SURFACE = 4,
       SA2V_D3DX_GET_CONSTANT_TABLE = 5, SA2V_D3DX_CUBE_FROM_MEMORY = 6, SA2V_D3DX_VOLUME_FROM_MEMORY = 7,
       SA2V_D3DX_CREATE_CUBE = 8, SA2V_D3DX_CREATE_VOLUME = 9, SA2V_D3DX_SAVE_SURFACE = 10, SA2V_D3DX_SAVE_TEXTURE = 11,
       SA2V_D3DX_DIRECT3D_CREATE9 = 12 };
enum { SA2V_TEXC_UNKNOWN = 0, SA2V_TEXC_DDS = 1, SA2V_TEXC_PNG = 2, SA2V_TEXC_BMP = 3, SA2V_TEXC_JPEG = 4, SA2V_TEXC_TGA = 5 };

/* Image container parse. DDS: the pixel data is the file's own (all its levels, laid out as the texture store is);
 * BMP and TGA decode to tightly packed A8R8G8B8 / X8R8G8B8 (sa2v_image_decode_to); PNG/JPEG: header only. */
typedef struct {
    uint32_t container, w, h, depth, levels, fmt;     /* levels = the file's own mip count (1 for BMP/TGA/PNG) */
    uint32_t cubemap, volume;
    uint32_t pixels_decoded;                          /* 0 = header only (PNG/JPEG: not decoded) */
    uint32_t png_bit_depth, png_colour_type, png_trns;
    const uint8_t *src;  uint32_t src_bytes;
    const uint8_t *data;  uint32_t data_bytes;        /* DDS: first level in the source */
    int has_alpha;
} sa2v_image;
/* Parses the container header. Returns NULL or a short reason string (the caller traps with it). */
const char *sa2v_image_parse(const uint8_t *src, uint32_t n, sa2v_image *im);
/* BMP/TGA: writes w*h*4 bytes (B,G,R,A order = little-endian A8R8G8B8; alpha 0xFF when !has_alpha). Returns 0 or -1. */
int  sa2v_image_decode_to(const sa2v_image *im, uint8_t *dst, uint32_t dst_cap);

/* CTAB: the constant table a D3D9 shader carries in a comment (fourcc 'CTAB'). */
typedef struct { uint32_t name_off, reg_set, reg_index, reg_count, cls, type, rows, cols, elements, members, default_off; } sa2v_ctab_const;
int  sa2v_ctab_find(const uint8_t *shader, uint32_t bytes, uint32_t *off, uint32_t *len);   /* 1 found: the CTAB struct (after the fourcc) */
const char *sa2v_ctab_check(const uint8_t *ctab, uint32_t len, uint32_t *nconst);          /* NULL = well formed */
void sa2v_ctab_get(const uint8_t *ctab, uint32_t i, sa2v_ctab_const *c);

/* import bindings (d3d9.dll!Direct3DCreate9 + d3dx9_42 entries) */
extern const sa2v_binding sa2v_bind_d3d9[];

/* guest-facing helper for tests: the D3D9 object index of a COM object address (0 = not an object) */
uint32_t sa2v_d3d9_idx(const sa2v_d3d9 *d, uint32_t addr);
sa2v_d3d_res *sa2v_d3d9_res(sa2v_d3d9 *d, uint32_t addr);

#ifdef __cplusplus
}
#endif
#endif

/* ----------------------------------------------------------------------------------------- front-end job context
 * native-mt L2 piece A (docs/NATIVE_MT.md s.8). OUTSIDE the include guard on purpose: sa2v_fe_job embeds sa2v_gfx_job, and
 * gxm/sa2v_gfx_thread.h includes this file first. Included first, this file pulls sa2v_gfx_thread.h itself; included FROM
 * sa2v_gfx_thread.h it cannot define the section yet: a later #include "sa2v_d3d9.h" in that translation unit does.
 *
 * A JOB lets one other thread (the builder) issue the land natives' front-end calls while core 0 goes on:
 *   core 0   post(fj)            fj->st = the main state, all dirty (C-J1); the job is BUILD
 *   builder  bind(fj) ... sa2v_d3d9_fe_set_rs / _set_sampler / _set_texture_id / _set_stream_id / _set_decl_id / _set_consts_host / _fe_set_shader / _fe_draw
 *            and the lookups _fe_tex_id / _fe_vb_id / _fe_decl_id (called with the MAIN device pointer, as always) ... unbind(ok)
 *   core 0   splice(fj) at the group's place in the stream, or cancel(fj) and draw inline.
 * While bound, those calls of THAT thread act on fj->st / fj->cgen only and end in sa2v_gfx_job_draw; they READ the resource
 * table (d->res[]) and write nothing of the device. Every other mutating entry of this file called by a bound thread fails
 * the job (why = SA2V_FJ_FOREIGN) and does nothing. Direct readers of d->st in job code must use sa2v_d3d9_fe_job_state().
 * Ordering (no lock is taken by the builder):
 *   - post / splice / cancel and every resource create / destroy / lazy-texture decode run on threads that hold the runtime
 *     lock ("core 0"). Before any of those mutations the front end closes every open job: one not spliced yet is cancelled,
 *     and core 0 waits until the builder has left the tables (its next fe call sees the cancel; a spliced one is waited
 *     for to its end). So the builder's table reads are ordered against every write. Counted: fe_job_n[SYNC*].
 *   - A job whose resource generation (destroys + creates of textures / VB / IB / declarations / shaders since the post)
 *     moved is refused by splice. Uploads (Lock / Unlock data) do NOT move it: an upload before the splice is before the
 *     job's draws in stream order, exactly as for the inline draws; one after it is after them.
 *   - splice accepts a job that is still BUILD (the GXM thread waits for it, L1): after that the job MUST succeed, so the
 *     caller sizes the buffer for the worst case; a job that fails after its splice is lost (sa2v_gfx_splice_n[2]).
 *   - Each successful post is followed by exactly one bind / unbind pair, on one thread. Thread identity is sa2v_self_tp().
 *   - Lazy PNG textures (sa2v_d3dx.c) are never decoded by a job: meeting one fails it (why = SA2V_FJ_LAZY).
 * Default (nothing bound): one load + predictable branch per fe call; the main path's code and stream are unchanged. */
#ifndef SA2V_FE_JOB_API
#  ifndef SA2V_GFX_THREAD_H
#    include "../gxm/sa2v_gfx_thread.h"   /* (its nested include of this file ends in the #elif below with PASS1 still set: not ready) */
#    define SA2V_FE_JOB_READY_
#  elif !defined(SA2V_D3D9_H_PASS1)
#    define SA2V_FE_JOB_READY_
#  endif
#  undef SA2V_D3D9_H_PASS1
#  ifdef SA2V_FE_JOB_READY_
#    undef SA2V_FE_JOB_READY_
#    define SA2V_FE_JOB_API
#ifdef __cplusplus
extern "C" {
#endif
enum { SA2V_FJ_FULL = 1,      /* record buffer full (or a draw a job cannot carry) */
       SA2V_FJ_CANCEL = 2,    /* cancelled by core 0 (cancel, or closed before a resource change) */
       SA2V_FJ_LAZY = 3,      /* a lazy PNG texture would have to be decoded */
       SA2V_FJ_FOREIGN = 4,   /* the bound thread called a front-end entry outside the seam */
       SA2V_FJ_UNBIND = 5,    /* unbind(0): the builder gave up */
       SA2V_FJ_GEN = 6,       /* refused at the splice: the resource generation moved */
       SA2V_FJ_FRAME = 7 };   /* refused at the splice: its UP arena belongs to an earlier frame (C-J5, native-mt E) */
typedef struct sa2v_fe_job {            /* one per job slot; memory from a dedicated USER_RW memblock on the Vita (never the newlib heap) */
    sa2v_gfx_state st;                  /* the job's private state shadow */
    sa2v_gfx_job   gj;                  /* its record buffer (sa2v_gfx_thread.h) */
    uint32_t gen;                       /* front-end resource generation at the post */
    uint32_t n_draw, n_set, why;        /* counters; why != 0 = first reason the job failed (SA2V_FJ_*; read it after unbind / with sa2v_d3d9_fe_job_why) */
    /* ---- private to sa2v_d3d9.c (added by piece A; s.8 lists the fields above) */
    uint32_t cgen[2][256];              /* the job's own constant write generations (rq_const memos of job code use these, never d->cgen) */
    volatile uint32_t phase;            /* 0 never posted, 1 posted, 2 bound, 3 closed */
    volatile uint32_t cancel;           /* core 0 -> builder */
    uint32_t spliced;                   /* core 0 only */
    uint32_t dead, owns;                /* builder only */
    struct sa2v_d3d9 *dev;
    uint32_t up_req;                    /* native-mt E: UP arena bytes asked for at every post (sa2v_d3d9_fe_job_up; 0 = UP data copied into the record buffer) */
} sa2v_fe_job;
void sa2v_d3d9_fe_job_init(sa2v_fe_job *fj, void *buf, uint32_t cap);   /* buf / cap: the record buffer (about 200 B a draw + one 12 KB whole state) */
int  sa2v_d3d9_fe_job_post(sa2v_fe_job *fj);     /* core 0: 0 = refused (slot busy, gxm thread off, no device) */
void sa2v_d3d9_fe_job_bind(sa2v_fe_job *fj);     /* builder thread */
void sa2v_d3d9_fe_job_unbind(int ok);            /* builder thread: DONE (ok and nothing failed) or FAILED */
int  sa2v_d3d9_fe_job_splice(sa2v_fe_job *fj);   /* core 0, at the group's place: 1 = spliced (the main state is all dirty now, C-J2); 0 = not usable
                                                    (failed, cancelled, generation moved; the job is cancelled): the caller draws inline */
int  sa2v_d3d9_fe_job_cancel(sa2v_fe_job *fj);   /* core 0: the group will be drawn inline. 1 = the job was still open (the builder sees it at its next
                                                    fe call), 0 = it was already closed. Never waits; the slot is free again when sa2v_d3d9_fe_job_idle */
/* additions to s.8 (piece A) */
uint32_t sa2v_d3d9_fe_set_shader(struct sa2v_d3d9 *d, int ps, uint32_t addr);   /* seam: SetVertexShader (ps 0) / SetPixelShader (ps 1) by object address (0 = none); returns the
                                                                                    method's HRESULT. The COM methods (slots 92 / 107) are this body, so they are bound-aware too */
/* native-mt E (docs/NATIVE_MT.md s.11): UP draws on the seam. Host pointers (a native builds its vertices in its own memory). Unbound: the plain
 * body of m_DrawPrimitiveUP / m_DrawIndexedPrimitiveUP (validation, stats, particle_merge for the non-indexed form, draw_up, clear_dirty, stream 0 /
 * index unbind). It does NOT apply the COM methods' special cases (diag_quads, longtri, evdraw, fe_cap, the widescreen-overlay quad fit, the movie
 * stretch, a pending chunk-packet draw): a native group that can meet them keeps using the COM path. Bound: the job's state, sa2v_gfx_job_draw_up
 * (placed into the job's UP arena or copied into its record buffer), the same unbind on the job's state; jobs never merge (particle_merge). */
uint32_t sa2v_d3d9_fe_draw_up(struct sa2v_d3d9 *d, uint32_t prim, uint32_t count, const void *v, uint32_t stride);
uint32_t sa2v_d3d9_fe_draw_indexed_up(struct sa2v_d3d9 *d, uint32_t prim, uint32_t min_vertex, uint32_t num_vertices, uint32_t count,
                                      const void *ix, uint32_t index_fmt, const void *v, uint32_t stride);
void sa2v_d3d9_fe_job_up(sa2v_fe_job *fj, uint32_t arena_bytes);   /* after init: the UP arena asked for at every post (sa2v_gfx_job_up_arena; granted only with rq_up bit 16) */
void sa2v_d3d9_fe_job_thread(struct sa2v_gfx_thread *t, int delta_v2);   /* once, after sa2v_gfx_thread_backend: the submission thread the splices go to (NULL = jobs off: post refuses) */
int  sa2v_d3d9_fe_job_idle(const sa2v_fe_job *fj);                       /* 1 = post would not be refused for "slot busy" */
uint32_t sa2v_d3d9_fe_job_why(const sa2v_fe_job *fj);                    /* fj->why, readable from any thread */
const sa2v_gfx_state *sa2v_d3d9_fe_job_state(const struct sa2v_d3d9 *d); /* the calling thread's state shadow: its job's when bound, else &d->st */
uint32_t *sa2v_d3d9_fe_job_cgen(struct sa2v_d3d9 *d, int ps);            /* the calling thread's constant generations [256] (job's or d->cgen[ps]) */
/* counters: 0 posts, 1 refused posts, 2 splices, 3 refused splices (4 of them: generation moved), 5 cancels, 6 jobs DONE, 7 jobs FAILED,
 * 8 job draws, 9 job sets, 10 foreign calls, 11 closes before a resource change, 12 of them waited, 13 wait us, 14 killed before bind, 15 lazy */
extern uint32_t sa2v_d3d9_fe_job_n[16];
extern void (*sa2v_d3d9_fe_job_tap)(const sa2v_gfx_state *st, const sa2v_gfx_draw *g, const void *v, uint32_t vb, const void *ix, uint32_t ib);   /* every draw of a bound thread, with its resolved state (rpk verify) */
uint32_t sa2v_d3d9_fe_job_replay(const sa2v_gfx_state *want, const sa2v_gfx_draw *gd, const void *v, uint32_t vb, const void *ix, uint32_t ib);   /* bound thread: make the job's state equal to `want`, record the draw (rpk chunk replay) */
int sa2v_d3d9_fe_job_line(char *buf, int cap);   /* "MTFE ..." + sa2v_gfx_splice_n[]: the Vita engagement line (STOP block of main.c) */
extern int sa2v_d3d9_fe_job_mut;                 /* TEST ONLY (tests/test_fe_job.c): 1 bound set_rs drops its dirty bit, 2 post leaves the job state not all dirty (C-J1),
                                                    3 splice leaves the main state as it was (C-J2), 4 splice ignores the generation, 5 a bound texture bind goes to the main
                                                    device, 6 bound constants are always "changed", 7 a resource change does not close the open jobs,
                                                    8 a bound SetVertexShader / SetPixelShader goes to the main device */
#ifdef __cplusplus
}
#endif
#  endif
#endif
