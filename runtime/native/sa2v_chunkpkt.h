/* sa2v_chunkpkt.h: Phase 2 stages 2c / 2d for the Ninja chunk strips (helper H-D, 2026-10-28; PROPOSAL, default off).
 * docs/PHASE2_RENDER_PLAN.md 5 (2c, 2d), rules 8; packet contract docs/PHASE2_2A_CONTRACT.md + sa2v_packet.h.
 *
 * What the COM path does today (VERIFIED by reading sa2v_native_ninja2.c and the guest code 0x41C620 / 0x41C070 /
 * 0x867D60): per strip list, the native 0x42E1E0 copies, for every strip entry {int16 slot, u, v}, the slot's 6 dwords
 * (position + normal, already CPU-transformed or weighted by 0x42E440 / 0x42ED60 into the vertex array [0x25EFE48])
 * plus u, v * (1/255) into the guest UP buffer [0x1933EF8] + [0x1933F0C] (32 bytes per vertex), joins the strips into
 * one triangle strip with degenerate copies (0x41BCF0 + memcpy 0x7AB860), then 0x41C620 -> 0x41C070 -> device wrapper
 * 0x867D60: SetVertexDeclaration (cached), DrawPrimitiveUP(TRIANGLESTRIP, F04 - 2, buffer + [F08], 32),
 * SetStreamSource(0, NULL, 0, 0). The front end then copies the expanded bytes again into the GXM ring.
 *
 * 2c (this module): the COMPACT strip draw. The same draw is described as {unique vertices, 16-bit index list}:
 * every distinct strip entry (slot, u, v) becomes ONE 32-byte vertex with exactly the bytes the guest would have
 * written, and the expanded sequence (strip vertices, degenerate copies, the joint slot) becomes indices. Expanding the
 * compact form gives the guest's expanded buffer byte for byte (checked per draw in CPK_VERIFY mode), so the GPU sees
 * the same vertex attributes for every triangle corner in the same order: the render is identical by construction.
 * Nothing is cached across draws (every draw is rebuilt from live guest memory): no invalidation rule is needed beyond
 * the per-draw refusal checks below (table V rows in work/phase2/hd/HEADER_PROPOSALS.md, copied at the end of this file).
 *
 * 2d (GPU transform of cached rigid strips with the node matrix as a constant lane): NOT implemented. Host probe
 * (tools/chunkpkt/probe.c, VERIFIED, City Escape 1,200 frames): 72 % of the uploaded strip vertices are rigid; model-
 * space vertex x node matrix recomputed UNFUSED in dp4 order equals the upload bit for bit (2.71 M of 2.71 M), but with
 * FMA only 24 % match (position + normal). Whether the Vita's shader compiler / USSE fuses multiply-add is UNVERIFIED,
 * so byte-identical renders cannot be shown on the host: stopped as instructed (RESULT.md: the Vita test that decides).
 *
 * Switch: chunkdraw bit CDW_CHUNKPKT (131072, lead 2026-10-28; run.cfg chunkdraw=N), default off. sa2v_chunkpkt_mode (below)
 * is set from it by the hook (CPK_ON) or from env/run.cfg for diagnostics (CPK_VERIFY, CPK_EXPAND).
 *
 * Rules (from sa2v_packet.h P1-P6, applied here):
 *   K1 guest addresses are keys only: the pending draw stores the guest pointer DrawPrimitiveUP will receive and
 *      compares it; compact bytes are host copies made at build time (P1).
 *   K2 the pending draw lives from its build in 0x42E1E0 to the DrawPrimitiveUP inside the same 0x42E1E0 call
 *      (0x41C620 -> 0x41C070 -> 0x867D60); it is cleared when 0x41C620 returns, taken or not (never spans a
 *      render-target change, P2).
 *   K3 refused (the original native runs, counted in sa2v_cpk_stats.refused[]): display-list cache flag [0x1A5570A]
 *      set, F04 != 0 at entry (a strip already open), strip count 0, vertex size [[0x174F7E8] + 24h] != 32, expanded
 *      vertices <= 8 (the HUD / wipe heuristics of sa2v_hud.c read UP vertices of 3..8-vertex draws), more than
 *      SA2V_CPK_MAXV expanded vertices, a joint slot the guest would leave unwritten (stale bytes), a negative slot
 *      index (the native forms g + (idx << 5) + varr without 32-bit wrap: not reproducible as a guest address), (P5).
 *   K4 front-end coherence (P4, C1-C5): the COM sequence (SetVertexDeclaration, DrawPrimitiveUP, SetStreamSource) is
 *      the guest's own, unchanged; only the backend's draw_up receives the compact indexed form instead of the
 *      expanded bytes. sa2v_d3d9 st, refcounts, dirty bits and stats are therefore those of the COM path.
 *   K5 built and consumed on main inside one call chain; draw_up copies the bytes (gfx thread ring) before returning,
 *      so the scratch is reused by the next build (P6).
 */
#ifndef SA2V_CHUNKPKT_H
#define SA2V_CHUNKPKT_H
#include <stdint.h>

#define CDW_CHUNKPKT     131072u  /* chunkdraw bit (sa2v_chunkdraw.h); needs nothing else */
#define SA2V_CPK_MAXV    16384u   /* expanded vertices per draw (neon33: raised 4096->16384 for high-poly skins like Scourge) */
#define SA2V_CPK_STRIDE  32u      /* the only vertex size handled (position, normal, u, v) */

enum { CPK_OFF = 0,
       CPK_ON = 1,       /* compact draw; the guest UP buffer is NOT written; the front end takes the pending draw */
       CPK_VERIFY = 2,   /* diagnostic: build the compact form, run the original native, compare per draw (no change) */
       CPK_EXPAND = 4 }; /* with CPK_ON, research only: also write the expanded bytes into the guest buffer (the host
                          * recorder then sees the original blob: D3D9 stream + memhash vs off prove K3/K4 exact) */
extern int sa2v_chunkpkt_mode;

/* ---------------------------------------------------------------------------------------------- the compact draw */
struct sa2v_gfx_fill;
typedef struct {
    uint32_t guest_ptr;      /* KEY: base + [F08], the pointer DrawPrimitiveUP receives */
    uint32_t prim_count;     /* F04 - 2 (D3DPT_TRIANGLESTRIP) */
    uint32_t nexp;           /* expanded vertices (F04) = index count */
    uint32_t nvtx;           /* unique vertices */
    const uint8_t  *vtx;     /* nvtx * 32 bytes, host scratch (NULL when deferred: `fill` writes them) */
    const uint16_t *idx;     /* nexp indices (< nvtx), host scratch */
    const uint16_t *slot;    /* nvtx slots and 2 * nvtx UV floats in the topology cache arena (NULL: not cached); */
    const float    *uv;      /*   valid until the arena is flushed (the flush calls sa2v_cpk_sync first) */
    const struct sa2v_gfx_fill *fill;   /* deferred vertex jobs (sa2v_vtxjob.h): the job that writes vtx; NULL = vtx valid */
    uint32_t stride;         /* bytes per vertex of vtx: 32 (0x42E1E0) or 24 (0x42E750, cpk_e750: position, dword at +18h, u, v) */
    uint32_t gpu, gbase, gstart;   /* NCE (sa2v_nce.c): gpu = block + 1 when the draw comes from the static geometry arena (vtx / idx / fill are then unused:
                                    * the front end draws DrawIndexedPrimitive(base_vertex gbase, start_index gstart) from the block's buffers); 0 = a normal compact draw */
} sa2v_cpk_draw;
extern int sa2v_cpk_allow_small;   /* NCE build: strips of <= 8 expanded vertices are built (and cached) too; the front end's HUD heuristics only read UP draws, a static draw bypasses them */

/* Inputs of one 0x42E1E0 call, read from the guest at its entry (g = guest memory base). */
typedef struct {
    uint32_t list;           /* EAX: the strip list */
    uint32_t nstrip;         /* [E+8] & 3FFFh */
    uint32_t varr;           /* [E+4]: the vertex array (20h per slot) */
    uint32_t uv16;           /* EBX != 0: u, v >> 4 */
    uint32_t base, off;      /* [0x1933EF8], [0x1933F0C] */
    uint32_t kind;           /* 0 = 0x42E1E0 (32-byte vertices, 6-byte entries); 1 = 0x42E750 (24-byte vertices: x y z quieted, dword at slot+18h, u, v; entries 6 + 2 * skip bytes);
                              * costfps (cpk_slot=): 2 = 0x42F2B0 (24-byte vertices = the slot's 6 dwords, entries 2 + 2 * skip), 3 = 0x42F0B0 (the same, entries 6 + 2 * skip) */
    uint32_t skip;           /* kinds 1-3: bits 14-15 of the strip count word */
} sa2v_cpk_in;

/* Final guest values the original would leave (globals and frame cells; the hook writes them). */
typedef struct {
    uint32_t f0c, f04, f08, f10, f14, f00, efc;  /* 0x1933F0C .. before 0x41C070 resets F04..F14 / EFC / F00 */
    uint32_t last_sv;        /* frame cell E-8 (kind 1: E-0Ch): the last entry's (u16 >> 4 or not) v as int32 */
    uint32_t last_slot;      /* the slot index of the last entry (kind 1: its y, quieted, is the frame cell E-10h) */
} sa2v_cpk_globals;

/* Build the compact form. Pure function of guest memory (reads only). Returns 0 on success, else the refusal reason
 * (SA2V_CPK_R_*), in which case nothing is valid and the caller runs the original native. */
enum { SA2V_CPK_R_OK = 0, SA2V_CPK_R_DLFLAG, SA2V_CPK_R_OPEN, SA2V_CPK_R_NOSTRIP, SA2V_CPK_R_VSIZE, SA2V_CPK_R_SMALL,
       SA2V_CPK_R_BIG, SA2V_CPK_R_STALE, SA2V_CPK_R_NEG, SA2V_CPK_R_N };
int sa2v_cpk_build(const uint8_t *g, const sa2v_cpk_in *in, uint32_t vsize, sa2v_cpk_draw *out, sa2v_cpk_globals *gl);
/* As sa2v_cpk_build; defer = 1 (deferred vertex jobs): when the topology is in the cache arena, the slot bytes are NOT
 * read (out->vtx = NULL; out->slot / out->uv name the arena copies for the gather job); otherwise sa2v_cpk_sync() is
 * called before the slots are read and out->vtx is valid as with defer = 0. */
int sa2v_cpk_build2(const uint8_t *g, const sa2v_cpk_in *in, uint32_t vsize, sa2v_cpk_draw *out, sa2v_cpk_globals *gl, int defer);
extern void (*sa2v_cpk_sync)(void);   /* NULL, or (vtx_jobs on) wait until no queued job reads the vertex array / the arena */
int sa2v_chunkpkt_mode_now(void);     /* sa2v_chunkpkt_hook.c: the effective mode (CPK_* bits) */
uint8_t *sa2v_cpk_scratch(void);      /* the build's SA2V_CPK_MAXV * 32-byte vertex scratch (free after a deferred build until
                                       * the next build: the front end's fill destination without draw_up_fill) */
extern int sa2v_cpk_nocache;   /* tests: 1 = always the full build (no topology cache) */
/* Expand a compact draw (the bytes the guest would have written from base + f08 on): nexp * d->stride bytes into dst. */
void sa2v_cpk_expand(const sa2v_cpk_draw *d, uint8_t *dst);
/* Direct zero-copy gather into an arbitrary destination buffer (e.g. GXM UP ring) without touching s_vtx. */
void sa2v_cpk_gather_to(uint8_t *dst, const uint8_t *g, uint32_t varr, uint32_t nvtx, const uint16_t *slot, const float *uv, uint32_t kind);

/* ---------------------------------------------------------------------------------------------- front-end hook
 * Pending draw set by the 0x42E1E0 hook in CPK_ON mode; sa2v_d3d9.c m_DrawPrimitiveUP calls take() right before its
 * BE(d, draw_up, ...) with the guest pointer, primitive type, count and stride it received. Match (type 5, pointer,
 * count, stride 32, and the front end did not substitute the vertex pointer) -> 1 and *out = the compact draw (the caller
 * then passes it as an indexed UP draw: indexed = 1, index_format = 101 (INDEX16), min_vertex = 0, vertices = nvtx).
 * No match -> 0 (the caller draws as before). */
extern volatile int sa2v_cpk_pending;   /* nonzero while a pending draw exists: the front end's one-load fast test */
int  sa2v_chunkpkt_take(uint32_t guest_ptr, uint32_t prim, uint32_t prim_count, uint32_t stride, sa2v_cpk_draw *out);
void sa2v_chunkpkt_set_pending(const sa2v_cpk_draw *d);
int  sa2v_chunkpkt_clear_pending(void);   /* returns 1 if the pending draw was NOT taken (counted as lost) */
/* research builds only (CPK_ON|CPK_EXPAND, where the guest buffer holds the expanded bytes too): the taken compact draw
 * expands to exactly the bytes DrawPrimitiveUP received (counts take_ok / take_bad) */
void sa2v_chunkpkt_check_take(const sa2v_cpk_draw *d, const uint8_t *v);
void sa2v_chunkpkt_dump(void (*sink)(const char *));   /* sa2v_chunkpkt_hook.c: one CHUNKDRAW CHUNKPKT line */

/* ---------------------------------------------------------------------------------------------- stats */
typedef struct {
    uint32_t calls, built, taken, lost, refused[SA2V_CPK_R_N];
    uint32_t verify_ok, verify_bad, verify_glob_bad;   /* CPK_VERIFY */
    uint32_t take_ok, take_bad;                        /* research: sa2v_chunkpkt_check_take (CPK_ON|CPK_EXPAND) */
    uint64_t exp_verts, uniq_verts;                    /* sum over built draws */
    uint32_t cache_hit, cache_miss, cache_flush;       /* topology cache (sa2v_chunkpkt.c) */
    uint32_t max_exp, arena_hiwater;                   /* largest draw built (expanded vertices), arena bytes used */
} sa2v_cpk_stats;
extern sa2v_cpk_stats sa2v_cpk_stats_g;

/* ---------------------------------------------------------------------------------------------- cpk_cache (sealed entries)
 * run.cfg cpk_cache=0 (default: the strip-list bytes are compared on every cache use), 1 (sealed: an entry is reused on its key alone; every
 * source that can change guest bytes reports the range with sa2v_cpk_wr_range first, which kills the overlapping entries), 2 (verify: the
 * cpk_cache=0 draw, plus a fresh build compared byte for byte with every entry cpk_cache=1 would reuse). Design and proof: sa2v_chunkpkt.c,
 * docs/CPKCACHE_20261115.md. cpk_cache_mut=1..3: verify mutants (must be caught). */
extern int sa2v_cpk_cache, sa2v_cpk_cache_mut;
void sa2v_cpk_cache_set(int v);                      /* run.cfg / ab_live (main thread, between frames): also installs the heap / ReadFile reports */
extern int sa2v_cpk_nocopy;   /* costfps (run.cfg cpk_nocopy=): sealed entries without the list-byte copy: 0 none, 1 kinds 2 / 3 (default), 2 every kind (a list once rewritten in place keeps its copy) */
extern int sa2v_cpk_uvref;    /* Wave 20 (run.cfg cpk_uvref=1): in-place UV refresh for 0x795D60 UV-scrolled strip lists (0 kills & rebuilds) */
void sa2v_cpk_cache_dump(void (*sink)(const char *)); /* CPKCACHE line */
void sa2v_cpk_wr_check(const uint8_t *g, uint32_t lo, uint32_t hi);   /* in-place writers: sealed entries there whose bytes changed die */
void sa2v_cpk_wr_uv(const uint8_t *g, uint32_t base, uint32_t w, int32_t n, int32_t k, uint32_t lo, uint32_t hi); /* Wave 20: UV-only 0x795D60 check */
uint32_t sa2v_cpk_poly_extent(const uint8_t *g, uint32_t p, uint32_t cap);
/* chunk_fuse range scan through the sealed cache: scan = the interpreter's walk (sa2v_native_ninja2.c cf_vscan, `end` = the byte after the last
 * one it read); cpk_cache 0: scan; 1: a sealed entry or scan + seal; 2: scan, and every entry 1 would use compared (vr_ok / vr_bad) */
typedef int (*sa2v_vscan_fn)(const uint8_t *g, uint32_t list, uint32_t cw, uint32_t vb, int kind, uint32_t *lo, uint32_t *hi, uint32_t *end);
int sa2v_cpk_vrange(const uint8_t *g, int kind, uint32_t list, uint32_t cw, uint32_t vb, uint32_t *lo, uint32_t *hi, sa2v_vscan_fn scan);
void sa2v_cpk_wr_range(uint32_t lo, uint32_t hi);   /* guest bytes [lo, hi) are about to change / may be reused: cheap when nothing sealed is near */
typedef struct {
    uint32_t sealed, sealed_hit;                    /* entries sealed at insert, uses taken on the key alone (cpk_cache=1) */
    uint32_t wr_near, wr_gran, killed;              /* range reports inside the sealed bounding range / touching a marked granule / entries killed */
    uint32_t verify_ok, verify_bad, verify_stale;   /* cpk_cache=2 */
    uint32_t scene_drops;                           /* GameMode / GameState changes (every entry dropped) */
    uint32_t chk, chk_killed;                       /* in-place writer checks (sa2v_cpkwrap.c) / entries they killed (bytes changed) */
    uint32_t guard_fail, evict;
    uint32_t vr_sealed, vr_hit, vr_killed, vr_ok, vr_bad;  /* chunk_fuse range scan cache (sa2v_cpk_vrange) */
    uint32_t uv_marked, uv_refreshed;                      /* Wave 20: UV-only dirty marks & lazy in-place refreshes */
} sa2v_cpk_cache_stats;
extern sa2v_cpk_cache_stats sa2v_cpk_cache_st;
#if !defined(__arm__) && !defined(__vita__)
extern void (*sa2v_cpk_seal_note)(uint32_t list, uint32_t len), (*sa2v_cpk_kill_note)(uint32_t list, uint32_t len), (*sa2v_cpk_wr_note)(uint32_t lo, uint32_t hi), (*sa2v_cpk_use_note)(uint32_t list);   /* host census only */
extern uint64_t (*sa2v_cpk_clock)(void); extern uint64_t sa2v_cpk_hostt[8];
#endif

/* ---------------------------------------------------------------------------------------------- table V rows
 * | Source of change | Field(s) | Rule | Validity | Flip test (test_chunkpkt.c) |
 * | Strip list bytes (count, slot index, u, v; UV scroll or animation writing the list) | idx, vtx (uv), nexp | rebuilt
 *   every draw from live memory, never cached | - (no cache) | T3 flip an entry's slot / u / v / count between two builds
 * | Vertex slot contents (CPU transform, weights, morphs: 0x42E440 / 0x42ED60 / 0x42ECD0 / 0x42F4F0) | vtx (pos,
 *   normal) | copied at build time, never cached | - | T4 change a slot between two builds
 * | UV mode (EBX), vertex format pointer [0x174F7E8], its size +24h | vtx uv, refusal | read per draw; size != 32
 *   refused | - | T5 uv16 on/off; size 24 -> refused
 * | Guest UP buffer base / offset [0x1933EF8] / [0x1933F0C] | guest_ptr (KEY), f0c..f14 | read per draw | - | T6 offsets
 * | Open strip (F04 != 0), display-list cache flag [0x1A5570A] | refusal | checked per draw | - | T7
 * | Pending draw vs DrawPrimitiveUP arguments (pointer, type, count, stride) | whole draw | exact match or not taken;
 *   cleared when 0x41C620 returns | K2 | T8 mismatching pointer / count / stride / type -> not taken; T9 lost count
 * | Resource lifetime / render target / Reset | none (no GPU resource is kept; the draw is consumed inside one call
 *   chain) | - | - | - */
#endif
