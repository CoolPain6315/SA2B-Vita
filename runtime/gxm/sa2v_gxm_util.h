/* Portable helpers of the GXM backend (compiled on the Mac and the Vita; no GXM calls): shader hashing, texture swizzling,
 * register-map and vertex-declaration parsing. Unit-tested on the host (gxm/test_gxm_util.c). */
#ifndef SA2V_GXM_UTIL_H
#define SA2V_GXM_UTIL_H
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* First 12 hex digits of SHA-256 over the bytes: the shader name used by tools/shaders/extract*.py and make_shader_cache.py. */
void sa2v_gxm_sha12(const void *p, uint32_t n, char out[13]);

/* Morton (swizzled) index of block (x,y) in a bw x bh block grid, y in the even bits (VERIFIED on the Vita, stage 1); non-square grids
 * continue linearly along the longer axis. */
uint32_t sa2v_gxm_morton(uint32_t x, uint32_t y, uint32_t bw, uint32_t bh);
/* Precompute the independent X/Y portions of Morton addresses for a rectangle. */
void sa2v_gxm_morton_axes(uint32_t *x_axis, uint32_t x0, uint32_t nx,
                          uint32_t *y_axis, uint32_t y0, uint32_t ny,
                          uint32_t bw, uint32_t bh);

/* A8R8G8B8 / X8R8G8B8 level -> swizzled pw x ph texture. The source (sw x sh, row stride `pitch`) is replicated if it is smaller
 * (tiny textures are padded to the 8x8 minimum this way). force_alpha: write alpha = 255 (X8R8G8B8). */
void sa2v_gxm_swizzle_argb(uint8_t *dst, uint32_t pw, uint32_t ph, const uint8_t *src, uint32_t sw, uint32_t sh, uint32_t pitch, int force_alpha);
/* DXT level (bw x bh blocks of bs bytes, source row stride `pitch` bytes) -> Morton-ordered blocks. */
void sa2v_gxm_swizzle_blocks(uint8_t *dst, uint32_t bw, uint32_t bh, uint32_t bs, const uint8_t *src, uint32_t pitch);

/* ---- register map (see make_shader_cache.py): constant ranges, samplers, vertex inputs, host defaults, selector lanes ---- */
#define SA2V_GXM_MAXR   128
#define SA2V_GXM_MAXSMP 8
#define SA2V_GXM_MAXIN  12
#define SA2V_GXM_MAXSEL 16
#define SA2V_GXM_MAXJ   4                      /* J lines: input selector lanes of a pixel program */
#define SA2V_GXM_MAXO   8                      /* O lines: constant output lanes of a vertex program */
typedef struct {
    int nconst, nrange, nsamp, nin, nsel, ndef;
    /* linked specialisation (make_shader_cache.py "L 1" maps; older maps have linked = 0 and none of these) */
    int linked;                                /* the map carries Q/P lines: out_mask / in_mask are complete */
    uint32_t out_mask, in_mask;                /* VS outputs written (Q) / PS inputs read (P), sa2v_gxm_sem_bit bits */
    int nj; uint8_t j_usage[SA2V_GXM_MAXJ], j_index[SA2V_GXM_MAXJ], j_lane[SA2V_GXM_MAXJ];
    int no; struct { uint8_t usage, index, lane, reg, rlane; } oc[SA2V_GXM_MAXO];
    int rng[SA2V_GXM_MAXR][3];                 /* d3d_first, count, array_first */
    int samp_reg[SA2V_GXM_MAXSMP];
    struct { int usage, index; char name[24]; } in[SA2V_GXM_MAXIN];
    uint8_t sel_reg[SA2V_GXM_MAXSEL], sel_lane[SA2V_GXM_MAXSEL];
    struct { int idx; float v[4]; } def[16];
    char err[64];
} sa2v_gxm_map;
int sa2v_gxm_map_parse(sa2v_gxm_map *m, const char *text);   /* 0 ok, -1 malformed (m->err says why) */
/* Varying bit of a semantic: TEXCOORDi -> bit i, COLORi -> 8 + i, FOG -> 10; 0 for others (POSITION, PSIZE: never pruned). */
uint32_t sa2v_gxm_sem_bit(int usage, int index);
#define SA2V_GXM_DYN 0xFFFFFFFFu               /* J key value: the paired vertex program does not make this lane a draw constant */
/* Linked pixel variant key (config ps_ivar): ps->nsel K lanes from the pixel register file, then ps->nj J lanes, each the vertex
 * register lane that the vertex program copies to that output (O line), or SA2V_GXM_DYN. Returns the key length, or -1 when no J
 * lane is a draw constant (use the plain K variants). */
int sa2v_gxm_ivar_key(const sa2v_gxm_map *ps, const float (*psf)[4], const sa2v_gxm_map *vs, const float (*vsf)[4], uint32_t *key);
/* Pruning (config vs_prune): 1 and *keep = the outputs the pixel program reads, if the vertex program writes others; else 0. */
int sa2v_gxm_prune_mask(const sa2v_gxm_map *vs, const sa2v_gxm_map *ps, uint32_t *keep);
/* vs_fold (run.cfg vs_fold, branch vs-fold 2026-12-04): folded vertex programs. <stem>.fold (tools/gpu2/vsfold_pkg.py) lists the fold lanes
 * ("L c40.x c42.x ...": constant lanes that only select code paths, here VS 5507's ten K lanes plus the per-light flags c70-73.x / c78-81.x
 * that the K lines leave out because the light loop reads them through aL) and one row per folded program "<variant> <bits|*> ...": a '*'
 * lane matches any value (proven don't-care for that row). A separate file, so eboots without vs_fold never see more K lanes than they
 * can parse (SA2V_GXM_MAXSEL). Parse: rows kept up to SA2V_GXM_FOLD_ROWS; returns the row count, -1 malformed (no / bad L line). */
#define SA2V_GXM_FOLD_LANES 24
#define SA2V_GXM_FOLD_ROWS  48
typedef struct {
    int nl; uint8_t reg[SA2V_GXM_FOLD_LANES], lane[SA2V_GXM_FOLD_LANES];
    int nrow; struct { uint32_t key[SA2V_GXM_FOLD_LANES]; uint32_t any; char name[64]; } row[SA2V_GXM_FOLD_ROWS];   /* any: bit i = lane i is '*' */
} sa2v_gxm_fold;
int sa2v_gxm_fold_parse(sa2v_gxm_fold *f, const char *text);
/* the draw's fold key (float32 bits of every fold lane) and the first row it matches (-1 none) */
void sa2v_gxm_fold_key(const sa2v_gxm_fold *f, const float (*regs)[4], uint32_t *key);
int sa2v_gxm_fold_match(const sa2v_gxm_fold *f, const uint32_t *key);

/* Near-plane clip (run.cfg near_clip, pt121 2026-11-21): D3D9 clips primitives to 0 <= z <= w, GXM does not clip at z = 0, so geometry
 * between the eye and D3D's near plane was drawn (huge, depth clamped in front of everything). Returns a malloc'd copy of a generated
 * vertex program text with a user clip distance `float out out_clp0[1] : CLP0` (after the last output parameter) = the POSITION
 * output's z (after the last output copy): byte-identical to tools/shaders/add_near_clip.py / sm3_to_cg.py --near-clip. NULL = left
 * as is (already clipped, not a generated vertex program, no single POSITION output or no `out_oN = oN;` copy) or out of memory. */
int sa2v_gxm_vs_const_w(const char *src, int pos);   /* 1: position w of output o<pos> is a constant (screen-space program; near_clip skips it) */
char *sa2v_gxm_near_clip_vs(const char *src);
/* run.cfg near_clip default (sa2v_gfx_gxm.c: `int sa2v_near_clip = SA2V_NEAR_CLIP_DEFAULT;`): 0 off, 1 every vertex program clipped (pt122: removed the life icon,
 * City Escape posters and Aquatic Mine water), 2 clipped sibling programs only while an event scene is up (the ARK hangar slab, pt28 Vita A/B). The
 * fix must not depend on the card's run.cfg (it was lost once that way): test_gxm_util fails if this goes back to 0. */
#define SA2V_NEAR_CLIP_DEFAULT 2

/* rv2i (docs/RV2_STAGE1.md "rv2i"): GPU instancing of one generated vertex program. Returns a malloc'd copy of `src` in which every LITERAL
 * read uC[k] of the array slot of a D3D register in regs[0..nregs) becomes a per-instance vertex attribute `float4 i_c<reg>` (new parameters at
 * the front of main's list, no semantic, as the mask VS text). Registers the program does not read (no slot in the map) are left out; *nout /
 * out_regs[] = the registers that became attributes, in attribute order. NULL (why says why) when: not a generated vertex program, a register's
 * slot is a def constant, more than `max_in` inputs would result, or a RELATIVE read (uC[aL + n], uC[<expr> + n]) can reach an instanced slot:
 * the map range holding n must hold no instanced slot, and for aL reads n + every aL value of every `int aL = I + lpK * S;` loop
 * (`for (int lpK = 0; lpK < N; lpK++)`) must stay inside that range. */
char *sa2v_gxm_inst_vs(const char *src, const sa2v_gxm_map *m, const int *regs, int nregs, int max_in, int *out_regs, int *nout, char *why, size_t whyn);

/* ps_cheap (run.cfg ps_cheap, 2026-12-03, branch ps-cheap): a cheaper pixel-program text that computes the SAME colour, used by the backend
 * as a per-draw sibling program. Returns a malloc'd rewrite of a generated pixel program, or NULL when none of the requested rewrites
 * applies (*done = the rewrites applied, SA2V_PSCHEAP_* bits; why says why the C70 one did not apply).
 *  SA2V_PSCHEAP_C70: the stage programs end with `R.xyz = (S.xyz * cN.QQQ);` (cN.Q = the literal 0.9090909361839294, the exponent of the
 *    game's pow(colour, 1/1.1), between the last of exactly 3 `log2(abs(` and 3 `exp2(`) and `oC0.xyz = (T.xyz * uC[k].xyz);`, uC[k] =
 *    D3D c70 (the colour multiplier, 1.0 on every recorded draw). The rewrite moves the c70 read into the exponent multiply:
 *    `R.xyz = (S.xyz * (cN.QQQ * uC[k].xyz));` and `oC0.xyz = T.xyz;`. The new product is uniform-only (computed once per draw by the
 *    compiler's secondary program), so the per-pixel multiply by c70 (2 USSE instructions: 98fa jN vs jfN GXPs) is gone. ONLY EXACT when
 *    c70.xyz == (1,1,1) bit for bit: then cN.Q * 1.0f == cN.Q and T * 1.0f == T in IEEE-754, so every value is the same as before; the
 *    caller must use the result only for such draws. Requires: exactly one map range covering c70 (count 1), not a def slot, and uC[k]
 *    read only on that last line (so the array keeps its size and layout).
 *  SA2V_PSCHEAP_SEL: `lerp(cA.a, cB.b, (float)(X >= 0.0))` with two literal lanes for which every lerp lowering is exact at weight 0 and
 *    1 (b - a exact in float32, a + (b - a) == b: the receivers' shadow factor 1.0 / 0.25) becomes `((X >= 0.0) ? cB.b : cA.a)`: the
 *    same value (D3D cmp semantics), a conditional move instead of a conditional move + a multiply-add. Valid for every draw. */
#define SA2V_PSCHEAP_C70 1
#define SA2V_PSCHEAP_SEL 2
char *sa2v_gxm_cheap_ps(const char *src, const sa2v_gxm_map *m, int flags, int *done, char *why, size_t whyn);

/* ---- vertex layout (stream 0 only) ---- */
typedef struct { int n; struct { int off, type, usage, index; } el[16]; int end; char why[48]; } sa2v_gxm_layout;   /* n = -1: unusable */
int sa2v_gxm_layout_from_decl(sa2v_gxm_layout *l, const uint8_t *decl, uint32_t bytes);   /* D3DVERTEXELEMENT9 array; 0 ok, -1 unusable */
int sa2v_gxm_layout_from_fvf(sa2v_gxm_layout *l, uint32_t fvf);
int sa2v_gxm_decl_type_bytes(int t);                           /* D3DDECLTYPE size in bytes, 0 = unsupported */

/* D3D primitive helpers */
uint32_t sa2v_gxm_index_count(uint32_t prim, uint32_t prim_count);   /* vertices (or indices) a draw of this primitive consumes */
/* Split a non-indexed draw of `total` vertices that is longer than the sequential index list (`max` vertices) into chunks.
 * Chunk k starts at source vertex *first and has the returned vertex count (0 = no chunk k: past the end, or the primitive
 * cannot be split: fans, line strips). Strip chunks overlap by two vertices and start at even offsets (winding preserved). */
uint32_t sa2v_gxm_seq_chunk(uint32_t prim, uint32_t total, uint32_t max, uint32_t k, uint32_t *first);
/* Expand a D3D line strip's source indices into the line-list pairs expected by GXM.
 * src == NULL means the sequential vertex indices 0..source_count-1. Returns output
 * index count, or 0 for invalid/undersized input. index_size is 2 or 4 bytes. */
uint32_t sa2v_gxm_expand_line_strip(void *dst, uint32_t dst_bytes, const void *src,
                                    uint32_t source_count, uint32_t index_size);

/* Mip choice of tex_with_sampler (sa2v_gfx_gxm.c) for a texture with gx_levels usable levels and D3DSAMP_MIPFILTER `mipfilter`
 * (0 NONE, 1 POINT, 2 LINEAR), run.cfg mip_none (1 default, 0 old, 2 trilinear). Returns 1 = enable the GXM mip filter;
 * *level0 = 1: the sampled descriptor is cut to level 0 (sceGxmTextureSetMipmapCount 0), as D3D samples level 0 only with
 * MIPFILTER NONE. Both 0 with gx_levels > 1 = GXM nearest-mip selection: the pre-2128036e behaviour that drew the Stage Select
 * stage name as a tiny mip (rel43, once sa2v_dxtmip.c gave the 1-level DDS sprites their chains). Host test: tests/test_mipnone.c. */
static inline int sa2v_gxm_mip_mode(int gx_levels, uint32_t mipfilter, int mip_none, int *level0) {
    *level0 = gx_levels > 1 && mipfilter == 0 && mip_none == 1;
    return gx_levels > 1 && (mipfilter != 0 || mip_none == 2);
}
/* tex_bilin (run.cfg tex_bilin=0|1, default 0; live A/B key tex_bilin; branch gpu-trims 2026-12-04): GPU texture-time lever. 1 = a draw
 * whose sampler asks MIPFILTER POINT or LINEAR on a mip chain gets GXM nearest-mip selection (mip filter DISABLED, levels kept) instead of
 * the blend between two levels (trilinear: two bilinear lookups per tap on the SGX texture unit). That is D3DTEXF_POINT mip filtering =
 * the PC game's own "bilinear" texture-filter setting (cnf_def.h); for MIPFILTER POINT draws it is the exact D3D behaviour. NOT exact for
 * LINEAR draws: where a surface crosses a mip boundary the colour steps between the two levels instead of blending (a faint line across
 * long floors/walls at a distance); level 0 up close is identical. MIPFILTER NONE draws (level 0 only, mip_none) and textures without a
 * chain are never touched. Returns the new `mip` (0 = nearest-mip). Host test: tests/test_mipnone.c. */
static inline int sa2v_gxm_mip_bilin(int mip, int gx_levels, uint32_t mipfilter, int tex_bilin) {
    return (tex_bilin && gx_levels > 1 && mipfilter != 0) ? 0 : mip;
}

/* ---- shadow-mask BORDER emulation (run.cfg mask_border=, sa2v_gfx_gxm.c scene_end; host test tests/test_maskborder.c) ----
 * The game samples its projected-shadow masks (512x512 render targets; PS 0750 writes 1.0 where the shadow is, 0 = no shadow)
 * with D3DTADDRESS_BORDER, border colour 0 (docs/GFX_PERF_LOG.md, Render Fix rf_graphics.c): a receiver whose projective
 * coordinates fall outside [0,1] gets 0 = no shadow. GXM rejects the border modes for these targets, so tex_addr maps BORDER
 * to CLAMP: outside [0,1] the receiver gets the mask's EDGE texel. While the edge holds no shadow both agree; when the shadow
 * reaches the edge, CLAMP smears that edge texel over every receiver beyond it (a dark band or quadrant across the stage).
 * Keeping the outermost texel ring at 0 makes CLAMP return 0 outside [0,1], i.e. BORDER colour 0 (nearest: exactly; bilinear:
 * the last half texel blends with 0 as BORDER does).
 * Ring rectangles in GXM surface pixels (the backend draws them with the target's scale set to 1, so a mask_res surface smaller
 * than the D3D texture still gets exactly one texel): order top, bottom, left, right. Returns 1, or 0 for a degenerate surface. */
typedef struct { int32_t left, top, right, bottom; } sa2v_gxm_irect;
static inline int sa2v_gxm_border_ring(uint32_t gw, uint32_t gh, sa2v_gxm_irect r[4]) {
    if (gw < 3 || gh < 3) return 0;
    const int32_t W = (int32_t)gw, H = (int32_t)gh;
    r[0] = (sa2v_gxm_irect){0, 0, W, 1};        r[1] = (sa2v_gxm_irect){0, H - 1, W, H};
    r[2] = (sa2v_gxm_irect){0, 1, 1, H - 1};    r[3] = (sa2v_gxm_irect){W - 1, 1, W, H - 1};
    return 1;
}
/* mask_border=2 diagnostic: texels of the outermost ring of a LINEAR surface (w x h, `stride` texels per row, bpp 1 or 4) whose
 * first byte (.x, the only channel the receivers read) is non-zero = shadow on the edge. */
static inline uint32_t sa2v_gxm_edge_count(const uint8_t *mem, uint32_t w, uint32_t h, uint32_t stride, uint32_t bpp) {
    if (!mem || w < 2 || h < 2) return 0;
    uint32_t n = 0;
    for (uint32_t x = 0; x < w; x++) { n += mem[(size_t)x * bpp] != 0; n += mem[((size_t)(h - 1u) * stride + x) * bpp] != 0; }
    for (uint32_t y = 1; y + 1u < h; y++) { n += mem[(size_t)y * stride * bpp] != 0; n += mem[((size_t)y * stride + w - 1u) * bpp] != 0; }
    return n;
}

#ifdef __cplusplus
}
#endif
#endif
