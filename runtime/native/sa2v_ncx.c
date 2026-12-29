/* sa2v_ncx.c: NCX (sa2v_ncx.h): GPU transform + static geometry for the rigid unflagged chunk models; host census of the 0x42D500 calls (SA2V_NCX_CENSUS=1). */
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include "sa2v_ncx.h"
#include "../platform/sa2v_tp.h"

typedef uint8_t u8;   /* p2-ncxov (ncx_ovf, end of file; declared on this line so no function moves: PGO): */ static uint32_t ncx_ov_hash(const uint8_t *g, const struct ncx_model *m); static uint32_t ncx_ov_pf(const uint8_t *g, const struct ncx_model *m, int heads) __attribute__((pure, noipa));
static inline uint32_t rd32(const u8 *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static inline uint32_t rd16(const u8 *p) { uint16_t v; memcpy(&v, p, 2); return v; }
static inline int32_t rd16s(const u8 *p) { int16_t v; memcpy(&v, p, 2); return v; }
static inline float rdf(const u8 *p) { float v; memcpy(&v, p, 4); return v; }
static int in_guest(uint32_t a) { return a >= 0x00400000u && a < 0x0C000000u; }

int sa2v_ncx_mode, sa2v_ncx_prob = 1;   /* Wave 56: 1-pass hash confirmation (was 2; still hashes 32 frames before sealing + probe_ok every frame) */
int sa2v_ncx_vskip; unsigned sa2v_ncx_nstale; int sa2v_ncx_fast;
void sa2v_n29_xform(u8 *o, const u8 *m, const u8 *v, int32_t n, int p24) __attribute__((weak));
void sa2v_n29_xform_pos(u8 *o, const u8 *m, const u8 *v, int32_t n, int p24) __attribute__((weak));
int sa2v_ncx_shd;
int sa2v_ncx_vw;   /* (the twin and its verify: sa2v_native_ninja2.c) */
extern uint32_t sa2v_ncx_vw_st[4] __attribute__((weak)); extern int sa2v_ncx_vw_mut __attribute__((weak));
int  sa2v_n29_pc24(const void *state) __attribute__((weak));
extern void (*sa2v_cpk_sync)(void) __attribute__((weak));
ncx_ctx *sa2v_ncx_top;
int  sa2v_d3d9_nce_block(uint32_t k, uint32_t vb_bytes, uint32_t ib_bytes) __attribute__((weak));
void sa2v_d3d9_nce_put(uint32_t k, int is_ib, uint32_t off, const void *data, uint32_t n) __attribute__((weak));
extern int sa2v_nce_blocks __attribute__((weak));
int sa2v_ncx_seal = 1;   /* 12-13: seal static NCX models after 32 clean passes (keeps 8-word probe_ok, skips full byte hash) */
int sa2v_ncx_last_bad;
uint32_t sa2v_ncx_skip_vl, sa2v_ncx_skip_pl, sa2v_ncx_skip_pass;

#define NCX_STRIDE 32u
#define NCX_STRIDE23 24u                 /* ncx_t23: {position, the dword of slot + 18h, u, v} (the 0x42E750 route) */
#define NCX_VERTS  16384u                 /* vertices per block (512 KB; supports high-poly costumes like Metal Knuckles) */
#define NCX_IDX    65536u
#define NCX_VBYTES (512u * 1024u)
#define NCX_IBYTES (NCX_IDX * 2u)
#define NCX_BLK0   19u                    /* NCX takes the front end's NCE blocks from the top (19..12), NCE from 0..7, shadow on 11 */
#define NCX_NBLK   8u
#define NCX_MAXST  64u
#define NCX_MAXR   8u
#define NCX_TAB    512u
#define NCX_PEND   128u
#define NCX_NPROBE 12
enum { X_EMPTY = 0, X_LEARN, X_PENDING, X_READY, X_BAD };
typedef struct { uint32_t list, cw, uv16, nexp, nvtx, slen, gbase, gstart, f10_rel, f14, f00, efc, last_sv, last_slot; uint16_t blk; uint8_t stride, kind; uint8_t *tv; uint16_t *ti; } ncx_strip;   /* kind: the cpk kind of its drawer (0 = 0x42E1E0, 1 = 0x42E750, 2 = 0x42F2B0: ncx_40) */   /* f10_rel .. last_slot: the guest values the compact build returns for this strip */
typedef struct ncx_model {
    uint32_t model, vlist, plist, vhi, hash, stamp, bad_until;
    uint8_t state, fails, nstrip, nrng, stable, tries, npr, noskip, bwhy, vt, has40, f29_seen, pre_hits;   /* f29_seen: served under ncx_f29; pre_hits: heap t23 transient filter */
    uint16_t rlo[NCX_MAXR], rn[NCX_MAXR]; uint32_t rsrc[NCX_MAXR];   /* slots the vertex list writes and the guest address of each range's first vertex (18h bytes each) */
    struct { uint32_t a, w; } pr[NCX_NPROBE];
    ncx_strip *st;
    /* piece 3: the shadow-pass draw of this model (one triangle strip of positions) */
    uint8_t sh_state, sh_tries, sh_sig_ok, sh_has_hdr; uint16_t sh_blk, sh_last_hdr; uint32_t sh_sig, sh_sig_f[3], sh_nexp, sh_nvtx, sh_gbase, sh_gstart, sh_delta, sh_v838; u8 *sh_tv; uint16_t *sh_ti;
} ncx_model;
static ncx_model x_tab[NCX_TAB];
#define NCX_SHTAB  256u
static ncx_model x_sh[NCX_SHTAB];
static ncx_model *x_pend[NCX_PEND]; static unsigned x_npend;
static struct { uint32_t list, cw, uv16, nexp, nvtx, slen, f10_rel, f14, f00, efc, last_sv, last_slot, kind; uint8_t *tv; uint16_t *ti; } x_bs[NCX_MAXST]; static unsigned x_nbs;
static ncx_ctx x_ctx; static int x_depth; static const u8 *x_ctx_g;
static uintptr_t x_owner;
static uint32_t x_scene = 0xFFFFFFFFu, x_stamp;
static struct { uint32_t vused, iused; uint8_t made; } x_blk[NCX_NBLK]; static uint32_t x_cur;   /* vused: BYTES (strides 32 and 24 share a block: a region starts at a multiple of its stride) */
static int x_keep;
int sa2v_ncx_t23;   /* run.cfg ncx_t23= (sa2v_ncx.h) */
int sa2v_ncx_40;    /* run.cfg ncx_40= (sa2v_ncx.h) */
int sa2v_ncx_f29;   /* run.cfg ncx_f29= (sa2v_ncx.h) */
#if !defined(__arm__) && !defined(__vita__)
#define NCX_F29_ALWAYS 1   /* (host: the line and its sizing also in the f29=0 arm) */
#else
#define NCX_F29_ALWAYS 0
#endif
static struct {
    uint32_t begins, nested, learn, built, ready, bad, bad_why[8], hash_runs, hash_fail, probe_fail, dyn, probation, serve_calls, served, miss, other, refused[8], lost, retry,
             arena_full, blkfail, uploads, upload_bytes, resets, t23_ready, t23_served, t23_vok, t23_vbad, vok, vbad, vbad_why[4], vdry_ok, vdry_no[8];
    float vmax_p, vmax_n;
    uint32_t fast_n, fast_vok, fast_vbad;
    uint32_t f29_calls, f29_serve_calls, f29_served, f29_vok, f29_vbad, f29_vbad_why[4], f29_skip, f29_mat, f29_learn, f29_refused[8];   /* ncx_f29: flagged calls engaged, of them serve / verify calls, strips served, verify ok / bad [match idx bytes -], vertex passes skipped, late copies, learning calls, fe refusals */
    uint32_t k40_learn, k40_ready, k40_served, k40_vok, k40_vbad, k40_skip, k40_cok, k40_cbad, k40_cdiff[3];   /* ncx_40: strips learned, models ready with 40h strips, strips served, verify ok / bad, refused at learning (skip words) */
    uint32_t sg_learn, sg_ready, sg_bad[4], sg_served, sg_no[4], sg_vok, sg_vbad[4], sg_hash;
    uint32_t sh_learn, sh_ready, sh_bad[8], sh_served, sh_skipv, sh_no[8], sh_fe[8], sh_vok, sh_vbad[4], sh_dry_ok; float sh_vmax;
    uint32_t sk_calls, sk_verts, st_add, st_drop, st_trim, st_split, mat_n[6], mat_v[6], st_vok, st_vbad, bc_miss, bc_unknown, poison_hits, own_mat;
} x_st;
#if !defined(__arm__) && !defined(__vita__)
__attribute__((constructor)) static void ncx_env(void) {
    const char *e;
    if ((e = getenv("SA2V_NCX"))) sa2v_ncx_mode = atoi(e);
    if ((e = getenv("SA2V_NCX_PROB"))) sa2v_ncx_prob = atoi(e);
    if ((e = getenv("SA2V_NCX_T23"))) sa2v_ncx_t23 = atoi(e);
    if ((e = getenv("SA2V_NCX_40"))) sa2v_ncx_40 = atoi(e);
    if ((e = getenv("SA2V_NCX_F29"))) sa2v_ncx_f29 = atoi(e);
    if ((e = getenv("SA2V_NCX_KEYFILE"))) { FILE *f = fopen(e, "r"); int a = 0; if (f) { if (fscanf(f, "f29 %d", &a) == 1) sa2v_ncx_f29 = a; fclose(f); } }   /* (A/B hash proofs: the key from a file in the working directory, so A and B have byte-identical environments: docs/HOST_AB_PITFALLS_20261205.md) */
    if ((e = getenv("SA2V_NCX_KEEP"))) x_keep = atoi(e);
    if ((e = getenv("SA2V_NCX_VSKIP"))) sa2v_ncx_vskip = atoi(e);
    if ((e = getenv("SA2V_NCX_SHD"))) sa2v_ncx_shd = atoi(e);
    if ((e = getenv("SA2V_NCX_FAST"))) sa2v_ncx_fast = atoi(e);
    if ((e = getenv("SA2V_NCX_VW"))) sa2v_ncx_vw = atoi(e);
    if ((e = getenv("SA2V_NCX_VW_MUT")) && &sa2v_ncx_vw_mut) sa2v_ncx_vw_mut = atoi(e);
}
#endif
static inline uint32_t xmix(uint32_t h, uint32_t w) { h = (h + w) * 0x9E3779B1u; return h ^ (h >> 13); }
static uint32_t xhash(const u8 *p, uint32_t n, uint32_t h) {
    uint32_t a = h, b = h ^ 0x85EBCA6Bu, c = h + 0xC2B2AE35u, d = ~h, i = 0;
    for (; i + 16u <= n; i += 16u) { a = xmix(a, rd32(p + i)); b = xmix(b, rd32(p + i + 4u)); c = xmix(c, rd32(p + i + 8u)); d = xmix(d, rd32(p + i + 12u)); }
    for (; i + 4u <= n; i += 4u) a = xmix(a, rd32(p + i));
    for (; i < n; i++) a = xmix(a, p[i]);
    return xmix(xmix(a, b), xmix(c, d));
}
static uint32_t strip_len2(const u8 *g, uint32_t list, uint32_t n, uint32_t es);
static uint32_t strip_len(const u8 *g, uint32_t list, uint32_t n) { return strip_len2(g, list, n, 6u); }   /* 0x42E1E0 lists: per strip an int16 count, then |count| entries of 6 bytes {slot, u, v} */
static uint32_t strip_len2(const u8 *g, uint32_t list, uint32_t n, uint32_t es) {   /* (es: entry bytes; 2 = the 0x42F2B0 lists of type-40h strips: the slot only) */
    uint32_t p = list;
    for (uint32_t k = 0; k < n; k++) {
        int32_t c = rd16s(g + p);
        if (c == 0 || c == -32768) return 0;
        if (c < 0) c = -c;
        p += 2u + (uint32_t)c * es;
        if (p - list > 0x20000u) return 0;
    }
    return p - list;
}
/* the vertex list: type-29h chunks only (position + normal, 18h bytes per vertex), <= NCX_MAXR of them; with ncx_t23 also lists of type-23h chunks only (position + a dword, 10h bytes) */
static int vlist_scan(const u8 *g, ncx_model *m) {
    uint32_t p = m->vlist; unsigned nr = 0;
    for (unsigned n = 0; n < 16; n++) {
        if (!in_guest(p) || p - m->vlist > 0x40000u) return 0;
        const uint32_t w = rd32(g + p), t = w & 0xFFu;
        if (t == 0xFFu) { m->vhi = p + 4u; m->nrng = (uint8_t)nr; return nr != 0; }
        if ((t != 0x29u && !(t == 0x23u && sa2v_ncx_t23)) || nr >= NCX_MAXR) return 0;
        if (n && t != m->vt) return 0;   /* (one vertex type per model) */
        m->vt = (uint8_t)t;
        const uint32_t w2 = rd32(g + p + 4u), first = w2 & 0xFFFFu, cnt = w2 >> 16, size = w >> 16;
        if (!cnt || size != 1u + (t == 0x23u ? 4u : 6u) * cnt || first + cnt > 0xFFFFu) return 0;
        m->rlo[nr] = (uint16_t)first; m->rn[nr] = (uint16_t)cnt; m->rsrc[nr] = p + 8u; nr++;
        p += 4u + 4u * size;
    }
    return 0;
}
static int vlist_scan_sh(const u8 *g, ncx_model *m) {
    uint32_t p = m->vlist; unsigned nr = 0;
    for (unsigned n = 0; n < 16; n++) {
        if (!in_guest(p) || p - m->vlist > 0x40000u) return 0;
        const uint32_t w = rd32(g + p), t = w & 0xFFu;
        if (t == 0xFFu) { m->vhi = p + 4u; m->nrng = (uint8_t)nr; return nr != 0; }
        if ((t != 0x29u && t != 0x23u && t != 0x2Au) || nr >= NCX_MAXR) return 0;
        if (n && t != m->vt) return 0;
        m->vt = (uint8_t)t;
        const uint32_t w2 = rd32(g + p + 4u), first = w2 & 0xFFFFu, cnt = w2 >> 16, size = w >> 16;
        const uint32_t dw = (t == 0x23u) ? 4u : (t == 0x2Au ? 7u : 6u);
        if (!cnt || size != 1u + dw * cnt || first + cnt > 0xFFFFu) return 0;
        m->rlo[nr] = (uint16_t)first; m->rn[nr] = (uint16_t)cnt; m->rsrc[nr] = p + 8u; nr++;
        p += 4u + 4u * size;
    }
    return 0;
}
static uint32_t slot_src(const ncx_model *m, uint32_t s) {   /* the LAST range that writes the slot (a later chunk overwrites an earlier one), 0 = none */
    const uint32_t st = (m->vt == 0x23u) ? 0x10u : (m->vt == 0x2Au ? 0x1Cu : 0x18u);
    for (unsigned i = m->nrng; i-- > 0; ) if (s >= m->rlo[i] && s < (uint32_t)m->rlo[i] + m->rn[i]) return m->rsrc[i] + (s - m->rlo[i]) * st;
    return 0;
}
static uint32_t model_hash(const u8 *g, const ncx_model *m) {
    uint32_t h = xhash(g + m->vlist, m->vhi - m->vlist, 0x1234567u);
    for (unsigned i = 0; i < m->nstrip; i++) h = xhash(g + m->st[i].list, m->st[i].slen, h ^ m->st[i].cw);
    return h;
}
static void probe_pick(ncx_model *m, const u8 *g) {
    m->npr = 0;
    const uint32_t vn = (m->vhi - m->vlist) / 4u;
    for (unsigned i = 0; i < 6 && m->npr < NCX_NPROBE; i++) { const uint32_t a = m->vlist + 4u * (uint32_t)(((uint64_t)i * (vn - 1u)) / 5u); m->pr[m->npr].a = a; m->pr[m->npr].w = rd32(g + a); m->npr++; }
    for (unsigned i = 0; i < m->nstrip && m->npr < NCX_NPROBE; i++) { const uint32_t a = m->st[i].list + ((m->st[i].slen / 2u) & ~3u); m->pr[m->npr].a = a; m->pr[m->npr].w = rd32(g + a); m->npr++; }
}
static int probe_ok(const ncx_model *m, const u8 *g) { for (unsigned i = 0; i < m->npr; i++) if (rd32(g + m->pr[i].a) != m->pr[i].w) return 0; return 1; }
static void free_strips(ncx_model *m) { free(m->sh_tv); free(m->sh_ti); m->sh_tv = NULL; m->sh_ti = NULL; m->sh_state = 0; m->sh_sig_ok = 0;
    if (m->st) { for (unsigned i = 0; i < m->nstrip; i++) { free(m->st[i].tv); free(m->st[i].ti); } free(m->st); m->st = NULL; } m->nstrip = 0; }
static void clear_ent(ncx_model *m, uint32_t model, uint32_t vlist, uint32_t plist) {
    for (unsigned i = 0; i < x_npend; i++) if (x_pend[i] == m) { x_pend[i] = x_pend[--x_npend]; break; }
    const uint8_t f = (m->vlist == vlist && m->plist == plist && (vlist || plist)) ? m->fails : 0; free_strips(m); memset(m, 0, sizeof *m); m->model = model; m->fails = f;
}
static void mark_bad(ncx_model *m, uint32_t until, unsigned why) { free_strips(m); m->state = X_BAD; m->bad_until = until; m->bwhy = (uint8_t)why; x_st.bad++; x_st.bad_why[why & 7u]++; }
static void st_reset(void);
static void x_sblk_reset(void);
static void reset_all(void) {   /* a new scene: every entry and the arena (the blocks stay; nothing draws from stale regions: no entry names them) */
    for (unsigned i = 0; i < NCX_TAB; i++) { free_strips(&x_tab[i]); }
    for (unsigned i = 0; i < NCX_SHTAB; i++) { free_strips(&x_sh[i]); }
    st_reset();   /* (before the entries go: the live ranges name their vertex data) */
    memset(x_tab, 0, sizeof x_tab); memset(x_sh, 0, sizeof x_sh); x_npend = 0; x_cur = 0;
    for (unsigned i = 0; i < NCX_NBLK; i++) { x_blk[i].vused = 0; x_blk[i].iused = 0; }
    x_sblk_reset();
    sa2v_ncx_last_bad = 0; sa2v_ncx_skip_vl = 0; sa2v_ncx_skip_pl = 0; sa2v_ncx_skip_pass = 0;
    x_st.resets++;
}
void sa2v_ncx_invalidate_models(void) {
    /* Live costume swap frees guest MDL allocations (ReleaseMDLFile) that may be reused at the same address:
     * drop stale-slot refs and sealed/learned NCX entries so swapped models never draw from old vertex blocks. */
    reset_all();
}
static inline unsigned ncx_vp_hash(uint32_t vlist, uint32_t plist, unsigned shift) {
    return (((vlist ^ (plist * 0x9E3779B1u)) >> 2) * 2654435761u) >> shift;
}
static ncx_model *lookup(uint32_t model, uint32_t vlist, uint32_t plist) {
    unsigned h = ncx_vp_hash(vlist, plist, 23u), first = h;   /* 9 bits, keyed by (vlist, plist) so scratch NJS_CNK_MODEL structs never thrash X_LEARN (rv1214w) */
    for (unsigned n = 0; n < 8; n++, h = (h + 1u) & (NCX_TAB - 1u)) {
        ncx_model *m = &x_tab[h];
        if (m->state == X_EMPTY && !m->vlist && !m->plist) { m->model = model; return m; }
        if (m->vlist == vlist && m->plist == plist) { m->model = model; return m; }
    }
    ncx_model *m = &x_tab[first];
    clear_ent(m, model, vlist, plist);
    return m;
}
static int alloc_region(uint32_t nv, uint32_t ni, uint32_t stride, uint32_t *b, uint32_t *vb, uint32_t *ib) {   /* *vb: the first vertex in units of stride */
    uint32_t maxb = NCX_NBLK;
    if (&sa2v_nce_blocks && sa2v_nce_blocks > (int)(NCX_BLK0 + 1u - NCX_NBLK)) { const uint32_t used = (uint32_t)sa2v_nce_blocks; maxb = used >= NCX_BLK0 + 1u ? 0u : NCX_BLK0 + 1u - used; }
    if (nv > NCX_VERTS || ni > NCX_IDX) return 0;
    for (;;) {
        if (x_cur >= maxb) return 0;
        if ((x_blk[x_cur].vused + stride - 1u) / stride * stride + nv * stride <= NCX_VBYTES && x_blk[x_cur].iused + ni <= NCX_IDX) break;
        x_cur++;
    }
    const uint32_t v0 = (x_blk[x_cur].vused + stride - 1u) / stride;
    *b = x_cur; *vb = v0; *ib = x_blk[x_cur].iused;
    x_blk[x_cur].vused = (v0 + nv) * stride; x_blk[x_cur].iused += ni;
    return 1;
}
static void free_bs(void) { for (unsigned i = 0; i < x_nbs; i++) { free(x_bs[i].tv); free(x_bs[i].ti); x_bs[i].tv = NULL; x_bs[i].ti = NULL; } x_nbs = 0; }

/* ------------------------------------------------------------------------------------------------ piece 2: stale slot ranges
 * A served call that skips its vertex pass leaves its slots [first, first + count) of the vertex array holding older bytes. Each such range is kept here with what is needed to
 * write it later exactly as the stock pass would have (source vertices, the matrix bytes, the x87 precision). Invariant: live ranges are pairwise disjoint and every slot outside
 * them holds what the stock path would hold (NCE's own skipped copy passes aside: sa2v_nce.h). Events:
 *   write [lo, hi) (a stock vertex pass of types 29h / 23h, or the next skip): the covered part of every live range dies (trim; a middle hit materialises the upper rest);
 *   read [lo, hi) (strips of a call that draws the stock way, weighted 2Ch chunks: they add into / leave +18h of their slots): intersecting ranges are materialised first;
 *   display-list-mode call, unknown chunk type, ncx_vskip switched off, table full: everything live is materialised.
 * Materialise = sa2v_n29_xform (sa2v_native_ninja.c: the transform branch of 0x42E440) after the vertex-job queue is idle. ncx_vskip=2: nothing is skipped and "materialise" compares. */
#define NCX_NSTALE 16u
typedef struct { uint32_t lo, hi, first, src, varr; u8 m[48]; uint8_t p24, pos, cp, vt23; } st_ent;   /* pos: shadow-pass (positions only); cp: COPY pass; vt23: 0x23 (16B pos+col) */
static st_ent x_stale[NCX_NSTALE];
static u8 *x_gw;
#if !defined(__arm__) && !defined(__vita__)
static int x_poison = -1;
#define NCX_POISON 0x7FB1C0DEu
uint32_t sa2v_ncx_poison_word(void) { if (x_poison < 0) x_poison = getenv("SA2V_NCX_POISON") != NULL; return x_poison ? NCX_POISON : 0u; }
void sa2v_ncx_poison_hit(void) { x_st.poison_hits++; }
#endif
static void st_copy(u8 *o, const u8 *v, uint32_t n) {   /* ncx_f29: 0x42E440's copy branch (no flag) for n vertices: the six dwords, then -1 at +18h */
    for (uint32_t i = 0; i < n; i++, o += 0x20u, v += 0x18u) {
        memcpy(o, v, 0x18u); const uint32_t m1 = 0xFFFFFFFFu; memcpy(o + 0x18u, &m1, 4);
#if !defined(__arm__) && !defined(__vita__)
        { static int mut = -1; if (mut < 0) { const char *e = getenv("SA2V_NCX_MUT"); mut = e ? atoi(e) : 0; } if (mut == 13 && i == n / 2u) o[4] ^= 1u; }   /* host mutant 13: one bit of a late copy (ncx_vskip=2 / the hashes must see it) */
#endif
    }
}
static void st_xform23(u8 *o, const u8 *m, const u8 *v, uint32_t n) {   /* Wave 54: lazy 0x42ECD0 transform for skipped vt=0x23 models (16B {x,y,z,col} -> 32B {pos'@+0, col@+18h}) */
    float fm[12]; memcpy(fm, m, 48);
    for (uint32_t i = 0; i < n; i++, o += 0x20u, v += 0x10u) {
        float p[3]; memcpy(p, v, 12);
        const float ox = fm[0] * p[0] + fm[1] * p[1] + fm[2] * p[2] + fm[3];
        const float oy = fm[4] * p[0] + fm[5] * p[1] + fm[6] * p[2] + fm[7];
        const float oz = fm[8] * p[0] + fm[9] * p[1] + fm[10] * p[2] + fm[11];
        memcpy(o + 0, &ox, 4); memcpy(o + 4, &oy, 4); memcpy(o + 8, &oz, 4);
        memcpy(o + 0x18u, v + 0x0Cu, 4);
    }
}
static void st_mat(st_ent *e, uint32_t lo, uint32_t hi, unsigned why) {
    if (hi <= lo || !sa2v_n29_xform) return;
    u8 *g = x_gw;
    x_st.mat_n[why]++; x_st.mat_v[why] += hi - lo;
    if (sa2v_ncx_vskip == 1 && why != 4u && !e->vt23) {
        extern int sa2v_vj_post_stmat(uint8_t *, uint32_t, uint32_t, int32_t, int, int, int, const uint8_t *) __attribute__((weak));
        if (&sa2v_vj_post_stmat && sa2v_vj_post_stmat(g, e->varr + lo * 0x20u, e->src + (lo - e->first) * 0x18u, (int32_t)(hi - lo), e->p24, e->pos, e->cp, e->m)) {
            if (e->cp) x_st.f29_mat++;
            return;
        }
    }
    if (&sa2v_cpk_sync && sa2v_cpk_sync) sa2v_cpk_sync();   /* no queued job may still read (gather) or write these slots */
    if (e->pos && !sa2v_n29_xform_pos) return;
    if (e->cp) x_st.f29_mat++;
    if (sa2v_ncx_vskip == 2) {
        static u8 tmp[64 * 0x20];
        for (uint32_t s = lo; s < hi; s += 64u) {
            const uint32_t n = hi - s < 64u ? hi - s : 64u;
            if (e->vt23) st_xform23(tmp, e->m, g + e->src + (s - e->first) * 0x10u, n);
            else if (e->cp) st_copy(tmp, g + e->src + (s - e->first) * 0x18u, n);
            else if (e->pos) sa2v_n29_xform_pos(tmp, e->m, g + e->src + (s - e->first) * 0x18u, (int32_t)n, e->p24); else sa2v_n29_xform(tmp, e->m, g + e->src + (s - e->first) * 0x18u, (int32_t)n, e->p24);
            int ok = 1;
            for (uint32_t i = 0; i < n && ok; i++) if (memcmp(tmp + i * 0x20u, g + e->varr + (s + i) * 0x20u, e->pos ? 0x0Cu : 0x1Cu)) ok = 0;
            if (ok) x_st.st_vok++; else x_st.st_vbad++;
        }
        return;
    }
    if (e->vt23) st_xform23(g + e->varr + lo * 0x20u, e->m, g + e->src + (lo - e->first) * 0x10u, hi - lo);
    else if (e->cp) st_copy(g + e->varr + lo * 0x20u, g + e->src + (lo - e->first) * 0x18u, hi - lo);
    else if (e->pos) sa2v_n29_xform_pos(g + e->varr + lo * 0x20u, e->m, g + e->src + (lo - e->first) * 0x18u, (int32_t)(hi - lo), e->p24);
    else sa2v_n29_xform(g + e->varr + lo * 0x20u, e->m, g + e->src + (lo - e->first) * 0x18u, (int32_t)(hi - lo), e->p24);
}
static void st_del(unsigned i) { x_stale[i] = x_stale[--sa2v_ncx_nstale]; }
static void st_all(unsigned why) { while (sa2v_ncx_nstale) { st_ent *e = &x_stale[sa2v_ncx_nstale - 1u]; st_mat(e, e->lo, e->hi, why); sa2v_ncx_nstale--; } }
static void st_write(uint32_t varr, uint32_t lo, uint32_t hi, int pos_write) {   /* pos_write: a shadow-pass vertex pass (positions only): it replaces a position range, but a full range it touches must be whole first */
    for (unsigned i = 0; i < sa2v_ncx_nstale; ) {
        st_ent *e = &x_stale[i];
        if (e->varr != varr) { st_mat(e, e->lo, e->hi, 4); st_del(i); continue; }   /* (another vertex array: never seen; resolved the safe way) */
        if (hi <= e->lo || lo >= e->hi) { i++; continue; }
        if (pos_write && !e->pos) { st_mat(e, e->lo, e->hi, 3); st_del(i); continue; }
        if (lo <= e->lo && hi >= e->hi) { x_st.st_drop++; st_del(i); continue; }
        if (lo <= e->lo) { e->lo = hi; x_st.st_trim++; }
        else if (hi >= e->hi) { e->hi = lo; x_st.st_trim++; }
        else { st_mat(e, hi, e->hi, 1); e->hi = lo; x_st.st_split++; }
        i++;
    }
}
static void st_read(uint32_t lo, uint32_t hi, unsigned why) {
#if !defined(__arm__) && !defined(__vita__)
    { static int mut = -1; if (mut < 0) { const char *e = getenv("SA2V_NCX_MUT"); mut = e ? atoi(e) : 0; } if (mut == 4 && why == 2) return; }   /* host mutant 4: reads of stale slots are not served (the poison scan must see it) */
#endif
    for (unsigned i = 0; i < sa2v_ncx_nstale; ) {
        st_ent *e = &x_stale[i];
        if (hi <= e->lo || lo >= e->hi) { i++; continue; }
        st_mat(e, e->lo, e->hi, why); st_del(i);
    }
}
static void st_add(uint32_t varr, uint32_t first, uint32_t cnt, uint32_t src, const u8 *m, int p24, int pos, int cp, int vt23) {
    st_write(varr, first, first + cnt, pos);
    if (sa2v_ncx_nstale >= NCX_NSTALE) st_all(5);
    st_ent *e = &x_stale[sa2v_ncx_nstale++];
    e->lo = first; e->hi = first + cnt; e->first = first; e->src = src; e->varr = varr; memcpy(e->m, m, 48); e->p24 = (uint8_t)p24; e->pos = (uint8_t)pos; e->cp = (uint8_t)cp; e->vt23 = (uint8_t)vt23;
#if !defined(__arm__) && !defined(__vita__)
    { static int mut = -1; if (mut < 0) { const char *e = getenv("SA2V_NCX_MUT"); mut = e ? atoi(e) : 0; } if (mut == 5) { float f; memcpy(&f, e->m + 12, 4); f += 0.01f; memcpy(e->m + 12, &f, 4); } }   /* host mutant 5: a wrong saved matrix (ncx_vskip=2 must see it) */
#endif
    x_st.st_add++;
#if !defined(__arm__) && !defined(__vita__)
    if (sa2v_ncx_vskip == 1 && sa2v_ncx_poison_word()) {   /* host proof: a skipped slot that reaches a draw without being materialised carries this word */
        if (&sa2v_cpk_sync && sa2v_cpk_sync) sa2v_cpk_sync();
        const uint32_t pw = NCX_POISON; for (uint32_t s = first; s < first + cnt; s++) for (unsigned k = 0; k < (pos ? 3u : 6u); k++) memcpy(x_gw + varr + s * 0x20u + 4u * k, &pw, 4);
    }
#endif
}
/* what a model's stock path writes and reads in the vertex array (cached by model + lists): W = full-slot writes (29h / 23h chunks), R = slots read (strip entries, 2Ch chunks), unknown = anything else */
typedef struct { uint32_t model, vlist, plist, ctgt[4]; uint16_t wlo[4], whi[4], rlo, rhi; uint8_t nw, unknown, hasr, vt23, nc, cix[4]; } bc_ent;
/* 256 sets x 4 ways, keyed by model + its lists + the remembered lists it draws: the 2P select (16 characters, the same
 * models drawn with different remembered lists) missed 41 % of lookups in the old 256-entry direct-mapped table */
#define BC_WAYS 4u
static bc_ent x_bc[256 * BC_WAYS];
static uint8_t x_bc_rr[256];
/* a polygon list as the walkers read it: chunk 4 = "remember the rest of this list in slot n and stop" ([0x2670340 + 4 n]), chunk 5 = "draw the list remembered in slot n" (weighted meshes: the
 * list sits in one node, the draw comes after the last contributing node). The slots a model's draw reads therefore include the remembered lists' strips; their pointers are part of the cache key. */
static void bc_plist(const u8 *g, uint32_t p, bc_ent *b, uint32_t *rlo, uint32_t *rhi, int depth) {
    for (unsigned n = 0; ; n++) {
        if (n >= 512u || !in_guest(p)) { b->unknown = 1; return; }
        const uint32_t hdr = rd16(g + p), t = hdr & 0xFFu;
        if (t == 0xFFu || t == 4u) return;
        if (t == 5u) {
            const uint32_t ix = hdr >> 8, tgt = rd32(g + 0x02670340u + 4u * ix);
            if (depth >= 3 || b->nc >= 4u || !in_guest(tgt)) { b->unknown = 1; return; }
            b->cix[b->nc] = (uint8_t)ix; b->ctgt[b->nc] = tgt; b->nc++;
            bc_plist(g, tgt, b, rlo, rhi, depth + 1);
            if (b->unknown) return;
            p += 2u;
        }
        else if (t < 8u) p += 2u;
        else if (t < 0x10u) p += 4u;
        else if (t < 0x40u) p += 4u + 2u * rd16(g + p + 2u);
        else {
            const uint32_t sz = rd16(g + p + 2u), cw = rd16(g + p + 4u), ns = cw & 0x3FFFu, user = (cw >> 14) & 3u, es = t == 0x40u ? 2u : (t == 0x41u || t == 0x42u) ? 6u : 0u;
            if (!es) { b->unknown = 1; return; }
            uint32_t q = p + 6u; const uint32_t end = p + 4u + 2u * sz;
            for (uint32_t k = 0; k < ns; k++) {
                if (q + 2u > end) { b->unknown = 1; return; }
                int32_t c = rd16s(g + q); q += 2u; if (c < 0) c = -c;
                for (int32_t i = 0; i < c; i++) { const uint32_t sl = rd16(g + q); if (sl < *rlo) *rlo = sl; if (sl + 1u > *rhi) *rhi = sl + 1u; q += es + (i >= 2 ? 2u * user : 0u); }
                if (q > end) { b->unknown = 1; return; }
            }
            p = end;
        }
    }
}
static bc_ent *bc_get(const u8 *g, uint32_t model) {
    const uint32_t set = ((model >> 2) * 2654435761u) >> 24;
    bc_ent *const w0 = &x_bc[set * BC_WAYS];
    const uint32_t vlist = rd32(g + model), plist = rd32(g + model + 4u);
    for (unsigned k = 0; k < BC_WAYS; k++) {
        bc_ent *const e = &w0[k];
        if (e->model != model || e->vlist != vlist || e->plist != plist) continue;
        int same = 1; for (unsigned i = 0; i < e->nc; i++) if (rd32(g + 0x02670340u + 4u * e->cix[i]) != e->ctgt[i]) same = 0;   /* (the remembered lists it draws are the ones scanned) */
        if (same) return e;
    }
    x_st.bc_miss++;
    bc_ent *const b = &w0[x_bc_rr[set]++ % BC_WAYS];
    memset(b, 0, sizeof *b); b->model = model; b->vlist = vlist; b->plist = plist;
    uint32_t rlo = 0xFFFFu, rhi = 0;
    if (vlist) {
        uint32_t p = vlist;
        for (unsigned n = 0; ; n++) {
            if (n >= 64u || !in_guest(p)) { b->unknown = 1; break; }
            const uint32_t w = rd32(g + p), t = w & 0xFFu;
            if (t == 0xFFu) break;
            const uint32_t w2 = rd32(g + p + 4u), first = w2 & 0xFFFFu, cnt = w2 >> 16, size = w >> 16;
            if (t == 0x23u) b->vt23 = 1;
            if ((t == 0x29u || t == 0x23u) && b->nw < 4u && first + cnt <= 0xFFFFu) { b->wlo[b->nw] = (uint16_t)first; b->whi[b->nw] = (uint16_t)(first + cnt); b->nw++; }
            else if (t == 0x2Cu && size == 1u + 7u * cnt) {
                for (uint32_t i = 0; i < cnt; i++) { const uint32_t sl = first + (rd32(g + p + 8u + i * 0x1Cu + 0x18u) & 0xFFFFu); if (sl < rlo) rlo = sl; if (sl + 1u > rhi) rhi = sl + 1u; }
            } else { b->unknown = 1; break; }
            p += 4u + 4u * size;
        }
    }
    if (plist && !b->unknown) bc_plist(g, plist, b, &rlo, &rhi, 0);
    if (rhi > rlo) { b->hasr = 1; b->rlo = (uint16_t)rlo; b->rhi = (uint16_t)(rhi > 0xFFFFu ? 0xFFFFu : rhi); }
    if (b->unknown) x_st.bc_unknown++;
    return b;
}
static void sg_reset(void);
static void st_reset(void) { if (x_gw) st_all(4); memset(x_bc, 0, sizeof x_bc); memset(x_bc_rr, 0, sizeof x_bc_rr); sg_reset(); }
void sa2v_ncx_stale_call(u8 *g, uint32_t model, int kind) {
    x_gw = g;
    if (sa2v_ncx_vskip == 0) { st_all(4); return; }
    if (!in_guest(model)) { st_all(4); return; }
    const bc_ent *b = bc_get(g, model);
    if (b->unknown) { st_all(4); return; }
    const uint32_t varr = rd32(g + 0x025EFE48u);
    for (unsigned i = 0; i < b->nw; i++) { if (kind && b->vt23) { st_all(3); return; } st_write(varr, b->wlo[i], b->whi[i], kind); }   /* (display-list mode: 29h chunks write positions; 23h there is not modelled) */
    if (b->hasr) st_read(b->rlo, b->rhi, 2);
}
static void mat_own(ncx_ctx *c) {   /* the engaged call leaves the engine after its vertex pass was skipped: its slots now, then the stock path */
    if (!c->skipped) return;
    c->skipped = 0; c->remat = 1; x_st.own_mat++;
    const ncx_model *m = c->m;
    for (unsigned i = 0; i < m->nrng; i++) st_read(m->rlo[i], (uint32_t)m->rlo[i] + m->rn[i], 0);
    c->m->noskip = 60;
}

#ifndef __arm__
static void rj_call(const u8 *g, uint32_t model, const ncx_model *m, int out);
#define RJ(o) rj_call(g, model, m, (o))
#else
#define RJ(o) ((void)0)
#endif
static int ncx_begin_i(const u8 *g, uint32_t model, uint32_t vlist, uint32_t varr, const void *state, int f29);
int sa2v_ncx_begin(const u8 *g, uint32_t model, uint32_t vlist, uint32_t varr, const void *state) { return ncx_begin_i(g, model, vlist, varr, state, 0); }
int sa2v_ncx_begin_f29(const u8 *g, uint32_t model, uint32_t vlist, uint32_t varr, const void *state) { return ncx_begin_i(g, model, vlist, varr, state, 1); }
static int ncx_begin_i(const u8 *g, uint32_t model, uint32_t vlist, uint32_t varr, const void *state, int f29) {
    extern int sa2v_cpk_nocache __attribute__((weak));
    if (&sa2v_cpk_nocache && sa2v_cpk_nocache) return 0;
    sa2v_ncx_last_bad = 0;
    const uintptr_t me = sa2v_self_tp();
    if (!x_owner) x_owner = me;
    if (me != x_owner) return 0;
    x_st.begins++;
#if !defined(__arm__) && !defined(__vita__)
    if (!(x_st.begins & 0x3FFu)) sa2v_ncx_dump(NULL);   /* the harness leaves with _exit */
#endif
    if (x_depth++) { x_st.nested++; if (sa2v_ncx_top) { sa2v_ncx_top->failed = 1; mat_own(sa2v_ncx_top); } { const ncx_model *m = NULL; RJ(15); (void)m; } return 1; }
    const uint32_t gm = rd32(g + 0x0174B040u), lv = (uint32_t)rd16(g + 0x01934B70u), gs = (uint32_t)rd16(g + 0x01934BE0u);
    static uint32_t x_prev_gs;
    const uint32_t sc = (gm & 0xFFFFu) ^ (lv << 16) ^ 0x5A000000u;
    const int gs_reload = (gs <= 4u && x_prev_gs > 4u);
    x_prev_gs = gs;
    if (sc != x_scene || gs_reload) { reset_all(); x_scene = sc; }
    x_stamp = rd32(g + 0x0174B03Cu);
    const uint32_t plist = rd32(g + model + 4u);
    ncx_model *m = lookup(model, vlist, plist);
    if (m->state == X_BAD && m->vlist == vlist && m->plist == plist && x_stamp < m->bad_until) {
        sa2v_ncx_last_bad = 1;
        sa2v_ncx_skip_vl = vlist; sa2v_ncx_skip_pl = plist; sa2v_ncx_skip_pass = x_stamp;
        RJ(4 + (m->bwhy & 7));
        x_depth--;
        return 0;
    }
    ncx_ctx *c = &x_ctx; memset(c, 0, sizeof *c); x_ctx_g = g;
    c->f29 = (uint8_t)f29;
    x_gw = (u8 *)g;
    if (m->state != X_EMPTY && (m->vlist != vlist || m->plist != plist)) clear_ent(m, model, vlist, plist);
    if (m->state == X_BAD && x_stamp >= m->bad_until) clear_ent(m, model, vlist, plist);
    if (m->state == X_EMPTY) {
        m->vlist = vlist; m->plist = plist;
        if (!vlist_scan(g, m)) { mark_bad(m, 0xFFFFFFFFu, 0); sa2v_ncx_last_bad = 1; sa2v_ncx_skip_vl = vlist; sa2v_ncx_skip_pl = plist; sa2v_ncx_skip_pass = x_stamp; }
        else if (m->vt == 0x23u && m->vlist >= 0x02670598u && m->pre_hits < 16u) {
            /* Wave 64D: short-lived heap t23 ribbons (e.g. 0x757040 JumpDashAura, <=20 frames) must survive >=16 distinct frames before GPU VB/IB upload */
            if (m->stamp != x_stamp) { m->stamp = x_stamp; m->pre_hits++; }
            x_depth--; return 0;
        } else m->state = X_LEARN;
    }
    if (f29 && m->vt != 0x29u) { x_depth--; return 0; }   /* rv1214x: f29 handles type-29h only; don't trap type-23h in X_LEARN forever */
    if (m->state == X_LEARN) { c->mode = NCX_LEARN; c->m = m; x_nbs = 0; x_st.learn++; }
    else if (m->state == X_READY) {
        const int newpass = m->stamp != x_stamp;
        const int sealed = sa2v_ncx_seal && (m->vt != 0x23u || m->vlist < 0x02670598u) && m->stable >= 32;
        int ok = probe_ok(m, g + ncx_ov_pf(g, m, newpass && !sealed));
        if (!ok) x_st.probe_fail++;
        else if (newpass) {
            if (sealed) { m->stamp = x_stamp; }
            else {
                x_st.hash_runs++;
                if (ncx_ov_hash(g, m) != m->hash) ok = 0; else { m->stamp = x_stamp; if (m->stable < 255) m->stable++; }
            }
        }
        if (!ok) {
#if !defined(__arm__) && !defined(__vita__)
            { static int dbg = -1; if (dbg < 0) dbg = getenv("SA2V_NCX_DBG") != NULL; if (dbg) { fprintf(stderr, "NCXDBG fail model %08x stamp %u (entry stamp %u) fails %u stable %u nstrip %u probes:", model, x_stamp, m->stamp, m->fails, m->stable, m->nstrip);
              for (unsigned i = 0; i < m->npr; i++) if (rd32(g + m->pr[i].a) != m->pr[i].w) fprintf(stderr, " [%u] %08x: %08x -> %08x", i, m->pr[i].a, m->pr[i].w, rd32(g + m->pr[i].a)); fprintf(stderr, " vlist %08x..%08x\n", m->vlist, m->vhi); } }
#endif
            x_st.hash_fail++;
            const uint8_t f = (uint8_t)(m->fails + 1u);
            clear_ent(m, model, vlist, plist); m->fails = f;
            if (f >= 2) { m->vlist = vlist; m->plist = plist; mark_bad(m, 0xFFFFFFFFu, 1); x_st.dyn++; }   /* rewritten twice: a dynamic model (deformer / morph), excluded until the scene changes */
        } else if (m->stable < sa2v_ncx_prob) x_st.probation++;
        else { c->mode = sa2v_ncx_mode == 2 ? NCX_VERIFY : NCX_SERVE; c->m = m; x_st.serve_calls++; }
    }
    RJ(c->mode == NCX_SERVE || c->mode == NCX_VERIFY ? 0 : c->mode == NCX_LEARN ? 1 : m->state == X_BAD ? 4 + (m->bwhy & 7) : m->state == X_READY ? 2 : 3);
    if (c->mode != NCX_NONE) {
        const uint32_t top = rd32(g + 0x01A557FCu);
        if (!in_guest(top)) c->mode = NCX_NONE; else memcpy(c->mtx, g + top, 48);
    }
    if (c->mode == NCX_NONE) { sa2v_ncx_top = NULL; x_depth--; return 0; }   /* rv1214x: avoid pointless sa2v_ar_begin + sa2v_ncx_end on refused/bad/probation calls */
    sa2v_ncx_top = c;
    c->k750 = c->m->vt == 0x23u;
    if (f29) { x_st.f29_calls++; if (c->mode == NCX_LEARN) x_st.f29_learn++; else { x_st.f29_serve_calls++; c->m->f29_seen = 1u; } }
    if (sa2v_ncx_vskip && (c->mode == NCX_SERVE || c->mode == NCX_VERIFY) && sa2v_n29_xform && sa2v_n29_pc24 && (c->m->vt == 0x29u || (!f29 && c->m->vt == 0x23u))) {   /* Wave 54: also skip vt=0x23 vertex pass (sets [0x19346DC] |= 3 in caller) */
        ncx_model *m = c->m;
        if (m->noskip) m->noskip--;
        else {
            const int p24 = sa2v_n29_pc24(state);
            const int is23 = (m->vt == 0x23u);
            for (unsigned i = 0; i < m->nrng; i++) st_add(varr, m->rlo[i], m->rn[i], m->rsrc[i], (const u8 *)c->mtx, p24, 0, c->f29, is23);
            x_st.sk_calls++; for (unsigned i = 0; i < m->nrng; i++) x_st.sk_verts += m->rn[i];
            if (f29) x_st.f29_skip++;
            if (sa2v_ncx_vskip == 1 && c->mode == NCX_SERVE) { c->skipped = 1; return 3; }
            return 5;   /* (verify / shadowed: the pass runs, the ranges are tracked as if it had not: the caller must not report this call's own writes) */
        }
    }
    return 1;
}
static void finalize(ncx_ctx *c) {
    ncx_model *m = c->m;
    if (c->failed) { mark_bad(m, c->failed == 2u ? 0xFFFFFFFFu : x_stamp + 600u, 2); free_bs(); return; }
    if (c->retry || !x_nbs) { free_bs(); if (++m->tries >= 6) mark_bad(m, x_stamp + 600u, 3); else x_st.retry++; return; }   /* (a strip whose topology is not in the cache arena yet, or a call that drew nothing) */
    uint32_t nv = 0, ni = 0, b = 0, vb = 0, ib = 0;
    for (unsigned i = 0; i < x_nbs; i++) { nv += x_bs[i].nvtx; ni += x_bs[i].nexp; }
    if (x_npend >= NCX_PEND) { free_bs(); return; }
    const uint32_t stride = m->vt == 0x23u ? NCX_STRIDE23 : NCX_STRIDE;
    unsigned has40 = 0; for (unsigned i = 0; i < x_nbs; i++) if (x_bs[i].kind >= 2u) has40 = 1;
    if (!has40 && !alloc_region(nv, ni, stride, &b, &vb, &ib)) { x_st.arena_full++; mark_bad(m, 0xFFFFFFFFu, 4); free_bs(); return; }
    if (has40) {   /* ncx_40: strides 32 (0x42E1E0) and 24 (0x42F2B0/0x42F0B0) in one model: a region per strip (checked for room first, so a refusal leaves nothing allocated) */
        uint32_t need[2] = { 0, 0 }, nidx = 0; for (unsigned i = 0; i < x_nbs; i++) { need[x_bs[i].kind >= 2u] += x_bs[i].nvtx; nidx += x_bs[i].nexp; }
        if (need[0] * NCX_STRIDE + need[1] * NCX_STRIDE23 + 32u * x_nbs > NCX_VBYTES || nidx > NCX_IDX) { x_st.arena_full++; mark_bad(m, 0xFFFFFFFFu, 4); free_bs(); return; }
    }
    m->st = (ncx_strip *)calloc(x_nbs, sizeof(ncx_strip));
    if (!m->st) { mark_bad(m, x_stamp + 600u, 5); free_bs(); return; }
    m->nstrip = (uint8_t)x_nbs;
    m->has40 = (uint8_t)has40;
    for (unsigned i = 0; i < x_nbs; i++) {
        ncx_strip *s = &m->st[i];
        const uint32_t sst = x_bs[i].kind >= 2u ? NCX_STRIDE23 : stride;
        if (has40 && !alloc_region(x_bs[i].nvtx, x_bs[i].nexp, sst, &b, &vb, &ib)) { x_st.arena_full++; x_nbs = i; for (unsigned k = i; k < NCX_MAXST && x_bs[k].tv; k++) { free(x_bs[k].tv); free(x_bs[k].ti); x_bs[k].tv = NULL; x_bs[k].ti = NULL; } mark_bad(m, 0xFFFFFFFFu, 4); x_nbs = 0; return; }   /* (the regions taken so far stay unused until the scene changes) */
        s->list = x_bs[i].list; s->cw = x_bs[i].cw; s->uv16 = x_bs[i].uv16; s->nexp = x_bs[i].nexp; s->nvtx = x_bs[i].nvtx; s->slen = x_bs[i].slen;
        s->f10_rel = x_bs[i].f10_rel; s->f14 = x_bs[i].f14; s->f00 = x_bs[i].f00; s->efc = x_bs[i].efc; s->last_sv = x_bs[i].last_sv; s->last_slot = x_bs[i].last_slot;
        s->blk = (uint16_t)b; s->stride = (uint8_t)sst; s->kind = (uint8_t)x_bs[i].kind; s->gbase = vb; s->gstart = ib; s->tv = x_bs[i].tv; s->ti = x_bs[i].ti; x_bs[i].tv = NULL; x_bs[i].ti = NULL;
        vb += s->nvtx; ib += s->nexp;
    }
    x_nbs = 0;
    /* (the hash is taken at the END of the learning call, the vertices were copied during it: a rewrite in between is caught by the per-vertex verify mode only; the data of a rigid node does not change inside its own draw) */
    m->hash = model_hash(x_ctx_g, m); m->stamp = x_stamp; m->stable = 0; probe_pick(m, x_ctx_g);
    m->state = X_PENDING; x_pend[x_npend++] = m; x_st.built++;
}
void sa2v_ncx_end(void) {
    if (--x_depth) return;
    ncx_ctx *c = &x_ctx;
    if (c->mode == NCX_LEARN) finalize(c);
    else if ((c->mode == NCX_SERVE || c->mode == NCX_VERIFY) && !c->failed && c->k < c->m->nstrip) x_st.miss++;
    sa2v_ncx_top = NULL;
}
int sa2v_ncx_try_serve(const u8 *g, uint32_t model, uint32_t vlist, uint32_t varr, const void *state, int f29) {
    extern int sa2v_cpk_nocache __attribute__((weak));
    if (&sa2v_cpk_nocache && sa2v_cpk_nocache) return 0;
    if (sa2v_ncx_mode != 1 || sa2v_ncx_vskip != 1 || x_depth) return 0;
    if (f29 && !sa2v_ncx_f29) return 0;
    const uintptr_t me = sa2v_self_tp();
    if (!x_owner || me != x_owner) return 0;
    const uint32_t gm = rd32(g + 0x0174B040u), lv = (uint32_t)rd16(g + 0x01934B70u), gs = (uint32_t)rd16(g + 0x01934BE0u);
    const uint32_t sc = (gm & 0xFFFFu) ^ (lv << 16) ^ 0x5A000000u;
    if (sc != x_scene || (gm != 14u && gs <= 4u)) return 0;
    const uint32_t plist = rd32(g + model + 4u);
    ncx_model *m = lookup(model, vlist, plist);
    if (m->state == X_BAD && m->vlist == vlist && m->plist == plist) {
        const uint32_t pass_now = rd32(g + 0x0174B03Cu);
        if (pass_now < m->bad_until) { sa2v_ncx_skip_vl = vlist; sa2v_ncx_skip_pl = plist; sa2v_ncx_skip_pass = pass_now; }
        return 0;
    }
    if (m->state != X_READY || m->vlist != vlist || m->plist != plist || m->stable < sa2v_ncx_prob || (m->vt != 0x29u && (f29 || m->vt != 0x23u)) || m->noskip) return 0;
    if (f29 && !m->f29_seen) return 0;
    return ncx_begin_i(g, model, vlist, varr, state, f29);
}
void sa2v_ncx_abort_serve(void) {
    if (x_depth) --x_depth;
    sa2v_ncx_top = NULL;
}
#ifndef __arm__
unsigned sa2v_ncx_od_why;
static void rj_drawer(const ncx_ctx *c);
#endif
void sa2v_ncx_other_drawer(void) { ncx_ctx *c = sa2v_ncx_top; if (c) {
#ifndef __arm__
    if (!c->failed) rj_drawer(c);
    sa2v_ncx_od_why = 0;
#endif
    c->failed = 1; x_st.other++; mat_own(c); } }

int sa2v_ncx_k40_ok(void) { const ncx_ctx *c = sa2v_ncx_top; return sa2v_ncx_40 && c && !c->failed && c->m && c->m->vt == 0x29u && (c->mode == NCX_LEARN || c->m->has40); }   /* (serve / verify: only models learned with their 40h strips) */
void sa2v_ncx_note(ncx_ctx *c, const u8 *g, const sa2v_cpk_in *in, const sa2v_cpk_draw *d, const sa2v_cpk_globals *gl) {
    if (c->failed) return;
    ncx_model *m = c->m;
    const uint32_t K750 = m->vt == 0x23u;   /* K750: a 0x42E750 strip of a type-23h model (24-byte vertices: position, dword, u, v) */
    const uint32_t K40 = !K750 && (in->kind == 2u || in->kind == 3u);   /* ncx_40: 0x42F2B0 (kind 2) or env 0x42F0B0 (kind 3) of a type-29h model */
    const uint32_t ST = K750 || K40 ? NCX_STRIDE23 : NCX_STRIDE, KIND = K40 ? in->kind : K750;
    if (c->mode == NCX_LEARN) {
        if (K40 && (!sa2v_ncx_40 || in->skip)) { if (in->skip) x_st.k40_skip++; c->failed = 1; return; }   /* (skip words: never seen on the census models; their entry layout is left to the stock path) */
        if (in->kind != KIND || d->stride != ST || !d->nvtx || d->nvtx > NCX_VERTS || d->nexp > NCX_IDX || x_nbs >= NCX_MAXST) { c->failed = 1; return; }
        if (!d->slot || (!K40 && !d->uv) || !d->idx) { c->retry = 1; return; }
        const uint32_t sl = (in->kind == 2u) ? strip_len2(g, in->list, in->nstrip, 2u) : strip_len(g, in->list, in->nstrip);
        if (!sl) { c->failed = 1; return; }
        u8 *tv = (u8 *)malloc(d->nvtx * ST); uint16_t *ti = (uint16_t *)malloc(d->nexp * 2u);
        if (!tv || !ti) { free(tv); free(ti); c->failed = 1; return; }
        for (uint32_t i = 0; i < d->nvtx; i++) {
            const uint32_t src = slot_src(m, d->slot[i]);
            if (!src) { free(tv); free(ti); c->failed = 2; return; }   /* structural shared-slot model: another node's data (permanent until scene reset) */
            if (K40) memcpy(tv + i * ST, g + src, 24);   /* (the type-29h vertex: position, normal, as the slot's first 6 dwords hold them transformed) */
            else if (K750) { memcpy(tv + i * ST, g + src, 16); memcpy(tv + i * ST + 16u, &d->uv[2u * i], 8); }   /* (0x42ECD0 copies the source dword to slot + 18h unchanged) */
            else { memcpy(tv + i * NCX_STRIDE, g + src, 24); memcpy(tv + i * NCX_STRIDE + 24u, &d->uv[2u * i], 8); }
#if !defined(__arm__) && !defined(__vita__)
            { static int mut = -1; if (mut < 0) { const char *e = getenv("SA2V_NCX_MUT"); mut = e ? atoi(e) : 0; }   /* host mutants (the verify mode must catch each): 1 = one position lane off by 1e-4 relative, 2 = a normal lane, 3 = a UV */
              if (mut >= 1 && mut <= 3 && i == d->nvtx / 2u && !(K750 && mut == 2) && !(K40 && mut == 3)) { float f; u8 *q = tv + i * ST + (mut == 1 ? 4u : mut == 2 ? 16u : ST - 8u); memcpy(&f, q, 4); f = f * 1.0001f + 1e-4f; memcpy(q, &f, 4); }
              if (mut == 11 && K750 && i == d->nvtx / 2u) tv[i * ST + 13u] ^= 0x10u;
              if (mut == 12 && c->f29 && i == d->nvtx / 2u) tv[i * ST + 4u] ^= 1u; }   /* 12 = one bit (1 ulp) of a position lane, learnt from a flagged call (ncx_f29) */   /* 11 = one colour bit of a type-23h vertex */
#endif
        }
        memcpy(ti, d->idx, d->nexp * 2u);
        x_bs[x_nbs].kind = KIND; if (K40) x_st.k40_learn++;
        x_bs[x_nbs].list = in->list; x_bs[x_nbs].cw = in->nstrip; x_bs[x_nbs].uv16 = in->uv16; x_bs[x_nbs].nexp = d->nexp; x_bs[x_nbs].nvtx = d->nvtx; x_bs[x_nbs].slen = sl;
        x_bs[x_nbs].f10_rel = gl->f10 ? gl->f10 - gl->f08 : 0u; x_bs[x_nbs].f14 = gl->f14; x_bs[x_nbs].f00 = gl->f00; x_bs[x_nbs].efc = gl->efc; x_bs[x_nbs].last_sv = gl->last_sv; x_bs[x_nbs].last_slot = gl->last_slot;
#if !defined(__arm__) && !defined(__vita__)
        { static int mut = -1; if (mut < 0) { const char *e = getenv("SA2V_NCX_MUT"); mut = e ? atoi(e) : 0; } if (mut == 10) x_bs[x_nbs].last_sv ^= 1u; }   /* host mutant 10: a wrong recorded guest value (ncx=2 must see it) */
#endif
        if (gl->f08 != in->off || gl->f04 != d->nexp || gl->f0c != in->off + d->nexp * ST) { free(tv); free(ti); c->failed = 1; return; }   /* (the shape ncx_fast reproduces) */
        x_bs[x_nbs].tv = tv; x_bs[x_nbs].ti = ti; x_nbs++;
    } else if (c->mode == NCX_VERIFY) {   /* the stock compact draw (CPU-transformed bytes) against the static entry */
        if (c->k >= m->nstrip) { c->failed = 1; x_st.vbad++; x_st.vbad_why[0]++; return; }
        const ncx_strip *s = &m->st[c->k++];
        if (s->list != in->list || s->cw != in->nstrip || s->uv16 != in->uv16 || s->nexp != d->nexp || s->nvtx != d->nvtx || !s->tv || !s->ti || !d->vtx || !d->idx || in->kind != KIND || s->kind != KIND || d->stride != ST) { x_st.vbad++; if (K40) x_st.k40_vbad++; if (c->f29) { x_st.f29_vbad++; x_st.f29_vbad_why[0]++; } x_st.vbad_why[0]++; return; }
        if (memcmp(s->ti, d->idx, d->nexp * 2u)) { x_st.vbad++; x_st.vbad_why[1]++; if (K40) x_st.k40_vbad++; if (c->f29) { x_st.f29_vbad++; x_st.f29_vbad_why[1]++; } return; }
        if (gl->f08 == in->off && gl->f04 == s->nexp && gl->f0c == in->off + s->nexp * ST && gl->f10 == (s->f10_rel ? in->off + s->f10_rel : 0u) && gl->f14 == s->f14 && gl->f00 == s->f00 && gl->efc == s->efc &&
            gl->last_sv == s->last_sv && gl->last_slot == s->last_slot) x_st.fast_vok++; else x_st.fast_vbad++;   /* ncx_fast's guest values against this build's */
        if (c->f29) {   /* ncx_f29: the stock vertices are the copied model-space bytes (+ UV for non-40h): the entry must equal them byte for byte */
            if (K750) { x_st.vbad++; x_st.f29_vbad++; x_st.f29_vbad_why[0]++; return; }
            if (memcmp(s->tv, d->vtx, d->nvtx * ST)) { x_st.vbad++; x_st.vbad_why[2]++; x_st.f29_vbad++; x_st.f29_vbad_why[2]++; } else { x_st.vok++; x_st.f29_vok++; if (K40) x_st.k40_vok++; }
            return;
        }
        int bad = 0; float mp = 0, mn = 0;
        for (uint32_t i = 0; i < d->nvtx && !bad; i++) {
            const u8 *a = s->tv + i * ST, *b = d->vtx + i * ST;
            if (K40 ? 0 : K750 ? memcmp(a + 12, b + 12, 12) : memcmp(a + 24, b + 24, 8)) { bad = 2; break; }   /* (type 23h: the dword and the UV exact; type 40h: no UV) */
            float p[3], n[3] = { 0, 0, 0 }; memcpy(p, a, 12); if (!K750) memcpy(n, a + 12, 12);
            for (unsigned r = 0; r < 3; r++) {
                const float *q = c->mtx + 4u * r;
                const float gp = ((p[0] * q[0] + p[1] * q[1]) + p[2] * q[2]) + q[3], gn = (n[0] * q[0] + n[1] * q[1]) + n[2] * q[2];
                const float magp = fabsf(p[0] * q[0]) + fabsf(p[1] * q[1]) + fabsf(p[2] * q[2]) + fabsf(q[3]) + 1e-30f, magn = fabsf(n[0] * q[0]) + fabsf(n[1] * q[1]) + fabsf(n[2] * q[2]) + 1e-30f;
                const float ep = fabsf(gp - rdf(b + 4u * r)) / magp, en = K750 ? 0.0f : fabsf(gn - rdf(b + 12u + 4u * r)) / magn;
                if (ep > mp) mp = ep;
                if (en > mn) mn = en;
                if (!(ep <= 1e-6f) || !(en <= 1e-6f)) bad = 3;   /* (host: 0 exactly, the game runs its x87 at single precision and the order is the same; the allowance is for a fused multiply-add) */
            }
        }
        if (mp > x_st.vmax_p) x_st.vmax_p = mp;
        if (mn > x_st.vmax_n) x_st.vmax_n = mn;
        if (bad) { x_st.vbad++; x_st.vbad_why[bad == 2 ? 2 : 3]++; if (K750) x_st.t23_vbad++; if (K40) x_st.k40_vbad++; } else { x_st.vok++; if (K750) x_st.t23_vok++; if (K40) x_st.k40_vok++; }
    }
}
int sa2v_ncx_fastmatch(ncx_ctx *c, const u8 *g, const sa2v_cpk_in *in, uint32_t vsize, sa2v_cpk_draw *d, sa2v_cpk_globals *gl) {
    if (c->failed || c->mode != NCX_SERVE || c->k >= c->m->nstrip) return 0;
    const ncx_strip *s = &c->m->st[c->k];
    /* the compact build's own refusals (sa2v_cpk_build2: display-list cache flag, a strip already open, vertex size), then the entry; strips of <= 8 vertices keep the checked path */
    if (g[0x01A5570Au] || rd32(g + 0x01933F04u) || vsize != NCX_STRIDE || in->kind || s->kind || s->list != in->list || s->cw != in->nstrip || s->uv16 != in->uv16) return 0;
    c->k++;
    memset(d, 0, sizeof *d);
    d->guest_ptr = in->base + in->off; d->prim_count = s->nexp - 2u; d->nexp = s->nexp; d->nvtx = s->nvtx; d->stride = NCX_STRIDE; d->gpu = NCX_BLK0 - s->blk + 1u; d->gbase = s->gbase; d->gstart = s->gstart;
    gl->f08 = in->off; gl->f0c = in->off + s->nexp * NCX_STRIDE; gl->f04 = s->nexp; gl->f10 = s->f10_rel ? in->off + s->f10_rel : 0u; gl->f14 = s->f14; gl->f00 = s->f00; gl->efc = s->efc; gl->last_sv = s->last_sv; gl->last_slot = s->last_slot;
    x_st.fast_n++;
    return 1;
}
/* anim replay (sa2v_animreplay.c): the strips of the served call in flight. sa2v_ncx_ar_nstrip: their number (0 = not a plain served type-29h call);
 * sa2v_ncx_ar_strip: strip k's walker inputs; sa2v_ncx_ar_fast: strip k as sa2v_ncx_fastmatch would return it (any size: the replay reproduces a whole call whose
 * strips were all served, small ones included), c->k advanced; 0 = the strip does not match the entry */
unsigned sa2v_ncx_ar_nstrip(const ncx_ctx *c) { return (c && c->mode == NCX_SERVE && !c->failed && !c->k && c->m) ? c->m->nstrip : 0u; }
unsigned sa2v_ncx_ar_flags(const ncx_ctx *c) { return (c && c->m) ? ((c->f29 ? 1u : 0u) | (c->k750 ? 2u : 0u) | (c->m->has40 ? 4u : 0u)) : 0u; }
void sa2v_ncx_ar_strip(const ncx_ctx *c, unsigned k, uint32_t *list, uint32_t *cw, uint32_t *uv16, uint32_t *nexp) { const ncx_strip *s = &c->m->st[k]; *list = s->list; *cw = s->cw; *uv16 = s->uv16; *nexp = s->nexp; }
void sa2v_ncx_ar_strip_ex(const ncx_ctx *c, unsigned k, uint32_t *list, uint32_t *cw, uint32_t *uv16, uint32_t *nexp, uint8_t *kind, uint8_t *stride) { const ncx_strip *s = &c->m->st[k]; *list = s->list; *cw = s->cw; *uv16 = s->uv16; *nexp = s->nexp; *kind = s->kind; *stride = s->stride; }
int sa2v_ncx_ar_fast(ncx_ctx *c, const sa2v_cpk_in *in, sa2v_cpk_draw *d, sa2v_cpk_globals *gl) {
    if (c->failed || c->mode != NCX_SERVE || c->k >= c->m->nstrip) return 0;
    const ncx_strip *s = &c->m->st[c->k];
    if (s->list != in->list || s->cw != in->nstrip || s->uv16 != in->uv16 || s->kind != in->kind) return 0;
    const uint32_t st = s->stride;
    c->k++;
    memset(d, 0, sizeof *d);
    d->guest_ptr = in->base + in->off; d->prim_count = s->nexp - 2u; d->nexp = s->nexp; d->nvtx = s->nvtx; d->stride = st; d->gpu = NCX_BLK0 - s->blk + 1u; d->gbase = s->gbase; d->gstart = s->gstart;
    gl->f08 = in->off; gl->f0c = in->off + s->nexp * st; gl->f04 = s->nexp; gl->f10 = s->f10_rel ? in->off + s->f10_rel : 0u; gl->f14 = s->f14; gl->f00 = s->f00; gl->efc = s->efc; gl->last_sv = s->last_sv; gl->last_slot = s->last_slot;
    return 1;
}
int sa2v_ncx_match(ncx_ctx *c, const sa2v_cpk_in *in, sa2v_cpk_draw *d) {
#if !defined(__arm__) && !defined(__vita__)
    { static int mut = -1; if (mut < 0) { const char *e = getenv("SA2V_NCX_MUT"); mut = e ? atoi(e) : 0; } if (mut == 6 && c->mode == NCX_SERVE) { c->k++; return 0; } }   /* host mutant 6: a skipped call's strips drawn the stock way without the late write */
#endif
    if (c->failed || (c->mode != NCX_SERVE && c->mode != NCX_VERIFY)) { mat_own(c); return 0; }
    const ncx_model *m = c->m;
    const unsigned k = c->mode == NCX_VERIFY ? (unsigned)c->k - 1u : c->k;   /* (verify: sa2v_ncx_note advanced k) */
    if (k >= m->nstrip) { c->failed = 1; mat_own(c); return 0; }
    const ncx_strip *s = &m->st[k];
    if (s->list != in->list || s->cw != in->nstrip || s->uv16 != in->uv16 || s->nexp != d->nexp || s->nvtx != d->nvtx || in->kind != s->kind || d->stride != s->stride) { c->failed = 1; x_st.miss++; mat_own(c); return 0; }
    if (c->mode == NCX_SERVE) c->k++;
    d->gpu = NCX_BLK0 - s->blk + 1u; d->gbase = s->gbase; d->gstart = s->gstart;
    return 1;
}
#if !defined(__arm__) && !defined(__vita__)
void sa2v_d3d9_ncx_vsf(float (*out)[4]) __attribute__((weak));
/* host proof input (SA2V_NCX_VSDUMP=file, tools/nce/ncx_vs_proof.py): for every 40th strip the front end would draw: the node matrix, the model-space vertices, the stock (CPU-transformed)
 * vertices and the 256 VS float registers at the draw; the tool runs the real vertex shader both ways and compares the outputs the pixel shader reads */
static void vsdump(const ncx_ctx *c, const sa2v_cpk_draw *d) {
    static FILE *f; static int on = -1; static unsigned n;
    if (on < 0) { const char *e = getenv("SA2V_NCX_VSDUMP"); f = e ? fopen(e, "wb") : NULL; on = f != NULL; }
    static int only23 = -1; if (only23 < 0) only23 = getenv("SA2V_NCX_VSDUMP23") != NULL;
    static int only40 = -1; if (only40 < 0) only40 = getenv("SA2V_NCX_VSDUMP40") != NULL;   /* (SA2V_NCX_VSDUMP40=1: every 2nd type-40h strip only) */   /* (SA2V_NCX_VSDUMP23=1: every 4th type-23h strip only) */
    if (!on || c->f29 || !sa2v_d3d9_ncx_vsf || !d->vtx || (unsigned)c->k < 1u || (only23 ? (!c->k750 || (n++ % 4u)) : only40 ? (!c->m->st[c->k - 1u].kind || (n++ % 2u)) : (n++ % 40u))) return;
    const ncx_strip *s = &c->m->st[c->k - 1u];
    if (!s->tv || s->nvtx != d->nvtx) return;
    static float reg[256][4]; sa2v_d3d9_ncx_vsf(reg);
    const uint32_t hdr[2] = { s->kind >= 2u ? 0x3358434Eu : s->stride == NCX_STRIDE23 ? 0x3258434Eu : 0x3158434Eu, d->nvtx };   /* 'NCX3' = the {position, normal} strips of ncx_40 */   /* 'NCX1' = 32-byte vertices, 'NCX2' = the 24-byte ones of ncx_t23 */
    fwrite(hdr, 4, 2, f); fwrite(c->mtx, 4, 12, f); fwrite(reg, 16, 256, f); fwrite(s->tv, s->stride, d->nvtx, f); fwrite(d->vtx, s->stride, d->nvtx, f); fflush(f);
}
void sa2v_ncx_vsdump(const ncx_ctx *c, const sa2v_cpk_draw *d) { vsdump(c, d); }
#endif
void (*sa2v_ar_cap_fn)(void);   /* anim replay (sa2v_animreplay.c): set while a stock walk of a served call is recorded / verified; called after each served strip draw */
void sa2v_ncx_served(ncx_ctx *c, int drawn, uint32_t why) {
    if (c->mode == NCX_VERIFY) { if (drawn) x_st.vdry_ok++; else x_st.vdry_no[why & 7u]++; return; }
    if (drawn && __builtin_expect(sa2v_ar_cap_fn != NULL, 0)) sa2v_ar_cap_fn();
    if (drawn) { x_st.served++; if (c->f29) x_st.f29_served++; if (c->k750) x_st.t23_served++; if (c->k && c->m->st[c->k - 1u].kind >= 2u) x_st.k40_served++; if (why == 6u) x_st.lost++; } else { x_st.refused[why & 7u]++; if (c->f29) x_st.f29_refused[why & 7u]++; c->failed = 1; mat_own(c); }
}
/* ------------------------------------------------------------------------------------------------ piece 3: the shadow pass of a served rigid model */
#define NCX_SBLK   11u                    /* the front end's block for the stride-12 position geometry */
#define NCX_SVERTS (NCX_VBYTES / 12u)
static struct { uint32_t vused, iused; uint8_t made; } x_sblk;
static struct { uint8_t mode; ncx_model *m; u8 mtx[48]; uint32_t f0c0, model; } x_sc;   /* mode: NCX_LEARN / NCX_VERIFY of the dl-mode call in flight */
/* verify (ncx_shd=2): are the replayed cells ALL the stock call changes in the guest's render globals / wrapper caches? The regions are copied before the stock call, the replay is applied to the
 * copy, and the copy must equal the memory after the stock call (first difference kept for the NCXH line) */
static const struct { uint32_t a, n; } SW[] = { { 0x0174BB00u, 0x800u }, { 0x02C41D00u, 0x1400u }, { 0x02B01AC0u, 0xC0u }, { 0x00869240u, 0x50u }, { 0x019346E0u, 0x300u }, { 0x01933EF0u, 0x30u },
                                                { 0x01A55780u, 0xE0u }, { 0x025EFE00u, 0x500u }, { 0x0174F600u, 0x200u }, { 0u, 0x400u } };   /* (the last: the device wrapper object) */
#define SW_N (sizeof SW / sizeof SW[0])
static u8 x_sw[0x3000]; static uint32_t x_sw_w, x_sw_diff[3];
static void sw_snap(const u8 *g, uint32_t w) { uint32_t o = 0; x_sw_w = w; for (unsigned i = 0; i < SW_N; i++) { memcpy(x_sw + o, g + (SW[i].a ? SW[i].a : w), SW[i].n); o += SW[i].n; } }
/* into EVERY region copy that holds the cell: the wrapper object (the last region) can lie inside one of the fixed regions (seen: w inside 0x02C41D00, the NCXH / NCXG other-cell at w + 60h) */
static void sw_put(uint32_t addr, uint32_t v) { uint32_t o = 0; for (unsigned i = 0; i < SW_N; i++) { const uint32_t a = SW[i].a ? SW[i].a : x_sw_w; if (addr >= a && addr + 4u <= a + SW[i].n && o + (addr - a) + 4u <= sizeof x_sw) memcpy(x_sw + o + (addr - a), &v, 4); o += SW[i].n; } }
static int sw_cmp(const u8 *g);
void sa2v_ncx_k40_chain(const u8 *g, uint32_t w, uint32_t decl, int phase) {   /* (sa2v_ncx.h) the wide compare of piece 3 for the 0x42F2B0 chain: what the stock 0x41C620 chain leaves = the replay of s2b0_compact's served path? */
    if (!phase) { sw_snap(g, w); return; }
    const uint32_t a[8] = { w + 0x60u, w + 0x64u, 0x01933EFCu, 0x01933F00u, 0x01933F04u, 0x01933F08u, 0x01933F10u, 0x01933F14u };
    for (unsigned k = 0; k < 8; k++) sw_put(a[k], k ? 0u : decl);
    if (sw_cmp(g)) x_st.k40_cok++; else { if (!x_st.k40_cbad) memcpy(x_st.k40_cdiff, x_sw_diff, sizeof x_st.k40_cdiff); x_st.k40_cbad++; }
}
static int sw_cmp(const u8 *g) { uint32_t o = 0; for (unsigned i = 0; i < SW_N; i++) { const uint32_t a = SW[i].a ? SW[i].a : x_sw_w; if (memcmp(x_sw + o, g + a, SW[i].n)) { for (uint32_t k = 0; k < SW[i].n; k += 4u) if (memcmp(x_sw + o + k, g + a + k, 4)) { x_sw_diff[0] = a + k; x_sw_diff[1] = rd32(x_sw + o + k); x_sw_diff[2] = rd32(g + a + k); break; } return 0; } o += SW[i].n; } return 1; }
static uint32_t sig_walk(const u8 *g, uint32_t p, uint32_t h, int allow45, int depth, int *okp, uint16_t *lhdr, uint8_t *hhdr) {   /* the structure the walker 0x42CF30 follows (chunk 4 ends a list, chunk 5 walks a remembered one) */
    for (unsigned n = 0; n < 256; n++) {
        if (!in_guest(p)) { *okp = 0; return h; }
        const uint32_t hdr = rd16(g + p), t = hdr & 0xFFu;
        if (t == 0xFFu) return xmix(h, 0xFFu);
        if (t == 4u || t == 5u) {
            if (!allow45) { *okp = 0; return h; }
            h = xmix(h, hdr);
            if (t == 4u) return h;
            const uint32_t tgt = rd32(g + 0x02670340u + 4u * (hdr >> 8));
            if (depth >= 3) { *okp = 0; return h; }
            h = sig_walk(g, tgt, xmix(h, tgt), allow45, depth + 1, okp, lhdr, hhdr); if (!*okp) return h;
            p += 2u;
        }
        else if (t < 8u) { h = xmix(h, t); p += 2u; }
        else if (t < 0x10u) { h = xmix(h, t); p += 4u; }
        else if (t < 0x40u) { const int32_t sz = rd16s(g + p + 2u); if (sz < 0) { *okp = 0; return h; } h = xmix(h, t | (uint32_t)sz << 16); p += 4u + 2u * (uint32_t)sz; }
        else {
            const int32_t sz = rd16s(g + p + 2u); if (sz < 0) { *okp = 0; return h; }
            const uint32_t cnt = rd16(g + p + 4u);
            if (lhdr && hhdr) {
                if (cnt >> 14) *hhdr = 2u;   /* multi-pass strip skip: fall back to exact full-flag sig */
                else if (*hhdr != 2u) { *lhdr = (uint16_t)hdr; *hhdr = 1u; }
            }
            h = xmix(xmix(h, hdr | (uint32_t)sz << 16), cnt);
            p += 4u + 2u * (uint32_t)sz;
        }
    }
    *okp = 0; return h;
}
/* Wave 55: 0x42CF30 only tests bit 0x4000 of ((hdr & [0x25F0268]) | [0x25F02D4]) for strip geometry; other bits only affect [0x1A55838] = (int8_t)(di>>8). */
static inline uint32_t shd_v838_now(const u8 *g, uint32_t def, uint16_t lhdr, uint8_t hhdr) {
    if (hhdr != 1u) return def;
    uint16_t di = lhdr;
    if (rd32(g + 0x025F02D8u) & 0x800u) di = (uint16_t)((di & rd32(g + 0x025F0268u)) | rd32(g + 0x025F02D4u));
    return (uint32_t)(int32_t)(int8_t)(di >> 8);
}
static uint32_t shd_sig2(const u8 *g, uint32_t plist, int allow45, uint16_t *lhdr_out, uint8_t *hhdr_out) {
    int ok = 1; uint16_t lhdr = 0; uint8_t hhdr = 0;
    uint32_t h = sig_walk(g, plist, 0x51AD0u, allow45, 0, &ok, &lhdr, &hhdr);
    if (!ok) return 0;
    if (lhdr_out) *lhdr_out = lhdr;
    if (hhdr_out) *hhdr_out = (hhdr == 1u) ? 1u : 0u;
    const uint32_t f = rd32(g + 0x025F02D8u) & 0x800u;
    if (hhdr == 1u) {
        const uint32_t f_and = f ? (rd32(g + 0x025F0268u) & 0x4000u) : 0x4000u;
        const uint32_t f_or  = f ? (rd32(g + 0x025F02D4u) & 0x4000u) : 0u;
        h = xmix(xmix(h, f_and), f_or);
    } else {
        h = xmix(h, f); if (f) { h = xmix(h, rd32(g + 0x025F0268u)); h = xmix(h, rd32(g + 0x025F02D4u)); }
    }
    return h | 1u;
}
static uint32_t shd_sig(const u8 *g, uint32_t plist) { return shd_sig2(g, plist, 0, NULL, NULL); }
static int shd_route(const u8 *g, uint32_t *decl, uint32_t *w_) {   /* the plain draw route of 0x41C070 (as nce_cup): wrapper method 0x867D60, no display-list cache, 12-byte position vertices */
    const uint32_t w = rd32(g + 0x01A557C0u), fmt = rd32(g + 0x0174F7ECu);
    if (g[0x01A5570Au] || !in_guest(w) || !in_guest(rd32(g + w)) || rd32(g + rd32(g + w) + 0x54u) != 0x867D60u || !in_guest(fmt) || rd32(g + fmt + 0x24u) != 12u) return 0;
    *decl = rd32(g + fmt + 0x1Cu); *w_ = w;
    return *decl != 0;
}
static void x_sblk_reset(void) { x_sblk.vused = 0; x_sblk.iused = 0; }
/* ---- piece 4: gather entries (any model in the shadow pass): the index per expanded vertex and the slot of each unique vertex; valid while the strip chunks' bytes (hash per display pass) and
 * the walker signature hold */
typedef struct { uint32_t model, plist, sig, hash, stamp, nexp, nvtx, delta, v838, d108, ctgt[4], sig_f[3]; uint16_t last_hdr; uint8_t state, tries, nc, cix[4], sig_ok, static_bad, has_hdr; uint16_t *slot, *idx; } sg_ent;   /* d108: what the walk adds to [0x25F0108] (one down per chunk 5) */   /* state 0 none, 1 ready, 2 bad */
#define SG_N 256u
#define SG_MAXV 16384u
static sg_ent x_sg[SG_N]; static sg_ent *x_sgc; static uint8_t x_sg_tmp[SG_MAXV * 12] __attribute__((aligned(16))); static uint32_t x_sg_108;
static uint32_t sg_sig_cap(const u8 *g, uint32_t p, uint32_t h, int depth, sg_ent *e, int *okp, uint16_t *lhdr, uint8_t *hhdr) {
    for (unsigned n = 0; n < 256; n++) {
        if (!in_guest(p)) { *okp = 0; return h; }
        const uint32_t hdr = rd16(g + p), t = hdr & 0xFFu;
        if (t == 0xFFu) return xmix(h, 0xFFu);
        if (t == 4u || t == 5u) {
            h = xmix(h, hdr);
            if (t == 4u) return h;
            const uint32_t ix = hdr >> 8, tgt = rd32(g + 0x02670340u + 4u * ix);
            if (depth >= 3) { *okp = 0; return h; }
            if (e) { if (e->nc < 4u) { e->cix[e->nc] = (uint8_t)ix; e->ctgt[e->nc] = tgt; e->nc++; } else e->sig_ok = 0; }
            h = sg_sig_cap(g, tgt, xmix(h, tgt), depth + 1, e, okp, lhdr, hhdr); if (!*okp) return h;
            p += 2u;
        }
        else if (t < 8u) { h = xmix(h, t); p += 2u; }
        else if (t < 0x10u) { h = xmix(h, t); p += 4u; }
        else if (t < 0x40u) { const int32_t sz = rd16s(g + p + 2u); if (sz < 0) { *okp = 0; return h; } h = xmix(h, t | (uint32_t)sz << 16); p += 4u + 2u * (uint32_t)sz; }
        else {
            const int32_t sz = rd16s(g + p + 2u); if (sz < 0) { *okp = 0; return h; }
            const uint32_t cnt = rd16(g + p + 4u);
            if (cnt >> 14) *hhdr = 2u;
            else if (*hhdr != 2u) { *lhdr = (uint16_t)hdr; *hhdr = 1u; }
            h = xmix(xmix(h, hdr | (uint32_t)sz << 16), cnt);
            p += 4u + 2u * (uint32_t)sz;
        }
    }
    *okp = 0; return h;
}
static void sg_sig_fill(const u8 *g, sg_ent *e) {
    e->nc = 0; e->sig_ok = 1;
    int ok = 1; uint16_t lhdr = 0; uint8_t hhdr = 0;
    uint32_t h = sg_sig_cap(g, e->plist, 0x51AD0u, 0, e, &ok, &lhdr, &hhdr);
    if (!ok) { e->sig = 0; e->sig_ok = 0; e->has_hdr = 0; return; }
    e->last_hdr = lhdr; e->has_hdr = (hhdr == 1u) ? 1u : 0u;
    const uint32_t f = rd32(g + 0x025F02D8u) & 0x800u;
    if (e->has_hdr) {
        const uint32_t f_and = f ? (rd32(g + 0x025F0268u) & 0x4000u) : 0x4000u;
        const uint32_t f_or  = f ? (rd32(g + 0x025F02D4u) & 0x4000u) : 0u;
        e->sig_f[0] = 0u; e->sig_f[1] = f_and; e->sig_f[2] = f_or;
        h = xmix(xmix(h, f_and), f_or);
    } else {
        e->sig_f[0] = f; e->sig_f[1] = f ? rd32(g + 0x025F0268u) : 0u; e->sig_f[2] = f ? rd32(g + 0x025F02D4u) : 0u;
        h = xmix(h, f); if (f) { h = xmix(h, e->sig_f[1]); h = xmix(h, e->sig_f[2]); }
    }
    e->sig = h | 1u;
}
static inline int sg_sig_fast_ok(const u8 *g, const sg_ent *e) {
    if (!e->sig_ok) return 0;
    const uint32_t f = rd32(g + 0x025F02D8u) & 0x800u;
    if (e->has_hdr) {
        const uint32_t f_and = f ? (rd32(g + 0x025F0268u) & 0x4000u) : 0x4000u;
        const uint32_t f_or  = f ? (rd32(g + 0x025F02D4u) & 0x4000u) : 0u;
        if (f_and != e->sig_f[1] || f_or != e->sig_f[2]) return 0;
    } else {
        if (f != e->sig_f[0]) return 0;
        if (f && (rd32(g + 0x025F0268u) != e->sig_f[1] || rd32(g + 0x025F02D4u) != e->sig_f[2])) return 0;
    }
    for (unsigned i = 0; i < e->nc; i++) if (rd32(g + 0x02670340u + 4u * e->cix[i]) != e->ctgt[i]) return 0;
    return 1;
}
static uint32_t sg_hash_w(const u8 *g, uint32_t p, uint32_t h, int depth, int *okp) {
    for (unsigned n = 0; n < 256; n++) {
        if (!in_guest(p)) { *okp = 0; return h; }
        const uint32_t hdr = rd16(g + p), t = hdr & 0xFFu;
        if (t == 0xFFu || t == 4u) return h;
        if (t == 5u) { if (depth >= 3) { *okp = 0; return h; } h = sg_hash_w(g, rd32(g + 0x02670340u + 4u * (hdr >> 8)), h, depth + 1, okp); if (!*okp) return h; p += 2u; }
        else if (t < 8u) p += 2u;
        else if (t < 0x10u) p += 4u;
        else { const int32_t sz = rd16s(g + p + 2u); if (sz < 0) { *okp = 0; return h; } if (t >= 0x40u) h = xhash(g + p, 4u + 2u * (uint32_t)sz, h); p += 4u + 2u * (uint32_t)sz; }
    }
    *okp = 0; return h;
}
static uint32_t sg_hash(const u8 *g, uint32_t plist) { int ok = 1; const uint32_t h = sg_hash_w(g, plist, 0x6A7Eu, 0, &ok); return ok ? (h | 1u) : 0u; }   /* the strip chunks' bytes (slot indices) of the list and of the remembered lists it draws */
static void sg_clear(sg_ent *e, uint32_t model) { if (e->slot && &sa2v_cpk_sync && sa2v_cpk_sync) sa2v_cpk_sync(); free(e->slot); free(e->idx); memset(e, 0, sizeof *e); e->model = model; }
static void sg_reset(void) { if (&sa2v_cpk_sync && sa2v_cpk_sync) sa2v_cpk_sync(); for (unsigned i = 0; i < SG_N; i++) { free(x_sg[i].slot); free(x_sg[i].idx); } memset(x_sg, 0, sizeof x_sg); x_sgc = NULL; }
static int sg_begin(u8 *g, uint32_t model) {   /* x_sc.f0c0 / x_sc.model set by the caller; returns 0 / 1 (learn or verify hooks) / 8 (gather draw after the vertex pass) */
    uint32_t decl, w;
    const uint32_t plist = rd32(g + model + 4u);
    x_sg_108 = rd32(g + 0x025F0108u);
    if (rd32(g + 0x01933F04u) != 0 || !shd_route(g, &decl, &w)) { x_st.sg_no[0]++; return 0; }
    sg_ent *e = NULL;
    { unsigned h = ((model >> 2) * 2654435761u) >> 24; const unsigned first = h;   /* 8 bits, a window of 8 (an eviction makes two models relearn in turn) */
      for (unsigned n = 0; n < 8 && !e; n++, h = (h + 1u) & (SG_N - 1u)) if (x_sg[h].model == model || !x_sg[h].model) e = &x_sg[h];
      if (!e) { e = &x_sg[first]; sg_clear(e, model); x_st.sg_bad[2]++; } }
    if (e->model != model || e->plist != plist) { sg_clear(e, model); e->plist = plist; }
    if (e->state == 2) { x_st.sg_no[1]++; return 0; }
    if (e->state == 1) {
        if ((x_stamp - e->stamp) >= 60u) {
            x_st.sg_hash++;
            if (sg_hash(g, plist) != e->hash) {
                const uint8_t t = (uint8_t)(e->tries + 1u); sg_clear(e, model); e->plist = plist; e->tries = t;
                if (t > 6) { e->state = 2; x_st.sg_bad[2]++; return 0; }
            } else {
                const uint32_t sig = shd_sig2(g, plist, 1, NULL, NULL);
                if (!sig) { x_st.sg_no[0]++; return 0; }
                if (sig != e->sig) { x_st.sg_no[2]++; return 0; }
                e->stamp = x_stamp;
            }
        }
        if (e->state == 1) {
            if (!sg_sig_fast_ok(g, e)) {
                const uint32_t sig = shd_sig2(g, plist, 1, NULL, NULL);
                if (!sig) { x_st.sg_no[0]++; return 0; }
                if (e->sig != sig) { x_st.sg_no[2]++; return 0; }
            }
            x_sgc = e; x_sc.m = NULL;
            if (sa2v_ncx_shd == 2) { x_sc.mode = NCX_VERIFY; sw_snap(g, w); return 1; }
            return 8;
        }
    }
    const uint32_t sig = shd_sig2(g, plist, 1, NULL, NULL);
    if (!sig) { x_st.sg_no[0]++; return 0; }
    x_sgc = e; x_sc.m = NULL;
    x_sc.mode = NCX_LEARN;
    return 1;
}
void sa2v_ncx_shd_abort(void) { x_sc.mode = NCX_NONE; x_sgc = NULL; }
int sa2v_ncx_shd_gdraw(u8 *g) {
    sg_ent *e = x_sgc; uint32_t decl, w;
    if (!e || e->state != 1 || !shd_route(g, &decl, &w) || rd32(g + 0x01933F04u) != 0 || rd32(g + 0x01933F0Cu) != x_sc.f0c0) { x_st.sg_no[3]++; return 0; }
    const uint32_t varr = rd32(g + 0x025EFE48u);
    const int cached = g[w + 0x374u] && rd32(g + w + 0x60u) == decl;
    {
        extern int sa2v_shd_job __attribute__((weak));
        extern int sa2v_vj_raw_mode(void) __attribute__((weak));
        extern int sa2v_vj_mode(void) __attribute__((weak));
        extern int sa2v_vj_has_pending(void) __attribute__((weak));
        extern const void *sa2v_vj_sgather_fill(const uint8_t *, uint32_t, uint32_t, const uint16_t *) __attribute__((weak));
        extern int sa2v_d3d9_ncx_shd_up_fill(uint32_t, const uint16_t *, uint32_t, uint32_t, int, const void *) __attribute__((weak));
        const int vjm_ = (&sa2v_vj_raw_mode ? sa2v_vj_raw_mode() : (&sa2v_vj_mode ? sa2v_vj_mode() : 0));
        if (&sa2v_shd_job && sa2v_shd_job && vjm_ == 1 && (!&sa2v_vj_has_pending || sa2v_vj_has_pending()) && &sa2v_vj_sgather_fill && &sa2v_d3d9_ncx_shd_up_fill) {
            if (sa2v_d3d9_ncx_shd_up_fill(e->nvtx, e->idx, e->nexp, decl, !cached, sa2v_vj_sgather_fill(g, varr, e->nvtx, e->slot)))
                goto sg_drawn;
        }
    }
    if (&sa2v_cpk_sync && sa2v_cpk_sync) sa2v_cpk_sync();   /* (no queued job may still write the slots) */
    {
        const u8 *va = g + varr;
        const uint16_t *sl = e->slot;
        uint32_t *dst = (uint32_t *)(void *)x_sg_tmp;
        for (uint32_t i = 0, nv = e->nvtx; i < nv; i++) {
            const u8 *sp = va + ((uint32_t)sl[i] << 5);
            dst[0] = rd32(sp); dst[1] = rd32(sp + 4u); dst[2] = rd32(sp + 8u);
            dst += 3;
        }
    }
    if (!sa2v_d3d9_ncx_shd_up(x_sg_tmp, e->nvtx, e->idx, e->nexp, decl, !cached)) { x_st.sg_no[3]++; return 0; }
sg_drawn:;
    const uint32_t z = 0, f0c = x_sc.f0c0 + e->delta, v838 = shd_v838_now(g, e->v838, e->last_hdr, e->has_hdr);
    memcpy(g + 0x01A55840u, &z, 4); memcpy(g + 0x01A55838u, &v838, 4); memcpy(g + 0x01A5583Cu, &z, 4);
    memcpy(g + 0x01933F0Cu, &f0c, 4); memcpy(g + 0x01933EFCu, &z, 4); memcpy(g + 0x01933F00u, &z, 4); memcpy(g + 0x01933F04u, &z, 4); memcpy(g + 0x01933F08u, &z, 4); memcpy(g + 0x01933F10u, &z, 4); memcpy(g + 0x01933F14u, &z, 4);
    memcpy(g + w + 0x60u, &decl, 4); memcpy(g + w + 0x64u, &z, 4);
    { const uint32_t v108 = rd32(g + 0x025F0108u) + e->d108; memcpy(g + 0x025F0108u, &v108, 4); }
    x_st.sg_served++;
    return 1;
}
/* learning the slot of every expanded vertex without parsing the strips: before the stock walker runs, the positions of every slot the model's lists can read are replaced by a tag
 * (x = the slot number, y / z markers: ordinary floats, the walker's FLD / FSTP copies keep them); after it the tags in the UP buffer name the slot of each expanded vertex, the slots get
 * their positions back and the UP buffer gets the real positions, so the stock draw that follows is unchanged. (Matching positions instead is ambiguous: two slots can hold equal positions in one frame.) */
static u8 *x_sg_save; static uint32_t x_sg_lo, x_sg_hi;
#define SG_TY 123456.0f
#define SG_TZ -654321.0f
void sa2v_ncx_shd_pre(u8 *g) {
    if (&sa2v_cpk_sync && sa2v_cpk_sync && (x_sc.mode == NCX_LEARN || x_sc.mode == NCX_VERIFY)) sa2v_cpk_sync();   /* Wave 7: drain shd_job=1 e520 writes to varr before 0x42CF30 + shd_mid compare */
    sg_ent *e = x_sgc;
    x_sg_hi = 0;
    if (!e || x_sc.mode != NCX_LEARN) return;
    const bc_ent *b = bc_get(g, e->model);
    uint32_t lo = 0, hi = 0;
    if (!b->unknown && b->hasr && b->rhi > b->rlo) { lo = b->rlo; hi = b->rhi; }
    else if (e->plist) {
        bc_ent tmp; memset(&tmp, 0, sizeof tmp);
        uint32_t rlo = 0xFFFFu, rhi = 0;
        bc_plist(g, e->plist, &tmp, &rlo, &rhi, 0);
        if (!tmp.unknown && rhi > rlo) { lo = rlo; hi = rhi > 0xFFFFu ? 0xFFFFu : rhi; }
    }
    if (hi <= lo) { if (++e->tries > 4) { e->state = 2; x_st.sg_bad[0]++; } x_sc.mode = NCX_NONE; return; }
    const uint32_t varr = rd32(g + 0x025EFE48u);
    u8 *sv = (u8 *)malloc((hi - lo) * 12u);
    if (!sv) { x_sc.mode = NCX_NONE; return; }
    if (&sa2v_cpk_sync && sa2v_cpk_sync) sa2v_cpk_sync();
    for (uint32_t s2 = lo; s2 < hi; s2++) { const float t[3] = { (float)s2, SG_TY, SG_TZ }; memcpy(sv + (s2 - lo) * 12u, g + varr + s2 * 0x20u, 12); memcpy(g + varr + s2 * 0x20u, t, 12); }
    free(x_sg_save); x_sg_save = sv; x_sg_lo = lo; x_sg_hi = hi;
}
static void sg_mid(u8 *g) {
    sg_ent *e = x_sgc;
    const uint32_t f04 = rd32(g + 0x01933F04u), f08 = rd32(g + 0x01933F08u), f0c = rd32(g + 0x01933F0Cu), base = rd32(g + 0x01933EF8u), varr = rd32(g + 0x025EFE48u);
    u8 *up = g + base + f08;
    if (x_sc.mode == NCX_LEARN) {
        x_st.sg_learn++;
        const uint32_t lo = x_sg_lo, hi = x_sg_hi;
        if (hi <= lo) { x_sc.mode = NCX_NONE; return; }
        for (uint32_t s2 = lo; s2 < hi; s2++) memcpy(g + varr + s2 * 0x20u, x_sg_save + (s2 - lo) * 12u, 12);   /* the slots, as they were */
        const int shape = !(f04 > NCX_IDX || f08 != x_sc.f0c0 || f0c - x_sc.f0c0 != f04 * 12u);
        uint16_t *map = (uint16_t *)malloc((hi - lo) * 2u), *ti = (uint16_t *)malloc((f04 ? f04 : 1u) * 2u), *sl = (uint16_t *)malloc((hi - lo) * 2u);
        uint32_t nv = 0; int ok = shape && map && ti && sl;
        if (map) memset(map, 0xFF, (hi - lo) * 2u);
        const uint32_t nall = (f0c >= x_sc.f0c0 && f0c - x_sc.f0c0 < 0x100000u) ? (f0c - x_sc.f0c0) / 12u : 0u;   /* everything the walker appended (with the expected shape: exactly the f04 expanded vertices) */
        up = g + base + x_sc.f0c0;
        for (uint32_t k = 0; k < nall; k++) {   /* every tagged vertex gets its real position back (also when the entry is refused) */
            float t[3]; memcpy(t, up + 12u * k, 12);
            const uint32_t s2 = (uint32_t)t[0];
            if (!(t[1] == SG_TY && t[2] == SG_TZ && t[0] >= (float)lo && t[0] < (float)hi && (float)s2 == t[0])) { ok = 0; continue; }
            memcpy(up + 12u * k, x_sg_save + (s2 - lo) * 12u, 12);
            if (!ok || k >= f04) continue;
            if (map[s2 - lo] == 0xFFFFu) { if (nv >= SG_MAXV) { ok = 0; continue; } sl[nv] = (uint16_t)s2; map[s2 - lo] = (uint16_t)nv++; }
            ti[k] = map[s2 - lo];
        }
        free(map); free(x_sg_save); x_sg_save = NULL; x_sg_hi = 0;
        if (!ok || !nv || f04 < 3u || rd32(g + 0x01A55840u) || rd32(g + 0x01A5583Cu) || rd32(g + 0x0174F7E8u) != rd32(g + 0x0174F7ECu)) { free(ti); free(sl); e->state = 2; x_st.sg_bad[1]++; x_sc.mode = NCX_NONE; return; }
        free(e->slot); free(e->idx);
        e->slot = sl; e->idx = ti; e->nexp = f04; e->nvtx = nv; e->delta = f0c - x_sc.f0c0; e->v838 = rd32(g + 0x01A55838u); e->d108 = rd32(g + 0x025F0108u) - x_sg_108; sg_sig_fill(g, e); e->hash = sg_hash(g, e->plist); e->stamp = x_stamp;
#if !defined(__arm__) && !defined(__vita__)
        { static int mut = -1; if (mut < 0) { const char *ev = getenv("SA2V_NCX_MUT"); mut = ev ? atoi(ev) : 0; } if (mut == 9 && nv > 2u) e->slot[1] = e->slot[2]; }   /* host mutant 9: a wrong slot (ncx_shd=2 must see it) */
#endif
    } else if (x_sc.mode == NCX_VERIFY) {   /* the stock expansion must be, byte for byte, the slots' positions through the entry */
        int bad = (f04 != e->nexp || f08 != x_sc.f0c0 || f0c - x_sc.f0c0 != e->delta) ? 1 : 0;
        for (uint32_t k = 0; k < f04 && !bad; k++) if (memcmp(up + 12u * k, g + varr + (uint32_t)e->slot[e->idx[k]] * 0x20u, 12)) bad = 2;
        if (bad) { x_st.sg_vbad[bad]++; x_sc.mode = NCX_NONE; }
    }
}
static void sg_end(u8 *g) {
    sg_ent *e = x_sgc; uint32_t decl = 0, w = 0;
    const uint32_t v838 = shd_v838_now(g, e->v838, e->last_hdr, e->has_hdr);
    const int ok = shd_route(g, &decl, &w) && !rd32(g + 0x01933EFCu) && !rd32(g + 0x01933F00u) && !rd32(g + 0x01933F04u) && !rd32(g + 0x01933F08u) && !rd32(g + 0x01933F10u) && !rd32(g + 0x01933F14u) &&
                   rd32(g + 0x01933F0Cu) == x_sc.f0c0 + e->delta && rd32(g + w + 0x60u) == decl && rd32(g + w + 0x64u) == 0 && rd32(g + 0x01A55840u) == 0 && rd32(g + 0x01A5583Cu) == 0 && rd32(g + 0x01A55838u) == v838 &&
                   rd32(g + 0x0174F7E8u) == rd32(g + 0x0174F7ECu) && rd32(g + 0x025F0108u) == x_sg_108 + e->d108;
    if (x_sc.mode == NCX_VERIFY) {
        int wide = 1;
        if (ok) {
            sw_put(0x025F0108u, x_sg_108 + e->d108);
            sw_put(0x01A55840u, 0); sw_put(0x01A55838u, v838); sw_put(0x01A5583Cu, 0);
            sw_put(0x01933F0Cu, x_sc.f0c0 + e->delta); sw_put(0x01933EFCu, 0); sw_put(0x01933F00u, 0); sw_put(0x01933F04u, 0); sw_put(0x01933F08u, 0); sw_put(0x01933F10u, 0); sw_put(0x01933F14u, 0);
            sw_put(w + 0x60u, decl); sw_put(w + 0x64u, 0); sw_put(0x0174F7E8u, rd32(g + 0x0174F7ECu)); sw_put(0x01A557FCu, rd32(g + 0x01A557FCu));
            sw_put(0x019346DCu, rd32(g + 0x019346DCu));   /* (the vertex pass, which runs in both: its type bits) */
            wide = sw_cmp(g);
        }
        if (ok && wide) x_st.sg_vok++; else if (!ok) x_st.sg_vbad[3]++; else x_st.sg_vbad[0]++;
    } else if (!ok) { e->state = 2; x_st.sg_bad[3]++; }
    else { e->state = 1; e->tries = 0; x_st.sg_ready++; }
    x_sc.mode = NCX_NONE;
}
static int shd_begin_static(u8 *g, uint32_t model, uint32_t vlist, uint32_t varr, const void *state);
__attribute__((hot))
int sa2v_ncx_shd_begin(u8 *g, uint32_t model, uint32_t vlist, uint32_t varr, const void *state) {
    x_sc.mode = NCX_NONE; x_sgc = NULL;
    if (!sa2v_ncx_mode || sa2v_self_tp() != x_owner || sa2v_ncx_top || x_depth) return 0;
    const uint32_t sc = (rd32(g + 0x0174B040u) & 0xFFFFu) ^ ((uint32_t)rd16(g + 0x01934B70u) << 16) ^ 0x5A000000u;
    sg_ent *sg_hit = NULL;
    /* Wave 32: O(1) gather-first short-circuit ONLY for models already proven permanently static_bad in this scene */
    if (__builtin_expect(sc == x_scene && sa2v_ncx_mode == 1, 1)) {
        const uint32_t plist = rd32(g + model + 4u);
        unsigned h = ((model >> 2) * 2654435761u) >> 24;
        for (unsigned n = 0; n < 8; n++, h = (h + 1u) & (SG_N - 1u)) {
            if (x_sg[h].model == model) {
                sg_hit = &x_sg[h];
                if (sg_hit->state == 1 && sg_hit->static_bad && sg_hit->plist == plist) {
                    x_stamp = rd32(g + 0x0174B03Cu); x_gw = g; x_sc.mode = NCX_NONE; x_sc.f0c0 = rd32(g + 0x01933F0Cu); x_sc.model = model;
                    return sg_begin(g, model);
                }
                break;
            }
            if (!x_sg[h].model) break;
        }
    }
    int perm_bad = 0;
    if (vlist && (rd32(g + vlist) & 0xFFu) != 0x2Cu) {
        const int r = shd_begin_static(g, model, vlist, varr, state);
        if (r > 0) return r;
        if (r < 0) perm_bad = 1;
    }
    if (sc != x_scene) return 0;
    x_stamp = rd32(g + 0x0174B03Cu); x_gw = g; x_sc.mode = NCX_NONE; x_sc.f0c0 = rd32(g + 0x01933F0Cu); x_sc.model = model;
    const int sr = sg_begin(g, model);
    if (perm_bad && sg_hit && sg_hit->model == model) sg_hit->static_bad = 1;
    return sr;
}
static ncx_model *sh_lookup(uint32_t model, uint32_t vlist, uint32_t plist) {
    unsigned h = ncx_vp_hash(vlist, plist, 24u), first = h;   /* 8 bits, keyed by (vlist, plist) */
    for (unsigned n = 0; n < 8; n++, h = (h + 1u) & (NCX_SHTAB - 1u)) {
        ncx_model *m = &x_sh[h];
        if (m->state == X_EMPTY && !m->vlist && !m->plist) { m->model = model; return m; }
        if (m->vlist == vlist && m->plist == plist) { m->model = model; return m; }
    }
    ncx_model *m = &x_sh[first];
    clear_ent(m, model, vlist, plist);
    return m;
}
static int shd_begin_static(u8 *g, uint32_t model, uint32_t vlist, uint32_t varr, const void *state) {
    x_sc.mode = NCX_NONE;
    if (!sa2v_ncx_mode || sa2v_self_tp() != x_owner || sa2v_ncx_top || x_depth) return 0;   /* (needs ncx=1 / 2: the main pass keeps the models and their validity; ab_live ncx=0/1 then switches all pieces) */
    const uint32_t sc = (rd32(g + 0x0174B040u) & 0xFFFFu) ^ ((uint32_t)rd16(g + 0x01934B70u) << 16) ^ 0x5A000000u;
    if (sc != x_scene) return 0;
    const uint32_t plist = rd32(g + model + 4u);
    ncx_model *m = NULL;
    { unsigned h = ncx_vp_hash(vlist, plist, 23u); for (unsigned n = 0; n < 8; n++, h = (h + 1u) & (NCX_TAB - 1u)) if (x_tab[h].vlist == vlist && x_tab[h].plist == plist) { m = &x_tab[h]; break; } }
    x_stamp = rd32(g + 0x0174B03Cu); x_gw = g;
    int sh_own = 0;
    if (!m || m->state != X_READY || m->vt != 0x29u || m->vlist != vlist || m->plist != plist || m->stable < sa2v_ncx_prob) {
        /* Fallback: standalone static shadow cache (handles models rejected/skipped in main pass: NCE, OBJWORLD, bad-drawer, shadow-only) */
        m = sh_lookup(model, vlist, plist);
        sh_own = 1;
        if (m->state != X_EMPTY && (m->vlist != vlist || m->plist != plist)) clear_ent(m, model, vlist, plist);
        if (m->state == X_BAD) { x_st.sh_no[0]++; return -1; }
        if (m->sh_state == 2) { x_st.sh_no[2]++; return -1; }
        if (m->state == X_EMPTY) {
            m->vlist = vlist; m->plist = plist;
            if (!vlist_scan_sh(g, m)) { m->state = X_BAD; x_st.sh_no[0]++; return -1; }
            m->hash = xhash(g + m->vlist, m->vhi - m->vlist, 0x1234567u);
            m->nstrip = 0; probe_pick(m, g);
            m->stamp = x_stamp; m->stable = 0; m->state = X_READY;
            x_st.sh_no[0]++; return 0;
        }
        if (!probe_ok(m, g)) {
            if (++m->fails >= 2u) { free_strips(m); m->state = X_BAD; }
            else { free_strips(m); m->hash = xhash(g + m->vlist, m->vhi - m->vlist, 0x1234567u); probe_pick(m, g); m->stamp = x_stamp; m->stable = 0; }
            x_st.sh_no[1]++; return 0;
        }
        if (m->stamp != x_stamp) {
            if (!(sa2v_ncx_seal && m->stable >= 32u)) {
                x_st.hash_runs++;
                const uint32_t hh = xhash(g + m->vlist, m->vhi - m->vlist, 0x1234567u);
                if (hh != m->hash) {
                    if (++m->fails >= 2u) { free_strips(m); m->state = X_BAD; }
                    else { free_strips(m); m->hash = hh; probe_pick(m, g); m->stamp = x_stamp; m->stable = 0; }
                    x_st.sh_no[1]++; return 0;
                }
            }
            m->stamp = x_stamp; if (m->stable < 255) m->stable++;
        }
        if (m->stable < sa2v_ncx_prob) { x_st.sh_no[0]++; return 0; }
    } else {
        if (m->sh_state == 2) { x_st.sh_no[2]++; return -1; }
        const int sealed = sa2v_ncx_seal && m->stable >= 32u;
        if (!probe_ok(m, g + ncx_ov_pf(g, m, !sealed && m->stamp != x_stamp))) { x_st.sh_no[1]++; return 0; }
        if (m->stamp != x_stamp) { if (!sealed) { x_st.hash_runs++; if (ncx_ov_hash(g, m) != m->hash) { x_st.sh_no[1]++; return 0; } } m->stamp = x_stamp; if (m->stable < 255) m->stable++; }   /* (a failure is handled by the model's next main-pass call) */
    }
    (void)sh_own;
    if (m->sh_state == 2) { x_st.sh_no[2]++; return 0; }
    uint32_t decl, w;
    const uint32_t top = rd32(g + 0x01A557FCu);
    if (!in_guest(top) || rd32(g + 0x01933F04u) != 0 || !shd_route(g, &decl, &w)) { x_st.sh_no[3]++; return 0; }
    const uint32_t f0 = rd32(g + 0x025F02D8u) & 0x800u;
    const uint32_t f1 = m->sh_has_hdr ? (f0 ? (rd32(g + 0x025F0268u) & 0x4000u) : 0x4000u) : (f0 ? rd32(g + 0x025F0268u) : 0u);
    const uint32_t f2 = m->sh_has_hdr ? (f0 ? (rd32(g + 0x025F02D4u) & 0x4000u) : 0u) : (f0 ? rd32(g + 0x025F02D4u) : 0u);
    uint32_t sig;
    if (m->sh_state == 1 && m->sh_sig_ok && (m->sh_has_hdr ? (m->sh_sig_f[1] == f1 && m->sh_sig_f[2] == f2) : (m->sh_sig_f[0] == f0 && m->sh_sig_f[1] == f1 && m->sh_sig_f[2] == f2))) {
        sig = m->sh_sig;
    } else {
        uint16_t lhdr = 0; uint8_t hhdr = 0;
        sig = shd_sig2(g, m->plist, 0, &lhdr, &hhdr);
        if (!sig) {
            m->sh_state = 2;
            m->sh_sig_ok = 0;
            x_st.sh_no[3]++;
            return -1;
        }
        if (m->sh_state == 1 && m->sh_sig == sig) {
            m->sh_last_hdr = lhdr; m->sh_has_hdr = hhdr;
            m->sh_sig_f[0] = hhdr ? 0u : f0;
            m->sh_sig_f[1] = hhdr ? (f0 ? (rd32(g + 0x025F0268u) & 0x4000u) : 0x4000u) : (f0 ? rd32(g + 0x025F0268u) : 0u);
            m->sh_sig_f[2] = hhdr ? (f0 ? (rd32(g + 0x025F02D4u) & 0x4000u) : 0u) : (f0 ? rd32(g + 0x025F02D4u) : 0u);
            m->sh_sig_ok = 1;
        }
    }
    memcpy(x_sc.mtx, g + top, 48); x_sc.m = m; x_sc.f0c0 = rd32(g + 0x01933F0Cu); x_sc.model = model;
    if (m->sh_state == 0) { x_sc.mode = NCX_LEARN; return 1; }   /* Wave 54: O(1) hash learns all 24 bones in <0.4 ms total; no cap needed (cap forced 20 bones onto slow stock for 5 frames!) */
    if (m->sh_state != 1 || m->sh_sig != sig) { x_st.sh_no[4]++; if (m->sh_state == 1 && ++m->sh_tries > 8) { m->sh_state = 2; m->sh_sig_ok = 0; x_st.sh_bad[5]++; } return 0; }
    sa2v_cpk_draw d; memset(&d, 0, sizeof d);
    d.guest_ptr = rd32(g + 0x01933EF8u) + x_sc.f0c0; d.prim_count = m->sh_nexp - 2u; d.nexp = m->sh_nexp; d.nvtx = m->sh_nvtx; d.stride = 12u; d.gpu = NCX_SBLK + 1u; d.gbase = m->sh_gbase; d.gstart = m->sh_gstart;
    uint32_t why = 0;
    const int cached = g[w + 0x374u] && rd32(g + w + 0x60u) == decl;
    if (sa2v_ncx_shd == 2) { if (sa2v_d3d9_ncx_shd_draw(&d, decl, !cached, (const float *)(const void *)x_sc.mtx, 1, &why)) x_st.sh_dry_ok++; else x_st.sh_fe[why & 7u]++; x_sc.mode = NCX_VERIFY; sw_snap(g, w);
        if (m->vt == 0x29u && sa2v_ncx_vskip == 2 && sa2v_n29_xform_pos && sa2v_n29_pc24) { const int p24 = sa2v_n29_pc24(state); for (unsigned i = 0; i < m->nrng; i++) st_add(varr, m->rlo[i], m->rn[i], m->rsrc[i], x_sc.mtx, p24, 1, 0, 0); }
        return 1; }
    if (!sa2v_d3d9_ncx_shd_draw(&d, decl, !cached, (const float *)(const void *)x_sc.mtx, 0, &why)) { x_st.sh_fe[why & 7u]++; return 0; }
    /* what the vertex pass, the walker and 0x41C070 leave (learned / checked against stock calls in sa2v_ncx_shd_end; UP buffer bytes and frame cells are dead) */
    const uint32_t z = 0, f0c = x_sc.f0c0 + m->sh_delta, v838 = shd_v838_now(g, m->sh_v838, m->sh_last_hdr, m->sh_has_hdr);
    memcpy(g + 0x01A55840u, &z, 4); memcpy(g + 0x01A55838u, &v838, 4); memcpy(g + 0x01A5583Cu, &z, 4);
    memcpy(g + 0x01933F0Cu, &f0c, 4); memcpy(g + 0x01933EFCu, &z, 4); memcpy(g + 0x01933F00u, &z, 4); memcpy(g + 0x01933F04u, &z, 4); memcpy(g + 0x01933F08u, &z, 4); memcpy(g + 0x01933F10u, &z, 4); memcpy(g + 0x01933F14u, &z, 4);
    memcpy(g + w + 0x60u, &decl, 4); memcpy(g + w + 0x64u, &z, 4);
    x_st.sh_served++;
    if (m->vt == 0x29u && sa2v_ncx_vskip == 1 && sa2v_n29_xform_pos && sa2v_n29_pc24) {   /* the position-only vertex pass is not run either: its ranges become stale (positions) */
        const int p24 = sa2v_n29_pc24(state);
        for (unsigned i = 0; i < m->nrng; i++) st_add(varr, m->rlo[i], m->rn[i], m->rsrc[i], x_sc.mtx, p24, 1, 0, 0);
        x_st.sh_skipv++;
        return 6;
    }
    if (m->vt == 0x29u && sa2v_ncx_vskip == 2 && sa2v_n29_xform_pos && sa2v_n29_pc24) { const int p24 = sa2v_n29_pc24(state); for (unsigned i = 0; i < m->nrng; i++) st_add(varr, m->rlo[i], m->rn[i], m->rsrc[i], x_sc.mtx, p24, 1, 0, 0); }   /* (verify: tracked as if skipped) */
    return 2;
}
static void shd_bad(ncx_model *m, unsigned why) { free(m->sh_tv); free(m->sh_ti); m->sh_tv = NULL; m->sh_ti = NULL; m->sh_state = 2; x_st.sh_bad[why & 7u]++; }
void sa2v_ncx_shd_mid(u8 *g) {   /* after the stock 0x42CF30: the expansion is in the UP buffer, the slots hold this call's positions */
    ncx_model *m = x_sc.m;
    if (x_sc.mode == NCX_NONE) return;
    if (x_sgc) { sg_mid(g); return; }
    const uint32_t f04 = rd32(g + 0x01933F04u), f08 = rd32(g + 0x01933F08u), f0c = rd32(g + 0x01933F0Cu), base = rd32(g + 0x01933EF8u), varr = rd32(g + 0x025EFE48u);
    const u8 *up = g + base + f08;
    if (x_sc.mode == NCX_LEARN) {
        x_st.sh_learn++;
        if (f04 < 3u || f04 > NCX_IDX || f08 != x_sc.f0c0 || f0c - x_sc.f0c0 != f04 * 12u || rd32(g + 0x01A55840u) || rd32(g + 0x01A5583Cu) || rd32(g + 0x0174F7E8u) != rd32(g + 0x0174F7ECu)) { if (++m->sh_tries > 4) shd_bad(m, 0); x_sc.mode = NCX_NONE; return; }
        uint32_t nslot = 0; for (unsigned i = 0; i < m->nrng; i++) nslot += m->rn[i];
        uint16_t *ti = (uint16_t *)malloc(f04 * 2u); u8 *tv = (u8 *)malloc((nslot ? nslot : 1u) * 12u);
        if (!ti || !tv) { free(ti); free(tv); x_sc.mode = NCX_NONE; return; }
        /* Wave 53: O(nslot + f04) generation-stamped static position hash + slot map (replaces 128 KB malloc/memset + quadratic O(f04*nslot) memcmp that burned 54 ms on Mech landing!) */
        enum { SHD_HT_BITS = 12u, SHD_HT_SZ = 1u << 12u };
        static uint32_t s_shd_px[SHD_HT_SZ], s_shd_py[SHD_HT_SZ], s_shd_pz[SHD_HT_SZ];
        static uint16_t s_shd_slot[SHD_HT_SZ], s_shd_htgen[SHD_HT_SZ];
        static uint16_t s_shd_ord[65536], s_shd_mgen[65536];
        static uint16_t s_shd_gen;
        if (++s_shd_gen == 0u) { memset(s_shd_htgen, 0, sizeof s_shd_htgen); memset(s_shd_mgen, 0, sizeof s_shd_mgen); s_shd_gen = 1u; }
        const uint16_t gen = s_shd_gen;
        const int use_ht = (nslot <= (SHD_HT_SZ / 2u));
        if (use_ht) {
            for (unsigned i = 0; i < m->nrng; i++) {
                for (uint32_t s2 = m->rlo[i], se = s2 + m->rn[i]; s2 < se; s2++) {
                    const u8 *vp = g + varr + s2 * 0x20u;
                    const uint32_t x = rd32(vp), y = rd32(vp + 4u), z = rd32(vp + 8u);
                    uint32_t h = ((x * 2654435761u) ^ (y * 2246822519u) ^ (z * 3266489917u)) >> (32u - SHD_HT_BITS);
                    while (s_shd_htgen[h] == gen) {
                        if (s_shd_px[h] == x && s_shd_py[h] == y && s_shd_pz[h] == z) break;   /* keep first matching slot (identical to linear break) */
                        h = (h + 1u) & (SHD_HT_SZ - 1u);
                    }
                    if (s_shd_htgen[h] != gen) {
                        s_shd_htgen[h] = gen; s_shd_px[h] = x; s_shd_py[h] = y; s_shd_pz[h] = z; s_shd_slot[h] = (uint16_t)s2;
                    }
                }
            }
        }
        uint32_t nv = 0; int ok = 1;
        for (uint32_t k = 0; k < f04 && ok; k++) {
            const u8 *pk = up + 12u * k;
            const uint32_t x = rd32(pk), y = rd32(pk + 4u), z = rd32(pk + 8u);
            if (k && x == rd32(pk - 12u) && y == rd32(pk - 8u) && z == rd32(pk - 4u)) { ti[k] = ti[k - 1u]; continue; }
            uint32_t found = 0xFFFFFFFFu;
            if (use_ht) {
                uint32_t h = ((x * 2654435761u) ^ (y * 2246822519u) ^ (z * 3266489917u)) >> (32u - SHD_HT_BITS);
                while (s_shd_htgen[h] == gen) {
                    if (s_shd_px[h] == x && s_shd_py[h] == y && s_shd_pz[h] == z) { found = s_shd_slot[h]; break; }
                    h = (h + 1u) & (SHD_HT_SZ - 1u);
                }
            } else {
                for (unsigned i = 0; i < m->nrng && found == 0xFFFFFFFFu; i++) for (uint32_t s2 = m->rlo[i]; s2 < (uint32_t)m->rlo[i] + m->rn[i]; s2++) if (!memcmp(g + varr + s2 * 0x20u, pk, 12)) { found = s2; break; }
            }
            if (found == 0xFFFFFFFFu) { ok = 0; break; }
            if (s_shd_mgen[found] != gen) { const uint32_t src = slot_src(m, found); if (!src) { ok = 0; break; } memcpy(tv + nv * 12u, g + src, 12); s_shd_mgen[found] = gen; s_shd_ord[found] = (uint16_t)nv++; }
            ti[k] = s_shd_ord[found];
        }
        if (!ok || !nv) { free(ti); free(tv); shd_bad(m, 1); x_sc.mode = NCX_NONE; return; }
        free(m->sh_tv); free(m->sh_ti);
        m->sh_tv = tv; m->sh_ti = ti; m->sh_nexp = f04; m->sh_nvtx = nv; m->sh_delta = f0c - x_sc.f0c0; m->sh_v838 = rd32(g + 0x01A55838u); m->sh_sig = shd_sig2(g, m->plist, 0, &m->sh_last_hdr, &m->sh_has_hdr);
#if !defined(__arm__) && !defined(__vita__)
        { static int mut = -1; if (mut < 0) { const char *e = getenv("SA2V_NCX_MUT"); mut = e ? atoi(e) : 0; }   /* host mutants 7 (a wrong position) / 8 (a wrong replayed cell): ncx_shd=2 must see them */
          if (mut == 7) { float f; memcpy(&f, tv + 4, 4); f = f * 1.001f + 0.01f; memcpy(tv + 4, &f, 4); } if (mut == 8) m->sh_v838 ^= 1u; }
#endif
    } else if (x_sc.mode == NCX_VERIFY) {   /* the stock expansion against the entry: count, and every position as float32 matrix x model position */
        int bad = (f04 != m->sh_nexp || f08 != x_sc.f0c0 || f0c - x_sc.f0c0 != m->sh_delta || !m->sh_tv || !m->sh_ti) ? 1 : 0; float mx = 0;
        const float *q0 = (const float *)(const void *)x_sc.mtx;
        for (uint32_t k = 0; k < f04 && !bad; k++) {
            float p[3]; memcpy(p, m->sh_tv + 12u * m->sh_ti[k], 12);
            for (unsigned r = 0; r < 3; r++) { const float *q = q0 + 4u * r; const float gp = ((p[0] * q[0] + p[1] * q[1]) + p[2] * q[2]) + q[3], mag = fabsf(p[0] * q[0]) + fabsf(p[1] * q[1]) + fabsf(p[2] * q[2]) + fabsf(q[3]) + 1e-30f;
                const float e = fabsf(gp - rdf(up + 12u * k + 4u * r)) / mag; if (e > mx) mx = e; if (!(e <= 1e-6f)) bad = 2; }
        }
        if (mx > x_st.sh_vmax) x_st.sh_vmax = mx;
        if (bad) { x_st.sh_vbad[bad]++; x_sc.mode = NCX_NONE; }
    }
}
void sa2v_ncx_shd_end(u8 *g) {   /* after the stock 0x41C070: the cells the served call writes must be what stock left */
    ncx_model *m = x_sc.m;
    if (x_sc.mode == NCX_NONE) return;
    if (x_sgc) { sg_end(g); return; }
    uint32_t decl = 0, w = 0;
    const uint32_t v838 = shd_v838_now(g, m->sh_v838, m->sh_last_hdr, m->sh_has_hdr);
    const int ok = shd_route(g, &decl, &w) && !rd32(g + 0x01933EFCu) && !rd32(g + 0x01933F00u) && !rd32(g + 0x01933F04u) && !rd32(g + 0x01933F08u) && !rd32(g + 0x01933F10u) && !rd32(g + 0x01933F14u) &&
                   rd32(g + 0x01933F0Cu) == x_sc.f0c0 + m->sh_delta && rd32(g + w + 0x60u) == decl && rd32(g + w + 0x64u) == 0 && rd32(g + 0x01A55840u) == 0 && rd32(g + 0x01A5583Cu) == 0 && rd32(g + 0x01A55838u) == v838 &&
                   rd32(g + 0x0174F7E8u) == rd32(g + 0x0174F7ECu);
    if (x_sc.mode == NCX_VERIFY) {
        int wide = 1;
        if (ok) {   /* the replay of sa2v_ncx_shd_begin on the copy */
            sw_put(0x01A55840u, 0); sw_put(0x01A55838u, v838); sw_put(0x01A5583Cu, 0);
            sw_put(0x01933F0Cu, x_sc.f0c0 + m->sh_delta); sw_put(0x01933EFCu, 0); sw_put(0x01933F00u, 0); sw_put(0x01933F04u, 0); sw_put(0x01933F08u, 0); sw_put(0x01933F10u, 0); sw_put(0x01933F14u, 0);
            sw_put(w + 0x60u, decl); sw_put(w + 0x64u, 0); sw_put(0x0174F7E8u, rd32(g + 0x0174F7ECu));
            sw_put(0x01A557FCu, rd32(g + 0x01A557FCu));   /* (0x42D500 itself pops the matrix between the two passes, served or not) */
            wide = sw_cmp(g);
        }
        if (ok && wide) x_st.sh_vok++; else if (!ok) x_st.sh_vbad[3]++; else x_st.sh_vbad[0]++;
    }
    else if (!ok) shd_bad(m, 2);
    else {
        uint32_t maxb = 1; if (&sa2v_nce_blocks && sa2v_nce_blocks > (int)NCX_SBLK) maxb = 0;
        if (!maxb || x_sblk.vused + m->sh_nvtx > NCX_SVERTS || x_sblk.iused + m->sh_nexp > NCX_IDX || x_npend >= NCX_PEND) shd_bad(m, 3);
        else { m->sh_blk = 0; m->sh_gbase = x_sblk.vused; m->sh_gstart = x_sblk.iused; x_sblk.vused += m->sh_nvtx; x_sblk.iused += m->sh_nexp; m->sh_state = 3; m->sh_tries = 0; x_pend[x_npend++] = m; }
    }
    x_sc.mode = NCX_NONE;
}
void sa2v_ncx_frame(void) {
    if (sa2v_ncx_vskip == 2 && x_gw && sa2v_self_tp() == x_owner) for (unsigned i = 0; i < sa2v_ncx_nstale; i++) { st_ent *e = &x_stale[i]; st_mat(e, e->lo, e->hi, 4); x_st.mat_n[4]--; x_st.mat_v[4] -= e->hi - e->lo; }   /* verify: every live range still equals the stock bytes */
    if (!x_npend) return;
    const int keep = x_keep || sa2v_ncx_mode == 2;
    for (unsigned i = 0; i < x_npend; i++) {
        ncx_model *m = x_pend[i];
        int ok = sa2v_d3d9_nce_block != NULL && sa2v_d3d9_nce_put != NULL;
        if (m->sh_state == 3) {   /* piece 3: the shadow geometry of a ready model */
            if (ok && !x_sblk.made) { if (sa2v_d3d9_nce_block(NCX_SBLK, NCX_VBYTES, NCX_IBYTES) != 0) ok = 0; else x_sblk.made = 1; }
            if (!ok) { shd_bad(m, 4); }
            else {
                for (uint32_t o = 0; o < m->sh_nvtx * 12u; o += 8184u) { const uint32_t n = m->sh_nvtx * 12u - o < 8184u ? m->sh_nvtx * 12u - o : 8184u; sa2v_d3d9_nce_put(NCX_SBLK, 0, m->sh_gbase * 12u + o, m->sh_tv + o, n); }
                for (uint32_t o = 0; o < m->sh_nexp * 2u; o += 8192u) { const uint32_t n = m->sh_nexp * 2u - o < 8192u ? m->sh_nexp * 2u - o : 8192u; sa2v_d3d9_nce_put(NCX_SBLK, 1, m->sh_gstart * 2u + o, (const u8 *)m->sh_ti + o, n); }
                if (!(x_keep || sa2v_ncx_shd == 2)) { free(m->sh_tv); free(m->sh_ti); m->sh_tv = NULL; m->sh_ti = NULL; }
                m->sh_state = 1; m->sh_sig_ok = 0; x_st.sh_ready++;
            }
            if (m->state != X_PENDING) continue;
        }
        for (unsigned k = 0; k < m->nstrip && ok; k++) {
            ncx_strip *s = &m->st[k]; const uint32_t fb = NCX_BLK0 - s->blk;
            if (!x_blk[s->blk].made) {
                if (sa2v_d3d9_nce_block(fb, NCX_VBYTES, NCX_IBYTES) != 0) { ok = 0; x_st.blkfail++; break; }
                x_blk[s->blk].made = 1;
            }
            const uint32_t vbytes = s->nvtx * s->stride;
            for (uint32_t o = 0; o < vbytes; o += 8192u) { const uint32_t n = vbytes - o < 8192u ? vbytes - o : 8192u; sa2v_d3d9_nce_put(fb, 0, s->gbase * s->stride + o, s->tv + o, n); x_st.upload_bytes += n; x_st.uploads++; }
            for (uint32_t o = 0; o < s->nexp * 2u; o += 8192u) { const uint32_t n = s->nexp * 2u - o < 8192u ? s->nexp * 2u - o : 8192u; sa2v_d3d9_nce_put(fb, 1, s->gstart * 2u + o, (const u8 *)s->ti + o, n); x_st.upload_bytes += n; x_st.uploads++; }
        }
        if (!ok) { mark_bad(m, 0xFFFFFFFFu, 6); continue; }
        if (!keep) for (unsigned k = 0; k < m->nstrip; k++) { free(m->st[k].tv); free(m->st[k].ti); m->st[k].tv = NULL; m->st[k].ti = NULL; }
        m->state = X_READY; x_st.ready++; if (m->vt == 0x23u) x_st.t23_ready++; if (m->has40) x_st.k40_ready++;
    }
    x_npend = 0;
}
void sa2v_ar_dump(void (*sink)(const char *)) __attribute__((weak));
void sa2v_arb_dump(void (*sink)(const char *)) __attribute__((weak));
void sa2v_ncx_dump(void (*sink)(const char *)) {
    if (sa2v_ar_dump) sa2v_ar_dump(sink);   /* ANIMRP line (sa2v_animreplay.c) */
    if (sa2v_arb_dump) sa2v_arb_dump(sink);   /* ANIMRPB line (sa2v_animreplay_b.c) */
    if (!sa2v_ncx_mode && !x_st.begins) return;
    char b[560];
    snprintf(b, sizeof b, "NCX mode %d prob %d: calls %u (nested %u) learn %u retry %u | built %u ready %u bad %u [vlist %u dyn %u drawer %u tries %u arena %u mem %u blk %u] | hash runs %u fail %u (probe %u) probation %u | serve calls %u strips %u miss %u other-drawer %u lost %u | fe refused [state %u vs %u ps %u texgen %u ident %u block %u] | blocks %u uploads %u %u KB resets %u",
             sa2v_ncx_mode, sa2v_ncx_prob, x_st.begins, x_st.nested, x_st.learn, x_st.retry, x_st.built, x_st.ready, x_st.bad, x_st.bad_why[0], x_st.bad_why[1], x_st.bad_why[2], x_st.bad_why[3], x_st.bad_why[4], x_st.bad_why[5], x_st.bad_why[6],
             x_st.hash_runs, x_st.hash_fail, x_st.probe_fail, x_st.probation, x_st.serve_calls, x_st.served, x_st.miss, x_st.other, x_st.lost,
             x_st.refused[0], x_st.refused[1], x_st.refused[2], x_st.refused[3], x_st.refused[4], x_st.refused[5], x_cur + (x_blk[x_cur < NCX_NBLK ? x_cur : NCX_NBLK - 1u].made ? 1u : 0u), x_st.uploads, x_st.upload_bytes >> 10, x_st.resets);
    if (sink) sink(b); else fprintf(stderr, "%s\n", b);
    if (sa2v_ncx_t23) { snprintf(b, sizeof b, "NCXT t23 %d: type-23h models ready %u | strips served %u | verify (ncx=2) strips ok %u bad %u", sa2v_ncx_t23, x_st.t23_ready, x_st.t23_served, x_st.t23_vok, x_st.t23_vbad); if (sink) sink(b); else fprintf(stderr, "%s\n", b); }
    if (sa2v_ncx_40) { snprintf(b, sizeof b, "NCX40 k40 %d: type-40h strips learned %u (refused: skip words %u) | models ready with 40h strips %u | strips served %u | verify (ncx=2) strips ok %u bad %u chain ok %u bad %u (%08x: %08x -> %08x)", sa2v_ncx_40, x_st.k40_learn, x_st.k40_skip, x_st.k40_ready, x_st.k40_served, x_st.k40_vok, x_st.k40_vbad, x_st.k40_cok, x_st.k40_cbad, x_st.k40_cdiff[0], x_st.k40_cdiff[1], x_st.k40_cdiff[2]); if (sink) sink(b); else fprintf(stderr, "%s\n", b); }
    if (sa2v_ncx_f29 || x_st.f29_calls || NCX_F29_ALWAYS) { snprintf(b, sizeof b, "NCXF29 f29 %d: flagged type-29h calls engaged %u (learning %u, ready %u) | strips served %u | fe refused [%u %u %u %u %u %u] | copy passes skipped %u late copies %u | verify (ncx=2) strips ok %u bad %u [match %u idx %u bytes %u]",
        sa2v_ncx_f29, x_st.f29_calls, x_st.f29_learn, x_st.f29_serve_calls, x_st.f29_served, x_st.f29_refused[0], x_st.f29_refused[1], x_st.f29_refused[2], x_st.f29_refused[3], x_st.f29_refused[4], x_st.f29_refused[5], x_st.f29_skip, x_st.f29_mat,
        x_st.f29_vok, x_st.f29_vbad, x_st.f29_vbad_why[0], x_st.f29_vbad_why[1], x_st.f29_vbad_why[2]); if (sink) sink(b); else fprintf(stderr, "%s\n", b); }
#if !defined(__arm__) && !defined(__vita__)
    { extern uint64_t sa2v_f29_wc[4] __attribute__((weak)); if (&sa2v_f29_wc) fprintf(stderr, "NCXF29W host cycles: candidate calls %llu cyc %llu (%.0f a call) | served calls %llu cyc %llu (%.0f a call)\n", (unsigned long long)sa2v_f29_wc[1], (unsigned long long)sa2v_f29_wc[0], sa2v_f29_wc[1] ? (double)sa2v_f29_wc[0] / sa2v_f29_wc[1] : 0.0, (unsigned long long)sa2v_f29_wc[3], (unsigned long long)sa2v_f29_wc[2], sa2v_f29_wc[3] ? (double)sa2v_f29_wc[2] / sa2v_f29_wc[3] : 0.0); }
    { extern void sa2v_nce_time_line(void) __attribute__((weak)); static int tl = -1; if (tl < 0) tl = getenv("SA2V_F29_TIME") != NULL; if (tl && sa2v_nce_time_line) sa2v_nce_time_line(); }   /* (host: NCETIME sections with SA2V_F29_TIME=1) */
#endif
    if (sa2v_ncx_fast || x_st.fast_vok || x_st.fast_vbad) { snprintf(b, sizeof b, "NCXF fast %d: strips without the compact build %u | verify (ncx=2) guest values ok %u bad %u", sa2v_ncx_fast, x_st.fast_n, x_st.fast_vok, x_st.fast_vbad); if (sink) sink(b); else fprintf(stderr, "%s\n", b); }
    if (sa2v_ncx_vskip || x_st.st_add) {
        snprintf(b, sizeof b, "NCXS vskip %d: skipped calls %u verts %u | ranges added %u dropped %u trimmed %u split %u live %u | late writes (events/verts) own-fallback %u/%u split %u/%u read %u/%u dl-mode %u/%u all %u/%u full %u/%u | own fallbacks %u | bounds cache miss %u unknown %u | verify chunks ok %u bad %u | poison hits %u",
                 sa2v_ncx_vskip, x_st.sk_calls, x_st.sk_verts, x_st.st_add, x_st.st_drop, x_st.st_trim, x_st.st_split, sa2v_ncx_nstale, x_st.mat_n[0], x_st.mat_v[0], x_st.mat_n[1], x_st.mat_v[1], x_st.mat_n[2], x_st.mat_v[2],
                 x_st.mat_n[3], x_st.mat_v[3], x_st.mat_n[4], x_st.mat_v[4], x_st.mat_n[5], x_st.mat_v[5], x_st.own_mat, x_st.bc_miss, x_st.bc_unknown, x_st.st_vok, x_st.st_vbad, x_st.poison_hits);
        if (sink) sink(b); else fprintf(stderr, "%s\n", b);
    }
    if (sa2v_ncx_shd || x_st.sh_learn) {
        snprintf(b, sizeof b, "NCXH shd %d: learn calls %u ready %u bad [state %u match %u cells %u arena %u block %u sig %u] | served %u (vertex pass skipped %u) | not served [no model %u invalid %u bad %u route %u sig %u] fe refused [state %u vs %u - - ident %u block %u] | verify ok %u bad [count %u pos %u cells %u other-cell %u (%08x: %08x -> %08x)] max rel err %.3g would draw %u",
                 sa2v_ncx_shd, x_st.sh_learn, x_st.sh_ready, x_st.sh_bad[0], x_st.sh_bad[1], x_st.sh_bad[2], x_st.sh_bad[3], x_st.sh_bad[4], x_st.sh_bad[5], x_st.sh_served, x_st.sh_skipv,
                 x_st.sh_no[0], x_st.sh_no[1], x_st.sh_no[2], x_st.sh_no[3], x_st.sh_no[4], x_st.sh_fe[0], x_st.sh_fe[1], x_st.sh_fe[4], x_st.sh_fe[5], x_st.sh_vok, x_st.sh_vbad[1], x_st.sh_vbad[2], x_st.sh_vbad[3], x_st.sh_vbad[0], x_sw_diff[0], x_sw_diff[1], x_sw_diff[2], (double)x_st.sh_vmax, x_st.sh_dry_ok);
        if (sink) sink(b); else fprintf(stderr, "%s\n", b);
    }
    if (&sa2v_ncx_vw_st && (sa2v_ncx_vw || sa2v_ncx_vw_st[0] || sa2v_ncx_vw_st[1])) {
        snprintf(b, sizeof b, "NCXW2 vw %d (0x42D270 twin): verify calls ok %u bad %u skipped %u", sa2v_ncx_vw, sa2v_ncx_vw_st[0], sa2v_ncx_vw_st[1], sa2v_ncx_vw_st[2]);
        if (sink) sink(b); else fprintf(stderr, "%s\n", b);
    }
    if (sa2v_ncx_shd || x_st.sg_learn) {
        snprintf(b, sizeof b, "NCXG shd gather: learn calls %u ready %u bad [state %u match %u changed %u cells %u] | served %u | not served [route/sig %u bad %u sig %u draw %u] hash runs %u | verify ok %u bad [other-cell %u count %u bytes %u cells %u]",
                 x_st.sg_learn, x_st.sg_ready, x_st.sg_bad[0], x_st.sg_bad[1], x_st.sg_bad[2], x_st.sg_bad[3], x_st.sg_served, x_st.sg_no[0], x_st.sg_no[1], x_st.sg_no[2], x_st.sg_no[3], x_st.sg_hash,
                 x_st.sg_vok, x_st.sg_vbad[0], x_st.sg_vbad[1], x_st.sg_vbad[2], x_st.sg_vbad[3]);
        if (sink) sink(b); else fprintf(stderr, "%s\n", b);
    }
    if (sa2v_ncx_mode == 2) {
        snprintf(b, sizeof b, "NCXV verify strips ok %u bad %u [match %u idx %u uv %u pos/normal %u] max rel err pos %.3g normal %.3g | front end would draw %u refuse [state %u vs %u ps %u texgen %u ident %u block %u]",
                 x_st.vok, x_st.vbad, x_st.vbad_why[0], x_st.vbad_why[1], x_st.vbad_why[2], x_st.vbad_why[3], (double)x_st.vmax_p, (double)x_st.vmax_n, x_st.vdry_ok,
                 x_st.vdry_no[0], x_st.vdry_no[1], x_st.vdry_no[2], x_st.vdry_no[3], x_st.vdry_no[4], x_st.vdry_no[5]);
        if (sink) sink(b); else fprintf(stderr, "%s\n", b);
    }
}

#ifndef __arm__
int sa2v_ncx_census_on = -1;
enum { VM_29 = 1, VM_2C = 2, VM_2A = 4, VM_23 = 8, VM_OTHER = 16, VM_BAD = 32 };
typedef struct {
    uint32_t model, ret, calls, flagged, dl, frames_seen, last_frame;
    uint32_t vmask, nvc, nv29, nv2c, m2c;          /* vertex list: type mask, chunks, vertices by type, 0x2C mode mask (bit 0 store, 1 add, 2 add+end) */
    uint32_t smask, nsc, nstrips, ncorner, selfc, noplist, skinbit, tinymask, nmat;   /* polygon list: strip chunk types (bit t-40h), strip chunks, strips, corners, 1 = every slot inside this model's own 0x29 ranges */
    uint32_t nonsim, scaled, wnonid;               /* calls whose stack-top 3x3 is not a similarity / has scale != 1 / whose rs+328h is not the identity */
    uint32_t vhash, vchg;                          /* vertex list bytes hash, changes seen */
} cx_ent;
#define CX_N 4096u
static cx_ent cx[CX_N]; static uint32_t cx_frame, cx_calls;
static uint32_t hmix(uint32_t h, uint32_t w) { h = (h + w) * 0x9E3779B1u; return h ^ (h >> 13); }
static void scan_model(const u8 *g, cx_ent *e, int first) {
    uint32_t rlo[32], rn[32], nr = 0, vl = rd32(g + e->model), pl = rd32(g + e->model + 4), h = 0x1234567u;
    uint32_t vmask = 0, nvc = 0, nv29 = 0, nv2c = 0, m2c = 0;
    if (in_guest(vl)) {
        uint32_t p = vl;
        for (unsigned n = 0; n < 128; n++) {
            if (!in_guest(p)) { vmask |= VM_BAD; break; }
            const uint32_t w = rd32(g + p), t = w & 0xFFu;
            if (t == 0xFFu) break;
            const uint32_t w2 = rd32(g + p + 4), first_i = w2 & 0xFFFFu, cnt = w2 >> 16, size = w >> 16;
            nvc++;
            if (t == 0x29u) { vmask |= VM_29; nv29 += cnt; if (nr < 32) { rlo[nr] = first_i; rn[nr] = cnt; nr++; } }
            else if (t == 0x2Cu) { vmask |= VM_2C; nv2c += cnt; m2c |= 1u << (((w >> 8) & 0x7Fu) < 3 ? ((w >> 8) & 0x7Fu) : 3); }
            else if (t == 0x2Au) vmask |= VM_2A;
            else if (t == 0x23u) vmask |= VM_23;
            else vmask |= VM_OTHER;
            for (uint32_t o = 0; o < 4u + 4u * size && o < 0x8000u; o += 4) h = hmix(h, rd32(g + p + o));
            p += 4u + 4u * size;
        }
    } else vmask |= VM_BAD;
    if (!first && h != e->vhash) e->vchg++;
    e->vhash = h;
    if (!first) return;
    e->vmask = vmask; e->nvc = nvc; e->nv29 = nv29; e->nv2c = nv2c; e->m2c = m2c;
    e->selfc = 1;
    if (!pl) { e->noplist = 1; e->selfc = 0; return; }
    uint32_t p = pl;
    for (unsigned n = 0; n < 512; n++) {
        if (!in_guest(p)) { e->smask |= 0x80000000u; break; }
        const uint32_t hdr = rd16(g + p), t = hdr & 0xFFu;
        if (t == 0xFFu) break;
        if (t < 8u) { e->tinymask |= 1u << t; p += 2u; }
        else if (t < 0x10u) { e->tinymask |= 1u << t; p += 4u; }
        else if (t < 0x40u) { e->nmat++; p += 4u + 2u * rd16(g + p + 2u); }
        else {
            const uint32_t sz = rd16(g + p + 2u), cw = rd16(g + p + 4u), ns = cw & 0x3FFFu, user = (cw >> 14) & 3u;
            e->smask |= 1u << ((t - 0x40u) & 31u); e->nsc++; e->nstrips += ns; if (hdr & 0x4000u) e->skinbit++;
            const uint32_t es = t == 0x40u ? 2u : (t == 0x41u || t == 0x42u) ? 6u : 0u;
            if (!es) e->selfc = 0;
            else {
                uint32_t q = p + 6u;
                for (uint32_t k = 0; k < ns && q < p + 4u + 2u * sz; k++) {
                    int32_t c = rd16s(g + q); q += 2u; if (c < 0) c = -c;
                    for (int32_t i = 0; i < c; i++) {
                        const uint32_t slot = rd16(g + q); int in = 0;
                        for (uint32_t r = 0; r < nr; r++) if (slot >= rlo[r] && slot < rlo[r] + rn[r]) in = 1;
                        if (!in) e->selfc = 0;
                        e->ncorner++;
                        q += es + (i >= 2 ? 2u * user : 0u);
                    }
                }
            }
            p += 4u + 2u * sz;
        }
    }
}
/* walk census (SA2V_NCX_WALK=1, NCXW lines): per frame, every 0x42D500 call's model, pass (display-list mode = the shadow walk) and stack-top matrix; for models drawn in both passes
 * C = M_shadow x M_main^-1 is computed per node: is it ONE matrix for the whole character (the two walks differ only by their base matrix), and which pass comes first? */
typedef struct { uint32_t model, seq; uint8_t dl; float m[12]; } wk_ent;
static wk_ent wk[512]; static unsigned wk_n, wk_seq; static int wk_on = -1;
static int inv34(const float *m, double *o) {
    const double a = m[0], b = m[1], c = m[2], d = m[4], e = m[5], f = m[6], g2 = m[8], h = m[9], i = m[10];
    const double det = a * (e * i - f * h) - b * (d * i - f * g2) + c * (d * h - e * g2);
    if (fabs(det) < 1e-12) return 0;
    o[0] = (e * i - f * h) / det; o[1] = (c * h - b * i) / det; o[2] = (b * f - c * e) / det;
    o[4] = (f * g2 - d * i) / det; o[5] = (a * i - c * g2) / det; o[6] = (c * d - a * f) / det;
    o[8] = (d * h - e * g2) / det; o[9] = (b * g2 - a * h) / det; o[10] = (a * e - b * d) / det;
    for (int r = 0; r < 3; r++) o[4 * r + 3] = -(o[4 * r] * m[3] + o[4 * r + 1] * m[7] + o[4 * r + 2] * m[11]);
    return 1;
}
static void wk_frame(void) {
    static unsigned frames, both_frames, shd_first, main_first; static double worst_all;
    double c0[12]; int have = 0, npair = 0; double worst = 0; unsigned first_dl = 0xFFFFFFFFu, first_main = 0xFFFFFFFFu, nshd = 0;
    for (unsigned i = 0; i < wk_n; i++) if (wk[i].dl) {
        nshd++;
        for (unsigned j = 0; j < wk_n; j++) if (!wk[j].dl && wk[j].model == wk[i].model) {
            double inv[12], c[12];
            if (!inv34(wk[j].m, inv)) break;
            for (int r = 0; r < 3; r++) { for (int k = 0; k < 3; k++) c[4 * r + k] = wk[i].m[4 * r] * inv[k] + wk[i].m[4 * r + 1] * inv[4 + k] + wk[i].m[4 * r + 2] * inv[8 + k];
                c[4 * r + 3] = wk[i].m[4 * r] * inv[3] + wk[i].m[4 * r + 1] * inv[7] + wk[i].m[4 * r + 2] * inv[11] + wk[i].m[4 * r + 3]; }
            if (!have) { memcpy(c0, c, sizeof c0); have = 1; }
            else for (int k = 0; k < 12; k++) { const double d = fabs(c[k] - c0[k]) / ((k & 3) == 3 ? 1.0 + fabs(c0[k]) : 1.0); if (d > worst) worst = d; }
            npair++;
            if (wk[i].seq < first_dl) first_dl = wk[i].seq;
            if (wk[j].seq < first_main) first_main = wk[j].seq;
            break;
        }
    }
    frames++;
    if (npair) { both_frames++; if (first_dl < first_main) shd_first++; else main_first++; if (worst > worst_all) worst_all = worst; }
    if (!(frames % 100u)) fprintf(stderr, "NCXW frames %u with pairs %u | shadow walk first %u, display walk first %u | this frame: %u shadow calls, %d pairs, max deviation of C across nodes %.3g (first pair seq shadow %u main %u) | worst over all frames %.3g\n",
                                  frames, both_frames, shd_first, main_first, nshd, npair, worst, first_dl, first_main, worst_all);
    wk_n = 0; wk_seq = 0;
}
void sa2v_ncx_census(const u8 *g, uint32_t model, uint32_t ret, int flag, int dlmode) {
    if (sa2v_ncx_census_on < 0) sa2v_ncx_census_on = getenv("SA2V_NCX_CENSUS") != NULL;
    if (wk_on < 0) wk_on = getenv("SA2V_NCX_WALK") != NULL;
    if (wk_on && sa2v_ncx_census_on && in_guest(model)) { const uint32_t top = rd32(g + 0x01A557FCu); if (in_guest(top) && wk_n < 512u && !flag) { wk[wk_n].model = model; wk[wk_n].seq = wk_seq++; wk[wk_n].dl = (uint8_t)dlmode; memcpy(wk[wk_n].m, g + top, 48); wk_n++; } }
    if (!sa2v_ncx_census_on || !in_guest(model)) return;
    cx_ent *e = NULL;
    for (uint32_t i = 0, k = (model >> 2) * 0x9E3779B1u >> 20; i < CX_N; i++, k = (k + 1) & (CX_N - 1)) {
        if (cx[k].model == model) { e = &cx[k]; break; }
        if (!cx[k].model) { e = &cx[k]; e->model = model; e->ret = ret; scan_model(g, e, 1); break; }
    }
    if (!e) return;
    cx_calls++;
    e->calls++; if (flag) e->flagged++; if (dlmode) e->dl++;
    if (e->last_frame != cx_frame + 1) { e->last_frame = cx_frame + 1; e->frames_seen++; scan_model(g, e, 0); }
    if (e->ret != ret) e->ret = 0xFFFFFFFFu;
    const uint32_t top = rd32(g + 0x01A557FCu), rs = rd32(g + 0x01A557BCu);
    if (in_guest(top)) {
        float r[3][3], n[3], dmax = 0;
        for (int i = 0; i < 3; i++) { for (int j = 0; j < 3; j++) r[i][j] = rdf(g + top + 16 * i + 4 * j); }
        /* columns are the images of the model axes (v' = M v with rows as stored): a similarity has orthogonal columns of equal length */
        for (int j = 0; j < 3; j++) n[j] = sqrtf(r[0][j] * r[0][j] + r[1][j] * r[1][j] + r[2][j] * r[2][j]);
        for (int a = 0; a < 3; a++) for (int b = a + 1; b < 3; b++) { const float d = fabsf(r[0][a] * r[0][b] + r[1][a] * r[1][b] + r[2][a] * r[2][b]) / (n[a] * n[b] + 1e-20f); if (d > dmax) dmax = d; }
        const float sm = (n[0] + n[1] + n[2]) / 3.0f;
        if (dmax > 1e-3f || fabsf(n[0] - sm) > 1e-3f * sm || fabsf(n[1] - sm) > 1e-3f * sm || fabsf(n[2] - sm) > 1e-3f * sm) e->nonsim++;
        else if (fabsf(sm - 1.0f) > 1e-3f) e->scaled++;
    }
    if (in_guest(rs)) {
        int id = 1;
        for (int i = 0; i < 16; i++) if (rd32(g + rs + 0x328u + 4u * i) != ((i % 5) == 0 ? 0x3F800000u : 0u)) id = 0;
        if (!id) e->wnonid++;
    }
}
static int by_calls(const void *a, const void *b) { const cx_ent *x = *(cx_ent *const *)a, *y = *(cx_ent *const *)b; return x->calls < y->calls ? 1 : x->calls > y->calls ? -1 : 0; }
static void cx_print(void) {
    static cx_ent *ord[CX_N]; unsigned n = 0;
    /* classes (unflagged, non-DL-mode calls only): 0 rigid self-contained (0x29 only, every strip slot its own), 1 rigid but slots from elsewhere, 2 weighted (any 0x2C), 3 no polygon list, 4 other vertex types, 5 flagged, 6 display-list mode */
    static const char *const cn[7] = { "rigid-self", "rigid-shared", "weighted", "no-plist", "other-vtx", "flagged", "dl-mode" };
    double c[7] = {0}, v[7] = {0}, sc[7] = {0}, st[7] = {0}, co[7] = {0}, ns[7] = {0}, scl[7] = {0}, wn[7] = {0}; unsigned nm[7] = {0};
    for (unsigned i = 0; i < CX_N; i++) if (cx[i].model) {
        cx_ent *e = &cx[i]; ord[n++] = e;
        const uint32_t unf = e->calls - e->flagged - e->dl;   /* (approximation: a model is rarely both) */
        int k = e->noplist ? 3 : (e->vmask & VM_2C) ? 2 : (e->vmask & ~VM_29) ? 4 : e->selfc ? 0 : 1;
        if (e->flagged) { c[5] += e->flagged; nm[5]++; v[5] += (double)e->flagged * (e->nv29 + e->nv2c); }
        if (e->dl) { c[6] += e->dl; nm[6]++; }
        if ((int32_t)unf > 0) { c[k] += unf; nm[k]++; v[k] += (double)unf * (e->nv29 + e->nv2c); sc[k] += (double)unf * e->nsc; st[k] += (double)unf * e->nstrips; co[k] += (double)unf * e->ncorner;
                                 ns[k] += e->nonsim; scl[k] += e->scaled; wn[k] += e->wnonid; }
    }
    const double F = cx_frame ? cx_frame : 1;
    fprintf(stderr, "NCXC frames %u calls %u models %u\n", cx_frame, cx_calls, n);
    for (int k = 0; k < 7; k++) fprintf(stderr, "NCXC class %-12s models %4u calls/f %7.2f vtx/f %8.1f stripchunks/f %6.2f strips/f %7.2f corners/f %8.1f | nonsim calls/f %.2f scaled/f %.2f W-nonident/f %.2f\n",
                                        cn[k], nm[k], c[k] / F, v[k] / F, sc[k] / F, st[k] / F, co[k] / F, ns[k] / F, scl[k] / F, wn[k] / F);
    qsort(ord, n, sizeof ord[0], by_calls);
    for (unsigned i = 0; i < n && i < 60; i++) { const cx_ent *e = ord[i];
        fprintf(stderr, "NCXC m %08x ret %08x calls/f %6.2f (flag %u dl %u) frames %u vmask %02x vchunks %u nv29 %u nv2c %u m2c %x | plist %s smask %x sc %u strips %u corners %u selfc %u skin %u tiny %x mat %u | nonsim %u scaled %u wnonid %u vchg %u\n",
                e->model, e->ret, e->calls / F, e->flagged, e->dl, e->frames_seen, e->vmask, e->nvc, e->nv29, e->nv2c, e->m2c, e->noplist ? "none" : "yes", e->smask, e->nsc, e->nstrips, e->ncorner, e->selfc, e->skinbit, e->tinymask, e->nmat,
                e->nonsim, e->scaled, e->wnonid, e->vchg); }
}
void sa2v_ncx_census_frame(void) {
    if (sa2v_ncx_census_on <= 0) return;
    if (wk_on > 0) wk_frame();
    cx_frame++;
    const char *ev = getenv("SA2V_NCX_CENSUS_EVERY"); const uint32_t every = ev ? (uint32_t)atoi(ev) : 300u;
    const char *fr = getenv("SA2V_NCX_CENSUS_FROM"); const uint32_t from = fr ? (uint32_t)atoi(fr) : 0u;
    if (from && cx_frame == from) { memset(cx, 0, sizeof cx); cx_calls = 0; cx_frame = 0; setenv("SA2V_NCX_CENSUS_FROM", "0", 1); return; }
    if (every && !(cx_frame % every)) cx_print();
}

/* reject census (SA2V_NCX_REJ=1, NCXR lines): every sa2v_ncx_begin call by outcome; the calls of models the vertex-list rule rejected by the exact rule and chunk types */
typedef struct { uint32_t model, calls, verts, frames, last, odw; uint8_t out, rule; uint32_t tmask[2]; uint8_t types[8], nt, nch; } rj_ent;
#define RJ_N 4096u
static rj_ent rj[RJ_N]; static int rj_on = -1; static uint32_t rj_frame, rj_out[16], rj_rule[8], rj_rule_v[8];
static const char *const rj_on_[16] = { "served", "learn", "probation", "pending", "bad-vlist", "bad-dyn", "bad-drawer", "bad-tries", "bad-arena", "bad-mem", "bad-blk", "?", "?", "?", "?", "nested" };
/* rules of vlist_scan in order: 1 other chunk type, 2 more than NCX_MAXR 29h chunks, 3 count/size, 4 more than 8 chunks / out of range, 5 empty list */
static const char *const rj_rn[8] = { "-", "type", ">4 chunks29", "size", "long/range", "empty", "?", "?" };
static void rj_scan(const u8 *g, uint32_t vlist, rj_ent *e) {
    uint32_t p = vlist; unsigned nr = 0; e->rule = 0; e->nt = 0; e->nch = 0; e->verts = 0;
    for (unsigned n = 0; n < 64; n++) {
        if (!in_guest(p) || p - vlist > 0x10000u) { if (!e->rule) e->rule = 4; return; }
        const uint32_t w = rd32(g + p), t = w & 0xFFu;
        if (t == 0xFFu) { if (!nr && !e->rule) e->rule = 5; return; }
        const uint32_t w2 = rd32(g + p + 4u), cnt = w2 >> 16, size = w >> 16;
        if (e->nt < 8) { int f = 0; for (unsigned i = 0; i < e->nt; i++) if (e->types[i] == t) f = 1; if (!f) e->types[e->nt++] = (uint8_t)t; }
        e->nch++; e->verts += cnt;
        if (n >= 8 && !e->rule) e->rule = 4;
        if (t != 0x29u) { if (!e->rule) e->rule = 1; }
        else { if (nr >= NCX_MAXR && !e->rule) e->rule = 2; if ((!cnt || size != 1u + 6u * cnt) && !e->rule) e->rule = 3; nr++; }
        if (!size) return;
        p += 4u + 4u * size;
    }
}
static void rj_drawer(const ncx_ctx *c) {
    if (rj_on <= 0 || !c->m) return;
    const uint32_t model = c->m->model;
    for (uint32_t i = 0, k = (model >> 2) * 0x9E3779B1u >> 20; i < RJ_N; i++, k = (k + 1) & (RJ_N - 1)) { if (rj[k].model == model) { rj[k].odw = sa2v_ncx_od_why | 0x10000u; return; } if (!rj[k].model) return; }
}
static void rj_print(void);
static void rj_call(const u8 *g, uint32_t model, const ncx_model *m, int out) {
    if (rj_on < 0) rj_on = getenv("SA2V_NCX_REJ") != NULL;
    if (!rj_on) return;
    { const uint32_t st = rd32(g + 0x0174B03Cu); static uint32_t last; if (st != last) { last = st; rj_frame++; if (!(rj_frame % 300u)) rj_print(); } }
    rj_out[out & 15]++;
    if (!in_guest(model)) return;
    for (uint32_t i = 0, k = (model >> 2) * 0x9E3779B1u >> 20; i < RJ_N; i++, k = (k + 1) & (RJ_N - 1)) {
        rj_ent *e = &rj[k];
        if (e->model && e->model != model) continue;
        if (!e->model) { e->model = model; }
        e->calls++; e->out = (uint8_t)out; if (e->last != rj_frame) { e->last = rj_frame; e->frames++; }
        if (out == 4 || !e->nch) rj_scan(g, rd32(g + model), e);
        if (out == 4) { rj_rule[e->rule & 7]++; rj_rule_v[e->rule & 7] += e->verts; }
        (void)m; return;
    }
}
static int rj_by(const void *a, const void *b) { const rj_ent *x = *(rj_ent *const *)a, *y = *(rj_ent *const *)b; return x->calls < y->calls ? 1 : x->calls > y->calls ? -1 : 0; }
#include <time.h>
extern uint64_t (*sa2v_cpk_clock)(void) __attribute__((weak)); extern uint64_t sa2v_cpk_hostt[8] __attribute__((weak));
static uint64_t rj_clk(void) { return clock_gettime_nsec_np(CLOCK_UPTIME_RAW); }
/* SA2V_NCX_CPKT=1 (with SA2V_NCX_REJ=1): the compact builder's host section clocks in the NCXR print (ns per frame: key + guard, hit gather, miss = full build + insert) */
static void rj_cpkt(double F) {
    static int on = -1; if (on < 0) { on = getenv("SA2V_NCX_CPKT") != NULL; if (on && &sa2v_cpk_clock) sa2v_cpk_clock = rj_clk; }
    if (on > 0 && &sa2v_cpk_hostt) fprintf(stderr, "NCXR cpk host us/frame: key+guard %.1f hit-gather %.1f miss-build %.1f | hits/f %.1f misses/f %.1f flushes %u | us per miss %.2f\n", sa2v_cpk_hostt[0] / F / 1e3, sa2v_cpk_hostt[1] / F / 1e3, sa2v_cpk_hostt[2] / F / 1e3,
                                           sa2v_cpk_stats_g.cache_hit / F, sa2v_cpk_stats_g.cache_miss / F, sa2v_cpk_stats_g.cache_flush, sa2v_cpk_stats_g.cache_miss ? sa2v_cpk_hostt[2] / 1e3 / sa2v_cpk_stats_g.cache_miss : 0.0);
}
static void rj_print(void) {
    static rj_ent *ord[RJ_N]; unsigned n = 0; const double F = rj_frame ? rj_frame : 1;
    char b[900]; int o = snprintf(b, sizeof b, "NCXR frames %u calls/f by outcome:", rj_frame);
    for (int k = 0; k < 16; k++) if (rj_out[k]) o += snprintf(b + o, sizeof b - (size_t)o, " %s %.2f", rj_on_[k], rj_out[k] / F);
    fprintf(stderr, "%s\n", b);
    rj_cpkt(F);
    o = snprintf(b, sizeof b, "NCXR bad-vlist calls/f (verts/f) by rule:");
    for (int k = 0; k < 8; k++) if (rj_rule[k]) o += snprintf(b + o, sizeof b - (size_t)o, " %s %.2f (%.0f)", rj_rn[k], rj_rule[k] / F, rj_rule_v[k] / F);
    fprintf(stderr, "%s\n", b);
    /* bad-vlist by the set of chunk types */
    struct { uint8_t t[8], nt; uint32_t calls, models; double verts; } set[32]; unsigned ns = 0;
    for (unsigned i = 0; i < RJ_N; i++) if (rj[i].model) { rj_ent *e = &rj[i]; ord[n++] = e;
        if (e->out != 4) continue;
        uint8_t t[8]; memcpy(t, e->types, 8); for (unsigned a = 0; a < e->nt; a++) for (unsigned c = a + 1; c < e->nt; c++) if (t[c] < t[a]) { uint8_t x = t[a]; t[a] = t[c]; t[c] = x; }
        unsigned k; for (k = 0; k < ns; k++) if (set[k].nt == e->nt && !memcmp(set[k].t, t, e->nt)) break;
        if (k == ns) { if (ns >= 32) continue; memset(&set[k], 0, sizeof set[k]); memcpy(set[k].t, t, 8); set[k].nt = e->nt; ns++; }
        set[k].calls += e->calls; set[k].models++; set[k].verts += (double)e->calls * e->verts; }
    for (unsigned k = 0; k < ns; k++) { o = snprintf(b, sizeof b, "NCXR bad-vlist types");
        for (unsigned i = 0; i < set[k].nt; i++) o += snprintf(b + o, sizeof b - (size_t)o, " %02x", set[k].t[i]);
        fprintf(stderr, "%s: models %u calls/f %.2f verts/f %.0f\n", b, set[k].models, set[k].calls / F, set[k].verts / F); }
    { struct { uint32_t w, calls, models; double verts; } dw[16]; unsigned nd = 0;
      for (unsigned i = 0; i < n; i++) { const rj_ent *e = ord[i]; if (e->out != 6) continue; unsigned k; for (k = 0; k < nd; k++) if (dw[k].w == e->odw) break;
          if (k == nd) { if (nd >= 16) continue; dw[k].w = e->odw; dw[k].calls = 0; dw[k].models = 0; dw[k].verts = 0; nd++; } dw[k].calls += e->calls; dw[k].models++; dw[k].verts += (double)e->calls * e->verts; }
      for (unsigned k = 0; k < nd; k++) fprintf(stderr, "NCXR bad-drawer why %05x: models %u calls/f %.2f verts/f %.0f\n", dw[k].w, dw[k].models, dw[k].calls / F, dw[k].verts / F); }
    qsort(ord, n, sizeof ord[0], rj_by);
    for (unsigned i = 0, sh = 0; i < n && sh < 25; i++) { const rj_ent *e = ord[i]; if (e->out == 0) continue; sh++;
        o = snprintf(b, sizeof b, "NCXR m %08x %s calls/f %.2f frames %u chunks %u verts %u rule %s odw %x types", e->model, rj_on_[e->out & 15], e->calls / F, e->frames, e->nch, e->verts, rj_rn[e->rule & 7], e->odw);
        for (unsigned k = 0; k < e->nt; k++) o += snprintf(b + o, sizeof b - (size_t)o, " %02x", e->types[k]);
        fprintf(stderr, "%s\n", b); }
}
#endif


/* ------------------------------------------------------------------------------------------------ ncx_ovf (p2-ncxov, docs/P2_NCX_OVERHEAD_20261210.md)
 * PGO: everything new lives here, below every profiled function; the hooks above are direct calls added on existing lines (no new branch, no line shift), so
 * ncx_begin_i / shd_begin_static / sa2v_ncx_dump keep their control flow and their profile (tools/pgo/pgo_match.py: 0 dropped).
 * Bit 1: model_hash with the guest lines requested ahead (__builtin_prefetch = PLD on the Vita: a hint, never a fault, no guest-visible effect). The probe lines and the head of every
 * hashed range are requested before the probe compare (their misses overlap instead of one after another), then the hash loop requests NCX_PF_AHEAD bytes ahead.
 * The same function of the same bytes: the same value. Bit 8: both hashes, the stock one decides, NCXFAST counts mismatches. */
int sa2v_ncx_ovf; uint32_t sa2v_ncx_ovf_st[16];
#if !defined(__arm__) && !defined(__vita__)
__attribute__((constructor)) static void ncx_ov_env(void) { const char *e = getenv("SA2V_NCX_OVF"); if (e) sa2v_ncx_ovf = atoi(e); }
#endif
#define NCX_PF_AHEAD 256u
static uint32_t xhash_pf(const u8 *p, uint32_t n, uint32_t h) {
    uint32_t a = h, b = h ^ 0x85EBCA6Bu, c = h + 0xC2B2AE35u, d = ~h, i = 0;
    for (; i + 16u <= n; i += 16u) {
        if (!(i & 31u)) __builtin_prefetch(p + i + NCX_PF_AHEAD);
        a = xmix(a, rd32(p + i)); b = xmix(b, rd32(p + i + 4u)); c = xmix(c, rd32(p + i + 8u)); d = xmix(d, rd32(p + i + 12u));
    }
    for (; i + 4u <= n; i += 4u) a = xmix(a, rd32(p + i));
    for (; i < n; i++) a = xmix(a, p[i]);
    return xmix(xmix(a, b), xmix(c, d));
}
static uint32_t model_hash_pf(const u8 *g, const ncx_model *m) {
    uint32_t h = xhash_pf(g + m->vlist, m->vhi - m->vlist, 0x1234567u);
    for (unsigned i = 0; i < m->nstrip; i++) h = xhash_pf(g + m->st[i].list, m->st[i].slen, h ^ m->st[i].cw);
#if !defined(__arm__) && !defined(__vita__)
    { static int mut = -1; if (mut < 0) { const char *e = getenv("SA2V_NCXOV_MUT"); mut = e ? atoi(e) : 0; } if (mut == 1 && m->nstrip > 1) h ^= 1u; }   /* host mutant 1: a wrong fast hash (bit 8 must count it) */
#endif
    return h;
}
/* bit 1, called inside probe_ok's argument (returns 0): requests the probe lines and, when the hash runs in this call (heads), the range heads. Declared pure (it only reads; a
 * prefetch is a hint) and noipa: as a pure call it adds no fake profile edge, so the caller's counters stay those of the profile, and noipa keeps GCC from folding the 0 and dropping it. */
static uint32_t ncx_ov_pf(const u8 *g, const ncx_model *m, int heads) {
    if (sa2v_ncx_ovf & NCX_OVF_HASH) {
        for (unsigned i = 0; i < m->npr; i++) __builtin_prefetch(g + m->pr[i].a);
        if (heads) {
            for (uint32_t k = 0; k < NCX_PF_AHEAD && k < m->vhi - m->vlist; k += 32u) __builtin_prefetch(g + m->vlist + k);
            for (unsigned i = 0; i < m->nstrip; i++) for (uint32_t k = 0; k < NCX_PF_AHEAD && k < m->st[i].slen; k += 32u) __builtin_prefetch(g + m->st[i].list + k);
        }
    }
    return 0;
}
static uint32_t ncx_ov_hash(const u8 *g, const ncx_model *m) {   /* model_hash as bits 1 / 8 select */
    if (!(sa2v_ncx_ovf & NCX_OVF_HASH)) return model_hash(g, m);
    if (!(sa2v_ncx_ovf & NCX_OVF_VERIFY)) {
        sa2v_ncx_ovf_st[0]++;
#if !defined(__arm__) && !defined(__vita__)
        if (!(sa2v_ncx_ovf_st[0] & 0x3FFu)) sa2v_ncx_ov_dump(NULL);
#endif
        return model_hash_pf(g, m);
    }
    const uint32_t h = model_hash(g, m);
    if (model_hash_pf(g, m) == h) sa2v_ncx_ovf_st[1]++; else sa2v_ncx_ovf_st[2]++;
#if !defined(__arm__) && !defined(__vita__)
    if (!((sa2v_ncx_ovf_st[1] + sa2v_ncx_ovf_st[2]) & 0x3FFu)) sa2v_ncx_ov_dump(NULL);   /* (the harness leaves with _exit) */
#endif
    return h;
}
void sa2v_ncx_ov_dump(void (*sink)(const char *)) {   /* NCXFAST line (Vita: main.c, beside the NCE line; host: every 1,024 hashes) */
    if (!sa2v_ncx_ovf) return;
    const uint32_t *F = sa2v_ncx_ovf_st; char b[160];
    snprintf(b, sizeof b, "NCXFAST ovf %d: hash fast %u verify ok %u | mismatches %u [hash %u]", sa2v_ncx_ovf, F[0], F[1], F[2], F[2]);
    if (sink) sink(b); else fprintf(stderr, "%s\n", b);
}